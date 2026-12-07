/*
 * ipc.c - Apex Internal PC (Milestone 34): virtual PCs on ApexOS, like Windows Virtual PC.
 *
 * The console lists your virtual PCs and makes new ones (a wizard: name and operating system,
 * memory, hard disk, CD and floppy); each one's settings can be changed later. A virtual PC runs
 * in Bochs (the PC emulator, LGPL; ports/bochs), which ApexOS keeps in \APEX\IPC on the disc and
 * C:\ApexOS\IPC installed: BOCHS.EXE with its BIOS and video BIOS. Bochs draws the PC in its own
 * window (ports/bochs/apexgui.cc).
 *
 * A virtual PC is a folder: Documents\Apex Internal PC\<name>\, holding <name>.vpc (its settings),
 * its hard disk (<name>.vhd, a dynamically expanding VHD that grows as the PC writes to it) and,
 * made fresh at each start, <name>.bxrc (Bochs's settings) and <name>.log.
 */
#include "shell.h"

SHWINDOW IpcWindow, IpcDlgWindow;

/* ================================================================ the virtual PCs */
/* the numbers are kept in each .vpc file, so new ones go on the end; OsOrder is the order shown */
enum { OS_APEXOS, OS_WINXP, OS_WIN9X, OS_DOS, OS_LINUX, OS_OTHER, OS_WINNT4, OS_COUNT };
static const struct { PCSTR Name, Hint; ULONG Memory, DiskGB; BOOLEAN Cirrus; PCSTR Cpu; } Oses[OS_COUNT] = {
    { "ApexOS 2003", "ApexOS 2003 itself, from its disc", 512, 8, FALSE, NULL },
    { "Windows 2000 or XP", "Windows NT 5: Windows 2000 and Windows XP", 256, 8, TRUE, NULL },
    { "Windows 95, 98 or Me", "Windows 95, 98 and Me", 64, 2, TRUE, NULL },
    { "MS-DOS or FreeDOS", "DOS and its programs and games", 16, 1, FALSE, NULL },
    { "Linux", "Linux distributions made for older PCs", 256, 8, FALSE, NULL },
    { "Other", "Anything else that runs on a PC", 128, 4, FALSE, NULL },
    /* NT 4.0 stops at startup on processors newer than it knows (their CPUID), so its virtual
       PC is a Pentium II; its setup can't use disks past 4 GB without a service pack */
    { "Windows NT 4.0", "Windows NT 4.0 Workstation and Server", 64, 2, TRUE, "p2_klamath" },
};
static const int OsOrder[OS_COUNT] = { OS_APEXOS, OS_WINXP, OS_WINNT4, OS_WIN9X, OS_DOS, OS_LINUX, OS_OTHER };
enum { BOOT_DISK, BOOT_CD, BOOT_FLOPPY };
static const PCSTR BootNames[] = { "Hard disk", "CD", "Floppy" };

typedef struct _VPC {
    CHAR Name[64];
    int Os;
    ULONG Memory;                   /* MB */
    WCHAR Disk[260], Cd[260], Floppy[260];
    int Boot;
    BOOLEAN Cirrus, FullScreen;
    WCHAR Folder[260];
} VPC;

#define MAX_VPCS 64
#define MAX_MEMORY 1024             /* MB: what Bochs (a 32-bit program) can give a virtual PC */
static VPC Vpcs[MAX_VPCS];
static ULONG VpcCount;
static LONG Sel = -1, Scroll;
static LONG RunIdx = -1;           /* the one running (one at a time) */
static ULONG RunningPid;
static CHAR RunningName[64];
static CHAR Note[160];

static int Num(PCSTR s)
{
    int v = 0;
    while (*s == ' ') s++;
    while (*s >= '0' && *s <= '9' && v < 100000000) v = v * 10 + (*s++ - '0');
    return v;
}

static BOOLEAN IsFile(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static ULONGLONG FileSize(PCWSTR Path)
{
    HANDLE h;
    FILE_STANDARD_INFORMATION si;
    ULONGLONG n = 0;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE))) return 0;
    if (NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation))) n = si.EndOfFile.QuadPart;
    ZwClose(h);
    return n;
}

static BOOLEAN HasExt(PCWSTR Path, PCWSTR Ext)
{
    SIZE_T n = wcslen(Path), e = wcslen(Ext);
    return n > e && !_wcsicmp(Path + n - e, Ext);
}

/* the folder with all the virtual PCs */
static BOOLEAN HomeFolder(PWCHAR Out, ULONG Chars, BOOLEAN Create)
{
    WCHAR docs[260];
    if (!ShGetUserFolder(L"Documents", docs, ARRAYSIZE(docs), Create)) return FALSE;
    ShJoinPath(Out, Chars, docs, L"Apex Internal PC");
    if (Create) ZipMakeFolders(Out, TRUE);
    return TRUE;
}

/* where BOCHS.EXE and the BIOSes are: C:\ApexOS\IPC installed, \APEX\IPC on a disc */
static BOOLEAN EngineFolder(PWCHAR Out, ULONG Chars)
{
    WCHAR p[80];
    if (IsFile(L"C:\\ApexOS\\IPC\\BOCHS.EXE")) { wcsncpy(Out, L"C:\\ApexOS\\IPC", Chars); return TRUE; }
    for (WCHAR d = L'D'; d <= L'Z'; d++) {
        _snwprintf(p, ARRAYSIZE(p), L"%c:\\APEX\\IPC\\BOCHS.EXE", d);
        if (IsFile(p)) { _snwprintf(Out, Chars, L"%c:\\APEX\\IPC", d); return TRUE; }
    }
    return FALSE;
}

/* ---------------------------------------------------------------- the .vpc file */
static PCSTR IniValue(PCSTR Text, PCSTR Key, PCHAR Out, ULONG Size)
{
    SIZE_T kl = strlen(Key);
    for (PCSTR l = Text; l && *l; ) {
        while (*l == '\r' || *l == '\n' || *l == ' ') l++;
        if (!_strnicmp(l, Key, kl) && l[kl] == '=') {
            PCSTR v = l + kl + 1;
            ULONG n = 0;
            while (v[n] && v[n] != '\r' && v[n] != '\n' && n + 1 < Size) { Out[n] = v[n]; n++; }
            Out[n] = 0;
            return Out;
        }
        l = strchr(l, '\n');
    }
    Out[0] = 0;
    return NULL;
}

static VOID IniPath(PCSTR Text, PCSTR Key, PWCHAR Out)
{
    CHAR v[400];
    Out[0] = 0;
    if (IniValue(Text, Key, v, sizeof(v)) && v[0]) ShUtf8ToUtf16(Out, 260, v, (ULONG)strlen(v));
}

static BOOLEAN LoadVpc(PCWSTR Folder, VPC *v)
{
    WCHAR file[300], leaf[100];
    wcsncpy(leaf, ShLeafName(Folder), 90);
    leaf[90] = 0;
    wcscat(leaf, L".vpc");
    ShJoinPath(file, ARRAYSIZE(file), Folder, leaf);
    PCHAR t;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(file, (PVOID *)&t, &n))) return FALSE;
    PCHAR z = ExAllocatePoolWithTag(NonPagedPool, n + 1, 'cpIA');
    if (!z) { ExFreePool(t); return FALSE; }
    memcpy(z, t, n);
    z[n] = 0;
    ExFreePool(t);
    CHAR b[400];
    memset(v, 0, sizeof(*v));
    wcsncpy(v->Folder, Folder, 259);
    if (IniValue(z, "Name", b, sizeof(b)) && b[0]) strncpy(v->Name, b, sizeof(v->Name) - 1);
    else ShUtf16ToUtf8(v->Name, sizeof(v->Name), ShLeafName(Folder), (ULONG)wcslen(ShLeafName(Folder)));
    v->Os = IniValue(z, "OS", b, sizeof(b)) ? CLAMP(Num(b), 0, OS_COUNT - 1) : OS_OTHER;
    v->Memory = IniValue(z, "Memory", b, sizeof(b)) ? (ULONG)CLAMP(Num(b), 4, MAX_MEMORY) : Oses[v->Os].Memory;
    IniPath(z, "HardDisk", v->Disk);
    IniPath(z, "CD", v->Cd);
    IniPath(z, "Floppy", v->Floppy);
    v->Boot = IniValue(z, "Boot", b, sizeof(b)) ? CLAMP(Num(b), 0, 2) : BOOT_DISK;
    v->Cirrus = IniValue(z, "Display", b, sizeof(b)) ? !_stricmp(b, "Cirrus") : Oses[v->Os].Cirrus;
    v->FullScreen = IniValue(z, "FullScreen", b, sizeof(b)) && Num(b) == 1;
    ExFreePool(z);
    return TRUE;
}

static NTSTATUS SaveVpc(const VPC *v)
{
    CHAR d[260], c[260], f[260];
    WCHAR file[300], leaf[100];
    ShUtf16ToUtf8(d, sizeof(d), v->Disk, (ULONG)wcslen(v->Disk));
    ShUtf16ToUtf8(c, sizeof(c), v->Cd, (ULONG)wcslen(v->Cd));
    ShUtf16ToUtf8(f, sizeof(f), v->Floppy, (ULONG)wcslen(v->Floppy));
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, 2048, 'cpIA');
    if (!t) return STATUS_INSUFFICIENT_RESOURCES;
    int n = _snprintf(t, 2048, "[Apex Internal PC]\r\nName=%s\r\nOS=%d\r\nMemory=%u\r\nHardDisk=%s\r\nCD=%s\r\nFloppy=%s\r\nBoot=%d\r\nDisplay=%s\r\nFullScreen=%d\r\n",
                      v->Name, v->Os, v->Memory, d, c, f, v->Boot, v->Cirrus ? "Cirrus" : "VGA", v->FullScreen ? 1 : 0);
    wcsncpy(leaf, ShLeafName(v->Folder), 90);
    leaf[90] = 0;
    wcscat(leaf, L".vpc");
    ShJoinPath(file, ARRAYSIZE(file), v->Folder, leaf);
    NTSTATUS st = IoWriteWholeFile(file, t, (ULONG)n);
    ExFreePool(t);
    return st;
}


