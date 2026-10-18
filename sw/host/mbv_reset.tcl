# Description:
#   Stop the MicroBlaze-V hart at its reset vector (sw/host/core_bench.sh).
#   hw_server's GDB stub (port 3004) only accepts a connection while the hart
#   is halted; after GDB detaches the hart runs on, so each run starts here.
#
#     xsdb sw/host/mbv_reset.tcl

connect -host $::env(XILINX_HW_SERVER_HOST) -port $::env(XILINX_HW_SERVER_PORT)
targets -set -filter {name =~ "*Hart #0*"}
rst -processor
puts "\[mbv_reset\] [state]"
