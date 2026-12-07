/*
 * fileops.c - copying, moving and deleting files with a progress window, the
 * file clipboard (Cut / Copy / Paste), and small shared file actions (open,
 * rename, new item, "are you sure?") used by Computer and the desktop.
 *
 * Like SHFileOperation in Windows, the work runs on its own thread while the
 * window shows what's happening: percent complete in the title, the current
 * file, speed and time remaining, and a Cancel button. A name clash or an
 * error pauses the thread and the window asks what to do.
 */
#include "shell.h"

#define CHUNK       (64 * 1024)
#define ITEM_COST   4096                /* progress weight of one file or folder, so empty files count */

/* ------------------------------------------------------------ path helpers */
VOID ShJoinPath(PWCHAR Out, ULONG Chars, PCWSTR Dir, PCWSTR Name)
{
    SIZE_T dl = wcslen(Dir), nl = wcslen(Name);
    if (dl + nl + 2 >= Chars) { Out[0] = 0; return; }
    memmove(Out, Dir, dl * 2);
    if (dl && Out[dl - 1] != '\\') Out[dl++] = '\\';
    memcpy(Out + dl, Name, nl * 2);
    Out[dl + nl] = 0;
}

PCWSTR ShLeafName(PCWSTR Path)
{
    PCWSTR leaf = Path;
    for (PCWSTR p = Path; *p; p++) if (*p == '\\' && p[1]) leaf = p + 1;
    return leaf;
}

static VOID ParentOf(PWCHAR Out, ULONG Chars, PCWSTR Path)
{
    SIZE_T n = MIN(wcslen(Path), (SIZE_T)Chars - 1);
    memcpy(Out, Path, n * 2);
    Out[n] = 0;
    while (n && Out[n - 1] == '\\') Out[--n] = 0;
    while (n && Out[n - 1] != '\\') n--;
    if (n == 3) Out[3] = 0;                     /* "C:\" */
    else if (n) Out[n - 1] = 0;
}

static BOOLEAN IsDirectory(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return FALSE;
    FILE_STANDARD_INFORMATION si;
    BOOLEAN dir = NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation)) && si.Directory;
    ZwClose(h);
    return dir;
}

static BOOLEAN Exists(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}

/* "C:\A\B" is inside "C:\A" */
static BOOLEAN IsInside(PCWSTR Child, PCWSTR Parent)
{
    SIZE_T n = wcslen(Parent);
    while (n && Parent[n - 1] == '\\') n--;
    for (SIZE_T i = 0; i < n; i++)
        if (RtlUpcaseUnicodeChar(Child[i]) != RtlUpcaseUnicodeChar(Parent[i])) return FALSE;
    return Child[n] == 0 || Child[n] == '\\';
}

static VOID ToUtf8(PCHAR Out, ULONG Size, PCWSTR In) { ShUtf16ToUtf8(Out, Size, In, (ULONG)wcslen(In)); }

/* "Report.txt" -> "Report (2).txt" or "Report - Copy.txt" */
static VOID DecoratedName(PWCHAR Out, ULONG Chars, PCWSTR Name, BOOLEAN Dir, PCWSTR Tag)
{
    PCWSTR dot = NULL;
    if (!Dir) for (PCWSTR p = Name; *p; p++) if (*p == '.') dot = p;
    if (dot == Name) dot = NULL;
    SIZE_T stem = dot ? (SIZE_T)(dot - Name) : wcslen(Name);
    WCHAR b[160];
    SIZE_T tl = wcslen(Tag);
    if (stem + tl + (dot ? wcslen(dot) : 0) + 1 >= ARRAYSIZE(b) || Chars < 2) { wcsncpy(Out, Name, Chars - 1); return; }
    memcpy(b, Name, stem * 2);
    memcpy(b + stem, Tag, tl * 2);
    b[stem + tl] = 0;
    if (dot) wcscat(b, dot);
    wcsncpy(Out, b, Chars - 1);
    Out[Chars - 1] = 0;
}

/* the first free "Name - Copy", "Name - Copy (2)"... (or "Name (2)"...) in Dir */
static VOID FreeName(PWCHAR Out, ULONG Chars, PCWSTR Dir, PCWSTR Name, BOOLEAN IsDir, BOOLEAN CopyStyle)
{
    for (ULONG n = CopyStyle ? 1 : 2; n < 1000; n++) {
        WCHAR tag[32], cand[160], full[260];
        if (CopyStyle) _snwprintf(tag, ARRAYSIZE(tag), n == 1 ? L" - Copy" : L" - Copy (%u)", n);
        else _snwprintf(tag, ARRAYSIZE(tag), L" (%u)", n);
        DecoratedName(cand, ARRAYSIZE(cand), Name, IsDir, tag);
        ShJoinPath(full, ARRAYSIZE(full), Dir, cand);
        if (!Exists(full)) { wcsncpy(Out, full, Chars - 1); Out[Chars - 1] = 0; return; }
    }
    ShJoinPath(Out, Chars, Dir, Name);
}

/* ------------------------------------------------------------ the file clipboard */
static WCHAR ClipPaths[FO_MAX_ITEMS][260];
static ULONG ClipCount;
static BOOLEAN ClipCut;

VOID ShFileClipboardSet(PCWSTR const *Paths, ULONG Count, BOOLEAN Cut)
{
    ClipCount = MIN(Count, (ULONG)FO_MAX_ITEMS);
    for (ULONG i = 0; i < ClipCount; i++) { wcsncpy(ClipPaths[i], Paths[i], 259); ClipPaths[i][259] = 0; }
    ClipCut = Cut;
    ShFilesChanged();                           /* cut items look faded */
}

BOOLEAN ShFileClipboardHas(VOID) { return ClipCount != 0; }

ULONG ShFileClipboardGet(PCWSTR *Paths, ULONG Max, PBOOLEAN Cut)
{
    ULONG n = MIN(ClipCount, Max);
    for (ULONG i = 0; i < n; i++) Paths[i] = ClipPaths[i];
    if (Cut) *Cut = ClipCut;
    return n;
}

BOOLEAN ShFileClipboardIsCut(PCWSTR Path)
{
    if (!ClipCut) return FALSE;
    for (ULONG i = 0; i < ClipCount; i++) if (!_wcsicmp(ClipPaths[i], Path)) return TRUE;
    return FALSE;
}

VOID ShPasteFiles(PCWSTR DestDir)
{
    if (!ClipCount) return;
    PCWSTR src[FO_MAX_ITEMS];
    for (ULONG i = 0; i < ClipCount; i++) src[i] = ClipPaths[i];
    if (ShFileOperation(ClipCut ? FO_MOVE : FO_COPY, src, ClipCount, DestDir) && ClipCut)
        ClipCount = 0;                          /* a cut is pasted once */
}

/* ------------------------------------------------------------ shared small actions */
static WCHAR PendingOpen[260];

static VOID CantOpenAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) NotepadOpenFile(PendingOpen);
}

