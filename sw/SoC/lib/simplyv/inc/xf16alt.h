// Description:
//   bfloat16 (PULP Xf16alt) instructions of the CV32E40P FPU, as .insn
//   wrappers: GCC cannot emit them. Encodings follow cv32e40p_decoder.sv:
//   bfloat16 is fmt=10 (like Zfh's H) with rm=101 for arithmetic, so its
//   arithmetic only rounds dynamically (frm); the non-computational ops
//   (sgnj, min/max, compare, fmv, fclass) select bfloat16 with rm[2]=1.
//   For F2F conversions the source format is in rs2: 000 S, 010 H, 110 AH.
//
//   A bfloat16 value lives in the low 16 bits of an f register. Its C
//   container is bf16r_t (a float, only ever moved, never computed on as one).
//   The FPU does not NaN-box, so the upper 16 bits are don't-care.

#ifndef XF16ALT_H
#define XF16ALT_H

#include <stdint.h>

typedef float bf16r_t;

// R-type OP-FP: funct7 = funct5 << 2 | fmt
#define XF16ALT_R(funct3, funct7, rd, rs1, rs2) \
    ".insn r OP_FP, " #funct3 ", " #funct7 ", " rd ", " rs1 ", " rs2

// fmv.ah.x / fmv.x.ah (funct5 11110 / 11100, rm 100)
static inline bf16r_t bf16_from_bits(uint32_t x)
{
    bf16r_t r;
    __asm__ volatile (XF16ALT_R(4, 0x7a, "%0", "%1", "x0") : "=f"(r) : "r"(x));
    return r;
}

static inline uint16_t bf16_to_bits(bf16r_t a)
{
    uint32_t x;
    __asm__ volatile (XF16ALT_R(4, 0x72, "%0", "%1", "x0") : "=r"(x) : "f"(a));
    return (uint16_t)x;
}

// flh / fsh (LOAD_FP / STORE_FP, width 001): format-agnostic 16-bit moves
static inline bf16r_t bf16_load(const uint16_t *p)
{
    bf16r_t r;
    __asm__ volatile (".insn i LOAD_FP, 1, %0, 0(%1)" : "=f"(r) : "r"(p) : "memory");
    return r;
}

static inline void bf16_store(uint16_t *p, bf16r_t a)
{
    __asm__ volatile (".insn s STORE_FP, 1, %0, 0(%1)" :: "f"(a), "r"(p) : "memory");
}

// Arithmetic, rm=101 (rounding from frm)
#define XF16ALT_BINOP(name, funct7)                                              \
    static inline bf16r_t name(bf16r_t a, bf16r_t b)                             \
    {                                                                            \
        bf16r_t r;                                                               \
        __asm__ volatile (XF16ALT_R(5, funct7, "%0", "%1", "%2")                 \
                          : "=f"(r) : "f"(a), "f"(b));                           \
        return r;                                                                \
    }

XF16ALT_BINOP(bf16_add, 0x02)   // 00000_10
XF16ALT_BINOP(bf16_sub, 0x06)   // 00001_10
XF16ALT_BINOP(bf16_mul, 0x0a)   // 00010_10
XF16ALT_BINOP(bf16_div, 0x0e)   // 00011_10

static inline bf16r_t bf16_sqrt(bf16r_t a)
{
    bf16r_t r;
    __asm__ volatile (XF16ALT_R(5, 0x2e, "%0", "%1", "f0") : "=f"(r) : "f"(a));   // 01011_10
    return r;
}

// Fused multiply-add family (R4, funct2 = fmt = 10, rm=101)
#define XF16ALT_R4(name, opcode)                                                 \
    static inline bf16r_t name(bf16r_t a, bf16r_t b, bf16r_t c)                  \
    {                                                                            \
        bf16r_t r;                                                               \
        __asm__ volatile (".insn r4 " #opcode ", 5, 2, %0, %1, %2, %3"           \
                          : "=f"(r) : "f"(a), "f"(b), "f"(c));                   \
        return r;                                                                \
    }

