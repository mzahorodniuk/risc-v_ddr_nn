// Description:
//   The integer autoencoder over whole rides held in DDR3, at any hop.
//
//   sw/host/ae_ride_export.py packs all 20 rides of the dataset (FHI 1-10
//   healthy, FHI-BREAK 1-10 faulty) as Q2.14 int16 samples, plus the expected
//   score of every window from the Python reference. GDB loads that blob into
//   DDR3 at RIDE_BASE (see Makefile, target `run`). This program then walks
//   every window of every ride directly in DDR -- a ride is one contiguous
//   int16[n][3] array, so a window is just a pointer into it, no copy -- and
//   checks every score bit-exactly.
//
//   The hop is read from the blob, so the same ELF runs hop 104 (the Nexys
//   ae_stream configuration, 2,166 windows) or hop 10 (22,446 windows).
//   Windows follow the reference's get_window_slices_from_sample(): they start
//   at 0, hop, 2*hop, ... and never cross the end of a ride.
//
//   The network is linked into DDR3 as well (../ae_common/ae_ddr.ld) unless
//   built with WEIGHTS=bram, so by default all data comes from DDR: through the
//   System Cache or not, depending on the bitstream. The ride (1.4 MB) is ~45x the 32 KiB cache, so unlike ae_opt_ddr
//   this also measures misses. Cycles are counted per window around
//   extract_features() + infer(), as in ae_opt.
//
//   minstret is read next to mcycle at each of the three points, so each stage
//   also reports instructions retired and CPI (cycles per instruction). Each
//   counter read adds one instruction to the other counter's interval.

#include "simplyv.h"
#include <stdint.h>

#include "../../ae_common/ae_kernel.h"

#ifndef RIDE_BASE
#define RIDE_BASE 0x10100000u
#endif

#define RIDE_MAGIC   0x45444952u    // 'RIDE'
#define RIDE_VERSION 1u
#define MAX_REPORTED_MISMATCHES 8

// cycles per instruction, x100, rounded
static uint32_t cpi100(uint64_t cyc, uint64_t ins)
{
    return ins ? (uint32_t)((cyc * 100 + ins / 2) / ins) : 0;
}

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t hop;
    uint32_t window;
    uint32_t n_rides;
    uint32_t n_windows;
    uint32_t scores_offset;
    uint32_t reserved;
} ride_header_t;

typedef struct {
    uint32_t sample_offset;
    uint32_t n_samples;
    uint32_t label;         // 0 healthy, 1 faulty
    uint32_t ride;
} ride_entry_t;

