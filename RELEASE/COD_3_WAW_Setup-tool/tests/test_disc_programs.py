"""Tests for c3w/disc_programs.py: which edition of a disc a program is from, what the game gets to read about it,
and the game folder after a change of disc. [portable-1221] 2026-12-22 Made-up discs; nothing is compiled.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
from __future__ import annotations

import hashlib
import re
import subprocess
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
PROJECT = TOOL.parent
sys.path.insert(0, str(TOOL))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from c3w import bro, bro_mp, disc_programs, pipeline, x360_ports  # noqa: E402
from c3w.common import Cancelled, Log  # noqa: E402
from test_logic_fixes import make_xiso  # noqa: E402

USA = "681724c40e250e584e6585dd903e05afa00a8634"
GERMANY = "52447cb4189bc4168e71324255e9e7acf5495eb8"
JAPAN = "44cbd1e1d4e6d2e6b3ca1fdb525713cca144a888"


def sha1(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def builds(program: str) -> set:
    return {e.sha1 for e in disc_programs.editions_of(program) if e.builds}


def names(program: str) -> list:
    return [e.name for e in disc_programs.editions_of(program)]


class KeptPort:
    """A port that a release may keep at an older version. One from before the disc check starts with any edition."""

    def __init__(self, folder: Path, *programs: str) -> None:
        self.programs = programs
        self.code = "\n".join(path.read_text(encoding="utf-8", errors="replace")
                              for path in sorted((folder / "src").rglob("*")) if path.suffix in (".c", ".cpp", ".h"))

    def checks_its_disc(self) -> bool:
        return "disc_program" in self.code


KEPT_PORTS = (KeptPort(PROJECT / "bro", "bro", "bromp"), KeptPort(PROJECT / "fh", "fh"),
              KeptPort(TOOL / "recomp_codclassic", "codclassic", "codclassicmp"))


class TableTests(unittest.TestCase):
    """The table says the same as the lists each build checks its disc with."""

    def test_call_of_duty_3(self):
        self.assertEqual(builds("cod3"), set(pipeline.KNOWN_XEX))
        self.assertEqual(builds("cod3mp"), set(pipeline.KNOWN_MP_XEX))

    def test_the_ports(self):
        for port in x360_ports.PORTS.values():
            for program in port.programs:
                self.assertEqual(builds(program.name), {program.sha1}, program.name)
                self.assertEqual({e.file for e in disc_programs.editions_of(program.name)}, {program.xex})

    def test_the_xbox_games(self):
        self.assertEqual(len(builds("bro")), len(bro.KNOWN_XBE))
        self.assertEqual(len(builds("bromp")), len(bro_mp.KNOWN_MP))
        self.assertEqual(sorted(names("bro")), sorted(names("bromp")))
        discs = (PROJECT / "fh" / "config" / "discs.tsv").read_text(encoding="utf-8").splitlines()[1:]
        self.assertEqual(len(builds("fh")), sum(1 for row in discs if row.split("\t")[2].strip()))
        self.assertEqual(len(names("fh")), len(discs))

    def test_no_checksum_twice(self):
        sums = [e.sha1 for e in disc_programs.editions()]
        self.assertEqual(len(sums), len(set(sums)))

    def test_every_program_has_a_title_and_reads_its_file(self):
        titles = (PROJECT / "xplat" / "include" / "xplat" / "game_title.h").read_text(encoding="utf-8")
        code = "\n".join([*(p.read_text(encoding="utf-8") for p in TOOL.glob("recomp*/src/*_app.cpp")),
                          *(port.code for port in KEPT_PORTS)])
        not_checked_yet = {"cod2", "cod2mp", "cod4", "cod4mp", "waw", "bo1", "bo1mp",   # they start with any edition
                           *(name for port in KEPT_PORTS if not port.checks_its_disc() for name in port.programs)}
        for program in {e.program for e in disc_programs.editions()}:
            self.assertIn(f'{{"{program}", ', titles)
            if program in not_checked_yet:
                continue
            self.assertRegex(code, rf'XPLAT_DISC_PROGRAM_FILE "(generated/)?{program}_disc_program\.inc"')


class TextTests(unittest.TestCase):
    def test_another_edition_is_named(self):
        text = disc_programs.other_edition("cod3", "default.xex", JAPAN)
        self.assertIn("This is Call of Duty 3 (Japan).", text)
        self.assertIn("The port builds from: Call of Duty 3 (USA, Europe); Call of Duty 3 (Germany);", text)

    def test_another_game_is_named(self):
        text = disc_programs.other_edition("cod4", "default.xex", USA)
        self.assertIn("This is Call of Duty 3 (USA, Europe), another game.", text)

    def test_an_unknown_file(self):
        text = disc_programs.other_edition("waw", "default.xex", "0" * 40)
        self.assertIn("isn't from an edition this tool knows, or it was changed or damaged", text)
        self.assertIn("SHA-1: " + "0" * 40, text)


class RecordTests(unittest.TestCase):
    def rows(self, text: str) -> list:
        return re.findall(r'\{"([0-9a-f]{40})", "([^"]*)", ([01])\}', text)

    def test_the_editions_with_the_same_code_fit(self):
        rows = self.rows(disc_programs.include_text("cod3", "default.xex", GERMANY))
        self.assertEqual(rows[0], (GERMANY, "Call of Duty 3 (Germany)", "1"))
        fits = {s: f for s, _, f in rows}
        self.assertEqual((fits[USA], fits[JAPAN]), ("1", "0"))

    def test_an_unknown_disc_fits_only_itself(self):
        rows = self.rows(disc_programs.include_text("cod3", "default.xex", "a" * 40))
        self.assertEqual([f for _, _, f in rows], ["1", "0", "0", "0", "0"])

    def test_the_file_is_left_alone_when_nothing_changed(self):
        with tempfile.TemporaryDirectory() as tmp:
            program = Path(tmp) / "default.xbe"
            program.write_bytes(b"a program")
            made = disc_programs.record("fh", Path(tmp), program)
            self.assertEqual(made.name, "fh_disc_program.inc")
            self.assertIn(sha1(b"a program"), made.read_text(encoding="utf-8"))
            with mock.patch.object(Path, "write_bytes", side_effect=AssertionError("written again")):
                disc_programs.record("fh", Path(tmp), program)
            program.write_bytes(b"another program")
            disc_programs.record("fh", Path(tmp), program)
            self.assertIn(sha1(b"another program"), made.read_text(encoding="utf-8"))

    def test_a_ports_record_lies_beside_its_own_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            for port in x360_ports.PORTS.values():
                for program in port.programs:
                    manifests = list((TOOL / port.template).glob(f"**/{program.name}_manifest.toml"))
                    self.assertEqual(len(manifests), 1, program.name)
                    own = manifests[0].parent.relative_to(TOOL / port.template)
                    work = Path(tmp) / port.id
                    (work / own / "generated").mkdir(parents=True, exist_ok=True)
                    (work / own / manifests[0].name).write_bytes(b"")
                    (work / program.asset_dir).mkdir(parents=True, exist_ok=True)
                    (work / program.asset_dir / program.xex).write_bytes(b"program")
                    x360_ports.PortPipeline._record_disc_program(SimpleNamespace(port_proj=work), program)
                    self.assertTrue((work / own / "generated" / f"{program.name}_disc_program.inc").is_file())


FIRST = {"default.xex": b"program one", "a.ff": b"first", "b.ff": b"same"}
SECOND = {"default.xex": b"program two", "a.ff": b"other", "b.ff": b"same"}   # every file as long as FIRST's


def contents(folder: Path) -> dict:
    return {p.relative_to(folder).as_posix(): p.read_bytes() for p in folder.rglob("*") if p.is_file()}


class ChangeOfDiscTests(unittest.TestCase):
    """The discs of one game share names and sizes: the game folder must never hold a mix of two."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.game = self.root / "game"

    def sources(self, files: dict) -> list:
        number = len(list(self.root.iterdir()))
        image, folder = self.root / f"disc{number}.iso", self.root / f"disc{number}"
        make_xiso(image, files)
        for name, data in files.items():
            (folder / name).parent.mkdir(parents=True, exist_ok=True)
            (folder / name).write_bytes(data)
        return [image, folder]

    def take(self, source: Path, again: bool, cancel=None) -> None:
        disc_programs.take_files(source, self.game, Log(), cancel or threading.Event(), "assets", again)

    def test_a_second_disc_replaces_every_file(self):
        for first, second in zip(self.sources(FIRST), self.sources(SECOND)):
            with self.subTest(source=first.suffix or "folder"):
                self.assertFalse(disc_programs.holds_another_disc(self.game, "default.xex", sha1(FIRST["default.xex"])))
                self.take(first, False)
                self.assertFalse(disc_programs.holds_another_disc(self.game, "default.xex", sha1(FIRST["default.xex"])))
                self.assertTrue(disc_programs.holds_another_disc(self.game, "default.xex", sha1(SECOND["default.xex"])))
                self.take(second, True)
                self.assertEqual(contents(self.game), SECOND)
                for path in self.game.iterdir():
                    path.unlink()

    def test_a_change_that_was_cut_off_starts_again(self):
        first, second = self.sources(FIRST)[0], self.sources(SECOND)[0]
        self.take(first, False)

        class AfterOneFile(threading.Event):
            asked = 0

            def is_set(self):
                self.asked += 1
                return self.asked > 3
        with self.assertRaises(Cancelled):
            self.take(second, True, AfterOneFile())
        self.assertTrue(disc_programs.holds_another_disc(self.game, "default.xex", sha1(SECOND["default.xex"])))

    def test_files_without_a_program_are_nobodys(self):
        self.game.mkdir()
        self.assertFalse(disc_programs.holds_another_disc(self.game, "default.xex", "0" * 40))
        (self.game / "a.ff").write_bytes(b"x")
        self.assertTrue(disc_programs.holds_another_disc(self.game, "default.xex", "0" * 40))


