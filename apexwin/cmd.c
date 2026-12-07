/*
 * cmd.c - Command Prompt: a console window with a cmd.exe-style interpreter.
 *
 * Built-in commands work on the real file systems through the Zw file API:
 *   dir cd md rd del copy move ren type more find tree echo cls ver vol
 *   date time mem tasklist systeminfo color title start notepad
 *   shutdown whoami hostname exit help, drive switching (C: D:),
 *   output redirection (> and >>), and simple .bat files.
 * The console keeps a scrollback of output lines, a history of typed
 * commands (Up/Down), Tab completion of file names and a blinking cursor.
 */
#include "shell.h"
#include "http.h"

#define CON_LINES   1000
#define LINE_BYTES  400
#define IN_MAX      250
#define HISTORY     32
#define PAD         6
#define SB          17
#define MAX_DENTS   1024

SHWINDOW CmdWindow;

typedef struct _CLINE { CHAR T[LINE_BYTES + 1]; USHORT Len, Chars; } CLINE;

/* each tab is a session of its own (Milestone 36): its output, input, history, folders and colours */
enum { ASK_NONE, ASK_DEL, ASK_RD };
typedef struct _CMD_SESSION {
    CLINE *Lines_;                       /* ring of finished output lines */
    ULONG Head_, LineCount_;
    CLINE Cur_;                          /* the line being written */
    CHAR Input_[IN_MAX + 1];
    ULONG InLen_, InCaret_;
    CHAR History_[HISTORY][IN_MAX + 1];
    ULONG HistCount_, HistPos_;
    LONG ScrollRows_;                    /* rows scrolled back from the bottom */
    WCHAR DriveCwd_[26][260];
    WCHAR CurDrive_;
    UCHAR Color_;
    CHAR ConTitle_[96];
    BOOLEAN Started_;
    ULONG BatchDepth_;
    BOOLEAN BatchEcho_;
    PCHAR Cap_;                          /* output capture for "> file" */
    ULONG CapLen_, CapMax_;
    BOOLEAN CapOverflow_;
    int Ask_;                            /* a yes/no question waiting for the next line */
    CHAR AskText_[300];
    WCHAR AskPath_[260], AskPattern_[128];
} CMD_SESSION;
#define MAX_TABS 8
static CMD_SESSION *Tabs[MAX_TABS];
static int TabCount, TabCur;
static CMD_SESSION *S;                  /* the tab being shown (and, while a command runs, its tab) */
#define Lines (S->Lines_)
#define Head (S->Head_)
#define LineCount (S->LineCount_)
#define Cur (S->Cur_)
#define Input (S->Input_)
#define InLen (S->InLen_)
#define InCaret (S->InCaret_)
#define History (S->History_)
#define HistCount (S->HistCount_)
#define HistPos (S->HistPos_)
#define ScrollRows (S->ScrollRows_)
#define DriveCwd (S->DriveCwd_)
#define CurDrive (S->CurDrive_)
#define Color (S->Color_)
#define ConTitle (S->ConTitle_)
#define Started (S->Started_)
#define BatchDepth (S->BatchDepth_)
#define BatchEcho (S->BatchEcho_)
#define Cap (S->Cap_)
#define CapLen (S->CapLen_)
#define CapMax (S->CapMax_)
#define CapOverflow (S->CapOverflow_)
#define Ask (S->Ask_)
#define AskText (S->AskText_)
#define AskPath (S->AskPath_)
#define AskPattern (S->AskPattern_)
static BOOLEAN CaretOn = TRUE;
static RECT CaretAt;                    /* where Paint put the cursor: the blink redraws only that */
static ULONGLONG LastBlink;
static LONG Adv16, LineH, Ascent;
static int ScrollDrag;                  /* 1 while dragging the thumb */
static LONG ScrollGrab;

static const ULONG Palette[16] = {
    RGB(12, 12, 12), RGB(0, 55, 218), RGB(19, 161, 14), RGB(58, 150, 221), RGB(197, 15, 31), RGB(136, 23, 152),
    RGB(193, 156, 0), RGB(204, 204, 204), RGB(118, 118, 118), RGB(59, 120, 255), RGB(22, 198, 12),
    RGB(97, 214, 214), RGB(231, 72, 86), RGB(180, 0, 158), RGB(249, 241, 165), RGB(242, 242, 242) };

static VOID Execute(PCSTR Line);
static VOID Changed(VOID);

/* ================================================================ small helpers */
static BOOLEAN IsCont(UCHAR c) { return (c & 0xC0) == 0x80; }
static ULONG CharCount(PCSTR s, ULONG n) { ULONG k = 0; for (ULONG i = 0; i < n; i++) if (!IsCont((UCHAR)s[i])) k++; return k; }
static ULONG ByteAt(PCSTR s, ULONG n, ULONG Chars)          /* byte offset of character number Chars */
{
    ULONG k = 0, i = 0;
    for (; i < n; i++) { if (!IsCont((UCHAR)s[i])) { if (k == Chars) return i; k++; } }
    return n;
}

static ULONG U8to16(PWCHAR Out, ULONG OutChars, PCSTR In)
{
    ULONG n = 0;
    const UCHAR *s = (const UCHAR *)In;
    while (*s && n + 1 < OutChars) {
        ULONG c = *s++;
        if (c >= 0xC0 && c < 0xE0 && (*s & 0xC0) == 0x80) c = ((c & 0x1F) << 6) | (*s++ & 0x3F);
        else if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
            c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F);
            s += 2;
        } else if (c >= 0x80) c = '?';
        Out[n++] = (WCHAR)c;
    }
    Out[n] = 0;
    return n;
}

static PCSTR Nm(PCWSTR w)                /* wide -> UTF-8 in one of a few rotating buffers, for printing */
{
    static CHAR buf[4][540];
    static int k;
    PCHAR b = buf[k++ & 3];
    ShUtf16ToUtf8(b, sizeof(buf[0]), w, (ULONG)wcslen(w));
    return b;
}

static WCHAR Up(WCHAR c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }

static BOOLEAN WildMatch(PCWSTR p, PCWSTR n)
{
    if (!_wcsicmp(p, L"*.*")) return TRUE;
    while (*p) {
        if (*p == '*') {
            while (*p == '*') p++;
            if (!*p) return TRUE;
            for (; *n; n++) if (WildMatch(p, n)) return TRUE;
            return FALSE;
        }
        if (!*n) return *p == '.' && !p[1];            /* "name." matches "name" */
        if (*p != '?' && Up(*p) != Up(*n)) return FALSE;
        p++; n++;
    }
    return !*n;
}

static BOOLEAN HasWild(PCWSTR s) { for (; *s; s++) if (*s == '*' || *s == '?') return TRUE; return FALSE; }

static VOID FormatNumber(PCHAR Out, ULONGLONG v)       /* 1234567 -> 1,234,567 */
{
    CHAR t[32];
    int n = 0;
    do { t[n++] = (CHAR)('0' + v % 10); v /= 10; } while (v);
    int k = 0;
    for (int i = n - 1; i >= 0; i--) { Out[k++] = t[i]; if (i && i % 3 == 0) Out[k++] = ','; }
    Out[k] = 0;
}

static VOID JoinW(PWCHAR Out, PCWSTR Dir, PCWSTR Name)
{
    wcscpy(Out, Dir);
    SIZE_T n = wcslen(Out);
    if (n && Out[n - 1] != '\\') { Out[n++] = '\\'; Out[n] = 0; }
    if (wcslen(Out) + wcslen(Name) < 259) wcscat(Out, Name);
}

static PCWSTR Leaf(PCWSTR p) { PCWSTR l = p; for (; *p; p++) if (*p == '\\') l = p + 1; return l; }

static VOID ParentOf(PWCHAR Out, PCWSTR Path)
{
    wcscpy(Out, Path);
    SIZE_T n = wcslen(Out);
    while (n && Out[n - 1] != '\\') n--;
    if (n <= 3) Out[3] = 0; else Out[n - 1] = 0;
}

/* ================================================================ output */
static VOID PushLine(VOID)
{
    ULONG slot = (Head + LineCount) % CON_LINES;
    if (LineCount == CON_LINES) Head = (Head + 1) % CON_LINES; else LineCount++;
    Lines[slot] = Cur;
    Cur.Len = Cur.Chars = 0;
    Cur.T[0] = 0;
}

static VOID CapPut(CHAR c)
{
    if (CapLen + 2 > CapMax) {
        ULONG n = CapMax ? CapMax * 2 : 4096;
        if (n > 8 * 1024 * 1024) { CapOverflow = TRUE; return; }
        PCHAR nb = ExAllocatePoolWithTag(NonPagedPool, n, 'paCC');
        if (!nb) { CapOverflow = TRUE; return; }
        if (Cap) { memcpy(nb, Cap, CapLen); ExFreePool(Cap); }
        Cap = nb;
        CapMax = n;
    }
    Cap[CapLen++] = c;
}

static VOID OutN(PCSTR s, ULONG n)
{
    for (ULONG i = 0; i < n; i++) {
        CHAR c = s[i];
        if (Cap) {
            if (c == '\n') CapPut('\r');
            CapPut(c);
            continue;
        }
        if (c == '\r') continue;
        if (c == '\n') { PushLine(); continue; }
        if (c == '\t') { do { OutN(" ", 1); } while (Cur.Chars % 8); continue; }
        if ((UCHAR)c < 32) c = ' ';
        if (Cur.Len >= LINE_BYTES && !IsCont((UCHAR)c)) PushLine();
        Cur.T[Cur.Len++] = c;
        Cur.T[Cur.Len] = 0;
        if (!IsCont((UCHAR)c)) Cur.Chars++;
    }
}

static VOID Out(PCSTR Fmt, ...)
{
    CHAR b[700];
    va_list ap;
    va_start(ap, Fmt);
    int n = _vsnprintf(b, sizeof(b), Fmt, ap);
    va_end(ap);
    if (n < 0) n = 0;
    if (n > (int)sizeof(b) - 1) n = sizeof(b) - 1;
    OutN(b, (ULONG)n);
}

static VOID Cls(VOID) { Head = LineCount = 0; Cur.Len = Cur.Chars = 0; Cur.T[0] = 0; ScrollRows = 0; }

/* ================================================================ paths */
static PWCHAR Cwd(VOID) { return DriveCwd[CurDrive - 'A']; }

static BOOLEAN DirExists(PCWSTR P)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, P, FILE_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static BOOLEAN FileExists(PCWSTR P)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, P, FILE_NON_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static BOOLEAN DriveExists(WCHAR L)
{
    WCHAR root[] = L"X:\\";
    root[0] = L;
    return DirExists(root);
}

/* "foo", "..\bar", "\x", "D:y", "D:\z" -> a clean absolute path like C:\a\b */
static BOOLEAN Resolve(PCSTR Arg, PWCHAR Out)
{
    WCHAR a[260], tmp[520];
    U8to16(a, ARRAYSIZE(a), Arg);
    PCWSTR p = a;
    WCHAR drive = CurDrive;
    if (p[0] && p[1] == ':') { drive = Up(p[0]); p += 2; }
    if (drive < 'A' || drive > 'Z') return FALSE;
    if (*p == '\\' || *p == '/') { tmp[0] = drive; tmp[1] = ':'; tmp[2] = 0; }
    else {
        wcscpy(tmp, DriveCwd[drive - 'A'][0] ? DriveCwd[drive - 'A'] : L"X:\\");
        tmp[0] = drive;
        SIZE_T n = wcslen(tmp);
        if (tmp[n - 1] != '\\') { tmp[n++] = '\\'; tmp[n] = 0; }
    }
    if (wcslen(tmp) + wcslen(p) >= ARRAYSIZE(tmp) - 1) return FALSE;
    wcscat(tmp, p);
    /* normalise the components */
    WCHAR res[260];
    res[0] = drive; res[1] = ':'; res[2] = 0;
    SIZE_T rl = 2;
    PCWSTR q = tmp + 2;
    while (*q) {
        while (*q == '\\' || *q == '/') q++;
        if (!*q) break;
        WCHAR comp[260];
        SIZE_T cl = 0;
        while (*q && *q != '\\' && *q != '/' && cl < 259) comp[cl++] = *q++;
        comp[cl] = 0;
        while (cl && comp[cl - 1] == ' ') comp[--cl] = 0;        /* trailing spaces */
        if (!wcscmp(comp, L".") || !cl) continue;
        if (!wcscmp(comp, L"..") || !wcscmp(comp, L"...")) {
            while (rl > 2 && res[rl - 1] != '\\') rl--;
            if (rl > 2) rl--;
            res[rl] = 0;
            continue;
        }
        if (rl + 1 + cl >= 259) return FALSE;
        res[rl++] = '\\';
        memcpy(res + rl, comp, cl * 2);
        rl += cl;
        res[rl] = 0;
    }
    if (rl == 2) { res[2] = '\\'; res[3] = 0; }
    wcscpy(Out, res);
    return TRUE;
}

/* ================================================================ directory listing */
typedef struct _DENT { WCHAR Name[128]; ULONG Attr; ULONGLONG Size; LARGE_INTEGER Mtime; } DENT;

static int DentCmp(DENT *a, DENT *b) { return _wcsicmp(a->Name, b->Name); }

/* entries of Dir matching Pattern (NULL = all); caller frees *List */
static NTSTATUS ListDir(PCWSTR Dir, PCWSTR Pattern, DENT **List, PULONG N)
{
    *List = NULL;
    *N = 0;
    if (ShPathPrivate(Dir) && !ShElevated(&CmdWindow)) return STATUS_ACCESS_DENIED;     /* someone else's folder */
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    DENT *l = ExAllocatePoolWithTag(NonPagedPool, sizeof(DENT) * MAX_DENTS, 'tnDC');
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'fbDC');
    ULONG n = 0, got;
    BOOLEAN restart = TRUE;
    while (l && buf && n < MAX_DENTS && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            DENT *e = &l[n];
            ULONG cn = MIN(d->FileNameLength / 2, 127u);
            memcpy(e->Name, d->FileName, cn * 2);
            e->Name[cn] = 0;
            e->Attr = d->FileAttributes;
            e->Size = d->EndOfFile.QuadPart;
            e->Mtime = d->LastWriteTime;
            BOOLEAN dots = !wcscmp(e->Name, L".") || !wcscmp(e->Name, L"..");
            if (!dots && (!Pattern || WildMatch(Pattern, e->Name)) && n < MAX_DENTS) n++;
            if (!d->NextEntryOffset || n >= MAX_DENTS) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    if (!l) return STATUS_INSUFFICIENT_RESOURCES;
    for (ULONG i = 1; i < n; i++)
        for (ULONG j = i; j > 0 && DentCmp(&l[j], &l[j - 1]) < 0; j--) { DENT t = l[j]; l[j] = l[j - 1]; l[j - 1] = t; }
    *List = l;
    *N = n;
    return STATUS_SUCCESS;
}

