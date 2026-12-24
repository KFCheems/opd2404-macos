#include <stdint.h>
#include <stddef.h>

typedef uint64_t UINTN;
typedef uint64_t EFI_STATUS;
typedef void *EFI_HANDLE;
typedef void *EFI_EVENT;
typedef uint16_t CHAR16;
typedef uint8_t BOOLEAN;
typedef uint64_t EFI_TPL;

#define EFI_SUCCESS   0ULL
#define EFI_ERROR_BIT (1ULL << 63)
#define EFI_NOT_READY (EFI_ERROR_BIT | 6ULL)
#define EFI_ERROR(s)  (((s) & EFI_ERROR_BIT) != 0)

#define EVT_TIMER                     0x80000000U
#define EVT_NOTIFY_WAIT               0x00000100U
#define EVT_NOTIFY_SIGNAL             0x00000200U
#define EVT_SIGNAL_EXIT_BOOT_SERVICES 0x00000201U

#define TPL_CALLBACK 8ULL
#define TPL_NOTIFY   16ULL

typedef enum {
    TimerCancel = 0,
    TimerPeriodic = 1,
    TimerRelative = 2
} EFI_TIMER_DELAY;

typedef enum {
    EFI_NATIVE_INTERFACE = 0
} EFI_INTERFACE_TYPE;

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

typedef struct {
    uint16_t ScanCode;
    CHAR16   UnicodeChar;
} EFI_INPUT_KEY;

typedef struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
struct _EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (*Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, BOOLEAN ExtendedVerification);
    EFI_STATUS (*ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key);
    EFI_EVENT  WaitForKey;
};

typedef void (*EFI_EVENT_NOTIFY)(EFI_EVENT Event, void *Context);

typedef struct {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL;
    void *RestoreTPL;
    void *AllocatePages;
    void *FreePages;
    void *GetMemoryMap;
    EFI_STATUS (*AllocatePool)(uint32_t PoolType, UINTN Size, void **Buffer);
    EFI_STATUS (*FreePool)(void *Buffer);
    EFI_STATUS (*CreateEvent)(uint32_t Type, EFI_TPL NotifyTpl, EFI_EVENT_NOTIFY NotifyFunction,
                              void *NotifyContext, EFI_EVENT *Event);
    EFI_STATUS (*SetTimer)(EFI_EVENT Event, EFI_TIMER_DELAY Type, uint64_t TriggerTime);
    void *WaitForEvent;
    EFI_STATUS (*SignalEvent)(EFI_EVENT Event);
    EFI_STATUS (*CloseEvent)(EFI_EVENT Event);
    EFI_STATUS (*CheckEvent)(EFI_EVENT Event);
    EFI_STATUS (*InstallProtocolInterface)(EFI_HANDLE *Handle, EFI_GUID *Protocol,
                                           EFI_INTERFACE_TYPE InterfaceType, void *Interface);
    void *ReinstallProtocolInterface;
    void *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocol, void **Interface);
    void *Reserved;
    void *RegisterProtocolNotify;
    void *LocateHandle;
    void *LocateDevicePath;
    void *InstallConfigurationTable;
    EFI_STATUS (*LoadImage)(BOOLEAN BootPolicy, EFI_HANDLE ParentImageHandle, void *DevicePath,
                            void *SourceBuffer, UINTN SourceSize, EFI_HANDLE *ImageHandle);
    EFI_STATUS (*StartImage)(EFI_HANDLE ImageHandle, UINTN *ExitDataSize, CHAR16 **ExitData);
    void *Exit;
    void *UnloadImage;
    void *ExitBootServices;
} EFI_BOOT_SERVICES;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor;
    uint32_t FirmwareRevision;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    void *ConOut;
    EFI_HANDLE StandardErrorHandle;
    void *StdErr;
    void *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
} EFI_SYSTEM_TABLE;

