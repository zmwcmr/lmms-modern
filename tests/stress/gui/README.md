# GUI stress tests

See the [stress guide](../README.md) for the headless Wayland option and dependencies.

1. **In-process scenarios** (`GuiStress`):
   `gui_stress.cpp` constructs the real `GuiApplication` once per process and
   runs one scenario, then exits. This avoids singleton state leaking between
   scenarios. The default is `QT_QPA_PLATFORM=offscreen`.

2. **External X11 scenarios** (`xvfb_session.sh`, `xdotool_driver.py`,
   `window_checks.py`, `dialog_watchdog.py`):
   these cover real windows, plugin editors and X11 embedding under Xvfb.

Build the in-process helper (not part of the default build):

```bash
jobs=$(( $(nproc) - 6 ))
if (( jobs < 1 )); then jobs=1; fi
cmake --build build-release -j"$jobs" --target GuiStress
```

Run offscreen:

```bash
python3 tests/stress/gui/gui_scenarios.py --build build-release \
  --scenarios startup_quit,track_crud,editors,undo_redo,mixer_effects
```

Run under Xvfb:

```bash
python3 tests/stress/gui/gui_scenarios.py --build build-release --xvfb \
  --scenarios startup_quit,editors,load_play_save \
  --project 'data/projects/shorties/Crunk(Demo).mmp'
```

Plugin editor scenarios:

```bash
python3 tests/stress/gui/plugin_editors.py --build build-release --xvfb \
  --plugin dexed --format vst3

# all entries from plugin_editor_scenarios.json
python3 tests/stress/gui/run_plugin_editors.py --build build-release --xvfb
```

Random plugin-editor interaction:

```bash
python3 tests/stress/gui/random_interactions.py --build build-release \
  --plugin dexed --seconds 900 --cycles 0 \
  --display :6 --external-display
```

This loads one real instrument fixture, opens its editor through `GuiStress`
`plugin_ui`, and keeps that project alive while `xdotool_driver.py
--all-windows` clicks and drags across the LMMS window and the plugin window.
`--cycles 0` leaves the editor open for the whole soak; `--replace` opts into
the destructive instrument-replacement step at the end.

For a long soak over all main editors (song editor, pattern editor, piano
roll, automation editor, mixer, plugin browser) on one project:

```bash
python3 tests/stress/gui/random_interactions.py --build build-release \
  --scenario ui_soak --project 'data/projects/shorties/Crunk(Demo).mmp' \
  --seconds 900 --display :6 --external-display
```

It keeps the project loaded and clicks controls in every editor.

For effects, `--scenario effect_ui --effect <id>` loads an effect fixture,
opens the effect's control dialog and keeps it open for the same click
campaign. The plugin matrix runner invokes both shapes for every installed
plugin:

```bash
python3 tests/stress/plugins/plugin_matrix.py --build build-release --seconds 8
```

Pass `--destructive` to include Save/Load/Open/Delete/Clear buttons. The
campaign runs with a temporary config and a copied project; modal dialogs are
auto-dismissed by the in-process watchdog. Quit is tested separately because
it ends the process. It reports
crashes, hangs, signal exits and CLAP thread warnings. Pass `--project
/path/to.mmp` to exercise a project that is not in the plugin inventory.

`plugin_ui` also drives the LMMS instrument window itself (the Plugin / FX /
MIDI / Tuning tabs, knobs, combos and check boxes) when
`LMMS_PLUGIN_UI_PANEL=1` is set; `random_interactions.py` sets this
automatically. This covers the LMMS wrapper panel in addition to the plugin's
own editor.

Requirements for the X11 lane: `Xvfb`, `openbox`, `xdotool`, `wmctrl`,
`xorg-x11-utils`, ImageMagick (`import`). Missing tools are reported, not
silently ignored.
