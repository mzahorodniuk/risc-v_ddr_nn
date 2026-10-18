// Description:
//   The autoencoder quantized with Brevitas and compiled by Apache TVM 0.16,
//   over whole rides in DDR3.
//
//   gen/<format>/ is written by ~/maintenance_prediction/scripts/export_tvm.py:
//   Brevitas QAT (bw8a8, bw4a8) -> QONNX -> ONNX QDQ -> Relay, made integer
//   by FakeQuantizationToInteger, C from the AOT executor with the weights
//   linked in and a static workspace. The Makefile builds one of them
//   (FORMAT=...). The model takes the 21 features as float and returns the 21
//   reconstructed ones.
//
//   Built with IO=int, gen/<format>-int/ is the same model
//   cut after its input quantize and before its output dequantize: the Q2.14
//   features are requantized with the fixed-point multipliers of
//   ae_tvm_io.h, and the score is summed in integers. No float per window.
//
//   The ride blob is ae_ride's (GDB loads it at RIDE_BASE). Each window goes
//   through the same integer extract_features() as ae_ride; the Q2.14 features
//   enter the network as feat / 2^14. The score is sum |recon - feat| in fp32,
//   printed in Q2.14 units like ae_ride's.
//
//   Not bit-exact: the result is the per-ride mean score and whether faulty
//   rides still score above healthy ones. export_tvm.py prints the same
//   per-ride means on the host (the TVM module built for LLVM).
//
//   The last lines are one BENCH line for sw/host/core_bench_collect.py and
//   the RESULT line.

#include "simplyv.h"
#include <stdint.h>

#include "../../ae_common/ae_kernel.h"
#include "tvmgen_default.h"
#ifdef AE_INT_IO
#include "ae_tvm_io.h"
#endif

#ifndef RIDE_BASE
#define RIDE_BASE 0x10100000u
#endif

#ifndef AE_CORE
#define AE_CORE "unknown"
#endif
#ifndef AE_FORMAT
#define AE_FORMAT "unknown"
#endif
#ifndef AE_CODE
#define AE_CODE "bram"
#endif

#define RIDE_MAGIC   0x45444952u    // 'RIDE'
#define RIDE_VERSION 1u
#define N_RIDES_MAX  20


typedef struct {
    uint32_t magic, version, hop, window, n_rides, n_windows, scores_offset, reserved;
} ride_header_t;

typedef struct {
    uint32_t sample_offset, n_samples, label, ride;
} ride_entry_t;

// cycles per instruction, x100, rounded
static uint32_t cpi100(uint64_t cyc, uint64_t ins)
{
    return ins ? (uint32_t)((cyc * 100 + ins / 2) / ins) : 0;
}

#ifdef AE_INT_IO
// x * mult * 2^shift / 2^31, rounded (TFLite's single-rounding
// MultiplyByQuantizedMultiplier)
static int32_t requant(int32_t x, int32_t mult, int shift)
{
    const int total = 31 - shift;
    return (int32_t)(((int64_t)x * mult + ((int64_t)1 << (total - 1))) >> total);
}

static ae_tvm_in_t  in_q[N_FEAT];
static ae_tvm_out_t out_q[N_FEAT];

// One window: Q2.14 features in, sum |recon - feat| in Q2.14 units out
static int run_window(uint32_t *score)
{
    for (int i = 0; i < N_FEAT; i++) {
        int32_t q = requant(feat[i], AE_TVM_IN_MULT, AE_TVM_IN_SHIFT) + AE_TVM_IN_ZERO;
        in_q[i] = (ae_tvm_in_t)(q < AE_TVM_IN_MIN ? AE_TVM_IN_MIN : (q > AE_TVM_IN_MAX ? AE_TVM_IN_MAX : q));
    }
    struct tvmgen_default_inputs  in  = { .feat_q = in_q };
    struct tvmgen_default_outputs out = { .output = out_q };
    int err = tvmgen_default_run(&in, &out);
    uint32_t s = 0;
    for (int i = 0; i < N_FEAT; i++) {
        int32_t d = requant(out_q[i] - AE_TVM_OUT_ZERO, AE_TVM_OUT_MULT, AE_TVM_OUT_SHIFT) - feat[i];
        s += (uint32_t)(d < 0 ? -d : d);
    }
    *score = s;
    return err;
}
#else
static float in_f[N_FEAT], out_f[N_FEAT];

// One window: Q2.14 features in, sum |recon - feat| in Q2.14 units out
static int run_window(uint32_t *score)
{
    struct tvmgen_default_inputs  in  = { .feat = in_f };
    struct tvmgen_default_outputs out = { .output = out_f };
    int err = tvmgen_default_run(&in, &out);
    float s = 0.0f;
    for (int i = 0; i < N_FEAT; i++)
        s += __builtin_fabsf(out_f[i] - in_f[i]);
    *score = (uint32_t)(s * (float)FEAT_SCALE + 0.5f);
    return err;
}
#endif

