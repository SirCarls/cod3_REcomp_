"""CoD3 Mod Script (.c3s) sandboxed AST compiler, validator, and portable IR emitter.

Since retail CoD3 SP scripts are compiled PowerPC DLLs and MP modes are baked into the
executable, `.c3s` gives CoD3 modders a clean, deterministic, FPS-independent, 4-player
split-screen-aware scripting language that compiles to validated `.c3sir` JSON bytecode
executed by `cod3_mod_script` in the recomp runtime.
"""
from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List


ALLOWED_HOOKS = ("level_init", "player_spawn", "trigger", "weapon_fire", "tick", "round_end")
ALLOWED_BUILTINS = {
    "hud_print",
    "set_cvar",
    "get_cvar",
    "set_level_cvar",
    "give_weapon",
    "play_sound",
    "teleport_player",
    "launch_player",
    "damage_player",
    "set_player_health",
    "spawn_entity",
    "log",
}


class ScriptCompileError(ValueError):
    """Raised on syntax errors or disallowed builtins in `.c3s` mod scripts."""


@dataclass
class CompiledScriptHook:
    event: str
    params: List[str]
    statements: List[Dict[str, Any]] = field(default_factory=list)


def _strip_comments(src: str) -> str:
    out_lines: List[str] = []
    for line in src.splitlines():
        in_str = False
        esc = False
        cut = len(line)
        for i, ch in enumerate(line):
            if esc:
                esc = False
                continue
            if ch == "\\" and in_str:
                esc = True
                continue
            if ch == '"':
                in_str = not in_str
                continue
            if not in_str and line[i:i + 2] == "//":
                cut = i
                break
        out_lines.append(line[:cut])
    return "\n".join(out_lines)


def _parse_args(raw: str) -> List[Any]:
    args: List[Any] = []
    cur: List[str] = []
    in_str = False
    esc = False
    for ch in raw:
        if esc:
            cur.append(ch)
            esc = False
        elif ch == "\\" and in_str:
            esc = True
            cur.append(ch)
        elif ch == '"':
            in_str = not in_str
            cur.append(ch)
        elif ch == "," and not in_str:
            tok = "".join(cur).strip()
            if tok:
                args.append(_eval_atom(tok))
            cur = []
        else:
            cur.append(ch)
    last = "".join(cur).strip()
    if last:
        args.append(_eval_atom(last))
    return args


def _eval_atom(tok: str) -> Any:
    if tok.startswith('"') and tok.endswith('"') and len(tok) >= 2:
        return {"lit": tok[1:-1]}
    if re.fullmatch(r"-?\d+", tok):
        return {"lit": int(tok)}
    if re.fullmatch(r"-?\d+\.\d+", tok):
        return {"lit": float(tok)}
    if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", tok):
        return {"var": tok}
    raise ScriptCompileError(f"unsupported expression token: {tok!r}")


def _parse_block(body: str) -> List[Dict[str, Any]]:
    stmts: List[Dict[str, Any]] = []
    i = 0
    n = len(body)
    while i < n:
        while i < n and body[i].isspace():
            i += 1
        if i >= n:
            break
        if body[i:].startswith("if"):
            m = re.match(r"if\s*\(([^)]+)\)\s*\{", body[i:])
            if not m:
                raise ScriptCompileError("malformed `if (...) { ... }` block")
            cond_raw = m.group(1).strip()
            cm = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*)\s*(==|!=|<|>|<=|>=)\s*(.+)", cond_raw)
            if not cm:
                raise ScriptCompileError(f"unsupported `if` condition: {cond_raw!r}")
            block_start = i + m.end()
            depth = 1
            j = block_start
            while j < n and depth > 0:
                if body[j] == "{":
                    depth += 1
                elif body[j] == "}":
                    depth -= 1
                j += 1
            if depth != 0:
                raise ScriptCompileError("unclosed `if` block")
            inner = _parse_block(body[block_start:j - 1])
            stmts.append({
                "op": "if",
                "lhs": {"var": cm.group(1)},
                "cmp": cm.group(2),
                "rhs": _eval_atom(cm.group(3).strip()),
                "body": inner,
            })
            i = j
            continue

        semi = body.find(";", i)
        if semi < 0:
            raise ScriptCompileError(f"missing semicolon near: {body[i:i + 40]!r}")
        stmt = body[i:semi].strip()
        call_m = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*)\s*\((.*)\)", stmt, re.DOTALL)
        if not call_m:
            raise ScriptCompileError(f"invalid statement syntax: {stmt!r}")
        fn = call_m.group(1)
        if fn not in ALLOWED_BUILTINS:
            raise ScriptCompileError(f"disallowed or unknown script builtin: {fn!r}")
        stmts.append({"op": "call", "fn": fn, "args": _parse_args(call_m.group(2))})
        i = semi + 1
    return stmts


def compile_c3s(source: str, script_name: str = "mod_script") -> Dict[str, Any]:
    """Parse and compile `.c3s` text into validated `.c3sir` JSON IR."""
    clean = _strip_comments(source)
    hooks: List[CompiledScriptHook] = []
    pos = 0
    n = len(clean)
    header_re = re.compile(r"on\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(([^)]*)\)\s*\{")
    while pos < n:
        while pos < n and clean[pos].isspace():
            pos += 1
        if pos >= n:
            break
        m = header_re.match(clean, pos)
        if not m:
            raise ScriptCompileError(f"expected `on <event>(...) {{` near: {clean[pos:pos + 40]!r}")
        ev = m.group(1)
        if ev not in ALLOWED_HOOKS:
            raise ScriptCompileError(f"unknown event hook {ev!r}; expected one of {ALLOWED_HOOKS}")
        params = [p.strip() for p in m.group(2).split(",") if p.strip()]
        depth = 1
        j = m.end()
        while j < n and depth > 0:
            if clean[j] == "{":
                depth += 1
            elif clean[j] == "}":
                depth -= 1
            j += 1
        if depth != 0:
            raise ScriptCompileError(f"unclosed block for hook {ev!r}")
        stmts = _parse_block(clean[m.end():j - 1])
        hooks.append(CompiledScriptHook(event=ev, params=params, statements=stmts))
        pos = j

    return {
        "format": "cod3_c3sir_v1",
        "name": script_name,
        "fixed_step_hz": 60,
        "max_players": 4,
        "hooks": [
            {"event": h.event, "params": h.params, "body": h.statements}
            for h in hooks
        ],
    }


def compile_c3s_file(src_path: Path, out_path: Optional[Path] = None) -> Dict[str, Any]:
    ir = compile_c3s(src_path.read_text(encoding="utf-8"), script_name=src_path.stem)
    if out_path is not None:
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(json.dumps(ir, indent=2) + "\n", encoding="utf-8")
    return ir
