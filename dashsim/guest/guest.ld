/* Memory map of dash_host.h. The file has the flash first, then the functions of the ROM and the initial data. */
ENTRY(dash_header)
MEMORY {
    ROM (rx) : ORIGIN = 0x40000000, LENGTH = 64K
    FLASH (rx) : ORIGIN = 0x42000000, LENGTH = 1M
    RAM (rw) : ORIGIN = 0x3FC80000, LENGTH = 384K
    PSRAM (rw) : ORIGIN = 0x48000000, LENGTH = 16M
}
SECTIONS {
    .flash : {
        KEEP(*(.header))
        *dash_*.o(.text .text.*)
        *dash_*.o(.rodata .rodata.* .srodata .srodata.*)
        *(.rodata .rodata.* .srodata .srodata.*)
        . = ALIGN(16);
    } > FLASH
    .rom : ALIGN(16) {
        __rom_start = .;
        *(.text .text.*)
        . = ALIGN(16);
    } > ROM AT > FLASH
    __rom_load = LOADADDR(.rom);
    __rom_size = SIZEOF(.rom);
    .data : ALIGN(16) {
        __data_start = .;
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(16);
        __tls_base = .;
        *(.tdata .tdata.*)
        . = ALIGN(16);
    } > RAM AT > FLASH
    __data_load = LOADADDR(.data);
    __data_size = SIZEOF(.data);
    .tbss (NOLOAD) : { *(.tbss .tbss.*) . = ALIGN(16); __tls_end = .; } > RAM
    .bss (NOLOAD) : { . = . + 64; *(.bss .bss.* .sbss .sbss.* COMMON) } > RAM
    .psram (NOLOAD) : { *(.psram) } > PSRAM
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.riscv.attributes) *(.init*) *(.fini*) *(.preinit*) }
}
