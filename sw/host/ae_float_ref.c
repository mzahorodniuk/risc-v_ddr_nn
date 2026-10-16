// Description:
//   Host reference for sw/SoC/examples/ae_float: the autoencoder of
//   ae_common/weights_f32.h over every window of a ride blob (ae_ride's
//   format), in four number formats, bit-exact with what the CV32E40P FPU
//   computes:
//     0 fp32   fp32 storage, fp32 fused MAC
//     1 fp16   fp16 storage, fp16 fused MAC (Xf16)
//     2 bf16   bf16 storage, bf16 fused MAC (Xf16alt)
//     3 bf16a  bf16 storage, fp32 fused MAC, rounded to bf16 per layer
//   Features come from the same integer extract_features() as the device
//   (ae_common/ae_kernel.h) and enter the network as feat / 2^14. The score
//   is sum |recon - feat| in fp32 for every format.
//
//   fp32 uses the host's fmaf() and float arithmetic (SSE, IEEE single).
//   fp16/bf16 have no host type here, so each operation is computed in double
//   with round-to-odd (hardware FMA under FE_TOWARDZERO, sticky bit from
//   FE_INEXACT) and then rounded once to the target format with ties-to-even.
//   With 53 >= p + 2 bits, round-to-odd followed by that rounding equals a
//   single correct rounding of the exact result.
//
//   Writes the expected score bits for the device and prints an accuracy
//   comparison of the formats (vs fp32, vs the int i12 path, ROC AUC with
//   faulty rides as positives, decision flips at the best fp32 threshold).
//
//   Build and run (see ae_float/Makefile, target ref):
//     gcc -O2 -mfma -frounding-math -ffp-contract=off
//         -I../SoC/examples/ae_common ae_float_ref.c -o ae_float_ref -lm
//     ./ae_float_ref ride_hop104.bin ae_float_ref_hop104.bin

#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ae_kernel.h"
#include "weights_f32.h"

#pragma STDC FENV_ACCESS ON

#define N_VAR 4
static const char *const var_name[N_VAR] = { "fp32", "fp16", "bf16", "bf16a" };

#define REF_MAGIC   0x52464541u     // 'AEFR'
#define REF_VERSION 1u

/////////////////////////////////
// Narrow formats on doubles   //
/////////////////////////////////

typedef struct { int mbits, emin; double maxv; } fmt_t;
static const fmt_t F16  = { 10, -14,  65504.0 };
static const fmt_t BF16 = {  7, -126, 0x1.fep127 };

// Round x to the format, ties to even, with subnormals and overflow to inf
static double rnd(const fmt_t *f, double x)
{
    if (x == 0.0 || isnan(x) || isinf(x))
        return x;
    int e;
    frexp(x, &e);                       // |x| in [2^(e-1), 2^e)
    int eq = e - 1 < f->emin ? f->emin : e - 1;
    double q = ldexp(1.0, eq - f->mbits);
    double r = nearbyint(x / q) * q;    // x / q is exact: q is a power of 2
    if (fabs(r) > f->maxv)
        r = copysign(INFINITY, x);
    return r;
}

// a * b + c in double, rounded to odd
static double fma_odd(double a, double b, double c)
{
    volatile double va = a, vb = b, vc = c, vr;
    fesetround(FE_TOWARDZERO);
    feclearexcept(FE_INEXACT);
    vr = fma(va, vb, vc);
    int inexact = fetestexcept(FE_INEXACT);
    fesetround(FE_TONEAREST);
    double r = vr;
    if (inexact) {
        uint64_t u;
        memcpy(&u, &r, sizeof u);
        u |= 1;
        memcpy(&r, &u, sizeof u);
    }
    return r;
}

static double fma_fmt(const fmt_t *f, double a, double b, double c)
{
    return rnd(f, fma_odd(a, b, c));
}

/////////////////////////////////
// Network                     //
/////////////////////////////////

static const float *const W[AE_N_LAYERS] = { ae_w0, ae_w1, ae_w2, ae_w3 };
static const float *const B[AE_N_LAYERS] = { ae_b0, ae_b1, ae_b2, ae_b3 };
static const int N_IN[AE_N_LAYERS]  = { AE_L0_IN,  AE_L1_IN,  AE_L2_IN,  AE_L3_IN };
static const int N_OUT[AE_N_LAYERS] = { AE_L0_OUT, AE_L1_OUT, AE_L2_OUT, AE_L3_OUT };
static const int RELU[AE_N_LAYERS]  = { AE_L0_RELU, AE_L1_RELU, AE_L2_RELU, AE_L3_RELU };

#define MAX_W 32