XF16ALT_R4(bf16_fmadd,  MADD)   //  a*b + c
XF16ALT_R4(bf16_fmsub,  MSUB)   //  a*b - c
XF16ALT_R4(bf16_fnmsub, NMSUB)  // -a*b + c
XF16ALT_R4(bf16_fnmadd, NMADD)  // -a*b - c

// Non-computational ops select bfloat16 with rm[2] = 1
#define XF16ALT_NONCOMP(name, funct3, funct7)                                    \
    static inline bf16r_t name(bf16r_t a, bf16r_t b)                             \
    {                                                                            \
        bf16r_t r;                                                               \
        __asm__ volatile (XF16ALT_R(funct3, funct7, "%0", "%1", "%2")            \
                          : "=f"(r) : "f"(a), "f"(b));                           \
        return r;                                                                \
    }

XF16ALT_NONCOMP(bf16_sgnj,  4, 0x12)    // 00100_10
XF16ALT_NONCOMP(bf16_sgnjn, 5, 0x12)
XF16ALT_NONCOMP(bf16_sgnjx, 6, 0x12)
XF16ALT_NONCOMP(bf16_min,   4, 0x16)    // 00101_10
XF16ALT_NONCOMP(bf16_max,   5, 0x16)

#define XF16ALT_CMP(name, funct3)                                                \
    static inline uint32_t name(bf16r_t a, bf16r_t b)                            \
    {                                                                            \
        uint32_t r;                                                              \
        __asm__ volatile (XF16ALT_R(funct3, 0x52, "%0", "%1", "%2")              \
                          : "=r"(r) : "f"(a), "f"(b));                           \
        return r;                                                                \
    }

XF16ALT_CMP(bf16_eq, 6)                 // 10100_10
XF16ALT_CMP(bf16_lt, 5)
XF16ALT_CMP(bf16_le, 4)

static inline uint32_t bf16_class(bf16r_t a)
{
    uint32_t r;
    __asm__ volatile (XF16ALT_R(5, 0x72, "%0", "%1", "x0") : "=r"(r) : "f"(a));   // 11100_10
    return r;
}

// Conversions. To bfloat16: fmt=10, rm=101. From bfloat16: rs2=110.
static inline bf16r_t bf16_from_f32(float a)        // fcvt.ah.s
{
    bf16r_t r;
    __asm__ volatile (XF16ALT_R(5, 0x22, "%0", "%1", "f0") : "=f"(r) : "f"(a));
    return r;
}

static inline float bf16_to_f32(bf16r_t a)          // fcvt.s.ah (exact)
{
    float r;
    __asm__ volatile (XF16ALT_R(7, 0x20, "%0", "%1", "f6") : "=f"(r) : "f"(a));
    return r;
}

static inline int32_t bf16_to_i32(bf16r_t a)        // fcvt.w.ah
{
    int32_t r;
    __asm__ volatile (XF16ALT_R(5, 0x62, "%0", "%1", "x0") : "=r"(r) : "f"(a));
    return r;
}

static inline uint32_t bf16_to_u32(bf16r_t a)       // fcvt.wu.ah
{
    uint32_t r;
    __asm__ volatile (XF16ALT_R(5, 0x62, "%0", "%1", "x1") : "=r"(r) : "f"(a));
    return r;
}

static inline bf16r_t bf16_from_i32(int32_t x)      // fcvt.ah.w
{
    bf16r_t r;
    __asm__ volatile (XF16ALT_R(5, 0x6a, "%0", "%1", "x0") : "=f"(r) : "r"(x));
    return r;
}

static inline bf16r_t bf16_from_u32(uint32_t x)     // fcvt.ah.wu
{
    bf16r_t r;
    __asm__ volatile (XF16ALT_R(5, 0x6a, "%0", "%1", "x1") : "=f"(r) : "r"(x));
    return r;
}

#endif // XF16ALT_H
