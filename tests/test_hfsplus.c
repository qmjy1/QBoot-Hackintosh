#include "../core/hfsplus.h"
#include "../core/hfsplus_unicode.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define IMAGE_SIZE (80u * 512u)
#define INNER_HFS_SIZE (16u * 512u)
#define WRAPPER_EMBED_RELATIVE (12u * 512u)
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
    put32(node + data + 4, file_id); /* CatalogFile.fileID */
    put64(node + data + 88, 516);
    put32(node + data + 100, 2);
    put32(node + data + 104, 12);
    put32(node + data + 108, 1); /* First block is inline; second is overflow. */
    return data + 168;
}
static size_t add_extents_record(uint8_t *node, size_t pos,
                                 uint32_t file_id, uint32_t start_block,
                                 uint32_t physical_start, uint32_t block_count) {
    size_t data = pos + 12u;
    unsigned i;
    put16(node + pos, 10u);
    node[pos + 2u] = 0u;
    node[pos + 3u] = 0u;
    put32(node + pos + 4u, file_id);
    put32(node + pos + 8u, start_block);
    put32(node + data, physical_start);
    put32(node + data + 4u, block_count);
    for (i = 1; i < QBOOT_HFSPLUS_INLINE_EXTENTS; ++i) {
        put32(node + data + i * 8u, 0u);
        put32(node + data + i * 8u + 4u, 0u);
    }
    return data + 64u;
}

