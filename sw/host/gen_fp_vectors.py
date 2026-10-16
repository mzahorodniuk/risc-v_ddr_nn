#!/usr/bin/env python3
# Description:
#   Generate the test vectors of sw/SoC/examples/fpu_test: FP32, FP16 (Xf16)
#   and BF16 (Xf16alt) operations of the CV32E40P FPU, with the expected
#   result bits and fflags in each of the five RISC-V rounding modes.
#
#   The reference is exact: operands are decoded to Fractions, the operation is
#   carried out exactly and the result is rounded once into the target format
#   (sqrt via an integer square root with 200 guard bits, which can never sit
#   on a rounding boundary). Flags follow the RISC-V F extension: canonical NaN
#   results, tininess detected after rounding, UF only when also inexact, NV
#   for fma(0, inf, qNaN), fcvt.w[u] saturating with NV.
#
#   Standard library only; deterministic for a given seed. Usage:
#     python3 -I gen_fp_vectors.py [--seed N] [--random N] > fp_vectors.h

import argparse
import random
import sys
from fractions import Fraction as Fr
from math import isqrt

RNE, RTZ, RDN, RUP, RMM = range(5)
RMS = (RNE, RTZ, RDN, RUP, RMM)
NX, UF, OF, DZ, NV = 1, 2, 4, 8, 16


class Fmt:
    def __init__(self, name, ebits, mbits):
        self.name, self.e, self.m = name, ebits, mbits
        self.w = 1 + ebits + mbits
        self.bias = (1 << (ebits - 1)) - 1
        self.emin, self.emax = 1 - self.bias, self.bias
        self.sign = 1 << (self.w - 1)
        self.expmask = ((1 << ebits) - 1) << mbits
        self.inf = self.expmask
        self.cnan = self.expmask | (1 << (mbits - 1))
        self.maxf = ((((1 << ebits) - 2) << mbits) | ((1 << mbits) - 1))


S = Fmt("S", 8, 23)
H = Fmt("H", 5, 10)
AH = Fmt("AH", 8, 7)
FMTS = (S, H, AH)

# Operation codes, shared with the C side through the generated header
OPS = ["ADD", "SUB", "MUL", "DIV", "SQRT", "FMADD", "FMSUB", "FNMSUB", "FNMADD",
       "MIN", "MAX", "SGNJ", "SGNJN", "SGNJX", "EQ", "LT", "LE", "CLASS",
       "CVT_W", "CVT_WU", "CVT_F_W", "CVT_F_WU", "CVT_S_F", "CVT_F_S",
       "FMV_X_F", "FMV_F_X"]
OP = {name: i for i, name in enumerate(OPS)}
ROUNDING = {"ADD", "SUB", "MUL", "DIV", "SQRT", "FMADD", "FMSUB", "FNMSUB",
            "FNMADD", "CVT_W", "CVT_WU", "CVT_F_W", "CVT_F_WU", "CVT_F_S"}


# ---------------------------------------------------------------- decoding

def decode(f, bits):
    """('nan', is_snan) | ('inf', sign) | ('num', sign, magnitude)"""
    sign = (bits >> (f.w - 1)) & 1
    exp = (bits >> f.m) & ((1 << f.e) - 1)
    man = bits & ((1 << f.m) - 1)
    if exp == (1 << f.e) - 1:
        if man:
            return ("nan", not (man >> (f.m - 1)) & 1)
        return ("inf", sign)
    if exp == 0:
        return ("num", sign, Fr(man) * Fr(2) ** (f.emin - f.m))
    return ("num", sign, Fr((1 << f.m) | man) * Fr(2) ** (exp - f.bias - f.m))


def signed(v):
    return -v[2] if v[1] else v[2]


def is_snan(v):
    return v[0] == "nan" and v[1]


# ---------------------------------------------------------------- rounding

def ilog2(x):
    """floor(log2(x)) for a Fraction x > 0"""
    e = x.numerator.bit_length() - x.denominator.bit_length()
    if Fr(2) ** e > x:
        e -= 1
    elif Fr(2) ** (e + 1) <= x:
        e += 1
    return e


