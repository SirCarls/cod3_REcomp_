"""[pkg-1215] 2026-12-15 Every game as a Windows .exe folder, a Linux AppImage or a Linux bin/ folder, with the disc's
own title picture as the icon (c3w/packaging.py, c3w/xbox_package.py and their use in pipeline.py and x360_ports.py).
No disc, compiler or appimagetool is needed: the pictures, the icon writer and the AppImage's start script are
checked on small files made here."""
from __future__ import annotations

import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import threading
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))

from c3w import packaging, xbox_package, x360_ports  # noqa: E402
from c3w.common import Log  # noqa: E402
from c3w.pipeline import APPIMAGE_NAME, BuildOptions, linux_launcher, make_icon_png  # noqa: E402


def fake_appimage(path: Path, unpack_count: Path) -> Path:
    """A stand-in AppImage. Started, it says so. Asked to unpack (--appimage-extract) it makes squashfs-root/AppRun in
    the folder it is run in, as the real runtime does, and adds a line to `unpack_count`. Its AppRun says what it
    was started with."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        "#!/bin/sh\n"
        'if [ "$1" = "--appimage-extract" ]; then\n'
        f'    echo unpacked >> "{unpack_count}"\n'
        "    mkdir squashfs-root && cat > squashfs-root/AppRun <<'APPRUN'\n"
        "#!/bin/sh\n"
        'echo "unpacked copy|${APPIMAGE:-}|${APPDIR:-no APPDIR}|${APPIMAGE_EXTRACT_AND_RUN:-not set}|$*"\n'
        "APPRUN\n"
        "    chmod +x squashfs-root/AppRun\n"
        "    exit 0\n"
        "fi\n"
        'echo "the AppImage itself|$*"\n', encoding="utf-8")
    path.chmod(0o755)
    return path


def lines_in(path: Path) -> int:
    return len(path.read_text().splitlines()) if path.is_file() else 0


def tiny_pe() -> bytes:
    """A minimal 64-bit Windows program: headers and one .text section (never run, only read and written)."""
    data = bytearray(0x400)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x40)
    data[0x40:0x44] = b"PE\0\0"
    coff = 0x44
    struct.pack_into("<HHIIIHH", data, coff, 0x8664, 1, 0, 0, 0, 240, 0x22)
    opt = coff + 20
    struct.pack_into("<H", data, opt, 0x20B)
    struct.pack_into("<II", data, opt + 32, 0x1000, 0x200)       # section and file alignment
    struct.pack_into("<I", data, opt + 56, 0x2000)               # size of image
    struct.pack_into("<I", data, opt + 60, 0x200)                # size of headers
    struct.pack_into("<I", data, opt + 108, 16)                  # data directories
    sect = opt + 240
    struct.pack_into("<8sIIII", data, sect, b".text", 0x10, 0x1000, 0x200, 0x200)
    struct.pack_into("<I", data, sect + 36, 0x60000020)
    data[0x200:0x204] = b"\xc3\x90\x90\x90"
    return bytes(data)


def xpr_dxt1_red(size_log2: int = 2) -> bytes:
    """An XPR0 texture as the discs hold it: DXT1, 4x4, every pixel red."""
    fmt = (packaging.XprTexture.DXT1 << 8) | (size_log2 << 20) | (size_log2 << 24)
    head = b"XPR0" + struct.pack("<II", 0, 32) + struct.pack("<IIIII", 0x40001, 0, 0, fmt, 0)
    return head + struct.pack("<HHI", 0xF800, 0x001F, 0)


def xpr_dxt1_blue() -> bytes:
    """The same texture with every pixel blue, so that two pictures of one disc can be told apart."""
    return xpr_dxt1_red()[:-8] + struct.pack("<HHI", 0x001F, 0xF800, 0)


RED, BLUE = (255, 0, 0, 255), (0, 0, 255, 255)


def xbe_with_pictures(pictures: dict) -> bytes:
    """An original Xbox program with only what the picture reader looks at: the header's section table and one
    section for each entry of `pictures` (section name -> texture bytes)."""
    base, headers, names_at, sections_at = 0x10000, 0x200, 0x300, 0x400
    data = bytearray(sections_at)
    data[:4] = b"XBEH"
    struct.pack_into("<I", data, 0x104, base)
    struct.pack_into("<II", data, 0x11C, len(pictures), base + headers)
    for index, (name, texture) in enumerate(pictures.items()):
        name_at = names_at + index * 16
        data[name_at:name_at + len(name) + 1] = name.encode("latin-1") + b"\0"
        struct.pack_into("<IIIIII", data, headers + index * 56, 0, 0, 0, len(data), len(texture), base + name_at)
        data += texture
    return bytes(data)


class SaidLines:
    """Stands in for the build's log: keeps what was said."""

    def __init__(self):
        self.infos, self.warnings = [], []

    def info(self, text: str) -> None:
        self.infos.append(text)

    def warn(self, text: str) -> None:
        self.warnings.append(text)


