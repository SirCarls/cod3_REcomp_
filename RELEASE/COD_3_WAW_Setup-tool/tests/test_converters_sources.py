"""Where a search goes and where it stops, on made-up folders."""
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from c3w.converters.sources.drive_borders import DriveBorders
from c3w.converters.sources.folder_source import FolderSource
from c3w.converters.sources.game_folders import GameFolders
from c3w.converters.sources.source_finder import SourceFinder


class FolderTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def put(self, *paths: str) -> None:
        for path in paths:
            (self.folder / path).parent.mkdir(parents=True, exist_ok=True)
            (self.folder / path).touch()


class JunctionTest(FolderTest):
    """Windows' links to folders, which older versions of Python enter like folders."""

    def test_it_is_not_followed(self):
        import os
        from types import SimpleNamespace
        self.put("game/a.png", "game/round/b.png")
        real = os.lstat

        def as_windows_tells_it(path, *arguments, **named):
            facts = real(path, *arguments, **named)
            if Path(path).name != "round":
                return facts
            names = [name for name in dir(facts) if name.startswith("st_")]
            return SimpleNamespace(st_reparse_tag=FolderSource.JUNCTION, **{name: getattr(facts, name) for name in names})

        with mock.patch("os.lstat", as_windows_tells_it):
            files = [file.path for file in SourceFinder(self.folder / "game", lambda path: path.endswith(".png")).files()]
        self.assertEqual(["a.png"], files)


class OtherDrivesTest(FolderTest):
    """Drives that are mounted in the picked folder are not the player's pick."""

    def setUp(self):
        super().setUp()
        self.put("games/a.png", "games/my drive/b.png", "games/my drive/windows/c.png", "games/packs/d.png")

    def with_mounted(self, *places: str):
        """Makes the search believe that drives are mounted at these places."""
        mounts = self.folder / "mounts"
        mounts.write_text("".join(f"36 25 8:1 / {self.folder / place} rw - ext4 /dev/made_up rw\n"
                                  .replace("my drive", "my\\040drive") for place in places))
        return mock.patch.object(DriveBorders, "MOUNT_LIST", mounts)

    def paths(self, source: FolderSource):
        return [file.path for _path, file in source.files()]

    def test_a_mounted_drive_is_left_alone_and_named(self):
        source = FolderSource(self.folder / "games")
        with self.with_mounted("games/my drive"):
            self.assertEqual(self.paths(source), ["a.png", "packs/d.png"])
        self.assertEqual(source.other_drives, ["my drive"])

    def test_a_mounted_drive_is_not_even_asked_who_it_is(self):
        asked = []
        drive_of = DriveBorders._drive_of

        def ask(place):
            asked.append(place)
            return drive_of(place)

        with self.with_mounted("games/my drive"), mock.patch.object(DriveBorders, "_drive_of", side_effect=ask):
            self.paths(FolderSource(self.folder / "games"))
        self.assertTrue(asked)
        self.assertFalse([place for place in asked if "my drive" in str(place)])

    def test_a_system_without_the_list_tells_drives_apart_by_their_number(self):
        with mock.patch.object(DriveBorders, "MOUNT_LIST", self.folder / "no such list"), \
                mock.patch.object(DriveBorders, "_drive_of", side_effect=lambda place: 2 if "my drive" in place else 1):
            source = FolderSource(self.folder / "games")
            self.assertEqual(self.paths(source), ["a.png", "packs/d.png"])
        self.assertEqual(source.other_drives, ["my drive"])

    def test_what_cannot_be_told_counts_as_another_drive(self):
        with mock.patch.object(DriveBorders, "MOUNT_LIST", self.folder / "no such list"), \
                mock.patch.object(DriveBorders, "_drive_of", side_effect=lambda place: None):
            self.assertEqual(self.paths(FolderSource(self.folder / "games")), ["a.png"])

    def test_the_picked_folder_itself_can_be_a_drive(self):
        with self.with_mounted("games/my drive"):
            self.assertEqual(self.paths(FolderSource(self.folder / "games" / "my drive")), ["b.png", "windows/c.png"])

    def test_a_picked_link_is_followed_but_its_drives_are_known_by_their_real_place(self):
        (self.folder / "link").symlink_to(self.folder / "games")
        with self.with_mounted("games/my drive"):
            self.assertEqual(self.paths(FolderSource(self.folder / "link")), ["a.png", "packs/d.png"])

    def test_the_player_is_told(self):
        finder = SourceFinder(self.folder / "games", lambda path: True)
        with self.with_mounted("games/my drive"):
            self.assertEqual(len(list(finder.files())), 2)
        self.assertEqual([what for what, _why in finder.refused], ["my drive"])

    def test_games_on_other_drives_are_not_looked_for(self):
        self.put("games/my drive/BlackOps.exe", "games/waw/CoDWaW.exe")
        with self.with_mounted("games/my drive"):
            self.assertEqual([game.title for _folder, game in GameFolders([self.folder / "games"]).found],
                             ["Call of Duty: World at War"])


class BesideTest(FolderTest):
    """A model picked on its own needs its pictures, which lie beside it."""

    def files(self, picked: str, wants_beside=lambda path: path.endswith(".png")):
        finder = SourceFinder(self.folder / picked, lambda path: path.endswith((".semodel", ".zip")), wants_beside)
        return sorted(file.path for file in finder.files())

    def test_pictures_beside_it_and_in_its_picture_folders(self):
        self.put("out/arms.semodel", "out/other.semodel", "out/a.png", "out/_images/skin/b.png", "out/x/y/z/deep.png",
                 "above.png")
        self.assertEqual(self.files("out/arms.semodel"), ["_images/skin/b.png", "a.png", "arms.semodel"])
        self.assertEqual(self.files("out/arms.semodel", wants_beside=None), ["arms.semodel"])

    def test_a_picked_folder_has_everything_in_it_already(self):
        self.put("out/arms.semodel", "out/a.png", "above.png")
        self.assertEqual(self.files("out"), ["arms.semodel"])


if __name__ == "__main__":
    unittest.main()