/* split "C:\a\*.txt" into dir "C:\a" and pattern "*.txt"; a folder gets pattern NULL */
static VOID SplitPattern(PCWSTR Full, PWCHAR Dir, PWCHAR Pattern, BOOLEAN *IsPattern)
{
    *IsPattern = FALSE;
    Pattern[0] = 0;
    wcscpy(Dir, Full);
    if (HasWild(Leaf(Full)) || !DirExists(Full)) {
        wcsncpy(Pattern, Leaf(Full), 127);
        Pattern[127] = 0;
        ParentOf(Dir, Full);
        *IsPattern = TRUE;
    }
}

static PCSTR ErrText(NTSTATUS st)
{
    switch (st) {
    case STATUS_OBJECT_NAME_NOT_FOUND: return "The system cannot find the file specified.";
    case STATUS_OBJECT_PATH_NOT_FOUND: return "The system cannot find the path specified.";
    case STATUS_OBJECT_NAME_COLLISION: return "A duplicate file name exists, or the file cannot be found.";
    case STATUS_MEDIA_WRITE_PROTECTED: return "The media is write protected.";
    case STATUS_DISK_FULL: return "There is not enough space on the disk.";
    case STATUS_OBJECT_NAME_INVALID: return "The filename, directory name, or volume label syntax is incorrect.";
    case STATUS_DIRECTORY_NOT_EMPTY: return "The directory is not empty.";
    case STATUS_ACCESS_DENIED: return "Access is denied.";
    default: break;
    }
    static CHAR b[64];
    _snprintf(b, sizeof(b), "The operation failed (status %08X).", st);
    return b;
}

/* ================================================================ file operations */
/* User Account Control: protected places need "Run as administrator" */
static BOOLEAN Denied(PCWSTR P) { return !ShMayWrite(&CmdWindow, P); }

static NTSTATUS DeletePath(PCWSTR P)
{
    if (Denied(P)) return STATUS_ACCESS_DENIED;
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, P, 0);
    if (!NT_SUCCESS(st)) return st;
    FILE_DISPOSITION_INFORMATION del = { TRUE };
    st = ZwSetInformationFile(h, &del, sizeof(del), FileDispositionInformation);
    ZwClose(h);
    return st;
}

static NTSTATUS DeleteTree(PCWSTR P, ULONG Depth)
{
    if (Depth > 24) return STATUS_UNSUCCESSFUL;
    if (DirExists(P)) {
        DENT *l;
        ULONG n;
        NTSTATUS st = ListDir(P, NULL, &l, &n);
        if (!NT_SUCCESS(st)) return st;
        for (ULONG i = 0; i < n && NT_SUCCESS(st); i++) {
            WCHAR c[260];
            JoinW(c, P, l[i].Name);
            st = DeleteTree(c, Depth + 1);
        }
        ExFreePool(l);
        if (!NT_SUCCESS(st)) return st;
    }
    return DeletePath(P);
}

static NTSTATUS CopyFile(PCWSTR Src, PCWSTR Dst)
{
    PVOID data;
    ULONG size;
    if (Denied(Dst)) return STATUS_ACCESS_DENIED;
    NTSTATUS st = IoReadWholeFile(Src, &data, &size);
    if (!NT_SUCCESS(st)) return st;
    st = IoWriteWholeFile(Dst, data, size);
    ExFreePool(data);
    return st;
}

static NTSTATUS MakeDir(PCWSTR P)
{
    if (Denied(P)) return STATUS_ACCESS_DENIED;
    HANDLE h;
    NTSTATUS st = ZwCreateFile(&h, P, FILE_CREATE, FILE_DIRECTORY_FILE, 0, NULL);
    if (NT_SUCCESS(st)) ZwClose(h);
    return st;
}

static NTSTATUS CopyTree(PCWSTR Src, PCWSTR Dst, ULONG Depth, PULONG Files)
{
    if (Depth > 24) return STATUS_UNSUCCESSFUL;
    if (!DirExists(Src)) { NTSTATUS st = CopyFile(Src, Dst); if (NT_SUCCESS(st)) (*Files)++; return st; }
    NTSTATUS st = MakeDir(Dst);
    if (!NT_SUCCESS(st) && st != STATUS_OBJECT_NAME_COLLISION) return st;
    DENT *l;
    ULONG n;
    st = ListDir(Src, NULL, &l, &n);
    if (!NT_SUCCESS(st)) return st;
    for (ULONG i = 0; i < n && NT_SUCCESS(st); i++) {
        WCHAR a[260], b[260];
        JoinW(a, Src, l[i].Name);
        JoinW(b, Dst, l[i].Name);
        st = CopyTree(a, b, Depth + 1, Files);
    }
    ExFreePool(l);
    return st;
}

static NTSTATUS RenameIn(PCWSTR Path, PCWSTR NewName)
{
    if (Denied(Path)) return STATUS_ACCESS_DENIED;
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    UCHAR buf[sizeof(FILE_RENAME_INFORMATION) + 520];
    FILE_RENAME_INFORMATION *r = (FILE_RENAME_INFORMATION *)buf;
    r->ReplaceIfExists = FALSE;
    r->RootDirectory = NULL;
    r->FileNameLength = (ULONG)wcslen(NewName) * 2;
    memcpy(r->FileName, NewName, r->FileNameLength);
    st = ZwSetInformationFile(h, r, sizeof(buf), FileRenameInformation);
    ZwClose(h);
    return st;
}

/* ================================================================ arguments */
#define MAX_ARGS 24
typedef struct _ARGS {
    int Count;
    CHAR V[MAX_ARGS][260];
    CHAR Rest[IN_MAX + 1];      /* everything after the command word, as typed */
    CHAR Glue;                  /* '.', '/' or '\\' when typed right after the command ("cd..", "echo.") */
} ARGS;

typedef VOID (*CMD_FN)(ARGS *A);
typedef struct _CMD { PCSTR Name; CMD_FN Fn; PCSTR Summary; PCSTR Usage; } CMD;
static const CMD *FindCommand(PCSTR Name);

static VOID ParseArgs(PCSTR Line, ARGS *A)
{
    A->Count = 0;
    A->Rest[0] = 0;
    A->Glue = 0;
    PCSTR p = Line;
    while (*p && A->Count < MAX_ARGS) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (A->Count == 1 && !A->Rest[0]) { strncpy(A->Rest, p, IN_MAX); A->Rest[IN_MAX] = 0; }
        ULONG n = 0;
        BOOLEAN q = FALSE;
        while (*p && (q || (*p != ' ' && *p != '\t'))) {
            if (*p == '"') { q = !q; p++; continue; }
            if (A->Count == 0 && n && (*p == '/' || *p == '\\' || *p == '.')) {
                /* "cd.." "cd\" "dir/w" "echo.": a known command word ends here, like in cmd */
                A->V[0][n] = 0;
                if (FindCommand(A->V[0])) { A->Glue = *p; break; }
            }
            if (n < 259) A->V[A->Count][n++] = *p;
            p++;
        }
        A->V[A->Count][n] = 0;
        A->Count++;
    }
}

static BOOLEAN Switch(ARGS *A, PCSTR Name)            /* finds and removes /X */
{
    for (int i = 1; i < A->Count; i++)
        if (A->V[i][0] == '/' && !_stricmp(A->V[i] + 1, Name)) {
            for (int j = i; j + 1 < A->Count; j++) strcpy(A->V[j], A->V[j + 1]);
            A->Count--;
            return TRUE;
        }
    return FALSE;
}

static BOOLEAN HelpAsked(ARGS *A) { return A->Count > 1 && !strcmp(A->V[1], "/?"); }

/* ================================================================ commands */
static VOID CmdHelp(ARGS *A);

static VOID PrintVolume(WCHAR Drive)
{
    WCHAR root[] = L"X:\\";
    root[0] = Drive;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) { Out("The system cannot find the drive specified.\n"); return; }
    FILE_FS_VOLUME_INFORMATION vi;
    memset(&vi, 0, sizeof(vi));
    ZwQueryVolumeInformationFile(h, &vi, sizeof(vi), FileFsVolumeInformation);
    ZwClose(h);
    CHAR label[80];
    ShUtf16ToUtf8(label, sizeof(label), vi.VolumeLabel, vi.VolumeLabelLength / 2);
    if (label[0]) Out(" Volume in drive %c is %s\n", (CHAR)Drive, label);
    else Out(" Volume in drive %c has no label.\n", (CHAR)Drive);
    Out(" Volume Serial Number is %04X-%04X\n", vi.VolumeSerialNumber >> 16, vi.VolumeSerialNumber & 0xFFFF);
}

static ULONGLONG FreeBytes(WCHAR Drive)
{
    WCHAR root[] = L"X:\\";
    root[0] = Drive;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) return 0;
    FILE_FS_SIZE_INFORMATION si;
    ULONGLONG f = 0;
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation)))
        f = si.AvailableAllocationUnits.QuadPart * si.SectorsPerAllocationUnit * si.BytesPerSector;
    ZwClose(h);
    return f;
}

static VOID FormatDate(PCHAR Out, ULONG Size, LARGE_INTEGER T)
{
    TIME_FIELDS tf;
    RtlTimeToTimeFields(&T, &tf);
    ULONG h12 = tf.Hour % 12 ? tf.Hour % 12 : 12;
    _snprintf(Out, Size, "%02u/%02u/%04u  %02u:%02u %s", tf.Month, tf.Day, tf.Year, h12, tf.Minute, tf.Hour < 12 ? "AM" : "PM");
}

static VOID CmdDir(ARGS *A)
{
    BOOLEAN wide = Switch(A, "w"), bare = Switch(A, "b");
    WCHAR full[260], dir[260], pat[128];
    BOOLEAN isPat;
    if (!Resolve(A->Count > 1 ? A->V[1] : ".", full)) { Out("The system cannot find the path specified.\n"); return; }
    SplitPattern(full, dir, pat, &isPat);
    if (!bare) { PrintVolume(full[0]); Out("\n Directory of %s\n\n", Nm(dir)); }
    DENT *l;
    ULONG n;
    NTSTATUS st = ListDir(dir, isPat ? pat : NULL, &l, &n);
    if (!NT_SUCCESS(st)) { Out("%s\n", st == STATUS_OBJECT_NAME_NOT_FOUND ? "The system cannot find the path specified." : ErrText(st)); return; }
    if (!n) { ExFreePool(l); Out("File Not Found\n"); return; }
    ULONG files = 0, dirs = 0, col = 0;
    ULONGLONG bytes = 0;
    for (ULONG i = 0; i < n; i++) {
        DENT *e = &l[i];
        BOOLEAN isDir = (e->Attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDir) dirs++; else { files++; bytes += e->Size; }
        if (bare) { Out("%s\n", Nm(e->Name)); continue; }
        if (wide) {
            CHAR cell[160];
            _snprintf(cell, sizeof(cell), isDir ? "[%s]" : "%s", Nm(e->Name));
            Out("%-18s", cell);
            if (++col == 4) { Out("\n"); col = 0; }
            continue;
        }
        CHAR d[48], sz[32];
        FormatDate(d, sizeof(d), e->Mtime);
        if (isDir) Out("%s    <DIR>          %s\n", d, Nm(e->Name));
        else { FormatNumber(sz, e->Size); Out("%s %17s %s\n", d, sz, Nm(e->Name)); }
    }
    ExFreePool(l);
    if (bare) return;
    if (wide && col) Out("\n");
    CHAR b1[32], b2[32];
    FormatNumber(b1, bytes);
    FormatNumber(b2, FreeBytes(full[0]));
    Out("%16u File(s) %14s bytes\n", files, b1);
    Out("%16u Dir(s)  %14s bytes free\n", dirs, b2);
}

static VOID CmdCd(ARGS *A)
{
    BOOLEAN d = Switch(A, "d");
    if (A->Count < 2) { Out("%s\n", Nm(Cwd())); return; }
    PCSTR arg = A->V[1];
    if (arg[0] && arg[1] == ':' && !arg[2]) {                        /* "cd D:" shows D:'s folder */
        WCHAR L = Up(arg[0]);
        if (L < 'A' || L > 'Z' || !DriveExists(L)) { Out("The system cannot find the drive specified.\n"); return; }
        if (d) CurDrive = L;
        else Out("%s\n", Nm(DriveCwd[L - 'A'][0] ? DriveCwd[L - 'A'] : L"?"));
        return;
    }
    WCHAR full[260];
    if (!Resolve(arg, full) || !DirExists(full)) { Out("The system cannot find the path specified.\n"); return; }
    wcscpy(DriveCwd[full[0] - 'A'], full);
    if (d) CurDrive = full[0];
}

static VOID CmdMd(ARGS *A)
{
    if (A->Count < 2) { Out("The syntax of the command is incorrect.\n"); return; }
    for (int i = 1; i < A->Count; i++) {
        WCHAR full[260];
        if (!Resolve(A->V[i], full)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); continue; }
        if (DirExists(full) || FileExists(full)) { Out("A subdirectory or file %s already exists.\n", A->V[i]); continue; }
        /* create the missing folders along the way, like cmd's mkdir */
        WCHAR part[260];
        NTSTATUS st = STATUS_SUCCESS;
        for (SIZE_T k = 3; full[k - 1] && NT_SUCCESS(st); k++) {
            if (full[k] != '\\' && full[k]) continue;
            memcpy(part, full, k * 2);
            part[k] = 0;
            if (!DirExists(part)) st = MakeDir(part);
        }
        if (!NT_SUCCESS(st)) Out("%s\n", ErrText(st));
    }
    ExplorerRefresh();
}

static VOID DoRd(PCWSTR Path, BOOLEAN Tree)
{
    NTSTATUS st = Tree ? DeleteTree(Path, 0) : DeletePath(Path);
    if (!NT_SUCCESS(st)) Out("%s\n", ErrText(st));
    ExplorerRefresh();
}

static VOID CmdRd(ARGS *A)
{
    BOOLEAN s = Switch(A, "s"), q = Switch(A, "q");
    if (A->Count < 2) { Out("The syntax of the command is incorrect.\n"); return; }
    WCHAR full[260];
    if (!Resolve(A->V[1], full) || !DirExists(full)) { Out("The system cannot find the file specified.\n"); return; }
    if (wcslen(full) <= 3) { Out("You can't remove the root folder of a drive.\n"); return; }
    if (!_wcsnicmp(Cwd(), full, wcslen(full)) && (Cwd()[wcslen(full)] == 0 || Cwd()[wcslen(full)] == '\\')) {
        Out("The process cannot access the file because it is being used by another process.\n");
        return;
    }
    if (s && !q) {
        Ask = ASK_RD;
        wcscpy(AskPath, full);
        _snprintf(AskText, sizeof(AskText), "%s, Are you sure (Y/N)? ", A->V[1]);
        return;
    }
    if (!s) {
        DENT *l;
        ULONG n;
        if (NT_SUCCESS(ListDir(full, NULL, &l, &n))) {
            ExFreePool(l);
            if (n) { Out("The directory is not empty.\n"); return; }
        }
    }
    DoRd(full, s);
}

