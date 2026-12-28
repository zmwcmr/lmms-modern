# LMMS fork 代码审计报告（2026-12）

> 历史审计。第 3 节是修复前的发现，第 11、12 节记录后续修复与动态复核。查当前范围见 [插件兼容矩阵](plugin-hosting/COMPATIBILITY.md) 和 [项目路线图](roadmap.md)。

- 审计对象：`zmwcmr/lmms-modern`，`develop` 分支
- 审计基线：`eaf6c4090`（2026-12-04）
- 对比基线：与上游分叉点 `7da3e3c37`，仅统计本 fork 的增量
- 初始审计方式：静态审查 + GCC `-fanalyzer`；按约定未运行 ctest、ASan/UBSan/TSAN、stress/fuzz 长测试
- 报告语言：中文

> 注：第 3、4 节的行号对应审计基线 `eaf6c4090`。2026-12-04 的修复已改变部分文件行号，修复内容见第 11 节。

## 0. 审计范围与结论边界

本次审计覆盖本 fork 新增或修改、且不含 `src/3rdparty` 的代码：

| 项目 | 数量 |
|---|---:|
| 增量生产文件（`src`、`plugins`、`include`，不含测试） | 520 |
| 增量生产代码行数（新增 - 删除） | 约 5.6 万行 |
| 增量测试文件 | 142 |
| 全仓库不含 3rdparty 的 C/C++ 行数 | 约 29.2 万行 |

分三层处理：

1. **逐行深审**：插件托管核心、进程/线程边界、IPC 编解码、工程/状态解析、混音图、Sfizz 并发、X11 编辑器。
2. **按 diff 与模式审查**：其余生产文件，包括 GUI、主题、构建脚本、小型 DSP 插件。
3. **自动化扫描**：GCC 14 `-fanalyzer` 覆盖 15 个高风险翻译单元；`git grep` 模式扫描；现有测试的覆盖缺口分析。

结论边界：

- 没有对 3rdparty（sfizz、stabile、Travesty、CLAP headers 等）逐行审计，只审本 fork 的包装层。
- 没有运行音频设备、真实插件和 GUI 会话，因此“会不会听到爆音/卡顿”只能根据代码路径判断；本报告把这类结论标为“代码确认”或“需运行时复核”。
- 没有审外部插件的内部实现；只审宿主对插件输入、输出、状态和崩溃的处理。

## 1. 执行摘要

共记录 **16 项主要发现** 和 **12 项补充观察**。按严重级别：

| 级别 | 数量 | 含义 |
|---|---:|---|
| S0 | 1 | 可能造成宿主进程崩溃、内存破坏或任意代码执行 |
| S1 | 5 | 音频线程阻塞、音频中断、工程状态损坏或安全边界失效 |
| S2 | 10 | 功能错误、数据竞争、协议/解析健壮性不足 |
| S3 | 12 | 加固建议、可维护性问题、低概率路径 |

第 12 节另记录动态验证阶段定位的 11 项问题（D-01～D-11）及其修复；其中 D-01 由 UBSan 直接确认，D-02/D-05 是运行时生命周期问题，D-09/D-10 由随机工程超时和 ASan 渲染复现，D-11 是 GUI 测试与主题绘制复核，其余来自 cppcheck 或崩溃回溯复核。

最重要的五个问题：

1. **四种插件格式的音频回调都存在同步等待**：VST2 最多 5 秒、VST3/CLAP 最多 2 秒、LV2 最多四分之一个音频周期。这直接违反 `AGENTS.md` 的“音频回调绝不等待插件宿主”。
2. **GUI 侧的保存、参数显示等事务与音频线程共用同一把传输锁，并且跨 IPC 持锁**。一次自动保存或参数面板刷新就可以让音频线程等待数秒。
3. **CLAP 远程客户端没有 GUI/音频线程同步**：`process()` 与 `stop()`、`setParameter()`、`sendMidi()`、`setTransport()` 并发时存在 use-after-free 和数据竞争。
4. **多输出总线没有真正接线**：`HostedInstrument::setOutputBusBuffer()` 和 `AudioBusHandle::setSecondaryOutputCount()` 在源码中没有调用者，乐器多输出和轨道效果多输出最终都只保留主立体声。
5. **插件状态 XML 绕过了工程文件的嵌套深度保护**：`hoststate` 是 base64 编码的嵌套 XML，`Lv2PluginHost::loadState()`/`Vst2PluginHost::loadState()` 会再次 `QDomDocument::setContent()`，可造成栈溢出或超大分配。

此外，`stability/REPORT.md` 2026-12-01 的“LV2：音频线程不再等待插件宿主”只覆盖了 `processBlock()` 的 `try_lock`，没有覆盖 `setMidiEvents()`/`setControlValue()` 在音频路径上重新获取 `m_commMutex` 的路径，也没有消除 `Lv2HostClient::processBlock()` 内部的 25% 周期等待。该结论需要修正。

## 2. 方法与证据

### 2.1 代码基线

```text
HEAD            eaf6c4090
分叉点          7da3e3c37
fork 增量提交   987
生产文件        520
测试文件        142
```

### 2.2 自动化检查

- 对以下高风险翻译单元运行 `g++ -fanalyzer -fsyntax-only`：
  `HostedInstrument.cpp`、`HostedEffect.cpp`、`HostedPluginModels.cpp`、`PluginProcessSupervisor.cpp`、`DataFile.cpp`、`Lv2HostClient.cpp`、`Lv2Proc.cpp`、`Lv2PluginHost.cpp`、`Mixer.cpp`、`AudioBusHandle.cpp`、`ClapScan.cpp`、`Vst2PluginHost.cpp`、`Vst3RemoteHostClient.cpp`、`Vst3Host.cpp`、`Sfizz.cpp`。
- 结果：没有发现 GCC analyzer 可判定的内存错误；只报告了 Qt 6 的 `QDomDocument::setContent()` 和 `QString::fromUtf16()` 弃用警告。GCC analyzer 不会检查跨线程数据竞争、RT 分配和协议语义，因此这些仍是人工审查重点。
- 模式扫描覆盖：音频路径中的 `lock`/`wait`/`sleep`/`sem_timedwait`、`new`/`delete`/`vector::resize`/`push_back`、IPC 长度字段、`QDomDocument::setContent`、`QProcess` 同步调用、`QDir::Files` 扫描、`std::find` 后 `erase`、未检查的 `operator[]`。
- 动态阶段（第 12 节）：GCC ASan + UBSan 全量 ctest、`Lv2HostClient` 慢宿主/畸形协议测试、`SfizzPlayerViewTest` 重复运行、`fuzz_xml` / `fuzz_numbers` / `state_fuzz`、CLAP 真实插件冒烟。
- `cppcheck 2.17.1` 对 323 个增量翻译单元运行 warning/performance/portability 检查；Qt 宏导致的 `unknownMacro` 噪声已排除，可操作结果见 12.3。

### 2.3 分级定义

- **S0**：可导致宿主进程崩溃、内存破坏、安全边界失效。
- **S1**：可导致音频设备停摆、持续爆音、工程状态丢失、宿主无法恢复。
- **S2**：功能不正确、数据竞争、协议/解析可被畸形输入触发。
- **S3**：低概率路径、加固建议、可维护性问题。

## 3. 主要发现

### F-01 [S1] 四种插件的音频回调都在同步等待子进程

**证据**

| 格式 | 位置 | 等待行为 |
|---|---|---|
| VST2 | `src/core/RemotePlugin.cpp:420-430` | 发送 `IdStartProcessing` 后 `waitForMessage(IdProcessingDone, false, 5000)`，最多 **5 秒** |
| VST3 | `plugins/Vst3Base/Vst3RemoteHostClient.cpp:670-680` | `sem_post(request)` 后 `sem_timedwait(done, 2s)` |
| CLAP | `plugins/ClapBase/ClapRemoteHostClient.cpp:478-488` | 同样的 2 秒 `sem_timedwait` |
| LV2 | `src/core/lv2/Lv2HostClient.cpp:371-375` | 上一块未完成时 `waitForBlock()`，实时模式预算为 `frames * 250000 / sampleRate` 微秒（约 1/4 个周期） |

VST3 的等待发生在 `process()` 持有 `m_transportMutex` 的情况下（`plugins/Vst3Base/Vst3RemoteHostClient.cpp:706`）。VST2 的等待发生在 `RemotePlugin::processChannels()` 持有 `m_commMutex` 的情况下（`src/core/RemotePlugin.cpp:420-430`）。

**影响**

- 插件子进程被调度器延迟、插件 `process()` 卡住、宿主被 SIGSTOP/调试器暂停时，LMMS 的音频回调会直接停住，设备产生 xrun 或整条音频流停摆。
- 即使最终返回，等待时间也远超一个音频周期，违反 `AGENTS.md` 的硬性要求：“Submit a block and consume the previous result; when the host is late, output silence for that block and keep the rest of the graph running.”
- LV2 的 25% 周期等待不是“无等待”：每块最多阻塞 1.3 ms（48 kHz、256 帧），足以在低延迟设置下造成周期性抖动。

**建议**

- 所有格式统一改为“提交当前块 + 消费上一块结果”的流水线，音频线程只做 `try_lock` 和内存拷贝；没有结果时写静音并继续。
- VST3/CLAP 的 `sem_timedwait` 不应出现在音频线程；把完成通知改成无锁计数器或事件队列，由音频线程非阻塞轮询。
- VST2 旧同步协议必须保留时，至少把等待移到非音频线程，并在音频线程用“上一块结果/静音”兜底。
- LV2 去掉 `waitForBlock()` 的实时分支，实时模式只消费已经完成的块。

