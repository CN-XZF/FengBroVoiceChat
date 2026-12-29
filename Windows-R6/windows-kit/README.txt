Feng Bro Voice Chat | Windows x64
这份补丁包含本地项目截至 2026-12-14 的累计改动，含此前未提交的修改和程序图标。它不是完整的上游源码包。

1. 使用 base-commit.txt 中列出的 Mumble Git 提交及其子模块，在干净工作树根目录运行 git apply --binary FengBro.patch。已有改动的本地工程无需再次应用。
2. 本次使用 MSVC 14.44、Qt 6.8.3、CMake、Ninja、vcpkg x64-windows 的 Release 工程，构建目标为 mumble，输出 build/mumble.exe。具体配置见 build-options.txt。
3. 准备部署目录，包含对应的 Qt 平台、TLS、SQLite、音频、VC 等运行 DLL 和插件。不要在目录内放入用户配置、证书或数据库。bundle.py 会打包目录中除 .exe 外的文件，并自动加入刚生成的客户端和上游 LICENSE。
4. 在此文件夹运行 python bundle.py "部署目录" "Mumble 源码根目录" "." 生成 runtime.zip。
5. 编译启动器时使用 .NET Framework 4.x 的 csc.exe，将下面命令的 SRC 换成源码根目录。
csc.exe /target:winexe /platform:x64 /optimize+ /r:System.IO.Compression.dll /r:System.Windows.Forms.dll /win32icon:"SRC\src\mumble\fengbro.ico" /resource:runtime.zip,runtime.zip /out:FengBroVoiceChat.exe SingleFileLauncher.cs

启动器会在本机 LocalAppData 下创建 FengBroVoiceChat\Runtime\版本目录。每次启动校验文件，缺失或损坏时自动恢复。配置文件沿用 FengBro\FengBroVoiceChat 目录。开源版权、许可证和第三方依赖信息可在客户端的帮助菜单中查看。

Apple 风格版本
登录页每 5 秒向固定服务器请求一次 UDP 延迟，3 秒内没有收到回复时显示暂无数据。强制 TCP 或使用代理时仅在连接后显示延迟。进入频道后直接使用客户端的协议回包计时，优先展示近期 UDP 延迟，必要时显示 TCP 数据，断开后归零为空状态。
默认使用语音激活、振幅检测、0.40 秒语音保持、两项阈值 59.5%（按截图估算）、40 kb/s、10 ms、允许低延迟模式、最大放大 40 倍、Speex 混合回声消除和 -60 dB Speex 降噪。使用默认音频设备，不启用独占。已保存的自定义值优先。设置 → 音频输入 → 恢复本页默认值 → 应用，可恢复本页整套配置。

频道树修复版使用透明的分支背景，遮盖旧版主题给多层频道和用户列表添加的深色或白色底块。

Windows 自适应版
音频输出默认延迟 10 毫秒，即 1 个 10 毫秒帧。保留已有用户显式保存的输出设置。WASAPI 的硬件缓冲容量由 Windows 驱动决定。
外观默认跟随系统，可在设置 → 界面里手动选择浅色或深色。首次运行会将上一版强制保存的浅色恢复为自动。
首次启动先由应用提示是否启用麦克风。权限选择记录在用户配置目录的 voice-options.ini 中。仅收听不会启动输入线程。普通 Win32 桌面应用共享 Windows 麦克风隐私开关，客户端不会写入系统隐私设置。设置 → 音频输入中可以更改应用选择或打开系统隐私设置。
