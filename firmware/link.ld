/* Diagnostic image layout (docs/spec/image.md, platform.md "Memory map").
 * Image at 0x08008400, at most 158,696 bytes of payload (the 22-byte trailer follows, 158,718 in all).
 * RAM 0x20000000-0x2000FFEF; the top 16 bytes (ownership word, PFU hand-over words) are never linked or zeroed. */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08008400, LENGTH = 158696
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0xFFF0
}

ENTRY(Reset_Handler)

STACK_SIZE = 4096;

SECTIONS
{
    .text :
    {
        KEEP(*(.vectors))
        *(.text .text.*)
        *(.rodata .rodata.*)
        . = ALIGN(4);
    } > FLASH

    .ARM.exidx : { *(.ARM.exidx*) } > FLASH

    _sidata = LOADADDR(.data);

    .data : ALIGN(4)
    {
        _sdata = .;
        *(.data .data.*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss (NOLOAD) : ALIGN(4)
    {
        _sbss = .;
        *(.bss .bss.* COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /* MPU guard (32 bytes, no access) right below the stack, which runs to the end of usable RAM. */
    .stack (NOLOAD) : ALIGN(32)
    {
        _stack_guard = .;
        . += 32;
        _stack_bottom = .;
    } > RAM

    _estack = ORIGIN(RAM) + LENGTH(RAM); /* 0x2000FFF0 */
    ASSERT(_estack - _stack_bottom >= STACK_SIZE, "not enough RAM left for the stack")
    ASSERT(ik_vectors == 0x08008400, "vector table must sit at the image start")

    /DISCARD/ : { *(.ARM.attributes) *(.comment) *(.note*) }
}
