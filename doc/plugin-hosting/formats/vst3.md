# VST3

[构建](../../../INSTALL.txt)默认启用 `WANT_VST3`，使用内置 [Travesty 接口](../../../plugins/Vst3Base/travesty/README.lmms.md)。Linux 不支持 32 位 VST3。Windows 和 macOS 使用主进程内的音频处理，暂无原生编辑器。

## 查找和使用

Linux 搜索 `VST3_PATH`、`~/.vst3` 及系统库的 `vst3` 目录。扫描器为每个插件包启动子进程，超时为 60 秒。结果缓存到 `~/.cache/lmms/vst3-list.json`。一个包内的多个类分别列出。可在乐器浏览器或添加效果器对话框重新扫描。

单击 **Show GUI** 打开编辑器。xcb 下嵌入 X11 子窗口，Wayland 下使用 XWayland 浮窗。工程分别保存组件和控制器状态，插件拒绝读取时可能无法完整恢复。

## 排查问题

启用 `BUILD_TESTING` 后，在构建目录的 `plugins/` 下运行。将示例路径和 `class_id` 换成扫描结果。

```bash
./lmms-vst3-scanner --list
./lmms-vst3-scanner --json /usr/lib/vst3/Foo.vst3
: "${class_id:?请先设置插件类标识}"
./vst3-host-test /usr/lib/vst3/Foo.vst3 "$class_id"
./vst3-remote-host-test /usr/lib/vst3/Foo.vst3 "$class_id"
```

最后一条加 `--crash` 可测试重启恢复。`LMMS_VST3_SCANNER` 和 `LMMS_VST3_HOST` 指定程序路径，`LMMS_VST3_REMOTE_RESTART=0` 禁用自动重启。进程模式和总线限制见[兼容性说明](../COMPATIBILITY.md)。
