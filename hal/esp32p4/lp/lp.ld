/* LP ROM data starts at 0x5010fa80. Keep the mailbox at 0x5010f800. */
ENTRY(_start)
MEMORY { ram (rwx) : ORIGIN = DEFINED(LP_SIM) ? 0x80000000 : 0x50108000, LENGTH = 30K }
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
  .text : { KEEP(*(.text.entry)) *(.text .text.*) } > ram :code
  .data : { *(.rodata* .srodata* .sdata* .data*) } > ram :data
  .bss (NOLOAD) : {
    . = ALIGN(4); _bss_start = .;
    *(.sbss* .bss* COMMON)
    . = ALIGN(4); _bss_end = .;
  } > ram :data
  _stack_top = ORIGIN(ram) + LENGTH(ram);
  ASSERT(_bss_end + 4096 <= _stack_top, "LP stack has less than 4 KiB")
}
