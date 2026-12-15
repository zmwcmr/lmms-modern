# 插件托管路线图（对标 Carla / Ardour 并超越）

- 快照：2026-12-15，`feature/plugin-improvements`（含 2026-12-14 的 develop 更新）
- 状态：计划文档。2026-12-05 的 CLAP 编辑器缩放/定尺寸修复已并入 H4 与
  I1，跨设备回调缓冲与远程同步移出音频线程已并入 §8F；2026-12-13/14
  完成了 D3/D4/D5、E5 与插件 UI 缩放接入；2026-12-15 完成了 F2c、F3、
  G4、A5、B3、B4、B5 与跨格式面板统一。当前完成度见 §15。已完成项见
  [`COMPATIBILITY.md`](COMPATIBILITY.md)。
- 目标：与 Carla、Ardour 在插件托管上功能对等，并在若干方面超过；
  新增 **CLAP** 支持。
- 非目标（本阶段明确不做）：Windows/macOS 专属功能与打包；Linux 上用
  Wine 桥接 Windows 插件。

## 1. 目标定义

"对等"指下列六类能力在 VST2/VST3/LV2 上都能用，且行为正确：

1. **信息**：插件拿到正确的速度、拍号、走带位置、循环、离线/实时状态。
2. **自动化**：参数双向同步、手势/触摸、显示值、分组、撤销、录制。
3. **路由**：多输出、侧链、任意端口/通道映射。
4. **管理**：发现、扫描、黑名单、重扫、收藏、失败恢复。
5. **预设与状态**：各格式原生预设、预设库、A/B、状态可移植。
6. **稳定与导出**：隔离、看门狗、离线导出、尾部渲染。

"超越"指 Carla/Ardour 也没有、或做得不完整的方向（见 §7）：
统一的三格式 + CLAP 面板、跨格式预设库、默认沙箱、MIDI 2.0/MPE、
note expression、可复现扫描。

## 2. 阶段总览

| 阶段 | 主题 | 依赖 | 里程碑 |
|---|---|---|---|
| A | 宿主信息与正确性 | — | M1 |
| B | 参数与自动化 | A（部分） | M1 |
| C | 路由（多输出/侧链/映射） | 统一总线层 | M2 |
| D | 插件管理 | — | M3 |
| E | 预设与状态 | B | M3 |
| F | 稳定性与隔离 | — | M4 |
| G | 导出与离线 | A | M4 |
| H | **CLAP 支持** | C（总线层）、B（参数模型） | M5 |
| I | 体验与性能（超越项） | A–H | M6 |

依赖要点：`C0 统一总线层` 是 C 与 H6 的前置；A 与 D、F 可并行；H 的
发现/扫描（H1/H2）可以先于 C 落地。

## 3. 阶段 A：宿主信息与正确性

对齐 Ardour（完整的 `ProcessContext` / `time:Position`）与 Carla（完整
的 `audioMasterGetTime`）。

- **A1 VST3 时基补全**（已完成 2026-12-01）
  - 拍号从 `Song::getTimeSigModel()` 读取，不再硬编码 4/4。
  - 填充 `projectTimeQuarters`、`barPositionQuarters`（四分音符位置与
    小节位置），导出期间 `playing` 也为真。
  - `ProcessSetup.processMode`：实时用 `kRealtime`，导出用 `kOffline`；
    插件拒绝 offline setup 时回退到实时模式。
  - 参数变化在 `process()` 之前按采样偏移送达（已具备）。
  - **剩余**：循环区间需要 LMMS 先有循环播放 API（目前只有导出循环），
    暂缓。
- **A2 VST2 `audioMasterGetTime` 补全**（已完成 2026-12-01）
  - `samplePos`、`ppqPos`、`tempo`、`timeSigNumerator/Denominator`、
    `barStartPos`、`cycleStart/End`、`transportPlaying`。
  - 时间信息通过共享的 `VstSyncData` 随每个块下发；离线时
    `audioMasterGetCurrentProcessLevel` 返回 4。
- **A3 LV2 `time:Position`**（已完成 2026-12-01，进程内）
  - 每个块构造 `time:Position` atom（frame、bar、barBeat、beat、
    beatUnit、beatsPerBar、beatsPerMinute、speed）并送入声明支持的
    输入端口。
  - **剩余**：隔离宿主（`LMMS_LV2_REMOTE=1`）的事件协议还没有类型
    字段，暂不转发。
- **A4 SysEx 转发**（已完成 2026-12-01）
  - `MidiEvent::sysExDataLen()` 提供长度；`HostedInstrument` 把它放进
    `PluginMidiEvent::sysex`。
  - VST3：作为 `V3_EVENT_DATA` 送入插件；远程 DSP 共享块新增
    `sysexSize`/`sysex[512]`，进程内与隔离模式都生效。
  - VST2：远程协议新增 `IdMidiSysEx`（二进制安全），插件侧构造
    `VstMidiSysexEvent` 并与普通 MIDI 事件按采样偏移合并排序。
  - LV2：`writeToByteSeq` 写原始字节，进程内 evbuf 与隔离宿主事件
    列表都会带上完整消息。
