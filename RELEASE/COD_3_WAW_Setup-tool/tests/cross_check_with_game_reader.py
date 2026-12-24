"""Checks the converter's files against the game's own reader.

    python3 tests/cross_check_with_game_reader.py <describe_camo program> <empty folder for the test files>

Writes camos of every form the converter writes (each file version, a large one, a flip book) into the folder, has
the game's reader describe them (describe_camo is built from recomp/src/game/camo/tests; it runs the code the game
runs), and compares what the game read with what was written. Ends with code 1 if anything differs.

This is the proof that a file from the converter is a file the game takes. The unit tests can't give it: they only
check the converter against itself."""
from __future__ import annotations

import random
import struct
import subprocess
import sys
from pathlib import Path
from typing import Callable, Dict, List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from c3w.converters.pictures import pixel_format                      # noqa: E402  (the path line comes first)
from c3w.converters.camos.camo_animation import CamoAnimation                  # noqa: E402
from c3w.converters.camos.camo_file import Camo, CamoFile, CamoMap             # noqa: E402
from c3w.converters.pictures.flip_book_cutter import FlipBookCutter               # noqa: E402
from c3w.converters.pictures.picture import Picture                               # noqa: E402

Colour = Tuple[int, int, int]


class TestPattern:
    """Block-compressed pictures made from a formula, uneven on purpose: brighter towards the bottom and striped,
    so a mean taken from part of the picture would be wrong."""

    def __init__(self, seed: int) -> None:
        self._random = random.Random(seed)

    def bc1(self, side: int, level_count: int = 1) -> Picture:
        levels = [self._colour_blocks(side >> level, 0) for level in range(level_count)]
        return Picture(pixel_format.BC1, side, side, levels)

    def bc3(self, side: int) -> Picture:
        return Picture(pixel_format.BC3, side, side, [self._colour_blocks(side, 8)])

    def bc7(self, side: int) -> Picture:
        """Mode 6 blocks (one pair of 7-bit colours with alpha, 4-bit choices)."""
        blocks = bytearray()
        for block_row in range(side // 4):
            for block_column in range(side // 4):
                first, second = self._colours(block_column, block_row, side // 4)
                bits, at = 1 << 6, 7                          # the mode's marker: six zero bits, then a one
                for channel in range(3):
                    for colour in (first, second):
                        bits |= (colour[channel] >> 1) << at
                        at += 7
                bits |= (127 | 127 << 7) << at                # both alphas full
                at += 14 + 2                                  # and both colours' shared lowest bits left at 0
                bits |= self._random.getrandbits(63) << at
                blocks += bits.to_bytes(16, "little")
        return Picture(pixel_format.BC7, side, side, [bytes(blocks)])

    def _colour_blocks(self, side: int, bytes_before_colour: int) -> bytes:
        blocks_a_side = max(1, side // 4)
        blocks = bytearray()
        for block_row in range(blocks_a_side):
            for block_column in range(blocks_a_side):
                first, second = self._colours(block_column, block_row, blocks_a_side)
                blocks += self._random.randbytes(bytes_before_colour)
                blocks += struct.pack("<HHI", self._packed(first), self._packed(second), self._random.getrandbits(32))
        return bytes(blocks)

    def _colours(self, block_column: int, block_row: int, blocks_a_side: int) -> Tuple[Colour, Colour]:
        bright = 40 + 200 * block_row // blocks_a_side
        stripe = (block_column * 16 // blocks_a_side) % 2
        first = (bright, 255 - bright, 60) if stripe else (30, bright // 2, bright)
        return first, (bright // 3, 90, 200 - bright // 2)

    @staticmethod
    def _packed(colour: Colour) -> int:
        return (colour[0] >> 3) << 11 | (colour[1] >> 2) << 5 | (colour[2] >> 3)


class GameReaderCrossCheck:
    # The mean a large file carries is sampled (full_size_mean.py); the game's full count may differ by this much.
    MEAN_MAY_DIFFER_BY = 0.003

    def __init__(self, describe_camo: Path, folder: Path) -> None:
        self._describe_camo = describe_camo
        self._folder = folder
        self._problems: List[str] = []

    def run(self) -> bool:
        cases = self._cases()
        for name, make_camo in cases.items():
            (self._folder / (name + CamoFile.ENDING)).write_bytes(CamoFile().write(make_camo()))
        described = self._described([self._folder / (name + CamoFile.ENDING) for name in cases])
        for name, make_camo in cases.items():
            self._compare(name, make_camo(), described.get(name + CamoFile.ENDING, "no line from the game's reader"))
        for problem in self._problems:
            print("DIFFERS: " + problem)
        print(f"{len(cases)} files written and read by the game's reader, {len(self._problems)} differences")
        return not self._problems

    @staticmethod
    def _cases() -> Dict[str, Callable[[], Camo]]:
        def still(picture: Picture, crawl=(0.0, 0.0), scale=1.0) -> Camo:
            return Camo([CamoMap(CamoMap.COLOUR, picture)], CamoAnimation(crawl[0], crawl[1]), scale)

        def book(sheet: Picture, columns: int, rows: int, frames_per_second: float, extra: List[CamoMap]) -> Camo:
            frames = FlipBookCutter().cut(sheet, columns, rows)
            maps = [CamoMap(CamoMap.COLOUR, frame, number) for number, frame in enumerate(frames)]
            return Camo(maps + extra, CamoAnimation(0.25, -0.5, len(frames), frames_per_second), 2.0)

        return {
            "version1_bc1_512_crawling": lambda: still(TestPattern(1).bc1(512, 10), crawl=(-0.2, 0.05), scale=2.0),
            "version2_bc7_256": lambda: still(TestPattern(2).bc7(256)),
            "version1_bc3_4096_the_most_version_1_holds": lambda: still(TestPattern(3).bc3(4096)),
            "version3_bc1_8192_all_levels": lambda: still(TestPattern(4).bc1(8192, 14)),
            "version3_bc7_2048_with_a_side_over_4096": lambda: still(
                Picture(pixel_format.BC7, 8192, 512, [TestPattern(5).bc7(2048).levels[0]])),
            "version3_flip_book_16_frames_bc1": lambda: book(
                TestPattern(6).bc1(1024), 4, 4, 12.0, [CamoMap(CamoMap.SPECULAR, TestPattern(7).bc3(64))]),
            "version3_flip_book_128_frames_plain": lambda: book(
                Picture(pixel_format.RGBA8, 128, 64, [random.Random(8).randbytes(128 * 64 * 4)]), 16, 8, 120.0, []),
        }

    def _described(self, files: List[Path]) -> Dict[str, str]:
        result = subprocess.run([str(self._describe_camo)] + [str(file) for file in files], capture_output=True,
                                text=True, check=False)
        lines = {}
        for line in result.stdout.splitlines():
            name, _, rest = line.partition(": ")
            lines[name] = rest
        return lines

    def _compare(self, name: str, camo: Camo, described: str) -> None:
        print(f"{name}: {described}")
        if described.startswith("REFUSED") or "; mean " not in described:
            self._problems.append(f"{name}: the game's reader says: {described}")
            return
        version = CamoFile().version_for(camo)
        frames = camo.colour_frames
        first = frames[0]
        animation = camo.animation
        wanted = (f"version {version}; "
                  + (f"{animation.frame_count} frames at {animation.frames_per_second:g} a second"
                     if animation.is_flip_book else "a still picture")
                  + f"; {first.width} x {first.height} {first.pixel_format.name}, {len(first.levels)} levels stored; "
                  + f"crawl {animation.crawl_u:g} {animation.crawl_v:g}; scale {camo.scale:g}; mean ")
        if not described.startswith(wanted):
            self._problems.append(f"{name}: wanted \"{wanted}...\"")
        carried = [float(number) for number in described.split("; mean ")[1].split(" (")[0].split()]
        counted = [float(number) for number in described.split("mean of its pixels ")[1].split(";")[0].split()]
        difference = max(abs(a - b) for a, b in zip(carried, counted))
        if difference > self.MEAN_MAY_DIFFER_BY:
            self._problems.append(f"{name}: the mean differs from the game's full count by {difference:.4f}")
        if not described.endswith(f"; {len(camo.maps) - len(frames)} other maps"):
            self._problems.append(f"{name}: wanted {len(camo.maps) - len(frames)} other maps")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(0 if GameReaderCrossCheck(Path(sys.argv[1]), Path(sys.argv[2])).run() else 1)