VOID ShOpenPath(PSHWINDOW Owner, PCWSTR Path)
{
    if (IsDirectory(Path)) { ExplorerOpenFolder(Path); ShPlaySound(SND_NAVIGATE); return; }
    /* a file inside a compressed folder: unpacked to a temporary folder and opened from there */
    {
        WCHAR zip[260];
        CHAR inner[260];
        if (ShSplitZipPath(Path, zip, ARRAYSIZE(zip), inner, sizeof(inner)) && inner[0]) {
            SIZE_T n = strlen(inner);
            if (n && inner[n - 1] == '/') inner[n - 1] = 0;
            ShOpenZipItem(zip, inner);
            return;
        }
    }
    if (!Exists(Path)) {
        CHAR m[320], n[200];
        ToUtf8(n, sizeof(n), Path);
        _snprintf(m, sizeof(m), "%s\n\nThe item can't be found. It may have been moved, renamed or deleted.", n);
        ShErrorBox(Owner, "Item Not Found", m);
        return;
    }
    SIZE_T pl = wcslen(Path);
    if (ShIsShortcutName(Path)) { ShOpenShortcut(Owner, Path); return; }
    if (pl > 4 && !_wcsicmp(Path + pl - 4, L".exe")) { ShRunProgramFile(Path, NULL, FALSE); return; }
    const SH_PROGRAM *byType = ShProgramForFile(Path);       /* an installed program for this kind of file */
    if (byType) { ShRunProgramFile(byType->Path, Path, FALSE); return; }
    if ((pl > 4 && !_wcsicmp(Path + pl - 4, L".htm")) || (pl > 5 && !_wcsicmp(Path + pl - 5, L".html"))) { BrowserOpenFile(Path); return; }
    if (ShIsTextFileName(Path)) { NotepadOpenFile(Path); return; }
    if (ShIsPictureFileName(Path)) { PhotosOpenFile(Path); return; }     /* Photos shows it; Edit opens Paint */
    if (ShIsAudioFileName(Path)) { MediaPlayerOpenFile(Path); return; }
    if (ShIsFontFileName(Path)) { FontViewOpenFile(Path); return; }      /* Apex99: OpenType and TrueType */
    if ((pl > 4 && (!_wcsicmp(Path + pl - 4, L".mpg") || !_wcsicmp(Path + pl - 4, L".avi"))) || (pl > 5 && !_wcsicmp(Path + pl - 5, L".mpeg"))) { MediaCenterOpenFile(Path); return; }
    wcsncpy(PendingOpen, Path, 259);
    CHAR m[320], n[160];
    ToUtf8(n, sizeof(n), ShLeafName(Path));
    _snprintf(m, sizeof(m), "ApexOS 2003 can't open this file:\n\nFile: %s\n\nThere's no program for this kind of file yet. "
              "You can open it in Notepad to see what's inside.", n);
    static PCSTR const b[] = { "Open with Notepad", "Cancel" };
    ShMessageBox(Owner, "ApexOS 2003", m, MB_ICON_WARNING, b, 2, 0, 1, CantOpenAnswer, NULL);
}

BOOLEAN ShGetUserFolder(PCWSTR Sub, PWCHAR Out, ULONG Chars, BOOLEAN Create)
{
    if (KeHasBootOption("/NODISK")) return FALSE;
    WCHAR user[64];
    RtlAnsiToUnicode(user, ARRAYSIZE(user), ShUserFolder[0] ? ShUserFolder : ShUserName[0] ? ShUserName : "Default");
    for (PWCHAR p = user; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p)) *p = '_';
    PCWSTR parts[] = { L"C:\\Users", user, Sub };
    WCHAR path[260];
    wcscpy(path, parts[0]);
    for (ULONG i = 0; i < 3; i++) {
        if (!parts[i]) break;
        if (i) ShJoinPath(path, ARRAYSIZE(path), path, parts[i]);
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

BOOLEAN ShGetDesktopPath(PWCHAR Out, ULONG Chars, BOOLEAN Create) { return ShGetUserFolder(L"Desktop", Out, Chars, Create); }

/* the folders every account has, like Windows' */
const PCWSTR ShUserFolderNames[UF_COUNT] = { L"Desktop", L"Downloads", L"Documents", L"Music", L"Pictures", L"Videos" };

PAPXIMAGE ShUserFolderIcon(ULONG Which, BOOLEAN Big)
{
    switch (Which) {
    case UF_DESKTOP: return Big ? ShIcons.FDesktop : ShIcons.FDesktop16;
    case UF_DOWNLOADS: return Big ? ShIcons.FDownloads : ShIcons.FDownloads16;
    case UF_DOCUMENTS: return Big ? ShIcons.FDocuments : ShIcons.FDocuments16;
    case UF_MUSIC: return Big ? ShIcons.FMusic : ShIcons.FMusic16;
    case UF_PICTURES: return Big ? ShIcons.FPictures : ShIcons.FPictures16;
    case UF_VIDEOS: return Big ? ShIcons.FVideos : ShIcons.FVideos16;
    default: return Big ? ShIcons.Folder : ShIcons.Folder16;
    }
}

int ShWhichUserFolder(PCWSTR Path)
{
    WCHAR p[260];
    for (ULONG i = 0; i < UF_COUNT; i++)
        if (ShGetUserFolder(ShUserFolderNames[i], p, ARRAYSIZE(p), FALSE) && !_wcsicmp(p, Path)) return (int)i;
    return -1;
}

VOID ShEnsureUserFolders(VOID)
{
    WCHAR p[260];
    for (ULONG i = 0; i < UF_COUNT; i++) ShGetUserFolder(ShUserFolderNames[i], p, ARRAYSIZE(p), TRUE);
}

/* ------------------------------------------------------------ User Account Control for file changes
   Computer and the desktop change files as the signed-in user; in a protected place
   (C:\ApexOS, other people's folders) they ask first, then do that one thing. */
enum { PA_NONE, PA_CREATE, PA_RENAME, PA_FILEOP };
static struct {
    ULONG Kind;
    BOOLEAN Folder;
    SH_FILEOP Op;
    WCHAR Path[260], Name[128];
    WCHAR Sources[FO_MAX_ITEMS][260];
    ULONG Count;
} Pend;
static BOOLEAN ElevateOnce;

static BOOLEAN NeedAdmin(PCWSTR Path) { return !ElevateOnce && !ShMayWrite(ExplorerActiveWindow(), Path); }

static VOID PendAnswer(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    ULONG kind = Pend.Kind;
    Pend.Kind = PA_NONE;
    if (!Allowed) return;
    ElevateOnce = TRUE;
    if (kind == PA_CREATE) ShCreateNewItem(Pend.Path, Pend.Folder, NULL, 0);
    else if (kind == PA_RENAME) {
        NTSTATUS st = ShRenameItem(Pend.Path, Pend.Name);
        if (!NT_SUCCESS(st)) {
            CHAR m[200], why[96];
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "Couldn't rename this item.\n\n%s", why);
            ShErrorBox(NULL, "Rename", m);
        }
    } else if (kind == PA_FILEOP) {
        PCWSTR src[FO_MAX_ITEMS];
        for (ULONG i = 0; i < Pend.Count; i++) src[i] = Pend.Sources[i];
        ShFileOperation(Pend.Op, src, Pend.Count, Pend.Path[0] ? Pend.Path : NULL);
    }
    ElevateOnce = FALSE;
    ShFilesChanged();
}

static VOID AskAdmin(ULONG Kind, PCSTR What)
{
    Pend.Kind = Kind;
    ShElevate(What, ShIcons.Copy ? ShIcons.Copy : ShIcons.Folder, PendAnswer, NULL);
}

/* rename one item; STATUS_PENDING while User Account Control asks */
NTSTATUS ShRenameItem(PCWSTR Path, PCWSTR NewName)
{
    if (NeedAdmin(Path)) {
        wcsncpy(Pend.Path, Path, 259);
        wcsncpy(Pend.Name, NewName, 127);
        AskAdmin(PA_RENAME, "Rename");
        return STATUS_PENDING;
    }
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    UCHAR buf[sizeof(FILE_RENAME_INFORMATION) + 256];
    FILE_RENAME_INFORMATION *r = (FILE_RENAME_INFORMATION *)buf;
    r->ReplaceIfExists = FALSE;
    r->RootDirectory = NULL;
    r->FileNameLength = (ULONG)wcslen(NewName) * 2;
    memcpy(r->FileName, NewName, r->FileNameLength);
    st = ZwSetInformationFile(h, r, sizeof(buf), FileRenameInformation);
    ZwClose(h);
    return st;
}

BOOLEAN ShCreateNewItem(PCWSTR Dir, BOOLEAN Folder, PWCHAR NameOut, ULONG NameChars)
{
    if (NeedAdmin(Dir)) {
        wcsncpy(Pend.Path, Dir, 259);
        Pend.Folder = Folder;
        AskAdmin(PA_CREATE, Folder ? "New Folder" : "New Text Document");
        return FALSE;
    }
    for (ULONG n = 1; n < 100; n++) {
        WCHAR name[64], path[260];
        if (Folder) _snwprintf(name, ARRAYSIZE(name), n == 1 ? L"New folder" : L"New folder (%u)", n);
        else _snwprintf(name, ARRAYSIZE(name), n == 1 ? L"New Text Document.txt" : L"New Text Document (%u).txt", n);
        ShJoinPath(path, ARRAYSIZE(path), Dir, name);
        HANDLE h;
        NTSTATUS st = ZwCreateFile(&h, path, FILE_CREATE, Folder ? FILE_DIRECTORY_FILE : FILE_NON_DIRECTORY_FILE,
                                   Folder ? 0 : FILE_ATTRIBUTE_ARCHIVE, NULL);
        if (st == STATUS_OBJECT_NAME_COLLISION) continue;
        if (!NT_SUCCESS(st)) {
            CHAR m[200], why[96];
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "Couldn't create a new %s here.\n\n%s", Folder ? "folder" : "text document", why);
            ShErrorBox(NULL, Folder ? "New Folder" : "New Text Document", m);
            return FALSE;
        }
        ZwClose(h);
        if (NameOut) { wcsncpy(NameOut, name, NameChars - 1); NameOut[NameChars - 1] = 0; }
        return TRUE;
    }
    return FALSE;
}