- **A5 程序/库变更一致性**（已完成 2026-12-15）
  - 轨道上的 MIDI Program Change 不再只作为原始 MIDI 事件转发：VST2/VST3
    宿主按程序列表把它映射为程序选择（`HostedInstrument` 在音频线程只登记
    并排队到 GUI 线程，不阻塞音频回调）；越界或非 VST2/VST3 格式仍走原有
    MIDI 转发路径。
  - `HostedPluginPanel` 与 VST3 效果对话框定时同步当前程序，只有列表内容
    或当前索引变化时才改控件；下拉框选择、MIDI Program Change 和插件侧
    变化保持一致。
  - VST3：MIDI Program Change 映射到 `kIsProgramChange` 参数（没有该参数
    时保留 MIDI 事件）；处理 `restartComponent` 的参数值/标题/MIDI 映射
    变化，重新读取参数并在 GUI 线程刷新程序列表；远程 DSP 宿主通过
    `host-restart` / `get-programs` 控制消息同步。
  - VST2：子进程在程序变化时上报程序索引，在 `audioMasterUpdateDisplay`
    后通过 idle 更新重新上报程序名；宿主缓存当前程序并只在程序名变化时
    重建列表，不再每秒阻塞查询子进程。

**验收**：使用 tempo-sync 插件（延迟、合唱、琶音器、LFO 同步）实测与
Ardour 对齐；导出文件中 offline 标志可见（插件日志或参数行为）；带
SysEx 的插件收到消息。

## 4. 阶段 B：参数与自动化

对齐 Ardour 的插件参数自动化与 Carla 的参数面板。

- **B1 VST3 参数回传与手势**（已完成 2026-12-01）
  - `performEdit` → 参数模型；非自动化/非控制器绑定的模型直接更新。
  - `beginEdit`/`endEdit` 添加撤销检查点（in-process 与远程编辑器均支持）。
  - 远程 DSP host 通过共享音频块回传参数变化。
- **B2 参数显示值**（已完成 2026-12-01）
  - VST3 调用 `getParamStringByValue`（进程内直接调用；隔离 DSP 通过
    控制通道按需查询），失败时用 `stepCount`/unit 回退。
  - VST2 加载参数名（`effGetParamName`）、显示值（`effGetParamDisplay`）
    与单位（`effGetParamLabel`）；面板在值变化时刷新单个参数。
  - LV2 读取 `units:unit` 的 `units:symbol`/`units:name`，枚举仍由
    scale point 标签显示。
  - `HostedParameterEntry::format` 让面板显示 `"Hall"`、`"250 ms"`
    而不是归一化数字。
- **B3 参数分组**（已完成 2026-12-15）
  - `Vst3HostBase::Parameter` 新增 `unitId`，`Vst3PluginHost` 与 VST3 乐器
    视图通过 `unitPath()` 把包含当前参数的单位层级转换为通用
    `PluginParameterInfo::groupPath` / `HostedParameterEntry::groupPath`；
    远程 DSP 宿主通过 `ready` 消息同步 `unitId`。
  - `HostedPluginPanel` 按分组路径生成嵌套的可折叠参数区段（每个单位一层
    标题，带展开箭头），无分组的参数保持顶层；VST2/CLAP/LV2 等没有分组
    元数据的格式按名称（不区分大小写）排序。
  - 搜索与 “Automated only” 过滤继续生效：过滤时自动展开包含匹配项的
    分组、隐藏没有匹配的分组，清除过滤后恢复用户之前的折叠状态。
  - VST3 效果对话框保留已有的 Unit 下拉框。
- **B4 自动化质量**（已完成 2026-12-15）
  - `AutomatableModel::setValueAtFrame` 按当前音频周期记录逐 tick 的
    帧偏移；`valueBuffer()` 输出逐帧台阶时间线。`Song::processAutomations`
    不再让 `HostedPluginModels`/`Vst3ParameterModels` 把同一块内多个
    automation tick 用整块插值抹平，VST3/VST2/CLAP 宿主收到正确的采样
    偏移参数事件。
  - 曲线缩放：线性/对数模型的 `inverseScaledValue`/`scaledValue` 与
    normalized 映射保持 round-trip；自动化编辑器提示统一使用模型
    `displayValue()`。
  - 录制模式：`AutomationClip` 开始录制/清空/复制时重置录制哨兵，首个
    录制值即使为 0 也会写入；Song 录制路径检查 clip 偏移区间并跳过无目标
    模型的剪贴。VST2/VST3 自动化 round-trip 与帧偏移测试补齐。
- **B5 MIDI learn 复核**（已完成 2026-12-15）
  - 控制器连接对话框修正 MIDI CC 0 被当作未选择的问题，自动检测复位
    改为 NONE 避免未学习时误绑定 CC 0；保留自动检测提示。
  - `HostedPluginModels` 与 `Vst3ParameterModels` 在模型已自动化或已连接
    控制器时忽略插件侧参数回传，避免覆盖 MIDI learn 绑定值；controller
    曲线通过 `valueBuffer()` 按帧偏移送达宿主。
  - `HostedPluginPanel` 参数行的自动化/控制器标记随连接变化即时刷新；
    VST2/VST3/CLAP/LV2 参数模型通过上下文菜单进入同一控制器连接对话框，
    控制器连接与插件参数一起在工程 XML 中保存/恢复。
