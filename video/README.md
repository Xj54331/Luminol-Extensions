# 视频双 LUT 0.4

适配初代 DC-S5 固件 2.90。先用一段测试视频确认录制文件的颜色。开启直出后，颜色变化可能直接写进视频。

## 选风格

在创意视频模式关闭其他 LUT 监看和辅助，打开「视频 LUT」。如果使用统一快捷入口，可从快捷菜单调整各层参数。若想用取景快选窗，请在独立快捷键设置中启用 AF 模式键或 Fn1。

| 输入 | A 层 | B 层 | 顺序 |
| --- | --- | --- | --- |
| 普通 | 20 种普通风格 | 20 种普通风格 | 可选 A → B 或 B → A |
| V-Log | 20 种还原后调色风格，4 种直接接收 V-Log 的风格 | 20 种普通风格 | 固定先 A 后 B，避免重复还原 |

两层强度独立，每档 25%。B 层跨模式共享，默认 0%。普通模式两层均为 0% 时旁路。V-Log 的 A 层 0% 仍执行柔和 709 还原。旧版普通强度的四个设置编号保持原意，新增的 0% 排在最后。

取景快选窗中，按 **WB** 切换编辑层，拨轮选风格，左右调强度，DISP 收藏，上键跳转到收藏风格。下键临时对比原始画面，再按一次恢复。**对比原始画面时按 SET 会关闭直出。** 正常预览时按 SET 保存，按 Q 取消修改。录像期间锁定切换。HLG 与回放不处理。

## 合成示例与测试

先按[根目录说明](../README.md)准备 SDK、生成链接脚本、安装 Python 依赖并将 Arm 工具链加入 PATH。下面从仓库根目录执行，假定 Luminol 源码在同级目录。使用一个全新的工作副本，避免替换自己的色表。不要用 Python 的 -O 选项。

```sh
cd video
python demo.py
python bake.py examples
python vlog.py examples
python lab.py examples
cd ../../Luminol
python ../Luminol-Extensions/video/build.py
cd ../Luminol-Extensions
python video/tests/arm.py
```

示例全部由数学曲线生成。也可以跳过 demo.py，把三个生成脚本的 examples 参数换成同一份有使用权的本地目录。文件 01.cube 至 20.cube 为普通 RGB 风格，支持 17³ 或 33³。21.cube 至 24.cube 直接输入 V-Log，要求 33³。测试中的 80 种互异输出只适用于合成示例。

构建脚本检查 729 个硬件节点的覆盖范围和唯一性，生成 index.inc。调整参数时，插件通过定点三线性插值把两层合成为一张 9³ 色表，取景和录制时提交已合成的表。普通与 V-Log 各自使用双缓冲。若有一套待更新缓冲仍被使用，保留原设置。

ARM 模拟检查旧版 80 组普通风格、120 组 V-Log 设置、140 组双层输出、手动取消、录制锁定、参数保存和缓冲占用。构建产物在 video/out/mods/vidlut.s5p。模拟通过仍需真机验证显示与实际录制颜色。

相关授权见 [S5 Enhanced](LICENSE-Enhanced) 和 [Luminol](LICENSE-Luminol)。
