# SPDX-License-Identifier: MIT
"""Build and optionally test lut17 outside the supplied Luminol SDK."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parent
NAME = 'lut17'

# This zero-context diff is tied to a single LF-normalized source. Never
# apply it with fuzzy matching or to files inside the supplied checkout.
import re

BASE_HASH = 'b2fc46fa4dfe2a9a1ca81be891a7b6c09048ebf2c9cc55e5ff2d4a4a89ab4a17'
RESULT_HASH = '66053a5097654c07515d81db205ad18ef424b6e2674208c958e9043b0428d8d0'


def prepare(sdk, build):
    original = (sdk / 'plugins/lut17.c').read_text(encoding='utf-8')
    if hashlib.sha256(original.encode()).hexdigest() != BASE_HASH:
        raise ValueError('Expected unmodified LumiMod/Luminol plugins/lut17.c at f1a00ce')
    source = original.splitlines(keepends=True)
    patch = (ROOT / 'lut17.patch').read_text(encoding='utf-8').splitlines(keepends=True)
    if patch[:2] != ['--- a/plugins/lut17.c\n', '+++ b/plugins/lut17.c\n']:
        raise ValueError('Unexpected patch header')
    result = []
    cursor, line = 0, 2
    while line < len(patch):
        match = re.fullmatch(r'@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@\n', patch[line])
        if not match:
            raise ValueError(f'Invalid hunk at line {line + 1}')
        old, remove, new, add = map(int, match.groups('1'))
        start = old - int(remove > 0)
        if not cursor <= start <= len(source) - remove:
            raise ValueError('Out-of-range patch')
        result.extend(source[cursor:start])
        if len(result) != new - int(add > 0):
            raise ValueError('Output offset mismatch')
        cursor = start + remove
        line += 1
        for before in source[start:cursor]:
            if patch[line] != '-' + before:
                raise ValueError('Source context mismatch')
            line += 1
        for _ in range(add):
            if not patch[line].startswith('+'):
                raise ValueError('Expected an added line')
            result.append(patch[line][1:])
            line += 1
    result.extend(source[cursor:])
    payload = ''.join(result).encode('utf-8')
    if hashlib.sha256(payload).hexdigest() != RESULT_HASH:
        raise ValueError('Unexpected patched source. Review changes before updating the hash.')
    target = build / 'lut17.c'
    target.write_bytes(payload)
    shutil.copyfile(ROOT / 'dual.h', build / 'dual.h')
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True, help='Luminol root, revision f1a00ce')
    parser.add_argument('--out', type=Path, required=True, help='New or empty build directory')
    parser.add_argument('--test', action='store_true', help='Run offline ARM tests after compilation')
    args = parser.parse_args()
    if not __debug__:
        parser.error('Run without -O')
    sdk = args.sdk.resolve()
    out = args.out.resolve()
    linker = sdk / 'sdk/include/generated/s5_plugin.ld'
    if not linker.is_file() or not (sdk / 'tools/build_devkit.py').is_file():
        parser.error('Expected a prepared Luminol checkout with generated headers and linker script')
    if sdk == out or sdk in out.parents or (out.exists() and (not out.is_dir() or any(out.iterdir()))):
        parser.error('Choose a new or empty output directory outside the SDK')
    build, mods = out / 'build', out / 'mods'
    build.mkdir(parents=True)
    mods.mkdir()
    source = prepare(sdk, build)
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(sdk / 'tools'))
    from build_devkit import build_s5p_plugin
    info = build_s5p_plugin(None, source, linker, build, mods)
    path = mods / (NAME + '.s5p')
    data = path.read_bytes()
    magic, abi, entry, size, bss, count, crc, flags = struct.unpack_from('<8I', data)
    if not (magic == 0x33503553 and abi == 3 and entry & 1 and entry < size and not flags
            and len(data) == 32 + size + 4 * count and zlib.crc32(data[32:]) == crc
            and info['max_stack_bytes'] <= 1024):
        raise RuntimeError('Plugin ABI, size, CRC or stack validation failed')
    print('PASS', path.name, len(data), 'bytes, image', size + bss,
          'sha256', hashlib.sha256(data).hexdigest(), flush=True)
    if args.test:
        subprocess.run([sys.executable, '-B', str(ROOT / 'test_arm.py'), str(sdk), str(out)], check=True)


if __name__ == '__main__':
    main()
