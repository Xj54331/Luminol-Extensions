# SPDX-License-Identifier: GPL-3.0-only
"""Generate a local, deterministic JPEG from a synthetic gradient only."""
from pathlib import Path
import hashlib
import io
from PIL import Image

SHA = "f6c1c47202f3723a3aca7c767373b1964828710fbdb2a0e2f65eb9be856f1829"


def ensure_sample():
    target = Path(__file__).resolve().with_name("SAMPLE.JPG")
    buf = io.BytesIO()
    Image.linear_gradient("L").resize((640, 480)).convert("RGB").save(
        buf, format="JPEG", quality=88, subsampling=2)
    data = buf.getvalue()
    if len(data) != 12246 or hashlib.sha256(data).hexdigest() != SHA:
        raise RuntimeError("Unexpected Pillow JPEG output, try Pillow 12.2.0")
    if not target.exists():
        with target.open("xb") as stream:
            stream.write(data)
    if target.is_symlink() or target.read_bytes() != data:
        raise RuntimeError("Existing SAMPLE.JPG differs, refusing to replace it")
    return target


if __name__ == "__main__":
    ensure_sample()
    print("Verified synthetic JPEG", SHA)
