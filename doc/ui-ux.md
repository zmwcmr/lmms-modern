# LMMS UI/UX 路线图与任务

> 本文件是 UI/UX 的**任务与路线图**文档；稳定的设计规范见 [`ui-spec.md`](ui-spec.md)。
>
> 本文件记录任务编号、状态、已知问题、验收和变更；规范改动请提交到 `ui-spec.md`，不要在这里改规范。
>
> 适用范围：`src/gui`、`include`、`data/themes`、插件界面。
>
> UI 工作在 `feature/ui-ux-improvements` 维护并合入 `develop`。插件宿主与延迟补偿的状态见 [兼容矩阵](plugin-hosting/COMPATIBILITY.md)。跨编辑器制作任务的优先级见 [总路线图](roadmap.md)。
>
> 约束：不修改工程文件格式、插件 ABI、`Track`/`Clip`/`Mixer` 数据成员；不重写 `MainWindow`/`SubWindow`；不引入 docking 框架或 model/view；每个任务可独立提交、独立回滚。

---

## 1. 命名与优先级

本分支不再混用多套编号：

- **`UI-1` … `UI-6`**：唯一的当前路线图编号。新增工作只使用这一套。
- **旧 `T0/T1/T2` 编号已归档**：只保留在 git 历史中，不再作为新任务编号。
- **不再使用 `P0…`、`Stage …`、`阶段 A/B/C`** 作为 UI 计划编号；跨模块验收用例 T1–T9 见 [工作流对照](daw-benchmarks.md)，与旧 UI 任务编号分开。
- 任务状态只用：**完成 / 进行中 / 待开始 / 阻塞**。

当前路线图：

| 编号 | 目标 | 状态 | 风险 |
| --- | --- | --- | --- |
| `UI-1` | 侧栏与列表收尾 | 完成 | 低 |
| `UI-2` | 核心固定尺寸对话框 | 完成（视觉抽查） | 中 |
| `UI-3` | 插件固定尺寸对话框 | 完成（布局子集，18pt 抽查） | 中至高，多 PR |
| `UI-4` | 排版与文案收尾 | 完成（截图随 UI-5） | 低至中 |
| `UI-5` | 主题、动画与无障碍 | 进行中 | 低 |
| `UI-6` | 按钮规范与迁移 | 完成（主窗口关闭按钮样式待复核） | 低 |

---

## 2. 当前状态（2026-12-16）

截至 `ad8742243`，界面分支的滚动重绘和圆角覆盖改动已经合入 `develop`（`eac3e3d5e`、`90213c445`）。UI-5 仍需实机复查高刷新率、插件窗口焦点和键盘操作。[Wayland 测试环境](wayland-ui-testing.md) 和 [截图](ui-ux-shots/) 用于复核；旧截图只代表拍摄时的版本。下一轮用多轨改音、写自动化和撤销的操作计时检验效率，见 T4。

已完成的主要 UI/UX 改造：

- 三档字号：标题 12 / 正文 12 / 辅助 10（标题与分组标题 600、正文 400，同字号靠字重区分层级），QSS 与应用字体同步缩放。
- 轨道头宽高、混音器分隔条、效果器架滚动条、子窗口标题等核心布局具备弹性。
- 文件浏览器与插件浏览器统一为标准的 `QTreeWidgetItem` 行，不再使用嵌入式 `PluginDescWidget`。
- 侧栏列表使用内容式选中胶囊；分支/缩进区域保持透明；展开箭头有独立 hover；快速双击箭头可连续展开/收起。
- 系统字体缩放上限 200%；关键 QtTest 覆盖字体、侧栏、子窗口、文件浏览器、乐器轨道等。
- 按钮按角色规范（`ui-spec.md` §2.4）定义；neon 光效已覆盖全部编辑器工具条、轨道头与混音台，材质/尺寸/圆角的统一迁移见 UI-6。
- 图标语言 A（单色实心）已冻结。迁移范围见 [图标清单](icon-migration.md)，改造前的 `default` 已快照为 `data/themes/legacy`。

剩余风险集中在插件自绘面板、缩放、键盘可达性和窗口交互。

---

## 3. 已知问题与风险

### 3.1 固定尺寸与布局风险

核心窗口：

| 位置 | 现状 / 风险 |
| --- | --- |
| `RenameDialog` | 输入框已改为布局管理，仍需大字体视觉验收。 |
| `PeakControllerDialog` | 已移除 256×64 固定尺寸和绝对坐标，使用布局 + bodyFont。 |
| `LfoControllerDialog` | 已移除 240×58 固定尺寸和绝对坐标；100% 和 200% 已目视。 |
| `LadspaBrowser` | 已改为可伸缩布局；标签页图标列 72px 固定，200% 目视待补。 |
| `SampleTrackWindow` 效果架 | 已回退为固定窗口；大字体时只考虑滚动/整体缩放。 |
| `EffectView` | 行高按字体度量计算，保留效果架行高模型。 |
| `FileBrowser` 搜索栏 | 固定高度已移除；仍需窄侧栏和长翻译验收。 |
| `EffectSelectDialog` 详情区 | 最大高 180px，长内容依赖滚动；需检查长 URL/翻译。 |

插件界面（排除 vendored 子模块，约 50 处 `setFixedSize`）：

- 已完成简单面板：Bitcrush、Delay、StereoMatrix；Compressor、SlewDistortion 仍在 UI-3/3b。
- 已完成 `StereoMatrix`：移除 160×185 固定尺寸，保留 4 个旋钮布局，背景随窗口缩放。
- 已完成 `Bitcrush`：移除 181×128 固定尺寸和绝对坐标，IN/中心/OUT 改为三段布局，LED 和旋钮随字体排布，背景随窗口缩放。
- 已完成 `CrossoverEQ`：移除 167×218 固定尺寸，保留现有旋钮/推子布局，背景随窗口缩放。
- 已完成 `Delay`：移除 300×208 固定尺寸，左侧旋钮、中央 XyPad、右侧输出推子改为三栏布局，背景随窗口缩放。
- 已回退 `Eq`：保留 500×500 固定画布；先做 200% 审计，只有实际裁切/重叠时才加滚动或整体缩放，不强制重排。
- 已完成 `DualFilter`：移除 373×109 固定尺寸，两段滤波器改为左右布局，启用 LED、旋钮和下拉框随字体排布。
- 已完成 `FrequencyShifter`：移除 288×360 固定尺寸和绝对坐标，按顶部/波形/LFO/延迟四段改为布局，背景随窗口缩放。
- 已完成 `MultitapEcho`：移除 245×300 固定尺寸，双图形和底部控制改为布局。
- 已完成 `DynamicsProcessor`：移除 224×319 固定尺寸，图形、旋钮、按钮和立体声模式改为布局。
- 已完成 `GranularPitchShifter`：移除 305×180 固定尺寸，旋钮/LCD/按钮改为 4×4 网格布局，背景随窗口缩放。
- 剩余中等：LOMM；DualFilter、DynamicsProcessor、FrequencyShifter、MultitapEcho、CrossoverEQ 已完成。
- 复杂/自绘：SlicerT、AudioFileProcessor、Sf2Player、GigPlayer、Vestige；GranularPitchShifter 已完成布局。
- 已处理：`Sf2Player`/`GigPlayer` 的文件名/音色两行改为按可用行高布局，字体过大时按行高收窄，不再被 11/14px 的固定高度裁切；两个视图固定为 artwork 的 250×250，tab 高度和窗口宽度随之钉住，背景不再平铺、面板右侧不再留白。
- 已处理：`SlicerT` 底部六个标签按列宽收窄、采样名条按 14px 条高收窄，200% 下不再互相压字或被裁切。
- 仍为固定坐标：`Vestige` 文本按钮 200×24px；多个插件的下拉框使用固定坐标/高度。

### 3.2 手势与主题的已知偏差

| 控件 | 现状 |
| --- | --- |
| 主工具栏滑块 | 滚轮与旋钮同一套步长（100 格扫全程，`Shift`/`Ctrl`/`Alt` 粗调与细调）；中键回默认值；双击就地输入整数；右键重置/复制/粘贴/控制器 |

