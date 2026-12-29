# 商业 DAW 工作流对照与验收方案

2026-12-16 · [项目路线图](roadmap.md) · [文档导航](README.md)

**目前最影响交付的是保存失败反馈、变速与循环时的位置一致性、长时间录音与多遍录音的选段拼接、可逆渲染和总线分轨。** 这五处会让制作人在录完、混完或交付后返工。插件托管已经提供了逐实例隔离、共享参数面板和延迟补偿的基础，但还缺一组从打开工程到交付文件的可重复证据。

下表按任务选参照。厂商手册证明该产品提供的操作，源码说明本项目已有的路径，本地实测列在“本次核查与复现”一节。尚未在商业宿主中跑同一组工程，不能据此评价音质、速度或故障率。对照资料包括 2026-12-05 保存的厂商手册和链接所示的在线版本。任务按章节核对，版本不同的文档分别标注。

## 制作人要完成的任务

| 任务 | 参照产品和可核对的操作 | LMMS 当前能走到哪一步 | 下一道验收条件 |
|---|---|---|---|
| T1 搬走工程，换机继续做 | Live 12 [收集工程素材](https://help.ableton.com/hc/en-us/articles/209775645-Collect-All-and-Save) 与 [找回缺失媒体](https://help.ableton.com/hc/en-us/articles/209070829-Missing-media-files) | [工程包](../src/core/DataFile.cpp) 的资源表覆盖 `sampleclip` 与 `audiofileprocessor` 的 `src`。[插件路径探测](../src/core/HostedInstrument.cpp) 依赖状态字节里的可识别路径 | 同名异源素材不串用。清楚列出已收集、需另装、无法探测的依赖。缺插件时另存副本，复装后仍能恢复原状态 |
| T2 改速度、跳转后节拍同步 | Cubase Pro 16 [音乐与绝对时间基准](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/editing_tempo_and_signature/editing_tempo_track_time_base_c.html) 分开控制事件位置，音频本身的伸缩另行处理 | [Timeline::setTicks](../include/Timeline.h) 和 [currentTransportInfo](../src/core/PluginTransport.cpp) 用当前每 tick 帧数换算整个位置。VST2 另有 [循环通道](../src/core/VstSyncController.cpp) | 改速后固定时间的人声留在原秒数，MIDI 按拍移动。回绕前后核对插件收到的位置、循环范围和有效位 |
| T3 一个插件卡住，继续播放和保存 | Bitwig Studio [Individually 模式](https://www.bitwig.com/userguide/latest/vst_plug-in_handling_and_options/) 给每实例独立进程并说明资源成本 | 默认 Linux [隔离策略](../src/core/PluginHostPolicy.cpp)、[缓冲交接](../plugins/Vst3Base/RemoteAudioPipeline.h)、[崩溃报告](../src/core/PluginCrashReport.cpp) 已具备 | 同一插件开两份，故障仅影响其中一份。恢复、重开、再导出都可验证，记录额外延迟和资源代价 |
| T4 从鼓点写到和声、音色和自动化 | FL Studio [Ghost Channels 与 Editable Ghosts](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_menu.htm)，Live 12 [浏览与筛选](https://www.ableton.com/en/live-manual/12/working-with-the-browser/)，Cubase [自动化模式](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/automation/automation_automation_modes_c.html) | [PianoRoll](../src/gui/editors/PianoRoll.cpp) 能复制参考音符和标出音阶。[插件浏览器](../src/gui/PluginBrowser.cpp) 有收藏与最近使用。[自动化](../src/core/AutomationClip.cpp) 已能录值 | 试听并替换一个音色，对照两轨改低音，写滤波曲线，撤销和重做。检查目标轨、参数绑定和一次手势的撤销粒度 |
| T5 把人声和鼓循环剪到拍上 | Live 12 的 [Warp 标记](https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping/) 将素材内位置对应到音乐时间 | [采样轨](../src/tracks/SampleTrack.cpp) 已按片段位置、偏移和长度回放 | 裁切、滑移、交叉淡化和局部拉伸可回退。源文件不变，波形、听感和导出使用同一边界 |
| T6 循环录五遍，拼出一遍 | Live 12 [Take Lanes](https://www.ableton.com/en/live-manual/12/comping/) 和 Logic Pro [录音文件夹与选段拼接](https://support.apple.com/guide/logicpro/comping-overview-lgcp317d758e/10.7/mac/11.0) | [采样片段](../src/gui/clips/SampleClipView.cpp) 仍响应 Ctrl+Shift+左键切换录音标记，菜单和标记绘制已注释。[采样轨](../src/tracks/SampleTrack.cpp) 在录音状态下可创建[录音句柄](../src/core/SampleRecordHandle.cpp)，结束时合并内存中的块。未实测录入 | 分别监听和录制各路输入，保留五遍录音。逐句试听并拼接选中的乐句，重新打开工程后仍能切换到备用版本。磁盘写满有提示和可恢复片段 |
| T7 多输出鼓组与并行压缩 | [REAPER 用户指南](https://www.reaper.fm/userguide.php) 7.86c 的 Routing Matrix、音频通道和发送，参照 [Ardour 延迟处理](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/route.cc#L4767) 设计测量 | [乐器](../src/core/HostedInstrument.cpp) 可分别送出多路，[效果](../src/core/HostedEffect.cpp) 只回送一个选定辅助输出。[侧链源](../include/Mixer.h) 属于混音通道 | 主输出加三路辅助各到一轨。两个压缩器可分别选触发源。测动态延迟、旁路和工程重开后的每路脉冲 |
| T8 释放插件负载后仍可改音符 | Pro Tools [Commit、Freeze 与 Bounce](https://apps.avid.com/ProToolsHelp/version2025.12/enu/Content/Pro%20Tools%20Reference%20Guide/Part8_Processing/Committing__Freezing__and_Bouncing_Track.htm)，Studio One Pro 7.2 的 Track Transform 和 Fender Studio Pro 8.2 的 [Track Freeze](https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Track_Freeze.htm) 都涉及可保留的编辑状态 | [整曲与逐轨导出](../src/core/RenderManager.cpp) 已存在。逐轨路径会轮流静音其他轨，依赖外轨的效果要单测 | 原位渲染保留源轨，冻结实际降低处理开销，解冻恢复插件状态与自动化。发送和母带处理只应用一次 |
| T9 输出整曲、伴奏、分轨及修订版 | [REAPER 7.86c](https://www.reaper.fm/userguide.php) §21.9–21.10 的队列和[区间渲染矩阵（另见 7.26c）](https://dlz.reaper.fm/userguide/ReaperUserGuide726c.pdf#page=409)，Cubase 15 [批量混缩](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/export_audio_mixdown/export_audio_mixdown_exporting_multiple_files_using_job_queues_t.html) | [导出尾音](../src/core/ProjectRenderer.cpp) 默认上限 10 秒，连续 4 个低电平周期会提前结束。间隔较长的延迟回声需要专项验证 | 由区间、信号源和格式生成明确文件清单，保住侧链触发和延迟尾音，取消与重试不覆盖有效文件 |

**场景演奏和影视后期分开评估。** [Bitwig 的编排与启动器](https://www.bitwig.com/userguide/latest/one_daw_two_sequencers/) 适合检查场景切换时谁控制轨道、如何返回编排。[Nuendo 15 ReConform](https://www.steinberg.help/r/nuendo/15.0/en/cubase_nuendo/topics/reconform/reconform_workflow_c.html) 面向画面剪辑变更后的音频对版。这两类工作需要不同的输入样例和用户群。

## 怎样判断打平或领先

以下是首轮建议的实验条件和判据。先保留每次的原始结果，再决定正式发布门槛。

- **公平比较**　同机同系统、同音频接口和实际缓冲、同版本插件、同一套 MIDI/WAV 输入与任务说明。分别记录默认设置与匹配隔离设置。跨操作系统只比任务结果和操作流程。冷启动、热缓存、内置与第三方插件分列。
- **打平某项任务**　两边都在宿主内完成并能重开返修，满足同一正确性条件。建议另设效率门槛，配对任务耗时中位数不超过参照的 110%，误操作次数不增加。记录操作数和绕行，使用外部工具的步骤单列。缺功能、未测、失败和有条件通过分别记录。
- **领先某项任务**　预先指定一个指标，例如 T3 恢复耗时或 T9 返修总耗时。建议至少 3 名熟练用户交替顺序，每人每款软件预热后做 5 次，保留逐人配对结果。若各人中位数方向一致、总体配对耗时中位数至少缩短 20%，且正确性、其他轨道的播放连续性、丢失编辑均无退步，才把它列为该场景的领先证据。20% 是候选目标，样本不足仅报观察值。并列报告 CPU、峰值内存与延迟成本。
- **记录格式**　每行保存任务、工程及素材哈希、软件版本和构建、系统与设备、驱动、采样率、实际缓冲、插件与隔离方式、操作者、轮次、成功或中断步骤、耗时、偏移帧数、丢块或丢失编辑、日志和输出文件位置。计时从打开任务材料到完成复查，另记纯渲染耗时。

## 可重复的输入与失败判据

| 用例 | 最小实验 | 核对结果 |
|---|---|---|
| T1 | 下方命令制造写入冲突。另用两个同名不同内容的样本和一个可保存状态的插件，打包后移走原目录，在副本上模拟缺插件再安装 | 失败不能返回成功或覆盖原件。重连以内容和状态复核，不能仅凭文件名。恢复点允许损失的时间按上次成功自动保存计算 |
| T2 | 48 kHz、第 1 至 4 小节 4/4、120 BPM，第 5 小节切到 7/8、90 BPM。用四分音符计速。循环第 5、6 小节，从中途起播，记录每块首帧与回绕 | 第 5 小节起点为 384000 帧，第 7 小节起点为 608000 帧，回绕跨度 224000 帧。工程位置和连续时间分别核对。另测 44.1 kHz 的取整 |
| T3 | 两条轨各有确定性脉冲，让其中一个插件实例分别出现一次音频块处理超时、持续失联和崩溃，分别在播放和保存中触发。44.1/48 kHz，设备支持时测 128/256/512 帧，记录协商值 | 对照同负载无故障运行。其他轨道不额外丢失音频块，主程序可操作。记录 XRUN、恢复时间、资源和宿主重启次数。再做 8 小时多实例轮换，单列真实插件结果 |
| T4 | 从空工程写 8 小节鼓、低音和和弦，换音色，改两轨各一个音符，写入再撤销滤波手势，保存重开 | 轨道、音符和曲线与目标一致。单列浏览试听时间、焦点切换、键鼠操作数和误编辑数 |
| T5 | 用 48 kHz、120 BPM 的两小节 4/4 鼓循环，每拍一个脉冲。第 3 拍切开再拼回，另在副本中把该脉冲从帧索引 48000 移到 49200，固定两端。再用人声试滑移、淡变与撤销 | 无处理拼回时与原始 PCM 相同。变形后核对目标偏移 25 ms，记录瞬态误差和接缝听感。源文件哈希不变，撤销及重开后边界和波形匹配 |
| T6 | 先用一路输入录 30 秒，停止、保存、关闭并重开，核对素材、回放和时间位置。再用双输入 48 kHz 录 60 分钟，含已知间距的脉冲。另做写盘阻塞与存储不足。循环录五遍，选三段拼接，做两处交叉淡化 | 正常录音无漏帧，常驻内存不随录音长度线性增长。记录校准后的输入偏差。故障有明确受损区间，五份原素材可找回，拼接后重开一致 |
| T7 | 四对输出放不同幅度的脉冲，辅助输出单独发声，侧链并行。切换 0、128、8191、8192 帧延迟、旁路和重载 | 支持范围内确定性整数延迟路径补偿后相差 0 帧。超限须报告或正确补偿。检查串音、重复增益与环路拒绝 |
| T8 | 用确定性乐器、可调延迟的效果器、滤波自动化和一条发送。记录处理负载及调用次数，原位渲染、撤销，再冻结、保存、重开、解冻并改一个音符 | 回填前后首音和尾音对齐，发送不重复。冻结时原插件停止处理。解冻后插件状态、路由、自动化可编辑，改音能听到并能再次导出 |
| T9 | 在整曲和副歌两段分别导出主混音、伴奏、鼓和人声，共 8 份。放入一个静音间隔超过 4 个处理周期的回声。重开后改一句人声，再导出受影响文件 | 文件清单、共同起点、首音、末次回声、采样率与通道数匹配。只对确定性线性路径做反相抵消，另测共享返回、非线性总线和随机插件。取消后恢复原静音与路由状态 |

## 本次核查与复现

> **2026-12-29 更新**　下方保留 12 月 16 日的原始复现记录。提交 `c2f55d288` 已修复 T1 的命令行退出码和 T9 的轨道名过滤问题。在本机运行 `python3 tests/project_cli.py build-release/lmms -v`，5 项全部通过。分轨测试使用两条带有斜杠或反斜杠的轨道和已知脉冲信号。此次未重跑下方教程工程，也未验证完整的 GUI 恢复流程。

2026-12-16，Debian 13、Qt 6.8.2。现有 `build-release/lmms` 报告 `e9d55f6`，与代码基线之间仅改动 `stability/full_build.sh`。以下只记录本次运行，未覆盖上述完整对标任务。

**T1 当时两条命令写入失败后仍返回成功。** 在仓库根目录使用一次性目录，下面的命令使用仓库中的空工程，原件不会被写入。

```bash
tmp=$(mktemp -d) || exit 1
mkdir -p "$tmp"/{home,config,cache,blocked.mmp,blocked.mmp.bak}
touch "$tmp"/{blocked.mmp,blocked.mmp.bak}/placeholder
(
    export HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache"
    export QT_QPA_PLATFORM=offscreen
    unset DISPLAY WAYLAND_DISPLAY
    app=(./build-release/lmms -c "$tmp/lmms.xml")
    "${app[@]}" upgrade tests/emptyproject.mmp "$tmp/ok.mmp"
    "${app[@]}" upgrade tests/emptyproject.mmp "$tmp/blocked.mmp"
    echo "upgrade status $?"
    "${app[@]}" makebundle tests/emptyproject.mmp "$tmp/copy.mmp"
    "${app[@]}" makebundle tests/emptyproject.mmp "$tmp/copy.mmp"
    echo "second makebundle status $?"
)
ls -l "$tmp"
```

- 正常对照生成 `ok.mmp` 和 `copy/copy.mmp`。冲突时 `blocked.mmp` 仍为目录，留下 `blocked.mmp.new`，`upgrade` 返回 0。第二次打包提示拒绝覆盖已有目录，`makebundle` 仍返回 0。
- [DataFile::writeFile](../src/core/DataFile.cpp) 检查了临时文件的 `commit()`，后续删除、备份和最终改名未核对结果。[main.cpp](../src/core/main.cpp) 两条命令也都忽略了 `writeFile` 返回值。两层需分开测。GUI 共享文件写入路径，此处未实测 GUI 保存失败。
- [测试入口](../tests/README) 的离屏 CTest 通过 87/87 个测试项，部分 Qt 子用例按环境跳过。Xvfb 首轮 4/5，`X11EditorWindowTest::resizeEchoesDoNotLoop` 在 `window.open` 失败。加 `-noreset` 后 5 项各连续通过 3 次，未确定首轮失败根因。`Lv2HostClientTest::uiSmoke` 未指定真实插件 URI，仍跳过。

**T9 当时轨道名含斜杠会导致分轨导出失败。** 使用 [音符力度教程](../data/projects/tutorials/editing_note_volumes.mmp) 和上面创建的临时目录。教程引用 `samples/shapes/smooth_inv_saw.ogg`。在仓库根目录启动时本次收到缺样本提示，切换到 `data` 并显式设置资源路径后不再出现。

```bash
root=$PWD
mkdir -p "$tmp/stems" "$tmp/named"
sed 's:name="Jupiter":name="Jupiter/Lead":g' \
    data/projects/tutorials/editing_note_volumes.mmp >"$tmp/named.mmp"
(
    export HOME="$tmp/home" XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache"
    export QT_QPA_PLATFORM=offscreen LMMS_DATA_DIR="$root/data" LMMS_PLUGIN_DIR="$root/build-release/plugins"
    unset DISPLAY WAYLAND_DISPLAY
    cd "$root/data" || exit 1
    app=("$root/build-release/lmms" -c "$tmp/lmms.xml")
    song="$root/data/projects/tutorials/editing_note_volumes.mmp"
    "${app[@]}" render "$song" -f wav -s 48000 -o "$tmp/song.wav"
    "${app[@]}" rendertracks "$song" -f wav -s 48000 -o "$tmp/stems"
    "${app[@]}" rendertracks "$tmp/named.mmp" -f wav -s 48000 -o "$tmp/named"
)
```

- 原工程整曲与 `1_Jupiter.wav` 均为 48000 Hz 双声道、741376 帧，第一个非零帧索引均为 257。两次 PCM 并非逐样本相同，原因未确定，本次只证实能发声和长度、起点相符。
- Qt 报正则表达式无效。修改后的副本尝试写入 `1_Jupiter/Lead.wav`，退出码 1，输出目录为空。检查 [FILENAME_FILTER](../include/Track.h) 和 [RenderManager::pathForTrack](../src/core/RenderManager.cpp)。修复验收还应覆盖重名、空名和清理后重名，保证每个目标都在指定目录内。

## 参考实现的取舍

| 实现快照 | 适合借鉴的部分 | LMMS 的约束 |
|---|---|---|
| [Audacity b07d114150](https://github.com/audacity/audacity/blob/b07d114150d44bc9bb8f61923ba0ff370ec12b93/au3/libraries/au3-project-file-io/ProjectFileIO.cpp#L1947) | 自动恢复记录独立写入并检查结果 | 先确保现有 .mmp/.mmpz 和工程包失败可恢复，保留旧工程读取能力 |
| [Qtractor 346a2bcdb0](https://github.com/rncbc/qtractor/blob/346a2bcdb0249069b7e7e340385526c9564f2214/src/qtractorTimeScale.cpp#L763) | 分别定位区间两端的时间节点，再求帧差 | 保留 tick 编辑语义，在跳转、循环和导出共用转换规则 |
| [Ardour 9258eb8711 录音](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/disk_writer.cc#L1009) 与 [导出](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/export_graph_builder.cc#L261) | 环形缓冲分块写盘，导出前按通道计算对齐 | 音频线程不等待文件 I/O。分轨需保留听得见的路由依赖 |
| [Carla 97a9e0740b](https://github.com/falkTX/Carla/blob/97a9e0740baf6df2df942495c02532a624c44682/source/backend/plugin/CarlaPluginBridge.cpp#L1829) | 区分实时抢锁失败与离线处理 | LMMS 实时端继续提交当前块、取已完成的前序块，不能同步等待宿主 |
| [Zrythm 9997895e4d](https://github.com/zrythm/zrythm/blob/9997895e4d5acf551e7b29d17cec6e893f5156aa/src/structure/scenes/clip_playback_service.cpp) | 场景把启动与停止交给轨道量化调度 | 先定义回到编排时的音符与状态归属。仅比较设计，保留各项目许可边界 |
