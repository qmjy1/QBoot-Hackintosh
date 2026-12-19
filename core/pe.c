#include "pe.h"

#include <string.h>

#define PE_DOS_HEADER_MIN 64u
#define PE_COFF_HEADER_SIZE 20u
#define PE_SECTION_HEADER_SIZE 40u
#define PE_MAX_SECTIONS 96u
#define PE_MAX_IMAGE_SIZE (256u * 1024u * 1024u)
#define PE_FILE_EXECUTABLE_IMAGE 0x0002u
#define PE_FILE_DLL 0x2000u
#define PE_SECTION_EXECUTE 0x20000000u

static uint16_t read_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int range_ok(size_t total, uint32_t offset, uint32_t length) {
    return (size_t)offset <= total &&
           (size_t)length <= total - (size_t)offset;
}

static int power_of_two(uint32_t value) {
    return value && (value & (value - 1u)) == 0;
}

static int add_u32(uint32_t a, uint32_t b, uint32_t *result) {
    if (UINT32_MAX - a < b)
        return 0;
    *result = a + b;
    return 1;
}

static int ranges_overlap(uint32_t a_first, uint32_t a_end,
                          uint32_t b_first, uint32_t b_end) {
    return a_first < b_end && b_first < a_end;
}

int qboot_pe_validate(const void *image, size_t image_length,
                      uint16_t expected_machine, qboot_pe_info *info) {
    const uint8_t *bytes = (const uint8_t *)image;
    uint32_t validation_stage = QBOOT_PE_STAGE_DOS_HEADER;
    uint32_t pe_offset, coff_offset, optional_offset, section_offset;
    uint32_t section_table_bytes, section_table_end;
    uint32_t entry_rva, section_alignment, file_alignment;
    uint32_t image_size, header_size, directory_count, directory_offset;
    uint16_t machine, section_count, optional_size, characteristics;
    uint16_t optional_magic, subsystem;
    uint32_t i;
    int entry_is_executable = 0;

#define PE_FAIL(code) do { \
    if (info) info->failure_stage = validation_stage; \
    return (code); \
} while (0)
#define PE_INVALID() PE_FAIL(QBOOT_PE_E_INVALID)

    if (info)
        memset(info, 0, sizeof(*info));

    validation_stage = 1u;
    if (!bytes || image_length < PE_DOS_HEADER_MIN ||
        image_length > PE_MAX_IMAGE_SIZE ||
        bytes[0] != 'M' || bytes[1] != 'Z')
        PE_INVALID();

    pe_offset = read_le32(bytes + 0x3Cu);
    validation_stage = QBOOT_PE_STAGE_PE_SIGNATURE;
    if (pe_offset < PE_DOS_HEADER_MIN ||
        !range_ok(image_length, pe_offset,
                  4u + PE_COFF_HEADER_SIZE) ||
        memcmp(bytes + pe_offset, "PE\0\0", 4u) != 0)
        PE_INVALID();

    coff_offset = pe_offset + 4u;
    machine = read_le16(bytes + coff_offset);
    section_count = read_le16(bytes + coff_offset + 2u);
    optional_size = read_le16(bytes + coff_offset + 16u);
    characteristics = read_le16(bytes + coff_offset + 18u);
    validation_stage = QBOOT_PE_STAGE_COFF_HEADER;

    if ((machine != QBOOT_PE_MACHINE_I386 &&
         machine != QBOOT_PE_MACHINE_X64) ||
        (expected_machine && machine != expected_machine))
        PE_FAIL(QBOOT_PE_E_MACHINE);

    validation_stage = QBOOT_PE_STAGE_COFF_HEADER;
    if (!section_count || section_count > PE_MAX_SECTIONS ||
        !(characteristics & PE_FILE_EXECUTABLE_IMAGE) ||
        (characteristics & PE_FILE_DLL))
        PE_INVALID();

    optional_offset = coff_offset + PE_COFF_HEADER_SIZE;
    validation_stage = QBOOT_PE_STAGE_OPTIONAL_HEADER;
    if (!range_ok(image_length, optional_offset, optional_size))
        PE_INVALID();

    validation_stage = QBOOT_PE_STAGE_OPTIONAL_FORMAT;
    optional_magic = read_le16(bytes + optional_offset);
    if (machine == QBOOT_PE_MACHINE_I386) {
        if (optional_size < 96u || optional_magic != 0x010Bu)
            PE_FAIL(QBOOT_PE_E_MACHINE);
        directory_offset = 96u;
        directory_count = read_le32(bytes + optional_offset + 92u);
    } else {
        if (optional_size < 112u || optional_magic != 0x020Bu)
            PE_FAIL(QBOOT_PE_E_MACHINE);
        directory_offset = 112u;
        directory_count = read_le32(bytes + optional_offset + 108u);
    }

    validation_stage = QBOOT_PE_STAGE_OPTIONAL_FORMAT;
    if (directory_count > (optional_size - directory_offset) / 8u)
        PE_INVALID();

    entry_rva = read_le32(bytes + optional_offset + 16u);
    section_alignment = read_le32(bytes + optional_offset + 32u);
    file_alignment = read_le32(bytes + optional_offset + 36u);
    image_size = read_le32(bytes + optional_offset + 56u);
    header_size = read_le32(bytes + optional_offset + 60u);
    subsystem = read_le16(bytes + optional_offset + 68u);

    validation_stage = QBOOT_PE_STAGE_IMAGE_GEOMETRY;
    if (subsystem != QBOOT_PE_SUBSYSTEM_EFI_APPLICATION)
        PE_FAIL(QBOOT_PE_E_SUBSYSTEM);

    validation_stage = QBOOT_PE_STAGE_IMAGE_GEOMETRY;
    if (info) {
        info->failure_stage = 0u;
        info->machine = machine;
        info->optional_magic = optional_magic;
        info->subsystem = subsystem;
        info->section_count = section_count;
        info->entry_rva = entry_rva;
        info->image_size = image_size;
        info->header_size = header_size;
    }
    if (!entry_rva ||
        !power_of_two(section_alignment) ||
        !power_of_two(file_alignment) ||
        section_alignment < file_alignment ||
        (section_alignment < 4096u
            ? section_alignment != file_alignment
            : (file_alignment < 512u || file_alignment > 65536u)) ||
        !image_size || image_size > PE_MAX_IMAGE_SIZE ||
        image_size % section_alignment ||
        !header_size || header_size > image_length ||
        header_size % file_alignment ||
        entry_rva >= image_size)
        PE_INVALID();

    section_offset = optional_offset + optional_size;
    section_table_bytes = (uint32_t)section_count * PE_SECTION_HEADER_SIZE;
    validation_stage = QBOOT_PE_STAGE_SECTION_TABLE;
    if (!add_u32(section_offset, section_table_bytes, &section_table_end) ||
        section_table_end > header_size ||
        !range_ok(image_length, section_offset, section_table_bytes))
        PE_INVALID();

    validation_stage = QBOOT_PE_STAGE_SECTION_RANGES;
    for (i = 0; i < section_count; ++i) {
        const uint8_t *section = bytes + section_offset +
                                 (size_t)i * PE_SECTION_HEADER_SIZE;
        uint32_t virtual_size = read_le32(section + 8u);
        uint32_t virtual_address = read_le32(section + 12u);
        uint32_t raw_size = read_le32(section + 16u);
        uint32_t raw_offset = read_le32(section + 20u);
        uint32_t section_flags = read_le32(section + 36u);
        uint32_t mapped_size =
            virtual_size > raw_size ? virtual_size : raw_size;
        uint32_t virtual_end, raw_end = 0;
        uint32_t j;

        if (!mapped_size ||
            virtual_address < header_size ||
            virtual_address % section_alignment ||
            !add_u32(virtual_address, mapped_size, &virtual_end) ||
            virtual_end > image_size)
            PE_INVALID();

        if (raw_size) {
            if (raw_offset < header_size ||
                raw_offset % file_alignment ||
                raw_size % file_alignment ||
                !add_u32(raw_offset, raw_size, &raw_end) ||
                !range_ok(image_length, raw_offset, raw_size))
                PE_INVALID();
        } else if (raw_offset != 0) {
            PE_INVALID();
        }

        if ((section_flags & PE_SECTION_EXECUTE) && raw_size &&
            entry_rva >= virtual_address &&
            entry_rva < virtual_address + raw_size)
            entry_is_executable = 1;

        for (j = 0; j < i; ++j) {
            const uint8_t *previous = bytes + section_offset +
                                      (size_t)j * PE_SECTION_HEADER_SIZE;
            uint32_t prev_virtual_size = read_le32(previous + 8u);
            uint32_t prev_virtual_address = read_le32(previous + 12u);
            uint32_t prev_raw_size = read_le32(previous + 16u);
            uint32_t prev_raw_offset = read_le32(previous + 20u);
            uint32_t prev_mapped_size =
                prev_virtual_size > prev_raw_size
                    ? prev_virtual_size : prev_raw_size;
            uint32_t prev_virtual_end, prev_raw_end = 0;

            if (!add_u32(prev_virtual_address, prev_mapped_size,
                         &prev_virtual_end) ||
                ranges_overlap(virtual_address, virtual_end,
                               prev_virtual_address, prev_virtual_end))
                PE_INVALID();

            if (raw_size && prev_raw_size) {
                if (!add_u32(prev_raw_offset, prev_raw_size, &prev_raw_end) ||
                    ranges_overlap(raw_offset, raw_end,
                                   prev_raw_offset, prev_raw_end))
                    PE_INVALID();
            }
        }
    }

    validation_stage = QBOOT_PE_STAGE_ENTRY_POINT;
    if (!entry_is_executable)
        PE_INVALID();

    if (info) {
        info->machine = machine;
        info->optional_magic = optional_magic;
        info->subsystem = subsystem;
        info->section_count = section_count;
        info->entry_rva = entry_rva;
        info->image_size = image_size;
        info->header_size = header_size;
    }
    return QBOOT_PE_OK;
}