- 主工具栏滑块已与旋钮对齐：滚轮 100 格扫全程，`Shift` 粗调（10 格）、`Ctrl` 细调（1000 格）、`Alt` 更细（2000 格），`Alt` 下的横向滚轮已兼容；中键回到模型默认值（`initValue`，与右键 Reset 相同）。由 `AutomatableSliderTest` 覆盖。
- 默认主题 `LmmsPalette::windowText` 仍是绿色 `#1de276`，但标签页已显式使用正文色；需在真实窗口核实所有状态。
- 目前只有深色主题；需要浅色主题时，必须按 `ui-spec.md` §3.1/§3.2 重新设计明度和图标 tint。
- 200% 下时间签名曾出现 `4/4` 数字被裁切、标题偏低：`MeterDialog` 的 `/` 分隔符比 LCD 高，把整行撑高；已把分隔符限制在 LCD 高度内。
- `LmmsPalette::windowText` 已从旧荧光绿改为正文色 `#d1d8e4`；旋钮的绿色弧线改由 `qproperty-lineActiveColor/arcActiveColor` 显式声明，不再依赖面板文字色。
- `legacy` 主题只留在仓库做对比，已从安装规则里移除（`data/themes/CMakeLists.txt` 只安装 `default`），发布包不再包含它。
- 树的分支箭头（`open_branch`/`closed_branch`）已改为 `LmmsStyle::drawPrimitive(PE_IndicatorBranch)` 绘制，跟随主题墨色，QSS 里不再引用这两个资产（截图：`ui-ux-shots/tree-branch-arrows.png`）。
- 滚动条已由 `LmmsStyle` 接管 `CC_ScrollBar`：槽、两端按钮、箭头、handle 全部自绘，颜色来自调色板新增的 `scrollHandle` / `scrollHandleHover` / `scrollHandlePressed`（默认 `#5d6b77` / `#b8c4d1` / `#ffffff`），宽度与最小 handle 长度由 `PM_ScrollBarExtent`（12）和 `PM_ScrollBarSliderMin`（24）给出；`style.css` 里的 `QScrollBar…` 规则与 8 个 `sbarrow_*` 引用全部删除（资产保留给 legacy 快照）。`ScrollBarStyleTest` 覆盖度量、handle、箭头与"无范围不画 handle"。改完后 `sbarrow_*` 8 个、`open_branch`/`closed_branch` 共 10 个资产在 `default` 里已无引用，随本次删除（`legacy` 快照保留自己的一份）。
- 其余 QSS 图标（slider/shadow、`menu_check_*` 指示器）在浅色主题下仍需处理。
- 按钮材质已按用途统一（图标行透明、紧凑按钮淡底弱边、文字按钮实底加中性边框）；`#btn-*` 实例样式已清零（仅保留子窗口关闭按钮这一 chrome 例外）。
- 2026-11-30 后续：应用字体在启动时设为正文档（桌面字体只用来计算缩放系数），因此菜单、按钮、普通标签等未单独设字体的控件不再回退到桌面字号；`FontScaleTest` 改为显式调用 `setBaseFont()` 模拟桌面字体。子窗口标题恢复 DemiBold（§1.1 标题档）。截图：`ui-ux-shots/font-body-default.png`、`window-title-bold.png`。
- 2026-12-01 后续：应用字体改到 `QApplication::setStyle()` **之后**设置。`setStyle()` 会用平台主题重新注册「按控件类」的字体（`QLabel`、`QMenu`、`QPushButton`、`QCheckBox`、`QListView` 等），之前这些控件因此始终拿桌面字号（控制器机架的 `Controller 1`、菜单项看起来比轨道名大一号）。现在所有控件类都跟随正文档。截图：`ui-ux-shots/controller-rack-body-font.png`、`main-window-body-font.png`。
- 2026-11-30 后续：InstrumentTrackWindow 和 SampleTrackWindow 的 mute/solo 原先没有图标、也没走角色尺寸；现在和轨道头/混音台一致（`toggle` + `compact`、14px、`NeonIconLight`）。截图：`ui-ux-shots/mute-solo-buttons.png`。
- 2026-11-30 按钮巡查补齐：`InstrumentMidiIOView` 的 MIDI 收/发按钮改为 `menu` 角色；`SideBarWidget` 关闭按钮、`PluginBrowser` 的 Rescan、`MicrotunerConfig` 的文本按钮补上 `action` 角色；侧栏 `nav` 图标从 16px 改为 24px；`SetupDialog` 的目录选择按钮图标 16px 改为 14px；`#subWindowCloseButton` 作为窗口 chrome 登记为例外。
- 2026-12-01 后续：三档设计值从 12/10/8 调整为 **12/12/10**（11pt 桌面下为 15/15/12px）：正文此前固定在系统字号的 0.8×，菜单、对话框、按钮读起来偏小；辅助档同时从 8 提到 10，旋钮标签不再比正文小 2px 以上。标题与正文同为 12，层级改为纯字重：标题与分组/标签页 **600**、正文 **400**。QSS 中的 10px/8px 档位同步改为 12px/10px，`FontScaleTest` 改为按档位常量断言。
- 2026-12-01 后续：修复按钮 hover 时圆角与按钮不一致：旧渐变 chrome 的 `QToolButton:hover:checked` 有两个伪类（specificity 33），高于角色薄板的单属性选择器（17），因此「已选中 + 悬停」的工具按钮会退回 2px 圆角和 `#48515c` 平边框。处理方式是彻底删掉旧渐变 chrome（原来的 `qlineargradient` 底板、`#48515c` 边框、`shadow_p.svg` 内阴影和 2px 圆角），无角色的 `QToolButton` 兜底改用同一块薄板；`QLineEdit` 内嵌的清除/搜索按钮单独设为透明无边框（hover 才出现淡底），因为它是输入框的一部分而不是按钮材质。现在全应用的按钮材质只有一种，悬停不再改变轮廓形状。
- 2026-12-01 后续：UI-6 收尾为完成；固定画布插件的文本适配：`Sf2Player`/`GigPlayer` 的 FILE/PATCH 两行按可用行高布局（字体过大时收窄，不再裁切），`SlicerT` 底部标签按列宽、采样名按条高收窄；`Sf2Player`/`GigPlayer` 视图固定为 artwork 的 250×250，避免大字体下背景平铺。截图：`ui-ux-shots/effects-chain-checkbox.png`、`piano-roll-split-buttons.png`、`sf2-labels-200.png`、`slicert-bottom-200.png`。
- 2026-12-01 后续：录制相关红色统一为 `#e5484d`（229,72,77）。原来的 `#ff4757`/`rgb(255,71,87)` 虽然 G/B 不为 0，但 R 仍在 255；纯红（`#ff0000`、`#ff1212`）在某些子像素渲染下会有可见色边和位置偏移。涉及 `record`、`record_accompany`、`record_step_on`、`recording_playpos_marker`、`clip_rec`、`led_red` 资产，`iconRecordColor`/`recordingColor`（QSS 与 `LmmsPalette`/`embed` 的默认值）、`PositionLine` 录制线、`NeonToolButtons` 录制光、`StepRecorderWidget` 步进录音参考线（原来是纯红 `QColor(255,0,0)`），以及子窗口关闭按钮的 hover 底色。截图：`ui-ux-shots/record-red-unified.png`。
- 2026-12-01 后续：缩放/语言矩阵（§5.6）：按 100/125/150/200% 与 en/de_DE/zh_CN 生成 24 张截图；顺带把时间签名标题锚到 LCD 基线（`MeterDialog` 不再比普通 LCD 多留一条标题带），`LcdWidget`/`Knob` 的短标题在放不下时按宽度收窄而不是被裁切；`MeterDialog` 的 `/` 分隔符改为与 LCD 等高、同笔画粗细的绘制斜线，200% 下 `4/4` 不再被裁切、标题与相邻 LCD 同基线。
- 2026-12-01 后续：图标机械收敛（B1）：10 个白色图标改 `currentColor`、2 个 `lfo_d100_*` 去渐变；并澄清上一轮引用的"44 渐变/22 底板/9 文字"是全主题统计，238 个图标集中只剩 28 个硬编码色，且分属 QSS `image:` / 语义色 / 品牌与皮肤三类，不能机械替换。截图：`ui-ux-shots/icon-ink-conversion.png`。
- 2026-12-01 后续：勾选框资源统一到 `QCheckBox` 的绘制样式：`led_off.svg` 改为 10px 圆角薄板（`#1f272e` 填充、`#5d666f` 0.9 描边，与 style 绘制的未勾选指示器同尺寸同色），`led_green/yellow/red.svg` 改为同样的 10px 发光块（外圈 16% / 内圈 37% 辉光 + 径向渐变核心）。因此 `GroupBox` 标题勾选（如混音器 Effects chain）、`PixmapButton` LED、`LedCheckBox` 与普通 `QCheckBox` 现在完全一致。
- 2026-11-30 后续：菜单勾选项改用 16px 指示器资源（`menu_check_on/off.svg`）：未勾选显示暗灰框、勾选显示发光块，并与菜单图标列对齐；勾选框未勾选态统一为同一暗灰框，选中仍是发光块。截图：`ui-ux-shots/menu-check-indicators.png`、`checkbox-16px.png`、`checkbox-led-compare.png`。
- 2026-11-30 后续：`QCheckBox` / `QRadioButton` 的 indicator 改由 `LmmsStyle` 绘制（indicator 预留 20px：空态是 14px 描边框；选中时亮芯仍为 14px、外圈发光，整体比空框大一圈且不含对勾，和混音台效果器启用灯一致；两态占位相同，勾选不会移动文字）；`SubWindow` 标题栏按钮改为 compact 档（20px 盒 / 14px 图标）。截图见 `ui-ux-shots/checkbox-indicator.png`、`titlebar-buttons.png`。
- `default` 已全部 SVG 化。注意"44 个渐变 / 22 个底板 / 9 个含文字"是**整个主题目录**的统计，其中绝大多数是允许保留渐变的皮肤素材（`knob*`、`fader_knob`、`black_key*`、`lcd_*`、`cpuload_*`、`splash`、`*_graph` 等）。
- 只统计 **238 个图标集 SVG**（排除上述皮肤素材）时：含渐变/滤镜 3 → **已清零**；含 `<text>` 0；自带整块底板 0；非 24 网格 0；未用 `currentColor` 38 → **28**（见下条）。
- 2026-12-01 图标机械收敛：10 个白色图标（`arrow-*`×4、`combobox_arrow*`×2、`gear`、`headphones`、`speaker`、`speaker_slash`）改为 `currentColor`，跟主题墨色；`lfo_d100_active/inactive` 去掉渐变改为纯色面板。对应文件 lint 错误 34 → 22（减少的正是硬编码颜色），`IconTest` 7/7。对比图：`ui-ux-shots/icon-ink-conversion.png`。
- 仍有 28 个图标带硬编码颜色，分三类，**不能机械替换**：① QSS 的 `image:` 图标（`sbarrow_*` 8 个、`open/closed_branch`）不走 `embed::getIconPixmap`，`currentColor` 不会解析，需要先改成 style/delegate 绘制；② 语义色（`record*` 的录制红、`lfo_*_active` 的强调绿、`receive/send_bg_arrow` 画在彩色底板上的白）；③ 品牌白（`lmms-plugin-logo`）与皮肤（`main_slider`、`shadow_p`）。
- `clock`/`tempo_sync` 仍共用时钟 glyph，作为 tempo 的时间语义 alias 保留；`note_eight` 已删除，`recover`、`progression_linear` 已区分。

