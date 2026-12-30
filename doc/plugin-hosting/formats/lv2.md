# LV2 编辑器

在乐器面板单击 **Show GUI**。效果器需先在混音器效果链中启用，再打开 **Controls**。只有支持 `ui:X11UI` 的插件才显示该按钮。仅提供 GTK 或 Qt 5 界面的插件可用通用控件。

在“编辑 → 设置 → 性能 → 插件”选择独立窗口或禁用原生界面。Wayland 下需要 XWayland。编辑器与音频处理[共用进程](../design/history.md)，默认由 `lmms-lv2-host` 承载。

| 环境变量 | 用途 |
|---|---|
| `LMMS_LV2_HOST` | 指定宿主程序路径 |
| `LMMS_DISABLE_LV2_UI=1` | 禁用所有 LV2 原生界面 |
| `LMMS_LV2_UI_SCALE=1.5` | 将界面缩放设为 150% |

## 常见问题

- **窗口黑屏**　Flatpak 插件包链接到 `~/.lv2` 后仍可能缺少皮肤或音色库。按插件日志核对资源目录。Surge XT 会查找 `~/.local/share/surge` 和 `/usr/share/surge`。
- **参数变化稍晚**　控制端口在下一次 `run()` 开始时生效。MIDI 和播放位置事件保留块内帧偏移。Atom 队列使用互斥锁，实时处理仍可能受阻。

更多限制见[兼容性说明](../COMPATIBILITY.md)。
