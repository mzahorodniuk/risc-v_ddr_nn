# fp32 vs Brevitas → ONNX → TVM on five RV32 cores (Nexys A7-100T)

The predictive-maintenance autoencoder (21-32-2-32-21,
`~/maintenance_prediction/models/daeparam_fhi.pt`) as trained in PyTorch,
against the same model quantized with Brevitas, exported through ONNX and
compiled to integer C by Apache TVM. Every number was measured on the board,
over the whole ride blob at hop 104 (2,166 windows), at 20 MHz, on all five
RISC-V cores Simply-V puts on the Nexys A7-100T. Raw logs:
`doc/figures/data/core_bench/<core>/`; every cell in one table:
`doc/figures/data/core_bench/results.csv`.

## 1. How the models were made

```
FHI rides ── 208-sample windows, 21 Q2.14 features ── PyTorch training
                                                   (MSE, Adam, 100 epochs, healthy rides 1-7)
                                                                │
                                                        daeparam_fhi.pt
                         ┌──────────────────────────────────────┴───────────────────┐
              torch.onnx.export                                     Brevitas: QuantLinear (8 / 4-bit
                         │                                          per-channel weights), 8-bit acts,
              daeparam_fp32.onnx                                    int32 biases; calibrate, then QAT
                         │                                          (healthy rides 1-7, lr 1e-4, 30 ep.)
                  emx-onnx-cgen                                                    │
                         │                                          export_qonnx → model_qonnx.onnx
              ae_model_fp32.c   (fp32 baseline)                     qonnx cleanup + QuantToQCDQ
                         │                                          (+ 32-bit bias Quant → DequantizeLinear)
                         │                                                         │
                         │                                          model_qdq.onnx   (standard ONNX QDQ)
                         │                                          TVM 0.16: from_onnx, FakeQuantizationToInteger,
                         │                                          relay.build target c, AOT executor
                         │                                                         │
                         │                                          default_lib0/1.c   (integer only)
                         └──────────────── RISC-V GCC 15, -march per core ─────────┘
```

Programs: `sw/SoC/examples/ae_ride` (whole dataset, the numbers below) and
`ae_bench` (8 golden windows), both with `MODEL=onnx_fp32|tvm_bw8a8|tvm_bw4a8`,
`IO=float|int`, `WEIGHTS=bram|ddr`, `CORE=...` (`ae_common/ae_model.mk`); the
generated models are in `sw/SoC/examples/ae_common/models/`.

- **fp32 baseline** (`MODEL=onnx_fp32`): `scripts/cpu_fp32.py`.
- **w8a8, w4a8** (`MODEL=tvm_bw8a8`, `tvm_bw4a8`): `scripts/cpu_tvm.py`. TVM's
  host build of each model equals the Brevitas model exactly; after
  FakeQuantizationToInteger no float op is left between input and output.
  `IO=int` cuts the graph at its input quantize and output dequantize and
  converts Q2.14 features with fixed-point multipliers (`ae_tvm_io.h`), so the
  program has no float at all.

## 2. Results

### Accuracy

Margin: lowest faulty-ride mean score minus highest healthy-ride mean, Q2.14
units (positive: every faulty ride is told apart from every healthy one).

| model | after PTQ | after QAT / host | board (all 5 cores) | score error vs fp32 |
|---|---:|---:|---:|---:|
| fp32 | – | 2,884.2 | 2,884 | 0.00% |
| w8a8 | 2,926.1 | 2,955.9 | 2,955 (int I/O 2,957) | 3.02% |
| w4a8 | 1,882.0 | 2,706.5 | 2,707 (int I/O 2,707) | 5.75% |

### Cycles per window (network + score)

| model | CV32E40P + FPU | CV32E40P | Ibex | MicroBlaze-V | MicroBlaze-V + FPU |
|---|---:|---:|---:|---:|---:|
| fp32 baseline | **52,573** | 1,169,420 | 1,139,034 | 1,580,779 | **70,719** |
| w8a8 | 100,407 | 145,396 | 147,570 | 195,228 | 135,123 |
| w8a8, int I/O | 98,536 | **100,181** | **101,062** | **130,380** | 130,490 |
| w4a8 | 100,446 | 145,567 | 147,726 | 195,447 | 135,164 |
| w4a8, int I/O | 98,575 | 100,220 | 101,092 | 130,422 | 130,532 |
| int8 vs fp32 | 1.9× slower | 11.7× faster | 11.3× faster | 12.1× faster | 1.8× slower |

- **With an FPU, fp32 is fastest.** An int8 multiply-accumulate costs the same
  instructions as a float `fmadd.s`, and the int8 build adds requantization
  per output (64-bit fixed-point multiply).
- **Without an FPU, int8 wins by 11–12×**: fp32 runs in libgcc soft-float.
- **QAT keeps the accuracy**: w8a8 separates better than fp32; w4a8 stays
  clearly positive (PTQ alone: 1,882). TVM holds 4-bit weights in int8, so
  w4a8 costs the same as w8a8.
