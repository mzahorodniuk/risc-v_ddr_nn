/* Place the AE network and input in DDR3 (DDR3CH_0 at 0x1000_0000, 256 MiB).
 * Needs -fdata-sections so that every array has its own .rodata.<name> /
 * .srodata.<name> input section, which .ddr picks by name. .ddr comes first so
 * it claims those before the generic BRAM sections below; the BRAM sections are
 * spelled out because otherwise the linker places orphan data after .ddr, i.e.
 * in DDR as well.
 * TODO: the DDR3 region belongs in the generated memory.ld (step 4). */

MEMORY
{
	DDR3CH_0 (rw): ORIGIN = 0x10000000, LENGTH = 0x10000000
}

SECTIONS
{
	.ddr :
	{
		. = ALIGN(16);
		_ddr_start = .;
		*(.ddr)
		*(.ddr.*)
		*(.rodata.ae_qw* .srodata.ae_qw*)
		*(.rodata.ae_qb* .srodata.ae_qb*)
		*(.rodata.ae_qm* .srodata.ae_qm*)
		*(.rodata.ae_golden_raw)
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
