ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 16M }
SECTIONS {
 .text : { KEEP(*(.text.init)) *(.text .text.*) } > RAM
 .rodata : { *(.rodata .rodata.*) } > RAM
 .data : { PROVIDE(__global_pointer$ = . + 0x800); *(.sdata .sdata.*) *(.data .data.*) } > RAM
 .bss (NOLOAD) : { . = ALIGN(16); __bss_start = .; *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON); . = ALIGN(16); __bss_end = .; } > RAM
 .stacks (NOLOAD) : { . = ALIGN(16); . += 8192; __boot_stack_top0 = .; . += 8192; __boot_stack_top1 = .; . += 8192; __irq_stack_top0 = .; . += 8192; __irq_stack_top1 = .; } > RAM
}
