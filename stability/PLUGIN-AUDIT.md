# 插件兼容性排查报告（2026-11-30）

排查对象：本机所有已安装的 LV2 / VST2 / VST3 插件，以及新安装的 Dussek、OB-Xf。
工具：

- `tests/stress/plugins/audit_cache.py`：以 LMMS 扫描缓存为权威清单，逐 class 建工程渲染，检测无声/崩溃/超时；VST3 会展开 `classes[]`（lsp-plugins 一个 bundle 有 194 个 class）。
- `tests/stress/plugins/plugin_gui_audit.py`：在真实 XWayland 会话打开插件编辑器（GuiStress `plugin_ui`），xwd 抓窗口、黑屏/空白检测、网格点击/拖拽检测交互。
- 运行环境：LMMS 1.3.0-alpha.2.589 + 最新 develop (`745b58d70`)，XWayland `:0`。

## 1. 扫描（scan）结果

| 格式 | 缓存条目 | 成功 | 失败 | 磁盘覆盖 |
|---|---|---|---|---|
| LV2 | 284 | 270 | 14 | 58 个 bundle，无遗漏（除 carla 内部无效项） |
| VST2 | 223 | 213 | 10 | `/usr/lib/vst` 222 个 .so 全部覆盖 |
| VST3 | 18 | 17 | 1 | 19 个 bundle，1 个缺失 |

发现：

1. **真实扫描缺失：`/usr/lib/vst3/MT-PowerDrumKit.vst3`**
   - `lmms-vst3-scanner` 对该 bundle 直接 SIGSEGV（rc=139），LMMS 记录 `Scanner crashed`，插件不出现在浏览器。
   - `~/.vst3/MT-PowerDrumKit.vst3` 同版本副本可正常扫描；属于该 bundle/版本与扫描器组合触发的崩溃。
2. **噪声，不是真实缺失**
   - LV2 14 条 `invalid LV2 plugin` 全部来自 `carla.lv2` 的内部模块（Carla 自己才认识），宿主扫描器判无效属预期。
   - VST2 10 条 `not a loadable VST2 plugin` 是 `/usr/lib/carla/*.so` 被目录扫描误当 VST2，属噪声。
   - VST3 多 class 不是问题：lsp-plugins 的 194 个 class 都在缓存的 `classes[]` 里，由 `Vst3SubPluginFeatures` 全部列出。

## 2. 发声（audio）结果

每个 instrument 用固定音序渲染 4 秒，峰值 < 40 记为 silent。

| 格式 | 通过 | 静音 | 说明 |
|---|---|---|---|
| LV2（18 个） | 14 | 4 | DrumGizmo / liquidsfz / Pianoteq / ACE Fluid：需要鼓组、SFZ、授权或 SoundFont |
| VST2（20 个，无 DISPLAY） | 2 | 18 | 远程宿主需要 X；无 X 时 Dexed/Obxd 等全部加载失败 |
| VST2（20 个，有效 XAUTHORITY） | 4 | 16 | Dexed、Obxd 恢复；其余是采样器/Carla 模块，需要内容或配置 |
| VST3（24 个） | 7 | 17 | 15 个是采样器类（DecentSampler/Numa/drumlabooh/sforzando 等，需要音色）；Dussek、Weidinger 例外 |

### 2.1 系统性问题 A：无 X 时 VST2 全部加载失败（审计已适配 Xvfb）

无 `DISPLAY` 的离屏渲染：

```
Failed to connect to the X Server.
Remote plugin exit code: 1
Could not load the VST2 plugin '/usr/lib/vst/Dexed.so'
```

`QT_QPA_PLATFORM=offscreen` 已设置，但 VST2 远程宿主/插件在加载阶段仍尝试连接 X，导致整个插件加载失败、输出静音。给子进程有效的 `XAUTHORITY` 后 Dexed（peak 4115）、Obxd（peak 10366）立即恢复。

**审计适配（2026-12-01）**：`audit_cache.py` 现在优先使用已有 `DISPLAY`；
否则自动启动私有 Xvfb（`tests/stress/xvfb.py`）；没有 Xvfb 时把 VST2 条目标为
`skipped` 并提示安装/设置 DISPLAY，不再误报 silent。本机安装 Xvfb 后，
无 DISPLAY 的 VST2 审计 Dexed/Obxd 均为 pass。

