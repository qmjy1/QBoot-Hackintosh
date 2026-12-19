#include "partition.h"

#include <string.h>

#define GPT_MAX_ENTRY_SIZE 4096u
#define GPT_MAX_ENTRY_COUNT 4096u
#define GPT_MAX_TABLE_BYTES (16u * 1024u * 1024u)

static uint16_t le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t le64(const uint8_t *p) {
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

static int add_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (UINT64_MAX - a < b)
        return 0;
    *out = a + b;
    return 1;
}

static int mul_u64(uint64_t a, uint64_t b, uint64_t *out) {
    uint32_t a_low = (uint32_t)a;
    uint32_t a_high = (uint32_t)(a >> 32);
    uint32_t b_low = (uint32_t)b;
    uint32_t b_high = (uint32_t)(b >> 32);
    uint64_t low_product;
    uint64_t cross_one;
    uint64_t cross_two;
    uint64_t high;

    if (!a || !b) {
        *out = 0;
        return 1;
    }
    if (a_high && b_high)
        return 0;
    low_product = (uint64_t)a_low * b_low;
    cross_one = (uint64_t)a_high * b_low;
    cross_two = (uint64_t)a_low * b_high;
    if (cross_one > UINT32_MAX || cross_two > UINT32_MAX)
        return 0;
    high = (low_product >> 32) + cross_one + cross_two;
    if (high > UINT32_MAX)
        return 0;
    *out = (high << 32) | (uint32_t)low_product;
    return 1;
}

