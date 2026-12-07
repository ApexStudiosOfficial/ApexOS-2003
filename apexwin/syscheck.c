/*
 * syscheck.c - System Information, like Windows 7's (msinfo32): the categories in a tree on the
 * left, what's in the chosen one in a table on the right, and Find along the bottom.
 *
 *   System Summary          the system: name, version, maker and model (from the firmware's
 *                           SMBIOS tables), processor, BIOS, memory, uptime ...
 *   Hardware Resources      I/O ports, IRQs (with how many interrupts each has had), memory
 *                           ranges, and every PCI device
 *   Components              display, sound, keyboard and mouse, drives and disks, the network
 *                           adapter, USB controllers
 *   Software Environment    the drivers started at boot and how each went, running tasks, the
 *                           modules the boot manager loaded, environment variables
 *
 * Everything is read live: the table refreshes every two seconds while it's showing.
 */
#include "shell.h"

SHWINDOW SysCheckWindow;

/* ------------------------------------------------------------ the categories */
enum {
    N_SUMMARY, N_HW, N_IO, N_IRQ, N_MEM, N_PCI, N_COMP, N_DISPLAY, N_SOUND, N_INPUT, N_KEYBOARD, N_POINTING,
    N_STORAGE, N_DRIVES, N_DISKS, N_NETWORK, N_ADAPTER, N_USB, N_SOFT, N_DRIVERS, N_TASKS, N_MODULES, N_ENV, N_COUNT
};
static const struct { PCSTR Title; UCHAR Level; } Nodes[N_COUNT] = {
    { "System Summary", 0 }, { "Hardware Resources", 1 }, { "I/O", 2 }, { "IRQs", 2 }, { "Memory", 2 }, { "PCI Devices", 2 },
    { "Components", 1 }, { "Display", 2 }, { "Sound Device", 2 }, { "Input", 2 }, { "Keyboard", 3 }, { "Pointing Device", 3 },
    { "Storage", 2 }, { "Drives", 3 }, { "Disks", 3 }, { "Network", 2 }, { "Adapter", 3 }, { "USB", 2 },
    { "Software Environment", 1 }, { "System Drivers", 2 }, { "Running Tasks", 2 }, { "Loaded Modules", 2 }, { "Environment Variables", 2 },
};
static BOOLEAN Expanded[N_COUNT] = { [N_SUMMARY] = TRUE };
static int Sel = N_SUMMARY;

static BOOLEAN HasChildren(int n) { return n + 1 < N_COUNT && Nodes[n + 1].Level > Nodes[n].Level; }
static BOOLEAN Visible(int n)
{
    /* every ancestor expanded */
    int lvl = Nodes[n].Level;
    for (int k = n - 1; k >= 0 && lvl > 0; k--)
        if (Nodes[k].Level < lvl) { if (!Expanded[k]) return FALSE; lvl = Nodes[k].Level; }
    return TRUE;
}

/* ------------------------------------------------------------ the table */
#define MAX_ROWS 200
#define MAX_COLS 5
typedef struct { CHAR C[MAX_COLS][104]; } ROW;
static ROW Rows[MAX_ROWS];
static int RowCount, ColCount;
static PCSTR Heads[MAX_COLS];
static UCHAR Widths[MAX_COLS];          /* percent */
static int RowSel = -1;
static LONG ScrollY;

static VOID Columns(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    ColCount = n;
    for (int i = 0; i < n; i++) { Heads[i] = va_arg(ap, PCSTR); Widths[i] = (UCHAR)va_arg(ap, int); }
    va_end(ap);
}

static ROW *Add(VOID)
{
    if (RowCount >= MAX_ROWS) return &Rows[MAX_ROWS - 1];
    memset(&Rows[RowCount], 0, sizeof(ROW));
    return &Rows[RowCount++];
}

static VOID Item(PCSTR Name, PCSTR Fmt, ...)
{
    ROW *r = Add();
    strncpy(r->C[0], Name, sizeof(r->C[0]) - 1);
    va_list ap;
    va_start(ap, Fmt);
    _vsnprintf(r->C[1], sizeof(r->C[1]), Fmt, ap);
    va_end(ap);
}

static VOID Cells(int n, ...)
{
    ROW *r = Add();
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n && i < MAX_COLS; i++) { PCSTR t = va_arg(ap, PCSTR); strncpy(r->C[i], t ? t : "", sizeof(r->C[i]) - 1); }
    va_end(ap);
}

/* ------------------------------------------------------------ SMBIOS: maker, model, BIOS */
static CHAR BiosVendor[64], BiosVersion[64], BiosDate[24], SysMaker[64], SysModel[64], BoardMaker[64], BoardModel[64];
static UCHAR SmbiosMajor, SmbiosMinor;
static BOOLEAN SmbiosRead;

static VOID SmString(PUCHAR Struct, PUCHAR End, UCHAR Index, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    if (!Index) return;
    PUCHAR p = Struct + Struct[1];
    for (UCHAR i = 1; p < End && *p; i++) {
        PUCHAR q = p;
        while (q < End && *q) q++;
        if (i == Index) {
            ULONG n = (ULONG)MIN((ULONG)(q - p), Size - 1);
            memcpy(Out, p, n);
            Out[n] = 0;
            while (n && Out[n - 1] == ' ') Out[--n] = 0;
            return;
        }
        p = q + 1;
    }
}

