"""Big Red One's multiplayer program (c3w/bro_mp.py). [bro1-native1] 2026-12-15"""
import re
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from c3w import bro, bro_mp, bro_windows, fh  # noqa: E402


class Notes:
    def __init__(self):
        self.lines = []

    def warn(self, text):
        self.lines.append(text)

    info = step = warn


def lay(root: Path) -> bro.Layout:
    return bro.Layout(root / "repo", root / "out" / "bro", root / "work" / "bro", root / "work" / "tools")


class Layouts(unittest.TestCase):
    def setUp(self):
        self.lay = lay(Path("/x"))
        self.lift, self.port = bro_mp.layouts(self.lay)

    def test_nothing_is_shared_with_the_campaign(self):
        for name in ("xbe", "analysis_json", "gen", "recomp_out", "stamp", "source_stamp", "xboxrecomp", "build",
                     "lift_cache", "exe", "exe_windows", "seeds", "stand_ins"):
            self.assertNotEqual(getattr(self.lay, name), getattr(self.lift, name), name)

    def test_the_patches_are_the_campaigns(self):
        self.assertEqual(self.lay.patches, self.lift.patches)

    def test_programs_lie_side_by_side(self):
        self.assertEqual(self.lay.exe.parent, self.port.exe.parent)
        self.assertEqual(self.port.exe_windows.name, "bromp.exe")      # bro_relaunch.c: the name plus "mp"

    def test_the_compile_takes_the_translated_sources(self):
        self.assertEqual(self.port.bro_src, self.lay.work / "mp" / "port" / "tree" / "bro")
        self.assertIn("-DBRO_MP=ON", self.port.cmake_extra)
        self.assertEqual(self.lay.cmake_extra, [])

    def test_steps_name_their_own_program(self):
        command = bro.step_command("xbe_parser", self.lift, Path("python"))
        self.assertTrue(command[-1].endswith("codmp_xboxf_analysis.json"))
        command = bro.step_command("xbe_parser", self.lay, Path("python"))
        self.assertTrue(command[-1].endswith("default_analysis.json"))      # as before: kept lift caches stay good


class Discs(unittest.TestCase):
    def build(self, data):
        with tempfile.TemporaryDirectory() as d:
            disc = Path(d) / "disc"
            disc.mkdir()
            if data is not None:
                (disc / "CODMP_XBOXF.XBE").write_bytes(data)
            log = Notes()
            done = bro_mp.build_and_install(None, lay(Path(d)), types.SimpleNamespace(kind="folder", path=disc), None,
                                            Path("python"), None, log, None)
            return done, " ".join(log.lines)

    def test_no_program_on_the_disc(self):
        done, said = self.build(None)
        self.assertFalse(done)
        self.assertIn("no codmp_xboxf.xbe", said)

    def test_another_discs_program(self):
        done, said = self.build(b"another")
        self.assertFalse(done)
        self.assertIn("Collector's Edition", said)
        self.assertIn("campaign isn't affected", said)

    def test_known_programs_are_on_the_listed_discs(self):
        lists = "".join(p.read_text(encoding="utf-8") for p in bro.DISC_MD5_DIR.glob("bro_*.tsv"))
        for md5 in bro_mp.KNOWN_MP:
            self.assertRegex(lists, md5 + r"\t\d+\tcodmp_xboxf\.xbe")


class OtherDiscs(unittest.TestCase):
    """The same code at other addresses (bro_mp.MOVES, tools/bro_decomp/mp_move.py)."""

    def setUp(self):
        self.project = bro.project_root()
        if not (self.project / "tools" / "bro_decomp" / "mp_move.py").is_file():
            self.skipTest("no tools/bro_decomp beside the tool")
        sys.path.insert(0, str(self.project / "tools" / "bro_decomp"))
        import mp_move
        sys.path.pop(0)
        self.mp_move = mp_move

    def test_every_listed_disc_has_its_program(self):
        for name in bro.DISC_LISTS.values():
            text = (bro.DISC_MD5_DIR / f"{name}.tsv").read_text(encoding="utf-8")
            self.assertIn(re.search(r"(\w{32})\t\d+\tcodmp_xboxf\.xbe", text).group(1), bro_mp.KNOWN_MP)

    def test_the_port_says_rightly_whether_it_has_multiplayer(self):
        port = self.project / "bro"
        has_it = bro.BuildSteps.of(port).multiplayer
        self.assertEqual((port / "config" / "mp" / "seed_functions.json").is_file(), has_it)
        self.assertEqual("option(BRO_MP" in (port / "CMakeLists.txt").read_text(encoding="utf-8"), has_it)

    def test_the_tables_cover_every_seed(self):
        folder = self.project / "bro" / "config" / "mp"
        if not bro.BuildSteps.of(self.project / "bro").multiplayer:
            self.assertFalse(folder.exists())   # a port without the multiplayer program has no tables for it
            return
        for name in set(bro_mp.MOVES.values()):
            with tempfile.TemporaryDirectory() as d:
                self.mp_move.move_seeds(folder / "seed_functions.json", Path(d) / "seeds.json",
                                        self.mp_move.read_moves(folder / name))

    def test_what_moves_and_what_stays(self):
        moves = self.mp_move.Moves([(0x11000, 0x20000, 0), (0x180000, 0x190000, 0x30)])
        missing = set()
        text = "sub_0018760C_lifted(); x = 0x0018760Cu; y = 0x00011000; z = 0x00400100u; /* 0x00300000 */ w = 0x18760C;"
        self.assertEqual(self.mp_move.move_text(text, moves, missing),
                         "sub_0018763C_lifted(); x = 0x0018763Cu; y = 0x00011000; z = 0x00400100u; /* 0x00300000 */ "
                         "w = 0x18760C;")
        self.assertEqual(missing, set())
        self.mp_move.move_text("sub_00300000();", moves, missing)
        self.assertEqual(missing, {"sub_00300000"})

    def test_a_moved_disc_has_seeds_of_its_own(self):
        lift = bro_mp.layouts(lay(Path("/x")))[0]
        moved = bro_mp.MovedMpLayout(lift.repo, lift.out, lift.work, lift.tools)
        self.assertNotEqual(lift.seeds, moved.seeds)
        self.assertEqual(lift.gen, moved.gen)


class Sodium(unittest.TestCase):
    def test_only_big_red_one_asks_for_it(self):
        class Nothing:
            @staticmethod
            def capture(cmd, **kw):
                return 1, ""
        root = Path("/x")
        folders = (root / "repo", root / "out", root / "work", root / "work" / "tools")
        for layout, multiplayer, asked in ((bro.Layout, True, True), (bro.Layout, False, False),
                                           (fh.Layout, True, False)):
            with mock.patch.object(bro.Layout, "steps", bro.BuildSteps((), multiplayer)):
                keys = [i.key for i in bro.downloads(layout(*folders), bro.Tools(), Nothing(), False)]
            self.assertEqual("bro-libsodium" in keys, asked, layout)

    def test_same_version_and_hash_as_cmake(self):
        cmake = bro.project_root() / "xplat" / "cmake" / "Libsodium.cmake"
        if not cmake.is_file():
            self.skipTest("no xplat/ beside the tool")
        text = cmake.read_text(encoding="utf-8")
        sodium = bro_windows.DOWNLOADS["bro-libsodium"]
        self.assertEqual(re.search(r'LIBSODIUM_SHA256 "(\w+)"', text).group(1), sodium.file.sha256)
        self.assertEqual(re.search(r'LIBSODIUM_VERSION "([\d.]+)"', text).group(1), sodium.release.version)


if __name__ == "__main__":
    unittest.main()
