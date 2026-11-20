# 03 · Vulkan 后端迁移：问题与决策记录

> **覆盖时间段**：2026-03-23 ~ 2026-09-02（语料侧最早可追溯的 Vulkan 相关输入为 2026-03-23 答辩材料，
> 主要实施期集中在 2026-03-26 ~ 2026-05-18 与 2026-08-22 ~ 2026-09-02 两段）
> **数据来源**：本机 Claude Code / Codex 历史语料分片 `.tmp/ai-history-corpus/topics/03-vulkan-migration.md`
> （354 条命中记录）+ 全量语料 `messages.jsonl` 交叉检索 + 仓库事实文档与 git log 交叉核对
> **本文条目数**：34 条（含 1 条阶段总览表、33 条问题-决策条目）
> **一句话结论**：Vulkan 后台不是"一次迁移"，而是**三次重启**——先做 CUDA-Vulkan 互操作 Demo（2026-03-26），
> 再铺完整渲染后端（2026-03-30），然后**全部删掉**（2026-04-01），三周后又从 Phase 1 重新建起（2026-04-20）。
> 最终形态是 OpenGL + Vulkan 双后端共存，Vulkan 以 `--vulkan` 可选启用，OpenGL 始终是默认与主演示路径。

---

## 阶段划分总览（先看这张表再看细节）

迁移的"阶段"在项目里被重新定义过两次，这也是很多返工的来源。下表按**实际发生顺序**排列，
并标注每个阶段为什么结束、留下什么债。

| 阶段 | 时间 | 内容 | 结束原因 / 返工点 |
|---|---|---|---|
| **S0 动因期** | 2026-03-23 ~ 03-25 | 粒子卡顿排查，定位到 CUDA-GL 互操作在 `SwapBuffers` 处的隐式同步 | 结论是"换个渲染后端才能根治"，于是有了 Vulkan 议题 |
| **S1 互操作 Demo 期** | 2026-03-26 ~ 03-27 | 独立 `InteropDemo` target：Vulkan 导出 buffer + timeline semaphore，CUDA 导入；headless 骨架 `VulkanExternalRuntime` | Demo 跑通但**主渲染仍是 OpenGL**，`vkext` 只做能力探测与自检，不承担输出 |
| **S2 首建后端期** | 2026-03-30 ~ 03-31 | `refactor/vulkan-migration` 分支从零铺 Context/Swapchain/Buffer/Texture/Shader/Pipeline/Framebuffer | 大量 stub，`DrawIndexed` 只打日志；被用户批评"Vulkan 后端是瘸子" |
| **S3 全量删除期** | 2026-04-01 | 一次性删除 Vulkan 后端、CUDA-Vulkan 互操作、`InteropDemo`、以及**全部 CUDA 代码** | 技术债务清理判断；留下 3 周空窗，Vulkan 只剩路线图文档 |
| **S4 重建期 Phase 1~5** | 2026-04-19 ~ 04-21 | 先做 Phase 1 抽象泄漏归零，再自底向上重建资源层（VMA/Buffer/Texture/Shader/Pipeline/Framebuffer） | Phase 5 结束仍有 `VulkanTextureCubemap` stub、`RenderImGui` stub |
| **S5 Phase 6~8** | 2026-05-16 ~ 05-18 | ImGui 集成、Compute 迁移（IBL/Grass/Grid/粒子/SPH）、Editor 主路径接通、两份外部代码评审 | 评审暴露 1 个 Important（IBL descriptor 泄漏）+ 1 个新发现（`BindCubemapView` 未覆写） |
| **S6 计算后端补齐期** | 2026-07-19 | 为论文 benchmark 补齐 Vulkan Compute：shaderc 运行时编译、`VkQueryPool` 时间戳、三后端语义对齐 | 明确**不补 Vulkan 完整图形后端**，只做计算基准 |
| **S7 Phase 8.2 场景渲染期** | 2026-08-22 ~ 08-29 | `feature/vulkan-drawindexed`：DrawIndexed 真实录制、dispatcher 模拟 GL 即时模式、validation 51 → 0 | 六类 device lost / 黑屏根因逐个返工 |
| **S8 功能收尾期** | 2026-08-30 ~ 09-02 | IBL cube 化、粒子 billboard、草地 billboard 与黑剪影、screen-space 流体 4 pass 接通 | 功能遗留清零，转入优化与论文口径 |

> 阶段编号与 `docs/vulkan-migration-roadmap.md` 的 Phase 1~8 不完全对应：路线图是 2026-04-19 才写的，
> 这里的 S0~S3 是路线图之前的探索，路线图的 Phase 1~8 对应上表的 S4~S7。

---

## 一、为什么做 Vulkan，以及为什么最终是双后端共存

### 1.1 动因：不是"想学 Vulkan"，而是 CUDA-GL 互操作被判定为设计死路

**现象**：开启 SPH 后的粒子场景出现周期性长帧。日志侧证据很硬——`Particle_UsingCuda=0` 的前 676 帧
`SwapBuffers` 平均 0.05ms，切到 CUDA 路径后的 2802 帧平均 23.5ms、P95 65.07ms、最大 606.87ms；
同期 `Particle_CudaMapAll/UnmapAll/CounterReadback` 平均都只有约 0.04ms，明显不是主因。

**根因**：`cudaGraphicsMapResources` / `Unmap` 用 OpenGL 驱动的内部隐式 flush 完成资源所有权交换，
GL 驱动不知道 CUDA 何时真正写完，只能在 `SwapBuffers` 时 stall 等待。这是 API 设计层面的约束，
双缓冲缓存只能减轻不能根治。

**决策**：改用 CUDA ↔ Vulkan External Memory + Timeline Semaphore 的显式同步：
粒子显存常驻可导出的 `VkBuffer`，CUDA 写完发信号 → Vulkan 渲染 → 再发信号给 CUDA。
先做独立 Demo 验证链路，不改主工程运行行为。

**原因**：显式 semaphore 后 Present 耗时能回到 0.05ms 量级。但当时也明确写了"这不是优化，是渲染后端重构"，
所以第一步只交付独立 Demo，不动 Editor。

**引证**：`codex/019d290b/0078`（2026-03-26，用户提供的分析结论）、`codex/019d290b/0079`（同日，助手认可但
强调"这是渲染后端重构"）、`claude-code/ses_2c28/0012`（2026-03-30，用户一句"Vulkan吧"定调）

### 1.2 第一次定调：会迁 Vulkan，但先局部迁移，不马上全量重写

**现象**：Demo 跑通后用户直接问"也就是说我们后期就迁移 Vulkan 了？"

**根因**：Demo 只验证了 interop 链路，主渲染仍是 OpenGL；`vkext` 分支即使被环境变量打开，
代码也会明确日志并回退到 `CudaGL`，体感不会变。

**决策**：三步走——先把粒子/SPH 这条最痛的路径迁到 Vulkan，OpenGL/Editor 保留为回退，
稳定后再评估是否继续迁其他渲染模块。

**原因**：当时判断全量重写编辑器主渲染链路的工期不可控，而痛点是粒子路径。
这条"先局部、后全量"的定调后来被论文定位进一步固化（见 1.3）。

**引证**：`codex/019d290b/0493`（2026-03-26）、`codex/019d290b/0691`（2026-03-27，实测确认 `vkext` 会回退）、
`codex/019d290b/0702`（2026-03-27，"你跑的是 Editor 不是 Demo"的诊断）

### 1.3 第二次定调：论文把 Vulkan 限定为"第三种 Compute 基准"，不升级为第三个核心贡献

**现象**：2026-07-19 用户说"Vulcan 和 CUDA 给它完善一下吧，到时候可以跑 benchmark，然后去做对比"，
并附上论文初稿。

**根因**：论文研究问题是"CUDA Sidecar 与 OpenGL Compute 双路径架构"，Vulkan 不在研究问题内。
如果改成"OpenGL/Vulkan/CUDA 三后端架构"，题目、摘要、研究问题、主要贡献、第三章、第四章、结论都要大改。

**决策**：主实验保持 OpenGL Compute vs CUDA Sidecar；Vulkan 作为**扩展实验**（跨 API 计算后端参考）。
技术上只补"同一计算任务的真实执行、同步、计时、正确性校验、数据导出"，不补 Vulkan 完整图形渲染。

**原因**：论文风险优先于技术完整性。同时明确一条硬约束：**三种后端不能在同一帧里公平切换**
（CUDA 依赖 GL 互操作，Vulkan 是独立图形上下文），正式数据必须由同一可执行文件分三次独立运行、
用相同确定性初始粒子状态，最后合并 CSV；"奇偶帧自动交替"只留作现场演示。

**引证**：`codex/019f791d/0036`（2026-07-19）、`codex/019f791d/0045`（同日）、`codex/019f791d/0049`（同日）

### 1.4 最终架构决策：双后端共存，而不是切到纯 Vulkan（本文最重要的一条）

**现象**：2026-03-31 用户拿着一份措辞尖锐的批评（"号称支持 OpenGL 和 Vulkan，但 Vulkan 后端就是个瘸子……"）
要求核实完成度，随后自己拍板："**Vulkan 留着吧？我这个是为了解决粒子问题引入的，CUDA 的初衷也是解决粒子性能问题。**"

**根因**：这不是技术选型犹豫，而是三条硬约束同时成立：
1. **毕设主演示路径仍是 OpenGL**——答辩现场必须稳，且迁移分支不能影响 main 的任何行为；
2. **Vulkan 路径当时远未功能对等**——`DrawIndexed` 是调试 triangle fallback、`VulkanContext::SwapBuffers`
   的 RenderPass 没录完、`VulkanShader` 的 `SetXxx` 是空实现、`VulkanFramebuffer` 的 ReadPixel 恒 -1、
   编辑器视口依赖 FBO 纹理 ID 而 Vulkan 返回 0；
3. **迁移必须能渐进**——单 shader / 单子系统迁移，不阻塞其他功能。

**决策**：采用 sidecar 式双后端——`RendererAPI::API::Vulkan = 2`，运行时 `Editor.exe --vulkan`
触发 `RendererAPI::SetAPI(Vulkan)` + `RenderCommand` 延迟初始化；不指定参数则完全走 OpenGL。
所有 Vulkan 代码在 `#ifdef ENGINE_ENABLE_VULKAN` 或 `if (API == Vulkan)` 分支内，OpenGL 走 `else`。
ADR-0001 把这个选择形式化为"单源双路径"（见 3.1）。

**原因**：ADR-0001 明确否决了另外两条路——分叉两套 shader（`*.gl.glsl` + `*.vk.glsl`，文件数翻倍、
bug 只修一边）；删掉 OpenGL 路径只留 Vulkan（**不可接受**：毕设主演示走 OpenGL，且 Vulkan 未达标）。
选中的"单源 + `#ifdef VULKAN`"代价是 shader 可读性下降与双 preset 编译验证，但换来 main 零回归。

