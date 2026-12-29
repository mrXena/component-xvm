ENTRY(_start)

MEMORY
{
    FLASH (rx) : ORIGIN = 0x00000000, LENGTH = 4K
    RAM   (rw) : ORIGIN = 0x20000000, LENGTH = 1K
}

ASSERT(ORIGIN(FLASH) + LENGTH(FLASH) <= ORIGIN(RAM), "FLASH and RAM can't overlap")
ASSERT(ORIGIN(RAM) + LENGTH(RAM) <= 0x40000000, "RAM and MMIO can't overlap")

PROVIDE(_heap_size = 256);
PROVIDE(_stack_min_size = 256);

SECTIONS
{
    .init :
    {
        . = ALIGN(4);
        PROVIDE(_sinit = .);
        KEEP(*(.text.init))
        KEEP(*(SORT_NONE(.init)))
        . = ALIGN(4);
        PROVIDE(_einit = .);
    } >FLASH AT>FLASH

    .vector :
    {
        . = ALIGN(4);
        PROVIDE(_svector = .);
        KEEP(*(.vector))
        KEEP(*(.vector.*))
        KEEP(*(.vectors))
        KEEP(*(.vectors.*))
        . = ALIGN(4);
        PROVIDE(_evector = .);
    } >FLASH AT>FLASH

    .text :
    {
        . = ALIGN(4);
        PROVIDE(_stext = .);
        *(.text)
        *(.text.*)
        *(.rodata)
        *(.rodata*)
        *(.srodata)
        *(.srodata.*)
        *(.gnu.linkonce.t.*)
        *(.gnu.linkonce.r.*)
        . = ALIGN(4);
        PROVIDE(_etext = .);
    } >FLASH AT>FLASH

    .data :
    {
        . = ALIGN(4);
        PROVIDE(_sdata = .);
        *(.data)
        *(.data.*)
        *(.gnu.linkonce.d.*)
        . = ALIGN(8);
        PROVIDE(__global_pointer$ = . + 0x800);
        *(.sdata)
        *(.sdata.*)
        *(.sdata2.*)
        *(.gnu.linkonce.s.*)
        . = ALIGN(4);
        PROVIDE(_edata = .);
    } >RAM AT>FLASH
    PROVIDE(_sidata = LOADADDR(.data));

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        PROVIDE(_sbss = .);
        *(.sbss*)
        *(.gnu.linkonce.sb.*)
        *(.bss*)
        *(.gnu.linkonce.b.*)
        *(COMMON)
        . = ALIGN(4);
        PROVIDE(_ebss = .);
    } >RAM

    .heap (NOLOAD) :
    {
        . = ALIGN(4);
        PROVIDE(_heap_start = .);
        PROVIDE(end = .);
        PROVIDE(_end = .);
        . += _heap_size;
        . = ALIGN(4);
        PROVIDE(_heap_end = .);
    } >RAM

    PROVIDE(_stack_top = (ORIGIN(RAM) + LENGTH(RAM)) & ~0xF);
    PROVIDE(_stack_bottom = _heap_end);
    PROVIDE(_stack_size = _stack_top - _stack_bottom);
    ASSERT(_heap_end <= _stack_top, "RAM overflow: heap exceeds RAM")
    ASSERT(_stack_size >= _stack_min_size, "RAM overflow: stack below minimum size")

    /DISCARD/ :
    {
        *(.comment*)
        *(.note*)
    }
}
