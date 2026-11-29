# VST 宿主商业化对标与后续优化计划

Status: 计划文档（本次只新增/调整文档，未修改代码）。

- 快照：2026-11-28，基于 `feature/vst-improvements` 的**当前工作树**，包含尚未提交的自动打开编辑器、共享参数面板（`HostedPluginPanel`）、VST2 `reloadPlugin` 等改动。
- 目标：以 Cubase / Nuendo、Studio One、REAPER、Bitwig、Ableton Live、Logic Pro 等商业宿主为功能基线，补齐 LMMS 在 VST2/VST3 托管上的**正确性、工作流、路由与生态**差距。
- 范围：以 VST 为主，包含必要的宿主公共基础设施（传输同步、自动化、PDC、混音路由、导出、插件管理）；LV2 只在共享接口受影响时一并处理。
- 性质：实现顺序建议与验收标准，**不代表上游已接受**；大改动仍应先在 upstream 开 issue / 讨论。

English abstract: this document is a follow-up parity plan for the VST2/VST3 hosting work. It records the current state, the remaining gaps against commercial DAWs, and a milestone-based roadmap (M0-M7) with acceptance criteria. It is based on the working tree as of 2026-11-28 and does not change any code.

相关文档：

- `doc/vst3-implementation-plan.md`：VST3 P1-P6 已完成，本文承接其 "Open work" 之后的对标工作。
- `doc/plugin-hosting-improvement-plan.md`：VST2/LV2 的 P6 硬化计划；本文不重复其条目，只补 VST 视角。
- `doc/pdc-design.md`、`doc/automation-timing-design.md`、`doc/plugin-host-unification.md`。
- 上游 issue 映射：#4715（VST3）、#6560（CLAP）、#7475（VST3 + sidechain）、#6666（freeze/bounce）、#4510（PDC）、#1472（MIDI）。

---

## 0. 摘要

当前 VST 托管的**骨架已经达到中端商业宿主水平**：三种格式、独立扫描进程与缓存、VST3 的远程 DSP/编辑器与看门狗、采样级参数自动化、PDC、侧链与第二对立体声输出、共享参数面板。

真正的差距集中在三层：

1. **正确性**：VST3 的传输上下文（position/cycle/拍号/效果器 tempo）、MIDI 输出、采样率变化、VST2 崩溃恢复、参数手势 undo、SysEx。
2. **工作流**：预设文件（`.vstpreset`、fxp/fxb）、音源多输出、插件管理器、参数 UI 完整性、PDC 可见性、Freeze/Bounce。
3. **生态**：CLAP、VST3 高级接口、离线渲染模式、32-bit/shell 兼容、Windows/macOS 进程隔离与打包。

建议顺序（详见第 4 节）：**M0 收尾 → M1 传输 → M2 MIDI → M3 可靠性 → M4 预设与管理 → M5 路由 → M6 渲染 → M7 生态**。

---

## 1. 范围、方法与基线

### 1.1 范围

- 托管格式：VST2、VST3；LV2 仅在共享 `PluginHost`/`HostedEffect`/`HostedInstrument` 受影响时同步修改。
- 生命周期：扫描 → 加载 → 处理 → 编辑器 → 状态保存/恢复 → 卸载/崩溃恢复。
- 宿主能力：传输同步、自动化、PDC、侧链/多输出、渲染导出、插件管理 UI。
- 不包含：LMMS 自身作为插件（另立项目）、ARA、环绕/多总线第一版、原生 Wayland 嵌入。

### 1.2 方法

以读代码为准，不以文档中的 "done" 为准；文档只用于交叉验证。复核命令示例：

```bash
git grep -n "outputEvents" plugins/Vst3Base/Vst3Host.cpp
git grep -n "setTempo\|setPlaying" src/core/HostedEffect.cpp
git grep -n "sampleRateChanged" plugins/VstBase/VstPlugin.cpp plugins/Vst3Instrument plugins/Vst3Effect
git grep -n "beginEdit\|endEdit" plugins/Vst3Base/Vst3Host.cpp
git grep -n "MidiSysEx" src/core/HostedInstrument.cpp
```

### 1.3 商业宿主基线（按能力维度，不按品牌逐项对照）

