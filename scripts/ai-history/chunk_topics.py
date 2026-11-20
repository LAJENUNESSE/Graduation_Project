#!/usr/bin/env python3
"""把 AI 历史语料按主题切成可深读的分片。

前置：先运行 `extract_ai_history.py` 生成 `.tmp/ai-history-corpus/messages.jsonl`。

每个主题输出一份 Markdown：命中消息 + 同会话上下文（前后若干条），
并按时间排序，附带稳定的引证 ID（`<来源>/<会话前 8 位>/<序号>`），
方便撰写文档时标注出处、事后回查原文。

用法
----
    uv run python scripts/ai-history/chunk_topics.py
    uv run python scripts/ai-history/chunk_topics.py --corpus .tmp/ai-history-corpus
"""

from __future__ import annotations

import argparse
import json
import re
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Topic:
    """一个主题：slug、中文标题、关键词正则、是否包含工具调用。"""

    slug: str
    title: str
    pattern: str
    include_tools: bool = False
    max_chars: int = 220_000
    assistant_limit: int = 1200
    user_limit: int = 700


TOPICS: list[Topic] = [
    Topic(
        slug="01-build-toolchain",
        title="构建、依赖与工具链",
        pattern=(
            r"cmake|vcpkg|MSVC|Visual Studio|BuildTools|ninja|preset|submodule|"
            r"clang-format|编译|构建|链接|LNK\d|C20\d\d|C1060|C1083|include路径|"
            r"github actions|workflow|CI\b|installer|打包|报错|无法打开|找不到"
        ),
        max_chars=260_000,
    ),
    Topic(
        slug="02-renderer-opengl",
        title="渲染器与 OpenGL 后端",
        pattern=(
            r"shader|GLSL|着色器|framebuffer|FBO|MSAA|shadow|阴影|PBR|\bIBL\b|"
            r"irradiance|prefilter|BRDF|texture|纹理|glTexStorage|imageLoad|imageStore|"
            r"RenderPass|后处理|postprocess|bloom|tonemap|gizmo|viewport|camera|相机|"
            r"粒子|particle|grass|草地|terrain|地形|skybox"
        ),
        max_chars=240_000,
    ),
    Topic(
        slug="03-vulkan-migration",
        title="Vulkan 后端迁移",
        pattern=(
            r"[Vv]ulkan|vkCmd|Vk[A-Z]\w+|descriptor|spirv|spirv-cross|VMA\b|swapchain|"
            r"rendering layer|validation layer|VK_ERROR|pipeline layout|render pass 兼容|"
            r"--vulkan|vs2022-vulkan"
        ),
        max_chars=240_000,
    ),
    Topic(
        slug="04-cuda-fluid-sph",
        title="CUDA sidecar 与流体/SPH",
        pattern=(
            r"CUDA|cuda|nvcc|cu[A-Z]\w+|SPH|PCISPH|PBF|流体|fluid|粒子|particle|"
            r"核函数|poly6|spiky|viscosity|密度|density|neighbor|邻居|"
            r"OPTIX|OptiX|光线追踪|rachit|benchmark 一致|三后端|中毒|poison"
        ),
        max_chars=260_000,
    ),
    Topic(
        slug="05-scene-editor",
        title="场景 / ECS / 编辑器架构",
        pattern=(
            r"\bECS\b|entt|Entity|组件|component|反射|reflection|ENGINE_COMPONENT|"
            r"序列化|serial|\.scene|yaml|Undo|撤销|命令模式|Panel|面板|Dockspace|ImGui|"
            r"EditorLayer|Controller|架构|重构|façade|facade|解耦|职责"
        ),
        max_chars=240_000,
    ),
    Topic(
        slug="06-network-server",
        title="网络同步与无头服务器",
        pattern=(
            r"网络|联机|TCP|UDP|socket|协议|protocol|snapshot|快照|插值|interpolat|"
            r"Server\b|服务器|客户端|client|延迟|latency|tick|60Hz|同步|权威"
        ),
        max_chars=200_000,
    ),
    Topic(
        slug="07-performance-benchmark",
        title="性能剖析与 Benchmark",
        pattern=(
            r"卡顿|掉帧|frame time|帧率|\bFPS\b|性能|perf|profiling|VTune|Nsight|RenderDoc|"
            r"优化|耗时|瓶颈|benchmark|基准|吞吐|吞吐量|speedup|加速比|内存占用|"
            r"stutter|GPU占用|CPU占用"
        ),
        max_chars=240_000,
    ),
    Topic(
        slug="08-docs-thesis",
        title="论文、教材与交付文档",
        pattern=(
            r"论文|thesis|LaTeX|latex|\.tex|查重|降重|摘要|abstract|图表|figure|"
            r"PPT|答辩|毕业设计|教材|书稿|章节|引用|参考文献|bib|"
            r"竞赛|参赛|演示|录制|README|文档"
        ),
        max_chars=220_000,
    ),
    Topic(
        slug="09-ai-workflow",
        title="AI 协作流程、Agent 工具与提示词工程",
        pattern=(
            r"提示词|prompt|Agent|agent|subagent|子代理|skill|MCP|claude|Claude|Codex|codex|"
            r"模型|model|token|上下文|compact|AGENTS\.md|CLAUDE\.md|记忆|memory|"
            r"工作流|workflow|插件|plugin|hook"
        ),
        max_chars=220_000,
    ),
]


