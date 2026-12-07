/*
 * restore.c - System Restore (Milestone 27), like Windows' rstrui.exe
 *
 * A restore point is a copy of what makes ApexOS yours, not your documents:
 *   C:\ApexOS\*.ini        the computer's settings, accounts, installed programs, network, security
 *   C:\ApexOS\Themes       installed themes
 *   C:\Users\*\settings.ini  each account's settings
 * kept in C:\ApexOS\Restore\RPnnn with POINT.INI saying when and why.
 *
 * Points are made before a program or a theme is installed, once a week at sign-in, and when you
 * ask. Restoring removes the programs installed after the point, makes an "undo" point, and
 * restarts: the files go back at the start (before anything has read them), under the boot
 * screen, and a message after signing in says how it went.
 */
#include "shell.h"

#define RESTORE_DIR   L"C:\\ApexOS\\Restore"
#define PENDING_FILE  L"C:\\ApexOS\\Restore\\PENDING.TXT"
#define MAX_POINTS    10
#define WEEK_DAYS     7

SHWINDOW SystemRestoreWindow;

typedef struct {
    ULONG Number;
    CHAR Description[80];
    CHAR Type[16];             /* Install, Theme, Manual, Automatic, Undo */
    CHAR When[24];             /* 2026-11-12 19:41 */
    ULONG DayNumber;           /* days since 2000, for "a week old" */
    CHAR Programs[256];        /* the products installed then, '|' between them */
} RPOINT;

static RPOINT Points[MAX_POINTS + 4];
static ULONG PointCount;
static int Sel = -1;
static CHAR RestoredNote[160];

/* ------------------------------------------------------------ files */
static VOID MkDir(PCWSTR Path)
{
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
}

static NTSTATUS CopyFile(PCWSTR From, PCWSTR To)
{
    PVOID d;
    ULONG n;
    NTSTATUS st = IoReadWholeFile(From, &d, &n);
    if (!NT_SUCCESS(st)) return st;
    st = IoWriteWholeFile(To, d, n);
    ExFreePool(d);
    return st;
}

