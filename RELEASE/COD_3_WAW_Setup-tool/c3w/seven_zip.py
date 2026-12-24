"""7-Zip, for the archives that Python can't open itself: .rar and .7z.

    archive = SevenZip.installed().open(Path("pack.rar"))
    archive.entries                                    # what it holds
    archive.read(["Gold/camo.dds", "Ice/camo.dds"])    # their bytes, by name
    archive.unpack(["Gold/camo.dds", "Ice/camo.dds"])  # the same, one file after the other

The files come through the program's output and are never written to the disk. So there is no folder to clean up, no
path too long for Windows, and nothing an archive can put where it doesn't belong."""
from __future__ import annotations

import os
import shutil
import subprocess
import tempfile
import threading
import zlib
from collections import deque
from contextlib import closing
from pathlib import Path
from typing import Callable, Deque, Dict, Iterable, Iterator, List, NamedTuple, Optional, Tuple


class SevenZipError(Exception):
    """An archive that can't be opened. The message says why in a few plain words, for the player."""


class SevenZipStopped(Exception):
    """The caller said to stop while 7-Zip was at work."""


class PackedEntry(NamedTuple):
    """One file in an archive."""
    name: str                       # its path in the archive, just as 7-Zip writes it
    size: int
    checksum: Optional[int]         # CRC-32; None where the archive has none
    is_locked: bool                 # it needs a password

    def is_whole(self, data: bytes) -> bool:
        return len(data) == self.size and (self.checksum is None or zlib.crc32(data) & 0xFFFFFFFF == self.checksum)


class ProgramOutput:
    """What a program prints, as it comes. The program is ended when the caller is told to stop, and always when this
    is closed."""
    STOP_IS_ASKED_EVERY = 0.2       # seconds

    def __init__(self, command: List[str], should_stop: Optional[Callable[[], bool]]) -> None:
        self._should_stop = should_stop
        self._done = threading.Event()
        self._errors = tempfile.TemporaryFile()
        try:
            self._process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                             stderr=self._errors,
                                             creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except OSError as error:
            self._errors.close()
            raise SevenZipError(f"7-Zip ({command[0]}) doesn't start: {error}")
        self._watcher = threading.Thread(target=self._end_when_told, daemon=True)
        self._watcher.start()

    def _end_when_told(self) -> None:
        while self._should_stop and not self._done.wait(self.STOP_IS_ASKED_EVERY):
            if self._should_stop():
                self._process.kill()
                return

    def read(self, count: int = -1) -> bytes:
        """The next `count` bytes, fewer when that is all there is; without a count all the rest."""
        data = self._process.stdout.read(count)
        if self._should_stop and self._should_stop():
            raise SevenZipStopped()
        return data

    def ended_well(self) -> bool:
        """Waits for the program's end."""
        return self._process.wait() == 0

    @property
    def errors(self) -> str:
        """What it wrote as errors so far."""
        self._errors.seek(0)
        return self._errors.read().decode("utf-8", "replace")

    def __enter__(self) -> "ProgramOutput":
        return self

    def __exit__(self, *_) -> None:
        self._done.set()
        self._process.kill()                 # does nothing when it has ended by itself
        self._process.stdout.close()
        self._process.wait()
        self._watcher.join()
        self._errors.close()