| 维度 | 商业宿主的普遍做法 |
|---|---|
| 传输上下文 | 插件每块都能拿到播放状态、song position、循环区间、拍号、小节/拍位置；seek/loop 后立即纠正 |
| MIDI | 插件 MIDI 输出可驱动其它乐器；SysEx 可透传；效果器也可产生 MIDI |
| 采样率/设备 | 设备或工程采样率变化时重建/重配插件处理 |
| 崩溃 | 插件崩溃不拖死宿主，自动重载或明确标记失效，状态可恢复 |
| 参数 | 一次旋钮拖拽 = 一个 undo 步骤；参数有名称/单位/步进；支持 MIDI learn 与自动化写入模式 |
| 预设 | 插件内 program/unit + 用户预设文件（`.vstpreset`、fxp/fxb）+ 预设库/收藏/搜索 |
| 路由 | 音源多输出到独立通道；按插件实例选侧链源；多 aux/总线 |
| 混音 | 延迟可见、延迟变化平滑、导出与实时一致、插件电平表 |
| 渲染 | freeze / bounce in place；离线模式；尾音处理 |
| 管理 | 启用/禁用/黑名单、后台扫描与进度、自定义路径、分类/收藏 |
| 生态 | CLAP/ARA 等新格式；VST3 高级接口；跨平台打包与 CI |

---

## 2. 当前已达商业同级的基线

| 能力 | 证据（当前工作树） |
|---|---|
| VST2 / VST3 / LV2 原生托管 | `plugins/Vst2Instrument`、`plugins/Vst3Instrument`、`plugins/Vst3Effect`、`plugins/Lv2Instrument` |
| 独立扫描进程 + JSON 缓存 + 失败记忆 | `plugins/Vst3Base/Vst3Scanner.cpp`、`Vst3List.cpp`、`src/core/PluginScanCache.cpp` |
| 进程隔离 | VST2：`src/core/RemotePlugin.cpp`（QProcess）；LV2：`plugins/Lv2Host/Lv2Host.cpp`；VST3：`Vst3RemoteHostClient` + `dsp-host` + `editor-host`（Linux） |
| 看门狗与自动重启 | VST3 DSP/editor（P5.5/P5.6）；LV2 host 崩溃隔离 |
| PDC（轨道、send、导出裁剪） | `src/core/Mixer.cpp` `updateLatencyCompensation()`；`include/DelayLine.h` |
| 采样级参数自动化 | VST2 `IdVstParameterEvents` + 子块处理；VST3 `IParameterChanges` + sample offset |
| 侧链 + 第二对立体声输出 | `include/Effect.h`、`src/core/HostedEffect.cpp`、`Mixer::setChannelSidechain/setChannelMultiOutput` |
| 编辑器 | `src/gui/X11EditorWindow.cpp`、`Vst3RemoteEditorClient`（IRunLoop、resize、content scale） |
| 预设/程序 | VST3 program 列表与效果器 unit 选择；VST2 效果器 fxp/fxb 与 program 列表；旧 VeSTige 音源 fxp/fxb（新面板待补） |
| 统一参数面板 | 未提交的 `include/HostedPluginPanel.h`、`src/gui/HostedPluginPanel.cpp`（GUI/参数/预设/过滤/重载） |
| 交互式加载自动打开 GUI | 未提交的 `InstrumentTrack::loadInstrument` 钩子 + `Instrument::requestShowEditor()` |

> 注意：上表最后两项仍在工作树中，提交前需要先处理 M0-1/M0-3。

---

## 3. 差距清单

### 3.1 P0：正确性问题（优先修）

#### P0-1 VST3 传输上下文不完整

- 现状：
  - `src/core/HostedEffect.cpp` 从不调用 `setTempo()` / `setPlaying()`，VST3 效果器拿不到速度与播放状态。
  - `plugins/Vst3Base/Vst3Host.cpp` 的 `ProcessContext` 只填 `sample_rate`、自增的 `projectTime`、`bpm`；拍号硬编码 `4/4`；`project_time_quarters`、`bar_position_quarters`、`cycle_*`、`samples_to_next_clock` 均未填。
  - `project_time_in_samples` 与 `continuous_time_in_samples` 使用同一个自增计数器，没有 seek，也没有循环回绕。
  - `IProcessContextRequirements` 未处理。