/* calls Fn for each entry of a folder: name and whether it's a folder */
typedef VOID (*ENUM_FN)(PVOID Ctx, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir);
static VOID EnumFolder(PCWSTR Folder, ENUM_FN Fn, PVOID Ctx)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Folder, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tsRS');
    ULONG got;
    BOOLEAN first = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, first, &got))) {
        first = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        WCHAR name[128];
        ULONG n = MIN(d->FileNameLength / 2, 127u);
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if (!wcscmp(name, L".") || !wcscmp(name, L"..")) continue;
        Fn(Ctx, Folder, name, (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0);
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static BOOLEAN EndsWithI(PCWSTR s, PCWSTR End)
{
    ULONG a = (ULONG)wcslen(s), b = (ULONG)wcslen(End);
    return a >= b && !_wcsicmp(s + a - b, End);
}

/* one point's own folder */
static VOID PointPath(PWCHAR Out, ULONG Number, PCWSTR Leaf)
{
    _snwprintf(Out, 260, L"%s\\RP%03u%s%s", RESTORE_DIR, Number, Leaf ? L"\\" : L"", Leaf ? Leaf : L"");
}

typedef struct { ULONG Number; BOOLEAN Save; ULONG Files; } COPY_CTX;

static VOID CopyIni(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    COPY_CTX *c = C;
    if (IsDir || !EndsWithI(Name, L".ini")) return;
    WCHAR a[260], b[260];
    ShJoinPath(a, 260, Folder, Name);
    WCHAR leaf[160];
    _snwprintf(leaf, 160, L"FILES\\%s", Name);
    PointPath(b, c->Number, leaf);
    if (NT_SUCCESS(CopyFile(a, b))) c->Files++;
}

static VOID CopyTheme(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    COPY_CTX *c = C;
    if (IsDir) return;
    WCHAR a[260], b[260], leaf[200];
    ShJoinPath(a, 260, Folder, Name);
    _snwprintf(leaf, 200, L"FILES\\Themes\\%s", Name);
    PointPath(b, c->Number, leaf);
    if (NT_SUCCESS(CopyFile(a, b))) c->Files++;
}

static VOID CopyUser(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    COPY_CTX *c = C;
    if (!IsDir) return;
    WCHAR a[260], b[260], leaf[200], dir[260];
    ShJoinPath(dir, 260, Folder, Name);
    ShJoinPath(a, 260, dir, L"settings.ini");
    _snwprintf(leaf, 200, L"FILES\\Users\\%s.ini", Name);
    PointPath(b, c->Number, leaf);
    if (NT_SUCCESS(CopyFile(a, b))) c->Files++;
}

/* ------------------------------------------------------------ the list */
static VOID ParsePoint(RPOINT *p, PCHAR t)
{
    for (PCHAR line = t; line && *line;) {
        PCHAR next = strchr(line, '\n');
        if (next) *next++ = 0;
        ULONG n = (ULONG)strlen(line);
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        PCHAR eq = strchr(line, '=');
        if (eq) {
            *eq = 0;
            PCSTR v = eq + 1;
            if (!_stricmp(line, "Description")) strncpy(p->Description, v, sizeof(p->Description) - 1);
            else if (!_stricmp(line, "Type")) strncpy(p->Type, v, sizeof(p->Type) - 1);
            else if (!_stricmp(line, "When")) strncpy(p->When, v, sizeof(p->When) - 1);
            else if (!_stricmp(line, "Day")) { p->DayNumber = 0; for (PCSTR d = v; *d >= '0' && *d <= '9'; d++) p->DayNumber = p->DayNumber * 10 + (ULONG)(*d - '0'); }
            else if (!_stricmp(line, "Programs")) strncpy(p->Programs, v, sizeof(p->Programs) - 1);
        }
        line = next;
    }
}

static VOID FoundPoint(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    UNREFERENCED_PARAMETER(C); UNREFERENCED_PARAMETER(Folder);
    if (!IsDir || (Name[0] != L'R' && Name[0] != L'r') || (Name[1] != L'P' && Name[1] != L'p') || PointCount >= ARRAYSIZE(Points)) return;
    ULONG num = 0;
    for (PCWSTR d = Name + 2; *d >= L'0' && *d <= L'9'; d++) num = num * 10 + (ULONG)(*d - L'0');
    WCHAR ini[260];
    PointPath(ini, num, L"POINT.INI");
    PCHAR t;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(ini, (PVOID *)&t, &n))) return;
    PCHAR z = ExAllocatePoolWithTag(NonPagedPool, n + 1, 'tsRS');
    if (z) {
        memcpy(z, t, n);
        z[n] = 0;
        RPOINT *p = &Points[PointCount++];
        memset(p, 0, sizeof(*p));
        p->Number = num;
        ParsePoint(p, z);
        ExFreePool(z);
    }
    ExFreePool(t);
}

static VOID LoadPoints(VOID)
{
    PointCount = 0;
    EnumFolder(RESTORE_DIR, FoundPoint, NULL);
    for (ULONG i = 1; i < PointCount; i++)              /* newest first */
        for (ULONG j = i; j > 0 && Points[j].Number > Points[j - 1].Number; j--) {
            RPOINT t = Points[j]; Points[j] = Points[j - 1]; Points[j - 1] = t;
        }
}

static ULONG DayNumber(const TIME_FIELDS *t)
{
    static const USHORT before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    ULONG y = t->Year >= 2000 ? t->Year - 2000u : 0;
    ULONG d = y * 365 + (y + 3) / 4 + before[(t->Month - 1) % 12] + t->Day;
    if (t->Month > 2 && t->Year % 4 == 0) d++;
    return d;
}

static VOID DeletePoint(ULONG Number)
{
    WCHAR p[260];
    PointPath(p, Number, NULL);
    ShDeleteTree(p);
}

