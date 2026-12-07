/*
 * garbage.c - the Garbage Bin, ApexOS's Recycle Bin.
 *
 * Deleting something on a writable drive (the hard disk, a floppy, a USB
 * stick...) moves it into X:\Garbage\<your folder> on that same drive (one
 * bin per account and drive, like X:\$Recycle.Bin\<SID>) under a numbered
 * name, and that drive's INFO.TXT remembers where it came from, when it was
 * deleted and how big it was. The Garbage Bin window shows the bins of every
 * drive together; from there you can put things back, or empty it to delete
 * them for good. Shift+Delete skips the bin, and CDs can't be changed anyway.
 */
#include "shell.h"

#define MAX_GARBAGE 200
#define ROW_H       22

typedef struct _GARBAGE_ITEM {
    ULONG Id;
    BOOLEAN Dir;
    ULONGLONG Size;
    LARGE_INTEGER When;
    WCHAR Original[260];
} GARBAGE_ITEM;

static GARBAGE_ITEM *Items;
static ULONG ItemCount, NextId = 1;
static BOOLEAN Loaded;
static CHAR LoadedFor[64] = "\x01";      /* whose bin is in memory */
static ULONG DirtyDrives;                 /* bit n: drive 'A'+n needs its INFO.TXT written */

SHWINDOW GarbageWindow;

/* ------------------------------------------------------------ where the bin is */
static WCHAR UpDrive(PCWSTR Path) { return Path && Path[0] && Path[1] == ':' ? RtlUpcaseUnicodeChar(Path[0]) : 0; }

/* drives that get a bin: hard disks and USB drives. Not CDs, and not floppies: like Windows,
   deleting from a floppy is for good, and looking for a bin there at every sign-in made an empty
   floppy drive spin and seek (slow on some virtual machines: a long wait at the log-on box) */
static BOOLEAN DriveHasBin(WCHAR Drive)
{
    if (Drive < 'A' || Drive > 'Z') return FALSE;
    if (Drive == 'C' && KeHasBootOption("/NODISK")) return FALSE;
    ULONG k = IoQueryDriveKind(Drive);
    return k == DRIVE_KIND_FIXED || k == DRIVE_KIND_REMOVABLE;
}

static BOOLEAN GarbageDirOn(WCHAR Drive, PWCHAR Out, ULONG Chars, BOOLEAN Create)
{
    if (!DriveHasBin(Drive)) return FALSE;
    WCHAR who[64];
    RtlAnsiToUnicode(who, ARRAYSIZE(who), ShUserFolder[0] ? ShUserFolder : ShUserName[0] ? ShUserName : "Default");
    for (PWCHAR p = who; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p)) *p = '_';
    WCHAR path[260] = L"C:\\Garbage";
    path[0] = Drive;
    for (ULONG i = 0; i < 2; i++) {
        if (i) ShJoinPath(path, ARRAYSIZE(path), path, who);
        HANDLE h;
        NTSTATUS st = Create ? ZwCreateFile(&h, path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL)
                             : ZwOpenFile(&h, path, FILE_DIRECTORY_FILE);
        if (!NT_SUCCESS(st)) return FALSE;
        ZwClose(h);
    }
    if (wcslen(path) >= Chars) return FALSE;
    wcscpy(Out, path);
    return TRUE;
}

BOOLEAN ShGarbageDir(PWCHAR Out, ULONG Chars, BOOLEAN Create) { return GarbageDirOn('C', Out, Chars, Create); }

static BOOLEAN UpPrefix(PCWSTR Path, PCWSTR Prefix)
{
    SIZE_T n = wcslen(Prefix);
    for (SIZE_T i = 0; i < n; i++) if (RtlUpcaseUnicodeChar(Path[i]) != RtlUpcaseUnicodeChar(Prefix[i])) return FALSE;
    return Path[n] == 0 || Path[n] == '\\';
}

BOOLEAN ShIsInGarbage(PCWSTR Path) { return UpDrive(Path) && UpPrefix(Path + 2, L"\\Garbage"); }