static float score_of(const float *recon, const float *featf)
{
    float s = 0.0f;
    for (int i = 0; i < N_FEAT; i++)
        s += fabsf(recon[i] - featf[i]);
    return s;
}

static float run_fp32(const float *featf)
{
    float x[MAX_W], y[MAX_W];
    memcpy(x, featf, sizeof(float) * N_FEAT);
    for (int l = 0; l < AE_N_LAYERS; l++) {
        for (int o = 0; o < N_OUT[l]; o++) {
            const float *wr = W[l] + o * N_IN[l];
            float acc = B[l][o];
            for (int i = 0; i < N_IN[l]; i++)
                acc = fmaf(wr[i], x[i], acc);
            if (RELU[l] && acc < 0.0f)
                acc = 0.0f;
            y[o] = acc;
        }
        memcpy(x, y, sizeof(float) * N_OUT[l]);
    }
    return score_of(x, featf);
}

// fp16 or bf16 end to end
static float run_narrow(const fmt_t *f, const float *featf)
{
    double x[MAX_W], y[MAX_W];
    for (int i = 0; i < N_FEAT; i++)
        x[i] = rnd(f, featf[i]);
    for (int l = 0; l < AE_N_LAYERS; l++) {
        for (int o = 0; o < N_OUT[l]; o++) {
            const float *wr = W[l] + o * N_IN[l];
            double acc = rnd(f, B[l][o]);
            for (int i = 0; i < N_IN[l]; i++)
                acc = fma_fmt(f, rnd(f, wr[i]), x[i], acc);
            if (RELU[l] && acc < 0.0)
                acc = 0.0;
            y[o] = acc;
        }
        memcpy(x, y, sizeof(double) * N_OUT[l]);
    }
    float recon[N_FEAT];
    for (int i = 0; i < N_FEAT; i++)
        recon[i] = (float)x[i];         // exact
    return score_of(recon, featf);
}

// bf16 storage, fp32 accumulation
static float run_bf16a(const float *featf)
{
    float x[MAX_W], y[MAX_W];
    for (int i = 0; i < N_FEAT; i++)
        x[i] = (float)rnd(&BF16, featf[i]);
    for (int l = 0; l < AE_N_LAYERS; l++) {
        for (int o = 0; o < N_OUT[l]; o++) {
            const float *wr = W[l] + o * N_IN[l];
            float acc = (float)rnd(&BF16, B[l][o]);
            for (int i = 0; i < N_IN[l]; i++)
                acc = fmaf((float)rnd(&BF16, wr[i]), x[i], acc);
            if (RELU[l] && acc < 0.0f)
                acc = 0.0f;
            y[o] = (float)rnd(&BF16, acc);
        }
        memcpy(x, y, sizeof(float) * N_OUT[l]);
    }
    return score_of(x, featf);
}

/////////////////////////////////
// Ride blob (ae_ride format)  //
/////////////////////////////////

typedef struct {
    uint32_t magic, version, hop, window, n_rides, n_windows, scores_offset, reserved;
} ride_header_t;

typedef struct {
    uint32_t sample_offset, n_samples, label, ride;
} ride_entry_t;

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) { perror(path); exit(1); }
    fseek(fp, 0, SEEK_END);
    *len = (size_t)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *buf = malloc(*len);
    if (!buf || fread(buf, 1, *len, fp) != *len) { perror(path); exit(1); }
    fclose(fp);
    return buf;
}

/////////////////////////////////
// Analysis                    //
/////////////////////////////////

typedef struct { float s; int label; } scored_t;

static int cmp_scored(const void *a, const void *b)
{
    float x = ((const scored_t *)a)->s, y = ((const scored_t *)b)->s;
    return (x > y) - (x < y);
}

// Mann-Whitney AUC: P(score of a faulty window > score of a healthy one)
static double auc(const float *s, const int *label, uint32_t n)
{
    scored_t *v = malloc(sizeof *v * n);
    for (uint32_t i = 0; i < n; i++) { v[i].s = s[i]; v[i].label = label[i]; }
    qsort(v, n, sizeof *v, cmp_scored);
    double rank_sum = 0;
    uint64_t npos = 0;
    for (uint32_t i = 0; i < n;) {
        uint32_t j = i;
        while (j < n && v[j].s == v[i].s) j++;
        double avg = (i + 1 + j) / 2.0;     // ranks i+1 .. j
        for (uint32_t k = i; k < j; k++)
            if (v[k].label) { rank_sum += avg; npos++; }
        i = j;
    }
    free(v);
    uint64_t nneg = n - npos;
    return (rank_sum - npos * (npos + 1) / 2.0) / ((double)npos * nneg);
}

