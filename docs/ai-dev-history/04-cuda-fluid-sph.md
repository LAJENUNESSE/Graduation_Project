# CUDA sidecar 与流体 / SPH：问题-决策记录

> **覆盖时间段**：2026-02-27 → 2026-10-06（语料内最早命中 2026-02-27 的「50K 粒子 + SPH 三次迭代卡顿」描述，最晚 2026-10-06 的历史读取；为把「架构未指定」这条持续到收尾的坑写准，另引用了截止 2026-10-30 的仓库提交）
> **语料来源**：`.tmp/ai-history-corpus/topics/04-cuda-fluid-sph-part1.md`（470 条）与 `-part2.md`（340 条），合计 **810 条**命中；其中 `codex` 635 条、`claude-code` 175 条。交叉检索 `.tmp/ai-history-corpus/messages.jsonl`（15 681 条）、git 提交历史、`results_ablation_*` 原始 CSV 与 `.claude` 项目记忆。
> **体例**：每条含 **现象 / 根因 / 决策 / 原因 / 引证**。引证 ID 原样抄自分片标题（`来源/会话前8位/序号`），并标注大致日期。凡语料未直接证实、由代码与提交历史推断的结论，统一标注「（推测）」；凡是**语料记录与当前代码状态冲突**的地方，单独写「记忆 vs 代码」小节并以代码为准。
> **重要前提**：本项目从未做过「纯 CUDA 渲染后端」。CUDA 始终是挂在 OpenGL 主干旁边的 **compute sidecar**（旁路计算层），渲染永远由 OpenGL（或 benchmark 里的 Vulkan Compute）负责。**不要用「有两个 GPU 后端」的直觉读这份文档**——真正被搬上 CUDA 的只有粒子与 SPH/PCISPH 的 compute pass，画面一行都没搬。此外 `Engine/Platform/CUDA/` 在 2026-04-01 曾被**整体删除**（`a18fd0c`），2026-07-10 才从历史恢复（`a1f9def`）；2026-03 → 2026-04 之间的多轮结论属于「第一代 CUDA 路径」，不要和今天的实现混为一谈。

---

## 目录