**引证**：`claude-code/ses_2bbf/0096`（2026-03-31，用户拍板保留）、`claude-code/ses_2bbf/0000`（同日，批评原文与核实请求）、
仓库证据：`docs/decisions/ADR-0001-shader-dual-path-opengl-vulkan.md`（2026-05-16，Option A/B/C 对比）、
`docs/vulkan-migration/SPEC.md` §5 全局约束、`.claude/rules/vulkan.md` 启用方式

### 1.5 中途的反复：2026-04-01 把 Vulkan 后端整个删掉，三周后从零重建

**现象**：2026-04-01 的一天内连续落地四个删除提交，把 `Engine/Platform/Vulkan/`、`InteropDemo/`、
CUDA-Vulkan 互操作骨架、以及**全部 CUDA 代码**（23 个文件、4566 行）一并移除，
只剩 OpenGL Compute 单路径。仓库里 Vulkan 只剩下文档。

**根因**：这是一次技术债务审计的结论——在"毕设核心目标是 OpenGL 渲染 + GPU 粒子/SPH + ECS + Editor"
的前提下，Vulkan 后端与 CUDA sidecar 被判定为"与核心目标无直接贡献且维护成本高"。
审计时还确认了这些模块**没有被核心功能引用**，因此"安全删除"。

**决策**：分两个阶段删除（阶段一删 Vulkan 与互操作骨架，阶段二删全部 CUDA），每阶段独立提交。

**原因**：删除让项目在 2026-04 的流体攻坚期只面对一条渲染路径，降低当时的复杂度。
但这个决定在 3 周后被推翻：2026-04-19 重新写 `docs/vulkan-migration-roadmap.md`，
2026-04-20 从 Phase 2（Vulkan 基础设施骨架）重新开始重建。**这是本文最需要如实记录的一次反复**——
"删除"不是终点，是新一轮重建的起点；重新建起时先补了 Phase 1（抽象泄漏归零），
这是首建期（S2）没做的一步，也是后续能稳步推进的基础。

**引证**：`claude-code/ses_2b84/0000`（2026-04-01，债务审计与删除范围评估）、
`claude-code/c1327038/0000`（2026-04-20，"推进 docs\vulkan-migration-roadmap.md 中的计划"）；
仓库证据：提交 `e71ea47`（2026-04-01 移除 Vulkan 后端）、`fada54b`（2026-04-01 合并删除分支）、
`a18fd0c`（2026-04-01 移除全部 CUDA）、`e2036b1`（2026-04-19 新增路线图）、
`450b7ef`/`e4e1938`（2026-04-20 Phase 2）、`docs/cuda-reintroduction-report.md` 的"2026-04-01 被整体移除"记载

### 1.6 重建时的顺序决策：先做 Phase 1 抽象泄漏归零，再自底向上

**现象**：重建不是从 Vulkan 代码开始，而是先做一轮"去 glad 化"重构：
`SceneRenderer` 的 SSAO 噪声纹理、`FluidRenderer` 的 blend state 保存恢复、`ParticleSystemGPU` 的异步回读、
`RendererCapabilities` 的能力查询、`SpatialHashGrid` 的 `glClearNamedBufferData` 全部先抽象到 `RendererAPI`
/ `RenderCommand` / 平台层，最后才让 `Engine/src/` 下零 `#include <glad/gl.h>`。

**根因**：路线图§"抽象泄漏清单"列出 9 个文件在 Platform 层外直接调 `gl*`。只要这些泄漏还在，
Vulkan 分支就必须在业务代码里到处插 `if (API == Vulkan)`，等于把后端差异扩散到全引擎。

**决策**：Phase 1 作为硬前置，验收标准是 `Engine/src/` 零 glad include 且构建通过；
Phase 2 之后才允许出现平台实现。

**原因**：这是首建期（S2）失败的直接教训——S2 一边铺后端一边被上层 GL 直调拖着，
最后只得到一堆 stub。先封住泄漏，才有"上层零改动"的可能（这条在 Phase 8.2 演化为 D-17 的 dispatcher 方案）。

**引证**：仓库证据：`docs/vulkan-migration-roadmap.md` Phase 1 验收标准、提交 `3b384c3`（2026-04-19 RendererCapabilities 抽象化）、
`3f81bd1`（SpatialHashGrid `ClearToZero()`）、`698954d`（SSAO 噪声纹理）、`9845000`（FluidRenderer）、
`2635ddb`（GPUAsyncReadback）、`0d22521`（IBLGenerator）、`27398fc`（2026-04-20 终态：`Window.cpp` 与 `FluidSystemGPU.cpp` 最后两处）

---

## 二、S1 期：CUDA-Vulkan 互操作 Demo 的坑（2026-03-26 ~ 03-27）

> 这一段的价值不在于代码还在不在（它 2026-04-01 就被删了），而在于**Vulkan 初始化的坑是共通的**，
> 后来重建的 `VulkanContext` 同样遇到过初始化顺序、descriptor 布局、可见性问题。

### 2.1 先崩在 `nvoglv64.dll`（0xC0000005），根因是初始化顺序：descriptor 资源早于 command pool

**现象**：`VulkanCudaInteropDemo.exe --no-calibrate --particles=50000 ...` 启动后只打印配置行与 CSV 路径，
没有任何帧数据就退出。Windows 应用日志显示出错模块 `nvoglv64.dll`、异常码 `0xc0000005`。
用调试器 F5 启动后，`vkAllocateCommandBuffers` 的 `pAllocateInfo.commandPool = NULL` 暴露了真实位置。

**根因**：`CreateDescriptorResources()` 内部会走 `BeginSingleTimeCommands()`，
而后者需要 `vkAllocateCommandBuffers`——那时 `m_CommandPool` 还没创建。
表面上是"驱动崩了"，实际是应用侧传了空句柄。

**决策**：调整初始化顺序，先建 command pool，再创建 descriptor 资源（以及所有走 single-time 命令的上传）。
诊断手段上先补"初始化阶段里程碑日志"（instance/surface/device/swapchain/external import 每步打印），
并要求用调试器拿调用栈，而不是终端直接跑。

**原因**：`0xC0000005` + 驱动模块名极易被误判成驱动版本问题——如果先去折腾驱动/overlay，
会绕很远。里程碑日志 + 调用栈能一次性区分"驱动不兼容"与"我们传了空句柄"。
另一层教训：`BeginSingleTimeCommands` 是个隐式依赖，任何"上传、转布局、预计算"都会用到它，
所以 command pool 必须是初始化链最靠前的资源之一（后来 IBL 与资源上传路径反复验证这一点）。

**引证**：`codex/019d290b/0386`（2026-03-26，驱动侧崩溃定位）、`codex/019d290b/0390`（同日，把调试配置写进
`.vscode/launch.json`）、`codex/019d290b/0411`（同日，定位 `commandPool = NULL` 并修复顺序）、
`codex/019d290b/0442`（同日，把"初始化顺序修正"列为两处修复之一）

### 2.3 黑屏两连：先是 `PointList` 点大小未定义，再是借来的 ImGui SPIR-V 布局不对

**现象**：程序正常跑完 10~180 秒、CSV 有上万帧数据，但窗口里什么都没有；换成三角形后窗口仍在跑、仍无内容。

**根因**（两层）：
1. `VK_PRIMITIVE_TOPOLOGY_POINT_LIST` 的点大小在 Vulkan 下没有 OpenGL 那样的默认值语义，
   shader 不显式写 `gl_PointSize` 时点大小未定义，可能直接不可见；
2. 修完点大小仍黑屏：复用了 `vendor/imgui/backends/imgui_impl_vulkan.cpp` 内嵌的顶点/片段字节码——
   那是 ImGui SDLGPU3 的版本，要求 `set=1` 的 UBO 和 `set=2` 的 sampler；Demo 只绑了一个 set，
   顶点变换与采样输入全错。

**决策**：先把"每粒子一个点"改成"每粒子输出一个小四边形（两个三角形）"；
再把 `set=1`(UBO) 与 `set=2`(sampler) 补齐，pipeline layout 改成 3 个 set。

**原因**：用两三角形绕开点大小语义差异，后面换 billboard 也顺手。
第二层是"为了不引入 shader 编译依赖而复用现成 SPIR-V"的直接代价——借来的 SPIR-V 布局不可控，
这条坑正是后来必须自己接 shaderc 运行时编译（见 3.4）的伏笔。

**引证**：`codex/019d290b/0422`（2026-03-26，点大小定位）、`codex/019d290b/0436`（同日完成改造）、
`codex/019d290b/0449`（同日，descriptor set 定位）、`codex/019d290b/0469`（同日，修复完成并给出三处代码位置）

### 2.4 Demo 验收：180s 标定跑到 200k 粒子，Present 稳定

**现象**：需要一份"这条互操作路径真的稳"的证据。

**根因**：只跑 10 秒短用例不足以证明同步协议无死锁/超时。

**决策**：自动标定按 `50k→75k→100k→150k→200k` 阶梯压测选最高稳定档，再做 180s 验收。
结果：五档全 PASS，选中 200000 粒子，180s 段 85531 帧、错误行 0、`VkPresentMs` 平均 0.2978ms / P95 0.5741ms / >50ms 尖峰 0。

**原因**：把"稳不稳"量化成可复现的 CSV 指标，而不是主观"看起来不卡"。
这套"阶梯标定 + CSV 诊断"的做法后来被 benchmark 框架继承（见性能篇）。

**引证**：`codex/019d290b/0148`（2026-03-26，标定方案）、`codex/019d290b/0478`（同日，验收结论）

### 2.5 二期走 headless 骨架——而它从未接管主渲染

**现象**：`vkext` 需要从"入口+回退"升级为"Engine 内可运行的后端骨架"。
但即使打开 `ENGINE_PARTICLE_INTEROP_BACKEND=vkext`，Editor 仍走 `CudaGL`——
用户实测日志里是 `requestedBackend=CudaGL source=Default` / `active backend=CudaGL`，
`SwapBuffers` 常态 12~17ms、反复出现 100ms+ 尖峰（最高 218ms）。

**根因**：主渲染仍是 OpenGL，如果 `vkext` 也去建 swapchain 抢窗口，会和现有 GL 上下文耦合；
所以二期只做能力探测 + headless 自检，**不接任何真实渲染输出**——切了后端体感也不会变。

**决策**：`VulkanExternalRuntime` 只做能力探测、逻辑设备、external buffer + timeline semaphore 创建与导出、
CUDA 导入、每帧 wait/signal + Vulkan submit/signal；**不创建 swapchain/present**，走 headless 提交闭环；
失败原因结构化返回（`VulkanInteropCapabilityReport{supported, reason}`）；
同步值规则统一由 `BuildInteropFrameSyncValues(frameIndex)` 生成，禁止本地手写。
之后**不在这条路上继续堆**，改走"独立 Vulkan 渲染后端"路线（S2 首建期）。

**原因**：把"互操作正确性"和"窗口/交换链"两个问题拆开，各自可独立验证——但 headless 能验证同步、
无法带来性能收益。要让显式同步真正生效，必须让 Vulkan 承担渲染；
这也是 2026-03-30 直接开 `refactor/vulkan-migration` 分支铺渲染后端的原因。

