"""The Rust libraries the ripper is built with, as pinned files, so that cargo needs no site of its own.

Cargo checks every library against engine/Cargo.lock anyway. What this adds is a second place to get them from, and a
build that cargo makes without asking the network at all.
"""
from __future__ import annotations

import json
import re
from pathlib import Path
from typing import List

from . import common
from .common import Install, Log, extract_archive, safe_rmtree, write_json
from .pinned_download import PinnedDownloader
from .pinned_files import PinnedFile

class PinnedCrates:
    """A folder with the libraries unpacked, which cargo uses in place of its site (cargo calls it a directory
    source: https://doc.rust-lang.org/cargo/reference/source-replacement.html). Which libraries, versions and checksums:
    whatever Cargo.lock says, so there is no second list to keep in step."""

    SITE = "https://static.crates.io/crates"

    def __init__(self, folder: Path, lock_file: Path) -> None:
        self.folder = Path(folder)
        self.lock_file = Path(lock_file)

    def files(self) -> List[PinnedFile]:
        """Every library from crates.io that Cargo.lock names."""
        found = []
        for entry in self.lock_file.read_text(encoding="utf-8").split("[[package]]")[1:]:
            values = dict(re.findall(r'^(\w+) = "(.*)"$', entry, re.M))
            if "crates.io" in values.get("source", ""):
                name = f"{values['name']}-{values['version']}.crate"
                found.append(PinnedFile(name, None, values["checksum"], (f"{self.SITE}/{values['name']}/{name}",)))
        return found

    def prepare(self, downloads: Path, downloader: PinnedDownloader, approval: Install, log: Log) -> None:
        for crate in self.files():
            unpacked = self.folder / crate.name[:-len(".crate")]
            checksum = unpacked / ".cargo-checksum.json"   # what cargo compares with Cargo.lock; written last
            if common.read_json(checksum).get("package") == crate.sha256:
                continue
            archive = downloader.fetch(crate, downloads, approval)
            if unpacked.exists():
                safe_rmtree(unpacked, self.folder, [], log)
            extract_archive(archive, self.folder, log)
            write_json(checksum, {"files": {}, "package": crate.sha256})

    def cargo_arguments(self) -> List[str]:
        """What makes cargo take the libraries from here and leave the network alone."""
        folder = json.dumps(str(self.folder))   # quoted the way cargo's settings (TOML) want it
        return ["--offline", "--config", 'source.crates-io.replace-with="pinned"',
                "--config", f"source.pinned.directory={folder}"]
