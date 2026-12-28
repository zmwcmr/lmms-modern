# Plugin hosting roadmap

Snapshot 2026-12-16 · `develop` at `ad8742243` · [Current compatibility](COMPATIBILITY.md) · [Project priorities](../roadmap.md)

Use the [workflow tests](../daw-benchmarks.md) to decide what to ship. A–I identify areas of work.
The old M1–M6 sequence and aggregate completion percentages have been retired. A working adapter,
a real plugin passing a test and a producer finishing a project are different claims.

## Next work in order

| Order | Scope | Acceptance |
|---|---|---|
| 1 | **E4 / F5** Save and recovery, T1 and T3 | Save with a busy or failed child and with a failed file replacement. Report failure, preserve the last good project, retain recoverable plugin state, and keep unrelated tracks running. Include missing plugins on reopen and reinstall. |
| 2 | **A1–A3 / H3 / G1** Transport, T2 | Capture the actual host inputs from a song through both local and isolated paths. Compare loop bounds, valid bits, continuous time, seek and changing meter at block boundaries. Test LV2 position forwarding and the freewheeling control designation. |
| 3 | **F2b / F5 / H7** Isolation under load, T3 | Inject a busy control transaction, a single late block, a sustained stall and a crash. Check the second instance, reload, state, timing, CPU and memory at multiple device periods. Record real-plugin soak results separately. |
| 4 | **C4 / C5 / H6** Routing and compensation, T7 | Exercise four stereo instrument outputs including main, a silent main, two effects needing different triggers, XML round-trip and the delay limit. Verify audio at mixer destinations, including real CLAP instruments and effects. |
| 5 | **G2 / G3 / G4** Render, T8 and T9 | Preserve sidechain triggers and tails across export rates. Define the tap point before implementing bounce. Freeze must release processing load and restore the editable state after reopening. |

