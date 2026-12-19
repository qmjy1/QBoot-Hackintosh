/* QEMU-only UEFI child image used to validate LoadImage device-path context. */
typedef unsigned char u8;
typedef __SIZE_TYPE__ usize;
typedef usize EFI_STATUS;
typedef void *EFI_HANDLE;

#define EFIAPI

static void debug_text(const char *text) {
    while (*text) {
        u8 value = (u8)*text++;
        __asm__ volatile("outb %0, $0xE9" : : "a"(value));
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle, void *system_table) {
    (void)image_handle;
    (void)system_table;
    debug_text("QBOOT_CHILD_EFI_RAN\\n");
    return (EFI_STATUS)0;
}
