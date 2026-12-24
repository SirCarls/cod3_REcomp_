"""Capstone, the disassembler xboxrecomp's steps import: the one ready-made package (wheel) that fits this Python."""
from __future__ import annotations

import sysconfig
from typing import Optional

from .dependency_table import DependencyTable, ThisSystem
from .pinned_files import PinnedFile


class PinnedCapstone:
    """The table's Capstone, as pip installs it."""

    def __init__(self) -> None:
        self.release = DependencyTable.of_this_tool().programs["capstone"]

    @property
    def version(self) -> str:
        return self.release.version

    def wheel(self) -> Optional[PinnedFile]:
        """The wheel for the Python this tool runs in, or None when the table has none."""
        system = ThisSystem.name()
        if "musl" in str(sysconfig.get_config_var("HOST_GNU_TYPE")):   # Alpine and others with another C library
            system = system.replace("linux ", "linux musl ")
        return self.release.file(system) if self.release.has(system) else None

    def sites_text(self) -> str:
        """Where the download may come from, for the approval list; pip's own PyPI when no wheel is known."""
        wheel = self.wheel()
        return wheel.sites_text() if wheel else "pypi.org"

    def requirement(self) -> str:
        """pip's list of what to install: Capstone alone, at its version, as one of the known wheels. pip checks the
        wheel against these SHA-256 values and installs nothing else."""
        hashes = (f"--hash=sha256:{self.release.file(system).sha256}" for system in self.release.systems)
        return " \\\n    ".join([f"capstone=={self.version}", *hashes]) + "\n"