// Threshold with the best balanced accuracy (s > t means faulty)
static float best_threshold(const float *s, const int *label, uint32_t n, double *bacc)
{
    scored_t *v = malloc(sizeof *v * n);
    uint32_t npos = 0;
    for (uint32_t i = 0; i < n; i++) { v[i].s = s[i]; v[i].label = label[i]; npos += label[i]; }
    qsort(v, n, sizeof *v, cmp_scored);
    uint32_t nneg = n - npos, neg_below = 0, pos_below = 0;
    double best = -1;
    float t = v[0].s;
    for (uint32_t i = 0; i < n; i++) {
        if (v[i].label) pos_below++; else neg_below++;
        if (i + 1 < n && v[i + 1].s == v[i].s)
            continue;
        double b = 0.5 * ((double)neg_below / nneg + (double)(npos - pos_below) / npos);
        if (b > best) { best = b; t = v[i].s; }
    }
    free(v);
    *bacc = best;
    return t;
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <ride blob> <reference out>\n", argv[0]);
        return 2;
    }
    size_t len;
    uint8_t *blob = read_file(argv[1], &len);
    const ride_header_t *hdr = (const ride_header_t *)blob;
    if (hdr->magic != 0x45444952u || hdr->window != N_SAMP) {
        fprintf(stderr, "%s: not a ride blob\n", argv[1]);
        return 1;
    }
    const ride_entry_t *rides = (const ride_entry_t *)(hdr + 1);
    const int16_t (*samples)[3] = (const int16_t (*)[3])(rides + hdr->n_rides);
    const int32_t *int_score = (const int32_t *)(blob + hdr->scores_offset);

    uint32_t n = hdr->n_windows;
    float *s[N_VAR];
    for (int v = 0; v < N_VAR; v++)
        s[v] = malloc(sizeof(float) * n);
    int *label = malloc(sizeof(int) * n);

    uint32_t w = 0;
    for (uint32_t r = 0; r < hdr->n_rides; r++) {
        const int16_t (*ride)[3] = samples + rides[r].sample_offset;
        for (uint32_t st = 0; st + N_SAMP <= rides[r].n_samples; st += hdr->hop, w++) {
            extract_features(ride + st);
            float featf[N_FEAT];
            for (int i = 0; i < N_FEAT; i++)
                featf[i] = (float)feat[i] * (1.0f / FEAT_SCALE);
            s[0][w] = run_fp32(featf);
            s[1][w] = run_narrow(&F16, featf);
            s[2][w] = run_narrow(&BF16, featf);
            s[3][w] = run_bf16a(featf);
            label[w] = rides[r].label != 0;
        }
    }
    if (w != n) {
        fprintf(stderr, "window count %u, header says %u\n", w, n);
        return 1;
    }

    // Reference for the device: header, then u32 score bits [n][N_VAR]
    FILE *fp = fopen(argv[2], "wb");
    if (!fp) { perror(argv[2]); return 1; }
    uint32_t h[4] = { REF_MAGIC, REF_VERSION, n, N_VAR };
    fwrite(h, sizeof h, 1, fp);
    for (uint32_t i = 0; i < n; i++)
        for (int v = 0; v < N_VAR; v++)
            fwrite(&s[v][i], sizeof(float), 1, fp);
    fclose(fp);

    printf("%u windows, hop %u, %u rides\n\n", n, hdr->hop, hdr->n_rides);

    // int i12 path, in the same units
    float *si = malloc(sizeof(float) * n);
    for (uint32_t i = 0; i < n; i++)
        si[i] = (float)int_score[i] / FEAT_SCALE;

    double bacc;
    float t = best_threshold(s[0], label, n, &bacc);
    uint32_t pos32 = 0;
    for (uint32_t i = 0; i < n; i++) pos32 += s[0][i] > t;
    printf("fp32 threshold %.6f: balanced accuracy %.4f, %u windows flagged\n\n", t, bacc, pos32);

    printf("format  rel. err vs fp32: mean      max   AUC     flips at fp32 threshold\n");
    for (int v = -1; v < N_VAR; v++) {
        const float *sv = v < 0 ? si : s[v];
        double sum = 0, mx = 0;
        uint32_t flips = 0;
        for (uint32_t i = 0; i < n; i++) {
            double e = fabs((double)sv[i] - s[0][i]) / s[0][i];
            sum += e;
            if (e > mx) mx = e;
            flips += (sv[i] > t) != (s[0][i] > t);
        }
        printf("%-6s  %21.2e %8.2e   %.4f  %u\n", v < 0 ? "i12" : var_name[v],
               sum / n, mx, auc(sv, label, n), flips);
    }
    return 0;
}