static EFI_GUID gEfiSimpleTextInProtocolGuid = {
    0x387477c1, 0x69c7, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static EFI_GUID gEfiDevicePathProtocolGuid = {
    0x09576e91, 0x6d3f, 0x11d2, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

/* Minimal End-of-Device-Path node so UniXNU CountInputDevices() sees a physical input */
static uint8_t g_end_devpath[4] = {0x7F, 0xFF, 0x04, 0x00};

/* SPMI PMIC Arbiter v7 constants (matches PadPowerButton.cpp & BootResetCore.h) */
#define SPMI_CORE_BASE   0x0c400000ULL
#define SPMI_CNFG_BASE   0x0c42d000ULL
#define SPMI_OBS_BASE    0x0c440000ULL
#define BR_VERSION_V7    0x70000000U
#define BR_VERSION_V8    0x80000000U
#define BR_FEATURES      0x04U
#define BR_APIDS_MASK    0x7ffU
#define BR_APID_MAP      0x2000U
#define BR_CNFG_OWNER    0x00U
#define BR_OBS_APID_STR  0x20U
#define BR_CMD           0x00U
#define BR_STATUS        0x08U
#define BR_RDATA0        0x18U
#define BR_OP_EXT_READL  1U
#define BR_STATUS_DONE   1U
#define BR_STATUS_ERRORS 0xeU
#define BR_POLLS         50000U

#define PPID_PON         0x013U /* Power = bit 7 (active high), VolUp = bit 6 (active high) */
#define PPID_VOL_DOWN    0x18dU /* VolDown = bit 0 (active low) */

#define SCAN_UP          0x0001U
#define SCAN_DOWN        0x0002U
#define CHAR_CR          0x000DU

static EFI_BOOT_SERVICES *g_bs = NULL;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL *g_orig_conin = NULL;
static EFI_SIMPLE_TEXT_INPUT_PROTOCOL g_conin;
static EFI_EVENT g_poll_timer = NULL;
static EFI_EVENT g_exit_bs_evt = NULL;

static int g_pon_apid = -1;
static int g_vd_apid = -1;
static int g_active = 0;

/* Debounce state */
static int g_prev_pwr = -1, g_prev_up = -1, g_prev_dn = -1;
static int g_arm_pwr = 0, g_arm_up = 0, g_arm_dn = 0;

/* 16-entry key ring buffer */
#define KEY_BUF_SZ 16U
static EFI_INPUT_KEY g_keys[KEY_BUF_SZ];
static volatile uint32_t g_head = 0;
static volatile uint32_t g_tail = 0;

static void queue_key(uint16_t scan, CHAR16 ch) {
    uint32_t next = (g_head + 1U) & (KEY_BUF_SZ - 1U);
    if (next == g_tail) return;
    g_keys[g_head].ScanCode = scan;
    g_keys[g_head].UnicodeChar = ch;
    g_head = next;
    if (g_conin.WaitForKey != NULL) {
        g_bs->SignalEvent(g_conin.WaitForKey);
    }
}

static int find_apid(volatile uint32_t *core, volatile uint32_t *cnfg, uint32_t count, uint32_t ppid) {
    int fallback = -1;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t map = core[(BR_APID_MAP + 4U * i) / 4U];
        if (!map || ((map >> 8) & 0xfffU) != ppid) continue;
        if (fallback < 0) fallback = (int)i;
        int irq_owner = (map & (1U << 24)) != 0;
        uint32_t owner = cnfg[(BR_CNFG_OWNER + 4U * i) / 4U] & 7U;
        if (irq_owner && owner == 0U) return (int)i;
    }
    return fallback;
}

static int spmi_read8(int apid, uint8_t reg, uint8_t *out) {
    if (apid < 0) return -1;
    volatile uint32_t *obs = (volatile uint32_t *)SPMI_OBS_BASE;
    volatile uint32_t *ch = obs + (BR_OBS_APID_STR * (uint32_t)apid) / 4U;
    ch[BR_CMD / 4U] = (BR_OP_EXT_READL << 27) | ((uint32_t)reg << 4);
    for (uint32_t n = 0; n < BR_POLLS; ++n) {
        uint32_t st = ch[BR_STATUS / 4U];
        if (st & BR_STATUS_DONE) {
            if (st & BR_STATUS_ERRORS) return -2;
            *out = (uint8_t)ch[BR_RDATA0 / 4U];
            return 0;
        }
    }
    return -3;
}

static void poll_timer_cb(EFI_EVENT Event, void *Context) {
    (void)Event;
    (void)Context;
    if (!g_active) return;

    uint8_t pon = 0;
    if (spmi_read8(g_pon_apid, 0x10, &pon) == 0) {
        int pwr = (pon >> 7) & 1;
        int up  = (pon >> 6) & 1;

        if (g_prev_pwr == pwr) {
            if (!pwr) g_arm_pwr = 1;
            else if (g_arm_pwr) { g_arm_pwr = 0; queue_key(0, CHAR_CR); }
        }
        g_prev_pwr = pwr;

        if (g_prev_up == up) {
            if (!up) g_arm_up = 1;
            else if (g_arm_up) { g_arm_up = 0; queue_key(SCAN_UP, 0); }
        }
        g_prev_up = up;
    }

    if (g_vd_apid >= 0) {
        uint8_t vd = 0xff;
        if (spmi_read8(g_vd_apid, 0x10, &vd) == 0) {
            int dn = (vd & 1U) == 0 ? 1 : 0; /* active low */
            if (g_prev_dn == dn) {
                if (!dn) g_arm_dn = 1;
                else if (g_arm_dn) { g_arm_dn = 0; queue_key(SCAN_DOWN, 0); }
            }
            g_prev_dn = dn;
        }
    }
}

static void wait_for_key_cb(EFI_EVENT Event, void *Context) {
    (void)Context;
    if (g_head != g_tail) {
        g_bs->SignalEvent(Event);
        return;
    }
    if (g_orig_conin != NULL && g_orig_conin->WaitForKey != NULL) {
        if (g_bs->CheckEvent(g_orig_conin->WaitForKey) == EFI_SUCCESS) {
            g_bs->SignalEvent(Event);
        }
    }
}

static EFI_STATUS conin_reset(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, BOOLEAN ExtendedVerification) {
    (void)This;
    g_tail = g_head;
    if (g_orig_conin != NULL && g_orig_conin->Reset != NULL) {
        return g_orig_conin->Reset(g_orig_conin, ExtendedVerification);
    }
    return EFI_SUCCESS;
}

static EFI_STATUS conin_read_key(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This, EFI_INPUT_KEY *Key) {
    (void)This;
    if (g_head != g_tail) {
        *Key = g_keys[g_tail];
        g_tail = (g_tail + 1U) & (KEY_BUF_SZ - 1U);
        return EFI_SUCCESS;
    }
    if (g_orig_conin != NULL && g_orig_conin->ReadKeyStroke != NULL) {
        return g_orig_conin->ReadKeyStroke(g_orig_conin, Key);
    }
    return EFI_NOT_READY;
}

static void exit_bs_cb(EFI_EVENT Event, void *Context) {
    (void)Event;
    (void)Context;
    g_active = 0;
    if (g_poll_timer != NULL) {
        g_bs->SetTimer(g_poll_timer, TimerCancel, 0);
    }
}


typedef struct {
    uint32_t Revision;
    uint32_t _pad;
    EFI_HANDLE ParentHandle;
    EFI_SYSTEM_TABLE *SystemTable;
    EFI_HANDLE DeviceHandle;
} EFI_LOADED_IMAGE_PROTOCOL;

typedef struct _EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;
struct _EFI_FILE_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (*Open)(EFI_FILE_PROTOCOL *This, EFI_FILE_PROTOCOL **NewHandle,
                       CHAR16 *FileName, uint64_t OpenMode, uint64_t Attributes);
    EFI_STATUS (*Close)(EFI_FILE_PROTOCOL *This);
    EFI_STATUS (*Delete)(EFI_FILE_PROTOCOL *This);
    EFI_STATUS (*Read)(EFI_FILE_PROTOCOL *This, UINTN *BufferSize, void *Buffer);
};