**引证**：`codex/019d290b/0744`（2026-03-27，二期计划）、`codex/019d290b/0767`（同日，骨架已挂 CMake）、
`codex/019d290b/0777`（同日，能力报告映射单测 + 长序列回归）、`codex/019d290b/0691`（同日，实测确认回退）、
`codex/019d290b/0702`（同日，"你跑的是 Editor 不是 Demo"的诊断）、`codex/019d290b/0714`（同日，Demo 侧复验通过）

---

## 三、Shader 双路径与构建侧（贯穿全程的横切决策）

### 3.1 ADR-0001：单源 + `#ifdef VULKAN`，而不是分叉两套 shader

**现象**：`feature/vulkan-backend` 引入后，36+ 个 `.glsl` 要同时被 OpenGL 4.3 与 Vulkan 1.2+ 消费。
两套 API 对 GLSL 的约束不同：Vulkan 要求显式 `layout(set=N, binding=M)`、push constant 用
`layout(push_constant)`、不允许散装 default uniform。

**根因**：迁移不能阻塞 main 的 OpenGL 功能（粒子/流体/草地/IBL/SPH 全在用），且毕设主演示路径仍是 OpenGL。

**决策**：所有迁移 shader 用 `#ifdef VULKAN` 切换，OpenGL 分支完全不动；
`VulkanShader.cpp` 在 shaderc 编译选项里注入 `VULKAN=1` macro；
≤128 bytes 高频常量走 push constant 或 UBO，SSBO 显式 `layout(std430, set=0, binding=N)`。

**原因**：见 1.4 的三方案对比。代价是 shader 可读性下降、双 preset 都要编译验证，
以及"未来真删 OpenGL 时要一次性清理所有 `#ifdef`"。

**引证**：仓库证据：`docs/decisions/ADR-0001-shader-dual-path-opengl-vulkan.md`（2026-05-16，Originating commits
`6ca3cb3`/`97750ae`/`93b2e2d`）；语料侧对应 `codex/019e33aa/0060`（2026-05-17，评审确认双路径覆盖完整）

### 3.2 踩坑：`VULKAN` 宏被注入两次，shaderc 直接报冲突

**现象**：Vulkan 计算着色器编译阶段失败，报宏重复定义。

**根因**：glslang/shaderc 在 Vulkan 目标环境下**会自动预定义 `VULKAN`**，代码里又
`options.AddMacroDefinition("VULKAN", "1")` 注入一次，两者替换值冲突。

**决策**：去掉手动注入，只靠编译器预定义；shader 里的 `#ifdef VULKAN` 照常生效。

**原因**：ADR-0001 当初把"手动注入 + `GL_KHR_vulkan_glsl` 自动定义"当成"双保险"，
实际是**双刃**——一旦替换值不同（`VULKAN` vs `VULKAN=1`）就是硬错误。
这条修正后，ADR-0001 里"双保险"的表述事实上被推翻，以仓库代码为准。

**引证**：`codex/019f791d/0368`（2026-07-19，定位"自动预定义与手动定义冲突"）；
语料证据：同一 session 的补丁把 `AddMacroDefinition("VULKAN","1")` 改为注释说明"不要重复注入不同替换值"

### 3.3 spirv-cross 取 Vulkan SDK 自带 lib，不走 vcpkg（D-8）

**现象**：vcpkg manifest 安装 `spirv-cross:x64-windows` 时，curl 从 GitHub 下载源码失败
（`error 35 SSL connect error`），configure 直接挂住。

**根因**：vcpkg 的 manifest 模式不能在 configure 期跳过单个包；网络环境不稳时整个依赖树都下不来。

**决策**：`Engine/CMakeLists.txt` 用 `find_library(... HINTS "$ENV{VULKAN_SDK}/Lib")` 优先走 Vulkan SDK 路径
（SDK 1.4.341.1 自带完整的 `spirv-cross-{core,glsl,cpp,c}` 头与 lib，零下载成本），
vcpkg 的 `find_package(spirv_cross_core CONFIG QUIET)` 降为 fallback。

**原因**：未来加 Vulkan 周边依赖（SPIRV-Reflect、glslang 等）时先看 SDK 是否自带，避开 vcpkg 网络下载。
副作用是一条衍生约束：SDK 同时提供 Release(`*.lib`, MD) 与 Debug(`*d.lib`, MDd) 两套，
只 `find` Release 名会让 Debug 配置链 Release lib，报 `LNK2038 _ITERATOR_DEBUG_LEVEL 0 vs 2` / `RuntimeLibrary MD vs MDd`。
所以必须双 find + 生成器表达式 `$<$<CONFIG:Debug>:...>` 按 config 切。

**引证**：仓库证据：`docs/vulkan-migration/SPEC.md` D-8 与 P-17、提交 `aa95807`（2026-05-17 "修复 Debug 配置链接
spirv-cross-core 时 CRT 不匹配"）、`e8d7de5`（同日补 P-17）；
语料侧同类坑首次出现于 `codex/019d290b/0340`（2026-03-26，vcpkg manifest 不能临时装单包）

### 3.4 shaderc 组件必须显式请求，`find_package(Vulkan)` 不会自动给

**现象**：Vulkan Compute benchmark 初始化阶段失败——当前构建没有 `shaderc`，而 Vulkan 流体着色器
又没有预编译 SPIR-V 缓存，无法创建计算管线。

**根因**：`FindVulkan` 只为**已请求的可选组件**创建对应 target；`find_package(Vulkan REQUIRED)`
不会顺手把 `shaderc_combined` 带进来。

**决策**：改成 `find_package(Vulkan REQUIRED OPTIONAL_COMPONENTS shaderc_combined)`，让 CMake 检测 SDK 自带组件。

**原因**：避免为此引入 vcpkg 的 shaderc（同 3.3 的网络问题），也避免引入"构建时编译 SPIR-V"的额外产物链路。

**引证**：`codex/019f791d/0341`（2026-07-19，失败定位）、`codex/019f791d/0356`（同日，CMake 成功识别 `shaderc_combined`）

### 3.5 构建侧：`vs2022-vulkan` preset 与 CI

**现象**：Vulkan 构建需要一个独立 preset，并在 CI 上也能跑通。

**根因**：Vulkan 后端是条件编译（`ENGINE_ENABLE_VULKAN`），与默认 OpenGL 构建的依赖集不同；
且 preset 里硬编码本机 SDK 路径会让 CI 与别人机器都配不起来。

**决策**：`CMakePresets.json` 增加 `vs2022-vulkan`（需 Vulkan SDK 1.4+，走 `VULKAN_SDK` 环境变量）；
CI 的 `build.yml` 增加 `build-windows-vulkan` job（runner 先静默安装 LunarG SDK 再 `cmake --preset vs2022-vulkan`）；
preset 里删除硬编码本机 SDK 路径。

**原因**：`vs2022-vulkan` 与 `default` 输出目录同为 `build/`，切换需重新 configure 但产物路径不变，
对本地开发无额外成本；CI 覆盖则保证提交不会悄悄破坏 Vulkan 编译。

**引证**：仓库证据：`docs/vulkan-migration/SPEC.md` §1 收尾批次"CI 新增 Windows Vulkan 编译 job（`6804ee7`）"
与"vs2022-vulkan preset 删除硬编码本机 SDK 路径"、`.claude/rules/vulkan.md` 启用方式；
语料侧：`codex/019f791d/0341`（2026-07-19，"不需要引入 CI"的当时判断，后被 CI 决定推翻）

---

## 四、S4/S5 期：资源层与 Compute 迁移（2026-04-20 ~ 05-18）

### 4.1 Descriptor 三层抽象 + per-frame Pool Reset

**现象**：Compute 迁移需要统一的 descriptor 管理，否则每个子系统各写一套 `vkUpdateDescriptorSets`。

**根因**：Vulkan 的 descriptor 是"layout / pool / set"三层结构，OpenGL 的 SSBO 全局绑定没有对应物
（D-5：SpatialHashGrid 必须由调用方显式 `SetExternalBuffers(...)` 注入 buffer 句柄）。

**决策**：`VulkanDescriptorSetLayout`（layout）/ `VulkanDescriptorPool`（per-frame reset 复用）/
`VulkanDescriptorWriter`（Builder 风格累积 writes）三层抽象；pool 不设
`VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT`，靠整体 `Reset()` 回收。

**原因**：per-frame Reset 是 Vulkan 推荐的高效复用模式，比逐 set free 快得多。
代价是"Reset 时机"成为一类反复出错的根因（见 6.1、6.2、6.3）。

**引证**：仓库证据：`Engine/Platform/Vulkan/VulkanDescriptor.{h,cpp}`、`.claude/rules/vulkan.md` 三层抽象说明、
`docs/code-review-vulkan-phase6-8-opencode.md` §4.2（各模块 pool 容量与 Reset 时机表，2026-05-18）

### 4.2 Compute 迁移：`RenderCommand::DispatchCompute` 保持 stub，各系统直接录 cmd（D-9）

**现象**：OpenGL 侧 `glDispatchCompute` 是即时全局状态机，Vulkan 需要绑 pipeline + descriptor set + cmd 上下文。

**根因**：强行把 immediate-mode 语义适配到 Vulkan 会引入隐藏 cmd buffer 与提交时序歧义。

**决策**：`VulkanRendererAPI::DispatchCompute` / `MemoryBarrier` 保持 stub + warn；
各迁移方显式 lazy 建 pipeline、录 cmd buffer、用 `ResolveBarrierBits(BarrierBit::X)` 拿
stage/access 四元组传给 `cmd.MemoryBarrier(...)`。

**原因**："迁移时显式重写 dispatch 链路"的风险远小于"隐藏 cmd buffer"。
这条约束后来成为 Phase 7 的硬性规则，也解释了 8.4 里"GL 分支写完、Vulkan 侧 no-op 挂着"的静默失效问题。

**引证**：仓库证据：`docs/vulkan-migration/SPEC.md` D-9、`Engine/Platform/Vulkan/VulkanBarrierUtil.{h,cpp}`；
语料侧：`codex/019e33aa/0017`（2026-05-17，评审重点查"专用 compute 队列 + 图形队列共享资源"缺 queue ownership transfer）

### 4.3 IBL "就绪状态"与"资源可用性"脱钩（评审高危项，后修复）

**现象**：`VulkanIBLGenerator::Generate()` 无条件把 `m_IBLReady = true`（skybox 宽度为 0 也置 true），
而 `GetIrradianceMapID/GetPrefilterMapID/GetBRDFLutID` 恒返回 0；`SkyboxSystem::HasIBL()` 只依赖 `IsReady()`。
结果是 `SceneRenderer` 走进 `iblActive` 分支，却绑到一堆句柄 0。

**根因**：`IBLGenerator` 的接口签名假设 OpenGL texture ID（`uint32_t`），Vulkan 需要 `VkImageView`，
当时的妥协是"返回 0 占位 + `IsReady()` 当开关"，两个语义就漂开了。

