/* QBoot UEFI boot manager prototype: GPT/MBR + HFS+ boot.efi discovery. */
#include "../../core/hfsplus.h"
#include "../../core/partition.h"
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef __SIZE_TYPE__ usize;
typedef usize EFI_STATUS;
typedef void *EFI_HANDLE;
typedef u16 CHAR16;
typedef u8 BOOLEAN;

/* UEFI IA32 uses the C calling convention; x86_64 uses the target MS ABI. */
#define EFIAPI

#define EFI_SUCCESS ((EFI_STATUS)0)
#define EFI_LOADER_DATA 2u
#define EFI_BY_PROTOCOL 2u
#define QBOOT_MAX_ENTRIES 9u
#define QBOOT_MAX_BOOT_IMAGE (64u * 1024u * 1024u)
#define QBOOT_IO_SCRATCH_SIZE 65536u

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
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *, BOOLEAN);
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
    EFI_STATUS (EFIAPI *Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
    EFI_BLOCK_IO_MEDIA *Media;
};

typedef EFI_STATUS (EFIAPI *EFI_LOCATE_HANDLE_BUFFER)(
    u32, EFI_GUID *, void *, usize *, EFI_HANDLE **);
typedef EFI_STATUS (EFIAPI *EFI_HANDLE_PROTOCOL)(EFI_HANDLE, EFI_GUID *, void **);
typedef EFI_STATUS (EFIAPI *EFI_WAIT_FOR_EVENT)(usize, void **, usize *);
typedef EFI_STATUS (EFIAPI *EFI_ALLOCATE_POOL)(u32, usize, void **);
typedef EFI_STATUS (EFIAPI *EFI_FREE_POOL)(void *);
typedef EFI_STATUS (EFIAPI *EFI_LOAD_IMAGE)(
    BOOLEAN, EFI_HANDLE, void *, void *, usize, EFI_HANDLE *);
typedef EFI_STATUS (EFIAPI *EFI_START_IMAGE)(EFI_HANDLE, usize *, CHAR16 **);
typedef EFI_STATUS (EFIAPI *EFI_UNLOAD_IMAGE)(EFI_HANDLE);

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

typedef struct {
    EFI_BLOCK_IO_PROTOCOL *BlockIo;
    u64 ByteSize;
    u32 BlockSize;
    u32 IoAlign;
} qboot_efi_disk;

typedef struct {
    qboot_efi_disk Disk;
    qboot_hfsplus_volume Volume;
    qboot_hfsplus_file BootFile;
    u64 PartitionOffset;
    u64 PartitionLength;
    u32 DiskNumber;
    u32 PartitionNumber;
} qboot_efi_entry;