/* rename through a small dialog (the desktop has no in-place editor) */
static WCHAR RenamePath[260];

static VOID RenameAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    WCHAR name[128];
    RtlAnsiToUnicode(name, ARRAYSIZE(name), Text);
    if (!wcscmp(name, ShLeafName(RenamePath))) return;
    NTSTATUS st = ShRenameItem(RenamePath, name);
    if (st == STATUS_PENDING) return;
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "Couldn't rename \"%s\".\n\n%s", Text, why);
        ShErrorBox(NULL, "Rename", m);
    }
    ShFilesChanged();
    if (NT_SUCCESS(st)) ShDesktopSelect(name);       /* keep the renamed icon selected */
}

VOID ShRenamePrompt(PSHWINDOW Owner, PCWSTR Path)
{
    wcsncpy(RenamePath, Path, 259);
    CHAR leaf[160];
    ToUtf8(leaf, sizeof(leaf), ShLeafName(Path));
    ShInputBox(Owner, "Rename", "Type a new name:", leaf, "Rename", NULL, FALSE, RenameAnswer, NULL);
}

/* "Are you sure you want to permanently delete...?" */
static WCHAR DelPaths[FO_MAX_ITEMS][260];
static ULONG DelCount;

static VOID DeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    PCWSTR p[FO_MAX_ITEMS];
    for (ULONG i = 0; i < DelCount; i++) p[i] = DelPaths[i];
    ShFileOperation((SH_FILEOP)(ULONG_PTR)Ctx, p, DelCount, NULL);
}

VOID ShConfirmDelete(PSHWINDOW Owner, PCWSTR const *Paths, ULONG Count) { ShConfirmDeleteEx(Owner, Paths, Count, FALSE); }

/* Apex99: a file Apex99 needs to start or run - in \ApexOS, the boot folders at a drive's root, the start-up files.
   Deleting anything else just happens (no question); one of these asks first. */
BOOLEAN ShIsKeySystemPath(PCWSTR Path)
{
    WCHAR up[260];
    ULONG n = 0;
    for (; Path[n] && n < 259; n++) up[n] = Path[n] >= 'a' && Path[n] <= 'z' ? (WCHAR)(Path[n] - 32) : Path[n];
    up[n] = 0;
    PCWSTR p = up;
    if (n >= 3 && up[1] == ':' && up[2] == '\\') p = up + 3;          /* the part after "C:\" */
    else if (!_wcsnicmp(up, L"\\SYSTEMROOT", 11)) return TRUE;
    static const PCWSTR roots[] = { L"APEXOS", L"BOOT", L"EFI", L"APXLDR.BIN", L"BOOTMGR" };
    for (ULONG i = 0; i < ARRAYSIZE(roots); i++) {
        SIZE_T k = wcslen(roots[i]);
        if (!_wcsnicmp(p, roots[i], k) && (p[k] == 0 || p[k] == '\\')) return TRUE;
    }
    return FALSE;
}

VOID ShConfirmDeleteEx(PSHWINDOW Owner, PCWSTR const *Paths, ULONG Count, BOOLEAN Permanent)
{
    if (!Count) return;
    BOOLEAN bin = !Permanent;
    for (ULONG i = 0; i < Count && bin; i++) if (!ShCanRecycle(Paths[i])) bin = FALSE;
    DelCount = MIN(Count, (ULONG)FO_MAX_ITEMS);
    for (ULONG i = 0; i < DelCount; i++) { wcsncpy(DelPaths[i], Paths[i], 259); DelPaths[i][259] = 0; }
    BOOLEAN key = FALSE;
    for (ULONG i = 0; i < DelCount; i++) if (ShIsKeySystemPath(DelPaths[i])) key = TRUE;
    if (!key) { DeleteAnswer((PVOID)(ULONG_PTR)(bin ? FO_RECYCLE : FO_DELETE), 0); return; }     /* Apex99: no question */
    CHAR m[400], n[200];
    BOOLEAN dir = IsDirectory(Paths[0]);
    PCSTR title = DelCount > 1 ? "Delete Multiple Items" : dir ? "Delete Folder" : "Delete File";
    if (DelCount > 1) _snprintf(m, sizeof(m), "Some of these %u items are system files that ApexOS 2003 needs to start and run. "
                                "Deleting them can stop ApexOS 2003 from working.\n\nAre you sure you want to %s?", DelCount,
                                bin ? "move them to the Garbage Bin" : "delete them");
    else {
        ToUtf8(n, sizeof(n), ShLeafName(Paths[0]));
        _snprintf(m, sizeof(m), "\"%s\" is a system %s that ApexOS 2003 needs to start and run. Deleting it can stop ApexOS 2003 from "
                  "working.\n\nAre you sure you want to %s?", n, dir ? "folder" : "file", bin ? "move it to the Garbage Bin" : "delete it");
    }
    static PCSTR const b[] = { "Yes", "No" };
    ShMessageBox(Owner, title, m, MB_ICON_WARNING, b, 2, 0, 1, DeleteAnswer, (PVOID)(ULONG_PTR)(bin ? FO_RECYCLE : FO_DELETE));
}

/* ================================================================ the operation */
SHWINDOW FileOpWindow;

typedef enum { PH_IDLE, PH_DISCOVER, PH_WORK, PH_CONFLICT, PH_ERROR, PH_DONE } PHASE;
enum { ANS_NONE, ANS_REPLACE, ANS_SKIP, ANS_KEEPBOTH, ANS_RETRY, ANS_CANCEL };

static struct {
    SH_FILEOP Op;
    WCHAR Src[FO_MAX_ITEMS][260];
    ULONG Count;
    WCHAR Dest[260];
    volatile PHASE Phase;
    volatile BOOLEAN Cancel;
    volatile ULONGLONG Total, Done;             /* progress units (bytes + ITEM_COST per item) */
    volatile ULONGLONG TotalBytes, DoneBytes;
    volatile ULONG TotalItems, DoneItems;
    ULONGLONG StartTick, WorkStartTick;
    FAST_MUTEX Lock;                            /* guards the strings below */
    CHAR CurName[160], CurFrom[160], CurTo[160];
    /* a question for the user */
    KEVENT AnswerEvent;
    volatile int Answer;
    BOOLEAN ApplyAll;
    int AllAnswer;
    CHAR AskName[160], AskText[200], AskSrcInfo[96], AskDstInfo[96], AskKeepName[160];
    ULONG Skipped, Failed;
    BOOLEAN Details;
    CHAR Title[48];
    ULONGLONG LastPaint;
    ULONGLONG SpeedBase, SpeedTick;             /* for a smoothed speed */
    ULONGLONG Speed;                            /* bytes per second */
} Fo;

static VOID SetCurrent(PCWSTR Src, PCWSTR DstDir)
{
    ExAcquireFastMutex(&Fo.Lock);
    ToUtf8(Fo.CurName, sizeof(Fo.CurName), ShLeafName(Src));
    WCHAR p[260];
    ParentOf(p, ARRAYSIZE(p), Src);
    ToUtf8(Fo.CurFrom, sizeof(Fo.CurFrom), p);
    if (DstDir) ToUtf8(Fo.CurTo, sizeof(Fo.CurTo), DstDir);
    else Fo.CurTo[0] = 0;
    ExReleaseFastMutex(&Fo.Lock);
}