**决策**：分两步修——先止血：完整 `Generate()` 末尾才把 `m_IBLReady = true`（`1cc2c6a`）；
再正向改接口：新增 `GetIrradianceView()/GetPrefilterView()/GetBRDFLutView()` 四个 `void*` 虚函数，
`SceneRenderer::GeometryPass` 按 `RendererAPI::GetAPI()` 分派 ID vs View（`8f16fa0`）。

**原因**：明确否决了"把 `VkImageView` cast 成 `uint32_t`"的捷径（D-7）——
指针截断在 32 位上必然出错，且会把平台类型泄漏进渲染层。

**引证**：`codex/019e33aa/0060`（2026-05-17，评审首次报告）、`codex/019e33aa/0095`（同日，最终审查结论）；
仓库证据：提交 `1cc2c6a`、`28fcfc9`、`8f16fa0`（2026-05-17）、SPEC D-7 与 P-11

### 4.4 草地 Vulkan 默认路径不出图：`DrawArraysIndirect` 是 stub，且 SSBO `GetRendererID()` 恒 0

**现象**：草地 Compute 已迁移完、数据也生成了，但默认配置下画面上没有草。

**根因**：`GrassRenderSystem` 在 Vulkan 下默认仍走 `DrawArraysIndirect(GetRendererID())`，
而 Vulkan 后端的 `DrawArraysIndirect` 只打 warning 不绘制，SSBO 的 `GetRendererID()` 又固定返回 0。

**决策**：先止血——`GrassRenderSystem::Init` 在 Vulkan path 强制 `m_UseIndirectDraw = false` 走 instanced（`e7fa266`）。
真实 `vkCmdDrawIndirect` 实装与 SSBO ID→VkBuffer 映射表推到 Phase 8.2 之后的附录。

**原因**：indirect 绘制需要一张 SSBO ID 到 `VkBuffer` 的映射表，工作量与收益不匹配；
而 instanced 立刻能让草出图。这条遗留被明确写入 SPEC P-12（"当前 fallback 已规避；后续实装时需新建映射表"）。

**引证**：`codex/019e33aa/0053`（2026-05-17，评审重点核对这条调用链）、`codex/019e33aa/0095`（同日结论）；
仓库证据：提交 `e7fa266`（2026-05-17）、SPEC P-12

### 4.5 两份 Phase 6-8 代码评审：1 个 Important、6 个 Minor、2 个新发现

**现象**：2026-05-18 用户把两份评审报告（Claude Code 版与 OpenCode 版）放在一起，要求"确认一下是不是 bug，是的话给修复了"。

**根因**：Phase 6~8 一次合入 37 个 commit / 88 个文件（+5868/-317），单靠作者自查容易漏。

**决策**：按"是不是 bug"逐条验证后修：
- **I-2（Important）**：`VulkanIBLGenerator::Generate` 每次分配 2 个 descriptor set 但不归还，
  pool 无 `FREE_DESCRIPTOR_SET_BIT`，`CreateDefaultComputePool(device, 16)` 的 STORAGE_IMAGE 容量为 16。
  `Init` 用掉 1 个，每次换天空盒 +2 → **第 8 次换天空盒时 `VK_ERROR_OUT_OF_POOL_MEMORY` → `RELEASE_ASSERT` 崩溃**。
  修复：`Generate()` 开头加 `m_DescriptorPool->Reset()`（安全性由 `EndSingleTimeCommands` 内含 `vkQueueWaitIdle` 保证）。
- **I-3（Minor）**：`GrassRenderSystem.h` 在 `#ifdef` 块里直接 `#include <vulkan/vulkan.h>` 并声明 `VkDevice` 等成员，
  污染 9 个 Editor + Engine 翻译单元，违反 Phase 1 原则。修复：改 Pimpl（`struct VulkanResources;` 前向声明）。
  对照正确做法是 `FluidSystemGPU.h` / `ParticleSystemGPU.h` 的 Pimpl。
- **其他**：`SpatialHashGrid::Build` 补空指针断言、`VulkanDescriptorWriter::UpdateSet` 补 `VK_NULL_HANDLE` 校验、
  `VulkanIBLGenerator` 重复 `vkDeviceWaitIdle` 去重。
- **新发现 N-1（不下结论、只给验证路径）**：`RendererAPI` 基类的 `BindCubemapView`/`BindTextureView`
  默认实现为空，`VulkanRendererAPI` 未覆写，而 `SceneRenderer::GeometryPass` 在 Vulkan 分支确实调用了它们。
  评审保守给出两种可能——若 `VulkanShader::SetInt` 内部已通过 descriptor 完成绑定则是无害冗余；
  若依赖这两个调用完成绑定（像 GL 依赖 `glActiveTexture`+`glBindTexture`），则 Vulkan PBR IBL **完全失效**。
  处理方式：不猜，改成可验证项（加载天空盒看是否非纯黑 + 切 `IBLDebugMode` 到 1/2/3 检查三张 IBL 可视化）。
  后续 IBL cube 化（见 7.1）与 PBR 环境光照恢复证明最终走通，实际 view 绑定由 `SceneState`/dispatcher 承担。

**原因**：两份报告互补——Claude Code 版侧重 descriptor 泄漏等运行时问题（结论"修复 I-2 后即可合入"），
OpenCode 版侧重跨文件调用链与 Shader 双路径一致性（结论"未发现阻塞性 bug"），合并读才覆盖全。
N-1 是"静态评审能看出风险但无法判定"的典型案例——写进报告时明确标注"待确认"，
而不是当成 bug 直接改，避免把可用路径改坏。

**引证**：`claude-code/1813fab5/0000`（2026-05-18，用户指令）、`claude-code/1813fab5/0001`（同日，追问"头文件泄漏是什么"）；
仓库证据：`docs/code-review-vulkan-phase6-8.md`（含 §四 N-1）、`docs/code-review-vulkan-phase6-8-opencode.md`、
提交 `0dd12a7`（2026-05-18 修复 IBL descriptor 泄漏）、`5fde79c`（同日 GrassRenderSystem 改 Pimpl）

### 4.6 双后端架构的固有风险：Phase 8 接通后 OpenGL 侧出现流体性能回归

**现象**：2026-05-17 用户质疑"我说的是迁移 Vulkan 之前的能跑到 60 帧？"

**根因**：Phase 8 接通 Editor 主路径后，OpenGL path 出现流体性能回归——
`池塘展示.scene`（5K~20K 粒子、PCISPH 6 迭代）跑 11 FPS，流体 Compute GPU 时间异常。

**决策**：作为"未解决项"明确记入 Phase 8 总结，不带着它宣称 Vulkan 迁移成功。

**原因**：这是双后端共存（见 1.4）的固有代价——Vulkan 分支的改动（尤其 Pimpl 化、抽象层改造、帧边界重排）
会以"对 GL 无行为变化"为假设进入 main，但假设必须实测验证。这条回归后来在流体相关修复批次中处理。

**引证**：`claude-code/1c09b571/0009`（2026-05-17，用户贴出运行日志）、`claude-code/1c09b571/0015`（同日质疑）；
语料证据：`claude-code/ses_1c53` 的 Phase 8 总结列出"⚠️ 未解决：OpenGL path 流体性能回归"

---

## 五、帧级命令缓冲暴露与同步（ADR-0002，最关键的一组返工）

> 这一组是"Vulkan 与 OpenGL 差异真正咬人"的地方：OpenGL 里"想 dispatch 就 dispatch"，
> Vulkan 里每帧 dispatch 必须落在主帧 command buffer 的 Begin/End 之间。为此付出了三次返工。

### 5.1 问题：`SwapBuffers()` 把整个主帧生命周期封死，外部没有插 compute 的入口

**现象**：Phase 7 要迁粒子和流体——粒子每帧 4 个 dispatch、流体每帧 SPH 多 dispatch + PCISPH 1~8 迭代。
但 `VulkanContext::SwapBuffers()` 内部一条龙做完
`vkWaitForFences → Acquire → Begin cmd → Record clear/debug/ImGui → End → Submit → Present`，
`m_CommandBuffers[m_CurrentFrame]` 的 Begin/End 都在函数内部，**外部没有"Begin 之后、End 之前"的入口**。

**根因**：Phase 2~6 的 SwapBuffers 是"自包含冒烟层"设计，只服务清屏与 ImGui，从未考虑过外部录制。

**决策**：三条路里选最激进的一条（ADR-0002 Option B）：
把 `SwapBuffers` 拆成 `BeginFrame() → (外部录制) → EndFrame()`，暴露
`GetCurrentFrameCommandBuffer()` / `GetCurrentImageIndex()` / `GetCurrentFrameIndex()` /
`RegisterReadbackFenceSignal()`，`RecordImGuiPass` 从 private 提为 public；
`SwapBuffers` 退化为 thin wrapper（内部清屏/Debug/ImGui pass 行为零变化）。

**原因**：另外两条路被明确否决——
- **Option A**（粒子/流体也走 `BeginSingleTimeCommands`）：每帧 10+ 次 `vkQueueWaitIdle`，
  等于"Phase 7 写完就要立即重做"，是纯粹 sunk cost；
- **Option C**（只有 AsyncReadback 录主帧 cmd、其余走 SingleTime）：路径不统一，
  调用方要在两种录制模式间切换，bug 滋生面更大。

选 B 的另一个理由是它和 SmokeLayer 完全解耦——SmokeLayer 仍调 SwapBuffers，
新 API 是给后续高级调用方用，Phase 8 接通 Scene 渲染时直接消费，不会二次重构。

**引证**：仓库证据：`docs/decisions/ADR-0002-vulkan-frame-cmd-buffer-exposure.md`（2026-05-17，三方案完整对比）、
SPEC D-10、提交 `777de43`（2026-05-17 "VulkanContext 拆 BeginFrame/EndFrame，暴露主帧 cmd buffer"）

### 5.2 报错/诡异现象：主帧单 submit 只能 signal 一个 fence，异步回读的 fence 没地方发

**现象**：`VulkanAsyncReadback` 需要独立 fence 来判定"staging 里的数据可读"，
但主帧 `vkQueueSubmit` 已经在用 `m_InFlightFences[m_CurrentFrame]`，一个 submit 只能 signal 一个 fence。

**根因**：Vulkan 的 fence 属于 submit 而非 queue 或 buffer；想在同一队列上给额外 fence 发信号，
必须再提交一次。

**决策**：`EndFrame()` 在主 submit 之后**追加零 command buffer 的 `vkQueueSubmit(fence)`** 来信号化 readback fence。
队列内顺序保证主 submit 里的 `vkCmdCopyBuffer` 已完成，因此 staging 可读。

**原因**：这是"用队列顺序换 fence 数量"的取舍——driver 端理论开销 < 0.01ms，
profile 上会多看到几次 submit，但完全避免了"复用 swapchain inFlightFence"这条错误路线。

**仓库代码印证**（`Engine/Platform/Vulkan/VulkanContext.cpp`，当前实现）：
主 submit 用 `m_InFlightFences[m_CurrentFrame]`，随后遍历 `m_PendingReadbackFences` 逐个
`vkQueueSubmit(m_GraphicsQueue, 1, &emptySubmit, fence)`，最后 `clear()`。

