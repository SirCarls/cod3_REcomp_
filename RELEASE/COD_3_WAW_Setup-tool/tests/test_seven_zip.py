"""7-Zip as this tool uses it. These tests make small archives with the 7-Zip of the computer they run on; where there is
none they are skipped."""
import random
import subprocess
import tempfile
import unittest
from pathlib import Path

from c3w.seven_zip import PackedEntry, SevenZip, SevenZipError, SevenZipStopped

INSTALLED = SevenZip.installed()


class ArchiveMaker:
    """Files with made-up contents, and archives of them."""
    # What people call their files. (No name that Windows can't have.)
    NAMES = ("a.txt", "Camo Packs/BoneCrusher´s Pack/x [1] (2).iwi", "- dash/-x.png", "~~-gcamo&~-rc~9a.iwi",
             "Ägypten/日本.dds", "empty.bin", "@at.txt", "deep/deep/deep/end.png")

    def __init__(self, folder: Path) -> None:
        self.folder, self.files = folder, folder / "files"
        numbers = random.Random(7)
        self.contents = {name: b"" if name == "empty.bin" else numbers.randbytes(1000 + 7777 * place)
                         for place, name in enumerate(self.NAMES)}
        for name, data in self.contents.items():
            (self.files / name).parent.mkdir(parents=True, exist_ok=True)
            (self.files / name).write_bytes(data)

    def make(self, archive_name: str, *switches: str) -> Path:
        path = self.folder / archive_name
        subprocess.run([str(INSTALLED.program), "a", "-mx=1", *switches, "--", str(path), "."], cwd=self.files,
                       check=True, stdout=subprocess.DEVNULL, stdin=subprocess.DEVNULL)
        return path


@unittest.skipUnless(INSTALLED, "there is no 7-Zip on this computer")
class SevenZipTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.maker = ArchiveMaker(Path(folder.name))

    def names_in(self, path: Path):
        return sorted(entry.name.replace("\\", "/") for entry in INSTALLED.open(path).entries)

    def test_it_lists_and_reads_files_whatever_they_are_called(self):
        for solid in ("on", "off"):
            path = self.maker.make(f"-pack {solid}.7z", f"-ms={solid}")
            self.assertEqual(self.names_in(path), sorted(self.maker.NAMES))
            archive = INSTALLED.open(path)
            read = archive.read([entry.name for entry in archive.entries])
            self.assertEqual({name.replace("\\", "/"): data for name, data in read.items()}, self.maker.contents)

    def test_it_reads_some_of_the_files(self):
        archive = INSTALLED.open(self.maker.make("pack.7z"))
        self.assertEqual(archive.read(["a.txt", "@at.txt", "not in it"]),
                         {name: self.maker.contents[name] for name in ("a.txt", "@at.txt")})
        self.assertEqual(archive.read([]), {})

    def test_locked_files_are_listed_but_not_read(self):
        archive = INSTALLED.open(self.maker.make("locked.7z", "-psecret"))
        self.assertTrue(all(entry.is_locked for entry in archive.entries if entry.size))
        self.assertNotIn("a.txt", archive.read(["a.txt"]))

    def test_what_cannot_be_opened_is_refused_in_plain_words(self):
        with self.assertRaisesRegex(SevenZipError, "locked with a password"):
            INSTALLED.open(self.maker.make("hidden.7z", "-psecret", "-mhe=on")).entries
        (self.maker.folder / "text.7z").write_bytes(b"no archive at all")
        for name in ("text.7z", "missing.7z"):
            with self.assertRaisesRegex(SevenZipError, "can't open it"):
                INSTALLED.open(self.maker.folder / name).entries

    def test_after_a_damaged_file_the_others_are_still_read(self):
        path = self.maker.make("damaged.7z", "-ms=off", "-mx=0")
        data = bytearray(path.read_bytes())
        data[data.index(self.maker.contents["- dash/-x.png"][:64]) + 100] ^= 0xFF
        path.write_bytes(data)
        archive = INSTALLED.open(path)
        read = archive.read([entry.name for entry in archive.entries])
        self.assertEqual({name.replace("\\", "/"): data for name, data in read.items()},
                         {name: data for name, data in self.maker.contents.items() if name != "- dash/-x.png"})

    def test_it_ends_when_told(self):
        with self.assertRaises(SevenZipStopped):
            SevenZip(INSTALLED.program, lambda: True).open(self.maker.make("pack.7z")).entries


class WithoutSevenZipTest(unittest.TestCase):
    def test_a_program_that_is_not_there_is_said_so(self):
        with self.assertRaisesRegex(SevenZipError, "doesn't start"):
            SevenZip(Path("/no such folder/7zz")).open(Path("pack.7z")).entries

    def test_a_file_is_whole_when_size_and_checksum_say_so(self):
        entry = PackedEntry("a", 3, 0x352441C2, False)
        self.assertTrue(entry.is_whole(b"abc"))
        self.assertFalse(entry.is_whole(b"abd") or entry.is_whole(b"ab"))
        self.assertTrue(PackedEntry("a", 3, None, False).is_whole(b"abd"))


if __name__ == "__main__":
    unittest.main()
