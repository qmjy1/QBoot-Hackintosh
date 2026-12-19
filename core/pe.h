#ifndef QBOOT_PE_H
#define QBOOT_PE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QBOOT_PE_MACHINE_I386 0x014Cu
#define QBOOT_PE_MACHINE_X64  0x8664u
#define QBOOT_PE_SUBSYSTEM_EFI_APPLICATION 10u

enum {
    QBOOT_PE_OK = 0,
    QBOOT_PE_E_INVALID = -1,
    QBOOT_PE_E_MACHINE = -2,
    QBOOT_PE_E_SUBSYSTEM = -3
};

typedef struct {
    uint16_t machine;
    uint16_t optional_magic;
    uint16_t subsystem;
    uint16_t section_count;
    uint32_t entry_rva;
    uint32_t image_size;
    uint32_t header_size;
    uint32_t failure_stage;
} qboot_pe_info;

/* Validate an EFI PE/COFF image without executing or modifying it. */
int qboot_pe_validate(
    const void *image,
    size_t image_length,
    uint16_t expected_machine,
    qboot_pe_info *info);

#ifdef __cplusplus
}
#endif
#endif
