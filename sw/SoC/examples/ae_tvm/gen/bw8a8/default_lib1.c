// tvm target: c -keys=cpu 
#define TVM_EXPORTS
#include "tvm/runtime/c_runtime_api.h"
#include "tvm/runtime/c_backend_api.h"
#include <math.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_divide_round_clip_cast(float* p0, int16_t* T_cast, uint8_t* global_const_workspace_2_var, uint8_t* global_workspace_3_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941_(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_4_var, uint8_t* global_workspace_5_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941__1(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_8_var, uint8_t* global_workspace_9_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_6_var, uint8_t* global_workspace_7_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast_7b023af247a1807d_(int16_t* p0, float* T_multiply, uint8_t* global_const_workspace_10_var, uint8_t* global_workspace_11_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default___tvm_main__(float* feat_buffer_var, float* output_buffer_var, uint8_t* global_const_workspace_0_var, uint8_t* global_workspace_1_var);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL float roundf(float);
#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_divide_round_clip_cast(float* p0, int16_t* T_cast, uint8_t* global_const_workspace_2_var, uint8_t* global_workspace_3_var) {
  for (int32_t ax1_outer = 0; ax1_outer < 2; ++ax1_outer) {
    for (int32_t ax1_inner = 0; ax1_inner < 16; ++ax1_inner) {
      if (((ax1_outer * 16) + ax1_inner) < 21) {
        int32_t cse_var_1 = ((ax1_outer * 16) + ax1_inner);
        float v_ = roundf((p0[cse_var_1] * 1.340109e+02f));
        float v__1 = (v_) < (1.270000e+02f) ? (v_) : (1.270000e+02f);
        T_cast[cse_var_1] = ((int16_t)((v__1) > (-1.280000e+02f) ? (v__1) : (-1.280000e+02f)));
      }
    }
  }
  return 0;
}

