# LMMS Modern 文档导航

这个仓库是 `zmwcmr/lmms-modern`。上游用户手册适合查基础操作，分支新增能力、限制和优先级以这里的文档为准。主体文档对应 2026-12-16 的 `develop`（`ad8742243`）。

## 先选要解决的问题

| 我想知道 | 从这里开始 | 主要内容 |
|---|---|---|
| 接下来做什么，为什么 | [项目路线图](roadmap.md) | 全项目优先级、依赖、验收条件及社区来源 |
| 如何让外部 AI 助手控制 LMMS | [MCP 接入方案与验收](mcp.md) | 规划中。首版工具、权限、撤销和分阶段验收 |
| 和商业 DAW 差在哪里 | [工作流对照与实测方案](daw-benchmarks.md) | 厂商手册、代码证据、复现步骤与可比较的指标 |
| 如何构建、运行、导出 | [项目介绍](../README.md) · [构建与安装](../INSTALL.txt) · [命令行手册](lmms.1) | 构建选项决定可用功能。命令以 [参数解析](../src/core/main.cpp) 为准 |
| 某种插件能否使用 | [插件托管索引](plugin-hosting/README.md) · [兼容矩阵](plugin-hosting/COMPATIBILITY.md) | 默认模式、格式差异、路由限制和已知缺口 |
| 插件宿主接下来要测试什么 | [插件路线图](plugin-hosting/ROADMAP.md) · [实际插件测试](../tests/stress/plugins/README.md) | 保留 A–I 编号。真实插件结果注明平台、插件版本和宿主模式 |
| 界面应该怎样表现 | [设计规范](ui-spec.md) · [UI 任务与验收](ui-ux.md) · [Wayland 测试环境](wayland-ui-testing.md) | 设计规则、交付记录和测试环境分别维护 |
| 查找图标与截图 | [迁移清单](icon-migration.md) · [截图](ui-ux-shots/) · [旧主题](../data/themes/legacy/README.md) | 截图反映拍摄时的构建，旧主题仅用于比较 |
| 怎样验证修改 | [测试入口](../tests/README) · [静态检查](../tests/scripted/README.md) · [压力测试](../tests/stress/README.md) | 区分 CTest、真实设备、长稳和回放结果 |

## 专题和历史材料

- **插件**　[VST2](plugin-hosting/formats/vst2.md)、[VST3](plugin-hosting/formats/vst3.md)、[LV2](plugin-hosting/formats/lv2.md)、[CLAP](plugin-hosting/formats/clap.md) 介绍操作和限制。[统一宿主](plugin-hosting/design/host-framework.md) 和 [LV2 隔离](plugin-hosting/design/lv2-isolation.md) 解释早期方案，查当前行为请回到兼容矩阵。
- **稳定性**　[持续测试记录](../stability/REPORT.md) 按日期追加。[插件兼容性排查](../stability/PLUGIN-AUDIT.md)、[12 月代码审计](code-audit-2026-12.md)、[初期压力测试](../tests/stress/REPORT.md) 和 [11 月 29 日报告](../tests/stress/REPORT-20261129.md) 保留原环境与结论。查缺陷时先读后续修复章节，再用当前构建复测。
- **专项复现**　[并发](../tests/stress/concurrency/README.md) · [GUI](../tests/stress/gui/README.md) · [MIDI 导入](../tests/stress/imports/README.md) · [插件](../tests/stress/plugins/README.md) · [长时间运行](../tests/stress/soak/README.md) · [回归样本](../tests/stress/corpus/regressions/)。
- **组件**　[频谱分析仪](../plugins/SpectrumAnalyzer/README.md) · [矢量示波器](../plugins/Vectorscope/README.md) · [LB302](../plugins/Lb302/README) · [Sfxr](../plugins/Sfxr/readme.txt) · [Travesty 接口来源](../plugins/Vst3Base/travesty/README.lmms.md) · [Linux AppRun](../cmake/linux/apprun-hooks/README.md)。
- **上游与署名**　[开发者 Wiki](https://github.com/LMMS/lmms/wiki) 的本地副本是 `doc/wiki` 子模块。[Doxygen 配置](Doxyfile.in) 对应 API 文档。另见 [作者](AUTHORS)、[贡献者](CONTRIBUTORS)、[许可证](../LICENSE.txt)。依赖、音色库与第三方插件各自的许可和说明保留在原目录。

## 更新约定

1. 总路线图只排跨模块的剩余工作。专项文档维护细节，验收后更新剩余工作或移除已完成的待办。提出新任务时同时写出参考实现、取舍和一项能判失败的测试。
2. 插件工作在 `develop` 维护。完成任务时一起更新兼容矩阵和插件路线图的快照日期，行为或操作改变时同步相应格式页。UI 工作在 `feature/ui-ux-improvements` 维护并合入 `develop`。
3. 复测用提交、构建、系统、配置、输入、预期和实测结果定位。保留审计原文、测试失败样本与截图。厂商资料链接到原站，仓库只保留对照结论。
