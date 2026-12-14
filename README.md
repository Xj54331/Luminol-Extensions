# Luminol-Extensions

面向松下 LUMIX S5 的非官方社区扩展，基于 [LumiMod/Luminol](https://github.com/LumiMod/Luminol) 开发。首个插件 **LumiFrame 0.5.1** 在机内给 JPEG 添加相框、日期或自定义水印。

> 实验版本，适用于初代 DC-S5、V2.90 固件及兼容的 Luminol 插件环境。仅处理 6000 × 4000 JPEG。水印会写入照片像素，建议先用测试照片验证。此仓库不含机身固件、个人签名或预编译插件。

## 选择样式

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
git -C ../Luminol checkout 292e96e3ca043db365a645f96f7a3e82d4d6d6c6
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

感谢 LumiMod 及 Luminol 贡献者提供插件框架、照片处理接口和构建工具。[上游开发基线](https://github.com/LumiMod/Luminol/tree/292e96e3ca043db365a645f96f7a3e82d4d6d6c6) · [MIT License](LICENSE)

本项目独立维护，未经 Panasonic 或 Luminol 官方背书。自定义图片的权利归各自权利人所有。
