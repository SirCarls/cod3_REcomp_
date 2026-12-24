"""The files that come out of 7-Zip, for as long as they are needed.

7-Zip goes through a whole .rar each time it is started, because the list of its files lies spread over it. For a camo
pack of many gigabytes on a hard disk that takes minutes. So it is started once for all the files that will be needed,
and unpacks them one after the other as they are asked for."""
from __future__ import annotations

from typing import Dict, Iterable, Iterator, List, Optional, Set, Tuple

from ...seven_zip import PackedEntry, SevenZipArchive
from ..safety_limits import SafetyLimits


class UnpackedFiles:
    """The files of one archive. To be closed when they are not needed any more."""
    MOST_KEPT_BYTES = 256 * 1024 * 1024         # of files that came before the one asked for, or were asked for already

    def __init__(self, archive: SevenZipArchive) -> None:
        self._archive = archive
        self._coming: Optional[Iterator[Tuple[PackedEntry, Optional[bytes]]]] = None
        self._still_to_come: Set[str] = set()
        self._kept: Dict[str, Optional[bytes]] = {}                    # by name, the oldest first; None: damaged

    @property
    def entries(self) -> List[PackedEntry]:
        """What the archive holds, in its own order."""
        return self._archive.entries

    def read(self, entry: PackedEntry, needed: Iterable[str]) -> Optional[bytes]:
        """The bytes of this file; None when it is damaged.
        needed: the names of all files that will be asked for from now on, this one among them."""
        if entry.name not in self._kept:
            if entry.name not in self._still_to_come:
                self._start_with(needed)
            try:
                self._go_on_to(entry.name)
            except BaseException:
                self.close()                                            # nothing more comes out of this run
                raise
        return self._kept.get(entry.name)                               # one that 7-Zip never gave is damaged too

    def pieces_of(self, entry: PackedEntry, most: int) -> Iterator[bytes]:
        """All of one large file, at most so many bytes at a time. 7-Zip is started for it alone."""
        return self._archive.pieces_of(entry, most)

    def _start_with(self, names: Iterable[str]) -> None:
        self.close()
        too_large = {entry.name for entry in self.entries if entry.size > SafetyLimits.LARGEST_SOURCE_BYTES}
        self._still_to_come = set(names) - too_large                    # those come in pieces
        self._coming = self._archive.unpack(self._still_to_come)

    def _go_on_to(self, name: str) -> None:
        for entry, data in self._coming:
            self._still_to_come.discard(entry.name)
            self._kept[entry.name] = data
            self._drop_the_oldest()
            if entry.name == name:
                break
        if not self._still_to_come:
            self._coming.close()                                        # ends 7-Zip, whose work is done

    def _drop_the_oldest(self) -> None:
        """Until the rest fits, but never the file that came last."""
        kept_bytes = sum(len(data or b"") for data in self._kept.values())
        while kept_bytes > self.MOST_KEPT_BYTES and len(self._kept) > 1:
            oldest = next(iter(self._kept))
            kept_bytes -= len(self._kept.pop(oldest) or b"")

    def close(self) -> None:
        """Ends 7-Zip and lets go of the files."""
        if self._coming is not None:
            self._coming.close()
        self._coming = None
        self._still_to_come = set()
        self._kept = {}
