# MIDI 导入压力测试

`midi_corpus.py` 先生成合法的标准 MIDI 文件，再修改其内容。`import_runner.py` 在子进程中执行 `lmms --import <file> -e`。在 Xvfb 下，`gui/dialog_watchdog.py` 会尝试关闭导入失败的对话框。

```bash
# 离屏运行时，损坏文件触发的对话框可能导致超时
python3 tests/stress/imports/import_runner.py --build build-release --cases 50 --timeout 15

# 使用 X 服务器和窗口管理器自动关闭对话框
tests/stress/gui/xvfb_session.sh -- \
    python3 tests/stress/imports/import_runner.py --build build-release \
        --cases 50 --timeout 15 --display :99
```

`pass` 表示进程正常退出，`dialog_timeout` 表示无法关闭对话框，`timeout` 表示未检测到对话框且进程未退出，`crash` 表示进程收到致命信号。旧脚本 `fuzz_midi.py` 仅支持离屏运行。
