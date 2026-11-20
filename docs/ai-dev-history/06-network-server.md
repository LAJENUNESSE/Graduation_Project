# 06 · 网络同步与无头服务器

> **覆盖时间段**：2026-09-09 → 2026-10-01（代码与文档主线），2026-10-01 当晚完成合并与收尾
> **数据来源**：本篇**没有可用的 AI 对话语料**（见 §0）。证据基础为仓库自身：13 个网络相关 commit 的完整提交正文、
> `docs/server/*.md`、`Engine/src/Network/`、`Server/src/`、`Editor/src/NetworkSessionController.*`、`tests/manual/`
> **条目数**：21 条（含 5 条明确记录的失败/误判）
> **体例**：每个条目为 **事实 / 决策与原因 / 证据** 三段，不用「现象/根因/引证」四段式——原因见 §0.4

---

## 0. 先说清楚：这一篇的语料是缺档的

这一篇与 `01`～`05`、`07` 的写法和可信度基础**不同**，必须先交代清楚，否则读者会误以为「网络模块没有引证 ID
是因为作者偷懒」。实际情况是：**网络模块开发期（2026-09～2026-10）的对话历史在本机这份导出里不存在。**

### 0.1 检索证据：网络相关关键词在全量语料里 0 命中

语料总量 15 681 条（`.tmp/ai-history-corpus/messages.jsonl`）。对下列关键词做过全量逐条匹配，结果**全部为 0**：

| 关键词类别 | 具体词 | 命中 |
|---|---|---|
| 代码符号 | `TcpServer`、`TcpClient`、`SessionManager`（网络版）、`net_smoke`、`C2S_`、`S2C_`、`NetworkSession`、`SnapshotCodec` | 0 |
| 资源/路径 | `network-demo`、`network-demo.scene`、`docs/server`、`Engine/src/Network` | 0 |
| 进程/参数 | `Server.exe`、`--target Server`、`tickrate`、`0.0.0.0`、`端口`、`Port 30000` | 0 |
| 协议/网络语汇 | `联机`、`无头`、`Headless`（网络义）、`网络同步`、`服务器权威`、`玩家槽位`、`握手`、`心跳`、`丢包`、`RTT`、`小端`、`字节序`、`位掩码`、`快照插值`、`prediction`、`rollback` | 0 |

> 说明：`RTT`、`快照`、`Headless`、`客户端`、`服务器`、`Session` 这些词在语料里**有**命中，但逐条核对后
> 全部是误报（详见 §0.2）。判据是「能不能在上下文里确证它在讲本项目的网络模块」，而不是「字符串是否出现」。

### 0.2 主题分片里的 456 条命中，实质是关键词误报

`scripts/ai-history/chunk_topics.py` 给 `06-network-server` 定义的正则包含

```text
网络|联机|TCP|UDP|socket|协议|protocol|snapshot|快照|插值|interpolat|
Server\b|服务器|客户端|client|延迟|latency|tick|60Hz|同步|权威
```

其中若干词在本项目里同时是**别的话题的高频词**，于是产生了大量假命中。实测各分片内的词频：

| 词 | 分片内出现次数 | 实际所指 |
|---|---:|---|
| `快照` | 265（part1）+ 8（part2） | **git 快照**（"打个快照"=commit）、**场景快照恢复**（Play/Stop） |
| `同步` / `帧同步` | 6 处 `帧同步` | **CUDA↔Vulkan timeline semaphore 每帧同步**、**memoryBarrier**、**面板状态同步** |
| `客户端` | 3 | `CreateApplication()` 的调用方（app 客户端）、Riot 客户端残留文件 |
| `服务器` | 3 | 阿里云服务器、`媒介服务器`（MediaMTX 推流） |
| `回滚` | 17 | **git 回滚**、**Undo/Redo 回滚**（编辑器命令历史） |
| `Server\b` | 命中是 `tmux server`、`LSP server`、`omo.server()` | 与网络模块无关 |

结论：`06-network-server-part1.md` / `-part2.md` 的 456 条「命中」中，**没有一条真正在讨论本项目的
TCP/UDP 传输层、协议帧、快照同步或无头服务器**。这也是为什么本篇不复用这批分片。

### 0.3 缺档的成因：两侧历史都在网络开发开始前就截止了

按 git 记录，网络模块的落地时间是 **2026-09-09（4 个 feat commit）** 与 **2026-10-01（9 个 fix/test/docs commit）**。
语料在这两个月的存量：

| 月份 | 语料条数 | 内容 |
|---|---:|---|
| 2026-08 | 1 240 | 正常开发对话（Vulkan/benchmark 主线） |
| 2026-09 | **11** | 全为 `hi?`、`/login`、API 报错（`claude-opus-4-6 已下线`） |
| 2026-10 | **27** | 全为 `hi?`、`/model`、`API Error: 403 AccessDenied` |

原始历史目录的截止时间也一致：

- `~/.claude/projects/C--Dev-Workspace-C---Graduation-Project/`：9 月后只剩 8 个会话文件，内容全是 `hi?` 与报错
- `~/.claude/history.jsonl`：2 368 条用户输入索引，2026-09-20 之后本项目只有 `hi?`
- `~/.codex/sessions/**/rollout-*.jsonl`：最新一份 rollout 是 **2026-08-29**

也就是说，网络模块是**在对话历史已经停止记录之后**才写出来的（推测：这段时间的实际开发在另一个
工作区/工具里进行，其对话未进入本机这两套历史目录）。因此 `§1` 之后所有条目都不带引证 ID。

### 0.4 因此本篇的体例：仓库证据档案，而非语料复盘

每个条目改为三段：

| 段 | 写什么 |
|---|---|
| **事实** | 能直接查证的事实：代码行为、协议字段、文档结论、提交正文 |
| **决策与原因** | 当时为什么这么选，优先引用作者在 commit body / 设计文档里自己写下的论证 |
| **证据** | `commit <40 位 hash>` / `docs/server/xxx.md:L12-L40` / `Engine/src/Network/xxx.h:L85` / `.workbuddy/memory/...` |

**代价**：无法像其他篇那样展示「先怎么想 → 怎么被推翻 → 最后怎么定」的完整心理过程。
**补偿**：网络模块的 commit body 写得比项目里任何其他模块都长（多条正文本身就是一份设计备忘），
加上 `docs/server/architecture.md` 是专门为「记录取舍」而写的，决策依据链仍然完整。
其中**失败与误判**（§7.1、§7.2、§9.3、§9.4）来自 `.workbuddy/memory/2026-10-01.md`——那是开发当时
逐条记下的工作记录，不是事后补写。

### 0.5 一个需要读者注意的量级校正

`.workbuddy/memory/2026-10-01.md`（作者当时的项目盘点）记网络模块为「`Engine/src/Network` 6 文件 968 行
+ `Server/src` 3 文件 408 行」。按当前工作树实测：

```text
Engine/src/Network/   Protocol.h 237  SnapshotCodec.h 112  TcpClient.cpp 201  TcpClient.h 70
                      TcpServer.cpp 259  TcpServer.h 89            = 968 行  ✅ 一致
Server/src/           Main.cpp 279  SessionManager.cpp 90  SessionManager.h 55  = 424 行
```

即 `Server/src` 是 **424 行**，不是 408（后续修复又长了 16 行）。`Editor/src/NetworkSessionController.*`
另有 414 行客户端侧逻辑（`.cpp` 318 + `.h` 96），不计在上述统计内。三者合计约 **1 800 行**。

---

## 1. 需求与范围

### 1.1 目标锁定在「局域网双人演示」，不是通用联机框架

**事实**

网络模块的全部能力可以一句话概括：**1 个无头 Server 进程 + 2 个 Editor 客户端，在局域网内同步
Dynamic 刚体的位置/旋转/缩放**。规模数字全部写死在代码里，不是配置项：

| 常量 | 位置 | 值 |
|---|---|---:|
| `kMaxPlayers` | `Server/src/SessionManager.h:L37` | **2** |
| `kSnapshotRate` | `Server/src/Main.cpp:L189` | **20** Hz |
| `moveSpeed` | `Server/src/Main.cpp:L208` | 5.0 |
| `kInterpDelaySec` | `Editor/src/NetworkSessionController.cpp:L236` | 0.1 s |
| 输入采样间隔 | `Editor/src/NetworkSessionController.cpp:L211` | 0.02 s（50 Hz） |
| 快照环形缓冲上限 | `Editor/src/NetworkSessionController.cpp:L172-175` | 16 帧 |
| 默认端口 | `Server/src/Main.cpp:L31` | 30000 |

**决策与原因**

范围定得这么窄是**刻意**的。「已知限制（原型范围外）」一节（`docs/server/architecture.md:L139-146`）
把被排除的东西逐条列出：

- 无断线重连、无状态恢复（断开后需重新走完整握手）
- 无加密/认证（仅限局域网/可信环境）
- 场景以连接时刻的 YAML 为准，运行期服务器端实体增删不同步
- **SPH 流体/粒子不做网络同步**（服务器无 GPU 跑不了 compute shader）
- TCP 队头阻塞在公网会放大延迟抖动

关键取舍是最后一条的反面：**流体不联网**。这个决定把「服务器要不要 GPU」这个会让无头架构整体崩掉的
问题直接消掉了——服务器保持纯 CPU + headless，代价是联机演示里看不到粒子特效。对一个 2 人局域网
演示来说这是合理的交换：流体已经在 benchmark 与单机演示里充分展示，不需要它同时出现在联机场景里。

**证据**

- `Server/src/SessionManager.h:L37`、`Server/src/Main.cpp:L31,L189,L208`
- `Editor/src/NetworkSessionController.cpp:L172-175,L211,L236`
- `docs/server/architecture.md:L139-L146`