- 商业基线：Cubase/REAPER/Bitwig 在每块处理前提供完整 transport，seek/loop 后插件内部时间轴立即对齐；VST2 路径（`RemoteVstPlugin.cpp` 的 `VstTimeInfo`）其实已经做到。
- 影响：tempo-sync 延迟/LFO/合唱/颗粒、依赖 song position 的步进/琶音、循环播放时的时间轴漂移。
- 验收：
  - fake VST3 插件记录 context；在 120BPM、循环 4-8 小节、seek 到任意位置时，position/cycle/拍号正确。
  - VST3 效果器收到 tempo/playing 变化。
  - 现有工程与导出结果不发生非预期变化。

#### P0-2 VST3 MIDI 输出被丢弃

- 现状：`Vst3Host.cpp` 的 `outputEvents` 只有 `clear()`，从未读取；`Vst3PluginHost::capabilities().supportsMidiOut = false`。
- 商业基线：插件 MIDI 输出可驱动其它乐器（琶音器、和弦生成器、音序器），VST2/LV2 路径已支持一跳。
- 影响：VST3 生成类插件无法参与 LMMS 编曲，是功能级缺失。
- 验收：
  - fake VST3 音序器输出固定音符，路由到第二条音轨后可渲染出声音。
  - stop/seek 后无 stuck notes。
  - `capabilities.supportsMidiOut` 与实际能力一致。

#### P0-3 VST3 不响应采样率变化

- 现状：VST2 在 `VstPlugin.cpp` 连接 `AudioEngine::sampleRateChanged`；VST3 的 instrument/effect 没有连接，`Vst3Host::setSampleRate` 没有 LMMS 侧调用者。
- 商业基线：设备切换或工程/导出采样率变化时重建插件处理。
- 影响：运行中切换设备采样率，或以不同采样率导出时，VST3 仍按加载时采样率运行（音高/速度错误）。
- 验收：44.1k ↔ 48k 切换、44.1k 工程导出 48k，渲染音高与时长正确。

#### P0-4 VST2 崩溃后不自动恢复

- 现状：`RemotePlugin::processFinished()` 只 `invalidate()`；`Vst2CrashTest` 只验证宿主不被拖死；VST3 有 2 秒看门狗与自动重启。
- 商业基线：崩溃后自动重载或明确标记失效，工程仍可保存/继续。
- 影响：VST2 插件一次崩溃即永久静音，只能手动 Reload。
- 验收：fake crash VST2 杀死子进程后，宿主静音不超过一个超时窗口，随后自动重启并恢复状态（可禁用）。

#### P0-5 VST3 参数手势没有 undo

- 现状：`Vst3Host.cpp` 的 `componentHandler.beginEdit/endEdit` 是空 lambda；`HostedPluginModels` 没有 `addJournalCheckPoint()`。VST2 在 `Vst2HostedInstrument.cpp` / `VstEffectControls.cpp` 已有。
- 商业基线：一次拖拽/一段编辑合并为一个 undo 步骤。
- 影响：插件面板上拧旋钮无法撤销，和宿主行为不一致。
- 验收：VST3 参数拖拽后一次 Ctrl+Z 回到拖拽前，且不产生多次撤销点。

#### P0-6 SysEx 全线不通

- 现状：`HostedInstrument::handleMidiEvent` 对 `MidiSysEx` 直接 `return false`；VST3 事件侧没有 SysEx 映射；LV2 只处理常规 MIDI。
- 商业基线：SysEx 透传（音源编辑器、硬件控制、MIDI 文件）。
- 影响：依赖 SysEx 的插件功能不可用，MIDI 导入会丢事件。
- 验收：SysEx 经 VST2/VST3/LV2 输入输出往返不丢字节；stop 后清理正确。

### 3.2 P1：工作流与路由

