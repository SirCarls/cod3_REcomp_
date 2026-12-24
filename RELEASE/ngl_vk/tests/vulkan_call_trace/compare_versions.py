#!/usr/bin/env python3
"""Do two versions of the renderer make the same Vulkan calls with the same data: in every start, in made-up games that
use everything it offers, and in real frames?

    compare_versions.py BEFORE AFTER WORK_FOLDER [--recording FILE[:DEFINITION]]... [--allowed CALL]...
                        [--only PATTERN]

BEFORE, AFTER     two ngl_vk folders
WORK_FOLDER       gets the builds of both (made again only where something changed), the traces and SUMMARY.txt
--recording       a recorded game (tests/frame_replay); DEFINITION is what the game's build defines for the renderer
                  (Call of Duty 3: NGL_VK_GRASS_SIZED)
--allowed CALL    a call the change is meant to make more or less often
--only PATTERN    only the comparisons with this in their name, a regular expression (to look at one again)

Builds with the C and C++ compilers in CC and CXX, as CMake does. Ends with 0 when nothing differs.
"""
import argparse
import concurrent.futures
import os
import pathlib
import re
import subprocess
import sys
import typing

CHECK = pathlib.Path(__file__).resolve().parent
FRAME_REPLAY = CHECK.parent / "frame_replay"
WAYS_TO_START = ("own", "own_with_everything", "own_twice", "window", "window_without_surface", "borrowed")
MADE_UP_FRAMES = 30


class MadeUpGame(typing.NamedTuple):
    """A game made_up_game.cpp plays, and what goes wrong in it."""

    way_to_start: str
    start_number: int
    refuse: str = ""                # "N": the driver refuses to make every Nth thing; "N:FIRST": but for the first ones
    window: str = ""                # the window changes all the time: the start number of its answers

    def name(self):
        return (f"made_up_game_{self.start_number}_{self.way_to_start}" +
                (f"_refused_{self.refuse.replace(':', '_after_')}" if self.refuse else "") +
                (f"_changing_{self.window}" if self.window else ""))


MADE_UP_GAMES = [MadeUpGame(way, number) for number in range(1, 6) for way in ("own", "window", "borrowed")]
MADE_UP_GAMES += [MadeUpGame(way, number, refuse) for way, number, refuse in (
    ("own", 13, "211"), ("own", 15, "401"), ("own", 16, "1201"), ("own", 62, "13:500"),
    ("window", 11, "97"), ("window", 14, "151"), ("window", 15, "701"),
    ("borrowed", 13, "211"), ("borrowed", 14, "41"), ("borrowed", 16, "1301"), ("borrowed", 63, "11:300"),
    ("borrowed", 64, "7:400"))]
MADE_UP_GAMES += [MadeUpGame("window", number, refuse, str(number)) for number, refuse in (
    (21, ""), (22, ""), (30, "5:600"), (34, "11:500"), (37, ""), (42, ""), (53, "83"), (77, "8:922"), (82, "7:594"),
    (85, "4:717"), (93, "6:512"))]
COMPARISONS_AT_ONCE = max(1, (os.cpu_count() or 2) // 2)        # each runs two programs


def build(renderer, folder, project, target, definition=None):
    """One CMake project built with one version of the renderer; returns the build folder."""
    configure = ["cmake", "-G", "Ninja", "-S", project, "-B", folder, f"-DRENDERER={renderer}", "-DCMAKE_BUILD_TYPE=Release"]
    if definition:
        configure += [f"-DCMAKE_C_FLAGS=-D{definition}", f"-DCMAKE_CXX_FLAGS=-D{definition}"]
    folder.mkdir(parents=True, exist_ok=True)
    with open(folder / "build.log", "w") as log:
        for command in (configure, ["cmake", "--build", folder, "--target", *target]):
            if subprocess.run(command, stdout=log, stderr=subprocess.STDOUT).returncode != 0:
                sys.exit(f"compare_versions: {renderer} does not build, see {folder / 'build.log'}")
    return folder


class Comparison:
    """One program run with both versions."""

    def __init__(self, name, programs, arguments, drawing=False, refuse="", window=""):
        self.name, self.programs, self.arguments, self.drawing = name, programs, arguments, drawing
        self.refuse, self.window = refuse, window

    def run(self, loader, results, allowed):
        command = [sys.executable, "-B", CHECK / "compare_calls.py", loader, results / self.name]
        for call in allowed:
            command += ["--allowed", call]
        if not self.drawing:
            command.append("--no-drawing")
        if self.refuse:
            command += ["--refuse", self.refuse]
        if self.window:
            command += ["--window", self.window]
        done = subprocess.run([*command, *self.programs, *self.arguments], capture_output=True, text=True)
        return self.name, done.returncode == 0, (done.stdout + done.stderr).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("before", type=lambda path: pathlib.Path(path).resolve())
    parser.add_argument("after", type=lambda path: pathlib.Path(path).resolve())
    parser.add_argument("work", type=lambda path: pathlib.Path(path).resolve())
    parser.add_argument("--recording", action="append", default=[])
    parser.add_argument("--allowed", action="append", default=[])
    parser.add_argument("--only", default="")
    options = parser.parse_args()
    versions = {"before": options.before, "after": options.after}

    programs = {side: build(renderer, options.work / side / "programs", CHECK,
                            ["every_start", "made_up_game", "tracing_loader"]) for side, renderer in versions.items()}
    comparisons = [Comparison(way, [programs[side] / "every_start" for side in versions], [way], drawing=True)
                   for way in WAYS_TO_START]
    for game in MADE_UP_GAMES:
        comparisons.append(Comparison(game.name(), [programs[side] / "made_up_game" for side in versions],
                                      [game.way_to_start, str(game.start_number), str(MADE_UP_FRAMES), "OUT/cache"],
                                      refuse=game.refuse, window=game.window))
    for recording in options.recording:
        path, _, definition = recording.partition(":")
        players = [build(renderer, options.work / side / f"player{definition and '-' + definition}", FRAME_REPLAY,
                         ["replay_player"], definition) / "replay_player" for side, renderer in versions.items()]
        comparisons.append(Comparison(pathlib.Path(path).stem, players,
                                      [str(pathlib.Path(path).resolve()), "OUT/result.txt"]))

    comparisons = [comparison for comparison in comparisons if re.search(options.only, comparison.name)]
    with concurrent.futures.ThreadPoolExecutor(COMPARISONS_AT_ONCE) as pool:
        # the recordings first: they take longest
        running = [pool.submit(comparison.run, programs["after"] / "loader", options.work / "results", options.allowed)
                   for comparison in reversed(comparisons)]
        outcomes = [done.result() for done in running]
    report = [f"before: {options.before}", f"after:  {options.after}"]
    for name, same, said in outcomes:
        report += [f"--- {name}: {'same' if same else 'DIFFERENT'}", *(f"    {line}" for line in said.splitlines())]
    all_same = all(same for _, same, _ in outcomes)
    report.append("VERSIONS VERDICT: " + ("both versions make the same Vulkan calls with the same data" if all_same else
                                          "THE VERSIONS DIFFER") +
                  (f" (allowed to differ: {', '.join(options.allowed)})" if all_same and options.allowed else ""))
    (options.work / "SUMMARY.txt").write_text("\n".join(report) + "\n")
    print("\n".join(report))
    return 0 if all_same else 1


if __name__ == "__main__":
    sys.exit(main())
