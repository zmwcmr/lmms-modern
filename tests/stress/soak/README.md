# 单进程长时间测试

`SingleProcessSoak` 在同一进程中反复加载、渲染和保存工程，监测常驻内存（VmRSS）、文件描述符和线程数。

```bash
jobs=$(( $(nproc) - 6 ))
if (( jobs < 1 )); then jobs=1; fi
cmake --build build-release -j"$jobs" --target SingleProcessSoak
python3 tests/stress/soak/soak.py --build build-release \
    --project 'data/projects/shorties/Crunk(Demo).mmp' \
    --hours 8 --chunk-minutes 60 --rss-limit-mb 2048
```

每段启动一个子进程，默认每段 30 分钟。要让同一进程持续运行 8 小时，将示例改为 `--chunk-minutes 480`。各段结果追加到 `/tmp/opencode/lmms-stress/soak/<run-id>/chunks.jsonl`，段末记录 `iterations`、`maxrss`、`maxfds`、`maxthreads` 和 `failures`。

直接运行 C++ 程序时，用 `--mix load-save|render|load-render-save` 选择操作，用 `--buffers N` 指定每轮缓冲区数量。程序停止音频设备线程，手动调用 `Song::processNextBuffer()`，无法据此判断真实设备的播放表现。
