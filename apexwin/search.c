/*
 * search.c - ApexOS 2003's Search Companion (Search Results), like XP's: a blue pane down the left asks what
 * you're looking for and where, and the files found fill the list on the right. Keeping you company in the
 * pane is Hoot, our own little owl, who blinks, bobs and - while a search runs - peers about with a
 * magnifying glass.
 *
 *   1  Pictures, music, or video     2  Documents     3  All files and folders
 *   then "All or part of the file name", where to look, and Search (Enter).
 *   Up and Down choose a file found; Enter opens it; Esc goes back to the start.
 */
#include "shell.h"

SHWINDOW SearchCompWindow;

#define PANE_W   224
#define ROW_H    20
#define MAX_HITS 500

enum { SC_KIND = EL_FIRST, SC_NAME = SC_KIND + 3, SC_WHERE, SC_GO, SC_BACK, SC_STOP, SC_ROW = 100 };
enum { K_MEDIA, K_DOCS, K_ALL };
enum { S_START, S_ASK, S_RUNNING, S_DONE };

typedef struct { WCHAR Path[260]; CHAR Name[96], Folder[160]; ULONGLONG Size; BOOLEAN Dir; } HIT;

static HIT *Hits;
static volatile LONG HitCount, Looked;
static volatile BOOLEAN Stop, Busy;
static int State, Kind, Where, Sel = -1, Scroll;
static SH_EDIT NameEdit;
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink, LastFrame, Started;
static WCHAR Pattern[64];
static CHAR Status[120];

static const PCSTR KindNames[3] = { "Pictures, music, or video", "Documents (word processing, spreadsheet, etc.)", "All files and folders" };
static const PCSTR WhereNames[2] = { "Local Hard Drives (C:)", "My Documents" };

/* ------------------------------------------------------------ the search */
static BOOLEAN EndsWith(PCWSTR Name, PCWSTR const *Exts)
{
    SIZE_T n = wcslen(Name);
    for (; *Exts; Exts++) {
        SIZE_T e = wcslen(*Exts);
        if (n > e && !_wcsicmp(Name + n - e, *Exts)) return TRUE;
    }
    return FALSE;
}
static BOOLEAN KindMatches(PCWSTR Name, BOOLEAN Dir)
{
    static PCWSTR const media[] = { L".jpg", L".jpeg", L".png", L".gif", L".bmp", L".wav", L".mp3", L".mid", L".avi", L".mpg", NULL };
    static PCWSTR const docs[] = { L".txt", L".doc", L".rtf", L".htm", L".html", L".ini", L".csv", L".xls", L".wri", NULL };
    if (Kind == K_ALL) return TRUE;
    if (Dir) return FALSE;
    return EndsWith(Name, Kind == K_MEDIA ? media : docs);
}
static BOOLEAN NameMatches(PCWSTR Name)
{
    if (!Pattern[0]) return TRUE;
    SIZE_T n = wcslen(Name), p = wcslen(Pattern);
    for (SIZE_T i = 0; i + p <= n; i++) if (!_wcsnicmp(Name + i, Pattern, p)) return TRUE;
    return FALSE;
}

static VOID Walk(PCWSTR Dir, int Depth)
{
    if (Stop || Depth > 12 || HitCount >= MAX_HITS) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'hcrS');
    WCHAR (*subs)[260] = ExAllocatePoolWithTag(NonPagedPool, sizeof(WCHAR[260]) * 64, 'hcrS');
    int nsub = 0;
    BOOLEAN restart = TRUE;
    ULONG got;
    while (buf && !Stop && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            BOOLEAN dir = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                WCHAR p[260];
                ShJoinPath(p, ARRAYSIZE(p), Dir, name);
                Looked++;
                if (NameMatches(name) && KindMatches(name, dir) && HitCount < MAX_HITS) {
                    HIT *x = &Hits[HitCount];
                    memset(x, 0, sizeof(*x));
                    wcsncpy(x->Path, p, 259);
                    ShUtf16ToUtf8(x->Name, sizeof(x->Name), name, (ULONG)wcslen(name));
                    ShUtf16ToUtf8(x->Folder, sizeof(x->Folder), Dir, (ULONG)wcslen(Dir));
                    x->Size = d->EndOfFile.QuadPart;
                    x->Dir = dir;
                    HitCount++;
                }
                if (dir && subs && nsub < 64) wcscpy(subs[nsub++], p);
            }
            if (!d->NextEntryOffset) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    for (int i = 0; i < nsub && !Stop; i++) Walk(subs[i], Depth + 1);
    if (subs) ExFreePool(subs);
}

