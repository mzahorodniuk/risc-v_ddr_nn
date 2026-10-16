// Description:
//   Conformance test of the CV32E40P FPU: FP32 (F), FP16 (Xf16, which uses
//   Zfh's encoding) and BF16 (Xf16alt, through .insn as in xf16alt.h).
//
//   inc/fp_vectors.h comes from sw/host/gen_fp_vectors.py (built by the
//   Makefile) and holds, per (format, operation, rounding mode), directed
//   special-value cases and seeded random ones, with the exact result and
//   fflags. Each vector runs in a single asm block: write frm, clear fflags,
//   move the raw operand bits into ft0..ft2 with fmv.w.x (the FPU does not
//   NaN-box, so a 16-bit format just reads the low half), execute the
//   instruction with dynamic rounding, read the result and fflags. Result and
//   flags must both match bit for bit, except for the known deviations of
//   this FPU (see known_deviation()), which are counted and reported apart.
//
//   A second part measures cycles per operation: a chain of 32 dependent
//   instructions (latency) and of 32 independent ones (issue rate).

#include "simplyv.h"
#include <stdint.h>

#include "fp_vectors.h"

#define MAX_REPORTED_PER_OP 3

static const char *const fmt_name[FPV_N_FMTS] = { "fp32", "fp16", "bf16" };
static const char *const rm_name[8] = { "rne", "rtz", "rdn", "rup", "rmm", "?", "?", "dyn" };

////////////////////////////////
// One vector                 //
////////////////////////////////

// FP result in ft3
#define RUN_FF(insn)                                                             \
    __asm__ volatile ("csrw frm, %[rm]\n\tcsrw fflags, x0\n\t"                   \
                      "fmv.w.x ft0, %[a]\n\tfmv.w.x ft1, %[b]\n\t"               \
                      "fmv.w.x ft2, %[c]\n\t"                                    \
                      insn "\n\t"                                                \
                      "fmv.x.w %[r], ft3\n\tcsrr %[f], fflags"                   \
                      : [r] "=&r"(r), [f] "=&r"(fl)                              \
                      : [rm] "r"(rm), [a] "r"(a), [b] "r"(b), [c] "r"(c)         \
                      : "ft0", "ft1", "ft2", "ft3")

// Integer result in %[r]
#define RUN_XF(insn)                                                             \
    __asm__ volatile ("csrw frm, %[rm]\n\tcsrw fflags, x0\n\t"                   \
                      "fmv.w.x ft0, %[a]\n\tfmv.w.x ft1, %[b]\n\t"               \
                      insn "\n\t"                                                \
                      "csrr %[f], fflags"                                        \
                      : [r] "=&r"(r), [f] "=&r"(fl)                              \
                      : [rm] "r"(rm), [a] "r"(a), [b] "r"(b)                     \
                      : "ft0", "ft1")

// Integer operand %[a], FP result in ft3
#define RUN_FX(insn)                                                             \
    __asm__ volatile ("csrw frm, %[rm]\n\tcsrw fflags, x0\n\t"                   \
                      insn "\n\t"                                                \
                      "fmv.x.w %[r], ft3\n\tcsrr %[f], fflags"                   \
                      : [r] "=&r"(r), [f] "=&r"(fl)                              \
                      : [rm] "r"(rm), [a] "r"(a)                                 \
                      : "ft3")

// bfloat16: see sw/SoC/lib/simplyv/inc/xf16alt.h for the encodings
#define AH(f3, f7, rd, rs1, rs2) ".insn r OP_FP, " #f3 ", " #f7 ", " rd ", " rs1 ", " rs2
#define AH4(opc) ".insn r4 " #opc ", 5, 2, ft3, ft0, ft1, ft2"

