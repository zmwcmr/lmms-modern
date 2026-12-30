# Plugin hosting roadmap

Snapshot 2026-12-30 · `develop` working tree based on `41bc227b9` · [Current compatibility](COMPATIBILITY.md) · [Project priorities](../roadmap.md)

Use the [workflow tests](../daw-benchmarks.md) to decide what to ship. A–I identify areas of work.
A working adapter, a real plugin passing a test and a producer finishing a project are different claims.

## Next work in order

| Order | Scope | Acceptance |
|---|---|---|
| 1 | **E4 / F5** Save and recovery, T1 and T3 | Save with a busy or failed child and with a failed file replacement. Report failure, preserve the last good project, retain recoverable plugin state, and keep unrelated tracks running. Include missing plugins on reopen and reinstall. |
| 2 | **A** Transport verification, T2 | Verify the block-start snapshot with real VST3 and CLAP plugins across loop wraps, seeks, tempo/meter changes and offline render. Check payload limits, hanging notes and plugin-originated MIDI. |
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
| A · Transport and events | Block-start snapshot shared by VST2/VST3/CLAP and local/isolated LV2; VST2 time, VST3 process context, LV2 `time:Position` and `freeWheeling` control, CLAP transport event; SysEx input; program feedback | Verify VST3/CLAP transport with real plugins; check jumps, hanging notes and plugin-originated MIDI by format. |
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
- **Timing and routing** — `PluginTransportTest`, `TempoMapTest`, `Vst2TransportTest`, `SongAutomationTest`,
  `Vst3AutomationTest`, `HostedPluginModelsTest`, `HostedInstrumentTest`, `HostedEffectTest`,
  `MixerSidechainTest`, `AudioBusHandleTest` and `Vst3RemoteBusTest`.
- **Interface and discovery** — `HostedPluginPanelTest`, `PluginScanManagerDialogTest`, `PluginScanNotifierTest`,
  `ClapScanTest` and X11 tests on a display. Add [real-plugin probes](../../tests/stress/plugins/README.md)
  and [soak runs](../../tests/stress/soak/README.md) where required.

Hosting work lands on `develop`. Update this page and [COMPATIBILITY.md](COMPATIBILITY.md) together.
Keep platform-specific evidence separate. Native Windows/macOS editors and additional Wine coverage are
project-level decisions. Existing VST2 bridge options are described in [the VST2 guide](formats/vst2.md).

## History

Dated implementation logs were removed to keep this page focused on current work. Earlier records are
available through `git log -- doc/plugin-hosting/ROADMAP.md`.