### 3.3 文案待处理

- `ControllerRackView` 的 `%n connection(s)` 仍等待翻译提供 Qt 复数形式。
- `data/locale/en.ts` 由 Transifex 整体同步，本地不重新生成，避免一次上万行无意义 diff。
- 其余 Title Case、`(s)` 复数、单位空格和组标题冒号已在 UI-4 的前十批中处理。

### 3.4 插件面板字号审计（2026-12-02）

15 个效果器面板各拍 100% 与 200% 两张（`ui-ux-shots/plugin-{100,200}-<key>.png`，200% 总览 `plugin-panels-200-sheet.png`）。

**勘误：**总览图将原图按固定列宽直接拼接，宽面板会覆盖右侧面板，因此不能据此判断面板内部的裁切或跨标签重叠。下面的逐项记录需要以单张原图及真实窗口重新核验，13/15 的统计不可靠。单张原图可确认 WaveShaper 底部在 200% 下确有重叠；Frequency Shifter 和 Granular Pitch Shifter 的控件与背景文字错位在 100% 原图中也已存在。WaveShaper 已改用布局，仍需在真实窗口完成缩放和翻译验收。

后续处理：Delay 的 XY 网格和 LFO 标题改由对应控件绘制和布局；Multitap Echo 的两幅图固定原设计尺寸，坐标刻度由布局管理，避免背景与图形分离。WaveShaper、Delay、Multitap Echo 已用独立进程在 9pt/18pt 字体及 Qt 200% UI 缩放下做离屏布局检查和截图，真实桌面、翻译及交互验收仍待完成。Frequency Shifter、Granular Pitch Shifter 的 artwork 错位尚未修复。

已将 GNOME 的文字缩放偏好并入 Qt 整体界面缩放，与已有 `QT_SCALE_FACTOR` 相乘；Qt 初始化后恢复原环境变量，避免影响子进程。系统默认字体字号不再被误当作缩放倍率。Linux 离屏启动测试覆盖 GNOME 默认字体、200% 文字缩放、与既有 150% 显示缩放相乘及无效倍率回退；其他桌面暂不自动读取文字缩放偏好，真实桌面、多显示器和外部插件窗口仍需验收。

后续增加 50%–200% 手动界面倍率，默认跟随系统；GNOME、Cinnamon 和 Windows 可读取独立文字缩放，其余桌面可手动选择倍率。系统显示缩放仍由 Qt 提供；修改倍率后需重启。可用 `LMMS_UI_SCALE_PERCENT=100` 临时恢复。Windows/macOS 和其他桌面环境的实机验收待补。

- 原审计曾认为 100% 全部正常，200% 有 13/15 异常；这两个结论均被上面的勘误否定。

| 面板 | 200% 症状 |
| --- | --- |
| `amplifier` | VOL/PAN、LEFT/RIGHT 两行标签互相挤压 |
| `bitcrush` | IN/GAIN/NOISE/FREQ/STEREO 被面板边缘裁切 |
| `compressor` | 尺寸固定，标签放大后互相挤压，右下角被截 |
| `crossovereq` | 交叉推子区标签与 "1/2" 重叠 |
| `delay` | DELAY/FDBK/RATE/AMNT 压到旋钮与背景 "LFO" 字样 |
| `dualfilter` | FREQ/RESO/GAIN 横向连成一片，第二个滤波器被裁 |
| `dynamicsprocessor` | INPUT/OUTPUT/ATTACK/RELEASE 被裁 |
| `flanger` | DELAY/RATE/Invert/MAXIMUM 重叠 |
| `frequencyshifter` | 背景 artwork 文字不缩放，与放大的标签重叠 |
| `granularpitchshifter` | 顶部 Rand/Stereo 被 LCD 压住、DELAY 被裁 |
| `multitapecho` | Length/Dry/Input/Size 横向重叠 |
| `reverbsc` | 标签溢出面板 |
| `waveshaper` | 底部 INPUT/OUTPUT/Clip input 叠在一起 |

可能的根因：部分面板的文字随桌面字体放大，而 artwork、旋钮图元与固定布局不缩放。各面板仍需分别验证，不能从拼图推断 `setMinimumSize + adjustSize()` 是否失效。

可选方案：

- **A** 逐面板重排（UI-3 的延续，工作量最大）；
- **B** 固定画布面板内的标题/标签改用设计字号（12/10px，不随桌面字体缩放），即"插件面板不跟随系统字号"，保持 artwork 比例；改动集中、风险低；
- **C** 把字体缩放整体应用到面板（含 artwork），效果最好但需要重写绘制。

优先对确认存在问题的面板采用 A；固定 artwork 的面板可按需考虑 C。B 会放弃系统字体放大的可访问性，不作为统一方案。

---

## 4. UI 路线图

### UI-1：侧栏与列表收尾（完成）

目标：把最近的列表统一工作收尾，避免回归。

- 确认 My projects / My samples / My presets 等 `FileBrowser` 页面都使用 `CompactItemDelegate` 和统一的箭头行为。
- 补搜索无结果状态；确认长名称、长翻译、窄侧栏下省略和 tooltip 正常。
- 已增加 `CompactItemDelegateTest`：内容胶囊宽度、最后一个字符不裁切。
- 已增加 `FileBrowserTest::arrowDoubleClickToggles`：快速双击箭头连续切换。
- 截图沿用现有版本，最终统一重做放在 UI-5。
- 运行 `FileBrowserTest`、`SideBarWorkspaceTest`、`FontScaleTest`、`InstrumentTrackTest`。

