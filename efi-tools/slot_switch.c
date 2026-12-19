#include <stdint.h>
#include <stddef.h>

typedef uint64_t UINTN;
typedef uint64_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef uint16_t CHAR16;
typedef uint8_t BOOLEAN;
typedef uint64_t EFI_LBA;

#define EFI_SUCCESS 0ULL
#define EFI_ERROR_BIT (1ULL << 63)
#define EFI_ERROR(s) (((s) & EFI_ERROR_BIT) != 0)

typedef struct {
    uint32_t Data1;
    uint16_t Data2;
    uint16_t Data3;
    uint8_t  Data4[8];
} EFI_GUID;

typedef struct {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *, BOOLEAN);
    EFI_STATUS (*OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *, CHAR16 *);
};

typedef enum {
    EfiResetCold = 0,
    EfiResetWarm = 1,
    EfiResetShutdown = 2,
    EfiResetPlatformSpecific = 3
} EFI_RESET_TYPE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *GetTime;
    void *SetTime;
    void *GetWakeupTime;
    void *SetWakeupTime;
    void *SetVirtualAddressMap;
    void *ConvertPointer;
    void *GetVariable;
    void *GetNextVariableName;
    void *SetVariable;
    void *GetNextHighMonotonicCount;
    void (*ResetSystem)(EFI_RESET_TYPE, EFI_STATUS, UINTN, void *);
} EFI_RUNTIME_SERVICES;

typedef enum {
    AllHandles = 0,
    ByRegisterNotify = 1,
    ByProtocol = 2
} EFI_LOCATE_SEARCH_TYPE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL;
    void *RestoreTPL;
    void *AllocatePages;
    void *FreePages;
    void *GetMemoryMap;
    EFI_STATUS (*AllocatePool)(uint32_t PoolType, UINTN Size, void **Buffer);
    EFI_STATUS (*FreePool)(void *Buffer);
    void *CreateEvent;
    void *SetTimer;
    void *WaitForEvent;
    void *SignalEvent;
    void *CloseEvent;
    void *CheckEvent;
    void *InstallProtocolInterface;
    void *ReinstallProtocolInterface;
    void *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, void **Interface);
    void *Reserved;
    void *RegisterProtocolNotify;
    void *LocateHandle;
    void *LocateDevicePath;
    void *InstallConfigurationTable;
    void *LoadImage;
    void *StartImage;
    void *Exit;
    void *UnloadImage;
    void *ExitBootServices;
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN Microseconds);
    void *SetWatchdogTimer;
    void *ConnectController;
    void *DisconnectController;
    void *OpenProtocol;
    void *CloseProtocol;
    void *OpenProtocolInformation;
    void *ProtocolsPerHandle;
    EFI_STATUS (*LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE SearchType, EFI_GUID *Protocol,
                                     void *SearchKey, UINTN *NoHandles, EFI_HANDLE **Buffer);
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    void *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
} EFI_SYSTEM_TABLE;