static VOID LoadAll(VOID)
{
    CHAR keep[64];
    strcpy(keep, Sel >= 0 && Sel < (LONG)VpcCount ? Vpcs[Sel].Name : "");
    VpcCount = 0;
    WCHAR home[260];
    HANDLE h;
    if (HomeFolder(home, ARRAYSIZE(home), FALSE) && NT_SUCCESS(ZwOpenFile(&h, home, FILE_DIRECTORY_FILE))) {
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'cpIA');
        BOOLEAN restart = TRUE;
        ULONG got;
        while (buf && VpcCount < MAX_VPCS && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
            restart = FALSE;
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            for (;;) {
                WCHAR leaf[128], sub[300];
                ULONG n = MIN(d->FileNameLength / 2, 127u);
                memcpy(leaf, d->FileName, n * 2);
                leaf[n] = 0;
                if ((d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && leaf[0] != L'.' && VpcCount < MAX_VPCS) {
                    ShJoinPath(sub, ARRAYSIZE(sub), home, leaf);
                    if (LoadVpc(sub, &Vpcs[VpcCount])) VpcCount++;
                }
                if (!d->NextEntryOffset) break;
                d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
            }
        }
        if (buf) ExFreePool(buf);
        ZwClose(h);
    }
    for (ULONG i = 1; i < VpcCount; i++)                      /* by name */
        for (ULONG j = i; j > 0 && _stricmp(Vpcs[j - 1].Name, Vpcs[j].Name) > 0; j--) {
            VPC t = Vpcs[j];
            Vpcs[j] = Vpcs[j - 1];
            Vpcs[j - 1] = t;
        }
    Sel = VpcCount ? 0 : -1;
    RunIdx = -1;
    for (ULONG i = 0; i < VpcCount; i++) {
        if (keep[0] && !_stricmp(Vpcs[i].Name, keep)) Sel = (LONG)i;
        if (RunningPid && !_stricmp(Vpcs[i].Name, RunningName)) RunIdx = (LONG)i;
    }
}

/* ---------------------------------------------------------------- a new virtual hard disk: a dynamically expanding VHD */
static VOID Be32(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 24); p[1] = (UCHAR)(v >> 16); p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v; }
static VOID Be64(PUCHAR p, ULONGLONG v) { Be32(p, (ULONG)(v >> 32)); Be32(p + 4, (ULONG)v); }
static VOID Be16(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 8); p[1] = (UCHAR)v; }
static ULONG Sum(PUCHAR p, ULONG n) { ULONG s = 0; for (ULONG i = 0; i < n; i++) s += p[i]; return ~s; }

/* the CHS geometry of a VHD of this many sectors (the VHD specification's own rule) */
static VOID VhdGeometry(ULONGLONG Sectors, PULONG C, PULONG H, PULONG S)
{
    ULONG cth, hs, spt;
    if (Sectors > 65535ull * 16 * 255) Sectors = 65535ull * 16 * 255;
    if (Sectors >= 65535ull * 16 * 63) { spt = 255; hs = 16; cth = (ULONG)(Sectors / spt); }
    else {
        spt = 17;
        cth = (ULONG)(Sectors / spt);
        hs = (cth + 1023) / 1024;
        if (hs < 4) hs = 4;
        if (cth >= hs * 1024 || hs > 16) { spt = 31; hs = 16; cth = (ULONG)(Sectors / spt); }
        if (cth >= hs * 1024) { spt = 63; hs = 16; cth = (ULONG)(Sectors / spt); }
    }
    *C = cth / hs;
    *H = hs;
    *S = spt;
}

static NTSTATUS CreateVhd(PCWSTR Path, ULONG Gigabytes)
{
    ULONG c, h, s;
    VhdGeometry((ULONGLONG)Gigabytes << 21, &c, &h, &s);
    ULONGLONG size = (ULONGLONG)c * h * s * 512;
    ULONG blocks = (ULONG)((size + 0x1FFFFF) >> 21);
    ULONG batBytes = (blocks * 4 + 511) & ~511u;
    ULONG total = 512 + 1024 + batBytes + 512;
    PUCHAR b = ExAllocatePoolWithTag(NonPagedPool, total, 'cpIA');
    if (!b) return STATUS_INSUFFICIENT_RESOURCES;
    memset(b, 0, total);
    /* the footer (a copy at the start, the footer itself at the end) */
    PUCHAR f = b;
    memcpy(f, "conectix", 8);
    Be32(f + 8, 2);                             /* features: reserved */
    Be32(f + 12, 0x00010000);                   /* version */
    Be64(f + 16, 512);                          /* where the dynamic disk header is */
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    ULONGLONG secs = (ULONGLONG)now.QuadPart / 10000000ull;
    Be32(f + 24, (ULONG)(secs > 12591158400ull ? secs - 12591158400ull : 0));   /* seconds since 2000-01-01 */
    memcpy(f + 28, "vpc ", 4);                  /* made like Virtual PC's: the size comes from the geometry */
    Be32(f + 32, 0x00050003);
    memcpy(f + 36, "Wi2k", 4);
    Be64(f + 40, size);
    Be64(f + 48, size);
    Be16(f + 56, c);
    f[58] = (UCHAR)h;
    f[59] = (UCHAR)s;
    Be32(f + 60, 3);                            /* dynamic */
    for (int i = 0; i < 16; i++) f[68 + i] = (UCHAR)(__rdtsc() >> (i & 7) * 3) ^ (UCHAR)(i * 37);
    f[68 + 6] = (UCHAR)((f[68 + 6] & 0x0F) | 0x40);
    f[68 + 8] = (UCHAR)((f[68 + 8] & 0x3F) | 0x80);
    Be32(f + 64, Sum(f, 512));
    /* the dynamic disk header */
    PUCHAR d = b + 512;
    memcpy(d, "cxsparse", 8);
    memset(d + 8, 0xFF, 8);                     /* no next structure */
    Be64(d + 16, 512 + 1024);                   /* the block table */
    Be32(d + 24, 0x00010000);
    Be32(d + 28, blocks);
    Be32(d + 32, 0x200000);                     /* 2 MB blocks */
    Be32(d + 36, Sum(d, 1024));
    /* the block table: no block has been written */
    memset(b + 1536, 0xFF, batBytes);
    memcpy(b + 1536 + batBytes, f, 512);
    NTSTATUS st = IoWriteWholeFile(Path, b, total);
    ExFreePool(b);
    return st;
}

/* ---------------------------------------------------------------- starting one */
static VOID ToPosix(PCWSTR Dos, PCHAR Out, ULONG Size)
{
    CHAR u[300];
    ShUtf16ToUtf8(u, sizeof(u), Dos, (ULONG)wcslen(Dos));
    if (u[0] && u[1] == ':') _snprintf(Out, Size, "/%c%s", u[0] | 0x20, u + 2);
    else _snprintf(Out, Size, "%s", u);
    for (PCHAR p = Out; *p; p++) if (*p == '\\') *p = '/';
}

static VOID FindRunning(VOID)
{
    PX_PROCESS_INFO p[32];
    ULONG n = PxEnumerateProcesses(p, ARRAYSIZE(p));
    RunningPid = 0;
    for (ULONG i = 0; i < n; i++) if (!_stricmp(p[i].Name, "BOCHS")) RunningPid = p[i].Pid;
}

static VOID StartVpc(LONG i)
{
    if (i < 0 || i >= (LONG)VpcCount) return;
    VPC *v = &Vpcs[i];
    FindRunning();
    if (RunningPid) {
        CHAR m[200];
        _snprintf(m, sizeof(m), "\"%s\" is running. Apex Internal PC runs one virtual PC at a time: turn it off first.", RunningName[0] ? RunningName : "A virtual PC");
        ShErrorBox(&IpcWindow, "Apex Internal PC", m);
        return;
    }
    WCHAR eng[260];
    if (!EngineFolder(eng, ARRAYSIZE(eng))) {
        ShErrorBox(&IpcWindow, "Apex Internal PC", "Apex Internal PC's files (BOCHS.EXE and its BIOS) aren't on this computer.\n\nInstall ApexOS 2003 again with an edition that has Apex Internal PC.");
        return;
    }
    if (v->Disk[0] && !IsFile(v->Disk)) {
        ShErrorBox(&IpcWindow, "Apex Internal PC", "The virtual PC's hard disk isn't there any more. Open Settings and pick another one, or none.");
        return;
    }
    /* a lock Bochs left on the hard disk (the PC or ApexOS stopped while it ran): nothing else uses it now */
    if (v->Disk[0]) {
        WCHAR lk[300];
        _snwprintf(lk, ARRAYSIZE(lk), L"%s.lock", v->Disk);
        ZwDeleteFile(lk);
    }
    CHAR e[300], disk[300], cd[300], fl[300], log[300], title[64], icon[300];
    ToPosix(eng, e, sizeof(e));
    /* the system folder is the engine folder's parent (C:\ApexOS, or \APEX on a disc) */
    WCHAR ic[300];
    wcsncpy(ic, eng, 259);
    ic[259] = 0;
    PWCHAR sl = wcsrchr(ic, L'\\');
    if (sl) *sl = 0;
    wcscat(ic, L"\\SYSTEM32\\ICONS\\VPC16.AIM");
    ToPosix(ic, icon, sizeof(icon));
    ToPosix(v->Disk, disk, sizeof(disk));
    ToPosix(v->Cd, cd, sizeof(cd));
    ToPosix(v->Floppy, fl, sizeof(fl));
    WCHAR wl[300], wcfg[300], leaf[100];
    wcsncpy(leaf, ShLeafName(v->Folder), 90);
    leaf[90] = 0;
    wcscat(leaf, L".log");
    ShJoinPath(wl, ARRAYSIZE(wl), v->Folder, leaf);
    ToPosix(wl, log, sizeof(log));
    /* the title goes in Bochs's display options, which are split at commas */
    strncpy(title, v->Name, sizeof(title) - 1);
    title[sizeof(title) - 1] = 0;
    for (PCHAR p = title; *p; p++) if (*p == ',' || *p == '"') *p = ' ';
    BOOLEAN hasCd = v->Cd[0] && IsFile(v->Cd), hasFl = v->Floppy[0] && IsFile(v->Floppy);
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, 4096, 'cpIA');
    if (!t) return;
    int n = 0;
    n += _snprintf(t + n, 4096 - n,
        "# Apex Internal PC: made from %s.vpc each time the virtual PC starts\n"
        "config_interface: textconfig\n"
        "display_library: nogui, options=\"title=%s, icon=%s%s\"\n"
        "romimage: file=\"%s/BIOS.BIN\"\n"
        "vgaromimage: file=\"%s/%s\"\n"
        "memory: guest=%u, host=%u\n"
        "cpu: count=1, ips=60000000, reset_on_triple_fault=1%s%s\n"
        "pci: enabled=1, chipset=i440fx%s\n"
        "vga: extension=%s, update_freq=30\n"
        "clock: sync=realtime, time0=local\n"
        "mouse: enabled=0, type=imps2\n"
        "keyboard: type=mf\n"
        "ata0: enabled=1, ioaddr1=0x1f0, ioaddr2=0x3f0, irq=14\n"
        "ata1: enabled=1, ioaddr1=0x170, ioaddr2=0x370, irq=15\n",
        title, title, icon, v->FullScreen ? ", fullscreen" : "", e, e, v->Cirrus ? "VGACIRR.BIN" : "VGABIOS.BIN",
        v->Memory, v->Memory, Oses[v->Os].Cpu ? ", model=" : "", Oses[v->Os].Cpu ? Oses[v->Os].Cpu : "", v->Cirrus ? ", slot1=cirrus" : "", v->Cirrus ? "cirrus" : "vbe");
    if (v->Disk[0]) n += _snprintf(t + n, 4096 - n, "ata0-master: type=disk, path=\"%s\", mode=%s\n", disk, HasExt(v->Disk, L".vhd") ? "vpc" : "flat");
    if (hasCd) n += _snprintf(t + n, 4096 - n, "ata1-master: type=cdrom, path=\"%s\", status=inserted\n", cd);
    if (hasFl) n += _snprintf(t + n, 4096 - n, "floppya: type=1_44, 1_44=\"%s\", status=inserted\n", fl);
    /* where it starts from: the chosen place first, then the others it has */
    PCSTR order[3];
    int k = 0;
    int first = v->Boot;
    if ((first == BOOT_CD && !hasCd) || (first == BOOT_FLOPPY && !hasFl)) first = BOOT_DISK;
    PCSTR names[3] = { "disk", "cdrom", "floppy" };
    BOOLEAN have[3] = { v->Disk[0] != 0, hasCd, hasFl };
    order[k++] = names[first];
    for (int j = 0; j < 3; j++) if (j != first && have[j]) order[k++] = names[j];
    n += _snprintf(t + n, 4096 - n, "boot: %s%s%s%s%s\n", order[0], k > 1 ? ", " : "", k > 1 ? order[1] : "", k > 2 ? ", " : "", k > 2 ? order[2] : "");
    n += _snprintf(t + n, 4096 - n, "log: \"%s\"\npanic: action=fatal\nerror: action=report\ninfo: action=report\ndebug: action=ignore\n", log);
    wcsncpy(leaf, ShLeafName(v->Folder), 90);
    leaf[90] = 0;
    wcscat(leaf, L".bxrc");
    ShJoinPath(wcfg, ARRAYSIZE(wcfg), v->Folder, leaf);
    NTSTATUS st = IoWriteWholeFile(wcfg, t, (ULONG)n);
    ExFreePool(t);
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "The virtual PC couldn't be started.\n\n%s", why);
        ShErrorBox(&IpcWindow, "Apex Internal PC", m);
        return;
    }
    WCHAR exe[300], args[400];
    ShJoinPath(exe, ARRAYSIZE(exe), eng, L"BOCHS.EXE");
    _snwprintf(args, ARRAYSIZE(args), L"-q -f \"%s\"", wcfg);
    st = ShRunProgramFile(exe, args, FALSE);
    if (NT_SUCCESS(st)) {
        strcpy(RunningName, v->Name);
        FindRunning();
        RunIdx = RunningPid ? i : -1;
        _snprintf(Note, sizeof(Note), "\"%s\" is starting. Click in its window to use its mouse; Ctrl+Alt gives the mouse back.", v->Name);
    }
    ShInvalidateWindow(&IpcWindow);
}