**影响**：命令行/服务器/无头批量渲染中的全部 VST2 乐器；桌面会话通常不受影响（除非 X 认证失效）。
**建议修复**：VST2 宿主在仅有音频时不应初始化 GUI/X；把 `XOpenDisplay` 延迟到真正请求编辑器时并对空指针做保护；或宿主自行拉起 Xvfb。优先级最高。

### 2.2 系统性问题 B：Dussek / Weidinger VST3 无音频（已修，见第 7 节）

- 两者 UI 正常（编辑器 1800×1248、点击有响应），VST3 状态加载成功，但渲染峰值恒为 0（release 与 ASan 一致）。
- 扫描信息：Dussek 有 **2 个输入通道**，Weidinger 0 输入、2 输出；OB-Xf（正常发声）0 输入。
- 怀疑点：VST3 宿主对带输入总线的乐器处理、或这两个插件依赖的 MIDI/事件路径；需加日志确认 `process()` 输出缓冲是否非零。
- LV2 版本可单独复验（Dussek/Weidinger 的 LV2 安装包同时存在）。

### 2.3 其余静音

均为内容依赖，不是宿主缺陷：DrumGizmo（需鼓组）、liquidsfz（需 SFZ）、DecentSampler/Numa/drumlabooh/sforzando（需音色库/授权）、Carla 模块（需配置）、Sampler/Trigger 系列（需样本）。

## 3. GUI 结果

方法说明：xwd 抓不到 OpenGL 表面（会显示为黑），因此“黑屏”结果需要结合真实观感确认；软件渲染 UI 的结论可靠。

| 插件 | 结果 |
|---|---|
| OB-Xf（LV2/VST3） | 编辑器正常渲染，点击/拖拽有像素变化（交互正常） |
| Dussek / Weidinger（VST3） | 深色主题但非黑屏；点击有 14–22% 像素变化 |
| DecentSampler（VST3） | 正常渲染（195 色），非黑屏 |
| **Numa Player（VST3）** | 用户确认：**打开后先黑一会，随后正常加载出来**；xwd 对 GL 表面只能抓到黑图，因此早先的“黑屏”是慢加载 + 截图限制，不是 bug |
| **MT-PowerDrumKit（VST3）** | **编辑器单一颜色（std=0，unique=1）→ 空白窗口** |
| LV2 内置/通用面板 | 前 6 个样本均非黑屏；JC303 对盲点击无反应（面板控件需要精确拖拽，属自动化误判） |

“控件无法交互”未发现普遍性事件丢失：能显示内容的编辑器对点击/拖拽都有响应；黑屏/空白窗口自然无法交互。

## 4. 复现命令

```bash
cd /home/jonas/文档/Projects/LMMS_verify

# 全量发声审计（无头；VST2 需要有效 XAUTHORITY 才能区分环境问题）
python3 tests/stress/plugins/audit_cache.py --build build-release \
    --role instrument --timeout 90 --run-id audit-instruments

# 真实 XWayland 上的 GUI 审计
python3 tests/stress/plugins/plugin_gui_audit.py --build build-release \
    --name "Numa Player" --format vst3 --hold 16 --run-id gui-numa
```

## 5. 建议的修复优先级

1. **VST2 无头加载**（影响面最大）：延迟 X 初始化/无显示时回退，确保离线渲染可用。
2. **VST3 扫描器崩溃隔离**：对 `MT-PowerDrumKit` 这类 bundle，扫描器应按 class 隔离或在崩溃后保留已扫描结果，避免整个 bundle 丢失。
3. **Dussek/Weidinger VST3 音频**：检查输入总线与 MIDI 事件投递，比较 OB-Xf 与它们的 `process()` 输出。
4. **黑屏 UI（Numa/MT）**：确认是否 OpenGL/X11 子窗口嵌入问题；可对比 Carla/JUCE 宿主中的表现，再决定是宿主修复还是插件侧渲染限制。
5. GUI 自动化：对“通用参数面板”改为定位具体控件，而不是盲点击，以降低误判。

## 6. 修复进展（2026-12-01）

### 已修：VST3 扫描器崩溃隔离

