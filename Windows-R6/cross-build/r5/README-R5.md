# R5 验证范围

在用户提供的优化版源码上修改。已使用 Windows x64 MinGW-w64 和 Qt 6.9.2 对变更涉及的七个 C++ 编译单元进行语法和类型检查。未在 Windows 上完成整机运行验证。请在目标设备核对凭据保存及登录、真实麦克风录音、DirectML 推理事件和资源占用。未承诺 GPU 比 CPU 更快。

- fixtures.cpp 检查三秒 WAV 编码、录制期间输入清零、静音拒绝、凭据键隔离、显卡选择和合成事件过滤。
- gpu_contract.cpp 使用 ONNX Runtime 1.24.4 的 CPU 会话，核对执行提供程序分配与实际事件。额外比对十帧及重置前后的输出，不能代替 DirectML 实机测试。
- bench.cpp、worker.cpp 记录五个 AI 档的 CPU 耗时、静音及重连检查。Linux Qt 6，依赖 libopus、smallft.cpp 和 ONNX Runtime。测试输入准备见 cross-build/v2/TEST.md，不包含个人音频。VoxLock 在此环境仍有超预算风险。
- sqltest.py 在解压根目录通过 PySide6 6.9.2 的 SQLite 插件验证真实导入 SQL、只读读取、数据库备份、去重、排除密码和回滚。测试数据由脚本生成。未使用真实用户数据库。
- 旧版 cross-build/v2、cross-build/v21 是历史记录。构建本版请使用根目录 BUILD.md 和 windows-kit。
