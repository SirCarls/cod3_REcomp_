#!/usr/bin/env python3
"""guest_round.py: make the generated C round its float maths the way the game asked (bro_guest_round.h).

[waw-decomp/bro1-native1] 2026-12-08. A pass over the recompiler's output, run by mkgen.sh after the lift: no
re-lift, and the lift itself (O/lift9s/gen) is never changed. It rewrites only the rounding points, each recognized by
the exact text the lifter emits for it (xboxrecomp tools/recomp/lifter.py), and leaves every other line alone:

  RECOMP_FP_PC(A + B)            -> bgr_fadd(A, B)       (likewise -, *, /: bgr_fsub, bgr_fmul, bgr_fdiv)
  RECOMP_FP_PC(sqrt(A))          -> bgr_fsqrt(A)
  MEMF(m) = (float)fp_top();     -> MEMF(m) = bgr_fst32(fp_top());
  X = A + B; /* addss */         -> X = bgr_ss_add(A, B); /* addss */   (subss, mulss, divss likewise)
  X = sqrtf(A); /* sqrtss */     -> X = bgr_ss_sqrt(A); /* sqrtss */
  X = (float)(int32_t)A; /* cvtsi2ss */ -> X = bgr_cvtsi2ss((int32_t)A); /* cvtsi2ss */
  XMM_ADD( on an addps line      -> bgr_ps_add(          (subps, mulps, divps likewise)
and adds #include "bro_guest_round.h" after the file's #include "recomp_funcs.h".

A rounding point in a shape it doesn't know is counted and printed, never guessed at; --strict makes that an error.

  guest_round.py FILE...          rewrite in place (FILE must be a real file, not a symlink into the lift)
  guest_round.py --check FILE...  count only
  guest_round.py --selftest
"""
import re
import sys

OPS = {"+": "bgr_fadd", "-": "bgr_fsub", "*": "bgr_fmul", "/": "bgr_fdiv"}
SSE_OPS = {"addss": ("+", "bgr_ss_add"), "subss": ("-", "bgr_ss_sub"), "mulss": ("*", "bgr_ss_mul"),
           "divss": ("/", "bgr_ss_div")}
PACKED = {"addps": ("XMM_ADD(", "bgr_ps_add("), "subps": ("XMM_SUB(", "bgr_ps_sub("),
          "mulps": ("XMM_MUL(", "bgr_ps_mul("), "divps": ("XMM_DIV(", "bgr_ps_div(")}
INCLUDE = '#include "recomp_funcs.h"\n'
ADDED = '#include "bro_guest_round.h"   /* [bro1-native1] the game\'s rounding: tools/bro_decomp/guest_round.py */\n'
STORE = re.compile(r"^(\s*MEMF\(.*\) = )\(float\)fp_top\(\);")
SSE_LINE = re.compile(r"^(\s*)(.+?) = (.+); /\* (addss|subss|mulss|divss|sqrtss|cvtsi2ss) \*/\s*$")


def split_top(expr):
    """(left, op, right) for an expression with exactly one binary + - * / at bracket depth 0, spaced as the
    lifter writes it (" op "); None otherwise."""
    depth, found = 0, []
    i = 0
    while i < len(expr):
        c = expr[i]
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        elif depth == 0 and c in "+-*/" and expr[i - 1:i] == " " and expr[i + 1:i + 2] == " ":
            found.append(i)
        i += 1
    if len(found) != 1 or depth != 0:
        return None
    k = found[0]
    return expr[:k - 1], expr[k], expr[k + 2:]


def matching_paren(text, open_at):
    depth = 0
    for i in range(open_at, len(text)):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return i
    return -1


