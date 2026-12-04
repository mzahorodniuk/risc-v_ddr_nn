# Stage 1 results: RISC-V + DDR3 + system cache on the Arty A7-35T

Stage 1 of the thesis is the plain memory-system baseline: a CV32E40P soft-SoC
whose workload data lives in external DRAM, reached through a system cache,
profiled on hardware. The workload is the integer predictive-maintenance
autoencoder (AE); it exercises the infrastructure and is not itself the object
of study. This document records the system as built, how it was measured, and
every result. The step-by-step build log and all decisions are in
`doc/DDR3_PLAN.md`.

All numbers below were measured on the board (Digilent Arty A7-35T, 20 MHz
system clock) with the `mcycle` CSR. Every AE run was checked bit-exactly
against the Python integer reference.

---

## 1. Summary

**The Stage 1 system** is the configuration below: the network (weights,
biases, requantization multipliers) and all input data live in DDR3, and the
CPU reaches them through the System Cache. It is the default of every build and
program in this repository (`ENABLE_CACHE=1`, `ae_ride WEIGHTS=ddr`).

```
            ┌──────── FPGA ────────┐
  UART ◄────┤  CV32E40P            │
            │     │  ▲             │
            │     ▼  │             │
            │  System Cache 32 KiB │
            └─────┬──▲─────────────┘
                  ▼  │
                 DDR3L 256 MiB ◄── network + input data (loaded over JTAG)
```

Program code and the stack stay in on-chip BRAM: the core boots from address
0, and DDR3 is only usable once the MIG has calibrated (full picture in §2).

| Stage 1 system (network + data in DDR3, cached) | |
|---|---|
| cycles/window, whole dataset, hop 104 (2,166 windows) | **176,769** |
| cycles/window, whole dataset, hop 10 (22,446 windows) | **176,665** |
| vs the same code with everything in BRAM (167,232) | **+5.7%** |
| scores matching the Python reference | 2,166 / 2,166 and 22,446 / 22,446 |
| smallest real-time hop at 208 Hz | 2 |
| extra cost per DDR3 load (hit), vs BRAM | +4 cycles |

For comparison, same workload:

| Variant | cycles/window | vs BRAM |
|---|---|---|
| everything in BRAM (control) | 167,232 | — |
| **Stage 1 system: network + data in DDR3, cached** | **176,769** | **+5.7%** |
| network + data in DDR3, uncached | 212,744 | +27.2% |
| data in DDR3 cached, network in BRAM | 170,024 | +1.7% |
| data in DDR3 uncached, network in BRAM | 179,990 | +7.6% |

- The 32 KiB System Cache cuts the DDR3 penalty from +27.2% to +5.7% with
  everything in DDR3, on a dataset (1.37 MB) 42x the cache.
- Cost per load from DDR, compared with BRAM: **+20 cycles uncached, +4 cycles
  cached**. The AE sees the same figures as the microbenchmark (§5.2).
- Every configuration keeps up with the 208 Hz sensor at **hop ≥ 2** (hop ≥ 3
  if the network is in uncached DDR), so the deployed hop of 104 and the tested
  hop of 10 are both real-time.
- Area: 22,334 LUTs, above the XC7A35T datasheet's 20,800; Vivado places the
  design on the shared XC7A50T die (7,626 of 8,150 slices) without warnings
  (§7.1). 59% of BRAM, 5 DSP. The DDR3 channel with the cache takes 44% of the
  LUTs.
- Timing is met: the hold violations on 3 paths into the CPU came from the core's
  simulation-only clock gate, not from the memory system. They are gone since the
  clock-gate fix of 2026-09-25 (WHS +0.016 ns, 0 failing endpoints; §7.3).
- Repeatable: every test was run 30 times on the current build, with 36 bitstream
  loads and MIG calibrations. All 30 runs passed every time, and the cycle counts
  repeat to the cycle; DRAM refresh moves only a few cycles (§11).

---

## 2. System under test

![Stage 1 system](figures/stage1_system.png)

Editable source: `doc/figures/stage1_system.drawio` (draw.io / diagrams.net).
The thick orange path is the Stage 1 data path: the network and input data in
DDR3, reached through the System Cache. Text version with addresses:

```
  PC (host)                 FPGA xc7a35ticsg324-1L                               Arty A7-35T
 ┌───────────┐  JTAG   ┌──────────────────────────────────────────────────┐
 │GDB/OpenOCD├────────►│ debug module ──┐                                  │
 │ (program, │         │ JTAG-to-AXI ───┤                                  │
 │  network, │         │                │       ┌─► BRAM_0 64 KiB  0x0000_0000
 │  dataset) │         │ CV32E40P ──────┼─► MBUS ├─► DMmem          0x0001_0000
 └───────────┘         │  instr + data  │  AXI4 ├─► PBUS (10 MHz)  0x0002_0000 ─► UART ─┼─► USB-UART
                       │  rv32imc       │ 20 MHz├─► CLINT          0x0003_0000
                       │                │ 32 bit├─► PLIC           0x0400_0000
                       │                │       └─► DDR3CH_0       0x1000_0000 (256 MiB)
                       │                │            System Cache 32 KiB, 2-way, 32 B lines
                       │                │              │ 20 MHz, S0 32 bit → M0 128 bit
                       │                │            AXI clock converter 20 → 81.25 MHz
                       │                │              │ 128 bit
                       │                │            MIG 7 Series (controller + PHY) ──┼─► DDR3L MT41K128M16
                       └──────────────────────────────────────────────────┘      256 MiB, 16 bit
```

| Item | Value |
|---|---|
| CPU | CV32E40P, rv32imc, in-order, 4-stage; no internal cache |
| Main bus | Xilinx AXI crossbar (MBUS), 4 masters × 6 slaves, 32-bit data, 5-bit ID, 20 MHz |
| On-chip memory | BRAM_0, 64 KiB at 0x0: boot, code, stack, activations |
| DRAM | DDR3L, 256 MiB, 16-bit, 325 MHz memory clock (DDR3-650), MIG 7 Series 4:1 PHY |
| MIG AXI port | 128 bit, 28-bit address, 5-bit ID, narrow bursts enabled, ui_clk 81.25 MHz |
| Cache | Xilinx System Cache v5.0: 32 KiB, 2-way, 32 B lines, write-back / write-allocate, tag+LRU in BRAM, 20 MHz |
| Clocks | board 100 MHz → MMCM: 100 (MIG sys clk), 200 (MIG IDELAY ref), 50, 20 (main), 10 (PBUS); MIG MMCM/PLL → ui_clk 81.25 MHz |
| Removed vs. upstream embedded SoC | AXI CDMA (its LUTs went to the cache) |

Where it lives in the tree: DDR3 channel wrapper
`hw/xilinx/rtl/wrappers/ddr3_channel_wrapper.sv`; IPs under
`hw/xilinx/ips/embedded/` (`xlnx_ddr3_mig`, `xlnx_system_cache_ddr3ch0`,
`xlnx_axi_d128_clock_converter`, `xlnx_axi_dwidth_to128_converter`); config class
`config/simply_config/peripherals/ddr3.py`; memory map
`config/configs/embedded/config_mbus.csv`.

### Configurations measured

The same RTL, built three ways (bitstreams kept under `hw/xilinx/build_step*/`):

| Name | Bitstream | DDR3 channel contents |
|---|---|---|
| **uncached** | `build_step2_nocache` | 32→128 width converter → clock converter → MIG |
| **cache bypassed** | `build_step3_cache` | System Cache in the path, but every access marked uncacheable (AxCACHE = 0000, see §6.2) |
| **cached** | `build_step3_cache_axcache` | System Cache, accesses marked write-back / allocate |

The cached build was rebuilt after the clock-gate fix (§7.3) as
`build_step0_clockgate_fix`; the current `build/` (rebuilt 2026-09-28) has the same
RTL and the same timing (WNS +1.316 ns, WHS +0.016 ns). The repeatability
campaign (§11) runs on `build/`.

---

## 3. Method

### 3.1 Programs (`sw/SoC/examples/`)

| Program | What it runs | Data placement |
|---|---|---|
| `ae_opt` | AE on the 8 golden windows compiled into the binary | all BRAM |
| `ae_opt_ddr` | same code as `ae_opt` | network + 8 windows linked into DDR3 (`ae_common/ae_ddr.ld`) |
| `ae_ride` | AE over every window of all 20 rides, at any hop | rides in DDR3 (loaded by GDB); network in DDR3 (`WEIGHTS=ddr`) or BRAM (`WEIGHTS=bram`) |
| `mem_lat` | cycles per load/store for BRAM and each DDR case | BRAM buffer, 1 MiB DDR3 regions |
| `ddr_memtest` | functional DDR3 test through the CPU | 4 MiB DDR3 region |

