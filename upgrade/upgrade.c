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
 *
 * It looks the way Windows XP's Setup did when it was run from Windows 2000 (the look, at the end of this file).
 */
#include "apexprog.h"
#include "../boot/inc/apxlz.h"

typedef VOID (*EACH)(PCWSTR Folder, PCWSTR Name, BOOLEAN Dir, PVOID Ctx);
static VOID Each(PCWSTR Folder, EACH Fn, PVOID Ctx);
static VOID To2003Look(PCWSTR Path);
static ULONG OldColors;            /* Apex99's colour depth, as it was set (16 when it never was): Setup's screens after the restart use it */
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


static ULONG Permille;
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
    /* the edition's own files stay when it's already ApexOS 2003; from Apex99 they come from the disc, so the
       system calls itself ApexOS 2003 afterwards */
    if (Was2003 && (!_wcsicmp(Rel, L"WEB\\EDITIONS") || !_wcsicmp(Rel, L"WEB\\EDITION.JPG") || !_wcsicmp(Rel, L"WEB\\EDTHUMB.AIM") || !_wcsicmp(Rel, L"EDITION.INI"))) return TRUE;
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
    {   /* the rest is ApexOS 2003's own, after the restart (setup.c): the text screen, then Installing ApexOS */
        CHAR up[256];
        ULONG un = (ULONG)_snprintf(up, sizeof(up), "; ApexOS 2003 Setup: the upgrade finishes at the next start\r\n[Upgrade]\r\nFrom=%s\r\nStage=1\r\nColors=%u\r\n",
                                    ShEditionName(), OldColors ? OldColors : 16);
        IoWriteWholeFile(L"C:\\ApexOS\\UPFINISH.INI", up, un);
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
        else if (!_strnicmp(line, "Colors=", 7)) {
            ULONG v = 0;
            for (ULONG k = 7; k < ln && line[k] >= '0' && line[k] <= '9'; k++) v = v * 10 + (ULONG)(line[k] - '0');
            if (v > OldColors) OldColors = v;           /* (the most colours anyone had: Setup's own screens use them) */
            n += (ULONG)_snprintf(text + n, 32, "Colors=32\r\n"); colors = TRUE;
        }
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

/* ------------------------------------------------------------ the look (ApexOS 2003: Windows XP's Setup, run from Apex99)
 *
 *   1. the Welcome window that opens first, with "What do you want to do?" (Install ApexOS 2003, Check system
 *      compatibility, Exit)
 *   2. the Setup wizard, in Apex99's classic style: Welcome to ApexOS 2003 Setup (Upgrade or New Installation),
 *      License Agreement, Your Product Key, Upgrade Report, Get Updated Setup Files
 *   3. then the Setup screen fills the screen - the sky, the hills and the shelf of ApexOS 2003's own Setup - with
 *      its steps down the left (Collecting information, Dynamic Update, Preparing installation, Installing ApexOS,
 *      Finalizing installation) and "Copying installation files..." while it copies the disc to drive C:
 *   4. "This portion of Setup has completed successfully" and a 10-second countdown to the restart
 * After the restart ApexOS 2003 itself carries on (setup.c, UPFINISH.INI): the blue text screen that copies the files
 * into place, a restart, then Installing ApexOS and Finalizing installation on the same Setup screen.
 */
static SHWINDOW Menu, Full;                     /* the Welcome window; the full-screen Setup screen */
enum { PG_TYPE = 10, PG_LICENSE, PG_KEY, PG_REPORT, PG_DYNAMIC, PG_CHECKING, PG_PREP, PG_RESTART };
static int Pg = PG_TYPE;
static int TypeSel, ReportSel, DynSel = 1;
static BOOLEAN Accepted, DropOpen;
static SH_EDIT KeyEdit;
static CHAR KeyMsg[120];
static ULONGLONG PageAt, RestartAt;
static LONG LicTop;
static ULONG Since(ULONGLONG t) { return (ULONG)(ShTicks() - t); }

static const CHAR LicText[] =
    "APEXSOFT END-USER LICENSE AGREEMENT FOR APEXOS 2003\n\n"
    "IMPORTANT - READ CAREFULLY: This End-User License Agreement is a legal agreement between you and ApexSoft for "
    "the ApexOS 2003 software that accompanies it, which includes computer software and may include associated "
    "media, printed materials and electronic documentation. By installing, copying or otherwise using the software, "
    "you agree to be bound by the terms of this agreement. If you do not agree, do not install or use it.\n\n"
    "1. GRANT OF LICENSE. You may install, use, access, display and run one copy of the software on a single computer. "
    "ApexOS 2003 is free software: you may share it, study it and change it under the terms of the GNU General "
    "Public License, version 2 or later.\n\n"
    "2. UPGRADES. To use software identified as an upgrade, you must first be licensed for the software identified "
    "as eligible for the upgrade. After upgrading, you may no longer use the software that formed the basis for "
    "your upgrade eligibility.\n\n"
    "3. NO WARRANTIES. The software is provided \"as is\", without warranty of any kind. ApexSoft is not liable for "
    "any damages arising out of the use of, or inability to use, the software.\n\n"
    "4. ENTIRE AGREEMENT. This agreement is the entire agreement between you and ApexSoft relating to the software.";

/* the product key: the disc's own check (prodkey.c), here so the older ApexOS needn't know ApexOS 2003's keys */
static const CHAR KeyAlpha[] = "BCDFGHJKMPQRTVWXY2346789";
static BOOLEAN KeyGood(PCSTR In)
{
    CHAR k[32];
    ULONG n = 0;
    for (PCSTR p = In; *p; p++) {
        if (*p == '-' || *p == ' ') continue;
        if (n >= 25) return FALSE;
        CHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (!strchr(KeyAlpha, c)) return FALSE;
        k[n++] = c;
    }
    if (n != 25) return FALSE;
    ULONG h = 0x811C9DC5;
    for (PCSTR s = "ApexOS 2003:"; *s; s++) { h ^= (UCHAR)*s; h *= 0x01000193; }
    for (int i = 0; i < 20; i++) { h ^= (UCHAR)k[i]; h *= 0x01000193; }
    h %= 24u * 24 * 24 * 24 * 24;
    for (int i = 24; i >= 20; i--) { if (k[i] != KeyAlpha[h % 24]) return FALSE; h /= 24; }
    return TRUE;
}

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

/* ---------------------------------------------------- Kid's Toy, as ApexOS 2003 draws it (logon.c), for the Setup screen */
static const ULONG ToyColors[4] = { RGB(255, 150, 40), RGB(80, 190, 70), RGB(150, 100, 230), RGB(40, 170, 230) };
static VOID ToyHill(PSURFACE s, LONG W, LONG H, LONG Cx, LONG Top, LONG Rx, ULONG Crest, ULONG Foot)
{
    LONG ry = (H - Top) * 3 / 4 + 40;
    for (LONG x = MAX(Cx - Rx, 0); x < MIN(Cx + Rx, W); x++) {
        LONG dx = x - Cx;
        ULONG q = (ULONG)(dx * dx) / MAX((ULONG)(Rx * Rx) >> 16, 1u);          /* (dx/rx)^2 in 1/65536ths */
        LONGLONG f = (LONGLONG)(65536 - MIN(q, 65536u)) << 8;
        LONG lo = 0, hi = 4096;
        while (lo < hi) { LONG mid = (lo + hi + 1) / 2; if ((LONGLONG)mid * mid <= f) lo = mid; else hi = mid - 1; }
        LONG y = Top + ry - ry * lo / 4096;
        if (y >= H) continue;
        GdiGradientRect(s, MakeRect(x, y, 1, H - y), Crest, Foot);
        GdiFillRect(s, MakeRect(x, y, 1, 2), ARGB(90, 255, 255, 255));
    }
}
static VOID ToyScene(PSURFACE s, LONG W, LONG H)
{
    GdiGradientRect(s, MakeRect(0, 0, W, H), RGB(58, 128, 228), RGB(140, 196, 250));
    GdiSoftGlow(s, W * 4 / 5, H / 6, W / 4, ARGB(90, 255, 244, 200));
    GdiSoftGlow(s, W / 6, H / 5, W / 9, ARGB(90, 255, 255, 255));
    GdiSoftGlow(s, W / 6 + W / 14, H / 5 + 10, W / 11, ARGB(80, 255, 255, 255));
    GdiSoftGlow(s, W * 3 / 5, H / 9, W / 12, ARGB(70, 255, 255, 255));
    ToyHill(s, W, H, W / 5, H - H / 4, W * 9 / 20, RGB(126, 204, 96), RGB(72, 150, 52));
    ToyHill(s, W, H, W * 4 / 5, H - H / 5, W * 11 / 20, RGB(106, 192, 74), RGB(58, 134, 42));
    ToyHill(s, W, H, W / 2, H - H / 9, W * 3 / 4, RGB(88, 176, 60), RGB(46, 116, 32));
    GdiRoundRect(s, MakeRect(16, 14, W - 32, 52), 26, ARGB(110, 255, 255, 255), ARGB(70, 255, 255, 255));
    GdiRoundFrame(s, MakeRect(16, 14, W - 32, 52), 26, ARGB(160, 255, 255, 255));
    if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect(30, 20, 40, 40), 255);
    FontDrawGlow(s, Apxw.FontDisplay, 80, 50, "ApexOS 2003", RGB(255, 255, 255), ARGB(120, 10, 50, 140));
    LONG ex = 88 + FontMeasure(Apxw.FontDisplay, "ApexOS 2003"), ew = FontMeasure(Apxw.FontUiBold, "Setup") + 20;
    GdiRoundRect(s, MakeRect(ex, 28, ew, 24), 12, RGB(255, 186, 60), RGB(240, 140, 20));
    FontDraw(s, Apxw.FontUiBold, ex + 10, 45, "Setup", RGB(255, 255, 255));
    PCSTR copy = "Copyright (C) 1983-2003 ApexSoft";
    FontDraw(s, Apxw.FontSmall, W - 16 - FontMeasure(Apxw.FontSmall, copy), H - 10, copy, RGB(235, 250, 230));
}
static VOID ToyBox(PSURFACE s, RECT c, PCSTR Title)
{
    GdiRoundRect(s, MakeRect(c.left + 4, c.top + 8, c.right - c.left, c.bottom - c.top), 26, ARGB(60, 10, 40, 100), ARGB(30, 10, 40, 100));
    GdiRoundRect(s, c, 26, ARGB(235, 255, 255, 255), ARGB(225, 236, 244, 255));
    GdiRoundRect(s, MakeRect(c.left, c.top, c.right - c.left, 50), 26, RGB(70, 140, 235), RGB(40, 104, 210));
    GdiFillRect(s, MakeRect(c.left, c.top + 36, c.right - c.left, 14), RGB(40, 104, 210));
    GdiFillRect(s, MakeRect(c.left, c.top + 50, c.right - c.left, 3), RGB(255, 196, 60));
    GdiRoundFrame(s, c, 26, ARGB(200, 255, 255, 255));
    if (Title) FontDraw(s, Apxw.FontDisplay, c.left + 26, c.top + 34, Title, RGB(255, 255, 255));
}
static VOID ToyBubble(PSURFACE s, RECT b, ULONG Color, BOOLEAN Hot)
{
    LONG r = (b.bottom - b.top) / 2;
    ULONG top = ShMix(Color | 0xFF000000, RGB(255, 255, 255), Hot ? 110 : 70), bot = ShMix(Color | 0xFF000000, RGB(0, 0, 0), 40);
    GdiRoundRect(s, MakeRect(b.left + 1, b.top + 3, b.right - b.left, b.bottom - b.top), r, ARGB(70, 0, 30, 80), ARGB(40, 0, 30, 80));
    GdiRoundRect(s, b, r, top, bot);
    GdiRoundRect(s, MakeRect(b.left + 4, b.top + 2, b.right - b.left - 8, (b.bottom - b.top) / 2 - 2), r, ARGB(120, 255, 255, 255), ARGB(20, 255, 255, 255));
    GdiRoundFrame(s, b, r, RGB(255, 255, 255));
}
static VOID ToyTick(PSURFACE s, RECT b)
{
    GdiFillRect(s, MakeRect(b.left + 5, b.top + 9, 3, 3), RGB(255, 255, 255));
    for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(b.left + 7 + k, b.top + 11 - k, 2, 3), RGB(255, 255, 255));
}

