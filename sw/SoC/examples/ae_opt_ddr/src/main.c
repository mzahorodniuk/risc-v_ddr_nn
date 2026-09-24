// Description:
//   ae_opt with the network and its input in DDR3.
//
//   The code is ae_opt's, unchanged: this file only includes it. The difference
//   is in the build (see Makefile and ddr.ld): the quantized weights, biases,
//   requantization multipliers and the golden input windows are linked into
//   DDR3 at 0x1000_0000 instead of BRAM, and GDB's `load` writes them there.
//   Code, stack, activations and the expected outputs stay in BRAM.
//
//   There is no cache in front of DDR3 (the System Cache does not fit on the
//   xc7a35t), so every weight and input-sample load goes to DRAM.

#include "../../ae_opt/src/main.c"
