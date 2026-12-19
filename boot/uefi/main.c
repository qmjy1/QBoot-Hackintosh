/* Minimal, freestanding UEFI boot-manager entry for IA32 and x86_64. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef __SIZE_TYPE__ usize;
typedef usize EFI_STATUS;
typedef void *EFI_HANDLE;
typedef u16 CHAR16;
typedef u8 BOOLEAN;
#if defined(__i386__)
#define EFIAPI __attribute__((stdcall))
#else
#define EFIAPI
#endif

typedef struct {
    u32 Data1;
    u16 Data2;
    u16 Data3;
    u8 Data4[8];
} EFI_GUID;

typedef struct {
    u64 Signature;
    u32 Revision;
    u32 HeaderSize;
    u32 CRC32;
    u32 Reserved;
} EFI_TABLE_HEADER;

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
typedef struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;

struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *, BOOLEAN);
    EFI_STATUS (EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *, CHAR16 *);
    void *TestString;
    void *QueryMode;
    void *SetMode;
    void *SetAttribute;
    void *ClearScreen;
    void *SetCursorPosition;
    void *EnableCursor;
    void *Mode;
};

typedef struct {
    u16 ScanCode;
    CHAR16 UnicodeChar;
} EFI_INPUT_KEY;

struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *, EFI_INPUT_KEY *);
    void *WaitForKey;
};

typedef struct {
    u32 MediaId;
    BOOLEAN RemovableMedia;
    BOOLEAN MediaPresent;
    BOOLEAN LogicalPartition;
    BOOLEAN ReadOnly;
    BOOLEAN WriteCaching;
    u8 Padding[3];
    u32 BlockSize;
    u32 IoAlign;
    u64 LastBlock;
    u64 LowestAlignedLba;
    u32 LogicalBlocksPerPhysicalBlock;
    u32 OptimalTransferLengthGranularity;
} EFI_BLOCK_IO_MEDIA;

typedef struct EFI_BLOCK_IO_PROTOCOL EFI_BLOCK_IO_PROTOCOL;
struct EFI_BLOCK_IO_PROTOCOL {
    u64 Revision;
    EFI_STATUS (*Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
    EFI_BLOCK_IO_MEDIA *Media;
};

typedef EFI_STATUS (EFIAPI *EFI_LOCATE_HANDLE_BUFFER)(
    u32, EFI_GUID *, void *, usize *, EFI_HANDLE **);
typedef EFI_STATUS (EFIAPI *EFI_HANDLE_PROTOCOL)(EFI_HANDLE, EFI_GUID *, void **);
typedef EFI_STATUS (EFIAPI *EFI_WAIT_FOR_EVENT)(usize, void **, usize *);

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *Slots[36]; /* Boot Services functions 0 through 35. */
    EFI_LOCATE_HANDLE_BUFFER LocateHandleBuffer; /* Function 36. */
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    u32 FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    void *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    usize NumberOfTableEntries;
    void *ConfigurationTable;
} EFI_SYSTEM_TABLE;

static EFI_GUID gEfiBlockIoGuid = {
    0x964e5b21, 0x6459, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static void print(EFI_SYSTEM_TABLE *st, const CHAR16 *s) {
    if (st && st->ConOut && st->ConOut->OutputString)
        (void)st->ConOut->OutputString(st->ConOut, (CHAR16 *)s);
}

static void print_u32(EFI_SYSTEM_TABLE *st, u32 value) {
    CHAR16 buffer[11];
    usize n = 0;
    do {
        buffer[n++] = (CHAR16)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < 10);
    while (n) {
        CHAR16 one[2];
        one[0] = buffer[--n];
        one[1] = 0;
        print(st, one);
    }
}

static u32 discover_block_devices(EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_HANDLE *handles = (EFI_HANDLE *)0;
    usize count = 0;
    usize i;
    u32 found = 0;
    EFI_LOCATE_HANDLE_BUFFER locate;
    EFI_HANDLE_PROTOCOL handle_protocol;

    if (!bs)
        return 0;
    locate = bs->LocateHandleBuffer;
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    if (!locate || !handle_protocol)
        return 0;

    /* ByProtocol = 2. LocateHandleBuffer returns a firmware-owned buffer. */
    if (locate(2, &gEfiBlockIoGuid, (void *)0, &count, &handles) != 0 || !handles)
        return 0;

    for (i = 0; i < count; ++i) {
        EFI_BLOCK_IO_PROTOCOL *bio = (EFI_BLOCK_IO_PROTOCOL *)0;
        if (handle_protocol(handles[i], &gEfiBlockIoGuid, (void **)&bio) != 0)
            continue;
        if (!bio || !bio->Media || !bio->Media->MediaPresent)
            continue;
        ++found;
        print(st, L"  Block device: ");
        print_u32(st, found);
        print(st, L", block size ");
        print_u32(st, bio->Media->BlockSize);
        print(st, L" bytes\r\n");
    }
    return found;
}

static void wait_for_exit(EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_WAIT_FOR_EVENT wait_event;
    EFI_INPUT_KEY key;
    usize index = 0;
    void *events[1];

    if (!bs || !st->ConIn || !st->ConIn->WaitForKey ||
        !st->ConIn->ReadKeyStroke)
        return;
    wait_event = (EFI_WAIT_FOR_EVENT)bs->Slots[9];
    if (!wait_event)
        return;
    events[0] = st->ConIn->WaitForKey;
    print(st, L"\r\nPress ESC or Q to leave this prototype.\r\n");
    for (;;) {
        if (wait_event(1, events, &index) != 0)
            return;
        if (st->ConIn->ReadKeyStroke(st->ConIn, &key) != 0)
            continue;
        if (key.UnicodeChar == 27 || key.UnicodeChar == 'q' ||
            key.UnicodeChar == 'Q')
            return;
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle, EFI_SYSTEM_TABLE *system_table) {
    u32 disks;
    (void)image_handle;
    if (!system_table || !system_table->ConOut)
        return (EFI_STATUS)2;

    print(system_table, L"\r\nQBoot-Hackintosh UEFI\r\n");
    print(system_table, L"----------------------\r\n");
#if defined(__x86_64__)
    print(system_table, L"Firmware application: x86_64\r\n");
#elif defined(__i386__)
    print(system_table, L"Firmware application: IA32\r\n");
#else
    print(system_table, L"Firmware application: unsupported build target\r\n");
#endif
    print(system_table, L"Read-only firmware discovery\r\n");

    disks = discover_block_devices(system_table);
    print(system_table, L"Block I/O media present: ");
    print_u32(system_table, disks);
    print(system_table, L"\r\n");

    print(system_table, L"OS loader discovery and handoff are not enabled in this build.\r\n");
    wait_for_exit(system_table);
    return 0;
}
