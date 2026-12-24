"""[missing-deps] 2026-12-23 (owner "do one more pass on the dependency checks. Remember the platforms we support."):
the start scripts say why a Linux game can't start (c3w/start_check.py). A program that lacked a library, or was built
on a newer Linux, just didn't open after a double-click. The scripts are run with stand-ins for ldd and the package
manager; no window is opened and nothing is installed.

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w import bro, fh, packaging, pipeline  # noqa: E402
from c3w.start_check import START_CHECK  # noqa: E402


@unittest.skipUnless(sys.platform.startswith("linux"), "runs the scripts with /bin/sh")
class StartCheckTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.tools = self.root / "stand-ins"
        self.tools.mkdir()

    def program(self, path: Path, body: str) -> Path:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("#!/bin/sh\n" + body, encoding="utf-8")
        path.chmod(0o755)
        return path

    def run_script(self, script: str, ldd_says: str, manager: str = "apt-get"):
        """script as a start script in a folder with a program bin/game; ldd answers ldd_says."""
        self.program(self.root / "bin" / "game", 'echo started "$@"\n')
        self.program(self.tools / "ldd", f"cat <<'END'\n{ldd_says}\nEND\n")
        for name in ("sed", "sort", "tail", "cat", "dirname", "basename"):
            link = self.tools / name
            if not link.exists():
                link.symlink_to(subprocess.check_output(["/bin/sh", "-c", f"command -v {name}"], text=True).strip())
        if manager:
            self.program(self.tools / manager, "exit 0\n")
        launcher = self.program(self.root / "Play.sh", script.replace("#!/bin/sh\n", "", 1))
        env = {"PATH": str(self.tools), "XPLAT_NO_MESSAGE_BOX": "1"}
        return subprocess.run(["/bin/sh", str(launcher), "one two"], env=env, cwd=self.root, capture_output=True,
                              text=True)

    def script(self) -> str:
        return "#!/bin/sh\n" + START_CHECK.shell_function() + START_CHECK.guarded_start("./bin/game", "The Game")

    def test_a_program_with_everything_starts(self):
        done = self.run_script(self.script(), "\tlibc.so.6 => /lib/libc.so.6 (0x1)")
        self.assertEqual((done.returncode, done.stdout, done.stderr), (0, "started one two\n", ""))

    def test_a_missing_library_is_named_with_the_command_that_brings_it(self):
        lacking = "\tlibvulkan.so.1 => not found\n\tlibc.so.6 => /lib/libc.so.6 (0x1)"
        for manager, command in (("apt-get", "sudo apt install libvulkan1"), ("dnf", "sudo dnf install vulkan-loader"),
                                 ("pacman", "sudo pacman -S vulkan-icd-loader"),
                                 ("zypper", "sudo zypper install libvulkan1")):
            with self.subTest(manager):
                for old in ("apt-get", "dnf", "pacman", "zypper"):
                    (self.tools / old).unlink(missing_ok=True)
                done = self.run_script(self.script(), lacking, manager)
                self.assertEqual((done.returncode, done.stdout), (START_CHECK.EXIT_CODE, ""))
                self.assertIn("The Game can't start: this PC lacks libvulkan.so.1.", done.stderr)
                self.assertIn(command, done.stderr)

    def test_without_a_known_package_manager_the_library_is_still_named(self):
        done = self.run_script(self.script(), "\tlibfoo.so.9 => not found", manager="")
        self.assertIn("this PC lacks libfoo.so.9. Install what brings it", done.stderr)

    def test_an_older_linux_is_said_in_plain_words(self):
        said = ("./bin/game: /lib/x86_64-linux-gnu/libc.so.6: version `GLIBC_2.38' not found (required by ./bin/game)")
        done = self.run_script(self.script(), said)
        self.assertEqual(done.returncode, START_CHECK.EXIT_CODE)
        self.assertIn("older than the one the game was built on (it needs GLIBC_2.38)", done.stderr)
        self.assertIn("Build the game again on this PC with the setup tool.", done.stderr)

    def test_every_start_script_checks_before_it_starts(self):
        spec = packaging.AppImageSpec("Game-x86_64.AppImage", "game", "The Game (recomp)", ["game"])
        for script, program in ((spec.apprun(), '"$HERE/usr/bin/$prog"'), (bro.LAUNCHER_SH, '"$here/bin/bro"'),
                                (fh.LAUNCHER_SH, '"$here/bin/fh"'), (pipeline.linux_launcher("cod3", False),
                                                                    "./bin/cod3")):
            self.assertIn(f"check_start {program} ", script)
            self.assertLess(script.index(f"check_start {program} "), script.index(f"exec {program} "))
            self.assertEqual(subprocess.run(["/bin/sh", "-n"], input=script, text=True).returncode, 0, program)

    def test_a_plain_launcher_is_still_recognized_as_the_tools_own(self):
        path = self.root / "Call of Duty 3.sh"
        path.write_text(pipeline.linux_launcher("cod3", False), encoding="utf-8")
        self.assertTrue(pipeline.is_own_launcher(path))

    def test_the_apprun_starts_its_program(self):
        spec = packaging.AppImageSpec("Game-x86_64.AppImage", "game", "The Game (recomp)", ["game"])
        self.program(self.root / "usr" / "bin" / "game", 'echo started "$@"\n')
        apprun = self.program(self.root / "AppRun", spec.apprun().replace("#!/bin/sh\n", "", 1))
        done = subprocess.run([str(apprun), "a b"], env=dict(os.environ, XPLAT_NO_MESSAGE_BOX="1"),
                              capture_output=True, text=True)
        self.assertEqual((done.returncode, done.stdout), (0, "started a b\n"), done.stderr)


if __name__ == "__main__":
    unittest.main()
