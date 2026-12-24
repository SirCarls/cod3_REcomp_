#!/usr/bin/env python3
"""Do two builds of a program make the same Vulkan calls with the same data?

    compare_calls.py LOADER_FOLDER OUTPUT_FOLDER [--allowed CALL]... [--no-drawing] [--refuse N[:FIRST]]
                     [--window N] BEFORE AFTER [ARGUMENT...]

LOADER_FOLDER     where the tracing loader is (the file libvulkan.so.1 this folder builds)
OUTPUT_FOLDER     gets before.trace and after.trace, the text of the pieces that differ, and VERDICT.txt
--allowed CALL    a call that may be there more or less often, for a change that is meant to do so; it is named in the
                  verdict with the number of times on both sides
--no-drawing      the GPU gets empty batches: much faster, but what the program reads back is then not real
--refuse N        each Nth call that makes something fails, as with a graphics card whose memory is full; N:FIRST lets
                  the FIRST ones work, so that the start gets through
--window N        the program's window changes all the time (resized, minimized, on another display); N is the start
                  number of its made-up answers
BEFORE, AFTER     the two builds; both are run with the same ARGUMENTs. The word OUT in an argument becomes a folder of
                  their own (OUTPUT_FOLDER/before, OUTPUT_FOLDER/after), emptied before each run

Each run is written down piece by piece: a piece ends with each batch handed to the GPU, and has one hash over the text
of its calls and the contents of the memory the GPU reads. When pieces differ, both runs are made once more with those
pieces written out in full, and the first differing calls are shown. What the two print is compared as well, and what
they say on the error output, without the times in it. Ends with 0 when nothing differs.
"""
import argparse
import difflib
import os
import pathlib
import re
import shutil
import subprocess
import sys

PIECE = re.compile(r"piece (\d+): (\d+) calls, hash (\w+), ended by (.*)")
# What a message on the error output holds of its own run or of the source: the time of day, how long something took,
# and the text of a call that failed (CHECK prints it as it is written, so a renamed function changes it).
LEFT_OUT_OF_MESSAGES = ((re.compile(r"\d\d:\d\d:\d\d\.\d+"), "CLOCK"),
                        (re.compile(r"\d+(\.\d+)? ?(ms|s)\b"), "TIME"),
                        (re.compile(r"^(\[ngl_vk\]) .*\(.*\) failed (\(-?\d+\))"), r"\1 A CALL failed \2"))
MOST_SHOWN_PIECES = 3
MOST_SHOWN_LINES = 12


class TracedProgram:
    """One of the two builds, and what it did when it was run with the tracing loader."""

    def __init__(self, name, program, options):
        self.name, self.program, self.options = name, program, options
        self.trace = options.output / f"{name}.trace"
        self.own_folder = options.output / name

    def start(self, text_pieces=None):
        """Run the program; text_pieces ("FIRST-LAST") are written out in full."""
        shutil.rmtree(self.own_folder, ignore_errors=True)
        self.own_folder.mkdir()
        environment = dict(os.environ, VULKAN_TRACE=str(self.trace))
        environment["LD_LIBRARY_PATH"] = ":".join(filter(None, [str(self.options.loader), os.environ.get("LD_LIBRARY_PATH")]))
        if self.options.no_drawing:
            environment["VULKAN_TRACE_DRAW"] = "0"
        if self.options.refuse:
            environment["VULKAN_TRACE_REFUSE"] = self.options.refuse
        if self.options.window:
            environment["VULKAN_TRACE_WINDOW"] = self.options.window
        if text_pieces:
            environment["VULKAN_TRACE_TEXT"] = text_pieces
        arguments = [argument.replace("OUT", str(self.own_folder)) for argument in self.options.arguments]
        with open(self.own_folder / "printed.txt", "w") as printed, open(self.own_folder / "messages.txt", "w") as messages:
            self.running = subprocess.Popen([self.program, *arguments], env=environment, stdout=printed, stderr=messages)

    def wait(self):
        """Its exit code. With a driver that refuses things a program may give up; it must never crash."""
        ended_with = self.running.wait()
        if ended_with < 0 or (ended_with > 0 and not self.options.refuse) or not self.trace.exists():
            sys.exit(f"compare_calls: {self.program} ended with {ended_with}, see {self.own_folder / 'messages.txt'}")
        return ended_with

    def printed(self):
        return (self.own_folder / "printed.txt").read_text(errors="replace").splitlines()

    def messages(self):
        said = (self.own_folder / "messages.txt").read_text(errors="replace").replace(str(self.own_folder), "OUT")
        lines = said.splitlines()
        for pattern, instead in LEFT_OUT_OF_MESSAGES:
            lines = [pattern.sub(instead, line) for line in lines]
        return lines

    def pieces(self):
        return [PIECE.match(line).groups() for line in self.trace.read_text().splitlines()]

    def text_of(self, piece):
        """The lines of one piece without the allowed calls."""
        start = f"{piece} "
        with open(f"{self.trace}.text", errors="replace") as lines:
            lines = [line[len(start):].rstrip("\n") for line in lines if line.startswith(start)]
        return [line for line in lines if line.split(" ", 1)[0] not in self.options.allowed]

    def times_called(self, call):
        with open(f"{self.trace}.text", errors="replace") as lines:
            return sum(line.split(" ", 2)[1].strip() == call for line in lines)


