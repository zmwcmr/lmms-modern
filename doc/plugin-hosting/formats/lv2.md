# LV2 plugin UIs

LMMS can host `ui:X11UI` interfaces for LV2 instruments and effects.

## Opening a UI

Open the instrument/effect window and click **Show GUI** in the plugin tab.
The button is only shown when a supported X11 UI is available.

## Window modes

The setting is under **Edit -> Settings -> Performance -> Plugins ->
LV2 plugins UI**:

| Mode | Behaviour |
| --- | --- |
| Open in a separate window | Standalone X11 window (also through XWayland) |
| Disabled | Generic LMMS controls only |

UIs using `instance-access` require the DSP instance in the same process.
A saved `embedded` or `auto` value selects the separate window.

The plugin instance and its UI run in the `lmms-lv2-host` child process by
default on Linux, found next to the other plugin hosts in the plugin
directory. If the helper is missing or fails to start, loading fails rather
than silently falling back to the in-process path. `LMMS_LV2_INPROCESS=1`
(legacy) or the shared `LMMS_PLUGIN_HOST_MODE=in-process` explicitly selects
the in-process path; `LMMS_LV2_REMOTE=0` is also accepted as an in-process
alias. `LMMS_LV2_HOST=/path` is a strict helper override.

Environment overrides:

- `LMMS_DISABLE_LV2_UI=1` disables all LV2 UIs.
- `LMMS_ENABLE_UNSTABLE_LV2_UI=1` re-enables UIs for plugins on the known
  unstable list (currently empty).
- `LMMS_LV2_UI_SCALE=1.5` overrides the scale factor passed to plugin UIs.
  Otherwise the global plugin UI scale applies. The window is also clamped to the screen; resizable UIs
  receive the clamped size and re-layout their contents.

## Implemented

- X11 UI selection via suil, including `ui:parent`, `instance-access` and
  `data-access`.
- Control-port changes from the UI are written back to LMMS models.
- Control values are periodically pushed to the UI.
- Atom events are forwarded in both directions (`atom:eventTransfer`).
- `ui:idleInterface` is called at ~30 Hz.
- `ui:showInterface` / `ui:hideInterface` are used when the UI provides them.
- Dynamic `ui:resize` requests are queued to the GUI thread and applied to the
  X11 window; resizable UIs also have their child window resized.
- Floating X11 windows handle window-manager close events and resizing; a
  closed window is hidden and can be reopened with **Show GUI**.
- Touch events are accepted (currently no-op).
- The UI is detached and freed before the plugin instance is destroyed.
- Plugin state (including state bundles with files) is saved and restored by
  the LV2 state support.

## UI size audit

The native X11 UIs of the installed plugins were measured on a 1920x1080
screen with `ui:scaleFactor` 1.0. The sizes below are the plugin widget sizes;
window decorations are additional.

| Plugin | LV2 (separate window) | VST2 |
| --- | --- | --- |
| DrumGizmo | 750x740 (resizable) | - |
| OB-Xf | 1150x576 | - |
| Pianoteq 8 STAGE | 864x888 | 864x888 |
| sfizz | 775x515 | - |
| Surge XT | 1141x711 | - (VST3 only) |
| Surge XT Effects | 600x490 | - (VST3 only) |
| ZynAddSubFX | 1181x659 | 1181x659 |

- LV2 and VST2 sizes match for the plugins that provide both interfaces.
- The effect UIs are opened from the mixer channel's **Effects chain** panel:
  enable the effect, click **Controls**, then **Show GUI**.
- Native Linux VST2 editors always open as separate windows; the native host
  ignores the `qt`/`xembed` embedding request (see [`vst2.md`](vst2.md)).
- DrumGizmo requests its natural size from inside `suil_instance_new()`; the
  host applies it after the instance exists.
- The same plugins were audited through the `lmms-lv2-host` child process and
  opened at the sizes above with non-black content.
- The MDI workspace scroll bars are enabled on demand, so a subwindow larger
  than the workspace can be panned instead of leaving part of it unreachable.

## Known limitations

- [Lv2PluginHost](../../../src/core/lv2/Lv2PluginHost.cpp) groups output ports
  into pairs in port order. Instrument routing can expose several auxiliary
  pairs. The effect chain returns one selected secondary output. Sidechain
  ports receive the mixer channel's sidechain signal.
- `time:Position` is written to ports declaring support in both the in-process
  and isolated paths, with event timestamps taken from the block offset. A
  control port designated `lv2:freeWheeling` receives 1 during offline render.
  LV2 `time:Position` defines no standard loop-range fields.
- Qt5/GTK-only UIs are not supported by the current host.
- Atom events are queued with a mutex; the audio-thread path is not fully
  real-time safe yet.
- With the default isolated host the UI shares `lmms-lv2-host` with the DSP
  instance, so a UI crash is contained in the child process. When the explicit
  in-process path is selected, a UI crash can take LMMS down with it; the
  installed UIs take `instance-access` (a raw DSP pointer), so the UI cannot
  move to a child process on its own. See the
  [design history](../design/history.md#lv2-process-isolation).
- LV2 control ports are block-rate: a parameter change takes effect at the
  start of the next `run()` cycle, not at a sample offset inside the block.
  MIDI atom events retain block-relative frame offsets.

## Flatpak plugin bundles

Flatpak audio runtimes install their LV2 bundles under
`~/.local/share/flatpak/runtime/org.freedesktop.LinuxAudio.Plugins.*/.../files/lv2`.
Symlinking those bundles into `~/.lv2` is enough for scanning and audio, but
the plugin's resource lookup still uses paths outside the runtime:

```bash
# Surge XT
ln -s "$(readlink -f ~/.lv2/Surge.lv2)/../../share/surge" \
      ~/.local/share/surge
```

The same pattern applies to other bundles that ship banks, skins or kits.
Check the plugin's log output first; a missing resource usually produces an
explicit path in the error message. Surge, for example, looks for
`~/.local/share/surge` or `/usr/share/surge`; without that link its UI reports
a skin error and stays black. Installing a native build avoids the issue.

