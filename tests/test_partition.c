#include "../core/partition.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DISK_BYTES (128u * 512u)
static uint8_t disk_image[DISK_BYTES];

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v); put32(p + 4, (uint32_t)(v >> 32));
}
static uint32_t crc32(const uint8_t *data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    for (i = 0; i < length; ++i) {
        unsigned bit;
        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return crc ^ 0xFFFFFFFFu;
}
static int image_read(void *context, uint64_t offset, void *buffer, size_t length) {
    (void)context;
    if (offset > DISK_BYTES || length > DISK_BYTES - (size_t)offset)
        return -1;
    memcpy(buffer, disk_image + (size_t)offset, length);
    return 0;
}
static void make_gpt(void) {
    uint8_t *mbr = disk_image;
    uint8_t *header = disk_image + 512;
    uint8_t *entries = disk_image + 1024;
    static const uint8_t apple_hfs_guid[16] = {
        0x00, 0x53, 0x46, 0x48, 0x00, 0x00, 0xAA, 0x11,
        0xAA, 0x11, 0x00, 0x30, 0x65, 0x43, 0xEC, 0xAC
    };
    memset(disk_image, 0, sizeof(disk_image));
    mbr[446 + 4] = 0xEE;
    put32(mbr + 446 + 8, 1);
    put32(mbr + 446 + 12, 127);
    put16(mbr + 510, 0xAA55);
    memcpy(header, "EFI PART", 8);
    put32(header + 8, 0x00010000);
    put32(header + 12, 92);
    header[56] = 0x11; /* Nonzero GPT disk GUID. */
    put64(header + 24, 1);
    put64(header + 32, 127);
    put64(header + 40, 34);
    put64(header + 48, 94);
    put64(header + 72, 2);
    put32(header + 80, 4);
    put32(header + 84, 128);
    memcpy(entries, apple_hfs_guid, 16);
    entries[16] = 0x44;
    put64(entries + 32, 40);
    put64(entries + 40, 90);
    put32(header + 88, crc32(entries, 4 * 128));
    put32(header + 16, crc32(header, 92));
}
static void make_backup_gpt(void) {
    uint8_t *header = disk_image + 127u * 512u;
    memcpy(disk_image + 126u * 512u, disk_image + 2u * 512u, 512u);
    memset(header, 0, 512);
    memcpy(header, "EFI PART", 8);
    put32(header + 8, 0x00010000);
    put32(header + 12, 92);
    header[56] = 0x11; /* Same disk GUID as the primary copy. */
    put64(header + 24, 127);
    put64(header + 32, 1);
    put64(header + 40, 34);
    put64(header + 48, 94);
    put64(header + 72, 126);
    put32(header + 80, 4);
    put32(header + 84, 128);
    put32(header + 88, crc32(disk_image + 126u * 512u, 4u * 128u));
    put32(header + 16, crc32(header, 92));
}
static void refresh_gpt_checksums(void) {
    uint8_t *header = disk_image + 512;
    uint8_t *entries = disk_image + 1024;
    put32(header + 88, crc32(entries, 4u * 128u));
    put32(header + 16, 0);
    put32(header + 16, crc32(header, 92));
}
static void make_mbr(void) {
    memset(disk_image, 0, sizeof(disk_image));
    disk_image[446 + 4] = 0xAF;
    put32(disk_image + 446 + 8, 4);
    put32(disk_image + 446 + 12, 32);
    put16(disk_image + 510, 0xAA55);
}
static void make_extended_mbr(void) {
    uint8_t *ebr1 = disk_image + 16u * 512u;
    uint8_t *ebr2 = disk_image + 32u * 512u;
    memset(disk_image, 0, sizeof(disk_image));
    disk_image[446 + 4] = 0x0F;
    put32(disk_image + 446 + 8, 16);
    put32(disk_image + 446 + 12, 96);
    put16(disk_image + 510, 0xAA55);

    ebr1[446 + 4] = 0xAF;
    put32(ebr1 + 446 + 8, 1);
    put32(ebr1 + 446 + 12, 8);
    ebr1[462 + 4] = 0x0F;
    put32(ebr1 + 462 + 8, 16);
    put32(ebr1 + 462 + 12, 80);
    put16(ebr1 + 510, 0xAA55);

    ebr2[446 + 4] = 0xAF;
    put32(ebr2 + 446 + 8, 1);
    put32(ebr2 + 446 + 12, 10);
    put16(ebr2 + 510, 0xAA55);
}
int main(void) {
    qboot_partition_disk disk = { image_read, 0, DISK_BYTES, 512 };
    qboot_partition_table table;

    make_gpt();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_GPT);
    assert(table.count == 1);
    assert(table.entries[0].first_lba == 40);
    assert(table.entries[0].last_lba == 90);
    assert(table.entries[0].partition_number == 1);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    make_backup_gpt();
    disk_image[512 + 16] ^= 0x01; /* Primary GPT header CRC is now invalid. */
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_GPT && table.count == 1);
    assert(table.entries[0].first_lba == 40);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    make_gpt();
    memcpy(disk_image + 1024 + 128, disk_image + 1024, 16);
    disk_image[1024 + 128 + 16] = 0x55; /* New, nonzero unique GUID. */
    put64(disk_image + 1024 + 128 + 32, 85);
    put64(disk_image + 1024 + 128 + 40, 94); /* Overlaps entry zero. */
    refresh_gpt_checksums();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);

    make_gpt();
    memcpy(disk_image + 1024 + 128, disk_image + 1024, 16);
    memcpy(disk_image + 1024 + 128 + 16, disk_image + 1024 + 16, 16);
    put64(disk_image + 1024 + 128 + 32, 91);
    put64(disk_image + 1024 + 128 + 40, 94); /* Non-overlapping but duplicate unique GUID. */
    refresh_gpt_checksums();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);

    make_gpt();
    disk_image[1024 + 10] ^= 0x01;
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);

    make_mbr();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_MBR);
    assert(table.count == 1);
    assert(table.entries[0].mbr_type == 0xAF);
    assert(table.entries[0].partition_number == 1);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    make_extended_mbr();
    {
        uint8_t *ebr2 = disk_image + 32u * 512u;
        ebr2[462 + 4] = 0x0F;
        put32(ebr2 + 462 + 8, 16); /* Back-edge to the current EBR. */
        put32(ebr2 + 462 + 12, 16);
        assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);
    }

    make_extended_mbr();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_MBR && table.count == 2);
    assert(table.entries[0].first_lba == 17 && table.entries[0].last_lba == 24);
    assert(table.entries[1].first_lba == 33 && table.entries[1].last_lba == 42);
    assert(table.entries[0].partition_number == 5);
    assert(table.entries[1].partition_number == 6);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    make_mbr();
    put32(disk_image + 446 + 8, 4);
    put32(disk_image + 446 + 12, 4);
    disk.logical_block_size = 4096;
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.entries[0].first_lba == 4 && table.entries[0].last_lba == 7);

    make_mbr();
    put32(disk_image + 446 + 8, 120);
    put32(disk_image + 446 + 12, 16);
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);
    disk.logical_block_size = 512;

    puts("PASS: primary GPT CRC validation and backup-header recovery");
    puts("PASS: Apple_HFS GPT GUID and legacy MBR 0xAF detection");
    puts("PASS: extended MBR EBR-chain logical partition discovery");
    puts("PASS: corrupt GPT entry arrays, overlapping partitions and duplicate GUID rejection");
    puts("PASS: EBR cycle rejection and valid/out-of-range 4Kn MBR bounds");
    return 0;
}
