"""Archives, and archives in archives, as the converters see them."""
import io
import tempfile
import unittest
import zipfile
import zlib
from pathlib import Path
from typing import Dict, Iterable, Iterator, List, Optional, Tuple

from c3w.converters.errors import ConversionError, ImportEnded
from c3w.converters.safety_limits import SafetyLimits
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.archive_source import ArchiveSource
from c3w.converters.sources.packed_source import PackedSource
from c3w.converters.sources.source_file import SourceFile
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.unpacked_files import UnpackedFiles
from c3w.seven_zip import PackedEntry, SevenZipError, SevenZipStopped


def zipped(files: Dict[str, bytes]) -> bytes:
    """A .zip of these files."""
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as archive:
        for name, contents in files.items():
            archive.writestr(name, contents)
    return data.getvalue()


# How such files start (tables/file_kinds.json).
RAR, SEVEN_ZIP = b"Rar!\x1a\x07\x01\0", b"7z\xbc\xaf\x27\x1c"


class MadeUpArchive:
    """What SevenZipArchive does, from the memory, with a note of what 7-Zip would have been started for."""

    def __init__(self, files: Dict[str, bytes], locked: Iterable[str] = (), damaged: Iterable[str] = ()) -> None:
        self.files, self.damaged = files, set(damaged)
        self.entries = [PackedEntry(name, len(data), zlib.crc32(data), name in locked) for name, data in files.items()]
        self.starts: List[List[str]] = []          # the names it was started with, in the archive's order
        self.unpacked: List[str] = []              # the files that came out, over all starts
        self.is_running = False

    def unpack(self, names: Iterable[str]) -> Iterator[Tuple[PackedEntry, Optional[bytes]]]:
        names = set(names)
        wanted = [entry for entry in self.entries if entry.name in names and not entry.is_locked]
        self.starts.append([entry.name for entry in wanted])
        self.is_running = True
        try:
            for entry in wanted:
                self.unpacked.append(entry.name)
                yield entry, None if entry.name in self.damaged else self.files[entry.name]
        finally:
            self.is_running = False


class MadeUpSevenZip:
    """A 7-Zip whose archives are all the same."""

    def __init__(self, archive: MadeUpArchive, unpacks_rar: bool = True) -> None:
        self.archive, self.unpacks_rar = archive, unpacks_rar
        self.opened: List[bytes] = []
        self.should_stop = None

    def open(self, path: Path) -> MadeUpArchive:
        self.opened.append(path.read_bytes())
        return self.archive


