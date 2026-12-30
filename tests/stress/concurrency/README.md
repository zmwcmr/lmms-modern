# 并发测试

`concurrency_stress.cpp` 在一个线程中调用 `Song::processNextBuffer()`，同时在另一线程修改同一工程。通过 `--mode` 选择操作。

- `audio-model` 修改速度、轨道音量和静音状态。
- `audio-editor` 在 MIDI 片段中增删音符。
- `automation` 增删自动化轨道和控制点。
- `mixer` 增删效果器。

```bash
jobs=$(( $(nproc) - 6 ))
if (( jobs < 1 )); then jobs=1; fi
cmake -S . -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DWANT_TSAN=ON -DBUILD_TESTING=ON -DUSE_COMPILE_CACHE=ON
cmake --build build-tsan -j"$jobs" --target StressConcurrency
python3 tests/stress/concurrency/run_concurrency.py --build build-tsan --mode audio-editor --seconds 60
```

脚本设置 `TSAN_OPTIONS=halt_on_error=0:second_deadlock_stack=1`，将标准输出和错误日志写入 `/tmp/opencode/lmms-stress/runs/`。
