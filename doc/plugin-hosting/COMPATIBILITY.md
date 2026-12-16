# 插件托管现状与差距

- 快照：2026-12-16，`feature/plugin-improvements`（已合入 develop 和 upstream/master 至 ce043e966）
- 阅读方式：这张表只描述**当前代码**；要做的事在 [`ROADMAP.md`](ROADMAP.md)。
- 证据：括号内为代码位置；行号会随代码变化，优先按符号名查找。
- CLAP 状态（2026-12-15）：H1–H6 功能完成，H7 验收待补；详见
  [`formats/clap.md`](formats/clap.md)。

## 2026-12-16 兼容性与缓冲设置

- 未设置 **framesperaudiobuffer** 时，设备缓冲默认值由 256 帧改为 512 帧。已有设置继续沿用。按 44.1 kHz 计算，一次回调的标称时长增加约 5.8 ms。实际延迟取决于后端和设备。内部处理周期仍为 256 帧，低延迟演奏可在音频设置中选择更小的缓冲。
- VST3 和 CLAP 共享音频协议已升至第 4 版。请同时更新主程序、插件和宿主可执行文件。插件请求重启时，宿主重新激活实例并发布新的延迟。
- 进程内模式适合调试和兼容性检查。实时处理遇到宿主控制锁占用会跳过该块，离线导出可以等待。第三方插件仍可能自行分配内存或阻塞，进程内模式没有硬实时保证。反馈队列容量有限，突发事件超出容量时可能丢失。
- 播放时每个远程 LV2 实例的状态回复最多等待 250 ms。超时将取消此次工程写入，停止播放后可重试。插件自身的状态处理可能持续更久。

## 1. 已具备的能力

