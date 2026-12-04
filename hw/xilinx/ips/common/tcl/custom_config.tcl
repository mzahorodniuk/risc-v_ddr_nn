# Author: Stefano Mercogliano  <stefano.mercogliano@unina.it>
# Description: create a custom IP using rtl sources

# Define the top_module name (NB: IP Name must be different from the top_module name)
set top_module custom_top_wrapper

# Define directories
set dir_name $::env(HW_UNITS_ROOT)/$::env(IP_NAME)
set rtl_dir_name ${dir_name}/rtl
set unina_soc_dir $::env(XILINX_ROOT)/rtl

# Define paths for the simplyv files (and wrapper file)
set mem_macro_path ${unina_soc_dir}/headers/simplyv_mem.svh
set axi_macro_path ${unina_soc_dir}/headers/simplyv_axi.svh
set pkg_path ${unina_soc_dir}/simplyv_pkg.sv
set top_module_path ${dir_name}/${top_module}.sv

# Append svh files and top module
set src_file_list {}
lappend src_file_list ${mem_macro_path}
lappend src_file_list ${axi_macro_path}
lappend src_file_list ${pkg_path}
lappend src_file_list ${top_module_path}

# Read file names from RTL dir into src file list
set ls_list [exec ls ${rtl_dir_name}]

foreach item $ls_list {
    lappend src_file_list ${rtl_dir_name}/$item
}

# Package the IP with the specified file list and top module
source $::env(XILINX_SYNTH_TCL_ROOT)/package_ip.tcl

# CV32E40P FPU of the instance: CV32E40P_FPU = 1 or 0,
# CV32E40P_FPU_LAT = "<addmul> <others>" pipeline registers. Unset, the
# wrapper's defaults stay (FPU, latency 0 / 0). The xci does not track them:
# after a change, make clean_ips/custom_cv32e40p.xci
if {$::env(IP_NAME) eq "custom_cv32e40p"} {
    set fpu_cfg {}
    if {[info exists ::env(CV32E40P_FPU)] && $::env(CV32E40P_FPU) ne ""} {
        lappend fpu_cfg CONFIG.FPU $::env(CV32E40P_FPU)
    }
    if {[info exists ::env(CV32E40P_FPU_LAT)] && $::env(CV32E40P_FPU_LAT) ne ""} {
        lassign $::env(CV32E40P_FPU_LAT) lat_addmul lat_others
        lappend fpu_cfg CONFIG.FPU_ADDMUL_LAT $lat_addmul CONFIG.FPU_OTHERS_LAT $lat_others
    }
    if {[llength $fpu_cfg]} {
        puts "custom_cv32e40p: $fpu_cfg"
        set_property -dict $fpu_cfg [get_ips $::env(IP_NAME)]
    }
}

