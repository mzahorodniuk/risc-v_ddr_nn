# DDR2 + cache on the Nexys A7-100T

Goal: port the finished Stage 1 system of `~/simplyv_ddr` (branch
`arty-a7-35t`: CV32E40P at 20 MHz, 32 KiB Xilinx System Cache, MIG 7 Series
DDR3L, `ae_ride` bit-exact at 176,767 cycles/window) to the **Nexys A7-100T**,
which has **DDR2** instead of DDR3L, and compare the two boards.

This file is the working plan for this repository. Update the status column
and the "Log" section as steps complete. `doc/DDR3_PLAN.md` and
`doc/STAGE1_RESULTS.md` describe the Arty system this port starts from; their
numbers are Arty numbers.

---

## 1. Target architecture

```
                ┌──────────────────────────── FPGA (xc7a100tcsg324-1) ──────────────────┐
 USB-UART ◄────►│ UART ◄── PBUS ◄──┐                                                    │
 JTAG ─────────►│ debug module ────┤          ┌──► BRAM_0 64 KiB   code, stack  (0x0)    │
 (GDB/Vivado)   │ JTAG-to-AXI ─────┼──► MBUS ─┤    DMmem, PBUS, CLINT, PLIC             │
                │ CV32E40P ────────┘  20 MHz  └──► DDR2 channel wrapper  (0x1000_0000)  │
                │  instr + data                   ┌─────────────────────────────────┐   │
                │                                 │ System Cache   32 → 128-bit     │   │  20 MHz
                │                                 │ AXI clock conv 20 → 81.25 MHz   │   │
                │                                 │ MIG 7 Series (ctrl + PHY)       │───┼──► DDR2 128 MiB
                │                                 └─────────────────────────────────┘   │
                └───────────────────────────────────────────────────────────────────────┘
```

Decisions already taken (do not reopen):

- **Separate clone** `~/simplyv_ddr_nexys`, branch `nexys`, created from
  `~/simplyv_ddr` `arty-a7-35t` at `b912b15` (remote `arty`). Not a worktree.
- **Nexys only** on this branch. The Arty system stays on `arty-a7-35t` in
  `~/simplyv_ddr`.
- **Same system otherwise:** cache, clock converter, clock wizard, wrapper
  clock/reset logic and all software are reused unchanged. Only hardware that
  is physically different (memory type, pins, address width, board
  constraints) changes.
- **Naming:** the config-flow peripheral keeps the name `DDR3CH_0` (CSV range,
  `config/simply_config/peripherals/ddr3.py`, generated
  `_peripheral_DDR3CH_0_*`, linker region in `ae_ddr.ld`, `ddr3_test` target,
  clock domain `DDR3CH_0_81`) to keep the diff small. Only the MIG IP, the
  port macro and the channel wrapper are renamed to DDR2. A rename of the rest
  can follow later as its own commit.
- **Programming the Nexys is allowed** for the board tests. It replaces the
  co-processor bitstream, so the W5500 Ethernet management is down until that
  is reprogrammed (see §4).

---

## 2. Facts established (verified, not assumed)

### Board and toolchain

| Item | Value |
|---|---|
| Board | Digilent Nexys A7-100T, USB serial `210292B065FF` |
| Part / board part | `xc7a100tcsg324-1` / `digilentinc.com:nexys-a7-100t:part0:1.0` (`settings.sh`) |
| Resources | 63,400 LUT, 135 BRAM36, 240 DSP |
| DRAM | DDR2 Micron MT47H64M16HR-25E, 128 MiB, 16-bit |
| Settings | `source settings.sh embedded nexys_a7_100t` → `BOARD=Nexys-A7-100T-Master` |
| UART | `$XILINX_UART_DEV` = `/dev/serial/by-id/usb-Digilent_Digilent_USB_Device_210292B065FF-if01-port0` |
| Other board | Arty A7-35T `210319754174` stays plugged in; give the Nexys OpenOCD `GDB_PORT=3014` |

