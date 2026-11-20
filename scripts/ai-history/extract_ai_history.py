#!/usr/bin/env python3
"""把本机的 Claude Code / Codex 对话历史规范化成可读语料。

用途
----
供 `docs/ai-dev-history/` 的人工/Agent 阅读与追溯使用。脚本只读本机历史
目录，把结果写到输出目录（默认 `.tmp/ai-history-corpus/`，已被 .gitignore 忽略）。

数据源
------
Claude Code
  1. ``~/.claude/history.jsonl``
     用户输入索引，含 ``project`` 字段，覆盖整个项目周期。
  2. ``~/.claude/projects/<slug>/<session>.jsonl``
     可恢复的主会话（user / assistant 文本）。
  3. ``~/.claude/transcripts/ses_*.jsonl``
     Task 子代理 sidechain 记录（tool_use / tool_result，无 assistant 文本）。

Codex
  ``~/.codex/sessions/**/rollout-*.jsonl`` 与 ``~/.codex/archived_sessions/``
  只保留 ``session_meta.cwd`` 等于本项目根目录的 rollout。

用法
----
    uv run python scripts/ai-history/extract_ai_history.py
    uv run python scripts/ai-history/extract_ai_history.py --project "C:/path/to/repo"
"""

from __future__ import annotations

import argparse
import json
import os
import re
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from datetime import datetime, timezone
from pathlib import Path

# ---------------------------------------------------------------- 常量与阈值

DEFAULT_PROJECT = r"C:\Dev\Workspace\C++\Graduation_Project"

# 单条消息保留的最大字符数；超出部分截断并标记。
ASSISTANT_LIMIT = 6000
USER_LIMIT = 6000
TOOL_INPUT_LIMIT = 400
TOOL_OUTPUT_LIMIT = 300

# Codex 中这些 payload 类型是上下文回放/计费噪声，直接丢弃。
CODEX_SKIP_EVENT = {
    "token_count",
    "context_compacted",
    "thread_settings_applied",
    "task_started",
    "task_complete",
    "turn_aborted",
    "thread_rolled_back",
    "patch_apply_end",
    "exec_command_end",
    "web_search_end",
    "mcp_tool_call_end",
}

# Claude Code 的附件类记录（skill 列表、环境快照等）不含对话内容。
CLAUDE_SKIP_ATTACHMENT = {
    "skill_listing",
    "environment",
    "file-history-snapshot",
    "last-prompt",
    "atis-latch",
    "cost-state",
}

# 需要剥离的系统注入样式文本（来自斜杠命令、系统提醒等）。
CLAUDE_NOISE_PATTERNS = [
    re.compile(r"<local-command-caveat>.*?</local-command-caveat>", re.S),
    re.compile(r"<local-command-stdout>.*?</local-command-stdout>", re.S),
    re.compile(r"<command-name>.*?</command-name>", re.S),
    re.compile(r"<command-message>.*?</command-message>", re.S),
    re.compile(r"<command-args>.*?</command-args>", re.S),
    re.compile(r"<system-reminder>.*?</system-reminder>", re.S),
    re.compile(r"<user-prompt-submit-hook>.*?</user-prompt-submit-hook>", re.S),
]


@dataclass
class Message:
    """规范化后的一条对话记录。"""

    source: str  # claude-code | codex
    channel: str  # 具体来源：history / session / transcript / rollout
    session: str
    timestamp: str
    role: str  # user | assistant | tool
    text: str
    tool_name: str = ""
    meta: dict = field(default_factory=dict)

    @property
    def date(self) -> str:
        return self.timestamp[:10] or "unknown"

    def sort_key(self):
        return (self.timestamp, self.source, self.session)


# ---------------------------------------------------------------- 工具函数


def clip(text: str, limit: int) -> str:
    """截断长文本并附加长度标记。"""
    text = text.strip()
    if len(text) <= limit:
        return text
    return text[:limit].rstrip() + f"\n…（已截断，原文 {len(text)} 字符）"


def strip_claude_noise(text: str) -> str:
    for pattern in CLAUDE_NOISE_PATTERNS:
        text = pattern.sub("", text)
    return text.strip()