static const struct { PCSTR Title, Text; } Boards[] = {
    { "A fresh new look", "ApexOS 2003 is bright and friendly: matte blue title bars, rolling green hills and a Start menu that keeps "
      "the programs you use most just one click away. Similar windows group together on the taskbar." },
    { "Upgrading keeps what's yours", "Your accounts and passwords, your documents, your settings and the programs you've installed "
      "all come with you to ApexOS 2003. Setup only replaces Apex99's own files." },
    { "The Internet, your way", "Apex Thundershock 6 blocks the pop-up windows you didn't ask for, and the Information Bar tells "
      "you when it does, so you can still see the ones you want." },
    { "Stay safe", "Security Center keeps an eye on the Apex Firewall, Automatic Updates and virus protection, and lets you know "
      "when something needs your attention." },
    { "Help is close by", "Help and Support Center answers your questions in plain words, and the ApexOS 2003 Tour shows you around "
      "the first time you log on." },
};

/* the Setup screen: the steps down the left, a billboard on the right, the copying under the steps */
static VOID FullPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    LONG W = c.right - c.left, H = c.bottom - c.top;
    ToyScene(s, W, H);
    static PCSTR const steps[5] = { "Collecting information", "Dynamic Update", "Preparing installation", "Installing ApexOS", "Finalizing installation" };
    RECT side = MakeRect(16, 82, 232, H - 82 - 36);
    ToyBox(s, side, "Setup");
    LONG y = side.top + 76, cur = 2;
    for (LONG i = 0; i < 5; i++, y += 38) {
        RECT b = MakeRect(side.left + 18, y - 15, 20, 20);
        if (i < cur) { ToyBubble(s, b, ToyColors[1], FALSE); ToyTick(s, b); FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(90, 110, 140)); }
        else if (i == cur) { ToyBubble(s, b, ToyColors[0], TRUE); FontDraw(s, Apxw.FontUiBold, side.left + 48, y, steps[i], RGB(20, 60, 140)); }
        else { ToyBubble(s, b, RGB(190, 200, 215), FALSE); FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(140, 150, 165)); }
    }
    y += 10;
    GdiFillRect(s, MakeRect(side.left + 18, y - 8, side.right - side.left - 36, 2), RGB(255, 196, 60));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 18, "Setup will complete in", RGB(60, 80, 110));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 36, "approximately:", RGB(60, 80, 110));
    CHAR t[40];
    ULONG m = 39 - MIN(Permille, 1000u) * 6 / 1000;
    _snprintf(t, sizeof(t), "%u minutes", m);
    FontDraw(s, Apxw.FontDisplay, side.left + 18, y + 70, t, RGB(20, 60, 140));
    LONG py = y + 104;
    FontDrawFit(s, Apxw.FontSmall, side.left + 18, py, Pg == PG_RESTART ? "Setup is restarting the computer..." : Page == PG_FAILED ? "Setup stopped." :
                "Copying installation files...", RGB(60, 80, 110), side.right - side.left - 36);
    RECT tr = MakeRect(side.left + 18, py + 10, side.right - side.left - 36, 18);
    GdiRoundRect(s, tr, 9, RGB(214, 226, 242), RGB(236, 242, 250));
    GdiRoundFrame(s, tr, 9, RGB(150, 176, 214));
    LONG fw = (tr.right - tr.left - 4) * (LONG)MIN(Permille, 1000u) / 1000;
    if (fw >= 14) GdiRoundRect(s, MakeRect(tr.left + 2, tr.top + 2, fw, 14), 7, RGB(120, 210, 90), RGB(60, 160, 40));
    FontDrawFit(s, Apxw.FontSmall, side.left + 18, py + 46, Current, RGB(110, 130, 160), side.right - side.left - 36);
    /* the billboard */
    RECT bb = MakeRect(264, 82, W - 264 - 16, H - 82 - 36);
    ULONG i = Since(PageAt) / 20000 % ARRAYSIZE(Boards);
    ToyBox(s, bb, Boards[i].Title);
    LONG bx = bb.left + 28, by = bb.top + 78, bw = bb.right - bb.left - 56;
    if (BigIcon) { GdiDrawImageScaled(s, BigIcon, MakeRect(bx, by, 64, 64), 255); bx += 84; bw -= 84; }
    Wrapped(s, Apxw.FontUi, bx, by + 16, bw, Boards[i].Text, RGB(40, 60, 90));
    for (ULONG k = 0; k < ARRAYSIZE(Boards); k++)
        ToyBubble(s, MakeRect(bb.left + (bb.right - bb.left) / 2 - (LONG)ARRAYSIZE(Boards) * 9 + (LONG)k * 18, bb.bottom - 30, 12, 12),
                  k == i ? ToyColors[0] : RGB(200, 210, 225), FALSE);
    /* the restart box, or what went wrong, over the billboard */
    if (Pg == PG_RESTART || Page == PG_FAILED) {
        RECT d = MakeRect(bb.left + (bb.right - bb.left) / 2 - 210, bb.top + (bb.bottom - bb.top) / 2 - 100, 420, 200);
        GdiFillRect(s, MakeRect(d.left + 4, d.top + 4, 420, 200), ARGB(70, 0, 0, 0));
        GdiFillRect(s, d, RGB(236, 233, 216));
        GdiRoundFrame(s, d, 0, RGB(0, 60, 160));
        GdiGradientRect(s, MakeRect(d.left + 1, d.top + 1, 418, 26), RGB(0, 84, 227), RGB(61, 149, 255));
        FontDraw(s, Apxw.FontUiBold, d.left + 10, d.top + 19, "ApexOS 2003 Setup", RGB(255, 255, 255));
        if (Page == PG_FAILED) { Wrapped(s, Apxw.FontUi, d.left + 16, d.top + 50, 388, FailText, RGB(0, 0, 0)); return; }
        ULONG left = Since(RestartAt) < 10000 ? (10000 - Since(RestartAt) + 999) / 1000 : 0;
        Wrapped(s, Apxw.FontUi, d.left + 16, d.top + 50, 388, "This portion of Setup has completed successfully.\n\n"
                "Leave the ApexOS 2003 disc in its drive. Setup will continue when the computer restarts.", RGB(0, 0, 0));
        CHAR b[64];
        _snprintf(b, sizeof(b), "Setup will restart in %u second%s.", left, left == 1 ? "" : "s");
        FontDraw(s, Apxw.FontUi, d.left + 16, d.top + 134, b, RGB(0, 0, 0));
        ShDrawButton(s, MakeRect(d.right - 120, d.bottom - 40, 104, 26), "Restart Now", w->Hot == 1, w->Pressed == 1);
    }
}
static int FullHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (Pg != PG_RESTART && Page != PG_FAILED) return 0;
    LONG W = c.right - c.left, H = c.bottom - c.top;
    RECT bb = MakeRect(264, 82, W - 264 - 16, H - 82 - 36);
    RECT d = MakeRect(bb.left + (bb.right - bb.left) / 2 - 210, bb.top + (bb.bottom - bb.top) / 2 - 100, 420, 200);
    RECT b = MakeRect(d.right - 120, d.bottom - 40, 104, 26);
    return PtInRect(&b, x, y) ? 1 : 0;
}
static VOID DoRestart(VOID) { ShCloseWindow(&Full); ShExitWindows(TRUE); }
static VOID FullClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id != 1) return;
    if (Page == PG_FAILED) ShCloseWindow(&Full);
    else DoRestart();
}
static VOID FullTick(PSHWINDOW w)
{
    if (Pg == PG_PREP && Page == PG_WORK) { Step(); if (Page == PG_DONE) { Pg = PG_RESTART; RestartAt = ShTicks(); } }
    else if (Pg == PG_RESTART && ShTicks() >= RestartAt + 10000) { DoRestart(); return; }
    static ULONGLONG last;
    if (ShTicks() - last > 200 || Pg == PG_PREP) { last = ShTicks(); ShInvalidateWindow(w); }
    ShWantFrames();
}
static BOOLEAN FullQueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return Pg != PG_PREP; }