Code, stack and activations are always in BRAM.

### 3.2 Workload and verification

- Dataset: `~/maintenance_prediction/data/FHI.npz` rides 1-10 (healthy) and
  `FHI-BREAK.npz` rides 1-10 (faulty): 228,515 samples × 3 axes, Q2.14 int16,
  1.37 MB. Windows of 208 samples start every *hop* samples within a ride.
- Per window: `extract_features()` (one pass over 208×3 samples, 21 fixed-point
  features), `infer()` (integer AE 21→32→2→32→21, int12 weights, int32
  accumulators), score = Σ|reconstruction − features|.
- Expected results: `golden.h` (8 windows) and, for whole rides,
  `sw/host/ae_ride_blob.py`. It calls the reference's own window slicing,
  `fixed_features` and `int_forward`, after checking that the reference network
  is identical to `weights_i12.h`. The device compares every score and counts
  mismatches.
- Cycles: `mcycle` read around `extract_features()` and around `infer()`,
  averaged over all windows. Loop overhead and score comparison are excluded,
  as in the Nexys baseline.

### 3.3 Repeatability

The full matrix was run twice on the cached bitstream (before and after the
other two). All results agree to within 2 cycles per window. Hop 10 and hop 104
give per-window costs within 0.1% of each other.

---

## 4. Main result: profiling matrix

### 4.1 Whole dataset, hop 104 (2,166 windows, `ae_ride`)

| DDR3 path | Network | Feature | Inference | **Total/window** | min / max | vs BRAM |
|---|---|---|---|---|---|---|
| — (BRAM control, `ae_opt`) | BRAM | 103,419 | 63,813 | **167,232** | — | — |
| cached | BRAM | 106,197 | 63,827 | **170,024** | 168,650 / 171,565 | +1.7% |
| cached | DDR3 | 106,203 | 70,566 | **176,769** | 175,391 / 178,327 | +5.7% |
| uncached | BRAM | 116,163 | 63,827 | **179,990** | 178,605 / 181,526 | +7.6% |
| uncached | DDR3 | 116,168 | 96,576 | **212,744** | 211,294 / 214,445 | +27.2% |
| cache bypassed | BRAM | 121,174 | 63,827 | **185,001** | 183,629 / 186,532 | +10.6% |
| cache bypassed | DDR3 | 121,178 | 109,487 | **230,665** | 229,168 / 232,408 | +37.9% |

All 2,166 scores match in every row. Hop 10 on the cached bitstream (network in
DDR3): 22,446 windows, 106,100 + 70,565 = **176,665** cycles/window, all 22,446
scores matching.

### 4.2 Golden windows (8 windows, network and windows in DDR3, `ae_opt_ddr`)

| DDR3 path | Feature | Inference | Total/window | vs BRAM |
|---|---|---|---|---|
| — (`ae_opt`, all BRAM) | 103,419 | 63,813 | 167,232 | — |
| cached | 105,931 | 70,552 | 176,483 | +5.5% |
| uncached | 116,014 | 96,569 | 212,583 | +27.1% |
| cache bypassed | 121,025 | 109,469 | 230,494 | +37.8% |

### 4.3 Cost per DDR3 load, from the AE

Feature extraction loads 624 input samples per window; inference loads 1,646
network values (1,472 weights, 87 biases, 87 multipliers). Dividing each
stage's increase over BRAM by its load count:

| DDR3 path | per input-sample load | per network load |
|---|---|---|
| uncached | +20.4 cycles | +19.9 cycles |
| cached | +4.5 cycles | +4.1 cycles |
| cache bypassed | +28.5 cycles | +27.7 cycles |

These agree with the microbenchmark (§5.2: uncached +21.2, cache hit +5.1).
The in-order pipeline hides a little of the latency in the real code.

---

## 5. Memory latency microbenchmark (`mem_lat`)

### 5.1 Raw results, cycles per access

Unrolled runs of single 32-bit accesses. The loop overhead is included and is
the same in every row.