static VOID ReadSmbios(VOID)
{
    if (SmbiosRead) return;
    SmbiosRead = TRUE;
    PUCHAR low = MmMapIoSpace(0xF0000, 0x10000, MmCached);
    if (!low) return;
    ULONGLONG table = 0;
    ULONG len = 0;
    for (ULONG o = 0; o + 32 <= 0x10000; o += 16) {
        if (!memcmp(low + o, "_SM3_", 5)) { SmbiosMajor = low[o + 7]; SmbiosMinor = low[o + 8]; len = *(PULONG)(low + o + 0x0C); table = *(PULONGLONG)(low + o + 0x10); break; }
        if (!memcmp(low + o, "_SM_", 4) && !memcmp(low + o + 0x10, "_DMI_", 5)) {
            SmbiosMajor = low[o + 6]; SmbiosMinor = low[o + 7]; len = *(PUSHORT)(low + o + 0x16); table = *(PULONG)(low + o + 0x18); break;
        }
    }
    MmUnmapIoSpace(low, 0x10000);
    if (!table || !len || len > 0x10000) return;
    PUCHAR t = MmMapIoSpace(table, len, MmCached);
    if (!t) return;
    PUCHAR p = t, end = t + len;
    while (p + 4 <= end && p[0] != 127) {
        UCHAR type = p[0], slen = p[1];
        if (slen < 4 || p + slen > end) break;
        PUCHAR next = p + slen;                      /* past the strings: two zero bytes */
        while (next + 1 < end && (next[0] || next[1])) next++;
        next += 2;
        if (type == 0 && slen >= 9) {
            SmString(p, next, p[4], BiosVendor, sizeof(BiosVendor));
            SmString(p, next, p[5], BiosVersion, sizeof(BiosVersion));
            SmString(p, next, p[8], BiosDate, sizeof(BiosDate));
        } else if (type == 1 && slen >= 6) {
            SmString(p, next, p[4], SysMaker, sizeof(SysMaker));
            SmString(p, next, p[5], SysModel, sizeof(SysModel));
        } else if (type == 2 && slen >= 6) {
            SmString(p, next, p[4], BoardMaker, sizeof(BoardMaker));
            SmString(p, next, p[5], BoardModel, sizeof(BoardModel));
        }
        p = next;
    }
    MmUnmapIoSpace(t, len);
}

static PCSTR OrNA(PCSTR s) { return s && s[0] ? s : "Not Available"; }

/* ------------------------------------------------------------ helpers */
static VOID Size(PCHAR Out, ULONG N, ULONGLONG Bytes) { ShFormatSize(Out, N, Bytes); }

static PCSTR PciName(const PCI_DEVICE_INFO *d)
{
    static CHAR b[96];
    PCSTR cls = HalPciClassName(d->ClassCode, d->SubClass);
    PCSTR v = d->VendorId == 0x8086 ? "Intel" : d->VendorId == 0x1022 ? "AMD" : d->VendorId == 0x1002 ? "AMD/ATI" : d->VendorId == 0x10DE ? "NVIDIA"
            : d->VendorId == 0x80EE ? "VirtualBox" : d->VendorId == 0x15AD ? "VMware" : d->VendorId == 0x1234 ? "QEMU" : d->VendorId == 0x1AF4 ? "Red Hat (virtio)"
            : d->VendorId == 0x10EC ? "Realtek" : d->VendorId == 0x14E4 ? "Broadcom" : d->VendorId == 0x168C ? "Qualcomm Atheros" : NULL;
    if (v) _snprintf(b, sizeof(b), "%s %s", v, cls ? cls : "device");
    else _snprintf(b, sizeof(b), "%s", cls ? cls : "PCI device");
    return b;
}

static PCI_DEVICE_INFO Pci[64];
static ULONG PciCount;

static VOID QueryDrive(WCHAR L, ROW *r)
{
    WCHAR root[] = L"X:\\";
    root[0] = L;
    HANDLE h;
    CHAR t[32];
    _snprintf(r->C[0], sizeof(r->C[0]), "%c:", (CHAR)L);
    if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) { strcpy(r->C[1], "No media"); return; }
    FILE_FS_SIZE_INFORMATION si;
    FILE_FS_VOLUME_INFORMATION vi;
    FILE_FS_ATTRIBUTE_INFORMATION ai;
    ULONG kind = IoQueryDriveKind(L);
    strcpy(r->C[1], kind == DRIVE_KIND_CDROM ? "CD-ROM Disc" : kind == DRIVE_KIND_FLOPPY ? "Floppy Disk" : kind == DRIVE_KIND_REMOVABLE ? "Removable Disk"
                    : kind == DRIVE_KIND_SHARED ? "Shared Folder" : "Local Fixed Disk");
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &ai, sizeof(ai), FileFsAttributeInformation)))
        ShUtf16ToUtf8(r->C[2], sizeof(r->C[2]), ai.FileSystemName, ai.FileSystemNameLength / 2);
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation))) {
        ULONGLONG cl = (ULONGLONG)si.SectorsPerAllocationUnit * si.BytesPerSector;
        Size(t, sizeof(t), si.TotalAllocationUnits.QuadPart * cl); strcpy(r->C[3], t);
        Size(t, sizeof(t), si.AvailableAllocationUnits.QuadPart * cl); strcpy(r->C[4], t);
    }
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &vi, sizeof(vi), FileFsVolumeInformation)) && vi.VolumeLabelLength) {
        CHAR lab[40];
        ShUtf16ToUtf8(lab, sizeof(lab), vi.VolumeLabel, vi.VolumeLabelLength / 2);
        _snprintf(r->C[0], sizeof(r->C[0]), "%c: (%s)", (CHAR)L, lab);
    }
    ZwClose(h);
}

