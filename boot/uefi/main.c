/* QBoot UEFI boot manager prototype: GPT/MBR + HFS+ boot.efi discovery. */
#if defined(QBOOT_UEFI_QEMU_TEST)
#include "qboot_test_child_image.h"
#endif
#include "../../core/hfsplus.h"
#include "../../core/partition.h"
#include "../../core/pe.h"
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
    u8 Type;
    u8 SubType;
    u16 Length;
} EFI_DEVICE_PATH_PROTOCOL;

typedef struct EFI_SYSTEM_TABLE EFI_SYSTEM_TABLE;

typedef struct {
    u32 Revision;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
    EFI_DEVICE_PATH_PROTOCOL *FilePath;
    void *Reserved;
    u32 LoadOptionsSize;
    void *LoadOptions;
    void *ImageBase;
    u64 ImageSize;
    u32 ImageCodeType;
    u32 ImageDataType;
    EFI_STATUS (EFIAPI *Unload)(EFI_HANDLE);
} EFI_LOADED_IMAGE_PROTOCOL;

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
    EFI_BLOCK_IO_MEDIA *Media;
    EFI_STATUS (EFIAPI *Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, u32, u64, usize, void *);
    EFI_STATUS (EFIAPI *FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
};

typedef EFI_STATUS (EFIAPI *EFI_LOCATE_HANDLE_BUFFER)(
    u32, EFI_GUID *, void *, usize *, EFI_HANDLE **);
typedef EFI_STATUS (EFIAPI *EFI_HANDLE_PROTOCOL)(EFI_HANDLE, EFI_GUID *, void **);
typedef EFI_STATUS (EFIAPI *EFI_LOCATE_DEVICE_PATH)(
    EFI_GUID *, EFI_DEVICE_PATH_PROTOCOL **, EFI_HANDLE *);
typedef EFI_STATUS (EFIAPI *EFI_WAIT_FOR_EVENT)(usize, void **, usize *);
typedef EFI_STATUS (EFIAPI *EFI_ALLOCATE_POOL)(u32, usize, void **);
typedef EFI_STATUS (EFIAPI *EFI_FREE_POOL)(void *);
typedef EFI_STATUS (EFIAPI *EFI_GET_MEMORY_MAP)(
    usize *, void *, usize *, usize *, u32 *);
#define EFI_ERROR_BIT ((EFI_STATUS)1u << (sizeof(EFI_STATUS) * 8u - 1u))
#define EFI_BUFFER_TOO_SMALL (EFI_ERROR_BIT | (EFI_STATUS)5u)
typedef EFI_STATUS (EFIAPI *EFI_LOAD_IMAGE)(
    BOOLEAN, EFI_HANDLE, void *, void *, usize, EFI_HANDLE *);
typedef EFI_STATUS (EFIAPI *EFI_START_IMAGE)(EFI_HANDLE, usize *, CHAR16 **);
typedef EFI_STATUS (EFIAPI *EFI_UNLOAD_IMAGE)(EFI_HANDLE);

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *Slots[36]; /* Boot Services functions 0 through 35. */
    EFI_LOCATE_HANDLE_BUFFER LocateHandleBuffer; /* Function 36. */
} EFI_BOOT_SERVICES;

struct EFI_SYSTEM_TABLE {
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
};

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
    EFI_HANDLE BlockIoHandle;
    qboot_partition Partition;
    u8 MbrDiskSignature[4];
    u8 HasPartitionInfo;
    u8 IsPartitionHandle;
    u64 PartitionOffset;
    u64 PartitionLength;
    u32 DiskNumber;
    u32 PartitionNumber;
} qboot_efi_entry;

