# 场景 / ECS / 编辑器架构：问题-决策记录

> **覆盖时间段**：2026-03-06 → 2026-09-04（语料内 EditorLayer 第一阶段拆分发生在 2026-03-06，后续重构主线延续到 9 月）
> **语料来源**：`.tmp/ai-history-corpus/topics/05-scene-editor-part1.md`（488 条）与 `-part2.md`（236 条），合计 **724 条**命中；交叉检索 `.tmp/ai-history-corpus/messages.jsonl`（15681 条）与 git 历史。
> **体例**：每条含 **现象 / 根因 / 决策 / 原因 / 引证**。引证 ID 原样抄自分片标题（`来源/会话前8位/序号`）。
> **重要前提**：这个项目的架构是**一年多轮重构长出来的**，不是一次设计好的。2026-03 做的是"拆得动"（把单体类拆开），2026-03 中后期才发现"拆开了还有正确性问题"，于是优先级从"继续拆"转向"先修 bug"。**读本文请按这个顺序理解，否则会觉得前后决策自相矛盾。**

---

## 目录

- [一、EditorLayer 拆分：为什么是"一刀一刀切"](#一editorlayer-拆分为什么是一刀一刀切)
- [二、Scene 从单体到 façade](#二scene-从单体到-façade)
- [三、优先级反转：从"继续拆"到"先修 bug"](#三优先级反转从继续拆到先修-bug)
- [四、UndoSystem 与多选 gizmo](#四undosystem-与多选-gizmo)
- [五、资源生命周期与序列化](#五资源生命周期与序列化)
- [六、反射系统与组件注册](#六反射系统与组件注册)
- [七、编辑器交互层的坑](#七编辑器交互层的坑)
- [八、遗留问题](#八遗留问题)

---

## 一、EditorLayer 拆分：为什么是"一刀一刀切"

### 1.0 总策略：5 个阶段的渐进式重构，"不重写"

**现象**
`EditorLayer` 已经复杂到继续"抽一点方法"也不解决问题。此时有两条路：重写，或者渐进式重构。

**决策**
**不重写**。定下 5 个阶段的顺序：

> 「**重构策略** 不重写，做 5 个阶段的渐进式重构。顺序是：
> `先修 bug -> 拆耦合核心 -> 统一机制 -> 稳定寻址 -> 清构建纪律`。
> 每阶段都要求'可编译、可回滚、可验证'，避免大爆炸。」

并先立"阶段 0（2-3 天）：建立护栏"——**冻结新功能**，只做重构和缺陷修复。

**原因**
"每阶段可编译、可回滚、可验证"是这个决策的核心。重写的风险不是写不出来，
而是**中间态无法验证**：重写到一半时，编辑器既不是旧行为也不是新行为，无法判断哪里坏了。
渐进式重构保证每一步结束时都是**可用状态**。

"先修 bug"排在"拆耦合核心"之前也很关键——**先让现有功能是对的，再动结构**。
如果顺序反过来，重构过程中出现的 bug 就分不清是"重构引入的"还是"原来就有的"。

**代价与遗留**
阶段 0 要"冻结新功能 2-3 天"，这在功能冲刺期是实实在在的代价。
但语料显示这个决定被坚持执行了（见 §三 的优先级反转）。

**引证**
- `codex/019cc166/0003`（2026-03-06，5 阶段重构策略 + 阶段 0 建立护栏）

### 1.0b 二阶段拆分：把 `EditorLayer` 降级为 composition root

**决策**
第二阶段的目标不是继续抽方法，而是明确定位——

> 「本轮目标不是继续'抽一点方法'，而是把 `EditorLayer` 降级为 **composition root + orchestration root**。」

即：`EditorLayer` 只负责**组装**（创建各个控制器并把它们连起来）和**编排**（按顺序调用），
不再承载任何具体业务逻辑。

**原因**
这个定位澄清解决了一个隐蔽的困惑：**`EditorLayer` 到底该留什么？**
如果没有明确定位，每次拆完都会发现"它还是有一堆逻辑"，因为没人定义"留什么是对的"。
"composition root + orchestration root"给出了判据：**只留下"创建"和"调用顺序"**，其它都该走。

**引证**
- `codex/019cc166/0488`（2026-03-06，二阶段拆分计划，明确 composition root 定位）



**现象**
`EditorLayer` 早期是个巨型类：既管场景生命周期（New/Open/Save/Play/Stop）、又管面板、又管渲染控制、
又管视口相机。任何改动都要在一个几千行的文件里找位置。

**根因**
这不是"没设计"，而是**功能长得比结构快**。2026-02 到 03 初是功能爆发期（当月 1417 条用户输入），
新功能直接往 `EditorLayer` 里加，是最短路径。等到要改的时候，已经在里面找不到落点了。

**决策**
**不一次性重写，而是按"可回滚的小步"逐个抽离**。第一步只抽 `Play/Stop` 状态机与场景快照恢复：

> 「我会先落一个'可回滚的小步'：新增 `EditorSceneSession`，只接管 `Play/Stop` 状态机与场景快照恢复；
> `EditorLayer` 先改为调用它，**不一次性重写全部逻辑**。」

**原因**
这是个很关键的工程判断。一次性重写 `EditorLayer` 的风险是：改完编译通过，但**行为无法逐项验证**
——Play/Stop、New/Open/Save、面板联动、撤销栈，任何一处细微差异都要靠人工试。
而一刀一刀切，每一步都能独立验证"行为是否一致"。

原文的原话是"你拉起再编一次看行为是否一致"——**验证方式是人肉回归，所以步子必须小到能被人眼验证。**

**结果**
第一刀完成后的具体形态：
- 新增 `EditorSceneSession.h/.cpp`，接管运行态切换与快照恢复
- `EditorLayer.h` 去掉 `m_SceneState` / `m_EditorScene`，改为持有 `m_SceneSession`
- `EditorLayer.cpp` 改为调用会话对象
- 同步做 CMake 接入（新源文件必须显式注册，见 `01-build-toolchain.md`）

紧接着第二刀：「把 `New/Open/Save` 也从 `EditorLayer` 抽到 `EditorSceneSession`。」

**引证**
- `codex/019cc166/0197`（2026-03-06，第一阶段"可回滚的小步"决策 + 一刀完成后的文件清单）

### 1.2 Selection + Gizmo 合成一个控制器，不拆太碎

**现象**
按"职责单一"的直觉，选择系统和 gizmo 操作应该分开成两个控制器。

**决策**
**合成一个** `EditorSelectionGizmoController`。

> 「`Selection + Gizmo` 先合成一个控制器，不一步拆太碎。」

**原因**
选择和 gizmo 是**强耦合**的：gizmo 的出现与否取决于选择，gizmo 的操作结果要写回选择的实体，
undo 命令也要同时知道"操作了哪些实体"。硬拆成两个控制器，就要在两个对象之间来回传状态，
**复杂度反而上升**。

这是"职责单一"原则的一个反例：**拆分的目的是降低耦合，如果拆完耦合更高就不该拆。**

**代价与遗留**
后来多选 gizmo 的 undo/redo 出问题时，这个"合并"的结构是被重新审视的点之一（见 §四）。

**引证**
- `codex/019cc166/0469`（2026-03-06 前后，"Selection + Gizmo 先合成一个控制器"）

### 1.3 拆分的最终形态（6 个控制器）

经过多轮拆分，`EditorLayer` 最终变成**主协调器**，职责分散到：

| 控制器 | 负责 |
|---|---|
| `EditorSceneSession` | 场景生命周期（Edit ↔ Play）、序列化 |
| `EditorShell` | ImGui Dockspace、快捷键 → `EditorShellActions` |
| `EditorPanelCoordinator` | 聚合面板（层级/属性/控制台/资源浏览器/渲染设置/脚本编辑器） |
| `EditorRenderController` | `SceneRenderer` + `PostProcessing` + MSAA |
| `EditorViewportController` | `EditorCamera` + 3 个 Framebuffer |
| `EditorSelectionGizmoController` | 选择 + gizmo + undo 命令 |
| `UndoSystem` | `ICommand` 双栈 |

**引证**
- 代码事实：`Editor/src/` 目录结构；`.claude/rules/editor.md`

---

## 二、Scene 从单体到 façade

### 2.1 为什么 Scene 保留为 façade 而不彻底拆掉

**现象**
`Scene` 早期也是单体类，承担 registry、层级、变换、物理、脚本、资源等全部职责。

**决策**
**保留 `Scene` 作为轻量 façade**，复杂逻辑委托给专职服务：

| 委托对象 | 类型 | 职责 |
|---|---|---|
| `SceneRuntimeCoordinator` | 有状态协调器 | 隔离运行时逻辑（物理/脚本） |
| `SceneHierarchyService` | 无状态静态工具 | 父子关系、层级遍历 |
| `WorldTransformService` | 无状态静态工具 | 世界变换计算 |
| `SceneEntityIndex` | 索引 | UUID → entity O(1) 查找 |
| `RuntimeStore`（Audio/Video） | 运行时容器 | 专用运行时资源生命周期 |

**原因**
彻底拆掉 `Scene` 会让所有调用点都要改成"先找服务再调"——**调用点的数量远多于 `Scene` 内部逻辑**
。保留 façade 意味着**调用方零改动**，而内部结构可以自由重构。

这个决策的通用形式：**重构的边界应该画在"调用点最多"和"实现最想改"之间。**

**引证**
- 代码事实：`Engine/src/Scene/` 目录结构（`Runtime/SceneRuntimeCoordinator.cpp` 等）
- `codex/019ce4e7/0039`（2026-03-13，讨论 `Scene.cpp` / `SceneRuntimeCoordinator.cpp` 的调用链）
- 代码事实：`.claude/rules/scene-ecs.md`

### 2.2 无状态工具 vs 有状态协调器：为什么分两类

**决策**
`SceneHierarchyService` 与 `WorldTransformService` 做成**无状态静态工具**，
`SceneRuntimeCoordinator` 做成**有状态协调器**。

**原因**
- 层级遍历和世界变换计算是**纯函数**：给定输入必然得到相同输出，没有内部状态要维护。
  做成静态工具函数，调用方不需要持有实例，也不会出现"两份实例状态不一致"。
- 运行时逻辑（物理步进、脚本更新）**必须持有状态**（物理世界、脚本虚拟机），
  必须是对象。

**代价与遗留**
无状态服务的代价是**每次都从头算**——没有缓存。这对世界变换这种"每帧要算几十个实体"的场景是有性能代价的，
但当时的取舍是"先正确，性能后面再说"（实际上后面确实做了优化，见性能篇）。

**引证**
- 代码事实：`Engine/src/Scene/` 下的服务文件划分
- 代码事实：`.claude/rules/scene-ecs.md`

### 2.3 `PreDestroyEntity()` 总会调用，但回调注册只在 `OnRuntimeStart()`

**现象**
`Scene::DestroyEntity()` 中总会调用 `PreDestroyEntity()`，但**真正注册粒子/流体释放回调只发生在 `OnRuntimeStart()`**。
这意味着**编辑态的删除/撤销重建不会清掉 `SceneRenderer` 里的粒子/流体资源**。

**根因**
资源释放回调的注册时机与调用时机不匹配：
- 注册：只在进入运行态时（`OnRuntimeStart`）
- 调用：任何时候销毁实体都会调

所以编辑态下销毁实体时，`PreDestroyEntity` 被调用了，但没有任何回调注册在里面，等于空转。
**`SceneRenderer` 里的 `m_ParticleSystem` 等资源就泄漏了。**

**决策**
（语料里记录的是问题发现，具体修复方案需查 git；此处标注为**遗留项**，见 §八）

**原因分析**
这是典型的"生命周期时序"缺陷：**注册点晚于可能的使用点**。
正确做法应该是注册与场景加载同时发生，而不是与运行态启动同时发生。

**引证**
- `codex/019ce580/0089`（2026-03-13，指出 `Scene.cpp:81`、`SceneRuntimeCoordinator.cpp:97`、`SceneRenderer.cpp:406` 三处的调用关系）

---

## 三、优先级反转：从"继续拆"到"先修 bug"

### 3.1 原计划是继续拆面板，后来被推翻

**现象**
重构做到一半时，原计划是"继续拆 `PropertiesPanel` 剩余块"。

**决策**
**推翻原计划**，把优先级改成：

| 级别 | 内容 |
|---|---|
| **P0** | 先修功能正确性 bug（picking/HDR/MSAA 链路、多选 gizmo 的 undo/redo） |
| **P1** | 再修高风险生命周期和线程安全问题（ConsolePanel 并发读写、Play/Edit 双场景模型） |
| **P2** | 最后继续瘦身面板、统一 ownership、清理 CMake 和 assert 策略 |

**原因**
`docs/plans/refactor-priority-overview.md` 里写得很直接：

> 「面板瘦身是维护性工作，但 `picking`、`undo/redo`、`ConsolePanel` 和 `Play/Edit` 已经属于功能正确性与状态模型问题。
> 继续拆 UI 会让代码看起来更漂亮，**但不能消除这些真实 bug**。」

以及：

> 「只要用户：开启 MSAA / 进行多选移动 / 开着控制台跑运行时日志，就可能碰到不正确的选中、错误的撤销结果或潜在未定义行为。」

**这是整份文档集里最有价值的一个决策转折点**：重构做到一半，意识到"继续拆"是在做**看得见的进步**，
而真正影响用户的 bug 藏在刚拆出来的新边界里。

**代价与遗留**
P2 的事项（面板瘦身、ownership 统一、CMake target usage requirements、release assert 与 verify 区分）
被**无限期推后**。截至语料覆盖期末（2026-09），这些还在 P2。

**引证**
- 代码事实：`docs/plans/refactor-priority-overview.md`（含完整优先级表与"为什么顺序改了"的论证）
- 代码事实：`docs/plans/refactor-p0-correctness.md`、`refactor-p1-lifecycle-and-concurrency.md`、`refactor-p2-engineering-debt.md`、`refactor-main-closure-summary.md`
- `codex/019cc166/1577`（2026-03-08，对用户列的 7 条问题做严重度分层：
  「你这 7 条里，`1 / 2 / 4` 是当前应立即处理的真问题，`3` 是高风险设计债，`5 / 6 / 7` 是工程债，但严重度要分层看」）
- `codex/019cbc0c/0048`（2026-03-05，从"代码 bug"方向查到的另一个高风险点：
  场景反序列化与材质绑定流程中 `Metallic/Roughness/Color` 的读写字段核对）

### 3.2 已完成事项清单（截至重构主线收尾）

| 事项 | 状态 |
|---|---|
| `EditorLayer` 完成第二阶段拆分 | ✅ |
| 组件复制责任统一 | ✅ |
| 项目路径系统从 `current_path()` 迁出 | ✅ |
| `GLOB_RECURSE` 移除，`Editor` 目标改显式源文件列表 | ✅ |
| 属性面板的网格/地形/音视频/脚本检查器拆出 | ✅ |
| 历史测试链补齐启动修复与模型拖拽/音频路径归一化修复 | ✅ |

**注意"`GLOB_RECURSE` 移除"这一条**——它直接关联到 `01-build-toolchain.md` 里的
"CMake 新源文件必须显式注册"约定：用 `GLOB_RECURSE` 时新增文件会自动被包含，看起来很省事，
但**它让"哪些文件参与构建"变得不可见**，出问题时极难定位。改成显式列表是把这个隐式依赖消灭掉。

**引证**
- 代码事实：`docs/plans/refactor-priority-overview.md`「当前状态」段

---

## 四、UndoSystem 与多选 gizmo

### 4.1 单实体命令遇到多选就失效

**现象**
多选实体后用 gizmo 移动，撤销只能撤销**一个实体**。

**根因**
`EditorSelectionGizmoController.cpp:201` 只压了一个 `TransformChangeCommand`，
而 `UndoSystem.h:53-70` 的这个命令本身就是**单实体**的：

> 「这个命令本身就是单实体。这个也该排 P0。」

**决策**
新增 `MultiTransformChangeCommand`，内部存 `vector<entry>`，每个 entry 存：
- entity handle
- old translation / rotation / scale
- new translation / rotation / scale

**原因**
这是"抽象层级不匹配"的典型：操作本身是**批量语义**（一次移动 N 个实体），
但命令抽象是**单体语义**。强行用 N 个单实体命令去拼，撤销时就会变成"撤销 N 次"而不是"撤销 1 次"，
用户体验与直觉不符。

**代价与遗留**
需要同时改 `UndoSystem` 和 gizmo 控制器两处，且要保持旧的单实体命令可用。
语料里记了一句实施策略：「我继续第二刀，先改 `UndoSystem`，再改 gizmo 控制器。
**会尽量控制在四个文件里，不碰你那批行尾噪音文件。**」

——注意最后半句，说明当时工作区里有**行尾符差异造成的噪音文件**，
这是 Windows + MINGW + 换行符混用环境的常见问题。

**引证**
- `codex/019cc166/1577`（2026-03-08，指出 `EditorSelectionGizmoController.cpp:201` 与 `UndoSystem.h:53-70` 的单实体问题）
- `codex/019cc166/1728`（2026-03-08，"先改 UndoSystem 再改 gizmo 控制器，控制在四个文件里"）

### 4.2 UndoSystem 的最终设计

| 项 | 设计 |
|---|---|
| 架构 | `ICommand` 接口 + 双栈（undo stack / redo stack） |
| 命令类型 | 6 种（Transform / Entity / Property / Parent 等） |
| 栈上限 | 100 项 |
| 批量能力 | 后续补 `MultiTransformChangeCommand` |

**关于 100 项上限的原因**：语料里没有留下明确论证。（推测）是为了防止长时间编辑导致内存无限增长，
同时 100 步的回溯深度对编辑器场景够用。**这一条属于"语料未记录"，不应作为已论证的决策来看。**

**引证**
- 代码事实：`Editor/src/UndoSystem.h`；`.claude/rules/editor.md`

---

## 五、资源生命周期与序列化

### 5.1 `AssetManager::Get<T>` 的误报类型断言

**现象**
`AssetManager::Get<T>` 中存在**误报的 type assertion**——资源类型正确但断言失败。

**决策**
「移除 `AssetManager::Get<T>` 中的误报类型断言」。

**原因**
断言本意是尽早发现类型错误，但实现方式（基于运行时类型信息或标签比对）在某些合法路径上会误判。
**一个会误报的断言比没有断言更糟**：它会让人养成"看到这个断言失败就忽略"的习惯，
从而把真正的问题也一起忽略掉。

**引证**
- 代码事实：提交 `fix(asset): remove false-positive type assertions from AssetManager::Get<T>`

### 5.2 `AssetHandle` 加 Type 字段，根治 SlotMap 冲撞

**现象**
`AssetHandle` 在 SlotMap 中的槽位被复用后，**旧 handle 会命中新资源**，触发 type mismatch assert。

**根因**
`AssetHandle` 只有槽位索引（或索引+代际），不携带资源类型。当槽位复用且新资源类型不同时，
旧 handle 看起来仍然"有效"，但实际上指向了不同类型的对象。

**决策**
**给 `AssetHandle` 增加 `Type` 字段**，在解引用时校验类型。

**原因**
这是"句柄必须自带足够信息以自校验"的原则。加一个字段的成本很小，
而它把一类**静默的类型混淆**变成了**可检测的错误**。

原文措辞是"**根治** SlotMap 冲撞触发的 type mismatch assert"——用"根治"而不是"规避"，
说明这是从根上解决了，不是绕过断言。

**代价与遗留**
`AssetHandle` 结构变大，序列化格式需要同步更新（旧场景文件里的 handle 没有 Type 字段）。
语料里提到过 `SceneSerializer` 的**降级策略**，应该就是处理这种情况。

**引证**
- `codex/019cfbb2/0041`（2026-03-17，审查 `id=4` 资源系统与序列化修复，涉及 `AssetHandle/SlotMap` 语义变更与 `SceneSerializer` 降级策略）

### 5.3 场景文件加载失败：中文文件名乱码

**现象**
打开场景报错，且打不开：

```text
[17:05:46] ENGINE: TerrainMeshGenerator: 鐢熸垚瀹屾垯, 楂樺害鍥?256x256, 3 绾?LOD
[17:05:48] ENGINE: Failed to open scene file 'C:\...\assets\scenes\缁帒鐡欏ù瀣槸.scene': bad file:
[17:05:48] APP: Failed to load scene from 'C:\...\assets\scenes\缁帒鐡欏ù瀣…
```

**根因**
场景文件名是中文，但**编码链路在某一环用了错误的代码页**。日志里的 `鐢熸垚瀹屾垯` 是
UTF-8 字节被按 GBK 解读的典型乱码；而文件名 `缁帒鐡欏ù瀣槸.scene` 同理——
文件系统里存的是 UTF-8 文件名，程序按 GBK 去打开，自然找不到。

**决策**
统一 i18n 编码处理：修复 Windows 控制台输出与 `AssetBrowserPanel` 的中文乱码
（提交 `fix(i18n): 修复 Windows 控制台 + AssetBrowserPanel 中文乱码`）。

**原因**
Windows 的 `std::filesystem` 与 CRT 默认代码页、控制台代码页、源文件编码三者不一致时就会出这类问题。
项目用 MSVC `/utf-8` 解决了**源文件字面量**的编码，但**运行时的控制台代码页与文件系统 API** 是另一层问题。

**代价与遗留**
这类问题**只在中文路径/中文日志时暴露**，英文环境下完全看不出来。
所以它必然在"用中文命名场景文件"之后才被发现——**这是中文项目独有的技术债**。

**引证**
- `codex/019cc166/2540`（2026-03-10，用户贴的终端日志，含完整乱码原文）
- 代码事实：提交 `fix(i18n): 修复 Windows 控制台 + AssetBrowserPanel 中文乱码`
- 详细编码链路分析见 `01-build-toolchain.md` 与 `02-renderer-opengl.md`（中文文字渲染部分）

---

## 六、反射系统与组件注册

### 6.1 为什么必须"注册两次"

**决策**
新增组件必须在**两处**注册才能出现在编辑器里并正确序列化：
1. `ComponentRegistry.cpp` 中的 `ENGINE_COMPONENT` 宏（声明组件身份）
2. 同一文件中的 `REGISTER_COMPONENT_*` 宏（声明每个属性的读写器）

**原因**
这是 C++ 没有原生反射的必然结果：要支持"按名字读写任意属性"，必须为每个属性手写一对
getter/setter 的包装。宏只是把这个过程简化了，**本质上仍然是手写**。

**代价与遗留**
**"忘记注册"是最常见的错误**，而且症状很隐蔽：
- 组件能加、能显示，但**属性面板里没有字段**（漏了 `REGISTER_COMPONENT_*`）
- 或者属性面板有字段，但**存档后重载丢失**（漏了序列化路径）

项目为此提供了 `.claude/skills/new-component` 与 `component-scaffolder` 两个脚手架，
就是**把"两处都要改"这件事变成自动化**，减少遗漏。

**引证**
- 代码事实：`Engine/src/Reflection/ComponentRegistry.cpp`；`.claude/rules/reflection.md`；`.claude/skills/new-component/SKILL.md`
- 构件规模事实：18 个组件 struct，`ComponentRegistry` 注册 15 个 / 84 条属性

### 6.2 组件复制责任统一

**决策**
「组件复制责任已统一」——把"复制一个实体时如何复制各组件"这件事收敛到一处。

**原因**
（推测）早期每个需要复制的组件各自实现复制逻辑，新增组件时必须记得去加，
否则"复制实体"会静默丢失那个组件的状态。统一后由一处负责，新增组件只需提供自己的复制实现。

**引证**
- 代码事实：`docs/plans/refactor-priority-overview.md`「当前状态」第 2 条

---

## 七、编辑器交互层的坑

### 7.1 Picking 依赖 HDR/MSAA 后处理链

**现象**
开启 MSAA 后，点击选中（picking）**选中了错误的物体**。

**根因**
picking 走的是 HDR → MSAA → postprocess 的**渲染结果**，而这条链路有多个分辨率与重采样环节。
从最终画面反推鼠标位置对应的实体，任何一环的坐标系/分辨率不一致都会导致偏移。

**决策**
**把 picking 从 HDR/MSAA/postprocess 链路独立出来**，单独走一条渲染路径（P0 第 1 项）。

**原因**
这是"不要用有副作用的管线去实现精确查询"的原则。picking 需要的是**精确的实体 ID 缓冲**，
而后处理链的目标是**好看的画面**，两者的优化方向相反（一个要精确，一个要抗锯齿/模糊）。

把它们绑在一起，就意味着**每次调后处理参数都可能悄悄改变 picking 的准确性**——这种耦合是灾难性的。

**引证**
- 代码事实：`docs/plans/refactor-p0-correctness.md` 第 1 项；`refactor-priority-overview.md` P0 段

### 7.2 ConsolePanel 的并发读写

**现象**
开着控制台跑运行时日志时，可能触发未定义行为。

**根因**
运行态下物理/脚本线程往控制台写日志，UI 线程读日志列表——**没有同步**。
`vector` 在写线程扩容时，读线程持有的迭代器/指针会失效。

**决策**
修 `ConsolePanel` 的并发读写（P1 第 1 项）。

**原因**
这是 P1 而不是 P0，因为它**只在"开着控制台 + 跑运行态"的组合下暴露**，
不满足"打开就能碰到"的 P0 标准。但它是真实的 UB，不是理论风险。

**引证**
- 代码事实：`docs/plans/refactor-p1-lifecycle-and-concurrency.md`

### 7.3 Play/Edit 双场景模型要重做

**现象**
`EditorSceneSession` 接管了 Play/Stop，但它管理的"编辑场景"与"运行时场景"两个实例的关系并不干净。

**决策**
「重做 `EditorSceneSession` 的 editor/runtime **双场景模型**」（P1 第 2 项）。

**原因**
Play 时要么复制一份场景、要么原地运行后回滚。前者内存翻倍、后者需要完整快照。
第一版的实现是在两者之间摇摆的，导致**某些状态在 Play→Stop 后没有完全恢复**
（这也与 §2.3 的 `PreDestroyEntity` 问题同源）。

**代价与遗留**
截至语料期末（2026-09），这项仍在 P1。

**引证**
- 代码事实：`docs/plans/refactor-priority-overview.md` P1 段；`refactor-p1-lifecycle-and-concurrency.md`

### 7.4 `EditorShell` 快捷键冲突

**语料侧证**
项目曾专门梳理过「`EditorShell` / 命令系统 快捷键冲突矩阵」，说明快捷键冲突是实际痛点——
多个面板各自注册快捷键，冲突时行为不确定。

**（推测）** 解决方式是集中到 `EditorShellActions` 统一分发。这与当前架构描述一致。

**引证**
- `codex/019d1a09/0389`（2026-03-23，提到要写「EditorShell/命令系统 快捷键冲突矩阵」）

---

## 八、遗留问题

1. **`PreDestroyEntity` 的回调注册时机问题**（§2.3）。语料里记录了问题与前因后果，
   但**没有留下最终修复的明确记录**。需查 git 确认是否已修。如果未修，症状是：
   编辑态删除再撤销重建实体后，`SceneRenderer` 里的粒子/流体资源泄漏。

2. **Play/Edit 双场景模型仍是 P1**（§7.3）。这是当前架构里最不干净的一处，
   直接影响"Play → Stop 后状态是否完全恢复"。

3. **P2 全部推后**：面板瘦身（`PropertiesPanel` 里的 `ParticleEmitterComponent`）、
   ownership 统一（减少裸 `new`）、CMake target usage requirements 与 preset 机器绑定、
   release assert 与 verify 区分。**这些都不影响功能，但都是长期技术债。**

4. **UndoSystem 100 项上限的论证缺失**。语料里没有找到"为什么是 100"的记录，
   只能作为既成事实列出，不应被当作已论证的决策。

5. **`AssetHandle` 加 Type 字段后的序列化兼容性**。旧场景文件的 handle 没有 Type 字段，
   靠 `SceneSerializer` 的降级策略兜底。这个降级路径的具体行为语料未覆盖，
   属于"能跑但没验证过极端情况"的风险区。

6. **`EditorLayer` 拆分的"第二阶段"具体指什么，语料只有结论没有过程**。
   `docs/plans/refactor-priority-overview.md` 写「`EditorLayer` 已完成第二阶段拆分」，
   但语料里能追到的只有 2026-03-06 的第一阶段（Play/Stop + New/Open/Save）。
   中间的过程（到底是哪一刀切成了 6 个控制器）需要查 git log 补齐。