| 编号 | 差距 | 现状 | 商业基线 | 影响 |
|---|---|---|---|---|
| P1-1 | 预设文件 | VST3 无 `.vstpreset` 导入/导出；VST2 音源新面板没有 fxp/fxb 打开/保存（旧 VeSTige 有）；效果器仅 fxp/fxb | 用户预设库、收藏、搜索、A/B、上一/下一 | 换工程/分享音色困难 |
| P1-2 | 音源多输出 | `HostedInstrument` 只有一对输出；第二对立体声仅对 effect 实现 | Kontakt/DrumGizmo 式多路输出到独立通道 | 多轨鼓/采样器无法分轨混音 |
| P1-3 | 侧链粒度 | 只能按 mixer 通道选一个源；不能按插件实例选源/多 aux | 每插件侧链源、pre/post、多 aux | 同一通道多个压缩器无法分别取源 |
| P1-4 | 插件管理 | 只有 "Rescan"；无启用/禁用/黑名单；扫描同步阻塞；VST3 无自定义路径 UI | 插件管理器、后台扫描、进度/取消、路径与分类 | 插件多时启动/重扫体验差 |
| P1-5 | 参数 UI | VST3 效果器只显示前 64 个参数；无 unit 分组/单位显示；无 MIDI learn、无自动化写入模式 | 参数树、硬件 CC 映射、touch/latch/write | 大插件难以自动化 |
| P1-6 | 电平与对比 | 无 per-plugin 输入/输出表、A/B、"最后触碰参数" | 标配 | 混音与调参效率低 |
| P1-7 | PDC 可见性/上限 | 无 UI；延迟上限 `DelayLine::maxFrames = 8192`；延迟变化无 crossfade | 按需分配、平滑切换、界面可见 | 大 look-ahead 插件被截断/产生 click |
| P1-8 | 编辑器体验 | Wayland 仅 XWayland 浮动；嵌入视图键盘/滚轮转发不完整；VST2 HiDPI 不统一；不保存可见性 | 原生嵌入、完整输入转发、记忆布局 | 高频操作摩擦 |
| P1-9 | Freeze/Bounce | 无 freeze / render in place | 重插件工程刚需 | CPU 与工程规模受限 |
| P1-10 | 自动打开触发面过宽 | 未提交钩子在 `PresetPreviewPlayHandle` 预览时也触发（`PresetPreviewPlayHandle.cpp` → `loadInstrument`） | 只在用户显式插入时打开 | 浏览预设会弹窗 |

### 3.3 P2：生态与长期

| 编号 | 差距 | 说明 |
|---|---|---|
| P2-1 | CLAP | 无原生支持，仅 bundled Carla 间接；上游 #6560 呼声高 |
| P2-2 | ARA | 无；Melodyne/Vocalign 类工作流不可用，建议另立项目 |
| P2-3 | VST3 高级接口 | `IComponentHandler2`、`IMidiMapping`、note expression/MPE、`IUnitHandler`、`IHostApplication::createInstance`、`IPlugInterfaceSupport` 缺失，部分插件降级 |
| P2-4 | 离线渲染 | `process_mode` 恒为 `V3_REALTIME`；导出时不进 `kOffline` |
| P2-5 | 32-bit / shell | 32-bit VST 未实测；VST2 shell DLL（一个 DLL 多插件）大概率只列第一个（待核实） |
| P2-6 | VST2 host callback | file selector 返回 0，多个 2.4 回调仍为 stub |
| P2-7 | 跨平台 | VST3 远程 DSP 在 Windows/macOS 是 stub（in-process）；打包/CI 矩阵/install rules 未完成 |
| P2-8 | 能力标志滞后 | `Vst3PluginHost`/`Vst2PluginHost` 的 `capabilities.hasEditor/supportsMidiOut` 固定 false，与实际不符，误导共享 UI 与后续统一内核 |
| P2-9 | 扫描/缓存边界 | 扫描同步、无进度；缓存失败项缺少 UI 解释 |
| P2-10 | 参数/自动化模型 | 无 automation write/touch/latch、无 MIDI learn（宿主级，非 VST 专项） |

---

## 4. 里程碑与任务

规模标记：S ≤ 1 周，M 2-4 周，L 4-8 周，XL > 8 周（单人估算，假设上游 ABI 无大变动）。

### M0：收尾与一致性（S）

目标：先把未提交工作与抽象层收干净，避免后续返工。

- [ ] M0-1 收敛自动打开触发：排除预设预览、工程模板、导入、撤销/重做；改为显式 `userInitiated` 参数或检查预览轨道。
- [ ] M0-2 修正 `PluginHostCapabilities`：`hasEditor`、`supportsMidiOut` 按实际填，补测试。
- [ ] M0-3 VST3 效果器参数 UI 改用共享面板（或至少提高 64 上限并显示 unit）。
- [ ] M0-4 保存/恢复编辑器可见性（VST2/VST3），项目重开不批量弹窗。
- [ ] M0-5 VST2 自动打开在 `createUI` 之前的时序处理（延迟到视图创建）。
- [ ] M0-6 文档同步：更新 `doc/vst3-plugin-hosting.md` 与 `doc/vst-plugin-hosting.md` 的已知限制。