static EFI_GUID gEfiBlockIoGuid = {
    0x964e5b21, 0x6459, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static EFI_GUID gEfiDevicePathGuid = {
    0x09576e91, 0x6d3f, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static EFI_GUID gEfiLoadedImageGuid = {
    0x5b1b31a1, 0x9562, 0x11d2,
    {0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static EFI_GUID gEfiLoadedImageDevicePathGuid = {
    0xbc62157e, 0x3e33, 0x4fec,
    {0x99, 0x20, 0x2d, 0x3b, 0x36, 0xd7, 0x50, 0xdf}
};
#if defined(QBOOT_UEFI_QEMU_TEST)
static EFI_GUID gEfiSimpleFileSystemGuid = {
    0x964e5b22, 0x6459, 0x11d2,
    {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
#endif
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

static void print_u64(EFI_SYSTEM_TABLE *st, u64 value) {
    CHAR16 digits[21];
    usize count = 0;
    do {
        digits[count++] = (CHAR16)('0' + (u32)(value % 10u));
        value /= 10u;
    } while (value && count < 20u);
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

static u16 read_le16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u32 read_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) |
           ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static int discover_memory_map(EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs;
    EFI_GET_MEMORY_MAP get_memory_map;
    EFI_ALLOCATE_POOL allocate_pool;
    EFI_FREE_POOL free_pool;
    EFI_STATUS status;
    usize map_size = 0;
    usize map_key = 0;
    usize descriptor_size = 0;
    usize allocated_size;
    u32 version = 0;
    u8 *map = (u8 *)0;
    u64 conventional_pages = 0;
    usize descriptor_count;
    usize i;
    usize pages_offset;

    if (!st || !st->BootServices)
        return 0;
    bs = st->BootServices;
    get_memory_map = (EFI_GET_MEMORY_MAP)bs->Slots[4];
    allocate_pool = (EFI_ALLOCATE_POOL)bs->Slots[5];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    if (!get_memory_map || !allocate_pool || !free_pool) {
        print(st, L"ERROR: UEFI GetMemoryMap/AllocatePool/FreePool is unavailable.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_SERVICES_UNAVAILABLE\r\n");
        return 0;
    }

    status = get_memory_map(
        &map_size, (void *)0, &map_key, &descriptor_size, &version);
    if (status != EFI_BUFFER_TOO_SMALL || !descriptor_size ||
        descriptor_size > ((usize)~(usize)0 - map_size) / 2u) {
        print(st, L"ERROR: UEFI GetMemoryMap did not return a valid required size.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_SIZE_QUERY_FAILED\r\n");
        print(st, L"QBOOT_EFI_STATUS=");
        print_u64(st, (u64)status);
        print(st, L"\r\n");
        return 0;
    }

    allocated_size = map_size + descriptor_size * 2u;
    status = allocate_pool(EFI_LOADER_DATA, allocated_size, (void **)&map);
    if (status != EFI_SUCCESS || !map) {
        print(st, L"ERROR: cannot allocate a buffer for the UEFI memory map.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_BUFFER_ALLOC_FAILED\r\n");
        print(st, L"QBOOT_EFI_STATUS=");
        print_u64(st, (u64)status);
        print(st, L"\r\n");
        return 0;
    }

    map_size = allocated_size;
    status = get_memory_map(
        &map_size, map, &map_key, &descriptor_size, &version);
    if (status != EFI_SUCCESS || !descriptor_size ||
        map_size > allocated_size || map_size % descriptor_size != 0u ||
        version != 1u || descriptor_size < 36u) {
        (void)free_pool(map);
        print(st, L"ERROR: UEFI memory map has an unsupported or invalid descriptor layout.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_DESCRIPTOR_INVALID\r\n");
        print(st, L"QBOOT_EFI_STATUS=");
        print_u64(st, (u64)status);
        print(st, L"\r\n");
        return 0;
    }

#if defined(__x86_64__)
    pages_offset = 24u;
#else
    /* IA32 firmware descriptors may be 36 bytes (4-byte alignment)
       or 40 bytes (8-byte alignment). */
    pages_offset = descriptor_size >= 40u ? 24u : 20u;
#endif
    if (pages_offset > descriptor_size ||
        descriptor_size - pages_offset < 8u) {
        (void)free_pool(map);
        print(st, L"ERROR: UEFI memory descriptor is too small for NumberOfPages.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_DESCRIPTOR_INVALID\r\n");
        return 0;
    }

    descriptor_count = map_size / descriptor_size;
    if (!descriptor_count) {
        (void)free_pool(map);
        print(st, L"ERROR: UEFI memory map contains no descriptors.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_EMPTY\r\n");
        return 0;
    }
    for (i = 0; i < descriptor_count; ++i) {
        const u8 *descriptor = map + i * descriptor_size;
        u32 type = read_le32(descriptor);
        u64 pages = 0;
        if (type != 7u) /* EfiConventionalMemory */
            continue;
        memcpy(&pages, descriptor + pages_offset, sizeof(pages));
        if ((~(u64)0) - conventional_pages < pages) {
            (void)free_pool(map);
            print(st, L"ERROR: conventional-memory page total overflowed.\r\n");
            print(st, L"QBOOT_STAGE=MEMORY_MAP_PAGE_TOTAL_OVERFLOW\r\n");
            return 0;
        }
        conventional_pages += pages;
    }

    (void)free_pool(map);
    if (!conventional_pages) {
        print(st, L"ERROR: UEFI memory map reported no conventional memory pages.\r\n");
        print(st, L"QBOOT_STAGE=MEMORY_MAP_NO_CONVENTIONAL_MEMORY\r\n");
        return 0;
    }
    print(st, L"UEFI memory map descriptors: ");
    print_u32(st, (u32)descriptor_count);
    print(st, L", conventional memory: ");
    print_u64(st, conventional_pages / 256u);
    print(st, L" MiB\r\n");
#if defined(QBOOT_UEFI_QEMU_TEST)
    qemu_debug_text("QBOOT_MEMORY_MAP_PASS\n");
    qemu_debug_u32("QBOOT_MEMORY_MAP_DESCRIPTORS=", (u32)descriptor_count);
    qemu_debug_u32("QBOOT_MEMORY_MAP_CONVENTIONAL_MB=",
                   (u32)(conventional_pages / 256u));
#endif
    return 1;
}

#if defined(QBOOT_UEFI_QEMU_TEST)
static u64 read_le64(const u8 *p) {
    return (u64)read_le32(p) | ((u64)read_le32(p + 4u) << 32);
}
#endif

static void write_le16(u8 *p, u16 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
}

static void write_le32(u8 *p, u32 value) {
    p[0] = (u8)value;
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

static void write_le64(u8 *p, u64 value) {
    write_le32(p, (u32)value);
    write_le32(p + 4, (u32)(value >> 32));
}

static int inspect_device_path(
    const EFI_DEVICE_PATH_PROTOCOL *path,
    usize *path_size,
    usize *prefix_size,
    const u8 **last_node,
    usize *last_node_offset) {
    const u8 *bytes = (const u8 *)path;
    usize offset = 0;
    usize previous = 0;

    if (!path || !path_size || !prefix_size || !last_node || !last_node_offset)
        return 0;

    while (offset <= 4096u - 4u) {
        u16 node_length = read_le16(bytes + offset + 2u);
        u8 type = bytes[offset];
        u8 subtype = bytes[offset + 1u];

        if (node_length < 4u || (usize)node_length > 4096u - offset)
            return 0;
        if (type == 0x7Fu) {
            if (subtype != 0xFFu || node_length != 4u)
                return 0; /* Multi-instance paths are not merged implicitly. */
            *path_size = offset + 4u;
            *prefix_size = offset;
            *last_node = offset ? bytes + previous : (const u8 *)0;
            *last_node_offset = offset ? previous : 0;
            return 1;
        }
        previous = offset;
        offset += node_length;
    }
    return 0;
}

static const CHAR16 gBootFilePath[] =
    L"\\System\\Library\\CoreServices\\boot.efi";

static EFI_STATUS build_boot_device_path(
    EFI_SYSTEM_TABLE *st,
    const qboot_efi_entry *entry,
    const CHAR16 *file_path,
    EFI_DEVICE_PATH_PROTOCOL **result_path,
    usize *result_size) {
    EFI_BOOT_SERVICES *bs;
    EFI_HANDLE_PROTOCOL handle_protocol;
    EFI_ALLOCATE_POOL allocate_pool;
    EFI_BLOCK_IO_MEDIA *media;
    EFI_DEVICE_PATH_PROTOCOL *base_path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    const u8 *last_node = (const u8 *)0;
    usize base_path_size = 0;
    usize base_prefix_size = 0;
    usize last_node_offset = 0;
    usize hard_drive_size = 0;
    usize file_path_size = 0;
    usize file_path_chars = 0;
    usize total_size = 0;
    u8 *output;
    u8 *node;
    int append_hard_drive = 0;
    EFI_STATUS status;

    if (!st || !st->BootServices || !entry || !file_path ||
        !result_path || !result_size || !entry->BlockIoHandle)
        return (EFI_STATUS)2;
    *result_path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    *result_size = 0;
    bs = st->BootServices;
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    allocate_pool = (EFI_ALLOCATE_POOL)bs->Slots[5];
    if (!handle_protocol || !allocate_pool)
        return (EFI_STATUS)2;

    status = handle_protocol(entry->BlockIoHandle, &gEfiDevicePathGuid,
                             (void **)&base_path);
    if (status != EFI_SUCCESS || !base_path ||
        !inspect_device_path(base_path, &base_path_size, &base_prefix_size,
                             &last_node, &last_node_offset))
        return status ? status : (EFI_STATUS)2;
    (void)base_path_size;

    media = entry->Disk.BlockIo ? entry->Disk.BlockIo->Media : (EFI_BLOCK_IO_MEDIA *)0;
    if (!media)
        return (EFI_STATUS)2;

    if (entry->IsPartitionHandle) {
        if (!media->LogicalPartition ||
            !last_node || last_node[0] != 4u || last_node[1] != 1u ||
            read_le16(last_node + 2u) != 42u ||
            read_le32(last_node + 4u) == 0u)
            return (EFI_STATUS)2;
        if (last_node[40] == (u8)1u && read_le32(last_node + 4u) > 4u)
            return (EFI_STATUS)3;
    } else {
        if (media->LogicalPartition ||
            !entry->HasPartitionInfo || !entry->Partition.partition_number)
            return (EFI_STATUS)2;
        if (last_node && last_node[0] == 4u && last_node[1] == 1u) {
            if (read_le16(last_node + 2u) != 42u ||
                read_le32(last_node + 4u) != 0u)
                return (EFI_STATUS)2;
            base_prefix_size = last_node_offset; /* Replace the whole-disk HD node. */
        }
        if (entry->Partition.scheme == QBOOT_PART_SCHEME_MBR &&
            entry->Partition.partition_number > 4u)
            return (EFI_STATUS)3; /* UEFI Hard Drive nodes define MBR slots 1..4. */
        append_hard_drive = 1;
        hard_drive_size = 42u;
    }

    if (entry->Partition.scheme != QBOOT_PART_SCHEME_GPT &&
        entry->Partition.scheme != QBOOT_PART_SCHEME_MBR && !entry->IsPartitionHandle)
        return (EFI_STATUS)2;
    while (file_path[file_path_chars]) {
        if (file_path_chars > 0x7FFFu)
            return (EFI_STATUS)2;
        ++file_path_chars;
    }
    file_path_size = 4u + (file_path_chars + 1u) * sizeof(CHAR16);
    if (file_path_size > 0xFFFFu ||
        base_prefix_size > (usize)~(usize)0 - hard_drive_size ||
        base_prefix_size + hard_drive_size >
            (usize)~(usize)0 - file_path_size - 4u)
        return (EFI_STATUS)2;
    total_size = base_prefix_size + hard_drive_size + file_path_size + 4u;
    status = allocate_pool(EFI_LOADER_DATA, total_size, (void **)&output);
    if (status != EFI_SUCCESS || !output)
        return status ? status : (EFI_STATUS)2;

    memcpy(output, base_path, base_prefix_size);
    node = output + base_prefix_size;
    if (append_hard_drive) {
        memset(node, 0, hard_drive_size);
        node[0] = 4u;       /* MEDIA_DEVICE_PATH */
        node[1] = 1u;       /* MEDIA_HARDDRIVE_DP */
        write_le16(node + 2u, 42u);
        write_le32(node + 4u, entry->Partition.partition_number);
        write_le64(node + 8u, entry->Partition.first_lba);
        write_le64(node + 16u,
                   entry->Partition.last_lba - entry->Partition.first_lba + 1u);
        if (entry->Partition.scheme == QBOOT_PART_SCHEME_GPT) {
            memcpy(node + 24u, entry->Partition.unique_guid, 16u);
            node[40] = 2u; /* GPT */
            node[41] = 2u; /* GUID signature */
        } else if (entry->Partition.scheme == QBOOT_PART_SCHEME_MBR) {
            memcpy(node + 24u, entry->MbrDiskSignature, 4u);
            node[40] = 1u; /* MBR */
            node[41] = (entry->MbrDiskSignature[0] ||
                        entry->MbrDiskSignature[1] ||
                        entry->MbrDiskSignature[2] ||
                        entry->MbrDiskSignature[3]) ? 1u : 0u;
        } else {
            EFI_FREE_POOL free_pool = (EFI_FREE_POOL)bs->Slots[6];
            if (free_pool)
                (void)free_pool(output);
            return (EFI_STATUS)2;
        }
        node += hard_drive_size;
    }

    memset(node, 0, file_path_size + 4u);
    node[0] = 4u; /* MEDIA_DEVICE_PATH */
    node[1] = 4u; /* MEDIA_FILEPATH_DP */
    write_le16(node + 2u, (u16)file_path_size);
    memcpy(node + 4u, file_path, file_path_size - 4u);
    node += file_path_size;
    node[0] = 0x7Fu; /* END_DEVICE_PATH_TYPE */
    node[1] = 0xFFu; /* END_ENTIRE_DEVICE_PATH_SUBTYPE */
    write_le16(node + 2u, 4u);

    *result_path = (EFI_DEVICE_PATH_PROTOCOL *)output;
    *result_size = total_size;
    return EFI_SUCCESS;
}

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

static void report_hfs_candidate_failure(
    EFI_SYSTEM_TABLE *st,
    u32 disk_number,
    u32 partition_number,
    const CHAR16 *stage,
    int result) {
    print(st, L"  Skipping disk ");
    print_u32(st, disk_number);
    print(st, L", partition ");
    print_u32(st, partition_number);
    print(st, L": ");
    print(st, stage);
    print(st, L" (QBOOT_STAGE=");
    print(st, stage);
    print(st, L")");
    if (result != QBOOT_HFS_OK) {
        print(st, L" (HFS status ");
        print_u32(st, (u32)(-result));
        print(st, L")");
    }
    print(st, L"\r\n");
}

static int add_hfs_entry(
    EFI_SYSTEM_TABLE *st,
    EFI_HANDLE block_io_handle,
    EFI_BLOCK_IO_PROTOCOL *bio,
    u64 disk_bytes,
    u32 block_size,
    u32 io_align,
    u64 partition_offset,
    u64 partition_length,
    u32 disk_number,
    const qboot_partition *partition,
    const u8 *mbr_disk_signature,
    int is_partition_handle) {
    qboot_efi_entry *entry;
    u32 partition_number = partition ? partition->partition_number : 1u;
    int result;

    if (gEntryCount >= QBOOT_MAX_ENTRIES || !partition_length ||
        partition_offset > disk_bytes ||
        partition_length > disk_bytes - partition_offset) {
        report_hfs_candidate_failure(
            st, disk_number, partition_number,
            L"PARTITION_RANGE_INVALID", QBOOT_HFS_E_INVALID);
        return 0;
    }

    entry = &gEntries[gEntryCount];
    memset(entry, 0, sizeof(*entry));
    entry->Disk.BlockIo = bio;
    entry->Disk.ByteSize = disk_bytes;
    entry->Disk.BlockSize = block_size;
    entry->Disk.IoAlign = io_align;
    entry->BlockIoHandle = block_io_handle;
    entry->PartitionOffset = partition_offset;
    entry->PartitionLength = partition_length;
    entry->DiskNumber = disk_number;
    entry->IsPartitionHandle = (u8)(is_partition_handle != 0);
    if (partition) {
        entry->Partition = *partition;
        entry->HasPartitionInfo = 1;
        entry->PartitionNumber = partition->partition_number;
    } else {
        entry->PartitionNumber = partition_number;
    }
    if (mbr_disk_signature)
        memcpy(entry->MbrDiskSignature, mbr_disk_signature, 4u);

    result = qboot_hfsplus_open(
        &entry->Volume, efi_disk_read, &entry->Disk,
        partition_offset, partition_length);
    if (result != QBOOT_HFS_OK) {
        report_hfs_candidate_failure(
            st, disk_number, partition_number,
            L"HFS_VOLUME_OPEN_FAILED", result);
        return 0;
    }

    result = qboot_hfsplus_find_macos_boot_efi(
        &entry->Volume, &entry->BootFile);
    if (result != QBOOT_HFS_OK) {
        report_hfs_candidate_failure(
            st, disk_number, partition_number,
            L"BOOT_FILE_DISCOVERY_FAILED", result);
        return 0;
    }

    if (entry->BootFile.data_fork.logical_size < 2u ||
        entry->BootFile.data_fork.logical_size > QBOOT_MAX_BOOT_IMAGE ||
        entry->BootFile.data_fork.logical_size > (u64)(usize)~(usize)0) {
        report_hfs_candidate_failure(
            st, disk_number, partition_number,
            L"BOOT_IMAGE_SIZE_INVALID", QBOOT_HFS_E_INVALID);
        return 0;
    }

    {
        u8 image_signature[2];
        result = qboot_hfsplus_read_file(
            &entry->Volume, &entry->BootFile, 0,
            image_signature, sizeof(image_signature));
        if (result != QBOOT_HFS_OK) {
            report_hfs_candidate_failure(
                st, disk_number, partition_number,
                L"BOOT_IMAGE_HEADER_READ_FAILED", result);
            return 0;
        }
        if (image_signature[0] != 'M' || image_signature[1] != 'Z') {
            report_hfs_candidate_failure(
                st, disk_number, partition_number,
                L"BOOT_IMAGE_NOT_PE", QBOOT_HFS_E_INVALID);
            return 0;
        }
    }

    if (!entry->BootFile.data_fork.total_blocks ||
        !entry->BootFile.file_id) {
        report_hfs_candidate_failure(
            st, disk_number, partition_number,
            L"BOOT_FILE_METADATA_INVALID", QBOOT_HFS_E_INVALID);
        return 0;
    }

    ++gEntryCount;
    print(st, L"  Found Intel OS X loader: disk ");
    print_u32(st, disk_number);
    print(st, L", partition ");
    print_u32(st, entry->PartitionNumber);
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
            u8 mbr_disk_signature[4] = {0, 0, 0, 0};
            if (partitions->scheme == QBOOT_PART_SCHEME_MBR)
                (void)efi_disk_read(&scan_disk, 440u,
                                    mbr_disk_signature, sizeof(mbr_disk_signature));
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
                    st, handles[i], bio, disk_bytes, media->BlockSize,
                    media->IoAlign, partition_offset, partition_length,
                    disk_number, part, mbr_disk_signature, 0);
            }
        } else if (media->LogicalPartition) {
            /* Firmware partition handles already include their Hard Drive node. */
            (void)add_hfs_entry(
                st, handles[i], bio, disk_bytes, media->BlockSize,
                media->IoAlign, 0, disk_bytes, disk_number,
                (const qboot_partition *)0, (const u8 *)0, 1);
        } else {
            print(st, L"Disk ");
            print_u32(st, disk_number);
            print(st, L": partition table scan failed (QBOOT_PART_STATUS=");
            print_u32(st, (u32)(-scan_result));
            print(st, L")\\r\\n");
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
    EFI_HANDLE_PROTOCOL handle_protocol;
    EFI_LOCATE_DEVICE_PATH locate_device_path;
    EFI_LOAD_IMAGE load_image;
    EFI_START_IMAGE start_image;
    EFI_UNLOAD_IMAGE unload_image;
    EFI_HANDLE child_image = (EFI_HANDLE)0;
    EFI_HANDLE resolved_device = (EFI_HANDLE)0;
    EFI_BLOCK_IO_PROTOCOL *resolved_block_io = (EFI_BLOCK_IO_PROTOCOL *)0;
    EFI_LOADED_IMAGE_PROTOCOL *loaded_image = (EFI_LOADED_IMAGE_PROTOCOL *)0;
    EFI_DEVICE_PATH_PROTOCOL *device_path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    EFI_DEVICE_PATH_PROTOCOL *remaining_path;
    void *image_buffer = (void *)0;
    usize image_size;
    usize device_path_size = 0;
    usize exit_data_size = 0;
    CHAR16 *exit_data = (CHAR16 *)0;
    EFI_STATUS status;
    qboot_pe_info pe_info;
    int pe_result;

    if (!bs || !entry)
        return (EFI_STATUS)2;
    allocate_pool = (EFI_ALLOCATE_POOL)bs->Slots[5];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    locate_device_path = (EFI_LOCATE_DEVICE_PATH)bs->Slots[20];
    load_image = (EFI_LOAD_IMAGE)bs->Slots[22];
    start_image = (EFI_START_IMAGE)bs->Slots[23];
    unload_image = (EFI_UNLOAD_IMAGE)bs->Slots[25];
    if (!allocate_pool || !free_pool || !handle_protocol ||
        !locate_device_path || !load_image || !start_image || !unload_image)
        return (EFI_STATUS)2;

    if (!entry->BootFile.data_fork.logical_size ||
        entry->BootFile.data_fork.logical_size > QBOOT_MAX_BOOT_IMAGE)
        return (EFI_STATUS)2;
    image_size = (usize)entry->BootFile.data_fork.logical_size;

    status = build_boot_device_path(
        st, entry, gBootFilePath, &device_path, &device_path_size);
    (void)device_path_size;
    if (status != EFI_SUCCESS || !device_path) {
        if (status == (EFI_STATUS)3)
            print(st, L"ERROR: this logical MBR partition cannot be represented by a standard UEFI Hard Drive Device Path (MBR slots 1-4 only).\r\n");
        else
            print(st, L"ERROR: cannot construct a valid source device path for this boot volume.\r\n");
        print(st, L"QBOOT_STAGE=DEVICE_PATH_BUILD_FAILED\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    remaining_path = device_path;
    status = locate_device_path(&gEfiBlockIoGuid, &remaining_path, &resolved_device);
    if (status != EFI_SUCCESS || !resolved_device || !remaining_path ||
        handle_protocol(resolved_device, &gEfiBlockIoGuid,
                        (void **)&resolved_block_io) != EFI_SUCCESS ||
        !resolved_block_io || !resolved_block_io->Media ||
        !resolved_block_io->Media->MediaPresent) {
        (void)free_pool(device_path);
        print(st, L"ERROR: UEFI could not resolve the selected volume device path to Block I/O.\r\n");
        print(st, L"QBOOT_STAGE=DEVICE_PATH_RESOLUTION_FAILED\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    print(st, L"\r\nReading boot.efi (");
    print_u32(st, (u32)image_size);
    print(st, L" bytes)...\r\n");
    status = allocate_pool(EFI_LOADER_DATA, image_size, &image_buffer);
    if (status != EFI_SUCCESS || !image_buffer) {
        (void)free_pool(device_path);
        print(st, L"ERROR: EFI AllocatePool failed while reading boot.efi.\r\n");
        print(st, L"QBOOT_STAGE=BOOT_IMAGE_ALLOCATE_FAILED\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    if (qboot_hfsplus_read_file(
            &entry->Volume, &entry->BootFile, 0, image_buffer, image_size) != QBOOT_HFS_OK) {
        (void)free_pool(image_buffer);
        (void)free_pool(device_path);
        print(st, L"ERROR: could not read the HFS+ boot.efi data fork.\r\n");
        print(st, L"QBOOT_STAGE=BOOT_IMAGE_READ_FAILED\r\n");
        return (EFI_STATUS)2;
    }

#if defined(__x86_64__)
    pe_result = qboot_pe_validate(
        image_buffer, image_size, QBOOT_PE_MACHINE_X64, &pe_info);
#elif defined(__i386__)
    pe_result = qboot_pe_validate(
        image_buffer, image_size, QBOOT_PE_MACHINE_I386, &pe_info);
#else
    pe_result = QBOOT_PE_E_MACHINE;
#endif
    if (pe_result != QBOOT_PE_OK) {
        (void)free_pool(image_buffer);
        (void)free_pool(device_path);
        if (pe_result == QBOOT_PE_E_MACHINE)
            print(st, L"ERROR: boot.efi architecture does not match this EFI application.\r\n");
        else if (pe_result == QBOOT_PE_E_SUBSYSTEM)
            print(st, L"ERROR: boot.efi is not an EFI Application (subsystem 10).\r\n");
        else
            print(st, L"ERROR: boot.efi has an invalid or truncated PE/COFF image.\r\n");
        print(st, L"QBOOT_STAGE=PE_VALIDATION_FAILED\r\n");
        print(st, L"QBOOT_PE_STATUS=");
        print_u32(st, (u32)(-pe_result));
        print(st, L"\r\nQBOOT_PE_STAGE=");
        print_u32(st, pe_info.failure_stage);
        print(st, L"\r\n");
        return (EFI_STATUS)2;
    }
    print(st, L"boot.efi PE/COFF architecture, EFI subsystem and sections validated.\r\n");

    print(st, L"Loading boot.efi with its source device path...\r\n");
    status = load_image(0, parent_image, device_path,
                        image_buffer, image_size, &child_image);
    (void)free_pool(image_buffer);
    if (status != EFI_SUCCESS || !child_image) {
        (void)free_pool(device_path);
        print(st, L"ERROR: UEFI LoadImage rejected boot.efi; status ");
        print_u32(st, (u32)status);
        print(st, L"\r\nQBOOT_STAGE=LOAD_IMAGE_FAILED\r\n");
        return status ? status : (EFI_STATUS)2;
    }

    status = handle_protocol(child_image, &gEfiLoadedImageGuid,
                             (void **)&loaded_image);
    if (status != EFI_SUCCESS || !loaded_image ||
        loaded_image->ParentHandle != parent_image ||
        !loaded_image->DeviceHandle || !loaded_image->FilePath) {
        (void)unload_image(child_image);
        (void)free_pool(device_path);
        print(st, L"ERROR: loaded boot.efi has no valid parent/device/file-path context.\r\n");
        print(st, L"QBOOT_STAGE=LOADED_IMAGE_CONTEXT_INVALID\r\n");
        return status ? status : (EFI_STATUS)2;
    }
    {
        void *loaded_device_path = (void *)0;
        if (handle_protocol(child_image, &gEfiLoadedImageDevicePathGuid,
                            &loaded_device_path) != EFI_SUCCESS ||
            !loaded_device_path) {
            (void)unload_image(child_image);
            (void)free_pool(device_path);
            print(st, L"ERROR: firmware did not install Loaded Image Device Path protocol.\r\n");
            print(st, L"QBOOT_STAGE=LOADED_IMAGE_DEVICE_PATH_MISSING\r\n");
            return (EFI_STATUS)2;
        }
    }

    print(st, L"Loaded Image parent, device and file path are valid.\r\n");
    print(st, L"Starting Apple boot.efi...\r\n");
    status = start_image(child_image, &exit_data_size, &exit_data);
    (void)unload_image(child_image);
    (void)free_pool(device_path);
    print(st, L"Apple boot.efi returned to QBoot; status ");
    print_u32(st, (u32)status);
    print(st, L"\r\nQBOOT_STAGE=CHILD_IMAGE_RETURNED\r\n");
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

static const u8 *qemu_find_last_node(
    const EFI_DEVICE_PATH_PROTOCOL *path, u8 wanted_type, u8 wanted_subtype) {
    const u8 *bytes = (const u8 *)path;
    usize offset = 0;
    const u8 *found = (const u8 *)0;
    while (offset <= 4096u - 4u) {
        u16 length = read_le16(bytes + offset + 2u);
        if (length < 4u || (usize)length > 4096u - offset)
            return (const u8 *)0;
        if (bytes[offset] == 0x7Fu)
            return found;
        if (bytes[offset] == wanted_type && bytes[offset + 1u] == wanted_subtype)
            found = bytes + offset;
        offset += length;
    }
    return (const u8 *)0;
}

static int qemu_verify_partition_path(
    EFI_SYSTEM_TABLE *st, qboot_efi_entry *entry,
    u32 expected_partition, u64 expected_start, u64 expected_size,
    u8 expected_mbr_type, u8 expected_signature_type,
    const u8 *expected_signature) {
    EFI_DEVICE_PATH_PROTOCOL *path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    usize path_size = 0;
    const u8 *hd;
    const u8 *file;
    EFI_STATUS status = build_boot_device_path(
        st, entry, gBootFilePath, &path, &path_size);
    int ok = 0;
    if (status != EFI_SUCCESS || !path)
        return 0;
    (void)path_size;
    hd = qemu_find_last_node(path, 4u, 1u);
    file = qemu_find_last_node(path, 4u, 4u);
    if (hd && file && read_le16(hd + 2u) == 42u &&
        read_le32(hd + 4u) == expected_partition &&
        read_le64(hd + 8u) == expected_start &&
        read_le64(hd + 16u) == expected_size &&
        hd[40] == expected_mbr_type &&
        hd[41] == expected_signature_type &&
        memcmp(hd + 24u, expected_signature, 16u) == 0 &&
        file[0] == 4u && file[1] == 4u)
        ok = 1;
    {
        EFI_FREE_POOL free_pool = (EFI_FREE_POOL)st->BootServices->Slots[6];
        if (free_pool)
            (void)free_pool(path);
    }
    return ok;
}

static int qemu_test_partition_path_builders(EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st ? st->BootServices : (EFI_BOOT_SERVICES *)0;
    EFI_HANDLE *handles = (EFI_HANDLE *)0;
    usize count = 0, i;
    EFI_HANDLE raw_handle = (EFI_HANDLE)0;
    EFI_BLOCK_IO_PROTOCOL *raw_bio = (EFI_BLOCK_IO_PROTOCOL *)0;
    EFI_LOCATE_HANDLE_BUFFER locate;
    EFI_HANDLE_PROTOCOL handle_protocol;
    EFI_FREE_POOL free_pool;
    EFI_STATUS status;
    qboot_efi_entry entry;
    u8 guid[16], mbr_signature[16];
    int raw_found = 0;

    if (!bs)
        return 0;
    locate = bs->LocateHandleBuffer;
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    if (!locate || !handle_protocol || !free_pool)
        return 0;
    status = locate(EFI_BY_PROTOCOL, &gEfiBlockIoGuid, (void *)0, &count, &handles);
    if (status != EFI_SUCCESS || !handles)
        return 0;

    for (i = 0; i < count; ++i) {
        EFI_BLOCK_IO_PROTOCOL *bio = (EFI_BLOCK_IO_PROTOCOL *)0;
        if (handle_protocol(handles[i], &gEfiBlockIoGuid, (void **)&bio) != EFI_SUCCESS ||
            !bio || !bio->Media || !bio->Media->MediaPresent)
            continue;
        if (!bio->Media->LogicalPartition) {
            raw_handle = handles[i];
            raw_bio = bio;
            raw_found = 1;
            break;
        }
    }
    (void)free_pool(handles);
    if (!raw_found)
        return 0;

    memset(&entry, 0, sizeof(entry));
    entry.BlockIoHandle = raw_handle;
    entry.Disk.BlockIo = raw_bio;
    entry.HasPartitionInfo = 1;
    entry.Partition.scheme = QBOOT_PART_SCHEME_GPT;
    entry.Partition.partition_number = 2u;
    entry.Partition.first_lba = 8u;
    entry.Partition.last_lba = 39u;
    for (i = 0; i < 16u; ++i)
        guid[i] = (u8)(0xA0u + i);
    memcpy(entry.Partition.unique_guid, guid, 16u);
    memset(mbr_signature, 0, sizeof(mbr_signature));
    if (!qemu_verify_partition_path(st, &entry, 2u, 8u, 32u, 2u, 2u, guid))
        return 0;
    qemu_debug_text("QBOOT_TEST_GPT_HARDDRIVE_NODE_PASS\\n");

    entry.Partition.scheme = QBOOT_PART_SCHEME_MBR;
    entry.Partition.partition_number = 2u;
    memset(entry.MbrDiskSignature, 0, sizeof(entry.MbrDiskSignature));
    entry.MbrDiskSignature[0] = 0x12u;
    entry.MbrDiskSignature[1] = 0x34u;
    entry.MbrDiskSignature[2] = 0x56u;
    entry.MbrDiskSignature[3] = 0x78u;
    memcpy(mbr_signature, entry.MbrDiskSignature, 4u);
    memset(mbr_signature + 4u, 0, 12u);
    if (!qemu_verify_partition_path(st, &entry, 2u, 8u, 32u, 1u, 1u, mbr_signature))
        return 0;
    qemu_debug_text("QBOOT_TEST_MBR_HARDDRIVE_NODE_PASS\\n");

    entry.Partition.partition_number = 5u;
    {
        EFI_DEVICE_PATH_PROTOCOL *path = (EFI_DEVICE_PATH_PROTOCOL *)0;
        usize path_size = 0;
        status = build_boot_device_path(
            st, &entry, gBootFilePath, &path, &path_size);
        if (status != (EFI_STATUS)3 || path)
            return 0;
    }
    qemu_debug_text("QBOOT_TEST_MBR_LOGICAL_REJECT_PASS\\n");
    return 1;
}

static int qemu_test_load_image_device_path(
    EFI_HANDLE parent_image, EFI_SYSTEM_TABLE *st) {
    EFI_BOOT_SERVICES *bs = st ? st->BootServices : (EFI_BOOT_SERVICES *)0;
    EFI_HANDLE_PROTOCOL handle_protocol;
    EFI_LOCATE_DEVICE_PATH locate_device_path;
    EFI_LOAD_IMAGE load_image;
    EFI_START_IMAGE start_image;
    EFI_UNLOAD_IMAGE unload_image;
    EFI_FREE_POOL free_pool;
    EFI_LOADED_IMAGE_PROTOCOL *parent_loaded = (EFI_LOADED_IMAGE_PROTOCOL *)0;
    EFI_LOADED_IMAGE_PROTOCOL *child_loaded = (EFI_LOADED_IMAGE_PROTOCOL *)0;
    EFI_DEVICE_PATH_PROTOCOL *base_path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    EFI_DEVICE_PATH_PROTOCOL *child_path = (EFI_DEVICE_PATH_PROTOCOL *)0;
    EFI_DEVICE_PATH_PROTOCOL *remaining;
    EFI_HANDLE resolved = (EFI_HANDLE)0;
    EFI_HANDLE volume_handle = (EFI_HANDLE)0;
    EFI_BLOCK_IO_PROTOCOL *volume_bio = (EFI_BLOCK_IO_PROTOCOL *)0;
    EFI_HANDLE child = (EFI_HANDLE)0;
    usize path_size = 0, exit_size = 0;
    CHAR16 *exit_data = (CHAR16 *)0;
    void *loaded_path_protocol = (void *)0;
    EFI_STATUS status;
    qboot_pe_info child_pe_info;
    int child_pe_result;
    qboot_efi_entry test_entry;

    if (!bs)
        return 0;
    handle_protocol = (EFI_HANDLE_PROTOCOL)bs->Slots[16];
    locate_device_path = (EFI_LOCATE_DEVICE_PATH)bs->Slots[20];
    load_image = (EFI_LOAD_IMAGE)bs->Slots[22];
    start_image = (EFI_START_IMAGE)bs->Slots[23];
    unload_image = (EFI_UNLOAD_IMAGE)bs->Slots[25];
    free_pool = (EFI_FREE_POOL)bs->Slots[6];
    if (!handle_protocol || !locate_device_path || !load_image ||
        !start_image || !unload_image || !free_pool)
        return 0;

    status = handle_protocol(parent_image, &gEfiLoadedImageGuid,
                             (void **)&parent_loaded);
    if (status != EFI_SUCCESS || !parent_loaded ||
        !parent_loaded->DeviceHandle || !parent_loaded->FilePath)
        return 0;
    status = handle_protocol(parent_loaded->DeviceHandle, &gEfiDevicePathGuid,
                             (void **)&base_path);
    if (status != EFI_SUCCESS || !base_path)
        return 0;

    remaining = base_path;
    status = locate_device_path(&gEfiBlockIoGuid, &remaining, &volume_handle);
    if (status != EFI_SUCCESS || !volume_handle ||
        handle_protocol(volume_handle, &gEfiBlockIoGuid,
                        (void **)&volume_bio) != EFI_SUCCESS ||
        !volume_bio || !volume_bio->Media || !volume_bio->Media->LogicalPartition)
        return 0;

    memset(&test_entry, 0, sizeof(test_entry));
    test_entry.BlockIoHandle = volume_handle;
    test_entry.Disk.BlockIo = volume_bio;
    test_entry.IsPartitionHandle = 1;
    status = build_boot_device_path(
        st, &test_entry, L"\\EFI\\BOOT\\QBOOT-TEST-CHILD.EFI",
        &child_path, &path_size);
    if (status != EFI_SUCCESS || !child_path)
        return 0;
    (void)path_size;

    remaining = child_path;
    status = locate_device_path(&gEfiSimpleFileSystemGuid, &remaining, &resolved);
    if (status != EFI_SUCCESS || !resolved || !remaining ||
        remaining->Type != 4u || remaining->SubType != 4u) {
        qemu_debug_u32("QBOOT_TEST_LOCATE_DEVICE_PATH_STATUS=", (u32)status);
        (void)free_pool(child_path);
        return 0;
    }
    qemu_debug_text("QBOOT_TEST_DEVICE_PATH_RESOLVED\\n");

#if defined(__x86_64__)
    child_pe_result = qboot_pe_validate(
        QBOOT_TEST_CHILD_IMAGE,
        (size_t)QBOOT_TEST_CHILD_IMAGE_SIZE,
        QBOOT_PE_MACHINE_X64, &child_pe_info);
#elif defined(__i386__)
    child_pe_result = qboot_pe_validate(
        QBOOT_TEST_CHILD_IMAGE,
        (size_t)QBOOT_TEST_CHILD_IMAGE_SIZE,
        QBOOT_PE_MACHINE_I386, &child_pe_info);
#else
    child_pe_result = QBOOT_PE_E_MACHINE;
#endif
    if (child_pe_result != QBOOT_PE_OK) {
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_STATUS=",
                       (u32)(-child_pe_result));
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_STAGE=",
                       child_pe_info.failure_stage);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_MACHINE=",
                       child_pe_info.machine);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_MAGIC=",
                       child_pe_info.optional_magic);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_SUBSYSTEM=",
                       child_pe_info.subsystem);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_SECTIONS=",
                       child_pe_info.section_count);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_ENTRY=",
                       child_pe_info.entry_rva);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_IMAGE_SIZE=",
                       child_pe_info.image_size);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_HEADER_SIZE=",
                       child_pe_info.header_size);
        qemu_debug_u32("QBOOT_TEST_CHILD_PE_FILE_SIZE=",
                       (u32)QBOOT_TEST_CHILD_IMAGE_SIZE);
        qemu_debug_text("QBOOT_TEST_CHILD_PE_VALIDATION_FAIL\\n");
        (void)free_pool(child_path);
        return 0;
    }
#if defined(__x86_64__)
    if (qboot_pe_validate(
            QBOOT_TEST_CHILD_IMAGE,
            (size_t)QBOOT_TEST_CHILD_IMAGE_SIZE,
            QBOOT_PE_MACHINE_I386, &child_pe_info) != QBOOT_PE_E_MACHINE) {
#elif defined(__i386__)
    if (qboot_pe_validate(
            QBOOT_TEST_CHILD_IMAGE,
            (size_t)QBOOT_TEST_CHILD_IMAGE_SIZE,
            QBOOT_PE_MACHINE_X64, &child_pe_info) != QBOOT_PE_E_MACHINE) {
#else
    if (1) {
#endif
        qemu_debug_text("QBOOT_TEST_CHILD_PE_ARCH_GUARD_FAIL\\n");
        (void)free_pool(child_path);
        return 0;
    }
    qemu_debug_text("QBOOT_TEST_CHILD_PE_VALIDATED\\n");

    status = load_image(0, parent_image, child_path,
                        (void *)QBOOT_TEST_CHILD_IMAGE,
                        (usize)QBOOT_TEST_CHILD_IMAGE_SIZE, &child);
    if (status != EFI_SUCCESS || !child) {
        qemu_debug_u32("QBOOT_TEST_LOAD_IMAGE_STATUS=", (u32)status);
        (void)free_pool(child_path);
        return 0;
    }

    status = handle_protocol(child, &gEfiLoadedImageGuid,
                             (void **)&child_loaded);
    if (status != EFI_SUCCESS || !child_loaded ||
        child_loaded->ParentHandle != parent_image ||
        !child_loaded->DeviceHandle || !child_loaded->FilePath ||
        handle_protocol(child, &gEfiLoadedImageDevicePathGuid,
                        &loaded_path_protocol) != EFI_SUCCESS ||
        !loaded_path_protocol) {
        qemu_debug_text("QBOOT_TEST_LOADED_IMAGE_CONTEXT_FAIL\\n");
        (void)unload_image(child);
        (void)free_pool(child_path);
        return 0;
    }
    qemu_debug_text("QBOOT_TEST_LOADED_IMAGE_CONTEXT_PASS\\n");

    status = start_image(child, &exit_size, &exit_data);
    if (status == EFI_SUCCESS)
        qemu_debug_text("QBOOT_TEST_START_IMAGE_PASS\\n");
    else
        qemu_debug_u32("QBOOT_TEST_START_IMAGE_STATUS=", (u32)status);
    (void)unload_image(child);
    if (exit_data)
        (void)free_pool(exit_data);
    (void)free_pool(child_path);
    return status == EFI_SUCCESS;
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
#if defined(QBOOT_UEFI_QEMU_TEST)
        qemu_debug_text("QBOOT_UEFI_MENU_RENDERED\\n");
#endif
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

    if (!discover_memory_map(system_table)) {
#if defined(QBOOT_UEFI_QEMU_TEST)
        qemu_debug_text("QBOOT_MEMORY_MAP_FAIL\n");
        qemu_debug_exit(0x11);
#else
        print(system_table, L"Continuing without memory-map details; storage discovery remains read-only.\r\n");
#endif
    }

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
            if (!qemu_test_partition_path_builders(system_table)) {
                qemu_debug_text("QBOOT_UEFI_TEST_PARTITION_PATH_FAIL\\n");
                qemu_debug_exit(0x11);
            }
            if (!qemu_test_load_image_device_path(image_handle, system_table)) {
                qemu_debug_text("QBOOT_UEFI_TEST_DEVICE_PATH_FAIL\\n");
                qemu_debug_exit(0x11);
            }
            qemu_debug_text("QBOOT_LOADIMAGE_DEVICEPATH_PASS\\n");
            qemu_debug_text("QBOOT_UEFI_TEST_PASS\\n");
            show_boot_menu(system_table);
            qemu_debug_text("QBOOT_UEFI_MENU_EXITED\\n");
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