static PCSTR Ip(ULONG a)
{
    static CHAR b[4][20];
    static int k;
    k = (k + 1) & 3;
    _snprintf(b[k], sizeof(b[k]), "%u.%u.%u.%u", a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF, a >> 24);
    return b[k];
}

/* ------------------------------------------------------------ filling each category */
static VOID Fill(int n)
{
    RowCount = 0;
    CHAR a[96], b[96], c[96], d[32];
    PciCount = HalPciEnumerate(Pci, ARRAYSIZE(Pci));
    switch (n) {
    case N_SUMMARY: case N_HW: case N_COMP: case N_SOFT: {
        if (n != N_SUMMARY) {
            Columns(2, "Item", 40, "Value", 60);
            Item("Category", "%s", Nodes[n].Title);
            Item("", "Choose one of the categories under it to see what's in it.");
            break;
        }
        ReadSmbios();
        Columns(2, "Item", 36, "Value", 64);
        Item("OS Name", "%s", ShEditionName());
        Item("Version", "%u.%u.%u Build %u", APEX_VERSION_MAJOR, APEX_VERSION_MINOR, NtBuildNumber, NtBuildNumber);
        Item("Other OS Description", "Not Available");
        Item("OS Manufacturer", "ApexSoft");
        Item("System Name", "%s", ShComputerName[0] ? ShComputerName : "APEXOS-PC");
        Item("Workgroup", "%s", ShWorkgroup);
        if (ShOwnerName[0]) Item("Registered Owner", "%s", ShOwnerName);
        if (ShOrgName[0]) Item("Registered Organization", "%s", ShOrgName);
        Item("System Manufacturer", "%s", OrNA(SysMaker));
        Item("System Model", "%s", OrNA(SysModel));
        Item("System Type", "%s", APEX_BITS == 64 ? "x64-based PC" : "X86-based PC");
        Item("Processor", "%s, %u Logical Processor(s), %u working", KeProcessorInfo.BrandString, KeProcessorInfo.ProcessorCount, KeProcessorInfo.ProcessorsOnline);
        Item("Processor power", "%s", HalCpuPowerDescribe());
        if (BiosVendor[0]) Item("BIOS Version/Date", "%s %s, %s", BiosVendor, BiosVersion, OrNA(BiosDate));
        else Item("BIOS Version/Date", "Not Available");
        if (SmbiosMajor) Item("SMBIOS Version", "%u.%u", SmbiosMajor, SmbiosMinor);
        if (BoardMaker[0]) Item("BaseBoard Manufacturer", "%s", BoardMaker);
        if (BoardModel[0]) Item("BaseBoard Product", "%s", BoardModel);
        Item("BIOS Mode", "Legacy");
        Item("Boot Device", "%s", KeHasBootOption("/BOOTMEDIA=HDD") ? "\\Device\\HarddiskVolume1 (C:)" : "\\Device\\CdRom0 (the ApexOS 2003 disc)");
        Item("Boot Mode", "%s", KeHasBootOption("/SAFEMODE") ? "Safe Mode" : "Normal");
        Item("Locale", "United States");
        Item("User Name", "%s\\%s", ShComputerName[0] ? ShComputerName : "APEXOS-PC", ShUserName[0] ? ShUserName : "ApexOS 2003");
        Item("Installed Physical Memory (RAM)", "%u MB", MmStatistics.InstalledMegabytes);
        Item("Total Physical Memory", "%u MB", MmStatistics.InstalledMegabytes);
        Item("Available Physical Memory", "%u MB", MmStatistics.FreePages / 256);
        POOL_STATISTICS ps;
        ExQueryPoolStatistics(&ps);
        Size(d, sizeof(d), ps.BytesAllocated);
        Item("Kernel Pool In Use", "%s (%u blocks)", d, ps.Allocations);
        Item("Page File", "None (ApexOS 2003 keeps everything in memory)");
        ULONG secs = (ULONG)(ShTicks() / 1000);
        Item("System Up Time", "%u days, %u hours, %u minutes, %u seconds", secs / 86400, (secs / 3600) % 24, (secs / 60) % 60, secs % 60);
        Item("Threads", "%u", KeEnumerateThreads(NULL, 0));
        break;
    }
    case N_IO: {
        Columns(3, "Resource", 34, "Device", 50, "Status", 16);
        static const struct { PCSTR R, D; } legacy[] = {
            { "0x0000-0x001F", "Direct memory access controller" }, { "0x0020-0x0021", "Programmable interrupt controller" },
            { "0x0040-0x0043", "System timer" }, { "0x0060-0x0060", "Keyboard (i8042)" }, { "0x0064-0x0064", "Keyboard (i8042)" },
            { "0x0070-0x0071", "System CMOS/real time clock" }, { "0x00A0-0x00A1", "Programmable interrupt controller" },
            { "0x0170-0x0177", "Secondary IDE channel" }, { "0x01F0-0x01F7", "Primary IDE channel" }, { "0x03C0-0x03DF", "Standard VGA Graphics Adapter" },
            { "0x03F0-0x03F5", "Standard floppy disk controller" }, { "0x03F8-0x03FF", "Communications Port (COM1)" },
        };
        for (ULONG i = 0; i < ARRAYSIZE(legacy); i++) Cells(3, legacy[i].R, legacy[i].D, "OK");
        for (ULONG i = 0; i < PciCount; i++)
            for (int k = 0; k < 6; k++)
                if ((Pci[i].Bar[k] & 1) && (Pci[i].Bar[k] & ~3u)) {
                    _snprintf(a, sizeof(a), "0x%04X", Pci[i].Bar[k] & ~3u);
                    Cells(3, a, PciName(&Pci[i]), "OK");
                }
        break;
    }
    case N_IRQ: {
        Columns(3, "Resource", 22, "Device", 56, "Interrupts", 22);
        static const PCSTR legacy[16] = { "System timer", "Keyboard (i8042)", "Programmable interrupt controller", "Communications Port (COM2)",
                                          "Communications Port (COM1)", NULL, "Standard floppy disk controller", NULL, "System CMOS/real time clock",
                                          NULL, NULL, NULL, "PS/2 mouse", "Numeric data processor", "Primary IDE channel", "Secondary IDE channel" };
        for (ULONG irq = 0; irq < 16; irq++) {
            PCSTR dev = legacy[irq];
            for (ULONG i = 0; i < PciCount && !dev; i++) if (Pci[i].InterruptLine == irq && Pci[i].InterruptPin) dev = PciName(&Pci[i]);
            if (!dev) continue;
            _snprintf(a, sizeof(a), "IRQ %u", irq);
            _snprintf(b, sizeof(b), "%u", KeGetInterruptCount(irq));
            Cells(3, a, dev, b);
            /* PCI devices sharing a legacy line */
            for (ULONG i = 0; i < PciCount; i++)
                if (Pci[i].InterruptLine == irq && Pci[i].InterruptPin && legacy[irq]) Cells(3, a, PciName(&Pci[i]), "(shared)");
        }
        break;
    }
    case N_MEM: {
        Columns(3, "Resource", 34, "Device", 50, "Status", 16);
        Cells(3, "0x000A0000-0x000BFFFF", "Standard VGA Graphics Adapter", "OK");
        Cells(3, "0x000F0000-0x000FFFFF", "System board (BIOS)", "OK");
        _snprintf(a, sizeof(a), "0x%08llX-0x%08llX", (ULONGLONG)KeLoaderBlock->Framebuffer.PhysicalBase,
                  (ULONGLONG)KeLoaderBlock->Framebuffer.PhysicalBase + (ULONGLONG)KeLoaderBlock->Framebuffer.Pitch * KeLoaderBlock->Framebuffer.Height - 1);
        Cells(3, a, "Display adapter (screen memory)", "OK");
        for (ULONG i = 0; i < PciCount; i++)
            for (int k = 0; k < 6; k++) {
                ULONG bar = Pci[i].Bar[k];
                if ((bar & 1) || !(bar & ~0xFu)) continue;
                ULONGLONG base = bar & ~0xFull;
                if (((bar >> 1) & 3) == 2 && k < 5) { base |= (ULONGLONG)Pci[i].Bar[k + 1] << 32; k++; }
                _snprintf(a, sizeof(a), "0x%08llX", base);
                Cells(3, a, PciName(&Pci[i]), "OK");
            }
        break;
    }
    case N_PCI:
        Columns(5, "Location", 16, "Device", 40, "Vendor:Device", 18, "Class", 14, "IRQ", 12);
        for (ULONG i = 0; i < PciCount; i++) {
            _snprintf(a, sizeof(a), "%u:%u.%u", Pci[i].Bus, Pci[i].Device, Pci[i].Function);
            _snprintf(b, sizeof(b), "%04X:%04X", Pci[i].VendorId, Pci[i].DeviceId);
            _snprintf(c, sizeof(c), "%02X %02X %02X", Pci[i].ClassCode, Pci[i].SubClass, Pci[i].ProgIf);
            _snprintf(d, sizeof(d), Pci[i].InterruptPin ? "%u" : "-", Pci[i].InterruptLine);
            Cells(5, a, PciName(&Pci[i]), b, c, d);
        }
        break;
    case N_DISPLAY:
        Columns(2, "Item", 32, "Value", 68);
        Item("Name", "%s", Apxw.Video.AdapterName);
        for (ULONG i = 0; i < PciCount; i++)
            if (Pci[i].ClassCode == 3) { Item("PNP Device ID", "PCI\\VEN_%04X&DEV_%04X", Pci[i].VendorId, Pci[i].DeviceId); break; }
        Item("Driver", "%s", VidStatusText());
        Item("Resolution", "%u x %u", Apxw.Video.Width, Apxw.Video.Height);
        Item("Bits/Pixel", "%u", Apxw.Video.BitsPerPixel);
        Item("Screen Memory", "0x%08llX", (ULONGLONG)KeLoaderBlock->Framebuffer.PhysicalBase);
        break;
    case N_SOUND: {
        Columns(2, "Item", 32, "Value", 68);
        AUD_DEVICE_INFO ai;
        memset(&ai, 0, sizeof(ai));
        if (Apxw.WaveDevice) IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_QUERY_INFO, NULL, 0, &ai, sizeof(ai), NULL);
        if (KeHasBootOption("/NOSOUND")) { Item("Status", "Turned off by the boot menu option"); break; }
        if (!ai.Present) { Item("Status", "No supported sound device (HD Audio, AC'97 or Sound Blaster 16)"); break; }
        Item("Name", "%s", ai.HardwareName);
        Item("Manufacturer", "%s", strstr(ai.HardwareName, "Intel") ? "Intel" : strstr(ai.HardwareName, "Creative") ? "Creative" : "Not Available");
        Item("Status", "OK");
        Item("Sample Rate", "%u Hz, 16-bit stereo", ai.SampleRate);
        Item("Sounds Playing", "%u", ai.ActiveVoices);
        break;
    }
    case N_KEYBOARD:
        Columns(2, "Item", 32, "Value", 68);
        Item("Description", "Standard PS/2 Keyboard");
        Item("Layout", "United States (101/102 keys)");
        Item("Keys Pressed", "%u", ShKeysPressed);
        Item("Last Key", "%s", ShLastKey[0] ? ShLastKey : "None yet");
        break;
    case N_POINTING: {
        Columns(2, "Item", 32, "Value", 68);
        static PDEVICE_OBJECT mou;
        APX_MOUSE_ATTRIBUTES ma;
        memset(&ma, 0, sizeof(ma));
        strcpy(ma.PortName, "none");
        if (!mou) IoGetDeviceObjectPointer(L"\\Device\\PointerClass0", &mou);
        if (mou) IoSyncDeviceControl(mou, IOCTL_MOUSE_QUERY_ATTRIBUTES, NULL, 0, &ma, sizeof(ma), NULL);
        Item("Description", "%s", ma.AbsoluteActive ? "Mouse integration (absolute pointer)" : ma.PortName);
        Item("Integration", "%s", ma.AbsoluteActive ? "On" : KeHasBootOption("/NOMOUSEINTEGRATION") ? "Turned off" : "Off");
        Item("Clicks", "%u", ShClicks);
        break;
    }
    case N_DRIVES:
        Columns(5, "Drive", 26, "Description", 24, "File System", 16, "Size", 17, "Free Space", 17);
        for (WCHAR L = 'A'; L <= 'Z'; L++) {
            if (IoQueryDriveKind(L) == DRIVE_KIND_NONE) continue;
            ROW *r = Add();
            QueryDrive(L, r);
        }
        break;
    case N_DISKS: {
        Columns(4, "Model", 44, "Type", 18, "Size", 18, "Partitioned", 20);
        STORAGE_DEVICE_SUMMARY st[8];
        ULONG nd = KeHasBootOption("/NODISK") ? 0 : IoQueryStorageDevices(st, 8);
        for (ULONG i = 0; i < nd; i++) {
            Size(d, sizeof(d), st[i].SizeBytes);
            Cells(4, st[i].Model[0] ? st[i].Model : "Disk drive", st[i].Type == FILE_DEVICE_CD_ROM ? "CD/DVD drive" : "Disk drive",
                  st[i].Type == FILE_DEVICE_CD_ROM ? "-" : d, st[i].Type == FILE_DEVICE_CD_ROM ? "-" : st[i].Initialized ? "Yes" : "No");
        }
        if (!nd) Cells(4, "No disks found", "", "", "");
        break;
    }
    case N_ADAPTER: {
        Columns(2, "Item", 32, "Value", 68);
        NET_CONFIG nc;
        NetQueryConfig(&nc);
        if (!nc.Present) { Item("Status", "No network adapter"); break; }
        Item("Name", "%s", nc.AdapterName);
        Item("MAC Address", "%02X:%02X:%02X:%02X:%02X:%02X", nc.Mac[0], nc.Mac[1], nc.Mac[2], nc.Mac[3], nc.Mac[4], nc.Mac[5]);
        Item("Connection", "%s", nc.LinkUp ? "Connected" : "Cable unplugged");
        Item("DHCP Enabled", "Yes");
        Item("IP Address", "%s", nc.Configured ? Ip(nc.Address) : "Not Available");
        Item("IP Subnet", "%s", nc.Configured ? Ip(nc.Mask) : "Not Available");
        Item("Default IP Gateway", "%s", nc.Configured ? Ip(nc.Gateway) : "Not Available");
        Item("DNS Server", "%s", nc.Configured ? Ip(nc.Dns[0]) : "Not Available");
        Item("DHCP Server", "%s", nc.Configured ? Ip(nc.DhcpServer) : "Not Available");
        Size(d, sizeof(d), nc.TxBytes);
        Item("Sent", "%u packets, %s", nc.TxPackets, d);
        Size(d, sizeof(d), nc.RxBytes);
        Item("Received", "%u packets, %s", nc.RxPackets, d);
        break;
    }
    case N_USB:
        Columns(3, "Controller", 50, "Type", 26, "Location", 24);
        for (ULONG i = 0; i < PciCount; i++) {
            if (Pci[i].ClassCode != 0x0C || Pci[i].SubClass != 0x03) continue;
            PCSTR t = Pci[i].ProgIf == 0x00 ? "USB 1.1 (UHCI)" : Pci[i].ProgIf == 0x10 ? "USB 1.1 (OHCI)" : Pci[i].ProgIf == 0x20 ? "USB 2.0 (EHCI)"
                    : Pci[i].ProgIf == 0x30 ? "USB 3 (xHCI)" : "USB";
            _snprintf(a, sizeof(a), "%u:%u.%u", Pci[i].Bus, Pci[i].Device, Pci[i].Function);
            Cells(3, PciName(&Pci[i]), t, a);
        }
        if (!RowCount) Cells(3, "No USB controllers", "", "");
        break;
    case N_DRIVERS: {
        Columns(4, "Name", 26, "Description", 44, "State", 12, "Status", 18);
        IO_DRIVER_INFO di[32];
        ULONG nd = IoQueryBootDrivers(di, 32);
        for (ULONG i = 0; i < nd; i++) {
            PCSTR state = di[i].State == 1 ? "Running" : di[i].State == 3 ? "Stopped" : di[i].State == 2 ? "Stopped" : "Not started";
            if (di[i].State == 1) strcpy(a, "OK");
            else if (di[i].State == 3) _snprintf(a, sizeof(a), "Off (%s)", di[i].Switch);
            else if (di[i].Status == STATUS_NO_SUCH_DEVICE) strcpy(a, "No device");
            else _snprintf(a, sizeof(a), "Error %08X", di[i].Status);
            PCSTR nm = strrchr(di[i].Name, '\\');
            Cells(4, nm ? nm + 1 : di[i].Name, di[i].Description, state, a);
        }
        break;
    }
    case N_TASKS: {
        Columns(5, "Name", 32, "ID", 10, "State", 18, "Priority", 14, "CPU Time", 26);
        static THREAD_SNAPSHOT snap[160];
        ULONG nt = KeSnapshotThreads(snap, ARRAYSIZE(snap));
        static const PCSTR states[] = { "Initialized", "Ready", "Running", "Standby", "Terminated", "Waiting" };
        for (ULONG i = 0; i < nt; i++) {
            _snprintf(a, sizeof(a), "%u", snap[i].ThreadId);
            _snprintf(b, sizeof(b), "%d", snap[i].Priority);
            ULONG ms = (ULONG)snap[i].CycleTicks;
            _snprintf(c, sizeof(c), "%u:%02u.%01u", ms / 60000, (ms / 1000) % 60, (ms / 100) % 10);
            Cells(5, snap[i].Idle ? "System Idle" : snap[i].Name, a, snap[i].State < ARRAYSIZE(states) ? states[snap[i].State] : "?", b, c);
        }
        break;
    }
    case N_MODULES:
        Columns(3, "Name", 60, "Address", 20, "Size", 20);
        for (ULONG i = 0; i < KeLoaderBlock->ModuleCount && i < LOADER_MAX_MODULES; i++) {
            const BOOT_MODULE *m = &KeLoaderBlock->Modules[i];
            _snprintf(a, sizeof(a), "0x%08llX", (ULONGLONG)m->PhysicalBase);
            Size(d, sizeof(d), m->Size);
            Cells(3, m->Name, a, d);
        }
        break;
    case N_ENV: {
        Columns(2, "Variable", 36, "Value", 64);
        BOOLEAN hdd = KeHasBootOption("/BOOTMEDIA=HDD");
        Item("COMPUTERNAME", "%s", ShComputerName[0] ? ShComputerName : "APEXOS-PC");
        Item("NUMBER_OF_PROCESSORS", "1");
        Item("OS", "ApexOS 2003");
        Item("PATH", "%s", hdd ? "C:\\ApexOS\\SYSTEM32;C:\\ApexOS" : "D:\\APEX\\SYSTEM32;D:\\APEX");
        Item("PROCESSOR_ARCHITECTURE", "%s", APEX_BITS == 64 ? "AMD64" : "x86");
        Item("SystemDrive", "%s", hdd ? "C:" : "D:");
        Item("SystemRoot", "%s", hdd ? "C:\\ApexOS" : "D:\\APEX");
        Item("TEMP", "%s", hdd ? "C:\\ApexOS\\Temp" : "(none: running from the disc)");
        Item("USERNAME", "%s", ShUserName[0] ? ShUserName : "ApexOS 2003");
        Item("windir", "%s", hdd ? "C:\\ApexOS" : "D:\\APEX");
        break;
    }
    default:
        Columns(2, "Item", 40, "Value", 60);
        Item("Category", "%s", Nodes[n].Title);
        Item("", "Choose one of the categories under it to see what's in it.");
        break;
    }
}

