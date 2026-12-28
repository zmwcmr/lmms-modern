# Wayland 测试环境配置

已验证的环境是 Debian 13、GNOME Shell / Mutter 48.7 和 Qt 6.8.2。命令从 UI 工作树根目录运行，使用 `build-ui/lmms`。在 `develop` 工作树复查时统一换为本树的 `build-release/lmms`。无头环境需要 `gnome-shell`、`dbus-daemon` 和 Qt 6 的 `qt6-wayland` 平台插件。

自动化测试曾直接通过 libmutter 启动独立的无头合成器。下面的 GNOME Shell 命令在同一台机器上验证过，也会启动一个独立的 Mutter Wayland 会话。

## 准备临时配置

从仓库根目录执行。应用配置、工作目录和日志都放在本次测试的临时目录里。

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

沿用桌面的 `XDG_RUNTIME_DIR`、`WAYLAND_DISPLAY` 和显示缩放。显式指定 `QT_QPA_PLATFORM=wayland`，防止启动器里的 Qt 设置让 LMMS 走 XWayland。

```bash
env -u QT_SCALE_FACTOR QT_QPA_PLATFORM=wayland LMMS_UI_SCALE_DIAGNOSTICS=1 \
    build-ui/lmms --config "$probe_dir/lmms.xml"
```

## 启动独立的无头 Wayland 会话

下例用私有 D-Bus 会话和 Wayland socket 启动 3000×1200 虚拟显示器。`QT_SCALE_FACTOR=2.493506` 只对测试进程生效，用于模拟约 249% 的有效 Qt 缩放。测默认倍率时可把它设为 `1`。无头窗口出现在虚拟显示器上。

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

这段命令验证启动后会关闭两个测试进程。需要在同一会话中继续运行 GUI 检查时，把相应命令放在结束标记 `BASH` 前面。`mutter.log` 中可以核对虚拟显示器和 socket 名称，`lmms.log` 中可以核对有效倍率。上述环境观察到的值为 `dpr=2.49351`。

判断 LMMS 的显示后端以实际加载的平台插件为准。`/proc/<LMMS PID>/maps` 中的 `libqwayland-generic.so` 或 `libqwayland-egl.so` 表示原生 Wayland。`libqxcb.so` 表示 Qt 使用 X11，在 Wayland 桌面下通常由 XWayland 承载。`XDG_SESSION_TYPE` 只标识桌面会话。
