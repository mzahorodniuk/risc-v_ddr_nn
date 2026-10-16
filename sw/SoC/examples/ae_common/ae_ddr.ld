/* Place the AE network and input in DDR (region DDR3CH_0 from the generated
 * sw/SoC/common/ld/memory.ld, 0x1000_0000, 128 MiB of DDR2 on the Nexys).
 * Needs -fdata-sections so that every array has its own .rodata.<name> /
 * .srodata.<name> input section, which .ddr picks by name. .ddr comes first so
 * it claims those before the generic BRAM sections below; the BRAM sections are
 * spelled out because otherwise the linker places orphan data after .ddr, i.e.
 * in DDR as well. */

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
