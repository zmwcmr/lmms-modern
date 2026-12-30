# 稳定性复测清单

以下现象来自 2026 年 11–12 月的测试，尚需在当前构建核实。重建前用 `bash stability/status.sh` 检查是否有测试占用构建目录。

- **播放中断**　用实际设备记录驱动、采样率、缓冲区大小、回调间隔和首次欠载时间。PipeWire 下同时检查 `pw-top`。模拟回调无法验证设备是否丢帧。
- **工程恢复**　通过真实保存对话框触发备份和写入失败。核对原件、未保存提示、自动保存恢复点，测量大型工程备份耗时。
- **分轨差异**　[音符力度教程](../data/projects/tutorials/editing_note_volumes.mmp)在 48 kHz 下整曲和单轨均为 741376 帧，首个非零帧索引为 257，PCM 数据有差异。先检查插件和音源是否每次输出一致。
- **界面偶发失败**　高负载下复查 `AccessibilityTest` 的像素差异、X11 编辑器打开和关闭超时、`gui_smoke.py` 收到 SIGINT 后退出超时。Xvfb 使用 `-noreset`，保留首轮日志。

[回归测试](../tests/README) · [压力测试](../tests/stress/README.md) · [插件排查](PLUGIN-AUDIT.md) · [代码审计](../doc/code-audit-2026-12.md)

原始日志可用 `git show 8c01bb4b6:stability/REPORT.md` 查看。
