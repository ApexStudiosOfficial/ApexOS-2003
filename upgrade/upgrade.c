/*
 * upgrade.c - ApexOS Setup for upgrading (SETUP.EXE in the root of every ApexOS disc,
 * Milestone 29).
 *
 * Booted, the disc installs ApexOS. Opened from a running ApexOS, its SETUP.EXE
 * upgrades that ApexOS in place, like running Windows Setup from the desktop:
 *
 *   1. checks the disc fits: the same kind of ApexOS (x86 or x86-64, which the
 *      program itself is), an edition disc for the same edition or the Full disc,
 *      and not older than what's installed
 *   2. makes a restore point
 *   3. copies the disc's \APEX over C:\ApexOS: the system's files only; your
 *      accounts, settings, programs (Program Files) and files (Users) aren't touched,
 *      and parts left out when ApexOS was installed stay left out
 *   4. writes the new boot manager and the start-up files in front of drive C:
 *      (the same as Setup does), then the UEFI boot files in C:\EFI\BOOT
 *   5. notes the upgrade in setup.ini and offers to restart
 *
 * It's an Apex program (the older ApexOS runs it), so it only uses what ApexOS
 * exports to programs, and carries its own copy of the boot modules' compressor.
 */
#include "apexprog.h"
#include "../boot/inc/apxlz.h"

typedef VOID (*EACH)(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx);
static VOID Each(PCWSTR Folder, EACH Fn, PVOID Ctx);
static VOID To2003Look(PCWSTR Path);
static VOID UserTo2003(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx);

static PVOID UpLdr;                     /* APXLDR.BIN with the new boot table */
static ULONG UpLdrSize;

static SHWINDOW Win;

enum { PG_WELCOME, PG_READY, PG_WORK, PG_DONE, PG_FAILED, PG_CANT };
static int Page;
static WCHAR Disc[64];                       /* "D:\" */
static PAPXIMAGE BigIcon;
static CHAR FailText[400], CantText[400], Current[160];
static CHAR DiscEdition[32], InstalledEdition[32];
static ULONG DiscMilestone = APEX_MILESTONE, InstalledMilestone;
static CHAR Components[200];

enum { EL_NEXT = 1, EL_BACK, EL_CANCEL, EL_LATER };

/* ------------------------------------------------------------ what's here */
static BOOLEAN Exists(PCWSTR Path, BOOLEAN Dir)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, Dir ? FILE_DIRECTORY_FILE : 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID IniValue(PCWSTR File, PCSTR Key, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    PCHAR d;
    ULONG n, kl = (ULONG)strlen(Key);
    if (!NT_SUCCESS(IoReadWholeFile(File, (PVOID *)&d, &n))) return;
    for (ULONG i = 0; i + kl < n; i++) {
        if ((i && d[i - 1] != '\n') || _strnicmp(d + i, Key, kl) || d[i + kl] != '=') continue;
        ULONG m = 0;
        for (ULONG j = i + kl + 1; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < Size; j++) Out[m++] = d[j];
        Out[m] = 0;
        break;
    }
    ExFreePool(d);
}

static BOOLEAN Was2003;                     /* the ApexOS here is already ApexOS 2003 (not Apex99) */
static VOID Check(VOID)
{
    Page = PG_WELCOME;
    PCHAR ed; ULONG edn;
    Was2003 = FALSE;
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\EDITION.INI", (PVOID *)&ed, &edn))) {
        for (ULONG i = 0; i + 4 <= edn; i++) if (!memcmp(ed + i, "2003", 4)) { Was2003 = TRUE; break; }
        ExFreePool(ed);
    }
    /* the running ApexOS: "ApexOS 0.28 (Milestone 28, x86-64)" */
    InstalledMilestone = 0;
    PCSTR v = strstr(NtVersionString, "Milestone ");
    if (v) for (v += 10; *v >= '0' && *v <= '9'; v++) InstalledMilestone = InstalledMilestone * 10 + (ULONG)(*v - '0');
    int e = ShEffectiveEdition();
    strncpy(InstalledEdition, e >= 0 && e < ED_COUNT ? ShEditionNames[e] : "", sizeof(InstalledEdition) - 1);
    WCHAR p[96];
    _snwprintf(p, ARRAYSIZE(p), L"%sAPEX\\EDITION.INI", Disc);
    IniValue(p, "Edition", DiscEdition, sizeof(DiscEdition));
    IniValue(L"C:\\ApexOS\\setup.ini", "Components", Components, sizeof(Components));

    if (KeHasBootOption("/BOOTMEDIA=CD") || IoQueryDriveKind('C') != DRIVE_KIND_FIXED || !Exists(L"C:\\ApexOS\\setup.ini", FALSE)) {
        strcpy(CantText, "This ApexOS 2003 is running from the disc, not from the hard disk, so there's nothing to upgrade. "
                         "To install ApexOS 2003, restart and start the computer from this disc.");
        Page = PG_CANT;
    } else if (DiscEdition[0] && _stricmp(DiscEdition, InstalledEdition) && !(!_stricmp(DiscEdition, "MediaCenter") && !_stricmp(InstalledEdition, "Media Center"))) {
        _snprintf(CantText, sizeof(CantText), "This is the ApexOS 2003 %s disc, and this computer has ApexOS %s. Upgrade with the %s disc, or the Full disc.",
                  DiscEdition, InstalledEdition, InstalledEdition);
        Page = PG_CANT;
    } else if (InstalledMilestone > DiscMilestone) {
        _snprintf(CantText, sizeof(CantText), "This disc has ApexOS 2003 Milestone %u, older than the Milestone %u already on this computer. "
                  "Setup only upgrades to a newer ApexOS 2003.", DiscMilestone, InstalledMilestone);
        Page = PG_CANT;
    } else {
        _snwprintf(p, ARRAYSIZE(p), L"%sBOOT\\APXLDR.BIN", Disc);
        if (!Exists(p, FALSE)) { strcpy(CantText, "This doesn't look like an ApexOS 2003 disc: its BOOT folder is missing."); Page = PG_CANT; }
    }
}

