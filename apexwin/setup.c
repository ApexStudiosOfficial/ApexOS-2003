/*
 * setup.c - ApexOS Setup, the counterpart of Windows Setup.
 *
 * Started from the disc, ApexOS comes up in the Setup environment (like Windows PE):
 * no taskbar, desktop or Start menu, only this wizard on the Setup background.
 * Shift+F10 opens a Command Prompt. "Try ApexOS without installing" goes on to
 * the desktop, where an icon brings Setup back as an ordinary window.
 *
 *   Welcome        Install now / Repair your computer / Try ApexOS
 *   Product key    25 characters; the key picks the edition (prodkey.c)
 *   License        the terms, to accept
 *   Type           Upgrade (an ApexOS found on disk 0) or Custom
 *   Where          the disk utility: disks, partitions and unallocated space;
 *                  New, Delete, Format, Refresh
 *   Features       what to install besides the core
 *   Account        user name, password, picture, computer name
 *   Personalize    theme and desktop background, with a preview
 *   Summary        ready to install
 *   Installing     copy, features, boot manager, settings
 *   Restart        counts down from 10 and restarts into the installed system
 *
 *   Repair: Startup Repair (rewrites the boot manager for an installed ApexOS),
 *           Disk Utility, Command Prompt, Restart.
 *
 * Disk layout after Setup (disk 0, MBR):
 *
 *   sector 0              ApexOS MBR code + the partition table
 *   sectors 1..63         APXLDR, its boot table rewritten for the hard disk
 *   sectors 64..          the boot modules (kernel, fonts, cursor, orb), compressed
 *   partitions            the one ApexOS is on is marked active; its \ApexOS is
 *                         \SystemRoot and it becomes C: when ApexOS starts
 *
 * The boot area is the gap in front of the first partition (4 MB when ApexOS made
 * the partition), which nothing else uses. ApexOS installs to disk 0, the disk the
 * computer starts from.
 */
#include "shell.h"

/* Apex99 Setup shows the coloured logo (the black mark if a disc has no colour one; an older disc: the orb) */
#define SETUP_LOGO       (Apxw.Logo ? Apxw.Logo : Apxw.LogoBlack ? Apxw.LogoBlack : Apxw.OrbBig)
#define FontHead FontUiBold          /* the exterior pages' heading (Windows 2000's: bold, not big) */
#define SETUP_LOGO_SMALL (Apxw.Logo ? Apxw.Logo : Apxw.LogoBlack ? Apxw.LogoBlack : Apxw.Orb)
#include "../boot/inc/apxlz.h"

enum {
    PG_WELCOME, PG_KEY, PG_LICENSE, PG_TYPE, PG_DISK, PG_FEATURES, PG_ICONS, PG_ACCOUNT, PG_PERSONALIZE, PG_SUMMARY,
    PG_INSTALL, PG_DONE, PG_FAILED, PG_REPAIR, PG_REPAIRING,
    PG_FB_WELCOME, PG_FB_NETWORK, PG_FB_THANKS,         /* First Boot (with PG_ACCOUNT and PG_PERSONALIZE) */
    PG_FB_EXTRAS,                                       /* Ultimate: Apex Office and Apex Games going in (Milestone 38) */
    PG_GUIWELCOME,                                      /* Apex99: the wizard's start after the text screens' restart */
    PG_REGION, PG_NAME, PG_COMPUTER, PG_DATETIME, PG_NETWORK, PG_WORKGROUP,     /* ...and Windows 2000's pages */
};
enum {
    E_NEXT = EL_FIRST, E_BACK, E_INSTALLNOW, E_REPAIR, E_TRY, E_KEY, E_ACCEPT, E_LICTEXT, E_UPGRADE, E_CUSTOM,
    E_REFRESH, E_DELETE, E_FORMAT, E_NEW, E_SIZE, E_APPLY, E_CANCELNEW, E_USER, E_PW, E_PW2, E_PC,
    E_REP_STARTUP, E_REP_CMD, E_REP_DISK, E_REP_RESTART, E_TABLE, E_NETLOC, E_NETLOC2, E_NETLOC3, E_NETRETRY,
    E_ICON_OFFICE, E_ICON_GAMES, E_FS_FAT32, E_FS_EXFAT, E_FS_NTFS, E_CANCEL,
    E_OWNER, E_ORG, E_DATE, E_TIME, E_ZONE, E_LOCALE, E_NETTYP, E_NETCUS, E_WGNO, E_WGYES, E_WGNAME,
    E_ROW = EL_FIRST + 100, E_FEAT = EL_FIRST + 140, E_PIC = EL_FIRST + 160, E_THEME = EL_FIRST + 180,
    E_WALL = EL_FIRST + 240,                /* after E_THEME's SH_THEME_COUNT */
};

#define LDR_LBA         1
#define LDR_MAX_SECTORS 62
#define MODULES_LBA     64
#define MIN_PART_SECTORS 70000          /* ~34 MB: the smallest FAT32 volume */
#define NEW_FIRST_LBA   65536           /* a partition at the start of a disk leaves 32 MB for the boot manager (4 MB before
                                           Milestone 38; disks partitioned then still fit, tools/chkbootarea.py checks) */

SHWINDOW SetupWindow;

static int Page;
static BOOLEAN DiskUtilityOnly;         /* the disk page opened from Repair */
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink, LastPoll;
static ULONG Frame;
static int WelcomeChoice;               /* the welcome page's options: 0 install, 1 repair, 2 try */
static int TypeChoice = 1;              /* 0 upgrade, 1 clean install */

/* product key */
static CHAR KeyRaw[26];
static int KeyEdition = ED_NONE;
static BOOLEAN KeyWrongDisc;            /* a good key, for another edition's disc (or the other architecture) */
static int KeyFoundEdition = ED_NONE, KeyFoundArch;   /* what a key that doesn't fit this disc is for */

/* the features ApexOS Server doesn't have (Paint, Browser, Media, Games) */
static int SetupEdition(VOID);
static BOOLEAN NotInEdition(int i);
/* Apex Office and Apex Games: only ApexOS Ultimate's disc has them */
static BOOLEAN UltimateMissing(int i);
/* Embedded (Milestone 38) leaves out everything but the core: Paint, Browser, Media, Games,
   the pictures, sounds and voices */
static BOOLEAN NotInEdition(int i)
{
    BOOLEAN school = KeyEdition == ED_STUDENT || KeyEdition == ED_EDUCATOR;      /* Milestone 39: Thundershock, not the rest */
    return (KeyEdition == ED_SERVER && i >= 1 && i <= 4) || (KeyEdition == ED_EMBEDDED && i >= 1 && i <= 7) ||
           (school && i >= 1 && i <= 7 && i != 2) || UltimateMissing(i);
}
/* an extra this edition builds in: Apex Office on Ultimate and Business, Apex Games on Ultimate */
static BOOLEAN ExtraAllowed(int i);

/* why a good key doesn't fit this disc */
static VOID KeyWrongText(PCHAR b, ULONG Size)
{
    CHAR disc[48];
    if (ShDiscEdition != ED_NONE) _snprintf(disc, sizeof(disc), "ApexOS 2003 %s (%s)", ShEditionNames[ShDiscEdition], ShArchNames[ShDiscArch]);
    else _snprintf(disc, sizeof(disc), "ApexOS 2003 (%s)", ShArchNames[ShDiscArch]);
    if (KeyFoundArch == ARCH_LEGACY)
        _snprintf(b, Size, "The product key is incorrect. It's a key from an older ApexOS 2003 (Milestone 19 or before); "
                  "type a key for %s from docs\\ProductKeys.txt.", disc);
    else
        _snprintf(b, Size, "The product key is incorrect. It's for ApexOS 2003 %s (%s), and this disc installs %s. "
                  "Type a key for %s, or use the %s disc.", ShEditionNames[KeyFoundEdition], ShArchNames[KeyFoundArch], disc, disc,
                  ShEditionNames[KeyFoundEdition]);
}

/* license */
static BOOLEAN Accepted;
static LONG LicScroll, LicHeight;

/* install type */
static BOOLEAN Upgrade;

/* the disks: one row per partition and per stretch of unallocated space */
typedef struct _DROW {
    UCHAR Disk;
    BOOLEAN Free;                       /* unallocated space */
    BOOLEAN DiskHeader;                 /* a disk without a partition table: all unallocated */
    ULONG Part;                         /* partition slot (1..4) */
    ULONGLONG Start, Sectors;
    UCHAR Type;
    BOOLEAN Active;
    WCHAR Letter;
    CHAR Label[16];
    BOOLEAN Formatted;                  /* has a file system ApexOS reads */
    ULONGLONG FreeBytes;
    BOOLEAN HasApex;
    CHAR Fs[8];                         /* its file system: FAT32, exFAT, NTFS... */
    BOOLEAN HasApex97;                  /* ApexOS 2003: Apex97 (on APEX-DOS) is installed here (\APEX97\APEX97.EXE) */
    CHAR Product[24];                   /* what the ApexOS here calls itself (EDITION.INI's Product=): "Apex99", "ApexOS 2003" */
} DROW;
#define MAX_ROWS 24
static DROW Rows[MAX_ROWS];
static int RowCount, RowSel = -1, RowTop;
static ULONG DiskCount;
static BOOLEAN NewOpen;                 /* the size box for "New" is showing */
static SH_EDIT SizeEdit;
static CHAR DiskMsg[240];
static BOOLEAN DiskMsgBad;
static int Target = -1;                 /* the row ApexOS goes to */
static DROW TargetRow;

/* features */
typedef struct _FEATURE {
    PCSTR Key, Name, Description;
    PCWSTR Paths[3];                    /* under \APEX, for the size */
    BOOLEAN Required;
    BOOLEAN Ultimate;                   /* ApexOS Ultimate's (Milestone 38): from \APEX\EXTRAS, set up at First Boot */
    PCSTR Product;                      /* ...and the product its Setup installs */
    PCWSTR Setup;                       /* ...and that Setup, under \APEX (and \SystemRoot once copied) */
} FEATURE;
static const FEATURE Features[] = {
    { "Core", "ApexOS 2003", "The system, fonts, icons, the desktop and the themes' sounds",
      { L"SYSTEM32", L"FONTS", L"CURSORS" }, TRUE },
    { "Paint", "Apex Paint", "Draw pictures and save them as BMP files", { NULL }, FALSE },
    { "Browser", "Apex Thundershock", "Browse the web", { NULL }, FALSE },
    { "Media", "Photos and Media Player", "With the Sample Pictures, Music and Videos", { L"MEDIA\\PICTURES", L"MEDIA\\MUSIC", L"MEDIA\\VIDEOS" }, FALSE },
    { "Games", "Games", "Solitaire, FreeCell, Minesweeper, Mahjong, War and 3D Pinball", { L"PINBALL" }, FALSE },
    { "Backgrounds", "Desktop backgrounds", "All the pictures; without them, only the background you pick", { L"WEB" }, FALSE },
    { "Sounds", "More sound schemes", "Space, Underwater and Field", { L"MEDIA\\SPACE", L"MEDIA\\SEA", L"MEDIA\\FIELD" }, FALSE },
    { "Speech", "Voices", "Rick, Sally and Alan, for programs that speak (Kal is always there)", { L"SPEECH" }, FALSE },
    { "Office", "Apex Office", "Write, Sheets, Show, Mail and the rest of Apex Office Complete", { L"EXTRAS\\OFFICE" }, FALSE,
      TRUE, "Apex Office", L"EXTRAS\\OFFICE\\SETUP.EXE" },
    { "ApexGames", "Apex Games", "ClassiCube, RetroArch and UZDoom", { L"EXTRAS\\GAMES" }, FALSE,
      TRUE, "ClassiCube", L"EXTRAS\\GAMES\\SETUP.EXE" },
};
#define FEATURE_COUNT ((int)ARRAYSIZE(Features))
static BOOLEAN FeatOn[FEATURE_COUNT];
static ULONGLONG FeatBytes[FEATURE_COUNT];
static BOOLEAN FeatMeasured;
static BOOLEAN FeatOnDisc[16];          /* an Ultimate feature: is its Setup on this disc? */
static BOOLEAN DeskIcon[16];            /* an Ultimate feature: its icons on the desktop when Setup is done? */
static int ExtraNow = -1;               /* First Boot: the Ultimate feature being set up */
static ULONGLONG ExtraSince;
static BOOLEAN ExtraPending[16], ExtraDesk[16];
static BOOLEAN FeatWanted(int i);
static VOID NextExtra(VOID);

/* account */
static SH_EDIT UserEdit, PwEdit, Pw2Edit, PcEdit;
/* Apex99's Windows 2000 pages: the owner, the date and time, the workgroup */
static SH_EDIT OwnerEdit, OrgEdit, DateEdit, TimeEdit, WgEdit;
static int ZoneSel, LocaleSel;
static BOOLEAN NetCustom;
static CHAR GuiMsg[160];
static PCSTR const Locales[] = { "English (United States)", "English (United Kingdom)", "English (Canada)", "English (Australia)",
                                 "French (France)", "German (Germany)", "Spanish (Spain)", "Italian (Italy)" };
enum { CMD_ZONE = 1000, CMD_LOCALE = 1200 };
static int Focus = E_USER;
static BOOLEAN PcTouched;
static ULONG Picture = 1;
static CHAR AccountMsg[160];

/* personalize */
static ULONG ThemeSel = SH_DEFAULT_THEME;
static int SetupEdition(VOID);
/* the themes the edition being installed comes with, one after another (Server: only Classic) */
static int SlotTheme(int Slot)
{
    for (ULONG i = 0; i < SH_THEME_COUNT; i++)
        if (ShThemeAllowedFor(SetupEdition(), i) && !Slot--) return (int)i;
    return -1;
}
static VOID FixThemeSel(VOID) { if (!ShThemeAllowedFor(SetupEdition(), ThemeSel)) ThemeSel = ShFirstAllowedTheme(SetupEdition()); }
static int WallSel = -1;                /* -1 the theme's own, 0..11 a picture, 100+ a colour */
static PAPXIMAGE Thumbs[SH_THEME_COUNT];
static const ULONG WallColors[4] = { RGB(26, 72, 128), RGB(0, 110, 120), RGB(90, 40, 120), RGB(60, 60, 70) };

/* the work, run by a worker thread */
enum { OP_NONE, OP_INSTALL, OP_DELETE, OP_FORMAT, OP_CREATE, OP_REPAIR, OP_TEXTCOPY };
static volatile int Op;
static volatile BOOLEAN Busy, OpDone;
static volatile NTSTATUS OpStatus;
static int OpRow;
static ULONGLONG OpSectors;
/* the file system Setup formats with (Milestone 38): FAT32, exFAT or NTFS (IO_FS_*) */
static ULONG FsChoice = IO_FS_FAT32;
static PCSTR const FsNames[] = { "FAT32", "exFAT", "NTFS" };
#define ESP_SECTORS (100 * 2048)        /* "System Reserved" in front of an exFAT or NTFS ApexOS: FAT32 for UEFI PCs */
static BOOLEAN IsFatType(UCHAR t) { return t == 0x0B || t == 0x0C || t == 0x0E || t == 0x06 || t == 0xEF; }
static volatile int Step;
static volatile ULONG Permille;
static CHAR Current[160];
static CHAR FailText[300];
static CHAR RepairText[300];
static ULONGLONG TotalBytes, CopiedBytes;
static WCHAR TargetLetter;
static ULONGLONG DoneAt;
static BOOLEAN Restarting;              /* Setup restarts the computer: let it close */
static BOOLEAN FirstBoot;               /* the First Boot pages (account, theme, network, thank you) */
static BOOLEAN GuiPhase;                /* Apex99: the wizard after the text screens copied the files and restarted (GUISETUP.INI) */
static int SetupEdition(VOID) { return FirstBoot ? ShEffectiveEdition() : KeyEdition; }
static int NetLocation;                 /* First Boot: 0 Home, 1 Work, 2 Public */
static volatile BOOLEAN NetChecking;
static ULONGLONG FinishAt;

/* ================================================================ helpers */
static LONG Wrapped(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color)
{
    CHAR line[200];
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
        if (*p == '\n' || *p == ' ') p++;
        if (s) FontDraw(s, f, x, y, line, Color);
        y += f->LineHeight + 4;
    }
    return y;
}

static BOOLEAN FileExists(PCWSTR P)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, P, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static BOOLEAN DirExists(PCWSTR P)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, P, FILE_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID Join(PWCHAR Out, PCWSTR Dir, PCWSTR Name)
{
    wcscpy(Out, Dir);
    SIZE_T n = wcslen(Out);
    if (n && Out[n - 1] != '\\') { Out[n++] = '\\'; Out[n] = 0; }
    if (wcslen(Out) + wcslen(Name) < 259) wcscat(Out, Name);
}

static VOID LetterPath(PWCHAR Out, WCHAR Letter, PCWSTR Rest)
{
    Out[0] = Letter;
    Out[1] = ':';
    Out[2] = '\\';
    wcscpy(Out + 3, Rest);
}

/* the drive the system is running from (it has \BOOT\APXLDR.BIN and \APEX) */
static BOOLEAN FindMedia(PWCHAR Root)
{
    for (WCHAR l = 'D'; l <= 'Z'; l++) {
        WCHAR a[40] = L"X:\\BOOT\\APXLDR.BIN", b[48] = L"X:\\APEX\\SYSTEM32\\APEXKRNL.EXE";
        a[0] = b[0] = l;
        if (FileExists(a) && FileExists(b)) { Root[0] = l; Root[1] = ':'; Root[2] = '\\'; Root[3] = 0; return TRUE; }
    }
    return FALSE;
}

static VOID MsgBox(PCSTR Text, SH_MB_ICON Icon)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(&SetupWindow, "Install ApexOS 2003", Text, Icon, ok, 1, 0, 0, NULL, NULL);
}

static ULONG Mb(ULONGLONG Sectors) { return (ULONG)(Sectors / 2048); }

static VOID SizeText(PCHAR Out, ULONG Size, ULONGLONG Bytes)
{
    if (Bytes >= 1024ull * 1024 * 1024) {
        ULONG t = (ULONG)(Bytes * 10 / (1024ull * 1024 * 1024));
        _snprintf(Out, Size, "%u.%u GB", t / 10, t % 10);
    } else {
        ULONG t = (ULONG)(Bytes * 10 / (1024 * 1024));
        _snprintf(Out, Size, "%u.%u MB", t / 10, t % 10);
    }
}

/* ================================================================ the disks */
static VOID FillVolumeInfo(DROW *r)
{
    if (!r->Letter) return;
    WCHAR root[8] = L"X:\\";
    root[0] = r->Letter;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) return;
    r->Formatted = TRUE;
    FILE_FS_SIZE_INFORMATION si;
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation)))
        r->FreeBytes = si.AvailableAllocationUnits.QuadPart * si.SectorsPerAllocationUnit * si.BytesPerSector;
    UCHAR vb[sizeof(FILE_FS_VOLUME_INFORMATION) + 64];
    FILE_FS_VOLUME_INFORMATION *vi = (PVOID)vb;
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, vi, sizeof(vb), FileFsVolumeInformation)))
        ShUtf16ToUtf8(r->Label, sizeof(r->Label), vi->VolumeLabel, MIN(vi->VolumeLabelLength / 2, 15u));
    FILE_FS_ATTRIBUTE_INFORMATION ai;
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &ai, sizeof(ai), FileFsAttributeInformation)))
        ShUtf16ToUtf8(r->Fs, sizeof(r->Fs), ai.FileSystemName, MIN(ai.FileSystemNameLength / 2, 7u));
    ZwClose(h);
    WCHAR k[48];
    LetterPath(k, r->Letter, L"ApexOS\\SYSTEM32\\APEXKRNL.EXE");
    r->HasApex = FileExists(k);
    LetterPath(k, r->Letter, L"APEX97\\APEX97.EXE");
    r->HasApex97 = !r->HasApex && FileExists(k);
    r->Product[0] = 0;
    if (r->HasApex) {
        PCHAR d; ULONG n;
        LetterPath(k, r->Letter, L"ApexOS\\EDITION.INI");
        if (NT_SUCCESS(IoReadWholeFile(k, (PVOID *)&d, &n))) {
            for (ULONG i = 0; i + 8 < n; i++) if (!_strnicmp(d + i, "Product=", 8)) {
                ULONG m = 0;
                for (ULONG j = i + 8; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < sizeof(r->Product); j++) r->Product[m++] = d[j];
                r->Product[m] = 0;
                break;
            }
            ExFreePool(d);
        }
        if (!r->Product[0]) strcpy(r->Product, "ApexOS");
    }
}

static VOID AddFree(UCHAR Disk, ULONGLONG Start, ULONGLONG End, BOOLEAN AtStart)
{
    if (RowCount >= MAX_ROWS) return;
    ULONGLONG s = AtStart ? MAX(Start, (ULONGLONG)NEW_FIRST_LBA) : (Start + 2047) & ~2047ull;
    if (End > 0xFFFFFFFFull) End = 0xFFFFFFFFull;
    if (End <= s || End - s < 16 * 2048) return;            /* less than 16 MB: not worth showing */
    DROW *r = &Rows[RowCount++];
    memset(r, 0, sizeof(*r));
    r->Disk = Disk;
    r->Free = TRUE;
    r->Start = s;
    r->Sectors = End - s;
}

static VOID ScanDisks(VOID)
{
    /* keep the selection where it was */
    DROW keep = RowSel >= 0 && RowSel < RowCount ? Rows[RowSel] : (DROW){ 0 };
    BOOLEAN hadSel = RowSel >= 0 && RowSel < RowCount;
    RowCount = 0;
    DiskCount = 0;
    if (KeHasBootOption("/NODISK")) { RowSel = -1; return; }
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'tuSA');
    if (!lay) return;
    for (ULONG d = 0; d < 4; d++) {
        if (!NT_SUCCESS(IoQueryDiskLayout(d, lay))) continue;
        DiskCount = d + 1;
        if (!lay->Initialized || !lay->Count) {
            AddFree((UCHAR)d, 0, lay->Sectors, TRUE);
            continue;
        }
        ULONGLONG at = 0;
        BOOLEAN first = TRUE;
        for (ULONG i = 0; i < lay->Count && RowCount < MAX_ROWS; i++) {
            DISK_PARTITION *p = &lay->Partitions[i];
            AddFree((UCHAR)d, at, p->StartLba, first);
            first = FALSE;
            DROW *r = &Rows[RowCount++];
            memset(r, 0, sizeof(*r));
            r->Disk = (UCHAR)d;
            r->Part = p->Number;
            r->Start = p->StartLba;
            r->Sectors = p->Sectors;
            r->Type = p->Type;
            r->Active = p->Active;
            r->Letter = p->Letter;
            FillVolumeInfo(r);
            at = p->StartLba + p->Sectors;
        }
        AddFree((UCHAR)d, at, lay->Sectors, FALSE);
    }
    ExFreePool(lay);
    RowSel = -1;
    if (hadSel)
        for (int i = 0; i < RowCount; i++)
            if (Rows[i].Disk == keep.Disk && (Rows[i].Start == keep.Start || (keep.Free && Rows[i].Free &&
                Rows[i].Start <= keep.Start && keep.Start < Rows[i].Start + Rows[i].Sectors))) { RowSel = i; break; }
    if (RowSel < 0)
        for (int i = 0; i < RowCount; i++)
            if (Rows[i].Disk == 0) { RowSel = i; break; }
}

/* the first sector of the first partition on disk 0: the boot manager lives in front of it */
static ULONGLONG BootGap(VOID)
{
    ULONGLONG lowest = ~0ull;
    for (int i = 0; i < RowCount; i++)
        if (Rows[i].Disk == 0 && !Rows[i].Free && Rows[i].Start < lowest) lowest = Rows[i].Start;
    return lowest;
}

/* the FAT volume on disk 0 that UEFI PCs start ApexOS from (\EFI\BOOT and \BOOT): ApexOS's own partition when
   it's FAT32, else a System Reserved (EFI system) partition or another FAT one; 0 if there's none */
static WCHAR EfiVolume(const DROW *Target)
{
    if (Target && !Target->Free && IsFatType(Target->Type) && Target->Letter) return Target->Letter;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < RowCount; i++) {
            const DROW *r = &Rows[i];
            if (r->Disk || r->Free || !r->Letter || !r->Formatted || (Target && r->Part == Target->Part)) continue;
            if (pass == 0 ? r->Type == 0xEF : IsFatType(r->Type)) return r->Letter;
        }
    return 0;
}

static ULONGLONG NeededBytes(VOID)
{
    ULONGLONG n = 4ull * 1024 * 1024;                       /* the user's folder, settings, room to breathe */
    for (int i = 0; i < FEATURE_COUNT; i++) if (FeatWanted(i)) n += FeatBytes[i];
    if (!FeatOn[5]) n += 4ull * 1024 * 1024;                 /* one background picture */
    return n;
}

/* can ApexOS go to the selected row? sets DiskMsg either way */
static BOOLEAN CheckTarget(VOID)
{
    DiskMsg[0] = 0;
    DiskMsgBad = TRUE;
    if (KeHasBootOption("/NODISK")) { strcpy(DiskMsg, "Disk drivers are turned off (Advanced Boot Options). Restart normally to install."); return FALSE; }
    if (!DiskCount) { strcpy(DiskMsg, "No hard disks were found. Add a hard disk to the computer's IDE controller, then restart from the disc."); return FALSE; }
    if (RowSel < 0 || RowSel >= RowCount) { strcpy(DiskMsg, "Select where to install ApexOS 2003."); return FALSE; }
    DROW *r = &Rows[RowSel];
    CHAR need[24];
    SizeText(need, sizeof(need), NeededBytes());
    if (DiskUtilityOnly) {
        DiskMsgBad = FALSE;
        if (r->Free) _snprintf(DiskMsg, sizeof(DiskMsg), "Unallocated space. Click New to make a partition here.");
        else if (!r->Formatted) _snprintf(DiskMsg, sizeof(DiskMsg), "This partition isn't formatted. Click Format to put a %s file system on it.", FsNames[FsChoice]);
        else _snprintf(DiskMsg, sizeof(DiskMsg), "Partition %u on disk %u%s.", r->Part, r->Disk, r->HasApex ? ", with ApexOS 2003 installed" : "");
        return TRUE;
    }
    if (r->Disk != 0) {
        _snprintf(DiskMsg, sizeof(DiskMsg), "ApexOS 2003 can't be installed to disk %u. ApexOS 2003 installs on disk 0, the disk the computer "
                  "starts from. You can use this disk for files after installing.", r->Disk);
        return FALSE;
    }
    if (r->Free) {
        if (r->Sectors < MIN_PART_SECTORS + NEW_FIRST_LBA) { strcpy(DiskMsg, "This space is too small. ApexOS 2003 needs a partition of at least 64 MB."); return FALSE; }
        if (r->Sectors * 512 < NeededBytes() + (FsChoice != IO_FS_FAT32 ? ESP_SECTORS * 512ull : 0)) { _snprintf(DiskMsg, sizeof(DiskMsg), "This space is too small. ApexOS 2003 with the features you picked needs %s.", need); return FALSE; }
        ULONGLONG gap = BootGap();
        if (gap != ~0ull && gap < 2048 && gap < r->Start) { strcpy(DiskMsg, "The first partition on this disk starts too close to the beginning of the disk to leave room for the ApexOS 2003 boot manager."); return FALSE; }
        DiskMsgBad = FALSE;
        if (FsChoice == IO_FS_FAT32)
            _snprintf(DiskMsg, sizeof(DiskMsg), "Setup will make a new partition in this space (%u MB), format it as FAT32 and install ApexOS 2003 there.", Mb(r->Sectors));
        else
            _snprintf(DiskMsg, sizeof(DiskMsg), "Setup will make a new %s partition in this space (%u MB) and install ApexOS 2003 there, with a 100 MB "
                      "System Reserved partition (FAT32) after it that UEFI PCs start from.", FsNames[FsChoice], Mb(r->Sectors) - 100);
        return TRUE;
    }
    if (r->Type == 0xEF) { strcpy(DiskMsg, "This is the System Reserved partition UEFI PCs start from. Install ApexOS 2003 to another partition."); return FALSE; }
    if (!IsFatType(r->Type) && r->Type != 0x07) {
        _snprintf(DiskMsg, sizeof(DiskMsg), "ApexOS 2003 can't be installed to this partition: it's a type %02X partition from another system. "
                  "Delete it, or format it as %s.", r->Type, FsNames[FsChoice]);
        return FALSE;
    }
    if (!r->Formatted) { _snprintf(DiskMsg, sizeof(DiskMsg), "This partition isn't formatted. Click Format to put a %s file system on it first.", FsNames[FsChoice]); return FALSE; }
    if (r->Fs[0] && _stricmp(r->Fs, "FAT32") && _stricmp(r->Fs, "FAT") && _stricmp(r->Fs, "exFAT") && _stricmp(r->Fs, "NTFS")) {
        _snprintf(DiskMsg, sizeof(DiskMsg), "ApexOS 2003 can't be installed on a %s partition. Format it as FAT32, exFAT or NTFS first.", r->Fs);
        return FALSE;
    }
    if (r->Type == 0x07 && KeBootedFromUefi() && !EfiVolume(r)) {
        strcpy(DiskMsg, "This PC starts with UEFI, which needs a FAT32 partition to start ApexOS 2003 from, and this disk has none besides. "
               "Install ApexOS 2003 in unallocated space (Setup adds a System Reserved partition), or format this partition as FAT32.");
        return FALSE;
    }
    if (BootGap() < 1024) { strcpy(DiskMsg, "The first partition on this disk starts too close to the beginning of the disk to leave room for the ApexOS 2003 boot manager."); return FALSE; }
    if (r->FreeBytes < NeededBytes()) { _snprintf(DiskMsg, sizeof(DiskMsg), "There isn't enough free space on this partition. ApexOS 2003 with the features you picked needs %s.", need); return FALSE; }
    DiskMsgBad = FALSE;
    if (r->HasApex)
        strcpy(DiskMsg, "This partition already has ApexOS 2003. A new installation moves it to the folder ApexOS.old; your files in Users stay.");
    else
        strcpy(DiskMsg, "ApexOS 2003 will be installed in the folder ApexOS 2003 on this partition. The files already on it are kept.");
    return TRUE;
}

/* an installed ApexOS on disk 0: the active partition's, else the first */
static int FindInstalled(VOID)
{
    int found = -1;
    for (int i = 0; i < RowCount; i++)
        if (Rows[i].Disk == 0 && (Rows[i].HasApex || Rows[i].HasApex97) && (found < 0 || Rows[i].Active)) found = i;
    return found;
}

/* ---------------------------------------------------------------- ApexOS 2003: upgrading Apex97
   Apex97 lives on APEX-DOS's FAT16 drive, which ApexOS 2003 can't start from: Setup keeps Apex97's documents
   (C:\MYDOCS) and its first user's name in memory, formats the drive FAT32, copies ApexOS 2003, then puts them
   in \ApexOS\MIGRATE (MYDOCS\..., MIGRATE.INI); the welcome (OOBE) offers the name and moves the documents
   into the new account's My Documents. */
static BOOLEAN Mig97;
typedef struct { WCHAR Rel[200]; PVOID Data; ULONG Size; BOOLEAN Dir; } MIGFILE;
static MIGFILE *MigFiles;
static ULONG MigCount, MigMax;
static ULONGLONG MigBytes;
static CHAR MigUser[64];

static VOID MigAdd(PCWSTR Rel, PVOID Data, ULONG Size, BOOLEAN Dir)
{
    if (MigCount >= MigMax) {
        ULONG nm = MigMax ? MigMax * 2 : 256;
        MIGFILE *n = ExAllocatePoolZero(NonPagedPool, sizeof(MIGFILE) * nm, 'giMS');
        if (!n) { if (Data) ExFreePool(Data); return; }
        if (MigFiles) { memcpy(n, MigFiles, sizeof(MIGFILE) * MigCount); ExFreePool(MigFiles); }
        MigFiles = n; MigMax = nm;
    }
    wcsncpy(MigFiles[MigCount].Rel, Rel, 199);
    MigFiles[MigCount].Data = Data; MigFiles[MigCount].Size = Size; MigFiles[MigCount].Dir = Dir;
    MigCount++;
    MigBytes += Size;
}

static VOID MigRead(PCWSTR Root, PCWSTR Rel, ULONG Depth)
{
    if (Depth > 6 || MigBytes > (ULONGLONG)MmStatistics.InstalledMegabytes * 1024 * 1024 / 4) return;   /* at most a quarter of memory */
    WCHAR dir[260];
    _snwprintf(dir, ARRAYSIZE(dir), L"%s%s%s", Root, Rel[0] ? L"\\" : L"", Rel);
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'giMS');
    ULONG got;
    BOOLEAN restart = TRUE;
    static WCHAR names[128][64]; static BOOLEAN isdir[128];
    int count = 0;
    while (buf && count < 128 && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf; count < 128; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            ULONG n = MIN(d->FileNameLength / 2, 63u);
            memcpy(names[count], d->FileName, n * 2); names[count][n] = 0;
            isdir[count] = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (wcscmp(names[count], L".") && wcscmp(names[count], L"..")) count++;
            if (!d->NextEntryOffset) break;
        }
    }
    ZwClose(h);
    if (buf) ExFreePool(buf);
    /* (a copy of the names: the recursion below reuses the static list) */
    WCHAR (*mine)[64] = ExAllocatePoolWithTag(NonPagedPool, sizeof(WCHAR) * 64 * 128, 'giMS');
    BOOLEAN *mdir = ExAllocatePoolWithTag(NonPagedPool, 128, 'giMS');
    if (!mine || !mdir) return;
    memcpy(mine, names, sizeof(WCHAR) * 64 * count); memcpy(mdir, isdir, count);
    for (int i = 0; i < count; i++) {
        WCHAR rel[200], full[260];
        _snwprintf(rel, ARRAYSIZE(rel), L"%s%s%s", Rel, Rel[0] ? L"\\" : L"", mine[i]);
        if (mdir[i]) { MigAdd(rel, NULL, 0, TRUE); MigRead(Root, rel, Depth + 1); continue; }
        _snwprintf(full, ARRAYSIZE(full), L"%s\\%s", Root, rel);
        PVOID data; ULONG size;
        if (NT_SUCCESS(IoReadWholeFile(full, &data, &size))) MigAdd(rel, data, size, FALSE);
    }
    ExFreePool(mine); ExFreePool(mdir);
}

