/*
 * printers.c - Control Panel > Devices and Printers (Milestone 38), and the Print dialog.
 *
 * Devices and Printers lists the printers (print.c): the Apex PDF Printer and any network printers,
 * the default one ticked, each with its status. "Add a printer" asks for the printer's address
 * (ipp://..., its name or its IP address); there are buttons to make one the default, print a test
 * page and remove it.
 *
 * The Print dialog (ShPrintDialog) picks a printer for Notepad, Photos and Windows programs.
 */
#include "shell.h"

SHWINDOW PrintersWindow, PrintDlgWindow;

/* ================================================================ Devices and Printers */
enum { PR_ROW = EL_FIRST, PR_ADD = EL_FIRST + 16, PR_DEFAULT, PR_TEST, PR_REMOVE };
static ULONG Sel;

static RECT RowRect(RECT c, ULONG i) { return MakeRect(c.left + 16, c.top + 76 + (LONG)i * 54, c.right - c.left - 32, 50); }
static RECT BtnRect(RECT c, int i) { return MakeRect(c.left + 16 + i * 150, c.top + 36, 142, 28); }

static VOID PrinterIcon(PSURFACE s, LONG x, LONG y, BOOLEAN Pdf, BOOLEAN Dk)
{
    /* a printer of ApexOS's own drawing: paper coming out of a body */
    ULONG body = Dk ? RGB(120, 126, 138) : RGB(88, 96, 110), paper = RGB(250, 250, 250);
    GdiRoundRect(s, MakeRect(x + 8, y + 2, 24, 14), 2, paper, RGB(170, 176, 186));
    GdiRoundRect(s, MakeRect(x + 2, y + 12, 36, 16), 4, body, body);
    GdiRoundRect(s, MakeRect(x + 8, y + 24, 24, 12), 1, paper, RGB(170, 176, 186));
    if (Pdf) { GdiFillRect(s, MakeRect(x + 11, y + 28, 18, 2), RGB(200, 40, 40)); GdiFillRect(s, MakeRect(x + 11, y + 32, 12, 2), RGB(200, 40, 40)); }
    else GdiFillRect(s, MakeRect(x + 30, y + 16, 4, 3), RGB(60, 200, 90));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    BOOLEAN dk = ShDarkApps;
    ULONG bg = dk ? RGB(32, 33, 38) : RGB(255, 255, 255), fg = dk ? RGB(236, 238, 242) : RGB(30, 36, 46), dim = dk ? RGB(150, 156, 166) : RGB(110, 118, 130);
    GdiFillRect(s, c, bg);
    FontDraw(s, Apxw.FontUiBold, c.left + 16, c.top + 24, "Printers", ShColors.Heading);
    static const PCSTR btn[] = { "Add a printer", "Set as default", "Print a test page", "Remove printer" };
    for (int i = 0; i < 4; i++) ShDrawFlatButton(s, BtnRect(c, i), btn[i], w->Hot == PR_ADD + i, w->Pressed == PR_ADD + i, i == 0 || (i != 3 || Sel > 0));
    ULONG n = PrnCount();
    for (ULONG i = 0; i < n; i++) {
        PRN_INFO in;
        if (!PrnGetInfo(i, &in)) continue;
        RECT r = RowRect(c, i);
        ShDrawSelection(s, r, i == Sel, w->Hot == PR_ROW + (int)i);
        PrinterIcon(s, r.left + 8, r.top + 7, in.Pdf, dk);
        FontDraw(s, Apxw.FontUiBold, r.left + 58, r.top + 20, in.Name, fg);
        if (in.Default) {
            LONG tx = r.left + 64 + FontMeasure(Apxw.FontUiBold, in.Name);
            GdiRoundRect(s, MakeRect(tx, r.top + 7, 16, 16), 8, RGB(40, 150, 70), RGB(40, 150, 70));
            GdiFillRect(s, MakeRect(tx + 4, r.top + 15, 3, 2), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(tx + 6, r.top + 16, 2, 2), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(tx + 8, r.top + 11, 2, 6), RGB(255, 255, 255));
            FontDraw(s, Apxw.FontSmall, tx + 22, r.top + 19, "Default", dim);
        }
        CHAR line[260];
        if (in.Pdf) _snprintf(line, sizeof(line), "Saves what you print as a PDF in Documents  -  %s", in.Status);
        else _snprintf(line, sizeof(line), "%s  -  %s%s", in.Uri, in.Status, in.Jobs ? "" : "");
        FontDrawFit(s, Apxw.FontSmall, r.left + 58, r.top + 39, line, dim, r.right - r.left - 70);
    }
    CHAR last[96];
    PrnLastStatus(last, sizeof(last));
    if (last[0]) FontDrawFit(s, Apxw.FontSmall, c.left + 16, c.bottom - 14, last, dim, c.right - c.left - 32);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (ULONG i = 0; i < PrnCount(); i++) { RECT r = RowRect(c, i); if (PtInRect(&r, x, y)) return PR_ROW + (int)i; }
    for (int i = 0; i < 4; i++) { RECT r = BtnRect(c, i); if (PtInRect(&r, x, y)) return PR_ADD + i; }
    return 0;
}

