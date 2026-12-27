from pathlib import Path
import sys
sys.path.insert(0,'tools')
from build_devkit import build_s5p_plugin
d=Path(__file__).resolve().parent
for p in ['build','out/mods']:(d/p).mkdir(parents=True,exist_ok=True)
print(build_s5p_plugin(None,d/'lumicln.c',Path('sdk/include/generated/s5_plugin.ld'),d/'build',d/'out/mods'))