### Digilent MIG project file

`/tools/Xilinx/Vivado/2024.2/data/boards/board_files/nexys-a7-100t/D.0/1.3/mig.prj`
uses the **same clocking as the Arty file**:

```
MemoryDevice   DDR2_SDRAM/Components/MT47H64M16HR-25E   DataWidth 16
TimePeriod     3077 ps  (325 MHz memory clock)   PHYRatio 4:1 -> ui_clk 81.25 MHz
InputClkFreq   99.997 MHz   SystemClock Single-Ended   ReferenceClock No Buffer
C0_S_AXI_ADDR_WIDTH 27   C0_S_AXI_DATA_WIDTH 128   C0_S_AXI_ID_WIDTH 4
C0_S_AXI_SUPPORTS_NARROW_BURST 0
```

So `xlnx_clk_wiz` (`clk_100`, `clk_200`), `xlnx_axi_d128_clock_converter`,
the System Cache, the clock domain `DDR3CH_0_81` and the wrapper's clock/reset
logic all carry over. The changes in our copy are the same four the Arty copy
got: `ModuleName` → `xlnx_ddr2_mig`, `SystemClock` → *No Buffer* with the
`<System_Clock>` (E3) entry dropped, `C0_S_AXI_ID_WIDTH` 4 → 5,
`C0_S_AXI_SUPPORTS_NARROW_BURST` 0 → 1.

DDR2 pins in the file (all SSTL18_II): `ddr2_addr[12:0]`, `ddr2_ba[2:0]`,
`ddr2_ras_n`, `ddr2_cas_n`, `ddr2_we_n`, `ddr2_ck_p/n[0]`, `ddr2_cke[0]`,
`ddr2_cs_n[0]`, `ddr2_odt[0]`, `ddr2_dm[1:0]`, `ddr2_dq[15:0]`,
`ddr2_dqs_p/n[1:0]`. DDR2 has **no `reset_n`**.

Do **not** reuse the `.prj` of the old `~/simplyv-plain` attempt: it came from
the 1.0 board file (300 MHz, 200 MHz input clock, 32-bit AXI). Its hold failure
was the clk_20 clock-gate bug, already fixed here by `1e0e743`.

### Current build (`hw/xilinx/build_nexys_ddr2/`, commits `24e4b6d`..`fe8616e`)

Vivado 2024.2, `make xilinx MAX_VIVADO_INSTANCES=1 IP_SYNTH_JOBS=4` (the
machine had ~4 GB free next to VS Code).

| | Nexys A7-100T (DDR2) | Arty A7-35T (DDR3L, cached) |
|---|---|---|
| LUTs | 21,342 / 63,400 (33.7%) | 22,334 / 20,800 datasheet |
| of which LUTRAM/SRL | 2,798 | |
| FF | 19,158 | 19,597 |
| Slices | 8,601 / 15,850 (54.3%) | 7,626 / 8,150 (93.6%) |
| BRAM36 | 29.5 | 29.5 |
| DSP | 5 | 5 |
| WNS / WHS | +1.316 ns / +0.013 ns, 0 failing endpoints | +1.316 ns / +0.016 ns |

No TIMING-14 (the clock-gate fix holds), no unconstrained-port DRCs; all 46
DDR2 I/Os sit in bank 34. The UART is on the on-board USB-UART (C4/D4) and
LED15 (V11) shows `init_calib_complete`. The DDR2 MIG has neither `reset_n`
nor a `device_temp` port, unlike the DDR3 one.

Generated by `make config`: `memory.ld` LENGTH 0x8000000, `simplyv_conf.h`
`_peripheral_DDR3CH_0_end` 0x18000000, cache HIGHADDR 0x17ffffff, crossbar
`M05_A00_ADDR_WIDTH` 27.

### Measurements on the board (2026-10-16)

Raw UART logs: `hw/xilinx/build_nexys_ddr2/logs/` (gitignored).
Arty figures from `doc/STAGE1_RESULTS.md`.

