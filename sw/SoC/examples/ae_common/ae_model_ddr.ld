/* Place the model's constants in DDR (region DDR3CH_0 from the generated
 * sw/SoC/common/ld/memory.ld, 0x1000_0000, 128 MiB of DDR2 on the Nexys), for
 * WEIGHTS=ddr in ae_bench and ae_ride (ae_model.mk). Objects are picked by name: everything
 * read-only in the generated model (ae_model_<format>.o from emx-onnx-cgen,
 * default_lib*.o from TVM), so the generated code stays as it is. Code, stack,
 * activations and TVM's workspace stay in BRAM. .ddr comes first so it claims
 * those sections before the generic BRAM sections below; the BRAM sections are
 * spelled out because otherwise the linker places orphan data after .ddr, i.e.
 * in DDR as well. */

SECTIONS
{
	.ddr :
	{
		. = ALIGN(16);
		_ddr_start = .;
		*ae_model_*.o(.rodata .rodata.* .srodata .srodata.*)
		*default_lib*.o(.rodata .rodata.* .srodata .srodata.*)
		. = ALIGN(16);
		_ddr_end = .;
	}> DDR3CH_0

	.rodata :
	{
		*(.rodata) *(.rodata.*) *(.srodata) *(.srodata.*)
	}> BRAM_0

	.data :
	{
		*(.data) *(.data.*) *(.sdata) *(.sdata.*)
	}> BRAM_0

	.bss :
	{
		*(.bss) *(.bss.*) *(.sbss) *(.sbss.*) *(COMMON)
	}> BRAM_0
}
