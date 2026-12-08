/*
 * fastwiz.c - ApexOS 2003's Files and Settings Transfer Wizard, like XP's: on the old computer it collects
 * your documents, desktop, favorites and display settings into a folder (a floppy, a removable drive, or any
 * folder: a shared one, say); on the new computer it puts them back into your account. A Classic wizard
 * window (Windows 2000's look), driven by the mouse or the keyboard: Up and Down choose, Enter goes on, Esc
 * goes back.
 */
#include "shell.h"

SHWINDOW FastWizWindow;

enum { P_WELCOME, P_WHICH, P_WHERE, P_WHAT, P_WORKING, P_DONE, P_FAILED };
enum { FW_NEXT = EL_FIRST, FW_BACK, FW_CANCEL, FW_OPT, FW_PATH = FW_OPT + 4 };
#define WIZ_W 520
#define WIZ_H 380

static int Page, Old = 1, Method, What = 2, Opt;
static SH_EDIT PathEdit;
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink, WorkStarted;
static CHAR Msg[200];

static RECT Body(RECT c) { return MakeRect(c.left + 20, c.top + 70, c.right - c.left - 40, c.bottom - c.top - 70 - 50); }
static RECT BtnRect(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 82, c.bottom - 36, 76, 23); }
static RECT OptRect(RECT c, int i) { RECT b = Body(c); return MakeRect(b.left + 10, b.top + 46 + i * 26, b.right - b.left - 20, 22); }
static RECT PathRect(RECT c) { RECT b = Body(c); return MakeRect(b.left + 34, b.top + 46 + 3 * 26 + 4, b.right - b.left - 60, 22); }

static int OptCount(VOID) { return Page == P_WHICH ? 2 : Page == P_WHERE ? 3 : Page == P_WHAT ? 3 : 0; }
static int *OptVar(VOID) { return Page == P_WHICH ? &Old : Page == P_WHERE ? &Method : Page == P_WHAT ? &What : NULL; }

static VOID TransferRoot(PWCHAR Out, ULONG Chars)
{
    if (Method == 0) wcscpy(Out, L"A:\\APEXFAST");
    else if (Method == 1) wcscpy(Out, L"E:\\APEXFAST");
    else {
        WCHAR p[200];
        ULONG n = 0;
        for (PCSTR s = PathEdit.Text; *s && n < ARRAYSIZE(p) - 1; s++) p[n++] = (WCHAR)(UCHAR)*s;
        p[n] = 0;
        _snwprintf(Out, Chars, L"%s\\APEXFAST", n ? p : L"C:\\TRANSFER");
    }
}

static LONG Wrapped99(PSURFACE s, LONG x, LONG y, LONG MaxW, PCSTR Text)
{
    PAPXFONT f = Apxw.FontUi;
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
        FontDraw(s, f, x, y, line, RGB(0, 0, 0));
        y += f->LineHeight + 4;
    }
    return y;
}

/* a folder and the ones above it */
static VOID ShCreateDirectoryTree(PCWSTR Path)
{
    WCHAR p[260];
    wcsncpy(p, Path, 259);
    p[259] = 0;
    for (PWCHAR q = p + 3; ; q++) {
        if (*q == '\\' || !*q) {
            WCHAR save = *q;
            *q = 0;
            HANDLE h;
            if (NT_SUCCESS(ZwCreateFile(&h, p, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
            *q = save;
            if (!save) break;
        }
    }
}

/* ------------------------------------------------------------ the work */
static BOOLEAN Collect(VOID)
{
    WCHAR root[260], files[260], prof[260], set[260], dst[260];
    TransferRoot(root, ARRAYSIZE(root));
    if (!ShGetUserFolder(NULL, prof, ARRAYSIZE(prof), FALSE)) { strcpy(Msg, "Your account's folders couldn't be found."); return FALSE; }
    ShCreateDirectoryTree(root);
    _snwprintf(files, ARRAYSIZE(files), L"%s\\FILES", root);
    if (What != 1) {                                       /* settings: the display and the look */
        _snwprintf(set, ARRAYSIZE(set), L"%s\\settings.ini", prof);
        _snwprintf(dst, ARRAYSIZE(dst), L"%s\\SETTINGS.INI", root);
        PVOID d; ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(set, &d, &n))) { IoWriteWholeFile(dst, d, n); ExFreePool(d); }
        else IoWriteWholeFile(dst, "; no settings\r\n", 15);
    }
    if (What != 0) {                                       /* files: Documents, Desktop, Favorites */
        ShCreateDirectoryTree(files);
        static PCWSTR const subs[] = { L"Documents", L"Desktop", L"Favorites" };
        WCHAR paths[3][260];
        PCWSTR src[3];
        ULONG k = 0;
        for (int i = 0; i < 3; i++) {
            _snwprintf(paths[k], 260, L"%s\\%s", prof, subs[i]);
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, paths[k], FILE_DIRECTORY_FILE))) { ZwClose(h); src[k] = paths[k]; k++; }
        }
        if (k && !ShFileOperation(FO_COPY, src, k, files)) { strcpy(Msg, "The files couldn't be copied there."); return FALSE; }
    }
    DbgPrint("FAST: collected to %S\n", root);
    return TRUE;
}

