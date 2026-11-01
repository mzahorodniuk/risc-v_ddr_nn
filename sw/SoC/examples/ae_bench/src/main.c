// Description:
//   Cycle counts of one model of ae_model.h (MODEL, IO, WEIGHTS:
//   ../../ae_common/ae_model.mk) on the 8 golden windows of golden.h, in BRAM.
//
//   1. extract_features() of every window must equal the reference's
//      (ae_golden_feat): the input of every model.
//   2. Pass 1 runs the network once per window: the first window finds the
//      caches cold (with WEIGHTS=ddr, the constants come from DDR).
//   3. REPS more passes give the warm cost; every pass must give the same
//      scores as pass 1.
//
//   Prints one line per window and the BENCH8 summary line, then RESULT.

#include "simplyv.h"
#include <stdint.h>

#include "ae_model.h"

#define REPS 8

static uint32_t score1[AE_GOLDEN_N];
static uint8_t  feat_ok[AE_GOLDEN_N];

// cycles per instruction, x100, rounded
static uint32_t cpi100(uint64_t cyc, uint64_t ins)
{
    return ins ? (uint32_t)((cyc * 100 + ins / 2) / ins) : 0;
}

int main(void)
{
    simplyv_init();
    enable_perf_counters();

    printf("\n\r=== AE bench %s %s, weights in %s, %d golden windows ===\n\r",
           AE_EXPORT, AE_FORMAT, AE_WEIGHTS, AE_GOLDEN_N);

    uint32_t bad_feat = 0, bad_score = 0, err = 0;
    uint64_t feat_all = 0, warm_all = 0, warm_ins_all = 0;
    uint32_t cold_first = 0;
    uint32_t cold[AE_GOLDEN_N], warm[AE_GOLDEN_N], ins[AE_GOLDEN_N];

    for (int pass = 0; pass <= REPS; pass++) {
        for (int g = 0; g < AE_GOLDEN_N; g++) {
            BARRIER(); uint32_t t0 = rd_mcycle(); BARRIER();
            extract_features(ae_golden_raw[g]);
            BARRIER(); uint32_t t1 = rd_mcycle(); BARRIER();

            if (pass == 0) {
                feat_ok[g] = 1;
                for (int i = 0; i < N_FEAT; i++)
                    if (feat[i] != ae_golden_feat[g][i]) feat_ok[g] = 0;
                bad_feat += !feat_ok[g];
            }

            ae_model_prepare();

            BARRIER(); uint32_t t2 = rd_mcycle(); uint32_t i2 = rd_minstret(); BARRIER();
            uint32_t sc;
            err |= ae_model_window(&sc) != 0;
            BARRIER(); uint32_t t3 = rd_mcycle(); uint32_t i3 = rd_minstret(); BARRIER();

            if (pass == 0) {
                score1[g] = sc;
                cold[g] = t3 - t2;
                warm[g] = 0;
                if (g == 0) cold_first = t3 - t2;
            } else {
                if (sc != score1[g]) bad_score++;
                warm[g]      += t3 - t2;
                warm_all     += t3 - t2;
                warm_ins_all += i3 - i2;
                ins[g] = i3 - i2;
                feat_all += t1 - t0;
            }
        }
    }

    printf("win   score   feat match   net cold   net warm   net ins\n\r");
    for (int g = 0; g < AE_GOLDEN_N; g++)
        printf("%3d  %6u   %-10s  %9u  %9u  %8u\n\r", g, score1[g], feat_ok[g] ? "yes" : "NO",
               cold[g], warm[g] / REPS, ins[g]);

    const uint32_t n = AE_GOLDEN_N * REPS;
    uint32_t feat_cyc = (uint32_t)(feat_all / n);
    uint32_t net_cyc  = (uint32_t)(warm_all / n);
    uint32_t net_ins  = (uint32_t)(warm_ins_all / n);
    uint32_t cpi      = cpi100(warm_all, warm_ins_all);
    printf("\n\rfeature extraction : %u cycles (features %s the reference's)\n\r",
           feat_cyc, bad_feat ? "DIFFER from" : "equal");
    printf("network + score    : %u cycles warm, %u cold (window 0, pass 1)\n\r", net_cyc, cold_first);
    printf("                     %u instructions, CPI %u.%02u\n\r", net_ins, cpi / 100, cpi % 100);
    if (bad_score) printf("scores changed between passes: %u\n\r", bad_score);
    if (err)       printf("model run failed\n\r");

    int ok = !bad_feat && !bad_score && !err;
    printf("\n\rBENCH8 core=%s export=%s format=%s code=%s feat_cyc=%u net_cyc=%u net_cold_cyc=%u"
           " net_ins=%u pass=%d\n\r",
           AE_CORE, AE_EXPORT, AE_FORMAT, AE_WEIGHTS, feat_cyc, net_cyc, cold_first, net_ins, ok);
    printf("%s\n\r", ok ? "RESULT: PASS" : "RESULT: FAIL");
    return ok ? SIMPLYV_OK : SIMPLYV_ERROR;
}