static VOID DoDel(PCWSTR Dir, PCWSTR Pattern)
{
    DENT *l;
    ULONG n, done = 0;
    NTSTATUS st = ListDir(Dir, Pattern, &l, &n);
    if (!NT_SUCCESS(st)) { Out("%s\n", ErrText(st)); return; }
    for (ULONG i = 0; i < n; i++) {
        if (l[i].Attr & FILE_ATTRIBUTE_DIRECTORY) continue;
        WCHAR p[260];
        JoinW(p, Dir, l[i].Name);
        st = DeletePath(p);
        if (NT_SUCCESS(st)) done++;
        else Out("%s - %s\n", Nm(p), ErrText(st));
    }
    ExFreePool(l);
    if (!done && NT_SUCCESS(st)) { WCHAR p[260]; JoinW(p, Dir, Pattern); Out("Could Not Find %s\n", Nm(p)); }
    ExplorerRefresh();
}

static VOID CmdDel(ARGS *A)
{
    BOOLEAN q = Switch(A, "q");
    Switch(A, "f");
    if (A->Count < 2) { Out("The syntax of the command is incorrect.\n"); return; }
    for (int i = 1; i < A->Count; i++) {
        WCHAR full[260], dir[260], pat[128];
        BOOLEAN isPat;
        if (!Resolve(A->V[i], full)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); continue; }
        SplitPattern(full, dir, pat, &isPat);
        if (!isPat) wcscpy(pat, L"*");                  /* "del folder" empties the folder, after asking */
        BOOLEAN all = !wcscmp(pat, L"*") || !wcscmp(pat, L"*.*");
        if (all && !q) {
            Ask = ASK_DEL;
            wcscpy(AskPath, dir);
            wcscpy(AskPattern, pat);
            WCHAR shown[260];
            JoinW(shown, dir, L"*");
            _snprintf(AskText, sizeof(AskText), "%s, Are you sure (Y/N)? ", Nm(shown));
            return;
        }
        DoDel(dir, pat);
    }
}

static VOID CmdRen(ARGS *A)
{
    if (A->Count != 3) { Out("The syntax of the command is incorrect.\n"); return; }
    WCHAR full[260], name[260];
    if (!Resolve(A->V[1], full)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); return; }
    U8to16(name, ARRAYSIZE(name), A->V[2]);
    for (PCWSTR p = name; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':') { Out("The syntax of the command is incorrect.\n"); return; }
    NTSTATUS st = RenameIn(full, name);
    if (!NT_SUCCESS(st)) Out("%s\n", ErrText(st));
    ExplorerRefresh();
}

static VOID CopyOrMove(ARGS *A, BOOLEAN Move)
{
    BOOLEAN y = Switch(A, "y");
    Switch(A, "v");
    if (A->Count < 2) { Out("The syntax of the command is incorrect.\n"); return; }
    WCHAR src[260], sdir[260], pat[128], dst[260];
    BOOLEAN isPat;
    if (!Resolve(A->V[1], src)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); return; }
    if (!Resolve(A->Count > 2 ? A->V[2] : ".", dst)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); return; }
    BOOLEAN srcIsDir = !HasWild(Leaf(src)) && DirExists(src);
    ULONG files = 0, dirs = 0;
    if (Move && srcIsDir) {
        /* a folder moves as a whole: a rename in the same parent, otherwise copy then delete */
        WCHAR target[260], sp[260], tp[260];
        if (DirExists(dst)) JoinW(target, dst, Leaf(src)); else wcscpy(target, dst);
        if (!_wcsnicmp(target, src, wcslen(src)) && target[wcslen(src)] == '\\') {
            Out("The folder can't be moved into itself.\n");
            return;
        }
        if (DirExists(target) || FileExists(target)) { Out("Cannot create a file when that file already exists.\n"); return; }
        ParentOf(sp, src);
        ParentOf(tp, target);
        NTSTATUS st;
        if (!_wcsicmp(sp, tp)) st = RenameIn(src, Leaf(target));
        else {
            ULONG n = 0;
            st = CopyTree(src, target, 0, &n);
            if (NT_SUCCESS(st)) st = DeleteTree(src, 0);
        }
        if (!NT_SUCCESS(st)) Out("%s\n", ErrText(st));
        else Out("        1 dir(s) moved.\n");
        ExplorerRefresh();
        return;
    }
    if (srcIsDir) { wcscpy(sdir, src); wcscpy(pat, L"*"); isPat = TRUE; }
    else SplitPattern(src, sdir, pat, &isPat);
    DENT *l;
    ULONG n;
    NTSTATUS st = ListDir(sdir, pat, &l, &n);
    if (!NT_SUCCESS(st)) { Out("%s\n", ErrText(st)); return; }
    BOOLEAN dstIsDir = DirExists(dst);
    ULONG matched = 0;
    for (ULONG i = 0; i < n; i++) {
        if (l[i].Attr & FILE_ATTRIBUTE_DIRECTORY) continue;
        matched++;
        WCHAR from[260], to[260];
        JoinW(from, sdir, l[i].Name);
        if (dstIsDir) JoinW(to, dst, l[i].Name); else wcscpy(to, dst);
        if (!_wcsicmp(from, to)) { Out("The file cannot be copied onto itself.\n"); continue; }
        if (FileExists(to) && !y) { Out("%s already exists. Add /Y to replace it.\n", Nm(to)); continue; }
        if (Move) {
            WCHAR fp[260], tp[260];
            ParentOf(fp, from);
            ParentOf(tp, to);
            if (!_wcsicmp(fp, tp) && !FileExists(to)) st = RenameIn(from, Leaf(to));
            else { st = CopyFile(from, to); if (NT_SUCCESS(st)) st = DeletePath(from); }
        } else st = CopyFile(from, to);
        if (NT_SUCCESS(st)) { files++; if (srcIsDir || HasWild(Leaf(src))) Out("%s\n", Nm(from)); }
        else Out("%s - %s\n", Nm(from), ErrText(st));
        if (!dstIsDir && files) break;               /* many files onto one name: just the first */
    }
    ExFreePool(l);
    if (!matched) Out("The system cannot find the file specified.\n");
    else Out("%9u file(s) %s.\n", files, Move ? "moved" : "copied");
    (void)dirs;
    ExplorerRefresh();
}

static VOID CmdCopy(ARGS *A) { CopyOrMove(A, FALSE); }
static VOID CmdMove(ARGS *A) { CopyOrMove(A, TRUE); }

/* file contents as text: UTF-16 and UTF-8 BOMs are understood, NULs shown as spaces */
static VOID PrintFile(PCWSTR Path, BOOLEAN Header)
{
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(Path, &data, &size);
    if (!NT_SUCCESS(st)) { Out("%s\n", ErrText(st)); return; }
    if (Header) Out("\n%s\n\n\n", Nm(Leaf(Path)));
    PUCHAR s = data;
    ULONG n = MIN(size, 512u * 1024);
    if (n >= 2 && s[0] == 0xFF && s[1] == 0xFE) {
        for (ULONG i = 2; i + 1 < n; i += 2) {
            WCHAR w[2] = { (WCHAR)(s[i] | (s[i + 1] << 8)), 0 };
            CHAR u[4];
            ULONG k = ShUtf16ToUtf8(u, sizeof(u), w, 1);
            OutN(u, k);
        }
    } else {
        ULONG i = (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) ? 3 : 0;
        OutN((PCSTR)s + i, n - i);
    }
    if (Cur.Len) Out("\n");
    if (size > n) Out("[... %u more bytes not shown]\n", size - n);
    ExFreePool(data);
}

static VOID CmdType(ARGS *A)
{
    if (A->Count < 2) { Out("The syntax of the command is incorrect.\n"); return; }
    for (int i = 1; i < A->Count; i++) {
        WCHAR full[260], dir[260], pat[128];
        BOOLEAN isPat;
        if (!Resolve(A->V[i], full)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); continue; }
        if (DirExists(full)) { Out("Access is denied.\n"); continue; }
        if (!HasWild(Leaf(full))) { PrintFile(full, A->Count > 2); continue; }
        SplitPattern(full, dir, pat, &isPat);
        DENT *l;
        ULONG n;
        if (!NT_SUCCESS(ListDir(dir, pat, &l, &n))) continue;
        for (ULONG k = 0; k < n; k++) {
            if (l[k].Attr & FILE_ATTRIBUTE_DIRECTORY) continue;
            WCHAR p[260];
            JoinW(p, dir, l[k].Name);
            PrintFile(p, TRUE);
        }
        ExFreePool(l);
    }
}