def round_int(x, sign, rm):
    """Round the magnitude x >= 0 to an integer; returns (n, inexact)"""
    n = x.numerator // x.denominator
    r = x - n
    if r == 0:
        return n, False
    half = Fr(1, 2)
    if rm == RNE:
        up = r > half or (r == half and n & 1)
    elif rm == RTZ:
        up = False
    elif rm == RDN:
        up = sign == 1
    elif rm == RUP:
        up = sign == 0
    else:
        up = r >= half
    return n + up, True


def round_fmt(f, sign, mag, rm):
    """Round sign * mag (mag > 0) into f; returns (bits, flags)"""
    sbit = f.sign if sign else 0
    e = ilog2(mag)
    eq = max(e, f.emin)
    n, inexact = round_int(mag / Fr(2) ** (eq - f.m), sign, rm)
    if n == 1 << (f.m + 1):
        n >>= 1
        eq += 1
    if eq > f.emax:
        to_inf = rm in (RNE, RMM) or (rm == RDN and sign) or (rm == RUP and not sign)
        return sbit | (f.inf if to_inf else f.maxf), OF | NX
    flags = NX if inexact else 0
    if inexact and e < f.emin:
        # tininess after rounding: round as if the exponent were unbounded
        n2, _ = round_int(mag / Fr(2) ** (e - f.m), sign, rm)
        if n2 * Fr(2) ** (e - f.m) < Fr(2) ** f.emin:
            flags |= UF
    if n < (1 << f.m):
        return sbit | n, flags
    return sbit | ((eq + f.bias) << f.m) | (n - (1 << f.m)), flags


def round_signed(f, x, rm, zero_sign=0):
    if x == 0:
        return (f.sign if zero_sign else 0), 0
    return round_fmt(f, 1 if x < 0 else 0, abs(x), rm)


def zero_sum_sign(rm):
    return 1 if rm == RDN else 0


# ---------------------------------------------------------------- operations

def op_add(f, a, b, rm):
    va, vb = decode(f, a), decode(f, b)
    if va[0] == "nan" or vb[0] == "nan":
        return f.cnan, NV if is_snan(va) or is_snan(vb) else 0
    if va[0] == "inf" and vb[0] == "inf":
        return (f.cnan, NV) if va[1] != vb[1] else (f.sign * va[1] | f.inf, 0)
    if va[0] == "inf" or vb[0] == "inf":
        s = va[1] if va[0] == "inf" else vb[1]
        return (f.sign if s else 0) | f.inf, 0
    s = signed(va) + signed(vb)
    if s == 0:
        both_zero = va[2] == 0 and vb[2] == 0 and va[1] == vb[1]
        return round_signed(f, 0, rm, va[1] if both_zero else zero_sum_sign(rm))
    return round_signed(f, s, rm)


def op_mul(f, a, b, rm):
    va, vb = decode(f, a), decode(f, b)
    if va[0] == "nan" or vb[0] == "nan":
        return f.cnan, NV if is_snan(va) or is_snan(vb) else 0
    sign = va[1] ^ vb[1]
    if va[0] == "inf" or vb[0] == "inf":
        if (va[0] == "num" and va[2] == 0) or (vb[0] == "num" and vb[2] == 0):
            return f.cnan, NV
        return (f.sign if sign else 0) | f.inf, 0
    p = va[2] * vb[2]
    if p == 0:
        return (f.sign if sign else 0), 0
    return round_fmt(f, sign, p, rm)


def op_div(f, a, b, rm):
    va, vb = decode(f, a), decode(f, b)
    if va[0] == "nan" or vb[0] == "nan":
        return f.cnan, NV if is_snan(va) or is_snan(vb) else 0
    sign = va[1] ^ vb[1]
    sbit = f.sign if sign else 0
    if va[0] == "inf":
        return (f.cnan, NV) if vb[0] == "inf" else (sbit | f.inf, 0)
    if vb[0] == "inf":
        return sbit, 0
    if vb[2] == 0:
        return (f.cnan, NV) if va[2] == 0 else (sbit | f.inf, DZ)
    if va[2] == 0:
        return sbit, 0
    return round_fmt(f, sign, va[2] / vb[2], rm)


def op_sqrt(f, a, rm):
    va = decode(f, a)
    if va[0] == "nan":
        return f.cnan, NV if va[1] else 0
    if va[0] == "inf":
        return (f.cnan, NV) if va[1] else (f.inf, 0)
    if va[2] == 0:
        return (f.sign if va[1] else 0), 0
    if va[1]:
        return f.cnan, NV
    k = 200
    scaled = va[2] * Fr(2) ** (2 * k)
    assert scaled.denominator == 1
    s = isqrt(scaled.numerator)
    if s * s == scaled.numerator:
        return round_fmt(f, 0, Fr(s) / Fr(2) ** k, rm)
    return round_fmt(f, 0, (Fr(s) + Fr(1, 2)) / Fr(2) ** k, rm)


