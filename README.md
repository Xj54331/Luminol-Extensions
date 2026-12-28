# Luminol-Extensions

面向松下 LUMIX S5 的非官方社区扩展，基于 [LumiMod/Luminol](https://github.com/LumiMod/Luminol) 开发。**LumiFrame 0.6.0** 在机内给 JPEG 添加相框、日期或自定义水印。

> 实验版本，适用于初代 DC-S5、V2.90 固件及兼容的 Luminol 插件环境。水印仅处理 6000 × 4000 JPEG。水印会写入照片像素，建议先用测试照片验证。此仓库不含机身固件、个人签名或预编译插件。

## LumiQuick 0.3 快捷控制中心

取景页默认长按删除键 650 毫秒，打开两列三行的悬浮菜单。默认提供视频 LUT、照片 LUT、直出水印、胶片盲拍、构图辅助和更多设置。部分功能需要另装相应插件。方向键或拨轮选择，SET 进入或确认，Q 返回或撤销当前调节，DISP 切换左右位置。半按快门退出，直接退出保留已应用的值。录像中不响应。构图辅助按 SET 循环切换。

**升级需同时更新配套的菜单核心和插件。** 先备份卡根目录的 S5_DK.BIN、S5_UD_A.BIN、S5_UD_B.BIN 和 MODS 目录。以下命令在按本文后续说明准备好 SDK 和链接脚本后，从本仓库根目录执行。使用上游 f1a00ce，其他 SDK 版本的菜单实现可能不兼容。构建脚本在 quick 下生成修改后的 UI 源码，不改写 SDK 源文件。

~~~sh
cd ../Luminol
python ../Luminol-Extensions/quick/make.py
python ../Luminol-Extensions/quick/build.py
python ../Luminol-Extensions/quick/arm_check.py
# Windows 可选菜单回归测试，需将 zig 加入 PATH，或设置 ZIG 为可执行文件路径
python ../Luminol-Extensions/quick/make.py host
cd ../Luminol-Extensions
~~~

将 quick/S5_DK.BIN 放到卡根目录，将 quick/mods/lquick.s5p 放入 MODS，在 MODS/LIST.TXT 末尾添加一行 lquick.s5p，已有则不要重复。旧卡如需移除快捷选图，先从清单删除 cull.s5p 这一行，再移走对应插件。保留其他插件的加载顺序。回退时恢复同一份备份的核心、插件和配置。

六个位置可在 LumiQuick 设置中重新指定。默认「统一入口」会关闭照片和视频 LUT 插件各自的快选键。如需恢复，先切到「独立设置」，再到对应插件重新指定按键。此次仅通过模拟测试，实机表现待验证。

## 视频 LUT 0.3.1 与智能清卡 0.2

先按下方说明安装依赖、准备 SDK 并运行一次水印构建以生成链接脚本。在本仓库根目录执行以下命令。示例使用相邻的 Luminol 源码目录。请勿使用 Python 的 -O 选项，生成器使用断言检查输入。

~~~sh
cd video
python demo.py
python bake.py examples
python vlog.py examples
python lab.py examples
cd ../../Luminol
python ../Luminol-Extensions/video/build.py
python ../Luminol-Extensions/plugins/build_clean.py
cd ../Luminol-Extensions
python video/tests/arm.py
~~~

- 产物分别位于 video/out/mods 和 plugins/out/mods。按下文步骤按需添加 vidlut.s5p 或 lumicln.s5p。请先备份卡和插件清单。
- demo.py 仅首次创建 examples 目录。也可跳过它，给三个生成器传入同一自备目录。01.cube 至 20.cube 为普通 RGB 风格（17³ 或 33³），21.cube 至 24.cube 为直接接收 V-Log 的 33³ 风格。全部使用 0–1 输入。编号决定菜单顺序。示例使用程序生成的色温和曲线，不含第三方 LUT。自备 LUT 可能产生相同结果，80 种不同表的测试只适用于示例。
- 创意视频模式下关闭其他 LUT 监看，进入视频 LUT，在取景页按 AF 模式键，拨轮选风格，左右调强度，下键对比，DISP 收藏，SET 确认。录像时禁止切换。V-Log 的 0% 是柔和 709 转换，前 20 款在转换后叠加，后四款直接拟合至 9³ 硬件表。直出可能永久改变录制颜色，请先试录并检查文件。相关实现参考 [S5 Enhanced](https://github.com/EscapedShark/LUMIX-S5-Enhanced) 的 b08fcd3，见 [许可](video/LICENSE-Enhanced) 和 [Luminol 许可](video/LICENSE-Luminol)。
- **智能清卡会永久删除文件，包括评分照片。** 仅单卡 A、非录像时，先扫描，核对范围与数量后再确认。支持 DCIM 下的 ###_PANA 目录（P 加目录三位数字及四位序号）和 ###XN001 目录（PANA 或 _ANA 加四位序号），仅识别大写 JPG、RW2、MOV、MP4。跳过只读、隐藏、系统、零字节及命名不匹配的文件。每批删除后重新核对，本次升级扩大了扫描范围，请特别检查数量。清理不能撤销，失败时可能只删了一部分。请先用空白测试卡验证。主机模拟可在 SDK 根目录编译运行 cc -Iloader -Isdk/include -Isdk/include/generated ../Luminol-Extensions/plugins/mock.c -o clean-test 。

## 选择样式

0.6 增加雾灰、石墨两种细框及图内签名位置、尺寸设置。

| 菜单样式 | 效果 |
| --- | --- |
| 白框、黑框 | 将画面等比例缩至原宽高的 90%，在四周留边，保留完整构图 |
| 细线白框、暗黑电影 | 边框内加细线或电影风格标记。导入签名后，细线白框显示为「签名白框」 |
| 图内信息 | 在画面下方显示机型或日期。导入签名后显示为「图内签名」 |
| 胶片日期 | 在画面内加入琥珀色日期，可选机型 |
| 纯白签名 | 仅自定义版提供，适合宽幅标志 |

「水印随方向旋转」默认开启。插件独立判断横拍、左右竖拍和倒置，不依赖 LumiSense。它在处理照片时读取机身姿态，无法直接读取成片的 EXIF 方向。姿态不明确时回退到横拍布局。连拍或按下快门后立即转动机身可能导致方向不一致。

## 如何添加自己的水印

### 1. 准备透明 PNG

在本仓库根目录创建 `private` 文件夹，放入你有权使用的图案。用透明背景、清晰实心笔画，避免过细的线条。黑色或白色笔画都可以，插件只读取透明度，颜色由所选样式决定。

| 文件 | 用途 | 建议画布 |
| --- | --- | --- |
| `private/signature.png` | 签名白框、暗黑电影、图内签名 | 448 × 144 像素 |
| `private/wide.png` | 可选的纯白签名 | 512 × 80 像素 |

工具会裁去透明留白，等比缩放并居中，分别转换为 112 × 36 和 128 × 20 的单色点阵。不提供第二张图时，两个位置使用同一图案。请勿使用白底照片或完全不透明的 PNG。

### 2. 准备编译环境

在电脑上安装 Git、Python 3.10+ 和 Arm GNU Toolchain（`arm-none-eabi`，测试使用 13.3.Rel1），将工具链的 `bin` 加入 PATH，或设置环境变量 `S5_ARM_BIN` 指向该目录。

以下命令从本仓库根目录运行。将上游源码放在相邻目录。已有相同版本的 Luminol 工作区时，跳过克隆，按实际路径替换 `../Luminol`。

```sh
git clone https://github.com/LumiMod/Luminol.git ../Luminol
git -C ../Luminol checkout f1a00cefe108e77dedce39d5a93bf28f0a6cbd00
python -m pip install -r requirements.txt
```

### 3. 选择一种方式编译

**使用自己的签名**

```sh
python build.py --sdk ../Luminol --signature private/signature.png
```

**分别设置普通签名和宽幅签名**

```sh
python build.py --sdk ../Luminol --signature private/signature.png --wide private/wide.png
```

**去掉个人水印**时，重新编译无签名版。

```sh
python build.py --sdk ../Luminol
```

成功后使用 `out/mods/lumifrm.s5p`。笔画断裂可在命令末尾加 `--threshold 64`，笔画太粗可试 `--threshold 160`，默认值为 96。每次换图都要重新编译。只把 PNG 放到 SD 卡上不会生效。

**请保护自己的签名。** 自定义图案会嵌入编译产物。请将原图留在 `private/`，不要分享个人版插件、`build/watermark.h` 或编译目录。仓库已默认忽略这些文件。

### 4. 安装到相机

1. 确认已装好兼容的 Luminol。关机取卡，备份卡上原有的 `MODS/LIST.TXT` 和同名插件。
2. 把编译好的 `lumifrm.s5p` 放到卡的 `MODS/` 目录。
3. 在 `MODS/LIST.TXT` 中保留其他插件，确保只有一行启用的 `lumifrm.s5p`。若使用 `lut17.s5p`，将水印插件排在它后面。
4. 安全弹出 SD 卡，装回相机，进入 **Luminol → 直出水印 → 相框 (24MP)**。自定义版可先选「纯白签名」，分别横拍和竖拍一张检查效果。

临时停用时将样式设为「关闭」。回退时关机取卡，恢复备份的插件和清单。首次安装者可移除新增的插件文件及清单行。

## 模拟测试

编译成功后，在同一目录运行以下命令。测试使用合成图像，不连接相机。自定义版会额外检查纯白签名模式。

```sh
python -m pip install numpy unicorn
python tests/lumifrm_arm.py
python tests/lumifrm_rotate.py
```

此公开版尚未完成真机验证。欢迎反馈机型、固件版本、样式和复现步骤。请先移除照片中的定位信息和个人签名。

## 致谢与许可

感谢 LumiMod 及 Luminol 贡献者提供插件框架、照片处理接口和构建工具。[上游开发基线](https://github.com/LumiMod/Luminol/tree/f1a00cefe108e77dedce39d5a93bf28f0a6cbd00) · [MIT License](LICENSE)

本项目独立维护，未经 Panasonic 或 Luminol 官方背书。自定义图片的权利归各自权利人所有。