/* before the format: Apex97's documents and its first user */
static VOID Mig97Gather(WCHAR Letter)
{
    MigCount = 0; MigBytes = 0; MigUser[0] = 0;
    WCHAR root[16];
    LetterPath(root, Letter, L"MYDOCS");
    MigRead(root, L"", 0);
    WCHAR ini[48];
    LetterPath(ini, Letter, L"APEX97\\USERS.INI");
    PCHAR d; ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(ini, (PVOID *)&d, &n))) {           /* [Name] sections: the first one's name */
        for (ULONG i = 0; i < n; i++) if (d[i] == '[') {
            ULONG m = 0;
            for (ULONG j = i + 1; j < n && d[j] != ']' && d[j] != '\r' && m + 1 < sizeof(MigUser); j++) MigUser[m++] = d[j];
            MigUser[m] = 0;
            if (m && _stricmp(MigUser, "Users") && _stricmp(MigUser, "Settings")) break;
            MigUser[0] = 0;
        }
        ExFreePool(d);
    }
    DbgPrint("Setup: Apex97 found - %u files of documents (%I64u KB) and the user \"%s\" kept for ApexOS 2003\n", MigCount, MigBytes / 1024, MigUser);
}

static VOID MigMkdir(PCWSTR Path) { HANDLE h; if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h); }

/* after the copy: into \ApexOS\MIGRATE */
static VOID Mig97Put(WCHAR Letter)
{
    WCHAR base[48], path[300];
    LetterPath(base, Letter, L"ApexOS\\MIGRATE");
    MigMkdir(base);
    _snwprintf(path, ARRAYSIZE(path), L"%s\\MYDOCS", base);
    MigMkdir(path);
    for (ULONG i = 0; i < MigCount; i++) {
        _snwprintf(path, ARRAYSIZE(path), L"%s\\MYDOCS\\%s", base, MigFiles[i].Rel);
        if (MigFiles[i].Dir) MigMkdir(path);
        else { IoWriteWholeFile(path, MigFiles[i].Data, MigFiles[i].Size); ExFreePool(MigFiles[i].Data); }
    }
    CHAR t[160];
    int n = _snprintf(t, sizeof(t), "; ApexOS 2003 Setup: what came from Apex97\r\n[Apex97]\r\nUser=%s\r\nDocuments=%u\r\n", MigUser, MigCount);
    _snwprintf(path, ARRAYSIZE(path), L"%s\\MIGRATE.INI", base);
    IoWriteWholeFile(path, t, (ULONG)n);
    MigCount = 0;
}

/* ================================================================ features */
static ULONGLONG MeasureTree(PCWSTR Dir, ULONG Depth)
{
    if (Depth > 8) return 0;
    ULONGLONG total = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return 0;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tuSA');
    WCHAR *child = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && child && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) { Join(child, Dir, name); total += MeasureTree(child, Depth + 1); }
                else total += d->EndOfFile.QuadPart;
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    if (child) ExFreePool(child);
    ZwClose(h);
    return total;
}

static BOOLEAN ExtraAllowed(int i)
{
    if (!Features[i].Ultimate) return TRUE;
    if (KeyEdition == ED_ULTIMATE) return TRUE;
    return KeyEdition == ED_BUSINESS && !_stricmp(Features[i].Key, "Office");
}
static BOOLEAN UltimateMissing(int i) { return Features[i].Ultimate && (!ExtraAllowed(i) || !FeatOnDisc[i]); }
static int LastShownFeature(VOID)
{
    int last = 0;
    for (int i = 0; i < FEATURE_COUNT; i++) if (ExtraAllowed(i)) last = i;
    return last;
}
static BOOLEAN FeatWanted(int i) { return (FeatOn[i] || Features[i].Required) && !NotInEdition(i); }
/* the page after Features: icons for Apex Office and Apex Games on the desktop? */
static BOOLEAN IconsPage(VOID)
{
    for (int i = 0; i < FEATURE_COUNT; i++) if (Features[i].Ultimate && FeatWanted(i)) return TRUE;
    return FALSE;
}

static VOID MeasureFeatures(VOID)
{
    if (FeatMeasured) return;
    WCHAR media[8], p[260], base[16];
    if (!FindMedia(media)) return;
    wcscpy(base, media);
    wcscat(base, L"APEX");
    for (int i = 0; i < FEATURE_COUNT; i++)
        if (Features[i].Ultimate) {
            HANDLE h;
            Join(p, base, Features[i].Setup);
            FeatOnDisc[i] = NT_SUCCESS(ZwOpenFile(&h, p, 0));
            if (FeatOnDisc[i]) ZwClose(h);
        }
    for (int i = 0; i < FEATURE_COUNT; i++)
        for (int k = 0; k < 3 && Features[i].Paths[k]; k++) {
            Join(p, base, Features[i].Paths[k]);
            FeatBytes[i] += MeasureTree(p, 0);
        }
    /* the core also has the default sounds */
    Join(p, base, L"MEDIA\\APEX");
    FeatBytes[0] += MeasureTree(p, 0) + 1024 * 1024;
    FeatMeasured = TRUE;
}

static int FeatureIndex(PCSTR Key)
{
    for (int i = 0; i < FEATURE_COUNT; i++) if (!_stricmp(Features[i].Key, Key)) return i;
    return -1;
}

/* the wallpaper files the chosen background needs (when the pictures aren't all copied) */
static PCWSTR WantedWallpaper(VOID)
{
    if (WallSel >= 0 && WallSel < 100) return ShThemes[WallSel].Wallpaper;
    if (WallSel < 0) return ShThemes[ThemeSel].Wallpaper;
    return NULL;
}

/* relative path under \APEX: leave it out? */
static BOOLEAN SkipPath(PCWSTR Rel, BOOLEAN Dir)
{
    if (!_wcsicmp(Rel, L"WEB\\EDITIONS")) return TRUE;   /* the Full disc's edition wallpapers: one is installed after the copy */
    if (!_wcsicmp(Rel, L"MEDIA\\PICTURES") || !_wcsicmp(Rel, L"MEDIA\\MUSIC") || !_wcsicmp(Rel, L"MEDIA\\VIDEOS")) return !FeatOn[FeatureIndex("Media")];
    if (!_wcsicmp(Rel, L"MEDIA\\SPACE") || !_wcsicmp(Rel, L"MEDIA\\SEA") || !_wcsicmp(Rel, L"MEDIA\\FIELD")) return !FeatOn[FeatureIndex("Sounds")];
    if (!_wcsicmp(Rel, L"PINBALL")) return !FeatOn[FeatureIndex("Games")];
    if (!_wcsicmp(Rel, L"SPEECH")) return !FeatOn[FeatureIndex("Speech")];
    if (!_wcsicmp(Rel, L"EXTRAS\\OFFICE")) return !FeatWanted(FeatureIndex("Office"));          /* Ultimate's, if chosen */
    if (!_wcsicmp(Rel, L"EXTRAS\\GAMES")) return !FeatWanted(FeatureIndex("ApexGames"));
    if (!Dir && !_wcsnicmp(Rel, L"WEB\\", 4) && !FeatOn[FeatureIndex("Backgrounds")]) {
        PCWSTR name = Rel + 4;
        SIZE_T n = wcslen(name);
        if (n < 4 || (_wcsicmp(name + n - 4, L".BMP") && _wcsicmp(name + n - 4, L".JPG"))) return FALSE;     /* the thumbnails stay */
        if (!_wcsicmp(name, L"AURORA.BMP")) return FALSE;               /* what the boot screen falls back to */
        if (!_wcsicmp(name, L"LOGON.JPG")) return FALSE;                /* the Welcome screen's */
        if (!_wcsicmp(name, L"EDITION.JPG")) return FALSE;              /* the edition's own wallpaper */
        PCWSTR want = WantedWallpaper();
        if (want) {
            PCWSTR slash = want + wcslen(want);
            while (slash > want && slash[-1] != '\\') slash--;
            if (!_wcsicmp(slash, name)) return FALSE;
        }
        return TRUE;
    }
    return FALSE;
}

/* ================================================================ the work */
static VOID Fail(PCSTR Text, NTSTATUS St)
{
    _snprintf(FailText, sizeof(FailText), "%s (status %08X)", Text, St);
    DbgPrint("Setup: %s\n", FailText);
    OpStatus = St ? St : STATUS_UNSUCCESSFUL;
}

static ULONGLONG CountTree(PCWSTR Src, PCWSTR Rel, ULONG Depth)
{
    if (Depth > 8) return 0;
    ULONGLONG total = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Src, FILE_DIRECTORY_FILE))) return 0;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tuSA');
    WCHAR *a = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA'), *r = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && a && r && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                BOOLEAN dir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (Rel[0]) Join(r, Rel, name); else wcscpy(r, name);
                if (!SkipPath(r, dir)) {
                    if (dir) { Join(a, Src, name); total += CountTree(a, r, Depth + 1); }
                    else total += d->EndOfFile.QuadPart;
                }
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    if (a) ExFreePool(a);
    if (r) ExFreePool(r);
    ZwClose(h);
    return total;
}

static NTSTATUS CopyTree(PCWSTR Src, PCWSTR Dst, PCWSTR Rel, ULONG Depth)
{
    if (Depth > 8) return STATUS_SUCCESS;
    HANDLE h;
    NTSTATUS st = ZwCreateFile(&h, Dst, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL);
    if (!NT_SUCCESS(st)) return st;
    ZwClose(h);
    st = ZwOpenFile(&h, Src, FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tuSA');
    WCHAR *a = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA'), *b = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
    WCHAR *r = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (NT_SUCCESS(st) && buf && a && b && r && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf; NT_SUCCESS(st); d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                BOOLEAN dir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (Rel[0]) Join(r, Rel, name); else wcscpy(r, name);
                if (!SkipPath(r, dir)) {
                    Join(a, Src, name);
                    Join(b, Dst, name);
                    if (dir) st = CopyTree(a, b, r, Depth + 1);
                    else {
                        ShUtf16ToUtf8(Current, sizeof(Current), r, (ULONG)wcslen(r));
                        PVOID data;
                        ULONG size;
                        st = IoReadWholeFile(a, &data, &size);
                        if (NT_SUCCESS(st)) {
                            st = IoWriteWholeFile(b, data, size);
                            ExFreePool(data);
                            CopiedBytes += size;
                            if (TotalBytes) Permille = (ULONG)(80 + MIN(CopiedBytes, TotalBytes) * 760 / TotalBytes);
                            /* the features come after the core files */
                            if (Step == 1 && (!_wcsnicmp(r, L"MEDIA\\", 6) || !_wcsnicmp(r, L"WEB\\", 4))) Step = 2;
                        }
                        if (!NT_SUCCESS(st)) DbgPrint("Setup: copying %S failed %08X\n", a, st);
                    }
                }
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    if (a) ExFreePool(a);
    if (b) ExFreePool(b);
    if (r) ExFreePool(r);
    ZwClose(h);
    return st;
}

/* write Length bytes (padded to whole sectors) at sector Lba */
static NTSTATUS WriteSectors(PDEVICE_OBJECT Dev, ULONG Lba, PVOID Data, ULONG Length)
{
    ULONG padded = (Length + 511) & ~511u;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, padded, 'tuSA');
    if (!buf) return STATUS_INSUFFICIENT_RESOURCES;
    memset(buf, 0, padded);
    memcpy(buf, Data, Length);
    NTSTATUS st = STATUS_SUCCESS;
    for (ULONG off = 0; off < padded && NT_SUCCESS(st); off += 65536) {
        ULONG n = MIN(padded - off, 65536u);
        st = IoReadWriteDevice(Dev, TRUE, (ULONGLONG)Lba * 512 + off, buf + off, n);
    }
    ExFreePool(buf);
    return st;
}

/* UEFI PCs start from the partition's \EFI\BOOT (the removable-media path every firmware looks
   at, Milestone 31): the shim, the 32-bit loader, ApexOS's loader and the key enroller */
static PVOID PatchedLdr;                /* APXLDR.BIN with the boot table InstallBootManager filled in */
static ULONG PatchedLdrSize;

static VOID InstallUefiBootFiles(PCWSTR Media, WCHAR Letter)
{
    static const PCWSTR names[] = { L"BOOTX64.EFI", L"BOOTIA32.EFI", L"grubx64.efi", L"mmx64.efi" };
    if (!Letter) return;
    WCHAR path[260], to[64];
    HANDLE h;
    LetterPath(to, Letter, L"EFI");
    if (NT_SUCCESS(ZwCreateFile(&h, to, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, 0))) ZwClose(h);
    LetterPath(to, Letter, L"EFI\\BOOT");
    if (NT_SUCCESS(ZwCreateFile(&h, to, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, 0))) ZwClose(h);
    NTSTATUS result = STATUS_SUCCESS;
    for (ULONG i = 0; i < ARRAYSIZE(names); i++) {
        Join(path, Media, L"EFI\\BOOT");
        wcscat(path, L"\\");
        wcscat(path, names[i]);
        PVOID data;
        ULONG size;
        if (!NT_SUCCESS(IoReadWholeFile(path, &data, &size))) { result = STATUS_NOT_FOUND; continue; }
        LetterPath(to, Letter, L"EFI\\BOOT\\");
        wcscat(to, names[i]);
        NTSTATUS st = IoWriteWholeFile(to, data, size);
        if (!NT_SUCCESS(st)) result = st;
        ExFreePool(data);
    }
    /* \BOOT\APXLDR.BIN with the boot table: the UEFI boot manager reads the boot files from the disk with it */
    if (PatchedLdr) {
        LetterPath(to, Letter, L"BOOT");
        if (NT_SUCCESS(ZwCreateFile(&h, to, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, 0))) ZwClose(h);
        LetterPath(to, Letter, L"BOOT\\APXLDR.BIN");
        NTSTATUS st = IoWriteWholeFile(to, PatchedLdr, PatchedLdrSize);
        if (!NT_SUCCESS(st)) result = st;
    }
    DbgPrint("Setup: UEFI boot manager in %c:\\EFI\\BOOT: %08x\n", (CHAR)Letter, result);
}

/* the boot manager on disk 0, in front of its first partition; Partition is made active. Edition
   ("Professional") goes in as \APEX\EDITION.INI, a boot module, for the boot screen's colours. */
static NTSTATUS InstallBootManager(PCWSTR Media, ULONG Partition, PCSTR Edition)
{
    static const PCSTR modules[] = {
        "\\APEX\\SYSTEM32\\APEXKRNL.EXE", "\\APEX\\FONTS\\APXUI.FNT", "\\APEX\\FONTS\\APXUIB.FNT",
        "\\APEX\\FONTS\\APXDISP.FNT", "\\APEX\\FONTS\\APXSMALL.FNT", "\\APEX\\FONTS\\APXMONO.FNT",
        "\\APEX\\CURSORS\\ARROW.AIM", "\\APEX\\SYSTEM32\\ORB.AIM", "\\APEX\\SYSTEM32\\ORBHOT.AIM",
        "\\APEX\\SYSTEM32\\ORBBIG.AIM", "\\APEX\\SYSTEM32\\LOGO.AIM", "\\APEX\\SYSTEM32\\LOGOBLK.AIM" };
    WCHAR path[260];
    PVOID ldr = NULL, mbrCode = NULL;
    ULONG ldrSize, mbrSize;
    NTSTATUS st;
    PDEVICE_OBJECT dev;
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Harddisk0\\Partition0", &dev))) return STATUS_NO_SUCH_DEVICE;
    PVOID work = ExAllocatePoolWithTag(NonPagedPool, APXLZ_WORK_BYTES, 'tuSA');
    DISK_LAYOUT *lay = ExAllocatePoolWithTag(NonPagedPool, sizeof(DISK_LAYOUT), 'tuSA');
    ULONG partStart = 0xFFFFFFFF;
    if (!lay || !NT_SUCCESS(IoQueryDiskLayout(0, lay)) || !lay->Count) { st = STATUS_UNRECOGNIZED_VOLUME; goto out; }
    for (ULONG i = 0; i < lay->Count; i++) partStart = MIN(partStart, (ULONG)lay->Partitions[i].StartLba);

    Join(path, Media, L"BOOT\\APXLDR.BIN");
    st = IoReadWholeFile(path, &ldr, &ldrSize);
    if (!NT_SUCCESS(st)) goto out;
    Join(path, Media, L"BOOT\\APXMBR.BIN");
    st = IoReadWholeFile(path, &mbrCode, &mbrSize);
    if (!NT_SUCCESS(st)) goto out;
    ULONG ldrSectors = (ldrSize + 511) / 512;
    if (ldrSectors > LDR_MAX_SECTORS || mbrSize > 440) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }

    /* the boot table inside APXLDR: 'APXBOOTTABLE', count, sector shift, reserved, entries */
    PUCHAR tbl = NULL;
    for (ULONG i = 0; i + 24 < ldrSize; i++)
        if (!memcmp((PUCHAR)ldr + i, "APXBOOTTABLE", 12)) { tbl = (PUCHAR)ldr + i; break; }
    if (!tbl) { st = STATUS_INVALID_IMAGE_FORMAT; goto out; }
    ULONG maxEntries = *(PULONG)(tbl + 12);
    if (maxEntries < ARRAYSIZE(modules) + 1 || (ULONG)(tbl - (PUCHAR)ldr) + 24 + maxEntries * 48 > ldrSize) {
        st = STATUS_INVALID_IMAGE_FORMAT;
        goto out;
    }
    *(PULONG)(tbl + 16) = 9;                              /* 512-byte sectors */
    PUCHAR entries = tbl + 24;
    memset(entries, 0, maxEntries * 48);

    ULONG lba = MODULES_LBA;
    for (ULONG i = 0; i < ARRAYSIZE(modules); i++) {
        WCHAR wrel[64];
        RtlAnsiToUnicode(wrel, ARRAYSIZE(wrel), modules[i] + 1);
        Join(path, Media, wrel);
        PVOID data;
        ULONG size;
        st = IoReadWholeFile(path, &data, &size);
        if (!NT_SUCCESS(st)) goto out;
        PUCHAR packed = work ? ExAllocatePoolWithTag(NonPagedPool, APXLZ_BOUND(size), 'tuSA') : NULL;
        if (packed) {
            ULONG psize = apxlz_compress(data, size, packed, work);
            if (psize < size) { ExFreePool(data); data = packed; size = psize; }
            else ExFreePool(packed);
        }
        ULONG sectors = (size + 511) / 512;
        if (lba + sectors >= partStart) {
            DbgPrint("Setup: no room for %s (sector %u + %u, first partition at %u)\n", modules[i], lba, sectors, partStart);
            ExFreePool(data);
            st = STATUS_DISK_FULL;
            goto out;
        }
        st = WriteSectors(dev, lba, data, size);
        ExFreePool(data);
        if (!NT_SUCCESS(st)) goto out;
        PUCHAR e = entries + i * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = size;
        strncpy((PCHAR)e + 8, modules[i], 39);
        lba += (sectors + 7) & ~7u;
        Permille = 860 + i * 8;
    }
    if (lba + 1 < partStart) {
        /* 256 bytes, so Personalize can change the boot screen in place later (bootstyle.c) */
        CHAR ini[512];
        memset(ini, ' ', sizeof(ini));
        ULONG n = (ULONG)_snprintf(ini, sizeof(ini), "Edition=%s\r\nBootScreen=%u\r\n", Edition ? Edition : "", ShBootScreenStyle());
        ini[n] = ' ';
        ini[254] = '\r'; ini[255] = '\n';
        n = 256;
        st = WriteSectors(dev, lba, ini, n);
        if (!NT_SUCCESS(st)) goto out;
        PUCHAR e = entries + ARRAYSIZE(modules) * 48;
        *(PULONG)(e + 0) = lba;
        *(PULONG)(e + 4) = n;
        strcpy((PCHAR)e + 8, "\\APEX\\EDITION.INI");
        lba += 8;
    }
    st = WriteSectors(dev, LDR_LBA, ldr, ldrSize);
    if (!NT_SUCCESS(st)) goto out;
    if (PatchedLdr) ExFreePool(PatchedLdr);
    PatchedLdr = ldr;                                     /* kept for the UEFI copy (InstallUefiBootFiles) */
    PatchedLdrSize = ldrSize;
    ldr = NULL;

    /* the MBR: our code in front of the partition table, the ApexOS partition active */
    UCHAR mbr[512];
    st = IoReadWriteDevice(dev, FALSE, 0, mbr, 512);
    if (!NT_SUCCESS(st)) goto out;
    memcpy(mbr, mbrCode, mbrSize);
    for (ULONG i = 0; i + 12 < 440; i++)
        if (!memcmp(mbr + i, "APXMBR", 6)) { *(PUSHORT)(mbr + i + 8 + 2) = (USHORT)ldrSectors; break; }
    for (ULONG p = 0; p < 4; p++) mbr[446 + p * 16] = p + 1 == Partition ? 0x80 : 0x00;
    mbr[510] = 0x55;
    mbr[511] = 0xAA;
    st = IoReadWriteDevice(dev, TRUE, 0, mbr, 512);
    if (!NT_SUCCESS(st)) goto out;
    UCHAR check[512];
    st = IoReadWriteDevice(dev, FALSE, 0, check, 512);
    if (NT_SUCCESS(st) && memcmp(check, mbr, 512)) st = STATUS_DEVICE_DATA_ERROR;
    CcPurgeDevice(dev);
    DbgPrint("Setup: boot manager written (%u loader sectors, modules up to sector %u, first partition at %u, partition %u active)\n",
             ldrSectors, lba, partStart, Partition);
out:
    if (ldr) ExFreePool(ldr);
    if (mbrCode) ExFreePool(mbrCode);
    if (work) ExFreePool(work);
    if (lay) ExFreePool(lay);
    ObDereferenceObject(dev);
    return st;
}

static NTSTATUS RenameFolder(PCWSTR Path, PCWSTR NewName)
{
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    UCHAR buf[sizeof(FILE_RENAME_INFORMATION) + 128];
    FILE_RENAME_INFORMATION *r = (FILE_RENAME_INFORMATION *)buf;
    r->ReplaceIfExists = FALSE;
    r->RootDirectory = NULL;
    r->FileNameLength = (ULONG)wcslen(NewName) * 2;
    memcpy(r->FileName, NewName, r->FileNameLength);
    st = ZwSetInformationFile(h, r, sizeof(buf), FileRenameInformation);
    ZwClose(h);
    return st;
}

static VOID MkDir(PCWSTR Path)
{
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
}

static VOID FolderName(PCSTR Name, PCHAR Out, ULONG Size)
{
    strncpy(Out, Name, Size - 1);
    Out[Size - 1] = 0;
    for (PCHAR c = Out; *c; c++) if (strchr("\\/:*?\"<>|", *c)) *c = '_';
}

static VOID ComponentsText(PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    Out[0] = 0;
    for (int i = 1; i < FEATURE_COUNT; i++)
        if (FeatWanted(i)) n += _snprintf(Out + n, Size - n, "%s%s", n ? "," : "", Features[i].Key);
    if (!n) _snprintf(Out, Size, "None");
}

