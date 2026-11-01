// The network of one window, for the model chosen by ae_model.mk (MODEL, IO):
//
//   onnx_fp32   PyTorch -> ONNX -> C by emx-onnx-cgen     models/onnx/
//   tvm_bw8a8   Brevitas QAT -> ONNX QDQ -> C by TVM      models/tvm/bw8a8[-int]/
//   tvm_bw4a8   the same with 4-bit weights               models/tvm/bw4a8[-int]/
//
// ae_model_prepare() turns the Q2.14 features in feat[] into the model's input
// (outside the timed part, as in doc/FP32_VS_TVM.md); ae_model_window() runs
// the network and returns sum |recon - feat| in Q2.14 units. Not bit-exact
// with the host, which prints the same per-ride means (models/*/host_accuracy.txt).

#ifndef AE_MODEL_H
#define AE_MODEL_H

#include <stdint.h>

#include "ae_features.h"

#if defined(AE_ONNX)

void ae_model_fp32(const float feat[1][21], float recon[1][21]);

static float in_f[1][N_FEAT], out_f[1][N_FEAT];

static void ae_model_prepare(void)
{
    for (int i = 0; i < N_FEAT; i++)
        in_f[0][i] = (float)feat[i] * (1.0f / (float)FEAT_SCALE);   // exact
}

static int ae_model_window(uint32_t *score)
{
    ae_model_fp32(in_f, out_f);
    float s = 0.0f;
    for (int i = 0; i < N_FEAT; i++)
        s += __builtin_fabsf(out_f[0][i] - in_f[0][i]);
    *score = (uint32_t)(s * (float)FEAT_SCALE + 0.5f);
    return 0;
}

#elif defined(AE_TVM) && defined(AE_INT_IO)

// IO=int: the graph is cut after its input quantize and before its output
// dequantize; the Q2.14 features are requantized with the fixed-point
// multipliers of ae_tvm_io.h. No float per window.
#include "tvmgen_default.h"
#include "ae_tvm_io.h"

// x * mult * 2^shift / 2^31, rounded (TFLite's single-rounding
// MultiplyByQuantizedMultiplier)
static int32_t requant(int32_t x, int32_t mult, int shift)
{
    const int total = 31 - shift;
    return (int32_t)(((int64_t)x * mult + ((int64_t)1 << (total - 1))) >> total);
}

static ae_tvm_in_t  in_q[N_FEAT];
static ae_tvm_out_t out_q[N_FEAT];

static void ae_model_prepare(void) {}

static int ae_model_window(uint32_t *score)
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

#elif defined(AE_TVM)

#include "tvmgen_default.h"

static float in_f[N_FEAT], out_f[N_FEAT];

static void ae_model_prepare(void)
{
    for (int i = 0; i < N_FEAT; i++)
        in_f[i] = (float)feat[i] * (1.0f / (float)FEAT_SCALE);   // exact
}

static int ae_model_window(uint32_t *score)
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

#else
#error "build through ae_model.mk (MODEL=...)"
#endif

#endif // AE_MODEL_H