// X(op, kind, fp32, fp16, bf16)
#define FP_OPS(X)                                                                                      \
    X(ADD,      FF, "fadd.s ft3, ft0, ft1",       "fadd.h ft3, ft0, ft1",       AH(5, 0x02, "ft3", "ft0", "ft1"))    \
    X(SUB,      FF, "fsub.s ft3, ft0, ft1",       "fsub.h ft3, ft0, ft1",       AH(5, 0x06, "ft3", "ft0", "ft1"))    \
    X(MUL,      FF, "fmul.s ft3, ft0, ft1",       "fmul.h ft3, ft0, ft1",       AH(5, 0x0a, "ft3", "ft0", "ft1"))    \
    X(DIV,      FF, "fdiv.s ft3, ft0, ft1",       "fdiv.h ft3, ft0, ft1",       AH(5, 0x0e, "ft3", "ft0", "ft1"))    \
    X(SQRT,     FF, "fsqrt.s ft3, ft0",           "fsqrt.h ft3, ft0",           AH(5, 0x2e, "ft3", "ft0", "f0"))     \
    X(FMADD,    FF, "fmadd.s ft3, ft0, ft1, ft2", "fmadd.h ft3, ft0, ft1, ft2", AH4(MADD))                           \
    X(FMSUB,    FF, "fmsub.s ft3, ft0, ft1, ft2", "fmsub.h ft3, ft0, ft1, ft2", AH4(MSUB))                           \
    X(FNMSUB,   FF, "fnmsub.s ft3, ft0, ft1, ft2","fnmsub.h ft3, ft0, ft1, ft2",AH4(NMSUB))                          \
    X(FNMADD,   FF, "fnmadd.s ft3, ft0, ft1, ft2","fnmadd.h ft3, ft0, ft1, ft2",AH4(NMADD))                          \
    X(MIN,      FF, "fmin.s ft3, ft0, ft1",       "fmin.h ft3, ft0, ft1",       AH(4, 0x16, "ft3", "ft0", "ft1"))    \
    X(MAX,      FF, "fmax.s ft3, ft0, ft1",       "fmax.h ft3, ft0, ft1",       AH(5, 0x16, "ft3", "ft0", "ft1"))    \
    X(SGNJ,     FF, "fsgnj.s ft3, ft0, ft1",      "fsgnj.h ft3, ft0, ft1",      AH(4, 0x12, "ft3", "ft0", "ft1"))    \
    X(SGNJN,    FF, "fsgnjn.s ft3, ft0, ft1",     "fsgnjn.h ft3, ft0, ft1",     AH(5, 0x12, "ft3", "ft0", "ft1"))    \
    X(SGNJX,    FF, "fsgnjx.s ft3, ft0, ft1",     "fsgnjx.h ft3, ft0, ft1",     AH(6, 0x12, "ft3", "ft0", "ft1"))    \
    X(EQ,       XF, "feq.s %[r], ft0, ft1",       "feq.h %[r], ft0, ft1",       AH(6, 0x52, "%[r]", "ft0", "ft1"))   \
    X(LT,       XF, "flt.s %[r], ft0, ft1",       "flt.h %[r], ft0, ft1",       AH(5, 0x52, "%[r]", "ft0", "ft1"))   \
    X(LE,       XF, "fle.s %[r], ft0, ft1",       "fle.h %[r], ft0, ft1",       AH(4, 0x52, "%[r]", "ft0", "ft1"))   \
    X(CLASS,    XF, "fclass.s %[r], ft0",         "fclass.h %[r], ft0",         AH(5, 0x72, "%[r]", "ft0", "x0"))    \
    X(CVT_W,    XF, "fcvt.w.s %[r], ft0",         "fcvt.w.h %[r], ft0",         AH(5, 0x62, "%[r]", "ft0", "x0"))    \
    X(CVT_WU,   XF, "fcvt.wu.s %[r], ft0",        "fcvt.wu.h %[r], ft0",        AH(5, 0x62, "%[r]", "ft0", "x1"))    \
    X(CVT_F_W,  FX, "fcvt.s.w ft3, %[a]",         "fcvt.h.w ft3, %[a]",         AH(5, 0x6a, "ft3", "%[a]", "x0"))    \
    X(CVT_F_WU, FX, "fcvt.s.wu ft3, %[a]",        "fcvt.h.wu ft3, %[a]",        AH(5, 0x6a, "ft3", "%[a]", "x1"))    \
    X(CVT_S_F,  FF, "",                           "fcvt.s.h ft3, ft0",          AH(7, 0x20, "ft3", "ft0", "f6"))     \
    X(CVT_F_S,  FF, "",                           "fcvt.h.s ft3, ft0",          AH(5, 0x22, "ft3", "ft0", "f0"))     \
    X(FMV_X_F,  XF, "fmv.x.w %[r], ft0",          "fmv.x.h %[r], ft0",          AH(4, 0x72, "%[r]", "ft0", "x0"))    \
    X(FMV_F_X,  FX, "fmv.w.x ft3, %[a]",          "fmv.h.x ft3, %[a]",          AH(4, 0x7a, "ft3", "%[a]", "x0"))