static NTSTATUS SaveSettingsFiles(WCHAR L)
{
    WCHAR path[260];
    CHAR text[1200], key[32], comps[200];
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    ShFormatProductKey(KeyRaw, key);
    ComponentsText(comps, sizeof(comps));
    NTSTATUS st;

    if (Upgrade) {
        /* keep what's there (names, components), with the new key and build */
        PVOID old = NULL;
        ULONG size = 0, n = 0;
        LetterPath(path, L, L"ApexOS\\setup.ini");
        if (NT_SUCCESS(IoReadWholeFile(path, &old, &size))) {
            PCHAR p = old, end = p + size;
            while (p < end && n < sizeof(text) - 200) {
                PCHAR line = p;
                while (p < end && *p != '\n') p++;
                ULONG ln = (ULONG)(p - line);
                if (p < end) p++;
                if (!_strnicmp(line, "Build=", 6) || !_strnicmp(line, "ProductKey=", 11) || !_strnicmp(line, "Edition=", 8) ||
                    !_strnicmp(line, "UpgradedOn=", 11)) continue;
                ln = MIN(ln, (ULONG)sizeof(text) - 200 - n);
                memcpy(text + n, line, ln);
                n += ln;
                if (!ln || text[n - 1] != '\r') text[n++] = '\r';
                text[n++] = '\n';
            }
            ExFreePool(old);
        } else {
            n = _snprintf(text, sizeof(text), "; ApexOS 2003 Setup\r\n[Setup]\r\n");
        }
        n += _snprintf(text + n, sizeof(text) - n, "ProductKey=%s\r\nEdition=%s\r\nUpgradedOn=%u/%u/%u\r\nBuild=%u\r\n", key,
                       ShEditionNames[KeyEdition], tf.Month, tf.Day, tf.Year, NtBuildNumber);
        return IoWriteWholeFile(path, text, n);
    }

    /* setup.ini: the account, theme and network are chosen at the first start (First Boot, like Windows' OOBE) */
    int n = _snprintf(text, sizeof(text),
                      "; ApexOS 2003 Setup\r\n[Setup]\r\nComputerName=%s\r\nInstalledOn=%u/%u/%u\r\nBuild=%u\r\n"
                      "ProductKey=%s\r\nEdition=%s\r\nComponents=%s\r\nFirstBoot=1\r\n",
                      PcEdit.Text, tf.Month, tf.Day, tf.Year, NtBuildNumber, key, ShEditionNames[KeyEdition], comps);
    /* Ultimate: the extras First Boot sets up, and whether they go on the desktop (Milestone 38) */
    if (IconsPage()) {
        n += _snprintf(text + n, sizeof(text) - n, "ExtrasDesktop=");
        BOOLEAN any = FALSE;
        for (int i = 0; i < FEATURE_COUNT; i++)
            if (Features[i].Ultimate && FeatWanted(i) && DeskIcon[i]) { n += _snprintf(text + n, sizeof(text) - n, "%s%s", any ? "," : "", Features[i].Key); any = TRUE; }
        n += _snprintf(text + n, sizeof(text) - n, "%s\r\n", any ? "" : "None");
    }
    LetterPath(path, L, L"ApexOS\\setup.ini");
    st = IoWriteWholeFile(path, text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;
    /* settings.ini: the default theme until First Boot picks one */
    n = _snprintf(text, sizeof(text), "; ApexOS 2003 settings (from Setup)\r\n[Personalize]\r\nTheme=%u\r\nThemeName=%s\r\n",
                  ThemeSel, ShThemes[ThemeSel].Name);
    LetterPath(path, L, L"ApexOS\\settings.ini");
    return IoWriteWholeFile(path, text, (ULONG)n);
}

/* First Boot: the account (users.ini), theme (settings.ini) and the user's folder on drive L */
static NTSTATUS SaveAccountFiles(WCHAR L)
{
    WCHAR path[260];
    CHAR text[1200];
    NTSTATUS st;
    int n;

    /* users.ini: the account, an administrator */
    CHAR folder[40], hash[17] = "";
    FolderName(UserEdit.Text, folder, sizeof(folder));
    if (PwEdit.Len) ShHashPassword(folder, PwEdit.Text, hash);
    n = _snprintf(text, sizeof(text), "; ApexOS 2003 user accounts. Change them in Control Panel > User Accounts.\r\n"
                  "[User]\r\nName=%s\r\nFolder=%s\r\nType=Administrator\r\nPassword=%s\r\nPicture=%u\r\n",
                  UserEdit.Text, folder, hash, Picture);
    LetterPath(path, L, L"ApexOS\\users.ini");
    st = IoWriteWholeFile(path, text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;

    /* settings.ini: the theme and background (every new account starts from it) */
    ULONG src = WallSel < 0 ? WS_THEME : WallSel < 100 ? WS_BUILTIN : WS_COLOR;
    ULONG idx = WallSel >= 0 && WallSel < 100 ? (ULONG)WallSel : 0;
    ULONG color = WallSel >= 100 ? WallColors[WallSel - 100] & 0xFFFFFF : 0x1A4880;
    n = _snprintf(text, sizeof(text), "; ApexOS 2003 settings (from Setup)\r\n[Personalize]\r\nTheme=%u\r\nThemeName=%s\r\n"
                  "GlassIntensity=%u\r\nGlassTransparency=1\r\n[Appearance]\r\nCustomColor=0\r\nColor=000000\r\nBackground=%u\r\n"
                  "BackgroundPicture=%u\r\nBackgroundFile=\r\nBackgroundColor=%06X\r\nPicturePosition=0\r\n[Display]\r\nWidth=800\r\nHeight=600\r\nColors=32\r\n",
                  ThemeSel, ShThemes[ThemeSel].Name, ShSettings.Intensity, src, idx, color);
    LetterPath(path, L, L"ApexOS\\settings.ini");
    st = IoWriteWholeFile(path, text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;

    /* the user's folder, with a note on the desktop */
    WCHAR wf[40], rel[128];
    RtlAnsiToUnicode(wf, ARRAYSIZE(wf), folder);
    LetterPath(path, L, L"Users");
    MkDir(path);
    _snwprintf(rel, ARRAYSIZE(rel), L"Users\\%s", wf);
    LetterPath(path, L, rel);
    MkDir(path);
    _snwprintf(rel, ARRAYSIZE(rel), L"Users\\%s\\Desktop", wf);
    LetterPath(path, L, rel);
    MkDir(path);
    _snwprintf(rel, ARRAYSIZE(rel), L"Users\\%s\\Desktop\\Welcome to ApexOS 2003.txt", wf);
    LetterPath(path, L, rel);
    n = _snprintf(text, sizeof(text),
        "Welcome to ApexOS 2003%s, %s!\r\n\r\n"
        "This file lives in your Desktop folder (C:\\Users\\%s\\Desktop), so it shows up on the desktop.\r\n\r\n"
        "A few things to try:\r\n"
        "  - Right-click the desktop for Arrange Icons By, Paste and New > Folder.\r\n"
        "  - Open Control Panel for Appearance and Themes, User Accounts and Add or Remove Programs.\r\n"
        "  - Right-click Local Disk (C:) in Computer and choose Properties to see the free space.\r\n"
        "  - Click the speaker next to the clock for the volume.\r\n\r\n"
        "You can delete this file whenever you like.\r\n", "", UserEdit.Text, folder);
    IoWriteWholeFile(path, text, (ULONG)n);
    return STATUS_SUCCESS;
}

/* the partition Apex99 goes on: made and formatted if it's unallocated space; its drive letter in TargetLetter,
   and an Apex99 already there moved to ApexOS.old for a new installation. Path gets X:\ApexOS. */
static BOOLEAN PrepareTarget(PULONG PartOut, PWCHAR EfiOut, PWCHAR path)
{
    NTSTATUS st;
    /* the partition */
    ULONG part = TargetRow.Part;
    WCHAR efiLetter = 0;
    if (TargetRow.Free) {
        /* exFAT and NTFS (Milestone 38): ApexOS's partition, then System Reserved (FAT32) after it for UEFI */
        BOOLEAN esp = FsChoice != IO_FS_FAT32;
        ULONGLONG main = esp ? ((TargetRow.Sectors - ESP_SECTORS) & ~2047ull) : TargetRow.Sectors;
        strcpy(Current, "Creating a partition");
        st = IoCreatePartition(0, TargetRow.Start, main, &part);
        if (!NT_SUCCESS(st)) { Fail("The new partition could not be created", st); return FALSE; }
        _snprintf(Current, sizeof(Current), "Formatting the partition (%s)", FsNames[FsChoice]);
        Permille = 40;
        st = IoFormatPartitionEx(0, part, "APEXOS", FsChoice);
        if (!NT_SUCCESS(st)) { Fail("The new partition could not be formatted", st); return FALSE; }
        if (esp) {
            ULONG sys;
            strcpy(Current, "Creating the System Reserved partition");
            st = IoCreatePartition(0, TargetRow.Start + main, TargetRow.Sectors - main, &sys);
            if (NT_SUCCESS(st)) st = IoFormatPartitionEx(0, sys, "SYSTEM", IO_FS_EFI);
            if (!NT_SUCCESS(st)) { Fail("The System Reserved partition could not be made", st); return FALSE; }
            DISK_LAYOUT sl;
            if (NT_SUCCESS(IoQueryDiskLayout(0, &sl)))
                for (ULONG i = 0; i < sl.Count; i++) if (sl.Partitions[i].Number == sys) efiLetter = sl.Partitions[i].Letter;
        }
    } else if (!IsFatType(TargetRow.Type)) efiLetter = EfiVolume(&TargetRow);
    DISK_LAYOUT lay;
    TargetLetter = 0;
    if (NT_SUCCESS(IoQueryDiskLayout(0, &lay)))
        for (ULONG i = 0; i < lay.Count; i++) if (lay.Partitions[i].Number == part) TargetLetter = lay.Partitions[i].Letter;
    if (!TargetLetter) { Fail("The partition for ApexOS 2003 has no drive letter", STATUS_OBJECT_NAME_NOT_FOUND); return FALSE; }
    LetterPath(path, TargetLetter, L"");
    if (!DirExists(path)) { Fail("The partition for ApexOS 2003 can't be read; format it first", STATUS_UNRECOGNIZED_VOLUME); return FALSE; }
    DbgPrint("Setup: installing to %c: (disk 0 partition %u)%s\n", (CHAR)TargetLetter, part, Upgrade ? ", upgrade" : "");

    /* a new installation over an old one: keep the old as ApexOS.old, like Windows.old */
    LetterPath(path, TargetLetter, L"ApexOS");
    if (!Upgrade && DirExists(path)) {
        strcpy(Current, "Moving the old ApexOS 2003 to ApexOS.old");
        WCHAR name[16] = L"ApexOS.old", probe[32];
        for (int k = 2; k < 10; k++) {
            LetterPath(probe, TargetLetter, name);
            if (!DirExists(probe)) break;
            _snwprintf(name, ARRAYSIZE(name), L"ApexOS.old%u", k);
        }
        st = RenameFolder(path, name);
        if (!NT_SUCCESS(st)) { Fail("The ApexOS 2003 already on this partition could not be moved to ApexOS.old", st); return FALSE; }
    }
    Permille = 80;

    *PartOut = part;
    *EfiOut = efiLetter;
    return TRUE;
}

static VOID InstallWork(VOID)
{
    NTSTATUS st;
    WCHAR media[8], path[260];
    Step = 0;
    Permille = 10;
    strcpy(Current, "Checking the disc");
    if (!FindMedia(media)) { Fail("The ApexOS 2003 disc can't be read", STATUS_NO_MEDIA_IN_DEVICE); return; }
    ULONG part;
    WCHAR efiLetter;
    if (!PrepareTarget(&part, &efiLetter, path)) return;

    /* the files */
    Step = 1;
    WCHAR src[16];
    wcscpy(src, media);
    wcscat(src, L"APEX");
    TotalBytes = CountTree(src, L"", 0);
    CopiedBytes = 0;
    st = CopyTree(src, path, L"", 0);
    if (!NT_SUCCESS(st)) { Fail("Copying the ApexOS 2003 files failed", st); return; }
    /* installed from the Full disc with an edition's key: that edition's own wallpaper (the Full disc
       carries all of them in \APEX\WEB\EDITIONS; an edition disc has only its own, already copied) */
    if (KeyEdition >= 0 && KeyEdition < ED_COUNT) {
        static const PCWSTR files[ED_COUNT] = { L"HOME", L"PRO", L"WORKSTN", L"SERVER", L"MEDIACTR", L"ULTIMATE", L"STARTER",
                                                L"ENTERPR", L"BUSINESS", L"EMBEDDED", L"STUDENT", L"EDUCATOR" };
        static const PCWSTR ext[2] = { L".JPG", L".AIM" }, dst[2] = { L"\\WEB\\EDITION.JPG", L"\\WEB\\EDTHUMB.AIM" };
        for (int i = 0; i < 2; i++) {
            WCHAR from[96], to[300];
            wcscpy(from, src);
            wcscat(from, L"\\WEB\\EDITIONS\\");
            wcscat(from, files[KeyEdition]);
            wcscat(from, ext[i]);
            wcscpy(to, path);
            wcscat(to, dst[i]);
            PVOID data;
            ULONG size;
            if (NT_SUCCESS(IoReadWholeFile(from, &data, &size))) {
                NTSTATUS ws = IoWriteWholeFile(to, data, size);
                ExFreePool(data);
                DbgPrint("Setup: %S -> %S (%08x)\n", from, to, ws);
            }
        }
    }

    Step = 3;
    Permille = 860;
    strcpy(Current, "Writing the boot manager");
    st = InstallBootManager(media, part, KeyEdition != ED_NONE ? ShEditionNames[KeyEdition] : NULL);
    InstallUefiBootFiles(media, efiLetter ? efiLetter : TargetLetter);
    if (st == STATUS_DISK_FULL) {
        Fail("There isn't room for the boot manager in front of the first partition. This disk was partitioned by "
             "another system; delete its partitions in Setup's disk page and try again", st);
        return;
    }
    if (!NT_SUCCESS(st)) { Fail("The boot manager could not be written", st); return; }

    Step = 4;
    Permille = 950;
    strcpy(Current, "Saving the Setup information");
    {   /* Apex99: the rest is the Setup Wizard's, after the restart (GUISETUP.INI), as from the text screens */
        CHAR text[200];
        int n = _snprintf(text, sizeof(text), "; ApexOS 2003 Setup: the Setup Wizard runs at the next start\r\n[GuiSetup]\r\nUpgrade=%u\r\n"
                          "FileSystem=%s\r\nPartition=%u\r\n", Upgrade ? 1 : 0, FsNames[FsChoice], part);
        LetterPath(path, TargetLetter, L"ApexOS\\GUISETUP.INI");
        st = IoWriteWholeFile(path, text, (ULONG)n);
    }
    if (!NT_SUCCESS(st)) { Fail("Setup could not save its information on the hard disk", st); return; }

    Step = 5;
    Permille = 980;
    strcpy(Current, "Completing installation");
    KeSleepMs(600);
    Permille = 1000;
    Step = 6;
    DbgPrint("Setup: ApexOS 2003 installed\n");
}

/* ---------------------------------------------------------------- Apex99: Setup in two parts, like Windows 2000's
 * The text screens (from the disc) make and format the partition, then copy every file from the disc to
 * X:\ApexOS, write the boot manager and leave GUISETUP.INI there; the computer restarts from the hard disk
 * into the Setup Wizard (GuiPhase), which asks for the product key and the components, takes out what
 * wasn't wanted, saves the settings and removes GUISETUP.INI. The next start is First Boot. */
#define GUISETUP_INI L"\\SystemRoot\\GUISETUP.INI"

static VOID TextCopyWork(VOID)
{
    NTSTATUS st;
    WCHAR media[8], path[260], src[16];
    Step = 0;
    Permille = 0;
    strcpy(Current, "Checking the disc");
    if (!FindMedia(media)) { Fail("Setup can't read the ApexOS 2003 disc", STATUS_NO_MEDIA_IN_DEVICE); return; }
    ULONG part;
    WCHAR efiLetter;
    if (!PrepareTarget(&part, &efiLetter, path)) return;
    for (int i = 0; i < FEATURE_COUNT; i++) FeatOn[i] = TRUE;       /* everything; the wizard takes out what isn't wanted */
    Step = 1;
    wcscpy(src, media);
    wcscat(src, L"APEX");
    strcpy(Current, "Counting the files");
    TotalBytes = CountTree(src, L"", 0);
    CopiedBytes = 0;
    st = CopyTree(src, path, L"", 0);
    if (!NT_SUCCESS(st)) { Fail("Setup could not copy the ApexOS 2003 files", st); return; }
    Step = 3;
    Permille = 860;
    strcpy(Current, "Writing the boot manager");
    st = InstallBootManager(media, part, ShDiscEdition != ED_NONE ? ShEditionNames[ShDiscEdition] : NULL);
    InstallUefiBootFiles(media, efiLetter ? efiLetter : TargetLetter);
    if (st == STATUS_DISK_FULL) {
        Fail("There isn't room for the boot manager in front of the first partition. Delete this disk's partitions and try again", st);
        return;
    }
    if (!NT_SUCCESS(st)) { Fail("Setup could not write the boot manager", st); return; }
    Step = 4;
    Permille = 960;
    strcpy(Current, "Saving the Setup information");
    CHAR text[200];
    int n = _snprintf(text, sizeof(text), "; ApexOS 2003 Setup: the Setup Wizard runs at the next start\r\n[GuiSetup]\r\nUpgrade=%u\r\n"
                      "FileSystem=%s\r\nPartition=%u\r\n", Upgrade ? 1 : 0, FsNames[FsChoice], part);
    LetterPath(path, TargetLetter, L"ApexOS\\GUISETUP.INI");
    st = IoWriteWholeFile(path, text, (ULONG)n);
    if (!NT_SUCCESS(st)) { Fail("Setup could not save its information on the hard disk", st); return; }
    if (Mig97) { strcpy(Current, "Keeping your Apex97 documents"); Mig97Put(TargetLetter); }
    Permille = 1000;
    Step = 5;
    DbgPrint("Setup: the files are on %c:, the Setup Wizard runs after the restart\n", (CHAR)TargetLetter);
}

/* take out of Dir (the installed \ApexOS) what SkipPath says the chosen components don't have */
static VOID RemoveUnwanted(PCWSTR Dir, PCWSTR Rel, ULONG Depth)
{
    if (Depth > 8) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tuSA');
    WCHAR *a = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA'), *r = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
    /* the names first (deleting while the directory is being read would move its entries) */
    static WCHAR names[256][64];
    static BOOLEAN dirs[256];
    int count = 0;
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && a && r && count < 256 && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf; count < 256; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            ULONG n = MIN(d->FileNameLength / 2, 63u);
            memcpy(names[count], d->FileName, n * 2);
            names[count][n] = 0;
            dirs[count] = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (wcscmp(names[count], L".") && wcscmp(names[count], L"..")) count++;
            if (!d->NextEntryOffset) break;
        }
    }
    ZwClose(h);
    int start = 0;
    WCHAR (*mine)[64] = ExAllocatePoolWithTag(NonPagedPool, sizeof(names[0]) * (count ? count : 1), 'tuSA');
    BOOLEAN *mdir = ExAllocatePoolWithTag(NonPagedPool, (count ? count : 1), 'tuSA');
    if (mine && mdir) { memcpy(mine, names, sizeof(names[0]) * count); memcpy(mdir, dirs, count); }
    for (int i = start; mine && mdir && a && r && i < count; i++) {
        if (Rel[0]) Join(r, Rel, mine[i]); else wcscpy(r, mine[i]);
        Join(a, Dir, mine[i]);
        if (SkipPath(r, mdir[i])) {
            ShUtf16ToUtf8(Current, sizeof(Current), r, (ULONG)wcslen(r));
            NTSTATUS st = mdir[i] ? ShDeleteTree(a) : ZwDeleteFile(a);
            DbgPrint("Setup: removed %S (%08x)\n", a, st);
        } else if (mdir[i]) {
            WCHAR *sub = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA'), *subrel = ExAllocatePoolWithTag(NonPagedPool, 520, 'tuSA');
            if (sub && subrel) { wcscpy(sub, a); wcscpy(subrel, r); RemoveUnwanted(sub, subrel, Depth + 1); }
            if (sub) ExFreePool(sub);
            if (subrel) ExFreePool(subrel);
        }
    }
    if (mine) ExFreePool(mine);
    if (mdir) ExFreePool(mdir);
    if (buf) ExFreePool(buf);
    if (a) ExFreePool(a);
    if (r) ExFreePool(r);
}

static BOOLEAN ParseDateTime(PTIME_FIELDS t);
/* a new installation, after the Windows 2000 pages: setup.ini (the names, the key, the workgroup), the Administrator
   account (users.ini), the defaults every account starts from (settings.ini: 800 x 600), the time zone and the clock */
static NTSTATUS SaveGuiFiles(VOID)
{
    CHAR text[1200], key[32], comps[200];
    TIME_FIELDS now;
    HalQueryRealTimeClock(&now);
    ShFormatProductKey(KeyRaw, key);
    ComponentsText(comps, sizeof(comps));
    int n = _snprintf(text, sizeof(text), "; ApexOS 2003 Setup\r\n[Setup]\r\nComputerName=%s\r\nRegisteredOwner=%s\r\nRegisteredOrganization=%s\r\n"
                      "Workgroup=%s\r\nLocale=%s\r\nNetwork=%s\r\nInstalledOn=%u/%u/%u\r\nBuild=%u\r\nProductKey=%s\r\nEdition=%s\r\nComponents=%s\r\nFirstBoot=1\r\n",
                      PcEdit.Text, OwnerEdit.Text, OrgEdit.Text, WgEdit.Text, Locales[LocaleSel], NetCustom ? "Custom" : "Typical",
                      now.Month, now.Day, now.Year, NtBuildNumber, key, ShEditionNames[KeyEdition], comps);
    NTSTATUS st = IoWriteWholeFile(L"C:\\ApexOS\\setup.ini", text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;
    /* no accounts yet: the OOBE makes the first one (ApexOS 2003, like XP) */
    n = _snprintf(text, sizeof(text), "; ApexOS 2003 user accounts. Change them in Control Panel > User Accounts.\r\n");
    st = IoWriteWholeFile(L"C:\\ApexOS\\users.ini", text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;
    n = _snprintf(text, sizeof(text), "; ApexOS 2003 settings (from Setup)\r\n[Personalize]\r\nTheme=%u\r\nThemeName=%s\r\n[Display]\r\nWidth=800\r\nHeight=600\r\nColors=32\r\n",
                  SH_DEFAULT_THEME, ShThemes[SH_DEFAULT_THEME].Name);
    st = IoWriteWholeFile(L"C:\\ApexOS\\settings.ini", text, (ULONG)n);
    if (!NT_SUCCESS(st)) return st;
    MkDir(L"C:\\Users");
    /* the time zone, then the date and time typed on the Date and Time page */
    DtSetZone(ZoneSel);
    TIME_FIELDS tf = now;
    if (ParseDateTime(&tf)) HalSetRealTimeClock(&tf);
    return STATUS_SUCCESS;
}

static VOID GuiInstallWork(VOID)
{
    NTSTATUS st;
    Step = 0;
    Permille = 20;
    strcpy(Current, "Detecting and installing devices");
    PCI_DEVICE_INFO pci[48];
    ULONG npci = HalPciEnumerate(pci, ARRAYSIZE(pci));
    for (ULONG i = 0; i < npci; i++) {
        _snprintf(Current, sizeof(Current), "Installing device %04X:%04X", pci[i].VendorId, pci[i].DeviceId);
        Permille = 20 + i * 180 / MAX(npci, 1u);
        KeSleepMs(40);
    }
    Step = 1;
    Permille = 220;
    strcpy(Current, "Installing the components you chose");
    RemoveUnwanted(L"\\SystemRoot", L"", 0);
    Step = 2;
    Permille = 800;
    strcpy(Current, "Saving your settings");
    st = Upgrade ? SaveSettingsFiles(L'C') : SaveGuiFiles();
    if (!NT_SUCCESS(st)) { Fail("Your settings could not be saved", st); return; }
    Step = 3;
    Permille = 940;
    strcpy(Current, "Removing temporary files");
    ZwDeleteFile(GUISETUP_INI);
    KeSleepMs(400);
    Permille = 1000;
    Step = 4;
    DbgPrint("Setup: Setup Wizard finished\n");
}

BOOLEAN SetupGuiPending(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, GUISETUP_INI, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID RepairWork(VOID)
{
    WCHAR media[8];
    ScanDisks();
    int i = FindInstalled();
    if (i < 0) {
        strcpy(RepairText, "Startup Repair couldn't find an ApexOS 2003 installation on disk 0. Install ApexOS 2003 first.");
        OpStatus = STATUS_NOT_FOUND;
        return;
    }
    if (!FindMedia(media)) { strcpy(RepairText, "The ApexOS 2003 disc can't be read."); OpStatus = STATUS_NO_MEDIA_IN_DEVICE; return; }
    /* the installed edition, from its SETUP.INI, for the boot screen */
    CHAR edition[32] = "";
    if (Rows[i].Letter) {
        WCHAR ini[] = L"X:\\ApexOS\\SETUP.INI";
        ini[0] = Rows[i].Letter;
        PCHAR d;
        ULONG len;
        if (NT_SUCCESS(IoReadWholeFile(ini, (PVOID *)&d, &len))) {
            for (ULONG k = 0; k + 8 < len; k++) {
                if ((k && d[k - 1] != '\n') || _strnicmp(d + k, "Edition=", 8)) continue;
                ULONG m = 0;
                for (ULONG j = k + 8; j < len && d[j] != '\r' && d[j] != '\n' && m + 1 < sizeof(edition); j++) edition[m++] = d[j];
                edition[m] = 0;
                break;
            }
            ExFreePool(d);
        }
    }
    NTSTATUS st = InstallBootManager(media, Rows[i].Part, edition);
    WCHAR efi = EfiVolume(&Rows[i]);
    InstallUefiBootFiles(media, efi ? efi : Rows[i].Letter);
    if (NT_SUCCESS(st))
        _snprintf(RepairText, sizeof(RepairText), "Startup Repair rewrote the ApexOS 2003 boot manager on disk 0 and marked partition %u "
                  "(the one with ApexOS 2003) as the one to start from. Restart to start ApexOS 2003.", Rows[i].Part);
    else
        _snprintf(RepairText, sizeof(RepairText), "Startup Repair couldn't fix the boot manager (status %08X).", st);
    OpStatus = st;
}

static VOID Worker(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    OpStatus = STATUS_SUCCESS;
    DROW *r = &Rows[OpRow];
    switch (Op) {
    case OP_INSTALL: if (GuiPhase) GuiInstallWork(); else InstallWork(); break;
    case OP_TEXTCOPY: TextCopyWork(); break;
    case OP_REPAIR: RepairWork(); break;
    case OP_DELETE: OpStatus = IoDeletePartition(r->Disk, r->Part); break;
    case OP_FORMAT: OpStatus = IoFormatPartitionEx(r->Disk, r->Part, r->Label[0] ? r->Label : NULL, r->Type == 0xEF ? IO_FS_EFI : FsChoice); break;
    case OP_CREATE: {
        ULONG num;
        OpStatus = IoCreatePartition(r->Disk, r->Start, OpSectors, &num);
        if (NT_SUCCESS(OpStatus)) OpStatus = IoFormatPartitionEx(r->Disk, num, NULL, FsChoice);
        break;
    }
    }
    Busy = FALSE;
    OpDone = TRUE;
}

static VOID StartOp(int What, int Row)
{
    if (Busy) return;
    Op = What;
    OpRow = Row;
    Busy = TRUE;
    OpDone = FALSE;
    PsCreateSystemThread(NULL, Worker, NULL, 9, "Setup");
    ShInvalidateWindow(&SetupWindow);
}

/* ================================================================ the background */
PSURFACE SetupBuildBackground(LONG W, LONG H)
{
    /*
     * Apex99 Setup's screen, like Windows 2000's: plain navy, the mark with "ApexSoft" and "Apex99
     * Setup" in the top left corner, the copyright in the bottom right. 16 colours; nothing moves.
     */
    PSURFACE s = GdiCreateSurface(W, H);
    if (!s) return NULL;
    GdiFillRect(s, MakeRect(0, 0, W, H), RGB(0, 0, 128));
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : SETUP_LOGO;
    if (mark) GdiDrawImageScaled(s, mark, MakeRect(24, 14, 60, 60), 255);
    FontDraw(s, Apxw.FontUi, 98, 32, "ApexSoft", RGB(192, 192, 192));
    LONG nx = 96 + FontDraw(s, Apxw.FontDisplay, 96, 66, "ApexOS 2003", RGB(255, 255, 255));
    FontDraw(s, Apxw.FontDisplay, nx + 10, 66, "Setup", RGB(192, 192, 192));
    PCSTR copy = "Copyright (C) 1983-2003 ApexSoft";
    FontDraw(s, Apxw.FontSmall, W - 16 - FontMeasure(Apxw.FontSmall, copy), H - 12, copy, RGB(192, 192, 192));
    return s;
}

/* ================================================================ ApexOS 2003: the GUI Setup's screen
 * After the text screens' restart, Setup looks like XP's, done in the Kid's Toy style of the login screen: the sky
 * and the hills, the shelf along the top ("ApexOS 2003" with a "Setup" tag), a toy box down the left with the
 * steps and the time left, and on the right a billboard about ApexOS 2003. The wizard (Classic, like Windows
 * 2000's) sits over the billboard while it asks its questions; while Setup installs, it gets out of the way and
 * the progress shows down the left. */
PSURFACE SetupBuildToyBackground(LONG W, LONG H, PCSTR Tag)
{
    PSURFACE s = GdiCreateSurface(W, H);
    if (!s) return NULL;
    ShToyScene(s, W, H, Tag);
    PCSTR copy = "Copyright (C) 1983-2003 ApexSoft";
    FontDraw(s, Apxw.FontSmall, W - 16 - FontMeasure(Apxw.FontSmall, copy), H - 10, copy, RGB(235, 250, 230));
    return s;
}

static const struct { PCSTR Title, Text; PAPXIMAGE *Icon; } Billboards[] = {
    { "A fresh new look", "ApexOS 2003 is bright and friendly: matte blue title bars, rolling green hills and a Start menu "
      "that keeps the programs you use most just one click away. Similar windows group together on the taskbar, so "
      "it stays tidy however much you have open.", &ShIcons.Pc },
    { "The Internet, your way", "Apex Thundershock 6 takes you to the Web. It blocks the pop-up windows you didn't ask "
      "for, and the Information Bar tells you when it does, so you can still see the ones you want.", &ShIcons.Browser },
    { "Everyone gets a space of their own", "Each person who uses this computer can have an account with a picture, a "
      "desktop and a My Documents folder of their own. Switch between accounts without closing anyone's programs.", &ShIcons.Users },
    { "Stay safe", "Security Center keeps an eye on the Apex Firewall, Automatic Updates and virus protection, and lets "
      "you know when something needs your attention.", &ShIcons.Shield },
    { "Help is close by", "Help and Support Center answers your questions in plain words, and the ApexOS 2003 Tour shows "
      "you around the first time you sign in.", &ShIcons.MbQuestion },
    { "Music, pictures and fun", "Play your music and videos, look through your pictures, and take a break with 3D "
      "Pinball and the other games.", &ShIcons.Media },
};
#define BILLBOARD_MS 24000

static RECT GuiSideRect(LONG H) { return MakeRect(16, 82, 232, H - 82 - 36); }
static RECT GuiBoardRect(LONG W, LONG H) { return MakeRect(264, 82, W - 264 - 16, H - 82 - 36); }

/* where Setup is: 0 Collecting information, 1 Preparing installation (both in the text screens), 2 Installing
   ApexOS (the wizard's questions), 3 Finalizing installation */
static int GuiStep(VOID) { return Page == PG_INSTALL || Page == PG_DONE ? 3 : 2; }

static ULONG GuiMinutes(VOID)
{
    static const int order[] = { PG_GUIWELCOME, PG_REGION, PG_KEY, PG_DATETIME, PG_NETWORK, PG_WORKGROUP };
    if (Page == PG_INSTALL) return 1 + (1000 - MIN(Permille, 1000u)) * 12 / 1000;
    if (Page == PG_DONE) return 1;
    for (int i = 0; i < (int)ARRAYSIZE(order); i++) if (order[i] == Page) return 25 - i * 2;
    return 13;
}

static VOID GuiBackdrop(PSURFACE s, LONG W, LONG H)
{
    if (!GuiPhase) return;
    static PCSTR const steps[4] = { "Collecting information", "Preparing installation", "Installing ApexOS", "Finalizing installation" };
    RECT side = GuiSideRect(H);
    ShToyBox(s, side, "Setup");
    LONG y = side.top + 76, cur = GuiStep();
    for (LONG i = 0; i < 4; i++, y += 38) {
        RECT b = MakeRect(side.left + 18, y - 15, 20, 20);
        if (i < cur) {
            ShToyBubble(s, b, ShToyColors[1], FALSE);
            GdiFillRect(s, MakeRect(b.left + 5, b.top + 9, 3, 3), RGB(255, 255, 255));
            for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(b.left + 7 + k, b.top + 11 - k, 2, 3), RGB(255, 255, 255));
            FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(90, 110, 140));
        } else if (i == cur) {
            ShToyBubble(s, b, ShToyColors[0], TRUE);
            FontDraw(s, Apxw.FontUiBold, side.left + 48, y, steps[i], RGB(20, 60, 140));
        } else {
            ShToyBubble(s, b, RGB(190, 200, 215), FALSE);
            FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(140, 150, 165));
        }
    }
    /* the time left */
    y += 10;
    GdiFillRect(s, MakeRect(side.left + 18, y - 8, side.right - side.left - 36, 2), RGB(255, 196, 60));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 18, "Setup will complete in", RGB(60, 80, 110));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 36, "approximately:", RGB(60, 80, 110));
    CHAR t[40];
    ULONG m = GuiMinutes();
    _snprintf(t, sizeof(t), "%u minute%s", m, m == 1 ? "" : "s");
    FontDraw(s, Apxw.FontDisplay, side.left + 18, y + 70, t, RGB(20, 60, 140));
    /* installing: what's being done, and a toy progress bar */
    if (Page == PG_INSTALL || Page == PG_DONE) {
        LONG py = y + 104;
        FontDrawFit(s, Apxw.FontSmall, side.left + 18, py, Page == PG_DONE ? "Setup is restarting the computer..." : Current,
                    RGB(60, 80, 110), side.right - side.left - 36);
        RECT tr = MakeRect(side.left + 18, py + 10, side.right - side.left - 36, 18);
        GdiRoundRect(s, tr, 9, RGB(214, 226, 242), RGB(236, 242, 250));
        GdiRoundFrame(s, tr, 9, RGB(150, 176, 214));
        LONG fw = (tr.right - tr.left - 4) * (LONG)MIN(Permille, 1000u) / 1000;
        if (fw >= 14) GdiRoundRect(s, MakeRect(tr.left + 2, tr.top + 2, fw, 14), 7, RGB(120, 210, 90), RGB(60, 160, 40));
    }
    /* the billboard: the wizard covers it while it asks its questions */
    RECT bb = GuiBoardRect(W, H);
    ULONG i = (ULONG)(ShTicks() / BILLBOARD_MS) % ARRAYSIZE(Billboards);
    ShToyBox(s, bb, Billboards[i].Title);
    PAPXIMAGE ic = *Billboards[i].Icon;
    LONG bx = bb.left + 28, by = bb.top + 78, bw = bb.right - bb.left - 56;
    if (ic) { GdiDrawImageScaled(s, ic, MakeRect(bx, by, 64, 64), 255); bx += 84; bw -= 84; }
    Wrapped(s, Apxw.FontUi, bx, by + 16, bw, Billboards[i].Text, RGB(40, 60, 90));
    /* the billboard's dots: which one of how many */
    for (ULONG k = 0; k < ARRAYSIZE(Billboards); k++)
        ShToyBubble(s, MakeRect(bb.left + (bb.right - bb.left) / 2 - (LONG)ARRAYSIZE(Billboards) * 9 + (LONG)k * 18, bb.bottom - 30, 12, 12),
                    k == i ? ShToyColors[0] : RGB(200, 210, 225), FALSE);
}

/* the wizard over the billboard, or out of the way while Setup installs */
static VOID GuiPlaceWizard(VOID)
{
    if (!GuiPhase) return;
    BOOLEAN away = Page == PG_INSTALL || Page == PG_DONE;
    if (away != SetupWindow.Minimized) {
        SetupWindow.Minimized = away;
        ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
    }
}

/* ================================================================ layout */
/*
 * Apex99 Setup is a Windows 2000 wizard: the first and last pages ("exterior") have a navy watermark
 * down the left and white beside it; the pages between ("interior") have a white header strip (a bold
 * title, a subtitle and the mark) over a silver page. < Back, Next > and Cancel sit along the bottom,
 * under an etched line.
 */
#define HEAD_H 54                       /* the interior pages' white header */
#define FOOT_H 42                       /* the buttons' strip */
#define WM_W   164                      /* the exterior pages' watermark */
#define WIZ_W  480                      /* Apex99: the wizard's size, like the old Apex99 Setup's (480 x 340) */
#define WIZ_H  340
static RECT ContentRect(RECT c) { return (RECT){ c.left + 22, c.top + HEAD_H + 4, c.right - 22, c.bottom - FOOT_H - 6 }; }
static RECT ExtRect(RECT c) { return (RECT){ c.left + WM_W + 16, c.top + 16, c.right - 16, c.bottom - FOOT_H - 10 }; }
static RECT CancelRect(RECT c) { return MakeRect(c.right - 10 - 75, c.bottom - 32, 75, 23); }
static RECT NextRect(RECT c) { return MakeRect(c.right - 10 - 75 - 8 - 75, c.bottom - 32, 75, 23); }
static RECT BackRect(RECT c) { return MakeRect(c.right - 10 - 75 - 8 - 75 - 75, c.bottom - 32, 75, 23); }
static RECT WelcomeOptRect(RECT c, int i) { RECT r = ExtRect(c); return MakeRect(r.left, r.top + 166 + i * 24, r.right - r.left, 22); }
static RECT InstallNowRect(RECT c) { return WelcomeOptRect(c, 0); }
static RECT RepairRect(RECT c) { return WelcomeOptRect(c, 1); }
static RECT TryRect(RECT c) { return WelcomeOptRect(c, 2); }
static RECT KeyRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left + 96, r.top + 76, 270, 26); }
static RECT LicRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 4, r.right - r.left, r.bottom - r.top - 32); }
static RECT AcceptRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.bottom - 22, 240, 20); }
static RECT TypeRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 26 + i * 100, r.right - r.left, 94); }
#define ROW_H  20
#define TABLE_ROWS 5
static RECT TableRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 2, r.right - r.left, 26 + ROW_H * TABLE_ROWS + 4); }
static RECT RowRect(RECT c, int i) { RECT t = TableRect(c); return MakeRect(t.left + 2, t.top + 26 + (i - RowTop) * ROW_H, t.right - t.left - 4, ROW_H); }
static RECT DiskBtnRect(RECT c, int i) { RECT t = TableRect(c); return MakeRect(t.left + i * 81, t.bottom + 6, 75, 23); }
static RECT FsRect(RECT c, int i) { RECT t = TableRect(c); return MakeRect(t.left + 74 + i * 66, t.bottom + 36, 62, 18); }
static RECT SizeRect(RECT c) { RECT t = TableRect(c); return MakeRect(t.left + 36, t.bottom + 60, 64, 22); }
static RECT ApplyRect(RECT c) { RECT t = TableRect(c); return MakeRect(t.left + 136, t.bottom + 60, 75, 23); }
static RECT CancelNewRect(RECT c) { RECT t = TableRect(c); return MakeRect(t.left + 217, t.bottom + 60, 75, 23); }
static RECT FeatRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 2 + i * 23, r.right - r.left, 22); }
static RECT UserRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 18, 210, 22); }
static RECT PwRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 62, 210, 22); }
static RECT Pw2Rect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 106, 210, 22); }
static RECT PcRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 150, 210, 22); }
static RECT PicRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left + 240 + (i % 5) * 39, r.top + 20 + (i / 5) * 39, 34, 34); }
#define TH_W 56                         /* four to a row */
#define TH_H 38
static RECT ThemeRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left + (i % 4) * (TH_W + 6), r.top + 2 + (i / 4) * (TH_H + 18), TH_W, TH_H + 15); }
static RECT WallRect(RECT c, int i)  /* i: 0 = the theme's, 1..13 pictures, 14..17 colours */
{
    RECT r = ContentRect(c);
    return MakeRect(r.left + i * 25, r.top + 186, 22, 16);
}
static RECT PreviewRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.right - 158, r.top + 8, 150, 100); }
static RECT RepOptRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 2 + i * 44, r.right - r.left, 42); }
static RECT GField(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left + 160, r.top + (Page == PG_NAME ? 76 : 60) + i * 32, 210, 22); }   /* the Windows 2000 pages' boxes */
static RECT LocaleRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left + 120, r.top + 50, 250, 21); }
static RECT ZoneRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 150, r.right - r.left, 21); }
static RECT GRadio(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 40 + i * 74, r.right - r.left, 22); }
static RECT WgNameRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left + 24, r.top + 84, 220, 22); }
static RECT NetStatusRect(RECT c) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 4, r.right - r.left, 48); }
static RECT NetRetryRect(RECT c) { RECT st = NetStatusRect(c); return MakeRect(st.right - 92, st.top + 12, 84, 23); }
static RECT NetLocRect(RECT c, int i) { RECT r = ContentRect(c); return MakeRect(r.left, r.top + 82 + i * 46, r.right - r.left, 44); }

/* ================================================================ painting */
#define INK       RGB(0, 0, 0)
#define TEXT      RGB(0, 0, 0)
#define DIM       RGB(128, 128, 128)
#define LINK      RGB(0, 0, 255)

#define FACE      RGB(212, 208, 200)       /* Windows 2000's button face (the VGA's silver in 16 colours) */
#define SHADOW    RGB(128, 128, 128)
#define DARK      RGB(64, 64, 64)

/* the 3-D edges of the time: sunken (a text box, a list) and etched (a separator line) */
static VOID Sunken(PSURFACE s, RECT r)
{
    LONG w = r.right - r.left, h = r.bottom - r.top;
    GdiFillRect(s, MakeRect(r.left, r.top, w, 1), SHADOW);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, h), SHADOW);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, w, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, h), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, w - 2, 1), DARK);
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, h - 2), DARK);
    GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, w - 2, 1), FACE);
    GdiFillRect(s, MakeRect(r.right - 2, r.top + 1, 1, h - 2), FACE);
}

static VOID Raised(PSURFACE s, RECT r)
{
    LONG w = r.right - r.left, h = r.bottom - r.top;
    GdiFillRect(s, r, FACE);
    GdiFillRect(s, MakeRect(r.left, r.top, w, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.left, r.top, 1, h), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, w, 1), DARK);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, h), DARK);
    GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, w - 2, 1), SHADOW);
    GdiFillRect(s, MakeRect(r.right - 2, r.top + 1, 1, h - 2), SHADOW);
}

