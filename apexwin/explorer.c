/*
 * explorer.c - "Computer" (Apex Explorer): the user's folders, drives, folders and files.
 *
 * Built entirely on the kernel file API (ZwCreateFile, ZwQueryDirectoryFile,
 * ZwSetInformationFile ...), the way explorer.exe sits on top of NT's native API.
 *
 *  - The navigation pane: Desktop, Downloads, Documents, Music, Pictures and Videos (the
 *    folders every account has, in C:\Users\<you>), then Computer and its drives.
 *  - Computer: the user's folders and the drives as tiles; disks that need setting up.
 *  - A folder: large icons on a grid (the default) or details (name, date, type, size),
 *    sorted by name, date, type or size.
 *  - Selecting: click, Ctrl+click, Shift+click, a rectangle dragged from empty space, Ctrl+A.
 *  - Dragging: selected items onto a folder (in this window, its navigation pane, the
 *    desktop or a folder there) move or copy, like Windows: a move on the same drive, a copy
 *    to another, Ctrl copies, Shift moves. Onto the Garbage Bin, they're deleted. The shell
 *    (shell.c) carries the drag; this window says where a drop would go (DropTarget).
 *  - New folder / new file, rename (F2), Cut / Copy / Paste with a progress window, delete,
 *    drive Properties, a details pane with a text preview, setting up a blank hard disk.
 */
#include "shell.h"

#define MAX_ENTRIES     512
/* Apex99: Windows 2000's Explorer - a menu bar, the Standard Buttons, the Address bar; the Web View
   panel on the left (or the Folders bar), the files on the right, a status bar of sunken panes */
#define MENU_H          21
#define TB_H            38
#define ADDR_H          27
#define CMD_H           (MENU_H + TB_H + ADDR_H)
#define NAV_W           190
#define WV_W            224
#define DETAILS_H       0
#define STATUS_H        22
#define ROW_H           22
#define HDR_H           22
#define CELL_W          96
#define CELL_H          90
#define ICON_SZ         48

enum {
    EL_BACK = EL_FIRST, EL_UP, EL_NEWFOLDER, EL_NEWFILE, EL_RENAME, EL_DELETE, EL_VIEW, EL_EXTRACTALL,
    EL_FWD, EL_FOLDERS, EL_CUT, EL_COPY, EL_PASTE, EL_GO, EL_ADDRESS, EL_SHOWFILES, EL_FOLDERSX,
    EL_MENU,                    /* + the menu bar's title (File, Edit, View, Favorites, Tools, Help) */
    EL_CONTENT = 40,
    EL_NAV = 50,                /* + nav item */
    EL_UFOLDER = 80,            /* + user folder tile on Computer */
    EL_TILE = 90,               /* + drive index */
    EL_INIT = 120,              /* + uninitialized disk index */
    EL_TASK = 170,              /* + ApexOS 2003's task pane link */
    EL_ITEM = 200,              /* + entry index */
};
enum { VIEW_ICONS, VIEW_DETAILS, VIEW_THUMBS, VIEW_FILMSTRIP };   /* ApexOS 2003: Thumbnails and Filmstrip, like XP */
enum { SORT_NAME, SORT_DATE, SORT_TYPE, SORT_SIZE };

typedef struct _ENTRY {
    WCHAR Name[128];
    CHAR Utf8[192];             /* shown: shortcuts without .lnk */
    ULONG Attr;
    ULONGLONG Size;
    LARGE_INTEGER Mtime;
    BOOLEAN Sel;
    BOOLEAN Shortcut;
    CHAR UserFolder;            /* UF_*, or -1 */
} ENTRY;

typedef struct _DRIVE {
    WCHAR Letter;
    BOOLEAN Cd;
    BOOLEAN Empty;                  /* a floppy, CD or USB drive with nothing in it */
    ULONG Kind;                     /* DRIVE_KIND_* */
    CHAR Label[40];
    CHAR Fs[12];
    ULONGLONG Free, Total;
} DRIVE;

SHWINDOW ExplorerWindow;                    /* the first Computer window (programs.c, the desktop and Run know it) */

/* Every Computer window is one of these, like each explorer.exe window on Windows: its own folder,
   history, selection and view. ExplorerWindow is the first; opening a folder or "Computer" while
   it's open opens another (up to MAX_EXPLORERS). The window's callbacks point Ex at the right one
   first; everything below works on Ex. */
#define MAX_EXPLORERS   12
typedef struct _EXPLORER {
    PSHWINDOW W;
    ENTRY *Entries;
    ULONG Count;
    WCHAR CurPath[260];                     /* L"" = Computer */
    WCHAR History[16][260];
    ULONG HistoryCount;
    WCHAR Fwd[16][260];                     /* Forward: where Back came from */
    ULONG FwdCount;
    BOOLEAN Folders;                        /* the Folders bar instead of the Web View panel */
    BOOLEAN ShowSys;                        /* a system folder's files shown anyway ("Show Files") */
    ULONG SysHidden, HiddenCount;           /* items not shown: a system folder's, hidden ones */
    BOOLEAN AddrEditing;                    /* typing in the Address bar */
    SH_EDIT Addr;
    RECT LinkRect;                          /* the Web View's "Show Files" */
    RECT TaskRect[12];                      /* ApexOS 2003: the task pane's links, and what each does */
    UCHAR TaskCmd[12];
    int TaskCount;
    LONG Selected, Anchor, Scroll;          /* Selected: the focused item; Scroll: first visible row */
    ULONG View, SortBy;
    int CompSel;                            /* Computer: 0..5 a user folder, 100 + i a drive */
    BOOLEAN Renaming;
    CHAR RenameBuf[128];
    ULONG RenameLen;
    ULONG RenameSel, RenameCaret;           /* Windows selects the name (not the extension) at first: this many characters */
    CHAR Status[192];
    ULONGLONG StatusUntil;
    CHAR Preview[3][100];
    CHAR CurVolumeInfo[96];
    CHAR TitleBuf[128];
    int DropHot;                            /* the element files are being dragged over */
    /* pressing, dragging and the selection rectangle */
    int PressId;
    LONG PressX, PressY;
    BOOLEAN PressMoved, Banding, PressWasSel;
    LONG BandRow;                           /* the band started on this item's empty part: a plain click selects it */
    RECT Band;                              /* in content coordinates (scrolled) */
    BOOLEAN BandBase[MAX_ENTRIES];
    WCHAR GatePath[260];                    /* waiting for an administrator to open it */
    BOOLEAN GateRemember;
    WCHAR PropsDrive;                       /* the drive whose context menu is up */
    int MenuUf;
    ULONG SeenGen;                          /* IoDriveGeneration last seen (USB drives coming and going) */
    /* a compressed folder (Milestone 33): CurPath is "...\Name.zip[\sub]" */
    BOOLEAN InZip;
    WCHAR ZipFile[260];
    CHAR ZipInner[260];                     /* "sub/" ("" at the top) */
} EXPLORER;
static EXPLORER Explorers[MAX_EXPLORERS];
static SHWINDOW MoreWindows[MAX_EXPLORERS - 1];
static EXPLORER *Ex = &Explorers[0];

static EXPLORER *Of(PSHWINDOW w)
{
    for (int i = 0; i < MAX_EXPLORERS; i++) if (Explorers[i].W == w) return &Explorers[i];
    return &Explorers[0];
}

static DRIVE Drives[16];
static ULONG DriveCount;
static STORAGE_DEVICE_SUMMARY Blank[4];
static ULONG BlankCount;
static volatile BOOLEAN InitRunning, InitFinished;
static volatile NTSTATUS InitResult;
static ULONG InitDisk;
static WCHAR UserPaths[UF_COUNT][260];      /* C:\\Users\\<you>\\Desktop ...; "" when there's no C: */
static BOOLEAN UserOk;
static const PCSTR UserFolderTitles[UF_COUNT] = { "Desktop", "Downloads", "Documents", "Music", "Pictures", "Videos" };

/* ------------------------------------------------------------ helpers */
static VOID SetStatus(PCSTR Text)
{
    strncpy(Ex->Status, Text, sizeof(Ex->Status) - 1);
    Ex->StatusUntil = ShTicks() + 6000;
}

static BOOLEAN IsDir(ENTRY *e) { return (e->Attr & FILE_ATTRIBUTE_DIRECTORY) != 0; }

static PCWSTR Ext(PCWSTR Name)
{
    PCWSTR dot = NULL;
    for (PCWSTR p = Name; *p; p++) if (*p == '.') dot = p;
    return dot ? dot + 1 : L"";
}

static BOOLEAN IsTextFile(PCWSTR Name)
{
    static const PCWSTR exts[] = { L"txt", L"log", L"ini", L"md", L"cfg", L"bat", L"csv", L"xml", L"htm", L"html", L"c", L"h" };
    PCWSTR e = Ext(Name);
    for (ULONG i = 0; i < ARRAYSIZE(exts); i++) if (!_wcsicmp(e, exts[i])) return TRUE;
    return FALSE;
}

static BOOLEAN IsVideoFile(PCWSTR Name)
{
    static const PCWSTR exts[] = { L"mp4", L"avi", L"mkv", L"wmv", L"mov", L"mpg", L"mpeg", L"webm" };
    PCWSTR e = Ext(Name);
    for (ULONG i = 0; i < ARRAYSIZE(exts); i++) if (!_wcsicmp(e, exts[i])) return TRUE;
    return FALSE;
}

static VOID TypeName(ENTRY *e, PCHAR Out, ULONG Size)
{
    if (IsDir(e)) { strncpy(Out, "File folder", Size); return; }
    if (e->Shortcut) { strncpy(Out, "Shortcut", Size); return; }
    PCWSTR x = Ext(e->Name);
    if (!_wcsicmp(x, L"txt")) { strncpy(Out, "Text Document", Size); return; }
    if (!_wcsicmp(x, L"exe")) { strncpy(Out, "Application", Size); return; }
    if (!_wcsicmp(x, L"zip")) { strncpy(Out, "Compressed (zipped) Folder", Size); return; }
    if (!*x) { strncpy(Out, "File", Size); return; }
    CHAR a[16];
    RtlUnicodeToAnsi(a, sizeof(a), x, (ULONG)wcslen(x));
    for (char *p = a; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    _snprintf(Out, Size, "%s File", a);
}

static VOID JoinPath(PWCHAR Out, ULONG Chars, PCWSTR Dir, PCWSTR Name) { ShJoinPath(Out, Chars, Dir, Name); }

static VOID EntryPath(ULONG i, PWCHAR Out, ULONG Chars) { JoinPath(Out, Chars, Ex->CurPath, Ex->Entries[i].Name); }

static PAPXIMAGE IconFor(ENTRY *e, BOOLEAN Big)
{
    if (e->UserFolder >= 0) return ShUserFolderIcon((ULONG)e->UserFolder, Big);
    if (IsDir(e)) return Big ? ShIcons.Folder : ShIcons.Folder16;
    if (e->Shortcut) {
        WCHAR p[260];
        JoinPath(p, ARRAYSIZE(p), Ex->CurPath, e->Name);
        return ShShortcutIcon(p, Big);
    }
    if (IsTextFile(e->Name)) return Big ? ShIcons.Txt : ShIcons.Txt16;
    if (ShIsPictureFileName(e->Name)) return Big ? ShIcons.Picture : ShIcons.Picture16;
    if (ShIsAudioFileName(e->Name)) return Big ? ShIcons.Media : ShIcons.Media16;
    if (IsVideoFile(e->Name)) return Big ? ShIcons.FVideos : ShIcons.FVideos16;
    if (!_wcsicmp(Ext(e->Name), L"exe")) return Big ? ShIcons.Setup : ShIcons.Setup16;
    if (!_wcsicmp(Ext(e->Name), L"zip") && ShIcons.Zip) return Big ? ShIcons.Zip : ShIcons.Zip16;
    return Big ? ShIcons.Doc : ShIcons.Doc16;
}

static int UserFolderOf(PCWSTR Path)
{
    for (int i = 0; i < UF_COUNT; i++) if (UserPaths[i][0] && !_wcsicmp(UserPaths[i], Path)) return i;
    return -1;
}

/* ------------------------------------------------------------ drives */
static VOID DriveName(DRIVE *d, PCHAR Out, ULONG Size)
{
    PCSTR kind = d->Kind == DRIVE_KIND_FLOPPY ? "Floppy Disk Drive" : d->Kind == DRIVE_KIND_CDROM ? "CD Drive"
               : d->Kind == DRIVE_KIND_REMOVABLE ? "Removable Disk" : d->Kind == DRIVE_KIND_SHARED ? "Shared Folder" : "Local Disk";
    if (d->Kind == DRIVE_KIND_SHARED && d->Label[0]) _snprintf(Out, Size, "%s (\\\\vboxsvr) (%c:)", d->Label, (CHAR)d->Letter);
    else _snprintf(Out, Size, "%s (%c:)", d->Label[0] && !d->Empty ? d->Label : kind, (CHAR)d->Letter);
}

static PAPXIMAGE DriveIcon(DRIVE *d, BOOLEAN Big)
{
    switch (d->Kind) {
    case DRIVE_KIND_CDROM: return Big ? ShIcons.Cd : ShIcons.Cd16;
    case DRIVE_KIND_FLOPPY: return Big ? ShIcons.Floppy : ShIcons.Floppy16;
    case DRIVE_KIND_REMOVABLE: return Big ? ShIcons.Usb : ShIcons.Usb16;
    case DRIVE_KIND_SHARED: return Big ? ShIcons.Network : ShIcons.Network16;
    }
    return Big ? ShIcons.Hdd : ShIcons.Hdd16;
}

static DRIVE *FindDrive(WCHAR Letter)
{
    for (ULONG i = 0; i < DriveCount; i++) if (Drives[i].Letter == RtlUpcaseUnicodeChar(Letter)) return &Drives[i];
    return NULL;
}

/* ------------------------------------------------------------ loading */
static VOID LoadUserFolders(VOID)
{
    UserOk = FALSE;
    for (int i = 0; i < UF_COUNT; i++) {
        UserPaths[i][0] = 0;
        if (IoQueryDriveKind('C') == DRIVE_KIND_FIXED && ShGetUserFolder(ShUserFolderNames[i], UserPaths[i], 260, TRUE)) UserOk = TRUE;
        else UserPaths[i][0] = 0;
    }
}

static VOID LoadDrives(VOID)
{
    DriveCount = 0;
    for (WCHAR l = 'A'; l <= 'Z' && DriveCount < ARRAYSIZE(Drives); l++) {
        ULONG kind = IoQueryDriveKind(l);
        if (kind == DRIVE_KIND_NONE) continue;
        if (kind == DRIVE_KIND_FLOPPY) {
            /* Milestone 29: a floppy drive isn't read until it's opened, like Windows - an empty
               drive takes seconds to answer, and Computer used to wait for it every time */
            DRIVE *d = &Drives[DriveCount++];
            memset(d, 0, sizeof(*d));
            d->Letter = l;
            d->Kind = kind;
            continue;
        }
        WCHAR root[] = L"X:\\";
        root[0] = l;
        HANDLE h;
        BOOLEAN open = NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE));
        if (!open && kind == DRIVE_KIND_FIXED) continue;
        DRIVE *d = &Drives[DriveCount++];
        memset(d, 0, sizeof(*d));
        d->Letter = l;
        d->Kind = kind;
        d->Cd = kind == DRIVE_KIND_CDROM;
        if (!open) { d->Empty = TRUE; continue; }
        FILE_FS_SIZE_INFORMATION si;
        FILE_FS_VOLUME_INFORMATION vi;
        FILE_FS_ATTRIBUTE_INFORMATION ai;
        if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation))) {
            ULONGLONG cl = (ULONGLONG)si.SectorsPerAllocationUnit * si.BytesPerSector;
            d->Total = si.TotalAllocationUnits.QuadPart * cl;
            d->Free = si.AvailableAllocationUnits.QuadPart * cl;
        }
        if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &vi, sizeof(vi), FileFsVolumeInformation)))
            ShUtf16ToUtf8(d->Label, sizeof(d->Label), vi.VolumeLabel, vi.VolumeLabelLength / 2);
        if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &ai, sizeof(ai), FileFsAttributeInformation))) {
            ShUtf16ToUtf8(d->Fs, sizeof(d->Fs), ai.FileSystemName, ai.FileSystemNameLength / 2);
            d->Cd = (ai.FileSystemAttributes & FILE_READ_ONLY_VOLUME) != 0;
        }
        ZwClose(h);
    }
    BlankCount = 0;
    if (!KeHasBootOption("/NODISK")) {
        STORAGE_DEVICE_SUMMARY all[8];
        ULONG n = IoQueryStorageDevices(all, 8);
        for (ULONG i = 0; i < n && BlankCount < ARRAYSIZE(Blank); i++)
            if (all[i].Type == FILE_DEVICE_DISK && !all[i].Initialized) Blank[BlankCount++] = all[i];
    }
}

static int CompareEntries(ENTRY *a, ENTRY *b)
{
    if (IsDir(a) != IsDir(b)) return IsDir(a) ? -1 : 1;
    switch (Ex->SortBy) {
    case SORT_DATE: if (a->Mtime.QuadPart != b->Mtime.QuadPart) return a->Mtime.QuadPart > b->Mtime.QuadPart ? -1 : 1; break;
    case SORT_SIZE: if (a->Size != b->Size) return a->Size > b->Size ? -1 : 1; break;
    case SORT_TYPE: { int c = _wcsicmp(Ext(a->Name), Ext(b->Name)); if (c) return c; break; }
    default: break;
    }
    return _wcsicmp(a->Name, b->Name);
}

static VOID SortEntries(VOID)
{
    for (ULONG i = 1; i < Ex->Count; i++) {             /* insertion sort: lists are small */
        ENTRY tmp = Ex->Entries[i];
        LONG j = (LONG)i - 1;
        while (j >= 0 && CompareEntries(&Ex->Entries[j], &tmp) > 0) { Ex->Entries[j + 1] = Ex->Entries[j]; j--; }
        Ex->Entries[j + 1] = tmp;
    }
}

static VOID LoadVolumeInfo(VOID)
{
    Ex->CurVolumeInfo[0] = 0;
    if (!Ex->CurPath[0]) return;
    DRIVE *d = FindDrive(Ex->CurPath[0]);
    if (!d) return;
    CHAR f[32];
    ShFormatSize(f, sizeof(f), d->Free);
    if (d->Cd) _snprintf(Ex->CurVolumeInfo, sizeof(Ex->CurVolumeInfo), "%s  \xC2\xB7  read-only", d->Fs);
    else _snprintf(Ex->CurVolumeInfo, sizeof(Ex->CurVolumeInfo), "%s  \xC2\xB7  %s free", d->Fs, f);
}

static VOID LoadPreview(VOID)
{
    memset(Ex->Preview, 0, sizeof(Ex->Preview));
    if (Ex->Selected < 0 || (ULONG)Ex->Selected >= Ex->Count || !Ex->CurPath[0]) return;
    ENTRY *e = &Ex->Entries[Ex->Selected];
    if (IsDir(e) || !IsTextFile(e->Name)) return;
    WCHAR p[260];
    EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, p, FILE_NON_DIRECTORY_FILE))) return;
    CHAR buf[400];
    ULONG got = 0;
    LARGE_INTEGER zero = { .QuadPart = 0 };
    ZwReadFile(h, buf, sizeof(buf) - 1, &zero, &got);
    ZwClose(h);
    buf[got] = 0;
    ULONG line = 0, col = 0;
    for (ULONG i = 0; i < got && line < 3; i++) {
        CHAR c = buf[i];
        if (c == '\r') continue;
        if (c == '\n') { line++; col = 0; continue; }
        if ((UCHAR)c < 32 || (UCHAR)c > 126) c = c == '\t' ? ' ' : '?';
        if (col < sizeof(Ex->Preview[0]) - 1) Ex->Preview[line][col++] = c;
    }
}

/* the window's title: the folder's name, like Windows */
static VOID UpdateTitle(VOID)
{
    if (!Ex->CurPath[0]) strcpy(Ex->TitleBuf, "My Computer");
    else if (ShFullPathTitle) ShUtf16ToUtf8(Ex->TitleBuf, sizeof(Ex->TitleBuf), Ex->CurPath, (ULONG)wcslen(Ex->CurPath));   /* Folder Options */
    else {
        int uf = UserFolderOf(Ex->CurPath);
        DRIVE *d = FindDrive(Ex->CurPath[0]);
        if (uf >= 0) strcpy(Ex->TitleBuf, UserFolderTitles[uf]);
        else if (!Ex->CurPath[3] && d) DriveName(d, Ex->TitleBuf, sizeof(Ex->TitleBuf));
        else { PCWSTR leaf = ShLeafName(Ex->CurPath); ShUtf16ToUtf8(Ex->TitleBuf, sizeof(Ex->TitleBuf), leaf, (ULONG)wcslen(leaf)); }
    }
    Ex->W->Title = Ex->TitleBuf;
}

static BOOLEAN IsZipEntry(ENTRY *e) { return !IsDir(e) && !_wcsicmp(Ext(e->Name), L"zip"); }

/* a compressed folder's items: what's directly inside ZipInner (folders the archive only implies too) */
static VOID LoadZipItems(VOID)
{
    PAPX_ZIP z;
    NTSTATUS st = ZipOpen(Ex->ZipFile, &z);
    if (!NT_SUCCESS(st)) {
        CHAR m[400], why[96], p[260];
        if (st == STATUS_FILE_CORRUPT_ERROR) strcpy(why, "The compressed (zipped) folder is invalid or damaged.");
        else ShStatusText(st, why, sizeof(why));
        ShUtf16ToUtf8(p, sizeof(p), Ex->ZipFile, (ULONG)wcslen(Ex->ZipFile));
        _snprintf(m, sizeof(m), "Windows-style compressed folders can be opened, but this one couldn't:\n\n%s\n\n%s", p, why);
        Ex->InZip = FALSE;
        Ex->CurPath[0] = 0;
        ShErrorBox(Ex->W, "Compressed (zipped) Folders", m);
        return;
    }
    SIZE_T pl = strlen(Ex->ZipInner);
    for (ULONG i = 0; i < z->Count && Ex->Count < MAX_ENTRIES; i++) {
        APX_ZIP_ENTRY *ze = &z->Entries[i];
        if (pl && _strnicmp(ze->Name, Ex->ZipInner, pl)) continue;
        PCSTR rest = ze->Name + pl;
        if (!*rest) continue;
        PCSTR slash = strchr(rest, '/');
        BOOLEAN dir = slash != NULL;
        SIZE_T nl = dir ? (SIZE_T)(slash - rest) : strlen(rest);
        if (!nl) continue;
        WCHAR name[128];
        CHAR n8[192];
        nl = MIN(nl, sizeof(n8) - 1);
        memcpy(n8, rest, nl);
        n8[nl] = 0;
        ShUtf8ToUtf16(name, ARRAYSIZE(name), n8, (ULONG)nl);
        ENTRY *e = NULL;
        for (ULONG k = 0; k < Ex->Count; k++) if (!_wcsicmp(Ex->Entries[k].Name, name) && IsDir(&Ex->Entries[k]) == dir) { e = &Ex->Entries[k]; break; }
        if (!e) {
            e = &Ex->Entries[Ex->Count++];
            memset(e, 0, sizeof(*e));
            wcscpy(e->Name, name);
            strncpy(e->Utf8, n8, sizeof(e->Utf8) - 1);
            e->Attr = dir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
            e->UserFolder = -1;
            e->Mtime = ze->Mtime;
        }
        if (dir) { if (slash[1] == 0) e->Mtime = ze->Mtime; }
        else e->Size = ze->Size;
    }
    ZipClose(z);
    SortEntries();
}

