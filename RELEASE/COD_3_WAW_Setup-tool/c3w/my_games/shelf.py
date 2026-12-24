"""Everything found so far, sorted by game."""
from __future__ import annotations

from pathlib import Path
from typing import Dict, Iterable, List, Optional, Tuple

from .catalog import Game
from .findings import Finding, FoundDisc, FoundPack, FoundPcPatch, FoundUpdate, NotUsable


class Shelf:
    """Keeps one of each: the first copy found of a disc or a pack stays."""

    def __init__(self, findings: Iterable[Finding] = ()) -> None:
        self._kept: Dict[Tuple, Finding] = {}
        self.add(findings)

    def add(self, findings: Iterable[Finding]) -> List[Finding]:
        """The findings that weren't on the shelf yet, or whose earlier copy is gone."""
        new = []
        for finding in findings:
            key = self._key(finding)
            kept = self._kept.get(key)
            if kept is None or (kept.path != finding.path and not kept.path.exists()):
                self._kept[key] = finding
                new.append(finding)
        return new

    @staticmethod
    def _key(finding: Finding) -> Tuple:
        if isinstance(finding, FoundDisc):
            return "disc", finding.game.id, finding.program
        if isinstance(finding, FoundPack):
            return "pack", finding.game.id, finding.content_id
        if isinstance(finding, FoundUpdate):
            return "update", finding.game.id
        return type(finding).__name__, str(finding.path), getattr(finding, "what", "")

    def _of_kind(self, kind: type) -> list:
        return [finding for finding in self._kept.values() if isinstance(finding, kind)]

    def discs(self, game: Game) -> List[FoundDisc]:
        """The best one to build from first."""
        return sorted((disc for disc in self._of_kind(FoundDisc) if disc.game.id == game.id),
                      key=lambda disc: (not disc.usable, disc.rank))

    def best_disc(self, game: Game) -> Optional[FoundDisc]:
        return next((disc for disc in self.discs(game) if disc.usable), None)

    def packs(self, game: Game) -> List[FoundPack]:
        return [pack for pack in self._of_kind(FoundPack) if pack.game.id == game.id]

    def has_update(self, game: Game) -> bool:
        return any(update.game.id == game.id for update in self._of_kind(FoundUpdate))

    def pc_patches(self) -> List[FoundPcPatch]:
        return self._of_kind(FoundPcPatch)

    def not_usable(self) -> List[NotUsable]:
        return self._of_kind(NotUsable)

    def forget_not_usable(self) -> None:
        self._kept = {key: finding for key, finding in self._kept.items() if not isinstance(finding, NotUsable)}

    def take_away(self, findings: Iterable[Finding]) -> None:
        for finding in findings:
            self._kept.pop(self._key(finding), None)

    def files_to_remember(self) -> List[Path]:
        """What to look at again the next time the window opens."""
        kept = [finding.path for finding in self._kept.values() if isinstance(finding, (FoundDisc, FoundPack))]
        return list(dict.fromkeys(kept))