/* ------------------------------------------------------------ making one */
NTSTATUS ShCreateRestorePoint(PCSTR Description, PCSTR Type)
{
    if (KeHasBootOption("/BOOTMEDIA=CD")) return STATUS_NOT_SUPPORTED;      /* nothing to keep on the live disc */
    MkDir(L"C:\\ApexOS");
    MkDir(RESTORE_DIR);
    LoadPoints();
    ULONG num = PointCount ? Points[0].Number + 1 : 1;
    WCHAR p[260];
    PointPath(p, num, NULL);
    MkDir(p);
    PointPath(p, num, L"FILES");
    MkDir(p);
    PointPath(p, num, L"FILES\\Themes");
    MkDir(p);
    PointPath(p, num, L"FILES\\Users");
    MkDir(p);
    COPY_CTX c = { num, TRUE, 0 };
    EnumFolder(L"C:\\ApexOS", CopyIni, &c);
    EnumFolder(L"C:\\ApexOS\\Themes", CopyTheme, &c);
    EnumFolder(L"C:\\Users", CopyUser, &c);

    TIME_FIELDS tf = { 0 };
    HalQueryRealTimeClock(&tf);
    CHAR progs[256] = "";
    ULONG pn = 0;
    for (ULONG i = 0; i < ShProductCount && pn + 2 < sizeof(progs); i++)
        pn += (ULONG)_snprintf(progs + pn, sizeof(progs) - pn, "%s%s", i ? "|" : "", ShProducts[i].Name);
    CHAR ini[600];
    ULONG n = (ULONG)_snprintf(ini, sizeof(ini),
        "; an ApexOS 2003 restore point (System Restore)\r\n[Point]\r\nDescription=%s\r\nType=%s\r\nWhen=%04u-%02u-%02u %02u:%02u\r\nDay=%u\r\nPrograms=%s\r\nFiles=%u\r\n",
        Description, Type, tf.Year, tf.Month, tf.Day, tf.Hour, tf.Minute, DayNumber(&tf), progs, c.Files);
    PointPath(p, num, L"POINT.INI");
    NTSTATUS st = IoWriteWholeFile(p, ini, n);
    DbgPrint("Restore: point %u \"%s\" (%s): %u files, %08x\n", num, Description, Type, c.Files, st);
    if (NT_SUCCESS(st)) {
        CHAR ev[160];
        _snprintf(ev, sizeof(ev), "Restore point %u was created: %s.", num, Description);
        KdLogEvent(KD_EVENT_INFO, "SystemRestore", ev);
    }
    /* keep the newest ten */
    LoadPoints();
    while (PointCount > MAX_POINTS) DeletePoint(Points[--PointCount].Number);
    if (SystemRestoreWindow.Open) ShInvalidateWindow(&SystemRestoreWindow);
    return st;
}

/* once a week, when someone signs in */
VOID ShRestoreWeeklyPoint(VOID)
{
    if (KeHasBootOption("/BOOTMEDIA=CD") || KeHasBootOption("/SAFEMODE")) return;
    LoadPoints();
    TIME_FIELDS tf = { 0 };
    if (!HalQueryRealTimeClock(&tf)) return;
    if (PointCount && DayNumber(&tf) < Points[0].DayNumber + WEEK_DAYS) return;
    ShCreateRestorePoint(PointCount ? "Automatic restore point" : "The first restore point", "Automatic");
}

/* ------------------------------------------------------------ restoring, at the start */
typedef struct { ULONG Number; } PUT_CTX;

static VOID PutIni(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    UNREFERENCED_PARAMETER(C);
    if (IsDir) return;
    WCHAR a[260], b[260];
    ShJoinPath(a, 260, Folder, Name);
    ShJoinPath(b, 260, L"C:\\ApexOS", Name);
    CopyFile(a, b);
}

static VOID PutTheme(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    UNREFERENCED_PARAMETER(C);
    if (IsDir) return;
    WCHAR a[260], b[260];
    ShJoinPath(a, 260, Folder, Name);
    ShJoinPath(b, 260, L"C:\\ApexOS\\Themes", Name);
    CopyFile(a, b);
}