/* Windows 2000 hid these folders' files behind a warning: the system folder, its System32, Program Files */
static BOOLEAN IsSystemFolder(PCWSTR Path)
{
    if (!Path[0] || Path[1] != ':' || Path[2] != '\\') return FALSE;
    return !_wcsicmp(Path + 3, L"ApexOS") || !_wcsicmp(Path + 3, L"ApexOS\\SYSTEM32") || !_wcsicmp(Path + 3, L"Program Files");
}

/* a protected operating system file: hidden and system, or what starts the computer at a drive's root */
static BOOLEAN IsProtected(ENTRY *e)
{
    if ((e->Attr & FILE_ATTRIBUTE_HIDDEN) && (e->Attr & FILE_ATTRIBUTE_SYSTEM)) return TRUE;
    if (Ex->CurPath[0] && Ex->CurPath[1] == ':' && Ex->CurPath[2] == '\\' && !Ex->CurPath[3])
        return !_wcsicmp(e->Name, L"BOOT") || !_wcsicmp(e->Name, L"EFI") || !_wcsicmp(e->Name, L"System Volume Information");
    return FALSE;
}

static VOID Reload(VOID)
{
    /* keep what was selected */
    static WCHAR keepNames[64][128];
    ULONG keep = 0;
    WCHAR focus[128] = L"";
    for (ULONG i = 0; i < Ex->Count && keep < 64; i++) if (Ex->Entries[i].Sel) wcscpy(keepNames[keep++], Ex->Entries[i].Name);
    if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) wcscpy(focus, Ex->Entries[Ex->Selected].Name);
    Ex->Count = 0;
    Ex->HiddenCount = Ex->SysHidden = 0;
    Ex->Renaming = FALSE;
    ULONGLONG t0 = KeQueryTickCount();
    LoadDrives();
    ULONGLONG t1 = KeQueryTickCount();
    LoadUserFolders();
    ULONGLONG t2 = KeQueryTickCount();
    if (t2 - t0 > 50) DbgPrint("Explorer: drives %u ms, user folders %u ms\n", (ULONG)(t1 - t0), (ULONG)(t2 - t1));
    Ex->InZip = Ex->CurPath[0] && ShSplitZipPath(Ex->CurPath, Ex->ZipFile, ARRAYSIZE(Ex->ZipFile), Ex->ZipInner, sizeof(Ex->ZipInner));
    if (Ex->InZip) LoadZipItems();
    else if (Ex->CurPath[0]) {
        HANDLE h;
        NTSTATUS st = ZwOpenFile(&h, Ex->CurPath, FILE_DIRECTORY_FILE);
        if (!NT_SUCCESS(st)) {
            CHAR m[400], why[96], p[260];
            ShStatusText(st, why, sizeof(why));
            ShUtf16ToUtf8(p, sizeof(p), Ex->CurPath, (ULONG)wcslen(Ex->CurPath));
            _snprintf(m, sizeof(m), "%s is not accessible.\n\n%s", p, why);
            Ex->CurPath[0] = 0;
            ShErrorBox(Ex->W, "Location is not available", m);
        } else {
            PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'rpxE');
            BOOLEAN restart = TRUE;
            ULONG got;
            while (buf && Ex->Count < MAX_ENTRIES &&
                   NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got))) {
                restart = FALSE;
                PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
                for (;;) {
                    if (Ex->Count >= MAX_ENTRIES) break;
                    ENTRY *e = &Ex->Entries[Ex->Count++];
                    memset(e, 0, sizeof(*e));
                    ULONG n = MIN(d->FileNameLength / 2, (ULONG)ARRAYSIZE(e->Name) - 1);
                    memcpy(e->Name, d->FileName, n * 2);
                    e->Name[n] = 0;
                    e->Attr = d->FileAttributes;
                    e->Shortcut = !IsDir(e) && ShIsShortcutName(e->Name);
                    ShUtf16ToUtf8(e->Utf8, sizeof(e->Utf8), e->Name, e->Shortcut ? n - 4 : n);
                    e->Size = d->EndOfFile.QuadPart;
                    e->Mtime = d->LastWriteTime;
                    e->UserFolder = -1;
                    if (IsDir(e)) { WCHAR full[260]; JoinPath(full, ARRAYSIZE(full), Ex->CurPath, e->Name); e->UserFolder = (CHAR)UserFolderOf(full); }
                    /* hidden files (unless Folder Options shows them) and the protected system files (hidden and
                       system, or the boot folders at a drive's root): not listed, as in Windows 2000 */
                    BOOLEAN prot = IsProtected(e), hid = (e->Attr & FILE_ATTRIBUTE_HIDDEN) != 0;
                    if ((prot && !ShShowSuperHidden) || (hid && !prot && !ShShowHiddenFiles)) { Ex->Count--; Ex->HiddenCount++; }
                    if (!d->NextEntryOffset) break;
                    d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
                }
            }
            if (buf) ExFreePool(buf);
            ZwClose(h);
            SortEntries();
            if (IsSystemFolder(Ex->CurPath) && !Ex->ShowSys) { Ex->SysHidden = Ex->Count; Ex->Count = 0; }   /* "These files are hidden." */
        }
    }
    Ex->Selected = -1;
    for (ULONG i = 0; i < Ex->Count; i++) {
        if (!wcscmp(Ex->Entries[i].Name, focus)) Ex->Selected = (LONG)i;
        for (ULONG k = 0; k < keep; k++) if (!wcscmp(Ex->Entries[i].Name, keepNames[k])) { Ex->Entries[i].Sel = TRUE; break; }
    }
    if (Ex->Anchor >= (LONG)Ex->Count) Ex->Anchor = -1;
    LoadVolumeInfo();
    LoadPreview();
    UpdateTitle();
    ShInvalidateWindow(Ex->W);
}

static ULONG SelCount(VOID) { ULONG n = 0; for (ULONG i = 0; i < Ex->Count; i++) if (Ex->Entries[i].Sel) n++; return n; }
static VOID SelectNone(VOID) { for (ULONG i = 0; i < Ex->Count; i++) Ex->Entries[i].Sel = FALSE; }
static VOID SelectOnly(LONG i)
{
    SelectNone();
    if (i >= 0 && (ULONG)i < Ex->Count) Ex->Entries[i].Sel = TRUE;
    Ex->Selected = Ex->Anchor = i;
    LoadPreview();
}
static ULONG SelPaths(WCHAR (*Buf)[260], PCWSTR *Ptrs, ULONG Max)
{
    ULONG n = 0;
    for (ULONG i = 0; i < Ex->Count && n < Max; i++)
        if (Ex->Entries[i].Sel) { EntryPath(i, Buf[n], 260); Ptrs[n] = Buf[n]; n++; }
    return n;
}

/* the selection, as names inside the archive ("sub/file.txt", "sub/folder/") */
static ULONG ZipSelNames(CHAR (*Buf)[260], PCSTR *Ptrs, ULONG Max)
{
    ULONG n = 0;
    for (ULONG i = 0; i < Ex->Count && n < Max; i++) {
        if (!Ex->Entries[i].Sel) continue;
        _snprintf(Buf[n], 260, "%s%s%s", Ex->ZipInner, Ex->Entries[i].Utf8, IsDir(&Ex->Entries[i]) ? "/" : "");
        Ptrs[n] = Buf[n];
        n++;
    }
    return n;
}

static VOID Navigate(PCWSTR Path, BOOLEAN Remember);
static EXPLORER *NewExplorer(VOID);
static VOID OpenExplorer(EXPLORER *e, PCWSTR Path);

static VOID GateElevated(PVOID Ctx, BOOLEAN Allowed)
{
    Ex = Ctx;                               /* the window that asked */
    if (!Allowed) return;
    ShProfilesUnlocked = TRUE;
    Navigate(Ex->GatePath, Ex->GateRemember);
}

static VOID GateAnswer(PVOID Ctx, int Button)
{
    if (Button == 0) ShElevate("Computer", ShIcons.Pc, GateElevated, Ctx);
}

static VOID Navigate(PCWSTR Path, BOOLEAN Remember)
{
    /* C:\Garbage is shown by the Garbage Bin window, like Windows' $Recycle.Bin */
    if (ShIsInGarbage(Path)) { ShOpenWindow(&GarbageWindow); return; }
    if (Path[0] && Path[1] == ':' && (!Path[2] || (Path[2] == '\\' && !Path[3]))) {
        DRIVE *dr = FindDrive(Path[0]);
        HANDLE h;
        if (dr && dr->Kind != DRIVE_KIND_FIXED && !NT_SUCCESS(ZwOpenFile(&h, Path, FILE_DIRECTORY_FILE))) {
            CHAR m[160];
            _snprintf(m, sizeof(m), dr->Kind == DRIVE_KIND_CDROM ? "Please insert a disc into drive %c:." : "Please insert a disk into drive %c:.", (CHAR)dr->Letter);
            ShErrorBox(Ex->W, "Insert Disk", m);
            LoadDrives();
            ShInvalidateWindow(Ex->W);
            return;
        } else if (dr && dr->Kind != DRIVE_KIND_FIXED) ZwClose(h);
    }
    /* someone else's folder: "You don't currently have permission", like Windows */
    if (ShPathPrivate(Path) && !ShProfilesUnlocked && !ShElevated(Ex->W)) {
        wcsncpy(Ex->GatePath, Path, 259);
        Ex->GateRemember = Remember;
        static PCSTR const b[] = { "Continue", "Cancel" };
        static CHAR title[96];
        PCWSTR leaf = ShLeafName(Path);
        ShUtf16ToUtf8(title, sizeof(title), leaf, (ULONG)wcslen(leaf));
        ShMessageBox(Ex->W, title, "You don't currently have permission to access this folder.\n\n"
                     "Click Continue to get access with an administrator's permission.", MB_ICON_WARNING, b, 2, 0, 1, GateAnswer, Ex);
        return;
    }
    if (Remember) {
        Ex->FwdCount = 0;                           /* a new place: nothing to go Forward to */
        if (Ex->HistoryCount == ARRAYSIZE(Ex->History)) {
            memmove(Ex->History[0], Ex->History[1], sizeof(Ex->History[0]) * (ARRAYSIZE(Ex->History) - 1));
            Ex->HistoryCount--;
        }
        memcpy(Ex->History[Ex->HistoryCount++], Ex->CurPath, sizeof(Ex->CurPath));
    }
    SIZE_T n = MIN(wcslen(Path), (SIZE_T)ARRAYSIZE(Ex->CurPath) - 1);
    memmove(Ex->CurPath, Path, n * 2);
    Ex->CurPath[n] = 0;
    if (Remember) ShPlaySound(SND_NAVIGATE);
    Ex->Count = 0;                              /* nothing carries over from the last folder */
    Ex->Selected = Ex->Anchor = -1;
    Ex->CompSel = -1;
    Ex->Scroll = 0;
    Ex->Status[0] = 0;
    Ex->ShowSys = FALSE;
    Ex->AddrEditing = FALSE;
    {   /* picture folders open in Thumbnails, as XP's did (and leave it when you go elsewhere) */
        PCWSTR leaf = ShLeafName(Ex->CurPath);
        BOOLEAN pics = !_wcsicmp(leaf, L"My Pictures") || !_wcsicmp(leaf, L"Pictures") || !_wcsicmp(leaf, L"Sample Pictures");
        if (pics && (Ex->View == VIEW_ICONS)) Ex->View = VIEW_THUMBS;
        else if (!pics && Ex->View == VIEW_THUMBS) Ex->View = VIEW_ICONS;
    }
    Reload();
}

static VOID GoUp(VOID)
{
    if (!Ex->CurPath[0]) return;
    WCHAR p[260];
    memcpy(p, Ex->CurPath, sizeof(p));
    SIZE_T n = wcslen(p);
    if (n <= 3) { Navigate(L"", TRUE); return; }        /* "C:\" -> Computer */
    while (n && p[n - 1] != '\\') n--;
    if (n == 3) p[3] = 0;                             /* keep "C:\" */
    else p[n - 1] = 0;
    Navigate(p, TRUE);
}

static VOID GoBack(VOID)
{
    if (!Ex->HistoryCount) return;
    WCHAR p[260];
    memcpy(p, Ex->History[--Ex->HistoryCount], sizeof(p));
    if (Ex->FwdCount == ARRAYSIZE(Ex->Fwd)) { memmove(Ex->Fwd[0], Ex->Fwd[1], sizeof(Ex->Fwd[0]) * (ARRAYSIZE(Ex->Fwd) - 1)); Ex->FwdCount--; }
    memcpy(Ex->Fwd[Ex->FwdCount++], Ex->CurPath, sizeof(Ex->CurPath));
    Navigate(p, FALSE);
}

static VOID GoForward(VOID)
{
    if (!Ex->FwdCount) return;
    WCHAR p[260];
    memcpy(p, Ex->Fwd[--Ex->FwdCount], sizeof(p));
    if (Ex->HistoryCount == ARRAYSIZE(Ex->History)) { memmove(Ex->History[0], Ex->History[1], sizeof(Ex->History[0]) * (ARRAYSIZE(Ex->History) - 1)); Ex->HistoryCount--; }
    memcpy(Ex->History[Ex->HistoryCount++], Ex->CurPath, sizeof(Ex->CurPath));
    ULONG keep = Ex->FwdCount;
    Navigate(p, FALSE);
    Ex->FwdCount = keep;
}

/* ------------------------------------------------------------ actions */
static VOID SelectByName(PCWSTR Name)
{
    for (ULONG i = 0; i < Ex->Count; i++)
        if (!_wcsicmp(Ex->Entries[i].Name, Name)) { SelectOnly((LONG)i); break; }
}

static VOID BeginRename(VOID)
{
    if (Ex->Selected < 0 || !Ex->CurPath[0] || Ex->InZip) return;
    ENTRY *e = &Ex->Entries[Ex->Selected];
    SelectOnly(Ex->Selected);
    RtlUnicodeToAnsi(Ex->RenameBuf, sizeof(Ex->RenameBuf), e->Name, (ULONG)wcslen(e->Name));
    Ex->RenameLen = (ULONG)strlen(Ex->RenameBuf);
    /* "Report.txt": "Report" is selected, so typing replaces it and keeps ".txt" */
    Ex->RenameSel = Ex->RenameLen;
    if (!IsDir(e)) { PCHAR dot = strrchr(Ex->RenameBuf, '.'); if (dot && dot != Ex->RenameBuf) Ex->RenameSel = (ULONG)(dot - Ex->RenameBuf); }
    Ex->RenameCaret = Ex->RenameLen;
    Ex->Renaming = TRUE;
    ShInvalidateWindow(Ex->W);
}

static VOID CommitRename(VOID)
{
    Ex->Renaming = FALSE;
    if (Ex->Selected < 0 || !Ex->RenameLen) { ShInvalidateWindow(Ex->W); return; }
    WCHAR newName[128], old[260];
    RtlAnsiToUnicode(newName, ARRAYSIZE(newName), Ex->RenameBuf);
    if (!wcscmp(newName, Ex->Entries[Ex->Selected].Name)) { ShInvalidateWindow(Ex->W); return; }
    EntryPath((ULONG)Ex->Selected, old, ARRAYSIZE(old));
    NTSTATUS st = ShRenameItem(old, newName);
    if (st == STATUS_PENDING) { ShInvalidateWindow(Ex->W); return; }
    if (!NT_SUCCESS(st)) {
        CHAR m[300], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "Couldn't rename \"%s\" to \"%s\".\n\n%s", Ex->Entries[Ex->Selected].Utf8, Ex->RenameBuf, why);
        ShInvalidateWindow(Ex->W);
        ShErrorBox(Ex->W, "Rename", m);
        return;
    }
    Reload();
    SelectByName(newName);
    ShFilesChanged();
}

static VOID CreateItem(BOOLEAN Folder)
{
    if (!Ex->CurPath[0] || Ex->InZip) return;
    WCHAR name[64];
    if (!ShCreateNewItem(Ex->CurPath, Folder, name, ARRAYSIZE(name))) return;
    Reload();
    SelectByName(name);
    BeginRename();
}

static BOOLEAN ShiftHeld;                    /* Shift+Delete: skip the Garbage Bin */
static CHAR ZipDelNames[FO_MAX_ITEMS][260];
static PCSTR ZipDelPtrs[FO_MAX_ITEMS];
static ULONG ZipDelCount;
static WCHAR ZipDelFile[260];
static VOID ZipDeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) ZipJobDelete(ZipDelFile, ZipDelPtrs, ZipDelCount, NULL, NULL);
}

static VOID DeleteSelected(VOID)
{
    if (Ex->InZip) {
        ZipDelCount = ZipSelNames(ZipDelNames, ZipDelPtrs, FO_MAX_ITEMS);
        if (!ZipDelCount) return;
        wcscpy(ZipDelFile, Ex->ZipFile);
        static CHAR m[300];
        if (ZipDelCount == 1) _snprintf(m, sizeof(m), "Are you sure you want to permanently delete \"%s\" from this compressed folder?", Ex->Entries[Ex->Selected >= 0 ? Ex->Selected : 0].Utf8);
        else _snprintf(m, sizeof(m), "Are you sure you want to permanently delete these %u items from this compressed folder?", ZipDelCount);
        static PCSTR const yn[] = { "Yes", "No" };
        ShMessageBox(Ex->W, "Delete Multiple Items", m, MB_ICON_WARNING, yn, 2, 0, 1, ZipDeleteAnswer, NULL);
        return;
    }
    static WCHAR buf[FO_MAX_ITEMS][260];
    PCWSTR p[FO_MAX_ITEMS];
    ULONG n = SelPaths(buf, p, FO_MAX_ITEMS);
    if (n) ShConfirmDeleteEx(Ex->W, p, n, ShiftHeld);
}

static BOOLEAN OnCd(VOID)
{
    DRIVE *d = Ex->CurPath[0] ? FindDrive(Ex->CurPath[0]) : NULL;
    return d && d->Cd;
}

/* Copy in a compressed folder: the items are unpacked to a temporary folder, and those go on the clipboard */
static WCHAR ZipCopyDir[260];
static CHAR ZipCopyTop[FO_MAX_ITEMS][192];
static ULONG ZipCopyCount;
static VOID ZipCopyDone(PVOID Ctx, NTSTATUS St)
{
    EXPLORER *e = Ctx;
    if (!NT_SUCCESS(St)) return;
    static WCHAR paths[FO_MAX_ITEMS][260];
    PCWSTR p[FO_MAX_ITEMS];
    for (ULONG i = 0; i < ZipCopyCount; i++) {
        WCHAR leaf[192];
        ShUtf8ToUtf16(leaf, ARRAYSIZE(leaf), ZipCopyTop[i], (ULONG)strlen(ZipCopyTop[i]));
        ShJoinPath(paths[i], 260, ZipCopyDir, leaf);
        p[i] = paths[i];
    }
    ShFileClipboardSet(p, ZipCopyCount, FALSE);
    EXPLORER *keep = Ex;
    Ex = e;
    CHAR m[120];
    _snprintf(m, sizeof(m), "%u item%s ready to paste. Open a folder and choose Paste.", ZipCopyCount, ZipCopyCount == 1 ? " is" : "s are");
    SetStatus(m);
    ShInvalidateWindow(e->W);
    Ex = keep;
}

static VOID ClipSelected(BOOLEAN Cut)
{
    if (Ex->InZip) {
        if (Cut) { ShErrorBox(Ex->W, "ApexOS 2003", "Items in a compressed folder can't be cut. Use Copy, or Extract All."); return; }
        static CHAR names[FO_MAX_ITEMS][260];
        PCSTR p[FO_MAX_ITEMS];
        ULONG n = ZipSelNames(names, p, FO_MAX_ITEMS);
        if (!n) return;
        static ULONG serial;
        WCHAR sub[32];
        _snwprintf(sub, ARRAYSIZE(sub), L"Copy%u", ++serial % 64);
        if (!ShZipTempFolder(sub, ZipCopyDir, ARRAYSIZE(ZipCopyDir))) return;
        ZipCopyCount = 0;
        for (ULONG i = 0; i < Ex->Count && ZipCopyCount < FO_MAX_ITEMS; i++)
            if (Ex->Entries[i].Sel) strncpy(ZipCopyTop[ZipCopyCount++], Ex->Entries[i].Utf8, 191);
        ZipJobExtract(Ex->ZipFile, p, n, ZipCopyDir, Ex->ZipInner, TRUE, ZipCopyDone, Ex);
        return;
    }
    static WCHAR buf[FO_MAX_ITEMS][260];
    PCWSTR p[FO_MAX_ITEMS];
    ULONG n = SelPaths(buf, p, FO_MAX_ITEMS);
    if (!n) return;
    if (Cut && OnCd()) {
        ShErrorBox(Ex->W, "ApexOS 2003", "Items on a CD can't be moved, because the disc is read-only. Use Copy instead.");
        return;
    }
    ShFileClipboardSet(p, n, Cut);
    CHAR m[200];
    if (n == 1) _snprintf(m, sizeof(m), "\"%s\" is ready to %s. Open a folder and choose Paste.", Ex->Entries[Ex->Selected >= 0 ? Ex->Selected : 0].Utf8, Cut ? "move" : "copy");
    else _snprintf(m, sizeof(m), "%u items are ready to %s. Open a folder and choose Paste.", n, Cut ? "move" : "copy");
    SetStatus(m);
}

static VOID Paste(VOID)
{
    if (!Ex->CurPath[0] || !ShFileClipboardHas()) return;
    ShPasteFiles(Ex->CurPath);
}