- **B6 插件 bypass**（已完成 2026-12-01）
  - `HostedInstrument`/`HostedEffect` 跳过 DSP 但保留插件与状态；延迟
    按 0 计算。面板新增 Bypass 开关，状态随工程保存/恢复。
  - VST3 效果对话框与 LV2 面板均已接入；VST2 乐器走统一面板。VST2
    旧效果仍使用效果链自带的启用开关。
  - 与效果链开关、轨道静音区分：静音或旁路都不调用插件 DSP。

**验收**：在插件界面拖动旋钮时 LMMS 旋钮同步且能录制自动化；枚举参数
显示名称；自动化回放与导出结果一致。

## 5. 阶段 C：路由

- **C0 统一总线层**（已完成 2026-12-01，第二输出范围）
  - `HostedInstrument`/`HostedEffect` 暴露输入/输出总线描述；
    `PluginProcessBlock` 支持多总线；`AudioBusHandle` 增加第二输出
    缓冲，`MixerChannel` 与混音总线对接。
  - 限制：目前只路由第二条立体声输出；更多总线留给 C4。
- **C1 VST3 多输出 + 侧链**（已完成 2026-12-01）
  - `processBuses` 已接到乐器轨道与效果链；乐器第二输出经
    `AudioBusHandle` 写入混音通道的 multi-output 路由。
- **C2 LV2 多输出 + 侧链**（已完成 2026-12-01）
  - 输出端口按立体声配对分组，第一对为主输出，第二对进入
    multi-output 路由；侧链端口接入混音器侧链接口。
- **C3 VST2 多输出**（已完成 2026-12-01）
  - VST2 的 `numOutputs` 按立体声对分组：第一对为主输出，第二对进入
    multi-output 路由。`RemotePlugin::processChannels` 直接读写远程共享
    缓冲的任意通道数，不再截断到双声道。
- **C4 端口/通道映射 UI**（已完成 2026-12-01）
  - 插件面板新增 Routing 对话框：选择哪个插件输出总线作为 LMMS 的
    额外输出（None 关闭），并设置 0–4x 增益；选择随工程保存/恢复。
    VST2/VST3/LV2 乐器均已接入。
  - 混音通道右键菜单继续负责 sidechain 输入与 multi-output 目标。
  - 总线层支持多条额外输出缓冲；`MixerChannel` 为每条总线保存独立
    目标，混音通道右键菜单按总线选择目标，工程 XML 用
    `multioutput`、`multioutput2`… 保存。
  - 支持选择插件输入总线接收混音器侧链；VST3 效果对话框与 LV2 效果的
    Routing 对话框均可设置。
  - 任意端口级 pin 映射（单通道对单通道）属于更细粒度的 C4 扩展，暂列
    后续体验项。
- **C5 轨道间侧链路由**（已完成 2026-12-01）
  - 混音器发送/接收 UI 已提供 sidechain 源选择，并带环路检测。

**验收**：多输出鼓机可分配到不同混音通道；声码器/压缩器可用侧链；
映射在工程保存/恢复后保持。

## 6. 阶段 D：插件管理

- **D1 扫描管理界面**（已完成 2026-12-01）
  - 插件浏览器新增 Scan manager：按格式列出缓存条目的名称、厂商、
    路径与状态（成功/失败原因），可启用/禁用单个条目、清空某格式
    缓存；关闭后立即触发重扫。
  - “Rescan selected”删除所选条目的缓存，下一次重扫会重新扫描这些
    插件，其余未变化插件仍走缓存。
- **D2 失败插件记忆与安全模式**（已完成 2026-12-01）
  - 扫描失败原因随缓存持久化；用户可在 Scan manager 中禁用条目。
  - Scan manager 的“Safe mode”只加载扫描成功且未被禁用的条目；设置
    写入配置并在启动时同步为 `LMMS_PLUGIN_SAFE_MODE`，VST2/VST3/LV2
    加载缓存时统一遵守。
- **D3 扫描体验**（已完成 2026-12-13）
  - VST2/VST3/CLAP 扫描在后台线程运行；扫描器按格式报告“发现/检查”
    阶段、当前文件、完成数与总数，GUI 线程不等待扫描。
  - 插件浏览器和 Scan manager 显示实时进度条与 Cancel；取消后保留已经
    探测完成的缓存，下一次扫描从剩余插件继续。Scan manager 可同时看到
    多个格式的进行中任务。
  - VST2/VST3 先枚举候选再逐个探测，取消可在文件之间立即生效；CLAP
    取消会终止当前 scanner 子进程。效果选择对话框的重扫不再显示等待
    光标，完成事件通过 `PluginScanNotifier` 回到 GUI。
- **D4 收藏与最近使用**（已完成 2026-12-13）
  - 插件浏览器顶部新增 Favorites / Recently used 两个分类；右键任意
    插件可加入或移出收藏，也可清空最近使用。收藏和最近使用写入
    `plugin/favorites`、`plugin/recent` 配置，按插件的 descriptor 与
    关键属性（文件/class/URI）识别，重命名显示名或重扫不会丢失。
  - 拖动插件到工程或“Send to new instrument track”会更新最近使用，
    最多保留 12 个；最近使用按最新在前排列。
  - 效果选择对话框增加 Favorites / Recent 筛选按钮，右键可切换收藏；
    收藏项在名称前显示星标，选中效果后自动加入最近使用。
