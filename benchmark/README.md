# Fluid Compute Benchmark

## GPU 回归冒烟

用 CUDA/OpenGL 互操作可用的设备构建 `vs2022-benchmark`，随后从仓库根目录执行：

```powershell
$editor = '.\build-benchmark\Editor\RelWithDebInfo\Editor.exe'
& $editor --gpu-smoke particle-equivalence
$LASTEXITCODE
& $editor --gpu-smoke fluid-strict-cuda
$LASTEXITCODE
```

| 退出码 | 含义 |
| --- | --- |
| 0 | 验证通过 |
| 1 | 验证失败，包括实际后端与预期不同 |
| 2 | 参数有误，或构建、设备、驱动或 A/B 配置无法运行测试 |

两个用例均使用 OpenGL 上下文。一次只运行一个用例，并分别查看退出码。`--gpu-smoke` 与 `--scene`、`--vulkan`、`--benchmark-fluid` 互斥。运行粒子用例前清除环境中的 `ENGINE_PARTICLE_AB_FORCE_GL`、`ENGINE_PARTICLE_AB_AUTO_ALTERNATE` 和 `ENGINE_PARTICLE_AB_DISABLE_READBACK`。

- **粒子等价性**覆盖普通粒子、WCSPH 和 PCISPH。每种模式分别用 OpenGL 和 CUDA 运行 60 帧，使用同一组固定的 64 个存活粒子与 `1/60 s` 时间步。对比存活槽位、位置和速度。位置与速度的最大分量差分别不得超过 0.05 m 和 0.5 m/s。
- **流体严格 CUDA**先在 CUDA 上成功初始化，然后提交包含网格碰撞器的更新。预期因 Mesh SDF 耦合不受支持而明确失败，并保持 CUDA 后端选择。

### 编辑器交互验收

1. 在 OpenGL 和 Vulkan 下分别用 `--scene "assets/scenes/粒子测试.scene"` 打开场景。进程启动前设置 `ENGINE_PARTICLE_COUNTER_DEBUG=1`。选中粒子发射器，把发射速率设为 0、爆发数量设为 128，再单击「触发爆发」。核对画面中出现粒子，且日志只在对应帧出现一次 `emit=128`，后续帧恢复 `emit=0`。
2. 设置 `ENGINE_VULKAN_VALIDATION=1`，用 `--vulkan --scene "assets/scenes/渲染效果.scene"` 打开场景。依次单击两个可见实体及空白，核对层级面板的选择与清除行为。确认级联阴影已启用，移动相机跨越级联切换距离，检查阴影连续性。保留切换前后的截图和 Vulkan 验证日志。

## 一键流水线（推荐入口）

`run_pipeline.ps1` 把「构建基准 Editor → 跑矩阵 → 正确性门禁汇总 → 生成论文图表」串成一条命令。改完代码后直接挂上即可，无需手动逐步执行：

```powershell
# 冒烟验证：1000 粒子 × 20 帧 × 1 次，验证端到端管线可用（约几分钟）
./benchmark/run_pipeline.ps1 -Mode quick

# 正式全量矩阵：30 组规范实验（6 迭代 / 100 warmup / 1000 帧 / 5 次），耗时数小时
./benchmark/run_pipeline.ps1

# 前缀和消融实验：CUDA 改用与 GL/Vulkan 同源的 Blelloch 三 pass 扫描
./benchmark/run_pipeline.ps1 -CudaScan blelloch -Name ablation_blelloch

# 中断后续跑（复用配置匹配且样本完整的分组）；论文定稿数据可放仓库根目录留存
./benchmark/run_pipeline.ps1 -Resume -OutputRoot results_v3
```

行为要点：

