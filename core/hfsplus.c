#include "hfsplus.h"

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

static int parse_fork(
    const uint8_t *raw, uint32_t volume_blocks, qboot_hfsplus_fork *fork) {
    uint64_t described = 0;
    unsigned i;

    memset(fork, 0, sizeof(*fork));
    fork->logical_size = be64(raw);
    fork->total_blocks = be32(raw + 12);

    for (i = 0; i < QBOOT_HFSPLUS_MAX_EXTENTS; ++i) {
        uint32_t start = be32(raw + 16 + i * 8);
        uint32_t count = be32(raw + 20 + i * 8);
        uint64_t end;

        if (!start && !count)
            continue;
        if (!start || !count || !add_u64(start, count, &end) ||
            end > volume_blocks)
            return QBOOT_HFS_E_INVALID;
        fork->extents[i].start_block = start;
        fork->extents[i].block_count = count;
        described += count;
    }

    if (described > fork->total_blocks)
        return QBOOT_HFS_E_INVALID;
    if (described < fork->total_blocks)
        return QBOOT_HFS_E_UNSUPPORTED; /* Extents-overflow B-tree not implemented. */
    if (fork->logical_size && described == 0)
        return QBOOT_HFS_E_INVALID;
    return QBOOT_HFS_OK;
}

/* Shared scratch keeps the early-boot reader independent of a large stack. */
static uint8_t g_catalog_node_scratch[32768];

