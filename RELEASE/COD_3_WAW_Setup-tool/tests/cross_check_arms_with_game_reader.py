"""Checks that the game reads an arms file as the converter does.

    python3 tests/cross_check_arms_with_game_reader.py <describe_arms program> <file.c3arms>...

The game's reader describes each file (describe_arms is built from recomp/src/game/gloves/tests; it runs the code the
game runs), with a checksum over every corner and one over every triangle. The converter's reader reads the same
file, packs the numbers it found anew, and must come to the same lines. Ends with code 1 if anything differs.

This is the proof that a file from the converter is a file the game takes. The unit tests can't give it: they only
check the converter against itself."""
from __future__ import annotations

import subprocess
import sys
import zlib
from pathlib import Path
from typing import List

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w.converters.gloves.arms import Arms, ArmsSurface         # noqa: E402  (the path line comes first)
from c3w.converters.gloves.arms_file import ArmsFile             # noqa: E402


class ArmsCrossCheck:
    def __init__(self, describe_arms: Path) -> None:
        self._describe_arms = describe_arms

    def run(self, files: List[Path]) -> bool:
        wrong = 0
        for file in files:
            result = subprocess.run([str(self._describe_arms), str(file)], capture_output=True, text=True, check=False)
            from_the_game = result.stdout.splitlines()
            from_here = self._lines(ArmsFile().read(file.read_bytes()))
            if from_the_game != from_here:
                wrong += 1
                print(f"DIFFERS: {file}\n  the game: {from_the_game}\n  converter: {from_here}")
        print(f"{len(files)} arms files read by both readers, {wrong} differences")
        return not wrong

    def _lines(self, arms: Arms) -> List[str]:
        joints = sum(place is not None for place in arms.joints)
        return [f'arms "{arms.name}" joints {joints} surfaces {len(arms.surfaces)} corners {arms.corner_count}',
                *map(self._surface_line, arms.surfaces)]

    @staticmethod
    def _surface_line(surface: ArmsSurface) -> str:
        data = ArmsFile()._surface_bytes(surface)[ArmsFile.SURFACE.size:]      # the corners, then the triangles
        corner_bytes = ArmsFile.CORNER.size * len(surface.corners)
        material = surface.material
        pictures = " ".join(f'"{material.pictures.get(use, "")}"' for use in ArmsFile.USES)
        return (f"  surface corners {len(surface.corners)} triangles {len(surface.triangles)} "
                f"look {ArmsFile.LOOKS.index(material.look)} both_sides {int(material.both_sides)} "
                f"numbers {zlib.crc32(data[:corner_bytes]):08x} order {zlib.crc32(data[corner_bytes:]):08x} "
                f"pictures {pictures}")


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sys.exit(0 if ArmsCrossCheck(Path(sys.argv[1])).run([Path(name) for name in sys.argv[2:]]) else 1)
