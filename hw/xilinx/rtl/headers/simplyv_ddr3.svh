// Description: Utility macro for the Arty A7-35T DDR3L interface.
//              Mirrors simplyv_ddr4.svh. The widths come from the
//              MT41K128M16 on the board (14 address bits, 3 bank bits, one
//              16-bit data group with 2 strobes and 2 data masks) and the
//              names from Digilent's mig.prj: the MIG emits pin constraints
//              for exactly these top-level port names, so they must match
//              hw/xilinx/ips/embedded/xlnx_ddr3_mig/assets/mig_a7_35t_ddr3.prj.

`ifndef SIMPLYV_DDR3_SVH__
`define SIMPLYV_DDR3_SVH__

`define DEFINE_DDR3_PORTS               \
    output logic [13:0] ddr3_addr,      \
    output logic [2:0]  ddr3_ba,        \
    output logic        ddr3_ras_n,     \
    output logic        ddr3_cas_n,     \
    output logic        ddr3_we_n,      \
    output logic        ddr3_reset_n,   \
    output logic [0:0]  ddr3_ck_p,      \
    output logic [0:0]  ddr3_ck_n,      \
    output logic [0:0]  ddr3_cke,       \
    output logic [0:0]  ddr3_cs_n,      \
    output logic [1:0]  ddr3_dm,        \
    output logic [0:0]  ddr3_odt,       \
    inout  logic [15:0] ddr3_dq,        \
    inout  logic [1:0]  ddr3_dqs_p,     \
    inout  logic [1:0]  ddr3_dqs_n

`endif