| 能力 | 状态 | 证据 |
|---|---|---|
| 三格式托管（VST2/VST3/LV2） | 完成 | `plugins/Vst2Instrument`, `plugins/Vst3Instrument`, `plugins/Lv2Instrument` |
| 统一宿主接口 | 完成 | `include/PluginHost.h`（`PluginHost`, `PluginProcessBlock`, `PluginParameterInfo`） |
| 参数模型与自动化 | 完成 | `src/core/HostedPluginModels.cpp` |
| 参数面板（过滤/仅自动化） | 完成 | `src/gui/HostedPluginPanel.cpp` |
| 统一插件面板 | 完成 2026-12-15 | VST2/VST3/CLAP/LV2 乐器与 VST3/CLAP/LV2 效果共用 `HostedPluginPanel`；`Vst3EffectControlDialog`、`ClapEffectControlDialog` 改为薄包装 |
| 预设：VST2 `.fxp/.fxb` | 完成 | `plugins/VstBase/VstPlugin.cpp` (`loadPresetFile`/`savePresetFile`) |
| 预设：VST3 `.vstpreset` | 完成 | `plugins/Vst3Base/Vst3Preset.cpp`（乐器与效果） |
| 预设：LV2 lilv 预设 | 完成 | `plugins/Lv2Instrument`, `tests/src/core/Lv2PresetTest.cpp` |
| 预设：CLAP `.clapstate` | 完成 2026-12-12 | `plugins/ClapBase/ClapPresetFile.h`（乐器与效果） |
| 状态保存/恢复 | 完成 | `HostedInstrument::saveSettings/loadSettings` |
| 编辑器：内嵌 xcb | 完成 | `plugins/Vst3Base/Vst3EditorWidget.cpp` |
| 编辑器：独立 X11/XWayland 窗口 | 完成 | `src/gui/X11EditorWindow.cpp`, `Vst3X11Editor.cpp`, `Lv2ProcView.cpp` |
| 编辑器：进程外 | 完成 | `Vst3RemoteEditorWidget`, `plugins/Vst3Base/editor-host`, `Lv2Host` |
| VST2 DSP 进程隔离 | 完成 | `RemoteVstPlugin`（独立进程） |
| VST3 DSP 进程隔离（默认） | 完成 | `Vst3Instrument::openPlugin`（`LMMS_VST3_REMOTE_DSP`） |
| 乐器延迟补偿 | 完成 | `InstrumentTrack.cpp`（`setSourceLatency` 定时轮询） |
| 效果链/总线延迟补偿 | 完成 | `src/core/Mixer.cpp`, `EffectChain::latency` |
| 扫描缓存 | 完成 | `src/core/PluginScanCache.cpp` |
| 扫描进度/取消 | 完成 2026-12-13 | `PluginScanNotifier`, `PluginBrowser`, `PluginScanManagerDialog` |
| 插件收藏/最近使用 | 完成 2026-12-13 | `PluginCatalog`, `PluginBrowser`, `EffectSelectDialog` |
| 崩溃恢复（横幅/Reload） | 完成 2026-12-13 | `HostedPluginPanel`, `Vst2PluginHost::hasHostCrashed`, VST3/CLAP watchdog |
| 结构化崩溃报告与日志 | 完成 2026-12-15 | `PluginCrashReport`、`PluginCrashReport.cpp`、`showPluginCrashDetails` |
| 插件 UI 缩放 | 完成 2026-12-13（固定尺寸/不配合插件保持 1x） | `UiScale`, `Vst2PluginHost`, `Vst3EditorWidget`, `Lv2ProcView`, `ClapPluginHost` |
| 扫描子进程 | 完成 | `plugins/ClapBase/clap-scanner`, `plugins/Vst3Base/scanner`, `src/core/PluginProcessSupervisor.cpp` |
| 统一宿主隔离策略 | 完成 2026-12-15 | `PluginHostPolicy`（`include/PluginHostPolicy.h`）：默认隔离、显式进程内、严格 helper 覆盖、不回退进程内 |
| 统一宿主进程监管 | 完成 2026-12-15 | VST2/VST3/CLAP/LV2 全部经 `PluginProcessSupervisor`；helper 同名风格并同处插件目录 |
| MIDI：音符/CC/弯音/通道触后/poly 触后/程序变更 | 完成 | `HostedInstrument::handleMidiEvent` |
| 采样精确参数变化 | 完成 | `HostedPluginModels::queueChanges(frames)` |
| 采样精确 MIDI 偏移 | 完成 | `Vst3Host`（`sampleOffset`）, `Vst2` (`sendMidi`) |
| LV2 worker / options / state | 完成 | `src/core/lv2/Lv2Worker.cpp`, `Lv2Options.cpp` |
| CLAP 乐器托管 | 完成 | `plugins/ClapBase/ClapPluginHost.cpp`, `plugins/ClapInstrument` |
| CLAP 效果托管 | 完成（含编辑/参数面板） | `plugins/ClapEffect` |
| CLAP 效果面板 | 完成 2026-12-02，2026-12-15 统一 | `ClapEffectControlDialog.cpp` 使用共享 `HostedPluginPanel`（Bypass、GUI、参数、预设、A/B、Routing） |
| CLAP 扫描与缓存 | 完成 | `src/core/ClapScan.cpp`, `PluginScanManagerDialog.cpp` |
| CLAP 参数枚举与状态 chunk | 完成 | `ClapPluginHost::refreshParameters/saveState/loadState` |
| CLAP 乐器编辑器（进程内 + 隔离宿主） | 完成 2026-12-02 | `ClapX11Editor.cpp`, `clap-host/main.cpp`, `X11EditorWindow.cpp` |
| CLAP 隔离宿主 | 完成 | `ClapRemoteHostClient.cpp`, `clap-host/main.cpp` |
| CLAP host 扩展 | 完成 2026-12-02 | `ClapPluginHost.cpp`（timer、posix-fd、gui、state、latency、log、thread-check） |
| CLAP 实时/离线渲染切换 | 完成 2026-12-02 | `ClapPluginHost::applyRenderMode`（`clap.render`） |
| CLAP 编辑器缩放 | 完成 2026-12-05 | `ClapPluginHost`（`clap.gui.set_scale`，先定尺寸再 `show()`） |
| 音频线程不等待宿主 | 完成 2026-12-05 | `Lv2HostClient::processBlock`（缓冲）、`RemoteAudioPipeline`（VST3/CLAP 槽位） |
| 跨设备回调缓冲 | 完成 2026-12-05 | `Vst3SharedAudio`（最多 17 个槽位，VST3 与 CLAP 共用） |