def op_fma(f, a, b, c, rm, neg_prod, neg_c):
    va, vb, vc = decode(f, a), decode(f, b), decode(f, c)
    zero_inf = ((va[0] == "inf" and vb[0] == "num" and vb[2] == 0) or
                (vb[0] == "inf" and va[0] == "num" and va[2] == 0))
    if va[0] == "nan" or vb[0] == "nan" or vc[0] == "nan":
        nv = is_snan(va) or is_snan(vb) or is_snan(vc) or zero_inf
        return f.cnan, NV if nv else 0
    if zero_inf:
        return f.cnan, NV
    ps = va[1] ^ vb[1] ^ neg_prod
    cs = vc[1] ^ neg_c
    if va[0] == "inf" or vb[0] == "inf":
        if vc[0] == "inf" and cs != ps:
            return f.cnan, NV
        return (f.sign if ps else 0) | f.inf, 0
    if vc[0] == "inf":
        return (f.sign if cs else 0) | f.inf, 0
    p = va[2] * vb[2]
    s = (-p if ps else p) + (-vc[2] if cs else vc[2])
    if s == 0:
        if p == 0 and vc[2] == 0 and ps == cs:
            return round_signed(f, 0, rm, ps)
        return round_signed(f, 0, rm, zero_sum_sign(rm))
    return round_signed(f, s, rm)


def op_minmax(f, a, b, is_max):
    va, vb = decode(f, a), decode(f, b)
    nv = NV if is_snan(va) or is_snan(vb) else 0
    if va[0] == "nan" and vb[0] == "nan":
        return f.cnan, nv
    if va[0] == "nan":
        return b, nv
    if vb[0] == "nan":
        return a, nv

    def key(v, bits):
        if v[0] == "inf":
            return (Fr(-1 if v[1] else 1) * Fr(10) ** 40, 0)
        return (signed(v), 0 if v[1] else 1)       # -0 < +0
    ka, kb = key(va, a), key(vb, b)
    if is_max:
        return (a if ka >= kb else b), nv
    return (a if ka <= kb else b), nv


def op_cmp(f, a, b, kind):
    va, vb = decode(f, a), decode(f, b)
    if va[0] == "nan" or vb[0] == "nan":
        if kind == "EQ":
            return 0, NV if is_snan(va) or is_snan(vb) else 0
        return 0, NV

    def val(v):
        if v[0] == "inf":
            return Fr(-1 if v[1] else 1) * Fr(10) ** 40
        return signed(v)
    x, y = val(va), val(vb)
    return int({"EQ": x == y, "LT": x < y, "LE": x <= y}[kind]), 0


def op_class(f, a):
    v = decode(f, a)
    if v[0] == "nan":
        return (1 << 8) if v[1] else (1 << 9), 0
    if v[0] == "inf":
        return (1 << 0) if v[1] else (1 << 7), 0
    exp = (a >> f.m) & ((1 << f.e) - 1)
    if v[2] == 0:
        return (1 << 3) if v[1] else (1 << 4), 0
    if exp == 0:
        return (1 << 2) if v[1] else (1 << 5), 0
    return (1 << 1) if v[1] else (1 << 6), 0


def op_cvt_w(f, a, rm, unsigned):
    lo, hi = (0, (1 << 32) - 1) if unsigned else (-(1 << 31), (1 << 31) - 1)
    v = decode(f, a)
    if v[0] == "nan":
        return hi & 0xffffffff, NV
    if v[0] == "inf":
        return (lo if v[1] else hi) & 0xffffffff, NV
    n, inexact = round_int(v[2], v[1], rm)
    n = -n if v[1] else n
    if n < lo or n > hi:
        return (lo if n < lo else hi) & 0xffffffff, NV
    return n & 0xffffffff, NX if inexact else 0


def op_cvt_f_w(f, x, rm, unsigned):
    n = x if unsigned else (x - (1 << 32) if x >> 31 else x)
    return round_signed(f, Fr(n), rm)


