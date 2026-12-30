# 互传 0.7.3

初代 DC-S5 V2.90 实验插件。相机在单张回放页通过 Wi-Fi 发送 JPEG，手机使用系统小米互传接收。[安卓助手](assistant_wifi/README.md) 只提供 Wi-Fi 配置入口，可不安装。

## 使用

1. 单张回放按 DISP 让照片编号可见，按 FN2。等「热点已就绪」后核对屏幕上的网络名。独立启动使用 `SHARE-S5-XXXX` 和 WPA2，已经开启的普通 Lab 热点会被复用。
2. 首次连接按 DISP 显示连接码，用手机系统扫码。连接码包含密码，请勿公开。手机提示无互联网时保持连接。后续可选择同名已保存网络。
3. 手机解锁并临时开启小米互传可见性。相机选中目标设备按 SET，再核对卡槽、文件名和大小，按 SET 发出邀请。手机确认后才开始传输。原图会保留 EXIF，可能包含位置。目标不明或自动选片不准时，先取消或手动核对。
4. 结束后恢复手机原有可见范围，在 LUMIX Lab 关闭独立热点。支持单张标准大写 JPG，最大 32 MiB。

若出现 **H42、对端返回 2** 且未弹邀请，先保持 Wi-Fi 连接，关闭再开启手机的小米互传，临时设为所有人可见，解锁等待约 10 秒，再从 FN2 手动选择设备。这一操作曾恢复邀请，返回码的确切原因仍未确认。服务拒绝后插件不会自动重发。

## 构建与回退

采用 [Luminol f1a00ce](https://github.com/LumiMod/Luminol/tree/f1a00cefe108e77dedce39d5a93bf28f0a6cbd00) 和 Arm GNU Toolchain 13.3.Rel1。在仓库根目录按主说明准备相邻 SDK 和生成头文件，再运行以下命令。建议使用 Python 3.12，启用 UTF-8 并保留断言。

~~~sh
python -m pip install -r share/requirements.txt
cd share/camera
python build.py ../../../Luminol
python build_lab.py ../../../Luminol
python arm_native.py
python test_lab_arm.py
python arm_flow.py
python arm_service.py --case code2
~~~

构建时用 Pillow 生成并校验合成测试图。模拟测试使用内存设备和本机回环，不需要个人照片或 SD 卡。构建结果在 `share/camera/mods/`。关机取卡，先备份原插件和加载清单，配套更新 `lumixlab.s5p` 与 `lumishr.s5p`。在 `MODS/LIST.TXT` 中各启用一次，保留其他项目，Lab 排在互传前面。回退时恢复备份文件和原清单。

[来源和许可](NOTICE.md) · [构建依赖](camera/third_party/README.md)
