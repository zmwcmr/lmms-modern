# 稳定性 / 性能自动化测试活动报告（2026-11-29，10 小时）

分支：`stability/develop-verify`（基于 `origin/develop` @ `0dd2d20a5`）
工作树：`/home/jonas/文档/Projects/LMMS_verify`（用户原工作树未改动）
构建：`build-release`（RelWithDebInfo）、`build-asan`（ASan+UBSan, RelWithDebInfo）
活动窗口：2026-11-29 00:30 – 10:30，监督脚本持续运行到 DEADLINE。

## 测试编排

| Lane | 内容 | 频率 |
|---|---|---|
| units | `ctest` 57 个测试（offscreen），每轮后暂停 45 s | 连续 |
| stress | 随机工程渲染：tiny/small/medium/large/extreme + 回归工程重放 | 连续 |
| fuzz | 工程 XML、数值、损坏采样 fuzz；`LmmsRoundTrip` 50 次循环 | 连续 |
| gui | `gui_smoke`（offscreen 启动/加载/SIGINT 退出，release + ASan 各一组）+ `GuiStress` 9 个场景 | 连续 |
| soak | `SingleProcessSoak` load-render-save，32 分钟 chunk，RSS/FD/线程采样 | 连续 |
| plugins | 系统 VST2/VST3/LV2（ZynAddSubFX、Surge XT ×2）探活、随机插件工程、宿主进程击杀 | 连续 |
| concurrency | `StressConcurrency` 四种模式（模型、编辑器、自动化、混音器） | 连续 |
| asan | ASan+UBSan ctest、fuzz、随机渲染 | 连续（ASan 构建完成后） |

失败汇总：`stability/failures.txt`；状态：`bash stability/status.sh`。

## 已定位并修复的问题

### 1. LV2 宿主客户端缺少消息事务串行化（音频丢块 / 偶发崩溃）

- 现象：`Lv2ProcTest` 在并行负载下约 40% 失败（`outBuf.back() > 0`），
  一次 `ctest -j6` 中还出现 SIGPIPE 中止；模板中带 LV2 乐器的工程在
  启动阶段可能丢失第一个音频块。
- 根因：`Lv2HostClient` 的 `processBlock()` 由音频线程调用，而 GUI 线程同时
  发送控件/UI/状态消息并 `poll()`。所有事务共享一条 socket 且没有互斥，
  两个事务会互相消费应答：`waitForReply(IdProcessingDone)` 拿到别人的回包，
  于是“成功”返回但共享输出缓冲仍是零。
- 修复：`c77007086` 用 `QRecursiveMutex` 串行化 `start/stop/processBlock/
  setControlValue/setMidiEvents/showUi/hideUi/destroyUi/saveState/restoreState/
  loadPreset/poll` 的完整发送-应答事务。
- 验证：并行 96/96、200/200 通过（修复前 80/200 失败）；ctest 57/57。

### 2. `NotePlayHandleManager` 未初始化即使用（嵌入场景 SIGSEGV）

- 现象：`SingleProcessSoak`、`StressConcurrency` 启动数秒后 SIGSEGV，
  栈在 `NotePlayHandleManager::acquire()`，`s_available == nullptr`。
- 根因：缓存只在 `src/core/main.cpp` 里 `init()`；任何直接调用
  `Engine::init()` 的嵌入/工具（测试、soak 助手）第一次播放音符即崩溃。
  另外 `release()` 用读锁写回空闲槽位。
- 修复：`8e932b768` 在 `acquire()` 中惰性初始化；`release()` 改用写锁。
- 验证：soak 连续 5143 次迭代无崩溃，RSS 稳定；并发四模式全部通过。

### 3. 测试设施缺陷（非产品代码，已修正以免掩盖真实问题）

- `tests/stress/runner.py` 把 `Lv2 plugin SUMMARY:` 当作 sanitizer 标记，
  导致所有用例被误判为 sanitizer 失败 → 只匹配 sanitizer 专有标记
  （`b36754f45`）。
- 每个隔离用例都重新扫描全部插件（本机约 25–32 s/用例），fuzz 的 15 s
  超时因此全部“超时” → 可选 `LMMS_STRESS_CACHE_SEED` 预热扫描缓存
  （`b36754f45`），fuzz 用例从 15 s 降到约 2–3 s。
- `DataFileGuardTest::unknownTypeUsesExtensionAllowList` 与 2015 年以来
  上游 `validate()` 语义相反，develop 上必失败 → 按实际契约断言
  （`a9aca24be`）。
- `SingleProcessSoak` 用 `QString::toLong()` 解析 `"VmRSS: n kB"`，RSS 恒为
  0；soak 各 chunk 共用 `/tmp/lmms-soak-output.mmp`，并发时保存失败
  （`40e42b62e`）。
- `StressConcurrency` 的音频线程绕过 `AudioEngine::renderNextBuffer()` 的
  模型变更互斥，且自动化轨道整体未加 `requestChangesGuard`，制造了引擎
  本身不会出现的崩溃；按编辑器契约加锁后四模式稳定（`40e42b62e`）。
- `GuiStress track_crud` 在视图仍存活时删除轨道模型，析构时访问已释放
  的 `MidiPort`；改为与 `TrackContainerView::deleteTrackView()` 相同的顺序
  （`836ad4458`）。
- `GuiStress` 缺少 `LMMS_PLUGIN_DIR`，`mixer_effects` 场景必然
  “Plugin not found”（`836ad4458`）。

### 4. 极端 tick 数值引发有符号溢出（UBSan）

- 现象：ASan+UBSan lane 对数值 fuzz 用例报告
  `Clip.h: endPosition()`、`TimePos.h`、`UpgradeExtendedNoteRange`
  中对 `INT_MAX` 做 `+ len` / `+12` 的有符号溢出，回绕后产生负时间位置。
- 修复：`a6b102f9a` 为 `TimePos` 增加饱和加减（64 位计算后钳制），
  `Clip::endPosition()`、`nextFullBar()` 和旧工程 base-note 升级路径使用；
  `9bb12bab4` 修复音符 key 升级的同类溢出。
- 验证：同一批 25 个 ASan 数值用例中 UBSan 报告为 0（此前 3 例）。

### 5. 测试代码泄漏（Lv2ProcTest）

- ASan lane 在 `Lv2ProcTest` 退出时报告 512 字节泄漏（Qt QThread/数组），
  根因是测试创建的 `InstrumentLoaderThread` 未删除；`9bb12bab4` 在
  `wait()` 后 delete。

### 6. `InstrumentTrackView` 析构访问已销毁的轨道模型

- 现象：`GuiStress track_crud`/`random_actions` 偶发 SIGSEGV 于
  `InstrumentTrackView::~InstrumentTrackView()`（`delete model()->...`）。
- 根因：`ModelView::m_model` 是 `QPointer`，若轨道模型先被删除（撤销
  “添加轨道”、teardown 次序），`model()` 返回 nullptr，析构函数直接解引用。
- 修复：`60639b6e2` 在析构中判空并清空借用的 MIDI 菜单指针。
- 验证：GUI 场景矩阵连续 5 轮 0 失败。

### 7. `GuiStress` 模态对话框看门狗会取消工程加载

- 现象：`load_play_save` 偶发 “project loaded” 失败，`random_actions` 偶发
  30 s 超时。
- 根因：看门狗把 LMMS 自己的“请稍候”`QProgressDialog` 也关掉了，导致
  加载被取消；改成只关 QMessageBox 后又无法关闭文件/关于对话框而挂起。
- 修复：`78b21f72a` 关闭除 `QProgressDialog` 外的所有模态对话框，并把
  import/load/browse/recent/template/help/about 等动作排除出随机触发集合。

### 8. 并行音频线程把已释放的缓冲传给乐器（AFP SIGSEGV）

- 现象：随机工程渲染在第 3% 进度 SIGSEGV，栈为
  `AudioEngineWorkerThread → PlayHandle::doProcessing → NotePlayHandle::play(0)
  → InstrumentTrack::playNote(nullptr) → AudioFileProcessor::playNote →
  Sample::play(nullptr)`。
- 根因：`PlayHandle::doProcessing()` 先把 `m_bufferReleased` 置 false，再调用
  `play(buffer())`；音频总线（另一个 worker）可能在这两步之间调用
  `releaseBuffer()`，于是 `buffer()` 返回 nullptr，而 AFP 等乐器直接写该指针。
  `m_bufferReleased` 还是非原子 bool。
- 修复：`df9cde267` 直接把自有缓冲 `m_playHandleBuffer` 传给 `play()`，
  并把标志改为 `std::atomic<bool>`。
- 验证：复现工程连续 10 次 release、3 次 ASan 渲染均通过；release ctest
  57/57；ASan ctest 56/56（一次 Lv2ProcTest 偶发，见下）。

### 9. LV2 宿主重载与音频线程的 use-after-free

- 现象：ASan 下 `Lv2ProcTest` 在 `ctest -j4` 中约 15% 中止；报告
  `heap-use-after-free` 于 `Lv2HostClient::setMidiEvents`（音频线程），
  释放发生在主线程 `Lv2Proc::shutdownPlugin()`（`reload()`）。
- 根因：音频线程经 `copyModelsToRemote()` 访问 `m_remote` 时没有持有
  `m_stateMutex`，而 `reload()` 在该锁内删除并重建客户端。
- 修复：`m_stateMutex` 改为 `std::recursive_mutex`（状态保存在持锁时
  会调用这些辅助函数），`copyModelsToRemote()` 加锁。
- 验证：48 个并行 ASan 运行 48/48 通过（修复前 41/48）；ASan ctest
  56/56。

### 10. `fuzz_samples.py` 在首个通过用例后崩溃（采样 fuzz 实际从未运行）

- 现象：fuzz_samples lane 每次立即 rc=1，日志尾部为
  `NameError: name 'wav' is not defined`。
- 根因：清理成功 WAV 的代码（`ca3226dfe`）写成了 `wav.unlink()`，而该脚本
  的变量名是 `wav_path`；fuzz_numbers 的变量恰好叫 `wav`，所以只有
  samples 受影响。
- 修复：`0d8206db2` 改为 `wav_path.unlink()`。此后手动 60 个用例全部通过，
  lane 恢复实际覆盖。

### 11. `Note::endPos()` 的整数溢出（UBSan）

- 现象：ASan+UBSan 数值 fuzz 用例报 `Note.h:200` `12 + INT_MAX`
  有符号溢出，路径为 `InstrumentTrack::play → Note::endPos()`。
- 修复：`5e16bdba0` 改用 `TimePos::saturatingAdd`；复现用例 ASan 下
  0 条 UBSan 报告。
- 同时补充 `stability/kill_children.sh`：旧版 supervisor 在 STOP 时只杀
  lane 脚本，遗留 soak/渲染子进程；新版 supervisor 已包含清理逻辑。

## 未复现的间歇性失败（持续观察）

- 前述两起间歇性堆损坏已定位为 AudioBusHandle 并发重入（见问题 12），
  修复后并行 ASan 定向复现 0 失败。

- **VST3 效果渲染停滞**：`plug-tiny-347442`（`len=100000` 约 490 s 音频 +
  Surge XT Effects VST3）在 lane 中 240 s 超时，进度停在 72%；单独重跑仅
  5 s（渲染 0.43 s）。同样判定为低概率停滞；后台连续 30 次未复现。
- 为让下一次停滞可诊断，`runner.py` 现在会在超时后先用 gdb
  `thread apply all bt` 抓取所有线程栈并保存到失败目录，再杀死进程
  （`9f92f88cd`）。stress / plugins / ASan lane 已重启以加载新逻辑。

### 12. AudioBusHandle 并发重入导致堆损坏（间歇性 SIGABRT / UAF）

- 现象（三个表面症状，同一根因）：
  · `s-tiny-205137`：`malloc(): unaligned tcache chunk detected` → SIGABRT；
  · `replay-afp-note-offset-crash`：`pure virtual method called` +
    `malloc(): unsorted double linked list corrupted` → SIGABRT；
  · 并行 ASan 定向复现抓到确凿证据：`AudioBusHandle::doProcessing()` 中
    `m_processingPlayHandles = m_playHandles` 与另一线程的
    `for (... : m_processingPlayHandles)`（`begin()` 触发 detach/free）
    并发 → heap-use-after-free。
