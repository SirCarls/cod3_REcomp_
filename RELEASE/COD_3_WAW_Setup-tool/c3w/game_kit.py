"""What a game's version for one system is compiled with and packed with. [portable-1221] 2026-12-22

LinuxKit is this PC's clang and the SDK built with it. WindowsKit is llvm-mingw and the SDK built with that, the same
on Linux and on Windows, so a Windows program is made one way whichever system makes it (cross.py). The build steps
of Call of Duty 3 (pipeline.py) and of the other Xbox 360 games (x360_ports.py) are written once and ask the kit they
are given."""
from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Callable, List, Sequence, Tuple

from . import binaries, cross


class GameKit:
    """One system's compiler, SDK and libraries."""
    system = ""               # "linux" or "windows", as the games' record files say it
    label = ""                # as the log says it
    build_name = ""           # its build folder's name in a game project's out/build
    links_for_this_pc = True  # its programs are linked by this PC's own linker, which may then be chosen (build_speed)
    # Every kit also has toolchain_file (CMake's, or None) and sdk_install.

    def program_file(self, name: str) -> str:
        """A game program's file name: cod3, or cod3.exe."""
        raise NotImplementedError

    def compilers(self) -> List[Path]:
        raise NotImplementedError

    def configure_args(self) -> List[str]:
        """The CMake arguments that choose the compiler and the SDK."""
        raise NotImplementedError

    def library_folders(self) -> List[Path]:
        """Where the libraries a game brings along are, besides its own build folder."""
        raise NotImplementedError

    def libraries_built_in(self, folder: Path) -> List[Path]:
        """The libraries a game's build left next to its program."""
        raise NotImplementedError

    def system_library_check(self) -> Callable[[str], bool]:
        """Says of a library's name whether every PC with this system has it."""
        raise NotImplementedError

    def missing_text(self, game: str, missing: Sequence[Tuple[str, str]]) -> str:
        """What to tell the user when a game needs libraries that are nowhere (binaries.gather's pairs)."""
        raise NotImplementedError


@dataclass(frozen=True)
class LinuxKit(GameKit):
    c_compiler: Path
    cxx_compiler: Path
    sdk_install: Path

    system = "linux"
    label = "Linux"
    build_name = "release"
    toolchain_file = None

    def program_file(self, name: str) -> str:
        return name

    def compilers(self) -> List[Path]:
        return [self.c_compiler, self.cxx_compiler]

    def configure_args(self) -> List[str]:
        # No package registry: ~/.cmake/packages can name another SDK, which find_package would take if this one's
        # install were missing.
        return ["-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_C_COMPILER={self.c_compiler}",
                f"-DCMAKE_CXX_COMPILER={self.cxx_compiler}", f"-DCMAKE_PREFIX_PATH={self.sdk_install}",
                "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF"]

    def library_folders(self) -> List[Path]:
        return [self.sdk_install / "lib", self.sdk_install / "bin"]

    def libraries_built_in(self, folder: Path) -> List[Path]:
        return sorted(Path(folder).glob("*.so"))

    def system_library_check(self) -> Callable[[str], bool]:
        return binaries.linux_system_libraries().__contains__

    def missing_text(self, game: str, missing: Sequence[Tuple[str, str]]) -> str:
        return (f"{game} needs libraries that aren't on this computer or in the build:\n"
                + "\n".join(f"  {library} (needed by {file})" for file, library in missing)
                + "\nInstall them (or run the build with 'Install missing tools' on) and build again.")


@dataclass(frozen=True)
class WindowsKit(GameKit):
    toolchain_file: Path   # what cross.prepare wrote
    toolchain_bin: Path    # llvm-mingw's programs
    sdk_install: Path      # the SDK built for Windows
    rexglue: Path          # the code translator that runs on this system (sdk_builds.for_system)

    system = "windows"
    label = "Windows"
    build_name = "mingw"
    links_for_this_pc = False

    def program_file(self, name: str) -> str:
        return name + ".exe"

    def compilers(self) -> List[Path]:
        return [cross.program(self.toolchain_bin, "clang")]

    def configure_args(self) -> List[str]:
        return cross.common_args(self.toolchain_file) + [f"-DCMAKE_PREFIX_PATH={self.sdk_install}",
                                                         f"-DREXGLUE_CODEGEN={self.rexglue}"]

    def library_folders(self) -> List[Path]:
        return [self.sdk_install / "bin", cross.runtime_dll_folder(self.toolchain_bin)]

    def libraries_built_in(self, folder: Path) -> List[Path]:
        return sorted(Path(folder).glob("*.dll"))

    def system_library_check(self) -> Callable[[str], bool]:
        return cross.is_windows_system_dll

    def missing_text(self, game: str, missing: Sequence[Tuple[str, str]]) -> str:
        return (f"{game} for Windows needs DLLs that are neither built with it nor part of Windows: "
                + ", ".join(sorted({library for _, library in missing})))


__all__ = ["GameKit", "LinuxKit", "WindowsKit"]