/* things on a writable drive (but not a bin itself) go to that drive's bin */
BOOLEAN ShCanRecycle(PCWSTR Path)
{
    WCHAR drive = UpDrive(Path);
    if (!drive || Path[2] != '\\' || !Path[3]) return FALSE;
    if (ShIsInGarbage(Path)) return FALSE;
    WCHAR d[260];
    return GarbageDirOn(drive, d, ARRAYSIZE(d), TRUE);
}

static VOID ItemPath(GARBAGE_ITEM *g, PWCHAR Out)
{
    WCHAR dir[260], name[24];
    Out[0] = 0;
    if (!GarbageDirOn(UpDrive(g->Original), dir, ARRAYSIZE(dir), FALSE)) return;
    _snwprintf(name, ARRAYSIZE(name), L"D%u", g->Id);
    ShJoinPath(Out, 260, dir, name);
}

/* ------------------------------------------------------------ INFO.TXT */
static VOID LoadDrive(WCHAR Drive);

static VOID Load(VOID)
{
    if (Loaded && !strcmp(LoadedFor, ShUserFolder)) return;
    if (!Items) Items = ExAllocatePoolZero(NonPagedPool, sizeof(GARBAGE_ITEM) * MAX_GARBAGE, 'braG');
    Loaded = TRUE;
    strcpy(LoadedFor, ShUserFolder);
    ItemCount = 0;
    NextId = 1;
    DirtyDrives = 0;
    if (!Items) return;
    for (WCHAR drive = 'A'; drive <= 'Z'; drive++) LoadDrive(drive);
}

static VOID LoadDrive(WCHAR Drive)
{
    WCHAR dir[260], info[260];
    if (!GarbageDirOn(Drive, dir, ARRAYSIZE(dir), FALSE)) return;
    ShJoinPath(info, ARRAYSIZE(info), dir, L"INFO.TXT");
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(info, &data, &size))) return;
    PCHAR p = data, end = p + size;
    while (p < end && ItemCount < MAX_GARBAGE) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR b[600];
        ULONG n = MIN((ULONG)(p - line), (ULONG)sizeof(b) - 1);
        memcpy(b, line, n);
        b[n] = 0;
        if (n && b[n - 1] == '\r') b[n - 1] = 0;
        p++;
        /* Id|Dir|Size|Time|Original path (UTF-8) */
        PCHAR f[5];
        ULONG k = 0;
        f[k++] = b;
        for (PCHAR q = b; *q && k < 5; q++) if (*q == '|') { *q = 0; f[k++] = q + 1; }
        if (k < 5 || b[0] == ';') continue;
        GARBAGE_ITEM *g = &Items[ItemCount];
        memset(g, 0, sizeof(*g));
        ULONGLONG v[4] = { 0 };
        for (ULONG i = 0; i < 4; i++) for (PCHAR q = f[i]; *q >= '0' && *q <= '9'; q++) v[i] = v[i] * 10 + (ULONG)(*q - '0');
        g->Id = (ULONG)v[0];
        g->Dir = v[1] != 0;
        g->Size = v[2];
        g->When.QuadPart = (LONGLONG)v[3];
        RtlAnsiToUnicode(g->Original, ARRAYSIZE(g->Original), f[4]);
        if (!g->Id || UpDrive(g->Original) != Drive) continue;       /* each drive's bin only holds its own things */
        WCHAR where[260];
        ItemPath(g, where);
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, where, 0))) continue;          /* gone: drop the record */
        ZwClose(h);
        if (g->Id >= NextId) NextId = g->Id + 1;
        ItemCount++;
    }
    ExFreePool(data);
}