**置信度**：代码确认（阻塞路径明确）；实际音频中断需运行时复核。

### F-02 [S1] GUI 事务与音频线程共用传输锁，且跨 IPC 持锁

**证据**

- VST3 `requestState()` 在 `m_transportMutex` 内发送请求并等待最多 10 秒：
  `plugins/Vst3Base/Vst3RemoteHostClient.cpp:883-900`。
  音频线程下一次 `process()` 在 `plugins/Vst3Base/Vst3RemoteHostClient.cpp:706` 获取同一把锁。
- VST3 `parameterDisplayValue()` 在 `m_transportMutex` 内逐个参数等待最多 1 秒：
  `plugins/Vst3Base/Vst3RemoteHostClient.cpp:1143-1181`。
- VST2 的 `VstPlugin::parameterDump()`、`currentProgram()`、`saveSettings()` 等都是“`lock()` + `sendMessage()` + `waitForMessage()`”，音频线程的 `processChannels()` 也要 `lock()`；例如 `plugins/VstBase/VstPlugin.cpp:364-369` 和 `src/core/RemotePlugin.cpp:420-430`。
- LV2 的 `Lv2HostClient::saveState()` 在 `m_commMutex` 内等待状态回复：
  `src/core/lv2/Lv2HostClient.cpp:646-660`；
  音频路径的 `Lv2Proc::copyModelsToRemote()` 会调用 `setMidiEvents()`，后者同样获取 `m_commMutex`：
  `src/core/lv2/Lv2Proc.cpp:1696-1720`、`src/core/lv2/Lv2HostClient.cpp:591-599`。
- VST3 的参数面板会为每个参数调用一次 `parameterDisplayString()`：
  `plugins/Vst3Instrument/Vst3InstrumentView.cpp:145-151`，
  值标签在每次 `dataChanged` 时再次调用：
  `src/gui/HostedPluginPanel.cpp:893-909`。

**影响**

- 自动保存、手动保存、A/B 快照、Portability 报告、参数面板首次构建、参数值显示刷新，都可能让音频线程等待数秒。
- VST3 参数面板有 1000 个参数时，首次构建就是 1000 次 IPC 往返；按每次 1 秒超时计算，最坏情况下 UI 和音频都会长时间停摆。
- 这不是“GUI 慢”，而是音频线程被 GUI 持有的锁阻塞；与 F-01 互为放大。

**建议**

- 传输锁只保护内存队列，不覆盖任何 `waitFor...`/`sem_timedwait`/`QProcess` 调用。
- 状态保存改为异步请求：GUI 发请求后立即返回，音频线程继续消费旧状态；完成后由 GUI 线程回调。
- 参数显示文本在宿主侧缓存（CLAP 已有 `m_displayCache`），首次批量请求，之后只查缓存。
- 音频线程对传输锁一律 `try_lock`，失败就静音本块。

**置信度**：代码确认。

### F-03 [S0] CLAP 远程客户端缺少线程同步，存在 UAF 与数据竞争

**证据**

`plugins/ClapBase/ClapRemoteHostClient.cpp`：

- `setParameter()` 直接写 `m_values` 并 `m_pendingParameters.push_back()`（`300-305`）。
- `sendMidi()` 直接 `m_pendingMidi.push_back()`（`401-404`）。
- `setTransport()` 直接写 `m_transport`/`m_tempo`/`m_playing`（`406-410`）。
- `process()` 在音频线程读取并清空 `m_pendingParameters`/`m_pendingMidi`，同时读写 `m_transport`（`413-476`）。
- `stop()` 直接设置 `m_running=false`，删除 `QProcess`、`QLocalSocket`、`QSharedMemory`，最后把 `m_audio` 置空（`111-152`），**没有与 `process()` 同步**。
- `isLoaded()` 在音频线程读取 `m_audio` 指针并调用 `m_process->state()`（`154-157`），而 `m_process` 的线程归属是 GUI 线程。

**影响**

- `stop()` 在音频线程 `process()` 执行期间把 `m_audio` 置空或释放共享内存，`process()` 下一次解引用就是 UAF；轻则崩溃，重则内存破坏。
- `setParameter()`/`sendMidi()` 与 `process()` 并发修改同一个 `std::vector`，是未定义行为；`clear()` 可能让正在使用的迭代器/指针失效。
- `isLoaded()` 从音频线程访问 `QProcess`，与 GUI 线程的 `stop()`/`start()` 竞争，和 LV2 代码里已经注意到的 `QProcess` 线程问题同类。
- 这是本次审计中最直接的可崩溃路径，且发生在默认的 CLAP 远程宿主路径上。

**建议**

- 为 CLAP 客户端建立与 VST3 类似的 `transportMutex`/`queueMutex`，但**不要**在音频线程持锁等待 IPC。
- 音频线程对队列使用 `try_lock`；拿不到就使用上一块数据或静音。
- `stop()` 必须先禁止音频入口、等待在途块完成或超时，再释放 `m_audio`/`m_process`。
- `isLoaded()` 不要在音频线程调用 `QProcess`；用原子状态和共享内存指针快照。

**置信度**：代码确认（无同步原语，生命周期交叉明确）。

### F-04 [S1] HostedInstrument/HostedEffect 的 GUI 字段与音频线程竞争

**证据**

- `HostedInstrument` 的 `m_bypassed`、`m_secondaryBusIndex`、`m_secondaryGain`、`m_outputBusCount`、`m_outputBusLayoutKnown` 都是普通字段，GUI 的 `setBypassed()`/`setSecondaryOutputBus()`/`setSecondaryOutputGain()` 直接写，音频的 `play()` 直接读：
  `include/HostedInstrument.h:74-85`、`include/HostedInstrument.h:128-134`、`src/core/HostedInstrument.cpp:145-181`。
- `outputBusCount()`/`secondaryOutputBus()`/`supportsMultiOutput()` 通过 `const_cast` 在 GUI 线程调用 `refreshOutputBusLayout()`，后者会 `clear()`/`resize()` `m_outputBusStorage`、`m_outputBusBlocks` 和 `m_outputBusBuffers`：
  `src/core/HostedInstrument.cpp:109-140`、`279-330`。
  音频线程同时在 `play()` 中使用这些容器（`183-208`）。
- `HostedEffect` 的 `m_sidechainBus`、`m_secondaryOutputBus`、`m_secondaryGain`、`m_bypassed` 同样是普通字段，GUI setter 与音频 `processImpl()` 直接并发：
  `include/HostedEffect.h:104-131`、`src/core/HostedEffect.cpp:167-258`。
- `HostedPluginModels::clear()`/`initialize()` 在 GUI 线程删除/重建模型，音频线程的 `queueChanges()` 同时遍历 `m_models`/`m_parameters`：
  `src/core/HostedPluginModels.cpp:100-176`。

**影响**

- C++ 数据竞争是未定义行为；在优化构建下可能出现读撕裂、缓存不一致，甚至因为 vector 重分配导致音频线程访问已释放内存。
- `refreshOutputBusLayout()` 在 GUI 线程清空 `m_outputBusBlocks` 后，音频线程仍可能写入 `m_outputBusBlocks[0]`（`src/core/HostedInstrument.cpp:197`），属于可触发的越界写。
- 插件重新加载（`initializeModels()`）发生在播放中时，`queueChanges()` 可能持有已删除的模型指针。

**建议**

- 把这些字段改为原子快照，或在 GUI 写入时通过 `AudioEngine::requestChangeInModel()` 与音频线程串行化。
- `refreshOutputBusLayout()` 只允许在音频停止或模型变更保护下执行；音频线程只读取不可变快照。
- 模型重建前先停用音频路径（或使用双缓冲/版本号），不要让音频线程看到半更新的 vector。

**置信度**：代码确认（数据竞争）；崩溃需运行时/TSAN 复核。

### F-05 [S1/S2] 音频路径逐块堆分配

**证据**

- `HostedEffect::processImpl()` 每块：
  `m_inputLeft.resize()`、`m_sidechainLeft.assign()`、`m_outputBusLeft.resize()`、`m_outputBusLeft[bus].assign()`（`src/core/HostedEffect.cpp:183-202`）；
  构造 `std::vector<std::array<float*,2>>`、`std::vector<PluginBusBlock>`、`std::vector<PluginBusBlock> inputBusBlocks`（`236-258`）；
  每块调用 `m_host->outputBuses()`、`m_host->inputBuses()`（`192`、`252`），而这些接口按值返回 `std::vector`。
- `HostedInstrument::play()` 每块 `m_outputLeft.resize()`/`m_outputRight.resize()`，以及每个附加总线 `data.resize()`（`src/core/HostedInstrument.cpp:183-208`）。
- `Vst3PluginHost::process()` 每块构造 `std::vector<ProcessInputBus>` 和 `std::vector<ProcessOutputBus>`（`plugins/Vst3Base/Vst3PluginHost.cpp:316-342`）。
- `Vst2PluginHost::process()` 每块 `m_outputPointers.clear()` + `push_back()`，并可能 `m_inputFrames.resize()`（`plugins/VstBase/Vst2PluginHost.cpp:374-400`）。
- `Lv2HostClient::processBlock()` 在有待发送 MIDI 时构造 `message`/`std::string`（`src/core/lv2/Lv2HostClient.cpp:429-433`）；`Lv2Proc::copyModelsToRemote()` 每块构造 `std::vector<MidiEventData>` 并逐事件分配 `std::vector<uint8_t>`（`src/core/lv2/Lv2Proc.cpp:1701-1719`）。
- `Mixer::mixToChannel()` 在音频线程首次出现 secondaries 时 `std::make_unique<AudioBuffer>` 并 `push_back()`（`src/core/Mixer.cpp:978-984`）。

