"""Build from the Luminol root after generating the demo or user-supplied banks."""
from pathlib import Path
import re
import sys

sys.path.insert(0, 'tools')
from build_devkit import build_s5p_plugin

d = Path(__file__).resolve().parent
for p in ['build', 'out/mods']:
    (d / p).mkdir(parents=True, exist_ok=True)

# Translate canonical (Y,U,V) lookup coordinates to the hardware bank order.
bank = (d / 'bank.inc').read_text(encoding='utf8')
points = bank.partition('points[729][3]={')[2].partition('};')[0]
nodes = [tuple(map(int, p)) for p in re.findall(r'\{(\d+),(\d+),(\d+)\}', points)]
order = {point: pos for pos, point in enumerate(nodes)}
grid = [(y, u, v) for y in range(0, 257, 32)
        for u in range(0, 257, 32) for v in range(0, 257, 32)]
if len(nodes) != len(grid) or set(order) != set(grid):
    raise ValueError('Unexpected LUT grid. Regenerate bank.inc with bake.py.')
indices = ','.join(str(order[point]) for point in grid)
(d / 'index.inc').write_text('static const uint16_t index9[729]={' + indices + '};\n', encoding='ascii')
print(build_s5p_plugin(None, d / 'vidlut.c', Path('sdk/include/generated/s5_plugin.ld'),
                       d / 'build', d / 'out/mods'))