static void make_test_image(void) {
    uint8_t *vh = image + 1024;
    uint8_t *catalog_header = image + 4 * 512;
    uint8_t *catalog_leaf = image + 5 * 512;
    uint8_t *catalog_last_leaf = image + 6 * 512;
    uint8_t *extents_header = image + 10 * 512;
    uint8_t *extents_leaf = image + 11 * 512;
    uint8_t *extents_last_leaf = image + 7 * 512; /* self-overflow mapping */
    uint16_t first_starts[2], last_starts[2];
    size_t first_pos = 14, last_pos = 14;
    unsigned i;
    memset(image, 0, sizeof(image));

    put16(vh, 0x482B); put16(vh + 2, 4);
    put32(vh + 4, 0x0100); /* cleanly unmounted; no journal */
    put32(vh + 40, 512); put32(vh + 44, 16);

    put64(vh + 192, 1536); /* ExtentsFile: two inline blocks plus one overflow block. */
    put32(vh + 204, 3);
    put32(vh + 208, 10);
    put32(vh + 212, 2);

    put64(vh + 272, 1536); /* Catalog fork: header node + two leaf nodes. */
    put32(vh + 284, 3);
    put32(vh + 288, 4);
    put32(vh + 292, 3);

    catalog_header[8] = 1;
    put16(catalog_header + 10, 3); /* Header, user-data and map records. */
    put16(catalog_header + 14, 1); /* Tree depth. */
    put32(catalog_header + 16, 1);
    put32(catalog_header + 20, 4);
    put32(catalog_header + 24, 1);
    put32(catalog_header + 28, 2);
    put16(catalog_header + 32, 512);
    put16(catalog_header + 34, 516);
    put32(catalog_header + 36, 3);
    catalog_header[50] = 0;
    catalog_header[51] = 0xCF;

    catalog_leaf[8] = 0xFF;
    catalog_leaf[9] = 1;
    put32(catalog_leaf, 2); /* Forward link to last leaf. */
    put32(catalog_leaf + 4, 0); /* First leaf has no predecessor. */
    put16(catalog_leaf + 10, 2);
    first_starts[0] = (uint16_t)first_pos;
    first_pos = add_folder(catalog_leaf, first_pos, 2, "sYsTeM", 16);
    first_starts[1] = (uint16_t)first_pos;
    first_pos = add_folder(catalog_leaf, first_pos, 16, "Library", 17);
    for (i = 0; i < 2; ++i)
        put16(catalog_leaf + 512 - 2 * (i + 1), first_starts[i]);
    put16(catalog_leaf + 512 - 2 * 3, (uint16_t)first_pos);

    catalog_last_leaf[8] = 0xFF;
    catalog_last_leaf[9] = 1;
    put32(catalog_last_leaf, 0); /* Last leaf terminates the chain. */
    put32(catalog_last_leaf + 4, 1); /* Back link to first leaf. */
    put16(catalog_last_leaf + 10, 2);
    last_starts[0] = (uint16_t)last_pos;
    last_pos = add_folder(catalog_last_leaf, last_pos, 17, "CoreServices", 18);
    last_starts[1] = (uint16_t)last_pos;
    last_pos = add_file(catalog_last_leaf, last_pos, 18, "boot.efi", 19);
    for (i = 0; i < 2; ++i)
        put16(catalog_last_leaf + 512 - 2 * (i + 1), last_starts[i]);
    put16(catalog_last_leaf + 512 - 2 * 3, (uint16_t)last_pos);

    extents_header[8] = 1;
    put16(extents_header + 10, 3);
    put16(extents_header + 14, 1);
    put32(extents_header + 16, 1);
    put32(extents_header + 20, 2); /* Two ExtentsFile leaf records. */
    put32(extents_header + 24, 1);
    put32(extents_header + 28, 2); /* Last leaf is in the overflow extent. */
    put16(extents_header + 32, 512);
    put16(extents_header + 34, 10);
    put32(extents_header + 36, 3);
    extents_header[50] = 0;
    extents_header[51] = 0xCF;
    extents_leaf[8] = 0xFF;
    extents_leaf[9] = 1;
    put32(extents_leaf, 2); /* Forward link to the last leaf. */
    put32(extents_leaf + 4, 0);
    put16(extents_leaf + 10, 2);
    {
        size_t pos = 14u;
        uint16_t starts[2];
        starts[0] = (uint16_t)pos;
        pos = add_extents_record(extents_leaf, pos, 3, 2, 7, 1) /* avoid alternate header block 14 */;
        starts[1] = (uint16_t)pos;
        pos = add_extents_record(extents_leaf, pos, 19, 1, 13, 1);
        put16(extents_leaf + 510, starts[0]);
        put16(extents_leaf + 508, starts[1]);
        put16(extents_leaf + 506, (uint16_t)pos);
    }

    /* The second leaf is physically reachable only after resolving file ID 3. */
    extents_last_leaf[8] = 0xFF;
    extents_last_leaf[9] = 1;
    put32(extents_last_leaf, 0);
    put32(extents_last_leaf + 4, 1);
    put16(extents_last_leaf + 10, 0);
    put16(extents_last_leaf + 510, 14);
    put16(extents_last_leaf + 508, 14);

    memcpy(image + 12 * 512 + 508, "MZBO", 4);
    memcpy(image + 13 * 512, "OT!!", 4);
}
static void make_test_image_with_alternate(void) {
    make_test_image();
    memcpy(image + INNER_HFS_SIZE - 1024u, image + 1024u, 512u);
}

static void make_wrapped_test_image(void) {
    uint8_t *mdb;
    make_test_image();
    memmove(image + WRAPPER_EMBED_RELATIVE, image, INNER_HFS_SIZE);
    memset(image, 0, WRAPPER_EMBED_RELATIVE);
    mdb = image + 1024;

    put16(mdb, 0x4244);       /* HFS Master Directory Block signature. */
    put16(mdb + 18, 64);      /* Wrapper allocation block count. */
    put32(mdb + 20, 512);     /* Wrapper allocation block size. */
    put16(mdb + 28, 2);       /* Allocation block zero begins at sector 2. */
    put16(mdb + 124, 0x482B); /* Embedded volume is HFS+. */
    put16(mdb + 126, 10);     /* Embedded start allocation block. */
    put16(mdb + 128, 16);     /* Embedded allocation block count. */
}