**影响**

- 全局分配器可能加锁；在实时线程上分配会引入不可预测的延迟，和 F-01/F-02 的等待叠加后更容易产生 xrun。
- `m_inputFrames.resize()` 在设备缓冲区变大时也会重新分配。
- `m_host->outputBuses()` 对 VST3/VST2/LV2 都按值构造 vector，等于每块至少一次堆分配。

**建议**

- 所有 process 路径使用的缓冲区、总线指针数组和事件队列都在 `load()`/`prepare()` 阶段预分配，按最大块大小和最大总线数固定容量。
- 把 `inputBuses()`/`outputBuses()` 的结果缓存为 `const std::vector<PluginBusInfo>&` 或成员快照，音频线程不再查询宿主。
- `mixToChannel()` 的二次输出缓冲区在通道创建时按最大总线数分配，不能在音频线程扩容。

**置信度**：代码确认。

### F-06 [S1] 传输状态比较永远为假，导致每块更新宿主；VST2 每块发送 IPC

**证据**

- `sameTransport()` 比较 `projectTimeQuarters`、`projectTimeSamples`、`barPositionQuarters`（`src/core/PluginTransport.cpp:70-82`）。
- `HostedInstrument::play()` 和 `HostedEffect::processImpl()` 每块构造 `currentTransportInfo()`，而播放位置每块都变化，因此 `sameTransport()` 基本永远为假，`setTransport()` 每块都被调用：
  `src/core/HostedInstrument.cpp:186-192`、`src/core/HostedEffect.cpp:176-183`。
- `Vst2PluginHost` 没有覆盖 `setTransport()`，因此走 `PluginHost::setTransport()` 默认实现，调用 `setTempo()` 和 `setPlaying()`。
- `Vst2PluginHost::setTempo()` 调用 `VstPlugin::setTempo()`，后者 `lock()` + `sendMessage(IdVstSetTempo)`（`plugins/VstBase/Vst2PluginHost.cpp:429-435`、`plugins/VstBase/VstPlugin.cpp:364-369`）。
- `RemotePluginBase::sendMessage()` 写 shm FIFO；FIFO 满时 `shmFifo::write()` 会 `usleep(5)` 循环等待（`include/RemotePluginBase.h:279-307`）。

**影响**

- VST2 乐器/效果每个音频块都向子进程发送一条 tempo 消息；在 shm FIFO 满或子进程忙时，音频线程会在 `sendMessage()` 里自旋/睡眠。
- 这是原来 `Song::tempoChanged` 只在 tempo 改变时通知的明显回归。
- 即使不阻塞，每块 IPC 也是不必要的 CPU 和锁开销。

**建议**

- 把“是否需要通知”拆成控制状态（tempo、拍号、播放/停止、循环）和位置状态（只在宿主明确需要时更新）；不要因为播放位置变化就每块重发。
- VST2 只在 tempo 真正改变时调用 `setTempo()`。
- `shmFifo::write()` 不应在音频线程睡眠等待空间；满时丢弃或使用无锁环形缓冲。

**置信度**：代码确认。

### F-07 [S2] 多输出总线没有真正接线

**证据**

- `Instrument::setOutputBusBuffer()` 声明为虚函数（`include/Instrument.h:100-110`），`HostedInstrument::setOutputBusBuffer()` 有实现（`src/core/HostedInstrument.cpp:335-346`），但全树搜索不到任何调用者。
- `AudioBusHandle::setSecondaryOutputCount()` 有实现（`src/core/AudioBusHandle.cpp:327-350`），同样全树搜索不到调用者；`secondaryOutputCount()` 始终为 0。
- `HostedInstrument::refreshOutputBusLayout()` 把 `m_outputBusBuffers` 全部置空（`src/core/HostedInstrument.cpp:126`），`play()` 只会把附加总线数据写到空指针检查后的 `m_outputBusBuffers`（`240-267`），因此附加总线永远不会输出。
- `HostedEffect` 只有在 `secondaryOutputBuffer() != nullptr` 时才写附加总线（`src/core/HostedEffect.cpp:278-303`）。`AudioBusHandle::processEffects()` 没有把 `EffectChain::secondaryOutputBuffer` 接到自己的 secondary 缓冲（`src/core/AudioBusHandle.cpp:103-111`）；只有 `MixerChannel::doProcessing()` 给自己的 `m_fxChain` 设置了该缓冲（`src/core/Mixer.cpp:394`）。
- `ClapRemoteHostClient` 的 `capabilities().multipleBuses = true`（`plugins/ClapBase/ClapRemoteHostClient.cpp:86-97`），但没有覆盖 `inputBuses()`/`outputBuses()`，因此默认仍是一主立体声总线。

**影响**

- VST2/VST3/LV2/CLAP 乐器的多输出在 UI 上可能显示“Routing”或“Extra output”，但实际只有主立体声有声音。
- 轨道效果链上的多输出效果也拿不到 secondary buffer；只有混音通道插入效果的多输出路径可能工作。
- CLAP 的 capability 与实际总线报告不一致，会误导调用方和 UI。

**建议**

- 在 `AudioBusHandle` 中按乐器报告的总线数分配并注册 secondary buffers，调用 `setOutputBusBuffer()`；或者在 `HostedInstrument` 内直接提供 `AudioBuffer*` 数组。
- 在 `AudioBusHandle::processEffects()` 中把 secondary buffer 传给 `EffectChain`。
- 若 CLAP 暂不支持多总线，把 `multipleBuses` 设为 `false`，不要同时报告 true 和单总线。

**置信度**：代码确认（无调用者）；功能效果需运行时复核。

### F-08 [S2] 混音图的 sidechain/multi-output 依赖排序不完整

**证据**

- `MixerChannel::dependencyCount()` 把 send、sidechain、multi-output 三类依赖都计入（`include/Mixer.h:135-139`）。
- `processed()` 会为三类接收者都增加依赖计数（`src/core/Mixer.cpp:199-222`）。
- 但 `Mixer::masterMix()` 只把 `m_receives.size() == 0` 的通道作为无依赖起点（`src/core/Mixer.cpp:1170-1183`），没有考虑 `m_sidechainSource` 和 `m_multiOutputSources`。
- `Mixer::setChannelSidechain()` 只沿 sidechain 边检查环（`src/core/Mixer.cpp:499-507`），`setChannelMultiOutput()` 只沿 multi-output 边检查环（`src/core/Mixer.cpp:551-563`），没有跨类型环检测。

**影响**

- 一个只通过 sidechain 依赖别人、没有 send/receive 的通道会被立即调度，读到的是上一块的 sidechain 数据；多输出目标同理。音频路由会有一块延迟或顺序错误。
- 如果同时存在 `A --sidechain--> B` 和 `B --multi-output--> A` 的跨类型环，两个通道都没有 receive 时仍会被同时调度，结果不确定；如果还有 send 边，依赖计数可能永远无法满足，主输出可能静音或使用旧数据。
- 现有 `MixerSidechainTest` 只检查 setter、拒绝环和 XML 往返，没有检查音频顺序。

**建议**

- 起点条件改为 `dependencyCount() == 0`，或者显式检查 receive、sidechain、multi-output 三类入边。
- 用统一的有向图做环检测，覆盖 send、sidechain、multi-output 三种边。
- 增加音频级测试：source 在 target 之前处理、跨类型环被拒绝、延迟一行。

**置信度**：代码确认（排序逻辑明确）。

### F-09 [S2] 插件状态 XML 绕过工程文件的嵌套深度保护

**证据**

- `DataFile::loadData()` 对工程外层 XML 做了 `xmlDepthExceeds(_data, 1000)` 检查（`src/core/DataFile.cpp:2236-2243`），对解压后的 XML 也做了检查（`2264-2272`）。
- 但插件状态存放在 base64 属性里：`HostedInstrument::loadHostState()` 从 `hoststate`/`hoststate2` 解码出 `QByteArray`（`src/core/HostedInstrument.cpp:636-648`），`getStateAttribute()` 只做 `fromBase64`（`62-66`）。
- `Lv2PluginHost::loadState()` 把解码后的 blob 直接交给 `QDomDocument::setContent()`（`src/core/lv2/Lv2PluginHost.cpp:741-750`）。
- `Vst2PluginHost::loadState()` 同样直接 `setContent()`（`plugins/VstBase/Vst2PluginHost.cpp:548-557`）。
- 外层的 `<` 不会出现在 base64 文本中，所以 `DataFile` 的深度扫描看不到内层嵌套。

**影响**

- 一个恶意或损坏的工程可以在 `hoststate` 中放入极深的 XML，触发 Qt XML 解析器的递归栈溢出，导致 LMMS 崩溃；这正好绕过了 fork 刚加入的工程深度保护。
- 状态 blob 也没有单独的字节大小上限，超大 blob 会造成内存压力。

**建议**

- 在 `HostedInstrument::getStateAttribute()` 或各 `loadState()` 中对解码后的 blob 复用 `xmlDepthExceeds()`，并设置独立的大小上限（例如 16/64 MiB）。
- 对 `Vst2PluginHost`/`Lv2PluginHost` 的 `setContent()` 统一走一个安全的 XML 解析辅助函数。
- 增加损坏 `hoststate` 的单元测试。