验收：默认主题，100%/125%/150%/200%，en/zh_CN/de_DE，窄侧栏；无整行色块、无文字裁切、无箭头误触发。

### UI-2：核心固定尺寸对话框（完成，视觉抽查）

目标：先处理用户最常看到的文本型固定尺寸。

- `RenameDialog`、`PeakControllerDialog`、`LfoControllerDialog`、`LadspaBrowser`、`SampleTrackWindow` 效果架、`EffectView`。
- 已完成 `PeakControllerDialog`：移除 256×64 固定尺寸，改用 `QVBoxLayout` + `bodyFont()`，修正误用的 "LFO Controller" tooltip。
- 已完成 `LfoControllerDialog`：移除 240×58 固定尺寸和绝对坐标，波形按钮/旋钮/倍率按钮改为 `QGridLayout` + `QHBoxLayout` + `QVBoxLayout`，背景随对话框尺寸缩放；100% 和 200% 下已目视检查。
- 已完成 `LadspaBrowser`：移除 500×480/400 固定尺寸，标签页改用 `QVBoxLayout`，插件列表和描述区随窗口伸缩。
- 已回退 `SampleTrackWindow`：保留固定窗口和 `SetFixedSize`；如需大字体，只加滚动/整体缩放，不改变窗口行为。
- `EffectView` 仍是效果架中的固定行高控件，高度按字体度量计算；它不是独立对话框，本轮保留其行高模型。
- 优先改用布局和字体度量；必要时加滚动区域。
- 200% 下检查文字边界、按钮/旋钮间距、长翻译和窄窗口。

验收：100%–200% 无文字裁切/重叠；对话框可调整大小；不改变工程行为和快捷键绑定。

### UI-3：插件固定尺寸对话框（布局子集完成，18pt 抽查通过）

目标：处理约 50 处固定尺寸插件面板。

建议按复杂度分批，每批独立提交：

1. Bitcrush、Delay、Compressor、SlewDistortion、StereoMatrix；`Eq` 已回退到固定画布审计。
2. DualFilter、DynamicsProcessor、FrequencyShifter、MultitapEcho、LOMM、CrossoverEQ。
3. GranularPitchShifter、SlicerT、AudioFileProcessor、Sf2Player、GigPlayer、Vestige。

每批：

- 用 `QLayout`/最小尺寸/字体度量替换固定坐标和固定高度。
- 保留画布类控件的逻辑尺寸，只调整周边文本和控制区。
- 检查 100%/150%/200%、长翻译、窄窗口。
- 回归 `setFixedSize` 数量，避免新增。

验收：插件面板在 200% 下不重叠、不裁切；宿主仍能正常加载/保存。

### UI-3b：自绘面板审计结论（完成，不重写）

结论：这批面板不做整批重写，只在 200% 下出现真实裁切/重叠时做最小修复。

| 面板 | 结论 | 原因 |
| --- | --- | --- |
| `SlewDistortion` | 不动 | 旋钮文字只走 tooltip/浮层，面板主体是 artwork |
| `LOMM` | 不动 | 同上，固定坐标主要是 artwork + LCD/按钮 |
| `Eq` | 不动 | 500×500 频谱是功能画布；只按需修轴标签 |
| `AudioFileProcessor` | 不动 | 固定画布是波形编辑器；最多修文件名省略 |
| `SlicerT` | 按需小修 | 底部标签框固定 50×20，18pt 可能裁切/重叠 |
| `Sf2Player` / `GigPlayer` | 按需小修 | `QLabel` 固定 `156×11`，18pt 高度可能不够 |
| `Vestige` | 不动 | 嵌入外部 VST UI，重写等于改宿主契约 |

重写不会让 artwork 里的文字变大，反而会破坏波形、频谱、拖拽区域和嵌入窗口。后续只对 `SlicerT` 底部控制条、`Sf2Player`/`GigPlayer` 标签做局部修复，其余保持现状。

### UI-4：排版与文案收尾（完成，截图随 UI-5）

- 清理剩余固定字号和硬编码 `font-size`；确认三档标准在所有核心界面生效。
- 逐插件统一参数名为 sentence case，不做全量重命名。
- 已完成第一批：`Compressor` 参数名改为 sentence case（RMS size、Lookahead length、Input balance 等），并修正 feedback 按钮误用的 "Soft Clip" 可访问名称。
- 已完成第二批：`Dispersion` 的 "DC Offset Removal"/"Remove DC Offset" 改为 sentence case；`DualFilter` 的 "Q/Resonance" 改为 "Q/resonance"。
- 已完成第三批：`LOMM` 的 Input/Output Volume、Upward/Downward Depth、High/Mid Crossover、Above/Below Threshold/Ratio、Attack/Release High/Mid/Low 等改为 sentence case；`SlewDistortion` 的 Slew Up/Down、Dynamic Slew、DC Offset Remover、Slew Link、Oversampling 标签改为 sentence case。
- 已完成第四批：`GranularPitchShifter` 的 Grain Size、Pitch/Spray Stereo、Fade Length、Minimum Allowed Latency、Ring Buffer Length 及范围预设改为 sentence case。
- 已完成第五批：`FrequencyShifter`、`Oscilloscope`、`Nes`、`StereoMatrix`、`SlicerT` 中可见的 Title Case 参数/提示改为 sentence case（Frequency shift、Window size、Noise frequency、Left to left vol、Fade out 等）。
- 已完成第六批：`Lb302` 的 VCF/Slide/Filter 标签与提示改为 sentence case；`Monstro` 修正 Osc 3 Stereo/Sync 两处大小写。
- 已完成第七批：`LadspaBrowser` 的 Available/Unavailable/Analysis 标签、`LadspaEffect` 的 Link Channels、`LadspaPortDialog` 的 SR Dependent 改为 sentence case。
- 已完成第八批：`MidiImport` 的 MIDI file/time signature 文案、`Vibed` 的 Impulse Editor、`VstBase` 的 Open/Save Preset、`Sid` 的 Pulse Width 改为 sentence case。
- 已完成第九批：`TempoSyncKnob` 与 `TempoSyncBarModelEditor` 的 "8th/16th/32nd Note" 改为 "note"。
- 已完成第十批：`FreeBoy` 的 "Shift Register width"、`SpectrumAnalyzer` 窗口选项的 "(Off)/(Default)" 注解改为 sentence case。
- `data/locale/en.ts` 由 Transifex 整体同步，本地不重新生成，避免一次上万行无意义 diff；新增/修改字符串随下次翻译同步进入。
- `(s)` 复数与单位空格复查：仅 `ControllerRackView` 的 `%n connection(s)` 保留，等待翻译提供 Qt 复数形式；其余核心界面未发现需批量修改的单位空格或组标题冒号。
- 三档缩放截图统一重做转到 UI-5。

验收：`FontScaleTest`、`CaptionWidgetsTest`、`UiFeedbackTest` 通过；本轮不改字号，100%–200% 无新增断层；`en.ts` 不在本分支产生整体 diff。

### UI-5：主题、图标与无障碍（图标迁移完成，主题/无障碍收尾）

目标：把图标语言 A 落到 `default`，补齐主题和可访问性，不改变主窗口结构。

图标迁移：