static EFI_GUID gEfiBlockIoGuid = {
    0x964e5b21, 0x6459, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static qboot_efi_entry gEntries[QBOOT_MAX_ENTRIES];
static qboot_partition_table gPartitionTable;
static u32 gEntryCount;
static u32 gBlockIoCount;
static u32 gLocateStatus;
static u32 gHandleCount;
static u32 gProtocolOkCount;
static u32 gMediaPresentCount;
static u8 gIoScratch[QBOOT_IO_SCRATCH_SIZE] __attribute__((aligned(4096)));

static void print(EFI_SYSTEM_TABLE *st, const CHAR16 *text) {
    if (st && st->ConOut && st->ConOut->OutputString)
        (void)st->ConOut->OutputString(st->ConOut, (CHAR16 *)text);
}

static void print_u32(EFI_SYSTEM_TABLE *st, u32 value) {
    CHAR16 digits[11];
    usize count = 0;
    do {
        digits[count++] = (CHAR16)('0' + (value % 10u));
        value /= 10u;
    } while (value && count < 10);
    while (count) {
        CHAR16 one[2];
        one[0] = digits[--count];
        one[1] = 0;
        print(st, one);
    }
}

static unsigned power_of_two_shift(u32 value) {
    unsigned shift = 0;
    if (value < 512u || (value & (value - 1u)) != 0)
        return 0xFFFFFFFFu;
    while (value > 1u) {
        value >>= 1;
        ++shift;
    }
    return shift;
}

#if defined(QBOOT_UEFI_QEMU_TEST)
static void qemu_debug_text(const char *text);
static void qemu_debug_u32(const char *label, u32 value);
#endif

static int efi_disk_read(void *context, u64 offset, void *buffer, usize length) {
    qboot_efi_disk *disk = (qboot_efi_disk *)context;
    u8 *destination = (u8 *)buffer;
    unsigned shift;
    u32 block_size;

    if (!disk || !disk->BlockIo || !disk->BlockIo->Media ||
        !disk->BlockIo->ReadBlocks || (!buffer && length))
        return -1;
    block_size = disk->BlockSize;
    shift = power_of_two_shift(block_size);
    if (shift == 0xFFFFFFFFu || block_size > 4096u ||
        disk->IoAlign > 4096u ||
        (disk->IoAlign > 1u &&
         (disk->IoAlign & (disk->IoAlign - 1u)) != 0))
        return -1;
    if (offset > disk->ByteSize || (u64)length > disk->ByteSize - offset)
        return -1;

    while (length) {
        u64 lba = offset >> shift;
        u32 in_block = (u32)(offset & (block_size - 1u));
        usize available = QBOOT_IO_SCRATCH_SIZE - in_block;
        usize chunk = length < available ? length : available;
        u64 covered = (u64)in_block + (u64)chunk;
        u64 blocks = (covered + block_size - 1u) >> shift;
        usize transfer = (usize)(blocks << shift);
        EFI_STATUS status;

        if (!transfer || transfer > QBOOT_IO_SCRATCH_SIZE)
            return -1;
        status = disk->BlockIo->ReadBlocks(
            disk->BlockIo, disk->BlockIo->Media->MediaId,
            lba, transfer, gIoScratch);
        if (status != EFI_SUCCESS)
            return -1;

        memcpy(destination, gIoScratch + in_block, chunk);
        destination += chunk;
        offset += chunk;
        length -= chunk;
    }
    return 0;
}

static int add_hfs_entry(
    EFI_SYSTEM_TABLE *st,
    EFI_BLOCK_IO_PROTOCOL *bio,
    u64 disk_bytes,
    u32 block_size,
    u32 io_align,
    u64 partition_offset,
    u64 partition_length,
    u32 disk_number,
    u32 partition_number) {
    qboot_efi_entry *entry;
    int result;

    if (gEntryCount >= QBOOT_MAX_ENTRIES || !partition_length ||
        partition_offset > disk_bytes ||
        partition_length > disk_bytes - partition_offset)
        return 0;

    entry = &gEntries[gEntryCount];
    memset(entry, 0, sizeof(*entry));
    entry->Disk.BlockIo = bio;
    entry->Disk.ByteSize = disk_bytes;
    entry->Disk.BlockSize = block_size;
    entry->Disk.IoAlign = io_align;
    entry->PartitionOffset = partition_offset;
    entry->PartitionLength = partition_length;
    entry->DiskNumber = disk_number;
    entry->PartitionNumber = partition_number;

    result = qboot_hfsplus_open(
        &entry->Volume, efi_disk_read, &entry->Disk,
        partition_offset, partition_length);
    if (result != QBOOT_HFS_OK)
        return 0;
    result = qboot_hfsplus_find_macos_boot_efi(&entry->Volume, &entry->BootFile);
    if (result != QBOOT_HFS_OK)
        return 0;

    if (entry->BootFile.data_fork.logical_size < 2u ||
        entry->BootFile.data_fork.logical_size > QBOOT_MAX_BOOT_IMAGE ||
        entry->BootFile.data_fork.logical_size > (u64)(usize)~(usize)0)
        return 0;
    {
        u8 image_signature[2];
        if (qboot_hfsplus_read_file(
                &entry->Volume, &entry->BootFile, 0,
                image_signature, sizeof(image_signature)) != QBOOT_HFS_OK ||
            image_signature[0] != 'M' || image_signature[1] != 'Z')
            return 0;
    }
    if (!entry->BootFile.data_fork.total_blocks ||
        !entry->BootFile.file_id)
        return 0;

    ++gEntryCount;
    print(st, L"  Found Intel OS X loader: disk ");
    print_u32(st, disk_number);
    print(st, L", partition ");
    print_u32(st, partition_number);
    print(st, L"\r\n");
    return 1;
}

static u32 discover_boot_entries(EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_HANDLE *handles = (EFI_HANDLE *)0;
    usize handle_count = 0;
    usize i;
    u32 disk_number = 0;
    EFI_LOCATE_HANDLE_BUFFER locate;
    EFI_HANDLE_PROTOCOL handle_protocol;
    EFI_FREE_POOL free_pool;

    gEntryCount = 0;
    gBlockIoCount = 0;
    gLocateStatus = 0xFFFFFFFFu;
    gHandleCount = 0;
    gProtocolOkCount = 0;
    gMediaPresentCount = 0;
    if (!bs)
        return 0;
    locate = bs->LocateHandleBuffer;
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    if (!locate || !handle_protocol)
        return 0;

    gLocateStatus = (u32)locate(EFI_BY_PROTOCOL, &gEfiBlockIoGuid, (void *)0,
                                &handle_count, &handles);
    gHandleCount = (u32)handle_count;
    if (gLocateStatus != EFI_SUCCESS || !handles)
        return 0;

    for (i = 0; i < handle_count && gEntryCount < QBOOT_MAX_ENTRIES; ++i) {
        EFI_BLOCK_IO_PROTOCOL *bio = (EFI_BLOCK_IO_PROTOCOL *)0;
        EFI_BLOCK_IO_MEDIA *media;
        qboot_efi_disk scan_disk;
        qboot_partition_disk partition_disk;
        qboot_partition_table *partitions = &gPartitionTable;
        u64 block_count;
        u64 disk_bytes;
        unsigned shift;
        u32 p;
        int scan_result;

        if (handle_protocol(handles[i], &gEfiBlockIoGuid,
                            (void **)&bio) != EFI_SUCCESS)
            continue;
        ++gProtocolOkCount;
        if (!bio || !bio->Media)
            continue;
        if (!bio->Media->MediaPresent)
            continue;
        ++gMediaPresentCount;
        media = bio->Media;
#if defined(QBOOT_UEFI_QEMU_TEST)
        qemu_debug_u32("QBOOT_MEDIA_BLOCK_SIZE=", media->BlockSize);
        qemu_debug_u32("QBOOT_MEDIA_IO_ALIGN=", media->IoAlign);
        qemu_debug_u32("QBOOT_MEDIA_LAST_BLOCK_LOW=", (u32)media->LastBlock);
        qemu_debug_u32("QBOOT_MEDIA_LAST_BLOCK_HIGH=", (u32)(media->LastBlock >> 32));
        qemu_debug_u32("QBOOT_MEDIA_LOGICAL_PARTITION=", media->LogicalPartition);
#endif
        shift = power_of_two_shift(media->BlockSize);
        if (shift == 0xFFFFFFFFu || media->BlockSize > 4096u ||
            media->LastBlock == ~(u64)0)
            continue;
        block_count = media->LastBlock + 1u;
        if (block_count > (~(u64)0 >> shift))
            continue;
        disk_bytes = block_count << shift;
        ++disk_number;
        ++gBlockIoCount;

        scan_disk.BlockIo = bio;
        scan_disk.ByteSize = disk_bytes;
        scan_disk.BlockSize = media->BlockSize;
        scan_disk.IoAlign = media->IoAlign;
        partition_disk.read = efi_disk_read;
        partition_disk.context = &scan_disk;
        partition_disk.byte_size = disk_bytes;
        partition_disk.logical_block_size = media->BlockSize;

        scan_result = qboot_partition_scan(&partition_disk, partitions);
        if (scan_result == QBOOT_PART_OK) {
            for (p = 0; p < partitions->count &&
                        gEntryCount < QBOOT_MAX_ENTRIES; ++p) {
                const qboot_partition *part = &partitions->entries[p];
                u64 first_blocks;
                u64 size_blocks;
                u64 partition_offset;
                u64 partition_length;

                if (!qboot_partition_is_apple_hfs(part))
                    continue;
                first_blocks = part->first_lba;
                size_blocks = part->last_lba - part->first_lba + 1u;
                if (first_blocks > (~(u64)0 >> shift) ||
                    size_blocks > (~(u64)0 >> shift))
                    continue;
                partition_offset = first_blocks << shift;
                partition_length = size_blocks << shift;
                (void)add_hfs_entry(
                    st, bio, disk_bytes, media->BlockSize, media->IoAlign,
                    partition_offset, partition_length, disk_number, p + 1u);
            }
        } else if (media->LogicalPartition) {
            /* Some firmware exposes a partition as its own Block I/O handle. */
            (void)add_hfs_entry(
                st, bio, disk_bytes, media->BlockSize, media->IoAlign,
                0, disk_bytes, disk_number, 1);
        }
    }

    if (free_pool && handles)
        (void)free_pool(handles);
    return gEntryCount;
}

static int wait_for_key(EFI_SYSTEM_TABLE *st, u16 *character) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_WAIT_FOR_EVENT wait_event;
    EFI_INPUT_KEY key;
    usize index = 0;
    void *events[1];

    if (!bs || !st->ConIn || !st->ConIn->WaitForKey ||
        !st->ConIn->ReadKeyStroke)
        return 0;
    wait_event = (EFI_WAIT_FOR_EVENT)bs->Slots[9];
    if (!wait_event)
        return 0;
    events[0] = st->ConIn->WaitForKey;

    for (;;) {
        if (wait_event(1, events, &index) != EFI_SUCCESS)
            return 0;
        if (st->ConIn->ReadKeyStroke(st->ConIn, &key) != EFI_SUCCESS)
            continue;
        *character = key.UnicodeChar;
        return 1;
    }
}

