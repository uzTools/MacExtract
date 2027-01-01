/* Flat overlay image: entry at offset 0, code then read-only data, nothing
 * else. Offset 0 is a four-byte header, a branch over a byte of the shared
 * images the image uses (tools/overlay/mkoverlay.sh), and ovl_main follows.
 * .data/.bss are deliberately absent — an overlay with mutable globals
 * would need an A5 world it does not have. The build fails if any appear. */
ENTRY(ovl_main)
SECTIONS
{
    /* GCC's MacsBug names, one per function, before anything can claim them:
     * ld gives an input section to the FIRST rule that matches, and .text*
     * below would. 11,652 B across the seventeen images on 2026-10-22, each
     * byte heap for the format that keeps the image. */
    /DISCARD/ : { *(.text.*.macsbug) }
    . = 0;
    /* An even length, whichever section is last: what unpacks an image needs
     * one (tools/overlay/mkbundle.py). */
    .text : { KEEP(*(.text.ovlhdr)) *(.text.ovl_main) *(.text*) *(.rodata*) . = ALIGN(2); }
    .data : { *(.data*) . = ALIGN(2); }
    .bss  : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