- 按 [`ui-spec.md`](ui-spec.md) §3.2 迁移；`legacy` 冻结。
- 首批 18 个 pilot（已迁入 `default`）：`play`、`pause`、`stop`、`record`、`undo`、`redo`、`add`、`close`、`save`、`open`、`folder`、`project_file`、`sample_file`、`search`、`metronome`、`gear`、`mute`、`solo`。
- 第二批 22 个基础图标（已迁入 `default`）：`instrument_track`、`sample_track`、`pattern_track`、`automation_track`、`master_volume`、`reload`、`clock`、`tempo_sync`、`edit_draw`、`edit_erase`、`edit_select`、`edit_cut`、`edit_copy`、`edit_paste`、`quantize`、`project_new`、`project_export`、`project_import`、`star`、`home`、`plugins`、`help`。
- 第三批 24 个（已迁入 `default`）：文件类型 `file`、`midi_file`、`preset_file`、`soundfont_file`、`vst_plugin_file`、`project_open_recent`、`folder_locked`；设置页 `setup_general`、`setup_audio`、`setup_midi`、`setup_directories`、`setup_performance`；乐器页签 `plugin_tab`、`env_lfo_tab`、`func_tab`、`fx_tab`、`midi_tab`、`tuning_tab`；混音/控制器 `mixer`、`new_channel`、`muted`、`controller`；状态 `info`、`error`。
- 第四批 24 个（已迁入 `default`）：编辑器 `edit_knife`、`edit_merge`、`edit_move`、`edit_rename`、`edit_unlink`、`edit_tangent`、`edit_draw_small`、`flip_x`、`flip_y`、`gridmode`、`proportional_snap`、`cut_overlaps`；arp `arp_up`、`arp_down`、`arp_up_and_down`、`arp_free`、`arp_random`、`arp_sort`、`arp_sync`；窗口/动作 `cancel`、`discard`、`restore`、`maximize`、`detach`。
- 第五批 33 个（已迁入 `default`）：轨道添加 `add_automation`、`add_folder`、`add_pattern_track`、`add_sample_track`；音符 `note`、`note_whole`、`note_half`、`note_quarter`、`note_eighth`、`note_sixteenth`、`note_thirtysecond`、`note_double_whole`、`note_none`、`note_triplethalf`、`note_tripletquarter`、`note_tripleteighth`、`note_tripletsixteenth`、`note_tripletthirtysecond`；文本格式 `text_block`、`text_bold`、`text_italic`、`text_under`、`text_left`、`text_center`、`text_right`；滚动/循环 `autoscroll_on`、`autoscroll_off`、`autoscroll_continuous_on`、`autoscroll_stepped_on`、`back_to_start`、`back_to_zero`、`loop_points_on`、`loop_points_off`。
- 第六批 32 个（已迁入 `default`）：状态/帮助 `dont_know`、`hint`、`ignore`、`uhoh`、`whatsthis`；文件/窗口 `unknown_file`、`unavailable_sound`、`factory_files`、`folder_opened`、`fullscreen`、`project_new_from_template`、`project_notes`、`project_saveas`、`exit`；播放/混音 `keep_stop_position`、`master_pitch`、`max_length`、`min_length`、`microtuner`、`piano`；编辑器/缩放 `songeditor`、`song_editor_snap`、`song_editor_zoom`、`zoom_x`、`zoom_y`、`analysis`；动作/工具 `apply`、`apply-selected`、`colorize`、`chord`、`scale`、`computer`。
- 第七批 24 个（已迁入 `default`）：自动化/幽灵音符 `automation`、`ghost_note`、`automation_ghost_note`、`clear_ghost_note`；自动化工具 `clear_notes_out_of_bounds`、`edit_draw_outvalue`、`progression_discrete`、`progression_cubic_hermite`；编辑器工具 `auto_resize`、`auto_resize_disable`、`fill`、`glue`、`tool`；小节/片段 `insert_bar`、`remove_bar`、`clone_pattern_track_clip`、`midi_cc_rack`、`pattern_track_btn`；步进/录音 `step_btn_add`、`step_btn_remove`、`step_btn_duplicate`、`record_accompany`、`record_step_off`、`record_step_on`。
- 第八批 20 个（已迁入 `default`）：波形按钮 `sin_wave`、`triangle_wave`、`saw_wave`、`square_wave`、`moog_saw_wave`、`round_square_wave`、`random_wave`、`white_noise_wave`、`exp_wave`、`usr_wave` 的 `_active`/`_inactive`；激活态用粗线、未激活用细线，不加灰、不加底板。
- 第九批 7 个（已迁入 `default`）：滤波器 `filter_lp`、`filter_hp`、`filter_bp`、`filter_notch`、`filter_ap`、`filter_2lp`；插件/端口 `ports`。
- 首批验收：16/24/48、深/浅底非空；无灰、无渐变、无文字；除 `gear`（1.5..22.5）外，内容 bbox 在 2..22。
- `speaker_slash` 作为 mute 的 checked 状态同步迁移，由代码设置并跟随 theme ink。
- 工具：`buildtools/icon-template.svg`、`buildtools/icon-audit.py`（audit / lint / sheet / compare，已完成）。
- 立即修：`sbarrow_left_d.svg`、`sbarrow_up_d.svg` 空文件；`sbarrow_*` 的 20%/0.01 透明度对比度（已完成）。
- 运行时：tint + 尺寸 token + `IconTest`（已完成）；track-ops、LeftRightNav 和菜单勾选已改为 code/base style；QSS 静态图标（滚动条、combobox、插件 stepper、分支、send/receive 箭头、slider/shadow）保留为已知例外。
- 迁移顺序：18 个 pilot → 40 个基础图标（工具栏、侧栏、文件类型、编辑器工具）→ 其余 UI；本轮 UI 图标迁移到此完成，共 207 个。皮肤/插件 logo 不在本轮范围。
- 非图标主题素材保持现状，不计入图标迁移：黑白键（`black_key*`/`white_key*`）、旋钮/推子（`knob*`/`fader_knob`/`*_slider`）、LED/LCD/CPU 表（`led_*`/`lcd_*`/`cpuload_*`）、图形/封面（`envelope_graph`、`lfo_graph`、`output_graph`、`lfo_controller_artwork`、`effect_plugin`、`pr_no_clip`、`splash`、`icon`、`icon_small`、`clip_rec`）、播放头（`playpos_marker`、`recording_playpos_marker`）、轨道把手（`track_op_grip*`）、步进按钮底板（`step_btn_off*`/`step_btn_on_*`/`step_btn_highlight`）、LFO 倍率文字（`lfo_x1*`/`lfo_x100*`/`lfo_d100*`）、发送指示（`mixer_send_*`）、选择光标（`cursor_select_*`）。
- 按旧版图形语义重新审视并重绘部分图标；实际桌面与小尺寸视觉验收仍需进行。
- 新旧图标及滚动条箭头的覆盖范围以 [迁移对照](icon-migration.md) 为准。

主题与无障碍：

- `classic` 主题已删除（PNG、无 `@2x`、缺图标，已不再随包发布）；默认主题已无 PNG。
- 按真实背景检查链接/正文/禁用/选中对比度，尤其是 About、Project Notes、侧栏。
- 对比度抽查：default tooltip 14.2:1、菜单选中 10.5:1；禁用菜单文字 3.2:1。
- 补测 165 Hz/Wayland 下侧栏滑动和按钮反馈动画。
- 焦点环只在**键盘获得焦点**时出现：`KeyboardFocusTracker` 在 `FocusIn` 时按 `QFocusEvent::reason()` 给控件打 `lmmsKeyboardFocus` 属性，`LmmsStyle::PE_FrameFocusRect` 与 QSS 的 `QToolButton[lmmsKeyboardFocus="true"]:focus` 只在这时绘制。鼠标点击对话框按钮不再留下绿圈，和工具栏按钮一致。
- 可聚焦性：`ToolButton`（工具条/传输条）改为 `Qt::TabFocus`（可用 Tab 到达，鼠标点击不聚焦）；`AutomatableButton`（含 `LedCheckBox`/`PixmapButton`）默认 `TabFocus`，但轨道头、混音台通道、乐器/采样轨窗口这些密集区域显式设回 `NoFocus`，避免 Tab 被几十个 LED/mute/solo 淹没。自绘按钮通过 `AutomatableButton::paintKeyboardFocusRing()` 画同一圈焦点环。
- 输入框、列表/树仍保留 `:focus` 描边（表示"当前编辑目标"，点击也应可见）。
- 可访问名称：`AutomatableSlider`、`ComboBox`、`LcdWidget`（取其 label）、`TrackLabelButton`（取完整轨道名，而不是被省略的显示文本）、`MixerChannelView`（通道名）都已显式设置；`AccessibleNameSync` 现在在 ToolTipChange / Show / Polish 时把 tooltip 补成名称（之前只在 tooltip 变化时），已有名称不会被覆盖。列表/树的行文本来自模型，省略只是绘制效果，读屏拿到的是完整文本。
- 动画：自定义动画（按钮 hover、neon 光、`UiFeedback` flash/pulse、子窗口、侧栏、文件浏览器、`FadeButton`）统一走 `LmmsStyle::uiAnimationDuration()`，系统关闭动画时直接落到最终状态（`FadeButton` 本轮补齐）。
- Tab 顺序：新增 `TabOrderTest`，覆盖 `AboutDialog`、`RenameDialog`、`ExportProjectDialog`、`SetupDialog`（`EffectSelectDialog` 已有单独测试）——断言"每个可 Tab 聚焦的控件都能到达、环里没有重复、从标签条能进入页面、从最后一个字段能到 OK、Tab 键不会停在数值框内部的 line edit 上"。
- `SetupDialog` 的焦点环现在是"标签条 → 页面字段 → OK/Cancel"：之前页面先构建，标签条排在环尾，从最后一个选项按 Tab 要经过 5 个标签按钮；构造末尾按当前环序重排一次（`setTabOrder` 逐对应用），测试会断言"标签条在最前"和"最后一个字段一步到 OK"。
- 仍需人工过一遍（需要完整 GUI 才能构造）：插件窗口与插件对话框、乐器/采样轨窗口、混音器通道、Project Notes、微调器。
- 已完成键盘焦点第一批：`EffectSelectDialog` 的 Tab 顺序改为搜索框 → 插件列表 → 分类按钮 → Rescan → OK/Cancel；列表和分类按钮恢复键盘焦点，列表补可访问名称/描述，Enter 直接确认；新增 `EffectSelectDialogTest` 覆盖 Tab/Shift+Tab 与可访问名称。
- 可访问名称：`FloatModelEditorBase`、`Knob`、`AutomatableButton` 从模型名或标签生成 accessible name；`CaptionWidgetsTest` 覆盖按钮名称。

