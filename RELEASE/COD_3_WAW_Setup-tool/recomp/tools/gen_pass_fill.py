#!/usr/bin/env python3
"""Make pass_fill.inc at build time, on the player's machine, from their own recompiler output.

pass_fill.inc is the game's per-pass parameter fill (campaign 0x82142F20, cod3mp 0x8215ACD8) and the helpers it
calls, transcribed from the recompiler's generated C++ (the code the game runs). Guest memory is routed through
pass_values.cpp's PassMemory, so the port never writes guest memory. Nothing is rewritten: the arithmetic, the
flush-mode switches and the branch structure are the generated code's, line for line. The file is made from the
player's disc, like the rest of recomp/generated, so it is never committed or published: the build makes it into its
own folder (recomp/CMakeLists.txt, mp/CMakeLists.txt), and only this script ships.

  gen_pass_fill.py --program campaign --generated <recomp>/generated/default --out <build>/pass_fill/pass_fill.inc
  gen_pass_fill.py --program cod3mp   --generated <recomp>/mp/generated/codmp --out <build>/pass_fill/pass_fill.inc

Calls the port doesn't transcribe go to FillHooks (pass_values.cpp): the model light (made by modellight::Compute)
and the bone uploads (A2.md section 2.4). The save/restore helpers of non-volatile registers are no-ops (the port's
context is its own and is thrown away).

Each function is checked before anything is written: its instruction count and a SHA-256 of its instruction listing
(the generated code's "// mnemonic operands" lines: the game's code) and of its transcription (the recompiler's form)
must be the ones pinned in EXPECTED. A missing input, a function not found, a mismatch or a line the transcription
can't route refuses the whole file with a message saying which and why; no partial file is ever left (the file is
written under a temporary name and renamed only when complete). The same inputs give the same bytes: the inputs are
read in sorted order and nothing time- or machine-dependent goes in.

  gen_pass_fill.py --program campaign --generated <dir> --print-pins   (after an SDK update: the new pins to paste
                                                                        into EXPECTED; COD_3_WAW_Setup-tool/patches/
                                                                        README.md, "Moving the pin", step 3)
"""
import argparse
import glob
import hashlib
import os
import re
import sys

PROGRAMS = {
    'campaign': dict(prefix='cod3_recomp', guard='!defined(COD3_MP)', fill='82142F20',
                     hooks={'82142360': 'hooks.ModelLight', '82140A90': 'hooks.Bones', '82154ED0': 'hooks.BoneRing'}),
    'cod3mp': dict(prefix='cod3mp_recomp', guard='defined(COD3_MP)', fill='8215ACD8',
                   hooks={'8215A118': 'hooks.ModelLight', '82158848': 'hooks.Bones', '8216CDC8': 'hooks.BoneRing'}),
}

# The shapes this port was written and proven against (A2.md section 2): per function, the instruction count and the
# SHA-256 of its instruction listing and of its transcription. Hashes only: no game code is kept here. A recompiler
# or SDK update that changes a function stops the build here until the port is checked against it again (run the
# parity hook, then pin the new shapes with --print-pins: COD_3_WAW_Setup-tool/patches/README.md).
# 2026-12-08 (thread2 r17): sub_820D6ED8 (campaign) and sub_820E8FC8 (cod3mp) re-pinned after SDK 0365 wrote vrefp as
# rex::ppc::VectorReciprocalEstimate (same game code; fixes1207/r17-repins.txt). 0354/0356 withdrawn: no pin here changed.
# 2026-12-08 (thread2 rALL): transcriptions re-pinned after SDK 0358/0359/0364 rewrote vmaddfp/vnmsubfp/fmadds/vmaxfp/vminfp
# as rex::ppc helper calls (same game code: listing hashes unchanged; fixes1207/rALL-repins.txt).
EXPECTED = {
    'campaign': {
        '820D6ED8': (48, 'ab8472f97028afbfb82e542c24c33b6366318b87306cec6eb58543ec74080711',
                     '3362fae6b98abd432761b49dd4835e47291b5b9939a36007b2465dce964850c9'),
        '820D6F98': (53, '345e9483cdbe4103f9292eb3f61b1f3379799081ba14df86bc1db4214c9cb918',
                     '42074a09e22f84f45a9b621d5ddb9d8199a8a105b181288b73df01d0d7c0e567'),
        '82142F20': (953, 'a13d04f6ae2a2e67353327dbde822d43204cd4e01d195059bbc0391fbafefd2e',
                     '08d3f2313e8178c5a12c6a08033266cd318577e328c849b116a3e4dba8e02880'),
        '82155230': (43, 'd87663acc00ea839b7aa3df8119bffff91ca75a72c549222a7db43ad4f8b40f9',
                     '5365647dcfd5ac68945703b1e6dbf1dc9eacd273b5f19fa33dd60e93d91e46ae'),
    },
    'cod3mp': {
        '820E8FC8': (48, 'f7e49a2d1fcca48e11b115794a9736e7f8528106b96a89e7f2547c1c2926adad',
                     '3542843a969306cdd4516cf085b93e83cde1e9dd599d033bbb8b0d07a67af4c5'),
        '820E9088': (53, '6ae59a0959c83b6b9a4ed7c17572e9afd13b281bf82a184a6976f191b262ec68',
                     '91dc2ec8e77af53c126fbbfb265a6a01f746ba8187abd41773b0899274c1c3d7'),
        '8215ACD8': (973, 'f7bda65971693cf752825b1e5e2a4015fc21ed337215bba8ea89a1a0e937bf07',
                     '8c4e185cb46d832f169b58144d23dcbddd00c01290517172dab61e5eddefbb49'),
        '8216D128': (43, 'f40b07212e61412326f6d95c42ec64f5e066b6c5857251b4f6c0ce671b57e649',
                     '5e027e780a4c1fa51c3a9d8ee4d12a1f9f4e671e7eb23d36df9473d313aee785'),
    },
}