/* ask the window and wait for the user */
static int Ask(PHASE Phase)
{
    if (Phase == PH_CONFLICT && Fo.ApplyAll) return Fo.AllAnswer;
    KeClearEvent(&Fo.AnswerEvent);
    Fo.Answer = ANS_NONE;
    Fo.Phase = Phase;
    KeWaitForSingleObject(&Fo.AnswerEvent, Executive, KernelMode, FALSE, NULL);
    Fo.Phase = PH_WORK;
    if (Fo.Answer == ANS_CANCEL) Fo.Cancel = TRUE;
    if (Phase == PH_CONFLICT && Fo.ApplyAll) Fo.AllAnswer = Fo.Answer;
    return Fo.Answer;
}

/* an error on one item: Try Again / Skip / Cancel. Returns TRUE to retry. */
static BOOLEAN AskError(PCWSTR Path, NTSTATUS St, PCSTR Verb)
{
    if (Fo.Cancel) return FALSE;
    CHAR why[96], n[120];
    ShStatusText(St, why, sizeof(why));
    ToUtf8(n, sizeof(n), ShLeafName(Path));
    ExAcquireFastMutex(&Fo.Lock);
    strncpy(Fo.AskName, n, sizeof(Fo.AskName) - 1);
    _snprintf(Fo.AskText, sizeof(Fo.AskText), "Couldn't %s \"%s\". %s", Verb, n, why);
    ExReleaseFastMutex(&Fo.Lock);
    ShPlaySound(SND_CRITICAL);
    int a = Ask(PH_ERROR);
    if (a == ANS_RETRY) return TRUE;
    if (a == ANS_SKIP) Fo.Skipped++;
    else Fo.Failed++;
    return FALSE;
}

/* ------------------------------------------------------------ discovery */
typedef VOID (*VISIT)(PCWSTR Path, BOOLEAN Dir, ULONGLONG Size, PVOID Ctx);

static NTSTATUS ForEachChild(PCWSTR Dir, VISIT Fn, PVOID Ctx, BOOLEAN Recurse, ULONG Depth)
{
    if (Depth > 24 || Fo.Cancel) return STATUS_UNSUCCESSFUL;
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pOiF');
    PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 260 * 2, 'pOiF');
    BOOLEAN restart = TRUE;
    ULONG got;
    while (buf && child && !Fo.Cancel && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            ShJoinPath(child, 260, Dir, name);
            BOOLEAN isDir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            Fn(child, isDir, d->EndOfFile.QuadPart, Ctx);
            if (isDir && Recurse) ForEachChild(child, Fn, Ctx, TRUE, Depth + 1);
            if (!d->NextEntryOffset) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    if (child) ExFreePool(child);
    ZwClose(h);
    return STATUS_SUCCESS;
}

static VOID CountOne(PCWSTR Path, BOOLEAN Dir, ULONGLONG Size, PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Path); UNREFERENCED_PARAMETER(Ctx);
    Fo.TotalItems++;
    if (!Dir) Fo.TotalBytes += Size;
    Fo.Total = Fo.TotalBytes + (ULONGLONG)Fo.TotalItems * ITEM_COST;
}

static ULONGLONG FileSize(PCWSTR Path)
{
    HANDLE h;
    FILE_STANDARD_INFORMATION si;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return 0;
    ULONGLONG n = NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation)) ? si.EndOfFile.QuadPart : 0;
    ZwClose(h);
    return n;
}

static BOOLEAN SameVolume(PCWSTR A, PCWSTR B) { return RtlUpcaseUnicodeChar(A[0]) == RtlUpcaseUnicodeChar(B[0]) && A[1] == ':' && B[1] == ':'; }

/* ------------------------------------------------------------ the work */
static VOID Advance(ULONGLONG Bytes, ULONG Items)
{
    Fo.DoneBytes += Bytes;
    Fo.DoneItems += Items;
    Fo.Done = Fo.DoneBytes + (ULONGLONG)Fo.DoneItems * ITEM_COST;
}

static NTSTATUS CopyData(PCWSTR Src, PCWSTR Dst, BOOLEAN Replace, PVOID Buf)
{
    HANDLE hs, hd;
    NTSTATUS st = ZwOpenFile(&hs, Src, FILE_NON_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    st = ZwCreateFile(&hd, Dst, Replace ? FILE_OVERWRITE_IF : FILE_CREATE, FILE_NON_DIRECTORY_FILE, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (!NT_SUCCESS(st)) { ZwClose(hs); return st; }
    LARGE_INTEGER off = { .QuadPart = 0 };
    ULONGLONG copied = 0;
    for (;;) {
        if (Fo.Cancel) { st = STATUS_CANCELLED; break; }
        ULONG got = 0, put = 0;
        st = ZwReadFile(hs, Buf, CHUNK, &off, &got);
        if (st == STATUS_END_OF_FILE || (NT_SUCCESS(st) && !got)) { st = STATUS_SUCCESS; break; }
        if (!NT_SUCCESS(st)) break;
        st = ZwWriteFile(hd, Buf, got, &off, &put);
        if (!NT_SUCCESS(st)) break;
        if (put != got) { st = STATUS_DISK_FULL; break; }
        off.QuadPart += got;
        copied += got;
        Advance(got, 0);
    }
    ZwClose(hs);
    ZwClose(hd);
    if (!NT_SUCCESS(st)) {
        ZwDeleteFile(Dst);                      /* don't leave half a file behind */
        Fo.DoneBytes -= MIN(copied, Fo.DoneBytes);
        Fo.Done = Fo.DoneBytes + (ULONGLONG)Fo.DoneItems * ITEM_COST;
    }
    return st;
}

static NTSTATUS DeleteTree(PCWSTR Path, ULONG Depth, BOOLEAN Count);

/* copy one file or folder to the full destination path Dst */
static NTSTATUS CopyItem(PCWSTR Src, PCWSTR Dst, ULONG Depth, PVOID Buf)
{
    if (Fo.Cancel) return STATUS_CANCELLED;
    if (Depth > 24) return STATUS_UNSUCCESSFUL;
    WCHAR dstDir[260];
    ParentOf(dstDir, ARRAYSIZE(dstDir), Dst);
    SetCurrent(Src, dstDir);
    if (IsDirectory(Src)) {
        HANDLE h;
        NTSTATUS st;
        for (;;) {                               /* an existing folder is merged into, like Windows */
            st = ZwCreateFile(&h, Dst, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL);
            if (NT_SUCCESS(st) || !AskError(Dst, st, "create the folder")) break;
        }
        if (!NT_SUCCESS(st)) return Fo.Cancel ? STATUS_CANCELLED : STATUS_SUCCESS;
        ZwClose(h);
        Advance(0, 1);
        /* list the children first: the copy might be landing inside the folder being read */
        typedef struct { WCHAR Name[128]; } NAME;
        HANDLE hd;
        st = ZwOpenFile(&hd, Src, FILE_DIRECTORY_FILE);
        if (!NT_SUCCESS(st)) return STATUS_SUCCESS;
        ULONG cap = 64, n = 0;
        NAME *names = ExAllocatePoolWithTag(NonPagedPool, cap * sizeof(NAME), 'pOiF');
        PUCHAR qb = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pOiF');
        BOOLEAN restart = TRUE;
        ULONG got;
        while (names && qb && NT_SUCCESS(ZwQueryDirectoryFile(hd, qb, 4096, FALSE, restart, &got))) {
            restart = FALSE;
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)qb;
            for (;;) {
                if (n == cap) {
                    NAME *bigger = ExAllocatePoolWithTag(NonPagedPool, cap * 2 * sizeof(NAME), 'pOiF');
                    if (!bigger) break;
                    memcpy(bigger, names, cap * sizeof(NAME));
                    ExFreePool(names);
                    names = bigger;
                    cap *= 2;
                }
                ULONG l = MIN(d->FileNameLength / 2, 127u);
                memcpy(names[n].Name, d->FileName, l * 2);
                names[n++].Name[l] = 0;
                if (!d->NextEntryOffset) break;
                d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
            }
        }
        ZwClose(hd);
        if (qb) ExFreePool(qb);
        for (ULONG i = 0; names && i < n && !Fo.Cancel; i++) {
            WCHAR a[260], b[260];
            ShJoinPath(a, ARRAYSIZE(a), Src, names[i].Name);
            ShJoinPath(b, ARRAYSIZE(b), Dst, names[i].Name);
            if (!a[0] || !b[0]) continue;
            CopyItem(a, b, Depth + 1, Buf);
        }
        if (names) ExFreePool(names);
        return Fo.Cancel ? STATUS_CANCELLED : STATUS_SUCCESS;
    }

    WCHAR target[260];
    wcscpy(target, Dst);
    BOOLEAN replace = FALSE;
    if (Exists(Dst)) {
        if (IsDirectory(Dst)) { AskError(Dst, STATUS_OBJECT_NAME_COLLISION, "copy"); Advance(FileSize(Src), 1); return STATUS_SUCCESS; }
        /* "There is already a file with the same name in this location." */
        WCHAR keep[260];
        FreeName(keep, ARRAYSIZE(keep), dstDir, ShLeafName(Dst), FALSE, FALSE);
        ExAcquireFastMutex(&Fo.Lock);
        ToUtf8(Fo.AskName, sizeof(Fo.AskName), ShLeafName(Dst));
        ToUtf8(Fo.AskKeepName, sizeof(Fo.AskKeepName), ShLeafName(keep));
        CHAR sz[32];
        ShFormatSize(sz, sizeof(sz), FileSize(Src));
        _snprintf(Fo.AskSrcInfo, sizeof(Fo.AskSrcInfo), "%s", sz);
        ShFormatSize(sz, sizeof(sz), FileSize(Dst));
        _snprintf(Fo.AskDstInfo, sizeof(Fo.AskDstInfo), "%s", sz);
        ExReleaseFastMutex(&Fo.Lock);
        int a = Ask(PH_CONFLICT);
        if (a == ANS_CANCEL || Fo.Cancel) return STATUS_CANCELLED;
        if (a == ANS_SKIP) { Fo.Skipped++; Advance(FileSize(Src), 1); return STATUS_OBJECT_NAME_COLLISION; }
        if (a == ANS_KEEPBOTH) wcscpy(target, keep);
        else replace = TRUE;
    }
    for (;;) {
        NTSTATUS st = CopyData(Src, target, replace, Buf);
        if (NT_SUCCESS(st)) { Advance(0, 1); return STATUS_SUCCESS; }
        if (st == STATUS_CANCELLED || Fo.Cancel) return STATUS_CANCELLED;
        if (!AskError(Src, st, "copy")) { Advance(FileSize(Src), 1); return st; }
    }
}

static NTSTATUS DeleteTree(PCWSTR Path, ULONG Depth, BOOLEAN Count)
{
    if (Depth > 24) return STATUS_UNSUCCESSFUL;
    if (Fo.Cancel) return STATUS_CANCELLED;
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    if (Count) SetCurrent(Path, NULL);
    FILE_STANDARD_INFORMATION si;
    ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation);
    if (si.Directory) {
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pOiF');
        PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 260 * 2, 'pOiF');
        ULONG got;
        /* restart the scan after every delete: the listing changes underneath us */
        while (buf && child && !Fo.Cancel && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, TRUE, &got))) {
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            ShJoinPath(child, 260, Path, name);
            st = DeleteTree(child, Depth + 1, Count);
            if (!NT_SUCCESS(st)) break;
        }
        if (buf) ExFreePool(buf);
        if (child) ExFreePool(child);
        if (!NT_SUCCESS(st)) { ZwClose(h); return st; }
    }
    FILE_DISPOSITION_INFORMATION del = { TRUE };
    st = Fo.Cancel ? STATUS_CANCELLED : ZwSetInformationFile(h, &del, sizeof(del), FileDispositionInformation);
    ZwClose(h);
    if (NT_SUCCESS(st) && Count) Advance(0, 1);
    return st;
}

