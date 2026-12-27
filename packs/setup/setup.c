/*
 * setup.c - the Setup of each of ApexOS 2003's own packs (SETUP.EXE on the Messenger, Desktop Cleanup and
 * PowerToys floppies and the Multimedia, Pinball Tables and Board Games CDs). One program for them all: what it
 * installs is in SETUP.INF beside it -
 *
 *   [Setup]   Product=, Version=, Folder= (under C:\Program Files), Welcome=, Done=, Common= (files every
 *             install takes, comma-separated, paths relative to the disc)
 *   [Part]    Name=, Text=, Files= (SUB\\* is everything in a folder), and one or more Program=Name|run name|FILE.EXE|ICON.AIM|description|.ext|flags
 *             (one part for each thing the pack has; Setup lists them with check boxes)
 *
 * It looks like the Setups of 2003: a wizard with a picture down its left side, Back, Next and
 * Cancel. It copies the chosen parts' files, adds them to Programs and Features (which removes them
 * again) and to the Start menu, and asks about icons on the desktop.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

#define MAX_PARTS 8
#define MAX_PROGS 16
#define MAX_FILES 600
typedef struct { CHAR Name[48], Text[160], Files[1000]; int Progs[6], NProgs; BOOLEAN Want, Have; } PART;
typedef struct { CHAR Line[300]; PCHAR F[7]; } PROG;
static PART Parts[MAX_PARTS];
static PROG Progs[MAX_PROGS];
static int NParts, NProgs;
static CHAR Product[64] = "ApexOS 2003 Pack", Version[16] = "1.0", Welcome[700], Done[500], Common[400];
static WCHAR Disc[260], Target[260];
static SHWINDOW Win;
static PAPXIMAGE BigIcon, SmallIcon;
enum { PG_WELCOME, PG_PARTS, PG_COPY, PG_DONE, PG_FAILED };
static int Page;
static CHAR FailText[300], Current[160];
typedef struct { WCHAR From[260], To[260]; } JOB;
static JOB Jobs[MAX_FILES];
static ULONG NJobs, JobDone, TotalKB;
enum { EL_BACK = EL_FIRST, EL_NEXT, EL_CANCEL, EL_PART = 30 };

/* ------------------------------------------------------------ SETUP.INF */
static VOID Trim(PCHAR s) { ULONG n = (ULONG)strlen(s); while (n && (s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0; }
static VOID Unescape(PCHAR s) { PCHAR o = s; for (PCHAR p = s; *p; p++) { if (p[0] == '\\' && p[1] == 'n') { *o++ = '\n'; p++; } else *o++ = *p; } *o = 0; }
static BOOLEAN ReadInf(VOID)
{
    WCHAR p[260];
    ShJoinPath(p, ARRAYSIZE(p), Disc, L"SETUP.INF");
    PCHAR t = PkReadText(p, NULL);
    if (!t) return FALSE;
    PART *cur = NULL;
    BOOLEAN inSetup = FALSE;
    CHAR folder[160] = "";
    for (PCHAR l = t; *l; ) {
        PCHAR e = l;
        while (*e && *e != '\n') e++;
        BOOLEAN end = !*e;
        *e = 0;
        Trim(l);
        if (l[0] == '[') { inSetup = !_stricmp(l, "[Setup]"); cur = !_stricmp(l, "[Part]") && NParts < MAX_PARTS ? &Parts[NParts++] : NULL; }
        else if (l[0] && l[0] != ';') {
            PCHAR v = strchr(l, '=');
            if (v) {
                *v++ = 0;
                if (inSetup) {
                    if (!_stricmp(l, "Product")) strncpy(Product, v, sizeof(Product) - 1);
                    else if (!_stricmp(l, "Version")) strncpy(Version, v, sizeof(Version) - 1);
                    else if (!_stricmp(l, "Folder")) strncpy(folder, v, sizeof(folder) - 1);
                    else if (!_stricmp(l, "Welcome")) { strncpy(Welcome, v, sizeof(Welcome) - 1); Unescape(Welcome); }
                    else if (!_stricmp(l, "Done")) { strncpy(Done, v, sizeof(Done) - 1); Unescape(Done); }
                    else if (!_stricmp(l, "Common")) strncpy(Common, v, sizeof(Common) - 1);
                } else if (cur) {
                    if (!_stricmp(l, "Name")) strncpy(cur->Name, v, sizeof(cur->Name) - 1);
                    else if (!_stricmp(l, "Text")) strncpy(cur->Text, v, sizeof(cur->Text) - 1);
                    else if (!_stricmp(l, "Files")) strncpy(cur->Files, v, sizeof(cur->Files) - 1);
                    else if (!_stricmp(l, "Program") && NProgs < MAX_PROGS && cur->NProgs < 6) {
                        PROG *g = &Progs[NProgs];
                        strncpy(g->Line, v, sizeof(g->Line) - 1);
                        PCHAR q = g->Line;
                        for (int i = 0; i < 7; i++) { g->F[i] = q; if (q) { q = strchr(q, '|'); if (q) *q++ = 0; } }
                        for (int i = 0; i < 7; i++) if (g->F[i] && !g->F[i][0] && i >= 3) g->F[i] = NULL;
                        cur->Progs[cur->NProgs++] = NProgs++;
                    }
                }
            }
        }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
    WCHAR f[160];
    PkA2W(f, ARRAYSIZE(f), folder[0] ? folder : Product);
    if (f[1] == L':') wcscpy(Target, f); else _snwprintf(Target, ARRAYSIZE(Target), L"C:\\Program Files\\%s", f);
    return NParts > 0;
}
static VOID Scan(VOID)
{
    BOOLEAN installed = ShProductInstalled(Product);
    for (int i = 0; i < NParts; i++) {
        PART *p = &Parts[i];
        p->Have = FALSE;
        if (installed && p->NProgs) {
            WCHAR f[64], path[260];
            PkA2W(f, ARRAYSIZE(f), Progs[p->Progs[0]].F[2]);
            ShJoinPath(path, ARRAYSIZE(path), Target, f);
            p->Have = PkExists(path);
        }
        p->Want = TRUE;
    }
}
static BOOLEAN AnyWanted(VOID) { for (int i = 0; i < NParts; i++) if (Parts[i].Want) return TRUE; return FALSE; }

/* ------------------------------------------------------------ drawing */
#define BANNER_W 150
static RECT NextR(RECT c) { return MakeRect(c.right - 96, c.bottom - 36, 84, 24); }
static RECT BackR(RECT c) { return MakeRect(c.right - 184, c.bottom - 36, 84, 24); }
static RECT CancelR(RECT c) { return MakeRect(c.right - 290, c.bottom - 36, 84, 24); }
static RECT PartR(RECT c, int i) { return MakeRect(c.left + BANNER_W + 20, c.top + 62 + i * 40, c.right - c.left - BANNER_W - 36, 38); }

static VOID Banner(PSURFACE s, RECT b)
{
    GdiGradientRect(s, b, RGB(84, 134, 226), RGB(16, 52, 160));
    for (int i = 0; i < 6; i++) GdiFillRect(s, MakeRect(b.left, b.top + 40 + i * 46, b.right - b.left, 1), RGB(30, 100, 170));
    GdiFillRect(s, MakeRect(b.right - 18, b.top, 1, b.bottom - b.top), RGB(80, 150, 210));
    if (BigIcon) GdiDrawImageScaled(s, BigIcon, MakeRect(b.left + (b.right - b.left - 96) / 2 - 8, b.top + 70, 96, 96), 255);
    PkWrap(s, Apxw.FontUiBold, b.left + 12, b.bottom - 74, b.right - b.left - 34, Product, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontSmall, b.left + 12, b.bottom - 16, "ApexSoft", RGB(150, 190, 230));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    RECT b = MakeRect(c.left + 10, c.top + 10, BANNER_W - 10, c.bottom - c.top - 66);
    Banner(s, b);
    Cl99Sunken(s, InflateRectR(b, 1), 0);
    LONG x = c.left + BANNER_W + 20, wdt = c.right - x - 16, y = c.top + 16;
    CHAR t[200];
    switch (Page) {
    case PG_WELCOME:
        _snprintf(t, sizeof(t), "Welcome to %s Setup", Product);
        y = PkWrap(s, Apxw.FontUiBold, x, y, wdt, t, PK_BLACK) + 10;
        y = PkWrap(s, Apxw.FontUi, x, y, wdt, Welcome, PK_BLACK) + 10;
        PkWrap(s, Apxw.FontUi, x, y, wdt, "Close any programs you have open before you go on. Click Next to continue, or Cancel to leave Setup.", PK_BLACK);
        break;
    case PG_PARTS: {
        PkWrap(s, Apxw.FontUiBold, x, y, wdt, "Choose the parts you want to install:", PK_BLACK);
        for (int i = 0; i < NParts; i++) {
            RECT r = PartR(c, i);
            Cl99Check(s, r.left, r.top + 2, Parts[i].Want, TRUE);
            _snprintf(t, sizeof(t), "%s%s", Parts[i].Name, Parts[i].Have ? "  (installed: Setup puts it in again)" : "");
            FontDraw(s, Apxw.FontUiBold, r.left + 20, r.top + 13, t, PK_BLACK);
            FontDrawFit(s, Apxw.FontSmall, r.left + 20, r.top + 29, Parts[i].Text, RGB(60, 60, 60), r.right - r.left - 22);
        }
        CHAR f[200];
        PkW2A(f, sizeof(f), Target);
        _snprintf(t, sizeof(t), "Setup installs them in %s", f);
        Cl99Group(s, MakeRect(x, c.bottom - 118, wdt, 56), "Destination folder");
        PkWrap(s, Apxw.FontUi, x + 10, c.bottom - 100, wdt - 20, t, PK_BLACK);
        break; }
    case PG_COPY:
        _snprintf(t, sizeof(t), "Setup is installing %s.", Product);
        y = PkWrap(s, Apxw.FontUiBold, x, y, wdt, t, PK_BLACK) + 30;
        FontDrawFit(s, Apxw.FontUi, x, y + 13, Current, PK_BLACK, wdt);
        PkProgress(s, MakeRect(x, y + 24, wdt, 20), JobDone, MAX(NJobs, 1u));
        break;
    case PG_DONE:
        y = PkWrap(s, Apxw.FontUiBold, x, y, wdt, "Setup is complete", PK_BLACK) + 10;
        _snprintf(t, sizeof(t), "%s is installed. ", Product);
        y = PkWrap(s, Apxw.FontUi, x, y, wdt, t, PK_BLACK) + 4;
        y = PkWrap(s, Apxw.FontUi, x, y, wdt, Done, PK_BLACK) + 10;
        PkWrap(s, Apxw.FontUi, x, y, wdt, "To remove it, open Control Panel and use Add/Remove Programs. Click Finish to close Setup.", PK_BLACK);
        break;
    case PG_FAILED:
        y = PkWrap(s, Apxw.FontUiBold, x, y, wdt, "Setup couldn't finish", RGB(160, 0, 0)) + 10;
        PkWrap(s, Apxw.FontUi, x, y, wdt, FailText, PK_BLACK);
        break;
    }
    GdiFillRect(s, MakeRect(c.left + 10, c.bottom - 48, c.right - c.left - 20, 1), PK_SHADOW);
    GdiFillRect(s, MakeRect(c.left + 10, c.bottom - 47, c.right - c.left - 20, 1), PK_WHITE);
    if (Page == PG_WELCOME || Page == PG_PARTS) {
        PkButton(w, s, CancelR(c), EL_CANCEL, "Cancel", FALSE, TRUE);
        PkButton(w, s, BackR(c), EL_BACK, "< Back", FALSE, Page == PG_PARTS);
        PkButton(w, s, NextR(c), EL_NEXT, Page == PG_PARTS ? "Install" : "Next >", TRUE, Page == PG_WELCOME || AnyWanted());
    } else if (Page == PG_COPY) PkButton(w, s, NextR(c), 0, "Cancel", FALSE, FALSE);
    else PkButton(w, s, NextR(c), EL_NEXT, Page == PG_DONE ? "Finish" : "Close", TRUE, TRUE);
}

/* ------------------------------------------------------------ installing */
static VOID Fail(PCSTR What, NTSTATUS St)
{
    CHAR why[96];
    ShStatusText(St, why, sizeof(why));
    _snprintf(FailText, sizeof(FailText), "%s\n\n%s", What, why);
    Page = PG_FAILED;
    ShInvalidateWindow(&Win);
}
static VOID AddJob(PCWSTR Rel)
{
    WCHAR to[260];
    ShJoinPath(to, 260, Target, Rel);
    for (ULONG i = 0; i < NJobs; i++) if (!_wcsicmp(Jobs[i].To, to)) return;        /* a file two parts share: copied once */
    if (NJobs >= MAX_FILES) return;
    ShJoinPath(Jobs[NJobs].From, 260, Disc, Rel);
    wcscpy(Jobs[NJobs].To, to);
    NJobs++;
}
typedef struct { WCHAR Rel[200]; } DIRCTX;
static BOOLEAN DirCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(Path);
    DIRCTX *c = Ctx;
    if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) return TRUE;
    WCHAR rel[260];
    _snwprintf(rel, ARRAYSIZE(rel), L"%s\\%s", c->Rel, Leaf);
    AddJob(rel);
    return TRUE;
}
static VOID AddFiles(PCSTR List)
{
    CHAR one[120];
    PCSTR p = List;
    while (*p && NJobs < MAX_FILES) {
        ULONG n = 0;
        while (*p == ' ' || *p == ',') p++;
        while (*p && *p != ',' && n < sizeof(one) - 1) one[n++] = *p++;
        while (n && one[n - 1] == ' ') n--;
        one[n] = 0;
        if (!n) continue;
        WCHAR rel[120];
        PkA2W(rel, ARRAYSIZE(rel), one);
        SIZE_T l = wcslen(rel);
        if (l >= 2 && rel[l - 1] == L'*' && rel[l - 2] == L'\\') {      /* SUB\* : the whole folder */
            DIRCTX c;
            rel[l - 2] = 0;
            wcsncpy(c.Rel, rel, ARRAYSIZE(c.Rel) - 1); c.Rel[ARRAYSIZE(c.Rel) - 1] = 0;
            WCHAR from[260];
            ShJoinPath(from, 260, Disc, rel);
            PkListDir(from, DirCb, &c);
        } else AddJob(rel);
    }
}
static VOID StartCopy(VOID)
{
    if (IoQueryDriveKind('C') != DRIVE_KIND_FIXED) { Fail("Setup installs on drive C:, and this computer doesn't have one. Install ApexOS 2003 on the hard disk first.", STATUS_OBJECT_PATH_NOT_FOUND); return; }
    NJobs = JobDone = TotalKB = 0;
    AddFiles(Common);
    for (int i = 0; i < NParts; i++) if (Parts[i].Want) AddFiles(Parts[i].Files);
    Page = PG_COPY;
    strcpy(Current, "Getting ready...");
    ShInvalidateWindow(&Win);
}
static VOID Register(VOID)
{
    SH_INSTALL_PROGRAM_EX pr[MAX_PROGS];
    ULONG n = 0;
    for (int i = 0; i < NParts; i++) {
        if (!Parts[i].Want && !Parts[i].Have) continue;
        for (int k = 0; k < Parts[i].NProgs; k++) {
            PROG *g = &Progs[Parts[i].Progs[k]];
            BOOLEAN dup = FALSE;
            for (ULONG j = 0; j < n; j++) if (!_stricmp(pr[j].Name, g->F[0])) dup = TRUE;     /* a program two parts share */
            if (dup) continue;
            pr[n++] = (SH_INSTALL_PROGRAM_EX){ g->F[0], g->F[1], g->F[2], g->F[3], g->F[4], g->F[5], g->F[6] };
        }
    }
    ULONG kb = TotalKB;
    for (ULONG k = 0; k < ShProductCount; k++) if (!_stricmp(ShProducts[k].Name, Product)) kb = MAX(kb, ShProducts[k].SizeKB);
    ShInstallOptions(SH_INSTALL_NO_DESKTOP);
    NTSTATUS st = ShInstallProductEx(Product, "ApexSoft", Version, Target, MAX(kb, 1u), pr, n);
    if (!NT_SUCCESS(st)) { Fail("It couldn't be added to Add/Remove Programs.", st); return; }
    ShFilesChanged();
    DbgPrint("Pack Setup: %s installed (%u KB, %u programs)\n", Product, TotalKB, n);
    Page = PG_DONE;
    ShInvalidateWindow(&Win);
    BOOLEAN desk = FALSE;
    for (ULONG i = 0; i < n; i++) if (!pr[i].Flags || (!strstr(pr[i].Flags, "saver") && !strstr(pr[i].Flags, "games") && !strstr(pr[i].Flags, "setup"))) desk = TRUE;
    if (desk) { static PCSTR pp[1]; pp[0] = Product; ShAskDesktopIcons(&Win, Product, pp, 1); }
}
static VOID CopyNext(VOID)
{
    if (JobDone >= NJobs) { Register(); return; }
    JOB *j = &Jobs[JobDone];
    CHAR n[96];
    PkW2A(n, sizeof(n), ShLeafName(j->To));
    _snprintf(Current, sizeof(Current), "Copying %s", n);
    WCHAR dir[260];
    wcscpy(dir, j->To);
    PWCHAR sl = wcsrchr(dir, L'\\');
    if (sl) { *sl = 0; PkMakeFolders(dir); }
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(j->From, &data, &size);
    if (NT_SUCCESS(st)) { st = IoWriteWholeFile(j->To, data, size); ExFreePool(data); TotalKB += (size + 1023) / 1024; }
    if (!NT_SUCCESS(st)) {
        CHAR m[200];
        _snprintf(m, sizeof(m), "%s couldn't be copied. If it's on a floppy disk, check the disk is in the drive.", n);
        Fail(m, st);
        return;
    }
    JobDone++;
    ShInvalidateWindow(&Win);
}
static VOID Elevated(PVOID Ctx, BOOLEAN Ok) { UNREFERENCED_PARAMETER(Ctx); if (Ok) StartCopy(); }

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT n = NextR(c), b = BackR(c), k = CancelR(c);
    if (Page == PG_COPY) return 0;
    if (PtInRect(&n, x, y)) return EL_NEXT;
    if (Page <= PG_PARTS && PtInRect(&b, x, y)) return EL_BACK;
    if (Page <= PG_PARTS && PtInRect(&k, x, y)) return EL_CANCEL;
    if (Page == PG_PARTS) for (int i = 0; i < NParts; i++) { RECT r = PartR(c, i); if (PtInRect(&r, x, y)) return EL_PART + i; }
    return 0;
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_PART && id < EL_PART + NParts) { Parts[id - EL_PART].Want = !Parts[id - EL_PART].Want; ShInvalidateWindow(w); return; }
    switch (id) {
    case EL_CANCEL: ShCloseWindow(w); return;
    case EL_BACK: if (Page == PG_PARTS) Page = PG_WELCOME; break;
    case EL_NEXT:
        if (Page == PG_WELCOME) Page = PG_PARTS;
        else if (Page == PG_PARTS) { if (!AnyWanted()) break; if (ShIsAdmin()) StartCopy(); else ShElevate(Product, BigIcon ? BigIcon : ShIcons.Setup, Elevated, NULL); }
        else ShCloseWindow(w);
        break;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up || Page == PG_COPY) return;
    if (k->Ch == '\n') Click(w, EL_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01) ShCloseWindow(w);
}
static VOID Tick(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Page == PG_COPY) { CopyNext(); ShWantFrames(); } }
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return Page != PG_COPY; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    /* the program stays loaded after its window closes, and another disc's Setup has the same name (D:\\SETUP.EXE):
       so whenever the window isn't open, read the disc's SETUP.INF afresh */
    if (Args->FirstRun || !Win.Open) {
        NParts = NProgs = 0;
        memset(Parts, 0, sizeof(Parts)); memset(Progs, 0, sizeof(Progs));
        strcpy(Product, "ApexOS 2003 Pack"); strcpy(Version, "1.0"); Welcome[0] = Done[0] = Common[0] = 0;
        wcsncpy(Disc, Args->Folder, 259);
        if (!ReadInf()) { PkError(NULL, "Setup", "SETUP.INF is missing from this disk, or damaged. Setup can't go on."); return STATUS_UNSUCCESSFUL; }
        BigIcon = PkIcon(Args, L"PRODUCT.AIM");
        SmallIcon = PkIcon(Args, L"PRODUC16.AIM");
        static CHAR title[80];
        _snprintf(title, sizeof(title), "%s Setup", Product);
        Win.Title = title;
        Win.Icon = SmallIcon ? SmallIcon : ShIcons.Setup16;
    }
    if (Args->FirstRun) {
        RECT wa = ShWorkArea();
        LONG W = 560 + 2 * FRAME, H = 400 + TITLE_H + FRAME;
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.FixedSize = TRUE;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Tick = Tick; Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    if (!Win.Open) { Scan(); Page = PG_WELCOME; }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
