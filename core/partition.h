#ifndef QBOOT_PARTITION_H
#define QBOOT_PARTITION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QBOOT_PARTITION_MAX_ENTRIES 128u

enum {
    QBOOT_PART_OK = 0,
    QBOOT_PART_E_IO = -1,
    QBOOT_PART_E_INVALID = -2,
    QBOOT_PART_E_UNSUPPORTED = -3,
    QBOOT_PART_E_CAPACITY = -4,
    QBOOT_PART_E_NOT_FOUND = -5
};

enum {
    QBOOT_PART_SCHEME_MBR = 1,
    QBOOT_PART_SCHEME_GPT = 2
};

typedef int (*qboot_partition_read_fn)(
    void *context, uint64_t byte_offset, void *buffer, size_t length);

typedef struct {
    qboot_partition_read_fn read;
    void *context;
    uint64_t byte_size;
    uint32_t logical_block_size;
} qboot_partition_disk;

typedef struct {
    uint8_t type_guid[16];       /* Raw on-disk EFI GUID byte order. */
    uint8_t unique_guid[16];
    uint64_t first_lba;
    uint64_t last_lba;            /* Inclusive. */
    uint64_t attributes;
    uint8_t mbr_type;
    uint8_t scheme;
    uint32_t partition_number; /* 1-based GPT/MBR table index; logical MBR starts at 5. */
} qboot_partition;

typedef struct {
    uint32_t scheme;
    uint32_t count;
    qboot_partition entries[QBOOT_PARTITION_MAX_ENTRIES];
} qboot_partition_table;

/* Read-only MBR/GPT discovery. The input disk is never modified. */
int qboot_partition_scan(
    const qboot_partition_disk *disk, qboot_partition_table *table);

int qboot_partition_is_apple_hfs(const qboot_partition *partition);

#ifdef __cplusplus
}
#endif
#endif