## 2. 差距矩阵

| 能力 | VST2 | VST3 | LV2 | CLAP | 目标阶段 |
|---|---|---|---|---|---|
| 速度（tempo） | 有 | 有 | 有 | **有** | — |
| 拍号 | **有** | **有**（取自歌曲） | **有**（time:Position） | **有** | — |
| 走带位置（音乐时间/小节） | **有**（ppq/小节/帧） | **有**（四分音符 + 小节位置，单宿主） | **有**（frame/beat/bar） | **有**（beats + seconds + 小节） | — |
| 循环区间 | 缺失 | 缺失（LMMS 无循环播放 API） | 缺失 | **有**（transport loop 字段） | A1 剩余 |
| 离线/导出状态告知 | **有**（process level 4） | **有**（kOffline 切换） | 无标准标志 | **有**（`clap.render` 实时/离线切换） | — |
| SysEx | **有** | **有**（单宿主进程） | **有** | **有** | — |
| 参数回传（插件 UI → 模型） | 有 | **有**（编辑器 + DSP） | 有（UI 事件） | **有**（输出事件 → 模型） | — |
| 参数手势/触摸录制 | 部分 | **有**（撤销检查点） | 部分 | **有**（撤销检查点） | — |
| MIDI 控制器/MIDI learn 绑定 | **有**（CC 0 可用；回传不覆盖绑定） | **有**（CC 0 可用；回传不覆盖绑定） | **有**（模型级绑定） | **有**（回传不覆盖绑定） | —（B5 完成） |
| 参数显示值（枚举/单位） | **有** | **有**（单宿主） | **有** | **有**（`value_to_text`，批量请求） | — |
| 参数分组/单元树 | **有**（无分组参数按名称排序） | **有**（unit 层级折叠分组；乐器与效果共用 Unit 下拉） | —（按名称排序） | —（CLAP 无分组元数据，按名称排序） | —（B3 完成） |
| 自动化时序/曲线/录制 | **有**（tick 帧偏移 + 子块参数事件；Log 缩放、录制哨兵修复） | **有**（逐帧参数事件队列；Log 缩放、录制哨兵修复） | 部分（控制端口 block-rate；模型缩放/录制修复） | **有**（逐帧参数事件队列） | —（B4 完成） |
| 多输出（多条额外总线） | **有**（通道对） | **有**（乐器 + 效果） | **有**（乐器 + 效果） | **有**（最多 4 条，效果面板可选总线/增益） | H6 |
| 侧链输入 | 无 | **有**（可选总线） | **有**（可选总线） | **有**（效果面板可选） | H6 |
| 通道/端口映射 UI | 额外输出总线 + 增益 | 额外输出总线 + 增益 | 额外输出总线 + 增益 | 有（乐器面板；效果待接） | C4 剩余 |
| 扫描管理 UI/黑名单 | **有**（进度/取消、查看/禁用/重扫/清缓存） | **有**（进度/取消） | **有**（进度/取消） | **有**（Scan manager，进度/取消） | — |
| 插件收藏/最近使用 | **有**（插件浏览器/效果选择） | **有** | **有** | **有** | — |
| 预设浏览器/分类 | **有**（文件/最近/收藏/分组） | **有**（文件/最近/收藏/分组） | **有**（lilv 预设/分组） | **无**（无文件预设格式） | E1/H |
| A/B、设为默认 | **A/B + 默认** | **A/B + 默认** | **A/B + 默认** | **有**（乐器面板 + 效果对话框） | — |
| 用户预设管理 | 重命名/删除/拖入 | 重命名/删除/拖入 | 重命名/删除/拖入 | **无** | E3/H |
| 状态可移植性 | 大小 + 缺失文件 + 重定位 | 大小 + 缺失文件 + 重定位 | 大小 + 缺失文件 + 重定位 | 有（乐器面板 + 效果对话框） | — |
| 程序/单元与预设同步 | 预设文件/状态后取消选择（`custompreset`） | 同左 + Unit | **有**（按 preset URI 随工程保存） | **无**（CLAP 无 program 元数据） | — |
| MIDI Program Change 与程序下拉同步 | **有**（映射为宿主程序选择，越界回退 MIDI） | **有**（映射到程序参数） | 转发 MIDI | 转发 MIDI | —（A5 完成） |
| 程序列表插件侧刷新 | **有**（`IdVstProgramChanged` + `audioMasterUpdateDisplay`） | **有**（`restartComponent` + 远程 `get-programs`） | — | — | —（A5 完成） |
| 默认进程隔离 | 有 | 有 | **有**（统一策略，helper 缺失/失败不回退进程内） | **有**（DSP 与编辑器都在 `lmms-clap-host`） | —（F2c 完成） |
| DSP 看门狗 | 子进程监控 + 崩溃横幅/Reload | **有**（超时重启 + 崩溃横幅/Reload） | **有**（远程宿主崩溃检测 + 崩溃横幅/Reload） | **有**（2s 超时 + 2s 看门狗重启，失败时崩溃横幅/Reload） | — |
| 崩溃报告/日志 | **有**（PID/退出码/阶段/日志） | **有**（远程宿主 PID/信号/阶段/日志） | **有**（远程宿主 PID/退出状态/阶段/日志） | **有**（远程宿主 PID/信号/阶段/日志） | —（F3 完成） |
| 插件 bypass | **有**（乐器） | **有**（乐器 + 效果） | **有**（乐器 + 效果） | **有**（Hosted 通用） | — |
| 导出尾部渲染 | **有** | **有** | **有** | **有**（固定 10s + 静音提前结束） | — |
| 导出采样率/块大小一致性 | 有（`updateSampleRate`） | **有**（宿主重新 `setupProcessing`，远程原地重配置） | **有**（options 或 `reload()`） | **有**（重新 `activate`，远程原地重配置） | —（G4 完成） |
| 编辑器 DPI/缩放统一 | **有**（PreSonus 缩放，固定尺寸除外） | **有**（content scale；能力在打开前探测并同步到远程宿主） | **有**（`ui:scaleFactor`/`opts:interface`） | **有**（`clap.gui.set_scale`） | I1（独立窗口 DPI 待统一） |
| CLAP 支持 | — | — | — | **有**（H1–H5 完成，H6 基本完成，H7 部分） | H |

