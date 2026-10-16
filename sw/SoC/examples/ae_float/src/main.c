// Description:
//   The autoencoder of ae_common/weights_f32.h over whole rides in DDR, in
//   four number formats on the CV32E40P FPU:
//     fp32   fp32 storage, fp32 fused MAC
//     fp16   fp16 storage, fp16 fused MAC (Xf16, as _Float16)
//     bf16   bf16 storage, bf16 fused MAC (Xf16alt, through xf16alt.h)
//     bf16a  bf16 storage, fp32 fused MAC, rounded to bf16 per layer
//
//   The ride blob is ae_ride's (GDB loads it at RIDE_BASE). Each window goes
//   through the same integer extract_features() as ae_ride; its features
//   enter the network as feat / 2^14. The score is sum |recon - feat| in fp32
//   for every format. sw/host/ae_float_ref.c computes the same thing on the
//   host and its output (GDB loads it at REF_BASE) holds the expected score
//   bits of every window and format, so every score is checked bit-exactly.
//
//   The fp16 and bf16 weights are converted from fp32 on the board at
//   start-up (fcvt.h.s / fcvt.ah.s, round to nearest even). Per format the
//   cycles and instructions of network + score are counted per window, next
//   to the shared feature extraction.

#include "simplyv.h"
#include <stdint.h>

#include "../../ae_common/ae_kernel.h"
#include "../../ae_common/weights_f32.h"
#include "xf16alt.h"

#define RIDE_MAGIC   0x45444952u    // 'RIDE'
#define RIDE_VERSION 1u
#define REF_MAGIC    0x52464541u    // 'AEFR'
#define REF_VERSION  1u
#define MAX_REPORTED_MISMATCHES 8

#define N_VAR 4
static const char *const var_name[N_VAR] = { "fp32", "fp16", "bf16", "bf16a" };

typedef _Float16 f16;

typedef struct {
    uint32_t magic, version, hop, window, n_rides, n_windows, scores_offset, reserved;
} ride_header_t;

typedef struct {
    uint32_t sample_offset, n_samples, label, ride;
} ride_entry_t;

typedef struct {
    uint32_t magic, version, n_windows, n_var;
} ref_header_t;

// cycles per instruction, x100, rounded
static uint32_t cpi100(uint64_t cyc, uint64_t ins)
{
    return ins ? (uint32_t)((cyc * 100 + ins / 2) / ins) : 0;
}

////////////////////////////////
// Network in each format     //
////////////////////////////////

#define MAX_W   32
#define N_WTS   (AE_L0_IN * AE_L0_OUT + AE_L1_IN * AE_L1_OUT + AE_L2_IN * AE_L2_OUT + AE_L3_IN * AE_L3_OUT)
#define N_BIAS  (AE_L0_OUT + AE_L1_OUT + AE_L2_OUT + AE_L3_OUT)

static const float *const W[AE_N_LAYERS] = { ae_w0, ae_w1, ae_w2, ae_w3 };
static const float *const B[AE_N_LAYERS] = { ae_b0, ae_b1, ae_b2, ae_b3 };
static const int N_IN[AE_N_LAYERS]  = { AE_L0_IN,  AE_L1_IN,  AE_L2_IN,  AE_L3_IN };
static const int N_OUT[AE_N_LAYERS] = { AE_L0_OUT, AE_L1_OUT, AE_L2_OUT, AE_L3_OUT };
static const int RELU[AE_N_LAYERS]  = { AE_L0_RELU, AE_L1_RELU, AE_L2_RELU, AE_L3_RELU };

// fp16 / bf16 copies of the network, filled by convert_network()
static f16      w16[N_WTS], b16[N_BIAS];
static uint16_t wbf[N_WTS], bbf[N_BIAS];
static uint32_t woff[AE_N_LAYERS], boff[AE_N_LAYERS];

static float featf[N_FEAT];

static void convert_network(void)
{
    uint32_t wo = 0, bo = 0;
    for (int l = 0; l < AE_N_LAYERS; l++) {
        woff[l] = wo;
        boff[l] = bo;
        for (int k = 0; k < N_IN[l] * N_OUT[l]; k++, wo++) {
            w16[wo] = (f16)W[l][k];
            bf16_store(&wbf[wo], bf16_from_f32(W[l][k]));
        }
        for (int k = 0; k < N_OUT[l]; k++, bo++) {
            b16[bo] = (f16)B[l][k];
            bf16_store(&bbf[bo], bf16_from_f32(B[l][k]));
        }
    }
}

