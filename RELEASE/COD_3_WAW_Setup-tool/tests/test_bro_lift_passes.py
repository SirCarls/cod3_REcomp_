"""The passes over Big Red One's lifted C (bro.lift_passes): which run, their place in the step keys, and
iface_direct.py and script_globals.py on small made-up programs."""
import dataclasses
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from c3w import bro, bro_mp  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
PASS = REPO / "tools" / "bro_decomp" / "iface_direct.py"
NATIVE_DATA = REPO / "tools" / "bro_decomp" / "native_data.py"
TABLE = REPO / "tools" / "bro_decomp" / "native_data.tsv"
CONSTANTS = REPO / "tools" / "bro_decomp" / "rdata_constants.py"
GLOBALS = REPO / "tools" / "bro_decomp" / "script_globals.py"
ROUNDING = REPO / "tools" / "bro_decomp" / "guest_round.py"
SETUP = ("0030ADB0", "003094A0", "00309030", "00302360", "003088B0", "00301DF0", "00303BB0")


def call(slot, kind="SAFE_AT"):
    return (f"    {{ uint32_t _icall_target = MEM32(0x{0x922140 + slot:X}); PUSH32(esp, 0x00400010u); "
            f"RECOMP_ICALL_{kind}(_icall_target, _icall_esp, 0x0040000Au); }} /* indirect call */\n")


def program():
    text = ""
    for name in SETUP:
        text += f"void sub_{name}(void)\n{{\n"
        if name == "0030ADB0":
            text += ("    eax = MEM32(0x95F49C);\n    MEM32(eax) = 0xBFBFBFBF;\n    ecx = MEM32(0x95F49C);\n"
                     "    MEM32(ecx) = 0x500000;\n    MEM32(ecx + 0xD18) = 0x500010;\n    MEM32(ecx + 8) = 0x500000;\n"
                     "    MEM32(ecx + 8) = 0x500010;\n    MEM32(ecx + 0xC) = 0x600000;\n")
        text += "}\n"
    text += "void sub_00500000_lifted(void)\n{\n}\nvoid sub_00500010(void)\n{\n}\nvoid sub_00400000(void)\n{\n"
    return text + call(0) + call(0xD18, "SAFE_AT_CC") + call(8) + call(0xC) + call(0x818) + call(0xD1C) + "}\n"