## 3. 具体证据

### 3.1 VST3 时基（已实现）

`currentTransportInfo()`（`src/core/PluginTransport.cpp`）从歌曲取速度、
拍号、四分音符位置与小节位置；`HostedInstrument`/`HostedEffect` 每个块
在变化时把 `PluginTransportInfo` 交给宿主。`Vst3Host` 把它写进
process context（`project_time_quarters`、`bar_position_quarters`、
`time_sig_*`，对应 valid 位），并在导出开始/结束时在
`kRealtime`/`kOffline` 之间重新 setup；远程 DSP 宿主通过共享内存拿到
同一组字段。

仍缺：循环区间（LMMS 没有循环播放 API，只有导出循环），以及
VST2/LV2 的同类信息（A2/A3）。

### 3.2 VST2 时间信息（已实现）

`song` 每个块把绝对帧位置与离线标志写进共享的 `VstSyncData`；
`audioMasterGetTime` 返回帧位置、ppq、tempo、拍号、小节起点、循环与
播放状态，`audioMasterGetCurrentProcessLevel` 在导出时返回 4
（offline）。

### 3.3 LV2 传输位置（已实现，进程内）

声明 `atom:supports time:Position` 的 atom 端口会被记录（
`Lv2Ports::AtomSeq::FlagType::Position`），每个块开头写入一个
`time:Position` 对象（frame、bar、barBeat、beat、beatUnit、
beatsPerBar、beatsPerMinute、speed），在栈上的固定缓冲区里构造，音频
线程无分配。

限制：隔离宿主（`LMMS_LV2_REMOTE=1`，默认关闭）还没有转发这个对象，
走 IPC 时需要扩展事件协议（类型字段 + URID 一致性）。

