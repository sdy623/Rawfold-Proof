"""Black-box exercise of the public C ABI. Inputs are read-only, never published."""
import argparse
import ctypes as c
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import tempfile


class Stamp(c.Structure):
    _fields_ = [('created', c.c_uint64), ('modified', c.c_uint64), ('accessed', c.c_uint64),
                ('attributes', c.c_uint32)]

    def fields(self):
        return self.created, self.modified, self.accessed, self.attributes


class File(c.Structure):
    _fields_ = [('name', c.c_char_p), ('data', c.c_void_p), ('size', c.c_size_t),
                ('stamp', Stamp), ('role', c.c_uint32)]


def must(ok, message):
    if not ok:
        raise RuntimeError(message)


def bind(path):
    if os.name == 'nt':
        with os.add_dll_directory(str(path.parent)):
            lib = c.CDLL(str(path))
    else:
        lib = c.CDLL(str(path))
    handle = c.c_void_p
    out = c.POINTER(handle)
    lib.rf_version.restype = c.c_uint32
    must(lib.rf_version() == 1, 'Different ABI')
    lib.rf_archive.argtypes = [c.POINTER(File), c.c_size_t, c.c_uint32, out, c.c_void_p]
    for fn in (lib.rf_preview, lib.rf_restore):
        fn.argtypes = [c.c_char_p, c.c_size_t, out, c.c_void_p]
    lib.rf_count.argtypes = [handle]
    lib.rf_count.restype = c.c_size_t
    lib.rf_preview_media.argtypes = [handle]
    lib.rf_preview_media.restype = c.c_uint32
    lib.rf_get.argtypes = [handle, c.c_size_t, c.POINTER(File)]
    lib.rf_release.argtypes = [handle]
    lib.rf_release.restype = None
    return lib


def call(lib, fn, *inputs, reject=False):
    handle = c.c_void_p(1)
    message = c.create_string_buffer(256)
    status = fn(*inputs, c.byref(handle), message)
    if reject:
        must(status in (1, 2) and not handle.value and message.value, 'Expected a clean rejection')
        return
    must(status == 0 and handle.value, f'{fn.__name__} rejected: {message.value!r}')
    try:
        parts = []
        item = File()
        for i in range(lib.rf_count(handle)):
            must(not lib.rf_get(handle, i, c.byref(item)), 'Missing output')
            parts.append((item.name, c.string_at(item.data, item.size), item.stamp.fields(), item.role))
        must(lib.rf_get(handle, len(parts), c.byref(item)) == 1 and not item.data, 'End of list')
        return lib.rf_preview_media(handle), parts
    finally:
        lib.rf_release(handle)


def inputs(entries):
    # ctypes structures retain the byte strings until the call completes.
    return (File * len(entries))(*(File(name, c.cast(c.c_char_p(data), c.c_void_p), len(data),
                                        Stamp(*stamp), role) for name, data, stamp, role in entries))


def same(x, y):
    must(x == y and sha256(x).digest() == sha256(y).digest(), 'Binary comparison or SHA-256 failed')


def preview(lib, data):
    media, parts = call(lib, lib.rf_preview, data, len(data))
    must(len(parts) == 1 and parts[0][3] == 4, 'Preview role')
    buf = parts[0][1]
    must(buf and len(buf) < len(data) and data.startswith(buf), 'Not a strict prefix')
    if media == 1:
        must(buf.startswith(b'\xff\xd8') and buf.endswith(b'\xff\xd9'), 'JPEG boundary')
    else:
        must(media == 2 and buf[4:12] == b'ftypheix' and buf[-8:] == b'\0\0\0\0free', 'HEIC boundary')
    return media, buf


def failures(lib):
    lib.rf_release(None)
    stamp = (133000000000000000,) * 3 + (32,)
    raw = (b'a.CR2', b'bad', stamp, 0)
    side = (b'a.xmp', b'abc', stamp, 1)
    for seq, profile in [([raw], 9), ([raw], 0), ([raw, side, side], 0),
                         ([(b'../a.CR2', *raw[1:])], 1), ([raw, (b'b.xmp', *side[1:])], 1),
                         ([(raw[0], raw[1], (0, 0, 0, 0), 0)], 0)]:
        call(lib, lib.rf_archive, inputs(seq), len(seq), profile, reject=True)
    for fn in (lib.rf_preview, lib.rf_restore):
        for data in (b'', b'\xff\xd8\xff\xd9', bytes(84)+b'RARC\x02\r\n\x1a'+bytes(32)):
            call(lib, fn, data, len(data), reject=True)
        call(lib, fn, b'x', 96*1024*1024+1, reject=True)
    print('PASS: input limits, malformed data, invalid profiles, names and sidecars.')


