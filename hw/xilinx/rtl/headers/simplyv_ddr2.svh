// Description: Utility macro for the Nexys A7-100T DDR2 interface.
//              Mirrors simplyv_ddr4.svh. The widths come from the
//              MT47H64M16HR on the board (13 address bits, 3 bank bits, one
//              16-bit data group with 2 strobes and 2 data masks; DDR2 has
//              no reset pin) and the names from Digilent's mig.prj: the MIG
//              emits pin constraints for exactly these top-level port names,
//              so they must match
//              hw/xilinx/ips/embedded/xlnx_ddr2_mig/assets/mig_a7_100t_ddr2.prj.

`ifndef SIMPLYV_DDR2_SVH__
`define SIMPLYV_DDR2_SVH__

`define DEFINE_DDR2_PORTS               \
    output logic [12:0] ddr2_addr,      \
    output logic [2:0]  ddr2_ba,        \
    output logic        ddr2_ras_n,     \
    output logic        ddr2_cas_n,     \
    output logic        ddr2_we_n,      \
    output logic [0:0]  ddr2_ck_p,      \
    output logic [0:0]  ddr2_ck_n,      \
    output logic [0:0]  ddr2_cke,       \
    output logic [0:0]  ddr2_cs_n,      \
    output logic [1:0]  ddr2_dm,        \
    output logic [0:0]  ddr2_odt,       \
    inout  logic [15:0] ddr2_dq,        \
    inout  logic [1:0]  ddr2_dqs_p,     \
    inout  logic [1:0]  ddr2_dqs_n

`endif
