# 插件托管现状与差距

- 快照：2026-12-01，`feature/vst-improvements`
- 阅读方式：这张表只描述**当前代码**；要做的事在 [`ROADMAP.md`](ROADMAP.md)。
- 证据：括号内为代码位置；行号会随代码变化，优先按符号名查找。

## 1. 已具备的能力

| 能力 | 状态 | 证据 |
|---|---|---|
| 三格式托管（VST2/VST3/LV2） | 完成 | `plugins/Vst2Instrument`, `plugins/Vst3Instrument`, `plugins/Lv2Instrument` |
| 统一宿主接口 | 完成 | `include/PluginHost.h`（`PluginHost`, `PluginProcessBlock`, `PluginParameterInfo`） |
| 参数模型与自动化 | 完成 | `src/core/HostedPluginModels.cpp` |
| 参数面板（过滤/仅自动化） | 完成 | `src/gui/HostedPluginPanel.cpp` |
| 预设：VST2 `.fxp/.fxb` | 完成 | `plugins/VstBase/VstPlugin.cpp` (`loadPresetFile`/`savePresetFile`) |
| 预设：VST3 `.vstpreset` | 完成 | `plugins/Vst3Base/Vst3Preset.cpp` |
| 预设：LV2 lilv 预设 | 完成 | `plugins/Lv2Instrument`, `tests/src/core/Lv2PresetTest.cpp` |
| 状态保存/恢复 | 完成 | `HostedInstrument::saveSettings/loadSettings` |
| 编辑器：内嵌 xcb | 完成 | `plugins/Vst3Base/Vst3EditorWidget.cpp` |
| 编辑器：独立 X11/XWayland 窗口 | 完成 | `src/gui/X11EditorWindow.cpp`, `Vst3X11Editor.cpp`, `Lv2ProcView.cpp` |
| 编辑器：进程外 | 完成 | `Vst3RemoteEditorWidget`, `plugins/Vst3Base/editor-host`, `Lv2Host` |
| VST2 DSP 进程隔离 | 完成 | `RemoteVstPlugin`（独立进程） |
| VST3 DSP 进程隔离（默认） | 完成 | `Vst3Instrument::openPlugin`（`LMMS_VST3_REMOTE_DSP`） |
| 乐器延迟补偿 | 完成 | `InstrumentTrack.cpp`（`setSourceLatency` 定时轮询） |
| 效果链/总线延迟补偿 | 完成 | `src/core/Mixer.cpp`, `EffectChain::latency` |
| 扫描缓存 | 完成 | `src/core/PluginScanCache.cpp` |
| 扫描子进程 | 完成 | `plugins/Vst3Base/scanner`, `src/core/PluginProcessSupervisor.cpp` |
| MIDI：音符/CC/弯音/通道触后/poly 触后/程序变更 | 完成 | `HostedInstrument::handleMidiEvent` |
| 采样精确参数变化 | 完成 | `HostedPluginModels::queueChanges(frames)` |
| 采样精确 MIDI 偏移 | 完成 | `Vst3Host`（`sampleOffset`）, `Vst2` (`sendMidi`) |
| LV2 worker / options / state | 完成 | `src/core/lv2/Lv2Worker.cpp`, `Lv2Options.cpp` |

## 2. 差距矩阵