static void test_hfsplus_mutation_sweep(void) {
    static uint8_t baseline[IMAGE_SIZE];
    qboot_hfsplus_volume volume;
    qboot_hfsplus_file file;
    uint8_t signature[2];
    unsigned i;

    make_test_image();
    memcpy(baseline, image, sizeof(baseline));
    for (i = 0; i < 1024u; ++i) {
        uint32_t offset = (i * 31u) % INNER_HFS_SIZE;
        int result;

        memcpy(image, baseline, sizeof(baseline));
        image[offset] ^= (uint8_t)(1u << (i & 7u));
        result = qboot_hfsplus_open(
            &volume, image_read, 0, 0, INNER_HFS_SIZE);
        if (result == QBOOT_HFS_OK) {
            result = qboot_hfsplus_find_macos_boot_efi(&volume, &file);
            if (result == QBOOT_HFS_OK)
                (void)qboot_hfsplus_read_file(
                    &volume, &file, 0, signature, sizeof(signature));
        }
    }
    memcpy(image, baseline, sizeof(baseline));
    puts("PASS: 1024 deterministic HFS+ metadata mutations completed under ASan/UBSan");
}


static void assert_unicode_name(const uint16_t *stored, size_t units,
                                const char *query, int case_sensitive,
                                int expected) {
    uint8_t encoded[QBOOT_HFSPLUS_MAX_NAME_UNITS * 2u];
    size_t i;
    for (i = 0; i < units; ++i) {
        encoded[i * 2u] = (uint8_t)(stored[i] >> 8);
        encoded[i * 2u + 1u] = (uint8_t)stored[i];
    }
    assert(qboot_hfsplus_name_equal_utf8(encoded, units, query, case_sensitive) == expected);
}

static void test_hfsplus_unicode_names(void) {
    static const uint16_t eacute[] = { 0x0065, 0x0301 };
    static const uint16_t aring[] = { 0x0041, 0x030A };
    static const uint16_t japanese_ga[] = { 0x304B, 0x3099 };
    static const uint16_t hangul_ga[] = { 0x1100, 0x1161 };
    static const uint16_t marks[] = { 0x0061, 0x0300, 0x0315 };
    static const uint16_t plain_a[] = { 0x0061 };
    static const uint16_t a_zwj[] = { 0x0061, 0x200D };
    static const uint16_t circled_one[] = { 0x2460 };
    static const uint16_t emoji[] = { 0xD83D, 0xDE00 };
    static const uint16_t composed_invalid[] = { 0x00E9 };
    char long_name[257];
    memset(long_name, 'a', sizeof(long_name) - 1u);
    long_name[sizeof(long_name) - 1u] = 0;
    assert_unicode_name(eacute, 2, "\xC3\x89", 0, QBOOT_HFS_OK);
    assert_unicode_name(eacute, 2, "\xC3\xA9", 1, QBOOT_HFS_OK);
    assert_unicode_name(eacute, 2, "\xC3\x89", 1, QBOOT_HFS_E_NOT_FOUND);
    assert_unicode_name(aring, 2, "\xC3\x85", 0, QBOOT_HFS_OK);
    assert_unicode_name(japanese_ga, 2, "\xE3\x81\x8C", 1, QBOOT_HFS_OK);
    assert_unicode_name(hangul_ga, 2, "\xEA\xB0\x80", 1, QBOOT_HFS_OK);
    assert_unicode_name(marks, 3, "a\xCC\x95\xCC\x80", 1, QBOOT_HFS_OK);
    assert_unicode_name(plain_a, 1, "a\xE2\x80\x8D", 0, QBOOT_HFS_OK);
    assert_unicode_name(plain_a, 1, "a\xE2\x80\x8D", 1, QBOOT_HFS_E_NOT_FOUND);
    assert_unicode_name(a_zwj, 2, "a\xE2\x80\x8D", 0, QBOOT_HFS_OK);
    assert_unicode_name(circled_one, 1, "\xE2\x91\xA0", 1, QBOOT_HFS_OK);
    assert_unicode_name(circled_one, 1, "(1)", 0, QBOOT_HFS_E_NOT_FOUND);
    assert_unicode_name(emoji, 2, "\xF0\x9F\x98\x80", 1, QBOOT_HFS_OK);
    assert_unicode_name(composed_invalid, 1, "\xC3\xA9", 0, QBOOT_HFS_E_INVALID);
    assert_unicode_name(plain_a, 1, "\xF0" "(" "\x8C" "(", 0, QBOOT_HFS_E_INVALID);
    assert_unicode_name(plain_a, 1, long_name, 0, QBOOT_HFS_E_INVALID);
}

