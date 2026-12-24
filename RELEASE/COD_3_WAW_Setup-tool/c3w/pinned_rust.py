"""The project's own Rust: the parts of one Rust release, each a pinned file, put together in one folder.

Rust's usual installer (rustup) has no fixed version and trusts whatever list its site hands out. A Rust release is a
handful of archives with an installation list each, so the tool downloads exactly the ones it needs and unpacks them
itself: the same files rustup would put there, checked against values that are part of this project.
"""
from __future__ import annotations

import os
from pathlib import Path
from typing import List, Sequence

from .common import Install, Log, SetupError, extract_archive, safe_rmtree, write_json, read_json
from .dependency_table import DependencyTable
from .pinned_download import PinnedDownloader

# What Rust calls the systems its programs run on
LINUX = "x86_64-unknown-linux-gnu"
# The Windows Rust that brings its own linker (the other kind, x86_64-pc-windows-msvc, links with Visual Studio's).
WINDOWS = "x86_64-pc-windows-gnu"
# For macOS, not used or tested yet: Intel and Apple processors
MAC_INTEL = "x86_64-apple-darwin"
MAC_APPLE = "aarch64-apple-darwin"


class PinnedRust:
    """The table's Rust in a folder of its own (<tools>/rust/<version>), for one system and the systems it builds
    for."""

    def __init__(self, rust_folder: Path, system: str) -> None:
        self.release = DependencyTable.of_this_tool().programs["rust"]
        self.folder = Path(rust_folder) / self.release.version
        self.system = system
        self.record = self.folder / "parts.json"   # the parts that are completely unpacked: {name: SHA-256}

    @property
    def cargo(self) -> Path:
        return self.folder / "bin" / ("cargo.exe" if self.system == WINDOWS else "cargo")

    @property
    def rustc(self) -> Path:
        return self.cargo.with_name(self.cargo.name.replace("cargo", "rustc"))

    def wanted(self, builds_for: Sequence[str] = ()) -> List[str]:
        """The parts it takes to build programs for this system and for the ones in `builds_for`."""
        parts = [f"rustc {self.system}", f"cargo {self.system}"]
        for target in dict.fromkeys((self.system, *builds_for)):
            parts.append(f"rust-std {target}")
        if self.system == WINDOWS:
            parts.append(f"rust-mingw {WINDOWS}")   # its linker; on Linux the system's MinGW-w64 links
        return parts

    def missing(self, builds_for: Sequence[str] = ()) -> List[str]:
        unpacked = read_json(self.record)
        return [part for part in self.wanted(builds_for) if unpacked.get(part) != self.release.file(part).sha256]

    def is_ready(self) -> bool:
        """It can build programs for this system."""
        return not self.missing()

    def install(self, downloads: Path, downloader: PinnedDownloader, approval: Install, log: Log,
                builds_for: Sequence[str] = ()) -> None:
        """Downloads and unpacks what is missing. A part counts as unpacked only when all of it is in place."""
        for part in self.missing(builds_for):
            archive = downloader.fetch(self.release.file(part), downloads, approval)
            self._unpack(archive, log)
            write_json(self.record, {**read_json(self.record), part: self.release.file(part).sha256})

    def _unpack(self, archive: Path, log: Log) -> None:
        """Puts the archive's files where its own installation lists say (one manifest.in for each component:
        "file:bin/rustc", or "dir:share/doc" for a whole folder)."""
        loose = self.folder.with_name("unpacking")
        if loose.exists():
            safe_rmtree(loose, self.folder.parent, [], log)
        extract_archive(archive, loose, log)
        try:
            top = loose / archive.name[:-len(".tar.xz")]
            for component in (top / "components").read_text(encoding="utf-8").split():
                for line in (top / component / "manifest.in").read_text(encoding="utf-8").splitlines():
                    kind, _, path = line.partition(":")
                    if kind not in ("file", "dir") or not path:
                        raise SetupError(f"{archive.name}: its installation list has an unknown line: {line}")
                    self._put_in_place(top / component / path, self.folder / path, log)
        except OSError as problem:
            raise SetupError(f"{archive.name} couldn't be unpacked: {problem}")
        finally:
            safe_rmtree(loose, self.folder.parent, [], log)

    def _put_in_place(self, source: Path, target: Path, log: Log) -> None:
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.is_dir():
            safe_rmtree(target, self.folder, [], log)
        os.replace(source, target)