int main(void)
{
    simplyv_init();
    enable_perf_counters();

    const ride_header_t *hdr   = (const ride_header_t *)RIDE_BASE;
    const ride_entry_t  *rides = (const ride_entry_t *)(hdr + 1);

    printf("\n\r=== AE from TVM: %s, over whole rides in DDR3 ===\n\r", AE_FORMAT);
    if (hdr->magic != RIDE_MAGIC || hdr->version != RIDE_VERSION || hdr->window != N_SAMP
        || hdr->n_rides > N_RIDES_MAX) {
        printf("no ride blob at 0x%08x (magic 0x%08x, version %u, window %u)\n\r",
               RIDE_BASE, hdr->magic, hdr->version, hdr->window);
        printf("RESULT: FAIL\n\r");
        return SIMPLYV_ERROR;
    }

    const int16_t (*samples)[3] = (const int16_t (*)[3])(rides + hdr->n_rides);
    const uint32_t hop = hdr->hop;
    printf("blob 0x%08x: hop %u, %u rides, %u windows\n\r\n\r",
           RIDE_BASE, hop, hdr->n_rides, hdr->n_windows);
    printf("ride          windows   mean score   feat cyc    net cyc    net ins\n\r");

    uint32_t mean[N_RIDES_MAX];
    uint64_t feat_all = 0, net_all = 0, net_ins_all = 0;
    uint32_t w = 0;

    for (uint32_t r = 0; r < hdr->n_rides; r++) {
        const int16_t (*ride)[3] = samples + rides[r].sample_offset;
        const uint32_t n = rides[r].n_samples;
        uint64_t feat_ride = 0, net_ride = 0, net_ins_ride = 0, score_ride = 0;
        uint32_t nw = 0;

        for (uint32_t s = 0; s + N_SAMP <= n; s += hop) {
            BARRIER(); uint32_t t0 = rd_mcycle(); BARRIER();
            extract_features(ride + s);
            BARRIER(); uint32_t t1 = rd_mcycle(); BARRIER();

#ifndef AE_INT_IO
            for (int i = 0; i < N_FEAT; i++)
                in_f[i] = (float)feat[i] * (1.0f / (float)FEAT_SCALE);   // exact
#endif

            BARRIER(); uint32_t t2 = rd_mcycle(); uint32_t i2 = rd_minstret(); BARRIER();
            uint32_t sc;
            int err = run_window(&sc);
            BARRIER(); uint32_t t3 = rd_mcycle(); uint32_t i3 = rd_minstret(); BARRIER();

            if (err) {
                printf("TVM run failed (%d)\n\r", err);
                printf("RESULT: FAIL\n\r");
                return SIMPLYV_ERROR;
            }

            feat_ride  += t1 - t0;
            net_ride   += t3 - t2;
            net_ins_ride += i3 - i2;
            score_ride += sc;
            nw++;
            w++;
        }

        feat_all += feat_ride;
        net_all  += net_ride;
        net_ins_all += net_ins_ride;
        mean[r] = nw ? (uint32_t)(score_ride / nw) : 0;
        if (nw)
            printf("%s %2u   %6u   %10u  %9u  %9u  %9u\n\r",
                   rides[r].label ? "faulty " : "healthy", rides[r].ride, nw,
                   mean[r], (uint32_t)(feat_ride / nw), (uint32_t)(net_ride / nw),
                   (uint32_t)(net_ins_ride / nw));
    }

    uint32_t hmax = 0, fmin = 0xffffffffu;
    for (uint32_t r = 0; r < hdr->n_rides; r++) {
        if (rides[r].label) { if (mean[r] < fmin) fmin = mean[r]; }
        else                { if (mean[r] > hmax) hmax = mean[r]; }
    }
    int sep = fmin > hmax;

    printf("\n\r--- %s: %u windows, hop %u ---\n\r", AE_FORMAT, w, hop);
    uint32_t feat_cyc = w ? (uint32_t)(feat_all / w) : 0;
    uint32_t net_cyc  = w ? (uint32_t)(net_all / w) : 0;
    uint32_t net_ins  = w ? (uint32_t)(net_ins_all / w) : 0;
    uint32_t cpi      = cpi100(net_all, net_ins_all);
    printf("feature extraction : %u cycles\n\r", feat_cyc);
    printf("network + score    : %u cycles, %u instructions, CPI %u.%02u\n\r",
           net_cyc, net_ins, cpi / 100, cpi % 100);
    printf("healthy max %u, faulty min %u, margin %d -> %s\n\r", hmax, fmin,
           (int32_t)(fmin - hmax), sep ? "separates" : "DOES NOT SEPARATE");

    int ok = sep && (w == hdr->n_windows);
    printf("\n\rBENCH core=%s export=%s format=%s code=%s windows=%u feat_cyc=%u net_cyc=%u"
           " net_ins=%u hmax=%u fmin=%u margin=%d pass=%d\n\r",
           AE_CORE, "tvm", AE_FORMAT, AE_CODE, w, feat_cyc, net_cyc, net_ins, hmax, fmin,
           (int32_t)(fmin - hmax), ok);
    printf("%s\n\r", ok ? "RESULT: PASS" : "RESULT: FAIL");
    return ok ? SIMPLYV_OK : SIMPLYV_ERROR;
}
