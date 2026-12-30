# CLAP

仅支持 Linux，默认启用 `WANT_CLAP`，仓库自带 CLAP 1.2.2 头文件。确认插件目录中有 `lmms-clap-scanner` 和 `lmms-clap-host`。缺少扫描器会跳过发现，缺少宿主会导致隔离加载失败。

1. 将插件包放到 `~/.clap`、`/usr/lib/clap`、`/usr/local/lib/clap` 或 `CLAP_PATH` 指定的目录。多个路径用冒号分隔。
2. 在扫描管理器重新扫描，从乐器浏览器或效果器列表添加插件。缓存位于 `~/.cache/lmms/plugin-scan-clap.json`。
3. 单击 **Show GUI**，调节插件旋钮，检查 LMMS 面板的参数值。保存并重开工程，核对音色和路由。

## 限制与诊断

- 编辑器使用 X11 或 XWayland。只提供浮窗的插件自行管理焦点。窗口黑屏时检查 `timer-support` 和 `posix-fd-support` 回调。
- `.clapstate` 是 LMMS 保存插件标识和状态的文件，目前不支持 CLAP 预设发现和加载扩展。参数面板未使用模块路径分组。
- 乐器可发送多路音频到混音器。效果器可选侧链接收总线和一路辅助输出，增益为 0 至 4 倍。暂不支持 MIDI 输出和逐端口映射。
- `LMMS_CLAP_HOST` 指定宿主路径，`LMMS_CLAP_REMOTE_RESTART=0` 关闭自动重启。其他设置见[兼容性说明](../COMPATIBILITY.md)。

在仓库根目录运行以下测试，分别检查扫描、进程内处理与隔离处理。真实插件验收见[待办](../ROADMAP.md)。

```bash
ctest --test-dir build-release/tests -R Clap --output-on-failure
```