- `lmms-vst3-scanner` 新增 `--class-ids` 与 `--class-id <id>`：先只枚举 class，再逐个 class 在独立进程中扫描。
- `Vst3List` 在扫描器崩溃时自动回退：保留能扫描的 class，失败的 class 记录到 `warning`；只有全部失败才报 `Scanner crashed`。
- 回归：release ctest 62/62 通过。
- `MT-PowerDrumKit (/usr/lib)` 仍不列出：它在**实例化阶段**崩溃（单 class），列出后加载会拖垮进程内 VST3 宿主；当前以 `Scanner crashed` 明确拒绝是安全行为。

### 仍开放的问题（2026-12-01 12:00 更新）

1. **无显示环境的 VST2**（未修）：Dexed/Obxd 等插件在 `effOpen` 阶段自行连接 X
   （消息由插件内含的 JUCE 打印），宿主无法阻止；需要 Xvfb 或真实显示。
   建议无头渲染前启动 Xvfb，或上游插件把 `XOpenDisplay` 延迟到真正请求编辑器时。
2. **Dussek / Weidinger VST3 无音频**：**已修**，根因与修复见第 7 节
   （异步建引擎 + 离线渲染过快，`ProjectRenderer` 增加 2s 有界等待）。
3. **VST2 加载期 SIGINT**（2026-12-01 15:00 复核）：8/8 干净退出，未复现。
4. **Numa Player 无声 / MT-PowerDrumKit 空白编辑器**（2026-12-01 14:50 更新）：
   - Numa：**已定位并修复**。Wayland 会话实际使用 `Vst3X11Editor`，这条
     路径的远程编辑器客户端从未接 `stateChanged`；选音色库只改变编辑器实例
     的组件状态（3947 B → 9102 B），DSP 实例收不到，因此一直静音、保存也丢失。
     修复后 Xephyr 实测：选择 “Model D 1983” 后 peak 从 1.25e-9 变为 0.0494。
     载入工程时还有第二个坑：`loadSettings()` 先 `setState()` 再 `setUnit(0)`，
     Numa 把 unit 选择当成换音色而清空状态 → 整轨静音。已改为先选
     program/unit、再恢复状态（原工程 peak 从 0 变为 4446）。
     另修：离线导出时 process context 的 `playing` 恒为 0（REPORT 14:50），
     以及激活 VST3 event bus。
   - MT：即使把编辑器放进独立宿主进程、给它自己的 X11 窗口（视觉 0x368，
     GLX 可用），内容区仍然全黑且 stderr 没有任何 GL/EGL 报错；插件内是
     VSTGUI `COpenGLView`，其 `platformOpenGLView` 创建失败只会得到空视图。
     目前判断为插件侧渲染限制（Linux/XWayland 下的 GL 视图），不是 LMMS
     的窗口嵌入错误；如后续在 Carla/Reaper 中同样黑，可直接定案。
4. **SFZ 偶发非确定性**（未修，架构级）：见第 8 节。

### 2026-12-01：编辑器反复开关探针

GuiStress `plugin_ui` 新增可选环境变量 `LMMS_PLUGIN_UI_CYCLES=N`：在打开编辑器后
反复执行“关闭编辑器 → 重新打开 → 隐藏/显示宿主窗口” N 次（`plugin_gui_audit.py`
对应新增 `--cycles`）。用于覆盖 X11 嵌入与独立 editor-host 的销毁/重建路径。

实测（:0，XWayland，3 轮）：Surge XT、OB-Xf、Dussek、DecentSampler 均 rc=0；
2 轮：Podolski、TyrellN6、Odin2、Weidinger 均 rc=0。无崩溃、无 editor host 残留。
LV2/VeSTige 没有 “Plugin GUI” 面板，该探针不适用。

### 截图能力的边界（重要）

本会话是 Wayland/GNOME，插件编辑器跑在 XWayland 上。实测：
- `xwd -id <editor>`、`xwd -root`、`ffmpeg -f x11grab` 对 Numa Player 的编辑器
  都只能得到纯黑图（root 抓帧 2048×1280 仅 8.5 KB）；`xdotool search --name`
  也找不到该 editor 顶层窗口（只有 LMMS 自己的窗口）。