static VOID TurnOffAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    FindRunning();
    if (RunningPid) PxTerminateProcess(RunningPid, 0);
    RunningPid = 0;
    RunIdx = -1;
    strcpy(Note, "The virtual PC was turned off.");
    ShInvalidateWindow(&IpcWindow);
}

static VOID TurnOff(VOID)
{
    static PCSTR const b[] = { "Turn Off", "Cancel" };
    CHAR m[240];
    _snprintf(m, sizeof(m), "Turn off \"%s\"?\n\nLike pulling a PC's plug: anything not saved in it is lost. To shut it down properly, use its own Shut Down.", RunningName);
    ShMessageBox(&IpcWindow, "Apex Internal PC", m, MB_ICON_WARNING, b, 2, 1, 1, TurnOffAnswer, NULL);
}

/* ---------------------------------------------------------------- removing one */
static VOID RemoveAnswer(PVOID Ctx, int Button)
{
    LONG i = (LONG)(ULONG_PTR)Ctx;
    if (Button == 2 || i < 0 || i >= (LONG)VpcCount) return;
    VPC *v = &Vpcs[i];
    NTSTATUS st;
    if (Button == 1) st = ShDeleteTree(v->Folder);          /* everything, the hard disk too */
    else {
        /* keep the hard disk: the settings go, the disk stays where it is */
        WCHAR file[300], leaf[100];
        static PCWSTR const ext[] = { L".vpc", L".bxrc", L".log" };
        st = STATUS_SUCCESS;
        for (int k = 0; k < 3; k++) {
            wcsncpy(leaf, ShLeafName(v->Folder), 90);
            leaf[90] = 0;
            wcscat(leaf, ext[k]);
            ShJoinPath(file, ARRAYSIZE(file), v->Folder, leaf);
            ZwDeleteFile(file);
        }
    }
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "The virtual PC couldn't be removed.\n\n%s", why);
        ShErrorBox(&IpcWindow, "Apex Internal PC", m);
    }
    LoadAll();
    ShFilesChanged();
    ShInvalidateWindow(&IpcWindow);
}

static VOID RemoveVpc(LONG i)
{
    if (i < 0 || i >= (LONG)VpcCount) return;
    if (i == RunIdx) { ShErrorBox(&IpcWindow, "Apex Internal PC", "Turn the virtual PC off before you remove it."); return; }
    static PCSTR const b[] = { "Keep its hard disk", "Delete everything", "Cancel" };
    CHAR m[300];
    _snprintf(m, sizeof(m), "Remove \"%s\"?\n\nYou can keep its virtual hard disk (to use with another virtual PC) or delete it too, with everything on it.", Vpcs[i].Name);
    ShMessageBox(&IpcWindow, "Remove Virtual PC", m, MB_ICON_QUESTION, b, 3, 0, 2, RemoveAnswer, (PVOID)(ULONG_PTR)i);
}

/* ================================================================ the wizard and Settings */
enum { P_NAME, P_MEMORY, P_DISK, P_MEDIA, P_DISPLAY, P_DONE, P_COUNT };
static const PCSTR PageTitle[P_COUNT] = { "Name and operating system", "Memory", "Hard disk", "CD and floppy", "Display and startup", "Ready to create" };
enum { DISK_NEW, DISK_EXISTING, DISK_NONE };

static struct {
    BOOLEAN Settings;               /* FALSE: New Virtual PC */
    LONG Index;                     /* Settings: which */
    int Page;
    VPC V;
    SH_EDIT NameEd, MemEd, SizeEd;
    int Focus;                      /* the edit with the caret: 1 name, 2 memory, 3 size */
    int DiskChoice;
    BOOLEAN StartNow;
    CHAR Err[160];
    CHAR Title[64];
} Dl;

static BOOLEAN DlCaret = TRUE;
static ULONGLONG DlBlink;

enum { DE_BACK = EL_FIRST, DE_NEXT, DE_CANCEL, DE_NAME, DE_MEM, DE_MEMDOWN, DE_MEMUP, DE_SIZE,
       DE_DISKNEW, DE_DISKOLD, DE_DISKNONE, DE_DISKBROWSE, DE_CDNONE, DE_CDFILE, DE_CDBROWSE,
       DE_FLNONE, DE_FLFILE, DE_FLBROWSE, DE_BOOT0, DE_BOOT1, DE_BOOT2, DE_VGA, DE_CIRRUS, DE_FULL, DE_STARTNOW,
       DE_NAV = 60, DE_OS = 80 };

#define DL_W 600
#define DL_H 470
#define NAV_W 170

static const int SettingsPages[] = { P_MEMORY, P_DISK, P_MEDIA, P_DISPLAY };
static const int WizardPages[] = { P_NAME, P_MEMORY, P_DISK, P_MEDIA, P_DONE };

static RECT DlBody(RECT c)
{
    LONG x = c.left + (Dl.Settings ? NAV_W + 20 : 28);
    return (RECT){ x, c.top + 90, c.right - 24, c.bottom - 60 };
}
static RECT DlButton(RECT c, int id)
{
    LONG y = c.bottom - 42;
    if (id == DE_CANCEL) return MakeRect(c.right - 104, y, 88, 28);
    if (id == DE_NEXT) return MakeRect(c.right - 200, y, 88, 28);
    return MakeRect(c.right - 296, y, 88, 28);
}
static RECT NavRow(RECT c, int i) { return MakeRect(c.left + 8, c.top + 90 + i * 34, NAV_W - 16, 30); }
static RECT OsRow(RECT b, int i) { return MakeRect(b.left, b.top + 76 + i * 33, b.right - b.left, 30); }
static RECT Radio(RECT b, LONG y) { return MakeRect(b.left, b.top + y, b.right - b.left, 24); }

/* the rectangles of each page's controls, in the body */
static RECT Ctl(RECT c, int id)
{
    RECT b = DlBody(c);
    switch (id) {
    case DE_NAME: return MakeRect(b.left, b.top + 24, 300, 26);
    case DE_MEM: return MakeRect(b.left, b.top + 46, 110, 26);
    case DE_MEMDOWN: return MakeRect(b.left + 118, b.top + 46, 30, 26);
    case DE_MEMUP: return MakeRect(b.left + 152, b.top + 46, 30, 26);
    case DE_DISKNEW: return Radio(b, 0);
    case DE_SIZE: return MakeRect(b.left + 26, b.top + 52, 80, 26);
    case DE_DISKOLD: return Radio(b, 100);
    case DE_DISKBROWSE: return MakeRect(b.left + 26, b.top + 152, 96, 26);
    case DE_DISKNONE: return Radio(b, 200);
    case DE_CDNONE: return Radio(b, 22);
    case DE_CDFILE: return Radio(b, 48);
    case DE_CDBROWSE: return MakeRect(b.left + 26, b.top + 98, 96, 26);
    case DE_FLNONE: return Radio(b, 156);
    case DE_FLFILE: return Radio(b, 182);
    case DE_FLBROWSE: return MakeRect(b.left + 26, b.top + 232, 96, 26);
    case DE_VGA: return Radio(b, 22);
    case DE_CIRRUS: return Radio(b, 72);
    case DE_FULL: return Radio(b, 160);
    case DE_BOOT0: case DE_BOOT1: case DE_BOOT2: return MakeRect(b.left + (id - DE_BOOT0) * 110, b.top + 214, 104, 24);
    case DE_STARTNOW: return Radio(b, 226);
    }
    return MakeRect(0, 0, 0, 0);
}