static VOID StartPrep(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Allowed) return;
    ShCloseWindow(&Win);
    Pg = PG_PREP;
    Page = PG_WORK;
    Phase = 0;
    Permille = 5;
    PageAt = ShTicks();
    strcpy(Current, "Getting ready");
    Full.Title = "ApexOS 2003 Setup";
    Full.Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    Full.Frameless = TRUE;
    Full.FixedSize = TRUE;
    Full.Dialog = TRUE;
    Full.Quiet = TRUE;
    Full.Paint = FullPaint;
    Full.HitTest = FullHit;
    Full.Click = FullClick;
    Full.Tick = FullTick;
    Full.QueryClose = FullQueryClose;
    static BOOLEAN reg;
    if (!reg) { ShRegisterWindow(&Full); reg = TRUE; }
    ShOpenWindow(&Full);
    ShSetFullScreen(&Full, TRUE);     /* over the taskbar too: Setup owns the screen now */
    ShBringToFront(&Full);
}

/* ---------------------------------------------------- the Welcome window */
enum { M_INSTALL = 1, M_TASKS, M_CHECK, M_EXIT };
static RECT MenuItem(RECT c, int i) { return MakeRect(c.left + 196, c.top + 150 + (i - 1) * 46, c.right - c.left - 220, 36); }
static RECT MenuExit(RECT c) { return MakeRect(c.right - 110, c.bottom - 44, 90, 28); }
static VOID MenuPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 92), RGB(40, 104, 210), RGB(70, 140, 235));
    GdiFillRect(s, MakeRect(c.left, c.top + 92, c.right - c.left, 4), RGB(255, 196, 60));
    GdiGradientRect(s, MakeRect(c.left, c.top + 96, 172, c.bottom - c.top - 96), RGB(214, 228, 248), RGB(170, 196, 236));
    GdiFillRect(s, MakeRect(c.left + 172, c.top + 96, c.right - c.left - 172, c.bottom - c.top - 96), RGB(255, 255, 255));
    if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect(c.left + 22, c.top + 16, 60, 60), 255);
    FontDrawGlow(s, Apxw.FontDisplay, c.left + 96, c.top + 56, "ApexOS 2003", RGB(255, 255, 255), ARGB(120, 10, 50, 140));
    FontDraw(s, Apxw.FontSmall, c.left + 98, c.top + 76, "ApexSoft", RGB(220, 232, 252));
    FontDraw(s, Apxw.FontDisplay, c.left + 196, c.top + 132, "Welcome to ApexOS 2003", RGB(20, 60, 140));
    static PCSTR const items[3] = { "Install ApexOS 2003", "Perform additional tasks", "Check system compatibility" };
    for (int i = 1; i <= 3; i++) {
        RECT r = MenuItem(c, i);
        RECT b = MakeRect(r.left, r.top + 8, 22, 22);
        ToyBubble(s, b, w->Hot == i ? ToyColors[0] : ToyColors[1], w->Hot == i);
        for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(b.left + 8 + k / 2, b.top + 5 + k, 2, 12 - 2 * k), RGB(255, 255, 255));
        FontDraw(s, w->Hot == i ? Apxw.FontUiBold : Apxw.FontUi, r.left + 34, r.top + 24, items[i - 1], w->Hot == i ? RGB(20, 60, 140) : RGB(40, 40, 40));
    }
    FontDraw(s, Apxw.FontUiBold, c.left + 18, c.top + 130, "What do you", RGB(20, 60, 140));
    FontDraw(s, Apxw.FontUiBold, c.left + 18, c.top + 148, "want to do?", RGB(20, 60, 140));
    ShDrawButton(s, MenuExit(c), "Exit", w->Hot == M_EXIT, w->Pressed == M_EXIT);
}
static int MenuHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 1; i <= 3; i++) { RECT r = MenuItem(c, i); if (PtInRect(&r, x, y)) return i; }
    RECT e = MenuExit(c);
    return PtInRect(&e, x, y) ? M_EXIT : 0;
}
static VOID OpenWizard(VOID);
static VOID MenuClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    static PCSTR const ok[] = { "OK" };
    if (id == M_EXIT) ShCloseWindow(w);
    else if (id == M_INSTALL) { ShCloseWindow(w); OpenWizard(); }
    else if (id == M_TASKS) ShMessageBox(w, "ApexOS 2003", "The additional tasks - browsing this disc and setting up a network - "
                                         "are in ApexOS 2003 itself, once it's installed.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    else if (id == M_CHECK) {
        static CHAR m[400];
        if (Page == PG_CANT) _snprintf(m, sizeof(m), "This computer can't be upgraded from this disc:\n\n%s", CantText);
        else _snprintf(m, sizeof(m), "Setup checked this computer and found no problems.\n\nYour computer is compatible with ApexOS 2003, and "
                       "the programs you've installed in %s come with you when you upgrade.", ShEditionName());
        ShMessageBox(w, "Check System Compatibility", m, Page == PG_CANT ? MB_ICON_WARNING : MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    }
}