class Pictures(unittest.TestCase):
    def test_png_round_trip_and_sizes(self):
        png = make_icon_png(64)
        img = packaging.Image.from_png(png)
        self.assertEqual((img.width, img.height), (64, 64))
        again = packaging.Image.from_png(img.to_png())
        self.assertEqual(again.rgba, img.rgba)
        for size in packaging.ICON_SIZES:
            r = img.resized(size)
            self.assertEqual((r.width, r.height), (size, size))

    def test_xpr_texture_decodes(self):
        img = packaging.XprTexture.decode(xpr_dxt1_red())
        self.assertEqual((img.width, img.height), (4, 4))
        self.assertEqual(tuple(img.rgba[:4]), (255, 0, 0, 255))

    def test_xbe_title_section_is_found(self):
        with tempfile.TemporaryDirectory() as tmp:
            xbe = Path(tmp) / "default.xbe"
            xbe.write_bytes(xbe_with_pictures({"$$XTIMAGE": xpr_dxt1_red()}))
            png = packaging.TitleArt.from_xbe(xbe)
            self.assertIsNotNone(png)
            self.assertEqual(packaging.Image.from_png(png).width, 4)
            self.assertIsNone(packaging.TitleArt.from_xbe(xbe, packaging.XBOX_SAVE_PICTURE))   # it has no such section
            self.assertIsNone(packaging.TitleArt.from_xbe(Path(tmp) / "missing.xbe"))

    def test_xbe_holds_two_pictures_and_each_is_read_by_its_own_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            xbe = Path(tmp) / "default.xbe"
            xbe.write_bytes(xbe_with_pictures({"$$XTIMAGE": xpr_dxt1_red(), "$$XSIMAGE": xpr_dxt1_blue()}))
            title = packaging.Image.from_png(packaging.TitleArt.from_xbe(xbe))
            save = packaging.Image.from_png(packaging.TitleArt.from_xbe(xbe, packaging.XBOX_SAVE_PICTURE))
            self.assertEqual(tuple(title.rgba[:4]), RED)
            self.assertEqual(tuple(save.rgba[:4]), BLUE)

    def test_xex_reader_takes_only_a_picture_that_reads(self):
        with tempfile.TemporaryDirectory() as tmp:
            def fake_rexglue(cmd):
                out = Path(cmd[cmd.index("achievements") + 2]) / "icons"
                out.mkdir(parents=True)
                (out / "title.png").write_bytes(make_icon_png(64))
                return 0
            png = packaging.TitleArt.from_xex(Path("rexglue"), Path("default.xex"), Path(tmp), fake_rexglue)
            self.assertEqual(packaging.Image.from_png(png).width, 64)
            self.assertIsNone(packaging.TitleArt.from_xex(Path("rexglue"), Path("x.xex"), Path(tmp), lambda c: 1))
            self.assertEqual(list(Path(tmp).iterdir()), [])   # its scratch folder is gone