static NTSTATUS RenameTo(PCWSTR Src, PCWSTR Dst)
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

static VOID WorkerThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    PVOID buf = ExAllocatePoolWithTag(NonPagedPool, CHUNK, 'pOiF');
    Fo.Phase = PH_DISCOVER;

    /* discover what's involved */
    for (ULONG i = 0; i < Fo.Count && !Fo.Cancel; i++) {
        BOOLEAN dir = IsDirectory(Fo.Src[i]);
        if (Fo.Op == FO_MOVE && SameVolume(Fo.Src[i], Fo.Dest)) { Fo.TotalItems++; Fo.Total += ITEM_COST; continue; }
        CountOne(Fo.Src[i], dir, dir ? 0 : FileSize(Fo.Src[i]), NULL);
        if (dir) ForEachChild(Fo.Src[i], CountOne, NULL, TRUE, 0);
    }
    Fo.WorkStartTick = ShTicks();
    Fo.SpeedTick = Fo.WorkStartTick;
    Fo.Phase = PH_WORK;

    for (ULONG i = 0; i < Fo.Count && !Fo.Cancel && buf; i++) {
        PCWSTR src = Fo.Src[i];
        if (Fo.Op == FO_DELETE) {
            for (;;) {
                NTSTATUS st = DeleteTree(src, 0, TRUE);
                if (NT_SUCCESS(st) || st == STATUS_CANCELLED || !AskError(src, st, "delete")) break;
            }
            continue;
        }
        WCHAR srcDir[260], dst[260];
        ParentOf(srcDir, ARRAYSIZE(srcDir), src);
        BOOLEAN dir = IsDirectory(src);
        if (dir && IsInside(Fo.Dest, src)) {
            ExAcquireFastMutex(&Fo.Lock);
            ToUtf8(Fo.AskName, sizeof(Fo.AskName), ShLeafName(src));
            _snprintf(Fo.AskText, sizeof(Fo.AskText), "The destination folder is a subfolder of the source folder, "
                      "so \"%s\" can't go there.", Fo.AskName);
            ExReleaseFastMutex(&Fo.Lock);
            ShPlaySound(SND_CRITICAL);
            if (Ask(PH_ERROR) == ANS_RETRY) { i--; continue; }
            Fo.Skipped++;
            continue;
        }
        BOOLEAN sameFolder = !_wcsicmp(srcDir, Fo.Dest);
        if (sameFolder && Fo.Op == FO_MOVE) { Advance(0, 1); continue; }   /* moving onto itself: nothing to do */
        if (sameFolder) FreeName(dst, ARRAYSIZE(dst), Fo.Dest, ShLeafName(src), dir, TRUE);   /* "Name - Copy" */
        else ShJoinPath(dst, ARRAYSIZE(dst), Fo.Dest, ShLeafName(src));

        if (Fo.Op == FO_MOVE && SameVolume(src, Fo.Dest)) {
            SetCurrent(src, Fo.Dest);
            for (;;) {
                NTSTATUS st = RenameTo(src, dst);
                if (st == STATUS_OBJECT_NAME_COLLISION && !dir) {
                    /* the same question as a copy; Replace deletes the old file first */
                    WCHAR keep[260];
                    FreeName(keep, ARRAYSIZE(keep), Fo.Dest, ShLeafName(src), FALSE, FALSE);
                    ExAcquireFastMutex(&Fo.Lock);
                    ToUtf8(Fo.AskName, sizeof(Fo.AskName), ShLeafName(dst));
                    ToUtf8(Fo.AskKeepName, sizeof(Fo.AskKeepName), ShLeafName(keep));
                    ShFormatSize(Fo.AskSrcInfo, sizeof(Fo.AskSrcInfo), FileSize(src));
                    ShFormatSize(Fo.AskDstInfo, sizeof(Fo.AskDstInfo), FileSize(dst));
                    ExReleaseFastMutex(&Fo.Lock);
                    int a = Ask(PH_CONFLICT);
                    if (a == ANS_REPLACE) { DeleteTree(dst, 0, FALSE); continue; }
                    if (a == ANS_KEEPBOTH) { wcscpy(dst, keep); continue; }
                    if (a == ANS_SKIP) Fo.Skipped++;
                    break;
                }
                if (st == STATUS_OBJECT_NAME_COLLISION && dir) {
                    /* a folder of that name is already there: fall back to copy (merge) and delete */
                    ULONG before = Fo.Skipped + Fo.Failed;
                    CopyItem(src, dst, 0, buf);
                    if (!Fo.Cancel && Fo.Skipped + Fo.Failed == before) DeleteTree(src, 0, FALSE);
                    break;
                }
                if (NT_SUCCESS(st) || !AskError(src, st, "move")) break;
            }
            Advance(0, 1);
            continue;
        }
        ULONG before = Fo.Skipped + Fo.Failed;
        NTSTATUS st = CopyItem(src, dst, 0, buf);
        if (Fo.Op == FO_MOVE && NT_SUCCESS(st) && !Fo.Cancel && Fo.Skipped + Fo.Failed == before)
            DeleteTree(src, 0, FALSE);                                    /* only when everything arrived */
    }
    if (buf) ExFreePool(buf);
    Fo.Phase = PH_DONE;
}

