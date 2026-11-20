# AI 开发历史档案

这个文件夹记录本项目（C++20 3D 引擎 + 可视化编辑器，毕业设计）在**使用 AI 编码助手开发过程中**
遇到的问题、当时的决策方案，以及为什么那样决策。

数据来源是本机真实保存的 **Claude Code 与 Codex 完整对话历史**（不是事后回忆、不是补写）。
每个技术结论都带引证 ID，可以回溯到具体会话的具体位置。

---

## 这个文档集给谁看

| 读者 | 用途 |
|---|---|
| **我自己（项目作者）** | 隔了几个月想不起"当时为什么这么改"时查档；答辩前准备"你遇到过什么困难、怎么解决的" |
| **答辩老师 / 评审** | 想快速判断"这是自己做的还是抄的"——这里能看到完整的试错过程，包括走错的路 |
| **未来的 AI Agent** | 接手这个项目时先读这里，避免重复踩已经踩过的坑 |
| **后来的人** | 想复刻这套"AI 协作开发"工作流 |

## 三条使用路径

**① 我遇到一个 bug，想看看以前是不是踩过**
→ 按技术领域翻 `01`～`07` 篇，每篇末尾都有「遗留问题」，写了哪些坑**至今还开着**。

**② 我想知道某个设计为什么长成现在这样**
→ 翻对应主题篇的 **决策 + 原因** 字段。特别推荐 `05`（架构重构）和 `03`（Vulkan 双后端取舍）。

**③ 我想复盘"我是怎么用 AI 做项目的"**
→ 直接读 `09-ai-workflow.md`，末尾有一份可直接当 checklist 用的协作约定。
`00-历史来源与提取方法.md` 则说明了这些历史是**怎么从原始文件里挖出来的**。

---

## 目录

| 文件 | 内容 | 一句话概括 |
|---|---|---|
| [README.md](README.md) | 本文件 | 入口与总览 |
| [00-历史来源与提取方法.md](00-历史来源与提取方法.md) | 数据来源、格式解析、提取流程、局限 | **想知道结论可不可信，先读这篇** |
| [01-build-toolchain.md](01-build-toolchain.md) | 构建、依赖与工具链 | CMake/MSVC/vcpkg/preset 踩过的坑，以及为什么把路径写死成绝对路径 |
| [02-renderer-opengl.md](02-renderer-opengl.md) | 渲染器与 OpenGL 后端 | GLSL 双路径、Framebuffer/MSAA、IBL 调试、粒子与流体合成 |
| [03-vulkan-migration.md](03-vulkan-migration.md) | Vulkan 后端迁移 | 为什么做双后端而不替换 OpenGL，以及同步/descriptor 的返工史 |
| [04-cuda-fluid-sph.md](04-cuda-fluid-sph.md) | CUDA sidecar 与流体/SPH | CUDA 旁路、中毒回退、三后端语义对齐的拉锯战 |
| [05-scene-editor.md](05-scene-editor.md) | 场景 / ECS / 编辑器架构 | Scene 与 EditorLayer 从单体类拆成协调器的全过程 |
| [06-network-server.md](06-network-server.md) | 网络同步与无头服务器 | 服务器权威 + 60Hz + TCP 的选择理由，以及为什么明确不做预测回滚 |
| [07-performance-benchmark.md](07-performance-benchmark.md) | 性能剖析与 Benchmark | 从"玩着卡"到 VTune 定位，再到三后端实验矩阵与可复现图表 |
| [08-docs-thesis.md](08-docs-thesis.md) | 论文、教材与交付文档 | 论文/教材/竞赛/演示视频这些交付物的取舍与可复现性要求 |
| [09-ai-workflow.md](09-ai-workflow.md) | AI 协作流程与工具链治理 | 两个 AI 助手怎么分工、协作机制怎么一步步固化下来的 |

> 重新生成语料的脚本在 [`scripts/ai-history/`](../../scripts/ai-history/)，见文末。

### ⚠️ 关于 `06-network-server.md` 的特殊体例

这一篇**没有引证 ID**，因为它对应的开发期（2026-09～10）在本机**完全没有对话历史**：
- Claude Code 侧 9 月后只剩 8 个短会话，内容全是 `hi?` 与 API 报错；
- Codex 侧最新 rollout 停在 2026-08-29；
- `TcpServer` / `TcpClient` / `net_smoke` / `C2S_` / `S2C_` / `NetworkSession` / `联机` / `无头` 等关键词
  在 15681 条语料里**全部 0 命中**。

因此该篇改用「**仓库证据档案**」体例：以 git commit（含完整 hash）、`docs/server/*.md`、
源码位置为证据锚点，而不是对话引证。**这是数据缺失下的诚实处理，不是偷懒。**