static VOID CmdFind(ARGS *A)
{
    BOOLEAN ic = Switch(A, "i"), cnt = Switch(A, "c"), num = Switch(A, "n"), inv = Switch(A, "v");
    if (A->Count < 3) { Out("FIND: Parameter format not correct\n"); return; }
    PCSTR needle = A->V[1];
    ULONG nl = (ULONG)strlen(needle);
    for (int f = 2; f < A->Count; f++) {
        WCHAR full[260];
        PVOID data;
        ULONG size;
        if (!Resolve(A->V[f], full) || !NT_SUCCESS(IoReadWholeFile(full, &data, &size))) {
            Out("File not found - %s\n", A->V[f]);
            continue;
        }
        CHAR up[260];
        strcpy(up, Nm(Leaf(full)));
        for (PCHAR p = up; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        if (!cnt) Out("\n---------- %s\n", up);
        PCHAR s = data;
        ULONG line = 0, hits = 0;
        for (ULONG i = 0; i < size;) {
            ULONG j = i;
            while (j < size && s[j] != '\n') j++;
            ULONG e = j;
            if (e > i && s[e - 1] == '\r') e--;
            line++;
            BOOLEAN found = FALSE;
            for (ULONG k = i; k + nl <= e && !found; k++) {
                ULONG m = 0;
                for (; m < nl; m++) {
                    CHAR a = s[k + m], b = needle[m];
                    if (ic) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
                    if (a != b) break;
                }
                if (m == nl) found = TRUE;
            }
            if (found != inv) {
                hits++;
                if (!cnt) {
                    if (num) Out("[%u]", line);
                    OutN(s + i, e - i);
                    Out("\n");
                }
            }
            i = j + 1;
        }
        if (cnt) Out("---------- %s: %u\n", up, hits);
        ExFreePool(data);
    }
}

static VOID TreeLevel(PCWSTR Dir, CHAR *Prefix, BOOLEAN Files, ULONG Depth)
{
    if (Depth > 16) return;
    DENT *l;
    ULONG n;
    if (!NT_SUCCESS(ListDir(Dir, NULL, &l, &n))) return;
    ULONG lastDir = 0, ndirs = 0;
    for (ULONG i = 0; i < n; i++) if (l[i].Attr & FILE_ATTRIBUTE_DIRECTORY) { lastDir = i; ndirs++; }
    if (Files)
        for (ULONG i = 0; i < n; i++)
            if (!(l[i].Attr & FILE_ATTRIBUTE_DIRECTORY))
                Out("%s%s   %s\n", Prefix, ndirs ? "\xE2\x94\x82" : " ", Nm(l[i].Name));
    if (Files && n > ndirs) Out("%s%s\n", Prefix, ndirs ? "\xE2\x94\x82" : "");
    for (ULONG i = 0; i < n; i++) {
        if (!(l[i].Attr & FILE_ATTRIBUTE_DIRECTORY)) continue;
        BOOLEAN last = i == lastDir;
        Out("%s%s%s\n", Prefix, last ? "\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80" : "\xE2\x94\x9C\xE2\x94\x80\xE2\x94\x80\xE2\x94\x80",
            Nm(l[i].Name));
        SIZE_T pl = strlen(Prefix);
        if (pl + 8 < 200) {
            strcat(Prefix, last ? "    " : "\xE2\x94\x82   ");
            WCHAR c[260];
            JoinW(c, Dir, l[i].Name);
            TreeLevel(c, Prefix, Files, Depth + 1);
            Prefix[pl] = 0;
        }
    }
    ExFreePool(l);
}

static VOID CmdTree(ARGS *A)
{
    BOOLEAN f = Switch(A, "f");
    Switch(A, "a");
    WCHAR full[260];
    if (!Resolve(A->Count > 1 ? A->V[1] : ".", full) || !DirExists(full)) { Out("Invalid path - %s\n", A->Count > 1 ? A->V[1] : "."); return; }
    Out("Folder PATH listing\n");
    PrintVolume(full[0]);
    Out("%s\n", Nm(full));
    CHAR prefix[220] = "";
    TreeLevel(full, prefix, f, 0);
}

static VOID CmdEcho(ARGS *A)
{
    if (A->Glue == '.') { Out("%s\n", A->Rest[0] == '.' ? A->Rest + 1 : A->Rest); return; }   /* "echo." */
    if (A->Count < 2) { Out("ECHO is on.\n"); return; }
    Out("%s\n", A->Rest);
}

static VOID CmdCls(ARGS *A) { UNREFERENCED_PARAMETER(A); if (!Cap) Cls(); }

static VOID CmdVer(ARGS *A)
{
    UNREFERENCED_PARAMETER(A);
    Out("\nApexSoft ApexOS 2003 [Version 5.1.%u]\n", (ULONG)APEX_BUILD_NUMBER);
}

/* THEME: lists the themes, or changes to one ("theme fluent dark", "theme 7") */
static VOID CmdTheme(ARGS *A)
{
    if (A->Count < 2) {
        Out("\n");
        for (ULONG i = 0; i < SH_THEME_COUNT; i++)
            if (ShThemeAllowed(i)) Out("  %2u  %s%s\n", i + 1, ShThemes[i].Name, i == ShSettings.Theme ? "   (current)" : "");
        Out("\nTHEME name or number changes the theme.\n");
        return;
    }
    CHAR want[96];
    _snprintf(want, sizeof(want), "%s", A->Rest);
    for (int n = (int)strlen(want); n > 0 && (want[n - 1] == ' ' || want[n - 1] == '\t'); n--) want[n - 1] = 0;
    PCSTR w0 = want;
    while (*w0 == ' ') w0++;
    memmove(want, w0, strlen(w0) + 1);
    ULONG pick = (ULONG)-1, num = 0;
    BOOLEAN digits = want[0] != 0;
    for (PCSTR q = want; *q; q++) { if (*q < '0' || *q > '9') digits = FALSE; else num = num * 10 + (ULONG)(*q - '0'); }
    if (digits && num >= 1 && num <= SH_THEME_COUNT) pick = num - 1;
    for (ULONG i = 0; i < SH_THEME_COUNT && pick == (ULONG)-1; i++) if (ShThemes[i].Name && !_stricmp(ShThemes[i].Name, want)) pick = i;
    if (pick == (ULONG)-1) { Out("There's no theme called \"%s\". Type THEME to see them.\n", want); return; }
    if (!ShThemeAllowed(pick)) { Out("%s isn't part of this edition of ApexOS 2003.\n", ShThemes[pick].Name); return; }
    if (ShThemes[pick].Custom) ShApplyThemeEx(pick); else ShApplyTheme(pick, TRUE);
    ShSaveSettings();
    Out("The theme is now %s.\n", ShThemes[pick].Name);
}

/* SCREENS: shows or sets the boot and login screens ("screens boot 4", "screens login 2"), like Personalize */
static VOID CmdScreens(ARGS *A)
{
    /* SCREENS SHUTDOWN [number] and SCREENS PREVIEW (Milestone 27): the shutdown screen is each account's */
    if (A->Count >= 2 && !_stricmp(A->V[1], "preview")) { ShPreviewExitScreen(ShEffectiveExitStyle(), FALSE); return; }
    if (A->Count >= 2 && !_stricmp(A->V[1], "shutdown")) {
        if (A->Count < 3) {
            Out("\nShutdown screen: %s\n\n", ShExitStyleNames[ShExitStyle]);
            for (ULONG i = 0; i <= EXIT_STYLES; i++) Out("  %u  %s\n", i + 1, ShExitStyleNames[i]);
            Out("\nSCREENS SHUTDOWN number changes it; SCREENS PREVIEW shows it.\n");
            return;
        }
        ULONG n = 0;
        for (PCSTR q = A->V[2]; *q >= '0' && *q <= '9'; q++) n = n * 10 + (ULONG)(*q - '0');
        if (n < 1 || n > EXIT_STYLES + 1) { Out("Type a number from 1 to %u.\n", EXIT_STYLES + 1); return; }
        ShExitStyle = n - 1;
        ShSaveSettings();
        Out("The shutdown screen is now %s.\n", ShExitStyleNames[ShExitStyle]);
        return;
    }
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) {
        Out("%s always starts with its own plain boot screen and asks you to log on with the Login Box.\n", ShEditionName());
        return;
    }
    if (A->Count < 3) {
        Out("\nBoot screen:   %s\nLogin screen:  %s%s%s\n\n", ShScreenStyleNames[ShBootScreenStyle()], ShScreenStyleNames[ShLoginScreenStyle()],
            ShLoginScreenChoice() == SCREEN_MATCH ? " (matching the theme)" : "",
            ShLogonBoxStyle() ? "  (not used: the Login Box is on)" : "");
        for (ULONG i = 0; i < SCREEN_STYLES; i++) Out("  %u  %s\n", i + 1, ShScreenStyleNames[i]);
        if (ShPlusHas(PLUS_THEMES)) {
            Out("  %u  Match the theme (login) / Classic Y2K (boot, Apex Plus)\n", SCREEN_STYLES + 1);
            Out("  %u  Classic 80s (boot, Apex Plus)\n", SCREEN_STYLES + 2);
        } else Out("  %u  Match the theme (login only)\n", SCREEN_STYLES + 1);
        Out("\nSCREENS BOOT number or SCREENS LOGIN number changes one.\nSCREENS BOOT PREVIEW [number] and SCREENS LOGIN PREVIEW [number] show one.\nSCREENS SHUTDOWN shows the shutdown screens.\n");
        return;
    }
    BOOLEAN boot = !_stricmp(A->V[1], "boot"), login = !_stricmp(A->V[1], "login");
    if (boot && !_stricmp(A->V[2], "preview")) {                 /* SCREENS BOOT PREVIEW [number] (Milestone 39) */
        ULONG k = 0;
        if (A->Count >= 4) for (PCSTR q = A->V[3]; *q >= '0' && *q <= '9'; q++) k = k * 10 + (ULONG)(*q - '0');
        ULONG most = ShPlusHas(PLUS_THEMES) ? BOOT_STYLES : SCREEN_STYLES;
        ShPreviewBootScreen(k >= 1 && k <= most ? k - 1 : ShBootScreenStyle());
        return;
    }
    if (login && !_stricmp(A->V[2], "preview")) {                /* SCREENS LOGIN PREVIEW [number] */
        ULONG k = 0;
        if (A->Count >= 4) for (PCSTR q = A->V[3]; *q >= '0' && *q <= '9'; q++) k = k * 10 + (ULONG)(*q - '0');
        ShPreviewLoginScreen(k >= 1 && k <= SCREEN_STYLES ? k - 1 : ShLoginScreenStyle());
        return;
    }
    ULONG n = 0;
    for (PCSTR q = A->V[2]; *q >= '0' && *q <= '9'; q++) n = n * 10 + (ULONG)(*q - '0');
    ULONG most = login ? SCREEN_STYLES + 1u : ShPlusHas(PLUS_THEMES) ? BOOT_STYLES : SCREEN_STYLES;
    if ((!boot && !login) || n < 1 || n > most) { Out("Type SCREENS BOOT or SCREENS LOGIN, then a number from 1 to %u.\n", most); return; }
    if (!ShIsAdmin()) { Out("Only an administrator can change the boot and login screens.\n"); return; }
    NTSTATUS st = boot ? ShSetBootScreenStyle(n - 1) : ShSetLoginScreenStyle(n - 1);
    if (boot && st == STATUS_NOT_FOUND) Out("Saved, but this computer isn't started from an installed ApexOS 2003 on disk 0.\n");
    else if (!NT_SUCCESS(st)) Out("That couldn't be saved (error %08X).\n", st);
    else Out("The %s screen is now %s.\n", boot ? "boot" : "login", login && n > SCREEN_STYLES ? "matching the theme" : ShScreenStyleNames[n - 1]);
}

/* SCALE [100|125|150|200] (Milestone 27): display scaling, as in Display settings */
static VOID CmdScale(ARGS *A)
{
    if (A->Count < 2) { Out("Display scaling is %u%%. SCALE 100 to 300 (in steps of 25) changes it.\n", Apxw.Scale); return; }
    ULONG n = 0;
    for (PCSTR q = A->V[1]; *q >= '0' && *q <= '9'; q++) n = n * 10 + (ULONG)(*q - '0');
    NTSTATUS st = ShSetDisplayScale(n);
    if (NT_SUCCESS(st)) { ShSaveSettings(); Out("Display scaling is now %u%%.\n", n); }
    else Out(st == STATUS_INVALID_PARAMETER ? "Type SCALE and a size from 100 to 300, in steps of 25.\n" : "That scale doesn't fit on this screen.\n");
}

static VOID CmdVol(ARGS *A)
{
    WCHAR d = CurDrive;
    if (A->Count > 1 && A->V[1][0] && A->V[1][1] == ':') d = Up(A->V[1][0]);
    PrintVolume(d);
}

static int DayOfWeek(int y, int m, int d)               /* 0 = Sunday */
{
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[(m - 1) % 12] + d) % 7;
}

static VOID CmdDate(ARGS *A)
{
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    static PCSTR const days[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    if (A->Count > 1 && _stricmp(A->V[1], "/t")) { Out("Changing the date isn't supported yet.\n"); return; }
    Out(A->Count > 1 ? "%s %02u/%02u/%04u\n" : "The current date is: %s %02u/%02u/%04u\n",
        days[DayOfWeek(tf.Year, tf.Month, tf.Day)], tf.Month, tf.Day, tf.Year);
}

static VOID CmdTime(ARGS *A)
{
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    if (A->Count > 1 && _stricmp(A->V[1], "/t")) { Out("Changing the time isn't supported yet.\n"); return; }
    ULONG cs = (ULONG)(KeQueryTickCount() / 10 % 100);
    if (A->Count > 1) Out("%02u:%02u\n", tf.Hour, tf.Minute);
    else Out("The current time is: %2u:%02u:%02u.%02u\n", tf.Hour, tf.Minute, tf.Second, cs);
}

static VOID CmdMem(ARGS *A)
{
    UNREFERENCED_PARAMETER(A);
    CHAR a[32], b[32], c[32];
    FormatNumber(a, (ULONGLONG)MmStatistics.TotalPages * 4);
    FormatNumber(b, (ULONGLONG)MmStatistics.FreePages * 4);
    FormatNumber(c, (ULONGLONG)(MmStatistics.TotalPages - MmStatistics.FreePages) * 4);
    Out("\n%10u MB installed memory\n", MmStatistics.InstalledMegabytes);
    Out("%13s K usable by ApexOS\n%13s K in use\n%13s K free\n", a, c, b);
    Out("%13u K kernel image, %u K boot modules\n", MmStatistics.KernelImagePages * 4, MmStatistics.BootModulePages * 4);
}

static VOID CmdTasklist(ARGS *A)
{
    UNREFERENCED_PARAMETER(A);
    PKTHREAD t[64];
    ULONG n = KeEnumerateThreads(t, 64);
    static PCSTR const states[] = { "Init", "Ready", "Running", "Standby", "Ended", "Waiting" };
    Out("\nThread Name               TID  Priority  State        CPU Time\n");
    Out("========================= ==== ========= ========= ===========\n");
    for (ULONG i = 0; i < n; i++) {
        ULONG ms = (ULONG)t[i]->CycleTicks;
        Out("%-25s %4u %9d %-9s %4u:%02u.%03u\n", t[i]->Name[0] ? t[i]->Name : "(unnamed)", t[i]->ThreadId, t[i]->Priority,
            t[i]->State < 6 ? states[t[i]->State] : "?", ms / 60000, ms / 1000 % 60, ms % 1000);
    }
    Out("\n%u kernel threads. ApexOS 2003 has no user-mode processes yet: every app runs in the Desktop thread.\n", n);
}

static VOID CmdSysteminfo(ARGS *A)
{
    UNREFERENCED_PARAMETER(A);
    ULONG secs = (ULONG)(KeQueryTickCount() / 1000);
    Out("\nHost Name:                 %s\n", ShComputerName);
    Out("OS Name:                   ApexOS\n");
    Out("OS Version:                %u.%u.%u\n", APEX_VERSION_MAJOR, APEX_VERSION_MINOR, NtBuildNumber);
    Out("Registered Owner:          %s\n", ShUserName[0] ? ShUserName : "(not installed yet)");
    Out("OS Build Type:             %s Free\n", KeProcessorInfo.ProcessorsOnline > 1 ? "Multiprocessor" : "Uniprocessor");
    Out("System Type:               %s\n", APEX_BITS == 64 ? "x64-based PC" : "x86-based PC");
    Out("Processor(s):              %u installed (%u working).\n", KeProcessorInfo.ProcessorCount, KeProcessorInfo.ProcessorsOnline);
    Out("Processor power:           %s\n", HalCpuPowerDescribe());
    Out("                           %s\n", KeProcessorInfo.BrandString);
    Out("Total Physical Memory:     %u MB\n", MmStatistics.InstalledMegabytes);
    Out("Available Physical Memory: %u MB\n", MmStatistics.FreePages / 256);
    Out("Display:                   %u x %u, %u-bit (%s)\n", Apxw.Video.Width, Apxw.Video.Height, Apxw.Video.BitsPerPixel,
        Apxw.Video.AdapterName);
    Out("System Up Time:            %u:%02u:%02u\n", secs / 3600, secs / 60 % 60, secs % 60);
    Out("Theme:                     %s\n", ShThemes[ShSettings.Theme].Name);
    Out("System Directory:          %s\n", KeHasBootOption("/BOOTMEDIA=HDD") ? "C:\\ApexOS" : "the ApexOS 2003 disc (\\APEX)");
}

static VOID CmdColor(ARGS *A)
{
    if (A->Count < 2) { Color = 0x07; return; }
    PCSTR c = A->V[1];
    int v = 0, k = 0;
    for (; c[k] && k < 2; k++) {
        CHAR ch = c[k];
        int d = (ch >= '0' && ch <= '9') ? ch - '0' : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
        if (d < 0) { Out("Sets the default console foreground and background colors. Type COLOR /? for help.\n"); return; }
        v = v * 16 + d;
    }
    if (k == 1) v &= 0x0F;
    if ((v >> 4) == (v & 15)) { Out("The foreground and background colors must be different.\n"); return; }
    Color = (UCHAR)v;
}

static VOID CmdTitle(ARGS *A)
{
    strncpy(ConTitle, A->Count > 1 ? A->Rest : "Command Prompt", sizeof(ConTitle) - 1);
    ShInvalidateWindow(&CmdWindow);
    ShInvalidateTaskbar();
}

static VOID CloseTab(int i);
static VOID CmdExit(ARGS *A) { UNREFERENCED_PARAMETER(A); CloseTab(TabCur); }   /* this tab; the last one closes the window */
static VOID CmdWhoami(ARGS *A)
{
    UNREFERENCED_PARAMETER(A);
    CHAR pc[64], user[64];
    strcpy(pc, ShComputerName);
    strcpy(user, ShUserName[0] ? ShUserName : "user");
    for (PCHAR p = pc; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    for (PCHAR p = user; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    Out("%s\\%s\n", pc, user);
    if (A->Count > 1 && !_stricmp(A->V[1], "/groups"))
        Out("%s\n", ShCurrentAccount < 0 ? "(no accounts: running from the disc)" :
                    ShElevated(&CmdWindow) ? "BUILTIN\\Administrators   (this window is elevated)" :
                    ShIsAdmin() ? "BUILTIN\\Administrators   (deny only: not elevated)" : "BUILTIN\\Users");
}
static VOID CmdHostname(ARGS *A) { UNREFERENCED_PARAMETER(A); Out("%s\n", ShComputerName); }
static VOID CmdBeep(ARGS *A) { UNREFERENCED_PARAMETER(A); ShDing(); }
static VOID CmdRem(ARGS *A) { UNREFERENCED_PARAMETER(A); }

static VOID OpenTextFile(PCSTR Arg)
{
    WCHAR full[260];
    if (!Resolve(Arg, full)) { Out("%s\n", ErrText(STATUS_OBJECT_NAME_INVALID)); return; }
    if (DirExists(full)) { Out("That's a folder. Use START or EXPLORER to open folders.\n"); return; }
    if (!FileExists(full)) {
        /* Notepad would offer to create it; the console just makes an empty file */
        NTSTATUS st = Denied(full) ? STATUS_ACCESS_DENIED : IoWriteWholeFile(full, "", 0);
        if (!NT_SUCCESS(st)) { Out("%s\n", ErrText(st)); return; }
        ExplorerRefresh();
    }
    NotepadOpenFile(full);
}

static VOID CmdNotepad(ARGS *A)
{
    if (A->Count > 1) OpenTextFile(A->V[1]);
    else ShOpenWindow(&NotepadWindow);
}

static BOOLEAN StartProgram(PCSTR Name)
{
    CHAR n[64];
    strncpy(n, Name, sizeof(n) - 1);
    n[sizeof(n) - 1] = 0;
    SIZE_T l = strlen(n);
    if (l > 4 && !_stricmp(n + l - 4, ".exe")) n[l - 4] = 0;
    if (!_stricmp(n, "cmd")) { Out("Command Prompt is already open. ApexOS 2003 runs one copy for now.\n"); return TRUE; }
    const SH_PROGRAM *p = ShFindProgram(n);
    if (!p) return FALSE;
    ShLaunchProgram(p);
    return TRUE;
}

static VOID CmdStart(ARGS *A)
{
    if (A->Count < 2) { Out("Command Prompt is already open. ApexOS 2003 runs one copy for now.\n"); return; }
    if (StartProgram(A->V[1])) return;
    WCHAR full[260];
    if (Resolve(A->V[1], full)) {
        if (DirExists(full)) { ExplorerOpenFolder(full); return; }
        if (FileExists(full)) {
            if (ShIsTextFileName(full)) NotepadOpenFile(full);
            else Out("There is no app for this kind of file yet. Try NOTEPAD %s\n", A->V[1]);
            return;
        }
    }
    Out("The system cannot find the file %s.\n", A->V[1]);
}

static VOID CmdExplorer(ARGS *A)
{
    WCHAR full[260];
    if (A->Count > 1 && Resolve(A->V[1], full) && DirExists(full)) ExplorerOpenFolder(full);
    else if (A->Count > 1) Out("The system cannot find the path specified.\n");
    else ExplorerOpenNew();
}

static VOID CmdShutdown(ARGS *A)
{
    BOOLEAN r = Switch(A, "r"), s = Switch(A, "s"), l = Switch(A, "l");
    if (l) { ShPowerCommand(SM_CMD_LOGOFF); return; }               /* like Windows' shutdown /l */
    if (!r && !s) { Out("Usage: SHUTDOWN /S (shut down), SHUTDOWN /R (restart) or SHUTDOWN /L (log off)\n"); return; }
    ShExitWindows(r);
}

static VOID CmdMines(ARGS *A) { UNREFERENCED_PARAMETER(A); ShOpenWindow(&MineWindow); }

/* ================================================================ background jobs (ping, ipconfig /renew)
   A job runs on its own thread so the desktop keeps going; its output is
   queued and printed by Tick, and the prompt comes back when it's done. */
static FAST_MUTEX JobLock;
static BOOLEAN JobLockReady;
static volatile BOOLEAN JobBusy, JobDone, JobCancel;
static CMD_SESSION *JobSession;            /* the tab it prints in */
#define JobHere() (JobBusy && S == JobSession)
static CHAR JobText[4096];
static ULONG JobLen;
static CHAR JobArg[IN_MAX + 1];

static VOID JobOut(PCSTR Fmt, ...)
{
    CHAR b[300];
    va_list ap;
    va_start(ap, Fmt);
    int n = _vsnprintf(b, sizeof(b), Fmt, ap);
    va_end(ap);
    if (n < 0) return;
    n = MIN(n, (int)sizeof(b) - 1);
    ExAcquireFastMutex(&JobLock);
    ULONG take = MIN((ULONG)n, (ULONG)sizeof(JobText) - JobLen);
    memcpy(JobText + JobLen, b, take);
    JobLen += take;
    ExReleaseFastMutex(&JobLock);
}

static BOOLEAN StartJob(PKSTART_ROUTINE Fn, ARGS *A, PCSTR Name)
{
    if (!JobLockReady) { ExInitializeFastMutex(&JobLock); JobLockReady = TRUE; }
    if (JobBusy) { Out("Another tab is still running %s. Wait for it to finish (or press Ctrl+C there).\n", Name); return FALSE; }
    JobSession = S;
    JobArg[0] = 0;
    for (ULONG i = 1; i < (ULONG)A->Count; i++) {
        if (strlen(JobArg) + strlen(A->V[i]) + 2 >= sizeof(JobArg)) break;
        if (i > 1) strcat(JobArg, " ");
        strcat(JobArg, A->V[i]);
    }
    JobDone = JobCancel = FALSE;
    JobLen = 0;
    JobBusy = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, Fn, NULL, 10, Name))) { JobBusy = FALSE; return FALSE; }
    return TRUE;
}