| 能力 | VST2 | VST3 | LV2 | 目标阶段 |
|---|---|---|---|---|
| 速度（tempo） | 有 | 有 | 有 | — |
| 拍号 | **有** | **有**（取自歌曲） | **有**（time:Position） | — |
| 走带位置（音乐时间/小节） | **有**（ppq/小节/帧） | **有**（四分音符 + 小节位置，单宿主） | **有**（frame/beat/bar） | — |
| 循环区间 | 缺失 | 缺失（LMMS 无循环播放 API） | 缺失 | A1 剩余 |
| 离线/导出状态告知 | **有**（process level 4） | **有**（process mode 切换） | 无标准标志 | — |
| SysEx | **有** | **有**（单宿主进程） | **有** | — |
| 参数回传（插件 UI → 模型） | 有 | **有**（编辑器 + DSP） | 有（UI 事件） | — |
| 参数手势/触摸录制 | 部分 | 回调已恢复（撤销检查点待接） | 部分 | B1 剩余 |
| 参数显示值（枚举/单位） | **有** | **有**（含远程 DSP） | **有** | — |
| 参数分组/单元树 | — | 部分（unit 列表） | — | B3 |
| 多输出（多条额外总线） | **有**（通道对） | **有**（乐器 + 效果） | **有**（乐器 + 效果） | — |
| 侧链输入 | 无 | **有**（可选总线） | **有**（可选总线） | — |
| 通道/端口映射 UI | 额外输出总线 + 增益 | 额外输出总线 + 增益 | 额外输出总线 + 增益 | C4 剩余 |
| 扫描管理 UI/黑名单 | **有**（查看/禁用/重扫/清缓存） | **有** | **有** | — |
| 预设浏览器/分类 | **有**（文件/最近/收藏/分组） | **有**（文件/最近/收藏/分组） | **有**（lilv 预设/分组） | — |
| A/B、设为默认 | **A/B + 默认** | **A/B + 默认** | **A/B + 默认** | — |
| 用户预设管理 | 重命名/删除/拖入 | 重命名/删除/拖入 | 重命名/删除/拖入 | — |
| 状态可移植性 | 大小 + 缺失文件 + 重定位 | 大小 + 缺失文件 + 重定位 | 大小 + 缺失文件 + 重定位 | — |
| 程序/单元与预设同步 | — | 状态加载清除程序选择 | — | E5 |
| 默认进程隔离 | 有 | 有 | **有** | — |
| DSP 看门狗 | 子进程监控 | **有**（超时重启 + 插件/轨道提示） | — | — |
| 插件 bypass | **有**（乐器） | **有**（乐器 + 效果） | **有**（乐器 + 效果） | — |
| 导出尾部渲染 | **有** | **有** | **有** | — |
| 导出采样率/块大小一致性 | 复用引擎参数 | 复用引擎参数 | 复用引擎参数 | — |
| 编辑器 DPI/缩放统一 | 部分 | 部分 | 部分（`LMMS_LV2_UI_SCALE`） | I1 |
| CLAP | — | — | — | H |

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

### 3.7 隔离默认值

- VST3：`Vst3Instrument::openPlugin` 默认请求远程 DSP
  （`LMMS_VST3_REMOTE_DSP` 可用 `0` 关闭）。
- LV2：Linux 上默认隔离；`LMMS_LV2_INPROCESS=1` 或
  `LMMS_LV2_REMOTE=0` 可回退到进程内。

### 3.8 多输出与侧链（已实现）

`HostedInstrument` 读取宿主的总线描述，把第二条有效立体声输出写入
`AudioBusHandle::secondaryOutputBuffer()`；`AudioBusHandle` 对主输出和
第二输出应用相同的延迟补偿。`Mixer::mixToChannel` 把第二输出汇入
`MixerChannel::m_inputSecondaryBuffer`，通道处理时与效果链的第二输出
相加，再按 `setChannelMultiOutput()` 选定的目标通道混音。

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
LV2 加载缓存时跳过禁用项。插件浏览器的 Scan manager 对话框按格式列出
缓存条目、状态与失败原因，可切换启用状态或清空格式缓存；VST2/VST3
在关闭对话框后会重新加载缓存并重扫。

“Safe mode”复选框把设置写入配置，并在启动时同步为
`LMMS_PLUGIN_SAFE_MODE`；开启后三格式加载缓存时只接受扫描成功且未
被禁用的条目。选中条目后可用 “Rescan selected” 删除其缓存，下一次
重扫只重扫这些插件。

## 4. 与 Carla/Ardour 的结构性差异

| 能力 | LMMS | Carla | Ardour |
|---|---|---|---|
| 一轨多插件任意编排 | 效果链（仅效果） | rack/patcher | 效果链 + pin 连接 |
| 任意端口/通道映射 | 无 | 有 | 有 |
| 插件内联界面 | 无 | — | 有 |
| 轨道冻结/离线渲染 | 无 | 有（离线渲染） | 有（freeze） |
| CV/调制线 | 无 | 有 | 有 |
| 默认沙箱 | VST2/VST3 有，LV2 无 | 有 | 无 |
| CLAP | 无 | 无 | 无（截至快照） |

## 5. 维护

- 每次完成路线图条目，更新本文件的表格与证据。
- 证据优先写符号名（函数/类），行号只作辅助，避免漂移。
