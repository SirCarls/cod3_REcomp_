"""Reads data/dependencies.json: every program and source the tool downloads, with its version, files and places.

The rest of the tool asks here by name and system ("cmake", "linux x86_64") and holds no version, address or checksum of
its own, so moving to a new version changes the data file alone (tools/update_dependency.py does that).

Systems are written "linux x86_64", "windows x86_64" or "macos aarch64"; "macos any" stands for a file that is the same
for every processor, "any" for one that is the same everywhere. How the names and addresses in the file are filled in:
{version} and the program's own "values", and {name}, the file's name.
"""
from __future__ import annotations

import base64
import json
import platform
import sys
from functools import lru_cache
from pathlib import Path
from typing import Dict, List, Optional
from urllib.parse import quote

from .common import SetupError
from .pinned_files import PinnedFile, PinnedSource, SourceRecord, site_of

TABLE_FILE = Path(__file__).resolve().parent.parent / "data" / "dependencies.json"
COMMITS_FILE = TABLE_FILE.with_name("source_commits.json")


class ThisSystem:
    """The system the tool runs on, in the table's words."""

    @staticmethod
    def name() -> str:
        system = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")
        processor = platform.machine().lower()
        return f"{system} {dict(amd64='x86_64', arm64='aarch64').get(processor, processor)}"


class Dependency:
    """One program at its one version: its files for each system, and the places that have them."""

    def __init__(self, name: str, entry: dict) -> None:
        self.name = name
        self.version: str = entry["version"]
        self.licence: str = entry["licence"]
        self.note: str = entry.get("note", "")
        self.maker: str = entry.get("maker", "")
        # The address whose file the makers replace with every change (c3w/ripper_downloads.py), or "".
        self.current_release: str = entry.get("current_release", "")
        self.systems: List[str] = list(entry["files"])
        self._entry = entry

    def file(self, system: str) -> PinnedFile:
        entry = self._file_entry(system)
        name = self._filled_in(entry["name"])
        places = [self._filled_in(place, name) for place in entry.get("places", self._entry["places"])]
        not_there = entry.get("not_at", [])   # sites that don't have this version (the update command notes them)
        addresses = [place for place in places if site_of(place) not in not_there]
        if self.current_release:   # it has the tested file until they replace it
            addresses.append(self.current_release)
        return PinnedFile(name, entry["size"], entry["sha256"], tuple(addresses))

    def folder(self, system: str) -> str:
        """Where the programs are inside the unpacked archive; "." when they are at its top."""
        return self._filled_in(self._file_entry(system).get("folder", "."))

    def what(self, system: str) -> str:
        """What it is and what it is for, in the words of the approval list."""
        return self._filled_in(self._file_entry(system).get("what", self._entry["what"]))

    def size_text(self, system: str) -> str:
        unpacked = self._file_entry(system).get("unpacked")
        return self.file(system).size_text() + (f", {unpacked} unpacked" if unpacked else "")

    def has(self, system: str) -> bool:
        return self._matching(system) is not None

    def checksum_list(self) -> str:
        """The maker's own published list of SHA-256 values, or "" when there is none."""
        return self._filled_in(self._entry.get("checksum_list", ""))

    def _matching(self, system: str) -> Optional[str]:
        for wanted in (system, f"{system.split()[0]} any", "any"):
            if wanted in self._entry["files"]:
                return wanted
        return None

    def _file_entry(self, system: str) -> dict:
        matching = self._matching(system)
        if matching is None:
            raise SetupError(f"There is no {self.name} for {system} in {TABLE_FILE.name}.")
        return self._entry["files"][matching]

    def _filled_in(self, text: str, name: str = "") -> str:
        values = {**self._entry.get("values", {}), "version": self.version}
        if name:
            values["name"] = quote(name)
        for key, value in values.items():
            text = text.replace("{" + key + "}", value)
        return text


class DependencyTable:
    """The whole table."""

    def __init__(self, data: dict) -> None:
        self.data = data
        self.programs: Dict[str, Dependency] = {name: Dependency(name, entry)
                                                for name, entry in data["programs"].items()}
        self.sources: Dict[str, PinnedSource] = self._sources("sources")
        # The SDK's submodules, by the name of their folder in thirdparty/, at the commits the SDK names. Finest Hour
        # and Big Red One use some of them too.
        self.sdk_parts: Dict[str, PinnedSource] = self._sources("sdk_parts")

    @classmethod
    @lru_cache(maxsize=None)
    def of_this_tool(cls) -> DependencyTable:
        return cls.read(TABLE_FILE)

    @classmethod
    def read(cls, path: Path) -> DependencyTable:
        try:
            return cls(json.loads(path.read_text(encoding="utf-8")))
        except (OSError, ValueError, KeyError) as problem:
            raise SetupError(f"{path} is missing or damaged ({problem!r}): get the setup tool again.")

    @staticmethod
    def source_record(source: PinnedSource) -> Optional[SourceRecord]:
        """What git keeps for the source's commit, or None when data/source_commits.json doesn't have that one."""
        try:
            entry = json.loads(COMMITS_FILE.read_text(encoding="utf-8")).get(source.commit)
        except (OSError, ValueError) as problem:
            raise SetupError(f"{COMMITS_FILE} is missing or damaged ({problem!r}): get the setup tool again.")
        return SourceRecord(base64.b64decode(entry["commit"]), entry["submodules"]) if entry else None

    def _sources(self, group: str) -> Dict[str, PinnedSource]:
        return {name: PinnedSource(name, entry["commit"], tuple(entry["places"]),
                                   tuple(self._archive(archive) for archive in entry.get("archives", ())))
                for name, entry in self.data[group].items()}

    @staticmethod
    def _archive(entry: dict) -> PinnedFile:
        address = entry["address"]
        return PinnedFile(address.rsplit("/", 1)[1], entry["size"], entry["sha256"], (address,))
