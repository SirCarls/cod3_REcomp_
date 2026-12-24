"""Stock and Blank Map Catalog for creating standalone or base-map Forge variants.

Discovers existing SP levels and MP maps strictly read-only from extracted disc or built
game directories (`mp/`, `sp/`, `assets/mp/`, `assets/sp/`, `userdata/addons/`, DLC packs)
without embedding any retail files in the repository.
"""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional

from ..paths import safe_relpath


@dataclass(frozen=True)
class BaseMapSource:
    """Describes an available starting template, stock reference ID, or on-disk `.cod`."""

    map_id: str
    display_name: str
    mode: str             # "mp" or "sp"
    source_kind: str      # "blank", "game_cod", "custom_c3map", "reference_id"
    archive_path: Optional[Path] = None
    c3map_path: Optional[Path] = None
    description: str = ""


_STOCK_REFERENCE_MAPS: tuple[tuple[str, str, str], ...] = (
    ("mp_merv", "Merville Battery (MP Base)", "mp"),
    ("ederdam", "Eder Dam (MP Base)", "mp"),
    ("mp_fuel", "Fuel Plant MP (MP Base)", "mp"),
    ("mp_hosta", "Hosta (MP Base)", "mp"),
    ("forest", "Forest (MP Base)", "mp"),
    ("mpmaynne", "Mayenne MP (MP Base)", "mp"),
    ("poissons", "Les Ormes / Poissons (MP Base)", "mp"),
    ("rouen", "Rouen (MP Base)", "mp"),
    ("verdun", "Verdun (MP Base)", "mp"),
    ("blkbrn", "Saint-Lo / Blackburn (SP Base)", "sp"),
    ("chambois", "The Corridor of Death / Chambois (SP Base)", "sp"),
    ("crssrds", "The Crossroads (SP Base)", "sp"),
    ("falaise", "Falaise Road (SP Base)", "sp"),
    ("fuelplnt", "Fuel Plant (SP Base)", "sp"),
    ("mayenne", "Mayenne Bridge (SP Base)", "sp"),
    ("saint_lo", "Saint-Lo (SP Base)", "sp"),
)


class StockMapCatalog:
    """Discovers blank templates, curated stock IDs, and read-only game `.cod` maps."""

    @staticmethod
    def builtin_templates() -> List[BaseMapSource]:
        return [
            BaseMapSource(
                map_id="blank_mp",
                display_name="Blank Multiplayer Canvas",
                mode="mp",
                source_kind="blank",
                description="Clean open 2048x2048 Forge canvas with 1-4P split-screen spawns & all MP mode markers.",
            ),
            BaseMapSource(
                map_id="blank_sp",
                display_name="Blank Single-Player Canvas",
                mode="sp",
                source_kind="blank",
                description="Clean open 2048x2048 SP sandbox with info_player_start and sunlight.",
            ),
        ]

    @staticmethod
    def known_stock_reference_maps() -> List[BaseMapSource]:
        """Curated metadata-only list of built-in CoD3 MP & SP map IDs (no retail bytes)."""
        return [
            BaseMapSource(
                map_id=mid,
                display_name=title,
                mode=mode,
                source_kind="reference_id",
                description=f"Start a separate playable variant anchored to {mid}.",
            )
            for mid, title, mode in _STOCK_REFERENCE_MAPS
        ]

    @classmethod
    def _candidate_scan_roots(cls, game_dir: Path) -> List[tuple[str, Path]]:
        roots: List[tuple[str, Path]] = [
            ("mp", game_dir / "mp"),
            ("sp", game_dir / "sp"),
            ("mp", game_dir / "assets" / "mp"),
            ("sp", game_dir / "assets" / "sp"),
            ("mp", game_dir / "userdata" / "addons"),
        ]
        dlc_root = game_dir / "userdata" / "0000000000000000" / "415607E1" / "00000002"
        if dlc_root.is_dir():
            for pkg_dir in sorted(dlc_root.iterdir(), key=lambda p: p.name.lower()):
                mp_sub = pkg_dir / "mp"
                if mp_sub.is_dir():
                    roots.append(("mp", mp_sub))
        return roots

    @classmethod
    def discover_from_game_dir(cls, game_dir: Optional[Path]) -> List[BaseMapSource]:
        """Scan a CoD3 game folder strictly read-only for SP & MP `.cod` archives."""
        if not game_dir or not game_dir.is_dir():
            return []
        found: List[BaseMapSource] = []
        seen: set[str] = set()
        ref_titles = {mid.lower(): (title, mode) for mid, title, mode in _STOCK_REFERENCE_MAPS}

        for default_mode, folder in cls._candidate_scan_roots(game_dir):
            if not folder.is_dir():
                continue
            for sub in sorted(folder.iterdir(), key=lambda p: p.name.lower()):
                if not sub.is_dir():
                    continue
                for cod in sorted(sub.glob("*.cod"), key=lambda p: p.name.lower()):
                    mid = cod.stem.lower()
                    if (
                        mid in seen
                        or mid.endswith("_tex")
                        or mid.endswith("_snd")
                        or mid in ("loadscr", "fx", "chars", "char", "veh", "vehicles", "weapons", "weapon")
                        or mid.startswith("zn")
                    ):
                        continue
                    # Skip non-primary zone chunks unless named cleanly after folder
                    if cod.stem.lower() != sub.name.lower() and cod.stem.lower() in ref_titles:
                        pass
                    elif sub.name.lower() in ref_titles and cod.stem.lower() != sub.name.lower():
                        continue
                    seen.add(mid)
                    ref_info = ref_titles.get(mid)
                    disp = f"{ref_info[0]} [.cod]" if ref_info else f"{cod.stem} ({default_mode.upper()} archive)"
                    found.append(BaseMapSource(
                        map_id=cod.stem,
                        display_name=disp,
                        mode=default_mode,
                        source_kind="game_cod",
                        archive_path=cod.resolve(),
                        description=f"Read-only base archive {cod.name} -> exported under a separate variant ID",
                    ))
        return found

    @classmethod
    def combined_base_choices(cls, game_dir: Optional[Path]) -> List[BaseMapSource]:
        """Return discovered on-disk `.cod` archives merged with known stock reference IDs."""
        by_id: Dict[str, BaseMapSource] = {item.map_id.lower(): item for item in cls.known_stock_reference_maps()}
        for disc in cls.discover_from_game_dir(game_dir):
            by_id[disc.map_id.lower()] = disc
        return sorted(by_id.values(), key=lambda item: (item.source_kind != "game_cod", item.mode, item.map_id))

    @classmethod
    def find_base_cod(cls, game_dir: Optional[Path], base_map_id: str) -> Optional[Path]:
        if not game_dir or not base_map_id:
            return None
        safe_id = str(safe_relpath(base_map_id)).replace("/", "_").lower()
        for entry in cls.discover_from_game_dir(game_dir):
            if entry.map_id.lower() == safe_id and entry.archive_path and entry.archive_path.is_file():
                return entry.archive_path
        return None