- 这符合“GL/EGL 表面不经 X 合成器回读”的行为，因此
  `plugin_gui_audit.py` 对使用 GL 渲染的插件（Numa、MT-PowerDrumKit 等）
  给出的 “black/uniform” 结论**不能证明 UI 真的黑屏**，需要 GNOME 合成器
  截图或纯 Xvfb + llvmpipe 才能确认。
- 纯软件渲染（`LIBGL_ALWAYS_SOFTWARE=1`）不变，因为内容仍在 EGL 表面。

## 7. 大问题的根因结论（2026-12-01 01:30）

### Dussek / Weidinger 无音频：异步建引擎 + 离线渲染过快（已修）

逐块追踪确认事件已送达、插件 active、输出 bus 正确，但 peak 恒 0；本地与远程 DSP 宿主一致。
插件字符串显示它会从 `~/.local/share/dussek/instruments` 读取音色（本机已安装
`grand_a` 等 30+ 个音色），并且工作线程异步构建音频引擎。

关键实验：
- 在第一次 `process()` 前插入 0/100/250/400/600/800ms 的墙钟等待，峰值从
  `0 → 0 → 0 → 0 → 1401`：约 0.5–0.6s 后引擎才就绪。
- 插件自带的 `dussek render` CLI 用同一音色 0.21s 加载并输出 -20.2 dBFS，
  说明引擎与音色本身正常。
- 普通（无状态）工程等待 1.5s 后即可发声；因此根因是**离线导出远快于实时**，
  整首歌在引擎工作线程完成前就渲染完了。

**修复（最终方案）**：不再使用固定等待。导出时记录每个乐器“收到音符但整遍
静音”（`RenderHealth`）；若出现这种情况，先调用
`Instrument::prewarmForOfflineRender()`（测试音符 + 周期重触发，直到有效输出或
2.5s 超时，随后 CC120 清音），预热成功才重渲一遍。健康工程一遍完成、零等待；
预热失败的插件（如缺音色内容）只警告，不重渲。
实测 Dussek peak 1401、Weidinger 2323、OB-Xf 不受影响（无 prewarm）。

### MT-PowerDrumKit 扫描缺失：/usr/lib 的重复副本本身崩溃

- `~/.vst3/MT-PowerDrumKit.vst3` 可正常扫描并出现在列表里，编辑器也能打开。
- 只有 `/usr/lib/vst3/MT-PowerDrumKit.vst3` 在实例化阶段 SIGSEGV；这是同一插件的重复安装，
  不是“扫描器漏掉了这个插件”。保留“崩溃 class 不列出”的策略，避免把会拖垮宿主的
  副本提供给用户。

### 截图“黑屏”结论不可靠

见上一节：XWayland 下 GL/EGL 表面无法用 xwd/x11grab 回读，Numa 的“黑屏”无法据此确认；
MT 的“单色”很可能同因。需要 GNOME 合成器截图或纯 Xvfb + llvmpipe 复核。

### 测试夹具问题：`<key>` 必须放在插件节点之后

LMMS 真正保存的顺序是 `<instrument><vst3instrument 设置.../><key/></instrument>`，
`InstrumentTrack` 用 `firstChildElement()` 调用插件 `restoreState()`。审计脚本
`audit_cache.project_xml()` 之前把 `<key>` 放在最前，导致 VST3/LV2 夹具的
`program`/`componentstate` 等设置永远不会被加载（这也解释了早期 program 0–3
全部“无效”）。已调整为插件专属节点在前、`<key>` 在后。

## 8. SFZ 离线渲染偶发非确定性（2026-12-01 04:30）

**现象**：plugins lane 的 `sfizz real` 在
`UI/Ui_Standard_Bass_V2/Standard_Bass_V2_Slap` 上偶发
`non-deterministic render (max delta 1665)`。手工重渲该用例：
15 次中约 1–2 次与其余不同，差异集中在同一音的 release 段（约 0.5s，
出现在 4.4–4.6s），diff RMS 与信号 RMS 同量级。

**已排除**：
- 非音色随机选择：该库没有 `lorand/hirand`，也没有 `*_random` 这类 opcode。
- 非磁盘预加载：`preloadkb=0` 与 `preloadkb=4096` 都会偶发，且两者多数渲染
  字节完全一致（同一哈希）。
- 内建 audiofileprocessor 同模式渲染 10/10 完全一致，说明不是导出器本身。

