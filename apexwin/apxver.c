/*
 * apxver.c - About Apex99 (apxver, or winver): Windows 2000's About box. The banner across the top, then
 * the version, "Copyright (C) 1983-2003 ApexSoft", who this copy is licensed to (Setup's name and
 * organization) and the memory.
 */
#include "shell.h"

SHWINDOW ApxVerWindow;
enum { AV_OK = EL_FIRST };

#ifdef __x86_64__
#define ARCH_TEXT "x86-64 (64-bit)"
#else
#define ARCH_TEXT "x86 (32-bit)"
#endif

static RECT OkRect(RECT c) { return MakeRect(c.right - 12 - 75, c.bottom - 33, 75, 23); }

/* Windows 2000's About box: the banner across the top (Apex99's own: the mark, "ApexSoft" and "ApexOS 2003"), an
   etched line, then the version, the copyright, who it's licensed to and the memory, with the computer's icon */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, ShY2kFace);
    RECT bn = MakeRect(c.left, c.top, c.right - c.left, 72);
    GdiGradientRect(s, bn, RGB(255, 255, 255), RGB(226, 232, 242));
    PAPXIMAGE logo = Apxw.Logo ? Apxw.Logo : Apxw.Orb;
    GdiDrawImageScaled(s, logo, MakeRect(bn.left + 22, bn.top + 10, 52, 52), 255);
    FontDraw(s, Apxw.FontUiBold, bn.left + 88, bn.top + 22, "ApexSoft", RGB(70, 90, 140));
    FontDraw(s, Apxw.FontDisplay, bn.left + 86, bn.top + 54, "ApexOS 2003", RGB(10, 36, 106));
    GdiFillRect(s, MakeRect(bn.left, bn.bottom - 3, bn.right - bn.left, 3), RGB(10, 36, 106));

    LONG x = c.left + 64, y = bn.bottom + 26;
    ULONG ink = RGB(0, 0, 0);
    CHAR b[160];
    if (ShIcons.Pc) GdiDrawImageScaled(s, ShIcons.Pc, MakeRect(c.left + 16, bn.bottom + 14, 32, 32), 255);
    FontDraw(s, Apxw.FontUi, x, y, "ApexSoft (R) ApexOS 2003", ink); y += 18;
    _snprintf(b, sizeof(b), "Version 5.1 (Build %u)", (ULONG)APEX_BUILD_NUMBER);
    FontDraw(s, Apxw.FontUi, x, y, b, ink); y += 18;
    FontDraw(s, Apxw.FontUi, x, y, "Copyright (C) 1983-2003 ApexSoft", ink); y += 32;
    FontDraw(s, Apxw.FontUi, x, y, "This product is licensed under the terms of the", ink); y += 18;
    FontDraw(s, Apxw.FontUi, x, y, "End User License Agreement to:", ink); y += 22;
    FontDrawFit(s, Apxw.FontUi, x + 20, y, ShOwnerName[0] ? ShOwnerName : ShUserName[0] ? ShUserName : "(not installed)", ink, c.right - x - 32); y += 18;
    if (ShOrgName[0]) { FontDrawFit(s, Apxw.FontUi, x + 20, y, ShOrgName, ink, c.right - x - 32); y += 18; }
    y += 14;
    GdiFillRect(s, MakeRect(x, y - 10, c.right - x - 16, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(x, y - 9, c.right - x - 16, 1), RGB(255, 255, 255));
    ULONG kb = (ULONG)MmStatistics.InstalledMegabytes * 1024;
    if (kb >= 1000000) _snprintf(b, sizeof(b), "Physical memory available to ApexOS 2003:  %u,%03u,%03u KB", kb / 1000000, kb / 1000 % 1000, kb % 1000);
    else if (kb >= 1000) _snprintf(b, sizeof(b), "Physical memory available to ApexOS 2003:  %u,%03u KB", kb / 1000, kb % 1000);
    else _snprintf(b, sizeof(b), "Physical memory available to ApexOS 2003:  %u KB", kb);
    FontDraw(s, Apxw.FontUi, x, y + 8, b, ink);
    Cl99Button(s, OkRect(c), "OK", w->Pressed == AV_OK, TRUE, TRUE);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = OkRect(c);
    return PtInRect(&r, x, y) ? AV_OK : 0;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == AV_OK) ShCloseWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ch == '\n' || k->Code == 0x01) ShCloseWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    RECT wa = ShWorkArea();
    LONG ww = w->Rect.right - w->Rect.left, wh = w->Rect.bottom - w->Rect.top;
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh);
}

VOID ApxVerInitialize(VOID)
{
    SHWINDOW *w = &ApxVerWindow;
    w->Title = "About ApexOS 2003";
    w->Icon = ShIcons.Pc16;
    w->Dialog = TRUE;
    w->Rect = MakeRect(200, 120, 412 + 2 * FRAME, 318 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Opened = Opened;
}