### 1.2 联机功能的真实定位：答辩展示面，而不是论文主实验

**事实**

论文主实验是**三后端流体 Compute benchmark**（OpenGL Compute / CUDA / Vulkan），见
`docs/fluid-compute-benchmark-spec.md`。网络同步不在其中，`docs/server/*.md` 也没有任何论文引用。

**决策与原因**

网络模块承担的是「引擎不只是个单机玩具」的展示价值：答辩时能现场开 1 个服务器 + 2 个编辑器，
让老师看到两个客户端各自控制自己的方块、互相可见。它在论文里没有位置，但在**演示环节**有位置。

这也解释了两件事：

1. 为什么功能集如此克制（不做匹配、不做断线重连、不做预测回滚）——演示时只要「能连上、能动、两边一致」；
2. 为什么测试文档比代码还长——演示是不可重来的，所以必须有一份能让人照着一步步做、每步都有
   「应该看到什么」的对照测试单。

**证据**

- `docs/server/architecture.md`（架构设计文档，含取舍论证）
- `docs/server/网络同步对照测试单.md`（665 行，专为「现场执行」而写）
- `docs/fluid-compute-benchmark-spec.md`（论文主实验口径，不含网络）

> 注：网络模块**没有进入论文/竞赛的正式测试报告**——`docs/competition/04-test-report.md` 的
> 4.5/4.6/4.7 三节均无网络条项。这从反面印证了 §1.2 的判断：它是演示面能力，
> 不是被计入正式指标的功能。它的验证证据全部集中在 `docs/server/` 这一组文档里。

---

## 2. 架构：服务器权威 + 无头 Server

### 2.1 为什么是服务器权威，而不是 P2P

**事实**

`docs/server/architecture.md:L9-24` 开篇即定调：专用 Server 进程 headless 跑物理/逻辑仿真，
多个 Editor 客户端连入后**只做渲染与输入采集，不步进本地物理**。拓扑图固定为
`Editor #1 / #2 ── TCP 30000 ──► Server(60Hz 固定步长)`。

客户端确实**没有**物理世界：`RuntimeMode::NetworkClient` 下 `EditorRenderController` 跳过本地
`OnUpdateRuntime`（`docs/server/architecture.md:L59`）。

**决策与原因**

P2P 被排除的核心理由是**确定性仲裁**：两个客户端各自步进物理，一旦结果分叉就没有权威真值可以
收敛。服务器权威把「谁说了算」这件事变成结构性的，不再需要一致性协议。

代价是必须解决「服务器没有 GPU/窗口」这个前提，这才有了 §2.2 的无头模式。也就是说，
**服务器权威这个架构选择直接生出了 Headless 这个工程问题**，两者是因果关系而非并列关系。

**证据**

- `docs/server/architecture.md:L9-L24`、`:L57-L60`
- `Editor/src/EditorSceneSession.h:L17-L20`（`RuntimeMode { Local, NetworkClient }`）

### 2.2 Headless 开关：Engine 被迫学会「没有 GL 上下文也能活」

**事实**

`Engine/src/Core/Headless.h` 是一个全局静态开关，注释写明「必须在任何场景加载前设置，运行期只读」。
置位后 Engine 的各图形工厂走占位/跳过路径，实测落点：

| 模块 | 位置 | headless 行为 |
|---|---|---|
| `AssetManager` | `AssetManager.cpp:L42-44` | 跳过 builtin GL 资源注册，日志记 `AssetManager initialized (headless, builtins skipped)` |
| `AssetManager` 异步 | `:L116` | 异步加载队列不启动 |
| `AssetManager` 纹理/天空盒 | `:L149,L230,L244` | 只登记路径占位 |
| `Mesh::CreateCube/Plane/Sphere` | `Mesh.cpp:L35-36,L109-110,L143-144` | 返回 `CreatePrimitiveHeadless(...)` |
| `Mesh::CreateFromFile` | `Mesh.cpp:L338` | 跳过 VAO/VBO/IBO 与纹理上传 |
| `TerrainMeshGenerator::BuildLOD` | 见 commit `b8eab30` 正文 | 跳过 VAO 创建（物理只用 `HeightData`） |
| `Input` | `Input.cpp:L14,L24,L34` | `Headless::Enabled() \|\| !Application::HasInstance()` 直接返回 false |

**决策与原因**

commit `b8eab30` 的正文把动机写得很直白：

> Server 进程需要在无 GPU/无窗口环境跑权威物理仿真，但 Engine 的图形工厂（Mesh/Terrain VAO/纹理）
> 全部直接走 GL 调用，glad 未初始化时会崩溃。

**为什么选「全局开关」而不是「抽象出渲染后端」**：后者等于重做一遍 Vulkan 迁移级的架构工作；
而服务器真正需要的只是「不要碰 GL」。一个 bool + 十几处 early-return 就能达到目的，
且不改变 Editor 的任何行为（默认 false）。这是整个网络模块里**投入产出比最高的一刀**。

同一 commit 还顺手修了一个真崩溃：`Input` 现在判空 `Application::HasInstance()`，
这修掉了 headless 下 Lua 脚本调 `IsKeyPressed` 的空指针崩溃（`b8eab30` 正文）。
说明「无头」不仅影响渲染，还影响了脚本可见的输入 API 语义——这是一开始没预料到的连带影响。

**证据**

- `commit b8eab308098d07319adfab939aff9817d32155f8`（diff 触及 13 个文件，含 `Server/CMakeLists.txt`、`assets/scenes/network-demo.scene`）
- `Engine/src/Core/Headless.h`
- `Engine/src/Asset/AssetManager.cpp:L42-44,L116,L149,L202,L230,L244`
- `Engine/src/Renderer/Mesh.cpp:L35-36,L109-110,L143-144,L338`
- `Engine/src/Core/Input.cpp:L14,L24,L34`

### 2.3 服务器的 60Hz 主循环与「假相机」

**事实**

`Server/src/Main.cpp` 的主循环是严格的固定步长：

```text
server.Poll(...)            // 1. 收网络事件
for 每个玩家槽位:            // 2. 输入 → 权威刚体速度注入（每 tick）
    ReadEntityLinearVelocity → 改 X/Z（Y 视 Q/E）→ ApplyEntityLinearVelocity
scene->OnUpdateRuntime(Timestep(1/60), dummyCamera)   // 3. 物理步进
if 累计 >= 50ms: Broadcast(S2C_Snapshot)             // 4. 20Hz 快照
tick % 60 == 0: 打一行位置日志                        // 5. 观测
sleep_until(frameStart + stepDuration)               // 6. 对齐节拍
```

第 3 步里的 `EditorCamera dummyCamera`（`Main.cpp:L243`）是本篇最典型的一处「架构妥协的痕迹」：
`OnUpdateRuntime` 的签名要求传相机，但服务器根本没有相机。于是构造一个假相机传进去，
因为在该路径下相机只用于提取视图/投影矩阵，而服务器不做渲染。

**决策与原因**

固定步长而非可变 dt，是为了让快照的 tick 号有物理意义（客户端按 tick 排序、丢弃过期快照）。
`sleep_until` 对齐而不是 `sleep_for`，避免累积漂移——60 秒后 `tick % 60` 打印的位置数据仍然可比。

留假相机而不是改 `OnUpdateRuntime` 签名，是**有意不动 Scene 的公共接口**：改签名会牵动 Editor
的运行时路径（§2.2 之后 Engine 已经不欢迎这种连带改动）。代价是 `Server/src/Main.cpp` 里
有一行看起来莫名其妙的 `EditorCamera dummyCamera;`——需要在注释里说明，否则下一个人会想删。

**证据**

- `Server/src/Main.cpp:L186-L272`（循环全貌）、`:L243`（假相机）、`:L257-L268`（tick 观测日志）
- `docs/server/architecture.md:L41`（Main.cpp 职责描述）

---

## 3. 传输层：为什么是 TCP

### 3.1 全工程零 UDP，这是有意的

**事实**

`TcpServer` / `TcpClient` 均基于 standalone Asio（`asio::ip::tcp`），依赖在 `vcpkg.json:L6,L13`
固定为 `asio 1.32.0`。全工程**没有任何** `SOCK_DGRAM` / `asio::ip::udp` 引用。

帧格式本身就暴露了这个选择：`[u32 总长][u16 类型][u16 版本][payload]`（`Protocol.h:L4`）——
长度前缀切帧是典型的**面向字节流**设计，UDP 不需要它（UDP 有天然消息边界）。

**决策与原因**

`docs/server/architecture.md:L88-99` 把权重排了序，不是「TCP 更好」：

1. **规模决定了缺点触发不到**：局域网 2 人 demo，丢包率接近 0，队头阻塞几乎不会发生；
   而 TCP 的「自动可靠有序」立刻省掉自研可靠层（序号、选择性重传、ACK、分片重组）的全部复杂度。
2. **上层逻辑因此极简**：快照无需自建乱序重排与重传超时；场景 YAML（3 487 字节）可直接塞进
   一个帧完整下发，无需分片协议。
3. **已知小瑕疵**：未开启 `TCP_NODELAY`，Nagle 算法生效（小包会攒批）。对 20Hz 快照影响可忽略。

原文的结论句是本篇最值得记住的一句：

> **结论**：这是「队头阻塞（理论成本） vs 实现复杂度（真实成本）」的权衡。规模小的时候
> 前者不显现、后者是硬成本，故选 TCP。

**放弃的备选**：`UDP + 自研可靠层（KCP / QUIC / ENet）` 被明确列在「面向生产级的演进路径」表里
（`architecture.md:L131-137`），作为**将来的接口**而非当前方案。注意这条表不是空话——它同时给出了
「现状」和「生产级做法」两列（丢包应对：依赖 TCP 重传（可能已过期） → 丢弃过期快照，只应用最新），
说明作者清楚知道自己在哪一格上妥协了。