**置信度**：代码确认。

### F-10 [S2] IPC 消息解码信任字段数量与长度

**证据**

- `RemotePluginBase::message::getString()`/`getInt()`/`getFloat()` 直接 `data[_p]`，没有边界检查（`include/RemotePluginBase.h:397-417`）。
- `Lv2HostClient::processMessage()` 对 `IdPortInfo` 直接读取 `getInt(0..7)`、对 `IdUiClosed`/`IdStateSaved` 直接 `getString(0)`/`getInt(0)`（`src/core/lv2/Lv2HostClient.cpp:518-563`）。子进程发来的短消息会越界读 `std::vector<std::string>`。
- `decodeMidiEvents()` 读取 `uint32 count` 后直接 `events.reserve(count)`（`include/Lv2HostProtocol.h:164-169`），没有把 `count` 限制到 blob 实际可容纳的数量；一个值为 `0xFFFFFFFF` 的 count 会尝试预留数十 GB。
- `receiveMessage()` 允许最多 1,048,576 个字段（`src/common/RemotePluginBase.cpp:113-148`），每个字符串最多 64 MiB（`include/RemotePluginBase.h:489-507`），但没有任何总大小上限。

**影响**

- 子进程被插件破坏、版本不匹配或恶意插件伪造消息时，宿主可能越界读、抛出 `std::bad_alloc` 或 OOM。
- 这些代码路径位于插件隔离边界上，属于“隔离宿主被攻破后不应拖垮主进程”的最后一道防线。

**建议**

- 把 `message` 的访问器改为带 `std::optional`/`bool` 的边界检查，或在 `processMessage()` 入口统一校验最小字段数。
- `decodeMidiEvents()` 先 `count = min(count, (blob.size()-4)/8)` 再 `reserve`，并设置总事件数上限。
- `receiveMessage()` 增加累计字节上限，而不是只限制字段数量和单个字符串。

**置信度**：代码确认。

### F-11 [S2] VST3 参数显示逐参数 IPC，且持有传输锁

**证据**

- `Vst3RemoteHostClient::parameterDisplayValue()` 在 `m_transportMutex` 内发送 `parameter-string` 请求并等待最多 1 秒（`plugins/Vst3Base/Vst3RemoteHostClient.cpp:1143-1181`）。
- `Vst3InstrumentView` 为每个参数设置的 `entry.format` 都会调用 `parameterDisplayString()`（`plugins/Vst3Instrument/Vst3InstrumentView.cpp:145-151`）。
- `HostedPluginPanel::rebuildParameters()` 构建每个参数行时都调用一次 `formatValue()`，并在每次 `Model::dataChanged` 时再次调用（`src/gui/HostedPluginPanel.cpp:893-909`）。

**影响**

- 打开参数面板会按参数数量串行往返；1000 个参数、每次 1 秒超时的情况下，最坏可卡住数百秒。
- 每次调用都持有 `m_transportMutex`，音频线程的 `process()` 必须等它释放；参数自动化时 `dataChanged` 频繁触发，会把音频线程持续拖住。
- 这是“UI 操作导致音频中断”的典型路径，和 F-02 是同一类问题。

**建议**

- 为 VST3 增加与 CLAP `m_displayCache` 类似的显示文本缓存；首次打开面板时批量请求。
- 不要在传输锁内等待显示文本；用请求/响应队列，音频线程只 `try_lock`。
- 对参数值显示做去抖，或只在用户交互/面板可见时请求。

**置信度**：代码确认。

### F-12 [S2] CLAP 扫描在宿主进程内 `dlopen`，且不递归发现 bundle

**证据**

- `scanClapBundle()` 在 LMMS 进程内 `dlopen(path)`，然后调用 `entry->init()`、`get_factory()`、`get_plugin_descriptor()`（`src/core/ClapScan.cpp:56-118`）。
- 没有超时、没有子进程、没有崩溃隔离；如果 `init()` 卡死或段错误，LMMS 直接挂起/退出。
- `scanClapBundles()` 只使用 `QDir::entryInfoList({"*.clap"}, QDir::Files)` 扫描每个搜索目录的顶层（`src/core/ClapScan.cpp:122-137`），不递归子目录。
- 本机 `~/.clap/u-he/TyrellN6.clap` 就是一个子目录中的 bundle；当前扫描器不会发现它。
- `ClapSubPluginFeatures::listSubPluginKeys()` 在缓存为空时同步调用 `refreshClapScanCache()`（`plugins/ClapInstrument/ClapSubPluginFeatures.cpp:15-25`），即第一次打开插件浏览器就可能触发上述 `dlopen`。

**影响**

- 一个损坏或恶意的 CLAP 插件可以在扫描阶段直接杀死 LMMS，和 VST2/VST3 的子进程扫描模型不一致。
- 标准 u-he 等厂商的嵌套 bundle 会缺失，用户看到“插件没装”。
- 扫描没有超时，插件 `init()` 卡住会让 UI 永久无响应。

**建议**

- 为 CLAP 增加独立 scanner 子进程（复用 VST3 scanner 的 JSON 协议），设置超时和崩溃缓存。
- 递归发现 bundle 目录（或明确支持 `CLAP_PATH` 中的子目录），并增加对 `*.clap` 目录的 `dlopen` 处理。
- 扫描放到后台线程/进程，不要在 `listSubPluginKeys()` 里同步执行。

**置信度**：代码确认；本机路径已验证。

### F-13 [S2] 插件扫描/重扫在 GUI 线程同步执行

**证据**

- `PluginBrowser::rescanPlugins()` 在 GUI 线程遍历所有 descriptor 并调用 `features->rescan()`（`src/gui/PluginBrowser.cpp:328-348`）。
- VST3 scanner 每个 bundle 的 `waitForFinished(SCANNER_TIMEOUT_MS)` 是 60 秒（`plugins/Vst3Base/Vst3List.cpp:55`、`296-302`、`419-425`）。
- VST2 的 `VstList::rescan()` 会重新遍历目录并逐个 probe（`plugins/VstBase/VstList.cpp:244-255`、`scanFile()`），同样在调用线程同步执行。

**影响**

- 扫描大量插件或某个插件超时时，整个 GUI 无响应；用户会以为程序卡死。
- CLAP 的进程内扫描还会叠加 F-12 的崩溃/卡死风险。

**建议**

- 扫描放到 worker 线程或独立进程，GUI 只显示进度和取消按钮。
- 为每个格式设置总超时和可取消标志；不要在 GUI 线程调用 `waitForFinished()`。

**置信度**：代码确认。

### F-14 [S2] VST3 离线渲染仍以实时模式调用插件

**证据**

- `Vst3Host::Impl::applyOffline()` 会调用 `setup_processing(V3_OFFLINE)`（`plugins/Vst3Base/Vst3Host.cpp:1896-1912`）。
- 但每次 `process()` 构造 `v3_process_data` 时都把 `process_mode` 固定为 `V3_REALTIME`（`plugins/Vst3Base/Vst3Host.cpp:2567`）。
- `m_impl->offline` 只用于 `setup_processing()` 和 `applyOffline()`，没有进入 `processData.process_mode`。

**影响**

- 依赖 `ProcessData::processMode` 判断离线/实时的 VST3 插件在导出时仍按实时路径处理，可能启用不同的重采样/缓存策略，导致导出结果与实时播放不一致。
- 这是 VST3 规范字段使用错误，不是性能问题。

**建议**

- 设置 `processData.process_mode = m_impl->offline ? V3_OFFLINE : V3_REALTIME;`。
- 增加离线渲染测试，验证插件收到的 `processMode`。

**置信度**：代码确认。

### F-15 [S2] Sfizz 在音频线程阻塞于合成器交换

**证据**

- 音频线程 `SfizzInstrument::play()` 在 `QMutexLocker lock(&m_synthMutex)` 内渲染（`plugins/SfizzPlayer/Sfizz.cpp:1480-1510`）。
- 后台解析完成后，GUI 线程 `applyLoadResult()` 获取同一把锁，替换 `m_synth`，并同步 `sfizz_free(previous)`（`plugins/SfizzPlayer/Sfizz.cpp:667-683`）。
- GUI 的 `updateVoices()`、`applySampleRateAndBlockSize()`、`setArticulation()` 等也持有该锁（`plugins/SfizzPlayer/Sfizz.cpp:300-309`、`363-379`、`1397-1404`）。

**影响**

- 释放一个大型 SFZ 合成器（数千个 region、采样缓存）可能耗时数十毫秒；音频线程在此期间被阻塞，产生明显爆音/卡顿。
- 音频线程使用阻塞 `QMutexLocker`，而不是 `tryLock`，不满足 `AGENTS.md` 的实时约束。

**建议**

- 把旧 `m_synth` 的所有权转移到一个延迟释放队列，由 GUI/后台线程在音频线程不持有锁时释放。
- 音频线程 `play()` 使用 `tryLock`；拿不到锁就输出静音或上一块结果。
- 其他短操作（音量、voice 数）可以改成原子参数，避免音频线程等待。

**置信度**：代码确认（锁路径）；实际卡顿时长需运行时测量。

### F-16 [S2] CLAP 远程宿主的能力标志与实际总线不一致

**证据**

