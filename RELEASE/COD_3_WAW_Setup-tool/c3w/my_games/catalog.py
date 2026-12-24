"""The games a found file can belong to, and the map packs made for them."""
from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Iterable, Optional, Tuple

XBOX_360 = "Xbox 360"
XBOX = "Xbox"


@dataclass(frozen=True)
class MapPack:
    """One marketplace download. `content_id` is what its header calls itself."""
    content_id: str
    name: str
    is_map_pack: bool = True     # False: an extra weapon or the like, so nobody is told it is missing
    file_id: str = ""            # the first 40 letters of the marketplace's file name, where that is another one
    other_name: str = ""         # what the download calls itself, where that is another one
    other_languages: Tuple[Tuple[str, str], ...] = ()       # (content id, language) of its other versions

    @property
    def kept_as(self) -> str:
        """The id in the name of its folder, on the console as here."""
        return self.file_id or self.content_id

    def language_of(self, content_id: str) -> Optional[str]:
        """Of one of its versions; "" when the first has no other beside it, None when it isn't this pack at all."""
        if content_id == self.content_id:
            return "en" if self.other_languages else ""
        return dict(self.other_languages).get(content_id)


@dataclass(frozen=True)
class Game:
    """One game: its name, the id its discs carry, and its map packs."""
    id: str                      # its tab in the window (games.py), or a name of its own when it has none
    name: str
    title_id: int = 0            # what its Xbox 360 files carry; 0 for the original Xbox games
    console: str = XBOX_360
    packs: Tuple[MapPack, ...] = ()

    @property
    def map_packs(self) -> Tuple[MapPack, ...]:
        return tuple(pack for pack in self.packs if pack.is_map_pack)

    def pack(self, content_id: str) -> Optional[MapPack]:
        return next((pack for pack in self.packs if pack.language_of(content_id.upper()) is not None), None)

    def pack_named(self, name: str) -> Optional[MapPack]:
        """For a version in a language nobody had here yet: the name is the same in all of them."""
        return next((pack for pack in self.packs if name in (pack.name, pack.other_name)), None)


class GameCatalog:
    """Looks games up by their id or by the title id in an Xbox 360 file."""

    COD3 = Game("cod3", "Call of Duty 3", 0x415607E1, packs=(
        MapPack("BE285241D408C51237C35315B633A7777E180713", "Champs"),
        MapPack("8DA6A35A055E7456B8F5B53786A55813CA508E12", "Valor"),
        MapPack("86767399401D3377CB1CDFA61991BEF72ADCE4FC", "Bravo")))
    COD2 = Game("cod2", "Call of Duty 2", 0x415607D1, packs=(
        MapPack("8ECE51918C21EBC12F9F400D19D7B8BD9DC434F3", "Bonus"),
        MapPack("C234FF0A959C2BA0B339C398D8F735C3DFC7A229", "Skirmish"),
        MapPack("3E674D854CD11B887A3C75CEEFD0901ED415B481", "Invasion")))
    COD4 = Game("cod4", "Call of Duty 4", 0x415607E6, packs=(
        MapPack("AB0278653B325C4D07CD76E38A0ECDFBE11FD142", "Variety"),))
    WAW = Game("waw", "World at War", 0x4156081C, packs=(
        MapPack("4D95B3A6E58FE1AAFAC6D8A9D2C4FA8097A778CC", "Makin",
                file_id="E12D7B2C95F3A88CCB65B3DA0A65F8A377E077A8"),
        MapPack("8BCE7252243411E912CB52E1935328F29BEB1AF4", "Map Pack 1"),
        MapPack("2CF93973C9A1CEA807FD0A2F99E2B0791E1E5695", "Map Pack 2"),
        MapPack("EB02D36E09E9878FC1F3966F2B1A93F9226F28D2", "Map Pack 3"),
        MapPack("299D91668728F349C6CC010DAC96D8B7CC345CEE", "FG-42 rifle", is_map_pack=False,
                file_id="033D68B96472D92C6B05D304663409CC0498448B"),
        MapPack("936860ED75E651CB711AD56BD3EAB1266AE5D80C", "M1A1 carbine", is_map_pack=False,
                file_id="8FF8044D6B46601C981E10D44B3691A757846D98")))
    BLACK_OPS = Game("bo1", "Black Ops", 0x41560855, packs=(
        MapPack("BB4A4BD7FDB7667E4A9581308556A51A26687C8D", "First Strike",
                other_languages=(("B0BD16E735FC3E9DF74E7AB1C42D72E2A26E4841", "fr"),)),
        MapPack("299A54C762324762AF7FF7A5D1F087E1FE0C92C8", "Escalation", other_name="Retaliation",
                other_languages=(("F5CB0AA7C7479E6E5B03D43932808757EFBCD748", "fr"),)),
        MapPack("957FFECB0D708FC61B940A3A7A7F339971F35775", "Annihilation",
                other_languages=(("1930ABBB8D6084C5F53D5D956B90197C52085084", "fr"),)),
        MapPack("14D22F140D379F43EC6DEF36A631EA01E1940EE0", "Rezurrection"),
        MapPack("A286E5DCA1612714083D93B1496B80D3B9CBD62D", "World at War Zombies", is_map_pack=False)))
    BIG_RED_ONE = Game("bro", "Big Red One", console=XBOX)
    FINEST_HOUR = Game("fh", "Finest Hour", console=XBOX)

    # Named so that a file of theirs isn't a riddle to the player; the tool does nothing with them.
    OTHERS = (Game("mw2", "Modern Warfare 2", 0x41560817), Game("mw3", "Modern Warfare 3", 0x415608CB),
              Game("bo2", "Black Ops II", 0x415608C3), Game("bo3", "Black Ops III", 0x4156091D),
              Game("classic", "Call of Duty Classic", 0x58410957), Game("qos", "Quantum of Solace", 0x415607FF))

    def __init__(self, ids_in_the_tool: Iterable[str]) -> None:
        self._ids_in_the_tool = frozenset(ids_in_the_tool)
        every = (self.COD3, self.COD2, self.COD4, self.WAW, self.BLACK_OPS, self.BIG_RED_ONE, self.FINEST_HOUR,
                 *self.OTHERS)
        self._by_id: Dict[str, Game] = {game.id: game for game in every}
        self._by_title: Dict[int, Game] = {game.title_id: game for game in every if game.title_id}

    def game(self, game_id: str) -> Game:
        return self._by_id[game_id]

    def by_title_id(self, title_id: int) -> Optional[Game]:
        return self._by_title.get(title_id)

    def in_the_tool(self, game: Game) -> bool:
        """Whether this tool can build the game (it has a tab with a Set up page)."""
        return game.id in self._ids_in_the_tool

    def games_in_the_tool(self) -> Tuple[Game, ...]:
        return tuple(game for game in self._by_id.values() if self.in_the_tool(game))