#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941_(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_4_var, uint8_t* global_workspace_5_var) {
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_2_let = (&(global_const_workspace_4_var[3328]));
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_1_let = (&(global_const_workspace_4_var[3456]));
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_let = (&(global_const_workspace_4_var[3584]));
  void* fused_nn_contrib_dense_pack_add_maximum_constant_let = (&(global_const_workspace_4_var[3840]));
  void* fused_nn_contrib_dense_pack_add_constant_let = (&(global_const_workspace_4_var[4096]));
  void* fused_nn_contrib_dense_pack_constant_let = (&(global_const_workspace_4_var[2816]));
  void* fused_constant_let = (&(global_const_workspace_4_var[1344]));
  for (int32_t ax1_outer_ax0_outer_fused = 0; ax1_outer_ax0_outer_fused < 4; ++ax1_outer_ax0_outer_fused) {
    void* compute_global_let = (&(global_workspace_5_var[112]));
    for (int32_t x_c_init = 0; x_c_init < 8; ++x_c_init) {
      ((int32_t*)compute_global_let)[x_c_init] = 0;
    }
    for (int32_t k_outer = 0; k_outer < 21; ++k_outer) {
      for (int32_t x_c = 0; x_c < 8; ++x_c) {
        ((int32_t*)compute_global_let)[x_c] = (((int32_t*)compute_global_let)[x_c] + (((int32_t)p0[k_outer]) * ((int32_t)((int16_t*)fused_constant_let)[(((ax1_outer_ax0_outer_fused * 168) + (k_outer * 8)) + x_c)])));
      }
    }
    for (int32_t ax1_inner_inner = 0; ax1_inner_inner < 8; ++ax1_inner_inner) {
      int32_t cse_var_1 = ((ax1_outer_ax0_outer_fused * 8) + ax1_inner_inner);
      int32_t v_ = ((int32_t*)compute_global_let)[ax1_inner_inner] + ((int32_t*)fused_nn_contrib_dense_pack_constant_let)[cse_var_1];
      int32_t v__1 = ((int32_t*)fused_nn_contrib_dense_pack_add_constant_let)[cse_var_1];
      int32_t v__2 = (int32_t)(((((int64_t)(((v_) > (v__1) ? (v_) : (v__1)) - ((int32_t*)fused_nn_contrib_dense_pack_add_maximum_constant_let)[cse_var_1])) * ((int64_t)((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_let)[cse_var_1])) + ((int64_t)1 << ((int64_t)((((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_2_let)[cse_var_1] + 31) - 1)))) >> ((int64_t)(((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_2_let)[cse_var_1] + 31)));
      int32_t v__3 = (v__2) < (255) ? (v__2) : (255);
      T_cast[cse_var_1] = ((int16_t)((v__3) > (0) ? (v__3) : (0)));
    }
  }
  return 0;
}

#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941__1(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_8_var, uint8_t* global_workspace_9_var) {
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_5_let = (&(global_const_workspace_8_var[2944]));
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_4_let = (&(global_const_workspace_8_var[3072]));
  void* fused_nn_contrib_dense_pack_add_maximum_subtract_constant_3_let = (&(global_const_workspace_8_var[3200]));
  void* fused_nn_contrib_dense_pack_add_maximum_constant_1_let = (&(global_const_workspace_8_var[3712]));
  void* fused_nn_contrib_dense_pack_add_constant_2_let = (&(global_const_workspace_8_var[3968]));
  void* fused_nn_contrib_dense_pack_constant_2_let = (&(global_const_workspace_8_var[2688]));
  void* fused_constant_2_let = (&(global_const_workspace_8_var[4224]));
  for (int32_t ax1_outer_ax0_outer_fused = 0; ax1_outer_ax0_outer_fused < 4; ++ax1_outer_ax0_outer_fused) {
    void* compute_global_let = (&(global_workspace_9_var[64]));
    for (int32_t x_c_init = 0; x_c_init < 8; ++x_c_init) {
      ((int32_t*)compute_global_let)[x_c_init] = 0;
    }
    for (int32_t k_outer = 0; k_outer < 2; ++k_outer) {
      for (int32_t x_c = 0; x_c < 8; ++x_c) {
        ((int32_t*)compute_global_let)[x_c] = (((int32_t*)compute_global_let)[x_c] + (((int32_t)p0[k_outer]) * ((int32_t)((int16_t*)fused_constant_2_let)[(((ax1_outer_ax0_outer_fused * 16) + (k_outer * 8)) + x_c)])));
      }
    }
    for (int32_t ax1_inner_inner = 0; ax1_inner_inner < 8; ++ax1_inner_inner) {
      int32_t cse_var_1 = ((ax1_outer_ax0_outer_fused * 8) + ax1_inner_inner);
      int32_t v_ = ((int32_t*)compute_global_let)[ax1_inner_inner] + ((int32_t*)fused_nn_contrib_dense_pack_constant_2_let)[cse_var_1];
      int32_t v__1 = ((int32_t*)fused_nn_contrib_dense_pack_add_constant_2_let)[cse_var_1];
      int32_t v__2 = (int32_t)(((((int64_t)(((v_) > (v__1) ? (v_) : (v__1)) - ((int32_t*)fused_nn_contrib_dense_pack_add_maximum_constant_1_let)[cse_var_1])) * ((int64_t)((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_3_let)[cse_var_1])) + ((int64_t)1 << ((int64_t)((((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_5_let)[cse_var_1] + 31) - 1)))) >> ((int64_t)(((int32_t*)fused_nn_contrib_dense_pack_add_maximum_subtract_constant_5_let)[cse_var_1] + 31)));
      int32_t v__3 = (v__2) < (255) ? (v__2) : (255);
      T_cast[cse_var_1] = ((int16_t)((v__3) > (0) ? (v__3) : (0)));
    }
  }
  return 0;
}

#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast(int16_t* p0, int16_t* T_cast, uint8_t* global_const_workspace_6_var, uint8_t* global_workspace_7_var) {
  void* fused_nn_contrib_dense_pack_add_subtract_constant_2_let = (&(global_const_workspace_6_var[4976]));
  void* fused_nn_contrib_dense_pack_add_subtract_constant_1_let = (&(global_const_workspace_6_var[4992]));
  void* fused_nn_contrib_dense_pack_add_subtract_constant_let = (&(global_const_workspace_6_var[5008]));
  void* fused_nn_contrib_dense_pack_add_constant_1_let = (&(global_const_workspace_6_var[5024]));
  void* fused_nn_contrib_dense_pack_constant_1_let = (&(global_const_workspace_6_var[4960]));
  void* fused_constant_1_let = (&(global_const_workspace_6_var[4352]));
  void* compute_global_let = (&(global_workspace_7_var[64]));
  for (int32_t x_c_init = 0; x_c_init < 2; ++x_c_init) {
    ((int32_t*)compute_global_let)[x_c_init] = 0;
  }
  for (int32_t k_outer = 0; k_outer < 32; ++k_outer) {
    for (int32_t x_c = 0; x_c < 2; ++x_c) {
      ((int32_t*)compute_global_let)[x_c] = (((int32_t*)compute_global_let)[x_c] + (((int32_t)p0[k_outer]) * ((int32_t)((int16_t*)fused_constant_1_let)[((k_outer * 2) + x_c)])));
    }
  }
  for (int32_t ax1_inner_inner = 0; ax1_inner_inner < 2; ++ax1_inner_inner) {
    int32_t v_ = (int32_t)(((((int64_t)((((int32_t*)compute_global_let)[ax1_inner_inner] + ((int32_t*)fused_nn_contrib_dense_pack_constant_1_let)[ax1_inner_inner]) - ((int32_t*)fused_nn_contrib_dense_pack_add_constant_1_let)[ax1_inner_inner])) * ((int64_t)((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_let)[ax1_inner_inner])) + ((int64_t)1 << ((int64_t)((((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_2_let)[ax1_inner_inner] + 31) - 1)))) >> ((int64_t)(((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_2_let)[ax1_inner_inner] + 31)));
    int32_t v__1 = (v_) < (127) ? (v_) : (127);
    T_cast[ax1_inner_inner] = ((int16_t)((v__1) > (-128) ? (v__1) : (-128)));
  }
  return 0;
}

#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast_7b023af247a1807d_(int16_t* p0, float* T_multiply, uint8_t* global_const_workspace_10_var, uint8_t* global_workspace_11_var) {
  void* fused_nn_contrib_dense_pack_add_subtract_constant_5_let = (&(global_const_workspace_10_var[4576]));
  void* fused_nn_contrib_dense_pack_add_subtract_constant_4_let = (&(global_const_workspace_10_var[4672]));
  void* fused_nn_contrib_dense_pack_add_subtract_constant_3_let = (&(global_const_workspace_10_var[4768]));
  void* fused_nn_contrib_dense_pack_add_constant_3_let = (&(global_const_workspace_10_var[4864]));
  void* fused_nn_contrib_dense_pack_constant_3_let = (&(global_const_workspace_10_var[4480]));
  void* fused_constant_3_let = (&(global_const_workspace_10_var[0]));
  for (int32_t ax1_outer_ax0_outer_fused = 0; ax1_outer_ax0_outer_fused < 3; ++ax1_outer_ax0_outer_fused) {
    void* compute_global_let = (&(global_workspace_11_var[64]));
    for (int32_t x_c_init = 0; x_c_init < 7; ++x_c_init) {
      ((int32_t*)compute_global_let)[x_c_init] = 0;
    }
    for (int32_t k_outer = 0; k_outer < 32; ++k_outer) {
      for (int32_t x_c = 0; x_c < 7; ++x_c) {
        ((int32_t*)compute_global_let)[x_c] = (((int32_t*)compute_global_let)[x_c] + (((int32_t)p0[k_outer]) * ((int32_t)((int16_t*)fused_constant_3_let)[(((ax1_outer_ax0_outer_fused * 224) + (k_outer * 7)) + x_c)])));
      }
    }
    for (int32_t ax1_inner_inner = 0; ax1_inner_inner < 7; ++ax1_inner_inner) {
      int32_t cse_var_1 = ((ax1_outer_ax0_outer_fused * 7) + ax1_inner_inner);
      int32_t v_ = (int32_t)(((((int64_t)((((int32_t*)compute_global_let)[ax1_inner_inner] + ((int32_t*)fused_nn_contrib_dense_pack_constant_3_let)[cse_var_1]) - ((int32_t*)fused_nn_contrib_dense_pack_add_constant_3_let)[cse_var_1])) * ((int64_t)((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_3_let)[cse_var_1])) + ((int64_t)1 << ((int64_t)((((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_5_let)[cse_var_1] + 31) - 1)))) >> ((int64_t)(((int32_t*)fused_nn_contrib_dense_pack_add_subtract_constant_5_let)[cse_var_1] + 31)));
      int32_t v__1 = (v_) < (127) ? (v_) : (127);
      T_multiply[cse_var_1] = (((float)((v__1) > (-128) ? (v__1) : (-128))) * 7.748787e-03f);
    }
  }
  return 0;
}

#ifdef __cplusplus
extern "C"
#endif
TVM_DLL int32_t tvmgen_default___tvm_main__(float* feat_buffer_var, float* output_buffer_var, uint8_t* global_const_workspace_0_var, uint8_t* global_workspace_1_var) {
  void* sid_1_let = (&(global_workspace_1_var[64]));
  void* sid_2_let = (&(global_workspace_1_var[0]));
  void* sid_3_let = (&(global_workspace_1_var[96]));
  void* sid_4_let = (&(global_workspace_1_var[0]));
  if (tvmgen_default_fused_divide_round_clip_cast(feat_buffer_var, sid_1_let, global_const_workspace_0_var, global_workspace_1_var) != 0 ) return -1;
  if (tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941_(sid_1_let, sid_2_let, global_const_workspace_0_var, global_workspace_1_var) != 0 ) return -1;
  if (tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast(sid_2_let, sid_3_let, global_const_workspace_0_var, global_workspace_1_var) != 0 ) return -1;
  if (tvmgen_default_fused_nn_contrib_dense_pack_add_maximum_subtract_fixed_point_multiply_per_axis_c_d70494337c2e3941__1(sid_3_let, sid_4_let, global_const_workspace_0_var, global_workspace_1_var) != 0 ) return -1;
  if (tvmgen_default_fused_nn_contrib_dense_pack_add_subtract_fixed_point_multiply_per_axis_clip_cast_7b023af247a1807d_(sid_4_let, output_buffer_var, global_const_workspace_0_var, global_workspace_1_var) != 0 ) return -1;
  return 0;
}