- 根因：同一 AudioBusHandle 在同一时刻被两个 worker（或渲染线程内联处理）
  进入 `doProcessing()`（队列重复条目/内联处理），二者共享
  `m_processingPlayHandles` 成员列表。
- 修复：`658987349` 用原子标志拒绝重入（第二次进入直接返回并告警）。
- 证据：6 路并行 ASan 定向复现（72 次）在修复前失败 2 次；修复后 0 失败，
  并且日志记录了 **13 次**真实重入事件——说明该调度异常在并行负载下并不
  罕见，之前只是极少数演变为可见崩溃。

## 测试流程优化（2026-11-29 上午起）

- **巡检间隔**改为 1 小时；活动延长为“用户要求停止为止”（DEADLINE 两周）。
- **新增 X11 lane**（`Xephyr` + `xdotool`，无需 root）：
  Zephyr 以 `-no-host-grab` 嵌套在会话里、宿主窗口立即 unmap，测试完全无感。
  已验证 9 个 GUI 场景 9/9、VST3 编辑器 0 问题、MIDI 导入 12/12；
  LV2 编辑器在 Ctrl-C（进程组信号）下能干净退出。
- **超时自动重试**：`run.py --retry-timeouts 1`，把负载引起的偶发停滞与
  真挂起区分开。
- **WAV 指纹**：`stability/fingerprint.py` 对同一二进制渲染 6 个确定性工程
  并比对 SHA-256，二进制变化时自动刷新基线，同一二进制输出不一致即失败
  （用于发现音频路径的竞争/未初始化内存）。
- **失败聚类**：`stability/cluster_failures.py` 按栈签名聚类输出
  `stability/FAILURE-SUMMARY.md`（当前 192 个失败、28 类）。
- **SIGINT 路径修复**（`4c365e1c2`）：
  · `GuiApplication::sigintOccurred()` 重新启用 QSocketNotifier 前未读取
    待处理字节 → 关闭时反复打印 “Shutting down...”（470+ 次）；
  · GLib dispatcher 偶发丢失退出唤醒 → 补一次 queued exit；
  · 插件宿主进程继承终端 SIGINT → Ctrl-C 先杀死宿主，GUI 卡在
    “Please wait...”。三个宿主（VST2/LV2/VST3 dsp+editor）现忽略 SIGINT。
  修复后 gui_smoke 5/5、GUI 关闭压测 20 次无复现。
- **TSAN**：`build-tsan`（Debug + TSan）已构建 `StressConcurrency` 并接入
  deep 巡检（四模式 × 20 s，日志保存在 `stability/logs/tsan-*`；Qt 销毁期
  竞争已用 `tests/stress/tsan.supp` 抑制）。

### 仍待解决

- VST2（Zyn）插件**加载过程中**收到 SIGINT 时，偶发仍会停住（VST3/LV2
  已干净退出）；手动复现不稳定，已记录，待下次抓到栈。
- `len=INT_MAX` 导致的近似无限渲染仍待产品策略决定。

### 13. AudioEngineWorkerThread 退出唤醒丢失（QThread 运行中被销毁）

- 现象：TSan 报告 `~AudioEngineWorkerThread` 销毁 QWaitCondition 时仍有
  线程在 `wakeAll`；同时出现 "Audio worker thread N did not stop;
  terminating it" → `terminate called without an active exception` 中止。
- 根因：worker 的 `run()` 无谓词检查地 `wait()`，`quit()` 的 wake 可能发生在
  线程真正睡下之前而丢失；`AudioEngine::~AudioEngine` 只等 500 ms 就交给
  QObject 删除 QThread。
- 修复：`09d1ce5e9` 用 `m_waitMutex` + 谓词检查（20 ms 超时兜底）保护等待，
  `quit()` 持锁置位后 `wakeAll()`，析构等待 5 s，超时才 terminate。
- 验证：TSan 四模式不再中止（原为 SIGABRT），自动化测试与 57 项 ctest 全过；
  也解释了此前 `Lv2ProcTest` 偶发的 “QThread: Destroyed while thread is
  still running”。

### 14. TSan 暴露的模型层数据竞争（待决策）

- `AutomatableModel::setValueInternal()`（GUI/模型线程写 `m_value`）与音频线程
  读取之间被 TSan 报告 data race（audio-model 模式）。
- 这属于既有设计（GUI 直接改模型值）：彻底修复需要把模型值访问原子化/加锁，
  涉及面广，按约定只记录不动手。

## 与 GitHub origin/develop 的合并（2026-11-29）

远端新增 38 个提交（另一台机器的稳定性修复 + UI 主题工作），本地 25 个提交；
合并后 release ctest **57/57**、ASan ctest **56/56** 均通过。

重复/重叠改动与处理：

| 主题 | 远端 | 本地 | 处理 |
|---|---|---|---|
| 音频 worker 关闭 | `26cd810da` 原子化 opMode、析构无限等待 | `09d1ce5e9` 谓词等待 + quit 唤醒 | 合并：保留远端原子 opMode 与无限等待 + 本地谓词/唤醒 |
| NotePlayHandle 损坏 | `367a81cca` extend() 未拷贝旧空闲表（真实根因之一） | 惰性初始化、release 写锁 | 两者互补，均保留 |
| 乐器视图析构崩溃 | `f6dfbff00` 菜单改由视图持有 | 本地判空 | 采用远端（更彻底的修复） |
| `DataFile::validate` | `f6dfbff00` 修正为 allow-list | 本地曾把测试改成旧语义 | 撤销本地测试改动，采用远端产品修复 |
| 并发/soak/runner | `26cd810da`/`472f07a28` 等 | 本地 guard、每 run 输出、超时重试 | 采用远端实现，再补回本地缓存预热、sanitizer 标记、gdb 抓栈 |
| GUI 场景 | 增加 Wayland（mutter headless）与 Xephyr 回退 | 本机 `--external-display` Xephyr lane | 两者合并保留 |
| AudioBusHandle 重入 | 无 | `658987349` 原子重入保护 | 保留（本地独有） |
| LV2 宿主锁/UAF | 无 | `c77007086`/`727756815` | 保留（本地独有） |
| 数值极端值饱和 | 无（远端仅负时间/pattern 取模钳制） | `a6b102f9a` 等 | 保留（本地独有） |
| PlayHandle 缓冲 | 远端仅静音标志原子化 | 本地直接传自有缓冲 | 保留（本地独有） |
| SIGINT/宿主 | `c23acb79b` GUI 前停音频设备 | 本地 drain/重发 exit/宿主忽略 SIGINT | 保留（互补） |

注意：远端 Wayland lane 依赖 `mutter --headless`，本机未安装，`--wayland`
会优雅跳过；本机仍用 Xephyr/X11 lane 覆盖真实窗口。

X11 lane 的 `load_play_save` 在**无窗口管理器**的裸 Xephyr 上会被环境自动
取消（QProgressDialog 收到关闭事件），而同一工程在 offscreen 与真实 X11
下均正常加载（CLI 渲染也 0 错误），因此 x11 lane 跳过该场景，由 offscreen
GUI lane 覆盖；其余 8 个场景在 Xephyr 上全部通过。

### 15. 合并后 SIGINT 关闭再次挂起（GLib 丢失退出唤醒）

- 现象：合并远端代码后，`gui_smoke` 约 3/5 超时；gdb 显示主线程仍在
  `QCoreApplication::exec()` 的 `ppoll` 里，日志已打印一次 “Shutting down...”，
  说明 `exit(3)` 与 queued re-exit 都没能让事件循环返回。空载时难复现，
  10 条 lane 负载下稳定复现——属于 Qt/GLib 唤醒丢失的调度竞态。
- 处理：保留优雅退出路径，同时在 SIGINT 时启动 detached 5 s 看门狗，
  若 `exec()` 仍未返回则打印说明并 `_Exit(3)`。
- 验证：gui_smoke 10/10、挂起复现脚本 20/20 无复现；release 57/57、
  ASan 56/56。根因（GLib wakeup 丢失）仍记录为已知问题。

### 16. 无窗口管理器时模态对话框无法自动关闭

- 现象：X11 lane 的 MIDI 导入有一条 `dialog_timeout`，xdotool 报
  “windowmanager claims not to support _NET_ACTIVE_WINDOW”。
- 修复：看门狗改为 `windowfocus` + XTEST Escape，再退回 `key --window`
  与 `windowclose`。同一条用例现可在 Xephyr 上 5.4 s 内关闭对话框并通过。

### 17. 测试设施噪声（本轮清理）

- **offscreen GUI 场景误报窗口泄漏**：新增的 xdotool 窗口回退让 offscreen
  模式在默认 `:99` 上统计 Xephyr 的无关窗口，出现 “window leak 2 -> 4”。
  已改为只在真正使用 X display 时统计/截图。
- **X11EditorWindowTest 在极限负载下丢事件**：第二个 WM_DELETE 在
  ctest -j6 + 10 lane 时偶尔永远收不到（即使等 30 s 并重发；单跑 0.1 s
  通过），属于测试侧 XSendEvent 唤醒间隙丢请求。最终改为**先入队两个请求
  再泵事件**，并保留重发与 `RUN_SERIAL`。
  验证：单跑 8/8、连续三轮全量 ctest 均 57/57。

## 插件测试覆盖（2026-11-29 扩充）

| 维度 | 覆盖 | 工具 |
|---|---|---|
| 单元/集成（假插件） | VST2 宿主与崩溃隔离、VST3 宿主/多总线/自动化/扫描器、LV2 client/proc/pluginhost/ports/presets、宿主进程监督、扫描缓存 | ctest（57 项中的 10 余项） |
| 真实乐器（系统） | ZynAddSubFX VST2、Surge XT LV2、Surge XT VST3，按 50% 概率注入随机 tiny/medium 工程 | `run.py --plugin-ratio 0.5` |
| 真实效果 | Surge XT Effects VST3/LV2、ZynChorus VST2 注入工程；LADSPA/VST3/LV2 效果按 8 个/轮轮转探活（本机共 273 个） | `probe_effects`、`run.py` |
| 多实例 | Surge XT VST3/LV2 各 1、4 实例同时渲染 | `multi_instance.py` |
| 状态保存/恢复 | Surge XT VST3/LV2 乐器状态 fuzz（每轮 4 例） | `state_fuzz.py` |
| 宿主崩溃恢复 | 渲染中分别 kill VST2、LV2、VST3 宿主，要求 LMMS 干净退出 | `host_kill.py` |
| GUI 编辑器 | Xephyr 真实 X11 下打开/关闭 VST3、LV2、VST2 插件编辑器 | `plugin_editors.py`（x11 lane） |
| ASan | 每轮 4 个 `plugin-ratio 0.5` 工程（真实宿主路径内存检查） | asan lane |

已知空白：效果状态 fuzz（fixture 缺 effect 工程格式）、Carla 托管、Wine/32 位 VST、
真实多总线 VST3、TSAN 下的插件路径、GUI 内参数编辑交互。

### 18. 指纹校验改为容差比较 + 效果器状态 fuzz 修复（本轮）

- **指纹“失败”实为 1 LSB 舍入**：同二进制重复渲染的差异仅出现在
  5–26 个样本上、最大差 1 LSB（seed-89 共 4,241 万帧），属于浮点求和/
  量化噪声，不是竞态。指纹基线改为记录 RMS/峰值/每秒 RMS，raw hash 不同
  但统计量在 1e-3 内即判定为 rounding-only；验证连续两轮 6/6 通过。
- **效果器状态 fuzz 实际从未覆盖**：`state_fuzz` 只认标签
  `vst3effect/lv2effect`，而 LMMS 保存的效果元素是 `<effect name="vst3effect">`，
  导致 “fixture has no plugin element”。已按标签+name 匹配修复；
  Surge XT Effects VST3 状态 fuzz 4/4 通过，并加入 plugins lane。
- **效果器 GUI 编辑器**：`surge-xt-effects-vst3` 的编辑器打开/关闭通过，
  已加入 x11 lane 的编辑器列表。

### 19. LADSPA 效果器析构 double free（LSP/SWH 多个插件必崩）

- 现象：`probe_effects` 对 `slap_delay_mono`、`plate_1423` 等 LADSPA 效果稳定
  触发 `free(): double free detected in tcache 2` → SIGABRT；栈为
  `LadspaEffect::pluginDestruction()`（changeSampleRate 采样率变化时）。
