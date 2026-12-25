/* 来自原 Keil Scatter 的有效区域，未启用 DTCM、D2 或外部 RAM。
 * 为 newlib 浮点格式化和中断预留 8 KiB 栈和 8 KiB 堆。栈紧跟静态数据与固定堆，保留独立边界。
 */
ENTRY(Reset_Handler)
MEMORY
{
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 2M
  RAM (xrw)  : ORIGIN = 0x24000000, LENGTH = 512K
}
__StackSize = 0x2000;
__HeapSize = 0x2000;
_estack = __StackTop;
__initial_sp = _estack;

SECTIONS
{
  .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
  .text :
  {
    *(.text .text.*)
    *(.rodata .rodata.*)
    KEEP(*(.init))
    KEEP(*(.fini))
    . = ALIGN(4);
  } > FLASH
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
  .ARM.exidx :
  {
    __exidx_start = .;
    *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    __exidx_end = .;
  } > FLASH
  .preinit_array :
  {
    PROVIDE_HIDDEN(__preinit_array_start = .);
    KEEP(*(.preinit_array*))
    PROVIDE_HIDDEN(__preinit_array_end = .);
  } > FLASH
  .init_array :
  {
    PROVIDE_HIDDEN(__init_array_start = .);
    KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array))
    PROVIDE_HIDDEN(__init_array_end = .);
  } > FLASH
  .fini_array :
  {
    PROVIDE_HIDDEN(__fini_array_start = .);
    KEEP(*(SORT(.fini_array.*))) KEEP(*(.fini_array))
    PROVIDE_HIDDEN(__fini_array_end = .);
  } > FLASH
  .data :
  {
    . = ALIGN(8); _sdata = .;
    *(.data .data.*)
    . = ALIGN(8); _edata = .;
  } > RAM AT > FLASH
  _sidata = LOADADDR(.data);
  .bss (NOLOAD) :
  {
    . = ALIGN(8); _sbss = .;
    *(.bss .bss.*) *(COMMON)
    . = ALIGN(8); _ebss = .;
  } > RAM
  .heap (NOLOAD) :
  {
    . = ALIGN(8); __HeapBase = .; end = .; _end = .;
    . += __HeapSize;
    __HeapLimit = .;
  } > RAM
  .stack (NOLOAD) :
  {
    . = ALIGN(8); __StackLimit = .;
    . += __StackSize;
    __StackTop = .;
  } > RAM
  /DISCARD/ : { *(.note.GNU-stack) *(.comment) }
}
ASSERT(__HeapLimit <= __StackLimit, "AXI SRAM heap/stack overlap")
ASSERT(__StackTop <= ORIGIN(RAM) + LENGTH(RAM), "AXI SRAM overflow")
ASSERT(SIZEOF(.isr_vector) > 0, "Missing interrupt vectors")
ASSERT((__initial_sp & 7) == 0, "Unaligned initial stack")
