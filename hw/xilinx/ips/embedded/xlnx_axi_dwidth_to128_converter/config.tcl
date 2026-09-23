# Description: AXI Data Width Converter - links the AXI crossbar (32 bits) to
#              the DDR3 MIG (128 bits) when the DDR3 channel has no system cache

create_ip -name axi_dwidth_converter -vendor xilinx.com -library ip -version 2.1 -module_name $::env(IP_NAME)

set_property -dict [list \
  CONFIG.MI_DATA_WIDTH {128} \
] [get_ips $::env(IP_NAME)]

# Use envvars out of list
set_property CONFIG.SI_DATA_WIDTH  $::env(MBUS_DATA_WIDTH)  [get_ips $::env(IP_NAME)]
set_property CONFIG.SI_ID_WIDTH    $::env(MBUS_ID_WIDTH)    [get_ips $::env(IP_NAME)]
