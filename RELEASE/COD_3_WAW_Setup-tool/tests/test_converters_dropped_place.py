"""What a dropped shortcut or link stands for."""
import struct
import tempfile
import unittest
from pathlib import Path

from c3w.camos_gloves import Sources
from c3w.converters.sources.dropped_place import DroppedPlace
from c3w.converters.sources.windows_shortcut import WindowsShortcut


class MadeShortcut:
    """A .lnk file's bytes, as Windows writes the parts that are read."""

    def __init__(self, local: str = "", relative: str = "", unicode_paths: bool = False) -> None:
        self.local, self.relative, self.unicode_paths = local, relative, unicode_paths

    def data(self) -> bytes:
        flags = 0x80 | (0x01 | 0x02 if self.local else 0) | (0x08 if self.relative else 0)
        header = WindowsShortcut.MARK + struct.pack("<I", flags) + bytes(0x4C - 24)
        body = b""
        if self.local:
            body += struct.pack("<H", 4) + b"\x02\x00\x00\x00"          # an id list, skipped over
            body += self._link_info()
        if self.relative:
            body += struct.pack("<H", len(self.relative)) + self.relative.encode("utf-16-le")
        return header + body + bytes(4)

    def _link_info(self) -> bytes:
        size = 0x24 if self.unicode_paths else 0x1C
        narrow = (self.local.encode("cp1252", errors="replace")) + b"\0"
        parts = narrow + b"\0"                                          # the path, then an empty rest
        offsets = (0, size, 0, size + len(narrow))
        wide = b""
        if self.unicode_paths:
            start = size + len(parts)
            wide = self.local.encode("utf-16-le") + b"\0\0" + b"\0\0"
            offsets += (start, start + len(wide) - 2)
        total = size + len(parts) + len(wide)
        return struct.pack("<3I", total, size, 0x01) + struct.pack(f"<{len(offsets)}I", *offsets) + parts + wide


class DroppedPlaceTest(unittest.TestCase):
    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name).resolve()
        self.game = self.folder / "World at War"
        self.game.mkdir()

    def _shortcut(self, name: str, made: MadeShortcut) -> Path:
        file = self.folder / name
        file.write_bytes(made.data())
        return file

    def test_a_folder_is_itself(self) -> None:
        self.assertEqual(self.game, DroppedPlace(self.game).real())

    def test_a_link_stands_for_its_target(self) -> None:
        link = self.folder / "link"
        try:
            link.symlink_to(self.game, target_is_directory=True)
        except OSError:
            self.skipTest("no links here")
        self.assertEqual(self.game, DroppedPlace(link).real())

    def test_a_link_that_leads_nowhere_or_round_in_a_ring(self) -> None:
        link, one, two = self.folder / "gone", self.folder / "one", self.folder / "two"
        try:
            link.symlink_to(self.folder / "not there")
            one.symlink_to(two)
            two.symlink_to(one)
        except OSError:
            self.skipTest("no links here")
        self.assertIsNone(DroppedPlace(link).real())
        self.assertIsNone(DroppedPlace(one).real())

    def test_a_windows_shortcut(self) -> None:
        for made in (MadeShortcut(local=str(self.game)), MadeShortcut(local=str(self.game), unicode_paths=True),
                     MadeShortcut(relative=self.game.name)):
            with self.subTest(made=made.__dict__):
                self.assertEqual(self.game, DroppedPlace(self._shortcut("Game.lnk", made)).real())

    def test_a_shortcut_to_a_shortcut(self) -> None:
        first = self._shortcut("first.lnk", MadeShortcut(local=str(self.game)))
        second = self._shortcut("second.LNK", MadeShortcut(local=str(first)))
        self.assertEqual(self.game, DroppedPlace(second).real())

    def test_a_shortcut_that_leads_nowhere_or_to_itself(self) -> None:
        gone = self._shortcut("gone.lnk", MadeShortcut(local=str(self.folder / "not there")))
        itself = self._shortcut("itself.lnk", MadeShortcut(local=str(self.folder / "itself.lnk")))
        self.assertIsNone(DroppedPlace(gone).real())
        self.assertIsNone(DroppedPlace(itself).real())

    def test_a_damaged_shortcut_is_left_out(self) -> None:
        good = MadeShortcut(local=str(self.game), unicode_paths=True).data()
        file = self.folder / "damaged.lnk"
        for length in range(0, len(good), 3):                            # cut off at many places
            file.write_bytes(good[:length])
            self.assertIn(DroppedPlace(file).real(), (None, self.game))
        for at in range(len(good)):                                      # every byte turned over, one at a time
            file.write_bytes(good[:at] + bytes([good[at] ^ 0xFF]) + good[at + 1:])
            DroppedPlace(file).real()                                    # anything but an error

    def test_a_shortcut_whose_path_begins_among_its_numbers(self) -> None:
        good = MadeShortcut(local=str(self.game)).data()
        link_info = 0x4C + 2 + 4
        for place in (0, 4, 0x1B):
            wrong = bytearray(good)
            struct.pack_into("<I", wrong, link_info + 16, place)          # where the path is said to begin
            file = self.folder / "wrong.lnk"
            file.write_bytes(wrong)
            self.assertIsNone(DroppedPlace(file).real())

    def test_a_folder_named_like_a_shortcut(self) -> None:
        folder = self.folder / "odd.lnk"
        folder.mkdir()
        self.assertIsNone(DroppedPlace(folder).real())


class TakeInTest(unittest.TestCase):
    """What the pool makes of a drop."""

    def setUp(self) -> None:
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        folder = Path(folder.name).resolve()
        self.game = folder / "World at War"
        self.game.mkdir()
        (folder / "output" / "data" / "cod3").mkdir(parents=True)
        self.shortcut = folder / "World at War.lnk"
        self.shortcut.write_bytes(MadeShortcut(local=str(self.game)).data())
        self.sources = Sources(folder / "output")

    def test_the_same_game_twice_goes_in_once(self) -> None:
        added, note = self.sources.take_in([self.game, self.shortcut])
        self.assertEqual(([self.game], ""), (added, note))
        added, note = self.sources.take_in([self.shortcut])
        self.assertEqual(([self.game], "Already in the pool: World at War."), (added, note))
        self.assertEqual([self.game], self.sources.places())

    def test_what_leads_nowhere_is_said_and_the_rest_goes_in(self) -> None:
        added, note = self.sources.take_in([self.game.parent / "gone.lnk", self.game])
        self.assertEqual([self.game], added)
        self.assertIn("gone.lnk", note)
        self.assertEqual([self.game], self.sources.places())


if __name__ == "__main__":
    unittest.main()