/* ------------------------------------------------------------ drawing */
static LONG Wrapped(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color)
{
    CHAR line[256];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0, lastSpace = 0;
        PCSTR lastP = NULL;
        while (*p && *p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastSpace = n - 1; lastP = p; }
            if (FontMeasure(f, line) > MaxW && lastP) { n = lastSpace; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        FontDraw(s, f, x, y, line, Color);
        y += f->LineHeight + 2;
        if (*p == ' ' || *p == '\n') p++;
    }
    return y;
}

static ULONG Permille;
static RECT Content(RECT c) { return (RECT){ c.left + 32, c.top + 92, c.right - 32, c.bottom - 60 }; }
static RECT NextRect(RECT c) { return MakeRect(c.right - 124, c.bottom - 44, 108, 30); }
static RECT BackRect(RECT c) { return MakeRect(c.right - 240, c.bottom - 44, 108, 30); }

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    RECT head = { c.left, c.top, c.right, c.top + 72 };
    GdiGradientRect(s, head, RGB(18, 60, 130), RGB(40, 110, 200));
    GdiSoftGlow(s, c.right - 80, c.top + 30, 120, ARGB(60, 160, 220, 255));
    if (BigIcon) GdiDrawImage(s, BigIcon, c.left + 20, c.top + 12, 255);
    FontDraw(s, Apxw.FontDisplay, c.left + 82, c.top + 46, "Upgrade ApexOS 2003", RGB(255, 255, 255));
    RECT r = Content(c);
    LONG mw = r.right - r.left, y;
    ULONG ink = RGB(50, 60, 74), head2 = RGB(20, 30, 44);
    CHAR b[300];
    switch (Page) {
    case PG_WELCOME:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Upgrade this computer to the ApexOS 2003 on this disc", head2);
        _snprintf(b, sizeof(b), "On this computer:   %s, Milestone %u\nOn this disc:          ApexOS 2003 %s, Milestone %u",
                  ShEditionName(), InstalledMilestone, DiscEdition[0] ? DiscEdition : InstalledEdition, DiscMilestone);
        y = Wrapped(s, Apxw.FontUi, r.left + 12, r.top + 44, mw - 12, b, ink);
        Wrapped(s, Apxw.FontUi, r.left, y + 18, mw,
                "Setup replaces ApexOS 2003's own files and keeps everything that's yours: your accounts and passwords, your "
                "files, your settings and themes, and the programs you've installed, like Apex Office.\n\n"
                "It makes a restore point first. When it's done, ApexOS 2003 restarts into the new version.", ink);
        if (!ShIsAdmin()) Wrapped(s, Apxw.FontSmall, r.left, r.bottom - 22, mw, "Upgrading needs an administrator. ApexOS 2003 will ask for permission.", RGB(130, 100, 40));
        break;
    case PG_READY:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Ready to upgrade", head2);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw,
                "Save your work and close your programs. Setup will:\n\n"
                "  1.  make a restore point\n"
                "  2.  copy the new ApexOS 2003 files to C:\\ApexOS\n"
                "  3.  write the new start-up files in front of drive C:\n"
                "  4.  restart the computer, when you say\n\n"
                "Don't turn the computer off while it works: it takes a minute or two.", ink);
        break;
    case PG_WORK: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Upgrading ApexOS 2003...", head2);
        RECT bar = MakeRect(r.left, r.top + 60, mw, 18);
        GdiRoundRect(s, bar, 3, RGB(230, 230, 230), RGB(248, 248, 248));
        GdiRoundFrame(s, bar, 3, RGB(170, 175, 182));
        LONG fw = (LONG)((bar.right - bar.left - 2) * MIN(Permille, 1000u) / 1000);
        if (fw > 0) GdiRoundRect(s, MakeRect(bar.left + 1, bar.top + 1, fw, 16), 2, RGB(110, 170, 240), RGB(30, 100, 200));
        FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 100, Current, RGB(110, 120, 132), mw);
        Wrapped(s, Apxw.FontSmall, r.left, r.top + 140, mw, "Don't turn the computer off.", RGB(150, 100, 30));
        break;
    }
    case PG_DONE:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "ApexOS 2003 is upgraded", head2);
        _snprintf(b, sizeof(b), "The new ApexOS 2003 (Milestone %u) starts the next time the computer does. Restart now to finish.\n\n"
                  "If something isn't right afterwards, System Restore can take this computer back to the restore point Setup made.",
                  DiscMilestone);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, b, ink);
        break;
    case PG_FAILED:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "The upgrade didn't finish", RGB(170, 40, 30));
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, FailText, ink);
        break;
    case PG_CANT:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "This computer can't be upgraded from this disc", RGB(170, 40, 30));
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, CantText, ink);
        break;
    }
    RECT foot = { c.left, c.bottom - 56, c.right, c.bottom };
    GdiFillRect(s, foot, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(foot.left, foot.top, foot.right - foot.left, 1), RGB(223, 223, 223));
    switch (Page) {
    case PG_WELCOME:
        ShDrawButton(s, BackRect(c), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
        ShDrawButton(s, NextRect(c), "Next", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        break;
    case PG_READY:
        ShDrawButton(s, BackRect(c), "Back", w->Hot == EL_BACK, w->Pressed == EL_BACK);
        ShDrawButton(s, NextRect(c), "Upgrade", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        break;
    case PG_WORK: break;
    case PG_DONE:
        ShDrawButton(s, BackRect(c), "Later", w->Hot == EL_LATER, w->Pressed == EL_LATER);
        ShDrawButton(s, NextRect(c), "Restart now", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        break;
    default:
        ShDrawButton(s, NextRect(c), "Close", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
    }
}

/* ------------------------------------------------------------ the work */
typedef struct { WCHAR Rel[120]; BOOLEAN Dir; } ITEM;
#define MAX_ITEMS 3000
static ITEM *Items;
static ULONG ItemCount, ItemDone, Phase;
static ULONGLONG BytesDone;

static VOID Fail(PCSTR What, NTSTATUS St)
{
    CHAR why[96];
    ShStatusText(St, why, sizeof(why));
    _snprintf(FailText, sizeof(FailText), "%s\n\n%s\n\nThe computer still starts the ApexOS it had: the start-up files are only "
              "replaced at the end. Try again, or use System Restore.", What, why);
    Page = PG_FAILED;
    ShInvalidateWindow(&Win);
}

static BOOLEAN Component(PCSTR Name)
{
    if (!Components[0]) return TRUE;                 /* installed before components: everything */
    SIZE_T n = strlen(Name);
    for (PCSTR p = Components; *p;) {
        PCSTR e = strchr(p, ',');
        SIZE_T l = e ? (SIZE_T)(e - p) : strlen(p);
        if (l == n && !_strnicmp(p, Name, n)) return TRUE;
        if (!e) break;
        p = e + 1;
    }
    return FALSE;
}

/* what isn't copied: the edition's own pictures (already there), and parts left out at install */
static BOOLEAN Skip(PCWSTR Rel, BOOLEAN Dir)
{
    if (!_wcsicmp(Rel, L"WEB\\EDITIONS") || !_wcsicmp(Rel, L"WEB\\EDITION.JPG") || !_wcsicmp(Rel, L"WEB\\EDTHUMB.AIM") || !_wcsicmp(Rel, L"EDITION.INI")) return TRUE;
    if (!_wcsicmp(Rel, L"MEDIA\\PICTURES") || !_wcsicmp(Rel, L"MEDIA\\MUSIC") || !_wcsicmp(Rel, L"MEDIA\\VIDEOS")) return !Component("Media");
    if (!_wcsicmp(Rel, L"MEDIA\\SPACE") || !_wcsicmp(Rel, L"MEDIA\\SEA") || !_wcsicmp(Rel, L"MEDIA\\FIELD")) return !Component("Sounds");
    if (!_wcsicmp(Rel, L"PINBALL")) return !Component("Games");
    if (!Dir && !_wcsnicmp(Rel, L"WEB\\", 4) && !Component("Backgrounds")) {
        SIZE_T n = wcslen(Rel);
        if (n > 4 && !_wcsicmp(Rel + n - 4, L".JPG") && _wcsicmp(Rel, L"WEB\\LOGON.JPG")) {
            WCHAR there[160];
            _snwprintf(there, ARRAYSIZE(there), L"C:\\ApexOS\\%s", Rel);
            return !Exists(there, FALSE);                /* only the pictures it already has */
        }
    }
    return FALSE;
}

static VOID List(PCWSTR Rel, ULONG Depth)
{
    if (Depth > 8) return;
    WCHAR dir[200];
    _snwprintf(dir, ARRAYSIZE(dir), Rel[0] ? L"%sAPEX\\%s" : L"%sAPEX", Disc, Rel);
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'grpU');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[100];
            ULONG n = MIN(d->FileNameLength / 2, 99u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..") && ItemCount < MAX_ITEMS) {
                BOOLEAN isDir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                WCHAR r[120];
                _snwprintf(r, ARRAYSIZE(r), Rel[0] ? L"%s\\%s" : L"%s%s", Rel, name);
                if (!Skip(r, isDir)) {
                    wcscpy(Items[ItemCount].Rel, r);
                    Items[ItemCount++].Dir = isDir;
                    if (isDir) List(r, Depth + 1);
                }
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static NTSTATUS WriteSectors(PDEVICE_OBJECT Dev, ULONG Lba, PVOID Data, ULONG Length)
{
    ULONG padded = (Length + 511) & ~511u;
    PUCHAR b = ExAllocatePoolZero(NonPagedPool, padded, 'grpU');
    if (!b) return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(b, Data, Length);
    NTSTATUS st = STATUS_SUCCESS;
    for (ULONG off = 0; off < padded && NT_SUCCESS(st); off += 65536)     /* in pieces the disk drivers take */
        st = IoReadWriteDevice(Dev, TRUE, (ULONGLONG)Lba * 512 + off, b + off, MIN(padded - off, 65536u));
    ExFreePool(b);
    return st;
}

/* the boot manager, as Setup writes it (setup.c InstallBootManager): APXLDR with its table of start-up
   modules (compressed) in the sectors in front of the first partition, the MBR's code, C: active */
#define LDR_LBA         1
#define LDR_MAX_SECTORS 62
#define MODULES_LBA     64
static NTSTATUS WriteBootManager(VOID)
{
    static const PCSTR modules[] = {
        "\\APEX\\SYSTEM32\\APEXKRNL.EXE", "\\APEX\\FONTS\\APXUI.FNT", "\\APEX\\FONTS\\APXUIB.FNT",
        "\\APEX\\FONTS\\APXDISP.FNT", "\\APEX\\FONTS\\APXSMALL.FNT", "\\APEX\\FONTS\\APXMONO.FNT",
        "\\APEX\\CURSORS\\ARROW.AIM", "\\APEX\\SYSTEM32\\ORB.AIM", "\\APEX\\SYSTEM32\\ORBHOT.AIM",
        "\\APEX\\SYSTEM32\\ORBBIG.AIM", "\\APEX\\SYSTEM32\\LOGO.AIM", "\\APEX\\SYSTEM32\\LOGOBLK.AIM" };
    WCHAR path[200];
    PVOID ldr = NULL, mbrCode = NULL;
    ULONG ldrSize, mbrSize;
    NTSTATUS st;
    PDEVICE_OBJECT dev;
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Harddisk0\\Partition0", &dev))) return STATUS_NO_SUCH_DEVICE;
    PVOID work = ExAllocatePoolWithTag(NonPagedPool, APXLZ_WORK_BYTES, 'grpU');
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'grpU');
    PUCHAR *packedMods = ExAllocatePoolZero(NonPagedPool, sizeof(PUCHAR) * ARRAYSIZE(modules), 'grpU');
    ULONG packedSize[ARRAYSIZE(modules)];
    ULONG partStart = 0xFFFFFFFF, part = 0;
    if (!work || !lay || !packedMods || !NT_SUCCESS(IoQueryDiskLayout(0, lay)) || !lay->Count) { st = STATUS_UNRECOGNIZED_VOLUME; goto out; }
    for (ULONG i = 0; i < lay->Count; i++) {
        partStart = MIN(partStart, (ULONG)lay->Partitions[i].StartLba);
        if (lay->Partitions[i].Letter == 'C') part = lay->Partitions[i].Number;
    }
    if (!part) { st = STATUS_OBJECT_NAME_NOT_FOUND; goto out; }
    _snwprintf(path, ARRAYSIZE(path), L"%sBOOT\\APXLDR.BIN", Disc);
    if (!NT_SUCCESS(st = IoReadWholeFile(path, &ldr, &ldrSize))) goto out;
    _snwprintf(path, ARRAYSIZE(path), L"%sBOOT\\APXMBR.BIN", Disc);
    if (!NT_SUCCESS(st = IoReadWholeFile(path, &mbrCode, &mbrSize))) goto out;
    ULONG ldrSectors = (ldrSize + 511) / 512;
    if (ldrSectors > LDR_MAX_SECTORS || mbrSize > 440) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }
    PUCHAR tbl = NULL;
    for (ULONG i = 0; i + 24 < ldrSize; i++) if (!memcmp((PUCHAR)ldr + i, "APXBOOTTABLE", 12)) { tbl = (PUCHAR)ldr + i; break; }
    if (!tbl) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }
    ULONG maxEntries = *(PULONG)(tbl + 12);
    if (maxEntries < ARRAYSIZE(modules) + 1) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }

    /* everything is read and packed first, so a missing file leaves the old boot area alone */
    ULONG lba = MODULES_LBA;
    for (ULONG i = 0; i < ARRAYSIZE(modules); i++) {
        WCHAR rel[64];
        RtlAnsiToUnicode(rel, ARRAYSIZE(rel), modules[i] + 1);
        _snwprintf(path, ARRAYSIZE(path), L"%s%s", Disc, rel);
        PVOID data;
        ULONG size;
        if (!NT_SUCCESS(st = IoReadWholeFile(path, &data, &size))) goto out;
        PUCHAR packed = ExAllocatePoolWithTag(NonPagedPool, APXLZ_BOUND(size), 'grpU');
        if (packed) {
            ULONG ps = apxlz_compress(data, size, packed, work);
            if (ps < size) { ExFreePool(data); data = packed; size = ps; }
            else ExFreePool(packed);
        }
        packedMods[i] = data;
        packedSize[i] = size;
        lba += (((size + 511) / 512) + 7) & ~7u;
        _snprintf(Current, sizeof(Current), "Preparing the start-up files (%u of %u)", i + 1, (ULONG)ARRAYSIZE(modules));
    }
    if (lba + 8 >= partStart) { st = STATUS_DISK_FULL; goto out; }

    /* the boot screen picked in Personalize, from the old boot area's EDITION.INI */
    ULONG bootScreen = 0;
    {
        PUCHAR old = ExAllocatePoolWithTag(NonPagedPool, LDR_MAX_SECTORS * 512, 'grpU');
        if (old && NT_SUCCESS(IoReadWriteDevice(dev, FALSE, LDR_LBA * 512, old, LDR_MAX_SECTORS * 512))) {
            for (ULONG i = 0; i + 24 < LDR_MAX_SECTORS * 512; i++) {
                if (memcmp(old + i, "APXBOOTTABLE", 12)) continue;
                ULONG cnt = *(PULONG)(old + i + 12);
                for (ULONG k = 0; k < cnt && k < 32 && i + 24 + (k + 1) * 48 <= LDR_MAX_SECTORS * 512; k++) {
                    PUCHAR e = old + i + 24 + k * 48;
                    if (strcmp((PCHAR)e + 8, "\\APEX\\EDITION.INI")) continue;
                    CHAR ini[512];
                    if (*(PULONG)(e + 4) <= sizeof(ini) && NT_SUCCESS(IoReadWriteDevice(dev, FALSE, (ULONGLONG)*(PULONG)e * 512, ini, 512))) {
                        ini[511] = 0;
                        PCHAR b = strstr(ini, "BootScreen=");
                        if (b) for (b += 11; *b >= '0' && *b <= '9'; b++) bootScreen = bootScreen * 10 + (ULONG)(*b - '0');
                    }
                }
                break;
            }
        }
        if (old) ExFreePool(old);
    }

    *(PULONG)(tbl + 16) = 9;
    PUCHAR entries = tbl + 24;
    memset(entries, 0, maxEntries * 48);
    lba = MODULES_LBA;
    for (ULONG i = 0; i < ARRAYSIZE(modules); i++) {
        if (!NT_SUCCESS(st = WriteSectors(dev, lba, packedMods[i], packedSize[i]))) goto out;
        PUCHAR e = entries + i * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = packedSize[i];
        strncpy((PCHAR)e + 8, modules[i], 39);
        lba += (((packedSize[i] + 511) / 512) + 7) & ~7u;
    }
    {
        CHAR ini[256];
        memset(ini, ' ', sizeof(ini));
        ULONG n = (ULONG)_snprintf(ini, sizeof(ini), "Edition=%s\r\nBootScreen=%u\r\n", InstalledEdition, bootScreen);
        ini[n] = ' ';
        ini[254] = '\r'; ini[255] = '\n';
        if (!NT_SUCCESS(st = WriteSectors(dev, lba, ini, 256))) goto out;
        PUCHAR e = entries + ARRAYSIZE(modules) * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = 256;
        strcpy((PCHAR)e + 8, "\\APEX\\EDITION.INI");
    }
    if (!NT_SUCCESS(st = WriteSectors(dev, LDR_LBA, ldr, ldrSize))) goto out;
    UCHAR mbr[512];
    if (!NT_SUCCESS(st = IoReadWriteDevice(dev, FALSE, 0, mbr, 512))) goto out;
    memcpy(mbr, mbrCode, mbrSize);
    for (ULONG i = 0; i + 12 < 440; i++)
        if (!memcmp(mbr + i, "APXMBR", 6)) { *(PUSHORT)(mbr + i + 8 + 2) = (USHORT)ldrSectors; break; }
    for (ULONG p = 0; p < 4; p++) mbr[446 + p * 16] = p + 1 == part ? 0x80 : 0x00;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    st = IoReadWriteDevice(dev, TRUE, 0, mbr, 512);
    CcPurgeDevice(dev);
    UpLdr = ldr;                                    /* with its boot table: for UEFI's copy (Finish) */
    UpLdrSize = ldrSize;
    ldr = NULL;
    DbgPrint("Upgrade: boot manager written (%u loader sectors, partition %u, first partition at %u): %08x\n", ldrSectors, part, partStart, st);
out:
    if (packedMods) { for (ULONG i = 0; i < ARRAYSIZE(modules); i++) if (packedMods[i]) ExFreePool(packedMods[i]); ExFreePool(packedMods); }
    if (ldr) ExFreePool(ldr);
    if (mbrCode) ExFreePool(mbrCode);
    if (work) ExFreePool(work);
    if (lay) ExFreePool(lay);
    ObDereferenceObject(dev);
    return st;
}

static VOID Finish(VOID)
{
    /* UEFI's boot files, where UEFI PCs start from: C: when it's FAT32, else the System Reserved partition
       (Milestone 38: an exFAT or NTFS ApexOS), which has no letter - it's reached by its device name */
    static const PCWSTR efi[] = { L"BOOTX64.EFI", L"BOOTIA32.EFI", L"grubx64.efi", L"mmx64.efi" };
    WCHAR root[48] = L"C:";
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'grpU');
    if (lay && NT_SUCCESS(IoQueryDiskLayout(0, lay))) {
        BOOLEAN cFat = TRUE;
        for (ULONG i = 0; i < lay->Count; i++) if (lay->Partitions[i].Letter == 'C') cFat = lay->Partitions[i].Type != 0x07;
        if (!cFat)
            for (ULONG i = 0; i < lay->Count; i++)
                if (lay->Partitions[i].Type == 0xEF && lay->Partitions[i].DeviceName[0]) { wcsncpy(root, lay->Partitions[i].DeviceName, 40); root[40] = 0; break; }
    }
    if (lay) ExFreePool(lay);
    HANDLE h;
    WCHAR dir[96];
    _snwprintf(dir, ARRAYSIZE(dir), L"%s\\EFI", root);
    if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    _snwprintf(dir, ARRAYSIZE(dir), L"%s\\EFI\\BOOT", root);
    if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    for (ULONG i = 0; i < ARRAYSIZE(efi); i++) {
        WCHAR from[96], to[112];
        _snwprintf(from, ARRAYSIZE(from), L"%sEFI\\BOOT\\%s", Disc, efi[i]);
        _snwprintf(to, ARRAYSIZE(to), L"%s\\EFI\\BOOT\\%s", root, efi[i]);
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(from, &d, &n))) { IoWriteWholeFile(to, d, n); ExFreePool(d); }
    }
    if (UpLdr) {                                    /* the boot table for UEFI's boot manager */
        _snwprintf(dir, ARRAYSIZE(dir), L"%s\\BOOT", root);
        if (NT_SUCCESS(ZwCreateFile(&h, dir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        _snwprintf(dir, ARRAYSIZE(dir), L"%s\\BOOT\\APXLDR.BIN", root);
        NTSTATUS ws = IoWriteWholeFile(dir, UpLdr, UpLdrSize);
        DbgPrint("Upgrade: %S: %08x\n", dir, ws);
    }
    /* setup.ini: when, and to what */
    PCHAR old;
    ULONG size;
    CHAR text[2048];
    ULONG n = 0;
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", (PVOID *)&old, &size))) {
        for (PCHAR p = old, end = old + size; p < end && n < sizeof(text) - 200;) {
            PCHAR line = p;
            while (p < end && *p != '\n') p++;
            ULONG ln = (ULONG)(p - line);
            if (p < end) p++;
            if (!_strnicmp(line, "Build=", 6) || !_strnicmp(line, "UpgradedOn=", 11) || !_strnicmp(line, "Milestone=", 10) || !_strnicmp(line, "UpgradedFrom=", 13)) continue;
            ln = MIN(ln, (ULONG)sizeof(text) - 200 - n);
            memcpy(text + n, line, ln);
            n += ln;
            if (!ln || text[n - 1] != '\r') text[n++] = '\r';
            text[n++] = '\n';
        }
        ExFreePool(old);
        TIME_FIELDS tf;
        HalQueryRealTimeClock(&tf);
        n += (ULONG)_snprintf(text + n, sizeof(text) - n, "UpgradedOn=%u/%u/%u\r\nUpgradedFrom=%u\r\nMilestone=%u\r\nBuild=%u\r\n",
                              tf.Month, tf.Day, tf.Year, InstalledMilestone, DiscMilestone, (ULONG)APEX_BUILD_NUMBER);
        IoWriteWholeFile(L"C:\\ApexOS\\setup.ini", text, n);
    }
    if (!Was2003) {                                        /* from Apex99: the 2003 look */
        To2003Look(L"C:\\ApexOS\\settings.ini");
        Each(L"C:\\Users", UserTo2003, NULL);
    }
    DbgPrint("Upgrade: ApexOS upgraded from Milestone %u to %u (%u items, %u KB)\n", InstalledMilestone, DiscMilestone, ItemCount, (ULONG)(BytesDone / 1024));
    Page = PG_DONE;
    Permille = 1000;
    ShPlaySound(SND_NOTIFY);
}

/* a restore point, made the way System Restore makes them (restore.c), so it works the same with
   any ApexOS from Milestone 27 on and needs nothing the older ApexOS may not have */
static ULONG RestoreFiles;
static VOID CopyTo(PCWSTR From, PCWSTR To)
{
    PVOID d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(From, &d, &n))) { if (NT_SUCCESS(IoWriteWholeFile(To, d, n))) RestoreFiles++; ExFreePool(d); }
}
static VOID Each(PCWSTR Folder, EACH Fn, PVOID Ctx)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Folder, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'grpU');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[100];
            ULONG n = MIN(d->FileNameLength / 2, 99u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) Fn(Folder, name, (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, Ctx);
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}
static VOID MaxPoint(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Folder);
    if (!Dir || (Name[0] != 'R' && Name[0] != 'r') || (Name[1] != 'P' && Name[1] != 'p')) return;
    ULONG v = 0;
    for (PCWSTR p = Name + 2; *p >= '0' && *p <= '9'; p++) v = v * 10 + (ULONG)(*p - '0');
    if (v > *(PULONG)Ctx) *(PULONG)Ctx = v;
}
static WCHAR PointDir[80];
static VOID SaveIni(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    SIZE_T n = wcslen(Name);
    if (Dir || n < 5 || _wcsicmp(Name + n - 4, L".ini")) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\%s", PointDir, Name);
    CopyTo(a, b);
}
static VOID SaveTheme(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Dir) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\Themes\\%s", PointDir, Name);
    CopyTo(a, b);
}
static VOID SaveUser(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Dir) return;
    WCHAR a[200], b[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s\\settings.ini", Folder, Name);
    _snwprintf(b, ARRAYSIZE(b), L"%s\\FILES\\Users\\%s.ini", PointDir, Name);
    CopyTo(a, b);
}
/* ApexOS 2003 starts in the Kid's Toy look, in 32-bit colour: an upgraded Apex99 is changed to it, the same
   as a new install (the rest of each settings.ini is kept) */