def op_cvt_s_f(f, a):
    v = decode(f, a)
    if v[0] == "nan":
        return S.cnan, NV if v[1] else 0
    if v[0] == "inf":
        return (S.sign if v[1] else 0) | S.inf, 0
    if v[2] == 0:
        return (S.sign if v[1] else 0), 0
    return round_fmt(S, v[1], v[2], RNE)


def op_cvt_f_s(f, a, rm):
    v = decode(S, a)
    if v[0] == "nan":
        return f.cnan, NV if v[1] else 0
    if v[0] == "inf":
        return (f.sign if v[1] else 0) | f.inf, 0
    if v[2] == 0:
        return (f.sign if v[1] else 0), 0
    return round_fmt(f, v[1], v[2], rm)


def evaluate(f, op, a, b, c, rm):
    mask = (1 << f.w) - 1
    a, b, c = a & mask, b & mask, c & mask
    if op == "ADD":
        return op_add(f, a, b, rm)
    if op == "SUB":
        return op_add(f, a, b ^ f.sign, rm)
    if op == "MUL":
        return op_mul(f, a, b, rm)
    if op == "DIV":
        return op_div(f, a, b, rm)
    if op == "SQRT":
        return op_sqrt(f, a, rm)
    if op in ("FMADD", "FMSUB", "FNMSUB", "FNMADD"):
        neg_prod = op in ("FNMSUB", "FNMADD")
        neg_c = op in ("FMSUB", "FNMADD")
        return op_fma(f, a, b, c, rm, neg_prod, neg_c)
    if op in ("MIN", "MAX"):
        return op_minmax(f, a, b, op == "MAX")
    if op == "SGNJ":
        return (a & ~f.sign) | (b & f.sign), 0
    if op == "SGNJN":
        return (a & ~f.sign) | (~b & f.sign), 0
    if op == "SGNJX":
        return a ^ (b & f.sign), 0
    if op in ("EQ", "LT", "LE"):
        return op_cmp(f, a, b, op)
    if op == "CLASS":
        return op_class(f, a)
    raise ValueError(op)


def expected(f, op, a, b, c, rm):
    """(result as the 32-bit value the test reads back, fflags)"""
    if op in ("CVT_W", "CVT_WU"):
        return op_cvt_w(f, a & ((1 << f.w) - 1), rm, op == "CVT_WU")
    if op in ("CVT_F_W", "CVT_F_WU"):
        return op_cvt_f_w(f, a, rm, op == "CVT_F_WU")
    if op == "CVT_S_F":
        return op_cvt_s_f(f, a & ((1 << f.w) - 1))
    if op == "CVT_F_S":
        return op_cvt_f_s(f, a, rm)
    if op == "FMV_X_F":      # fmv.x.fmt sign-extends narrow formats
        v = a & ((1 << f.w) - 1)
        return (v | (0xffffffff ^ ((1 << f.w) - 1)) if v >> (f.w - 1) else v), 0
    if op == "FMV_F_X":
        return a & ((1 << f.w) - 1), 0
    return evaluate(f, op, a, b, c, rm)


# ---------------------------------------------------------------- operands

def specials(f):
    one = f.bias << f.m
    return [0, f.sign, 1, (1 << f.m) - 1, 1 << f.m, one, one | f.sign,
            one | (1 << (f.m - 1)), f.maxf, f.maxf | f.sign, f.inf,
            f.inf | f.sign, f.cnan, f.inf | 1, f.cnan | f.sign | 1,
            (1 << f.m) | f.sign | 3]


def rand_val(rng, f, kind=None):
    kind = kind or rng.choices(["near", "any", "tiny", "special"], [70, 15, 10, 5])[0]
    sign = rng.getrandbits(1) * f.sign
    man = rng.getrandbits(f.m)
    if kind == "near":
        exp = f.bias + rng.randint(-6, 6)
    elif kind == "any":
        exp = rng.randint(1, (1 << f.e) - 2)
    elif kind == "tiny":
        exp = rng.choice([0, 0, 1, 2])
    else:
        return rng.choice(specials(f))
    return sign | (exp << f.m) | man


def rand_int(rng):
    bits = rng.randint(0, 32)
    x = rng.getrandbits(bits) if bits else 0
    return x & 0xffffffff