- `ClapRemoteHostClient::capabilities()` 设置 `multipleBuses = true`（`plugins/ClapBase/ClapRemoteHostClient.cpp:86-97`）。
- `ClapRemoteHostClient` 没有覆盖 `PluginHost::inputBuses()`/`outputBuses()`，因此使用默认的一主立体声总线（`include/PluginHost.h:248-258`）。
- `ClapPluginHost`（进程内路径）的 `capabilities().multipleBuses = false`，但 `inputBuses()`/`outputBuses()` 实际上从 CLAP audio-ports 扩展枚举（`plugins/ClapBase/ClapPluginHost.cpp:389-400`、`878-930`）。

**影响**

- 调用方根据 `multipleBuses == true` 认为可以做侧链/多输出，但实际总线报告只有一条，UI 路由不可用；进程内路径则相反，能力标志低估了实际总线。
- 这类不一致会让 `HostedEffect`/`HostedInstrument` 的总线逻辑在不同路径上表现不同。

**建议**

- 让远程客户端从 `ready` 消息或共享内存读取总线信息，并覆盖 `inputBuses()`/`outputBuses()`。
- 统一 `capabilities.multipleBuses` 与 `inputBuses().size() > 1 || outputBuses().size() > 1`。

**置信度**：代码确认。

## 4. 补充观察（S3）

| ID | 位置 | 问题 | 建议 |
|---|---|---|---|
| S-01 | `src/core/PluginProcessSupervisor.cpp:47-79` | `Watcher::m_quit` 是普通 `bool`，GUI 线程 `stop()` 写、watcher 线程 `run()` 读，存在数据竞争 | 改为 `std::atomic<bool>`，或用 `QThread::isInterruptionRequested()` |
| S-02 | `src/core/lv2/Lv2HostClient.cpp:360`、`src/core/RemotePlugin.cpp:389` | 音频线程调用 `PluginProcessSupervisor::isRunning()`，最终访问 `QProcess::state()`；`QProcess` 属于 GUI 线程。代码里其他位置已明确避免在音频线程碰 `QProcess` | 用原子 `m_running` 快照，音频线程不调用 `QProcess` |
| S-03 | `plugins/Vst3Base/Vst3SharedAudio.h:33-34` | `SharedAudio` 定义了 `magic`/`version`，但客户端和子进程都没有校验 | `attach` 后校验 magic/version，不匹配就拒绝启动 |
| S-04 | `plugins/Vst3Base/Vst3RemoteHostClient.cpp:919-945`、`plugins/ClapBase/ClapRemoteHostClient.cpp:257-352` | `m_readBuffer`/`m_inbox` 无上限；子进程可发送不带换行的数据或大量 `state` 消息 | 设置缓冲区上限并在超限时断开；限制 inbox 长度 |
| S-05 | `src/core/HeadlessXServer.cpp:215-262` | 私有 Xvfb 使用 `-ac` 并 `qunsetenv("XAUTHORITY")`；本机其他用户可连接该 X server | 用 `-auth` 和临时 cookie，或至少使用独立用户/命名空间 |
| S-06 | `src/gui/HostedPluginPanel.cpp:580-594` | 预设“Rename...”把用户输入直接拼到目录后，名称可包含 `/` 或 `..`，可写到预设目录之外 | 只允许文件名，拒绝路径分隔符和 `..` |
| S-07 | `src/gui/Lv2ProcView.cpp:109-127`、`1364` | `CurrentDirGuard` 修改进程级 CWD；GUI 线程切换 CWD 时其他线程的相对路径解析会受影响 | 不要改变进程 CWD；用绝对路径或插件专用工作目录 |
| S-08 | `src/core/Mixer.cpp:152-155` | `setMultiOutputTarget()` 对 `m_multiOutputReceivers` 执行 `erase(std::find(...))`，未检查 `find` 是否等于 `end()` | 找到再 erase，保持容器一致性 |
| S-09 | `src/core/AudioBusHandle.cpp:300-310` | `mixToChannel(..., m_nextMixerChannel)` 不检查 `m_nextMixerChannel >= 0`；头文件注释说 -1 表示 none | 与 `markChannelMultiOutput()` 一样先检查非负 |
| S-10 | `plugins/Vst3Base/Vst3Host.cpp:2082-2113` | `copyOutputBuses()` 直接解引用 `output.channels[channel]`，没有先检查 `channels` 是否为空 | 加空指针保护，按通道数校验 |
| S-11 | `plugins/Lv2Host/Lv2Host.cpp:995-1030` | `sendMidiOutput()` 信任插件写入的 `sequence->atom.size`，没有校验其不超过 `m_atomBuffers` 容量 | 校验 `atom.size <= buffer.size() - header`；越界时截断 |
| S-12 | `src/core/PluginScanCache.cpp:80-112`、`src/core/PluginScanResult.cpp:100-148` | 扫描缓存 JSON 没有总大小/数组长度上限；损坏缓存可造成大分配 | 加文件大小上限和 entries/classes 数量上限 |

## 5. 测试与构建评估

现有测试覆盖了：

- 进程监督器的启动/崩溃/停止（`tests/src/core/PluginProcessSupervisorTest.cpp`）。
- LV2 宿主进程的启动、块往返、MIDI、崩溃和 UI 关闭（`tests/src/core/Lv2HostClientTest.cpp`）。
- VST3 远程总线布局（`tests/src/core/Vst3RemoteBusTest.cpp`）。
- HostedEffect 的多输出写入（`tests/src/core/HostedEffectTest.cpp`）。
- Mixer 的 sidechain/multi-output setter、拒绝自环和 XML 往返（`tests/src/core/MixerSidechainTest.cpp`）。

明显的覆盖缺口：

1. **没有测试“宿主迟到时音频线程不阻塞”**。`Lv2HostClientTest` 的崩溃测试只验证失败块快速返回，没有用一个故意慢的假宿主测量音频线程阻塞时间。
2. **没有测试 GUI 事务与音频并发**。例如保存状态时同时调用 `process()`，VST2/VST3/LV2/CLAP 都没有 TSAN 测试覆盖。
3. **没有测试恶意/截断 IPC 消息**。`message` 字段不足、`decodeMidiEvents` 的巨大 count、`Lv2Host` 的异常 atom size 都没有用例。
4. **没有测试多输出乐器的实际音频路径**。`MixerSidechainTest` 只测 setter，`HostedEffectTest` 只测效果内部写入，没有验证 `AudioBusHandle`/`InstrumentTrack` 的接线。
5. **没有测试嵌套 `hoststate` XML**，因此 F-09 的绕过不会被现有测试发现。
6. **没有测试 CLAP 扫描的嵌套 bundle**，也没有扫描超时/崩溃隔离。

建议在后续修复中按以下顺序补测试：

- 用 `FakePluginHost` 注入“慢宿主/迟到块”，断言音频线程在预算内返回且输出静音。
- 用 TSAN 跑“保存状态 + process”和“参数更新 + process”。
- 为 `decodeMidiEvents()`、`message` 访问器、`hoststate` 解析增加 fuzz/单元测试。
- 为多输出增加端到端 render 测试。

## 6. 修复优先级建议

**第一优先级（先修，避免音频停摆/崩溃）**

1. F-03：CLAP 远程客户端加同步和生命周期保护。
2. F-01/F-02：把同步 IPC 从音频线程移除，或至少把等待改成 try/超时为 0 的快速路径。
3. F-04：HostedInstrument/HostedEffect 字段与布局快照化。
4. F-09：给插件状态 XML 加深度/大小限制。
5. F-10：IPC 解码边界检查。

**第二优先级（功能正确性与安全边界）**

6. F-07/F-08/F-16：多输出接线、混音依赖排序、CLAP 总线能力。
7. F-05/F-06：预分配和传输状态去重。
8. F-11：VST3 参数显示缓存/批量。
9. F-12/F-13：CLAP 子进程扫描、扫描移到后台。
10. F-14：VST3 离线模式。
11. F-15：Sfizz 延迟释放。

**第三优先级（加固与可维护性）**

12. F-16 与 S-01..S-12 的防御性修复。

## 7. 覆盖矩阵

| 域 | 覆盖方式 | 主要结论 |
|---|---|---|
| VST2 宿主与 IPC | 逐行：`VstPlugin`、`RemoteVstPlugin`、`Vst2PluginHost`、`VstList` | 同步 5 秒等待、每块 tempo IPC、扫描同步 |
| VST3 宿主与 IPC | 逐行：`Vst3Host`、`Vst3RemoteHostClient`、`Vst3PluginHost`、`Vst3Scanner`、`Vst3List` | 2 秒等待、传输锁跨 IPC、离线模式错误、参数显示 IPC |
| LV2 宿主与 IPC | 逐行：`Lv2HostClient`、`Lv2Host`、`Lv2Proc`、`Lv2PluginHost`、`Lv2ProcView` | 25% 周期等待、comm 锁重入、状态 XML 绕过、sysex 分配 |
| CLAP 宿主与扫描 | 逐行：`ClapRemoteHostClient`、`ClapPluginHost`、`ClapScan`、`clap-host` | 无同步/UAF、进程内扫描、嵌套 bundle 缺失、总线能力不一致 |
| 核心模型/混音 | 逐行：`HostedInstrument`、`HostedEffect`、`HostedPluginModels`、`Mixer`、`AudioBusHandle`、`DelayLine` | 字段竞态、逐块分配、依赖排序、多输出未接线 |
| 工程/状态解析 | 逐行：`DataFile`、`ProjectJournal`、`Lv2Proc` 状态、`Vst2PluginHost` 状态、`PluginScanCache` | 外层深度保护有效，内层 `hoststate` 绕过；扫描缓存无上限 |
| GUI/主题/窗口 | diff + 模式审查：111 个文件 | 未发现新的 S0/S1；补充观察 S-06/S-07 |
| Sfizz 插件 | 逐行关键路径：加载、播放、状态、并发 | 后台解析设计较好；交换/释放会阻塞音频 |
| 测试/构建 | 测试清单 + 覆盖缺口 | 缺 RT 阻塞、并发、畸形 IPC、多输出端到端测试 |

