# Feng Bro Voice Chat

基于 [Mumble](https://github.com/mumble-voip/mumble) 的桌面语音客户端，面向游戏组队和多人频道通话。你可以在频道列表里找到队友，查看连接延迟，并根据周围的噪声调整开麦方式和人声隔离强度。

[下载当前源码](https://github.com/CN-XZF/FengBroVoiceChat/archive/refs/heads/main.zip) · [历史发行版](https://github.com/CN-XZF/FengBroVoiceChat/releases/latest) · [Windows 源码](Windows-R6) · [Linux 源码](Linux-R8)

## 两个平台有什么区别？

| 平台 | 版本 | 音频处理 |
| --- | --- | --- |
| Windows x64 | V2.1 R6 Preset | 支持 DirectML 加速，提供人声隔离预设 |
| Debian 13 amd64 | V2.1 R8 测试版 | 使用 ONNX Runtime 在 CPU 上处理音频，支持 PipeWire、PulseAudio 和 ALSA |

- **频道通话**　双击频道即可切换队伍。客户端显示当前连接延迟，方便排查通话卡顿。
- **麦克风控制**　首次启动时选择是否启用麦克风。可在语音激活和按键说话之间切换，调整触发阈值和语音保持时间。
- **本地人声隔离**　随源码提供模型和运行库。Windows 版在手动选择预设时应用推荐参数，重新打开设置时保留手动调整。

## 获取源码

在 [Releases](https://github.com/CN-XZF/FengBroVoiceChat/releases) 中选择 **Source code (zip)** 或 **Source code (tar.gz)**。一个压缩包包含两个平台的源码、构建脚本和模型。也可以克隆仓库：

```sh
git clone https://github.com/CN-XZF/FengBroVoiceChat.git
cd FengBroVoiceChat
```

两个版本各有一份独立的 `mumble/` 源码树。默认连接目标为 `localhost`，可用于本机调试。如需连接其他主机，请在编译前检查对应平台 `mumble/src/mumble/` 下的连接目标、账号存储键和界面提示，保持主机名一致。

## 从源码构建

### Windows x64

在 Visual Studio 的 x64 开发者 PowerShell 中准备 MSVC、Qt 6、CMake、Ninja、Python 和 vcpkg。以 [Build-Windows.ps1](Windows-R6/windows-kit/Build-Windows.ps1) 为入口，按本机环境设置三个路径参数。

```powershell
cd Windows-R6
.\windows-kit\Build-Windows.ps1 -SourceRoot .\mumble -QtRoot "C:\Qt\6.8.3\msvc2022_64" -VcpkgRoot "C:\vcpkg"
```

### Linux x86-64

建议使用 Debian 13。先按 [Linux 构建指南](Linux-R8/linux-kit/README.md#从源码构建) 安装依赖，再从仓库根目录运行以下命令。首次构建需要联网获取 RNNoise 模型。

```sh
cd Linux-R8
bash linux-kit/build.sh
```

Linux 版仍在测试中。请在目标桌面环境中验证声卡、密钥环和多人通话。

## 许可与致谢

本项目基于 Mumble 修改，保留上游版权和许可声明。请参阅 [Windows 源码许可](Windows-R6/mumble/LICENSE) 和 [Linux 源码许可](Linux-R8/mumble/LICENSE)。模型及第三方运行库的授权说明分别收录在 [Windows isolation](Windows-R6/windows-kit/isolation) 和 [Linux isolation](Linux-R8/linux-kit/isolation) 目录中。
