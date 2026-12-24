"""Tells what an Xbox 360 marketplace file is, on its own or inside a zip."""
from __future__ import annotations

import zipfile
from pathlib import Path, PurePosixPath
from typing import List

from .catalog import Game, GameCatalog
from .disc_files import DiscFiles
from .file_headers import NotThatKind, PackageHeader
from .findings import Finding, FoundPack, FoundUpdate, NotUsable
from .languages import TaggedName
from .packed_file import PackedFile


class PackageRecogniser:
    """Tells a map pack from a title update and from other marketplace files by its header."""

    def __init__(self, catalog: GameCatalog) -> None:
        self._catalog = catalog

    def recognise(self, path: Path, head: bytes) -> Finding:
        try:
            header = PackageHeader.read(head)
        except NotThatKind:
            return NotUsable(path, "A cut-off Xbox 360 download", "Its first part is missing. Get the file again.")
        if header.content_type == PackageHeader.AVATAR_ITEM:
            return NotUsable(path, f"An avatar item, {header.display_name}", "The games have no use for it.")
        if header.content_type == PackageHeader.ARCADE_GAME:
            return NotUsable(path, f"An arcade game, {header.display_name}", "This tool doesn't build it.")
        return self._game_content(path, header)

    def _game_content(self, path: Path, header: PackageHeader) -> Finding:
        is_update = header.content_type == PackageHeader.TITLE_UPDATE
        name = header.display_name or path.name
        game = self._catalog.by_title_id(header.title_id)
        if game is None or not self._catalog.in_the_tool(game):
            owner = game.name if game else "another game"
            return NotUsable(path, f"{'A title update' if is_update else 'An add-on'} for {owner}, {name}",
                             "That game isn't in this tool.")
        if is_update:
            return FoundUpdate(path, game)
        if header.content_type != PackageHeader.ADD_ON:
            return NotUsable(path, f"A {game.name} download, {name}", "It's neither a map pack nor a title update.")
        return self._pack(path, game, header, TaggedName(name))

    @staticmethod
    def _pack(path: Path, game: Game, header: PackageHeader, said: TaggedName) -> FoundPack:
        pack = game.pack(header.content_id)
        if pack is not None:
            return FoundPack(path, game, header.content_id, pack.name, True,
                             said.language or pack.language_of(header.content_id) or "")
        same = game.pack_named(said.name)
        return FoundPack(path, game, header.content_id, same.name if same else said.name, False, said.language)


class ZipRecogniser:
    """Looks at the packages in a zip through their first bytes; nothing is unpacked."""

    PACKED = (".zip", ".7z", ".rar")
    MOST_ENTRIES = 20000

    def __init__(self, packages: PackageRecogniser) -> None:
        self._packages = packages

    def holds_a_disc(self, path: Path) -> bool:
        """An image, or the files of a copied disc: those are read with 7-Zip, as in the other packed files."""
        try:
            with zipfile.ZipFile(path) as archive:
                names = [PurePosixPath(name.lower()) for name in archive.namelist()[:self.MOST_ENTRIES]]
        except (zipfile.BadZipFile, NotImplementedError, EOFError):
            return False
        return any(name.suffix in PackedFile.IMAGE_ENDINGS or name.name in DiscFiles.PROGRAMS for name in names)

    def recognise(self, path: Path) -> List[Finding]:
        try:
            with zipfile.ZipFile(path) as archive:
                return self._look_inside(path, archive)
        except (zipfile.BadZipFile, NotImplementedError, EOFError, zipfile.error):
            return [NotUsable(path, "A damaged zip file", "It can't be opened. Get the file again.")]
        except RuntimeError:             # what Python raises for a password
            return [NotUsable(path, "A zip file with a password", "Unpack it first, then add what was in it.")]

    def _look_inside(self, path: Path, archive: zipfile.ZipFile) -> List[Finding]:
        found: List[Finding] = []
        entries = [entry for entry in archive.infolist()[:self.MOST_ENTRIES] if not entry.is_dir()]
        for entry in entries:
            if entry.file_size < PackageHeader.SIZE:
                continue
            with archive.open(entry) as opened:
                head = opened.read(4)
                if head in PackageHeader.MAGICS:
                    found.append(self._packages.recognise(path, head + opened.read(PackageHeader.SIZE - 4)))
        endings = {PurePosixPath(entry.filename.lower()).suffix for entry in entries}
        if not found and endings.intersection(self.PACKED):
            found.append(NotUsable(path, "A zip with other packed files in it",
                                   "Unpack it first, then add what was in it."))
        return found
