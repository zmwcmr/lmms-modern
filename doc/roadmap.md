# LMMS fork 项目总路线图

目标是让用户在同一个可恢复的工程里完成 MIDI 编曲、录音、音频编辑、混音和交付。排期同时考虑用户日常遇到的阻碍、音频正确性，以及功能之间的依赖。

实现状态核对基线为 `2026-12-01` 的 `2c8a13289`（`origin/develop`）。本文只排仍待交付的能力。已有部分实现的条目只描述剩余缺口。社区赞数取自 **2026-11-27 上游 LMMS/lmms 快照**，用于说明需求来源。上游 issue 状态和本 fork 的实现状态各自核对。

## 1. 近期 · 实时稳定性与日常编曲

引擎和工作流可以并行。先覆盖低缓冲播放、插件迟到和工程恢复，再把同一套验证扩展到路由和离线渲染。

| 待交付 | fork 落点与验收 | 社区与参考源码 |
|---|---|---|
| **音频后端健壮性** | 在 [`AudioSdl.cpp`](../src/core/audio/AudioSdl.cpp) 与 [`AudioSdl.h`](../include/AudioSdl.h) 把已有的 `[audiosdl] driver` 提升为默认策略与可见选项：PipeWire 可用时优先原生后端并保留回退，设置界面（[`AudioDeviceSetupWidget.cpp`](../src/gui/AudioDeviceSetupWidget.cpp)）给出驱动下拉框，启动时记录 `SDL_GetCurrentAudioDriver()`。增加回调间隔监测，超过若干个周期没有回调时记录警告并重建设备，把静默停摆变成可观测故障。按 [稳定性记录](../stability/REPORT.md) 的 44.1 kHz／256 帧场景复验菜单载入、命令行载入与并行 `pw-play`。 | [SDL `PULSEAUDIO_PlayDevice` 的无超时等待](https://github.com/libsdl-org/SDL/blob/release-2.32.4/src/audio/pulseaudio/SDL_pulseaudio.c#L348-L389) · [SDL `output_callback` 的图驱动取回](https://github.com/libsdl-org/SDL/blob/release-2.32.4/src/audio/pipewire/SDL_pipewire.c#L948-L1012) · [ALSA PCM 的 `EPIPE` 语义](https://www.alsa-project.org/alsa-doc/alsa-lib/pcm.html) · [PipeWire 播放缓冲参数](https://pipewire.pages.freedesktop.org/pipewire/page_module_protocol_pulse.html#playback-buffering-options) |
| **VST2／VST3 实时桥接** | 在 [`RemotePlugin.cpp`](../src/core/RemotePlugin.cpp) 和 [`Vst3RemoteHostClient.cpp`](../plugins/Vst3Base/Vst3RemoteHostClient.cpp) 将实时路径改成有界提交与取回。处理结果迟到时只影响该实例，其他轨继续出声，播放与保存仍可用。复用 [LV2 回归记录](../stability/REPORT.md) 所验证的故障场景，并检查固定延迟、音符边界和离线渲染。补 VST2 状态恢复、VST3 采样率与块大小变化，以及设备断开重连。 | [VST2 问题汇总 #5433（8）](https://github.com/LMMS/lmms/issues/5433) · [Carla 桥接协议 `CarlaPluginBridge.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/plugin/CarlaPluginBridge.cpp#L1829) 可参考实时／离线、状态与故障消息的划分。其处理路径使用同步等待。 |
| **VST3 工程位置与离线模式** | 从 [`Song.cpp`](../src/core/Song.cpp) 经 [`PluginHost.h`](../include/PluginHost.h) 和远程协议传给 [`Vst3Host.cpp`](../plugins/Vst3Base/Vst3Host.cpp)。补真实采样位置、连续采样计数、拍位置、小节起点、实际拍号、循环范围和离线模式。用 7/8、速度变化、循环以及从中途起播的夹具核对音源和节拍同步效果器。 | [Ardour `vst3_plugin.cc` 的 ProcessContext](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/vst3_plugin.cc#L732) · [Ardour 离线处理模式](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/vst3_plugin.cc#L2563) |
| **工程恢复与媒体可移植性** | 从 [`DataFile.cpp`](../src/core/DataFile.cpp)、[`MainWindow.cpp`](../src/gui/MainWindow.cpp) 和 [`SampleClip.cpp`](../src/core/SampleClip.cpp) 扩展工程副本、外部媒体收集和缺失素材的批量重定位。验证异常退出、保存失败、整目录搬迁及缺失插件复装。恢复时原插件状态、自动化和素材引用可找回。 | [采样定位 #4309（4）](https://github.com/LMMS/lmms/issues/4309) · [工程文件布局 #4922（4）](https://github.com/LMMS/lmms/issues/4922) · [Audacity `ProjectFileIO.cpp` 自动保存](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-project-file-io/ProjectFileIO.cpp#L1947) |
| **可折叠轨道组与常用操作** | 在 [`SongEditor.cpp`](../src/gui/editors/SongEditor.cpp) 和 [`TrackContainerView.cpp`](../src/gui/editors/TrackContainerView.cpp) 增加保存到工程的轨道组、折叠和成组移动。统一各编辑器的焦点、播放、选择、吸附和撤销。用长工程验证主歌、副歌和鼓组能快速定位，折叠不会改变播放。 | [轨道组 #735（12）](https://github.com/LMMS/lmms/issues/735) · [工作流汇总 #4877（26）](https://github.com/LMMS/lmms/issues/4877) · [工作流建议 #5495](https://github.com/LMMS/lmms/issues/5495) · [Zrythm 复合撤销设计](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/doc/dev/undo_system.md) |
| **钢琴卷帘与 Humanize** | 在 [`PianoRoll.cpp`](../src/gui/editors/PianoRoll.cpp) 增加按音阶吸附、多个参考片段按轨着色并快速切换编辑目标，随后支持跨轨选择与编辑。Humanize 先做选中音符的可撤销力度和时间偏移，保留可重复结果，再评估逐乐器实时扰动和逐音音高能力。 | [多轨钢琴卷帘 #5887（4）](https://github.com/LMMS/lmms/issues/5887) · [社区功能讨论 #7653](https://github.com/LMMS/lmms/discussions/7653) · [Humanize #1165（13）](https://github.com/LMMS/lmms/issues/1165) · [Qtractor `qtractorMidiEditor.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorMidiEditor.cpp) |
| **自动化和效果链的快捷操作** | 在编排区拖放参数时创建自动化轨和片段，支持从钢琴卷帘直接定位对应自动化。在 [`EffectChain.cpp`](../src/core/EffectChain.cpp) 和 [`EffectRackView.cpp`](../src/gui/EffectRackView.cpp) 上加入独立效果链预设、链内试听和拖放重排。加载缺失插件的预设时可诊断，拖放和整链替换能撤销。 | [拖拽自动化 #4804（7）](https://github.com/LMMS/lmms/issues/4804) · [钢琴卷帘自动化 #5006（4）](https://github.com/LMMS/lmms/issues/5006) · [效果链独奏 #4949（6）](https://github.com/LMMS/lmms/issues/4949) · [LMMS 论坛工作流建议](https://lmms.io/forum/viewtopic.php?t=34235) |

## 2. 原位渲染、混音与交付

| 待交付 | fork 落点与验收 | 社区与参考源码 |
|---|---|---|
| **原位渲染与可恢复冻结** | 用 [`RenderManager.cpp`](../src/core/RenderManager.cpp) 和 [`ProjectRenderer.cpp`](../src/core/ProjectRenderer.cpp) 渲染选中轨，将音频放回原工程、原时间位置的采样轨。先定义取信号的位置和实时／离线策略，验收首音、增益、PDC、尾音及一次撤销。随后加冻结与解冻，恢复原插件、路由和自动化。 | [原位渲染 #6666（4）](https://github.com/LMMS/lmms/issues/6666) · [上游相关实现 PR #7119](https://github.com/LMMS/lmms/pull/7119) · [Zrythm `bake_audio_clip_command.cpp` 的音频变换提交与撤销](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/commands/bake_audio_clip_command.cpp) |
| **逐总线路由和动态 PDC** | 在 [`Mixer.cpp`](../src/core/Mixer.cpp) 与 [`PluginHost.h`](../include/PluginHost.h) 支持多对独立音源输出、一键创建混音通道、按插件实例选择侧链源和多个辅助端口。显示每条路径的延迟与补偿，扩展延迟容量并平滑变更。验收至少四对鼓组输出、同通道两个插件取不同侧链，及动态延迟变化前后的脉冲对齐。 | [侧链 #7475](https://github.com/LMMS/lmms/issues/7475) · [PDC #4510（6）](https://github.com/LMMS/lmms/issues/4510) · [Ardour `route.cc` 路由延迟](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/route.cc#L4819) · [Ardour `delayline.cc` 动态延迟](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/delayline.cc#L294) |
| **混音自动化与插件生成的 MIDI** | 在 [`AutomationClip.cpp`](../src/core/AutomationClip.cpp) 和 [`HostedPluginModels.cpp`](../src/core/HostedPluginModels.cpp) 增加 Touch／Latch、MIDI Learn、参数分组与单位、最后触碰参数定位。一次参数手势只产生一个撤销记录。补 VST3 MIDI 输出、VST2／LV2 效果器输出路由和明确支持范围内的 SysEx；验收琶音插件驱动下一轨、循环及跳转后无挂音。轨道控制组稳定后再评估 VCA。 | [Better MIDI #1472（12，汇总）](https://github.com/LMMS/lmms/issues/1472) · [Ardour `automation_control.cc` 自动化手势](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/automation_control.cc#L286) · [Zrythm CLAP MIDI 输出测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/clap_plugin_test.cpp#L466) |
| **多区间交付与响度分析** | 扩展 [`ExportProjectDialog.cpp`](../src/gui/modals/ExportProjectDialog.cpp)，一次导出多个命名区间、选定总线和格式，提供可设置尾音、LUFS、真峰值和响度归一化。支持需实时运行的插件或外部设备，评估可取消的后台渲染与工程状态隔离。验收总线分轨统一起点、尾音完整和批量任务可安全取消。 | [后台渲染 #4162（4）](https://github.com/LMMS/lmms/issues/4162) · [Ardour `export_graph_builder.cc`](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/export_graph_builder.cc) · [Ardour 导出说明](https://manual.ardour.org/exporting/export-dialog/) |

## 3. 音频录制与剪辑

| 待交付 | fork 落点与验收 | 社区与参考源码 |
|---|---|---|
| **非破坏性片段编辑** | 在 [`SampleClip.cpp`](../src/core/SampleClip.cpp) 和 [`SampleClipView.cpp`](../src/gui/clips/SampleClipView.cpp) 将音频源与片段的采样帧范围、增益、淡变参数分开。先做片段内选区剪切／复制／粘贴、滑移、淡入淡出、交叉淡化，再做变速保调与独立变调。试听、波形、保存重开和导出使用同一裁切与增益语义。 | [采样轨编辑讨论](https://lmms.io/forum/viewtopic.php?t=34235) · [Qtractor `qtractorAudioClip.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorAudioClip.cpp#L906) · [Audacity `WaveClip.h` 的裁切及拉伸](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-wave-track/WaveClip.h#L407) · [波形淡变测试](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/src/project/tests/waveformfades_tests.cpp#L169) |
| **逐轨录音、后台写盘和多遍拼选** | 改造 [`SampleRecordHandle.cpp`](../src/core/SampleRecordHandle.cpp) 与 [`SampleTrack.cpp`](../src/tracks/SampleTrack.cpp)，让实时端使用预分配缓冲，后台写盘。补逐轨选择输入、录音就绪、监听、输入延迟校准、区间录音和循环多遍记录，再加保留原素材的拼选。验收两路输入长录音、受控写盘阻塞、录五遍保全所有 take、拼选后重开工程。 | [实时录音／Loop Launcher #5044（7）](https://github.com/LMMS/lmms/issues/5044) · [Qtractor `qtractorAudioBuffer.cpp` 环形缓冲与 I/O](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorAudioBuffer.cpp#L998) · [Qtractor 区间录音](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorTrack.cpp#L1400) · [Ardour 后台写盘](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/disk_writer.cc#L1009) · [Ardour 多遍录音与 Playlist](https://manual.ardour.org/working-with-playlists/playlist_usecases/) |
| **长音频与局部修复** | 在 [`SampleBuffer.cpp`](../src/core/SampleBuffer.cpp) 与 [`SampleThumbnailCache.cpp`](../src/core/SampleThumbnailCache.cpp) 延伸按需读取、长文件波形摘要和缓存失效策略。编辑入口支持区间降噪和时频选区修复，保留原采样并可撤销。比较长文件达到相同缩放时的内存、响应时间和导出一致性。 | [Ardour `disk_reader.cc` 补充磁盘缓冲](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/disk_reader.cc#L1165) · [Audacity 分块采样及波形摘要](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-project-file-io/SqliteSampleBlock.cpp#L438) · [Audacity `NoiseReduction.cpp`](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/src/effects/NoiseReduction.cpp) · [频谱编辑工作流](https://manual.audacityteam.org/man/spectral_selection.html) |

## 4. 插件生态与平台覆盖

插件管理可以独立交付。CLAP 可以先做扫描、状态、端口和回调的测试夹具，等实时桥接及 transport 的接口稳定后再完整接入。

| 待交付 | fork 落点与验收 | 社区与参考源码 |
|---|---|---|
| **插件管理与用户预设库** | 用 [`PluginScanCache.cpp`](../src/core/PluginScanCache.cpp)、[`PluginBrowser.cpp`](../src/gui/PluginBrowser.cpp) 和 [`HostedPluginPanel.cpp`](../src/gui/HostedPluginPanel.cpp) 提供可取消的后台扫描、失败原因、单插件重扫、禁用、搜索路径配置，以及用户预设的搜索、收藏和 A/B 比较。增加 LV2 用户预设保存。验收一个包内单个类扫描失败、取消和重扫都能解释，既有工程仍能按稳定标识定位插件。 | [Ardour `plugin_manager_ui.cc` 状态和重扫](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/gtk2_ardour/plugin_manager_ui.cc#L264) · [Carla `carla-discovery.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/discovery/carla-discovery.cpp) · [Zrythm 扫描回归测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/plugin_scan_manager_test.cpp) |
| **原生 CLAP 音源和效果器** | 通过 [`PluginHost.h`](../include/PluginHost.h) 和公共扫描、状态、编辑器接口接入。首版验收扫描、音频和 MIDI 端口、参数自动化、保存重开、实时与离线、故障恢复及 `request_restart`／主线程回调。 | [原生 CLAP #6560（25）](https://github.com/LMMS/lmms/issues/6560) · [Qtractor `qtractorClapPlugin.cpp`](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorClapPlugin.cpp#L1477) · [Zrythm CLAP 生命周期测试](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/tests/unit/plugins/clap_plugin_test.cpp#L432) · [CLAP 官方扩展](https://github.com/free-audio/clap/blob/main/README.md#extensions) |
| **Qt6、跨平台发布和编辑器体验** | 在 [`CMakeLists.txt`](../CMakeLists.txt) 与 [发布工作流](../.github/workflows/) 扩充 CI 与安装产物的插件加载测试。Qt6 转为默认前，验证 Linux 下 xcb／XWayland、混合 DPI 和插件输入焦点。为 Windows／macOS 分别验证原生编辑器、远程宿主、设备切换与工程恢复。Linux XDG 迁移需读回旧设置。在可用的 32 位 Wine/VST2 和 shell 插件上核对适用范围，按复现结果补 VST2 文件选择器等回调。 | [Qt6 #6614（8）](https://github.com/LMMS/lmms/issues/6614) · [HiDPI #2510（7）](https://github.com/LMMS/lmms/issues/2510) · [缩放 #7542（5）](https://github.com/LMMS/lmms/issues/7542) · [XDG #5869（8）](https://github.com/LMMS/lmms/issues/5869) · [Ardour 各平台 VST3 窗口](https://github.com/Ardour/ardour/tree/9258eb871101d4ad06f636380d2c50dbfee3693f/gtk2_ardour) |

## 5. 时间线与进阶工作流

| 待交付 | 前置与验收 | 社区与参考源码 |
|---|---|---|
| **速度、拍号地图及命名区间** | 为 [`Timeline.h`](../include/Timeline.h) 与 [`TimePos.h`](../include/TimePos.h) 提供音乐时间和采样帧的区间换算。速度与拍号变更后，音频可按绝对时间锁定，音乐片段可跟随节拍。命名区间可用于定位、循环、录音和导出。 | [Qtractor `qtractorTimeScale.h` 的多节点换算](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorTimeScale.h#L296) · [Ardour `tempo.h` 的速度及拍号地图](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/temporal/temporal/tempo.h#L845) |
| **场景启动与链接片段** | 在时间地图和片段回放稳定后，增加按拍触发的音频／MIDI 片段槽、整场景启动和将演奏写回编排。另行定义链接片段的共享与独立副本语义。验收场景切换时无挂音、退出场景能继续编排、修改链接片段后工程重开保持关联。 | [Loop Launcher #5044（7）](https://github.com/LMMS/lmms/issues/5044) · [链接片段 #3100（8）](https://github.com/LMMS/lmms/issues/3100) · [Zrythm `ClipLauncherView.qml`](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/frontends/gui/qml/components/ClipLauncherView.qml#L120) · [Zrythm `clip_playback_service.cpp`](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/structure/scenes/clip_playback_service.cpp) |
| **工程级模块接线与高级插件接口** | 逐总线路由稳定后，评估项目级音频、MIDI、CV 接线、VST3 Note Expression／MPE 与高级回调。按真实插件兼容用例确定支持范围，再评估环绕声与 ARA。场景和接线均可保存、恢复和诊断。 | [Carla `CarlaEngineNative.cpp` 的 Patchbay 引擎](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/engine/CarlaEngineNative.cpp) · [Carla `CarlaPatchbayUtils.cpp`](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/utils/CarlaPatchbayUtils.cpp) |

### 社区候选事项

- **乐器与采样器。** 拆分琶音器问题，评估 SoundFont/GIG 用户可编辑包络、通用单音及滑音和新版 Zyn 界面，逐项用现有工程复现需求。 [琶音器 #3880（7）](https://github.com/LMMS/lmms/issues/3880) · [包络 #3233（5）](https://github.com/LMMS/lmms/issues/3233) · [单音和滑音 #6516（5）](https://github.com/LMMS/lmms/issues/6516) · [Zyn-Fusion #4179（7）](https://github.com/LMMS/lmms/issues/4179)
- **替代编排界面。** 评估 Tracker、Docking、独立鼓组编辑器和整体布局重设计。用编曲任务的耗时、键盘可达性及旧工程兼容性决定是否推进。 [Tracker #4314（11）](https://github.com/LMMS/lmms/issues/4314) · [Docking #5669（4）](https://github.com/LMMS/lmms/issues/5669) · [独立鼓组编辑器 #453（7）](https://github.com/LMMS/lmms/issues/453) · [重设计 #1911（18）](https://github.com/LMMS/lmms/issues/1911)
- **工程容器与其他宿主集成。** 评估 JSON/ZIP 容器对版本迁移、协作和工程便携性的收益，保证 `.mmp/.mmpz` 能读取。LMMS 作为插件加载需要单独验证生命周期、transport 和状态兼容。 [JSON 工程 #3981（15）](https://github.com/LMMS/lmms/issues/3981) · [LMMS 社区论坛](https://lmms.io/forum/viewforum.php?f=4)

## 发布验收

- **稳定性**　固定硬件、驱动、采样率、缓冲和工程版本，记录插件迟到／崩溃、设备重连、恢复工程时的掉音、XRUN、恢复时间和丢失编辑。每条记录写明实际音频后端（`SDL_GetCurrentAudioDriver()`）、协商缓冲与回调间隔。保留测试插件、真实工程和 sanitizer 回归，分别记录各测试环境的结果。
- **正确性**　对比实时与离线的首音、循环边界、尾音和分轨对齐。用已知脉冲、可控延迟和确定性的插件夹具测采样偏移，真实插件的随机性单独记录。验证旧工程打开、保存重开、撤销／重做和换机器后的素材与插件关联。
- **易用性**　和参考项目用同一套操作任务比较。记录从空工程完成节奏与软音源编曲、写自动化并原位渲染需要的时间与操作数。另做循环录五遍人声、拼选、淡变和导出整曲及分轨的任务。

回归入口见 [测试说明](../tests/README) 与 [稳定性测试](../tests/stress/README.md)。工作流、实时路径和平台支持以各自的测试结果验收。

## 来源与维护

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

功能交付后，从本文移除该项；实现细节、已验证范围和限制记录在对应技术文档、测试或提交中。只交付部分范围时，将条目缩到仍待验证或实现的部分。
