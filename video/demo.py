"""Generate reproducible sample cubes only in a fresh directory."""
from pathlib import Path
import numpy as np
from vlog import restore

root = Path("examples")
root.mkdir()
for i in range(1,25):
    n = 17 if i <= 20 else 33
    x = np.indices((n,n,n))[::-1].reshape(3,-1).T / (n-1)
    if i > 20:
        x = restore(x)/255
    warmth = ((i-1)%5-2)*.045
    gamma = [.65,.82,1.19,1.4,1.02][(i-1)//5]
    rgb = np.clip(x**gamma * [1+warmth,1,1-warmth],0,1)
    np.savetxt(root/f"{i:02}.cube",rgb,header=f"LUT_3D_SIZE {n}",comments="",fmt="%.7f")
