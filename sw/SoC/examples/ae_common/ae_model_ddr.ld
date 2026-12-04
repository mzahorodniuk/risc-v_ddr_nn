/* Place the model's constants in DDR (region DDR3CH_0), for WEIGHTS=ddr in
 * ae_bench and ae_ride. Code, stack, activations and TVM's workspace stay in
 * BRAM. The BRAM sections are spelled out because otherwise the linker places
 * orphan data after .ddr, i.e. in DDR as well. */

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
