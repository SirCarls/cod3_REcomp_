"""The folder a game's marketplace downloads are kept in, laid out as the console's hard drive had them."""
from __future__ import annotations

import os
import sys
import threading
import time
from pathlib import Path
from typing import Dict, FrozenSet, List

from .. import addons, common
from ..common import Cancelled, Log, SetupError
from ..stfs import StfsPackage


class ContentStore:
    """One title's downloads under <game>/userdata:

        0000000000000000/<title>/00000002/<package>/...           its files
        0000000000000000/<title>/Headers/00000002/<package>.header   without which the game doesn't mount it

    and a list of what this tool put there, the only things it takes out again."""

    CONTENT_ID_LETTERS = 40
    SPARE_ROOM = 64 << 20

    def __init__(self, game_folder: Path, title_id: int, list_name: str) -> None:
        self._title_id = title_id
        self._userdata = Path(game_folder) / "userdata"
        self._title = self._userdata / "0000000000000000" / f"{title_id:08X}"
        self._content = self._title / "00000002"
        self._list = self._userdata / list_name

    def installed(self) -> FrozenSet[str]:
        """What the packs that are there are kept as (catalog.MapPack.kept_as)."""
        return frozenset(row["id"][:self.CONTENT_ID_LETTERS] for row in self._rows()
                         if (self._content / row["id"]).is_dir())

    def put(self, package_file: Path, package_name: str, name: str, cancel: threading.Event, log: Log) -> None:
        """Copies a checked package's files. They go into a new folder first, which takes its place when whole."""
        self._must_be_a_package_name(package_name)
        self._content.mkdir(parents=True, exist_ok=True)
        final, new, old = (self._content / package_name, self._content / f".{package_name}.c3w-new",
                           self._content / f".{package_name}.c3w-old")
        for left_over in (new, old):
            common.safe_rmtree(left_over, self._userdata, [], log)
        try:
            with StfsPackage(package_file) as package:
                size = self._copy_files(package, new, name, cancel, log)
                display_name = package.display_name or name
            if final.exists():
                final.rename(old)
            new.rename(final)
            common.safe_rmtree(old, self._userdata, [], log)
            self._write_header(package_name, display_name, addons.package_license_mask(package_file))
        except BaseException:
            common.safe_rmtree(new, self._userdata, [], log)
            if old.exists() and not final.exists():
                old.rename(final)
            raise
        self._write_rows([row for row in self._rows() if row["id"] != package_name] + [
            {"id": package_name, "name": name, "bytes": size, "installed": time.strftime("%Y-%m-%d %H:%M:%S")}])

    def take_out(self, kept_as: str, log: Log) -> None:
        rows = self._rows()
        gone = [row for row in rows if row["id"][:self.CONTENT_ID_LETTERS] == kept_as]
        for row in gone:
            common.safe_rmtree(self._content / row["id"], self._content, [], log)
            self._header(row["id"]).unlink(missing_ok=True)
        self._write_rows([row for row in rows if row not in gone])

    def _copy_files(self, package: StfsPackage, new: Path, name: str, cancel: threading.Event, log: Log) -> int:
        entries = package.entries()
        size = sum(entry.size for entry in entries if not entry.is_dir)
        if common.free_space(self._content) < size + self.SPARE_ROOM:
            raise SetupError(f"Not enough free space for {name} ({common.human(size)}) in {self._content}")

        def stop_when_canceled() -> None:
            if cancel.is_set():
                raise Cancelled()
        new.mkdir()
        done = 0
        for entry in entries:
            target = new.joinpath(*entry.path.split("/"))
            if not common.is_within(target, new):
                raise SetupError(f"unsafe path {entry.path}")
            (target if entry.is_dir else target.parent).mkdir(parents=True, exist_ok=True)
            if not entry.is_dir:
                with open(target, "xb") as out:
                    package.copy_file(entry, out.write, stop_when_canceled)
                done += entry.size
                log.progress(done / max(size, 1), f"{name}: {entry.path}")
        return size

    # ------------------------------------------------------------------ the header and the list
    def _header(self, package_name: str) -> Path:
        return self._title / "Headers" / "00000002" / f"{package_name}.header"

    def _write_header(self, package_name: str, display_name: str, license_mask: int) -> None:
        """The licence mask follows in the PC's own byte order, as the SDK writes it."""
        header = self._header(package_name)
        header.parent.mkdir(parents=True, exist_ok=True)
        data = addons.content_header(package_name, display_name, self._title_id)
        if license_mask:
            data += license_mask.to_bytes(4, sys.byteorder)
        new = header.with_name(header.name + ".c3w-new")
        new.write_bytes(data)
        os.replace(new, header)

    @staticmethod
    def _must_be_a_package_name(name: str) -> None:
        if not addons.PACKAGE_NAME.match(name):
            raise SetupError(f"odd package name {name!r}")

    def _rows(self) -> List[Dict]:
        """Only rows this class could have written: the names in them become folders to delete."""
        data = common.read_json(self._list)
        rows = data.get("addons", []) if isinstance(data, dict) else []
        return [row for row in rows if isinstance(row, dict) and addons.PACKAGE_NAME.match(str(row.get("id", "")))]

    def _write_rows(self, rows: List[Dict]) -> None:
        common.write_json(self._list, {"version": 1, "addons": rows})