验收：浏览 VST 预设/加载工程不弹窗；`capabilities` 单测通过；现有 ctest 全绿。

### M1：传输上下文与时间线（M）

目标：让 VST3 在速度、位置、循环、拍号上与 VST2/商业宿主对齐。

- [ ] M1-1 `HostedEffect` 传递 tempo/playing（按变化触发，避免每块 IPC）。
- [ ] M1-2 VST3 `ProcessContext` 填 `project_time_quarters`、`bar_position_quarters`、`cycle_start/end`、拍号、`samples_to_next_clock`；`project_time` 与 `continuous_time` 分离。
- [ ] M1-3 seek/loop 时同步或重置 host 时间；处理 `IProcessContextRequirements`。
- [ ] M1-4 VST3 共享音频协议补 position/cycle/拍号（当前只有 tempo/playing）。
- [ ] M1-5 导出/离线：为渲染路径提供 offline 标志，`process_mode` 使用 `V3_OFFLINE`（可与 M6 合并）。
- [ ] M1-6 测试：fake VST3 录制 context；seek、循环、效果器 tempo 用例。

验收：循环播放 8 小节后 position 正确；tempo 变化即时反映到效果器；导出与实时一致。

### M2：MIDI 完整性（M）

目标：MIDI 输入/输出在三种格式上一致，支持 SysEx。

- [ ] M2-1 `PluginHost` 增加 MIDI 输出排空接口；`Vst3Host` 读取 `outputEvents` 并映射为 `PluginMidiEvent`。
- [ ] M2-2 `Vst3PluginHost`/`HostedInstrument` 路由 MIDI 输出到轨道 MIDI 口或一跳内部目标；效果器 MIDI 输出补上。
- [ ] M2-3 SysEx：扩展 `PluginMidiEvent` 载荷；VST2/VST3/LV2 输入输出贯通。
- [ ] M2-4 测试：fake VST3 琶音器驱动第二条音轨；SysEx 往返；stop/seek 无 stuck notes。

验收：VST3 生成类插件可编曲；SysEx 不丢字节；三种格式行为一致。

### M3：可靠性与状态（M）

目标：崩溃可恢复、采样率正确、参数编辑可撤销。

- [ ] M3-1 VST2 看门狗与自动重启（复用 VST3 的超时/状态恢复策略，可用环境变量关闭）。
- [ ] M3-2 VST3 响应 `sampleRateChanged`：重配或重启 host，保持状态与编辑器。
- [ ] M3-3 VST3 块大小变化路径复核（`setupProcessing` 已有，补设备变化用例）。
- [ ] M3-4 VST3 `beginEdit/endEdit` → journal checkpoint；`performEdit` 不重复建点。
- [ ] M3-5 测试：fake crash VST2 自动恢复；SR 切换；undo 单步。

验收：崩溃后自动恢复；44.1k↔48k 正确；一次拖拽一个 undo。

### M4：预设与插件管理（M）

目标：接近商业宿主的音色管理与插件治理。

- [ ] M4-1 `.vstpreset` 导入/导出（VST3 component/controller state + 类 ID + 版本头）。
- [ ] M4-2 VST2 音源面板恢复 fxp/fxb 打开/保存；效果器保持一致。
- [ ] M4-3 用户预设库：目录、命名、收藏/最近、搜索；与 program/unit 列表并列。
- [ ] M4-4 插件管理器：启用/禁用、黑名单、失败原因、后台扫描与进度/取消。
- [ ] M4-5 VST3 自定义搜索路径（`ConfigManager` + UI），与 `VST3_PATH` 合并去重。
- [ ] M4-6 per-plugin 电平表、"最后触碰参数"（可与 M5 合并）。
- [ ] M4-7 测试：预设文件往返；管理器配置往返；扫描取消。

验收：音色可保存/分享/搜索；坏插件可解释并可禁用；扫描不阻塞 UI。

### M5：路由与混音（L）

目标：多输出与侧链达到可用的商业粒度，PDC 可观测。

- [ ] M5-1 音源多输出：`HostedInstrument` 增加次级输出，映射到 mixer 通道；命名/增益策略；超过两对的降级提示。
- [ ] M5-2 侧链改为按插件实例选源（保留通道级作为默认）；多 aux 的设计与上限。
- [ ] M5-3 PDC：UI 显示每插件/轨道/总线延迟与总量；延迟变化 crossfade；按需分配延迟线或明确上限。
- [ ] M5-4 测试：fake 多输出音源、双压缩器独立侧链、延迟变化无 click。

