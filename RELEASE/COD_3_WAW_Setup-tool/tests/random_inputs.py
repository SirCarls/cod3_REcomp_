"""Makes odd and damaged things a player could give the page "Camos & gloves", presses its buttons in any order, and
holds the tool to what it promises. A case that breaks a promise is kept in tests/random_found/ and tried by
test_converters_random_inputs.py from then on.

    python3 tests/random_inputs.py --minutes 20

Each case has a folder of its own that is deleted afterwards, so it needs no more than some megabytes of disk."""
from __future__ import annotations

import argparse
import base64
import hashlib
import io
import json
import os
import random
import shutil
import signal
import struct
import sys
import tempfile
import threading
import time
import traceback
import warnings
import zipfile
from pathlib import Path
from typing import Callable, Dict, List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from disc_image_test_files import MadeUpDvd, MadeUpXboxDisc, MadeUpXboxPackage, made_up_title, made_up_xex
from edge_case_files import Damage, FailingDrive, GoodFiles

from c3w.camos_gloves import KINDS, Sources, Unsure
from c3w.common import Cancelled, SetupError
from c3w.converters.asset_library import AssetLibrary
from c3w.converters.errors import Fault
from c3w.converters.import_lock import ImportLock
from c3w.converters.sources.source_list import SourceList
from c3w.seven_zip import SevenZip

FOUND = Path(__file__).resolve().parent / "random_found"


class Case:
    """What the player has on the disk and what they do with the page. All of it can be written down and read back."""

    def __init__(self, files: Dict[str, bytes], links: Dict[str, str], actions: List[list], seed: int = 0) -> None:
        self.files, self.links, self.actions, self.seed = files, links, actions, seed

    def to_json(self) -> str:
        return json.dumps({"seed": self.seed, "actions": self.actions, "links": self.links,
                           "files": {name: base64.b85encode(data).decode("ascii")
                                     for name, data in self.files.items()}}, indent=0)

    @classmethod
    def from_json(cls, text: str) -> "Case":
        content = json.loads(text)
        files = {name: base64.b85decode(data) for name, data in content["files"].items()}
        return cls(files, content["links"], content["actions"], content["seed"])


