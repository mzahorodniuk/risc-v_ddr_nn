# DDR3 + cache on the Arty A7-35T

Goal: run the predictive-maintenance autoencoder (AE) on the plain CV32E40P
with its **weights and input data in external DDR3, reached through a system
cache**. The thesis is the infrastructure; the AE is only the workload that
exercises and measures it.

This file is the working plan for this repository. Update the status column
and the "Log" section as steps complete.

---

## 1. Target architecture

```
                ┌──────────────────────────── FPGA (xc7a35ticsg324-1L) ─────────────────┐
 USB-UART ◄────►│ UART ◄── PBUS ◄──┐                                                    │
 JTAG ─────────►│ debug module ────┤          ┌──► BRAM_0 64 KiB   code, stack  (0x0)    │
 (GDB/Vivado)   │ JTAG-to-AXI ─────┼──► MBUS ─┤    DMmem, PBUS, CLINT, PLIC             │
                │ CV32E40P ────────┘  20 MHz  └──► DDR3 channel wrapper  (0x1000_0000)  │
                │  instr + data                   ┌─────────────────────────────────┐   │
                │                                 │ System Cache   32 → 128-bit     │   │  20 MHz
                │                                 │ AXI clock conv 20 → 81.25 MHz   │   │
                │                                 │ MIG 7 Series (ctrl + PHY)       │───┼──► DDR3L 256 MiB
                │                                 └─────────────────────────────────┘   │
                └───────────────────────────────────────────────────────────────────────┘
```

Decisions already taken (do not reopen):

- **DDR + cache only.** No uncached-vs-DMA study.
- **CDMA is removed** (master and slave ports, AXI-Lite converter, PLIC line
  tied to 0). It is not needed when the CPU reads DDR through the cache, and
  its ~1,200 LUTs are needed for the cache.
- **BRAM_0 stays** as boot memory: the core resets to address 0
  (`RV_SOCKET_BOOT_ADDRESS = 0`, `simplyv.sv`), DDR is unusable until the MIG
  has calibrated, and CV32E40P has no internal cache. Code and stack stay in
  BRAM; only AE data and weights go to DDR.
- **PLIC stays** unless the cache does not fit (a UART RX interrupt is the
  fix for the input overrun seen on the Nexys).
- **Cache in the 20 MHz domain, before the clock converter**, so hits never
  cross clocks. The cache also does the 32 → 128-bit width conversion; 128 bit
  is the MIG's native width and Digilent's `.prj` default.