| Access | uncached | cache bypassed | cached |
|---|---|---|---|
| BRAM load (reference) | 12.9 | 12.9 | 12.9 |
| BRAM store (reference) | 9.0 | 9.0 | 9.0 |
| DDR load, line resident | 34.1 | 42.1 | **18.0** |
| DDR load, line absent, clean victim | 34.1 | 42.2 | **24.0** |
| DDR load, line absent, dirty victim | 34.1 | 42.2 | **25.5** |
| DDR store, line resident | 26.8 | 34.6 | **12.0** |
| DDR store, line absent | 26.8 | 34.6 | **15.5** |
| DDR load of lines just written by store misses | 34.1 | 42.2 | **18.0** |
| DDR sequential loads, 4 B stride, 1 MiB | 34.1 | 42.2 | **18.8** |

### 5.2 Derived latencies (load, relative to BRAM)

| Path | extra cycles | extra time at 20 MHz |
|---|---|---|
| cached, hit | +5.1 | 255 ns |
| cached, miss (clean victim) | +11.1 | 555 ns |
| cached, miss (dirty victim) | +12.6 | 630 ns |
| uncached | +21.2 | 1.06 µs |
| cache bypassed | +29.2 | 1.46 µs |

Observations:

- **Store misses allocate.** Reading lines just written by store misses costs the
  same as a hit. A store miss costs the CPU only +3.5 cycles over a store hit:
  the write is acknowledged before the line fill completes.
- **Write-backs are almost free.** A dirty victim adds 1.5 cycles to a miss.
- **A cache miss is cheaper than an uncached access** (24.0 vs 34.1). Both cross
  to ui_clk and back through the same clock converter and MIG. The uncached path
  also goes through the 32→128 width converter and makes a narrow 32-bit
  transfer into the 128-bit MIG port, whereas the cache fetches whole lines.
  (This is an explanation, not separately measured.)
- **Sequential streaming** from DDR costs 18.8 cycles per word: one miss per
  8 words ((7 × 18.0 + 24.0) / 8 = 18.75).
- **Why the dataset size barely matters:** a window spans 1,248 B = 39 lines.
  Even if every line misses, that is ~6 extra cycles × 39 ≈ 230 cycles per window,
  0.1% of the window cost. The DDR overhead that remains with the cache is the
  hit latency (+4-5 cycles per load), not the misses.

---

## 6. Findings

### 6.1 The cache recovers almost all of the DRAM penalty

In the Stage 1 system (network and data in DDR3) the cache cuts the overhead
from +27.2% (uncached) to +5.7%. With the network kept in BRAM (the placement
the original thesis-plan matrix assumed) it cuts +7.6% to +1.7%. Inference is the
part most sensitive to placement: it makes 1,646 loads per window against 624
for the features, and its loads come in dependent chains of multiply-accumulates.

### 6.2 AxCACHE decides whether the System Cache caches at all

The first cache build cached nothing and was **slower than no cache**
(230,665 vs 212,744 cycles/window). The CV32E40P's AXI bridge
(`hw/units/custom_axi_from_mem/custom_top_wrapper.sv`) assigns `slv_aw_cache =
m_axi_awcache` and `m_axi_awcache = axi_req.aw.cache`, which is fed from
`slv_aw_cache`. This wire loop has no driver and resolves to AxCACHE = 0000
(device, non-bufferable). The System Cache passes non-modifiable transactions
through, adding its own latency (+8 cycles per access, §5.1). The DDR3 channel
wrapper now drives the cache's AxCACHE with 4'b1111 (write-back, read- and
write-allocate). That is safe because DDR3 is plain memory and every master
(CPU, debug module, JTAG-to-AXI) reaches it through this one cache. The loop in
the bridge is still there; it is a bug in a shared unit.

### 6.3 Real-time margin

The sensor samples at 208 Hz: one sample every 4.808 ms = 96,154 cycles at
20 MHz. A hop of *h* samples gives *h* × 96,154 cycles per window, so the
smallest real-time hop is ⌈cycles/window ÷ 96,154⌉:

| Configuration | cycles/window | min hop | load at hop 10 | load at hop 104 |
|---|---|---|---|---|
| all BRAM | 167,232 | 2 | 17% | 1.7% |
| cached, network in BRAM | 170,024 | 2 | 18% | 1.7% |
| cached, network in DDR3 | 176,769 | 2 | 18% | 1.8% |
| uncached, network in BRAM | 179,990 | 2 | 19% | 1.8% |
| uncached, network in DDR3 | 212,744 | 3 | 22% | 2.1% |