/* ---------------------------------------------------- the wizard (Apex99's classic dialogs) */
#define HEAD_H 58
static RECT WContent(RECT c) { return (RECT){ c.left + 26, c.top + HEAD_H + 14, c.right - 26, c.bottom - 50 }; }
static RECT WBtn(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 81, c.bottom - 34, 75, 23); }   /* 0 Back, 1 Next, 2 Cancel */
static RECT WRadio(RECT c, int i) { RECT r = WContent(c); return MakeRect(r.left + 10, r.top + 92 + i * 26, r.right - r.left - 20, 22); }
static RECT WDrop(RECT c) { RECT r = WContent(c); return MakeRect(r.left + 130, r.top + 56, 230, 22); }
static RECT WLic(RECT c) { RECT r = WContent(c); return MakeRect(r.left, r.top + 4, r.right - r.left, r.bottom - r.top - 64); }
static RECT WKey(RECT c) { RECT r = WContent(c); return MakeRect(r.left + 100, r.top + 98, 290, 22); }

static VOID Sunken(PSURFACE s, RECT r)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), RGB(255, 255, 255));
}
static VOID RadioDot(PSURFACE s, LONG x, LONG y, BOOLEAN On)
{
    GdiRoundRect(s, MakeRect(x, y, 13, 13), 6, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiRoundFrame(s, MakeRect(x, y, 13, 13), 6, RGB(128, 128, 128));
    if (On) GdiRoundRect(s, MakeRect(x + 4, y + 4, 5, 5), 2, RGB(0, 0, 0), RGB(0, 0, 0));
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(212, 208, 200));
    RECT head = { c.left, c.top, c.right, c.top + HEAD_H };
    GdiFillRect(s, head, RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(c.left, head.bottom, c.right - c.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(c.left, head.bottom + 1, c.right - c.left, 1), RGB(255, 255, 255));
    if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect(c.right - 56, c.top + 8, 42, 42), 255);
    static PCSTR const titles[] = { "Welcome to ApexOS 2003 Setup", "License Agreement", "Your Product Key", "Upgrade Report",
                                    "Get Updated Setup Files", "Get Updated Setup Files" };
    static PCSTR const subs[] = { "Setup can upgrade the ApexOS on this computer, or install a new copy.",
                                  "Read the following agreement. To continue with Setup, you must accept it.",
                                  "Your product key uniquely identifies your copy of ApexOS 2003.",
                                  "Setup checks your computer for programs and devices that might not work with ApexOS 2003.",
                                  "Updated files make sure Setup has the latest fixes.", "Setup is checking for updated files." };
    int t = Page == PG_CANT ? 0 : Pg - PG_TYPE;
    if (t < 0 || t > 5) t = 0;
    FontDraw(s, Apxw.FontUiBold, c.left + 22, c.top + 22, Page == PG_CANT ? "ApexOS 2003 Setup" : titles[t], RGB(0, 0, 0));
    FontDrawFit(s, Apxw.FontUi, c.left + 38, c.top + 42, Page == PG_CANT ? "Setup can't upgrade this computer." : subs[t], RGB(0, 0, 0), c.right - c.left - 110);
    RECT r = WContent(c);
    LONG mw = r.right - r.left;
    ULONG ink = RGB(0, 0, 0);
    if (Page == PG_CANT) {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, CantText, ink);
    } else switch (Pg) {
    case PG_TYPE: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, "Setup will guide you through installing or upgrading ApexOS 2003. To begin, select an installation type.", ink);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 72, "Installation Type:", ink);
        RECT d = WDrop(c);
        GdiFillRect(s, d, RGB(255, 255, 255));
        Sunken(s, d);
        FontDraw(s, Apxw.FontUi, d.left + 5, d.top + 16, TypeSel == 0 ? "Upgrade (Recommended)" : "New Installation (Advanced)", ink);
        ShDrawButton(s, MakeRect(d.right - 19, d.top + 2, 17, 18), "", FALSE, FALSE);
        for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(d.right - 14 + k, d.top + 9 + k, 7 - 2 * k, 1), RGB(0, 0, 0));
        Wrapped(s, Apxw.FontUi, r.left, r.top + 108, mw, TypeSel == 0 ?
                "Upgrade replaces Apex99 with ApexOS 2003 and keeps your existing files, settings and programs." :
                "A new installation replaces what's on drive C:. To install a new copy, restart the computer from this disc: "
                "your files, settings and programs are not kept.", ink);
        if (DropOpen) {
            for (int i = 0; i < 2; i++) {
                RECT o = MakeRect(d.left, d.bottom + i * 20, d.right - d.left, 20);
                GdiFillRect(s, o, i == TypeSel ? RGB(10, 36, 106) : RGB(255, 255, 255));
                FontDraw(s, Apxw.FontUi, o.left + 5, o.top + 15, i == 0 ? "Upgrade (Recommended)" : "New Installation (Advanced)",
                         i == TypeSel ? RGB(255, 255, 255) : ink);
            }
            GdiRoundFrame(s, MakeRect(d.left, d.bottom, d.right - d.left, 40), 0, RGB(0, 0, 0));
        }
        break;
    }
    case PG_LICENSE: {
        RECT l = WLic(c);
        GdiFillRect(s, l, RGB(255, 255, 255));
        Sunken(s, l);
        RECT clip = s->Clip, lc;
        IntersectRect(&lc, &clip, &(RECT){ l.left + 2, l.top + 2, l.right - 2, l.bottom - 2 });
        GdiSetClip(s, &lc);
        Wrapped(s, Apxw.FontSmall, l.left + 6, l.top + 16 - LicTop, l.right - l.left - 14, LicText, ink);
        GdiSetClip(s, &clip);
        RadioDot(s, r.left + 4, l.bottom + 12, Accepted);
        FontDraw(s, Apxw.FontUi, r.left + 24, l.bottom + 23, "I accept this agreement", ink);
        RadioDot(s, r.left + 4, l.bottom + 36, !Accepted);
        FontDraw(s, Apxw.FontUi, r.left + 24, l.bottom + 47, "I don't accept this agreement", ink);
        break;
    }
    case PG_KEY:
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, "Type the 25-character product key that came with your ApexOS 2003 disc. "
                "It's on the back of the disc's case, or in the README that came with it.", ink);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 114, "Product key:", ink);
        ShEditPaint(s, WKey(c), &KeyEdit, TRUE, ((ULONG)ShTicks() / 500) & 1);
        if (KeyMsg[0]) Wrapped(s, Apxw.FontUi, r.left, r.top + 140, mw, KeyMsg, RGB(170, 0, 0));
        break;
    case PG_REPORT: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, "Setup can show you a report of programs and devices on this computer that may "
                "not work with ApexOS 2003. Choose how much of the report to see.", ink);
        static PCSTR const opts[3] = { "Show me hardware issues and a limited set of software issues (Recommended)", "Show me the full report", "Do not show me the report" };
        for (int i = 0; i < 3; i++) { RECT o = WRadio(c, i); RadioDot(s, o.left, o.top + 4, ReportSel == i); FontDrawFit(s, Apxw.FontUi, o.left + 20, o.top + 15, opts[i], ink, o.right - o.left - 20); }
        break;
    }
    case PG_DYNAMIC: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, "Setup can download updated setup files over the Internet, if this computer is connected.", ink);
        static PCSTR const opts[2] = { "Yes, download the updated Setup files (Recommended)", "No, skip this step and continue installing ApexOS 2003" };
        for (int i = 0; i < 2; i++) { RECT o = WRadio(c, i); RadioDot(s, o.left, o.top + 4, DynSel == i); FontDrawFit(s, Apxw.FontUi, o.left + 20, o.top + 15, opts[i], ink, o.right - o.left - 20); }
        break;
    }
    case PG_CHECKING: {
        ULONG ms = Since(PageAt);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 10, mw, ms < 3000 ? "Setup is connecting to the ApexSoft Update site..." :
                "There are no updated files for ApexOS 2003 Setup. Setup will continue with the files on this disc.", ink);
        RECT b = MakeRect(r.left, r.top + 70, mw, 16);
        GdiFillRect(s, b, RGB(255, 255, 255));
        Sunken(s, b);
        LONG n = (LONG)MIN(ms, 4000u) * (mw - 4) / 4000;
        for (LONG x = 0; x + 8 <= n; x += 10) GdiFillRect(s, MakeRect(b.left + 2 + x, b.top + 2, 8, 12), RGB(10, 36, 106));
        break;
    }
    }
    GdiFillRect(s, MakeRect(c.left + 10, c.bottom - 44, c.right - c.left - 20, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(c.left + 10, c.bottom - 43, c.right - c.left - 20, 1), RGB(255, 255, 255));
    BOOLEAN busy = Pg == PG_CHECKING;
    if (Page != PG_CANT) ShDrawButton(s, WBtn(c, 0), "< Back", w->Hot == EL_BACK && Pg != PG_TYPE && !busy, w->Pressed == EL_BACK);
    if (Page != PG_CANT) ShDrawButton(s, WBtn(c, 1), "Next >", w->Hot == EL_NEXT && !busy, w->Pressed == EL_NEXT);
    ShDrawButton(s, WBtn(c, 2), Page == PG_CANT ? "Close" : "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT b;
    if (Page != PG_CANT) {
        if (Pg == PG_TYPE && DropOpen) {
            RECT d = WDrop(c);
            for (int i = 0; i < 2; i++) { b = MakeRect(d.left, d.bottom + i * 20, d.right - d.left, 20); if (PtInRect(&b, x, y)) return 30 + i; }
        }
        b = WBtn(c, 0); if (PtInRect(&b, x, y)) return EL_BACK;
        b = WBtn(c, 1); if (PtInRect(&b, x, y)) return EL_NEXT;
        if (Pg == PG_TYPE) { b = WDrop(c); if (PtInRect(&b, x, y)) return 20; }
        if (Pg == PG_LICENSE) {
            RECT l = WLic(c), r = WContent(c);
            b = MakeRect(r.left, l.bottom + 8, 240, 20); if (PtInRect(&b, x, y)) return 21;
            b = MakeRect(r.left, l.bottom + 32, 240, 20); if (PtInRect(&b, x, y)) return 22;
        }
        if (Pg == PG_REPORT || Pg == PG_DYNAMIC)
            for (int i = 0; i < (Pg == PG_REPORT ? 3 : 2); i++) { b = WRadio(c, i); if (PtInRect(&b, x, y)) return 40 + i; }
        if (Pg == PG_KEY) { b = WKey(c); if (PtInRect(&b, x, y)) return 23; }
    }
    b = WBtn(c, 2); if (PtInRect(&b, x, y)) return EL_CANCEL;
    return 0;
}

static VOID CancelAnswer(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); if (Button == 0) ShCloseWindow(&Win); }
static VOID GoNext(VOID)
{
    static PCSTR const ok[] = { "OK" };
    switch (Pg) {
    case PG_TYPE:
        if (TypeSel == 1) {
            ShMessageBox(&Win, "ApexOS 2003 Setup", "To install a new copy of ApexOS 2003, restart the computer and start it from this disc. "
                         "Setup will then ask where to install it.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
            return;
        }
        Pg = PG_LICENSE; break;
    case PG_LICENSE: if (!Accepted) return; Pg = PG_KEY; ShEditSet(&KeyEdit, "", FALSE); KeyMsg[0] = 0; break;
    case PG_KEY:
        if (!KeyGood(KeyEdit.Text)) { strcpy(KeyMsg, "The product key you typed isn't valid. Check it against the one that came with the disc, and type it again."); return; }
        Pg = PG_REPORT; break;
    case PG_REPORT:
        if (ReportSel != 2)
            ShMessageBox(&Win, "Upgrade Report", "Setup found no hardware or software on this computer that won't work with ApexOS 2003.\n\n"
                         "Your programs, settings and files will be kept.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        Pg = PG_DYNAMIC; break;
    case PG_DYNAMIC:
        if (DynSel == 0) { Pg = PG_CHECKING; PageAt = ShTicks(); break; }
        __attribute__((fallthrough));      /* on to the copying */
    case PG_CHECKING:
        if (ShIsAdmin()) StartPrep(NULL, TRUE);
        else ShElevate("ApexOS 2003 Setup", BigIcon ? BigIcon : ShIcons.Setup, StartPrep, NULL);
        return;
    }
    ShInvalidateWindow(&Win);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == 20) { DropOpen = !DropOpen; ShInvalidateWindow(w); return; }
    if (id == 30 || id == 31) { TypeSel = id - 30; DropOpen = FALSE; ShInvalidateWindow(w); return; }
    DropOpen = FALSE;
    if (Pg == PG_CHECKING && ShTicks() - PageAt < 4000 && id != EL_CANCEL) return;
    switch (id) {
    case EL_CANCEL: {
        if (Page == PG_CANT) { ShCloseWindow(w); return; }
        static PCSTR const yn[] = { "Yes", "No" };
        ShMessageBox(w, "ApexOS 2003 Setup", "Are you sure you want to cancel Setup? Your computer won't be changed.", MB_ICON_QUESTION, yn, 2, 1, 1, CancelAnswer, NULL);
        return;
    }
    case EL_BACK:
        if (Pg == PG_CHECKING) Pg = PG_DYNAMIC; else if (Pg > PG_TYPE) Pg--;
        break;
    case EL_NEXT: GoNext(); return;
    case 21: Accepted = TRUE; break;
    case 22: Accepted = FALSE; break;
    case 40: case 41: case 42: if (Pg == PG_REPORT) ReportSel = id - 40; else DynSel = id - 40; break;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x01) { Click(w, EL_CANCEL, 0, 0, FALSE); return; }
    if (k->Ch == '\n') { Click(w, Page == PG_CANT ? EL_CANCEL : EL_NEXT, 0, 0, FALSE); return; }
    if (Pg == PG_KEY && ShEditKey(&KeyEdit, k)) { KeyMsg[0] = 0; ShInvalidateWindow(w); return; }
    if (Pg == PG_LICENSE && (k->Ch == 'a' || k->Ch == 'A' || k->Ch == 'd' || k->Ch == 'D')) { Accepted = k->Ch == 'a' || k->Ch == 'A'; ShInvalidateWindow(w); return; }
    if (Pg == PG_LICENSE && k->E0 && (k->Code == 0x51 || k->Code == 0x50)) { LicTop += k->Code == 0x51 ? 120 : 16; ShInvalidateWindow(w); }
    if (Pg == PG_LICENSE && k->E0 && (k->Code == 0x49 || k->Code == 0x48)) { LicTop = MAX(0L, LicTop - (k->Code == 0x49 ? 120 : 16)); ShInvalidateWindow(w); }
}
static VOID Wheel(PSHWINDOW w, LONG Delta) { if (Pg == PG_LICENSE) { LicTop = MAX(0L, MIN(LicTop - Delta / 2, 600L)); ShInvalidateWindow(w); } }
static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    if ((Pg == PG_CHECKING || Pg == PG_KEY) && ShTicks() - last > 250) { last = ShTicks(); ShInvalidateWindow(w); }
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return TRUE; }

