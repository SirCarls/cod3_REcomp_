"""Reads what a picture is for from its file name, the way Call of Duty names its textures.

"~-gcamo_dusty_c" is the colour map of the camo "camo_dusty"; "camo_packapunch_spec" is a specular map;
"weapon_camo_woodland" (no ending) is a colour map; "packapunch_mov_scroll" is a colour map that crawls;
"camo_fire_4x4_c" is a flip book of 4 by 4 frames."""
from __future__ import annotations

import re
from typing import Optional, Tuple

from .camo_file import CamoMap


class PictureName:
    # Endings that say what a map is for. The longest matching ending wins.
    KIND_ENDINGS = {
        CamoMap.COLOUR: ("_c", "_col", "_color", "_colour", "_d", "_diff", "_diffuse", "_albedo", "_scroll"),
        CamoMap.SPECULAR: ("_s", "_spec", "_spc", "_specular"),
        CamoMap.ENVIRONMENT: ("_env",),
    }
    # Maps the camo pass has no use for (normal, gloss, occlusion, emissive, mask). They are left out, with a note.
    UNUSED_ENDINGS = ("_n", "_nml", "_nrml", "_normal", "_g", "_gloss", "_o", "_ao", "_occ", "_e", "_emissive", "_m",
                      "_mask")
    CRAWL_ENDING = "_scroll"
    # A name with one of these words is a camo when a whole game folder is searched.
    CAMO_WORDS = ("camo", "camos", "camouflage", "packapunch", "pap")
    # Words before "camo" that only say it is a gun's, or whose: "mtl_wpn_t7_camo_ice".
    A_GUNS_OR_A_GAMES = re.compile(r"i|mc|mtl|weapons?|wpn|gun|iw[3-9]|bo[1-9]|t[4-9]|mp|sp|zm")
    # Words right behind "camo" with which it is no gun's: a net over a tank, a menu's small picture of a camo.
    NO_GUNS = ("net", "nets", "netting", "menu")
    GRID = re.compile(r"_([1-9][0-9]?)x([1-9][0-9]?)$")

    def __init__(self, stem: str) -> None:
        self.plain = self._plain(stem)
        self.base, self.kind = self._split(self.plain)
        self.says_crawl = self.plain.endswith(self.CRAWL_ENDING)
        self.grid = self._grid(self.base)

    @property
    def is_unused_map(self) -> bool:
        return self.kind is None

    @property
    def says_camo(self) -> bool:
        return any(word in self.CAMO_WORDS or "camo" in word for word in self.plain.split("_"))

    @property
    def names_a_guns_camo(self) -> bool:
        """True when the name starts with the camo word. In a game's own files a camo word further on belongs to
        something else: "c_rus_spet_mp_camo_body" is a uniform, "menu_mp_weapons_camo_gold" is a menu's. So do
        "camo_net_col" and "weapon_camo_menu_desert"."""
        words = (word for word in self.plain.split("_") if not self.A_GUNS_OR_A_GAMES.fullmatch(word))
        first, second = next(words, ""), next(words, "")
        return (first in self.CAMO_WORDS or first.startswith("camo")) and second not in self.NO_GUNS

    @staticmethod
    def _plain(stem: str) -> str:
        """The name without the marks the games add: "~" and "-g" in front, "_#0" behind. A picture that a game made
        of two is named after both, "~gold_s-rgb&gold_g-l"; the first says what it is. Such a name can be cut short,
        and then ends in a number: "~gold_s-rg~1a2b3c4d"."""
        name = stem.lower().lstrip("~")
        if name.startswith("-g"):
            name = name[2:]
        name = re.sub(r"(&~?|~)[0-9a-f]{8}$", "", name)
        if stem.startswith("~"):
            name = re.sub(r"-(r(g(b(&.*)?)?)?)?$", "", name)
        return re.sub(r"_#[0-9]+$", "", name)

    def _split(self, plain: str) -> Tuple[str, Optional[int]]:
        """(the camo's base name, the map's kind); kind None for a map the camo pass doesn't use."""
        best_ending, best_kind = "", CamoMap.COLOUR
        for kind, endings in self.KIND_ENDINGS.items():
            for ending in endings:
                if plain.endswith(ending) and len(ending) > len(best_ending) and len(plain) > len(ending):
                    best_ending, best_kind = ending, kind
        for ending in self.UNUSED_ENDINGS:
            if plain.endswith(ending) and len(ending) > len(best_ending) and len(plain) > len(ending):
                best_ending, best_kind = ending, None
        return (plain[:len(plain) - len(best_ending)] if best_ending else plain), best_kind

    def _grid(self, base: str) -> Optional[Tuple[int, int]]:
        match = self.GRID.search(base)
        return (int(match.group(1)), int(match.group(2))) if match else None