This covers compute only. The data is preloaded into DDR3; getting live samples
into DDR (the input path) is not part of these numbers. Literal hop 1 remains out
of reach for every Stage 1 configuration: a whole window needs 1.7-2.2 times the
96,154-cycle budget (inference alone, 64,000-71,000 cycles, would fit).

### 6.4 The CPU, not the memory, bounds the workload

`ae_ride` reads `minstret` next to `mcycle`, so each stage also reports
instructions retired and CPI (hop 104, 2,166 windows, cached bitstream):

| Network in | stage | instructions/window | cycles/window | CPI |
|---|---|---|---|---|
| DDR3 | feature extraction | 21,656 | 106,201 | 4.90 |
| DDR3 | inference | 12,202 | 70,566 | 5.78 |
| DDR3 | total | 33,858 | 176,767 | 5.22 |
| BRAM | feature extraction | 21,656 | 106,200 | 4.90 |
| BRAM | inference | 12,194 | 63,832 | 5.23 |
| BRAM | total | 33,850 | 170,032 | 5.02 |

Cycle counts agree with §6.3 to within 8 cycles, so the extra counter reads do
not disturb the measurement. Instruction counts vary by under 0.6% between
rides (data-dependent branches only). Even with everything in BRAM the core
needs about 5 cycles per instruction: instructions are fetched from BRAM over
the shared MBUS crossbar, not from a tightly coupled memory. Moving the network
to DDR3 raises inference CPI only from 5.23 to 5.78. At ~5 cycles per
instruction, a load that costs +4 cycles in DDR3 is
a small fraction of a window's ~170k cycles. Faster memory alone cannot close
the gap to hop 1. That is the motivation for Stage 2: take compute off the core.

---

## 7. Area and timing

### 7.1 Utilization per build (placed)

| Build | Slices (of 8,150) | LUTs* (datasheet: 20,800) | FF | BRAM36 (of 50) | DSP |
|---|---|---|---|---|---|
| before this work (with CDMA, no DDR) | — | 14,330 | — | 21 | 5 |
| no CDMA, no DDR | — | 12,298 | — | 18.5 | 5 |
| uncached DDR3 | 7,199 (88.3%) | 19,577 | 18,458 | 18.5 | 5 |
| cache bypassed | 7,608 (93.4%) | 22,335 | 19,608 | 29.5 | 5 |
| cached | 7,626 (93.6%) | 22,334 | 19,597 | 29.5 | 5 |

\* Physical LUT6 sites (logic + LUTRAM + SRL). The cache builds use
**22,334, i.e. 107% of the 20,800 LUTs the XC7A35T datasheet specifies**. The
design still places and routes. The part is and stays `xc7a35ticsg324-1L`, but
Vivado's model of that part contains 8,150 slice sites (32,600 LUT sites), the
capacity of the XC7A50T, which shares the same die, and the placer uses all of
them. Vivado's own part properties show this (`get_property <p> [get_parts ...]`):
xc7a35t `SLICES=8150 LUT_ELEMENTS=20800`, xc7a50t `SLICES=8150
LUT_ELEMENTS=32600`. The routed design uses 7,626 of the 8,150 slice sites, spread
over all six clock regions. It raised no over-utilization warning or DRC error, wrote the
bitstream, and the bitstream passes every test on the board. This relies on
tool behaviour the datasheet does not guarantee. Staying within 20,800 would
mean removing ~1,550 LUTs, e.g. the PLIC (916) and both PBUS timers (580).

### 7.2 Per block, cached build (placed)

| Block | LUTs | of which LUTRAM / SRL | FF | BRAM36 |
|---|---|---|---|---|
| DDR3 channel | 9,792 | 820 / 1,656 | 8,651 | 11 |
|   MIG 7 Series | 5,867 | 450 / 214 | 5,084 | 0 |
|   System Cache | 3,452 | 92 / 1,442 | 2,080 | 11 |
|   clock converter 128 bit | 474 | 278 / 0 | 1,486 | 0 |
| rv_socket | 6,100 | 0 / 0 | 3,523 | 0 |
|   CV32E40P | 4,340 | 0 / 0 | 2,117 | 0 (5 DSP) |
|   debug module | 1,743 | 0 / 0 | 1,398 | 0 |
| PBUS (UART, 2 timers, GPIO, crossbar, converters) | 1,781 | 132 / 60 | 2,676 | 0 |
| MBUS crossbar | 1,740 | 0 / 23 | 1,033 | 0 |
| PLIC | 916 | 0 / 0 | 558 | 0 |
| JTAG-to-AXI master | 672 | 176 / 2 | 1,670 | 2.5 |
| CLINT | 549 | 0 / 0 | 370 | 0 |
| debug hub + VIO | 577 | 24 / 0 | 998 | 0 |
| BRAM_0 controller | 214 | 4 / 1 | 110 | 16 |

