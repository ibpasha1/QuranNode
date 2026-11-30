#include "crc32.h"

// Same algorithm as khatm.c's private crc32 (reflected, poly 0xEDB88320), so a
// value computed here matches one computed there — and matches Python's
// binascii.crc32 / zlib.crc32, which is what tools/gen_manifest.py emits.
uint32_t qn_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1)));
    }
    return ~c;
}