static float score_of(const float *recon)
{
    float s = 0.0f;
    for (int i = 0; i < N_FEAT; i++)
        s += __builtin_fabsf(recon[i] - featf[i]);
    return s;
}

static __attribute__((noinline)) float net_fp32(void)
{
    float a[MAX_W], b[MAX_W];
    float *x = a, *y = b;
    for (int i = 0; i < N_FEAT; i++)
        x[i] = featf[i];
    for (int l = 0; l < AE_N_LAYERS; l++) {
        for (int o = 0; o < N_OUT[l]; o++) {
            const float *wr = W[l] + o * N_IN[l];
            float acc = B[l][o];
            for (int i = 0; i < N_IN[l]; i++)
                acc = __builtin_fmaf(wr[i], x[i], acc);
            if (RELU[l] && acc < 0.0f)
                acc = 0.0f;
            y[o] = acc;
        }
        float *t = x; x = y; y = t;
    }
    return score_of(x);
}

static __attribute__((noinline)) float net_fp16(void)
{
    f16 a[MAX_W], b[MAX_W];
    f16 *x = a, *y = b;
    for (int i = 0; i < N_FEAT; i++)
        x[i] = (f16)featf[i];
    for (int l = 0; l < AE_N_LAYERS; l++) {
        const f16 *w = w16 + woff[l], *bb = b16 + boff[l];
        for (int o = 0; o < N_OUT[l]; o++) {
            const f16 *wr = w + o * N_IN[l];
            f16 acc = bb[o];
            for (int i = 0; i < N_IN[l]; i++)
                acc = __builtin_fmaf16(wr[i], x[i], acc);
            if (RELU[l] && acc < (f16)0.0f)
                acc = (f16)0.0f;
            y[o] = acc;
        }
        f16 *t = x; x = y; y = t;
    }
    float recon[N_FEAT];
    for (int i = 0; i < N_FEAT; i++)
        recon[i] = (float)x[i];
    return score_of(recon);
}

static __attribute__((noinline)) float net_bf16(void)
{
    uint16_t a[MAX_W], b[MAX_W];
    uint16_t *x = a, *y = b;
    const bf16r_t zero = bf16_from_bits(0);
    for (int i = 0; i < N_FEAT; i++)
        bf16_store(&x[i], bf16_from_f32(featf[i]));
    for (int l = 0; l < AE_N_LAYERS; l++) {
        const uint16_t *w = wbf + woff[l], *bb = bbf + boff[l];
        for (int o = 0; o < N_OUT[l]; o++) {
            const uint16_t *wr = w + o * N_IN[l];
            bf16r_t acc = bf16_load(&bb[o]);
            for (int i = 0; i < N_IN[l]; i++)
                acc = bf16_fmadd(bf16_load(&wr[i]), bf16_load(&x[i]), acc);
            if (RELU[l] && bf16_lt(acc, zero))
                acc = zero;
            bf16_store(&y[o], acc);
        }
        uint16_t *t = x; x = y; y = t;
    }
    float recon[N_FEAT];
    for (int i = 0; i < N_FEAT; i++)
        recon[i] = bf16_to_f32(bf16_load(&x[i]));
    return score_of(recon);
}

static __attribute__((noinline)) float net_bf16a(void)
{
    uint16_t a[MAX_W], b[MAX_W];
    uint16_t *x = a, *y = b;
    for (int i = 0; i < N_FEAT; i++)
        bf16_store(&x[i], bf16_from_f32(featf[i]));
    for (int l = 0; l < AE_N_LAYERS; l++) {
        const uint16_t *w = wbf + woff[l], *bb = bbf + boff[l];
        for (int o = 0; o < N_OUT[l]; o++) {
            const uint16_t *wr = w + o * N_IN[l];
            float acc = bf16_to_f32(bf16_load(&bb[o]));
            for (int i = 0; i < N_IN[l]; i++)
                acc = __builtin_fmaf(bf16_to_f32(bf16_load(&wr[i])),
                                     bf16_to_f32(bf16_load(&x[i])), acc);
            if (RELU[l] && acc < 0.0f)
                acc = 0.0f;
            bf16_store(&y[o], bf16_from_f32(acc));
        }
        uint16_t *t = x; x = y; y = t;
    }
    float recon[N_FEAT];
    for (int i = 0; i < N_FEAT; i++)
        recon[i] = bf16_to_f32(bf16_load(&x[i]));
    return score_of(recon);
}

static float (*const net[N_VAR])(void) = { net_fp32, net_fp16, net_bf16, net_bf16a };

////////////////////////////////
// Main                       //
////////////////////////////////

