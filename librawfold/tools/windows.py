"""Build the Windows x64 DLL with Zig 0.13; runtime DLLs are never downloaded."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess

root = Path(__file__).resolve().parents[1]
src = root / 'src'
codec = src / 'build18'
inputs = codec / 'win'


def runtime(folder, dest):
    items = []
    for row in (inputs / 'runtime.sha256').read_text().splitlines():
        digest, name = row.split()
        file = folder / Path(name).name
        if not file.is_file() or hashlib.sha256(file.read_bytes()).hexdigest() != digest:
            raise SystemExit(f'Missing or mismatched Build 18 runtime: {file}')
        items.append(file)
    if len(items) != 11:
        raise SystemExit('Incomplete DLL manifest')
    for file in items:
        target = dest / file.name
        if target.exists():
            if target.read_bytes() != file.read_bytes():
                raise SystemExit(f'Refusing to replace a different DLL: {target}')
        else:
            shutil.copyfile(file, target)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--out', type=Path, default=root / 'out')
    ap.add_argument('--zig', default=os.environ.get('ZIG', 'zig'))
    ap.add_argument('--runtime', type=Path, help='Optional extracted Build 18 bin/ directory')
    args = ap.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    if args.runtime:
        runtime(args.runtime, out)

    def zig(lang, *args2):
        subprocess.run([args.zig, lang, '-target', 'x86_64-windows-gnu', '-O3', *args2],
                       cwd=out, check=True)
    z = inputs / 'zlib-1.3.1'
    j = inputs / 'jxl'
    objects = []
    for name in 'adler32 crc32 compress deflate trees zutil inflate inftrees inffast uncompr'.split():
        obj = out / (name + '.o')
        zig('cc', '-I'+str(z), '-c', z / (name+'.c'), '-o', obj)
        objects.append(obj)
    zig('c++', '-shared', '-s', '-std=c++20', '-DNDEBUG', '-DRAWFOLD_BUILD',
        '-I'+str(root / 'include'), '-I'+str(codec / 'flz'), '-I'+str(z), '-I'+str(j/'include'),
        src / 'rawfold.cpp', *objects, j/'lib/libjxl.dll.a', j/'lib/libjxl_threads.dll.a',
        '-lbcrypt', '-o', out/'rawfold.dll')
    print(f'Built {out / "rawfold.dll"}')


if __name__ == '__main__':
    main()