def rewrite_fp_pc(line, counts):
    out, pos = [], 0
    while True:
        k = line.find("RECOMP_FP_PC(", pos)
        if k < 0:
            out.append(line[pos:])
            return "".join(out)
        open_at = k + len("RECOMP_FP_PC")
        close = matching_paren(line, open_at)
        inner = line[open_at + 1:close] if close > 0 else ""
        new = None
        if inner.startswith("sqrt(") and matching_paren(inner, 4) == len(inner) - 1:
            new = f"bgr_fsqrt({inner[5:-1]})"
            counts["fsqrt"] += 1
        else:
            parts = split_top(inner)
            if parts:
                a, op, b = parts
                new = f"{OPS[op]}({a}, {b})"
                counts["x87 " + op] += 1
        if new is None:
            counts["unknown RECOMP_FP_PC"] += 1
            print(f"guest_round: left as is: {line.strip()}", file=sys.stderr)
            out.append(line[pos:close + 1 if close > 0 else len(line)])
            pos = close + 1 if close > 0 else len(line)
            continue
        out.append(line[pos:k])
        out.append(new)
        pos = close + 1


def rewrite_line(line, counts):
    if "RECOMP_FP_PC(" in line:
        line = rewrite_fp_pc(line, counts)
    m = STORE.match(line)
    if m:
        counts["fst m32"] += 1
        return m.group(1) + "bgr_fst32(fp_top());" + line[m.end():]
    m = SSE_LINE.match(line)
    if m:
        indent, dst, rhs, mnem = m.groups()
        new = None
        if mnem in SSE_OPS:
            parts = split_top(rhs)
            if parts and parts[1] == SSE_OPS[mnem][0]:
                new = f"{SSE_OPS[mnem][1]}({parts[0]}, {parts[2]})"
        elif mnem == "sqrtss" and rhs.startswith("sqrtf(") and matching_paren(rhs, 5) == len(rhs) - 1:
            new = f"bgr_ss_sqrt({rhs[6:-1]})"
        elif mnem == "cvtsi2ss" and rhs.startswith("(float)(int32_t)"):
            new = f"bgr_cvtsi2ss((int32_t){rhs[len('(float)(int32_t)'):]})"
        if new is None:
            counts["unknown " + mnem] += 1
            print(f"guest_round: left as is: {line.strip()}", file=sys.stderr)
            return line
        counts[mnem] += 1
        return f"{indent}{dst} = {new}; /* {mnem} */\n"
    for mnem, (old, new) in PACKED.items():
        if f"/* {mnem} */" in line:
            n = line.count(old)
            if n != 1:
                counts["unknown " + mnem] += 1
                print(f"guest_round: left as is: {line.strip()}", file=sys.stderr)
                return line
            counts[mnem] += 1
            return line.replace(old, new)
    return line


def new_counts():
    import collections
    return collections.Counter()


def rewrite_text(text, counts):
    if ADDED in text:
        counts["already done"] += 1
        return text
    lines = text.splitlines(keepends=True)
    out = [rewrite_line(line, counts) for line in lines]
    result = "".join(out)
    if INCLUDE in result:
        result = result.replace(INCLUDE, INCLUDE + ADDED, 1)
    elif any(k in counts for k in ("fsqrt", "fst m32", "addss", "addps")) or result != text:
        counts["no recomp_funcs.h include"] += 1
    return result