/* "Extract..." on items in a compressed folder: to a folder the user picks */
static CHAR ZipXNames[FO_MAX_ITEMS][260];
static PCSTR ZipXPtrs[FO_MAX_ITEMS];
static ULONG ZipXCount;
static WCHAR ZipXFile[260], ZipXDest[260];
static CHAR ZipXStrip[260];
static VOID ZipXShow(PVOID Ctx, NTSTATUS St) { UNREFERENCED_PARAMETER(Ctx); if (NT_SUCCESS(St)) ExplorerOpenFolder(ZipXDest); }
static VOID ZipXAnswer(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    wcsncpy(ZipXDest, Path, 259);
    ZipJobExtract(ZipXFile, ZipXPtrs, ZipXCount, ZipXDest, ZipXStrip, TRUE, ZipXShow, NULL);
}
static VOID ZipExtractSelected(PSHWINDOW w)
{
    ZipXCount = ZipSelNames(ZipXNames, ZipXPtrs, FO_MAX_ITEMS);
    if (!ZipXCount) return;
    wcscpy(ZipXFile, Ex->ZipFile);
    strcpy(ZipXStrip, Ex->ZipInner);
    WCHAR d[260];
    wcsncpy(d, Ex->ZipFile, 259);
    d[259] = 0;
    SIZE_T n = wcslen(d);
    while (n && d[n - 1] != '\\') n--;
    if (n > 3) d[n - 1] = 0; else d[n] = 0;
    ShFolderDialog(w, "Extract to", d, "The items go into this folder", ZipXAnswer, NULL);
}

static VOID OpenEntry(LONG i)
{
    if (i < 0 || (ULONG)i >= Ex->Count) return;
    WCHAR p[260];
    EntryPath((ULONG)i, p, ARRAYSIZE(p));
    if (IsDir(&Ex->Entries[i]) || IsZipEntry(&Ex->Entries[i])) Navigate(p, TRUE);     /* a .zip opens as a folder */
    else ShOpenPath(Ex->W, p);
}

static VOID OpenSelected(VOID) { OpenEntry(Ex->Selected); }

static VOID OpenUserFolder(int i)
{
    if (i < 0 || i >= UF_COUNT) return;
    if (!UserPaths[i][0]) { ShErrorBox(Ex->W, "Computer", "Your folders are on drive C:, and this computer doesn't have one yet."); return; }
    Navigate(UserPaths[i], TRUE);
}

static VOID InitDiskThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    InitResult = IoInitializeDisk(InitDisk, NULL);
    InitRunning = FALSE;
    InitFinished = TRUE;
}

/* ------------------------------------------------------------ layout */
static RECT CmdRect(RECT c) { return MakeRect(c.left, c.top, c.right - c.left, CMD_H); }
/* the left: the Folders bar when it's on, else the Web View panel (when the window is wide enough) */
static LONG LeftW(RECT c) { return Ex->Folders ? NAV_W : c.right - c.left >= 560 ? WV_W : 0; }
static BOOLEAN WebView(RECT c) { return !Ex->Folders && LeftW(c) > 0; }
static RECT NavRect(RECT c) { return (RECT){ c.left, c.top + CMD_H, c.left + LeftW(c), c.bottom - STATUS_H }; }
static RECT ContentRect(RECT c) { LONG l = LeftW(c); return (RECT){ c.left + l + (l ? 4 : 0), c.top + CMD_H, c.right, c.bottom - STATUS_H }; }
static RECT DetailsRect(RECT c) { return (RECT){ c.left, c.bottom - STATUS_H, c.right, c.bottom - STATUS_H }; }
static RECT StatusRect(RECT c) { return (RECT){ c.left, c.bottom - STATUS_H, c.right, c.bottom }; }

/* the menu bar's titles */
static const PCSTR MenuNames[6] = { "File", "Edit", "View", "Favorites", "Tools", "Help" };
static RECT MenuRect(RECT c, int i)
{
    LONG x = c.left + 3;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, MenuNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MenuNames[i]) + 14, MENU_H - 2);
}

/* the Standard Buttons: Back (with its name), Forward, Up | Folders | Cut, Copy, Paste, Delete | Views */
static const struct { int Id; LONG W; PCSTR Label; } Tools[] = {
    { EL_BACK, 66, "Back" }, { EL_FWD, 34, NULL }, { 0, 9, NULL }, { EL_UP, 34, NULL }, { 0, 9, NULL },
    { EL_FOLDERS, 74, "Folders" }, { 0, 9, NULL }, { EL_CUT, 34, NULL }, { EL_COPY, 34, NULL }, { EL_PASTE, 34, NULL },
    { EL_DELETE, 34, NULL }, { 0, 9, NULL }, { EL_VIEW, 44, NULL }, { 0, 9, NULL }, { EL_EXTRACTALL, 104, "Extract all" },
};
static RECT CmdButton(RECT c, int Id)
{
    LONG x = c.left + 5;
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) {
        if (Tools[i].Id == Id && Id) return MakeRect(x, c.top + MENU_H + 3, Tools[i].W, TB_H - 6);
        x += Tools[i].W;
    }
    return MakeRect(0, 0, 0, 0);                    /* (New Folder, New File, Rename: in the File menu) */
}

static RECT AddrBarRect(RECT c) { return MakeRect(c.left, c.top + MENU_H + TB_H, c.right - c.left, ADDR_H); }
static RECT AddressRect(RECT c) { RECT a = AddrBarRect(c); return (RECT){ a.left + 60, a.top + 3, a.right - 52, a.bottom - 3 }; }
static RECT GoRect(RECT c) { RECT a = AddrBarRect(c); return (RECT){ a.right - 48, a.top + 3, a.right - 4, a.bottom - 3 }; }

/* the Folders bar: the user's folders, then Computer and its drives */
static ULONG NavCount(VOID) { return (UserOk ? UF_COUNT : 0) + 1 + DriveCount; }
static int NavUserFolder(ULONG i) { return UserOk && i < UF_COUNT ? (int)i : -1; }
static BOOLEAN NavIsComputer(ULONG i) { return i == (UserOk ? UF_COUNT : 0u); }
static LONG NavDrive(ULONG i) { ULONG base = (UserOk ? UF_COUNT : 0) + 1; return i >= base ? (LONG)(i - base) : -1; }
static RECT NavItemRect(RECT c, ULONG i)
{
    RECT n = NavRect(c);
    LONG y = n.top + 28;
    if (UserOk && i >= UF_COUNT) y += 6;
    return MakeRect(n.left + 4, y + (LONG)i * 20, NAV_W - 8, 19);
}
static RECT FoldersCloseRect(RECT c) { RECT n = NavRect(c); return MakeRect(n.right - 20, n.top + 4, 16, 14); }

/* My Computer: the drives and Control Panel as large icons, like Windows 2000 */
static LONG CompCols(RECT c) { RECT ct = ContentRect(c); return MAX(1, (ct.right - ct.left - 16) / CELL_W); }
static RECT UFolderTileRect(RECT c, ULONG i) { UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(i); return MakeRect(0, 0, 0, 0); }
static LONG DrivesTop(RECT c) { RECT ct = ContentRect(c); return ct.top + 8; }
static RECT TileRect(RECT c, ULONG i)            /* i == DriveCount: Control Panel */
{
    RECT ct = ContentRect(c);
    LONG cols = CompCols(c);
    return MakeRect(ct.left + 8 + (LONG)(i % cols) * CELL_W, DrivesTop(c) + (LONG)(i / cols) * CELL_H, CELL_W - 4, CELL_H - 4);
}
static RECT BlankTileRect(RECT c, ULONG i)
{
    RECT ct = ContentRect(c);
    LONG cols = CompCols(c), rows = ((LONG)DriveCount + 1 + cols - 1) / cols;
    return MakeRect(ct.left + 12, DrivesTop(c) + rows * CELL_H + 30 + (LONG)i * 80, ct.right - ct.left - 24, 70);
}
static RECT InitButtonRect(RECT c, ULONG i)
{
    RECT t = BlankTileRect(c, i);
    return MakeRect(t.right - 172, t.top + 21, 160, 28);
}

/* a folder's items: a grid of icons (or of thumbnails), or rows of details. Filmstrip: the picture
   selected, big, over a grid of small thumbnails. */
#define THUMB_SZ  96
#define FILM_SZ   72
static LONG CellW(VOID) { return Ex->View == VIEW_THUMBS ? THUMB_SZ + 28 : Ex->View == VIEW_FILMSTRIP ? FILM_SZ + 24 : CELL_W; }
static LONG CellH(VOID) { return Ex->View == VIEW_THUMBS ? THUMB_SZ + 34 : Ex->View == VIEW_FILMSTRIP ? FILM_SZ + 30 : CELL_H; }
static LONG FilmPreviewH(RECT c) { RECT ct = ContentRect(c); return MAX(120L, (ct.bottom - ct.top) - CellH() - 50); }
static LONG GridCols(RECT c) { RECT ct = ContentRect(c); return MAX(1, (ct.right - ct.left - 16) / CellW()); }
static LONG ListTop(RECT c) { RECT ct = ContentRect(c); return ct.top + (Ex->View == VIEW_DETAILS ? HDR_H : Ex->View == VIEW_FILMSTRIP ? FilmPreviewH(c) + 12 : 6); }
static LONG RowPitch(VOID) { return Ex->View == VIEW_DETAILS ? ROW_H : CellH(); }
static LONG VisibleRows(RECT c) { RECT ct = ContentRect(c); return MAX(1, (ct.bottom - ListTop(c)) / RowPitch()); }
static LONG TotalRows(RECT c) { return Ex->View == VIEW_DETAILS ? (LONG)Ex->Count : ((LONG)Ex->Count + GridCols(c) - 1) / GridCols(c); }
static RECT ItemRect(RECT c, LONG i)
{
    RECT ct = ContentRect(c);
    if (Ex->View == VIEW_DETAILS) return MakeRect(ct.left, ListTop(c) + (i - Ex->Scroll) * ROW_H, ct.right - ct.left - 8, ROW_H);
    LONG cols = GridCols(c);
    return MakeRect(ct.left + 8 + (i % cols) * CellW(), ListTop(c) + (i / cols - Ex->Scroll) * CellH(), CellW() - 4, CellH() - 4);
}

/* thumbnails, made one at a time (Tick) and kept for the folders looked at lately */
#define THUMB_CACHE 96
static struct { WCHAR Path[260]; LONG Size; PSURFACE S; BOOLEAN Failed; } Thumbs[THUMB_CACHE];
static ULONG ThumbNext;
static int ThumbFind(PCWSTR Path, LONG Size)
{
    for (int i = 0; i < THUMB_CACHE; i++) if (Thumbs[i].Size == Size && !_wcsicmp(Thumbs[i].Path, Path)) return i;
    return -1;
}
static BOOLEAN ThumbMake(PCWSTR Path, LONG Size)
{
    if (ThumbFind(Path, Size) >= 0) return FALSE;
    ULONG i = ThumbNext++ % THUMB_CACHE;
    if (Thumbs[i].S) GdiFreeSurface(Thumbs[i].S);
    wcsncpy(Thumbs[i].Path, Path, 259);
    Thumbs[i].Path[259] = 0;
    Thumbs[i].Size = Size;
    Thumbs[i].S = ShPictureThumbnail(Path, Size);
    Thumbs[i].Failed = !Thumbs[i].S;
    return TRUE;
}
static PSURFACE ThumbGet(PCWSTR Path, LONG Size) { int i = ThumbFind(Path, Size); return i >= 0 ? Thumbs[i].S : NULL; }

/* ------------------------------------------------------------ painting */
/* the name being typed: the selected part highlighted, the caret, scrolled so the caret shows */
static VOID DrawRenameText(PSURFACE s, LONG x, LONG y, LONG Width)
{
    LONG tw = FontMeasure(Apxw.FontUi, Ex->RenameBuf);
    LONG cx = FontMeasureN(Apxw.FontUi, Ex->RenameBuf, Ex->RenameSel ? Ex->RenameSel : Ex->RenameCaret);
    LONG off = tw <= Width || Ex->RenameSel ? 0 : MAX(0, MIN(cx - Width + 4, tw - Width));
    RECT clip = s->Clip, cl;
    IntersectRect(&cl, &clip, &(RECT){ x - 2, y - 15, x + Width + 2, y + 5 });
    GdiSetClip(s, &cl);
    if (Ex->RenameSel) {
        GdiFillRect(s, MakeRect(x - off, y - 13, cx, 17), ShColors.Accent);
        FontDrawN(s, Apxw.FontUi, x - off, y, Ex->RenameBuf, Ex->RenameSel, RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUi, x - off + cx, y, Ex->RenameBuf + Ex->RenameSel, RGB(0, 0, 0));
    } else {
        FontDraw(s, Apxw.FontUi, x - off, y, Ex->RenameBuf, RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(x - off + cx, y - 12, 1, 15), RGB(0, 0, 0));
    }
    GdiSetClip(s, &clip);
}

#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW RGB(128, 128, 128)
#define DARK   RGB(64, 64, 64)
static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}
static VOID Sunken2(PSURFACE s, RECT r) { Edge(s, r, SHADOW, RGB(255, 255, 255)); Edge(s, InflateRectR(r, -1), DARK, FACE); }
static VOID EtchedH(PSURFACE s, LONG x, LONG y, LONG w) { GdiFillRect(s, MakeRect(x, y, w, 1), SHADOW); GdiFillRect(s, MakeRect(x, y + 1, w, 1), RGB(255, 255, 255)); }
static VOID EtchedV(PSURFACE s, LONG x, LONG y, LONG h) { GdiFillRect(s, MakeRect(x, y, 1, h), SHADOW); GdiFillRect(s, MakeRect(x + 1, y, 1, h), RGB(255, 255, 255)); }

/* the toolbar's pictures, 16 x 16, in the 16 colours (greyed and embossed when the button can't be used) */
static VOID Px(PSURFACE s, LONG x, LONG y, LONG w, LONG h, ULONG Color, BOOLEAN En)
{
    if (!En) { GdiFillRect(s, MakeRect(x + 1, y + 1, w, h), RGB(255, 255, 255)); Color = SHADOW; }
    GdiFillRect(s, MakeRect(x, y, w, h), Color);
}
/* ApexOS 2003 (Kid's Toy): XP's toolbar pictures - round green buttons with white arrows, a folder with a green
   arrow out of it; grey when they can't be used */
static VOID LunaArrow(PSURFACE s, LONG cx, LONG cy, int Dir, ULONG c)      /* Dir: 0 left, 1 right, 2 up */
{
    for (LONG i = 0; i < 5; i++) {
        if (Dir == 2) GdiFillRect(s, MakeRect(cx - i, cy - 5 + i, 2 * i + 1, 1), c);
        else GdiFillRect(s, MakeRect(Dir == 0 ? cx - 5 + i : cx + 5 - i, cy - i, 1, 2 * i + 1), c);
    }
    if (Dir == 2) GdiFillRect(s, MakeRect(cx - 1, cy, 3, 6), c);
    else GdiFillRect(s, MakeRect(Dir == 0 ? cx : cx - 5, cy - 1, 6, 3), c);
}
static BOOLEAN LunaToolGlyph(PSURFACE s, int Id, LONG x, LONG y, BOOLEAN En)
{
    if (ShStyle != STYLE_LUNA) return FALSE;
    switch (Id) {
    case EL_BACK: case EL_FWD: case EL_GO: {
        RECT b = MakeRect(x - 3, y - 3, 22, 22);
        ULONG top = En ? RGB(130, 214, 106) : RGB(214, 214, 214), bot = En ? RGB(36, 140, 30) : RGB(160, 160, 160);
        GdiRoundRect(s, b, 11, top, bot);
        GdiRoundFrame(s, b, 11, En ? RGB(26, 110, 22) : RGB(150, 150, 150));
        LunaArrow(s, x + 8, y + 8, Id == EL_BACK ? 0 : 1, RGB(255, 255, 255));
        return TRUE;
    }
    case EL_UP:
        if (ShIcons.Folder16) GdiDrawImage(s, ShIcons.Folder16, x, y + 2, En ? 255 : 110);
        GdiRoundRect(s, MakeRect(x + 6, y - 3, 12, 12), 6, En ? RGB(130, 214, 106) : RGB(214, 214, 214), En ? RGB(36, 140, 30) : RGB(160, 160, 160));
        LunaArrow(s, x + 12, y + 2, 2, RGB(255, 255, 255));
        return TRUE;
    }
    return FALSE;
}

static VOID ToolGlyph(PSURFACE s, int Id, LONG x, LONG y, BOOLEAN En)
{
    if (LunaToolGlyph(s, Id, x, y, En)) return;
    switch (Id) {
    case EL_BACK: case EL_FWD: case EL_GO: {             /* a green arrow */
        BOOLEAN left = Id == EL_BACK;
        for (LONG i = 0; i < 7; i++) {
            LONG cx = left ? x + 1 + i : x + 14 - i;
            Px(s, cx, y + 8 - i, 1, 2 * i + 1, i == 6 ? RGB(0, 0, 0) : RGB(0, 128, 0), En);
        }
        Px(s, left ? x + 8 : x + 1, y + 5, 7, 7, RGB(0, 128, 0), En);
        if (En) { GdiFillRect(s, MakeRect(left ? x + 8 : x + 1, y + 5, 7, 2), RGB(0, 255, 0)); }
        break;
    }
    case EL_UP:                                         /* a folder with an arrow up out of it */
        Px(s, x + 1, y + 6, 14, 9, RGB(255, 255, 0), En);
        Px(s, x + 1, y + 4, 6, 2, RGB(255, 255, 0), En);
        if (En) { Edge(s, MakeRect(x + 1, y + 6, 14, 9), RGB(0, 0, 0), RGB(128, 128, 0)); }
        Px(s, x + 7, y + 1, 2, 11, RGB(0, 0, 0), En);
        for (LONG i = 0; i < 4; i++) Px(s, x + 7 - i, y + 1 + i, 2 * i + 2, 1, RGB(0, 0, 0), En);
        break;
    case EL_FOLDERS:
        if (ShIcons.Folder16 && En) GdiDrawImage(s, ShIcons.Folder16, x, y, 255);
        else Px(s, x + 1, y + 4, 14, 10, RGB(255, 255, 0), En);
        break;
    case EL_CUT:                                        /* scissors */
        for (LONG i = 0; i < 8; i++) { Px(s, x + 4 + i / 2, y + i, 1, 1, RGB(0, 0, 0), En); Px(s, x + 11 - i / 2, y + i, 1, 1, RGB(0, 0, 0), En); }
        Edge(s, MakeRect(x + 2, y + 9, 5, 5), En ? RGB(0, 0, 128) : SHADOW, En ? RGB(0, 0, 128) : SHADOW);
        Edge(s, MakeRect(x + 9, y + 9, 5, 5), En ? RGB(0, 0, 128) : SHADOW, En ? RGB(0, 0, 128) : SHADOW);
        break;
    case EL_COPY:                                       /* two pages */
        Px(s, x + 1, y + 1, 9, 11, RGB(0, 0, 0), En); Px(s, x + 2, y + 2, 7, 9, RGB(255, 255, 255), En);
        Px(s, x + 6, y + 5, 9, 11, RGB(0, 0, 0), En); Px(s, x + 7, y + 6, 7, 9, RGB(255, 255, 255), En);
        if (En) for (LONG k = 0; k < 3; k++) GdiFillRect(s, MakeRect(x + 8, y + 8 + k * 2, 5, 1), RGB(0, 0, 128));
        break;
    case EL_PASTE:                                      /* a clipboard and a page */
        Px(s, x + 1, y + 2, 10, 13, RGB(128, 128, 0), En);
        Px(s, x + 4, y + 1, 4, 3, RGB(0, 0, 0), En);
        Px(s, x + 6, y + 6, 9, 10, RGB(0, 0, 0), En); Px(s, x + 7, y + 7, 7, 8, RGB(255, 255, 255), En);
        break;
    case EL_DELETE:                                     /* a red cross */
        for (LONG i = 0; i < 11; i++) { Px(s, x + 2 + i, y + 2 + i, 2, 2, RGB(255, 0, 0), En); Px(s, x + 12 - i, y + 2 + i, 2, 2, RGB(255, 0, 0), En); }
        break;
    case EL_VIEW:                                       /* four little icons */
        for (int k = 0; k < 4; k++) {
            LONG ix = x + 1 + (k % 2) * 8, iy = y + 1 + (k / 2) * 8;
            Px(s, ix, iy, 6, 6, RGB(0, 0, 0), En);
            Px(s, ix + 1, iy + 1, 4, 4, k == 0 ? RGB(0, 0, 255) : k == 1 ? RGB(255, 255, 0) : k == 2 ? RGB(0, 128, 0) : RGB(255, 0, 0), En);
        }
        break;
    }
}

static BOOLEAN ToolEnabled(int Id)
{
    BOOLEAN inFolder = Ex->CurPath[0] != 0, sel = inFolder && SelCount() > 0;
    switch (Id) {
    case EL_BACK: return Ex->HistoryCount > 0;
    case EL_FWD: return Ex->FwdCount > 0;
    case EL_UP: return inFolder;
    case EL_CUT: return sel && !Ex->InZip && !OnCd();
    case EL_COPY: return sel;
    case EL_PASTE: return inFolder && !Ex->InZip && ShFileClipboardHas();
    case EL_DELETE: return sel;
    case EL_VIEW: return inFolder;
    case EL_EXTRACTALL: return Ex->InZip;
    default: return TRUE;
    }
}