#define FP_CASES(op, kind, s, h, ah)                                             \
    case FMT_S  * FPV_N_OPS + OP_##op: RUN_##kind(s);  fp_res = (#kind[0] == 'F'); break; \
    case FMT_H  * FPV_N_OPS + OP_##op: RUN_##kind(h);  fp_res = (#kind[0] == 'F'); break; \
    case FMT_AH * FPV_N_OPS + OP_##op: RUN_##kind(ah); fp_res = (#kind[0] == 'F'); break;

// Returns the result as the expected value is stored: an FP result of a
// 16-bit format in the low half, an integer result as is.
static __attribute__((noinline)) uint32_t run_vector(const fpv_t *v, uint32_t *flags)
{
    uint32_t a = v->a, b = v->b, c = v->c, rm = v->rm;
    uint32_t r = 0, fl = 0;
    int fp_res = 0;

    switch (v->fmt * FPV_N_OPS + v->op) {
        FP_OPS(FP_CASES)
        default: fl = 0xff; break;
    }
    *flags = fl;
    if (fp_res && v->fmt != FMT_S && v->op != OP_CVT_S_F)    // fcvt.s.fmt returns fp32
        r &= 0xffff;
    return r;
}

////////////////////////////////
// Cycles per operation       //
////////////////////////////////

static inline uint32_t rd_mcycle(void)
{
    uint32_t v;
    __asm__ volatile ("csrr %0, mcycle" : "=r"(v) :: "memory");
    return v;
}

#define REP32(insn) ".rept 32\n\t" insn "\n\t.endr\n\t"

// ft0 = x (1.0), ft1 = one, ft2 = zero; the chains keep ft0 at 1.0
#define TIME32(insns, one)                                                       \
    ({                                                                           \
        uint32_t t0_, t1_;                                                       \
        __asm__ volatile ("csrw frm, x0\n\t"                                     \
                          "fmv.w.x ft0, %[o]\n\tfmv.w.x ft1, %[o]\n\t"           \
                          "fmv.w.x ft2, x0\n\tfmv.w.x ft3, %[o]\n\t"             \
                          "fmv.w.x ft4, %[o]\n\tfmv.w.x ft5, %[o]\n\t"           \
                          "csrr %[t0], mcycle\n\t"                               \
                          insns                                                  \
                          "csrr %[t1], mcycle"                                   \
                          : [t0] "=&r"(t0_), [t1] "=&r"(t1_)                     \
                          : [o] "r"(one)                                         \
                          : "ft0", "ft1", "ft2", "ft3", "ft4", "ft5");           \
        t1_ - t0_;                                                               \
    })

// cycles x100 per instruction, rounded
static uint32_t per100(uint32_t cyc)
{
    return (cyc * 100 + 16) / 32;
}

static void print_timing(const char *what, const uint32_t cyc[FPV_N_FMTS])
{
    printf("%-26s", what);
    for (int f = 0; f < FPV_N_FMTS; f++)
        printf("  %4u.%02u", per100(cyc[f]) / 100, per100(cyc[f]) % 100);
    printf("\n\r");
}

