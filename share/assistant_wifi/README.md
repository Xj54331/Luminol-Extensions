# S5 互传助手 0.7.2

**先用系统扫码，无需安装本助手。** 在相机互传页按 DISP 显示 Wi-Fi 连接码，用手机系统的扫一扫识别。核对相机网络，系统提示没有互联网时可选择继续使用。确认手机当前 Wi-Fi 为这台相机后，打开手机自带的小米互传，按相机页面提示进行选择和接收。

## 可选快捷入口

Android 11 及以上可安装 `S5-Share-Assistant-0.7.2.apk`。下拉控制中心，编辑快捷开关，添加「S5 Wi-Fi」。以后点击磁贴就能跳转到系统 Wi-Fi 面板。手机系统未开放面板时，助手会尝试打开 Wi-Fi 设置。部分系统可能不提供自定义磁贴。

扫码不便时，打开助手，手动输入自己相机的网络名称与 WPA2 密码。点「交给系统保存并尝试连接」，在系统弹窗核对后确认。若系统未开放此入口，仍可直接从 Wi-Fi 设置中选择网络。保存、尝试连接和下次自动重连均由手机系统控制，**保存成功不代表已经连上**。遇到反复跳回原网络，先确认系统是否允许保留无互联网的连接。

## 作用范围

- 助手只打开系统设置并代填用户主动输入的配置。照片由相机与系统小米互传处理。没有蓝牙传图、扫码、自动启动、后台轮询或联网功能。
- 应用不申请权限。快捷磁贴由系统绑定，服务声明的绑定权限用于限制调用方。输入仅交给解析到的系统设置组件，提交或离开页面时清空，不保存至应用状态、文件或日志。系统保存的网络需从手机 Wi-Fi 设置中手动移除。
- 包名 `cn.lumishare.assist`，与独立蓝牙接收端互不覆盖。无需同时安装两个应用。

## 离线构建和测试

在 Windows PowerShell 7.4 以上版本，进入 `assistant_wifi` 文件夹，设置好 `ANDROID_SDK_ROOT` 和 `JAVA_HOME`。本次使用 Android SDK 平台 36、Build Tools 35.0.0、Windows JDK 24 和 Python 3。

```powershell
./build.ps1
python -B ./test.py --jdk (Join-Path $env:JAVA_HOME 'bin') --apk ../build/android-local/S5-Share-Assistant-0.7.2.apk
```

签名材料和中间产物位于上级 `build/android-local`，禁止打包或分发该目录。构建脚本验证签名和对齐。离线测试检查输入边界、权限、组件和 APK 内容，不连接设备。实际扫码、系统确认弹窗、小米控制中心磁贴和跨网络自动切换仍需手机实测。

Android 文档可查阅[保存 Wi-Fi 配置](https://developer.android.com/develop/connectivity/wifi/wifi-save-network-passpoint-config)与[快捷设置磁贴](https://developer.android.com/reference/android/service/quicksettings/TileService)。