BOOLEAN ShFileOperation(SH_FILEOP Op, PCWSTR const *Sources, ULONG Count, PCWSTR DestDir)
{
    if (Fo.Phase != PH_IDLE) {
        ShErrorBox(NULL, "ApexOS 2003", "Another copy, move or delete is still running. Wait for it to finish, then try again.");
        return FALSE;
    }
    if (!Count) return FALSE;
    /* into a compressed folder (or an archive dropped on): ApexZIP adds them (Milestone 33) */
    if ((Op == FO_COPY || Op == FO_MOVE) && DestDir) {
        WCHAR zip[260];
        CHAR inner[260];
        if (ShSplitZipPath(DestDir, zip, ARRAYSIZE(zip), inner, sizeof(inner))) return ZipJobAdd(zip, Sources, Count, inner, 6, NULL, NULL);
    }
    BOOLEAN admin = Op != FO_DELETE && DestDir && NeedAdmin(DestDir);
    for (ULONG i = 0; i < Count && Op != FO_COPY; i++) if (NeedAdmin(Sources[i])) admin = TRUE;
    if (admin) {                                 /* ask first, then run it again */
        Pend.Op = Op;
        Pend.Count = MIN(Count, (ULONG)FO_MAX_ITEMS);
        for (ULONG i = 0; i < Pend.Count; i++) wcsncpy(Pend.Sources[i], Sources[i], 259);
        Pend.Path[0] = 0;
        if (DestDir) wcsncpy(Pend.Path, DestDir, 259);
        AskAdmin(PA_FILEOP, Op == FO_DELETE || Op == FO_RECYCLE ? "Delete File" : Op == FO_MOVE ? "Move File" : "Copy File");
        return FALSE;
    }
    if (Op == FO_RECYCLE) { ShRecycleItems(Sources, Count); return TRUE; }   /* renames on drive C:: no progress window */
    if (Op != FO_DELETE) {
        if (!DestDir || !DestDir[0]) return FALSE;
        HANDLE h;
        NTSTATUS st = ZwOpenFile(&h, DestDir, FILE_DIRECTORY_FILE);
        if (!NT_SUCCESS(st)) {
            CHAR m[200], why[96];
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "Can't paste here.\n\n%s", why);
            ShErrorBox(NULL, "ApexOS 2003", m);
            return FALSE;
        }
        FILE_FS_ATTRIBUTE_INFORMATION ai;
        BOOLEAN ro = NT_SUCCESS(ZwQueryVolumeInformationFile(h, &ai, sizeof(ai), FileFsAttributeInformation)) &&
                     (ai.FileSystemAttributes & FILE_READ_ONLY_VOLUME);
        ZwClose(h);
        if (ro) {
            ShErrorBox(NULL, "ApexOS 2003", "Can't paste here.\n\nThis drive is read-only: files can be copied from it, "
                       "but not to it.");
            return FALSE;
        }
    }
    memset((PVOID)&Fo.Total, 0, (PUCHAR)&Fo.StartTick - (PUCHAR)&Fo.Total);
    Fo.Op = Op;
    Fo.Count = MIN(Count, (ULONG)FO_MAX_ITEMS);
    for (ULONG i = 0; i < Fo.Count; i++) { wcsncpy(Fo.Src[i], Sources[i], 259); Fo.Src[i][259] = 0; }
    if (DestDir) { wcsncpy(Fo.Dest, DestDir, 259); Fo.Dest[259] = 0; } else Fo.Dest[0] = 0;
    Fo.Cancel = FALSE;
    Fo.ApplyAll = FALSE;
    Fo.Skipped = Fo.Failed = 0;
    Fo.Speed = 0;
    Fo.CurName[0] = Fo.CurFrom[0] = Fo.CurTo[0] = 0;
    Fo.StartTick = ShTicks();
    Fo.Phase = PH_DISCOVER;
    strcpy(Fo.Title, Op == FO_DELETE ? "Deleting..." : Op == FO_MOVE ? "Moving..." : "Copying...");
    FileOpWindow.Title = Fo.Title;
    PsCreateSystemThread(NULL, WorkerThread, NULL, 8, "FileOperation");
    /* quick jobs finish without a window; anything longer than a moment shows one (see Tick) */
    return TRUE;
}

/* ------------------------------------------------------------ the window */
enum { EL_CANCELBTN = EL_FIRST, EL_DETAILS, EL_OPT_REPLACE, EL_OPT_SKIP, EL_OPT_KEEP, EL_ALL, EL_RETRY, EL_SKIPBTN };

#define WIN_W       460
#define H_SIMPLE    170
#define H_DETAILS   250
#define H_CONFLICT  360
#define H_ERROR     200

static LONG WantedHeight(VOID)
{
    if (Fo.Phase == PH_CONFLICT) return H_CONFLICT;
    if (Fo.Phase == PH_ERROR) return H_ERROR;
    return Fo.Details ? H_DETAILS : H_SIMPLE;
}

static VOID FitWindow(VOID)
{
    PSHWINDOW w = &FileOpWindow;
    LONG want = WantedHeight() + TITLE_H + FRAME;
    if (w->Rect.bottom - w->Rect.top == want) return;
    ShInvalidateWindow(w);
    RECT wa = ShWorkArea();
    w->Rect.bottom = w->Rect.top + want;
    if (w->Rect.bottom > wa.bottom) { LONG d = w->Rect.bottom - wa.bottom; w->Rect.top -= d; w->Rect.bottom -= d; }
    ShInvalidateWindow(w);
}

static RECT CancelRect(RECT c) { return MakeRect(c.right - 100, c.bottom - 38, 88, 26); }
static RECT DetailsRect(RECT c) { return MakeRect(c.left + 14, c.bottom - 34, 120, 20); }
static RECT OptionRect(RECT c, int i) { return MakeRect(c.left + 14, c.top + 66 + i * 72, c.right - c.left - 28, 66); }
static RECT AllRect(RECT c) { return MakeRect(c.left + 16, c.bottom - 36, 200, 18); }
static RECT ErrButton(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 96 + 8, c.bottom - 38, 88, 26); }

static PCSTR Verb(BOOLEAN Ing)
{
    if (Fo.Op == FO_DELETE) return Ing ? "Deleting" : "delete";
    if (Fo.Op == FO_MOVE) return Ing ? "Moving" : "move";
    return Ing ? "Copying" : "copy";
}

static ULONG Percent(VOID)
{
    ULONGLONG t = Fo.Total, d = Fo.Done;
    return t ? (ULONG)MIN(d * 100 / t, 100ull) : 0;
}

static VOID FormatRemaining(PCHAR Out, ULONG Size)
{
    ULONGLONG elapsed = ShTicks() - Fo.WorkStartTick;
    ULONGLONG left = Fo.Total > Fo.Done ? Fo.Total - Fo.Done : 0;
    if (Fo.Phase == PH_DISCOVER || elapsed < 800 || !Fo.Done) { strncpy(Out, "Calculating...", Size); return; }
    ULONGLONG rate = Fo.Done * 1000 / MAX(elapsed, 1ull);            /* units per second */
    ULONG sec = rate ? (ULONG)(left / rate) + 1 : 0;
    if (sec < 5) strncpy(Out, "A few seconds remaining", Size);
    else if (sec < 60) _snprintf(Out, Size, "About %u seconds remaining", (sec + 4) / 5 * 5);
    else _snprintf(Out, Size, "About %u minute%s remaining", (sec + 30) / 60, (sec + 30) / 60 == 1 ? "" : "s");
}

