/*
 * logonui.c - Control Panel's "Login Screen": how ApexOS asks you to log on.
 *
 *   Login Screen   the Welcome screen: account pictures on ApexOS's own background (Windows XP/7)
 *   Login Box      a plain background and a "Log On to ApexOS" box where you type your user
 *                  name and password (Windows 95 to 2000, and XP with the Welcome screen off)
 *
 * Milestone 40: the Fluent, Metro and Metro 2015 login screens' background - their own design, a
 * picture or a solid colour - with the picture blurred behind the accounts if you like, and on
 * the lock screen too. A chosen picture is copied to C:\ApexOS\logonpic.* so every account (and
 * the screen before anyone has logged on) can read it.
 *
 * A preview shows the choice as it will look, the sign-in or the lock screen. The settings are
 * the computer's (C:\ApexOS\logon.ini), so changing them takes an administrator.
 */
#include "shell.h"

SHWINDOW LogonStyleWindow;

#define SWATCHES 10
enum { LS_SCREEN = EL_FIRST, LS_BOX, LS_DESIGN, LS_PICTURE, LS_COLOR, LS_BROWSE, LS_BLUR, LS_LOCK,
       LS_SHOWSIGN, LS_SHOWLOCK, LS_OK, LS_CANCEL, LS_APPLY, LS_SWATCH, LS_SWATCH_END = LS_SWATCH + SWATCHES };

static const ULONG Swatches[SWATCHES] = {
    RGB(0, 90, 158), RGB(0, 120, 215), RGB(0, 153, 188), RGB(16, 124, 16), RGB(107, 105, 214),
    RGB(135, 60, 160), RGB(194, 57, 179), RGB(196, 30, 40), RGB(202, 80, 16), RGB(36, 38, 44),
};

static BOOLEAN PendBox, Dirty;
static LOGON_BACK PendBack;
static BOOLEAN ShowLock;            /* the preview shows the lock screen */
static PSURFACE Preview;            /* the preview at its size in the window */
static BOOLEAN PreviewValid;

#define PV_W 352
#define PV_H 220
#define LEFT_W 404

static RECT Radio(RECT c, int Id) { return MakeRect(c.left + 24, c.top + 74 + (Id - LS_SCREEN) * 52, LEFT_W - 24, 46); }
static LONG BackTop(RECT c) { return c.top + 196; }
static RECT BackRadio(RECT c, int Id)
{
    static const LONG dy[3] = { 32, 60, 116 };
    return MakeRect(c.left + 24, BackTop(c) + dy[Id - LS_DESIGN], 150, 22);
}
static RECT BrowseRect(RECT c) { return MakeRect(c.left + 48, BackTop(c) + 84, 96, 24); }
static RECT SwatchRect(RECT c, int i) { return MakeRect(c.left + 48 + i * 34, BackTop(c) + 142, 26, 26); }
static RECT CheckRect(RECT c, int Id) { return MakeRect(c.left + 24, BackTop(c) + 186 + (Id - LS_BLUR) * 26, LEFT_W - 24, 20); }
static RECT PreviewRect(RECT c) { return MakeRect(c.left + LEFT_W + 32, c.top + 84, PV_W, PV_H); }
static RECT ShowRect(RECT c, int Id)
{
    RECT p = PreviewRect(c);
    LONG w = PV_W / 2;
    return MakeRect(p.left + (Id - LS_SHOWSIGN) * w, p.bottom + 38, w, 26);
}
static RECT Button(RECT c, int Id) { return MakeRect(c.right - 12 - (LS_APPLY - Id + 1) * 88 + 4, c.bottom - 38, 80, 26); }

/* the background section works only with the Login Screen, and only on these three looks */
static BOOLEAN BackUsable(VOID) { return !PendBox && !ShEditionHas(FEAT_PLAIN_SCREENS) && ShLogonBackApplies(ShLoginScreenStyle()); }