static VOID SearchThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    WCHAR root[260] = L"C:\\";
    if (Where == 1 && !ShGetUserFolder(L"Documents", root, ARRAYSIZE(root), FALSE)) wcscpy(root, L"C:\\");
    Walk(root, 0);
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID StartSearch(VOID)
{
    if (Busy) return;
    if (!Hits) Hits = ExAllocatePoolZero(NonPagedPool, sizeof(HIT) * MAX_HITS, 'hcrS');
    if (!Hits) return;
    ULONG n = 0;
    for (PCSTR p = NameEdit.Text; *p && n < ARRAYSIZE(Pattern) - 1; p++) if (*p != '*' && *p != '?') Pattern[n++] = (WCHAR)(UCHAR)*p;
    Pattern[n] = 0;
    HitCount = Looked = 0;
    Sel = -1; Scroll = 0;
    Stop = FALSE;
    Busy = TRUE;
    State = S_RUNNING;
    Started = ShTicks();
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, SearchThread, NULL, 8, "Search"))) Busy = FALSE;
    ShInvalidateWindow(&SearchCompWindow);
}

/* ------------------------------------------------------------ Hoot, the owl */
static LONG ISqrt(LONG v) { LONG r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
static VOID Ellipse(PSURFACE s, LONG cx, LONG cy, LONG rx, LONG ry, ULONG Color)
{
    for (LONG y = -ry; y <= ry; y++) {
        LONG w = rx * ISqrt(ry * ry - y * y) / MAX(ry, 1);
        GdiFillRect(s, MakeRect(cx - w, cy + y, 2 * w + 1, 1), Color);
    }
}

static VOID DrawHoot(PSURFACE s, LONG Cx, LONG Base, BOOLEAN Searching)
{
    ULONGLONG t = ShTicks();
    LONG bob = (LONG)(3 * GdiSin((LONG)((t / 6) & 1023)) / 4096);
    LONG cy = Base - 44 + bob;
    BOOLEAN blink = (t / 100) % 40 == 0;
    LONG look = Searching ? (LONG)(4 * GdiSin((LONG)((t / 3) & 1023)) / 4096) : 0;
    /* a shadow on the ground, the body, the tummy and the ear tufts */
    Ellipse(s, Cx, Base, 26, 4, ARGB(60, 0, 40, 100));
    Ellipse(s, Cx, cy, 30, 38, RGB(110, 140, 210));
    Ellipse(s, Cx, cy + 10, 20, 24, RGB(214, 228, 250));
    for (LONG i = 0; i < 10; i++) {
        GdiFillRect(s, MakeRect(Cx - 26 + i, cy - 36 + i, 12 - i, 2), RGB(90, 120, 195));
        GdiFillRect(s, MakeRect(Cx + 14 + i / 2, cy - 36 + i, 12 - i, 2), RGB(90, 120, 195));
    }
    /* the eyes: big and friendly */
    for (int e = -1; e <= 1; e += 2) {
        LONG ex = Cx + e * 12;
        Ellipse(s, ex, cy - 10, 11, 11, RGB(255, 255, 255));
        if (blink) GdiFillRect(s, MakeRect(ex - 8, cy - 10, 17, 2), RGB(40, 50, 80));
        else {
            Ellipse(s, ex + look, cy - 9, 5, 5, RGB(40, 50, 80));
            GdiFillRect(s, MakeRect(ex + look + 1, cy - 12, 2, 2), RGB(255, 255, 255));
        }
    }
    /* the beak and the feet */
    for (LONG i = 0; i < 6; i++) GdiFillRect(s, MakeRect(Cx - 4 + i * 2 / 3, cy + 1 + i, 8 - i * 4 / 3, 1), RGB(250, 170, 40));
    GdiFillRect(s, MakeRect(Cx - 14, Base - 6, 8, 3), RGB(250, 170, 40));
    GdiFillRect(s, MakeRect(Cx + 6, Base - 6, 8, 3), RGB(250, 170, 40));
    if (Searching) {                               /* the magnifying glass, held up */
        LONG gx = Cx + 30 + look, gy = cy - 4;
        for (LONG i = 0; i < 12; i++) GdiFillRect(s, MakeRect(gx - 2 - i / 2, gy + 10 + i, 4, 1), RGB(120, 80, 40));
        GdiRoundRect(s, MakeRect(gx - 10, gy - 10, 20, 20), 10, ARGB(110, 200, 230, 255), ARGB(110, 200, 230, 255));
        GdiRoundFrame(s, MakeRect(gx - 10, gy - 10, 20, 20), 10, RGB(70, 80, 100));
    }
}

/* ------------------------------------------------------------ layout */
static RECT Pane(RECT c) { return MakeRect(c.left, c.top, PANE_W, c.bottom - c.top); }
static RECT List(RECT c) { return (RECT){ c.left + PANE_W, c.top, c.right, c.bottom }; }
static RECT KindRect(RECT c, int i) { return MakeRect(c.left + 14, c.top + 66 + i * 40, PANE_W - 28, 36); }
static RECT NameRect(RECT c) { return MakeRect(c.left + 14, c.top + 74, PANE_W - 28, 22); }
static RECT WhereRect(RECT c) { return MakeRect(c.left + 14, c.top + 126, PANE_W - 28, 22); }
static RECT GoRect(RECT c) { return MakeRect(c.left + PANE_W - 14 - 76, c.top + 162, 76, 24); }
static RECT BackRect(RECT c) { return MakeRect(c.left + 14, c.top + 162, 76, 24); }
static RECT RowRect(RECT c, int i) { RECT l = List(c); return MakeRect(l.left, l.top + 22 + (i - Scroll) * ROW_H, l.right - l.left, ROW_H); }
static int VisibleRows(RECT c) { return MAX(1, (int)((c.bottom - c.top - 22) / ROW_H)); }

/* ------------------------------------------------------------ painting */
static VOID Button(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot)
{
    GdiRoundRect(s, r, 4, Hot ? RGB(255, 255, 255) : RGB(250, 250, 248), RGB(226, 224, 214));
    GdiRoundFrame(s, r, 4, Hot ? RGB(240, 170, 50) : RGB(0, 60, 116));
    LONG w = FontMeasure(Apxw.FontUi, Text);
    FontDraw(s, Apxw.FontUi, (r.left + r.right - w) / 2, r.top + 16, Text, RGB(0, 0, 0));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT p = Pane(c), l = List(c);
    GdiGradientRect(s, p, RGB(122, 161, 230), RGB(99, 117, 214));
    GdiFillRect(s, MakeRect(p.right - 1, p.top, 1, p.bottom - p.top), RGB(70, 90, 170));
    GdiRoundRect(s, MakeRect(p.left + 8, p.top + 8, PANE_W - 16, p.bottom - p.top - 16), 6, RGB(240, 244, 252), RGB(214, 223, 247));
    ULONG ink = RGB(33, 55, 150);
    switch (State) {
    case S_START:
        FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 32, "What do you want to", ink);
        FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 50, "search for?", ink);
        for (int i = 0; i < 3; i++) {
            RECT r = KindRect(c, i);
            BOOLEAN hot = w->Hot == SC_KIND + i;
            GdiFillRect(s, MakeRect(r.left, r.top + 6, 14, 14), RGB(80, 170, 70));
            for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(r.left + 5 + k, r.top + 9 + k, 1, 8 - 2 * k), RGB(255, 255, 255));
            CHAR t[80];
            _snprintf(t, sizeof(t), "%d  %s", i + 1, KindNames[i]);
            LONG tw = FontDrawFit(s, Apxw.FontUi, r.left + 20, r.top + 18, t, hot ? RGB(60, 120, 255) : ink, r.right - r.left - 22);
            if (hot) GdiFillRect(s, MakeRect(r.left + 20, r.top + 20, tw, 1), RGB(60, 120, 255));
        }
        FontDraw(s, Apxw.FontSmall, p.left + 16, p.top + 200, "Press 1, 2 or 3.", RGB(90, 100, 140));
        break;
    case S_ASK: case S_RUNNING: case S_DONE: {
        FontDrawFit(s, Apxw.FontUiBold, p.left + 16, p.top + 32, Kind == K_ALL ? "Search by any or all of the" : "Search for all files of this kind:", ink, PANE_W - 32);
        if (Kind == K_ALL) FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 48, "criteria below.", ink);
        else FontDrawFit(s, Apxw.FontUi, p.left + 16, p.top + 48, KindNames[Kind], ink, PANE_W - 32);
        FontDraw(s, Apxw.FontUi, p.left + 14, p.top + 68, "All or part of the file name:", RGB(0, 0, 0));
        RECT nr = NameRect(c);
        GdiFillRect(s, nr, RGB(255, 255, 255));
        GdiRoundFrame(s, nr, 0, RGB(127, 157, 185));
        ShEditPaintBare(s, MakeRect(nr.left + 3, nr.top, nr.right - nr.left - 6, nr.bottom - nr.top), &NameEdit, State == S_ASK, CaretOn);
        FontDraw(s, Apxw.FontUi, p.left + 14, p.top + 120, "Look in:", RGB(0, 0, 0));
        RECT wr = WhereRect(c);
        GdiFillRect(s, wr, RGB(255, 255, 255));
        GdiRoundFrame(s, wr, 0, RGB(127, 157, 185));
        FontDrawFit(s, Apxw.FontUi, wr.left + 4, wr.top + 16, WhereNames[Where], RGB(0, 0, 0), wr.right - wr.left - 24);
        for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(wr.right - 13 + k, wr.top + 9 + k, 7 - 2 * k, 1), RGB(77, 97, 133));
        Button(s, BackRect(c), "Back", w->Hot == SC_BACK);
        Button(s, GoRect(c), State == S_RUNNING ? "Stop" : "Search", w->Hot == SC_GO);
        if (State != S_ASK) {
            CHAR a[120]; strcpy(a, Status);
            PCHAR dot = strstr(a, ". ");                      /* two lines: the news, then the numbers */
            if (dot) { dot[1] = 0; FontDraw(s, Apxw.FontSmall, p.left + 16, p.top + 206, a, RGB(60, 70, 110)); FontDrawFit(s, Apxw.FontSmall, p.left + 16, p.top + 222, dot + 2, RGB(60, 70, 110), PANE_W - 32); }
            else FontDrawFit(s, Apxw.FontSmall, p.left + 16, p.top + 206, a, RGB(60, 70, 110), PANE_W - 32);
        }
        else FontDraw(s, Apxw.FontSmall, p.left + 16, p.top + 206, "Tab: where to look.  Enter: search.", RGB(90, 100, 140));
        break;
    }
    }
    DrawHoot(s, p.left + PANE_W / 2, p.bottom - 26, State == S_RUNNING);

    /* the files found */
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(l.left, l.top, l.right - l.left, 21), RGB(250, 250, 248), RGB(235, 234, 226));
    GdiFillRect(s, MakeRect(l.left, l.top + 21, l.right - l.left, 1), RGB(200, 198, 186));
    LONG xf = l.left + (l.right - l.left) * 45 / 100, xs = l.right - 80;
    FontDraw(s, Apxw.FontUi, l.left + 26, l.top + 15, "Name", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, xf, l.top + 15, "In Folder", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, xs, l.top + 15, "Size", RGB(0, 0, 0));
    RECT clip = s->Clip, lc;
    RECT body = { l.left, l.top + 22, l.right, l.bottom };
    if (IntersectRect(&lc, &clip, &body)) {
        GdiSetClip(s, &lc);
        int n = (int)HitCount, vis = VisibleRows(c);
        for (int i = Scroll; i < n && i < Scroll + vis + 1; i++) {
            RECT r = RowRect(c, i);
            HIT *h = &Hits[i];
            if (i == Sel) GdiFillRect(s, r, RGB(49, 106, 197));
            ULONG fg = i == Sel ? RGB(255, 255, 255) : RGB(0, 0, 0);
            PAPXIMAGE ic = h->Dir ? ShIcons.Folder16 : ShIsPictureFileName(h->Path) ? ShIcons.Picture16 : ShIcons.Doc16;
            if (ic) GdiDrawImage(s, ic, r.left + 6, r.top + 2, 255);
            FontDrawFit(s, Apxw.FontUi, r.left + 26, r.top + 15, h->Name, fg, xf - r.left - 32);
            FontDrawFit(s, Apxw.FontUi, xf, r.top + 15, h->Folder, i == Sel ? fg : RGB(80, 80, 80), xs - xf - 8);
            if (!h->Dir) { CHAR b[32]; ShFormatSize(b, sizeof(b), h->Size); FontDraw(s, Apxw.FontUi, xs, r.top + 15, b, i == Sel ? fg : RGB(80, 80, 80)); }
        }
        if (!n) {
            PCSTR t = State == S_RUNNING ? "Searching..." : State == S_DONE ? "There are no results to display." :
                      "To start your search, follow the instructions in the left pane.";
            FontDraw(s, Apxw.FontUi, l.left + 16, l.top + 48, t, RGB(90, 90, 90));
        }
        GdiSetClip(s, &clip);
    }
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (State == S_START) { for (int i = 0; i < 3; i++) { r = KindRect(c, i); if (PtInRect(&r, x, y)) return SC_KIND + i; } }
    else {
        r = NameRect(c); if (PtInRect(&r, x, y)) return SC_NAME;
        r = WhereRect(c); if (PtInRect(&r, x, y)) return SC_WHERE;
        r = GoRect(c); if (PtInRect(&r, x, y)) return SC_GO;
        r = BackRect(c); if (PtInRect(&r, x, y)) return SC_BACK;
    }
    r = List(c);
    if (PtInRect(&r, x, y) && y >= r.top + 22) {
        int i = Scroll + (int)((y - r.top - 22) / ROW_H);
        if (i < HitCount) return SC_ROW + i;
    }
    return 0;
}

