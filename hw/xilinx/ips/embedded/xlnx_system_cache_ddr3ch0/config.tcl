# Description: AXI System Cache for the DDR3 channel of the embedded profile
#              (Arty A7-35T), derived from hpc/xlnx_system_cache_ddr4ch1.
#
# It sits in the main clock domain (20 MHz), before the clock converter to the
# MIG ui_clk, so hits never cross clocks, and it performs the 32 -> 128-bit
# width conversion (128 bit is the MIG's native AXI width).
#
# Differences from the DDR4 cache, all to fit the xc7a35t:
# - M0 and internal cache data width 128 bit instead of 512
# - C_FREQ 20 (main clock domain)
# - Exclusive access disabled: CV32E40P has no A extension, so no AXI
#   exclusive transactions ever reach the cache
# - Minimum outstanding slave/master transactions (16/16; single in-order core)
# - Tag and LRU memories in BRAM instead of LUTRAM (-145 LUTs, +2 BRAM36)
#
# Limits found on the xc7a35t: C_CACHE_SIZE cannot go below 32768, and
# C_CACHE_DATA_WIDTH 32 or 64 (with a 128-bit M0) fails synthesis inside the
# IP, so 32 KiB / 128 bit is the smallest configuration: ~3,700 LUTs, 11 BRAM36
# out of context, 1,618 of them SRLs.
#
# Interfaces:
# - AXI slave, generic port S0_AXI_GEN_* (MBUS data/ID/address widths)
# - AXI master M0_AXI_* (128 bit, MBUS address width)
# - Base address: absolute address of start of cachable range
# - High address: absolute address of end of cachable range
# - Cache line length: 32 bytes

create_ip -name system_cache -vendor xilinx.com -library ip -version 5.0 -module_name $::env(IP_NAME)

# Set the cache BASEADDR and HIGHADDR
# WARNING: Do not change the following line, it is modified by config-based script
set CACHE_BASEADDR {0x10000000}
set CACHE_HIGHADDR {0x17ffffff}

set_property -dict [list \
  CONFIG.C_CACHE_LINE_LENGTH {32} \
  CONFIG.C_FREQ {20} \
  CONFIG.C_CACHE_SIZE {32768} \
  CONFIG.C_M0_AXI_DATA_WIDTH {128} \
  CONFIG.C_S0_AXI_GEN_DATA_WIDTH $::env(MBUS_DATA_WIDTH) \
  CONFIG.C_NUM_OPTIMIZED_PORTS {0} \
  CONFIG.C_NUM_GENERIC_PORTS {1} \
  CONFIG.C_S0_AXI_GEN_ID_WIDTH $::env(MBUS_ID_WIDTH) \
  CONFIG.C_S0_AXI_GEN_ADDR_WIDTH $::env(MBUS_ADDR_WIDTH) \
  CONFIG.C_BASEADDR $CACHE_BASEADDR \
  CONFIG.C_HIGHADDR $CACHE_HIGHADDR \
  CONFIG.C_ENABLE_EXCLUSIVE {0} \
  CONFIG.C_M0_AXI_THREAD_ID_WIDTH $::env(MBUS_ID_WIDTH) \
  CONFIG.C_M0_AXI_ADDR_WIDTH $::env(MBUS_ADDR_WIDTH) \
  CONFIG.C_ENABLE_COHERENCY {0} \
  CONFIG.C_ENABLE_SLAVE_COHERENCY {0} \
  CONFIG.C_ENABLE_MASTER_COHERENCY {0} \
  CONFIG.C_ENABLE_ACE_PROTOCOL {0} \
  CONFIG.C_ENABLE_CCIX_PROTOCOL {0} \
  CONFIG.C_ENABLE_CHI_PROTOCOL {0} \
  CONFIG.C_ENABLE_INTEGRITY {0} \
  CONFIG.C_ENABLE_NON_SECURE {0} \
  CONFIG.C_ENABLE_ERROR_HANDLING {0} \
  CONFIG.C_ENABLE_CTRL {0} \
  CONFIG.C_ENABLE_STATISTICS {0} \
  CONFIG.C_ENABLE_VERSION_REGISTER {0} \
  CONFIG.C_ENABLE_INTERRUPT {0} \
  CONFIG.C_ENABLE_ADDRESS_TRANSLATION {0} \
  CONFIG.C_NUM_WAYS {2} \
  CONFIG.C_NUM_SLAVE_TRANSACTIONS {16} \
  CONFIG.C_NUM_MASTER_TRANSACTIONS {16} \
  CONFIG.C_CACHE_DATA_WIDTH {128} \
  CONFIG.C_CACHE_TAG_MEMORY_TYPE {2} \
  CONFIG.C_CACHE_DATA_MEMORY_TYPE {0} \
  CONFIG.C_CACHE_LRU_MEMORY_TYPE {2} \
] [get_ips $::env(IP_NAME)]
