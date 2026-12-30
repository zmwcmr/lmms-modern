# 界面压力测试

`GuiStress` 默认离屏运行，每个场景独立启动一次 `GuiApplication`。先单独构建测试程序，再选择场景。

```bash
jobs=$(( $(nproc) - 6 ))
if (( jobs < 1 )); then jobs=1; fi
cmake --build build-release -j"$jobs" --target GuiStress
```

```bash
python3 tests/stress/gui/gui_scenarios.py --build build-release \
  --scenarios startup_quit,track_crud,editors,undo_redo,mixer_effects
```

## 显示环境

X11 测试需要 Xvfb、openbox、xdotool、wmctrl、xorg-x11-utils 和 ImageMagick 的 `import`。`--x11` 与 `--xvfb` 等效，缺少 Xvfb 时尝试在现有显示器上启动 Xephyr。

```bash
python3 tests/stress/gui/gui_scenarios.py --build build-release --xvfb \
  --scenarios startup_quit,editors,load_play_save \
  --project 'data/projects/shorties/Crunk(Demo).mmp'
```

`gui_scenarios.py --build build-release --wayland` 启动独立的无头 Mutter 会话，通过 QTest 操作控件。窗口计数、截图和 X11 弹窗检查会跳过。合成器启动失败时脚本也可能正常退出，请检查日志中的 `wayland lane skipped:`。另见 [Wayland 配置](../../../doc/wayland-ui-testing.md)。

## 插件窗口

```bash
python3 tests/stress/gui/plugin_editors.py --build build-release --xvfb \
  --plugin dexed --format vst3

# 运行 plugin_editor_scenarios.json 中的全部场景
python3 tests/stress/gui/run_plugin_editors.py --build build-release --xvfb
```

随机输入会点击和拖动窗口，请使用独立测试显示器。以下示例假设它的编号是 `:6`。

```bash
python3 tests/stress/gui/random_interactions.py --build build-release \
  --plugin dexed --seconds 900 --cycles 0 \
  --display :6 --external-display
```

`--cycles 0` 让编辑器保持打开，`--replace` 会在结束时替换乐器。脚本自动设置 `LMMS_PLUGIN_UI_PANEL=1`，同时操作插件编辑器和 LMMS 的乐器面板。用 `--scenario effect_ui --effect <id>` 测试效果器。

## 多窗口操作

在同一工程中轮流操作歌曲编辑器、节奏型编辑器、钢琴卷帘窗、自动化编辑器、混音器和插件浏览器。

```bash
python3 tests/stress/gui/random_interactions.py --build build-release \
  --scenario ui_soak --project 'data/projects/shorties/Crunk(Demo).mmp' \
  --seconds 900 --display :6 --external-display
```

脚本使用临时配置和工程副本，自动关闭模态对话框。`--destructive` 会额外操作保存、加载、打开、删除和清空按钮。退出操作需单独测试。检查崩溃、卡死、信号退出和 CLAP 线程警告。批量测试见[插件测试](../plugins/README.md)。
