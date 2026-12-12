# Plugin hosting

Everything about hosting third-party plugins (VST2, VST3, LV2 and CLAP) in
LMMS lives under this directory.

| Document | Content |
|---|---|
| [`ROADMAP.md`](ROADMAP.md) | Phased plan towards Carla/Ardour parity and beyond, including CLAP |
| [`COMPATIBILITY.md`](COMPATIBILITY.md) | Current capabilities and gaps, with code references |
| [`formats/vst2.md`](formats/vst2.md) | VST2 (Vestige) hosting |
| [`formats/vst3.md`](formats/vst3.md) | VST3 hosting |
| [`formats/lv2.md`](formats/lv2.md) | LV2 plugin UIs |
| [`formats/clap.md`](formats/clap.md) | CLAP hosting, extensions and acceptance checklist |
| [`design/host-framework.md`](design/host-framework.md) | Shared host framework and bus routing design |
| [`design/lv2-isolation.md`](design/lv2-isolation.md) | Isolated LV2 host process design |

## Scope of this branch

This branch (`feature/plugin-improvements`) only carries plugin hosting work and
its documentation. UI/theme documents belong to `feature/ui-ux-improvements`,
and test/audit infrastructure lives with the testing effort.

## Explicit non-goals

- Windows and macOS specific behaviour (builds, packaging, editor hosting on
  those platforms).
- Bridging Windows plugins through Wine on Linux (yabridge-style). VST2
  `.dll` files are therefore unsupported outside a native Windows build.

## Where the code lives

| Area | Path |
|---|---|
| Shared host interface | `include/PluginHost.h`, `src/core/HostedPluginModels.cpp` |
| VST2 | `plugins/VstBase`, `plugins/Vst2Instrument`, `plugins/Vestige` |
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
