# 本地压力测试

[复现索引](REPORT.md) · [稳定性复测清单](../../stability/REPORT.md)

这些脚本独立于 CTest，用于发现崩溃、卡死、资源泄漏和工程读写错误。需要 Python 3.10 及以上版本和[构建好的 LMMS](../../INSTALL.txt)。默认目录为 `build/`，以下命令显式指定 `build-release`。重建前用 `bash stability/status.sh` 检查并停止占用目录的测试，重建期间保留 `stability/STOP`。

## 随机工程与回归样本

```bash
# 生成 50 个不含第三方插件的小工程
python3 tests/stress/run.py --build build-release --profile tiny --cases 50 --seed-start 1

# 随机加入第三方插件
python3 tests/stress/run.py --build build-release --profile medium --cases 200 \
    --seed-start 1000 --plugin-ratio 0.5 --timeout 90

# 使用 AddressSanitizer 构建
python3 tests/stress/run.py --build build-asan --profile tiny --cases 30 \
    --seed-start 7000 --plugin-ratio 0.5 --timeout 180

# 重放回归样本
python3 tests/stress/run.py --build build-release --replay

# 持续运行两小时
python3 tests/stress/run.py --build build-release --profile tiny --soak-hours 2 \
    --seed-start 60000 --plugin-ratio 0.25 --timeout 60
```

每个用例使用独立的 `HOME` 和 `XDG_*` 目录。`LMMS_STRESS_CACHE_SEED` 可指定已有扫描缓存。生成器跳过缺失插件，可用 `LMMS_TEST_DEXED`、`LMMS_TEST_ZYN`、`LMMS_TEST_SURGE` 指定路径。成功后删除 WAV，失败样本保存在 `tests/stress/failures/<run-id>/`。

## 按问题选择测试

| 目标 | 工具 |
|---|---|
| 工程与采样 | `generator.py` 修改工程结构，`fuzz_xml.py`、`fuzz_numbers.py`、`fuzz_samples.py` 分别测试损坏的 XML、异常数值和损坏的采样。用 `LmmsRoundTrip` 反复加载和保存 |
| [插件](plugins/README.md) | 检查发声、多实例、状态损坏和宿主崩溃。确认 `host_kill.py` 确实终止了目标进程。退出码为 0 只能说明主程序存活，仍需[核对混音是否完整](../../doc/daw-benchmarks.md)。该脚本不支持 CLAP |
| [界面](gui/README.md) | `GuiStress` 每次运行一个场景，以 `std::_Exit` 跳过静态对象析构。用正常退出的 `gui_smoke.py` 检查泄漏 |
| [MIDI 导入](imports/README.md) | 在 X11 下自动关闭导入错误对话框，区分弹窗超时与进程卡死 |
| [并发](concurrency/README.md) | 用 TSAN 检查播放时修改音符、自动化和效果器引起的数据竞争 |
| [长时间运行](soak/README.md) | 反复读写和渲染，观察内存、文件描述符和线程数量 |

## 判断失败

检查退出码、致命信号、超时、诊断工具报告和进程树的资源峰值。`wav_check.py` 检查采样率、声道数、时长、非有限值、峰值和均方根电平。随机变异工程静音只报警，`probe_plugins.py` 的原始测试工程静音判失败。第三方插件的输出可能变化，不宜按文件哈希判断。

`summary.json` 记录提交、工作区状态、可执行文件大小和修改时间、系统负载及 CPU 数。随机用例超时后按两倍时限重试一次，结果见 `meta.timeout_retry`。按调用栈或诊断摘要归类失败样本可运行

```bash
python3 tests/stress/triage.py --build build-release
python3 tests/stress/triage.py --build build-release --json
```

## 内存检查

使用 ASan 构建时设置

```bash
export QT_QPA_PLATFORM=offscreen
export ASAN_OPTIONS=detect_leaks=1:abort_on_error=0
export LSAN_OPTIONS=suppressions=tests/stress/lsan.supp
```

第三方插件通常没有插桩，部分泄漏也会被过滤。LMMS 自身应无泄漏。