- **Follow the upstream DDR4 class structure** (advisor's request): the DDR4
  flow is the template for *where* things go; MIG 7 Series specifics come
  from Digilent's `.prj` and the earlier Nexys DDR2 attempt.

Terminology for the write-up: BRAM here is on-chip SRAM on the shared MBUS
crossbar, **not** a true TCM (no direct core port), which is why the core runs
at about 5 cycles per instruction (measured with `minstret` in `ae_ride`: 4.90
for feature extraction, 5.23-5.78 for inference; `STAGE1_RESULTS.md` §6.4).

---

## 2. Facts established (verified, not assumed)

### Board and toolchain

| Item | Value |
|---|---|
| Board | Digilent Arty A7-35T, JTAG IDCODE `0x0362D093` (read from the board) |
| Part / board part | `xc7a35ticsg324-1L` / `digilentinc.com:arty-a7-35:part0:1.1` |
| Resources | 20,800 LUT, 50 BRAM36, 90 DSP |
| DRAM | DDR3L Micron MT41K128M16, 256 MiB, 16-bit |
| Vivado | 2024.2 at `/tools/Xilinx/Vivado/2024.2` (not on PATH by default) |
| RISC-V GCC | `/opt/riscv32/bin` |
| OpenOCD | `/usr/local/bin/openocd` |
| UART | `/dev/ttyUSB1`, 9600 baud (PBUS at 10 MHz upstream default); stable path `$XILINX_UART_DEV` |
| USB serial | Arty A7-35T `210319754174`; a Nexys A7-100T `210292B065FF` is also on the bench (set in `settings.sh`) |

### Digilent MIG project file

`/tools/Xilinx/Vivado/2024.2/data/boards/board_files/arty-a7-35/E.0/1.1/mig.prj`
— identical to the Arty A7-100T one except `TargetFPGA`.

```
MemoryDevice   DDR3_SDRAM/Components/MT41K128M16XX-15E
TimePeriod     3077 ps  (325 MHz memory clock)   PHYRatio 4:1 -> ui_clk 81.25 MHz
InputClkFreq   99.997 MHz   SystemClock Single-Ended   ReferenceClock No Buffer
C0_S_AXI_DATA_WIDTH 128   C0_S_AXI_ID_WIDTH 4   C0_S_AXI_SUPPORTS_NARROW_BURST 0
```

Changes needed in our copy:

- `SystemClock` → *No Buffer*, fed `clk_100` from `xlnx_clk_wiz` (pin E3 already
  feeds the clock wizard and cannot be buffered twice)
- 200 MHz reference clock from a new `xlnx_clk_wiz` output (`clk_200`)
- `C0_S_AXI_ID_WIDTH` 4 → 5, to match MBUS
- `C0_S_AXI_SUPPORTS_NARROW_BURST` 0 → 1, since the CPU issues `sb`/`sh`
- data width stays 128
- (also) `ModuleName` → `xlnx_ddr3_mig`, and the `<System_Clock>` pin entry
  (E3) is dropped, as *No Buffer* project files carry none

Generated MIG ports (from the step-1 stub): `ddr3_*` pins as listed in step 2,
`sys_clk_i`, `clk_ref_i`, `sys_rst` (active low), `ui_clk`, `ui_clk_sync_rst`,
`mmcm_locked`, `aresetn`, `init_calib_complete`, `device_temp[11:0]`,
`ui_addn_clk_0..4` (usable for the fallback clocking), `app_sr/ref/zq_*`, and
AXI4 `s_axi_*` with a 28-bit address, 128-bit data and 5-bit ID.

### Current build (steps 3+4 done: DDR3 + System Cache on MBUS, config-flow generated)

```
Slices 7,635 / 8,150 (93.7%)   "Slice LUTs" 22,321 (107.3%, see note)   FF 19,595
BRAM 29.5/50   DSP 5/90   BUFGCTRL 10
WNS +1.316 ns
WHS +0.016 ns, 0 failing endpoints (clock-gate fixed, see below)
```

Bitstreams kept (gitignored): `hw/xilinx/build_step2_nocache/`,
`hw/xilinx/build_step3_cache/` (cache bypassed, AxCACHE=0),
`hw/xilinx/build_step3_cache_axcache/` (last build with the sim clock gate;
kept as the hold-violation reference), `hw/xilinx/build_step0_clockgate_fix/`
(current). Program one with
`XILINX_BITSTREAM=<dir>/simplyv.bit XILINX_PROBE_LTX=<dir>/simplyv.ltx make -C hw/xilinx program_bitstream`.

**Note on "Slice LUTs" over 100%:** the cache builds use 22,334 physical LUT
sites, more than the 20,800 of the XC7A35T datasheet. (An earlier version of this
note blamed LUT-function counting; that was wrong.) They place and route because
Vivado's xc7a35t model exposes 8,150 slices = 32,600 LUT sites, the capacity of
the XC7A50T, which shares the die. There is no over-utilization warning or DRC
error, and the bitstream works on the board. This relies on tool behaviour the
datasheet does not guarantee; see `doc/STAGE1_RESULTS.md` §7.1. The step-3
"does not fit" verdict compared against the datasheet 20,800 and did not know
this.

Step 2 build (DDR3, no cache):

```
LUTs 19,577 / 20,800 (94.1%)   Slices 7,199 (88.3%)   FF 18,458   BRAM 18.5/50   DSP 5/90
MMCM 2 (clk_wiz + MIG)   PLL 1 (MIG)   BUFG 11   IDELAYCTRL 1
WNS +1.316 ns (clk_20 +13.468, ui_clk +3.139, clk_200 +1.961)
WHS -0.093 ns, 3 endpoints, all clk_20 -> CV32E40P:
  mbus_xbar .../gen_master_slots[4].reg_slice_mi/r.r_pipe/m_payload_i_reg[10]
      -> cv32e40p .../load_store_unit_i/rdata_q_reg[10]               -0.093
  clint .../u_mtimecmp_low0/q_reg[8] -> .../int_controller_i/irq_q_reg[7]   -0.045
  mbus_xbar .../gen_master_slots[3].reg_slice_mi/r.r_pipe/m_payload_i_reg[26]
      -> cv32e40p .../prefetch_buffer_i/fifo_i/mem_q_reg[1][26]        -0.001
```

Synthesis breakdown of the DDR3 wrapper: MIG 6,267, width converter 32→128 715,
128-bit clock converter 536 (7,519 LUTs in total).

**Root cause of every clk_20 hold violation (including the pre-existing CLINT
one), fixed 2026-09-25:** the core was built with `cv32e40p_sim_clock_gate.sv`
(fetched by `hw/units/custom_cv32e40p/fetch_sources.sh`), whose header says it
must not be used for FPGA synthesis. It was a latch plus an AND gate in
fabric: clk_20 BUFG → LUT2 (`core_clock_gate_i`) → a second BUFG. The core's
clock therefore arrived ~1.2 ns after the rest of clk_20 (clock path skew
+1.68 ns), and every path from MBUS or CLINT into the core needed ≥1.7 ns of
routing to meet hold. The router padded most of them. The methodology DRC
flagged it as TIMING-14 "LUT on the clock tree". (Measured before the fix: the
first cache build had 23 failing endpoints, worst -0.346 ns; the last build
with the sim clock gate had 3, worst -0.355 ns.)

The owner decided on 2026-09-24 not to fix this for now, then reversed that
2026-09-25 and had it done in both `simplyv_ddr` and `riscv_co-processor`
(Stage 2's copy of the same core). The fix: `hw/units/custom_cv32e40p/assets/cv32e40p_fpga_clock_gate.sv`
(same module/ports, `assign clk_o = clk_i;`, a pass-through as PULP does on
Xilinx) is swapped into `rtl/` by `fetch_sources.sh` right after the copy
loop, then the core IP (`clean_ips/custom_cv32e40p.xci`) and full bitstream
are rebuilt. Result: WHS -0.355 ns → **+0.016 ns**, 0 failing endpoints,
BUFGCTRL 11 → 10, TIMING-14 gone. On the board: `hello_world` reaches
`_exit_wfi_ok`; `ae_opt` still gives 167,232 cycles, bit-exact.

Step 0 build (no CDMA, no DDR): LUTs 12,298 (59.1%), BRAM 18.5, WNS +12.305 ns,
WHS -0.168 ns (CLINT `u_mtime_high/q_reg[4]` → `irq_q_reg[7]` only).

Before step 0 (commit `fbc2659`): LUTs 14,330 (68.9%), BRAM 21, WNS +10.048 ns,
WHS -0.175 ns on the same CLINT path (`q_reg[16]`).

The hold path is pre-existing: the same CLINT → `irq_q` path fails on the
Nexys A7-100T too. It is only exercised by the CLINT timer interrupt.

### LUT budget (per block, from the Nexys DDR2 build — same RTL)

```
rv_socket 6,104   DDR2 MIG+clkconv 5,192   MBUS xbar 2,521   PBUS 1,417
PLIC 919   CDMA 866 + axi4-to-lite 338   sys_master 674   CLINT 553
dbg_hub+VIO 576   BRAM 215
```

Expected with DDR3 + cache and no CDMA: ~19,800-21,300 LUTs, which is tight.
Measured after step 0: removing CDMA saved 2,032 LUTs (not ~1,200), because the
MBUS crossbar also lost one slave and one master port. That lowers the estimate to
~18,300-19,800.
Measured after step 2: 19,577 placed LUTs already, without the cache. The cache
replaces the 715-LUT width converter, which leaves roughly 1,900 LUTs for it
(1,223 free + 715). That is very likely not enough for a 32 KiB System Cache, so
expect to use the trim list below in step 3 (the PLIC alone is ~920).

If the design does not fit, trim in this order:

1. cache 32 → 16 KiB (**not possible**: 32 KiB is the System Cache v5.0 minimum)
2. remove the PLIC
3. remove the PBUS timers and GPIO

Step-3 measurements (post-synthesis, from the step-2 build unless noted):

```
System Cache 32 KiB, 128-bit, tag/LRU in BRAM (OOC)   3,707 LUT  11 BRAM36
  (tag/LRU in LUTRAM: 3,852; 1,618 LUTs are SRLs in either case)
PLIC 978   TIM_0 296   TIM_1 296   GPIO in 125   GPIO out 64
PBUS xbar 226   axi4-to-lite 406   PBUS clk conv 400   UART 101
MBUS xbar 1,929   debug module 1,836   CV32E40P 4,477   jtag_axi 700
MIG 4 bank machines 6,267  ->  2 bank machines 5,991 (OOC)
```

Budget from the placed step-2 build (19,577) — **superseded, this arithmetic was
wrong** (it treats the LUT function count as a hard cap; see the note under
"Current build"). Actual result with the cache, nothing trimmed: 93.6% of slices.

```
+ cache 3,707 - width converter 715           22,569  108%
- PLIC                                        21,591  104%
- timers, GPIO, part of PBUS xbar            ~20,710  99.6%
- MIG 2 bank machines                        ~20,430  98.2%
- jtag_axi (loses ddr3_test / jtag2axi load) ~19,730  94.9%
```

### Where things live in the tree

| Thing | Location |
|---|---|
| IP build flow | any `hw/xilinx/ips/embedded/<name>/config.tcl` is built and imported automatically (`hw/xilinx/make/environment.mk`, `find_ip_dirs`) |
| Template wrapper | `hw/xilinx/rtl/wrappers/ddr4_channel_wrapper.sv` (cache → clk conv → MIG, `ENABLE_CACHE` param) |
| Template cache IP | `hw/xilinx/ips/hpc/xlnx_system_cache_ddr4ch1/config.tcl` (512-bit, 250 MHz, 32 KiB) |
| Clock converter wrapper | `hw/xilinx/rtl/wrappers/axi_clock_converter_wrapper.sv` — has 32/64/512 cases only; **needs 128** + a `xlnx_axi_d128_clock_converter` IP |
| DDR in top level | DDR4 inside `` `ifdef HPC `` in `hw/xilinx/rtl/simplyv.sv`; DDR3 (`ddr3_channel_0_wrapper_u`) in its `` `else `` branch at the end of the file, ports and `ddr3_calib_led_o` in the `` `ifdef EMBEDDED `` port list |
| DDR3 wrapper | `hw/xilinx/rtl/wrappers/ddr3_channel_wrapper.sv`, port macro `hw/xilinx/rtl/headers/simplyv_ddr3.svh`, IPs `ips/embedded/xlnx_ddr3_mig`, `xlnx_axi_d128_clock_converter`, `xlnx_axi_dwidth_to128_converter` |
| DDR3 smoke test | `make -C hw/xilinx ddr3_test` (`hw/xilinx/scripts/utils/ddr3_test.tcl`; `DDR3_BASE`/`DDR3_SIZE` overridable) |
| CDMA / PLIC | CDMA under `` `ifdef HPC `` in `simplyv.sv` since step 0 (embedded ties its IRQ to 0); PLIC instantiated unconditionally |
| Config class template | `config/simply_config/peripherals/ddr4.py` — `config_ip()` writes `CACHE_BASEADDR/HIGHADDR` into `xlnx_system_cache_ddr4ch<N>/config.tcl` |
| Factory / board caps | `config/simply_config/factories/peripherals_factory.py`, `config/simply_config/general/env.py` (Arty lists no DDR4 channels) |
| Memory map | `config/configs/embedded/config_mbus.csv`; generated dump `config/memory_map.csv` |
| Boot memory | `BOOT_MEMORY_BLOCK` in `config/configs/common/config_system.csv` (accepts `BRAM_<n>`, `DDR4CH_<n>`) |

### Reusable pieces from the Nexys DDR2 attempt (`~/simplyv-plain`, uncommitted, never tested on hardware)

| File | Use here |
|---|---|
| `hw/xilinx/ips/embedded/xlnx_mig_7series/config.tcl` + `assets/mig_a7_ddr2.prj` | pattern for a `.prj`-driven MIG IP |
| `hw/xilinx/rtl/mig_ddr2_wrapper.sv` | clock-converter + `ui_clk_sync_rst`/`mmcm_locked` reset handling |
| `hw/xilinx/rtl/simplyv_ddr2.svh` | port-macro pattern (DDR3 pin set differs) |
| `hw/xilinx/scripts/utils/ddr2_test.tcl` + `ddr2_test` target in `make/utils.mk` | JTAG-to-AXI smoke test |
| `sw/SoC/examples/ddr_bench` | latency bench (drop the CDMA part) |

That tree uses the **old** config flow (`config_main_bus.csv`, scripts). This
tree uses the class-based flow from upstream PR 203, so copy the ideas, not
the config edits.

### Workload sources

- AE software: `~/simplyv-plain/sw/SoC/examples/{ae_common,ae_opt,ae_stream}`
- host feeder: `~/simplyv-plain/sw/host/ae_feed.py`
- Python reference / export: `~/maintenance_prediction`
- Thesis plan (Stage 1/2 context, all prior measurements): `~/simplyv-plain/doc/THESIS_PLAN.md`

Reference numbers (Nexys A7-100T, 20 MHz, BRAM only):

- `ae_opt`: 167,232 cycles/window, bit-exact
- `ae_stream`: 182,756 cycles/window over all 2,166 windows

---

## 3. Work plan

Each step ends with a gate that must pass before the next starts. Make one
local commit per completed step, or per coherent sub-step.

| # | Step | Status |
|---|---|---|
| 0 | Remove CDMA | done |
| 1 | MIG 7 Series IP alone | done |
| 2 | DDR3 wrapper, no cache, on the bus | done |
| 3 | System cache | done |
| 4 | Config-flow classes (`ddr3.py`) | done |
| 5 | AE with data and weights in DDR | done (`ae_opt_ddr`, `ae_ride` full dataset at hop 104 and 10); optional: cache hit/miss latency microbench |

### Step 0 — Remove CDMA

- `config_mbus.csv`: drop `CDMA` from `MASTER_NAMES` and `RANGE_NAMES` (and
  its clock-domain / base / width columns).
- `simplyv.sv`: remove the CDMA instance and `axi4_to_axilite_cdma` converter;
  tie `irq_cdma_to_plic` to `1'b0`. Check the masters array concat/generated
  interconnect still lines up.
- **Gate:** builds; LUTs drop ~1,200; `hello_world` passes on the board.

### Step 1 — MIG 7 Series IP alone

- `hw/xilinx/ips/embedded/xlnx_ddr3_mig/config.tcl` + `assets/mig_a7_35t_ddr3.prj`
  (Digilent file with the changes listed in §2).
- `hw/xilinx/ips/embedded/xlnx_clk_wiz/config.tcl`: add `clk_200` (VCO 1000
  MHz / 5). Keep existing outputs unchanged.
- **Gate:** IP generates and synthesizes out-of-context without errors.

### Step 2 — DDR3 wrapper on the bus, no cache

- `hw/xilinx/rtl/headers/simplyv_ddr3.svh` (or next to the ddr4 one): port
  macro — `dq[15:0]`, `dqs_p/n[1:0]`, `addr[13:0]`, `ba[2:0]`, `ras_n`,
  `cas_n`, `we_n`, `reset_n`, `ck_p/n`, `cke`, `cs_n`, `dm[1:0]`, `odt`.
  Top-level port names must match the `.prj` pin names (the MIG emits the pin
  constraints).
- `hw/xilinx/rtl/wrappers/ddr3_channel_wrapper.sv` modelled on the DDR4
  wrapper: `ENABLE_CACHE` param (0 now → 32→128 dwidth converter in its
  place), clock converter, MIG, reset from `~ui_clk_sync_rst & mmcm_locked`.
- `xlnx_axi_d128_clock_converter` IP + a 128 case in
  `axi_clock_converter_wrapper.sv`.
- `simplyv.sv`: DDR3 ports and instance under `` `ifdef EMBEDDED ``;
  `init_calib_complete` to a spare LED (and ideally a GPIO input bit) so
  calibration is visible.
- Memory range `DDR3CH_0` at `0x1000_0000`, width 28 (256 MiB). Hand-edit the
  generated files if the config classes are not ready yet; step 4 replaces
  that.
- Possible issue: MIG sys clock driven from an MMCM output may need
  `CLOCK_DEDICATED_ROUTE BACKBONE`. Fallback: let the MIG own the board clock
  and derive 20 MHz from `ui_addn_clk_*`.
- **Gate:**
  - timing report reviewed; any new hold violations understood
  - calibration LED on
  - JTAG-to-AXI smoke test: write/read patterns at the start, the end and
    power-of-two offsets across all 256 MiB, catching dead address/data lines

### Step 3 — System cache

- `hw/xilinx/ips/embedded/xlnx_system_cache_ddr3ch0/config.tcl` from the hpc
  one: `C_CACHE_SIZE 32768`, line 32 B, `C_FREQ 20`, S0 32-bit, M0 128-bit,
  base/high = DDR range.
- Wrapper `ENABLE_CACHE=1`.
- **Gate:**
  - fits (see trim order in §2)
  - smoke test passes through the cache
  - CPU memtest running from BRAM passes over DDR

### Step 4 — Config-flow classes

- `config/simply_config/peripherals/ddr3.py` modelled on `ddr4.py`: fixed
  clock domain, `IS_A_MEMORY`, `config_ip()` writing the cache address range.
- Register `DDR3CH` in `peripherals_factory.py`; add a DDR3 capability for
  `Arty-A7-35T-Master` in `env.py` (all other boards: none).
- Check the MBUS generator does not insert its own clock converter for the
  DDR range (the wrapper already has one).
- Check the linker template emits a DDR memory region and allows a `.ddr`
  data section.
- **Gate:** `make config` regenerates the hand-written step-2 edits
  identically; design still builds and runs.

### Step 5 — AE on DDR

- Port `ae_common`/`ae_opt`/`ae_stream` into `sw/SoC/examples/`, adapting to
  the renamed HAL macros of the new config flow.
- First confirm BRAM-only `ae_opt` reproduces **167,232 cycles**, which shows
  the 35T build is equivalent to the Nexys one.
- Put weights and input windows in DDR (`.ddr` section loaded by GDB, or a
  blob via `jtag2axi_load_binary.tcl` at `0x1000_0000`); code stays in BRAM.
- Measure cycles/window against the BRAM baseline; add a small cache hit/miss
  latency bench.
- **Gate:** scores bit-exact against the reference; numbers recorded in the Log.

---

## 4. How to build and run

```bash
# every new shell
source /tools/Xilinx/Vivado/2024.2/settings64.sh
source /tools/Xilinx/Vitis/2024.2/settings64.sh
export PATH=/opt/riscv32/bin:$PATH
cd ~/simplyv_ddr && source settings.sh embedded arty_a7_35t
export IP_SYNTH_JOBS=4                          # 4-core machine

make config                                      # regenerate from CSVs
make xilinx                                      # units + config + IPs + bitstream (~20 min)
make -C sw/SoC lib && make -C sw/SoC/examples/hello_world

make -C hw/xilinx program_bitstream
pkill -x hw_server                               # frees the JTAG cable; never pkill -f
make -C hw/xilinx openocd_run                    # background; wait for "Listening on port 3004"
make -C hw/xilinx gdb_run EXAMPLE=hello_world    # loads, runs to _exit_wfi_ok / _exit_wfi_error
```

Two boards are plugged in (Arty A7-35T and Nexys A7-100T). `settings.sh` pins
each board's USB serial (`XILINX_JTAG_SERIAL`), so `program_bitstream`,
`ddr3_test` and `openocd_run` reach the board named by `source settings.sh`
whatever the plug order. Use `$XILINX_UART_DEV` instead of `/dev/ttyUSBn`.
To run OpenOCD on both boards at once, give the second one its own port in
both places: `make -C hw/xilinx openocd_run GDB_PORT=3014` and
`make -C hw/xilinx gdb_run GDB_PORT=3014`. `pkill -x openocd` stops both
boards' OpenOCDs; `kill <pid>` stops just one.

Running unattended (no user terminal needed):

- Capture the UART with `stty -F /dev/ttyUSB1 9600 raw -echo` and
  `cat /dev/ttyUSB1 > uart.log`, started before `gdb_run`.
- Start OpenOCD with `setsid ... &`.
- Reports are in `hw/xilinx/build/simplyv.runs/impl_1/`
  (`*_timing_summary_routed.rpt`, `*_utilization_placed.rpt`).

Known quirks:

- `.bss` is **not zeroed** (no `.bss` output section, no clear loop in
  `startup.s`). Initialise every C global explicitly. **Do not fix this
  framework bug** unless it actually blocks the DDR/cache work; the explicit
  initialisation workaround is enough.
- The device prints `"\n\r"` line endings.
- `sw/SoC/lib/tinyio` is a submodule: `git submodule update --init sw/SoC/lib/tinyio`.
- DDR3CH_0 comes from `config/configs/embedded/config_mbus.csv` via
  `config/simply_config/peripherals/ddr3.py` (step 4); `make xilinx` / `make config`
  are safe again. The DDR3 ports and instance in `simplyv.sv` are guarded by
  `` `ifdef DDR3CH_0_HAS_CLOCK_DOMAIN ``, which the config flow defines because the
  range has its own clock domain (`DDR3CH_0_81`), so embedded boards without DDR3
  still build.
- **AxCACHE is 0000 on every CPU access.** `hw/units/custom_axi_from_mem/custom_top_wrapper.sv`
  assigns `slv_aw_cache = m_axi_awcache` and `m_axi_awcache = axi_req.aw.cache`
  (fed from `slv_aw_cache`): a wire loop with no driver, which resolves to 0
  (device, non-bufferable). The System Cache passes such transactions through
  uncached. `ddr3_channel_wrapper.sv` therefore drives the cache's S0 AxCACHE with
  `4'b1111` itself. The loop is a real bug in a shared unit and is left as is.
- `program_bitstream` can fail with `cs_server initialization` / "Invalid option
  value for hw_target" if run right after killing OpenOCD; wait a few seconds and
  retry.
- `simplyv.sv` always instantiates `bram_u_1` even without BRAM_1 in the map;
  the "BlackBox bram_u_1 unconnected pin" critical warnings are harmless.
- `program_bitstream` hangs at `program_hw_devices` while an OpenOCD from an
  earlier run still holds the cable. Stop OpenOCD first (`pkill -x openocd`),
  and if `hw_server` survives `pkill -x hw_server`, use `pkill -KILL -x hw_server`.
- The owner may keep `screen /dev/ttyUSB1 9600` attached; then `stty`/`cat` fail
  with "Device or resource busy". Do not kill it. Read its window with
  `screen -S <pid> -X hardcopy <file>`, or rely on GDB stopping at `_exit_wfi_ok`.
- A build rewrites
  `hw/units/custom_hls_conv_hbus/.../xkrnl_conv_hbus_hw.h`. Revert it with
  `git checkout -- hw/units/custom_hls_conv_hbus` and never commit it.

---

## 5. Repository rules

- Remote `origin` = `git@github.com:mzahorodniuk/risc-v_ddr_nn.git` (private):
  branch `nexys` of `~/simplyv_ddr_nexys` -> `main`. Remote `arty` =
  `~/simplyv_ddr` (Arty line, branch `arty-a7-35t`).
  **Never push**; the owner pushes.
- Local commits are encouraged: one per step or coherent sub-step.
- Commit style: `[area] Imperative summary` (at most 60 characters), e.g.
  `[hw/xilinx] ...`, `[config] ...`, `[sw/SoC/examples] ...`, `[doc] ...`. Body:
  up to 5 one-line `- ` bullets (at most 72 characters), then
  `Result: ...` with the hardware result, if any.
- **No co-author, "generated by", or tool attribution lines** in commits.

---

## 6. Log

- 2026-09-23 — Arty A7-35T bring-up: board retargeted from 100T, build fixes
  carried over, `hello_world` verified on hardware (`c637ed5`, `fbc2659`).
- 2026-09-24 — Stage 1 declared done by the owner; profiled and documented in
  **`doc/STAGE1_RESULTS.md`** (the reference for all Stage 1 numbers). The owner
  set the default system: network and input data in DDR3 behind the cache
  (`ae_ride WEIGHTS=ddr`, `ENABLE_CACHE=1`). Added `sw/SoC/examples/mem_lat`
  (cycles per access) and `ae_ride WEIGHTS=bram|ddr`. The full matrix was run on
  all three bitstreams and repeated on the cached one (identical to within 2
  cycles). Main figures: 176,769 cycles/window for the Stage 1 system (+5.7% over
  BRAM; uncached 212,744); load cost vs BRAM: hit +5.1, miss +11.1, dirty miss
  +12.6, uncached +21.2, cache bypassed +29.2 cycles. Store misses allocate, and
  write-backs are almost free.
- 2026-09-24 — Full dataset in DDR3 (`ae_ride`, cache bitstream). The owner
  asked for hop 10 as well as the Nexys hop 104. `sw/host/ae_ride.py`
  (run with `~/maintenance_prediction/.venv`) packs all 20 rides (FHI 1-10,
  FHI-BREAK 1-10, 228,515 samples) plus the expected score of every window.
  The scores come from the Python reference's own slicing, `fixed_features` and
  `int_forward`, after checking that `build()` reproduces `weights_i12.h`
  exactly; the 8 `golden.h` windows reappear with identical scores in the
  hop-104 export. `make -C sw/SoC/examples/ae_ride run HOP=<n>` loads the ELF
  and `restore`s the blob to `0x1010_0000`, and the device walks every window in
  place and compares every score.

  ```
  hop   windows   feature   inference   total/window   min/max           matching   wall
  104    2,166    106,203     70,566      176,769      175,390/178,324     2,166     41 s
   10   22,446    106,100     70,565      176,665      175,173/178,389    22,446    222 s
  ```

  Both bit-exact. The healthy rides average scores of 8,751-11,082 (hop 104)
  and the faulty ones 14,658-21,534, so they separate on the device. The ride
  is ~45x the cache, yet the cost is within 0.1% of the all-resident
  `ae_opt_ddr` (176,483) and +5.7% over BRAM, and the first (cold) window
  costs the same as the average. For this workload the miss penalty is
  negligible (a window spans only 39 lines of 32 B); the remaining DDR overhead
  is the ~4 extra cycles per load on hits. Nexys reference for comparison:
  `ae_stream` over UART 182,756 cycles/window (BRAM + ring copy).
- 2026-09-24 — **Steps 3 and 4 done.** Correction first: the 2026-09-23 "blocked"
  verdict was wrong. The trial build with `ENABLE_CACHE=1` and nothing trimmed
  placed and routed at 93.6% of slices; my budget had compared the LUT function
  count (which counts two packed LUT5s as two) against the 20,800 LUT sites.
  - Step 3: `xlnx_system_cache_ddr3ch0` (32 KiB, 2-way, 32 B lines, 20 MHz, S0 32 /
    M0 128 bit, exclusive off, tag/LRU in BRAM) replaces the width converter in
    `ddr3_channel_wrapper.sv`. The first build cached nothing: the CPU bridge sends
    AxCACHE=0000, which the System Cache passes through, so it only added latency
    (`ae_opt_ddr` 230,506 cycles/window, slower than uncached). Fixed by driving
    S0 AxCACHE=4'b1111 in the wrapper (see Known quirks). Gate on the board:
    `ddr3_test` PASS 92/92 through the cache, `ddr_memtest` PASS (4 MiB = 128x
    the cache: write 100.7 M cycles, read+check 248.3 M, uncached 116.3 M /
    264.3 M), `hello_world` OK. Timing: setup met; hold -0.355 ns over 3 core
    endpoints (clock gate, not fixed, owner's decision).
  - Step 4: `peripherals/ddr3.py` (fixed domain `DDR3CH_<n>_81`, IS_A_MEMORY,
    clock generator, `config_ip()` writes the cache range into
    `xlnx_system_cache_ddr3ch<n>/config.tcl`), `DDR3CH` in the factory and in
    MBUS's legal peripherals (embedded), `get_supp_ddr3_chs()` in `env.py`
    (Arty: [0]), `--ddr3_root` (= `ips/embedded`). `make config` regenerates the
    step-2 hand edits byte-for-byte (crossbar, interconnect, clock assignments,
    cache range) and adds: `DDR3CH_0_HAS_CLOCK_DOMAIN`, `_peripheral_DDR3CH_0_*`
    and `DDR3CH_0_FREQ_MHz` in `simplyv_conf.h`, the `DDR3CH_0` region in
    `memory.ld`, and the memory map row. No clock converter is inserted by MBUS
    (it is a single-clock crossbar). The final bitstream was built with
    `make xilinx` from the generated files.
  - AE, all bit-exact (8 golden windows, cycles/window):

    ```
                                    feature  inference   total    vs BRAM
    ae_opt      BRAM                103,419    63,813   167,232     -
    ae_opt_ddr  DDR, no cache       116,013    96,568   212,581   +27.1%
    ae_opt_ddr  DDR, cache bypassed 121,030   109,476   230,506   +37.8%
    ae_opt_ddr  DDR, cache working  105,931    70,552   176,483    +5.5%
    ```

    With the cache working, window 0 costs the same as the others because GDB's
    `load` writes the 13.6 KB through the cache (write-allocate), so all data is
    already resident: these are hit numbers, about +4 cycles per load against BRAM
    (uncached: about +20). Miss behaviour still needs a data set larger than the
    cache (the full ride) or an explicit eviction before the run.
- 2026-09-24 — AE on DDR3 without a cache, on the step-2 build (owner asked to
  test the network with its data in DRAM while step 3 is blocked). `ae_common`
  and `ae_opt` were copied verbatim from `~/simplyv-plain`; `ae_opt_ddr` is the
  same code, linked with `-fdata-sections` and `ae_common/ae_ddr.ld` so that the
  quantized weights, biases and multipliers plus the 8 golden input windows
  (13.6 KB) sit in DDR3 at `0x1000_0000` and GDB `load` writes them there.
  Code, stack, activations and expected outputs stay in BRAM. Results over the
  8 golden windows, both bit-exact:

  ```
                   feature   inference   total/window
  ae_opt (BRAM)    103,419     63,813     167,232   = Nexys reference, exactly
  ae_opt_ddr       116,013     96,568     212,581   +27.1%
  ```

  Feature extraction reads the 624 input samples once (+12,594 cycles).
  Inference reads ~1,650 weights, biases and multipliers (+32,755 cycles). Both
  work out to about **+20 cycles per DDR load** compared with BRAM, far less than
  the memtest loop suggested (its 111/252 cycles per word are mostly loop and
  call overhead).
- 2026-09-23 — (Superseded 2026-09-24, the budget was wrong.) Step 3 **blocked**. `xlnx_system_cache_ddr3ch0` (32 KiB, 2-way,
  32 B lines, 20 MHz, S0 32-bit, M0 128-bit, exclusive off, tag/LRU in BRAM)
  generates and synthesises out of context at 3,707 LUTs. With the trim list
  applied, the design still lands at ~99.6% LUTs (see the budget in §2): the
  16 KiB option does not exist, and the System Cache cannot be made smaller
  (internal data width 32/64 fails synthesis inside the IP, transaction queues
  have a 16/16 minimum). Needs an owner decision; nothing was trimmed yet. The
  cache IP config and the `with_cache` branch of `ddr3_channel_wrapper.sv` are
  in the working tree, uncommitted and not yet elaborated in a full build.
  Meanwhile `sw/SoC/examples/ddr_memtest` (`d60d86f`) passed on the step-2
  build: 0 errors, uncached ~111 cycles/word write, ~252 cycles/word read+check.
- 2026-09-23 — Step 2 done: DDR3 channel on MBUS at `0x1000_0000` (256 MiB),
  32→128 width converter → 128-bit clock converter → MIG, no cache. MIG
  `sys_clk_i` = `clk_100` and `clk_ref_i` = `clk_200` from `xlnx_clk_wiz`; the
  MMCM → MIG MMCM cascade placed and routed without needing
  `CLOCK_DEDICATED_ROUTE`. Calibration goes to LD0 green (F6). No GPIO bit was
  added: all 4 GPIO inputs are switches, so that would need an IP width change.
  Build: 19,577 LUTs (94.1%), WNS +1.316 ns, WHS −0.093 ns over 3 clk_20 → core
  endpoints. All three come from the CV32E40P fabric clock gate (see §2); two are
  new crossbar → core paths, the third is the known CLINT one. They are reviewed
  and understood, not fixed. On the board, `make -C hw/xilinx ddr3_test` gives
  **PASS, 92/92 words**: the first and last word, one word per address bit
  (offsets 0x4 … 0x8000000, all written before any read-back, so aliasing would
  show), and walking-1/walking-0 on all 32 data bits. Byte and halfword writes
  over the debug module's system bus merge correctly (`0x1122ab44`,
  `0xdeadbeef`). `hello_world` still stops at `_exit_wfi_ok` and prints
  "Hello World!".
- 2026-09-23 — Step 1 done: `xlnx_ddr3_mig` (from the adapted Digilent `.prj`)
  and `xlnx_clk_wiz` with a new `clk_200` output (CLKOUT4 divide 5, VCO
  1000 MHz; the existing outputs are unchanged) both generate and synthesise
  out of context with no errors or critical warnings. MIG OOC synthesis
  estimate: 6,267 LUTs, 5,238 FFs, 0 BRAM. That is more than the 5,192 placed
  LUTs of the DDR2 MIG + clock converter, so watch the budget in step 3. The IP
  is now built on every embedded `make xilinx`, but nothing instantiates it yet.
- 2026-09-23 — Step 0 done: CDMA removed from the embedded MBUS (4 masters,
  5 slaves). `simplyv.sv` keeps the CDMA block under `` `ifdef HPC `` instead of
  deleting it, because the HPC config still lists CDMA; embedded ties
  `irq_cdma_to_plic` to 0. Result: LUTs 14,330 → 12,298 (−2,032), BRAM 21 → 18.5,
  WNS +12.305 ns, WHS −0.168 ns (only the known CLINT → `irq_q` path). On the
  board, `hello_world` stops at `_exit_wfi_ok` and prints "Hello World!".
  `sw/SoC/examples/xlnx_cdma_examples` no longer builds for embedded, as expected
  (`CDMA_IS_ENABLED` is no longer generated). The CDMA IP is still synthesised
  (it sits in `ips/common`) but is not instantiated.
- 2026-09-25 — **Clock-gate fix done** (the owner reversed the 2026-09-24
  decision not to fix it). `hw/units/custom_cv32e40p/assets/cv32e40p_fpga_clock_gate.sv`
  (pass-through `cv32e40p_clock_gate`) is now swapped into `rtl/` by
  `fetch_sources.sh` in place of `cv32e40p_sim_clock_gate.sv`, right after the
  copy loop. Re-fetched, `clean_ips/custom_cv32e40p.xci` + full `make xilinx`
  rebuild. Result on the current (steps 3+4) build:

  ```
  WHS -0.355 ns -> +0.016 ns, 0 failing endpoints (was 3)
  BUFGCTRL 11 -> 10
  TIMING-14 gone from the DRC/methodology reports
  WNS unchanged: +1.316 ns
  ```

  On the board: `hello_world` reaches `_exit_wfi_ok` and prints "Hello World!";
  `ae_opt` still gives 167,232 cycles/window, bit-exact. Bitstream archived in
  `hw/xilinx/build_step0_clockgate_fix/`. Same fix applied the same way in
  `~/riscv_co-processor` (Stage 2's independent copy of the core); see its
  `doc/STAGE2_PLAN.md` Log for that repo's numbers.
- 2026-09-28 — **Board selection by USB serial.** A Nexys A7-100T was
  plugged in next to the Arty so the owner can work remotely without swapping
  cables. Both show up as "Digilent USB Device" (0403:6010). Vivado took
  `xilinx_tcf/Digilent/*` index 0 and OpenOCD matched only that description,
  so each picked whichever board enumerated first. hw_server lists the Arty
  first, so a Nexys config would have programmed the Arty. `settings.sh` now
  sets `XILINX_JTAG_SERIAL` per board and derives the hw_server target path
  and `XILINX_UART_DEV` from it. `openocd.cfg` passes it to `adapter serial`,
  and the GDB port can be overridden (`GDB_PORT`). Serials were confirmed by
  IDCODE: `210292B065FF` reads 0x13631093 (A7-100T), and `210319754174` was
  held by the Arty's running OpenOCD. Checked: OpenOCD on the Nexys with
  `GDB_PORT=3014` found the tap while the Arty's OpenOCD kept port 3004.
  Vivado resolved `.../Digilent/210292B065FF*` to `xc7a100t_0` with both
  boards connected. Same change in `~/riscv_co-processor`.
- 2026-10-16 — **Instructions and CPI in `ae_ride`.** The owner asked for
  `minstret`. `ae_kernel.h` gains `rd_minstret()`; `ae_ride` reads it next to
  `mcycle` at the three timing points and prints instructions and CPI per stage,
  per ride and in total. On the Arty (`build/` bitstream, hop 104, PASS
  bit-exact): network in DDR3 176,767 cycles/window (before: 176,769), 33,858
  instructions, CPI 5.22 (features 4.90, inference 5.78); network in BRAM
  170,032 cycles, 33,850 instructions, CPI 5.02 (inference 5.23). The earlier
  "6-10 cycles per instruction" was an estimate; corrected in §1 and in
  `STAGE1_RESULTS.md` §6.4.
