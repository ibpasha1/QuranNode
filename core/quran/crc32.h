// crc32.h — table-free CRC-32 (reflected, poly 0xEDB88320), shared by the
// content-OTA ledger/verify path and anyone else who needs a checksum. khatm.c
// keeps its own file-local copy (it predates this and is on a hot save path);
// new code should use this one rather than add a fourth copy.
#pragma once
#include <stddef.h>
#include <stdint.h>

uint32_t qn_crc32(const void *data, size_t len);