static VOID EndJob(VOID) { JobDone = TRUE; PsTerminateSystemThread(STATUS_SUCCESS); }

/* called from Tick */
static VOID JobPump(VOID)
{
    if (!JobBusy) return;
    CHAR b[sizeof(JobText)];
    ULONG n;
    ExAcquireFastMutex(&JobLock);
    n = JobLen;
    memcpy(b, JobText, n);
    JobLen = 0;
    BOOLEAN done = JobDone;
    ExReleaseFastMutex(&JobLock);
    CMD_SESSION *was = S;
    S = JobSession;                                      /* it prints in its own tab */
    if (n) OutN(b, n);
    if (done) { JobBusy = FALSE; Out("\n"); }
    S = was;
    if (n || done) Changed();
}

static PCSTR NetError(NTSTATUS st)
{
    switch (st) {
    case STATUS_IO_TIMEOUT: return "Request timed out.";
    case STATUS_NETWORK_UNREACHABLE: return "The network isn't connected.";
    case STATUS_BAD_NETWORK_NAME: return "That name wasn't found.";
    case STATUS_CONNECTION_REFUSED: return "The connection was refused.";
    default: return "The network request failed.";
    }
}

static VOID AddrText(ULONG a, PCHAR b) { if (a) NetFormatAddress(a, b); else strcpy(b, "(none)"); }

static VOID PrintIpConfig(BOOLEAN All)
{
    NET_CONFIG c;
    NetQueryConfig(&c);
    Out("\nApexOS 2003 IP Configuration\n\n");
    if (All) Out("   Host Name . . . . . . . . . . . . : %s\n\n", ShComputerName);
    if (c.Wireless) {
        if (c.Present) Out("Ethernet adapter Ethernet:\n\n   Media State . . . . . . . . . . . : %s\n\n", c.LinkUp ? "Not in use (Wi-Fi has the connection)" : "Media disconnected");
        Out("Wireless LAN adapter Wi-Fi:\n\n");
        c.LinkUp = TRUE;
        if (All) Out("   DHCP Enabled. . . . . . . . . . . : Yes\n");
        All = FALSE;
    } else if (!c.Present) { Out("No network adapter was found.\n"); return; }
    else Out("Ethernet adapter Ethernet:\n\n");
    if (!c.LinkUp) { Out("   Media State . . . . . . . . . . . : Media disconnected\n"); }
    if (All) {
        Out("   Description . . . . . . . . . . . : %s\n", c.AdapterName);
        Out("   Physical Address. . . . . . . . . : %02X-%02X-%02X-%02X-%02X-%02X\n", c.Mac[0], c.Mac[1], c.Mac[2], c.Mac[3], c.Mac[4], c.Mac[5]);
        Out("   DHCP Enabled. . . . . . . . . . . : Yes\n");
    }
    if (!c.LinkUp) return;
    if (!c.Configured) { Out("   (waiting for an address from DHCP)\n"); return; }
    CHAR a[16], m[16], g[16], d0[16], d1[16], dh[16];
    AddrText(c.Address, a); AddrText(c.Mask, m); AddrText(c.Gateway, g);
    AddrText(c.Dns[0], d0); AddrText(c.Dns[1], d1); AddrText(c.DhcpServer, dh);
    Out("   IPv4 Address. . . . . . . . . . . : %s\n", a);
    Out("   Subnet Mask . . . . . . . . . . . : %s\n", m);
    Out("   Default Gateway . . . . . . . . . : %s\n", g);
    if (All) {
        Out("   DHCP Server . . . . . . . . . . . : %s\n", dh);
        Out("   DNS Servers . . . . . . . . . . . : %s\n", d0);
        if (c.Dns[1]) Out("                                       %s\n", d1);
        Out("   Lease Time. . . . . . . . . . . . : %u seconds\n", c.LeaseSeconds);
        Out("   Packets sent / received . . . . . : %u / %u\n", c.TxPackets, c.RxPackets);
    }
}

static VOID RenewJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NTSTATUS st = NetRenew();
    if (!NT_SUCCESS(st)) JobOut("An error occurred while renewing the address: %s\n", NetError(st));
    else {
        NET_CONFIG c;
        NetQueryConfig(&c);
        CHAR a[16];
        NetFormatAddress(c.Address, a);
        JobOut("Renewed: IPv4 Address %s\n", a);
    }
    EndJob();
}

static VOID CmdIpconfig(ARGS *A)
{
    BOOLEAN all = FALSE, renew = FALSE;
    for (ULONG i = 1; i < (ULONG)A->Count; i++) {
        if (!_stricmp(A->V[i], "/all")) all = TRUE;
        else if (!_stricmp(A->V[i], "/renew")) renew = TRUE;
    }
    if (renew) { Out("Renewing the address...\n"); StartJob(RenewJob, A, "ipconfig"); return; }
    PrintIpConfig(all);
}

static VOID PingJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    CHAR host[200] = "";
    ULONG count = 4;
    BOOLEAN forever = FALSE;
    /* arguments: [-n count] [-t] host */
    PCHAR p = JobArg;
    while (*p) {
        while (*p == ' ') p++;
        PCHAR w = p;
        while (*p && *p != ' ') p++;
        CHAR word[200];
        ULONG l = MIN((ULONG)(p - w), 199u);
        memcpy(word, w, l);
        word[l] = 0;
        if (!l) break;
        if (!_stricmp(word, "-t") || !_stricmp(word, "/t")) forever = TRUE;
        else if (!_stricmp(word, "-n") || !_stricmp(word, "/n")) {
            while (*p == ' ') p++;
            count = 0;
            while (*p >= '0' && *p <= '9') count = count * 10 + (ULONG)(*p++ - '0');
            if (!count) count = 1;
        } else strcpy(host, word);
    }
    if (!host[0]) { JobOut("Usage: ping [-t] [-n count] host\n"); EndJob(); }
    ULONG ip;
    NTSTATUS st = NetResolve(host, &ip, 5000);
    if (!NT_SUCCESS(st)) {
        JobOut("Ping request could not find host %s. Please check the name and try again.\n", host);
        EndJob();
    }
    CHAR a[16];
    NetFormatAddress(ip, a);
    if (strcmp(a, host)) JobOut("\nPinging %s [%s] with 32 bytes of data:\n", host, a);
    else JobOut("\nPinging %s with 32 bytes of data:\n", a);
    ULONG sent = 0, got = 0, minT = 0xFFFFFFFF, maxT = 0, sum = 0;
    for (ULONG i = 0; (forever || i < count) && !JobCancel; i++) {
        ULONG rtt;
        UCHAR ttl;
        ULONGLONG start = KeQueryTickCount();
        sent++;
        st = NetPing(ip, (USHORT)(i + 1), 2000, &rtt, &ttl);
        if (NT_SUCCESS(st)) {
            got++;
            minT = MIN(minT, rtt); maxT = MAX(maxT, rtt); sum += rtt;
            if (rtt) JobOut("Reply from %s: bytes=32 time=%ums TTL=%u\n", a, rtt, ttl);
            else JobOut("Reply from %s: bytes=32 time<1ms TTL=%u\n", a, ttl);
        } else JobOut("%s\n", NetError(st));
        ULONGLONG spent = KeQueryTickCount() - start;
        if ((forever || i + 1 < count) && spent < 1000 && !JobCancel) KeSleepMs((ULONG)(1000 - spent));
    }
    JobOut("\nPing statistics for %s:\n    Packets: Sent = %u, Received = %u, Lost = %u (%u%% loss),\n", a, sent, got,
           sent - got, sent ? (sent - got) * 100 / sent : 0);
    if (got) JobOut("Approximate round trip times in milli-seconds:\n    Minimum = %ums, Maximum = %ums, Average = %ums\n",
                    minT, maxT, sum / got);
    EndJob();
}

/* SELFTEST (Milestone 27): the kernel's own tests, as a job so the window keeps drawing */
static VOID SelfTestLine(PCSTR Line) { JobOut("%s", Line); }
static VOID SelfTestJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    JobOut("Running ApexOS 2003's self-tests (about 15 seconds)...\n\n");
    ULONG failed = KeRunSelfTests(SelfTestLine);
    JobOut(failed ? "\n%u test(s) failed. The details are in the lines above and in the debug log.\n" : "\nAll the tests passed.\n", failed);
    EndJob();
}
static VOID CmdSelfTest(ARGS *A) { StartJob(SelfTestJob, A, "SelfTest"); }

/* CHKDSK [drive:] [/F] (Milestone 38): a FAT volume checked, and with /F repaired. C: is in use
   by ApexOS itself, so /F on it is done at the next start, before the desktop (apxinit.c). */