static VOID To2003Look(PCWSTR Path)
{
    PCHAR old;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(Path, (PVOID *)&old, &size))) return;
    PCHAR text = ExAllocatePool(NonPagedPool, size + 256);
    if (!text) { ExFreePool(old); return; }
    ULONG n = 0;
    BOOLEAN colors = FALSE;
    for (PCHAR p = old, end = old + size; p < end;) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        ULONG ln = (ULONG)(p - line);
        if (p < end) p++;
        if (ln && line[ln - 1] == '\r') ln--;
        if (!_strnicmp(line, "Theme=", 6)) n += (ULONG)_snprintf(text + n, 32, "Theme=0\r\n");
        else if (!_strnicmp(line, "ThemeName=", 10)) n += (ULONG)_snprintf(text + n, 64, "ThemeName=Blue\r\n");
        else if (!_strnicmp(line, "Colors=", 7)) { n += (ULONG)_snprintf(text + n, 32, "Colors=32\r\n"); colors = TRUE; }
        else {
            if (!colors && ln == 9 && !_strnicmp(line, "[Display]", 9)) { memcpy(text + n, "[Display]\r\nColors=32\r\n", 22); n += 22; colors = TRUE; continue; }
            memcpy(text + n, line, ln); n += ln;
            text[n++] = '\r'; text[n++] = '\n';
        }
    }
    IoWriteWholeFile(Path, text, n);
    ExFreePool(text);
    ExFreePool(old);
}
static VOID UserTo2003(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Dir) return;
    WCHAR a[200];
    _snwprintf(a, ARRAYSIZE(a), L"%s\\%s\\settings.ini", Folder, Name);
    To2003Look(a);
}
static VOID MkDir(PCWSTR Path) { HANDLE h; if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h); }
static VOID MakeRestorePoint(VOID)
{
    ULONG num = 0;
    MkDir(L"C:\\ApexOS\\Restore");
    Each(L"C:\\ApexOS\\Restore", MaxPoint, &num);
    num++;
    _snwprintf(PointDir, ARRAYSIZE(PointDir), L"C:\\ApexOS\\Restore\\RP%03u", num);
    WCHAR p[120];
    MkDir(PointDir);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES", PointDir); MkDir(p);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES\\Themes", PointDir); MkDir(p);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\FILES\\Users", PointDir); MkDir(p);
    RestoreFiles = 0;
    Each(L"C:\\ApexOS", SaveIni, NULL);
    Each(L"C:\\ApexOS\\Themes", SaveTheme, NULL);
    Each(L"C:\\Users", SaveUser, NULL);
    TIME_FIELDS t = { 0 };
    HalQueryRealTimeClock(&t);
    static const USHORT before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    ULONG y = t.Year >= 2000 ? t.Year - 2000u : 0;
    ULONG day = y * 365 + (y + 3) / 4 + before[(t.Month - 1) % 12] + t.Day + (t.Month > 2 && t.Year % 4 == 0 ? 1 : 0);
    CHAR progs[256] = "";
    ULONG pn = 0;
    for (ULONG i = 0; i < ShProductCount && pn + 2 < sizeof(progs); i++)
        pn += (ULONG)_snprintf(progs + pn, sizeof(progs) - pn, "%s%s", i ? "|" : "", ShProducts[i].Name);
    CHAR ini[600];
    ULONG n = (ULONG)_snprintf(ini, sizeof(ini),
        "; an ApexOS 2003 restore point (System Restore)\r\n[Point]\r\nDescription=Before upgrading to ApexOS 2003 Milestone %u\r\nType=Upgrade\r\n"
        "When=%04u-%02u-%02u %02u:%02u\r\nDay=%u\r\nPrograms=%s\r\nFiles=%u\r\n",
        DiscMilestone, t.Year, t.Month, t.Day, t.Hour, t.Minute, day, progs, RestoreFiles);
    _snwprintf(p, ARRAYSIZE(p), L"%s\\POINT.INI", PointDir);
    NTSTATUS st = IoWriteWholeFile(p, ini, n);
    DbgPrint("Upgrade: restore point %u, %u files: %08x\n", num, RestoreFiles, st);
}

