# LMMS Modern 项目路线图

2026-12-30 · `develop` 工作区（基于 `41bc227b9`）· [文档导航](README.md) · [商业 DAW 对照与验收用例](daw-benchmarks.md)

**目标是让制作人能在同一份可恢复的工程里，从节奏和 MIDI 草稿走到人声录制、混音、分轨交付和返修。** 建议先用 Linux 上的电子音乐制作和人声录制验证这条路径，再按相同任务扩展平台。每项能力单独对标，在实测前不宣称整机性能或综合体验领先。

## 这次调整了什么

| 旧计划的问题 | 现在的安排 | 原因 |
|---|---|---|
| 把 Qt 6 默认化、CLAP 首次接入、扫描管理和实时桥接排在未来 | 移出新功能队列，保留兼容性、故障恢复和音频验收 | [构建选项](../CMakeLists.txt)、[隔离策略](../src/core/PluginHostPolicy.cpp) 和 [插件矩阵](plugin-hosting/COMPATIBILITY.md) 已有实现，平台和插件覆盖仍有限 |
| 把速度、拍号和区间排在录音、冻结、批量导出之后 | 首批先统一位置换算与循环，再支持分段变速、变拍和区间编辑 | 改速、跳转和循环会同时影响片段定位、插件同步、录音落点与分轨 |
| 先做整套交付工具，后做长音频与录音 | 提前验证两路输入、长录音和无损剪辑，批量交付放在单次导出可信之后 | 录音仍按块分配并在结束时拼成连续缓冲。冻结轨道后生成的音频也要与原片段对齐 |
| 用宿主子项完成比例、窗口和图标清单代表进度 | 用作品能否交付、重开和修改衡量，UI 按任务计时 | 扫描成功、面板可见、发声正确和保存后音色不变需要分别验证 |

下列顺序是建议，按可验证结果推进，不预设交付日期。短期修复可独立发布。功能扩展按需立项。

## 第一阶段　保住工程，校准时间

| 顺序 | 已有基础与剩余工作 | 结束条件 |
|---|---|---|
| 1. 保存失败与恢复 | [DataFile](../src/core/DataFile.cpp) 已检查文件替换结果，[命令行](../src/core/main.cpp) 也会报告写入失败。接下来验证[自动保存](../src/gui/MainWindow.cpp)和[插件状态保存失败](../src/core/Song.cpp)时能否恢复编辑，再支持批量查找缺失的媒体文件、保留缺失插件的状态 | T1 保存失败后原件仍可读，界面仍提示有未保存的修改，最近一次成功的自动保存可用于恢复。移动工程目录后能列出缺失文件，重新指定路径后音色与自动化保持不变 |
| 2. 时间轴与播放同步 | [时间轴](../include/Timeline.h)已支持循环播放。[TempoMap](../include/TempoMap.h) 已按 tick 分段保存速度和拍号；[插件传输](../src/core/PluginTransport.cpp)在每块开始冻结快照，提供循环范围、块内偏移和累计帧数。VST2 与本地/隔离 LV2 已有跨段验证。接下来补界面分段编辑、区间命名、按节拍/按秒定位和拉伸音频 | T2 在变速、7/8 拍、跳转和循环播放时，实时播放、重新打开工程和导出的位置一致。旧的恒速工程不漂移。循环时播放位置回到循环起点，累计帧数继续增加 |
| 3. 音频设备与插件故障 | [SDL](../src/core/audio/AudioSdl.cpp) 在 Linux 上优先使用 PipeWire，失败时可切换后端。补充实际驱动、缓冲区大小和回调间隔的诊断信息，支持设备断开后恢复。对[四种插件宿主](plugin-hosting/ROADMAP.md)测试处理超时、崩溃、播放中保存和长时间运行 | T3 单个插件未按时返回音频时，其他轨道继续播放。一次超时不重启宿主，持续失联时能查明故障实例。恢复后可保存和导出。离线渲染失败时明确报错，不能把遗漏音轨的文件当作成功结果 |
| 4. 编曲效率，可并行 | [钢琴窗（Piano Roll）](../src/gui/editors/PianoRoll.cpp)已有音阶标记和参考音符。先支持按音阶吸附、对照多个片段和切换编辑目标，再做跨轨编辑、可复现的演奏微调（Humanize）、分组折叠、拖放自动化与效果链预设 | T4 完成八小节鼓、贝斯、和弦和参数变化。每次编辑可一步撤销，切换片段后不会改错对象，折叠轨道组不影响声音。同时按 [UI 验收](ui-ux.md)检查键盘操作、缩放和窗口焦点 |