static VOID DropNewTheme(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    PUT_CTX *c = C;
    if (IsDir) return;
    WCHAR kept[260], leaf[200], cur[260];
    _snwprintf(leaf, 200, L"FILES\\Themes\\%s", Name);
    PointPath(kept, c->Number, leaf);
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, kept, 0))) { ZwClose(h); return; }
    ShJoinPath(cur, 260, Folder, Name);
    ZwDeleteFile(cur);
}

static VOID PutUser(PVOID C, PCWSTR Folder, PCWSTR Name, BOOLEAN IsDir)
{
    UNREFERENCED_PARAMETER(C);
    if (IsDir || !EndsWithI(Name, L".ini")) return;
    WCHAR a[260], b[260], user[128];
    ShJoinPath(a, 260, Folder, Name);
    ULONG n = (ULONG)wcslen(Name) - 4;
    memcpy(user, Name, n * 2);
    user[n] = 0;
    _snwprintf(b, 260, L"C:\\Users\\%s\\settings.ini", user);
    CopyFile(a, b);
}

VOID ShRestoreAtStart(VOID (*Status)(PCSTR))
{
    PCHAR t;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(PENDING_FILE, (PVOID *)&t, &n))) return;
    ULONG num = 0;
    for (ULONG i = 0; i < n && t[i] >= '0' && t[i] <= '9'; i++) num = num * 10 + (ULONG)(t[i] - '0');
    ExFreePool(t);
    ZwDeleteFile(PENDING_FILE);
    if (Status) Status("Restoring your files and settings...");
    WCHAR p[260];
    PUT_CTX c = { num };
    PointPath(p, num, L"FILES\\Themes");
    EnumFolder(L"C:\\ApexOS\\Themes", DropNewTheme, &c);
    EnumFolder(p, PutTheme, &c);
    PointPath(p, num, L"FILES");
    EnumFolder(p, PutIni, &c);
    PointPath(p, num, L"FILES\\Users");
    EnumFolder(p, PutUser, &c);
    LoadPoints();
    PCSTR what = "an earlier restore point";
    for (ULONG i = 0; i < PointCount; i++) if (Points[i].Number == num) what = Points[i].Description;
    _snprintf(RestoredNote, sizeof(RestoredNote), "Your computer was restored to \"%s\".", what);
    CHAR ev[200];
    _snprintf(ev, sizeof(ev), "System Restore put back restore point %u: %s.", num, what);
    KdLogEvent(KD_EVENT_INFO, "SystemRestore", ev);
    DbgPrint("Restore: restored point %u at the start\n", num);
    KeSleepMs(800);
}

