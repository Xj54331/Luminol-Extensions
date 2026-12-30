# 互传 · LumiShare 0.7.3

互传实验版使用 GPL-3.0-only，见 [LICENSE](LICENSE)。Lyra 消息与传输实现基于 [anDrop 37d61f6](https://github.com/TakeruF/androp/tree/37d61f60043aa46a5b22a6bd0751570c8afdd783)，Copyright (c) 2026 anDrop contributors。上游致谢见 [原始说明](vendor/pinned/NOTICE.md)。协议格式参考 [TabletConnect](https://github.com/E7G/TabletConnect/blob/ee07bd5576b20cb2f880dc302116da4435b755e5/app/src/main/java/local/tabletshare/lyra/LyraProtocol.java)。插件将消息读写适配到 S5 SDK，使用 [BearSSL 0.6](camera/third_party/README.md)，其源码保留 [MIT 许可](camera/third_party/bearssl-0.6/LICENSE.txt)。

[Luminol](https://github.com/LumiMod/Luminol) 的配套 LUMIX Lab 插件保留原项目 MIT 许可，Copyright (c) 2026 LumiMod，见 [LAB-LICENSE.txt](camera/LAB-LICENSE.txt)。本版通过 camera/build_lab.py 加入互传热点启动、就绪判断和限时二维码接口，具体适用版本见 [测试说明](README.md)。

内置 SAMPLE.JPG 为合成测试图。回放页按 FN2 可请求热点、查找设备并读取回放编号，后台不会自动发图。发送原片需要核对文件和设备并确认邀请，手机同意后才读取 JPEG 内容。文件名与大小会用于邀请，原图保留 EXIF。插件不修改或删除原片。

可选安卓助手仅调用系统 Wi-Fi 配置界面，不收发图片。相机插件通过 Wi-Fi 与兼容的系统互传接收端通信。