**建议先做什么**　用旧工程副本验证 T1 的自动保存和插件状态恢复；用真实 VST3/CLAP 插件检查 T2 的循环、跳转和变速位置。T3 和 T4 可同步测量当前表现。

**2026-12-29 复核**　`c2f55d288` 已修复 T1 中两条命令写入失败仍返回成功的问题，以及 T9 中轨道名含斜杠导致分轨导出失败的问题。[命令行回归测试](../tests/project_cli.py)覆盖这两项，完整的 T1 和 T9 仍需分别验收。

**2026-12-29 T2 进展**　块起始传输快照、VST2 同步、本地/隔离 LV2 的 `time:Position` 与 `freeWheeling` 转发、VST3/CLAP 的连续时间与循环有效位已完成；新增 [TempoMap](../include/TempoMap.h) 保存分段速度/拍号并统一播放、跳转、循环和导出的位置换算。`PluginTransportTest`、`TempoMapTest`、`Vst2TransportTest` 及 LV2 测试覆盖跨段播放、跳转、循环、导出和旧工程加载，细节见[兼容矩阵](plugin-hosting/COMPATIBILITY.md#transport-and-rendering)。VST3/CLAP 真实插件回归、界面分段编辑、区间命名、按节拍/按秒定位和音频拉伸仍待完成，T2 尚未整体验收。

### 并行专项　通过 MCP 接入 AI Agent

2026-12-29 新增 · [MCP 接入方案与验收](mcp.md) · 规划中

外部 AI 助手读取当前工程并提出修改建议。制作人在钢琴窗预览音符变化，确认后试听，随时可以撤销。只读连接可以与第 4 项并行，工程恢复和音频故障修复仍优先。

| 接入顺序 | 依赖哪些工作 | 交付条件 |
|---|---|---|
| M0–M1 本地连接与单片段 MIDI 编辑 | 沿用第一阶段的时间换算和编曲操作，复用保存后重新打开工程的测试 | 切换或修改片段后，旧预览失效。确认后只改选定片段，一次撤销即可恢复。重做、保存并重新打开工程后仍可编辑 |
| M2–M3 跨轨编曲、混音与插件诊断 | 先支持一次撤销多轨修改，再开放跨轨编辑。路由和插件控制分别按 T7 和 T3 验收 | 八小节编曲中途失败时，所有轨道都恢复原状。能定位失联的插件，其他轨道继续播放 |
| M4 导出与音频分析 | 复用第三阶段的 T9 分轨交付 | 能复查分析所用的工程版本与输出文件，取消导出不改变原工程 |

## 第二阶段　把录音和剪辑做成一条可用流程

1. **先解决音频源与片段边界。** 在 [SampleClip](../src/core/SampleClip.cpp)、[剪辑视图](../src/gui/clips/SampleClipView.cpp) 与 [波形缓存](../src/core/SampleThumbnailCache.cpp) 分开保存源、帧区间、增益和淡变。先按帧核对[现有分割与边界调整](../src/gui/clips/ClipView.cpp)，再补片段内选区剪贴、滑移和交叉淡化。长文件按需读取与后台写盘一起验证，变速保调、独立变调和节拍锚点随后推进。T5 检查源文件哈希、拼接边界、波形、撤销和回放。
2. **先录一轨，保存并重开试听。** 让用户看得见录音就绪状态，能选择输入、监听并校准延迟。 [SampleRecordHandle](../src/core/SampleRecordHandle.cpp) 目前在 `writeBuffer` 中分配，结束时再复制全段。改用预分配缓冲与后台写盘，在 [SampleTrack](../src/tracks/SampleTrack.cpp) 逐轨选择输入，验证两路长时间录音、磁盘写入阻塞、空间不足和中断后恢复。再加预卷、区间录音、循环录音、逐遍试听和选段拼接。T6 要保留每一遍的原始录音。
3. **同时建立混音基准。** [混音器](../src/core/Mixer.cpp) 已有多输出目标、通道侧链和路径补偿。[单条延迟线](../include/DelayLine.h) 最多补偿 8191 帧。先测边界、旁路和延迟变化，再做超限提示与扩容、为每个插件实例单独选择侧链输入、独立效果器辅助输出、路由可视化和批量建通道。T7 逐路验证时间和增益。

## 第三阶段　交付一首可返修的歌

| 工作流 | 依赖与交付顺序 | 验收 |
|---|---|---|
| 混音自动化 | 利用现有 MIDI Learn、插件反馈与 [帧偏移自动化](../src/core/HostedPluginModels.cpp)。先明确触摸、释放、回读和撤销，再补 Touch/Latch、定位最近调整的参数、推子前后发送与控制组。插件输出 MIDI 时要防止形成反馈回路，跳转时要结束仍在发声的音符 | T4/T7 在循环写入后释放控制器，重开后曲线和回放一致，琶音器驱动另一轨不挂音 |
| 原位渲染与冻结 | [RenderManager](../src/core/RenderManager.cpp) 已能逐轨静音导出。先明确插入点、发送、侧链、主总线、预卷和尾音，渲染到新片段。随后冻结、释放 DSP 负载并可解冻。保存原插件状态、路由、自动化和媒体依赖 | T8 对齐首音与尾音，将渲染结果放回原位置后可一步撤销。重新打开工程并解冻后可改音符再导出 |
| 多版本交付 | [ProjectRenderer](../src/core/ProjectRenderer.cpp) 已有尾音上限和静音提前结束。补可选区间、总线分轨、实时外设、尾音策略、响度与真峰值，再做多格式队列和后台快照 | T9 一次交付主混音、伴奏与分轨。可取消、可重跑，工程静音状态不变。核对文件数量、采样起点、峰值和尾音 |
| 跨平台发布 | 以上各阶段都跑 Linux 安装包和旧工程回归。Windows、macOS 分别验证构建、音频/MIDI 设备、插件宿主进程、原生编辑器、字体和工程保存与重载。跟踪 [CI](../.github/workflows/) 与实机覆盖 | 每个平台公布可复现的通过项、跳过项和已知限制。特定 Wine/32 位、XWayland 或插件版本的结果单列 |

## 可以争取领先的两项体验

- **插件出错仍能完成作品。** 在逐实例隔离之外，把故障定位、恢复上一次可用状态、缺失资源清单与导出前检查连起来。对比 Bitwig 逐实例模式，测其他轨道丢失的音频块数、恢复耗时和丢失编辑，同时报告 CPU、内存与额外延迟。
- **可复查的分轨交付。** 让交付文件能回溯到区间、信号位置、路由、插件与尾音设置。重开工程只改一轨后，能识别应重导的文件。以 REAPER 区间矩阵为参照，比较首次交付和一次返修的耗时及漏交、错位、误覆盖数。

两项都属于待验证设计。判定方式见 [对照方案](daw-benchmarks.md)。如果基准显示最耗时的是浏览音色、找素材或修自动化，就按观测重新排序。

## 后续扩展与取舍

- **现场演奏与调制**　等 T2、T5 稳定后再设计量化片段槽、场景启动、写回编排与链接副本。逐音表达、MPE、MIDI 2.0、宏与调制路由分别按实际乐器和控制器验收。参考 [场景调度](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/structure/scenes/clip_playback_service.cpp) 和 [Bitwig 双序列器](https://www.bitwig.com/userguide/latest/one_daw_two_sequencers/)。
- **互操作与后期**　先验证 MIDI、节拍信息和对齐音频分轨的跨宿主往返。DAWproject、AAF、ARA、视频对版、环绕声、频谱修复、协作版本管理分别需要目标用户、交换样例和维护预算。将 Nuendo 影视后期单独评估，避免挤占录音与交付修复。
- **编辑与生态**　按找音色、试听、替换而不丢自动化的任务评估素材标签、采样器、跨格式搜索和控制器映射。保留旧工程兼容、键盘可达性和用户设置迁移要求。

### 社区候选事项

- **乐器与采样器。** 拆分琶音器问题，评估 SoundFont/GIG 用户可编辑包络、通用单音及滑音和新版 Zyn 界面，逐项用现有工程复现需求。 [琶音器 #3880（7）](https://github.com/LMMS/lmms/issues/3880) · [包络 #3233（5）](https://github.com/LMMS/lmms/issues/3233) · [单音和滑音 #6516（5）](https://github.com/LMMS/lmms/issues/6516) · [Zyn-Fusion #4179（7）](https://github.com/LMMS/lmms/issues/4179)
- **替代编排界面。** 评估 Tracker、Docking、独立鼓组编辑器和整体布局重设计。用编曲任务的耗时、键盘可达性及旧工程兼容性决定是否推进。 [Tracker #4314（11）](https://github.com/LMMS/lmms/issues/4314) · [Docking #5669（4）](https://github.com/LMMS/lmms/issues/5669) · [独立鼓组编辑器 #453（7）](https://github.com/LMMS/lmms/issues/453) · [重设计 #1911（18）](https://github.com/LMMS/lmms/issues/1911)
- **工程容器与其他宿主集成。** 评估 JSON/ZIP 容器对版本迁移、协作和工程便携性的收益，保证 `.mmp/.mmpz` 能读取。LMMS 作为插件加载需要单独验证生命周期、transport 和状态兼容。 [JSON 工程 #3981（15）](https://github.com/LMMS/lmms/issues/3981) · [LMMS 社区论坛](https://lmms.io/forum/viewforum.php?f=4)

## 需求与参考实现索引

保留 2026-11-27 上游社区快照和原来选用的源码位置，便于追溯。括号里的票数只表示当时的需求信号。本表包含已经部分交付的主题，排期以本文前半部分为准。

| 主题 | 社区讨论和技术依据 |
|---|---|
| **音频后端健壮性** | [SDL `PULSEAUDIO_PlayDevice` 的无超时等待](https://github.com/libsdl-org/SDL/blob/release-2.32.4/src/audio/pulseaudio/SDL_pulseaudio.c#L348-L389) · [SDL `output_callback` 的图驱动取回](https://github.com/libsdl-org/SDL/blob/release-2.32.4/src/audio/pipewire/SDL_pipewire.c#L948-L1012) · [ALSA PCM 的 `EPIPE` 语义](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html) · [PipeWire 播放缓冲参数](https://pipewire.pages.freedesktop.org/pipewire/page_module_protocol_pulse.html#playback-buffering-options) |
| **VST2／VST3 实时桥接** | [VST2 问题汇总 #5433（8）](https://github.com/LMMS/lmms/issues/5433) · [Carla 桥接协议 `CarlaPluginBridge.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/plugin/CarlaPluginBridge.cpp#L1829) 可参考实时／离线、状态与故障消息的划分。其处理路径使用同步等待。 |
| **VST3 工程位置与离线模式** | [Ardour `vst3_plugin.cc` 的 ProcessContext](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/vst3_plugin.cc#L732) · [Ardour 离线处理模式](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/vst3_plugin.cc#L2563) |
| **工程恢复与媒体可移植性** | [采样定位 #4309（4）](https://github.com/LMMS/lmms/issues/4309) · [工程文件布局 #4922（4）](https://github.com/LMMS/lmms/issues/4922) · [Audacity `ProjectFileIO.cpp` 自动保存](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-project-file-io/ProjectFileIO.cpp#L1947) |
| **可折叠轨道组与常用操作** | [轨道组 #735（12）](https://github.com/LMMS/lmms/issues/735) · [工作流汇总 #4877（26）](https://github.com/LMMS/lmms/issues/4877) · [工作流建议 #5495](https://github.com/LMMS/lmms/issues/5495) · [Zrythm 复合撤销设计](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/doc/dev/undo_system.md) |
| **钢琴窗与 Humanize** | [多轨钢琴窗 #5887（4）](https://github.com/LMMS/lmms/issues/5887) · [社区功能讨论 #7653](https://github.com/LMMS/lmms/discussions/7653) · [Humanize #1165（13）](https://github.com/LMMS/lmms/issues/1165) · [Qtractor `qtractorMidiEditor.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorMidiEditor.cpp) |
| **自动化和效果链的快捷操作** | [拖拽自动化 #4804（7）](https://github.com/LMMS/lmms/issues/4804) · [钢琴窗自动化 #5006（4）](https://github.com/LMMS/lmms/issues/5006) · [效果链独奏 #4949（6）](https://github.com/LMMS/lmms/issues/4949) · [LMMS 论坛工作流建议](https://lmms.io/forum/viewtopic.php?t=34235) |
| **原位渲染与可恢复冻结** | [原位渲染 #6666（4）](https://github.com/LMMS/lmms/issues/6666) · [上游相关实现 PR #7119](https://github.com/LMMS/lmms/pull/7119) · [Zrythm `bake_audio_clip_command.cpp` 的音频变换提交与撤销](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/commands/bake_audio_clip_command.cpp) |
| **逐总线路由和动态 PDC** | [侧链 #7475](https://github.com/LMMS/lmms/issues/7475) · [PDC #4510（6）](https://github.com/LMMS/lmms/issues/4510) · [Ardour `route.cc` 路由延迟](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/route.cc#L4819) · [Ardour `delayline.cc` 动态延迟](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/delayline.cc#L294) |
| **混音自动化与插件生成的 MIDI** | [Better MIDI #1472（12，汇总）](https://github.com/LMMS/lmms/issues/1472) · [Ardour `automation_control.cc` 自动化手势](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/automation_control.cc#L286) · [Zrythm CLAP MIDI 输出测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/clap_plugin_test.cpp#L466) |
| **多区间交付与响度分析** | [后台渲染 #4162（4）](https://github.com/LMMS/lmms/issues/4162) · [Ardour `export_graph_builder.cc`](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/export_graph_builder.cc) · [Ardour 导出说明](https://manual.ardour.org/exporting/export-dialog/) |
| **非破坏性片段编辑** | [采样轨编辑讨论](https://lmms.io/forum/viewtopic.php?t=34235) · [Qtractor `qtractorAudioClip.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorAudioClip.cpp#L906) · [Audacity `WaveClip.h` 的裁切及拉伸](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-wave-track/WaveClip.h#L407) · [波形淡变测试](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/src/project/tests/waveformfades_tests.cpp#L169) |
| **逐轨录音、后台写盘和多遍录音的选段拼接** | [实时录音／Loop Launcher #5044（7）](https://github.com/LMMS/lmms/issues/5044) · [Qtractor `qtractorAudioBuffer.cpp` 环形缓冲与 I/O](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorAudioBuffer.cpp#L998) · [Qtractor 区间录音](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorTrack.cpp#L1400) · [Ardour 后台写盘](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/disk_writer.cc#L1009) · [Ardour 多遍录音与 Playlist](https://manual.ardour.org/working-with-playlists/playlist_usecases/) |
| **长音频与局部修复** | [Ardour `disk_reader.cc` 补充磁盘缓冲](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/disk_reader.cc#L1165) · [Audacity 分块采样及波形摘要](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-project-file-io/SqliteSampleBlock.cpp#L438) · [Audacity `NoiseReduction.cpp`](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/src/effects/NoiseReduction.cpp) · [频谱编辑工作流](https://manual.audacityteam.org/man/spectral_selection.html) |
| **插件管理与用户预设库** | [Ardour `plugin_manager_ui.cc` 状态和重扫](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/gtk2_ardour/plugin_manager_ui.cc#L264) · [Carla `carla-discovery.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/discovery/carla-discovery.cpp) · [Zrythm 扫描回归测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/plugin_scan_manager_test.cpp) |
| **原生 CLAP 音源和效果器** | [原生 CLAP #6560（25）](https://github.com/LMMS/lmms/issues/6560) · [Qtractor `qtractorClapPlugin.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorClapPlugin.cpp#L1477) · [Zrythm CLAP 生命周期测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/clap_plugin_test.cpp#L432) · [CLAP 官方扩展](https://github.com/free-audio/clap/blob/main/README.md#extensions) |
| **Qt6、跨平台发布和编辑器体验** | [Qt6 #6614（8）](https://github.com/LMMS/lmms/issues/6614) · [HiDPI #2510（7）](https://github.com/LMMS/lmms/issues/2510) · [缩放 #7542（5）](https://github.com/LMMS/lmms/issues/7542) · [XDG #5869（8）](https://github.com/LMMS/lmms/issues/5869) · [Ardour 各平台 VST3 窗口](https://github.com/Ardour/ardour/tree/9258eb871101d4ad06f636380d2c50dbfee3693f/gtk2_ardour) |
| **分段速度、拍号及命名区间** | [Qtractor `qtractorTimeScale.h` 的多节点换算](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorTimeScale.h#L296) · [Ardour `tempo.h` 的速度及拍号地图](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/temporal/temporal/tempo.h#L845) |
| **场景启动与链接片段** | [Loop Launcher #5044（7）](https://github.com/LMMS/lmms/issues/5044) · [链接片段 #3100（8）](https://github.com/LMMS/lmms/issues/3100) · [Zrythm `ClipLauncherView.qml`](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/frontends/gui/qml/components/ClipLauncherView.qml#L120) · [Zrythm `clip_playback_service.cpp`](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/structure/scenes/clip_playback_service.cpp) |
| **工程级模块接线与高级插件接口** | [Carla `CarlaEngineNative.cpp` 的 Patchbay 引擎](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/engine/CarlaEngineNative.cpp) · [Carla `CarlaPatchbayUtils.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/utils/CarlaPatchbayUtils.cpp) |

### 开源快照与复查方法

本地参考仓库位于与 `LMMS_fork` 平级的 `daw-sources/`。表内源码链接固定到本次核对过的快照。

| 项目快照 | 主要参考内容 |
|---|---|
| [Ardour `9258eb8711`](https://github.com/Ardour/ardour/tree/9258eb871101d4ad06f636380d2c50dbfee3693f) | 工程时间、PDC、磁盘录音、自动化、导出 |
| [Qtractor `346a2bcdb`](https://github.com/rncbc/qtractor/tree/346a2bcdb0249069b7e7e340385526c9564f2214) | Qt 工作流、片段、环形缓冲、区间录音、CLAP |
| [Zrythm `v2.0.0-alpha.10`](https://github.com/zrythm/zrythm/tree/9997895e4d5acf551e7b29d17cec6e893f5156aa) | 场景启动、撤销、CLAP 与扫描测试 |
| [Audacity `b07d114150`](https://github.com/audacity/audacity/tree/b07d114150d44bc9bb8f61923ba0ff370ec12b93) | 无损片段、长音频采样块、波形、降噪、恢复 |
| [Carla `97a9e0740`](https://github.com/falkTX/Carla/tree/97a9e0740baf6df2df942495c02532a624c44682) | 插件桥接、扫描、Patchbay |

更新社区信号时，从上游 GitHub issue、[讨论 #7653](https://github.com/LMMS/lmms/discussions/7653) 和 [建议论坛](https://lmms.io/forum/viewforum.php?f=4) 复核。原快照未覆盖 Discord，Reddit 仅有搜索摘要。治理议题与开发者工作流类汇总不参与功能优先级。票数查询可复用以下命令。

```sh
curl -fsSG https://api.github.com/search/issues \
  --data-urlencode 'q=repo:LMMS/lmms is:issue is:open sort:reactions-+1' \
  --data-urlencode 'per_page=50' \
  | jq -r '.items[] | [.number, .reactions["+1"], .title, .html_url] | @tsv'
```
