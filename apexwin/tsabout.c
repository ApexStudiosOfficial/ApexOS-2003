/*
 * tsabout.c - About Apex Thundershock: each version's own About box, dressed for its year
 *
 *   1.0 (1999, Apex99)        a grey dialog under a navy banner with the wordmark; Version, Cipher Strength, Product ID
 *   2.0 (2003, ApexOS 2003)   a white banner over the warm beige face, the rounded plastic OK button; Update Versions
 *   3.0 (2008, ApexOS 2008)   a glossy blue banner with the wordmark lit up, a glass OK button
 *   4.0 (2011, ApexOS 2011)   white and calm: the big logo, the name in a light large type, a soft gradient button
 *   5.0 (2012, ApexOS 2012)   flat white, "Install new versions automatically", a square flat button
 *   6.0 (2013, ApexOS Touch)  a flat band of blue across the top with the name in white, flat buttons
 *   7.0 (2015, ApexOS 15)     plain and left-aligned like an app's About page: links, the rendering engine
 *   8.0 (2026, Apex26)        a rounded card: "Apex Thundershock is up to date" with a green check, an accent button
 *
 * The same file in every ApexOS that has Thundershock; each one's browser asks for its own version (in Apex26,
 * the version whose look the browser wears - the Anniversary Pack can dress it as an older one).
 */
#include "shell.h"

static SHWINDOW AboutWin;
static int Era = 8;
static BOOLEAN AutoUpdate = TRUE;
enum { TA_OK = EL_FIRST, TA_CHECK, TA_LINK1, TA_LINK2 };

typedef struct { PCSTR Version, Year, Line1, Line2, Line3; LONG W, H; } TS_ERA_INFO;
static const TS_ERA_INFO Info[9] = {
    { 0 },
    { "1.0.1999.0412", "1999", "Cipher Strength: 56-bit", "Product ID: 26499-APX-1999-0412", "Based on the Apex Browser of Apex97.", 420, 318 },
    { "2.0.2003.1022", "2003", "Cipher Strength: 128-bit", "Product ID: 26499-APX-2003-1022", "Update Versions: SP1;", 430, 336 },
    { "3.0.2008.0130", "2008", "Cipher Strength: 256-bit", "Product ID: 26499-APX-2008-0130", "Update Versions: 0", 470, 352 },
    { "4.0.2011.0314", "2011", "Update Versions: 4.0.1", "Product ID: 26499-APX-2011-0314", "", 470, 330 },
    { "5.0.2012.0926", "2012", "Update Versions: 5.0.1", "Product ID: 26499-APX-2012-0926", "", 470, 318 },
    { "6.0.2013.1017", "2013", "Update Versions: 6.0.2", "Product ID: 26499-APX-2013-1017", "", 480, 326 },
    { "7.0.2015.0729", "2015", "ThunderHTML 12.2015", "", "", 460, 330 },
    { "8.0.2026.1225", "2026", "", "", "", 480, 300 },
};

static RECT OkRect(RECT c)
{
    LONG w = Era >= 8 ? 96 : Era >= 5 ? 84 : 75, h = Era >= 8 ? 32 : Era >= 5 ? 26 : 23;
    return MakeRect(c.right - 14 - w, c.bottom - 14 - h, w, h);
}
static RECT CheckRect(RECT c) { return MakeRect(c.left + 24, c.bottom - 40, 260, 18); }
static RECT Link1(RECT c) { return MakeRect(c.left + 24, c.bottom - 76, 110, 18); }
static RECT Link2(RECT c) { return MakeRect(c.left + 144, c.bottom - 76, 130, 18); }

static VOID Logo(PSURFACE s, LONG x, LONG y, LONG size)
{
    if (ShIcons.Browser) GdiDrawImageScaled(s, ShIcons.Browser, MakeRect(x, y, size, size), 255);
    else if (ShIcons.Browser16) GdiDrawImageScaled(s, ShIcons.Browser16, MakeRect(x, y, size, size), 255);
}

/* a bolt of lightning, the browser's mark, drawn with lines (for the banners) */
static VOID Bolt(PSURFACE s, LONG x, LONG y, LONG h, ULONG c)
{
    static const LONG px[] = { 6, 0, 5, 3, 10, 5, 7 }, py[] = { 0, 9, 9, 18, 6, 6, 0 };
    for (int i = 0; i + 1 < 7; i++)
        for (int t = -1; t <= 1; t++)
            GdiLine(s, x + px[i] * h / 18 + t, y + py[i] * h / 18, x + px[i + 1] * h / 18 + t, y + py[i + 1] * h / 18, c);
}

