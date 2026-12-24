"""Which 7-Zip the setup tool opens archives with. Nothing is downloaded here."""
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

from c3w import setup_tool_seven_zip
from c3w.setup_tool_seven_zip import SetupToolSevenZip, SevenZipError


class SetupToolSevenZipTest(unittest.TestCase):
    TOOLS = Path("tools")

    def get(self, own, is_windows=False, is_linux=False):
        """What it gives on a computer that has `own`, and which tools it downloaded."""
        downloaded = []

        def fetch(key, tools_folder, *_others):
            downloaded.append(key)
            return tools_folder / key

        module = setup_tool_seven_zip
        with mock.patch.object(module.SevenZip, "installed", return_value=own), \
                mock.patch.object(module, "SevenZip", wraps=module.SevenZip) as made, \
                mock.patch.object(module.deps, "fetch_portable", fetch), \
                mock.patch.object(module.deps, "fetch_windows_fallback", fetch), \
                mock.patch.object(module, "IS_WINDOWS", is_windows), mock.patch.object(module, "IS_LINUX", is_linux):
            made.installed = module.SevenZip.installed
            made.side_effect = lambda program: program
            return SetupToolSevenZip(self.TOOLS, None, None, threading.Event()).get(), downloaded

    def test_the_computers_own_is_used_when_it_opens_everything(self):
        own = SimpleNamespace(unpacks_rar=True)
        self.assertEqual(self.get(own, is_linux=True), (own, []))

    def test_else_the_official_one_is_fetched(self):
        for own in (None, SimpleNamespace(unpacks_rar=False)):
            with self.subTest(own=own):
                self.assertEqual(self.get(own, is_linux=True), (self.TOOLS / "7zip-linux" / "7zz", ["7zip-linux"]))
                self.assertEqual(self.get(own, is_windows=True), (self.TOOLS / "7zip-win" / "7z.exe", ["7zip-win"]))

    def test_where_there_is_none_to_fetch_the_own_one_does_what_it_can(self):
        own = SimpleNamespace(unpacks_rar=False)
        self.assertEqual(self.get(own), (own, []))
        self.assertEqual(self.get(None), (None, []))

    def test_one_that_does_not_start_is_as_good_as_none(self):
        class Broken:
            @property
            def unpacks_rar(self):
                raise SevenZipError("7z can't be started")

        self.assertEqual(self.get(Broken(), is_linux=True)[1], ["7zip-linux"])


if __name__ == "__main__":
    unittest.main()
