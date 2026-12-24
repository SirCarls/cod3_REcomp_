"""Portable workspace and mod path helpers following docs/PORTABLE.md rules.

Never writes outside explicit workspace/mod/game folders, rejects path traversal and
escaping symlinks, and resolves everything relative to the repository/workspace roots.
"""
from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path
from typing import Iterable, Optional


class PathSafetyError(ValueError):
    """Raised when a relative path escapes its sandbox or contains unsafe components."""


def find_repo_root(start: Optional[Path] = None) -> Path:
    """Walk upward from `start` (or this file) to locate the project root."""
    cur = (start or Path(__file__)).resolve()
    if cur.is_file():
        cur = cur.parent
    for candidate in (cur, *cur.parents):
        if (candidate / "tools" / "cod_convert" / "kapf.py").is_file() and (
            candidate / "COD_3_WAW_Setup-tool"
        ).is_dir():
            return candidate
    return Path(__file__).resolve().parents[2]


def safe_relpath(rel: str | Path) -> Path:
    """Validate and normalize a relative asset/mod path against traversal."""
    raw = str(rel).replace("\\", "/").strip()
    if not raw:
        raise PathSafetyError("empty relative path")
    if "\x00" in raw:
        raise PathSafetyError("NUL byte in path")
    if raw.startswith("/") or (len(raw) >= 2 and raw[1] == ":"):
        raise PathSafetyError(f"absolute or drive-qualified path rejected: {rel!r}")
    parts: list[str] = []
    for part in raw.split("/"):
        if part in ("", "."):
            continue
        if part == "..":
            raise PathSafetyError(f"parent directory traversal rejected: {rel!r}")
        if part.endswith(":") or any(ord(c) < 32 for c in part):
            raise PathSafetyError(f"unsafe path component rejected: {part!r}")
        parts.append(part)
    if not parts:
        raise PathSafetyError(f"empty normalized path from {rel!r}")
    return Path(*parts)


def resolve_under(base_dir: Path, rel: str | Path) -> Path:
    """Resolve `rel` safely inside `base_dir`, blocking symlinks that escape `base_dir`."""
    base_real = base_dir.resolve()
    clean = safe_relpath(rel)
    target = (base_real / clean).resolve()
    try:
        target.relative_to(base_real)
    except ValueError as exc:
        raise PathSafetyError(f"path escapes base folder {base_real}: {rel!r}") from exc
    # Also ensure no existing intermediate symlink points outside base_real.
    probe = base_real
    for part in clean.parts:
        probe = probe / part
        if probe.is_symlink():
            link_target = probe.resolve()
            try:
                link_target.relative_to(base_real)
            except ValueError as exc:
                raise PathSafetyError(f"symlink escapes base folder {base_real}: {probe}") from exc
    return target


def is_clean_asset_name(name: str) -> bool:
    """Check cross-platform printable asset identifier safety."""
    if not name or len(name) > 128:
        return False
    allowed = set("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-/:$")
    return all(ch in allowed for ch in name)


def unique_case_folded(names: Iterable[str]) -> list[str]:
    """Return case-insensitive duplicate pairs so Windows + Linux builds behave identically."""
    seen: dict[str, str] = {}
    dups: list[str] = []
    for item in names:
        key = item.lower()
        if key in seen and seen[key] != item:
            dups.append(f"{seen[key]!r} conflicts with {item!r} on case-insensitive filesystems")
        else:
            seen[key] = item
    return dups


@dataclass(frozen=True)
class ModWorkspacePaths:
    """Portable directory layout for a CoD3 Mod Tools workspace.

    By default keeps mod sources, GDTs, intermediate build outputs, and compiled addons inside
    `work/cod3_modtools/` (or a user-selected directory), leaving stock files untouched.
    """

    repo_root: Path
    workspace_root: Path
    game_dir: Optional[Path] = None

    @classmethod
    def default(cls, repo_root: Optional[Path] = None, game_dir: Optional[Path] = None) -> "ModWorkspacePaths":
        root = find_repo_root(repo_root)
        env_ws = os.environ.get("COD3_MODTOOLS_HOME")
        ws = Path(env_ws).resolve() if env_ws else (root / "work" / "cod3_modtools")
        return cls(repo_root=root, workspace_root=ws, game_dir=game_dir.resolve() if game_dir else None)

    @property
    def mods_root(self) -> Path:
        return self.workspace_root / "mods"

    @property
    def cache_root(self) -> Path:
        return self.workspace_root / "cache"

    @property
    def build_root(self) -> Path:
        return self.workspace_root / "build"

    @property
    def radiant_vk_binary(self) -> Path:
        exe = "radiant_vk.exe" if os.name == "nt" else "radiant_vk"
        return self.build_root / "radiant_vk" / exe

    def mod_dir(self, mod_id: str) -> Path:
        return resolve_under(self.mods_root, mod_id)

    def ensure_dirs(self) -> None:
        self.mods_root.mkdir(parents=True, exist_ok=True)
        self.cache_root.mkdir(parents=True, exist_ok=True)
        self.build_root.mkdir(parents=True, exist_ok=True)

    @property
    def userdata_addons_dir(self) -> Optional[Path]:
        if not self.game_dir:
            return None
        return self.game_dir / "userdata" / "addons"

    @property
    def userdata_textures_dir(self) -> Optional[Path]:
        if not self.game_dir:
            return None
        return self.game_dir / "userdata" / "user_textures"

    def to_rel_workspace(self, path: Path) -> str:
        resolved = path.resolve()
        try:
            return str(resolved.relative_to(self.workspace_root.resolve())).replace("\\", "/")
        except ValueError:
            return str(resolved)