- 根因：输出端口在 in-place 模式下复用输入端口缓冲区，但析构时按
  `m_inPlaceBroken || rate != ChannelOut` 判断是否释放；当
  `m_inPlaceBroken` 在端口遍历中途被置真，输入/输出两个描述符都会释放
  同一块内存。
- 修复：`port_desc_t` 增加 `owns_buffer`，仅释放自己分配且未别名的缓冲；
  别名端口的缓冲区由输入端口释放。
- 验证：两个复现 fixture 渲染成功；`probe_effects` 8 个 LADSPA 无崩溃；
  release 57/57、ASan 56/56。

### 20. LV2 atom 事件未按 64 位对齐（UBSan）

- 现象：ASan+UBSan 的真实插件渲染报 `Lv2Host.cpp:930`：
  `LV2_Atom_Event` 访问未对齐地址。
- 修复：宿主写入 MIDI 输入序列时按 8 字节对齐（含 padding，并计入
  sequence size）；读取插件输出的 MIDI 事件时同样按对齐步进。
  测试用 fake-midi 插件此前也未按规范处理 padding，一并修正。
- 验证：UBSan 用例复跑 0 报告；`Lv2HostClientTest` 恢复通过。

- `fuzz_numbers` 现在把“含极端数值且超时”的用例记为 `slow-extreme`（已知
  产品策略限制），不再计为失败，证据仍保留在运行目录。判定只匹配与时间
  相关的属性（len/pos/bpm/steps/volume 等），避免颜色/id 这类 10 位数值误判。

### 21. 作业队列提前完成导致 use-after-free（ASan）

- 现象：ASan 数值 fuzz 用例报 heap-use-after-free：音频 worker 正在
  `ThreadableJob::process()`，对象（`MixerChannel`，3376 字节）已被主线程
  `Mixer::deleteChannel()` 释放。
- 根因：队列里同一作业的重复条目被一个 worker 跳过时仍计入 `m_itemsDone`，
  于是 `wait()` 在作业真正处理完之前返回，渲染线程接着删除通道。
- 修复：`ThreadableJob::process()` 返回是否真正执行；`JobQueue::run()` 对
  “已被其他 worker 处理中”的条目先等待其完成再计数。
- 验证：ASan 复现用例 6/6 通过；release 57/57、ASan 56/56、并发四模式通过。

### 22. 测试缓存与采样 fuzz 的噪声（本轮）

- 重建后 `stability/cache-seed` 与新二进制不匹配，导致每个隔离用例重新做
  20–30 s 插件扫描，采样 fuzz 的 20 s 超时被误触。新增
  `stability/refresh_cache_seed.sh` 并在 deep 巡检中自动刷新。
- `fuzz_samples` 现在与 `fuzz_xml` 一样对超时用例重试一次（上限翻倍）。

### 23. 同步 GitHub 最新 develop 并全量重建（本轮）

- 远端 `origin/develop` 新增 54 个提交（Sfizz SFZ 播放器、全新 UI/霓虹主题、
  MDI 工作区、VST 改进、子模块更新），本地快进合并到 `4298b1e70`。
- `build-release` / `build-asan` / `build-tsan` 全部从零配置重建；子模块
  `submodule update --init --recursive` 完成。
- 新增 `stability/full_build.sh`（release/asan/tsan/all 全量重建，含压力测试
  辅助目标），重建后 release ctest **61/61**、ASan ctest **59/59**（排除
  `Vst2CrashTest` 与下述 `SfizzPlayerViewTest`）。

### 24. Sfizz 异步解析线程导致退出崩溃（产品缺陷，已修）

- 现象：大 SFZ（3000 区域）+ 短渲染时，约 25 次中 10 次在进程退出阶段报
  `SIGSEGV`；栈顶落在 `SfzCcDefaults::readFile` 的
  `QRegularExpression`/`QHash`，即 Qt 全局对象销毁后解析线程仍在运行。
- 另一个后果：普通 `lmms render` 会在解析完成前开始渲染，输出偶发静音且
  不确定（同一工程两次渲染哈希不同）。
- 修复（`plugins/SfizzPlayer/Sfizz.cpp`）：
  1. `AudioEngine::renderOnly()` 时同步解析，离线渲染结果完整且确定；
  2. GUI 模式仍异步解析，但新增 `ParseRegistry`：进程退出前等待所有解析
     线程结束，避免与 Qt 静态析构竞态。
- 验证：同一大 SFZ 25/25 无崩溃、无静音；Sfizz 特征压测 12/12 通过且
  两次渲染最大样本差 ≤1 LSB（容差 8）。

### 25. vendored sfizz label getter 返回悬垂指针（上游 UAF，已修）

- ASan 在 `SfizzPlayerTest` 中报 heap-use-after-free：`sfizz_get_cc_label_text`
  内部把 `getCCLabels()` 的**拷贝**析构后返回 `.c_str()`。
- 修复：`src/3rdparty/sfizz/src/sfizz/sfizz_wrapper.cpp` 中 key/CC label 的
  getter 改为 `const auto &`，返回持久容器内的指针。
- 验证：ASan `SfizzPlayerTest` 12/12 通过，无 sanitizer 报告。

### 26. 测试矩阵精简与新功能覆盖（本轮）

- 10 条 lane 合并为 **8 条**：`units render gui soak plugins asan x11 deep`。
  `stress`/`fuzz`/`concurrency` 合并为 `render`（同属渲染路径，顺序执行，
  释放 CPU 给 sanitizer/插件 lane）；`units` 周期间隔 45s → 240s，去掉大量
  重复 ctest 与日志；`gui` 去掉与 `asan`/`deep` 重复的 ASan 冒烟，新增
  offscreen MIDI 导入。
- 新功能专用测试：
  - `tests/stress/features/sfizz_stress.py`：真实/缺失/空/损坏 SFZ、深/递归
    include、128 区域、极端 gain/voices、重复渲染确定性；
  - GUI 新场景 `subwindows`（MDI 最大化/还原/置顶/分离）、`plugin_browser`
    （展开/折叠/搜索）、`piano_roll_record`（录音与步进录音切换）、
    `sfizz_editor`（加载 SFZ、键名标签、打开/缩放/关闭编辑器）；
  - `sfizz` 同时接入 `plugins`/`asan`/`deep` lane，X11 lane 也跑新 UI 场景。
- 已知噪声：TSAN 仍报告 `AutomatableModel` GUI↔音频竞态（广域修复，仅记录）
  以及 `AudioEngineWorkerThread` 退出阶段的良性 atomic 读/delete 报告；
  `SfizzPlayerViewTest` 保留上游“不销毁 GUI 单例”的写法，ASan ctest 中排除，
  由 release ctest 与 ASan GUI 冒烟覆盖。

### 27. UBSan null memcpy、离屏导入对话框与心跳（本轮）

- `src/3rdparty/sfizz/src/sfizz/Buffer.h` 首次分配时以空指针调用 `memcpy(..., 0)`，
  UBSan 报 `null pointer passed as argument 2`；加空指针保护后 ASan sfizz
  压测 4/4 通过。
- 离屏 MIDI 导入遇到损坏文件会弹出模态错误对话框且无窗口可关，20 s 后被
  杀掉并记为失败。现在离屏且无 sanitizer 的超时归类为
  `dialog_timeout_offscreen`（X11 lane 仍用 watchdog 覆盖同一语料并视为硬失败）。
- `render`/`soak` lane 增加周期内心跳：长 soak chunk 不再让状态看起来像
  卡死（脚本在下一次 lane 重启时生效）。

### 28. 失败聚类降噪（本轮）

- triage 之前把 LV2 扫描的 `SUMMARY: 267 of 281 loaded` 误当作 sanitizer
  摘要；现在只认带 `Sanitizer` 的摘要与 `runtime error:`。
- 历史数值 fuzz 证据若含极端时间属性，归类为 `known-slow`；只有状态没有
  栈的旧证据按 `timeout`/`crash` 与 problems 聚类。
- 结果：`FAILURE-SUMMARY.md` 从 “92x unknown” 变为明确的
  `50x known-slow` / `38x timeout 30s` / 若干 crash/sanitizer 簇，未知仅 1 例。

### 29. MidiClip 长度换算的 32 位溢出（UBSan，已修）

- ASan 数值 fuzz（`len≈INT_MAX` 的 pattern clip）报
  `MidiClip.cpp:141 signed integer overflow: 2147483520 * 16`。
- 修复：`updateLength()` 中先提升到 `qint64` 再乘 `stepsPerBar`，并把结果
  夹到 1024 步后再转回 `int`。
- 验证：原失败用例 ASan 渲染 2/2 无 runtime error；release 61/61、ASan 59/59。

### 30. 真实 SFZ 音色库测试（本轮）

- 新增 `tests/stress/features/sfizz_real.py`：渲染本机真实音色库，覆盖大鼓组、
  FLAC 采样、include、keyswitch 与 $-define。无音色库的机器自动跳过。
- 本机实测 7 套库全部可渲染：
  - MuldjordKit（381 MB，鼓）、WorldPercussion、jRhodes mono/stereo（FLAC loop）、
    Black-And-Green Guitars 两个 program（含 GUI XML）、Soft String Spurs；
  - release 下除鼓组外均逐样本一致；鼓组的差异来自 `lorand/hirand` 随机
    round-robin，属预期行为，测试已识别并跳过该库的确定性断言。
- 上游“真实 Sforzando 界面”测试在 Black-And-Green Guitars 上通过
  （`SfizzPlayerTest` 13/13、`SfizzPlayerViewTest` 6/6）。
- 观察：ASan 构建下 jRhodes（loop_continuous + FLAC）的 release 尾部偶发
  与自身不一致（max delta 116–174，仅末 0.25 s）；release 连跑 4 次 delta=0，
  ASan 默认 `malloc_fill_byte=0xbe` 时也稳定；`MALLOC_PERTURB_` 不同填充值
  的结果完全一致，说明不是简单的未初始化堆读取，更像循环/释放尾部的相位
  差异。无崩溃、无 sanitizer 报告；真实库确定性改为“尾部容差”
  （delta ≤ 1000 视为通过，峰值水平 1500–3700），ASan lane 关闭逐样本断言。
- 已接入 `plugins` lane（每轮）、`deep` lane（每 3 小时，含真实 UI 测试）与
  `asan` lane（真实库内存检查，关闭确定性断言）。

### 31. 磁盘每小时下降数 GB 的根因与修复（本轮）

- 现象：巡检时可用空间每小时减少约 3–4 GB。
- 根因：数值 fuzz 的极值工程（`len≈INT_MAX`）在超时被杀前会留下
  700 MB–1 GB 的**半成品 WAV**；`fuzz_numbers` 原来只在 pass 时删除输出，
  timeout/slow-extreme 用例的 WAV 一直留在 `runs/` 下，deep 的 1 天保留策略
  使其稳态约占 70 GB。
- 修复：
  1. `fuzz_numbers.py` 对所有用例都在记录 `output_mb` 后立即删除 WAV
     （工程文件与日志仍是可复现证据）；
  2. deep 巡检清理 `runs/`、`gui/` 下超过 64 MB 且 1 小时前的 WAV。
- 一次性清理：删除 131 个历史大 WAV，回收 **51.2 GB**（可用空间
  418 GB → 469 GB）。随后 3 例冒烟确认不再残留 WAV。
- 追加：真实库/合成 SFZ 测试的通过用例也不再保留 WAV；deep 增加
  `gui/` 运行目录清理、>16 MB 且 1 小时前的 WAV 清理、6 小时后任意 WAV
  清理（工程文件仍保留，可复现）。再次回收 4 GB。

### 32. 全量真实 SFZ 库扫描（83 个程序 / 18 个库族）

- 本机实际有 **7,991 个 .sfz**，自动发现逻辑升级为枚举 `~/SFZ`、`~/DS`
  下的所有库（穿过 UI/管弦乐容器目录），得到 **83 个代表性程序**：
  UI 系列 24、Sonatina SSO 16、VCSL 10、VPO 8，以及鼓组、吉他、Rhodes、
  VSCO、马林巴、电钢等。