static const int PageCtls[P_COUNT][10] = {
    [P_NAME] = { DE_NAME, 0 },
    [P_MEMORY] = { DE_MEM, DE_MEMDOWN, DE_MEMUP, 0 },
    [P_DISK] = { DE_DISKNEW, DE_SIZE, DE_DISKOLD, DE_DISKBROWSE, DE_DISKNONE, 0 },
    [P_MEDIA] = { DE_CDNONE, DE_CDFILE, DE_CDBROWSE, DE_FLNONE, DE_FLFILE, DE_FLBROWSE, 0 },
    [P_DISPLAY] = { DE_VGA, DE_CIRRUS, DE_FULL, DE_BOOT0, DE_BOOT1, DE_BOOT2, 0 },
    [P_DONE] = { DE_STARTNOW, 0 },
};

static ULONG HostMemoryLimit(VOID)
{
    ULONG mb = MmStatistics.TotalPages / 256;
    ULONG lim = mb > 256 ? mb - 192 : mb / 2;               /* ApexOS keeps some for itself */
    return CLAMP(lim, 16u, (ULONG)MAX_MEMORY);
}

static VOID DlSyncEdits(VOID)
{
    CHAR b[32];
    _snprintf(b, sizeof(b), "%u", Dl.V.Memory);
    ShEditSet(&Dl.MemEd, b, FALSE);
}

static VOID SetOs(int Os)
{
    Dl.V.Os = Os;
    Dl.V.Memory = MIN(Oses[Os].Memory, HostMemoryLimit());
    Dl.V.Cirrus = Oses[Os].Cirrus;
    CHAR b[32];
    _snprintf(b, sizeof(b), "%u", Oses[Os].DiskGB);
    ShEditSet(&Dl.SizeEd, b, FALSE);
    DlSyncEdits();
}

static BOOLEAN NameOk(PCSTR n, PCHAR Why, ULONG Size)
{
    while (*n == ' ') n++;
    if (!*n) { _snprintf(Why, Size, "Type a name for the virtual PC."); return FALSE; }
    for (PCSTR p = n; *p; p++)
        if (strchr("\\/:*?\"<>|,", *p)) { _snprintf(Why, Size, "A name can't have any of these: \\ / : * ? \" < > | ,"); return FALSE; }
    for (ULONG i = 0; i < VpcCount; i++)
        if (!_stricmp(Vpcs[i].Name, n)) { _snprintf(Why, Size, "There is already a virtual PC called \"%s\".", n); return FALSE; }
    WCHAR home[260], w[80], f[300];
    if (HomeFolder(home, ARRAYSIZE(home), FALSE)) {
        ShUtf8ToUtf16(w, ARRAYSIZE(w), n, (ULONG)strlen(n));
        ShJoinPath(f, ARRAYSIZE(f), home, w);
        HANDLE h;
        if (NT_SUCCESS(ZwOpenFile(&h, f, 0))) { ZwClose(h); _snprintf(Why, Size, "There is already a folder called \"%s\" in Apex Internal PC's folder.", n); return FALSE; }
    }
    return TRUE;
}

/* the page's values: TRUE when they can be used */
static BOOLEAN DlValidate(int Page)
{
    Dl.Err[0] = 0;
    if (Page == P_NAME) return NameOk(Dl.NameEd.Text, Dl.Err, sizeof(Dl.Err));
    if (Page == P_MEMORY) {
        int m = Num(Dl.MemEd.Text);
        ULONG lim = HostMemoryLimit();
        if (m < 4 || (ULONG)m > lim) { _snprintf(Dl.Err, sizeof(Dl.Err), "The memory has to be between 4 MB and %u MB.", lim); return FALSE; }
        Dl.V.Memory = (ULONG)m;
    }
    if (Page == P_DISK) {
        if (Dl.DiskChoice == DISK_NEW) {
            int g = Num(Dl.SizeEd.Text);
            if (g < 1 || g > 127) { strcpy(Dl.Err, "A new hard disk can be from 1 GB to 127 GB."); return FALSE; }
        } else if (Dl.DiskChoice == DISK_EXISTING && !Dl.V.Disk[0]) { strcpy(Dl.Err, "Click Browse to pick the virtual hard disk (.vhd or .img)."); return FALSE; }
    }
    if (Page == P_MEDIA) {
        if (Dl.V.Boot == BOOT_CD && !Dl.V.Cd[0]) Dl.V.Boot = BOOT_DISK;
        if (Dl.V.Boot == BOOT_FLOPPY && !Dl.V.Floppy[0]) Dl.V.Boot = BOOT_DISK;
    }
    return TRUE;
}

static const int *DlPages(int *Count)
{
    if (Dl.Settings) { *Count = ARRAYSIZE(SettingsPages); return SettingsPages; }
    *Count = ARRAYSIZE(WizardPages);
    return WizardPages;
}

static int DlPageIndex(VOID)
{
    int n;
    const int *p = DlPages(&n);
    for (int i = 0; i < n; i++) if (p[i] == Dl.Page) return i;
    return 0;
}

static VOID DlClose(VOID) { ShCloseWindow(&IpcDlgWindow); }

static VOID DlFinish(VOID)
{
    if (Dl.Settings) {
        for (int i = 0; i < (int)ARRAYSIZE(SettingsPages); i++)
            if (!DlValidate(SettingsPages[i])) { Dl.Page = SettingsPages[i]; ShInvalidateWindow(&IpcDlgWindow); return; }
    }
    VPC *v = &Dl.V;
    NTSTATUS st = STATUS_SUCCESS;
    if (!Dl.Settings) {
        CHAR n[64];
        PCSTR s = Dl.NameEd.Text;
        while (*s == ' ') s++;
        strncpy(n, s, sizeof(n) - 1);
        n[sizeof(n) - 1] = 0;
        for (SIZE_T k = strlen(n); k && n[k - 1] == ' '; k--) n[k - 1] = 0;
        strcpy(v->Name, n);
        WCHAR home[260], w[80];
        if (!HomeFolder(home, ARRAYSIZE(home), TRUE)) st = STATUS_OBJECT_PATH_NOT_FOUND;
        ShUtf8ToUtf16(w, ARRAYSIZE(w), n, (ULONG)strlen(n));
        ShJoinPath(v->Folder, ARRAYSIZE(v->Folder), home, w);
        if (NT_SUCCESS(st)) st = ZipMakeFolders(v->Folder, TRUE);
    }
    if (NT_SUCCESS(st) && Dl.DiskChoice == DISK_NEW) {
        WCHAR leaf[100];
        wcsncpy(leaf, ShLeafName(v->Folder), 90);
        leaf[90] = 0;
        wcscat(leaf, L".vhd");
        WCHAR p[300];
        ShJoinPath(p, ARRAYSIZE(p), v->Folder, leaf);
        /* Settings: a new disk where there is one already gets a number */
        for (int k = 2; IsFile(p) && k < 100; k++) {
            WCHAR l2[110];
            _snwprintf(l2, ARRAYSIZE(l2), L"%s %d.vhd", ShLeafName(v->Folder), k);
            ShJoinPath(p, ARRAYSIZE(p), v->Folder, l2);
        }
        st = CreateVhd(p, (ULONG)Num(Dl.SizeEd.Text));
        if (NT_SUCCESS(st)) wcscpy(v->Disk, p);
    }
    if (Dl.DiskChoice == DISK_NONE) v->Disk[0] = 0;
    if (NT_SUCCESS(st)) st = SaveVpc(v);
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "The virtual PC couldn't be %s.\n\n%s", Dl.Settings ? "changed" : "made", why);
        ShErrorBox(&IpcDlgWindow, "Apex Internal PC", m);
        return;
    }
    BOOLEAN start = !Dl.Settings && Dl.StartNow;
    CHAR name[64];
    strcpy(name, v->Name);
    DlClose();
    LoadAll();
    for (ULONG i = 0; i < VpcCount; i++) if (!_stricmp(Vpcs[i].Name, name)) Sel = (LONG)i;
    if (!Dl.Settings) _snprintf(Note, sizeof(Note), "\"%s\" is ready.", name);
    else _snprintf(Note, sizeof(Note), "The settings of \"%s\" were saved.%s", name, RunIdx == Sel ? " They take effect the next time it starts." : "");
    ShFilesChanged();
    ShInvalidateWindow(&IpcWindow);
    if (start) StartVpc(Sel);
}

static VOID DlOpen(BOOLEAN Settings, LONG Index)
{
    memset(&Dl, 0, sizeof(Dl));
    Dl.Settings = Settings;
    Dl.Index = Index;
    Dl.StartNow = TRUE;
    if (Settings) {
        Dl.V = Vpcs[Index];
        Dl.Page = P_MEMORY;
        Dl.DiskChoice = Dl.V.Disk[0] ? DISK_EXISTING : DISK_NONE;
        _snprintf(Dl.Title, sizeof(Dl.Title), "%s Settings", Dl.V.Name);
        ShEditSet(&Dl.SizeEd, "8", FALSE);
        DlSyncEdits();
        Dl.Focus = 2;
    } else {
        Dl.Page = P_NAME;
        Dl.DiskChoice = DISK_NEW;
        strcpy(Dl.Title, "New Virtual PC");
        CHAR n[64];
        strcpy(n, "My Virtual PC");
        for (int k = 2; k < 100; k++) {
            CHAR why[160];
            if (NameOk(n, why, sizeof(why))) break;
            _snprintf(n, sizeof(n), "My Virtual PC %d", k);
        }
        ShEditSet(&Dl.NameEd, n, TRUE);
        SetOs(OS_APEXOS);
        Dl.V.Boot = BOOT_CD;
        Dl.Focus = 1;
    }
    IpcDlgWindow.Title = Dl.Title;
    RECT wa = ShWorkArea(), o = IpcWindow.Open ? IpcWindow.Rect : wa;
    LONG W = DL_W + 2 * FRAME, H = DL_H + TITLE_H + FRAME;
    LONG x = CLAMP((o.left + o.right - W) / 2, 0, wa.right - W), y = CLAMP((o.top + o.bottom - H) / 2, 0, wa.bottom - H);
    IpcDlgWindow.Rect = MakeRect(x, y, W, H);
    IpcDlgWindow.Owner = &IpcWindow;
    IpcWindow.ModalChild = &IpcDlgWindow;
    DlCaret = TRUE;
    DlBlink = ShTicks();
    ShOpenWindow(&IpcDlgWindow);
}