- Integer-I/O builds run the same instructions on every core (19,884–19,885
  for w8a8): no float left. Repeated runs gave identical cycles.

### Bitstreams (placed and routed, 20 MHz)

| core | LUT | FF | DSP | core LUT | WNS (ns) | WHS (ns) | build dir (`hw/xilinx/`) |
|---|---:|---:|---:|---:|---:|---:|---|
| CV32E40P + FPU | 28,902 | 20,689 | 7 | 11,898 | +1.130 | +0.002 | `build_nexys_ddr2_fpu` |
| CV32E40P | 21,342 | 19,158 | 5 | 4,337 | +1.316 | +0.013 | `build_nexys_ddr2` |
| Ibex | 25,642 | 18,662 | 4 | 8,648 | +0.768 | +0.006 | `build_nexys_ddr2_ibex` |
| MicroBlaze-V | 17,284 | 17,078 | 4 | 2,257 | +1.316 | +0.051 | `build_nexys_ddr2_mbv32` |
| MicroBlaze-V + FPU | 20,007 | 18,184 | 6 | 4,979 | +1.316 | +0.050 | `build_nexys_ddr2_mbv32_fpu` |

Ibex: `CORE_SELECTOR=CORE_IBEX` in `config/configs/common/config_system.csv`;
its generic clock gate is replaced by a pass-through (otherwise WHS −0.206 ns).
MicroBlaze-V: `CORE_MICROBLAZEV_RV32`; with FPU, `CONFIG.C_USE_FPU {1}` in
`hw/xilinx/ips/common/xlnx_microblazev_rv32/config.tcl`.

## 3. Reproducing

```bash
# every shell
source /tools/Xilinx/Vivado/2024.2/settings64.sh
export PATH=/opt/riscv32/bin:$PATH
cd ~/simplyv_ddr_nexys && source settings.sh embedded nexys_a7_100t

# models (ae_common/models/ is committed; only to regenerate)
make -C sw/SoC/examples/ae_ride gen MODEL=onnx_fp32   # ~/.venvs/ml: onnx, onnxruntime, emx-onnx-cgen
make -C sw/SoC/examples/ae_ride gen MODEL=tvm_bw8a8   # all TVM models; ~/.venvs/quant (finds ~/tvm-0.16 itself) (see below)

# one model by hand (OpenOCD listening on GDB_PORT)
make -C sw/SoC/examples/ae_ride run MODEL=tvm_bw8a8 IO=int WEIGHTS=ddr HOP=104 GDB_PORT=3014
make -C sw/SoC/examples/ae_bench run MODEL=onnx_fp32 WEIGHTS=bram GDB_PORT=3014

# programs on one core (debugger running: OpenOCD on 3014, or XSDB for MicroBlaze-V); WEIGHTS=ddr for DDR
sw/host/core_bench_one.sh cv32e40p_int out/ onnx_fp32 tvm_bw8a8-int
# all programs on every core: programs each bitstream, starts the debugger, restores the FPU bitstream
sw/host/core_bench_all.sh onnx_fp32 tvm_bw8a8 tvm_bw8a8-int tvm_bw4a8 tvm_bw4a8-int
python3 sw/host/core_bench_report.py doc/figures/data/core_bench/* --csv results.csv
```

**TVM environment.** PyPI only has TVM ≥ 0.25, which cannot emit bare-metal
C, so TVM v0.16.0 is built from source (`git clone --recursive --branch
v0.16.0`, `USE_LLVM` → prebuilt LLVM 15.0.6 in `~/opt/llvm-15`,
`USE_MICRO ON`, `make -j3`, ~45 min). Venv `~/.venvs/quant` (python 3.10) with
pins that matter: torch 2.1.2+cpu, numpy 1.26.4, onnx 1.15.0, ml_dtypes
0.4.1, brevitas 0.13.4, qonnx 0.4.0 (1.0 needs onnxscript), onnxoptimizer
0.3.13; onnxscript / onnx-ir uninstalled (torch 2.1's ONNX exporter imports
them and they need newer ml_dtypes). TVM itself is found through
`site-packages/tvm016.pth` (points at `~/tvm-0.16/python`), so no `PYTHONPATH`
is needed.

**Notes.**

- `QuantToQCDQ` converts only Quant nodes of ≤ 8 bits; the 32-bit bias
  quantizers would stay as QONNX `Quant`, which TVM's ONNX frontend rejects.
  `cpu_tvm.py` rewrites them as `DequantizeLinear(int32, scale)`, the
  standard QDQ form of a bias.
- MicroBlaze-V's GDB stub (hw_server, port 3004) only accepts a connection
  while the hart is halted; `core_bench_one.sh` halts it with
  `sw/host/core_bench_mbv_halt.tcl` before each run.
- A core left idle for hours was twice found hung on its first run;
  `core_bench_all.sh` reprograms every bitstream before its runs.