static VOID SaveDrive(WCHAR Drive)
{
    WCHAR dir[260], info[260];
    if (!GarbageDirOn(Drive, dir, ARRAYSIZE(dir), TRUE)) return;
    ShJoinPath(info, ARRAYSIZE(info), dir, L"INFO.TXT");
    ULONG cap = 80 + ItemCount * 600;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, cap, 'braG');
    if (!t) return;
    int n = _snprintf(t, cap, "; ApexOS 2003 Garbage Bin: Id|Folder|Size|Deleted|Original location\r\n");
    for (ULONG i = 0; i < ItemCount; i++) {
        if (UpDrive(Items[i].Original) != Drive) continue;
        CHAR orig[520];
        ShUtf16ToUtf8(orig, sizeof(orig), Items[i].Original, (ULONG)wcslen(Items[i].Original));
        n += _snprintf(t + n, cap - n, "%u|%u|%I64u|%I64u|%s\r\n", Items[i].Id, Items[i].Dir ? 1 : 0, Items[i].Size,
                       (ULONGLONG)Items[i].When.QuadPart, orig);
    }
    IoWriteWholeFile(info, t, (ULONG)n);
    ExFreePool(t);
}

static VOID MarkDirty(PCWSTR Path) { WCHAR d = UpDrive(Path); if (d >= 'A' && d <= 'Z') DirtyDrives |= 1u << (d - 'A'); }

static VOID Save(VOID)
{
    for (WCHAR d = 'A'; d <= 'Z'; d++)
        if (DirtyDrives & (1u << (d - 'A'))) SaveDrive(d);
    DirtyDrives = 0;
}

ULONG ShGarbageCount(VOID) { Load(); return ItemCount; }

/* ------------------------------------------------------------ file helpers */
static ULONGLONG TreeSize(PCWSTR Path, ULONG Depth, PBOOLEAN IsDir)
{
    HANDLE h;
    if (Depth > 24 || !NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return 0;
    FILE_STANDARD_INFORMATION si;
    ULONGLONG total = 0;
    if (NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation))) {
        if (IsDir) *IsDir = si.Directory;
        if (!si.Directory) total = si.EndOfFile.QuadPart;
        else {
            PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'braG');
            PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 520, 'braG');
            ULONG got;
            BOOLEAN restart = TRUE;
            while (buf && child && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
                restart = FALSE;
                PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
                for (;;) {
                    WCHAR name[128];
                    ULONG n = MIN(d->FileNameLength / 2, 127u);
                    memcpy(name, d->FileName, n * 2);
                    name[n] = 0;
                    if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        ShJoinPath(child, 260, Path, name);
                        total += TreeSize(child, Depth + 1, NULL);
                    } else total += d->EndOfFile.QuadPart;
                    if (!d->NextEntryOffset) break;
                    d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
                }
            }
            if (buf) ExFreePool(buf);
            if (child) ExFreePool(child);
        }
    }
    ZwClose(h);
    return total;
}

static NTSTATUS MoveTo(PCWSTR Src, PCWSTR Dst)
{
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Src, 0);
    if (!NT_SUCCESS(st)) return st;
    UCHAR buf[sizeof(FILE_RENAME_INFORMATION) + 520];
    FILE_RENAME_INFORMATION *r = (FILE_RENAME_INFORMATION *)buf;
    r->ReplaceIfExists = FALSE;
    r->RootDirectory = NULL;
    PCWSTR rel = Dst + 2;                       /* volume-relative: "\Dir\Name" */
    r->FileNameLength = (ULONG)wcslen(rel) * 2;
    memcpy(r->FileName, rel, r->FileNameLength + 2);
    st = ZwSetInformationFile(h, r, sizeof(buf), FileRenameInformation);
    ZwClose(h);
    return st;
}

static NTSTATUS DeleteTree(PCWSTR Path, ULONG Depth)
{
    if (Depth > 24) return STATUS_UNSUCCESSFUL;
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    FILE_STANDARD_INFORMATION si;
    ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation);
    if (si.Directory) {
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'braG');
        PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 520, 'braG');
        ULONG got;
        while (buf && child && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, TRUE, &got))) {
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            ShJoinPath(child, 260, Path, name);
            st = DeleteTree(child, Depth + 1);
            if (!NT_SUCCESS(st)) break;
        }
        if (buf) ExFreePool(buf);
        if (child) ExFreePool(child);
        if (!NT_SUCCESS(st)) { ZwClose(h); return st; }
    }
    FILE_DISPOSITION_INFORMATION del = { TRUE };
    st = ZwSetInformationFile(h, &del, sizeof(del), FileDispositionInformation);
    ZwClose(h);
    return st;
}

