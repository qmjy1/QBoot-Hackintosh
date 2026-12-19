#include "../core/hfsplus.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define IMAGE_SIZE (16u * 512u)
static uint8_t image[IMAGE_SIZE];

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)(v >> 32)); put32(p + 4, (uint32_t)v);
}
static int image_read(void *context, uint64_t offset, void *buffer, size_t length) {
    (void)context;
    if (offset > IMAGE_SIZE || length > IMAGE_SIZE - (size_t)offset)
        return -1;
    memcpy(buffer, image + (size_t)offset, length);
    return 0;
}
static size_t add_folder(uint8_t *node, size_t pos, uint32_t parent,
                         const char *name, uint32_t folder_id) {
    size_t n = strlen(name), key_len = 6 + n * 2, data, i;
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
static size_t add_file(uint8_t *node, size_t pos, uint32_t parent,
                       const char *name, uint32_t file_id) {
    size_t n = strlen(name), key_len = 6 + n * 2, data, i;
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
    put32(node + data + 108, 1); /* First block is inline; second is overflow. */
    return data + 168;
}
static void make_test_image(void) {
    uint8_t *vh = image + 1024;
    uint8_t *catalog_header = image + 4 * 512;
    uint8_t *catalog_leaf = image + 5 * 512;
    uint8_t *extents_header = image + 10 * 512;
    uint8_t *extents_leaf = image + 11 * 512;
    size_t pos = 14;
    uint16_t starts[4];
    unsigned i;
    memset(image, 0, sizeof(image));

    put16(vh, 0x482B); put16(vh + 2, 4);
    put32(vh + 40, 512); put32(vh + 44, 16);

    put64(vh + 192, 1024); /* Extents-overflow B-tree fork. */
    put32(vh + 204, 2);
    put32(vh + 208, 10);
    put32(vh + 212, 2);

    put64(vh + 272, 1024); /* Catalog fork. */
    put32(vh + 284, 2);
    put32(vh + 288, 4);
    put32(vh + 292, 2);

    catalog_header[8] = 1;
    put32(catalog_header + 16, 1);
    put32(catalog_header + 20, 4);
    put32(catalog_header + 24, 1);
    put32(catalog_header + 28, 1);
    put16(catalog_header + 32, 512);
    put32(catalog_header + 36, 2);
    catalog_header[51] = 0xCF;

    catalog_leaf[8] = 0xFF;
    put16(catalog_leaf + 10, 4);
    starts[0] = (uint16_t)pos;
    pos = add_folder(catalog_leaf, pos, 2, "sYsTeM", 16);
    starts[1] = (uint16_t)pos;
    pos = add_folder(catalog_leaf, pos, 16, "Library", 17);
    starts[2] = (uint16_t)pos;
    pos = add_folder(catalog_leaf, pos, 17, "CoreServices", 18);
    starts[3] = (uint16_t)pos;
    pos = add_file(catalog_leaf, pos, 18, "boot.efi", 19);
    for (i = 0; i < 4; ++i)
        put16(catalog_leaf + 512 - 2 * (i + 1), starts[i]);
    put16(catalog_leaf + 512 - 2 * 5, (uint16_t)pos);

    extents_header[8] = 1;
    put32(extents_header + 24, 1);
    put16(extents_header + 32, 512);
    put32(extents_header + 36, 2);
    extents_leaf[8] = 0xFF;
    put16(extents_leaf + 10, 1);
    put16(extents_leaf + 14, 10); /* key length */
    extents_leaf[16] = 0;         /* data fork */
    put32(extents_leaf + 18, 19); /* boot.efi file ID */
    put32(extents_leaf + 22, 1);  /* first allocation block not inline */
    put32(extents_leaf + 24, 8);  /* physical start block */
    put32(extents_leaf + 28, 1);  /* physical block count */
    put16(extents_leaf + 510, 14);
    put16(extents_leaf + 508, 90);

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
    {
        int find_result = qboot_hfsplus_find_macos_boot_efi(&volume, &file);
        fprintf(stderr,
                "DEBUG find=%d file_id=%u inline=%u/%u first=%u count=%u "
                "tree=%u nodes=%u leaf=%u extfork=%u/%u "
                "leaf_kind=%u records=%u link=%u keylen=%u fork=%u id=%u start=%u "
                "data_first=%u data_count=%u\n",
                find_result, file.file_id, file.data_fork.extent_count,
                file.data_fork.total_blocks,
                file.data_fork.extents[0].start_block,
                file.data_fork.extents[0].block_count,
                volume.extents_tree_available, volume.extents_total_nodes,
                volume.extents_first_leaf, volume.extents_fork.extent_count,
                volume.extents_fork.total_blocks, image[11 * 512 + 8],
                (unsigned)((image[11 * 512 + 10] << 8) | image[11 * 512 + 11]),
                (unsigned)((image[11 * 512] << 24) | (image[11 * 512 + 1] << 16) |
                           (image[11 * 512 + 2] << 8) | image[11 * 512 + 3]),
                (unsigned)((image[11 * 512 + 14] << 8) | image[11 * 512 + 15]),
                image[11 * 512 + 16],
                (unsigned)((image[11 * 512 + 18] << 24) | (image[11 * 512 + 19] << 16) |
                           (image[11 * 512 + 20] << 8) | image[11 * 512 + 21]),
                (unsigned)((image[11 * 512 + 22] << 24) | (image[11 * 512 + 23] << 16) |
                           (image[11 * 512 + 24] << 8) | image[11 * 512 + 25]),
                (unsigned)((image[11 * 512 + 24] << 24) | (image[11 * 512 + 25] << 16) |
                           (image[11 * 512 + 26] << 8) | image[11 * 512 + 27]),
                (unsigned)((image[11 * 512 + 28] << 24) | (image[11 * 512 + 29] << 16) |
                           (image[11 * 512 + 30] << 8) | image[11 * 512 + 31]));
        assert(find_result == QBOOT_HFS_OK);
    }
    assert(file.file_id == 19 && file.data_fork.extent_count == 2);
    assert(file.data_fork.logical_size == 516);
    assert(qboot_hfsplus_read_file(&volume, &file, 508, contents, sizeof(contents)) == QBOOT_HFS_OK);
    assert(memcmp(contents, "MZBOOT!!", sizeof(contents)) == 0);

    make_test_image();
    put16(image + 1024, 0);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_NOT_HFS);

    make_test_image();
    put16(image + 1024, 0x4858);
    put16(image + 1026, 5);
    image[4 * 512 + 51] = 0xBC;
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(volume.is_hfsx == 1 && volume.catalog_case_sensitive == 1);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_NOT_FOUND);

    make_test_image();
    put16(image + 1024 + 2, 5);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 1024 + 44, 128);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put16(image + 11 * 512 + 10, 0); /* Remove the overflow record. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_UNSUPPORTED);

    puts("PASS: HFS+ case-folded ASCII catalog lookup");
    puts("PASS: HFSX binary case-sensitive catalog lookup");
    puts("PASS: extents-overflow B-tree resolution for boot.efi data fork");
    puts("PASS: read-only multi-extent data-fork reads and invalid-volume rejection");
    return 0;
}