def load_corpus(corpus: Path) -> list[dict]:
    path = corpus / "messages.jsonl"
    if not path.exists():
        raise SystemExit(f"找不到 {path}，请先运行 extract_ai_history.py")
    return [json.loads(line) for line in path.open(encoding="utf-8") if line.strip()]


def build_chunks(rows: list[dict], corpus: Path) -> dict[str, int]:
    """按主题导出分片，返回每个主题的命中数。"""
    out = corpus / "topics"
    out.mkdir(parents=True, exist_ok=True)

    # 同会话内按时间排好的索引，便于取上下文
    by_session: dict[tuple[str, str], list[dict]] = defaultdict(list)
    for row in rows:
        by_session[(row["source"], row["session"])].append(row)
    for group in by_session.values():
        group.sort(key=lambda r: r["timestamp"])
    position = {
        (row["source"], row["session"], id(row)): idx
        for key, group in by_session.items()
        for idx, row in enumerate(group)
    }

    hits: dict[str, int] = {}
    for topic in TOPICS:
        regex = re.compile(topic.pattern, re.IGNORECASE)
        picked: list[tuple[str, str, dict, str]] = []
        seen_text: set[str] = set()
        for row in rows:
            if row["role"] == "tool" and not topic.include_tools:
                continue
            if not regex.search(row["text"]):
                continue
            # Codex 会把同一段话重复写进 event_msg / compacted，按正文前缀去重
            fingerprint = row["text"][:160]
            if fingerprint in seen_text:
                continue
            seen_text.add(fingerprint)

            key = (row["source"], row["session"])
            group = by_session[key]
            idx = position[(row["source"], row["session"], id(row))]
            cid = f"{row['source']}/{row['session'][:8]}/{idx:04d}"

            # 只补一条最短的必要上下文：assistant 命中时补上它回应的用户输入
            context = ""
            if row["role"] == "assistant":
                for prev in reversed(group[max(0, idx - 3) : idx]):
                    if prev["role"] == "user":
                        context = (
                            f"> **用户当时说：** "
                            f"{prev['text'][:topic.user_limit].replace(chr(10), ' ')}…\n\n"
                        )
                        break

            limit = topic.assistant_limit if row["role"] == "assistant" else topic.user_limit
            body_text = row["text"][:limit]
            if len(row["text"]) > limit:
                body_text += "…"
            picked.append(
                (row["timestamp"], cid, row, context + f"**{row['role']}：** {body_text}")
            )

        picked.sort(key=lambda item: item[0])
        header = (
            f"# {topic.title}\n\n"
            f"> 主题 `{topic.slug}`，命中 {len(picked)} 条。"
            f"由 `scripts/ai-history/chunk_topics.py` 从 AI 历史语料中按关键词抽取，"
            f"每条带同会话上下文。引证 ID 格式：`来源/会话前8位/序号`。\n\n"
        )

        # 超过单文件上限时分卷，保证全部命中都能被读到（早期版本会直接截断丢时间线尾部）
        parts: list[tuple[str, list[str], int]] = []
        current: list[str] = []
        size = len(header)
        for ts, cid, row, body in picked:
            block = f"## `{cid}` · {ts} · {row['source']} {row['role']}\n\n{body}\n\n"
            if current and size + len(block) > topic.max_chars:
                parts.append((current, size))
                current, size = [], len(header)
            current.append(block)
            size += len(block)
        if current:
            parts.append((current, size))

        for index, (blocks, part_size) in enumerate(parts, start=1):
            if len(parts) == 1:
                name = f"{topic.slug}.md"
                note = ""
            else:
                name = f"{topic.slug}-part{index}.md"
                note = f"> 分卷 {index}/{len(parts)}（单卷约 {topic.max_chars // 1000}k 字符上限）。\n\n"
            (out / name).write_text(header + note + "\n".join(blocks), encoding="utf-8")
            print(
                f"[ok] {name:38s} {len(blocks):5d} 条，{part_size/1024:7.1f} KB"
            )
        hits[topic.slug] = len(picked)
    return hits


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--corpus", default=".tmp/ai-history-corpus")
    args = parser.parse_args()
    corpus = Path(args.corpus)
    rows = load_corpus(corpus)
    print(f"[ok] 载入 {len(rows)} 条记录")
    build_chunks(rows, corpus)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
