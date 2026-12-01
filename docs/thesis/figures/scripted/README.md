# 论文脚本绘图

本目录保存可复现的论文绘图脚本和生成结果。

## 目录结构

- `scripts/`：绘图脚本
- `generated/`：脚本生成的 PNG 和 PDF
- `pyproject.toml` / `uv.lock`：由 uv 管理的 Python 环境

## 生成公式图与方法图

```powershell
cd docs/thesis/figures/scripted
uv sync
uv run python scripts/generate_formula_figures.py
uv run python scripts/generate_method_figures.py
```

当前生成：

1. `sph_kernel_functions`：Poly6、Spiky 梯度幅值和 Viscosity 拉普拉斯的归一化径向曲线。
2. `neighbor_search_complexity`：朴素全粒子搜索与空间哈希邻域搜索的理论增长趋势。
3. `sph_interpolation_neighborhood`：紧支撑邻域和粒子核函数贡献。
4. `spatial_hash_27_neighborhood`：目标网格单元及其 $3\times3\times3$ 邻域。
5. `pressure_equation_of_state`：不同气体常数下的压力状态方程。
6. `sdf_collision_projection`：Sphere/Box SDF和穿透粒子硬投影。
7. `mesh_sdf_trilinear_sampling`：体素SDF的八角点三线性插值。
8. `wcsph_pcisph_compute_pipelines`：WCSPH与PCISPH计算Pass对比。
9. `particle_lifecycle_recycling`：粒子发射、失效、紧凑与槽位复用流程。

其中复杂度图是理论参考图，不是实验结果；论文图题和正文中不得将其描述为实测性能。

PNG 用于预览和 PPT，PDF 为矢量格式，优先用于 LaTeX 论文。

## 生成正式实验图

本目录当前的七组基准图使用本地 `benchmark/results/full_arch86/` 批次。由仓库根目录运行：

```powershell
uv run --project docs/thesis/figures/scripted python benchmark/plot_results.py `
  --summary benchmark/results/full_arch86/summary.csv `
  --raw benchmark/results/full_arch86/raw_results.csv `
  --output-dir docs/thesis/figures/scripted/generated
```

`AAA_建材批发.docx` 的表 6-2、表 6-3 对应 `benchmark/results/run_20260901_000119/`。为该 Word 稿出图时，将两个输入文件都切换到该批次，并指定独立的输出目录。

当前生成GPU计算耗时、加速比、平均密度与相对偏差一致性、双对数规模扩展性、
CUDA端到端耗时构成、实时帧预算和逐帧耗时分布七组正式实验图。规模扩展图中的
$O(N)$线仅表示锚定于OpenGL 10000粒子结果的参考斜率，不是额外实验数据。绘图
脚本拒绝处理未通过正确性门槛的实验组。

## Word 修订图件

由仓库根目录执行以下命令。新版图 9 对照 GPU 调度绘制，更新方法图目录中的对应文件。
新版图 13 与 PCISPH 逐帧补图使用 Word 正式矩阵，输出到独立目录。

```powershell
uv run --project docs/thesis/figures/scripted python docs/thesis/figures/scripted/scripts/generate_method_figures.py `
  --solver-pipeline-only
uv run --project docs/thesis/figures/scripted python benchmark/plot_word_revision.py `
  --results-dir benchmark/results/run_20260901_000119 `
  --output-dir docs/thesis/figures/scripted/word-revision
```

图 6 的概念稿为 `word-revision/figure-06-sdf-concept.png`，使用内置图像生成工具制作。
从左到右为三角网格、局部体素中心采样、有符号距离的符号切片和三线性插值查询。
切片中蓝色为外部、橙色为内部。末图的蓝点表示八个相邻采样点，黑点表示查询位置。
图中的几何和符号切片用于示意。

<details>
<summary>图 6 最终生成提示词</summary>

> Edit the already generated clean four-panel mesh-to-SDF thesis illustration. Preserve panel positions, pure white, the gray stepped block wireframe and the translucent sample-grid panels on the left. Fix only panels 3 and 4. The third panel is a conceptual voxel-center sign slice: replace its orange/blue region with an unmistakable staircase of 100% uniformly colored whole square cells on the visible front grid plane, every color transition exactly along a horizontal or vertical grid edge, no diagonal boundary, no partially colored cell. The fourth panel must be a completely transparent wireframe cube seen from a slightly off-axis orthographic angle, with 8 separately visible blue circular corner markers exactly at all 8 vertex positions, including all hidden rear vertices; use light dashed hidden edges but still show bright blue dots at their vertices. Place a ninth dark query dot near the geometric center offset so it overlaps no vertex. No gray stepped silhouette in panel 4 if it interferes with seeing the cube. No words, numbers, formulas, watermark or decorative additions. Academic technical illustration, wide horizontal composition, readable at column width.

</details>