def iter_jsonl(path: Path):
    """逐行解析 JSONL，坏行静默跳过（历史文件可能有半截写入）。"""
    try:
        handle = path.open("r", encoding="utf-8", errors="replace")
    except OSError:
        return
    with handle:
        for line in handle:
            line = line.strip()
            if not line:
                continue
            try:
                yield json.loads(line)
            except json.JSONDecodeError:
                continue


def ms_to_iso(value) -> str:
    try:
        return datetime.fromtimestamp(int(value) / 1000, tz=timezone.utc).isoformat()
    except (TypeError, ValueError, OSError):
        return ""


# ---------------------------------------------------------------- Claude Code


def load_claude_history(home: Path, project: str) -> list[Message]:
    """读取 `~/.claude/history.jsonl`：用户在项目里的输入索引。"""
    path = home / ".claude" / "history.jsonl"
    if not path.exists():
        return []
    wanted = project.replace("/", "\\")
    messages: list[Message] = []
    for record in iter_jsonl(path):
        raw_project = str(record.get("project") or "").replace("/", "\\")
        if raw_project.lower() != wanted.lower():
            continue
        text = strip_claude_noise(str(record.get("display") or ""))
        if not text or text.startswith("/"):
            # 斜杠命令本身不是需求描述，但保留会话骨架由 session 文件补齐。
            continue
        messages.append(
            Message(
                source="claude-code",
                channel="history",
                session=str(record.get("sessionId") or "unknown"),
                timestamp=ms_to_iso(record.get("timestamp")),
                role="user",
                text=clip(text, USER_LIMIT),
            )
        )
    return messages


def extract_claude_content(content) -> tuple[str, list[str], list[str]]:
    """拆解 Claude message.content，返回 (正文, 工具名列表, 工具输入摘要)。"""
    if isinstance(content, str):
        return content, [], []
    texts, tools, tool_brief = [], [], []
    for block in content or []:
        if not isinstance(block, dict):
            continue
        btype = block.get("type")
        if btype == "text":
            texts.append(str(block.get("text") or ""))
        elif btype == "tool_use":
            name = str(block.get("name") or "?")
            tools.append(name)
            tool_brief.append(f"{name}: {json.dumps(block.get('input') or {}, ensure_ascii=False)}")
        elif btype == "tool_result":
            inner = block.get("content")
            if isinstance(inner, str):
                tool_brief.append(f"result: {inner}")
    return "\n".join(t for t in texts if t), tools, tool_brief


def claude_project_slug(project: str) -> str:
    """复现 Claude Code 的目录名规则：非字母数字字符一律换成 '-'。

    例：``C:\\Dev\\Workspace\\C++\\Graduation_Project``
    → ``C--Dev-Workspace-C---Graduation-Project``
    """
    return re.sub(r"[^A-Za-z0-9]", "-", project)


def load_claude_sessions(home: Path, project: str) -> list[Message]:
    """读取 `~/.claude/projects/<slug>/*.jsonl` 主会话记录。"""
    root = home / ".claude" / "projects" / claude_project_slug(project)
    if not root.exists():
        # 兜底：按后缀模糊匹配，避免不同 Claude Code 版本的命名差异导致漏读
        candidates = [
            path
            for path in (home / ".claude" / "projects").glob("*Graduation-Project")
            if path.is_dir()
        ]
        if not candidates:
            return []
        root = max(candidates, key=lambda p: p.stat().st_mtime)
    messages: list[Message] = []
    for path in sorted(root.glob("*.jsonl")):
        for record in iter_jsonl(path):
            rtype = record.get("type")
            if rtype not in ("user", "assistant"):
                continue
            payload = record.get("message") or {}
            text, tools, tool_brief = extract_claude_content(payload.get("content"))
            text = strip_claude_noise(text)
            if not text and not tool_brief:
                continue
            if rtype == "user" and not text:
                continue  # 纯工具结果回报，不是用户发言
            messages.append(
                Message(
                    source="claude-code",
                    channel="session",
                    session=path.stem,
                    timestamp=str(record.get("timestamp") or ""),
                    role="user" if rtype == "user" else "assistant",
                    text=clip(text, USER_LIMIT if rtype == "user" else ASSISTANT_LIMIT),
                    tool_name=",".join(sorted(set(tools))),
                    meta={"tool_brief": [clip(t, TOOL_INPUT_LIMIT) for t in tool_brief[:6]]},
                )
            )
    return messages