static VOID PaintBar(PSURFACE s, RECT r, ULONG Pct, BOOLEAN Paused)
{
    GdiGradientRect(s, r, RGB(230, 230, 230), RGB(246, 246, 246));
    GdiRoundFrame(s, r, 1, RGB(160, 166, 172));
    LONG fill = (r.right - r.left - 2) * (LONG)Pct / 100;
    if (fill > 0) {
        RECT f = MakeRect(r.left + 1, r.top + 1, fill, r.bottom - r.top - 2);
        if (Paused) GdiGradientRect(s, f, RGB(250, 226, 120), RGB(214, 170, 30));
        else GdiGradientRect(s, f, RGB(140, 230, 120), RGB(30, 160, 40));
        GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, (f.bottom - f.top) / 2), ARGB(70, 255, 255, 255));
        /* a soft glint that travels along the bar, like Windows 7 */
        LONG span = r.right - r.left;
        LONG gx = r.left + (LONG)((ShTicks() / 6) % (ULONG)(span + 120)) - 60;
        RECT g = MakeRect(gx, f.top, 60, f.bottom - f.top), gc;
        if (!Paused && IntersectRect(&gc, &g, &f)) {
            RECT clip = s->Clip, cc;
            if (IntersectRect(&cc, &clip, &gc)) {
                GdiSetClip(s, &cc);
                GdiSoftGlow(s, gx + 30, (f.top + f.bottom) / 2, 30, ARGB(90, 255, 255, 255));
                GdiSetClip(s, &clip);
            }
        }
    }
}

static VOID PaintOption(PSHWINDOW w, PSURFACE s, RECT r, int Id, PCSTR Title, PCSTR Line1, PCSTR Line2)
{
    BOOLEAN hot = w->Hot == Id;
    if (hot) ShDrawSelection(s, r, FALSE, TRUE);
    LONG x = r.left + 14;
    FontDraw(s, Apxw.FontUiBold, x, r.top + 20, "\xE2\x86\x92", ShColors.Heading);
    FontDraw(s, Apxw.FontUiBold, x + 20, r.top + 20, Title, ShColors.Heading);
    FontDrawFit(s, Apxw.FontUi, x + 20, r.top + 39, Line1, RGB(60, 70, 82), r.right - x - 30);
    if (Line2) FontDrawFit(s, Apxw.FontSmall, x + 20, r.top + 56, Line2, RGB(110, 120, 132), r.right - x - 30);
}

static VOID PaintOp(PSHWINDOW w, PSURFACE s, RECT c)
{
    CHAR b[256], t1[32], t2[32];
    LONG x = c.left + 16;
    ExAcquireFastMutex(&Fo.Lock);
    if (Fo.Phase == PH_CONFLICT) {
        GdiDrawImage(s, ShIcons.Copy, x - 4, c.top + 8, 255);
        FontDraw(s, Apxw.FontUiBold, x + 50, c.top + 26, "There is already a file with the same name", ShColors.Heading);
        FontDrawFit(s, Apxw.FontUi, x + 50, c.top + 46, "in this location. Click the file you want to keep.", RGB(40, 50, 62), c.right - x - 70);
        _snprintf(b, sizeof(b), "%s  (%s)", Fo.AskName, Fo.AskSrcInfo);
        PaintOption(w, s, OptionRect(c, 0), EL_OPT_REPLACE, Fo.Op == FO_MOVE ? "Move and Replace" : "Copy and Replace",
                    Fo.Op == FO_MOVE ? "Replace the file in the destination with the one you are moving"
                                     : "Replace the file in the destination with the one you are copying", b);
        _snprintf(b, sizeof(b), "%s  (%s)", Fo.AskName, Fo.AskDstInfo);
        PaintOption(w, s, OptionRect(c, 1), EL_OPT_SKIP, Fo.Op == FO_MOVE ? "Don't move" : "Don't copy",
                    "No files will be changed. Leave this file in the destination:", b);
        _snprintf(b, sizeof(b), "The file you are copying will be renamed \"%s\"", Fo.AskKeepName);
        PaintOption(w, s, OptionRect(c, 2), EL_OPT_KEEP, Fo.Op == FO_MOVE ? "Move, but keep both files" : "Copy, but keep both files",
                    b, NULL);
        ExReleaseFastMutex(&Fo.Lock);
        RECT a = AllRect(c);
        ShDrawCheckbox(s, a.left, a.top + 1, Fo.ApplyAll, w->Hot == EL_ALL);
        FontDraw(s, Apxw.FontUi, a.left + 22, a.top + 13, "Do this for all conflicts", RGB(20, 20, 20));
        ShDrawButton(s, CancelRect(c), "Cancel", w->Hot == EL_CANCELBTN, w->Pressed == EL_CANCELBTN);
        return;
    }
    if (Fo.Phase == PH_ERROR) {
        if (ShIcons.MbError) GdiDrawImage(s, ShIcons.MbError, x, c.top + 18, 255);
        FontDraw(s, Apxw.FontUiBold, x + 46, c.top + 30, "An error is keeping this item from finishing", ShColors.Heading);
        /* wrap the message over three lines */
        PCSTR p = Fo.AskText;
        for (int line = 0; line < 4 && *p; line++) {
            CHAR l[120];
            ULONG n = 0, cut = 0;
            while (p[n] && n < sizeof(l) - 1) {
                l[n] = p[n];
                l[n + 1] = 0;
                if (p[n] == ' ') cut = n;
                if (FontMeasure(Apxw.FontUi, l) > c.right - x - 66 && cut) { n = cut; break; }
                n++;
            }
            l[n] = 0;
            FontDraw(s, Apxw.FontUi, x + 46, c.top + 56 + line * 19, l, RGB(30, 30, 30));
            p += n;
            while (*p == ' ') p++;
        }
        ExReleaseFastMutex(&Fo.Lock);
        ShDrawButton(s, ErrButton(c, 0), "Try Again", w->Hot == EL_RETRY, w->Pressed == EL_RETRY);
        ShDrawButton(s, ErrButton(c, 1), "Skip", w->Hot == EL_SKIPBTN, w->Pressed == EL_SKIPBTN);
        ShDrawButton(s, ErrButton(c, 2), "Cancel", w->Hot == EL_CANCELBTN, w->Pressed == EL_CANCELBTN);
        return;
    }

    /* the normal progress view */
    ULONG items = Fo.TotalItems;
    ShFormatSize(t1, sizeof(t1), Fo.TotalBytes);
    if (Fo.Phase == PH_DISCOVER) _snprintf(b, sizeof(b), "%s %u item%s...", Verb(TRUE), items, items == 1 ? "" : "s");
    else if (Fo.Op == FO_DELETE || !Fo.TotalBytes) _snprintf(b, sizeof(b), "%s %u item%s", Verb(TRUE), items, items == 1 ? "" : "s");
    else _snprintf(b, sizeof(b), "%s %u item%s (%s)", Verb(TRUE), items, items == 1 ? "" : "s", t1);
    FontDraw(s, Apxw.FontUi, x, c.top + 24, b, RGB(30, 30, 30));
    CHAR from[96] = "", to[96] = "";
    WCHAR p[260];
    ParentOf(p, ARRAYSIZE(p), Fo.Src[0]);
    ToUtf8(from, sizeof(from), p[3] ? ShLeafName(p) : p);
    if (Fo.Dest[0]) ToUtf8(to, sizeof(to), Fo.Dest[3] ? ShLeafName(Fo.Dest) : Fo.Dest);
    if (Fo.Op == FO_DELETE) _snprintf(b, sizeof(b), "from %s", from);
    else _snprintf(b, sizeof(b), "from %s to %s", from, to);
    FontDrawFit(s, Apxw.FontUi, x, c.top + 43, b, ShColors.Heading, c.right - x - 16);
    FormatRemaining(b, sizeof(b));
    FontDraw(s, Apxw.FontUiBold, x, c.top + 72, b, RGB(30, 30, 30));
    PaintBar(s, MakeRect(x, c.top + 84, c.right - c.left - 32, 16), Percent(), FALSE);
    if (Fo.Details) {
        LONG y = c.top + 124;
        _snprintf(b, sizeof(b), "Name:  %s", Fo.CurName);
        FontDrawFit(s, Apxw.FontUi, x, y, b, RGB(40, 40, 40), c.right - x - 16);
        _snprintf(b, sizeof(b), "From:  %s", Fo.CurFrom);
        FontDrawFit(s, Apxw.FontUi, x, y + 19, b, RGB(40, 40, 40), c.right - x - 16);
        if (Fo.Op != FO_DELETE) {
            _snprintf(b, sizeof(b), "To:  %s", Fo.CurTo);
            FontDrawFit(s, Apxw.FontUi, x, y + 38, b, RGB(40, 40, 40), c.right - x - 16);
        }
        ULONG leftItems = Fo.TotalItems > Fo.DoneItems ? Fo.TotalItems - Fo.DoneItems : 0;
        ShFormatSize(t2, sizeof(t2), Fo.TotalBytes > Fo.DoneBytes ? Fo.TotalBytes - Fo.DoneBytes : 0);
        if (Fo.Op == FO_DELETE) _snprintf(b, sizeof(b), "Items remaining:  %u", leftItems);
        else _snprintf(b, sizeof(b), "Items remaining:  %u (%s)", leftItems, t2);
        FontDraw(s, Apxw.FontUi, x, y + 57, b, RGB(40, 40, 40));
        if (Fo.Op != FO_DELETE && Fo.Speed) {
            ShFormatSize(t2, sizeof(t2), Fo.Speed);
            _snprintf(b, sizeof(b), "Speed:  %s/s", t2);
            FontDraw(s, Apxw.FontUi, c.left + 250, y + 57, b, RGB(40, 40, 40));
        }
    }
    ExReleaseFastMutex(&Fo.Lock);
    RECT d = DetailsRect(c);
    BOOLEAN hot = w->Hot == EL_DETAILS;
    ULONG ink = hot ? ShMix(ShColors.Heading, RGB(255, 255, 255), 60) : ShColors.Heading;
    for (LONG i = 0; i < 4; i++) {                                  /* a small chevron, up or down */
        LONG yy = Fo.Details ? d.top + 6 + i : d.top + 9 - i;
        GdiFillRect(s, MakeRect(d.left + 3 + i, yy, 1, 1), ink);
        GdiFillRect(s, MakeRect(d.left + 9 - i, yy, 1, 1), ink);
    }
    FontDraw(s, Apxw.FontUi, d.left + 18, d.top + 14, Fo.Details ? "Fewer details" : "More details", ink);
    ShDrawButton(s, CancelRect(c), "Cancel", w->Hot == EL_CANCELBTN, w->Pressed == EL_CANCELBTN);
}