/* ------------------------------------------------------------ layout */
#define TREE_W   210
#define ROW_H    20
#define HEAD_H   22
#define FIND_H   40

static RECT TreeRect(RECT c) { return MakeRect(c.left + 6, c.top + 6, TREE_W, c.bottom - c.top - FIND_H - 12); }
static RECT ListRect(RECT c) { RECT t = TreeRect(c); return (RECT){ t.right + 6, t.top, c.right - 6, t.bottom }; }
static RECT FindBar(RECT c) { return MakeRect(c.left, c.bottom - FIND_H, c.right - c.left, FIND_H); }
static RECT FindEdit(RECT c) { RECT f = FindBar(c); return MakeRect(f.left + 76, f.top + 7, MIN(260, f.right - f.left - 380), 26); }
static RECT FindButton(RECT c) { RECT e = FindEdit(c); return MakeRect(e.right + 10, e.top, 76, 26); }
static RECT ScopeCheck(RECT c) { RECT b = FindButton(c); return MakeRect(b.right + 14, b.top + 4, 200, 18); }

enum { EL_NODE = EL_FIRST, EL_TOGGLE = EL_FIRST + 40, EL_ROW = EL_FIRST + 100, EL_FIND = EL_FIRST + 400, EL_FINDBTN, EL_SCOPE };