static VOID PaintCmdBar(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT cb = CmdRect(c);
    GdiFillRect(s, cb, FACE);
    /* the menu bar, and the logo at its right end */
    for (int i = 0; i < 6; i++) {
        RECT m = MenuRect(c, i);
        if (w->Pressed == EL_MENU + i) Edge(s, m, SHADOW, RGB(255, 255, 255));
        else if (w->Hot == EL_MENU + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, MenuNames[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ MenuNames[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    RECT lg = MakeRect(c.right - 40, c.top, 40, MENU_H + TB_H);
    if (ShStyle != STYLE_LUNA) GdiFillRect(s, lg, RGB(0, 0, 0));      /* (ApexOS 2003: the logo on its own, no box) */
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(lg.left + 4, lg.top + (lg.bottom - lg.top - 32) / 2, 32, 32), 255);
    EtchedH(s, c.left, c.top + MENU_H - 1, c.right - c.left - 40);
    /* the Standard Buttons: flat, raised under the pointer, sunken when pressed */
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) {
        int id = Tools[i].Id;
        if (id == EL_EXTRACTALL && !Ex->InZip) continue;
        RECT r = CmdButton(c, id);
        if (!id) {
            LONG x = c.left + 5;
            for (ULONG k = 0; k < i; k++) x += Tools[k].W;
            EtchedV(s, x + 3, c.top + MENU_H + 5, TB_H - 10);
            continue;
        }
        BOOLEAN en = ToolEnabled(id), down = (id == EL_FOLDERS && Ex->Folders) || (en && w->Pressed == id);
        if (ShStyle == STYLE_LUNA && (down || (en && w->Hot == id))) {      /* XP: a soft rounded frame, no 3D edges */
            GdiRoundRect(s, r, 3, down ? RGB(225, 222, 208) : RGB(250, 250, 246), down ? RGB(236, 233, 216) : RGB(236, 233, 220));
            GdiRoundFrame(s, r, 3, RGB(170, 166, 150));
        } else if (down) {
            Edge(s, r, SHADOW, RGB(255, 255, 255));
            if (id == EL_FOLDERS && Ex->Folders && w->Pressed != id) for (LONG y = r.top + 1; y < r.bottom - 1; y++)
                for (LONG x = r.left + 1 + (y & 1); x < r.right - 1; x += 2) GdiFillRect(s, MakeRect(x, y, 1, 1), RGB(255, 255, 255));   /* a checked button's dither */
        } else if (en && w->Hot == id) Edge(s, r, RGB(255, 255, 255), SHADOW);
        LONG o = down ? 1 : 0, gx = Tools[i].Label ? r.left + 6 : r.left + (r.right - r.left - 16) / 2 - (id == EL_VIEW ? 5 : 0);
        ToolGlyph(s, id, gx + o, r.top + (r.bottom - r.top - 16) / 2 + o, en);
        if (Tools[i].Label) {
            if (en) FontDraw(s, Apxw.FontUi, gx + 22 + o, r.top + 20 + o, Tools[i].Label, RGB(0, 0, 0));
            else { FontDraw(s, Apxw.FontUi, gx + 23, r.top + 21, Tools[i].Label, RGB(255, 255, 255)); FontDraw(s, Apxw.FontUi, gx + 22, r.top + 20, Tools[i].Label, SHADOW); }
        }
        if (id == EL_BACK || id == EL_VIEW) {             /* the little drop-down arrow */
            LONG ax = r.right - 9 + o, ay = r.top + 14 + o;
            ULONG ac = en ? RGB(0, 0, 0) : SHADOW;
            GdiFillRect(s, MakeRect(ax, ay, 5, 1), ac); GdiFillRect(s, MakeRect(ax + 1, ay + 1, 3, 1), ac); GdiFillRect(s, MakeRect(ax + 2, ay + 2, 1, 1), ac);
        }
    }
    EtchedH(s, c.left, c.top + MENU_H + TB_H - 2, c.right - c.left);
    /* the Address bar: "Address", the box with the folder's icon and path, the drop-down arrow, Go */
    RECT ab = AddrBarRect(c);
    FontDraw(s, Apxw.FontUi, ab.left + 8, ab.top + 18, "Address", SHADOW);
    GdiFillRect(s, MakeRect(ab.left + 8, ab.top + 20, FontMeasure(Apxw.FontUi, "A"), 1), SHADOW);
    RECT a = AddressRect(c);
    GdiFillRect(s, a, RGB(255, 255, 255));
    Sunken2(s, a);
    int uf = Ex->CurPath[0] ? UserFolderOf(Ex->CurPath) : -1;
    PAPXIMAGE ic = uf >= 0 ? ShUserFolderIcon((ULONG)uf, FALSE) : Ex->CurPath[0] ? (!Ex->CurPath[3] && FindDrive(Ex->CurPath[0]) ? DriveIcon(FindDrive(Ex->CurPath[0]), FALSE) : ShIcons.Folder16) : ShIcons.Pc16;
    if (ic) GdiDrawImage(s, ic, a.left + 4, a.top + (a.bottom - a.top - 16) / 2, 255);
    RECT dd = MakeRect(a.right - 18, a.top + 2, 16, a.bottom - a.top - 4);
    ShDrawButton(s, dd, "", FALSE, FALSE);
    GdiFillRect(s, MakeRect(dd.left + 5, dd.top + 7, 7, 1), RGB(0, 0, 0)); GdiFillRect(s, MakeRect(dd.left + 6, dd.top + 8, 5, 1), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(dd.left + 7, dd.top + 9, 3, 1), RGB(0, 0, 0)); GdiFillRect(s, MakeRect(dd.left + 8, dd.top + 10, 1, 1), RGB(0, 0, 0));
    RECT tr = (RECT){ a.left + 24, a.top + 2, dd.left - 2, a.bottom - 2 };
    if (Ex->AddrEditing) ShEditPaintBare(s, tr, &Ex->Addr, ShIsActive(w), TRUE);
    else {
        CHAR b[300];
        if (!Ex->CurPath[0]) strcpy(b, "My Computer");
        else ShUtf16ToUtf8(b, sizeof(b), Ex->CurPath, (ULONG)wcslen(Ex->CurPath));
        RECT clip = s->Clip, ac;
        IntersectRect(&ac, &clip, &tr);
        GdiSetClip(s, &ac);
        LONG tw = FontMeasure(Apxw.FontUi, b), avail = tr.right - tr.left - 4;
        FontDraw(s, Apxw.FontUi, tw > avail ? tr.right - 4 - tw : tr.left + 2, a.top + 16, b, RGB(0, 0, 0));
        GdiSetClip(s, &clip);
    }
    RECT go = GoRect(c);
    if (w->Pressed == EL_GO) Edge(s, go, SHADOW, RGB(255, 255, 255));
    else if (w->Hot == EL_GO) Edge(s, go, RGB(255, 255, 255), SHADOW);
    ToolGlyph(s, EL_GO, go.left + 4, go.top + 2, TRUE);
    FontDraw(s, Apxw.FontUi, go.left + 23, go.top + 15, "Go", RGB(0, 0, 0));
}

/* the Folders bar: a "Folders" caption with its close box over a white list */
static VOID PaintNav(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT n = NavRect(c);
    GdiFillRect(s, n, FACE);
    FontDraw(s, Apxw.FontUi, n.left + 6, n.top + 16, "Folders", RGB(0, 0, 0));
    RECT x = FoldersCloseRect(c);
    if (w->Hot == EL_FOLDERSX) Edge(s, x, RGB(255, 255, 255), SHADOW);
    for (LONG i = 0; i < 6; i++) { GdiFillRect(s, MakeRect(x.left + 5 + i, x.top + 4 + i, 1, 1), RGB(0, 0, 0)); GdiFillRect(s, MakeRect(x.left + 10 - i, x.top + 4 + i, 1, 1), RGB(0, 0, 0)); }
    RECT list = (RECT){ n.left, n.top + 22, n.right, n.bottom };
    GdiFillRect(s, list, RGB(255, 255, 255));
    Sunken2(s, list);
    RECT clip = s->Clip, nc;
    IntersectRect(&nc, &clip, &(RECT){ list.left + 2, list.top + 2, list.right - 2, list.bottom - 2 });
    GdiSetClip(s, &nc);
    int curUf = Ex->CurPath[0] ? UserFolderOf(Ex->CurPath) : -1;
    for (ULONG i = 0; i < NavCount(); i++) {
        RECT r = NavItemRect(c, i);
        if (r.top > n.bottom) break;
        int uf = NavUserFolder(i);
        LONG dv = NavDrive(i);
        BOOLEAN current = uf >= 0 ? curUf == uf : NavIsComputer(i) ? Ex->CurPath[0] == 0
                        : (curUf < 0 && Ex->CurPath[0] && dv >= 0 && RtlUpcaseUnicodeChar(Ex->CurPath[0]) == Drives[dv].Letter);
        BOOLEAN drop = Ex->DropHot == (int)(EL_NAV + i);
        CHAR t[64];
        PAPXIMAGE icon;
        LONG indent = 0;
        if (uf >= 0) { strcpy(t, UserFolderTitles[uf]); icon = ShUserFolderIcon((ULONG)uf, FALSE); indent = 16; }
        else if (NavIsComputer(i)) { strcpy(t, "My Computer"); icon = ShIcons.Pc16; }
        else { DriveName(&Drives[dv], t, sizeof(t)); icon = DriveIcon(&Drives[dv], FALSE); indent = 16; }
        /* the tree's dotted lines */
        if (indent) for (LONG y = r.top; y < r.top + 10; y += 2) GdiFillRect(s, MakeRect(r.left + 9, y, 1, 1), SHADOW);
        if (indent) for (LONG xx = r.left + 9; xx < r.left + 9 + indent - 2; xx += 2) GdiFillRect(s, MakeRect(xx, r.top + 9, 1, 1), SHADOW);
        if (icon) GdiDrawImage(s, icon, r.left + 2 + indent, r.top + 1, 255);
        LONG tw = MIN(FontMeasure(Apxw.FontUi, t), r.right - r.left - 24 - indent);
        RECT tb = MakeRect(r.left + 20 + indent, r.top + 1, tw + 4, 17);
        if (current || drop) GdiFillRect(s, tb, ShY2kHot);
        FontDrawFit(s, Apxw.FontUi, tb.left + 2, r.top + 14, t, current || drop ? RGB(255, 255, 255) : RGB(0, 0, 0), r.right - r.left - 26 - indent);
        (void)w;
    }
    GdiSetClip(s, &clip);
}

/* a drive's space, as Windows 2000's Web View drew it: a pie, used in blue, free in magenta */
static VOID PaintPie(PSURFACE s, LONG cx, LONG cy, LONG R, ULONGLONG Used, ULONGLONG Total)
{
    /* the used part: clockwise from twelve o'clock to the angle A (1024 to a turn, as GdiSin counts) */
    LONG A = Total ? (LONG)(Used * 1024 / Total) : 0;
    LONG ex = GdiSin(A), ey = -GdiCos(A);
    for (LONG dy = -R; dy <= R; dy++)
        for (LONG dx = -R; dx <= R; dx++) {
            if (dx * dx + dy * dy > R * R) continue;
            BOOLEAN used;
            if (A >= 1024) used = TRUE;
            else if (A <= 512) used = dx >= 0 && (LONGLONG)dx * ey - (LONGLONG)dy * ex >= 0 && !(dx == 0 && dy > 0 && A < 512);
            else used = !(dx < 0 && (LONGLONG)ex * dy - (LONGLONG)ey * dx > 0);
            GdiFillRect(s, MakeRect(cx + dx, cy + dy, 1, 1), used ? RGB(0, 0, 255) : RGB(255, 0, 255));
        }
}

/* the Web View panel: the folder's name over a band of the Apex colours, then about the selection */
/* ------------------------------------------------------------ ApexOS 2003: XP's task pane */
enum { TK_NEWFOLDER = 1, TK_RENAME, TK_MOVE, TK_COPY, TK_DELETE, TK_SYSINFO, TK_ADDREMOVE, TK_SETTING, TK_COMPUTER, TK_DOCS,
       TK_PICS, TK_CPANEL, TK_UP, TK_NETWORK, TK_SHOWFILES, TK_EXTRACT };
static VOID TaskBoxHead(PSURFACE s, RECT r, PCSTR Title)
{
    RECT head = MakeRect(r.left, r.top, r.right - r.left, 25);
    GdiRoundRect(s, head, 5, RGB(255, 255, 255), RGB(198, 211, 247));
    GdiFillRect(s, MakeRect(head.left, head.bottom - 5, head.right - head.left, 5), RGB(198, 211, 247));
    FontDraw(s, Apxw.FontUiBold, head.left + 10, head.top + 17, Title, RGB(33, 93, 198));
    /* XP's round "collapse" button on the right */
    RECT b = MakeRect(head.right - 22, head.top + 4, 17, 17);
    GdiRoundRect(s, b, 8, RGB(255, 255, 255), RGB(214, 223, 247));
    GdiRoundFrame(s, b, 8, RGB(150, 170, 220));
    for (LONG k = 0; k < 2; k++)
        for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(b.left + 5 + i, b.top + 9 - i + k * 4 - 2, 7 - 2 * i, 1), RGB(33, 93, 198));
}
static LONG TaskBox(PSHWINDOW w, PSURFACE s, RECT n, LONG y, PCSTR Title, const UCHAR *Cmds, PCSTR const *Texts, PAPXIMAGE const *Icons, int Count)
{
    RECT r = MakeRect(n.left + 12, y, n.right - n.left - 24, 25 + 8 + Count * 20 + 4);
    GdiFillRect(s, MakeRect(r.left, r.top + 25, r.right - r.left, r.bottom - r.top - 25), RGB(214, 223, 247));
    GdiRoundFrame(s, MakeRect(r.left, r.top + 24, r.right - r.left, r.bottom - r.top - 24), 0, RGB(255, 255, 255));
    TaskBoxHead(s, r, Title);
    for (int k = 0; k < Count && Ex->TaskCount < 12; k++) {
        RECT l = MakeRect(r.left + 10, r.top + 31 + k * 20, r.right - r.left - 16, 19);
        int id = EL_TASK + Ex->TaskCount;
        BOOLEAN hot = w->Hot == id;
        if (Icons[k]) GdiDrawImageScaled(s, Icons[k], MakeRect(l.left, l.top + 1, 16, 16), 255);
        LONG tw = MIN(FontMeasure(Apxw.FontUi, Texts[k]), l.right - l.left - 22);
        FontDrawFit(s, Apxw.FontUi, l.left + 22, l.top + 13, Texts[k], hot ? RGB(66, 142, 255) : RGB(33, 93, 198), l.right - l.left - 22);
        if (hot) GdiFillRect(s, MakeRect(l.left + 22, l.top + 15, tw, 1), RGB(66, 142, 255));
        Ex->TaskRect[Ex->TaskCount] = MakeRect(l.left, l.top, 22 + tw + 2, l.bottom - l.top);
        Ex->TaskCmd[Ex->TaskCount++] = Cmds[k];
    }
    return r.bottom + 14;
}

static VOID PaintDetailsBody(PSHWINDOW w, PSURFACE s, LONG x, LONG y, LONG wd);
static VOID PaintTaskPane(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT n = NavRect(c);
    GdiGradientRect(s, n, RGB(123, 162, 231), RGB(99, 117, 214));
    RECT clip = s->Clip, nc;
    IntersectRect(&nc, &clip, &n);
    GdiSetClip(s, &nc);
    Ex->LinkRect = MakeRect(0, 0, 0, 0);
    Ex->TaskCount = 0;
    LONG y = n.top + 12;
    ULONG nsel = Ex->CurPath[0] ? SelCount() : 0;
    UCHAR cm[6]; PCSTR tx[6]; PAPXIMAGE ic[6]; int k = 0;
    if (!Ex->CurPath[0]) {
        cm[k] = TK_SYSINFO; tx[k] = "View system information"; ic[k++] = ShIcons.System16;
        cm[k] = TK_ADDREMOVE; tx[k] = "Add or remove programs"; ic[k++] = ShIcons.Setup16;
        cm[k] = TK_SETTING; tx[k] = "Change a setting"; ic[k++] = ShIcons.CPanel16;
        y = TaskBox(w, s, n, y, "System Tasks", cm, tx, ic, k);
        k = 0;
        cm[k] = TK_NETWORK; tx[k] = "My Network Places"; ic[k++] = ShIcons.Network16;
        cm[k] = TK_DOCS; tx[k] = "My Documents"; ic[k++] = ShIcons.FDocuments16;
        cm[k] = TK_CPANEL; tx[k] = "Control Panel"; ic[k++] = ShIcons.CPanel16;
        y = TaskBox(w, s, n, y, "Other Places", cm, tx, ic, k);
    } else {
        if (Ex->SysHidden) { cm[k] = TK_SHOWFILES; tx[k] = "Show the contents of this folder"; ic[k++] = ShIcons.Folder16; }
        if (Ex->InZip) { cm[k] = TK_EXTRACT; tx[k] = "Extract all files"; ic[k++] = ShIcons.Zip16; }
        if (nsel == 0 && !Ex->InZip) { cm[k] = TK_NEWFOLDER; tx[k] = "Make a new folder"; ic[k++] = ShIcons.Folder16; }
        if (nsel >= 1) {
            BOOLEAN one = nsel == 1, dir = one && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count && IsDir(&Ex->Entries[Ex->Selected]);
            if (one) { cm[k] = TK_RENAME; tx[k] = dir ? "Rename this folder" : "Rename this file"; ic[k++] = ShIcons.Doc16; }
            cm[k] = TK_MOVE; tx[k] = one ? (dir ? "Move this folder" : "Move this file") : "Move the selected items"; ic[k++] = ShIcons.Folder16;
            cm[k] = TK_COPY; tx[k] = one ? (dir ? "Copy this folder" : "Copy this file") : "Copy the selected items"; ic[k++] = ShIcons.Copy16;
            cm[k] = TK_DELETE; tx[k] = one ? (dir ? "Delete this folder" : "Delete this file") : "Delete the selected items"; ic[k++] = ShIcons.Garbage16;
        }
        if (k) y = TaskBox(w, s, n, y, nsel ? "File and Folder Tasks" : Ex->InZip ? "Folder Tasks" : "File and Folder Tasks", cm, tx, ic, k);
        k = 0;
        cm[k] = TK_UP; tx[k] = "Parent folder"; ic[k++] = ShIcons.Folder16;
        cm[k] = TK_DOCS; tx[k] = "My Documents"; ic[k++] = ShIcons.FDocuments16;
        cm[k] = TK_PICS; tx[k] = "My Pictures"; ic[k++] = ShIcons.FPictures16;
        cm[k] = TK_COMPUTER; tx[k] = "My Computer"; ic[k++] = ShIcons.Pc16;
        y = TaskBox(w, s, n, y, "Other Places", cm, tx, ic, k);
    }
    /* Details: what's picked, or the folder */
    RECT r = MakeRect(n.left + 12, y, n.right - n.left - 24, MAX(60, n.bottom - y - 12));
    GdiFillRect(s, MakeRect(r.left, r.top + 25, r.right - r.left, r.bottom - r.top - 25), RGB(214, 223, 247));
    TaskBoxHead(s, r, "Details");
    RECT inner = MakeRect(r.left, r.top + 25, r.right - r.left, r.bottom - r.top - 25), ic2;
    if (IntersectRect(&ic2, &nc, &inner)) { GdiSetClip(s, &ic2); PaintDetailsBody(w, s, r.left + 10, r.top + 44, r.right - r.left - 20); }
    GdiSetClip(s, &clip);
}

static VOID DoTask(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case TK_NEWFOLDER: CreateItem(TRUE); break;
    case TK_RENAME: BeginRename(); break;
    case TK_MOVE: ClipSelected(TRUE); break;
    case TK_COPY: ClipSelected(FALSE); break;
    case TK_DELETE: DeleteSelected(); break;
    case TK_SYSINFO: ShLaunch("msinfo32.exe"); break;
    case TK_ADDREMOVE: ShLaunch("appwiz.cpl"); break;
    case TK_SETTING: case TK_CPANEL: ShOpenWindow(&ControlPanelWindow); break;
    case TK_COMPUTER: Navigate(L"", TRUE); break;
    case TK_DOCS: OpenUserFolder(2); break;
    case TK_PICS: OpenUserFolder(4); break;
    case TK_UP: GoUp(); break;
    case TK_NETWORK: ShLaunch("ncpa.cpl"); break;
    case TK_SHOWFILES: Ex->ShowSys = TRUE; Reload(); break;
    case TK_EXTRACT: if (Ex->InZip) ShExtractAllPrompt(w, Ex->ZipFile); break;
    }
}

static __attribute__((unused)) VOID PaintWebView(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT n = NavRect(c);
    GdiFillRect(s, n, RGB(255, 255, 255));
    RECT clip = s->Clip, nc;
    IntersectRect(&nc, &clip, &n);
    GdiSetClip(s, &nc);
    Ex->LinkRect = MakeRect(0, 0, 0, 0);
    LONG x = n.left + 14, wd = n.right - n.left - 26, y = n.top + 16;
    int uf = Ex->CurPath[0] ? UserFolderOf(Ex->CurPath) : -1;
    PAPXIMAGE big = !Ex->CurPath[0] ? ShIcons.Pc : uf >= 0 ? ShUserFolderIcon((ULONG)uf, TRUE)
                  : !Ex->CurPath[3] && FindDrive(Ex->CurPath[0]) ? DriveIcon(FindDrive(Ex->CurPath[0]), TRUE) : ShIcons.Folder;
    if (big) GdiDrawImageScaled(s, big, MakeRect(x, y, 32, 32), 255);
    y = ShDrawWrapped(s, Apxw.FontDisplay, x, y + 62, wd, Ex->TitleBuf, RGB(0, 0, 0), 3) + 6;
    static const ULONG band[4] = { RGB(255, 0, 0), RGB(0, 128, 0), RGB(0, 0, 255), RGB(255, 255, 0) };
    for (int k = 0; k < 4; k++) GdiFillRect(s, MakeRect(x + k * wd / 4, y, wd / 4 + (k == 3 ? wd % 4 : 0), 3), band[k]);
    y += 26;
    PaintDetailsBody(w, s, x, y, wd);
    GdiSetClip(s, &clip);
}

