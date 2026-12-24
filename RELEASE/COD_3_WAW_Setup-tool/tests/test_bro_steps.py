"""The build steps a version of Big Red One's port asks for (c3w/bro_steps.py), and what the build makes of them."""
import dataclasses
import json
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "COD_3_WAW_Setup-tool"))

from c3w import bro, bro_mp                     # noqa: E402
from c3w.bro_steps import KNOWN, BuildSteps      # noqa: E402
from c3w.common import SetupError                # noqa: E402

ALL = [one.name for one in KNOWN]


class MadeUpPort:
    """A project folder with nothing but a port that asks for some steps and has some headers."""

    def __init__(self, folder, asked, headers=()):
        self.folder = Path(folder)
        (self.folder / "bro/config").mkdir(parents=True)
        (self.folder / "bro/src/runtime").mkdir(parents=True)
        if asked is not None:
            (self.folder / "bro/config/build_steps.json").write_text(json.dumps(asked), encoding="utf-8")
        for name in headers:
            (self.folder / "bro/src/runtime" / name).touch()

    def layout(self):
        return bro.layout(self.folder / "out", self.folder / "work", self.folder)

    def multiplayer_layout(self):
        lay = self.layout()
        return bro_mp.MpLayout(*(getattr(lay, f.name) for f in dataclasses.fields(bro.Layout)))


class BuildStepsTest(unittest.TestCase):
    HEADERS = [one.header for one in KNOWN if one.header]

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)

    def port(self, asked, headers=()):
        return MadeUpPort(self.folder.name, asked, headers)

    def names(self, lay):
        return [command[0].name for command in bro.lift_passes(lay)]

    def test_an_older_port_gets_no_passes_and_no_multiplayer(self):
        lay = self.port({"lift_passes": [], "multiplayer": False}).layout()
        self.assertEqual((self.names(lay), lay.steps.multiplayer), ([], False))

    def test_the_newest_port_gets_all_in_their_order(self):
        port = self.port({"lift_passes": ALL[::-1], "multiplayer": True}, self.HEADERS)
        self.assertEqual(self.names(port.layout()), [name + ".py" for name in ALL])
        self.assertEqual(self.names(port.multiplayer_layout()), ["guest_round.py", "rdata_constants.py"])
        self.assertEqual(bro.lift_passes(port.layout())[0][1:], ["--strict"])
        self.assertIn("--keep", bro.lift_passes(port.layout())[-1])

    def test_a_pass_whose_header_the_port_lacks_stops_the_build(self):
        lay = self.port({"lift_passes": ["script_globals"], "multiplayer": False}).layout()
        with self.assertRaisesRegex(SetupError, "bro_script_globals.h"):
            bro.lift_passes(lay)

    def test_a_pass_the_tool_does_not_know_stops_the_build(self):
        lay = self.port({"lift_passes": ["from_the_future"], "multiplayer": False}).layout()
        with self.assertRaisesRegex(SetupError, "from_the_future.*newer than the tool"):
            bro.lift_passes(lay)

    def test_a_port_that_says_nothing_or_nonsense_stops_the_build(self):
        with self.assertRaisesRegex(SetupError, "build_steps.json"):
            BuildSteps.of(self.port(None).folder / "bro")
        for asked in ([], {"lift_passes": []}, {"lift_passes": "all", "multiplayer": True}):
            (Path(self.folder.name) / "bro/config/build_steps.json").write_text(json.dumps(asked), encoding="utf-8")
            with self.assertRaisesRegex(SetupError, "needs"):
                BuildSteps.of(Path(self.folder.name) / "bro")

    def test_the_port_in_this_copy(self):
        """Its own file is right: every pass it asks for is here, with its header."""
        lay = bro.layout(Path(self.folder.name), Path(self.folder.name), REPO)
        for command in bro.lift_passes(lay):
            self.assertTrue(command[0].is_file(), command[0])


if __name__ == "__main__":
    unittest.main()
