/* One position-independent, file-backed segment, including its headers. */
ENTRY(kernel_entry)
PHDRS {
    image PT_LOAD FILEHDR PHDRS FLAGS(5);
}
SECTIONS {
    . = SIZEOF_HEADERS;
    .text : { *(.text .text.*) } :image
    .rodata : { *(.rodata .rodata.*) } :image
    .data : { *(.data .data.* .bss .bss.* COMMON .got .got.*) } :image
    .rela.dyn : { *(.rela.*) } :image
    ASSERT(SIZEOF(.data) == 0, "Early kernel must not need writable globals")
    ASSERT(SIZEOF(.rela.dyn) == 0, "Early kernel must not need relocations")
    /DISCARD/ : { *(.dynamic .dynsym .dynstr .hash .gnu.hash .comment .eh_frame*) }
}
