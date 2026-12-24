"""How each game writes the titles of its own menus: the font, capitals or not, and the line under them. The pages of the
setup tool follow it. Matched against pictures of the real menus; docs/SOURCES.md has where each font comes from."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, Tuple

from .fonts import ShippedFont
from .title_marks import DoubleUnderline, GoldUnderline, PaleUnderline, TitleMark


@dataclass(frozen=True)
class MenuLettering:
    """How one game writes a menu title: font, capitals, and the line that goes with it."""
    font: ShippedFont
    other_letters: Tuple[ShippedFont, ...] = ()      # what takes its place in a language it has no letters for
    in_capitals: bool = False
    mark: TitleMark = field(default_factory=TitleMark)

    def written(self, title: str) -> str:
        return title.upper() if self.in_capitals else title

    @property
    def fonts(self) -> Tuple[ShippedFont, ...]:
        """Best first."""
        return (self.font, *self.other_letters)


class MenuLetterings:
    """The lettering of every game that has its own, and the shared one for the rest."""
    # Narrow, plain capitals, like lettering on military equipment. It has no small letters: they are drawn as capitals.
    _BEBAS = ShippedFont("bebas_neue/BebasNeue-Regular.ttf", "Bebas Neue", "normal")
    # Both have Cyrillic letters, which most of the others don't.
    _JOST = ShippedFont("jost/Jost-Bold.ttf", "Jost", "bold")
    _YSABEAU = ShippedFont("ysabeau/Ysabeau-Bold.ttf", "Ysabeau", "bold")

    # What belongs to no game (the games' tabs), and a game without a pick of its own.
    SHARED = MenuLettering(_BEBAS, (_JOST,))
    BY_GAME: Dict[str, MenuLettering] = {
        "cod3": MenuLettering(ShippedFont("libre_caslon_text/LibreCaslonText-Bold.ttf", "Libre Caslon Text", "bold"),
                              (_YSABEAU,), in_capitals=True, mark=GoldUnderline()),
        "bro": MenuLettering(ShippedFont("baskervville/Baskervville-Bold.ttf", "Baskervville", "bold"), (_YSABEAU,),
                             mark=DoubleUnderline()),
        "fh": MenuLettering(_JOST, in_capitals=True),
        "waw": MenuLettering(_YSABEAU, in_capitals=True),
        # The open twin of Georgia, which that game's menus are lettered in.
        "cod2": MenuLettering(ShippedFont("gelasio/Gelasio-Regular.ttf", "Gelasio", "normal"), (_YSABEAU,),
                              mark=PaleUnderline()),
        # Made by tools/fonts/make_menu_sans.py from DejaVu Sans Condensed.
        "cod4": MenuLettering(ShippedFont("menu_sans/MenuSans-Regular.ttf", "Setup Menu Sans", "normal"),
                              in_capitals=True),
        # Made by tools/fonts/make_block_sans.py from Quantico. It has no Polish, Czech or Russian letters.
        "bo1": MenuLettering(ShippedFont("block_sans/BlockSans-Bold.ttf", "Setup Block Sans", "bold"), (_BEBAS, _JOST),
                             in_capitals=True),
    }

    @classmethod
    def of_game(cls, game_id: str) -> MenuLettering:
        return cls.BY_GAME.get(game_id, cls.SHARED)
