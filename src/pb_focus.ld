/* pb_focus.ld — 模块 payload 的平铺链接脚本（链接基址 0，位置无关） */
ENTRY(fx_hook0_entry)
SECTIONS
{
  . = 0x0;
  /* zig cc 默认带 --gc-sections；fx_mod_on/off 只被 build 脚本按符号引用，须 KEEP */
  .text : { KEEP(*(.text.fx_mod_on .text.fx_mod_off)) *(.text .text.*) }
  .rodata : { *(.rodata .rodata.*) }
  .data : { *(.data .data.*) *(.sdata .sdata.*) . = ALIGN(8); }
  __bss_start = .;
  .bss (NOLOAD) : { *(.bss .bss.*) *(.sbss .sbss.*) *(COMMON) . = ALIGN(8); }
  __bss_end = .;
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.eh_frame*) *(.debug*) }
}