验收：`default` 主题 100%–200%；已迁移图标按清单检查；`IconTest` 通过；键盘可完成主要操作；动画可关闭且不阻塞操作。

### UI-6：按钮规范与迁移（迁移完成，检查待复核）

规范见 [`ui-spec.md`](ui-spec.md) §2.4。目标是把按钮从"按实例写样式"改成"按角色取样式"。

已完成：

- 光效统一：`installNeonToolButtons()` 覆盖全部编辑器工具条（Song Editor / Piano Roll / Automation / B+B），`NeonIconLight` 覆盖轨道头与混音台；140ms 升、500ms 降，短按必达满亮。
- 取消实例化的 `:checked` 底壳（轨道头、混音台、循环按钮），选中只亮图标。
- 混音台 mute/solo 与 stepper 的背景并入轨道头材质（第一批合并）。

迁移记录

- [x] 增加 `lmmsRole` / `lmmsSize` 动态属性与 QSS 角色规则块，先迁工具条（编辑器工具条、轨道头、混音台已打标）。
- [x] 用"薄板"材质与 6/5px 圆角替换编辑器工具条、轨道头与混音台的材质；工具栏背景同时压平。试样见 `ui-ux-shots/button-role-probe.png`。
- [x] 侧栏 6 个页面按钮改为 `nav` 角色：去掉旧渐变，选中态用填充加深（同标签页语言）。
- [x] 对话框文字按钮改用薄板 + 5px 圆角（`QDialog QPushButton` 上下文选择器，Qt 自建按钮无法逐个打标）。
- [x] 插件 stepper（`LeftRightNav`）改为 `action` + `compact` 角色与代码图标，不再使用 QSS `image:`。
- [x] 侧栏 `nav` 按钮接入角色；对话框按钮按规范使用 `QDialog QPushButton` 上下文选择器。
- [x] 插件面板 stepper 从 QSS `image:` 迁到代码图标。
- [x] `buildtools/button-audit.py` 检查实例 ID 规则与角色/尺寸取值，例外集中在脚本里。
- [x] 出"角色 × 状态 × 尺寸"矩阵截图：`ui-ux-shots/button-matrix-{dark,track,mixer}.png`。
- [x] 旧渐变 chrome 已删除（`qlineargradient` 底板、`shadow_p.svg` 内阴影、2px 圆角）：无角色的 `QToolButton` 也改用同一块薄板，`QLineEdit` 内嵌清除按钮改为透明图标。
- [x] 分割按钮（`popupMode="1"`）补齐角色状态圆角：主导航面与箭头只在最外侧圆角，悬停/选中不再变形。

2026-12-16 复核发现 [按钮检查](../buildtools/button-audit.py) 对 [默认主题](../data/themes/default/style.css) 报告 1 项偏差。`#mainWindowCloseButton:hover` 使用实例选择器，脚本只登记了 `#subWindowCloseButton`。复核主窗口关闭手势、悬停状态和角色规则后再决定如何处理。

---

## 5. 验收与回归

### 5.1 必跑测试

```bash
# 从 UI 工作树根目录运行。并行构建时按工作树分配可用核心。
jobs=$(( $(nproc) - 6 ))
if (( jobs < 1 )); then jobs=1; fi
cmake --build build-ui -j"$jobs"
env -u DISPLAY -u WAYLAND_DISPLAY QT_QPA_PLATFORM=offscreen \
    ctest --test-dir build-ui/tests -j"$jobs" --timeout 300 --output-on-failure
```

单独用 X11 跑带 `x11` 标签的测试，命令见 [测试入口](../tests/README)，把构建树替换为 `build-ui`。两个工作树的 GUI 测试错开运行。

### 5.2 静态检查

```bash
# 不应新增内联固定字号
grep -rnE 'font-size:\s*[0-9]+pt' data/themes/*/style.css
grep -rn 'font-size' src/gui --include='*.cpp'

# 不应新增固定尺寸（有意识例外需说明）
grep -rn 'setFixedSize\|setFixedHeight\|setFixedWidth' src/gui plugins --include='*.cpp'

# 快捷键不应进入可译文本
grep -rn 'tr([^)]*Ctrl+' src/gui --include='*.cpp'

# 不应新增 (s) 复数
grep -rnE 'file\(s\)|note\(s\)|octave\(s\)|time\(s\)' src/gui plugins --include='*.cpp'

# 图标：只 lint 本次改动/新增的 24 网格图标
# 用实际修改的文件和图标名替换示例
python3 buildtools/icon-audit.py lint data/themes/default/{play,stop}.svg
python3 buildtools/icon-audit.py sheet --theme default --only play,stop --out "$(mktemp -d)"
python3 buildtools/button-audit.py --theme default
```

> 全量 lint 会报出历史图标的尺寸、渐变和文字问题。`record.svg` 的红色描边和填充也会触发硬编码颜色检查，按 [录音图标规范](ui-spec.md) §3.2 单独复核。按钮检查的现存偏差见 UI-6。

### 5.3 视觉验收

- 只验收随包安装的 `default`。`legacy` 是对比快照，`classic` 已移除。
- 字体/缩放：100%、125%、150%、200%。
- 语言：en、zh_CN、de_DE；长翻译优先。
- 窗口：默认宽度 + 窄窗口；侧栏可拖动宽度。
- 重点界面：主窗口、Song Editor、Mixer、FileBrowser、PluginBrowser、EffectSelectDialog、About、RenameDialog、插件控制面板。
- 检查：文字/图标不裁切、不重叠；选中/悬停/焦点清晰；滚动条只在需要时出现；键盘可操作。

### 5.4 截图环境

视觉检查使用 Xephyr 和窗口管理器。以下示例使用独立配置，结束后关闭测试窗口及对应的嵌套会话。

```bash
probe_dir=$(mktemp -d)
Xephyr :6 -screen 1600x1000x24 -ac -noreset -no-host-grab -title "LMMS UI test" &
DISPLAY=:6 matchbox-window-manager &
DISPLAY=:6 QT_QPA_PLATFORM=xcb QT_FONT_DPI=96 \
  LMMS_DATA_DIR=$PWD/data LMMS_PLUGIN_DIR=$PWD/build-ui/plugins \
  ./build-ui/lmms -c "$probe_dir/lmmsrc.xml" --geometry 1600x1000+0+0 &
```

参考截图位于 `doc/ui-ux-shots/`，优先使用：

- `font-scale-100.png`、`font-scale-150.png`、`font-scale-200.png`
- `font-review-about.png`、`font-review-browser.png`
- `effect-select-200.png`、`lfo-wave-redraw.png`

---

### 5.5 缩放与窗口审计（2026-11-28）

已实际检查：

- 主窗口从 1600×1000 缩小到 1000×700、再放大到 1500×950：工具栏、MDI 区和混音器没有出现控件重叠；窗口变窄时右侧 MDI 子窗口会被主窗口裁剪，这是 Qt MDI 自身的布局行为。
- Song Editor 子窗口移动后，轨道头、时间线和工具栏仍保持对齐；子窗口不会随主窗口自动缩放。
- LFO 控制器在 100% 和 200% 字体下已打开检查，布局无裁切。
- 已改为布局驱动的插件面板已完成 18pt 抽查；Delay 的 18pt 检查发现并修复了插件无法加载的问题。

#### 逐插件代码审计

已改为布局驱动的面板：