static VOID MakeParents(PCWSTR Path)
{
    WCHAR p[260];
    wcsncpy(p, Path, 259);
    p[259] = 0;
    for (PWCHAR c = p + 3; *c; c++) {
        if (*c != '\\') continue;
        *c = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, p, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        *c = '\\';
    }
}

/* ------------------------------------------------------------ recycling and restoring */
NTSTATUS ShRecycle(PCWSTR Path)
{
    Load();
    if (!ShCanRecycle(Path)) return STATUS_NOT_SUPPORTED;
    if (ItemCount >= MAX_GARBAGE) return STATUS_DISK_FULL;
    GARBAGE_ITEM *g = &Items[ItemCount];
    memset(g, 0, sizeof(*g));
    g->Id = NextId;
    wcsncpy(g->Original, Path, 259);
    g->Size = TreeSize(Path, 0, &g->Dir);
    KeQuerySystemTime(&g->When);
    WCHAR where[260];
    ItemPath(g, where);
    NTSTATUS st = MoveTo(Path, where);
    if (!NT_SUCCESS(st)) return st;
    NextId++;
    ItemCount++;
    MarkDirty(Path);
    Save();
    DbgPrint("Garbage: D%u <- %S\n", g->Id, Path);
    return STATUS_SUCCESS;
}

/* each item on a writable drive goes to the bin; anything else is reported back */
VOID ShRecycleItems(PCWSTR const *Paths, ULONG Count)
{
    ULONG done = 0;
    for (ULONG i = 0; i < Count; i++) {
        NTSTATUS st = ShRecycle(Paths[i]);
        if (NT_SUCCESS(st)) { done++; continue; }
        CHAR m[400], n[200], why[96];
        PCWSTR leaf = ShLeafName(Paths[i]);
        ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "Couldn't move \"%s\" to the Garbage Bin.\n\n%s", n, why);
        ShErrorBox(NULL, "Garbage Bin", m);
        break;
    }
    ShFilesChanged();                           /* (no sound: Empty Garbage Bin's is for emptying it) */
    if (GarbageWindow.Open) ShInvalidateWindow(&GarbageWindow);
}

static NTSTATUS Restore(ULONG i)
{
    GARBAGE_ITEM *g = &Items[i];
    WCHAR where[260], to[260];
    ItemPath(g, where);
    wcscpy(to, g->Original);
    MakeParents(to);
    /* a new item took the name meanwhile: "name (2).txt" */
    for (ULONG n = 2; n < 100; n++) {
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, to, 0))) break;
        ZwClose(h);
        PCWSTR leaf = ShLeafName(g->Original);
        PCWSTR dot = NULL;
        if (!g->Dir) for (PCWSTR c = leaf; *c; c++) if (*c == '.') dot = c;
        SIZE_T dirlen = (SIZE_T)(leaf - g->Original);
        WCHAR stem[128];
        SIZE_T sl = dot ? (SIZE_T)(dot - leaf) : wcslen(leaf);
        sl = MIN(sl, (SIZE_T)120);
        memcpy(stem, leaf, sl * 2);
        stem[sl] = 0;
        memcpy(to, g->Original, dirlen * 2);
        _snwprintf(to + dirlen, 260 - dirlen, L"%s (%u)%s", stem, n, dot ? dot : L"");
    }
    NTSTATUS st = MoveTo(where, to);
    if (!NT_SUCCESS(st)) return st;
    DbgPrint("Garbage: D%u -> %S\n", g->Id, to);
    MarkDirty(g->Original);
    for (ULONG k = i; k + 1 < ItemCount; k++) Items[k] = Items[k + 1];
    ItemCount--;
    return STATUS_SUCCESS;
}

