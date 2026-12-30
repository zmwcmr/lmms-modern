# 插件宿主

[兼容性与限制](COMPATIBILITY.md) · [待办与验收](ROADMAP.md) · [架构说明](design/history.md)

| 格式与使用说明 | 主要代码目录 |
|---|---|
| [VST2 与 Wine](formats/vst2.md) | `plugins/VstBase`、`Vst2Instrument`、`VstEffect`、`Vestige` |
| [VST3](formats/vst3.md) | `plugins/Vst3Base`、`Vst3Instrument`、`Vst3Effect` |
| [LV2](formats/lv2.md) | `src/core/lv2`、`plugins/Lv2Host`、`Lv2Instrument`、`Lv2Effect` |
| [CLAP](formats/clap.md) | `plugins/ClapBase`、`ClapInstrument`、`ClapEffect` |

共用代码见[宿主接口](../../include/PluginHost.h)、[参数模型](../../src/core/HostedPluginModels.cpp)、[控制面板](../../src/gui/HostedPluginPanel.cpp)和[扫描缓存](../../src/core/PluginScanCache.cpp)。
