#include "../core/pe.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define IMAGE_CAPACITY 2048u
static uint8_t image[IMAGE_CAPACITY];

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static size_t make_pe(uint16_t machine) {
    const uint32_t pe_offset = 0x80u;
    const uint32_t coff_offset = pe_offset + 4u;
    const uint32_t optional_offset = coff_offset + 20u;
    const uint16_t optional_size =
        machine == QBOOT_PE_MACHINE_I386 ? 224u : 240u;
    const uint32_t section_offset = optional_offset + optional_size;
    const uint32_t directory_count_offset =
        machine == QBOOT_PE_MACHINE_I386 ? 92u : 108u;

    memset(image, 0, sizeof(image));
    image[0] = 'M';
    image[1] = 'Z';
    put32(image + 0x3Cu, pe_offset);
    memcpy(image + pe_offset, "PE\0\0", 4u);
    put16(image + coff_offset, machine);
    put16(image + coff_offset + 2u, 1u);
    put16(image + coff_offset + 16u, optional_size);
    put16(image + coff_offset + 18u, 0x0002u);

    put16(image + optional_offset,
          machine == QBOOT_PE_MACHINE_I386 ? 0x010Bu : 0x020Bu);
    put32(image + optional_offset + 16u, 0x1000u);
    put32(image + optional_offset + 32u, 0x1000u);
    put32(image + optional_offset + 36u, 0x0200u);
    put32(image + optional_offset + 56u, 0x2000u);
    put32(image + optional_offset + 60u, 0x0200u);
    put16(image + optional_offset + 68u,
          QBOOT_PE_SUBSYSTEM_EFI_APPLICATION);
    put32(image + optional_offset + directory_count_offset, 16u);

    memcpy(image + section_offset, ".text", 5u);
    put32(image + section_offset + 8u, 0x0200u);
    put32(image + section_offset + 12u, 0x1000u);
    put32(image + section_offset + 16u, 0x0200u);
    put32(image + section_offset + 20u, 0x0200u);
    put32(image + section_offset + 36u, 0x60000020u);
    memset(image + 0x0200u, 0x90, 0x0200u);
    return 0x0400u;
}

int main(void) {
    qboot_pe_info info;
    size_t length;

    length = make_pe(QBOOT_PE_MACHINE_I386);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_I386, &info) == QBOOT_PE_OK);
    assert(info.machine == QBOOT_PE_MACHINE_I386);
    assert(info.optional_magic == 0x010Bu && info.subsystem == 10u);
    assert(info.entry_rva == 0x1000u && info.section_count == 1u);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_OK);
    assert(info.machine == QBOOT_PE_MACHINE_X64);
    assert(info.optional_magic == 0x020Bu && info.subsystem == 10u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_I386, &info) == QBOOT_PE_E_MACHINE);
    assert(info.failure_stage == QBOOT_PE_STAGE_COFF_HEADER);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put16(image + 0x80u + 4u + 20u + 68u, 11u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_SUBSYSTEM);
    assert(info.failure_stage == QBOOT_PE_STAGE_IMAGE_GEOMETRY);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x3Cu, 0xFFFFFFF0u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);
    assert(info.failure_stage == QBOOT_PE_STAGE_PE_SIGNATURE);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x80u + 24u + 16u, 0x2000u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x80u + 24u + 32u, 0x1800u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x80u + 24u + 0xF0u + 20u, 0x0400u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x80u + 24u + 0xF0u + 36u, 0x40000020u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put16(image + 0x80u + 6u, 0u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    put32(image + 0x80u + 24u + 0xF0u + 36u, 0x40000020u);
    assert(qboot_pe_validate(
        image, length, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    length = make_pe(QBOOT_PE_MACHINE_X64);
    assert(qboot_pe_validate(
        image, length - 1u, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);
    assert(qboot_pe_validate(
        image, 0x0100u, QBOOT_PE_MACHINE_X64, &info) == QBOOT_PE_E_INVALID);

    puts("PASS: IA32 PE32 and x86_64 PE32+ EFI application validation");
    puts("PASS: architecture and EFI subsystem mismatch rejection");
    puts("PASS: entry point, alignment, section bounds and executable section validation");
    puts("PASS: malformed and truncated PE image rejection");
    return 0;
}