static WCHAR ChkDrive;
static BOOLEAN ChkFix;
static volatile ULONG ChkPermille;
static VOID ChkdskJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    IO_CHECK_RESULT r;
    memset(&r, 0, sizeof(r));
    r.Fix = ChkFix;
    r.Permille = &ChkPermille;
    JobOut("The type of the file system is FAT.\n");
    if (!ChkFix) JobOut("\nWARNING!  /F parameter not specified.\nRunning CHKDSK in read-only mode.\n");
    JobOut("\nCHKDSK is verifying files and folders...\n");
    NTSTATUS st = IoCheckVolume(ChkDrive, &r);
    if (st == STATUS_INVALID_DEVICE_REQUEST) { JobOut("CHKDSK is not available for %c: (it isn't a FAT volume).\n", ChkDrive); EndJob(); }
    if (!NT_SUCCESS(st)) { JobOut("CHKDSK couldn't check %c: (%08X).\n", ChkDrive, st); EndJob(); }
    JobOut("%u files and %u folders processed.\n\n", r.Files, r.Folders);
    ULONG problems = r.BadEntries + r.CrossLinked + r.BadSizes + r.LostChains + (r.FatsDiffer ? 1 : 0);
    if (r.BadEntries) JobOut("  %u directory entr%s pointed at clusters that aren't there.\n", r.BadEntries, r.BadEntries == 1 ? "y" : "ies");
    if (r.CrossLinked) JobOut("  %u file%s shared clusters with another (cross-linked).\n", r.CrossLinked, r.CrossLinked == 1 ? "" : "s");
    if (r.BadSizes) JobOut("  %u file size%s didn't match the data.\n", r.BadSizes, r.BadSizes == 1 ? "" : "s");
    if (r.LostChains) JobOut("  %u KB in %u lost chain%s.\n", r.LostKb, r.LostChains, r.LostChains == 1 ? "" : "s");
    if (r.FatsDiffer) JobOut("  The two copies of the FAT differ.\n");
    if (!problems) JobOut("ApexOS 2003 has scanned the file system and found no problems.\nNo further action is required.\n");
    else if (ChkFix) JobOut("\nApexOS 2003 has made corrections to the file system.\n");
    else JobOut("\nApexOS 2003 found problems with the file system.\nRun CHKDSK with the /F (fix) option to correct these.\n");
    JobOut("\n%12u KB total disk space.\n%12u KB available on disk.\n%12u bytes in each allocation unit.\n", r.TotalKb, r.FreeKb, r.ClusterBytes);
    EndJob();
}
static VOID CmdChkdsk(ARGS *A)
{
    ChkDrive = CurDrive;
    ChkFix = FALSE;
    for (int i = 1; i < A->Count; i++) {
        if (!_stricmp(A->V[i], "/f")) ChkFix = TRUE;
        else if (A->V[i][0] && A->V[i][1] == ':' && !A->V[i][2]) ChkDrive = Up(A->V[i][0]);
        else { Out("Invalid parameter - %s\n", A->V[i]); return; }
    }
    if (ChkFix && ChkDrive == 'C' && !KeHasBootOption("/BOOTMEDIA=CD")) {
        Out("The type of the file system is FAT.\nChkdsk cannot run because the volume is in use by another process.\n");
        static const char flag[] = "CHKDSK /F\r\n";
        Out(NT_SUCCESS(IoWriteWholeFile(IO_CHKDSK_FLAG, (PVOID)flag, sizeof(flag) - 1))
            ? "This volume will be checked the next time the system restarts.\n" : "The check couldn't be scheduled.\n");
        return;
    }
    StartJob(ChkdskJob, A, "Chkdsk");
}

static VOID CmdPing(ARGS *A)
{
    if (A->Count < 2) { Out("Usage: ping [-t] [-n count] host\n"); return; }
    StartJob(PingJob, A, "ping");
}

static VOID LookupJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NET_CONFIG c;
    NetQueryConfig(&c);
    CHAR d[16];
    AddrText(c.Dns[0], d);
    JobOut("Server:  %s\n\n", d);
    ULONG ip;
    NTSTATUS st = NetResolve(JobArg, &ip, 5000);
    if (NT_SUCCESS(st)) {
        CHAR a[16];
        NetFormatAddress(ip, a);
        JobOut("Name:    %s\nAddress: %s\n", JobArg, a);
    } else JobOut("*** Can't find %s: %s\n", JobArg, NetError(st));
    EndJob();
}

static VOID CmdNslookup(ARGS *A)
{
    if (A->Count < 2) { Out("Usage: nslookup name\n"); return; }
    StartJob(LookupJob, A, "nslookup");
}

static VOID CurlJob(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    BOOLEAN head = FALSE, verbose = FALSE;
    CHAR url[HTTP_URL_MAX] = "";
    for (PCHAR p = JobArg; *p;) {
        while (*p == ' ') p++;
        PCHAR w = p;
        while (*p && *p != ' ') p++;
        CHAR word[HTTP_URL_MAX];
        ULONG l = MIN((ULONG)(p - w), (ULONG)sizeof(word) - 1);
        memcpy(word, w, l);
        word[l] = 0;
        if (!l) break;
        if (!strcmp(word, "-I") || !strcmp(word, "--head")) head = TRUE;
        else if (!strcmp(word, "-i") || !strcmp(word, "-v")) verbose = TRUE;
        else strcpy(url, word);
    }
    static HTTP_RESPONSE r;
    NTSTATUS st = HttpRequest(url, head ? "HEAD" : NULL, NULL, NULL, 0, &r, &JobCancel);
    if (!NT_SUCCESS(st)) JobOut("curl: %s\n", r.Error[0] ? r.Error : "the request failed");
    else {
        if ((head || verbose) && r.Headers) {
            for (PCHAR h = r.Headers; *h; h++) if (*h != '\r') JobOut("%c", *h);
            JobOut("\n\n");
        }
        if (!head && r.Body) {
            ULONG shown = MIN(r.BodyLen, 6000u);
            for (ULONG i = 0; i < shown; i += 256) {
                CHAR b[257];
                ULONG n = MIN(256u, shown - i);
                memcpy(b, r.Body + i, n);
                b[n] = 0;
                for (ULONG k = 0; k < n; k++) if (b[k] == '\r' || (b[k] == 0)) b[k] = ' ';
                JobOut("%s", b);
            }
            if (r.BodyLen > shown) JobOut("\n... (%u bytes in all)\n", r.BodyLen);
        }
    }
    HttpFree(&r);
    EndJob();
}

static VOID CmdCurl(ARGS *A)
{
    if (A->Count < 2) { Out("Usage: curl [-I] [-i] url\n"); return; }
    StartJob(CurlJob, A, "WebCurl");
}

static const CMD Commands[] = {
    { "chkdsk", CmdChkdsk, "Checks a disk and displays a status report.", "CHKDSK [drive:] [/F]\n  /F fixes errors on the disk (on C:, at the next start)." },
    { "cd", CmdCd, "Displays the name of or changes the current directory.",
      "CD [/D] [drive:][path]\n  CD ..   goes up one folder.  CD \\ goes to the root.  /D also changes the current drive." },
    { "chdir", CmdCd, NULL, NULL },
    { "cls", CmdCls, "Clears the screen.", "CLS" },
    { "color", CmdColor, "Sets the console foreground and background colors.",
      "COLOR [attr]\n  attr is two hex digits: background then text.\n"
      "  0 Black  1 Blue  2 Green  3 Aqua  4 Red  5 Purple  6 Yellow  7 White\n"
      "  8 Gray   9 Light Blue  A Light Green  B Light Aqua  C Light Red\n"
      "  D Light Purple  E Light Yellow  F Bright White\n  Example: COLOR 0A.  COLOR alone restores the default." },
    { "copy", CmdCopy, "Copies one or more files to another location.",
      "COPY [/Y] source [destination]\n  source may use wildcards (*.txt).  /Y replaces existing files." },
    { "curl", CmdCurl, "Downloads a web page and shows it.", "CURL [-I] [-i] url\n  -I shows only the headers, -i the headers too." },
    { "date", CmdDate, "Displays the date.", "DATE [/T]" },
    { "del", CmdDel, "Deletes one or more files.",
      "DEL [/Q] names\n  names may use wildcards.  DEL * and DEL folder ask first unless /Q is given." },
    { "erase", CmdDel, NULL, NULL },
    { "dir", CmdDir, "Displays a list of files and subdirectories in a directory.",
      "DIR [drive:][path][filename] [/W] [/B]\n  /W wide list.  /B bare names only." },
    { "echo", CmdEcho, "Displays messages.", "ECHO [message]\n  ECHO. prints an empty line.  ECHO text > file.txt writes a file." },
    { "exit", CmdExit, "Closes this tab (the last one closes the Command Prompt).", "EXIT" },
    { "explorer", CmdExplorer, "Opens Computer, optionally at a folder.", "EXPLORER [path]" },
    { "find", CmdFind, "Searches for a text string in a file or files.",
      "FIND [/V] [/C] [/N] [/I] \"string\" file...\n  /V lines without it  /C count only  /N line numbers  /I ignore case" },
    { "help", CmdHelp, "Provides Help information for commands.", "HELP [command]" },
    { "ipconfig", CmdIpconfig, "Displays the network configuration.", "IPCONFIG [/ALL] [/RENEW]\n  /ALL shows everything; /RENEW asks DHCP for the address again." },
    { "nslookup", CmdNslookup, "Looks up a computer's address on the Internet (DNS).", "NSLOOKUP name" },
    { "ping", CmdPing, "Checks that another computer can be reached.", "PING [-t] [-n count] host\n  -t keeps going until Ctrl+C." },
    { "hostname", CmdHostname, "Prints the computer's name.", "HOSTNAME" },
    { "md", CmdMd, "Creates a directory.", "MD [drive:]path\n  Creates any missing folders along the way." },
    { "mkdir", CmdMd, NULL, NULL },
    { "mem", CmdMem, "Displays memory usage.", "MEM" },
    { "minesweeper", CmdMines, "Starts Minesweeper.", "MINESWEEPER" },
    { "more", CmdType, "Displays output one screen at a time (scroll back with the wheel).", "MORE file" },
    { "move", CmdMove, "Moves files and folders.", "MOVE [/Y] source destination" },
    { "notepad", CmdNotepad, "Opens Notepad, optionally with a file (created if missing).", "NOTEPAD [file]" },
    { "rd", CmdRd, "Removes a directory.", "RD [/S] [/Q] [drive:]path\n  /S removes everything inside too (asks first unless /Q)." },
    { "rmdir", CmdRd, NULL, NULL },
    { "rem", CmdRem, "Records comments in batch files.", "REM [comment]" },
    { "ren", CmdRen, "Renames a file or files.", "REN [drive:][path]name newname" },
    { "rename", CmdRen, NULL, NULL },
    { "shutdown", CmdShutdown, "Shuts down or restarts the computer, or logs off.", "SHUTDOWN /S | /R | /L" },
    { "start", CmdStart, "Starts a program, or opens a file or folder.",
      "START name\n  Programs: notepad, minesweeper, explorer, personalize, syscheck." },
    { "systeminfo", CmdSysteminfo, "Displays system configuration.", "SYSTEMINFO" },
    { "tasklist", CmdTasklist, "Displays the running kernel threads.", "TASKLIST" },
    { "time", CmdTime, "Displays the time.", "TIME [/T]" },
    { "title", CmdTitle, "Sets the window title.", "TITLE [string]" },
    { "tree", CmdTree, "Graphically displays the folder structure.", "TREE [drive:][path] [/F]\n  /F lists the files too." },
    { "type", CmdType, "Displays the contents of a text file.", "TYPE file..." },
    { "beep", CmdBeep, NULL, NULL },
    { "theme", CmdTheme, "Lists the themes, or changes the theme.", "THEME [name | number]" },
    { "selftest", CmdSelfTest, "Runs ApexOS 2003's self-tests.", "SELFTEST" },
    { "scale", CmdScale, "Shows or changes the display scaling.", "SCALE [100 | 125 | 150 | ... | 300]" },
    { "screens", CmdScreens, "Shows or changes the boot and login screens.", "SCREENS [BOOT | LOGIN number]" },
    { "ver", CmdVer, "Displays the ApexOS 2003 version.", "VER" },
    { "vol", CmdVol, "Displays a disk volume label and serial number.", "VOL [drive:]" },
    { "whoami", CmdWhoami, "Displays the current user.", "WHOAMI" },
    { NULL, NULL, NULL, NULL }
};

static const CMD *FindCommand(PCSTR Name)
{
    for (const CMD *c = Commands; c->Name; c++) if (!_stricmp(c->Name, Name)) return c;
    return NULL;
}

static VOID PrintUsage(const CMD *c)
{
    const CMD *main = c;
    if (!c->Summary)                                  /* an alias: use its main entry */
        for (const CMD *m = Commands; m->Name; m++) if (m->Fn == c->Fn && m->Summary) { main = m; break; }
    Out("%s\n\n%s\n", main->Summary, main->Usage ? main->Usage : "");
}

static VOID CmdHelp(ARGS *A)
{
    if (A->Count > 1) {
        const CMD *c = FindCommand(A->V[1]);
        if (c) PrintUsage(c);
        else Out("This command is not supported by the help utility.  Try \"%s /?\".\n", A->V[1]);
        return;
    }
    Out("For more information on a specific command, type HELP command-name\n");
    for (const CMD *c = Commands; c->Name; c++) {
        if (!c->Summary) continue;
        CHAR up[16];
        strncpy(up, c->Name, sizeof(up) - 1);
        up[sizeof(up) - 1] = 0;
        for (PCHAR p = up; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
        Out("%-12s %s\n", up, c->Summary);
    }
    Out("\nC: D:        Switches to another drive.\n");
    Out("cmd > file   Writes a command's output to a file (>> adds to the end).\n");
    Out("name.bat     Runs the commands in a batch file, one per line.\n");
}

/* ================================================================ batch files */
static BOOLEAN RunBatch(PCWSTR Path)
{
    if (BatchDepth >= 4) { Out("Batch files are nested too deeply.\n"); return TRUE; }
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) return FALSE;
    BatchDepth++;
    BOOLEAN echoWas = BatchEcho;
    BatchEcho = TRUE;
    PCHAR s = data;
    for (ULONG i = 0; i < size;) {
        ULONG j = i;
        while (j < size && s[j] != '\n') j++;
        CHAR line[IN_MAX + 1];
        ULONG n = MIN(j - i, (ULONG)IN_MAX);
        memcpy(line, s + i, n);
        line[n] = 0;
        if (n && line[n - 1] == '\r') line[n - 1] = 0;
        i = j + 1;
        PCHAR p = line;
        while (*p == ' ' || *p == '\t') p++;
        BOOLEAN quiet = *p == '@';
        if (quiet) p++;
        if (!*p || (p[0] == ':' && p[1] == ':')) continue;
        if (!_stricmp(p, "echo off")) { BatchEcho = FALSE; continue; }
        if (!_stricmp(p, "echo on")) { BatchEcho = TRUE; continue; }
        if ((p[0] | 32) == 'p' && (p[1] | 32) == 'a' && (p[2] | 32) == 'u' && (p[3] | 32) == 's' && (p[4] | 32) == 'e') { Out("(PAUSE is skipped: ApexOS 2003 batch files run straight through)\n"); continue; }
        if (BatchEcho && !quiet) Out("\n%s>%s\n", Nm(Cwd()), p);
        Execute(p);
        if (Ask) { Ask = ASK_NONE; Out("(the question was answered No, since batch files can't ask)\n"); }
    }
    ExFreePool(data);
    BatchEcho = echoWas;
    BatchDepth--;
    return TRUE;
}