static NTSTATUS Destroy(ULONG i)
{
    WCHAR where[260];
    ItemPath(&Items[i], where);
    NTSTATUS st = DeleteTree(where, 0);
    if (!NT_SUCCESS(st) && st != STATUS_OBJECT_NAME_NOT_FOUND) return st;
    MarkDirty(Items[i].Original);
    for (ULONG k = i; k + 1 < ItemCount; k++) Items[k] = Items[k + 1];
    ItemCount--;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ the window */
enum { GB_EMPTY = EL_FIRST, GB_RESTORE, GB_ROW = 100 };
static int Sel = -1, Scroll;

static RECT ToolRect(RECT c, int id)
{
    return id == GB_EMPTY ? MakeRect(c.left + 8, c.top + 6, 170, 26) : MakeRect(c.left + 184, c.top + 6, 150, 26);
}
static RECT ListRect(RECT c) { return (RECT){ c.left, c.top + 66, c.right, c.bottom - 24 }; }
static const LONG Cols[] = { 0, 200, 420, 560 };

static VOID Sort(VOID)                         /* newest first */
{
    for (ULONG i = 1; i < ItemCount; i++)
        for (ULONG k = i; k && Items[k - 1].When.QuadPart < Items[k].When.QuadPart; k--) {
            GARBAGE_ITEM t = Items[k]; Items[k] = Items[k - 1]; Items[k - 1] = t;
        }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    Load();
    GdiFillRect(s, c, RGB(255, 255, 255));
    /* the command bar */
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 38), RGB(245, 249, 253), RGB(222, 232, 244));
    GdiFillRect(s, MakeRect(c.left, c.top + 38, c.right - c.left, 1), RGB(190, 205, 222));
    BOOLEAN any = ItemCount != 0;
    ShDrawFlatButton(s, ToolRect(c, GB_EMPTY), "Empty the Garbage Bin", w->Hot == GB_EMPTY, w->Pressed == GB_EMPTY, any);
    ShDrawFlatButton(s, ToolRect(c, GB_RESTORE), Sel >= 0 ? "Restore this item" : "Restore all items",
                     w->Hot == GB_RESTORE, w->Pressed == GB_RESTORE, any);
    /* column headings */
    RECT l = ListRect(c);
    static const PCSTR heads[] = { "Name", "Original Location", "Date Deleted", "Size" };
    GdiFillRect(s, MakeRect(c.left, c.top + 39, c.right - c.left, 26), RGB(250, 251, 253));
    for (int k = 0; k < 4; k++) {
        FontDraw(s, Apxw.FontUi, c.left + 10 + Cols[k], c.top + 57, heads[k], RGB(70, 80, 100));
        if (k) GdiFillRect(s, MakeRect(c.left + Cols[k], c.top + 43, 1, 18), RGB(220, 226, 234));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + 65, c.right - c.left, 1), RGB(226, 232, 240));
    RECT clip = s->Clip, lc;
    if (IntersectRect(&lc, &clip, &l)) {
        GdiSetClip(s, &lc);
        if (!any) {
            GdiDrawImageScaled(s, ShIcons.Garbage, MakeRect((l.left + l.right) / 2 - 24, l.top + 40, 48, 48), 160);
            PCSTR t = "The Garbage Bin is empty.";
            FontDraw(s, Apxw.FontUi, (l.left + l.right - FontMeasure(Apxw.FontUi, t)) / 2, l.top + 112, t, RGB(110, 120, 135));
        }
        for (ULONG i = 0; i < ItemCount; i++) {
            RECT r = MakeRect(l.left + 2, l.top + 2 + ((LONG)i - Scroll) * ROW_H, l.right - l.left - 4, ROW_H);
            if (r.bottom < l.top || r.top > l.bottom) continue;
            ShDrawSelection(s, r, Sel == (int)i, w->Hot == GB_ROW + (int)i);
            GARBAGE_ITEM *g = &Items[i];
            PCWSTR leaf = ShLeafName(g->Original);
            CHAR n[200], loc[300], when[64], size[32];
            ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
            ULONG dl = (ULONG)(leaf - g->Original);
            if (dl > 3) dl--;                     /* "C:\Users\Alex\Desktop", but keep "C:\" */
            ShUtf16ToUtf8(loc, sizeof(loc), g->Original, dl);
            ShFormatTime(when, sizeof(when), g->When);
            if (g->Dir && !g->Size) strcpy(size, "");
            else ShFormatSize(size, sizeof(size), g->Size);
            PAPXIMAGE ic = g->Dir ? ShIcons.Folder16 : ShIsTextFileName(leaf) ? ShIcons.Txt16 : ShIsPictureFileName(leaf) ? ShIcons.Picture16 : ShIcons.Doc16;
            GdiDrawImage(s, ic, r.left + 6, r.top + 3, 255);
            FontDrawFit(s, Apxw.FontUi, r.left + 28, r.top + 16, n, RGB(20, 24, 30), Cols[1] - 34);
            FontDrawFit(s, Apxw.FontUi, l.left + 10 + Cols[1], r.top + 16, loc, RGB(70, 78, 90), Cols[2] - Cols[1] - 14);
            FontDrawFit(s, Apxw.FontUi, l.left + 10 + Cols[2], r.top + 16, when, RGB(70, 78, 90), Cols[3] - Cols[2] - 14);
            FontDraw(s, Apxw.FontUi, l.left + 10 + Cols[3], r.top + 16, size, RGB(70, 78, 90));
        }
        GdiSetClip(s, &clip);
    }
    /* the status bar */
    GdiFillRect(s, MakeRect(c.left, c.bottom - 24, c.right - c.left, 24), RGB(241, 245, 250));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 24, c.right - c.left, 1), RGB(214, 222, 232));
    CHAR st[96];
    ULONGLONG total = 0;
    for (ULONG i = 0; i < ItemCount; i++) total += Items[i].Size;
    CHAR ts[32];
    ShFormatSize(ts, sizeof(ts), total);
    if (ItemCount) _snprintf(st, sizeof(st), "%u item%s (%s)", ItemCount, ItemCount == 1 ? "" : "s", ts);
    else strcpy(st, "0 items");
    FontDraw(s, Apxw.FontUi, c.left + 10, c.bottom - 7, st, RGB(60, 70, 85));
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = ToolRect(c, GB_EMPTY); if (PtInRect(&r, x, y)) return GB_EMPTY;
    r = ToolRect(c, GB_RESTORE); if (PtInRect(&r, x, y)) return GB_RESTORE;
    RECT l = ListRect(c);
    if (PtInRect(&l, x, y)) {
        LONG i = (y - l.top - 2) / ROW_H + Scroll;
        if (i >= 0 && (ULONG)i < ItemCount) return GB_ROW + (int)i;
    }
    return 0;
}