static void timing(void)
{
    static const uint32_t one[FPV_N_FMTS] = { 0x3f800000u, 0x3c00u, 0x3f80u };
    uint32_t cyc[FPV_N_FMTS];

    printf("\n\rcycles per instruction    fp32     fp16     bf16\n\r");

#define TIME_ROW(label, s, h, ah)                                                \
    cyc[FMT_S]  = TIME32(REP32(s),  one[FMT_S]);                                 \
    cyc[FMT_H]  = TIME32(REP32(h),  one[FMT_H]);                                 \
    cyc[FMT_AH] = TIME32(REP32(ah), one[FMT_AH]);                                \
    print_timing(label, cyc);

    TIME_ROW("fadd   dependent",
             "fadd.s ft0, ft0, ft2", "fadd.h ft0, ft0, ft2", AH(5, 0x02, "ft0", "ft0", "ft2"))
    TIME_ROW("fmul   dependent",
             "fmul.s ft0, ft0, ft1", "fmul.h ft0, ft0, ft1", AH(5, 0x0a, "ft0", "ft0", "ft1"))
    TIME_ROW("fmadd  dependent",
             "fmadd.s ft0, ft0, ft1, ft2", "fmadd.h ft0, ft0, ft1, ft2",
             ".insn r4 MADD, 5, 2, ft0, ft0, ft1, ft2")
    TIME_ROW("fmadd  independent",
             "fmadd.s ft3, ft1, ft1, ft2\n\tfmadd.s ft4, ft1, ft1, ft2",
             "fmadd.h ft3, ft1, ft1, ft2\n\tfmadd.h ft4, ft1, ft1, ft2",
             ".insn r4 MADD, 5, 2, ft3, ft1, ft1, ft2\n\t.insn r4 MADD, 5, 2, ft4, ft1, ft1, ft2")
    TIME_ROW("fdiv   dependent",
             "fdiv.s ft0, ft0, ft1", "fdiv.h ft0, ft0, ft1", AH(5, 0x0e, "ft0", "ft0", "ft1"))
    TIME_ROW("fsqrt  dependent",
             "fsqrt.s ft0, ft0", "fsqrt.h ft0, ft0", AH(5, 0x2e, "ft0", "ft0", "f0"))
    TIME_ROW("fmin   dependent",
             "fmin.s ft0, ft0, ft1", "fmin.h ft0, ft0, ft1", AH(4, 0x16, "ft0", "ft0", "ft1"))

    // fp16/bf16 -> fp32 -> fp16/bf16, dependent; nothing to convert for fp32
    uint32_t h  = TIME32(REP32("fcvt.s.h ft0, ft0\n\tfcvt.h.s ft0, ft0"), one[FMT_H]);
    uint32_t ah = TIME32(REP32(AH(7, 0x20, "ft0", "ft0", "f6") "\n\t"
                               AH(5, 0x22, "ft0", "ft0", "f0")), one[FMT_AH]);
    printf("%-26s        -  %4u.%02u  %4u.%02u\n\r", "fcvt to fp32 and back",
           per100(h) / 100, per100(h) % 100, per100(ah) / 100, per100(ah) % 100);
}

////////////////////////////////
// Known deviations           //
////////////////////////////////

// Documented in doc/FPU_PLAN.md. Anything else is a failure.
//  - DIV, SQRT: the PULP iterative divider, which FPnew requires once FP16 or
//    BF16 is enabled, is not correctly rounded and mis-reports flags.
//  - FPnew flags, results correct: an int -> fp16 conversion that overflows
//    raises NV|NX instead of OF|NX; converting an infinity between formats
//    raises NX.
#define NX_ 0x01
#define OF_ 0x04
#define NV_ 0x10

static int is_inf(uint32_t fmt, uint32_t x)
{
    return fmt == FMT_S ? (x & 0x7fffffffu) == 0x7f800000u
         : fmt == FMT_H ? (x & 0x7fffu) == 0x7c00u
         :                (x & 0x7fffu) == 0x7f80u;
}

static int known_deviation(const fpv_t *v, uint32_t r, uint32_t flags)
{
    if (v->op == OP_DIV || v->op == OP_SQRT)
        return 1;
    if (r != v->res)
        return 0;
    if ((v->op == OP_CVT_F_W || v->op == OP_CVT_F_WU) && v->fmt == FMT_H)
        return v->flags == (OF_ | NX_) && flags == (NV_ | NX_);
    if (v->op == OP_CVT_S_F)
        return is_inf(v->fmt, v->a) && v->flags == 0 && flags == NX_;
    if (v->op == OP_CVT_F_S)
        return is_inf(FMT_S, v->a) && v->flags == 0 && flags == NX_;
    return 0;
}

// Distance in units in the last place between two finite results of the same
// sign; 0xffffffff when that is not defined (NaN, infinity, sign differs)
static uint32_t ulp_distance(uint32_t fmt, uint32_t a, uint32_t b)
{
    uint32_t sign = fmt == FMT_S ? 0x80000000u : 0x8000u;
    uint32_t nan_or_inf = fmt == FMT_S ? 0x7f800000u : fmt == FMT_H ? 0x7c00u : 0x7f80u;
    if ((a & sign) != (b & sign) || (a & nan_or_inf) == nan_or_inf || (b & nan_or_inf) == nan_or_inf)
        return 0xffffffffu;
    return a > b ? a - b : b - a;
}