typedef struct {
    uint32_t Revision;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
    void *FilePath;
    void *Reserved;
    uint32_t LoadOptionsSize;
    void *LoadOptions;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct {
    uint32_t MediaId;
    BOOLEAN  RemovableMedia;
    BOOLEAN  MediaPresent;
    BOOLEAN  LogicalPartition;
    BOOLEAN  ReadOnly;
    BOOLEAN  WriteCaching;
    uint32_t BlockSize;
    uint32_t IoAlign;
    EFI_LBA  LastBlock;
} EFI_BLOCK_IO_MEDIA;

typedef struct _EFI_BLOCK_IO_PROTOCOL EFI_BLOCK_IO_PROTOCOL;
struct _EFI_BLOCK_IO_PROTOCOL {
    uint64_t Revision;
    EFI_BLOCK_IO_MEDIA *Media;
    EFI_STATUS (*Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
    EFI_STATUS (*ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, uint32_t MediaId, EFI_LBA Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, uint32_t MediaId, EFI_LBA Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
};

typedef struct __attribute__((packed)) {
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t HeaderCRC32;
    uint32_t Reserved;
    uint64_t MyLBA;
    uint64_t AlternateLBA;
    uint64_t FirstUsableLBA;
    uint64_t LastUsableLBA;
    uint8_t  DiskGUID[16];
    uint64_t PartitionEntryLBA;
    uint32_t NumberOfPartitionEntries;
    uint32_t SizeOfPartitionEntry;
    uint32_t PartitionEntryArrayCRC32;
} GPT_HEADER;

typedef struct __attribute__((packed)) {
    uint8_t  TypeGUID[16];
    uint8_t  UniqueGUID[16];
    uint64_t StartingLBA;
    uint64_t EndingLBA;
    uint64_t Attributes;
    CHAR16   PartitionName[36];
} GPT_ENTRY;

static EFI_GUID gEfiLoadedImageProtocolGuid = {
    0x5B1B31A1, 0x9562, 0x11d2, {0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B}
};
static EFI_GUID gEfiBlockIoProtocolGuid = {
    0x964e5b21, 0x6459, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static EFI_SYSTEM_TABLE *gST;

static void print_str(CHAR16 *s) {
    if (gST && gST->ConOut && gST->ConOut->OutputString) {
        gST->ConOut->OutputString(gST->ConOut, s);
    }
}

static uint32_t calc_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static int wstr_eq(const CHAR16 *a, const CHAR16 *b, size_t max_chars) {
    for (size_t i = 0; i < max_chars; ++i) {
        if (a[i] != b[i]) return 0;
        if (a[i] == 0) return 1;
    }
    return 1;
}

static size_t wstr_len(const CHAR16 *s, size_t max_chars) {
    size_t n = 0;
    while (n < max_chars && s[n] != 0) ++n;
    return n;
}

static int wstr_contains(const CHAR16 *hay, size_t hay_chars, const CHAR16 *needle) {
    size_t nlen = wstr_len(needle, 64);
    if (nlen == 0) return 1;
    for (size_t i = 0; i + nlen <= hay_chars && hay[i] != 0; ++i) {
        int match = 1;
        for (size_t j = 0; j < nlen; ++j) {
            if (hay[i + j] != needle[j]) { match = 0; break; }
        }
        if (match) return 1;
    }
    return 0;
}

static void zero_mem(void *p, size_t n) {
    uint8_t *b = (uint8_t *)p;
    for (size_t i = 0; i < n; ++i) b[i] = 0;
}

static void copy_mem(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; ++i) d[i] = s[i];
}

static int is_empty_guid(const uint8_t g[16]) {
    for (int i = 0; i < 16; ++i) if (g[i] != 0) return 0;
    return 1;
}

static int do_switch_slot_a(void) {
    EFI_BOOT_SERVICES *bs = gST->BootServices;
    UINTN count = 0;
    EFI_HANDLE *handles = NULL;
    if (EFI_ERROR(bs->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &count, &handles))) {
        print_str(L"SlotSwitch: LocateHandleBuffer failed\r\n");
        return 0;
    }

    int switched = 0;
    for (UINTN idx = 0; idx < count && !switched; ++idx) {
        EFI_BLOCK_IO_PROTOCOL *bio = NULL;
        if (EFI_ERROR(bs->HandleProtocol(handles[idx], &gEfiBlockIoProtocolGuid, (void **)&bio)) || !bio || !bio->Media)
            continue;
        if (!bio->Media->MediaPresent || bio->Media->LogicalPartition || bio->Media->ReadOnly)
            continue;
        uint32_t bsz = bio->Media->BlockSize;
        if (bsz != 512 && bsz != 4096)
            continue;

        void *hdr_buf = NULL;
        if (EFI_ERROR(bs->AllocatePool(2, bsz, &hdr_buf))) continue;
        if (EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, 1, bsz, hdr_buf))) {
            bs->FreePool(hdr_buf);
            continue;
        }
        GPT_HEADER *hdr = (GPT_HEADER *)hdr_buf;
        if (hdr->Signature != 0x5452415020494645ULL || hdr->SizeOfPartitionEntry != 128 ||
            hdr->NumberOfPartitionEntries == 0 || hdr->NumberOfPartitionEntries > 256) {
            bs->FreePool(hdr_buf);
            continue;
        }
        uint32_t arr_bytes = hdr->NumberOfPartitionEntries * hdr->SizeOfPartitionEntry;
        uint32_t arr_alloc = (arr_bytes + bsz - 1) & ~(bsz - 1);
        void *arr_buf = NULL;
        if (EFI_ERROR(bs->AllocatePool(2, arr_alloc, &arr_buf))) {
            bs->FreePool(hdr_buf);
            continue;
        }
        if (EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, hdr->PartitionEntryLBA, arr_alloc, arr_buf))) {
            bs->FreePool(arr_buf);
            bs->FreePool(hdr_buf);
            continue;
        }

        int found_boot_a = 0, found_boot_b = 0;
        GPT_ENTRY *ents = (GPT_ENTRY *)arr_buf;
        for (uint32_t i = 0; i < hdr->NumberOfPartitionEntries; ++i) {
            if (is_empty_guid(ents[i].TypeGUID)) continue;
            if (wstr_eq(ents[i].PartitionName, L"boot_a", 36)) found_boot_a = 1;
            if (wstr_eq(ents[i].PartitionName, L"boot_b", 36)) found_boot_b = 1;
        }
        if (found_boot_a && found_boot_b) {
            print_str(L"SlotSwitch: Found LUN 4 GPT (boot_a + boot_b). Updating to Slot A...\r\n");
            for (uint32_t i = 0; i < hdr->NumberOfPartitionEntries; ++i) {
                if (is_empty_guid(ents[i].TypeGUID)) continue;
                size_t nlen = wstr_len(ents[i].PartitionName, 36);
                if (nlen >= 2 && ents[i].PartitionName[nlen - 2] == L'_') {
                    CHAR16 suf = ents[i].PartitionName[nlen - 1];
                    if (suf == L'a') {
                        uint64_t a = ents[i].Attributes;
                        a &= ~(0xFFULL << 48);
                        a |= (0x7FULL << 48); // prio=3, active=1, tries=7, successful=1
                        ents[i].Attributes = a;
                    } else if (suf == L'b') {
                        uint64_t a = ents[i].Attributes;
                        a &= ~(0x07ULL << 48); // clear prio + active
                        a |= (0x02ULL << 48);  // prio=2, active=0
                        ents[i].Attributes = a;
                    }
                }
            }
            uint32_t arr_crc = calc_crc32((const uint8_t *)arr_buf, arr_bytes);
            hdr->PartitionEntryArrayCRC32 = arr_crc;
            hdr->HeaderCRC32 = 0;
            hdr->HeaderCRC32 = calc_crc32((const uint8_t *)hdr_buf, hdr->HeaderSize);

            EFI_STATUS st1 = bio->WriteBlocks(bio, bio->Media->MediaId, hdr->PartitionEntryLBA, arr_alloc, arr_buf);
            EFI_STATUS st2 = bio->WriteBlocks(bio, bio->Media->MediaId, hdr->MyLBA, bsz, hdr_buf);

            // Also update backup GPT header & entry array
            void *bak_buf = NULL;
            if (!EFI_ERROR(bs->AllocatePool(2, bsz, &bak_buf))) {
                if (!EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, hdr->AlternateLBA, bsz, bak_buf))) {
                    GPT_HEADER *bh = (GPT_HEADER *)bak_buf;
                    if (bh->Signature == 0x5452415020494645ULL) {
                        bio->WriteBlocks(bio, bio->Media->MediaId, bh->PartitionEntryLBA, arr_alloc, arr_buf);
                        bh->PartitionEntryArrayCRC32 = arr_crc;
                        bh->HeaderCRC32 = 0;
                        bh->HeaderCRC32 = calc_crc32((const uint8_t *)bak_buf, bh->HeaderSize);
                        bio->WriteBlocks(bio, bio->Media->MediaId, bh->MyLBA, bsz, bak_buf);
                    }
                }
                bs->FreePool(bak_buf);
            }
            if (bio->FlushBlocks) bio->FlushBlocks(bio);
            if (!EFI_ERROR(st1) && !EFI_ERROR(st2)) {
                switched = 1;
            } else {
                print_str(L"SlotSwitch: GPT write error!\r\n");
            }
        }
        bs->FreePool(arr_buf);
        bs->FreePool(hdr_buf);
    }
    bs->FreePool(handles);
    return switched;
}