The width converter the cache replaced was 715 LUTs (synthesis).
System Cache limits found: the minimum size is 32 KiB, an internal data width
below the 128-bit M0 width fails synthesis inside the IP, and both transaction
queues have a minimum of 16.

### 7.3 Timing (routed)

| Build | WNS (setup) | WHS (hold) | failing hold endpoints |
|---|---|---|---|
| uncached | +1.316 ns | −0.093 ns | 3 |
| cache bypassed | +1.316 ns | −0.346 ns | 23 |
| cached | +1.316 ns | −0.355 ns | 3 |
| cached, clock-gate fix (`build_step0_clockgate_fix`, current `build/`) | +1.316 ns | **+0.016 ns** | **0** |

Setup is met on every clock: clk_20 +10.7 ns, ui_clk +3.7 ns, clk_200 +2.2 ns;
the overall WNS of +1.316 ns is inside the MIG PHY.

Every hold failure is a path **into the CV32E40P** (from the MBUS crossbar, the
CLINT or the PLIC), with 1.7-3.3 ns of clock skew. The core is built with
`cv32e40p_sim_clock_gate.sv` (a latch and an AND gate in fabric, marked
"must not be used for FPGA synthesis"), so its clock passes through a LUT and a
second BUFG and arrives ~1.2 ns late. Vivado reports this as TIMING-14 "LUT on
the clock tree". The same issue existed before any DDR work (−0.175 ns on the
CLINT path). All tests pass on every build, but the violations are at the fast
process corner, so the margin was not guaranteed. **Fixed on 2026-09-25**
(`1e0e743`): `fetch_sources.sh` swaps a pass-through `cv32e40p_clock_gate` into
the core, and the core IP is rebuilt. The cached build then meets hold
(+0.016 ns, 0 failing endpoints), TIMING-14 is gone and `ae_opt` still gives
167,232 cycles bit-exact. The matrix in §4 was measured before the fix, on the
three builds above.

---

## 8. Deviations from the thesis plan

| Plan (Nexys A7-100T) | Built (Arty A7-35T) | Why |
|---|---|---|
| DDR2 128 MiB, MIG 7 Series | DDR3L 256 MiB, MIG 7 Series | board change |
| CDMA double-buffering (S1.2) and the "DDR + CDMA" matrix row | not done; CDMA removed | its LUTs were needed for the cache; decision in `DDR3_PLAN.md` |
| UART-streamed input on this board | not ported; Nexys number (182,756 cycles, BRAM) kept as reference | whole dataset preloaded into DDR3 instead |
| matrix rows with the network in BRAM | the Stage 1 system keeps the network in DDR3 too; network-in-BRAM rows kept as comparison | owner's choice: everything the workload uses lives in DRAM |

---

## 9. Known issues and limitations

- Hold timing (§7.3): fixed on 2026-09-25 (core clock gate replaced by a
  pass-through); the earlier builds in §2 still carry the violation.
- LUT usage (§7.1) exceeds the XC7A35T datasheet figure; it relies on Vivado
  placing onto the shared XC7A50T die.
- AxCACHE loop in `custom_axi_from_mem` (§6.2): worked around in the DDR3
  wrapper, not fixed at the source.
- `.bss` is never zeroed by the startup code; programs initialise their globals
  explicitly.
- Measurements are cycle counts at 20 MHz, not power or energy.
- The input path from a live sensor is not measured; data is preloaded over JTAG.
- Loading the 1.4 MB dataset over JTAG takes ~20 s (GDB `restore`).

---

## 10. Reproducing the results

