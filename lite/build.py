"""Build only this experimental v_patch with an existing, read-only Luminol SDK."""
from pathlib import Path
import argparse
import os
import sys
import hashlib
sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", required=True, type=Path)
    parser.add_argument("--arm-bin", type=Path)
    args = parser.parse_args()
    sdk = args.sdk.resolve()
    arm = args.arm_bin.resolve() if args.arm_bin else None
    ld = sdk / "sdk/include/generated/s5_plugin.ld"
    if not ld.is_file():
        parser.error("Prepare the Luminol SDK and its linker script first.")
    sys.path.insert(0, str(sdk/"tools"))
    from build_devkit import build_s5p_plugin
    # Relative file names allow GNU Arm Embedded to work in a Chinese path.
    os.chdir(HERE)
    for directory in ("build","mods"):
        Path(directory).mkdir(exist_ok=True)
    info = build_s5p_plugin(arm, Path("v_patch.c"), ld, Path("build"), Path("mods"))
    print("SHA-256", hashlib.sha256(Path(info["path"]).read_bytes()).hexdigest())

if __name__ == "__main__":
    main()
