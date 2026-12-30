# 插件兼容性

适用于 Linux 上启用全部四种格式的构建（2026-12-30）。具体插件需[单独测试](../../tests/stress/plugins/README.md)。

| 功能 | [VST2](formats/vst2.md) | [VST3](formats/vst3.md) | [LV2](formats/lv2.md) | [CLAP](formats/clap.md) |
|---|---|---|---|---|
| 主进程内运行 | 不支持 | 可选 | 可选 | 可选 |
| 扫描 | 子进程探测 | 按插件包和类扫描 | lilv | 递归搜索，子进程扫描 |
| 编辑器 | 原生插件用独立 X11 窗口 | X11 嵌入或 XWayland 浮窗 | suil 独立 X11 窗口 | X11 或插件自带浮窗 |
| 播放位置 | VST 同步区 | 处理上下文 | `time:Position`，无标准循环范围 | 播放同步事件 |
| 离线标志 | 处理级别 4 | 离线处理模式 | `lv2:freeWheeling` | 可选 `clap.render` |
| 参数生效时间 | 子块 | 指定采样帧 | 下一处理块 | 指定采样帧 |
| 预设 | .fxp / .fxb | .vstpreset | lilv 预设 URI | LMMS 的 .clapstate |
| 乐器输出 | 声道依次配对 | 声明的总线 | 端口依次配对 | 声明的音频端口 |
| 效果器侧链 | 无专用输入 | 可选接收总线 | 声明的侧链端口 | 可选接收总线 |

## 进程与故障恢复

[宿主策略](../../src/core/PluginHostPolicy.cpp)读取 `LMMS_PLUGIN_HOST_MODE`。默认 `auto` 先检查旧版设置，通常为每个实例启动一个 `lmms-<格式>-host` 子进程，同时运行编辑器和音频处理。显式设置 `isolated` 或 `in-process` 优先。VST2 始终使用子进程。CLAP 仅支持 Linux，VST3 和 LV2 的进程隔离也仅适用于 Linux。

辅助程序缺失或启动失败会报错。实时播放跳过未按时返回的结果，离线渲染可以限时等待。[崩溃报告](../../src/core/PluginCrashReport.cpp)写入 `plugin-crashes/` 或 `LMMS_PLUGIN_CRASH_DIR`。VST3 和 CLAP 可自动重启，未保存的修改可能丢失。播放时每个隔离 LV2 实例最多有 250 ms 返回保存状态，超时会导致工程保存失败。

## 播放同步与导出

[Song](../../src/core/Song.cpp) 在每个音频块开始时记录位置、速度、拍号、循环范围、块内偏移和播放状态，供各插件共用。[速度图](../../include/TempoMap.h)按区段换算工程位置，旧工程沿用原速度和拍号。连续帧计数在播放或导出开始时归零，跳转和循环时继续累加。

[导出器](../../src/core/ProjectRenderer.cpp)默认最多保留 10 秒尾音，连续四个处理周期峰值低于 `1e-5` 时可提前结束。逐轨导出会静音其他轨道，需检查侧链触发信号。

## 路由与延迟

[乐器](../../src/core/HostedInstrument.cpp)的辅助输出可分别送到混音通道，增益只作用于选中的总线。[效果器](../../src/core/HostedEffect.cpp)仅返回一路选中的辅助输出。同一混音通道的效果器共享一个侧链源。[混音器](../../src/core/Mixer.cpp)拒绝环路，单条延迟线最多补偿 8191 帧。

[VST3 与 CLAP 共享内存协议](../../plugins/Vst3Base/Vst3SharedAudio.h)第 5 版最多有 17 个槽位，每个方向最多 4 条双声道总线。每槽可容纳 128 个 MIDI 事件、64 个参数事件和 128 个反馈事件，单个 SysEx 最多 512 字节。密集事件可能超限。

## 参数与状态

[插件面板](../../src/gui/HostedPluginPanel.cpp)按格式提供参数搜索、自动化筛选、旁路、路由和预设。按住 Shift 单击 A/B 保存快照，单击恢复，仅本次会话有效。默认状态与工程状态分开保存。路径检查无法识别插件内部的所有外部资源。

VST3 支持参数分组。VST3 和 CLAP 可按操作手势记录撤销点。LV2 乐器可转发 MIDI 输出，其他格式的输出能力需分别确认。扫描失败记录和缓存可在[扫描管理器](../../src/gui/PluginScanManagerDialog.cpp)中查看和清理。
