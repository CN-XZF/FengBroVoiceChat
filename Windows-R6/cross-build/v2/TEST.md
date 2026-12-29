# V2 本地验证

Linux x64 下实测。Windows 发布包使用 MinGW-w64 交叉编译。脚本中的绝对路径仅用于记录本次构建，原生 Windows 构建见源码包根目录 BUILD.md。运行测试需另备样本，包内没有录音。isolation/ 模型与动态库从 windows-kit 复制，Linux 测试将 Windows DLL 换成 libonnxruntime.so 1.24.4。

- bench.cpp 和 bench.log 直接调用客户端的测试函数。按常规、Nearfield Fast、Best、VoxLock、PureVox 环境及声纹顺序排列。60 次为短时吞吐测试，超时数随机器负载变化。常规模式只测 Opus，不测麦克风、Speex、网络或播放。
- test.cpp、log 和 measure.py 以 48 kHz PCM16 单声道混合语音 test.raw 运行，取前 2 秒互相关的峰值，计算模型样本时差后加两块工作缓冲。latency.log 依次记录模式号、模型采样点偏移、含缓冲毫秒数、输出标准差。live.cpp 和 live.py 按每 10 ms 一次送入实际异步工作线程，预热后对比输入与输出。worker.cpp 用同样的数据另存为 mix.raw 测静音、断开及重连。模式 1–5 顺序同上，不含常规。
- 自备两条至少 14 秒的 48 kHz 单声道 float32 小端语音文件，命名为不同的 .f32 文件，运行 python3 real.py 1 生成 test.raw 和 ref.wav。此轮使用 LibriSpeech 3436-172162-0000 和 5703-47212-0000。使用 g++ 和 Qt 6 开发包编译测试，包含 src/mumble、其 isolation 目录、3rdparty/smallft、Opus，链接 smallft.cpp、Qt6Widgets、Qt6Gui、Qt6Core 和 libopus。除 test.cpp 已直接包含实现外，工作线程和延迟测试须一起编译 isolation/Isolation.cpp。
- dup.cpp 的参数是上述两个 .f32 文件。经两次独立 Opus 编解码的模拟语音，副本音量约为主路的 31%，另加反射和 7 个采样点偏移。results 中非负编号为毫秒时差，-1 是两路独立，-2 是副本叠加另一人，-3 是同等音量原声。220 ms 超出搜索范围，仍可能有少量误匹配。eight.cpp 覆盖八路、200 ms、混合声道和不齐帧。CPU 耗时含测试循环，不代表整机占用。
- test.hlsl 来自 ChannelOverlapGpu.h。用 glslangValidator -D -S comp -V --shift-ssbo-binding comp 1 -e main test.hlsl 编译，再用 Vulkan 软件驱动运行 check.cpp 验证 401 个滞后位置。未验证 Windows DirectX 驱动、DirectML 推理及真实 GPU 速度。
- cross、cmd 用于已有交叉构建目录中的增量编译。pe.log 是包内 PE 架构和相互导入检查的文件数。未对比 Windows 后台资源占用，未进行现场多人串音或端到端通话测试。