NOOPS = re.compile(r'^\s*__(save|rest)(gpr|fpr)(lr)?_\d+\(ctx, base\);\s*$')
LOAD16 = re.compile(r'simde_mm_load_si128\(\(simde__m128i\*\)REX_RAW_ADDR\(([^()]*(?:\([^()]*\))?[^()]*)\)\)')
STORE16 = re.compile(r'simde_mm_store_si128\(\(simde__m128i\*\)REX_RAW_ADDR\(([^()]*(?:\([^()]*\))?[^()]*)\), (.*)\);$')
SCALAR = re.compile(r'REX_(LOAD|STORE)_(U8|U16|U32|U64)\(')
CALL = re.compile(r'^(\s*)sub_([0-9A-F]{8})\(ctx, base\);\s*$')
INSTRUCTION = re.compile(r'^\s*// [a-z]')


class Refused(Exception):
    pass


def find_body(files, name):
    """The function's own lines (between its DEFINE_REX_FUNC and its closing brace)."""
    marker = 'DEFINE_REX_FUNC(sub_%s) {' % name
    found = None
    for path in files:
        with open(path, encoding='utf-8') as f:
            text = f.read()
        at = text.find(marker)
        if at < 0:
            continue
        if found is not None or text.find(marker, at + 1) >= 0:
            raise Refused('sub_%s is defined more than once in the recompiler output' % name)
        lines = []
        for line in text[at:].split('\n')[1:]:
            if line == '}':
                break
            lines.append(line)
        else:
            raise Refused('sub_%s in %s has no closing brace' % (name, os.path.basename(path)))
        found = lines
    if found is None:
        raise Refused('sub_%s was not found in the recompiler output' % name)
    return found


def transcribe(files, name, hooks, done, out, shapes):
    if name in done:
        return
    done.add(name)
    lines = find_body(files, name)
    instructions = [line.strip() for line in lines if INSTRUCTION.match(line)]
    callees = []
    text = ['// sub_%s' % name, 'static void Fill_%s(PPCContext& ctx, PassMemory& m, FillHooks& hooks) {' % name]
    for line in lines:
        if 'REX_FUNC_PROLOGUE' in line:
            continue
        if NOOPS.match(line):
            text.append(line.replace(line.strip(), '// ' + line.strip() + '  (no-op in the port)'))
            continue
        c = CALL.match(line)
        if c:
            callee = c.group(2)
            if callee in hooks:
                text.append('%s%s(ctx);' % (c.group(1), hooks[callee]))
            else:
                callees.append(callee)
                text.append('%sFill_%s(ctx, m, hooks);' % (c.group(1), callee))
            continue
        line = STORE16.sub(lambda s: 'm.Store16(%s, %s);' % (s.group(1), s.group(2)), line)
        line = LOAD16.sub(lambda s: 'm.Load16(%s)' % s.group(1), line)
        line = SCALAR.sub(lambda s: 'm.%s%s(' % ('Store' if s.group(1) == 'STORE' else 'Load', s.group(2)), line)
        if not line.strip().startswith('//') and ('REX_' in line or re.search(r'\bbase\b', line)):
            raise Refused('sub_%s has a line the port cannot route: %s' % (name, line.strip()[:100]))
        text.append(line)
    text.append('}')
    body = '\n'.join(text)
    shapes[name] = (len(instructions), hashlib.sha256('\n'.join(instructions).encode()).hexdigest(),
                    hashlib.sha256(body.encode()).hexdigest())
    for callee in callees:
        transcribe(files, callee, hooks, done, out, shapes)
    out.append(body)


