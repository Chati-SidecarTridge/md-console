/**
 * File: crc32.h
 * Description: CRC-32, IEEE polynomial, as zlib's crc32(): start with 0, feed
 *              the data in any number of pieces, and the result is the
 *              published checksum (docs/content-layout.md).
 */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

/* The CRC-32 of `len` more bytes after `crc` (0 for the first piece). */
uint32_t crc32_update(uint32_t crc, const void *data, size_t len);

#endif /* CRC32_H */