**证据**

- `commit ec2904d781e751388f98a504f5c02d6db5d50c54`（正文含完整权衡论证，+76 行只改 `architecture.md`）
- `docs/server/architecture.md:L77-L99`、`:L129-L137`
- `vcpkg.json:L6,L13`
- `Engine/src/Network/Protocol.h:L1-L5`

### 3.2 `TCP_NODELAY` 没开：一个被量化过的已知瑕疵

**事实**

代码中没有 `asio::ip::tcp::no_delay(true)` 调用。文档把它写进「已知小瑕疵」而不是「bug」。

**决策与原因**

20Hz 快照 = 每 50ms 一个数据包，远大于 Nagle 的 ~40ms 判定窗口，攒批造成的延迟上界约 1 个快照周期，
在 100ms 插值延迟面前完全不可见。**补上它没有收益，但改它需要动 transport 层**——所以记为已知项，
留给「若将来提高频率」时一并处理。这是「知道问题存在但量化后判定不值得修」的典型案例。

**证据**

- `docs/server/architecture.md:L95-L96`（原文：「未开启 `TCP_NODELAY`，Nagle 算法生效……若将来提高频率需补上或改 UDP」）
- `docs/server/architecture.md:L134`（演进路径表「小包延迟」一行）

---

## 4. 协议设计

### 4.1 帧格式与版本号：8 字节头 + 硬上限 64MB

**事实**

```text
偏移  大小  字段
0     4    totalLength   u32  帧总长（含 8 字节头），上限 64MB
4     2    messageType   u16  MessageType 枚举
6     2    version       u16  协议版本（当前 1），不匹配拒绝
8     ...  payload
```

校验在两端各做一次：

- 服务端读头后立刻校验 `total < 8 || total > 64MB` 即断开（`TcpServer.cpp:L110-116`）
- 解码侧 `TryDecodeFrame` 对 `total < 8` 与 `version != kProtocolVersion` 都返回 false（`Protocol.h:L220-L229`）

版本不匹配不是静默丢弃——`Main.cpp:L135-L141` 会回一条 `S2C_Reject`，原因是 `"protocol version mismatch"`，
客户端在 `NetworkSessionController.cpp:L136-L145` 把它显示成 `被服务器拒绝: ...` 并断开。

**决策与原因**

- **64MB 上限**：防御损坏/恶意头部。没有这个上限，一个读到 `0xFFFFFFFF` 的服务端会尝试 `assign(4GB)`。
- **版本号放帧头而非 payload**：让任何一帧都能被快速拒绝，不需要先解 payload 再判断能不能解。
- **不匹配就 Reject 而不是断开**：让客户端能显示原因，而不是看到「连接莫名其妙断了」。
  这在演示场景很关键——如果客户端和服务端是不同时间编译的，人事后才知道是版本问题，
  否则会去查防火墙。

**证据**

- `Engine/src/Network/Protocol.h:L1-L5,L16,L188-L235`
- `Engine/src/Network/TcpServer.cpp:L106-L121`
- `Server/src/Main.cpp:L127-L160`
- `Editor/src/NetworkSessionController.cpp:L136-L145`

### 4.2 消息类型：7 种，够用且不再加

**事实**

| 值 | 名称 | 方向 | payload |
|---|---|---|---|
| 1 | `C2S_Hello` | C→S | `u16 protocolVersion` + `u16 nameLength` + utf8 name |
| 2 | `S2C_Welcome` | S→C | `u16 playerIndex` + `u32 sceneYamlSize` + YAML 字节 |
| 3 | `S2C_Reject` | S→C | `u16 reasonLength` + utf8 reason |
| 10 | `C2S_Input` | C→S | `u32 seq` + `u16 bits`（W/S/A/D/Q/E 位掩码） |
| 11 | `S2C_Snapshot` | S→C | `u32 tick` + `u16 count` + N × 44 字节 |
| 20 | `C2S_Ping` | C→S | `f64 clientTimeSec` |
| 21 | `S2C_Pong` | S→C | 原样回传 `clientTimeSec` |

枚举值刻意跳号（1/2/3、10/11、20/21），给后续扩展留出区间。

**决策与原因**

- **`C2S_Input` 带 `seq`**：UDP 才需要序号，TCP 是有序的——那为什么还带？因为**序号防的是
  应用层重发与乱序语义**，不是网络乱序。客户端 50Hz 发送，服务端「即到即用」，同一 tick 内可能
  收到多帧；`SessionManager::ApplyInput` 用 `seq <= slot.LastSeq` 丢弃过期帧
  （`SessionManager.cpp:L74-L88`），保证注入的是最新意图而不是某个迟到的旧意图。
- **`S2C_Snapshot` 带 `tick`**：客户端同样做了一次丢弃——`decoded.Tick <= m_Snapshots.back().Tick`
  直接 break（`NetworkSessionController.cpp:L162-164`）。两端各自独立防御，不互相依赖。
- **`Ping/Pong` 只回传时间戳不自己算时间**：RTT 由客户端 `NowSeconds() - clientTime` 得出
  （`NetworkSessionController.cpp:L146-L153`），服务端不需要知道时钟差。这避免了「客户端与服务端
  时钟不同步」这个常见坑——只用了单侧单调时钟。

**证据**

- `Engine/src/Network/Protocol.h:L18-L43`
- `Server/src/Main.cpp:L127-L181`
- `Server/src/SessionManager.cpp:L74-L88`
- `Editor/src/NetworkSessionController.cpp:L146-L153,L162-L164`

### 4.3 显式逐字段小端编码，禁止裸结构体 memcpy

**事实**

`Protocol.h` 顶部注释直接写成规矩：

> 所有消息 = `[uint32 LE 消息总长(含头)] [uint16 LE 类型] [uint16 LE 版本] [payload]`
> 多字节字段一律小端逐字段显式写入（**禁止裸结构体 memcpy**，规避对齐/端序问题）。

实现上 `ByteWriter` 逐字节移位写（`Protocol.h:L50-L86`），`ByteReader` 逐字节拼回并做越界检查
（`Protocol.h:L100-L169`）。浮点走「取 IEEE-754 位模式再按整数写」：

```cpp
void F32(float v) {
    uint32_t bits;
    static_assert(sizeof(bits) == sizeof(v));
    std::memcpy(&bits, &v, sizeof(bits));   // 只 memcpy 到本地整数，不 memcpy 结构体
    U32(bits);
}
```

**决策与原因**

`docs/server/architecture.md:L65` 把历史包袱点明了：

> 项目此前**三次**踩 std140 对齐坑，网络布局同样按「显式写每个字节」处理，规避填充/对齐/端序问题。

这是一条**从别处学来的教训跨模块复用**的例子：GLSL SSBO 的 std140 对齐问题（见 `04` 篇）教会了
作者「布局问题要显式到字节」，于是网络协议一开始就不采用 `memcpy(&struct)`。

**读端全部返回 bool** 也是一致的设计：任何一个字段越界就整体失败，而不是读到半截垃圾继续跑。
配合 `TryDecodeFrame` 的 `consumed` 语义，接收端可以安全地在字节流上循环切帧。

**证据**

- `Engine/src/Network/Protocol.h:L45-L177`
- `docs/server/architecture.md:L65`

### 4.4 一个写错的注释造成了「越界解析」：44 字节 vs 56 字节

**事实**

`SnapshotCodec.h` 的 `EncodeSnapshot` 实际只写 `uuid(u64) + pos3 + rot3 + scale3`，即
**8 + 9×4 = 44 字节/实体**。但旧注释写的是「12 个 float」（会被读成 8 + 48 = 56 字节）。

commit `77fda86` 的正文记录了这个后果：

> `EncodeSnapshot` 实际只写 pos3 + rot3 + scale3 共 9 个 float，实体步长 44 字节
> （8 字节 uuid + 36 字节浮点），旧注释写的 12 个会**误导按 56 字节步长解析的调用方**
> （**冒烟脚本曾依此写出越界错误**）。

**决策与原因**

修复动作是纯注释（`Protocol.h` 与 `SnapshotCodec.h` 一共 19 行 +/-,全是注释），并在
`SnapshotCodec.h:L42` 保留了「旧注释误写为 12*f32」的痕迹：

```cpp
// 编码 S2C_Snapshot payload：tick(u32) + count(u16) + N * [uuid(u64) + 9*f32]
// 9 个 float 依次是 pos3 + rot3 + scale3（旧注释误写为 12*f32，据其实现的解析端会越界）
```

**为什么值得单独记一条**：这是「文档错误导致下游代码错误」的实例，而且**错误先被下游信任、
后被实测推翻**。它同时暴露一个更普遍的风险——**手写序列化代码的布局事实只能以写入代码为准，
注释永远不可信**。测试文档里也因此要求「脚本必须与协议逐字段对照」（`docs/server/testing.md:L79-87`）。

**证据**

- `commit 77fda861f7b178f49f947ae741ce03220f5380a1`
- `Engine/src/Network/SnapshotCodec.h:L41-L62`
- `Engine/src/Network/Protocol.h:L27`（同处修正）
- `docs/server/testing.md:L79-L87`

---

## 5. 快照与插值渲染

### 5.1 只同步 Dynamic 刚体：让带宽与场景规模解耦

**事实**

`CollectSnapshotEntities` 遍历 `IDComponent + TransformComponent + RigidBodyComponent`，
**只收 `BodyType::Dynamic`**（`SnapshotCodec.h:L23-L39`）。Static/Kinematic 一律跳过。

文档给出的量化结论：20Hz 下「几十个实体仅 ~1KB/帧」（`architecture.md:L70`）。