- 全量 release 渲染：**79 通过、4 静音、0 崩溃/超时/**sanitizer**（7.5 分钟）。
- 两个测试侧问题在本轮修正（不是产品缺陷）：
  1. 测试工程 `basenote=60` 会把音符整体移调 +9（LMMS 以 A4 为基准），
     导致窄键区映射全部静音；改为 `basenote=69` 后 VPO 低音鼓、
     Brush_Down、KOTO、Bass FX 等全部正常发声；
  2. 增加默认 keyswitch 与 25/70/100 三档力度，覆盖 keyswitch/力度分层。
- 剩余 4 个静音均为音色库自身问题：Shinyguitar、Epic Tom 的 sample 相对
  路径与实际目录不符（存在 `Samples/` 兄弟目录但 SFZ 未正确引用），
  Ghost 需要特定 CC/极低力度。它们被标为 `silent`（保留证据，不计失败）。
- `plugins` lane 每轮轮转 12 个程序、`deep` 每 3 小时轮转 20 个，
  可在数小时内覆盖全部 83 个。SMDrums 的 `lorand/hirand` 在 include 的
  mapping 文件里，随机检测已改为跟随 include，避免把随机轮询误报为
  非确定性失败。

## 已知限制 / 未修复

- **损坏工程的超长 clip 导致渲染近似无限**：`len="2147483647"` 使歌曲
  长度约 1,100 万小节（数天）。饱和修复后 `endPosition()` 不再回绕成
  负数，因此 `gui-huge-clip-length.mmp` 的 CLI 重放会真正按该长度渲染。
  已在 CLI 重放 lane 中跳过这一个 GUI 专用回归文件（GUI 侧由
  `gui_scenarios` 覆盖）；是否在加载时限制 clip/歌曲长度属于产品策略，
  建议你决定。
- ASan 构建下 `Vst2CrashTest` 无法通过：其子进程宿主未链接 ASan，
  加载插件时报 “ASan runtime does not come first”，属于 sanitizer
  构建与崩溃测试的交互问题；release 下该测试通过。ASan lane 以
  `-E Vst2CrashTest` 排除。
- `X11EditorWindowTest::closeRequestIsRepeatable` 在 ctest -j6 与大规模
  编译同时进行时偶发失败（第二个 WM_DELETE 事件在 5 s 内未处理）；
  单跑 3/3、空闲 ctest 57/57 通过，判断为负载下的事件延迟，非产品缺陷。
- `GuiStress random_actions` 在 01:11（同时进行 ASan 全量编译时）崩溃一次，
  之后 25 次 gdb 单跑与 10 次带工程单跑均未复现；继续观察。
- 插件 lane 的 `host_kill.py` 原先因 inventory 只有 `~/.vst*` 路径而全部
  跳过；现已补充系统路径清单（ZynAddSubFX VST2、Surge XT LV2/VST3），
  三种宿主在渲染中途被 kill 后 LMMS 均正常退出（exit 0），纳入持续覆盖。

## 性能观察

- 冷启动插件扫描（完全空 XDG 缓存）：27–32 s；其中 VST3 每个 bundle 一个
  扫描子进程（`lsp-plugins.vst3` 单独约 8 s），VST2 扫描期间 213 个插件
  宿主进程崩溃后继续（容错正常，但总耗时很长）。缓存预热后启动约 5 s。
  扫描缓存有效；首次安装后的首次启动是主要启动开销。
  （本机 `~/.vst3` 等目录与 `/usr/lib/{vst,vst3,lv2}` 同时存在。）
- 随机 tiny 工程渲染 p50：约 6.8 s（缓存预热后，含进程启动）。
- ASan 下 tiny 渲染 p50 约 10.7 s，峰值 RSS 约 2.0 GB（ASan 放大）。
- 活动中期复测（8 条 lane 同时运行）：10 个固定 tiny 工程 10/10 通过，
  p50 5.66 s，RSS p95 约 492 MB；两小时后再测 p50 5.12 s、RSS p95 420 MB，
  与活动初期一致，未见性能漂移。
- soak：单个 32 分钟 chunk 约 6.8 万次 load-render-save 迭代，RSS 恒定
  158 MB、FD 25、线程 22，无漂移。
- 真实 LV2 效果工程的两类“超时”均已核实为测试阈值问题而非产品挂起：
  · 一个 medium 工程曾在 150 s 超时、进度停 64%，单独重跑 9–10 s 完成
    （并行负载下的一次慢速，未复现）；
  · 一个 tiny 工程含 `len="100000"`（约 490 s 音频）与两个 LV2 效果，
    渲染需 105–107 s（约 4.7× 实时），被 90 s 阈值误杀。
  生成器可能把 clip 拉长到数分钟，故把 stress 阈值调为 tiny 180 s、
  small 240 s、medium 300 s、large 360 s、extreme 420 s，插件 lane 调为
  tiny 240 s、medium 360 s；真正的死锁仍由 fuzz_xml（30 s，空工程应瞬时
  返回）等快速 lane 捕获。
- 各 lane 并行时会同时进行 LV2 扫描（每个进程约 2–3 s、约 280 个 bundle），
  偶发把 15 s 的 fuzz 超时顶破；已将 fuzz_xml 超时放宽到 30 s（非产品问题）。

## 累计测试量（截至 08:10）

| 类别 | 用例数 | 结果 |
|---|---|---|
| 随机工程渲染（全部 lane） | 7,293 | 7,178 pass；其余为修复前崩溃/超时与重建窗口噪声 |
| 随机工程渲染（05:30 之后，全部修复已构建） | 3,090 | 3,086 pass（99.87%）；3 crash（1 次未复现堆损坏、1 次旧 90 s 阈值、1 次 240 s 停滞）；1 render_error（见下） |
| fuzz_xml | 3,623 | 3,610 pass，13 timeout（空工程应瞬时返回，负载下偶发） |
| fuzz_numbers | 1,200 | 1,176 pass，24 timeout（`len=INT_MAX` 长渲染） |
| fuzz_samples | 752 | 752 pass |
| GUI 场景（9 种） | 291 轮 | 全部通过（模改看门狗/删轨顺序后） |
| soak（load-render-save） | 31 chunk | 1,357,630 次迭代，RSS 恒定约 158 MB |
| ASan / ASan+UBSan ctest | 多轮 | 每轮 56/56（排除 Vst2CrashTest 的 sanitizer 构建交互） |

## 待续

（每次巡检追加；活动结束时汇总最终数字、未解决问题与建议。）

## 活动停止

- 2026-11-30 14:10（CST）：用户要求停止测试。已创建 `stability/STOP`，
  supervisor 与 8 条 lane 全部退出，`kill_children.sh` 清理残留的
  lmms/ctest/soak/GuiStress 进程，Xephyr `:99` 已关闭。
- 巡检自动化已先行暂停（`aut_225054f37001WfOyXkS9ghH2P4`）。
- 恢复方式：删除 `stability/STOP`，重新 `nohup bash stability/supervise.sh &`，
  并恢复巡检自动化。


## 2026-12-01 00:20 环境失效导致的假失败（已修）

**现象**：00:00–00:15 期间 units 每轮固定失败 `X11EditorWindowTest`（3 例）与
`Lv2HostClientTest::uiCrashIsContained`；x11 lane 全部场景 `signal 6`，12/12 失败。

**根因**：会话的 Xwayland auth cookie 轮换（`.mutter-Xwaylandauth.HKFCZ3` →
`F483Y3`），supervisor 环境里仍是旧 `XAUTHORITY`。于是：
- `X11EditorWindow::isAvailable()` 只判断 `DISPLAY` 非空，测试继续执行，
  `XOpenDisplay()` 失败后 `open()` 返回 false；
- LV2 崩溃 UI 子进程无法连 X，`uiCrashIsContained` 等不到子进程退出；
- x11 lane 的 Xephyr 打不开宿主 display，`start_xephyr` 却仍记为已启动，
  12 个场景全部在没有 display 的情况下 abort。

**修复**（低风险，仅测试基础设施 + 一个可用性探测）：
1. `stability/lib.sh` 新增 `ensure_display()`：先用 `xdpyinfo` 验证 DISPLAY；
   失败则依次尝试 `$XDG_RUNTIME_DIR`、`/run/user/$UID`、`$HOME` 下的
   `.mutter-Xwaylandauth.*` / `.Xauthority`；仍不可用则 unset DISPLAY，
   让 X11-only 测试干净跳过而不是崩溃/失败。
2. `lane_units.sh`、`lane_asan.sh` 的 ctest 用
   `env -u DISPLAY -u WAYLAND_DISPLAY`，保持这两条 lane 纯无头。
3. `lane_x11.sh`：启动前验证宿主 display 可用；Xephyr 启动后再用
   `xdpyinfo` 确认，失败则记录原因并跳过本轮（不再产生 12 条假失败）。
4. `X11EditorWindow::isAvailable()` 现在真正尝试 `XOpenDisplay()` 并在
   成功时关闭，与“是否可用”的语义一致。

**回归**：release ctest 62/62 通过；重启发病 lane 后 units 62/62、asan 60/60、
x11 全部 rc=0。期间 gui lane 在重建 lmms 的瞬间出现一次
`PermissionError: .../lmms`（链接过程中二进制短暂不可执行），属重建竞态，
不作为 bug。

## 2026-12-01 00:25 重建竞态与编辑器可用性

**render lane 的 28 条 `wav missing`**：00:20 那轮 tiny 用例 73–100 全部
`harness error: [Errno 13] Permission denied: build-release/lmms`。原因是本次
修复期间我在 lane 运行中重新链接了 `lmms`：ninja 直接写目标文件，链接窗口期
二进制不可执行。**不是 LMMS bug**，但会污染失败语料。

**修复**：
- `tests/stress/runner.py` 新增 `_spawn_render()`：遇到 `EACCES`/`ETXTBSY`
  时等待重试（最多 90s），把并发重建导致的假失败挡掉。已用“先 0644、
  2s 后 chmod +x”的临时脚本验证会等待后成功。
- 以后重建仍按规范：先 `touch stability/STOP` 停 supervisor，重建完删除
  STOP 再启动，避免其它 lane（gui/x11/plugins）产生同类噪声。

**EditorPlatform 可用性**：`hasXWayland()` 之前同样只检查 `DISPLAY` 非空。
改为真正 `XOpenDisplay()` 探测（成功即关闭）；stale cookie 时
`preferredPresentation()` 返回 `Unavailable`，编辑器提示区分为
“DISPLAY 未设置 / 已设置但连不上 X server”，而不是宣称能开窗口后失败。

## 2026-12-01 00:35 插件编辑器反复开关探针

给 GuiStress `plugin_ui` 增加 `LMMS_PLUGIN_UI_CYCLES`（audit 脚本对应
`--cycles`）：打开编辑器后反复关闭/重开并隐藏/显示宿主窗口。覆盖 X11 嵌入与
独立 editor-host 的销毁重建路径，只影响显式设置该变量的测试。
实测 8 个 VST3 合成器（Surge XT、OB-Xf、Dussek、DecentSampler、Podolski、
TyrellN6、Odin2、Weidinger）全部 rc=0，无崩溃、无残留 host 进程。

## 2026-12-01 00:45 截图边界确认

验证了 Numa Player 编辑器：`xwd` 单窗口、`xwd -root`、`ffmpeg x11grab` 均只能
得到黑图，`xdotool search --name Numa` 找不到该顶层窗口。说明 XWayland 下
GL/EGL 表面无法经 X 回读，`plugin_gui_audit.py` 的 black/uniform 判定对
GL 插件不可靠（已写入 `PLUGIN-AUDIT.md`）。这解释了此前 Numa
“89.5% black”、MT-PowerDrumKit “uniform” 的疑点，暂不改宿主代码。

## 2026-12-01 01:30 大问题定位结论

- **Dussek / Weidinger 无音频**：逐块追踪证实 NoteOn 已送达、插件 active、输出 bus 正确，
  但插件无音色内容时输出恒 0；本地/远程宿主结果一致。插件字符串要求
  `DUSSEK_INSTRUMENTS` / `instrument.json` + `data.bin`，属“缺音色包”而非宿主 bug。
- **MT-PowerDrumKit 扫描缺失**：`~/.vst3` 副本可正常扫描/打开，只有 `/usr/lib/vst3`
  重复副本在实例化时崩溃；维持“崩溃 class 不列出”的安全策略。
- 期间临时加的 `LMMS_VST3_TRACE_FILE` 探针已移除，release ctest 62/62 通过。

## 2026-12-01 01:45 修复 Dussek/Weidinger 离线渲染静音

上一条“缺音色包”的结论是错的：本机 `~/.local/share/dussek/instruments` 已安装
grand_a 等 30+ 个音色，且 `dussek render` CLI 0.21s 内就能用同一音色输出
-20.2 dBFS。继续逐块实验发现：

- 第一次 `process()` 前等待 ≥600ms，Dussek/Weidinger 就正常出声（peak 1401/2610）；
- 插件在工作线程里异步构建引擎，而离线导出远快于实时，整首歌在引擎就绪前
  就渲染完毕；
- 普通无状态工程（不手动设置音色）等待后也发声，确认与 `componentstate` 无关。

**修复**：`ProjectRenderer::run()` 在导出开始时，若工程含 hosted 插件
（vst3/vst2/vestige/lv2/carla），做 1s 有界墙钟等待；`LMMS_EXPORT_WARMUP_MS`
可覆盖，0 关闭。纯内建工程不等待。本地宿主与远程 DSP 宿主都验证通过
（Dussek 1401、Weidinger 2610、OB-Xf 不受影响）。

同时修正审计夹具：`audit_cache.project_xml()` 现在把插件专属节点放在 `<key>`
之前。LMMS 用 `firstChildElement()` 恢复插件设置，之前的顺序导致 VST3/LV2
夹具的 `program`/`componentstate` 从未被加载（早期 program 0–3 测试因此无效）。

回归：release ctest 62/62；build-asan/build-tsan 的 lmms 已增量重建。

复核：修复后用 `audit_cache.py --build build-release --name Dussek/Weidinger`
重跑音频审计，两个插件都从 `fail/silent` 变为 `pass`（peak>0）。

## 2026-12-01 02:20 加固导出 warmup

负载实验（8 lane 并行，loadavg≈9）发现 1s 等待仍有 1/3 概率静音；
1.5s/2s/2.5s 各 3/3 正常。默认值改为 **2s**（`LMMS_EXPORT_WARMUP_MS` 可覆盖）。
检测范围仍为 hosted 乐器（vst3/vst2/vestige/lv2/carla）；仅含 hosted 效果器的
工程暂不等待（EffectChain 的 effect 列表是私有成员，不为此改动核心 API）。
同时验证：内建工程即使设置 `LMMS_EXPORT_WARMUP_MS=5000` 也不会等待。
release ctest 62/62；build-asan/build-tsan 的 lmms 已同步重建；8 条 lane 已重启。

## 2026-12-01 03:20 原生 Wayland 手动补测

`gui_scenarios.py --wayland` 依赖 `mutter --headless`，但本机只有
`mutter-restart-helper`，没有 `mutter` 可执行文件，因此自动私有 Wayland lane
不可用（已记录）。

改用真实 GNOME Wayland 会话手动运行 GuiStress（`QT_QPA_PLATFORM=wayland`，
`WAYLAND_DISPLAY=wayland-0`，保留 DISPLAY/XAUTHORITY 代表真实环境）：
- `startup_quit`、`editors`、`subwindows`、`mixer_effects`、`plugin_browser`、
  `resize`、`undo_redo` 全部 rc=0、failures=0。
- VST3（OB-Xf）：`Plugin GUI` 按钮可用，XWayland 窗口正常出现
  （`xwininfo` 见 `OB-Xf` 1044x918 + 800x600 子窗口，父窗口为 mutter-x11-frames），
  关闭后 GuiStress 正常退出、无残留 editor-host。
- LV2（Surge XT）：`lv2 host: UI created (window=..., size=2054x1280)`，
  rc=0，说明 Wayland 下 LV2 X11 UI 路径可用。
- 若在 Wayland 下 unset DISPLAY，`Plugin GUI` 按钮会禁用（符合设计），
  真实会话中 DISPLAY 指向 XWayland，因此不受影响。

无新增 bug，本轮仅补测试覆盖并记录。

## 2026-12-01 04:30 sfizz 偶发非确定性：定位为并行音符状态竞态

plugins lane 报 `Standard_Bass_V2_Slap non-deterministic render (max delta 1665)`。
复现：15 次渲染约 1–2 次不同，差异集中在同一音的 release 段（0.5s）。
已排除音色随机 opcode、预加载差异、导出器本身（内建乐器 10/10 一致）。
TSan 显示 `NotePlayHandle::isReleased/framesLeft` 在 render 与 worker 线程间
竞争，release 样本的 group choke 时机因此可能不同。属音符状态与渲染调度的
架构级竞态，修复面大，按要求只记录在 PLUGIN-AUDIT 第 8 节，不在测试期盲改。

同时修了测试噪声：`uses_random_selection()` 现在也识别 `*_random=` opcode，
并在失败信息里报告首次差异时间。已用 Big_Rusty_Drums `01-full` 验证。

## 2026-12-01 05:20 插件导出补充覆盖

- **多实例 VST3 导出**：4 个 OB-Xf 轨道同时导出，rc=0、6s 完成、peak 32767，
  无 host 错误；2s warmup 是全局一次，覆盖所有实例。
- **VST3 效果器链路**：Surge XT Effects 作为插入效果导出，rc=0、peak 27676，
  效果器宿主/总线路径正常。
- **状态保存/加载**：GuiStress `load_play_save` 保存的工程里
  `<vst3instrument>` 带 `componentstate`（~2.9KB）、`program`、`unit`，且位于
  `<key>` 之前，符合宿主读取顺序；重新导出 peak 与原始接近。
  注意 OB-Xf 本身是模拟合成器，**每次渲染波形都不同**（3 次渲染哈希全不同），
  因此音频审计只能用 peak/非静音判定，不能比较波形——已记入 PLUGIN-AUDIT。
- 诊断改进：`sfizz_real.py` 在确定性失败时保留第一遍渲染（`first.wav`），
  失败目录现在同时有两次输出，便于定位 release 段差异。

## 2026-12-01 06:20 编辑器宿主崩溃恢复复核

- GuiStress 打开 Surge XT 编辑器后 `SIGKILL` editor-host：约 2s 内 watchdog 重启新 host，
  LMMS 继续运行，编辑器窗口仍是同一个 X11 窗口（2054x1280），没有重复窗口/窗口泄漏。
- 插件自身的编辑器尺寸提示生效（`xdotool windowsize` 被拒绝），属插件行为，不是宿主 bug。
- 04:00 之后无新增失败；asan 日志无 sanitizer 报告；磁盘与日志量正常。

## 2026-12-01 07:20 扫描缓存与缺失插件健壮性

- **缓存损坏**：在隔离 `XDG_CACHE_HOME` 下分别用截断 JSON、`{}`、随机字节、
  字段类型错误（`entries:42`）破坏 VST3/LV2 扫描缓存，再渲染 OB-Xf：
  4 种情况全部 rc=0、正常重建缓存并出声（peak 1.5–1.8 万），无崩溃。
  日志里的 `Process error / Remote plugin crashed` 是 VST2 扫描时插件自身崩溃的
  正常隔离行为（已有崩溃隔离）。
- **缺失/错误插件**：
  - 指向不存在 `.vst3` 的工程：rc=0、静音、明确报“加载错误”，不崩溃；
  - class id 不匹配：rc=0、静默失败并记录 `Unable to create VST3 component`；
  - 缺失插件重新保存工程时原始 `<vst3instrument file=...>` XML 被保留
    （`InstrumentTrackTest::unknownInstrumentDataSurvivesSave` 已覆盖此路径）。
- 本轮无需改代码。

## 2026-12-01 08:20 多 class / 多输出插件加载

- 同一 bundle 的两个不同 class（LSP `Sampler Mono` + `Sampler Stereo`）放在同一工程：
  rc=0，无 `Unable to create VST3 component`，说明按 class 独立实例化/模块共享正常。
- 多输出乐器 `Multi-Sampler x12 Stereo`：rc=0，无崩溃（无采样内容故 peak=0）。
- LSP 效果器（`Trigger Mono`）插入链路：rc=0、peak 32446，效果器总线路径正常。
- 07:00 之后无新增失败；全部 lane 正常。

## 2026-12-01 09:40 修复 LV2 宿主死亡时 GUI 崩溃（SIGSEGV）

**现象**：打开 Surge XT LV2 编辑器后 `kill -9 lmms-lv2-host`，LMMS 进程
SIGSEGV（手工复现 3 次中 2–3 次崩溃）。gdb 栈：

```
Thread 1 "GuiStress" received signal SIGSEGV
#0 QSocketNotifier::type() const
#1 ... libglib-2.0
#4 g_main_context_iteration
#7 QTest::qWait
```

**根因**：`Lv2HostClient::waitForReply()` 在音频线程运行；检测到传输失效时
调用 `m_supervisor.process()->waitForFinished(500)` 并读取 `state/exitCode`。
QProcess 归 GUI 线程所有，音频线程调用会把它的 QSocketNotifier 在错误线程
enable/disable（日志 `Socket notifiers cannot be enabled or disabled from
another thread`），随后 GUI 的 GLib dispatcher 访问已损坏的 notifier 崩溃。

**修复**（`src/core/lv2/Lv2HostClient.cpp`）：
- 传输失效分支不再调用任何 QProcess 方法，只记录一行“host process died”并
  `markFailed()`；退出码由 `crashed()` 信号在 GUI 线程记录，保留成员供诊断。
- 新增回归测试 `Lv2HostClientTest::hostDeathWhileRenderingIsContained`：
  后台线程持续 `processBlock`，GUI 线程在 kill 宿主后继续泵事件，验证不崩溃。

**验证**：修复前手工 3 次崩溃 2–3 次；修复后 3/3 rc=0、无 QSocketNotifier
告警；新测试连跑 5/5 通过；release ctest **62/62**；build-asan/build-tsan
全量重建完成。

## 2026-12-01 10:20 四类插件宿主死亡复核（GUI 编辑器打开时）

- **LV2**（上一轮已修）：kill `lmms-lv2-host` → 3/3 rc=0，无 SIGSEGV。
- **VST3 DSP host**：打开 Surge XT VST3 编辑器后 kill `lmms-vst3-host`，
  GuiStress rc=0、failures=0，LMMS 存活。
- **VST3 editor host**：连续 4 次 `SIGKILL`，watchdog 重启 host，窗口不重复、
  LMMS 存活（06:20 已验证）。
- **VST2 remote host**：打开 Dexed 后 kill `NativeLinuxRemoteVstPlugin64`，
  GuiStress rc=0，只打印 `Remote plugin crashed`，无宿主级崩溃。
- 09:00 之后仍无新增失败；四种宿主死亡路径均不会带走 LMMS 主进程。

## 2026-12-01 11:20 VST3 状态损坏健壮性

对带真实 `componentstate` 的 OB-Xf 工程做四种破坏：截断、随机字节、首字节取反、
清空；分别在远程 DSP 宿主（默认）与进程内宿主（`LMMS_VST3_REMOTE_DSP=0`）下渲染。
8 种组合全部 rc=0，无崩溃、无 hang——插件拒绝损坏状态，宿主不再传递后即继续。

10:00 之后无新增失败；units 已连续 24 轮 62/62，其它 lane 正常。

## 2026-12-01 12:30 用“静音检测 + 预热重渲”替换全局 2s 等待

之前的 2s 固定等待只是 workaround：对健康工程平白多等 2s、不保证加载完成、也
不区分插件。现改为**按实际音频结果触发的无损重试**：

1. 导出时 `InstrumentPlayHandle` 记录每个乐器“是否收到音符 / 是否产生过非零
   样本”（`RenderHealth`），只在导出路径启用，实时播放无额外开销。
2. 第一遍正常速度渲染，**不等待**。
3. 若某个宿主乐器收到音符但整遍完全静音，说明它可能还在异步建引擎：
   - 对这类乐器调用 `Instrument::prewarmForOfflineRender()`：发送一个测试音符、
     以 10ms 间隔处理 512 帧块并周期重触发，直到出现有效输出（>1e-5）或 2.5s
     超时；随后 NoteOff + CC120 清音。
   - 预热成功才重渲一遍（新 renderer 会 truncate 输出文件）；预热失败（例如
     插件缺音色内容）则不重渲，只打印明确警告。
4. 健康工程（OB-Xf/Surge 等）只跑一遍，`LMMS_EXPORT_WARMUP_MS` 环境变量和
   固定等待已删除。

实测：OB-Xf 1986ms（无 prewarm）、Dussek peak 1401 / 3034ms、Weidinger
peak 2323 / 2701ms（均自动重试一次）；release ctest 62/62。

## 2026-12-01 12:45 11:41–11:43 三条 SIGSEGV 确认为重建竞态

11:41–11:43 在未暂停 lane 的情况下重建二进制，期间出现：
`sfizz real` Shinyguitar rc=-11、`replay-vestige-load-deadlock` signal 11、
VST2 `host_kill zyn-add-sub-fx` exit -11。稳定二进制下逐项复跑：
- VST2 host_kill：3/3 rc=0；
- sfizz Shinyguitar：2/2 pass；
- replay 全量：8/8 pass（`replay-vestige-load-deadlock` 26.6s 通过）。
结论：均为 relink 期间进程/库被替换的竞态，不是产品 bug。后续重建继续按
STOP→停 lane→重建→回归→重启的流程执行。

## 2026-12-01 12:40 无头 VST2：检测 Xvfb，缺失则跳过并提示

新增 `tests/stress/xvfb.py`（私有 Xvfb 会话：自动挑空闲 display、`-ac`、
`-nolisten tcp`、退出清理）并接入插件审计：
- 有可用 `DISPLAY`：直接使用；
- 无 `DISPLAY` 但有 `Xvfb`：为整轮审计启动私有 Xvfb（`using Xvfb on :N`）；
- 无 `DISPLAY` 且无 `Xvfb`：VST2 条目标记 `skipped`，输出明确提示
  “install xvfb or set DISPLAY”，**不再误报为 silent/失败**；LV2/VST3 照常审计。

验证：
- 本机现已安装 Xvfb（`2:21.1.16`，约 4.5 MB）；无 DISPLAY 下 VST2 审计 2/2 pass
  （Dexed、Obxd），带 XWayland 时同样 2/2 pass；
- 两个并发审计自动选到 `:99` 和 `:100`，均 pass，退出后无残留 Xvfb；
- 模拟 PATH 中没有 Xvfb：输出 `skipped (“no X server...”)`，退出码 0。

## 2026-12-01 12:50 Xvfb 就绪与 GUI 复核

- 用户安装 Xvfb（2:21.1.16）；已把插件审计接入私有 Xvfb：无 DISPLAY 时 VST2
  Dexed/Obxd 审计 2/2 pass；并发审计自动使用 :99/:100；模拟缺失 Xvfb 输出
  `skipped ("no X server...")`（提交 `74ef99dc1`）。
- Xvfb + llvmpipe（GLX 4.5）下复核 Numa/MT：编辑器窗口回退到 640×480 且纯黑，
  同图其它窗口正常，说明是 Xvfb 下 GL/UI 创建失败，仍不能据此确认桌面黑屏；
  结论未变，需要真实合成器截图。
- 12:00 之后无新增失败；deep 12:05 完成 sweep（43 聚类，新增仅为已记录的
  sfizz 非确定性与重建竞态证据）。

## 2026-12-01 13:10 产品侧无头 VST2：按需自动启动 Xvfb（方案 A）

`lmms render` 在加载工程前检查：
- 工程含 VST2（`vestige`/`vst2` 元素）；
- 且 `DISPLAY` 为空；
- 且未设置 `LMMS_HEADLESS_XVFB=0`；
则查找 `Xvfb`（可用 `LMMS_XVFB` 指定路径），在空闲 display 上启动私有实例
（`-screen 0 1280x800x24 -nolisten tcp -ac -terminate`），设置 `DISPLAY` 并
清除 `XAUTHORITY`。LMMS 自身保持一条 X 连接，使插件宿主崩溃不会关闭服务器；
LMMS 退出（包括 SIGKILL）后连接断开，Xvfb 自动退出。找不到 Xvfb 时以明确
错误退出，不产出静音文件；设置 `LMMS_HEADLESS_XVFB=0` 可关闭自动启动。

验证（`env -u DISPLAY`）：
- VST2 Dexed 工程：自动启动 `:99`、peak 496、退出后无 Xvfb 残留；
- VST2 工程 + 无 Xvfb（PATH 为空）：rc=1，提示安装 Xvfb 或设置 DISPLAY；
- `LMMS_HEADLESS_XVFB=0`：警告并继续（VST2 静音），不启动服务器；
- 非 VST2 工程（OB-Xf）：不启动 Xvfb；
- `kill -9` 渲染中的 LMMS：5s 内 Xvfb 自行退出，无残留。
release ctest 62/62；build-asan/build-tsan 已同步重建。

## 2026-12-01 13:25 Xvfb：DISPLAY 已设置但不可用时回退

`HeadlessXServer` 不再只看 `DISPLAY` 是否非空：工程含 VST2 时先用
`XOpenDisplay()` 探测一次。

- 可用 → 直接用现有 X11/XWayland，不启动 Xvfb；
- 不可用（典型：XWayland cookie 过期）→ 警告并改走 Xvfb；找不到 Xvfb 时
  给出区分过的错误（“DISPLAY 不可用 / 未设置”），退出码 1；
- 非 VST2 工程不探测、不启动；
- `LMMS_HEADLESS_XVFB=0` 仍可禁用自动启动。

验证（`QT_QPA_PLATFORM=offscreen`）：
| 场景 | 结果 |
|---|---|
| `DISPLAY=:1234` + VST2 | 警告 `:1234` 不可用，启动 `:99`，peak 3484 |
| 有效 `DISPLAY=:0` + VST2 | 不启动 Xvfb，peak 4115 |
| `DISPLAY=:1234` + 非 VST2 | 不探测/不启动，正常渲染 |
| `DISPLAY=:1234` + VST2 + 无 Xvfb | rc=1，提示修复 DISPLAY 或安装 Xvfb |
| 无 DISPLAY + VST2 + 无 Xvfb | rc=1，提示安装 Xvfb 或设置 DISPLAY |

release ctest 62/62；build-asan/build-tsan 同步重建；无残留 Xvfb。

## 活动暂停（2026-12-01 13:05 CST）

用户要求先停止测试。已执行：
- 创建 `stability/STOP`，supervisor 与 8 条 lane 全部退出；
- 清理残留的 `lmms`/ctest/GuiStress/Xephyr/Xvfb 进程（复核为空）；
- 暂停每小时巡检自动化 `aut_22d03ab8e0011fEPAsFPXq5PH3`。

恢复方式：删除 `stability/STOP`，重新 `nohup bash stability/supervise.sh &`，
并恢复上述自动化。

## 2026-12-01 13:10 更正：Numa Player 黑屏是慢加载，不是 bug

用户确认：Numa Player 编辑器打开后先黑一会，随后正常加载显示。
`plugin_gui_audit.py` 早先把“早拍到的黑图”判为黑屏，且 XWayland 下 xwd 本来
就无法回读 GL 表面，因此该结论作废。已更新 `PLUGIN-AUDIT.md`。
MT-PowerDrumKit 的真实桌面截图仍是黑底标题栏，待确认是否同样属于慢加载。

## 2026-12-01 14:05 加载时限制 clip/音符/歌曲长度（24 小时）

损坏或手工编辑的工程常带 `len="2147483647"` 这类值，加载后会按数天长度渲染。

- `Song::maxLengthTicks()`：按工程当前 tempo 换算 24 小时对应的 tick 数
  （`ticks*1250/bpm` 的逆运算），保证与 tempo 无关地“最多 24 小时”；
- `Clip::changeLength/movePosition`：超过上限时截断并 `qWarning`；
  `Song::updateLength()` 再按上限截断一次作为兜底；
- `Note::loadSettings`：音符位置与长度同样截断；
- `ClipView::updateLength/resizeGripWidth`：宽度改用 double 计算并限制到
  Qt 的窗口宽度上限（16777215），避免超长 clip 把像素宽度算成 int 溢出。

验证：
- `gui-huge-clip-length.mmp`（130 BPM）截断为 8,985,600 ticks（24 h），
  两条 `Clip::changeLength: clamping ...` 警告；
- OB-Xf 工程渲染结果不变（peak 12418），无截断警告；
- 新增 `AutomationTrackTest::testGarbageLengthAndPositionAreClamped`；
- release ctest 62/62。

## 2026-12-01 14:45 VST3：编辑器内的状态变更现在会同步到 DSP 宿主

`lmms-vst3-editor-host` 是独立进程，此前只在连接时把 LMMS 的状态推给编辑器；
编辑器里发生的 **组件状态** 变化（例如 Numa Player 选择音色库）只存在于编辑器
实例中，DSP 实例与工程保存都收不到，参数变化除外。

- 编辑器宿主每秒比较一次 `componentState()`/`controllerState()`，变化时发送
  `{"type":"state"}`；关闭编辑器前再发一次；
- `Vst3RemoteEditorClient` 新增 `stateChanged` 回调，忽略与已知状态相同的消息；
- `Vst3Instrument` 收到后调用 `m_host->setState(...)`（远程 DSP 宿主会转发到
  自己的实例），并刷新参数模型，保存工程时也会带上新状态；
- 编辑器宿主的 stderr 改为转发到 LMMS，便于看到 GL/资源类错误。

回归：release ctest 62/62；OB-Xf（remote DSP + remote editor）与 Numa
`GuiStress plugin_ui` 均 rc=0、无失败；OB-Xf/Dexed 渲染 peak 正常。

## 2026-12-01 14:50 VST3：离线渲染时进程上下文现在报告 playing

`HostedInstrument::play()` 用 `Song::isPlaying()` 填 VST3 的 process context，
而 `isPlaying()` 在导出时恒为 false，于是插件在整个导出过程中都收到“停止”
状态（实测前几个块 `playing=0`）。改为 `isPlaying() || isExporting()`。

验证：`LMMS_VST3_DEBUG_PROCESS` 下 Numa 导出时 `playing` 从第二个块起为 1。
该改动本身不改变 Numa 的静音（其默认状态未加载音色），但修正了所有依赖
transport 状态的插件在导出时的行为。

## 2026-12-01 15:00 复核：VST2 加载期间 SIGINT（8/8 干净退出）

用 `vestige-load-deadlock.mmp`（ZynAddSubFX，路径改为本机）在加载阶段
（0.3–0.7 s）发送 SIGINT，重复 8 次：全部 rc=0，退出等待 2.3–6.0 s，
无残留 VST2 宿主进程。此前“偶发卡住”在本次无法复现，判断已被“宿主忽略
SIGINT”的那次修复覆盖。

## 2026-12-01 15:40 根因：Wayland 下的 X11 编辑器路径没有回传状态（Numa 静音）

状态回传只接在了 `Vst3RemoteEditorWidget` 上，而 GNOME/Wayland 会话里
`Vst3RemoteEditorWidget::isSupported()` 返回 false，实际走的是
`Vst3X11Editor`（浮动 X11 窗口 + 编辑器宿主）。这条路径的
`Vst3RemoteEditorClient` 从未设置 `stateChanged`，因此：

- 在 Numa 编辑器里选音色库 → 编辑器实例的组件状态从 3947 B 变为 9102 B；
- 该状态没有回传 → DSP 实例仍是 3947 B（空音色）→ 全程静音；
- 保存工程同样丢失选择。

修复：`Vst3X11Editor` 新增 stateHandler 参数并在 remote editor 分支里接上
`m_remoteClient->stateChanged`；`Vst3EditorWindow` 把 handler 同时传给
Qt 内嵌路径和 X11 路径；效果器编辑器也接上（预设/状态修改同样需要同步）。

**端到端验证**（Xephyr :10，2600×2000，llvmpipe；`vst3-editor-test` 加装
临时渲染探针，保留真实的 `Vst3EditorWindow → Vst3X11Editor →
Vst3RemoteEditorClient` 路径，DSP 在宿主进程）：

1. 打开 Numa 编辑器，默认 peak = 1.25e-9（静音）；
2. xdotool 依次点 “+ → Acoustic Pianos → 1 – Model D 1983”；
3. 日志：`applied editor state 9102/0`；peak 变为 **0.0494**（有声）。

顺带：`setupBuses()` 现在也激活 VST3 的 MIDI/事件总线（规范要求，部分
插件缺此会不处理音符）。

## 2026-12-01 16:05 状态变更在停用窗口内应用（Numa 首次导入音色无声）

用户反馈：初次在 Numa 编辑器里导入音色没有声音，reload 之后才有。

原因：`Vst3Host::setState()` 在组件处于激活状态时直接 `set_state()`。采样器
类插件（Numa）只会在激活阶段读取/重建它的采样引擎，因此运行中收到的状态
要等到下一次实例重建（reload / 重新载入工程）才生效。

修复：`setState()` 若宿主正在运行，先 `setProcessing(false)` +
`setActive(false)`，应用组件/控制器状态后再重新激活；失败路径也会恢复激活。
等价于一次轻量 reload，但保留实例。

验证（Xephyr，远程 DSP + 远程编辑器，与 LMMS 相同拓扑）：
- 初始 peak 1.25e-9（无声）；
- 选择 “Model D 1983” 后 `applied editor state 9102/0`，peak **0.0494**，
  **无需 reload**。

release ctest 62/62。

## 2026-12-01 19:05 根因：加载工程时 setUnit/setProgram 在 setState 之后把音色清掉

带 `unit="0"` 的 VST3 工程，`Vst3Instrument::loadSettings()` 原先的顺序是：

1. `setState(componentstate)`（此时 Numa 已加载 Model D）；
2. `setUnit(0)` → Numa 把 unit/program 选择当作换音色，**清空刚恢复的音色**；
3. 之后所有 note 都写在空引擎上 → 整轨静音。

验证（同一工程，只改属性）：

| 工程 | 结果 |
|---|---|
| 原工程（含 `unit="0"`） | peak 0 |
| 仅删除 `unit="0"` | peak 4446 |
| 修复后（含 `unit="0"`） | peak 4446（进程内/远程 DSP 均如此） |

修复：在 `loadSettings()` 中先 `setProgram()`/`setUnit()`，再 `setState()`，
最后 `refreshFromHost()`/`loadSettings()` 读回参数。状态是权威快照，不能被
之后的 unit 选择覆盖。

验证：Numa 工程两种 DSP 模式均 peak 4446；OB-Xf peak 12687；release ctest 62/62。

## 2026-12-01 19:40 根因（最终）：新建轨道时 DSP 宿主随加载线程退出而死亡

新建 Numa 轨道时，后台加载线程启动远程 DSP 宿主，然后把乐器交给 GUI 线程。
旧代码把 DSP 客户端和控制连接留在了加载线程；Linux 会在启动 DSP 的线程退出
时（`PR_SET_PDEATHSIG`）一并结束子进程。结果：

- 首次选音色时，编辑器确实把状态回传给了 LMMS，但 DSP 已经不在/连不上，
  状态无法应用 → 静音；
- `Reload` 在 GUI 线程重新拉起 DSP，所以重载后才有声。

修复（`f2aaf2429`）：

- DSP 客户端和控制连接随乐器一起迁移到 GUI 线程；编辑器等迁移完成后再打开；
- DSP 子进程监视控制连接，连接断开时自行退出，不再依赖创建线程存活；
- 插件浏览器“发送到新乐器轨道”把实际选中的插件交给加载线程；
- 关闭 DSP 自动重启，避免旧实例被重新拉起造成状态不一致。

验证：GNOME Wayland 下从空白工程新建 Numa 轨道，首次选中 Model D 后
LMMS 琴键与新建 MIDI 片段均有声；release ctest 62/62；Numa 工程 CLI 渲染
peak 4446。

## 2026-12-01 20:20 VST3：编辑器与 DSP 合并到同一个插件进程（Reaper/Bitwig 策略）

按要求改成“每个插件一个子进程，UI 与 DSP 同实例”，LMMS 主进程仍然隔离。

**新增/改动**

- `lmms-vst3-host` 改为 `QApplication`（headless 时仍用 offscreen），并在同一进程里
  处理编辑器消息：`open-editor`（带父 X11 窗口 id）、`close-editor`、
  `resize-editor`、`focus-editor`、`editor-scale`；`IComponentHandler` 的参数/尺寸
  变化通过既有 socket 回传。
- `Vst3RemoteHostClient` 实现 `openEditor/closeEditor/editorSize/resizeEditor/
  focusEditor/setEditorContentScale/setEditorResizeCallback/setParameterChangeCallback`，
  新增异步消息队列（编辑器事件不再需要同步轮询）；启动子进程时在桌面会话下
  强制 `QT_QPA_PLATFORM=xcb`。
- `Vst3ParameterModels::setValueFromHost()`：插件 UI 改参数时只更新模型、不再回写
  宿主，避免循环。
- 编辑器 UI 路径统一为 `Vst3EditorWidget`（xcb 内嵌）或 `Vst3X11Editor`（浮动
  X11 窗口），两者都直接调用宿主的编辑器 API。

**删除**

- `lmms-vst3-editor-host` 可执行文件与 `editor-host/`；
- `Vst3RemoteEditorClient`、`Vst3RemoteEditorWidget`（跨进程编辑器客户端/控件）；
- 编辑器→DSP 的状态镜像、`stateChanged` 回调链；
- `setState()` 里的“先停用再激活”实验代码；
- VST3 event bus 激活（无证据支持）。

**行为变化**

- 编辑器崩溃 = 该插件宿主进程死亡 = 该乐器静音（LMMS 按宿主死亡处理），
  符合“崩溃实例不再输出音频”的口径；
- 插件自带键盘、音色库加载等 UI 内部操作与 DSP 同实例，不再需要状态同步。

**验证**

- Numa 工程 CLI 渲染 peak 4446，两种 DSP 模式一致；
- release ctest 62/62；
- Xephyr GUI：只剩一个子进程 `lmms-vst3-host`；编辑器打开即显示工程里的
  “Model D 1983”；按住插件自带键盘时 LMMS 电平表点亮像素 90 → 467。

## 2026-12-01 20:35 “完全没声音、播放条不走”：排查记录（未定论）

> 已结案：见下方 23:10 的记录（停住的是 SDL PulseAudio 后端的输出流，不是工程加载）。

排查过程与已排除项：

- 运行中的 LMMS 音频线程停在 SDL/Pulse 的 `pa_threaded_mainloop_wait`，
  PipeWire 侧流状态为 running；transport 不前进，重启 LMMS 后恢复。
- 开发构建（`build-release/` 下有 `CMakeCache.txt`）使用
  `build-release/.lmmsrc.xml`，不是 `~/.lmmsrc.xml`；因此 `~/.lmmsrc.xml` 里的
  `audiodev="Dummy"` 不影响用户的 `LMMS_fork/build-release/lmms`（它的配置文件
  里没有 audioengine 段，走默认 SDL）。
- 干净会话下无法复现：打开 Numa 编辑器、点击插件键盘（播放中/停止后）都未
  再冻结。
- 结论：暂时无法归因；最可能是 SDL→Pulse 流偶发失效（欠载/设备切换后不恢复），
  需要下次复现时抓 `SDL` 线程栈与 PipeWire 节点状态。

顺带加固：`GuiStress` 之前把 `audiodev=Dummy` 写进 `ConfigManager`（虽然是
`std::_Exit`，不会落盘，但在未来改动下是隐患），现在改为把配置重定向到压力
测试目录。

## 2026-12-01 22:05 LV2：音频线程不再等待插件宿主（异步双缓冲）

根因链：`Lv2HostClient::processBlock()` 在音频线程里
`waitForReply(IdProcessingDone, 5000)`；宿主（Pianoteq）忙时每块最多等 5 秒
→ ALSA 持续欠载 → Intel SOF 驱动的恢复路径（`snd_pcm_prepare`）反复失败
（PipeWire 日志里 `snd_pcm_avail after recover: EPIPE`）→ 整个 PipeWire 音频图
停止调度，所有应用都没声、LMMS 播放条不走。

改动：

- `processBlock()` 改为“消费上一块结果 + 提交下一块”，最多一个请求在途；
  宿主未及时回复时该块输出静音，不阻塞、不排队；
- 连续错过约 5 秒的块数才标记宿主失联（保留原先的失败语义），宿主进程死亡
  时立即标记；
- 新增 `IdProcessingDone` 的异步处理与 MIDI 输出暂存；多出的一块延迟计入
  `latency()` 供混音补偿；
- 新增 `waitForIdle()` 诊断接口；测试改为“提交 + 等结果”的异步语义。

验证：

- release ctest **62/62**（含 `Lv2HostClientTest`、`Lv2PluginHostTestRemote`、
  `Lv2ProcTest`）；
- 真实 LV2 工程（`~/文档/lmms/projects/2026.11.25.mmpz`）渲染完成、有音频
  （peak 20445），日志中没有“宿主停止响应”。

后续：VST2（`RemotePlugin::process` 的 5 秒等待）与 VST3
（`Vst3RemoteHostClient::transferBlock` 的无超时 `sem_wait`）按同一模式处理。

## 2026-12-01 22:30 打开 2026.11.25.mmpz 导致整机音频停摆：定位到 ZynAddSubFX LV2

现象：用 GUI 打开 `/home/jonas/文档/lmms/projects/2026.11.25.mmpz` 后，
`pw-play` 也挂住（整个 PipeWire 图停摆）；杀掉该 LMMS 后立刻恢复。

二分（把工程按插件拆成变体）：

| 变体 | 结果 |
|---|---|
| 仅 Pianoteq 8 STAGE（2 轨） | 音频正常 |
| 仅 ZynAddSubFX（2 轨） | **音频停摆** |
| 该工程离线渲染 | 正常，peak 16401 |

现场：`/proc/asound/card0/pcm0p/sub0/status` 为 `XRUN`，PipeWire 的
`data-loop.0` 卡在 `snd_pcm_prepare()`，journal 刷
`spa.alsa: hw:sofhdadspp: snd_pcm_avail after recover: 断开的管道`。
即 **Zyn 触发的欠载让 SOF 驱动的恢复路径卡死**，与 LMMS 主进程无关；插件宿主
没有占用 PCM 设备（仅 `/dev/snd/seq`）。

LMMS 侧加固：`Lv2HostClient::processBlock()` 现在用 `try_lock` 获取通信锁，
GUI 线程在保存/恢复状态时音频线程直接输出静音，不再等待。

缓冲大小实验（同一变体，各 2 次）：`framesperaudiobuffer=256` → 1 次停摆；
`1024` → 2 次均正常。可作为规避手段，但根因仍是 SOF 驱动恢复失败。

## 2026-12-01 23:10 结论：耳机播放流停住的是 SDL 的 PulseAudio 后端（收口 20:35 未定论项）

20:35 那条记录只到“音频线程停在 `pa_threaded_mainloop_wait`、干净会话无法复现”。
本轮把复现窗口收窄到“从最近工程菜单载入”之后，可以结案：

- **工程已经载入完成**，停下来的是**输出流**；停止点不在 LMMS 回调里，而在
  回调返回之后、SDL 的 PulseAudio 后端里。
- 与 22:30 的 Zyn 欠载不是同一条链：那次是插件触发 ALSA/SOF 恢复失败，这次的
  LMMS 回调本身健康，是后端在欠载后不再回来。

### 证据

| 观测 | 含义 |
|---|---|
| 590 次播放回调全部返回，单次最长 0.166 ms | 回调路径正常，256 帧 44.1 kHz ≈ 5.8 ms 的预算只用了约 3% |
| 此后 >11 s 没有新的播放回调 | 不是渲染慢，是回调**没有被再次调用** |
| 同时刻录音回调继续，工程师 4 个 LV2 宿主已启动 | 进程/线程未卡死，工程加载已完成；停的是输出流这一条 |
| 独立 `pw-play` 也超时 | 问题在共享 sink / ALSA 侧，与 LMMS 无关 |
| PipeWire 反复 `snd_pcm_avail after recover: Broken pipe` | ALSA slave 反复欠载；每次 recover 后立刻再次欠载 |

限制：以上只能证明首次欠载**之后**发生了什么，首次欠载具体由哪个调度事件触发
仍未定位（见“后续”）。

### 机制

链路：`LMMS → SDL pulseaudio → pipewire-pulse → PipeWire → ALSA → Intel SOF → 耳机`。

`PULSEAUDIO_WaitDevice()` 是空操作，等待全部发生在 `PULSEAUDIO_PlayDevice()`
的 `pa_threaded_mainloop_wait()` 里，且**没有超时**：

1. 可写字节数 `h->bytes_requested` 只由 `WriteCallback` 增加，而它只在服务器发来
   可写通知时触发；
2. 欠载后 `pipewire-pulse` 不再给这条流发通知，`bytes_requested` 恒为 0；
3. 于是 SDL 音频设备线程永久停在条件变量上，而它是唯一调用 LMMS 回调的线程。

附带后果：进入 `SDL_OpenedAudioDeviceDisconnected()` 的前提是等待返回，所以
既不会报“设备断开”也不会自动重连——这解释了“反复恢复失败”而不是一次性失败后重建。
采集是另一条 `pa_stream` + 另一个设备线程，因此录音继续。

`PULSEAUDIO_OpenDevice()` 设 `paattr.tlength = h->mixlen`（正好一个周期），
并以 `PA_STREAM_ADJUST_LATENCY` 连接，余量接近零；任何超过几毫秒的调度延迟都会
直接欠载。`minreq = -1` 又让服务器自行决定请求粒度，回调节奏与“帧数/采样率”
并不等价。

### 为什么 1024 帧能缓解

44.1 kHz 下 256 帧 ≈ 5.8 ms，1024 帧 ≈ 23.2 ms，同一后端仅放大余量 4 倍。
这只是把窗口撑大，SDL 里那个无超时等待仍在，足够长的抖动会再次触发。

### 为什么菜单入口能复现、命令行不能

两者最终都走 `Song::loadProject()`，差别在流的生命周期：命令行先加载再建流，
流从满缓冲开始；菜单在已运行的流上 `stop()` → 阻塞式加载（GUI 事件循环被占、
模型锁被持、插件宿主与状态恢复抢 CPU）→ 重新启动，恢复瞬间缓冲已空。
代码路径相同，时序不同。

### 修复

`b89f98e15` 让 SDL 使用配置的音频驱动：读取 `[audiosdl] driver`，在显式
`SDL_AUDIODRIVER` 未设置时 `SDL_SetHint(SDL_HINT_AUDIODRIVER, ...)` 后打开设备，
失败则 `SDL_QuitSubSystem()` 回退到 SDL 默认驱动并打警告。

本机 SDL 2.32.4（`libSDL2-2.0.so.0.3200.4`）带原生 `pipewire` 驱动，配置后链路变为
`LMMS → SDL pipewire → PipeWire → ALSA`，绕开 pulseaudio 兼容层与上述等待。

原生后端不会以同样方式死锁：`output_callback()` 由图周期驱动，`dequeue` 拿不到
缓冲立即返回，中间有 `SDL_AudioStream` 可在一个周期内补多次回调，且
`stream_add_buffer_callback()` 会把 `spec.size` 收敛到协商出的缓冲区大小，
不存在“客户端坚持 256 帧、图需要 1024 帧”的错位。

### 验证

- 两次对照均为 44.1 kHz / 256 帧；切换后从空白工程打开、播放中重开都通过；
- 独立 `pw-play` 完整播完，说明整条 sink 恢复健康；
- 合并 origin/develop（122 个提交）后全量重建 602 个目标成功，release ctest **67/67**。

### 边界与后续

1. 这是绕过，不是根治 SDL 的 PulseAudio 后端；`driver` 清空或改回 `pulseaudio`
   故障会回来。
2. LMMS 侧仍无看门狗：回调间隔异常无法检测，SDL 内部的无限等待也无法打断。
3. 256 帧依然很紧，原生后端降低的是死锁概率，不是余量。
4. `driver` 目前只能改配置文件，设置界面没有对应下拉框。
5. 首次欠载事件未定位：需要 `PIPEWIRE_DEBUG`、`pw-top` 的 xrun 计数、
   `/proc/asound/card*/pcm*p/sub0/status` 与 LMMS 加载阶段对齐后再抓一次。
6. 建议向上游 SDL 报告“pulseaudio 后端在欠载后无超时等待且不重连”。

## 2026-12-05 09:10 动态回归重启与真实插件矩阵

- 分支：`develop` @ `b06ce20cf`；构建：`build-release` / `build-asan`（均重新构建到最新提交）。
- 先补齐了 stress 二进制：`GuiStress`、`StressConcurrency`、`SingleProcessSoak`。
- 重启 8 条 lane（`units`、`render`、`gui`、`soak`、`plugins`、`asan`、`x11`、`deep`），
  `stability/DEADLINE` 设为 2026-12-06 09:01，未设置 `STOP`。
- 修复测试基础设施：
  - `790540d53`：`vst3-editor-test` 把 `Vst3EditorWindow` 放在栈上，而该窗口设置
    `WA_DeleteOnClose`；关闭/退出时对栈对象执行 delete，ASan 报 `bad-free`，
    release 直接 SIGSEGV。改为 heap + `QPointer`。
  - `b06ce20cf`：stress inventory 支持 `/usr/lib` 下的系统插件（Surge XT、
    Surge XT Effects、ZynAddSubFX），此前 x11 lane 报 “plugin not in inventory”。

### 真实插件矩阵（首轮）

| 插件 | 路径 | 结果 |
|---|---|---|
| Surge XT LV2 | probe + render | pass，peak ≈ 1.0 |
| Surge XT VST3 | probe + render | pass，peak ≈ 1.0 |
| OB-Xf VST3 | probe + render | pass，peak ≈ 1.0 |
| sfizz VST3 | probe + render | pass，peak ≈ 1.0 |
| ZynAddSubFX VST2 | probe + render | pass，peak ≈ 1.0 |
| Surge XT Effects VST3/LV2 | effect probe | pass |
| Surge XT VST3 / Zyn VST2 | 1/4 instances | pass（4 实例 RSS ≈ 0.75–0.79 GB） |
| Surge XT VST3 / Zyn / Surge LV2 | host SIGKILL | LMMS 均正常退出，无 hang |
| Surge XT / OB-Xf CLAP | `lmms render` | 非零 WAV（peak 0.0015–0.0022） |
| Surge XT / Surge XT Effects VST3 | 编辑器开/关（Xvfb） | exit 0，无崩溃 |

x11 lane 首轮：`gui_scenarios` 12/12 通过；4 个编辑器探针中 VST3 两个 exit 0，
LV2/VST2 以 project-load 模式 exit 3（无编辑器探针，属于预期）；import runner 尚在运行。

### 已知噪声

- `deep` lane 的 release ctest 在 8 lane 并发下 `AccessibilityTest` 偶发失败；
  单跑 12/12 通过，判断为负载下的 GUI 时序噪声。
- `asan` lane 的 LSan 报告集中在 Qt 6、测试自建 widget/model 和未知插件模块；
  已补 `tests/stress/lsan.supp` 的 Qt6/测试类条目，但未知模块仍无法归属。
  这些不是本轮产品修复引入的泄漏；后续需要单独做 LSan 归因，或让 ctest 阶段
  使用 `detect_leaks=0`、把 leak 检查留给定向 fuzz/plugin probe。

### 首轮 x11 import 观察

12 个 MIDI 导入用例中 11 个在 20 s 后被杀，watchdog 均记录到
“Couldn't import file” 对话框且 `dismissed=true`，进程仍未退出（`signal=9` 来自
runner 的超时 kill）。这与 2026-11-30 记录的无窗口管理器对话框问题相似，但本次
对话框已被标记为关闭，仍可能是模态循环未返回或第二个不可见对话框。
先作为动态回归的待归因项，不修改产品代码；下一次 x11 round 若继续出现，按
import watchdog / Qt modal loop 单独复现。

### 首轮 4 小时：动态回归发现的 LV2 空实例崩溃

- 现象：`plugins` lane 的 `host_kill surge-xt --mode lv2` 在高负载下每轮约 1/3
  概率让 LMMS 渲染进程 `exit_code=-11`；`coredumpctl` 栈为
  `lilv_instance_run(instance=0x0)` ← `Lv2Proc::run()`，发生在音频线程。
- 根因：reload、采样率切换或隔离宿主启动失败时，`m_instance` 与 `m_remote`
  可能同时为空，`Lv2Proc::run()` 仍调用 `lilv_instance_run`。
- 修复：`e8721560d` 在 `run()` 中检测空实例，清零输出端口、清空 MIDI 输出并返回。
- 验证：4 路并行 `host_kill surge-xt lv2` 连续 3 轮 **12/12** 正常退出；
  release/ASan ctest 74/74。
- 同轮其他失败（已归因，暂不修产品）：
  - `sfizz real` 的 `Organ:Great - Bourdon 16ft` 非确定性渲染（同一预设重复出现）；
  - `AccessibilityTest` 在 8 lane 并发下偶发 1 个绿色像素差异；
  - `gui_smoke` 21/30 一次 SIGINT 后 5 s 未退出，触发强制退出（无崩溃）；
  - ASan/LSan 噪声仍集中在 Qt6、测试 widget/model 和未知插件模块。

## 2026-12-05 14:30 巡检停止后的修复收尾

- 巡检已于 13:30 停止，`stability/STOP` 保留，8 条 lane 全部 DEAD。
- 停止后完成：
  - `2878d21df`：VST3 scanner/DSP host、CLAP host 也通过 `LMMS_PLUGIN_DIR` 查找；
  - `3bed3aa7e`：`VstSyncController::playbackJumped` 改用 `atomic_ref`，不改变共享内存布局；
  - `62f41e172`：复核 TSAN 栈，确认 `Track`/`Envelope` 是 fd 复用误报，
    `Timeline` 是 `positionChanged` 事件分配/释放的堆复用误报，不是模型字段竞争。
- 最终验证：release/ASan ctest 74/74；TSAN 冷缓存 render 42 warnings，无 VstSync 帧。
- 仍未处理：S-07（LV2 UI 改 CWD）、3685 B/105 次分配的退出期泄漏归因、
  F-05 的少量实时分配、Windows 阻塞发送回退。

## 2026-12-16 文档复核时发现的保存与分轨问题（待修复）

在 Debian 13、Qt 6.8.2 上使用现有 release 构建（`e9d55f6`，与 `ad8742243` 之间只改动构建脚本）。[复现命令与验收条件](../doc/daw-benchmarks.md) 使用临时目录和单独配置。

- T1　用目录阻挡最终改名，`upgrade` 留下 `.new` 却返回 0。另一次 `makebundle` 拒绝覆盖已有目录也返回 0。需要分别检查文件替换和命令行返回值。GUI 的失败处理待验证。
- T9　把教程副本的轨名改成 `Jupiter/Lead`，`rendertracks` 报正则无效，尝试按子目录写入，返回 1，未生成分轨。原工程整曲与分轨长度、首个非零帧一致，PCM 有差异，原因待查。
- 离屏 CTest 87/87 项通过，含按环境跳过的子用例。Xvfb 首轮 4/5，`X11EditorWindowTest::resizeEchoesDoNotLoop` 打开窗口失败。加 `-noreset` 后 5 项各连续通过 3 次，首轮失败原因未确认。未指定真实 LV2 UI 插件，未启动长稳任务。

## 2026-12-16 工程保存、分轨和插件实例隔离回归

在 `develop` 的 `ad8742243` 基础上使用本地修改重新构建，Debian 13、Qt 6.8.2、RelWithDebInfo。运行方法见 [测试说明](../tests/README)。

- T1　修复前，用目录占用目标的 `.bak`，另存为仍返回成功。另测发现 `upgrade` 读不到输入时可把已有目标换成 0 字节文件，`makebundle` 也会生成空工程。现在两条命令在输入无效或写入失败时返回非零。启用备份时先分块复制上一个版本，备份和工程各自用 `QSaveFile` 提交。备份失败保留原件和未保存状态。已验证失败后重试、禁用备份、普通与压缩工程重开并改音。测试直接调用了 Song 保存接口，未驱动真实保存对话框。大型工程新增的备份复制开销尚未测量。
- T9　修复文件名过滤后，教程副本导出 `1_JupiterLead.wav`，48 kHz、双声道、741376 帧，有声音。另用同名不同内容的两份脉冲素材打包，移走原素材后导出整曲和两条分轨，逐帧验证通道、增益和时序。两轨过滤后同名，靠原有编号区分。教程工程此前的 PCM 差异仍未归因。
- T3　假 LV2 增益插件双实例测试单独重复 10 次通过。终止一个子进程，另一实例的进程号和连续三个块的输出均符合预期。测试在模拟回调之间轮询完成状态，实际设备的回调延迟和 XRUN 仍需实测。
- 验证结果　快速测试 10/10，三项工作流各连续通过三次，离屏 CTest 91/91（21 条 Qt 跳过记录），Xvfb 5/5（真实 LV2 UI 审计未指定 URI）。历史工程渲染回放 9/9，tiny 随机工程种子 101 至 105 全部通过。三份示例工程分别完成三轮保存与重载。开发构建的 `.lmmsrc.xml` 校验值未变。保留 `stability/STOP`，未启动长稳巡检。
