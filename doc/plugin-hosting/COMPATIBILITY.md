# Plugin hosting compatibility

Snapshot 2026-12-30 · `develop` working tree based on `41bc227b9` · [Host documentation](README.md) · [Open work](ROADMAP.md)

This describes code paths in a Linux build with all four hosts enabled. A cell describes what the adapter or
wrapper implements. Hardware, third-party bundles and other platforms need their own results. The
[real-plugin audit](../../stability/PLUGIN-AUDIT.md) records older builds. See the
[workflow checks](../daw-benchmarks.md) for the scope of the latest run.

## Format matrix

| Area | [VST2](formats/vst2.md) | [VST3](formats/vst3.md) | [LV2](formats/lv2.md) | [CLAP](formats/clap.md) |
|---|---|---|---|---|
| Linux default | `lmms-vst2-host` | `lmms-vst3-host` | `lmms-lv2-host` | `lmms-clap-host` |
| Explicit in-process mode | Unavailable | Supported | Supported | Supported |
| Discovery | Child probe, cached list | Scanner process, bundle and class queries | lilv metadata | Recursive search and scanner process |
| Editors | Native Linux separate X11 window | X11 parent on xcb or floating XWayland | Separate X11 UI via suil | X11 parent or plugin-owned floating UI |
| Host panel | Instrument, legacy effect dialog | Instrument and effect | Instrument and effect via LV2 views | Instrument and effect |
| Position and meter | Shared VST sync block snapshot | Process context from block snapshot | `time:Position` on declared ports, local and isolated | Transport event from block snapshot |
| Loop range | Shared VST sync block snapshot | Cycle active/valid from block snapshot | Not part of `time:Position` | Loop event fields from block snapshot |
| Offline signal | Process level 4 and offline snapshot | Offline setup from block snapshot | `lv2:freeWheeling` designated control port | `clap.render` when provided |
| Parameter timing | Sub-block changes | Sample-offset parameter queues | Block-rate control ports | Sample-offset events |
| Parameter grouping | Flat | Unit paths and selector | Flat in shared panel | Flat in shared panel, module path unused |
| Program changes | Host list and MIDI fallback | Program parameters and list refresh | MIDI forwarding | MIDI forwarding |
| Presets | .fxp / .fxb | .vstpreset | lilv presets by URI | LMMS .clapstate files |
| Extra instrument outputs | Pairs inferred from channel count | Declared buses | Pairs in port order | Declared audio ports |
| Effect sidechain | No dedicated input | Select receiving bus | Declared sidechain ports | Select receiving bus |
| Recovery | Crash report and reload | Watchdog, report and reload | Report and reload | Watchdog, report and reload |

## Isolation and realtime behavior

- [PluginHostPolicy](../../src/core/PluginHostPolicy.cpp) accepts `LMMS_PLUGIN_HOST_MODE=auto`,
  `isolated` or `in-process`. An explicit common mode takes precedence. Auto checks legacy overrides,
  then uses isolation where supported. VST2 always requires a helper. CLAP is Linux-only in
  [CMake](../../CMakeLists.txt). VST3 and LV2 isolation are Linux paths. Platform build support and
  native editor support have separate requirements.
- Each isolated instance owns one process for DSP and its editor. A missing or failed helper causes a load
  error. Explicit `LMMS_VST3_HOST`, `LMMS_CLAP_HOST` and `LMMS_LV2_HOST` paths are strict.
  [PluginProcessSupervisor](../../src/core/PluginProcessSupervisor.cpp) manages process lifetime.
  [Crash reports](../../src/core/PluginCrashReport.cpp) identify the instance, stage and available exit
  details. Logs go under `plugin-crashes/` or `LMMS_PLUGIN_CRASH_DIR`. Reload can only restore available state.
- [RemotePlugin](../../src/core/RemotePlugin.cpp) collects previous VST2 results,
  [Lv2HostClient](../../src/core/lv2/Lv2HostClient.cpp) uses buffered slots, and
  [RemoteAudioPipeline](../../plugins/Vst3Base/RemoteAudioPipeline.h) polls completed VST3/CLAP work.
  Live processing skips unavailable results. Offline processing can wait for a due block with a deadline.
  A missed deadline for one block and a sustained host failure are separate conditions. In-process
  plugins can themselves block or allocate.
- [AudioEngine](../../src/core/AudioEngine.cpp) defaults to 512 device frames when no setting exists.
  The engine period is capped at 256 frames. Actual device timing depends on negotiation.
  [VST3/CLAP shared audio v5](../../plugins/Vst3Base/Vst3SharedAudio.h) supports up to 17 slots,
  four buses per direction and two channels per bus. Each slot has room for 128 MIDI events,
  64 parameter events and 128 feedback events. A shared MIDI event has 512 bytes for SysEx.
  Bursts can exceed capacity. Update helpers, plugin modules and the main executable together.
- On sample-rate or block-size changes VST3 and CLAP have remote reconfiguration paths. VST2 updates
  the sample rate and LV2 uses options or reloads. During playback the isolated LV2 state reply has
  a 250 ms budget per instance. Failure propagates to [Song::saveProjectFile](../../src/core/Song.cpp).
  The [file replacement and CLI errors](../daw-benchmarks.md) are a separate limitation.

## Transport and rendering