static VOID Etched(PSURFACE s, LONG x, LONG y, LONG w)
{
    GdiFillRect(s, MakeRect(x, y, w, 1), SHADOW);
    GdiFillRect(s, MakeRect(x, y + 1, w, 1), RGB(255, 255, 255));
}

/* a list's scroll bar: a silver track and a raised thumb */
static VOID ScrollBar(PSURFACE s, RECT Track, LONG Top, LONG Len)
{
    GdiFillRect(s, Track, RGB(236, 233, 216));
    Raised(s, MakeRect(Track.left, Top, Track.right - Track.left, Len));
}

/* no hover in Windows 2000: a chosen thumbnail or row gets a navy frame */
static VOID Select(PSURFACE s, RECT r, BOOLEAN Sel, BOOLEAN Hot)
{
    UNREFERENCED_PARAMETER(Hot);
    if (!Sel) return;
    for (int k = 0; k < 2; k++) {
        RECT f = InflateRectR(r, -k);
        GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(10, 36, 106));
        GdiFillRect(s, MakeRect(f.left, f.bottom - 1, f.right - f.left, 1), RGB(10, 36, 106));
        GdiFillRect(s, MakeRect(f.left, f.top, 1, f.bottom - f.top), RGB(10, 36, 106));
        GdiFillRect(s, MakeRect(f.right - 1, f.top, 1, f.bottom - f.top), RGB(10, 36, 106));
    }
}

static VOID Check(PSURFACE s, LONG x, LONG y, BOOLEAN On, BOOLEAN Hot, BOOLEAN Enabled)
{
    UNREFERENCED_PARAMETER(Hot);
    RECT b = MakeRect(x, y, 13, 13);
    GdiFillRect(s, b, Enabled ? RGB(255, 255, 255) : FACE);
    Sunken(s, b);
    if (On) {
        ULONG ink = Enabled ? RGB(0, 0, 0) : SHADOW;
        for (int d = 0; d < 3; d++) {
            GdiLine(s, x + 3, y + 5 + d, x + 5, y + 7 + d, ink);
            GdiLine(s, x + 5, y + 7 + d, x + 9, y + 3 + d, ink);
        }
    }
}

/* an option button: a sunken white circle, a black dot when it's the one chosen */
static VOID Radio(PSURFACE s, LONG x, LONG y, BOOLEAN On, BOOLEAN Enabled)
{
    static const char *const ring[12] = {
        "    ssss    ", "  ssddddss  ", " sddoooodds ", " sdooooooWw ", "sdooooooooWw", "sdooooooooWw",
        "sdooooooooWw", "sdooooooooWw", " sdooooooWw ", " sWWooooWWw ", "  wwWWWWww  ", "    wwww    " };
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 12; i++) {
            char k = ring[j][i];
            ULONG c = k == 's' ? SHADOW : k == 'd' ? DARK : k == 'w' ? RGB(255, 255, 255) : k == 'W' ? FACE
                    : k == 'o' ? (Enabled ? RGB(255, 255, 255) : FACE) : 0xFFFFFFFF;
            if (c != 0xFFFFFFFF) GdiFillRect(s, MakeRect(x + i, y + j, 1, 1), c);
        }
    if (On) {
        ULONG ink = Enabled ? RGB(0, 0, 0) : SHADOW;
        GdiFillRect(s, MakeRect(x + 5, y + 4, 2, 4), ink);
        GdiFillRect(s, MakeRect(x + 4, y + 5, 4, 2), ink);
    }
}

static PCSTR HeadTitle;                  /* an interior page's title: its header strip shows it (Paint) */
static VOID Title(PSURFACE s, RECT r, PCSTR Text)
{
    UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(r);
    HeadTitle = Text;
}

static VOID ProgressBar(PSURFACE s, RECT r, ULONG Value, ULONG Max)
{
    /* Windows 2000's: a sunken well that fills with navy blocks (still: no light sweeping along it) */
    GdiFillRect(s, r, RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, 1), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, r.bottom - r.top - 2), RGB(0, 0, 0));
    LONG in = r.right - r.left - 6, w = (LONG)((ULONGLONG)in * Value / MAX(Max, 1u));
    for (LONG x = 0; x + 8 <= w; x += 10) GdiFillRect(s, MakeRect(r.left + 3 + x, r.top + 3, 8, r.bottom - r.top - 6), RGB(0, 0, 128));
}

static VOID Spinner(PSURFACE s, LONG x, LONG y, ULONG Color)
{
    /* Apex99 Setup animates nothing: a still hourglass where something is busy */
    UNREFERENCED_PARAMETER(Color);
    GdiFillRect(s, MakeRect(x - 5, y - 7, 11, 2), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(x - 5, y + 6, 11, 2), RGB(0, 0, 0));
    for (LONG k = 0; k < 6; k++) {
        LONG half = 4 - k * 4 / 6;
        GdiFillRect(s, MakeRect(x - half, y - 5 + k, half * 2 + 1, 1), k < 2 ? RGB(128, 128, 0) : RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(x - half, y + 5 - k, half * 2 + 1, 1), k > 2 ? RGB(128, 128, 0) : RGB(0, 0, 0));
    }
}

static VOID Tick16(PSURFACE s, LONG x, LONG y, ULONG Ink)
{
    for (int d = 0; d < 2; d++) {
        GdiLine(s, x + 2, y - 5 + d, x + 6, y - 1 + d, Ink);
        GdiLine(s, x + 6, y - 1 + d, x + 13, y - 9 + d, Ink);
    }
}

static VOID WarnIcon(PSURFACE s, LONG x, LONG y, BOOLEAN Bad)
{
    if (Bad) {                                  /* a yellow triangle with a black "!" */
        for (LONG k = 0; k < 15; k++) {
            LONG half = k / 2;
            GdiFillRect(s, MakeRect(x + 8 - half - 1, y + 1 + k, half * 2 + 3, 1), RGB(0, 0, 0));
            if (k > 0 && k < 14) GdiFillRect(s, MakeRect(x + 8 - half, y + 1 + k, half * 2 + 1, 1), RGB(255, 255, 0));
        }
        GdiFillRect(s, MakeRect(x + 7, y + 5, 2, 6), RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(x + 7, y + 12, 2, 2), RGB(0, 0, 0));
    } else {                                    /* a white speech balloon with a blue "i" */
        GdiFillRect(s, MakeRect(x + 1, y + 1, 15, 12), RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(x + 2, y + 2, 13, 10), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(x + 4, y + 13, 3, 3), RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(x + 8, y + 3, 2, 2), RGB(0, 0, 255));
        GdiFillRect(s, MakeRect(x + 8, y + 6, 2, 5), RGB(0, 0, 255));
    }
}

/* the exterior pages' watermark: navy, the mark and the name, blue and teal curves sweeping across */
/* the exterior pages' watermark: ApexOS 2003's sky over green hills, the matte mark and the name */
static VOID Watermark(PSURFACE s, RECT r)
{
    LONG W = r.right - r.left, H = r.bottom - r.top;
    GdiGradientRect(s, r, RGB(40, 104, 210), RGB(120, 180, 245));
    static const ULONG hill[2][2] = { { RGB(110, 196, 80), RGB(60, 140, 44) }, { RGB(88, 176, 60), RGB(46, 116, 32) } };
    for (int k = 0; k < 2; k++)
        for (LONG x = 0; x < W; x++) {
            LONG y = H - 56 + k * 22 - (LONG)((LONGLONG)26 * GdiSin((LONG)((x + k * 70) * 512 / MAX(W, 1))) / 4096);
            if (y < H) GdiGradientRect(s, MakeRect(r.left + x, r.top + y, 1, H - y), hill[k][0], hill[k][1]);
        }
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : SETUP_LOGO;
    if (mark) GdiDrawImageScaled(s, mark, MakeRect(r.left + (W - 80) / 2, r.top + 34, 80, 80), 255);
    FontDraw(s, Apxw.FontUi, r.left + (W - FontMeasure(Apxw.FontUi, "ApexSoft")) / 2, r.top + 140, "ApexSoft", RGB(225, 236, 255));
    FontDraw(s, Apxw.FontDisplay, r.left + (W - FontMeasure(Apxw.FontDisplay, "ApexOS")) / 2, r.top + 172, "ApexOS", RGB(255, 255, 255));
    FontDraw(s, Apxw.FontDisplay, r.left + (W - FontMeasure(Apxw.FontDisplay, "2003")) / 2, r.top + 204, "2003", RGB(255, 210, 90));
}

static PAPXIMAGE Thumb(ULONG i)
{
    if (i >= SH_THEME_COUNT) return NULL;
    if (!Thumbs[i] && ShThemes[i].Thumbnail) Thumbs[i] = ShLoadImageFile(ShThemes[i].Thumbnail);
    return Thumbs[i];
}

static VOID PaintDisk(PSHWINDOW w, PSURFACE s, RECT c, RECT r)
{
    Title(s, r, DiskUtilityOnly ? "Disk Utility: partitions on this computer's disks" : "Where do you want to install ApexOS 2003?");
    RECT t = TableRect(c);
    GdiFillRect(s, t, RGB(255, 255, 255));
    Sunken(s, t);
    LONG cName = t.left + 26, cTotal = t.right - 222, cFree = t.right - 146, cType = t.right - 70;
    /* the list's column headers: raised silver buttons, as in Windows 2000 */
    LONG cuts[5] = { t.left + 2, cTotal - 4, cFree - 2, cType - 4, t.right - 2 };
    for (int i = 0; i < 4; i++) Raised(s, MakeRect(cuts[i], t.top + 2, cuts[i + 1] - cuts[i], 22));
    FontDraw(s, Apxw.FontUi, cName, t.top + 17, "Name", TEXT);
    FontDraw(s, Apxw.FontUi, cFree - 8 - FontMeasure(Apxw.FontUi, "Total"), t.top + 17, "Total", TEXT);
    FontDraw(s, Apxw.FontUi, cType - 10 - FontMeasure(Apxw.FontUi, "Free"), t.top + 17, "Free", TEXT);
    FontDraw(s, Apxw.FontUi, cType, t.top + 17, "Type", TEXT);
    RECT clip = s->Clip, tc;
    IntersectRect(&tc, &clip, &(RECT){ t.left + 1, t.top + 26, t.right - 1, t.bottom - 1 });
    GdiSetClip(s, &tc);
    if (!RowCount)
        FontDraw(s, Apxw.FontUi, cName, t.top + 44, DiskCount ? "No partitions or free space" : "No hard disks were found", DIM);
    for (int i = RowTop; i < RowCount && i < RowTop + TABLE_ROWS; i++) {
        DROW *d = &Rows[i];
        RECT rr = RowRect(c, i);
        BOOLEAN on = i == RowSel;
        if (on) GdiFillRect(s, MakeRect(cName - 3, rr.top + 1, t.right - cName - 2, rr.bottom - rr.top - 2), RGB(10, 36, 106));
        if (ShIcons.Hdd16) GdiDrawImage(s, ShIcons.Hdd16, t.left + 6, rr.top + 2, d->Free ? 120 : 255);
        CHAR name[96], tot[24], fr[24], type[24];
        if (d->Free) _snprintf(name, sizeof(name), "Disk %u Unallocated", d->Disk);
        else {
            int n = _snprintf(name, sizeof(name), "Disk %u Partition %u", d->Disk, d->Part);
            if (d->Letter) _snprintf(name + n, sizeof(name) - n, " (%c:)", (CHAR)d->Letter);
        }
        SizeText(tot, sizeof(tot), d->Sectors * 512);
        if (d->Free) SizeText(fr, sizeof(fr), d->Sectors * 512);
        else if (d->Formatted) SizeText(fr, sizeof(fr), d->FreeBytes);
        else strcpy(fr, "");
        if (d->Free) type[0] = 0;
        else if (!d->Formatted) _snprintf(type, sizeof(type), d->Type == 0x0C || d->Type == 0x0B ? "Raw" : "Type %02X", d->Type);
        else if (d->Type == 0xEF) strcpy(type, "Reserved");
        else _snprintf(type, sizeof(type), "%s", d->Fs[0] ? d->Fs : d->Active ? "System" : "Primary");
        LONG base = rr.top + 15;
        ULONG ink = on ? RGB(255, 255, 255) : TEXT;
        FontDrawFit(s, Apxw.FontUi, cName, base, name, on ? ink : d->Free ? DIM : INK, cTotal - cName - 6);
        FontDraw(s, Apxw.FontUi, cFree - 8 - FontMeasure(Apxw.FontUi, tot), base, tot, ink);
        FontDraw(s, Apxw.FontUi, cType - 10 - FontMeasure(Apxw.FontUi, fr), base, fr, ink);
        FontDraw(s, Apxw.FontUi, cType, base, type, ink);
        if (d->HasApex) GdiDrawImageScaled(s, SETUP_LOGO_SMALL, MakeRect(t.right - 20, rr.top + 2, 16, 16), 255);
    }
    GdiSetClip(s, &clip);
    if (RowCount > TABLE_ROWS) {                       /* a thin scroll position */
        LONG th = t.bottom - t.top - 28, bh = MAX(20, th * TABLE_ROWS / RowCount);
        LONG by = t.top + 26 + (th - bh) * RowTop / MAX(1, RowCount - TABLE_ROWS);
        ScrollBar(s, MakeRect(t.right - 18, t.top + 26, 16, th), by, bh);
    }

    /* drive options */
    BOOLEAN sel = RowSel >= 0 && RowSel < RowCount && !Busy;
    DROW *d = sel ? &Rows[RowSel] : NULL;
    static PCSTR const names[] = { "Refresh", "Delete", "Format", "New" };
    BOOLEAN en[4] = { !Busy, d && !d->Free, d && !d->Free, d && d->Free };
    for (int i = 0; i < 4; i++) {
        RECT b = DiskBtnRect(c, i);
        if (en[i] && !(NewOpen && i == 3)) ShDrawButton(s, b, names[i], w->Hot == E_REFRESH + i, w->Pressed == E_REFRESH + i);
        else ShDrawFlatButton(s, b, names[i], FALSE, FALSE, FALSE);
    }
    /* the file system to format with (Milestone 38) */
    RECT f0 = FsRect(c, 0);
    FontDraw(s, Apxw.FontUi, t.left, f0.top + 13, "File system:", TEXT);
    for (int i = 0; i < 3; i++) {
        RECT o = FsRect(c, i);
        Radio(s, o.left, o.top + 2, FsChoice == (ULONG)i, !Busy);
        FontDraw(s, Apxw.FontUi, o.left + 18, o.top + 13, FsNames[i], Busy ? DIM : TEXT);
    }
    LONG y = f0.bottom + 8;
    if (NewOpen) {
        RECT sr = SizeRect(c);
        FontDraw(s, Apxw.FontUi, t.left, sr.top + 15, "Size:", TEXT);
        ShEditPaint(s, sr, &SizeEdit, ShIsActive(w) && Focus == E_SIZE, CaretOn);
        FontDraw(s, Apxw.FontUi, sr.right + 6, sr.top + 15, "MB", TEXT);
        ShDrawButton(s, ApplyRect(c), "Apply", w->Hot == E_APPLY, w->Pressed == E_APPLY);
        ShDrawButton(s, CancelNewRect(c), "Cancel", w->Hot == E_CANCELNEW, w->Pressed == E_CANCELNEW);
    } else if (Busy) {
        Spinner(s, r.left + 8, y + 8, RGB(0, 0, 128));
        FontDraw(s, Apxw.FontUi, r.left + 24, y + 13, Op == OP_FORMAT ? "Formatting..." : Op == OP_DELETE ? "Deleting the partition..."
                 : "Creating the partition...", TEXT);
    } else if (DiskMsg[0]) {
        WarnIcon(s, r.left, y, DiskMsgBad);
        Wrapped(s, Apxw.FontSmall, r.left + 22, y + 11, r.right - r.left - 22, DiskMsg, DiskMsgBad ? RGB(150, 70, 10) : TEXT);
    }
}

static VOID PaintPreview(PSURFACE s, RECT p)
{
    const APX_THEME *t = &ShThemes[ThemeSel];
    /* a little monitor */
    GdiRoundRect(s, InflateRectR(p, 6), 6, RGB(60, 64, 72), RGB(30, 32, 38));
    GdiFillRect(s, MakeRect((p.left + p.right) / 2 - 22, p.bottom + 6, 44, 10), RGB(80, 84, 92));
    GdiFillRect(s, MakeRect((p.left + p.right) / 2 - 40, p.bottom + 16, 80, 4), RGB(100, 104, 112));
    PAPXIMAGE img = WallSel >= 100 ? NULL : Thumb(WallSel < 0 ? ThemeSel : (ULONG)WallSel);
    if (WallSel >= 100) GdiFillRect(s, p, WallColors[WallSel - 100]);
    else if (img) GdiDrawImageScaled(s, img, p, 255);
    else GdiGradientRect(s, p, RGB(t->Tint[0], t->Tint[1], t->Tint[2]), RGB(t->Accent[0], t->Accent[1], t->Accent[2]));
    if (WallSel >= 0 && img) {
        /* the theme's own thumbnail shows its windows; a picture shows a sample window in the theme's colours */
        RECT win = MakeRect(p.left + 26, p.top + 16, 90, 56);
        ULONG tint = RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
        GdiRoundRect(s, win, t->Style == STYLE_METRO || t->Style == STYLE_CLASSIC ? 0 : 4, ShMix(tint, RGB(255, 255, 255), 60), tint);
        GdiFillRect(s, MakeRect(win.left + 3, win.top + 13, 84, 40), t->Dark ? RGB(40, 42, 48) : RGB(250, 250, 250));
        RECT tb = MakeRect(p.left, p.bottom - 12, p.right - p.left, 12);
        GdiFillRect(s, tb, RGB(t->Taskbar[0], t->Taskbar[1], t->Taskbar[2]));
        LONG ox = t->Style == STYLE_FLUENT ? (p.left + p.right) / 2 - 5 : p.left + 3;
        GdiRoundRect(s, MakeRect(ox, tb.top + 1, 10, 10), 5, RGB(t->Accent[0], t->Accent[1], t->Accent[2]), RGB(t->Accent[0], t->Accent[1], t->Accent[2]));
    }
    GdiRoundFrame(s, p, 1, RGB(20, 20, 24));
}

static VOID SummaryLine(PSURFACE s, LONG x, LONG *y, LONG w, PCSTR Label, PCSTR Value)
{
    FontDraw(s, Apxw.FontUi, x, *y, Label, INK);
    LONG ny = Wrapped(s, Apxw.FontUi, x + 104, *y, w - 104, Value, INK);
    *y = MAX(ny, *y + 18) + 2;
}

static const CHAR LicText[] =
    "APEXOS 2003 LICENSE TERMS\n"
    "These terms are an agreement between you and the authors of ApexOS 2003. Please read them. They apply to "
    "ApexOS 2003, the software on this disc, and to its updates.\n"
    "1. WHAT YOU MAY DO. You may install and use any number of copies of ApexOS 2003 on your own computers and "
    "virtual machines, look at how it works, change it, and share it with others.\n"
    "2. THE PRODUCT KEY. Setup asks for the product key that came with your copy of ApexOS 2003. "
    "It's a checksum, not copy protection; any of the keys that come with ApexOS 2003 will do.\n"
    "3. OTHER PEOPLE'S WORK. ApexOS 2003 includes and works with software by others: BearSSL, the Space Cadet "
    "pinball decompilation, LLVM's C++ runtime, musl, ClassiCube, RetroArch and its cores, and UZDoom. Each "
    "keeps its own license; see the README and the folders under ext.\n"
    "4. NO WARRANTY. ApexOS 2003 is a hobby operating system. It is provided \"as is\", without warranty of any "
    "kind. It is not meant to keep important data safe: keep copies of your files elsewhere. The authors are "
    "not liable for any damage, data loss or bad hair days arising from its use.\n"
    "5. INSTALLING. Setup can change the partitions on your disks. Deleting or formatting a partition erases "
    "what's on it. Install to a virtual machine, or to a disk you don't need for anything else.\n"
    "6. ENTIRE AGREEMENT. These terms are the whole agreement for ApexOS 2003. If you don't accept them, don't "
    "install ApexOS 2003; you can still try it from the disc.\n"
    "By checking the box below, you accept these terms.";

static BOOLEAN Exterior(VOID)
{
    return Page == PG_WELCOME || Page == PG_DONE || Page == PG_FAILED || Page == PG_FB_WELCOME || Page == PG_FB_THANKS || Page == PG_GUIWELCOME;
}