static EFI_STATUS boot_entry(
    EFI_SYSTEM_TABLE *st, EFI_HANDLE parent_image, qboot_efi_entry *entry) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    EFI_ALLOCATE_POOL allocate_pool;
    EFI_FREE_POOL free_pool;
    EFI_LOAD_IMAGE load_image;
    EFI_START_IMAGE start_image;
    EFI_UNLOAD_IMAGE unload_image;
    EFI_HANDLE child_image = (EFI_HANDLE)0;
    void *image_buffer = (void *)0;
    usize image_size;
    usize exit_data_size = 0;
    CHAR16 *exit_data = (CHAR16 *)0;
    EFI_STATUS status;

    if (!bs || !entry)
        return (EFI_STATUS)2;
    allocate_pool = (EFI_ALLOCATE_POOL)bs->Slots[5];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    load_image = (EFI_LOAD_IMAGE)bs->Slots[22];
    start_image = (EFI_START_IMAGE)bs->Slots[23];
    unload_image = (EFI_UNLOAD_IMAGE)bs->Slots[25];
    if (!allocate_pool || !free_pool || !load_image || !start_image || !unload_image)
        return (EFI_STATUS)2;

    if (!entry->BootFile.data_fork.logical_size ||
        entry->BootFile.data_fork.logical_size > QBOOT_MAX_BOOT_IMAGE)
        return (EFI_STATUS)2;
    image_size = (usize)entry->BootFile.data_fork.logical_size;

    print(st, L"\r\nReading boot.efi (");
    print_u32(st, (u32)image_size);
    print(st, L" bytes)...\r\n");
    status = allocate_pool(EFI_LOADER_DATA, image_size, &image_buffer);
    if (status != EFI_SUCCESS || !image_buffer) {
        print(st, L"ERROR: EFI AllocatePool failed.\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    if (qboot_hfsplus_read_file(
            &entry->Volume, &entry->BootFile, 0, image_buffer, image_size) != QBOOT_HFS_OK) {
        (void)free_pool(image_buffer);
        print(st, L"ERROR: could not read the HFS+ boot.efi data fork.\r\n");
        return (EFI_STATUS)2;
    }

    print(st, L"Loading boot.efi through UEFI LoadImage...\r\n");
    status = load_image(0, parent_image, (void *)0,
                        image_buffer, image_size, &child_image);
    (void)free_pool(image_buffer);
    if (status != EFI_SUCCESS || !child_image) {
        print(st, L"ERROR: UEFI LoadImage rejected boot.efi; status ");
        print_u32(st, (u32)status);
        print(st, L"\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    print(st, L"Starting Apple boot.efi...\r\n");
    status = start_image(child_image, &exit_data_size, &exit_data);
    (void)unload_image(child_image);
    print(st, L"Apple boot.efi returned to QBoot; status ");
    print_u32(st, (u32)status);
    print(st, L"\r\n");
    if (exit_data && free_pool)
        (void)free_pool(exit_data);
    return status;
}

static EFI_HANDLE gParentImage;

#if defined(QBOOT_UEFI_QEMU_TEST)
static void qemu_debug_text(const char *text) {
    while (*text) {
        u8 value = (u8)*text++;
        __asm__ volatile("outb %0, $0xE9" : : "a"(value));
    }
}

static void qemu_debug_u32(const char *label, u32 value) {
    char digits[10];
    u32 n = 0;
    qemu_debug_text(label);
    do {
        digits[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && n < sizeof(digits));
    while (n) {
        u8 ch = (u8)digits[--n];
        __asm__ volatile("outb %0, $0xE9" : : "a"(ch));
    }
    __asm__ volatile("outb %0, $0xE9" : : "a"((u8)'\n'));
}

static void qemu_debug_exit(u8 code) {
    __asm__ volatile("outb %0, $0xF4" : : "a"(code));
    for (;;) { }
}
#endif

static void show_boot_menu(EFI_SYSTEM_TABLE *st) {
    u32 i;
    u16 key;

    for (;;) {
        print(st, L"\r\nQBOOT - INTEL MAC OS X BOOT MANAGER\r\n");
        print(st, L"-----------------------------------\r\n");
        if (!gEntryCount)
            print(st, L"No HFS+ volume with CoreServices/boot.efi was found.\r\n");
        for (i = 0; i < gEntryCount; ++i) {
            print(st, L"  ");
            print_u32(st, i + 1u);
            print(st, L". Intel OS X / HFS+ (disk ");
            print_u32(st, gEntries[i].DiskNumber);
            print(st, L", partition ");
            print_u32(st, gEntries[i].PartitionNumber);
            print(st, L")\r\n");
        }
        print(st, L"\r\nPress 1-9 to load a selected boot.efi, or Q to quit.\r\n");
        if (!wait_for_key(st, &key))
            return;
        if (key == 'q' || key == 'Q')
            return;
        if (key >= '1' && key <= '9') {
            u32 selected = (u32)(key - '1');
            if (selected < gEntryCount)
                (void)boot_entry(st, gParentImage, &gEntries[selected]);
        }
    }
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image_handle, EFI_SYSTEM_TABLE *system_table) {
    u32 count;
#if defined(QBOOT_UEFI_QEMU_TEST)
    qemu_debug_text("QBOOT_EFI_ENTRY\\n");
#endif
    if (!system_table || !system_table->ConOut)
        return (EFI_STATUS)2;
    gParentImage = image_handle;

    print(system_table, L"\r\nQBoot-Hackintosh UEFI\r\n");
    print(system_table, L"----------------------\r\n");
#if defined(__x86_64__)
    print(system_table, L"Firmware application: x86_64\r\n");
#elif defined(__i386__)
    print(system_table, L"Firmware application: IA32\r\n");
#else
    print(system_table, L"Firmware application: unsupported build target\r\n");
#endif
    print(system_table, L"Read-only GPT/MBR and HFS+ discovery\r\n");

    count = discover_boot_entries(system_table);
    print(system_table, L"Validated Intel OS X loader candidates: ");
    print_u32(system_table, count);
    print(system_table, L"\r\n");

#if defined(QBOOT_UEFI_QEMU_TEST)
    qemu_debug_text("QBOOT_EFI_DISCOVERY_DONE\\n");
    qemu_debug_u32("QBOOT_LOCATE_STATUS=", gLocateStatus);
    qemu_debug_u32("QBOOT_HANDLE_COUNT=", gHandleCount);
    qemu_debug_u32("QBOOT_PROTOCOL_OK=", gProtocolOkCount);
    qemu_debug_u32("QBOOT_MEDIA_PRESENT=", gMediaPresentCount);
    qemu_debug_u32("QBOOT_MEDIA_USABLE=", gBlockIoCount);
    if (gBlockIoCount) {
        qemu_debug_text("QBOOT_BLOCKIO_FOUND\\n");
        if (count == 0) {
            qemu_debug_text("QBOOT_UEFI_TEST_PASS\\n");
            qemu_debug_exit(0x10);
        }
    } else {
        qemu_debug_text("QBOOT_BLOCKIO_NONE\\n");
    }
    qemu_debug_text("QBOOT_UEFI_TEST_FAIL\\n");
    qemu_debug_exit(0x11);
#endif

    show_boot_menu(system_table);
    return EFI_SUCCESS;
}
