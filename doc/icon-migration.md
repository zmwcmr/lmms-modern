# 图标迁移对照

> 旧素材取 `data/themes/legacy/`，新素材取 `data/themes/default/`。
> 每次改动图标后，在表中追加或更新一行；只记文件名和一句备注，逐行不嵌图，统一用下面的对照图。
> 规范见 [`ui-spec.md`](ui-spec.md)。
>
> 当前覆盖：207 个图标、8 个滚动条箭头、1 个删除（`note_eight`）。最后更新：2026-11-28。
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
| 传输与常用 | `close` | `close.svg` | `close.svg` |  |
| 传输与常用 | `edit_undo` | `edit_undo.svg` | `edit_undo.svg` |  |
| 传输与常用 | `edit_redo` | `edit_redo.svg` | `edit_redo.svg` |  |
| 传输与常用 | `project_save` | `project_save.svg` | `project_save.svg` | U 形托盘 + 箭头 |
| 传输与常用 | `project_open` | `project_open.svg` | `project_open.svg` | 文档孔 + 前翻盖 |
| 文件与浏览 | `folder` | `folder.svg` | `folder.svg` | 单色剪影 |
| 文件与浏览 | `project_file` | `project_file.svg` | `project_file.svg` | 播放三角孔 |
| 文件与浏览 | `sample_file` | `sample_file.svg` | `sample_file.svg` | 波形孔 |
| 文件与浏览 | `project_new` | `project_new.svg` | `project_new.svg` | 加号孔 |
| 文件与浏览 | `project_export` | `project_export.svg` | `project_export.svg` | 托盘 + 向上箭头 |
| 文件与浏览 | `project_import` | `project_import.svg` | `project_import.svg` | 托盘 + 向下箭头 |
| 文件与浏览 | `zoom` | `zoom.svg` | `zoom.svg` | 搜索/缩放 |
| 文件与浏览 | `file` | `file.svg` | `file.svg` | 单色页面 |
| 文件与浏览 | `midi_file` | `midi_file.svg` | `midi_file.svg` | 音符孔 |
| 文件与浏览 | `preset_file` | `preset_file.svg` | `preset_file.svg` | 书签孔 |
| 文件与浏览 | `soundfont_file` | `soundfont_file.svg` | `soundfont_file.svg` | 扬声器孔 |
| 文件与浏览 | `vst_plugin_file` | `vst_plugin_file.svg` | `vst_plugin_file.svg` | 插头孔 |
| 文件与浏览 | `project_open_recent` | `project_open_recent.svg` | `project_open_recent.svg` | 列表孔 |
| 文件与浏览 | `folder_locked` | `folder_locked.svg` | `folder_locked.svg` | 文件夹 + 锁 |
| 轨道与编辑器 | `instrument_track` | `instrument_track.svg` | `instrument_track.svg` | 键盘 |
| 轨道与编辑器 | `sample_track` | `sample_track.svg` | `sample_track.svg` | 波形 |
| 轨道与编辑器 | `pattern_track` | `pattern_track.svg` | `pattern_track.svg` | 步进网格 |
| 轨道与编辑器 | `automation_track` | `automation_track.svg` | `automation_track.svg` | 折线 + 节点 |
| 轨道与编辑器 | `master_volume` | `master_volume.svg` | `master_volume.svg` | 推子 |
| 轨道与编辑器 | `metronome` | `metronome.svg` | `metronome.svg` | 底部中心轴，无配重 |
| 轨道与编辑器 | `clock` | `clock.svg` | `clock.svg` | 时钟 |
| 轨道与编辑器 | `tempo_sync` | `tempo_sync.svg` | `tempo_sync.svg` | 时钟 alias |
| 轨道与编辑器 | `reload` | `reload.svg` | `reload.svg` | 环形箭头 |
| 轨道与编辑器 | `edit_draw` | `edit_draw.svg` | `edit_draw.svg` | 铅笔 |
| 轨道与编辑器 | `edit_erase` | `edit_erase.svg` | `edit_erase.svg` | 橡皮 |
| 轨道与编辑器 | `edit_select` | `edit_select.svg` | `edit_select.svg` | 四角选框 |
| 轨道与编辑器 | `edit_cut` | `edit_cut.svg` | `edit_cut.svg` | 剪刀 |
| 轨道与编辑器 | `edit_copy` | `edit_copy.svg` | `edit_copy.svg` | 双页 |
| 轨道与编辑器 | `edit_paste` | `edit_paste.svg` | `edit_paste.svg` | 剪贴板 |
| 轨道与编辑器 | `quantize` | `quantize.svg` | `quantize.svg` | 磁铁 |
| 轨道与编辑器 | `progression_linear` | `progression_linear.svg` | `progression_linear.svg` | 直线 + 节点 |
| 轨道添加 | `add_automation` | `add_automation.svg` | `add_automation.svg` | 曲线 + 加号 |
| 轨道添加 | `add_folder` | `add_folder.svg` | `add_folder.svg` | 文件夹 + 加号 |
| 轨道添加 | `add_pattern_track` | `add_pattern_track.svg` | `add_pattern_track.svg` | 2×2 块 + 加号 |
| 轨道添加 | `add_sample_track` | `add_sample_track.svg` | `add_sample_track.svg` | 波形 + 加号 |
| 音符 | `note` | `note.svg` | `note.svg` | 双音符 |
| 音符 | `note_whole` | `note_whole.svg` | `note_whole.svg` | 全音符 |
| 音符 | `note_half` | `note_half.svg` | `note_half.svg` | 二分音符 |
| 音符 | `note_quarter` | `note_quarter.svg` | `note_quarter.svg` | 四分音符 |
| 音符 | `note_eighth` | `note_eighth.svg` | `note_eighth.svg` | 八分音符 |
| 音符 | `note_sixteenth` | `note_sixteenth.svg` | `note_sixteenth.svg` | 十六分音符 |
| 音符 | `note_thirtysecond` | `note_thirtysecond.svg` | `note_thirtysecond.svg` | 三十二分音符 |
| 音符 | `note_double_whole` | `note_double_whole.svg` | `note_double_whole.svg` | 双全音符 |
| 音符 | `note_none` | `note_none.svg` | `note_none.svg` | 无音符 |
| 音符 | `note_triplethalf` | `note_triplethalf.svg` | `note_triplethalf.svg` | 二分 + 三点 |
| 音符 | `note_tripletquarter` | `note_tripletquarter.svg` | `note_tripletquarter.svg` | 四分 + 三点 |
| 音符 | `note_tripleteighth` | `note_tripleteighth.svg` | `note_tripleteighth.svg` | 八分 + 三点 |
| 音符 | `note_tripletsixteenth` | `note_tripletsixteenth.svg` | `note_tripletsixteenth.svg` | 十六分 + 三点 |
| 音符 | `note_tripletthirtysecond` | `note_tripletthirtysecond.svg` | `note_tripletthirtysecond.svg` | 三十二分 + 三点 |
| 编辑器工具 | `edit_knife` | `edit_knife.svg` | `edit_knife.svg` | 刀片 |
| 编辑器工具 | `edit_merge` | `edit_merge.svg` | `edit_merge.svg` | 两条线合并 |
| 编辑器工具 | `edit_move` | `edit_move.svg` | `edit_move.svg` | 四向移动 |
| 编辑器工具 | `edit_rename` | `edit_rename.svg` | `edit_rename.svg` | I-beam |
| 编辑器工具 | `edit_unlink` | `edit_unlink.svg` | `edit_unlink.svg` | 链 + 斜线 |
| 编辑器工具 | `edit_tangent` | `edit_tangent.svg` | `edit_tangent.svg` | 曲线 + 切线 |
| 编辑器工具 | `edit_draw_small` | `edit_draw_small.svg` | `edit_draw_small.svg` | 笔尖 |
| 编辑器工具 | `flip_x` | `flip_x.svg` | `flip_x.svg` | 水平翻转 |
| 编辑器工具 | `flip_y` | `flip_y.svg` | `flip_y.svg` | 垂直翻转 |
| 编辑器工具 | `gridmode` | `gridmode.svg` | `gridmode.svg` | 3×3 网格 |
| 编辑器工具 | `proportional_snap` | `proportional_snap.svg` | `proportional_snap.svg` | 链环 |
| 编辑器工具 | `cut_overlaps` | `cut_overlaps.svg` | `cut_overlaps.svg` | 切开的条 |
| 文本格式 | `text_block` | `text_block.svg` | `text_block.svg` | 四行等宽 |
| 文本格式 | `text_bold` | `text_bold.svg` | `text_bold.svg` | 几何 B |
| 文本格式 | `text_italic` | `text_italic.svg` | `text_italic.svg` | 斜体 I |
| 文本格式 | `text_under` | `text_under.svg` | `text_under.svg` | U + 下划线 |
| 文本格式 | `text_left` | `text_left.svg` | `text_left.svg` | 左对齐 |
| 文本格式 | `text_center` | `text_center.svg` | `text_center.svg` | 居中 |
| 文本格式 | `text_right` | `text_right.svg` | `text_right.svg` | 右对齐 |
| Arp | `arp_up` | `arp_up.svg` | `arp_up.svg` | 上行节点 |
| Arp | `arp_down` | `arp_down.svg` | `arp_down.svg` | 下行节点 |
| Arp | `arp_up_and_down` | `arp_up_and_down.svg` | `arp_up_and_down.svg` | V 形节点 |
| Arp | `arp_free` | `arp_free.svg` | `arp_free.svg` | 自由波形 |
| Arp | `arp_random` | `arp_random.svg` | `arp_random.svg` | 交叉箭头 |
| Arp | `arp_sort` | `arp_sort.svg` | `arp_sort.svg` | 递增条 |
| Arp | `arp_sync` | `arp_sync.svg` | `arp_sync.svg` | 双向环 |
| 窗口/动作 | `cancel` | `cancel.svg` | `cancel.svg` | 圆 + X |
| 窗口/动作 | `discard` | `discard.svg` | `discard.svg` | 垃圾桶 |
| 窗口/动作 | `restore` | `restore.svg` | `restore.svg` | 双窗口 |
| 窗口/动作 | `maximize` | `maximize.svg` | `maximize.svg` | 方框 + 箭头 |
| 窗口/动作 | `detach` | `detach.svg` | `detach.svg` | 窗口 + 外箭头 |
| 自动滚动/循环 | `autoscroll_on` | `autoscroll_on.svg` | `autoscroll_on.svg` | 向右箭头 |
| 自动滚动/循环 | `autoscroll_off` | `autoscroll_off.svg` | `autoscroll_off.svg` | 箭头 + 斜线 |
| 自动滚动/循环 | `autoscroll_continuous_on` | `autoscroll_continuous_on.svg` | `autoscroll_continuous_on.svg` | 箭头 + 两侧导轨 |
| 自动滚动/循环 | `autoscroll_stepped_on` | `autoscroll_stepped_on.svg` | `autoscroll_stepped_on.svg` | 箭头 + 导轨/步进 |
| 自动滚动/循环 | `back_to_start` | `back_to_start.svg` | `back_to_start.svg` | 双左三角 |
| 自动滚动/循环 | `back_to_zero` | `back_to_zero.svg` | `back_to_zero.svg` | 竖线 + 双左三角 |
| 自动滚动/循环 | `loop_points_on` | `loop_points_on.svg` | `loop_points_on.svg` | 循环箭头 |
| 自动滚动/循环 | `loop_points_off` | `loop_points_off.svg` | `loop_points_off.svg` | 循环 + 斜线 |
| 侧栏与状态 | `star` | `star.svg` | `star.svg` | 收藏 |
| 侧栏与状态 | `home` | `home.svg` | `home.svg` | 房子 |
| 侧栏与状态 | `plugins` | `plugins.svg` | `plugins.svg` | 插头 |
| 侧栏与状态 | `help` | `help.svg` | `help.svg` | 问号 |
| 侧栏与状态 | `recover` | `recover.svg` | `recover.svg` | 盾牌 + 勾 |
| 侧栏与状态 | `gear` | `gear.svg` | `gear.svg` | 代码设置并 tint |
| 侧栏与状态 | `speaker` | `speaker.svg` | `speaker.svg` | 代码设置并 tint |
| 侧栏与状态 | `speaker_slash` | `speaker_slash.svg` | `speaker_slash.svg` | mute checked；CrossoverEQ 仍走 QSS |
| 侧栏与状态 | `headphones` | `headphones.svg` | `headphones.svg` | 代码设置并 tint |
| 设置页 | `setup_general` | `setup_general.svg` | `setup_general.svg` | 滑杆 |
| 设置页 | `setup_audio` | `setup_audio.svg` | `setup_audio.svg` | 扬声器 |
| 设置页 | `setup_midi` | `setup_midi.svg` | `setup_midi.svg` | 5-pin DIN |
| 设置页 | `setup_directories` | `setup_directories.svg` | `setup_directories.svg` | 文件夹 + 箭头孔 |
| 设置页 | `setup_performance` | `setup_performance.svg` | `setup_performance.svg` | 仪表 |
| 乐器页签 | `plugin_tab` | `plugin_tab.svg` | `plugin_tab.svg` | 插头 |
| 乐器页签 | `env_lfo_tab` | `env_lfo_tab.svg` | `env_lfo_tab.svg` | 包络 |
| 乐器页签 | `func_tab` | `func_tab.svg` | `func_tab.svg` | 和弦柱 |
| 乐器页签 | `fx_tab` | `fx_tab.svg` | `fx_tab.svg` | 闪光 |
| 乐器页签 | `midi_tab` | `midi_tab.svg` | `midi_tab.svg` | 音符 |
| 乐器页签 | `tuning_tab` | `tuning_tab.svg` | `tuning_tab.svg` | 音叉 |
| 混音/控制器 | `mixer` | `mixer.svg` | `mixer.svg` | 三推子 |
| 混音/控制器 | `new_channel` | `new_channel.svg` | `new_channel.svg` | 通道条 + 加号 |
| 混音/控制器 | `muted` | `muted.svg` | `muted.svg` | 扬声器 + 斜线 |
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
| 状态/帮助 | `dont_know` | `dont_know.svg` | `dont_know.svg` | 虚线圆 + 问号 |
| 状态/帮助 | `hint` | `hint.svg` | `hint.svg` | 灯泡 + 光线 |
| 状态/帮助 | `ignore` | `ignore.svg` | `ignore.svg` | 圆 + 横杠 |
| 状态/帮助 | `uhoh` | `uhoh.svg` | `uhoh.svg` | 三角 + 问号 |
| 状态/帮助 | `whatsthis` | `whatsthis.svg` | `whatsthis.svg` | 指针 + 问号 |
| 文件/窗口 | `unknown_file` | `unknown_file.svg` | `unknown_file.svg` | 页面 + 问号 |
| 文件/窗口 | `unavailable_sound` | `unavailable_sound.svg` | `unavailable_sound.svg` | 扬声器 + X |
| 文件/窗口 | `factory_files` | `factory_files.svg` | `factory_files.svg` | 页面 + 齿轮 |
| 文件/窗口 | `folder_opened` | `folder_opened.svg` | `folder_opened.svg` | 打开的文件夹 |
| 文件/窗口 | `fullscreen` | `fullscreen.svg` | `fullscreen.svg` | 四角框 |
| 文件/窗口 | `project_new_from_template` | `project_new_from_template.svg` | `project_new_from_template.svg` | 页面 + 2×2 + 加号 |
| 文件/窗口 | `project_notes` | `project_notes.svg` | `project_notes.svg` | 页面 + 四行 |
| 文件/窗口 | `project_saveas` | `project_saveas.svg` | `project_saveas.svg` | 软盘 |
| 文件/窗口 | `exit` | `exit.svg` | `exit.svg` | 门 + 右箭头 |
| 播放/混音 | `keep_stop_position` | `keep_stop_position.svg` | `keep_stop_position.svg` | 播放头 + 停止块 |
| 播放/混音 | `master_pitch` | `master_pitch.svg` | `master_pitch.svg` | 竖向推子 |
| 播放/混音 | `max_length` | `max_length.svg` | `max_length.svg` | 横线 + 右端块 |
| 播放/混音 | `min_length` | `min_length.svg` | `min_length.svg` | 横线 + 左端块 |
| 播放/混音 | `microtuner` | `microtuner.svg` | `microtuner.svg` | 音叉 + 刻度 |
| 播放/混音 | `piano` | `piano.svg` | `piano.svg` | 钢琴键 |
| 编辑器/缩放 | `songeditor` | `songeditor.svg` | `songeditor.svg` | 时间线网格 |
| 编辑器/缩放 | `song_editor_snap` | `song_editor_snap.svg` | `song_editor_snap.svg` | 磁铁 |
| 编辑器/缩放 | `song_editor_zoom` | `song_editor_zoom.svg` | `song_editor_zoom.svg` | 放大镜 + 行 |
| 编辑器/缩放 | `zoom_x` | `zoom_x.svg` | `zoom_x.svg` | 放大镜 + 横箭头 |
| 编辑器/缩放 | `zoom_y` | `zoom_y.svg` | `zoom_y.svg` | 放大镜 + 竖箭头 |
| 编辑器/缩放 | `analysis` | `analysis.svg` | `analysis.svg` | 窗口 + 波形 |
| 动作/工具 | `apply` | `apply.svg` | `apply.svg` | 对勾 |
| 动作/工具 | `apply-selected` | `apply-selected.svg` | `apply-selected.svg` | 虚线框 + 对勾 |
| 动作/工具 | `colorize` | `colorize.svg` | `colorize.svg` | 调色板 |
| 动作/工具 | `chord` | `chord.svg` | `chord.svg` | 三音和弦 |
| 动作/工具 | `scale` | `scale.svg` | `scale.svg` | 上行台阶 |
| 动作/工具 | `computer` | `computer.svg` | `computer.svg` | 显示器 |
| 自动化/幽灵音符 | `automation` | `automation.svg` | `automation.svg` | 框架 + 曲线 |
| 自动化/幽灵音符 | `ghost_note` | `ghost_note.svg` | `ghost_note.svg` | 幽灵 + 音符 |
| 自动化/幽灵音符 | `automation_ghost_note` | `automation_ghost_note.svg` | `automation_ghost_note.svg` | 幽灵 + 曲线 |
| 自动化/幽灵音符 | `clear_ghost_note` | `clear_ghost_note.svg` | `clear_ghost_note.svg` | 幽灵 + X |
| 自动化工具 | `clear_notes_out_of_bounds` | `clear_notes_out_of_bounds.svg` | `clear_notes_out_of_bounds.svg` | 虚线框 + 音符 + 斜线 |
| 自动化工具 | `edit_draw_outvalue` | `edit_draw_outvalue.svg` | `edit_draw_outvalue.svg` | 曲线 + 越界点 |
| 自动化工具 | `progression_discrete` | `progression_discrete.svg` | `progression_discrete.svg` | 阶梯 + 节点 |
| 自动化工具 | `progression_cubic_hermite` | `progression_cubic_hermite.svg` | `progression_cubic_hermite.svg` | S 曲线 + 节点 |
| 编辑器工具 | `auto_resize` | `auto_resize.svg` | `auto_resize.svg` | 框 + 虚线 + 箭头 |
| 编辑器工具 | `auto_resize_disable` | `auto_resize_disable.svg` | `auto_resize_disable.svg` | 框 + 虚线 + X |
| 编辑器工具 | `fill` | `fill.svg` | `fill.svg` | 油漆桶 + 滴 |
| 编辑器工具 | `glue` | `glue.svg` | `glue.svg` | 胶水瓶 + 滴 |
| 编辑器工具 | `tool` | `tool.svg` | `tool.svg` | 扳手 |
| 小节/片段 | `insert_bar` | `insert_bar.svg` | `insert_bar.svg` | 分栏 + 加号 |
| 小节/片段 | `remove_bar` | `remove_bar.svg` | `remove_bar.svg` | 分栏 + 减号 |
| 小节/片段 | `clone_pattern_track_clip` | `clone_pattern_track_clip.svg` | `clone_pattern_track_clip.svg` | 三层片段 |
| 小节/片段 | `midi_cc_rack` | `midi_cc_rack.svg` | `midi_cc_rack.svg` | 四旋钮机架 |
| 小节/片段 | `pattern_track_btn` | `pattern_track_btn.svg` | `pattern_track_btn.svg` | 框内网格 |
| 步进/录音 | `step_btn_add` | `step_btn_add.svg` | `step_btn_add.svg` | 步块 + 加号 |
| 步进/录音 | `step_btn_remove` | `step_btn_remove.svg` | `step_btn_remove.svg` | 步块 + 减号 |
| 步进/录音 | `step_btn_duplicate` | `step_btn_duplicate.svg` | `step_btn_duplicate.svg` | 双层步块 |
| 步进/录音 | `record_accompany` | `record_accompany.svg` | `record_accompany.svg` | 播放 + 录音孔 |
| 步进/录音 | `record_step_off` | `record_step_off.svg` | `record_step_off.svg` | 空心录音 + 阶梯 |
| 步进/录音 | `record_step_on` | `record_step_on.svg` | `record_step_on.svg` | 实心录音 + 阶梯 |
| 波形按钮 | `sin_wave_active` | `sin_wave_active.svg` | `sin_wave_active.svg` | 正弦；粗线 |
| 波形按钮 | `sin_wave_inactive` | `sin_wave_inactive.svg` | `sin_wave_inactive.svg` | 正弦；细线 |
| 波形按钮 | `triangle_wave_active` | `triangle_wave_active.svg` | `triangle_wave_active.svg` | 三角；粗线 |
| 波形按钮 | `triangle_wave_inactive` | `triangle_wave_inactive.svg` | `triangle_wave_inactive.svg` | 三角；细线 |
| 波形按钮 | `saw_wave_active` | `saw_wave_active.svg` | `saw_wave_active.svg` | 锯齿；粗线 |
| 波形按钮 | `saw_wave_inactive` | `saw_wave_inactive.svg` | `saw_wave_inactive.svg` | 锯齿；细线 |
| 波形按钮 | `square_wave_active` | `square_wave_active.svg` | `square_wave_active.svg` | 方波；粗线 |
| 波形按钮 | `square_wave_inactive` | `square_wave_inactive.svg` | `square_wave_inactive.svg` | 方波；细线 |
| 波形按钮 | `moog_saw_wave_active` | `moog_saw_wave_active.svg` | `moog_saw_wave_active.svg` | Moog 锯齿；粗线 |
| 波形按钮 | `moog_saw_wave_inactive` | `moog_saw_wave_inactive.svg` | `moog_saw_wave_inactive.svg` | Moog 锯齿；细线 |
| 波形按钮 | `round_square_wave_active` | `round_square_wave_active.svg` | `round_square_wave_active.svg` | 圆角方波；粗线 |
| 波形按钮 | `round_square_wave_inactive` | `round_square_wave_inactive.svg` | `round_square_wave_inactive.svg` | 圆角方波；细线 |
| 波形按钮 | `random_wave_active` | `random_wave_active.svg` | `random_wave_active.svg` | 随机；粗线 |
| 波形按钮 | `random_wave_inactive` | `random_wave_inactive.svg` | `random_wave_inactive.svg` | 随机；细线 |
| 波形按钮 | `white_noise_wave_active` | `white_noise_wave_active.svg` | `white_noise_wave_active.svg` | 白噪声；粗线 |
| 波形按钮 | `white_noise_wave_inactive` | `white_noise_wave_inactive.svg` | `white_noise_wave_inactive.svg` | 白噪声；细线 |
| 波形按钮 | `exp_wave_active` | `exp_wave_active.svg` | `exp_wave_active.svg` | 指数；粗线 |
| 波形按钮 | `exp_wave_inactive` | `exp_wave_inactive.svg` | `exp_wave_inactive.svg` | 指数；细线 |
| 波形按钮 | `usr_wave_active` | `usr_wave_active.svg` | `usr_wave_active.svg` | 用户波形 + 加号；粗线 |
| 波形按钮 | `usr_wave_inactive` | `usr_wave_inactive.svg` | `usr_wave_inactive.svg` | 用户波形 + 加号；细线 |
| 滤波器 | `filter_lp` | `filter_lp.svg` | `filter_lp.svg` | 低通响应 |
| 滤波器 | `filter_hp` | `filter_hp.svg` | `filter_hp.svg` | 高通响应 |
| 滤波器 | `filter_bp` | `filter_bp.svg` | `filter_bp.svg` | 带通响应 |
| 滤波器 | `filter_notch` | `filter_notch.svg` | `filter_notch.svg` | 陷波响应 |
| 滤波器 | `filter_ap` | `filter_ap.svg` | `filter_ap.svg` | 全通响应 |
| 滤波器 | `filter_2lp` | `filter_2lp.svg` | `filter_2lp.svg` | 双低通响应 |
| 插件/端口 | `ports` | `ports.svg` | `ports.svg` | 插头 + 环 |
