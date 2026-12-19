/* launch.ld: md-console's launch image (launch.s, floppy.s). floppy.s stays
 * at the offset the Drives Emulator gives it, $2A00. */
SECTIONS
{
    .text_launch 0x000000 : {
        launch.o(.text)
    }

    .text_floppy 0x002A00 : {
        floppy.o(.text)
    }
}