/* the logon screen drawn at the screen's size, then made small (an average of each block of pixels) */
static VOID BuildPreview(VOID)
{
    if (PreviewValid) return;
    LONG W = MAX(Apxw.Width, PV_W), H = MAX(Apxw.Height, PV_H);
    PSURFACE big = GdiCreateSurface(W, H);
    if (!big) return;
    if (!Preview) Preview = GdiCreateSurface(PV_W, PV_H);
    if (!Preview) { GdiFreeSurface(big); return; }
    LogonPreviewBack(&PendBack);
    LogonPreviewLock(ShowLock);
    LogonPaintPreview(big, W, H, PendBox, ShLoginScreenStyle());
    LogonPreviewLock(FALSE);
    LogonPreviewBack(NULL);
    for (LONG y = 0; y < PV_H; y++) {
        LONG y0 = y * H / PV_H, y1 = MAX((y + 1) * H / PV_H, y0 + 1);
        for (LONG x = 0; x < PV_W; x++) {
            LONG x0 = x * W / PV_W, x1 = MAX((x + 1) * W / PV_W, x0 + 1);
            ULONG r = 0, g = 0, b = 0, n = 0;
            for (LONG yy = y0; yy < y1; yy++)
                for (LONG xx = x0; xx < x1; xx++) {
                    ULONG c = big->Bits[yy * big->Stride + xx];
                    r += GetR(c); g += GetG(c); b += GetB(c); n++;
                }
            Preview->Bits[y * Preview->Stride + x] = RGB(r / n, g / n, b / n);
        }
    }
    GdiFreeSurface(big);
    PreviewValid = TRUE;
}

static VOID RadioDot(PSURFACE s, LONG x, LONG y, BOOLEAN On, BOOLEAN Hot)
{
    RECT r = MakeRect(x, y, 14, 14);
    GdiRoundRect(s, r, 7, Hot ? RGB(232, 244, 255) : RGB(255, 255, 255), Hot ? RGB(214, 234, 252) : RGB(244, 244, 244));
    GdiRoundFrame(s, r, 7, Hot ? ShColors.SelBorder : RGB(120, 128, 138));
    if (On) GdiRoundRect(s, MakeRect(x + 4, y + 4, 6, 6), 3, ShColors.Accent, ShColors.Accent);
}

static VOID SectionTitle(PSURFACE s, LONG x, LONG y, LONG Right, PCSTR Text)
{
    FontDraw(s, Apxw.FontUiBold, x, y, Text, RGB(40, 52, 68));
    LONG w = FontMeasure(Apxw.FontUiBold, Text);
    GdiFillRect(s, MakeRect(x + w + 8, y - 5, Right - x - w - 8, 1), RGB(214, 224, 236));
}

/* the picture's file name, without its folder */
static VOID PictureName(PCHAR Out, ULONG Size)
{
    PCWSTR p = PendBack.Path, slash = p;
    for (; *p; p++) if (*p == L'\\' || *p == L'/') slash = p + 1;
    ULONG k = 0;
    for (; slash[k] && k < Size - 1; k++) Out[k] = slash[k] < 128 ? (CHAR)slash[k] : '?';
    Out[k] = 0;
}

