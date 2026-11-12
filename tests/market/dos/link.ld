/* The payload as a flat binary loaded at 4 MB (loader.asm); .bss after it, zeroed by entry.S. */
ENTRY(_start)
SECTIONS
{
    . = 0x400000;
    .text : { *(.text.start) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) }
    . = ALIGN(16);
    __bss_start = .;
    .bss : { *(.bss .bss.* COMMON) }
    __bss_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
