/* openWearable C66x core 1: memory map and section placement.
 *
 * The addresses are the board's device-tree carveout for this core (15 MiB at
 * 0xA8100000). Section placement follows TI's vision_apps C66x FreeRTOS linker
 * script, without the vision_apps heaps and shared-memory sections.
 */
-stack  0x2000
-heap   0x1000
--symbol_map _Hwi_intcVectorTable=Hwi_intcVectorTable
--retain="*(.resource_table)"      /* nothing in the firmware refers to it; Linux reads it */

MEMORY
{
    L2RAM          ( RWIX ) : ORIGIN = 0x00800000 , LENGTH = 0x00038000   /* on-chip L2, unused so far   */
    RESOURCE_TABLE ( RWIX ) : ORIGIN = 0xA8100000 , LENGTH = 0x00001000   /* read by Linux remoteproc    */
    DDR            ( RWIX ) : ORIGIN = 0xA8200000 , LENGTH = 0x00DF0000   /* code and data               */
    MAILBOX        ( RW   ) : ORIGIN = 0xA8FF0000 , LENGTH = 0x00010000   /* the mailbox (src/ow_c66.h)  */
}

SECTIONS
{
    .hwi_vect: {. = align(32); } > DDR ALIGN(0x400)
    .text:csl_entry:{}           > DDR
    .text:_c_int00          load > DDR ALIGN(0x400)
    .text:                       > DDR
    .stack:                      > DDR
    GROUP:                       > DDR
    {
        .bss: {}
        RUN_START(__BSS_START)
        RUN_END(__BSS_END)
        .neardata:
        .rodata:
    }
    .cio:                        > DDR
    .const:                      > DDR
    .data:                       > DDR
    .switch:                     > DDR
    .sysmem:                     > DDR
    .far:                        > DDR
    .args:                       > DDR
    .ppinfo:                     > DDR
    .ppdata:                     > DDR
    .ti.decompress:              > DDR
    .ti.handler_table:           > DDR
    .pinit:                      > DDR
    .cinit:                      > DDR
    .binit:                      > DDR
    .init_array:                 > DDR
    .fardata:                    > DDR
    .c6xabi.exidx:               > DDR
    .c6xabi.extab:               > DDR
    .csl_vect:                   > DDR
    .resource_table:
    {
        __RESOURCE_TABLE = .;
    }                            > RESOURCE_TABLE
    .tracebuf : {} align(1024)   > DDR
    .bss:taskStackSection        > DDR
}