- **D5 崩溃恢复 UX**（已完成 2026-12-13）
  - 隔离宿主崩溃后，插件面板/效果对话框显示“插件宿主崩溃，音频已静音”
    横幅和 Details... 说明；Reload 按钮重建宿主并恢复可用的状态。
  - VST2 子进程崩溃由 `RemotePlugin` 记录退出状态；VST3/CLAP 的 DSP
    watcher 在自动重启失败时保持崩溃标记；LV2 沿用其远程宿主状态。
  - VST2 乐器崩溃后 Reload 不再因 `isLoaded()==false` 被拒绝；VST3/CLAP
    乐器与效果、VST2 效果均可重新加载。自动重启成功的 VST3/CLAP 宿主
    会清除崩溃标记，不打扰用户。

**验收**：故意放一个损坏/挂起的插件，扫描可完成并记录原因；加载崩溃
不影响其余工程；用户能一键重扫。

## 7. 阶段 E：预设与状态

- **E1 预设浏览器**（已完成 2026-12-01）
  - 插件面板新增 Browse...：按格式扫描用户预设目录与插件目录
    （VST2 `.fxp/.fxb`、VST3 `.vstpreset`、CLAP `.clapstate`），
    可过滤并双击加载（VST2/VST3/CLAP 乐器），跨格式文件不会混入列表。
  - 浏览器记住最近加载的 10 个预设并置顶显示，LV2 lilv 预设按名称
    列出并可直接加载，右键可加入/移出收藏。
  - 分组显示“Plugin presets / Preset files”；VST3 效果对话框提供
    程序列表以及 `.vstpreset` 的 Load/Save/Browse。CLAP 效果对话框
    也提供 Load/Save/Browse `.clapstate` 的 Preset 行（2026-12-12）。
    没有文件加载器的格式（LV2）不接受文件拖放。
- **E2 A/B 对比与"设为默认"**（已完成 2026-12-01）
  - 插件面板 A/B 按钮：点击恢复对应快照，Shift+点击把当前状态存入该槽；
    快照仅限当前会话。VST2/VST3/LV2 乐器已接入。
  - “Default”按钮把当前状态写入用户目录的插件默认状态文件；新建实例
    在加载工程状态之前应用，工程内状态仍优先。
- **E3 用户预设管理**（已完成 2026-12-01）
  - 预设浏览器右键可重命名/删除文件；导出当前状态走面板 Save...。
  - 重命名会自动保留原后缀，避免文件从列表里消失。
  - 删除优先移到系统回收站（不支持时回退为直接删除），并清理收藏/最近
    列表里的失效路径。
  - `Import...` 按钮或拖放均可导入预设；同名文件会询问
    Replace / Keep both / Skip，不再静默覆盖（2026-12-13）。
- **E4 状态可移植**（已完成 2026-12-01）
  - 插件面板 Portability 对话框显示插件位置与嵌入状态大小，超过
    4 MiB 时警告。
  - 扫描状态中的绝对路径，列出已缺失的外部文件（UTF-8/ASCII 启发式）。
  - Portability 对话框可选择缺失文件的新位置，把旧路径字符串替换进
    插件状态并重新加载。
- **E5 程序/单元与预设同步**（已完成 2026-12-13）
  - 加载组件/预设状态后清空缓存的 program/unit 选择，避免面板继续
    显示旧程序；程序切换与预设文件状态互不依赖。
  - VST2/VST3 加载 `.fxp/.vstpreset` 或导入状态后标记为“自定义状态”，
    Preset/Program 下拉框显示未选中；手动选择 program/unit 时清除标记。
    VST3 效果对话框的 Program/Unit 下拉框同步刷新。
  - “自定义状态”标记写入工程（`custompreset`），重新打开工程不会把
    旧 program 误认为当前声音；只有保存过 program 属性的工程状态才会
    恢复下拉框选择。
  - LV2 当前选中的 factory preset 随工程保存：以 preset URI 为准
    （`preseturi`），并保留 `presetindex` 作为旧工程回退；重新打开
    工程后 Preset 下拉框能显示上次的选择（2026-12-12）。
- **E6 预设错误反馈**（已完成 2026-12-12）
  - VST2 预设加载/保存通过 IPC 回传结果码：预设属于别的插件、文件
    损坏、读写失败会在对话框中提示，不再静默失败。
  - VST2 加载失败不再把错误文本写进“当前程序名”；`.FXP/.FXB` 扩展名
    按大小写不敏感处理，并在插件进程内拒绝超大 chunk。
  - VST2 保存先写 `<名称>.tmp` 再原子替换，失败不会破坏已有预设；
    文件名→程序名解析不再因混合路径分隔符越界；`effGetChunk` 返回
    空指针/负长度视为失败。加载时检查 `effSetChunk` 返回值（负值失败；
    部分插件成功也返回 1，因此非负值不算失败）。