static SH_EDIT FindText;

static BOOLEAN SmMatchText(PCSTR Hay, PCSTR Needle)
{
    SIZE_T nl = strlen(Needle);
    for (; *Hay; Hay++) {
        SIZE_T i = 0;
        while (i < nl && Hay[i]) {
            CHAR a = Hay[i], b = Needle[i];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            i++;
        }
        if (i == nl) return TRUE;
    }
    return FALSE;
}
static BOOLEAN FindFocused, ScopeOnly;
static CHAR FindStatus[96];

static RECT NodeRect(RECT c, int n)
{
    RECT t = TreeRect(c);
    LONG y = t.top + 4;
    for (int k = 0; k < n; k++) if (Visible(k)) y += ROW_H;
    return MakeRect(t.left + 2, y, t.right - t.left - 4, ROW_H);
}

static RECT RowRect(RECT c, int i)
{
    RECT l = ListRect(c);
    return MakeRect(l.left + 1, l.top + HEAD_H + i * ROW_H - ScrollY, l.right - l.left - 2, ROW_H);
}

static VOID ClampScroll(RECT c)
{
    RECT l = ListRect(c);
    LONG over = RowCount * ROW_H - (l.bottom - l.top - HEAD_H);
    ScrollY = CLAMP(ScrollY, 0, MAX(over, 0));
}