static VOID OpenHit(int i)
{
    if (i < 0 || i >= HitCount) return;
    if (Hits[i].Dir) ExplorerOpenFolder(Hits[i].Path);
    else ShOpenPath(&SearchCompWindow, Hits[i].Path);
}

static VOID Pick(int K) { Kind = K; State = S_ASK; ShInvalidateWindow(&SearchCompWindow); }
static VOID GoBack(VOID) { if (Busy) Stop = TRUE; State = S_START; HitCount = 0; Sel = -1; ShInvalidateWindow(&SearchCompWindow); }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id >= SC_KIND && id < SC_KIND + 3) Pick(id - SC_KIND);
    else if (id == SC_NAME) ShEditClick(&NameEdit, NameRect(c), x);
    else if (id == SC_WHERE) Where = !Where;
    else if (id == SC_GO) { if (Busy) Stop = TRUE; else StartSearch(); }
    else if (id == SC_BACK) GoBack();
    else if (id >= SC_ROW) { Sel = id - SC_ROW; if (Dbl) OpenHit(Sel); }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (State == S_START) {
        if (k->Ch >= '1' && k->Ch <= '3') Pick(k->Ch - '1');
        return;
    }
    if (k->Code == 0x01 && !k->E0) { if (Busy) Stop = TRUE; else GoBack(); return; }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && HitCount) {           /* Up, Down: the files found */
        Sel = CLAMP(Sel + (k->Code == 0x50 ? 1 : -1), 0, (int)HitCount - 1);
        int vis = VisibleRows(ShClientRect(w));
        if (Sel < Scroll) Scroll = Sel;
        if (Sel >= Scroll + vis) Scroll = Sel - vis + 1;
        ShInvalidateWindow(w);
        return;
    }
    if (k->Code == 0x1C) { if (Sel >= 0 && State == S_DONE) OpenHit(Sel); else StartSearch(); return; }
    if (k->Code == 0x0F) { Where = !Where; ShInvalidateWindow(w); return; }
    if (State == S_ASK || State == S_DONE) {
        if (ShEditKey(&NameEdit, k)) { CaretOn = TRUE; LastBlink = ShTicks(); State = S_ASK; ShInvalidateWindow(w); }
    }
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    int vis = VisibleRows(ShClientRect(w));
    Scroll = CLAMP(Scroll - (int)(Delta / 40), 0, MAX(0, (int)HitCount - vis));
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    if (!w->Open || w->Minimized) return;
    ULONGLONG now = ShTicks();
    if (State == S_RUNNING && !Busy) {
        State = S_DONE;
        _snprintf(Status, sizeof(Status), Stop ? "Search stopped. %d found." : HitCount >= MAX_HITS ? "Search found the first %d." :
                  "Search is complete. There are %d results.", (int)HitCount);
        if (HitCount) Sel = 0;
        ShPlaySound(SND_NOTIFY);
        ShInvalidateWindow(w);
    } else if (State == S_RUNNING) _snprintf(Status, sizeof(Status), "Searching... %d found in %d items looked at.", (int)HitCount, (int)Looked);
    if (now - LastFrame >= 60) { LastFrame = now; ShInvalidate(Pane(ShClientRect(w))); if (State == S_RUNNING) ShInvalidateWindow(w); }
    if (State == S_ASK && now - LastBlink >= ShCaretBlink) { LastBlink = now; CaretOn = !CaretOn; ShInvalidate(NameRect(ShClientRect(w))); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!Busy) { State = S_START; HitCount = 0; Sel = -1; Scroll = 0; }
    ShEditSet(&NameEdit, "", FALSE);
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Stop = TRUE; return TRUE; }

VOID SearchCompInitialize(VOID)
{
    SHWINDOW *w = &SearchCompWindow;
    w->Title = "Search Results";
    w->Icon = ShIcons.Folder16;
    w->Rect = MakeRect(90, 50, 700 + 2 * FRAME, 460 + TITLE_H + FRAME);
    w->MinW = 520;
    w->MinH = 360;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    ShRegisterWindow(w);
}