/* each era's push button */
static VOID Button(PSURFACE s, RECT r, PCSTR t, BOOLEAN Pressed, BOOLEAN Default)
{
    LONG tw = FontMeasure(Apxw.FontUi, t), tx = (r.left + r.right - tw) / 2 + (Pressed ? 1 : 0), ty = (r.top + r.bottom) / 2 + 5 + (Pressed ? 1 : 0);
    ULONG ink = RGB(0, 0, 0);
    switch (Era) {
    case 1:
        GdiFillRect(s, r, RGB(212, 208, 200));
        if (Default) { GdiRoundFrame(s, r, 0, RGB(0, 0, 0)); r = InflateRectR(r, -1); }
        if (Pressed) GdiRoundFrame(s, r, 0, RGB(128, 128, 128));
        else {
            GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), RGB(64, 64, 64));
            GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), RGB(64, 64, 64));
            GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, r.right - r.left - 2, 1), RGB(128, 128, 128));
            GdiFillRect(s, MakeRect(r.right - 2, r.top + 1, 1, r.bottom - r.top - 2), RGB(128, 128, 128));
        }
        break;
    case 2:
        GdiRoundRect(s, r, 3, Pressed ? RGB(226, 223, 210) : RGB(255, 255, 255), Pressed ? RGB(240, 238, 228) : RGB(236, 233, 216));
        GdiRoundFrame(s, r, 3, RGB(0, 60, 116));
        if (Default && !Pressed) GdiRoundFrame(s, InflateRectR(r, -1), 2, RGB(155, 190, 245));
        break;
    case 3: case 4:
        GdiRoundRect(s, r, 3, Pressed ? RGB(229, 244, 252) : RGB(242, 242, 242), Pressed ? RGB(152, 209, 239) : RGB(207, 207, 207));
        GdiFillRect(s, MakeRect(r.left + 2, r.top + 2, r.right - r.left - 4, (r.bottom - r.top) / 2 - 2), ARGB(110, 255, 255, 255));
        GdiRoundFrame(s, r, 3, Default ? RGB(60, 127, 177) : RGB(112, 112, 112));
        break;
    case 5: case 6: case 7:
        GdiFillRect(s, r, Pressed ? RGB(204, 228, 247) : RGB(225, 225, 225));
        GdiRoundFrame(s, r, 0, Default ? RGB(0, 120, 215) : RGB(173, 173, 173));
        if (Default && Era == 7) GdiRoundFrame(s, InflateRectR(r, -1), 0, RGB(0, 120, 215));
        break;
    default: {
        ULONG acc = ShDark ? RGB(96, 205, 255) : RGB(0, 95, 184);
        GdiRoundRect(s, r, 5, Pressed ? ShMix(acc, RGB(0, 0, 0), 40) : acc, Pressed ? ShMix(acc, RGB(0, 0, 0), 40) : acc);
        ink = ShDark ? RGB(0, 0, 0) : RGB(255, 255, 255);
        break;
    }
    }
    FontDraw(s, Apxw.FontUi, tx, ty, t, ink);
}

static VOID CheckBox(PSURFACE s, RECT r, PCSTR t, BOOLEAN On, ULONG Ink)
{
    RECT b = MakeRect(r.left, r.top + 2, 13, 13);
    GdiFillRect(s, b, RGB(255, 255, 255));
    GdiRoundFrame(s, b, 0, Era >= 5 ? RGB(51, 51, 51) : RGB(28, 81, 128));
    if (On) for (int i = 0; i < 3; i++) { GdiLine(s, b.left + 3, b.top + 6 + i - 1, b.left + 5, b.top + 8 + i - 1, RGB(0, 0, 0)); GdiLine(s, b.left + 5, b.top + 8 + i - 1, b.left + 10, b.top + 3 + i - 1, RGB(0, 0, 0)); }
    FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 13, t, Ink);
}

