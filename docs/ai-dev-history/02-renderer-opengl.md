# 渲染器与 OpenGL 后端：问题-决策记录

> **覆盖时间段**：2026-02-27 → 2026-08-29（语料内最早命中 2026-02-27 的粒子/卡顿描述，最晚 2026-08-29 的 Vulkan 视口空白收尾）
> **语料来源**：`.tmp/ai-history-corpus/topics/02-renderer-opengl-part1.md`（414 条）与 `-part2.md`（328 条），合计 **742 条**命中；其中 `codex` 645 条、`claude-code` 97 条。交叉检索 `.tmp/ai-history-corpus/messages.jsonl`（15681 条）与 git 提交历史。
> **体例**：每条含 **现象 / 根因 / 决策 / 原因 / 引证**。引证 ID 原样抄自分片标题（`来源/会话前8位/序号`），并标注大致日期。凡语料未直接证实、由代码与提交历史推断的结论，统一标注「（推测）」。
> **重要前提**：本项目在 2026-02-21 → 2026-03-04 之间从 OpenGL 3.3 升到 4.3，2026-04 起才出现 Vulkan 后端，2026-07 才形成三后端 benchmark。**不要用今天的架构去读三个月前的记录**——本文在需要时会明确锚定「当时的代码状态」。

---

## 目录