def load_claude_transcripts(home: Path, project: str) -> list[Message]:
    """读取 `~/.claude/transcripts/ses_*.jsonl`（Task 子代理 sidechain）。

    这些文件没有 assistant 正文，只有 tool_use / tool_result；用于还原
    "当时读了哪些文件、跑了哪些命令、把什么任务派给了子代理"。
    只保留有信息量的工具调用，避免 read/grep 灌满语料。
    """
    root = home / ".claude" / "transcripts"
    if not root.exists():
        return []
    # 注意：Windows 路径在 JSON 里是双反斜杠转义，不能直接匹配带反斜杠的绝对路径，
    # 因此只用项目目录名做大小写不敏感的宽松匹配。
    needle = Path(project).name.lower()
    keep_tools = {"edit", "write", "apply_patch", "bash", "task", "run", "build"}
    messages: list[Message] = []
    for path in sorted(root.glob("ses_*.jsonl")):
        records = list(iter_jsonl(path))
        blob = "\n".join(
            str(r.get("content") or "") for r in records if r.get("type") == "user"
        )
        blob += json.dumps(
            [r.get("tool_input") for r in records if r.get("type") == "tool_use"],
            ensure_ascii=False,
        )
        blob += json.dumps(
            [r.get("tool_output") for r in records if r.get("type") == "tool_result"],
            ensure_ascii=False,
        )
        if needle not in blob.lower():
            continue
        for record in records:
            rtype = record.get("type")
            ts = str(record.get("timestamp") or "")
            if rtype == "user":
                text = strip_claude_noise(str(record.get("content") or ""))
                if not text:
                    continue
                messages.append(
                    Message(
                        source="claude-code",
                        channel="subagent-task",
                        session=path.stem,
                        timestamp=ts,
                        role="user",
                        text=clip(text, USER_LIMIT),
                    )
                )
            elif rtype == "tool_use":
                name = str(record.get("tool_name") or "?")
                if name.lower() not in keep_tools:
                    continue
                brief = json.dumps(record.get("tool_input") or {}, ensure_ascii=False)
                messages.append(
                    Message(
                        source="claude-code",
                        channel="transcript",
                        session=path.stem,
                        timestamp=ts,
                        role="tool",
                        text=clip(f"{name} {brief}", TOOL_INPUT_LIMIT),
                        tool_name=name,
                    )
                )
    return messages


# ---------------------------------------------------------------- Codex


def codex_project_files(home: Path, project: str) -> list[Path]:
    """筛出 cwd 等于本项目的 Codex rollout 文件。"""
    roots = [home / ".codex" / "sessions", home / ".codex" / "archived_sessions"]
    wanted = project.replace("/", "\\").lower()
    files: list[Path] = []
    for root in roots:
        if not root.exists():
            continue
        for path in root.rglob("rollout-*.jsonl"):
            try:
                with path.open("r", encoding="utf-8", errors="replace") as handle:
                    meta = json.loads(handle.readline() or "{}")
            except (OSError, json.JSONDecodeError):
                continue
            cwd = str((meta.get("payload") or {}).get("cwd") or "").replace("/", "\\").lower()
            if cwd == wanted:
                files.append(path)
    return sorted(files)