////////////////////////////////
// Main                       //
////////////////////////////////

int main(void)
{
    // .bss is not zeroed by the startup code: initialise explicitly
    static uint32_t pass[FPV_N_FMTS][FPV_N_OPS], total[FPV_N_FMTS][FPV_N_OPS];
    static uint32_t val_bad[FPV_N_FMTS][FPV_N_OPS], unexpected[FPV_N_FMTS][FPV_N_OPS];
    static uint32_t max_ulp[FPV_N_FMTS][FPV_N_OPS], special[FPV_N_FMTS][FPV_N_OPS];
    for (int f = 0; f < FPV_N_FMTS; f++)
        for (int o = 0; o < FPV_N_OPS; o++)
            pass[f][o] = total[f][o] = val_bad[f][o] = unexpected[f][o] =
                max_ulp[f][o] = special[f][o] = 0;

    simplyv_init();                             // UART
    __asm__ volatile ("csrw 0x320, zero");      // enable mcycle

    printf("\n\rfpu_test: %u vectors at 0x%08x\n\r\n\r", FPV_N, (uint32_t)fpv);

    uint32_t bad = 0, n_unexpected = 0;
    for (uint32_t i = 0; i < FPV_N; i++) {
        const fpv_t *v = &fpv[i];
        uint32_t flags;
        uint32_t r = run_vector(v, &flags);
        total[v->fmt][v->op]++;
        if (r == v->res && flags == v->flags) {
            pass[v->fmt][v->op]++;
            continue;
        }
        bad++;
        int gross = 0;          // a wrong result that is not a few ulp off
        if (r != v->res) {
            val_bad[v->fmt][v->op]++;
            uint32_t d = ulp_distance(v->fmt, r, v->res);
            if (d == 0xffffffffu) {
                special[v->fmt][v->op]++;
                gross = 1;
            } else if (d > max_ulp[v->fmt][v->op])
                max_ulp[v->fmt][v->op] = d;
        }
        int known = known_deviation(v, r, flags);
        if (!known) {
            unexpected[v->fmt][v->op]++;
            n_unexpected++;
        }
        if (total[v->fmt][v->op] - pass[v->fmt][v->op] <= MAX_REPORTED_PER_OP || gross)
            printf("  %s %s %-8s %s a %08x b %08x c %08x: got %08x/%02x, expected %08x/%02x\n\r",
                   known ? "known   " : "MISMATCH", fmt_name[v->fmt], fpv_op_name[v->op],
                   rm_name[v->rm & 7], v->a, v->b, v->c, r, flags, v->res, v->flags);
    }

    // pass / total, then (wrong results; the rest of the failures are flags
    // only), then k = all of them known deviations, * = unexpected failures
    printf("\n\rop                fp32                   fp16                   bf16\n\r");
    for (int o = 0; o < FPV_N_OPS; o++) {
        printf("%-9s", fpv_op_name[o]);
        for (int f = 0; f < FPV_N_FMTS; f++) {
            if (!total[f][o])
                printf("          -            ");
            else if (pass[f][o] == total[f][o])
                printf("  %5u / %5u        ", pass[f][o], total[f][o]);
            else
                printf("  %5u / %5u (%4u)%c", pass[f][o], total[f][o], val_bad[f][o],
                       unexpected[f][o] ? '*' : 'k');
        }
        printf("\n\r");
    }

    printf("\n\rwrong results of the divider: max error in ulp (results that are NaN/inf or of the other sign)\n\r");
    for (int o = OP_DIV; o <= OP_SQRT; o++) {
        printf("%-9s", fpv_op_name[o]);
        for (int f = 0; f < FPV_N_FMTS; f++)
            printf("  %4u wrong, max %3u ulp (%3u)", val_bad[f][o], max_ulp[f][o], special[f][o]);
        printf("\n\r");
    }

    printf("\n\rvectors matching: %u / %u; known deviations %u, unexpected %u\n\r",
           FPV_N - bad, FPV_N, bad - n_unexpected, n_unexpected);

    timing();

    int ok = n_unexpected == 0;
    printf("\n\r%s\n\r", ok ? "RESULT: PASS (except the known deviations above)" : "RESULT: FAIL");
    return ok ? SIMPLYV_OK : SIMPLYV_ERROR;
}
