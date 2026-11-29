# 图标迁移对照

> 旧素材取 `data/themes/legacy/`，新素材取 `data/themes/default/`。
> 每次改动图标后，在表中追加或更新一行；只记文件名和一句备注，逐行不嵌图，统一用下面的对照图。
> 规范见 [`ui-spec.md`](ui-spec.md)。
>
> 当前覆盖：209 个图标、8 个滚动条箭头、1 个删除（`note_eight`）。最后更新：2026-11-29。
>
> 重新生成图片：`buildtools/icon-audit.py compare`（读取本文件表格）。

![旧 / 新图标对照](ui-ux-shots/icon-migration.png)

| 组 | 图标 | 旧 | 新 | 备注 |
| --- | --- | --- | --- | --- |
| 传输与常用 | `play` | `play.svg` | `play.svg` |  |
| 传输与常用 | `pause` | `pause.svg` | `pause.svg` |  |
| 传输与常用 | `stop` | `stop.svg` | `stop.svg` |  |
| 传输与常用 | `record` | `record.svg` | `record.svg` | 语义红 |
| 传输与常用 | `add` | `add.svg` | `add.svg` |  |
| 传输与常用 | `close` | `close.svg` | `close.svg` | 与窗口按钮统一尺寸的叉号 |
| 传输与常用 | `edit_undo` | `edit_undo.svg` | `edit_undo.svg` |  |
| 传输与常用 | `edit_redo` | `edit_redo.svg` | `edit_redo.svg` |  |
| 传输与常用 | `project_save` | `project_save.svg` | `project_save.svg` | 小圆角 U 形托盘 + 箭头 |
| 传输与常用 | `project_open` | `project_open.svg` | `project_open.svg` | 同系列打开文件夹，前盖带文件孔 |
| 文件与浏览 | `folder` | `folder.svg` | `folder.svg` | 左上标签、2px 圆角的单色剪影 |
| 文件与浏览 | `project_file` | `project_file.svg` | `project_file.svg` | 统一纸张 + LMMS 标志 |
| 文件与浏览 | `sample_file` | `sample_file.svg` | `sample_file.svg` | 统一纸张 + 同源五段波形 |
| 文件与浏览 | `project_new` | `project_new.svg` | `project_new.svg` | 统一纸张 + 加号 |
| 文件与浏览 | `project_export` | `project_export.svg` | `project_export.svg` | 统一纸张 + 向外箭头 |
| 文件与浏览 | `project_import` | `project_import.svg` | `project_import.svg` | 统一纸张 + 向内箭头 |
| 文件与浏览 | `zoom` | `zoom.svg` | `zoom.svg` | 搜索/缩放 |
| 文件与浏览 | `file` | `file.svg` | `file.svg` | 统一纸张轮廓与折角 |
| 文件与浏览 | `midi_file` | `midi_file.svg` | `midi_file.svg` | 统一纸张 + 圆润八分音符 |
| 文件与浏览 | `preset_file` | `preset_file.svg` | `preset_file.svg` | 统一纸张 + 书签 |
| 文件与浏览 | `soundfont_file` | `soundfont_file.svg` | `soundfont_file.svg` | 统一纸张 + SF 字样 |
| 文件与浏览 | `vst_plugin_file` | `vst_plugin_file.svg` | `vst_plugin_file.svg` | 统一纸张 + 插头 |
| 文件与浏览 | `project_open_recent` | `project_open_recent.svg` | `project_open_recent.svg` | 统一文件夹 + 时钟孔 |
| 文件与浏览 | `folder_locked` | `folder_locked.svg` | `folder_locked.svg` | 统一文件夹 + 锁孔 |
| 轨道与编辑器 | `instrument_track` | `instrument_track.svg` | `instrument_track.svg` | 与钢琴图标共用等宽上端键型 |
| 轨道与编辑器 | `sample_track` | `sample_track.svg` | `sample_track.svg` | 统一五段波形 |
| 轨道与编辑器 | `pattern_track` | `pattern_track.svg` | `pattern_track.svg` | 居中的两行三列方块，与其余轨道图标平衡用墨 |
| 轨道与编辑器 | `automation_track` | `automation_track.svg` | `automation_track.svg` | 沿用旧版轮廓，统一单色 SVG |
| 轨道与编辑器 | `master_volume` | `master_volume.svg` | `master_volume.svg` | 扬声器 + 声波 |
| 轨道与编辑器 | `metronome` | `metronome.svg` | `metronome.svg` | 梯形箱体 + 2 道刻度，与箱体等高的斜杆带配重 |
| 轨道与编辑器 | `clock` | `clock.svg` | `clock.svg` | 时钟 |
| 轨道与编辑器 | `tempo_sync` | `tempo_sync.svg` | `tempo_sync.svg` | 时钟 alias |
| 轨道与编辑器 | `reload` | `reload.svg` | `reload.svg` | 环形箭头 |
| 轨道与编辑器 | `edit_draw` | `edit_draw.svg` | `edit_draw.svg` | 旧版轮廓的铅笔 |
| 轨道与编辑器 | `edit_erase` | `edit_erase.svg` | `edit_erase.svg` | 旧版双色分区的单色橡皮擦 |
| 轨道与编辑器 | `edit_select` | `edit_select.svg` | `edit_select.svg` | 保留旧版虚线框，统一内边距与轻圆角 |
| 轨道与编辑器 | `edit_cut` | `edit_cut.svg` | `edit_cut.svg` | 剪刀 |
| 轨道与编辑器 | `edit_copy` | `edit_copy.svg` | `edit_copy.svg` | 双页 |
| 轨道与编辑器 | `edit_paste` | `edit_paste.svg` | `edit_paste.svg` | 剪贴板 |
| 轨道与编辑器 | `quantize` | `quantize.svg` | `quantize.svg` | 斜放的马蹄形磁铁，磁极小圆角 |
| 轨道与编辑器 | `progression_linear` | `progression_linear.svg` | `progression_linear.svg` | 等比例保留旧版斜坡，轻圆角 |
| 轨道添加 | `add_automation` | `add_automation.svg` | `add_automation.svg` | 缩小实心斜坡，右侧加号与同组图标一致 |
| 轨道添加 | `add_folder` | `add_folder.svg` | `add_folder.svg` | 统一文件夹 + 加号孔 |
| 轨道添加 | `add_pattern_track` | `add_pattern_track.svg` | `add_pattern_track.svg` | 与 pattern_track 共用两行三列布局，右下角方块替换为加号 |
| 轨道添加 | `add_sample_track` | `add_sample_track.svg` | `add_sample_track.svg` | 加粗五段波形，加号与 Pattern 对齐 |
| 音符 | `note` | `note.svg` | `note.svg` | 圆润八分音符，与 MIDI 文件同款 |
| 音符 | `note_whole` | `note_whole.svg` | `note_whole.svg` | 全音符 |
| 音符 | `note_half` | `note_half.svg` | `note_half.svg` | 二分音符 |
| 音符 | `note_quarter` | `note_quarter.svg` | `note_quarter.svg` | 四分音符 |
| 音符 | `note_eighth` | `note_eighth.svg` | `note_eighth.svg` | 八分音符 |
| 音符 | `note_sixteenth` | `note_sixteenth.svg` | `note_sixteenth.svg` | 十六分音符 |
| 音符 | `note_thirtysecond` | `note_thirtysecond.svg` | `note_thirtysecond.svg` | 三个弧形符尾，止于符头上方 |
| 音符 | `note_double_whole` | `note_double_whole.svg` | `note_double_whole.svg` | 双全音符，空心符头两侧各一根竖线 |
| 音符 | `note_none` | `note_none.svg` | `note_none.svg` | 无音符 |
| 音符 | `note_triplethalf` | `note_triplethalf.svg` | `note_triplethalf.svg` | 二分音符 + 数字 3 |
| 音符 | `note_tripletquarter` | `note_tripletquarter.svg` | `note_tripletquarter.svg` | 四分音符 + 数字 3 |
| 音符 | `note_tripleteighth` | `note_tripleteighth.svg` | `note_tripleteighth.svg` | 八分音符 + 数字 3 |
| 音符 | `note_tripletsixteenth` | `note_tripletsixteenth.svg` | `note_tripletsixteenth.svg` | 十六分音符 + 数字 3 |
| 音符 | `note_tripletthirtysecond` | `note_tripletthirtysecond.svg` | `note_tripletthirtysecond.svg` | 同款三符尾音符 + 数字 3 |
| 编辑器工具 | `strum` | `arp_free.svg` | `strum.svg` | 从共用的 arp_free 拆分为扫弦图标；经典主题保留原图 |
| 编辑器工具 | `edit_knife` | `edit_knife.svg` | `edit_knife.svg` | 45° 刀身，垂直刃边和 45° 刀尖，长刀刃配短握柄 |
| 编辑器工具 | `edit_merge` | `edit_merge.svg` | `edit_merge.svg` | 两个片段汇入同一支箭头 |
| 编辑器工具 | `edit_move` | `edit_move.svg` | `edit_move.svg` | 单一轮廓的四向箭头 |
| 编辑器工具 | `edit_rename` | `edit_rename.svg` | `edit_rename.svg` | 旧版文本框 + 光标 |
| 编辑器工具 | `edit_unlink` | `edit_unlink.svg` | `edit_unlink.svg` | 两个可辨认的链环，中间以斜杠隔开 |
| 编辑器工具 | `edit_tangent` | `edit_tangent.svg` | `edit_tangent.svg` | 旧版曲线及端点切线 |
| 编辑器工具 | `edit_draw_small` | `edit_draw_small.svg` | `edit_draw_small.svg` | 与铅笔工具统一 |
| 编辑器工具 | `flip_x` | `flip_x.svg` | `flip_x.svg` | 旧版水平双向箭头 |
| 编辑器工具 | `flip_y` | `flip_y.svg` | `flip_y.svg` | 旧版垂直双向箭头 |
| 编辑器工具 | `gridmode` | `gridmode.svg` | `gridmode.svg` | 旧版网格 |
| 编辑器工具 | `proportional_snap` | `proportional_snap.svg` | `proportional_snap.svg` | 同宽标尺用两种刻度密度表示缩放时细分吸附 |
| 编辑器工具 | `cut_overlaps` | `cut_overlaps.svg` | `cut_overlaps.svg` | 旧版片段 + 裁切线 |
| 文本格式 | `text_block` | `text_block.svg` | `text_block.svg` | 四行等宽 |
| 文本格式 | `text_bold` | `text_bold.svg` | `text_bold.svg` | 统一字重的无衬线粗体 B |
| 文本格式 | `text_italic` | `text_italic.svg` | `text_italic.svg` | 统一字重的斜体 I，轻圆角 |
| 文本格式 | `text_under` | `text_under.svg` | `text_under.svg` | 统一字重的 U + 圆角下划线 |
| 文本格式 | `text_left` | `text_left.svg` | `text_left.svg` | 左对齐 |
| 文本格式 | `text_center` | `text_center.svg` | `text_center.svg` | 居中 |
| 文本格式 | `text_right` | `text_right.svg` | `text_right.svg` | 右对齐 |
| Arp | `arp_up` | `arp_up.svg` | `arp_up.svg` | 轻圆角等腰直角三角形，向上 |
| Arp | `arp_down` | `arp_down.svg` | `arp_down.svg` | 同款等腰直角三角形，向下 |
| Arp | `arp_up_and_down` | `arp_up_and_down.svg` | `arp_up_and_down.svg` | 同款两个等腰直角三角形，间隔 4px |
| Arp | `arp_free` | `arp_free.svg` | `arp_free.svg` | 旧版自由音符条 |
| Arp | `arp_random` | `arp_random.svg` | `arp_random.svg` | 交叉箭头 |
| Arp | `arp_sort` | `arp_sort.svg` | `arp_sort.svg` | 旧版递增音符条 |
| Arp | `arp_sync` | `arp_sync.svg` | `arp_sync.svg` | 旧版同步音符条 |
| 窗口/动作 | `cancel` | `cancel.svg` | `cancel.svg` | 与关闭图标同款细圆角叉号，视觉重量与窗口按钮协调 |
| 窗口/动作 | `discard` | `discard.svg` | `discard.svg` | 与其他窗口动作图标等大的垃圾桶 |
| 窗口/动作 | `restore` | `restore.svg` | `restore.svg` | 同尺寸的叠放窗口 |
| 窗口/动作 | `maximize` | `maximize.svg` | `maximize.svg` | 保留右上与左下三角，调整面积以协调窗口按钮量感 |
| 窗口/动作 | `detach` | `detach.svg` | `detach.svg` | 缩小三角与底线，协调窗口按钮量感 |
| 窗口/动作 | `stay_on_top` | — | `stay_on_top.svg` | 新增：45° 实心图钉（圆角钉帽 + 2.5px 针尖），表示窗口置顶 |
| 自动滚动/循环 | `autoscroll_on` | `autoscroll_on.svg` | `autoscroll_on.svg` | 统一向右箭头 |
| 自动滚动/循环 | `autoscroll_off` | `autoscroll_off.svg` | `autoscroll_off.svg` | 统一向右箭头 + 斜线 |
| 自动滚动/循环 | `autoscroll_continuous_on` | `autoscroll_continuous_on.svg` | `autoscroll_continuous_on.svg` | 统一向右箭头 + 中间导轨 |
| 自动滚动/循环 | `autoscroll_stepped_on` | `autoscroll_stepped_on.svg` | `autoscroll_stepped_on.svg` | 统一向右箭头 + 两边导轨 |
| 自动滚动/循环 | `back_to_start` | `back_to_start.svg` | `back_to_start.svg` | 双左三角 |
| 自动滚动/循环 | `back_to_zero` | `back_to_zero.svg` | `back_to_zero.svg` | 竖线 + 双左三角 |
| 自动滚动/循环 | `loop_points_on` | `loop_points_on.svg` | `loop_points_on.svg` | 旧版闭合感更强的回环箭头 |
| 自动滚动/循环 | `loop_points_off` | `loop_points_off.svg` | `loop_points_off.svg` | 同一回环轮廓 + 斜线 |
| 侧栏与状态 | `star` | `star.svg` | `star.svg` | 收藏 |
| 侧栏与状态 | `home` | `home.svg` | `home.svg` | 统一文件夹 + 房子孔 |
| 侧栏与状态 | `plugins` | `plugins.svg` | `plugins.svg` | 圆角面板 + 波形与三个控制孔 |
| 侧栏与状态 | `help` | `help.svg` | `help.svg` | 问号 |
| 侧栏与状态 | `recover` | `recover.svg` | `recover.svg` | 文件 + 回转箭头，用于恢复项目 |
| 侧栏与状态 | `gear` | `gear.svg` | `gear.svg` | 缩小齿轮并放大中心孔以统一量感；代码设置并 tint |
| 侧栏与状态 | `speaker` | `speaker.svg` | `speaker.svg` | 代码设置并 tint |
| 侧栏与状态 | `speaker_slash` | `speaker_slash.svg` | `speaker_slash.svg` | mute checked；CrossoverEQ 仍走 QSS |
| 侧栏与状态 | `headphones` | `headphones.svg` | `headphones.svg` | 扩大耳罩，与轨道操作按钮统一量感；代码设置并 tint |
| 设置页 | `setup_general` | `setup_general.svg` | `setup_general.svg` | 沿用旧版轮廓，统一单色 SVG |
| 设置页 | `setup_audio` | `setup_audio.svg` | `setup_audio.svg` | 扬声器 |
| 设置页 | `setup_midi` | `setup_midi.svg` | `setup_midi.svg` | 沿用旧版轮廓，统一单色 SVG |
| 设置页 | `setup_directories` | `setup_directories.svg` | `setup_directories.svg` | 统一文件夹 + 箭头孔 |
| 设置页 | `setup_performance` | `setup_performance.svg` | `setup_performance.svg` | 仪表指针从圆心起 |
| 乐器页签 | `plugin_tab` | `plugin_tab.svg` | `plugin_tab.svg` | 插头 |
| 乐器页签 | `env_lfo_tab` | `env_lfo_tab.svg` | `env_lfo_tab.svg` | 包络 |
| 乐器页签 | `func_tab` | `func_tab.svg` | `func_tab.svg` | 沿用旧版轮廓，统一单色 SVG |
| 乐器页签 | `fx_tab` | `fx_tab.svg` | `fx_tab.svg` | FX 字样 |
| 乐器页签 | `midi_tab` | `midi_tab.svg` | `midi_tab.svg` | 与钢琴图标共用等宽上端键型 |
| 乐器页签 | `tuning_tab` | `tuning_tab.svg` | `tuning_tab.svg` | 音叉 |
| 混音/控制器 | `mixer` | `mixer.svg` | `mixer.svg` | 三推子 |
| 混音/控制器 | `new_channel` | `new_channel.svg` | `new_channel.svg` | 通道条 + 加号 |
| 混音/控制器 | `muted` | `muted.svg` | `muted.svg` | 扬声器 + 叉 |
| 混音/控制器 | `controller` | `controller.svg` | `controller.svg` | 旋钮 |
| 状态 | `info` | `info.svg` | `info.svg` | i |
| 状态 | `error` | `error.svg` | `error.svg` | 三角感叹号 |