static BOOLEAN Apply(VOID)
{
    WCHAR root[260], files[260], prof[260], set[260], src[260];
    TransferRoot(root, ARRAYSIZE(root));
    if (!ShGetUserFolder(NULL, prof, ARRAYSIZE(prof), FALSE)) { strcpy(Msg, "Your account's folders couldn't be found."); return FALSE; }
    _snwprintf(src, ARRAYSIZE(src), L"%s\\SETTINGS.INI", root);
    PVOID d; ULONG n;
    BOOLEAN any = FALSE;
    if (What != 1 && NT_SUCCESS(IoReadWholeFile(src, &d, &n))) {
        _snwprintf(set, ARRAYSIZE(set), L"%s\\settings.ini", prof);
        IoWriteWholeFile(set, d, n);
        ExFreePool(d);
        any = TRUE;
    }
    if (What != 0) {
        static PCWSTR const subs[] = { L"Documents", L"Desktop", L"Favorites" };
        WCHAR paths[3][260];
        PCWSTR from[3];
        ULONG k = 0;
        _snwprintf(files, ARRAYSIZE(files), L"%s\\FILES", root);
        for (int i = 0; i < 3; i++) {
            _snwprintf(paths[k], 260, L"%s\\%s", files, subs[i]);
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, paths[k], FILE_DIRECTORY_FILE))) { ZwClose(h); from[k] = paths[k]; k++; }
        }
        if (k) { any = TRUE; ShFileOperation(FO_COPY, from, k, prof); }
    }
    if (!any) {
        CHAR r[200];
        ShUtf16ToUtf8(r, sizeof(r), root, (ULONG)wcslen(root));
        _snprintf(Msg, sizeof(Msg), "There's nothing to transfer in %s. Run the wizard on your old computer first.", r);
        return FALSE;
    }
    DbgPrint("FAST: applied from %S\n", root);
    return TRUE;
}