static unsigned block_shift(uint32_t block_size) {
    unsigned shift = 0;
    while (block_size > 1u) {
        block_size >>= 1;
        ++shift;
    }
    return shift;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t length) {
    size_t i;
    for (i = 0; i < length; ++i) {
        unsigned bit;
        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return crc;
}

static int append_partition(
    qboot_partition_table *table, const qboot_partition *partition) {
    if (table->count >= QBOOT_PARTITION_MAX_ENTRIES)
        return QBOOT_PART_E_CAPACITY;
    table->entries[table->count++] = *partition;
    return QBOOT_PART_OK;
}

/* The parser is single-threaded during boot; reuse bounded static scratch. */
static uint8_t g_gpt_header_scratch[4096];
static uint8_t g_gpt_entry_scratch[GPT_MAX_ENTRY_SIZE];

static int scan_gpt(
    const qboot_partition_disk *disk, qboot_partition_table *table) {
    uint8_t *header = g_gpt_header_scratch;
    uint8_t *entry = g_gpt_entry_scratch;
    uint32_t block_size = disk->logical_block_size;
    uint32_t header_size;
    uint32_t saved_header_crc;
    uint32_t entry_count;
    uint32_t entry_size;
    uint32_t expected_entries_crc;
    uint32_t crc;
    uint64_t total_blocks;
    uint64_t first_usable_byte;
    uint64_t current_lba;
    uint64_t backup_lba;
    uint64_t first_usable;
    uint64_t last_usable;
    uint64_t entry_lba;
    uint64_t table_bytes;
    uint64_t table_offset;
    uint64_t table_end;
    uint32_t i;
    unsigned shift;

    if (block_size < 512 || block_size > sizeof(g_gpt_header_scratch) ||
        (block_size & (block_size - 1u)) != 0 ||
        disk->byte_size < (uint64_t)block_size * 3u)
        return QBOOT_PART_E_INVALID;
    shift = block_shift(block_size);
    total_blocks = disk->byte_size >> shift;
    if (disk->read(disk->context, block_size, header, block_size) != 0)
        return QBOOT_PART_E_IO;
    if (memcmp(header, "EFI PART", 8) != 0)
        return QBOOT_PART_E_NOT_FOUND;

    header_size = le32(header + 12);
    if (le32(header + 8) < 0x00010000u ||
        header_size < 92 || header_size > block_size)
        return QBOOT_PART_E_INVALID;

    saved_header_crc = le32(header + 16);
    memset(header + 16, 0, 4);
    crc = crc32_update(0xFFFFFFFFu, header, header_size) ^ 0xFFFFFFFFu;
    if (crc != saved_header_crc)
        return QBOOT_PART_E_INVALID;

    current_lba = le64(header + 24);
    backup_lba = le64(header + 32);
    first_usable = le64(header + 40);
    last_usable = le64(header + 48);
    entry_lba = le64(header + 72);
    entry_count = le32(header + 80);
    entry_size = le32(header + 84);
    expected_entries_crc = le32(header + 88);

    if (current_lba != 1 || backup_lba != total_blocks - 1u ||
        first_usable > last_usable || last_usable >= backup_lba ||
        entry_lba <= current_lba ||
        !entry_count || entry_count > GPT_MAX_ENTRY_COUNT ||
        entry_size < 128 || entry_size > GPT_MAX_ENTRY_SIZE ||
        (entry_size & 7u) != 0 ||
        !mul_u64(entry_count, entry_size, &table_bytes) ||
        table_bytes > GPT_MAX_TABLE_BYTES ||
        !mul_u64(entry_lba, block_size, &table_offset) ||
        !add_u64(table_offset, table_bytes, &table_end) ||
        !mul_u64(first_usable, block_size, &first_usable_byte) ||
        table_end > first_usable_byte || table_end > disk->byte_size)
        return QBOOT_PART_E_INVALID;

    /* Validate the entire entry-array CRC before exposing any partition. */
    crc = 0xFFFFFFFFu;
    for (i = 0; i < entry_count; ++i) {
        uint64_t offset;
        if (!mul_u64(i, entry_size, &offset) ||
            !add_u64(table_offset, offset, &offset))
            return QBOOT_PART_E_INVALID;
        if (disk->read(disk->context, offset, entry, entry_size) != 0)
            return QBOOT_PART_E_IO;
        crc = crc32_update(crc, entry, entry_size);
    }
    crc ^= 0xFFFFFFFFu;
    if (crc != expected_entries_crc)
        return QBOOT_PART_E_INVALID;

    table->scheme = QBOOT_PART_SCHEME_GPT;
    for (i = 0; i < entry_count; ++i) {
        qboot_partition part;
        uint64_t offset;
        uint64_t first;
        uint64_t last;

        if (!mul_u64(i, entry_size, &offset) ||
            !add_u64(table_offset, offset, &offset))
            return QBOOT_PART_E_INVALID;
        if (disk->read(disk->context, offset, entry, entry_size) != 0)
            return QBOOT_PART_E_IO;
        if (memcmp(entry, (uint8_t[16]){0}, 16) == 0)
            continue;

        first = le64(entry + 32);
        last = le64(entry + 40);
        if (first > last || first < first_usable || last > last_usable)
            return QBOOT_PART_E_INVALID;

        memset(&part, 0, sizeof(part));
        memcpy(part.type_guid, entry, 16);
        memcpy(part.unique_guid, entry + 16, 16);
        part.first_lba = first;
        part.last_lba = last;
        part.attributes = le64(entry + 48);
        part.scheme = QBOOT_PART_SCHEME_GPT;
        {
            int result = append_partition(table, &part);
            if (result != QBOOT_PART_OK)
                return result;
        }
    }

    return table->count ? QBOOT_PART_OK : QBOOT_PART_E_NOT_FOUND;
}

static int scan_mbr(
    const qboot_partition_disk *disk, qboot_partition_table *table) {
    uint8_t sector[512];
    unsigned i;

    if (disk->byte_size < sizeof(sector))
        return QBOOT_PART_E_INVALID;
    if (disk->read(disk->context, 0, sector, sizeof(sector)) != 0)
        return QBOOT_PART_E_IO;
    if (le16(sector + 510) != 0xAA55)
        return QBOOT_PART_E_NOT_FOUND;

    table->scheme = QBOOT_PART_SCHEME_MBR;
    for (i = 0; i < 4; ++i) {
        const uint8_t *raw = sector + 446 + i * 16;
        uint8_t type = raw[4];
        uint32_t first = le32(raw + 8);
        uint32_t count = le32(raw + 12);
        qboot_partition part;
        uint64_t end;

        if (!type || !count)
            continue;
        if (!add_u64(first, (uint64_t)count - 1u, &end) ||
            (end + 1u) > disk->byte_size >> 9)
            return QBOOT_PART_E_INVALID;

        memset(&part, 0, sizeof(part));
        part.first_lba = first;
        part.last_lba = end;
        part.mbr_type = type;
        part.scheme = QBOOT_PART_SCHEME_MBR;
        {
            int result = append_partition(table, &part);
            if (result != QBOOT_PART_OK)
                return result;
        }
    }

    return table->count ? QBOOT_PART_OK : QBOOT_PART_E_NOT_FOUND;
}

int qboot_partition_scan(
    const qboot_partition_disk *disk, qboot_partition_table *table) {
    uint8_t mbr[512];
    unsigned i;
    int protective = 0;
    int result;

    if (!disk || !disk->read || !table || disk->byte_size < 512)
        return QBOOT_PART_E_INVALID;
    memset(table, 0, sizeof(*table));

    if (disk->read(disk->context, 0, mbr, sizeof(mbr)) != 0)
        return QBOOT_PART_E_IO;
    if (le16(mbr + 510) != 0xAA55)
        return QBOOT_PART_E_NOT_FOUND;
    for (i = 0; i < 4; ++i)
        if (mbr[446 + i * 16 + 4] == 0xEE)
            protective = 1;

    if (protective) {
        result = scan_gpt(disk, table);
        if (result != QBOOT_PART_E_NOT_FOUND)
            return result;
        return QBOOT_PART_E_INVALID;
    }
    return scan_mbr(disk, table);
}

int qboot_partition_is_apple_hfs(const qboot_partition *partition) {
    static const uint8_t apple_hfs_guid[16] = {
        0x00, 0x53, 0x46, 0x48, 0x00, 0x00, 0xAA, 0x11,
        0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC
    };
    if (!partition)
        return 0;
    if (partition->scheme == QBOOT_PART_SCHEME_GPT)
        return memcmp(partition->type_guid, apple_hfs_guid, 16) == 0;
    if (partition->scheme == QBOOT_PART_SCHEME_MBR)
        return partition->mbr_type == 0xAF;
    return 0;
}
