// units: rp/src/crc32.c
/* crc32_update(): zlib's CRC-32, the checksum the published content carries
 * (docs/content-layout.md), whole and in pieces. */
#include <string.h>

#include "crc32.h"
#include "test.h"

int main(void) {
  /* The standard check value, and the empty input. */
  CHECK_EQ(crc32_update(0, "123456789", 9), 0xCBF43926u);
  CHECK_EQ(crc32_update(0, "", 0), 0u);
  /* zlib.crc32(b"The quick brown fox jumps over the lazy dog") */
  const char *fox = "The quick brown fox jumps over the lazy dog";
  CHECK_EQ(crc32_update(0, fox, strlen(fox)), 0x414FA339u);
  /* In pieces, as a download arrives: the same result. */
  uint32_t c = 0;
  for (size_t i = 0; i < strlen(fox); i += 7) {
    size_t n = strlen(fox) - i < 7 ? strlen(fox) - i : 7;
    c = crc32_update(c, fox + i, n);
  }
  CHECK_EQ(c, 0x414FA339u);
  /* Every byte value. */
  unsigned char all[256];
  for (int i = 0; i < 256; i++) all[i] = (unsigned char)i;
  CHECK_EQ(crc32_update(0, all, sizeof all), 0x29058C73u);
  TEST_END();
}