/* ================================================================ the interpreter */
static VOID ExecuteOne(PCSTR Line)
{
    ARGS *a = ExAllocatePoolWithTag(NonPagedPool, sizeof(ARGS), 'grAC');
    if (!a) return;
    ParseArgs(Line, a);
    if (!a->Count) { ExFreePool(a); return; }
    PCSTR w = a->V[0];
    if (w[0] && w[1] == ':' && !w[2]) {                                   /* "D:" */
        WCHAR L = Up(w[0]);
        if (L < 'A' || L > 'Z' || !DriveExists(L)) Out("The system cannot find the drive specified.\n");
        else {
            CurDrive = L;
            if (!Cwd()[0] || !DirExists(Cwd())) { Cwd()[0] = L; Cwd()[1] = ':'; Cwd()[2] = '\\'; Cwd()[3] = 0; }
        }
        ExFreePool(a);
        return;
    }
    const CMD *c = FindCommand(w);
    if (c) {
        if (HelpAsked(a)) PrintUsage(c);
        else c->Fn(a);
        ExFreePool(a);
        return;
    }
    if (StartProgram(w)) { ExFreePool(a); return; }
    /* a batch file? (name, name.bat or name.cmd) */
    WCHAR full[260], tryp[260];
    if (Resolve(w, full)) {
        static const PCWSTR exts[] = { L"", L".bat", L".cmd" };
        for (int i = 0; i < 3; i++) {
            wcscpy(tryp, full);
            if (wcslen(tryp) + 4 < 260) wcscat(tryp, exts[i]);
            SIZE_T l = wcslen(tryp);
            BOOLEAN isBat = l > 4 && (!_wcsicmp(tryp + l - 4, L".bat") || !_wcsicmp(tryp + l - 4, L".cmd"));
            if (isBat && FileExists(tryp) && RunBatch(tryp)) { ExFreePool(a); return; }
        }
        if (FileExists(full) && ShIsTextFileName(full)) { NotepadOpenFile(full); ExFreePool(a); return; }
    }
    Out("'%s' is not recognized as an internal or external command,\noperable program or batch file.\n", w);
    ExFreePool(a);
}

/* handles "command > file" and ">>" around ExecuteOne */
static VOID Execute(PCSTR Line)
{
    CHAR cmd[IN_MAX + 1], target[260] = "";
    BOOLEAN append = FALSE, q = FALSE;
    ULONG n = 0;
    PCSTR p = Line;
    while (*p) {
        if (*p == '"') q = !q;
        if (*p == '>' && !q) {
            append = p[1] == '>';
            p += append ? 2 : 1;
            while (*p == ' ') p++;
            ULONG t = 0;
            BOOLEAN tq = FALSE;
            while (*p && (tq || *p != ' ') && t < 259) { if (*p == '"') tq = !tq; else target[t++] = *p; p++; }
            target[t] = 0;
            continue;
        }
        if (n < IN_MAX) cmd[n++] = *p;
        p++;
    }
    cmd[n] = 0;
    while (n && cmd[n - 1] == ' ') cmd[--n] = 0;
    if (!target[0]) { ExecuteOne(cmd); return; }

    WCHAR full[260];
    if (!Resolve(target, full) || DirExists(full)) { Out("The system cannot find the path specified.\n"); return; }
    if (Denied(full)) { Out("%s\n", ErrText(STATUS_ACCESS_DENIED)); return; }
    Cap = NULL; CapLen = CapMax = 0; CapOverflow = FALSE;
    CapPut(0); CapLen = 0;                         /* allocate, so Out() knows it's capturing */
    if (!Cap) { Out("Not enough memory.\n"); return; }
    ExecuteOne(cmd);
    PCHAR data = Cap;
    ULONG len = CapLen;
    Cap = NULL;
    NTSTATUS st;
    if (append) {
        PVOID old;
        ULONG olen;
        if (NT_SUCCESS(IoReadWholeFile(full, &old, &olen))) {
            PCHAR both = ExAllocatePoolWithTag(NonPagedPool, olen + len + 1, 'paCC');
            if (both) {
                memcpy(both, old, olen);
                memcpy(both + olen, data, len);
                st = IoWriteWholeFile(full, both, olen + len);
                ExFreePool(both);
            } else st = STATUS_INSUFFICIENT_RESOURCES;
            ExFreePool(old);
        } else st = IoWriteWholeFile(full, data, len);
    } else st = IoWriteWholeFile(full, data, len);
    ExFreePool(data);
    if (!NT_SUCCESS(st)) Out("%s\n", ErrText(st));
    if (CapOverflow) Out("The output was too long; only part of it was written.\n");
    ExplorerRefresh();
}

static VOID AnswerQuestion(PCSTR Ans)
{
    int ask = Ask;
    Ask = ASK_NONE;
    CHAR c = Ans[0];
    if (c != 'y' && c != 'Y') return;
    if (ask == ASK_DEL) DoDel(AskPath, AskPattern);
    else if (ask == ASK_RD) DoRd(AskPath, TRUE);
}

/* ================================================================ layout and painting */
#define TABBAR_H 0                  /* Apex99: no tabs, as Windows 2000's console had none */
static RECT TextRect(RECT c) { return (RECT){ c.left, c.top + TABBAR_H, c.right - SB, c.bottom }; }
static RECT ScrollRect(RECT c) { return (RECT){ c.right - SB, c.top + TABBAR_H, c.right, c.bottom }; }
static LONG ColsFor(RECT c) { RECT t = TextRect(c); return MAX(10, (t.right - t.left - 2 * PAD) * 16 / Adv16); }
static LONG VisRows(RECT c) { RECT t = TextRect(c); return MAX(1, (t.bottom - t.top - 2 * PAD) / LineH); }

/* the editable last line: "C:\>" + input, or a question + the answer */
static ULONG PromptText(PCHAR Out, ULONG Size)
{
    if (JobHere()) { Out[0] = 0; return 0; }
    if (Ask) { strncpy(Out, AskText, Size - 1); Out[Size - 1] = 0; return (ULONG)strlen(Out); }
    ShUtf16ToUtf8(Out, Size - 2, Cwd(), (ULONG)wcslen(Cwd()));
    strcat(Out, ">");
    return (ULONG)strlen(Out);
}

static ULONG RowsOf(ULONG Chars, LONG Cols) { return Chars ? (Chars + Cols - 1) / Cols : 1; }

static CLINE *LineAt(ULONG i) { return &Lines[(Head + i) % CON_LINES]; }

static VOID ScrollInfo(RECT c, PLONG Total, PLONG Vis)
{
    LONG cols = ColsFor(c), total = 0;
    for (ULONG i = 0; i < LineCount; i++) total += (LONG)RowsOf(LineAt(i)->Chars, cols);
    CHAR p[300];
    ULONG pl = PromptText(p, sizeof(p));
    total += (LONG)RowsOf(Cur.Chars + CharCount(p, pl) + CharCount(Input, InLen) + 1, cols);
    *Total = total;
    *Vis = VisRows(c);
}

static VOID DrawRow(PSURFACE s, RECT t, LONG Row, PCSTR Text, ULONG Len, ULONG Fg)
{
    CHAR b[LINE_BYTES * 2 + 8];
    ULONG n = MIN(Len, (ULONG)sizeof(b) - 1);
    memcpy(b, Text, n);
    b[n] = 0;
    FontDraw(s, Apxw.FontMono, t.left + PAD, t.top + PAD + Row * LineH + Ascent, b, Fg);
}


/* ------------------------------------------------------------ tabs (Milestone 36) */
enum { CM_EL_TAB = 200, CM_EL_TABX = 220, CM_EL_NEWTAB = 240 };
static VOID ResetSession(VOID);

static VOID ShowTab(int i)
{
    if (i < 0 || i >= TabCount) return;
    TabCur = i;
    S = Tabs[i];
    CmdWindow.Title = S->ConTitle_;
    ShInvalidateWindow(&CmdWindow);
    ShInvalidateTaskbar();
}

static BOOLEAN NewTab(VOID)
{
    if (TabCount >= MAX_TABS) { ShDing(); return FALSE; }
    CMD_SESSION *n = ExAllocatePoolZero(NonPagedPool, sizeof(CMD_SESSION), 'bTmC');
    if (!n) return FALSE;
    n->Lines_ = ExAllocatePoolZero(NonPagedPool, sizeof(CLINE) * CON_LINES, 'nilC');
    if (!n->Lines_) { ExFreePool(n); return FALSE; }
    Tabs[TabCount++] = n;
    ShowTab(TabCount - 1);
    Started = TRUE;
    ResetSession();
    return TRUE;
}

static VOID FreeSession(CMD_SESSION *x)
{
    if (x->Cap_) ExFreePool(x->Cap_);
    ExFreePool(x->Lines_);
    ExFreePool(x);
}

/* the last tab closes the window */
static VOID CloseTab(int i)
{
    if (i < 0 || i >= TabCount) return;
    if (JobBusy && Tabs[i] == JobSession) JobCancel = TRUE;
    if (TabCount == 1) { ShRequestClose(&CmdWindow); return; }
    CMD_SESSION *x = Tabs[i];
    if (JobSession == x) JobSession = NULL;
    memmove(&Tabs[i], &Tabs[i + 1], (TabCount - i - 1) * sizeof(Tabs[0]));
    TabCount--;
    S = NULL;
    FreeSession(x);
    ShowTab(MIN(i, TabCount - 1));
}

static LONG TabW(RECT c) { return TabCount ? MIN(200, (c.right - c.left - 52) / TabCount) : 200; }
static RECT TabRect(RECT c, int i) { LONG w = TabW(c); return MakeRect(c.left + 4 + i * w, c.top + 4, w - 2, TABBAR_H - 4); }
static RECT TabX(RECT c, int i) { RECT t = TabRect(c, i); return MakeRect(t.right - 24, t.top + 4, 20, 20); }
static RECT NewTabRect(RECT c) { RECT t = TabRect(c, TabCount); return MakeRect(t.left + 2, c.top + 6, 28, 24); }

static VOID DrawX(PSURFACE s, RECT r, ULONG col)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    for (int k = -4; k <= 4; k++) {
        GdiFillRect(s, MakeRect(cx + k, cy + k, 1, 1), col);
        GdiFillRect(s, MakeRect(cx + k, cy - k, 1, 1), col);
    }
}

static VOID PaintTabs(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!TABBAR_H) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(c); return; }
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, TABBAR_H), RGB(32, 32, 34));
    for (int i = 0; i < TabCount; i++) {
        RECT t = TabRect(c, i);
        BOOLEAN cur = i == TabCur, hot = w->Hot == CM_EL_TAB + i || w->Hot == CM_EL_TABX + i;
        ULONG bg = cur ? Palette[Tabs[i]->Color_ >> 4] : hot ? RGB(48, 48, 52) : RGB(32, 32, 34);
        GdiRoundRect(s, MakeRect(t.left, t.top, t.right - t.left, t.bottom - t.top + 6), 6, bg, bg);
        if (ShIcons.Cmd16) GdiDrawImage(s, ShIcons.Cmd16, t.left + 8, t.top + 6, 255);
        FontDrawFit(s, Apxw.FontUi, t.left + 30, t.top + 19, Tabs[i]->ConTitle_, cur ? RGB(255, 255, 255) : RGB(190, 190, 196), t.right - t.left - 58);
        if (cur || hot) {
            RECT x = TabX(c, i);
            if (w->Hot == CM_EL_TABX + i) GdiRoundRect(s, x, 3, RGB(70, 70, 76), RGB(70, 70, 76));
            DrawX(s, x, RGB(220, 220, 226));
        }
    }
    if (TabCount < MAX_TABS) {
        RECT n = NewTabRect(c);
        if (w->Hot == CM_EL_NEWTAB) GdiRoundRect(s, n, 4, RGB(56, 56, 62), RGB(56, 56, 62));
        LONG cx = (n.left + n.right) / 2, cy = (n.top + n.bottom) / 2;
        GdiFillRect(s, MakeRect(cx - 6, cy, 13, 1), RGB(220, 220, 226));
        GdiFillRect(s, MakeRect(cx, cy - 6, 1, 13), RGB(220, 220, 226));
    }
}

static int TabHit(RECT c, LONG x, LONG y)
{
    if (!TABBAR_H) return 0;
    if (y >= c.top + TABBAR_H) return 0;
    for (int i = 0; i < TabCount; i++) {
        RECT r = TabX(c, i);
        if (PtInRect(&r, x, y)) return CM_EL_TABX + i;
        r = TabRect(c, i);
        if (PtInRect(&r, x, y)) return CM_EL_TAB + i;
    }
    RECT n = NewTabRect(c);
    if (TabCount < MAX_TABS && PtInRect(&n, x, y)) return CM_EL_NEWTAB;
    return -1;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= CM_EL_TABX && id < CM_EL_TABX + MAX_TABS) CloseTab(id - CM_EL_TABX);
    else if (id >= CM_EL_TAB && id < CM_EL_TAB + MAX_TABS) ShowTab(id - CM_EL_TAB);
    else if (id == CM_EL_NEWTAB) NewTab();
    ShInvalidateWindow(w);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PaintTabs(w, s, c);
    RECT t = TextRect(c), clip = s->Clip, tc;
    ULONG fg = Palette[Color & 15], bg = Palette[Color >> 4];
    GdiFillRect(s, t, bg);
    LONG cols = ColsFor(c), vis = VisRows(c), total, dummy;
    ScrollInfo(c, &total, &dummy);
    LONG maxScroll = MAX(0, total - vis);
    ScrollRows = CLAMP(ScrollRows, 0, maxScroll);
    LONG first = MAX(0, total - vis - ScrollRows);           /* first visible row */
    if (IntersectRect(&tc, &clip, &t)) {
        GdiSetClip(s, &tc);
        LONG row = 0;
        for (ULONG i = 0; i < LineCount && row < first + vis; i++) {
            CLINE *l = LineAt(i);
            LONG rows = (LONG)RowsOf(l->Chars, cols);
            if (row + rows > first)
                for (LONG k = 0; k < rows; k++) {
                    LONG r = row + k - first;
                    if (r < 0 || r >= vis) continue;
                    ULONG a = ByteAt(l->T, l->Len, (ULONG)(k * cols)), b = ByteAt(l->T, l->Len, (ULONG)((k + 1) * cols));
                    DrawRow(s, t, r, l->T + a, b - a, fg);
                }
            row += rows;
        }
        /* the live line: pending output + prompt + input */
        CHAR live[LINE_BYTES + 600];
        ULONG ln = 0;
        memcpy(live, Cur.T, Cur.Len); ln = Cur.Len;
        ULONG pl = PromptText(live + ln, sizeof(live) - ln - IN_MAX - 2);
        ln += pl;
        ULONG caretChars = CharCount(live, ln) + CharCount(Input, InCaret);
        memcpy(live + ln, Input, InLen); ln += InLen;
        live[ln] = 0;
        ULONG chars = CharCount(live, ln);
        LONG rows = (LONG)RowsOf(chars + 1, cols);
        for (LONG k = 0; k < rows; k++) {
            LONG r = row + k - first;
            if (r < 0 || r >= vis) continue;
            ULONG a = ByteAt(live, ln, (ULONG)(k * cols)), b = ByteAt(live, ln, (ULONG)((k + 1) * cols));
            DrawRow(s, t, r, live + a, b - a, fg);
        }
        /* the cursor: a thick underline, like the console's */
        CaretAt = (RECT){ 0, 0, 0, 0 };
        if (ShIsActive(w) && !w->ModalChild) {
            LONG r = row + (LONG)(caretChars / (ULONG)cols) - first, col = (LONG)(caretChars % (ULONG)cols);
            if (r >= 0 && r < vis) {
                LONG x = t.left + PAD + ((col * Adv16 + 8) >> 4);
                LONG y = t.top + PAD + r * LineH;
                CaretAt = MakeRect(x, y + LineH - 4, (Adv16 + 8) >> 4, 3);
                if (CaretOn) GdiFillRect(s, CaretAt, fg);
            }
        }
        GdiSetClip(s, &clip);
    }
    /* scroll bar */
    Cl99ScrollBar(s, ScrollRect(c), TRUE, maxScroll - ScrollRows, vis, MAX(total, vis));   /* Apex99: Windows 2000's */
}