static VOID PaintDetailsBody(PSHWINDOW w, PSURFACE s, LONG x, LONG y, LONG wd)
{
    CHAR b[200], t1[32], t2[32];
    ULONG nsel = Ex->CurPath[0] ? SelCount() : 0;
    if (Ex->SysHidden && 0) {
        y = ShDrawWrapped(s, Apxw.FontUiBold, x, y, wd, "These files are hidden.", RGB(0, 0, 0), 2) + 10;
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, "This folder contains files that keep your system working properly. "
                          "You should not modify its contents.", RGB(0, 0, 0), 8) + 14;
        LONG lw = FontDraw(s, Apxw.FontUi, x, y, "Show Files", w->Hot == EL_SHOWFILES ? RGB(255, 0, 0) : RGB(0, 0, 255));
        GdiFillRect(s, MakeRect(x, y + 2, lw, 1), w->Hot == EL_SHOWFILES ? RGB(255, 0, 0) : RGB(0, 0, 255));
        Ex->LinkRect = MakeRect(x - 2, y - 14, lw + 4, 20);
    } else if (!Ex->CurPath[0] && Ex->CompSel >= 100 && (ULONG)(Ex->CompSel - 100) < DriveCount) {
        DRIVE *d = &Drives[Ex->CompSel - 100];
        DriveName(d, b, sizeof(b));
        y = ShDrawWrapped(s, Apxw.FontUiBold, x, y, wd, b, RGB(0, 0, 0), 2) + 4;
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, d->Kind == DRIVE_KIND_CDROM ? "Compact Disc" : d->Kind == DRIVE_KIND_FLOPPY ? "3\xC2\xBD Inch Floppy Disk"
                          : d->Kind == DRIVE_KIND_REMOVABLE ? "Removable Disk" : "Local Disk", RGB(0, 0, 0), 1) + 12;
        if (d->Total && !d->Empty) {
            ShFormatSize(t1, sizeof(t1), d->Total);
            _snprintf(b, sizeof(b), "Capacity: %s", t1);
            y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 1) + 14;
            PaintPie(s, x + 40, y + 32, 34, d->Total - d->Free, d->Total);
            y += 80;
            ShFormatSize(t1, sizeof(t1), d->Total - d->Free);
            ShFormatSize(t2, sizeof(t2), d->Free);
            GdiFillRect(s, MakeRect(x, y - 9, 10, 10), RGB(0, 0, 255)); Edge(s, MakeRect(x, y - 9, 10, 10), RGB(0, 0, 0), RGB(0, 0, 0));
            _snprintf(b, sizeof(b), "Used: %s", t1);
            FontDraw(s, Apxw.FontUi, x + 16, y, b, RGB(0, 0, 0));
            y += 18;
            GdiFillRect(s, MakeRect(x, y - 9, 10, 10), RGB(255, 0, 255)); Edge(s, MakeRect(x, y - 9, 10, 10), RGB(0, 0, 0), RGB(0, 0, 0));
            _snprintf(b, sizeof(b), "Free: %s", t2);
            FontDraw(s, Apxw.FontUi, x + 16, y, b, RGB(0, 0, 0));
        } else ShDrawWrapped(s, Apxw.FontUi, x, y, wd, d->Empty ? "The drive is empty." : "Double-click to open it.", RGB(0, 0, 0), 2);
    } else if (!Ex->CurPath[0]) {
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, "Select an item to view its description.", RGB(0, 0, 0), 3) + 14;
        ShDrawWrapped(s, Apxw.FontUi, x, y, wd, "Displays the files and folders on your computer.", RGB(0, 0, 0), 3);
    } else if (nsel > 1) {
        ULONGLONG total = 0;
        for (ULONG i = 0; i < Ex->Count; i++) if (Ex->Entries[i].Sel && !IsDir(&Ex->Entries[i])) total += Ex->Entries[i].Size;
        _snprintf(b, sizeof(b), "%u items selected.", nsel);
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 2) + 8;
        ShFormatSize(t1, sizeof(t1), total);
        _snprintf(b, sizeof(b), "Total File Size: %s", t1);
        ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 2);
    } else if (nsel == 1 && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) {
        ENTRY *e = &Ex->Entries[Ex->Selected];
        y = ShDrawWrapped(s, Apxw.FontUiBold, x, y, wd, e->Utf8, RGB(0, 0, 0), 3) + 4;
        TypeName(e, b, sizeof(b));
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 2) + 12;
        ShFormatTime(t1, sizeof(t1), e->Mtime);
        _snprintf(b, sizeof(b), "Modified: %s", t1);
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 2) + 8;
        if (!IsDir(e)) {
            ShFormatSize(t1, sizeof(t1), e->Size);
            _snprintf(b, sizeof(b), "Size: %s", t1);
            y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 1) + 8;
        }
        if (e->Attr & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) {
            _snprintf(b, sizeof(b), "Attributes: %s%s%s", e->Attr & FILE_ATTRIBUTE_HIDDEN ? "Hidden" : "",
                      (e->Attr & FILE_ATTRIBUTE_HIDDEN) && (e->Attr & FILE_ATTRIBUTE_SYSTEM) ? ", " : "", e->Attr & FILE_ATTRIBUTE_SYSTEM ? "System" : "");
            y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, b, RGB(0, 0, 0), 1) + 8;
        }
        for (int i = 0; i < 3 && Ex->Preview[i][0]; i++) y = ShDrawWrapped(s, Apxw.FontSmall, x, y + 2, wd, Ex->Preview[i], SHADOW, 1);
    } else {
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, "Select an item to view its description.", RGB(0, 0, 0), 3) + 14;
        if (Ex->CurVolumeInfo[0]) ShDrawWrapped(s, Apxw.FontSmall, x, y, wd, Ex->CurVolumeInfo, SHADOW, 3);
    }
}

static VOID PaintCapacityBar(PSURFACE s, RECT r, ULONGLONG Used, ULONGLONG Total)
{
    GdiGradientRect(s, r, RGB(230, 230, 230), RGB(245, 245, 245));
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), RGB(188, 188, 188));
    LONG fill = Total ? (LONG)(Used * (ULONGLONG)(r.right - r.left - 2) / Total) : 0;
    BOOLEAN low = Total && Used * 10 > Total * 9;
    if (fill > 0)
        GdiGradientRect(s, MakeRect(r.left + 1, r.top + 1, fill, r.bottom - r.top - 2),
                        low ? RGB(255, 120, 110) : ShMix(ShColors.Accent, RGB(255, 255, 255), 90),
                        low ? RGB(200, 30, 20) : ShMix(ShColors.Accent, RGB(0, 0, 0), 30));
    GdiRoundFrame(s, r, 1, RGB(160, 170, 180));
}

static VOID SectionTitle(PSURFACE s, RECT ct, LONG y, PCSTR Text)
{
    FontDraw(s, Apxw.FontUiBold, ct.left + 14, y, Text, ShColors.Heading);
    LONG tw = FontMeasure(Apxw.FontUiBold, Text);
    GdiFillRect(s, MakeRect(ct.left + 24 + tw, y - 6, ct.right - ct.left - 40 - tw, 1), RGB(214, 224, 236));
}

static VOID IconLabel(PSURFACE s, RECT r, LONG y, PCSTR Text, ULONG Color);
static VOID PaintComputer(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT ct = ContentRect(c);
    CHAR b[160], t1[32];
    if (!DriveCount && !BlankCount)
        FontDraw(s, Apxw.FontUi, ct.left + 14, DrivesTop(c) + 16,
                 KeHasBootOption("/NODISK") ? "Disk drivers are turned off by the boot menu option." : "No drives found.", SHADOW);
    for (ULONG i = 0; i <= DriveCount; i++) {          /* the drives, then Control Panel */
        RECT r = TileRect(c, i);
        BOOLEAN sel = Ex->CompSel == (int)(100 + i), drop = i < DriveCount && Ex->DropHot == (int)(EL_TILE + i);
        PAPXIMAGE ic = i < DriveCount ? DriveIcon(&Drives[i], TRUE) : ShIcons.CPanel;
        RECT ir = MakeRect(r.left + (r.right - r.left - 32) / 2, r.top + 6, 32, 32);
        if (ic) GdiDrawImageScaled(s, ic, ir, 255);
        if (sel || drop) for (LONG y = ir.top; y < ir.bottom; y++) for (LONG x = ir.left + (y & 1); x < ir.right; x += 2) GdiFillRect(s, MakeRect(x, y, 1, 1), ShY2kHot);
        if (i < DriveCount) DriveName(&Drives[i], b, sizeof(b)); else strcpy(b, "Control Panel");
        LONG tw = MIN(FontMeasure(Apxw.FontUi, b), r.right - r.left - 4);
        if (sel || drop) GdiFillRect(s, MakeRect(r.left + (r.right - r.left - tw) / 2 - 2, r.top + 42, tw + 4, tw < r.right - r.left - 8 ? 17 : 32), ShY2kHot);
        IconLabel(s, r, r.top + 55, b, sel || drop ? RGB(255, 255, 255) : RGB(0, 0, 0));
        (void)w; (void)t1;
    }
    if (BlankCount) {
        RECT first = BlankTileRect(c, 0);
        FontDraw(s, Apxw.FontUiBold, ct.left + 14, first.top - 10, "Disks that need setting up", ShColors.Heading);
    }
    for (ULONG i = 0; i < BlankCount; i++) {
        RECT r = BlankTileRect(c, i);
        GdiFillRect(s, r, RGB(255, 255, 225));
        Edge(s, r, RGB(0, 0, 0), RGB(0, 0, 0));
        GdiDrawImage(s, ShIcons.Hdd, r.left + 8, r.top + 10, 255);
        ShFormatSize(t1, sizeof(t1), Blank[i].SizeBytes);
        _snprintf(b, sizeof(b), "Disk %u  \xC2\xB7  %s  \xC2\xB7  %s", Blank[i].Number, Blank[i].Model, t1);
        FontDrawFit(s, Apxw.FontUiBold, r.left + 64, r.top + 24, b, RGB(70, 50, 10), r.right - r.left - 250);
        FontDrawFit(s, Apxw.FontSmall, r.left + 64, r.top + 44,
                    InitRunning && InitDisk == Blank[i].Number ? "Setting up... this takes a few seconds."
                    : "Empty. Set it up as drive C: (FAT32) to store folders and files.",
                    RGB(120, 96, 40), r.right - r.left - 250);
        if (!InitRunning)
            ShDrawButton(s, InitButtonRect(c, i), "Set up as C: (FAT32)", w->Hot == (int)(EL_INIT + i),
                         w->Pressed == (int)(EL_INIT + i));
    }
}

/* a label under an icon: two lines at most, the second cut with "..." */
static VOID IconLabel(PSURFACE s, RECT r, LONG y, PCSTR Text, ULONG Color)
{
    LONG maxw = r.right - r.left - 6;
    PCSTR p = Text;
    for (int line = 0; line < 2 && *p; line++) {
        CHAR l[96];
        ULONG n = 0, cut = 0;
        while (p[n] && n < sizeof(l) - 4) {
            l[n] = p[n];
            l[n + 1] = 0;
            if (FontMeasure(Apxw.FontUi, l) > maxw) break;
            if (p[n] == ' ' || p[n] == '-' || p[n] == '_' || p[n] == '.') cut = n + 1;
            n++;
        }
        if (p[n] && line == 0 && cut) n = cut;           /* break at a space when it can */
        l[n] = 0;
        if (p[n] && line == 1) {                          /* the rest doesn't fit: ... */
            while (n && FontMeasure(Apxw.FontUi, l) + FontMeasure(Apxw.FontUi, "...") > maxw) l[--n] = 0;
            strcat(l, "...");
        }
        LONG tw = FontMeasure(Apxw.FontUi, l);
        FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, y + line * 15, l, Color);
        p += n;
        while (*p == ' ') p++;
    }
}

static VOID PaintItems(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT ct = ContentRect(c);
    LONG width = ct.right - ct.left - 8;
    LONG colSize = 76, colType = width >= 400 ? 118 : 0, colDate = width >= 540 ? 142 : 0;
    LONG xName = ct.left + 8, xDate = ct.left + width - colSize - colType - colDate;
    LONG xType = xDate + colDate, xSize = xType + colType;
    if (Ex->View == VIEW_DETAILS) {
        LONG cuts[5] = { ct.left, colDate ? xDate - 6 : colType ? xType - 6 : xSize - 6, colType ? xType - 6 : xSize - 6, xSize - 6, ct.right };
        for (int k = 0; k < 4; k++) if (cuts[k + 1] > cuts[k]) { RECT hb = MakeRect(cuts[k], ct.top, cuts[k + 1] - cuts[k], HDR_H); GdiFillRect(s, hb, FACE); Edge(s, hb, RGB(255, 255, 255), SHADOW); }
        FontDraw(s, Ex->SortBy == SORT_NAME ? Apxw.FontUiBold : Apxw.FontUi, xName + 22, ct.top + 15, "Name", RGB(0, 0, 0));
        if (colDate) FontDraw(s, Ex->SortBy == SORT_DATE ? Apxw.FontUiBold : Apxw.FontUi, xDate, ct.top + 15, "Date modified", RGB(0, 0, 0));
        if (colType) FontDraw(s, Ex->SortBy == SORT_TYPE ? Apxw.FontUiBold : Apxw.FontUi, xType, ct.top + 15, "Type", RGB(0, 0, 0));
        FontDraw(s, Ex->SortBy == SORT_SIZE ? Apxw.FontUiBold : Apxw.FontUi, xSize, ct.top + 15, "Size", RGB(0, 0, 0));

    }
    RECT clip = s->Clip, lc;
    IntersectRect(&lc, &clip, &(RECT){ ct.left, ListTop(c), ct.right, ct.bottom });
    GdiSetClip(s, &lc);
    if (!Ex->Count && Ex->SysHidden && !WebView(c)) {
        /* no Web View to say so: the content area tells */
        LONG y = ShDrawWrapped(s, Apxw.FontUiBold, ct.left + 20, ListTop(c) + 30, ct.right - ct.left - 40, "These files are hidden.", RGB(0, 0, 0), 2) + 8;
        y = ShDrawWrapped(s, Apxw.FontUi, ct.left + 20, y, ct.right - ct.left - 40, "This folder contains files that keep your system working properly. "
                          "You should not modify its contents.", RGB(0, 0, 0), 4) + 14;
        LONG lw = FontDraw(s, Apxw.FontUi, ct.left + 20, y, "Show Files", w->Hot == EL_SHOWFILES ? RGB(255, 0, 0) : RGB(0, 0, 255));
        GdiFillRect(s, MakeRect(ct.left + 20, y + 2, lw, 1), w->Hot == EL_SHOWFILES ? RGB(255, 0, 0) : RGB(0, 0, 255));
        Ex->LinkRect = MakeRect(ct.left + 18, y - 14, lw + 4, 20);
    } else if (!Ex->Count && !Ex->SysHidden)
        FontDraw(s, Apxw.FontUi, xName + 22, ListTop(c) + 24, "This folder is empty.", SHADOW);
    LONG rows = VisibleRows(c), cols = Ex->View == VIEW_DETAILS ? 1 : GridCols(c);
    CHAR b[64];
    if (Ex->View == VIEW_FILMSTRIP) {                     /* the picture selected, big */
        RECT pv = MakeRect(ct.left + 8, ct.top + 8, ct.right - ct.left - 16, FilmPreviewH(c) - 4);
        GdiFillRect(s, pv, RGB(255, 255, 255));
        GdiRoundFrame(s, pv, 0, RGB(208, 214, 226));
        LONG big = MIN(pv.right - pv.left - 16, pv.bottom - pv.top - 16);
        PSURFACE ps = NULL;
        if (Ex->Selected >= 0 && Ex->Selected < (LONG)Ex->Count && ShIsPictureFileName(Ex->Entries[Ex->Selected].Name) && big > 16) {
            WCHAR pf[260];
            EntryPath((ULONG)Ex->Selected, pf, ARRAYSIZE(pf));
            ps = ThumbGet(pf, big);
        }
        if (ps) GdiBlit(s, (pv.left + pv.right - ps->Width) / 2, (pv.top + pv.bottom - ps->Height) / 2, ps);
        else {
            PCSTR t = Ex->Selected >= 0 ? "" : "Click a picture to see it here.";
            FontDraw(s, Apxw.FontUi, (pv.left + pv.right - FontMeasure(Apxw.FontUi, t)) / 2, (pv.top + pv.bottom) / 2, t, SHADOW);
        }
    }
    for (LONG i = Ex->Scroll * cols; i < (LONG)Ex->Count && i < (Ex->Scroll + rows + 1) * cols; i++) {
        ENTRY *e = &Ex->Entries[i];
        RECT r = ItemRect(c, i);
        BOOLEAN sel = e->Sel, hot = w->Hot == EL_ITEM + i && !ShFileDragging(), drop = Ex->DropHot == EL_ITEM + i;
        ShDrawSelection(s, r, sel || drop, hot);
        if (drop) GdiRoundFrame(s, r, 2, ShColors.Accent);
        else if (i == Ex->Selected && !sel) GdiRoundFrame(s, r, 2, ShMix(ShColors.Accent, RGB(255, 255, 255), 120));
        WCHAR full[260];
        EntryPath((ULONG)i, full, ARRAYSIZE(full));
        ULONG alpha = ShFileClipboardIsCut(full) || (e->Attr & FILE_ATTRIBUTE_HIDDEN) ? 110 : 255;   /* cut and hidden items look faded */
        if (Ex->View == VIEW_DETAILS) {
            RECT ir = MakeRect(xName, r.top + 3, 16, 16);
            GdiDrawImage(s, IconFor(e, FALSE), xName, r.top + 3, alpha);
            if (e->Shortcut) ShDrawShortcutArrow(s, ir);
            if (i == Ex->Selected && Ex->Renaming) {
                RECT ed = MakeRect(xName + 20, r.top + 1, xDate - xName - 30, ROW_H - 2);
                GdiFillRect(s, ed, RGB(255, 255, 255));
                GdiRoundFrame(s, ed, 1, ShColors.SelBorder);
                DrawRenameText(s, ed.left + 4, r.top + 16, ed.right - ed.left - 8);
            } else FontDrawFit(s, Apxw.FontUi, xName + 22, r.top + 16, e->Utf8, RGB(16, 24, 34), xDate - xName - 32);
            if (colDate) { ShFormatTime(b, sizeof(b), e->Mtime); FontDraw(s, Apxw.FontUi, xDate, r.top + 16, b, RGB(110, 120, 132)); }
            if (colType) { TypeName(e, b, sizeof(b)); FontDrawFit(s, Apxw.FontUi, xType, r.top + 16, b, RGB(110, 120, 132), colType - 8); }
            if (!IsDir(e)) {
                ShFormatSize(b, sizeof(b), e->Size);
                LONG sw = FontMeasure(Apxw.FontUi, b);
                FontDraw(s, Apxw.FontUi, xSize + colSize - 8 - sw, r.top + 16, b, RGB(110, 120, 132));
            }
        } else if (Ex->View == VIEW_THUMBS || Ex->View == VIEW_FILMSTRIP) {
            LONG sz = Ex->View == VIEW_THUMBS ? THUMB_SZ : FILM_SZ;
            RECT box = MakeRect(r.left + (r.right - r.left - sz - 6) / 2, r.top + 4, sz + 6, sz + 6);
            GdiFillRect(s, box, RGB(255, 255, 255));
            GdiRoundFrame(s, box, 0, sel ? ShColors.Accent : RGB(208, 214, 226));
            PSURFACE th = ShIsPictureFileName(e->Name) ? ThumbGet(full, sz) : NULL;
            if (th) GdiBlit(s, box.left + 3 + (sz - th->Width) / 2, box.top + 3 + (sz - th->Height) / 2, th);
            else {
                PAPXIMAGE icon = IconFor(e, TRUE);
                RECT ir = MakeRect(box.left + 3 + (sz - ICON_SZ) / 2, box.top + 3 + (sz - ICON_SZ) / 2, ICON_SZ, ICON_SZ);
                if (icon) GdiDrawImageScaled(s, icon, ir, alpha);
                if (e->Shortcut) ShDrawShortcutArrow(s, ir);
            }
            IconLabel(s, r, box.bottom + 16, e->Utf8, RGB(16, 24, 34));
        } else {
            RECT ir = MakeRect(r.left + (r.right - r.left - ICON_SZ) / 2, r.top + 4, ICON_SZ, ICON_SZ);
            PAPXIMAGE icon = IconFor(e, TRUE);
            if (icon) GdiDrawImageScaled(s, icon, ir, alpha);
            if (e->Shortcut) ShDrawShortcutArrow(s, ir);
            if (i == Ex->Selected && Ex->Renaming) {
                RECT ed = MakeRect(r.left - 4, r.top + ICON_SZ + 8, r.right - r.left + 8, 20);
                GdiFillRect(s, ed, RGB(255, 255, 255));
                GdiRoundFrame(s, ed, 1, ShColors.SelBorder);
                DrawRenameText(s, ed.left + 4, ed.top + 15, ed.right - ed.left - 8);
            } else IconLabel(s, r, r.top + ICON_SZ + 20, e->Utf8, RGB(16, 24, 34));
        }
    }
    /* the selection rectangle */
    if (Ex->Banding && Ex->PressMoved && (Ex->Band.right != Ex->Band.left || Ex->Band.bottom != Ex->Band.top)) {
        LONG oy = Ex->Scroll * RowPitch();
        RECT br = { MIN(Ex->Band.left, Ex->Band.right), MIN(Ex->Band.top, Ex->Band.bottom) - oy, MAX(Ex->Band.left, Ex->Band.right), MAX(Ex->Band.top, Ex->Band.bottom) - oy };
        GdiFillRect(s, br, ARGB(50, 40, 120, 220));
        GdiRoundFrame(s, br, 0, ARGB(200, 60, 130, 220));
    }
    /* scroll bar */
    LONG total = TotalRows(c);
    if (total > rows && rows > 0) {
        LONG trackH = ct.bottom - ListTop(c) - 4;
        LONG thumbH = MAX(24, trackH * rows / total);
        LONG thumbY = ListTop(c) + 2 + (trackH - thumbH) * Ex->Scroll / MAX(1, total - rows);
        GdiFillRect(s, MakeRect(ct.right - 17, ListTop(c), 17, ct.bottom - ListTop(c)), RGB(236, 233, 216));
        RECT th = MakeRect(ct.right - 17, thumbY, 17, thumbH);
        GdiFillRect(s, th, FACE);
        Edge(s, th, RGB(255, 255, 255), DARK);
    }
    GdiSetClip(s, &clip);
}