static VOID PaintBack(PSHWINDOW w, PSURFACE s, RECT c)
{
    LONG x = c.left + 24, top = BackTop(c), right = c.left + LEFT_W;
    SectionTitle(s, x, top + 8, right, "Background");
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) {
        CHAR t[96];
        _snprintf(t, sizeof(t), "Not part of %s.", ShEditionName());
        FontDrawFit(s, Apxw.FontSmall, x, top + 32, t, RGB(150, 156, 166), right - x);
        return;
    }
    BOOLEAN on = BackUsable();
    ULONG grey = RGB(150, 156, 166), ink = on ? RGB(20, 20, 20) : grey;
    if (!on) {
        CHAR t[128];
        if (PendBox) strcpy(t, "The Login Box has its own plain background.");
        else _snprintf(t, sizeof(t), "For the Fluent, Metro and Metro 2015 login screens (yours is %s).", ShScreenStyleNames[ShLoginScreenStyle()]);
        FontDrawFit(s, Apxw.FontSmall, x, top + 26, t, RGB(170, 110, 30), right - x);
    }
    static PCSTR const names[3] = { "The screen's own design", "A picture", "A solid colour" };
    for (int id = LS_DESIGN; id <= LS_COLOR; id++) {
        RECT r = BackRadio(c, id);
        BOOLEAN sel = PendBack.Kind == (ULONG)(id - LS_DESIGN);
        RadioDot(s, r.left, r.top + 2, sel, on && w->Hot == id);
        FontDraw(s, sel && on ? Apxw.FontUiBold : Apxw.FontUi, r.left + 22, r.top + 14, names[id - LS_DESIGN], ink);
    }
    /* the picture: Browse, and its name */
    RECT b = BrowseRect(c);
    ShDrawFlatButton(s, b, "Browse...", on && w->Hot == LS_BROWSE, w->Pressed == LS_BROWSE, on);
    CHAR nm[96];
    PictureName(nm, sizeof(nm));
    FontDrawFit(s, Apxw.FontSmall, b.right + 10, b.top + 17, nm[0] ? nm : "No picture chosen", nm[0] && on ? RGB(60, 70, 84) : grey, right - b.right - 10);
    /* the colours */
    for (int i = 0; i < SWATCHES; i++) {
        RECT r = SwatchRect(c, i);
        BOOLEAN sel = PendBack.Kind == LBACK_COLOR && (PendBack.Color & 0xFFFFFF) == (Swatches[i] & 0xFFFFFF);
        if (on && (sel || w->Hot == LS_SWATCH + i)) ShDrawSelection(s, InflateRectR(r, 3), sel, w->Hot == LS_SWATCH + i);
        GdiFillRect(s, r, on ? Swatches[i] : ShMix(Swatches[i], RGB(240, 240, 240), 170));
        GdiRoundFrame(s, r, 0, ARGB(110, 0, 0, 0));
    }
    /* the two options */
    static PCSTR const opts[2] = { "Blur the picture behind the accounts", "Show it on the lock screen too" };
    for (int id = LS_BLUR; id <= LS_LOCK; id++) {
        RECT r = CheckRect(c, id);
        BOOLEAN usable = on && PendBack.Kind != LBACK_DESIGN && (id == LS_LOCK || PendBack.Kind == LBACK_PICTURE);
        ShDrawCheckbox(s, r.left, r.top + 2, id == LS_BLUR ? PendBack.Blur : PendBack.Lock, usable && w->Hot == id);
        FontDraw(s, Apxw.FontUi, r.left + 22, r.top + 14, opts[id - LS_BLUR], usable ? RGB(20, 20, 20) : grey);
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 30, "Choose how ApexOS 2003 asks you to log on", ShColors.Heading);
    FontDrawFit(s, Apxw.FontUi, c.left + 24, c.top + 52, "This is for everyone who uses this computer.", RGB(96, 110, 126), c.right - c.left - 48);
    static PCSTR const name[2] = { "Login Screen", "Login Box" };
    static PCSTR const desc[2] = { "The Welcome screen: click your picture, then type your password",
                                   "A plain screen and a box where you type your user name and password, like Windows 2000" };
    BOOLEAN server = ShEditionHas(FEAT_PLAIN_SCREENS);
    for (int i = 0; i < 2; i++) {
        RECT r = Radio(c, LS_SCREEN + i);
        BOOLEAN on = PendBox == (i == 1), hot = w->Hot == LS_SCREEN + i;
        if (server && i == 0) {                     /* Server has only the box */
            RadioDot(s, r.left, r.top + 4, FALSE, FALSE);
            FontDraw(s, Apxw.FontUi, r.left + 24, r.top + 16, name[i], RGB(150, 156, 166));
            CHAR t[96];
            _snprintf(t, sizeof(t), "Not part of %s: it always uses the Login Box.", ShEditionName());
            FontDrawFit(s, Apxw.FontSmall, r.left + 24, r.top + 34, t, RGB(150, 156, 166), r.right - r.left - 24);
            continue;
        }
        RadioDot(s, r.left, r.top + 4, on, hot);
        FontDraw(s, on ? Apxw.FontUiBold : Apxw.FontUi, r.left + 24, r.top + 16, name[i], RGB(20, 20, 20));
        FontDrawFit(s, Apxw.FontSmall, r.left + 24, r.top + 34, desc[i], RGB(100, 110, 122), r.right - r.left - 24);
    }
    PaintBack(w, s, c);
    BuildPreview();
    RECT p = PreviewRect(c);
    /* the preview on a little monitor */
    GdiRoundRect(s, InflateRectR(p, 8), 6, RGB(60, 64, 72), RGB(30, 32, 38));
    if (Preview) GdiBlit(s, p.left, p.top, Preview);
    GdiFillRect(s, MakeRect((p.left + p.right) / 2 - 30, p.bottom + 8, 60, 10), RGB(70, 74, 82));
    GdiFillRect(s, MakeRect((p.left + p.right) / 2 - 50, p.bottom + 18, 100, 4), RGB(90, 94, 102));
    /* which screen the preview shows (the lock screen only comes with these looks) */
    if (BackUsable()) {
        static PCSTR const show[2] = { "Sign-in screen", "Lock screen" };
        for (int id = LS_SHOWSIGN; id <= LS_SHOWLOCK; id++) {
            RECT r = ShowRect(c, id);
            BOOLEAN sel = ShowLock == (id == LS_SHOWLOCK);
            GdiFillRect(s, r, sel ? ShColors.Accent : w->Hot == id ? RGB(228, 236, 246) : RGB(240, 242, 246));
            GdiRoundFrame(s, r, 0, sel ? ShColors.Accent : RGB(200, 206, 214));
            LONG tw = FontMeasure(Apxw.FontUi, show[id - LS_SHOWSIGN]);
            FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, r.top + 18, show[id - LS_SHOWSIGN], sel ? RGB(255, 255, 255) : RGB(40, 52, 68));
        }
    }
    RECT f = { c.left, c.bottom - 50, c.right, c.bottom };
    GdiFillRect(s, f, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(223, 223, 223));
    ShDrawButton(s, Button(c, LS_OK), "OK", w->Hot == LS_OK, w->Pressed == LS_OK);
    ShDrawButton(s, Button(c, LS_CANCEL), "Cancel", w->Hot == LS_CANCEL, w->Pressed == LS_CANCEL);
    ShDrawFlatButton(s, Button(c, LS_APPLY), "Apply", w->Hot == LS_APPLY, w->Pressed == LS_APPLY, Dirty);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = ShEditionHas(FEAT_PLAIN_SCREENS) ? LS_BOX : LS_SCREEN; id <= LS_BOX; id++) { r = Radio(c, id); if (PtInRect(&r, x, y)) return id; }
    if (BackUsable()) {
        for (int id = LS_DESIGN; id <= LS_COLOR; id++) { r = BackRadio(c, id); if (PtInRect(&r, x, y)) return id; }
        r = BrowseRect(c);
        if (PtInRect(&r, x, y)) return LS_BROWSE;
        for (int i = 0; i < SWATCHES; i++) { r = SwatchRect(c, i); if (PtInRect(&r, x, y)) return LS_SWATCH + i; }
        if (PendBack.Kind == LBACK_PICTURE) { r = CheckRect(c, LS_BLUR); if (PtInRect(&r, x, y)) return LS_BLUR; }
        if (PendBack.Kind != LBACK_DESIGN) { r = CheckRect(c, LS_LOCK); if (PtInRect(&r, x, y)) return LS_LOCK; }
        for (int id = LS_SHOWSIGN; id <= LS_SHOWLOCK; id++) { r = ShowRect(c, id); if (PtInRect(&r, x, y)) return id; }
    }
    for (int id = LS_OK; id <= LS_APPLY; id++) { r = Button(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID Changed(VOID) { Dirty = TRUE; PreviewValid = FALSE; }

/* a chosen picture becomes C:\ApexOS\logonpic.<its extension>, readable before anyone logs on */
static BOOLEAN CopyPicture(VOID)
{
    PCWSTR p = PendBack.Path, dot = NULL;
    for (; *p; p++) { if (*p == L'.') dot = p; else if (*p == L'\\') dot = NULL; }
    WCHAR dest[64] = L"C:\\ApexOS\\logonpic";
    if (dot && wcslen(dot) <= 5) wcscat(dest, dot);
    if (!_wcsicmp(dest, PendBack.Path)) return TRUE;
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(PendBack.Path, &d, &n))) return FALSE;
    NTSTATUS st = IoWriteWholeFile(dest, d, n);
    ExFreePool(d);
    if (!NT_SUCCESS(st)) return FALSE;
    wcscpy(PendBack.Path, dest);
    return TRUE;
}