[Timeline](../../include/Timeline.h) exposes loop points. [Song](../../src/core/Song.cpp) freezes one
[PluginTransportInfo](../../include/PluginTransportInfo.h) snapshot per audio block before advancing the
timeline, and [currentTransportInfo](../../src/core/PluginTransport.cpp) returns it to all plugins in that
block. The snapshot carries project samples/quarters, tempo, meter, bar position, playing/offline state,
cycle range, `sampleOffset` and `continuousTimeSamples`. Continuous time advances across loop wraps, is not
reset by seeks and starts at zero when playback or export begins. [TempoMap](../../include/TempoMap.h) stores
piecewise tempo and meter segments; project positions integrate earlier segments. Projects without
`<tempomap>` load as one segment from their bpm/meter fields.

- [VstSyncController::setTransport](../../src/core/VstSyncController.cpp) publishes the snapshot to shared
  VST2 sync data; `audioMasterGetTime` exposes position, meter, cycle state/range and the offline process
  level. `startCycle`/`stopCycle` remain for export loop passes.
- [Vst3Host](../../plugins/Vst3Base/Vst3Host.cpp) fills project and continuous sample time and cycle-valid
  state from the snapshot. [ClapPluginHost](../../plugins/ClapBase/ClapPluginHost.cpp) sends the transport
  event at `sampleOffset`. Shared audio v5 carries the extra fields.
- [Lv2Proc](../../src/core/lv2/Lv2Proc.cpp) writes `time:Position` to declared ports in-process and in the
  isolated host with event timestamp `sampleOffset`; a designated
  [freeWheeling](https://lv2plug.in/ns/lv2core#freeWheeling) input receives 1 during offline rendering and
  0 otherwise. LV2 `time:Position` defines no standard loop-range fields.

[ProjectRenderer](../../src/core/ProjectRenderer.cpp) defaults to a 10-second tail budget,
overridable with `LMMS_EXPORT_TAIL_SECONDS`. Four consecutive periods below peak 1e-5 can stop the tail
early. [RenderManager](../../src/core/RenderManager.cpp) supports full mixes and sequential track renders
by muting other tracks. Separate bus stems, in-place bounce and reversible track freeze remain open.

## Routing and latency

[HostedInstrument::play](../../src/core/HostedInstrument.cpp) writes registered auxiliary buffers separately.
The selected output gain applies to that bus, other auxiliary buses retain unity gain.
[AudioBusHandle](../../src/core/AudioBusHandle.cpp) supplies them to the [mixer](../../src/core/Mixer.cpp).
Each auxiliary destination is stored with `multioutput`, `multioutput2` and subsequent attributes.

[HostedEffect](../../src/core/HostedEffect.cpp) can process several buses but copies **one selected**
auxiliary output into the chain's secondary buffer. The mixer channel owns a single sidechain source.
An effect can select which input bus receives that signal. Arbitrary pin mapping and independent sources
for two effects on one channel are unavailable. The mixer rejects routing cycles and aligns inputs,
auxiliary paths and sidechains within the [delay line](../../include/DelayLine.h) limit of 8191 frames.

## Automation, state and discovery

- [HostedPluginPanel](../../src/gui/HostedPluginPanel.cpp) provides filtering, automated-only display,
  bypass, routing, preset actions, A/B, default state, portability and reload where exposed by each wrapper.
  The old VST2 effect keeps its own controls. Scaling support depends on the editor. Fixed-size or
  uncooperative editors can remain at 1x.
- [HostedPluginModels](../../src/core/HostedPluginModels.cpp) and
  [Vst3ParameterModels](../../plugins/Vst3Base/Vst3ParameterModels.cpp) protect active automation and
  controller bindings from plugin feedback. MIDI Learn includes CC 0. VST3/CLAP gestures can create
  undo checkpoints. Song automation retains tick changes at frame offsets. Full Touch/Latch workflows
  remain open. CLAP's [parameter module field](../../src/3rdparty/clap/include/clap/ext/params.h) is
  available in the ABI but unused in `refreshParameters()`.
- Hosted instruments accept notes, controllers, pitch bend, aftertouch, programs and SysEx subject to
  adapter and payload limits. [Lv2Instrument](../../plugins/Lv2Instrument/Lv2Instrument.cpp) routes MIDI
  output events. This does not establish general plugin-generated MIDI routing for all instruments or effects.
- A/B snapshots are session-local. Shift-click stores a slot and click recalls it. Default state is separate
  from saved project state. VST2/VST3 track custom preset selection via `custompreset`. LV2 uses
  `preseturi` with the older index as fallback. CLAP [state files](../../plugins/ClapBase/ClapPresetFile.h)
  use LMMS's own container. File-backed preset management differs from lilv preset selection.
  Portability checks look for paths in opaque bytes and cannot enumerate every external dependency.
- [Scan manager](../../src/gui/PluginScanManagerDialog.cpp) shows cached entries and failure information,
  supports disabling entries and clearing caches. VST2/VST3/CLAP have cancellable background discovery.
  LV2 uses lilv. The [catalog](../../src/core/PluginCatalog.cpp) tracks favorites and recent choices.
  [CLAP discovery](../../src/core/ClapScan.cpp) skips discovery if the scanner is missing.

For test coverage see [the host acceptance plan](ROADMAP.md) and [test instructions](../../tests/README).
For the earlier per-feature notes and adapter comparisons, run
`git show ad8742243:doc/plugin-hosting/COMPATIBILITY.md` from this repository.