static BOOLEAN CancelOk(VOID)
{
    return !FirstBoot && !GuiPhase && !Busy && !Restarting && Page != PG_INSTALL && Page != PG_REPAIRING && Page != PG_DONE;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    Frame++;
    BOOLEAN ext = Exterior();
    HeadTitle = NULL;
    if (ext) {
        Watermark(s, MakeRect(c.left, c.top, WM_W, c.bottom - FOOT_H - c.top));
        GdiFillRect(s, MakeRect(c.left + WM_W, c.top, c.right - c.left - WM_W, c.bottom - FOOT_H - c.top), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(c.left, c.bottom - FOOT_H, c.right - c.left, FOOT_H), FACE);
    } else GdiFillRect(s, c, FACE);
    RECT r = ext ? ExtRect(c) : ContentRect(c);
    LONG mw = r.right - r.left;
    CHAR b[300];
    switch (Page) {
    case PG_WELCOME: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, "Welcome to the ApexOS 2003 Setup Wizard", RGB(0, 0, 0));
        y = Wrapped(s, Apxw.FontUi, r.left, y + 20, mw, "This wizard installs ApexOS 2003 on your computer, repairs an ApexOS 2003 that is "
                    "already installed, or starts ApexOS 2003 from the disc so you can try it first.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, InstallNowRect(c).top - 8, "What do you want to do?", TEXT);
        static PCSTR const opts[3] = { "&Install ApexOS 2003", "&Repair an installed ApexOS 2003", "&Try ApexOS 2003 without installing" };
        for (int i = 0; i < 3; i++) {
            RECT o = WelcomeOptRect(c, i);
            Radio(s, o.left + 2, o.top + 4, WelcomeChoice == i, TRUE);
            LONG x = o.left + 22;
            for (PCSTR p = opts[i]; *p; p++) {      /* the access key, underlined */
                CHAR one[2] = { *p == '&' ? p[1] : *p, 0 };
                LONG cw = FontDraw(s, Apxw.FontUi, x, o.top + 14, one, TEXT);
                if (*p == '&') { GdiFillRect(s, MakeRect(x, o.top + 16, cw, 1), TEXT); p++; }
                x += cw;
            }
        }
        FontDraw(s, Apxw.FontUi, r.left, r.bottom - 2, "To continue, click Next.", TEXT);
        break;
    }
    case PG_GUIWELCOME: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, "Welcome to the ApexOS 2003 Setup Wizard", RGB(0, 0, 0));
        y = Wrapped(s, Apxw.FontUi, r.left, y + 20, mw, Upgrade ?
                    "This wizard finishes upgrading your computer to ApexOS 2003. Setup copied the files from the disc; your files, "
                    "settings and programs are kept." :
                    "This wizard finishes installing ApexOS 2003 on your computer. Setup copied the files from the disc, and now needs "
                    "a little information about how you want to set it up.", TEXT);
        Wrapped(s, Apxw.FontUi, r.left, y + 14, mw, "The wizard takes a few minutes. You can't cancel it: ApexOS 2003 isn't finished "
                "until it's done.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, r.bottom - 2, "To continue, click Next.", TEXT);
        break;
    }
    case PG_REGION: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "You can customize ApexOS 2003 for different regions and languages.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, LocaleRect(c).top + 15, "Locale:", TEXT);
        ShDrawCombo(s, LocaleRect(c), Locales[LocaleSel], w->Hot == E_LOCALE, TRUE);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 104, mw, "The locale is how numbers, currencies and dates are shown. The keyboard "
                "layout is the characters you get when you type.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 165, "Keyboard layout:", TEXT);
        ShDrawCombo(s, MakeRect(r.left + 120, r.top + 150, 250, 21), "US", FALSE, FALSE);
        break;
    }
    case PG_NAME: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "Setup uses the information you give about yourself to personalize "
                "ApexOS 2003. Type your full name and the name of your company or organization.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 0).top + 15, "Name:", TEXT);
        ShEditPaint(s, GField(c, 0), &OwnerEdit, ShIsActive(w) && Focus == E_OWNER, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 1).top + 15, "Organization:", TEXT);
        ShEditPaint(s, GField(c, 1), &OrgEdit, ShIsActive(w) && Focus == E_ORG, CaretOn);
        if (GuiMsg[0]) { WarnIcon(s, r.left, r.top + 150, TRUE); Wrapped(s, Apxw.FontUi, r.left + 22, r.top + 163, mw - 22, GuiMsg, RGB(128, 0, 0)); }
        break;
    }
    case PG_COMPUTER: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "Setup has suggested a name for your computer. On a network, its "
                "administrator can tell you what name to use.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 0).top + 15, "Computer name:", TEXT);
        ShEditPaint(s, GField(c, 0), &PcEdit, ShIsActive(w) && Focus == E_PC, CaretOn);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 110, mw, "Setup makes a user account called Administrator, for when you need "
                "full access to your computer.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 3).top + 15, "Administrator password:", TEXT);
        ShEditPaint(s, GField(c, 3), &PwEdit, ShIsActive(w) && Focus == E_PW, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 4).top + 15, "Confirm password:", TEXT);
        ShEditPaint(s, GField(c, 4), &Pw2Edit, ShIsActive(w) && Focus == E_PW2, CaretOn);
        if (GuiMsg[0]) FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 228, GuiMsg, RGB(128, 0, 0), mw);
        break;
    }
    case PG_DATETIME: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "Set the correct date and time for your computer.", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 0).top + 15, "Date:", TEXT);
        ShEditPaint(s, GField(c, 0), &DateEdit, ShIsActive(w) && Focus == E_DATE, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, GField(c, 1).top + 15, "Time:", TEXT);
        ShEditPaint(s, GField(c, 1), &TimeEdit, ShIsActive(w) && Focus == E_TIME, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, ZoneRect(c).top - 6, "Time Zone", TEXT);
        ShDrawCombo(s, ZoneRect(c), DtZoneName(ZoneSel), w->Hot == E_ZONE, TRUE);
        FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 192, GuiMsg[0] ? GuiMsg : "The date is month/day/year; the time is like 9:30 AM.",
                    GuiMsg[0] ? RGB(128, 0, 0) : DIM, mw);
        break;
    }
    case PG_NETWORK: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "Choose whether to use typical or custom settings:", TEXT);
        static PCSTR const t[2][2] = {
            { "Typical settings", "Sets up the network with the TCP/IP client, which gets its address by itself (DHCP)." },
            { "Custom settings", "You set up the network yourself afterwards, in Network and Dial-up Connections." } };
        for (int i = 0; i < 2; i++) {
            RECT o = GRadio(c, i);
            Radio(s, o.left + 2, o.top + 4, NetCustom == i, TRUE);
            FontDraw(s, Apxw.FontUiBold, o.left + 22, o.top + 15, t[i][0], INK);
            Wrapped(s, Apxw.FontUi, o.left + 22, o.top + 36, mw - 22, t[i][1], TEXT);
        }
        break;
    }
    case PG_WORKGROUP: {
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, "A workgroup is a group of computers that share files and printers.", TEXT);
        RECT o = GRadio(c, 0);
        Radio(s, o.left + 2, o.top + 4, TRUE, TRUE);
        Wrapped(s, Apxw.FontUi, o.left + 22, o.top + 15, mw - 22, "No, this computer isn't on a network with a domain. Put it in this workgroup:", TEXT);
        ShEditPaint(s, WgNameRect(c), &WgEdit, ShIsActive(w), CaretOn);
        o = GRadio(c, 1);
        Radio(s, o.left + 2, o.top + 4, FALSE, FALSE);
        FontDraw(s, Apxw.FontUi, o.left + 22, o.top + 15, "Yes, make this computer a member of a domain", SHADOW);
        FontDrawFit(s, Apxw.FontSmall, o.left + 22, o.top + 34, "ApexOS 2003 can't join a domain.", DIM, mw - 22);
        if (GuiMsg[0]) FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 210, GuiMsg, RGB(128, 0, 0), mw);
        break;
    }
    case PG_KEY: {
        Title(s, r, "Type your product key for activation");
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw,
                "Type the 25-character product key that came with ApexOS 2003. It looks like this: XXXXX-XXXXX-XXXXX-XXXXX-XXXXX "
                "(the dashes are added for you).", TEXT);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 94, "Product key:", TEXT);
        RECT k = KeyRect(c);
        GdiFillRect(s, k, RGB(255, 255, 255));
        Sunken(s, k);
        CHAR f[32];
        ShFormatProductKey(KeyRaw, f);
        LONG x = k.left + 8 + FontDraw(s, Apxw.FontMono, k.left + 8, k.top + 18, f, INK);
        if (CaretOn && ShIsActive(w)) GdiFillRect(s, MakeRect(x + 1, k.top + 5, 1, 16), RGB(0, 0, 0));
        ULONG n = (ULONG)strlen(KeyRaw);
        if (n == 25 && KeyEdition != ED_NONE) {
            Tick16(s, k.right + 10, k.top + 18, RGB(0, 128, 0));
            FontDraw(s, Apxw.FontUiBold, k.right + 30, k.top + 18, "ApexOS 2003", RGB(0, 128, 0));
            Wrapped(s, Apxw.FontUi, r.left, k.bottom + 24, mw, "The key is right. ApexOS 2003 Professional: the desktop, Explorer, "
                    "Apex Thundershock, Apex Mail, the games, Administrative Tools and Device Manager.", TEXT);
        } else if (n == 25 && KeyWrongDisc) {
            WarnIcon(s, k.right + 10, k.top + 5, TRUE);
            KeyWrongText(b, sizeof(b));
            Wrapped(s, Apxw.FontUi, r.left, k.bottom + 24, mw, b, RGB(128, 0, 0));
        } else if (n == 25) {
            WarnIcon(s, k.right + 10, k.top + 5, TRUE);
            Wrapped(s, Apxw.FontUi, r.left, k.bottom + 24, mw, "This product key didn't work. Check it and try again.", RGB(128, 0, 0));
        } else {
            _snprintf(b, sizeof(b), "%u of 25 characters", n);
            FontDraw(s, Apxw.FontSmall, r.left, k.bottom + 18, b, DIM);
        }
        break;
    }
    case PG_LICENSE: {
        Title(s, r, "Please read the license terms");
        RECT lr = LicRect(c);
        GdiFillRect(s, lr, RGB(255, 255, 255));
        Sunken(s, lr);
        RECT clip = s->Clip, tc, inner = InflateRectR(lr, -2);
        IntersectRect(&tc, &clip, &inner);
        GdiSetClip(s, &tc);
        LONG end = Wrapped(s, Apxw.FontUi, lr.left + 6, lr.top + 18 - LicScroll, lr.right - lr.left - 30, LicText, TEXT);
        LicHeight = end - (lr.top + 18 - LicScroll);
        GdiSetClip(s, &clip);
        LONG view = lr.bottom - lr.top - 8;
        if (LicHeight > view) {
            LONG th = lr.bottom - lr.top - 8, bh = MAX(24, th * view / LicHeight);
            LONG by = lr.top + 4 + (th - bh) * LicScroll / MAX(1, LicHeight - view);
            ScrollBar(s, MakeRect(lr.right - 18, lr.top + 2, 16, lr.bottom - lr.top - 4), by, bh);
        }
        RECT a = AcceptRect(c);
        Check(s, a.left, a.top + 3, Accepted, w->Hot == E_ACCEPT, TRUE);
        FontDraw(s, Apxw.FontUi, a.left + 20, a.top + 15, "I accept this agreement", INK);
        break;
    }
    case PG_TYPE: {
        Title(s, r, "Which type of installation do you want?");
        int inst = FindInstalled();
        Wrapped(s, Apxw.FontUi, r.left, r.top + 14, mw, "Choose how Setup installs ApexOS 2003 on this computer:", TEXT);
        for (int i = 0; i < 2; i++) {
            RECT t = TypeRect(c, i);
            BOOLEAN en = i == 1 || inst >= 0;
            Radio(s, t.left + 2, t.top + 4, TypeChoice == i, en);
            FontDraw(s, Apxw.FontUiBold, t.left + 22, t.top + 15, i == 0 ? "Upgrade to ApexOS 2003 (Recommended)" : "Install a new copy of ApexOS 2003 (Clean install)",
                     en ? INK : SHADOW);
            if (i == 0) {
                if (inst >= 0)
                    _snprintf(b, sizeof(b), "Keep your files, settings, accounts and programs, and upgrade the ApexOS 2003 on "
                              "disk 0 partition %u to this version (%u).", Rows[inst].Part, NtBuildNumber);
                else
                    _snprintf(b, sizeof(b), "Keep your files, settings and programs. No installed ApexOS 2003 was found on disk 0, "
                              "so this isn't available.");
            } else {
                strcpy(b, "Pick the partition and the components. An ApexOS 2003 already on that partition is kept in ApexOS.old.");
            }
            Wrapped(s, Apxw.FontUi, t.left + 22, t.top + 34, t.right - t.left - 22, b, en ? TEXT : SHADOW);
        }
        break;
    }
    case PG_DISK:
        PaintDisk(w, s, c, r);
        break;
    case PG_FEATURES: {
        Title(s, r, "Choose what to install");
        for (int i = 0; i < FEATURE_COUNT; i++) {
            RECT f = FeatRect(c, i);
            if (!ExtraAllowed(i)) continue;                 /* only Ultimate (and Business, Apex Office) shows them */
            BOOLEAN on = FeatWanted(i), fixed = Features[i].Required || NotInEdition(i);
            Select(s, f, FALSE, w->Hot == E_FEAT + i && !fixed);
            Check(s, f.left + 4, f.top + 4, on, w->Hot == E_FEAT + i, !fixed);
            FontDrawFit(s, Apxw.FontUiBold, f.left + 24, f.top + 15, Features[i].Name, fixed ? DIM : INK, 150);
            FontDrawFit(s, Apxw.FontSmall, f.left + 178, f.top + 15, !NotInEdition(i) ? Features[i].Description : "Not on this disc",
                        NotInEdition(i) ? DIM : TEXT, f.right - f.left - 178 - 62);
            if (FeatBytes[i]) SizeText(b, sizeof(b), FeatBytes[i]);
            else strcpy(b, "built in");
            FontDraw(s, Apxw.FontSmall, f.right - 4 - FontMeasure(Apxw.FontSmall, b), f.top + 15, b, DIM);
        }
        CHAR sz[24];
        SizeText(sz, sizeof(sz), NeededBytes());
        _snprintf(b, sizeof(b), "Space needed: %s. What you leave out isn't on the Start menu.", sz);
        FontDrawFit(s, Apxw.FontSmall, r.left, FeatRect(c, LastShownFeature()).bottom + 16, b, TEXT, mw);
        break;
    }
    case PG_ICONS: {
        Title(s, r, "Desktop icons");
        _snprintf(b, sizeof(b), "ApexOS 2003 sets up the extras you picked while it finishes installing, so they're ready the first time "
                  "you sign in. Should their icons be on the desktop too? They're always on the Start menu.");
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, b, TEXT);
        for (int i = 0, row = 0; i < FEATURE_COUNT; i++) {
            if (!Features[i].Ultimate || !FeatWanted(i)) continue;
            RECT f = MakeRect(r.left, r.top + 80 + row++ * 30, r.right - r.left, 26);
            int id = Features[i].Product[0] == 'A' ? E_ICON_OFFICE : E_ICON_GAMES;
            Select(s, f, FALSE, w->Hot == id);
            Check(s, f.left + 6, f.top + 6, DeskIcon[i], w->Hot == id, TRUE);
            SIZE_T nl = strlen(Features[i].Name);
            _snprintf(b, sizeof(b), "Put %s%s icons on the desktop", Features[i].Name, nl && Features[i].Name[nl - 1] == 's' ? "'" : "'s");
            FontDraw(s, Apxw.FontUiBold, f.left + 28, f.top + 17, b, INK);
        }
        break;
    }
    case PG_ACCOUNT: {
        Title(s, r, "Choose a user name, a password and a picture");
        FontDraw(s, Apxw.FontUi, r.left, r.top + 12, "User name:", TEXT);
        ShEditPaint(s, UserRect(c), &UserEdit, ShIsActive(w) && Focus == E_USER, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 56, "Password (or leave it blank):", TEXT);
        ShEditPaint(s, PwRect(c), &PwEdit, ShIsActive(w) && Focus == E_PW, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 100, "Confirm password:", TEXT);
        ShEditPaint(s, Pw2Rect(c), &Pw2Edit, ShIsActive(w) && Focus == E_PW2, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 144, "Computer name:", TEXT);
        ShEditPaint(s, PcRect(c), &PcEdit, ShIsActive(w) && Focus == E_PC, CaretOn);
        FontDraw(s, Apxw.FontUi, r.left + 240, r.top + 12, "Your picture:", TEXT);
        for (int i = 0; i < SH_USER_PICTURES; i++) {
            RECT p = PicRect(c, i);
            BOOLEAN sel = Picture == (ULONG)i + 1;
            Select(s, InflateRectR(p, 2), sel, w->Hot == E_PIC + i);
            PAPXIMAGE img = ShUserPicture(i + 1);
            if (img) GdiDrawImageScaled(s, img, InflateRectR(p, -2), 255);
        }
        if (AccountMsg[0]) {
            WarnIcon(s, r.left, r.top + 180, TRUE);
            Wrapped(s, Apxw.FontSmall, r.left + 22, r.top + 192, mw - 22, AccountMsg, RGB(150, 70, 10));
        } else {
            Wrapped(s, Apxw.FontSmall, r.left, r.top + 192, mw,
                    "This account is an administrator. With a password, ApexOS 2003 asks for it when it starts; without one, it signs "
                    "you in by itself.", TEXT);
        }
        break;
    }
    case PG_PERSONALIZE: {
        Title(s, r, "Pick a theme and a desktop background");
        FixThemeSel();
        for (int slot = 0; SlotTheme(slot) >= 0 && slot < 12; slot++) {
            ULONG i = (ULONG)SlotTheme(slot);
            RECT t = ThemeRect(c, slot);
            Select(s, InflateRectR(t, 2), ThemeSel == i, w->Hot == E_THEME + (int)i);
            RECT im = MakeRect(t.left + 2, t.top + 2, TH_W - 4, TH_H - 4);
            PAPXIMAGE th = Thumb(i);
            if (th) GdiDrawImageScaled(s, th, im, 255);
            else GdiGradientRect(s, im, RGB(ShThemes[i].Tint[0], ShThemes[i].Tint[1], ShThemes[i].Tint[2]),
                                 RGB(ShThemes[i].Accent[0], ShThemes[i].Accent[1], ShThemes[i].Accent[2]));
            GdiRoundFrame(s, im, 0, RGB(128, 128, 128));
            FontDrawFit(s, Apxw.FontSmall, t.left + 2, t.bottom - 3, ShThemes[i].Name, INK, TH_W - 2);
        }
        RECT pv = PreviewRect(c);
        PaintPreview(s, pv);
        _snprintf(b, sizeof(b), "%s: %s", ShThemes[ThemeSel].Name, ShThemes[ThemeSel].Description);
        Wrapped(s, Apxw.FontSmall, pv.left - 4, pv.bottom + 34, pv.right - pv.left + 8, b, TEXT);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 180, "Desktop background:", TEXT);
        for (int i = 0; i < 1 + SH_WALL_PICTURES + 4; i++) {
            RECT wr = WallRect(c, i);
            wr.top += 6; wr.bottom += 6;
            int val = i == 0 ? -1 : i <= SH_WALL_PICTURES ? (int)ShWallPictureTheme((ULONG)i - 1) : 100 + i - 1 - SH_WALL_PICTURES;
            Select(s, InflateRectR(wr, 2), WallSel == val, w->Hot == E_WALL + i);
            if (i == 0) {
                GdiFillRect(s, wr, RGB(255, 255, 255));
                FontDraw(s, Apxw.FontSmall, wr.left + 2, wr.top + 12, "Auto", INK);
            } else if (i <= SH_WALL_PICTURES) {
                ULONG t = ShWallPictureTheme((ULONG)i - 1);
                PAPXIMAGE th = Thumb(t);
                if (th) GdiDrawImageScaled(s, th, wr, 255);
                else GdiGradientRect(s, wr, RGB(ShThemes[t].Tint[0], ShThemes[t].Tint[1], ShThemes[t].Tint[2]),
                                     RGB(ShThemes[t].Accent[0], ShThemes[t].Accent[1], ShThemes[t].Accent[2]));
            } else GdiFillRect(s, wr, WallColors[i - 1 - SH_WALL_PICTURES]);
            GdiRoundFrame(s, wr, 0, RGB(128, 128, 128));
        }
        FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 226,
                    WallSel < 0 ? "Auto uses the theme's own picture." : WallSel < 100 ? "A picture from another theme, with this theme's colours."
                    : "A solid colour.", DIM, mw);
        break;
    }
    case PG_SUMMARY: {
        Title(s, r, Upgrade ? "Ready to upgrade ApexOS 2003" : "Ready to install ApexOS 2003");
        LONG y = r.top + 14;
        CHAR v[200], key[32];
        _snprintf(v, sizeof(v), "ApexOS 2003");
        SummaryLine(s, r.left, &y, mw, "Edition", v);
        ShFormatProductKey(KeyRaw, key);
        _snprintf(v, sizeof(v), "XXXXX-XXXXX-XXXXX-XXXXX-%s", key + 24);
        SummaryLine(s, r.left, &y, mw, "Product key", v);
        if (GuiPhase) _snprintf(v, sizeof(v), "Drive C:, where Setup copied the files%s", Upgrade ? " (upgrading the ApexOS 2003 on it)" : "");
        else if (TargetRow.Free) _snprintf(v, sizeof(v), "A new %u MB partition in the unallocated space on disk 0 (formatted %s)",
                                           Mb(TargetRow.Sectors) - (FsChoice != IO_FS_FAT32 ? 100 : 0), FsNames[FsChoice]);
        else _snprintf(v, sizeof(v), "Disk 0 partition %u%s%s (%c:)%s", TargetRow.Part, TargetRow.Label[0] ? ": " : "", TargetRow.Label,
                       TargetRow.Letter ? (CHAR)TargetRow.Letter : '?', Upgrade ? ", upgrading the ApexOS 2003 on it" : "");
        SummaryLine(s, r.left, &y, mw, Upgrade ? "Upgrade" : "Install to", v);
        if (!Upgrade) {
            ULONG n = 0;
            v[0] = 0;
            for (int i = 1; i < FEATURE_COUNT; i++)
                if (FeatWanted(i)) n += _snprintf(v + n, sizeof(v) - n, "%s%s", n ? ", " : "", Features[i].Name);
            SummaryLine(s, r.left, &y, mw, "Components", n ? v : "Only ApexOS 2003 itself");
            if (IconsPage()) {
                n = 0;
                v[0] = 0;
                for (int i = 0; i < FEATURE_COUNT; i++)
                    if (Features[i].Ultimate && FeatWanted(i) && DeskIcon[i]) n += _snprintf(v + n, sizeof(v) - n, "%s%s", n ? ", " : "", Features[i].Name);
                SummaryLine(s, r.left, &y, mw, "Desktop icons", n ? v : "None (they're on the Start menu)");
            }
            SummaryLine(s, r.left, &y, mw, "Then", "Your account, theme and network, when ApexOS 2003 first starts");
        } else {
            SummaryLine(s, r.left, &y, mw, "Kept", "Your accounts, files, settings, programs and components");
        }
        Wrapped(s, Apxw.FontSmall, r.left, y + 10, mw, "Click Install to start. Setup restarts the computer when it's done; it "
                "can't be stopped halfway.", TEXT);
        break;
    }
    case PG_INSTALL: {
        Title(s, r, Upgrade ? "Upgrading ApexOS 2003..." : "Installing ApexOS 2003...");
        FontDrawFit(s, Apxw.FontUi, r.left, r.top + 14, "That's all Setup needs to know. It restarts the computer when it's done.", TEXT, mw);
        static PCSTR const steps[] = { "Preparing the disk", "Copying ApexOS 2003 files", "Installing features",
                                       "Installing the boot manager", "Saving your settings", "Completing installation" };
        static PCSTR const gsteps[] = { "Installing devices", "Installing components", "Saving your settings", "Removing temporary files" };
        int count = GuiPhase ? 4 : 6;
        for (int i = 0; i < count; i++) {
            LONG y = r.top + 42 + i * 21;
            BOOLEAN done = i < Step, cur = i == Step;
            if (done) Tick16(s, r.left, y, RGB(0, 0, 0));
            else if (cur) for (LONG k = 0; k < 5; k++) GdiFillRect(s, MakeRect(r.left + 4 + k, y - 10 + k, 1, 10 - 2 * k), RGB(0, 0, 0));   /* the arrow */
            CHAR line[120];
            if (!GuiPhase && cur && (i == 1 || i == 2)) _snprintf(line, sizeof(line), "%s (%u%%)", steps[i], Permille / 10);
            else strcpy(line, GuiPhase ? gsteps[i] : steps[i]);
            FontDraw(s, cur ? Apxw.FontUiBold : Apxw.FontUi, r.left + 22, y, line, done || cur ? INK : SHADOW);
        }
        ProgressBar(s, MakeRect(r.left, r.top + 176, mw, 18), Permille, 1000);
        FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 214, Current, TEXT, mw);
        break;
    }
    case PG_DONE: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, Upgrade ? "Completing the ApexOS 2003 Upgrade" : "Completing the ApexOS 2003 Setup Wizard", RGB(0, 0, 0));
        ULONGLONG left = DoneAt ? (DoneAt + 10000 > ShTicks() ? (DoneAt + 10000 - ShTicks() + 999) / 1000 : 0) : 10;
        if (GuiPhase)
            _snprintf(b, sizeof(b), "ApexOS 2003 is %s. If there's a disc in the drive, take it out.\n\nYour computer restarts in %u seconds%s.",
                      Upgrade ? "upgraded" : "installed", (ULONG)left, Upgrade ? "" : "; then log on as Administrator with the password you chose");
        else
            _snprintf(b, sizeof(b), "Setup has finished copying ApexOS 2003 to %c:.\n\nYour computer restarts in %u seconds. If the disc is "
                      "still in the drive, don't press a key when it asks: the installed ApexOS 2003 starts after a few seconds.",
                      (CHAR)(TargetLetter ? TargetLetter : 'C'), (ULONG)left);
        y = Wrapped(s, Apxw.FontUi, r.left, y + 20, mw, b, TEXT);
        ProgressBar(s, MakeRect(r.left, y + 14, mw, 16), (ULONG)(10 - MIN(left, 10ull)), 10);
        FontDraw(s, Apxw.FontUi, r.left, r.bottom - 2, "To restart now, click Finish.", TEXT);
        break;
    }
    case PG_FAILED: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, "Setup Could Not Install ApexOS 2003", RGB(0, 0, 0));
        WarnIcon(s, r.left, y + 12, TRUE);
        y = Wrapped(s, Apxw.FontUi, r.left + 22, y + 26, mw - 22, FailText, TEXT);
        Wrapped(s, Apxw.FontUi, r.left, y + 16, mw, GuiPhase ? "Click Close to restart the computer and start Setup from the disc again."
                : "Click Close to go back to the start of Setup.", TEXT);
        break;
    }
    case PG_REPAIR: {
        Title(s, r, "Choose a recovery tool");
        static PCSTR const names[] = { "Startup Repair", "Disk Utility", "Command Prompt", "Restart" };
        static PCSTR const desc[] = {
            "Fix problems that keep ApexOS 2003 from starting: rewrites the boot manager on disk 0.",
            "See, make, delete and format partitions on this computer's disks.",
            "Type commands to look at and copy files (dir, cd, copy, type...).",
            "Leave Setup and start the computer again." };
        static const int ids[] = { E_REP_STARTUP, E_REP_DISK, E_REP_CMD, E_REP_RESTART };
        for (int i = 0; i < 4; i++) {
            RECT o = RepOptRect(c, i);
            ShDrawButton(s, MakeRect(o.left, o.top + 4, 116, 23), names[i], FALSE, w->Pressed == ids[i]);
            Wrapped(s, Apxw.FontUi, o.left + 126, o.top + 16, o.right - o.left - 126, desc[i], TEXT);
        }
        if (RepairText[0]) {
            WarnIcon(s, r.left, r.top + 180, !NT_SUCCESS(OpStatus));
            Wrapped(s, Apxw.FontSmall, r.left + 22, r.top + 192, mw - 22, RepairText, TEXT);
        }
        break;
    }
    case PG_REPAIRING:
        Title(s, r, "Startup Repair is checking your computer...");
        Spinner(s, r.left + 8, r.top + 24, RGB(0, 0, 128));
        FontDrawFit(s, Apxw.FontUi, r.left + 26, r.top + 29, "Looking for ApexOS 2003 and rewriting the boot manager. Please wait...", TEXT, mw - 26);
        break;
    case PG_FB_WELCOME: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, "Welcome to ApexOS 2003", RGB(0, 0, 0));
        _snprintf(b, sizeof(b), "%s is installed. Before you start, this wizard helps you set up your computer:", ShEditionName());
        y = Wrapped(s, Apxw.FontUi, r.left, y + 20, mw, b, TEXT);
        static PCSTR const steps[3][2] = {
            { "Users and Passwords", "A user name, a password and a picture" },
            { "Desktop Appearance", "A theme and a desktop background" },
            { "Network Settings", "The Internet, and where you are" },
        };
        for (int i = 0; i < 3; i++) {
            LONG yy = y + 22 + i * 34;
            CHAR num[4] = { (CHAR)('1' + i), '.', 0 };
            FontDraw(s, Apxw.FontUiBold, r.left + 4, yy, num, INK);
            FontDraw(s, Apxw.FontUiBold, r.left + 22, yy, steps[i][0], INK);
            FontDrawFit(s, Apxw.FontSmall, r.left + 22, yy + 15, steps[i][1], TEXT, mw - 22);
        }
        FontDraw(s, Apxw.FontUi, r.left, r.bottom - 2, "To continue, click Next.", TEXT);
        break;
    }
    case PG_FB_NETWORK: {
        Title(s, r, "Connect to the Internet, and pick your computer's location");
        NET_CONFIG nc;
        NetQueryConfig(&nc);
        RECT st = NetStatusRect(c);
        GdiFillRect(s, st, RGB(255, 255, 255));
        Sunken(s, st);
        if (ShIcons.Network) GdiDrawImageScaled(s, ShIcons.Network, MakeRect(st.left + 8, st.top + 8, 32, 32), 255);
        ULONG dot = !nc.Present || !nc.LinkUp ? RGB(255, 0, 0) : nc.Configured ? RGB(0, 255, 0) : RGB(255, 255, 0);
        ShDrawStatusDot(s, st.left + 48, st.top + 11, dot);
        PCSTR state = NetChecking ? "Looking for a network..." : !nc.Present ? "No network adapter was found"
                    : !nc.LinkUp ? "The network cable is unplugged" : !nc.Configured ? "Connected, but no address yet"
                    : "Connected to the Internet";
        RECT rb = NetRetryRect(c);
        FontDrawFit(s, Apxw.FontUiBold, st.left + 64, st.top + 20, state, INK, rb.left - st.left - 70);
        if (nc.Configured) {
            CHAR ip[16];
            NetFormatAddress(nc.Address, ip);
            _snprintf(b, sizeof(b), "%s, address %s", nc.AdapterName, ip);
        } else if (nc.Present) _snprintf(b, sizeof(b), "%s. In VirtualBox, attach it to NAT.", nc.AdapterName);
        else strcpy(b, "Set up the network later, in Control Panel.");
        FontDrawFit(s, Apxw.FontSmall, st.left + 64, st.top + 37, b, DIM, rb.left - st.left - 70);
        if (nc.Present && !NetChecking) ShDrawButton(s, rb, "Check again", w->Hot == E_NETRETRY, w->Pressed == E_NETRETRY);
        else if (NetChecking) Spinner(s, rb.left + 40, rb.top + 12, RGB(0, 0, 128));
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 72, "Where is this computer?", INK);
        static PCSTR const loc[3][2] = {
            { "Home network", "Other computers and devices at home can see this one" },
            { "Work network", "Like home, for an office: file shares and servers" },
            { "Public network", "A cafe or an airport: this computer keeps to itself" },
        };
        for (int i = 0; i < 3; i++) {
            RECT t = NetLocRect(c, i);
            Radio(s, t.left + 2, t.top + 6, NetLocation == i, TRUE);
            FontDraw(s, Apxw.FontUiBold, t.left + 22, t.top + 17, loc[i][0], INK);
            FontDrawFit(s, Apxw.FontSmall, t.left + 22, t.top + 33, loc[i][1], TEXT, mw - 22);
        }
        break;
    }
    case PG_FB_EXTRAS: {
        Title(s, r, "Finishing installation");
        _snprintf(b, sizeof(b), "Setup is installing the extras that come with %s. This takes a few minutes; your computer may seem to pause.",
                  ShEditionName());
        Wrapped(s, Apxw.FontUi, r.left, r.top + 16, mw, b, TEXT);
        for (int i = 0, row = 0; i < FEATURE_COUNT; i++) {
            if (!ExtraPending[i]) continue;
            LONG y = r.top + 80 + row++ * 28;
            BOOLEAN done = ShProductInstalled(Features[i].Product) || (ExtraNow >= 0 && i < ExtraNow), now = i == ExtraNow && !done;
            if (now) Spinner(s, r.left + 4, y - 5, RGB(0, 0, 128));
            else if (done) Tick16(s, r.left, y, RGB(0, 0, 0));
            _snprintf(b, sizeof(b), now ? "Installing %s..." : "%s", Features[i].Name);
            FontDraw(s, now ? Apxw.FontUiBold : Apxw.FontUi, r.left + 24, y, b, done ? DIM : INK);
        }
        break;
    }
    case PG_FB_THANKS: {
        LONG y = Wrapped(s, Apxw.FontHead, r.left, r.top + 14, mw, "Completing the ApexOS 2003 Setup Wizard", RGB(0, 0, 0));
        _snprintf(b, sizeof(b), "You have successfully set up %s, %s.", ShEditionName(), UserEdit.Text);
        y = Wrapped(s, Apxw.FontUi, r.left, y + 20, mw, b, TEXT);
        y = Wrapped(s, Apxw.FontUi, r.left, y + 12, mw, "Thank you for choosing ApexOS 2003. We hope you enjoy it.", TEXT);
        if (FinishAt) {
            Spinner(s, r.left + 6, r.bottom - 8, 0);
            FontDraw(s, Apxw.FontUi, r.left + 20, r.bottom - 2, "Preparing your desktop. Please wait...", TEXT);
        } else FontDrawFit(s, Apxw.FontUi, r.left, r.bottom - 2, "To start using ApexOS 2003, click Finish.", TEXT, mw);
        break;
    }
    }

    /* an interior page's header: white, a bold title, the subtitle indented under it, the mark on the right */
    if (!ext) {
        PCSTR sub = NULL;
        switch (Page) {
        case PG_KEY: HeadTitle = "Your Product Key"; sub = "Your product key identifies your copy of ApexOS 2003."; break;
        case PG_LICENSE: HeadTitle = "License Agreement"; sub = "Please read the following license agreement."; break;
        case PG_TYPE: HeadTitle = "Installation Type"; sub = "Upgrade an installed ApexOS 2003, or install a new copy."; break;
        case PG_DISK: HeadTitle = DiskUtilityOnly ? "Disk Utility" : "Installation Location";
            sub = DiskUtilityOnly ? "Make, delete and format partitions." : "Choose the partition for ApexOS 2003."; break;
        case PG_FEATURES: HeadTitle = "Select Components"; sub = "Choose the parts of ApexOS 2003 you want to install."; break;
        case PG_ICONS: HeadTitle = "Desktop Icons"; sub = "Choose which extras get icons on the desktop."; break;
        case PG_ACCOUNT: HeadTitle = "Users and Passwords"; sub = "Type a user name, a password and a computer name."; break;
        case PG_PERSONALIZE: HeadTitle = "Desktop Appearance"; sub = "Choose a theme and a picture for your desktop."; break;
        case PG_SUMMARY: HeadTitle = Upgrade ? "Ready to Upgrade" : "Ready to Install"; sub = "Check what Setup is about to do."; break;
        case PG_INSTALL: HeadTitle = GuiPhase ? "Installing Components" : Upgrade ? "Upgrading ApexOS 2003" : "Installing ApexOS 2003";
            sub = "Please wait while Setup completes the installation."; break;
        case PG_REPAIR: HeadTitle = "Recovery Options"; sub = "Choose a tool to repair an installed ApexOS 2003."; break;
        case PG_REPAIRING: HeadTitle = "Startup Repair"; sub = "Setup is checking your computer."; break;
        case PG_FB_NETWORK: HeadTitle = "Network Settings"; sub = "Connect to the Internet and choose where you are."; break;
        case PG_FB_EXTRAS: HeadTitle = "Performing Final Tasks"; sub = "Please wait while Setup installs the extras."; break;
        case PG_REGION: HeadTitle = "Regional Settings"; sub = "Customize ApexOS 2003 for different regions and languages."; break;
        case PG_NAME: HeadTitle = "Personalize Your Software"; sub = "Setup uses this to personalize your ApexOS 2003 software."; break;
        case PG_COMPUTER: HeadTitle = "Computer Name and Administrator Password"; sub = "Type a name and an Administrator password."; break;
        case PG_DATETIME: HeadTitle = "Date and Time Settings"; sub = "Set the correct date and time for your computer."; break;
        case PG_NETWORK: HeadTitle = "Networking Settings"; sub = "Installing networking software."; break;
        case PG_WORKGROUP: HeadTitle = "Workgroup or Computer Domain"; sub = "A domain is a group of computers run by an administrator."; break;
        }
        GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, HEAD_H), RGB(255, 255, 255));
        Etched(s, c.left, c.top + HEAD_H, c.right - c.left);
        if (HeadTitle) FontDraw(s, Apxw.FontUiBold, c.left + 18, c.top + 20, HeadTitle, INK);
        if (sub) FontDrawFit(s, Apxw.FontUi, c.left + 34, c.top + 38, sub, TEXT, c.right - c.left - 100);
        if (SETUP_LOGO) GdiDrawImageScaled(s, SETUP_LOGO, MakeRect(c.right - 50, c.top + 7, 40, 40), 255);
    }

    /* the buttons, under an etched line */
    Etched(s, c.left, c.bottom - FOOT_H, c.right - c.left);
    BOOLEAN backOk = FirstBoot ? Page != PG_FB_WELCOME && Page != PG_FB_EXTRAS && !FinishAt
                   : (Page >= PG_KEY && Page <= PG_SUMMARY) || (Page == PG_DISK && DiskUtilityOnly) || Page == PG_REPAIR || Page >= PG_REGION;
    PCSTR next = NULL;
    BOOLEAN ok = TRUE;
    switch (Page) {
    case PG_WELCOME: case PG_GUIWELCOME: next = "Next >"; break;
    case PG_KEY: next = "Next >"; ok = KeyEdition != ED_NONE || KeyWrongDisc; break;
    case PG_LICENSE: next = "Next >"; ok = Accepted; break;
    case PG_TYPE: next = "Next >"; break;
    case PG_DISK: next = "Next >"; ok = !DiskUtilityOnly && !Busy && !NewOpen && !DiskMsgBad && RowSel >= 0; break;
    case PG_FEATURES: case PG_ICONS: case PG_ACCOUNT: case PG_PERSONALIZE: case PG_FB_NETWORK: case PG_FB_WELCOME: next = "Next >"; break;
    case PG_REGION: case PG_NAME: case PG_COMPUTER: case PG_DATETIME: case PG_NETWORK: case PG_WORKGROUP: next = "Next >"; break;
    case PG_SUMMARY: next = Upgrade ? "Upgrade" : "Install"; break;
    case PG_INSTALL: case PG_REPAIRING: case PG_REPAIR: case PG_FB_EXTRAS: next = "Next >"; ok = FALSE; break;
    case PG_FB_THANKS: next = "Finish"; ok = !FinishAt; break;
    case PG_DONE: next = "Finish"; break;
    case PG_FAILED: next = "Close"; break;
    default: break;
    }
    if (Page != PG_DONE && Page != PG_FAILED && Page != PG_FB_THANKS) {
        if (backOk && !Busy) ShDrawButton(s, BackRect(c), "< Back", FALSE, w->Pressed == E_BACK);
        else ShDrawFlatButton(s, BackRect(c), "< Back", FALSE, FALSE, FALSE);
    }
    if (next) {
        RECT nr = NextRect(c);
        if (ok) {                                       /* the default button: a black frame round it */
            GdiFillRect(s, nr, RGB(0, 0, 0));
            ShDrawButton(s, InflateRectR(nr, -1), next, FALSE, w->Pressed == E_NEXT);
        } else ShDrawFlatButton(s, nr, next, FALSE, FALSE, FALSE);
    }
    if (CancelOk()) ShDrawButton(s, CancelRect(c), "Cancel", FALSE, w->Pressed == E_CANCEL);
    else ShDrawFlatButton(s, CancelRect(c), "Cancel", FALSE, FALSE, FALSE);
}

/* ================================================================ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
#define HIT(rect, id) do { r = (rect); if (PtInRect(&r, x, y)) return (id); } while (0)
    if (CancelOk()) HIT(CancelRect(c), E_CANCEL);
    if (FirstBoot) {
        if (Page == PG_FB_EXTRAS) return 0;                   /* nothing to press while the extras go in */
        if (Page != PG_FB_WELCOME && !FinishAt) HIT(BackRect(c), E_BACK);
        if (!FinishAt) HIT(NextRect(c), E_NEXT);
        if (Page == PG_FB_NETWORK) {
            HIT(NetRetryRect(c), E_NETRETRY);
            for (int i = 0; i < 3; i++) HIT(NetLocRect(c, i), E_NETLOC + i);
            return 0;
        }
        if (Page != PG_ACCOUNT && Page != PG_PERSONALIZE) return 0;
    }
    if ((Page >= PG_KEY && Page <= PG_SUMMARY) || Page == PG_REPAIR || Page >= PG_REGION) HIT(BackRect(c), E_BACK);
    if (Page == PG_DISK && DiskUtilityOnly) HIT(BackRect(c), E_BACK);
    if (Page != PG_INSTALL && Page != PG_REPAIR && Page != PG_REPAIRING && !(Page == PG_DISK && DiskUtilityOnly))
        HIT(NextRect(c), E_NEXT);
    switch (Page) {
    case PG_WELCOME:
        HIT(InstallNowRect(c), E_INSTALLNOW);
        HIT(RepairRect(c), E_REPAIR);
        HIT(TryRect(c), E_TRY);
        break;
    case PG_KEY: HIT(KeyRect(c), E_KEY); break;
    case PG_REGION: HIT(LocaleRect(c), E_LOCALE); break;
    case PG_NAME: HIT(GField(c, 0), E_OWNER); HIT(GField(c, 1), E_ORG); break;
    case PG_COMPUTER: HIT(GField(c, 0), E_PC); HIT(GField(c, 3), E_PW); HIT(GField(c, 4), E_PW2); break;
    case PG_DATETIME: HIT(GField(c, 0), E_DATE); HIT(GField(c, 1), E_TIME); HIT(ZoneRect(c), E_ZONE); break;
    case PG_NETWORK: HIT(GRadio(c, 0), E_NETTYP); HIT(GRadio(c, 1), E_NETCUS); break;
    case PG_WORKGROUP: HIT(WgNameRect(c), E_WGNAME); break;
    case PG_LICENSE: HIT(AcceptRect(c), E_ACCEPT); HIT(LicRect(c), E_LICTEXT); break;
    case PG_TYPE: HIT(TypeRect(c, 0), E_UPGRADE); HIT(TypeRect(c, 1), E_CUSTOM); break;
    case PG_DISK:
        if (Busy) return 0;
        for (int i = RowTop; i < RowCount && i < RowTop + TABLE_ROWS; i++) HIT(RowRect(c, i), E_ROW + i);
        HIT(TableRect(c), E_TABLE);
        for (int i = 0; i < 4; i++) if (!(NewOpen && i == 3)) HIT(DiskBtnRect(c, i), E_REFRESH + i);
        if (NewOpen) { HIT(SizeRect(c), E_SIZE); HIT(ApplyRect(c), E_APPLY); HIT(CancelNewRect(c), E_CANCELNEW); }
        for (int i = 0; i < 3; i++) HIT(FsRect(c, i), E_FS_FAT32 + i);
        break;
    case PG_FEATURES: for (int i = 0; i < FEATURE_COUNT; i++) if (ExtraAllowed(i)) HIT(FeatRect(c, i), E_FEAT + i); break;
    case PG_ICONS: {
        RECT r = ContentRect(c);
        for (int i = 0, row = 0; i < FEATURE_COUNT; i++) {
            if (!Features[i].Ultimate || !FeatWanted(i)) continue;
            HIT(MakeRect(r.left, r.top + 80 + row++ * 30, r.right - r.left, 26), Features[i].Product[0] == 'A' ? E_ICON_OFFICE : E_ICON_GAMES);
        }
        break;
    }
    case PG_ACCOUNT:
        HIT(UserRect(c), E_USER); HIT(PwRect(c), E_PW); HIT(Pw2Rect(c), E_PW2); HIT(PcRect(c), E_PC);
        for (int i = 0; i < SH_USER_PICTURES; i++) HIT(PicRect(c, i), E_PIC + i);
        break;
    case PG_PERSONALIZE:
        for (int slot = 0; SlotTheme(slot) >= 0 && slot < 12; slot++) HIT(ThemeRect(c, slot), E_THEME + SlotTheme(slot));
        for (int i = 0; i < 1 + SH_WALL_PICTURES + 4; i++) { RECT wr = WallRect(c, i); wr.top += 6; wr.bottom += 6; HIT(wr, E_WALL + i); }
        break;
    case PG_REPAIR:
        HIT(RepOptRect(c, 0), E_REP_STARTUP); HIT(RepOptRect(c, 1), E_REP_DISK);
        HIT(RepOptRect(c, 2), E_REP_CMD); HIT(RepOptRect(c, 3), E_REP_RESTART);
        break;
    }
#undef HIT
    return 0;
}

static VOID GoTo(int P)
{
    Page = P;
    NewOpen = FALSE;
    switch (P) {
    case PG_KEY: Focus = E_KEY; break;
    case PG_TYPE: ScanDisks(); TypeChoice = FindInstalled() >= 0 ? 0 : 1; break;
    case PG_DISK: MeasureFeatures(); ScanDisks(); CheckTarget(); break;
    case PG_FEATURES: MeasureFeatures(); break;
    case PG_ACCOUNT: Focus = UserEdit.Len ? E_PW : E_USER; AccountMsg[0] = 0; break;
    case PG_NAME: Focus = E_OWNER; break;
    case PG_COMPUTER: Focus = E_PC; break;
    case PG_DATETIME: Focus = E_DATE; break;
    case PG_WORKGROUP: Focus = E_WGNAME; break;
    case PG_INSTALL:
        DoneAt = 0;
        StartOp(OP_INSTALL, 0);
        break;
    }
    CaretOn = TRUE;
    LastBlink = ShTicks();
    GuiPlaceWizard();
    ShInvalidateWindow(&SetupWindow);
}