- [一、渲染管线编排：Pass 队列与执行顺序](#一渲染管线编排pass-队列与执行顺序)
- [二、Shader 组织与双路径](#二shader-组织与双路径)
- [三、Framebuffer / MSAA / HDR / 后处理链](#三framebuffer--msaa--hdr--后处理链)
- [四、IBL：从彩虹色块到 immutable storage](#四ibl从彩虹色块到-immutable-storage)
- [五、阴影：CSM + PCF 的边界](#五阴影csm--pcf-的边界)
- [六、粒子与流体渲染](#六粒子与流体渲染)
- [七、编辑器视口 / picking / gizmo](#七编辑器视口--picking--gizmo)
- [八、中文文字渲染与字体图集](#八中文文字渲染与字体图集)
- [九、渲染侧性能结论（与性能专文分工）](#九渲染侧性能结论与性能专文分工)
- [十、遗留问题](#十遗留问题)

---

## 一、渲染管线编排：Pass 队列与执行顺序

### 1.1 Pass 队列的「注册顺序」不等于「执行顺序」

**现象**
`.claude/rules/renderer.md` 把管线写成一条线性顺序：`Shadow → Terrain → Grass → Geometry → Skybox → Particle → Fluid → PostProcessing`。但实际代码里 `SceneRenderer::RenderPipeline()` 是**分组执行**的，而且同一批 Pass 会被执行**两次**（SSAO 前一次、MSAA 分支或非 MSAA 重绘再一次）。

**根因**
Pass 注册顺序是「声明顺序」（`m_PassQueue.push_back` 依次为 `LightCollect`、`ShadowPass`、`TerrainPass`、`GrassPass`、`SSAOPass`、`GeometryPass`、`SkyboxPass`、`ParticlePass`、`FluidPass`），但 SSAO 需要**当前帧几何深度**，所以 2026-03-15 把 SSAO 从「几何之前」挪到了「几何之后」（提交 `cdb7f44`）。挪位置后原来的线性描述就失效了，`RenderPipeline()` 里改成显式按组挑 Pass 执行：

- Shadow 组（`LightCollect` + `ShadowPass`）单独用 `PROFILE_SCOPE("ShadowPass")` 计时
- 几何组（`GeometryPass` / `SkyboxPass` / `TerrainPass` / `GrassPass`）先跑一遍「只写深度」
- 再跑 `SSAOPass`
- MSAA 分支：重新 `BindMSAA()` + `RenderGeometryAndSkybox()` + `BlitMSAA()`
- 非 MSAA 分支：清屏后 `RenderGeometryAndSkybox()` + `RenderParticlePass()` 再画一遍
- 然后 `RenderFluidPass()`，最后后处理输出到 `targetFBO`

**决策**
保留分组执行，并在代码里用注释固化「为什么这里要分两段跑」：

```cpp
// 先写入当前帧几何深度，供后续 SSAO 采样
// SSAO：在几何渲染完成后执行，使用当前帧的深度
// GeometryPass 消费上一帧的 m_SSAOBlurredTexID（首帧为 0，自动跳过）
```

**原因**
这是被 SSAO 时序 bug 逼出来的结构。2026-03-15 的提交 `cdb7f44` 原文写着：**「SSAOPass 原来在 GeometryPass 之前执行，但 HDR FBO 已在 SSAO 之前 Clear，导致 SSAO 采样到全为 1.0 的深度，SSAO 功能完全失效。现在改为：几何渲染完成后再执行 SSAO，使用当前帧的真实深度。GeometryPass 消费上一帧的 SSAO 结果（标准 1 帧延迟做法）。」**
代价是几何要画两遍（MSAA 路径尤甚），但比 SSAO 直接失效要好。文档里的线性顺序没随代码更新，属于文档债。

**引证**
- `codex/019cf132/0099`（2026-03-15，SSAO 时序问题被静态审查发现）
- `codex/019cf132/0101`（2026-03-15，列出该时段 23 条提交，其中 `5aa7ed2 修复：SSAO pass 移到 Geometry 之后，解决采样清空深度的 bug`）
- 提交 `cdb7f44`（2026-03-15，`fix: SSAO pass 移到 Geometry 之后，解决采样清空深度的 bug`）
- 代码事实：`Engine/src/Renderer/SceneRenderer.cpp:659-770`

---

### 1.2 compute dispatch 必须移出 graphics render pass

**现象**
2026-08-29，Vulkan 路径下场景切换后画面空白，validation layer 报大量错误，其中一类是「在活动的 render pass 内做 copy/dispatch / 重置 descriptor pool」。

**根因**
粒子系统的 `UpdateVulkan()` 会录入 dispatch、barrier 和 copy，但它当时是从**已经绑定了 HDR framebuffer 的粒子绘制 pass 内部**触发的；同时 descriptor pool 每帧直接 `vkResetDescriptorPool`，跨帧复用。

**决策**
把模拟与绘制彻底拆开：粒子 `Update` 移到所有 render pass 之前，绘制 pass 只保留 draw；descriptor pool 改为按 Vulkan 帧槽（双帧）独立。OpenGL 侧早就是这样做的，代码注释固化了这条约束：

```cpp
// compute dispatch、barrier 与异步回读 copy 必须在任何 graphics render pass 之外录制。
UpdateParticleSystems();
UpdateFluidSystems();
```

**原因**
这条约束在 OpenGL 下只是「性能/正确性」层面的最佳实践（GL 有隐式同步，写错了也常常能跑），到 Vulkan 就变成了**硬性合法性要求**：render pass 内部不允许录 dispatch。所以同一份 `SceneRenderer` 编排要能同时喂两个后端，只能把「模拟」和「绘制」在顶层就分开。

**引证**
- `codex/01a03d5f/0424`（2026-08-28，指出「粒子/地形路径还在活动 render pass 内重置 descriptor pool、执行 copy/dispatch」）
- `codex/01a03d5f/0561`（2026-08-29，「粒子 `UpdateVulkan()` 会录入 dispatch、barrier 和 copy，但目前它是从已绑定 HDR framebuffer 的粒子绘制 pass 内触发的」）
- `codex/01a03d5f/0575`（2026-08-29，「第二阶段完整构建成功，粒子 compute/copy 已移出 render pass，descriptor pool 也已按帧槽拆分」）
- 提交 `71d4110`（2026-08-29，第二阶段）

---

### 1.3 `SceneRenderer::m_Context` 每帧清空 → 粒子/流体/草地被每帧重建

**现象**
2026-03-13。粒子/流体状态无法跨帧累积，CUDA/GL 互操作资源与 GPU buffer 被反复重建，草地缓存持续抖动。

**根因**
`SceneRenderer` 把「当前场景」存在 `m_Context` 里，用 `m_Context.Registry` 判断「是否切场景」来决定要不要清缓存；但 `EndScene()` 在**每帧末**都会把 `m_Context` 清成 `nullptr`。配合 `EditorRenderController` 每帧都调 `BeginScene()/EndScene()`，判据永远为真：

```cpp
// 实际每帧都执行
m_ParticleSystems.clear();
m_FluidSystems.clear();
m_FluidEmitted.clear();
m_GrassSystem.Shutdown();
```

**决策**
把「场景切换」的判据从「每帧重置的 Context」改成稳定标识（场景指针/ID 比较），缓存清理只在标识真正变化时执行。

**原因**
这是典型的「状态标志每帧无条件 set」类错误——用一个每帧归零的字段去表达跨帧语义。它同时解释了为什么 Edit 模式下每次属性变化都会重建 CUDA sidecar（日志里几十次重复初始化），也解释了草地在某些情况下「看不到」：缓存被反复清空重建。

**引证**
- `codex/019ce580/0084`（2026-03-13，定位过程）
- `codex/019ce580/0089`（2026-03-13，完整 findings，P1 级）
- `claude-code/3e5be800/0000`（2026-03-11，用户观察到千万粒子时的异常）
- `claude-code/3e5be800/0001`（2026-03-11，用户原话：「日志中粒子系统 CUDA sidecar 被重复初始化了几十次（Edit 模式下每次属性变化都重建）」）

---

## 二、Shader 组织与双路径

### 2.1 单文件 `#type` pragma 分段

**现象**
早期（2026-02-21 起）着色器散落在 C++ 字符串里，改一次 shader 要重编译整个 Editor。

**决策**
2026-02-24 的 `2124989`（`Phase R2-R4+S2-S6 着色器外部化 + Material 系统 + SceneRenderer 抽离`）把 shader 外置为 `assets/shaders/*.glsl`，单文件内用 pragma 分段：

```glsl
#type vertex
#version 330 core
...
#type fragment
#version 330 core
...
#type compute
#version 430 core
layout(local_size_x = 256) in;
```

**原因**
一条文件同时容纳多个 stage，好处是「同一套 uniform/struct 定义只写一次」，坏处是不能用常规 `.vert/.frag` 目录约定、必须靠 `#type` 解析器切分。这条约定被写进 `.claude/rules/shaders.md`，并配了两条硬约束：**`#type` 必须在 `#version` 之前**；**`#pragma`/`#define` 放在 `#type` 之后**。

**引证**
- `codex/019ce222/0002`（2026-03-12，Codex 自述审查标准：「Shader 是否遵守单文件 `#type` 分段，且 `#type` 在 `#version` 前」）
- `codex/019ce693/0000`（2026-03-13，同一条规则进入 `AGENTS.md`）
- 代码事实：`assets/shaders/` 全部文件首行即 `#type`；`.claude/rules/shaders.md:10-29`

---

### 2.2 渲染 shader 用 GLSL 330、compute 用 430+

**现象**
2026-02-28 GPU 草地立项时，项目还是 OpenGL 3.3（GLSL 330），根本没有 compute shader。

**根因**
Compute Shader 需要 OpenGL 4.3。

**决策**
`4aea4a1`（2026-02-28）把上下文版本从 3.3 升到 4.3，之后形成约定：**渲染着色器保持 330，compute 着色器用 430+**。GPU 草地、粒子、SPH、IBL、空间哈希全部按 430 写。

**原因**
渲染 stage 用 330 是历史包袱（升级上下文时不动已验证的渲染 shader，减少回归面）；compute 是新写代码，没有包袱，直接用 430 拿到 `layout(std430)`、`imageLoad/imageStore`、`local_size_*`。这条「版本分裂」是有意保留的，不是遗漏。

**引证**
- `claude-code/057eb791/0010`（2026-02-27，用户提出「你开个分支去进行 GPU 草地（T4）这个方案的编写」）
- 提交 `4aea4a1`（2026-02-28，正文首条即「升级 OpenGL 上下文版本 3.3 → 4.3，启用 Compute Shader 支持」）
- `codex/019ce222/0002`（2026-03-12，「渲染 Shader 是否保持 GLSL 330，Compute 是否 430+」）

---

### 2.3 `#ifdef VULKAN` 单源双路径（而非分叉两套 shader）

**现象**
2026-05，`feature/vulkan-backend` 分支要引入 Vulkan，需要让 36+ 个 `.glsl` 同时被 OpenGL 4.3 和 Vulkan 1.2+ 消费。Vulkan GLSL 强制显式 `layout(set=N, binding=M)`、push constant，不允许散装 default uniform。

**决策**
**单源 + `#ifdef VULKAN`**：`VulkanShader.cpp` 在 shaderc 编译选项里显式注入 `VULKAN=1` macro；OpenGL 分支代码原样不动。

```glsl
#ifdef VULKAN
layout(std430, set = 0, binding = 0) readonly buffer ParticlePool { ... };
layout(push_constant) uniform PushConstants { int u_AliveCount; float u_CellSize; } pc;
#define u_AliveCount  pc.u_AliveCount
#define u_CellSize    pc.u_CellSize
#else
layout(std430, binding = 0) readonly buffer ParticlePool { ... };
uniform int   u_AliveCount;
uniform float u_CellSize;
#endif
```

**原因**
被否掉的两个方案：**分叉两套 shader**（`*.gl.glsl` + `*.vk.glsl`）会让文件数翻倍、数学逻辑（如 SPH kernel）双份维护、bug 只修一边；**只留 Vulkan** 不可接受，因为毕设主演示路径走 OpenGL。ADR-0001 把这个取舍固化成了决策记录。

代价也写进了 ADR：可读性下降（`#ifdef` 散布）、复杂 shader 容易漏改一边、验证需要 `default` + `vs2022-vulkan` 双 preset 跑。到 2026-07 已迁移 20 个 shader（PBR、`grid_*`×3、`IBL_*`×3、`particle_{emit,simulate,render_args,compact}`、`sph_density/sph_force`、`sph_pcisph_*`×5、`fluid_{emit,simulate}`），未迁移的是 `grass_*`×3、`particle_billboard`、`fluid_{composite,depth,smooth,thickness,compact}` 及后处理/Skybox/Depth。

**引证**
- `docs/decisions/ADR-0001-shader-dual-path-opengl-vulkan.md`（2026-05-16，Status: Accepted，Originating commits `6ca3cb3`/`97750ae`/`93b2e2d`）
- `claude-code/4edd477c/0001`（2026-05-17，Phase 7 收尾任务上下文）
- `claude-code/ses_0ce6`（2026-07-05，更新 `.claude/rules/shaders.md` 中「已迁移」清单，语料记为 `claude-code/ses_0ce6/…`）
- 代码事实：`assets/shaders/IBL_Prefilter.glsl:5-32`（实际双路径写法）

---

### 2.4 shader 与字体也在吃相对路径

**现象**
2026-03-06，编辑器从不同启动目录拉起时，shader 加载、字体加载、地形高度图、cubemap、模型贴图、热重载 watcher 全都会失败。

**根因**
底层加载层（`OpenGLShader`、`OpenGLTexture`、`TerrainMeshGenerator`、`AudioClip`）直接用相对路径调文件 API，依赖「启动时 `current_path()` 恰好是项目根」。

**决策**
引入 `PathUtils` 的 `ProjectRoot / AssetRoot / LogsRoot` 路径服务，**底层统一把相对路径转绝对路径**，业务层只产出项目内相对路径。改动覆盖 shader、texture/cubemap、异步纹理解码、file watcher、audio、terrain heightmap、video、assimp mesh / bullet mesh collider。同时删掉 `Editor/CMakeLists.txt` 里的 `VS_DEBUGGER_WORKING_DIRECTORY`。

**原因**
只改 UI 面板（资产浏览器/属性面板）是「半残」方案：即使 UI 只产出相对路径，渲染器初始化时 shader 和字体仍会炸。所以必须一次把加载层做掉。

**引证**
- `codex/019cc166/0787`（2026-03-06，「不止资产浏览器。渲染器里的 shader、地形高度图、cubemap、模型贴图、热重载 watcher 都可能直接吃相对路径」）
- `codex/019cc166/0790`（2026-03-06，「shader 和字体本身也在吃相对路径」）
- `codex/019cc166/0817`（2026-03-06，两层闭环方案）
- `codex/019cc166/0994`（2026-03-06，快照 `a47aca3` + `d49fe5a`，列出接入的具体加载链）

---

## 三、Framebuffer / MSAA / HDR / 后处理链

### 3.1 渲染管线三个关键 bug：PBR 过暗 / Skybox 双重 Gamma / MSAA 失效

**现象**
2026-02-23，PBR 材质整体过暗；天空盒泛白；MSAA 打开后没有抗锯齿效果。

**根因**（三个独立问题）
1. **PBR 过暗**：漫反射项多乘了 `/PI`，与当时的经验光照标定不匹配。
2. **Skybox 双重 Gamma**：`Skybox.glsl` 采样天空盒贴图后没有线性化，而管线末端 `ToneMapping.glsl` 又会做 gamma，导致泛白。
3. **MSAA 失效**：MSAA 的目标 FBO 是 LDR FBO，但主场景渲染在 HDR FBO 上，两边对不上。

**决策**
`e46c6e0`（2026-02-23）一次修三处：
- PBR 移除 Lambertian 漫反射 `/PI` 因子，环境光 `0.15 → 0.3`
- Skybox 采样后 `pow(2.2)` 线性化
- **MSAA 目标从 LDR FBO 移至 HDR FBO**，双 Pass 保留 Entity ID，`BlitMSAA` 限制只写 attachment 0

**原因**
第 3 条的连带影响最深：MSAA 移到 HDR FBO 后，`BlitMSAA` 只 copy color attachment 0，而 Entity ID 在 attachment 1。这直接埋下了后面 2026-03-08 的 picking bug（见 7.1）。

**引证**
- 提交 `e46c6e0`（2026-02-23，正文三条与上面一一对应）

---

### 3.2 MSAA 下粒子渲染顺序：blit 后必须单独再画一次粒子

**现象**
2026-02-25，开了 MSAA 之后粒子消失。

**根因**
MSAA 路径是「先渲染到 MSAA FBO → `BlitMSAA()` resolve 回主 FBO」。粒子在 resolve 之前画的，被 blit 覆盖掉。

**决策**
`9ebe978`（2026-02-25）：**blit 之后单独跑一次 `RenderParticlePass()`**。这条逻辑一直保留到今天：

```cpp
m_HDRFramebuffer->BlitMSAA();
// Resolve 后单独绘制粒子，避免被 MSAA blit 覆盖掉
m_HDRFramebuffer->Bind();
RenderParticlePass();
```

同批还修了 VMware SVGA3D 兼容（`DrawArraysIndirect` → Instanced 回退、禁用 GPU timer、SPH 默认关闭），以及 `BurstCount` 语义拆分（配置值 + `PendingBurst` 触发值，避免每帧被清零）。

**原因**
粒子是 billboard + alpha 混合，本来就不吃 MSAA 收益；放在 resolve 之后画既省 resolve 成本，又不会丢。

**引证**
- 提交 `9ebe978`（2026-02-25）

---

### 3.3 viewport「显示尺寸」与「渲染尺寸」混用 → 画面糊、比例变形、gizmo 不重合

**现象**
2026-03-06，抽出 `EditorViewportController` 之后：物体明显「变瘪」、画面发糊、比例不对，坐标轴与物体重心不重合，点选会选到别的实体（gizmo 跑到灯光/空实体那边）。

**根因**（三条链同时断）
1. `EditorViewportController` 实现了 `ResizeCallback`，但 `EditorLayer` **实际没有绑定它** —— viewport 尺寸变了，`HDR / PostProcessing / Fluid` 还在用老尺寸做 tone mapping 和 bloom。
2. viewport 的「显示尺寸」和「渲染尺寸」被混用；`New/Open Scene` 拿「实际绘制图像尺寸」当 `Scene::OnViewportResize` 的逻辑尺寸。
3. picking 直接拿**显示坐标**去读 HDR FBO，没有按 FBO 实际像素尺寸换算。

**决策**
- 把 resize 回调真正接回 `SceneRenderer.ResizeHDR()`（该函数内部同步 `HDRFramebuffer->Resize` / `PostProcessing->Resize` / `FluidRenderer->Resize`）
- `EditorViewportContext` 增加 `RenderSize`，把显示尺寸与渲染尺寸拆成两个字段
- viewport 按 `ImGui` 的 framebuffer scale 计算实际渲染分辨率
- viewport 图像改成按 framebuffer 纵横比居中绘制（letterbox），不再硬拉伸
- picking 从显示坐标映射到 FBO 像素坐标

**原因**
这是重构引入的回归，不是新 bug。教训被 Codex 自己总结成一句：「拆 `ViewportController` 时把 `SceneRenderer.ResizeHDR()` 这条调用链断了」——**重构时最容易丢的不是逻辑，而是隐式的链路绑定**。中途还试了 DPI 缩放假设（怀疑 ImGui 用逻辑像素、FBO 用物理像素），最后确认是上面三条而不是单纯 DPI。

**引证**
- `codex/019cc166/0626`（2026-03-06，用户首次报告 W/E/R 与形变问题）
- `codex/019cc166/0643`（2026-03-06，决定 letterbox + Play 不渲染 gizmo）
- `codex/019cc166/0652`（2026-03-06，定位到 `ResizeHDR` 链被断）
- `codex/019cc166/0658`（2026-03-06，第一轮修复清单）
- `codex/019cc166/0702`（2026-03-06，DPI 假设）
- `codex/019cc166/0713`（2026-03-06，「窗口层只维护逻辑窗口尺寸，没有任何 framebuffer 尺寸或 content scale」）
- `codex/019cc166/0754`（2026-03-06，最终三条根因 + 改动清单）

---

### 3.4 SSAO：先 geometry 后 SSAO，非 MSAA 路径还要重绘

**现象**
SSAO 完全失效（采样到深度恒定 1.0）。

**根因**
SSAOPass 在 GeometryPass 之前执行，但 HDR FBO 已在 SSAO 之前 Clear，深度全是 1.0。

**决策**（两阶段演进，注意这里前后结论变了）
- **第一阶段**（2026-03-15，`cdb7f44`）：SSAO 移到 Geometry 之后，用当前帧真实深度；但 GeometryPass 消费**上一帧**的 SSAO 结果，即「标准 1 帧延迟」。
- **第二阶段**（2026-03-15，`f304017` / `67f54b3`）：非 MSAA 路径改成「SSAO 生成后重绘场景」，让 AO 当帧生效，不再滞后一帧。

代码里现在的注释同时保留了这两层事实：

```cpp
// 非 MSAA 路径需要在 SSAO 生成后重绘场景，确保消费当前帧 AO
```

**原因**
这是一次**用性能换正确性**的取舍：重绘几何多一次 draw call，换来 AO 不拖影。MSAA 路径本来就要重绘（要进 MSAA FBO），所以顺带也吃到了当帧 AO。这条演进很值得记：先做「1 帧延迟」（便宜但移动相机会拖影），再改成「当帧重绘」（贵但不拖影）。

**引证**
- `codex/019cf132/0099`（2026-03-15，静态审查给出 P2：「非 MSAA 路径现在永远吃上一帧 SSAO」「关闭 MSAA 时，本帧永远不会消费刚生成的 AO 纹理，SSAO 会固定滞后一帧，移动相机时会出现明显的拖影/错帧」）
- `codex/019cf132/0145`（2026-03-15，`67f54b3` 修复说明）
- 提交 `cdb7f44`（2026-03-15）、`f304017`（2026-03-15）

---

### 3.5 中文场景路径打不开 & `clion-asan-debug` 预设编译失败

**现象**
2026-03-10，日志：
```
Failed to open scene file 'C:\...\assets\scenes\缁帒鐡欏ù瀣槸.scene': bad file
```
同时 `clion-asan-debug` 预设链接阶段报 `/fsanitize=address` 不识别、`clang_rt.asan_dynamic_runtime_thunk-x86_64.lib` 找不到。

**根因**
- 中文路径：`SceneSerializer::Deserialize()` 用 `YAML::LoadFile(path.string())`，在 Windows 下把 UTF-8 窄字节路径直接喂给文件 API；`tinyfiledialogs` 也没显式开 `tinyfd_winUtf8`。
- ASan：MSVC 上这套 ASan 运行时不可用，但 CMake 只在链接阶段才报错。

**决策**
- `PathUtils` 补 UTF-8 ↔ Windows 路径转换；`SceneSerializer` 改为 `std::ifstream(resolvedFilepath)` + `YAML::Load(input)`；`tinyfiledialogs` 在 Windows 下显式 `tinyfd_winUtf8 = 1`
- `ProjectSanitizers.cmake` 在 MSVC + `ENGINE_ENABLE_ASAN=ON` 时**配置阶段直接报错**

**原因**
第二条的动机写得非常明确：「这不是把 ASan 跑起来，而是把当前错误行为改成明确、快速、可解释」。把错误从「链接期一堆看不懂的符号缺失」提前成「配置期一句人话」，是这次真正的收益。

**引证**
- `codex/019cc166/2540`（2026-03-10，用户贴日志）
- `codex/019cc166/2600`（2026-03-10，修复清单；顺带修了 `PropertiesPanel` 窗口标题乱码）

---

### 3.6 渲染侧性能结论：SwapBuffers / Present 链路抖动

**现象**
2026-03-24 起，高负载下帧时间周期性变长，`SwapBuffers` 单帧可达 100ms 以上。

**根因**（分两层，语料明确区分了「一层结论」与「二层待分离」）
- **一层结论**：卡顿发生在 **Present / 显示同步阶段**，不是粒子算法算不动。
- **二层待分离**：是 `CUDA 互操作 map/unmap`、`counter 回读` 放大了等待，还是系统显示链路（驱动队列/合成器/VRR/MPO）本身抖动。

关键数据（2026-03-26 日志 `perf_20260326_144720.csv`）：
| 区间 | `SwapBuffers` 均值 | P95 | 最大 |
|---|---|---|---|
| `Particle_UsingCuda=0`（前 676 帧） | 0.05 ms | — | 0.31 ms |
| `Particle_UsingCuda=1`（后 2802 帧） | 23.5 ms | 65.07 ms | 606.87 ms |

同期 `Map/Unmap/CounterReadback` 平均都约 0.04ms，**不是主因**。刷新率固定 180Hz（5.56ms），missed vblank 可到 109。

**决策**（先诊断后治理，没有直接改算法）
1. `Window.cpp` 增加常开轻量仪表：刷新率估算、`missed_vblank` 估算、异常段（burst）起止与摘要日志（只打 START/END，不打逐帧）
2. `PerformanceMonitor` 扩展 CSV：`FrameDominantStage`、`RefreshHz`、`RefreshPeriod_ms`、`Swap_MissedVBlank`、`Swap_BurstId`、`Swap_BurstLen`（新列加在末尾，保旧脚本兼容）
3. 性能面板增加只读诊断行
4. 二轮补充 AB 开关：`ENGINE_PARTICLE_AB_FORCE_GL`、`ENGINE_PARTICLE_AB_DISABLE_READBACK`（环境变量 > UI），把「CUDA 互操作放大」这条假设变成可隔离变量

**原因**
同一批日志里出现过两种主导阶段（`SwapBuffers` 主导 与 `SceneRender` 主导），说明不是单一原因。工程上先做「可量化分类」再动手，避免把 `Present` 抖动误诊成粒子算法问题。语料里也明确说了当次改动「只做诊断，不会直接修复卡顿」。

**引证**
- `codex/019d1f4d/0088`（2026-03-24，两类卡顿叠加）
- `codex/019d1f4d/0101`（2026-03-24，`SwapBuffers` 相关系数 0.9013）
- `codex/019d1f4d/0125`（2026-03-24，峰值贴合 180Hz 整数倍）
- `codex/019d1f4d/0221`（2026-03-24，仪表实现清单）
- `codex/019d1f4d/0291`（2026-03-24，二轮 AB 隔离计划）
- `codex/019d1f4d/0354`（2026-03-24，AB 落地并编译通过）
- `codex/019d290b/0069`（2026-03-26，确认 `Particle_UsingCuda=1` 区间才出现卡顿）
- `codex/019d290b/0074`（2026-03-26，量化结论）
- `codex/019d290b/0076`（2026-03-26，工程级六条解法：帧预算控制 / 仿真渲染解耦 / 资源多缓冲 / Present policy / 消除隐式同步点 / 平台层调优）

---

## 四、IBL：从彩虹色块到 immutable storage

这一节是整个语料里**调试链条最长、反复最多**的一段（2026-03-05 → 03-06，跨 3 个会话、两次多 Agent 辩论）。过程本身比结论有价值，所以按时间线保留演进。

### 4.1 第一轮：先误判为「参数极端 + 模型贴图缺失」

**现象**
`Spot Cow`（斯坦福牛）模型出现「荧光花斑/彩色块」。

**根因（第一版，后被推翻）**
1. 模型 `.mtl` 写的是 `map_Kd spot_texture.png`，但目录里只有 `spot_texture.svg`
2. 面板里 `Metallic=1, Roughness=1` 极端值，配合 IBL + Bloom 放大高光

**决策**
建议先调 `Metallic→0`、`Roughness→0.4~0.7`，补贴图，临时关 Bloom 验证。

**原因**
这一版**没有解决问题**，但把范围收敛了。用户换了天空盒、换了无材质球体后色块依然存在，才排除了「模型/贴图」这条线：

> 「你看看哪个球，这个球没有材质，不管哪个牛了。然后天空盒我换成了 `assets\textures\skybox1` 的图片，按道理来说应该没有奇奇怪怪的颜色干扰了，但是还是有这种色块」

**引证**
- `codex/019cbc0c/0029`（2026-03-05）
- `codex/019cbc0c/0031`（2026-03-05，用户反驳「应该不是金属度/粗糙度的问题，我怀疑是代码的问题」）
- `claude-code/553427b2/0001`（2026-03-05，换无材质球 + 换天空盒仍有色块）
- `claude-code/553427b2/0006`（2026-03-05，再次确认）

---

### 4.2 第二轮：Material dirty flag 状态串台 + prefilter 分辨率不足

**现象**
色块随 pass 变化不稳定，同一模型不同帧采样结果不同。

**根因**
1. `Material` 只在「脏」时才上传 uniform / 绑定纹理，但渲染流程里其他 pass 会改同一批纹理槽和 shader 状态，导致后续帧材质状态串台。
2. IBL prefilter cubemap 只有 128 分辨率、5 级 mip，`Metallic=1, Roughness=1` 时采样最粗糙 mip，接近 8×8，出现块状彩色反射。

**决策**（两次迭代，注意数值变化）
- `Material::Bind()` 改成**每次都重新应用该材质的全部 uniform 和纹理绑定**（取消 dirty flag）
- prefilter 基础分辨率 `128 → 256`，mip 级数 `5 → 9`（256 的完整链）
- PBR 反射 LOD 从硬编码 `MAX_REFLECTION_LOD = 4.0` 改成可配置 `u_PrefilterMaxLOD`，与 prefilter mip 数一致
- `IBL_Prefilter.glsl` 改为基于 PDF 的 mip 采样：新增 `u_EnvMapResolution`，用 GGX/PDF 计算后 `textureLod(u_EnvironmentMap, ...)`
- roughness 加安全钳制 `clamp(u_Roughness, 0.04, 1.0)`

**原因**
dirty flag 在多材质共享同一个 `Shader` 对象时语义本来就错——「脏」是材质级概念，但 GPU 状态是 shader 级全局状态。这一条后来在 2026-03-18 的 `2af1da7` 里被正式确认为 bug：

> `#6: Material::Bind() 移除 dirty flag，每次 Bind 都上传 uniform/纹理（dirty flag 在多材质共享 Shader 时语义错误）`

**引证**
- `codex/019cbc0c/0067`（2026-03-05，prefilter 128/5 mips 分析）
- `codex/019cbc0c/0073`（2026-03-05，定位 dirty flag 串台）
- `codex/019cbc0c/0090`（2026-03-05，`Material::Bind()` 全量重传 + `128 → 256`）
- `codex/019cbc0c/0097`（2026-03-05，mip `5 → 9`、LOD 去硬编码）
- `codex/019cbc0c/0152`（2026-03-05，四点汇总）
- 提交 `2af1da7`（2026-03-18，正式移除 dirty flag）

---

### 4.3 第三轮：多 Agent 辩论 → `texture()` 在 compute 里完全不工作

**现象**
跑到 2026-03-06，色块问题依然存在，而且能被参数化复现：

> 「金属度不会产生彩虹，但是粗糙度高于 0.5 就会开始产生彩虹」

也就是说：**roughness 越高越糟**，指向 prefilter 低 mip 的数据本身有问题，而不是 PBR 消费端算法问题。

**根因**（5 个假设并行调查 + 交叉辩论后的共识）
1. ✅ `texture()` 采样（无论 `samplerCube` 还是 `sampler2D`）在该 compute shader 执行上下文中**完全不工作**（返回全零）
2. ✅ `imageStore` 在解绑 FBO 后正常工作；`imageLoad` **只返回 R 通道**，G/B 为零
3. ✅ CPU 端 atlas 数据、atlas 映射逻辑、PBR 消费逻辑都正确
4. ✅ 彩虹色块来自**错误的 IBL 数据**（非全零），不是 PBR 端 bug

**决策**（四版迭代）
| 版本 | 尝试 | 结果 |
|---|---|---|
| v1 | `texture(samplerCube)` 在 compute 里采样 cubemap | `texture()` 返回全零 |
| v2 | 解绑 FBO + NaN 清理 | `imageStore` 恢复，`texture()` 仍返回零 |
| v3 | 创建 2D atlas + `texture(sampler2D)` 替代 `samplerCube` | 仍返回零 → **不是 samplerCube 特有的** |
| v4 | 改用 `imageLoad` 替代 `texture()` | R 通道有值，G/B 为零（部分进展） |

最终方案：**2D atlas（6 面横向排列）+ `imageLoad`** 替代 `samplerCube`。

**原因**
辩论过程里被反驳掉的假设也很值得记（避免后人重走）：rgba8 格式不匹配 ❌（三处完全一致）、atlas 布局/映射错误 ❌（与 cubemap spec Table 8.18 逐面验证一致）、PBR 消费端错误 ❌（纹理槽位正确，IBL 全零时优雅降级为纯黑而非 NaN）。

**引证**
- `claude-code/553427b2/0006`（2026-03-06，`粗糙度高于0.5就会开始产生彩虹`）
- `codex/019cbc0c/0119`（2026-03-05，改 prefilter 采样策略 + 确保天空盒 cubemap 生成 mip）
- 提交 `75c5832`（2026-03-06，`fix: IBL compute shader immutable storage + atlas imageLoad 方案`，正文三条与 v1–v4 对应）
- `docs/ibl-debug-findings.md`（2026-03-06，5 Agent 并行 + 交叉辩论的完整记录，含 5 个假设的逐条反驳）

---

### 4.4 根因确认：`glTexImage2D`（mutable）+ `imageLoad` 在 NVIDIA 上是未定义行为

**现象**
即使改用 2D atlas + `imageLoad`，Irradiance 仍是 `(2.0352, 0, 0)` —— 精确地只有 R 通道正确；Prefilter 完全全零。

**根因**
所有临时纹理用 `glTexImage2D`（mutable storage）创建，却在 compute shader 里通过 `imageLoad` 读取。**参与 `imageLoad` / `imageStore` 的纹理必须用 `glTexStorage2D`（immutable storage）创建**，mutable storage + `imageLoad` 属未定义行为。NVIDIA 驱动做了部分容错：`imageStore` 写入成功，`imageLoad` 只正确读 R 通道。

**关键判别证据**（这条非常好用，值得复用）
- BRDF LUT 只做 `imageStore`（`WRITE_ONLY`）→ 一直工作正常
- Atlas 需要 `imageLoad`（`READ_ONLY`）→ 出现 R-only 异常
- 矛盾点就在「读 vs 写」，而不是格式、绑定、映射

**诊断盲区**（语料自己点出来的）
「CPU 端诊断读的是 `atlasPixels` 数组（CPU 内存），从未用 `glGetTexImage` 回读 GPU 上的 atlas 纹理。无法确认 GPU 端数据是否与 CPU 一致。」——这是为什么前几轮一直误判：**所有验证都在 CPU 侧闭环**。

**决策**
4 处 `glTexImage2D` → `glTexStorage2D` + `glTexSubImage2D`：
1. `CreateEnvAtlas()` 的 atlas 纹理 — `GL_RGBA8`
2. `GenerateIBL()` 的 `irradTemp` — `GL_RGBA16F`
3. `GenerateIBL()` 的 `prefilterTemp` — `GL_RGBA16F`
4. `GenerateBRDFLut()` 的 BRDF LUT — `GL_RG16F`

**验证结果**
| 指标 | 修复前 | 修复后 |
|---|---|---|
| Irradiance | `(2.0352, 0, 0)` | `(0.5010, 0.5010, 0.5010)` ✅ 三通道正确 |
| Prefilter | `(0, 0, 0)` | `(0.5195, 0.5195, 0.5195)` ✅ 不再全零 |
| GPU 回读 | — | CPU = GPU = `(133,133,133,255)` ✅ |
| 视觉效果 | 彩虹色块 | 完全消失 ✅ |

**原因**
这条约束后来被写成硬规则进 `.claude/rules/opengl.md` 和 `.claude/rules/renderer.md`，并明确了「例外」：resize 路径与 cubemap 上传仍用可变存储 `glTexImage2D`——因为它们不参与 `imageLoad/imageStore`。

**引证**
- `docs/ibl-debug-findings.md`（2026-03-06，含「修复结果（已验证）」与「诊断盲区」两节）
- 提交 `75c5832`（2026-03-06，正文第三条即「修复 `imageLoad` 只返回 R 通道：`glTexImage2D`(mutable) → `glTexStorage2D`(immutable)」）
- 代码事实：`Engine/Platform/OpenGL/OpenGLIBLGenerator.cpp:99,142,200`（`glTexStorage2D`）；`.claude/rules/opengl.md:35`

---

### 4.5 后续演化：prefilter mip 链回退与 `u_PrefilterMaxLOD` 消失

**现象**
2026-04-20 的 `0d22521`（`IBLGenerator abstraction — SkyboxSystem glad-free, IBL code moved to Platform`）之后，IBL 常量从 `SkyboxSystem.h` 移到 `Engine/Platform/OpenGL/OpenGLIBLGenerator.h`，当前值是：

```cpp
static constexpr int IRRADIANCE_SIZE      = 32;
static constexpr int PREFILTER_SIZE       = 128;
static constexpr int PREFILTER_MIP_LEVELS = 5;
static constexpr int BRDF_LUT_SIZE        = 512;
```

**与前面 4.2 的结论矛盾**：2026-03-05 明明把 `128 → 256`、`5 → 9`，现在又回到 128/5；`u_PrefilterMaxLOD` 这个 uniform 在 `PBR.glsl` 里也已经不存在，只剩硬编码的 `MAX_REFLECTION_LOD = 4.0`。

**根因**（推测）
`0d22521` 是把 IBL 代码从 `SkyboxSystem` 搬到 `Platform/OpenGL` 的纯重构提交（7 个文件、+477/−107），迁移时**以某个较早的版本为基线**，把 3 月的调参改动丢掉了。「（推测）」——语料里没有记录这次回退是怎么发生的，也没有任何人 review 到这一点。

**决策**
（无明确决策记录）当前以 128/5 + `MAX_REFLECTION_LOD = 4.0` 运行。

**原因**
这条是**演进被意外撤销**的实例，比只写最终态有价值：它说明「重构搬家」是这类参数回退的高发场景，也说明当时缺一条「迁移前后常量值必须逐项 diff」的检查。

**引证**
- `codex/019cbc0c/0097`（2026-03-05，原定 `256` / `9` 级）
- 提交 `0d22521`（2026-04-20，IBL 抽象迁移）
- 代码事实：`Engine/Platform/OpenGL/OpenGLIBLGenerator.h:37-40`（当前 32/128/5/512）；`assets/shaders/PBR.glsl:507`（`MAX_REFLECTION_LOD = 4.0`）

---

### 4.6 Vulkan 侧 IBL：`HasIBL()` 为 true 但句柄全 0

**现象**
2026-05-17。Vulkan 路径下 `HasIBL()` 返回 true，但 `GetIrradianceMapID/GetPrefilterMapID/GetBRDFLutID` 恒返回 0。

**根因**
`VulkanIBLGenerator::Generate()` 把 `m_IBLReady = true`（即使 skybox 宽度为 0 也置 true），而 `IsReady()` 直接返回该标志；`HasIBL()` 只依赖 `IsReady()`。于是「就绪状态」与「资源可用性」脱钩，`SceneRenderer` 在 `iblActive` 分支绑定了 0 号纹理。

**决策**
短期：把 `HasIBL()` 的语义从「生成流程跑过」改成「句柄全部非 0」。长期（2026-08-29）：Vulkan IBL 当前输出是 **2D 横向 atlas**，却被 PBR 当作 `samplerCube` 使用，因此在真正生成 cube view 之前**不向 PBR 报告可用**。

**原因**
这是典型的「状态标志与资源脱钩」：标志位表达的是「流程执行过」，调用方需要的是「资源可绑定」。两者语义不等价，中间一旦有失败分支就会错。

**引证**
- `codex/019e33aa/0060`（2026-05-17，P1 高风险，含 4 处代码定位）
- `codex/019e33aa/0095`（2026-05-17，代码审查复述）
- `codex/01a03d5f/0579`（2026-08-29，「当前 IBL 输出是 2D atlas，却被 PBR 当作 `samplerCube` 使用」）
- 代码事实：`Engine/src/Scene/Systems/SkyboxSystem.h:35`（`HasIBL()` 现在依赖 `m_IBL->IsReady()`）

---

## 五、阴影：CSM + PCF 的边界

### 5.1 从单级方向光阴影到 CSM

**现象**
2026-02-22 只有方向光 shadow map + PCF（Phase 5b）。阴影在大场景下分辨率不够。

**决策**
2026-03-04 的 `94fd8c9`（`feat: IBL/SSAO/CSM + 编辑器功能补全 + Bug 修复`）加入 CSM，1–4 级联可配置：

```cpp
static constexpr int CSM_MAX_CASCADES = 4;
bool  CSMEnabled         = true;
int   CascadeCount       = 3;     // 1~4
float CascadeSplitLambda = 0.75f; // 对数/均匀分割混合因子
```

保留「传统单级阴影」路径（CSM 关闭时使用），`GetShadowDepthView(cascadeIndex)` 在 `cascadeIndex >= CSM_MAX_CASCADES` 时返回主 shadow map 视图。

**原因**
`0.75` 的混合因子是「对数分割（远处精度高、近处浪费）」与「均匀分割（近处精度够、远处糊）」之间的折中。同批还修了「CSM 投影矩阵远平面/Z 扩展参数错误」。

**引证**
- 提交 `5a16796`（2026-02-22，`Phase 5b 方向光阴影贴图 + PCF 软阴影`）
- 提交 `94fd8c9`（2026-03-04，正文「CSM (Cascaded Shadow Maps): 1-4 级联可配置」+ Bug 修复项「CSM 投影矩阵远平面/Z 扩展参数错误」）
- 代码事实：`Engine/src/Scene/Systems/ShadowSystem.h:19,24-32`

---

### 5.2 PCF：3×3 固定核

**现象**
（无 bug，是设计确认）

**决策**
阴影比较用 3×3 固定 PCF：

```glsl
vec2 texelSize = 1.0 / textureSize(u_ShadowMap, 0);
float shadow = 0.0;
for (int x = -1; x <= 1; ++x)
    for (int y = -1; y <= 1; ++y) {
        float d = texture(u_ShadowMap, projCoords.xy + vec2(x,y) * texelSize).r;
        shadow += (projCoords.z - bias > d) ? 1.0 : 0.0;
    }
return shadow / 9.0;
```

**原因**
9 次采样是质量/成本的经验平衡点；`Bias` 暴露为可调参数（默认 `0.005`），用来在 shadow acne 与 peter-panning 之间取舍。

**引证**
- 代码事实：`assets/shaders/PBR.glsl:321-326`、`Engine/src/Scene/Systems/ShadowSystem.h:25`（`float Bias = 0.005f`）

---

### 5.3 多方向光：副光源也要乘 `(1 - shadow)`

**现象**
2026-03-21。多方向光场景里，被遮挡的区域仍然被副光源照亮。

**根因**
只有主光源应用了阴影系数，后续方向光直接叠加，没有乘以 `(1 - shadow)`。

**决策**
`7c30bd5`（2026-03-21）：「后续方向光也乘以 `(1-shadow)`，使用主光源 shadow map 作为近似。」

**原因**
只为副光源各建一张 shadow map 成本太高，用主光源 shadow map 近似是常见折中——代价是副光源产生的阴影不准确（且方向不同时会漏光）。（推测：这条限制至今存在，语料里没有后续改进记录。）

**引证**
- 提交 `7c30bd5`（2026-03-21）

---

### 5.4 阴影/天空盒状态所有权：从「面板直改 Renderer」收回 `Scene`

**现象**
2026-03-13。编辑模式调整 `Enabled / Bias / CSM` 后，保存场景或停止运行时会回退到旧值；天空盒在 Play 后拿到过期状态；切到无天空盒场景后旧 cubemap 仍在渲染。

**根因**（4 个 P1）
1. `SceneSerializer` 和 `EditorSceneSession::EndPlay()` 读的是 `Scene::GetShadowSettings()`（返回 `m_EnvironmentState.Shadow`），但编辑器面板直接改 `SceneRenderer::GetShadowSystem().GetSettings()`。只有 `ResizeShadowMap()` 会更新场景状态，其他阴影参数全部丢失。
2. `Scene::Copy()` 特意从渲染器回填了最新阴影设置，但天空盒仍只从 `m_EnvironmentState` 复制 —— 编辑模式里刚加载/清除的天空盒不会写回 `SkyboxFacePaths`。
3. 绑定无天空盒场景时没有 `ClearSkybox()`，旧 cubemap 继续渲染。
4. 切场景时 `MapResolution` 只改配置，没重建阴影 FBO。

**决策**
- `Scene::Copy()` 前先从当前 renderer 抓取最新阴影/天空盒状态
- `Scene::SetSceneRenderer()` 按场景状态重建阴影分辨率，无天空盒时主动 `ClearSkybox()`
- `Scene::ResizeShadowMap()` 同时更新 `SceneEnvironmentState` 和 `ShadowSystem`
- `RenderSettingsPanel::OnImGuiRender()` 整体重写，**只通过 `Scene::GetShadowSettings()/ResizeShadowMap()/LoadSkybox()/ClearSkybox()` 写状态**，不再绕过场景直接写 renderer
- 反序列化这类「先拿引用再写」的路径，把同步收敛成显式的「复制/保存前拉取」，避免 `GetShadowSettings()` 每次从 renderer 回拉而丢掉向 renderer 推送的机会

**原因**
核心矛盾是「事实来源（single source of truth）」有两个：`Scene` 持有一份可序列化的配置，`SceneRenderer` 持有一份运行时 GPU 状态。面板同时能写两边，就必然不一致。解法不是消灭其中一份（GPU 状态必须存在），而是**只允许一条写路径**：面板 → `Scene` → renderer。

**引证**
- `codex/019ce4e7/0038`（2026-03-13，4 个 P1 findings，含置信度 0.95–0.98）
- `codex/019ce4e7/0040`（2026-03-13，确认只做了审查未改代码）
- `codex/019ce4e7/0066`（2026-03-13，同步策略调整）
- `codex/019ce4e7/0082`（2026-03-13，修复落地 + 行号定位）

---

### 5.5 Stop 只恢复阴影设置，没恢复阴影贴图分辨率

**现象**
Play 期间在渲染设置面板改过阴影分辨率，Stop 后 renderer 的 FBO 尺寸仍停留在运行时值。

**根因**
`EditorSceneSession::EndPlay()` 只把 `activeScene` 的 `ShadowSettings` 结构体拷回 renderer，没有像 `Scene::SetSceneRenderer()` 那样调用 `ResizeShadowMap()`。非 CSM 分支下这个尺寸不会被自动纠正。

**决策**
`f304017` / `67f54b3`（2026-03-15）：`EndPlay()` 恢复阴影设置时**顺带把 shadow map 分辨率一起恢复**。

**原因**
和 5.4 同源：结构体拷回 ≠ GPU 资源重建。凡是「配置值 + 派生 GPU 资源」成对出现的参数，恢复时必须走统一的 apply 函数，不能只赋值。

**引证**
- `codex/019cf132/0099`（2026-03-15，P2 finding）
- `codex/019cf132/0145`（2026-03-15，`67f54b3` 修复说明）

---

## 六、粒子与流体渲染

### 6.1 爆炸闪烁：alive list 非确定性排序 + SPH CFL 违背

**现象**
2026-03-06。粒子发射器触发爆炸特效（burst 500 粒子）时画面闪烁，启用 SPH/PCISPH 后尤其明显；**关闭 PCISPH 不会好转**；正常持续发射（EmitRate）不闪烁。

**根因（两轮调查，第一轮结论已证伪）**

**第一轮（已证伪）**：认为主因是「`spikyGrad` 在 `dist=0` 退化」+「`m_LastAliveCount` 回读延迟导致首帧跳过」。据此实施 emit jitter + 首帧跳过修复，**实测闪烁未改善**。

失败原因：
- Jitter 幅度太小（`0.005` 单位 vs `smoothingRadius=0.1`），500 粒子仍然高度重叠
- 首帧跳过修复无效：burst 粒子在 emit 后还不在 alive list 中（要到 simulate 才入列），即便 SPH 运行也处理不到它们

**第二轮（根因确认）**：

**主因**：`particle_simulate.glsl` 里 `atomicAdd(counters.aliveCount, 1u)` 的执行顺序取决于 GPU 线程调度，**每帧不同**。Billboard 按 alive list 顺序绘制（`gl_InstanceID`），使用 Alpha 混合（`SrcAlpha, OneMinusSrcAlpha`）时绘制顺序影响最终颜色（非交换律）。500 个高度重叠的爆发粒子 × 每帧变化的绘制顺序 = 视觉闪烁。连续发射不闪烁，因为粒子分散、重叠少。

**放大器**：SPH CFL 稳定性条件被违背。
```
dt_max = h / (c_s + v_max) = 0.1 / (sqrt(50/200) + 10) ≈ 0.0095 s
```
帧时间 `dt ≈ 0.016s`（60FPS）**超出 CFL 限制** → SPH 力产生数值振荡 → 粒子被推开过头 → 下帧被拉回 → 循环。物理位置振荡叠加绘制顺序变化 = 严重闪烁。

**为什么关 PCISPH 不好转**：WCSPH 和 PCISPH 共享相同的压力力计算，CFL 限制对两条路径同样生效。

**决策：SPH Pressure Warm-up**
给新生粒子的 SPH 压力力添加渐入期，从 0 线性增长到 100%：

```glsl
float age    = maxLife - life;            // 0 at birth
float warmup = clamp(age / u_WarmupTime, 0.0, 1.0);
vec3 sphAccel = (fPressure * warmup + fViscosity + fSurfaceTension + fBoundary) / densityI;
```

`u_WarmupTime = 0.08s ≈ 5 帧@60FPS`。

设计取舍写得非常清楚：
- **只 warm-up 压力力**——粘性力有助于速度平滑（稳定器），边界力防止穿透刚体，两者不应衰减
- **PCISPH 路径**：gravity 在 init 阶段处理不受影响，warmup 仅在 force 阶段对压力力生效
- **`WarmupTime = 0.08s`**：约 5 帧过渡，足以让粒子靠初速度自然扩散开再受 SPH 约束

**未修复的次要因素**（语料明确保留）
- alive list 排序闪烁：`atomicAdd` 构建顺序的非确定性仍存在。如果 Alpha 混合下仍有轻微闪烁，需要深度排序 pass（bitonic sort compute shader）
- 建议：爆炸特效用 Additive 混合可彻底消除排序闪烁（加法满足交换律）

**原因**
这条案例的方法论价值最高：**第一轮的「共识」是错的，而且已经被实施、被验证失败**。错在只查了「单个粒子内部」的数值问题（`dist=0`、回读延迟），没想到「粒子之间的绘制顺序」。真正定位靠的是把「闪烁」拆成「物理振荡 + 混合顺序」两个可独立验证的因素。

另外「关闭 PCISPH 不会好转」这条用户观察非常关键——它直接排除了「PCISPH 特有实现」这条线，指向两条路径共享的部分（压力力计算）。

**引证**
- `claude-code/ee9a9956/0000`（2026-03-06，用户要求「Spawn some agent teammates to investigate different hypotheses. Have them talk to each other to try to disprove each other's theories, like a scientific debate」）
- `claude-code/f2d18379/0000`（2026-03-06，补充「只有爆炸特效会出现这种情况」）
- `claude-code/f2d18379/0001`（2026-03-06，「`particle-flicker-investigation.md` 这个报告我拿照着修复感觉不理想」）
- `claude-code/f2d18379/0003`（2026-03-06，「`ParticleSystemGPU.cpp` 和 `particle_emit.glsl` 这俩代码进行了修改，然后重新编译运行闪烁没改善」）
- 提交 `92194a7`（2026-03-06，warm-up 机制正文）
- `docs/particle-flicker-investigation.md`（2026-03-06，两轮调查完整记录 + 辩论过程）
- 代码事实：`assets/shaders/sph_force.glsl:350-354`

---

### 6.2 粒子发射完就全部消失：`glBufferStorage(flags=0)` 导致 CUDA 写入不持久

**现象**
2026-03-22 → 03-23。「粒子发射完了之后就不会有新的粒子产生了」；「只要切换到 SPH，粒子跑完了就全部消失了」。

**根因**
`glBufferStorage(flags=0)` 创建的 immutable buffer 被驱动优化后，CUDA 通过 interop 写入的数据**不跨帧保留**，导致粒子 `life` 不递减（或写入丢失）。

**决策**
`2e472fd`（2026-03-23）新增 `CreateGPUDynamic` 接口，用 `GL_DYNAMIC_STORAGE_BIT` 创建 buffer；`ParticleSystemGPU` / `FluidSystemGPU` 中 CUDA 写入的 buffer 全部改用 `CreateGPUDynamic`；同时撤销 `UnmapAll` 中的 `cudaStreamSynchronize`（不再需要强制同步）。

**原因**
有意思的是这条和 4.4 的 IBL 修复方向相反：IBL 是「必须用 immutable（`glTexStorage2D`）才能 `imageLoad`」，这里是「immutable 会让 CUDA 写入不持久，必须加 `GL_DYNAMIC_STORAGE_BIT`」。同样是 `glTexStorage`/`glBufferStorage` 家族，**纹理与 buffer 的语义要分开记**，不能一概而论。撤销 `cudaStreamSynchronize` 说明原先是「用更强的同步掩盖写入丢失」，找到真因后可以去掉。

**引证**
- `claude-code/ffc7abf1/0004`（2026-03-22，「我们现在的粒子处理逻辑是把这个最大粒子数打完了就不生产新的粒子了吗？…我感觉这个粒子死亡后没有进行清理」）
- `claude-code/ffc7abf1/0005`（2026-03-22，「视觉上，这些粒子发射完了之后就不会有新的粒子产生了」）
- `claude-code/ffc7abf1/0012`（2026-03-23，「还是不行，只要切换到 SPH，粒子跑完了就全部消失了」）
- 提交 `2e472fd`（2026-03-23，正文即为根因）

---

### 6.3 emit 后必须 compact 重建 alive list（修「SPH 差一帧」）

**现象**
SPH 使用的存活粒子数比实际滞后一帧。

**根因**
alive list 在 `simulate` 阶段才构建，而 `emit` 阶段的粒子还没进 list，SPH 处理不到新生粒子。

**决策**
`547e3ad`（2026-03-21）：新增 `particle_compact.glsl`，遍历粒子池重建 alive/dead list；在 emit 之后、SPH 之前插入 compact pass + 同步回读 `aliveCount`。SPH 现在使用**当前帧精确存活数**。

**原因**
这修的是 6.1 里提到的「首帧跳过修复无效」的同一个坑——当时没意识到 alive list 的构建时机，只改了跳过逻辑。compact pass 是结构性的解法。

**引证**
- 提交 `547e3ad`（2026-03-21，正文两条）
- `docs/particle-flicker-investigation.md`（「首帧跳过修复无效因为 burst 粒子在 emit 后还不在 alive list 中」）

---

### 6.4 同步回读 counter → 28ms GPU pipeline stall

**现象**
2026-03-23，Nsight Systems 显示每帧有一个 ~28ms 的 GPU pipeline stall。

**根因**
`glGetBufferSubData` 每帧同步回读 counter buffer，CPU 等待 GPU drain。

**决策**
`01de4e3`（2026-03-23）：
- CUDA SPH 路径：移除 `GetData`，`glFinish → glFlush`
- GL Compute SPH 路径：移除 `GetData`
- 两处改用**上一帧**异步回读的 `m_LastAliveCount`（1 帧延迟对 SPH 可接受）
- 由 `cudaGraphicsMapResources` 负责 CUDA-GL 跨 API 同步

**原因**
和 6.3 有张力：6.3 需要「当前帧精确存活数」，6.4 又把同步回读去掉了。合理解释是——6.3 修的是「list 内容是旧的」，6.4 修的是「读数是同步阻塞的」。最终的折中是允许**1 帧延迟**换取无 stall，而 list 本身由 compact pass 在 GPU 内保持当帧一致。（推测：两者通过不同的数据通路共存，具体耦合关系语料未展开。）

**引证**
- 提交 `01de4e3`（2026-03-23，正文含 Nsight Systems 结论）

---

### 6.5 fluid composite 的深度/法线重建（数学错在哪一步）

这一段是全文**数学部分最值得细读**的：同一个错误被连续修了 3 次，每次都是「看起来更安全，实际更错」。

**背景：深度语义**
`fluid_depth.glsl` 输出的是 **view-space Z，且为负值**：

```glsl
layout(location = 0) out float FragDepth;
...
FragDepth    = sphereViewPos.z;          // view-space z（负）
float ndcDepth = clipPos.z / clipPos.w;
gl_FragDepth = ndcDepth * 0.5 + 0.5;     // 给深度测试用的 [0,1]
```

也就是说 `u_FluidDepth` 这张 R32F 纹理里装的是 `sphereViewPos.z`（负数），不是 `[0,1]` 的窗口深度。后续所有重建都必须以此为前提。

**错误演进（四次 patch）**

| 版本 | 代码 | 错在哪 |
|---|---|---|
| v0（原始） | `vec3 viewPosFromDepth(vec2 uv, float linearDepth)`，直接当线性正深度用 | 把负的 view-space Z 当正的 `linearDepth` 用，重建出的 `viewPos` 整体偏到相机背后 → 法线方向反、合成结果异常 |
| v1 | `float linearDepth = max(-viewSpaceZ, 0.0);` | 符号修对了（取反），但 `max(...,0)` 把「无流体像素」的哨兵值一起吞掉，无法区分「有效近平面」与「无数据」 |
| v2 | `if (viewSpaceZ > -1e-5 \|\| viewSpaceZ > 1e9 \|\| isnan \|\| isinf) return vec3(0);` | 条件写错：`viewSpaceZ > -1e-5` 对**所有合法负值**都成立（例如 `-5.0 > -1e-5` 为真）→ **每一个有效流体像素都提前返回 `vec3(0)`** → 法线恒为退化值 → 流体变成不可见/糊成一团 |
| v3（当前） | `if (isnan \|\| isinf \|\| abs(viewSpaceZ) < 1e-5 \|\| viewSpaceZ > 1e9 \|\| viewSpaceZ < -1e9) return vec3(0);` | 只拦 NaN/Inf/绝对值过小/超界，合法负值正常通过 |

**怎么验证的**
1. 让子代理独立复核数学：任务描述里直接写明了前提 `fluid_depth.glsl` 的 `FragDepth = view-space z negative`，要求判断 `viewPosFromDepth` 的改动是否与该语义一致
2. 让另一个子代理专门排查「全白爆掉」的所有路径（无效法线、exp 上下溢、UV 采样反馈、HDR 过曝），按可能性排序
3. 用户反馈闭环：「视觉还不错，但是某些特定角度，这个画面会突然变成全白的」→ 修 → 「这个粒子没有了」→ 再修

**最终的重建公式**（`fluid_composite.glsl:76-95`）
```glsl
vec3 viewPosFromDepth(vec2 uv, float viewSpaceZ)
{
    if (isnan(viewSpaceZ) || isinf(viewSpaceZ) || abs(viewSpaceZ) < 1e-5
        || viewSpaceZ > 1e9 || viewSpaceZ < -1e9)
        return vec3(0.0, 0.0, 0.0);

    vec2 ndc = uv * 2.0 - 1.0;
    vec4 viewRay = u_InvProjection * vec4(ndc, 0.0, 1.0);
    if (abs(viewRay.w) < 1e-6) return vec3(0.0, 0.0, viewSpaceZ);
    viewRay.xyz /= viewRay.w;
    if (abs(viewRay.z) < 1e-6) return vec3(0.0, 0.0, viewSpaceZ);

    float scale = viewSpaceZ / viewRay.z;   // 用目标 z 反推射线缩放
    vec3 viewPos = viewRay.xyz * scale;
    viewPos.z = viewSpaceZ;
    return viewPos;
}
```
关键点：和「线性深度」版本的差别在于 **`scale` 用 `viewSpaceZ / viewRay.z` 而不是 `linearDepth / -viewRay.z`**，并且最终强制 `viewPos.z = viewSpaceZ` 保证数值精确。

法线重建（`fluid_composite.glsl:98-133`）用有限差分 + 叉积，并做了三重保护：背景回退（`depthR/depthU > 1e9` 时回退为 `depthC`）、NaN/Inf 检查、叉积模长过小退回 `(0,0,1)`，最后统一朝相机（`view-space Z 正方向`）。

**决策**
保留 v3。同时清理了 `FluidRenderer.cpp` 里两个「shader 不认的 uniform」：删掉 `SetInt("u_SceneDepth", 3)` 和 `SetMat4("u_InvView", invView)`——因为 `fluid_composite.glsl` 里已经不再声明它们，启动时会刷 `Uniform not found` 警告。

**原因**
`u_InvView` 被删掉说明重建已经**不再需要逆视图矩阵**：只要 `u_InvProjection` + view-space Z 就能反投影（view space 本身就是「相机空间」，不需要再从世界空间转回来）。这是一次真正的简化，不是打补丁。

**引证**
- `claude-code/ses_2852/0012`（2026-04-11，用户描述「像一团均匀分布的有色雾气」「几乎看不见粒子，只有一个淡蓝色的透明立方体框」）
- `claude-code/ses_2841/0000`（2026-04-11，要求 trace 流体质感/颜色合成链路）
- `claude-code/ses_2839/0000`（2026-04-11，两个独立任务：全白爆掉路径审计 / 深度与法线重建数学复核）
- `claude-code/ses_2837/0000`（2026-04-11，两个任务：安全守卫导致流体不可见的归因 / `u_SceneDepth not found`、`u_InvView not found` 警告是否良性）
- 代码事实：`assets/shaders/fluid_depth.glsl:93,109,113-114`；`assets/shaders/fluid_composite.glsl:76-133`

> 说明：`claude-code/ses_28xx/0000` 系列在分片里存在**同一 ID 多条记录**（不同时间戳、不同子任务 prompt）的情况，引用时以上述日期与任务描述区分。

---

### 6.6 流体「无预兆全白」与「安全守卫导致不可见」的反复

**现象**
2026-04-11 两个连续回归：
1. 引入 Fresnel/折射改动后，**某些特定视角画面突然全白**
2. 加上「安全守卫」（严格 early-out）后，**流体彻底不可见**，只剩容器

**根因**
- 全白：`viewPosFromDepth` 对非法输入返回 `vec3(0)`，导致法线重建得到退化/反向法线，Fresnel 项在掠射角爆掉（`pow(1-cos, 5)` 在 `cos→0` 时接近 1，配合折射/反射混合把颜色推到极亮）。
- 不可见：v2 版守卫条件写错（见 6.5 表格），把所有合法负深度都判为无效 → 每个像素都 early-out 到 `sceneColor`。

**决策**
v3 守卫（只拦 NaN/Inf/过小/超界）+ 法线重建的三重保护 + 删除已不存在的 uniform 设置。

**原因**
这两次回归是「同一个 bug 的两个方向」：**不够严格的守卫 → 全白；过度严格的守卫 → 不可见**。真正要修的是「守卫条件必须与数据的真实值域一致」——即先确认 `u_FluidDepth` 是负的 view-space Z，再写条件。语料里为此专门开了独立子代理去核对 `fluid_depth.glsl` 的符号语义，而不是继续在 composite 里试参数。

**引证**
- `claude-code/ses_2852/0012`（2026-04-11，视觉异常报告）
- `claude-code/ses_2839/0000`（2026-04-11，全白路径审计）
- `claude-code/ses_2837/0000`（2026-04-11，不可见归因）
- `claude-code/ses_2836/0000`（2026-04-11，三路并行：生命周期 / 渲染提交 / 序列化字段）
- `claude-code/ses_2834/0000`（2026-04-11，FluidEmitterComponent 端到端链路）

---

### 6.7 SSFR 通道 GL_BLEND 状态泄漏 → 流体不可见

**现象**
2026-04-18。流体计算在跑，但画面里完全没有流体。

**根因**
屏幕空间流体渲染管线里，深度通道（R32F）与双边平滑通道（R32F 乒乓缓冲）**继承了上游通道泄漏的 `GL_BLEND` 状态**，且混合函数是 `SRC_ALPHA / ONE_MINUS_SRC_ALPHA`。R32F 没有 alpha 通道，片段着色器输出的 alpha 未定义（NVIDIA 上为 0）。混合启用时每个输出像素坍缩为 `0 * src + 1 * dst = 清除值`，深度/平滑纹理永远停在清除值上。随后合成着色器对每个像素都命中提前返回分支，流体从未被渲染。

**决策**
`b85f9d5`（2026-04-18）：
- 深度通道：`DrawArraysInstanced` 前后**保存/恢复** `GL_BLEND`
- 平滑通道：起始处显式禁用 `GL_BLEND` 与 `GL_SCISSOR_TEST`，并强制 `glColorMask(TRUE, TRUE, TRUE, TRUE)`（同时防范上一帧厚度通道 `ONE/ONE` 混合状态影响）
- 移除排查期间添加的所有 `[DIAG]` 诊断代码

**原因**
这是「OpenGL 全局状态机」的经典陷阱：一个通道改了 blend 状态没恢复，下游 R32F 通道就静默失效——**不报错、不崩溃、画面也不黑**（返回的是清除值，看起来像「没画」）。排查靠的是先加 `[DIAG]` 日志 + 全屏扫描确认「compute 有输出、合成没输出」，再逐通道二分。

**引证**
- 提交 `b85f9d5`（2026-04-18，正文完整根因链）
- 提交 `1e3978f` / `c2da618`（2026-04-18，前序诊断：全屏扫描 + 相机信息）

---

## 七、编辑器视口 / picking / gizmo

### 7.1 picking 从 HDR attachment 1 独立出来

**现象**
2026-03-08。`MSAA` 开启时点选会「发神经」——选中结果随机、常为 -1 或旧值。

**根因**（用户自己给出的分析，Codex 复核确认成立）

> `EditorLayer::OnImGuiRender()` 里，选中检测读的是 `m_ViewportController.GetHDRFramebuffer()` 的 attachment 1；`UpdateHoveredEntity()` 明确 `ReadPixel(1, ...)`。但渲染管线里，`SceneRenderer::RenderPipeline()` 在 HDR FBO 上把 attachment 1 清成 `-1`，MSAA 分支又只把 **color attachment 0** 从 MSAA FBO blit 回主 FBO；MSAA FBO 本身也只建了一个 color renderbuffer，没有 entity-id attachment。结果就是：**你显示的是一套东西，拿来选中的却不是同一套、同一阶段、同一附件的数据**。

复核证据链（Codex 逐条列出行号）：
- `EditorSelectionGizmoController.cpp:93` 从 attachment `1` 读 entity id
- `SceneRenderer.cpp:552` 先把 HDR attachment `1` 清成 `-1`
- `SceneRenderer.cpp:579-585` MSAA 分支重绘到 MSAA FBO
- `OpenGLFramebuffer.h:60-62` MSAA FBO 只有一个 color renderbuffer
- `OpenGLFramebuffer.cpp:318-324` `BlitMSAA` 只 blit attachment 0

**决策**
P0 第一刀：**给 viewport 增加专用 picking FBO**，`SceneRenderer` 接一条只做选中读回的独立 pass，gizmo 控制器的读回源切过去。提交 `d4f22ef`。

**原因**
不能靠「修 MSAA blit 把 attachment 1 也带上」——MSAA FBO 只有 color renderbuffer，要支持 entity-id 得再加一个整数 renderbuffer，成本和风险都比独立 picking pass 高。而且 picking 只需要**单采样、无需后处理**，独立 FBO 可以更小、更便宜。

**代价**
2026-03-09 之后仍有一条批评成立（`codex/019cc166/2208` 里 Codex 自己承认）：
> **`m_Framebuffer` / `m_HDRFramebuffer` / `targetFBO` 的命名语义还是不够直观，容易让人误判对象模型。**
建议表述改成「渲染链路的功能性 bug 已基本止血，但 HDR 中间缓冲、LDR 展示缓冲、picking 缓冲的命名和对象语义仍然不够清晰」。

**引证**
- `codex/019cc166/1556`（2026-03-08，用户贴出的分析）
- `codex/019cc166/1577`（2026-03-08，逐条源码复核，结论「1/2/4 是真问题」）
- `codex/019cc166/1600`（2026-03-08，P0 第一刀开工）
- `codex/019cc166/1606`（2026-03-08，「当前选中读回确实还绑在 HDR attachment 1 上」）
- `codex/019cc166/1616`（2026-03-08，方案：专用 picking FBO + 独立 pass）
- `codex/019cc166/1673`（2026-03-08，提交 `d4f22ef`）
- `codex/019cc166/2208`（2026-03-09，命名语义债的自我评估）
- 提交 `8cce71c`（2026-03-08，`fix: 将编辑器 picking 从 HDR 管线中独立出来（需手动测试）`）

---

### 7.2 属性面板改 Transform 不入 undo 栈

**现象**
2026-03-09。`Ctrl+Z / Ctrl+Y` 对 gizmo 拖拽有效，但**对属性面板里改位移/旋转/缩放无效**。

**根因**
`PropertiesPanel` 完全没接 `CommandHistory` —— 位移/旋转/缩放这条 UI 路径根本没入栈。

**决策**
- `PropertiesPanel` 持有 `CommandHistory*`
- `DrawVec3Control(...)` 返回编辑状态（是否正在编辑/编辑结束）
- 编辑开始时缓存旧值，结束时若值真的变化，走 `m_CommandHistory->PushExecutedCommand(CreateRef<TransformChangeCommand>(...))`
- `EditorPanelCoordinator::Initialize(...)` 把 `CommandHistory` 注入 `PropertiesPanel`

同批还拆了命令历史语义（`922892d`）：
- `ExecuteAndPushCommand(Ref<ICommand>)`：先 `Execute()` 再压栈，用于**命令尚未发生**（菜单命令、创建/删除实体、父子关系变更）
- `PushExecutedCommand(Ref<ICommand>)`：不再执行，只记录，用于**状态已实时生效**（gizmo 拖拽结束、属性面板拖拽结束）

**原因**
这是 undo 系统里最容易混的两个语义：「执行一个待发生命令」 vs 「记录一个已发生变更」。混用的后果就是 gizmo 那条能用、面板那条不能用——因为 gizmo 走的是「记录已发生」，面板走的是「执行待发生」，而面板压根没接线。

**引证**
- `codex/019cc166/2323`（2026-03-09，用户反馈「只能回退场景层级，视口里面的物品摆放啥的都不能回退」）
- `codex/019cc166/2328`（2026-03-09，Codex 拒绝盲改，要求区分三条复现路径）
- `codex/019cc166/2329`（2026-03-09，用户明确：面板改不行、gizmo 行）
- `codex/019cc166/2330`（2026-03-09，定位到面板未接 `CommandHistory`）
- `codex/019cc166/2342`（2026-03-09，接线方案）
- `codex/019cc166/2215`（2026-03-09，命令历史语义拆分的计划）
- `codex/019cc166/2449`（2026-03-10，三个快照：`922892d` 语义拆分 / `783941e` ImGui ID 边界 / `3c32b90` 资源浏览器兜底）

---

### 7.3 撤销删除后 Entity 句柄失效 → 崩溃

**现象**
2026-03-09。撤销后闪退：先打 `Assertion failed: Entity does not have component!`，再接 `0xC0000005`。

**根因**
撤销后当前选中的 `Entity` 句柄已失效，但 `PropertiesPanel::OnImGuiRender()` 里新增了 `selectedEntity.GetUUID()` 用于判断变换编辑会话。`Entity::GetUUID()` 内部直接取 `IDComponent`，实体已被撤销删除 → 组件不存在 → 断言失败 → 继续跑掉进空指针。

**决策**
- `PropertiesPanel`：先判断 `selectedEntity.GetScene()->GetRegistry().valid(...)`，只有句柄有效才访问 `GetUUID()` 和绘制组件；无效就清掉当前变换编辑会话
- `SceneHierarchyPanel`：新增 `PruneInvalidSelection()` 与 `IsEntityValid(Entity) const`；`OnImGuiRender()` 开头先清掉无效选中；`GetSelectedEntity()` 也先校验句柄
- 顺手修了 `PropertiesPanel` 窗口标题乱码

**原因**
同一类问题在两个面板都要防：**选中集合是「跨帧持有」的状态，而 ECS 句柄可以随时失效**。只在出问题的地方加点检查不够，必须在「进入面板渲染」这一个入口统一 prune。

**引证**
- `codex/019cc166/2421`（2026-03-09，根因 + 第一处修复）
- `codex/019cc166/2433`（2026-03-09，`SceneHierarchyPanel` 补齐）
- `codex/019cc166/2440`（2026-03-10，完整对齐说明）

---

### 7.4 Play 状态下 W/E/R 同时触发脚本逻辑和 gizmo

**现象**
2026-03-06。Play 后按 W 物体确实向前移动（脚本逻辑生效），但坐标轴同时从位移变成旋转（gizmo 也被触发）。

**根因**
gizmo 输入链与脚本输入没有隔离，`Play` 状态下两者都在吃同一批按键。

**决策**
`Play` 状态下不再让 `W/E/R` 进 gizmo 输入链，也不再渲染 editor gizmo。同批把 gizmo 输入和渲染限定在 `Edit` 状态。

**原因**
编辑器 gizmo 是**编辑期**工具，运行时不应该存在。这条后来被固化进架构约束（`EditorSelectionGizmoController` 只负责 picking/hover/gizmo/undo，不做运行时逻辑）。

**引证**
- `codex/019cc166/0626`（2026-03-06，用户报告）
- `codex/019cc166/0643`（2026-03-06，决策）
- `codex/019cc166/0658`（2026-03-06，改动行号）

---

### 7.5 8K 回报率鼠标导致相机卡顿

**现象**
2026-03-08。晃动鼠标时帧率大幅下降。用户假设：「鼠标回报是 8K 的，所以应该修改 `Window.cpp` 把 `glfwSetCursorPosCallback` 换成每帧在 `OnUpdate(dt)` 里主动拿数据」。

**根因**（用户的假设只对了一半）
1. `EditorCamera` **已经是每帧主动轮询**鼠标位置（`OnUpdate()` 里用 `Input::GetMousePosition()`，即每帧 `glfwGetCursorPos`），并不消费 `MouseMovedEvent`
2. 但 `glfwSetCursorPosCallback` **每次鼠标移动都会构造 `MouseMovedEvent` 并走完整条 `LayerStack`**，而这条链对相机控制基本是白做工
3. 进一步：ImGui 的 GLFW 后端也在吞每个高频鼠标移动（`ImGui_ImplGlfw_InitForOpenGL(window, true)` 让 ImGui 安装了整套 GLFW 回调）

**决策**（三阶段演进，前两阶段都没命中）
1. **第一刀**：把「每个 raw mouse move → 全链路事件广播」改成「缓存最新位置 + 每帧最多派发一次合并后的 `MouseMovedEvent`」。提交 `89aa057`。→ **未解决**
2. **第二刀**：给 `Window` 增加鼠标捕获/原始输入接口，`EditorCamera` 在 `Alt + 鼠标` 导航时禁用系统光标并启用 `GLFW_RAW_MOUSE_MOTION`。提交 `d8e540b`。→ **部分改善但仍有 8~10ms `PollEvents`**
3. **第三刀（命中根因）**：`ImGui_ImplGlfw_InitForOpenGL(window, false)` —— 不让 ImGui 自己装 GLFW 回调；改由项目自己转发键盘/字符/鼠标按钮/滚轮；**`CursorPos` 只在 `CursorMode::Normal` 时才转发给 ImGui**，相机导航进入 `CursorMode::Disabled` 后 ImGui 不再吞每个高频位移。提交 `39b2b36`。

**修复后数据**：`FPS: 180.9`、`CPU 帧时: 5.53ms`、`PollEvents: 2.206ms`（此前常态 8~10ms）。剩余只在「急剧猛甩 8K 鼠标」时偶发 spike。

**原因**
三段式值得记：用户的第一直觉（改相机采样方式）方向错了（相机早就是每帧轮询），但提供了关键线索（8K 回报率）。真正的热点是 **`glfwPollEvents` 里的消息泵**，而且责任方不只是我们自己注册的回调，还包括 ImGui 后端偷偷注册的一整套。所以「只减少自己那层的事件分发」注定不够——必须先把 GLFW 回调的**控制权收回来**。

**引证**
- `codex/019cc166/1719`（2026-03-08，用户的假设）
- `codex/019cc166/1722`（2026-03-08，「`EditorCamera` 其实已经是每帧主动轮询鼠标位置」）
- `codex/019cc166/1725`（2026-03-08，逐条证据 + 正确改法）
- `codex/019cc166/1728`（2026-03-08，VTune 图解读：热点在 `user32.dll / win32u.dll`）
- `codex/019cc166/1923`（2026-03-08，「根因更像是 ImGui GLFW 后端也在吞每个高频鼠标移动」）
- `codex/019cc166/1930`（2026-03-08，具体改动：`true → false` + 手动转发）
- `codex/019cc166/1934`（2026-03-09，`FPS 180.9` / `PollEvents 2.206ms` 验证结果）
- `codex/019cc166/1940`（2026-03-09，提交 `39b2b36`）
- 提交 `cdfff3a`（2026-03-09，`perf: 收紧编辑器导航期间的高频鼠标输入链路`）
- `vendor/glfw` 提交 `cc61c688`（2026-03-20，`perf: break PeekMessage loop after first WM_MOUSEMOVE`，说明这条链到 3 月底仍在优化）

---

## 八、中文文字渲染与字体图集

### 8.1 CJK 字形范围与字体文件必须显式配置

**现象**
2026-02-27。用户报「为什么这个中文不能正常显示？我的字体就在目录啊」，随后追加「怎么设置？」「还是不对啊」。

**根因**
ImGui 默认字体（`AddFontDefault()`）只有 ASCII 字形；即使提供了 TTF，如果没传 `glyph_ranges`，ImGui 也只烘焙默认范围。中文必须显式传 `GetGlyphRangesChineseSimplifiedCommon()`。

**决策**（当前代码形态）
```cpp
const std::string fontPath =
    PathUtils::ResolvePath((PathUtils::GetEditorAssetRoot() / "fonts" / "NotoSansSC-Regular.ttf")).string();
ImFont* font = io.Fonts->AddFontFromFileTTF(fontPath.c_str(), 18.0f, nullptr,
                                            io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
if (!font)
{
    ENGINE_CORE_WARN("Failed to load Chinese font, falling back to default font");
    io.Fonts->AddFontDefault();
}
```

两套字体分工：
- **UI 字体**：`NotoSansSC-Regular.ttf` @ 18px，带 CJK 常用字范围 —— 失败时回退默认字体并打 warning（而非崩溃）
- **代码字体**：`JetBrainsMono-Regular.ttf` @ 16px（无 CJK）+ `SarasaMonoSC-Regular.ttf` @ 16px（带 CJK 范围），供 `ScriptEditorPanel` 等代码面板通过 `ImGuiLayer::GetCodeFont()` 取用

字体文件位置在 `Editor/assets/fonts/`（注意**不是** `assets/`），通过 `PathUtils::GetEditorAssetRoot()` 解析——这正是 2.4 里「字体也吃相对路径」被一起修掉的地方。

**原因**
这条看似只是 API 用法，实际暴露了两个约束：
1. **字形范围是显式的**，字体文件存在 ≠ 中文能显示
2. **字体路径必须走路径服务**，否则从别的目录启动就回退到默认字体（表现为「中文全是问号」，而不是加载失败）

`GetGlyphRangesChineseSimplifiedCommon()` 只含**常用**简体字（约 2500 字），生僻字仍会显示为方框。（推测：语料未记录是否改用全量范围 `GetGlyphRangesChineseFull()`，也未记录生僻字问题反馈。）

**引证**
- `codex/019cc166/0790`（2026-03-06，「shader 和字体本身也在吃相对路径。所以这一步我会顺手把『底层文件读取统一走项目根解析』一起做掉。否则你今天把 `current_path()` 从编辑器代码删了，明天渲染器初始化就炸」）
- 代码事实：`Engine/src/ImGui/ImGuiLayer.cpp:43-79`、`Engine/src/Asset/PathUtils.cpp:226`（`GetEditorAssetRoot()`）、`Editor/assets/fonts/` 三个 TTF

> **语料局限**：2026-02-27 那个最初的「中文不能正常显示」会话（`claude-code/4ec171e0-c7dd-4f8a-b042-d4c816701dcb`，6 条记录）**不在本主题分片内**——它只出现在 `.tmp/ai-history-corpus/inventory.md` 与 `sessions/` 目录中，且**全部是用户输入、没有 assistant 回复**（Claude Code 主会话正文未留存）。因此当时具体怎么改的无法引证，本条目只能记录当前代码形态与推论。

---

## 九、渲染侧性能结论（与性能专文分工）

本节只记**渲染侧**的结论，benchmark 方法论、CSV 口径、三后端矩阵细节归 `07-performance-benchmark.md`。

### 9.1 早期「玩着卡」：不是 CPU，是 GPU 拉满

**现象**
2026-02-27。用户原话：「我开了一个 50000 的粒子的模拟爆炸，同时开启了 SPH，迭代三次导致的卡顿」，环境 `i5-12500H + RTX 3050 Ti Laptop`。

**决策**（渲染侧的两条）
- `d9d9168`（2026-02-27）：SPH 的 Poly6/Spiky kernel 系数改为 **CPU 预计算后传 uniform**，减少 GPU 重复运算
- PCISPH 迭代改为帧间分摊（每帧 1 次 predict→density→force）——**注意这条后来被回退了**（见 9.2）
- Bloom 提取/模糊 FBO 降为半分辨率
- `SpatialHashGrid` 用 `glClearNamedBufferData` 替代 CPU 端 zero-fill 上传
- Bloom 默认迭代 `5 → 3`

**原因**
「kernel 系数预计算」是纯收益（逐像素重复算常量），一直保留。「PCISPH 帧间分摊」则是有害的——见 9.2。

**引证**
- `claude-code/24bab5f4/0004`（2026-02-27，现象描述）
- `claude-code/057eb791/0002`（2026-02-27，硬件规格）
- `codex/019cd2c0/0001`（2026-03-09，用户对「局部 CUDA 化」的定位：粒子、流体、草地、IBL 预计算已在走 compute/SSBO 路线）
- 提交 `d9d9168`（2026-02-27，正文六条）

### 9.2 PCISPH 帧间分摊导致流体停止流动（回退）

**现象**
2026-03-02。「流体确实是蓝色没问题，但是流体再流动一次之后就无法流动了」。

**根因**
`d9d9168` 把 PCISPH 迭代改成帧间分摊（每帧只跑 1 次 predict→density→force），导致单次迭代无法收敛，流体逐渐停滞。

**决策**
`e46f088`（2026-03-02）：**改回单帧内完成所有迭代**。同批还修了「`FluidRenderer` 合成 pass 覆盖 Entity ID 附件」、「`UploadRigidBodies` 直接查询 BoxCollider/SphereCollider」，并把默认值调优（`SmoothIterations 3→2`、`FilterRadius 10→5`）。

**原因**
PCISPH 是**迭代求解器**，迭代之间必须串行收敛；分摊到多帧虽然降低了单帧 GPU 负载，但破坏了「同一时间步内收敛」的语义。这是一次「性能优化违反算法语义」的典型回退，值得记：**收益看起来很美，但算法本身不允许**。

**引证**
- `claude-code/f32b4979`（2026-03-02，用户报告「流体再流动一次之后就无法流动了」，语料见 `user-timeline.md:190`）
- 提交 `e46f088`（2026-03-02，正文「修复 PCISPH 帧间分摊导致流体停止流动（改为单帧内完成所有迭代）」）

### 9.3 异步回读替代同步阻塞

**现象**
粒子系统每帧同步读取 GPU buffer，造成 stall。

**决策**
- `061e8a2`（2026-02-26）：粒子系统异步回读替代 `glGetBufferSubData` 同步阻塞
- `591d4cb`（2026-03-02）：Grass 系统异步 GPU 回读替代同步阻塞
- `01de4e3`（2026-03-23）：移除 SPH 路径同步 counter 回读，消除 28ms stall（详见 6.4）

**原因**
`glGetBufferSubData` / `glReadPixels` 会强制 GPU drain，是渲染侧最贵的隐式同步点。统一改成「fence + 读上一帧」模式后，这些 stall 消失。这条约束后来抽象成 `GPUAsyncReadback`（fence + persistent map），并要求 `Engine/src/` 不得直接调 `glFenceSync`。

**引证**
- 提交 `061e8a2`（2026-02-26）、`591d4cb`（2026-03-02）、`01de4e3`（2026-03-23）
- `.claude/rules/opengl.md:36`（「异步回读走 `OpenGLAsyncReadback`（fence + persistent map），不要在 `Engine/src/` 直接调 `glFenceSync`」）

### 9.4 CPU 侧 normalMatrix 上移

**现象**
PBR/TerrainPBR 着色器里 `inverse(u_Transform)` 在每个顶点都重算一次。

**决策**
`a328224`（2026-03-15）：CPU 端算 `transpose(inverse(mat3))`，通过 `uniform mat3 u_NormalMatrix` 传入。`Shader` 接口新增 `SetMat3` 纯虚函数，`OpenGLShader` 实现 `SetMat3/UploadUniformMat3`，`RenderQueue::Flush`、`Renderer::Submit`、`TerrainRenderSystem` 都加传递。

**原因**
`inverse(u_Transform)` 是**逐对象常量**，不是逐顶点变量。这次改动还顺带扩大了 `Shader` 的抽象接口——新增纯虚函数意味着 Vulkan 侧必须同步实现，所以该提交同时做了「接口扩展不漏编译路径」的检查（审查结论：CPU 上传路径已覆盖三条渲染路径，且与非均匀缩放场景下原 GLSL 公式等价）。

**引证**
- 提交 `a328224`（2026-03-15，正文）
- `codex/019cf438/0022`（2026-03-16，审查时确认两个着色器都能拿到新 uniform）
- `codex/019cf438/0066`（2026-03-16，审查结论 + `Editor` RelWithDebInfo 构建通过）

---

## 十、遗留问题

以下条目**明确是当前仍存在的缺口、或被意外回退的改动**。语料里查不到结论的，直接标注「语料无结论」。

### 10.1 文档与代码已经分叉

`.claude/rules/renderer.md` 把管线写成线性 `Shadow → Terrain → Grass → Geometry → Skybox → Particle → Fluid + PostProcessing`，但实际是「分组执行 + 几何跑两遍 + SSAO 插在中间」（见 1.1）。**这条文档债在语料里从未被提出或修正过。**

### 10.2 IBL 参数被重构意外回退

2026-03-05 明确把 prefilter 从 `128/5 mips` 提到 `256/9 mips`，并把 `MAX_REFLECTION_LOD = 4.0` 改成可配置 `u_PrefilterMaxLOD`。2026-04-20 的 `0d22521`（IBL 代码搬到 `Platform/OpenGL`）后，两个值都回到 `128/5` 与硬编码 `4.0`。**语料里没有任何人记录这次回退是怎么发生的**，也没有 review 到。（见 4.5）

### 10.3 粒子 alive list 排序闪烁仍未根治

`docs/particle-flicker-investigation.md` 明确写着：「alive list 排序闪烁：`atomicAdd` 构建 alive list 的顺序非确定性仍存在。如果 Alpha 混合下仍有轻微闪烁，需要添加深度排序 pass（bitonic sort compute shader）」。语料中**未找到该 pass 被实现的记录**。建议方案（爆炸特效改 Additive 混合）也未见落地。

### 10.4 副方向光阴影仍靠主光源 shadow map 近似

`7c30bd5`（2026-03-21）让副方向光也乘 `(1 - shadow)`，但用的是主光源的 shadow map。**点光源/聚光灯阴影语料中查不到任何实现记录**，也没有「为什么不做」的明确决策——只在 `ShadowSystem.h` 里能看到 `Execute()` 与 `ExecuteCSM()` 都只接收方向光参数。（见 5.3）

### 10.5 IBL 仍是「2D atlas + imageLoad」，不是原生 cubemap

OpenGL 路径下 `IBL_Irradiance.glsl` / `IBL_Prefilter.glsl` 用的是「6 面横向排列的 2D atlas + `imageLoad`」作为 `samplerCube` 在 compute 里返回零的绕过方案。Vulkan 路径已经改成真正的 `samplerCube` + `image2DArray`（`#ifdef VULKAN` 分支），但 **OpenGL 分支的绕过方案一直保留**。语料里没有「OpenGL 侧也可以换回 cubemap」的尝试记录。

### 10.6 Vulkan 侧 IBL 的「2D atlas 当 samplerCube 用」

2026-08-29 的处理是「在真正生成 cube view 前不向 PBR 报告可用」——**即通过「禁用」来回避，而不是修好**。这是显式的临时状态，`codex/01a03d5f/0583` 的原话是「Vulkan IBL 目前生成的是 2D 横向 atlas，却被 PBR 当作 `samplerCube` 使用」。

### 10.7 framebuffer 命名语义债

`m_Framebuffer` / `m_HDRFramebuffer` / `targetFBO` / picking FBO 四者的对象语义仍然混乱。Codex 在 2026-03-09 自己指出「命名语义还是不够直观，容易让人误判对象模型」，但**没有给出重命名方案，也没有排期**。（见 7.1）

### 10.8 中文显示的最初那次修复过程无法引证

2026-02-27 的「中文不能正常显示」会话（`claude-code/4ec171e0`，6 条）在 `inventory.md` 中存在，但**本主题分片内没有该会话的记录，且语料里该会话全部是用户输入、没有 assistant 回复**。因此「当时具体改了什么」无据可查，只能记录当前代码形态。（见 8.1）

### 10.9 Present / SwapBuffers 抖动的「二层待分离」没有结论

2026-03-24 → 03-26 的诊断把问题拆成两层：一层结论是「卡顿在 Present 阶段」（已确认），二层是「CUDA 互操作 map/unmap 放大 vs 显示链路本身抖动」（**待分离**）。为此专门做了 AB 开关（`ENGINE_PARTICLE_AB_FORCE_GL` / `ENGINE_PARTICLE_AB_DISABLE_READBACK`），但**语料里没有 AB 结果的分析结论**。（见 3.6）

### 10.10 `glTexStorage2D` vs `glBufferStorage` 的语义差异没有被集中记录

IBL 侧要求「必须 immutable 才能 `imageLoad`」（4.4），CUDA interop 侧要求「immutable 会让写入不持久，必须加 `GL_DYNAMIC_STORAGE_BIT`」（6.2）。两条结论方向相反，散落在两处文档里，**没有一处把「纹理 immutable 要求 vs buffer immutable 副作用」并列写清**。这是最容易被后人踩第二次的坑。

### 10.11 阴影/环境状态的双写路径只堵了面板这一侧

5.4 的修复是「面板只通过 `Scene` 写」，但 `SceneRenderer` 的 setter 仍然公开。语料中未讨论「是否应该把 renderer 侧的写接口收成 private/friend」，也没做编译期防护。

### 10.12 语料中查不到结论的项（汇总）

- **点光源/聚光灯阴影**：无实现记录，无「不做」决策记录
- **级联阴影的级衔接缝/抖动**：只在 `Game_Engine/` 笔记里被列为「常见伪影」，无实战记录
- **MSAA 采样数的最优取值**：语料里 `Samples` 字段一直是默认 `1`，开关为 0/1 语义，没有 2x/4x/8x 的对比记录
- **Bloom/SSAO 的性能-质量分档**：只在笔记里被列为待写，无实测数据
- **FXAA 与其他后处理的实际开关组合**：`PostProcessing` 存在，但语料没有逐项验证记录
- **超大地形（LOD 切换）的渲染正确性**：地形归 `05-scene-editor.md` 分工，本文未覆盖
- **OpenGL 侧是否也改为 `samplerCube` 采样 IBL**：无尝试记录