### 3.4 SysEx（已实现）

`MidiEvent::sysExDataLen()` 暴露负载长度，`HostedInstrument` 填入
`PluginMidiEvent::sysex` 后由各格式转发：

- VST3：`Vst3Host` 作为 `V3_EVENT_DATA` 写入输入事件；远程 DSP 通过
  `SharedMidiEvent` 的 `sysexSize`/`sysex[512]` 传输。
- VST2：`RemotePlugin` 用新增的 `IdMidiSysEx` 消息（二进制安全）发送；
  `RemoteVstPlugin` 构造 `VstMidiSysexEvent`，与普通事件按
  `deltaFrames` 合并排序后送入 `effProcessEvents`。
- LV2：`writeToByteSeq` 直接复制原始字节；进程内 evbuf 与隔离宿主的
  `MidiEventData` 都支持完整消息。

### 3.5 参数显示值（已实现）

`HostedParameterEntry::format` 由各格式提供：VST3
`getParamStringByValue`（远程 DSP 通过 `parameter-string` 控制请求），
VST2 `effGetParamDisplay` + `effGetParamLabel`（并新增
`effGetParamName` 名称加载），LV2 `units:unit` 的 `units:symbol`。面板
因此显示 `"Hall"`、`"250 ms"` 等插件原生文本。

### 3.6 VST3 参数回传（已实现）

`Vst3HostBase` 提供参数变化与手势回调。`Vst3Host` 把它们接到
`IComponentHandler::performEdit` 与 `beginEdit`/`endEdit`；远程 DSP
宿主把变化写进共享音频块，客户端每块结束取出；远程编辑器通过协议转发
begin/end。`Vst3Instrument` 绑定到 `Vst3ParameterModels`：

- 非自动化/非控制器绑定的模型直接更新
- 写入不产生逐步骤 journal 条目
- 手势开始添加一次撤销检查点

### 3.7 隔离默认值（统一策略，2026-12-15）

`PluginHostPolicy` 为 VST2/VST3/CLAP/LV2 统一决定宿主模式：

- Linux 上默认隔离；VST2 没有进程内适配器，始终隔离。
- 统一开关 `LMMS_PLUGIN_HOST_MODE=auto|isolated|in-process`；旧开关
  `LMMS_VST3_REMOTE_DSP=0`、`LMMS_VST3_EDITOR_LOCAL`、
  `LMMS_CLAP_INPROCESS`、`LMMS_LV2_INPROCESS`、`LMMS_LV2_REMOTE=0`
  继续映射到统一模式（旧开关在 `auto`/未设置时生效，统一开关优先）。
- 默认隔离模式下，helper 缺失、启动失败或加载失败会报错，不再自动
  回退到进程内；只有显式请求进程内（或平台本身不支持隔离）才使用
  本地适配器。`LMMS_VST3_HOST`/`LMMS_CLAP_HOST`/`LMMS_LV2_HOST` 覆盖为
  严格模式，指向不存在的路径时报错而不是另找 helper。
- 四个宿主帮助程序统一位于构建树 `plugins/` 与安装目录 `PLUGIN_DIR`：
  `lmms-vst2-host`（Linux Wine 变体为 `lmms-vst2-host-wine64` /
  `lmms-vst2-host-wine32`）、`lmms-vst3-host`、`lmms-clap-host`、
  `lmms-lv2-host`；`lmms-clap-scanner` 也随 host 放在同一目录。
- `HostedPluginPanel` 显示 `Isolated` 或 `In-process` 状态。
- VST2 使用 `PluginProcessSupervisor::Mode::WatcherThread`，LV2/VST3/CLAP
  使用 `Mode::Direct`；四格式的启动、停止、崩溃通知都经过同一监管层。

### 3.8 多输出与侧链（已实现）

`HostedInstrument` 读取宿主的总线描述，把第二条有效立体声输出写入
`AudioBusHandle::secondaryOutputBuffer()`；`AudioBusHandle` 对主输出和
第二输出应用相同的延迟补偿。`Mixer::mixToChannel` 把第二输出汇入
`MixerChannel::m_inputSecondaryBuffers`，通道处理时与效果链的第二输出
按 `setChannelMultiOutput()` 选定的目标通道混音。主输出无信号时，辅助输出仍可单独发声。