static VOID PaintDetails(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT d = DetailsRect(c);
    GdiGradientRect(s, d, RGB(240, 246, 252), RGB(222, 233, 246));
    GdiFillRect(s, MakeRect(d.left, d.top, d.right - d.left, 1), RGB(196, 212, 230));
    CHAR b[160], t[48];
    ULONG nsel = SelCount();
    if (Ex->CurPath[0] && nsel > 1) {
        GdiDrawImage(s, ShIcons.Copy ? ShIcons.Copy : ShIcons.Doc, d.left + 12, d.top + 5, 255);
        _snprintf(b, sizeof(b), "%u items selected", nsel);
        FontDraw(s, Apxw.FontUiBold, d.left + 70, d.top + 24, b, RGB(20, 30, 44));
        ULONGLONG total = 0;
        for (ULONG i = 0; i < Ex->Count; i++) if (Ex->Entries[i].Sel && !IsDir(&Ex->Entries[i])) total += Ex->Entries[i].Size;
        ShFormatSize(t, sizeof(t), total);
        _snprintf(b, sizeof(b), "Files: %s  \xC2\xB7  drag them onto a folder to move them", t);
        FontDraw(s, Apxw.FontSmall, d.left + 70, d.top + 42, b, RGB(100, 112, 126));
    } else if (Ex->CurPath[0] && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count && Ex->Entries[Ex->Selected].Sel) {
        ENTRY *e = &Ex->Entries[Ex->Selected];
        GdiDrawImage(s, IconFor(e, TRUE), d.left + 12, d.top + 5, 255);
        FontDrawFit(s, Apxw.FontUiBold, d.left + 70, d.top + 20, e->Utf8, RGB(20, 30, 44), 230);
        TypeName(e, b, sizeof(b));
        FontDraw(s, Apxw.FontSmall, d.left + 70, d.top + 36, b, RGB(100, 112, 126));
        ShFormatTime(t, sizeof(t), e->Mtime);
        if (IsDir(e)) _snprintf(b, sizeof(b), "Modified %s", t);
        else { CHAR sz[32]; ShFormatSize(sz, sizeof(sz), e->Size); _snprintf(b, sizeof(b), "%s  \xC2\xB7  modified %s", sz, t); }
        FontDraw(s, Apxw.FontSmall, d.left + 70, d.top + 50, b, RGB(100, 112, 126));
        if (Ex->Preview[0][0] && d.right - d.left > 430) {
            RECT p = MakeRect(d.left + 320, d.top + 6, d.right - d.left - 330, d.bottom - d.top - 12);
            GdiFillRect(s, p, RGB(255, 255, 255));
            GdiRoundFrame(s, p, 1, RGB(200, 212, 226));
            RECT clip = s->Clip, pc;
            IntersectRect(&pc, &clip, &p);
            GdiSetClip(s, &pc);
            for (int i = 0; i < 3; i++)
                FontDraw(s, Apxw.FontMono ? Apxw.FontMono : Apxw.FontSmall, p.left + 6, p.top + 14 + i * 15, Ex->Preview[i], RGB(40, 48, 60));
            GdiSetClip(s, &clip);
        }
    } else if (!Ex->CurPath[0]) {
        GdiDrawImage(s, ShIcons.Pc, d.left + 12, d.top + 5, 255);
        FontDraw(s, Apxw.FontUiBold, d.left + 70, d.top + 24, "Computer", RGB(20, 30, 44));
        _snprintf(b, sizeof(b), "%u drive%s  \xC2\xB7  %s", DriveCount, DriveCount == 1 ? "" : "s", KeProcessorInfo.BrandString);
        FontDrawFit(s, Apxw.FontSmall, d.left + 70, d.top + 42, b, RGB(100, 112, 126), d.right - d.left - 90);
    } else {
        int uf = UserFolderOf(Ex->CurPath);
        BOOLEAN top = Ex->InZip && !Ex->ZipInner[0];
        GdiDrawImage(s, uf >= 0 ? ShUserFolderIcon((ULONG)uf, TRUE) : top && ShIcons.Zip ? ShIcons.Zip : ShIcons.Folder, d.left + 12, d.top + 5, 255);
        FontDrawFit(s, Apxw.FontUiBold, d.left + 70, d.top + 24, Ex->TitleBuf, RGB(20, 30, 44), 400);
        if (top) {
            ULONGLONG packed = 0;
            HANDLE h;
            FILE_STANDARD_INFORMATION si;
            if (NT_SUCCESS(ZwOpenFile(&h, Ex->ZipFile, 0))) { if (NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation))) packed = si.EndOfFile.QuadPart; ZwClose(h); }
            CHAR sz[32];
            ShFormatSize(sz, sizeof(sz), packed);
            _snprintf(b, sizeof(b), "Compressed (zipped) Folder  \xC2\xB7  %u item%s  \xC2\xB7  %s", Ex->Count, Ex->Count == 1 ? "" : "s", sz);
        } else _snprintf(b, sizeof(b), "%u item%s", Ex->Count, Ex->Count == 1 ? "" : "s");
        FontDraw(s, Apxw.FontSmall, d.left + 70, d.top + 42, b, RGB(100, 112, 126));
    }
}

static VOID PaintStatus(PSHWINDOW w, PSURFACE s, RECT c)
{
    /* Windows 2000's: sunken panes - the objects, their size, the zone */
    UNREFERENCED_PARAMETER(w);
    RECT st = StatusRect(c);
    GdiFillRect(s, st, FACE);
    CHAR b[96], sz[40] = "";
    PCSTR left = b;
    ULONG nsel = SelCount();
    if (Ex->Status[0] && ShTicks() < Ex->StatusUntil) left = Ex->Status;
    else if (!Ex->CurPath[0]) _snprintf(b, sizeof(b), "%u object(s)", DriveCount + 1);
    else if (nsel) _snprintf(b, sizeof(b), "%u object(s) selected", nsel);
    else if (Ex->SysHidden || Ex->HiddenCount) _snprintf(b, sizeof(b), "%u object(s) (plus %u hidden)", Ex->Count, Ex->SysHidden + Ex->HiddenCount);
    else _snprintf(b, sizeof(b), "%u object(s)", Ex->Count);
    if (Ex->CurPath[0]) {
        ULONGLONG total = 0;
        for (ULONG i = 0; i < Ex->Count; i++) if ((!nsel || Ex->Entries[i].Sel) && !IsDir(&Ex->Entries[i])) total += Ex->Entries[i].Size;
        ShFormatSize(sz, sizeof(sz), total);
    }
    LONG zoneW = 140, sizeW = 100;
    RECT p1 = MakeRect(st.left + 2, st.top + 3, st.right - st.left - zoneW - sizeW - 18, STATUS_H - 5);
    RECT p2 = MakeRect(p1.right + 2, p1.top, sizeW, p1.bottom - p1.top);
    RECT p3 = MakeRect(p2.right + 2, p1.top, zoneW, p1.bottom - p1.top);
    Edge(s, p1, SHADOW, RGB(255, 255, 255)); Edge(s, p2, SHADOW, RGB(255, 255, 255)); Edge(s, p3, SHADOW, RGB(255, 255, 255));
    FontDrawFit(s, Apxw.FontUi, p1.left + 4, p1.top + 13, left, RGB(0, 0, 0), p1.right - p1.left - 8);
    if (sz[0]) FontDraw(s, Apxw.FontUi, p2.left + 4, p2.top + 13, sz, RGB(0, 0, 0));
    if (ShIcons.Pc16) GdiDrawImage(s, ShIcons.Pc16, p3.left + 3, p3.top, 255);
    FontDraw(s, Apxw.FontUi, p3.left + 23, p3.top + 13, "My Computer", RGB(0, 0, 0));
    /* the size grip */
    for (int k = 0; k < 3; k++) for (int j = 0; j <= k; j++) {
        GdiFillRect(s, MakeRect(st.right - 4 - (k - j) * 4, st.bottom - 4 - j * 4, 2, 2), SHADOW);
        GdiFillRect(s, MakeRect(st.right - 3 - (k - j) * 4, st.bottom - 3 - j * 4, 1, 1), RGB(255, 255, 255));
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    Ex = Of(w);
    PaintCmdBar(w, s, c);
    if (Ex->Folders) PaintNav(w, s, c);
    else if (WebView(c)) PaintTaskPane(w, s, c);
    if (LeftW(c)) GdiFillRect(s, MakeRect(c.left + LeftW(c), c.top + CMD_H, 4, c.bottom - STATUS_H - c.top - CMD_H), FACE);   /* the splitter */
    RECT clip = s->Clip, cc, ct = ContentRect(c);
    IntersectRect(&cc, &clip, &ct);
    GdiSetClip(s, &cc);
    GdiFillRect(s, ct, RGB(255, 255, 255));
    if (Ex->CurPath[0]) PaintItems(w, s, c);
    else PaintComputer(w, s, c);
    GdiSetClip(s, &clip);
    Sunken2(s, ct);
    PaintStatus(w, s, c);
    (void)PaintDetails; (void)PaintCapacityBar; (void)SectionTitle; (void)UFolderTileRect;
}

/* ------------------------------------------------------------ input */
static int ItemAt(RECT c, LONG x, LONG y)
{
    RECT ct = ContentRect(c);
    if (!PtInRect(&ct, x, y) || y < ListTop(c)) return -1;
    if (Ex->View == VIEW_DETAILS) {
        LONG i = Ex->Scroll + (y - ListTop(c)) / ROW_H;
        return i >= 0 && i < (LONG)Ex->Count ? (int)i : -1;
    }
    LONG cols = GridCols(c), col = (x - ct.left - 8) / CellW(), row = Ex->Scroll + (y - ListTop(c)) / CellH();
    if (x < ct.left + 8 || col >= cols) return -1;
    LONG i = row * cols + col;
    if (i < 0 || i >= (LONG)Ex->Count) return -1;
    RECT r = ItemRect(c, i);
    return PtInRect(&r, x, y) ? (int)i : -1;
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    Ex = Of(w);
    RECT r;
    for (int i = 0; i < 6; i++) { r = MenuRect(c, i); if (PtInRect(&r, x, y)) return EL_MENU + i; }
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) {
        int id = Tools[i].Id;
        if (!id || (id == EL_EXTRACTALL && !Ex->InZip)) continue;
        r = CmdButton(c, id);
        if (PtInRect(&r, x, y)) return ToolEnabled(id) ? id : 0;
    }
    r = AddressRect(c); if (PtInRect(&r, x, y)) return EL_ADDRESS;
    r = GoRect(c); if (PtInRect(&r, x, y)) return EL_GO;
    if (Ex->LinkRect.right > Ex->LinkRect.left && PtInRect(&Ex->LinkRect, x, y)) return EL_SHOWFILES;
    if (WebView(c)) for (int k = 0; k < Ex->TaskCount; k++) if (PtInRect(&Ex->TaskRect[k], x, y)) return EL_TASK + k;
    RECT nv = NavRect(c);
    if (Ex->Folders && PtInRect(&nv, x, y)) {
        r = FoldersCloseRect(c); if (PtInRect(&r, x, y)) return EL_FOLDERSX;
        for (ULONG i = 0; i < NavCount(); i++) { r = NavItemRect(c, i); if (PtInRect(&r, x, y)) return EL_NAV + (int)i; }
        return 0;
    }
    if (PtInRect(&nv, x, y)) return 0;
    RECT ct = ContentRect(c);
    if (!PtInRect(&ct, x, y)) return 0;
    if (!Ex->CurPath[0]) {
        for (ULONG i = 0; i < BlankCount; i++) { RECT r = InitButtonRect(c, i); if (PtInRect(&r, x, y)) return EL_INIT + (int)i; }
        for (ULONG i = 0; UserOk && i < UF_COUNT; i++) { RECT r = UFolderTileRect(c, i); if (PtInRect(&r, x, y)) return EL_UFOLDER + (int)i; }
        for (ULONG i = 0; i <= DriveCount; i++) { RECT r = TileRect(c, i); if (PtInRect(&r, x, y)) return EL_TILE + (int)i; }
        return EL_CONTENT;
    }
    int i = ItemAt(c, x, y);
    return i >= 0 ? EL_ITEM + i : EL_CONTENT;
}

static VOID EnsureVisible(VOID)
{
    RECT c = ShClientRect(Ex->W);
    LONG rows = VisibleRows(c);
    if (Ex->Selected < 0) return;
    LONG row = Ex->View == VIEW_DETAILS ? Ex->Selected : Ex->Selected / GridCols(c);
    if (row < Ex->Scroll) Ex->Scroll = row;
    if (row >= Ex->Scroll + rows) Ex->Scroll = row - rows + 1;
}

static VOID OpenNav(ULONG i)
{
    int uf = NavUserFolder(i);
    LONG dv = NavDrive(i);
    if (uf >= 0) OpenUserFolder(uf);
    else if (NavIsComputer(i)) Navigate(L"", TRUE);
    else if (dv >= 0 && (ULONG)dv < DriveCount) { WCHAR root[] = L"X:\\"; root[0] = Drives[dv].Letter; Navigate(root, TRUE); }
}

/* ------------------------------------------------------------ Folder Options (Tools menu) */
/* Windows 2000's View page: hidden files and folders, the protected operating system files, the full path */
static SHWINDOW FolderOptsWindow;
static BOOLEAN OptHidden, OptSuper, OptFullPath;
enum { FO_HIDE = EL_FIRST, FO_SHOW, FO_SUPER, FO_FULL, FO_OK, FO_CANCEL, FO_APPLY };
VOID ExplorerRefresh(VOID);

static RECT FoRow(RECT c, int i) { return MakeRect(c.left + 30, c.top + 64 + i * 26, c.right - c.left - 60, 22); }
static RECT FoBtn(RECT c, int i) { return MakeRect(c.right - 3 * 84 - 10 + i * 84, c.bottom - 36, 76, 24); }

static VOID FoRadio(PSURFACE s, LONG x, LONG y, BOOLEAN On)
{
    GdiRoundRect(s, MakeRect(x, y, 12, 12), 6, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiRoundFrame(s, MakeRect(x, y, 12, 12), 6, SHADOW);
    if (On) GdiRoundRect(s, MakeRect(x + 4, y + 4, 4, 4), 2, RGB(0, 0, 0), RGB(0, 0, 0));
}

static VOID FoPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    /* a page in a tab control: "View" */
    RECT pg = MakeRect(c.left + 8, c.top + 30, c.right - c.left - 16, c.bottom - c.top - 78);
    Edge(s, pg, RGB(255, 255, 255), DARK);
    RECT tab = MakeRect(c.left + 10, c.top + 8, 50, 23);
    GdiFillRect(s, tab, FACE);
    GdiFillRect(s, MakeRect(tab.left, tab.top, tab.right - tab.left, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(tab.left, tab.top, 1, tab.bottom - tab.top), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(tab.right - 1, tab.top + 1, 1, tab.bottom - tab.top - 1), DARK);
    FontDraw(s, Apxw.FontUi, tab.left + 12, tab.top + 16, "View", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, c.left + 20, c.top + 52, "Advanced settings:", RGB(0, 0, 0));
    RECT r = FoRow(c, 0);
    FontDraw(s, Apxw.FontUi, r.left, r.top + 15, "Hidden files and folders", RGB(0, 0, 0));
    r = FoRow(c, 1); FoRadio(s, r.left + 18, r.top + 5, !OptHidden); FontDraw(s, Apxw.FontUi, r.left + 38, r.top + 15, "Do not show hidden files and folders", RGB(0, 0, 0));
    r = FoRow(c, 2); FoRadio(s, r.left + 18, r.top + 5, OptHidden); FontDraw(s, Apxw.FontUi, r.left + 38, r.top + 15, "Show hidden files and folders", RGB(0, 0, 0));
    r = FoRow(c, 3); ShDrawCheckbox(s, r.left, r.top + 4, OptSuper, w->Hot == FO_SUPER); FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 15, "Hide protected operating system files (Recommended)", RGB(0, 0, 0));
    r = FoRow(c, 4); ShDrawCheckbox(s, r.left, r.top + 4, OptFullPath, w->Hot == FO_FULL); FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 15, "Display the full path in the title bar", RGB(0, 0, 0));
    static const PCSTR names[3] = { "OK", "Cancel", "Apply" };
    for (int i = 0; i < 3; i++) ShDrawButton(s, FoBtn(c, i), names[i], w->Hot == FO_OK + i, w->Pressed == FO_OK + i);
}

static int FoHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    r = FoRow(c, 1); if (PtInRect(&r, x, y)) return FO_HIDE;
    r = FoRow(c, 2); if (PtInRect(&r, x, y)) return FO_SHOW;
    r = FoRow(c, 3); if (PtInRect(&r, x, y)) return FO_SUPER;
    r = FoRow(c, 4); if (PtInRect(&r, x, y)) return FO_FULL;
    for (int i = 0; i < 3; i++) { r = FoBtn(c, i); if (PtInRect(&r, x, y)) return FO_OK + i; }
    return 0;
}

static VOID FoApply(VOID)
{
    ShShowHiddenFiles = OptHidden;
    ShShowSuperHidden = !OptSuper;
    ShFullPathTitle = OptFullPath;
    ShSaveSettings();
    ExplorerRefresh();
}

static VOID FoSuperAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) { OptSuper = FALSE; ShInvalidateWindow(&FolderOptsWindow); }
}

static VOID FoClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == FO_HIDE || id == FO_SHOW) OptHidden = id == FO_SHOW;
    else if (id == FO_FULL) OptFullPath = !OptFullPath;
    else if (id == FO_SUPER) {
        if (!OptSuper) OptSuper = TRUE;
        else {                                          /* Windows 2000 asks first */
            static PCSTR const yn[] = { "Yes", "No" };
            ShMessageBox(w, "Warning", "You have chosen to display protected operating system files (files labeled System and Hidden) "
                         "in Apex Explorer. These files are required to start and run ApexOS 2003. Deleting or editing them can make your "
                         "computer inoperable.\n\nAre you sure you want to display these files?", MB_ICON_WARNING, yn, 2, 1, 1, FoSuperAnswer, NULL);
        }
    }
    else if (id == FO_OK) { FoApply(); ShCloseWindow(w); return; }
    else if (id == FO_CANCEL) { ShCloseWindow(w); return; }
    else if (id == FO_APPLY) FoApply();
    ShInvalidateWindow(w);
}

VOID ExplorerFolderOptions(VOID);
static VOID FolderOptionsOpen(VOID)
{
    SHWINDOW *w = &FolderOptsWindow;
    static BOOLEAN ready;
    if (!ready) {
        ready = TRUE;
        w->Title = "Folder Options";
        w->Icon = ShIcons.Folder;
        w->Dialog = TRUE;
        w->FixedSize = TRUE;
        w->Paint = FoPaint;
        w->HitTest = FoHitTest;
        w->Click = FoClick;
        ShRegisterWindow(w);
    }
    if (!w->Open) {
        OptHidden = ShShowHiddenFiles;
        OptSuper = !ShShowSuperHidden;
        OptFullPath = ShFullPathTitle;
        RECT wa = ShWorkArea();
        w->Rect = MakeRect(wa.left + (wa.right - wa.left - 420) / 2, wa.top + (wa.bottom - wa.top - 330) / 2, 420, 330);
    }
    ShOpenWindow(w);
}

VOID ExplorerFolderOptions(VOID) { FolderOptionsOpen(); }

/* the Address bar's Enter or Go: a folder, a drive or "My Computer" */
static VOID GoAddress(VOID)
{
    CHAR *t = Ex->Addr.Text;
    while (*t == ' ') t++;
    SIZE_T n = strlen(t);
    while (n && t[n - 1] == ' ') t[--n] = 0;
    Ex->AddrEditing = FALSE;
    if (!n || !_stricmp(t, "My Computer") || !_stricmp(t, "Computer")) { Navigate(L"", TRUE); return; }
    WCHAR p[260];
    ULONG k = ShUtf8ToUtf16(p, 259, t, (ULONG)n);
    p[k] = 0;
    if (k == 2 && p[1] == ':') { p[2] = '\\'; p[3] = 0; }
    if (k > 3 && p[k - 1] == '\\') p[k - 1] = 0;
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, p, FILE_DIRECTORY_FILE))) { ZwClose(h); Navigate(p, TRUE); return; }
    CHAR m[360];
    _snprintf(m, sizeof(m), "ApexOS 2003 cannot find '%s'. Make sure the path or Internet address is correct.", t);
    ShErrorBox(Ex->W, t, m);
}

enum { CM_OPEN = 1, CM_RENAME, CM_DELETE, CM_NEWFOLDER, CM_NEWFILE, CM_REFRESH, CM_UP, CM_NOTEPAD, CM_CUT, CM_COPY,
       CM_PASTE, CM_PROPERTIES, CM_DRIVEPROPS, CM_FILEPROPS, CM_VIEW_ICONS, CM_VIEW_DETAILS, CM_VIEW_THUMBS, CM_VIEW_FILM, CM_SORT_NAME, CM_SORT_DATE, CM_SORT_TYPE,
       CM_SORT_SIZE, CM_SELECTALL, CM_SHORTCUT, CM_OPENUF, CM_NEWWINDOW, CM_EXTRACTALL, CM_EXTRACTHERE, CM_SENDZIP, CM_SENDCD, CM_APEXZIP,
       CM_ZIPEXTRACTSEL };