**TSan 证据**（informational，但线索一致）：
- `sfz::Synth::renderBlock` 与另一 worker 线程上的 `playNote → hdNoteOff`
  访问同一 Synth 内 `callbackBreakdown_`（QMutex 保护下 TSan 仍报，需甄别）；
- 更关键的是 `NotePlayHandle::isReleased/framesLeft` 等状态在 render 线程与
  worker 线程间存在数据竞争，而 LMMS 的 `InstrumentPlayHandle` 依赖这些状态
  决定 note-off 的块内偏移。release 样本的 group choke 时机因此可能变化，
  产生“同一音 release 段不同”的 0.5s 差异。

**结论**：这是音符状态与音频渲染并行调度的架构级竞态，不是 sfizz 库或导出器
的单点 bug。修复需要串行化同一 instrument 的 note 处理与渲染阶段（或重新设计
play-handle 依赖图），属于大改动，按活动规则只记录、不在测试期间盲改。

**测试侧改进**（低风险，已提交）：
- `uses_random_selection()` 现在同时识别 `lorand/hirand` 与任意
  `*_random=` opcode（`offset_random`、`delay_random`、`pitch_random` 等），
  避免把合法的随机采样库误判为失败；已用 Big_Rusty_Drums `01-full`
  验证会标记为 `random-selection`。
- 非确定性失败信息现在附带首次差异时间点，便于判断是 release 段还是全程漂移。

### 音频审计的判定口径

部分 VST3 合成器（如 OB-Xf）每次渲染的波形都不同（模拟漂移/随机相位），
因此 `audit_cache.py` 与 render 测试只比较 peak/非静音，不做波形相等判定。
SFZ 采样器的确定性检查另见第 8 节。

### Xvfb 下的 Numa / MT 复核（2026-12-01）

本机安装 Xvfb 后，用 `Xvfb :101/:102 -screen 0 1280x800x24` + `glxinfo`
确认 GLX/llvmpipe 可用（Mesa 25.0.7，core 4.5）。在此环境运行 GuiStress
`plugin_ui` 并抓 `xwd -root`：

- Numa Player / MT-PowerDrumKit 的编辑器窗口都只有 **640×480**（默认宿主窗口
  尺寸；在 XWayland 下 Numa 的自然尺寸是 2048×1536），且窗口区域 **纯黑**
  （mean=0, std=0, unique=1）；同一 root 抓图里 LMMS 窗口和 OB-Xf 区域有正常内容。
- 说明这两个插件在 Xvfb 下 **UI 创建失败并回退到空窗口**（很可能需要 EGL 或
  特定 GL 特性，Xvfb 只有 GLX/llvmpipe），而不是“桌面黑屏”的直接证据。
- 因此“Numa/MT 黑屏”仍未确认：需要真实 GNOME 合成器截图（或允许短暂把窗口
  显示在桌面上抓屏），Xvfb 无法替代。

## 2026-12-05 真实插件矩阵复核

- inventory 现在会从 `~/.vst3`、`~/.vst`、`~/.lv2` 回退到
  `/usr/lib/vst3`、`/usr/lib/vst`、`/usr/lib/lv2`，系统安装的插件不再被漏掉。
- probe + render 通过：Surge XT LV2、Surge XT VST3、OB-Xf VST3、sfizz VST3、
  ZynAddSubFX VST2；Surge XT Effects VST3/LV2 效果探针通过。
- 1/4 实例：Surge XT VST3、ZynAddSubFX VST2 均通过（4 实例 RSS 约
  0.75–0.79 GB）。
- host-kill：Surge XT LV2/VST3、ZynAddSubFX VST2 在宿主被 SIGKILL 后
  LMMS 正常退出；期间定位并修复 `Lv2Proc::run()` 空实例崩溃（`e8721560d`），
  4 路并行 kill 连续 3 轮 12/12 通过。
- CLAP：Surge XT、OB-Xf 工程均渲染出非零 WAV；Surge XT / Surge XT Effects
  VST3 编辑器在 Xvfb 下开/关 exit 0（修复 `vst3-editor-test` 栈对象
  `WA_DeleteOnClose` bad-free 后）。
- 已知未变：Numa/MT-PowerDrumKit 在 Xvfb 下仍回退为 640×480 黑窗口，
  需要真实合成器/GL 环境才能判断；不作为产品回归。
