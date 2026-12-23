/* Host stand-in for FatFs's ff.h: the types and calls the firmware units
 * under test use. The test implements them over files in memory. */
#ifndef HOST_SHIM_FF_H
#define HOST_SHIM_FF_H

#include <stdint.h>

typedef unsigned int UINT;
typedef uint32_t FSIZE_t;
typedef unsigned char BYTE;
typedef uint32_t DWORD;
typedef enum { FR_OK = 0, FR_DISK_ERR, FR_NOT_READY = 3, FR_NO_FILE = 4, FR_NO_PATH = 5, FR_EXIST = 8, FR_LOCKED = 16 } FRESULT;
#define FA_READ 0x01
#define FA_WRITE 0x02
#define FA_CREATE_ALWAYS 0x08

typedef struct {
  const BYTE *data;
  void *host; /* a file being written, where a test writes through the host */
  FSIZE_t size;
  FSIZE_t pos;
} FIL;

FRESULT f_open(FIL *fp, const char *path, BYTE mode);
FRESULT f_read(FIL *fp, void *buff, UINT btr, UINT *br);
FRESULT f_lseek(FIL *fp, FSIZE_t ofs);
FRESULT f_close(FIL *fp);
FRESULT f_write(FIL *fp, const void *buff, UINT btw, UINT *bw);
FRESULT f_unlink(const char *path);
FRESULT f_rename(const char *from, const char *to);

typedef struct {
  FSIZE_t fsize;
  char fname[256];
} FILINFO;
FRESULT f_stat(const char *path, FILINFO *fno);

typedef struct {
  void *host;
} DIR;
typedef struct {
  DWORD csize;
} FATFS;
FRESULT f_opendir(DIR *dp, const char *path);
FRESULT f_readdir(DIR *dp, FILINFO *fno);
FRESULT f_closedir(DIR *dp);
FRESULT f_getfree(const char *path, DWORD *nclst, FATFS **fatfs);

#endif
