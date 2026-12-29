# Feng Bro V2.1 R6 完整源码

本轮功能说明见 使用说明.txt，验证范围见 cross-build/r5/README-R5.md。只交付源码与构建所需依赖。当前版本未在 Windows 实机试运行。

基准 162f42805ce095c37ab57f1d81ba92cdb31bbac5。完整源码包已含 6 个子模块和全部改动，无需应用补丁。若使用补丁包，请在该基准的干净仓库中执行 git submodule update --init --recursive 和 git apply --binary FengBro.patch。

## 构建
在 VS 2022 x64 Native Tools 命令行中设置 VCPKG_ROOT 和 Qt6_DIR，准备原工程的 x64-windows 依赖及 Qt 6.8.3，切换到源码根目录。以下命令从原构建选项生成，尚未在 Windows 验证。若缺少依赖请参阅 docs/dev/build-instructions 和 dependencies.json。

完整源码解压后在解压根目录的 x64 开发者 PowerShell 中运行 `./windows-kit/Build-Windows.ps1 -SourceRoot ./mumble -QtRoot C:/Qt/6.8.3/msvc2022_64 -VcpkgRoot C:/vcpkg`。请使用实际安装路径。打包结果写入 windows-kit/dist。

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows -DQt6_DIR="%Qt6_DIR%" -Dasio:BOOL=OFF -Dbenchmarks:BOOL=OFF -Dbundle-qt-translations:BOOL=OFF -Dbundled-rnnoise:BOOL=OFF -Dbundled-speex:BOOL=OFF -Dclient:BOOL=ON -Dcrash-report:BOOL=ON -Ddebug-dependency-search:BOOL=OFF -Ddisplay-install-paths:BOOL=OFF -Delevation:BOOL=OFF -Dg15:BOOL=OFF -Dgkey:BOOL=ON -Djackaudio:BOOL=ON -Dlto:BOOL=ON -Dmanual-plugin:BOOL=ON -Doptimize:BOOL=OFF -Doverlay:BOOL=OFF -Doverlay-xcompile:BOOL=ON -Dpackaging:BOOL=OFF -Dplugin-callback-debug:BOOL=OFF -Dplugin-debug:BOOL=OFF -Dplugins:BOOL=OFF -Dportaudio:BOOL=ON -Dqssldiffiehellmanparameters:BOOL=ON -Dqtspeech:BOOL=OFF -Drnnoise:BOOL=OFF -Dserver:BOOL=OFF -Dskip-msi-rebuild:BOOL=OFF -Dstatic:BOOL=OFF -Dsymbols:BOOL=OFF -Dtests:BOOL=OFF -Dtracy:BOOL=OFF -Dtranslations:BOOL=ON -Dupdate:BOOL=ON -Duse-pkgconf-install-paths:BOOL=OFF -Duse-timestamps:BOOL=ON -Dwarnings-as-errors:BOOL=OFF -Dwasapi:BOOL=ON -Dxboxinput:BOOL=ON -Dzeroconf:BOOL=OFF
cmake --build build --target mumble
```

部署和单文件启动器见随附 README.txt。也可在 VS x64 开发者 PowerShell 中调用随附的 Build-Windows.ps1。该脚本要求已安装 MSVC x64、Qt 6.8.3 MSVC x64、CMake、Ninja、Python 和 vcpkg x64-windows 依赖。该文件记录原补丁历史。本次将混合布局更新为“频道与聊天”。最左为快捷操作栏，频道列表上方为语音控制，右侧为共享消息记录及输入框。标题指示发送目标，消息记录按时间混排。已保存的其他布局可在设置的界面页切换。新版 SVG 图标和示意图在 themes/Default 下，部署需带上 Qt SVG 图标插件和相应运行库。设置窗口按分类和标签页组织，重置菜单保留撤销分类修改、恢复分类默认及全部重置操作。已删除固定主题下的外部主题选择器和停用的服务选项，只有一个音频后端时隐藏后端选择。Windows 主窗口将标题栏与菜单合并，主窗口、设置、连接、常用弹窗及 Qt 向导和浮动工具窗统一采用 10 个逻辑像素的圆角，最大化和全屏时恢复直角，常用弹窗使用统一标题栏，系统原生对话框保留原有行为。Qt 离屏检查验证了窗口轮廓，仍需在 Windows 核对实际显示、标题栏和拖动缩放。注册入口位于左侧昵称旁，仅在连接后对未注册用户显示，并遵守服务器权限与客户端证书要求。聊天框改用原生占位文本，按字体、边框和内边距计算高度，修复底部裁切。频道右键菜单按点击对象匹配权限回包，仅获临时建频道权限时锁定临时选项。按住 Shift 右键可核对频道 ID、注册状态和权限掩码。麦克风的降噪与音质页增加寝室防串音和人声清晰，默认关闭。推荐近讲耳麦、语音激活、标准档。保留原有登录页 5 秒探测，延迟等级变化时才重新应用状态样式。未新增轮询。界面和后台资源占用待 Windows 实测，本包不含客户端 EXE。