class WindowsIcon(unittest.TestCase):
    def test_icon_goes_in_and_is_replaced_not_added(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "game.exe"
            exe.write_bytes(tiny_pe())
            self.assertEqual(packaging.PeIcon.icon_count(exe), 0)
            ico = packaging.IcoFile.from_png(make_icon_png(64))
            packaging.PeIcon.apply(exe, ico)
            self.assertEqual(packaging.PeIcon.icon_count(exe), len(packaging.ICON_SIZES))
            first = exe.read_bytes()
            nsect = struct.unpack_from("<H", first, 0x46)[0]
            packaging.PeIcon.apply(exe, ico)
            again = exe.read_bytes()
            self.assertEqual(struct.unpack_from("<H", again, 0x46)[0], nsect)   # its own section, replaced
            self.assertEqual(len(again), len(first))
            self.assertEqual(again[0x200:0x204], b"\xc3\x90\x90\x90")           # the code is untouched
            objdump = shutil.which("objdump")
            if objdump:
                out = subprocess.run([objdump, "-p", str(exe)], capture_output=True, text=True).stdout
                self.assertIn("Resource Directory", out)

    def test_not_a_program_is_refused_and_left_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp) / "x.exe"
            f.write_bytes(b"not a program")
            warnings = []
            self.assertEqual(packaging.brand_windows_programs([f], make_icon_png(32), warnings.append), [])
            self.assertEqual(f.read_bytes(), b"not a program")
            self.assertTrue(warnings)

    def test_one_program_that_cannot_take_the_icon_does_not_hide_the_others(self):
        """The build's "Icon set on ..." line names the programs that really got the icon, whatever their order."""
        with tempfile.TemporaryDirectory() as tmp:
            broken, campaign, multiplayer = (Path(tmp) / name for name in ("broken.exe", "game.exe", "gamemp.exe"))
            broken.write_bytes(b"not a program")
            for program in (campaign, multiplayer):
                program.write_bytes(tiny_pe())
            warnings = []
            with_icon = packaging.brand_windows_programs([broken, campaign, multiplayer], make_icon_png(32),
                                                         warnings.append)
            self.assertEqual(with_icon, [campaign, multiplayer])
            self.assertEqual(len(warnings), 1)
            self.assertIn("broken.exe keeps the plain program icon", warnings[0])
            for program in (campaign, multiplayer):
                self.assertEqual(packaging.PeIcon.icon_count(program), len(packaging.ICON_SIZES))

    def test_ico_file_lists_every_size(self):
        data = packaging.IcoFile.from_png(make_icon_png(64)).to_bytes()
        self.assertEqual(struct.unpack_from("<HHH", data, 0), (0, 1, len(packaging.ICON_SIZES)))


@unittest.skipUnless(shutil.which("sh"), "needs a POSIX shell")
class AppRunScript(unittest.TestCase):
    """The AppImage's start script, run from a folder laid out as the mounted image is."""

    def run_apprun(self, spec, args, env=None):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            mount, game = tmp / "mount", tmp / "game folder"
            (mount / "usr" / "bin").mkdir(parents=True)
            game.mkdir()
            for prog in spec.programs:
                p = mount / "usr" / "bin" / prog
                p.write_text('#!/bin/sh\necho "$(basename "$0")|$*|${BRO_SETTINGS:-}|${FH_SETTINGS:-}"\n')
                p.chmod(0o755)
            apprun = mount / "AppRun"
            apprun.write_text(spec.apprun())
            apprun.chmod(0o755)
            full = dict(os.environ, APPIMAGE=str(game / spec.file_name), **(env or {}))
            out = subprocess.run([str(apprun), *args], capture_output=True, text=True, env=full).stdout.strip()
            return out.replace(str(game), "ROOT"), sorted(p.name for p in game.iterdir())

    def test_bro_default_start_uses_the_folder_beside_the_image(self):
        out, made = self.run_apprun(xbox_package.BRO.spec(), [])
        self.assertEqual(out, "bro|ROOT/game ROOT/saves|ROOT/bro.toml|")
        self.assertEqual(made, ["logs", "saves"])

    def test_program_is_picked_by_argument_or_variable(self):
        spec = xbox_package.BRO.spec()
        self.assertTrue(self.run_apprun(spec, ["--c3w-program=bromp", "a", "b"])[0].startswith("bromp|a b|"))
        self.assertTrue(self.run_apprun(spec, ["x"], {"C3W_PROGRAM": "bromp"})[0].startswith("bromp|x|"))
        self.assertTrue(self.run_apprun(spec, ["--c3w-program=../../bin/sh"])[0].startswith("bro|ROOT/game"))

    def test_players_own_settings_file_wins(self):
        out, _ = self.run_apprun(xbox_package.FH.spec(), [], {"FH_SETTINGS": "/elsewhere/fh.toml"})
        self.assertEqual(out, "fh|ROOT/game ROOT/saves||/elsewhere/fh.toml")

    def test_cod3_keeps_its_variable(self):
        spec = packaging.AppImageSpec(APPIMAGE_NAME, "cod3", "t", ["cod3", "cod3mp"], selector="COD3_PROGRAM")
        self.assertTrue(self.run_apprun(spec, [], {"COD3_PROGRAM": "cod3mp"})[0].startswith("cod3mp||"))


