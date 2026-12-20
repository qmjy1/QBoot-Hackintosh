#include "hfsplus.h"
#include "hfsplus_unicode.h"

#include <string.h>

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static uint64_t be64(const uint8_t *p) {
    return ((uint64_t)be32(p) << 32) | be32(p + 4);
}
static int add_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (UINT64_MAX - a < b) return 0;
    *out = a + b;
    return 1;
}
static int mul_u64(uint64_t a, uint64_t b, uint64_t *out) {
    uint32_t a_low = (uint32_t)a, a_high = (uint32_t)(a >> 32);
    uint32_t b_low = (uint32_t)b, b_high = (uint32_t)(b >> 32);
    uint64_t low_product, cross_one, cross_two, high;
    if (!a || !b) { *out = 0; return 1; }
    if (a_high && b_high) return 0;
    low_product = (uint64_t)a_low * b_low;
    cross_one = (uint64_t)a_high * b_low;
    cross_two = (uint64_t)a_low * b_high;
    if (cross_one > UINT32_MAX || cross_two > UINT32_MAX) return 0;
    high = (low_product >> 32) + cross_one + cross_two;
    if (high > UINT32_MAX) return 0;
    *out = (high << 32) | (uint32_t)low_product;
    return 1;
}

static uint64_t fork_described_blocks(const qboot_hfsplus_fork *fork) {
    uint64_t total = 0;
    uint32_t i;
    for (i = 0; i < fork->extent_count; ++i)
        total += fork->extents[i].block_count;
    return total;
}

static int extent_overlaps_existing(const qboot_hfsplus_fork *fork,
                                       uint32_t start_block,
                                       uint32_t block_count) {
    uint64_t end_block = (uint64_t)start_block + block_count;
    uint32_t i;
    for (i = 0; i < fork->extent_count; ++i) {
        uint64_t existing_end =
            (uint64_t)fork->extents[i].start_block +
            fork->extents[i].block_count;
        if ((uint64_t)start_block < existing_end &&
            (uint64_t)fork->extents[i].start_block < end_block)
            return 1;
    }
    return 0;
}

