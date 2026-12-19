#include "partition.h"

#include <string.h>

#define GPT_MAX_ENTRY_SIZE 4096u
#define GPT_MAX_ENTRY_COUNT 4096u
#define GPT_MAX_TABLE_BYTES (16u * 1024u * 1024u)
#define MBR_MAX_EBR_DEPTH 32u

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
    if (UINT64_MAX - a < b) return 0;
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
static int valid_block_size(uint32_t size) {
    return size >= 512u && size <= 4096u && (size & (size - 1u)) == 0;
}
static unsigned block_shift(uint32_t size) {
    unsigned shift = 0;
    while (size > 1u) {
        size >>= 1;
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
static int ranges_overlap(uint64_t a_first, uint64_t a_last,
                          uint64_t b_first, uint64_t b_last) {
    return a_first <= b_last && b_first <= a_last;
}
static int append_partition(qboot_partition_table *table,
                            const qboot_partition *partition) {
    uint32_t i;
    for (i = 0; i < table->count; ++i) {
        if (ranges_overlap(partition->first_lba, partition->last_lba,
                           table->entries[i].first_lba, table->entries[i].last_lba))
            return QBOOT_PART_E_INVALID;
        if (partition->scheme == QBOOT_PART_SCHEME_GPT &&
            table->entries[i].scheme == QBOOT_PART_SCHEME_GPT &&
            memcmp(partition->unique_guid, table->entries[i].unique_guid, 16) == 0)
            return QBOOT_PART_E_INVALID;
    }
    if (table->count >= QBOOT_PARTITION_MAX_ENTRIES)
        return QBOOT_PART_E_CAPACITY;
    table->entries[table->count++] = *partition;
    return QBOOT_PART_OK;
}

/* Static scratch keeps the early-boot parser bounded and allocation-free. */
static uint8_t g_gpt_header_scratch[4096];
static uint8_t g_gpt_entry_scratch[GPT_MAX_ENTRY_SIZE];

static int scan_gpt_at(const qboot_partition_disk *disk,
                       qboot_partition_table *table, uint64_t header_lba,
                       int backup_header) {
    uint8_t *header = g_gpt_header_scratch;
    uint8_t *entry = g_gpt_entry_scratch;
    uint32_t block_size = disk->logical_block_size ? disk->logical_block_size : 512u;
    uint32_t header_size, saved_header_crc, entry_count, entry_size;
    uint32_t expected_entries_crc, crc, i;
    uint64_t total_blocks, current_lba, backup_lba, first_usable, last_usable;
    uint64_t entry_lba, table_bytes, table_offset, table_end;
    uint64_t usable_start_byte, usable_end_byte, header_offset;
    unsigned shift;
    int result;

    memset(table, 0, sizeof(*table));
    if (!valid_block_size(block_size))
        return QBOOT_PART_E_INVALID;
    shift = block_shift(block_size);
    if ((disk->byte_size & ((uint64_t)block_size - 1u)) != 0)
        return QBOOT_PART_E_INVALID;
    total_blocks = disk->byte_size >> shift;
    if (total_blocks < 3u || header_lba >= total_blocks ||
        !mul_u64(header_lba, block_size, &header_offset))
        return QBOOT_PART_E_INVALID;
    if (disk->read(disk->context, header_offset, header, block_size) != 0)
        return QBOOT_PART_E_IO;
    if (memcmp(header, "EFI PART", 8) != 0)
        return QBOOT_PART_E_NOT_FOUND;

    header_size = le32(header + 12);
    if (le32(header + 8) < 0x00010000u ||
        header_size < 92u || header_size > block_size ||
        le32(header + 20) != 0)
        return QBOOT_PART_E_INVALID;
    saved_header_crc = le32(header + 16);
    memset(header + 16, 0, 4);
    crc = crc32_update(0xFFFFFFFFu, header, header_size) ^ 0xFFFFFFFFu;
    if (crc != saved_header_crc)
        return QBOOT_PART_E_INVALID;
    {
        int disk_guid_zero = 1;
        for (i = 0; i < 16; ++i)
            if (header[56 + i] != 0)
                disk_guid_zero = 0;
        if (disk_guid_zero)
            return QBOOT_PART_E_INVALID;
    }

    current_lba = le64(header + 24);
    backup_lba = le64(header + 32);
    first_usable = le64(header + 40);
    last_usable = le64(header + 48);
    entry_lba = le64(header + 72);
    entry_count = le32(header + 80);
    entry_size = le32(header + 84);
    expected_entries_crc = le32(header + 88);

    if (current_lba != header_lba ||
        (backup_header
            ? (current_lba != total_blocks - 1u || backup_lba != 1u)
            : (current_lba != 1u || backup_lba != total_blocks - 1u)) ||
        first_usable > last_usable || last_usable >= total_blocks ||
        first_usable <= 1u ||
        !entry_count || entry_count > GPT_MAX_ENTRY_COUNT ||
        entry_size < 128u || entry_size > GPT_MAX_ENTRY_SIZE ||
        (entry_size & 7u) != 0 ||
        !mul_u64(entry_count, entry_size, &table_bytes) ||
        table_bytes > GPT_MAX_TABLE_BYTES ||
        !mul_u64(entry_lba, block_size, &table_offset) ||
        !add_u64(table_offset, table_bytes, &table_end) ||
        !mul_u64(first_usable, block_size, &usable_start_byte) ||
        !mul_u64(last_usable + 1u, block_size, &usable_end_byte) ||
        table_end > disk->byte_size)
        return QBOOT_PART_E_INVALID;

    if (!backup_header) {
        if (entry_lba <= current_lba || table_end > usable_start_byte)
            return QBOOT_PART_E_INVALID;
    } else {
        uint64_t backup_offset;
        if (!mul_u64(current_lba, block_size, &backup_offset) ||
            entry_lba <= last_usable || table_offset < usable_end_byte ||
            table_end > backup_offset)
            return QBOOT_PART_E_INVALID;
    }

    crc = 0xFFFFFFFFu;
    for (i = 0; i < entry_count; ++i) {
        uint64_t delta, offset;
        if (!mul_u64(i, entry_size, &delta) ||
            !add_u64(table_offset, delta, &offset))
            return QBOOT_PART_E_INVALID;
        if (disk->read(disk->context, offset, entry, entry_size) != 0)
            return QBOOT_PART_E_IO;
        crc = crc32_update(crc, entry, entry_size);
    }
    if ((crc ^ 0xFFFFFFFFu) != expected_entries_crc)
        return QBOOT_PART_E_INVALID;

    table->scheme = QBOOT_PART_SCHEME_GPT;
    for (i = 0; i < entry_count; ++i) {
        qboot_partition part;
        uint64_t delta, offset, first, last;
        uint32_t j;
        int unique_zero = 1;
        if (!mul_u64(i, entry_size, &delta) ||
            !add_u64(table_offset, delta, &offset))
            return QBOOT_PART_E_INVALID;
        if (disk->read(disk->context, offset, entry, entry_size) != 0)
            return QBOOT_PART_E_IO;
        if (memcmp(entry, (uint8_t[16]){0}, 16) == 0)
            continue;
        first = le64(entry + 32);
        last = le64(entry + 40);
        if (first > last || first < first_usable || last > last_usable)
            return QBOOT_PART_E_INVALID;
        for (j = 0; j < 16; ++j)
            if (entry[16 + j]) unique_zero = 0;
        if (unique_zero)
            return QBOOT_PART_E_INVALID;
        memset(&part, 0, sizeof(part));
        memcpy(part.type_guid, entry, 16);
        memcpy(part.unique_guid, entry + 16, 16);
        part.first_lba = first;
        part.last_lba = last;
        part.attributes = le64(entry + 48);
        part.scheme = QBOOT_PART_SCHEME_GPT;
        part.partition_number = i + 1u;
        result = append_partition(table, &part);
        if (result != QBOOT_PART_OK)
            return result;
    }
    return table->count ? QBOOT_PART_OK : QBOOT_PART_E_NOT_FOUND;
}

static int scan_gpt(const qboot_partition_disk *disk,
                    qboot_partition_table *table) {
    uint32_t block_size = disk->logical_block_size ? disk->logical_block_size : 512u;
    uint64_t total_blocks;
    unsigned shift;
    int primary, backup;
    if (!valid_block_size(block_size))
        return QBOOT_PART_E_INVALID;
    shift = block_shift(block_size);
    if ((disk->byte_size & ((uint64_t)block_size - 1u)) != 0)
        return QBOOT_PART_E_INVALID;
    total_blocks = disk->byte_size >> shift;
    if (total_blocks < 3u)
        return QBOOT_PART_E_INVALID;

    primary = scan_gpt_at(disk, table, 1u, 0);
    if (primary == QBOOT_PART_OK || primary == QBOOT_PART_E_IO)
        return primary;
    backup = scan_gpt_at(disk, table, total_blocks - 1u, 1);
    if (backup == QBOOT_PART_OK || backup == QBOOT_PART_E_IO)
        return backup;
    return (primary == QBOOT_PART_E_NOT_FOUND &&
            backup == QBOOT_PART_E_NOT_FOUND)
        ? QBOOT_PART_E_NOT_FOUND : QBOOT_PART_E_INVALID;
}

static int is_extended_mbr_type(uint8_t type) {
    return type == 0x05u || type == 0x0Fu || type == 0x85u;
}

static int valid_mbr_status(uint8_t status) {
    return status == 0x00u || status == 0x80u;
}

static int append_mbr_partition(qboot_partition_table *table, uint8_t type,
                                uint64_t first, uint64_t last,
                                uint32_t partition_number) {
    qboot_partition part;
    memset(&part, 0, sizeof(part));
    part.first_lba = first;
    part.last_lba = last;
    part.mbr_type = type;
    part.scheme = QBOOT_PART_SCHEME_MBR;
    part.partition_number = partition_number;
    return append_partition(table, &part);
}

static int scan_ebr_chain(const qboot_partition_disk *disk,
                          qboot_partition_table *table,
                          uint32_t block_size, uint64_t disk_blocks,
                          uint64_t ext_base, uint64_t ext_last) {
    uint64_t current = ext_base;
    uint64_t visited[MBR_MAX_EBR_DEPTH];
    uint8_t sector[512];
    unsigned depth;
    uint32_t logical_partition_number = 5u;

    for (depth = 0; depth < MBR_MAX_EBR_DEPTH; ++depth) {
        uint64_t sector_offset;
        uint64_t next_ebr = 0;
        unsigned i;
        const uint8_t *logical;
        const uint8_t *link;
        uint8_t type;
        uint32_t relative, count;

        if (current < ext_base || current > ext_last || current >= disk_blocks)
            return QBOOT_PART_E_INVALID;
        for (i = 0; i < depth; ++i)
            if (visited[i] == current)
                return QBOOT_PART_E_INVALID;
        visited[depth] = current;
        if (!mul_u64(current, block_size, &sector_offset) ||
            disk->read(disk->context, sector_offset, sector, sizeof(sector)) != 0)
            return QBOOT_PART_E_IO;
        if (le16(sector + 510) != 0xAA55)
            return QBOOT_PART_E_INVALID;

        logical = sector + 446;
        link = sector + 462;
        if (!valid_mbr_status(logical[0]) || !valid_mbr_status(link[0]))
            return QBOOT_PART_E_INVALID;
        type = logical[4];
        relative = le32(logical + 8);
        count = le32(logical + 12);
        if (type || relative || count) {
            uint64_t first, last;
            if (!type || is_extended_mbr_type(type) || !relative || !count ||
                !add_u64(current, relative, &first) ||
                !add_u64(first, (uint64_t)count - 1u, &last) ||
                first <= current || first < ext_base ||
                last > ext_last || last >= disk_blocks)
                return QBOOT_PART_E_INVALID;
            {
                int result = append_mbr_partition(
                    table, type, first, last, logical_partition_number);
                if (result != QBOOT_PART_OK)
                    return result;
                ++logical_partition_number;
            }
        }

        if (!link[4] && !le32(link + 8) && !le32(link + 12))
            return QBOOT_PART_OK;
        if (!is_extended_mbr_type(link[4]) ||
            !valid_mbr_status(link[0]) || !le32(link + 8) || !le32(link + 12) ||
            !add_u64(ext_base, le32(link + 8), &next_ebr) ||
            next_ebr <= current || next_ebr > ext_last)
            return QBOOT_PART_E_INVALID;
        current = next_ebr;
    }
    return QBOOT_PART_E_UNSUPPORTED;
}

static int scan_mbr(const qboot_partition_disk *disk,
                    qboot_partition_table *table) {
    uint8_t sector[512];
    uint32_t block_size = disk->logical_block_size ? disk->logical_block_size : 512u;
    uint64_t disk_blocks, ext_base = 0, ext_last = 0;
    unsigned shift;
    int has_extended = 0;
    unsigned i;

    if (!valid_block_size(block_size) || disk->byte_size < sizeof(sector))
        return QBOOT_PART_E_INVALID;
    shift = block_shift(block_size);
    if ((disk->byte_size & ((uint64_t)block_size - 1u)) != 0)
        return QBOOT_PART_E_INVALID;
    disk_blocks = disk->byte_size >> shift;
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
        uint64_t last;
        if (!valid_mbr_status(raw[0]))
            return QBOOT_PART_E_INVALID;
        if (!type && !first && !count)
            continue;
        if (!type || !first || !count ||
            !add_u64(first, (uint64_t)count - 1u, &last) ||
            last >= disk_blocks)
            return QBOOT_PART_E_INVALID;
        if (is_extended_mbr_type(type)) {
            if (has_extended)
                return QBOOT_PART_E_INVALID;
            has_extended = 1;
            ext_base = first;
            ext_last = last;
            continue;
        }
        {
            int result = append_mbr_partition(table, type, first, last, i + 1u);
            if (result != QBOOT_PART_OK)
                return result;
        }
    }

    if (has_extended) {
        uint32_t j;
        for (j = 0; j < table->count; ++j)
            if (ranges_overlap(ext_base, ext_last,
                               table->entries[j].first_lba,
                               table->entries[j].last_lba))
                return QBOOT_PART_E_INVALID;
        {
            int result = scan_ebr_chain(disk, table, block_size, disk_blocks,
                                        ext_base, ext_last);
            if (result != QBOOT_PART_OK)
                return result;
        }
    }
    return table->count ? QBOOT_PART_OK : QBOOT_PART_E_NOT_FOUND;
}

int qboot_partition_scan(const qboot_partition_disk *disk,
                         qboot_partition_table *table) {
    uint8_t mbr[512];
    uint32_t block_size;
    unsigned shift, i;
    int protective = 0;
    if (!disk || !disk->read || !table || disk->byte_size < sizeof(mbr))
        return QBOOT_PART_E_INVALID;
    block_size = disk->logical_block_size ? disk->logical_block_size : 512u;
    if (!valid_block_size(block_size))
        return QBOOT_PART_E_INVALID;
    shift = block_shift(block_size);
    if ((disk->byte_size & ((uint64_t)block_size - 1u)) != 0)
        return QBOOT_PART_E_INVALID;
    (void)shift;
    memset(table, 0, sizeof(*table));
    if (disk->read(disk->context, 0, mbr, sizeof(mbr)) != 0)
        return QBOOT_PART_E_IO;
    if (le16(mbr + 510) != 0xAA55)
        return QBOOT_PART_E_NOT_FOUND;
    for (i = 0; i < 4; ++i)
        if (mbr[446 + i * 16 + 4] == 0xEE)
            protective = 1;
    if (protective)
        return scan_gpt(disk, table);
    return scan_mbr(disk, table);
}

int qboot_partition_is_apple_hfs(const qboot_partition *partition) {
    static const uint8_t apple_hfs_guid[16] = {
        0x00, 0x53, 0x46, 0x48, 0x00, 0x00, 0xAA, 0x11,
        0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC
    };
    if (!partition) return 0;
    if (partition->scheme == QBOOT_PART_SCHEME_GPT)
        return memcmp(partition->type_guid, apple_hfs_guid, 16) == 0;
    if (partition->scheme == QBOOT_PART_SCHEME_MBR)
        return partition->mbr_type == 0xAF;
    return 0;
}
