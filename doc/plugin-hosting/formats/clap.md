# CLAP plugin hosting

LMMS hosts CLAP instruments and effects through the optional
`ClapInstrument` and `ClapEffect` plugins. DSP and the editor can
run in LMMS or in the isolated `lmms-clap-host` process.

## Build

Use the [build instructions](../../../INSTALL.txt). `WANT_CLAP` defaults to ON
on Linux. Other platforms disable the target. The instrument and effect
modules compile their shared sources from `plugins/ClapBase`.

The build produces the following targets.

- `lmms-clap-host` – out-of-process DSP and editor host,
- `lmms-clap-scanner` – isolated bundle scanner,
- `clapinstrument` and `clapeffect` – the LMMS plugins.

`lmms-clap-host` and `lmms-clap-scanner` are helper executables installed in
the plugin directory next to the plugin modules and the
`lmms-vst2-host`/`lmms-vst3-host`/`lmms-lv2-host` helpers (in the build tree
that is `plugins/`). The LMMS plugin modules stay
`libclapinstrument.so` / `libclapeffect.so`. Isolation is the default and a
missing or failing helper produces a load error. Use `LMMS_CLAP_INPROCESS=1` or the shared
`LMMS_PLUGIN_HOST_MODE=in-process` to opt into the in-process path explicitly.

The CLAP 1.2.2 headers are vendored under `src/3rdparty/clap/include`; no
external SDK is required. Qt 6 is the default toolkit.

## Finding plugins

`ClapScan` looks in:

1. every directory in `CLAP_PATH` (colon separated),
2. `~/.clap`,
3. `/usr/lib/clap`,
4. `/usr/local/lib/clap`.

The result is cached in `~/.cache/lmms/plugin-scan-clap.json`. The plugin
browser's **Scan manager** can scan, disable, clear and re-scan CLAP entries;
the Add effect dialog has a **CLAP** category.

[ClapScan](../../../src/core/ClapScan.cpp) searches subdirectories and invokes
`lmms-clap-scanner` for each candidate. A missing scanner skips discovery.
The scanner loads the bundle and enumerates its classes.

## Instruments and effects

`clapinstrument` accepts note events, CC, pitch bend, aftertouch, program
changes and SysEx subject to the selected input dialect. It can send
several output buses to the mixer. `clapeffect` can select a receiving
sidechain bus and one extra output with 0–4x gain. The shared audio
transport supports up to four buses per direction.

Both expose automatable parameters through `FloatModel`, display plugin
values through `value_to_text` and use gestures for undo checkpoints.
The project can store plugin state in `hoststate` and `hoststate2`.

Both wrappers use `HostedPluginPanel` for routing, A/B, portability, defaults,
reload and bypass. They can browse, save and load LMMS `.clapstate` files
containing the plugin ID and state. This is separate from CLAP preset discovery.

The [CLAP parameter ABI](../../../src/3rdparty/clap/include/clap/ext/params.h)
includes a module path. `ClapPluginHost::refreshParameters` currently leaves
the shared grouping field empty.

## Editors

`clap.gui` editors use the shared `X11EditorWindow`:

- in-process: `ClapX11Editor`,
- isolated: the window is created inside `lmms-clap-host`.

The host implements `clap.timer-support` and `clap.posix-fd-support`. This is
required by JUCE-based plugins (Dexed, OB-Xf), which dispatch their toolkit
messages from `on_timer`, and by ARIA-based plugins (sforzando), which process
their X11 connection from `on_fd`. Without both extensions the editor stays
black or its child window never maps.

The editor window is created hidden. `clap.gui.set_scale()` receives the
interface scale right after `create()`, the window is sized from `get_size()`
before `clap.gui.show()` so the first frame uses the final size, and
non-resizable plugins get a fixed-size hint. Closing via LMMS, the window
manager or the plugin (`clap_host_gui.closed`) is handled. Plugins that only
support floating use the plugin's own window; no empty container is created.
Raise/activate for those windows is best-effort.

## Out-of-process DSP

The default path runs DSP and the editor in `lmms-clap-host`:

- audio, MIDI, parameter events and parameter feedback travel through the
  `vst3::SharedAudio` block,
- the buffered pipeline polls completed work without waiting during playback,
- state, editor commands and display strings use a `QLocalSocket` control
  channel,
- `clap_host_state.mark_dirty` and `clap_host_params.rescan` are forwarded to
  the client,
- a late block can be skipped immediately, independently of the watchdog interval,
- a watchdog restarts a crashed host and restores the cached state and
  current parameter values,
- `start_processing()` is deferred to the first `process()` so plugins that
  validate the calling thread (Surge XT) see the audio thread.

Environment switches:

```sh
LMMS_PLUGIN_HOST_MODE=in-process  # shared override where supported
LMMS_CLAP_INPROCESS=1             # legacy: force the in-process DSP/editor path
LMMS_CLAP_HOST=/path              # strict override for lmms-clap-host
LMMS_CLAP_REMOTE_RESTART=0        # disable the watchdog
CLAP_PATH=/path:/path             # extra bundle directories for scanning
```

A missing or failing `lmms-clap-host` is reported and not replaced by an
in-process load. The host is Linux/X11 only.

## Transport and rendering

`ClapPluginHost::setTransport()` feeds both `clap_process.transport` and a
`CLAP_EVENT_TRANSPORT` input event with tempo, time signature, beats and
seconds positions, bar start/number and playing state. The adapter accepts
loop bounds, but [currentTransportInfo](../../../src/core/PluginTransport.cpp)
does not populate them from the song. When the
transport's `offline` flag changes, the host switches
`clap_plugin_render::set()` between `CLAP_RENDER_REALTIME` and
`CLAP_RENDER_OFFLINE` on the main thread.