**决策与原因**

- **Static 不动**：地面的位置永远不会变，同步它是纯浪费。演示场景里 4 个实体只有 2 个需要同步
  （`docs/server/网络同步对照测试单.md:L551` 把它写进「已知的非问题」：*快照里只有 2 个实体——设计如此*）。
- **Kinematic 不动**：同样不需要服务器算。若将来有「移动平台」需求，得先决定它归谁算——
  这是一个被推迟的决定，不是被否定。
- **障碍物是 Static**：演示场景里黄色障碍物不参与同步（`网络同步对照测试单.md:L555`）。文档同时
  给了改变方法：「要让障碍物参与同步就把它改成 Dynamic」（`testing.md:L147`）——**语义边界是可调的，
  只是默认选保守值**。

**证据**

- `Engine/src/Network/SnapshotCodec.h:L23-L39`
- `docs/server/architecture.md:L70`
- `docs/server/testing.md:L145-L148`
- `docs/server/网络同步对照测试单.md:L551,L555`

### 5.2 100ms 插值延迟：为什么是 2 个快照周期

**事实**

客户端保留最多 16 帧快照，渲染时刻取「最新快照到达时间 − 100ms」，在前后两帧快照之间做
线性插值（`NetworkSessionController.cpp:L233-L294`）：

```cpp
constexpr double kInterpDelaySec = 0.1;
const double target = m_Snapshots.back().ReceiveTimeSec - kInterpDelaySec;
// 找 target 前后的两帧 a / b，按 (target-a)/(b-a) 求 alpha
pos = glm::mix(prev->Translation, se.Translation, alpha);
rot = glm::mix(prev->Rotation,    se.Rotation,    alpha);
```

**决策与原因**

- **为什么需要延迟**：如果直接渲染「最新快照」，一旦下一帧快照迟到（抖动），就只能停在原地等，
  表现为一顿一顿。延迟一个快照周期后，正常抖动都能被缓冲吸收。
- **为什么是 100ms 而不是 50ms**：20Hz → 间隔 50ms。取 **2 个间隔**可以容忍「丢一个快照周期」的抖动，
  即永远有 a、b 两帧可用（`m_Snapshots.size() < 2` 时直接 return false，不渲染位移）。
- **代价**：输入到可见有 1 RTT + 100ms 的「粘滞感」。这个代价被明确承认并写进已知限制
  （`architecture.md:L146`），而非粉饰。

**一个容易漏掉的细节**：写完 Transform 后必须手动失效世界变换缓存：

```cpp
// 快照写完后强制世界变换缓存失效，本帧渲染重算
if (applied) scene->GetTransformCache().Invalidate();   // L290-L293
```

因为快照是**直接改 Transform 组件**，绕过了正常的变换传播路径。不失效缓存，本帧渲染会拿到上一帧的
世界矩阵，表现为「物体延迟一帧、拖影」。这行是插值能正常工作的必要条件，注释写得很清楚。

**证据**

- `Editor/src/NetworkSessionController.cpp:L233-L294`（含 `:L236` 延迟常量、`:L290-293` 缓存失效）
- `docs/server/architecture.md:L100-L106,L146`

### 5.3 16 帧环形缓冲：一个显式的防积累上限

**事实**

快照入队后立即裁剪到 16 帧（`NetworkSessionController.cpp:L172-175`）：

```cpp
// 缓冲上限 16 帧（0.8s @20Hz），防止积累
while (m_Snapshots.size() > 16)
    m_Snapshots.pop_front();
```

**决策与原因**

100ms 插值只需要 2～3 帧。留 16 帧（0.8s）是**为离群情况留余量**，同时设定硬上限防止
「客户端卡顿期间快照持续堆积 → 恢复后一次性处理几百帧」的雪崩。

上限用 `while` 而非 `if`，即使出现一次极端批量投递也能一次裁干净。

**证据**

- `Editor/src/NetworkSessionController.cpp:L154-L176`

---

## 6. 会话与玩家槽位

### 6.1 玩家实体预置在场景里，按连接顺序分配

**事实**

`SessionManager::BindPlayerEntities` 扫全场景的 `TagComponent`，把 `Tag == "Player1"` /
`"Player2"` 的实体绑到槽位 0 / 1（`SessionManager.cpp:L13-L31`）。连接到来时
`AssignSlot` 从 0 号开始找空槽，满则返回 `UINT16_MAX`（`:L33-L48`），上层据此回 `"server full"`。

**决策与原因**

`architecture.md:L69` 是原文：

> **玩家实体预置在场景中**：不做动态实体生成协议。场景放 2 个 `Player1/Player2` 标记的 Dynamic
> 刚体，服务器按连接顺序分配。

**为什么不做动态生成**：动态生成需要一整套「实体创建/销毁也要同步」的协议，等于把快照同步的
范围从「Transform」扩大到「实体生命周期」。在 2 人演示的约束下，这条路的复杂度收益比极差。

**代价**（必须诚实记录）：**场景是死的**。运行期服务器端增删实体不同步
（`architecture.md:L143`），玩家实体也不能换模型/换形状——只能用场景里预置的那两个。

**证据**

- `Server/src/SessionManager.cpp:L13-L48`
- `Server/src/Main.cpp:L110-L112`（启动时绑定一次）、`:L143-L150`（`AssignSlot` + 满员 Reject）
- `docs/server/architecture.md:L69,L143`

### 6.2 客户端按 UUID 定位实体：绕开 entt 句柄不可跨进程

**事实**

快照里带的是 `u64 uuid`（来自 `IDComponent.ID`）。客户端收到后用 `SceneEntityIndex::Find(uuid)`
反查本地 `entt::entity`（`NetworkSessionController.cpp:L255-L266`）：

```cpp
auto& index = const_cast<SceneEntityIndex&>(scene->GetEntityIndex());
entt::entity entity = index.Find(static_cast<uint64_t>(se.Uuid));
if (entity == entt::null || !registry.valid(entity)) continue;
```

**决策与原因**

entt 的 entity 是「索引 + 版本」的紧凑整数，**只在单个进程的单次运行内有效**，绝不能跨进程传。
UUID 是能被序列化、能被两个独立反序列化（服务器读 YAML、客户端读同一份 YAML）稳定复现的标识。

关键前提：**两端加载的是同一份 YAML**。这就是 `Welcome` 要把整个场景 YAML 下发的原因
（§6.3）——不是省事，而是**保证 UUID 对得上**的必要条件。

找不到实体就 `continue` 而不是报错：客户端可能因为版本差异缺某个实体，跳过它比整帧失败更好。

**证据**

- `Engine/src/Network/SnapshotCodec.h:L14-L20,L30-L35`
- `Editor/src/NetworkSessionController.cpp:L255-L266`
- `docs/server/protocol.md:L63-L73`（「客户端按 UUID 定位实体」）

### 6.3 场景以 YAML 全量下发，走「临时文件 → 正常反序列化」路径

**事实**

服务端启动时把场景文件整个读进内存（`Main.cpp:L98-L108`，日志 `Scene payload prepared: N bytes`），
每个新连接在 `Welcome` 里带一份完整 YAML（`:L152-L159`）。客户端收到的不是「增量指令」，
而是**一份完整的场景文件**，然后走正常反序列化流程：`EditorSceneSession::OpenSceneFromMemory`
（`architecture.md:L58` 记作「服务器 YAML → 临时文件 → 正常反序列化」）。

实际大小：`assets/scenes/network-demo.scene` = **3 487 字节**，冒烟脚本实测 `scene=3487B`。

**决策与原因**

三条理由叠在一起：

1. **必须同源**：两端 UUID 要对齐（§6.2），所以客户端必须用服务器那一份场景，不能用自己硬盘上的。
2. **3.5KB 一帧装得下**：TCP 单帧上限 64MB，一次发完不需要分片协议。这直接来自 §3 的传输层选择。
3. **复用现有反序列化**：走「写入临时文件 → 调用已有的 `SceneSerializer::Deserialize`」这条路，
   而不是为网络写一套「从内存构建场景」的新代码。`OpenSceneFromMemory` 这个命名就是承认它是
   一个**迂回方案**——为了复用已验证的代码路径，甘愿多一次磁盘 I/O。

**代价**：场景变大后（几 MB）这条方案会开始难受：单帧下发阻塞更久、临时文件路径问题、
客户端加载期间无响应。文档没写这个边界，但从「运行期实体增删不同步」这条限制能看出，
场景规模在设计时就被假设为「小且固定」。

**证据**

- `Server/src/Main.cpp:L98-L108,L152-L159`
- `Editor/src/EditorSceneSession.h:L54`、`EditorSceneSession.cpp:L121`
- `docs/server/architecture.md:L58`
- `docs/server/testing.md:L48`（实测 `scene=3487B`）

---

## 7. 输入注入与物理语义：两个真 bug

这一节是网络模块里**技术含量最高**的部分，也是全篇唯一有完整「误判 → 决定性实验 → 真因」记录的地方。
证据主要来自 `.workbuddy/memory/2026-10-01.md`（开发当时的逐条工作记录）与三个 fix commit 正文。

### 7.1 每 tick 覆盖速度导致重力被清零：方块「匀速飘落」

**事实**

旧实现的注入逻辑是**整体覆盖**：

```text
每 tick: velocity = (输入WASD算出的水平速度, 0, 0)
        ApplyEntityLinearVelocity(entity, velocity)     // 底层 = setLinearVelocity 整体覆盖
```

无输入时 `velocity = (0,0,0)`，于是**上一 tick 由 Bullet 累加的重力速度每帧被清零**。
后果不是「掉得慢」，而是**完全没有加速度**：方块以约 `g·dt ≈ 0.16 m/s` 的**匀速**下沉。