static BOOLEAN AccountValid(VOID)
{
    CHAR why[160];
    AccountMsg[0] = 0;
    if (!ShValidAccountName(UserEdit.Text, why, sizeof(why))) { strcpy(AccountMsg, why); Focus = E_USER; return FALSE; }
    if (strcmp(PwEdit.Text, Pw2Edit.Text)) { strcpy(AccountMsg, "The passwords don't match. Type the same password in both boxes."); Focus = E_PW2; return FALSE; }
    if (!PcEdit.Len) { strcpy(AccountMsg, "Type a name for the computer."); Focus = E_PC; return FALSE; }
    return TRUE;
}

/* the components an older install had (setup.ini), for an upgrade */
static VOID LoadOldComponents(WCHAR L)
{
    for (int i = 0; i < FEATURE_COUNT; i++) FeatOn[i] = TRUE;
    WCHAR path[64];
    LetterPath(path, L, L"ApexOS\\setup.ini");
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(path, &data, &size))) return;
    PCHAR p = data, end = p + size;
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        if (p - line > 11 && !_strnicmp(line, "Components=", 11)) {
            CHAR v[200];
            ULONG n = MIN((ULONG)(p - line - 11), 199u);
            memcpy(v, line + 11, n);
            v[n] = 0;
            if (n && v[n - 1] == '\r') v[n - 1] = 0;
            for (int i = 1; i < FEATURE_COUNT; i++) {
                FeatOn[i] = FALSE;
                for (PCSTR q = v; *q;) {
                    PCSTR e = strchr(q, ',');
                    SIZE_T l = e ? (SIZE_T)(e - q) : strlen(q);
                    if (l == strlen(Features[i].Key) && !_strnicmp(q, Features[i].Key, l)) FeatOn[i] = TRUE;
                    if (!e) break;
                    q = e + 1;
                }
            }
        }
        if (p < end) p++;
    }
    ExFreePool(data);
}

static VOID Restart(VOID)
{
    if (Restarting) return;
    Restarting = TRUE;
    DoneAt = 0;
    ShExitWindows(TRUE);
}

static VOID FinishFirstBoot(VOID);
static VOID NetCheckThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NetRenew();
    NetChecking = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl);
static VOID BackToText(int Screen);
static BOOLEAN FromText;
static int OpenAtPage;
static BOOLEAN ActNow;                  /* Next carrying out the chosen option (Click with it set acts, not selects) */
/* the Date and Time page's boxes: "12/7/1999" and "9:30 PM" (or "21:30") */
static BOOLEAN ParseDateTime(PTIME_FIELDS t)
{
    ULONG v[3] = { 0, 0, 0 }, n = 0;
    BOOLEAN dig = FALSE;
    for (PCSTR q = DateEdit.Text;; q++) {
        if (*q >= '0' && *q <= '9') { v[n] = v[n] * 10 + (ULONG)(*q - '0'); dig = TRUE; }
        else { if (dig && n < 3) n++; dig = FALSE; if (!*q || n == 3) break; }
    }
    if (n != 3 || v[0] < 1 || v[0] > 12 || v[1] < 1 || v[1] > 31 || v[2] < 1980 || v[2] > 2099) return FALSE;
    t->Month = (CSHORT)v[0]; t->Day = (CSHORT)v[1]; t->Year = (CSHORT)v[2];
    ULONG h = 0, m = 0, part = 0;
    BOOLEAN pm = FALSE, am = FALSE;
    for (PCSTR q = TimeEdit.Text; *q; q++) {
        if (*q >= '0' && *q <= '9') { if (part == 0) h = h * 10 + (ULONG)(*q - '0'); else m = m * 10 + (ULONG)(*q - '0'); }
        else if (*q == ':' || *q == '.') part = 1;
        else if (*q == 'p' || *q == 'P') pm = TRUE;
        else if (*q == 'a' || *q == 'A') am = TRUE;
    }
    if (pm && h < 12) h += 12;
    if (am && h == 12) h = 0;
    if (h > 23 || m > 59) return FALSE;
    t->Hour = (CSHORT)h; t->Minute = (CSHORT)m; t->Second = 0;
    return TRUE;
}

static VOID Next(VOID)
{
    if (GuiPhase) {
        TIME_FIELDS tf;
        GuiMsg[0] = 0;
        switch (Page) {
        case PG_GUIWELCOME: GoTo(Upgrade ? PG_KEY : PG_REGION); return;
        case PG_REGION: GoTo(PG_KEY); return;        /* ApexOS 2003: your name and the computer's are the OOBE's */
        case PG_NAME:
            if (!OwnerEdit.Len) { strcpy(GuiMsg, "Type your name. (The organization can stay blank.)"); ShDing(); ShInvalidateWindow(&SetupWindow); return; }
            GoTo(PG_KEY); return;
        case PG_COMPUTER: {
            CHAR why[160];
            if (!PcEdit.Len) { strcpy(GuiMsg, "Type a name for this computer."); Focus = E_PC; }
            else if (strcmp(PwEdit.Text, Pw2Edit.Text)) { strcpy(GuiMsg, "The passwords don't match. Type the same password in both boxes."); Focus = E_PW2; }
            else if (!ShValidAccountName("Administrator", why, sizeof(why))) strcpy(GuiMsg, why);
            if (GuiMsg[0]) { ShDing(); ShInvalidateWindow(&SetupWindow); return; }
            GoTo(PG_FEATURES); return;
        }
        case PG_FEATURES: GoTo(IconsPage() ? PG_ICONS : PG_DATETIME); return;
        case PG_ICONS: GoTo(PG_DATETIME); return;
        case PG_DATETIME:
            if (!ParseDateTime(&tf)) { strcpy(GuiMsg, "Setup can't read the date or the time. Type them like 12/31/1999 and 9:30 PM."); ShDing(); ShInvalidateWindow(&SetupWindow); return; }
            GoTo(PG_NETWORK); return;
        case PG_NETWORK: GoTo(PG_WORKGROUP); return;
        case PG_WORKGROUP:
            if (!WgEdit.Len) { strcpy(GuiMsg, "Type the name of a workgroup (WORKGROUP will do)."); ShDing(); ShInvalidateWindow(&SetupWindow); return; }
            GoTo(PG_INSTALL); return;
        default: break;
        }
    }
    if (!FirstBoot && Page == PG_WELCOME) {
        if (WelcomeChoice == 0) { Upgrade = FALSE; GoTo(PG_KEY); }
        else if (WelcomeChoice == 1) { RepairText[0] = 0; GoTo(PG_REPAIR); }
        else { ShCloseWindow(&SetupWindow); ShLeaveSetupMode(); }
        return;
    }
    if (!FirstBoot && Page == PG_TYPE) {
        ActNow = TRUE;
        Click(&SetupWindow, TypeChoice == 0 ? E_UPGRADE : E_CUSTOM, 0, 0, FALSE);
        ActNow = FALSE;
        return;
    }
    if (FirstBoot) {
        switch (Page) {
        case PG_FB_WELCOME: GoTo(PG_ACCOUNT); break;
        case PG_ACCOUNT: if (AccountValid()) GoTo(PG_PERSONALIZE); else { ShDing(); ShInvalidateWindow(&SetupWindow); } break;
        case PG_PERSONALIZE: GoTo(PG_FB_NETWORK); break;
        case PG_FB_NETWORK: GoTo(PG_FB_THANKS); break;
        case PG_FB_THANKS: if (!FinishAt) { FinishAt = ShTicks(); ShInvalidateWindow(&SetupWindow); } break;
        }
        return;
    }
    switch (Page) {
    case PG_KEY:
        if (KeyEdition != ED_NONE && GuiPhase) GoTo(Upgrade ? PG_INSTALL : PG_DATETIME);
        else if (KeyEdition != ED_NONE && FromText) GoTo(Upgrade ? PG_SUMMARY : PG_FEATURES);   /* the licence and the partition: the text screens */
        else if (KeyEdition != ED_NONE) GoTo(PG_LICENSE);
        else if (KeyWrongDisc) {
            CHAR m[300];
            KeyWrongText(m, sizeof(m));
            ShErrorBox(&SetupWindow, "Product Key Incorrect", m);
        } else ShDing();
        break;
    case PG_LICENSE: if (Accepted) GoTo(PG_TYPE); else ShDing(); break;
    case PG_DISK:
        if (Busy || NewOpen || !CheckTarget()) { ShDing(); ShInvalidateWindow(&SetupWindow); break; }
        Target = RowSel;
        TargetRow = Rows[RowSel];
        GoTo(PG_FEATURES);
        break;
    case PG_FEATURES: GoTo(IconsPage() ? PG_ICONS : PG_SUMMARY); break;   /* the account and theme: at First Boot */
    case PG_ICONS: GoTo(PG_SUMMARY); break;
    case PG_PERSONALIZE: GoTo(PG_SUMMARY); break;
    case PG_SUMMARY:
        if (!Upgrade && !TargetRow.Free) {
            /* the disk may have changed meanwhile; check the free space once more */
            ScanDisks();
        }
        GoTo(PG_INSTALL);
        break;
    case PG_DONE: Restart(); break;
    case PG_FAILED: if (GuiPhase) Restart(); else GoTo(PG_WELCOME); break;
    default: break;
    }
}

static VOID Back(VOID)
{
    if (GuiPhase) {
        GuiMsg[0] = 0;
        switch (Page) {
        case PG_REGION: GoTo(PG_GUIWELCOME); break;
        case PG_NAME: GoTo(PG_REGION); break;
        case PG_KEY: GoTo(Upgrade ? PG_GUIWELCOME : PG_REGION); break;
        case PG_COMPUTER: GoTo(PG_KEY); break;
        case PG_FEATURES: GoTo(PG_COMPUTER); break;
        case PG_ICONS: GoTo(PG_FEATURES); break;
        case PG_DATETIME: GoTo(PG_KEY); break;
        case PG_NETWORK: GoTo(PG_DATETIME); break;
        case PG_WORKGROUP: GoTo(PG_NETWORK); break;
        }
        return;
    }
    if (FirstBoot) {
        switch (Page) {
        case PG_ACCOUNT: GoTo(PG_FB_WELCOME); break;
        case PG_PERSONALIZE: GoTo(PG_ACCOUNT); break;
        case PG_FB_NETWORK: GoTo(PG_PERSONALIZE); break;
        case PG_FB_THANKS: if (!FinishAt) GoTo(PG_FB_NETWORK); break;
        }
        return;
    }
    switch (Page) {
    case PG_KEY: if (GuiPhase) GoTo(PG_GUIWELCOME); else if (FromText) BackToText(Upgrade ? 2 : 3); else GoTo(PG_WELCOME); break;
    case PG_REPAIR: RepairText[0] = 0; if (FromText) BackToText(0); else GoTo(PG_WELCOME); break;
    case PG_DISK: if (DiskUtilityOnly) { DiskUtilityOnly = FALSE; GoTo(PG_REPAIR); } else GoTo(PG_TYPE); break;
    case PG_SUMMARY: GoTo(Upgrade ? (FromText || GuiPhase ? PG_KEY : PG_TYPE) : IconsPage() ? PG_ICONS : PG_FEATURES); break;
    case PG_FEATURES: GoTo(FromText || GuiPhase ? PG_KEY : PG_DISK); break;
    default: if (Page > PG_KEY && Page <= PG_SUMMARY) GoTo(Page - 1); break;
    }
}

/* message box answers */
static VOID DeleteAnswer(PVOID Ctx, int Button) { if (Button == 0) StartOp(OP_DELETE, (int)(ULONG_PTR)Ctx); }
static VOID FormatAnswer(PVOID Ctx, int Button) { if (Button == 0) StartOp(OP_FORMAT, (int)(ULONG_PTR)Ctx); }
static VOID LeaveAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) Restart();
    else if (Button == 1) { ShCloseWindow(&SetupWindow); ShLeaveSetupMode(); }
}

static VOID CancelAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0 && FromText) BackToText(0);
    else if (Button == 0) { Upgrade = FALSE; DiskUtilityOnly = FALSE; GoTo(PG_WELCOME); }
}

static VOID ApplyNew(VOID)
{
    if (RowSel < 0 || !Rows[RowSel].Free) return;
    ULONG mb = 0;
    for (PCSTR p = SizeEdit.Text; *p >= '0' && *p <= '9'; p++) mb = mb * 10 + (*p - '0');
    ULONGLONG sectors = (ULONGLONG)mb * 2048, max = Rows[RowSel].Sectors;
    if (sectors > max) sectors = max;
    if (sectors < MIN_PART_SECTORS) { MsgBox("A partition needs to be at least 35 MB, the smallest size Setup makes.", MB_ICON_WARNING); return; }
    OpSectors = sectors;
    NewOpen = FALSE;
    StartOp(OP_CREATE, RowSel);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    static PCSTR const okCancel[] = { "OK", "Cancel" };
    if (id >= E_NETLOC && id <= E_NETLOC3) NetLocation = id - E_NETLOC;
    else if (id == E_NETRETRY && !NetChecking) {
        NetChecking = TRUE;
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, NetCheckThread, NULL, 9, "NetCheck"))) NetChecking = FALSE;
    }
    else if (id == E_NEXT) Next();
    else if (id == E_BACK) Back();
    else if (id == E_CANCEL) ShCloseWindow(w);             /* QueryClose asks what to do */
    else if (id == E_INSTALLNOW || id == E_REPAIR || id == E_TRY) {   /* an option button: Next does it (a double-click too) */
        WelcomeChoice = id - E_INSTALLNOW;
        if (Dbl) Next();
    }
    else if (id == E_KEY) Focus = E_KEY;
    else if (id == E_ACCEPT) Accepted = !Accepted;
    else if ((id == E_UPGRADE || id == E_CUSTOM) && !Dbl && !ActNow) {
        if (id == E_UPGRADE && FindInstalled() < 0) { ShDing(); return; }
        TypeChoice = id - E_UPGRADE;
    }
    else if (id == E_UPGRADE) {
        int i = FindInstalled();
        if (i < 0) { ShDing(); return; }
        Upgrade = TRUE;
        Target = i;
        TargetRow = Rows[i];
        LoadOldComponents(Rows[i].Letter);
        GoTo(PG_SUMMARY);
    } else if (id == E_CUSTOM) { Upgrade = FALSE; DiskUtilityOnly = FALSE; GoTo(PG_DISK); }
    else if (id >= E_ROW && id < E_ROW + MAX_ROWS) {
        RowSel = id - E_ROW;
        NewOpen = FALSE;
        CheckTarget();
        if (Dbl && !DiskUtilityOnly && !DiskMsgBad) Next();
    } else if (id == E_REFRESH) { ScanDisks(); CheckTarget(); }
    else if (id == E_DELETE && RowSel >= 0 && !Rows[RowSel].Free) {
        CHAR t[300];
        _snprintf(t, sizeof(t), "Delete disk %u partition %u?\n\nIf you delete this partition, all the data stored on it will be lost.%s",
                  Rows[RowSel].Disk, Rows[RowSel].Part, Rows[RowSel].HasApex ? " It has ApexOS 2003 installed on it." : "");
        ShMessageBox(w, "Install ApexOS 2003", t, MB_ICON_WARNING, okCancel, 2, 1, 1, DeleteAnswer, (PVOID)(ULONG_PTR)RowSel);
    } else if (id >= E_FS_FAT32 && id <= E_FS_NTFS) {
        FsChoice = (ULONG)(id - E_FS_FAT32);
        CheckTarget();
    } else if (id == E_FORMAT && RowSel >= 0 && !Rows[RowSel].Free) {
        CHAR t[300];
        _snprintf(t, sizeof(t), "Format disk %u partition %u as %s?\n\nIf you format this partition, all the data stored on it will be lost.",
                  Rows[RowSel].Disk, Rows[RowSel].Part, Rows[RowSel].Type == 0xEF ? "FAT32 (System Reserved)" : FsNames[FsChoice]);
        ShMessageBox(w, "Install ApexOS 2003", t, MB_ICON_WARNING, okCancel, 2, 1, 1, FormatAnswer, (PVOID)(ULONG_PTR)RowSel);
    } else if (id == E_NEW && RowSel >= 0 && Rows[RowSel].Free) {
        NewOpen = TRUE;
        CHAR v[16];
        _snprintf(v, sizeof(v), "%u", Mb(Rows[RowSel].Sectors));
        ShEditSet(&SizeEdit, v, TRUE);
        Focus = E_SIZE;
    } else if (id == E_SIZE) { Focus = E_SIZE; ShEditClick(&SizeEdit, SizeRect(c), x); }
    else if (id == E_APPLY) ApplyNew();
    else if (id == E_CANCELNEW) NewOpen = FALSE;
    else if (id >= E_FEAT && id < E_FEAT + FEATURE_COUNT) {
        int i = id - E_FEAT;
        if (!Features[i].Required && !NotInEdition(i)) FeatOn[i] = !FeatOn[i];
    } else if (id == E_ICON_OFFICE || id == E_ICON_GAMES) {
        int i = FeatureIndex(id == E_ICON_OFFICE ? "Office" : "ApexGames");
        if (i >= 0) DeskIcon[i] = !DeskIcon[i];
    } else if (id == E_USER) { Focus = id; ShEditClick(&UserEdit, UserRect(c), x); }
    else if (id == E_PW) { Focus = id; ShEditClick(&PwEdit, Page == PG_COMPUTER ? GField(c, 3) : PwRect(c), x); }
    else if (id == E_PW2) { Focus = id; ShEditClick(&Pw2Edit, Page == PG_COMPUTER ? GField(c, 4) : Pw2Rect(c), x); }
    else if (id == E_PC) { Focus = id; ShEditClick(&PcEdit, Page == PG_COMPUTER ? GField(c, 0) : PcRect(c), x); }
    else if (id == E_OWNER) { Focus = id; ShEditClick(&OwnerEdit, GField(c, 0), x); }
    else if (id == E_ORG) { Focus = id; ShEditClick(&OrgEdit, GField(c, 1), x); }
    else if (id == E_DATE) { Focus = id; ShEditClick(&DateEdit, GField(c, 0), x); }
    else if (id == E_TIME) { Focus = id; ShEditClick(&TimeEdit, GField(c, 1), x); }
    else if (id == E_WGNAME) { Focus = id; ShEditClick(&WgEdit, WgNameRect(c), x); }
    else if (id == E_NETTYP || id == E_NETCUS) NetCustom = id == E_NETCUS;
    else if (id == E_LOCALE) {
        static SH_MENU_ITEM m[ARRAYSIZE(Locales)];
        for (ULONG i = 0; i < ARRAYSIZE(Locales); i++) m[i] = (SH_MENU_ITEM){ Locales[i], CMD_LOCALE + (int)i, FALSE, LocaleSel == (int)i, .Radio = TRUE };
        RECT r = LocaleRect(c);
        ShShowPopupMenu(w, m, ARRAYSIZE(Locales), r.left, r.bottom + 1);
    } else if (id == E_ZONE) {
        static SH_MENU_ITEM m[80];
        int n = MIN(DtZoneCount(), 80);
        for (int i = 0; i < n; i++) m[i] = (SH_MENU_ITEM){ DtZoneName(i), CMD_ZONE + i, FALSE, ZoneSel == i, .Radio = TRUE };
        RECT r = ZoneRect(c);
        ShShowPopupMenu(w, m, (ULONG)n, r.left, r.bottom + 1);
    }
    else if (id >= E_PIC && id < E_PIC + SH_USER_PICTURES) Picture = (ULONG)(id - E_PIC) + 1;
    else if (id >= E_THEME && id < E_THEME + SH_THEME_COUNT) ThemeSel = (ULONG)(id - E_THEME);
    else if (id >= E_WALL && id < E_WALL + 1 + SH_WALL_PICTURES + 4) {
        int i = id - E_WALL;
        WallSel = i == 0 ? -1 : i <= SH_WALL_PICTURES ? (int)ShWallPictureTheme((ULONG)i - 1) : 100 + i - 1 - SH_WALL_PICTURES;
    }
    else if (id == E_REP_STARTUP) { RepairText[0] = 0; Page = PG_REPAIRING; StartOp(OP_REPAIR, 0); }
    else if (id == E_REP_DISK) { DiskUtilityOnly = TRUE; GoTo(PG_DISK); }
    else if (id == E_REP_CMD) ShOpenWindow(&CmdWindow);
    else if (id == E_REP_RESTART) Restart();
    CaretOn = TRUE;
    LastBlink = ShTicks();
    ShInvalidate(ShClientRect(w));
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    if (Page == PG_LICENSE) {
        RECT lr = LicRect(ShClientRect(w));
        LONG view = lr.bottom - lr.top - 8;
        LicScroll -= Delta > 0 ? 40 : -40;
        LicScroll = MAX(0, MIN(LicScroll, MAX(0, LicHeight - view)));
    } else if (Page == PG_DISK) {
        RowTop += Delta > 0 ? -1 : 1;
        RowTop = MAX(0, MIN(RowTop, MAX(0, RowCount - TABLE_ROWS)));
    }
    ShInvalidate(ShClientRect(w));
}

static VOID SuggestPcName(VOID)
{
    if (PcTouched) return;
    CHAR n[32];
    ULONG k = 0;
    for (PCSTR p = UserEdit.Text; *p && k < 12; p++) {
        CHAR ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) n[k++] = ch;
    }
    n[k] = 0;
    strcat(n, k ? "-PC" : "APEXOS-PC");
    ShEditSet(&PcEdit, n, FALSE);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (Page == PG_INSTALL || Page == PG_REPAIRING || Page == PG_FB_EXTRAS || Busy) return;
    if (k->Code == 0x1C && !(Page == PG_DISK && NewOpen)) {
        Next();
        return;
    }
    /* the keyboard way round the choices, like Windows Setup's underlined letters */
    if (Page == PG_TYPE && (k->Ch == 'u' || k->Ch == 'U')) { Click(w, E_UPGRADE, 0, 0, TRUE); return; }
    if (Page == PG_TYPE && (k->Ch == 'c' || k->Ch == 'C')) { Click(w, E_CUSTOM, 0, 0, TRUE); return; }
    /* the welcome page's access keys (I, R, T) choose and go, as Alt+letter, Next did */
    if (Page == PG_WELCOME && !FirstBoot && (k->Ch == 'i' || k->Ch == 'I')) { Click(w, E_INSTALLNOW, 0, 0, TRUE); return; }
    if (Page == PG_WELCOME && !FirstBoot && (k->Ch == 't' || k->Ch == 'T')) { Click(w, E_TRY, 0, 0, TRUE); return; }
    if (Page == PG_WELCOME && !FirstBoot && (k->Ch == 'r' || k->Ch == 'R')) { Click(w, E_REPAIR, 0, 0, TRUE); return; }
    if (Page == PG_WELCOME && !FirstBoot && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        WelcomeChoice = (WelcomeChoice + (k->Code == 0x50 ? 1 : 2)) % 3;
        ShInvalidate(ShClientRect(w));
        return;
    }
    if (Page == PG_TYPE && k->E0 && (k->Code == 0x48 || k->Code == 0x50) && FindInstalled() >= 0) {
        TypeChoice = k->Code == 0x50 ? 1 : 0;
        ShInvalidate(ShClientRect(w));
        return;
    }
    if (k->Code == 0x01 && !k->E0 && Page == PG_DISK && NewOpen) { NewOpen = FALSE; ShInvalidate(ShClientRect(w)); return; }
    switch (Page) {
    case PG_KEY: {
        ULONG n = (ULONG)strlen(KeyRaw);
        if (k->Ch == '\b') { if (n) KeyRaw[n - 1] = 0; }
        else if (k->Ctrl && k->Code == 0x2F) {               /* Ctrl+V */
            ULONG len;
            PCSTR t = ShGetClipboardText(&len);
            for (ULONG i = 0; t && i < len && strlen(KeyRaw) < 25; i++) {
                CHAR ch = t[i];
                if (ch >= 'a' && ch <= 'z') ch -= 32;
                if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) { SIZE_T m = strlen(KeyRaw); KeyRaw[m] = ch; KeyRaw[m + 1] = 0; }
            }
        } else if (k->Ch && n < 25) {
            CHAR ch = k->Ch;
            if (ch >= 'a' && ch <= 'z') ch -= 32;
            if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) { KeyRaw[n] = ch; KeyRaw[n + 1] = 0; }
            else if (ch != '-' && ch != ' ') ShDing();
        } else if (k->Ch && k->Ch != '-' && k->Ch != ' ') ShDing();
        KeyFoundArch = ARCH_X86;
        KeyEdition = strlen(KeyRaw) == 25 ? ShCheckProductKeyEx(KeyRaw, &KeyFoundArch) : ED_NONE;
        KeyFoundEdition = KeyEdition;
        /* each edition's disc takes only its own keys, for its own architecture */
        if (ShDiscEdition != ED_NONE)
            KeyWrongDisc = KeyEdition != ED_NONE && (KeyEdition != ShDiscEdition || KeyFoundArch != ShDiscArch);
        else
            KeyWrongDisc = KeyEdition != ED_NONE && (KeyFoundArch == ARCH_LEGACY ? ShDiscArch != ARCH_X86 || (KeyEdition == ED_SERVER) != ShServerDisc : KeyFoundArch != ShDiscArch);
        if (KeyWrongDisc) KeyEdition = ED_NONE;
        if (KeyEdition == ED_SERVER) for (int i = 1; i <= 4; i++) FeatOn[i] = FALSE;
        if (KeyEdition == ED_EMBEDDED) for (int i = 1; i <= 7; i++) FeatOn[i] = FALSE;
        if (KeyEdition == ED_STUDENT || KeyEdition == ED_EDUCATOR) for (int i = 1; i <= 7; i++) if (i != 2) FeatOn[i] = FALSE;
        break;
    }
    case PG_LICENSE:
        if (k->Ch == ' ') Accepted = !Accepted;
        else if (k->E0 && (k->Code == 0x50 || k->Code == 0x51)) Wheel(w, -120);
        else if (k->E0 && (k->Code == 0x48 || k->Code == 0x49)) Wheel(w, 120);
        break;
    case PG_DISK:
        if (NewOpen) {
            if (k->Code == 0x1C) { ApplyNew(); break; }
            if (k->Ch && k->Ch != '\b' && (k->Ch < '0' || k->Ch > '9')) { ShDing(); return; }
            if (SizeEdit.Len >= 7 && k->Ch >= '0' && !SizeEdit.AllSelected) { ShDing(); return; }
            ShEditKey(&SizeEdit, k);
        } else if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && RowCount) {
            RowSel = RowSel < 0 ? 0 : MAX(0, MIN(RowCount - 1, RowSel + (k->Code == 0x50 ? 1 : -1)));
            if (RowSel < RowTop) RowTop = RowSel;
            if (RowSel >= RowTop + TABLE_ROWS) RowTop = RowSel - TABLE_ROWS + 1;
            CheckTarget();
        }
        break;
    case PG_FEATURES:
        break;
    case PG_ACCOUNT: {
        static const int order[] = { E_USER, E_PW, E_PW2, E_PC };
        if (k->Code == 0x0F && !k->E0) {
            int i = 0;
            while (i < 4 && order[i] != Focus) i++;
            Focus = order[(i + (k->Shift ? 3 : 1)) % 4];
            break;
        }
        PSH_EDIT e = Focus == E_USER ? &UserEdit : Focus == E_PW ? &PwEdit : Focus == E_PW2 ? &Pw2Edit : &PcEdit;
        if (Focus == E_PC && k->Ch && !((k->Ch >= 'a' && k->Ch <= 'z') || (k->Ch >= 'A' && k->Ch <= 'Z') ||
                                         (k->Ch >= '0' && k->Ch <= '9') || k->Ch == '-' || k->Ch == '\b')) { ShDing(); return; }
        if (e->Len >= (Focus == E_USER ? 20u : Focus == E_PC ? 15u : 31u) && k->Ch >= 32 && !e->AllSelected) { ShDing(); return; }
        if (Focus == E_PC && k->Ch >= 'a' && k->Ch <= 'z') { KEY_EVENT up = *k; up.Ch -= 32; ShEditKey(e, &up); }
        else ShEditKey(e, k);
        if (Focus == E_PC && k->Ch) PcTouched = TRUE;
        if (Focus == E_USER) SuggestPcName();
        AccountMsg[0] = 0;
        break;
    }
    case PG_NAME: case PG_COMPUTER: case PG_DATETIME: case PG_WORKGROUP: {
        static const int names[] = { E_OWNER, E_ORG }, comp[] = { E_PC, E_PW, E_PW2 }, dt[] = { E_DATE, E_TIME };
        const int *order = Page == PG_NAME ? names : Page == PG_COMPUTER ? comp : dt;
        int cnt = Page == PG_NAME ? 2 : Page == PG_COMPUTER ? 3 : Page == PG_DATETIME ? 2 : 1;
        if (Page == PG_WORKGROUP) Focus = E_WGNAME;
        if (k->Code == 0x0F && !k->E0 && cnt > 1) {
            int i = 0;
            while (i < cnt && order[i] != Focus) i++;
            Focus = order[(i + (k->Shift ? cnt - 1 : 1)) % cnt];
            break;
        }
        PSH_EDIT e = Focus == E_OWNER ? &OwnerEdit : Focus == E_ORG ? &OrgEdit : Focus == E_PC ? &PcEdit : Focus == E_PW ? &PwEdit :
                     Focus == E_PW2 ? &Pw2Edit : Focus == E_DATE ? &DateEdit : Focus == E_TIME ? &TimeEdit : &WgEdit;
        ULONG lim = Focus == E_PC ? 15 : Focus == E_WGNAME ? 15 : Focus == E_DATE || Focus == E_TIME ? 10 : 40;
        if ((Focus == E_PC || Focus == E_WGNAME) && k->Ch && !((k->Ch >= 'a' && k->Ch <= 'z') || (k->Ch >= 'A' && k->Ch <= 'Z') ||
                                         (k->Ch >= '0' && k->Ch <= '9') || k->Ch == '-' || k->Ch == '\b')) { ShDing(); return; }
        if (e->Len >= lim && k->Ch >= 32 && !e->AllSelected) { ShDing(); return; }
        if ((Focus == E_PC || Focus == E_WGNAME) && k->Ch >= 'a' && k->Ch <= 'z') { KEY_EVENT up = *k; up.Ch -= 32; ShEditKey(e, &up); }
        else ShEditKey(e, k);
        if (Focus == E_PC && k->Ch) PcTouched = TRUE;
        if (Focus == E_OWNER && !PcTouched) {          /* the computer name follows the owner's name, as Windows 2000 suggested it */
            CHAR n[20];
            ULONG m = 0;
            for (PCSTR q = OwnerEdit.Text; *q && m < 8; q++) {
                CHAR ch = *q >= 'a' && *q <= 'z' ? (CHAR)(*q - 32) : *q;
                if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) n[m++] = ch;
            }
            n[m] = 0;
            strcat(n, m ? "-APEX2003" : "APEX2003-PC");
            ShEditSet(&PcEdit, n, FALSE);
        }
        GuiMsg[0] = 0;
        break;
    }
    case PG_NETWORK:
        if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) NetCustom = k->Code == 0x50;
        break;
    case PG_PERSONALIZE:
        if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D)) {
            ULONG t = ThemeSel;
            do t = (t + (k->Code == 0x4D ? 1 : SH_THEME_COUNT - 1)) % SH_THEME_COUNT; while (!ShThemeAllowedFor(SetupEdition(), t) && t != ThemeSel);
            ThemeSel = t;
        }
        break;
    }
    CaretOn = TRUE;
    LastBlink = ShTicks();
    ShInvalidate(ShClientRect(w));
}

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (FirstBoot && Page == PG_FB_EXTRAS) {
        if (now - LastPoll >= 60) { LastPoll = now; Frame++; ShInvalidate(ShClientRect(w)); }
        /* the extra's Setup has put it in Programs and Features (or given up after 10 minutes) */
        if (ExtraNow >= 0 && now - ExtraSince > 1500 && (ShProductInstalled(Features[ExtraNow].Product) || now - ExtraSince > 600000)) {
            ShBringToFront(&SetupWindow);
            NextExtra();
        }
        return;
    }
    if (FirstBoot && (Page == PG_FB_THANKS || (Page == PG_FB_NETWORK && (NetChecking || now - LastPoll > 1000)))) {
        if (now - LastPoll >= 60) { LastPoll = now; Frame++; ShInvalidate(ShClientRect(w)); }
        if (FinishAt && now >= FinishAt + 1500) { FinishAt = 0; FinishFirstBoot(); }
        return;
    }
    if (OpDone) {
        OpDone = FALSE;
        int op = Op;
        Op = OP_NONE;
        if (op == OP_INSTALL) {
            if (NT_SUCCESS(OpStatus)) { Page = PG_DONE; DoneAt = now; }
            else Page = PG_FAILED;
        } else if (op == OP_REPAIR) {
            Page = PG_REPAIR;
        } else {
            if (!NT_SUCCESS(OpStatus)) {
                CHAR t[200];
                _snprintf(t, sizeof(t), op == OP_FORMAT ? "The partition could not be formatted (status %08X)."
                          : op == OP_DELETE ? "The partition could not be deleted (status %08X)."
                          : "The partition could not be created (status %08X).", OpStatus);
                MsgBox(t, MB_ICON_ERROR);
            }
            ScanDisks();
            CheckTarget();
        }
        ShInvalidateWindow(w);
    }
    if (GuiPhase) {                                 /* the screen behind: the progress, the time left, the billboards */
        static ULONGLONG LastBack;
        if (now - LastBack >= (Page == PG_INSTALL || Page == PG_DONE ? 500u : 2000u)) {
            LastBack = now;
            ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
        }
        GuiPlaceWizard();
        if (Page == PG_DONE && DoneAt && now >= DoneAt + 3000) { DoneAt = 0; Restart(); }
    }
    if (Busy || Page == PG_DONE) {
        if (now - LastPoll >= 120) {                 /* animate the progress */
            LastPoll = now;
            if (!w->Minimized) ShInvalidate(ShClientRect(w));
        }
        if (Page == PG_DONE && DoneAt && now >= DoneAt + 10000) Restart();
        return;
    }
    if ((Page == PG_KEY || Page == PG_ACCOUNT || Page == PG_NAME || Page == PG_COMPUTER || Page == PG_DATETIME || Page == PG_WORKGROUP ||
         (Page == PG_DISK && NewOpen)) && now - LastBlink >= ShCaretBlink) {
        LastBlink = now;
        CaretOn = !CaretOn;
        if (!w->Minimized && ShIsActive(w)) ShInvalidate(ShClientRect(w));
    }
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    if (FirstBoot || GuiPhase) {                         /* there's nothing to go back to yet */
        if (Restarting) return TRUE;
        if (GuiPhase && Page == PG_DONE) { Restart(); return FALSE; }
        ShDing();
        return FALSE;
    }
    if (Busy || Page == PG_INSTALL) { ShDing(); return FALSE; }        /* can't stop halfway */
    if (Restarting) return TRUE;
    if (Page == PG_DONE) { Restart(); return FALSE; }
    if (ShSetupMode) {
        /* in the Setup environment there's nothing behind Setup: back to the start, like Windows */
        if (Page == PG_WELCOME) {
            static PCSTR const yn[] = { "Restart", "Try ApexOS 2003", "Cancel" };
            ShMessageBox(w, "Install ApexOS 2003", "Leave Setup?\n\nRestart the computer, or go on to the ApexOS 2003 desktop and try it "
                         "without installing.", MB_ICON_QUESTION, yn, 3, 2, 2, LeaveAnswer, NULL);
            return FALSE;
        }
        static PCSTR const yn[] = { "Yes", "No" };
        ShMessageBox(w, "Install ApexOS 2003", "Are you sure you want to cancel the ApexOS 2003 installation?", MB_ICON_QUESTION, yn, 2, 1, 1,
                     CancelAnswer, NULL);
        return FALSE;
    }
    return TRUE;
}

