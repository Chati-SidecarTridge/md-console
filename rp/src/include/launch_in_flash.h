/**
 * File: launch_in_flash.h
 * Description: included first in floppy.c, chandler.c and console_floppy.c
 *              (CMakeLists.txt): their __not_in_flash_func functions stay in
 *              flash. Copied unchanged from the Drives Emulator, they put
 *              about 11 KB of code in RAM, more than the heap can give up;
 *              they run only during a launch, when nothing else does and the
 *              bus is served by DMA, so flash costs them speed, not
 *              correctness. The SDK defines the macro only when it is not.
 */
#ifndef LAUNCH_IN_FLASH_H
#define LAUNCH_IN_FLASH_H

#define __not_in_flash_func(func_name) func_name

#endif /* LAUNCH_IN_FLASH_H */
