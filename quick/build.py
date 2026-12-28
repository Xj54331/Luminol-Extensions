from pathlib import Path as P
import sys
sys.path.insert(0,'tools')
from build_devkit import build_s5p_plugin
d=P(__file__).resolve().parent
for f in ['mods','build']:(d/f).mkdir(exist_ok=True)
build_s5p_plugin(None,d/'lquick.c',P('sdk/include/generated/s5_plugin.ld').resolve(),d/'build',d/'mods')