static VOID Added(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !*Text) return;
    LONG i = PrnAdd(NULL, Text);
    if (i < 0) ShErrorBox(&PrintersWindow, "Add a printer", "There's no room for another printer. Remove one first.");
    else Sel = (ULONG)i;
    ShInvalidateWindow(&PrintersWindow);
}

static VOID RemoveAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0 && PrnRemove(Sel)) Sel = 0;
    ShInvalidateWindow(&PrintersWindow);
}

/* a test page: the printer's name, a colour bar and a grid, so alignment and colour can be checked */
static VOID TestPage(ULONG Printer)
{
    const LONG W = 816, H = 1056;
    PSURFACE s = GdiCreateSurface(W, H);
    if (!s) return;
    PRN_INFO in;
    PrnGetInfo(Printer, &in);
    GdiFillRect(s, MakeRect(0, 0, W, H), RGB(255, 255, 255));
    GdiRoundFrame(s, MakeRect(48, 48, W - 96, H - 96), 0, RGB(0, 0, 0));
    if (Apxw.LogoBlack) GdiDrawImageScaled(s, Apxw.LogoBlack, MakeRect(72, 72, 64, 64), 255);
    FontDraw(s, Apxw.FontDisplay ? Apxw.FontDisplay : Apxw.FontUiBold, 156, 112, "ApexOS 2003 printer test page", RGB(0, 0, 0));
    CHAR t[300];
    _snprintf(t, sizeof(t), "Printer: %s", in.Name);
    FontDraw(s, Apxw.FontUi, 72, 180, t, RGB(0, 0, 0));
    _snprintf(t, sizeof(t), "Address: %s", in.Pdf ? "(saved as a PDF)" : in.Uri);
    FontDraw(s, Apxw.FontUi, 72, 204, t, RGB(0, 0, 0));
    _snprintf(t, sizeof(t), "Computer: %s    User: %s    ApexOS 2003 Milestone %u", ShComputerName, ShUserName, APEX_MILESTONE);
    FontDraw(s, Apxw.FontUi, 72, 228, t, RGB(0, 0, 0));
    static const ULONG bars[] = { RGB(0, 255, 255), RGB(255, 0, 255), RGB(255, 255, 0), RGB(0, 0, 0), RGB(255, 0, 0), RGB(0, 160, 0), RGB(0, 0, 255) };
    for (ULONG i = 0; i < ARRAYSIZE(bars); i++) GdiFillRect(s, MakeRect(72 + (LONG)i * 96, 280, 88, 88), bars[i]);
    for (LONG g = 0; g <= 600; g += 50) {
        GdiFillRect(s, MakeRect(108 + g, 420, 1, 500), RGB(140, 140, 140));
        GdiFillRect(s, MakeRect(108, 420 + g * 500 / 600, 600, 1), RGB(140, 140, 140));
    }
    for (LONG k = 0; k < 256; k += 4) GdiFillRect(s, MakeRect(108 + k * 600 / 256, 940, 600 / 64 + 1, 40), RGB(k, k, k));
    ULONG job = PrnStartJob(Printer, "Test Page", NULL);
    PrnAddPage(job, s->Bits, W, H, s->Stride, 96);
    PrnEndJob(job, FALSE);
    GdiFreeSurface(s);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= PR_ROW && id < PR_ROW + 8) { Sel = (ULONG)(id - PR_ROW); if (Dbl) PrnSetDefault(Sel); }
    else if (id == PR_ADD)
        ShInputBox(w, "Add a printer", "The printer's address (ipp://printer/ipp/print), name or IP address:", "", "Add", NULL, FALSE, Added, NULL);
    else if (id == PR_DEFAULT) PrnSetDefault(Sel);
    else if (id == PR_TEST) TestPage(Sel);
    else if (id == PR_REMOVE && Sel > 0) {
        PRN_INFO in;
        PrnGetInfo(Sel, &in);
        CHAR m[160];
        _snprintf(m, sizeof(m), "Remove %s?", in.Name);
        static PCSTR const b[] = { "Remove", "Cancel" };
        ShMessageBox(w, "Remove printer", m, MB_ICON_QUESTION, b, 2, 1, 1, RemoveAnswer, NULL);
    }
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    if (ShTicks() - last > 1000) { last = ShTicks(); ShInvalidateWindow(w); }     /* job status */
}

/* ================================================================ the Print dialog */
enum { PD_ROW = EL_FIRST, PD_PRINT = EL_FIRST + 16, PD_CANCEL };
static struct { ULONG Sel; SH_PRINT_CALLBACK Callback; PVOID Context; CHAR Title[64]; } Pd;

static RECT PdRow(RECT c, ULONG i) { return MakeRect(c.left + 16, c.top + 40 + (LONG)i * 30, c.right - c.left - 32, 28); }
static RECT PdBtn(RECT c, int i) { return MakeRect(c.right - 12 - (2 - i) * 88, c.bottom - 40, 80, 26); }