| Run | Nexys DDR2 | Arty DDR3L |
|---|---|---|
| `ddr3_test` (JTAG-to-AXI) | PASS 91/91 words, incl. `0x17fffffc` | PASS 92/92 |
| `ddr_memtest`, 128 MiB lines + 4 MiB regions | PASS, 0 errors; write 100,663,398, read+check 248,303,859 / 248,303,881 cycles | write 100,663,398 ± 0, read+check 248,303,871 ± 42 |
| `ae_opt` (BRAM), 8 windows | 167,232 cycles/window, bit-exact | 167,232 |
| `ae_opt_ddr`, 8 windows | 176,483 (105,931 + 70,552), bit-exact | 176,483 |
| `ae_ride` hop 104, DDR weights | **176,767** (106,201 + 70,566), CPI 5.22, 2,166/2,166 | 176,767, CPI 5.22 |
| `ae_ride` hop 104, BRAM weights | 170,032 (106,200 + 63,832), CPI 5.02, 2,166/2,166 | 170,032, CPI 5.02 |
| `ae_ride` hop 10, DDR weights | 176,663 (106,098 + 70,565), CPI 5.22, 22,446/22,446 | 176,665 |

`mem_lat`, cycles per access at 20 MHz (identical to the Arty's cached
column in every row):

| Access | Nexys DDR2 | Arty DDR3L |
|---|---|---|
| BRAM load / store | 12.9 / 9.0 | 12.9 / 9.0 |
| DDR load, hit | 18.0 | 18.0 |
| DDR load, miss, clean victim | 24.0 | 24.0 |
| DDR load, miss, dirty victim | 25.5 | 25.5 |
| DDR store, hit / miss | 12.0 / 15.5 | 12.0 / 15.5 |
| DDR load of lines just store-missed | 18.0 | 18.0 |
| DDR sequential load, 4 B stride | 18.8 | 18.8 |

So the memory type does not show at all at the CPU: a miss costs about 11
cycles of the 20 MHz core (~550 ns), and the controller side (81.25 MHz
ui_clk, same PHY ratio and memory clock on both boards) resolves to the same
whole number of core cycles for DDR2 as for DDR3L. Every difference above is
within the Arty's own run-to-run spread (±2 cycles per window).

### Blobs

`sw/SoC/examples/ae_ride/ride_hop{104,10}.bin` are gitignored. They were copied
from `~/simplyv_ddr` instead of running `make blob`, because
`~/maintenance_prediction/models/daeparam_fhi.pt` is currently a retrained,
uncommitted model and the export refuses it (header check). The copied blobs
match the committed `weights_i12.h`.

---

## 3. Work plan

Each step ends with a gate that must pass before the next starts. Make one
local commit per completed step, or per coherent sub-step.

| # | Step | Status |
|---|---|---|
| 0 | Clone, blobs, docs | done |
| 1 | DDR2 MIG IP | done |
| 2 | Top level, constraints, config → bitstream | done |
| 3 | Board bring-up | done |
| 4 | Workloads and comparison with the Arty | done (identical to the Arty, §2) |
| 5 | Wrap up | done |

### Step 0 — Clone and set up

- Clone, remote renamed `origin` → `arty`, branch `nexys`, `tinyio` submodule
  initialised, blobs copied (see §2).
- **Gate:** `source settings.sh embedded nexys_a7_100t` gives
  `BOARD=Nexys-A7-100T-Master` and `XILINX_JTAG_SERIAL=210292B065FF`;
  `make -C sw/SoC lib` builds.

### Step 1 — DDR2 MIG IP

- `git mv hw/xilinx/ips/embedded/xlnx_ddr3_mig hw/xilinx/ips/embedded/xlnx_ddr2_mig`
  (`environment.mk` builds every directory under `ips/embedded/`, so the DDR3
  MIG must go).