**引证**：仓库证据：ADR-0002 决策段、SPEC D-11 与 P-10、`VulkanContext.h` 注释
`m_PendingReadbackFences; // EndFrame 末尾零 cmd submit 信号化`；
语料侧：`codex/019e33aa/0073`（2026-05-17，确认 `777de43/ad31c42/c7b2c92` 三个 commit 的调用链）

### 5.3 返工点：`SpatialHashGrid::BuildVulkan` 内部 Reset pool，同帧第二次调用让第一次的 set 失效 → cmd submit UAF

**现象**：PCISPH 1~8 迭代每轮都调 `BuildVulkan`；第二轮内部的 `Pool->Reset()` 让第一轮已
`vkBindDescriptorSets` 录入 cmd 的 set 失效，提交时读到已归还的 descriptor。

**根因**：pool Reset 的语义是"回收该 pool 分配的所有 set"，与"set 是否仍被 in-flight cmd 引用"无关。
把 Reset 放在 `Build`/`Dispatch` 内部，等于假设每次调用都是该 pool 的唯一使用者。

**决策**：把 pool reset **移出** `BuildVulkan` 内部——新增 public `ResetFrameResources()`，
要求调用方每帧首次 dispatch 前显式调一次；同帧后续 `BuildVulkan` 调用复用同一 pool 但分配新 set；
pool 容量从 16 扩到 64（PCISPH 8 × 3 + 余量）。

**原因**：调用方最清楚"本帧还有谁会用到这个 pool"，把生命周期责任上移是唯一正确解。
这条在代码里落地为 `SpatialHashGrid::ResetFrameResources()` 用 `Pools[GetCurrentFrameIndex()]->Reset()`
（按帧槽分池），`ParticleSystemGPU.cpp` 与 `FluidSystemGPU.cpp` 在每帧首次 Grid 操作前调用。

**引证**：仓库证据：SPEC D-12 与 P-9、提交 `c7b2c92`（2026-05-17）；
语料侧：`claude-code/4edd477c/0001`（2026-05-17，"D-12：每帧首次 Grid 操作前调 `m_Grid.ResetFrameResources()`，
Pool 不会自动 reset" 被写成硬约束）

### 5.4 返工点：每个子系统自己的 descriptor pool 也不能忘记 Reset

**现象**：粒子 / 流体各自在 cpp 内持有独立 `DescriptorPool`，与 SpatialHashGrid 的 pool 不是同一个。
只调 Grid 的 `ResetFrameResources()` 不够，粒子/流体会因 set 累积溢出 pool 容量导致 alloc 失败（静默丢 draw）。

**根因**：职责重叠——开发者容易以为"每帧 reset 一次就够了"，但 pool 是三个独立对象。

**决策**：每帧首次 dispatch 前显式 `pool->Reset()`；明确写入 SPEC：**本子系统的 pool reset 与
Grid 的 `ResetFrameResources()` 是两件事，不要互相覆盖职责**。

**原因**：宁可多写一行显式 Reset，也不引入"自动 reset"的隐式机制——隐式机制正是 5.3 的成因。

**引证**：仓库证据：SPEC P-15、`docs/code-review-vulkan-phase6-8-opencode.md` §4.2（pool 容量与 Reset 时机表）；
代码侧印证：`ParticleSystemGPU.cpp` / `FluidSystemGPU.cpp` 各自有 `descriptorPool->Reset();`

### 5.5 `VulkanAsyncReadback`：3 槽 ring + 独立 fence，且 fence 信号化统一走 EndFrame hook

**现象**：粒子每帧要回读 counter，直接用 `vmaMapMemory` 同步读会阻塞主线程。

**根因**：host-visible staging 直接映射读，等于在 CPU 侧同步等 GPU；而"回读"本身有 1~2 帧延迟可接受。

**决策**：3 槽 round-robin；每槽独立 host-visible persistent-mapped staging + 独立 `VkFence`；
`CopyFrom()` 把 `vkCmdCopyBuffer` 录入主帧 cmd 并调 `RegisterReadbackFenceSignal(fence)`；
`EndFrame()` 用零 cmd submit 信号化；ring 满（极端连续 3 帧未消费）回退 `vkWaitForFences` 等最老槽避免 UAF。

**原因**：3 槽而不是 2 槽，是为了让回读节奏与 swapchain 帧索引**解耦**——
两份报告都把这点列为架构亮点："避免了常见的『readback 与 swapchain 帧索引绑死』陷阱"。
接口 5 函数（CopyFrom/IsReady/GetData/Reset/IsPending）语义与 OpenGL 版一致，因此工厂可无感分派。

**引证**：仓库证据：SPEC D-11、`docs/code-review-vulkan-phase6-8.md` §五 亮点 2、
`docs/code-review-vulkan-phase6-8-opencode.md` §4.1、提交 `ad31c42`（2026-05-17）；
语料侧：`claude-code/4edd477c/0001`（2026-05-17，硬约束清单里点名"EndFrame 主 submit 后零 cmd submit 信号化"）

### 5.6 破例：`grassCount` 走同步阻塞回读（D-4），并明确禁止别人照抄

**现象**：草地重建需要立刻拿到实例数来生成 draw 参数。

**根因**：RebuildGrass 是低频（视角触发 / 参数变化），fence ring 的复杂度不划算。

**决策**：`vmaMapMemory` 直接读 host-visible buffer，跳过 fence 轮询；同时写入 SPEC：
**粒子/流体的 CPU↔GPU 回读迁移时不要复制此模式**，必须用 `AsyncReadback` ring。

**原因**：低频路径特批、高频路径禁止——同一份"同步回读"写法在两个场景下的代价差两个数量级。
把例外写进决策日志，比事后靠人记住更可靠。

**引证**：仓库证据：SPEC D-4、D-14（`MeshSDFMeta` 调试回读 Vulkan-only 切到 `GPUAsyncReadback`）

---

## 六、S7 期：场景渲染接通与 validation 51 → 0（2026-08-22 ~ 08-29）

> 这一段是本项目 Vulkan 工作量最大、也最"像真实图形工程"的部分。
> 主线是：`DrawIndexed` 从 fallback 变真实录制之后，暴露出一连串非法状态与资源生命周期问题。

### 6.1 架构核心：不重写 SceneRenderer，而是做一层"GL 即时模式模拟"（D-17）

**现象**：Phase 8.2 要让 PBR 几何 pass、阴影、天空盒真正在 Vulkan 下画出来，
但 SceneRenderer 及所有 System 都是按 OpenGL 语义写的（Bind shader → SetUniform → Draw）。

**根因**：为 Vulkan 单独改写上层会双倍维护，并破坏"main 零回归"约束。

**决策**：`VulkanSceneState` 模拟 GL 全局状态机（当前 shader + 16 纹理槽 + 状态开关），在 `Bind` 注册点累积状态；
`VulkanSceneDrawDispatcher` 在 `DrawIndexed`/`DrawArrays` 时刻"快照 → std140 UBO 打包 → push constant →
反射式 descriptor 写入 → 录制 `vkCmdDrawIndexed`"。录制失败的 draw 退化为内嵌 SPIR-V 的 DebugTriangle 管线，
不再静默丢弃。

**原因**：让 37 个 shader 与上层代码单源复用；新增场景功能**按 OpenGL 语义写上层代码**即可。
约束：遇到 dispatcher 不支持的模式（instanced、SSBO）应在 dispatcher 内扩展，而不是绕过它。

**引证**：仓库证据：SPEC D-17、`.claude/rules/vulkan.md` 的 `VulkanSceneState`/`VulkanSceneDrawDispatcher` 条目、
提交 `5dc6559`/`b5bcda9`/`2722c7c`（2026-08-23）；语料侧：`codex/01a03733/0005`（2026-08-25，
日志确认 `DrawIndexed` 被调用且 `idxCount=36`，同时出现"正在使用中的 descriptor set 被释放"）

### 6.2 场景空白第一层：材质 UBO 的 C++ 结构多插了 8 字节 padding

**现象**：能录到 `DrawIndexed`，但画面仍是清屏色/灰黑。

**根因**：`PBRMaterialUBO` 的 C++ 结构在 `u_Tiling` 之后额外插了 8 字节填充，
导致 `u_Metallic` 到 `u_EntityID` 全部错位；fragment shader 读到的材质开关/粗糙度不是 CPU 设置的值，
未初始化内容还让结果不稳定。

**决策**：修正 UBO 逐字节布局并补零初始化，同时补 render pass 的跨 pass 读写依赖
（"上一帧采样 → 本帧写入 → 后处理采样"）。

**原因**：这是"能画但颜色不对"最典型的成因。修复后几何开始进入颜色附件，
真正剩下的问题变成"片段着色器读到的东西"而不是"根本没有绘制"。
（同类坑在 8.3 的草地 FS 与 8.5 的流体 composite 上又各出现一次，形成 std140 镜像的"三连坑"。）

**引证**：`codex/01a03733/0050`（2026-08-25，定位与决策）、`codex/01a03733/0192`（同日，修复清单与验证结果：
`indexed draw` 日志存在、`idxCount=36`、validation clean）

### 6.3 场景空白第二层：视口 FBO resize 后新颜色图像仍是 `UNDEFINED` 就被 ImGui 采样

**现象**：视口灰/空白；validation 报"图像处于 `UNDEFINED` 却被作为采样纹理读取"。

**根因**：resize 新建的 FBO 颜色图像初始布局是 `UNDEFINED`，而原实现依赖"本帧命令缓冲里的条件路径"做转换——
在 UI resize 这一刻该路径没有可靠产生转换，于是同一帧就交给 ImGui 采样了。

**决策**：改为**创建后立即用一次性命令**完成 `UNDEFINED → SHADER_READ_ONLY_OPTIMAL`；
render pass 的 `initialLayout` 与实际布局保持一致（顺带规避 VUID-00684）；
resize 时 descriptor 释放放入按帧 fence 延迟队列，且在 ImGui 后端关闭前冲刷队列。

**原因**：诊断方式值得记录——validation 只给句柄号（`0x10b`），无法判断属于视口 FBO / HDR FBO / 材质纹理，
所以临时给 FBO 图像与纹理绑定加句柄日志跑一帧精确归因，归因后立即移除探针。
"先定位到具体对象再改"比"猜着改"快得多。

**引证**：`codex/01a03733/0192`（2026-08-25，五项修复汇总）；
语料证据：同一 session 中"句柄日志已确认：验证层报错的 `0x10b` 就是视口 FBO 在 resize 时新建的颜色图像，
不是材质纹理"、"验证层现在已经干净"两段

### 6.4 场景空白第三层（最难）：全局 UBO 在 GPU 端全零 → `gl_Position = (0,0,0,0)`

