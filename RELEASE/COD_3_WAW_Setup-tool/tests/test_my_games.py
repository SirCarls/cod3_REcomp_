"""Tests for c3w/my_games/: discs, map packs and updates told by what is in them. Made-up files only; no game data."""
import dataclasses
import hashlib
import os
import struct
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from test_addons import make_package  # noqa: E402

from c3w import addons, bro, common, disc_files, x360_ports  # noqa: E402
from c3w.my_games import disc_recogniser  # noqa: E402
from c3w.my_games.catalog import GameCatalog  # noqa: E402
from c3w.my_games.file_headers import NotThatKind, PackageHeader, XexTitle  # noqa: E402
from c3w.my_games.file_recogniser import FileRecogniser  # noqa: E402
from c3w.my_games.finder import Finder  # noqa: E402
from c3w.my_games.findings import FoundDisc, FoundPack, FoundPcPatch, FoundUpdate, NotUsable  # noqa: E402
from c3w.my_games.known_archives import KnownArchives  # noqa: E402
from c3w.my_games.pack_installers import PackInstallers  # noqa: E402
from c3w.my_games.packed_file import SevenZipSource  # noqa: E402
from c3w.my_games.shelf import Shelf  # noqa: E402
from c3w.my_games.waw_packages import WawPackage, WawPackages  # noqa: E402
from c3w.my_games.wording import GOOD, WARN, GameWords, LookWords, joined  # noqa: E402

TOOL_GAMES = ("cod3", "cod2", "cod4", "waw", "bro", "fh")
COD3, COD2, WAW, BRO = GameCatalog.COD3, GameCatalog.COD2, GameCatalog.WAW, GameCatalog.BIG_RED_ONE