class XboxGamesTests(ChangeOfDiscTests):
    """The same for Big Red One and Finest Hour (bro.copy_files)."""

    def take(self, source: Path, again: bool, cancel=None) -> None:
        self.lay = SimpleNamespace(game=self.game)
        bro.copy_files(self.disc(source), self.lay, Log(), cancel or threading.Event())

    def disc(self, source: Path):
        data = self.programs[source]
        return SimpleNamespace(path=source, kind="folder" if source.is_dir() else "iso",
                               xbe_md5=hashlib.md5(data).hexdigest())

    def sources(self, files: dict) -> list:
        files = {name.replace(".xex", ".xbe"): data for name, data in files.items()}
        made = super().sources(files)
        self.programs = {**getattr(self, "programs", {}), **{s: files["default.xbe"] for s in made}}
        return made

    def test_a_second_disc_replaces_every_file(self):
        expected = {name.replace(".xex", ".xbe"): data for name, data in SECOND.items()}
        for first, second in zip(self.sources(FIRST), self.sources(SECOND)):
            with self.subTest(source=first.suffix or "folder"):
                self.take(first, False)
                self.take(second, True)
                self.assertEqual(contents(self.game), expected)
                for path in self.game.iterdir():
                    path.unlink()

    def test_a_change_that_was_cut_off_starts_again(self):
        first, second = self.sources(FIRST)[0], self.sources(SECOND)[0]
        self.take(first, False)
        real = bro.XisoImage.extract

        def only_the_first_part(image, *args, **options):
            real(image, *args, **options)
            raise Cancelled()
        with mock.patch.object(bro.XisoImage, "extract", only_the_first_part), self.assertRaises(Cancelled):
            self.take(second, True)
        self.assertIsNotNone(bro.another_disc_in(self.game, self.disc(second).xbe_md5))

    def test_files_only_the_earlier_disc_has_go(self):
        def listed(files):
            return {n.lower(): SimpleNamespace(path=n, size=len(d), md5=hashlib.md5(d).hexdigest())
                    for n, d in files.items()}
        self.game.mkdir()
        (self.game / "Old.ff").write_bytes(b"old")
        (self.game / "Changed.ff").write_bytes(b"mod")
        (self.game / "both.ff").write_bytes(b"both")
        lists = {"one": listed({"Old.ff": b"old", "Changed.ff": b"was", "both.ff": b"both"}),
                 "two": listed({"both.ff": b"both"})}
        with mock.patch.object(bro, "disc_list", lambda md5: lists.get(md5, {})):
            bro.drop_files_of("one", "unknown", self.game, Log())
            self.assertEqual(len(contents(self.game)), 3)
            bro.drop_files_of("one", "two", self.game, Log())
        self.assertEqual(sorted(contents(self.game)), ["Changed.ff", "both.ff"])