修复后（`Main.cpp:L201-L241`）改为**分层接管**：

```text
水平 X/Z：输入直接接管，松键立即停止（演示场景不需要惯性滑行）
垂直 Y  ：默认保留 Bullet 累加的重力；Q/E 按下时才由输入接管
```

**决策与原因**

**为什么必须「读回」而不是「重新算」**：读回当前速度才能保住引擎已累加的重力分量。
新增的三层读取链路是：

```text
Scene::ReadEntityLinearVelocity()                    Engine/src/Scene/Scene.cpp
  → SceneRuntimeCoordinator::ReadEntityLinearVelocity()   .../SceneRuntimeCoordinator.cpp
  → BulletPhysicsWorld::GetEntityLinearVelocity()          .../BulletPhysicsWorld.cpp
```

这条链路由 `df0bafd` 单独一个 commit 补齐，然后 `78f4b39` 才改 `Main.cpp`。
**先暴露读接口、再改注入逻辑**，两个提交都可独立编译——这是本项目一贯的小步提交纪律。

**为什么水平分量仍然覆盖、不保留惯性**：演示场景要「按 W 就走、松手就停」，惯性滑行会让
2 人演示里控制手感变差。这是一个**为演示效果牺牲物理真实**的显式选择，注释里写明了
（`Main.cpp:L222`「演示场景不需要惯性滑行」）。

**这个 bug 最难查的地方**：WASD 水平移动完全正常、Q/E 垂直也正常，**纯协议往返测试测不出来**。
只有观察快照里的 Y 坐标能暴露。这也是 `net_smoke.py` 第 5 项存在的全部理由（§9.2）。

**证据**

- `commit df0bafd53c5aa01576f13adfd04abf5eac21c7d4`（三层读取链路）
- `commit 78f4b390c1034b96d5fbe0accc3c21950ecc7c1e`（正文：修复前 vs 修复后的量化对比）
- `Server/src/Main.cpp:L201-L241`
- `docs/server/testing.md:L59-L77`（含「门禁有效性已实测验证」）
- `.workbuddy/memory/2026-10-01.md`（「问题 2：重力被每 tick 无条件 setLinearVelocity 抵消」）

### 7.2 Bullet 休眠刚体：注入日志正常但方块纹丝不动

**事实**

修好 `7.1` 之后，冒烟脚本开始报 `FAIL: 按住 W 后未前进：Δz=0.000`，而服务端日志显示注入链路完全正常
（`inject slot=0 entity=1 bits=1 vel=(0.00,0.00,5.00)`）。

决定性证据来自临时加的两行日志（`.workbuddy/memory/2026-10-01.md`）：

```text
inject slot=0 entity=1 bits=1 vel=(0.00,0.00,5.00)
[PhyDIAG] preStep  entity=1 vel=(0.000,0.000,5.000) active=0     ← 速度写进去了
[PhyDIAG] postStep entity=1 vel=(0.000,0.000,0.000) pos=(-1.999,0.550,0.003)
```

**真因**：方块落地静止约 1s 后 Bullet 把刚体置为 `active=0`（inactive island）。
`setLinearVelocity()` 只改数值、**不唤醒已休眠的刚体**；`stepSimulation` 跳过整个 inactive island，
速度在同一 tick 内就被丢弃。

修复（`BulletPhysicsWorld.cpp:L641-L653`）：

```cpp
body->activate(true);                            // forceActivation：即使 ISLAND_SLEEPING 也强制唤醒
body->setActivationState(DISABLE_DEACTIVATION);  // 服务器权威模拟下不允许自动休眠
```

**两次误判，都写在记录里了**：

1. **误判一**：上一轮怀疑「0 号槽被别的客户端占用」「entt index ↔ uuid 映射错位」
   「SyncFromECS/SyncToECS 覆盖了速度」——**全是错的**。实测单客户端、干净服务器同样复现。
2. **误判二**：以为 `setActivationState(DISABLE_DEACTIVATION)` 是主因、`activate(true)` 是主因。
   反向实验（只注释掉 `activate(true)`）**仍然 PASS**，说明真正起作用的是
   `DISABLE_DEACTIVATION`（它让刚体永不入睡，休眠态压根不会出现），`activate(true)` 只是
   「首次注入时已睡着」的兜底。**两行都注释掉**才复现 `Δz=0.000`。

**结论**：两行都要保留，缺一不可省略。这条记录的价值在于——**如果只写「加了 activate 就好了」，
后面的人做「简化重构」时很可能会删掉其中一行**。

**为什么这个 bug 特别像脚本 flaky**：与服务器运行时长强相关。长跑服务器必现；
重启后第一次测试（方块还在下落/刚落地）反而能过 → 表现为「时好时坏」。
`.workbuddy/memory` 里直接点了「zcode 那轮『验证通过』大概就撞上了冷启动窗口」。

**证据**

- `commit 3425a18fb6e67b0b52c20e98b0a350ebb8fc6bd4`
- `Engine/src/Physics/BulletPhysicsWorld.cpp:L627-L656`
- `docs/server/testing.md:L173-L195`（§4.1「必须唤醒休眠刚体（踩过的坑）」，含机理与「为什么难查」）
- `docs/server/网络同步对照测试单.md:L523-L535`（D 节，症状 → 真因 → 修复位置表）
- `.workbuddy/memory/2026-10-01.md`（「Bug 1：Bullet 休眠刚体导致速度注入失效」）

---

## 8. Editor 侧接入

### 8.1 从「本地编辑态」到「联机运行态」的切换

**事实**

`EditorSceneSession` 新增 `RuntimeMode { Local, NetworkClient }`，配合 `OpenSceneFromMemory`
（`EditorSceneSession.h:L17-L20,L54,L65-L66`）。收到 `Welcome` 后：重建场景 → 进入联机 Play。
断开连接则自动 Stop 并恢复本地编辑态（`architecture.md:L60`）。

`EditorRenderController` 在联机模式下**跳过本地 `OnUpdateRuntime`**——即客户端不步进物理，
但渲染管线照常（`architecture.md:L59`）。

**决策与原因**

**「跳过物理、保留渲染」这一刀是整个客户端设计的支点**：它让客户端不需要物理世界，
于是也不需要处理「本地物理 + 权威快照如何融合」这个最难的问题。代价是客户端完全没有
本地预测能力（§10）。

**为什么用 `RuntimeMode` 枚举而不是几个 bool**：这是个二选一的模式（要么本地跑物理、
要么纯渲染权威状态），用枚举能避免出现「既跳过物理又期望本地物理」这种非法组合。

**证据**

- `Editor/src/EditorSceneSession.h:L17-L20,L54,L65-L66`
- `Editor/src/EditorSceneSession.cpp:L121`
- `docs/server/architecture.md:L57-L60`

### 8.2 「连接服务器...」点了没反应：ImGui popup ID 上下文

**事实**

旧实现 `OpenConnectDialog()` 只置 `m_ShowConnectDialog = true`，弹窗**永远不出现**。
修复后改为「请求位」模式（`NetworkSessionController.cpp:L27-L48`）：

```cpp
// 只置请求位，不在这里调 ImGui::OpenPopup()。
m_OpenPopupRequested = true;   // OpenConnectDialog()

// DrawDialog() 在自身上下文里消费请求
if (m_OpenPopupRequested) { m_OpenPopupRequested = false; ImGui::OpenPopup("连接服务器"); }
if (ImGui::BeginPopupModal("连接服务器", ...)) { ... }
```

**决策与原因**

commit `6609a16` 正文把机理写清了：

> `BeginPopupModal` 与 `OpenPopup` 必须在**同一个 ID 栈层级**成对出现：`OpenPopup("连接服务器")`
> 记录的 ID 取决于调用点所在的窗口。菜单动作发生在主菜单栏的窗口上下文里，而弹窗要在
> `DrawDialog()` 的调用点绘制，两者 ID 不匹配时弹窗永远不会出现。

顺带把 `SetNextWindowSize` 改为 `ImGuiCond_Appearing`，避免用户手动调整尺寸后被每帧重置。

**这条为什么值得记**：它是一个**纯 GUI 层的网络 bug**——网络连接逻辑完全正常，只是没人能触发它。
排查时若不熟悉 ImGui 的 ID 栈机制，很容易往「socket 没连上」方向查。

**证据**

- `commit 6609a16ebde59a921557d72b0163e1cc9c159f99`
- `Editor/src/NetworkSessionController.cpp:L27-L83`
- `Editor/src/EditorShell.cpp:L116-L120`（菜单项）
- `docs/server/网络同步对照测试单.md:L530`（症状 → 真因表）

### 8.3 菜单与状态串：把 RTT 摆在用户眼前

**事实**

菜单结构固定为「网络 → 连接服务器... / 断开连接」两项，按连接状态互斥置灰
（`EditorShell.cpp:L116-L120`）。连接后状态串为
`已连接 (P1, RTT 33ms)`（`NetworkSessionController.cpp:L303-L316`）。

**决策与原因**

**RTT 常驻显示**不是装饰：在没有网络质量监控工具的前提下，它是判断「卡是网络还是本地」的唯一手段。
演示现场如果觉得卡，看这个数字就能分流。

**代价**：状态串每帧重建 `std::string`（`std::to_string` 两次）。对 60fps 无影响，但这是一个
「为了可观测性接受微小开销」的例子。

**证据**

- `Editor/src/EditorShell.cpp:L116-L120`
- `Editor/src/NetworkSessionController.cpp:L303-L316`
- `docs/server/testing.md:L114`（预期现象表里的状态串）

---

## 9. 测试体系：为什么网络测试不能无人值守

这是本篇最值得完整记录的一条**约束的由来**——它不是「懒」，而是被三个 bug 教育出来的。