**现象**：`Editor.exe --vulkan` 下编辑器场景几乎为空，默认 OpenGL 后端正常。
RenderDoc 抓帧证据链非常明确：
- 顶点输入正常（`a_Position` 绑定正确、stride 44、index buffer 正常、viewport 1006×523）；
- push constants 正常（`vkCmdPushConstants(..., 112 bytes)`，`u_Transform` 是非零缩放矩阵）；
- **但 `PBRGlobalUBO`（Set 0 / Binding 0 / Buffer 163 / 0-640）里 `u_ViewProjection`、`u_ViewMatrix`、
  `u_LightSpaceMatrix`、级联矩阵全为 0**，`PBRLightsUBO`（同一 Buffer 的 768-1568）光源数据也全 0；
- Mesh Viewer 里顶点着色器输出 `gl_Position = (0, 0, 0, 0)`，W=0 的三角形无法光栅化。

**根因**：全局/光照 UBO 的**上传链路**出错，具体是 UBO 环分配与 descriptor offset 的配合问题——
早期实现让多个 draw 复用同一块全局 UBO 区域（后一个 draw 覆盖前一个的数据），
且 `PBRLightsUBO` 的 std140 大小算错（800 应为 768）。

**决策**：三层修复 + 一层防护：
1. 全局/光照 UBO **改为每个 draw 独立分配**，避免后续 draw 覆盖前面数据；
2. descriptor 使用**当前 draw 的实际 offset**（普通 `UNIFORM_BUFFER`，不是 dynamic offset 方案）；
3. 修正 `PBRLightsUBO` std140 大小 `800 → 768`；
4. 增加矩阵有限性/零值/分配偏移/布局的静态与运行时校验（仅在 Vulkan debug 配置启用，不增加每 draw 高频日志）。

验证：日志显示 `globalOffset=4608`、`lightsOffset=5376`、`vpCol0=1.3579952`；无新 validation 或 device lost；
OpenGL 启动无回归。冷启动抓帧确认 PBR 顶点输出非零（`(-0.772,-1.207,9.401,9.5)`），HDR 纹理里有红色立方体，
最终交换链能显示场景。

**原因**：中间被外部建议（Gemini）引到"dynamic offset 传没传 4608"的方向上，但实测代码已是普通
`UNIFORM_BUFFER`、descriptor offset 已是 `4608`、VMA flush 也已执行——说明该假设不成立。
真正的方法是"以新抓帧验证 GPU 实际读取的偏移和数据"，而不是继续追 CPU 日志。

**引证**：`codex/01a03733/0230`（2026-08-25，`gl_Position` 全零）、`codex/01a03733/0243`（同日，确认不只是 VP，
连光源与级联矩阵也全零）、`codex/01a03733/0251`（同日修复计划）、`codex/01a03d5f/0329`（2026-08-26，
用 Vulkan SDK 的 `spirv-cross --reflect` 实测核对 std140 逐字段偏移 `DirLight 32 / PointLight 48 / SpotLight 80`）、
`codex/01a03d5f/0343`（2026-08-26，提交 `e6f0ed3` 与验证数据）、`codex/01a03d5f/0354`（2026-08-27，
逐条回应 Gemini 三点建议）、`codex/01a03d5f/0374`（2026-08-27，冷启动抓帧证明 HDR attachment 有内容）

### 6.5 场景空白第四层：冷启动已经正常，但"打开场景后"仍空白——录制窗口内同步销毁资源

**现象**：冷启动抓帧 22 个 draw、Vulkan 高严重度消息 0、场景可见；但一旦切换/打开场景（如"打开物理系统.scene"），
画面再次空白，validation 报"正在使用中的 Buffer/ImageView 被销毁"以及"descriptor pool 仍在使用时被 reset"。

**根因**：场景切换发生在主命令缓冲**录制期间**，而旧场景的 Vulkan 资源在析构里同步 `vkDestroy*` / `vmaDestroyBuffer`。
延迟删除队列当时只覆盖了 Framebuffer/Texture，`VulkanVertexBuffer`、`VulkanIndexBuffer`、
Storage/Uniform buffer 析构仍直调 `vmaDestroyBuffer`；IBL 生成器切换天空盒时也同步销毁 ImageView。
日志里"两个 Buffer + 一个 ImageView 被销毁"正好对上这条遗漏。

**决策**：引出 D-18 —— `VulkanDeletionQueue` 2 slot 与 `MAX_FRAMES_IN_FLIGHT` 对齐，
运行期需销毁的资源（FBO、纹理、管线、描述符、场景缓冲、IBL、流体查询池、草地 compute 资源）
一律压入队列，`BeginFrame` flush 当前槽（该槽资源在 2 帧前的 submit 已完成）；退出路径仍走显式 Destroy。
分三批提交：`d96a823`（pipeline/descriptor/async readback）→ `71d4110`（粒子计算时序 + 双帧 descriptor pool）
→ `d12a707`（流体 query pool / 草地 compute / IBL 类型边界）。

**原因**：这条决策的约束被写成"任何运行期 Vulkan 资源析构一律经 `VulkanContext::DeferDestroy`，
禁止在录制窗口内直接 `vkDestroy*`"。批次拆分是为了每批都能单独构建通过并保留可回退点。

**引证**：`codex/01a03d5f/0358`（2026-08-27，定位到"仍在录制的命令缓冲引用了被立即销毁的两个 Buffer 和一个 ImageView"）、
`codex/01a03d5f/0382`（2026-08-27，找到遗漏：延迟删除只覆盖 FBO/Texture）、
`codex/01a03d5f/0557`（2026-08-29，第一阶段提交 `d96a823`）、`codex/01a03d5f/0579`（同日，第三组风险）、
`codex/01a03d5f/0592`（同日，三组 commit 全部完成）；
仓库证据：SPEC D-18 / P-22、提交 `83e867b` / `f2904a6` / `d96a823` / `71d4110` / `d12a707`

### 6.6 第二层原因：粒子 `UpdateVulkan()` 是在已绑定 HDR framebuffer 的 pass 内被调用的

**现象**：即使资源不再被销毁，场景切换后仍有大量 validation（在活动 render pass 内 reset descriptor pool、
执行 copy/dispatch）。

**根因**：`ParticleSystemGPU::UpdateVulkan()` 会录 dispatch、barrier、copy，但它的触发点在粒子绘制 pass 内部——
而那时 HDR framebuffer 已经绑定（即已 `BeginRenderPass`）。Vulkan 禁止在 render pass 内做 compute dispatch / copy；
同时粒子用的 descriptor pool 是单份且每帧直接 reset。

**决策**：把粒子模拟**从 `ParticlePass` 拆到所有 render pass 之前**，绘制 pass 只保留 draw；
descriptor pool 改为按两帧槽独立；Vulkan 下地形、草地与当时的 2D-atlas IBL 明确禁用，
避免未完整接通的 descriptor 或 compute 命令混入主几何帧。审查确认 `RenderPipeline()` 是编辑器唯一实际入口，
粒子更新不会同帧执行两次。

**原因**："先隔离未完成路径，再逐个接通"比"一次性全接通然后被 146 条 validation 淹没"高效。
这条隔离策略后来逐个解除：草地（`ece1114`）、流体（`8af2418`/`072d6a0`）、IBL cube 化（`5c476e4`）。

**引证**：`codex/01a03d5f/0561`（2026-08-29，确认核心调用链）、`codex/01a03d5f/0567`（同日，落代码）；
仓库证据：提交 `71d4110`、SPEC §1 隔离与解禁记录

### 6.7 validation 51 → 0 的六类非法状态

**现象**：首轮 `--vulkan` 跑真实 mesh 时 validation 报 51 条错误，并出现 `VK_ERROR_DEVICE_LOST`。

**根因**（六类，逐条对应 validation 报告）：
1. CSM 槽映射错误；
2. `samplerCube` 绑到了 2D 占位纹理；
3. depth layout 违反 VUID-09600；
4. shadow map layout 从 `UNDEFINED` 直接使用；
5. shader 声明了未被消费的 vertex attribute + SSAO staging 越界；
6. **UBO descriptor offset 未按 `minUniformBufferOffsetAlignment`(256) 对齐**——真实 mesh 的 device lost 根因
   （dispatcher 每段 UBO 起始 offset 由 std140 大小累加而来，如 768B 段后 768+768=1536 非对齐）。

**决策**：`e1b645d` 按 validation 报告逐类修复；`c0c1472` 把打包大小一律 round up 到 256 对齐；
`d0c783e` 用 1×1 白色 2D/CUBE 占位纹理兜底所有未绑定 descriptor 槽防 device lost；
`e7c9e54` renderFinished 信号量改按 image 一比一创建（规避 VUID-00067 跨帧复用），acquire 改独立 fence host 等待；
`f0e0822` 场景 renderpass 按帧内容决定 loadOp（已有几何输出的 pass 用 LOAD，否则空 pass `loadOp=CLEAR` 会清掉
先前 GeometryPass 的输出导致视口黑屏）；`43ecb11` 退出时先释放 ImGui 描述符再关后端（c0000005，WinDbg minidump 定位）。

**原因**：这六类里最贵的两条是 #6（对齐）与 loadOp——前者表现为随机 device lost 极难归因，
后者表现为"显然画了但视口是黑的"。教训是"Vulkan 的对齐要求必须当成布局的一部分写进打包函数"，
以及"空 pass 的 loadOp 不是无害默认值"。

**引证**：仓库证据：SPEC §2 Phase 8.2"运行期稳定性修复（validation 51 → 0）"整段与 P-18/P-19/P-20/P-21/P-23；
语料侧：`codex/01a03d5f/0605`（2026-08-29，当前进程 validation 错误日志为空 + `globalOffset=4608` 且首列非零矩阵）

### 6.8 validation 门控：Debug 默认开、Release 关、环境变量可强制

**现象**：phase-8.2 排查 device lost 期间曾临时无条件强制开启 validation（TODO 挂在头文件）。

**根因**：六类根因修完、validation 归零后，完全移除会丧失排查能力；永久强制开启又拖慢 Release 运行。

**决策**：`VulkanContext::s_EnableValidation` 为运行时静态变量，`ResolveValidationEnabled()` 规则：
`ENGINE_VULKAN_VALIDATION` 环境变量（=1 开 / =0 关）优先，否则 Debug 开、Release 关。

**原因**：环境变量是"不影响日常运行、需要时一条命令开启"的折中。
这条被写进 D-19 与 `.claude/rules/vulkan.md`，成为后续每次排查的标准入口
（例：`ENGINE_VULKAN_VALIDATION=1 Editor.exe --vulkan`）。

**引证**：仓库证据：SPEC D-19、提交 `38884dd`（2026-08-29 "validation 还原按构建门控 +
清理黑屏调试打印"）、`.claude/rules/vulkan.md` D-19

---

## 七、S8 期：功能收尾（2026-08-30 ~ 09-02）

### 7.1 IBL cube 化：2D atlas 被当成 `samplerCube` 用

**现象**：PBR 环境光照不生效；`m_IBLReady` 被强制保持 false（前一阶段为规避 2D-atlas 被当 cube 用的类型不匹配）。