static VOID Changed(VOID)
{
    Save();
    if (Sel >= (int)ItemCount) Sel = (int)ItemCount - 1;
    ShInvalidateWindow(&GarbageWindow);
    ShFilesChanged();
}

static VOID RestoreSelectedOrAll(VOID)
{
    Load();
    NTSTATUS st = STATUS_SUCCESS;
    if (Sel >= 0 && (ULONG)Sel < ItemCount) { st = Restore((ULONG)Sel); Sel = -1; }
    else while (ItemCount && NT_SUCCESS(st)) st = Restore(0);
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "Couldn't put this item back.\n\n%s", why);
        ShErrorBox(&GarbageWindow, "Garbage Bin", m);
    }
    Changed();
}

static VOID EmptyAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    Load();
    int one = (int)(ULONG_PTR)Ctx - 1;         /* 0 = everything */
    if (one >= 0) { if ((ULONG)one < ItemCount) Destroy((ULONG)one); }
    else while (ItemCount && NT_SUCCESS(Destroy(0))) { }
    Sel = -1;
    if (one < 0) ShPlaySound(SND_RECYCLE);      /* Empty Garbage Bin: only when it's emptied */
    Changed();
    DbgPrint("Garbage: emptied, %u left\n", ItemCount);
}

VOID ShEmptyGarbage(PSHWINDOW Owner)
{
    Load();
    if (!ItemCount) return;
    CHAR m[200];
    if (ItemCount == 1) {
        CHAR n[160];
        PCWSTR leaf = ShLeafName(Items[0].Original);
        ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
        _snprintf(m, sizeof(m), "Are you sure you want to permanently delete \"%s\"?", n);
    } else _snprintf(m, sizeof(m), "Are you sure you want to permanently delete these %u items?", ItemCount);
    UNREFERENCED_PARAMETER(Owner);
    EmptyAnswer(NULL, 0);                       /* Apex99: emptied straight away, no question */
}