### 9.1 手工 GUI 闭环是必须的，因为 bug 都藏在断言盲区

**事实**

网络测试被刻意拆成两层，且**分层理由写在文档里**：

| 层 | 工具 | 能自动化吗 | 覆盖 |
|---|---|---|---|
| A 协议冒烟 | `tests/manual/net_smoke.py` | ✅ 全自动，退出码判定 | 握手/心跳/快照流/水平输入/重力 |
| B GUI 双端闭环 | 手工点 | ❌ **必须人工** | 场景自动加载、双端视觉一致、断开恢复、弹窗 |

`docs/server/测试单` 的 B 部分开头直接声明「需人工，约 10 分钟」，并在 `.workbuddy/memory` 里
多次记录「B 部分 GUI 仍未由我实测」。**这句「未实测」被反复声明了三次以上**（连同 `6609a16`
的弹窗修复直到用户在主工作区重建 Editor 后手动点过才闭环）。

**决策与原因**

因为**自动化断言能覆盖的恰好是没出 bug 的那些路径**：

- `7.1` 的重力 bug：协议往返全部正常，只有观察 Y 坐标才暴露
- `7.2` 的休眠刚体 bug：「注入成功」的日志完全正常，方块纹丝不动
- `8.2` 的弹窗 bug：socket 层完全正常，用户根本进不到连接逻辑

三条全都在「脚本 PASS / 日志正常」之外。所以 `AGENTS.md` 里写了硬约束：

> 网络同步的协议冒烟与多终端演示说明见 `docs/server/testing.md`；
> **测试场景和服务器应先启动，不要默认网络测试可以直接无人值守执行**。

**证据**

- `docs/server/testing.md:L31-L88`（A 部分）、`:L91-L121`（B 部分「需人工，双 Editor」）
- `docs/server/网络同步对照测试单.md:L238-L252`（B 部分定位）
- `AGENTS.md`（Tests 节）
- `.workbuddy/memory/2026-10-01.md`（反复声明 B 部分未实测的三处记录）

### 9.2 重力门禁：一个「反向验证过」的断言

**事实**

`net_smoke.py` 第 5 项不是「测重力」，而是一个**回归门禁**：

```text
正常：Q 抬升约 4m，松手后约 0.9s 落回地面
退化：松手后匀速下沉，3s 内仅回落约 0.48m → 断言失败
```

**门槛有效性用反向实验证明过**（这是本项目测试里少见的严谨动作）：临时把注入改回旧的覆盖式写法
重编，同一脚本给出

```text
FAIL: 重力异常：从峰值 y=2.48 松手 3.0s 内仅回落 0.095m（期望 > 1.0m，当前最低 y=2.39）。
```

修复版回落 2.02m，退化版 0.095m，断言阈值 1.0m —— **区分度约 20 倍**。

**决策与原因**

**为什么不直接在开局测下落**：方块起点 y=1.5，落到静止高度 y≈0.55 只需约 0.44s。
脚本连上时它早就落地静止了，直接测会得到 Δy≈0 的**假失败**。所以必须先用 Q 把方块重新抬到空中。

这个「先抬升再测回落」的设计不是自然想到的，是踩过假失败之后改的
（`testing.md:L66-68` 专门解释了这一点）。

**证据**

- `docs/server/testing.md:L59-L77`
- `tests/manual/net_smoke.py:L1-L46`（文件头把设计理由全写了，包括「连续跑到第 3 次以后可能失效」）
- `commit c6f12c6554c2169d07036760e738142a8ac91dfe`

### 9.3 冒烟脚本硬编码槽位导致误报：一个「测试的测试」

**事实**

`net_smoke.py` 原版硬编码「本脚本占 0 号槽、找初始 x≈-2 的实体」。当 0 号槽被别的连接
（比如编辑器）占着时，脚本实际拿到 1 号槽、实体在 x=+2，于是它按 x≈-2 找到了**对方那个
没有输入的实体**，误报「按住 W 后未前进」。

修复：改为按 `Welcome` 返回的 `player_index` 决定期望初始 x，并**额外断言输入没有串到对方实体**
（`commit 46a9efe` 正文）。

**决策与原因**

原来的写法假设「脚本是唯一客户端」——这在单人自测时成立，在演示/联调时立刻崩。
新写法把「槽位」变成被测对象的一部分：**脚本不再假设自己是谁，而是先读服务端告诉它的身份**。

值得注意的是修复顺带加的那条断言：「输入没串到对方实体」。这防的不是原来的 bug，
而是下一类 bug（槽位绑定错位导致 A 的输入驱动了 B）。**修 bug 时顺手补上相邻风险的断言**
是这个脚本质量高于一般一次性测试脚本的原因。

**证据**

- `commit 46a9efe1498f8c1acec27cf5f21dfc9bb6cdb791`
- `tests/manual/net_smoke.py`（文件头说明「本脚本占用的槽位由服务器决定，**不假定是 P1**」）
- `docs/server/testing.md:L51`（实测输出里的 `player=P1`）

### 9.4 一键脚本：为了「来不及时慢慢点」

**事实**

两个脚本，职责严格区分（`tests/manual/run_oneclick_test.py` 文件头写得很清楚）：

| 脚本 | 客户端类型 | 能自动判定 | 用途 |
|---|---|---|---|
| `run_oneclick_test.py` | 无头脚本客户端（`net_smoke.py`） | ✅ PASS/FAIL | 回归 |
| `run_three_terminal_demo.py` | **真 GUI Editor** | ❌ 无法断言 | 演示 |

一键脚本的流程里有一个**非直觉的必需步骤**：

```text
1. 检查产物  2. 清残留 Server.exe  3. 自动挑空闲端口
4. 后台起服务并等真正监听  5. **等 10 秒**  6. 跑 net_smoke  7. 关服 → 结论
```

第 5 步的 10 秒是**等方块落地休眠**——正是 `7.2` 那个 bug 的触发条件。
`run_oneclick_test.py` 注释原文：「修复前正因如此才必然失败」。

**决策与原因**

- **为什么要一键**：用户的原始动机是「来不及点」（`.workbuddy/memory` 记录）。演示前的回归必须
  在 25 秒内跑完，否则人不会跑。
- **为什么「等监听」不能用「等进程存活」代替**：进程在跑但没 bind 时早连会失败。
  三终端脚本用 `create_connection` 真探端口（`run_three_terminal_demo.py`）。
- **为什么三终端脚本不能自动化断言**：它起的是真 GUI 客户端，连接动作必须人点菜单。
  脚本只负责「把三个终端窗口摆好、进程起好、端口定好」。**这条边界在脚本文件头第一段就声明了**，
  避免后来者误以为跑一遍就算测过 GUI。

三终端脚本用 Windows 专有的 `creationflags=0x10`（`CREATE_NEW_CONSOLE`）+ `shell=True` 包
`title <角色> && "exe" args`，让每个进程各占一个可读标题的终端窗口；非 Windows 退化为普通 `Popen`。

**证据**

- `commit 651e2ca301fcde57f9099fefeca6ed805ed28259`（一键测试）
- `commit 46db1cd01e8f54e2c95d3e97c2b8795e716383ba`（三终端演示）
- `tests/manual/run_oneclick_test.py:L1-L30`、`tests/manual/run_three_terminal_demo.py:L1-L30`
- `.workbuddy/memory/2026-10-01.md`（「本轮最有价值的一件事」「不能只看进程存活」）

### 9.5 Windows 控制台乱码：分清「显示乱码」与「字节损坏」

**事实**

一键脚本输出中文全乱码。排查结论分两层：

1. **显示层**：用户终端 `chcp` = 936(GBK)，脚本输出 UTF-8 字节 → 显示乱码，**数据没错**。
2. **字节层（真 bug）**：旧 `smoke.log` 里出现 `\xef\xbf\xbd`（U+FFFD）——这是
   **GBK 字节被按 UTF-8 解成替换字符后再存成 UTF-8**，**不可逆**。根因是一键脚本用
   `text=True, encoding="utf-8"` 硬解子进程输出。

修复（`commit 4c09287`）：两个脚本都加 `_setup_console_encoding()`（`SetConsoleOutputCP(65001)`
+ `stdout/stderr.reconfigure(encoding="utf-8")`）；子进程捕获改为 `capture_output=True`（bytes）
并按 **UTF-8 → GBK 顺序试解**，同时给子进程注入 `PYTHONIOENCODING=utf-8`。

**决策与原因**

`.workbuddy/memory` 记下的教训是本条的核心：

> Windows 上跑含中文的 Python 脚本，「乱码」要分两种：**显示乱码**（终端代码页不符，可修）
> vs **字节损坏**（错误 decode 后再编码，不可逆）。取证办法：读文件原始字节，看是合法 UTF-8
> 还是含 `\xef\xbf\xbd`。**只看终端输出分不清。**

这条对任何「日志看起来坏了」的排查都适用：**先取证到字节，再判断是显示问题还是数据问题**。

**证据**

- `commit 4c0928751a9572cd6475244e6145a21ab350d17a`
- `tests/manual/net_smoke.py:L50-L72`（`_setup_console_encoding`）
- `.workbuddy/memory/2026-10-01.md`（「控制台中文乱码排查」整节）

### 9.6 两份测试文档的分工：一个写「为什么」，一个写「怎么做」

**事实**

| 文档 | 行数 | 定位 |
|---|---:|---|
| `docs/server/testing.md` | 226 | **为什么**：协议细节、bug 机理、常量表、盲区 |
| `docs/server/网络同步对照测试单.md` | 665 | **怎么测**：0 准备 → A 协议冒烟 → B GUI 闭环 → C 记录表 → D 排查 |