**验收**：同一入口可浏览并加载三种格式的预设；保存的工程在另一台
机器（相同插件）能恢复状态。

## 8. 阶段 F：稳定性与隔离

- **F1 LV2 默认进程外**（已完成 2026-12-01）
  - Linux 上 `Lv2Proc::lv2RemoteMode()` 默认启用隔离宿主；
    `LMMS_LV2_INPROCESS=1` 保留为逃生口，`LMMS_LV2_REMOTE=0` 也可
    显式关闭。
- **F2 DSP 看门狗**（已完成 2026-12-01，CLAP 2026-12-02）
  - VST3 远程 DSP 已有处理超时检测与看门狗自动重启；崩溃时插件视图
    弹出提示。VST2 由 `PluginProcessSupervisor` 监控。
  - CLAP 隔离宿主有 2 秒处理超时和 2 秒看门狗；重启后恢复缓存状态与
    当前参数值，`LMMS_CLAP_REMOTE_RESTART=0` 可关闭。
- **F2b 音频线程与宿主交接**（2026-12-04 至 2026-12-05 收口）
  - 设备回调可以连续请求多个引擎周期：共享音频槽按配置的缓冲周期数
    分配（上限 17），实时客户端逐周期提交，不等待 DSP 助手。
  - 远程参数/速度等 GUI 事务不再在音频线程取共享内存锁；待处理值
    排队后由通信路径提交，音频线程只做有截止时间的等待。
  - 空插件实例（reload、采样率切换或宿主启动失败）在 `Lv2Proc::run()`
    里清零输出并返回，不再把空实例交给 `lilv_instance_run`。
  - 仍缺：F4 资源限制、F5 长稳。
- **F2c 统一宿主策略与监管**（已完成 2026-12-15）
  - 新增 `PluginHostPolicy`（`include/PluginHostPolicy.h`）：四格式统一
    按平台决定隔离模式。Linux 默认隔离；`LMMS_PLUGIN_HOST_MODE=auto|
    isolated|in-process` 可统一覆盖，旧的 `LMMS_VST3_REMOTE_DSP`/
    `LMMS_VST3_EDITOR_LOCAL`/`LMMS_CLAP_INPROCESS`/`LMMS_LV2_INPROCESS`/
    `LMMS_LV2_REMOTE` 继续作为别名；VST2 无进程内路径，始终隔离。
  - 取消静默回退：宿主程序缺失、启动失败或远程加载失败时返回错误，
    不再自动转用进程内适配器；只有显式进程内模式才加载本地宿主。
    显式 `LMMS_*_HOST` 覆盖也改为严格模式，无效路径不再回退搜索。
  - VST3 与 CLAP 远程客户端改用共享 `PluginProcessSupervisor`（四格式
    全部经过同一生命周期层）；`QProcess` 改为 supervisor 拥有的 QObject
    子对象，修正随乐器从加载线程迁移到 GUI 线程时的线程归属。
  - 辅助程序统一放在构建与安装的插件目录：VST2 为 `lmms-vst2-host`
    （Linux Wine 桥为 `lmms-vst2-host-wine64`/`lmms-vst2-host-wine32`），
    CLAP 的 `lmms-clap-host` 与 `lmms-clap-scanner` 从构建根目录移入
    `plugins/`。
  - `HostedPluginPanel` 显示插件隔离状态（`Isolated` / `In-process`）。
- **F3 崩溃报告**（已完成 2026-12-15）
  - D5 已提供统一的崩溃横幅、Details 与 Reload；VST2 记录子进程退出码，
    VST3/CLAP 在 watchdog 重启失败时保留崩溃状态，LV2 沿用远程宿主状态。
  - 新增 `PluginCrashReport`（`include/PluginCrashInfo.h`），包含插件名、
    路径/URI、归属轨道/效果名、格式、宿主可执行文件与 PID、退出码/信号、
    崩溃阶段、时间戳与日志路径。
  - VST2（`RemotePlugin`/`Vst2PluginHost`）、VST3（`Vst3RemoteHostClient`
    + `Vst3PluginHost`）、CLAP（`ClapRemoteHostClient`）和 LV2
    （`Lv2HostClient` + `Lv2PluginHost`）在崩溃时填写报告；日志写入
    `<用户目录>/plugin-crashes/`（可用 `LMMS_PLUGIN_CRASH_DIR` 覆盖），
    同一实例同一次崩溃只写一份。
  - 所有详情入口统一为 `gui::showPluginCrashDetails()`：只读多行文本、
    `Copy details` 按钮；`HostedPluginPanel`、VST3 乐器/效果、VST2 效果和
    LV2 面板都已接入。
  - 已知限制：显式选择的进程内路径（或平台的进程内模式）没有隔离子进程，
    插件崩溃会带走主进程，不在本报告的覆盖范围内；默认隔离路径不再自动
    回退到进程内。
- **F4 资源限制**
  - 每个宿主进程的内存/线程上限与提示（可选 cgroup/rlimit）。
- **F5 长稳验证**
  - 由测试分支执行；本文件定义验收口径（时长、插件矩阵、指标）。

**验收**：崩溃/挂起插件不会带走主进程；恢复后工程可用；日志能定位。