def rand_operands(rng, f, op):
    if op in ("CVT_F_W", "CVT_F_WU", "FMV_F_X", "FMV_X_F"):
        return rand_int(rng) if op != "FMV_X_F" else rand_val(rng, f), 0, 0
    if op == "CVT_F_S":
        return rand_val(rng, S), 0, 0
    if op in ("CVT_W", "CVT_WU"):
        if rng.random() < 0.8:      # mostly in the integer range
            sign = rng.getrandbits(1) * f.sign
            exp = min(f.bias + rng.randint(-2, 33), (1 << f.e) - 2)
            return sign | (exp << f.m) | rng.getrandbits(f.m), 0, 0
        return rand_val(rng, f), 0, 0
    a, b, c = rand_val(rng, f), rand_val(rng, f), rand_val(rng, f)
    if op in ("ADD", "SUB", "FMADD", "FMSUB", "FNMSUB", "FNMADD") and rng.random() < 0.3:
        # close exponents: cancellation
        exp_a = (a >> f.m) & ((1 << f.e) - 1)
        b = (b & (f.sign | ((1 << f.m) - 1))) | (exp_a << f.m)
        c = (c & (f.sign | ((1 << f.m) - 1))) | (exp_a << f.m)
    return a, b, c


def applies(f, op):
    if op in ("CVT_S_F", "CVT_F_S"):
        return f is not S
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--random", type=int, default=24,
                    help="random operand sets per (format, op, rounding mode)")
    args = ap.parse_args()
    rng = random.Random(args.seed)

    vecs = []
    for fi, f in enumerate(FMTS):
        sp = specials(f)
        for op in OPS:
            if not applies(f, op):
                continue
            rms = RMS if op in ROUNDING else (RNE,)
            # directed: every pair of special values (unary ops: every value)
            if op in ("CVT_F_W", "CVT_F_WU", "FMV_F_X"):
                directed = [(x, 0, 0) for x in (0, 1, 0x7fffffff, 0x80000000, 0xffffffff,
                                                 0x00ffffff, 0x01000001, 0x7fffffc0)]
            elif op == "CVT_F_S":
                directed = [(x, 0, 0) for x in specials(S)]
            elif op in ("SQRT", "CLASS", "CVT_W", "CVT_WU", "CVT_S_F", "FMV_X_F"):
                directed = [(x, 0, 0) for x in sp]
            elif op.startswith("F") and op.endswith(("ADD", "SUB")):
                directed = [(x, y, z) for x in sp[::3] for y in sp[::3] for z in sp[::3]]
            else:
                directed = [(x, y, 0) for x in sp for y in sp]
            for rm in rms:
                cases = directed if rm == RNE else directed[::4]
                cases = cases + [rand_operands(rng, f, op) for _ in range(args.random)]
                for a, b, c in cases:
                    res, flags = expected(f, op, a, b, c, rm)
                    vecs.append((OP[op], fi, rm, flags, a, b, c, res & 0xffffffff))

    out = sys.stdout
    out.write("// Generated by sw/host/gen_fp_vectors.py -- do not edit.\n")
    out.write(f"// seed {args.seed}, {args.random} random cases per (format, op, rm)\n")
    out.write("#ifndef FP_VECTORS_H\n#define FP_VECTORS_H\n\n#include <stdint.h>\n\n")
    for i, f in enumerate(FMTS):
        out.write(f"#define FMT_{f.name} {i}\n")
    out.write(f"#define FPV_N_FMTS {len(FMTS)}\n\n")
    for name in OPS:
        out.write(f"#define OP_{name} {OP[name]}\n")
    out.write(f"#define FPV_N_OPS {len(OPS)}\n\n")
    out.write("static const char *const fpv_op_name[FPV_N_OPS] = {\n")
    out.write("".join(f'    "{n}",\n' for n in OPS))
    out.write("};\n\n")
    out.write("typedef struct {\n    uint8_t op, fmt, rm, flags;\n"
              "    uint32_t a, b, c, res;\n} fpv_t;\n\n")
    out.write(f"#define FPV_N {len(vecs)}\n")
    out.write("static const fpv_t fpv[FPV_N] __attribute__((section(\".ddr.fpv\"))) = {\n")
    for v in vecs:
        out.write("    {%d,%d,%d,0x%02x,0x%08x,0x%08x,0x%08x,0x%08x},\n" % v)
    out.write("};\n\n#endif // FP_VECTORS_H\n")


if __name__ == "__main__":
    main()