* 构建走 `vs2022-benchmark` 预设（独立目录 `build-benchmark/`，OpenGL+Vulkan+CUDA 三后端，不影响日常 `build/`）。
* 结果默认写入 `benchmark/results/run_<时间戳>/`（已被 .gitignore 排除）；`-Name` 自定义子目录名。
* 正确性门禁：均值密度相对偏差 ≤ 0.2%（`-DensityRelativeTolerance`）且逐样本 L∞ 偏差与 OpenGL 基线绝对差 ≤ 5.0（`-MaxDensityErrorTolerance`）；任一分组超标以退出码 3 失败并列出明细。
* quick 模式 warmup 仅 5 帧、WCSPH 密度未收敛，门禁自动跳过（只验证管线连通性，不判物理对错）；逐帧分布图需要完整五规模矩阵数据，quick 模式同样自动跳过出图。
* `-DryRun` 只打印将执行的命令；退出码含义见脚本头部注释。

## 分步流程（流水线的内部步骤，也可手动执行）

短测试只检查三后端能否运行、自动退出并生成结构一致的 CSV：

先使用独立实验目录配置并构建三后端版本，不会覆盖正在使用的普通 `build/`：

```powershell
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --preset vs2022-benchmark
& "C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build-benchmark --config RelWithDebInfo --target Editor
```

```powershell
./benchmark/run_matrix.ps1 -Quick
```

正式矩阵使用规范中的默认参数：

```powershell
./benchmark/run_matrix.ps1
```

正式矩阵耗时较长，可使用 `-Resume` 复用配置完全匹配且样本完整的分组结果；不完整、参数不匹配或含无效样本的分组会自动重跑：

```powershell
./benchmark/run_matrix.ps1 -Resume
```

运行器会为每个后端、求解器和粒子数启动独立的 `Editor.exe` 进程，并将分组文件合并为
`benchmark/results/raw_results.csv`。结果目录是本地实验产物，不提交到 Git。

自 2026-08 起 CSV 追加四列显存/内存口径：`GpuAllocatedBytes`（引擎门面 GL/Vulkan
分配的 GPU 资源总字节，每轮开始时抓取、轮内恒定）、`WorkingSetBytes`（进程工作集）、
`UploadedBytes` / `DownloadedBytes`（本采样帧内 GPU↔CPU 传输字节差分）。注意
`GpuAllocatedBytes` 不含 CUDA 后端 `cudaMalloc` 的粒子缓冲显存（CUDA 侧未接入记账），
跨后端对比显存列时以 OpenGL/Vulkan 两组为准。

先生成不含加速比的统计表：

```powershell
python benchmark/summarize.py benchmark/results/raw_results.csv
```

三后端短矩阵校准测得平均密度最大相对偏差为 0.0261%，最初冻结 0.1%（0.001）容差；cellSize 从 2h 收紧为 h 后 WCSPH 稳态点出现 ±1.5 密度单位的跨后端系统性分离（浮点求和顺序差异，非实现错误，详见 results_v2 逐帧分析），正式门槛随之重校准为均值 0.2% + L∞ 绝对差 5.0（与 `run_pipeline.ps1` 默认值一致）。显式传入容差生成受正确性门槛约束的加速比：

```powershell
python benchmark/summarize.py benchmark/results/raw_results.csv --density-relative-tolerance 0.002 --max-density-error-tolerance 5.0
```

注意：summarize.py 门禁失败时退出码仍为 0（只在 CSV 标 `CorrectnessValid=False`），脚本化使用时需自行解析 summary.csv 判败——`run_pipeline.ps1` 已内置该逻辑。

在没有冻结容差时，汇总脚本会保留 `Speedup` 为空，避免把数值偏差明显的后端结果写成论文加速比。

生成论文用的矢量图和高分辨率预览图。绘图依赖由论文图表目录中的 uv
项目统一管理：

```powershell
uv run --project docs/thesis/figures/scripted python benchmark/plot_results.py `
  --summary benchmark/results/summary.csv `
  --raw benchmark/results/raw_results.csv `
  --output-dir docs/thesis/figures/scripted/generated
```

绘图脚本只接受通过正确性门槛的实验组，输出GPU Compute耗时、相对OpenGL
加速比、跨后端平均密度与相对偏差、双对数规模扩展性、CUDA端到端耗时构成、
实时帧预算和逐帧耗时分布图。每张图同时生成PDF矢量版和PNG高分辨率预览版。
