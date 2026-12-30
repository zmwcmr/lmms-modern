# VST2 与 Wine

在“编辑 → 设置 → 路径”指定 VST 目录。Linux 还会搜索 `VST_PATH`、`VST2_PATH`、`~/.vst`、`~/.local/lib/vst` 和系统库的 `vst` 目录。Windows 还会搜索 `C:/Program Files/Steinberg/VstPlugins`。

首次扫描逐个加载插件，之后按修改时间和大小更新 `~/.cache/lmms/vst-list.json`。无效条目标为 `invalid` 并隐藏。可在乐器浏览器或添加效果器对话框重新扫描。

## 宿主与窗口

- Linux 原生 64 位插件使用 `lmms-vst2-host`，编辑器始终是独立 X11 窗口。Wayland 下需要 XWayland。
- Linux 上的 Windows DLL 需要 Wine 和位数匹配的 `32/lmms-vst2-host-wine32` 或 `lmms-vst2-host-wine64`。Windows 使用 `lmms-vst2-host.exe`，32 位版本位于 `32/`。
- Wine 窗口模式在“设置 → 性能 → 插件”中选择。默认独立窗口，`qt` 嵌入要求 xcb，`xembed` 另需 Qt 5。禁用编辑器后仍可用通用参数面板。

插件通过 `effEditGetRect` 报告像素尺寸，高分屏上可能偏小。保存工程时优先保存 `effGetChunk` 返回的状态块，否则保存当前音色编号和各参数值。效果器对话框可读写 `.fxp` 和 `.fxb`。

输出和故障恢复见[兼容性说明](../COMPATIBILITY.md)。