## 8. 未覆盖与限制

- 未运行 ctest、ASan/UBSan/TSAN、stress/fuzz；本报告中的“阻塞/崩溃”结论来自代码路径，不是运行时复现。
- 未逐行审计 3rdparty；sfizz、Travesty、CLAP headers、stabile 的缺陷不在范围内。
- 未审计外部插件的内部实现；只审宿主行为。
- 未做像素级 UI 验收；主题与布局只做代码层面的生命周期/所有权检查。
- 未覆盖 Windows/macOS 专属路径；报告中的 `QProcess`/`sem_t*`/X11 结论以 Linux 为主。

## 9. 附录：关键检索命令

```bash
# 增量生产文件
git diff --diff-filter=AM --name-only 7da3e3c37...HEAD -- \
  'src/**' 'plugins/**' 'include/**' \
  ':(exclude)src/3rdparty/**' ':(exclude)**/tests/**'

# 音频路径中的等待/锁
rg -n 'sem_timedwait|waitForMessage|waitForBlock|waitForFinished|sleep_for|usleep|QMutexLocker|lock_guard' \
  src/core plugins/Vst* plugins/ClapBase plugins/Lv2Host

# 多输出接线
rg -n 'setOutputBusBuffer|setSecondaryOutputCount' src plugins include

# 状态 XML 解析
rg -n 'QDomDocument|setContent\(' src/core plugins/Vst* src/gui | head -80

# IPC 解码
rg -n 'decodeMidiEvents|reserve\(count\)|getString\(|getInt\(' include src plugins | head -80
```

## 10. 结论

这个 fork 在插件隔离、崩溃恢复和工程解析加固上已经做了大量工作：VST3 的 DSP/编辑器分离、LV2 的子进程宿主、VST2 的 watcher/PDEATHSIG、CLAP 的进程内/远程双路径、以及 `DataFile` 的深度/解压炸弹防护都能看到明确的设计意图。

但当前实现仍有一个系统性矛盾：**进程隔离解决了“插件崩溃会不会带走 LMMS”，却没有解决“插件迟到会不会带走音频线程”**。四种格式的音频回调都保留同步等待，GUI 事务又和音频线程共用传输锁；只要插件宿主卡顿、自动保存触发状态查询，或参数面板刷新，音频设备就可能停摆。CLAP 客户端还缺少最基本的线程同步，属于优先修复项。

建议把本次审计的第一优先级修复作为一个独立的安全/实时性里程碑。ASan/UBSan、LV2 慢宿主/畸形协议、fuzz、CLAP 冒烟和导出尾循环限制已在第 12 节完成；TSAN 复核发现的扫描路径竞争已修复，完整 stress 语料仍需要单独跑。

## 11. 本次修复记录（2026-12-04）

以下修复已提交到当前 `develop` 分支（审计基线之后）：`15aadd1db`（LV2）、`64c34edbf`（VST）、`96a44b18a`（CLAP）、`bf6a1ea8b`（core/state）、`eabecf72e`（core/hosted-mixer）、`e705f2e6d`（UI）、`0e52663a0`（core/export-tail）、`cf0348f3c`（core/thumbnail）、`fb74d99b3`（UI hover/tests）、`37ef8a0cf`（core/supervisor+scan-cache）、`91cce4f24`（CLAP buffers）、`0743cdf4a`（VST shared audio/IPC）、`525ed9f45`（LV2 atom bounds）、`d3fb1ab84`（socket try-send）、`f7ce75718`（Xvfb auth）、`58b693c9a`（multi-output test）、`7862fee58`（CLAP scanner）、`08d0b2da9`（VST2/VST3 后台扫描）、`2b5544688`（VST3 参数显示批量）、`b703924c8`（辅助总线只路由一次）、`fc8c110dd`（扫描线程退出同步）、`8319d1a53`（CLAP 多总线缓冲指针）、`c488f597a`（TSAN 并发加固）、`4745907e0`（VST2 参数非阻塞）、`3d9a5ff26`（CLAP process scratch）、`2878d21df`（helper 路径）、`3bed3aa7e`（VST sync 原子写）。

| 发现 | 状态 | 修改 |
|---|---|---|
| F-03 CLAP 线程同步/UAF | 已修 | 增加 lifecycle/queue mutex；音频线程 try_lock；`stop()` 先禁止 `process()` 再释放共享内存；`isLoaded()` 只读原子状态；`setParameter`/`sendMidi`/`setTransport` 加锁 |
| F-02 GUI 事务阻塞音频 | 已修 | VST3 `process`/`processBuses`、CLAP、LV2 的实时路径都只 try_lock；VST2 的 `processChannels`/`process` 只 try 取传输锁，参数写入改为 tryLock + 有界 pending 队列，GUI 持锁时音频线程不再等待（该插件本块输出静音，下一块补发参数）；启动阶段的消息 drain 也改为 tryLock |
| F-01 音频线程同步等待 | 已修（Linux） | VST2 `processChannels`/`process`、VST3、CLAP 改为“提交当前块 + 消费上一块”的异步流水线；LV2 实时路径不再 `waitForBlock()`；shm 和非 Windows socket 路径都走 `trySendMessage()`，socket 写满时丢块而不是阻塞。VST2 参数写入改为 tryLock + 有界 pending 队列（F-02），启动消息 drain 也不再阻塞。Windows 的 socket 回退仍保留阻塞写，属于平台限制 |
| F-04 Hosted 字段/布局竞态 | 部分修复 | `HostedInstrument` 的 bypass/bus/gain 改为原子；输出总线布局加递归 mutex，音频线程 try_lock 失败时输出静音；`HostedPluginModels` 增加锁，音频 `queueChanges()` try_lock；`HostedEffect` 的 bypass/bus/gain 改为原子 |
| F-08 混音依赖排序/跨类型环 | 已修 | 起点改为 `!hasDependencies()`；统一 send/sidechain/multi-output 环检测；修正 `MixerSidechainTest` 中本身构成环的测试数据 |
| F-09 状态 XML 嵌套绕过 | 已修 | 导出 `xmlNestingExceeds()`；LV2/VST2 状态加载前检查 64 MiB 上限和 1000 层嵌套 |
| F-10 IPC 解码边界 | 已修 | `message` 访问器做范围检查；`receiveMessage()` 增加 64 MiB 总字节上限；`decodeMidiEvents()` 按 blob 长度限制 `reserve(count)` |
| F-12 CLAP 扫描 | 已修 | 新增 `lmms-clap-scanner` 子进程，逐个 bundle 扫描并设 30 s 超时；扫描器缺失时才回退进程内 `dlopen`，递归发现 vendor 子目录仍保留 |
| F-13 扫描阻塞 GUI | 已修 | CLAP 由 `ClapScanner` 后台线程扫描；VST2/VST3 增加不可变快照，GUI 只读缓存视图，首次读取和 `rescan()` 都在工作线程扫描，完成后由 `PluginScanNotifier` 通知 `PluginBrowser`/`EffectSelectDialog` reload。扫描线程在 `app->exec()` 返回后、`Engine::destroy()` 前 join；修复冷缓存 render 退出阶段在 `RemotePlugin::waitForMessage()` 的 SIGSEGV。LV2 不支持运行时重扫（`canRescan()` 为 false），其唯一一次扫描发生在 GUI 创建之前，不属于本项的 GUI 阻塞路径 |
| F-14 VST3 离线模式 | 已修 | `processData.process_mode` 跟随 `m_impl->offline` |
| F-16 CLAP 总线能力不一致 | 已修（按审计建议收敛） | 远程客户端不再宣称 `multipleBuses`，能力与单主总线实现一致；`clap-host` 修复了多总线块指针在 `push_back` 重分配后失效的问题。真正多总线需要先实现每条辅助总线的显式目标通道，见 12.4 |
| F-06 每块传输更新 | 部分修复 | VST2 改为只在 tempo 真正变化时发送；VST3/CLAP 仍每块接收 transport 快照（位置需要逐块更新） |
| F-07 多输出总线接线 | 已修 | `InstrumentTrack::syncInstrumentOutputBuses()` 把乐器总线注册到 `AudioBusHandle`；`MixerChannel::doProcessing()` 把 secondary 输入并回主缓冲，已路由到其他通道的总线不再重复并入源通道，并在效果链和 send 读取前同步 interleaved 视图。`AudioBusHandleTest` 用 `AudioBusHandle`→`Mixer::mixToChannel()`→目标通道→master 缓冲验证主/辅助总线电平 |
| F-05 音频路径逐块分配 | 主要修复 | `HostedEffect` 缓存总线布局/复用 scratch 向量；`HostedInstrument` 预分配输出缓冲；VST3 plugin adapter 的 bus 向量与 CLAP DSP host 的 audio/event/sysex 向量改为线程局部复用，CLAP 的 sysex 指针存储先 reserve，避免追加事件使旧指针失效。仍有少量 core 路径待逐块审查 |
| F-11 VST3 参数显示 IPC | 已修 | 增加 `parameter-strings` 批量请求：面板构建前用一次往返预热按参数值缓存的显示文本，单值请求复用同一路径；同步读取改为消费 `m_inbox`，不再丢弃 `readyRead` 已收下的回复。`Vst3RemoteBusTest` 覆盖批量文本与缓存命中 |
| F-15 Sfizz 音频阻塞 | 已修 | 旧 synth 的 `sfizz_free()` 移到音频锁外；`play()` 改为 `tryLock`，拿不到锁输出静音 |
| S-01 supervisor `m_quit` 竞争 | 已修 | 改为 `std::atomic<bool>` |
| S-06 预设重命名路径穿越 | 已修 | 拒绝含路径分隔符、`.`、`..` 的名称，且不覆盖已有文件 |
| S-08 `erase(end())` | 已修 | 先检查 `std::find` 结果 |
| S-09 混音目标 -1 越界 | 已修 | `mixToChannel` 要求 `m_nextMixerChannel >= 0` |
| S-10 VST3 输出通道空指针 | 已修 | 检查 `output.channels` 是否为空 |
| S-02 supervisor 状态 | 已修 | `PluginProcessSupervisor` 增加原子 `m_running`，`isRunning()` 不再从音频线程访问 `QProcess::state()` |
| S-03 VST3 共享内存校验 | 已修 | `SharedAudio` 由 placement new 初始化，客户端和 DSP host 都校验 `magic`/`version` |
| S-04 无界读缓冲 | 已修 | VST3/CLAP 的 socket 读取统一走 `appendSocketData()`，64 MiB 上限后断开；VST3 inbox 限制为 32 条 |
| S-05 Xvfb 无认证 | 已修 | 优先生成临时 Xauthority cookie（`xauth`），Xvfb 使用 `-auth`；仅在 `xauth` 不可用时回退 `-ac` 并警告 |
| S-11 LV2 MIDI 输出边界 | 已修 | `sendMidiOutput()`/`collectUiAtomEvents()` 按 atom buffer 容量截断 `atom.size` 和事件体，拒绝越界 |
| S-12 扫描缓存上限 | 已修 | 缓存文件限制 64 MiB，entries 限制 100000，单 entry 的 classes/parameters 分别限制 4096/65536；新增边界测试 |
| TSAN 并发复核 | 已完成 | 修复 `ProjectJournal` ID 表、`RemotePluginBase` 无效/套接字状态、`RemotePlugin::m_failed`、`PluginProcessSupervisor::m_stopping`、`VstSyncController::playbackJumped` 的跨线程读写；冷缓存 render 的 TSAN 报告由 142 降到 42，剩余为 Qt/glib teardown、fd 复用与 QObject 信号事件的堆复用误报 |