/* ---------------------------------------------------------------- painting the dialog */
static VOID DrawRadio(PSURFACE s, RECT r, PCSTR Text, BOOLEAN On, BOOLEAN Hot)
{
    LONG cx = r.left + 8, cy = r.top + 12;
    GdiRoundRect(s, MakeRect(cx - 7, cy - 7, 15, 15), 7, Hot ? RGB(232, 242, 252) : RGB(255, 255, 255), Hot ? RGB(60, 127, 177) : RGB(140, 150, 162));
    if (On) GdiRoundRect(s, MakeRect(cx - 3, cy - 3, 7, 7), 3, ShColors.Accent, ShColors.Accent);
    FontDraw(s, On ? Apxw.FontUiBold : Apxw.FontUi, r.left + 24, r.top + 16, Text, RGB(20, 24, 30));
}

static VOID PathLine(PSURFACE s, LONG x, LONG y, LONG w, PCWSTR Path, PCSTR Empty)
{
    CHAR b[300];
    if (Path[0]) ShUtf16ToUtf8(b, sizeof(b), Path, (ULONG)wcslen(Path));
    else strcpy(b, Empty);
    FontDrawFit(s, Apxw.FontUi, x, y, b, Path[0] ? RGB(40, 50, 64) : RGB(140, 148, 158), w);
}

static VOID DlPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    /* the header band */
    RECT hb = MakeRect(c.left, c.top, c.right - c.left, 76);
    GdiGradientRect(s, hb, RGB(244, 248, 253), RGB(226, 236, 248));
    GdiFillRect(s, MakeRect(hb.left, hb.bottom - 1, hb.right - hb.left, 1), RGB(196, 210, 228));
    if (ShIcons.Vpc) GdiDrawImage(s, ShIcons.Vpc, c.right - 66, c.top + 14, 255);
    FontDraw(s, Apxw.FontDisplay ? Apxw.FontDisplay : Apxw.FontUiBold, c.left + 24, c.top + 40, PageTitle[Dl.Page], ShColors.Heading);
    int n;
    const int *pages = DlPages(&n);
    CHAR sub[96];
    if (Dl.Settings) _snprintf(sub, sizeof(sub), "Settings of %s", Dl.V.Name);
    else _snprintf(sub, sizeof(sub), "New Virtual PC - step %d of %d", DlPageIndex() + 1, n);
    FontDraw(s, Apxw.FontUi, c.left + 26, c.top + 64, sub, RGB(80, 96, 116));
    if (Dl.Settings) {
        GdiFillRect(s, MakeRect(c.left, hb.bottom, NAV_W, c.bottom - 50 - hb.bottom), RGB(243, 246, 250));
        GdiFillRect(s, MakeRect(c.left + NAV_W, hb.bottom, 1, c.bottom - 50 - hb.bottom), RGB(220, 226, 234));
        for (int i = 0; i < n; i++) {
            RECT r = NavRow(c, i);
            ShDrawSelection(s, r, pages[i] == Dl.Page, w->Hot == DE_NAV + i);
            FontDraw(s, pages[i] == Dl.Page ? Apxw.FontUiBold : Apxw.FontUi, r.left + 10, r.top + 20, PageTitle[pages[i]], RGB(20, 30, 44));
        }
    }
    RECT b = DlBody(c);
    ULONG ink = RGB(20, 24, 30), soft = RGB(96, 106, 118);
    LONG bw = b.right - b.left;
    CHAR t[200];
    switch (Dl.Page) {
    case P_NAME:
        FontDraw(s, Apxw.FontUi, b.left, b.top + 14, "Name of the virtual PC:", ink);
        ShEditPaint(s, Ctl(c, DE_NAME), &Dl.NameEd, ShIsActive(w) && Dl.Focus == 1, DlCaret);
        FontDraw(s, Apxw.FontUi, b.left, b.top + 70, "The operating system you'll put on it:", ink);
        for (int i = 0; i < OS_COUNT; i++) {
            RECT r = OsRow(b, i);
            int os = OsOrder[i];
            ShDrawSelection(s, r, Dl.V.Os == os, w->Hot == DE_OS + i);
            DrawRadio(s, MakeRect(r.left + 4, r.top + 3, 200, 24), Oses[os].Name, Dl.V.Os == os, FALSE);
            FontDrawFit(s, Apxw.FontUi, r.left + 220, r.top + 19, Oses[os].Hint, soft, r.right - r.left - 228);
        }
        break;
    case P_MEMORY:
        ShDrawWrapped(s, Apxw.FontUi, b.left, b.top + 14, bw, "How much of this computer's memory the virtual PC has while it runs:", ink, 2);
        ShEditPaint(s, Ctl(c, DE_MEM), &Dl.MemEd, ShIsActive(w) && Dl.Focus == 2, DlCaret);
        ShDrawButton(s, Ctl(c, DE_MEMDOWN), "-", w->Hot == DE_MEMDOWN, w->Pressed == DE_MEMDOWN);
        ShDrawButton(s, Ctl(c, DE_MEMUP), "+", w->Hot == DE_MEMUP, w->Pressed == DE_MEMUP);
        FontDraw(s, Apxw.FontUi, b.left + 192, b.top + 64, "MB", ink);
        _snprintf(t, sizeof(t), "Recommended for %s: %u MB.", Oses[Dl.V.Os].Name, Oses[Dl.V.Os].Memory);
        FontDraw(s, Apxw.FontUi, b.left, b.top + 106, t, soft);
        _snprintf(t, sizeof(t), "This computer has %u MB; a virtual PC can have up to %u MB of it.", MmStatistics.TotalPages / 256, HostMemoryLimit());
        FontDraw(s, Apxw.FontUi, b.left, b.top + 128, t, soft);
        ShDrawWrapped(s, Apxw.FontUi, b.left, b.top + 166, bw,
                      "The memory is taken when the virtual PC starts and given back when it's turned off. Giving it more than it needs only makes this computer slower.", soft, 4);
        break;
    case P_DISK: {
        DrawRadio(s, Ctl(c, DE_DISKNEW), Dl.Settings ? "Make a new, empty virtual hard disk for it" : "Make a new virtual hard disk", Dl.DiskChoice == DISK_NEW, w->Hot == DE_DISKNEW);
        if (Dl.DiskChoice == DISK_NEW) {
            ShEditPaint(s, Ctl(c, DE_SIZE), &Dl.SizeEd, ShIsActive(w) && Dl.Focus == 3, DlCaret);
            FontDraw(s, Apxw.FontUi, b.left + 114, b.top + 70, "GB at most. It starts small and grows as the virtual PC fills it.", soft);
        } else FontDraw(s, Apxw.FontUi, b.left + 26, b.top + 44, "A dynamically expanding .vhd, in the virtual PC's folder", soft);
        DrawRadio(s, Ctl(c, DE_DISKOLD), "Use a virtual hard disk you have (.vhd or .img)", Dl.DiskChoice == DISK_EXISTING, w->Hot == DE_DISKOLD);
        if (Dl.DiskChoice == DISK_EXISTING) {
            PathLine(s, b.left + 26, b.top + 142, bw - 30, Dl.V.Disk, "None picked yet");
            ShDrawButton(s, Ctl(c, DE_DISKBROWSE), "Browse...", w->Hot == DE_DISKBROWSE, w->Pressed == DE_DISKBROWSE);
            if (Dl.V.Disk[0]) {
                CHAR sz[32];
                ShFormatSize(sz, sizeof(sz), FileSize(Dl.V.Disk));
                _snprintf(t, sizeof(t), "%s on this computer's disk", sz);
                FontDraw(s, Apxw.FontUi, b.left + 132, b.top + 170, t, soft);
            }
        }
        DrawRadio(s, Ctl(c, DE_DISKNONE), "No hard disk (it starts from a CD or a floppy)", Dl.DiskChoice == DISK_NONE, w->Hot == DE_DISKNONE);
        break;
    }
    case P_MEDIA:
        FontDraw(s, Apxw.FontUiBold, b.left, b.top + 12, "CD/DVD drive", ink);
        DrawRadio(s, Ctl(c, DE_CDNONE), "Empty", !Dl.V.Cd[0], w->Hot == DE_CDNONE);
        DrawRadio(s, Ctl(c, DE_CDFILE), "A CD or DVD image (.iso):", Dl.V.Cd[0] != 0, w->Hot == DE_CDFILE);
        PathLine(s, b.left + 214, b.top + 64, bw - 216, Dl.V.Cd, "");
        ShDrawButton(s, Ctl(c, DE_CDBROWSE), "Browse...", w->Hot == DE_CDBROWSE, w->Pressed == DE_CDBROWSE);
        FontDraw(s, Apxw.FontUiBold, b.left, b.top + 146, "Floppy drive", ink);
        DrawRadio(s, Ctl(c, DE_FLNONE), "Empty", !Dl.V.Floppy[0], w->Hot == DE_FLNONE);
        DrawRadio(s, Ctl(c, DE_FLFILE), "A floppy disk image (.img):", Dl.V.Floppy[0] != 0, w->Hot == DE_FLFILE);
        PathLine(s, b.left + 214, b.top + 198, bw - 216, Dl.V.Floppy, "");
        ShDrawButton(s, Ctl(c, DE_FLBROWSE), "Browse...", w->Hot == DE_FLBROWSE, w->Pressed == DE_FLBROWSE);
        if (!Dl.Settings) {
            ShDrawWrapped(s, Apxw.FontUi, b.left, b.top + 276, bw,
                          "To install an operating system, put its setup disc here as an .iso: the virtual PC starts from it while its hard disk is empty.", soft, 3);
        }
        break;
    case P_DISPLAY:
        FontDraw(s, Apxw.FontUiBold, b.left, b.top + 12, "Display adapter", ink);
        DrawRadio(s, Ctl(c, DE_VGA), "Standard VGA with VESA modes", !Dl.V.Cirrus, w->Hot == DE_VGA);
        FontDraw(s, Apxw.FontUi, b.left + 24, b.top + 62, "For ApexOS 2003, Linux and DOS", soft);
        DrawRadio(s, Ctl(c, DE_CIRRUS), "Cirrus Logic GD5446", Dl.V.Cirrus, w->Hot == DE_CIRRUS);
        FontDraw(s, Apxw.FontUi, b.left + 24, b.top + 112, "For Windows 95 to XP and NT 4.0, which have a driver for it", soft);
        FontDraw(s, Apxw.FontUiBold, b.left, b.top + 150, "Window", ink);
        ShDrawCheckbox(s, b.left + 2, b.top + 165, Dl.V.FullScreen, w->Hot == DE_FULL);
        FontDraw(s, Apxw.FontUi, b.left + 24, b.top + 176, "Start in full screen", ink);
        FontDraw(s, Apxw.FontUiBold, b.left, b.top + 204, "Start from", ink);
        for (int i = 0; i < 3; i++) {
            RECT r = Ctl(c, DE_BOOT0 + i);
            r.top += 6;
            DrawRadio(s, r, BootNames[i], Dl.V.Boot == i, w->Hot == DE_BOOT0 + i);
        }
        break;
    case P_DONE: {
        LONG y = b.top + 14;
        FontDraw(s, Apxw.FontUi, b.left, y, "Click Finish to make this virtual PC:", ink);
        y += 30;
        CHAR v[200];
        PCSTR k[6] = { "Name", "Operating system", "Memory", "Hard disk", "CD/DVD", "Floppy" };
        for (int i = 0; i < 6; i++) {
            switch (i) {
            case 0: { PCSTR p = Dl.NameEd.Text; while (*p == ' ') p++; strncpy(v, p, sizeof(v) - 1); v[sizeof(v) - 1] = 0; break; }
            case 1: strcpy(v, Oses[Dl.V.Os].Name); break;
            case 2: _snprintf(v, sizeof(v), "%u MB", Dl.V.Memory); break;
            case 3:
                if (Dl.DiskChoice == DISK_NEW) _snprintf(v, sizeof(v), "A new %d GB dynamically expanding .vhd", Num(Dl.SizeEd.Text));
                else if (Dl.DiskChoice == DISK_NONE) strcpy(v, "None");
                else ShUtf16ToUtf8(v, sizeof(v), ShLeafName(Dl.V.Disk), (ULONG)wcslen(ShLeafName(Dl.V.Disk)));
                break;
            case 4: if (Dl.V.Cd[0]) ShUtf16ToUtf8(v, sizeof(v), ShLeafName(Dl.V.Cd), (ULONG)wcslen(ShLeafName(Dl.V.Cd))); else strcpy(v, "Empty"); break;
            case 5: if (Dl.V.Floppy[0]) ShUtf16ToUtf8(v, sizeof(v), ShLeafName(Dl.V.Floppy), (ULONG)wcslen(ShLeafName(Dl.V.Floppy))); else strcpy(v, "Empty"); break;
            }
            FontDraw(s, Apxw.FontUi, b.left + 10, y, k[i], soft);
            FontDrawFit(s, Apxw.FontUiBold, b.left + 150, y, v, ink, bw - 150);
            y += 24;
        }
        RECT ck = Ctl(c, DE_STARTNOW);
        ShDrawCheckbox(s, ck.left + 2, ck.top + 4, Dl.StartNow, w->Hot == DE_STARTNOW);
        FontDraw(s, Apxw.FontUi, ck.left + 24, ck.top + 15, "Start the virtual PC when I click Finish", ink);
        break;
    }
    }
    if (Dl.Err[0]) {
        GdiFillRect(s, MakeRect(b.left, b.bottom - 30, bw, 26), RGB(253, 240, 236));
        FontDrawFit(s, Apxw.FontUi, b.left + 8, b.bottom - 12, Dl.Err, RGB(170, 40, 30), bw - 16);
    }
    /* the buttons */
    RECT f = { c.left, c.bottom - 54, c.right, c.bottom };
    GdiFillRect(s, f, RGB(240, 242, 245));
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(220, 224, 230));
    int idx = DlPageIndex();
    if (!Dl.Settings) {
        if (idx > 0) ShDrawButton(s, DlButton(c, DE_BACK), "< Back", w->Hot == DE_BACK, w->Pressed == DE_BACK);
        ShDrawButton(s, DlButton(c, DE_NEXT), idx == n - 1 ? "Finish" : "Next >", TRUE, w->Pressed == DE_NEXT);
    } else ShDrawButton(s, DlButton(c, DE_NEXT), "OK", TRUE, w->Pressed == DE_NEXT);
    ShDrawButton(s, DlButton(c, DE_CANCEL), "Cancel", w->Hot == DE_CANCEL, w->Pressed == DE_CANCEL);
}

