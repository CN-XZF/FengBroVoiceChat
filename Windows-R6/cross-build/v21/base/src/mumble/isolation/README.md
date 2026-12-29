Feng Bro Voice Chat  |  Windows x64 测试版

解压整个文件夹，再运行 FengBroVoiceChat.exe。请保留旁边的 isolation 目录和动态库。需 Microsoft Visual C++ x64 运行库。此版未签名，使用 MinGW-w64 GCC 14.2、Qt 6.9.2 交叉编译，尚未在 Windows 实机运行。

一、先测自己的电脑
进入 设置 → 麦克风 → 降噪与音质，选好人声隔离模式和计算设备，再点「测试语音延迟」。可以在应用设置前比较。建议先测常规模式，再测 PureVox + CPU，最后试 GPU。选声纹模式要先提供样本。

• 使用本机生成的模拟信号，不为测试录音或传输语音。预热后测 60 次，测试完释放临时模型。通话中测试会增加瞬时负载，建议在开局前进行。
• 编解码耗时是本地 Opus 编码加解码的计时，包括中位数与 P95。P95 表示 95% 的测试没有超过这个值。每包时长取自当前滑块，服务器限速可能改变实际分包。Opus 前瞻由编码器报告。
• AI 每块耗时是实测值，超时代表处理超过这一块的时间预算，实际通话可能断字。建议在游戏负载下重复测试，优先选超时为零且 P95 较低的档位。AI 额外延迟按模型信号时差和两块缓冲估算。计算在缓冲期间进行，耗时不用再加一遍。测试不含首次加载、常规音效、设备采集、播放和抖动缓冲。
• 服务器往返取主窗口最近一次 UDP 或 TCP 测量，离线也能测本地。以上数字无法直接相加得到队友听到你说话的延迟。想听效果，可在「扬声器 → 回环测试」试听，建议佩戴耳机。

二、队友听见什么
人声隔离在本机处理自己的麦克风。一次选一种，AI 取代常规降噪。以下为相对负载和本地额外延迟估算，不含网络。
• 常规降噪  |  低  |  不加载 AI。延迟优先可从这里开始。人声清晰突出咬字，寝室防串音减少较弱声音触发麦克风。
• PureVox V4 环境降噪  |  AI 中较低  |  约 40 ms。减弱背景噪声，无需样本，不能指定说话人。
• PureVox V4 本人声纹  |  AI 中较低  |  约 40 ms。尝试保留你的声音、压低邻座声音。噪声过强时也可能压低自己的话。
• Nearfield Fast  |  中  |  约 85 ms。用近讲耳麦压制远处人声。Best 约 117 ms，侧重保留近处人声。
• VoxLock 本人声纹  |  高  |  约 105 ms。按样本区分说话人。机器负载高时易超时。中文多人重叠效果需试听。

声纹档使用本人单独说话的 WAV，开头 3 秒不要留白。16 位 PCM，16–96 kHz，单声道或双声道，至少 3 秒，最多 8 MB。样本留在本机，设置只保存文件路径。清除路径并应用后，不会删除原文件。公共电脑上还需自行移走原样本。

默认用 CPU 单线程。GPU 可选择 DirectML，要求 Windows 和 DirectX 12 驱动，使用默认适配器，可能是集显。AMD、Intel、NVIDIA 的兼容性取决于硬件和驱动。PureVox 创建声纹时仍用 CPU，流式模型可用 GPU，部分算子可能在 CPU。GPU 占用显存，可能影响帧率。AI 运行失败会暂停发送麦克风音频，请切回 CPU 或常规模式。
按「应用」后生效。麦克风靠近嘴角约 2–5 厘米，试一下自己说、邻座说、两人同时说，防止过度降噪。按键发言请稍早按下，说完稍等再松开。无法保证完全不串音。

三、自己听见什么
设置 → 扬声器 → 设备与音量 → 同频道去重 V2。默认关闭。CPU 预计占用低。GPU 使用 DirectX 11 异步计算，预计显卡占用低，额外使用显存，忙时回退 CPU。
仅对同频道 2–8 路同时播放的普通语音工作，尝试压低较弱的重复声。对比过去最多 200 ms 的时差，不为匹配延后播放。不会改变你发给别人的声音。超过 8 路时跳过，相近音量、混响或同时说话时可能漏判或误压。

## 实现与许可

原生构建请参考源码包 BUILD.md。windows-kit/Build-Windows.ps1 会复制 windows-kit/isolation 到 EXE 旁。使用原包所附组件和许可。Linux 单独测试时，isolation 目录需另备 libonnxruntime.so 1.24.4。

- https://github.com/antomanc/purevox 的 V4 ONNX 权重，Apache-2.0。见 PureVox-LICENSE、PureVox-ATTRIBUTION.md 和 PureVox-MODEL_CARD.md。客户端实现 48 kHz 流式适配，10 ms 步长，不启用上游可选的工频追踪与启动直流防护。
- https://github.com/Ground-State-Foundry/nearfield Fast 2.3.1 与 Best 2.3，Apache-2.0，采用流式频谱模型，未叠加上游可选后处理。
- https://github.com/arbazsiddiqui/voxlock 和 https://huggingface.co/arbazsiddiqui/voxlock 的 onnx/v2/enroll.onnx 与 chunk_int8.onnx，Apache-2.0。
- https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime.DirectML/1.24.4 与 https://www.nuget.org/packages/Microsoft.AI.DirectML/1.15.4 。保留组件目录所附许可和声明，DirectML 仅用于 Windows 版本。ort/ 为 ONNX Runtime 1.24.4 的 API 头文件。