| 面板 | 对话框固定尺寸 | 绝对定位 | 备注 |
| --- | --- | --- | --- |
| PeakControllerDialog | 无 | 无 | 布局 + 拉伸 |
| LfoControllerDialog | 无 | 无 | 100%/200% 已目视 |
| LadspaBrowser | 无 | 无 | 标签栏 72px 图标列固定 |
| StereoMatrix | 无 | 无 | 4 旋钮布局；已抽查 |
| Bitcrush | 无 | 无 | IN/中心/OUT 三段 |
| CrossoverEQ | 无 | 无 | 旋钮/推子布局 |
| Delay | 无 | 无 | 左旋钮 / 中 XyPad / 右推子 |
| DualFilter | 无 | 无 | 两段滤波器 |
| FrequencyShifter | 无 | 无 | 四段布局；旋钮自身尺寸固定 |
| MultitapEcho | 无 | 无 | 双图形 + 底部控制 |
| DynamicsProcessor | 无 | 无 | 图形 + 控件布局 |
| GranularPitchShifter | 无 | 无 | 4×4 网格 |

剩余固定尺寸只出现在 Knob、PixmapButton、Ladspa 图标列等非文本控件上，属于预期。`StereoMatrix` 和 `CrossoverEQ` 已补 `adjustSize()`。

已目视抽查 9pt/18pt 默认窗口和放大窗口：

- `StereoMatrix`：主要文字在 artwork 里，160×185 保持稳定，没有文字重叠。
- `Bitcrush`：9pt 初始 200×128，18pt 212×148，标签和旋钮没有重叠。
- `CrossoverEQ`：9pt 167×225，18pt 167×236，标签仍能放下。

其余布局驱动面板的 18pt 抽查（默认窗口 + 放大窗口）：

- `Delay`：9pt/18pt 均为 300×208；标签随字体放大且可读，拉伸到 480×268 后布局跟随。18pt 下 "RATE" 标签会压住背景 artwork 的 "LFO" 字样，9pt 也有同样遮挡，属于固定背景遗留，不影响操作。
- `DualFilter`：18pt 标签完整；下拉框会自动缩小字号适配高度，无裁切。
- `FrequencyShifter`：面板文字全部在 artwork 中，9pt/18pt 截图一致；没有新增裁切，但 artwork 文字不随字体放大。
- `GranularPitchShifter`：同上，4×4 网格和 artwork 标签不随字体缩放，无裁切。
- `DynamicsProcessor`：18pt 的 INPUT/OUTPUT/ATTACK/RELEASE 与右侧三档按钮均完整，无重叠。
- `MultitapEcho`：18pt 的 Length/Dry/Stages 与 Swap inputs 都在固定面板内，无重叠。

Delay 回归：布局化提交只声明了 `resizeEvent()`/`updateBackground()` 却没有定义，导致 `libdelay.so` 因未解析符号无法加载；已补上实现，并通过插件加载路径确认。

已知边界：

- MDI 子窗口默认不参与主窗口的自动排列；主窗口变窄时可能被裁剪，需要另行实现自动排列或限制。
- 固定画布插件（Eq、SlewDistortion、LOMM、SlicerT、AudioFileProcessor、Sf2/Gig/Vestige）保留原设计，优先用滚动/整体缩放而不是重排。
- 插件面板的 200% 逐项验收仍有 backlog；当前以代码审计 + 抽查为准，不作为本轮发布阻塞项。

### 5.6 缩放与语言矩阵（2026-12-01）

`ui-ux-shots/scale-{100,125,150,200}-en-{main,sf2,slicert}.png` 与
`ui-ux-shots/scale-{100,150}-{de,zh}-{main,sf2,slicert}.png`。
每次启动前把桌面字体设为 9 / 11.25 / 13.5 / 18 pt 再构建 GUI，等价于
100 / 125 / 150 / 200% 的真实启动（而不是启动后再改字体）。

结论：

- 125% 与 150%：主窗口、Sf2Player、SlicerT 均无裁切或重叠；德语/中文长文本在 150% 下正常。
- 200%：轨道头 VOL/PAN 标题完整、乐器窗口完整、控制器机架正常；时间签名标题已与 TEMPO/MIN 同基线。
- `SEC`/`MSEC` 在 200% 下相邻但不重叠。
- 200% 下时间签名：`4/4` 数字完整、`TIME SIG` 与 TEMPO/MIN 同基线；`/` 分隔符改为按 LCD 高度绘制的斜线（原来是一个随字体变高的小字号标签，会把整行撑高、且比数字小一圈）。

---

## 6. 变更记录

