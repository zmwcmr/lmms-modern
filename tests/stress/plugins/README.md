# 本机插件测试

## 生成清单

`inventory.py` 记录本机的 VST2、VST3 和 LV2 插件，从 `LADSPA_PATH`、`~/.ladspa` 和系统库目录查找 LADSPA 插件。生成的清单、插件二进制文件和状态仅供本地测试。

```bash
python3 tests/stress/plugins/probe_plugins.py --build build-release --write-inventory
# 生成本机清单 inventory.generated.json
```

`fixtures.py` 以 `data/projects/shorties/Crunk(Demo).mmp` 为模板，替换第一条含音符的乐器轨，或把效果器插入第一条效果链。Carla 机架需要手动保存到 `tests/stress/plugins/fixtures/effects/carla/<name>.mmp`。

## 音频、状态和故障恢复

```bash
# 逐一测试乐器，使用未经修改的测试样本
python3 tests/stress/plugins/probe_plugins.py --build build-release --include-optional

# 单独测试依赖音色资源的乐器
python3 tests/stress/plugins/probe_plugins.py --build build-release --plugin sfizz

# 逐一插入效果器
python3 tests/stress/plugins/probe_effects.py --build build-release

# 在同一工程中增加实例数
python3 tests/stress/plugins/multi_instance.py --build build-release --plugin dexed \
    --counts 1,4,8,16

# 渲染期间终止插件宿主
python3 tests/stress/plugins/host_kill.py --build build-release --plugin dexed --mode vst3
python3 tests/stress/plugins/host_kill.py --build build-release --plugin zyn-add-sub-fx --mode vst2
python3 tests/stress/plugins/host_kill.py --build build-release --plugin surge-xt --mode lv2

# 修改 VST2 状态块或 VST3 组件与控制器状态
python3 tests/stress/plugins/state_fuzz.py --build build-release --plugin dexed --cases 50
```

结果见脚本目录的 `inventory.results.json`、`effect-results.json`、`multi-<id>.json` 和 `/tmp/opencode/lmms-stress/runs/`。终止宿主后仍需检查其他轨道是否正常发声。

## 批量测试编辑器

`plugin_matrix.py` 分别通过 `plugin_ui` 和 `effect_ui` 操作乐器和效果器窗口。请使用[独立测试显示器](../gui/README.md)，结果见 `/tmp/opencode/lmms-stress/plugin-matrix/<run-id>/summary.json`。

```bash
# 测试全部乐器与效果器
python3 tests/stress/plugins/plugin_matrix.py --build build-release --seconds 8

# 在已有测试显示器上只测效果器
python3 tests/stress/plugins/plugin_matrix.py --build build-release --role effect \
  --seconds 5 --display :6
```