VOID ShRestoreNoticeAfterLogon(VOID)
{
    if (!RestoredNote[0]) return;
    static CHAR text[300];
    _snprintf(text, sizeof(text), "System Restore completed successfully.\n\n%s\n\nIf it wasn't what you wanted, open System Restore and choose the \"Undo\" point.", RestoredNote);
    RestoredNote[0] = 0;
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(NULL, "System Restore", text, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}

/* ------------------------------------------------------------ the window */
enum { SR_CREATE = EL_FIRST, SR_RESTORE, SR_DELETE, SR_ROW = 100 };
#define ROW_H 40

static RECT ListRect(RECT c) { return (RECT){ c.left + 16, c.top + 96, c.right - 16, c.bottom - 56 }; }
static RECT RowRect(RECT c, int i) { RECT l = ListRect(c); return MakeRect(l.left + 1, l.top + 25 + i * ROW_H, l.right - l.left - 2, ROW_H); }
static RECT BtnRect(RECT c, int i) { return MakeRect(c.right - 16 - (3 - i) * 146 + 8, c.bottom - 44, 138, 30); }

static BOOLEAN InList(PCSTR List, PCSTR Name)
{
    ULONG n = (ULONG)strlen(Name);
    for (PCSTR p = List; *p;) {
        PCSTR e = strchr(p, '|');
        ULONG len = e ? (ULONG)(e - p) : (ULONG)strlen(p);
        if (len == n && !_strnicmp(p, Name, n)) return TRUE;
        if (!e) break;
        p = e + 1;
    }
    return FALSE;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(252, 252, 253));
    FontDraw(s, Apxw.FontDisplay, c.left + 16, c.top + 34, "Restore system files and settings", ShColors.Heading);
    FontDrawFit(s, Apxw.FontUi, c.left + 16, c.top + 58, "System Restore can undo changes that made ApexOS 2003 misbehave: settings, accounts, themes and installed programs.",
                RGB(80, 86, 96), c.right - c.left - 32);
    FontDrawFit(s, Apxw.FontSmall, c.left + 16, c.top + 78, "Your documents, pictures and other files aren't changed.", RGB(110, 116, 126), c.right - c.left - 32);
    RECT l = ListRect(c);
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 2, RGB(200, 205, 212));
    GdiFillRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 23), RGB(242, 244, 247));
    FontDraw(s, Apxw.FontSmall, l.left + 12, l.top + 16, "Date and time", RGB(70, 76, 86));
    FontDraw(s, Apxw.FontSmall, l.left + 150, l.top + 16, "Description", RGB(70, 76, 86));
    FontDraw(s, Apxw.FontSmall, l.right - 90, l.top + 16, "Type", RGB(70, 76, 86));
    if (Sel >= (int)PointCount) Sel = -1;
    if (!PointCount)
        FontDraw(s, Apxw.FontUi, l.left + 16, l.top + 50, KeHasBootOption("/BOOTMEDIA=CD") ? "System Restore keeps its points on drive C: of an installed ApexOS 2003."
                                                                                        : "There are no restore points yet. Click Create to make one.", RGB(60, 64, 72));
    for (ULONG i = 0; i < PointCount; i++) {
        RECT r = RowRect(c, (int)i);
        if (r.bottom > l.bottom) break;
        RPOINT *p = &Points[i];
        ShDrawSelection(s, InflateRectR(r, -2), Sel == (int)i, w->Hot == SR_ROW + (int)i);
        FontDraw(s, Apxw.FontUi, r.left + 11, r.top + 25, p->When, RGB(30, 34, 42));
        FontDrawFit(s, Apxw.FontUi, r.left + 149, r.top + 25, p->Description, RGB(20, 24, 32), r.right - r.left - 260);
        FontDraw(s, Apxw.FontSmall, r.right - 89, r.top + 24, p->Type, RGB(100, 106, 116));
    }
    ShDrawFlatButton(s, BtnRect(c, 0), "Create...", w->Hot == SR_CREATE, w->Pressed == SR_CREATE, !KeHasBootOption("/BOOTMEDIA=CD"));
    ShDrawFlatButton(s, BtnRect(c, 1), "Delete", w->Hot == SR_DELETE, w->Pressed == SR_DELETE, Sel >= 0);
    ShDrawFlatButton(s, BtnRect(c, 2), "Restore...", w->Hot == SR_RESTORE, w->Pressed == SR_RESTORE, Sel >= 0);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 3; i++) { RECT b = BtnRect(c, i); if (PtInRect(&b, x, y)) return i == 0 ? SR_CREATE : i == 1 ? SR_DELETE : SR_RESTORE; }
    RECT l = ListRect(c);
    for (ULONG i = 0; i < PointCount; i++) { RECT r = RowRect(c, (int)i); if (r.bottom <= l.bottom && PtInRect(&r, x, y)) return SR_ROW + (int)i; }
    return 0;
}

static VOID Created(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    NTSTATUS st = ShCreateRestorePoint(Text[0] ? Text : "Restore point", "Manual");
    static PCSTR const ok[] = { "OK" };
    if (NT_SUCCESS(st)) ShMessageBox(&SystemRestoreWindow, "System Restore", "The restore point was created.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    else ShErrorBox(&SystemRestoreWindow, "System Restore", "The restore point couldn't be created.");
    Sel = -1;
    ShInvalidateWindow(&SystemRestoreWindow);
}

static ULONG RestoreNumber;
static VOID Restore(PVOID Ctx, BOOLEAN Allowed);

static VOID RestoreAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    if (!ShIsAdmin()) { ShElevate("System Restore", ShIcons.CPanel, Restore, NULL); return; }
    Restore(NULL, TRUE);
}