static int read_fork(
    const qboot_hfsplus_volume *v,
    const qboot_hfsplus_fork *fork,
    uint64_t offset,
    void *buffer,
    size_t length) {
    uint8_t *out = (uint8_t *)buffer;
    uint64_t end;
    uint64_t extent_base = 0;
    unsigned i;

    if (!v || !v->read || !v->allocation_block_size || !fork ||
        (!buffer && length))
        return QBOOT_HFS_E_INVALID;
    if (!add_u64(offset, (uint64_t)length, &end) || end > fork->logical_size)
        return QBOOT_HFS_E_INVALID;

    for (i = 0; i < QBOOT_HFSPLUS_MAX_EXTENTS && length; ++i) {
        uint64_t extent_bytes;
        uint64_t extent_end;
        uint64_t local;
        uint64_t physical;
        uint64_t physical_end;
        size_t chunk;

        if (!fork->extents[i].block_count)
            break;
        if (!mul_u64(fork->extents[i].block_count,
                     v->allocation_block_size, &extent_bytes) ||
            !add_u64(extent_base, extent_bytes, &extent_end))
            return QBOOT_HFS_E_INVALID;

        if (offset >= extent_end) {
            extent_base = extent_end;
            continue;
        }

        local = offset > extent_base ? offset - extent_base : 0;
        physical = (uint64_t)fork->extents[i].start_block *
                   v->allocation_block_size;
        if (!add_u64(physical, local, &physical))
            return QBOOT_HFS_E_INVALID;

        chunk = (size_t)(extent_bytes - local);
        if (chunk > length)
            chunk = length;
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

int qboot_hfsplus_open(
    qboot_hfsplus_volume *v,
    qboot_hfsplus_read_fn read,
    void *context,
    uint64_t partition_offset,
    uint64_t partition_length) {
    uint8_t header[512];
    uint64_t header_offset;
    uint64_t volume_length;
    uint64_t volume_end;
    uint16_t signature;
    uint32_t block_size;
    uint32_t total_blocks;
    int result;

    if (!v || !read || partition_length < 1536)
        return QBOOT_HFS_E_INVALID;
    memset(v, 0, sizeof(*v));
    if (!add_u64(partition_offset, 1024, &header_offset))
        return QBOOT_HFS_E_INVALID;
    if (read(context, header_offset, header, sizeof(header)) != 0)
        return QBOOT_HFS_E_IO;

    signature = be16(header);
    if (signature != 0x482B && signature != 0x4858)
        return QBOOT_HFS_E_NOT_HFS;
    if ((signature == 0x482B && be16(header + 2) != 4) ||
        (signature == 0x4858 && be16(header + 2) != 5))
        return QBOOT_HFS_E_INVALID;

    block_size = be32(header + 40);
    total_blocks = be32(header + 44);
    if (block_size < 512 || block_size > 1024u * 1024u ||
        (block_size & (block_size - 1u)) != 0 || !total_blocks ||
        !mul_u64(block_size, total_blocks, &volume_length) ||
        volume_length > partition_length ||
        !add_u64(partition_offset, volume_length, &volume_end))
        return QBOOT_HFS_E_INVALID;

    v->read = read;
    v->context = context;
    v->partition_offset = partition_offset;
    v->partition_length = partition_length;
    v->volume_length = volume_length;
    v->allocation_block_size = block_size;
    v->total_allocation_blocks = total_blocks;
    v->is_hfsx = (uint8_t)(signature == 0x4858);

    result = parse_fork(header + 272, total_blocks, &v->catalog_fork);
    if (result != QBOOT_HFS_OK)
        return result;

    {
        uint8_t node_prefix[512];
        uint32_t node_size;
        uint32_t total_nodes;
        uint32_t first_leaf;
        uint8_t compare_type;

        result = read_fork(v, &v->catalog_fork, 0,
                           node_prefix, sizeof(node_prefix));
        if (result != QBOOT_HFS_OK)
            return result;
        if (node_prefix[8] != 1)
            return QBOOT_HFS_E_INVALID;

        node_size = be16(node_prefix + 32);
        total_nodes = be32(node_prefix + 36);
        first_leaf = be32(node_prefix + 24);
        compare_type = node_prefix[51];
        if (compare_type != 0xCF && compare_type != 0xBC)
            return QBOOT_HFS_E_UNSUPPORTED;
        if (node_size < 512 || node_size > 32768 ||
            (node_size & (node_size - 1u)) != 0 ||
            !total_nodes || !first_leaf || first_leaf >= total_nodes ||
            (uint64_t)total_nodes * node_size > v->catalog_fork.logical_size)
            return QBOOT_HFS_E_INVALID;

        v->catalog_node_size = node_size;
        v->catalog_total_nodes = total_nodes;
        v->catalog_first_leaf = first_leaf;
        v->catalog_case_sensitive = (uint8_t)(compare_type == 0xBC);
    }

    return QBOOT_HFS_OK;
}

static int name_matches_ascii(
    const qboot_hfsplus_volume *v,
    const uint8_t *key, uint16_t key_length, const char *name) {
    uint16_t units;
    size_t i;
    size_t length = strlen(name);

    if (key_length < 6)
        return 0;
    units = be16(key + 6);
    if (units != length || key_length != (uint16_t)(6u + units * 2u))
        return 0;

    for (i = 0; i < length; ++i) {
        uint16_t ch = be16(key + 8 + i * 2);
        unsigned char expected = (unsigned char)name[i];
        if (!v->catalog_case_sensitive) {
            if (ch >= 'A' && ch <= 'Z')
                ch = (uint16_t)(ch + ('a' - 'A'));
            if (expected >= 'A' && expected <= 'Z')
                expected = (unsigned char)(expected + ('a' - 'A'));
        }
        if (ch != expected)
            return 0;
    }
    return 1;
}

static int find_child(
    const qboot_hfsplus_volume *v,
    uint32_t parent_id,
    const char *name,
    int want_folder,
    uint32_t *child_id,
    qboot_hfsplus_fork *data_fork) {
    uint8_t *node = g_catalog_node_scratch;
    uint32_t node_id = v->catalog_first_leaf;
    uint32_t visited = 0;

    while (node_id && visited++ < v->catalog_total_nodes) {
        uint16_t record_count;
        uint32_t next;
        unsigned i;
        int result = read_fork(
            v, &v->catalog_fork,
            (uint64_t)node_id * v->catalog_node_size,
            node, v->catalog_node_size);
        if (result != QBOOT_HFS_OK)
            return result;
        if (node[8] != 0xFF)
            return QBOOT_HFS_E_INVALID;

        next = be32(node);
        record_count = be16(node + 10);
        if ((uint64_t)(record_count + 1u) * 2u >
            v->catalog_node_size - 14u)
            return QBOOT_HFS_E_INVALID;

        for (i = 0; i < record_count; ++i) {
            size_t start_pos = v->catalog_node_size - 2u * (i + 1u);
            size_t end_pos = v->catalog_node_size - 2u * (i + 2u);
            uint16_t start = be16(node + start_pos);
            uint16_t end = be16(node + end_pos);
            uint16_t key_length;
            uint32_t record_parent;
            size_t data_offset;
            uint16_t record_type;

            if (start < 14 || end < start || end > v->catalog_node_size)
                return QBOOT_HFS_E_INVALID;
            if ((size_t)start + 8u > end)
                continue;
            key_length = be16(node + start);
            if (key_length < 6 || key_length > 516 ||
                (size_t)start + 2u + key_length > end)
                continue;

            record_parent = be32(node + start + 2);
            if (record_parent != parent_id ||
                !name_matches_ascii(v, node + start, key_length, name))
                continue;

            data_offset = (size_t)start + 2u + key_length;
            if (data_offset + 2u > end)
                return QBOOT_HFS_E_INVALID;
            record_type = be16(node + data_offset);

            if (want_folder) {
                if (record_type != 1 || data_offset + 12u > end)
                    return QBOOT_HFS_E_NOT_FOUND;
                *child_id = be32(node + data_offset + 8);
                return *child_id ? QBOOT_HFS_OK : QBOOT_HFS_E_INVALID;
            }

            if (record_type != 2 || data_offset + 168u > end)
                return QBOOT_HFS_E_NOT_FOUND;
            *child_id = be32(node + data_offset + 8);
            return parse_fork(
                node + data_offset + 88, v->total_allocation_blocks, data_fork);
        }

        node_id = next;
    }

    return QBOOT_HFS_E_NOT_FOUND;
}

int qboot_hfsplus_find_macos_boot_efi(
    const qboot_hfsplus_volume *v, qboot_hfsplus_file *file) {
    static const char *const folders[] = {
        "System", "Library", "CoreServices"
    };
    uint32_t parent = 2;
    uint32_t child = 0;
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
    return QBOOT_HFS_OK;
}

int qboot_hfsplus_read_file(
    const qboot_hfsplus_volume *v,
    const qboot_hfsplus_file *file,
    uint64_t offset,
    void *buffer,
    size_t length) {
    if (!file)
        return QBOOT_HFS_E_INVALID;
    return read_fork(v, &file->data_fork, offset, buffer, length);
}
