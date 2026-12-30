# 界面待办与验收

界面改动在 `feature/ui-ux-improvements` 开发，合入 `develop`。控件行为、颜色和尺寸见[设计规范](ui-spec.md)。

## 待办

- **UI-5 可读性**　检查“关于”、工程备注和侧栏中链接、正文、禁用项和选中项的对比度。核对小图标和固定尺寸插件面板有无裁切。
- **UI-5 键盘与动画**　在插件窗口、乐器轨和采样轨窗口、混音器、工程备注及微调器中检查焦点顺序和读屏名称。在 165 Hz Wayland 桌面检查侧栏和按钮动画，关闭动画后操作应立即生效。
- **UI-6 关闭按钮**　[按钮检查脚本](../buildtools/button-audit.py)仍报告 `#mainWindowCloseButton:hover`。核对主窗口关闭按钮的悬停效果，再决定是否与子窗口共用规则。
- **翻译**　为 `ControllerRackView` 的 `%n connection(s)` 补齐 Qt 复数形式。`en.ts` 由 Transifex 同步。

## 验收

按[测试指南](../tests/README)运行离屏和 X11 测试。使用默认主题，在 100%、125%、150%、200% 缩放下切换中文、英文和德文，分别检查正常宽度和窄窗口。文字和图标应完整，焦点可见，键盘可完成主要操作。原生 Wayland 使用[桌面缩放](wayland-ui-testing.md)。

检查新增的固定尺寸、硬编码字号和可翻译文本中的快捷键。以下图标名换成本次修改的文件，录音红等状态色按规范单独核对。

```bash
python3 tests/run.py regression --build build-ui
python3 buildtools/icon-audit.py lint data/themes/default/{play,stop}.svg
python3 buildtools/button-audit.py --theme default
```