static int write_misc_bootonce_bootloader(void) {
    EFI_BOOT_SERVICES *bs = gST->BootServices;
    UINTN count = 0;
    EFI_HANDLE *handles = NULL;
    if (EFI_ERROR(bs->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &count, &handles))) {
        return 0;
    }
    int wrote = 0;
    for (UINTN idx = 0; idx < count && !wrote; ++idx) {
        EFI_BLOCK_IO_PROTOCOL *bio = NULL;
        if (EFI_ERROR(bs->HandleProtocol(handles[idx], &gEfiBlockIoProtocolGuid, (void **)&bio)) || !bio || !bio->Media)
            continue;
        if (!bio->Media->MediaPresent || bio->Media->LogicalPartition || bio->Media->ReadOnly)
            continue;
        uint32_t bsz = bio->Media->BlockSize;
        if (bsz != 512 && bsz != 4096) continue;

        void *hdr_buf = NULL;
        if (EFI_ERROR(bs->AllocatePool(2, bsz, &hdr_buf))) continue;
        if (EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, 1, bsz, hdr_buf))) {
            bs->FreePool(hdr_buf);
            continue;
        }
        GPT_HEADER *hdr = (GPT_HEADER *)hdr_buf;
        if (hdr->Signature != 0x5452415020494645ULL || hdr->SizeOfPartitionEntry != 128 ||
            hdr->NumberOfPartitionEntries == 0 || hdr->NumberOfPartitionEntries > 256) {
            bs->FreePool(hdr_buf);
            continue;
        }
        uint32_t arr_bytes = hdr->NumberOfPartitionEntries * hdr->SizeOfPartitionEntry;
        uint32_t arr_alloc = (arr_bytes + bsz - 1) & ~(bsz - 1);
        void *arr_buf = NULL;
        if (EFI_ERROR(bs->AllocatePool(2, arr_alloc, &arr_buf))) {
            bs->FreePool(hdr_buf);
            continue;
        }
        if (!EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, hdr->PartitionEntryLBA, arr_alloc, arr_buf))) {
            GPT_ENTRY *ents = (GPT_ENTRY *)arr_buf;
            for (uint32_t i = 0; i < hdr->NumberOfPartitionEntries; ++i) {
                if (!is_empty_guid(ents[i].TypeGUID) && wstr_eq(ents[i].PartitionName, L"misc", 36)) {
                    void *sec = NULL;
                    if (!EFI_ERROR(bs->AllocatePool(2, bsz, &sec))) {
                        if (!EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, ents[i].StartingLBA, bsz, sec))) {
                            zero_mem(sec, 64);
                            const char cmd[] = "bootonce-bootloader";
                            copy_mem(sec, cmd, sizeof(cmd));
                            if (!EFI_ERROR(bio->WriteBlocks(bio, bio->Media->MediaId, ents[i].StartingLBA, bsz, sec))) {
                                if (bio->FlushBlocks) bio->FlushBlocks(bio);
                                wrote = 1;
                            }
                        }
                        bs->FreePool(sec);
                    }
                    break;
                }
            }
        }
        bs->FreePool(arr_buf);
        bs->FreePool(hdr_buf);
    }
    bs->FreePool(handles);
    return wrote;
}



