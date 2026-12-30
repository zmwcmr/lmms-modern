# 音乐制作工作流验收

[项目路线图](roadmap.md)中的 T1–T9 使用以下用例。商业软件手册只用于对照功能，尚未在相同工程上比较性能。

## 测试用例

| 用例 | 最小实验 | 核对结果 |
|---|---|---|
| T1 恢复 | 用同名目录阻止写入。打包同名但内容不同的采样，移走原件，卸载并重装测试插件 | [命令行](../tests/project_cli.py)返回错误时原件不变。能恢复最近的自动保存，素材与音色正确 |
| T2 同步 | 48 kHz，前四小节 4/4 拍、120 BPM，第五小节起 7/8 拍、90 BPM，均以四分音符计速。循环第五、六小节并中途跳转 | 第五、七小节分别从第 384000、608000 帧开始。循环长度为 224000 帧，累计帧数持续增加。另测 44.1 kHz 取整 |
| T3 隔离 | 两轨播放已知脉冲。播放和保存时分别让一个插件超时一次、持续卡死或崩溃。测试 44.1/48 kHz、128/256/512 帧和 8 小时多实例运行 | 与同负载正常播放相比，其他轨道不额外丢帧。记录设备实际缓冲区、欠载次数、恢复时间和重启次数 |
| T4 编曲 | 编写八小节鼓、贝斯和和弦。更换音色，修改两轨音符，写入并撤销滤波自动化 | 重开后核对轨道、音符和曲线。记录试听耗时、焦点切换和误操作次数 |
| T5 剪辑 | 48 kHz、120 BPM、两小节 4/4 拍，每拍一个脉冲。第三拍切开再拼回。另将第三拍从第 48000 帧移到第 49200 帧，两端固定 | 直接拼回时 PCM 不变。移动后偏移 25 ms，接缝无杂音。源文件不变，撤销并重开后波形和边界正确 |
| T6 录音 | 单路录 30 秒后重开。双路以 48 kHz 录一小时，模拟写盘阻塞和空间不足。循环录五遍，选三段拼接 | 正常录音无漏帧，内存不随时长线性增长。故障时标明受损区间。保留五份原始录音和两处交叉淡化 |
| T7 路由 | 四对输出分别播放不同幅度的脉冲，测试辅助输出和侧链。切换 0、128、8191、8192 帧延迟、旁路和重载 | 范围内的整数延迟补偿误差为 0 帧，超限时提示或正确补偿。无串音、重复增益或反馈环路 |
| T8 冻结 | 用输出可复现的乐器、可调延迟效果器、滤波自动化和一路发送。原位渲染后撤销，再冻结、保存、重开并解冻 | 首音和尾音对齐，发送不重复。冻结期间插件停止处理，解冻后音符、路由和自动化可编辑 |
| T9 导出 | 整曲和副歌各导出主混音、伴奏、鼓和人声。加入间隔超过四个处理周期的回声。修改人声后重新导出 | 核对八份文件的起点、尾音、采样率和声道。取消后恢复静音和路由。仅对输出可复现的线性信号做反相抵消测试 |

## 复测方法

在同一台机器上使用相同的素材、插件版本、采样率和实际缓冲区大小。分别记录首次启动和已有缓存时的耗时、操作次数、帧偏差、丢失的修改、CPU 和内存峰值。跳过或未测的项目单列。

在仓库根目录执行保存与导出的基础回归测试。真实设备和界面操作需另测。

```bash
QT_QPA_PLATFORM=offscreen ctest --test-dir build-release/tests \
    -R 'ProjectSaveTest|ProjectCliTest|RenderTracksTest|TempoMapTest|PluginTransportTest' --output-on-failure
```

## 参考资料

- T1　[收集工程素材](https://help.ableton.com/hc/en-us/articles/209775645-Collect-All-and-Save) · [找回缺失媒体](https://help.ableton.com/hc/en-us/articles/209070829-Missing-media-files)
- T2　[音乐与绝对时间基准](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/editing_tempo_and_signature/editing_tempo_track_time_base_c.html)
- T3　[按实例隔离](https://www.bitwig.com/userguide/latest/vst_plug-in_handling_and_options/)
- T4　[参考音符与跨轨编辑](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/pianoroll_menu.htm) · [浏览与筛选](https://www.ableton.com/en/live-manual/12/working-with-the-browser/) · [自动化模式](https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/automation/automation_automation_modes_c.html)
- T5　[Warp 标记](https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping/)
- T6　[多遍录音](https://www.ableton.com/en/live-manual/12/comping/) · [录音文件夹与选段拼接](https://support.apple.com/guide/logicpro/comping-overview-lgcp317d758e/10.7/mac/11.0)
- T7　[REAPER 用户指南](https://www.reaper.fm/userguide.php) · [Ardour 延迟处理](https://github.com/Ardour/ardour/blob/9258eb871101d4ad06f636380d2c50dbfee3693f/libs/ardour/route.cc#L4767)
- T8　[提交、冻结与渲染](https://apps.avid.com/ProToolsHelp/version2025.12/enu/Content/Pro%20Tools%20Reference%20Guide/Part8_Processing/Committing__Freezing__and_Bouncing_Track.htm) · [轨道冻结](https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Track_Freeze.htm)
- T9　[REAPER 7.86c](https://www.reaper.fm/userguide.php) · [区间渲染矩阵（另见 7.26c）](https://dlz.reaper.fm/userguide/ReaperUserGuide726c.pdf#page=409) · [批量混缩](https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/export_audio_mixdown/export_audio_mixdown_exporting_multiple_files_using_job_queues_t.html)
