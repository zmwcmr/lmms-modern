# 压力测试复现索引

- [回归样本](corpus/regressions/)用 `python3 tests/stress/run.py --build build-release --replay` 重放。超长片段样本 `gui-huge-clip-length.mmp` 用[界面测试](gui/README.md)检查，避免长时间渲染。
- [并发问题](REPORT-20261129.md)需在 TSAN 构建中复查。损坏 MIDI 文件触发的弹窗用[导入测试](imports/README.md)处理。
- 密集复音可能耗尽处理能力。比较不同音符数量时记录耗时、峰值内存和超时前的渲染进度。

后续问题见[稳定性清单](../../stability/REPORT.md)。早期报告可用 `git show 8c01bb4b6:tests/stress/REPORT.md` 查看。