static void psci_system_reset(void) {
    register uint64_t x0 __asm__("x0") = 0x84000009ULL;
    register uint64_t x1 __asm__("x1") = 0;
    register uint64_t x2 __asm__("x2") = 0;
    register uint64_t x3 __asm__("x3") = 0;
    __asm__ volatile("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) :: "memory", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17");
}

static int set_sdam_bootloader(void) {
    volatile uint32_t *core = (volatile uint32_t *)0x0c400000ULL;
    volatile uint32_t *cnfg = (volatile uint32_t *)0x0c42d000ULL;
    volatile uint32_t *obs  = (volatile uint32_t *)0x0c440000ULL;
    volatile uint32_t *chn  = (volatile uint32_t *)0x0c500000ULL;

    uint32_t ver = core[0];
    uint32_t count = core[1] & 0x7ffU;
    if (ver < 0x70000000U || ver >= 0x80000000U || count == 0 || count > 1024U) return -1;

    int apid = -1;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t map = core[(0x2000U + 4U * i) / 4U];
        if (!map || ((map >> 8) & 0xfffU) != 0x071U) continue;
        uint32_t owner = cnfg[i] & 7U;
        if (apid < 0 || owner == 0U) apid = (int)i;
    }
    if (apid < 0) return -2;

    volatile uint32_t *och = obs + (0x20U * (uint32_t)apid) / 4U;
    volatile uint32_t *wch = chn + (0x1000U * (uint32_t)apid) / 4U;

    /* Read byte 0x48 */
    och[0] = (1U << 27) | (0x48U << 4);
    uint8_t before = 0;
    int ok = 0;
    for (uint32_t n = 0; n < 100000U; ++n) {
        uint32_t st = och[2];
        if (st & 1U) {
            if (st & 0xeU) return -3;
            before = (uint8_t)och[6];
            ok = 1;
            break;
        }
    }
    if (!ok) return -4;

    uint8_t next = (uint8_t)((before & ~0xfeU) | (2U << 1));
    wch[4] = next;
    wch[0] = (0U << 27) | (0x48U << 4);
    ok = 0;
    for (uint32_t n = 0; n < 100000U; ++n) {
        uint32_t st = wch[2];
        if (st & 1U) {
            if (st & 0xeU) return -5;
            ok = 1;
            break;
        }
    }
    if (!ok) return -6;

    /* Readback verify */
    och[0] = (1U << 27) | (0x48U << 4);
    for (uint32_t n = 0; n < 100000U; ++n) {
        uint32_t st = och[2];
        if (st & 1U) {
            if (st & 0xeU) return -7;
            uint8_t after = (uint8_t)och[6];
            return (after == next) ? 0 : -8;
        }
    }
    return -9;
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    gST = SystemTable;
    EFI_BOOT_SERVICES *bs = SystemTable->BootServices;
    EFI_RUNTIME_SERVICES *rt = SystemTable->RuntimeServices;

    int want_fastboot = 0;
    EFI_LOADED_IMAGE_PROTOCOL *loaded = NULL;
    if (!EFI_ERROR(bs->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (void **)&loaded)) &&
        loaded && loaded->LoadOptions && loaded->LoadOptionsSize >= 2) {
        const CHAR16 *opts = (const CHAR16 *)loaded->LoadOptions;
        size_t chars = loaded->LoadOptionsSize / 2;
        if (wstr_contains(opts, chars, L"fastboot")) {
            want_fastboot = 1;
        }
    }

    if (want_fastboot) {
        int sdam_rc = set_sdam_bootloader();
        if (sdam_rc == 0) {
            print_str(L"SlotSwitch: PMIC SDAM bootloader reason set! Rebooting to Fastboot...\r\n");
        } else {
            print_str(L"SlotSwitch: PMIC SDAM write failed, trying misc fallback...\r\n");
            write_misc_bootonce_bootloader();
        }
        bs->Stall(300000);
        psci_system_reset();
        rt->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, NULL);
        return EFI_SUCCESS;
    }

    /* Safety: direct LUN 4 GPT Attributes flipping without Qualcomm INACTIVE_SLOT_GUID
     * swapping breaks TypeGUID parity across LUN 0/4. Route safely to Fastboot instead. */
    (void)do_switch_slot_a;
    print_str(L"SlotSwitch: Direct slot-a switch disabled for GPT safety. Rebooting to Fastboot...\r\n");
    if (set_sdam_bootloader() != 0) {
        write_misc_bootonce_bootloader();
    }
    bs->Stall(500000);
    psci_system_reset();
    rt->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, NULL);
    return EFI_SUCCESS;

    print_str(L"SlotSwitch: LUN 4 (boot_a/boot_b) not visible in UEFI. Returning to menu in 5s...\r\n");
    bs->Stall(5000000);
    return EFI_SUCCESS;
}