## Host extensions

Implemented: `clap.params`, `clap.timer-support`, `clap.posix-fd-support`,
`clap.gui`, `clap.state`, `clap.latency`, `clap.log` and
`clap.thread-check`.

Plugin extensions used: `audio-ports`, `note-ports` (input dialects), `params`, `state`, `gui`, `latency`,
`tail`, `render`, `timer-support` and `posix-fd-support`.

Not implemented: `preset-discovery`, `preset-load`, `track-info`,
`voice-info`, `thread-pool`, `context-menu` and `undo`.

## Acceptance checklist

Reviewed 2026-12-16. The plugin checks below are historical observations.
Loop propagation, H6 real routing and H7 validation remain open.

| Area | Check | Status |
|---|---|---|
| Build | `WANT_CLAP=ON`, full build, `lmms-clap-host` installed | done |
| Instruments | Dexed, OB-Xf, sforzando load and process | done |
| Editors | open/close/reopen, resize, WM close, both host modes | done |
| Parameters | panel edits reach plugin; plugin feedback updates models | done |
| Automation | model automation, gestures create undo checkpoints | done |
| Display values | `value_to_text` in instrument and effect panels | done |
| State | project save/reload, A/B, Default, Portability | done |
| Rescan | `clap_host_params.rescan` rebuilds models/panels | done |
| Effects | params, A/B, Portability, sidechain, extra output | UI + unit tested |
| Transport | tempo/time signature/position/offline | implemented |
| Loop range | Song loop and cycle fields reaching the plugin | **pending** |
| Multi-output audio | real multi-output CLAP effect routed to mixer | **pending** |
| Plugin matrix | Surge XT, Odin2, ChowMultiTool | done |
| Plugin matrix | Vital and other open-source CLAP plugins | **pending** |
| Long run | crash/restart, many instances, automation soak | **pending** |

### Tested plugins

| Plugin | Type | Result |
|---|---|---|
| Dexed 1.1.0 | instrument | load, 182 params, editor, state |
| OB-Xf 1.0.3 | instrument | load, editor, value text, feedback |
| sforzando (ARIA) | instrument | load, editor via `posix-fd-support` |
| Surge XT 1.9 | instrument + effect | scan, 61 effect params, value text, editors |
| Odin2 4.1 | instrument | load, depth-32/ARGB editor |
| ChowMultiTool 1.1.0 | effect | load, 83 params, value text, editor |

### Automated tests

`tests/plugins/fake-clap` builds a small real CLAP bundle with one
instrument and one effect class. It exercises the same `dlopen` path as an
installed plugin and backs three ctest cases:

- `ClapScanTest` – bundle discovery, class metadata, `CLAP_PATH` and
  malformed files,
- `ClapPluginHostTest` – in-process loading, buses, parameters, display
  text, audio processing, latency/tail, state round-trip and the
  audio-thread `start_processing()` contract,
- `ClapRemoteHostClientTest` – the same flow through `lmms-clap-host`,
  including the state-load parameter refresh.

Run `ctest --test-dir build-release/tests -R Clap --output-on-failure` from
the repository root. See the [test guide](../../../tests/README) for the full suite.

To exercise a plugin manually:

1. Put the `.clap` bundle in `~/.clap` and run **Scan CLAP**.
2. Add the instrument/effect from the plugin browser or Add effect dialog.
3. Open **Show GUI**; move a knob in the plugin and check the LMMS parameter
   panel value updates.
4. Save and reload the project; check A/B and Portability.
5. For effects, select the extra output bus and connect the mixer channel's
   multi-output target.

## Limitations

- Floating-only editors use the plugin's own window; LMMS cannot
  raise/focus that window through the CLAP API.
- LMMS state files do not implement `clap.preset-discovery` or `preset-load`.
- Per-port pin mapping is not implemented (same as the generic C4 limitation).
- Native Wayland embedding is not implemented; editors use XWayland.
- MIDI output is not supported (same as VST3).

## Diagnostics

The host forwards plugin stderr; non-fatal X errors are ignored. With X11:

```sh
Xephyr :6 -screen 1600x1000x24 -ac -no-host-grab &
DISPLAY=:6 QT_QPA_PLATFORM=xcb LMMS_CLAP_INPROCESS=1 \
  LMMS_DATA_DIR=$PWD/data LMMS_PLUGIN_DIR=$PWD/build-release/plugins \
  ./build-release/lmms -c "$(mktemp -d)/lmmsrc.xml" song.mmp
```

`LMMS_CLAP_HOST` lets a test build of `lmms-clap-host` be used without
installing it.

## File map

- `plugins/ClapBase/ClapPluginHost.*` – in-process CLAP host and extensions
- `plugins/ClapBase/ClapRemoteHostClient.*` – out-of-process client
- `plugins/ClapBase/ClapX11Editor.*` – in-process X11 editor wrapper
- `plugins/ClapBase/clap-host/` – `lmms-clap-host`
- `plugins/ClapBase/clap-scanner/` – `lmms-clap-scanner`
- `plugins/ClapInstrument/` – instrument wrapper and panel
- `plugins/ClapEffect/` – effect wrapper and control dialog
- `src/core/ClapScan.cpp` – bundle discovery
- `src/gui/X11EditorWindow.cpp` – shared floating X11 window
- `plugins/Vst3Base/Vst3SharedAudio.h` – shared audio/feedback layout