---

## 质量自检

本文件集的所有引证 ID 都经过脚本逐条校验：

| 检查项 | 结果 |
|---|---|
| 引证 ID 去重后总数 | 484 条 |
| 在语料中**能查到原文**的条数 | **484 / 484（100%）** |
| 失效引证 | **0** |
| 文档总行数 | 约 8,800 行（不含语料） |

复现校验：

```bash
# 校验所有 `来源/会话前8位/序号` 形式的引证是否真实存在
uv run python - <<'PY'
import re, json, glob
rows = [json.loads(l) for l in open(".tmp/ai-history-corpus/messages.jsonl", encoding="utf-8")]
per, index = {}, {}
for r in rows:
    k = (r["source"], r["session"]); per[k] = per.get(k, -1) + 1
    index[f"{r['source']}/{r['session'][:8]}/{per[k]:04d}"] = r
total = miss = 0
for f in sorted(glob.glob("docs/ai-dev-history/*.md")):
    txt = open(f, encoding="utf-8").read()
    for cid in set(re.findall(r"`(codex|claude-code)/([0-9a-zA-Z\-]{8})/(\d{4})`", txt)):
        total += 1
        miss += "/".join(cid) not in index
print(f"引证 {total} 条，失效 {miss} 条")
PY
```

---

## 高频复用结论 Top 10

跨主题提炼出来最值得记住的 10 条（完整论证见对应文件）。

| # | 结论 | 出处 |
|---|---|---|
| 1 | **Windows 上 cmake / clang-format 不在 PATH，必须写死 VS Build Tools 绝对路径**，并且禁止用 `find`/`where` 去"搜索"——搜出来的往往不是 Build Tools 自带的那份，会引入版本错配 | 01 |
| 2 | **MINGW Bash 里 `CMAKE="..." && "$CMAKE"` 这种变量模式会展开成空字符串**，必须直接写完整路径。这是被坑过之后写进 CLAUDE.local.md 的硬约束 | 01 |
| 3 | **MSVC 的宿主编译期 flag 不能直接传给 `nvcc`**。`/utf-8`、`/W4 /WX` 被无差别下发给 `.cu` 编译会报"参数非法"；必须用 `$<$<COMPILE_LANGUAGE:CXX>:...>` 加语言限定，且 `--compiler-options` 的转义在 CMake 里要格外小心 | 01 |
| 4 | **OpenGL `imageLoad`/`imageStore` 必须配合 `glTexStorage2D`（immutable storage）**，否则纹理不可用作 image unit | 02 |
| 5 | **Vulkan 主帧命令录制中，descriptor pool 的 Reset 必须移出 Build/Dispatch 内部**；需要额外同步时追加零 cmd 的 `vkQueueSubmit` 信号化 fence | 03 |
| 6 | **CUDA/GL/Vulkan 三后端求解语义必须逐项对齐**——曾经任何一处不一致（位置积分重复、密度除法、边界力量纲）都会让 benchmark 数据失去可比性。这类偏差能藏四个月，是因为正确性门禁对它**结构性免疫**（基准流体没有刚体，边界力恒为零） | 04 |
| 7 | **架构重构先收敛职责、再改功能**：EditorLayer 先拆成 6 个控制器，之后的新功能才有地方落。反过来做会返工 | 05 |
| 8 | **网络同步刻意不做预测/回滚**：局域网双玩家演示规模下，快照插值的延迟是可接受的，而预测回滚的复杂度会把整个项目拖垮 | 06 |
| 9 | **性能结论必须来自实测**：早期"玩着卡"最终定位到的是 glfw 的 `WM_MOUSEMOVE` 内核合成开销，而不是渲染管线本身 | 07 |
| 10 | **长任务必须落盘沉淀**：上下文一压缩，前面的决策就丢了。所以有了 ADR、MEMORY、`/checkpoint` 这套机制 | 09 |

---

## 时间线速览

基于 git log（632 个提交，2026-02-21 → 2026-10-30）与对话历史交叉还原。
"对话量"指的是该月用户输入条数，能反映当时的折腾强度。