static VOID PdPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    BOOLEAN dk = ShDarkApps;
    ULONG fg = dk ? RGB(236, 238, 242) : RGB(30, 36, 46);
    GdiFillRect(s, c, dk ? RGB(32, 33, 38) : RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, c.left + 16, c.top + 24, "Select a printer:", fg);
    for (ULONG i = 0; i < PrnCount() && i < 8; i++) {
        PRN_INFO in;
        if (!PrnGetInfo(i, &in)) continue;
        RECT r = PdRow(c, i);
        ShDrawSelection(s, r, i == Pd.Sel, w->Hot == PD_ROW + (int)i);
        PrinterIcon(s, r.left + 6, r.top - 3, in.Pdf, dk);
        FontDrawFit(s, Apxw.FontUi, r.left + 52, r.top + 19, in.Name, fg, r.right - r.left - 60);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 52, c.right - c.left, 52), dk ? RGB(40, 41, 47) : RGB(240, 240, 240));
    ShDrawButton(s, PdBtn(c, 0), "Print", w->Hot == PD_PRINT, w->Pressed == PD_PRINT);
    ShDrawButton(s, PdBtn(c, 1), "Cancel", w->Hot == PD_CANCEL, w->Pressed == PD_CANCEL);
}

static int PdHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (ULONG i = 0; i < PrnCount() && i < 8; i++) { RECT r = PdRow(c, i); if (PtInRect(&r, x, y)) return PD_ROW + (int)i; }
    for (int i = 0; i < 2; i++) { RECT r = PdBtn(c, i); if (PtInRect(&r, x, y)) return PD_PRINT + i; }
    return 0;
}

static VOID PdFinish(BOOLEAN Ok)
{
    SH_PRINT_CALLBACK cb = Pd.Callback;
    Pd.Callback = NULL;
    ShCloseWindow(&PrintDlgWindow);
    if (cb) cb(Pd.Context, Ok ? (LONG)Pd.Sel : -1);
}

static VOID PdClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= PD_ROW && id < PD_ROW + 8) { Pd.Sel = (ULONG)(id - PD_ROW); if (Dbl) { PdFinish(TRUE); return; } }
    else if (id == PD_PRINT) { PdFinish(TRUE); return; }
    else if (id == PD_CANCEL) { PdFinish(FALSE); return; }
    ShInvalidateWindow(w);
}

static VOID PdKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { PdFinish(TRUE); return; }
    if (k->Code == 0x01 && !k->E0) { PdFinish(FALSE); return; }
    if (k->E0 && k->Code == 0x48 && Pd.Sel > 0) Pd.Sel--;
    if (k->E0 && k->Code == 0x50 && Pd.Sel + 1 < PrnCount()) Pd.Sel++;
    ShInvalidateWindow(w);
}

static BOOLEAN PdQueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Pd.Callback) { SH_PRINT_CALLBACK cb = Pd.Callback; Pd.Callback = NULL; cb(Pd.Context, -1); } return TRUE; }

/* pick a printer; the callback gets its number, or -1 */
VOID ShPrintDialog(PSHWINDOW Owner, PCSTR Title, SH_PRINT_CALLBACK Callback, PVOID Context)
{
    if (PrintDlgWindow.Open) PdFinish(FALSE);
    Pd.Sel = PrnDefault();
    Pd.Callback = Callback;
    Pd.Context = Context;
    _snprintf(Pd.Title, sizeof(Pd.Title), "Print%s%s", Title ? " - " : "", Title ? Title : "");
    PrintDlgWindow.Title = Pd.Title;
    LONG h = 40 + (LONG)MIN(PrnCount(), 8u) * 30 + 70;
    RECT wa = ShWorkArea(), o = Owner && Owner->Open ? Owner->Rect : wa;
    LONG W = 380 + 2 * FRAME, Hh = h + TITLE_H + FRAME;
    PrintDlgWindow.Rect = MakeRect(CLAMP((o.left + o.right - W) / 2, 0, wa.right - W), CLAMP((o.top + o.bottom - Hh) / 2, 0, wa.bottom - Hh), W, Hh);
    PrintDlgWindow.Owner = Owner;
    if (Owner) Owner->ModalChild = &PrintDlgWindow;
    ShOpenWindow(&PrintDlgWindow);
}

VOID PrintersInitialize(VOID)
{
    SHWINDOW *w = &PrintersWindow;
    w->Title = "Devices and Printers";
    w->Icon = ShIcons.CPanel16;
    w->Rect = MakeRect(200, 90, 640 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->NoDarkFilter = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Tick = Tick;
    w = &PrintDlgWindow;
    w->Title = "Print";
    w->Icon = ShIcons.CPanel16;
    w->FixedSize = TRUE;
    w->NoDarkFilter = TRUE;
    w->Paint = PdPaint;
    w->HitTest = PdHit;
    w->Click = PdClick;
    w->Key = PdKey;
    w->QueryClose = PdQueryClose;
    w->Dialog = TRUE;
}
