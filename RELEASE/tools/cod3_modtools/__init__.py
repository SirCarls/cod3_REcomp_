"""Call of Duty 3 Mod Tools suite (Launcher, CoD3 Radiant, CoD3 APE, Asset Compilers, Linker).

Standalone, portable, and non-invasive: imports existing repository converters read-only
without altering any setup-tool, decomp, or runtime source files.
"""
from __future__ import annotations

TOOL_NAME = "CoD3 Mod Tools"
TOOL_VERSION = "0.1.0"
COD3_TITLE_ID = 0x415607E1

SUPPORTED_PLATFORMS = ("linux", "windows")
MAX_SPLIT_SCREEN_PLAYERS = 4
SUPPORTED_MP_GAMETYPES = ("dm", "tdm", "dom", "ctf", "hq", "war", "scf")