- [一、为什么是 CUDA sidecar，而不是纯 CUDA 后端](#一为什么是-cuda-sidecar而不是纯-cuda-后端)
- [二、构建接入：ENGINE_ENABLE_CUDA、preset 与 nvcc/MSVC](#二构建接入engine_enable_cudapreset-与-nvccmsvc)
- [三、错误检测与全局中毒（poison）回退](#三错误检测与全局中毒poison回退)
- [四、GL-CUDA 互操作：数据布局、Map/Unmap 与那个致命的 stall](#四gl-cuda-互操作数据布局mapunmap-与那个致命的-stall)
- [五、SPH 核函数：GLSL 与 CUDA 的写法差异](#五sph-核函数glsl-与-cuda-的写法差异)
- [六、三后端求解语义对齐：c801216 与 94f6091](#六三后端求解语义对齐c801216-与-94f6091)
- [七、边界力密度除法：历史记为未修复，实际已修](#七边界力密度除法历史记为未修复实际已修)
- [八、邻居搜索、空间哈希网格与排序（含 Blelloch / CUB 消融）](#八邻居搜索空间哈希网格与排序含-blelloch--cub-消融)
- [九、性能与一致性的权衡：哪些优化被放弃、为什么](#九性能与一致性的权衡哪些优化被放弃为什么)
- [十、三后端 benchmark 与 CUDA 加速结论](#十三后端-benchmark-与-cuda-加速结论)
- [十一、遗留问题](#十一遗留问题)

---

## 一、为什么是 CUDA sidecar，而不是纯 CUDA 后端

### 1.1 起点：不是为了「用 CUDA」，是为了那 50K 粒子

**现象**
2026-02-27，作者第一次把卡顿的复现条件说清楚：**「我开了一个 50000 粒子的模拟爆炸，同时开启了 SPH，迭代三次导致的卡顿」**，硬件是 i5-12500H + RTX 3050 Ti Laptop。

**根因**
粒子/流体已经全在 OpenGL compute shader 上跑（`ParticleSystemGPU` 的 emit/simulate/SPH/PCISPH/render-args 多 pass + SSBO + indirect draw）。卡顿不是「没上 GPU」，而是这套 GLSL compute 在 50K 粒子 × 3 次 PCISPH 迭代时算不动。

**决策**
2026-03-04 先立项做**调研**：「调研一下我们这个项目那些计算能迁移到 CUDA 上面，并评估其收益」。结论定了迁移优先级：先 `ParticleSystemGPU`，再 `FluidSystemGPU`，草地/IBL 预计算排后面，`FluidRenderer` / 后处理 / BRDF LUT **明确不碰**。

**原因**
粒子和流体是「多 pass compute + 异步回读 + indirect draw」最密集的地方；而 `FluidRenderer` 与后处理本质是 FBO + fullscreen pass，是图形管线不是计算管线——搬它们既无收益，又会把图形后端一起拖进去。

**引证**
- `claude-code/24bab5f4/0004`（2026-02-27，50K 粒子 + SPH + 三次迭代的卡顿复现条件）
- `claude-code/057eb791/0002`（2026-02-27，硬件：i5-12500H / 3050Ti Laptop）
- `claude-code/73b020b9/0000`（2026-03-04，「哪些计算能迁移到 CUDA 并评估收益」）
- `codex/019cd2c0/0001`（2026-03-09，迁移优先级：粒子 → 流体 → 草地；FluidRenderer/后处理/BRDF LUT 不动）

---

### 1.2 关键前提校正：这个仓库接不了「平级 CUDA backend」

**现象**
最初的方案草稿写成「新建一个和 OpenGL 平级的 renderer backend」，CUDA 作为第三个 `RendererAPI` 实现。落地前被代码事实否掉了。

**根因**
三处硬编码把渲染抽象焊死在 OpenGL 上：

- `RenderCommand.cpp` 直接实例化 `OpenGLRendererAPI`；
- `GraphicsContext.cpp` 只创建 OpenGL 上下文；
- `StorageBuffer.cpp` 的 `Create*()` 只产出 `OpenGLStorageBuffer`。

也就是说 `RendererAPI` 里虽然有 `DispatchCompute` / `MemoryBarrier` / `DrawArraysIndirect` 这套 compute 入口，但它们本身就是 OpenGL 路线的一部分。再造一个平级 backend 意味着重写整条渲染抽象，而不是「加一层计算」。

**决策**
把方案从「新建 CUDA renderer backend」纠偏为 **「OpenGL 主干 + CUDA compute sidecar」**：高层调度仍留在 `ParticleSystemGPU` / `FluidSystemGPU`，厂商耦合与互操作实现落到 `Engine/Platform/CUDA/`。

**原因**
`Engine` 是静态库、被 `Editor` / `Sandbox` 链接，说明「在现有主干上插一层」比「再造一套平级后端」贴合现状得多；而且第一阶段的成功标准被压得很窄——只替换 `ParticleSystemGPU` 的 emit / simulate / render-args 三段 compute，保留现有 OpenGL compute fallback、GL 异步回读、direct draw fallback 与 VMware 兼容逻辑，暂不碰 `FluidSystemGPU`、SPH/PCISPH、`FluidRenderer`、`SkyboxSystem`、草地、后处理。

审查时另补了三条实施约束，最关键的一条：**构建能力开关**（`ENGINE_ENABLE_CUDA`，决定这套代码编不编进来）与**运行期开关**（本机是否满足 GL/CUDA 互操作、设备是否匹配、是否允许 fallback）必须是两个独立的东西。混在一起就会出现「编译期开着、运行期不满足、程序行为不明」的灰区。

**引证**
- `codex/019cd78f/0072`（2026-03-10，「前提校正」：平级 backend 不可行，只能是 OpenGL 主干 + CUDA compute sidecar）
- `codex/019cd78f/0073`（2026-03-10，计划阶段的硬约束：只覆盖 emit / simulate / render args）
- `codex/019cd6e2/0020`（2026-03-10，逐条核对三处硬编码）
- `codex/019cd6e2/0021`（2026-03-10，把「新建 backend」纠正为「sidecar」这一步「非常关键」）
- `codex/019cd6e2/0022`（2026-03-10，编译期开关与运行期开关必须拆开）

---

### 1.3 CUDA 与 OpenGL Compute 的关系：同算法、两实现、可回退

**现象**
同一套 SPH 数学在仓库里存在**两份实现**：GLSL compute shader（`assets/shaders/sph_*.glsl`）与 CUDA kernel（`Engine/Platform/CUDA/CudaSPHPipeline.cu`）。

**根因**
sidecar 的语义要求：CUDA 只是「同一条计算管线的一个可选实现」。GLSL 路径必须是完整可用的（否则 CUDA 一旦不可用，整个粒子/流体功能就废了），因此两份实现必须**逐阶段对应**，不能各自演化。

**决策**
保持 1:1 映射：`EmitKernel / SimulateKernel / RenderArgsKernel / GridBuild / Density / Force / PCISPH*` 与对应 shader 一一对应；CUDA 失败即回退 GL，回退后 UI 与 CSV 必须显示真实路径（不能残留「仍在用 CUDA」的假状态）。

**原因**
这是「可回退」成立的前提。第一次 CUDA 代码审查（2026-03-13）就把两条列为重点：`ParticleSystemGPU` / `FluidSystemGPU` 主路径的生命周期与 fallback 硬伤，以及**统计与 UI 是否反映真实路径**——「特别是失败回退后有没有残留『仍在用 CUDA』的假状态」。

**引证**
- `codex/019ce57e/0006`（2026-03-13，确认当时就在 `feature/cuda-particle-sidecar` 分支上做审查）
- `codex/019ce580/0010`（2026-03-13，「先审主路径和 CUDA interop 封装，找生命周期和 fallback 逻辑里的硬伤」）
- `codex/019ce580/0022`（2026-03-13，「检查统计与 UI 是否反映真实路径，特别是失败回退后有没有残留『仍在用 CUDA』的假状态」）
- `codex/019d1a09/0701`（2026-03-23，把 GL Compute 与 CUDA kernel 的 1:1 对照写成专题文档：哪些是数学等价，哪些只是工程实现差异）

---

### 1.4 一次整体删除与一次恢复：sidecar 也差点被砍掉

**现象**
2026-04-01，`Engine/Platform/CUDA/` 被**整体删除**（16 个文件、约 2900 行，含 `CudaVulkanInteropContext`），提交信息是「移除全部 CUDA 代码，仅保留 OpenGL Compute 路径」。2026-07-10 又以 `wip(cuda): 恢复 CUDA sidecar 骨架源码（Phase 0）` 从 `a18fd0c^` 恢复 11 个文件。

**根因**
删除前（2026-03-31）作者做过一轮技术债审查，明确在考虑「砍掉 CUDA 路径或降级为实验性」，需要先回答「CUDA 是否值得维护」：统计代码量、查 CUDA 实现了哪些功能、GL Compute 是否有完整回退、有没有只有 CUDA 才能做的事。

**决策**
删掉的判断是「先卸掉维护负担」；三个月后恢复的原因不是技术上的，而是**毕设叙事需要**：2026-07-10 作者说「我们毕业设计需要涉及到一定的硬件，我们项目不可能引入嵌入式，那么我们只能通过手写 CUDA cells 或者其他的渲染管线去加入一些硬件相关调用」。恢复时特意验证了数据布局与当前 GLSL std430 一致。

**原因**
同一个 2026-03-31 的自审里，作者对物理与反射的处置是「砍掉 Custom / 轻度简化」，但 Vulkan 和 CUDA 都留了——「我这个是为了解决粒子问题引入的，CUDA 的初衷也是解决粒子性能问题」。也就是说这两条线的存废标准不是「代码干不干净」，而是「还在不在解决最初那个问题」。

**引证**
- `claude-code/ses_2bbe/0000`（2026-03-31，「用户考虑砍掉 CUDA 路径或降级为实验性。需要了解 CUDA 的实际价值」）
- `claude-code/ses_2bbf/0096`（2026-03-31，「Vulkan 留着吧？我这个是为了解决粒子问题引入的，CUDA 的初衷也是解决粒子性能问题」）
- `claude-code/77214a4d/0001`（2026-05-02，「CUDA 在另一个分支上，属于实验性功能」）
- `claude-code/e15d84f5/0001`（2026-07-10，恢复动机：毕设需要硬件相关调用）
- 代码事实：提交 `a18fd0c`（2026-04-01，删除）与 `a1f9def`（2026-07-10，恢复 11 个文件）

---

## 二、构建接入：ENGINE_ENABLE_CUDA、preset 与 nvcc/MSVC

### 2.1 Gate 放顶层，不放 `Engine/CMakeLists.txt`

**现象**
第一版接入方案把 CUDA 开关塞进 `Engine/CMakeLists.txt`。

**根因**
`enable_language(CUDA)` 必须在**能看到全部目标**的目录里调用；且 CMake 已把 `FindCUDA` 标记为 deprecated，新写法是 first-class CUDA language + `FindCUDAToolkit`。开关只放子目录会让上层配置阶段拿不到 CUDA 语言能力。

**决策**
开关与 `enable_language(CUDA)` 一起放顶层 `CMakeLists.txt`；`Engine/CMakeLists.txt` 只负责把 `.cu` 列进源文件、挂 `CUDAToolkit` 头与 `CUDA::cudart`、设置 `CUDA_STANDARD` / `CUDA_RESOLVE_DEVICE_SYMBOLS`、以及给 `.cu` 打 `SKIP_PRECOMPILE_HEADERS`（nvcc 不兼容 `engpch.h`）。

**原因**
不按 first-class language 走，后面 CUDA 13.x 工具链一升级就断。

**引证**
- `codex/019cd6e2/0022`（2026-03-10，「feature gate 很可能仍然要放在顶层，而不是只塞进 `Engine/CMakeLists.txt`」；并指出 `FindCUDA` 已 deprecated）
- 代码事实：`CMakeLists.txt:21` `option(ENGINE_ENABLE_CUDA ... OFF)`，`:24-34` 的 `enable_language(CUDA)` 块

---

### 2.2 环境先验证再写规范；nvcc ↔ MSVC 混编的两条约束

**现象**
2026-03-10 一天之内反复出现「CUDA 装哪了」「这玩意选哪个」「为什么配置失败」；2026-03-16 配置 VS 2022 + CUDA 时又连续报错。

**根因**
① 本机 `nvcc` 在 PATH 里，但 `cmake` / `ninja` / `cl` 都不在——和「cmake 必须写 VS Build Tools 绝对路径」的历史坑同一个根。② 顶层 warning 规则把 `/W4 /WX` 无条件透传给 nvcc 的 host 编译阶段；而 CUDA 13.1 的头在 MSVC 14.44 下会触发 `C4505`（未引用的本地函数），这不是项目代码的错，是工具链组合的固有噪声。

**决策**
- **先实机验证，再写规范**：只把**已验证的结论**写进 `AGENTS.md`（CUDA Toolkit 13.1 与 `nvcc` 可用；VS Build Tools 2022 17.14 / MSVC 14.44.35207 / 自带 CMake 3.31.6 / Ninja 1.12.1），并加两条目录纪律：CUDA 代码只放 `Engine/Platform/CUDA/`，业务层不直接依赖 `cuda_runtime.h`。
- **warning 按编译语言分流**：`cmake/ProjectWarnings.cmake` 区分 `C` / `CXX` / `CUDA`，不再把裸 `/W4 /WX` 丢给 nvcc；Linux CUDA 路径一并修掉。
- **局部透传宿主编译选项**：CUDA 集成层加 `--compiler-options=/utf-8,/Zc:preprocessor,/wd4505`，**只针对 CUDA sidecar 的宿主编译兼容性，不放宽普通 C++ 目标，也不动 `vendor/`**。
- **`/WX` 降级为 staged rollout**：参数兼容已修、默认构建恢复可用、warning 债暴露但不再阻断构建。

**原因**
「验证过的事实」和「文档里抄来的说法」在排障时价值完全不同：同期一个 agent 报「当前环境没有 cmake，无法编译验证」，另一个 agent 在同一个仓库里成功构建了 `Editor`——差别只在于是否用了 VS Build Tools 的绝对路径。warning 的原则同理——**执行等级按「代码归属」分层**：第三方头的噪声不该阻断自家构建，但自家代码的 warning 也不该因此被放过，所以是 staged rollout 而非关掉。

**引证**
- `claude-code/73b020b9/0004`（2026-03-04，`C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v13.1` 的路径问题）
- `claude-code/34a8f482/0001`（2026-03-10，「创建一个 agent 去检查我们的 CUDA 编程环境是否已经准备就绪」）
- `codex/019cd7a1/0011`（2026-03-10，`nvcc` 可用，但 `cmake` / `ninja` 不在 PATH）／`codex/019cd7a1/0033`（写入 `AGENTS.md` 的验证结果清单）
- `codex/019cf4b7/0114`（2026-03-16，顺手把 Linux CUDA 的 warning 路径一并修掉）
- `codex/019cf4b7/0119`（2026-03-16，「`/WX` 仍然作用在 CUDA 的宿主编译阶段，而 CUDA 13.1 的头会触发 `C4505`」）
- `codex/019cf4b7/0122`（透传合并）／`codex/019cf4b7/0137`（收回 staged rollout）／`codex/019cf4b7/0140`（验证两个集成问题已过第一关）

---

### 2.3 preset：`vs2022-cuda` 与 `vs2022-benchmark`

**现象**
CUDA 是默认关闭的可选路径，但不同用途需要不同配置。

**根因**
日常开发、CUDA 单后端验证、三后端 benchmark 是三件事：前者不该被 CUDA 工具链拖慢，benchmark 又必须同时有 Vulkan 与 CUDA。

**决策**
维护两个 preset：`vs2022-cuda`（`ENGINE_ENABLE_CUDA=ON`，与默认构建共用 `build/`，displayName 明写「实验性预设」）与 `vs2022-benchmark`（同时启用 Vulkan 与 CUDA，输出到独立目录 `build-benchmark/`，「不用于 CI」）。

**原因**
独立输出目录是被真实问题逼出来的：开发用 `Editor.exe` 正常运行时会被文件锁占住，重新构建直接失败；benchmark 又要反复全量重编。分开之后「开发构建和三后端实验构建互不覆盖」。benchmark 预设刻意不进 CI——本机论文实验预设与通用 CI 的验收目标是两回事。

**引证**
- `codex/019f791d/0217`（2026-07-19，让论文实验预设使用独立的 `build-benchmark/`）
- `codex/019f791d/0226`（2026-07-19，独立实验目录首次配置，CUDA 13.1 / Vulkan SDK 1.4.341 / vcpkg 均识别成功）
- `codex/019f791d/0255`（2026-07-19，独立三后端版本完整构建成功，「没有再受到正在运行的开发版 Editor 锁定影响」）
- 代码事实：`CMakePresets.json` 中 `vs2022-cuda` / `vs2022-benchmark` 的 `binaryDir` 与 `ENGINE_ENABLE_CUDA`

---

### 2.4 CUDA 架构未指定：一个持续四个月、最后影响论文数字的坑

**现象**
`vs2022-cuda` / `vs2022-benchmark` 长时间没有显式设置 `CMAKE_CUDA_ARCHITECTURES`。本机是 RTX 3050 Ti（Ampere，CC 8.6），但实际按 **sm_75** 生成代码。

**根因**
CMake 未指定架构时会取默认值（本机缓存为 75）。sm_75 的 cubin 在 sm_86 上跑要过 JIT，且 PTX 缓存行为不稳定——**基准会混合 JIT 开销**，Ampere 性能数据系统性偏低。

**决策**
两段式收尾：2026-10-27 先在 README 标注告警、给出临时规避命令 `-DCMAKE_CUDA_ARCHITECTURES=86`、挂 issue #8；2026-10-30 在 `CMakePresets.json` 显式固定两个 preset 为 `86`，并在顶层 `CMakeLists.txt` 加 `if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES) set(... 86)` 兜底，README 同步写明覆盖方式与「旧构建目录缓存了其他架构需重新配置后再测量」。

**原因**
坑的严重性不在配置本身，而在于**它污染的是论文数据**。同一问题的历史形态是 2026-03-15 的相反方向：当时 CUDA 配置被**硬编码**成单架构，被质问「CUDA 路径我们写死了是吗？」，随后改成自动检测 nvcc + 支持多架构，作者还要求「本地测 75 86 89，把 50 系列的也加上」。所以教训是双向的：**既不能写死单架构，也不能留空不写**——正确做法是「preset 显式给出实验架构，同时保留覆盖入口」。

同属「会污染数据」的另一个坑：Linux 容器里 ccache + CUDA 时，若不显式设置 `CMAKE_CUDA_COMPILER_LAUNCHER` 去劫持 nvcc，`.cu` 的缓存命中率大概率是 0——CI 看起来正常，实际在后台做大量重复编译。

**引证**
- `claude-code/1969ae50/0024`（2026-03-15，「CUDA 路径我们写死了是吗？」）
- `claude-code/1969ae50/0026`（2026-03-15，「本地测 `CMAKE_CUDA_ARCHITECTURES` 75 86 89，把 50 系列的也加上」）
- `claude-code/fbb8e1fe/0002` / `claude-code/5132eca1/0000`（2026-03-15，ccache 对 `.cu` 零命中问题）
- `claude-code/fe7dfd24/0001`（2026-03-15，跨发行版覆盖与「macOS 跑不了 CUDA，但宏包好了就该走 GL 回退」）
- 提交 `8180b7d`（2026-10-27，README 标注 sm_75 问题并引用 issue #8）
- 提交 `b2c76ba`（2026-10-30，两个 preset 显式固定 `CMAKE_CUDA_ARCHITECTURES=86`）

---

## 三、错误检测与全局中毒（poison）回退

### 3.1 起因：10M 粒子炸显存，然后整个进程变成噪音机器

**现象**
2026-03-11，作者把粒子数量加到**一千万**，程序行为彻底失控：`cudaMalloc` 失败后 CUDA 上下文进入不可恢复的 sticky error 状态，但因为**代码里没有任何错误检查**，后续内核继续拿着空指针访问，触发 illegal memory access，而且报错位置完全无法定位。

**根因**
两层缺失叠加：① 所有 `cudaMalloc` 返回值都被忽略，失败后 `d_xxx` 是 `nullptr` 而调用方毫不知情；② 内核启动（`<<<>>>`）不查 `cudaGetLastError()`，启动参数错误、无效指针这类问题全部延迟到后续帧才以「illegal memory access」爆出来，丢失了真正的第一现场。

**决策**
引入**全局中毒回退**机制（`6125b5c` / `ab6b77e`），三件工具一套状态：

- `IsCudaPoisoned()` / `PoisonCuda(reason)`：全局原子标记 + 原因字符串，**错误日志只打印一次**，避免级联刷屏；
- `CUDA_CHECK(call)`：包装 Runtime API，失败时打印 `[file:line]` + `cudaGetErrorString` 并中毒；
- `CUDA_CHECK_KERNEL(name)`：`<<<>>>` 之后调 `cudaGetLastError()`——**零开销，不触发同步**，专门抓启动期错误。

接入面：`CudaSPHPipeline.cu` 的 7 个 `cudaMalloc` 全部加检查（失败自动清理并返回 `nullptr`）、12 个内核启动加 `CUDA_CHECK_KERNEL`；`CudaParticlePipeline.cu` 的 3 个内核 + Event 函数加检查；`CudaGLInteropContext.cpp` 在 `ProbeDeviceMatch` / 构造函数 / `MapAll` 传播中毒；`FluidSystemGPU` / `ParticleSystemGPU` 在 Init/Update 入口加中毒短路，`UnmapAll` 后检查中毒状态并回退 GL Compute。

**原因**
核心不是「更优雅地报错」，而是**把不可恢复的状态显式化**。CUDA 的 sticky error 意味着上下文已经废了，继续调用只会产生新的、互相掩盖的错误。中毒标记让「第一次失败」成为唯一的失败，后面所有调用直接静默跳过，由上层统一走 GL 回退——**从「乱码日志 + 崩溃」变成「一条诊断日志 + 平滑降级」**。

**引证**
- `claude-code/3e5be800/0000`（2026-03-11，「我当时把粒子数量加到一千万了」）
- `claude-code/3e5be800/0001`（2026-03-11，日志里 CUDA sidecar 被重复初始化几十次，Edit 模式每次属性变化都重建）
- 提交 `6125b5c` / `ab6b77e`（2026-03-11，`feat: CUDA 粘性错误检测 + 全局中毒回退机制`）
- 代码事实：`Engine/Platform/CUDA/CudaErrorHandling.h`、`CudaPoisonState.h`

---

### 3.2 分层：纯 C++ 状态机与 CUDA Runtime 包装拆开

**现象**
中毒机制最初全写在 `CudaErrorHandling.h` 里，而这个头同时被 `.cu`（nvcc）与 `.cpp`（MSVC）包含。

**根因**
两个约束冲突：`CudaPoisonState` 是纯逻辑（原子标记 + 原因 + 回调），本该能单元测试；但 `CudaErrorHandling.h` 必须 `#include <cuda_runtime.h>`，于是**任何想测状态机的测试目标都被迫拖进 CUDA Runtime**。这个头也不能引入 spdlog——nvcc 编不了 fmt 的某些字面量，只能用 `fprintf(stderr, ...)`。

**决策**
2026-03-18 分三刀提取（`da12331`）：`CudaPoisonState.h` 成为纯 C++ 不依赖 CUDA Runtime；`CudaErrorHandling.h` 改为只 include 它 + 保留两个宏；同时把 `SPHKernelMath.h` 与 `SDFMath.h` 提成 header-only。配 19 个用例：`TestCudaPoisonState` 6 个（中毒标记 / reason / 回调 / 双重中毒）、`TestSPHKernel` 6 个、`TestSDFMath` 7 个。

**原因**
这是「纯数学/纯逻辑代码必须能脱离重运行时被测试」这条纪律在 CUDA 侧的第一次落地。它直接决定了两件事的可行性：中毒状态机能进 CI 的普通测试；SPH 核函数系数能在 CPU 侧被独立验证，不必先有可用的 GPU。

**引证**
- 提交 `da12331`（2026-03-18，`Phase 3 — CUDA 中毒状态机 + SPH/SDF 数学提取 (19 用例)`）
- `claude-code/ses_2bbe/0000`（2026-03-31，规划改进时专门要求「检查 `CudaPoisonState.h` 的中毒状态 API」与「查找 `ClearCudaPoison` 或类似的重置机制是否存在」）
- 代码事实：`CudaPoisonState.h` 头部注释「从 `CudaErrorHandling.h` 提取的纯 C++ 部分；不依赖 CUDA Runtime，可在普通 C++ 单元测试中使用」

---

### 3.3 中毒通知必须能进编辑器控制台；以及它把「计时 bug」放大成「整条路径报废」的反例

**现象（正反两个例子）**
① 中毒信息只写到 `stderr`，在编辑器里控制台面板看不到，用户只看到「CUDA 突然不用了」而不知道原因。
② 2026-03-13 代码审查发现一个 P1：`ParticleSystemGPU::Update()` 在 CUDA 路径启用的**第一帧**就调用 `CudaEventElapsedMs(m_PrevCudaStart, m_PrevCudaStop)`，但这对事件只被 `Create` 过、从未 `Record`。CUDA 对未记录事件做 elapsed 查询会返回 invalid，于是**第一帧就把上下文毒化了**，下一帧直接回退 GL。同一 bug 在 `FluidSystemGPU` 里也存在。

**根因**
① `CudaErrorHandling.h` 因 nvcc 限制不能用 spdlog，`fprintf(stderr, ...)` 是唯一安全的输出方式；但引擎日志体系（`ENGINE_CORE_ERROR`）在 `.cpp` 侧。
② 计时被改成「ping-pong / 双缓冲」式（读上一帧的事件、记本帧的事件），入口处却没判断「上一帧事件是否真的被记录过」。而在中毒机制下，一个本应只影响「这次计时数字不准」的 query 失败，被 `CUDA_CHECK` 升级成了**全局不可恢复**。

**决策**
① 2026-03-16 加一层**函数指针回调**（`dd438b9`）：`PoisonCuda()` 新增 `SetCudaPoisonNotify(fn)` 与原因存储；`CudaGLInteropContext` 注册回调把错误路由到 `ENGINE_CORE_ERROR`，控制台面板可见；上层回退警告附带具体 CUDA 错误原因。
② 计时两处都改成记录前先判空/跳过，并引入「是否有有效上一帧」的状态位。

**原因**
① 这是「中毒」设计能真正被运维的前提——之前的形态是机制正确但**观测不到**。加回调后答案变成一句话：「CUDA Context poisoned... Reason: the provided PTX was compiled with an unsupported toolchain」。
② 这是**中毒机制自身代价的第一次显式暴露**：它把每一个 API 级错误都当成致命错误。这是有意的取舍（见 3.4 的争议记录），但代价是**任何小 bug 的破坏半径都被放大到整条 CUDA 路径**。修复方向不是削弱中毒，而是**在计时这类非核心路径上不要用会中毒的检查**——这条经验后来直接影响 benchmark 层设计（见 10.2）。

**引证**
- 提交 `dd438b9`（2026-03-16，`perf: CUDA 中毒通知从 stderr 桥接到引擎日志系统`）
- `codex/019ce693/0061`（2026-03-13，「一个是 CUDA 计时首帧会把 CUDA 路径直接『毒化』」）
- `codex/019ce693/0066`（2026-03-13，P1 finding 原文：`Skip querying previous CUDA events before they are recorded`）／`codex/019ce693/0068`（修复记录）
- 代码事实：`CudaPoisonState.h` 的 `CudaPoisonNotifyFn` / `SetCudaPoisonNotify` / `PoisonReasonStorage`

---

### 3.4 争议保留：中毒机制是「工程护栏」还是「遮羞布」

**现象**
2026-03-31 的一次技术债自审里，作者对中毒机制提出了明确批评：**「CUDA 的『中毒机制』是掩盖错误的遮羞布。`CudaGLInteropContext::MapAll` 失败后永久回退到 GL Compute，几千行 CUDA 代码因驱动不兼容就全变摆设。」**

**根因（争议双方各自的道理）**

- **批评成立的部分**：中毒是**单向、sticky、不可逆**的。没有 `ClearCudaPoison` 这类重置入口（`CudaPoisonState.h` 里只有 `Internal_ResetPoisonForTests()`，且注释明写「生产代码禁止调用」）。一次驱动不兼容就会让整个会话期间的 CUDA 路径永久失效，即使问题已经消除。
- **设计成立的部分**：CUDA sticky error 是真的不可恢复，进程退出前无法重建上下文；而「几千行代码变摆设」换来的其实是「引擎还能用」。对比第一代没有检查的版本（10M 粒子炸显存 → illegal memory access → 崩溃），中毒版本的表现是降级而非崩溃。

**决策**
**保留机制，但把「静默」去掉**：中毒必须可观测（3.3 的日志回调桥接）、必须带原因（`PoisonReasonStorage`）、benchmark 场景下必须**不静默回退**（见 10.1）。至于「永久不可恢复」，被接受为已知代价，写进遗留问题。

**原因**
这条争议没有被「解决」，而是被**限定适用边界**收场：交互式编辑器里，静默降级是对的（用户要能继续干活）；离线测量里，静默降级是灾难（会把 GL 的成绩标成 CUDA）。同一个机制在两个场景下需要不同的处置——这个区分后来成了 benchmark 设计的第一原则。

**引证**
- `claude-code/ses_2bbf/0000`（2026-03-31，批评原文：「中毒机制是掩盖错误的遮羞布」「几千行 CUDA 代码因驱动不兼容就全变摆设」）
- `claude-code/ses_2bbe/0000`（2026-03-31，专门查「查找 `ClearCudaPoison` 或类似的重置机制是否存在」）
- 代码事实：`CudaPoisonState.h` 中 `Internal_ResetPoisonForTests()` 的注释「中毒状态是单例 sticky 标志，正常情况下不可逆转」
- `codex/019f791d/0087`（2026-07-19，「普通编辑器继续允许 CUDA 失败后回退；benchmark 显式请求 CUDA 时，一旦初始化或运行失败就终止该组，绝不能静默落回 OpenGL」）

---

### 3.5 真实触发案例：驱动太旧，PTX 工具链不兼容

**现象**
2026-03-22，关闭引擎时出现 `0xC0000005` 访问冲突，同时日志显示 CUDA 中毒。作者第一反应是「为什么 CUDA 会中毒呢？」

**根因**
不是代码 bug，而是版本错配：「the provided PTX was compiled with an unsupported toolchain」。本机 NVIDIA 驱动 581.95 不支持当时 CUDA Toolkit 编出的 PTX——CUDA 代码本身没问题，是**运行环境**不满足。

**决策**
更新驱动（作者确认「看起来没有问题」），并把这件事写成 README 里的固定告警条目：「运行时日志若出现 `the provided PTX was compiled with an unsupported toolchain`，说明驱动版本过旧；此时引擎会自动回退到 OpenGL Compute 路径，更新驱动后可恢复 CUDA 路径」，并附 CUDA Toolkit 与驱动版本对应关系的官方文档链接。

**原因**
这是中毒机制**唯一一次以「设计预期的方式」被正确使用**：环境不满足 → 报一条带原因的错 → 自动回退 → 引擎功能不掉。相比 3.1 的崩溃和 3.3 的误伤，这次是机制价值的正例。也正因为这个案例，「CUDA 不可用」后来被当成**正常状态**而非错误——README、AGENTS.md 里都写「默认关闭 + 可回退」。

**引证**
- `claude-code/ffc7abf1/0000`（2026-03-22，关闭引擎时的 `0xC0000005` 与「为什么 CUDA 会中毒呢」）
- `claude-code/4be7d151/0001`（2026-03-22，PTX 工具链不兼容的根因判定与驱动升级方案）
- `claude-code/ffc7abf1/0001`（2026-03-22，「你记得改一手 README 说明这个 CUDA 和驱动的问题。然后推上去」）
- 代码事实：`README.md` 的「CUDA 路径说明（可选）」小节

---

## 四、GL-CUDA 互操作：数据布局、Map/Unmap 与那个致命的 stall

### 4.1 数据布局必须三方一致，且要能被 `static_assert` 钉住

**现象（布局）**
CUDA kernel 与 GLSL compute 共享同一批 `ShaderStorageBuffer`。只要结构体字段顺序或对齐差一个 `vec4`，结果就是「粒子看起来在动，但位置全错」。

**根因**
三方（C++ / GLSL `std430` / CUDA 结构体）各自独立声明同一份内存布局，而 `std430` 规则与 C++ 默认对齐不完全相同，靠人工比对无法长期维持。

**决策**
`CudaParticleTypes.h` 里定义与 GLSL `std430` 逐字段对应的 CUDA 侧结构，并**用 `static_assert` 校验尺寸与偏移**；恢复 CUDA 代码时（`a1f9def`）第一件事就是验证「数据布局与当前 GLSL std430 一致」。

**原因**
这是 sidecar 架构里最容易「看起来能跑但结果错」的一层，而且是**静默错误**——不会崩，只会让两侧数字对不上，所以必须用编译期断言钉死而非靠 review。

**引证**
- `codex/019ce57e/0006`（2026-03-13，审查目标包含「粒子/流体到底共享了多少数据布局」）
- `codex/019d1a09/0695`（2026-03-23，文档里专门写了「共享缓冲三方布局一致性」）
- 提交 `a1f9def`（2026-07-10，「`CudaParticleTypes.h` — GL-CUDA 数据布局（带 `static_assert` 校验）」）
- 提交 `48aa321`（2026-07-18，`test(cuda): add CudaPoisonState and ParticleTypes unit tests`）

---

### 4.2 `glBufferStorage(flags=0)` 让 CUDA 写入不跨帧保留

**现象**
2026-03-23，一个极难理解的现象：CUDA 路径下粒子的 **life 不递减**。位置上看起来还在动，但寿命字段读回来永远是初值。

**根因**
`glBufferStorage(flags=0)` 创建的是 immutable buffer，driver 会把它优化成「一次性上传」的语义。CUDA 通过 interop 写进去的数据**不跨帧保留**——当帧看得见，下一帧读回来已经丢了。

**决策**
提交 `2e472fd`：新增 `CreateGPUDynamic` 接口改用 `GL_DYNAMIC_STORAGE_BIT`；`ParticleSystemGPU` / `FluidSystemGPU` 中所有 **CUDA 会写入**的 buffer 改用 `CreateGPUDynamic`；顺手**撤销 `UnmapAll` 里的 `cudaStreamSynchronize`**（不再需要强制同步）。

**原因**
这是「GL 语义与 CUDA 语义的边界在哪里」的经典案例：interop 的写入可见性依赖 GL buffer 的 storage flags，而这条依赖**在 GL 文档里没有为 interop 场景写清楚**。撤销 `cudaStreamSynchronize` 是同一件事的另一面——之前那个同步是为了绕开这个 bug 打的补丁，根因修掉后它就是纯性能损失（每帧一次全流同步）。

**引证**
- 提交 `2e472fd`（2026-03-23，`fix(cuda): 用 GL_DYNAMIC_STORAGE_BIT 修复 CUDA interop 写入不持久化`）

---

### 4.3 CUDA-GL interop 在 `SwapBuffers` 上产生隐式 stall（架构级问题）

**现象**
2026-03-24 → 2026-03-26，一个反复出现的现象：**开启 SPH 后帧时间周期性拉长**，且 `FrameDominantStage=Swap`。日志量化非常干净：`perf_20260326_144720.csv` 里「卡顿窗口」几乎全部落在 `Particle_UsingCuda=1` 且 `SwapBuffers`，**不是** `Map/Unmap/Readback` 的 CPU 开销。

**根因**
所有权交换的隐式性：`cudaGraphicsMapResources` 把 GL 资源所有权转给 CUDA，`Unmap` 再还回去；这个交换是**通过 OpenGL 驱动的内部隐式 flush 实现的**。GL 驱动不知道 CUDA 什么时候真正写完，只能在 `SwapBuffers` 时 stall 等待。GPU 与 180Hz 输出节奏不匹配时，交换缓冲出现回压。排查中先排除了几个假设：不是录屏软件、不是 `Map/Unmap` 的 CPU 时长、不是 `Counter` 回读、不是粒子显存分区交换；`CudaEventElapsedMs` 是否内部同步也被专门查过。

**决策**
判定为**架构选型问题**而非同步写法问题，方向定为：渲染走 Vulkan + 仿真保留 CUDA，用 `External Memory + Timeline Semaphore` 做**显式**同步。落地策略是分阶段最小闭环：先交付独立 `VulkanCudaInteropDemo` 验证链路，再把 interop 核心抽回 `Engine/Platform/CUDA`，最后接主渲染路径的可选分支。**明确保留 OpenGL 回退，不一刀切全引擎迁移。**

**原因**
这条判断的原文很有信息量：**「你的问题不是『同步写法不对』，是架构选错了。」** 这是整个 CUDA 线上唯一一次「放弃修复、改变架构」的决策——在 CUDA-GL interop 的所有权模型里，这个 stall 是设计约束而非 bug，任何写法层面的调优只能缩小而不能消除暴露面。

**引证**
- `codex/019d1f4d/0101`（2026-03-24，日志统计：2501 帧、avg SwapBuffers 14.15ms vs avg SceneRender 0.83ms）
- `codex/019d1f4d/0125`（2026-03-24，VSync 开/关、帧率限制开/关四组对照，坐实 Present 链路抖动）
- `codex/019d1f4d/0267`（2026-03-24，`FrameTime p99 = 120.211 ms`、`SwapBuffers p99 = 114.560 ms`）
- `codex/019d290b/0032`（2026-03-26，核查 `CudaEventElapsedMs` 是否内部同步）
- `codex/019d290b/0074`（2026-03-26，「这是 `SwapBuffers/Present` 的周期性阻塞，不是录屏软件问题，也不是 `Map/Unmap/Readback` 那几项 CPU 开销」）
- `codex/019d290b/0078` / `codex/019d290b/0079`（2026-03-26，「你的问题不是『同步写法不对』，是架构选错了」）
- `codex/019d290b/0487`（2026-03-26，方案总览：渲染切 Vulkan + 仿真留 CUDA + External Memory/Timeline Semaphore）

---

### 4.4 Demo 打通后又被删掉：Vulkan-CUDA external interop 的完整生命周期

**现象**
`VulkanCudaInteropDemo` 从「跑通但黑屏」到「彩色螺旋粒子轨迹」经历了多轮修复：初始化顺序（`CreateDescriptorResources()` 在 `m_CommandPool` 创建之前就 `BeginSingleTimeCommands()`）、点列表点大小未定义、descriptor set 布局不匹配（shader 要 `set=1` UBO + `set=2` sampler，实际只绑了一个 set）。跑通后验收数据正常：9319 帧、`Status` 全 `ok`。

**根因（为什么最终还是删了）**
Demo 证明了机制可行，但它解决的问题（`SwapBuffers` stall）与**主渲染仍是 OpenGL** 的事实冲突：只要 Editor 画面还由 OpenGL 出，CUDA 就必须走 CudaGL 互操作，`vkext` 只能停在「入口 + 回退」的骨架状态。二期计划原文就写着「本期仍保持 Editor 主渲染为 OpenGL，粒子主路径默认继续 `CudaGL`，不做全渲染后端迁移」。

**决策**
2026-04-01 随整个 CUDA 目录一起删除。2026-07-10 恢复 CUDA 时**只恢复了 CudaGL 互操作**，Vulkan-CUDA 互操作与 `VulkanExternal` smoke kernel 没有回来。这条在代码里被注释固化：

> `// CUDA-GL 互操作是当前唯一启用路径。Vulkan-CUDA 互操作与 VulkanExternal smoke kernel 已随 commit a18fd0c（2026-04-01）整体移除——若未来重做再加变体。`

`InteropBackend` 枚举也因此只剩 `CudaGL = 0` 一个值。

**原因**
留着一个「能跑但没人用」的并行后端，会让 `InteropBackend` / `ENGINE_PARTICLE_INTEROP_BACKEND` 这类开关长期处于「有分支、无使用者」的状态——正是 2026-03-31 自审里批评的「A/B 框架让用户选择而不是直接确定正确实现」。删掉是正确的收口。

**引证**
- `codex/019d290b/0411`（2026-03-26，定位初始化顺序 bug：`pAllocateInfo.commandPool = NULL`）
- `codex/019d290b/0422` / `codex/019d290b/0436`（2026-03-26，点列表改小四边形，避免 Vulkan 下点大小未定义）
- `codex/019d290b/0469`（2026-03-26，descriptor set 布局不匹配导致「纯背景」）
- `codex/019d290b/0472` / `codex/019d290b/0485`（2026-03-26，「这次就对了」，彩色螺旋粒子轨迹）
- `codex/019d290b/0714`（2026-03-27，Demo 验收：9319 帧全 ok、时间线同步值校验通过）
- `codex/019d290b/0744`（2026-03-27，二期：保持 Editor 主渲染 OpenGL，不做全渲染后端迁移）
- `codex/019d290b/0808`（2026-03-27，工作区出现异常文件删除，必须停下来的那次事故）
- 代码事实：`ParticleSystemGPU.h` 的 `InteropBackend` 注释

---

## 五、SPH 核函数：GLSL 与 CUDA 的写法差异

### 5.1 三个核函数在两侧的真实形态

**现象（两侧形态）**
GLSL 侧（`sph_density.glsl` / `sph_force.glsl`）各持一份核函数，**都返回向量形式**：`float poly6(float r2, float h)`、`vec3 spikyGrad(vec3 diff, float dist, float h)`（内部完成 `diff/dist` 归一化）、`float viscLaplacian(float dist, float h)`、`float C_spline(float r, float h)`。
CUDA 侧（`CudaSPHPipeline.cu`）用 `__device__ static` 写同样的数学，但签名与形态不同：

```cpp
__device__ static float Poly6(float r2, float h2, float coeff)
__device__ static float SpikyGrad(float r, float h, float coeff)   // 返回标量，只有 (h-r)² 部分
__device__ static float ViscLaplacian(float r, float h, float spikyCoeff)
__device__ static float CSpline(float r, float h)
```

**根因（为什么形态必须不同）**

| 维度 | GLSL | CUDA |
|---|---|---|
| 系数来源 | `uniform u_Poly6Coeff` / `u_SpikyCoeff`，或从 UBO `u_GridParams.z/.w` 取 | 作为函数参数 `coeff` 传入（来自 `SPHParams` 按值传递） |
| `h` 的处理 | 函数内现算 `float h2 = h * h` | `Poly6` 直接收 `h2`，避免重复平方 |
| 向量的位置 | 函数内部归一化后返回 `vec3` | `SpikyGrad` 只返回标量，方向在**调用点**乘 `rx * invR` |
| 内联/常量 | GLSL 编译器内联，`const float PI` | `__device__ static`（内部链接），`constexpr float PI` |

**决策**
**不改形态差异**，改的是「把差异写清楚」：用「GL Compute 与 CUDA Kernel 逐项对照」专题把每个 pass 的等价关系列出来，明确哪些是数学等价、哪些只是工程实现不同（如 `Blelloch scan` 对 `CUB ExclusiveSum`、`MemoryBarrier` 对 `map/unmap + stream`）。

**原因**
强求「两边函数体逐字一致」会伤害性能（CUDA 侧把标量与方向拆开，是为了让 `(h-r)²` 与方向计算分别被复用/外提）。要守住的是**数学等价**，不是**代码同形**。后来的性能优化正是在这个自由度上做的：把 `SpikyGrad` 里重算的 `(h-r)` 与 `ViscLaplacian` 合并、把 `a/b` 改成 `a*(1/b)`——数值差异在 1 ulp 量级，远低于用例容差。

**引证**
- `codex/019d1a09/0677`（2026-03-23，「还差两块关键证据：GPU shader 里的核函数实现，以及 `ParticleSystemGPU` 里实际怎么切 `WCSPH / PCISPH / CUDA` 路径」）
- `codex/019d1a09/0701`（2026-03-23，「把 GL Compute 和 CUDA 做真正的 1:1 对照，不只是说『有两个后端』」）
- `codex/019d1a09/0705`（2026-03-23，《GL Compute 与 CUDA Kernel 逐项对照-粒子管线 SPH 管线》）
- 提交 `2d16e42`（2026-10-02，「`SpikyGrad` 与 `ViscLaplacian` 各自重算的 `(h-r)` 合并」「把 `a/b` 换成 `a*(1/b)`，差异在 1 ulp 量级」）

---

### 5.2 系数是 CPU 预计算的，所以「公式在哪」有三个答案

**现象**
同一个 Poly6 系数在仓库里有三种定义形态：GLSL 的 `uniform`、CUDA 的函数参数、CPU 侧 `SPHKernelMath::Compute()` 的公式。论文里还把它写成第四种样子。

**根因**
系数（`315/(64π h⁹)`、`-45/(π h⁶)`）依赖 `h`，而 `h` 是运行时可调的组件参数。为避免每粒子每帧重算幂运算，系数在 CPU 侧预先算好、再作为 uniform / 参数下发。于是「公式」在代码里只剩**一处真源**（`SPHKernelMath::Compute`），shader 与 kernel 里只有「用」。

**决策**
2026-03-18 把 `SPHKernelMath.h` 从 `SPHCommon.cpp` 提取成 header-only，配 6 个测试用例覆盖系数公式 / 幂一致性 / 小半径稳定性。

**原因 + 一个被记录下来的笔误**
写论文公式图时暴露出真源与实现的不一致：`sph_force.glsl` 里粘性核拉普拉斯写的是 `-u_SpikyCoeff * (h - dist)`；若 `u_SpikyCoeff = -45/(π h⁶)`，则结果为正值。**论文当时写的是负系数，同时又声称该量「恒为非负」——自相矛盾。** 处理方式是「脚本绘图前必须先核对论文公式与实际实现」，并要求统一表述。

**引证**
- `codex/019f79e6/0025`（2026-07-19，「这里尤其要确保『论文公式—GLSL 实现—CUDA 实现』三者一致」）
- `codex/019f79e6/0028`（2026-07-19，指出 `-u_SpikyCoeff * (h - dist)` 与论文「负系数 + 恒为非负」的矛盾）
- 提交 `da12331`（2026-03-18，`SPHKernelMath.h` 提取 + `TestSPHKernel` 6 用例）
- 代码事实：`SPHKernelMath.h` 的 `poly6Coeff = 315/(64π h⁹)`、`spikyCoeff = -45/(π h⁶)`；`sph_density.glsl:80-81` 注释同值

---

### 5.3 论文里那句「`__shared__` 优化」是失实的

**现象**
论文第四章曾写：「仅在内存访问模式上做了 CUDA-specific 优化（如使用 `__shared__` 缓存 cell 索引以减少全局内存访问）」。审查结论是：**对 `Engine/Platform/CUDA/*.cu` 全量 grep 无任何 `__shared__`。**

**根因**
CUDA sidecar 的设计前提就是「1:1 移植对应 GLSL Compute Shader，采用相同线程映射与核函数数学」——为让三后端性能差异**可归因于 API 与运行时本身**，刻意没有引入 CUDA 专属内存优化。这条设计意图被误写成了「做了优化」。

**决策**
删改论文表述为「未引入额外的 CUDA-specific 内存优化，以保证三后端行为严格一致」；并明确区分一个易混谈的点：**Blelloch 消融 kernel 确实用了 `__shared__`，但那不是 SPH 主管线的一部分**，不能拿来当「主管线做了 shared 优化」的证据。

**原因**
这是答辩风险点：一旦被追问「shared 缓存命中率数据」，将无法回答。它也反过来验证了 sidecar 的一个隐性收益——**「没做优化」本身是可辩护的设计决策**（控制变量），前提是文档如实写。

**引证**
- `codex/019d1a09/0701`（2026-03-23，把「哪些是数学等价，哪些只是工程实现差异」写清楚）
- 代码事实：`CudaSPHPipeline.cu:423` 是全目录唯一一处 `__shared__`，位于 `ScanLocalKernel`（Blelloch 消融路径）

---

### 5.4 表面张力：`C_spline` 与「合并进密度 pass」的取舍

**现象**
2026-03-21 加 Akinci 2013 表面张力时，涉及四个文件：`sph_force.glsl`、`sph_pcisph_init.glsl`、`SDFMath.h`、`CudaSPHPipeline.cu`。

**根因**
Akinci 模型需要**表面法线** `n_i = h·Σ (m_j/ρ_j)·∇W_spiky`，而法线与密度用的是同一个邻居循环。若单独开一个 pass 算，就要多一次完整邻域遍历。

**决策**
把表面法线计算**合并进密度 pass**（同一循环内累加 Spiky 梯度），结果写入新 SSBO（binding 8，vec4/particle）；然后在 force / init 里读它算曲率修正项 `f_curvature = -γ·m_j·(n_i - n_j)`。CUDA 路径同步：`DensityKernel` 写法线，`ForceKernel` / `PCISPHInitKernel` 读取。

**原因**
纯收益取舍：省一次 dispatch 与一次全邻域遍历，代价是多一个 SSBO。审稿环节还验证了这个核的数学性质，并记录了一个**已知不连续点**：`C_spline` 在 `q = 0.5` 处左极限 = `coeff × 0.015625`、右极限 = 0，是 Akinci 2013 原始公式的已知设计；由于力使用的是梯度（不涉及这个分支判断），模拟中不影响物理正确性，并有专门用例 `CSpline_KnownDiscontinuityAtHalf` 钉住。

**引证**
- 提交 `6cf61fb`（2026-03-21，`Akinci 2013 表面张力曲率修正项（WCSPH+PCISPH, GLSL+CUDA）`）
- `codex/019d1a09/0695`（2026-03-23，把 `Poly6`/`Spiky`/状态方程/压力力/粘性力/表面张力/刚体 SDF 边界都与 shader 实现对上了）

---

## 六、三后端求解语义对齐：c801216 与 94f6091

### 6.1 第一次对齐（`c801216`）：三处数值语义分叉

**现象**
2026-07-19 首轮三后端短矩阵跑出来，密度完全对不上：WCSPH 末态密度约为 **OpenGL 911、CUDA 66、Vulkan 657**。差距量级远超浮点误差，无法宣称公平加速比。

**根因（三处独立语义分叉）**

1. **CUDA WCSPH**：重复计算了自身密度，但**没有写入/使用与 GLSL 相同的「非负压力」**（GLSL 侧对负压力做 clamp，CUDA 侧没有）。
2. **CUDA PCISPH**：未执行与 GLSL 相同的**压力上限保护**，且后续迭代使用了不同的位置策略。
3. **Vulkan 空间网格**：在两个飞行帧之间**复用了同一个 descriptor pool**，并且从 CPU 直接清零共享计数缓冲——跨帧竞争。

**决策**
提交 `c801216`（`fix(benchmark): 对齐三后端流体求解语义`），改动覆盖 `CudaSPHPipeline.cu` / `FluidSystemGPU.cpp` / `SpatialHashGrid.cpp`，三个方向：

- **PCISPH 迭代策略统一**：CUDA 侧把 `ip.usePredictedPos = (iter == 0) ? 0 : 1` 改成恒 `0`；Vulkan 侧把 `uint32_t usePred = (iter > 0) ? 1u : 0u` 改成 `constexpr uint32_t usePred = 0u`，并删掉 `iter > 0` 时的 `BuildVulkan(predicted=true)` 重建。注释统一写明「所有迭代复用原始位置构建的网格」。
- **Vulkan descriptor pool 按帧槽拆分**：`Ref<VulkanDescriptorPool> Pool` → `Pools[2]`，`ResetFrameResources()` 改为 `Pools[ctx->GetCurrentFrameIndex()]->Reset()`。
- **Vulkan 计数缓冲清零移入 GPU 命令流**：删掉 `m_CellCount->ClearToZero()`（host-visible mapped memcpy），改成 `vkCmdFillBuffer(...)` + `VkBufferMemoryBarrier`（`TRANSFER_WRITE` → `SHADER_READ|SHADER_WRITE`）。

**原因**
三处的共同点是「在参考实现里本来就该这样，只是 CUDA/Vulkan 分支各写各的」。**对齐的方向不是「改到更正确」，而是「改到与基准语义一致」**——benchmark 测的是同一算法的不同实现，不是发明三个算法。代价是 PCISPH 精度：所有迭代复用原始位置的网格，位移超过 `h` 时查格会漏邻居（代价被接受并写进遗留问题）。

**结果**
WCSPH 密度均值 OpenGL 910.568 / CUDA 910.598 / Vulkan 910.569；PCISPH OpenGL 911.151 / CUDA 911.388 / Vulkan 911.151。最大相对偏差约 **0.026%**，属于不同 GPU API/编译器浮点执行顺序可解释的范围。

**引证**
- `codex/019f791d/0376`（2026-07-19，「WCSPH 的末态密度约为 OpenGL 911、CUDA 66、Vulkan 657，差异太大，不能直接拿来宣称公平加速比」）
- `codex/019f791d/0392`（2026-07-19，首批根因三条：CUDA WCSPH 自身密度与非负压力、CUDA PCISPH 压力上限与位置策略、Vulkan descriptor pool 跨帧复用 + CPU 清计数）
- `codex/019f791d/0399`（2026-07-19，对齐后 0.026% 偏差）
- 提交 `c801216`（2026-07-19 16:36，`fix(benchmark): 对齐三后端流体求解语义`）

---

### 6.2 对齐之后仍有分叉：CUDA PCISPH 只在部分规模失配

**现象**
补齐 `c801216` 之后跑正式矩阵，CUDA/PCISPH 出现**非单调的规模相关失配**：

| N | CUDA 平均密度 | OpenGL 基线 | 相对差 | 判定（冻结门槛 0.1%） |
|---:|---:|---:|---:|---|
| 1000 | 911.151 | 911.151 | ~0 | 通过 |
| 5000 | 1662.205 | 1666.915 | 0.28% | **失败** |
| 10000 | 1826.472 | 1826.797 | 0.018% | 通过 |
| 20000 | 1824.794 | 1830.245 | 0.30% | **失败** |
| 50000 | 1996.066 | 2044.572 | 2.37% | **失败** |

**根因（当时只是缩小了范围，还没定根因）**
关键证据来自 Vulkan：Vulkan/PCISPH 在 5000 / 10000 / 20000 / 50000 四个规模上**与 OpenGL 精确一致**（1666.915 / 1826.797 / 1830.245 / 2044.572）。这排除了「公共初态有误」「Vulkan/OpenGL 参考定义有问题」「GPU 时间戳或执行顺序导致统计假象」三个假设，**把失配锁定在 CUDA PCISPH kernel/调度路径**。

**决策（流程上的，比技术更重要）**
不改门槛、不挑数据，让矩阵先跑完：门槛**事先冻结**（0.1% 密度相对容差），超出即判无效、**不事后放宽**；只重跑失败组，已通过的 25 个分组不重跑；保留「修复前」汇总作为对照。

**原因**
偏差在重复之间高度稳定（第 2 次仍为 1996.066），说明是**确定性的算法差异**而非并发/驱动噪声——只有先排除噪声，才敢把「CUDA kernel 路径」定为待查对象；保留修复前汇总，则是为了让正确性门槛能证明自己捕获的是真实错误而非统计脚本问题。

**引证**
- `codex/019f791d/0635`（2026-07-19，「5000 粒子组……相对差约 0.28%，超过已冻结的 0.1% 门槛。这组即使更快也会被判无效」）
- `codex/019f791d/0640` / `codex/019f791d/0645`（2026-07-19，10000 组反而对齐，「5000 组更像特定规模下的数值分叉」；「不是简单的误差随规模单调放大」）
- `codex/019f791d/0656`（2026-07-19，50000 组「偏差约 2.37%，明确不通过」）
- `codex/019f791d/0717` / `codex/019f791d/0734` / `codex/019f791d/0764`（2026-07-19，Vulkan 三个规模与 OpenGL 精确一致，「失配在 CUDA PCISPH kernel/调度路径」）

---

### 6.3 真正的根因：位置积分被做了两次

**现象**
Vulkan 在四个规模上都与 OpenGL 精确一致，只剩 CUDA 偏离；对照两侧 pass 语义后，差异只集中在一处。

**根因**
**两条后端对「位置由谁写、写几次」的理解不同：**

- **GLSL（正确）**：`sph_pcisph_apply.glsl` 在 apply pass 里**把最终预测位置写回粒子**：

  ```glsl
  particles[myParticleIdx].velAndMaxLife.xyz = pcisphData[gid].predictedVelAndDensity.xyz;
  particles[myParticleIdx].posAndLife.xyz    = pcisphData[gid].predictedPosAndPressure.xyz;
  ```

  随后 `fluid_simulate.glsl` 在 `PCISPH_MODE` 下**只读取位置、不再积分**（`pos = particles[idx].posAndLife.xyz;`）。

- **CUDA（错误）**：`PCISPHApplyKernel` **只写了速度**；随后 `FluidSimulateKernel` 用最终速度**又积分了一次位置**。而且 PCISPH 模式下重力已经在 init pass 里叠加过，simulate 里再加一次。

**为什么这个差异会「随规模放大但不单调」（根因续）**
位置积分多一次 → 每步位移偏大 → 高密度/大位移区域的邻居集合偏差 → 密度偏差。偏差幅度取决于该规模下的粒子分布与位移是否刚好跨过 `h` 的临界点，所以出现「5000 失败、10000 通过、20000 又失败」的非单调模式，和矩阵观察完全吻合。

**决策**
提交 `94f6091`（`fix(cuda): 对齐 PCISPH 粒子位置积分`），4 个文件、33 行新增：

1. `PCISPHApplyKernel` 增加 `bool writePosition` 参数；为 true 时把 `predictedPosAndPressure.xyz` 写回 `posAndLife.xyz`。
2. `LaunchPCISPHApply` 接口同步加 `writePosition`。
3. `FluidSimulateKernel` 增加 `pcisphMode` 分支：**PCISPH 模式下不叠加重力、不积分位置**，只做阻尼 + 边界。
4. 调用侧：`FluidSystemGPU` 传 `writePosition = true`；`ParticleSystemGPU` 传 `false`——
   `// 粒子系统的 simulate pass 仍负责位置积分；仅 FluidSystemGPU 使用 PCISPH 预测位置。`

**原因（为什么是「加开关」而不是「统一改成一种」）**
因为**两条入口的既有约定本来就不同**：流体的 simulate 是「纯约束 + 边界」，位置由 apply 交付；粒子的 simulate 一直负责位置积分。强行统一会让粒子路径的行为也跟着变，而粒子管线当时还没纳入 benchmark。所以修法是「**让同一条入口内部自洽，而不是让两条入口互相看齐**」——这也是能把改动压到 4 文件 33 行的原因。修复过程中还撤销过一次自动格式化产生的 500 多行无关变动，以保持提交最小。

**验证链条（这是这段最值得抄的部分）**

1. 用修复前失败的最短组合复现：5000 粒子、120 验证步（耗时短、偏差 0.28% 足够明显）。
2. 修复后同一组合：CUDA 与 OpenGL 平均密度**都是 1666.91542**，偏差从 0.28% 降到几乎为零；CUDA Compute 约 1.96× 加速。
3. 通过后才重跑正式失败组：1000 组 911.151；5000 组 1666.915；10000 组 1826.797；20000 组 1830.245；50000 组五次全为 2044.572（2.37% 偏差消失）。
4. 因数值演化变了，50000 粒子的**旧性能样本全部作废**，不能复用旧耗时。

**引证**
- `codex/019f791d/0775`（2026-07-19，根因原文：「GLSL 的 apply pass 会把『最终预测位置』写回粒子，并让后续 simulate 只做阻尼/边界；CUDA apply 只写了速度，随后 simulate 又用最终速度重新积分位置」）
- `codex/019f791d/0784`（2026-07-19，「同时补齐 apply 的预测位置写回和 simulate 的 PCISPH 模式分支，确保位置只按参考流程更新一次」）
- `codex/019f791d/0829`（2026-07-19，自动格式化产生 500 多行无关变动，只撤销机械改动）
- `codex/019f791d/0834`（2026-07-19，「4 个文件、33 行新增的最小改动」）
- `codex/019f791d/0846`（2026-07-19，针对性回归通过：两端都是 1666.91542）
- `codex/019f791d/0853` / `codex/019f791d/0858` / `codex/019f791d/0867` / `codex/019f791d/0882` / `codex/019f791d/0909`（2026-07-19，1000 / 5000 / 20000 / 50000 逐组恢复参考值）
- `codex/019f791d/0885`（2026-07-19，「由于数值修复改变了每帧位置演化，50000 粒子的旧性能样本也必须全部替换」）
- `codex/019f791d/0913`（2026-07-19，最终汇总 30/30 组有效、150 000 条样本、越界数为 0）
- 提交 `94f6091`（2026-07-19 18:33，`fix(cuda): 对齐 PCISPH 粒子位置积分`）

> **提交号说明**：`5bd5f87`（2026-07-19，英文提交信息）与 `94f6091`（同日，中文提交信息）是**同一份改动**——两者 tree 相同，`94f6091` 是在主线上以中文提交信息重放的结果。语料里记录的是 `5bd5f87`，`git log` 在 `main` 上查到的是 `94f6091`。

---

### 6.4 对齐的第二梯队：刚体碰撞、存活列表、NaN 传播

**现象**
`94f6091` 只是 PCISPH 那一条。2026-08-22 一天内又补齐了三处「GL 早就这么干、CUDA 没跟上」的语义差，现象分别是：粒子被误算/漏算、刚体碰撞只有罚力没有硬投影、NaN 粒子经密度扩散污染整个邻域。

**根因（三条同源）**
三处都是「GL 侧先做对了某一件事，CUDA 侧在移植时漏了」：索引约定没带过来、罚力与硬投影的语义差、以及完全没有 NaN 防护（边界反射对 NaN 比较恒为 false，拦不住）。

**决策（逐条修法）**

**（a）SPH 内核经存活列表间接索引**
CUDA SPH 路径原先把池数组前 `aliveCount` 个直接当活粒子，而死亡回收后活/死粒子在池内**交错**。为 `HashKernel` / `Density` / `Force` / `PCISPH` 全部内核增加可选 `d_alive` 参数，非空时外层经 `pid = d_alive[i]` 取池索引、邻居经 `d_alive[sorted[s]]` 二级间接；流体路径传 `nullptr` 保持原行为。

**（b）WCSPH 刚体碰撞补齐硬投影**
GL 在 `sdf < 0` 时把粒子**硬投影**回表面并消除内向法向速度分量（`sph_force.glsl` 的 Hard projection），CUDA 侧此前只有罚力。`ComputeRigidBodyForce` 改为按引用接收位置/速度，新增 `hardProjection` 开关，投影修正即时写回粒子池并在多刚体迭代间传播；`PCISPHForceKernel` 传 `false`——因为 `sph_pcisph_force.glsl` 迭代期不做投影。

**（c）NaN 粒子按后端语义处理**
分两类：**粒子系统（有生命周期）**检测 `pos/vel/life` 异常即置 `life=0` 入 dead list，由 compact 自然回收（NaN `life` 单独判死，避免绕过全部分支）；**流体（全池常驻）**把异常粒子钳回边界盒中心并清零速度。

**原因（这三条的共同结构）**
全部是「GL 侧先做对了某一件事，CUDA 侧在移植时漏了」。它们的发现方式也不是读代码，而是**先有跨后端数值对照，再回头找差异**——这正是 `c801216` / `94f6091` 建立起来的机制红利。后来还专门加了 `ENGINE_PARTICLE_EQUIV_SMOKE` 自检：同一确定性初始态强制 GL 与 CUDA 各跑 60 帧，对比最大位置/速度偏差。它的判定依据值得记：**原子散射使邻居遍历顺序逐帧不定，逐位一致不可达**，只能按容差判（0.05 m / 0.5 m·s⁻¹）；但结构性分歧（alive-list 误索引、边界力语义差）会在数十帧内放大出 O(1) 级偏差，因此能被稳定捕获。

**引证**
- 提交 `2f71e02`（2026-08-22，`SPH 内核经存活列表间接索引对齐 GL 语义`）
- 提交 `bebf849`（2026-08-22，`WCSPH 刚体碰撞补齐硬投影对齐 GL`）
- 提交 `c331b27`（2026-08-22，`NaN 粒子按后端语义剔除或钳回，阻断邻域传染`）
- 提交 `d76e39e`（2026-08-22，`新增跨后端等价性冒烟自检（ENGINE_PARTICLE_EQUIV_SMOKE）`）
- `codex/019cea1f/0071`（2026-03-14，更早一例同类问题：重构后 `ParticleSystemGPU` 从「只上传有 `RigidBodyComponent` 的实体」变成上传所有碰撞器，语义被悄悄改了）
- `codex/019cea1f/0079` / `codex/019cea1f/0133`（2026-03-14，给共享上传 helper 加过滤模式，只在粒子调用点启用，流体保持「所有碰撞器都参与」）

---

## 七、边界力密度除法：历史记为未修复，实际已修

### 7.1 记忆 vs 代码：这条 P0 已经关掉了

**现象（记忆里怎么写的）**
`.claude` 项目记忆 `sph-known-issues.md` 把它列为 **P0 #1「GLSL vs CUDA WCSPH 边界力密度除法不一致（仍开放）」**：GLSL 是 `(fPressure*warmup + fViscosity + fSurfaceTension) / densityI + fBoundary`（边界力不除密度），而 CUDA 当时把 `+ fBoundary` 也放进了 `/ densityI`。影响是 CUDA 端边界力被密度稀释约 1000 倍（`densityI ≈ restDensity`），对刚体的碰撞响应显著弱于 GLSL 端。

**根因（这条「不一致」是怎么来的）**
CUDA 侧在移植 `sph_force.glsl` 时，把边界力与 SPH 力一起放进了 `/ densityI`；而 GLSL 一直把它当作**直接加速度**加在密度除法之后。两者相差约 ρᵢ 倍（≈1000），所以碰撞响应被稀释。

**真实状态（代码为准）**
**WCSPH 侧已于 2026-08-22 修复**（提交 `24debb1`，`fix(cuda): WCSPH 边界力移出密度除法对齐 GL 语义`）：

```cpp
// 修复后 CudaSPHPipeline.cu:803-808
// 加速度 = (fPressure*warmup + fViscosity + fSurfaceTension)/ρ_i + fBoundary
// 边界碰撞力作为直接加速度不除密度——保证碰撞力足以抵抗高速穿透，
// 与 sph_force.glsl 的 SPH 加速度组装方式一致
float ax = (fpx * warmup + fvx + fsx) / densityI + fbx;
```

GLSL 侧一直是同样的形式（`sph_force.glsl:354`），所以现在两端一致。

**PCISPH 侧：不是 bug，两端本来就一致**
`CudaSPHPipeline.cu:1231-1233` 仍是 `fpx * warmup + fbx / densityI`，`sph_pcisph_force.glsl:291` 也是 `fPressure * warmup + fBoundary / densityI`。`24debb1` 的提交信息明确写了：**「`PCISPHForceKernel` 经核对两端本就一致，不改。」** 原因是 PCISPH 的 `fPressure` 在 `e081de4`（2026-03-21）改造后**已经是加速度量级**（改用 Solenthaler 2009 的 `P/ρ²` 形式并移除了多余的 `/densityI`），所以压力项不再除密度、边界力仍需除密度——这是有意的量纲设计，不是遗漏。

**决策**
文档按代码更正记忆状态，并把这条 P0 从「仍开放」改为「已修（`24debb1`）」；PCISPH 侧标注为「有意设计，非缺陷」。

**原因**
这是「项目记忆会过期」的最好例证，也是本文坚持「代码为准」的原因：`sph-known-issues.md` 抬头写「2026-07-18 审查，2026-07-21 更新」——**记忆停在修复前一个月**。同文件里的 P0 #2（CUDA PCISPH 压力上限）倒是标了「✅ 已修复」并引用 `94f6091`，说明更新是逐条做的、漏了一条。保留演进（2026-07-18 记为未修复 → 2026-08-22 修复）比直接改写更有价值，因为它记录了「记忆本身会腐烂」这件事。

**引证**
- `.claude` 项目记忆 `sph-known-issues.md` P0 #1（2026-07-18 记录，「仍开放」）
- 提交 `24debb1`（2026-08-22 17:23，`fix(cuda): WCSPH 边界力移出密度除法对齐 GL 语义`）
- 提交 `e081de4`（2026-03-21，「`fPressure` 语义从力变为加速度，移除多余的 `/densityI`」）
- 代码事实：`CudaSPHPipeline.cu:803-808`（WCSPH）与 `:1230-1233`（PCISPH）；`sph_force.glsl:352-354`；`sph_pcisph_force.glsl:290-291`

---

### 7.2 这条 bug 为什么能藏四个月

**现象**
这条不一致从 2026-03 的 CUDA SPH 落地一直活到 2026-08，期间跨过了单元测试、三后端语义对齐（`c801216`）、PCISPH 位置积分修复（`94f6091`）、正式 30 组矩阵。

**根因（三层叠加）**

1. **基准场景不触发**。三后端 benchmark 的流体是「全池常驻 + 边界盒」，**没有刚体**；边界力在 `rigidBodyCount == 0` 时恒为零，所以「除以零密度」还是「除以 1000」完全等价——benchmark 的正确性门禁对它**结构性免疫**。
2. **视觉上表现为「弱」而非「错」**。碰撞响应被稀释 1000 倍的结果是粒子穿模/贴不住刚体，而不是 NaN 或飞散，在编辑器里很容易被归因为「参数没调好」。
3. **密度除法这一层没有单测**。SPH 的 26 个数学验证测试覆盖核函数、SDF、压力公式、PCISPH δ——都是**纯数学**；「哪一项该除密度」是**组装语义**，逻辑在 kernel 内部，不在可测试的 header-only 里。

**决策（后来的补强）**
用 `ENGINE_PARTICLE_EQUIV_SMOKE` 做跨后端等价性冒烟——「alive-list 误索引、边界力语义差异等结构性分歧会在数十帧内放大出 O(1) 级偏差」，正是为这类 bug 设计的手段。同时在文档索引里把这条提炼成可复用结论：「CUDA/GL/Vulkan 三后端求解语义必须逐项对齐，任何一处不一致（积分顺序、密度除法、边界力）都会让 benchmark 数据失去可比性」。

**原因**
单靠 benchmark 门禁抓不到它——门禁覆盖的是密度与越界，不覆盖刚体碰撞响应；单靠数学单测也抓不到，因为错的不是公式而是**组装语义**。唯一的通用手段是「跨后端等价性自检 + 结构性分歧的容差判定」。

**引证**
- 提交 `d76e39e`（2026-08-22，等价性冒烟自检，「现有 A/B 框架只做逐帧后端轮换比计时，无法发现 GL/CUDA 语义分歧」）
- `claude-code/ses_2bbf/0000`（2026-03-31，批评「测试只覆盖了基础容器，核心模块（渲染管线、物理碰撞、SPH、CUDA 互操作）没有单元测试」）
- `claude-code/ses_2bbe/0000`（2026-03-31，规划补测试时列入的优先级模块：反射、序列化、物理碰撞、SPH 核函数、资源加载）

---

## 八、邻居搜索、空间哈希网格与排序（含 Blelloch / CUB 消融）

### 8.1 三段式结构：`Hash → Count → Prefix Sum → Scatter`

**现象**
`SpatialHashGrid` 不是一次性排序，而是三段（GL 侧三个 compute pass，CUDA 侧是一个合并入口内部五个步骤）。

**根因**
GPU 上做邻居搜索必须先得到「每个格子里有哪些粒子」的**连续区间**。而连续区间需要前缀和，前缀和需要先统计每格计数——三级依赖，无法合并。

**决策**
CUDA 侧把网格构建拆成阶段级入口（提交 `04355ed`）：`SPHGridClear` / `SPHGridHash` / `SPHGridScan` / `SPHGridScatter`，供 `sph_bench` 微基准**逐阶段 CUDA Event 计时**；`LaunchSPHGridBuild` 保留原签名，内部改为依次组合调用，launch 配置（`blockCells`/`blockParts`、`blockDim=256`）、CUB/Blelloch 分支、`CUDA_CHECK_KERNEL` 检查点与原先逐条一致。

**原因（一个被明确记录下来的副作用）**
拆开是为了定位「到底是哪一步慢」。但拆开之后发现一个更基础的事实：**这套管线的输出位级不可复现**——`ScatterKernel` 的 `atomicAdd` 使同格内粒子顺序每次运行都可能不同，进而改变浮点求和顺序。实测同一二进制连跑三次得到三个不同 `StateHash`（`0x5a3d1d65…` / `0x6a20d12e…` / `0x012a4401…`）。因此**不能用 `StateHash` 判等**，只能改用统计量（`meanDensity` / `maxDensityError`）。这条直接决定了后面所有正确性门禁都必须用**数值容差**，且容差必须先用「同一构建多次运行」实测标定。

**引证**
- 提交 `04355ed`（2026-10-01，`refactor(cuda): 拆分 LaunchSPHGridBuild 为阶段级入口`，含「不能用 `StateHash` 判等」的完整论证）
- `codex/019d1a09/0689`（2026-03-23，「会把 `kernel`、`prefix sum`、`predicted position`、`GL-CUDA interop` 这些关键点都写到」）
- `codex/019d1a09/0695`（2026-03-23，「把 `Hash → Count → Prefix Sum → Scatter` 三段拆开了，说明了为什么 `CellStart` 在 scatter 后变成『end 指针』，并把 `begin = end - count` 的查询语义讲透了」）

---

### 8.2 `cellSize` 从 `2h` 收紧为 `h`：8 倍无效遍历的消除

**现象**
27 邻域 stencil 在 `cellSize = 2h` 时，扫描体积是 `(6h)³ = 216h³`，而实际搜索半径只有 `h`。

**根因**
`2h` 是保守取值（保证 27 格一定覆盖半径 `h`），但代价是**每格都远大于核半径**，多数扫描到的格子里根本没有候选粒子。

**决策**
提交 `7c6c746`：`cellSize` 从 `2h` 收紧为 `h`，**三后端（GL/CUDA/Vulkan）同步修改**以保持对比公平。

**原因（为什么 `h` 仍然安全，代价是什么）**
安全性：27-cell stencil 在 `cellSize = h` 下仍完整覆盖搜索半径 `h`（轴向邻居偏移 ≤ `h = cellSize`），距离过滤不变，物理结果与 `2h` 版本一致。收益：扫描体积 `216h³ → 27h³`，**消除约 8 倍无效遍历**。代价：网格世界覆盖从 `±12.8m` 缩至 `±3.2m`——当前实验边界盒 `±2m` 仍在界内，但**余量显著收窄**，这条必须与 `cellSize` 修改联动描述，否则论文里的数字对不上。

**引证**
- 提交 `7c6c746`（2026-08-22，`perf(sph): 空间网格 cellSize 从 2h 收紧为 h，消除 27 邻域冗余扫描`）
- 代码事实：`docs/thesis/review-response-checklist.md` 第 7 条要求「此条必须与 cellSize 修改联动描述，否则数字对不上」

---

### 8.3 环形哈希的假邻居：真实存在但当前配置安全

**现象**
空间网格索引用模运算回绕（`((cell % G) + G) % G`），当粒子坐标超出 `±G·cellSize/2` 时，远端粒子会**映射回网格内部**产生假邻居。

**根因**
用取模实现环形哈希、用固定大小数组覆盖无限空间——超出范围就发生别名。

**决策**
不改实现（改起来要引入域偏移或防御性 clamp，成本不小），改为**在论文局限性里如实声明**并给出余量：`cellSize = h = 0.1`、`G = 64` 时约 `±3.2m`，实验边界盒 `[-2,2]³` 远小于该阈值，不会触发；场景尺度放大后需增加防御性 clamp 或域偏移。

**原因 + 一个更严的守恒条件**
WCSPH force 阶段做「逐格 AABB-球 相交剔除」时，第一版注释写的前提是「粒子云在任一轴向上的跨度小于 `gridSize` 个 cell」——这条**不存在**。正确性约束与粒子分布无关，是纯网格几何条件：

```
(gridSize - 2) * cell_size >= h
```

推导：设某轴偏移 `d ∈ {-1,0,1}`，剔除按**几何格** `g+d` 的盒子判定，但该哈希桶里除 `g+d` 的粒子外还混有 `g+d±G`、`g+d±2G`… 的混叠粒子；这些粒子在该轴上的距离必然至少是 `(G-2)·cs`。于是只要该条件成立，混叠粒子的 `r2 >= h2`、贡献恒为 0，跳过是精确的。本仓库 `G=64`、`cell_size = h` → `(G-2)·cs = 6.2h`，**余量 6.2 倍**。守卫也从 `gridSize >= 3` 改成显式表达该不变量（保留 `gridSize >= 3` 是因为 `gridSize` 是 `uint32_t`，`G-2` 下溢会变成巨大正数把条件误判为成立）。

**引证**
- 提交 `2d16e42`（2026-10-02，逐格 AABB-球剔除，「`cell_size == h` 时平均只有 20.6/27 格相交」）
- 提交 `aaadb21`（2026-10-02，`fix(cuda): 修正 AABB 剔除的前提注释，并把守卫改成真正的安全条件`，含上述推导与 7 个配置的复刻核对）
- 代码事实：`docs/thesis/review-response-checklist.md` 第 7 条（环形哈希假邻居的局限性声明）

---

### 8.4 前缀和：CUB `DeviceScan` 与手写三 pass Blelloch（含单 workgroup 上限）

**现象（两条实现的真实差异）**

| 维度 | OpenGL / Vulkan | CUDA 默认 |
|---|---|---|
| 算法 | 手写三 pass Blelloch | `cub::DeviceScan::ExclusiveSum`（decoupled lookback） |
| 代码量 | `grid_prefix_sum.glsl` 一个 shader + 三个 mode | 三行调用 |
| 共享内存 | `shared uint temp[512]` + 3 次 `barrier()` | CUB 内部实现 |
| 上限 | 单 workgroup 扫 512 个块和 | 无此限制 |

**根因（这条差异后来成了审稿人的攻击点）**
CUDA 用了 CUB 这种「生态工具链自带的高性能实现」，而 GL 侧是手写算法。于是 CUDA 相对 OpenGL 的加速比里，有相当一部分来自**前缀和算法实现质量的差异**，而非 CUDA API 本身的执行效率——**混淆变量未剥离**。

**决策（消融开关）**
提交 `a021ad9`：新增 `ENGINE_CUDA_SCAN=blelloch`，把 `grid_prefix_sum.glsl` 的三 pass Blelloch **1:1 移植**为 CUDA kernel（256 线程 + `shared temp[512]`，`constexpr uint32_t kScanBlockSize = 512`），Grid Build 的 exclusive scan 可切换到它；默认仍 `cub`（零回归）。`d_blockSums` 辅助缓冲随 `SPHContext` 分配（`ceil(G³/512)`，`gridSize = 64` 时恰 512 个块和）。仓库里 `benchmark/run_pipeline.ps1 -CudaScan blelloch -Name ablation_blelloch` 就是这组的入口。

**原因 + 一个「恰好压线」的隐患**
这是唯一一个「主动引入一个更慢的实现」的提交，动机纯粹是为了**能说清楚加速比从哪来**——所以 Blelloch 路径必须严格复刻 GLSL 的 block 尺寸与共享内存布局，而不是写一个「CUDA 风格更优的 Blelloch」。
顺带暴露了单 workgroup 上限：`gridSize = 64` → `G³ = 262144` → `numBlocks = 512`，**恰好压线**。一旦网格调大（如 `gridSize = 128`）就会静默截断产出错误前缀和。`5d66370` 因此在 GL 侧加 `ENGINE_CORE_RELEASE_ASSERT`、CUDA 侧按约定 `PoisonCuda` 回退——「恰好压线」是最危险的状态：当前所有测试都通过，下一个改动就静默出错。

**引证**
- `claude-code/c890185e/0001`（2026-08-22，审稿意见原文：「CUDA 路径采用了 CUB 库的高性能 `DeviceScan::ExclusiveSum`，而 OpenGL 路径使用的是 3-pass 的自定义 GLSL 前缀和……论文未对此变量进行控制与剥离分析」）
- 提交 `a021ad9`（2026-08-22，`feat(cuda): 新增三 pass Blelloch 前缀和消融开关（ENGINE_CUDA_SCAN）`）
- 提交 `5d66370`（2026-08-22，`fix(renderer): 前缀和单 workgroup 扫描超限显式拦截`）
- 代码事实：`CudaSPHPipeline.cu` 文件头注释与 `LaunchBlellochExclusiveScan` 的 `if (numBlocks > kScanBlockSize)` → `PoisonCuda(...)`

---

### 8.5 消融数据本身：数字对得上，但「逐位一致」这句话对不上

**现象**
`results_ablation_cub/` 与 `results_ablation_blelloch/` 各含 `cuda_wcsph_1000.csv` / `cuda_pcisph_1000.csv` / `raw_results.csv` / `summary.csv`（N=1000、6 次 PCISPH 迭代、20 个有效样本）。

摘要值（`summary.csv`）：

| 变体 | Solver | Mean_ms | StdDev_ms | MeanDensity | StateHash |
|---|---|---:|---:|---:|---|
| CUB | WCSPH | **0.1757** | 0.0131 | 910.583492 | `0xc7d5cf341b8dd5f6` |
| Blelloch | WCSPH | **0.2586** | 0.1324 | 910.602085 | `0x0bee537cc6d282ed` |
| CUB | PCISPH | **0.9436** | 0.1547 | 911.150956 | `0xf81ac98965943268` |
| Blelloch | PCISPH | **1.5387** | 0.5009 | 911.150959 | `0x13b82a2a93fac041` |

**数字核对**
- WCSPH：`0.2586 / 0.1757 ≈ 1.472` → CUB 快约 **47%**。
- PCISPH：`1.5387 / 0.9436 ≈ 1.630` → CUB 快约 **63%**。

这两个数字与论文修改清单里「CUB 在 WCSPH/PCISPH 上分别快约 47%/63%」**完全对得上**。

**但「输出逐位一致」这句话在数据上不成立**
论文修改清单里写的是「两者输出**逐位一致（StateHash 相同）**」。实测两个目录的 `StateHash` **全部不同**：WCSPH `0xc7d5cf…` vs `0x0bee53…`；PCISPH `0xf81ac9…` vs `0x13b82a…`。密度也有末位差：WCSPH 910.583 对 910.602（相对差约 2e-5），PCISPH 911.150956 对 911.150959（相对差约 3e-9）。

**根因（两边都是同一个原因）**
`04355ed` 已经证明 `StateHash` **不是**一个可用于判等的量：`ScatterKernel` 的 `atomicAdd` 让同格内粒子顺序每次运行都不同，浮点求和顺序随之变化，所以 hash 必然不同。**甚至同一二进制连跑三次都会得到三个不同 hash。** 因此「StateHash 相同」既不可能通过验证，也不能作为等价性论据。

**决策（推荐口径）**
把证据从「hash 相同」改成「**密度统计量在容差内一致**」：WCSPH 相对差 2e-5、PCISPH 相对差 3e-9，都远低于 0.2% 门槛。这既保留了「物理结果等价、差异来自浮点求和顺序」的结论，又不会给答辩留一个「你凭什么说 hash 相同」的空门。

**原因（为什么这一条值得写进文档）**
这是「文档措辞与实测数据之间的小偏差」的典型：结论（算法等价、加速比中有 CUB 贡献）成立，但**支撑证据用错了量**。而且这个错误是可自查的——只要打开 `results_ablation_*/summary.csv` 看一眼 `StateHash` 列就会发现。它说明：**结论正确不代表证据正确**，写进论文的每一个判据都应当能对着原始 CSV 复现。

**引证**
- 数据事实：`results_ablation_cub/summary.csv`、`results_ablation_blelloch/summary.csv`（Mean_ms / MeanDensity / StateHash 各列）
- 提交 `04355ed`（2026-10-01，「不能用 `StateHash` 判等。实测同一二进制连跑三次得到三个不同 hash……改用统计量判等」）
- 提交 `a021ad9`（2026-08-22，消融开关本体）

---

## 九、性能与一致性的权衡：哪些优化被放弃、为什么

**现象 / 根因（一句话版）**
CUDA sidecar 里出现过三处「能跑但代价不明」的东西：一条自证可行的 Vulkan-CUDA 互操作线、一套为现场演示而生的 A/B 框架、以及一个为对齐而牺牲精度的迭代策略。它们的共同根因是「**能力已经做出来了，但它服务的场景与当前架构前提不符**」。

**决策**：**已经放弃的三条**，以及各自的原因：

- **Vulkan-CUDA external interop 整条线**（见 4.4）：它解决的是 OpenGL 出图时的 stall，而主渲染没切 Vulkan，前提不成立。留下「能跑但没人用」的并行后端只会让开关长期处于「有分支、无使用者」状态。
- **把「奇偶帧自动交替后端」当论文数据**：`ParticleSystemGPU` 里那套 A/B 框架（`ENGINE_PARTICLE_AB_FORCE_GL` 环境变量、UI 开关、`ABConfigSource` 来源追踪、「偶数帧跑 CUDA、奇数帧跑 GL」）是**现场演示**用的。拿去做论文数据会引入「同一帧里两条路径互相影响」的污染，所以正式数据一律改成「同一可执行文件分三次独立运行 + 相同确定性初态 + 合并 CSV」。
- **PCISPH 迭代用预测位置重建网格**（见 6.1）：为对齐牺牲精度，详见 9.1。

**原因**
这是三分法：**交互演示要「看得见的对比」，实验测量要「互不干扰的独立运行」**，而精度与可比性在 benchmark 里不可兼得——用同一套机制满足多个场景，必然每个都不达标。

**引证**
- `claude-code/ses_2bbf/0000`（2026-03-31，批评原文：「`ParticleSystemGPU` 里有完整的 A/B 测试框架（环境变量、UI 开关、默认值、来源追踪），认为应该直接确定正确实现而不是让用户选择」）
- `codex/019f791d/0049`（2026-07-19，「现有『奇偶帧自动交替』只保留作现场演示，不作为论文数据」）
- `codex/019f791d/0051`（2026-07-19，最终实验架构：三种后端分别独立启动）

---

### 9.1 放弃：PCISPH 迭代用预测位置重建网格（为了对齐，牺牲精度）

**现象**
`c801216` 之前，CUDA 与 Vulkan 在 PCISPH 迭代 `iter > 0` 时会用预测位置**重建**空间网格，而 OpenGL 基准不重建——三条实现各跑各的，无法比较。

**根因**
「重建网格」在物理上更准（位移大时查格不漏邻居），但它是一个**算法差异**而非实现差异，混进 benchmark 就变成了混淆变量。

**决策**
把 CUDA 与 Vulkan 的 `usePredictedPos` 全部改为恒 `0`：

```cpp
// 与 OpenGL 基准路径一致：所有迭代复用原始位置构建的网格。
ip.usePredictedPos = 0;
```

**代价（明确记录，不退让）+ 原因**
所有迭代复用同一个 grid（基于原始位置构建），Density 和 Force 用原始位置做 cell 查找；当实际位移 > `smoothingRadius` 时会漏真正邻居，密度误差累积。小 `dt` 通常安全，大 `dt`/高速场景精度下降。**原因是对 benchmark 而言「可比」优先于「更准」**——若允许 CUDA 重建而 GL 不重建，测出来的就是两个不同算法。这条代价还在 `90317ed` 里留下一个守卫：PCISPH force 复用 AABB 剔除时必须显式加 `!ip.usePredictedPos`，因为「本 kernel 的 cell 查找恒用原始位置、而距离计算在 `usePredictedPos` 时改用预测位置，两者一旦不同，格盒就不再是邻居位置的界、剔除会漏掉真实邻居」。

**引证**
- 提交 `c801216`（2026-07-19，三后端统一 `usePredictedPos = 0`）
- 提交 `90317ed`（2026-10-03，PCISPH force 复用剔除时显式加 `!ip.usePredictedPos` 守卫）
- 代码事实：`FluidSystemGPU.cpp:1034-1036` 与 `ParticleSystemGPU.cpp:976-978` 的注释

---

### 9.2 折中：AABB 剔除只在安全条件下开启

**现象**
逐格 AABB-球剔除能省掉大量无效邻居读取，但它的正确性依赖一个几何前提；第一版把这个前提写成了「粒子云跨度小于 `gridSize` 个 cell」。

**根因**
「这条前提不存在」——剔除的正确性约束与粒子分布无关，是纯网格几何条件 `(gridSize-2)·cell_size >= h`（推导见 8.3）。前提写错，注释与代码守卫就都错了。

**决策**
把前提写成**可执行的布尔条件**而不是注释（见 8.3）：

```cpp
cullable = (p.gridSize >= 3) && ((float)(p.gridSize - 2) * cs >= h)
```

**原因**
优化被记录为「行为等价的 no-op」（本仓库所有用例仍是 `cullable = true`），验证方式是「冒烟跑 `kernel_wcsph_50k`，`force.min_ms = 0.5806 ms`，与第一轮 PASS 时的候选值完全相同（若剔除被误关，该值会回到基线 0.7552）」。这种「用性能数字反过来验证优化是否真的生效」的手法值得记下来——它比读代码可靠。

**引证**
- 提交 `aaadb21`（2026-10-02，守卫改成真正的安全条件，「行为影响：本仓库所有用例仍是 `cullable = true`，即行为等价的 no-op」）

---

### 9.3 被接受的性能收益记录（供对照「什么值得做」）

**现象**
优化不是都值得做：同一套手法在 WCSPH 上收益明显，搬到 PCISPH 上却接近噪声。

| 优化 | 收益 | 判定 |
|---|---|---|
| 逐格 AABB-球剔除 + 互作用去重（WCSPH force） | 50k: `0.7552 → 0.5806 ms`（−23.1%）；10k: `0.1044 → 0.0860 ms`（−17.6%） | **PASS** |
| 同两招搬到 PCISPH force | 50k: `0.9702 → 0.9042 ms`（1.073×）；10k: 1.019× | 50k **PASS**、10k **UNCHANGED** |
| `cellSize` 2h → h | 扫描体积 `216h³ → 27h³`，约 8 倍无效遍历消除 | 采纳（代价：覆盖 `±12.8m → ±3.2m`） |

**根因**
PCISPH 那轮收益只有 WCSPH 的 1/3.7 与 1/9.3——因为「PCISPH force 每个候选只算压力一项、读数量远少于 WCSPH 的压力+粘性+表面张力，被剔除候选能省下的绝对工作量本来就小」。

**决策**
只把「读得多、算得重」的阶段（WCSPH force）作为优化重点；PCISPH force 的同类改动保留但标注为「与噪声地板同级」，不作为收益论据。

**原因（一个必须一起记的方法论）**
该轮未改动的 `pcisph_init` / `pcisph_density` / `density` 也读作 1.03~1.04，「即本会话整体比基线快约 2~3%，总分越带有一部分来自该偏移而非代码收益」——测量者主动标注了归因污染。**收益数字必须配一份「未改动阶段」的对照读数**，否则无法区分代码收益与环境漂移。

**引证**
- 提交 `2d16e42`（2026-10-02，WCSPH force 优化与实测数字）
- 提交 `90317ed`（2026-10-03，PCISPH force 优化、量级解释与「整体偏移 2~3%」的自省）
- 提交 `7c6c746`（2026-08-22，`cellSize` 收紧）

---

## 十、三后端 benchmark 与 CUDA 加速结论

### 10.1 「请求后端」与「实际后端」必须分开

**现象**
早期 CUDA 初始化失败会**静默落回 OpenGL**，然后那一组数据被标成 `CUDA`。

**根因**
回退机制（3.1）在交互场景是正确的，在测量场景是致命的——它把「CUDA 没跑起来」变成了「CUDA 跑了但慢」。

**决策**
拆分两个概念：普通编辑器继续允许 CUDA 失败后回退；benchmark 显式请求 CUDA 时，一旦初始化或运行失败就**终止该组**，绝不静默落回 OpenGL 并产生错误标签。运行器会以非零状态结束，该组不会被误标成 CUDA 成绩。

**原因**
这是「可信跑分的第一道门槛」。它也是 3.5 那条争议的实际解法：不是削弱中毒，而是**在测量场景里禁止吞掉失败**。

**引证**
- `codex/019f791d/0087`（2026-07-19，「绝不能静默落回 OpenGL 并产生错误标签。这是可信跑分的第一道门槛」）
- `codex/019f791d/0653`（2026-07-19，「一旦回退，运行器会以非零状态结束，该组不会被误标成 CUDA 成绩」）

---

### 10.2 计时：两个坑

**现象（坑一）**
CUDA/PCISPH 在矩阵里耗时明显高于预期，但不是算不动——程序一直等不到「有效样本」。

**根因（坑一）**
非阻塞 CUDA 事件只有两个槽位；在较长的 PCISPH 帧里，结果还没读出就被下一轮覆盖。这和 OpenGL 侧刚修好的「查询槽覆盖」是同一类问题。

**决策（坑一）**
**只在离线 benchmark 开启阻塞读取**，普通编辑器仍保持异步，不牺牲交互帧率。

**现象（坑二）**
计时修好之后暴露出更严重的问题：CUDA/PCISPH 的密度结果读出来均值恒为 0。

**根因（坑二）**
密度**没有写回粒子公共字段**，回读拿到的是未初始化数据——这会让论文里的正确性对比完全失真（而且不会报错）。

**决策（坑二）**
把 CUDA PCISPH 的最终预测密度同步回统一粒子结构；回归后密度均值从错误的 0 恢复到约 941。

**原因（统一口径的规则）**
OpenGL 只在查询真正返回新结果时发布样本，CUDA 也只在事件完成后发布；CUDA 内核时间用非阻塞事件，**`Map/Unmap` 的主机 API 开销单列**，不混进 `Compute_ms`。两条坑的共同教训是：**计时器本身也会撒谎**，所以「样本有效性」必须由生产侧（而不是消费侧）保证。

**引证**
- `codex/019f791d/0294`（2026-07-19，「非阻塞 CUDA 事件只有两个槽位；在较长的 PCISPH 帧里，结果还没读出就被下一轮覆盖」）
- `codex/019f791d/0308`（2026-07-19，「只在离线 benchmark 开启阻塞读取，普通编辑器仍保持异步」）
- `codex/019f791d/0323`（2026-07-19，「CUDA/PCISPH 的密度结果没有写回粒子公共字段，CSV 显示均值为 0」）
- `codex/019f791d/0335`（2026-07-19，「密度均值从错误的 0 恢复到约 941」）
- `codex/019f791d/0126`（2026-07-19，「OpenGL 只在查询真正返回新结果时发布样本，CUDA 也只在事件完成后发布」）
- `codex/019f791d/0162`（2026-07-19，「CUDA 内核时间仍用非阻塞事件，Map/Unmap 主机 API 开销单列，不会混进 Compute_ms」）
- 提交 `2084757`（2026-07-19，`fix(benchmark): 稳定 CUDA 流体计时样本`）

---

### 10.3 正确性验证：固定 120 步 + 越界门禁

**现象**
早期门禁只查 NaN/Inf，于是出现「耗时很快但粒子已经飞出边界盒」的组被当成有效成绩；同时三条后端的查询延迟不同，导致「同一组数据其实是在不同模拟步数上比较密度」。

**根因**
① 数值发散常常**先表现为越界而不是 NaN**，只查 NaN 会漏；② 性能采样与正确性验证混在同一条时间轴上，各后端查询延迟差异直接变成了比较误差。

**决策**
- 正确性流程单独固定为 **120 个模拟步**：性能采样结束后先同步并重新上传初态，再逐帧执行验证，最后同步回读。
- 初态必须**确定性**：新增 `FluidBenchmarkData`，按固定参数生成可复现的粒子位置/速度，基准模式下直接装载，消除逐帧发射和随机扰动的影响。
- 门禁三层：NaN/Inf → 越界粒子数非零即无效 → 密度相对容差（先用「同一构建多次运行」标定）。

**原因**
`06f832b` 的教训是：让「看起来很快」的坏组进入统计，比让程序崩掉更危险——因为它会静默污染结论。加越界门禁后，`run_matrix.ps1` 对单组结果立即报错，`summarize.py` 在汇总时二次过滤，「确保旧结果或手工拷贝数据无法绕过校验」。

**引证**
- `codex/019f791d/0195`（2026-07-19，120 步正确性流程的设计原话）
- 提交 `66b3117`（2026-07-19，`feat(benchmark): 生成确定性的流体初始状态`）
- 提交 `06f832b`（2026-07-19，`fix(benchmark): 拒绝越界的流体状态结果`）
- `codex/019f791d/0411`（2026-07-19，「0.1% 密度相对容差下六组都满足正确性门槛」）
- `codex/019f791d/0217`（2026-07-19，「加速比默认留空，必须在短测后显式给出冻结的密度相对容差，避免先有结论再放宽门槛」）

---

### 10.4 最终结论与后续数据版本

**现象**
2026-07-19 跑完 30 组「后端 × 求解器 × 粒子规模」（每组 5 次独立运行、150 000 条有效计时样本、30/30 通过正确性与边界检查），CUDA 相对 OpenGL 的 Compute 加速比为 **WCSPH `1.326×–1.848×`、PCISPH `1.33×–1.76×`**。

**根因（为什么后来的数字又变了）**
后续几轮修复改写了数值与耗时：Vulkan host-visible → device-local、`cellSize` 2h→h、互操作合并、`24debb1` / `2f71e02` / `bebf849` / `c331b27` 这批语义对齐，以及 `2d16e42` / `90317ed` 的 kernel 优化。于是同一仓库里现在有三组互不相同的数字：本文引的 2026-07-19 版、`docs/thesis/review-response-checklist.md` 的 `results_v2` 表（WCSPH `1.14×–2.09×`、PCISPH `1.23×–1.44×`）、以及最新的 `results_v3/run_20260831_110725/summary.csv`（CUDA PCISPH `1.27×–1.45×`、WCSPH `0.98×–1.69×`）。

**决策**
文档与论文一律标注**数据版本与构建 commit**，不混合不同版本的数字；`results_v2` / `results_v3` / `results_ablation_*` 各自独立存在、不互相覆盖。

**原因**
这是「性能结论必须可复现」的硬要求。同一份论文里混用两版数据，会出现「同一张表里 CUDA 在不同规模上的加速比趋势互相矛盾」这种无法解释的现象。

**引证**
- `codex/019f791d/0913`（2026-07-19，「30/30 组正确性有效、150,000 条样本、越界数为 0」）
- `codex/019f791d/0918`（2026-07-19，「CUDA 的正式 Compute 加速比范围约为 WCSPH 1.33–1.85×、PCISPH 1.62–1.76×」）
- `codex/019f791d/0986`（2026-07-19，收尾汇总：WCSPH `1.326×–1.848×`）
- `claude-code/c890185e/0001`（2026-08-22，审稿意见触发的后续修复批次）
- 数据事实：`results_v3/run_20260831_110725/summary.csv`、`docs/thesis/review-response-checklist.md` 第 8 节的 `results_v2` 表

---

## 十一、遗留问题

按「是否仍然存在」分三类。**代码为准**：以下判定均对当前 `main` 的 `Engine/Platform/CUDA/` 与 `assets/shaders/sph_*.glsl` 复核过。

> **本节性质说明**：11.1 是**已关闭项**（列出仅为纠正历史文档里「仍开放」的过时记述）；11.2 与 11.3 是**至今仍未解决**的项，逐条给出当前处置与未关闭原因。

### 11.1 已修复（但历史文档里仍写着未修）

**现象**
`.claude` 项目记忆与论文清单里有多条「仍开放」记录，实际代码已经修掉。

**根因**
项目记忆是逐条手工更新的（2026-07-18 记录、07-21 更新），后续 08-22 的修复批次没有回写，于是状态滞后一个月。

**决策**
以代码为准逐条复核，把结论列成下表；不删历史记录，保留演进。

**原因**
「记忆会过期」比「没有记忆」更危险——过期的 P0 会让人花时间去修一个不存在的问题，或反过来误判当前实现的可靠性。

| 项 | 历史记录 | 当前状态 |
|---|---|---|
| WCSPH 边界力密度除法不一致 | `.claude` 记忆 `sph-known-issues.md` P0 #1「仍开放」（2026-07-18） | **已修**：`24debb1`（2026-08-22）。PCISPH 侧两端本来就一致，非缺陷 |
| CUDA PCISPH 压力上限缺失 | 同上 P0 #2 | **已修**：`94f6091` / `c801216` 批次 |
| CUDA PCISPH 位置重复积分 | 未单独记录 | **已修**：`94f6091`（2026-07-19），5000/20000/50000 三组全部恢复参考值 |
| CUDA 单 workgroup 扫描超限静默截断 | 未记录 | **已修**：`5d66370`（2026-08-22），GL 断言 + CUDA 中毒回退 |
| CUDA spiky 前提注释错误 | 未记录 | **已修**：`aaadb21`（2026-10-02），守卫改为 `(G-2)·cs >= h` |

**引证**
- `.claude` 项目记忆 `sph-known-issues.md`（2026-07-18 记录、07-21 更新，P0 #1「仍开放」）
- 提交 `24debb1` / `94f6091` / `c801216` / `5d66370` / `aaadb21`（对应上表各行）
- 代码事实：`CudaSPHPipeline.cu:803-808`（WCSPH 边界力已移出密度除法）

### 11.2 至今仍未解决（代码层面仍是开放状态）

**现象**
以下六项在当前 `main` 上都能直接观察到，且都没有修复提交。

**根因 / 现状（逐条）**

- **（a）中毒单向不可恢复**：`CudaPoisonState` 是单例 sticky 标志，生产代码没有重置入口（只有 `Internal_ResetPoisonForTests()`）。一次驱动不兼容（如 PTX toolchain 不匹配）会让整个会话期间的 CUDA 路径永久失效，即使驱动已更新。**当前处置：接受为已知代价**，README 写明「更新驱动后可恢复」——但「恢复」指的是重启进程。
- **（b）A/B 框架仍在**：`ParticleSystemGPU` 的 `ENGINE_PARTICLE_AB_FORCE_GL` + UI 开关 + `ABConfigSource` 来源追踪 + 奇偶帧自动交替仍在代码里（`ResolveParticleABConfigSnapshot` / `TickAutoAlternate`）。2026-03-31 的批评（「应该直接确定正确实现而不是让用户选择」）**没有采纳**，它现在的定位是「现场演示工具」，但代码上没有与 benchmark 路径隔离。
- **（c）PCISPH 迭代复用初始网格**：`c801216` 刻意统一为 `usePredictedPos = 0`。位移 > `smoothingRadius` 时 cell 查找会漏邻居、密度误差累积；小 `dt` 安全，大 `dt`/高速场景精度下降——**为可比性牺牲精度**的有意选择。
- **（d）死亡粒子污染 SPH 邻域搜索（流体路径）**：`FluidSystemGPU` 无 compact pass，SPH 始终 dispatch `m_ParticleCount` 个线程。`ParticleLifetime > 0` 且 `EmitRate > 0` 时，死亡粒子（位置在发射器原点）参与所有邻域搜索、贡献虚假密度。默认配置（`ParticleLifetime = 0`）下不触发。粒子路径已由 `2f71e02` 修掉，**流体路径未修**。
- **（e）环形哈希假邻居**：见 8.3。当前 `G=64`、`cellSize=h=0.1` → 覆盖 `±3.2m`，实验盒 `±2m` 安全；场景放大后需防御性 clamp 或域偏移。
- **（f）CUDA-GL interop 的隐式 barrier 未量化**：`cudaGraphicsMapResources` / `UnmapResources` 会向驱动提交隐式 pipeline barrier，可能在后续 GL 命令流里表现为渲染管线停顿。互操作耗时是**CPU 墙钟**包裹这两个调用的时长，**不包含** GPU 侧停顿。要彻底量化需 Nsight Systems 对照抓取。
- **（g）CI 没有 CUDA 构建**：`.github/workflows/build.yml` 里没有 CUDA job（只有 `default` / `vs2022-vulkan` / `linux-default` / `linux-sanitize`）。历史上曾有过 `linux-cuda`，现已不在矩阵里。后果：`Engine/Platform/CUDA/` 在 CI 中**从不编译**，只在本地 `vs2022-cuda` / `vs2022-benchmark` 下验证。2026-07-18 讨论过「A（windows-cuda 矩阵，CI +8–10min）还是 B（只做头文件静态检查）」，倾向「先 B 后 A」，**未落地**。
- **（h）`sph_kernels.cu` / `sph_math.cuh` / `sph_types.cuh` 是孤立的死代码**：由 `b211375`（2026-09-02，标注实验性）引入并被 git 跟踪，但**不在 `Engine/CMakeLists.txt` 的 CUDA 源文件列表里**（列表只含 `CudaGLInteropContext.cpp` / `CudaParticlePipeline.cu` / `CudaSPHPipeline.cu` / `CudaTimingHelper.cu`）。后果：从不参与编译，因此**任何错误都不会暴露**；且重复定义了 `poly6` / `spikyGrad` / `viscLaplacian` / `C_spline` / `hashCell` / `sampleMeshSDF`（与 `CudaSPHPipeline.cu` 内的 `Poly6` / `SpikyGrad` / `ViscLaplacian` / `CSpline` 同数学、不同形态），是「第五份 SPH 实现」；`assets/shaders/` 下还有一份同名未跟踪副本。**处置建议（未执行）**：要么接进 CMake 作为唯一实现并删掉 `CudaSPHPipeline.cu` 里的重复定义，要么整体删除。当前是「最差的中间态」——占空间、制造「有 N 份 SPH 实现」的错觉，又拿不到编译期保障（推测：这是 HLSL/Compute 实验方向的中间产物）。

**决策**
全部**不修**，登记为已知限制；其中（d）（g）（h）三项被标为「建议优先处理」——它们既影响正确性（d）、也影响回归能力（g）、也会误导后来者（h）。

**原因**
这六项都不影响「默认 OpenGL 路径 + 可选 CUDA 加速」这一交付形态的可用性；在毕设时间窗内，把它们写清楚比修掉更有价值。

**引证**
- 代码事实：`CudaPoisonState.h` 的 `Internal_ResetPoisonForTests()` 注释、`ParticleSystemGPU.cpp` 的 AB 配置、`FluidSystemGPU.cpp` 的 SPH dispatch、`Engine/CMakeLists.txt` 的 CUDA 源文件列表
- `.github/workflows/build.yml`（无 CUDA job）
- 提交 `b211375`（2026-09-02，引入 `sph_kernels.cu` 等三个文件）
- `claude-code/ses_2bbf/0000`（2026-03-31，「中毒机制是掩盖错误的遮羞布」的批评）
- `codex/019f791d/0087`（2026-07-19，benchmark 场景禁止静默回退）

### 11.3 表述层面至今仍未收口

**现象**
论文稿里有两处表述与代码/数据不符，另有一处历史数据的可信度存疑；三处都还没改。

**根因**
① 论文章节成稿早于实现细节核对；② 消融实验的结论正确，但支撑证据选错了量；③ 架构参数是 2026-10-30 才补上的，之前的性能数据全部在无指定架构下产生。

**决策（逐条待办）**
- **（a）论文「`__shared__` 优化」失实**：见 5.3。`Engine/Platform/CUDA/*.cu` 中唯一一处 `__shared__` 在 `CudaSPHPipeline.cu:423`（Blelloch 消融路径的 `ScanLocalKernel`），不属于 SPH 主管线；应删改为「未引入额外 CUDA-specific 内存优化」。
- **（b）论文「消融输出逐位一致」的证据用错**：见 8.5。应改成「密度统计量在容差内一致」（WCSPH 相对差 2e-5、PCISPH 3e-9），不能用 `StateHash`。
- **（c）CUDA 架构相关的历史数据可信度**：`8180b7d` 之前的所有 CUDA 性能数据都是按 sm_75 生成的（本机 Ampere CC 8.6），可能混有 JIT 开销。**不同架构的耗时数据不得混在同一组基准里**；旧构建目录若缓存了其他架构，需重新配置后再测量。`results_v3` 的 `run_20260831` 早于 `b2c76ba`（2026-10-30），因此（推测）仍是 sm_75 产物——语料中未确认，引用时需自行核对 `summary.csv` 的 `Device` 列与构建时间。

**原因**
这三条都是「结论方向对、表述或证据不对」，属于答辩时最容易被追问的类型；改法都很小（一句话或一个列引用），但改晚了会连带动图表与正文数字。

**引证**
- 代码事实：`CudaSPHPipeline.cu:423` 的 `__shared__ uint32_t temp[kScanBlockSize]`
- 数据事实：`results_ablation_cub/summary.csv` 与 `results_ablation_blelloch/summary.csv` 的 `StateHash` 列
- 提交 `8180b7d`（2026-10-27，README 标注 sm_75 问题）与 `b2c76ba`（2026-10-30，两个 preset 显式固定 `CMAKE_CUDA_ARCHITECTURES=86`）
- `codex/019f79e6/0060`（2026-07-19，「论文正文应以 `scripted/generated` 里的矢量 PDF 为主」，即实现与论文必须对账）

---

> **回查方法**：引证 ID 格式为 `来源/会话前8位/序号`。在 `.tmp/ai-history-corpus/topics/04-cuda-fluid-sph-part1.md` 或 `-part2.md` 中搜索 `## \`来源/会话前8位/序号\`` 即可定位原始条目（含同会话上下文）。提交号用 `git show <hash>` 回查。语料不入库（`.tmp/` 被 `.gitignore` 忽略），换机器需按 `docs/ai-dev-history/README.md` 的说明重新生成。