The first three can be tested independently. Use one process per isolated instance for DSP and its UI.
Live processing submits work and consumes earlier results without waiting. Skip the affected block on a
busy control path. Reserve bounded waiting for offline work and control operations. See
[Carla's bridge](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/plugin/CarlaPluginBridge.cpp#L1829)
for the live/offline distinction and [Bitwig's isolation modes](https://www.bitwig.com/userguide/latest/vst_plug-in_handling_and_options/)
for the comparison configuration.

## Area index and remaining coverage

| Area | Implemented scope | Remaining work |
|---|---|---|
| A · Transport and events | A1 VST3 context, A2 VST2 time, A3 local LV2 position, A4 SysEx input and A5 program feedback | Close the transport gaps above. Check payload limits, jumps, hanging notes and plugin-originated MIDI by format. |
| B · Parameters | B1 feedback and gestures, B2 display text, B3 VST3 units, B4 frame offsets, B5 control binding, B6 bypass | Test Touch/Latch release and undo, dense automation beyond queue capacity, controller takeover, CLAP module groups and LV2 block boundaries. |
| C · Buses | C0 shared bus API, C1 VST3, C2 LV2, C3 VST2 channel pairs, C4 output destinations and C5 mixer sidechains | Distinguish a selectable effect bus from independent routing of every output. Add per-instance sources and pin mapping only with state and latency tests. |
| D · Discovery | D1 manager, D2 disabled entries and safe mode, D3 progress and cancellation, D4 favorites and recents, D5 crash feedback | Exercise cold and warm scans, cancellation and restart, a failed class in a multi-class bundle and missing helpers in an installed build. |
| E · Presets and projects | E1 browsing, E2 snapshots and defaults, E3 file management, E4 path diagnostics, E5 program synchronization, E6 preset errors | Verify resource relocation without corrupting opaque state. Test different plugin IDs, moved files, missing banks and a failed save. CLAP preset discovery and LV2 user preset authoring need separate coverage. |
| F · Isolation | F1 LV2 default isolation, F2 watchdogs, F2b buffered processing, F2c shared host policy, F3 crash reports | F5 long runs with controlled failures, explicit evidence of lost edits and limits on recovery. |
| G · Rendering | G1 format-specific export signals, G2 bounded tail, G4 reconfiguration | G3 reversible rendering belongs to the project workflow. Cover late echoes and distinguish individual track exports from bus stems. |
| H · CLAP | H1 vendored ABI, H2 scanner, H3 processing, H4 X11 editors, H5 automation, H6 bus support | H6 real routing, H7 plugin matrix and soak remain open. See [the checklist](formats/clap.md). |
| I · Interaction | I1 scale negotiation | Verify mixed DPI and window state (I3), large parameter lists (I4), search (I5) and reproducible scans (I7). Evaluate inline views (I2) and per-note expression/MPE/MIDI 2.0 (I6) against concrete projects. |

## How to close an item

Use [FakePluginHost](../../tests/src/core/FakePluginHost.h) and the existing LV2 and fake format fixtures for
repeatable tests. Record the commit, build, plugin version, process mode, device settings, input, expected
output and observed result. Keep skipped and untested cases visible.

- **State and policy** — `PluginHostPolicyTest`, `PluginProcessSupervisorTest`, `PluginCrashReportTest`,
  `Vst3ProjectTest`, `Lv2HostClientTest`, `Vst2CrashTest` and `ClapRemoteHostClientTest`.
- **Timing and routing** — `SongAutomationTest`, `Vst3AutomationTest`, `HostedPluginModelsTest`,
  `HostedInstrumentTest`, `HostedEffectTest`, `MixerSidechainTest`, `AudioBusHandleTest` and `Vst3RemoteBusTest`.
- **Interface and discovery** — `HostedPluginPanelTest`, `PluginScanManagerDialogTest`, `PluginScanNotifierTest`,
  `ClapScanTest` and X11 tests on a display. Add [real-plugin probes](../../tests/stress/plugins/README.md)
  and [soak runs](../../tests/stress/soak/README.md) where required.

Hosting work lands on `develop`. Update this page and [COMPATIBILITY.md](COMPATIBILITY.md) together.
Keep platform-specific evidence separate. Native Windows/macOS editors and additional Wine coverage are
project-level decisions. Existing VST2 bridge options are described in [the VST2 guide](formats/vst2.md).

## Historical implementation notes

The following dated notes retain the original implementation context. For current limits use the matrix
above and the compatibility page. The earlier detailed plans can be read with
`git show ad8742243:doc/plugin-hosting/ROADMAP.md`.

### 2026-12-02 本轮进展

- 合并 `develop`，带入接口缩放（I1 对 VST3/LV2 部分生效）。
- CLAP 编辑器黑窗修复：
  - `ClapPluginHost` 实现 `clap.timer-support`：JUCE 插件依赖它的
    `on_timer` 派发消息队列。
  - `ClapPluginHost` 实现 `clap.posix-fd-support`：ARIA 插件通过它
    处理 X11 连接事件。
  - 进程内编辑器用 16ms `QTimer` 泵 `onMainThread()`；隔离宿主按
    最近定时器/fd 调整等待时间。
  - 编辑器按插件尺寸 resize、非可缩放插件固定尺寸、关闭请求移出
    X11 事件泵；`X11EditorWindow.cpp` 编入 CLAP 插件，修复进程内
    链接失败。
- CLAP transport 已实现：`process->transport` 与 transport 事件提供
  速度、拍号、位置、循环与播放状态。
- CLAP 参数回传/手势已实现：插件 GUI 改参数会更新 LMMS 模型并生成
  撤销检查点；进程内与隔离宿主两条路径都验证过。
- CLAP 效果面板已实现：Bypass、Show GUI、参数旋钮、侧链输入选择；
  并修复 `ClapEffect::nodeName()` 返回 `clapeffect` 导致效果链把它
  替换成 DummyEffect 的问题。
- CLAP host 扩展补齐：gui/state/latency/log/thread-check；`clap.render`
  跟随 transport 的 offline 标志切换实时/离线模式；参数回传和
  `mark_dirty` 都会标记工程已修改。
- `ClapInstrumentView` 接入 Routing/A/B/Portability/Default/Reload；
  效果选择对话框新增 CLAP 分类；`ClapEffectControlDialog` 已有侧链。
- 修复最小 CLAP 工程加载时 `loadSettings()` 把 `file`/`id` 覆盖成空值
  的问题（现在只在非空且变化时更新/重载）。
- CLAP 参数显示值接入 `value_to_text`（进程内直接调用，隔离宿主批量
  请求）；同时修复远程客户端按数组下标而非参数 ID 存值的问题，远程
  参数编辑现在能真正到达插件。
- CLAP 效果对话框补齐 A/B 快照、Portability，以及每个参数旋钮下方的
  插件原生显示值。
- CLAP 效果额外输出：`HostedEffect` 支持最多 4 条输出总线，效果对话框
  可选择总线并设置增益；用双输出测试插件验证了 UI 与双总线 process
  路径。
- CLAP 隔离宿主加入看门狗：处理超时标记宿主失效，2 秒后自动重启并
  恢复缓存状态与参数值。
- 已手工验证：Dexed 1.1.0、OB-Xf 1.0.3、sforzando（ARIA）在
  隔离宿主与进程内两种模式下都能显示并交互。

### 2026-12-05 至 12-06 进展

- 分支：插件托管分支改名为 `feature/plugin-improvements`（文档与远端
  同步）；合并 `upstream/master` 16 个提交。
- 稳定性巡检于 2026-12-05 13:30 停止：`stability/STOP` 保留，8 条 lane
  全部 DEAD，细节见 `stability/REPORT.md`。
- 修复：
  - LV2 空实例不再进入 `lilv_instance_run`（reload、采样率切换或隔离
    宿主启动失败时）。
  - VST3 扫描器、DSP 宿主与 CLAP 宿主都通过 `LMMS_PLUGIN_DIR` 查找
    助手可执行文件。
  - `VstSyncController::playbackJumped` 改为原子访问，共享内存布局不变。
  - TSAN 残留栈复核为 fd 复用与堆复用误报，不是模型字段竞争。
- 音频线程（§8 F2b）：VST3/CLAP 共享音频槽按配置的缓冲周期数分配；
  GUI 事务的共享内存锁移出音频线程，等待改为有截止时间。
- CLAP：编辑器先定尺寸后显示并传接口缩放（H4/I1）；note 事件按插件
  声明的 dialect 走有效输入端口，并补齐声明的音频通道。
- 测试：新增 `AudioDeviceConvertTest` 覆盖 AudioDevice 的 int16 转换；
  2026-12-15 复跑 release ctest **75/75**。

### 2026-12-13/14 本轮进展

- **D3 扫描体验**：VST2/VST3/CLAP 扫描在后台线程报告阶段、当前文件与
  完成数/总数；插件浏览器与 Scan manager 显示进度条和 Cancel，取消后
  保留已完成缓存并从剩余文件继续。
- **D4 收藏与最近使用**：插件浏览器新增 Favorites / Recently used，
  效果选择对话框新增 Favorites / Recent 筛选；收藏和最近使用按
  descriptor + 文件/class/URI 持久化。
- **D5 崩溃恢复**：隔离宿主崩溃后统一显示横幅、Details 和 Reload；
  VST2 子进程可重新加载，VST3/CLAP watchdog 重启失败时保留崩溃状态。
- **E5 程序/单元与预设同步**：预设文件/导入状态后 Preset/Program 下拉
  框显示未选中，`custompreset` 标记随工程保存。
- **I1 缩放**：VST2/VST3/LV2/CLAP 编辑器都接入全局 Plugin UI scale；
  固定尺寸插件保持 1x 并显示提示。
- **F3**：后续于 2026-12-15 完成结构化崩溃报告（见下方收尾记录）。

### 2026-12-15 G4 收尾

- `PluginHost::reconfigure(sampleRate, maxBlockSize, error)` 作为统一入口；
  `HostedInstrument` / `HostedEffect` 在 `AudioEngine::sampleRateChanged()`
  时调用它，插件参数与状态保持不变。
- VST3：`Vst3Host` 和 `Vst3RemoteHostClient` 原地停用并重新
  `setupProcessing`；远程子进程新增 `reconfigure` 控制消息。
- CLAP：`ClapPluginHost` 重新 `deactivate`/`activate`；
  `ClapRemoteHostClient` 通过本地套接字原地重配置子进程。
- LV2：`Lv2PluginHost` 优先调用 `setSampleRateOption()`，否则 `reload()`；
  原乐器/效果封装中的重复信号连接已移除。
- 测试：`HostedInstrumentTest`、`HostedEffectTest`、`Vst3PluginHostTest`、
  `Vst3RemoteBusTest`、`ClapPluginHostTest`、`ClapRemoteHostClientTest`、
  `Lv2PluginHostTest` 覆盖信号触发、远程原地重配置与状态保留。

### 2026-12-15 宿主策略与监管统一

- 新增 `PluginHostPolicy`（`include/PluginHostPolicy.h`,
  `src/core/PluginHostPolicy.cpp`）：统一四格式隔离决策、显式覆盖与
  严格 helper 路径解析；默认隔离且不回退进程内，VST2 保持始终隔离。
- VST3/CLAP 远程客户端迁移到 `PluginProcessSupervisor::Mode::Direct`；
  VST2 使用 Watcher 模式、LV2 使用 Direct 模式，四格式共享进程生命周期
  层。Supervisor 的 `QProcess` 作为 Direct 模式子对象随宿主迁移线程。
- 辅助程序目录/命名统一：`lmms-vst2-host`（Wine 变体带 `-wine64`/
  `-wine32` 后缀）、`lmms-vst3-host`、`lmms-clap-host`、`lmms-lv2-host`，
  CLAP host/scanner 与 VST3/LV2 helper 同处 `PLUGIN_DIR`（构建树的
  `plugins/`）。
- `HostedPluginPanel` 增加隔离状态标签；VST2/VST3/CLAP/LV2 视图均接入。
- 测试：新增 `PluginHostPolicyTest`，并在 VST3/CLAP/LV2 测试里覆盖
  helper 缺失不回退进程内；刷新完整 ctest **76/76** 通过。

### 2026-12-15 F3 收尾

- 新增 `include/PluginCrashInfo.h` 与 `src/core/PluginCrashReport.cpp`：
  统一崩溃报告结构、可复制文本格式化与 `plugin-crashes/` 日志写入。
- 四个格式接入：VST2 记录退出码/信号与宿主 PID；VST3/CLAP 远程宿主
  记录退出状态、PID 与阶段，并通过 `PluginHost` 上下文补充插件名与
  轨道/效果名；LV2 记录 supervisor 退出状态、宿主路径与阶段。
- 统一详情对话框 `gui::showPluginCrashDetails()`（只读文本 + Copy
  details），替换 `HostedPluginPanel` 与 VST3/CLAP/VST2 效果对话框里的
  旧消息框；LV2 面板优先显示结构化报告。
- 新增 `PluginCrashReportTest`，并扩展 VST2/VST3/CLAP/LV2 崩溃用例与
  `HostedPluginPanelTest`，覆盖字段、日志落盘、首次报告保留和复制按钮。

### 2026-12-15 B3 收尾

- VST3 参数携带 `unitId`，`Vst3HostBase::unitPath()` 生成单位层级路径
  （隐藏单一合成根单位）；`Vst3PluginHost` 写入
  `PluginParameterInfo::groupPath`，VST3 乐器视图直接传给共享面板；
  远程 DSP 宿主同步 `unitId`。
- `HostedPluginPanel` 将参数按 `groupPath` 渲染为嵌套可折叠分组，保留
  搜索与仅自动化过滤：过滤时自动展开包含匹配的分组并在清除后恢复折叠
  状态；没有分组元数据的参数按名称排序。
- 同时修正面板布局与缩放提示：VST3/VST2/CLAP 乐器视图改为尾部 stretch
  与参数展开信号联动（收起时贴顶，展开时占满剩余高度）；LV2 的
  `ControlLayout` 会把剩余高度分配给末尾垂直 `Expanding` 的全宽控件
  （共享面板），参数列表因此同样展开；VST3 编辑器可用性、
  可缩放与 content-scale 能力在打开 editor 前通过临时 `IPlugView` 探测
  并缓存（远程宿主随 `ready` 同步），面板状态定时器也会刷新标题与缩放
  提示，替换插件后不会残留旧的固定尺寸警告。
- 测试：扩展 `fake-vst3` 支持 unit 树与可选 editor；`Vst3PluginHostTest`
  与 `Vst3RemoteBusTest` 验证 unit 层级路径（进程内与远程）及打开前能力
  探测，`HostedPluginPanelTest` 验证嵌套分组折叠、搜索/自动化过滤、
  无分组排序、缩放提示自动消失，以及 VST/LV2 布局中面板的贴顶/占满
  高度切换。

### 2026-12-15 B5 收尾

- 控制器连接对话框：MIDI learn 支持 CC 0；自动检测复位使用 NONE，
  避免未发送 CC 时创建默认 CC 0 连接；补充 auto-detect 的 MIDI learn
  提示。
- 插件参数模型：`HostedPluginModels`/`Vst3ParameterModels` 对已自动化或
  已连接控制器的参数忽略宿主回传，避免覆盖控制器值；sample-exact
  控制器曲线走逐帧事件偏移。`HostedPluginPanel` 的自动化/控制器标记
  随连接变化更新。
- 测试：`HostedPluginPanelTest` 覆盖 CC 0 MIDI learn、连接持久化与
  面板标记刷新；`HostedPluginModelsTest`/`Vst3AutomationTest` 覆盖
  控制器曲线和控制器连接 XML round-trip。

### 2026-12-15 B4 收尾

- `AutomatableModel` 新增按帧记录自动化更新的时间线；`Song` 在 tick
  边界通过 `setValueAtFrame` 写入当前周期帧偏移，`valueBuffer()` 输出
  逐帧台阶，托管插件的参数队列因此保留同一音频块内多个 tick 的正确
  采样位置（不再整块线性插值）。
- 录制修复：`AutomationClip` 用 NaN 哨兵并支持开始录制/清空时重置，
  首个值为 0 也会写入；Song 录制按 clip 偏移区间判断并跳过无目标
  模型的剪贴。
- 自动化编辑器提示统一为模型 `displayValue()`；补充对数缩放 round-trip。
- 测试：`HostedPluginModelsTest`、`Vst3AutomationTest` 验证帧偏移事件，
  `SongAutomationTest` 验证同一周期内多个 automation tick 的 `ValueBuffer`
  时间线，`AutomationTrackTest` 验证录制哨兵重置与缩放往返。

### 2026-12-15 面板统一

- `HostedPluginPanel` 新增 Unit 下拉（VST3 unit 选择）并继续作为共享面板：
  VST2/VST3/CLAP/LV2 乐器与 VST3/CLAP/LV2 效果使用同一套标题、Bypass、
  Routing、参数抽屉、Reload、A/B、Portability、Default、预设和崩溃横幅。
- VST3 乐器补齐此前缺失的 Bypass、额外输出、A/B、Portability、Default、
  缺失文件重定位与 Unit 选择，与 VST2/CLAP/LV2 乐器一致。
- `HostedEffect` 补齐 A/B 快照、默认状态、状态可移植性与缺失文件重定位；
  VST3/CLAP 效果对话框改为 `HostedPluginPanel` 的薄包装，LV2 效果继续
  复用 `Lv2ProcView`。VST2 旧效果（`VstEffect`）保留历史嵌入编辑器，
  尚未迁移。
- 测试：扩展 `HostedPluginPanelTest` 的 Unit 下拉同步用例；`HostedEffectTest`
  覆盖快照、默认状态所需的通用状态接口；完整 ctest 通过。

### 2026-12-15 A5 收尾

- `HostedInstrument::handleMidiEvent` 处理 `MidiProgramChange` 时优先调用
  宿主程序选择（VST2/VST3），从非 GUI 线程到达时使用排队调用；无效/越界
  程序号继续转发原 MIDI 事件。
- `HostedPluginPanel` 状态定时器同时同步程序下拉，`updatePresets()` 只在
  程序名或数量变化时重建列表；VST3 效果对话框也同步程序列表和当前索引。
- VST3：`Vst3Host` 将 MIDI Program Change 转为程序参数事件，处理
  `restartComponent` 的参数值/标题/MIDI 映射变化并在查询时刷新程序列表；
  `Vst3RemoteHostClient` 通过控制通道拉取刷新后的程序列表。
- VST2：新增 `IdVstProgramChanged` 消息，`RemoteVstPlugin` 在 idle 时上报
  程序变化并响应 `audioMasterUpdateDisplay` 重新上报程序名；
  `Vst2PluginHost` 缓存当前程序并按需刷新程序名列表。
- 测试：新增 `Vst2ProgramTest` 与 `fake-program-vst` 假插件；扩展
  `HostedInstrumentTest`、`HostedPluginPanelTest`、`Vst3PluginHostTest`、
  `Vst3RemoteBusTest` 覆盖 MIDI Program Change、插件侧列表变化与下拉同步。