class PackedSourceTest(unittest.TestCase):
    FILES = {name: name.encode() * 10 for name in ("a.png", "b.png", "c.png", "d.png", "e.png")}

    def source(self, archive: MadeUpArchive, most_kept_bytes: int = 1000) -> List[SourceFile]:
        unpacked = UnpackedFiles(archive)
        unpacked.MOST_KEPT_BYTES = most_kept_bytes
        return list(PackedSource("pack.rar", lambda: unpacked).files(lambda path: path.endswith(".png")))

    def test_seven_zip_is_started_once_for_all_files(self):
        archive = MadeUpArchive(self.FILES)
        files = self.source(archive)
        self.assertEqual([file.path for file in files], ["pack.rar/" + name for name in self.FILES])
        self.assertEqual([file.read() for file in files], list(self.FILES.values()))
        self.assertEqual((archive.starts, archive.is_running), ([list(self.FILES)], False))

    def test_files_come_only_as_they_are_asked_for(self):
        archive = MadeUpArchive(self.FILES)
        files = self.source(archive)
        self.assertEqual((files[0].read_head(2), files[0].read()), (b"a.", self.FILES["a.png"]))
        self.assertEqual((archive.unpacked, archive.is_running), (["a.png"], True))

    def test_only_the_expected_files_are_unpacked_whatever_their_order(self):
        archive = MadeUpArchive(self.FILES)
        files = {file.name: file for file in self.source(archive)}
        for name in ("d.png", "a.png", "e.png"):
            files[name].expect()
        self.assertEqual([files[name].read() for name in ("d.png", "a.png", "e.png")],
                         [self.FILES[name] for name in ("d.png", "a.png", "e.png")])
        self.assertEqual(archive.starts, [["a.png", "d.png", "e.png"]])

    def test_only_so_much_is_kept_and_what_was_dropped_is_unpacked_again(self):
        archive = MadeUpArchive(self.FILES)
        files = self.source(archive, most_kept_bytes=100)              # two files of 50 bytes
        for number in (3, 2, 0, 1, 4):                                 # d; c is kept; a was dropped; b, e come behind it
            self.assertEqual(files[number].read(), list(self.FILES.values())[number])
        self.assertEqual(archive.starts, [["d.png", "e.png"], ["c.png", "d.png", "e.png"], list(self.FILES)])

    def test_a_locked_or_damaged_file_is_said_so_and_the_others_are_read(self):
        locked, damaged, whole = self.source(MadeUpArchive({name: self.FILES[name] for name in ("a.png", "b.png", "c.png")},
                                                           locked=["a.png"], damaged=["b.png"]))
        with self.assertRaisesRegex(ConversionError, "locked with a password"):
            locked.read()
        with self.assertRaisesRegex(ConversionError, "damaged"):
            damaged.read()
        self.assertEqual(whole.read_head(3), b"c.p")

    def test_what_seven_zip_says_reaches_the_player_and_a_stop_ends_the_import(self):
        for raised, expected in ((SevenZipError("it is locked"), ConversionError), (SevenZipStopped(), ImportEnded)):
            def open_archive():
                raise raised
            with self.assertRaises(expected):
                list(PackedSource("pack.rar", open_archive).files(lambda path: True))

    def test_an_archive_in_another_is_expected_with_its_files(self):
        around = MadeUpArchive({"a.zip": zipped({"1.png": b"1"}), "b.png": b"b", "c.zip": zipped({"2.png": b"2"}),
                                "d.png": b"d", "e.zip": zipped({"3.png": b"3"})})
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, "pack.rar").write_bytes(RAR)
            with ArchiveOpener(lambda: MadeUpSevenZip(around)) as archives:
                files = list(SourceFinder(Path(folder), lambda path: path.endswith(".png"), archives=archives).files())
                self.assertEqual([file.path for file in files], [f"pack.rar/{path}" for path in (
                    "a.zip/1.png", "b.png", "c.zip/2.png", "d.png", "e.zip/3.png")])
                needed = files[:4]
                for file in needed:
                    file.expect()
                self.assertEqual([file.read() for file in needed], [b"1", b"b", b"2", b"d"])
        self.assertEqual(around.starts, [["a.zip", "c.zip", "e.zip"],                      # for the lists of the archives
                                         ["b.png", "c.zip", "d.png"]])          # for the files; a.zip was still kept
        self.assertFalse(around.is_running)

    def test_an_archive_in_volumes_is_opened_by_its_first(self):
        names = ("pack.rar", "pack.part1.rar", "pack.part01.RAR", "pack.part2.rar", "pack.part10.rar", "pack.7z", "a.png")
        self.assertEqual([name for name in names if PackedSource.is_archive(Path(name))],
                         ["pack.rar", "pack.part1.rar", "pack.part01.RAR", "pack.7z"])


class ArchiveOpenerTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.seven_zip = MadeUpSevenZip(MadeUpArchive({"Ice/camo.png": b"ice"}))

    def put(self, name: str, data: bytes) -> Path:
        path = self.folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def find(self, picked: Path, get_seven_zip=None):
        finder = SourceFinder(picked, lambda path: path.endswith(".png"),
                              archives=ArchiveOpener(get_seven_zip or (lambda: self.seven_zip)))
        return {file.path: file for file in finder.files()}, finder.refused

    def test_unsafe_names_are_left_out(self):
        self.put("pack.zip", zipped({"images/a.png": b"a", "/outside.png": b"b", "../up.png": b"c",
                                     "C:/drive.png": b"b", "c:drive.png": b"b", "\\\\server\\share\\a.png": b"b",
                                     "images/readme.md": b"d"}))
        files, refused = self.find(self.folder)
        self.assertEqual((list(files), refused), (["pack.zip/images/a.png"], []))

    def test_only_a_games_own_archives_count_as_a_games(self):
        for name in ("iw_07.iwd", "pak0.pk3", "pack.zip"):
            self.put(name, zipped({"a.png": b"a"}))
        self.put("text.zip", b"no archive at all")
        files, _refused = self.find(self.folder)
        self.assertEqual({path: file.archive for path, file in files.items()},
                         {"iw_07.iwd/a.png": "iw_07.iwd", "pak0.pk3/a.png": "pak0.pk3", "pack.zip/a.png": None})
        self.assertFalse(ArchiveSource.is_archive(self.folder / "text.zip"))

    def test_archives_in_archives_are_looked_into(self):
        innermost = zipped({"end.png": b"end", "deeper.zip": zipped({"too deep.png": b"x"})})
        self.put("pack.zip", zipped({"a.png": b"a", "maps/iw_1.iwd": zipped({"b.png": b"b", "c.zip": innermost})}))
        files, refused = self.find(self.folder)
        self.assertEqual({path: file.read() for path, file in files.items()},
                         {"pack.zip/a.png": b"a", "pack.zip/maps/iw_1.iwd/b.png": b"b",
                          "pack.zip/maps/iw_1.iwd/c.zip/end.png": b"end"})
        self.assertEqual(refused, [("pack.zip/maps/iw_1.iwd/c.zip/deeper.zip", "too deep, in an archive inside others")])
        self.assertEqual(files["pack.zip/maps/iw_1.iwd/b.png"].archive, "pack.zip/maps/iw_1.iwd")

    def test_several_archives_in_one_are_read_in_any_order(self):
        self.put("all.zip", zipped({f"pack_{number}.zip": zipped({"a.png": b"%d" % number}) for number in range(4)}))
        files, _refused = self.find(self.folder)
        for number in (3, 0, 2, 2, 1):
            self.assertEqual(files[f"all.zip/pack_{number}.zip/a.png"].read(), b"%d" % number)

    def test_a_picked_archive_has_the_paths_of_the_folder_it_unpacks_to(self):
        archive = self.put("My camos.zip", zipped({"Ice/camo.png": b"ice"}))
        self.put("My camos/Ice/camo.png", b"ice")
        for picked in (archive, self.folder / "My camos"):
            (file,) = self.find(picked)[0].values()
            self.assertEqual((file.path, file.pack), ("Ice/camo.png", "My camos"))

    def test_a_rar_is_read_by_seven_zip_wherever_it_lies(self):
        self.put("loose.rar", RAR + b"1")
        self.put("pack.zip", zipped({"inside.rar": RAR + b"2"}))
        files, refused = self.find(self.folder)
        self.assertEqual({path: file.read() for path, file in files.items()},
                         {"loose.rar/Ice/camo.png": b"ice", "pack.zip/inside.rar/Ice/camo.png": b"ice"})
        self.assertEqual((self.seven_zip.opened, refused), ([RAR + b"1", RAR + b"2"], []))

    def test_without_a_fitting_seven_zip_the_player_is_told_why(self):
        self.put("a.rar", RAR)
        self.put("b.7z", SEVEN_ZIP)
        self.put("c.png", b"c")
        files, refused = self.find(self.folder, lambda: None)
        self.assertEqual(list(files), ["c.png"])
        self.assertEqual([name for name, why in refused if "needs 7-Zip" in why], ["a.rar", "b.7z"])
        self.seven_zip.unpacks_rar = False
        files, refused = self.find(self.folder)
        self.assertEqual(sorted(files), ["b.7z/Ice/camo.png", "c.png"])
        self.assertIn("can't unpack .rar", dict(refused)["a.rar"])

    def test_hidden_files_are_left_out_unless_picked(self):
        self.put("Ice/.preview.png", b"x")
        self.put("Ice/camo.png", b"x")
        self.put("pack.zip", zipped({"Gold/.preview.png": b"x", "Gold/camo.png": b"x"}))
        self.assertEqual(sorted(self.find(self.folder)[0]), ["Ice/camo.png", "pack.zip/Gold/camo.png"])
        self.assertEqual(list(self.find(self.folder / "Ice" / ".preview.png")[0]), [".preview.png"])

    def test_a_list_that_is_too_long_is_cut(self):
        most, SafetyLimits.MOST_ARCHIVE_ENTRIES = SafetyLimits.MOST_ARCHIVE_ENTRIES, 2
        self.addCleanup(setattr, SafetyLimits, "MOST_ARCHIVE_ENTRIES", most)
        self.put("pack.zip", zipped({"a.png": b"a", "b.png": b"b", "c.png": b"c"}))
        self.assertEqual(len(self.find(self.folder)[0]), 2)


if __name__ == "__main__":
    unittest.main()
