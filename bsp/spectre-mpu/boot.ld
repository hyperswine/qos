ENTRY(_start)
SECTIONS {
  . = ORIGIN_ADDR;
  .text : { KEEP(*(.text.entry)) *(.text .text.* .rodata .rodata.* .srodata*) }
  .data : { *(.data* .sdata*) }
  .bss : { *(.bss* .sbss* COMMON) }
  ASSERT(SIZEOF(.data) + SIZEOF(.bss) == 0, "keep state on stack")
  ASSERT(SIZEOF(.text) <= LIMIT, "code too long")
}
