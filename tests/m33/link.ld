/* qemu -M mps2-an505: code and SRAM in SSRAM1 (secure alias), "PSRAM" at 0x80000000 */
MEMORY {
    CODE  (rwx) : ORIGIN = 0x10000000, LENGTH = 1536K
    SRAM  (rwx) : ORIGIN = 0x10180000, LENGTH = 2560K
}
ENTRY(reset)
SECTIONS {
    .text : { KEEP(*(.vectors)) *(.text .text.* .rodata .rodata.*) . = ALIGN(8); } > CODE
    .ARM.exidx : { *(.ARM.exidx*) } > CODE
    .data : { *(.data .data.*) } > SRAM
    .bss : { __bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(8); __bss_end = .; } > SRAM
    __code_start = ORIGIN(CODE);
    __code_end = ORIGIN(CODE) + LENGTH(CODE);
    __heap_start = .;
    __stack_top = ORIGIN(SRAM) + LENGTH(SRAM);
}
