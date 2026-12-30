# VST3 plugin hosting

LMMS can host native VST3 instruments and effects through the optional
`Vst3Base`, `Vst3Instrument` and `Vst3Effect` plugins. The existing VST2 /
VeSTige path is unchanged.

## Build

Follow the [build instructions](../../../INSTALL.txt). `WANT_VST3` defaults to ON.
Disable it with `-DWANT_VST3=OFF`. An enabled Linux build installs these components.

- `libvst3base.so` / `vst3base` – shared host code and the plugin browser
  feature,
- `lmms-vst3-scanner` – crash-isolated metadata scanner,
- `lmms-vst3-host` – isolated DSP and editor host,
- `vst3instrument` and `vst3effect` – the LMMS plugins.

No Steinberg SDK is required. The host ABI is the ISC-licensed
[Travesty](https://github.com/DISTRHO/DPF) C interface, vendored under
`plugins/Vst3Base/travesty/`.

## Finding plugins

`Vst3List` scans these locations:

1. every directory in `VST3_PATH` (colon separated),
2. `~/.vst3`,
3. `/usr/local/lib/vst3` and `/usr/local/lib64/vst3`,
4. `/usr/lib/vst3` and `/usr/lib64/vst3`,
5. the platform VST3 directories on Windows and macOS.

The result is cached in `~/.cache/lmms/vst3-list.json`. A bundle is rescanned
only when its module binary changes. Broken or hanging bundles are cached as
errors and do not stop the rest of the scan. **Rescan plugins** in the
instrument browser and **Rescan** in the Add effect dialog clear the visible
list and scan again.

Scanning runs in `lmms-vst3-scanner`, one child process per bundle, with a
60 second timeout. A crashing bundle therefore cannot crash LMMS.

## Instruments and effects

The instrument browser shows a **VST3** tree with every scanned instrument
class. The effect dialog shows the same tree for effects. One bundle can
contain several classes; each class is listed separately.

The wrappers expose:

- stereo audio through the main bus,
- MIDI note on/off, CC, pitch bend, channel pressure, poly pressure and
  program change,
- one LMMS `FloatModel` per automatable parameter,
- program and unit selection from `IUnitInfo`,
- component/controller state in the project file.

The mixer channel supplies one sidechain source. The effect can select its
receiving bus. The shared transport carries up to four buses per direction
with two channels each. Instruments can route several auxiliary buses to
separate mixer channels. Effects return one selected auxiliary output.
See [routing and latency](../COMPATIBILITY.md#routing-and-latency).

The instrument and effect views share `HostedPluginPanel`. It includes
searchable parameters, collapsible unit groups, presets, A/B, bypass and
routing. Component and controller state are saved with the project.

## Editors

The original plugin editor is available from **Show GUI** in the
instrument view and the effect dialog. The button is a checkable toggle near
the top of the view; closing the editor window resets it. It is enabled
whenever any editor backend is usable, not only when the Qt platform itself is
`xcb`.

- On `xcb`, the editor is embedded in a native X11 child window.
- On Wayland, LMMS creates a floating X11 window through XWayland. The window
  is mapped and synchronized before the editor host attaches to it.
- If neither xcb nor XWayland is available, the button stays disabled and
  explains that an X11 or XWayland display is required.
- In the default Linux configuration, `lmms-vst3-host` creates the editor
  for the same instance that processes audio. An editor crash can interrupt
  that instance's audio. The client reports the failure to LMMS.
- Keyboard and scroll input are handled by the native plugin window.
- `IRunLoop` file descriptors and timers are supported (`QSocketNotifier` and
  `QTimer`).

## Out-of-process DSP

On Linux, [Vst3RemoteHostClient](../../../plugins/Vst3Base/Vst3RemoteHostClient.cpp)
sends audio, MIDI, transport and parameter events through shared memory.
Transport follows the block-start snapshot: the process context carries
project and continuous sample time, tempo, meter, bar position, active loop
range and offline state (shared audio v5).
[RemoteAudioPipeline](../../../plugins/Vst3Base/RemoteAudioPipeline.h) collects
earlier results without blocking live playback. An offline job can wait up
to five seconds for due work. The watchdog can restart a failed host using
cached state. Window and state commands use the control channel.

Environment switches:

```sh
LMMS_PLUGIN_HOST_MODE=in-process  # shared override where supported
LMMS_VST3_REMOTE_DSP=0     # legacy: force the in-process DSP path
LMMS_VST3_REMOTE_RESTART=0 # disable automatic host restart
LMMS_VST3_EDITOR_LOCAL=1   # legacy: use the in-process host/editor
LMMS_VST3_HOST=/path       # strict override for lmms-vst3-host
LMMS_VST3_SCANNER=/path
```

Isolation is the default and a missing or failing `lmms-vst3-host` is
reported instead of silently falling back to the in-process path. The
in-process `Vst3Host` remains available only when explicitly selected (or on
a platform without helper isolation).

## Diagnostics

The scanner and test tools run without the LMMS GUI. In a development build,
look in `build-release/plugins/`. The test tools require `BUILD_TESTING=ON`.

```sh
# list plugins using the cache
lmms-vst3-scanner --list

# scan one bundle
lmms-vst3-scanner --json /usr/lib/vst3/Foo.vst3

# set class_id to a class ID from the scanner output before rendering
: "${class_id:?Set class_id first}"
# render a short note through the in-process host
vst3-host-test /usr/lib/vst3/Foo.vst3 "$class_id"

# render through the shared-memory host
vst3-remote-host-test /usr/lib/vst3/Foo.vst3 "$class_id"
```

`vst3-remote-host-test <bundle.vst3> <class-id> --crash` kills the DSP host and checks that the
watchdog brings audio back.

The automated VST3 tests use the fake module and need no installed plugin:

```sh
ctest --test-dir build-release/tests -R 'vst3-.*-fake|Vst3' --output-on-failure
```

`Vst3ProjectTest` saves an instrument with component/controller state to a
real `.mmp` and verifies the state after reloading the project.

## Limitations

- Native Wayland embedding is not implemented; editors are floating XWayland
  windows.
- The shared audio transport cannot carry arbitrary channel layouts.
- Note expression and advanced MIDI 2.0 are not implemented.
- 32-bit VST3 on Linux is not supported.
- Plugins that reject the host state stream may not restore all of their
  state; LMMS still stores the component/controller streams it receives.
- The out-of-process DSP host is Linux-only. Editor support uses X11.
  Windows and macOS use the in-process DSP path and have no native editor yet.

## File map

- `plugins/Vst3Base/Vst3Module.*` – bundle loading
- `plugins/Vst3Base/Vst3Scanner.*` – metadata extraction
- `plugins/Vst3Base/Vst3List.*` – scan cache
- `plugins/Vst3Base/Vst3Host.*` – in-process host and host interface
- `plugins/Vst3Base/Vst3ParameterModels.*` – LMMS automation bridge
- `plugins/Vst3Base/Vst3RemoteHostClient.*` – DSP IPC client
- `plugins/Vst3Base/scanner/` – `lmms-vst3-scanner`
- `plugins/Vst3Base/dsp-host/` – `lmms-vst3-host`
- `plugins/Vst3Instrument/`, `plugins/Vst3Effect/` – LMMS plugins