class SevenZipArchive:
    """One archive. Its list is read when it is first asked for; a large .rar takes a while, because its list lies
    spread over the whole file."""
    # The line between what 7-Zip says about the archive itself and its list of files.
    LIST_STARTS_BELOW = "-" * 10
    # A list longer than this is no camo pack's: a hundred thousand files with long names take a quarter of it.
    LONGEST_LIST_BYTES = 128 * 1024 * 1024
    # 7-Zip goes through the whole archive in each run. After so many in a row that brought no whole file, the rest is
    # taken for damaged too: of an archive that was cut short, every file behind the cut would cost a run of its own.
    MOST_RUNS_IN_VAIN = 4

    def __init__(self, seven_zip: "SevenZip", path: Path) -> None:
        self.path = Path(path)
        self._seven_zip = seven_zip
        self._entries: Optional[List[PackedEntry]] = None

    @property
    def entries(self) -> List[PackedEntry]:
        """The plain files in it, in its own order."""
        if self._entries is None:
            self._entries = self._read_list()
        return self._entries

    def unpack(self, names: Iterable[str]) -> Iterator[Tuple[PackedEntry, Optional[bytes]]]:
        """These files with their bytes, one after the other in the archive's order; None for the bytes of a damaged
        one. Locked files don't come. 7-Zip waits until the next one is asked for. Close it (`close()`) when you
        don't take all of them: that ends the program."""
        names = set(names)
        wanted = deque(entry for entry in self.entries if entry.name in names and not entry.is_locked)
        runs_in_vain = 0
        while wanted and runs_in_vain < self.MOST_RUNS_IN_VAIN:
            runs_in_vain += 1
            with closing(self._one_run(wanted)) as run:
                for entry, data in run:
                    if data:
                        runs_in_vain = 0
                    yield entry, data
        for entry in wanted:
            yield entry, None

    def _one_run(self, wanted: Deque[PackedEntry]) -> Iterator[Tuple[PackedEntry, Optional[bytes]]]:
        """Takes from `wanted` what one run of 7-Zip gives, at least one file. A damaged file can come out shorter than
        it should be, and then nobody knows where the next one starts. So the run goes on behind a damaged file only
        when the next one's checksum says that it is whole; else that one is the first of a new run."""
        with NameList(entry.name for entry in wanted) as list_of_names, \
                self._seven_zip.run("x", "-so", list_of_names.switch, archive=self.path) as output:
            behind_a_damaged_one = False
            while wanted:
                entry = wanted[0]
                data = output.read(entry.size)
                is_whole = entry.is_whole(data)
                if behind_a_damaged_one and entry.size and not (is_whole and entry.checksum is not None):
                    return
                behind_a_damaged_one = not is_whole or (behind_a_damaged_one and not entry.size)
                wanted.popleft()
                yield entry, data if is_whole else None

    def pieces_of(self, entry: PackedEntry, most: int) -> Iterator[bytes]:
        """One file, at most so many bytes at a time, for a file that is too large to be held in memory. Raises
        SevenZipError when what came turns out to be damaged."""
        left, checksum = entry.size, 0
        with NameList([entry.name]) as list_of_names, \
                self._seven_zip.run("x", "-so", list_of_names.switch, archive=self.path) as output:
            while left:
                piece = output.read(min(most, left))
                if not piece:
                    break
                left -= len(piece)
                checksum = zlib.crc32(piece, checksum)
                yield piece
        if left or (entry.checksum is not None and checksum != entry.checksum):
            raise SevenZipError("can't be unpacked (its archive is damaged there)")

    def read(self, names: Iterable[str]) -> Dict[str, bytes]:
        """The bytes of these files. A file that is damaged or locked is missing in the answer. All of them are held in
        memory, so ask for no more at once than it may take."""
        return {entry.name: data for entry, data in self.unpack(names) if data is not None}

    def _read_list(self) -> List[PackedEntry]:
        with self._seven_zip.run("l", "-slt", archive=self.path) as output:
            text = output.read(self.LONGEST_LIST_BYTES).decode("utf-8", "surrogateescape")
            if output.read(1):
                raise SevenZipError("its list of files is longer than this tool reads")
            if not output.ended_well() and self.LIST_STARTS_BELOW not in text:
                raise SevenZipError(self._why_not_opened(output.errors))
        entries, properties = [], {}
        # split("\n") and not splitlines(): a name can hold one of the rarer line ends
        lines = text.partition(f"\n{self.LIST_STARTS_BELOW}")[2].split("\n")
        for line in lines + [""]:
            line = line.rstrip("\r")
            if line:
                key, _equals, value = line.partition(" = ")
                properties[key] = value
            elif properties:
                if self._is_plain_file(properties):
                    entries.append(self._entry(properties))
                properties = {}
        return entries

    @staticmethod
    def _is_plain_file(properties: Dict[str, str]) -> bool:
        """Not a folder and not a link."""
        windows_marks, _space, unix_marks = properties.get("Attributes", "").partition(" ")
        return ("Path" in properties and properties.get("Size", "").isdigit() and properties.get("Folder") != "+"
                and "D" not in windows_marks and not unix_marks.startswith(("d", "l"))
                and not properties.get("Symbolic Link"))

    @staticmethod
    def _entry(properties: Dict[str, str]) -> PackedEntry:
        checksum = properties.get("CRC", "")
        return PackedEntry(properties["Path"], int(properties["Size"]), int(checksum, 16) if checksum else None,
                           properties.get("Encrypted") == "+")

    @staticmethod
    def _why_not_opened(errors: str) -> str:
        if "encrypted archive" in errors or "Wrong password" in errors:
            return "it is locked with a password"
        return "7-Zip can't open it (it is damaged, or no such archive)"


