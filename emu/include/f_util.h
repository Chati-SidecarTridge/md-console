/* EmuMD's stand-in for fatfs-sdk's f_util.h, which floppy.c (copied from the
 * Drives Emulator) includes for FRESULT_str(): EmuMD's ff.h declares it and
 * its runtime defines it. */
#ifndef F_UTIL_H
#define F_UTIL_H

#include "ff.h"

const char *FRESULT_str(FRESULT i);

#endif /* F_UTIL_H */
