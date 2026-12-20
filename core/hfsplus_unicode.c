#include "hfsplus_unicode.h"
#include <stddef.h>
#include <stdint.h>
#include "hfsplus_unicode_tables.h"

#define HFSPLUS_NAME_MAX_UNITS QBOOT_HFSPLUS_MAX_NAME_UNITS
#define HFSPLUS_QUERY_MAX_BYTES 1024u

static uint8_t combining_class(uint16_t cp) {
    size_t low = 0;
    size_t high = sizeof(qboot_hfsplus_ccc) / sizeof(qboot_hfsplus_ccc[0]);
    while (low < high) {
        size_t mid = low + (high - low) / 2u;
        uint16_t value = qboot_hfsplus_ccc[mid].codepoint;
        if (value == cp) return qboot_hfsplus_ccc[mid].combining_class;
        if (value < cp) low = mid + 1u;
        else high = mid;
    }
    return 0;
}

static const qboot_hfsplus_decomp_entry *find_decomposition(uint16_t cp) {
    size_t low = 0;
    size_t high = sizeof(qboot_hfsplus_decomp) / sizeof(qboot_hfsplus_decomp[0]);
    while (low < high) {
        size_t mid = low + (high - low) / 2u;
        uint16_t value = qboot_hfsplus_decomp[mid].codepoint;
        if (value == cp) return &qboot_hfsplus_decomp[mid];
        if (value < cp) low = mid + 1u;
        else high = mid;
    }
    return 0;
}

static int append_ordered(uint16_t cp, uint16_t *out, size_t *length) {
    size_t pos;
    uint8_t klass;
    if (*length >= HFSPLUS_NAME_MAX_UNITS) return 0;
    pos = (*length)++;
    out[pos] = cp;
    klass = combining_class(cp);
    while (klass && pos) {
        uint8_t previous = combining_class(out[pos - 1u]);
        uint16_t temp;
        if (!previous || previous <= klass) break;
        temp = out[pos - 1u];
        out[pos - 1u] = out[pos];
        out[pos] = temp;
        --pos;
    }
    return 1;
}

static int append_codepoint(uint32_t cp, uint16_t *out, size_t *length) {
    const qboot_hfsplus_decomp_entry *entry;
    size_t i;

    if (cp >= 0xAC00u && cp <= 0xD7A3u) {
        uint32_t s = cp - 0xAC00u;
        uint32_t t = s % 28u;
        uint16_t l = (uint16_t)(0x1100u + s / 588u);
        uint16_t v = (uint16_t)(0x1161u + (s % 588u) / 28u);
        if (!append_ordered(l, out, length) ||
            !append_ordered(v, out, length)) return 0;
        return !t || append_ordered((uint16_t)(0x11A7u + t), out, length);
    }

    if (cp > 0xFFFFu) {
        uint32_t s = cp - 0x10000u;
        return append_ordered((uint16_t)(0xD800u + (s >> 10)), out, length) &&
               append_ordered((uint16_t)(0xDC00u + (s & 0x3FFu)), out, length);
    }

    entry = find_decomposition((uint16_t)cp);
    if (!entry) return append_ordered((uint16_t)cp, out, length);
    for (i = 0; i < entry->length; ++i) {
        if (!append_ordered(qboot_hfsplus_decomp_pool[entry->offset + i],
                            out, length)) return 0;
    }
    return 1;
}

static int normalize_utf16(const uint16_t *input, size_t count,
                           uint16_t *output, size_t *output_count) {
    size_t i;
    *output_count = 0;
    for (i = 0; i < count; ++i) {
        uint32_t cp = input[i];
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            uint16_t low;
            if (i + 1u >= count) return 0;
            low = input[++i];
            if (low < 0xDC00u || low > 0xDFFFu) return 0;
            cp = 0x10000u + (((uint32_t)input[i - 1u] - 0xD800u) << 10) +
                 ((uint32_t)low - 0xDC00u);
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            return 0;
        }
        if (!append_codepoint(cp, output, output_count)) return 0;
    }
    return 1;
}