class MadeUp:
    """Small files with the right headers and nothing of a game."""

    @staticmethod
    def program(title_id: int, extra: bytes = b"") -> bytes:
        head = bytearray(0x100)
        head[:4] = b"XEX2"
        struct.pack_into(">I", head, 0x14, 2)
        struct.pack_into(">IIII", head, 0x18, 0x00010100, 0, 0x00040006, 0x80)
        struct.pack_into(">I", head, 0x80 + 12, title_id)
        return bytes(head) + extra

    @staticmethod
    def xbox_program(title: str, extra: bytes = b"") -> bytes:
        data = bytearray(0x1000)
        data[:4] = b"XBEH"
        struct.pack_into("<I", data, 0x104, 0x10000)
        struct.pack_into("<I", data, 0x118, 0x10180)
        name = title.encode("utf-16-le")[:80]
        data[0x18C:0x18C + len(name)] = name
        return bytes(data) + extra

    @staticmethod
    def package(title_id: int, content_type: int = 2, content_id: str = "00" * 20, name: str = "Test") -> bytes:
        head = bytearray(0xA000)
        head[:4] = b"LIVE"
        head[0x32C:0x340] = bytes.fromhex(content_id)
        struct.pack_into(">I", head, 0x344, content_type)
        struct.pack_into(">I", head, 0x360, title_id)
        text = name.encode("utf-16-be")
        head[0x411:0x411 + len(text)] = text
        return bytes(head)

    @staticmethod
    def image(files: dict) -> bytes:
        """A disc image with `files` ({name: bytes}) at its top."""
        sector = 2048
        names, table, places, next_sector = sorted(files), bytearray(), [], 34
        for name in names:
            places.append(len(table))
            row = struct.pack("<HHIIBB", 0, 0, next_sector, len(files[name]), 0x20, len(name)) + name.encode()
            table += row + b"\0" * (-len(row) % 4)
            next_sector += -(-len(files[name]) // sector) or 1
        for number in range(len(names) - 1):
            struct.pack_into("<H", table, places[number] + 2, places[number + 1] // 4)
        image = bytearray(next_sector * sector)
        start = 32 * sector
        image[start:start + 20] = image[start + 0x7EC:start + 0x7EC + 20] = b"MICROSOFT*XBOX*MEDIA"
        struct.pack_into("<II", image, start + 20, 33, len(table))
        image[33 * sector:33 * sector + len(table)] = table
        place = 34
        for name in names:
            image[place * sector:place * sector + len(files[name])] = files[name]
            place += -(-len(files[name]) // sector) or 1
        return bytes(image)


class Case(unittest.TestCase):
    COD3_PROGRAMS = {key: MadeUp.program(COD3.title_id, key.encode())
                     for key in ("usa_europe", "germany", "europe_fr_es_it", "japan")}

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        discs = tuple(disc_files.Disc(key, key, hashlib.sha1(program).hexdigest())
                      for key, program in self.COD3_PROGRAMS.items())
        buildable = {disc.xex_sha1: disc.name for disc in discs if disc.key != "japan"}
        for patch in (mock.patch.object(disc_files, "DISCS", discs),
                      mock.patch.object(disc_recogniser, "KNOWN_XEX", buildable)):
            patch.start()
            self.addCleanup(patch.stop)
        self.catalog = GameCatalog(TOOL_GAMES)

    def write(self, name: str, data: bytes) -> Path:
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return path

    def zip(self, name: str, files: dict) -> Path:
        path = self.root / name
        with zipfile.ZipFile(path, "w") as archive:
            for inner, data in files.items():
                archive.writestr(inner, data)
        return path

    def look(self, *picked, **options) -> list:
        return list(Finder(self.recogniser(), **options).look(picked or [self.root]))

    def recogniser(self) -> FileRecogniser:
        no_seven_zip = SevenZipSource(lambda: None, lambda: None)
        return FileRecogniser(self.catalog, no_seven_zip, KnownArchives(self.catalog))

    def look_at_one(self, path: Path):
        found = self.look(path)
        self.assertEqual(len(found), 1, found)
        return found[0]


class HeaderTests(unittest.TestCase):
    def test_a_programs_title(self):
        self.assertEqual(XexTitle.read(MadeUp.program(0x415607E1)), 0x415607E1)

    def test_a_damaged_program_never_ends_in_another_error(self):
        whole = MadeUp.program(0x415607E1)
        for data in (b"", b"XEX2", whole[:0x20], whole[:0x84], b"MZ" + whole[2:], b"XEX2" + b"\xff" * 200):
            with self.assertRaises(NotThatKind):
                XexTitle.read(data)

    def test_a_package(self):
        header = PackageHeader.read(MadeUp.package(0x415607E1, 0xB0000, "AB" * 20, "Update #3"))
        self.assertEqual((header.title_id, header.content_type, header.content_id, header.display_name),
                         (0x415607E1, PackageHeader.TITLE_UPDATE, "AB" * 20, "Update #3"))
        for data in (b"", b"LIVE", b"PK\3\4" + bytes(0xA000)):
            with self.assertRaises(NotThatKind):
                PackageHeader.read(data)


class DiscTests(Case):
    def test_cod3_as_image_and_as_folder_whatever_its_name(self):
        image = self.write("holiday photos.iso", MadeUp.image({"default.xex": self.COD3_PROGRAMS["germany"]}))
        self.write("copied/DEFAULT.XEX", self.COD3_PROGRAMS["usa_europe"])
        german, usa = self.look_at_one(image), self.look_at_one(self.root / "copied")
        self.assertEqual((german.game, german.release, german.usable), (COD3, "German", True))
        self.assertEqual((usa.game, usa.release, usa.usable), (COD3, "USA/Europe", True))

    def test_the_program_itself_picked_means_its_folder(self):
        program = self.write("copied/default.xex", self.COD3_PROGRAMS["usa_europe"])
        self.assertEqual(self.look_at_one(program).path, program.parent)

    def test_the_japanese_disc_is_named_but_cant_be_built(self):
        found = self.look_at_one(self.write("a.iso", MadeUp.image({"default.xex": self.COD3_PROGRAMS["japan"]})))
        self.assertEqual((found.release, found.usable), ("Japanese", False))

    def test_the_disc_a_port_was_made_from(self):
        program = MadeUp.program(COD2.title_id, b"the known one")
        port = x360_ports.PORTS["cod2"]
        known = x360_ports.Program("cod2", "default.xex", hashlib.sha1(program).hexdigest(), "Campaign")
        changed = {**x360_ports.PORTS, "cod2": dataclasses.replace(port, programs=(known,))}
        with mock.patch.object(x360_ports, "PORTS", changed):
            found = self.look_at_one(self.write("a.iso", MadeUp.image({"default.xex": program})))
        self.assertEqual((found.game, found.usable), (COD2, True))

    def test_another_release_and_another_game(self):
        other = self.look_at_one(self.write("a.iso", MadeUp.image({"default.xex": MadeUp.program(WAW.title_id)})))
        self.assertEqual((other.game, other.usable), (WAW, False))
        mw2 = self.look_at_one(self.write("b.iso", MadeUp.image({"default.xex": MadeUp.program(0x41560817)})))
        self.assertIsInstance(mw2, NotUsable)
        self.assertIn("Modern Warfare 2", mw2.what)
        self.assertIsInstance(self.look_at_one(self.write(
            "c.iso", MadeUp.image({"default.xex": MadeUp.program(0x12345678)}))), NotUsable)

    def test_the_original_xbox(self):
        program = MadeUp.xbox_program("Call of Duty 2: Big Red One", b"germany")
        checksum = hashlib.md5(program).hexdigest()
        with mock.patch.dict(bro.KNOWN_XBE, {checksum: "Big Red One (Germany)"}):
            found = self.look_at_one(self.write("a.iso", MadeUp.image({"default.xbe": program})))
        self.assertEqual((found.game, found.usable), (BRO, True))
        unknown = self.look_at_one(self.write("b.iso", MadeUp.image({"default.xbe": program})))
        self.assertEqual((unknown.game, unknown.usable), (BRO, False))
        other = self.look_at_one(self.write("c.iso", MadeUp.image({
            "default.xbe": MadeUp.xbox_program("Spider-Man 2")})))
        self.assertIn("Spider-Man 2", other.why)

    def test_an_image_that_isnt_one(self):
        self.assertIsInstance(self.look_at_one(self.write("a.iso", b"\0" * 100000)), NotUsable)

    def test_every_known_release_of_big_red_one_has_a_name(self):
        self.assertEqual(set(bro.KNOWN_XBE), set(disc_recogniser.XboxDiscs.BIG_RED_ONE_RELEASES))


class PackageTests(Case):
    CHAMPS = COD3.packs[0]

    def test_a_pack_loose_and_zipped(self):
        data = MadeUp.package(COD3.title_id, content_id=self.CHAMPS.content_id)
        for path in (self.write("anything", data), self.zip("download.zip", {"x/y/BE28": data, "readme.txt": b"hi"})):
            found = self.look_at_one(path)
            self.assertEqual((found.game, found.name, found.known, found.path), (COD3, "Champs", True, path))

    def test_a_pack_nobody_listed_keeps_its_own_name(self):
        found = self.look_at_one(self.write("a", MadeUp.package(COD3.title_id, name="Home made")))
        self.assertEqual((found.name, found.known), ("Home made", False))

    def test_updates_and_things_without_use(self):
        self.assertIsInstance(self.look_at_one(self.write("a", MadeUp.package(COD3.title_id, 0xB0000))), FoundUpdate)
        for number, (title, kind, said) in enumerate(((COD3.title_id, 0x9000, "avatar"), (1, 0xD0000, "arcade"),
                                                      (0x415608CB, 2, "Modern Warfare 3"),
                                                      (0x41560855, 2, "Black Ops"), (1, 2, "another game"))):
            found = self.look_at_one(self.write(f"b{number}", MadeUp.package(title, kind)))
            self.assertIsInstance(found, NotUsable)
            self.assertIn(said, found.what)

    def test_packed_files_need_seven_zip(self):          # with one: test_packed_discs.py
        for path in (self.write("a.7z", b"7z\xbc\xaf\x27\x1c" + bytes(40000)), self.write("b", b"Rar!\x1a\x07\0"),
                     self.zip("c.zip", {"disc.iso": bytes(50000)})):
            found = self.look_at_one(path)
            self.assertIsInstance(found, NotUsable)
            self.assertIn("7-Zip", found.why)

    def test_a_zip_in_a_zip(self):
        self.assertIn("Unpack it first", self.look_at_one(self.zip("d.zip", {"inner.zip": bytes(50000)})).why)

    def test_a_damaged_zip(self):
        self.assertIn("damaged", self.look_at_one(self.write("a.zip", b"PK\3\4" + b"\1" * 50000)).what)

    def test_a_cut_off_package(self):
        self.assertIn("cut-off", self.look_at_one(self.write("a", b"LIVE" + bytes(100))).what)

    def test_a_pc_patch(self):
        found = self.look_at_one(self.write("CoDWaW-1.5-1.6-PatchSetup.exe", b"MZ"))
        self.assertEqual((type(found), found.title), (FoundPcPatch, "Patch 1.6 + Map Pack 3"))


class FinderTests(Case):
    def test_a_folder_with_everything_mixed(self):
        self.write("discs/a.iso", MadeUp.image({"default.xex": self.COD3_PROGRAMS["usa_europe"]}))
        self.write("copied/default.xex", self.COD3_PROGRAMS["germany"])
        self.write("copied/sp/extra", MadeUp.package(COD3.title_id))       # the disc's own file, not another find
        self.write("deep/er/pack", MadeUp.package(COD2.title_id, content_id=COD2.packs[1].content_id))
        self.write("notes.txt", b"nothing")
        kinds = sorted(type(found).__name__ for found in self.look())
        self.assertEqual(kinds, ["FoundDisc", "FoundDisc", "FoundPack"])

    def test_a_picked_file_without_use_is_named_but_one_in_a_folder_isnt(self):
        note = self.write("notes.txt", b"nothing")
        self.assertIsInstance(self.look_at_one(note), NotUsable)
        self.assertEqual(self.look(), [])

    def test_links_arent_followed(self):
        outside = self.root / "outside"
        self.write("outside/pack", MadeUp.package(COD3.title_id))
        picked = self.root / "picked"
        picked.mkdir()
        try:
            os.symlink(outside, picked / "folder")
            os.symlink(outside / "pack", picked / "file")
        except OSError:
            self.skipTest("links can't be made here")
        self.assertEqual(self.look(picked), [])

    def test_another_drive_isnt_entered(self):
        self.write("picked/other drive/pack", MadeUp.package(COD3.title_id))
        self.write("picked/pack", MadeUp.package(COD2.title_id))
        with mock.patch("c3w.my_games.finder.DriveBorders") as borders:
            borders.return_value.is_another_drive = lambda folder: folder.name == "other drive"
            found = self.look(self.root / "picked")
        self.assertEqual([finding.game for finding in found], [COD2])

    def test_what_the_tool_made_is_left_out(self):
        self.write("games/output/assets/default.xex", self.COD3_PROGRAMS["usa_europe"])
        output = self.root / "games" / "output"
        self.assertEqual(self.look(self.root / "games", leave_out=[output]), [])
        self.assertIsInstance(self.look(output / "assets", leave_out=[output])[0], NotUsable)

    def test_it_can_be_stopped(self):
        self.write("a", b"x")
        stop = threading.Event()
        stop.set()
        with self.assertRaises(common.Cancelled):
            self.look(cancel=stop)

    def test_one_file_that_fails_doesnt_end_the_look(self):
        self.write("a", MadeUp.package(COD3.title_id))
        self.write("b", MadeUp.package(COD2.title_id))
        recogniser = self.recogniser()
        whole = recogniser.recognise

        def fails_on_a(path, *others):
            if path.name == "a":
                raise MemoryError("too big")
            return whole(path, *others)
        with mock.patch.object(recogniser, "recognise", fails_on_a):
            found = list(Finder(recogniser).look([self.root]))
        self.assertEqual([type(finding) for finding in found], [NotUsable, FoundPack])

    def test_a_file_that_is_gone(self):
        self.assertIsInstance(self.look(self.root / "gone.iso")[0], NotUsable)


class ShelfTests(Case):
    def disc(self, release: str, rank: int, problem: str = "", name: str = "") -> FoundDisc:
        path = self.write(name or f"{release}.iso", b"x")
        return FoundDisc(path, COD3, release, release, rank, problem)

    def test_the_best_disc_first_and_one_of_each(self):
        german, usa, japan = self.disc("German", 2), self.disc("USA/Europe", 0), self.disc("Japanese", 3, "no")
        shelf = Shelf([japan, german, usa, self.disc("German", 2, name="copy.iso")])
        self.assertEqual([disc.release for disc in shelf.discs(COD3)], ["USA/Europe", "German", "Japanese"])
        self.assertEqual(shelf.best_disc(COD3), usa)
        self.assertEqual(shelf.discs(COD3)[1].path, german.path)

    def test_a_moved_disc_takes_the_place_of_the_one_that_is_gone(self):
        first = self.disc("German", 2)
        shelf = Shelf([first])
        first.path.unlink()
        moved = self.disc("German", 2, name="moved.iso")
        self.assertEqual(shelf.add([moved]), [moved])
        self.assertEqual(shelf.discs(COD3), [moved])

    def test_missing_packs_leave_out_the_weapons(self):
        shelf = Shelf([FoundPack(self.root / "x", WAW, WAW.packs[1].content_id, "Map Pack 1", True)])
        self.assertTrue(GameWords(WAW, shelf).packs(frozenset(), True).text.endswith(
            "Not found: Makin, Map Pack 2 and Map Pack 3."))

    def test_what_is_remembered(self):
        disc = self.disc("German", 2)
        shelf = Shelf([disc, NotUsable(self.root / "x", "a", "b"), FoundUpdate(self.root / "y", COD3)])
        self.assertEqual(shelf.files_to_remember(), [disc.path])


class WordingTests(Case):
    def pack(self, number: int) -> FoundPack:
        pack = COD3.packs[number]
        return FoundPack(self.root / pack.name, COD3, pack.content_id, pack.name, True)

    def test_joined(self):
        self.assertEqual([joined(names) for names in ([], ["a"], ["a", "b"], ["a", "b", "c"])],
                         ["", "a", "a and b", "a, b and c"])

    def test_the_disc_line(self):
        words = GameWords(COD3, Shelf())
        self.assertEqual(words.disc(None).tone, WARN)
        good = words.disc(FoundDisc(self.root / "a.iso", COD3, "x", "German"))
        self.assertEqual((good.text, good.tone), ("Call of Duty 3 (German), ready to build.", GOOD))
        self.assertIn("World at War", words.disc(FoundDisc(self.root / "a.iso", WAW, "x", "")).text)

    def test_the_pack_line(self):
        words = GameWords(COD3, Shelf([self.pack(1)]))
        self.assertEqual(words.packs(frozenset(), True, "now").text, "Valor found, added now. Not found: Champs and "
                                                                     "Bravo.")
        self.assertIn("can't use it yet", words.packs(frozenset(), False).text)
        everything = words.packs(frozenset(pack.content_id for pack in COD3.packs), True)
        self.assertEqual((everything.text, everything.tone), ("Champs, Valor and Bravo are in the game.", GOOD))
        self.assertIn("works without them", GameWords(COD3, Shelf()).packs(frozenset(), True).text)
        self.assertEqual(GameWords(BRO, Shelf()).packs(frozenset(), False).text, "")

    def test_after_a_look(self):
        self.assertEqual(LookWords.after([self.pack(0), self.pack(1)]), "Found 2 map packs.")
        self.assertIn("Nothing", LookWords.after([NotUsable(self.root, "a", "b")]))


class CatalogTests(unittest.TestCase):
    def test_the_packs_are_the_ones_the_installer_knows(self):
        self.assertEqual({pack.content_id for pack in COD3.packs},
                         {known.package[:40] for known in addons.KNOWN_PACKS.values()})

        self.assertEqual({pack.kept_as for pack in WAW.packs},
                         {known.package_name[:40] for known in WawPackages.KNOWN.values()})

    def test_an_installed_pack_is_found_by_its_content_id(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)
            for known in addons.KNOWN_PACKS.values():
                (addons.userdata(output) / addons.CONTENT_DIR / addons.install_name(known)).mkdir(parents=True)
            addons._write_registry(output, [addons.Addon(
                id=addons.install_name(known), kind="map_pack", name=known.name, sha1="",
                folder=(addons.CONTENT_DIR / addons.install_name(known)).as_posix(), maps=[], files=0, bytes=0,
                installed="") for known in addons.KNOWN_PACKS.values()])
            installed = PackInstallers().for_game(COD3).installed(output)
        self.assertEqual(installed, frozenset(pack.content_id for pack in COD3.packs))


class WawPackTests(unittest.TestCase):
    """World at War's installer with a small made-up package in the place of Map Pack 1."""

    FILES = {"mp_kneedeep.ff": b"level", "dlcmappack1.id": b"1", "highmip/half_track_nrml_#0": b"picture",
             "SFX/boom.xma": b"sound"}

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.output = self.root / "output"
        (self.output / "waw").mkdir(parents=True)
        self.pack = WAW.packs[1]
        self.data = self.package(self.FILES)
        self.installer = PackInstallers().for_game(WAW)
        self.know(self.data)

    def package(self, files: dict) -> bytes:
        data = bytearray(make_package(files, title=WAW.title_id))
        data[0x32C:0x340] = bytes.fromhex(self.pack.content_id)
        return bytes(data)

    def know(self, data: bytes) -> None:
        known = {hashlib.sha1(data).hexdigest(): WawPackage("Map Pack 1", self.pack.content_id + "41", len(data),
                                                            ("mp_kneedeep",))}
        patch = mock.patch.object(WawPackages, "KNOWN", known)
        patch.start()
        self.addCleanup(patch.stop)

    def add(self, path: Path) -> None:
        self.installer.add([FoundPack(path, WAW, self.pack.content_id, "Map Pack 1", True)], self.output,
                           self.root / "scratch", threading.Event(), common.Log(sinks=[]))

    def content(self) -> Path:
        return self.output / "waw/userdata/0000000000000000/4156081C/00000002" / (self.pack.content_id + "41")

    def header(self) -> Path:
        return self.content().parents[1] / "Headers/00000002" / (self.pack.content_id + "41.header")

    def test_only_a_built_game_takes_packs(self):
        self.assertFalse(self.installer.is_built(self.output))
        common.write_json(self.output / "waw" / "waw.json", {"game": "waw"})
        self.assertTrue(self.installer.is_built(self.output))

    def test_add_from_a_zip_and_take_out_again(self):
        path = self.root / "download.zip"
        with zipfile.ZipFile(path, "w") as archive:
            archive.writestr("4156081C/pack", self.data)
        self.add(path)
        there = {str(file.relative_to(self.content()).as_posix()): file.read_bytes()
                 for file in self.content().rglob("*") if file.is_file()}
        self.assertEqual(there, self.FILES)
        header = self.header().read_bytes()
        self.assertEqual((header[0x140:0x144], len(header) >= 0x148), (bytes.fromhex("4156081C"), True))
        self.assertEqual(self.installer.installed(self.output), {self.pack.content_id})
        self.assertEqual(list((self.root / "scratch").iterdir()), [])          # the copy out of the zip is gone
        self.add(path)                                                         # again: the same, once
        self.assertEqual(self.installer.installed(self.output), {self.pack.content_id})
        self.installer.remove(self.pack.content_id, self.output, common.Log(sinks=[]))
        self.assertEqual((self.content().exists(), self.header().exists()), (False, False))
        self.assertEqual(self.installer.installed(self.output), frozenset())

    def refused(self, data: bytes) -> None:
        path = self.root / "pack"
        path.write_bytes(data)
        with self.assertRaises(common.SetupError):
            self.add(path)
        self.assertFalse(self.content().exists())

    def test_what_is_refused(self):
        self.refused(self.data + b"changed")
        for files in ({**self.FILES, "run.exe": b"MZ"}, {"dlcmappack1.id": b"1"},
                      {**self.FILES, "highmip/deeper/file": b"x"}):
            data = self.package(files)
            self.know(data)
            self.refused(data)

    def test_a_stopped_copy_leaves_the_earlier_one(self):
        path = self.root / "pack"
        path.write_bytes(self.data)
        self.add(path)
        with mock.patch("c3w.stfs.StfsPackage.copy_file", side_effect=OSError("disk gone")):
            with self.assertRaises(OSError):
                self.add(path)
        self.assertTrue((self.content() / "mp_kneedeep.ff").is_file())
        self.assertEqual([entry.name for entry in self.content().parent.iterdir()], [self.content().name])


if __name__ == "__main__":
    unittest.main()