- `assets/mig_a7_100t_ddr2.prj` = Digilent 1.3 file with the four edits in §2.
- `config.tcl`: `XML_INPUT_FILE` → the new `.prj`.
- **Gate:** the IP builds out of context with 0 errors; the stub has `ddr2_*`
  ports, `sys_clk_i`, `clk_ref_i`, 27-bit `s_axi_*addr`, 128-bit data, 5-bit ID.

### Step 2 — Top level, constraints, config → bitstream

- `headers/simplyv_ddr2.svh` (`DEFINE_DDR2_PORTS`), `wrappers/ddr2_channel_wrapper.sv`
  (instance `xlnx_ddr2_mig`, no `reset_n`, address width 27), `simplyv.sv`,
  `synth/tcl/add_xilinx_sources.tcl`.
- `Nexys-A7-100T-Master.xdc`: UART on the on-board USB-UART (`uart_rx_i` C4,
  `uart_tx_o` D4), `ddr2_calib_led_o` on LED15 (V11).
- Config: `env.py` `get_supp_ddr3_chs` gives `[0]` for the Nexys;
  `config_mbus.csv` `DDR3CH_0` `RANGE_ADDR_WIDTH` 28 → 27; `make config`.
- `utils.mk` / `ddr3_test.tcl`: default test size 128 MiB.
- **Gate:** bitstream written; WNS ≥ 0 and WHS ≥ 0 (0 failing endpoints); no
  unconstrained-port DRCs; DDR2 I/O in bank 34. Build archived as
  `hw/xilinx/build_nexys_ddr2/`.

### Step 3 — Board bring-up

- `program_bitstream`, `ddr3_test` (JTAG-to-AXI), then OpenOCD on port 3014
  and `hello_world`, `ddr_memtest`.
- **Gate:** LED15 lit; `ddr3_test` PASS at every offset including the top
  (`0x17fffffc`); `hello_world` reaches `_exit_wfi_ok`; `ddr_memtest` PASS.

### Step 4 — Workloads and comparison with the Arty

- `ddr_memtest`, `mem_lat`, `ae_opt_ddr`, `ae_ride` (hop 104 with DDR and BRAM
  weights, hop 10).
- **Gate:** every run `RESULT: PASS (bit-exact)`, 2,166/2,166 and
  22,446/22,446 scores. Record cycles/window, instructions, CPI and `mem_lat`
  hit/miss costs next to the Arty numbers (176,767 / 170,032 cycles; CPI
  5.22 / 5.02).

### Step 5 — Wrap up

- Fill §2 with utilization, timing and measurements; update the status table
  and the log.

---

## 4. How to build and run

```bash
# every new shell
source /tools/Xilinx/Vivado/2024.2/settings64.sh
export PATH=/opt/riscv32/bin:$PATH
cd ~/simplyv_ddr_nexys && source settings.sh embedded nexys_a7_100t
export IP_SYNTH_JOBS=4

pgrep -x vivado                                  # one Vivado at a time (~16 GB RAM)
make config && make xilinx
git checkout -- hw/units/custom_hls_conv_hbus    # never commit the rewritten header

make -C hw/xilinx program_bitstream
make -C hw/xilinx ddr3_test                      # JTAG-to-AXI, before OpenOCD
pkill -x hw_server
setsid make -C hw/xilinx openocd_run GDB_PORT=3014 &   # wait for "Listening on port 3014"
make -C hw/xilinx gdb_run EXAMPLE=hello_world GDB_PORT=3014
make -C sw/SoC/examples/ae_ride clean run HOP=104 GDB_PORT=3014
```

`pkill -x openocd` / `pkill -x hw_server` also hit the Arty's processes; use
`kill <pid>` when the Arty is in use. If the owner has a `screen` on the UART,
read it with `screen -X hardcopy -h`, never kill it. The quirks listed in
`doc/DDR3_PLAN.md` §4 apply here unchanged.

Restore the co-processor bitstream (its default since 2026-11-16: the
40 MHz LiteEth DFX build, Ethernet management at 192.168.50.20) after the
tests:

```bash
cd ~/riscv_co-processor_nexys && source settings.sh embedded nexys_a7_100t
sw/host/board_jtag.sh program hw/xilinx/build_nexys_40mhz/simplyv.runs/impl_1/simplyv.bit
python3 sw/host/board_liteeth.py info     # ID 4d474542 ("MGEB")
```

---

## 5. Repository rules

- Remote `arty` = `~/simplyv_ddr`. No GitHub remote yet; the owner adds one if
  wanted. **Never push.**
- Local commits are encouraged: one per step or coherent sub-step.
- Commit style: `[area] Imperative summary`; the body explains *why* and
  records hardware results.
- **No co-author, "generated by", or tool attribution lines** in commits.
- Work on branch `nexys`.

---

## 6. Log

- 2026-10-16 — Step 0: cloned from `~/simplyv_ddr` `arty-a7-35t` (`b912b15`),
  branch `nexys`, remote `arty`; `tinyio` initialised; `ae_ride` blobs copied.
  `settings.sh` selects the Nexys by serial and `make -C sw/SoC lib` builds.
- 2026-10-16 — Step 1: `xlnx_ddr2_mig` from Digilent's 1.3 `.prj` with the
  four Arty edits; out-of-context build 0 errors, stub as expected.
- 2026-10-16 — Step 2: RTL, config and XDC ported (`24e4b6d`, `15e294e`,
  `fe8616e`). First synthesis failed on `.device_temp` (the DDR2 MIG has no
  such port); after removing it, timing closes with WHS +0.013 ns (§2).
- 2026-10-16 — Step 3: Nexys programmed (co-processor bitstream replaced).
  `ddr3_test` PASS 91/91, `hello_world` reaches `_exit_wfi_ok`,
  `ddr_memtest` PASS over 128 MiB.
- 2026-10-16 — Step 4: every workload bit-exact; cycle counts and `mem_lat`
  identical to the Arty (§2). The co-processor bitstream has not been
  restored (see §4).
- 2026-10-17 — Follow-up: FPU (FP32 + FP16 + BF16) on this system, see
  `doc/FPU_PLAN.md`. The Nexys now runs the FPU bitstream
  (`hw/xilinx/build_nexys_ddr2_fpu/`); the integer workloads are unchanged
  on it, and software defaults to the `ilp32f` ABI.
- 2026-11-16 — Main clock 40 MHz (Fmax ≈ 40 MHz): `xlnx_clk_wiz` CLKOUT6
  40 MHz (clk_100 / clk_200 for the MIG unchanged), `sys_master.sv` case 40,
  `MBUS_40` in `env.py`, `SIMPLYV_MAIN_CLOCK` in `settings.sh`, system cache
  `C_FREQ` from `MAIN_CLOCK_FREQ_MHZ`; `build_bitstream.tcl` takes
  `VIVADO_JOBS` and `XDC_EXTRA` (Fmax probes,
  `synth/constraints/fmax_mbus_{40,50}mhz.xdc`). Needs the FPU pipeline
  (`doc/FPU_PLAN.md` §2). `hw/xilinx/build_nexys_ddr2_fpu_40mhz/`: WNS
  +0.149 ns; `hw/xilinx/test_ddr_board.sh` on it and on the 20 MHz
  `build_nexys_ddr2_fpu`: all PASS, same cycles, half the time. Default left
  at 20 MHz; the co-processor bitstream (`build_nexys_liteeth`) restored on
  the board.
- 2026-11-16 — Two configurations: the default stays 20 MHz with the FPU;
  the second is 40 MHz without the FPU (`hw/xilinx/build_ddr_40mhz.sh`,
  `CV32E40P_FPU=0`, `hw/xilinx/build_nexys_ddr2_40mhz/`): WNS +2.379 ns on
  the main clock (Fmax ≈ 45 MHz), every board test PASS with the cycle counts
  of the 20 MHz integer build (`doc/FPU_PLAN.md` §2). The board runs the
  co-processor's 40 MHz bitstream (now its default).