static VOID DeleteOne(int i)
{
    if (i < 0 || (ULONG)i >= ItemCount) return;
    CHAR m[240], n[160];
    PCWSTR leaf = ShLeafName(Items[i].Original);
    ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
    _snprintf(m, sizeof(m), "\"%s\" was a system %s that ApexOS 2003 needs. Are you sure you want to delete it for good?", n, Items[i].Dir ? "folder" : "file");
    if (!ShIsKeySystemPath(Items[i].Original)) { EmptyAnswer((PVOID)(ULONG_PTR)(i + 1), 0); return; }    /* Apex99: no question */
    static PCSTR const b[] = { "Yes", "No" };
    ShMessageBox(&GarbageWindow, Items[i].Dir ? "Delete Folder" : "Delete File", m, MB_ICON_WARNING, b, 2, 0, 1, EmptyAnswer,
                 (PVOID)(ULONG_PTR)(i + 1));
}

enum { GM_RESTORE = 1, GM_DELETE, GM_EMPTY };

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id == GB_EMPTY) { ShEmptyGarbage(w); return; }
    if (id == GB_RESTORE) { if (ItemCount) RestoreSelectedOrAll(); return; }
    Sel = id >= GB_ROW ? id - GB_ROW : -1;
    if (Dbl && Sel >= 0) RestoreSelectedOrAll();      /* Windows shows Properties; putting it back is more useful */
    ShInvalidateWindow(w);
}

static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    if (id >= GB_ROW) {
        Sel = id - GB_ROW;
        ShInvalidateWindow(w);
        static const SH_MENU_ITEM m[] = { { "Restore", GM_RESTORE, .Bold = TRUE }, { NULL, 0 }, { "Delete", GM_DELETE } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), x, y);
    } else {
        static SH_MENU_ITEM m[1];
        m[0] = (SH_MENU_ITEM){ "Empty Garbage Bin", GM_EMPTY, ItemCount == 0 };
        ShShowPopupMenu(w, m, 1, x, y);
    }
}

static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd == GM_RESTORE) RestoreSelectedOrAll();
    else if (Cmd == GM_DELETE) DeleteOne(Sel);
    else if (Cmd == GM_EMPTY) ShEmptyGarbage(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && ItemCount) {
        Sel = CLAMP(Sel + (k->Code == 0x48 ? -1 : 1), 0, (int)ItemCount - 1);
        ShInvalidateWindow(w);
    } else if (k->E0 && k->Code == 0x53) DeleteOne(Sel);
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    Scroll = CLAMP(Scroll - Delta / 40, 0, MAX(0, (int)ItemCount - 4));
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Loaded = FALSE;                              /* re-read: someone may have signed in */
    Load();
    Sort();
    Sel = -1;
    Scroll = 0;
}

/* files dragged onto the window go in the bin */
static SH_DROP_KIND GarbageDrop(PSHWINDOW w, LONG x, LONG y, PWCHAR Dir, ULONG Chars, BOOLEAN Hover)
{
    UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Hover);
    if (Dir && Chars) Dir[0] = 0;
    return SH_DROP_GARBAGE;
}

VOID GarbageInitialize(VOID)
{
    SHWINDOW *w = &GarbageWindow;
    ShSetDropTarget(w, GarbageDrop);
    w->Title = "Garbage Bin";
    w->Icon = ShIcons.Garbage16;
    w->Rect = MakeRect(150, 90, 700 + 2 * FRAME, 380 + TITLE_H + FRAME);
    w->MinW = 460;
    w->MinH = 220;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = Menu;
    w->Opened = Opened;
}
