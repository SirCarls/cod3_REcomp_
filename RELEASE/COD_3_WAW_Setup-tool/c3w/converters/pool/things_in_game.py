"""What the game has now, so the pool never says "new" of a camo that is in the game, or the other way round."""
from __future__ import annotations

from pathlib import Path
from typing import Dict, FrozenSet, Tuple, Type

from ..asset_library import AssetLibrary
from ..camos.camo_library import CamoLibrary
from ..gloves.arms_library import ArmsLibrary
from .found_thing import FoundThing
from .pool_contents import PlaceContents


class ThingsInGame:
    """A place is looked into once, and after that camos come into the game or are removed: by a conversion that was
    cancelled halfway, on the page, from the command line. So each look's finds are marked anew by the game's own
    lists, which are read again only when they have changed."""
    LIBRARIES: Dict[str, Type[AssetLibrary]] = {FoundThing.CAMO: CamoLibrary, FoundThing.ARMS: ArmsLibrary}

    def __init__(self, game_folder: Path) -> None:
        self._game_folder = Path(game_folder)
        self._known: Dict[str, Tuple[tuple, FrozenSet[str]]] = {}      # kind -> (state of the list, its ids)

    def mark(self, contents: PlaceContents) -> PlaceContents:
        if not contents.things:
            return contents
        return contents._replace(things=tuple(thing.marked(thing.asset_id in self._ids(thing.kind))
                                              for thing in contents.things))

    def _ids(self, kind: str) -> FrozenSet[str]:
        library = self.LIBRARIES[kind]
        state = library.state_of(self._game_folder.joinpath(*library.FOLDER_PARTS))
        if self._known.get(kind, (None,))[0] != state:
            self._known[kind] = (state, frozenset(library.in_game_folder(self._game_folder).ids()))
        return self._known[kind][1]
