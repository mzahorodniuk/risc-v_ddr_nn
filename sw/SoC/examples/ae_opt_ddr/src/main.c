// Description:
//   ae_opt with the network and its input in DDR3.
//
//   The code is ae_opt's, unchanged: this file only includes it. The difference
//   is in the build (see Makefile and ../../ae_common/ae_ddr.ld): the quantized
//   weights, biases, requantization multipliers and the golden input windows
//   are linked into DDR3 at 0x1000_0000 instead of BRAM, and GDB's `load`
//   writes them there.
//   Code, stack, activations and the expected outputs stay in BRAM.
//
//   Whether those loads hit the System Cache or go to DRAM depends on the
//   bitstream (ENABLE_CACHE of ddr3_channel_0_wrapper_u in simplyv.sv).

#include "../../ae_opt/src/main.c"
