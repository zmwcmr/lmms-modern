# VST2 plugin hosting

LMMS hosts VST2 instruments and effects through the Vestige plugin family.
Native VST3 hosting is available through the separate VST3 plugins; see
[`vst3.md`](vst3.md).

## Where plugins are found

The plugin list is built lazily and cached in
`~/.cache/lmms/vst-list.json`. On Linux the following locations are scanned:

1. the directory configured in **Edit -> Settings -> Paths -> VST plugins
   directory** (defaults to `<lmms-config-dir>/vst`),
2. every directory listed in `VST_PATH` or `VST2_PATH` (colon separated),
3. `~/.vst`,
4. `~/.local/lib/vst`,
5. `/usr/local/lib/vst` and `/usr/local/lib64/vst`,
6. `/usr/lib/vst` and `/usr/lib64/vst`.

On Windows the configured directory and
`C:/Program Files/Steinberg/VstPlugins` are scanned. Linux also checks the Wine VST directory
when either Windows VST bridge is enabled.

The scan is incremental: a plugin is re-probed only when its modification time
or size changes. Files which are not loadable VST2 plugins are kept in the
cache as `invalid` and are not shown in the plugin browser. Deleting the cache
file forces a full re-scan on the next start; **Rescan VST plugins** in the
instrument browser and **Rescan** in the Add effect dialog do the same without
restarting LMMS.

## How plugins are loaded

Native Linux 64-bit ELF plugins are loaded by `lmms-vst2-host`, a separate
host process. Windows DLLs require the matching Wine bridge on Linux.
The Wine helpers are `lmms-vst2-host-wine32` (under `32/`) and
`lmms-vst2-host-wine64`. Windows uses `lmms-vst2-host.exe` (32-bit under
`32/`). Helper names follow the `lmms-<format>-host` convention and are
installed in the plugin directory next to the other hosts; there is no
in-process VST2 path or fallback.

Running the plugin out of process means a crashing plugin does not take LMMS
down. The remote host is started with `PR_SET_PDEATHSIG(SIGTERM)` on Linux, so
it cannot outlive LMMS and leave an orphan window behind.

## Instrument and effect GUIs

VST instruments and effects expose their original editor. What **Show/hide**
does depends on **Edit -> Settings -> Performance -> Plugins -> VST plugins
UI**:

| Method | Behaviour |
| --- | --- |
| Separate window (default) | The editor is a standalone window. On Wayland it still opens through XWayland. |
| Embed in LMMS window (`qt`) | The editor window is embedded into the LMMS dialog. Available on `xcb` only; on Wayland LMMS falls back to the separate window. |
| XEmbed (`xembed`) | X11 embedding, available with Qt 5 on `xcb` only. |
| Disabled/headless | No editor; the generic parameter controls remain usable. |

Hiding an embedded editor does not destroy the plugin editor; reopening it is
cheap and avoids reinitialising plugin GUIs which are not restart-safe.

Native Linux 64-bit VST2 plugins do not support host embedding through the
VST2 ABI. Their editors always open as separate X11 windows, regardless of the
`qt`/`xembed` setting. The setting only affects Windows VST2 plugins hosted
through the Wine bridge.

VST2 editors report a fixed pixel size through `effEditGetRect`; the host has
no standard way to scale their content. LMMS re-reads the rectangle after
`effEditOpen` because some plugins only report their real size then, and the
remote X11 window remains user-resizable. On fractional Wayland desktops the
plugin's fixed pixel size can look smaller than native HiDPI applications;
that is a plugin limitation, not a host size calculation error.

## State and presets

When a project is saved, LMMS asks the plugin for its opaque chunk
(`effGetChunk`). If the plugin supports chunks, the complete state is stored
base64-encoded in the project. Otherwise LMMS stores the current program and
the individual parameter values.

The VST effect dialog also offers preset load/save and previous/next program
navigation. Presets are `.fxp`/`.fxb` files handled by the plugin.

## Transport

The host publishes a block-start transport snapshot to the VST sync block.
`audioMasterGetTime` exposes sample position, PPQ, tempo, meter, cycle
state/range and the offline process level. `startCycle`/`stopCycle` remain
for export loop passes.

## Known limitations

- A 32-bit Windows VST requires the 32-bit helper and, on Linux, Wine.
- Plugin editors are X11 windows; native Wayland embedding is unavailable and
  Wayland falls back to separate windows. `qt` and `xembed` embedding require
  `xcb`. Native Linux VST2 editors always open as separate windows regardless
  of the setting (the host prints `Native linux VST works only without
  embedding` when an embedded mode is requested).
- A remote host crash loses the plugin's current unsaved state. The parameters
  stored in the project are restored the next time it is loaded.
  `Vst2CrashTest` verifies that a plugin abort in `processReplacing()` kills
  only the child and leaves LMMS alive.
- [Vst2PluginHost](../../../plugins/VstBase/Vst2PluginHost.cpp) groups output
  channels into pairs. `RemotePlugin::processChannels` carries them to the hosted
  instrument path. Pair order cannot identify the plugin's intended bus names.
  There is no dedicated VST2 sidechain input. The legacy VST effect dialog has
  different controls from the instrument panel.
- Scanning starts every candidate plugin once. A large collection can make
  the first scan slow; subsequent starts use the cache.