class Launchers(unittest.TestCase):
    def test_cod3_launchers_name_their_program(self):
        self.assertTrue(linux_launcher("cod3mp", True).endswith(
            f'COD3_PROGRAM=cod3mp; export COD3_PROGRAM\nstart_appimage "$PWD/{APPIMAGE_NAME}" "$@"\n'))
        self.assertIn('exec ./bin/cod3 "$@"', linux_launcher("cod3", False))

    def test_port_launcher_names_its_own_image(self):
        text = linux_launcher("cod4mp", True, x360_ports.appimage_name(x360_ports.COD4), "C3W_PROGRAM")
        self.assertTrue(text.endswith(
            'C3W_PROGRAM=cod4mp; export C3W_PROGRAM\nstart_appimage "$PWD/CoD4-x86_64.AppImage" "$@"\n'))
        self.assertEqual({x360_ports.appimage_name(p) for p in x360_ports.PORTS.values()},
                         {"CoD2-x86_64.AppImage", "WaW-x86_64.AppImage", "CoD4-x86_64.AppImage",
                          "BlackOps-x86_64.AppImage"})

    def test_port_play_picks_the_program_inside_the_image(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            root = out / "cod4"
            root.mkdir()
            image = root / "CoD4-x86_64.AppImage"
            image.write_bytes(b"x")
            system = "windows" if os.name == "nt" else "linux"
            (root / "cod4.json").write_text(json.dumps({"game": "cod4", f"exe_{system}": {
                "cod4": image.name, "cod4mp": image.name}}))
            cmd, why = x360_ports.play_command(x360_ports.COD4, out, x360_ports.PlayOptions(program="cod4mp"))
            self.assertEqual(why, "")
            self.assertEqual(cmd[:2], [str(image), "--c3w-program=cod4mp"])

    def test_only_an_appimage_is_started_another_way(self):
        self.assertEqual(packaging.appimage_start(["game", "a"], None), (["game", "a"], None))

    def test_the_launcher_scripts_use_the_shared_start(self):
        """One rule for every game's launcher: the shared function, which never asks the AppImage to unpack itself
        into the temp folder."""
        shared = packaging.appimage_start_sh()
        self.assertIn(packaging.FUSE_DEVICE, shared)
        for text in (linux_launcher("cod3", appimage=True), xbox_package.FH.launcher("# comment\n"),
                     xbox_package.BRO.launcher("# comment\n")):
            self.assertIn(shared, text)
            self.assertNotIn("APPIMAGE_EXTRACT_AND_RUN=1", text)
        self.assertTrue(xbox_package.FH.launcher("").endswith(
            'start_appimage "$here/FinestHour-x86_64.AppImage" "$here/game" "$here/saves" "$@"\n'))


@unittest.skipIf(os.name == "nt", "AppImages are for Linux")
class UnpackedCopy(unittest.TestCase):
    """An AppImage on a PC that can't mount it: unpacked once beside itself and started from there, by the Play
    buttons (appimage_start) and by the launcher scripts (appimage_start_sh) alike."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.tmp = Path(folder.name)
        self.count = self.tmp / "unpack count"
        self.image = fake_appimage(self.tmp / "game folder" / "Game.AppImage", self.count)   # a space in the path
        self.copy = packaging.UnpackedAppImage(self.image)
        self.empty_temp = self.tmp / "temp"
        self.empty_temp.mkdir()

    def pc(self, mounts_appimages: bool):
        """This PC as one that can or can't mount AppImages: FUSE's device, and its helper on PATH."""
        helpers = self.tmp / "helpers"
        helpers.mkdir(exist_ok=True)
        (helpers / "fusermount").write_text("#!/bin/sh\n")
        (helpers / "fusermount").chmod(0o755)
        device = helpers if mounts_appimages else self.tmp / "no such device"
        path = f"{helpers}{os.pathsep}{os.environ.get('PATH', '')}"
        return mock.patch.object(packaging, "FUSE_DEVICE", str(device)), mock.patch.dict(os.environ, {"PATH": path})

    def launcher_says(self, *args: str) -> str:
        script = self.tmp / "launcher.sh"
        script.write_text("#!/bin/sh\n" + packaging.appimage_start_sh() + 'start_appimage "$@"\n')
        env = dict(os.environ, TMPDIR=str(self.empty_temp), APPDIR="/another/appimage", APPIMAGE_EXTRACT_AND_RUN="1")
        done = subprocess.run(["sh", str(script), str(self.image), *args], capture_output=True, text=True, env=env,
                              cwd=self.tmp, timeout=60)
        return done.stdout.strip() or done.stderr.strip()

    def test_unpacks_once_beside_the_appimage_and_again_when_it_changes(self):
        self.assertFalse(self.copy.is_current())
        self.assertTrue(self.copy.ensure())
        self.assertEqual(self.copy.folder, self.image.with_name("Game.AppImage.unpacked"))
        self.assertTrue(self.copy.apprun.is_file() and self.copy.is_current())
        self.assertTrue(self.copy.ensure())
        self.assertEqual(lines_in(self.count), 1, "a second start unpacks nothing")
        with open(self.image, "a") as f:
            f.write("# a newer build\n")
        self.assertFalse(self.copy.is_current())
        self.assertTrue(self.copy.ensure())
        self.assertEqual(lines_in(self.count), 2)
        self.copy.remove()
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()), ["Game.AppImage"])

    def test_the_copy_is_started_with_the_appimage_named_and_no_mount_folder(self):
        self.assertTrue(self.copy.ensure())
        env = self.copy.environment({"PATH": os.environ.get("PATH", ""), "APPDIR": "/another/appimage",
                                     "APPIMAGE_EXTRACT_AND_RUN": "1"})
        said = subprocess.run(self.copy.command(["a", "b c"]), capture_output=True, text=True, env=env).stdout.strip()
        self.assertEqual(said, f"unpacked copy|{self.image}|no APPDIR|not set|a b c")

    def test_nothing_is_left_when_unpacking_fails(self):
        self.image.write_text("#!/bin/sh\nmkdir half-made\nexit 1\n")
        self.assertFalse(self.copy.ensure())
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()), ["Game.AppImage"])

    def test_a_killed_start_s_old_folder_is_cleared_and_a_running_start_s_folder_kept(self):
        old = self.image.with_name("Game.AppImage.unpacked.new.111")
        running = self.image.with_name("Game.AppImage.unpacked.new.222")
        other = self.image.with_name("Other.AppImage.unpacked.new.333")
        for folder in (old, running, other):
            folder.mkdir()
        two_hours_ago = time.time() - 7200
        os.utime(old, (two_hours_ago, two_hours_ago))
        os.utime(other, (two_hours_ago, two_hours_ago))
        self.assertTrue(self.copy.ensure())
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()),
                         ["Game.AppImage", "Game.AppImage.unpacked", running.name, other.name])

    def test_the_rule_follows_fuse_s_helper_and_device(self):
        """FUSE needs its helper program and its device. A container or a sandbox can have the helper alone."""
        for helper, device, mounts in ((True, True, True), (True, False, False), (False, True, False),
                                       (False, False, False)):
            def which(name, helper=helper):
                return "/usr/bin/" + name if helper else None

            with mock.patch.object(packaging.shutil, "which", which), \
                    mock.patch.object(packaging.os.path, "exists", lambda path, device=device: device):
                command, env = packaging.appimage_start([str(self.image), "a"], None)
            expected = [str(self.image), "a"] if mounts else [str(self.copy.apprun), "a"]
            self.assertEqual(command, expected, f"helper there: {helper}, device there: {device}")
            self.assertEqual(env is None, mounts)

    def test_a_pc_that_mounts_appimages_starts_the_appimage_itself(self):
        device, path = self.pc(mounts_appimages=True)
        with device, path:
            self.assertEqual(self.launcher_says("x", "y z"), "the AppImage itself|x y z")
            self.assertEqual(packaging.appimage_start([str(self.image), "q"], None), ([str(self.image), "q"], None))
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()), ["Game.AppImage"])

    def test_launcher_script_and_play_button_share_one_copy_and_leave_the_temp_folder_empty(self):
        device, path = self.pc(mounts_appimages=False)
        with device, path:
            self.assertEqual(self.launcher_says("x", "y z"), f"unpacked copy|{self.image}|no APPDIR|not set|x y z")
            self.assertTrue(self.copy.is_current(), "the script's stamp is the one the Play button reads")
            command, env = packaging.appimage_start(["Game.AppImage", "q"], {"APPDIR": "/x"}, cwd=self.image.parent)
            self.assertEqual(command, [str(self.copy.apprun), "q"])
            self.assertEqual((env["APPIMAGE"], "APPDIR" in env), (str(self.image), False))
            self.assertEqual(self.launcher_says(), f"unpacked copy|{self.image}|no APPDIR|not set|")
            self.assertEqual(lines_in(self.count), 1, "three starts, one unpacking")
            with open(self.image, "a") as f:
                f.write("# a newer build\n")
            self.assertTrue(self.copy.ensure())                        # the Play button unpacks the newer build
            self.assertEqual(self.launcher_says("again"), f"unpacked copy|{self.image}|no APPDIR|not set|again")
            self.assertEqual(lines_in(self.count), 2, "and the script uses that copy")
        self.assertEqual(list(self.empty_temp.iterdir()), [])
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()), ["Game.AppImage", "Game.AppImage.unpacked"])

    def test_the_launcher_says_why_it_stops_when_it_cannot_unpack(self):
        self.image.write_text("#!/bin/sh\nexit 1\n")
        device, path = self.pc(mounts_appimages=False)
        with device, path:
            self.assertIn("could not be unpacked", self.launcher_says())
        self.assertEqual(sorted(p.name for p in self.image.parent.iterdir()), ["Game.AppImage"])


class WindowIcon(unittest.TestCase):
    """The disc's picture as the game window's icon on Linux: window-icon.bmp beside the programs."""

    def test_bmp_keeps_every_pixel_and_its_transparency(self):
        image = packaging.Image(2, 2, bytearray([1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0]))
        bmp = image.to_bmp()
        self.assertEqual(bmp[:2], b"BM")
        size, pixels_at = struct.unpack_from("<I4xI", bmp, 2)
        header, width, height, planes, bits, compression = struct.unpack_from("<IiiHHI", bmp, 14)
        self.assertEqual((size, pixels_at, header), (len(bmp), 14 + 108, 108))
        self.assertEqual((width, height, planes, bits, compression), (2, -2, 1, 32, 3))
        masks = struct.unpack_from("<4I", bmp, 14 + 40)
        restored = bytearray()
        for (pixel,) in struct.iter_unpack("<I", bmp[pixels_at:]):
            for mask in masks:   # red, green, blue, alpha
                restored.append((pixel & mask) >> ((mask & -mask).bit_length() - 1))
        self.assertEqual(restored, image.rgba)

    def test_games_and_packager_use_the_same_file_name(self):
        name = packaging.WINDOW_ICON_NAME
        self.assertIn(f'"{name}"', (ROOT / "patches" / "0368-window-icon-from-program-folder.patch").read_text())
        header = ROOT.parent / "xplat" / "include" / "xplat" / "window_icon.h"
        if not header.is_file():
            self.skipTest("the project's xplat folder isn't beside the setup tool")
        self.assertIn(f'"{name}"', header.read_text())

    @unittest.skipIf(os.name == "nt", "the Linux version")
    def test_appimage_holds_the_window_icon_beside_its_programs(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            program = work / "game"
            program.write_bytes(b"program")
            tool = fake_appimage(work / "tools" / "appimagetool-x86_64.AppImage", work / "unpack count")
            seen = {}

            def pack(cmd, env=None, **_):
                seen["started"], seen["environment"] = cmd[0], dict(env or {})
                appdir = Path(cmd[-2])
                seen.update({f.relative_to(appdir).as_posix(): f.read_bytes() for f in appdir.rglob("*") if f.is_file()})
                Path(cmd[-1]).write_bytes(b"image")
                return 0
            png = make_icon_png(32)
            spec = packaging.AppImageSpec("Game.AppImage", "game", "Game", ["game"])
            maker = packaging.AppImageMaker(tool, work / "work", pack, self.fail, lambda _: 7)
            (work / "work").mkdir()
            from_an_older_build = packaging.UnpackedAppImage(work / "Game.AppImage").folder
            from_an_older_build.mkdir()
            self.assertTrue(maker.make(spec, [program], png, work / "Game.AppImage"))
            # [portable-1221] the packing tool runs from its unpacked copy beside it, never unpacked into the temp
            # folder, and a copy unpacked from the AppImage this build replaces is gone
            self.assertEqual(seen.pop("started"), str(packaging.UnpackedAppImage(tool).apprun))
            environment = seen.pop("environment")
            self.assertEqual((environment.get("ARCH"), "APPIMAGE_EXTRACT_AND_RUN" in environment), ("x86_64", False))
            self.assertFalse(from_an_older_build.exists())
            self.assertEqual(seen["usr/bin/window-icon.bmp"], packaging.Image.from_png(png).to_bmp())
            self.assertEqual((seen["game.png"], seen[".DirIcon"]), (png, png))
            self.assertIn(b"Icon=game", seen["game.desktop"])


class XboxIcon(unittest.TestCase):
    """Which of its disc's two pictures an original Xbox game gets as its icon. In these discs the title picture is
    red and the save picture blue."""

    def icon(self, game: xbox_package.XboxGame, disc_files: dict):
        """The icon `game` gets from a disc holding `disc_files`: (its first pixel, its PNG, what the build said)."""
        with tempfile.TemporaryDirectory() as tmp:
            disc = Path(tmp) / "game"
            disc.mkdir()
            for name, content in disc_files.items():
                (disc / name).write_bytes(content)
            said = SaidLines()
            packager = xbox_package.XboxPackager(game, Path(tmp) / "out", Path(tmp) / "tools", Path(tmp) / "work",
                                                 None, said, threading.Event(), [disc / "default.xbe"])
            png = packager.png
            return tuple(packaging.Image.from_png(png).rgba[:4]), png, said

    def test_big_red_one_gets_the_save_picture(self):
        both = xbe_with_pictures({"$$XTIMAGE": xpr_dxt1_red(), "$$XSIMAGE": xpr_dxt1_blue()})
        pixel, _png, said = self.icon(xbox_package.BRO, {"default.xbe": both})
        self.assertEqual(pixel, BLUE)
        self.assertEqual(said.infos, ["Icon: the disc's own save picture (default.xbe)."])
        self.assertEqual(said.warnings, [])

    def test_big_red_one_without_a_save_picture_gets_the_title_picture(self):
        title_only = xbe_with_pictures({"$$XTIMAGE": xpr_dxt1_red()})
        pixel, _png, said = self.icon(xbox_package.BRO, {"default.xbe": title_only})
        self.assertEqual(pixel, RED)
        self.assertEqual(said.infos, ["Icon: the disc's own title picture (default.xbe)."])

    def test_finest_hour_keeps_the_title_picture(self):
        both = xbe_with_pictures({"$$XTIMAGE": xpr_dxt1_red(), "$$XSIMAGE": xpr_dxt1_blue()})
        pixel, _png, said = self.icon(xbox_package.FH, {"default.xbe": both})
        self.assertEqual(pixel, RED)
        self.assertEqual(said.infos, ["Icon: the disc's own title picture (default.xbe)."])
        self.assertEqual(xbox_package.FH.icon_pictures, (packaging.XBOX_TITLE_PICTURE,))

    def test_a_picture_kept_as_a_file_beside_the_program_counts_whatever_its_case(self):
        no_pictures = xbe_with_pictures({})
        disc = {"default.xbe": no_pictures, "SaveImage.xbx": xpr_dxt1_blue(), "TitleImage.xbx": xpr_dxt1_red()}
        pixel, _png, said = self.icon(xbox_package.BRO, disc)
        self.assertEqual(pixel, BLUE)
        self.assertEqual(said.infos, ["Icon: the disc's own save picture (SaveImage.xbx)."])
        pixel, _png, said = self.icon(xbox_package.FH, disc)
        self.assertEqual(pixel, RED)
        self.assertEqual(said.infos, ["Icon: the disc's own title picture (TitleImage.xbx)."])

    def test_the_program_s_own_picture_comes_before_the_file_beside_it(self):
        save_inside = xbe_with_pictures({"$$XSIMAGE": xpr_dxt1_blue()})
        disc = {"default.xbe": save_inside, "saveimage.xbx": xpr_dxt1_red()}
        pixel, _png, _said = self.icon(xbox_package.BRO, disc)
        self.assertEqual(pixel, BLUE)

    def test_a_disc_without_a_picture_is_a_warning_and_the_setup_tool_s_own_icon(self):
        disc = {"default.xbe": xbe_with_pictures({}), "saveimage.xbx": b"not a texture"}
        for game, looked_for in ((xbox_package.BRO, "save picture or title picture"),
                                 (xbox_package.FH, "title picture")):
            _pixel, png, said = self.icon(game, disc)
            self.assertEqual(png, make_icon_png())
            self.assertEqual(said.infos, [])
            self.assertEqual(said.warnings,
                             [f"The disc has no {looked_for} that reads; the setup tool's own icon is used."])


class XboxFolders(unittest.TestCase):
    """Big Red One's and Finest Hour's folder after the packaging step (the AppImage itself faked: no appimagetool)."""

    def make_folder(self, tmp: Path, windows: bool) -> Path:
        out = tmp / "bro"
        (out / "bin").mkdir(parents=True)
        for name in ("bro", "bromp", "gamecontrollerdb.txt", "gamecontrollerdb-LICENSE.txt"):
            (out / "bin" / name).write_text(name)
        if windows:
            for name in ("bro.exe", "bromp.exe"):   # the campaign and the multiplayer program
                (out / "bin" / name).write_bytes(tiny_pe())
        (out / "play.sh").write_text("#!/bin/sh\nexec bin/bro\n")
        (out / "bro.json").write_text(json.dumps({"game": "bro", "exe_linux": "bin/bro",
                                                  "mp_exe_linux": "bin/bromp"}))
        return out

    def packager(self, out: Path, image_ok: bool) -> xbox_package.XboxPackager:
        p = xbox_package.XboxPackager(xbox_package.BRO, out, out / "tools", out / "work", None, Log(),
                                      threading.Event(), [])
        p._png = make_icon_png(32)

        def fake_image(linux):
            if image_ok:
                p.image.write_bytes(b"appimage")
            return image_ok
        p._make_image = fake_image
        return p

    @unittest.skipIf(os.name == "nt", "the Linux version")
    def test_appimage_replaces_the_linux_programs(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = self.make_folder(Path(tmp), windows=True)
            self.packager(out, True).finish(True, "# Big Red One\n")
            self.assertEqual(sorted(p.name for p in (out / "bin").iterdir()),
                             ["bro.exe", "bromp.exe", "gamecontrollerdb-LICENSE.txt", "gamecontrollerdb.txt"])
            m = json.loads((out / "bro.json").read_text())
            self.assertEqual((m["exe_linux"], m["mp_exe_linux"]), ("BigRedOne-x86_64.AppImage",) * 2)
            self.assertEqual((out / "play.sh").read_text().splitlines()[-1],
                             'start_appimage "$here/BigRedOne-x86_64.AppImage" "$here/game" "$here/saves" "$@"')
            self.assertEqual(packaging.PeIcon.icon_count(out / "bin" / "bro.exe"), len(packaging.ICON_SIZES))
            self.assertTrue((out / "bro.png").is_file() and (out / "bro.ico").is_file())

    def test_the_multiplayer_program_gets_the_same_icon_as_the_campaign(self):
        """Owner 2026-12-22: "the mp exes need it too." Every program of a game carries the game's icon."""
        with tempfile.TemporaryDirectory() as tmp:
            out = self.make_folder(Path(tmp), windows=True)
            said = SaidLines()
            packager = self.packager(out, False)
            packager.log = said
            packager.finish(False, "")
            icons = {name: packaging.PeIcon.icon_count(out / "bin" / name) for name in ("bro.exe", "bromp.exe")}
            self.assertEqual(icons, {"bro.exe": len(packaging.ICON_SIZES), "bromp.exe": len(packaging.ICON_SIZES)})
            self.assertIn("Icon set on bro.exe, bromp.exe.", said.infos)
            self.assertEqual(said.warnings, [])

    @unittest.skipIf(os.name == "nt", "the Linux version")
    def test_appimage_alone_leaves_no_bin_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = self.make_folder(Path(tmp), windows=False)
            self.packager(out, True).finish(True, "")
            self.assertFalse((out / "bin").exists())

    @unittest.skipIf(os.name == "nt", "the Linux version")
    def test_bin_folder_choice_removes_an_older_image(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = self.make_folder(Path(tmp), windows=False)
            (out / "BigRedOne-x86_64.AppImage").write_bytes(b"old")
            self.packager(out, False).finish(False, "")
            self.assertFalse((out / "BigRedOne-x86_64.AppImage").exists())
            self.assertTrue((out / "bin" / "bro").is_file())
            self.assertTrue((out / "bin" / packaging.WINDOW_ICON_NAME).is_file())
            self.assertEqual(json.loads((out / "bro.json").read_text())["exe_linux"], "bin/bro")

    @unittest.skipIf(os.name == "nt", "the Linux version")
    def test_failed_image_keeps_the_bin_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = self.make_folder(Path(tmp), windows=False)
            self.packager(out, False).finish(True, "")
            self.assertTrue((out / "bin" / "bro").is_file())
            self.assertEqual((out / "play.sh").read_text(), "#!/bin/sh\nexec bin/bro\n")


class Options(unittest.TestCase):
    def test_ports_keep_the_players_linux_choice(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            for choice in (True, False):
                opts = BuildOptions(appimage=choice, output_dir=str(tmp / "out"), work_dir=str(tmp / "work"))
                pipe = x360_ports.PortPipeline(x360_ports.COD2, str(tmp / "disc"), opts, Log(), threading.Event())
                self.assertEqual(pipe.o.appimage, choice)
                self.assertEqual(pipe._title_xex(), pipe.port_assets / "default.xex")

    def test_xbox_games_default_to_the_bin_folder_from_the_command_line(self):
        from c3w import bro, fh
        self.assertFalse(bro.BuildOptions("s", "o", "w").appimage)
        self.assertFalse(fh.BuildOptions("s", "o", "w").appimage)


if __name__ == "__main__":
    unittest.main()