## 9. 阶段 G：导出与离线

- **G1 offline 标志**（VST2/VST3/CLAP 完成，LV2 无标准）
  - VST2 返回 process level 4，VST3 切换 process mode，CLAP 通过
    `clap.render` 切换实时/离线。
  - LV2 没有标准的 offline 标志/feature，插件只能通过样本率、块大小
    或自身扩展感知；LMMS 不伪造私有标志。
- **G2 尾部渲染**（已完成 2026-12-02，固定上限）
  - `ProjectRenderer` 在歌曲结束后继续渲染 10 秒
    （`LMMS_EXPORT_TAIL_SECONDS` 可覆盖），连续 4 个静音周期后提前结束。
  - 尚未读取各格式的 tail 扩展（VST3/CLAP 已读取 `tailSamples`，
    导出流程还没有使用它）。
- **G3 freeze/bounce**：可选，轨道级冻结。
- **G4 采样率/块大小一致性**（已完成 2026-12-15）
  - 导出复用引擎的采样率/块大小；`ProjectRenderer` 切换文件设备后会
    触发 `sampleRateChanged()`。
  - `HostedInstrument` / `HostedEffect` 监听 `sampleRateChanged()`，
    通过 `PluginHost::reconfigure()` 把新的采样率和块大小交给已加载宿主。
  - VST3 停用后以新参数重新 `setupProcessing`，CLAP 重新 `deactivate`/
    `activate`，LV2 先走 `options:interface`，不支持时回退 `reload()`；
    VST2 继续由 `VstPlugin::updateSampleRate()` 响应。VST3/CLAP 远程宿主
    通过控制通道原地重配置，不重启子进程，参数与插件状态保持不变。

**验收**：带长混响的工程导出尾巴完整；导出结果与实时播放一致。

## 10. 阶段 H：CLAP 支持

CLAP（CLever Audio Plugin）作为第四种格式，复用统一宿主接口。

状态（2026-12-14）：**H1–H6 功能完成；H7 验收进行中（Surge XT 已通过）**。
能力清单、已知限制和验收步骤见 [`formats/clap.md`](formats/clap.md)。

- **H1 SDK 与开关**（已完成 2026-12-01）
  - CLAP 1.2.2 头文件已 vendor 到 `src/3rdparty/clap/include`；
    `WANT_CLAP` 在 Linux 上默认 ON，其他平台强制关闭。
  - 插件目录扫描在 H2 接入。
- **H2 发现与扫描**（已完成 2026-12-02）
  - `PluginScanFormat::Clap`、缓存文件名与 Scan manager 格式项已加入。
  - `ClapScan` 可扫描默认目录、`dlopen` bundle、读取 `clap_entry` 并
    枚举 factory 插件，生成扫描条目。
  - Scan manager 新增 “Scan CLAP”：扫描并写入 CLAP 缓存，条目可直接
    查看/禁用/清理。
  - `clapinstrument` / `clapeffect` 描述符与 `ClapSubPluginFeatures`
    子插件列表已接入（沿用现有 SubPluginFeatures 机制）。
- **H3 DSP**（基本完成 2026-12-02）
  - `ClapPluginHost` 骨架：bundle 加载、factory `create_plugin`、
    init/activate/start_processing、立体声 audio ports 处理。
  - `WANT_CLAP=ON` 时构建 `clapbase` 静态目标，已在独立构建目录
    验证编译/链接。
  - 参数枚举（id/name/range/default/flags）与 state stream 保存/恢复已
    实现。
  - process() 已构造 `clap_input_events`：参数变化、note on/off、CC、
    pitch bend、channel/poly pressure、program change、SysEx；host
    params 扩展提供 rescan/clear/flush 回调。
  - latency 与 tail 扩展已读取。
  - process 输出事件中识别 `PARAM_GESTURE_BEGIN/END` 并回调。
  - audio ports 全部枚举为 `PluginBusInfo`；process 按 bus 数组填充所有
    输入/输出端口，第二输入总线可接侧链。
  - `clapinstrument` 与 `clapeffect` 插件目标已构建：从 CLAP 缓存枚举
    条目、通过 `HostedInstrument`/`HostedEffect` 加载。
  - `BuildPlugin` 已自动安装两个目标；CLAP 效果使用通用 EffectView，
    乐器使用带参数面板的 `ClapInstrumentView`。
  - 真实插件冒烟：Dexed.clap 成功加载、182 个参数、process 返回继续。
  - `clap.gui` 浮动 X11 编辑器：create/show/hide/destroy，乐器面板可
    打开/关闭。
  - 编辑器统一走共享 `X11EditorWindow`：进程内由 `ClapX11Editor`
    创建，隔离宿主在 `lmms-clap-host` 内创建；优先 `set_parent`
    嵌入，只有 floating 可用时才让插件创建自己的窗口。
  - 已提供 `editorSize/canResizeEditor/resizeEditor/setEditorScale`；
    编辑器窗口先保持隐藏，`create()` 之后用 `clap.gui.set_scale()`
    传入 `gui::pluginUiScale()`，再按 `get_size()` 定好窗口尺寸并
    `show()`，第一帧就使用最终尺寸；非可缩放时设置固定尺寸。
    `ClapEditorTest` 用 fake CLAP 插件固定了
    `create → set_scale → get_size → set_parent → show` 的顺序。
  - Dexed 曾因在 create 后强制 `set_scale(1.0)` 崩溃（bec59b2c8）；
    现在传的是实际界面比例而不是固定 1.0。
  - 隔离宿主 `lmms-clap-host`：独立进程加载 DSP，通过共享内存传输
    音频、参数、MIDI、参数回传，通过本地套接字传输状态与编辑器指令。
  - transport 已接入：`process->transport` 与 `CLAP_EVENT_TRANSPORT`
    同时提供 tempo、拍号、beats/seconds 位置、小节起点/编号、循环与
    播放状态。
  - `clap.render` 已接入：transport 的 offline 变化会在主线程切换
    `CLAP_RENDER_REALTIME` / `CLAP_RENDER_OFFLINE`。
  - 已提供 `clap_host_gui`（resize/show/hide/closed）、`clap_host_state`
    （mark_dirty）、`clap_host_latency`、`clap_host_log`、
    `clap_host_thread-check` 扩展。