static VOID Restore(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Allowed) return;
    RPOINT target = { 0 };
    LoadPoints();
    for (ULONG i = 0; i < PointCount; i++) if (Points[i].Number == RestoreNumber) target = Points[i];
    if (!target.Number) return;
    CHAR undo[96];
    _snprintf(undo, sizeof(undo), "Undo: before restoring to %s", target.When);
    ShCreateRestorePoint(undo, "Undo");
    /* the programs installed since: away with them, as Windows does */
    for (ULONG i = ShProductCount; i-- > 0;)
        if (!InList(target.Programs, ShProducts[i].Name)) {
            CHAR name[48];
            strncpy(name, ShProducts[i].Name, sizeof(name) - 1);
            name[sizeof(name) - 1] = 0;
            DbgPrint("Restore: removing %s (installed after the point)\n", name);
            ShUninstallProduct(name);
        }
    CHAR t[16];
    ULONG n = (ULONG)_snprintf(t, sizeof(t), "%u\r\n", target.Number);
    if (!NT_SUCCESS(IoWriteWholeFile(PENDING_FILE, t, n))) {
        ShErrorBox(&SystemRestoreWindow, "System Restore", "System Restore couldn't get ready to restore. Nothing was changed.");
        return;
    }
    ShPowerCommand(SM_CMD_RESTART);
}

static VOID DeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0 || Sel < 0) return;
    DeletePoint(Points[Sel].Number);
    Sel = -1;
    LoadPoints();
    ShInvalidateWindow(&SystemRestoreWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= SR_ROW) { Sel = id - SR_ROW; ShInvalidateWindow(w); return; }
    if (id == SR_CREATE && !KeHasBootOption("/BOOTMEDIA=CD"))
        ShInputBox(w, "Create a restore point", "Type a description to help you find this restore point:", "", "Create", NULL, FALSE, Created, NULL);
    else if (id == SR_DELETE && Sel >= 0) {
        static PCSTR const yn[] = { "Delete", "Cancel" };
        static CHAR m[160];
        _snprintf(m, sizeof(m), "Delete the restore point \"%s\"?", Points[Sel].Description);
        ShMessageBox(w, "System Restore", m, MB_ICON_QUESTION, yn, 2, 1, 1, DeleteAnswer, NULL);
    } else if (id == SR_RESTORE && Sel >= 0) {
        RPOINT *p = &Points[Sel];
        RestoreNumber = p->Number;
        static CHAR m[600];
        ULONG n = (ULONG)_snprintf(m, sizeof(m), "Restore your computer to the state it was in before:\n\n%s  (%s)\n\n"
                                   "ApexOS 2003 restarts to finish. Your documents aren't affected.", p->Description, p->When);
        BOOLEAN any = FALSE;
        for (ULONG i = 0; i < ShProductCount; i++)
            if (!InList(p->Programs, ShProducts[i].Name)) {
                n += (ULONG)_snprintf(m + n, sizeof(m) - n, "%s%s", any ? ", " : "\n\nThese programs were installed later and will be removed: ", ShProducts[i].Name);
                any = TRUE;
            }
        static PCSTR const yn[] = { "Restore", "Cancel" };
        ShMessageBox(w, "System Restore", m, MB_ICON_WARNING, yn, 2, 1, 1, RestoreAnswer, NULL);
    }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Sel = -1;
    LoadPoints();
}

VOID SystemRestoreInitialize(VOID)
{
    SHWINDOW *w = &SystemRestoreWindow;
    w->Title = "System Restore";
    w->Icon = ShIcons.CPanel16;
    w->Rect = MakeRect(200, 110, 620 + 2 * FRAME, 440 + TITLE_H + FRAME);
    w->MinW = 520;
    w->MinH = 360;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Opened = Opened;
}