enum { CM_FOLDERSBAR = 100, CM_GOBACK, CM_GOFWD, CM_GOCOMPUTER, CM_CLOSE, CM_FOLDEROPTS, CM_ABOUT, CM_INVERT, CM_FAV };
static VOID ShowMenuBar(PSHWINDOW w, RECT c, int i)
{
    static SH_MENU_ITEM m[16], newm[3], arr[4], gom[4], viewm2[1];
    ULONG k = 0;
    BOOLEAN inFolder = Ex->CurPath[0] != 0, one = inFolder && SelCount() == 1, sel = inFolder && SelCount() > 0;
    newm[0] = (SH_MENU_ITEM){ "Folder", CM_NEWFOLDER };
    newm[1] = (SH_MENU_ITEM){ NULL, 0 };
    newm[2] = (SH_MENU_ITEM){ "Text Document", CM_NEWFILE };
    switch (i) {
    case 0:                                                     /* File */
        m[k++] = (SH_MENU_ITEM){ "New", 0, !inFolder || Ex->InZip, .Sub = newm, .SubCount = 3 };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Delete", CM_DELETE, !sel };
        m[k++] = (SH_MENU_ITEM){ "Rename", CM_RENAME, !one || Ex->InZip };
        m[k++] = (SH_MENU_ITEM){ "Properties", one ? CM_FILEPROPS : CM_PROPERTIES, !inFolder };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Close", CM_CLOSE };
        break;
    case 1:                                                     /* Edit */
        m[k++] = (SH_MENU_ITEM){ "Cut\tCtrl+X", CM_CUT, !sel || Ex->InZip };
        m[k++] = (SH_MENU_ITEM){ "Copy\tCtrl+C", CM_COPY, !sel };
        m[k++] = (SH_MENU_ITEM){ "Paste\tCtrl+V", CM_PASTE, !inFolder || !ShFileClipboardHas() };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Select All\tCtrl+A", CM_SELECTALL, !inFolder || !Ex->Count };
        m[k++] = (SH_MENU_ITEM){ "Invert Selection", CM_INVERT, !inFolder || !Ex->Count };
        break;
    case 2:                                                     /* View */
        static const PCSTR sorts[] = { "by Name", "by Date", "by Type", "by Size" };
        static const int sortc[] = { CM_SORT_NAME, CM_SORT_DATE, CM_SORT_TYPE, CM_SORT_SIZE };
        for (int j = 0; j < 4; j++) arr[j] = (SH_MENU_ITEM){ sorts[j], sortc[j], FALSE, Ex->SortBy == (ULONG)j, .Radio = TRUE };
        gom[0] = (SH_MENU_ITEM){ "Back\tAlt+Left Arrow", CM_GOBACK, !Ex->HistoryCount };
        gom[1] = (SH_MENU_ITEM){ "Forward\tAlt+Right Arrow", CM_GOFWD, !Ex->FwdCount };
        gom[2] = (SH_MENU_ITEM){ "Up One Level", CM_UP, !inFolder };
        gom[3] = (SH_MENU_ITEM){ "My Computer", CM_GOCOMPUTER };
        viewm2[0] = (SH_MENU_ITEM){ "Folders", CM_FOLDERSBAR, FALSE, Ex->Folders };
        m[k++] = (SH_MENU_ITEM){ "Explorer Bar", 0, .Sub = viewm2, .SubCount = 1 };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Thumbnails", CM_VIEW_THUMBS, !inFolder, Ex->View == VIEW_THUMBS, .Radio = TRUE };
        m[k++] = (SH_MENU_ITEM){ "Filmstrip", CM_VIEW_FILM, !inFolder, Ex->View == VIEW_FILMSTRIP, .Radio = TRUE };
        m[k++] = (SH_MENU_ITEM){ "Large Icons", CM_VIEW_ICONS, !inFolder, Ex->View == VIEW_ICONS, .Radio = TRUE };
        m[k++] = (SH_MENU_ITEM){ "Details", CM_VIEW_DETAILS, !inFolder, Ex->View == VIEW_DETAILS, .Radio = TRUE };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Arrange Icons", 0, !inFolder, .Sub = arr, .SubCount = 4 };
        m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "Go To", 0, .Sub = gom, .SubCount = 4 };
        m[k++] = (SH_MENU_ITEM){ "Refresh\tF5", CM_REFRESH };
        break;
    case 3:                                                     /* Favorites: the user's folders */
        for (ULONG j = 0; j < UF_COUNT && UserOk; j++) m[k++] = (SH_MENU_ITEM){ UserFolderTitles[j], CM_FAV + (int)j };
        if (UserOk) m[k++] = (SH_MENU_ITEM){ NULL, 0 };
        m[k++] = (SH_MENU_ITEM){ "My Computer", CM_GOCOMPUTER };
        break;
    case 4:                                                     /* Tools */
        m[k++] = (SH_MENU_ITEM){ "Folder Options...", CM_FOLDEROPTS };
        break;
    default:                                                    /* Help */
        m[k++] = (SH_MENU_ITEM){ "About ApexOS 2003", CM_ABOUT };
        break;
    }
    RECT r = MenuRect(c, i);
    ShShowPopupMenu(w, m, k, r.left, r.bottom + 1);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    Ex = Of(w);
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (Ex->Renaming && id != EL_ITEM + Ex->Selected) CommitRename();
    if (Ex->AddrEditing && id != EL_ADDRESS && id != EL_GO) Ex->AddrEditing = FALSE;
    if (id >= EL_MENU && id < EL_MENU + 6) { ShowMenuBar(w, ShClientRect(w), id - EL_MENU); return; }
    if (id == EL_FWD) GoForward();
    else if (id == EL_FOLDERS || id == EL_FOLDERSX) Ex->Folders = id == EL_FOLDERS ? !Ex->Folders : FALSE;
    else if (id == EL_CUT) ClipSelected(TRUE);
    else if (id == EL_COPY) ClipSelected(FALSE);
    else if (id == EL_PASTE) Paste();
    else if (id == EL_SHOWFILES) { Ex->ShowSys = TRUE; Reload(); }
    else if (id >= EL_TASK && id < EL_TASK + Ex->TaskCount) DoTask(w, Ex->TaskCmd[id - EL_TASK]);
    else if (id == EL_ADDRESS) {
        if (!Ex->AddrEditing) {
            CHAR b[260];
            if (!Ex->CurPath[0]) strcpy(b, "My Computer");
            else ShUtf16ToUtf8(b, sizeof(b), Ex->CurPath, (ULONG)wcslen(Ex->CurPath));
            ShEditSet(&Ex->Addr, b, TRUE);
            Ex->AddrEditing = TRUE;
        }
    }
    else if (id == EL_GO) { if (Ex->AddrEditing) GoAddress(); }
    else if (id == EL_TILE + (int)DriveCount && !Ex->CurPath[0]) {     /* Control Panel */
        Ex->CompSel = 100 + (int)DriveCount;
        if (Dbl) ShOpenWindow(&ControlPanelWindow);
    }
    else if (id == EL_BACK) GoBack();
    else if (id == EL_UP) GoUp();
    else if (id == EL_EXTRACTALL && Ex->InZip) ShExtractAllPrompt(w, Ex->ZipFile);
    else if (id == EL_NEWFOLDER) CreateItem(TRUE);
    else if (id == EL_NEWFILE) CreateItem(FALSE);
    else if (id == EL_RENAME) BeginRename();
    else if (id == EL_DELETE) DeleteSelected();
    else if (id == EL_VIEW) { if (Ex->CurPath[0]) { Ex->View = (Ex->View + 1) % 4; Ex->Scroll = 0; EnsureVisible(); } }   /* Thumbnails, Filmstrip, Icons, Details in turn */
    else if (id >= EL_NAV && id < EL_NAV + (int)NavCount()) OpenNav((ULONG)(id - EL_NAV));
    else if (id >= EL_UFOLDER && id < EL_UFOLDER + UF_COUNT) {
        Ex->CompSel = id - EL_UFOLDER;
        if (Dbl) OpenUserFolder(Ex->CompSel);
    } else if (id >= EL_TILE && id < EL_TILE + (int)DriveCount) {
        Ex->CompSel = 100 + (id - EL_TILE);
        if (Dbl) { WCHAR root[] = L"X:\\"; root[0] = Drives[id - EL_TILE].Letter; Navigate(root, TRUE); }
    } else if (id >= EL_INIT && id < EL_INIT + (int)BlankCount) {
        if (!InitRunning) {
            InitDisk = Blank[id - EL_INIT].Number;
            InitRunning = TRUE;
            InitFinished = FALSE;
            SetStatus("Setting up the disk: writing the partition table and formatting FAT32...");
            PsCreateSystemThread(NULL, InitDiskThread, NULL, 10, "DiskSetup");
        }
    } else if (id >= EL_ITEM && id < EL_ITEM + (int)Ex->Count) {
        LONG i = id - EL_ITEM;
        ULONG mods = ShModifiers();
        /* a plain click on one of several selected items selects just it (the press kept them for a drag) */
        if (!(mods & (SH_MOD_CTRL | SH_MOD_SHIFT)) && Ex->PressWasSel && SelCount() > 1) SelectOnly(i);
        if (Dbl) OpenEntry(i);
    } else if (id == EL_CONTENT) {
        if (!Ex->CurPath[0]) Ex->CompSel = -1;
    }
    ShInvalidateWindow(w);
}

/* where a press picks the item up rather than starting a selection rectangle, like Windows:
   the icon and its name in Icons, the name in Details (the rest of the row selects on a click) */
static BOOLEAN ItemGrab(RECT c, LONG i, LONG x, LONG y)
{
    RECT r = ItemRect(c, i);
    if (Ex->View == VIEW_DETAILS) {
        RECT ct = ContentRect(c);
        LONG xName = ct.left + 8;
        LONG tw = FontMeasure(Apxw.FontUi, Ex->Entries[i].Utf8);
        return x < xName + 22 + MIN(tw, 360) + 10;
    }
    LONG lw = MIN(FontMeasure(Apxw.FontUi, Ex->Entries[i].Utf8), r.right - r.left) / 2 + 4;
    LONG cx = (r.left + r.right) / 2;
    RECT ic = { cx - ICON_SZ / 2 - 4, r.top, cx + ICON_SZ / 2 + 4, r.top + ICON_SZ + 8 };
    RECT lb = { cx - MAX(lw, 20), r.top + ICON_SZ + 4, cx + MAX(lw, 20), r.bottom };
    return PtInRect(&ic, x, y) || PtInRect(&lb, x, y);
}

/* the button went down: select, and get ready for a drag or a selection rectangle */
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    Ex = Of(w);
    RECT c = ShClientRect(w);
    if (Phase == DRAG_BEGIN) {
        Ex->PressId = id;
        Ex->PressX = x; Ex->PressY = y;
        Ex->PressMoved = FALSE;
        Ex->Banding = FALSE;
        Ex->PressWasSel = FALSE;
        Ex->BandRow = -1;
        if (Ex->Renaming && id != EL_ITEM + Ex->Selected) CommitRename();
        ULONG mods = ShModifiers();
        if (id >= EL_ITEM && id < EL_ITEM + (int)Ex->Count && !(mods & (SH_MOD_CTRL | SH_MOD_SHIFT)) && !ItemGrab(c, id - EL_ITEM, x, y)) {
            Ex->BandRow = id - EL_ITEM;                          /* the empty part of an item: a selection rectangle */
            id = EL_CONTENT;
            Ex->PressId = id;
        }
        if (id >= EL_ITEM && id < EL_ITEM + (int)Ex->Count) {
            LONG i = id - EL_ITEM;
            Ex->PressWasSel = Ex->Entries[i].Sel;
            if (mods & SH_MOD_CTRL) { Ex->Entries[i].Sel = !Ex->Entries[i].Sel; Ex->Selected = Ex->Anchor = i; }
            else if ((mods & SH_MOD_SHIFT) && Ex->Anchor >= 0 && Ex->Anchor < (LONG)Ex->Count) {
                SelectNone();
                for (LONG k = MIN(Ex->Anchor, i); k <= MAX(Ex->Anchor, i); k++) Ex->Entries[k].Sel = TRUE;
                Ex->Selected = i;
            } else if (!Ex->Entries[i].Sel) SelectOnly(i);
            else Ex->Selected = i;
            LoadPreview();
        } else if (id == EL_CONTENT && Ex->CurPath[0]) {
            if (!(mods & SH_MOD_CTRL)) { SelectNone(); Ex->Selected = -1; }
            if (Ex->BandRow >= 0) { Ex->Entries[Ex->BandRow].Sel = TRUE; Ex->Selected = Ex->Anchor = Ex->BandRow; }   /* shown at once, as Windows does */
            LoadPreview();
            for (ULONG k = 0; k < Ex->Count; k++) Ex->BandBase[k] = Ex->Entries[k].Sel;
            Ex->Banding = TRUE;
            LONG oy = Ex->Scroll * RowPitch();
            Ex->Band = (RECT){ x, y + oy, x, y + oy };
        }
        ShInvalidateWindow(w);
        return;
    }
    if (Phase == DRAG_END) {
        if (Ex->Banding) { Ex->Banding = FALSE; ShInvalidateWindow(w); }
        if (Ex->BandRow >= 0 && !Ex->PressMoved && (ULONG)Ex->BandRow < Ex->Count) { SelectOnly(Ex->BandRow); LoadPreview(); }
        Ex->BandRow = -1;
        Ex->PressId = 0;
        return;
    }
    LONG dx = x - Ex->PressX, dy = y - Ex->PressY;
    if (!Ex->PressMoved && (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) < 6) return;
    Ex->PressMoved = TRUE;
    if (Ex->PressId >= EL_ITEM && Ex->PressId < EL_ITEM + (int)Ex->Count && Ex->Entries[Ex->PressId - EL_ITEM].Sel) {
        /* drag the selection: the shell carries it from here */
        static WCHAR buf[FO_MAX_ITEMS][260];
        PCWSTR p[FO_MAX_ITEMS];
        ULONG n = SelPaths(buf, p, FO_MAX_ITEMS);
        PAPXIMAGE icon = IconFor(&Ex->Entries[Ex->PressId - EL_ITEM], TRUE);
        if (n && !Ex->InZip) ShBeginFileDrag(w, p, n, icon);
        return;
    }
    if (Ex->PressId >= EL_UFOLDER && Ex->PressId < EL_UFOLDER + UF_COUNT && UserPaths[Ex->PressId - EL_UFOLDER][0]) {
        PCWSTR p[1] = { UserPaths[Ex->PressId - EL_UFOLDER] };
        int uf = Ex->PressId - EL_UFOLDER;
        ShBeginFileDrag(w, p, 1, ShUserFolderIcon((ULONG)uf, TRUE));
        return;
    }
    if (Ex->Banding) {
        /* the rectangle, in scrolled coordinates so it keeps up with the wheel */
        RECT ct = ContentRect(c);
        LONG oy = Ex->Scroll * RowPitch();
        LONG cx = CLAMP(x, ct.left, ct.right), cy = CLAMP(y, ListTop(c), ct.bottom);
        Ex->Band.right = cx; Ex->Band.bottom = cy + oy;
        RECT b = { MIN(Ex->Band.left, Ex->Band.right), MIN(Ex->Band.top, Ex->Band.bottom), MAX(Ex->Band.left, Ex->Band.right), MAX(Ex->Band.top, Ex->Band.bottom) };
        for (ULONG i = 0; i < Ex->Count; i++) {
            RECT r = ItemRect(c, (LONG)i), x2;
            r.top += oy; r.bottom += oy;
            if (Ex->View == VIEW_ICONS) { r.left += 18; r.right -= 18; }             /* the icon and label, not the whole cell */
            BOOLEAN in = IntersectRect(&x2, &r, &b) || Ex->BandBase[i];
            if (in != Ex->Entries[i].Sel) { Ex->Entries[i].Sel = in; if (in) Ex->Selected = (LONG)i; }
        }
        RECT nb = b;
        Ex->Band = (RECT){ Ex->Band.left, Ex->Band.top, Ex->Band.right, Ex->Band.bottom };
        UNREFERENCED_PARAMETER(nb);
        ShInvalidateWindow(w);
    }
}

/* files dragged over the window: where they'd go */
static SH_DROP_KIND DropTarget(PSHWINDOW w, LONG x, LONG y, PWCHAR Dir, ULONG Chars, BOOLEAN Hover)
{
    Ex = Of(w);
    int hot = 0;
    SH_DROP_KIND kind = SH_DROP_NONE;
    WCHAR d[260] = L"";
    if (x >= 0) {
        RECT c = ShClientRect(w);
        int id = HitTest(w, x, y, c);
        if (id >= EL_NAV && id < EL_NAV + (int)NavCount()) {
            ULONG i = (ULONG)(id - EL_NAV);
            int uf = NavUserFolder(i);
            LONG dv = NavDrive(i);
            if (uf >= 0 && UserPaths[uf][0]) wcscpy(d, UserPaths[uf]);
            else if (dv >= 0 && !Drives[dv].Cd && !Drives[dv].Empty) { wcscpy(d, L"X:\\"); d[0] = Drives[dv].Letter; }
            if (d[0]) hot = id;
        } else if (id >= EL_UFOLDER && id < EL_UFOLDER + UF_COUNT && UserPaths[id - EL_UFOLDER][0]) {
            wcscpy(d, UserPaths[id - EL_UFOLDER]); hot = id;
        } else if (id >= EL_TILE && id < EL_TILE + (int)DriveCount) {
            DRIVE *dr = &Drives[id - EL_TILE];
            if (!dr->Cd && !dr->Empty) { wcscpy(d, L"X:\\"); d[0] = dr->Letter; hot = id; }
        } else if (id >= EL_ITEM && id < EL_ITEM + (int)Ex->Count && (IsDir(&Ex->Entries[id - EL_ITEM]) || IsZipEntry(&Ex->Entries[id - EL_ITEM])) && !Ex->Entries[id - EL_ITEM].Sel) {
            EntryPath((ULONG)(id - EL_ITEM), d, ARRAYSIZE(d)); hot = id;
        } else if ((id == EL_CONTENT || id >= EL_ITEM) && Ex->CurPath[0] && !OnCd()) wcscpy(d, Ex->CurPath);
        if (d[0]) kind = SH_DROP_FOLDER;
    }
    if (Dir && Chars) { wcsncpy(Dir, d, Chars - 1); Dir[Chars - 1] = 0; }
    if (!Hover || x < 0) hot = 0;
    if (hot != Ex->DropHot) { Ex->DropHot = hot; ShInvalidateWindow(w); }
    return kind;
}

static VOID SelectAll(VOID) { for (ULONG i = 0; i < Ex->Count; i++) Ex->Entries[i].Sel = TRUE; }

static VOID MoveFocus(LONG To, BOOLEAN Extend)
{
    if (!Ex->Count) return;
    To = CLAMP(To, 0, (LONG)Ex->Count - 1);
    if (Extend && Ex->Anchor >= 0) {
        SelectNone();
        for (LONG k = MIN(Ex->Anchor, To); k <= MAX(Ex->Anchor, To); k++) Ex->Entries[k].Sel = TRUE;
        Ex->Selected = To;
        LoadPreview();
    } else SelectOnly(To);
    EnsureVisible();
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    Ex = Of(w);
    if (Ex->AddrEditing) {                                             /* typing in the Address bar */
        if (k->Code == 0x1C) GoAddress();
        else if (k->Code == 0x01 && !k->E0) Ex->AddrEditing = FALSE;
        else ShEditKey(&Ex->Addr, k);
        ShInvalidateWindow(w);
        return;
    }
    if (Ex->Renaming) {
        BOOLEAN typed = (k->Ch >= 32 && k->Ch < 127) || k->Ch == '\b';
        if (Ex->RenameSel && typed && k->Code != 0x1C) {
            /* the selected part goes: what's typed replaces it */
            memmove(Ex->RenameBuf, Ex->RenameBuf + Ex->RenameSel, Ex->RenameLen - Ex->RenameSel + 1);
            Ex->RenameLen -= Ex->RenameSel;
            ULONG keep = Ex->RenameLen;                     /* the extension, typed in front of */
            Ex->RenameSel = 0;
            if (k->Ch != '\b' && !strchr("\\/:*?\"<>|", k->Ch) && Ex->RenameLen < sizeof(Ex->RenameBuf) - 1) {
                memmove(Ex->RenameBuf + 1, Ex->RenameBuf, keep + 1);
                Ex->RenameBuf[0] = k->Ch;
                Ex->RenameLen++;
                Ex->RenameCaret = 1;
            } else Ex->RenameCaret = 0;
            ShInvalidateWindow(w);
            return;
        }
        if (k->Code == 0x1C) CommitRename();
        else if (k->Code == 0x01 && !k->E0) Ex->Renaming = FALSE;
        else if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D || k->Code == 0x47 || k->Code == 0x4F)) {
            if (Ex->RenameSel) Ex->RenameCaret = k->Code == 0x4B || k->Code == 0x47 ? 0 : Ex->RenameSel;
            Ex->RenameSel = 0;
            if (k->Code == 0x4B && Ex->RenameCaret) Ex->RenameCaret--;
            else if (k->Code == 0x4D && Ex->RenameCaret < Ex->RenameLen) Ex->RenameCaret++;
            else if (k->Code == 0x47) Ex->RenameCaret = 0;
            else if (k->Code == 0x4F) Ex->RenameCaret = Ex->RenameLen;
        }
        else if (k->Ch == '\b') {
            if (Ex->RenameCaret) { memmove(Ex->RenameBuf + Ex->RenameCaret - 1, Ex->RenameBuf + Ex->RenameCaret, Ex->RenameLen - Ex->RenameCaret + 1); Ex->RenameLen--; Ex->RenameCaret--; }
        }
        else if (k->Ch >= 32 && k->Ch < 127 && Ex->RenameLen < sizeof(Ex->RenameBuf) - 1 && !strchr("\\/:*?\"<>|", k->Ch)) {
            memmove(Ex->RenameBuf + Ex->RenameCaret + 1, Ex->RenameBuf + Ex->RenameCaret, Ex->RenameLen - Ex->RenameCaret + 1);
            Ex->RenameBuf[Ex->RenameCaret++] = k->Ch;
            Ex->RenameLen++;
        }
        ShInvalidateWindow(w);
        return;
    }
    if (k->Ctrl && !k->E0) {
        if (k->Code == 0x2E) ClipSelected(FALSE);                       /* Ctrl+C */
        else if (k->Code == 0x2D) ClipSelected(TRUE);                   /* Ctrl+X */
        else if (k->Code == 0x2F) Paste();                              /* Ctrl+V */
        else if (k->Code == 0x1E) SelectAll();                          /* Ctrl+A */
        else if (k->Code == 0x31 && k->Shift) CreateItem(TRUE);         /* Ctrl+Shift+N */
        else if (k->Code == 0x31) {                                     /* Ctrl+N: this folder in a new window */
            WCHAR here[260];
            wcscpy(here, Ex->CurPath);
            EXPLORER *e = NewExplorer();
            if (e != Ex) { OpenExplorer(e, here[0] ? here : NULL); return; }
        }
        ShInvalidateWindow(w);
        return;
    }
    if (k->Alt && k->Code == 0x1C) {                                   /* Alt+Enter: Properties */
        if (!Ex->CurPath[0] && Ex->CompSel >= 100) ShShowDriveProperties(Drives[Ex->CompSel - 100].Letter);
        else if (Ex->CurPath[0] && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count && SelCount() == 1) { WCHAR p[260]; EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p)); ShShowFileProperties(p); }
        else if (Ex->CurPath[0]) ShShowDriveProperties(Ex->CurPath[0]);
        return;
    }
    if (k->Alt && k->E0 && k->Code == 0x4B) { GoBack(); ShInvalidateWindow(w); return; }   /* Alt+Left */
    if (k->Alt && k->E0 && k->Code == 0x4D) { GoForward(); ShInvalidateWindow(w); return; }   /* Alt+Right */
    RECT c = ShClientRect(w);
    LONG cols = Ex->View == VIEW_DETAILS ? 1 : GridCols(c);
    LONG cur = Ex->Selected < 0 ? -1 : Ex->Selected;
    if (k->E0 && Ex->CurPath[0] && (k->Code == 0x48 || k->Code == 0x50 || k->Code == 0x4B || k->Code == 0x4D || k->Code == 0x47 || k->Code == 0x4F)) {
        LONG to = cur < 0 ? 0 : k->Code == 0x48 ? cur - cols : k->Code == 0x50 ? cur + cols : k->Code == 0x4B ? cur - 1
                : k->Code == 0x4D ? cur + 1 : k->Code == 0x47 ? 0 : (LONG)Ex->Count - 1;
        if (Ex->View == VIEW_DETAILS && (k->Code == 0x4B || k->Code == 0x4D)) to = cur < 0 ? 0 : cur;
        if (cur >= 0 && (to < 0 || to >= (LONG)Ex->Count) && (k->Code == 0x48 || k->Code == 0x50)) to = cur;
        MoveFocus(to, k->Shift);
        if (ShQuickLookOpen() && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) {   /* Quick Look follows */
            WCHAR p[260];
            EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
            ShQuickLookFollow(p);
        }
    }
    else if (k->Code == 0x1C) { if (Ex->CurPath[0]) OpenSelected(); else if (Ex->CompSel >= 0) Click(w, Ex->CompSel >= 100 ? EL_TILE + Ex->CompSel - 100 : EL_UFOLDER + Ex->CompSel, 0, 0, TRUE); }
    else if (k->Code == 0x0E && !k->E0) GoUp();
    else if (k->E0 && k->Code == 0x53) { ShiftHeld = k->Shift; DeleteSelected(); ShiftHeld = FALSE; }
    else if (k->Code == 0x3C && !k->E0) BeginRename();                 /* F2 */
    else if (k->Code == 0x39 && !k->E0 && Ex->CurPath[0] && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count && SelCount() == 1) {
        WCHAR p[260];                                                   /* Space: Quick Look (Milestone 36) */
        EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
        ShQuickLook(w, p);
        return;
    }
    else if (k->Code == 0x3F && !k->E0) Reload();                      /* F5 */
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    Ex = Of(w);
    RECT c = ShClientRect(w);
    LONG rows = VisibleRows(c);
    Ex->Scroll -= Ex->View == VIEW_DETAILS ? Delta / 40 : Delta / 120;
    Ex->Scroll = CLAMP(Ex->Scroll, 0, MAX(0, TotalRows(c) - rows));
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    Ex = Of(w);
    if (!w->Open) return;
    if (!w->Minimized && Ex->CurPath[0] && (Ex->View == VIEW_THUMBS || Ex->View == VIEW_FILMSTRIP)) {
        RECT c = ShClientRect(w);
        LONG sz = Ex->View == VIEW_THUMBS ? THUMB_SZ : FILM_SZ, cols = GridCols(c), rows = VisibleRows(c);
        WCHAR f[260];
        BOOLEAN made = FALSE;
        if (Ex->View == VIEW_FILMSTRIP && Ex->Selected >= 0 && Ex->Selected < (LONG)Ex->Count && ShIsPictureFileName(Ex->Entries[Ex->Selected].Name)) {
            RECT ct = ContentRect(c);
            LONG big = MIN(ct.right - ct.left - 32, FilmPreviewH(c) - 20);
            EntryPath((ULONG)Ex->Selected, f, ARRAYSIZE(f));
            if (big > 16) made = ThumbMake(f, big);
        }
        for (LONG i = Ex->Scroll * cols; !made && i < (LONG)Ex->Count && i < (Ex->Scroll + rows + 1) * cols; i++) {
            if (!ShIsPictureFileName(Ex->Entries[i].Name)) continue;
            EntryPath((ULONG)i, f, ARRAYSIZE(f));
            made = ThumbMake(f, sz);
        }
        if (made) ShInvalidateWindow(w);
    }
    if (InitFinished) {
        InitFinished = FALSE;
        Reload();
        if (NT_SUCCESS(InitResult)) {
            SetStatus("The disk is ready as drive C:. Double-click it to add folders and files.");
            ShPlaySound(SND_NOTIFY);
        } else {
            CHAR m[200], why[96];
            ShStatusText(InitResult, why, sizeof(why));
            _snprintf(m, sizeof(m), "ApexOS 2003 couldn't set up the disk.\n\n%s", why);
            ShErrorBox(Ex->W, "Disk Setup", m);
        }
    }
    /* a USB drive came or went */
    if (Ex->SeenGen != IoDriveGeneration) {
        BOOLEAN first = Ex->SeenGen == (ULONG)-1;
        Ex->SeenGen = IoDriveGeneration;
        ULONG before = 0;
        for (ULONG i = 0; i < DriveCount; i++) before |= 1u << (Drives[i].Letter - 'A');
        if (Ex->CurPath[0] && IoQueryDriveKind(Ex->CurPath[0]) == DRIVE_KIND_NONE) Ex->CurPath[0] = 0;
        Reload();
        for (ULONG i = 0; i < DriveCount; i++) {
            if (!first && !(before & (1u << (Drives[i].Letter - 'A'))) && Drives[i].Kind == DRIVE_KIND_REMOVABLE) {
                CHAR m[160], n[96];
                DriveName(&Drives[i], n, sizeof(n));
                _snprintf(m, sizeof(m), "%s is ready to use.", n);
                SetStatus(m);
                ShPlaySound(SND_NOTIFY);
            }
        }
    }
    static ULONGLONG lastStatusCheck;
    if (Ex->Status[0] && ShTicks() >= Ex->StatusUntil && ShTicks() - lastStatusCheck > 500) {
        lastStatusCheck = ShTicks();
        Ex->Status[0] = 0;
        if (!w->Minimized) ShInvalidate(StatusRect(ShClientRect(w)));
    }
}