static int DlHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = DE_BACK; id <= DE_CANCEL; id++) {
        if (id == DE_BACK && (Dl.Settings || DlPageIndex() == 0)) continue;
        r = DlButton(c, id);
        if (PtInRect(&r, x, y)) return id;
    }
    int n;
    const int *pages = DlPages(&n);
    if (Dl.Settings) for (int i = 0; i < n; i++) { r = NavRow(c, i); if (PtInRect(&r, x, y)) return DE_NAV + i; }
    UNREFERENCED_PARAMETER(pages);
    if (Dl.Page == P_NAME) {
        RECT b = DlBody(c);
        for (int i = 0; i < OS_COUNT; i++) { r = OsRow(b, i); if (PtInRect(&r, x, y)) return DE_OS + i; }
    }
    for (const int *k = PageCtls[Dl.Page]; *k; k++) {
        if (*k == DE_SIZE && Dl.DiskChoice != DISK_NEW) continue;
        if (*k == DE_DISKBROWSE && Dl.DiskChoice != DISK_EXISTING) continue;
        r = Ctl(c, *k);
        if (*k == DE_DISKNEW || *k == DE_DISKOLD || *k == DE_DISKNONE || *k == DE_CDNONE || *k == DE_CDFILE || *k == DE_FLNONE ||
            *k == DE_FLFILE || *k == DE_VGA || *k == DE_CIRRUS || *k == DE_FULL || *k == DE_STARTNOW) r.right = r.left + 380;
        if (PtInRect(&r, x, y)) return *k;
    }
    return 0;
}

static SH_EDIT *FocusEdit(VOID) { return Dl.Focus == 1 ? &Dl.NameEd : Dl.Focus == 2 ? &Dl.MemEd : Dl.Focus == 3 ? &Dl.SizeEd : NULL; }

static VOID PickedDisk(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { wcsncpy(Dl.V.Disk, Path, 259); Dl.DiskChoice = DISK_EXISTING; Dl.Err[0] = 0; } ShInvalidateWindow(&IpcDlgWindow); }
static VOID PickedCd(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { wcsncpy(Dl.V.Cd, Path, 259); if (!Dl.Settings) Dl.V.Boot = BOOT_CD; } ShInvalidateWindow(&IpcDlgWindow); }
static VOID PickedFloppy(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) wcsncpy(Dl.V.Floppy, Path, 259); ShInvalidateWindow(&IpcDlgWindow); }

static VOID Browse(int What)
{
    WCHAR d[260], cur[260];
    PCWSTR have = What == 0 ? Dl.V.Disk : What == 1 ? Dl.V.Cd : Dl.V.Floppy;
    if (have[0]) {
        wcsncpy(cur, have, 259);
        cur[259] = 0;
        PWCHAR s = wcsrchr(cur, L'\\');
        if (s) *s = 0;
        wcscpy(d, cur);
    } else if (!ShGetUserFolder(What == 0 ? L"Documents" : L"Downloads", d, ARRAYSIZE(d), FALSE)) wcscpy(d, L"C:\\");
    if (What == 0) ShFileDialogEx(&IpcDlgWindow, FALSE, "Pick a Virtual Hard Disk", d, NULL, NULL, "Virtual hard disks (.vhd, .img)", PickedDisk, NULL);
    else if (What == 1) ShFileDialogEx(&IpcDlgWindow, FALSE, "Pick a CD or DVD Image", d, NULL, NULL, "CD and DVD images (.iso)", PickedCd, NULL);
    else ShFileDialogEx(&IpcDlgWindow, FALSE, "Pick a Floppy Disk Image", d, NULL, NULL, "Floppy disk images (.img, .ima, .flp)", PickedFloppy, NULL);
}

static VOID DlGo(int Delta)
{
    int n;
    const int *p = DlPages(&n);
    int i = DlPageIndex();
    if (Delta > 0 && !DlValidate(Dl.Page)) { ShInvalidateWindow(&IpcDlgWindow); return; }
    if (Delta > 0 && i == n - 1) { DlFinish(); return; }
    i = CLAMP(i + Delta, 0, n - 1);
    Dl.Page = p[i];
    Dl.Err[0] = 0;
    Dl.Focus = Dl.Page == P_NAME ? 1 : Dl.Page == P_MEMORY ? 2 : Dl.Page == P_DISK && Dl.DiskChoice == DISK_NEW ? 3 : 0;
    if (Dl.Focus) FocusEdit()->AllSelected = TRUE;
    ShInvalidateWindow(&IpcDlgWindow);
}

static VOID MemStep(int Dir)
{
    static const ULONG steps[] = { 4, 8, 16, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024 };
    ULONG m = (ULONG)MAX(Num(Dl.MemEd.Text), 0), lim = HostMemoryLimit(), pick = m;
    if (Dir > 0) { for (ULONG i = 0; i < ARRAYSIZE(steps); i++) if (steps[i] > m) { pick = steps[i]; break; } }
    else { for (LONG i = ARRAYSIZE(steps) - 1; i >= 0; i--) if (steps[i] < m) { pick = steps[i]; break; } }
    Dl.V.Memory = CLAMP(pick, 4u, lim);
    DlSyncEdits();
}

