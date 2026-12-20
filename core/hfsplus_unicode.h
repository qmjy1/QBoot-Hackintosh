#ifndef QBOOT_HFSPLUS_UNICODE_H
#define QBOOT_HFSPLUS_UNICODE_H
#include "hfsplus.h"
/*
 * Compare an HFS+ catalog name (UTF-16 big-endian) with a UTF-8 query.
 * case_sensitive is non-zero for HFSX keyCompareType 0xBC.
 * Returns QBOOT_HFS_OK, QBOOT_HFS_E_NOT_FOUND or QBOOT_HFS_E_INVALID.
 */
int qboot_hfsplus_name_equal_utf8(
    const uint8_t *stored_utf16_be, size_t stored_units,
    const char *query_utf8, int case_sensitive);
#endif
