"""Opens the archives in the player's folders, and those that lie in other archives."""
from __future__ import annotations

import io
import zipfile
from pathlib import Path
from typing import BinaryIO, Callable, Dict, List, Optional, Sequence, Tuple, Union

from ...seven_zip import SevenZip, SevenZipError
from ..errors import ConversionError, ImportEnded
from ..safety_limits import SafetyLimits
from .archive import Archive
from .archive_parts import ArchiveParts, Cut
from .archive_source import ArchiveSource
from .disc_image_source import DiscImageSource
from .disc_images.package_parts import PackageParts
from .disc_images.xbox_360_title import Xbox360Title
from .file_holder import FileHolder
from .joined_files import JoinedFiles
from .kept_open import KeptOpen, LastOpened
from .pack_names import PackNames
from .packed_source import PackedSource
from .source_file import SourceFile
from .title_updates import TitleUpdates
from .unpacked_files import UnpackedFiles
from .unpacked_to_disk import UnpackedToDisk
from .valve.vpk_archive import VpkArchive, VpkFiles


class ZipOfParts(zipfile.ZipFile):
    """A .zip that reads from several files and closes them together with itself."""

    def __init__(self, joined: BinaryIO) -> None:
        self._joined = joined
        try:
            super().__init__(joined)
        except BaseException:
            joined.close()
            raise

    def close(self) -> None:
        super().close()
        self._joined.close()


