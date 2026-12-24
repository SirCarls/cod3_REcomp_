"""[pkg-1215] 2026-12-15 The ReXGlue SDK on its own, for a game that borrows parts of it without being built on it
(borrowed_sdk.py: Big Red One and Finest Hour).

Owner 2026-12-15 20:21 UTC: "Please be careful and make sure each game can be play independent of having another
game." These are the same Tools and SDK steps, with the same pinned commit and patches, as in every rexglue game's build
(pipeline.Pipeline), so whichever game is built first in a work folder makes the SDK and the others reuse it."""
from __future__ import annotations

import threading
from pathlib import Path
from typing import List

from . import sdk_builds
from .common import IS_WINDOWS, Install, Log, read_json
from .pipeline import BuildOptions, Pipeline, Step


class SharedSdk(Pipeline):
    """Only the Tools and ReXGlue SDK steps of Call of Duty 3's pipeline: no disc, no game, nothing in the output."""

    def __init__(self, output_dir: str, work_dir: str, jobs: int, install_deps: bool, log: Log,
                 cancel: threading.Event):
        # Tracy makes no difference to what is borrowed, so an SDK built with it stays as it is.
        tracy = bool(read_json(sdk_builds.for_system(IS_WINDOWS).stamp(Path(work_dir))).get("tracy"))
        super().__init__(BuildOptions(output_dir=output_dir, work_dir=work_dir, jobs=jobs, install_deps=install_deps,
                                      build_linux=True, build_windows=False, build_recomp=True, appimage=False,
                                      upscale_textures=False, trace_build=False, cleanup=False, keep_sdk=True,
                                      tracy=tracy),
                         log, cancel)

    def steps(self) -> List[Step]:
        return [Step("Tools", self.dependencies, "tools"), Step("ReXGlue SDK", self.sdk, "sdk")]

    @property
    def protected(self) -> List[Path]:
        return [self.out]

    @property
    def _needs_rust(self) -> bool:
        return False   # no ripper here

    # The steps write into the log of the game's own build, which stays where that build put it.
    def _start_log(self) -> None:
        pass

    def _keep_log_in_output(self) -> None:
        pass

    def _say_done(self, minutes: float) -> None:
        self.log.info(f"The ReXGlue SDK is ready ({minutes:.0f} min).")

    def downloads(self) -> List[Install]:
        """What the two steps would download or install on this PC."""
        return self.install_plan(recomp=True)

    def build(self) -> None:
        """Runs the two steps."""
        self.run()


__all__ = ["SharedSdk"]
