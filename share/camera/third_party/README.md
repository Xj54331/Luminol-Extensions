# LumiShare 依赖说明

## BearSSL 0.6

插件使用 [BearSSL](https://www.bearssl.org/#download-and-installation) 提供的 P-256、HMAC_DRBG、HKDF-SHA256、AES-CTR 和 GCM 实现。采用 [MIT 许可](bearssl-0.6/LICENSE.txt)。发放源码、二进制或包含该插件的压缩包时，请一并提供原始版权和许可全文。

- 获取自 Debian [bearssl_0.6+dfsg.1.orig.tar.xz](https://deb.debian.org/debian/pool/main/b/bearssl/bearssl_0.6+dfsg.1.orig.tar.xz)。
- 下载包的 SHA-256 与 [Debian 源码描述文件](https://deb.debian.org/debian/pool/main/b/bearssl/bearssl_0.6+dfsg.1-6.dsc) 所列值一致。
- SHA-256 为 `102a625bd8f6155260867a50c508df8d8c3f796985dd744df1a68e5cd1a79004`。
- `bearssl-0.6/` 只保留原包中的许可证、头文件和构建清单需要的源文件，逐文件内容未改动。未引入 Debian 的额外补丁。完整文件清单由上一级 `build_crypto.py` 的构建函数和两个头文件路径确定。
- `freestanding/` 和 `s5_memory.c` 是插件编译适配代码。前者仅补充裸机编译器缺少的标准头文件，后者仅在 ARM 裸机目标实现内存操作。电脑测试使用操作系统的标准库。

## 使用条件和验证

`crypto.h` 为单会话同步接口。所有调用由同一个任务串行驱动。调用者负责取得经验证的新鲜系统随机种子，另加每次加载独有的上下文。仅凭计时器或设备序列号不能满足随机种子要求。每次邀请后清理会话状态，插件卸载时清理全部状态。互操作只验证原有公开协议实现的数据格式与功能正确性，不凭临时密钥判断对方身份。传图仍需用户选择设备并获得手机明确同意。

以下指令从插件目录运行，测试使用同一工程中的 anDrop Python 参考实现和临时合成数据。Windows 主机测试需要 Zig 和安装了 cryptography 的 Python，ARM 测试还需 SDK、ARM GNU Toolchain、pyelftools、capstone 和 Unicorn。

~~~powershell
python -B test_crypto.py zig
python -B test_crypto_arm.py $sdk
~~~

两组测试分别加载电脑动态库和经 SDK 重定位处理的 Thumb 指令。二者均在进程内与原始 Python 会话代码交换数据，不连接手机、不发起邀请、不读写 SD 卡。单元测试用的随机种子来自电脑，不能据此认定相机网络服务已成功提供随机种子。
