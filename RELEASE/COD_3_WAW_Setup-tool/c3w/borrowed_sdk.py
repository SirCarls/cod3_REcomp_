"""What Big Red One and Finest Hour take from the ReXGlue SDK. [portable-1221] 2026-12-21

Neither game is built on the SDK, but both use three parts of it: its static SDL3 (the window, sound and gamepads),
Dear ImGui (the F2 window) and FFmpeg's source (Finest Hour's films). On Linux their builds therefore start with the
SDK's own steps (shared_sdk.py). These make the SDK in the work folder the first time, bring it up to date when the
project's patches have changed, and otherwise find it ready.

No other SDL3 is ever used. The system's was, until now, when the work folder had no SDK. It lacks the project's fixes
to SDL3 (patches 0316, 0351, 0352 and 0372), and a game built with it needs SDL3 installed on every PC it is copied to.
Now the build stops when the SDK can't be made, and says why.

For Windows bro_windows.py builds SDL3 from the same commit; when the work folder has no SDK, that source, Dear
ImGui's and FFmpeg's are fetched at the SDK's commits. The project's fixes to SDL3 only change code for Linux, so
the Windows version doesn't miss any; tests/test_borrowed_sdk.py fails when that is no longer so."""
from __future__ import annotations

import threading
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional

from .common import Cancelled, Install, Log, SetupError


@dataclass(frozen=True)
class SdkParts:
    """The parts of the SDK in a work folder (None: not there)."""
    sdl3: Optional[Path] = None      # its static SDL3, as a CMake package
    ffmpeg: Optional[Path] = None    # FFmpeg 4.4's source (fh/cmake/fh_ffmpeg.cmake builds what the films need)
    imgui: Optional[Path] = None     # Dear ImGui's source

    @classmethod
    def in_work_folder(cls, layout) -> "SdkParts":
        """What is there now. `layout`: the game's (bro.Layout, fh.Layout)."""
        def folder_with(folder: Path, file: str) -> Optional[Path]:
            return folder if (folder / file).is_file() else None

        sources = Path(layout.sdk) / "thirdparty"
        return cls(sdl3=folder_with(Path(layout.sdk_sdl3), "SDL3Config.cmake"),
                   ffmpeg=folder_with(sources / "FFmpeg", "configure"),
                   imgui=folder_with(sources / "imgui", "imgui.h"))

    def missing(self) -> List[str]:
        names = (("SDL3", self.sdl3), ("FFmpeg's source", self.ffmpeg), ("Dear ImGui", self.imgui))
        return [name for name, folder in names if folder is None]


class BorrowedSdk:
    """The SDK in the build of a game that borrows from it."""

    def __init__(self, game: str, options, layout, work: Path, log: Log, cancel: threading.Event):
        from .shared_sdk import SharedSdk   # here, because it brings in the whole pipeline
        self._game, self._layout, self._log = game, layout, log
        self._sdk = SharedSdk(options.output_dir, str(work), options.jobs, options.install_deps, log, cancel)

    def downloads(self) -> List[Install]:
        """What making the SDK would download or install on this PC, for the build's one approval list."""
        return self._sdk.downloads()

    def make(self) -> SdkParts:
        """Makes the SDK or brings it up to date, and returns its parts. A SetupError says why there are none."""
        self._log.step("ReXGlue SDK (SDL3 for the window, sound and gamepads; Dear ImGui; FFmpeg)")
        try:
            self._sdk.build()
        except Cancelled:
            raise
        except Exception as e:  # noqa: BLE001 - its downloads, its tools, its compile: all reported the same way
            raise SetupError(f"{self._game} gets its window, sound and gamepads from the ReXGlue SDK's SDL3, and the "
                             f"SDK couldn't be made: {e}") from None
        parts = SdkParts.in_work_folder(self._layout)
        if parts.missing():
            raise SetupError(f"The ReXGlue SDK in {self._layout.sdk} has no {' and no '.join(parts.missing())}, which "
                             f"{self._game}'s build needs. Delete that folder and build again to have it made anew.")
        return parts
