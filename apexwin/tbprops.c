/*
 * tbprops.c - "Taskbar and Start Menu Properties": auto-hide, small buttons,
 * top or bottom of the screen, what the notification area shows, and which
 * Start menu: the theme's own, or Classic (Windows 95's) whatever the theme.
 */
#include "shell.h"

SHWINDOW TaskbarPropsWindow;

enum { TB_AUTOHIDE = EL_FIRST, TB_SMALL, TB_LOCATION, TB_COMBINE, TB_CLOCK, TB_SPEAKER, TB_PEEK, TB_MENU, TB_OK, TB_CANCEL, TB_APPLY, CMD_LOC = 100, CMD_MENU = 110, CMD_COMBINE = 120 };

static SH_TASKBAR_SETTINGS Pend;
static BOOLEAN PendDirty;

static RECT Check(RECT c, int Id)
{
    static const LONG ys[] = { 122, 0, 0, 228, 286, 312, 338 };
    return MakeRect(c.left + 28, c.top + ys[Id - TB_AUTOHIDE], c.right - c.left - 56, 18);
}
static RECT LocRect(RECT c) { return MakeRect(c.left + 220, c.top + 178, 140, 26); }
static RECT CombineRect(RECT c) { return MakeRect(c.left + 200, c.top + 212, MIN(240, c.right - c.left - 214), 26); }
static PCSTR const CombineNames[] = { "Always combine, hide labels", "Combine when taskbar is full", "Never combine" };
static RECT MenuStyleRect(RECT c) { return MakeRect(c.left + 200, c.top + 394, MIN(240, c.right - c.left - 214), 26); }

/* what the theme's own menu is, for "Theme default" */
static PCSTR ThemeMenuName(VOID)
{
    switch (ShStyle) {
    case STYLE_CLASSIC: return "Classic";
    case STYLE_FLUENT: return "Windows 11 style";
    case STYLE_METRO: return "Windows 10 style";
    case STYLE_LUNA: return "Windows XP style";
    default: return "Windows 7 style";
    }
}
static __attribute__((unused)) PCSTR MenuStyleText(UCHAR v)
{
    static CHAR t[48];
    if (v == SMS_CLASSIC) return "Classic";
    if (v == SMS_STANDARD) return ShStyle == STYLE_CLASSIC ? "Windows 7 style" : ThemeMenuName();
    _snprintf(t, sizeof(t), "Default: %s", ThemeMenuName());
    return t;
}
static RECT Button(RECT c, int Id) { return MakeRect(c.right - 12 - (TB_APPLY - Id + 1) * 88 + 4, c.bottom - 38, 80, 26); }
static BOOLEAN *Flag(int Id)
{
    switch (Id) {
    case TB_AUTOHIDE: return &Pend.AutoHide;
    case TB_SMALL: return &Pend.Small;
    case TB_CLOCK: return &Pend.Clock;
    case TB_SPEAKER: return &Pend.Speaker;
    case TB_PEEK: return &Pend.ShowDesktop;
    default: return NULL;
    }
}