static BOOLEAN Save(VOID)
{
    if (!ShIsAdmin()) {
        ShErrorBox(&LogonStyleWindow, "Login Screen", "Only an administrator can change how ApexOS 2003 asks you to log on.");
        return FALSE;
    }
    if (PendBack.Kind == LBACK_PICTURE && !CopyPicture()) {
        ShErrorBox(&LogonStyleWindow, "Login Screen", "The picture couldn't be copied to drive C:.");
        return FALSE;
    }
    NTSTATUS st = ShSetLogonBoxStyle(PendBox);
    if (NT_SUCCESS(st) && !ShEditionHas(FEAT_PLAIN_SCREENS)) st = ShSetLogonBack(&PendBack);
    if (!NT_SUCCESS(st)) {
        ShErrorBox(&LogonStyleWindow, "Login Screen", "The setting couldn't be saved: drive C: isn't available.");
        return FALSE;
    }
    LogonReloadBack();
    Dirty = FALSE;
    return TRUE;
}

static VOID BrowseDone(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    PVOID data;
    ULONG size;
    LONG pw, ph;
    BOOLEAN ok = NT_SUCCESS(IoReadWholeFile(Path, &data, &size));
    if (ok) { ok = ImgBitmapSize(data, size, &pw, &ph); ExFreePool(data); }
    if (!ok) {
        ShErrorBox(&LogonStyleWindow, "Login Screen", "ApexOS 2003 can't show this picture.\n\nPictures must be BMP, PNG, JPG or GIF files.");
        return;
    }
    wcsncpy(PendBack.Path, Path, ARRAYSIZE(PendBack.Path) - 1);
    PendBack.Path[ARRAYSIZE(PendBack.Path) - 1] = 0;
    PendBack.Kind = LBACK_PICTURE;
    Changed();
    ShInvalidateWindow(&LogonStyleWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == LS_SCREEN || id == LS_BOX) {
        BOOLEAN box = id == LS_BOX;
        if (box != PendBox) { PendBox = box; if (box) ShowLock = FALSE; Changed(); }
    } else if (id == LS_DESIGN || id == LS_COLOR) {
        ULONG k = id == LS_DESIGN ? LBACK_DESIGN : LBACK_COLOR;
        if (PendBack.Kind != k) { PendBack.Kind = k; Changed(); }
    } else if (id == LS_PICTURE) {
        if (!PendBack.Path[0]) { Click(w, LS_BROWSE, 0, 0, FALSE); return; }
        if (PendBack.Kind != LBACK_PICTURE) { PendBack.Kind = LBACK_PICTURE; Changed(); }
    } else if (id == LS_BROWSE) {
        ShFileDialogEx(w, FALSE, "Choose a picture for the login screen", L"\\SystemRoot\\WEB", NULL, NULL,
                       "Pictures (BMP, PNG, JPG or GIF)", BrowseDone, NULL);
        return;
    } else if (id >= LS_SWATCH && id < LS_SWATCH_END) {
        PendBack.Kind = LBACK_COLOR;
        PendBack.Color = Swatches[id - LS_SWATCH];
        Changed();
    } else if (id == LS_BLUR) { PendBack.Blur = !PendBack.Blur; Changed(); }
    else if (id == LS_LOCK) { PendBack.Lock = !PendBack.Lock; if (!PendBack.Lock) ShowLock = FALSE; Changed(); PreviewValid = FALSE; }
    else if (id == LS_SHOWSIGN || id == LS_SHOWLOCK) { ShowLock = id == LS_SHOWLOCK; PreviewValid = FALSE; }
    else if (id == LS_OK) {
        if (!Dirty || Save()) { ShCloseWindow(w); return; }
    } else if (id == LS_CANCEL) {
        ShCloseWindow(w);
        return;
    } else if (id == LS_APPLY && Dirty) Save();
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { ShCloseWindow(w); return; }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { BOOLEAN box = k->Code == 0x50 || ShEditionHas(FEAT_PLAIN_SCREENS); if (box != PendBox) { PendBox = box; Changed(); } }
    else if (k->Code == 0x1C) { Click(w, LS_OK, 0, 0, FALSE); return; }
    else return;
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    PendBox = ShLogonBoxStyle();
    ShGetLogonBack(&PendBack);
    ShowLock = FALSE;
    Dirty = FALSE;
    PreviewValid = FALSE;                       /* the accounts or the screen may have changed */
}

VOID LogonStyleInitialize(VOID)
{
    SHWINDOW *w = &LogonStyleWindow;
    w->Title = "Login Screen";
    w->Icon = ShIcons.Users;
    w->Rect = MakeRect(120, 40, LEFT_W + 32 + PV_W + 32 + 2 * FRAME, 196 + 240 + 50 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Opened = Opened;
}