def selftest():
    c = new_counts()
    cases = [
        ("    fp_top() = RECOMP_FP_PC(fp_top() + MEMF(0x83EB2C)); /* fadd dword ptr [0x83eb2c] */\n",
         "    fp_top() = bgr_fadd(fp_top(), MEMF(0x83EB2C)); /* fadd dword ptr [0x83eb2c] */\n"),
        ("    RECOMP_FP_PC(fp_top() * g_fp_stack[(g_fp_top + 3) & 7]); /* fmul st(3) */\n",
         "    bgr_fmul(fp_top(), g_fp_stack[(g_fp_top + 3) & 7]); /* fmul st(3) */\n"),
        ("    fp_top() = RECOMP_FP_PC(MEMF(0x83EB24) / fp_top()); /* fdivr */\n",
         "    fp_top() = bgr_fdiv(MEMF(0x83EB24), fp_top()); /* fdivr */\n"),
        ("    fp_top() = RECOMP_FP_PC(fp_top() - (double)(int32_t)MEM32(ebp + -8)); /* fisub */\n",
         "    fp_top() = bgr_fsub(fp_top(), (double)(int32_t)MEM32(ebp + -8)); /* fisub */\n"),
        ("    fp_top() = RECOMP_FP_PC(sqrt(fp_top())); /* fsqrt */\n",
         "    fp_top() = bgr_fsqrt(fp_top()); /* fsqrt */\n"),
        ("    MEMF(esp + 0x10) = (float)fp_top(); fp_pop(); /* fstp */\n",
         "    MEMF(esp + 0x10) = bgr_fst32(fp_top()); fp_pop(); /* fstp */\n"),
        ("    xmm0.f[0] = xmm0.f[0] + MEMF(0x83EB00); /* addss */\n",
         "    xmm0.f[0] = bgr_ss_add(xmm0.f[0], MEMF(0x83EB00)); /* addss */\n"),
        ("    xmm0.f[0] = xmm0.f[0] / xmm1.f[0]; /* divss */\n",
         "    xmm0.f[0] = bgr_ss_div(xmm0.f[0], xmm1.f[0]); /* divss */\n"),
        ("    xmm1.f[0] = (float)(int32_t)MEM32(0x8A2F00); /* cvtsi2ss */\n",
         "    xmm1.f[0] = bgr_cvtsi2ss((int32_t)MEM32(0x8A2F00)); /* cvtsi2ss */\n"),
        ("    xmm2.f[0] = sqrtf(MEMF(esp + 4)); /* sqrtss */\n",
         "    xmm2.f[0] = bgr_ss_sqrt(MEMF(esp + 4)); /* sqrtss */\n"),
        ("    xmm1 = XMM_MUL(xmm1, xmm0); /* mulps */\n", "    xmm1 = bgr_ps_mul(xmm1, xmm0); /* mulps */\n"),
        ("    eax = MEM32(esp + 4); /* mov */\n", "    eax = MEM32(esp + 4); /* mov */\n"),
    ]
    bad = 0
    for given, want in cases:
        got = rewrite_line(given, c)
        if got != want:
            bad += 1
            print(f"FAIL\n  given {given!r}\n  want  {want!r}\n  got   {got!r}")
    text = '#define RECOMP_GENERATED_CODE\n#include "recomp_funcs.h"\n#include <math.h>\n' + cases[0][0]
    done = rewrite_text(text, new_counts())
    if ADDED not in done or rewrite_text(done, new_counts()) != done:
        bad += 1
        print("FAIL include / second run")
    print("selftest:", "ok" if not bad else f"{bad} failed", f"({len(cases)} lines)")
    return 1 if bad else 0


def main(argv):
    if argv[:1] == ["--selftest"]:
        return selftest()
    check = argv[:1] == ["--check"]
    strict = "--strict" in argv
    files = [a for a in argv if not a.startswith("--")]
    total = new_counts()
    for name in files:
        with open(name, encoding="utf-8", errors="surrogateescape") as f:
            text = f.read()
        counts = new_counts()
        result = rewrite_text(text, counts)
        total.update(counts)
        if not check and result != text:
            import os
            if os.path.islink(name):
                print(f"guest_round: {name} is a symlink into the lift: copy it first", file=sys.stderr)
                return 2
            tmp = name + ".guest_round.tmp"
            with open(tmp, "w", encoding="utf-8", errors="surrogateescape", newline="\n") as f:   # LF on Windows too
                f.write(result)
            os.replace(tmp, name)
    for key in sorted(total):
        print(f"guest_round: {key}: {total[key]}")
    unknown = sum(v for k, v in total.items() if k.startswith("unknown") or k.startswith("no "))
    return 1 if strict and unknown else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