static int decode_utf8(const unsigned char *input, size_t count, size_t *pos,
                       uint32_t *cp) {
    unsigned char a, b, c, d;
    if (*pos >= count) return 0;
    a = input[(*pos)++];
    if (a < 0x80u) {
        *cp = a;
        return 1;
    }
    if (a >= 0xC2u && a <= 0xDFu) {
        if (*pos >= count) return 0;
        b = input[(*pos)++];
        if ((b & 0xC0u) != 0x80u) return 0;
        *cp = ((uint32_t)(a & 0x1Fu) << 6) | (uint32_t)(b & 0x3Fu);
        return 1;
    }
    if (a >= 0xE0u && a <= 0xEFu) {
        if (count - *pos < 2u) return 0;
        b = input[(*pos)++];
        c = input[(*pos)++];
        if ((b & 0xC0u) != 0x80u || (c & 0xC0u) != 0x80u ||
            (a == 0xE0u && b < 0xA0u) || (a == 0xEDu && b >= 0xA0u)) return 0;
        *cp = ((uint32_t)(a & 0x0Fu) << 12) |
              ((uint32_t)(b & 0x3Fu) << 6) | (uint32_t)(c & 0x3Fu);
        return 1;
    }
    if (a >= 0xF0u && a <= 0xF4u) {
        if (count - *pos < 3u) return 0;
        b = input[(*pos)++];
        c = input[(*pos)++];
        d = input[(*pos)++];
        if ((b & 0xC0u) != 0x80u || (c & 0xC0u) != 0x80u ||
            (d & 0xC0u) != 0x80u || (a == 0xF0u && b < 0x90u) ||
            (a == 0xF4u && b > 0x8Fu)) return 0;
        *cp = ((uint32_t)(a & 0x07u) << 18) |
              ((uint32_t)(b & 0x3Fu) << 12) |
              ((uint32_t)(c & 0x3Fu) << 6) | (uint32_t)(d & 0x3Fu);
        return *cp <= 0x10FFFFu;
    }
    return 0;
}

static int normalize_utf8(const char *input, uint16_t *output,
                          size_t *output_count) {
    const unsigned char *bytes = (const unsigned char *)input;
    size_t count = 0, pos = 0;
    while (count <= HFSPLUS_QUERY_MAX_BYTES && bytes[count]) ++count;
    if (count > HFSPLUS_QUERY_MAX_BYTES) return 0;
    *output_count = 0;
    while (pos < count) {
        uint32_t cp;
        if (!decode_utf8(bytes, count, &pos, &cp) ||
            !append_codepoint(cp, output, output_count)) return 0;
    }
    return 1;
}

static uint16_t casefold(uint16_t cp) {
    uint16_t sub = qboot_hfsplus_casefold[cp >> 8];
    return sub ? qboot_hfsplus_casefold[sub + (cp & 0x00FFu)] : cp;
}

static int compare_binary(const uint16_t *a, size_t an,
                          const uint16_t *b, size_t bn) {
    size_t i, common = an < bn ? an : bn;
    for (i = 0; i < common; ++i) if (a[i] != b[i]) return 0;
    return an == bn;
}

static int compare_casefolded(const uint16_t *a, size_t an,
                              const uint16_t *b, size_t bn) {
    size_t i = 0, j = 0;
    for (;;) {
        uint16_t x = 0, y = 0;
        while (i < an && x == 0) x = casefold(a[i++]);
        while (j < bn && y == 0) y = casefold(b[j++]);
        if (x != y) return 0;
        if (x == 0) return 1;
    }
}

int qboot_hfsplus_name_equal_utf8(const uint8_t *stored_be, size_t stored_units,
                                  const char *query, int case_sensitive) {
    uint16_t stored[HFSPLUS_NAME_MAX_UNITS];
    uint16_t normalized_stored[HFSPLUS_NAME_MAX_UNITS];
    uint16_t normalized_query[HFSPLUS_NAME_MAX_UNITS];
    size_t stored_count, query_count, i;
    if ((!stored_be && stored_units) || !query ||
        stored_units > HFSPLUS_NAME_MAX_UNITS ||
        (case_sensitive != 0 && case_sensitive != 1)) return QBOOT_HFS_E_INVALID;

    for (i = 0; i < stored_units; ++i) {
        stored[i] = (uint16_t)(((uint16_t)stored_be[i * 2u] << 8) |
                               stored_be[i * 2u + 1u]);
    }
    if (!normalize_utf16(stored, stored_units, normalized_stored, &stored_count) ||
        stored_count != stored_units) return QBOOT_HFS_E_INVALID;
    for (i = 0; i < stored_units; ++i) {
        if (normalized_stored[i] != stored[i]) return QBOOT_HFS_E_INVALID;
    }
    if (!normalize_utf8(query, normalized_query, &query_count)) return QBOOT_HFS_E_INVALID;

    return (case_sensitive
        ? compare_binary(normalized_stored, stored_count, normalized_query, query_count)
        : compare_casefolded(normalized_stored, stored_count, normalized_query, query_count))
        ? QBOOT_HFS_OK : QBOOT_HFS_E_NOT_FOUND;
}
