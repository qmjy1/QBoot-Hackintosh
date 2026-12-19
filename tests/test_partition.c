#include "../core/partition.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DISK_BYTES (128u * 512u)

static uint8_t disk_image[DISK_BYTES];

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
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

static void make_mbr(void) {
    memset(disk_image, 0, sizeof(disk_image));
    disk_image[446 + 4] = 0xAF;
    put32(disk_image + 446 + 8, 4);
    put32(disk_image + 446 + 12, 32);
    put16(disk_image + 510, 0xAA55);
}

int main(void) {
    qboot_partition_disk disk = {
        image_read, 0, DISK_BYTES, 512
    };
    qboot_partition_table table;

    make_gpt();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_GPT);
    assert(table.count == 1);
    assert(table.entries[0].first_lba == 40);
    assert(table.entries[0].last_lba == 90);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    disk_image[1024 + 10] ^= 0x01;
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_E_INVALID);

    make_mbr();
    assert(qboot_partition_scan(&disk, &table) == QBOOT_PART_OK);
    assert(table.scheme == QBOOT_PART_SCHEME_MBR);
    assert(table.count == 1);
    assert(table.entries[0].mbr_type == 0xAF);
    assert(qboot_partition_is_apple_hfs(&table.entries[0]));

    puts("PASS: GPT header and entry-array CRC validation");
    puts("PASS: Apple_HFS GPT GUID and MBR 0xAF detection");
    puts("PASS: corrupted GPT entry-array rejection");
    return 0;
}
