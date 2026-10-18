// FPGA replacement for prim_generic_clock_gating.sv, the default
// (PRIM_DEFAULT_IMPL = ImplGeneric) behind ibex_top's core clock gate. Its latch
// and AND put fabric logic on the core's clock and cost clk_20 hold slack
// (as cv32e40p_sim_clock_gate.sv did, see ../custom_cv32e40p). No
// clock-gating primitive exists in fabric, so this is a plain pass-through:
// the core keeps its clock while asleep in WFI.

module prim_generic_clock_gating #(
  parameter bit NoFpgaGate = 1'b0, // unused, as in the generic cell
  parameter bit FpgaBufGlobal = 1'b1 // unused, as in the generic cell
) (
  input        clk_i,
  input        en_i,
  input        test_en_i,
  output logic clk_o
);

  assign clk_o = clk_i;

endmodule
