"""Read-only bridge to existing repository binary modules (kapf, apkf, xtex, nslb).

Loads those tools by file path via `importlib` so we never alter existing modules or
pollute callers' import paths.
"""
from __future__ import annotations

import importlib.util
import sys
from functools import lru_cache
from pathlib import Path
from types import ModuleType
from typing import Optional

from .paths import find_repo_root


def _load_file_module(mod_name: str, file_path: Path) -> ModuleType:
    if not file_path.is_file():
        raise FileNotFoundError(f"missing repository converter module: {file_path}")
    parent_dir = str(file_path.parent)
    added = False
    if parent_dir not in sys.path:
        sys.path.insert(0, parent_dir)
        added = True
    try:
        spec = importlib.util.spec_from_file_location(mod_name, str(file_path))
        if spec is None or spec.loader is None:
            raise ImportError(f"unable to load spec for {file_path}")
        module = importlib.util.module_from_spec(spec)
        sys.modules[mod_name] = module
        spec.loader.exec_module(module)
        return module
    finally:
        if added and parent_dir in sys.path:
            # Keep sys.path clean after import except if kapf/apkf lazily imports kapf later.
            pass


@lru_cache(maxsize=1)
def load_kapf(repo_root: Optional[Path] = None) -> ModuleType:
    root = find_repo_root(repo_root)
    return _load_file_module("kapf", root / "tools" / "cod_convert" / "kapf.py")


@lru_cache(maxsize=1)
def load_apkf(repo_root: Optional[Path] = None) -> ModuleType:
    load_kapf(repo_root)
    root = find_repo_root(repo_root)
    return _load_file_module("apkf", root / "tools" / "cod_convert" / "apkf.py")


@lru_cache(maxsize=1)
def load_xtex(repo_root: Optional[Path] = None) -> ModuleType:
    load_apkf(repo_root)
    root = find_repo_root(repo_root)
    return _load_file_module("xtex", root / "tools" / "cod_convert" / "xtex.py")


@lru_cache(maxsize=1)
def load_nslb(repo_root: Optional[Path] = None) -> ModuleType:
    root = find_repo_root(repo_root)
    return _load_file_module("nslb", root / "tools" / "x360_family" / "nslb.py")


def cod3_name_hash(name: str) -> int:
    """CoD3 DJB-33 lowercase latin-1 name hash (matches apkf.name_hash and NameHash_Init)."""
    h = 0
    for b in name.lower().encode("latin-1", errors="replace"):
        h = (h * 33 + b) & 0xFFFFFFFF
    return h


def cod3_fourcc(tag: str) -> int:
    """Pack a 4-byte ASCII tag like 'MESH', 'MAT ', 'TEX ' as big-endian uint32."""
    raw = tag.encode("ascii")
    if len(raw) != 4:
        raise ValueError(f"fourcc must be 4 bytes, got {tag!r}")
    return (raw[0] << 24) | (raw[1] << 16) | (raw[2] << 8) | raw[3]