static VOID WindowOpened(PSHWINDOW w)
{
    w->Dialog = ShSetupMode;                   /* no minimize button: there's no taskbar to come back from */
    if (FirstBoot || GuiPhase) return;
    if (OpenAtPage >= 0) { int p = OpenAtPage; OpenAtPage = -1; GoTo(p); return; }    /* from the text screens */
    if (!Busy && Page != PG_DONE && Page != PG_INSTALL) { Page = PG_WELCOME; DiskUtilityOnly = FALSE; Upgrade = FALSE; }
}

/* ---------------------------------------------------------------- First Boot */
VOID SetupBeginFirstBoot(VOID)
{
    FirstBoot = TRUE;
    KeyEdition = ShEffectiveEdition();
    SetupWindow.Title = "ApexOS 2003 Setup";
    LONG ww = SetupWindow.Rect.right - SetupWindow.Rect.left, wh = SetupWindow.Rect.bottom - SetupWindow.Rect.top;
    SetupWindow.Rect = MakeRect((Apxw.Width - ww) / 2, MAX(0, 91 + (Apxw.Height - 121 - wh) / 2), ww, wh);     /* centred below the Setup band */
    ShEditSet(&PcEdit, ShComputerName[0] ? ShComputerName : "APEXOS-PC", FALSE);
    ThemeSel = SH_DEFAULT_THEME;
    WallSel = -1;
    GoTo(PG_FB_WELCOME);
    ShOpenWindow(&SetupWindow);
    ShBringToFront(&SetupWindow);
}

/* Apex99: after the text screens' restart, from the hard disk: the Setup Wizard finishes the installation */
VOID SetupBeginGuiPhase(VOID)
{
    GuiPhase = TRUE;
    FromText = FALSE;
    Accepted = TRUE;                            /* the licence was agreed to in the text screens */
    TargetLetter = L'C';
    Upgrade = FALSE;
    PCHAR d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(GUISETUP_INI, (PVOID *)&d, &n))) {
        for (ULONG k = 0; k + 9 < n; k++) if (!_strnicmp(d + k, "Upgrade=1", 9)) Upgrade = TRUE;
        ExFreePool(d);
    }
    if (Upgrade) LoadOldComponents(L'C');
    else for (int i = 0; i < FEATURE_COUNT; i++) FeatOn[i] = TRUE;
    /* the Windows 2000 pages' starting values */
    ShEditSet(&OwnerEdit, "", FALSE);
    ShEditSet(&OrgEdit, "", FALSE);
    ShEditSet(&PcEdit, "APEX2003-PC", FALSE);
    ShEditSet(&PwEdit, "", FALSE);
    ShEditSet(&Pw2Edit, "", FALSE);
    PwEdit.Password = Pw2Edit.Password = TRUE;
    ShEditSet(&WgEdit, "WORKGROUP", FALSE);
    PcTouched = FALSE;
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    CHAR dt[24];
    _snprintf(dt, sizeof(dt), "%u/%u/%u", tf.Month, tf.Day, tf.Year);
    ShEditSet(&DateEdit, dt, FALSE);
    _snprintf(dt, sizeof(dt), "%u:%02u %s", tf.Hour % 12 ? tf.Hour % 12 : 12, tf.Minute, tf.Hour < 12 ? "AM" : "PM");
    ShEditSet(&TimeEdit, dt, FALSE);
    ZoneSel = DtCurrentZone();
    LocaleSel = 0;
    NetCustom = FALSE;
    /* the sizes, from what's on drive C: now */
    for (int i = 0; i < FEATURE_COUNT; i++) {
        FeatBytes[i] = 0;
        for (int k = 0; k < 3 && Features[i].Paths[k]; k++) {
            WCHAR p[260];
            Join(p, L"\\SystemRoot", Features[i].Paths[k]);
            FeatBytes[i] += MeasureTree(p, 0);
        }
    }
    FeatMeasured = TRUE;
    SetupWindow.Title = "ApexOS 2003 Setup";
    LONG ww = SetupWindow.Rect.right - SetupWindow.Rect.left, wh = SetupWindow.Rect.bottom - SetupWindow.Rect.top;
    RECT bb = GuiBoardRect(Apxw.Width, Apxw.Height);        /* over the billboard */
    SetupWindow.Rect = MakeRect(MAX(bb.left, (bb.left + bb.right - ww) / 2), MAX(0, (bb.top + bb.bottom - wh) / 2), ww, wh);
    ShSetupBackdrop = GuiBackdrop;
    GoTo(PG_GUIWELCOME);
    ShOpenWindow(&SetupWindow);
    ShBringToFront(&SetupWindow);
}

/* setup.ini without FirstBoot=, with the names and the network location */
static NTSTATUS RewriteSetupIni(VOID)
{
    PVOID old = NULL;
    ULONG size = 0, n = 0;
    CHAR text[1400];
    static PCSTR const where[3] = { "Home", "Work", "Public" };
    if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", &old, &size))) {
        PCHAR p = old, end = p + size;
        while (p < end && n < sizeof(text) - 300) {
            PCHAR line = p;
            while (p < end && *p != '\n') p++;
            ULONG ln = (ULONG)(p - line);
            if (p < end) p++;
            if (!_strnicmp(line, "FirstBoot=", 10) || !_strnicmp(line, "UserName=", 9) || !_strnicmp(line, "ComputerName=", 13) ||
                !_strnicmp(line, "NetworkLocation=", 16) || !_strnicmp(line, "RegisteredOwner=", 16)) continue;
            ln = MIN(ln, (ULONG)sizeof(text) - 300 - n);
            memcpy(text + n, line, ln);
            n += ln;
            if (!ln || text[n - 1] != '\r') text[n++] = '\r';
            text[n++] = '\n';
        }
        ExFreePool(old);
    } else n = (ULONG)_snprintf(text, sizeof(text), "; ApexOS 2003 Setup\r\n[Setup]\r\n");
    n += (ULONG)_snprintf(text + n, sizeof(text) - n, "UserName=%s\r\nRegisteredOwner=%s\r\nComputerName=%s\r\nNetworkLocation=%s\r\n",
                          UserEdit.Text, UserEdit.Text, PcEdit.Text, where[NetLocation]);
    return IoWriteWholeFile(L"C:\\ApexOS\\setup.ini", text, n);
}

/* ---------------------------------------------------------------- ApexOS 2003's OOBE (oobe.c)
 * The OOBE asks its questions on its own screen; Setup saves the answers, the same way First Boot did. */

/* the Apex97 user whose documents Setup brought across (MIGRATE.INI), for the OOBE's name box */
BOOLEAN SetupMigratedUser(PCHAR Name, ULONG Size)
{
    PCHAR d; ULONG n;
    Name[0] = 0;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\MIGRATE\\MIGRATE.INI", (PVOID *)&d, &n))) return FALSE;
    for (ULONG i = 0; i + 5 < n; i++) if (!_strnicmp(d + i, "User=", 5)) {
        ULONG m = 0;
        for (ULONG j = i + 5; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < Size; j++) Name[m++] = d[j];
        Name[m] = 0;
        break;
    }
    ExFreePool(d);
    return TRUE;
}

/* the first account (an administrator, with the first picture), the computer's name, and Apex97's documents in
   the new account's Documents folder */
NTSTATUS SetupCreateFirstAccount(PCSTR Name, PCSTR Password, PCSTR Computer)
{
    ShEditSet(&UserEdit, Name, FALSE);
    ShEditSet(&PwEdit, Password, FALSE);
    ShEditSet(&PcEdit, Computer, FALSE);
    Picture = 1;
    ThemeSel = SH_DEFAULT_THEME;
    WallSel = -1;
    NetLocation = 0;
    NTSTATUS st = SaveAccountFiles(L'C');
    if (NT_SUCCESS(st)) st = RewriteSetupIni();
    if (!NT_SUCCESS(st)) return st;
    CHAR folder[40];
    FolderName(Name, folder, sizeof(folder));
    WCHAR wf[40], docs[200], path[400];
    RtlAnsiToUnicode(wf, ARRAYSIZE(wf), folder);
    _snwprintf(docs, ARRAYSIZE(docs), L"C:\\Users\\%s\\Documents", wf);
    MkDir(docs);
    MigCount = 0; MigBytes = 0;
    MigRead(L"C:\\ApexOS\\MIGRATE\\MYDOCS", L"", 0);
    for (ULONG i = 0; i < MigCount; i++) {
        _snwprintf(path, ARRAYSIZE(path), L"%s\\%s", docs, MigFiles[i].Rel);
        if (MigFiles[i].Dir) MkDir(path);
        else { IoWriteWholeFile(path, MigFiles[i].Data, MigFiles[i].Size); ExFreePool(MigFiles[i].Data); }
    }
    if (MigCount) DbgPrint("Setup: %u of Apex97's documents moved to %S\n", MigCount, docs);
    MigCount = 0;
    ZwDeleteFile(L"C:\\ApexOS\\MIGRATE\\MIGRATE.INI");
    DbgPrint("Setup: the OOBE made the account \"%s\" on %s\n", Name, Computer);
    return STATUS_SUCCESS;
}

/* ---------------------------------------------------------------- Ultimate's extras at First Boot (Milestone 38)
 * ApexOS Ultimate's Apex Office and Apex Games are set up by Setup itself, as the last part of
 * First Boot, before the desktop: each one's Setup runs by itself ("/auto", or "/auto-desktop"
 * when the icons were wanted), and First Boot waits for it. Setup wrote which ones were picked
 * (Components=) and which get desktop icons (ExtrasDesktop=) in setup.ini. */

static BOOLEAN IniHas(PCSTR Text, PCSTR Key, PCSTR Item)
{
    PCSTR l = strstr(Text, Key);
    if (!l) return FALSE;
    l += strlen(Key);
    SIZE_T n = strlen(Item);
    while (*l && *l != '\r' && *l != '\n') {
        PCSTR e = l;
        while (*e && *e != ',' && *e != '\r' && *e != '\n') e++;
        if ((SIZE_T)(e - l) == n && !_strnicmp(l, Item, n)) return TRUE;
        l = *e == ',' ? e + 1 : e;
    }
    return FALSE;
}

static BOOLEAN FindExtras(VOID)
{
    BOOLEAN any = FALSE;
    if (!ShEditionHas(FEAT_OFFICE_BUILTIN)) return FALSE;      /* Ultimate and Business */
    PCHAR d = NULL;
    ULONG n = 0;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", (PVOID *)&d, &n))) return FALSE;
    CHAR t[1400];
    n = MIN(n, (ULONG)sizeof(t) - 1);
    memcpy(t, d, n);
    t[n] = 0;
    ExFreePool(d);
    BOOLEAN listed = strstr(t, "ExtrasDesktop=") != NULL;     /* an older Setup: both, no icons */
    for (int i = 0; i < FEATURE_COUNT; i++) {
        ExtraPending[i] = ExtraDesk[i] = FALSE;
        if (!Features[i].Ultimate || ShProductInstalled(Features[i].Product)) continue;
        if (!ShEditionHas(FEAT_ULTIMATE) && _stricmp(Features[i].Key, "Office")) continue;   /* Business: Apex Office only */
        WCHAR p[260];
        HANDLE h;
        Join(p, L"\\SystemRoot", Features[i].Setup);
        if (!NT_SUCCESS(ZwOpenFile(&h, p, 0))) continue;
        ZwClose(h);
        if (listed && !IniHas(t, "Components=", Features[i].Key)) continue;
        ExtraPending[i] = TRUE;
        ExtraDesk[i] = listed && IniHas(t, "ExtrasDesktop=", Features[i].Key);
        any = TRUE;
    }
    return any;
}

static VOID CompleteFirstBoot(VOID);
static VOID NextExtra(VOID)
{
    for (int i = ExtraNow + 1; i < FEATURE_COUNT; i++) {
        if (!ExtraPending[i]) continue;
        WCHAR p[260];
        Join(p, L"\\SystemRoot", Features[i].Setup);
        ExtraNow = i;
        ExtraSince = ShTicks();
        DbgPrint("Setup: First Boot: setting up %s%s\n", Features[i].Name, ExtraDesk[i] ? " (desktop icons)" : "");
        ShRunProgramFile(p, ExtraDesk[i] ? L"/auto-desktop" : L"/auto", FALSE);
        ShInvalidateWindow(&SetupWindow);
        return;
    }
    ExtraNow = -1;
    CompleteFirstBoot();
}

static VOID FinishFirstBoot(VOID)
{
    NTSTATUS st = SaveAccountFiles(L'C');
    if (NT_SUCCESS(st)) st = RewriteSetupIni();
    if (!NT_SUCCESS(st)) {
        CHAR t[200];
        _snprintf(t, sizeof(t), "Your choices could not be saved on drive C: (status %08X).", st);
        MsgBox(t, MB_ICON_ERROR);
        ShInvalidateWindow(&SetupWindow);
        return;
    }
    DbgPrint("Setup: First Boot finished for \"%s\" (%s network)\n", UserEdit.Text, NetLocation == 0 ? "home" : NetLocation == 1 ? "work" : "public");
    if (FindExtras()) {                        /* Ultimate: the extras, as the new account, before the desktop */
        ShFirstBootSelectUser(UserEdit.Text);
        Page = PG_FB_EXTRAS;
        ExtraNow = -1;
        NextExtra();
        return;
    }
    CompleteFirstBoot();
}

static VOID CompleteFirstBoot(VOID)
{
    FirstBoot = FALSE;
    Restarting = TRUE;                          /* let the window close */
    ShCloseWindow(&SetupWindow);
    Restarting = FALSE;
    ShFirstBootDone(PwEdit.Len > 0);
}

/* ================================================================ text-mode Setup
 *
 * Booted from the disc, Apex99 Setup starts the way Windows 2000's did: a blue, full-screen text
 * screen (80 columns by 25 rows, stretched to fill the screen) that welcomes you, shows the licence,
 * offers to upgrade an Apex99 it finds, and lets you pick, make, delete and format the partition.
 * The keys are listed in the silver status bar along the bottom. Then the graphical wizard takes over
 * for the product key, the components and the copying.
 */
enum { TM_WELCOME, TM_LICENSE, TM_UPGRADE, TM_PART, TM_CREATE, TM_DELETE, TM_FORMAT, TM_FMTCONFIRM, TM_WORKING, TM_QUIT,
       TM_COPY, TM_REBOOT, TM_COPYFAIL,      /* Apex99: copying the files, then the restart into the wizard */
       TM_UPCOPY, TM_UPINIT };               /* ApexOS 2003: an upgrade from the running ApexOS, after its restart */
static ULONGLONG TmRebootAt;
static ULONG UpPermille;                 /* ApexOS 2003: finishing an upgrade (the text screen, then the Setup screen) */
static CHAR UpCurrent[96];
static VOID UpTextTick(VOID);
static SHWINDOW TextWindow;
static int Tm, TmBeforeQuit, TmLicTop, TmFmt, TmFirstLine;
static BOOLEAN FromText;                 /* the wizard was opened from the text screens (Back and Cancel go back to them) */
static int OpenAtPage = -1;             /* the wizard's page when it opens */
static CHAR TmSize[8], TmMsg[240];
static UCHAR TmOpDisk; static ULONG TmOpPart; static ULONGLONG TmOpStart;
static PSURFACE TmSurf;
static LONG TmCw, TmCh;

#define TM_BG    RGB(0, 0, 128)
#define TM_TEXT  RGB(192, 192, 192)
#define TM_HI    RGB(255, 255, 255)

static VOID TmPut(LONG Col, LONG Row, PCSTR Text, ULONG Color)
{
    PAPXFONT f = Apxw.FontMono;
    LONG base = Row * TmCh + (TmCh - f->LineHeight) / 2 + f->Ascent;
    for (LONG i = 0; Text[i] && Col + i < 80; i++) {          /* one character to a cell, as a text screen does */
        CHAR one[2] = { Text[i], 0 };
        FontDraw(TmSurf, f, (Col + i) * TmCw, base, one, Color);
    }
}

static VOID TmBar(LONG Col, LONG Row, LONG Len, ULONG Color) { GdiFillRect(TmSurf, MakeRect(Col * TmCw, Row * TmCh, Len * TmCw, TmCh), Color); }

/* Text, wrapped to Width columns from (Col, Row); the row after it */
static LONG TmWrap(LONG Col, LONG Row, LONG Width, PCSTR Text, ULONG Color)
{
    CHAR line[96];
    PCSTR p = Text;
    while (*p) {
        if (*p == '\n') { Row++; p++; continue; }
        LONG n = 0, cut = -1;
        while (p[n] && p[n] != '\n' && n < Width) { if (p[n] == ' ') cut = n; n++; }
        if (p[n] && p[n] != '\n' && cut > 0) n = cut;
        memcpy(line, p, n); line[n] = 0;
        TmPut(Col, Row++, line, Color);
        p += n;
        while (*p == ' ') p++;
    }
    return Row;
}

/* a bullet point: a small square, then the text */
static LONG TmBullet(LONG Col, LONG Row, PCSTR Text, ULONG Color)
{
    GdiFillRect(TmSurf, MakeRect(Col * TmCw + TmCw / 2 - 2, Row * TmCh + TmCh / 2 - 2, 4, 4), Color);
    return TmWrap(Col + 3, Row, 74 - Col, Text, Color);
}

static VOID TmBox(LONG Col, LONG Row, LONG W, LONG H)
{
    LONG x0 = Col * TmCw + TmCw / 2, y0 = Row * TmCh + TmCh / 2, x1 = (Col + W - 1) * TmCw + TmCw / 2, y1 = (Row + H - 1) * TmCh + TmCh / 2;
    GdiFillRect(TmSurf, MakeRect(x0, y0, x1 - x0 + 1, 1), TM_TEXT);
    GdiFillRect(TmSurf, MakeRect(x0, y1, x1 - x0 + 1, 1), TM_TEXT);
    GdiFillRect(TmSurf, MakeRect(x0, y0, 1, y1 - y0 + 1), TM_TEXT);
    GdiFillRect(TmSurf, MakeRect(x1, y0, 1, y1 - y0 + 1), TM_TEXT);
}

static ULONG DiskMb(UCHAR Disk)
{
    ULONGLONG n = 0;
    for (int i = 0; i < RowCount; i++) if (Rows[i].Disk == Disk) n += Rows[i].Sectors;
    return Mb(n);
}

/* how a partition reads in the list: "C:  Partition 1 [FAT32] LABEL" */
static VOID TmPartName(const DROW *d, PCHAR b, ULONG Size)
{
    if (d->Free) { _snprintf(b, Size, "Unpartitioned space"); return; }
    _snprintf(b, Size, "%c%s Partition %u [%s]%s%s", d->Letter ? (CHAR)d->Letter : ' ', d->Letter ? ":" : " ", d->Part,
              d->Type == 0xEF ? "Reserved" : !d->Formatted ? "Unformatted" : d->Fs[0] ? d->Fs : "FAT", d->Label[0] ? " " : "", d->Label);
}

static VOID TmPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    PAPXFONT f = Apxw.FontMono;
    if (!TmSurf) {
        TmCw = MAX(1, FontMeasure(f, "M"));
        TmCh = MAX(16, f->LineHeight + 2);
        TmSurf = GdiCreateSurface(80 * TmCw, 25 * TmCh);
        if (!TmSurf) return;
    }
    GdiSetClip(TmSurf, NULL);
    GdiFillRect(TmSurf, MakeRect(0, 0, TmSurf->Width, TmSurf->Height), TM_BG);
    TmPut(1, 1, "ApexOS 2003 Setup", TM_HI);
    GdiFillRect(TmSurf, MakeRect(TmCw, 2 * TmCh + 1, 12 * TmCw, 1), TM_HI);      /* the double rule under the title */
    GdiFillRect(TmSurf, MakeRect(TmCw, 2 * TmCh + 4, 12 * TmCw, 1), TM_HI);
    CHAR b[300], nm[80];
    PCSTR status = "";
    LONG y;
    DROW *d = RowSel >= 0 && RowSel < RowCount ? &Rows[RowSel] : NULL;
    switch (Tm) {
    case TM_WELCOME:
        TmPut(3, 4, "Welcome to Setup.", TM_HI);
        y = TmWrap(3, 6, 74, "This portion of the Setup program prepares ApexOS 2003 to run on your computer.", TM_TEXT) + 2;
        y = TmBullet(5, y, "To set up ApexOS 2003 now, press ENTER.", TM_TEXT) + 1;
        y = TmBullet(5, y, "To repair an ApexOS 2003 installation, press R.", TM_TEXT) + 1;
        y = TmBullet(5, y, "To try ApexOS 2003 from this disc without installing it, press T.", TM_TEXT) + 1;
        TmBullet(5, y, "To quit Setup without installing ApexOS 2003, press F3.", TM_TEXT);
        status = "ENTER=Continue  R=Repair  T=Try ApexOS 2003  F3=Quit";
        break;
    case TM_LICENSE: {
        TmPut(3, 4, "ApexOS 2003 Licensing Agreement", TM_HI);
        /* the whole text, wrapped, then the screenful from TmLicTop (the last sentence is the wizard's) */
        static CHAR lines[80][76];
        int n = 0;
        PCSTR p = LicText, end = strstr(LicText, "By checking");
        while (p < end && n < 80) {
            if (*p == '\n') { lines[n++][0] = 0; p++; continue; }
            LONG k = 0, cut = -1;
            while (p + k < end && p[k] != '\n' && k < 74) { if (p[k] == ' ') cut = k; k++; }
            if (p + k < end && p[k] != '\n' && cut > 0) k = cut;
            memcpy(lines[n], p, k); lines[n][k] = 0; n++;
            p += k;
            while (*p == ' ') p++;
            if (*p == '\n') p++;
        }
        TmLicTop = MAX(0, MIN(TmLicTop, n - 16));
        for (int i = 0; i < 16 && TmLicTop + i < n; i++) TmPut(3, 6 + i, lines[TmLicTop + i], TM_TEXT);
        status = TmLicTop + 16 < n ? (TmLicTop ? "F8=I agree  ESC=I do not agree  PAGE DOWN=Next Page  PAGE UP=Previous Page"
                                               : "F8=I agree  ESC=I do not agree  PAGE DOWN=Next Page")
                                   : "F8=I agree  ESC=I do not agree  PAGE UP=Previous Page";
        break;
    }
    case TM_UPGRADE: {
        int i = FindInstalled();
        if (i >= 0) TmPartName(&Rows[i], nm, sizeof(nm)); else strcpy(nm, "?");
        BOOLEAN a97 = i >= 0 && Rows[i].HasApex97;
        PCSTR what = a97 ? "Apex97" : i >= 0 && Rows[i].Product[0] ? Rows[i].Product : "ApexOS";
        _snprintf(b, sizeof(b), "Setup found %s on this computer:", what);
        y = TmWrap(3, 4, 74, b, TM_TEXT) + 1;
        _snprintf(b, sizeof(b), "%s on %u MB Disk 0", nm, DiskMb(0));
        TmPut(7, y, b, TM_HI);
        y += 2;
        if (a97) {
            y = TmBullet(5, y, "To upgrade Apex97 to ApexOS 2003, press U. Setup keeps your documents (C:\\MYDOCS) and your "
                         "user name; the drive is then formatted with FAT32, so programs installed in Apex97 are not kept.", TM_TEXT) + 1;
        } else {
            _snprintf(b, sizeof(b), "To upgrade %s to ApexOS 2003, keeping your files, settings and programs, press U.", what);
            y = TmBullet(5, y, b, TM_TEXT) + 1;
        }
        TmBullet(5, y, "To install a fresh copy of ApexOS 2003 instead, press ESC.", TM_TEXT);
        status = "U=Upgrade  ESC=Install a fresh copy  F3=Quit";
        break;
    }
    case TM_PART: {
        y = TmWrap(3, 4, 74, "The following list shows the existing partitions and unpartitioned space on this computer.", TM_TEXT) + 1;
        y = TmWrap(3, y, 74, "Use the UP and DOWN ARROW keys to select an item in the list.", TM_TEXT) + 1;
        y = TmBullet(5, y, "To set up ApexOS 2003 on the selected item, press ENTER.", TM_TEXT);
        y = TmBullet(5, y, "To create a partition in the unpartitioned space, press C.", TM_TEXT);
        y = TmBullet(5, y, "To delete the selected partition, press D.", TM_TEXT) + 1;
        LONG top = y, rows = 21 - top;                       /* the list's box, to the row above the message */
        TmBox(3, top, 74, rows + 1);
        /* the lines: a heading for each disk, its partitions under it */
        int lineOf[MAX_ROWS], line = 0, sel = 0;
        for (UCHAR dk = 0; dk < 4; dk++) {
            BOOLEAN any = FALSE;
            for (int i = 0; i < RowCount; i++) {
                if (Rows[i].Disk != dk) continue;
                if (!any) { line++; any = TRUE; }
                lineOf[i] = line++;
                if (i == RowSel) sel = lineOf[i];
            }
            if (any) line++;
        }
        LONG vis = rows - 1;
        if (sel < TmFirstLine) TmFirstLine = sel;
        if (sel >= TmFirstLine + vis) TmFirstLine = sel - vis + 1;
        line = 0;
        for (UCHAR dk = 0; dk < 4; dk++) {
            BOOLEAN any = FALSE;
            for (int i = 0; i < RowCount; i++) {
                if (Rows[i].Disk != dk) continue;
                if (!any) {
                    LONG r = top + 1 + line - TmFirstLine;
                    _snprintf(b, sizeof(b), "%u MB Disk %u", DiskMb(dk), dk);
                    if (r > top && r < top + rows) TmPut(5, r, b, TM_TEXT);
                    line++; any = TRUE;
                }
                LONG r = top + 1 + lineOf[i] - TmFirstLine;
                if (r <= top || r >= top + rows) continue;
                const DROW *q = &Rows[i];
                TmPartName(q, nm, sizeof(nm));
                CHAR sz[40];
                if (q->Free) _snprintf(sz, sizeof(sz), "%8u MB", Mb(q->Sectors));
                else if (q->Formatted) _snprintf(sz, sizeof(sz), "%8u MB (%7u MB free)", Mb(q->Sectors), (ULONG)(q->FreeBytes / (1024 * 1024)));
                else _snprintf(sz, sizeof(sz), "%8u MB", Mb(q->Sectors));
                _snprintf(b, sizeof(b), "    %-36.36s %s", nm, sz);
                if (i == RowSel) { TmBar(5, r, 70, TM_TEXT); TmPut(5, r, b, TM_BG); }
                else TmPut(5, r, b, TM_TEXT);
                line = lineOf[i] + 1;
            }
            if (any) line++;
        }
        if (!RowCount) TmPut(7, top + 2, DiskCount ? "No partitions or unpartitioned space were found." : "Setup did not find any hard disks on this computer.", TM_TEXT);
        if (TmMsg[0]) TmWrap(3, 22, 74, TmMsg, TM_HI);
        status = d && d->Free ? "ENTER=Install  C=Create Partition  F3=Quit" : d ? "ENTER=Install  D=Delete Partition  F3=Quit" : "F3=Quit";
        break;
    }
    case TM_CREATE: {
        ULONG max = d ? Mb(d->Sectors) : 0;
        _snprintf(b, sizeof(b), "You asked Setup to create a new partition on %u MB Disk %u.", d ? DiskMb(d->Disk) : 0, d ? d->Disk : 0);
        y = TmWrap(3, 4, 74, b, TM_TEXT) + 1;
        y = TmBullet(5, y, "To create the new partition, enter a size below and press ENTER.", TM_TEXT) + 1;
        y = TmBullet(5, y, "To go back to the previous screen without creating the partition, press ESC.", TM_TEXT) + 1;
        _snprintf(b, sizeof(b), "The minimum size for the new partition is 35 megabytes (MB). The maximum size for the new partition is %u megabytes (MB).", max);
        y = TmWrap(3, y, 74, b, TM_TEXT) + 1;
        TmPut(3, y, "Create partition of size (in MB):", TM_TEXT);
        TmBar(38, y, 8, TM_TEXT);
        _snprintf(b, sizeof(b), "%s_", TmSize);
        TmPut(39, y, b, TM_BG);
        if (TmMsg[0]) TmWrap(3, y + 2, 74, TmMsg, TM_HI);
        status = "ENTER=Create  ESC=Cancel";
        break;
    }
    case TM_DELETE:
        if (d) TmPartName(d, nm, sizeof(nm)); else nm[0] = 0;
        y = TmWrap(3, 4, 74, "You asked Setup to delete the partition", TM_TEXT) + 1;
        _snprintf(b, sizeof(b), "%s  %u MB on %u MB Disk %u", nm, d ? Mb(d->Sectors) : 0, d ? DiskMb(d->Disk) : 0, d ? d->Disk : 0);
        TmPut(7, y, b, TM_HI);
        y += 2;
        y = TmBullet(5, y, "To delete this partition, press L. CAUTION: All data on this partition will be lost.", TM_TEXT) + 1;
        TmBullet(5, y, "To return to the previous screen without deleting the partition, press ESC.", TM_TEXT);
        if (d && d->HasApex) TmWrap(3, 18, 74, "This partition has ApexOS 2003 installed on it.", TM_HI);
        status = "L=Delete  ESC=Cancel";
        break;
    case TM_FORMAT: case TM_FMTCONFIRM: {
        if (d) TmPartName(d, nm, sizeof(nm)); else nm[0] = 0;
        if (Tm == TM_FMTCONFIRM) {
            y = TmWrap(3, 4, 74, "WARNING: Formatting this partition will delete all files on it.", TM_HI) + 1;
            _snprintf(b, sizeof(b), "%s  %u MB on %u MB Disk %u", nm, d ? Mb(d->Sectors) : 0, d ? DiskMb(d->Disk) : 0, d ? d->Disk : 0);
            TmPut(7, y, b, TM_HI);
            y += 2;
            y = TmBullet(5, y, "To format the partition, press F.", TM_TEXT) + 1;
            TmBullet(5, y, "To select a different partition, press ESC.", TM_TEXT);
            status = "F=Format  ESC=Cancel";
            break;
        }
        if (d && d->Free) _snprintf(b, sizeof(b), "Setup will make a new partition in the unpartitioned space on %u MB Disk %u and install ApexOS 2003 on it.", DiskMb(d->Disk), d->Disk);
        else _snprintf(b, sizeof(b), "Setup will install ApexOS 2003 on partition\n\n    %s  %u MB on %u MB Disk %u.", nm, d ? Mb(d->Sectors) : 0, d ? DiskMb(d->Disk) : 0, d ? d->Disk : 0);
        y = TmWrap(3, 4, 74, b, TM_TEXT) + 1;
        y = TmWrap(3, y, 74, "Use the UP and DOWN ARROW keys to select the file system you want, and then press ENTER.", TM_TEXT) + 1;
        if (!(d && d->Free)) y = TmWrap(3, y, 74, "If you want to select a different partition for ApexOS 2003, press ESC.", TM_TEXT) + 1;
        int n = d && !d->Free && d->Formatted ? 4 : 3;
        TmBox(3, y, 74, n + 2);
        for (int i = 0; i < n; i++) {
            if (i < 3) _snprintf(b, sizeof(b), "%s the partition using the %s file system", d && d->Free ? "Make" : "Format", FsNames[i]);
            else strcpy(b, "Leave the current file system intact (no changes)");
            if (i == 0) strcat(b, " (Recommended)");
            if (i == TmFmt) { TmBar(5, y + 1 + i, 70, TM_TEXT); TmPut(6, y + 1 + i, b, TM_BG); }
            else TmPut(6, y + 1 + i, b, TM_TEXT);
        }
        if (TmMsg[0]) TmWrap(3, y + n + 3, 74, TmMsg, TM_HI);
        status = d && d->Free ? "ENTER=Continue  ESC=Cancel  F3=Quit" : "ENTER=Continue  ESC=Cancel";
        break;
    }
    case TM_WORKING:
        TmWrap(3, 6, 74, Op == OP_FORMAT ? "Please wait while Setup formats the partition..." : Op == OP_DELETE ? "Please wait while Setup deletes the partition..."
               : "Please wait while Setup creates and formats the partition...", TM_TEXT);
        status = "Please wait...";
        break;
    case TM_COPY: {
        TmBar(10, 6, 60, TM_TEXT);
        for (int k = 7; k < 9; k++) TmBar(10, k, 60, TM_TEXT);
        TmWrap(12, 7, 56, "Please wait while Setup copies files to the ApexOS 2003 installation folders. This might take several minutes.", TM_BG);
        TmBox(14, 11, 52, 7);
        TmPut(30, 12, "Setup is copying files...", TM_TEXT);
        _snprintf(b, sizeof(b), "%u%%", Permille / 10);
        TmPut(40 - (LONG)strlen(b) / 2, 14, b, TM_TEXT);
        TmBar(16, 15, 48, TM_BG);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 15 * TmCh + 2, 48 * TmCw, 1), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 16 * TmCh - 3, 48 * TmCw, 1), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 15 * TmCh + 2, 1, TmCh - 4), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(64 * TmCw - 1, 15 * TmCh + 2, 1, TmCh - 4), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw + 2, 15 * TmCh + 4, (48 * TmCw - 4) * (LONG)MIN(Permille, 1000u) / 1000, TmCh - 8), RGB(255, 255, 0));
        _snprintf(b, sizeof(b), "Copying: %.60s", Current);
        status = b;
        break;
    }
    case TM_REBOOT: {
        ULONG left = (ULONG)(TmRebootAt + 15000 > ShTicks() ? (TmRebootAt + 15000 - ShTicks() + 999) / 1000 : 0);
        TmBar(6, 5, 68, TM_TEXT);
        for (int k = 6; k < 18; k++) TmBar(6, k, 68, TM_TEXT);
        TmPut(8, 6, "This portion of Setup has completed successfully.", TM_BG);
        y = TmWrap(8, 8, 64, "If there is a floppy disk in drive A:, remove it. Leave the ApexOS 2003 disc in its drive: "
                   "when the computer asks you to press a key to start from it, don't press anything.", TM_BG) + 1;
        TmPut(8, y, "To restart your computer, press ENTER.", TM_BG);
        TmPut(8, y + 1, "When your computer restarts, Setup will continue.", TM_BG);
        _snprintf(b, sizeof(b), "Your computer will restart in %u seconds...", left);
        TmPut(8, 15, b, TM_BG);
        TmBar(8, 16, 64, TM_BG);
        GdiFillRect(TmSurf, MakeRect(8 * TmCw + 2, 16 * TmCh + 3, (64 * TmCw - 4) * (LONG)(15 - MIN(left, 15u)) / 15, TmCh - 6), RGB(255, 0, 0));
        status = "ENTER=Restart Computer";
        break;
    }
    case TM_UPCOPY: case TM_UPINIT: {               /* the upgrade, after the first restart (UPFINISH.INI) */
        TmBar(10, 6, 60, TM_TEXT);
        for (int k = 7; k < 9; k++) TmBar(10, k, 60, TM_TEXT);
        TmWrap(12, 7, 56, Tm == TM_UPCOPY ? "Please wait while Setup copies files to the ApexOS 2003 installation folders. This might take several minutes to complete."
                                          : "Please wait while Setup initializes your ApexOS 2003 configuration.", TM_BG);
        if (Tm == TM_UPINIT) { status = ""; break; }
        TmBox(14, 11, 52, 7);
        TmPut(30, 12, "Setup is copying files...", TM_TEXT);
        _snprintf(b, sizeof(b), "%u%%", UpPermille / 10);
        TmPut(40 - (LONG)strlen(b) / 2, 14, b, TM_TEXT);
        TmBar(16, 15, 48, TM_BG);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 15 * TmCh + 2, 48 * TmCw, 1), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 16 * TmCh - 3, 48 * TmCw, 1), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw, 15 * TmCh + 2, 1, TmCh - 4), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(64 * TmCw - 1, 15 * TmCh + 2, 1, TmCh - 4), TM_TEXT);
        GdiFillRect(TmSurf, MakeRect(16 * TmCw + 2, 15 * TmCh + 4, (48 * TmCw - 4) * (LONG)MIN(UpPermille, 1000u) / 1000, TmCh - 8), RGB(255, 255, 0));
        _snprintf(b, sizeof(b), "Copying: %.60s", UpCurrent);
        status = b;
        break;
    }
    case TM_COPYFAIL:
        TmBar(6, 6, 68, TM_TEXT);
        for (int k = 7; k < 15; k++) TmBar(6, k, 68, TM_TEXT);
        TmPut(8, 7, "Setup could not copy ApexOS 2003 to your computer.", TM_BG);
        y = TmWrap(8, 9, 64, FailText, TM_BG) + 1;
        TmWrap(8, y, 64, "ApexOS 2003 is not installed. To restart the computer and run Setup again, press ENTER.", TM_BG);
        status = "ENTER=Restart Computer  F3=Quit";
        break;
    case TM_QUIT:
        TmBar(10, 7, 60, TM_TEXT);
        TmBar(10, 8, 60, TM_TEXT); TmBar(10, 9, 60, TM_TEXT); TmBar(10, 10, 60, TM_TEXT); TmBar(10, 11, 60, TM_TEXT);
        TmBar(10, 12, 60, TM_TEXT); TmBar(10, 13, 60, TM_TEXT); TmBar(10, 14, 60, TM_TEXT); TmBar(10, 15, 60, TM_TEXT);
        TmPut(12, 8, "ApexOS 2003 is not completely set up on your computer.", TM_BG);
        TmWrap(12, 10, 56, "If you quit Setup now, you will need to run Setup again to set up ApexOS 2003.", TM_BG);
        TmPut(14, 13, "To continue Setup, press ENTER.", TM_BG);
        TmPut(14, 14, "To quit Setup, press F3.", TM_BG);
        status = "F3=Quit  ENTER=Continue";
        break;
    }
    TmBar(0, 24, 80, TM_TEXT);
    TmPut(2, 24, status, RGB(0, 0, 0));
    GdiStretchSurface(s, c, TmSurf, MakeRect(0, 0, TmSurf->Width, TmSurf->Height), 0);
}

