# Plugin host design history

> Historical background. This page summarizes earlier design proposals; it no
> longer describes the current implementation. See [compatibility](../COMPATIBILITY.md),
> [open work](../ROADMAP.md) and the [project roadmap](../../roadmap.md) for current behavior.

## Unified host framework

The original proposal aimed to share one host infrastructure across VST2, VST3,
LV2 and later CLAP hosts instead of maintaining separate adapter stacks:

- one `PluginHost` interface for loading, processing, parameters, events, state,
  latency and editors,
- one process supervisor, scanner protocol and editor backend,
- format-specific adapters keeping their own parameter, state and bus semantics,
- unchanged project XML and compatibility with legacy `<vestige>` / `<vstplugin>`
  nodes and the Wine VST2 bridges.

Much of this is now implemented: the Linux hosts share `PluginHostPolicy`,
`PluginProcessSupervisor` and crash reporting, VST3/CLAP/LV2 isolate by default,
and host helpers share naming and discovery conventions. Some proposals, such as
separate editor-host processes or a fully unified scanner schema, were not
adopted.

## LV2 process isolation

LV2 plugins used to run inside the LMMS process. The isolation design moved the
DSP instance and its UI into a per-instance `lmms-lv2-host` child process on Linux,
matching the containment model already used by VST2.

The key constraint is that `ui:instance-access` and `ui:data-access` pass raw
pointers to the DSP instance. They cannot cross a process boundary, and several
audited plugins (DrumGizmo, sfizz, OB-Xf, Pianoteq, Surge XT) require them.
Therefore the child owns both DSP and UI; a crash is contained to that instance,
while a separate UI-only process would only work for a minority of plugins.

The implementation now provides default isolation through
`LMMS_PLUGIN_HOST_MODE`, explicit in-process modes for debugging and legacy
overrides, buffered block hand-off, shared process supervision, serialized
control/state/editor/transport messages (including `time:Position` and
`lv2:freeWheeling`), state restore and common crash reporting.

Detailed staged plans and protocol sketches for both proposals remain in the
git history (`git log -- doc/plugin-hosting/design`).
