#!/usr/bin/env python3
"""[waw-decomp/bro1-native1] 2026-12-01 ngl_stubs.py's "typed" rows (WS6 stage 0): the glue they generate compiles
against the game's runtime header and passes the arguments where the game put them.
Run: python3 -B tools/bro_decomp/tests/test_typed_rows.py GEN_DIR   (GEN_DIR: the generated C, for recomp_types.h)"""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..'))
import ngl_stubs

gen = sys.argv[1]
rows = [
    {'address': '00044EE0', 'name': 'Water_GetHeight', 'stack_bytes': '0', 'register_args': '', 'returns': 'float',
     'stand_in_return': 'typed test_water u:s0 f:s1 f:s2 -> f', 'params': 'int water, float x, float y'},
    {'address': '000A6250', 'name': 'FxCircleDomain_Generate', 'stack_bytes': '8', 'register_args': 'ecx',
     'returns': 'void', 'stand_in_return': 'typed test_circle u:ecx u:s1 -> v', 'params': 'this, x, out'},
    {'address': '00011000', 'name': 'Something', 'stack_bytes': '4', 'register_args': 'eax', 'returns': 'int',
     'stand_in_return': 'typed test_int i:eax i:s0 -> i', 'params': 'a (eax), int b'},
]
for bad in ('typed f u:s0', 'typed f q:s0 -> v', 'typed f u:zz -> v', 'typed f u:s0 -> x'):
    try:
        ngl_stubs.typed_function({'name': 'bad', 'stand_in_return': bad})
        sys.exit(f'FAIL: accepted {bad!r}')
    except ValueError:
        pass
lines = []
for r in rows:
    lines += ngl_stubs.typed_glue(r)
src = '\n'.join(['#include <stdint.h>', '#include "recomp_types.h"'] + lines + [
    'float test_water(uint32_t w, float x, float y) { return (float)w + x * y; }',
    'void test_circle(uint32_t self, uint32_t out) { MEM32(out) = self; }',
    'int32_t test_int(int32_t a, int32_t b) { return a - b; }',
    'ptrdiff_t g_xbox_mem_offset;', 'RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;',
    'RECOMP_TLS double g_fp_stack[8];', 'RECOMP_TLS int g_fp_top;',
    'void sub_00044EE0(void); void sub_000A6250(void); void sub_00011000(void);',
    'static uint8_t mem[1 << 16];',
    'int main(void) {',
    '  g_xbox_mem_offset = (ptrdiff_t)mem; g_esp = 0x8000;',
    '  MEM32(0x8004) = 3; MEMF(0x8008) = 2.0f; MEMF(0x800C) = 5.0f; sub_00044EE0();',
    '  if (g_esp != 0x8004 || g_fp_stack[g_fp_top] != 13.0) return 1;',
    '  g_esp = 0x8000; g_ecx = 0x1234; MEM32(0x8008) = 0x100; sub_000A6250();',
    '  if (g_esp != 0x800C || MEM32(0x100) != 0x1234) return 2;',
    '  g_esp = 0x8000; g_eax = 10; MEM32(0x8004) = 3; sub_00011000();',
    '  if (g_esp != 0x8008 || g_eax != 7) return 3;',
    '  return 0; }'])
with tempfile.TemporaryDirectory() as d:
    c = os.path.join(d, 't.c')
    open(c, 'w').write(src)
    exe = os.path.join(d, 't')
    r = subprocess.run(['cc', '-O1', '-w', '-I', gen, c, '-o', exe], capture_output=True, text=True)
    if r.returncode:
        sys.exit('FAIL: compile\n' + r.stderr[-2000:])
    r = subprocess.run([exe])
    if r.returncode:
        sys.exit(f'FAIL: glue check {r.returncode}')
print('test_typed_rows: all passed (3 rows, 4 malformed rows refused)')