class LiftPasses(unittest.TestCase):
    def run_pass(self, text, script=PASS, *options):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "recomp_0000.c"
            path.write_bytes(text.encode())      # LF on every system, as the recompiler writes it
            done = subprocess.run([sys.executable, "-I", str(script), *options, str(path)],
                                  capture_output=True, text=True)
            return done, path.read_text()

    def test_only_a_slot_with_one_known_function_is_called_directly(self):
        done, out = self.run_pass(program())
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("{ PUSH32(esp, 0x00400010u); sub_00500000(); }", out)
        self.assertIn("{ PUSH32(esp, 0x00400010u); sub_00500010(); }", out)
        for slot in (8, 0xC, 0x818, 0xD1C):     # two values, no such function, never filled, past the table
            self.assertIn(call(slot), out)
        self.assertEqual(self.run_pass(out)[1], out)

    def test_a_missing_setup_function_stops_it(self):
        done, _ = self.run_pass(program().replace("sub_00303BB0", "sub_00303BB1"))
        self.assertNotEqual(done.returncode, 0)

    def test_level_state_and_undefined_values_leave_the_memory(self):
        stores = "".join(f"    MEM{w}(0x{x}) = eax;\n" for x, w in (
            ("922EC0", 32), ("922EB4", 32), ("922EB0", 32), ("922E88", 32), ("922EE8", 32), ("922ED0", 8)))
        stores += "    MEMF(0x922EB8) = 1.0f;\n    MEMF(0x922EAC) = 1.0f;\n"
        uses = ("    MEM32(0x921CBC) = eax;\n    ecx = MEM32(0x9220D8);\n    edx = MEM32(0x922EC0);\n"
                "    if (MEM32(0x921CBC) == 0) return;\n")
        left = "    esi = MEM32(0x922EBC);\n    PUSH32(esp, 0x922EA4);\n"
        text = '#include "recomp_funcs.h"\nvoid sub_00400000(void)\n{\n' + stores + uses + left + "}\n"
        done, out = self.run_pass(text, GLOBALS)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn('#include "bro_script_globals.h"\n', out)
        self.assertIn(stores, out)
        self.assertIn(left, out)
        self.assertIn("    bro_level_state[0] = eax;\n    ecx = bro_level_state[13];\n    edx = 0xFEFEFEFEu;\n"
                      "    if (bro_level_state[0] == 0) return;\n", out)
        self.assertEqual(self.run_pass(out, GLOBALS)[1], out)
        for bad in ("    PUSH32(esp, 0x921CBC);\n", "    MEM32(0x922EC0) = 1;\n", "    al = MEM8(0x921CBC);\n"):
            self.assertNotEqual(self.run_pass(text.replace(uses, uses + bad), GLOBALS)[0].returncode, 0, bad)

    def test_the_c_keeps_its_line_ends_on_every_system(self):
        """Windows writes other line ends by default, and the pass after this one then found no place in the C."""
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "recomp_0000.c"
            path.write_bytes(b'#include "recomp_funcs.h"\n    fp_top() = RECOMP_FP_PC(sqrt(fp_top())); /* fsqrt */\n')
            subprocess.run([sys.executable, "-I", str(ROUNDING), "--strict", str(path)], check=True,
                           stdout=subprocess.DEVNULL)
            changed = path.read_bytes()
        self.assertIn(b"bgr_fsqrt", changed)
        self.assertNotIn(b"\r", changed)

    def test_read_only_data_becomes_values(self):
        first, thunk = 0x7B2FE0, 0x7B2FE0 ^ 0x5B6D40B6
        block = struct.pack("<IIIffIfhB", 0x80000001, 0x80000002, 0, 1.0, -0.1, 0x007B3000, float("nan"), -2, 0xC8)
        head = bytearray(0x400)
        head[:4] = b"XBEH"
        struct.pack_into("<I", head, 0x104, 0x10000)
        struct.pack_into("<II", head, 0x11C, 1, 0x10200)
        struct.pack_into("<I", head, 0x158, thunk)
        struct.pack_into("<6I", head, 0x200, 6, first, len(block), 0x400, len(block), 0x10300)
        head[0x300:0x307] = b".rdata\0"
        at = lambda offset, kind="MEMF": f"{kind}(0x{first + offset:X})"
        left = [at(0, "MEM32"), at(24), "MEMF(eax + 4)", f"&{at(24)}", "MEM32(0x922EC0)"]
        text = (f"a = {at(12)}; b = {at(16)}; c = {at(20, 'MEM32')}; d = {at(28, 'SMEM16')}; e = {at(30, 'MEM8')};\n"
                + "".join(f"x = {use};\n" for use in left))
        with tempfile.TemporaryDirectory() as d:
            xbe = Path(d) / "default.xbe"
            xbe.write_bytes(bytes(head) + block)
            done, out = self.run_pass(text, CONSTANTS, "--xbe", str(xbe))
            self.assertEqual(done.returncode, 0, done.stderr)
            lines = out.splitlines()
            minus = struct.unpack("<f", struct.pack("<f", -0.1))[0].hex()
            self.assertEqual(lines[0], f"a = {(1.0).hex()}f; b = {at(16)}; c = 0x007B3000u; d = ((int16_t)-2); "
                                       "e = ((uint8_t)0xC8u);".replace(at(16), f"({minus}f)"))
            self.assertEqual(lines[1:], [f"x = {use};" for use in left])
            kept = self.run_pass(text, CONSTANTS, "--xbe", str(xbe), "--keep", hex(first + 16))[1]
            self.assertIn(f"b = {at(16)};", kept)
            stored = self.run_pass(text + f"{at(20, 'MEM32')} = 1;\n", CONSTANTS, "--xbe", str(xbe))[1]
            self.assertIn(f"c = {at(20, 'MEM32')};", stored)

    def test_every_read_only_value_our_code_writes_is_kept(self):
        """A store to a named address in .rdata (bro/src) that isn't in changed_constants would have no effect."""
        with tempfile.TemporaryDirectory() as d:
            lay = bro.layout(Path(d), Path(d), REPO)
            if "rdata_constants" not in [one.name for one in lay.steps.lift_passes]:
                # this version of the port reads .rdata from memory, so every store has its effect: no pass may fold it
                self.assertNotIn("rdata_constants.py", [command[0].name for command in bro.lift_passes(lay)])
                return
            kept = lay.changed_constants
            mp_kept = bro_mp.MpLayout(*(getattr(lay, f.name) for f in dataclasses.fields(bro.Layout))).changed_constants
        sources = {p: p.read_text(encoding="utf-8", errors="replace")
                   for folder, _, names in os.walk(REPO / "bro" / "src", followlinks=True)
                   for p in (Path(folder) / n for n in names) if p.suffix in (".c", ".cpp", ".h")}
        named = {m[1]: int(m[2], 16) for t in sources.values()
                 for m in re.finditer(r"#define\s+(\w+)\s+(0x[0-9A-Fa-f]{8})u", t)}
        written = {named[m[1]] for t in sources.values()
                   for m in re.finditer(r"MEM\w+\((\w+)[^;=()]*\)\s*[-+*/|&]?=(?!=)", t) if m[1] in named}
        self.assertIn(0x0082E908, written)
        self.assertEqual({a for a in written if 0x7B2FE0 <= a < 0x897234} - set(kept), set())
        if not lay.steps.multiplayer:
            return
        rows = (REPO / "bro" / "config" / "mp" / "addr_extra.tsv").read_text(encoding="utf-8").splitlines()
        to_mp = {r[0].upper(): int(r[1], 16) for r in (line.split("\t") for line in rows) if len(r[0]) == 8}
        self.assertEqual([to_mp[f"{a:08X}"] for a in kept], list(mp_kept))

    def test_which_passes_run(self):
        with tempfile.TemporaryDirectory() as d:
            lay = bro.layout(Path(d), Path(d), REPO)
            names = [c[0].name for c in bro.lift_passes(lay)]
            mp = bro_mp.MpLayout(*(getattr(lay, f.name) for f in dataclasses.fields(bro.Layout)))
            asked = lay.steps.lift_passes   # what the version of the port in this copy was written for
            self.assertEqual(names, [one.script for one in asked])
            self.assertEqual([c[0].name for c in bro.lift_passes(mp)],
                             [one.script for one in asked if not one.campaign_only])
            for name in ("script_globals", "native_data"):   # their headers are in a port only for these passes
                header = REPO / "bro" / "src" / "runtime" / f"bro_{name}.h"
                self.assertEqual(header.is_file(), name in [one.name for one in asked], name)
            self.assertNotEqual(lay.changed_constants, mp.changed_constants)
            self.assertTrue(all(c[0].is_file() for c in bro.lift_passes(lay)))

    def test_a_changed_pass_redoes_only_the_lift(self):
        with tempfile.TemporaryDirectory() as d:
            lay = bro.layout(Path(d), Path(d), REPO)
            inputs = bro.LiftInputs("x", "t", "h", "3", "5", "s", (), ("a",))
            a, b = bro.step_keys(inputs, lay), bro.step_keys(dataclasses.replace(inputs, passes=("b",)), lay)
            self.assertEqual([k for k in a if a[k] != b[k]], ["recomp"])


