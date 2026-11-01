# Description:
#   Halt the MicroBlaze-V hart at its reset vector before each core_bench.sh run
#   (hw_server's GDB stub only connects to a halted hart).
#
#     xsdb sw/host/core_bench_mbv_reset.tcl

connect -host $::env(XILINX_HW_SERVER_HOST) -port $::env(XILINX_HW_SERVER_PORT)
targets -set -filter {name =~ "*Hart #0*"}
rst -processor
puts "\[mbv_reset\] [state]"
