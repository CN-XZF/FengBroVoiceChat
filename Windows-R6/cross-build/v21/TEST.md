# Feng Bro V2.1 验证方法

基于 V2 的增量修改，比较对象为 V2。音频测试均在 Linux x64 和 CPU 上执行。未验证 Windows 实机、DirectML 性能、声卡、端到端通话或整机资源上限。模型与 DLL 的 SHA256SUMS 和 V2 相同。

- 版本顺序 1 Nearfield Fast，2 Nearfield Best，3 VoxLock，4 PureVox 环境，5 PureVox 声纹。样本制作方法、依赖和 GPU 独立测试说明见 ../v2/TEST.md。旧版 v2 目录仅为历史对照。base 中保存了这轮改动前的源码。cmd 和 cross 为交叉构建记录。
- profile.cpp 直接包含 Isolation.cpp，按上述依赖编译两次得到 old 与 new，old 使用 base 中的实现及匹配的头文件。repeat 使用同一段十秒 48 kHz 双人混音轮流运行各三次，原始输出重定向到 pairs，依次为版本、档位、进程 CPU 毫秒数、结束前常驻 MiB、进程峰值 MiB、处理时间 P99 毫秒数与超预算块数。计时包括读写，不含加载。RSS 和峰值分别来自 statm 与 getrusage，采样粒度不同。analysis.py 检查各档 480000 采样点的 PCM16 并汇总到 quality.log。
- live.cpp 通过采集接口以每帧 10 ms 送入 2.7 秒音频。live.py 通过互相关计算本地延迟，latency.log 为编译期间，latency-idle.log 为编译结束后。在同一目录先后执行新旧版 live，把输出 live1 至 live5 分别改为 after1 至 after5 和 before1 至 before5。continuity.py 对齐缓冲后与连续推理输出比较，continuity.log 记录编译结束后的复测。late silence 是参考帧有声但实时输出全零的帧数，可能受线程调度、推理或测试唤醒间隔影响。若任务跳过，后继模型状态也可能与连续输出不同。worker.log 为静音、恢复与断开结果。bench.log 为界面测试函数的模拟信号结果。
- check-overlap.cpp 同时编译 base 和现版 ChannelOverlap.h，逐帧比较 2–8 路音量系数与运算时间（overlap.log）。results 和 eight.log 使用 ../v2/dup.cpp 与 ../v2/eight.cpp。去重阈值、增益和时差范围保持一致。耗时受主机负载影响，单次模拟不代表 Windows 游戏性能。
- 额外对照 spaced.cpp 仅修改测试驱动的发送节奏。live.cpp 在错过时刻后会追赶时间，连续调用多次音频回调。spaced.cpp 每次调用后至少等待 10 ms，不追赶时间。steady-latency.log 和 steady-continuity.log 为此对照的结果。这里的延迟按采样点偏移计算，不能换算成调度受阻时的真实墙钟通话时间。两组都不代表真实 Windows 音频设备。

## 自适应缓冲说明

最终版本能在第一次超时后多保留一个 10 ms 回调的时间，直至静音或重连。正常时的延迟与最初的低延迟实现相同。超过宽限时间仍会丢弃过期块。使用两个序号槽位及会话代次来防止旧声音跨静音或连接播放。没有改变模型或放宽匹配阈值。

- latency.log、first-continuity.log、first-steady.log 是本轮初版尚未加入自适应缓冲时的记录，仅供追溯。profile.cpp 的连续模型推理不经过工作线程，最终版只调整其外围调度，不改变该测试结果。
- latency-idle.log 与 steady-latency.log 是最终调度的时差。出现缓冲切换时，互相关峰值可能落在两种时差之一。continuity.py 在两种偏移之间寻找一次最匹配的切换点，因此 fast frames 是拟合结果，包含模型状态变化时未必准确。zero frames vs reference 统计与参考不符的全零帧，other differences 统计其余不符帧。continuity.log 中 before 是旧版间隔不少于 10 ms 的基线，after 是新版追赶时间的压力测试，不能作为同负载对比。steady-continuity.log 为两版均不追赶时间的对照。两次测试各有单独参考，均非 Windows 设备测量。
- burst.cpp 保留充足处理时间并刻意让两个回调连续发生。对 PureVox 检查预期的一次补零和后续完整输出，对其余模式检查正常回调时的输出顺序。与原版 PCM16 逐帧对比。burst.log 记录与预期不同的帧数。

首次 burst.log 中 PureVox 两档分别有 31 和 21 帧与指定时间点的预期不一致。该测试依赖操作系统实际调度，无法保证只在指定回调出现超时。在未修改程序和参数的情况下再次执行，burst-retest.log 五档各 64 帧与预期完全一致。连续推理的 PCM 一致不能保证所有机器上实时运行不掉帧。建议在目标 Windows 设备上使用 CPU 和 GPU 分别复测。