static VOID DlClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id >= DE_OS && id < DE_OS + OS_COUNT) { SetOs(OsOrder[id - DE_OS]); if (Dbl) DlGo(1); }
    else if (id >= DE_NAV && id < DE_NAV + 10) {
        int n;
        const int *p = DlPages(&n);
        if (DlValidate(Dl.Page) && id - DE_NAV < n) { Dl.Page = p[id - DE_NAV]; Dl.Focus = Dl.Page == P_MEMORY ? 2 : 0; }
    }
    else switch (id) {
    case DE_BACK: DlGo(-1); return;
    case DE_NEXT: if (Dl.Settings) DlFinish(); else DlGo(1); return;
    case DE_CANCEL: DlClose(); return;
    case DE_NAME: Dl.Focus = 1; ShEditClick(&Dl.NameEd, Ctl(c, DE_NAME), x); break;
    case DE_MEM: Dl.Focus = 2; ShEditClick(&Dl.MemEd, Ctl(c, DE_MEM), x); break;
    case DE_SIZE: Dl.Focus = 3; ShEditClick(&Dl.SizeEd, Ctl(c, DE_SIZE), x); break;
    case DE_MEMDOWN: MemStep(-1); break;
    case DE_MEMUP: MemStep(1); break;
    case DE_DISKNEW: Dl.DiskChoice = DISK_NEW; Dl.Focus = 3; Dl.SizeEd.AllSelected = TRUE; break;
    case DE_DISKOLD: Dl.DiskChoice = DISK_EXISTING; Dl.Focus = 0; if (!Dl.V.Disk[0]) Browse(0); break;
    case DE_DISKNONE: Dl.DiskChoice = DISK_NONE; Dl.Focus = 0; break;
    case DE_DISKBROWSE: Browse(0); break;
    case DE_CDNONE: Dl.V.Cd[0] = 0; if (Dl.V.Boot == BOOT_CD) Dl.V.Boot = BOOT_DISK; break;
    case DE_CDFILE: case DE_CDBROWSE: Browse(1); break;
    case DE_FLNONE: Dl.V.Floppy[0] = 0; if (Dl.V.Boot == BOOT_FLOPPY) Dl.V.Boot = BOOT_DISK; break;
    case DE_FLFILE: case DE_FLBROWSE: Browse(2); break;
    case DE_VGA: Dl.V.Cirrus = FALSE; break;
    case DE_CIRRUS: Dl.V.Cirrus = TRUE; break;
    case DE_FULL: Dl.V.FullScreen = !Dl.V.FullScreen; break;
    case DE_BOOT0: Dl.V.Boot = BOOT_DISK; break;
    case DE_BOOT1: if (Dl.V.Cd[0]) Dl.V.Boot = BOOT_CD; else strcpy(Dl.Err, "Put a CD image in the CD drive first (CD and floppy)."); break;
    case DE_BOOT2: if (Dl.V.Floppy[0]) Dl.V.Boot = BOOT_FLOPPY; else strcpy(Dl.Err, "Put a floppy image in the floppy drive first (CD and floppy)."); break;
    case DE_STARTNOW: Dl.StartNow = !Dl.StartNow; break;
    }
    DlCaret = TRUE;
    DlBlink = ShTicks();
    ShInvalidateWindow(w);
}

static VOID DlKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { DlClose(); return; }
    if (k->Code == 0x1C) { if (Dl.Settings) DlFinish(); else DlGo(1); return; }
    SH_EDIT *e = FocusEdit();
    if (e && ShEditKey(e, k)) {
        DlCaret = TRUE;
        DlBlink = ShTicks();
        Dl.Err[0] = 0;
        if (e == &Dl.MemEd) { int m = Num(e->Text); if (m > 0) Dl.V.Memory = (ULONG)m; }
    }
    ShInvalidateWindow(w);
}

static VOID DlTick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (now - DlBlink < 530 || !FocusEdit()) return;
    DlBlink = now;
    DlCaret = !DlCaret;
    if (ShIsActive(w)) ShInvalidateWindow(w);
}

static BOOLEAN DlQueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return TRUE; }

/* ================================================================ the console */
enum { IE_NEW = EL_FIRST, IE_START, IE_SETTINGS, IE_REMOVE, IE_OFF, IE_EMPTYNEW, IE_BIGSTART, IE_ROW = 100 };
enum { IC_START = 1, IC_SETTINGS, IC_REMOVE, IC_OFF, IC_FOLDER };
#define TB_H    70
#define ROW_H   56
#define STAT_H  24
#define INFO_W  290

static RECT TbButton(RECT c, int id) { return MakeRect(c.left + 8 + (id - IE_NEW) * 78, c.top + 6, 74, TB_H - 12); }
static RECT ListRect(RECT c) { return (RECT){ c.left, c.top + TB_H, c.right - INFO_W, c.bottom - STAT_H }; }
static RECT InfoRect(RECT c) { return (RECT){ c.right - INFO_W, c.top + TB_H, c.right, c.bottom - STAT_H }; }
static RECT BigStart(RECT c) { RECT i = InfoRect(c); return MakeRect(i.left + 20, i.bottom - 50, i.right - i.left - 40, 32); }
static RECT EmptyNew(RECT c) { RECT l = ListRect(c); LONG cx = (l.left + l.right) / 2; return MakeRect(cx - 100, (l.top + l.bottom) / 2 + 30, 200, 32); }
static LONG Rows(RECT c) { RECT l = ListRect(c); return MAX(1, (l.bottom - l.top - 8) / ROW_H); }

static BOOLEAN Enabled(int id)
{
    BOOLEAN sel = Sel >= 0 && Sel < (LONG)VpcCount;
    switch (id) {
    case IE_NEW: return TRUE;
    case IE_START: return sel && Sel != RunIdx && !RunningPid;
    case IE_SETTINGS: return sel;
    case IE_REMOVE: return sel && Sel != RunIdx;
    case IE_OFF: return RunningPid != 0;
    }
    return FALSE;
}

static VOID Glyph(PSURFACE s, LONG x, LONG y, ULONG Color, int Kind)
{
    /* a round badge: 0 new (+), 1 start (a triangle), 2 off (a square) */
    GdiRoundRect(s, MakeRect(x, y, 16, 16), 8, Color, ShMix(Color, RGB(0, 0, 0), 60));
    if (Kind == 0) { GdiFillRect(s, MakeRect(x + 4, y + 7, 8, 2), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(x + 7, y + 4, 2, 8), RGB(255, 255, 255)); }
    else if (Kind == 1) { for (int i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + 6 + i, y + 4 + i, 1, 8 - 2 * i), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(x + 6, y + 4, 1, 8), RGB(255, 255, 255)); }
    else GdiFillRect(s, MakeRect(x + 5, y + 5, 6, 6), RGB(255, 255, 255));
}

static VOID PaintToolbar(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT t = MakeRect(c.left, c.top, c.right - c.left, TB_H);
    GdiGradientRect(s, t, RGB(250, 251, 253), RGB(226, 232, 241));
    GdiFillRect(s, MakeRect(t.left, t.bottom - 1, t.right - t.left, 1), RGB(176, 188, 206));
    static const PCSTR labels[] = { "New", "Start", "Settings", "Remove", "Turn Off" };
    for (int id = IE_NEW; id <= IE_OFF; id++) {
        RECT r = TbButton(c, id);
        BOOLEAN en = Enabled(id);
        if (en && (w->Hot == id || w->Pressed == id)) ShDrawSelection(s, r, w->Pressed == id, TRUE);
        PAPXIMAGE ic = id == IE_SETTINGS ? ShIcons.CPanel : id == IE_REMOVE ? ShIcons.Garbage : ShIcons.Vpc;
        LONG ix = (r.left + r.right) / 2 - 16, iy = r.top + 4;
        if (ic) GdiDrawImageScaled(s, ic, MakeRect(ix, iy, 32, 32), en ? 255 : 90);
        if (en && id == IE_NEW) Glyph(s, ix + 20, iy + 18, RGB(240, 160, 20), 0);
        if (en && id == IE_START) Glyph(s, ix + 20, iy + 18, RGB(40, 160, 60), 1);
        if (en && id == IE_OFF) Glyph(s, ix + 20, iy + 18, RGB(200, 50, 40), 2);
        LONG lw = FontMeasure(Apxw.FontUi, labels[id - IE_NEW]);
        FontDraw(s, Apxw.FontUi, (r.left + r.right - lw) / 2, r.bottom - 6, labels[id - IE_NEW], en ? RGB(20, 30, 44) : RGB(150, 156, 166));
    }
}

static VOID PaintList(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT l = ListRect(c);
    GdiFillRect(s, l, RGB(255, 255, 255));
    if (!VpcCount) {
        LONG cx = (l.left + l.right) / 2, cy = (l.top + l.bottom) / 2;
        if (ShIcons.Vpc) GdiDrawImage(s, ShIcons.Vpc, cx - 24, cy - 100, 255);
        PCSTR h = "You don't have any virtual PCs yet";
        FontDraw(s, Apxw.FontUiBold, cx - FontMeasure(Apxw.FontUiBold, h) / 2, cy - 26, h, ShColors.Heading);
        PCSTR t = "A virtual PC is a whole PC in a window, for another operating system.";
        FontDrawFit(s, Apxw.FontUi, MAX(l.left + 8, cx - FontMeasure(Apxw.FontUi, t) / 2), cy - 2, t, RGB(90, 100, 112), l.right - l.left - 16);
        ShDrawButton(s, EmptyNew(c), "Create a virtual PC...", w->Hot == IE_EMPTYNEW, w->Pressed == IE_EMPTYNEW);
        return;
    }
    RECT clip = s->Clip, lc;
    if (!IntersectRect(&lc, &clip, &l)) return;
    GdiSetClip(s, &lc);
    LONG rows = Rows(c);
    for (LONG r = 0; r <= rows && Scroll + r < (LONG)VpcCount; r++) {
        LONG i = Scroll + r;
        VPC *v = &Vpcs[i];
        RECT rr = MakeRect(l.left + 6, l.top + 6 + r * ROW_H, l.right - l.left - 12, ROW_H - 4);
        ShDrawSelection(s, rr, i == Sel, w->Hot == IE_ROW + i);
        if (ShIcons.Vpc) GdiDrawImageScaled(s, ShIcons.Vpc, MakeRect(rr.left + 8, rr.top + 8, 36, 36), i == RunIdx ? 255 : 170);
        if (i == RunIdx) Glyph(s, rr.left + 30, rr.top + 30, RGB(40, 160, 60), 1);
        FontDrawFit(s, Apxw.FontUiBold, rr.left + 56, rr.top + 21, v->Name, RGB(16, 24, 34), rr.right - rr.left - 64);
        CHAR b[160];
        _snprintf(b, sizeof(b), "%s  -  %s", i == RunIdx ? "Running" : "Turned off", Oses[v->Os].Name);
        FontDrawFit(s, Apxw.FontUi, rr.left + 56, rr.top + 41, b, i == RunIdx ? RGB(30, 130, 50) : RGB(100, 110, 122), rr.right - rr.left - 64);
    }
    GdiSetClip(s, &clip);
}