测试单的结构里有一张「C 结果记录表」，把 10 个检查项做成可打勾 + 填写实测值的表格，
末尾留「测试人 / 日期」。

**决策与原因**

`.workbuddy/memory` 记的分工理由是：「测试单写『怎么测、看到什么算对』，testing.md 写『为什么、协议细节』」。

**这张记录表的价值**：它把「测试」变成可留档的事实。答辩前如果要证明「联机功能是验证过的」，
一张填好的表比一句「测过了」有力得多。

**代价与教训（写文档时踩的坑，全部记录在案）**：初稿凭代码推断，**多处与实况不符**，逐条核正：

1. 服务器启动日志顺序**猜反了**。实际是
   `RuntimeStart → Runtime started → Listening → Scene payload prepared → Slot 1 → Slot 0`。
2. 错误文案**是编的**。真实端口占用报错是 `[Server] Failed to start network on port 30000`，
   不是 `Failed to bind port 30000`。
3. `Scene payload prepared` 在 `Listening` **之后**，不是之前。
4. A.3 的 tick 位置数字**是编的**，实测重跑才拿到真值：
   tick120 `y=0.55,z=2.81` → tick180 `y=3.69,z=3.97` → tick240 `y=0.58,z=3.97`。

由此得出的教训原文：

> **给用户跑的文档，所有"应该看到"的输出都必须真跑一遍抓取，不能从代码推导。**

**证据**

- `docs/server/testing.md`、`docs/server/网络同步对照测试单.md:L493-L511`（C 记录表）
- `docs/server/网络同步对照测试单.md:L657`（附录「这份测试单与 testing.md 的分工」）
- `.workbuddy/memory/2026-10-01.md`（「写文档时踩的坑（说明文档数字必须实测）」四条）
- `commit 48c0e7897b315ecf5d7344b709d3d9e039615c09`（测试单）

---

## 10. 明确排除的范围：客户端预测与回滚

这是本篇**最重要的一条架构决策**，因为它不是「还没做」，而是**评估后决定不做**，并且把评估结论留在了代码库里。

### 10.1 三个硬障碍

**事实**

现状：`RuntimeMode::NetworkClient` 下客户端**不步进本地物理**，只用 `ApplyInterpolatedTransforms`
写快照位置后渲染。按下 W 到看见移动，需等一个 RTT 加 100ms 插值延迟，有可感知的「粘滞感」。

评估后的三个硬障碍（`architecture.md:L108-L120`）：

1. **客户端没有物理世界**：`NetworkClient` 模式跳过 `OnUpdateRuntime`，要预测就得让客户端拥有一份
   真实的 Bullet 物理世界（场景需含 RigidBody、需 `OnRuntimeStart`、需每帧 `stepSimulation`）。
   **这一步把「改网络层」变成了「改运行时架构」。**
2. **物理确定性难以对齐**：回滚要求「同输入序列 → 服务器与客户端算出完全相同结果」。Bullet 的
   跨机器 bit-level 确定性需要严格统一固定步长、初始状态、求解器迭代与接触求解顺序；而当前服务器
   每 tick「读回 Bullet 累加的重力速度再覆盖水平分量」，**该累积过程本身即浮点相关**，
   客户端重放难以完全复现。
3. **回滚需要状态还原**：需为被预测实体保存历史（位置+速度）并支持 teleport 回滚
   （`setWorldTransform` + `setLinearVelocity` + 强制唤醒，**须与「休眠刚体」修复配合**），
   代码量与风险都不小。

**决策与原因**

`architecture.md:L122-L127` 给出的可行折中与最终决定：

> **可行折中**（若将来要做）：只预测**水平位移**。水平分量每 tick 被硬重置为输入值、不依赖物理累积，
> 确定性要求大幅降低；重力/Y 轴不预测。即便这个折中版本，仍需客户端物理世界 + 输入历史 +
> 权威快照硬纠正，**属中等改动**。
>
> **当前决策**：鉴于演示目标为局域网 2 人、100ms 插值延迟在演示中几乎不可感知，且**难点在「给客户端
> 配确定性物理」而非网络层本身**，本阶段不做预测回滚。

注意最后那半句——**难点不在网络层**。正是这条判断让「不做」成为正确决定：如果难点在网络层，
那补齐它是本模块的事；难点在运行时架构，那它属于另一个阶段的工作量。

`commit ec2904d` 正文还记录了决策过程本身：

> 在合并回 `feature/network-server` 前，把两处有意为之的简化及其**量化依据**记录进架构文档，
> 作为实现的边界与后续演进接口。

即：这些限制**不是遗忘，是刻意固化成文档**。这是本篇最值得学习的一个工程习惯——
把「我不做什么」和「为什么不做」写成正式文档，比只写「我做了什么」更有价值。

**证据**

- `commit ec2904d781e751388f98a504f5c02d6db5d50c54`
- `docs/server/architecture.md:L101-L127`
- `.workbuddy/memory/2026-10-01.md`（「决策依据（用户在讨论后放弃预测回滚）」+「用户最终决定：不管了，合并回去，把局限和进度写进提交」）

### 10.2 为什么这篇要「诚实交代不做预测/回滚」

**事实与原因**

三条理由，按重要性排：

1. **它是可验证的架构边界，不是技术债**。文档里同时给出了「现状 / 生产级做法」对照表
   （`architecture.md:L129-L137`），把 TCP、Nagle、纯插值、全量快照、依赖重传五项逐一标出。
   读者能自己判断「这个系统离生产级差几层」，不需要猜。
2. **它解释了「为什么手感没那么好」**。如果不写，第一个试用的人就会问「我按 W 怎么有延迟」，
   然后要么被当成 bug 去修（浪费时间），要么被当成缺陷不敢展示（丢掉演示价值）。
3. **它把「将来怎么改」也留好了**。折中方案（只预测水平位移）写明了，且指明了为什么它比全量预测
   容易——因为水平分量「每 tick 被硬重置、不依赖物理累积」。这句话本身就是对确定性问题的洞察。

**值得单独注意**：`ec2904d` 这条 commit 只改了一个 markdown 文件（+76 行），却是一个
**合并前的最后一道工序**（`git merge --ff-only` 之前）。把「说清楚我做了什么、没做什么」
放在合并前的最后一步，而不是合并后的某一轮，说明这在流程里被当作**交付条件**而不是文档任务。

---

## 11. 构建、CI 与依赖

### 11.1 asio 是新增的 vcpkg 依赖

**事实**

`vcpkg.json:L6` 新增 `asio`，`:L12-L15` 锁定 `1.32.0`。首次配置会由 vcpkg manifest 模式自动安装
（连同 ffmpeg 从源码构建，耗时较长——`testing.md:L11-12`）。

**决策与原因**

standalone asio（header-only + `ASIO_STANDALONE`）而不是 Boost.Asio：**不引入整个 Boost**。
代价是 asio 的一些依赖 Boost 的功能不可用（例如某些 coroutine 绑定），但本项目只需要
`io_context` + `async_read/async_write` + `asio::post`，完全够用。

**环境坑（与本项目其他模块共有的）**：`.workbuddy/memory` 记了两条

- **MSBuild 环境变量大小写冲突**：同时存在 `HTTPS_PROXY` 与 `https_proxy` 会让 cmake 报
  `No CMAKE_C_COMPILER could be found`。构建前需 `unset HTTP_PROXY HTTPS_PROXY`。
- **googletest FetchContent 需要网络**：`-DBUILD_TESTING=OFF` 可跳过（tests 受该开关保护）。

**证据**

- `vcpkg.json:L6,L12-L15`
- `docs/server/testing.md:L9-L20`
- `docs/server/网络同步对照测试单.md:L560-L580`（「附：如果没有 build 目录」）
- `.workbuddy/memory/2026-10-01.md`（「环境坑（本机复现，避免重复踩）」）

### 11.2 Server 目标与 CI 矩阵

**事实**

`Server/CMakeLists.txt` 是一个极简 target：`GLOB_RECURSE` 收 `src/*.cpp` → `add_executable(Server ...)`
→ 链 `Engine` → 加 `engine_apply_warnings` / `engine_apply_sanitizers`，MSVC 下补 `/utf-8`。

CI 在 Windows（`build.yml:L59-L60`）与 Linux（`:L172-L173`）两个矩阵都执行
`cmake --build ... --target Server`。

**决策与原因**

- **Server 链 `Engine` 静态库而不是复制代码**：这是 §4 之外另一个「共享而非重复」的决定。
  `docs/server/architecture.md:L64` 的对应表述是「网络代码放 Engine 而非 Server/Editor：
  两端链接同一个静态库，协议/编解码只有一份」。
- **CI 只构建不运行**：Server 需要场景文件 + 端口 + 运行时长，且 B 部分 GUI 无法自动化
  （§9.1）。所以 CI 的角色是「不让人把 Server 编坏」，运行验证靠本地脚本。
- **`engine_apply_sanitizers(Server)`**：Server 在 Linux sanitizer 任务里也能被查，
  这对一个跑循环 + 网络的进程是有价值的（虽然仓库内无记录表明实际抓到过问题）。

**证据**

- `Server/CMakeLists.txt`（全文 18 行）
- `.github/workflows/build.yml:L59-L60,L172-L173`
- `docs/server/architecture.md:L64,L164`
- `commit 370315e1087fe958d85a85b30a8d1dd6b22c6564`（「CI 增加 Server 构建验证」）

### 11.3 一个连带的构建缺陷：默认 preset 下 Editor 编不过

**事实**

`67aa717` 修的问题与网络没有直接关系，但**是在网络开发过程中被撞出来的**：
`EditorViewportController.cpp` 无条件 `#include "Platform/Vulkan/VulkanContext.h"`，
而该头文件内容被宏保护，于是 `ENGINE_ENABLE_VULKAN=OFF` 时报