class ArchiveOpener:
    """Used for one import, and closed after it."""
    ENDINGS = ArchiveSource.ENDINGS + PackedSource.ENDINGS + DiscImageSource.ENDINGS + VpkArchive.ENDINGS

    def __init__(self, get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 should_stop: Optional[Callable[[], bool]] = None, work_in: Optional[Path] = None) -> None:
        """get_seven_zip: gives the 7-Zip to use; None when there is none. Asked only when an archive needs it.
        work_in: see UnpackedToDisk."""
        self._get_seven_zip = get_seven_zip
        self._should_stop = should_stop
        self._known_seven_zip: Optional[SevenZip] = None
        self._on_disk: List[Union[UnpackedFiles, KeptOpen]] = []
        self._known: Dict[tuple, Archive] = {}                         # opened before, by what they were asked for
        self._nested = LastOpened()
        self._unpacked = UnpackedToDisk(work_in, should_stop)
        self.console_titles: List[Tuple[str, Xbox360Title]] = []       # (disc or package, what it says about itself)
        self.updates = TitleUpdates()                                  # what updates have brought, in all places
        self.pack_names = PackNames()                                  # what the places are called

    def stop_when_told(self) -> None:
        """For whoever goes through many files before the first archive is opened."""
        if self._should_stop and self._should_stop():
            raise ImportEnded("it was stopped")

    def start_over(self) -> None:
        """For the next search through the places. The archives stay open; what the last search noted of them goes."""
        self.updates = TitleUpdates()
        self.console_titles = []

    def on_disk(self, path: Path, holder: FileHolder, shown_as: str) -> Archive:
        """One of the player's archives. Raises ConversionError when it can't be opened."""
        return self._once((path, shown_as), lambda: self._open_on_disk(path, holder, shown_as))

    def _once(self, asked_for: tuple, open_archive: Callable[[], Archive]) -> Archive:
        if asked_for not in self._known:
            self._known[asked_for] = open_archive()
        return self._known[asked_for]

    def _open_on_disk(self, path: Path, holder: FileHolder, shown_as: str) -> Archive:
        if holder is FileHolder.VPK:
            files = KeptOpen(lambda: VpkFiles.on_disk(path))
            self._on_disk.append(files)
            return VpkArchive(shown_as, files.get)
        parts = ArchiveParts.on_disk(path)
        holder = self._holder_of_parts(path.name, holder, len(parts))
        if holder is FileHolder.ZIP:
            archive = KeptOpen(lambda: self._zip_of(parts))
            self._on_disk.append(archive)
            return ArchiveSource(shown_as, self._is_a_games(path.name), archive.get)
        if holder is FileHolder.DISC_IMAGE:
            image = KeptOpen(lambda: JoinedFiles.opened(parts))
            self._on_disk.append(image)
            return DiscImageSource(shown_as, image.get, note_title=self._note_title(path.name), stays_open=True)
        if holder is FileHolder.PACKAGE_PARTS:
            package = KeptOpen(lambda: PackageParts.opened(PackageParts.together_with(path),
                                                            PackageParts.label_of(path.as_posix())))
            self._on_disk.append(package)
            return DiscImageSource(shown_as, package.get, note_title=self._note_title(path.name), stays_open=True)
        files = UnpackedFiles(self._seven_zip_for(holder).open(self._as_seven_zip_finds_it(path, parts)))
        self._on_disk.append(files)
        return PackedSource(shown_as, lambda: files)

    def inside(self, file: SourceFile, holder: FileHolder, beside: Sequence[SourceFile] = ()) -> Archive:
        """An archive that lies in another one. Raises ConversionError when it can't be opened.
        beside: the other files of the one around it."""
        return self._once((file,), lambda: self._open_inside(file, holder, beside))

    def _open_inside(self, file: SourceFile, holder: FileHolder, beside: Sequence[SourceFile]) -> Archive:
        if holder is FileHolder.PACKAGE_PARTS:
            return DiscImageSource(file.path, self._opened(file, lambda: self._package(file, beside)), file,
                                   self._note_title(file.path))
        if holder is FileHolder.VPK:
            return VpkArchive(file.path, self._opened(file, lambda: VpkFiles(self._as_open_file([file]), None)), file)
        parts = self._parts(file, beside)
        holder = self._holder_of_parts(file.name, holder, len(parts))
        if holder in (FileHolder.RAR, FileHolder.SEVEN_ZIP):
            seven_zip = self._seven_zip_for(holder)
            return PackedSource(file.path, self._opened(
                file, lambda: UnpackedFiles(seven_zip.open(self._paths_of(parts)[0]))), lies_in=file)
        # A file of a disc that is on this computer is read where it lies; any other is copied out first.
        view = file.open_view if len(parts) == 1 else None
        if holder is FileHolder.DISC_IMAGE:
            get_image = view or (lambda: self._as_open_file(parts))
            return DiscImageSource(file.path, self._opened(file, get_image), file, self._note_title(file.path))
        get_held = view or (lambda: self._in_memory_or_on_disk(parts))
        return ArchiveSource(file.path, self._is_a_games(file.name),
                             self._opened(file, lambda: self._zip_of(get_held())), lies_in=file)

    def _note_title(self, name: str) -> Callable[[Xbox360Title], None]:
        return lambda title: self.console_titles.append((name, title))

    def _as_seven_zip_finds_it(self, path: Path, parts: List[Path]) -> Path:
        """7-Zip looks for the other parts by the first one's name. Where theirs are spelled in another way, as
        "pack.7z.002" beside "pack.7Z.001", it gets links to them that are spelled alike."""
        if len(parts) == 1 or ArchiveParts.are_spelled_alike(parts):
            return path
        return self._unpacked.linked(parts, [ArchiveParts.name_of(part.name).plain_name for part in parts])[0]

    @staticmethod
    def _holder_of_parts(name: str, holder: FileHolder, parts: int) -> FileHolder:
        """Python opens no .zip that has .z01 beside it, and 7-Zip does."""
        if holder is FileHolder.ZIP and parts > 1 and ArchiveParts.name_of(name).whole[1] is Cut.ZIP:
            return FileHolder.SEVEN_ZIP
        return holder

    @staticmethod
    def _parts(first: SourceFile, beside: Sequence[SourceFile]) -> List[SourceFile]:
        files = {file.path: file for file in (*beside, first)}
        return [files[path] for path in ArchiveParts.together_with(first.path, files)]

    def _paths_of(self, parts: Sequence[SourceFile]) -> List[Path]:
        """Where they lie, unpacked. The parts of one archive get names that belong together."""
        names = [ArchiveParts.name_of(part.path) for part in parts]
        return self._unpacked.paths_of(parts, [name.plain_name for name in names] if all(names) else None)

    @staticmethod
    def _zip_of(held: Union[BinaryIO, Sequence[Path]]) -> zipfile.ZipFile:
        """The archive closes the file it is given a path of, but none that was opened for it."""
        if isinstance(held, io.IOBase):
            return zipfile.ZipFile(held)
        return zipfile.ZipFile(held[0]) if len(held) == 1 else ZipOfParts(JoinedFiles.opened(held))

    def _opened(self, file: SourceFile, open_archive: Callable[[], object]) -> Callable[[], object]:
        return lambda: self._nested.get(file, open_archive)

    def _as_open_file(self, parts: Sequence[SourceFile]) -> BinaryIO:
        held = self._in_memory_or_on_disk(parts)
        return held if isinstance(held, io.IOBase) else JoinedFiles.opened(held)

    def _in_memory_or_on_disk(self, parts: Sequence[SourceFile]) -> Union[BinaryIO, List[Path]]:
        if sum(part.size for part in parts) <= SafetyLimits.LARGEST_HELD_BYTES:
            return io.BytesIO(b"".join(part.read() for part in parts))
        return self._paths_of(parts)

    def _package(self, first: SourceFile, beside: Sequence[SourceFile]) -> BinaryIO:
        """A package's parts have to lie on the disk, for all of them together are far too large for the memory."""
        parts = [first] + [file for file in beside if file is not first and file.folder == first.folder
                           and PackageParts.number_of(file.path) is not None]
        paths = self._unpacked.paths_of(parts)
        return PackageParts.opened({PackageParts.number_of(file.path): path for file, path in zip(parts, paths)},
                                   PackageParts.label_of(first.path))

    @staticmethod
    def _is_a_games(name: str) -> bool:
        return name.lower().endswith(ArchiveSource.OF_A_GAME)

    def _seven_zip_for(self, holder: FileHolder) -> SevenZip:
        if self._known_seven_zip is None:
            self._known_seven_zip = self._get_seven_zip()
            if self._known_seven_zip is None:
                raise ConversionError("needs 7-Zip to be opened, and this computer has none. Install 7-Zip (its "
                                      "command is 7zz, 7z or 7za), or unpack the file yourself and pick the folder")
            self._known_seven_zip.should_stop = self._should_stop
        try:
            can_open_it = holder is not FileHolder.RAR or self._known_seven_zip.unpacks_rar
        except SevenZipError as error:
            raise ConversionError(f"needs 7-Zip to be opened, and this computer's doesn't work: {error}") from None
        if not can_open_it:
            raise ConversionError("this computer's 7-Zip can't unpack .rar files (its .rar part was left out). Install "
                                  "the one from 7-zip.org, or unpack the file yourself and pick the folder")
        return self._known_seven_zip

    def close(self) -> None:
        self._known.clear()
        self._nested.close()
        for files in self._on_disk:
            files.close()
        self._on_disk.clear()
        self._unpacked.close()

    def __enter__(self) -> "ArchiveOpener":
        return self

    def __exit__(self, *_) -> None:
        self.close()