/* ------------------------------------------------------------ painting */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, ShY2kFace);
    BOOLEAN exterior = Page == P_WELCOME || Page == P_DONE || Page == P_FAILED;
    RECT b = Body(c);
    if (exterior) {                                        /* the welcome's band down the left */
        RECT band = MakeRect(c.left, c.top, 150, c.bottom - c.top - 48);
        GdiGradientRect(s, band, RGB(40, 104, 210), RGB(120, 180, 245));
        GdiDrawImageScaled(s, ShIcons.Pc, MakeRect(band.left + 20, band.top + 40, 48, 48), 255);
        GdiDrawImageScaled(s, ShIcons.Pc, MakeRect(band.left + 78, band.top + 100, 48, 48), 255);
        for (LONG i = 0; i < 30; i += 6) GdiFillRect(s, MakeRect(band.left + 58 + i, band.top + 90 + i / 2, 4, 3), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(c.left + 150, c.top, c.right - c.left - 150, c.bottom - c.top - 48), RGB(255, 255, 255));
        b = MakeRect(c.left + 170, c.top + 20, c.right - c.left - 190, c.bottom - c.top - 80);
    } else {
        GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 58), RGB(255, 255, 255));
        Cl99Edge(s, MakeRect(c.left, c.top + 58, c.right - c.left, 2), RGB(128, 128, 128), RGB(255, 255, 255));
        GdiDrawImageScaled(s, ShIcons.Pc, MakeRect(c.right - 56, c.top + 8, 40, 40), 255);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 47, c.right - c.left, 1), RGB(255, 255, 255));
    ULONG ink = RGB(0, 0, 0);
    static PCSTR const heads[] = { "", "Which computer is this?", "Select a transfer method", "What do you want to transfer?", "Transferring...", "", "" };
    static PCSTR const subs[] = { "", "Is this your new computer or your old one?", "Where should the wizard put your files and settings, or find them?",
                                  "Choose what to bring across.", "Please wait.", "", "" };
    if (!exterior) {
        FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, heads[Page], ink);
        FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, Page == P_WHERE && !Old ? "Where did the wizard put your files and settings?" : subs[Page], ink);
    }
    switch (Page) {
    case P_WELCOME:
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, "Welcome to the Files", ink);
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 52, "and Settings Transfer", ink);
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 80, "Wizard", ink);
        Wrapped99(s, b.left, b.top + 110, b.right - b.left,
                  "This wizard helps you move your files and settings from your old computer to your new one.\n\n"
                  "You can bring across your documents, your desktop, your favorites and your display settings.\n\n"
                  "To continue, click Next.");
        break;
    case P_WHICH: case P_WHERE: case P_WHAT: {
        static PCSTR const which[2] = { "New computer: this is the computer I want to transfer to.", "Old computer: this is the computer I want to transfer from." };
        static PCSTR const where[3] = { "Floppy drive (A:)", "Removable drive (E:)", "Other (for example, a folder on this disk or a shared folder):" };
        static PCSTR const what[3] = { "Settings only", "Files only", "Both files and settings" };
        PCSTR const *t = Page == P_WHICH ? which : Page == P_WHERE ? where : what;
        int *v = OptVar();
        if (Page == P_WHAT) FontDraw(s, Apxw.FontUi, b.left, b.top + 24, Old ? "What do you want to transfer?" : "What did you collect on the old computer?", ink);
        for (int i = 0; i < OptCount(); i++) {
            RECT r = OptRect(c, i);
            /* a round option button */
            GdiRoundRect(s, MakeRect(r.left, r.top + 4, 13, 13), 6, RGB(255, 255, 255), RGB(255, 255, 255));
            GdiRoundFrame(s, MakeRect(r.left, r.top + 4, 13, 13), 6, RGB(128, 128, 128));
            if (*v == i) GdiRoundRect(s, MakeRect(r.left + 4, r.top + 8, 5, 5), 2, ink, ink);
            FontDrawFit(s, Apxw.FontUi, r.left + 20, r.top + 15, t[i], ink, r.right - r.left - 22);
            if (Opt == i) GdiRoundFrame(s, MakeRect(r.left + 18, r.top + 1, MIN(FontMeasure(Apxw.FontUi, t[i]) + 4, r.right - r.left - 20), 19), 0, RGB(120, 120, 120));
        }
        if (Page == P_WHERE) {
            RECT pr = PathRect(c);
            Cl99Sunken(s, pr, Method == 2 ? RGB(255, 255, 255) : ShY2kFace);
            ShEditPaintBare(s, MakeRect(pr.left + 4, pr.top + 1, pr.right - pr.left - 8, pr.bottom - pr.top - 2), &PathEdit, Method == 2, CaretOn && Method == 2);
        }
        if (Page == P_WHAT) {
            Cl99Group(s, MakeRect(b.left + 10, OptRect(c, 2).bottom + 12, b.right - b.left - 20, 76), "These will be transferred");
            LONG y = OptRect(c, 2).bottom + 40;
            if (What != 1) { FontDraw(s, Apxw.FontUi, b.left + 24, y, "Display: the theme, the desktop background", ink); y += 18; }
            if (What != 0) FontDraw(s, Apxw.FontUi, b.left + 24, y, "Folders: My Documents, Desktop, Favorites", ink);
        }
        break;
    }
    case P_WORKING: {
        FontDraw(s, Apxw.FontUi, b.left, b.top + 30, Old ? "Collecting your files and settings..." : "Putting your files and settings in place...", ink);
        RECT bar = MakeRect(b.left, b.top + 50, b.right - b.left, 18);
        Cl99Sunken(s, bar, RGB(255, 255, 255));
        LONG n = (LONG)((ShTicks() - WorkStarted) / 120) % 24;
        for (LONG i = 0; i < n; i++) GdiFillRect(s, MakeRect(bar.left + 3 + i * 10, bar.top + 3, 8, 12), RGB(0, 0, 128));
        break;
    }
    case P_DONE:
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, Old ? "Collection is complete" : "Transfer is complete", ink);
        Wrapped99(s, b.left, b.top + 60, b.right - b.left, Old
            ? "Your files and settings have been collected. Now go to your new computer and run the Files and Settings "
              "Transfer Wizard there (Start > All Programs > Accessories > System Tools). Choose \"New computer\" and "
              "the same place.\n\nThe files are still being copied in their own window; let it finish first."
            : "Your files and settings have been transferred. To see your new settings, log off and log back on.\n\n"
              "The files are still being copied in their own window; let it finish.");
        break;
    case P_FAILED:
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, "The transfer didn't work", ink);
        Wrapped99(s, b.left, b.top + 60, b.right - b.left, Msg);
        break;
    }
    BOOLEAN last = Page == P_DONE || Page == P_FAILED;
    Cl99Button(s, BtnRect(c, 0), "< Back", w->Pressed == FW_BACK, FALSE, Page != P_WELCOME && Page != P_WORKING && !last);
    Cl99Button(s, BtnRect(c, 1), last ? "Finish" : "Next >", w->Pressed == FW_NEXT, TRUE, Page != P_WORKING);
    Cl99Button(s, BtnRect(c, 2), "Cancel", w->Pressed == FW_CANCEL, FALSE, !last && Page != P_WORKING);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = BtnRect(c, i); if (PtInRect(&r, x, y)) return i == 0 ? FW_BACK : i == 1 ? FW_NEXT : FW_CANCEL; }
    for (int i = 0; i < OptCount(); i++) { r = OptRect(c, i); if (PtInRect(&r, x, y)) return FW_OPT + i; }
    if (Page == P_WHERE) { r = PathRect(c); if (PtInRect(&r, x, y)) return FW_PATH; }
    return 0;
}

