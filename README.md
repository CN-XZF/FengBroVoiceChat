# Feng Bro Voice Chat

基于 Mumble 的桌面语音客户端。两个版本各自保留独立的源码、构建脚本和依赖文件。

| 平台 | 版本 | 构建说明 |
| --- | --- | --- |
| Windows x64 | V2.1 R6 Preset | [Windows 构建指南](Windows-R6/windows-kit/README.txt) |
| Debian 13 amd64 | R8 | [Linux 构建指南](Linux-R8/linux-kit/README.md) |

## 本地构建

在对应平台目录中按构建指南准备依赖。客户端默认连接本机（`localhost`）。如需连接其他主机，编译前请在对应版本的 `mumble/src/mumble` 中统一修改连接、账号和错误提示使用的主机名。

各组件的许可及第三方声明保留在对应源码和依赖目录内。
