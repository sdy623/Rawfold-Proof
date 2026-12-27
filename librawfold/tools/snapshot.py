"""Export only the in-memory Build 18 codec. No Qt, CLI, files or sample images."""
from io import BytesIO
from pathlib import Path
import argparse
import re
import subprocess
import zipfile

PIN = '7ffa56d024bfe6cde6435dc77a0d953f8e634fb2'
DEST = Path(__file__).resolve().parents[1] / 'src' / 'build18'


def omit(s, start, stop):
    a = s.index(start)
    return s[:a] + s[s.index(stop, a):]


def generate(repo):
    blob = subprocess.check_output([
        'git', '-C', repo, 'archive', '--format=zip', PIN, 'lab/src', 'flz/src',
        'flz/LICENSE', 'third_party/zlib-1.3.1', 'third_party/jxl/LICENSE',
        'third_party/jxl/lib', 'third_party/jxl/include', 'windows-inputs.sha256'])
    z = zipfile.ZipFile(BytesIO(blob))
    files = {}

    def read(name):
        return z.read(name).decode('utf8')

    def put(name, text):
        files[name] = ('\n'.join(line.rstrip() for line in text.splitlines()).rstrip() + '\n').encode()

    # Retain the exact codec and SHA-256 routines; omit the program and all filesystem access.
    unit = read('lab/src/cr2c.cpp')
    unit = omit(unit, 'ByteVec readfile(', '#include <cmath>').split('#include "proof.hpp"')[0]
    unit = omit(unit, 'const char *cpuProfile()', 'struct Info {')
    unit = omit(unit, '#if defined(__x86_64__)', 'constexpr size_t MAXSIZE')
    unit = omit(unit, '  } else\n    std::cerr << "Note:', '  if(task.valid())')
    unit = unit.replace('  if(task.valid())', '  }\n  if(task.valid())')
    unit = unit.replace('  // The chosen candidate is independently decoded from disk in proof::commit.\n', '')
    unit = unit.replace('#include <filesystem>\n', '').replace('#include <fstream>\n', '')
    unit = unit.replace('#include <iostream>', '#include <span>')
    unit = omit(unit, '        std::cout<<"noise iso=', '      }\n      add(compressed, canon::encode')
    for f in z.namelist():
        if f.startswith('lab/src/') and f.endswith('.hpp') and not f.endswith('/proof.hpp'):
            x = read(f)
            if f.endswith('/rawarc.hpp'):
                x = omit(x, 'inline std::string filename(', 'struct Stamp {')
                x = omit(x, '#ifdef _WIN32', '// Walk JPEG markers')
            if f.endswith('/companions.hpp'):
                x = omit(x, 'inline fs::path sidePath(', 'constexpr U XMP_LIMIT')
                x = omit(x, 'inline Sides collect(', 'inline U sealSides(')
            put(Path(f).name, quiet(x))
    put('core.hpp', '// Extracted by tools/snapshot.py. See README.md for origin and changes.\n' + quiet(unit))

    # Include only the MIT FLZ header closure and the existing Windows link inputs.
    def header(name):
        key = 'flz/' + name
        if key in files:
            return
        text = read('flz/src/' + name)
        put(key, text)
        for dep in re.findall(r'^\s*#include "([^"]+)"', text, re.M):
            header(dep)
    for name in ('sensor_coding.hpp', 'fuji_coding.hpp'):
        header(name)
    put('flz/LICENSE', read('flz/LICENSE'))
    for f in z.namelist():
        if not f.startswith('third_party/') or f.endswith('/'):
            continue
        name = 'win/' + f.removeprefix('third_party/')
        if f.endswith('.a'):
            files[name] = z.read(f)
        else:
            put(name, read(f))
    put('win/runtime.sha256', '\n'.join(x for x in read('windows-inputs.sha256').splitlines()
                                          if x.endswith('.dll')))
    return files


def quiet(text):
    return '\n'.join(line for line in text.splitlines() if 'std::cout' not in line and 'std::cerr' not in line)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('rawfold', type=Path, help='Local Git repository containing the pinned commit')
    p.add_argument('--write', action='store_true', help='Create a new snapshot in an absent directory')
    args = p.parse_args()
    files = generate(args.rawfold)
    if args.write:
        DEST.mkdir(parents=True, exist_ok=False)
        for name, data in files.items():
            dest = DEST / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
    actual = {x.relative_to(DEST).as_posix(): x.read_bytes() for x in DEST.rglob('*') if x.is_file()}
    bad = sorted(k for k in files.keys() | actual.keys() if files.get(k) != actual.get(k))
    if bad:
        raise SystemExit(f'Snapshot differs: {bad}')
    print(f'PASS: {len(files)} files from {PIN}, including codec, FLZ and Windows build inputs.')


if __name__ == '__main__':
    main()