验收：Kontakt 类多输出可分轨；同通道两个压缩器可取不同侧链；延迟可见且切换平滑。

### M6：渲染与工作流（M-L）

目标：补齐重插件工程的生产力功能。

- [ ] M6-1 Freeze / render in place（复用 `ProjectRenderer::renderTracks`，与 PDC 对齐）。
- [ ] M6-2 导出尾音（reverb/delay tail）选项；与离线模式配合。
- [ ] M6-3 A/B、预设上一/下一、init patch。
- [ ] M6-4 MIDI learn / automation write 模式：先做设计文档，确认与 LMMS 自动化模型的兼容性。
- [ ] M6-5 测试：freeze 后与原轨相位/电平平齐；尾音长度正确。

验收：CPU 重工程可 freeze；导出尾音不截断；A/B 不丢状态。

### M7：格式与生态（L/XL）

目标：补齐长期竞争力，按社区票数排序。

- [ ] M7-1 CLAP 设计 spike（复用 `PluginHost` 内核；C ABI 友好），再决定是否实现。
- [ ] M7-2 VST3 高级接口：`IComponentHandler2`、`IMidiMapping`、note expression/MPE、`IUnitHandler`、`IHostApplication::createInstance`、`IPlugInterfaceSupport`。
- [ ] M7-3 Windows/macOS 的 VST3 远程 DSP 与打包；CI 矩阵（`WANT_VST3 ON/OFF`）、install rules、release notes。
- [ ] M7-4 32-bit VST 实测；VST2 shell DLL 支持（先核实再实现）。
- [ ] M7-5 VST2 host callback 补全（file selector、2.4 回调）。
- [ ] M7-6 ARA：另立项目，不在本计划内承诺。

验收：CLAP 至少完成设计与可行性结论；VST3 高级接口的 fake 插件测试；三大平台构建/打包通过。

### 依赖与并行

- M0 必须先做（避免在错误触发面上继续叠加）。
- M1 与 M2 可并行；M3 与 M4 可并行。
- M5 依赖 M1 的 transport 与现有 PDC 基础。
- M6 依赖 M5 的 PDC 与 M1 的 offline 标志。
- M7 独立，可随时插入；CLAP 应先 spike 再排期。

---

## 5. 验收与测试矩阵

### 5.1 自动化测试（ctest）

| 测试 | 覆盖 |
|---|---|
| `Vst3PluginHostTest` | 参数、状态、aux sidechain、bus 布局 |
| `Vst3RemoteBusTest` | 远程协议下的多总线 |
| `Vst3ProjectTest` | component/controller 状态工程往返 |
| `Vst3AutomationTest` / `HostedPluginModelsTest` | 参数自动化与模型队列 |
| `HostedInstrumentTest` / `HostedEffectTest` | 通用宿主包装、sidechain/第二输出 |
| `Vst2PluginHostTest` / `X11EditorWindowTest` / `PluginScanCacheTest` | VST2 适配、X11 编辑器、扫描缓存 |
| `Vst2CrashTest` | VST2 子进程崩溃隔离；M3 后扩展为自动恢复 |
| `Lv2PluginHostTest` / `Lv2HostClientTest` | LV2 端口、状态、sidechain、崩溃 |
| `MixerSidechainTest` | 侧链/多输出路由与 XML |
| `DelayLineTest` | 延迟线与块边界 |
| 新增（M1-M3） | context 录制、MIDI 输出、SR 切换、undo 单步、SysEx 往返 |

### 5.2 手工插件矩阵（每次发布前）

- 音源：Surge XT、Dexed、OB-Xf、sfizz（单/多）、Pianoteq（LV2/VST3）。
- 效果：Surge XT Effects、一款 sidechain 压缩器、一款多输出采样器（如 DrumGizmo/Kontakt，按许可）。
- 编辑器：xcb 嵌入、Wayland/XWayland 浮动、远程 host 重启。
- 传输：tempo-sync 延迟、循环播放、seek、44.1k↔48k、导出。
- 恢复：VST2/VST3 崩溃、插件管理器禁用、工程重开。

### 5.3 完成定义（每个里程碑）