```text
Engine/Platform/Vulkan/VulkanDeletionQueue.h(3,10): error C1083:
无法打开包括文件: "vulkan/vulkan.h"
```

`GrassRenderSystem.cpp` 是同类遗漏。

**决策与原因**

加 `#ifdef ENGINE_ENABLE_VULKAN` 保护。文档给了**可操作的排查提示**
（`testing.md:L225-226`）：

> **如果以后新代码在默认 preset 下报 `vulkan/vulkan.h` 找不到，先检查是不是漏了宏保护**
> ——本机未装 Vulkan SDK，`vs2022-vulkan` preset 暂时无法在本机验证。

**为什么这条要记在网络篇**：因为它直接决定了「网络模块能不能在本机编」。
本机没有 Vulkan SDK，只能走默认 preset；默认 preset 编不过 = 网络模块无法验证。
`.workbuddy/memory` 明确写了这是修 `67aa717` 的直接动因。

**证据**

- `commit 67aa7174504d58e17af190b64c4ab15761ac4a84`
- `docs/server/testing.md:L212-L226`（§6「非 Vulkan preset 下的构建缺陷（已修）」）
- `.workbuddy/memory/2026-10-01.md`（「本机无 Vulkan SDK」条）

---

## 12. 遗留问题

按「是否阻塞演示」排序。标注「已记录」的表示作者已在文档中声明；标「未记录」的是本次写作时的补充发现。

### 12.1 已记录在案的（作者自己声明过）

| # | 问题 | 影响 | 记录位置 |
|---|---|---|---|
| 1 | 无断线重连、无状态恢复 | 断开要重新走完整握手 | `architecture.md:L141` |
| 2 | 无加密/认证 | 仅限局域网/可信环境 | `architecture.md:L142` |
| 3 | 运行期服务器端实体增删不同步 | 场景是死的 | `architecture.md:L143` |
| 4 | SPH 流体/粒子不做网络同步 | 联机演示看不到流体 | `architecture.md:L144` |
| 5 | TCP 队头阻塞在公网放大抖动 | 仅适合局域网 | `architecture.md:L145` |
| 6 | 无预测回滚，输入有 1 RTT + 100ms 粘滞感 | 手感 | `architecture.md:L146` |
| 7 | **未开 `TCP_NODELAY`**，Nagle 生效 | 20Hz 下可忽略 | `architecture.md:L95-96,L134` |
| 8 | **Vulkan 侧运行时完全无验证证据** | 仅 CI 编译证据 | `testing.md:L202-208` |
| 9 | 双 Editor 同开时的资源冲突（logs 共享、自动保存）未实测 | 演示时可能踩 | `testing.md:L200` |
| 10 | 长时间运行（>10 分钟）的快照缓冲与内存稳定性未压测 | 长演示风险 | `testing.md:L201` |

### 12.2 本篇补充发现的（未在原文档中记录）

| # | 问题 | 依据 | 严重度判断 |
|---|---|---|---|
| 11 | `Server/src/Main.cpp:L243` 用假相机满足 `OnUpdateRuntime` 签名 | 代码 | 低（但需注释说明，否则会被误删） |
| 12 | 场景以「临时文件 → 反序列化」下发，场景变大后会难受 | §6.3 | 低（当前 3.5KB 无感） |
| 13 | 客户端 `NetworkSessionController::GetStatusText` 每帧构造两次 `std::string` | 代码 L303-316 | 极低 |
| 14 | `TcpServer::SessionCount()` 无锁读取 `m_Sessions`（IO 线程写） | `TcpServer.cpp:L216-L219` vs `:L74-77` | 低（推测：当前无调用方，若将来用于 UI 展示会有数据竞争） |
| 15 | `net_smoke.py` 连续运行 3 次以上会因方块已移位而失效 | `net_smoke.py:L44-45` 自称 | 中（一键脚本每次重启服务器，规避了此问题） |

> 关于 #14：`TcpServer.h:L59-60` 明确写了「所有会话状态仅在 `io_context.run()` 线程读写」，
> `Send`/`Broadcast` 都经 `asio::post` 回到 IO 线程。`SessionCount()` 是唯一在注释契约之外
> 直接读 `m_Sessions` 的接口——**推测**目前无调用方（`Server/src/` 里未检索到使用），
> 但它的存在本身就是个陷阱，将来有人拿它做「在线人数」UI 就会踩到。

### 12.3 与文档不一致的项（需要后续修正）

| # | 描述 |
|---|---|
| 16 | `.workbuddy/memory/2026-10-01.md` 记 `Server/src` 为 408 行，实测 **424 行**（§0.5） |
| 17 | `docs/server/testing.md` 适用分支写 `feature/network-server`（`:L3`），但该分支已 ff-only 合入主线，文档未更新 |
| 18 | `docs/server/testing.md:L45` 的「实测输出（本机 Windows 2026-10-01）」未标注具体构建 hash，可复现性略弱 |

---

## 附录 A：本章涉及的完整 commit 清单

按时间顺序。hash 为完整 40 位，便于回查。

| 日期 | Commit | 说明 |
|---|---|---|
| 2026-09-09 | `b8eab308098d07319adfab939aff9817d32155f8` | 无头 Server target + Engine 无渲染模式 |
| 2026-09-09 | `ed2c7a8aea08f7f988cc0dce653a0bec160bef99` | asio TCP 传输层 + Editor 连接会话 |
| 2026-09-09 | `e87d86b57d4b4cfd195af5975cec796b8f37317e` | 服务器场景下发 + Editor 联机运行态 |
| 2026-09-09 | `629442634b7abbd2ccffedaad5b702ce3b10fe49` | 快照同步 + 输入上行 + 客户端插值渲染 |
| 2026-09-09 | `370315e1087fe958d85a85b30a8d1dd6b22c6564` | 架构/协议文档 + CI 加 Server 构建 |
| 2026-10-01 | `df0bafd53c5aa01576f13adfd04abf5eac21c7d4` | 暴露实体线速度读取接口（三层链路） |
| 2026-10-01 | `78f4b390c1034b96d5fbe0accc3c21950ecc7c1e` | 输入注入改分层速度接管，修重力清零 |
| 2026-10-01 | `67aa7174504d58e17af190b64c4ab15761ac4a84` | 非 Vulkan preset 补宏保护 |
| 2026-10-01 | `77fda861f7b178f49f947ae741ce03220f5380a1` | 修正快照实体 9 float / 44 字节注释错误 |
| 2026-10-01 | `c6f12c6554c2169d07036760e738142a8ac91dfe` | 协议冒烟回归脚本 + 测试指南 |
| 2026-10-01 | `48c0e7897b315ecf5d7344b709d3d9e039615c09` | 可逐条对照执行的测试单 |
| 2026-10-01 | `6609a16ebde59a921557d72b0163e1cc9c159f99` | 修「连接服务器」对话框不弹出 |
| 2026-10-01 | `3425a18fb6e67b0b52c20e98b0a350ebb8fc6bd4` | 注入线速度时唤醒休眠刚体 |
| 2026-10-01 | `46a9efe1498f8c1acec27cf5f21dfc9bb6cdb791` | 冒烟脚本按实际槽位定位实体 |
| 2026-10-01 | `651e2ca301fcde57f9099fefeca6ed805ed28259` | 一键网络同步测试脚本 |
| 2026-10-01 | `4c0928751a9572cd6475244e6145a21ab350d17a` | 修 Windows 控制台中文乱码 |
| 2026-10-01 | `46db1cd01e8f54e2c95d3e97c2b8795e716383ba` | 三终端联机演示启动脚本 |
| 2026-10-01 | `ec2904d781e751388f98a504f5c02d6db5d50c54` | 沉淀 TCP 选型与预测回滚评估结论 |

## 附录 B：关键文件索引

| 路径 | 行数 | 职责 |
|---|---:|---|
| `Engine/src/Network/Protocol.h` | 237 | 帧格式、消息类型、`ByteWriter/ByteReader`、`EncodeFrame/TryDecodeFrame` |
| `Engine/src/Network/SnapshotCodec.h` | 112 | 快照/输入 payload 编解码 |
| `Engine/src/Network/TcpServer.h/.cpp` | 89 / 259 | 单 IO 线程多客户端服务端，事件经互斥队列交主线程 |
| `Engine/src/Network/TcpClient.h/.cpp` | 70 / 201 | 阻塞连接 + IO 线程收发 + 主线程 `Poll()` |
| `Server/src/Main.cpp` | 279 | 启动流程 + 60Hz 主循环 + 输入注入 + 20Hz 快照 |
| `Server/src/SessionManager.h/.cpp` | 55 / 90 | 会话 → 槽位/实体映射 + 输入序号防乱序 |
| `Editor/src/NetworkSessionController.h/.cpp` | 96 / 318 | 连接对话框、握手/心跳、快照缓冲与插值、输入采样上行 |
| `Engine/src/Core/Headless.h` | 19 | 无头模式全局开关 |
| `tests/manual/net_smoke.py` | 342 | 五项协议冒烟回归（含重力门禁） |
| `tests/manual/run_oneclick_test.py` | 310 | 一键回归（等 10s 让刚体休眠） |
| `tests/manual/run_three_terminal_demo.py` | 265 | 三终端 GUI 演示启动器（无法自动断言） |
| `docs/server/architecture.md` | 164 | 架构、关键设计决策、传输层选型、已知限制 |
| `docs/server/protocol.md` | 99 | 线上协议规范 v1（逐字段布局） |
| `docs/server/testing.md` | 226 | 测试指南（含两个 bug 的机理） |
| `docs/server/网络同步对照测试单.md` | 665 | 逐条可执行的测试单 + 结果记录表 |
