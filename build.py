"""Build LumiFrame in an isolated directory using a local Luminol checkout."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
from PIL import Image, ImageOps

ROOT = Path(__file__).resolve().parent


def read_mask(path):
    with Image.open(path) as image:
        if image.format != 'PNG' or getattr(image, 'is_animated', False):
            raise ValueError('Use a static transparent PNG.')
        alpha = image.convert('RGBA').getchannel('A')
        if alpha.getextrema()[0] > 0 or not alpha.getbbox():
            raise ValueError('Use a transparent background with a visible mark.')
        return alpha.crop(alpha.getbbox())


def mask_data(alpha, width, height, threshold):
    if alpha is None:
        return '0'
    scaled = ImageOps.contain(alpha, (width, height), Image.Resampling.LANCZOS)
    canvas = Image.new('L', (width, height))
    canvas.paste(scaled, ((width-scaled.width)//2, (height-scaled.height)//2))
    packed = bytearray(width * height // 8)
    for i, value in enumerate(canvas.tobytes()):
        if value >= threshold:
            packed[i//8] |= 1 << (i%8)
    if not any(packed) or all(v == 255 for v in packed):
        raise ValueError('Blank or solid mask. Check transparency and --threshold.')
    return ','.join(map(str, packed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True, help='Luminol source root')
    parser.add_argument('--signature', type=Path, help='Transparent signature PNG')
    parser.add_argument('--wide', type=Path, help='Optional second PNG for the wide white signature')
    parser.add_argument('--threshold', type=int, default=96, help='Alpha cutoff, 1 to 255')
    args = parser.parse_args()
    if not 1 <= args.threshold <= 255 or (args.wide and not args.signature):
        parser.error('Use a threshold of 1..255. --wide requires --signature.')
    sdk = args.sdk.resolve()
    if not (sdk/'tools/build_devkit.py').is_file():
        parser.error('Point --sdk at the root of a Luminol checkout.')
    sys.path.insert(0, str(sdk/'tools'))
    from build_devkit import build_s5p_plugin
    a = read_mask(args.signature) if args.signature else None
    b = read_mask(args.wide) if args.wide else a
    header = f"""#define HAS_MARK {int(a is not None)}
#define SIG_W 112u
#define SIG_H 36u
#define SIG_STRIDE 14u
#define CAPS_W 128u
#define CAPS_H 20u
#define CAPS_STRIDE 16u
static const uint8_t signature_mask[SIG_H*SIG_STRIDE] = {{{mask_data(a,112,36,args.threshold)}}};
static const uint8_t wide_mask[CAPS_H*CAPS_STRIDE] = {{{mask_data(b,128,20,args.threshold)}}};
"""
    build = ROOT/'build'
    out = ROOT/'out/mods'
    build.mkdir(exist_ok=True)
    out.mkdir(exist_ok=True, parents=True)
    generated = sdk/'sdk/include/generated'
    if not (generated/'s5_plugin.ld').is_file():
        subprocess.run([sys.executable, sdk/'tools/sdkgen.py', '--registry',
                        sdk/'registry/s5_v29.json', '--out-dir', generated], check=True)
    (build/'watermark.h').write_text(header, encoding='ascii')
    for name in ('lumifrm.c', 'lumisens_pose.h'):
        shutil.copyfile(ROOT/'plugins'/name, build/name)
    build_s5p_plugin(None, build/'lumifrm.c', generated/'s5_plugin.ld', build, out)
    print('Custom signature' if a is not None else 'No signature', out/'lumifrm.s5p')


if __name__ == '__main__':
    main()