## 已删除

| 图标 | 旧 | 新 | 备注 |
| --- | --- | --- | --- |
| `note_eight` | `note_eight.svg` | — | 未引用；与 `note_eighth` 重复 |

## 滚动条箭头

| 图标 | 旧 | 新 | 备注 |
| --- | --- | --- | --- |
| `sbarrow_up` | `sbarrow_up.svg` | `sbarrow_up.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_down` | `sbarrow_down.svg` | `sbarrow_down.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_left` | `sbarrow_left.svg` | `sbarrow_left.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_right` | `sbarrow_right.svg` | `sbarrow_right.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_up_d` | `sbarrow_up_d.svg` | `sbarrow_up_d.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_down_d` | `sbarrow_down_d.svg` | `sbarrow_down_d.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_left_d` | `sbarrow_left_d.svg` | `sbarrow_left_d.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| `sbarrow_right_d` | `sbarrow_right_d.svg` | `sbarrow_right_d.svg` | 启用 0.6 / 禁用 0.35 白；仍为静态 QSS |
| 状态/帮助 | `dont_know` | `dont_know.svg` | `dont_know.svg` | 圆形问号，用于自定义节拍同步 |
| 状态/帮助 | `hint` | `hint.svg` | `hint.svg` | 灯泡 + 光线 |
| 状态/帮助 | `ignore` | `ignore.svg` | `ignore.svg` | 圆圈 + 斜杠 |
| 状态/帮助 | `uhoh` | `uhoh.svg` | `uhoh.svg` | 同款圆形问号，用于 LADSPA 未知分类 |
| 状态/帮助 | `whatsthis` | `whatsthis.svg` | `whatsthis.svg` | 指针 + 问号 |
| 文件/窗口 | `unknown_file` | `unknown_file.svg` | `unknown_file.svg` | 统一纸张 + 问号 |
| 文件/窗口 | `unavailable_sound` | `unavailable_sound.svg` | `unavailable_sound.svg` | 扬声器 + X |
| 文件/窗口 | `factory_files` | `factory_files.svg` | `factory_files.svg` | 统一纸张 + 齿轮 |
| 文件/窗口 | `folder_opened` | `folder_opened.svg` | `folder_opened.svg` | 旧版双层结构，使用统一标签、圆角和倾斜前盖 |
| 文件/窗口 | `fullscreen` | `fullscreen.svg` | `fullscreen.svg` | 四角框 |
| 文件/窗口 | `project_new_from_template` | `project_new_from_template.svg` | `project_new_from_template.svg` | 同一纸张和加号 + 模板布局标记 |
| 文件/窗口 | `project_notes` | `project_notes.svg` | `project_notes.svg` | 统一纸张 + 三行文本 |
| 文件/窗口 | `project_saveas` | `project_saveas.svg` | `project_saveas.svg` | 软盘 |
| 文件/窗口 | `exit` | `exit.svg` | `exit.svg` | 门框与外指箭头，用于退出 LMMS |
| 播放/混音 | `keep_stop_position` | `keep_stop_position.svg` | `keep_stop_position.svg` | 播放头 + 停止块 |
| 播放/混音 | `master_pitch` | `master_pitch.svg` | `master_pitch.svg` | 音符为主体，右侧细窄上下箭头，表示全局半音移调 |
| 播放/混音 | `max_length` | `max_length.svg` | `max_length.svg` | 圆角长度条，右端标记 |
| 播放/混音 | `min_length` | `min_length.svg` | `min_length.svg` | 同款圆角长度条，左端标记 |
| 播放/混音 | `microtuner` | `microtuner.svg` | `microtuner.svg` | 简化为长柄音叉 |
| 播放/混音 | `piano` | `piano.svg` | `piano.svg` | 黑白键上端等宽 |
| 编辑器/缩放 | `songeditor` | `songeditor.svg` | `songeditor.svg` | 恢复旧版三列布局，中列用镂空区别 |
| 编辑器/缩放 | `song_editor_snap` | `song_editor_snap.svg` | `song_editor_snap.svg` | 与量化共用的圆角磁铁 |
| 编辑器/缩放 | `song_editor_zoom` | `song_editor_zoom.svg` | `song_editor_zoom.svg` | 放大镜 + 行 |
| 编辑器/缩放 | `zoom_x` | `zoom_x.svg` | `zoom_x.svg` | 放大镜 + 横箭头 |
| 编辑器/缩放 | `zoom_y` | `zoom_y.svg` | `zoom_y.svg` | 放大镜 + 竖箭头 |
| 编辑器/缩放 | `analysis` | `analysis.svg` | `analysis.svg` | 沿用旧版轮廓，统一单色 SVG |
| 动作/工具 | `apply` | `apply.svg` | `apply.svg` | 对勾 |
| 动作/工具 | `apply-selected` | `apply-selected.svg` | `apply-selected.svg` | 虚线框 + 对勾 |
| 动作/工具 | `colorize` | `colorize.svg` | `colorize.svg` | 调色板 |
| 动作/工具 | `chord` | `chord.svg` | `chord.svg` | 沿用旧版轮廓，统一单色 SVG |
| 动作/工具 | `scale` | `scale.svg` | `scale.svg` | 沿用旧版轮廓，统一单色 SVG |
| 动作/工具 | `computer` | `computer.svg` | `computer.svg` | 显示器 |
| 自动化/幽灵音符 | `automation` | `automation.svg` | `automation.svg` | 沿用旧版轮廓，统一单色 SVG |
| 自动化/幽灵音符 | `ghost_note` | `ghost_note.svg` | `ghost_note.svg` | 旧版音符眼睛 + 轻圆角下沿 |
| 自动化/幽灵音符 | `automation_ghost_note` | `automation_ghost_note.svg` | `automation_ghost_note.svg` | 同款幽灵 + 阶梯形自动化切口 |
| 自动化/幽灵音符 | `clear_ghost_note` | `clear_ghost_note.svg` | `clear_ghost_note.svg` | 同款幽灵 + 双叉 |
| 自动化工具 | `clear_notes_out_of_bounds` | `clear_notes_out_of_bounds.svg` | `clear_notes_out_of_bounds.svg` | 沿用旧版轮廓，统一单色 SVG |
| 自动化工具 | `edit_draw_outvalue` | `edit_draw_outvalue.svg` | `edit_draw_outvalue.svg` | 同一时刻的空心输入点和实心输出点，突出右侧出线 |
| 自动化工具 | `progression_discrete` | `progression_discrete.svg` | `progression_discrete.svg` | 沿用旧版轮廓，统一单色 SVG |
| 自动化工具 | `progression_cubic_hermite` | `progression_cubic_hermite.svg` | `progression_cubic_hermite.svg` | 沿用旧版轮廓，统一单色 SVG |
| 编辑器工具 | `auto_resize` | `auto_resize.svg` | `auto_resize.svg` | 沿用旧版轮廓，统一单色 SVG |
| 编辑器工具 | `auto_resize_disable` | `auto_resize_disable.svg` | `auto_resize_disable.svg` | 沿用旧版轮廓，统一单色 SVG |
| 编辑器工具 | `fill` | `fill.svg` | `fill.svg` | 倾倒油漆桶，桶身和漆流加小圆角 |
| 编辑器工具 | `glue` | `glue.svg` | `glue.svg` | 沿用旧版轮廓，统一单色 SVG |
| 编辑器工具 | `tool` | `tool.svg` | `tool.svg` | 开口扳手 + 柄端圆孔 |
| 小节/片段 | `insert_bar` | `insert_bar.svg` | `insert_bar.svg` | 小圆角双分栏 + 加号 |
| 小节/片段 | `remove_bar` | `remove_bar.svg` | `remove_bar.svg` | 同款双分栏 + 减号 |
| 小节/片段 | `clone_pattern_track_clip` | `clone_pattern_track_clip.svg` | `clone_pattern_track_clip.svg` | 沿用旧版轮廓，统一单色 SVG |
| 小节/片段 | `midi_cc_rack` | `midi_cc_rack.svg` | `midi_cc_rack.svg` | 五针 MIDI 插座 |
| 小节/片段 | `pattern_track_btn` | `pattern_track_btn.svg` | `pattern_track_btn.svg` | 沿用旧版轮廓，统一单色 SVG |
| 步进/录音 | `step_btn_add` | `step_btn_add.svg` | `step_btn_add.svg` | 沿用旧版轮廓，统一单色 SVG |
| 步进/录音 | `step_btn_remove` | `step_btn_remove.svg` | `step_btn_remove.svg` | 沿用旧版轮廓，统一单色 SVG |
| 步进/录音 | `step_btn_duplicate` | `step_btn_duplicate.svg` | `step_btn_duplicate.svg` | 沿用旧版轮廓，统一单色 SVG |
| 步进/录音 | `record_accompany` | `record_accompany.svg` | `record_accompany.svg` | 红色录制圆环内嵌居中的红色播放三角 |
| 步进/录音 | `record_step_off` | `record_step_off.svg` | `record_step_off.svg` | 旧版 S 录音状态；单色 |
| 步进/录音 | `record_step_on` | `record_step_on.svg` | `record_step_on.svg` | 旧版 S 录音状态；语义红 |
| 波形按钮 | `sin_wave_active` | `sin_wave_active.svg` | `sin_wave_active.svg` | 正弦，2.5px 描边 + 选中短线 |
| 波形按钮 | `sin_wave_inactive` | `sin_wave_inactive.svg` | `sin_wave_inactive.svg` | 正弦，同款 2.5px 描边 |
| 波形按钮 | `triangle_wave_active` | `triangle_wave_active.svg` | `triangle_wave_active.svg` | 三角，2.5px 描边 + 选中短线 |
| 波形按钮 | `triangle_wave_inactive` | `triangle_wave_inactive.svg` | `triangle_wave_inactive.svg` | 三角，同款 2.5px 描边 |
| 波形按钮 | `saw_wave_active` | `saw_wave_active.svg` | `saw_wave_active.svg` | 锯齿，2.5px 描边 + 选中短线 |
| 波形按钮 | `saw_wave_inactive` | `saw_wave_inactive.svg` | `saw_wave_inactive.svg` | 锯齿，同款 2.5px 描边 |
| 波形按钮 | `square_wave_active` | `square_wave_active.svg` | `square_wave_active.svg` | 单个直角跳变，2.5px 描边 + 选中短线 |
| 波形按钮 | `square_wave_inactive` | `square_wave_inactive.svg` | `square_wave_inactive.svg` | 单个直角跳变，同款 2.5px 描边 |
| 波形按钮 | `moog_saw_wave_active` | `moog_saw_wave_active.svg` | `moog_saw_wave_active.svg` | Moog 锯齿，2.5px 描边 + 选中短线 |
| 波形按钮 | `moog_saw_wave_inactive` | `moog_saw_wave_inactive.svg` | `moog_saw_wave_inactive.svg` | Moog 锯齿，同款 2.5px 描边 |
| 波形按钮 | `round_square_wave_active` | `round_square_wave_active.svg` | `round_square_wave_active.svg` | 圆弧上升、陡降、低位平台，2.5px 描边 + 选中短线 |
| 波形按钮 | `round_square_wave_inactive` | `round_square_wave_inactive.svg` | `round_square_wave_inactive.svg` | 圆弧上升、陡降、低位平台，同款 2.5px 描边 |
| 波形按钮 | `random_wave_active` | `random_wave_active.svg` | `random_wave_active.svg` | 随机阶梯，2.5px 描边 + 选中短线 |
| 波形按钮 | `random_wave_inactive` | `random_wave_inactive.svg` | `random_wave_inactive.svg` | 随机阶梯，同款 2.5px 描边 |
| 波形按钮 | `white_noise_wave_active` | `white_noise_wave_active.svg` | `white_noise_wave_active.svg` | 不规则噪声，2.5px 描边 + 选中短线 |
| 波形按钮 | `white_noise_wave_inactive` | `white_noise_wave_inactive.svg` | `white_noise_wave_inactive.svg` | 不规则噪声，同款 2.5px 描边 |
| 波形按钮 | `exp_wave_active` | `exp_wave_active.svg` | `exp_wave_active.svg` | 指数，2.5px 描边 + 选中短线 |
| 波形按钮 | `exp_wave_inactive` | `exp_wave_inactive.svg` | `exp_wave_inactive.svg` | 指数，同款 2.5px 描边 |
| 波形按钮 | `usr_wave_active` | `usr_wave_active.svg` | `usr_wave_active.svg` | 用户波形 + 加号，2.5px 描边 + 选中短线 |
| 波形按钮 | `usr_wave_inactive` | `usr_wave_inactive.svg` | `usr_wave_inactive.svg` | 用户波形 + 加号，同款 2.5px 描边 |
| 滤波器 | `filter_lp` | `filter_lp.svg` | `filter_lp.svg` | 沿用旧版轮廓，统一单色 SVG |
| 滤波器 | `filter_hp` | `filter_hp.svg` | `filter_hp.svg` | 沿用旧版轮廓，统一单色 SVG |
| 滤波器 | `filter_bp` | `filter_bp.svg` | `filter_bp.svg` | 沿用旧版轮廓，统一单色 SVG |
| 滤波器 | `filter_notch` | `filter_notch.svg` | `filter_notch.svg` | 沿用旧版轮廓，统一单色 SVG |
| 滤波器 | `filter_ap` | `filter_ap.svg` | `filter_ap.svg` | 全通响应 |
| 滤波器 | `filter_2lp` | `filter_2lp.svg` | `filter_2lp.svg` | 旧版 2× 低通轮廓 |
| 插件/端口 | `ports` | `ports.svg` | `ports.svg` | 沿用旧版轮廓，统一单色 SVG |