static int HitOp(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (Fo.Phase == PH_ERROR) {
        for (int i = 0; i < 3; i++) { r = ErrButton(c, i); if (PtInRect(&r, x, y)) return i == 0 ? EL_RETRY : i == 1 ? EL_SKIPBTN : EL_CANCELBTN; }
        return 0;
    }
    r = CancelRect(c);
    if (PtInRect(&r, x, y)) return EL_CANCELBTN;
    if (Fo.Phase == PH_CONFLICT) {
        for (int i = 0; i < 3; i++) { r = OptionRect(c, i); if (PtInRect(&r, x, y)) return EL_OPT_REPLACE + i; }
        r = AllRect(c);
        if (PtInRect(&r, x, y)) return EL_ALL;
        return 0;
    }
    r = DetailsRect(c);
    if (PtInRect(&r, x, y)) return EL_DETAILS;
    return 0;
}

static VOID AnswerWith(int A)
{
    Fo.Answer = A;
    KeSetEvent(&Fo.AnswerEvent, 0, FALSE);
}

static VOID RequestCancel(VOID)
{
    Fo.Cancel = TRUE;
    if (Fo.Phase == PH_CONFLICT || Fo.Phase == PH_ERROR) AnswerWith(ANS_CANCEL);
    strcpy(Fo.Title, "Cancelling...");
    ShInvalidateWindow(&FileOpWindow);
}

static VOID ClickOp(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    switch (id) {
    case EL_CANCELBTN: RequestCancel(); break;
    case EL_DETAILS: Fo.Details = !Fo.Details; FitWindow(); break;
    case EL_ALL: Fo.ApplyAll = !Fo.ApplyAll; break;
    case EL_OPT_REPLACE: if (Fo.Phase == PH_CONFLICT) AnswerWith(ANS_REPLACE); break;
    case EL_OPT_SKIP: if (Fo.Phase == PH_CONFLICT) AnswerWith(ANS_SKIP); break;
    case EL_OPT_KEEP: if (Fo.Phase == PH_CONFLICT) AnswerWith(ANS_KEEPBOTH); break;
    case EL_RETRY: if (Fo.Phase == PH_ERROR) AnswerWith(ANS_RETRY); break;
    case EL_SKIPBTN: if (Fo.Phase == PH_ERROR) AnswerWith(ANS_SKIP); break;
    default: break;
    }
    ShInvalidateWindow(w);
}

static VOID KeyOp(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (k->Code == 0x01 && !k->E0) RequestCancel();
}

static BOOLEAN QueryCloseOp(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Fo.Phase != PH_IDLE && Fo.Phase != PH_DONE) RequestCancel();      /* X = Cancel, like Windows */
    return FALSE;                                                         /* it closes itself when the thread ends */
}

/* driven from the shell's loop even while the window is hidden (quick jobs never show it) */
VOID ShFileOpsTick(VOID)
{
    PSHWINDOW w = &FileOpWindow;
    if (Fo.Phase == PH_IDLE) return;
    ULONGLONG now = ShTicks();
    if (Fo.Phase == PH_DONE) {
        BOOLEAN wasOpen = w->Open;
        ULONGLONG took = now - Fo.StartTick;
        SH_FILEOP op = Fo.Op;
        BOOLEAN cancelled = Fo.Cancel;
        Fo.Phase = PH_IDLE;
        if (wasOpen) ShCloseWindow(w);
        ShFilesChanged();
        if (!cancelled) {
            if (took > 4000 && op != FO_DELETE && op != FO_RECYCLE) ShPlaySound(SND_NOTIFY);   /* (Empty Garbage Bin: only when it's emptied) */
        }
        return;
    }
    /* show the window when the job takes longer than a moment, or needs an answer */
    if (!w->Open && (now - Fo.StartTick > 700 || Fo.Phase == PH_CONFLICT || Fo.Phase == PH_ERROR)) {
        RECT wa = ShWorkArea();
        LONG ww = WIN_W + 2 * FRAME, hh = WantedHeight() + TITLE_H + FRAME;
        w->Rect = MakeRect((wa.right - ww) / 2, (wa.bottom - hh) / 2 - 60, ww, hh);
        ShOpenWindow(w);
    }
    if (!w->Open) return;
    FitWindow();
    /* speed: bytes over the last second or so */
    if (now - Fo.SpeedTick >= 1000) {
        ULONGLONG d = Fo.DoneBytes - MIN(Fo.SpeedBase, Fo.DoneBytes);
        ULONGLONG sp = d * 1000 / (now - Fo.SpeedTick);
        Fo.Speed = Fo.Speed ? (Fo.Speed + sp) / 2 : sp;
        Fo.SpeedBase = Fo.DoneBytes;
        Fo.SpeedTick = now;
    }
    if (now - Fo.LastPaint >= 120 && !w->Minimized) {
        Fo.LastPaint = now;
        if (Fo.Cancel) strcpy(Fo.Title, "Cancelling...");
        else if (Fo.Phase == PH_DISCOVER) _snprintf(Fo.Title, sizeof(Fo.Title), "%s...", Verb(TRUE));
        else if (!Fo.Cancel && Fo.Phase == PH_WORK) _snprintf(Fo.Title, sizeof(Fo.Title), "%u%% complete", Percent());
        else if (Fo.Phase == PH_CONFLICT) strcpy(Fo.Title, Fo.Op == FO_MOVE ? "Move File" : "Copy File");
        else if (Fo.Phase == PH_ERROR) strcpy(Fo.Title, Fo.Op == FO_DELETE ? "Delete File" : Fo.Op == FO_MOVE ? "Move Item" : "Copy Item");
        ShInvalidateWindow(w);
        ShInvalidateTaskbar();                                                  /* the taskbar button shows the title */
    }
}

VOID FileOpsInitialize(VOID)
{
    ExInitializeFastMutex(&Fo.Lock);
    KeInitializeEvent(&Fo.AnswerEvent, SynchronizationEvent, FALSE);
    SHWINDOW *w = &FileOpWindow;
    w->Title = "Copying...";
    w->Icon = ShIcons.Copy16;
    w->Rect = MakeRect(270, 200, WIN_W + 2 * FRAME, H_SIMPLE + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = PaintOp;
    w->HitTest = HitOp;
    w->Click = ClickOp;
    w->Key = KeyOp;
    w->QueryClose = QueryCloseOp;
}