混音器按路由计算最长路径。乐器辅助输出采用源通道的输入延迟，效果器辅助输出和侧链采用源通道的输出延迟。各路径在目标通道入口对齐，单条延迟线最多补偿 8191 帧。

侧链走 `MixerChannel::setSidechainSource()` → `EffectChain` →
`HostedEffect` 的第二输入总线，VST3 与 LV2 均已接通。混音通道右键菜单
提供 sidechain 源与 multi-output 目标选择，并拒绝成环路由；两者随工程
保存/恢复。

VST2 的 `numOutputs` 也按立体声对暴露为总线；`RemotePlugin::processChannels`
支持任意输出通道数，不再截断到双声道。

每条额外总线都有独立的 mixer 目标；工程用 `multioutput`（总线 1）、
`multioutput2`… 保存，旧工程保持原行为。输入/侧链总线选择仍未实现。

### 3.9 插件 bypass（已实现）

`HostedInstrument::setBypassed()` / `HostedEffect::setBypassed()` 在
`play()` / `processImpl()` 开头跳过 DSP，保留插件实例、参数和状态；
`latency()` 在旁路时返回 0。`HostedPluginPanel` 的 Bypass 开关供 VST2、
VST3、LV2 乐器与 LV2 效果使用，VST3 效果对话框有独立复选框。状态保存在
工程 XML 中（`bypassed` 属性），LV2 走 `Lv2Proc::saveSettings/loadSettings`。
VST2 旧效果仍沿用效果链的启用开关。

### 3.10 额外输出总线选择（已实现）

`HostedInstrument::secondaryOutputBus()` 决定哪个插件输出总线写入
`AudioBusHandle` 的第二输出缓冲，`secondaryOutputGain()` 在该处应用
0–4x 增益。共享面板的 Routing 对话框列出所有输出总线并保存
`outputbus` / `outputgain` 属性；VST2、VST3、LV2 乐器均已接入。
LV2 在没有 `HostedInstrument` 的路径下不显示该对话框。

目前一次只路由一条额外立体声总线；同时路由多条总线与每总线独立目标
仍属于 C4 剩余部分。

### 3.11 扫描管理（部分实现）

`PluginScanEntry` 增加 `disabled` 字段并写入共享缓存；VST2、VST3、
LV2、CLAP 加载缓存时跳过禁用项。插件浏览器的 Scan manager 对话框按
格式列出缓存条目、状态与失败原因，可切换启用状态或清空格式缓存；
VST2/VST3/CLAP 可单独触发重扫。

“Safe mode”复选框把设置写入配置，并在启动时同步为
`LMMS_PLUGIN_SAFE_MODE`；开启后各格式加载缓存时只接受扫描成功且
未被禁用的条目。选中条目后可用 “Rescan selected” 删除其缓存，下一次
重扫只重扫这些插件。

### 3.12 CLAP 宿主（已实现，2026-12-02）

`plugins/ClapBase/ClapPluginHost.cpp` 负责 bundle 加载、factory 创建、
参数、状态、音频端口与事件。进程内由 `ClapInstrument` / `ClapEffect`
直接使用；默认通过 `ClapRemoteHostClient` 启动 `lmms-clap-host`，音频
经 `Vst3SharedAudio` 共享内存、控制消息经 `QLocalSocket` 传输。

编辑器：

- `ClapX11Editor`（进程内）与 `clap-host`（隔离进程）共用
  `X11EditorWindow`。
- 宿主提供 `clap.timer-support` 与 `clap.posix-fd-support`：
  - JUCE 插件（Dexed、OB-Xf）在 `on_timer` 里派发消息队列；
  - ARIA 插件（sforzando）在 `on_fd` 里处理 X11 连接。
  宿主不提供这两个扩展时，编辑器会黑屏或子窗口不映射。
