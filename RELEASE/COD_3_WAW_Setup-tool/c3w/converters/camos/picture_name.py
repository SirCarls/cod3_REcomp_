"""Reads what a picture is for from its file name, the way Call of Duty names its textures.

"~-gcamo_dusty_c" is the colour map of the camo "camo_dusty"; "camo_packapunch_spec" is a specular map;
"weapon_camo_woodland" (no ending) is a colour map; "packapunch_mov_scroll" is the glow that slides behind the colour
map "packapunch_mov_c"; "camo_fire_4x4_c" is a flip book of 4 by 4 frames; "viewarm_vtn_nva_camo_c" is a sleeve and no
gun's camo."""
from __future__ import annotations

import re
from typing import Optional, Tuple

from .camo_file import CamoMap
from ..format_tables import FormatTables


class PictureName:
    """The words are in tables/names.json."""
    _WORDS = FormatTables.read("names")["pictures"]
    # Endings that say what a map is for. The longest matching ending wins.
    KIND_ENDINGS = {CamoMap.COLOUR: tuple(_WORDS["endings"]["colour"]),
                    CamoMap.SPECULAR: tuple(_WORDS["endings"]["specular"]),
                    CamoMap.ENVIRONMENT: tuple(_WORDS["endings"]["environment"]),
                    CamoMap.GLOW: tuple(_WORDS["endings"]["glow"])}
    # Maps the game has no use for (normal, gloss, occlusion, emissive, mask). They are left out, with a note.
    UNUSED_ENDINGS = tuple(_WORDS["endings"]["unused"])
    # A name with one of these words is a camo when a whole game folder is searched.
    CAMO_WORDS = tuple(_WORDS["camo_words"])
    # What the soldier's own arms wear.
    ARMS = re.compile(r"view.*(arm|hand|glove|sleeve)")
    # Words before "camo" that only say it is a gun's, or whose: "mtl_wpn_t7_camo_ice".
    A_GUNS_OR_A_GAMES = re.compile("|".join(
        _WORDS["before_camo"] + [game + "[0-9]{1,2}" for game in _WORDS["games"]]))
    # Words right behind "camo" with which it is no gun's: a net over a tank, a menu's small picture of a camo.
    NO_GUNS = tuple(_WORDS["not_a_guns"])
    # The first word of what a menu shows: "menu_camo_gold", "unlock_camo_arctic".
    OF_A_MENU = tuple(_WORDS["of_a_menu"])
    # The start of a moving camo's name that is left out where a still one lies beside it (see CamoSetFinder).
    STOCK_MOVING = _WORDS["left_out_beside_a_still_camo"]
    # What a game puts behind a picture's name to say which channels it keeps: "-rgb", "-gggr" (a normal map), "-l-11";
    # cut short it can be "-rg" or a lone "-". A second picture's name may follow.
    CHANNELS = re.compile(r"-([rgbal]{1,4}(-[0-9]+)?(&.*|_~.*)?)?$")
    GRID = re.compile(r"_([1-9][0-9]?)x([1-9][0-9]?)$")

    def __init__(self, stem: str) -> None:
        self.has_a_games_marks = stem.startswith("~")      # people don't name their pictures so
        # Call of Duty 1 starts the names of what stands in its world so: "metal@tigertank_camo", "body@snowcamo".
        self.names_a_surface = "@" in stem
        self.plain = self._plain(stem)
        self.base, self.kind = self._split(self.plain)
        self.grid = self._grid(self.base)

    @property
    def is_unused_map(self) -> bool:
        return self.kind is None

    @property
    def is_worn_by_arms(self) -> bool:
        return bool(self.ARMS.search(self.plain))

    @property
    def says_camo(self) -> bool:
        return (not self.is_worn_by_arms
                and any(word in self.CAMO_WORDS or "camo" in word for word in self.plain.split("_")))

    @property
    def names_a_guns_camo(self) -> bool:
        """True when the name starts with the camo word. In a game's own files a camo word further on belongs to
        something else: "c_rus_spet_mp_camo_body" is a uniform, "menu_mp_weapons_camo_gold" is a menu's. So do
        "camo_net_col" and "weapon_camo_menu_desert"."""
        first, second = self._first_words
        return (first in self.CAMO_WORDS or first.startswith("camo")) and second not in self.NO_GUNS

    @property
    def is_shown_in_a_menu(self) -> bool:
        """True for a menu's small picture of a camo: "menu_camo_gold", "weapon_camo_menu_desert"."""
        first, second = self._first_words
        return first in self.OF_A_MENU or second in self.OF_A_MENU

    @property
    def _first_words(self) -> Tuple[str, str]:
        """The first two that say more than whose it is: "camo" and "ice" of "mtl_wpn_t7_camo_ice"."""
        words = (word for word in self.plain.split("_") if not self.A_GUNS_OR_A_GAMES.fullmatch(word))
        return next(words, ""), next(words, "")

    @property
    def names_a_map_of_a_camo(self) -> bool:
        """True for "camo_gold_c" and not for "camo gold": this is how games name a gun's camo, and packs that replace
        a game's camos. A pack with such names says itself which of its pictures are camos."""
        return self.names_a_guns_camo and self.base != self.plain

    @staticmethod
    def _plain(stem: str) -> str:
        """The name without the marks the games add: "~" and "-g" in front, "_#0" behind. A picture that a game made
        of two is named after both, "~gold_s-rgb&gold_g-l"; the first says what it is. Such a name can be cut short,
        and then ends in a number: "~gold_s-rg~1a2b3c4d". Some programs write "_" for the "&". (Windows adds " - Copy"
        to the name of a copy.)"""
        name = re.sub(r" - copy( \([0-9]+\))?$", "", stem.lower()).lstrip("~")
        if name.startswith("-g"):
            name = name[2:]
        name = re.sub(r"(&~?|~)[0-9a-f]{8}$", "", name)
        if stem.startswith("~"):
            name = re.sub(PictureName.CHANNELS, "", name)
        return re.sub(r"_#[0-9]+$", "", name)

    def _split(self, plain: str) -> Tuple[str, Optional[int]]:
        """(the camo's base name, the map's kind); kind None for a map the game doesn't use."""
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
