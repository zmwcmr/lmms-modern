# GUI stress tests

Two lanes are provided:

1. **In-process scenarios** (`GuiStress`):
   `gui_stress.cpp` constructs the real `GuiApplication` once per process and
   runs one scenario, then exits. This avoids singleton state leaking between
   scenarios. It is intended for `QT_QPA_PLATFORM=offscreen`.

2. **External X11 scenarios** (`xvfb_session.sh`, `xdotool_driver.py`,
   `window_checks.py`, `dialog_watchdog.py`):
   these cover real windows, plugin editors and X11 embedding under Xvfb.

Build the in-process helper (not part of the default build):

```bash
cmake --build build --target GuiStress
```

Run offscreen:

```bash
python3 tests/stress/gui/gui_scenarios.py --build build \
  --scenarios startup_quit,track_crud,editors,undo_redo,mixer_effects
```

Run under Xvfb:

```bash
python3 tests/stress/gui/gui_scenarios.py --build build --xvfb \
  --scenarios startup_quit,editors,load_play_save \
  --project data/projects/shorties/Crunk(Demo).mmp
```

Plugin editor scenarios:

```bash
python3 tests/stress/gui/plugin_editors.py --build build --xvfb \
  --plugin dexed --format vst3

# all entries from plugin_editor_scenarios.json
python3 tests/stress/gui/run_plugin_editors.py --build build --xvfb
```

Random plugin-editor interaction:

```bash
python3 tests/stress/gui/random_interactions.py --build build \
  --plugin dexed --seconds 30 --cycles 4 \
  --display :6 --external-display
```

This loads a real instrument fixture, opens its editor through `GuiStress`
`plugin_ui`, and runs `xdotool_driver.py --all-windows` across the LMMS window
and the plugin window: random clicks, drags, wheel events and keys. It reports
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
