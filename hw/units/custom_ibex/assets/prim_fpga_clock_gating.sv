// FPGA replacement for prim_generic_clock_gating.sv: a plain pass-through,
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