验证结果（静态修复阶段）：

```text
ninja -C build-release / build-asan       通过
相关 ctest（插件/混音/宿主/解析）         17/17 通过
全量 release ctest（74 个）                74/74 通过
全量 ASan+UBSan ctest（74 个）             74/74 通过（无 sanitizer 报告）
```

ASan 全量运行使用 `ASAN_OPTIONS=detect_leaks=0:verify_asan_link_order=0`：GUI 用例本身会留下测试 widget/模型（LSAN 噪声），而 `Vst2CrashTest` 的崩溃注入子进程需要关闭 ASan 链接顺序检查。新增的 `PluginScanNotifierTest` 覆盖工作线程通知到 GUI 线程的投递。

后台扫描的运行时复核：在隔离的 `HOME`/`XDG_CACHE_HOME` 下用 Xvfb 启动 release 构建，40 s 内生成 CLAP/LV2/VST2/VST3 四份扫描缓存，日志中没有崩溃或断言；VST2 探测期间仍会打印预期的 “Remote plugin crashed”（大量不兼容插件被隔离探针），但 GUI 线程不再等待这些探测。

扫描退出的运行时复核：用冷缓存渲染包含 VST2 插件的压力用例，修复前在渲染完成后、`QApplication` 删除后触发 `RemotePlugin::waitForMessage()` 的 SIGSEGV；修复后连续 3 次冷缓存渲染均正常退出，`tests/stress/run.py --profile tiny --cases 8` 为 8/8 通过。

三个此前稳定失败的 GUI 用例已在本轮对齐：`SetupUiScaleTest` 和 `LcdFloatSpinBoxTest` 修正了过期主题色、测试样式安装和合成 hover 状态；`DropDownInteractionTest` 在 offscreen 下跳过需要窗口系统的 Tab 焦点段，Xvfb/xcb 下仍完整通过。`SfizzPlayerViewTest` 之前偶发退出阶段 SIGSEGV；第 12.3 节已定位为测试 teardown 顺序问题并修复。ASan/UBSan、fuzz、CLAP 冒烟和 TSAN 复核见第 12 节。

剩余项：F-16 的“每总线显式路由”功能项（能力一致性已修复，不再列为缺陷）。LV2 启动扫描仍在 GUI 创建前同步执行；它不再冻结界面，但冷启动耗时仍属于启动性能问题。F-05 仍有其他逐块分配待审；异步流水线引入一个音频块延迟，旧 `RemotePlugin::process` 路径仍需核对 PDC。

## 12. 动态验证与工具复核（2026-12-04）

本节记录在静态审计之后增加的运行时验证。除了特别说明外，命令都在隔离的 `HOME`/`XDG_*` 下运行，使用 Dummy 音频设备，不修改用户的 `~/.lmmsrc.xml`。

### 12.1 环境与命令

下列为历史执行记录。复测请按 [现行构建说明](../INSTALL.txt) 启用编译缓存、限制并行数，并确认稳定性任务已停止。

```bash
# ASan + UBSan 构建（RelWithDebInfo）
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
      -DWANT_ASAN=ON -DWANT_UBSAN=ON
ninja -C build-asan -j"$(nproc)"

# 全量测试；LD_PRELOAD 让 ASan runtime 在子进程中最先加载
ASAN_LIB=$(gcc -print-file-name=libasan.so)
env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen \
    LD_PRELOAD="$ASAN_LIB" \
    ASAN_OPTIONS=detect_leaks=0:abort_on_error=1:halt_on_error=1 \
    UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
    ctest --test-dir build-asan/tests -j4 --timeout 600 --output-on-failure

# 随机工程与协议 fuzz（warm scan cache 避免每次冷扫描）
export LMMS_STRESS_CACHE_SEED=/tmp/opencode/audit/cache-seed
python3 tests/stress/fuzz_xml.py     --build build-asan --cases 20 --timeout 60
python3 tests/stress/fuzz_numbers.py --build build-release --cases 20 --timeout 60
python3 tests/stress/plugins/state_fuzz.py --build build-release \
    --plugin ob-xf-vst3 --kind instrument --cases 10 --timeout 60
python3 tests/stress/run.py --build build-release --replay --timeout 60
```

`cppcheck 2.17.1` 用于补充静态扫描：对 `compile_commands.json` 中 323 个 fork 增量翻译单元运行 `--enable=warning,performance,portability`。由于 Qt 宏未展开，部分文件报 `unknownMacro`，这类结果未计入结论。

### 12.2 结果汇总

| 验证 | 结果 | 说明 |
|---|---|---|
| ASan+UBSan 全量 ctest | 72/72 通过 | 三个此前的主题/offscreen 用例已对齐；日志中没有 `ERROR: AddressSanitizer` 或 UBSan 运行时错误 |
| `Lv2HostClientTest` | 12 通过 / 2 跳过 | 新增慢宿主、畸形 blob、消息访问器边界测试；ASan 下也通过 |
| `SfizzPlayerViewTest` | release 连续 10/10；ASan 通过 | 修复 teardown 后不再出现退出阶段 SIGSEGV |
| `fuzz_xml`（ASan） | 20/20 进程以 SIGABRT 结束 | 全部是 LeakSanitizer 的退出报告（约 3.6 KiB / 105 次分配），没有越界/UAF；见 12.4 |
| `fuzz_numbers`（release） | 20/20 通过 | NaN/Inf/INT_MAX 属性的工程均可完成或按已知策略超时 |
| `state_fuzz`（OB-Xf VST3） | 冷缓存 2/20 超时；热缓存 10/10 通过 | 冷缓存超时发生在 VST3 扫描器 `waitForFinished(60000)`，热缓存每个用例约 2 s |
| CLAP 冒烟 | Surge XT、OB-Xf、LSP Compressor 均能加载并渲染出非零 WAV | OB-Xf 自身在音频线程调用 `request_flush` 并打印线程警告，属于插件侧行为；宿主回调为空实现 |
| `run.py --profile tiny` | 修复前第 1 个用例超时；修复后回归用例通过 | 原因为导出尾循环的无符号回绕；回归用例现在约 3.3 s 完成，WAV 时长 71.7 s |
| 缩略图压缩边界 | ASan heap-buffer-overflow，已修 | 3321 帧样本压缩到 830 时最后一个窗口 `ceil` 到 3322，读越界；新增 `SampleThumbnailCacheTest` |

### 12.3 动态阶段定位并修复的问题