def command(*args):
    p = subprocess.run(args, capture_output=True, check=False)
    must(p.returncode == 0, f'Build 18 failed: {p.stderr[:400]!r}')
    return p.stdout


def exercise(lib, path, high, sides, cli, both, expected):
    raw = path.read_bytes()
    name = path.name.encode()
    start = 133000000000000007
    entries = [(name, raw, (start, start+1, start+2, 32), 0)]
    if sides:
        entries.extend([(path.stem.encode()+b'.xmp', b'<xmp>\x00\xfe\n', (start, start+3, start, 32), 1),
                        (name+b'.xmp', b'', (start, start+4, start, 32), 2)])
    media, packets = call(lib, lib.rf_archive, inputs(entries), len(entries), int(high))
    must(len(packets)==1 and packets[0][3]==3, 'Not an archive')
    data = packets[0][1]
    must(data[-40:-35] == (b'RARC\x02' if sides else b'RARC\x01'), 'Record version')
    got_media, pic = preview(lib, data)
    must(got_media == media and (not expected or media == expected), 'Media mismatch')
    out_media, recovered = call(lib, lib.rf_restore, data, len(data))
    must(out_media == media and recovered == entries, 'File set or recorded stamp mismatch')
    same(raw, recovered[0][1])
    damaged = data[:-1]+bytes([data[-1]^1])
    for fn in (lib.rf_preview, lib.rf_restore):
        call(lib, fn, damaged, len(damaged), reject=True)
        call(lib, fn, data[:-1], len(data)-1, reject=True)
    if cli:
        with tempfile.TemporaryDirectory(prefix='rf-abi-') as td:
            t = Path(td)
            packet = t / ('sdk.jpg' if media==1 else 'sdk.heic')
            packet.write_bytes(data)
            same(data, packet.read_bytes())
            target = t / ('restored'+path.suffix)
            command(cli, 'unpack', packet, target)
            same(raw, target.read_bytes())
            if sides:
                same(entries[1][1], target.with_suffix('.xmp').read_bytes())
                same(entries[2][1], Path(str(target)+'.xmp').read_bytes())
            photo = t / ('picture'+packet.suffix)
            command(cli, 'preview', packet, photo)
            same(pic, photo.read_bytes())
            if both:
                src = t / path.name
                src.write_bytes(raw)
                if sides:
                    src.with_suffix('.xmp').write_bytes(entries[1][1])
                    Path(str(src)+'.xmp').write_bytes(entries[2][1])
                native = t / ('native'+packet.suffix)
                log = command(cli, 'archive' if high else 'archive-balanced', src, native)
                must(b'cmp=PASS' in log, 'Expected independent verification')
                other = native.read_bytes()
                kind, back = call(lib, lib.rf_restore, other, len(other))
                must(kind == media and len(back)==len(entries), 'Native file count')
                for a,b in zip(entries, back):
                    must(a[0]==b[0] and a[3]==b[3], 'Native record fields')
                    same(a[1],b[1])
    print(f'PASS: {path.name} {"high" if high else "standard"} {"HEIC" if media==2 else "JPEG"} '
          f'raw={len(raw)} archive={len(data)} preview={len(pic)} sides={len(entries)-1} '
          f'cli={bool(cli)} two_way={both} cmp=PASS SHA256={sha256(raw).hexdigest()}', flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('library', type=Path)
    ap.add_argument('--raw', type=Path, nargs='+', default=[])
    ap.add_argument('--legacy', type=Path, help='Unwrapped pre-RARC CR2C archive')
    ap.add_argument('--original', type=Path, help='Expected RAW for --legacy')
    ap.add_argument('--cli', type=Path, help='Optional independent Build 18 executable')
    ap.add_argument('--both', action='store_true', help='Also have the Windows CLI produce a record')
    ap.add_argument('--high', action='store_true')
    ap.add_argument('--sides', action='store_true')
    ap.add_argument('--expect', choices=['JPEG','HEIC'])
    args = ap.parse_args()
    if args.both and not args.cli:
        ap.error('--both requires --cli')
    lib = bind(args.library.resolve())
    failures(lib)
    if args.legacy:
        data = args.legacy.read_bytes()
        media, result = call(lib, lib.rf_restore, data, len(data))
        must(media==1 and len(result)==1 and result[0][0]==b'' and result[0][2]==(0,)*4, 'Legacy fields')
        preview(lib, data)
        if args.original:
            same(result[0][1], args.original.read_bytes())
        print(f'PASS: historical CR2C, raw={len(result[0][1])}, original compared={bool(args.original)}')
    for path in args.raw:
        exercise(lib, path, args.high, args.sides, args.cli, args.both, {None:0,'JPEG':1,'HEIC':2}[args.expect])


if __name__ == '__main__':
    main()
