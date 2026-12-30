# 插件兼容性排查

以下为 2026 年 12 月的复测线索。用[本机插件测试](../tests/stress/plugins/README.md)记录插件版本、宿主模式、显示环境和实际音频输出。

| 插件 | 复查重点 |
|---|---|
| Numa Player、MT-PowerDrumKit | Xvfb 下曾出现 640×480 黑窗口。Numa Player 加载较慢，X11 截图也可能漏掉 EGL 内容。等待加载完成后在真实桌面检查，单独确认 MT 的表现 |
| sfizz | 用 `Organ:Great - Bourdon 16ft` 反复离线渲染，比较起音、峰值和波形，排查偶发差异 |
| OB-Xf（CLAP） | 在音频线程调用 `clap_host_params.request_flush()` 曾触发线程警告，检查参数反馈和调用线程 |
| Surge XT（CLAP） | 分别监听主输出和 Scene A/B，检查辅助输出是否重复混入主通道 |

插件宿主被终止后，需单独核对其余轨道和导出文件。详见[验收用例](../doc/daw-benchmarks.md)。原始报告可用 `git show 8c01bb4b6:stability/PLUGIN-AUDIT.md` 查看。