def make(program, generated):
    p = PROGRAMS[program]
    if not os.path.isdir(generated):
        raise Refused('the recompiler output folder %s does not exist (run the recompiler first)' % generated)
    files = sorted(glob.glob(os.path.join(generated, p['prefix'] + '.*.cpp')))
    if not files:
        raise Refused('no %s.*.cpp in %s (run the recompiler first)' % (p['prefix'], generated))
    out, shapes = [], {}
    transcribe(files, p['fill'], p['hooks'], set(), out, shapes)
    return out, shapes


def check(program, shapes):
    expected = EXPECTED[program]
    if not expected:
        raise Refused('no shapes are pinned for %s in gen_pass_fill.py' % program)
    if set(shapes) != set(expected):
        raise Refused('the fill calls other functions than the port was proven with: %s, expected %s'
                      % (', '.join(sorted(shapes)), ', '.join(sorted(expected))))
    for name in sorted(shapes):
        count, listing, body = shapes[name]
        want_count, want_listing, want_body = expected[name]
        if count != want_count or listing != want_listing:
            raise Refused('sub_%s is not the game code the port was proven with (%d instructions, listing %s..., '
                          'expected %d, %s...): another disc or recompiler? Check it with the parity hook, then re-pin '
                          'it (--print-pins; patches/README.md)'
                          % (name, count, listing[:12], want_count, want_listing[:12]))
        if body != want_body:
            raise Refused('sub_%s is the same game code, written differently by the recompiler (transcription '
                          '%s..., expected %s...): an SDK update? Check it with the parity hook, then re-pin it '
                          '(--print-pins; patches/README.md)'
                          % (name, body[:12], want_body[:12]))


def render(program, out, unpinned):
    p = PROGRAMS[program]
    lines = ['// Made by gen_pass_fill.py at build time from this machine\'s recompiler output. DO NOT EDIT; never',
             '// commit or publish it. Included by pass_values.cpp only.', '// clang-format off',
             '#if %s  // %s' % (p['guard'], program)]
    if unpinned:  # a parity build's fill: it says so in the program's log (pass_values.cpp)
        lines.append('#define COD3_PASS_FILL_UNPINNED 1')
    lines += [body.split('\n')[1].replace(' {', ';') for body in out]  # declarations: callees come after callers
    lines.append('')
    lines.append('\n\n'.join(out))
    lines.append('static void Fill(PPCContext& ctx, PassMemory& m, FillHooks& hooks) { Fill_%s(ctx, m, hooks); }'
                 % p['fill'])
    lines += ['#endif  // %s' % program, '// clang-format on', '']
    return '\n'.join(lines)


def main(argv=None):
    a = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    a.add_argument('--program', choices=sorted(PROGRAMS), required=True)
    a.add_argument('--generated', required=True, help='the recompiler output folder')
    a.add_argument('--out', help='pass_fill.inc to write')
    a.add_argument('--print-pins', action='store_true', help='print the EXPECTED lines for this output, write nothing')
    a.add_argument('--unpinned', action='store_true',
                   help='skip the pin check, for the parity build that proves a new SDK\'s form (CMake option '
                        'COD3_PASS_FILL_UNPINNED); never for a release')
    args = a.parse_args(argv)
    try:
        out, shapes = make(args.program, args.generated)
        if args.print_pins:
            for name in sorted(shapes):
                count, listing, body = shapes[name]
                print("        '%s': (%d, '%s',\n                     '%s')," % (name, count, listing, body))
            return 0
        if not args.out:
            raise Refused('--out is needed')
        if args.unpinned:
            print('gen_pass_fill.py (%s): UNPINNED: the pin check is off (a parity build only, never a release)'
                  % args.program, file=sys.stderr)
        else:
            check(args.program, shapes)
        text = render(args.program, out, args.unpinned)
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        temporary = args.out + '.part'
        with open(temporary, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        os.replace(temporary, args.out)
        return 0
    except Refused as e:
        print('gen_pass_fill.py (%s): refused: %s. pass_fill.inc was not made.' % (args.program, e), file=sys.stderr)
        if args.out and os.path.exists(args.out):
            os.remove(args.out)  # never an older or partial fill beside a refusal
        return 1


if __name__ == '__main__':
    sys.exit(main())