static VOID Changed(VOID)
{
    CaretOn = TRUE;
    LastBlink = ShTicks();
    ShInvalidate(ShClientRect(&CmdWindow));
}

/* ================================================================ input */
enum { CM_EL_TEXT = EL_FIRST, CM_EL_SCROLL };
enum { CMD_COPYALL = 1, CMD_PASTE, CMD_CLEAR };

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int t = TabHit(c, x, y);
    if (t) return t > 0 ? t : 0;
    RECT r = ScrollRect(c);
    if (PtInRect(&r, x, y)) return CM_EL_SCROLL;
    return CM_EL_TEXT;
}

static VOID InsertInput(PCSTR Text, ULONG N)
{
    for (ULONG i = 0; i < N; i++) {
        CHAR ch = Text[i];
        if (ch == '\r' || ch == '\n') break;
        if ((UCHAR)ch < 32) ch = ' ';
        if (InLen >= IN_MAX) break;
        memmove(Input + InCaret + 1, Input + InCaret, InLen - InCaret);
        Input[InCaret++] = ch;
        InLen++;
    }
    Input[InLen] = 0;
}

static VOID SetInput(PCSTR Text)
{
    strncpy(Input, Text, IN_MAX);
    Input[IN_MAX] = 0;
    InLen = InCaret = (ULONG)strlen(Input);
}

/* Tab: complete the last word as a file or folder name, cycling through matches */
static CHAR TabBase[IN_MAX + 1];         /* the input before completion started */
static ULONG TabIndex;
static BOOLEAN TabActive;

static VOID Complete(BOOLEAN Back)
{
    if (!TabActive) { strcpy(TabBase, Input); TabIndex = 0; TabActive = TRUE; }
    else TabIndex += Back ? -1 : 1;
    /* the word being completed starts after the last unquoted space */
    ULONG start = 0;
    BOOLEAN q = FALSE;
    for (ULONG i = 0; TabBase[i]; i++) { if (TabBase[i] == '"') q = !q; else if (TabBase[i] == ' ' && !q) start = i + 1; }
    CHAR word[260];
    ULONG wl = 0;
    for (ULONG i = start; TabBase[i] && wl < 259; i++) if (TabBase[i] != '"') word[wl++] = TabBase[i];
    word[wl] = 0;
    /* split into folder part and name prefix */
    CHAR dirPart[260];
    LONG cut = -1;
    for (ULONG i = 0; i < wl; i++) if (word[i] == '\\' || word[i] == '/' || (i == 1 && word[1] == ':')) cut = (LONG)i;
    memcpy(dirPart, word, (SIZE_T)(cut + 1));
    dirPart[cut + 1] = 0;
    WCHAR dir[260], prefix[260], pat[262];
    if (!Resolve(dirPart[0] ? dirPart : ".", dir)) return;
    U8to16(prefix, ARRAYSIZE(prefix), word + cut + 1);
    wcscpy(pat, prefix);
    wcscat(pat, L"*");
    DENT *l;
    ULONG n;
    if (!NT_SUCCESS(ListDir(dir, pat, &l, &n))) return;
    if (!n) { ExFreePool(l); ShDing(); TabActive = FALSE; return; }
    ULONG pick = TabIndex % n;
    CHAR name[260];
    ShUtf16ToUtf8(name, sizeof(name), l[pick].Name, (ULONG)wcslen(l[pick].Name));
    ExFreePool(l);
    CHAR result[IN_MAX + 1];
    BOOLEAN space = strchr(dirPart, ' ') || strchr(name, ' ');
    _snprintf(result, sizeof(result), "%.*s%s%s%s%s", (int)start, TabBase, space ? "\"" : "", dirPart, name, space ? "\"" : "");
    SetInput(result);
}

static VOID Submit(VOID)
{
    if (JobHere()) return;                                     /* a job is still printing */
    CHAR p[300];
    ULONG pl = PromptText(p, sizeof(p));
    OutN(p, pl);
    OutN(Input, InLen);
    Out("\n");
    CHAR line[IN_MAX + 1];
    strcpy(line, Input);
    InLen = InCaret = 0;
    Input[0] = 0;
    ScrollRows = 0;
    TabActive = FALSE;
    if (Ask) { AnswerQuestion(line); Out("\n"); Changed(); return; }
    PCHAR s = line;
    while (*s == ' ') s++;
    if (*s) {
        if (!HistCount || strcmp(History[(HistCount - 1) % HISTORY], s)) {
            strcpy(History[HistCount % HISTORY], s);
            HistCount++;
        }
        Execute(s);
        if (!Ask && !JobHere() && CmdWindow.Open) Out("\n");     /* cmd leaves a blank line before the prompt */
    }
    HistPos = HistCount;
    Changed();
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (k->Code != 0x0F) TabActive = FALSE;
    /* tabs: Ctrl+Shift+T new, Ctrl+Shift+W close, Ctrl+Tab / Ctrl+Shift+Tab next and previous, Ctrl+Alt+1..8 */
    if (k->Ctrl && k->Shift && k->Code == 0x14 && !k->E0) { return; }      /* (Apex99: one console to a window) */
    if (k->Ctrl && k->Shift && k->Code == 0x11 && !k->E0) { CloseTab(TabCur); return; }
    if (k->Ctrl && k->Code == 0x0F && !k->E0) { if (TabCount > 1) ShowTab((TabCur + (k->Shift ? TabCount - 1 : 1)) % TabCount); return; }
    if (k->Ctrl && k->Alt && k->Code >= 0x02 && k->Code <= 0x09 && !k->E0) { ShowTab(k->Code - 0x02); return; }
    if (k->Ctrl && !k->E0) {
        if (k->Code == 0x2E && JobHere()) { JobCancel = TRUE; Out("^C\n"); Changed(); return; }
        if (k->Code == 0x2E) {                                       /* Ctrl+C: abandon the line */
            CHAR p[300];
            ULONG pl = PromptText(p, sizeof(p));
            OutN(p, pl);
            OutN(Input, InLen);
            Out("^C\n");
            Ask = ASK_NONE;
            InLen = InCaret = 0;
            Input[0] = 0;
            ScrollRows = 0;
            Changed();
            return;
        }
        if (k->Code == 0x2F) {                                       /* Ctrl+V */
            ULONG n;
            PCSTR t = ShGetClipboardText(&n);
            if (t) InsertInput(t, n);
            Changed();
            return;
        }
        if (k->Code == 0x26) { Cls(); Changed(); return; }          /* Ctrl+L */
        return;
    }
    if (k->Alt) return;
    RECT c = ShClientRect(&CmdWindow);
    if (k->E0) {
        switch (k->Code) {
        case 0x4B: if (InCaret) InCaret--; break;
        case 0x4D: if (InCaret < InLen) InCaret++; break;
        case 0x47: InCaret = 0; break;
        case 0x4F: InCaret = InLen; break;
        case 0x53: if (InCaret < InLen) { memmove(Input + InCaret, Input + InCaret + 1, InLen - InCaret); InLen--; } break;
        case 0x48: {
            ULONG oldest = HistCount > HISTORY ? HistCount - HISTORY : 0;
            if (HistPos > oldest) { HistPos--; SetInput(History[HistPos % HISTORY]); }
            break;
        }
        case 0x50:
            if (HistPos + 1 < HistCount) { HistPos++; SetInput(History[HistPos % HISTORY]); }
            else { HistPos = HistCount; SetInput(""); }
            break;
        case 0x49: ScrollRows += VisRows(c) - 1; break;           /* Page Up / Page Down scroll back */
        case 0x51: ScrollRows -= VisRows(c) - 1; if (ScrollRows < 0) ScrollRows = 0; break;
        case 0x1C: Submit(); return;
        default: return;
        }
        Changed();
        return;
    }
    if (k->Code == 0x0F) { if (!Ask) Complete(k->Shift); Changed(); return; }
    if (k->Code == 0x01) { InLen = InCaret = 0; Input[0] = 0; Changed(); return; }      /* Esc clears the line */
    if (k->Ch == '\n') { Submit(); return; }
    if (k->Ch == '\b') {
        if (InCaret) { memmove(Input + InCaret - 1, Input + InCaret, InLen - InCaret + 1); InCaret--; InLen--; }
        Changed();
        return;
    }
    if (k->Ch >= 32 && k->Ch < 127) { CHAR ch = k->Ch; ScrollRows = 0; InsertInput(&ch, 1); Changed(); }
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    UNREFERENCED_PARAMETER(w);
    ScrollRows += Delta / 40;
    if (ScrollRows < 0) ScrollRows = 0;
    Changed();
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(x);
    if (id != CM_EL_SCROLL) return;
    RECT c = ShClientRect(w), sb = ScrollRect(c);
    LONG total, vis;
    ScrollInfo(c, &total, &vis);
    LONG maxScroll = MAX(0, total - vis);
    if (!maxScroll) return;
    LONG track = sb.bottom - sb.top - 4;
    LONG thumb = MAX(18, track * vis / total);
    LONG at = sb.top + 2 + (track - thumb) * (maxScroll - ScrollRows) / maxScroll;
    if (Phase == DRAG_BEGIN) {
        if (y < at) ScrollRows += vis - 1;
        else if (y >= at + thumb) ScrollRows -= vis - 1;
        else { ScrollDrag = 1; ScrollGrab = y - at; }
    } else if (Phase == DRAG_MOVE && ScrollDrag) {
        LONG pos = (y - ScrollGrab - sb.top - 2) * maxScroll / MAX(1, track - thumb);
        ScrollRows = maxScroll - pos;
    } else if (Phase == DRAG_END) ScrollDrag = 0;
    ScrollRows = CLAMP(ScrollRows, 0, maxScroll);
    Changed();
}

static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    UNREFERENCED_PARAMETER(id);
    ULONG n;
    BOOLEAN clip = ShGetClipboardText(&n) != NULL;
    SH_MENU_ITEM m[] = { { "Paste\tCtrl+V", CMD_PASTE, !clip }, { "Copy all output", CMD_COPYALL },
                         { NULL }, { "Clear screen\tCtrl+L", CMD_CLEAR } };
    ShShowPopupMenu(w, m, ARRAYSIZE(m), x, y);
}

static VOID MenuCommand(PSHWINDOW w, int Cmd)
{
    UNREFERENCED_PARAMETER(w);
    if (Cmd == CMD_PASTE) { ULONG n; PCSTR t = ShGetClipboardText(&n); if (t) InsertInput(t, n); }
    else if (Cmd == CMD_CLEAR) Cls();
    else if (Cmd == CMD_COPYALL) {
        ULONG total = 0;
        for (ULONG i = 0; i < LineCount; i++) total += LineAt(i)->Len + 2;
        PCHAR t = ExAllocatePoolWithTag(NonPagedPool, total + 1, 'ypCC');
        if (t) {
            ULONG k = 0;
            for (ULONG i = 0; i < LineCount; i++) { memcpy(t + k, LineAt(i)->T, LineAt(i)->Len); k += LineAt(i)->Len; t[k++] = '\r'; t[k++] = '\n'; }
            ShSetClipboardText(t, k);
            ExFreePool(t);
        }
    }
    Changed();
}

static VOID Tick(PSHWINDOW w)
{
    JobPump();
    ULONGLONG now = ShTicks();
    if (now - LastBlink < 530 || w->Minimized || !ShIsActive(w)) return;
    LastBlink = now;
    CaretOn = !CaretOn;
    /* the cursor's own few pixels, not the whole console (that was every half second) */
    RECT c = ShClientRect(w), x;
    if (!RectEmpty(&CaretAt) && IntersectRect(&x, &CaretAt, &c)) ShInvalidate(InflateRectR(CaretAt, 1));
    else ShInvalidate(c);
}

static VOID Banner(VOID)
{
    Out("ApexSoft ApexOS 2003 [Version 5.1.%u]\n", (ULONG)APEX_BUILD_NUMBER);
    Out("(C) Copyright 1983-2003 ApexSoft.\n\n");
}

static VOID ResetSession(VOID)
{
    Cls();
    memset(DriveCwd, 0, sizeof(DriveCwd));
    CurDrive = DriveExists('C') ? 'C' : DriveExists('D') ? 'D' : 'C';
    DriveCwd[CurDrive - 'A'][0] = CurDrive;
    wcscpy(DriveCwd[CurDrive - 'A'] + 1, L":\\");
    Color = 0x07;
    strcpy(ConTitle, "Command Prompt");
    InLen = InCaret = 0;
    Input[0] = 0;
    Ask = ASK_NONE;
    Banner();
    if (!DriveExists('C')) Out("Drive C: isn't set up yet, so the prompt starts on the CD. Open Computer to set it up.\n\n");
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!TabCount) NewTab();
}

/* closing the window ends every tab; the next start is a fresh prompt */
static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (JobBusy) JobCancel = TRUE;
    JobSession = NULL;
    while (TabCount > 1) { CMD_SESSION *x = Tabs[--TabCount]; FreeSession(x); }
    if (TabCount) { S = Tabs[0]; TabCur = 0; Started = FALSE; ResetSession(); }
    return TRUE;
}

VOID CmdInitialize(VOID)
{
    PAPXFONT f = Apxw.FontMono ? Apxw.FontMono : Apxw.FontUi;
    Adv16 = MAX(16, FontMeasure(f, "MMMMMMMMMMMMMMMM"));
    LineH = f->LineHeight > 0 ? f->LineHeight : 16;
    Ascent = f->Ascent > 0 ? f->Ascent : 12;
    SHWINDOW *w = &CmdWindow;
    w->Title = "Command Prompt";
    w->Icon = ShIcons.Cmd;
    w->Rect = MakeRect(110, 90, 700, 460);
    w->MinW = 360;
    w->MinH = 200;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Drag = Drag;
    w->Tick = Tick;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = MenuCommand;
    w->Click = Click;
    NewTab();                            /* the first tab, so commands can run before it's opened */
}