- `ctest` 全绿；`check-namespace`、`check-strings`、`tests/scripted/verify` 通过。
- 新增行为有 fake 插件或单测覆盖；手工矩阵对应项通过。
- 工程格式向后兼容；已有 VST2/LV2/VST3 工程无数据丢失。
- 文档更新：`doc/vst3-plugin-hosting.md`、`doc/vst-plugin-hosting.md` 和相关设计文档。
- AppImage/tar.gz 构建仍可用（M7 前至少本地验证）。

---

## 6. 非目标

- 不承诺第一版 surround/多总线、note expression/MIDI 2.0 的完整支持。
- 不做原生 Wayland 嵌入（继续 XWayland）。
- ARA、LMMS-as-plugin 不纳入本计划。
- 不改变现有 `.mmp/.mmpz` 兼容性；不引入不可选的硬依赖（VST3/CLAP 仍为可选构建）。
- 不为了对标而复制商业宿主的 UI；目标是功能与正确性。

---

## 7. 风险与依赖

| 风险 | 说明 | 缓解 |
|---|---|---|
| 传输字段错误 | 错误的 position/cycle 比不提供更糟 | fake 插件录制 + 手工循环/seek 矩阵 |
| IPC 协议膨胀 | VST3 远程协议改动多，易回归 | 版本化消息、默认回退 in-process、fake 测试 |
| PDC 图错误 | 反馈/永久静音 | 现有 cycle 检查 + 脉冲/相位测试 + saturation 警告 |
| 采样率重载 | 重载丢状态/编辑器闪断 | 先保存 state，再重建，最后恢复编辑器 |
| CLAP 范围 | 新格式容易失控 | 先 spike，按 `PluginHost` 能力矩阵评估 |
| 上游合并 | fork 改动大，冲突多 | 小步提交、按里程碑拆 PR、保持文档同步 |
| 许可 | Travesty/VST3 SDK | 维持当前 "不链接插件 C++ ABI" 的策略 |

---

## 8. 证据索引（2026-11-28 快照）

| 结论 | 证据 |
|---|---|
| VST3 效果器无 tempo/playing | `src/core/HostedEffect.cpp`（无 `setTempo/setPlaying` 调用） |
| VST3 context 字段不全 | `plugins/Vst3Base/Vst3Host.cpp` `process()`：拍号 4/4、position 自增、无 cycle |
| VST3 MIDI 输出丢弃 | `Vst3Host.cpp` `outputEvents` 仅 `clear()` |
| VST3 采样率不更新 | `plugins/VstBase/VstPlugin.cpp` 有 `sampleRateChanged`；VST3 无 |
| VST2 崩溃仅隔离 | `src/core/RemotePlugin.cpp` `processFinished()` |
| VST3 手势无 undo | `Vst3Host.cpp` `beginEdit/endEdit` 空实现 |
| VST2 手势有 undo | `Vst2HostedInstrument.cpp`、`VstEffectControls.cpp` 调用 `addJournalCheckPoint()` |
| SysEx 丢弃 | `src/core/HostedInstrument.cpp` `MidiSysEx` 分支 |
| PDC 上限 | `include/DelayLine.h` `maxFrames = 8192` |
| VST3 效果器参数上限 64 | `plugins/Vst3Effect/Vst3EffectControlDialog.cpp` |
| 音源无多输出 | `include/HostedInstrument.h` 仅 `m_outputLeft/Right` |
| 预设缺失 | 全仓无 `.vstpreset`；`Vst2InstrumentView` 无 fxp/fxb |
| 能力标志滞后 | `Vst3PluginHost.cpp`、`Vst2PluginHost.cpp` `capabilities` |
| 离线模式恒实时 | `Vst3Host.cpp` `V3_REALTIME` |
| 预览触发自动打开 | `src/core/PresetPreviewPlayHandle.cpp` → `loadInstrument()` |

> 行号会随工作树变化，引用以函数/文件为准。

---

## 9. 维护方式

- 每完成一个里程碑，更新对应 `[ ]` 与第 8 节证据（删除已修复项，补新发现）。
- 新增差距先进入第 3 节表格，再决定放入哪个里程碑；不要直接改里程碑顺序。
- 与上游 issue 同步：#4715（VST3）、#6560（CLAP）、#7475（sidechain）、#6666（freeze）、#4510（PDC）、#1472（MIDI）。
- 本计划与 `doc/vst3-implementation-plan.md` 的关系：后者记录 P1-P6 的"如何做"，本文记录"接下来往商业宿主靠还差什么、按什么顺序补"。