/* ------------------------------------------------------------ painting */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT clip = s->Clip, cc;

    /* the tree */
    RECT t = TreeRect(c);
    GdiFillRect(s, t, RGB(255, 255, 255));
    GdiRoundFrame(s, t, 0, RGB(130, 135, 144));
    if (IntersectRect(&cc, &clip, &t)) {
        GdiSetClip(s, &cc);
        for (int n = 0; n < N_COUNT; n++) {
            if (!Visible(n)) continue;
            RECT r = NodeRect(c, n);
            LONG x = r.left + 4 + Nodes[n].Level * 16;
            if (HasChildren(n)) {                               /* the little [+] / [-] box */
                RECT b = MakeRect(x, r.top + 5, 9, 9);
                GdiFillRect(s, b, RGB(255, 255, 255));
                GdiRoundFrame(s, b, 0, RGB(150, 150, 150));
                GdiFillRect(s, MakeRect(x + 2, r.top + 9, 5, 1), RGB(40, 40, 40));
                if (!Expanded[n]) GdiFillRect(s, MakeRect(x + 4, r.top + 7, 1, 5), RGB(40, 40, 40));
            }
            LONG tx = x + 14, tw = FontMeasure(Apxw.FontUi, Nodes[n].Title) + 6;
            if (n == Sel) GdiFillRect(s, MakeRect(tx - 3, r.top + 1, tw, ROW_H - 2), FindFocused ? RGB(220, 220, 220) : RGB(51, 153, 255));
            else if (w->Hot == EL_NODE + n) GdiFillRect(s, MakeRect(tx - 3, r.top + 1, tw, ROW_H - 2), RGB(229, 243, 255));
            FontDraw(s, Apxw.FontUi, tx, r.top + 15, Nodes[n].Title, n == Sel && !FindFocused ? RGB(255, 255, 255) : RGB(0, 0, 0));
        }
        GdiSetClip(s, &clip);
    }

    /* the table */
    RECT l = ListRect(c);
    ClampScroll(c);
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 0, RGB(130, 135, 144));
    LONG lw = l.right - l.left - 2, xs[MAX_COLS + 1];
    xs[0] = l.left + 1;
    for (int k = 0; k < ColCount; k++) xs[k + 1] = xs[k] + lw * Widths[k] / 100;
    RECT head = MakeRect(l.left + 1, l.top + 1, lw, HEAD_H - 1);
    GdiGradientRect(s, head, RGB(255, 255, 255), RGB(235, 238, 242));
    GdiFillRect(s, MakeRect(head.left, head.bottom, lw, 1), RGB(213, 213, 213));
    for (int k = 0; k < ColCount; k++) {
        FontDrawFit(s, Apxw.FontUi, xs[k] + 6, head.top + 15, Heads[k], RGB(30, 40, 52), xs[k + 1] - xs[k] - 10);
        if (k) GdiFillRect(s, MakeRect(xs[k], head.top + 2, 1, HEAD_H - 4), RGB(222, 222, 222));
    }
    RECT body = { l.left + 1, l.top + HEAD_H, l.right - 1, l.bottom - 1 };
    if (IntersectRect(&cc, &clip, &body)) {
        GdiSetClip(s, &cc);
        for (int i = 0; i < RowCount; i++) {
            RECT r = RowRect(c, i);
            if (r.bottom < body.top || r.top > body.bottom) continue;
            if (i == RowSel) GdiFillRect(s, r, FindFocused ? RGB(51, 153, 255) : RGB(205, 232, 255));
            for (int k = 0; k < ColCount; k++)
                FontDrawFit(s, Apxw.FontUi, xs[k] + 6, r.top + 15, Rows[i].C[k], i == RowSel && FindFocused ? RGB(255, 255, 255) : RGB(0, 0, 0),
                            xs[k + 1] - xs[k] - 10);
        }
        LONG total = RowCount * ROW_H, view = body.bottom - body.top;
        if (total > view) {
            LONG th = MAX(24, view * view / total), y = body.top + (view - th) * ScrollY / MAX(total - view, 1);
            GdiRoundRect(s, MakeRect(body.right - 8, y + 2, 6, th - 4), 3, ARGB(120, 60, 70, 90), ARGB(120, 60, 70, 90));
        }
        GdiSetClip(s, &clip);
    }

    /* Find */
    RECT f = FindBar(c);
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(213, 213, 213));
    FontDraw(s, Apxw.FontUi, f.left + 10, f.top + 25, "Find what:", RGB(0, 0, 0));
    ShEditPaint(s, FindEdit(c), &FindText, FindFocused, TRUE);
    ShDrawButton(s, FindButton(c), "Find", w->Hot == EL_FINDBTN, w->Pressed == EL_FINDBTN);
    RECT sc = ScopeCheck(c);
    ShDrawCheckbox(s, sc.left, sc.top, ScopeOnly, w->Hot == EL_SCOPE);
    FontDrawFit(s, Apxw.FontUi, sc.left + 20, sc.top + 13, "Search selected category only", RGB(0, 0, 0), f.right - sc.left - 30);
    if (FindStatus[0]) FontDrawFit(s, Apxw.FontSmall, f.right - 240, f.top + 25, FindStatus, RGB(96, 104, 116), 230);
}