/* a small picture of the taskbar as it will look */
static VOID PaintPreview(PSURFACE s, RECT r)
{
    GdiGradientRect(s, r, RGB(30, 110, 190), RGB(90, 190, 235));
    LONG bh = 14;
    RECT bar = Pend.Top ? MakeRect(r.left, r.top, r.right - r.left, bh) : MakeRect(r.left, r.bottom - bh, r.right - r.left, bh);
    if (Pend.AutoHide) bar = Pend.Top ? MakeRect(r.left, r.top, r.right - r.left, 2) : MakeRect(r.left, r.bottom - 2, r.right - r.left, 2);
    GdiFillRect(s, bar, ARGB(220, 10, 26, 48));
    RECT win = MakeRect(r.left + 60, r.top + (Pend.Top && !Pend.AutoHide ? bh + 8 : 8), 150, r.bottom - r.top - bh - 16);
    GdiRoundRect(s, win, 3, ARGB(170, 120, 180, 230), ARGB(140, 90, 150, 210));
    GdiFillRect(s, MakeRect(win.left + 4, win.top + 12, win.right - win.left - 8, win.bottom - win.top - 16), RGB(250, 252, 255));
    if (Pend.AutoHide) return;
    GdiDrawImageScaled(s, Apxw.Orb, MakeRect(bar.left + 3, bar.top + 1, bh - 2, bh - 2), 255);
    for (int i = 0; i < 2; i++)
        GdiRoundRect(s, MakeRect(bar.left + bh + 6 + i * 52, bar.top + 2, 48, bh - 4), 2, ARGB(90, 255, 255, 255), ARGB(30, 255, 255, 255));
    LONG x = bar.right - (Pend.ShowDesktop ? 8 : 2);
    if (Pend.ShowDesktop) GdiFillRect(s, MakeRect(bar.right - 6, bar.top, 6, bh), ARGB(70, 255, 255, 255));
    if (Pend.Clock) {
        x -= 44;
        FontDraw(s, Apxw.FontSmall, x, bar.top + bh / 2 + 4, "4:20 PM", RGB(255, 255, 255));
    }
    if (Pend.Speaker) ShDrawSpeaker(s, x - 20, bar.top + bh / 2 - 8, RGB(255, 255, 255), FALSE, 2);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = { c.left + 10, c.top + 8, c.right - 10, c.bottom - 50 };
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 1, RGB(180, 184, 192));
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 30, "Taskbar appearance", ShColors.Heading);
    PaintPreview(s, MakeRect(c.left + 24, c.top + 42, c.right - c.left - 48, 64));
    GdiRoundFrame(s, MakeRect(c.left + 24, c.top + 42, c.right - c.left - 48, 64), 0, RGB(120, 128, 140));
    static const PCSTR labels[] = { "Auto-hide the taskbar", "Use small taskbar buttons", NULL, "Group similar taskbar buttons", "Show the clock",
                                    "Show the volume icon", "Show the \"Show desktop\" button at the end of the taskbar" };
    for (int id = TB_AUTOHIDE; id <= TB_PEEK; id++) {
        if (id == TB_LOCATION || id == TB_SMALL || id == TB_PEEK) continue;     /* always small */
        RECT r = Check(c, id);
        ShDrawCheckbox(s, r.left, r.top + 1, id == TB_COMBINE ? Pend.Combine != TBC_NEVER : *Flag(id), w->Hot == id);
        FontDrawFit(s, Apxw.FontUi, r.left + 22, r.top + 13, labels[id - TB_AUTOHIDE], RGB(20, 20, 20), r.right - r.left - 24);
    }
    FontDraw(s, Apxw.FontUi, c.left + 28, c.top + 196, "Taskbar location on screen:", RGB(20, 20, 20));
    ShDrawCombo(s, LocRect(c), Pend.Top ? "Top" : "Bottom", w->Hot == TB_LOCATION, TRUE);
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 272, "Notification area", ShColors.Heading);
    ShDrawButton(s, Button(c, TB_OK), "OK", w->Hot == TB_OK, w->Pressed == TB_OK);
    ShDrawButton(s, Button(c, TB_CANCEL), "Cancel", w->Hot == TB_CANCEL, w->Pressed == TB_CANCEL);
    ShDrawFlatButton(s, Button(c, TB_APPLY), "Apply", w->Hot == TB_APPLY, w->Pressed == TB_APPLY, PendDirty);
    if (PendDirty) GdiRoundFrame(s, Button(c, TB_APPLY), 2, RGB(172, 172, 172));
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = TB_AUTOHIDE; id <= TB_PEEK; id++) {
        if (id == TB_LOCATION || id == TB_SMALL || id == TB_PEEK) continue;
        r = Check(c, id);
        r.right = r.left + 24 + FontMeasure(Apxw.FontUi, "Show the \"Show desktop\" button at the end of the taskbar");
        if (PtInRect(&r, x, y)) return id;
    }
    r = LocRect(c); if (PtInRect(&r, x, y)) return TB_LOCATION;
    for (int id = TB_OK; id <= TB_APPLY; id++) { r = Button(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID Commit(VOID)
{
    ShTaskbar = Pend;
    PendDirty = FALSE;
    ShApplyTaskbar();
    ShSaveSettings();
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (Flag(id)) { *Flag(id) = !*Flag(id); PendDirty = TRUE; }
    else if (id == TB_COMBINE) { Pend.Combine = Pend.Combine == TBC_NEVER ? TBC_FULL : TBC_NEVER; PendDirty = TRUE; }
    else if (id == TB_LOCATION) {
        static SH_MENU_ITEM m[2];
        m[0] = (SH_MENU_ITEM){ "Bottom", CMD_LOC, FALSE, !Pend.Top, .Radio = TRUE };
        m[1] = (SH_MENU_ITEM){ "Top", CMD_LOC + 1, FALSE, Pend.Top, .Radio = TRUE };
        RECT r = LocRect(c);
        ShShowPopupMenu(w, m, 2, r.left, r.bottom + 1);
    } else if (id == TB_COMBINE) {
        static SH_MENU_ITEM m[3];
        for (int i = 0; i < 3; i++) m[i] = (SH_MENU_ITEM){ CombineNames[i], CMD_COMBINE + i, FALSE, Pend.Combine == i, .Radio = TRUE };
        RECT r = CombineRect(c);
        ShShowPopupMenu(w, m, 3, r.left, r.bottom + 1);
    } else if (id == TB_MENU) {
        static SH_MENU_ITEM m[3];
        static CHAR def[48], std[32];
        _snprintf(def, sizeof(def), "Default: %s", ThemeMenuName());
        _snprintf(std, sizeof(std), "%s", ShStyle == STYLE_CLASSIC ? "Windows 7 style" : ThemeMenuName());
        m[0] = (SH_MENU_ITEM){ def, CMD_MENU + SMS_DEFAULT, FALSE, Pend.MenuStyle == SMS_DEFAULT, .Radio = TRUE };
        m[1] = (SH_MENU_ITEM){ std, CMD_MENU + SMS_STANDARD, FALSE, Pend.MenuStyle == SMS_STANDARD, .Radio = TRUE };
        m[2] = (SH_MENU_ITEM){ "Classic", CMD_MENU + SMS_CLASSIC, FALSE, Pend.MenuStyle == SMS_CLASSIC, .Radio = TRUE };
        RECT r = MenuStyleRect(c);
        ShShowPopupMenu(w, m, 3, r.left, r.bottom + 1);
    } else if (id == TB_OK) { if (PendDirty) Commit(); ShCloseWindow(w); return; }
    else if (id == TB_CANCEL) { ShCloseWindow(w); return; }
    else if (id == TB_APPLY) { if (PendDirty) Commit(); }
    ShInvalidateWindow(w);
}

static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd == CMD_LOC || Cmd == CMD_LOC + 1) { Pend.Top = Cmd == CMD_LOC + 1; PendDirty = TRUE; }
    if (Cmd >= CMD_COMBINE && Cmd <= CMD_COMBINE + TBC_NEVER) { Pend.Combine = (UCHAR)(Cmd - CMD_COMBINE); PendDirty = TRUE; }
    if (Cmd >= CMD_MENU && Cmd <= CMD_MENU + SMS_CLASSIC) { Pend.MenuStyle = (UCHAR)(Cmd - CMD_MENU); PendDirty = TRUE; }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { if (PendDirty) Commit(); ShCloseWindow(w); }
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Pend = ShTaskbar;
    PendDirty = FALSE;
}

VOID TaskbarPropsInitialize(VOID)
{
    SHWINDOW *w = &TaskbarPropsWindow;
    w->Title = "Taskbar and Start Menu Properties";
    w->Icon = ShIcons.Taskbar16;
    w->Rect = MakeRect(320, 70, 440 + 2 * FRAME, 410 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->MenuCommand = Menu;
    w->Opened = Opened;
}