- **H4 编辑器**（已完成 2026-12-02，X11）
  - `clap.gui`：X11/XWayland 浮动窗口（复用 `X11EditorWindow`）；
    进程内与隔离宿主两种路径共用同一窗口实现。
  - 宿主实现 `clap.timer-support` 与 `clap.posix-fd-support`，分别从
    Qt 定时器（进程内）和宿主循环（隔离进程）泵 `on_timer` / `on_fd`。
    这是 JUCE（Dexed、OB-Xf）与 ARIA（sforzando）编辑器能显示的关键。
  - 编辑器先隐藏创建，`create()` 后把 `gui::pluginUiScale()` 交给
    `clap.gui.set_scale()`，再按 `get_size()` 定好外层窗口并 `show()`
    （2026-12-05）；`m_editorCreated` 与 `m_editorOpen` 分开跟踪，
    非可缩放插件在 prepare 回调里固定尺寸。
  - 按插件报告尺寸设置窗口，非可缩放插件设置固定尺寸；关闭/重开、
    窗口管理器关闭、隔离宿主关闭均已处理。
  - 效果面板已接入：`ClapEffectControlDialog` 提供 Bypass、Show GUI、
    参数旋钮和侧链输入选择，进程内与隔离宿主都可打开。
  - 只支持 floating 的插件直接使用插件自己的窗口，不再额外创建空容器；
    raise/activate 只能尽力而为。
  - 仍缺：原生 Wayland 不支持，只走 XWayland。
- **H5 参数与自动化**（已完成 2026-12-02）
  - 参数 ID/名称/范围/默认值/步进进入 `HostedPluginModels`，面板可
    列出并绑定自动化；采样精确参数变化已送入插件。
  - 插件 GUI → 模型回传已接通：process 输出事件的 `PARAM_VALUE` 与
    `PARAM_GESTURE_BEGIN/END` 在主线程更新模型并添加撤销检查点；
    隔离宿主通过共享内存回传，`ClapInstrument` / `ClapEffect` 用
    16ms 定时器派发。
  - 参数显示值使用 `clap_plugin_params.value_to_text`；隔离宿主用
    `parameter-displays` 一次取回全部初始文本，单值变化时再按需查询。
  - 修复远程客户端的参数映射：`m_values` 现在按 CLAP 参数 ID 存储，
    不再把 ID 当数组下标，因此 LMMS 面板的参数编辑能真正送到插件。
  - 效果参数也走同一套回传与模型绑定，效果对话框的旋钮可编辑参数；
    插件通过 `mark_dirty` 或参数回传会把工程标记为已修改。
  - `clap_host_params.rescan` 已接入：宿主刷新参数列表并通知视图
    清空/重建参数模型与面板；隔离宿主通过 `SharedAudio::paramsChanged`
    回到客户端后重新拉取参数列表。
  - CLAP 参数没有分组/单元元数据，因此不做分组（与 VST3 unit 不同）。
- **H6 路由**（功能完成 2026-12-02，待真实音频验收）
  - 所有输入/输出 audio port 暴露为总线；`HostedInstrument` /
    `HostedEffect` 的通用总线处理与远程共享音频块都支持多总线。
  - `ClapInstrumentView` 已接 Routing、A/B、Portability、Default 与
    Reload；效果对话框已提供 A/B、Portability、侧链选择、参数值显示。
  - `HostedEffect` 现在最多传递 4 条输出总线，效果对话框可选择
    额外输出总线（2..N）并设置 0–4x 增益；第二个输出写入混音器的
    secondary output 缓冲。
  - 已用一个双输出 CLAP 测试插件验证效果面板的总线枚举、选择和
    HostedEffect 的双总线 process 路径。
  - 仍缺：真实多输出/侧链 CLAP 插件的音频路由验收；每端口 pin 映射。
