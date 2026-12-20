#ifndef QBOOT_HFSPLUS_H
#define QBOOT_HFSPLUS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QBOOT_HFSPLUS_INLINE_EXTENTS 8u
#define QBOOT_HFSPLUS_MAX_EXTENTS 64u
#define QBOOT_HFSPLUS_MAX_NAME_UNITS 255u

enum {
    QBOOT_HFS_OK = 0,
    QBOOT_HFS_E_IO = -1,
    QBOOT_HFS_E_INVALID = -2,
    QBOOT_HFS_E_UNSUPPORTED = -3,
    QBOOT_HFS_E_NOT_FOUND = -4,
    QBOOT_HFS_E_NOT_HFS = -5
};

typedef int (*qboot_hfsplus_read_fn)(
    void *context, uint64_t byte_offset, void *buffer, size_t length);

typedef struct {
    uint32_t start_block;
    uint32_t block_count;
} qboot_hfsplus_extent;

typedef struct {
    uint64_t logical_size;
    uint32_t total_blocks;
    uint32_t extent_count;
    qboot_hfsplus_extent extents[QBOOT_HFSPLUS_MAX_EXTENTS];
} qboot_hfsplus_fork;

typedef struct {
    uint32_t file_id;
    qboot_hfsplus_fork data_fork;
} qboot_hfsplus_file;

typedef struct {
    qboot_hfsplus_read_fn read;
    void *context;
    uint64_t partition_offset;
    uint64_t partition_length;
    uint64_t volume_length;
    uint32_t allocation_block_size;
    uint32_t total_allocation_blocks;
    uint32_t catalog_node_size;
    uint32_t catalog_total_nodes;
    uint32_t catalog_first_leaf;
    uint32_t catalog_last_leaf;
    uint32_t catalog_leaf_records;
    uint32_t extents_node_size;
    uint32_t extents_total_nodes;
    uint32_t extents_first_leaf;
    uint32_t extents_last_leaf;
    uint32_t extents_leaf_records;
    uint8_t extents_tree_available;
    uint8_t is_hfsx;
    uint8_t catalog_case_sensitive;
    uint8_t is_journaled;
    uint8_t cleanly_unmounted;
    uint8_t is_inconsistent;
    uint8_t used_hfs_wrapper;
    uint8_t used_alternate_header;
    uint16_t wrapper_embed_start_block;
    uint16_t wrapper_embed_block_count;
    uint32_t wrapper_allocation_block_size;
    uint64_t wrapper_allocation_start_offset;
    uint64_t wrapper_embedded_offset;
    uint32_t volume_attributes;
    uint32_t journal_info_block;
    qboot_hfsplus_fork extents_fork;
    qboot_hfsplus_fork catalog_fork;
} qboot_hfsplus_volume;

/* Opens HFS+ or HFSX read-only, including contiguous HFS-wrapper embeddings.
 * All offsets and lengths use bytes. Wrapper and embedded volumes are never written.
 */
int qboot_hfsplus_open(
    qboot_hfsplus_volume *volume,
    qboot_hfsplus_read_fn read,
    void *context,
    uint64_t partition_offset,
    uint64_t partition_length);

/* Finds /System/Library/CoreServices/boot.efi in the catalog B-tree. */
int qboot_hfsplus_find_macos_boot_efi(
    const qboot_hfsplus_volume *volume,
    qboot_hfsplus_file *file);

/* Reads a byte range from the discovered file's data fork. */
int qboot_hfsplus_read_file(
    const qboot_hfsplus_volume *volume,
    const qboot_hfsplus_file *file,
    uint64_t offset,
    void *buffer,
    size_t length);

#ifdef __cplusplus
}
#endif
#endif
