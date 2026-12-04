// Description: Utility macro for the Nexys A7-100T DDR2 interface.
//              The port names must match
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