static VOID PaintInfo(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT i = InfoRect(c);
    GdiGradientRect(s, i, RGB(246, 249, 253), RGB(232, 239, 248));
    GdiFillRect(s, MakeRect(i.left, i.top, 1, i.bottom - i.top), RGB(210, 220, 232));
    if (Sel < 0 || Sel >= (LONG)VpcCount) {
        ShDrawWrapped(s, Apxw.FontUi, i.left + 20, i.top + 30, INFO_W - 40,
                      "Apex Internal PC runs other operating systems in a window: ApexOS 2003, Windows 95 to XP (and NT 4.0), MS-DOS or Linux. Make a virtual PC, put the operating system's setup disc (an .iso) in its CD drive, and start it.", RGB(70, 84, 100), 10);
        return;
    }
    VPC *v = &Vpcs[Sel];
    if (ShIcons.Vpc) GdiDrawImage(s, ShIcons.Vpc, i.left + 20, i.top + 18, 255);
    FontDrawFit(s, Apxw.FontUiBold, i.left + 78, i.top + 38, v->Name, ShColors.Heading, INFO_W - 92);
    FontDraw(s, Apxw.FontUi, i.left + 78, i.top + 58, Sel == RunIdx ? "Running" : "Turned off", Sel == RunIdx ? RGB(30, 130, 50) : RGB(100, 110, 122));
    LONG y = i.top + 98;
    CHAR b[200];
    PCSTR k[] = { "System", "Memory", "Hard disk", "CD/DVD", "Floppy", "Starts from", "Display" };
    for (int n = 0; n < 7; n++) {
        switch (n) {
        case 0: strcpy(b, Oses[v->Os].Name); break;
        case 1: _snprintf(b, sizeof(b), "%u MB", v->Memory); break;
        case 2:
            if (!v->Disk[0]) strcpy(b, "None");
            else {
                CHAR sz[32], l8[120];
                ShFormatSize(sz, sizeof(sz), FileSize(v->Disk));
                ShUtf16ToUtf8(l8, sizeof(l8), ShLeafName(v->Disk), (ULONG)wcslen(ShLeafName(v->Disk)));
                _snprintf(b, sizeof(b), "%s (%s)", l8, sz);
            }
            break;
        case 3: if (v->Cd[0]) ShUtf16ToUtf8(b, sizeof(b), ShLeafName(v->Cd), (ULONG)wcslen(ShLeafName(v->Cd))); else strcpy(b, "Empty"); break;
        case 4: if (v->Floppy[0]) ShUtf16ToUtf8(b, sizeof(b), ShLeafName(v->Floppy), (ULONG)wcslen(ShLeafName(v->Floppy))); else strcpy(b, "Empty"); break;
        case 5: strcpy(b, BootNames[v->Boot]); break;
        case 6: strcpy(b, v->Cirrus ? "Cirrus Logic GD5446" : "Standard VGA (VESA)"); break;
        }
        FontDraw(s, Apxw.FontUi, i.left + 20, y, k[n], RGB(96, 106, 118));
        FontDrawFit(s, Apxw.FontUi, i.left + 108, y, b, RGB(20, 28, 40), INFO_W - 124);
        y += 22;
    }
    BOOLEAN can = Enabled(IE_START);
    if (can) ShDrawButton(s, BigStart(c), "Start", w->Hot == IE_BIGSTART, w->Pressed == IE_BIGSTART);
    else if (Sel == RunIdx) ShDrawButton(s, BigStart(c), "Turn Off...", w->Hot == IE_BIGSTART, w->Pressed == IE_BIGSTART);
}

static VOID IpcPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PaintToolbar(w, s, c);
    PaintList(w, s, c);
    PaintInfo(w, s, c);
    RECT st = MakeRect(c.left, c.bottom - STAT_H, c.right - c.left, STAT_H);
    GdiGradientRect(s, st, RGB(244, 246, 250), RGB(230, 234, 240));
    GdiFillRect(s, MakeRect(st.left, st.top, st.right - st.left, 1), RGB(206, 214, 226));
    CHAR b[200];
    if (Note[0]) strcpy(b, Note);
    else _snprintf(b, sizeof(b), "%u virtual PC%s", VpcCount, VpcCount == 1 ? "" : "s");
    FontDrawFit(s, Apxw.FontUi, st.left + 10, st.top + 17, b, RGB(50, 60, 72), st.right - st.left - 20);
}

static int IpcHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = IE_NEW; id <= IE_OFF; id++) { r = TbButton(c, id); if (PtInRect(&r, x, y)) return Enabled(id) ? id : 0; }
    if (!VpcCount) { r = EmptyNew(c); return PtInRect(&r, x, y) ? IE_EMPTYNEW : 0; }
    r = BigStart(c);
    if (PtInRect(&r, x, y) && (Enabled(IE_START) || (Sel >= 0 && Sel == RunIdx))) return IE_BIGSTART;
    RECT l = ListRect(c);
    if (PtInRect(&l, x, y)) {
        LONG i = Scroll + (y - l.top - 6) / ROW_H;
        if (y >= l.top + 6 && i < (LONG)VpcCount) return IE_ROW + i;
    }
    return 0;
}

static VOID Command(int id)
{
    switch (id) {
    case IE_NEW: case IE_EMPTYNEW: DlOpen(FALSE, -1); break;
    case IE_START: StartVpc(Sel); break;
    case IE_SETTINGS: if (Sel >= 0) DlOpen(TRUE, Sel); break;
    case IE_REMOVE: RemoveVpc(Sel); break;
    case IE_OFF: TurnOff(); break;
    case IE_BIGSTART: if (Sel == RunIdx) TurnOff(); else StartVpc(Sel); break;
    }
}

static VOID IpcClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    Note[0] = 0;
    if (id >= IE_ROW) {
        Sel = id - IE_ROW;
        if (Dbl && Sel != RunIdx) StartVpc(Sel);
    } else Command(id);
    ShInvalidateWindow(w);
}

static VOID IpcContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    if (id < IE_ROW) return;
    Sel = id - IE_ROW;
    ShInvalidateWindow(w);
    SH_MENU_ITEM m[] = { { "Start", IC_START, !Enabled(IE_START), .Bold = TRUE }, { "Turn Off", IC_OFF, Sel != RunIdx },
                         { NULL, 0 }, { "Settings", IC_SETTINGS }, { "Open its folder", IC_FOLDER }, { NULL, 0 }, { "Remove", IC_REMOVE, Sel == RunIdx } };
    ShShowPopupMenu(w, m, ARRAYSIZE(m), x, y);
}

static VOID IpcMenuCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case IC_START: Command(IE_START); break;
    case IC_OFF: Command(IE_OFF); break;
    case IC_SETTINGS: Command(IE_SETTINGS); break;
    case IC_REMOVE: Command(IE_REMOVE); break;
    case IC_FOLDER: if (Sel >= 0) ExplorerOpenFolder(Vpcs[Sel].Folder); break;
    }
    ShInvalidateWindow(w);
}

static VOID IpcKey(PSHWINDOW w, PKEY_EVENT k)
{
    LONG rows = Rows(ShClientRect(w));
    if (k->E0 && k->Code == 0x48 && Sel > 0) Sel--;
    else if (k->E0 && k->Code == 0x50 && Sel + 1 < (LONG)VpcCount) Sel++;
    else if (k->Code == 0x1C) Command(IE_START);
    else if (k->E0 && k->Code == 0x53) Command(IE_REMOVE);
    else return;
    if (Sel < Scroll) Scroll = Sel;
    if (Sel >= Scroll + rows) Scroll = Sel - rows + 1;
    ShInvalidateWindow(w);
}

static VOID IpcWheel(PSHWINDOW w, LONG Delta)
{
    LONG rows = Rows(ShClientRect(w));
    Scroll = CLAMP(Scroll - Delta / 120, 0, MAX(0, (LONG)VpcCount - rows));
    ShInvalidateWindow(w);
}

/* the running one stops by itself (turned off in its window): notice */
static VOID IpcTick(PSHWINDOW w)
{
    static ULONGLONG last;
    ULONGLONG now = ShTicks();
    if (now - last < 700) return;
    last = now;
    ULONG was = RunningPid;
    if (was) {
        if (!PxIsProcessRunning(was)) {
            RunningPid = 0;
            RunIdx = -1;
            _snprintf(Note, sizeof(Note), "\"%s\" was turned off.", RunningName);
            ShInvalidateWindow(w);
        }
    } else {
        FindRunning();
        if (RunningPid) ShInvalidateWindow(w);
    }
}

static VOID IpcOpened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Note[0] = 0;
    FindRunning();
    LoadAll();
    Scroll = 0;
}

VOID IpcInitialize(VOID)
{
    SHWINDOW *w = &IpcWindow;
    w->Title = "Apex Internal PC";
    w->Icon = ShIcons.Vpc16;
    w->Rect = MakeRect(180, 100, 780, 500);
    w->MinW = 640;
    w->MinH = 400;
    w->Paint = IpcPaint;
    w->HitTest = IpcHitTest;
    w->Click = IpcClick;
    w->Key = IpcKey;
    w->Wheel = IpcWheel;
    w->Tick = IpcTick;
    w->ContextMenu = IpcContextMenu;
    w->MenuCommand = IpcMenuCommand;
    w->Opened = IpcOpened;
    ShRegisterWindow(w);

    w = &IpcDlgWindow;
    w->Title = "New Virtual PC";
    w->Icon = ShIcons.Vpc16;
    w->Dialog = TRUE;
    w->FixedSize = TRUE;
    w->MinW = 200;
    w->MinH = 100;
    w->Paint = DlPaint;
    w->HitTest = DlHitTest;
    w->Click = DlClick;
    w->Key = DlKey;
    w->Tick = DlTick;
    w->QueryClose = DlQueryClose;
    ShRegisterWindow(w);
}

/* a .vpc file opened (Computer, the Run box): that virtual PC starts (Milestone 34) */
VOID IpcOpenFile(PCWSTR Path)
{
    if (!ShEditionHas(FEAT_VIRTUAL_PC)) {
        ShErrorBox(NULL, "Apex Internal PC", "Apex Internal PC comes with ApexOS 2003 Professional, Workstation and Ultimate.");
        return;
    }
    WCHAR folder[260];
    wcsncpy(folder, Path, 259);
    folder[259] = 0;
    PWCHAR slash = wcsrchr(folder, L'\\');
    if (!slash) return;
    *slash = 0;
    ShOpenWindow(&IpcWindow);
    LoadAll();
    for (ULONG i = 0; i < VpcCount; i++)
        if (!_wcsicmp(Vpcs[i].Folder, folder)) { Sel = (LONG)i; StartVpc((LONG)i); return; }
    if (VpcCount < MAX_VPCS && LoadVpc(folder, &Vpcs[VpcCount])) {     /* one kept somewhere else */
        Sel = (LONG)VpcCount++;
        StartVpc(Sel);
    }
}