typedef struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;
struct _EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    uint64_t Revision;
    EFI_STATUS (*OpenVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This, EFI_FILE_PROTOCOL **Root);
};

typedef struct {
    uint32_t MediaId;
    BOOLEAN  RemovableMedia;
    BOOLEAN  MediaPresent;
    BOOLEAN  LogicalPartition;
    BOOLEAN  ReadOnly;
    BOOLEAN  WriteCaching;
    uint32_t BlockSize;
    uint32_t IoAlign;
    uint64_t LastBlock;
} EFI_BLOCK_IO_MEDIA;

typedef struct _EFI_BLOCK_IO_PROTOCOL EFI_BLOCK_IO_PROTOCOL;
struct _EFI_BLOCK_IO_PROTOCOL {
    uint64_t Revision;
    EFI_BLOCK_IO_MEDIA *Media;
    EFI_STATUS (*Reset)(EFI_BLOCK_IO_PROTOCOL *, BOOLEAN);
    EFI_STATUS (*ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *, uint32_t MediaId, uint64_t Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *, uint32_t MediaId, uint64_t Lba, UINTN BufferSize, void *Buffer);
    EFI_STATUS (*FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *);
};

static EFI_GUID gLoadedImageGuid = {
    0x5b1b31a1U, 0x9562U, 0x11d2U, {0x8e, 0x3f, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static EFI_GUID gSimpleFsGuid = {
    0x964e5b22U, 0x6459U, 0x11d2U, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};
static EFI_GUID gBlockIoGuid = {
    0x964e5b21U, 0x6459U, 0x11d2U, {0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b}
};

static uint32_t oneshot_crc32(const uint8_t *data, UINTN len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (UINTN i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int check_oneshot_mailbox(EFI_HANDLE dev_handle, EFI_BOOT_SERVICES *bs) {
    EFI_BLOCK_IO_PROTOCOL *bio = NULL;
    if (EFI_ERROR(bs->HandleProtocol(dev_handle, &gBlockIoGuid, (void **)&bio)) ||
        !bio || !bio->Media || !bio->Media->MediaPresent || bio->Media->ReadOnly ||
        bio->Media->BlockSize != 4096U || bio->Media->LastBlock < 256ULL) {
        return 0;
    }
    uint8_t *sec = NULL;
    if (EFI_ERROR(bs->AllocatePool(2U, 4096ULL, (void **)&sec)) || !sec) {
        return 0;
    }
    /* Sector 206 of the 256-sector reserved tail = LastBlock - 49 */
    uint64_t lba = bio->Media->LastBlock - 49ULL;
    int matched = 0;
    if (!EFI_ERROR(bio->ReadBlocks(bio, bio->Media->MediaId, lba, 4096ULL, sec))) {
        static const char kMagic[32] = "OPD2404_BOOT_ANDROID_ONCE_V1";
        int eq = 1;
        for (int i = 0; i < 32; ++i) {
            if ((char)sec[i] != kMagic[i]) { eq = 0; break; }
        }
        uint32_t ver = rd_le32(sec + 32);
        uint32_t act = rd_le32(sec + 36);
        uint32_t crc = rd_le32(sec + 40);
        if (eq && ver == 1U && act == 1U && crc == oneshot_crc32(sec, 40ULL)) {
            /* Strictly one-shot: wipe and flush BEFORE launching SlotSwitch */
            for (UINTN i = 0; i < 4096ULL; ++i) sec[i] = 0;
            bio->WriteBlocks(bio, bio->Media->MediaId, lba, 4096ULL, sec);
            if (bio->FlushBlocks) bio->FlushBlocks(bio);
            matched = 1;
        }
    }
    bs->FreePool(sec);
    return matched;
}

static void check_oneshot_android(EFI_HANDLE ImageHandle, EFI_BOOT_SERVICES *bs) {
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    if (EFI_ERROR(bs->HandleProtocol(ImageHandle, &gLoadedImageGuid, (void **)&li)) || !li || !li->DeviceHandle) {
        return;
    }
    int triggered = check_oneshot_mailbox(li->DeviceHandle, bs);

    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = NULL;
    if (EFI_ERROR(bs->HandleProtocol(li->DeviceHandle, &gSimpleFsGuid, (void **)&sfs)) || !sfs) {
        return;
    }
    EFI_FILE_PROTOCOL *root = NULL;
    if (EFI_ERROR(sfs->OpenVolume(sfs, &root)) || !root) {
        return;
    }
    if (!triggered) {
        EFI_FILE_PROTOCOL *flag = NULL;
        /* Open read|write (3) so Delete() succeeds; returns EFI_NOT_FOUND on normal boots */
        if (!EFI_ERROR(root->Open(root, &flag, (CHAR16 *)L"\\EFI\\UniXNU\\oneshot_android", 3ULL, 0ULL)) && flag) {
            /* Delete flag immediately so it is strictly one-shot */
            flag->Delete(flag);
            triggered = 1;
        }
    }
    if (!triggered) {
        root->Close(root);
        return;
    }

    EFI_FILE_PROTOCOL *sw = NULL;
    if (!EFI_ERROR(root->Open(root, &sw, (CHAR16 *)L"\\EFI\\UniXNU\\Tools\\SlotSwitch.efi", 1ULL, 0ULL)) && sw) {
        void *buf = NULL;
        UINTN sz = 65536ULL;
        if (!EFI_ERROR(bs->AllocatePool(2U /* EfiLoaderData */, sz, &buf)) && buf) {
            if (!EFI_ERROR(sw->Read(sw, &sz, buf)) && sz > 0) {
                EFI_HANDLE child = NULL;
                if (!EFI_ERROR(bs->LoadImage(0, ImageHandle, NULL, buf, sz, &child)) && child) {
                    bs->StartImage(child, NULL, NULL);
                }
            }
            bs->FreePool(buf);
        }
        sw->Close(sw);
    }
    root->Close(root);
}

EFI_STATUS efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    g_bs = SystemTable->BootServices;
    check_oneshot_android(ImageHandle, g_bs);
    g_orig_conin = SystemTable->ConIn;

    volatile uint32_t *core = (volatile uint32_t *)SPMI_CORE_BASE;
    volatile uint32_t *cnfg = (volatile uint32_t *)SPMI_CNFG_BASE;
    uint32_t ver = core[0];
    uint32_t count = core[BR_FEATURES / 4U] & BR_APIDS_MASK;
    if (ver < BR_VERSION_V7 || ver >= BR_VERSION_V8 || count == 0 || count > 1024U) {
        return EFI_SUCCESS; /* non-fatal: don't block boot */
    }

    g_pon_apid = find_apid(core, cnfg, count, PPID_PON);
    g_vd_apid  = find_apid(core, cnfg, count, PPID_VOL_DOWN);
    if (g_pon_apid < 0 && g_vd_apid < 0) {
        return EFI_SUCCESS;
    }

    g_conin.Reset = conin_reset;
    g_conin.ReadKeyStroke = conin_read_key;
    g_conin.WaitForKey = NULL;

    EFI_STATUS st = g_bs->CreateEvent(EVT_NOTIFY_WAIT, TPL_NOTIFY, wait_for_key_cb, NULL, &g_conin.WaitForKey);
    if (EFI_ERROR(st)) return EFI_SUCCESS;

    st = g_bs->CreateEvent(EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, poll_timer_cb, NULL, &g_poll_timer);
    if (EFI_ERROR(st)) {
        g_bs->CloseEvent(g_conin.WaitForKey);
        return EFI_SUCCESS;
    }

    g_bs->CreateEvent(EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK, exit_bs_cb, NULL, &g_exit_bs_evt);

    /* Hook gST->ConIn so UniXNU Menu receives Volume Up / Volume Down / Power */
    SystemTable->ConIn = &g_conin;

    /* Also register a handle with DevicePath + SimpleTextIn so CountInputDevices() >= 1 */
    EFI_HANDLE btn_handle = NULL;
    g_bs->InstallProtocolInterface(&btn_handle, &gEfiDevicePathProtocolGuid, EFI_NATIVE_INTERFACE, g_end_devpath);
    g_bs->InstallProtocolInterface(&btn_handle, &gEfiSimpleTextInProtocolGuid, EFI_NATIVE_INTERFACE, &g_conin);

    g_active = 1;
    g_bs->SetTimer(g_poll_timer, TimerPeriodic, 250000ULL); /* 25 ms */

    return EFI_SUCCESS;
}