def run_both(before, after, text_pieces=None):
    before.start(text_pieces)
    after.start(text_pieces)
    ended_with = before.wait(), after.wait()
    if ended_with[0] != ended_with[1]:
        sys.exit(f"compare_calls: before ended with {ended_with[0]}, after with {ended_with[1]}")


def differing_lines(ours, theirs):
    changes = [line for line in difflib.unified_diff(ours, theirs, lineterm="", n=0)
               if not line.startswith(("---", "+++", "@@"))]
    shown = [f"    {line}" for line in changes[:MOST_SHOWN_LINES]]
    if len(changes) > MOST_SHOWN_LINES:
        shown.append(f"    ... and {len(changes) - MOST_SHOWN_LINES} more lines")
    return shown


def compare(before, after, allowed):
    """The report's lines, and whether the two did the same."""
    pieces_before, pieces_after = before.pieces(), after.pieces()
    calls = sum(int(piece[1]) for piece in pieces_before)
    report = [f"before: {before.program}: {len(pieces_before)} pieces, {calls} calls",
              f"after:  {after.program}: {len(pieces_after)} pieces, {sum(int(piece[1]) for piece in pieces_after)} calls"]
    same = len(pieces_before) == len(pieces_after)
    if not same:
        report.append("the number of batches handed to the GPU differs")
    if before.printed() != after.printed():
        same = False
        report += ["what the programs print differs (- before, + after):", *differing_lines(before.printed(), after.printed())]
    if before.messages() != after.messages():
        same = False
        report += ["what they say on the error output differs (- before, + after):",
                   *differing_lines(before.messages(), after.messages())]
    differing = [ours[0] for ours, theirs in zip(pieces_before, pieces_after) if ours != theirs]
    if differing:
        first, last = int(differing[0]), int(differing[min(len(differing), MOST_SHOWN_PIECES) - 1])
        if allowed:                                     # each differing piece may be only the allowed calls
            last = int(differing[-1])
        run_both(before, after, f"{first}-{last}")
        shown_pieces = 0
        for piece in differing:
            if int(piece) > last:
                break
            changes = differing_lines(before.text_of(piece), after.text_of(piece))
            if not changes:
                continue
            same = False
            shown_pieces += 1
            if shown_pieces <= MOST_SHOWN_PIECES:
                report += [f"piece {piece} differs (- before, + after):", *changes]
        if not allowed:
            same = False
        report.append(f"{len(differing)} of {len(pieces_before)} pieces do not have the same hash")
        for call in allowed:
            report.append(f"allowed: {call}, in those pieces {before.times_called(call)} times before, "
                          f"{after.times_called(call)} after")
    return report, same


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("loader", type=lambda path: pathlib.Path(path).resolve())
    parser.add_argument("output", type=lambda path: pathlib.Path(path).resolve())
    parser.add_argument("--allowed", action="append", default=[])
    parser.add_argument("--no-drawing", action="store_true")
    parser.add_argument("--refuse")
    parser.add_argument("--window")
    parser.add_argument("before")
    parser.add_argument("after")
    parser.add_argument("arguments", nargs=argparse.REMAINDER)
    options = parser.parse_args()
    options.output.mkdir(parents=True, exist_ok=True)

    before, after = TracedProgram("before", options.before, options), TracedProgram("after", options.after, options)
    run_both(before, after)
    report, same = compare(before, after, options.allowed)
    report.append("CALLS VERDICT: " + ("the same calls with the same data" if same else "THE CALLS DIFFER") +
                  (" (but for the allowed ones)" if same and options.allowed else ""))
    (options.output / "VERDICT.txt").write_text("\n".join(report) + "\n")
    print("\n".join(report))
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