- 编辑器窗口先隐藏创建，`create()` 后把 `gui::pluginUiScale()` 通过
  `clap.gui.set_scale()` 交给插件，再按 `get_size()` 定好外层窗口尺寸
  并 `show()`；隔离宿主从 `open-editor` 消息里取同一个比例。非可缩放
  时设置固定尺寸；关闭请求从 X11 事件泵中排队后再销毁。

已验证：Dexed 1.1.0、OB-Xf 1.0.3、sforzando 在隔离宿主与进程内
两种模式下都能显示并交互；Surge XT 1.9（Nightly）的乐器与效果也通过
了扫描、参数、显示值、编辑器和关闭/重开；Odin2 4.1（乐器）和
ChowMultiTool 1.1.0（效果）也通过了加载、参数、显示值与编辑器验证；
transport 已送入
`process->transport`，插件 GUI 的参数变化会回传模型并生成撤销检查点。CLAP 效果的
`Controls` 窗口提供 Bypass、Show GUI、参数旋钮与侧链选择，进程内和
隔离宿主两种路径都能打开。

`ClapEffect::nodeName()` 曾返回 `clapeffect`，而 `EffectChain` 用
`effect` 标签匹配，导致效果被替换成 DummyEffect；现已改回基类实现。
`ClapInstrument/ClapEffect::loadSettings()` 现在只在 `file`/`id`
非空且变化时更新并重载，避免最小工程把路径覆盖成空。
`ClapInstrumentView` 已接 Routing/A/B/Portability/Default/Reload；
效果选择对话框新增 CLAP 分类按钮。

参数显示值：进程内直接调用 `value_to_text`；隔离宿主新增
`parameter-displays` 批量请求，避免逐参数往返。远程客户端的参数
存储从“按数组下标”改为“按 CLAP 参数 ID”，修复了参数编辑被丢弃
以及模型初始值显示为 0 的问题。效果对话框也显示每个参数的
`value_to_text`，并提供 A/B 快照与 Portability。

参数重扫：`clap_host_params.rescan` 会刷新宿主参数列表并重建
`HostedPluginModels` 与面板；隔离宿主通过 `SharedAudio::paramsChanged`
通知客户端重新拉取参数列表。CLAP 参数没有分组元数据，面板保持平铺。

宿主扩展：`clap_host_gui` 的 resize/show/hide/closed 已接到进程内
`ClapX11Editor` 与隔离宿主的 `X11EditorWindow`；`mark_dirty` 通过
`SharedAudio::dirtyFlag` 回到客户端并标记工程已修改；
`clap_host_thread-check` 用 load/process 时记录的线程 id 判断。

仍缺：真实多输出/侧链 CLAP 插件的音频路由验收、每端口 pin 映射、
Vital 等其它插件矩阵。

### 3.13 音频线程与宿主交接（2026-12-05 收口）

- 隔离路径提交与接收分离：`Lv2HostClient::processBlock` 与
  `RemoteAudioPipeline` 把块交给宿主后立即返回，结果在下一次回调取出；
  宿主迟到时该插件输出静音，其余图继续推进。
- 设备回调可能连续请求多个引擎周期：`Vst3SharedAudio` 按配置的缓冲
  周期数分配槽位（上限 17，VST3 与 CLAP 共用），实时客户端逐周期
  提交，不等待 DSP 助手。
- GUI 事务（参数、速度、预设）不再在音频线程取共享内存锁：待处理值
  排队后由通信路径提交，音频线程只做有截止时间的等待。
- 空实例保护：`Lv2Proc::run()` 在 `m_instance` 与 `m_remote` 都为空时
  清零输出端口、清空 MIDI 输出并返回，不再把空实例交给
  `lilv_instance_run`（曾表现为音频线程 `signal 11`）。

### 3.14 参数分组（已实现）

VST3 的 `Vst3HostBase::Parameter` 记录 `unitId`（远程 DSP 通过 `ready`
消息传递），`Vst3HostBase::unitPath()` 沿 `Unit::parentId` 生成单位层级
路径并省略单一合成根单位。`Vst3PluginHost` 把路径写入通用
`PluginParameterInfo::groupPath`，VST3 乐器视图也把同一路径传给
`HostedParameterEntry::groupPath`。