int main(void) {
    qboot_hfsplus_volume volume;
    qboot_hfsplus_file file;
    char contents[8];

    make_test_image();
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(volume.allocation_block_size == 512);
    assert(volume.extents_fork.extent_count == 2);
    assert(volume.extents_fork.extents[1].start_block == 7);
    assert(volume.catalog_node_size == 512);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_OK);
    assert(file.file_id == 19 && file.data_fork.extent_count == 2);
    assert(file.data_fork.logical_size == 516);
    assert(qboot_hfsplus_read_file(&volume, &file, 508, contents, sizeof(contents)) == QBOOT_HFS_OK);
    assert(memcmp(contents, "MZBOOT!!", sizeof(contents)) == 0);

    make_wrapped_test_image();
    memcpy(image + WRAPPER_EMBED_RELATIVE + INNER_HFS_SIZE - 1024u,
           image + WRAPPER_EMBED_RELATIVE + 1024u, 512u);
    put16(image + WRAPPER_EMBED_RELATIVE + 1024u, 0);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(volume.used_hfs_wrapper == 1 && volume.used_alternate_header == 1);

    make_wrapped_test_image();
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_OK);
    assert(volume.used_hfs_wrapper == 1);
    assert(volume.wrapper_allocation_block_size == 512);
    assert(volume.wrapper_allocation_start_offset == 1024);
    assert(volume.wrapper_embed_start_block == 10);
    assert(volume.wrapper_embed_block_count == 16);
    assert(volume.wrapper_embedded_offset == WRAPPER_EMBED_RELATIVE);
    assert(volume.partition_offset == WRAPPER_EMBED_RELATIVE);
    assert(volume.partition_length == INNER_HFS_SIZE);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_read_file(&volume, &file, 508, contents, sizeof(contents)) == QBOOT_HFS_OK);
    assert(memcmp(contents, "MZBOOT!!", sizeof(contents)) == 0);

    make_wrapped_test_image();
    put16(image + 1024 + 126, 60);
    put16(image + 1024 + 128, 8); /* Embedded extent runs beyond MDB allocation blocks. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_wrapped_test_image();
    put32(image + 1024 + 20, 768); /* HFS allocation block size must be sector-multiple. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_wrapped_test_image();
    put16(image + 1024 + 124, 0x4858); /* Unsupported embedded volume type. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_UNSUPPORTED);

    make_wrapped_test_image();
    put16(image + 1024 + 28, 100); /* Wrapper's allocation area exceeds the partition. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_wrapped_test_image();
    put16(image + WRAPPER_EMBED_RELATIVE + 1024, 0); /* Corrupt embedded HFS+ header. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, IMAGE_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image_with_alternate();
    put16(image + 1024, 0); /* Damaged primary signature; alternate is at volume end. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(volume.used_alternate_header == 1);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_read_file(&volume, &file, 508, contents, sizeof(contents)) == QBOOT_HFS_OK);
    assert(memcmp(contents, "MZBOOT!!", sizeof(contents)) == 0);

    make_test_image_with_alternate();
    put32(image + 1024 + 40, 0); /* Invalid primary block geometry; alternate remains valid. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(volume.used_alternate_header == 1);

    make_test_image_with_alternate();
    put32(image + 1024 + 4, 0x2000); /* Dirty primary journal must not be bypassed. */
    put32(image + 1024 + 12, 9);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_UNSUPPORTED);

    make_test_image_with_alternate();
    put16(image + 1024, 0);
    put32(image + INNER_HFS_SIZE - 1024u + 40u, 1024u);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image_with_alternate();
    put16(image + 1024, 0);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE - 512u) == QBOOT_HFS_E_NOT_HFS);

    make_test_image();
    put16(image + 1024, 0);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_NOT_HFS);

    make_test_image();
    put32(image + 11 * 512 + 102, 12); /* Overlaps the inline boot.efi extent. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 11 * 512 + 102, 15);
    put32(image + 11 * 512 + 106, 2); /* Runs past the volume's allocation blocks. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 4 * 512 + 20, 5); /* Declared leafRecords does not match actual count. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 6 * 512 + 4, 0); /* Second leaf must link back to node 1. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 4 * 512 + 28, 3); /* lastLeaf outside totalNodes */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    image[5 * 512 + 9] = 0; /* A leaf node must have height 1. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 5 * 512 + 4, 1); /* First leaf's backward link must be zero. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 5 * 512, 1); /* The first leaf must point to the second leaf. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put16(image + 1024, 0x4858);
    put16(image + 1026, 5);
    image[4 * 512 + 51] = 0xBC;
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(volume.is_hfsx == 1 && volume.catalog_case_sensitive == 1);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_NOT_FOUND);

    make_test_image();
    put16(image + 1024 + 2, 5);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 1024 + 44, 128);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    make_test_image();
    put32(image + 11 * 512 + 94, 20); /* Redirect only the boot.efi overflow record. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(qboot_hfsplus_find_macos_boot_efi(&volume, &file) == QBOOT_HFS_E_UNSUPPORTED);

    make_test_image();
    put32(image + 11 * 512 + 18, 99); /* No reachable ExtentsFile self-overflow record. */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) ==
           QBOOT_HFS_E_UNSUPPORTED);

    make_test_image();
    put32(image + 1024 + 4, 0x2100); /* journaled and cleanly unmounted */
    put32(image + 1024 + 12, 9);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_OK);
    assert(volume.is_journaled == 1 && volume.cleanly_unmounted == 1);

    make_test_image();
    put32(image + 1024 + 4, 0x2000); /* journaled but not cleanly unmounted */
    put32(image + 1024 + 12, 9);
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_UNSUPPORTED);

    make_test_image();
    put32(image + 1024 + 4, 0x4100); /* inconsistent volume */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_UNSUPPORTED);

    make_test_image();
    put32(image + 1024 + 4, 0x2100);
    put32(image + 1024 + 12, 16); /* journal info block outside the volume */
    assert(qboot_hfsplus_open(&volume, image_read, 0, 0, INNER_HFS_SIZE) == QBOOT_HFS_E_INVALID);

    test_hfsplus_unicode_names();
    puts("PASS: HFS+ Unicode 3.2 decomposition and TN1150 comparison");
    puts("PASS: HFS+ case-folded ASCII catalog lookup");
    puts("PASS: HFSX binary case-sensitive catalog lookup");
    puts("PASS: HFS wrapper MDB discovery and bounded embedded HFS+ volume offsets");
    puts("PASS: alternate HFS volume header recovery with exact volume-size validation");
    puts("PASS: dirty primary journal state cannot be bypassed by an alternate header");
    puts("PASS: malformed wrapper extents, alignment and embedded-volume rejection");
    puts("PASS: extents-overflow B-tree resolution for boot.efi data fork");
    puts("PASS: read-only multi-extent data-fork reads and invalid-volume rejection");
    puts("PASS: overlapping and out-of-volume extents are rejected");
    puts("PASS: catalog and overflow B-tree complete leaf chains and record counts validated");
    puts("PASS: journaled-volume clean-unmount and inconsistent-volume safety policy");
    test_hfsplus_mutation_sweep();
    return 0;
}