**根因**：Irradiance/Prefilter 输出是 2D 横向 atlas，而 PBR shader 声明的是 `samplerCube`；
`VulkanIBLGenerator` 的 Prefilter 还只生成单个 mip（roughness=0.5），而 GL 路径生成 5 级 mip。

**决策**：输出改成 6-layer cube-compatible image（CUBE view 全 mip 供 PBR 采样 + 每 mip 一个 2D_ARRAY view 供
compute 写）；Prefilter 生成 5 级 mip 链（roughness = max(mip/4, 0.05)，与 GL 一致）；`m_IBLReady` 恢复 true。
顺带修复 skybox 不可见：Skybox.glsl 的 `u_ViewProjection` 走独立 mat4 push constant，而 dispatcher 的 PC 打包
只填 `u_Transform` → 零矩阵顶点退化；PC 打包改为 128B 通用块按 uniform 名匹配。

**原因**：这是"先保证类型正确、再保证数值一致"的顺序——之前的 2D atlas 方案在 Vulkan 上根本不成立，
不是精度问题是类型问题。改动后 shader 卷积主体抽成共享函数，GL 分支零变化。

**引证**：仓库证据：SPEC §1"IBL cube 化（`5c476e4`）"与"skybox 不可见修复（`a22e9dc`）"、P-24；
语料侧：`codex/01a03d5f/0579`（2026-08-29 曾指出"当前 IBL 输出是 2D atlas 却被 PBR 当作 samplerCube 使用"）

### 7.2 粒子 billboard 可见：descriptor pool 缺 `STORAGE_BUFFER` 导致 alloc 静默失败

**现象**：粒子数据算出来了但画面上没有粒子。

**根因**：两类问题叠加——(1) per-frame descriptor pool 的 sizes 表里没有 `STORAGE_BUFFER`，
dispatcher 的 SSBO 绑定 alloc **静默失败**（只有 validation 会报 pool 类型缺失），draw 被丢弃；
(2) `SceneState` 没有 SSBO 槽，dispatcher 也不支持空顶点输入的 `DrawArraysInstanced`。

**决策**：补 `STORAGE_BUFFER` 到 pool；`SceneState` 增加 SSBO 槽 + `StorageBuffer::Bind` 记录；
dispatcher 支持 `STORAGE_BUFFER` descriptor 与空顶点输入；PC 打包覆盖 `{u_View, u_Projection}` 布局；
`DrawArraysInstanced` 真实录制（`vkCmdDrawInstanced`）；粒子系统 Vulkan 强制 direct draw。
顺带修复 IBL 资源退出泄漏（`~VulkanIBLGenerator` 从 default 改调 `Shutdown`——SkyboxSystem 从不调
`Shutdown/Clear`，3 image + 9 view + compute 管线/pool/sampler 从不销毁）。

**原因**：这条教训被固化成 P-27："descriptor pool 缺新 descriptor 类型时 alloc 静默失败 →
draw 被丢弃（仅 validation 报 pool 类型缺失）——新增 descriptor 类型时先补 pool"。

**引证**：仓库证据：SPEC §1"粒子 billboard 可见（`f6a26a9`）"与 P-27、P-25；提交 `f6a26a9`、`eea850b`（2026-08-30）

### 7.3 草地 billboard 接通 + FS 黑色剪影：std140 镜像按 C++ 直觉补 padding（D-23）

**现象**：草地 billboard 接上后草可见、风摆与分布正确，但**草是全黑剪影**。
迷惑点：validation 0 报错、buffer 内容"按 CPU 语义回读正确"（0.3 在）、VSUBO 正常、GL 后端正常。

**根因**：`GrassFSDirLightStd140` 误按"vec3 各占 16B 槽"把 `Intensity` 放在 offset 32、数组步长 48B；
而 std140 规则下"最后一个 float 恰好填满前一 vec3 的 16B 槽尾"时，float 必须紧贴前一 vec3（offset 28），
struct 大小 32B、步长 32B。GPU 按 std140 解释时尾部标量全部错位
（`NumDirLights` 读 @64 实际写在 @96、`AmbientStrength` 读 @80 实际写在 @112）→ lighting=0 → 黑剪影。
更讽刺的是此前记录的"逐字节一致"结论来自 **cpp 结构体的 static_assert 自证**——镜像本身写错时 assert 只会确认错误。

**决策**：按 GLSL 规则逐槽推导布局，修复后 GrassFSUBO 块 = 96B（数据 84B 按块对齐 round）；
判据写进 D-23：std140 只把 `vec3/vec4/mat/数组/结构体数组首地址` 对齐到 16B，**标量成员从不强制 16B 对齐**。
用 RenderDoc 反射的块大小交叉验证（本次 FSUBO 反射 84B vs 镜像 128B，一眼即穿）。

**原因**：诊断路径值得记录：纹理/`v_Color` 二分实验排除 → descriptor 指针比对 + invalidate 回读证明
"CPU→内存→descriptor"全链正确 → RenderDoc `debug_pixel` 实证 FS 端 `u_AmbientStrength=0.0` 且反射块大小 84B
暴露布局错位。修复后 8291 草叶像素 100% G>R、0% 纯黑，validation 0，GL 回归无异常。

**引证**：仓库证据：SPEC D-23 与 P-31、提交 `b9cd8f4`/`e4a3f72`（2026-08-31）、
`docs/vulkan-migration/SPEC.md` §6"功能遗留清零"；语料侧：`codex/01a03d5f/0329`（2026-08-26，
首次引入 `spirv-cross --reflect` 交叉验证布局的方法）

### 7.4 screen-space 流体 4-pass 接通：146 条连环 validation

**现象**：流体模拟与渲染链在 Vulkan 下接通时报出 146 条 validation。

**根因**（五类，逐条对应 P-34）：
1. 附件 usage 缺 `TRANSFER_SRC`/`TRANSFER_DST`（oldLayout/newLayout-01212/013）；
2. D24S8 的 barrier/copy aspect 需 `DEPTH|STENCIL`，但 D32_SFLOAT 只能 DEPTH（03320/09601）；
3. `vkCmdCopyImage` 要求 src/dst **精确同格式**（01548）——Editor HDR 用 `DEPTH_COMPONENT`(D32_SFLOAT)，
   而拷贝 FBO 误配 DEPTH24STENCIL8；
4. `sampler2D` 采 depth 的 descriptor view 不得含 STENCIL aspect（01976）；
5. 双附件 render pass 上 attachment 间 blend/writeMask 不同需 `independentBlend`（00605）。

**决策**：拷贝 FBO 格式跟源格式走（DEPTH_COMPONENT 而非想当然的 D24S8）；depth aspect 按 image 实际格式定；
depth 采样用独立 depth-only view（`GetDepthAttachmentSampledView`）；device 创建时启用 `independentBlend`。
另：大块参数走 std140 UBO（VS 144B / smooth 32B / composite 192B），smooth 原 20B 小 push constant
超出 dispatcher 128B 通用 PC 打包（仅 ≥64B 触发）覆盖范围，故 shader 改 UBO 而非扩 PC 机制；
`sceneColor`/`sceneDepth` 经 `vkCmdCopyImage` 拷独立 image（规避反馈环 + composite pass 内 depth attachment
layout 冲突）；Vulkan 禁止嵌套 render pass，`RenderVulkan` 入口先结束 caller HDR pass，composite 前重新 Bind
（`loadOp=LOAD` 保内容）。

**原因**：这五类都不是"算法错"，而是 Vulkan 附件/格式/aspect 的显式契约。结论写进 D-26：
"新增『GL 风格即时多 pass 渲染』接 Vulkan 时按同套路：End 活跃 pass → 各自 FBO Bind/Unbind →
拷贝所需场景纹理（注意 D32_SFLOAT 是 DEPTH-only aspect）→ 重新 Bind caller FBO → 最终 pass"。

**引证**：仓库证据：SPEC D-26 与 P-34、提交 `072d6a0`/`40ae294`/`8af2418`（2026-08-31）；
语料侧：`claude-code/c890185e/0001`（2026-08-22，论文侧对"Vulkan 50000 粒子 90.226ms、加速比 0.199×"的质疑，
是这条优化线的起点之一）

### 7.5 流体闪烁斜条纹事故：后端专属症状的四件套

**现象**：仅 Vulkan 后端 SPH 流体出现粒子闪烁 + 斜向条纹，GL 后端正常。
外部（Gemini）给出四条 compute 侧指控（SortedIndices 索引层级脱节 / CellStart 原地累加 /
缺 gridMin 与邻域越界裁剪 / 缺 compute 间内存屏障），逐行验证**全部证伪**——
都是跨后端通用逻辑，解释不了单后端症状。

**根因**（四条，全部在刚接通的 Vulkan 渲染链路）：
1. 厚度 pass 的通用 UBO 槽 1 被 smooth 迭代换成 32B `SmoothUBO` 后未重绑，
   144B 的 `FluidParticleVSUBO` 块在 `robustBufferAccess` 关闭下越界读相邻堆内存 → 厚度 billboard 错误投影成斜条带且逐帧闪烁；
2. `SmoothUBO` 的 H/V 共用单缓冲，`SetData` 立即 memcpy，同命令缓冲内先录制的 H-draw 在 GPU 执行时
   只能读到最后写入的 `Horizontal=0` → 四次平滑全竖向；
3. composite UBO std140 标量错位一格：GLSL 在 @172 读 `u_FresnelPower`，CPU 打包在 @172 放了 `0.0f` 垫片 →
   `RefractionStrength` 实际读到 4.0（折射偏移恒饱和 clamp ±0.03 → 块状斜纹）、`RefractiveIndex` 读到 0.12；
4. `ClearColorOnly` 在 Vulkan 是空壳（只有 `Clear()` 真录 `vkCmdClearAttachments`）且 thickness render pass
   `loadOp=LOAD` → R16F 厚度跨帧加色累加；叠加 `VulkanFramebuffer::Resize` 无同尺寸守卫每帧销毁重建 5 套 FBO
   （attachment 基线 UNDEFINED + 队列等待）→ 闪烁与拖影。

**决策**：`7505bea`（厚度重绑 + smooth 拆 H/V 双缓冲）、`65ca980`（composite 打包对齐 GLSL 标量序列 @172=FresnelPower）、
`127c6cb`（thickness 改 `Clear()` + Resize 同尺寸守卫）、`e50a14f`（`RefractiveIndex` 与 GL 一致硬编码 1.333）。

**原因**：方法论被沉淀为"后端专属渲染症状优先查该后端新接通链路的四件套：通用绑定槽抢占、小 UBO 同帧覆写、
std140/push-constant 镜像对齐、清屏/同步 stub；审稿式指控先按跨后端/单后端分类再逐条验代码"。

**引证**：仓库证据：提交 `4d374fa`（2026-09-02，四根因与排查方法论沉淀）、`7505bea`/`65ca980`/`127c6cb`/`e50a14f`（2026-09-02）；
注意：本条依据的主要是仓库提交说明，语料分片对本事故覆盖较少（该事故发生在 09-02，语料覆盖到 2026-10-06 但主题命中稀疏）