class CaseMaker:
    """A new case for every seed, the same one for the same seed."""
    ODD_WORDS = ("a", "B", "camo", "weapon_camo_x", "viewarm_c", " ", "  lead", "trail ", "trail.", ".hidden", "-x",
                 "CON", "nul.png", "aux", "é", "Ärger", "камуфляж", "迷彩", "🔥", "#1", "%s", "{0}", "a'b", 'a"b',
                 "a;b", "a&b", "a|b", "a*b", "a?b", "<x>", "a:b", "a\tb", "a\nb", "a\rb", "x" * 120, "~", "$HOME",
                 "camo_c.camo", "lod0", "_c", "tu00000000", "000b0000", "0123456789ABCDEF01234567")
    ENDINGS = ("", ".png", ".PNG", ".iwi", ".dds", ".tga", ".bmp", ".gif", ".zip", ".iwd", ".xpak", ".ff", ".iso",
               ".7z", ".rar", ".001", ".part1.rar", ".z01", ".ipak", ".semodel", ".cast", ".json", ".txt", ".camo.txt",
               ".vpk", "_dir.vpk", "_000.vpk", ".vtf", ".vtex_c")
    ARCHIVE_NAMES = ("../up.png", "..\\up.png", "/from_the_top.png", "C:\\drive.png", "a/../../up.png", "a//b.png",
                     "./a.png", "a/", "a", "a/b.png", "A/B.PNG", "x" * 250 + ".png", "a\tb.png", "é/迷彩_camo.png",
                     "viewarm_c.png", "images/weapon_camo_a.iwi", "con.png", "trail ./a.png")

    def __init__(self, seed: int, seven_zip: Optional[SevenZip] = None) -> None:
        self._seed = seed
        self._chance = random.Random(seed)
        self._damage = Damage(seed)
        self._seven_zip = seven_zip
        self._good: Dict[str, bytes] = {}
        for files in (GoodFiles.pictures(), GoodFiles.models(), GoodFiles.materials(), GoodFiles.archives(),
                      GoodFiles.game_files(), GoodFiles.console_files(), GoodFiles.valve_files(),
                      GoodFiles.settings()):
            self._good.update(files)

    def case(self) -> Case:
        files: Dict[str, bytes] = {}
        for _number in range(self._chance.randint(1, 7)):
            name, data = self._file()
            files[self._place(name, files)] = data
        links = {}
        for _number in range(self._chance.choice((0, 0, 0, 1, 2))):
            target = self._chance.choice(("..", ".", "OUTSIDE", "OUTSIDE/kept.png", "missing",
                                          *(Path(name).name for name in list(files)[:2])))
            links[self._place(self._name(self._chance.choice(self.ENDINGS)), files)] = target
        return Case(files, links, self._actions(list(files) + list(links)), self._seed)

    # --- the files ---
    def _file(self) -> "tuple":
        kind = self._chance.choice(("good", "good", "damaged", "damaged", "zip", "zip", "disc", "noise", "parts",
                                    "empty", "seven"))
        name, data = self._chance.choice(sorted(self._good.items()))
        name = Path(name).name
        if kind == "damaged":
            data = self._damaged(data)
        elif kind == "zip":
            name, data = self._chance.choice(("pack.zip", "mod.iwd", "pack.ZIP", "game.zip")), self._zip(0)
        elif kind == "disc":
            name, data = self._disc()
        elif kind == "noise":
            data = bytes(self._chance.randrange(256) for _ in range(self._chance.choice((1, 4, 100, 5000))))
            start = self._chance.choice((b"", b"PK\x03\x04", b"Rar!\x1a\x07\x01\x00", b"7z\xbc\xaf'\x1c", b"IWi",
                                         b"DDS ", b"\x89PNG\r\n\x1a\n", b"LIVE", b"PIRS", b"CON ", b"IWff", b"GIF89a",
                                         b"\x34\x12\xaa\x55\x02\0\0\0", b"VTF\0"))
            data = start + data
            name = "noise" + self._chance.choice(self.ENDINGS)
        elif kind == "parts":
            whole, size = self._zip(0), self._chance.choice((64, 300))
            piece = self._chance.randrange(max(1, len(whole) // size))
            name = self._chance.choice((f"split.zip.{piece + 1:03}", f"split.part{piece + 1}.rar",
                                        f"split.z{piece + 1:02}", "split.zip"))
            data = whole[piece * size:(piece + 1) * size]
        elif kind == "empty":
            data = b""
        elif kind == "seven":
            name, data = "pack.7z", self._seven()
        if self._chance.random() < 0.25:
            name = self._name(Path(name).suffix)
        return name, data

    def _damaged(self, data: bytes) -> bytes:
        for _time in range(self._chance.choice((1, 1, 2, 3))):
            if data:
                data = next(iter(self._damage.of(data, self._chance.randint(1, 7))))
                data = self._chance.choice(list(self._damage.of(data, 7)) or [data]) if data else data
        return data

    def _zip(self, depth: int) -> bytes:
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w", self._chance.choice((zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED))) as archive:
            for _number in range(self._chance.randint(0, 5)):
                name, data = self._chance.choice(sorted(self._good.items()))
                if depth < 3 and self._chance.random() < 0.2:
                    name, data = "inner.zip", self._zip(depth + 1)
                elif self._chance.random() < 0.3:
                    data = self._damaged(data)
                if self._chance.random() < 0.4:
                    name = self._chance.choice(self.ARCHIVE_NAMES)
                if self._chance.random() < 0.02:
                    data = bytes(3_000_000)                  # much out of little
                try:
                    archive.writestr(name, data)
                except (ValueError, UnicodeError, zipfile.LargeZipFile):
                    pass
        data = bytearray(packed.getvalue())
        if self._chance.random() < 0.1:                      # says it is locked
            for at in (6, data.find(b"PK\x01\x02") + 8):
                if 0 <= at < len(data):
                    data[at] |= 1
        return self._damaged(bytes(data)) if self._chance.random() < 0.3 else bytes(data)

    def _disc(self) -> "tuple":
        inside = {}
        for _number in range(self._chance.randint(0, 4)):
            name, data = self._chance.choice(sorted(self._good.items()))
            if self._chance.random() < 0.3:
                name, data = "main/iw_00.iwd", self._zip(1)
            elif self._chance.random() < 0.3:
                name = self._chance.choice(("../up.ff", "a/b.ff", "maps/mp/x.ff", "x" * 40 + ".ff"))
            inside[name] = data
        if self._chance.random() < 0.7:
            inside["default.xex"] = made_up_xex(made_up_title(0x415607E6))
        kind = self._chance.choice(("disc", "dvd", "package", "update"))
        try:
            if kind == "disc":
                name, data = "game.iso", MadeUpXboxDisc(inside).data
            elif kind == "dvd":
                name, data = "game.iso", MadeUpDvd(inside, long_names=self._chance.random() < 0.5).data
            else:
                name = "0123456789ABCDEF0123456789ABCDEF0123456741"
                data = MadeUpXboxPackage(inside, scattered=self._chance.random() < 0.5, title=made_up_title(0x415607E6),
                                         **({"kind": MadeUpXboxPackage.UPDATE} if kind == "update" else {})).data
        except (ValueError, UnicodeError, KeyError, AssertionError, struct.error):
            return "game.iso", b""                           # the maker of made-up discs can't write this one
        if self._chance.random() < 0.4:
            data = self._damaged(data)
        return name, data

    def _seven(self) -> bytes:
        """A .7z of good files, some of the time locked or damaged; nothing where this computer has no 7-Zip."""
        if self._seven_zip is None:
            return b"7z\xbc\xaf'\x1c" + bytes(40)
        import subprocess
        with tempfile.TemporaryDirectory() as folder:
            for _number in range(self._chance.randint(1, 3)):
                name, data = self._chance.choice(sorted(self._good.items()))
                Path(folder, Path(name).name).write_bytes(data)
            lock = ["-pword", "-mhe=on"] if self._chance.random() < 0.15 else []
            target = Path(folder, "made.7z")
            subprocess.run([str(self._seven_zip.program), "a", "-mx=1", *lock, str(target), "."], cwd=folder,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
            data = target.read_bytes() if target.is_file() else b""
        return self._damaged(data) if self._chance.random() < 0.3 else data

    # --- names and places ---
    def _name(self, ending: str) -> str:
        words = [self._chance.choice(self.ODD_WORDS) for _ in range(self._chance.choice((1, 1, 2, 3)))]
        name = "".join(words).replace("/", "_") + ending
        while len(name.encode("utf-8")) > 250:
            name = name[1:]
        return name if name not in ("", ".", "..") else "x" + ending

    def _place(self, name: str, taken: Dict[str, bytes]) -> str:
        folders = [self._chance.choice(("pack", "My camos", "images", "main", "zone", "Call of Duty Black Ops", "é",
                                        "raw", "materials")) for _ in range(self._chance.choice((0, 0, 1, 1, 2, 4)))]
        place = "/".join([*folders, name])
        used = [*taken]
        if any(place == other or other.startswith(place + "/") or place.startswith(other + "/") for other in used):
            place = f"other {len(used)}/{place}"
        return place

    # --- what the player does ---
    def _actions(self, names: List[str]) -> List[list]:
        picks = [".", *names, *sorted({name.rsplit("/", 1)[0] for name in names if "/" in name}), "missing", "OUTPUT", "OUTSIDE"]
        actions = [["add", self._chance.choice(picks[:-3] or ["."])]]
        for _number in range(self._chance.randint(1, 9)):
            kind = self._chance.choice(("add", "press", "press", "press", "remove", "stop", "full", "forget",
                                        "unsure add", "unsure drop", "delete camos", "delete file", "spoil list"))
            actions.append([kind, self._chance.choice(picks), self._chance.randrange(12)])
        actions.append(["press", ".", 0])
        return actions


class Snapshot:
    """What lies in a folder, to see that nothing in it changed."""

    def __init__(self, folder: Path) -> None:
        self.entries = {}
        for root, folders, files in os.walk(folder):
            for name in folders + files:
                path = os.path.join(root, name)
                if os.path.islink(path):
                    self.entries[path] = ("link", os.readlink(path))
                elif os.path.isfile(path):
                    with open(path, "rb") as file:
                        self.entries[path] = ("file", hashlib.sha1(file.read()).hexdigest())
                else:
                    self.entries[path] = ("folder", "")


class Log:
    def __init__(self) -> None:
        self.lines: List[str] = []

    def info(self, line: str) -> None:
        self.lines.append(line)

    def progress(self, _share) -> None:
        pass


class StopAfter(threading.Event):
    def __init__(self, questions: int) -> None:
        super().__init__()
        self._left = questions

    def is_set(self) -> bool:
        self._left -= 1
        return self._left < 0


class TooLong(BaseException):
    pass


class Trial:
    """One case, played through in a folder of its own."""
    SECONDS = 30
    OURS = ("camos", "arms", "unsure", "camo_and_glove_sources.json", ImportLock.FILE,
            "camo_and_glove_sources.json" + SourceList.SET_ASIDE)

    def __init__(self, case: Case, seven_zip: Optional[SevenZip] = None) -> None:
        self.case = case
        self._seven_zip = seven_zip
        self.broken: List[str] = []                  # the promises that did not hold

    def run(self) -> List[str]:
        with tempfile.TemporaryDirectory(prefix="random-input-") as folder:
            self._root = Path(folder)
            self.output, self.player, self.outside = (self._root / name for name in ("output", "player", "outside"))
            (self.output / "data" / "cod3").mkdir(parents=True)
            self.outside.mkdir()
            (self.outside / "kept.png").write_bytes(GoodFiles.pictures()["png_c.png"])
            self._lay_out()
            self._log = Log()
            self._spoiled = False
            self._kept = Snapshot(self.player).entries, Snapshot(self.outside).entries
            self._gone: List[str] = []
            with self._time_limit():
                try:
                    for action in self.case.actions:
                        self._do(*action)
                except TooLong:
                    self.broken.append(f"still working after {self.SECONDS} s")
            self._check()
        return self.broken

    def _lay_out(self) -> None:
        self.player.mkdir()
        for name, data in self.case.files.items():
            path = self.player / name
            try:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            except (OSError, ValueError):
                pass                                 # this drive takes no such name
        for name, target in self.case.links.items():
            path = self.player / name
            try:
                path.parent.mkdir(parents=True, exist_ok=True)
                os.symlink(target.replace("OUTSIDE", str(self.outside)), path)
            except (OSError, ValueError, NotImplementedError):
                pass

    def _time_limit(self):
        trial = self

        class Alarm:
            def __enter__(self) -> None:
                if hasattr(signal, "SIGALRM") and threading.current_thread() is threading.main_thread():
                    signal.signal(signal.SIGALRM, self._ring)
                    signal.alarm(trial.SECONDS)

            def __exit__(self, *_error) -> None:
                if hasattr(signal, "SIGALRM") and threading.current_thread() is threading.main_thread():
                    signal.alarm(0)

            @staticmethod
            def _ring(*_) -> None:
                raise TooLong()

        return Alarm()

    def _path(self, pick: str) -> Path:
        return {"OUTPUT": self.output, "OUTSIDE": self.outside, ".": self.player}.get(pick) or self.player / pick

    def _do(self, kind: str, pick: str, number: int = 0) -> None:
        sources, place = Sources(self.output), self._path(pick)
        get_seven_zip = lambda: self._seven_zip
        press = lambda cancel: sources.convert(self._log, cancel, get_seven_zip)
        work: Dict[str, Callable[[], object]] = {
            "add": lambda: sources.add([place]),
            "remove": lambda: sources.remove([place]),
            "press": lambda: press(threading.Event()),
            "stop": lambda: press(StopAfter(number)),
            "full": lambda: self._press_on_a_full_drive(press, number),
            "forget": lambda: (self.output / "data" / "cod3" / "camo_and_glove_sources.json").unlink(missing_ok=True),
            "unsure add": lambda: Unsure(self.output).add([thing.asset_id for thing in Unsure(self.output).things()]),
            "unsure drop": lambda: Unsure(self.output).drop(
                [thing.asset_id for thing in Unsure(self.output).things()][:number]),
            "delete camos": lambda: [kind_of(self.output).remove([e.asset_id for e in kind_of(self.output).entries()]
                                                                 [:number]) for kind_of in KINDS],
            "delete file": lambda: self._delete_of_the_player(place),
            "spoil list": lambda: self._spoil_a_list(number),
        }
        try:
            work[kind]()
        except (SetupError, Cancelled) as end:
            self._log.info(str(end))                  # what the page tells the player
        except TooLong:
            raise
        except BaseException as error:
            where = traceback.extract_tb(error.__traceback__)[-1]
            self.broken.append(f"\"{kind}\" ended in {type(error).__name__}: {error} "
                               f"({Path(where.filename).name} line {where.lineno})")

    def _press_on_a_full_drive(self, press, number: int) -> None:
        with FailingDrive(number):
            press(threading.Event())

    def _delete_of_the_player(self, place: Path) -> None:
        """The player takes a file away themselves, between adding it and the next press."""
        if place.is_file() and not place.is_symlink() and self.player in place.parents:
            place.unlink()
            self._kept[0].pop(str(place), None)

    def _spoil_a_list(self, number: int) -> None:
        """Something else wrote into a list of the game's folder."""
        lists = sorted((self.output / "data" / "cod3").rglob("index.tsv")) + sorted(
            (self.output / "data" / "cod3").glob("*.json"))
        if not lists:
            return
        chosen = lists[number % len(lists)]
        chance = random.Random(number)
        data = chosen.read_bytes()
        self._spoiled = True
        chosen.write_bytes(chance.choice((b"", b"\0" * 50, data[:len(data) // 2], data + b"\xff\xfe\n../x\ty\n",
                                          b"{\"sources\": 5}", b"[" * 3000, data.replace(b"\t", b" "))))

    def _check(self) -> None:
        for line in self._log.lines:
            if Fault.OWN in line:
                self.broken.append(f"a fault of the tool itself: {line}")
        if (Snapshot(self.player).entries, Snapshot(self.outside).entries) != self._kept:
            self.broken.append("the player's own files, or files outside, are not as they were")
        top = sorted(path.name for path in (self.output / "data" / "cod3").iterdir())
        if set(top) - set(self.OURS):
            self.broken.append(f"left in the game's folder: {sorted(set(top) - set(self.OURS))}")
        left = [str(path.relative_to(self.output)) for path in self.output.rglob("*.tmp")]
        if left:
            self.broken.append(f"half-written files left: {left}")
        if sorted(path.name for path in self._root.iterdir()) != ["output", "outside", "player"]:
            self.broken.append("something was written beside the folders")
        if not self._spoiled:
            self._check_the_libraries()

    def _check_the_libraries(self) -> None:
        for kind in KINDS:
            try:
                library: AssetLibrary = kind(self.output).library()
                if library.folder.is_dir():
                    for asset_id in library.ids():
                        for path in library.files_of(asset_id):
                            if not path.is_file():
                                self.broken.append(f"the {kind.NAME} list names a file that isn't there")
            except Exception as error:
                self.broken.append(f"the {kind.NAME} list can't be read: {type(error).__name__}: {error}")


class Search:
    """Case after case until the time is up."""

    def __init__(self, minutes: float, first_seed: int, keep_in: Path = FOUND, most_kept: int = 12) -> None:
        self._until = time.monotonic() + minutes * 60
        self._seed = first_seed
        self._keep_in = keep_in
        self._most_kept = most_kept
        self._seven_zip = SevenZip.installed()
        self.tried = 0
        self.found: Dict[str, str] = {}              # what broke -> the file the first such case is kept in

    def run(self) -> None:
        while time.monotonic() < self._until and len(self.found) < self._most_kept:
            case = CaseMaker(self._seed, self._seven_zip).case()
            broken = Trial(case, self._seven_zip).run()
            self.tried += 1
            self._seed += 1
            for what in broken:
                kind = "".join(letter for letter in what if not letter.isdigit())[:90]
                if kind not in self.found:
                    self.found[kind] = f"seed {case.seed}: {what}"
                    self._keep(case)
        print(f"{self.tried} cases tried, {len(self.found)} kinds of breakage"
              f"{'' if self._seven_zip else ' (no 7-Zip here)'}")
        for what in self.found.values():
            print("  " + what[:300])

    def _keep(self, case: Case) -> None:
        self._keep_in.mkdir(parents=True, exist_ok=True)
        (self._keep_in / f"case_{case.seed}.json").write_text(case.to_json(), encoding="utf-8")


def main() -> None:
    warnings.filterwarnings("ignore", module="zipfile")          # (names twice in a .zip are made on purpose)
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("--minutes", type=float, default=5)
    options.add_argument("--seed", type=int, default=1)
    options.add_argument("--keep-in", type=Path, default=FOUND)
    chosen = options.parse_args()
    Search(chosen.minutes, chosen.seed, chosen.keep_in).run()


if __name__ == "__main__":
    main()