/* one step per pass: a file, or the next part */
static VOID Step(VOID)
{
    if (Phase == 0) {                                       /* the restore point, and the list of files */
        strcpy(Current, "Making a restore point");
        MakeRestorePoint();
        Items = ExAllocatePoolWithTag(NonPagedPool, sizeof(ITEM) * MAX_ITEMS, 'grpU');
        if (!Items) { Fail("There isn't enough memory to upgrade.", STATUS_INSUFFICIENT_RESOURCES); return; }
        ItemCount = ItemDone = 0;
        BytesDone = 0;
        List(L"", 0);
        if (ItemCount < 10) { Fail("The disc's ApexOS 2003 files couldn't be read.", STATUS_NO_MEDIA_IN_DEVICE); return; }
        Phase = 1;
        Permille = 20;
        return;
    }
    if (Phase == 1) {                                       /* the files, a few at a time */
        for (int k = 0; k < 4 && ItemDone < ItemCount; k++, ItemDone++) {
            ITEM *it = &Items[ItemDone];
            WCHAR from[200], to[200];
            _snwprintf(from, ARRAYSIZE(from), L"%sAPEX\\%s", Disc, it->Rel);
            _snwprintf(to, ARRAYSIZE(to), L"C:\\ApexOS\\%s", it->Rel);
            if (it->Dir) {
                HANDLE h;
                if (NT_SUCCESS(ZwCreateFile(&h, to, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
                continue;
            }
            ShUtf16ToUtf8(Current, sizeof(Current), it->Rel, (ULONG)wcslen(it->Rel));
            PVOID d;
            ULONG n;
            NTSTATUS st = IoReadWholeFile(from, &d, &n);
            if (NT_SUCCESS(st)) { st = IoWriteWholeFile(to, d, n); ExFreePool(d); BytesDone += n; }
            if (!NT_SUCCESS(st)) {
                CHAR m[200];
                _snprintf(m, sizeof(m), "%s couldn't be copied.", Current);
                Fail(m, st);
                return;
            }
        }
        Permille = 20 + ItemDone * 880 / MAX(ItemCount, 1u);
        if (ItemDone >= ItemCount) Phase = 2;
        return;
    }
    if (Phase == 2) {
        strcpy(Current, "Writing the start-up files in front of drive C:");
        Permille = 920;
        NTSTATUS st = WriteBootManager();
        if (!NT_SUCCESS(st)) {
            Fail(st == STATUS_DISK_FULL ? "There isn't room in front of drive C: for the new start-up files. ApexOS 2003's files are "
                                          "updated, but the computer still starts the old version." :
                                          "The new start-up files couldn't be written.", st);
            return;
        }
        Phase = 3;
        return;
    }
    Finish();
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (Page == PG_WORK) return 0;
    RECT n = NextRect(c), b = BackRect(c);
    if (PtInRect(&n, x, y)) return EL_NEXT;
    if (PtInRect(&b, x, y)) return Page == PG_WELCOME ? EL_CANCEL : Page == PG_READY ? EL_BACK : Page == PG_DONE ? EL_LATER : 0;
    return 0;
}

static VOID Start(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Allowed) return;
    Page = PG_WORK;
    Phase = 0;
    Permille = 5;
    strcpy(Current, "Getting ready");
    ShInvalidateWindow(&Win);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    switch (id) {
    case EL_CANCEL: case EL_LATER: ShCloseWindow(w); return;
    case EL_BACK: Page = PG_WELCOME; break;
    case EL_NEXT:
        if (Page == PG_WELCOME) Page = PG_READY;
        else if (Page == PG_READY) {
            if (ShIsAdmin()) Start(NULL, TRUE);
            else ShElevate("Upgrade ApexOS 2003", BigIcon ? BigIcon : ShIcons.Setup, Start, NULL);
        } else if (Page == PG_DONE) { ShCloseWindow(w); ShExitWindows(TRUE); return; }
        else ShCloseWindow(w);
        break;
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up || Page == PG_WORK) return;
    if (k->Ch == '\n') Click(w, EL_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01) ShCloseWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    if (Page != PG_WORK) return;
    Step();
    ShInvalidateWindow(w);
    ShWantFrames();
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return Page != PG_WORK; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    /* the disc's root: the folder SETUP.EXE is in ("D:\") */
    wcsncpy(Disc, Args->Folder, ARRAYSIZE(Disc) - 2);
    SIZE_T n = wcslen(Disc);
    if (n && Disc[n - 1] != L'\\') { Disc[n] = L'\\'; Disc[n + 1] = 0; }
    if (Args->FirstRun) {
        WCHAR ip[96];
        _snwprintf(ip, ARRAYSIZE(ip), L"%sAPEX\\SYSTEM32\\ICONS\\SETUP.AIM", Disc);
        BigIcon = ShLoadImageFile(ip);
        Win.Title = "Upgrade ApexOS 2003";
        Win.Icon = ShIcons.Setup;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 620) / 2, wa.top + (wa.bottom - wa.top - 480) / 2, 620, 480);
        Win.FixedSize = TRUE;
        Win.Paint = Paint;
        Win.HitTest = HitTest;
        Win.Click = Click;
        Win.Key = Key;
        Win.Tick = Tick;
        Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    if (!Win.Open) Check();
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