int main(void)
{
    simplyv_init();
    enable_perf_counters();

    const ride_header_t *hdr   = (const ride_header_t *)RIDE_BASE;
    const ride_entry_t  *rides = (const ride_entry_t *)(hdr + 1);

    printf("\n\r=== AE over whole rides in DDR3 ===\n\r");
    if (hdr->magic != RIDE_MAGIC || hdr->version != RIDE_VERSION || hdr->window != N_SAMP) {
        printf("no ride blob at 0x%08x (magic 0x%08x, version %u, window %u)\n\r",
               RIDE_BASE, hdr->magic, hdr->version, hdr->window);
        printf("RESULT: FAIL\n\r");
        return SIMPLYV_ERROR;
    }

    const int16_t (*samples)[3] = (const int16_t (*)[3])(rides + hdr->n_rides);
    const int32_t *expected     = (const int32_t *)(RIDE_BASE + hdr->scores_offset);
    const uint32_t hop          = hdr->hop;

    printf("blob 0x%08x: hop %u, %u rides, %u windows\n\r",
           RIDE_BASE, hop, hdr->n_rides, hdr->n_windows);
#ifdef AE_WEIGHTS_IN_DDR
    printf("network in DDR3 at 0x%08x\n\r\n\r", (uint32_t)ae_qw0);
#else
    printf("network in BRAM at 0x%08x\n\r\n\r", (uint32_t)ae_qw0);
#endif
    printf("ride            windows  mean score   feat cyc   inf cyc  feat ins   inf ins  feat CPI  inf CPI\n\r");

    uint32_t w = 0, bad = 0;
    uint64_t feat_all = 0, inf_all = 0;
    uint64_t feat_ins_all = 0, inf_ins_all = 0;
    uint32_t tmin = 0xffffffffu, tmax = 0, first = 0;

    for (uint32_t r = 0; r < hdr->n_rides; r++) {
        const int16_t (*ride)[3] = samples + rides[r].sample_offset;
        const uint32_t n = rides[r].n_samples;
        uint64_t feat_ride = 0, inf_ride = 0;
        uint64_t feat_ins_ride = 0, inf_ins_ride = 0;
        int64_t score_ride = 0;
        uint32_t nw = 0;

        for (uint32_t s = 0; s + N_SAMP <= n; s += hop) {
            BARRIER(); uint32_t t0 = rd_mcycle(); uint32_t i0 = rd_minstret(); BARRIER();
            extract_features(ride + s);
            BARRIER(); uint32_t t1 = rd_mcycle(); uint32_t i1 = rd_minstret(); BARRIER();
            infer();
            BARRIER(); uint32_t t2 = rd_mcycle(); uint32_t i2 = rd_minstret(); BARRIER();

            int32_t score = ae_score();
            if (score != expected[w]) {
                if (bad < MAX_REPORTED_MISMATCHES)
                    printf("  MISMATCH window %u (ride %u, start %u): score %d, expected %d\n\r",
                           w, r, s, score, expected[w]);
                bad++;
            }

            uint32_t t = t2 - t0;
            if (w == 0) first = t;
            if (t < tmin) tmin = t;
            if (t > tmax) tmax = t;
            feat_ride  += t1 - t0;
            inf_ride   += t2 - t1;
            feat_ins_ride += i1 - i0;
            inf_ins_ride  += i2 - i1;
            score_ride += score;
            nw++;
            w++;
        }

        feat_all += feat_ride;
        inf_all  += inf_ride;
        feat_ins_all += feat_ins_ride;
        inf_ins_all  += inf_ins_ride;
        if (nw) {
            uint32_t fc = cpi100(feat_ride, feat_ins_ride);
            uint32_t ic = cpi100(inf_ride, inf_ins_ride);
            printf("%s %2u   %6u   %9u  %9u %9u %9u %9u  %5u.%02u  %4u.%02u\n\r",
                   rides[r].label ? "faulty " : "healthy", rides[r].ride, nw,
                   (uint32_t)(score_ride / nw), (uint32_t)(feat_ride / nw),
                   (uint32_t)(inf_ride / nw), (uint32_t)(feat_ins_ride / nw),
                   (uint32_t)(inf_ins_ride / nw), fc / 100, fc % 100, ic / 100, ic % 100);
        }
    }

    uint32_t fa = w ? (uint32_t)(feat_all / w) : 0;
    uint32_t ia = w ? (uint32_t)(inf_all / w) : 0;
    uint32_t fi = w ? (uint32_t)(feat_ins_all / w) : 0;
    uint32_t ii = w ? (uint32_t)(inf_ins_all / w) : 0;
    uint32_t fc = cpi100(feat_all, feat_ins_all);
    uint32_t ic = cpi100(inf_all, inf_ins_all);
    uint32_t tc = cpi100(feat_all + inf_all, feat_ins_all + inf_ins_all);

    printf("\n\r--- %u windows, hop %u ---\n\r", w, hop);
    printf("feature extraction : %u cycles\n\r", fa);
    printf("inference          : %u cycles\n\r", ia);
    printf("total per window   : %u cycles (min %u, max %u, first %u)\n\r",
           fa + ia, tmin, tmax, first);
    printf("instructions       : %u feature + %u inference = %u per window\n\r",
           fi, ii, fi + ii);
    printf("CPI                : feature %u.%02u, inference %u.%02u, total %u.%02u\n\r",
           fc / 100, fc % 100, ic / 100, ic % 100, tc / 100, tc % 100);
    printf("scores matching    : %u / %u\n\r", w - bad, hdr->n_windows);

    int ok = (bad == 0) && (w == hdr->n_windows);
    printf("\n\r%s\n\r", ok ? "RESULT: PASS (bit-exact)" : "RESULT: FAIL");
    return ok ? SIMPLYV_OK : SIMPLYV_ERROR;
}