def load_codex_rollouts(home: Path, project: str) -> tuple[list[Message], dict[str, dict]]:
    """把 Codex rollout 规范化为消息流，并返回每个会话的元数据。"""
    messages: list[Message] = []
    sessions: dict[str, dict] = {}
    for path in codex_project_files(home, project):
        # 文件名形如 rollout-2026-07-19T18-23-26-<uuid>.jsonl，取末尾 uuid 作为会话 ID；
        # 直接用文件名会让"会话前 8 位"退化成 "2026-07-" 这种无区分度的日期前缀。
        match = re.search(r"([0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12})$", path.stem)
        session_id = match.group(1) if match else path.stem.replace("rollout-", "")
        meta: dict = {"file": str(path), "size_mb": round(path.stat().st_size / 1024 / 1024, 2)}
        for record in iter_jsonl(path):
            rtype = record.get("type")
            ts = str(record.get("timestamp") or "")
            payload = record.get("payload") or {}
            if rtype == "session_meta":
                meta.setdefault("cwd", payload.get("cwd"))
                meta.setdefault(
                    "originator", payload.get("originator") or payload.get("source") or "codex"
                )
                continue
            if rtype == "compacted":
                # 上下文压缩快照里保留了被裁掉的整段对话，是恢复"当时怎么想的"的主要来源
                meta["compactions"] = meta.get("compactions", 0) + 1
                for item in payload.get("replacement_history") or []:
                    if not isinstance(item, dict):
                        continue
                    role = str(item.get("role") or "")
                    if role not in ("user", "assistant"):
                        continue
                    text = "\n".join(
                        str(block.get("text") or "")
                        for block in item.get("content") or []
                        if isinstance(block, dict)
                    )
                    text = strip_claude_noise(text)
                    if not text:
                        continue
                    messages.append(
                        Message(
                            source="codex",
                            channel="compacted",
                            session=session_id,
                            timestamp=ts,
                            role=role,
                            text=clip(text, USER_LIMIT if role == "user" else ASSISTANT_LIMIT),
                        )
                    )
                continue
            if rtype == "event_msg":
                etype = str(payload.get("type") or "")
                if etype in CODEX_SKIP_EVENT:
                    continue
                if etype == "user_message":
                    text = strip_claude_noise(str(payload.get("message") or ""))
                    if text:
                        messages.append(
                            Message(
                                source="codex",
                                channel="rollout",
                                session=session_id,
                                timestamp=ts,
                                role="user",
                                text=clip(text, USER_LIMIT),
                            )
                        )
                elif etype == "agent_message":
                    text = str(payload.get("message") or "").strip()
                    if text:
                        messages.append(
                            Message(
                                source="codex",
                                channel="rollout",
                                session=session_id,
                                timestamp=ts,
                                role="assistant",
                                text=clip(text, ASSISTANT_LIMIT),
                            )
                        )
                continue
            if rtype != "response_item":
                continue
            ptype = str(payload.get("type") or "")
            if ptype == "message":
                role = str(payload.get("role") or "")
                if role not in ("user", "assistant"):
                    continue  # developer 提示词属于框架注入
                text = "\n".join(
                    str(item.get("text") or "")
                    for item in payload.get("content") or []
                    if isinstance(item, dict)
                )
                text = strip_claude_noise(text)
                if not text:
                    continue
                messages.append(
                    Message(
                        source="codex",
                        channel="rollout",
                        session=session_id,
                        timestamp=ts,
                        role=role,
                        text=clip(text, USER_LIMIT if role == "user" else ASSISTANT_LIMIT),
                    )
                )
            elif ptype in ("function_call", "custom_tool_call", "local_shell_call"):
                name = str(payload.get("name") or ptype)
                raw = payload.get("arguments") or payload.get("input") or payload.get("action") or ""
                brief = raw if isinstance(raw, str) else json.dumps(raw, ensure_ascii=False)
                messages.append(
                    Message(
                        source="codex",
                        channel="rollout",
                        session=session_id,
                        timestamp=ts,
                        role="tool",
                        text=clip(f"{name} {brief}", TOOL_INPUT_LIMIT),
                        tool_name=name,
                    )
                )
        sessions[session_id] = meta
    # Codex 的 rollout 会把同一条消息写进 event_msg、response_item 与 compacted，
    # 按 (session, role, text 前缀) 去重；但不同 channel 的补全内容不同，故文字不同则保留
    deduped: list[Message] = []
    seen: set[tuple] = set()
    for msg in messages:
        key = (msg.session, msg.role, msg.text[:200])
        if msg.role != "tool" and key in seen:
            continue
        seen.add(key)
        deduped.append(msg)
    return deduped, sessions


# ---------------------------------------------------------------- 输出


