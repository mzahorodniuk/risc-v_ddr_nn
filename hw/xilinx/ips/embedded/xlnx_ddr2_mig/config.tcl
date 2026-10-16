# Description: DDR2 controller (MIG 7 Series) for the Nexys A7-100T.
#
# The board carries a Micron MT47H64M16HR-25E: 128 MiB, 16-bit DDR2. The
# pin-out, memory part, timing parameters and PHY ratio come verbatim from
# Digilent's mig.prj, shipped with the installed board files at
#   <Vivado>/data/boards/board_files/nexys-a7-100t/D.0/1.3/mig.prj
# The copy in assets/ changes only:
#
#   ModuleName                  -> xlnx_ddr2_mig (this IP's name)
#   SystemClock   Single-Ended  -> No Buffer     pin E3 already feeds xlnx_clk_wiz
#                                                and cannot be buffered twice; the
#                                                MIG takes clk_100 from it instead,
#                                                so the E3 System_Clock pin entry
#                                                is dropped too
#   C0_S_AXI_ID_WIDTH       4   -> 5             match MBUS_ID_WIDTH
#   SUPPORTS_NARROW_BURST   0   -> 1             the CPU issues sb/sh, which are
#                                                narrow transfers on a 128-bit port
#
# ReferenceClock stays "No Buffer": the 200 MHz IDELAYCTRL reference comes from
# the clk_200 output of xlnx_clk_wiz. The AXI data width stays at 128 bit, the
# controller's native width (16-bit DQ x 8 beats); the system cache in front
# does the 32 -> 128 conversion. The AXI side runs on the MIG's own ui_clk
# (memory clock 325 MHz / PHY ratio 4 = 81.25 MHz), as on the Arty. The AXI
# address is 27 bit (128 MiB).

# Import IP
create_ip -name mig_7series -vendor xilinx.com -library ip -version 4.2 -module_name $::env(IP_NAME)

# Configure IP from the adapted Digilent project file. BOARD_MIG_PARAM defaults
# to Custom, which keeps the board preset from overriding the project file.
set_property -dict [list \
    CONFIG.XML_INPUT_FILE   $::env(XILINX_ROOT)/ips/embedded/xlnx_ddr2_mig/assets/mig_a7_100t_ddr2.prj \
] [get_ips $::env(IP_NAME)]
