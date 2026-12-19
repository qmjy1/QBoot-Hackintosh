#include "../core/hfsplus.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define IMAGE_SIZE (16u * 512u)

static uint8_t image[IMAGE_SIZE];

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)(v >> 32));
    put32(p + 4, (uint32_t)v);
}

static int image_read(void *context, uint64_t offset, void *buffer, size_t length) {
    (void)context;
    if (offset > IMAGE_SIZE || length > IMAGE_SIZE - (size_t)offset)
        return -1;
    memcpy(buffer, image + (size_t)offset, length);
    return 0;
}

static size_t add_folder(uint8_t *node, size_t pos, unsigned index,
                         uint32_t parent, const char *name, uint32_t folder_id) {
    size_t n = strlen(name);
    size_t key_len = 6 + n * 2;
    size_t data;
    size_t i;
    (void)index;
    put16(node + pos, (uint16_t)key_len);
    put32(node + pos + 2, parent);
    put16(node + pos + 6, (uint16_t)n);
    for (i = 0; i < n; ++i)
        put16(node + pos + 8 + i * 2, (uint16_t)(unsigned char)name[i]);
    data = pos + 2 + key_len;
    put16(node + data, 1);
    put32(node + data + 8, folder_id);
    return data + 12;
}

static size_t add_file(uint8_t *node, size_t pos, unsigned index,
                       uint32_t parent, const char *name, uint32_t file_id) {
    size_t n = strlen(name);
    size_t key_len = 6 + n * 2;
    size_t data;
    size_t i;
    (void)index;
    put16(node + pos, (uint16_t)key_len);
    put32(node + pos + 2, parent);
    put16(node + pos + 6, (uint16_t)n);
    for (i = 0; i < n; ++i)
        put16(node + pos + 8 + i * 2, (uint16_t)(unsigned char)name[i]);
    data = pos + 2 + key_len;
    put16(node + data, 2);
    put32(node + data + 8, file_id);
    put64(node + data + 88, 516);
    put32(node + data + 100, 2);
    put32(node + data + 104, 6);
    put32(node + data + 108, 1);
    put32(node + data + 112, 8);
    put32(node + data + 116, 1);
    return data + 168;
}

static void make_test_image(void) {
    uint8_t *vh = image + 1024;
    uint8_t *header_node = image + 4 * 512;
    uint8_t *leaf = image + 5 * 512;
    size_t pos = 14;
    uint16_t starts[4];
    unsigned i;

    memset(image, 0, sizeof(image));
    put16(vh, 0x482B);            /* H+ */
    put16(vh + 2, 4);
    put32(vh + 40, 512);          /* Allocation block size */
    put32(vh + 44, 16);           /* Total allocation blocks */
    put64(vh + 272, 1024);        /* Catalog fork logical size */
    put32(vh + 284, 2);           /* Catalog fork total blocks */
    put32(vh + 288, 4);           /* Catalog extent start */
    put32(vh + 292, 2);           /* Catalog extent length */

    header_node[8] = 1;           /* B-tree header node */
    put16(header_node + 10, 3);
    put32(header_node + 16, 1);   /* Root node */
    put32(header_node + 20, 4);   /* Leaf records */
    put32(header_node + 24, 1);   /* First leaf */
    put32(header_node + 28, 1);   /* Last leaf */
    put16(header_node + 32, 512); /* Node size */
    put32(header_node + 36, 2);   /* Total nodes: packed header record offset 22 + 14 */
    header_node[51] = 0xCF;       /* HFS case-folding catalog key compare */

    leaf[8] = 0xFF;               /* Leaf node */
    put16(leaf + 10, 4);
    starts[0] = (uint16_t)pos;
    pos = add_folder(leaf, pos, 0, 2, "sYsTeM", 16);
    starts[1] = (uint16_t)pos;
    pos = add_folder(leaf, pos, 1, 16, "Library", 17);
    starts[2] = (uint16_t)pos;
    pos = add_folder(leaf, pos, 2, 17, "CoreServices", 18);
    starts[3] = (uint16_t)pos;
    pos = add_file(leaf, pos, 3, 18, "boot.efi", 19);
    for (i = 0; i < 4; ++i)
        put16(leaf + 512 - 2 * (i + 1), starts[i]);
    put16(leaf + 512 - 2 * 5, (uint16_t)pos);

    memcpy(image + 6 * 512 + 508, "MZBO", 4);
    memcpy(image + 8 * 512, "OT!!", 4);
}

int main(void) {
    qboot_hfsplus_volume volume;
    qboot_hfsplus_file file;
    char contents[8];

    make_test_image();
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(volume.allocation_block_size == 512);
    assert(volume.catalog_node_size == 512);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_OK);
    assert(file.file_id == 19);
    assert(file.data_fork.logical_size == 516);
    assert(qboot_hfsplus_read_file(&volume, &file, 508, contents, sizeof(contents)) == QBOOT_HFS_OK);
    assert(memcmp(contents, "MZBOOT!!", sizeof(contents)) == 0);

    image[1024] = 0;
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_NOT_HFS);

    make_test_image();
    put16(image + 1024, 0x4858); /* HFSX */
    put16(image + 1024 + 2, 5);
    image[5 * 512 + 51] = 0xBC; /* HFSX binary, case-sensitive keys */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(volume.is_hfsx == 1);
    assert(volume.catalog_case_sensitive == 1);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_NOT_FOUND);

    make_test_image();
    put16(image + 1024 + 2, 5); /* H+ must carry version 4. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 1024 + 44, 128);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    puts("PASS: HFS+ case-folded ASCII catalog lookup");
    puts("PASS: HFSX binary case-sensitive catalog lookup");
    puts("PASS: /System/Library/CoreServices/boot.efi discovery");
    puts("PASS: read-only data-fork access and invalid-volume rejection");
    return 0;
}