static VOID OpenWizardAt(int P);
static VOID TmGo(int T) { Tm = T; TmMsg[0] = 0; ShInvalidateWindow(&TextWindow); }

/* the row a partition operation was about, found again after the disks are read once more */
static VOID TmReselect(VOID)
{
    for (int i = 0; i < RowCount; i++)
        if (Rows[i].Disk == TmOpDisk && ((!Rows[i].Free && Rows[i].Part == TmOpPart) || (TmOpPart == 0 && Rows[i].Start >= TmOpStart && !Rows[i].Free))) { RowSel = i; return; }
}

/* the copying: every file from the disc to the partition, then the restart into the Setup Wizard */
static VOID TmStartCopy(VOID)
{
    StartOp(OP_TEXTCOPY, Target);
    Tm = TM_COPY;
    TmMsg[0] = 0;
    ShInvalidateWindow(&TextWindow);
}

/* the chosen partition is ready: copy the files to it */
static VOID TmToWizard(VOID)
{
    if (!CheckTarget()) { strcpy(TmMsg, DiskMsg); Tm = TM_PART; ShInvalidateWindow(&TextWindow); return; }
    Target = RowSel;
    TargetRow = Rows[RowSel];
    Upgrade = FALSE;
    TmStartCopy();
}

static VOID TmKey(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (Busy || Tm == TM_WORKING || Tm == TM_COPY) return;
    BOOLEAN enter = k->Code == 0x1C, esc = k->Code == 0x01 && !k->E0, f3 = k->Code == 0x3D, f8 = k->Code == 0x42;
    BOOLEAN up = k->E0 && k->Code == 0x48, down = k->E0 && k->Code == 0x50, pgup = k->E0 && k->Code == 0x49, pgdn = k->E0 && k->Code == 0x51;
    CHAR ch = k->Ch >= 'a' && k->Ch <= 'z' ? (CHAR)(k->Ch - 32) : k->Ch;
    if (Tm == TM_REBOOT) { if (enter) Restart(); return; }
    if (Tm == TM_COPYFAIL) { if (f3 || enter) Restart(); return; }
    if (f3 && Tm != TM_QUIT && Tm != TM_CREATE) { TmBeforeQuit = Tm; Tm = TM_QUIT; ShInvalidateWindow(&TextWindow); return; }
    switch (Tm) {
    case TM_QUIT:
        if (f3) Restart();
        else if (enter) { Tm = TmBeforeQuit; ShInvalidateWindow(&TextWindow); }
        return;
    case TM_WELCOME:
        if (enter) { TmLicTop = 0; TmGo(TM_LICENSE); }
        else if (ch == 'R') { RepairText[0] = 0; OpenWizardAt(PG_REPAIR); }
        else if (ch == 'T') { ShCloseWindow(&TextWindow); ShSetPointerHidden(FALSE); ShLeaveSetupMode(); }
        return;
    case TM_LICENSE:
        if (f8) { Accepted = TRUE; ScanDisks(); MeasureFeatures(); TmGo(FindInstalled() >= 0 ? TM_UPGRADE : TM_PART); CheckTarget(); }
        else if (esc) { TmBeforeQuit = TM_LICENSE; TmGo(TM_QUIT); }
        else if (pgdn || down) { TmLicTop += pgdn ? 16 : 1; ShInvalidateWindow(&TextWindow); }
        else if (pgup || up) { TmLicTop = MAX(0, TmLicTop - (pgup ? 16 : 1)); ShInvalidateWindow(&TextWindow); }
        return;
    case TM_UPGRADE:
        if (ch == 'U') {
            int i = FindInstalled();
            if (i < 0) { TmGo(TM_PART); return; }
            if (Rows[i].HasApex97) {                    /* Apex97: keep the documents, then format FAT32 and install */
                Mig97 = TRUE;
                Upgrade = FALSE;
                Mig97Gather(Rows[i].Letter);
                RowSel = i;
                FsChoice = IO_FS_FAT32;
                TmOpDisk = Rows[i].Disk; TmOpPart = Rows[i].Part; TmOpStart = 0;
                StartOp(OP_FORMAT, i);
                TmGo(TM_WORKING);
                return;
            }
            Upgrade = TRUE;
            Target = i;
            TargetRow = Rows[i];
            TmStartCopy();
        } else if (esc) TmGo(TM_PART);
        return;
    case TM_PART: {
        DROW *d = RowSel >= 0 && RowSel < RowCount ? &Rows[RowSel] : NULL;
        if ((up || down) && RowCount) {
            RowSel = RowSel < 0 ? 0 : MAX(0, MIN(RowCount - 1, RowSel + (down ? 1 : -1)));
            TmMsg[0] = 0;
            ShInvalidateWindow(&TextWindow);
        } else if (enter && d) {
            if (d->Disk != 0 || d->Type == 0xEF) { CheckTarget(); strcpy(TmMsg, DiskMsg); ShInvalidateWindow(&TextWindow); return; }
            TmFmt = d->Free || !d->Formatted ? 0 : 3;            /* a new partition: FAT32; one already formatted: as it is */
            TmGo(TM_FORMAT);
        } else if (ch == 'C' && d) {
            if (!d->Free) { strcpy(TmMsg, "Select unpartitioned space to create a partition in."); ShInvalidateWindow(&TextWindow); return; }
            _snprintf(TmSize, sizeof(TmSize), "%u", Mb(d->Sectors));
            TmGo(TM_CREATE);
        } else if (ch == 'D' && d) {
            if (d->Free) { strcpy(TmMsg, "Select a partition to delete."); ShInvalidateWindow(&TextWindow); return; }
            TmGo(TM_DELETE);
        }
        return;
    }
    case TM_CREATE: {
        SIZE_T n = strlen(TmSize);
        if (esc) TmGo(TM_PART);
        else if (k->Ch == '\b') { if (n) TmSize[n - 1] = 0; ShInvalidateWindow(&TextWindow); }
        else if (k->Ch >= '0' && k->Ch <= '9' && n < 6) { TmSize[n] = k->Ch; TmSize[n + 1] = 0; ShInvalidateWindow(&TextWindow); }
        else if (enter && RowSel >= 0 && Rows[RowSel].Free) {
            ULONG mb = 0;
            for (PCSTR p = TmSize; *p; p++) mb = mb * 10 + (ULONG)(*p - '0');
            ULONGLONG sectors = (ULONGLONG)mb * 2048;
            if (sectors > Rows[RowSel].Sectors) sectors = Rows[RowSel].Sectors;
            if (sectors < MIN_PART_SECTORS) { strcpy(TmMsg, "The partition must be at least 35 megabytes (MB)."); ShInvalidateWindow(&TextWindow); return; }
            TmOpDisk = Rows[RowSel].Disk; TmOpPart = 0; TmOpStart = Rows[RowSel].Start;
            OpSectors = sectors;
            FsChoice = IO_FS_FAT32;                     /* Apex99's file system (the format screen can change it) */
            StartOp(OP_CREATE, RowSel);
            TmGo(TM_WORKING);
        }
        return;
    }
    case TM_DELETE:
        if (esc) TmGo(TM_PART);
        else if (ch == 'L' && RowSel >= 0 && !Rows[RowSel].Free) {
            TmOpDisk = Rows[RowSel].Disk; TmOpPart = 0xFFFF; TmOpStart = 0;
            StartOp(OP_DELETE, RowSel);
            TmGo(TM_WORKING);
        }
        return;
    case TM_FORMAT: {
        DROW *d = RowSel >= 0 && RowSel < RowCount ? &Rows[RowSel] : NULL;
        int n = d && !d->Free && d->Formatted ? 4 : 3;
        if (up || down) { TmFmt = (TmFmt + (down ? 1 : n - 1)) % n; ShInvalidateWindow(&TextWindow); }
        else if (esc) TmGo(TM_PART);
        else if (enter && d) {
            if (TmFmt < 3) FsChoice = (ULONG)TmFmt;
            if (d->Free || TmFmt == 3) TmToWizard();
            else TmGo(TM_FMTCONFIRM);
        }
        return;
    }
    case TM_FMTCONFIRM:
        if (esc) TmGo(TM_PART);
        else if (ch == 'F' && RowSel >= 0) {
            TmOpDisk = Rows[RowSel].Disk; TmOpPart = Rows[RowSel].Part; TmOpStart = 0;
            StartOp(OP_FORMAT, RowSel);
            TmGo(TM_WORKING);
        }
        return;
    }
}

static VOID TmTick(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    ShSetPointerHidden(TRUE);                   /* a text screen has no mouse pointer */
    if (Tm == TM_UPCOPY || Tm == TM_UPINIT) { UpTextTick(); return; }
    if (Tm == TM_COPY && Busy) {                /* the gauge and the file name, a few times a second */
        static ULONGLONG last;
        if (ShTicks() - last > 250) { last = ShTicks(); ShInvalidateWindow(&TextWindow); }
        return;
    }
    if (Tm == TM_REBOOT) {                      /* 15 seconds, then the restart */
        static ULONG shown = 99;
        ULONG left = (ULONG)(TmRebootAt + 15000 > ShTicks() ? (TmRebootAt + 15000 - ShTicks() + 999) / 1000 : 0);
        if (left != shown) { shown = left; ShInvalidateWindow(&TextWindow); }
        if (!left) Restart();
        return;
    }
    if (!OpDone) return;
    OpDone = FALSE;
    int op = Op;
    Op = OP_NONE;
    if (op == OP_TEXTCOPY) {
        if (NT_SUCCESS(OpStatus)) { Tm = TM_REBOOT; TmRebootAt = ShTicks(); }
        else Tm = TM_COPYFAIL;
        ShInvalidateWindow(&TextWindow);
        return;
    }
    ScanDisks();
    if (!NT_SUCCESS(OpStatus)) {
        _snprintf(TmMsg, sizeof(TmMsg), op == OP_FORMAT ? "Setup could not format the partition (status %08X)."
                  : op == OP_DELETE ? "Setup could not delete the partition (status %08X)." : "Setup could not create the partition (status %08X).", OpStatus);
        Tm = TM_PART;
    } else if (op == OP_FORMAT) {                       /* formatted: on with the installation */
        TmReselect();
        Tm = TM_PART;
        TmToWizard();
    } else {
        if (op == OP_CREATE) TmReselect();
        Tm = TM_PART;
        TmMsg[0] = 0;
    }
    if (RowSel >= RowCount) RowSel = RowCount - 1;
    ShInvalidateWindow(&TextWindow);
}

static int TmHitTest(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return 0; }
static BOOLEAN TmQueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return TRUE; }

/* the text screens, from the start (or at Screen) */
static VOID TextModeAt(int Screen)
{
    SHWINDOW *t = &TextWindow;
    t->Title = "ApexOS 2003 Setup";
    t->Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    t->Frameless = TRUE;
    t->FixedSize = TRUE;
    t->Dialog = TRUE;
    t->Quiet = TRUE;
    t->Paint = TmPaint;
    t->HitTest = TmHitTest;
    t->Key = TmKey;
    t->Tick = TmTick;
    t->QueryClose = TmQueryClose;
    static BOOLEAN registered;
    if (!registered) { ShRegisterWindow(t); registered = TRUE; }
    Tm = Screen;
    TmMsg[0] = 0;
    FromText = FALSE;
    if (Screen == TM_PART) { ScanDisks(); MeasureFeatures(); CheckTarget(); }
    ShOpenWindow(t);
    ShInvalidateWindow(t);
}

VOID SetupStartTextMode(VOID) { TextModeAt(TM_WELCOME); }

/* from the text screens to the wizard, at page P */
static VOID OpenWizardAt(int P)
{
    ShCloseWindow(&TextWindow);
    ShSetPointerHidden(FALSE);
    FromText = TRUE;
    OpenAtPage = P;
    ShOpenWindow(&SetupWindow);
}

/* the wizard's Back from its first page, or Cancel: back to the text screens */
static VOID BackToText(int Screen)
{
    ShCloseWindow(&SetupWindow);
    Upgrade = FALSE;
    DiskUtilityOnly = FALSE;
    TextModeAt(Screen);
}

static VOID MenuCmd(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_ZONE && Cmd < CMD_ZONE + DtZoneCount()) ZoneSel = Cmd - CMD_ZONE;
    else if (Cmd >= CMD_LOCALE && Cmd < CMD_LOCALE + (int)ARRAYSIZE(Locales)) LocaleSel = Cmd - CMD_LOCALE;
    ShInvalidateWindow(w);
}

VOID SetupInitialize(VOID)
{
    ShEditSet(&UserEdit, "", FALSE);
    ShEditSet(&PwEdit, "", FALSE);
    ShEditSet(&Pw2Edit, "", FALSE);
    ShEditSet(&PcEdit, "APEXOS-PC", FALSE);
    PwEdit.Password = Pw2Edit.Password = TRUE;
    for (int i = 0; i < FEATURE_COUNT; i++) FeatOn[i] = TRUE;
    SHWINDOW *w = &SetupWindow;
    w->Title = "ApexOS 2003 Setup";
    w->Icon = ShIcons.Setup;
    LONG ww = WIZ_W + 2 * FRAME, wh = WIZ_H + TITLE_H + FRAME;
    RECT wa = ShWorkArea();
    if (KeHasBootOption("/BOOTMEDIA=CD")) wa = (RECT){ 0, 91, Apxw.Width, Apxw.Height - 30 };   /* between the Setup band and the copyright strip */
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, MAX(0, wa.top + (wa.bottom - wa.top - wh) / 2), ww, wh);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->MenuCommand = MenuCmd;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->QueryClose = QueryClose;
    w->Opened = WindowOpened;
}


/* ================================================================ ApexOS 2003: finishing an upgrade from the running ApexOS
 *
 * The disc's SETUP.EXE, run from Apex99 (or ApexOS 2003), copies the files, writes the start-up files and leaves
 * \SystemRoot\UPFINISH.INI, then restarts. Like Windows XP's upgrade from Windows 2000, the rest happens here:
 *
 *   Stage 1  the blue text screen: "Please wait while Setup copies files to the ApexOS 2003 installation folders"
 *            (Setup goes over every system file, checking it's there and readable), then "Please wait while Setup
 *            initializes your ApexOS 2003 configuration", and a restart
 *   Stage 2  the Setup screen (the sky, the hills and the shelf), its steps down the left - Installing ApexOS, then
 *            Finalizing installation (Installing Start menu items, Registering components, Saving settings, Removing
 *            any temporary files used) - and the billboards; then a restart into ApexOS 2003's Welcome screen
 */
#define UPFINISH_INI L"\\SystemRoot\\UPFINISH.INI"
static int UpStage;
static ULONGLONG UpAt;
static CHAR UpFrom[48];
static ULONG UpColors = 16;              /* the colours Apex99 was set to: Setup's screens use them (16 if never changed) */
typedef struct { WCHAR Rel[100]; } UPFILE;
static UPFILE *UpFiles;
static ULONG UpCount, UpDone;

BOOLEAN SetupUpgradeFinishPending(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, UPFINISH_INI, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID UpWriteStage(int Stage)
{
    CHAR t[200];
    ULONG n = (ULONG)_snprintf(t, sizeof(t), "; ApexOS 2003 Setup: the upgrade finishes at the next start\r\n[Upgrade]\r\nFrom=%s\r\nStage=%d\r\nColors=%u\r\n", UpFrom, Stage, UpColors);
    IoWriteWholeFile(UPFINISH_INI, t, n);
}

static VOID UpList(PCWSTR Rel, ULONG Depth)
{
    if (Depth > 3 || !UpFiles) return;
    WCHAR dir[160];
    _snwprintf(dir, ARRAYSIZE(dir), Rel[0] ? L"\\SystemRoot\\%s" : L"\\SystemRoot", Rel);
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pUpS');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[64];
            ULONG n = MIN(d->FileNameLength / 2, 63u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..") && _wcsicmp(name, L"Restore") && UpCount < 1500) {
                WCHAR r[100];
                _snwprintf(r, ARRAYSIZE(r), Rel[0] ? L"%s\\%s" : L"%s%s", Rel, name);
                if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) UpList(r, Depth + 1);
                else wcscpy(UpFiles[UpCount++].Rel, r);
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

/* stage 1: the files, a few a pass, read through (so a bad copy shows now, not later) */
static VOID UpTextTick(VOID)
{
    static ULONGLONG last;
    if (Tm == TM_UPCOPY) {
        if (!UpFiles) {
            UpFiles = ExAllocatePoolWithTag(NonPagedPool, sizeof(UPFILE) * 1500, 'pUpS');
            UpCount = UpDone = 0;
            UpList(L"", 0);
            DbgPrint("Setup: finishing the upgrade from %s: %u files\n", UpFrom, UpCount);
        }
        for (int k = 0; k < 3 && UpDone < UpCount; k++, UpDone++) {
            WCHAR p[140];
            _snwprintf(p, ARRAYSIZE(p), L"\\SystemRoot\\%s", UpFiles[UpDone].Rel);
            PCWSTR leaf = UpFiles[UpDone].Rel;
            for (PCWSTR q = leaf; *q; q++) if (*q == '\\') leaf = q + 1;
            CHAR n[64];
            ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
            for (PCHAR c = n; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
            strcpy(UpCurrent, n);
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, p, FILE_NON_DIRECTORY_FILE))) ZwClose(h);
            KeSleepMs(12);
        }
        UpPermille = UpCount ? UpDone * 1000 / UpCount : 1000;
        if (UpDone >= UpCount) { Tm = TM_UPINIT; UpAt = ShTicks(); }
        if (ShTicks() - last > 150) { last = ShTicks(); ShInvalidateWindow(&TextWindow); }
        return;
    }
    if (ShTicks() - UpAt > 5000) {               /* initialised: on to the Setup screen, after a restart */
        UpWriteStage(2);
        Restart();
    }
}

/* stage 2: the Setup screen */
static SHWINDOW UpWin;
static int UpPart;                                  /* 0..3 installing, 4..7 finalizing, 8 restarting */
static VOID UpBackdrop(PSURFACE s, LONG W, LONG H)
{
    static PCSTR const steps[5] = { "Collecting information", "Dynamic Update", "Preparing installation", "Installing ApexOS", "Finalizing installation" };
    RECT side = GuiSideRect(H);
    ShToyBox(s, side, "Setup");
    LONG y = side.top + 76, cur = UpPart < 4 ? 3 : 4;
    for (LONG i = 0; i < 5; i++, y += 38) {
        RECT b = MakeRect(side.left + 18, y - 15, 20, 20);
        if (i < cur) {
            ShToyBubble(s, b, ShToyColors[1], FALSE);
            GdiFillRect(s, MakeRect(b.left + 5, b.top + 9, 3, 3), RGB(255, 255, 255));
            for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(b.left + 7 + k, b.top + 11 - k, 2, 3), RGB(255, 255, 255));
            FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(90, 110, 140));
        } else if (i == cur) {
            ShToyBubble(s, b, ShToyColors[0], TRUE);
            FontDraw(s, Apxw.FontUiBold, side.left + 48, y, steps[i], RGB(20, 60, 140));
        } else {
            ShToyBubble(s, b, RGB(190, 200, 215), FALSE);
            FontDraw(s, Apxw.FontUi, side.left + 48, y, steps[i], RGB(140, 150, 165));
        }
    }
    y += 10;
    GdiFillRect(s, MakeRect(side.left + 18, y - 8, side.right - side.left - 36, 2), RGB(255, 196, 60));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 18, "Setup will complete in", RGB(60, 80, 110));
    FontDraw(s, Apxw.FontUi, side.left + 18, y + 36, "approximately:", RGB(60, 80, 110));
    CHAR t[40];
    ULONG m = UpPart >= 8 ? 1 : 33 - (ULONG)UpPart * 4;
    _snprintf(t, sizeof(t), "%u minute%s", m, m == 1 ? "" : "s");
    FontDraw(s, Apxw.FontDisplay, side.left + 18, y + 70, t, RGB(20, 60, 140));
    LONG py = y + 104;
    FontDrawFit(s, Apxw.FontSmall, side.left + 18, py, UpCurrent, RGB(60, 80, 110), side.right - side.left - 36);
    RECT tr = MakeRect(side.left + 18, py + 10, side.right - side.left - 36, 18);
    GdiRoundRect(s, tr, 9, RGB(214, 226, 242), RGB(236, 242, 250));
    GdiRoundFrame(s, tr, 9, RGB(150, 176, 214));
    LONG fw = (tr.right - tr.left - 4) * (LONG)MIN(UpPermille, 1000u) / 1000;
    if (fw >= 14) GdiRoundRect(s, MakeRect(tr.left + 2, tr.top + 2, fw, 14), 7, RGB(120, 210, 90), RGB(60, 160, 40));
    RECT bb = GuiBoardRect(W, H);
    ULONG i = (ULONG)(ShTicks() / BILLBOARD_MS) % ARRAYSIZE(Billboards);
    ShToyBox(s, bb, Billboards[i].Title);
    PAPXIMAGE ic = *Billboards[i].Icon;
    LONG bx = bb.left + 28, by = bb.top + 78, bw = bb.right - bb.left - 56;
    if (ic) { GdiDrawImageScaled(s, ic, MakeRect(bx, by, 64, 64), 255); bx += 84; bw -= 84; }
    Wrapped(s, Apxw.FontUi, bx, by + 16, bw, Billboards[i].Text, RGB(40, 60, 90));
    for (ULONG k = 0; k < ARRAYSIZE(Billboards); k++)
        ShToyBubble(s, MakeRect(bb.left + (bb.right - bb.left) / 2 - (LONG)ARRAYSIZE(Billboards) * 9 + (LONG)k * 18, bb.bottom - 30, 12, 12),
                    k == i ? ShToyColors[0] : RGB(200, 210, 225), FALSE);
}
static VOID UpGuiTick(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    static PCSTR const what[8] = { "Installing devices...", "Installing network...", "Copying files...", "Completing installation...",
                                   "Installing Start menu items...", "Registering components...", "Saving settings...", "Removing any temporary files used..." };
    static const ULONG ms[8] = { 9000, 6000, 8000, 5000, 4000, 5000, 3000, 3000 };
    ULONG el = (ULONG)(ShTicks() - UpAt);
    if (UpPart < 8 && el >= ms[UpPart]) {
        if (UpPart == 4) ShMakeMissingShortcuts();                       /* the work each part stands for */
        if (UpPart == 6) {
            PCHAR d; ULONG n;
            if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", (PVOID *)&d, &n))) { IoWriteWholeFile(L"C:\\ApexOS\\setup.ini", d, n); ExFreePool(d); }
        }
        if (UpPart == 7) { ZwDeleteFile(UPFINISH_INI); DbgPrint("Setup: the upgrade from %s is finished\n", UpFrom); }
        UpPart++;
        UpAt = ShTicks();
        el = 0;
    }
    if (UpPart >= 8) {
        strcpy(UpCurrent, "Setup is restarting the computer...");
        UpPermille = 1000;
        if (el > 3000) Restart();
    } else {
        strcpy(UpCurrent, what[UpPart]);
        UpPermille = (UpPart < 4 ? 0 : 0) + MIN(el * 1000 / ms[UpPart], 1000u);
    }
    static ULONGLONG last;
    if (ShTicks() - last > 200) { last = ShTicks(); ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height)); }
}
static VOID UpGuiPaint(PSHWINDOW w, PSURFACE s, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(c); }
static int UpGuiHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return 0; }

int SetupUpgradeFinishStage(VOID)
{
    PCHAR d;
    ULONG n;
    int st = 1;
    if (NT_SUCCESS(IoReadWholeFile(UPFINISH_INI, (PVOID *)&d, &n))) {
        for (ULONG k = 0; k + 6 < n; k++) if (!_strnicmp(d + k, "Stage=", 6)) st = d[k + 6] - '0';
        ExFreePool(d);
    }
    return st;
}

/* the colours Setup's screens after the restart use: Apex99's own, as its user set them */
ULONG SetupUpgradeColors(VOID)
{
    PCHAR d;
    ULONG n, v = 16;
    if (!NT_SUCCESS(IoReadWholeFile(UPFINISH_INI, (PVOID *)&d, &n))) return v;
    for (ULONG k = 0; k + 7 < n; k++) if (!_strnicmp(d + k, "Colors=", 7)) {
        ULONG c = 0;
        for (ULONG j = k + 7; j < n && d[j] >= '0' && d[j] <= '9'; j++) c = c * 10 + (ULONG)(d[j] - '0');
        if (ShColorDepthValid(c)) v = c;
    }
    ExFreePool(d);
    return v;
}

VOID SetupBeginUpgradeFinish(VOID)
{
    UpStage = 1;
    strcpy(UpFrom, "Apex99");
    PCHAR d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(UPFINISH_INI, (PVOID *)&d, &n))) {
        for (ULONG k = 0; k + 6 < n; k++) {
            if (!_strnicmp(d + k, "Stage=", 6)) UpStage = d[k + 6] - '0';
            if (!_strnicmp(d + k, "Colors=", 7)) { ULONG v = 0; for (ULONG j = k + 7; j < n && d[j] >= '0' && d[j] <= '9'; j++) v = v * 10 + (ULONG)(d[j] - '0'); if (ShColorDepthValid(v)) UpColors = v; }
            if (!_strnicmp(d + k, "From=", 5)) {
                ULONG m = 0;
                for (ULONG j = k + 5; j < n && d[j] != '\r' && d[j] != '\n' && m + 1 < sizeof(UpFrom); j++) UpFrom[m++] = d[j];
                UpFrom[m] = 0;
            }
        }
        ExFreePool(d);
    }
    UpAt = ShTicks();
    DbgPrint("Setup: finishing the upgrade from %s, stage %d\n", UpFrom, UpStage);
    if (UpStage <= 1) { UpPermille = 0; UpCurrent[0] = 0; TextModeAt(TM_UPCOPY); return; }
    /* stage 2: the Setup screen behind; a window of no size runs the parts */
    ShSetupBackdrop = UpBackdrop;
    UpPart = 0;
    SHWINDOW *w = &UpWin;
    w->Title = "ApexOS 2003 Setup";
    w->Rect = MakeRect(-10, -10, 1, 1);
    w->Frameless = TRUE;
    w->Dialog = TRUE;
    w->Quiet = TRUE;
    w->Paint = UpGuiPaint;
    w->HitTest = UpGuiHit;
    w->Tick = UpGuiTick;
    ShRegisterWindow(w);
    ShOpenWindow(w);
}