static int parse_fork(const uint8_t *raw, uint32_t volume_blocks,
                      qboot_hfsplus_fork *fork) {
    uint64_t described = 0;
    unsigned i;
    int empty_seen = 0;
    memset(fork, 0, sizeof(*fork));
    fork->logical_size = be64(raw);
    fork->total_blocks = be32(raw + 12);
    for (i = 0; i < QBOOT_HFSPLUS_INLINE_EXTENTS; ++i) {
        uint32_t start = be32(raw + 16 + i * 8);
        uint32_t count = be32(raw + 20 + i * 8);
        uint64_t end;
        if (!start && !count) {
            empty_seen = 1;
            continue;
        }
        if (empty_seen || !start || !count ||
            !add_u64(start, count, &end) || end > volume_blocks ||
            extent_overlaps_existing(fork, start, count))
            return QBOOT_HFS_E_INVALID;
        if (fork->extent_count >= QBOOT_HFSPLUS_MAX_EXTENTS)
            return QBOOT_HFS_E_INVALID;
        fork->extents[fork->extent_count].start_block = start;
        fork->extents[fork->extent_count].block_count = count;
        ++fork->extent_count;
        described += count;
    }
    if (described > fork->total_blocks)
        return QBOOT_HFS_E_INVALID;
    if (!fork->total_blocks && fork->logical_size)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

/* Shared scratch is bounded and intentionally single-threaded/non-reentrant. */
static uint8_t g_catalog_node_scratch[32768];

static int read_fork(const qboot_hfsplus_volume *v,
                     const qboot_hfsplus_fork *fork,
                     uint64_t offset, void *buffer, size_t length) {
    uint8_t *out = (uint8_t *)buffer;
    uint64_t request_end, extent_base = 0;
    uint32_t i;
    if (!v || !v->read || !v->allocation_block_size || !fork ||
        (!buffer && length) || fork->extent_count > QBOOT_HFSPLUS_MAX_EXTENTS)
        return QBOOT_HFS_E_INVALID;
    if (!add_u64(offset, (uint64_t)length, &request_end) ||
        request_end > fork->logical_size)
        return QBOOT_HFS_E_INVALID;

    for (i = 0; i < fork->extent_count && length; ++i) {
        uint64_t extent_bytes, extent_end, local, physical, physical_end;
        size_t chunk;
        if (!fork->extents[i].block_count ||
            !mul_u64(fork->extents[i].block_count,
                     v->allocation_block_size, &extent_bytes) ||
            !add_u64(extent_base, extent_bytes, &extent_end))
            return QBOOT_HFS_E_INVALID;
        if (offset >= extent_end) {
            extent_base = extent_end;
            continue;
        }
        local = offset > extent_base ? offset - extent_base : 0;
        if (!mul_u64(fork->extents[i].start_block,
                     v->allocation_block_size, &physical) ||
            !add_u64(physical, local, &physical))
            return QBOOT_HFS_E_INVALID;
        chunk = (size_t)(extent_bytes - local);
        if (chunk > length) chunk = length;
        if (!add_u64(physical, (uint64_t)chunk, &physical_end) ||
            physical_end > v->volume_length ||
            !add_u64(v->partition_offset, physical, &physical))
            return QBOOT_HFS_E_INVALID;
        if (v->read(v->context, physical, out, chunk) != 0)
            return QBOOT_HFS_E_IO;
        offset += chunk;
        out += chunk;
        length -= chunk;
        extent_base = extent_end;
    }
    return length ? QBOOT_HFS_E_UNSUPPORTED : QBOOT_HFS_OK;
}

typedef struct {
    uint16_t tree_depth;
    uint16_t node_size;
    uint16_t max_key_length;
    uint32_t root_node;
    uint32_t leaf_records;
    uint32_t first_leaf;
    uint32_t last_leaf;
    uint32_t total_nodes;
    uint8_t key_compare_type;
} qboot_btree_header;

static int parse_btree_header(const uint8_t *node, uint64_t fork_length,
                              uint16_t minimum_key_length, int allow_empty,
                              qboot_btree_header *header) {
    uint64_t required_size;
    uint32_t free_nodes;
    uint8_t key_compare_type;

    if (!node || !header || node[8] != 1u || node[9] != 0u ||
        be16(node + 10u) < 3u)
        return QBOOT_HFS_E_INVALID;

    memset(header, 0, sizeof(*header));
    header->tree_depth = be16(node + 14u);
    header->root_node = be32(node + 16u);
    header->leaf_records = be32(node + 20u);
    header->first_leaf = be32(node + 24u);
    header->last_leaf = be32(node + 28u);
    header->node_size = be16(node + 32u);
    header->max_key_length = be16(node + 34u);
    header->total_nodes = be32(node + 36u);
    free_nodes = be32(node + 40u);
    key_compare_type = node[51u];
    header->key_compare_type = key_compare_type;

    if (node[50u] != 0u ||
        (key_compare_type != 0xCFu && key_compare_type != 0xBCu) ||
        header->node_size < 512u ||
        header->node_size > sizeof(g_catalog_node_scratch) ||
        (header->node_size & (header->node_size - 1u)) != 0u ||
        header->max_key_length < minimum_key_length ||
        header->max_key_length > 516u ||
        !header->total_nodes ||
        header->total_nodes < 2u ||
        free_nodes >= header->total_nodes ||
        !mul_u64(header->total_nodes, header->node_size, &required_size) ||
        required_size > fork_length)
        return QBOOT_HFS_E_INVALID;

    if (!header->tree_depth || !header->root_node ||
        !header->leaf_records || !header->first_leaf ||
        !header->last_leaf) {
        if (!allow_empty ||
            header->tree_depth || header->root_node ||
            header->leaf_records || header->first_leaf ||
            header->last_leaf)
            return QBOOT_HFS_E_INVALID;
        return QBOOT_HFS_OK;
    }

    if (header->root_node >= header->total_nodes ||
        header->first_leaf >= header->total_nodes ||
        header->last_leaf >= header->total_nodes ||
        header->tree_depth > header->total_nodes)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

static int read_btree_leaf_node(
    const qboot_hfsplus_volume *v,
    const qboot_hfsplus_fork *fork,
    uint32_t node_size,
    uint32_t total_nodes,
    uint32_t last_leaf,
    uint32_t node_id,
    uint32_t previous_node,
    uint8_t *buffer,
    uint32_t *next_node,
    uint16_t *record_count) {
    int result;
    uint32_t next;
    if (!v || !fork || !buffer || !next_node || !record_count ||
        !node_size || !total_nodes || !node_id ||
        node_id >= total_nodes || !last_leaf || last_leaf >= total_nodes)
        return QBOOT_HFS_E_INVALID;

    result = read_fork(v, fork, (uint64_t)node_id * node_size,
                       buffer, node_size);
    if (result != QBOOT_HFS_OK)
        return result;
    if (buffer[8] != 0xFFu || buffer[9] != 1u ||
        be32(buffer + 4u) != previous_node)
        return QBOOT_HFS_E_INVALID;

    next = be32(buffer);
    if (next >= total_nodes || next == node_id ||
        (node_id == last_leaf ? next != 0u : next == 0u))
        return QBOOT_HFS_E_INVALID;

    *next_node = next;
    *record_count = be16(buffer + 10u);
    if ((uint64_t)(*record_count + 1u) * 2u > node_size - 14u)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

static int validate_btree_leaf_chain(
    const qboot_hfsplus_volume *v,
    const qboot_hfsplus_fork *fork,
    uint32_t node_size,
    uint32_t total_nodes,
    uint32_t first_leaf,
    uint32_t last_leaf,
    uint32_t expected_leaf_records) {
    uint32_t node_id = first_leaf;
    uint32_t previous_node = 0;
    uint32_t visited = 0;
    uint32_t total_records = 0;
    uint32_t final_node = 0;

    if (!first_leaf || !last_leaf || first_leaf >= total_nodes ||
        last_leaf >= total_nodes)
        return QBOOT_HFS_E_INVALID;

    while (node_id) {
        uint32_t next;
        uint16_t record_count;
        int result;

        if (visited++ >= total_nodes)
            return QBOOT_HFS_E_INVALID;
        result = read_btree_leaf_node(
            v, fork, node_size, total_nodes, last_leaf,
            node_id, previous_node, g_catalog_node_scratch,
            &next, &record_count);
        if (result != QBOOT_HFS_OK)
            return result;
        if (UINT32_MAX - total_records < record_count)
            return QBOOT_HFS_E_INVALID;
        total_records += record_count;
        final_node = node_id;
        if (node_id == last_leaf) {
            if (next != 0u)
                return QBOOT_HFS_E_INVALID;
            break;
        }
        if (!next)
            return QBOOT_HFS_E_INVALID;
        previous_node = node_id;
        node_id = next;
    }

    if (final_node != last_leaf || total_records != expected_leaf_records)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

static int resolve_extents_file_overflow(qboot_hfsplus_volume *v) {
    qboot_hfsplus_fork *fork = &v->extents_fork;
    uint64_t described = fork_described_blocks(fork);
    uint32_t node_id = v->extents_first_leaf;
    uint32_t previous_node = 0;
    uint32_t visited = 0;

    if (described > fork->total_blocks)
        return QBOOT_HFS_E_INVALID;
    if (described == fork->total_blocks)
        return QBOOT_HFS_OK;
    if (!node_id || !v->extents_node_size || !v->extents_total_nodes)
        return QBOOT_HFS_E_UNSUPPORTED;

    while (node_id && described < fork->total_blocks) {
        uint64_t node_offset, node_end, mapped_bytes;
        uint32_t next;
        uint16_t record_count;
        unsigned i;
        int result;

        if (visited++ >= v->extents_total_nodes)
            return QBOOT_HFS_E_INVALID;
        if (!mul_u64(node_id, v->extents_node_size, &node_offset) ||
            !add_u64(node_offset, v->extents_node_size, &node_end) ||
            !mul_u64(described, v->allocation_block_size, &mapped_bytes))
            return QBOOT_HFS_E_INVALID;

        /*
         * The ExtentsFile can only bootstrap itself through nodes already
         * covered by its inline/previously discovered extents. Never read
         * beyond that mapped prefix in an attempt to discover its mapping.
         */
        if (node_end > mapped_bytes)
            return QBOOT_HFS_E_UNSUPPORTED;

        result = read_btree_leaf_node(
            v, fork, v->extents_node_size, v->extents_total_nodes,
            v->extents_last_leaf, node_id, previous_node,
            g_catalog_node_scratch, &next, &record_count);
        if (result != QBOOT_HFS_OK)
            return result;

        for (i = 0; i < record_count && described < fork->total_blocks; ++i) {
            size_t start_pos = v->extents_node_size - 2u * (i + 1u);
            size_t end_pos = v->extents_node_size - 2u * (i + 2u);
            uint16_t start = be16(g_catalog_node_scratch + start_pos);
            uint16_t end = be16(g_catalog_node_scratch + end_pos);
            uint16_t key_length;
            const uint8_t *key;
            size_t data_offset;
            unsigned j;
            int empty_seen = 0;
            uint64_t before;

            if (start < 14u || end <= start ||
                end > v->extents_node_size -
                      (size_t)(record_count + 1u) * 2u ||
                (size_t)start + 2u > end)
                return QBOOT_HFS_E_INVALID;
            key_length = be16(g_catalog_node_scratch + start);
            if (key_length < 10u ||
                (size_t)start + 2u + key_length > end)
                return QBOOT_HFS_E_INVALID;

            key = g_catalog_node_scratch + start + 2u;
            if (key[0] != 0u || be32(key + 2u) != 3u ||
                be32(key + 6u) != described)
                continue;

            data_offset = (size_t)start + 2u + key_length;
            if (data_offset + 64u > end)
                return QBOOT_HFS_E_INVALID;
            before = described;

            for (j = 0; j < QBOOT_HFSPLUS_INLINE_EXTENTS; ++j) {
                const uint8_t *raw =
                    g_catalog_node_scratch + data_offset + j * 8u;
                uint32_t first = be32(raw);
                uint32_t count = be32(raw + 4u);
                uint64_t physical_end;

                if (!first && !count) {
                    empty_seen = 1;
                    continue;
                }
                if (empty_seen || !first || !count ||
                    !add_u64(first, count, &physical_end) ||
                    physical_end > v->total_allocation_blocks ||
                    extent_overlaps_existing(fork, first, count) ||
                    fork->extent_count >= QBOOT_HFSPLUS_MAX_EXTENTS ||
                    described + count > fork->total_blocks)
                    return QBOOT_HFS_E_INVALID;

                fork->extents[fork->extent_count].start_block = first;
                fork->extents[fork->extent_count].block_count = count;
                ++fork->extent_count;
                described += count;
            }
            if (described == before)
                return QBOOT_HFS_E_INVALID;
        }

        if (node_id == v->extents_last_leaf) {
            if (next != 0u)
                return QBOOT_HFS_E_INVALID;
            break;
        }
        previous_node = node_id;
        node_id = next;
    }

    return described == fork->total_blocks
        ? QBOOT_HFS_OK : QBOOT_HFS_E_UNSUPPORTED;
}

static int load_extents_tree(qboot_hfsplus_volume *v) {
    uint8_t prefix[512];
    qboot_btree_header header;
    uint64_t described;
    int result;

    if (!v->extents_fork.total_blocks || !v->extents_fork.logical_size)
        return QBOOT_HFS_OK;
    described = fork_described_blocks(&v->extents_fork);
    if (described > v->extents_fork.total_blocks)
        return QBOOT_HFS_E_INVALID;
    result = read_fork(v, &v->extents_fork, 0, prefix, sizeof(prefix));
    if (result != QBOOT_HFS_OK)
        return result;

    result = parse_btree_header(prefix, v->extents_fork.logical_size,
                                10u, 1, &header);
    if (result != QBOOT_HFS_OK)
        return result;

    v->extents_node_size = header.node_size;
    v->extents_total_nodes = header.total_nodes;
    v->extents_first_leaf = header.first_leaf;
    v->extents_last_leaf = header.last_leaf;
    v->extents_leaf_records = header.leaf_records;

    if (header.first_leaf) {
        result = resolve_extents_file_overflow(v);
        if (result != QBOOT_HFS_OK)
            return result;
        v->extents_tree_available = 1u;
        result = validate_btree_leaf_chain(
            v, &v->extents_fork, v->extents_node_size,
            v->extents_total_nodes, v->extents_first_leaf,
            v->extents_last_leaf, v->extents_leaf_records);
        if (result != QBOOT_HFS_OK)
            return result;
    } else if (described != v->extents_fork.total_blocks) {
        return QBOOT_HFS_E_UNSUPPORTED;
    }
    return QBOOT_HFS_OK;
}

static int resolve_fork_overflow(const qboot_hfsplus_volume *v,
                                 qboot_hfsplus_fork *fork,
                                 uint32_t file_id, uint8_t fork_type) {
    uint64_t described;
    uint32_t node_id, previous_node = 0, visited = 0;
    if (!v || !fork)
        return QBOOT_HFS_E_INVALID;
    described = fork_described_blocks(fork);
    if (described > fork->total_blocks)
        return QBOOT_HFS_E_INVALID;
    if (described == fork->total_blocks)
        return QBOOT_HFS_OK;
    if (!v->extents_tree_available || !v->extents_node_size ||
        !v->extents_total_nodes)
        return QBOOT_HFS_E_UNSUPPORTED;

    node_id = v->extents_first_leaf;
    while (node_id && described < fork->total_blocks) {
        uint32_t next;
        uint16_t record_count;
        unsigned i;
        int result;
        if (visited++ >= v->extents_total_nodes)
            return QBOOT_HFS_E_INVALID;
        result = read_btree_leaf_node(
            v, &v->extents_fork, v->extents_node_size,
            v->extents_total_nodes, v->extents_last_leaf,
            node_id, previous_node, g_catalog_node_scratch,
            &next, &record_count);
        if (result != QBOOT_HFS_OK)
            return result;

        for (i = 0; i < record_count && described < fork->total_blocks; ++i) {
            size_t start_pos = v->extents_node_size - 2u * (i + 1u);
            size_t end_pos = v->extents_node_size - 2u * (i + 2u);
            uint16_t start = be16(g_catalog_node_scratch + start_pos);
            uint16_t end = be16(g_catalog_node_scratch + end_pos);
            uint16_t key_length;
            size_t data_offset;
            const uint8_t *key;
            uint32_t key_file_id, key_start_block;
            uint64_t before;
            unsigned j;
            int empty_seen = 0;

            if (start < 14 || end <= start ||
                end > v->extents_node_size -
                      (size_t)(record_count + 1u) * 2u)
                return QBOOT_HFS_E_INVALID;
            if ((size_t)start + 2u > end)
                return QBOOT_HFS_E_INVALID;
            key_length = be16(g_catalog_node_scratch + start);
            if (key_length < 10u ||
                (size_t)start + 2u + key_length > end)
                return QBOOT_HFS_E_INVALID;
            key = g_catalog_node_scratch + start + 2u;
            key_file_id = be32(key + 2);
            key_start_block = be32(key + 6);
            if (key[0] != fork_type || key_file_id != file_id ||
                key_start_block != described)
                continue;

            data_offset = (size_t)start + 2u + key_length;
            if (data_offset + 64u > end)
                return QBOOT_HFS_E_INVALID;
            before = described;
            for (j = 0; j < QBOOT_HFSPLUS_INLINE_EXTENTS; ++j) {
                const uint8_t *raw = g_catalog_node_scratch + data_offset + j * 8u;
                uint32_t first = be32(raw);
                uint32_t count = be32(raw + 4);
                uint64_t extent_end;
                if (!first && !count) {
                    empty_seen = 1;
                    continue;
                }
                if (empty_seen || !first || !count ||
                    !add_u64(first, count, &extent_end) ||
                    extent_end > v->total_allocation_blocks ||
                    extent_overlaps_existing(fork, first, count) ||
                    fork->extent_count >= QBOOT_HFSPLUS_MAX_EXTENTS)
                    return QBOOT_HFS_E_INVALID;
                if (described + count > fork->total_blocks)
                    return QBOOT_HFS_E_INVALID;
                fork->extents[fork->extent_count].start_block = first;
                fork->extents[fork->extent_count].block_count = count;
                ++fork->extent_count;
                described += count;
            }
            if (described == before)
                return QBOOT_HFS_E_INVALID;
        }
        if (node_id == v->extents_last_leaf && next != 0u)
            return QBOOT_HFS_E_INVALID;
        previous_node = node_id;
        node_id = next;
    }
    if (described == fork->total_blocks)
        return QBOOT_HFS_OK;
    if (previous_node != v->extents_last_leaf)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_E_UNSUPPORTED;
}

static int hfs_header_identity_valid(const uint8_t *header) {
    uint16_t signature = be16(header);
    uint16_t version = be16(header + 2u);
    return (signature == 0x482Bu && version == 4u) ||
           (signature == 0x4858u && version == 5u);
}

static int hfs_header_geometry(const uint8_t *header,
                               uint64_t available_length,
                               int require_exact_length,
                               uint64_t *volume_length_out) {
    uint32_t block_size = be32(header + 40u);
    uint32_t total_blocks = be32(header + 44u);
    uint64_t volume_length;

    if (block_size < 512u || block_size > 1024u * 1024u ||
        (block_size & (block_size - 1u)) != 0u ||
        !total_blocks ||
        !mul_u64(block_size, total_blocks, &volume_length) ||
        volume_length > available_length ||
        (require_exact_length && volume_length != available_length))
        return 0;
    if (volume_length_out)
        *volume_length_out = volume_length;
    return 1;
}

/*
 * The Alternate Volume Header is stored 1024 bytes before the end of the
 * volume. It is only accepted when its geometry exactly covers the candidate
 * volume extent; a partition's trailing padding is not guessed to be part of
 * the filesystem.
 */
static int read_alternate_volume_header(
    qboot_hfsplus_read_fn read,
    void *context,
    uint64_t volume_offset,
    uint64_t available_length,
    uint8_t alternate_header[512],
    uint64_t *volume_length_out) {
    uint64_t alternate_offset;
    if (!read || !alternate_header || available_length < 1536u ||
        !add_u64(volume_offset, available_length - 1024u,
                 &alternate_offset))
        return QBOOT_HFS_E_NOT_FOUND;
    if (read(context, alternate_offset, alternate_header, 512u) != 0)
        return QBOOT_HFS_E_IO;
    if (!hfs_header_identity_valid(alternate_header))
        return QBOOT_HFS_E_NOT_FOUND;
    if (!hfs_header_geometry(alternate_header, available_length, 1,
                             volume_length_out))
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

int qboot_hfsplus_open(qboot_hfsplus_volume *v,
                       qboot_hfsplus_read_fn read, void *context,
                       uint64_t partition_offset, uint64_t partition_length) {
    uint8_t header[512];
    uint8_t alternate_header[512];
    uint8_t catalog_prefix[512];
    uint64_t header_offset, volume_length;
    uint8_t used_alternate_header = 0;
    uint64_t volume_offset = partition_offset;
    uint64_t available_length = partition_length;
    uint64_t wrapper_allocation_start = 0;
    uint64_t wrapper_embedded_relative = 0;
    uint64_t wrapper_embedded_length = 0;
    uint16_t signature;
    uint32_t block_size, total_blocks, attributes, journal_info_block;
    qboot_btree_header catalog_header_info;
    int used_wrapper = 0;
    uint16_t wrapper_embed_start = 0;
    uint16_t wrapper_embed_count = 0;
    uint32_t wrapper_block_size = 0;
    int result;

    if (!v || !read || partition_length < 1536)
        return QBOOT_HFS_E_INVALID;
    memset(v, 0, sizeof(*v));
    if (!add_u64(partition_offset, 1024, &header_offset))
        return QBOOT_HFS_E_INVALID;
    if (read(context, header_offset, header, sizeof(header)) != 0)
        return QBOOT_HFS_E_IO;

    signature = be16(header);
    if (signature == 0x4244) {
        /*
         * HFS Master Directory Block (MDB), with an embedded HFS+ volume.
         * TN1150 defines:
         *   drNmAlBlks      +18 (u16)
         *   drAlBlkSiz      +20 (u32)
         *   drAlBlSt        +28 (u16, 512-byte sectors)
         *   drEmbedSigWord +124 (u16, must be 'H+')
         *   drEmbedExtent  +126 (startBlock u16, blockCount u16)
         */
        uint16_t wrapper_block_count = be16(header + 18);
        uint16_t allocation_start_sector = be16(header + 28);
        uint16_t embedded_signature = be16(header + 124);
        uint64_t wrapper_length, wrapper_end;
        uint64_t embedded_block_end, embedded_block_delta;
        uint64_t embedded_end;

        wrapper_block_size = be32(header + 20);
        wrapper_embed_start = be16(header + 126);
        wrapper_embed_count = be16(header + 128);

        if (embedded_signature != 0x482B)
            return QBOOT_HFS_E_UNSUPPORTED;
        if (!wrapper_block_count ||
            wrapper_block_size < 512u ||
            (wrapper_block_size & 511u) != 0 ||
            !wrapper_embed_count ||
            !add_u64(wrapper_embed_start, wrapper_embed_count,
                     &embedded_block_end) ||
            embedded_block_end > wrapper_block_count)
            return QBOOT_HFS_E_INVALID;

        if (!mul_u64(allocation_start_sector, 512u,
                     &wrapper_allocation_start) ||
            !mul_u64(wrapper_block_count, wrapper_block_size,
                     &wrapper_length) ||
            !add_u64(wrapper_allocation_start, wrapper_length,
                     &wrapper_end) ||
            wrapper_end > partition_length)
            return QBOOT_HFS_E_INVALID;

        if (!mul_u64(wrapper_embed_start, wrapper_block_size,
                     &embedded_block_delta) ||
            !add_u64(wrapper_allocation_start, embedded_block_delta,
                     &wrapper_embedded_relative) ||
            !mul_u64(wrapper_embed_count, wrapper_block_size,
                     &wrapper_embedded_length) ||
            !add_u64(wrapper_embedded_relative, wrapper_embedded_length,
                     &embedded_end) ||
            wrapper_embedded_relative < 1536u ||
            embedded_end > wrapper_end ||
            wrapper_embedded_relative > partition_length ||
            wrapper_embedded_length >
                partition_length - wrapper_embedded_relative ||
            !add_u64(partition_offset, wrapper_embedded_relative,
                     &volume_offset) ||
            wrapper_embedded_length < 1536u)
            return QBOOT_HFS_E_INVALID;

        available_length = wrapper_embedded_length;
        if (!add_u64(volume_offset, 1024u, &header_offset))
            return QBOOT_HFS_E_INVALID;
        if (read(context, header_offset, header, sizeof(header)) != 0)
            return QBOOT_HFS_E_IO;
        signature = be16(header);
        used_wrapper = 1;
    }

    /*
     * A recognizable but dirty/inconsistent primary header is authoritative:
     * never use an older alternate header to bypass its journal safety flags.
     */
    signature = be16(header);
    if (signature == 0x482Bu || signature == 0x4858u) {
        uint32_t primary_attributes = be32(header + 4u);
        if ((primary_attributes & 0x4800u) != 0u ||
            ((primary_attributes & 0x2000u) != 0u &&
             (primary_attributes & 0x0100u) == 0u))
            return QBOOT_HFS_E_UNSUPPORTED;
    }

    if (!hfs_header_identity_valid(header) ||
        !hfs_header_geometry(header, available_length, 0, &volume_length)) {
        int primary_was_hfs = signature == 0x482Bu || signature == 0x4858u;
        int alternate_result = read_alternate_volume_header(
            read, context, volume_offset, available_length,
            alternate_header, &volume_length);
        if (alternate_result == QBOOT_HFS_OK) {
            memcpy(header, alternate_header, sizeof(header));
            used_alternate_header = 1;
            signature = be16(header);
        } else if (alternate_result == QBOOT_HFS_E_IO) {
            return alternate_result;
        } else if (alternate_result == QBOOT_HFS_E_INVALID ||
                   primary_was_hfs || used_wrapper) {
            return QBOOT_HFS_E_INVALID;
        } else {
            return QBOOT_HFS_E_NOT_HFS;
        }
    }

    if (used_wrapper && signature != 0x482Bu)
        return QBOOT_HFS_E_INVALID;
    signature = be16(header);
    block_size = be32(header + 40u);
    total_blocks = be32(header + 44u);
    attributes = be32(header + 4u);
    journal_info_block = be32(header + 12u);

    v->read = read;
    v->context = context;
    v->partition_offset = volume_offset;
    v->partition_length = available_length;
    v->volume_length = volume_length;
    v->allocation_block_size = block_size;
    v->total_allocation_blocks = total_blocks;
    v->is_hfsx = (uint8_t)(signature == 0x4858);
    v->used_hfs_wrapper = (uint8_t)used_wrapper;
    v->used_alternate_header = used_alternate_header;
    v->wrapper_embed_start_block = wrapper_embed_start;
    v->wrapper_embed_block_count = wrapper_embed_count;
    v->wrapper_allocation_block_size = wrapper_block_size;
    v->wrapper_allocation_start_offset = wrapper_allocation_start;
    v->wrapper_embedded_offset = wrapper_embedded_relative;
    v->volume_attributes = attributes;
    v->journal_info_block = journal_info_block;
    v->is_journaled = (uint8_t)((attributes & 0x2000u) != 0);
    v->cleanly_unmounted = (uint8_t)((attributes & 0x0100u) != 0);
    v->is_inconsistent = (uint8_t)((attributes & 0x4800u) != 0);

    /*
     * This reader never replays or writes an HFS+ journal. Do not inspect
     * catalog metadata from a journaled volume that was not cleanly unmounted.
     */
    if (v->is_inconsistent)
        return QBOOT_HFS_E_UNSUPPORTED;
    if (v->is_journaled) {
        if (journal_info_block >= total_blocks)
            return QBOOT_HFS_E_INVALID;
        if (!v->cleanly_unmounted)
            return QBOOT_HFS_E_UNSUPPORTED;
    }

    result = parse_fork(header + 192, total_blocks, &v->extents_fork);
    if (result != QBOOT_HFS_OK)
        return result;
    result = load_extents_tree(v);
    if (result != QBOOT_HFS_OK)
        return result;

    result = parse_fork(header + 272, total_blocks, &v->catalog_fork);
    if (result != QBOOT_HFS_OK)
        return result;
    result = resolve_fork_overflow(v, &v->catalog_fork, 4u, 0u);
    if (result != QBOOT_HFS_OK)
        return result;

    result = read_fork(v, &v->catalog_fork, 0,
                       catalog_prefix, sizeof(catalog_prefix));
    if (result != QBOOT_HFS_OK)
        return result;
    result = parse_btree_header(catalog_prefix,
                                v->catalog_fork.logical_size,
                                6u, 0, &catalog_header_info);
    if (result != QBOOT_HFS_OK)
        return result;
    if (catalog_header_info.key_compare_type != 0xCFu &&
        catalog_header_info.key_compare_type != 0xBCu)
        return QBOOT_HFS_E_UNSUPPORTED;

    v->catalog_node_size = catalog_header_info.node_size;
    v->catalog_total_nodes = catalog_header_info.total_nodes;
    v->catalog_first_leaf = catalog_header_info.first_leaf;
    v->catalog_last_leaf = catalog_header_info.last_leaf;
    v->catalog_leaf_records = catalog_header_info.leaf_records;
    v->catalog_case_sensitive =
        (uint8_t)(catalog_header_info.key_compare_type == 0xBCu);
    result = validate_btree_leaf_chain(
        v, &v->catalog_fork, v->catalog_node_size,
        v->catalog_total_nodes, v->catalog_first_leaf,
        v->catalog_last_leaf, v->catalog_leaf_records);
    if (result != QBOOT_HFS_OK)
        return result;
    return QBOOT_HFS_OK;
}

static int find_child(const qboot_hfsplus_volume *v, uint32_t parent_id,
                      const char *name, int want_folder, uint32_t *child_id,
                      qboot_hfsplus_fork *data_fork) {
    uint8_t *node = g_catalog_node_scratch;
    uint32_t node_id = v->catalog_first_leaf;
    uint32_t previous_node = 0;
    uint32_t visited = 0;

    while (node_id) {
        uint16_t record_count;
        uint32_t next;
        unsigned i;
        int result;

        if (visited++ >= v->catalog_total_nodes)
            return QBOOT_HFS_E_INVALID;
        result = read_btree_leaf_node(
            v, &v->catalog_fork, v->catalog_node_size,
            v->catalog_total_nodes, v->catalog_last_leaf,
            node_id, previous_node, node, &next, &record_count);
        if (result != QBOOT_HFS_OK)
            return result;

        for (i = 0; i < record_count; ++i) {
            size_t start_pos = v->catalog_node_size - 2u * (i + 1u);
            size_t end_pos = v->catalog_node_size - 2u * (i + 2u);
            uint16_t start = be16(node + start_pos);
            uint16_t end = be16(node + end_pos);
            uint16_t key_length;
            uint16_t name_units;
            uint32_t record_parent;
            size_t data_offset;
            uint16_t record_type;

            if (start < 14u || end <= start ||
                end > v->catalog_node_size -
                      (size_t)(record_count + 1u) * 2u ||
                (size_t)start + 8u > end)
                return QBOOT_HFS_E_INVALID;
            key_length = be16(node + start);
            if (key_length < 6u || key_length > 516u ||
                (size_t)start + 2u + key_length > end)
                return QBOOT_HFS_E_INVALID;
            name_units = be16(node + start + 6u);
            if (name_units > QBOOT_HFSPLUS_MAX_NAME_UNITS ||
                key_length != (uint16_t)(6u + name_units * 2u))
                return QBOOT_HFS_E_INVALID;

            record_parent = be32(node + start + 2u);
            if (record_parent != parent_id)
                continue;
            result = qboot_hfsplus_name_equal_utf8(
                node + start + 8u, name_units, name,
                v->catalog_case_sensitive);
            if (result == QBOOT_HFS_E_NOT_FOUND)
                continue;
            if (result != QBOOT_HFS_OK)
                return result;

            data_offset = (size_t)start + 2u + key_length;
            if (data_offset + 2u > end)
                return QBOOT_HFS_E_INVALID;
            record_type = be16(node + data_offset);
            if (want_folder) {
                if (record_type != 1u || data_offset + 12u > end)
                    return QBOOT_HFS_E_NOT_FOUND;
                *child_id = be32(node + data_offset + 8u);
                return *child_id ? QBOOT_HFS_OK : QBOOT_HFS_E_INVALID;
            }

            if (record_type != 2u || data_offset + 168u > end)
                return QBOOT_HFS_E_NOT_FOUND;
            /* CatalogFile.fileID is at +4; CatalogFolder.folderID is +8. */
            *child_id = be32(node + data_offset + 4u);
            if (!*child_id)
                return QBOOT_HFS_E_INVALID;
            return parse_fork(node + data_offset + 88u,
                              v->total_allocation_blocks, data_fork);
        }

        if (node_id == v->catalog_last_leaf)
            return QBOOT_HFS_E_NOT_FOUND;
        previous_node = node_id;
        node_id = next;
    }
    return QBOOT_HFS_E_INVALID;
}

int qboot_hfsplus_find_macos_boot_efi(const qboot_hfsplus_volume *v,
                                      qboot_hfsplus_file *file) {
    static const char *const folders[] = { "System", "Library", "CoreServices" };
    uint32_t parent = 2, child = 0;
    unsigned i;
    int result;
    if (!v || !file)
        return QBOOT_HFS_E_INVALID;
    memset(file, 0, sizeof(*file));
    for (i = 0; i < 3; ++i) {
        result = find_child(v, parent, folders[i], 1, &child, 0);
        if (result != QBOOT_HFS_OK)
            return result;
        parent = child;
    }
    result = find_child(v, parent, "boot.efi", 0, &child, &file->data_fork);
    if (result != QBOOT_HFS_OK)
        return result;
    file->file_id = child;
    return resolve_fork_overflow(v, &file->data_fork, child, 0u);
}

int qboot_hfsplus_read_file(const qboot_hfsplus_volume *v,
                            const qboot_hfsplus_file *file,
                            uint64_t offset, void *buffer, size_t length) {
    if (!file)
        return QBOOT_HFS_E_INVALID;
    return read_fork(v, &file->data_fork, offset, buffer, length);
}
