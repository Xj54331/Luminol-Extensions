# Luminol-Extensions

面向松下 LUMIX S5 的非官方社区扩展，基于 [LumiMod/Luminol](https://github.com/LumiMod/Luminol) 开发。**LumiFrame 0.6.0** 在机内给 JPEG 添加相框、日期或自定义水印。

> 实验版本，适用于初代 DC-S5、V2.90 固件及兼容的 Luminol 插件环境。水印仅处理 6000 × 4000 JPEG。水印会写入照片像素，建议先用测试照片验证。此仓库不含机身固件、个人签名或预编译插件。

## 扩展目录

| 功能 | 说明 |
| --- | --- |
| [互传 0.7.3](share/README.md) | 单张回放按 FN2，连接相机热点后通过小米互传接收原始 JPEG |
| [照片双 LUT 0.1](dual/README.md) | A、B 两层可独立调整强度和顺序 |
| [视频双 LUT 0.4](video/README.md) | 支持普通和 V-Log 输入，取景快选窗按 WB 切换编辑层 |
| [混合变焦 2.7.2](zoom/README.md) | 光学变焦联动裁切，带广角端归位死区 |
| [MP4 Lite](lite/README.md) | 实验性调整指定 4K HEVC 档的码率上限，默认关闭 |

互传组件及配套测试的许可见 [share/NOTICE.md](share/NOTICE.md) 和 [GPL-3.0-only](share/LICENSE)。其他模块沿用各目录的许可声明。

## 平铺菜单 0.4（原 LumiQuick）

取景时默认长按删除键约 0.65 秒，打开两列三行的浮窗。可在「平铺菜单 → 呼出键」改用前 Fn2 或 Q。升级时保留原呼出键和六格布局。录像中不能呼出。

| 操作 | 按键 |
| --- | --- |
| 自定义格子 | 用方向键或拨轮选格，按 WB，选分组并按 SET，再选「绑定整个分组」或单个项目，按 SET 保存 |
| 调整参数 | SET 进入，左右或拨轮调节，SET 确认，Q 撤销 |
| 打开原菜单 | 在分组内按 WB，或选「完整设置」。信息和动作类格子按 SET 会定位到对应行，仍需在原菜单操作 |
| 换页 | 在「平铺菜单 → 平铺页数」设置 1 至 6 页，回到格子界面按 ISO 循环翻页。每页 6 格，最多 36 格 |
| 调整位置或退出 | DISP 切换面板左右位置，Q 返回，半按快门退出并保留当前效果。退出后等配置保存完成再关机 |

例如，安装视频 LUT 后，可以给「视频 LUT」整个分组留一格，再把常调的单个参数放到旁边。也可以在设置里用「编辑第几页」选页，再选择 01–06 的位置。减少页数会保留隐藏页的绑定。默认「统一入口」会关闭兼容的照片和视频 LUT 插件各自的快选键。需要单独设置时，先将「LUT 快捷键」切到「独立设置」。

浮窗从内存中的菜单注册表读取项目，浏览时不扫描 SD 卡。可选项目取决于已加载插件和全局设置。未加载的插件会保留原绑定并显示「未加载」。在一组含 23 个插件的 ARM 模拟测试中，合并重复入口后共 24 组、246 项，其中 99 项可直接调节，147 项定位到原菜单。仓库不包含这套测试卡配置或全部插件。真机显示和按键响应仍待验证。

### 构建与升级

按下文「准备编译环境」安装依赖，将 [Luminol 源码固定到 f1a00ce](https://github.com/LumiMod/Luminol/tree/f1a00cefe108e77dedce39d5a93bf28f0a6cbd00)。从本仓库根目录执行以下命令。Windows 下请将两个仓库放在纯英文路径中，使用 UTF-8 模式运行 Python，确保 `arm-none-eabi` 工具链在 PATH 中。不要启用 Python 的 `-O` 选项。

~~~sh
cd ../Luminol
python tools/sdkgen.py --registry registry/s5_v29.json --out-dir sdk/include/generated
python ../Luminol-Extensions/quick/make.py
python ../Luminol-Extensions/quick/build.py
python ../Luminol-Extensions/quick/arm_check.py
# 可选的 Windows 主机测试，需将 Zig 加入 PATH 或设置 ZIG 为可执行文件路径
python ../Luminol-Extensions/quick/make.py host
cd ../Luminol-Extensions
~~~

构建脚本在 `quick/` 下生成修改后的 UI 源码。ARM 测试模拟菜单服务和按键，无需机身固件或卡镜像。主机测试检查分组枚举、参数撤销、只读保护、子菜单定位和旧版菜单兼容性。

**升级需同时更新配套的菜单核心和插件。** 保留了旧文件名和插件编号。以下步骤适用于已安装兼容 Luminol 的初代 DC-S5 V2.90。

1. 相机关机取卡。先将卡上的 `S5_DK.BIN`、已有的 `S5_UD_A.BIN`、`S5_UD_B.BIN` 及 `MODS/` 备份到电脑。
2. 将 `quick/S5_DK.BIN` 复制到卡根目录，将 `quick/mods/lquick.s5p` 复制到 `MODS/`。确认 `MODS/LIST.TXT` 有且仅有一行 `lquick.s5p`，保留其他插件的加载顺序。
3. 安全弹卡后上机验证。需要回退时恢复备份的核心、插件和原加载清单。0.3 只识别旧六格布局。

## 视频双 LUT 0.4 与智能清卡 0.2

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