def write_corpus(messages: list[Message], sessions: dict[str, dict], out: Path) -> Counter:
    """写出语料：总清单、按天用户输入、按会话镜像。"""
    out.mkdir(parents=True, exist_ok=True)
    messages.sort(key=lambda m: m.sort_key())
    stats = Counter()

    # 1) 扁平全量 JSONL，方便后续脚本化检索
    with (out / "messages.jsonl").open("w", encoding="utf-8") as handle:
        for msg in messages:
            handle.write(json.dumps(msg.__dict__, ensure_ascii=False) + "\n")

    # 2) 用户输入按天聚合：定位"当时遇到了什么问题"
    by_day: dict[tuple[str, str], list[Message]] = defaultdict(list)
    for msg in messages:
        if msg.role == "user":
            by_day[(msg.date, msg.source)].append(msg)
    lines = ["# 用户输入时间线", "", "> 由 `scripts/ai-history/extract_ai_history.py` 生成。", ""]
    for (day, source), group in sorted(by_day.items()):
        lines.append(f"## {day}（{source}）")
        lines.append("")
        for msg in group:
            snippet = msg.text.replace("\n", " / ")
            lines.append(f"- `{msg.timestamp[11:19]}` [{msg.session[:8]}] {snippet}")
        lines.append("")
    (out / "user-timeline.md").write_text("\n".join(lines), encoding="utf-8")

    # 3) 每个会话一份镜像，便于按会话深读
    session_dir = out / "sessions"
    session_dir.mkdir(exist_ok=True)
    grouped: dict[tuple[str, str], list[Message]] = defaultdict(list)
    for msg in messages:
        grouped[(msg.source, msg.session)].append(msg)
    for (source, session), group in sorted(grouped.items()):
        head = [
            f"# {source} / {session}",
            "",
            f"- 记录数：{len(group)}",
            f"- 起止：{group[0].timestamp} → {group[-1].timestamp}",
        ]
        meta = sessions.get(session)
        if meta:
            head.append(f"- 源文件：`{meta.get('file')}`（{meta.get('size_mb')} MB）")
        head.append("")
        body = []
        for msg in group:
            if msg.role == "tool":
                body.append(f"  - 🛠 {msg.text.replace(chr(10), ' ')}")
                continue
            tag = "👤 USER" if msg.role == "user" else "🤖 ASSISTANT"
            body.append(f"### {tag} · {msg.timestamp}")
            body.append("")
            body.append(msg.text)
            body.append("")
        (session_dir / f"{source}__{session}.md").write_text(
            "\n".join(head + body), encoding="utf-8"
        )
        stats[source] += len(group)

    # 4) 清单：会话级别概览
    inv = ["# 会话清单", "", "| 来源 | 会话 | 起 | 止 | 条数 | 首个用户输入 |", "|---|---|---|---|---|---|"]
    for (source, session), group in sorted(grouped.items(), key=lambda kv: kv[1][0].timestamp):
        first_user = next((m.text for m in group if m.role == "user"), "")
        inv.append(
            f"| {source} | `{session[:16]}` | {group[0].timestamp[:16]} | {group[-1].timestamp[:16]} "
            f"| {len(group)} | {first_user.replace('|', '/')[:60]} |"
        )
    (out / "inventory.md").write_text("\n".join(inv), encoding="utf-8")
    return stats


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", default=DEFAULT_PROJECT, help="项目根目录绝对路径")
    parser.add_argument("--home", default=os.path.expanduser("~"), help="用户主目录")
    parser.add_argument("--out", default=".tmp/ai-history-corpus", help="语料输出目录")
    args = parser.parse_args()

    home = Path(args.home)
    project = os.path.normpath(args.project)
    out = Path(args.out)

    messages: list[Message] = []
    messages += load_claude_history(home, project)
    messages += load_claude_sessions(home, project)
    messages += load_claude_transcripts(home, project)
    codex_messages, codex_sessions = load_codex_rollouts(home, project)
    messages += codex_messages

    # transcripts 的 tool_result 体积大且信息密度低，已在上游丢弃；这里再保底限流
    messages = [m for m in messages if m.text.strip()]

    stats = write_corpus(messages, codex_sessions, out)
    print(f"[ok] 输出目录：{out.resolve()}")
    print(f"[ok] 记录总数：{len(messages)}")
    for key, value in stats.most_common():
        print(f"     {key:12s} {value:6d}")
    user_count = sum(1 for m in messages if m.role == "user")
    days = len({m.date for m in messages})
    print(f"[ok] 用户输入 {user_count} 条，覆盖 {days} 天")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
