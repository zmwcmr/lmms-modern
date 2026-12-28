# Plugin hosting

Start with the [project roadmap](../roadmap.md) and [workflow checks](../daw-benchmarks.md).

| Document | Content |
|---|---|
| [`ROADMAP.md`](ROADMAP.md) | Open work, acceptance tests and dated implementation notes |
| [`COMPATIBILITY.md`](COMPATIBILITY.md) | Current capabilities and gaps, with code references |
| [`formats/vst2.md`](formats/vst2.md) | VST2 (Vestige) hosting |
| [`formats/vst3.md`](formats/vst3.md) | VST3 hosting |
| [`formats/lv2.md`](formats/lv2.md) | LV2 plugin UIs |
| [`formats/clap.md`](formats/clap.md) | CLAP hosting, extensions and acceptance checklist |
| [`design/host-framework.md`](design/host-framework.md) | Historical shared host framework proposal |
| [`design/lv2-isolation.md`](design/lv2-isolation.md) | LV2 isolation rationale and historical protocol design |

## Scope

Hosting changes land on `develop`. The documented baseline is Linux, with X11 or XWayland
for native plugin editors. Each isolated instance runs the editor and DSP together.
Build flags, platform support and installed helpers determine which formats can load.
Wine bridges for Windows VST2 plugins are optional build targets. Native Windows
and macOS editor behavior needs separate validation.

## Where the code lives

| Area | Path |
|---|---|
| Shared host interface | `include/PluginHost.h`, `src/core/HostedPluginModels.cpp` |
| VST2 | `plugins/VstBase`, `plugins/Vst2Instrument`, `plugins/VstEffect`, `plugins/Vestige` |
| VST3 | `plugins/Vst3Base`, `plugins/Vst3Instrument`, `plugins/Vst3Effect` |
| LV2 | `src/core/lv2`, `plugins/Lv2Instrument`, `plugins/Lv2Effect`, `plugins/Lv2Host` |
| CLAP | `plugins/ClapBase`, `plugins/ClapBase/clap-host`, `plugins/ClapInstrument`, `plugins/ClapEffect` |
| Editor windows | `src/gui/X11EditorWindow.cpp`, `plugins/Vst3Base/Vst3*Editor*`, `plugins/ClapBase/ClapX11Editor.cpp`, `src/gui/Lv2ProcView.cpp` |
| Scanning | `plugins/*/…Scanner*`, `src/core/ClapScan.cpp`, `src/core/PluginScanCache.cpp`, `src/core/PluginFactory.cpp` |

## Keeping this directory honest

`ROADMAP.md` and `COMPATIBILITY.md` carry a snapshot date. Update both in the
same change that closes a roadmap item, so the capability table never drifts
from the code. Anything that is only planned belongs in `ROADMAP.md`, not in
`COMPATIBILITY.md`.