### 7.6 Vulkan SPH 每帧固定开销优化：descriptor set 按帧槽缓存 + barrier dstStage 收窄（D-24/D-25）

**现象**：Vulkan Compute 与 CUDA 在 PCISPH 50k 上的差距，很大一部分不在 kernel 而在每帧固定开销：
PCISPH 模式每帧 27 次 `descriptorPool->Allocate` + 全量 Write + `UpdateSet`（约 163 个 `VkWriteDescriptorSet`），
以及 29 个全局 barrier。

**根因**：Vulkan 的 descriptor 绑定是显式 host 侧成本，CUDA 每次 launch 零绑定成本；
而 29 个 barrier 里 25 个的 `dstStage` 原为 `COMPUTE|VERTEX|FRAGMENT`，帧内 dispatch 之间的消费者只有 compute，
携带 graphics dst 迫使驱动为 graphics 阶段建立同步域（无效等待）。

**决策**：D-24 —— 把每 dispatch 的 alloc+write 改为**按 frame-in-flight 槽位（2）缓存的 persistent descriptor set**
（`CachedSets[2][8]`，索引 density/WCSPH-force/pcisph5 级/simulate），专用持久 `CachedPool` 不随帧 Reset，
设备级 Shutdown 才销毁；D-25 —— barrier 拆两档：帧内 dispatch 间 25 个用 compute→compute，
仅 grid 之后（publish particle 给 render pass）与 simulate 末尾 2 个保留全 dst 掩码。

**原因**：dynamic offset 方案被否——UBO 是专用小 buffer、句柄恒定，persistent binding 更简单且收益全覆盖。
实测收益（RTX 3050 Ti Laptop，PCISPH 50k，validation 0）：密度逐位一致，
`Compute_ms` 80.3/74.4/85.0/85.3/85.7 vs 定稿轮 88.4ms，**收益 3-11%**（Run1 快 9%、均值约 6%）。

**引证**：仓库证据：SPEC D-24/D-25 与实测数据段、提交 `950cd9c`/`eb3e5b9`（2026-08-31）、
`e12701a`（同日回写实测数据）

---

## 八、CUDA 互操作的边界（跨主题，但直接决定 Vulkan 能走多远）

### 8.1 `ExternalMemoryHint::CudaInterop` 长期是断言占位（D-6）

**现象**：`VulkanStorageBuffer` 在 Phase 7 就加了 `ExternalMemoryHint::CudaInterop` 枚举，
但真正使用时是 `RELEASE_ASSERT` 未实现。

**根因**：CUDA-Vulkan 互操作需要 `VK_EXTERNAL_MEMORY_HANDLE_TYPE_*` + Win32/Fd handle 导出导入链路，
Phase 7 主线不引入；原计划标"Phase 7.5 实装"。

**决策**：ADR-0002 的激进路线让"Phase 7.5"这个独立阶段消失，本项改为**按 CUDA sidecar 迁移触发**，
不挂在固定 phase 标签下。上层 API 透传该枚举即可。

**原因**：这是"不要把占位符当承诺"的实践——枚举留着是为了接口形状稳定，但明确记录"当前断言未实现"，
避免后来者以为只是配置开关。

**引证**：仓库证据：SPEC D-6、`.claude/rules/vulkan.md` 文件映射表的 `ExternalMemoryHint::CudaInterop` 说明、
提交 `2625fa4`（2026-05-16"VulkanStorageBuffer 加 ExternalMemoryHint 占位"）

### 8.2 2026-07 的决定：CUDA-Vulkan 互操作在当前阶段不恢复

**现象**：CUDA sidecar 在 2026-07 被重新引入（`exp/cuda-reintroduction`），自然的问题是"要不要顺手把
Vulkan external 互操作也恢复"。

**根因**：Vulkan-CUDA 互操作不在当前范围；而且真正需要它的场景（用 Vulkan 渲染 + CUDA 仿真）
在本项目里并不成立——主渲染是 OpenGL，CUDA 走的是 GL 互操作。

**决策**：明确"当前阶段不恢复"：`CudaVulkanInteropContext.{h,cpp}` 标注该状态；
死枚举（`InteropBackend::VulkanExternal/CudaVulkan`）在 2026-07-18 被彻底删除而非保留占位。

**原因**：用户当时的取舍原则是"不为假设需求设计"——保留无实现的枚举只会让代码看起来支持某个能力。

**引证**：`claude-code/246634fc/0001`（2026-07-18，用户列出的四个待决问题中第 3 条：
"CudaVulkan 互操作：本次完善彻底删除死枚举（未来重做时再加），还是保留枚举占位只是删 label 函数？倾向彻底删——
『不为假设需求设计』原则"）；
仓库证据：`docs/cuda-reintroduction-report.md`（`CudaVulkanInteropContext.cpp` 532 行 / `.h` 95 行标注"当前阶段不恢复"）、
提交 `f0ece84`（2026-07-18 "remove dead InteropBackend enums VulkanExternal/CudaVulkan"）

### 8.3 后果：`--vulkan` 与 CUDA 加速不能同时生效

**现象**：`--vulkan` 下粒子/流体的 CUDA 加速路径不可用。

**根因**：CUDA 走的是 `cudaGraphicsGLRegisterBuffer` 那套 GL 互操作；Vulkan 后端下没有 GL 资源可注册。
`Engine/src/Renderer/ParticleSystemGPU.cpp` 的 CUDA 分支依赖 GL buffer 句柄，Vulkan 路径只能走
Compute（`UpdateVulkan`）。

**决策**：接受这个边界，不做 Vulkan-CUDA 互操作。Vulkan 的性能收益来自"compute 后端可对比"与
"消除 CUDA-GL 的隐式同步"，而不是"在 Vulkan 下叠加 CUDA"。

**原因**：（推测）这也解释了为什么论文的 Vulkan 定位是"Compute 基准"而非"生产路径"——
生产路径（答辩演示）用 OpenGL + CUDA sidecar，Vulkan 用于可控的三后端对比实验。

**引证**：仓库证据：SPEC §6"其余：…CUDA-Vulkan 互操作（`docs/cuda-reintroduction-report.md` 明确当前阶段不恢复）"、
`docs/cuda-reintroduction-report.md` §51-52 表；语料侧：`codex/019d290b/0535`（2026-03-26，
当时的设计是"`vkext` 会明确日志并回退到 CudaGL"，即两者从未真正并行）

---

## 遗留问题

以下条目在语料或仓库中明确仍开放（截至 2026-09-02 的本轮收尾）：

1. **`DrawArraysIndirect` 在 Vulkan 下仍是 stub**（P-12）。当前用 `m_UseIndirectDraw=false` 走 instanced 规避；
   真要做需新建 SSBO ID → `VkBuffer` 映射表。（来源：SPEC P-12 / §6 backlog）
2. **Bloom 未接通**。后处理段依赖 GL ID 传递改 view 直通，参照 tone mapping 先例。（SPEC §6 backlog 5）
3. **SSAO 未接通**。涉及 `VulkanTexture` 的 `RGB_Float` 上传与 callerFBO 语义。（SPEC §6 backlog 6）
4. **地形 pass 未接通**。Terrain UBO/descriptor 尚未接入 dispatcher；当前 Vulkan 分支只保留
   `UpdateTerrainMeshes` 的纯 CPU 数据更新（草地 placement 依赖它，`55537a5`）。（SPEC §6 backlog 9）
5. **物理调试线框未重定向**。debug 兜底队列仍指向 swapchain，未改为画进场景 renderpass。（SPEC §6 backlog 10）
6. **CSM 阴影在 Vulkan 下未真正生效**：`SceneRenderer.cpp:337-343` 注释记载 CSM 模式下主 shadow map FBO
   从未执行 renderpass，地形也不写入 shadow map。GPU 计时器实测 `ShadowPass GPU avg 0.000ms` 即此空转的反映。（SPEC §6 遗留 3）
7. **单 pair 且嵌在 render pass 内的 GPU 计时会退化为 0**（Play 模式无拾取重录时）。需把测量点移出 pass，
   或启用 synchronization2 的 `vkCmdWriteTimestamp2`。（SPEC D-21 局限）
8. **`GrassRenderSystem` 的 push constant 未反射**：`EnsureVulkanComputeResources` 中该段被注释掉
   （当前草地 shader 无 PC）；未来给 `grass_placement.glsl` 加 PC 需手动补齐。（OpenCode 评审 §8 低风险 5）
9. **`VulkanTextureCubemap` 析构顺序依赖**：`VulkanContext` 已销毁时 `Destroy()` 直接 return，导致
   `vkDestroySampler`/`vkDestroyImageView`/`vmaDestroyImage` 全部跳过（句柄泄漏而非崩溃）。
   评审建议补 `VulkanAllocator::IsInitialized()` 兜底。（OpenCode 评审 §4.3）
10. **`VulkanIBLGenerator` 的 envCube layout 隐含假设**：`Generate()` 假设 `envCubeView` 已处于
    `SHADER_READ_ONLY_OPTIMAL`（依赖 `UploadFaces` 末尾的 layout transition）。
    建议在 `Generate()` 内显式插入 image barrier，而非依赖外部状态。（OpenCode 评审 §8 中风险 2）
11. **粒子 SPH 的 `SurfaceNormal` 占位 buffer**：`binding=8` 用 alive list 占位（因粒子默认 `SurfaceTension=0`）。
    若未来启用粒子表面张力，shader 会向 alive list 写表面法线数据、损坏 alive list。
    需加 `RELEASE_ASSERT(SurfaceTension == 0.0f)` 或专用 dummy buffer。（OpenCode 评审 §8 中风险 1、SPEC P-16）
12. **`feature/vulkan-drawindexed` 是否合回 main 由用户决定**（SPEC §6 工程化 12）——
    仓库侧记录显示该分支的提交已在 main 上（2026-08-31 之后的 Vulkan 提交可在 `main` 的 git log 中查到），
    但"合回时机"这个决策点在 SPEC 里仍记为待办，不再改动。
13. **重跑记录缺失**：`d96a823`/`71d4110`/`d12a707` 三组修复之后的"打开物理系统.scene"端到端复验，
    在语料里只到"我用你同样的操作再跑一次"这一步，没有最终的画面结论记录。属证据缺口，不作推测。

---

## 附：本文的引证方式说明

- 引证 ID 形如 `codex/019d290b/0078`，其中 `019d290b` 是会话 ID 前 8 位，`0078` 是该会话内的记录序号；
  `claude-code/ses_xxx/nnnn` 同理。这些 ID 直接抄自 `.tmp/ai-history-corpus/topics/03-vulkan-migration.md`
  的分片标题（`## \`ID\` · 时间戳 · 角色`），可在原始语料里逐条回溯。
- 时间一律取分片标题里的时间戳（UTC），换算北京时间需 +8 小时；因此"2026-03-26T08:36Z"实际是本机 3 月 26 日下午。
- 标 **仓库证据** 的条目来自代码、文档（SPEC/ADR/rules）或 `git log`，不依赖语料。
- 凡是推断而非直接证据的结论，标注「（推测）」。