| 编号 | 级别 | 位置 | 证据与修复 |
|---|---|---|---|
| D-01 | S2 | `src/core/lv2/Lv2Evbuf.cpp` | UBSan 报 `LV2_Atom_Event` 在 `0x...c81c` 处未按 8 字节对齐。给 `LV2_Evbuf_Impl::buf` 加 `alignas(8)` 后，ASan+UBSan 全量运行不再出现该报告 |
| D-02 | S1 | `src/core/PlayHandle.cpp` / `src/core/AudioEngine.cpp` | `PlayHandle::m_audioBusHandle` 是未初始化的裸指针；`SampleRecordHandle` 没有总线，`AudioEngine::addPlayHandle()` 却无条件解引用。构造时置空，并在 AudioEngine 的添加/移除路径统一判空 |
| D-03 | S2 | `src/core/lv2/Lv2Options.cpp` | `LV2_Options_Option` 终止项只设置了 `key`/`value`，`context`/`subject`/`size`/`type` 未初始化。改为 `LV2_Options_Option nullOption {}`，保证全零终止项 |
| D-04 | S3 | `src/gui/editors/StepRecorderWidget.cpp` | cppcheck 报 `m_bottom`/`m_right` 未初始化；同时发现 `m_right = width() - m_marginTop` 把右边距写成了上边距。初始化成员并改为 `m_marginRight` |
| D-05 | S2 | `src/gui/tracks/TrackContentWidget.cpp` | `Engine::destroy()` 在 GUI 单例已置空后仍会触发 `TrackView::update()`，`changePosition()`/`updateBackground()` 直接解引用 `getGUI()->patternEditor()/songEditor()`。增加 `getGUI()` 与编辑器指针判空，GUI 不在时只做必要的局部更新 |
| D-06 | 测试 | `tests/src/gui/SfizzPlayerViewTest.cpp` | 原测试没有清理 `GuiApplication`/`Engine`，进程退出时音频线程仍可能调用已析构的乐器，导致偶发 SIGSEGV。新增 `cleanupTestCase()`，按“先停止引擎并清空工程，再删除 GUI”的顺序收尾；修复后 10/10 通过 |
| D-07 | S3 | `include/Lv2Manager.h` | `Lv2Info()` 默认构造只初始化 `m_plugin`，`m_type`/`m_valid` 是未定义值。补为 `Plugin::Type::Undefined` / `false` |
| D-08 | S3 | `plugins/Lv2Host/Lv2Host.cpp` | `publishOutputControlValues()` 在检查 `i < m_controlValues.size()` 之前先读 `m_controlPortIsOutput[i]`；调整判断顺序并对 `m_audioControlValues` 一起做边界检查 |
| D-09 | S1 | `src/core/ProjectRenderer.cpp` | 导出尾循环用 `f_cnt_t`（`uint64_t`）保存剩余帧数；最后一块大于剩余尾长时下溢，循环永不结束，持续写出音频直到进程被杀。改用 `std::int64_t` 并在空 buffer 时退出。回归用例 `tests/stress/corpus/regressions/export-tail-unsigned-underflow.mmp` 修复前 120 s 超时、写出超过 1 GiB，修复后约 3.3 s 完成、WAV 71.7 s |
| D-10 | S0/S1 | `src/core/SampleThumbnailCache.cpp` | ASan 在加载回归用例时报告 `SampleThumbnailCache::compress()` 堆越界：3321 个 peak 压缩到 830 时，最后一个窗口的 `ceil((out+1)*factor)` 为 3322，`std::accumulate` 读取 one-past-end。将结束索引 clamp 到 `size()`，并新增 `SampleThumbnailCacheTest` 覆盖 3321→830 |
| D-11 | S3/UI | `SetupUiScaleTest`、`LcdFloatSpinBoxTest`、`DropDownInteractionTest`、`SetupDialog.cpp`、`LcdWidget.cpp`、`style.css` | 三个 GUI 失败中，palette 期望是旧主题色（`#1b2024/#292f34/#494e52`），Lcd 测试未安装 `LmmsStyle` 且合成 hover 未设置 `WA_UnderMouse`，DropDown 在 offscreen 无窗口焦点。测试改为安装样式、发送 Enter/Leave、更新主题色，offscreen 跳过 Tab 段（Xvfb 下完整通过）；同时用事件坐标驱动 `SetupSpinHover`、把 LCD hover tint 移到不透明 cells 之后、值 hover 时让步进器保持字段底色 |

另外两处测试适配不属于产品修复：

- `plugins/Vst3Base/tests/remote_host_test.cpp`：异步流水线需要给子进程一个实时片，测试在 `process()` 后加 1 ms 等待，否则连续紧循环会得到 `peak=0`。
- `Vst2CrashTest` 在 ASan 下需要 `LD_PRELOAD=libasan.so`，否则崩溃注入子进程会报 “ASan runtime does not come first”。加预加载后该测试通过。

### 12.4 未解决与新发现

1. **LeakSanitizer 噪声与未归因泄漏**
   ASan fuzz 和最小工程 render 都会在退出时报告同一组约 3.6 KiB / 105 次分配的泄漏，分配栈落在已卸载、未带符号的插件/第三方模块；`tests/stress/lsan.supp` 已补 Qt6 和常见测试类，但无法归因这些模块。日志中没有堆越界/UAF，暂不确认是 LMMS 自身泄漏；后续需要禁用插件类别逐项隔离，或在 ctest 阶段使用 `detect_leaks=0`、把 leak 检查留给定向 probe。

2. **冷扫描仍然是启动瓶颈**
   冷缓存下 OB-Xf 状态 fuzz 的 2/20 用例在 60 s 测试超时内没有完成，gdb 栈停在 VST3 扫描器的 `QProcess::waitForFinished(60000)`；热缓存下同一批用例 10/10 在约 2 s 内完成。F-13 修复后 VST3 扫描已在工作线程执行，单个 bundle 仍可能占用扫描线程 60 s，但不再阻塞 GUI；冷启动首次打开插件列表会先显示磁盘缓存，扫描完成后自动刷新。LV2 的首次 `lilv_world_load_all()` 仍在 GUI 创建前执行，冷启动总时长仍受它影响。

3. **CLAP 插件合规性观察**
   OB-Xf 在音频线程调用 `clap_host_params.request_flush()`，触发插件自己的线程检查并打印警告。宿主实现 `hostParamsRequestFlush()` 是空操作，因此不会造成宿主崩溃；但这类插件在真实 DAW 中可能被判定为不合规，建议在兼容性文档中记录。

4. **TSAN 复核结果**
   已用 `build-tsan`（RelWithDebInfo + `WANT_TSAN=ON`）跑冷缓存 VST2 render 和高价值单测。首次 render 报告 142 个警告，修复后降到 42 个：
   - 已修：`ProjectJournal` 的 ID 分配/释放与 undo/项目加载并发；`RemotePluginBase::m_invalid`/`m_socket`、`RemotePlugin::m_failed`、`PluginProcessSupervisor::m_stopping` 的跨线程读写；`VstSyncController::playbackJumped` 改为 `atomic_ref`（共享内存布局不变）。`PluginScanNotifierTest` 在 TSAN 下无警告。
   - 剩余 21 个 QMutex double-lock 和 3 个 QThread/QWaitCondition teardown 报告集中在 Qt 6 的 `AudioEngineWorkerThread` 销毁路径；VST2/VST3/CLAP 扫描线程的 `tzset` 报告来自 glibc 的时区全局状态。
   - `Track`/`EnvelopeAndLfoParameters` 与音频线程的若干报告另一端是 `pipe2`/文件描述符复用；`Timeline::setTicks` 的唯一报告一侧是 `operator new`、另一侧是 `operator delete`，来自 `positionChanged` 信号的 QObject 事件分配/释放。两者都是 TSAN 对 fd/堆复用的误报，不是 Timeline 或 Track 字段的真实竞争。没有在这些路径上观察到崩溃或音频错误。

5. **CLAP 真正多总线的阻塞点**
   临时让远程客户端上报 Surge XT 的 3 个输出总线后，`HostedInstrument` 会把 Scene A/B 也交给轨道，而 `MixerChannel` 默认把未显式路由的辅助总线并入轨道主输出，渲染峰值约为单总线的 6 倍。因此 `multipleBuses=false` 仍是当前正确的能力声明；实现多总线必须先提供每条辅助总线的显式目标通道，不能默认并回主通道。

6. **LV2 UI 的进程 CWD 切换保留**
   `Lv2ProcView` 的 `CurrentDirGuard` 是为 Zyn Fusion 按相对路径加载 `qml/` 和 `libzest.so` 保留的。suil UI 与宿主同进程，没有 per-thread CWD；彻底消除需要把该 UI 移到独立进程。相关切换只在 GUI 线程、UI 创建/更新/销毁的短窗口内发生，保留为已知 S3 限制。

7. **2026-12-05 动态回归收尾**
   24 小时 campaign 在 8 条 lane 上运行约 4.5 小时，13:30 用 `stability/STOP` 停止。期间：
   - 修复 LV2 音频线程空实例崩溃（`e8721560d`，并行 host-kill 12/12 通过）；
   - 修复 VST3 editor test 栈对象 `bad-free`（`790540d53`）；
   - 修复 helper 程序不识别 `LMMS_PLUGIN_DIR`（`2878d21df`）；
   - 修复 `VstSyncController::playbackJumped` 跨线程写（`3bed3aa7e`）；
   - 真实插件矩阵覆盖 Surge XT VST3/LV2、OB-Xf VST3、sfizz VST3、ZynAddSubFX VST2、Surge XT Effects，以及 CLAP Surge/OB-Xf；编辑器、1/4 实例和宿主 kill 首轮均通过。
   最终 release/ASan ctest 74/74；TSAN 冷缓存 render 42 warnings，VstSync 竞争消失。巡检保持停止状态，重新启动需删除 `stability/STOP`。
