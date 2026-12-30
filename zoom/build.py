# SPDX-License-Identifier: MIT
"""Build and optionally test hzoom outside the supplied Luminol SDK."""
import argparse
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parent
NAME = 'hzoom'


def prepare(sdk, build):
    target = build / 'hzoom.c'
    shutil.copyfile(ROOT / 'hzoom.c', target)
    (build / 'hzoom_inc').mkdir()
    header = Path('hzoom_inc/s5_hzoom_logic.h')
    shutil.copyfile(ROOT / header, build / header)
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
        subprocess.run([sys.executable, '-B', str(ROOT / 'test_return.py'), str(out)], check=True)


if __name__ == '__main__':
    main()