`HostedPluginPanel` 按分组路径创建嵌套的可折叠区段；筛选框和
“Automated only” 只显示匹配参数，有匹配的分组自动展开、无匹配的分组
隐藏，清除筛选后恢复用户折叠状态。VST2/CLAP/LV2 等不带分组元数据的
参数按名称（不区分大小写）排序；VST3 效果对话框保留原有 Unit 下拉框。

### 3.15 统一插件面板（2026-12-15）

`HostedPluginPanel` 现在是 VST2/VST3/CLAP/LV2 乐器与 VST3/CLAP/LV2 效果
共用的面板：标题/厂商、Bypass、Routing（输入侧链与额外输出）、参数抽屉、
Reload、A/B、Portability、Default、预设/程序、Unit 下拉和崩溃横幅都由同一
套代码生成。`Vst3EffectControlDialog` 与 `ClapEffectControlDialog` 只负责
把格式能力接到 `HostedPluginActions`，不再各自维护工具栏和参数网格；
LV2 效果继续通过 `Lv2ProcView` 使用同一面板。

`HostedEffect` 补齐 A/B 快照、设为默认、状态可移植性与缺失文件重定位，
供 VST3/CLAP/LV2 效果共用。VST2 旧效果（`VstEffect`）仍使用历史嵌入编辑器
对话框，尚未迁移到该面板。

### 3.16 自动化质量（2026-12-15）

`AutomatableModel::setValueAtFrame` 按当前音频周期记录自动化更新的帧
偏移，`valueBuffer()` 输出逐帧台阶时间线；`Song::processAutomations`
在 tick 边界写入该时间线，`HostedPluginModels`/`Vst3ParameterModels`
通过逐帧变化生成带采样偏移的参数事件，因此同一音频块内的多个 tick
不再被整块线性插值抹平。VST3 与 VST2/CLAP 宿主分别使用队列参数事件
或子块参数事件消费这些偏移；LV2 控制端口仍按块更新。

`AutomationClip` 的录制哨兵改为 NaN 并在开始录制与清空时重置，首个
录制值为 0 也会写入；Song 录制路径检查 clip 偏移区间并跳过无目标
模型的剪贴。线性/对数参数模型的缩放与 normalized 映射保持 round-trip，
自动化编辑器提示统一使用模型 `displayValue()`。

### 3.17 MIDI learn / 控制器绑定（2026-12-15）

VST2/VST3/CLAP/LV2 的插件参数模型都是 `FloatModel`，可通过参数控件
右键 “Connect to controller...” 打开统一的 `ControllerConnectionDialog`。
对话框自动检测 MIDI CC（包括 CC 0），未学习时保持 NONE；绑定后控制器
连接随模型与工程 XML 保存/恢复。

`HostedPluginModels` 与 `Vst3ParameterModels` 在参数已自动化或已连接
控制器时忽略插件侧回传，控制器值和自动化保持控制权；sample-exact 控制器
通过逐帧 `ValueBuffer` 生成带采样偏移的参数事件。`HostedPluginPanel` 的
自动化/控制器 “A” 标记会随绑定状态即时刷新。

## 4. 与 Carla/Ardour 的结构性差异

| 能力 | LMMS | Carla | Ardour |
|---|---|---|---|
| 一轨多插件任意编排 | 效果链（仅效果） | rack/patcher | 效果链 + pin 连接 |
| 任意端口/通道映射 | 无 | 有 | 有 |
| 插件内联界面 | 无 | — | 有 |
| 轨道冻结/离线渲染 | 无 | 有（离线渲染） | 有（freeze） |
| CV/调制线 | 无 | 有 | 有 |
| 默认沙箱 | VST2/VST3/LV2 有（LV2 默认隔离）；CLAP DSP + 编辑器隔离 | 有 | 无 |
| CLAP | 有（X11 编辑器，进程内/隔离） | 有（源码；发行版 2.5 未启用） | 无（截至快照） |

## 5. 维护

- 每次完成路线图条目，更新本文件的表格与证据。
- 证据优先写符号名（函数/类），行号只作辅助，避免漂移。