class NativeData(unittest.TestCase):
    """native_data.py: the game's plain variables out of the emulated memory."""

    LIST = "# address\tbytes\n0090259C\t4\n00922ED0\t1\n"

    def run_pass(self, body, listed=LIST, *extra):
        with tempfile.TemporaryDirectory() as folder:
            source, table = Path(folder) / "recomp_0001.c", Path(folder) / "native_data.tsv"
            source.write_bytes(('#include "recomp_funcs.h"\n' + body).encode())
            table.write_text(listed, encoding="utf-8")
            command = [sys.executable, "-I", str(NATIVE_DATA), "--list", str(table), *extra, str(source)]
            done = subprocess.run(command, capture_output=True, text=True)
            first = source.read_text(encoding="utf-8")
            subprocess.run(command, capture_output=True, text=True)
            return done, first, source.read_text(encoding="utf-8")

    def test_listed_uses_change_and_others_stay(self):
        done, text, again = self.run_pass(
            "eax = MEM32(0x90259C);\nMEMF(0x90259C) = f;\necx = MEM8(0x922ED0);\nedx = MEM32(0x9025A8);\n")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("eax = BRO_DATA32(0x90259C);\nBRO_DATAF(0x90259C) = f;\necx = BRO_DATA8(0x922ED0);", text)
        self.assertIn("edx = MEM32(0x9025A8);", text)
        self.assertEqual(text.count('#include "bro_native_data.h"'), 1)
        self.assertEqual(text, again)

    def test_refuses_what_it_cannot_move(self):
        for body in ("eax = MEM16(0x90259C);\n",                # another size
                     "eax = 0x90259C;\n",                       # its address as a number
                     "eax = MEM32(0x90259C + ecx * 4);\n",      # with an index
                     "eax = MEM32(0x90259A);\n",                # runs into it from below
                     "eax = MEM8(0x90259F);\n",                 # inside it
                     "f(&MEM32(0x90259C));\n"):                 # its address taken
            with self.subTest(body):
                done, text, _ = self.run_pass(body)
                self.assertNotEqual(done.returncode, 0)
                self.assertIn(body, text)

    def test_check_changes_nothing(self):
        done, text, _ = self.run_pass("eax = MEM32(0x90259C);\n", self.LIST, "--check")
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertIn("MEM32(0x90259C)", text)

    def test_the_shipped_list(self):
        rows = [line.split("\t") for line in TABLE.read_text(encoding="utf-8").splitlines() if line[0] != "#"]
        listed = [(int(a, 16), int(n)) for a, n in rows]
        self.assertEqual(listed, sorted(set(listed)))
        for (a, n), (b, _) in zip(listed, listed[1:] + [(0x98FB80, 0)]):
            self.assertIn(n, (1, 2, 4, 8))
            self.assertTrue(0x897240 <= a and a + n <= b, hex(a))

    def test_nothing_in_bro_src_names_a_listed_address(self):
        listed = {int(line.split("\t")[0], 16) for line in TABLE.read_text(encoding="utf-8").splitlines()
                  if line[0] != "#"}
        comment = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
        for path in sorted((REPO / "bro" / "src").rglob("*.[ch]*")):
            code = comment.sub("", path.read_text(encoding="utf-8", errors="replace"))
            named = {int(m, 16) for m in re.findall(r"\b0x([0-9A-Fa-f]{6,8})[uU]?\b", code)} & listed
            self.assertEqual({hex(a) for a in named}, set(), path.name)


if __name__ == "__main__":
    unittest.main()