class MultiplayerCodeTests(unittest.TestCase):
    """tools/bro_decomp/mp_gen.py: what the C folder holds, with links and on a system that makes none."""

    def run_it(self, src: Path, out: Path, links: bool) -> None:
        table = src.parent / "rows.tsv"
        table.write_text("address\tname\n00011000\tfirst\n", encoding="utf-8")
        script = PROJECT / "tools" / "bro_decomp" / "mp_gen.py"
        no_links = "import os\ndef refuse(*a, **k): raise OSError('no links')\nos.symlink = refuse\n"
        code = (("" if links else no_links) + "import runpy, sys\n"
                f"sys.argv = [{str(script)!r}, {str(src)!r}, {str(table)!r}, {str(out)!r}]\n"
                f"runpy.run_path({str(script)!r}, run_name='__main__')\n")
        done = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_the_folder_with_and_without_links(self):
        for links in (True, False):
            with self.subTest(links=links), tempfile.TemporaryDirectory() as tmp:
                src, out = Path(tmp) / "src", Path(tmp) / "out"
                src.mkdir()
                (src / "recomp_funcs.h").write_text("void sub_00011000(void);\n#endif\n")
                (src / "recomp_0000.c").write_text("void sub_00011000(void)\n{}\n")
                (src / "recomp_0001.c").write_text("void sub_00012000(void)\n{}\n")
                (src / "bromp_disc_program.inc").write_text("one\n")
                self.run_it(src, out, links)
                self.assertIn("sub_00011000_lifted(void)", (out / "recomp_0000.c").read_text())
                self.assertEqual((out / "bromp_disc_program.inc").read_text(), "one\n")
                (src / "bromp_disc_program.inc").write_text("two\n")
                (src / "recomp_0001.c").unlink()
                self.run_it(src, out, links)
                self.assertEqual((out / "bromp_disc_program.inc").read_text(), "two\n")
                self.assertEqual(sorted(p.name for p in out.iterdir()),
                                 ["bromp_disc_program.inc", "recomp_0000.c", "recomp_funcs.h"])


if __name__ == "__main__":
    unittest.main()
