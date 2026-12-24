"""Where the ReXGlue SDK's builds are in a work folder. [portable-1221] 2026-12-22

One checkout of the SDK (rexglue-sdk/) is built for up to two systems: with this PC's clang for the games' Linux
versions, and with llvm-mingw for their Windows versions, on Linux and on Windows alike (cross.py). Each build has
its own folders in the checkout and its own file saying what it was built from."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

from .common import read_json


@dataclass(frozen=True)
class SdkBuild:
    name: str         # its folders in the checkout's out/build and out/install
    stamp_name: str   # its file in the work folder: what it was built from

    def build_folder(self, checkout: Path) -> Path:
        return Path(checkout) / "out" / "build" / self.name

    def install_folder(self, checkout: Path) -> Path:
        return Path(checkout) / "out" / "install" / self.name

    def stamp(self, work: Path) -> Path:
        return Path(work) / self.stamp_name

    def is_installed(self, checkout: Path) -> bool:
        return (self.install_folder(checkout) / "lib" / "cmake" / "rexglue").exists()

    def is_current(self, checkout: Path, work: Path, built_from: dict) -> bool:
        """It is there, and was built from exactly this."""
        return read_json(self.stamp(work)) == built_from and self.is_installed(checkout)


FOR_LINUX = SdkBuild("linux-amd64", "sdk.stamp.json")
FOR_WINDOWS = SdkBuild("mingw", "sdk-mingw.stamp.json")


def for_system(windows: bool) -> SdkBuild:
    """The one whose programs run on that system. On the PC that builds, its rexglue translates the games' code,
    whichever version is made."""
    return FOR_WINDOWS if windows else FOR_LINUX


__all__ = ["SdkBuild", "FOR_LINUX", "FOR_WINDOWS", "for_system"]