| 阶段 | 时间 | 主线工作 | 对话量 |
|---|---|---|---:|
| **打地基** | 2026-02 | 渲染基础、ImGui 视口、Scene/ECS、纹理材质、音频与视频流、GPU 草地、地形、首批性能优化 | 129 |
| **功能爆发 + Vulkan 开拔** | 2026-03 | 功能补齐最密集的一个月；物理换 Bullet3；Vulkan 后端从窗口层一路推到 Framebuffer/状态缓存 | **1417** |
| **流体攻坚** | 2026-04 | PCISPH 稳定化、边界力、fluid composite 深度/法线重建、粒子生命周期、自适应网格 | 304 |
| **Vulkan 收尾 + 中文乱码** | 2026-05 | Vulkan 主路径接通、IBL cubemap、descriptor 泄漏修复、i18n 乱码、spirv-cross CRT 不匹配 | 218 |
| **空档期** | 2026-06 | 开发极少，对话量仅 35 条 | 35 |
| **论文与基准** | 2026-07 | 三后端 benchmark 框架、语义对齐、正式结果出图、论文方法与公式图 | 280 |
| **基准战役 + Vulkan 优化** | 2026-08 | 温控凉机脚本、断点续跑、Vulkan SPH descriptor 优化、流体闪烁事故复盘 | 130 |
| **联机与实验特性** | 2026-09 | 无头 Server、asio TCP、快照同步与插值、PCISPH compute shader、流体 composite 一串修复 | 10 |
| **收尾归档** | 2026-10 | CUDA 解耦、Remotion 视频工程、Server 选型文档、AGENTS/CLAUDE 与现状同步 | 20 |

> 2026-03 与 2026-06 的巨大落差值得注意：3 月是功能推进最猛的时期（几乎每天多轮），
> 6 月基本停滞。这两个月份的样本量差异会直接影响对应主题文档的细致程度。

---

## 数据来源与统计

两套历史的原始位置（详细格式解析见 [00-历史来源与提取方法.md](00-历史来源与提取方法.md)）：

```text
Claude Code:  ~/.claude/history.jsonl
              ~/.claude/projects/C--Dev-Workspace-C---Graduation-Project/*.jsonl
              ~/.claude/transcripts/ses_*.jsonl
Codex:        ~/.codex/sessions/**/rollout-*.jsonl
              ~/.codex/archived_sessions/rollout-*.jsonl
```

提取后的规范化语料：

| 指标 | 数值 |
|---|---|
| 记录总数 | **15 681** 条 |
| 覆盖时间 | 2026-02-26 → 2026-10-06（78 个有输入的日子） |
| 用户输入 | 2 543 条 |
| Claude Code | 4 157 条 / 404 个会话（history 1311、子代理工具调用 2197、子任务描述 628、主会话 21） |
| Codex | 11 524 条 / 86 个 rollout（原始体积约 **519 MB**） |
| 主题分片 | 9 个主题 / 16 个分片 / 约 4.1 MB |

用户输入按月分布：

```text
2026-02  129    2026-05  218    2026-08  130
2026-03 1417    2026-06   35    2026-09   10
2026-04  304    2026-07  280    2026-10   20
```

---

## 如何重新生成语料

语料不入库（`.tmp/` 已被 `.gitignore` 忽略），换机器需要重新生成：

```bash
# 1) 从两套历史里提取并规范化（约 10-20 秒）
uv run python scripts/ai-history/extract_ai_history.py

# 2) 按 9 个主题切片，生成可深读的分片
uv run python scripts/ai-history/chunk_topics.py
```

输出到 `.tmp/ai-history-corpus/`。换路径时：

```bash
uv run python scripts/ai-history/extract_ai_history.py --project "D:/path/to/repo" --home "C:/Users/other"
```

⚠️ 前提：本机确实还留着上述历史目录。如果历史已丢失，本文档集就是**唯一的幸存记录**。

---

## 免责与体例约定

- **语料来自本机历史文件**，个别时间戳是导出/回放时刻而非原始发言时刻，存在偏移。
- **凡是推测都标注「（推测）」**，没有标注的都应当能在语料或仓库文件里找到依据。
- **区分「事故记录」与「既有信念」**：本文档集优先收录**有事故现场可查**的结论
  （某次真报了什么错、怎么改的）。有些在项目记忆/规则文件里流传的说法，
  回查语料却是**零命中**——这类会在对应篇目里明确降级标注，不当作已证实的决策。
  已发现的一例：`u8"中文"` 在 C++20 是 `char8_t[]` 这一条，
  在 15681 条语料与源码里 `char8_t` / `u8"` / C2001 / C4819 均为 **0 命中**，
  属于仓库文档自己的主张，因此未列入上面的 Top 10。
- **保留乱码原样**：早期 Windows 控制台以 GBK 写入的日志，在 UTF-8 语料里呈现为 `鐢熸垚瀹屾垯` 这类乱码，正文中保留并标注，不做"通顺化"改写。
- **保留失败与返工**：走错的路、被推翻的结论、回滚的优化，一律记录。只写成功经验的复盘没有价值。
- **引证 ID 格式**：`来源/会话前8位/序号`（如 `codex/019cc166/2540`），回查方法见 00 篇 §6。