static VOID GoTo(int P)
{
    Page = P;
    int *v = OptVar();
    Opt = v ? *v : 0;
    ShInvalidateWindow(&FastWizWindow);
}

static VOID Next(VOID)
{
    switch (Page) {
    case P_WELCOME: GoTo(P_WHICH); break;
    case P_WHICH: GoTo(P_WHERE); break;
    case P_WHERE: GoTo(P_WHAT); break;
    case P_WHAT:
        WorkStarted = ShTicks();
        GoTo(P_WORKING);
        break;
    case P_DONE: case P_FAILED: ShCloseWindow(&FastWizWindow); break;
    }
}
static VOID Back(VOID) { if (Page == P_WHICH || Page == P_WHERE || Page == P_WHAT) GoTo(Page - 1); }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == FW_NEXT && Page != P_WORKING) Next();
    else if (id == FW_BACK) Back();
    else if (id == FW_CANCEL && Page != P_WORKING && Page != P_DONE) ShCloseWindow(w);
    else if (id >= FW_OPT && id < FW_OPT + 3 && OptVar()) { *OptVar() = Opt = id - FW_OPT; }
    else if (id == FW_PATH) { Method = 2; Opt = 2; ShEditClick(&PathEdit, PathRect(ShClientRect(w)), x); }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { if (Page != P_WORKING) Next(); return; }
    if (k->Code == 0x01 && !k->E0) { if (Page == P_WELCOME || Page == P_DONE || Page == P_FAILED) ShCloseWindow(w); else Back(); return; }
    int *v = OptVar();
    if (v && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        Opt = CLAMP(Opt + (k->Code == 0x50 ? 1 : -1), 0, OptCount() - 1);
        *v = Opt;
        ShInvalidateWindow(w);
        return;
    }
    if (Page == P_WHERE && Method == 2 && ShEditKey(&PathEdit, k)) { CaretOn = TRUE; LastBlink = ShTicks(); ShInvalidateWindow(w); }
}

static VOID Tick(PSHWINDOW w)
{
    if (!w->Open) return;
    ULONGLONG now = ShTicks();
    if (Page == P_WORKING) {
        ShInvalidateWindow(w);
        if (now - WorkStarted > 1500) {                 /* (a moment to see it start) */
            BOOLEAN ok = Old ? Collect() : Apply();
            GoTo(ok ? P_DONE : P_FAILED);
            if (ok) ShPlaySound(SND_NOTIFY);
        }
    }
    if (Page == P_WHERE && Method == 2 && now - LastBlink >= ShCaretBlink) { LastBlink = now; CaretOn = !CaretOn; ShInvalidateWindow(w); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Page = P_WELCOME;
    Msg[0] = 0;
    if (!PathEdit.Len) ShEditSet(&PathEdit, "C:\\TRANSFER", FALSE);
}

VOID FastWizInitialize(VOID)
{
    SHWINDOW *w = &FastWizWindow;
    w->Title = "Files and Settings Transfer Wizard";
    w->Icon = ShIcons.Pc16;
    w->Rect = MakeRect(140, 90, WIZ_W + 2 * FRAME, WIZ_H + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Dialog = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->Opened = Opened;
    ShRegisterWindow(w);
}