/* ------------------------------------------------------------ input */
static VOID Select(int n)
{
    Sel = n;
    RowSel = -1;
    ScrollY = 0;
    Fill(n);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = FindEdit(c);
    if (PtInRect(&r, x, y)) return EL_FIND;
    r = FindButton(c); if (PtInRect(&r, x, y)) return EL_FINDBTN;
    r = ScopeCheck(c); if (PtInRect(&r, x, y)) return EL_SCOPE;
    RECT t = TreeRect(c);
    if (PtInRect(&t, x, y))
        for (int n = 0; n < N_COUNT; n++) {
            if (!Visible(n)) continue;
            RECT nr = NodeRect(c, n);
            if (!PtInRect(&nr, x, y)) continue;
            LONG bx = nr.left + 4 + Nodes[n].Level * 16;
            if (HasChildren(n) && x >= bx - 2 && x < bx + 11) return EL_TOGGLE + n;
            return EL_NODE + n;
        }
    RECT l = ListRect(c);
    if (PtInRect(&l, x, y) && y >= l.top + HEAD_H)
        for (int i = 0; i < RowCount; i++) { RECT rr = RowRect(c, i); if (PtInRect(&rr, x, y)) return EL_ROW + i; }
    return 0;
}

/* Find: the next row, in this category or the ones after it, with the text in any column */
static VOID FindNext(PSHWINDOW w)
{
    if (!FindText.Len) return;
    int startN = Sel, startRow = RowSel;
    for (int step = 0; step <= N_COUNT; step++) {
        int n = ScopeOnly ? Sel : (startN + step) % N_COUNT;
        if (step && ScopeOnly) break;
        if (n != Sel || step) Fill(n);
        for (int i = (step == 0 ? startRow + 1 : 0); i < RowCount; i++)
            for (int k = 0; k < ColCount; k++) {
                if (!SmMatchText(Rows[i].C[k], FindText.Text)) continue;
                /* found: show its category (opening the branches above it) and the row */
                for (int p = n - 1, lvl = Nodes[n].Level; p >= 0 && lvl > 0; p--)
                    if (Nodes[p].Level < lvl) { Expanded[p] = TRUE; lvl = Nodes[p].Level; }
                Sel = n;
                RowSel = i;
                RECT c = ShClientRect(w), l = ListRect(c);
                ScrollY = MAX(0, i * ROW_H - (l.bottom - l.top - HEAD_H) / 2);
                FindStatus[0] = 0;
                ShInvalidateWindow(w);
                return;
            }
    }
    Fill(Sel);
    RowSel = -1;
    strcpy(FindStatus, "ApexOS 2003 has finished searching.");
    ShInvalidateWindow(w);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    FindFocused = id == EL_FIND || id == EL_FINDBTN;
    if (id == EL_FIND) ShEditClick(&FindText, FindEdit(c), x);
    else if (id == EL_FINDBTN) FindNext(w);
    else if (id == EL_SCOPE) ScopeOnly = !ScopeOnly;
    else if (id >= EL_ROW) RowSel = id - EL_ROW;
    else if (id >= EL_TOGGLE) Expanded[id - EL_TOGGLE] = !Expanded[id - EL_TOGGLE];
    else if (id >= EL_NODE) {
        int n = id - EL_NODE;
        if (Dbl && HasChildren(n)) Expanded[n] = !Expanded[n];
        Select(n);
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (FindFocused) {
        if (k->Code == 0x1C) { FindNext(w); return; }
        if (k->Code == 0x0F) { FindFocused = FALSE; ShInvalidateWindow(w); return; }    /* Tab: back to the tree */
        if (ShEditKey(&FindText, k)) { FindStatus[0] = 0; ShInvalidateWindow(w); }
        return;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {      /* Up, Down through the visible categories */
        int n = Sel, dir = k->Code == 0x48 ? -1 : 1;
        do n += dir; while (n >= 0 && n < N_COUNT && !Visible(n));
        if (n >= 0 && n < N_COUNT) Select(n);
    } else if (k->E0 && k->Code == 0x4D && HasChildren(Sel)) Expanded[Sel] = TRUE;
    else if (k->E0 && k->Code == 0x4B) {
        if (HasChildren(Sel) && Expanded[Sel]) Expanded[Sel] = FALSE;
        else for (int p = Sel - 1; p >= 0; p--) if (Nodes[p].Level < Nodes[Sel].Level) { Select(p); break; }
    } else if (k->Ctrl && (k->Code == 0x21)) { FindFocused = TRUE; }             /* Ctrl+F */
    else if (k->Code == 0x0F) FindFocused = TRUE;
    else return;
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    RECT c = ShClientRect(w);
    LONG old = ScrollY;
    ScrollY -= Delta / 120 * ROW_H * 3;
    ClampScroll(c);
    if (old != ScrollY) ShInvalidateWindow(w);
}

static ULONGLONG LastRefresh;
VOID SysCheckNoteKey(VOID) { }

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (now - LastRefresh < 2000 || w->Minimized) return;
    LastRefresh = now;
    /* live categories refresh; the selection stays */
    if (Sel == N_SUMMARY || Sel == N_TASKS || Sel == N_IRQ || Sel == N_SOUND || Sel == N_ADAPTER || Sel == N_KEYBOARD || Sel == N_POINTING) {
        int keep = RowSel;
        Fill(Sel);
        RowSel = keep < RowCount ? keep : -1;
        ShInvalidate(ListRect(ShClientRect(w)));
    }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    FindStatus[0] = 0;
    FindFocused = FALSE;
    Select(Sel);
}

VOID SysCheckInitialize(VOID)
{
    SHWINDOW *w = &SysCheckWindow;
    w->Title = "System Information";
    w->Icon = Apxw.Orb;
    w->Rect = MakeRect(120, 70, 760 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 600;
    w->MinH = 360;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->Opened = Opened;
}