/* a Computer window to open: the first one if it's closed, else another closed one (a new window,
   like Windows opening a folder from the desktop or the Start menu); all in use: the first */
static EXPLORER *NewExplorer(VOID)
{
    EXPLORER *e = NULL;
    for (int i = 0; i < MAX_EXPLORERS && !e; i++) if (!Explorers[i].W->Open) e = &Explorers[i];
    if (!e) return &Explorers[0];
    if (!e->Entries) e->Entries = ExAllocatePoolZero(NonPagedPool, sizeof(ENTRY) * MAX_ENTRIES, 'rpxE');
    /* a fresh window: Computer, nothing selected, no history; the view of the window it came from */
    e->Count = 0;
    e->CurPath[0] = 0;
    e->HistoryCount = 0;
    e->Selected = e->Anchor = -1;
    e->Scroll = 0;
    e->CompSel = -1;
    e->Renaming = FALSE;
    e->Status[0] = 0;
    e->Preview[0][0] = e->Preview[1][0] = e->Preview[2][0] = 0;
    e->View = Ex->View;
    e->SortBy = Ex->SortBy;
    strcpy(e->TitleBuf, "My Computer");
    e->W->Title = e->TitleBuf;
    if (e != &Explorers[0]) {
        /* cascade it from the window it came from, like Windows */
        PSHWINDOW from = Ex->W->Open ? Ex->W : &ExplorerWindow;
        RECT wa = ShWorkArea(), r = from->Rect;
        LONG w = r.right - r.left, h = r.bottom - r.top;
        LONG x = r.left + 26, y = r.top + 26;
        if (x + w > wa.right || y + h > wa.bottom) { x = wa.left + 40 + (LONG)(e - Explorers) * 8; y = wa.top + 30 + (LONG)(e - Explorers) * 8; }
        e->W->Rect = MakeRect(x, y, w, h);
        e->W->Maximized = e->W->Minimized = e->W->Snapped = FALSE;
        e->W->Elevated = FALSE;
    }
    return e;
}

static VOID OpenExplorer(EXPLORER *e, PCWSTR Path)
{
    Ex = e;
    if (!e->W->Open) {
        ShOpenWindow(e->W);
        Ex = e;
        if (Path && Path[0]) Navigate(Path, FALSE);   /* the checks (disc in the drive, someone else's folder) */
    } else {
        ShOpenWindow(e->W);
        Ex = e;
        if (Path) Navigate(Path, TRUE);
    }
    ShBringToFront(e->W);
}

VOID ExplorerOpenFolder(PCWSTR Path) { OpenExplorer(NewExplorer(), Path); }

/* "Computer" from the desktop, the Start menu or Run: a new window when one is open already */
VOID ExplorerOpenNew(VOID) { OpenExplorer(NewExplorer(), NULL); }

/* the Computer window used last (file operations ask whether it runs as administrator) */
PSHWINDOW ExplorerActiveWindow(VOID) { return Ex->W ? Ex->W : &ExplorerWindow; }

/* Apex Guest Additions: the folder a drop at (X, Y) goes into, when that's a Computer window */
BOOLEAN ExplorerFolderAt(LONG X, LONG Y, PWCHAR Out, ULONG Chars)
{
    BOOLEAN inClient = FALSE;
    PSHWINDOW at = ShWindowAtPoint(X, Y, &inClient);
    for (int i = 0; i < MAX_EXPLORERS; i++) {
        EXPLORER *e = &Explorers[i];
        if (!e->W || at != e->W || !e->W->Open || e->W->Minimized || !inClient) continue;
        WCHAR d[260];
        if (DropTarget(e->W, X, Y, d, ARRAYSIZE(d), FALSE) != SH_DROP_FOLDER || wcslen(d) >= Chars) return FALSE;
        wcscpy(Out, d);
        return TRUE;
    }
    return FALSE;
}

/* files changed (a copy finished, something was deleted): every open Computer window looks again */
VOID ExplorerRefresh(VOID)
{
    EXPLORER *keep = Ex;
    for (int i = 0; i < MAX_EXPLORERS; i++) {
        Ex = &Explorers[i];
        if (Ex->W && Ex->W->Open && !Ex->Renaming) Reload();
    }
    Ex = keep;
}

static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    Ex = Of(w);
    if (Ex->Renaming) CommitRename();
    Ex->PropsDrive = 0;
    Ex->MenuUf = -1;
    static SH_MENU_ITEM newm[3], viewm[4], sortm[4];
    newm[0] = (SH_MENU_ITEM){ "Folder", CM_NEWFOLDER };
    newm[1] = (SH_MENU_ITEM){ NULL, 0 };
    newm[2] = (SH_MENU_ITEM){ "Text Document", CM_NEWFILE };
    viewm[0] = (SH_MENU_ITEM){ "Thumbnails", CM_VIEW_THUMBS, FALSE, Ex->View == VIEW_THUMBS, .Radio = TRUE };
    viewm[1] = (SH_MENU_ITEM){ "Filmstrip", CM_VIEW_FILM, FALSE, Ex->View == VIEW_FILMSTRIP, .Radio = TRUE };
    viewm[2] = (SH_MENU_ITEM){ "Large Icons", CM_VIEW_ICONS, FALSE, Ex->View == VIEW_ICONS, .Radio = TRUE };
    viewm[3] = (SH_MENU_ITEM){ "Details", CM_VIEW_DETAILS, FALSE, Ex->View == VIEW_DETAILS, .Radio = TRUE };
    static const PCSTR sorts[] = { "Name", "Date modified", "Type", "Size" };
    for (int i = 0; i < 4; i++) sortm[i] = (SH_MENU_ITEM){ sorts[i], CM_SORT_NAME + i, FALSE, Ex->SortBy == (ULONG)i, .Radio = TRUE };
    LONG dv = id >= EL_NAV && id < EL_NAV + (int)NavCount() ? NavDrive((ULONG)(id - EL_NAV)) : -1;
    int nuf = id >= EL_NAV && id < EL_NAV + (int)NavCount() ? NavUserFolder((ULONG)(id - EL_NAV)) : -1;
    if ((id >= EL_TILE && id < EL_TILE + (int)DriveCount) || dv >= 0) {
        Ex->PropsDrive = id >= EL_TILE ? Drives[id - EL_TILE].Letter : Drives[dv].Letter;
        if (id >= EL_TILE) Ex->CompSel = 100 + (id - EL_TILE);
        static const SH_MENU_ITEM drive[] = { { "Open", CM_OPEN, .Bold = TRUE }, { NULL, 0 }, { "Refresh", CM_REFRESH },
                                              { NULL, 0 }, { "Properties", CM_DRIVEPROPS } };
        ShShowPopupMenu(w, drive, ARRAYSIZE(drive), x, y);
    } else if ((id >= EL_UFOLDER && id < EL_UFOLDER + UF_COUNT) || nuf >= 0) {
        Ex->MenuUf = nuf >= 0 ? nuf : id - EL_UFOLDER;
        if (id >= EL_UFOLDER) Ex->CompSel = Ex->MenuUf;
        static const SH_MENU_ITEM uf[] = { { "Open", CM_OPENUF, .Bold = TRUE } };
        ShShowPopupMenu(w, uf, ARRAYSIZE(uf), x, y);
    } else if (Ex->CurPath[0] && (id >= EL_ITEM || id == EL_CONTENT)) {
        if (id >= EL_ITEM && !Ex->Entries[id - EL_ITEM].Sel) SelectOnly(id - EL_ITEM);
        else if (id >= EL_ITEM) Ex->Selected = id - EL_ITEM;
        if (id == EL_CONTENT) { SelectNone(); Ex->Selected = -1; LoadPreview(); }
        ULONG n = SelCount();
        SH_MENU_ITEM m[20];
        ULONG k = 0;
        static SH_MENU_ITEM sendm[2];
        sendm[0] = (SH_MENU_ITEM){ "Compressed (zipped) folder", CM_SENDZIP };
        sendm[1] = (SH_MENU_ITEM){ "CD Drive", CM_SENDCD };          /* ApexOS 2003: to the CD Writing Wizard */
        if (n && Ex->InZip) {
            ENTRY *e = &Ex->Entries[Ex->Selected];
            BOOLEAN one = n == 1;
            m[k++] = (SH_MENU_ITEM){ "Open", CM_OPEN, !one, .Bold = TRUE };
            m[k++] = (SH_MENU_ITEM){ IsDir(e) || !one ? "Extract..." : "Extract to...", CM_ZIPEXTRACTSEL };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Copy\tCtrl+C", CM_COPY };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Delete\tDel", CM_DELETE };
        } else if (n) {
            ENTRY *e = &Ex->Entries[Ex->Selected];
            BOOLEAN one = n == 1, file = one && !IsDir(e) && !e->Shortcut;
            BOOLEAN exe = one && !IsDir(e) && !_wcsicmp(Ext(e->Name), L"exe");
            BOOLEAN folder = one && IsDir(e), zip = one && IsZipEntry(e);
            m[k++] = (SH_MENU_ITEM){ "Open", CM_OPEN, !one, .Bold = TRUE };
            if (folder) m[k++] = (SH_MENU_ITEM){ "Open in new window", CM_NEWWINDOW };
            else if (zip) {
                m[k++] = (SH_MENU_ITEM){ "Open with ApexZIP", CM_APEXZIP };
                m[k++] = (SH_MENU_ITEM){ "Extract All...", CM_EXTRACTALL };
            } else m[k++] = (SH_MENU_ITEM){ "Open with Notepad", CM_NOTEPAD, !file };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Send to", 0, .Sub = sendm, .SubCount = 2, .Disabled = OnCd() };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Cut\tCtrl+X", CM_CUT };
            m[k++] = (SH_MENU_ITEM){ "Copy\tCtrl+C", CM_COPY };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Create shortcut on desktop", CM_SHORTCUT, !exe };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Delete\tDel", CM_DELETE };
            m[k++] = (SH_MENU_ITEM){ "Rename\tF2", CM_RENAME, !one };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Properties\tAlt+Enter", CM_FILEPROPS, !one };
        } else {
            m[k++] = (SH_MENU_ITEM){ "View", 0, .Sub = viewm, .SubCount = 4 };
            m[k++] = (SH_MENU_ITEM){ "Sort by", 0, .Sub = sortm, .SubCount = 4 };
            m[k++] = (SH_MENU_ITEM){ "Refresh\tF5", CM_REFRESH };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Paste\tCtrl+V", CM_PASTE, !ShFileClipboardHas() };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            if (Ex->InZip) m[k++] = (SH_MENU_ITEM){ "Extract All...", CM_EXTRACTALL };
            else m[k++] = (SH_MENU_ITEM){ "New", 0, .Sub = newm, .SubCount = 3 };
            m[k++] = (SH_MENU_ITEM){ "Select all\tCtrl+A", CM_SELECTALL, !Ex->Count };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Up one level", CM_UP };
            if (!Ex->InZip) m[k++] = (SH_MENU_ITEM){ "Properties", CM_PROPERTIES };
        }
        ShShowPopupMenu(w, m, k, x, y);
    } else if (!Ex->CurPath[0] && id == EL_CONTENT) {
        static const SH_MENU_ITEM comp[] = { { "Refresh", CM_REFRESH, FALSE } };
        ShShowPopupMenu(w, comp, ARRAYSIZE(comp), x, y);
    }
    ShInvalidateWindow(w);
}

static VOID MenuCommand(PSHWINDOW w, int Cmd)
{
    Ex = Of(w);
    switch (Cmd) {
    case CM_CUT: ClipSelected(TRUE); break;
    case CM_COPY: ClipSelected(FALSE); break;
    case CM_PASTE: Paste(); break;
    case CM_SELECTALL: SelectAll(); break;
    case CM_DRIVEPROPS: ShShowDriveProperties(Ex->PropsDrive); return;
    case CM_PROPERTIES: if (Ex->CurPath[0]) ShShowDriveProperties(Ex->CurPath[0]); return;
    case CM_FILEPROPS:
        if (Ex->CurPath[0] && !Ex->InZip && Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) { WCHAR p[260]; EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p)); ShShowFileProperties(p); }
        return;
    case CM_OPENUF: OpenUserFolder(Ex->MenuUf); break;
    case CM_FAV: case CM_FAV + 1: case CM_FAV + 2: case CM_FAV + 3: case CM_FAV + 4: case CM_FAV + 5: OpenUserFolder(Cmd - CM_FAV); break;
    case CM_NEWWINDOW:
        if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count && IsDir(&Ex->Entries[Ex->Selected])) {
            WCHAR p[260];
            EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
            EXPLORER *e = NewExplorer();
            if (e != Ex) { OpenExplorer(e, p); return; }
            Navigate(p, TRUE);
        }
        break;
    case CM_OPEN:
        if (Ex->PropsDrive) {                                          /* a drive's menu */
            WCHAR root[] = L"X:\\";
            root[0] = Ex->PropsDrive;
            Ex->PropsDrive = 0;
            Navigate(root, TRUE);
        } else OpenSelected();
        break;
    case CM_RENAME: BeginRename(); break;
    case CM_EXTRACTALL:
        if (Ex->InZip) ShExtractAllPrompt(w, Ex->ZipFile);
        else if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) { WCHAR p[260]; EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p)); ShExtractAllPrompt(w, p); }
        return;
    case CM_APEXZIP:
        if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) { WCHAR p[260]; EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p)); ApexZipOpenFile(p); }
        return;
    case CM_SENDCD: {
        static WCHAR buf[FO_MAX_ITEMS][260];
        PCWSTR p[FO_MAX_ITEMS];
        ULONG n = SelPaths(buf, p, FO_MAX_ITEMS);
        CdSendFiles(p, n);
        return;
    }
    case CM_SENDZIP: {
        static WCHAR buf[FO_MAX_ITEMS][260];
        PCWSTR p[FO_MAX_ITEMS];
        ULONG n = SelPaths(buf, p, FO_MAX_ITEMS);
        if (n) ShCompressItems(w, p, n);
        return;
    }
    case CM_ZIPEXTRACTSEL:
        if (Ex->InZip) ZipExtractSelected(w);
        return;
    case CM_NOTEPAD:
        if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) {
            WCHAR p[260];
            EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
            NotepadOpenFile(p);
            return;
        }
        break;
    case CM_SHORTCUT:
        if (Ex->Selected >= 0 && (ULONG)Ex->Selected < Ex->Count) {
            WCHAR p[260];
            CHAR target[300], name[128];
            EntryPath((ULONG)Ex->Selected, p, ARRAYSIZE(p));
            ShUtf16ToUtf8(target, sizeof(target), p, (ULONG)wcslen(p));
            strncpy(name, Ex->Entries[Ex->Selected].Utf8, sizeof(name) - 1);
            name[sizeof(name) - 1] = 0;
            PCHAR dot = strrchr(name, '.');
            if (dot) *dot = 0;
            if (NT_SUCCESS(ShCreateDesktopShortcut(name, target))) SetStatus("A shortcut is on the desktop.");
            else ShErrorBox(w, "Create Shortcut", "The shortcut couldn't be made: the desktop folder isn't available.");
        }
        break;
    case CM_DELETE: DeleteSelected(); break;
    case CM_NEWFOLDER: CreateItem(TRUE); break;
    case CM_NEWFILE: CreateItem(FALSE); break;
    case CM_UP: GoUp(); break;
    case CM_REFRESH: Reload(); break;
    case CM_FOLDERSBAR: Ex->Folders = !Ex->Folders; break;
    case CM_GOBACK: GoBack(); break;
    case CM_GOFWD: GoForward(); break;
    case CM_GOCOMPUTER: Navigate(L"", TRUE); break;
    case CM_CLOSE: ShRequestClose(w); return;
    case CM_FOLDEROPTS: FolderOptionsOpen(); return;
    case CM_ABOUT: ShOpenWindow(&ApxVerWindow); return;
    case CM_INVERT: for (ULONG i = 0; i < Ex->Count; i++) Ex->Entries[i].Sel = !Ex->Entries[i].Sel; break;
    case CM_VIEW_ICONS: case CM_VIEW_DETAILS: case CM_VIEW_THUMBS: case CM_VIEW_FILM:
        Ex->View = Cmd == CM_VIEW_ICONS ? VIEW_ICONS : Cmd == CM_VIEW_DETAILS ? VIEW_DETAILS : Cmd == CM_VIEW_THUMBS ? VIEW_THUMBS : VIEW_FILMSTRIP;
        Ex->Scroll = 0; EnsureVisible(); break;
    case CM_SORT_NAME: case CM_SORT_DATE: case CM_SORT_TYPE: case CM_SORT_SIZE: Ex->SortBy = (ULONG)(Cmd - CM_SORT_NAME); Reload(); break;
    default: break;
    }
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    Ex = Of(w);
    ULONGLONG t0 = KeQueryTickCount();
    if (IoQueryDriveKind('C') == DRIVE_KIND_FIXED) ShEnsureUserFolders();
    ULONGLONG t1 = KeQueryTickCount();
    Ex->SeenGen = IoDriveGeneration;                     /* loaded now: the first tick needn't load it again */
    Reload();
    DbgPrint("Explorer: opened in %u ms (user folders checked in %u ms)\n", (ULONG)(KeQueryTickCount() - t0), (ULONG)(t1 - t0));
}

VOID ExplorerInitialize(VOID)
{
    for (int i = 0; i < MAX_EXPLORERS; i++) {
        EXPLORER *e = &Explorers[i];
        SHWINDOW *w = i ? &MoreWindows[i - 1] : &ExplorerWindow;
        e->W = w;
        e->Selected = e->Anchor = -1;
        e->View = VIEW_ICONS;
        e->SortBy = SORT_NAME;
        e->CompSel = -1;
        e->BandRow = -1;
        e->MenuUf = -1;
        e->SeenGen = (ULONG)-1;
        strcpy(e->TitleBuf, "My Computer");
        w->Title = e->TitleBuf;
        w->Icon = ShIcons.Pc;
        w->Rect = MakeRect(250, 52, 760, 540);
        w->MinW = 680;
        w->MinH = 420;
        w->ContextMenu = ContextMenu;
        w->MenuCommand = MenuCommand;
        w->Paint = Paint;
        w->HitTest = HitTest;
        w->Click = Click;
        w->Drag = Drag;
        w->Key = Key;
        w->Wheel = Wheel;
        w->Tick = Tick;
        w->Opened = Opened;
        ShSetDropTarget(w, DropTarget);
        if (i) ShRegisterWindow(w);            /* the shell registers the first one itself */
    }
    Explorers[0].Entries = ExAllocatePoolZero(NonPagedPool, sizeof(ENTRY) * MAX_ENTRIES, 'rpxE');
}