- 2026-12-04：修复对话框标题栏相关的崩溃与裁切：窗口销毁时清理 `WindowChrome` 的记录（About 关闭后重开、Browse 文件对话框不再闪退）；零边距布局也补标题栏内边距（设置页导航第一块、恢复工程提示框内容不再压到标题栏下）；`QMessageBox` 在 show 重建布局后重新应用边距并在绘制前兜底；设置页 48 px 图标改为按底座居中绘制发光图标，齿轮不再被裁掉。
- 2026-12-03：进度对话框改用带布局的 `ProgressDialog`（载入工程、导入 MIDI 共用），因此也获得 LMMS 标题栏和 8 px 圆角；对话框圆角改为与主窗口一致的透明背景自绘方式，不再对顶层窗口使用 `QGraphicsEffect`，修复设置/关于窗口在合成桌面上内容透明、位置错乱的问题。
- 2026-12-03：修复 QMessageBox 内容被标题栏遮住：消息框在 show 时会重建布局并重置边距，现在保存原始边距并在 show 时重新应用，消息框按新尺寸 `adjustSize()`，图标和文字完整显示。
- 2026-12-03：彩色插件图标的子窗口不再把 logo 染成状态色：检测到不透明底色或高饱和度的图形图标时保留原色，改在图标左侧画 2 px 的绿色状态灯条（亮度跟随激活动画）；单色编辑器图标继续点亮图标本身。
- 2026-12-03：所有自绘窗口栏的对话框（含导入工程的 `Import file` 文件对话框）都使用 8 px 圆角：合成桌面用透明背景 + 抗锯齿裁切，未启用合成的 X11 用窗口遮罩；`ui-spec` §3.1 新增窗口圆角条款。
- 2026-12-03：新增应用级 `WindowChrome`：所有带布局的 LMMS 对话框和宿主插件窗口改用 LMMS 标题栏（图标、居中标题、关闭、可拖动，可调整大小的窗口补回边缘缩放）；`ui/ownwindowframe` 关闭时回到系统装饰。自绘固定画布且无布局的窗口仍保留系统窗口栏。
- 2026-12-03：主窗口标题栏的标题改为在整个标题栏内居中（图标仍在左侧、窗口按钮在右侧），标题过长时按两侧较小空间对称省略。
- 2026-12-03：修复合成平台主窗口内部透出后面窗口的问题：透明窗口不再有 Qt 的自动背景填充，主窗口现在自己绘制 `QPalette::Window` 面板底（非最大化时按 8 px 圆角），侧栏页面边距等透明区域不再漏出其他窗口。
- 2026-12-03：修复 Wayland 下主窗口恢复后四角仍是直角：Wayland 不支持顶层遮罩，改为 `WA_TranslucentBackground` + 标题栏/状态栏自绘圆角（只圆外侧两角，最大化/全屏为直角）；X11 保持遮罩方案。
- 2026-12-03：主窗口默认改用 LMMS 自绘标题栏（设置 → General → “Use the LMMS window frame”，默认勾选，改后需重启）：标题栏含图标、标题、最小化/最大化/关闭，菜单栏移到标题栏下方，窗口非最大化时保持 8 px 圆角；关闭该选项则恢复系统窗口装饰。拖动和边缘缩放通过 `startSystemMove` / `startSystemResize` 交给窗口管理器。
- 2026-12-03：主界面工作区倒 8 px 圆角，所有子窗口（Song Editor、Mixer、Controller Rack 等）也使用 8 px 圆角；窗口标题栏、边框与内容一起被圆角遮罩裁切，边框沿圆角绘制，脱离工作区或系统最大化时恢复直角。
- 2026-12-03：滚动条箭头放大（水平 6×8、垂直 8×6），并以 handle 所在滑道的中心对齐；原先按整个滚动条控件中心定位，因 3 px 滑道偏移而显得偏上/偏左。
- 2026-12-03：凹槽统一为平面：主工具栏的主音量/音高滑杆、主输出示波器与 CPU 负载条改为画布色 `#1f2329` + 1 px 中性边框；混音台每条通道的电平表槽改用更深的工作区色 `#1b2025`，去掉渐变与亮暗边。
- 2026-12-03：进度条补上主题样式：槽为画布色 + 1 px 中性边框、5 px 圆角，填充为 `#32373d`、4 px 圆角并内缩 1 px；载入工程时的 85% 进度条不再出现方角。
- 2026-12-03：窗口开关改为按可见性工作：窗口已经显示时，无论哪个子窗口处于活动状态，点一次就关闭，不再先抢回焦点；隐藏时点击仍会显示并聚焦。微调器的菜单入口和乐器页编辑按钮保持“打开/前置”语义。
- 2026-12-03：传输键的悬停/按下高亮改为按钮绘制器自绘：矩形贴合底座边框内侧（不再比边框小一圈），悬停按 140 ms 淡入 / 500 ms 淡出，按下即时满强度；固定尺寸的高亮 SVG 已删除。
- 2026-12-03：传输键使用常驻实体底座：`transport` 角色统一覆盖播放、录音、伴奏录音、停止和步进录音（公共 `Editor` 与 Song Editor 两条创建路径都打了标）；整组共用一块 `#32373d` 底板，外沿是按钮规范的 1 px `#373c42` 中性边框，只有外侧两端圆角，键间不画分隔线；悬停/按下用 6 px 圆角高亮，绿灯和红灯仍由图标承载。
- 2026-12-03：控制器机架的滚动区域去掉默认凹陷边框：`QScrollArea` 自带的暗色上/左边不再在窗口里画出一个内框，滚动区域与窗口面板同色。
- 2026-12-03：设置页的数字字段与路径字段并入平面字段材质：数字框改用控件区底 + 中性边框，步进器不再有独立底板和亮暗分隔，只在悬停/按下时填充；路径输入框改为画布色 + 中性边框。
- 2026-12-03：按钮材质按用途收平：工具栏图标行常态透明，轨道头/混音台紧凑按钮用淡底弱边，独立文字按钮用控件区底 + 中性边框，侧栏只在当前页画整块圆角底；删掉按钮层的亮顶边/暗侧边，保留 15% 白悬停与焦点绿框。
- 2026-12-02：主工具栏接入 neon（14 个按钮），窗口开关改为可选中并与窗口可见性同步。
- 2026-12-02：乐器 MIDI 页的收/发菜单按钮在菜单打开时点亮。
- 2026-12-02：侧栏页面按钮补齐薄板材质、顶光方向与 30 px `nav` 盒（24 px 图标、4 px 间距）；当前页改为点亮图标。
- 2026-11-30：删除 `classic` 主题（269 个 PNG、无 `@2x`、比 `default` 缺 29 个名字）；主题选择器只剩 `default` 与 `legacy` 快照。
- 2026-11-29：新增 `ui-spec.md` §2.4 按钮规范并登记 UI-6；neon 光效已覆盖全部编辑器工具条、轨道头与混音台。
- 2026-11-28：清理重复图标：`recover` 改为盾牌+勾，`progression_linear` 改为直线节点，删除未引用的 `note_eight`。
- 2026-11-28：UI 图标迁移完成，共 207 个；剩余主题素材均为非图标资源或 QSS 静态资源。
- 2026-11-28：图标第九批 7 个滤波器/端口图标迁入 `default`；已迁移图标累计 207 个。
- 2026-11-28：图标第八批 20 个波形按钮迁入 `default`；已迁移图标累计 200 个。
- 2026-11-28：图标第七批 24 个自动化/片段/步进/录音/工具图标迁入 `default`；已迁移图标累计 180 个。
- 2026-11-28：图标第六批 32 个状态/文件/播放/缩放/工具图标迁入 `default`；已迁移图标累计 156 个。
- 2026-11-28：图标第五批 33 个轨道添加/音符/文本/滚动图标迁入 `default`；已迁移图标累计 124 个。
- 2026-11-28：图标第四批 24 个编辑器/arp/窗口图标迁入 `default`；已迁移图标累计 91 个。
- 2026-11-28：第三批 24 个文件/设置/页签/状态图标迁入 `default`；已迁移图标累计 67 个。
- 2026-11-28：第二批 22 个基础图标迁入 `default`；基础图标累计 40 个。
- 2026-11-28：track-ops 和 LeftRightNav 图标改由代码设置并跟随 theme ink；菜单勾选改用 base style。
- 2026-11-28：实现图标 tint（`currentColor` + icon tokens）、尺寸 token 和 `IconTest`；18 个 pilot 图标迁入 `default`。
- 2026-11-28：新增 `buildtools/icon-template.svg` 和 `buildtools/icon-audit.py`；修复 `sbarrow_*` 的空箭头与低对比度。
- 2026-11-28：拆分规范与任务；规范移至 `doc/ui-spec.md`，本文只保留路线图、任务状态、已知问题、验收和变更。
- 2026-11-28：冻结图标设计语言 A（`ui-spec.md` §3.2）；改造前的 `default` 完整快照为 `data/themes/legacy`。
- 2026-11-28：合并旧的 UI 任务、审计、文案、手势、颜色/布局文档为本分支 UI/UX 文档（现拆分为 `ui-spec.md` 与本文）；删除 VST/LV2/PDC 等非 UI 设计文档（代码保留）。
- 2026-11-28：三档字号调整为 13/10/8；侧栏列表统一为 `CompactItemDelegate`，加入内容选中胶囊、箭头 hover 和快速双击箭头切换。
- 2026-11-28：完成 UI-1 验收，新增 `CompactItemDelegateTest` 和箭头双击回归测试。
- 2026-11-28：UI-2 开始，`PeakControllerDialog` 改为弹性布局。
- 2026-11-28：混音器分隔条按实际通道宽度调整；效果器架滚动条按需显示；文件浏览器/插件浏览器选中样式统一。
- 2026-11-28：合并旧的 UI 任务、审计、文案、手势、颜色/布局文档为本文件；删除 VST/LV2/PDC 等非 UI 设计文档（代码保留）。
- 2026-11-28：`LfoControllerDialog` 改为布局驱动，移除固定尺寸和绝对坐标。
- 2026-11-28：`LadspaBrowser` 改为可伸缩布局，移除标签页固定尺寸。
- 2026-11-28：回退 `SampleTrackWindow` 的可调整大小改动，恢复固定窗口。
- 2026-11-28：UI-3 开始，`StereoMatrix` 移除固定尺寸并缩放背景。
- 2026-11-28：`Bitcrush` 改为三段布局，移除固定尺寸和绝对坐标。
- 2026-11-28：`CrossoverEQ` 移除固定尺寸并缩放背景。
- 2026-11-28：`Delay` 改为三栏布局，移除固定尺寸和绝对坐标。
- 2026-11-28：回退 `Eq` 的布局重写，恢复固定画布，后续按 200% 审计决定是否加滚动/整体缩放。
- 2026-11-28：`DualFilter` 改为左右两段布局，移除固定尺寸。
- 2026-11-28：`FrequencyShifter` 改为四段布局，移除固定尺寸和绝对坐标。
- 2026-11-28：`MultitapEcho` 和 `DynamicsProcessor` 改为布局驱动，移除固定尺寸。
- 2026-11-28：`GranularPitchShifter` 改为网格布局，移除固定尺寸和绝对坐标。
- 2026-11-28：UI-3 的普通布局面板完成；Slew/LOMM/SlicerT/AFP/Sf2/Gig/Vestige 归入 UI-3b 自绘重写。
- 2026-11-28：在 18pt 环境下检查主窗口和 LFO 控制器，无裁切/重叠；LadspaBrowser 和 SampleTrackWindow 的 200% 目视仍待补。
- 2026-11-28：UI-5 可访问性批次：`EffectSelectDialog` 键盘 Tab/Enter、经典主题焦点轮廓、旋钮/按钮可访问名称；新增 `EffectSelectDialogTest`。
- 2026-11-28：UI-5 对比度批次：两主题禁用菜单文字提升到 3:1 以上并记录抽查值。
- 2026-11-28：UI-3b 决策：自绘面板不整体重写，只对 SlicerT 底部标签、Sf2/Gig 标签做按需最小修复。
- 2026-11-28：完成 UI-3 六个布局面板的 18pt 抽查；修复 Delay 因缺少 `resizeEvent()`/`updateBackground()` 定义而无法加载的问题。
