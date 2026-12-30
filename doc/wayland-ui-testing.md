# Wayland 界面测试

从仓库根目录运行。以下使用界面分支的 `build-ui`，在 `develop` 下换成 `build-release`。无头测试需要 `gnome-shell`、`dbus-daemon` 和 `qt6-wayland`。参考环境为 Debian 13、Mutter 48.7、Qt 6.8.2。

## 临时配置

```bash
mkdir -p /tmp/opencode
probe_dir=$(mktemp -d /tmp/opencode/lmms-wayland.XXXXXX)
install -d -m 700 "$probe_dir"/{runtime,config,cache,work}
cat >"$probe_dir/lmms.xml" <<XML
<lmms configversion="3">
  <app configured="1"/>
  <paths workingdir="$probe_dir/work/"/>
  <audioengine audiodev="Dummy (no sound output)" mididev="Dummy (no MIDI support)"/>
</lmms>
XML
printf 'Wayland test directory: %s\n' "$probe_dir"
```

## 使用现有 Wayland 桌面

使用桌面显示倍率，指定 Qt 原生 Wayland 后端。

```bash
env -u QT_SCALE_FACTOR QT_QPA_PLATFORM=wayland LMMS_UI_SCALE_DIAGNOSTICS=1 \
    build-ui/lmms --config "$probe_dir/lmms.xml"
```

## 启动独立的无头 Wayland 会话

在独立会话中启动 3000×1200 虚拟显示器。下例强制设置约 249% 的 Qt 缩放，测试默认倍率时改为 `1`。

```bash
dbus-run-session -- bash -s "$probe_dir" <<'BASH'
set -eu
probe_dir=$1
export XDG_RUNTIME_DIR="$probe_dir/runtime"
export XDG_CONFIG_HOME="$probe_dir/config" XDG_CACHE_HOME="$probe_dir/cache"
export XDG_SESSION_TYPE=wayland GSETTINGS_BACKEND=memory GIO_USE_VFS=local
unset DISPLAY WAYLAND_DISPLAY

gnome-shell --headless --wayland --no-x11 \
    --virtual-monitor 3000x1200 --wayland-display lmms-test \
    >"$probe_dir/mutter.log" 2>&1 &
compositor_pid=$!
trap 'kill "$compositor_pid" ${app_pid:+"$app_pid"} 2>/dev/null || true' EXIT

for attempt in {1..60}; do
    [ -S "$XDG_RUNTIME_DIR/lmms-test" ] && break
    kill -0 "$compositor_pid" 2>/dev/null || break
    sleep 0.2
done
[ -S "$XDG_RUNTIME_DIR/lmms-test" ] || { cat "$probe_dir/mutter.log"; exit 1; }
export WAYLAND_DISPLAY=lmms-test

QT_QPA_PLATFORM=wayland QT_SCALE_FACTOR=2.493506 LMMS_UI_SCALE_DIAGNOSTICS=1 \
    build-ui/lmms --config "$probe_dir/lmms.xml" >"$probe_dir/lmms.log" 2>&1 &
app_pid=$!
for attempt in {1..100}; do
    grep -q 'LMMS UI scale:' "$probe_dir/lmms.log" && break
    kill -0 "$app_pid" 2>/dev/null || break
    sleep 0.2
done
grep -m 1 'LMMS UI scale:' "$probe_dir/lmms.log" || { cat "$probe_dir/lmms.log"; exit 1; }
platform=$(awk '/\/platforms\/libqwayland/ { print $6; exit }' "/proc/$app_pid/maps")
test -n "$platform"
printf 'Qt platform plugin: %s\n' "$platform"
BASH
```

脚本检查启动和平台插件后关闭测试进程。其他检查可加在末尾的 `BASH` 前。查看 `mutter.log` 核对显示器，查看 `lmms.log` 核对缩放倍率。

以 `/proc/<进程号>/maps` 判断后端。加载 `libqwayland-generic.so` 或 `libqwayland-egl.so` 表示原生 Wayland，加载 `libqxcb.so` 表示 X11。`XDG_SESSION_TYPE` 只能说明桌面会话类型。