- **H7 验收**（部分完成 2026-12-02）
  - 已在 X11 下验证 Dexed 1.1.0、OB-Xf 1.0.3、sforzando（ARIA）的
    加载、处理、状态、编辑器、关闭/重开。
  - Surge XT 1.9（Nightly）的乐器与效果 CLAP 已验证：扫描、参数
    （61 个效果参数）、`value_to_text`、编辑器、关闭/重开；Surge 的
    thread-check 暴露并推动了 `start_processing()` 的音频线程修复。
  - Odin2 4.1（乐器，depth-32/ARGB 编辑器）和 ChowMultiTool 1.1.0
    （效果，83 个参数）也已通过加载、参数、显示值和编辑器验证。
  - 仍缺：Vital 等其它开源 CLAP，以及自动化/多输出/长稳插件矩阵。

**风险**：CLAP 的 thread-check 比 VST3 严格（host 线程语义）；
`clap.gui` 在不同工具包上的窗口嵌入差异；SDK 版本兼容。

## 11. 阶段 I：体验与性能（超越项）

- **I1 编辑器缩放**（基本完成 2026-12-13）
  - 全局 `Plugin UI scale` 已接入：VST2 走 PreSonus 缩放消息，VST3
    使用 content scale，LV2 使用 `ui:scaleFactor`/`opts:interface`，
    CLAP 使用 `clap.gui.set_scale()`；固定尺寸或拒绝缩放的插件保持 1x
    并在面板提示。
  - 仍缺：独立 X11/XWayland 窗口的统一 DPI 处理，以及窗口位置/大小/
    打开状态的记忆（见 I3）。
- **I2 内联插件界面**：轨道/效果链内嵌（Ardour 有，Carla 无）。
- **I3 窗口状态记忆**：位置/大小/是否打开。
- **I4 大参数集性能**：上千参数的面板与自动化列表。
- **I5 参数/预设搜索**：跨格式统一搜索。
- **I6 MIDI 2.0 / MPE / note expression**：VST3 note expression、
  CLAP note dialects、MPE 配置；这是 Carla/Ardour 都不完整的方向。
- **I7 默认可复现扫描**：同一插件在相同输入下扫描结果可复现，
  便于 CI。

## 12. 里程碑与顺序建议

| 里程碑 | 内容 | 结果 |
|---|---|---|
| M1 | A + B | 时间同步与自动化正确，可日常编曲 |
| M2 | C | 多输出/侧链可用，接近 Ardour 路由能力 |
| M3 | D + E | 管理与预设达到 Carla 水平 |
| M4 | F + G | 稳定性与导出达到 Ardour 水平 |
| M5 | H | CLAP 落地，格式覆盖超过 Carla/Ardour 默认构建 |
| M6 | I | 体验与 MIDI 2.0/MPE，形成差异化 |

建议顺序：**A1 → A3 → B1 → A2/A4 → B2 → C0/C1/C2/C3/C5 → B6（均已完成）→ C4 → D1/D2 → F1 →
E1 → G1/G2 → H1–H3 → H4/H5 → H6 → I**。

## 13. 验收与测试分工

- 本分支：功能实现与构建通过；真实插件手工冒烟。
- 测试分支：单元/集成/稳定性/审计（扫描、GUI、音频、长稳），
  包括新增的 `tests/stress/plugins/plugin_gui_audit.py`。
- 每个阶段结束必须更新 `COMPATIBILITY.md` 的状态列。

## 14. 风险与开放问题

1. VST2 的多输出只能按通道对推断，无法恢复插件内部的真实总线分组；
   超过两条输出总线仍需要 C4 的映射界面。
2. LV2 默认隔离的性能与 UI 兼容性需实测。
3. Wayland 原生嵌入（无 XWayland）受工具包限制，可能长期不可行。
4. CLAP 生态仍在演进，需锁定 SDK 版本并保留降级路径。
5. 32 位桥接与 Wine 桥接明确不在本阶段范围。

## 15. 当前进度（2026-12-15）

按 50 个路线图子项粗算，整体约完成 **78%**。阶段完成度（已完成 /
总数）：

| 阶段 | 完成度 | 主要剩余 |
|---|---|---|
| A 宿主信息 | 5/5 = 100% | — |
| B 参数与自动化 | 6/6 = 100% | — |
| C 路由 | 6/6 = 100% | — |
| D 插件管理 | 5/5 = 100% | — |
| E 预设与状态 | 5/5 = 100% | — |
| F 稳定性 | 3.5/5 = 70% | F4 资源限制、F5 长稳 |
| G 导出与离线 | 3/4 = 75% | G3 freeze/bounce（可选） |
| H CLAP | 6.1/7 ≈ 87%（H1–H6 功能完成，H7 待验收） | H6 真实音频路由验收、H7 插件矩阵 |
| I 体验/性能 | 0.8/7 ≈ 11% | I1 独立窗口 DPI 统一；I2–I7 |

里程碑：**M1（A+B）已完成，M2 已完成，M3（D+E）已完成**；M4 约 72%；
M5 约 87%；M6 约 11%。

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
- 完成度未变（整体约 63%）：本轮以稳定性与正确性收尾为主；I1 的 CLAP
  部分已接入，但独立窗口统一 DPI 处理仍缺，不计入完成项。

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

### 建议的下一步

1. **F4/F5**：插件资源限制与长稳稳定性验收。
2. **H6/H7**：CLAP 真实多输出/侧链插件与插件矩阵验收。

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