static VOID Lines(PSURFACE s, LONG x, LONG y, ULONG Ink, PCSTR a, PCSTR b, PCSTR c, PCSTR d)
{
    PCSTR l[4] = { a, b, c, d };
    for (int i = 0; i < 4; i++) if (l[i] && l[i][0]) { FontDraw(s, Apxw.FontUi, x, y, l[i], Ink); y += 19; }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    const TS_ERA_INFO *e = &Info[Era];
    CHAR ver[64], copy[64];
    _snprintf(ver, sizeof(ver), "Version: %s", e->Version);
    _snprintf(copy, sizeof(copy), "Copyright (C) %s ApexSoft. All rights reserved.", e->Year);
    LONG W = c.right - c.left;
    switch (Era) {
    case 1: {                                               /* 1999 */
        GdiFillRect(s, c, RGB(212, 208, 200));
        RECT bn = MakeRect(c.left, c.top, W, 96);
        GdiGradientRect(s, bn, RGB(10, 36, 106), RGB(58, 110, 165));
        for (int i = 0; i < 40; i++) {                     /* a few stars (none behind the version) */
            LONG sx = bn.right - 150 + (i * 37) % 140, sy = bn.top + 8 + (i * 53) % 80;
            if (sx > bn.right - 64 && sy > bn.top + 66) continue;
            GdiFillRect(s, MakeRect(sx, sy, 2, 2), ARGB(140, 255, 255, 255));
        }
        Bolt(s, bn.left + 22, bn.top + 18, 58, RGB(255, 220, 60));
        FontDraw(s, Apxw.FontUiBold, bn.left + 74, bn.top + 36, "Apex", RGB(200, 215, 240));
        FontDraw(s, Apxw.FontDisplay, bn.left + 72, bn.top + 68, "Thundershock", RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUiBold, bn.right - 56, bn.top + 84, "1.0", RGB(255, 220, 60));
        GdiFillRect(s, MakeRect(c.left, bn.bottom, W, 1), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(c.left, bn.bottom + 1, W, 1), RGB(255, 255, 255));
        Lines(s, c.left + 20, bn.bottom + 26, RGB(0, 0, 0), ver, e->Line1, e->Line2, e->Line3);
        FontDraw(s, Apxw.FontUi, c.left + 20, bn.bottom + 118, copy, RGB(0, 0, 0));
        break;
    }
    case 2: {                                               /* 2003 */
        GdiFillRect(s, c, RGB(236, 233, 216));
        RECT bn = MakeRect(c.left, c.top, W, 92);
        GdiFillRect(s, bn, RGB(255, 255, 255));
        GdiGradientRect(s, MakeRect(bn.left, bn.bottom - 6, W, 6), RGB(90, 140, 220), RGB(20, 70, 170));
        Logo(s, bn.left + 20, bn.top + 16, 56);
        FontDraw(s, Apxw.FontUiBold, bn.left + 90, bn.top + 34, "Apex", RGB(60, 100, 170));
        FontDraw(s, Apxw.FontDisplay, bn.left + 88, bn.top + 66, "Thundershock", RGB(20, 50, 120));
        FontDraw(s, Apxw.FontDisplay, bn.right - 62, bn.top + 66, "2", RGB(240, 140, 30));
        Lines(s, c.left + 22, bn.bottom + 28, RGB(0, 0, 0), ver, e->Line1, e->Line2, e->Line3);
        FontDraw(s, Apxw.FontUi, c.left + 22, bn.bottom + 122, copy, RGB(0, 0, 0));
        break;
    }
    case 3: {                                               /* 2008 */
        GdiFillRect(s, c, RGB(255, 255, 255));
        RECT bn = MakeRect(c.left, c.top, W, 110);
        GdiGradientRect(s, bn, RGB(28, 104, 176), RGB(10, 44, 98));
        GdiGradientRect(s, MakeRect(bn.left, bn.top, W, 44), ARGB(110, 255, 255, 255), ARGB(20, 255, 255, 255));
        GdiSoftGlow(s, bn.left + 60, bn.top + 56, 70, ARGB(120, 120, 210, 255));
        Logo(s, bn.left + 26, bn.top + 22, 64);
        FontDraw(s, Apxw.FontDisplay, bn.left + 108, bn.top + 62, "Apex Thundershock 3", RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUi, bn.left + 110, bn.top + 86, "Browse with the lights on", RGB(190, 220, 250));
        Lines(s, c.left + 26, bn.bottom + 30, RGB(30, 30, 30), ver, e->Line1, e->Line2, e->Line3);
        FontDraw(s, Apxw.FontUi, c.left + 26, bn.bottom + 124, copy, RGB(30, 30, 30));
        GdiFillRect(s, MakeRect(c.left, c.bottom - 50, W, 50), RGB(240, 240, 240));
        GdiFillRect(s, MakeRect(c.left, c.bottom - 50, W, 1), RGB(223, 223, 223));
        break;
    }
    case 4: {                                               /* 2011 */
        GdiFillRect(s, c, RGB(255, 255, 255));
        Logo(s, c.left + 28, c.top + 26, 72);
        FontDraw(s, Apxw.FontUi, c.left + 118, c.top + 46, "Apex", RGB(90, 90, 90));
        FontDraw(s, Apxw.FontDisplay, c.left + 116, c.top + 80, "Thundershock 4", RGB(30, 110, 200));
        GdiFillRect(s, MakeRect(c.left + 28, c.top + 118, W - 56, 1), RGB(220, 220, 220));
        Lines(s, c.left + 28, c.top + 146, RGB(40, 40, 40), ver, e->Line1, e->Line2, NULL);
        FontDraw(s, Apxw.FontUi, c.left + 28, c.top + 218, copy, RGB(40, 40, 40));
        GdiFillRect(s, MakeRect(c.left, c.bottom - 50, W, 50), RGB(240, 240, 240));
        break;
    }
    case 5: case 6: {                                       /* 2012, 2013 */
        GdiFillRect(s, c, RGB(255, 255, 255));
        LONG top = c.top;
        if (Era == 6) {
            RECT bn = MakeRect(c.left, c.top, W, 96);
            GdiFillRect(s, bn, RGB(0, 114, 198));
            Logo(s, bn.left + 24, bn.top + 20, 56);
            FontDraw(s, Apxw.FontDisplay, bn.left + 96, bn.top + 60, "Apex Thundershock 6", RGB(255, 255, 255));
            top = bn.bottom - 10;
        } else {
            Logo(s, c.left + 26, c.top + 24, 60);
            FontDraw(s, Apxw.FontDisplay, c.left + 102, c.top + 66, "Apex Thundershock 5", RGB(29, 98, 178));
            top = c.top + 100;
        }
        Lines(s, c.left + 26, top + 36, RGB(0, 0, 0), ver, e->Line1, e->Line2, NULL);
        FontDraw(s, Apxw.FontUi, c.left + 26, top + 106, copy, RGB(0, 0, 0));
        CheckBox(s, CheckRect(c), "Install new versions automatically", AutoUpdate, RGB(0, 0, 0));
        break;
    }
    case 7: {                                               /* 2015 */
        GdiFillRect(s, c, RGB(255, 255, 255));
        Logo(s, c.left + 24, c.top + 24, 40);
        FontDraw(s, Apxw.FontUiBold, c.left + 76, c.top + 42, "Apex Thundershock", RGB(0, 0, 0));
        FontDraw(s, Apxw.FontUi, c.left + 76, c.top + 60, "ApexSoft", RGB(110, 110, 110));
        GdiFillRect(s, MakeRect(c.left + 24, c.top + 84, W - 48, 1), RGB(230, 230, 230));
        FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 112, "About this app", RGB(0, 0, 0));
        CHAR v[64]; _snprintf(v, sizeof(v), "Apex Thundershock %s", e->Version);
        FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 136, v, RGB(0, 0, 0));
        CHAR r[64]; _snprintf(r, sizeof(r), "Rendering engine: %s", e->Line1);
        FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 156, r, RGB(0, 0, 0));
        FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 176, "\xC2\xA9 2015 ApexSoft", RGB(0, 0, 0));
        RECT l1 = Link1(c), l2 = Link2(c);
        FontDraw(s, Apxw.FontUi, l1.left, l1.top + 13, "Terms of use", w->Hot == TA_LINK1 ? RGB(0, 90, 158) : RGB(0, 120, 215));
        FontDraw(s, Apxw.FontUi, l2.left, l2.top + 13, "Privacy statement", w->Hot == TA_LINK2 ? RGB(0, 90, 158) : RGB(0, 120, 215));
        break;
    }
    default: {                                              /* 2026 */
        ULONG bg = ShDark ? RGB(32, 32, 32) : RGB(243, 243, 243), card = ShDark ? RGB(43, 43, 43) : RGB(255, 255, 255);
        ULONG ink = ShDark ? RGB(255, 255, 255) : RGB(26, 26, 26), soft = ShDark ? RGB(200, 200, 200) : RGB(96, 96, 96);
        GdiFillRect(s, c, bg);
        RECT cd = MakeRect(c.left + 16, c.top + 16, W - 32, 214);
        GdiRoundRect(s, cd, 8, card, card);
        GdiRoundFrame(s, cd, 8, ShDark ? RGB(60, 60, 60) : RGB(229, 229, 229));
        GdiSoftGlow(s, cd.left + 52, cd.top + 54, 46, ShDark ? ARGB(70, 96, 205, 255) : ARGB(60, 0, 120, 215));
        Logo(s, cd.left + 24, cd.top + 24, 56);
        FontDraw(s, Apxw.FontDisplay, cd.left + 96, cd.top + 52, "Apex Thundershock", ink);
        CHAR v[96]; _snprintf(v, sizeof(v), "Version %s (Official build) (64-bit)", e->Version);
        FontDraw(s, Apxw.FontUi, cd.left + 98, cd.top + 76, v, soft);
        RECT st = MakeRect(cd.left + 24, cd.top + 108, cd.right - cd.left - 48, 44);
        GdiRoundRect(s, st, 6, ShDark ? RGB(50, 50, 50) : RGB(249, 249, 249), ShDark ? RGB(50, 50, 50) : RGB(249, 249, 249));
        GdiRoundRect(s, MakeRect(st.left + 12, st.top + 12, 20, 20), 10, RGB(15, 123, 15), RGB(15, 123, 15));
        GdiLine(s, st.left + 17, st.top + 22, st.left + 21, st.top + 26, RGB(255, 255, 255)); GdiLine(s, st.left + 21, st.top + 26, st.left + 28, st.top + 17, RGB(255, 255, 255));
        GdiLine(s, st.left + 17, st.top + 23, st.left + 21, st.top + 27, RGB(255, 255, 255)); GdiLine(s, st.left + 21, st.top + 27, st.left + 28, st.top + 18, RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUiBold, st.left + 44, st.top + 27, "Apex Thundershock is up to date", ink);
        FontDraw(s, Apxw.FontUi, cd.left + 24, cd.top + 178, "\xC2\xA9 2026 ApexSoft. All rights reserved.", soft);
        FontDraw(s, Apxw.FontSmall, cd.left + 24, cd.top + 198, "Made with tabs, flex and grid, JavaScript and TLS 1.2", soft);
        break;
    }
    }
    Button(s, OkRect(c), "OK", w->Pressed == TA_OK, TRUE);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = OkRect(c);
    if (PtInRect(&r, x, y)) return TA_OK;
    if (Era == 5 || Era == 6) { r = CheckRect(c); if (PtInRect(&r, x, y)) return TA_CHECK; }
    if (Era == 7) { r = Link1(c); if (PtInRect(&r, x, y)) return TA_LINK1; r = Link2(c); if (PtInRect(&r, x, y)) return TA_LINK2; }
    return 0;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == TA_OK) ShCloseWindow(w);
    else if (id == TA_CHECK) { AutoUpdate = !AutoUpdate; ShInvalidateWindow(w); }
    else if (id == TA_LINK1 || id == TA_LINK2) {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(w, "Apex Thundershock", id == TA_LINK1 ? "Apex Thundershock is free to use, share and enjoy, as part of ApexOS." :
                     "Apex Thundershock keeps your history, cookies and passwords on this computer only. Nothing is sent anywhere.",
                     MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    }
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ch == '\n' || k->Code == 0x01) ShCloseWindow(w);
}

VOID TsShowAbout(PSHWINDOW Owner, int Version)
{
    UNREFERENCED_PARAMETER(Owner);
    static BOOLEAN registered;
    SHWINDOW *w = &AboutWin;
    Era = Version < 1 || Version > 8 ? 8 : Version;
    if (!registered) {
        w->Title = "About Apex Thundershock";
        w->Icon = ShIcons.Browser16;
        w->Dialog = TRUE;
        w->FixedSize = TRUE;
        w->Paint = Paint; w->HitTest = HitTest; w->Click = Click; w->Key = Key;
        w->Rect = MakeRect(0, 0, 400, 300);
        ShRegisterWindow(w);
        registered = TRUE;
    }
    if (w->Open) ShCloseWindow(w);
    RECT wa = ShWorkArea();
    LONG ww = Info[Era].W + 2 * FRAME, wh = Info[Era].H + TITLE_H + FRAME;
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh);
    ShOpenWindow(w);
}