class NameList:
    """Names given to 7-Zip in a file, for there can be more of them than fit on a command line."""

    def __init__(self, names: Iterable[str]) -> None:
        # 7-Zip drops spaces at either end of a line, but not inside quotation marks.
        lines = "".join(f'"{name}"\n' for name in names)
        handle, self._path = tempfile.mkstemp(prefix="names-", suffix=".txt")
        with os.fdopen(handle, "wb") as file:
            file.write(lines.encode("utf-8", "surrogateescape"))

    @property
    def switch(self) -> str:
        return f"-i@{self._path}"

    def __enter__(self) -> "NameList":
        return self

    def __exit__(self, *_) -> None:
        os.unlink(self._path)


class SevenZip:
    """The program itself."""
    # The official one first: many Linux systems have a 7-Zip of their own whose .rar part is left out. (Not p7zip's
    # "7za" and "7zr", which open fewer kinds.)
    PROGRAMS = ("7zz", "7z")
    ENDINGS = (".rar", ".7z")
    # Text in UTF-8; "*" and "?" in names are plain letters; no questions, and a password that surely is wrong,
    # so that a locked archive is refused and not asked about.
    ALWAYS = ("-sccUTF-8", "-scsUTF-8", "-spd", "-y", "-bd", "-p-")

    def __init__(self, program: Path, should_stop: Optional[Callable[[], bool]] = None) -> None:
        """should_stop: is asked while the program works; True ends it with SevenZipStopped."""
        self.program = Path(program)
        self.should_stop = should_stop
        self._unpacks_rar: Optional[bool] = None

    @classmethod
    def installed(cls) -> Optional["SevenZip"]:
        """The one on this computer's PATH; None when it has none."""
        found = next(filter(None, map(shutil.which, cls.PROGRAMS)), None)
        return cls(Path(found)) if found else None

    def open(self, path: Path) -> SevenZipArchive:
        """Nothing is read yet."""
        return SevenZipArchive(self, path)

    def run(self, command: str, *switches: str, archive: Optional[Path] = None) -> ProgramOutput:
        # after "--" nothing is a switch, whatever the archive is called
        return ProgramOutput([str(self.program), command, *self.ALWAYS, *switches, "--"]
                             + ([str(archive)] if archive else []), self.should_stop)

    @property
    def unpacks_rar(self) -> bool:
        """Whether it can take files out of a .rar. A 7-Zip without that part still lists one."""
        if self._unpacks_rar is None:
            with self.run("i") as output:
                text = output.read().decode("utf-8", "replace")
            # its list of codecs has lines like "0  D  40305 Rar5"
            self._unpacks_rar = any(line.split()[-1:] == ["Rar5"] for line in text.partition("Codecs:")[2].splitlines())
        return self._unpacks_rar
