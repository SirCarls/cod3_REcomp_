"""[win-builds] 2026-11-24 Tests for tools/make_release.py's choice of files.

The release left out bro/src/input/ and COD_3_WAW_Setup-tool/data/ (gamepad database, insignia list): every folder
named input/ or data/ was skipped at any depth, though only the top-level ones hold a user's discs and settings.
These tests build a small made-up project and check which files the release would take.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import importlib.util
import tempfile
import unittest
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
SCRIPT = PROJECT / "tools" / "make_release.py"


def load_make_release():
    spec = importlib.util.spec_from_file_location("make_release_under_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


@unittest.skipUnless(SCRIPT.is_file(), "tools/make_release.py is not next to the setup tool")
class MakeReleaseFilesTest(unittest.TestCase):
    KEPT = [
        "bro/src/input/bro_pad.c",
        "docs/CLASSES.md",
        "COD_3_WAW_Setup-tool/data/input/gamecontrollerdb.txt",
        "COD_3_WAW_Setup-tool/data/insignia_textures.txt",
        "COD_3_WAW_Setup-tool/recomp/menus/cod3/pause_options.toml",
        "COD_3_WAW_Setup-tool/recomp/generated/rexglue.cmake",
        "COD_3_WAW_Setup-tool/recomp/config/game.toml",
    ]
    LEFT_OUT = [
        "input/my_disc.txt",               # the user's discs
        "data/notes.txt",
        "output/game.txt",                 # builds, logs, work files
        "work/tools/x.txt",
        "dev/scratch.txt",
        "config/settings.json",            # the setup tool's own settings
        "COD_3_WAW_Setup-tool/recomp/assets/menus/cod3/pause_options.toml",  # disc data beside the recomp
        "COD_3_WAW_Setup-tool/recomp/generated/cod3_init.cpp",
        "bro/build/out.txt",               # build output at any depth
        "engine/target/debug/x.txt",
        "tools/__pycache__/x.pyc",
        "docs/ORACLES.md",                 # pages for work on this project only
        "docs/CLASSES-TOOLS.md",
        "docs/SEAMLESS-SWAP.md",
        "docs/CLOCK_EFFECTS_AUDIT.md",
    ]

    def test_chooses_source_and_leaves_out_user_data(self):
        make_release = load_make_release()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for rel in self.KEPT + self.LEFT_OUT:
                path = root / rel
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("made-up file\n", encoding="utf-8")
            make_release.ROOT = root
            chosen = {p.relative_to(root).as_posix() for p in make_release.files_to_copy()}
        for rel in self.KEPT:
            self.assertIn(rel, chosen, f"the release must take {rel}")
        for rel in self.LEFT_OUT:
            self.assertNotIn(rel, chosen, f"the release must leave out {rel}")


if __name__ == "__main__":
    unittest.main()
