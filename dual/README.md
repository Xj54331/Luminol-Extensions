# 照片双 LUT 0.1

面向初代 LUMIX DC-S5、固件 V2.90、Luminol ABI v3。扩展使用原照片 LUT 插件的标识和文件名 `lut17.s5p`，在 JPEG 直出时按顺序应用两层色表。视频直出由独立的视频插件处理。

## 试拍

1. 将有权使用的色表按原插件支持的格式放入卡内 `LUT` 目录。可选 17³、33³ S5L 和上游支持的文本格式。文本表首次转换可能写入 `LUT/CACHE`。替换同名色表后刷新列表。
2. 在「Luminol → LUT」打开照片直出。原有 LUT 和强度沿用到 A 层，B 层起初关闭。先尝试仅开 A，再给 B 设较低强度。
3. 「叠加顺序」支持 A → B 和 B → A。强度各自按 5% 调节，范围为 0–100%。「旁路」可保留选表与强度，方便对比。关闭选表会清除该层选择。
4. 如果启用了插件独立快选，在快选中按 Q 切换 A/B，拨轮或上下换表，左右调强度，SET 收起。统一快捷入口可能会接管独立快选键。

两层会按顺序先合成一张表，混用 17³ 和 33³ 时使用 33³ 输出。实时预览为 9³ 近似结果，以实际生成的 JPEG 为准。每层的输入色彩空间需与上一阶段输出相符，避免重复应用 V-Log 转换。源表最多缓存 3 份，约 430 KiB，另需工作区和文本解析临时内存。创意视频模式会让出照片快选和照片实时预览。

## 编译和验证

上游基线为 [LumiMod/Luminol f1a00ce](https://github.com/LumiMod/Luminol/tree/f1a00cefe108e77dedce39d5a93bf28f0a6cbd00)。准备包含生成头、`sdk/include/generated/s5_plugin.ld` 和原始 `plugins/lut17.c` 的完整源码树。参考环境为 Python 3.12、Arm GNU Toolchain 13.3.Rel1，`arm-none-eabi-*` 需在 PATH 中。从扩展仓库根目录执行，将 SDK 路径换为自己的位置，输出目录须为空或尚未创建。

```sh
python -m pip install -r requirements.txt
python -B dual/build.py --sdk ../Luminol --out out/dual --test
```

构建脚本对换行符归一化后的上游源码做 SHA-256 校验，在输出目录应用 `lut17.patch` 并结合 `dual.h` 编译。上游目录保持原样。遇到哈希不匹配时请核对上游版本，移植到其他版本前应逐段复核补丁。输出为 `out/dual/mods/lut17.s5p`。

测试使用 Unicorn、合成色表和虚拟文件系统，覆盖 17³/33³ 混合、顺序和旁路、729 个预览节点、NV16 片段、缓存、缺失与损坏文件、配置恢复、模式切换与卸载。脚本不访问相机或 SD 卡。实际色彩、连拍与内存占用仍需实机核对。

## 安装和回退

在备用卡上测试。关机并备份原有 `MODS/lut17.s5p`、清单及插件配置，只替换同名文件，保留原有加载顺序和单条清单记录。固定曝光和白平衡，分别试拍 A、B、A → B、B → A 并检查结果。回退时关机还原原插件和备份配置。

## 来源和许可

基于 [LumiMod/Luminol 的 lut17.c](https://github.com/LumiMod/Luminol/blob/f1a00cefe108e77dedce39d5a93bf28f0a6cbd00/plugins/lut17.c)，保留 LumiMod [MIT 许可](LICENSE)。本目录不包含任何用户 LUT、相机固件或已编译插件。
