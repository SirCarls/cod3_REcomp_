"""Dropping files onto the window (c3w/drag_and_drop.py): the download's unpacking, which folder fits which computer,
and what the window is told and answers. The real drag from a file manager is tried by hand."""
import importlib.util
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

HAS_TK = importlib.util.find_spec("tkinter") is not None


@unittest.skipUnless(HAS_TK, "this Python has no tkinter")
class DropDownloadTest(unittest.TestCase):
    def setUp(self) -> None:
        from c3w import drag_and_drop
        self.module = drag_and_drop
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.download = drag_and_drop.DropDownload(self.folder / "tools")

    def package(self) -> Path:
        path = self.folder / "package.whl"
        with zipfile.ZipFile(path, "w") as archive:
            for name in ("tkinterdnd2/TkinterDnD.py", "tkinterdnd2/tkdnd/linux-x64/pkgIndex.tcl",
                         "tkinterdnd2/tkdnd/linux-x64/libtkdnd.so", "tkinterdnd2/tkdnd/win-x64/pkgIndex.tcl",
                         "tkinterdnd2/tkdnd/../../outside.txt", "tkinterdnd2/tkdnd//root.txt", "other/thing"):
                archive.writestr(name, "x")
        return path

    def fetch(self) -> None:
        with mock.patch.object(self.module.PinnedDownloader, "fetch", return_value=self.package()):
            self.download.fetch(mock.Mock(), mock.Mock())

    def test_only_the_libraries_are_unpacked(self) -> None:
        self.assertFalse(self.download.is_there())
        self.fetch()
        self.assertTrue(self.download.is_there())
        unpacked = sorted(path.relative_to(self.download.folder).as_posix()
                          for path in self.download.folder.rglob("*") if path.is_file())
        self.assertEqual([".complete", "linux-x64/libtkdnd.so", "linux-x64/pkgIndex.tcl", "win-x64/pkgIndex.tcl"],
                         unpacked)
        self.assertFalse((self.folder / "outside.txt").exists())
        self.assertFalse((self.folder / "tools" / "outside.txt").exists())

    def test_a_half_unpacked_one_is_fetched_again(self) -> None:
        self.fetch()
        (self.download.folder / ".complete").unlink()
        self.assertFalse(self.download.is_there())
        self.fetch()
        self.assertTrue(self.download.is_there())

    def test_the_folder_that_fits_this_computer(self) -> None:
        self.fetch()
        for system, machine, tk, expected in (("linux", "x86_64", "8.6.12", "linux-x64"),
                                              ("win32", "AMD64", "8.6.14", "win-x64"),
                                              ("linux", "x86_64", "9.0.1", None),
                                              ("linux", "riscv64", "8.6.12", None),
                                              ("freebsd14", "amd64", "8.6.12", None)):
            with mock.patch.object(self.module.sys, "platform", system), \
                    mock.patch.object(self.module.platform, "machine", return_value=machine):
                found = self.download.library_folder(tk)
            self.assertEqual(expected, found and found.name, (system, machine, tk))


class FakeTk:
    """The window's Tcl, as far as FileDrops uses it."""

    def __init__(self, fails_with: str = "") -> None:
        self.calls, self.fails_with = [], fails_with

    def call(self, *words):
        self.calls.append(words)
        if words[:2] == ("package", "require") and self.fails_with:
            import tkinter
            raise tkinter.TclError(self.fails_with)
        return "8.6.12"

    def splitlist(self, data: str) -> list:
        return [data] if data else []


@unittest.skipUnless(HAS_TK, "this Python has no tkinter")
class FileDropsTest(unittest.TestCase):
    def setUp(self) -> None:
        from c3w.drag_and_drop import FileDrops
        self.drops_of = FileDrops
        self.download = mock.Mock()
        self.download.library_folder.return_value = Path("/somewhere")

    def root(self, fails_with: str = ""):
        root = mock.Mock()
        root.tk = FakeTk(fails_with)
        root.after_idle = lambda work, *arguments: work(*arguments)
        return root

    def test_says_why_it_is_off(self) -> None:
        missing = 'couldn\'t load file "/t/libtkdnd.so": libXcursor.so.1: cannot open shared object file: No such file'
        for fails_with, why in ((missing, "this computer lacks a system library (libXcursor.so.1)"),
                                ("wrong ELF class: ELFCLASS64", "the part for it doesn't load here")):
            drops = self.drops_of(self.root(fails_with))
            self.assertEqual(why, drops.turn_on(self.download))
            self.assertFalse(drops.is_on)
        self.download.library_folder.return_value = None
        self.assertIn("this kind of computer", self.drops_of(self.root()).turn_on(self.download))

    def test_a_drop_is_answered_with_copy_so_nothing_is_moved_away(self) -> None:
        root = self.root()
        drops = self.drops_of(root)
        self.assertEqual("", drops.turn_on(self.download))
        widget, commands, taken = mock.Mock(), [], []
        widget.register = lambda work: commands.append(work) or f"command{len(commands)}"
        drops.take(widget, taken.extend)
        answer, dropped = commands
        self.assertEqual("copy", answer("x"))
        self.assertEqual("copy", dropped("/a folder"))
        self.assertEqual([Path("/a folder")], taken)
        bound = [call.args[2] for call in widget.tk.call.call_args_list]
        self.assertEqual(["<<DropEnter:DND_Files>>", "<<DropPosition:DND_Files>>", "<<Drop:DND_Files>>"], bound)


if __name__ == "__main__":
    unittest.main()
