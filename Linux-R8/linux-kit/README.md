# Feng Bro Voice Chat 2.1 R8 · Linux x86-64 测试版

## 安装与运行

在 Debian 13 amd64 桌面系统的下载目录运行

    sudo apt install ./FengBro-R8-Linux-amd64.deb
    fengbro

也可在应用菜单中打开 Feng Bro 语音。首次启动选择是否启用麦克风。使用证书登录前请核对本机证书身份。记住密码使用桌面的 Secret Service（如已解锁的 GNOME Keyring），服务不可用时请手动输入。卸载程序使用 sudo apt remove fengbro，个人配置及密钥环条目可能保留。

支持 PipeWire、PulseAudio 和 ALSA 后端。请在设置中选择输入及输出设备。人声隔离使用随包的 ONNX Runtime 1.24.4 CPU 运行库，未启用 Windows DirectML。录制声纹前请确认麦克风可用，妥善保管本地声纹 WAV。建议在自己的设备上运行语音延迟测试。模型处理耗时与网络及端到端通话延迟不同。

本包面向 Debian 13，其他发行版的 Qt、Poco 和 protobuf ABI 可能不兼容。图形启动检查使用 X11 虚拟显示器。Wayland、真实声卡、密钥环、服务器登录和多人通话尚需实机验证。此版本沿用 R8 音频逻辑，未加入额外的首字补偿。

## 从源码构建

解压源码后在包含 mumble 和 linux-kit 的目录运行以下命令。首次构建需要联网获取 RNNoise 模型。默认两个编译任务，内存有限时可改用 JOBS=1 bash linux-kit/build.sh。

    sudo apt update
    sudo apt install build-essential cmake ninja-build pkg-config python3 qt6-base-dev qt6-base-dev-tools qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools qt6-svg-dev libqt6sql6-sqlite libgl-dev libopengl-dev libx11-dev libxi-dev libxext-dev libasound2-dev libssl-dev libprotobuf-dev protobuf-compiler libspdlog-dev libcli11-dev libpoco-dev nlohmann-json3-dev libutfcpp-dev libsndfile1-dev libopus-dev libspeexdsp-dev libsecret-1-dev libpipewire-0.3-dev libpulse-dev ca-certificates
    bash linux-kit/build.sh

输出为 FengBro-R8-Linux-amd64.deb。linux-kit/isolation 包含预训练模型、Linux x64 运行库、校验和与授权文件。Mumble 授权见 mumble/LICENSE。cross-build/r8 为历史研发测试资料，Linux 本地处理测试记录见 linux-kit/bench.log。
