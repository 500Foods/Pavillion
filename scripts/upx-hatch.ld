/* UPX 5.2 on x86_64 hits int3 in memfd:upX when the executable PT_LOAD
   ends fewer than 11 bytes before the next page. The stub then asks for
   a new page for its escape hatch, and that path traps. Land 64 bytes
   into the next page, so 4032 bytes stay free on the last page.
   The one byte that KEEP pulls is executable progbits, so this section
   stays in the RX load. */
SECTIONS
{
  .upx_hatch_pad : {
    KEEP(*(.upx_hatch_pad))
    . = ALIGN(0x1000);
    . = . + 64;
  }
}
INSERT AFTER .fini;