```bash
# every shell
source /tools/Xilinx/Vivado/2024.2/settings64.sh
export PATH=/opt/riscv32/bin:$PATH
cd ~/simplyv_ddr && source settings.sh embedded arty_a7_35t

# hardware (only if rebuilding; ~45 min). Kept builds: hw/xilinx/build_step*/
make xilinx

# program a bitstream (OpenOCD must not hold the cable)
pkill -x openocd; sleep 3
B=hw/xilinx/build_step3_cache_axcache      # or build_step2_nocache, build_step3_cache
XILINX_BITSTREAM=$B/simplyv.bit XILINX_PROBE_LTX=$B/simplyv.ltx make -C hw/xilinx program_bitstream
make -C hw/xilinx ddr3_test                # JTAG smoke test: expect 92/92
pkill -x hw_server

# software
make -C sw/SoC lib
for e in ae_opt ae_opt_ddr mem_lat ddr_memtest; do make -C sw/SoC/examples/$e; done
make -C sw/SoC/examples/ae_ride blob HOP=104          # dataset blob (Python reference venv)
make -C hw/xilinx openocd_run &                       # wait for "Listening on port 3004"

# runs (UART output at 9600 baud on /dev/ttyUSB1)
make -C hw/xilinx gdb_run EXAMPLE=ae_opt
make -C hw/xilinx gdb_run EXAMPLE=ae_opt_ddr
make -C hw/xilinx gdb_run EXAMPLE=mem_lat
make -C sw/SoC/examples/ae_ride clean && make -C sw/SoC/examples/ae_ride WEIGHTS=ddr  && make -C sw/SoC/examples/ae_ride run HOP=104
make -C sw/SoC/examples/ae_ride clean && make -C sw/SoC/examples/ae_ride WEIGHTS=bram && make -C sw/SoC/examples/ae_ride run HOP=104
```

The routed design can be inspected with
`vivado hw/xilinx/build/simplyv.runs/impl_1/simplyv_routed.dcp`: timing
summary, `report_timing -hold`, and the device view for the floorplan.

---

## 11. Repeatability (N = 30)

Every test was run 30 times on the current cached build (`build/`, clock-gate
fix, timing met) on 2026-10-05. The campaign driver and the statistics script
live in the Stage 2 repository, next to its board scripts:
`sw/host/campaign_dram.sh` and `campaign_stats.py`. The raw
UART and Vivado logs, the per-run table (`runs.csv`) and the full statistics
(`stats.md`) are in `~/riscv_co-processor/doc/figures/data/campaign/arty_ddr/`.

| Test | Runs | Result | Mean ± sample std over the 30 runs |
|---|---|---|---|
| bitstream load + MIG calibration + JTAG DDR3 test (`ddr3_test.tcl`, 92 words) | 30 | **30 / 30 PASS** | — |
| `ddr_memtest`, 4 MiB, two patterns | 30 | **30 / 30 PASS, 0 errors** | write 100,663,398 ± 0 cycles; read + check 248,303,871 ± 42 and 248,303,855 ± 34 cycles |
| `mem_lat` | 30 | 30 / 30 | every row identical in all runs (§5.1 values), except the store miss: 15.57 ± 0.05 (15.5-15.6) |
| `ae_opt` (all BRAM) | 30 | 30 / 30 bit-exact | 167,232 ± 0 cycles/window |
| `ae_opt_ddr` (network and windows in cached DDR3) | 30 | 30 / 30 bit-exact | 176,483 ± 0 cycles/window |
| `ae_ride`, whole dataset at hop 104 (2,166 windows, network in DDR3) | 30 | **30 / 30; 2,166 / 2,166 scores in every run** | 176,769 ± 0 cycles/window; fastest window 175,390 ± 1, slowest 178,324 ± 1 |

- **36 bitstream loads, 36 calibrations.** d1 loads the bitstream before every
  run; the CPU tests reload it before runs 1, 11 and 21. The MIG calibrated
  every time, and no DDR3 access ever failed or hung.
- **The cycle counts are reproducible to the cycle.** Averages over windows do not
  move at all between runs, and they equal the single-run numbers of §4 and §5.
  The only run-to-run differences are DRAM refresh collisions: ±42 cycles in a
  248-million-cycle memtest pass (2 × 10⁻⁷), ±1 cycle in the fastest and slowest
  ride window, and 0.1 cycle in one `mem_lat` row.
- The host stopped the campaign once (low memory during a parallel Vivado
  build, not a board fault) after d1 run 27; runs 28-30 and the CPU tests
  followed in a second session on the same bitstream.