static VOID OpenWizard(VOID)
{
    Pg = PG_TYPE;
    static BOOLEAN reg;
    if (!reg) {
        Win.Title = "ApexOS 2003 Setup";
        Win.Icon = ShIcons.Setup;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 520) / 2, wa.top + (wa.bottom - wa.top - 400) / 2, 520, 400);
        Win.FixedSize = TRUE;
        Win.Paint = Paint;
        Win.HitTest = HitTest;
        Win.Click = Click;
        Win.Key = Key;
        Win.Wheel = Wheel;
        Win.Tick = Tick;
        Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
        reg = TRUE;
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    wcsncpy(Disc, Args->Folder, ARRAYSIZE(Disc) - 2);
    SIZE_T n = wcslen(Disc);
    if (n && Disc[n - 1] != L'\\') { Disc[n] = L'\\'; Disc[n + 1] = 0; }
    if (Args->FirstRun) {
        WCHAR ip[96];
        _snwprintf(ip, ARRAYSIZE(ip), L"%sAPEX\\SYSTEM32\\ICONS\\SETUP.AIM", Disc);
        BigIcon = ShLoadImageFile(ip);
        Menu.Title = "Welcome to ApexOS 2003";
        Menu.Icon = ShIcons.Setup;
        RECT wa = ShWorkArea();
        Menu.Rect = MakeRect(wa.left + (wa.right - wa.left - 600) / 2, wa.top + (wa.bottom - wa.top - 420) / 2, 600, 420);
        Menu.FixedSize = TRUE;
        Menu.Paint = MenuPaint;
        Menu.HitTest = MenuHit;
        Menu.Click = MenuClick;
        ShRegisterWindow(&Menu);
    }
    if (Pg == PG_PREP || Pg == PG_RESTART) return STATUS_SUCCESS;     /* already on its way */
    {   /* ApexOS 2003's own start-up sound, from the disc, as its Setup opens */
        static PVOID wave;
        static ULONG waveSize;
        WCHAR wp[96];
        _snwprintf(wp, ARRAYSIZE(wp), L"%sAPEX\\MEDIA\\STARTUP.WAV", Disc);
        if (!wave && !NT_SUCCESS(IoReadWholeFile(wp, &wave, &waveSize))) wave = NULL;
        if (wave) ApxwPlaySound(wave, waveSize, 256);
    }
    Check();
    ShOpenWindow(&Menu);
    ShBringToFront(&Menu);
    return STATUS_SUCCESS;
}