static uint32_t f2u(float f)
{
    union { float f; uint32_t u; } c = { .f = f };
    return c.u;
}

int main(void)
{
    simplyv_init();
    enable_perf_counters();
    __asm__ volatile ("csrw frm, x0");      // round to nearest even

    const ride_header_t *hdr   = (const ride_header_t *)RIDE_BASE;
    const ride_entry_t  *rides = (const ride_entry_t *)(hdr + 1);
    const ref_header_t  *ref   = (const ref_header_t *)REF_BASE;
    const uint32_t      *exp_s = (const uint32_t *)(ref + 1);

    printf("\n\r=== AE in fp32 / fp16 / bf16 over whole rides in DDR ===\n\r");
    if (hdr->magic != RIDE_MAGIC || hdr->version != RIDE_VERSION || hdr->window != N_SAMP) {
        printf("no ride blob at 0x%08x\n\rRESULT: FAIL\n\r", RIDE_BASE);
        return SIMPLYV_ERROR;
    }
    if (ref->magic != REF_MAGIC || ref->version != REF_VERSION ||
        ref->n_windows != hdr->n_windows || ref->n_var != N_VAR) {
        printf("no matching reference at 0x%08x\n\rRESULT: FAIL\n\r", REF_BASE);
        return SIMPLYV_ERROR;
    }

    const int16_t (*samples)[3] = (const int16_t (*)[3])(rides + hdr->n_rides);
    const uint32_t hop = hdr->hop;
    printf("blob 0x%08x: hop %u, %u rides, %u windows; reference at 0x%08x\n\r",
           RIDE_BASE, hop, hdr->n_rides, hdr->n_windows, REF_BASE);

    convert_network();

    // .bss is not zeroed by the startup code: initialise explicitly
    uint64_t cyc[N_VAR], ins[N_VAR], feat_cyc = 0, feat_ins = 0;
    uint32_t bad[N_VAR];
    for (int v = 0; v < N_VAR; v++)
        cyc[v] = ins[v] = bad[v] = 0;

    uint32_t w = 0;
    for (uint32_t r = 0; r < hdr->n_rides; r++) {
        const int16_t (*ride)[3] = samples + rides[r].sample_offset;
        for (uint32_t s = 0; s + N_SAMP <= rides[r].n_samples; s += hop, w++) {
            BARRIER(); uint32_t t0 = rd_mcycle(); uint32_t i0 = rd_minstret(); BARRIER();
            extract_features(ride + s);
            for (int i = 0; i < N_FEAT; i++)
                featf[i] = (float)feat[i] * (1.0f / FEAT_SCALE);
            BARRIER(); uint32_t t1 = rd_mcycle(); uint32_t i1 = rd_minstret(); BARRIER();
            feat_cyc += t1 - t0;
            feat_ins += i1 - i0;

            for (int v = 0; v < N_VAR; v++) {
                BARRIER(); uint32_t c0 = rd_mcycle(); uint32_t n0 = rd_minstret(); BARRIER();
                float score = net[v]();
                BARRIER(); uint32_t c1 = rd_mcycle(); uint32_t n1 = rd_minstret(); BARRIER();
                cyc[v] += c1 - c0;
                ins[v] += n1 - n0;
                uint32_t got = f2u(score), want = exp_s[w * N_VAR + v];
                if (got != want && bad[v]++ < MAX_REPORTED_MISMATCHES)
                    printf("  MISMATCH %s window %u (ride %u, start %u): %08x, expected %08x\n\r",
                           var_name[v], w, r, s, got, want);
            }
        }
    }

    printf("\n\r--- %u windows, hop %u ---\n\r", w, hop);
    printf("features (int) + conversion : %u cycles, %u instructions per window\n\r\n\r",
           (uint32_t)(feat_cyc / w), (uint32_t)(feat_ins / w));
    printf("format  network+score cyc   instructions     CPI   scores matching\n\r");
    int ok = w == hdr->n_windows;
    for (int v = 0; v < N_VAR; v++) {
        uint32_t c = cpi100(cyc[v], ins[v]);
        printf("%-6s  %17u   %12u  %3u.%02u   %u / %u\n\r", var_name[v],
               (uint32_t)(cyc[v] / w), (uint32_t)(ins[v] / w), c / 100, c % 100,
               w - bad[v], hdr->n_windows);
        ok = ok && bad[v] == 0;
    }

    printf("\n\r%s\n\r", ok ? "RESULT: PASS (bit-exact)" : "RESULT: FAIL");
    return ok ? SIMPLYV_OK : SIMPLYV_ERROR;
}
