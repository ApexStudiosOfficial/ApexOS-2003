/*
 * display.c - Display Properties, as Apex97 had it (and Windows 2000): a tab each for the
 * Background (the wallpaper and how it's placed), the Screen Saver (which one and after how long),
 * the Colors (a colour scheme, or each part's own colour: the desktop, the title bar and the colour
 * it fades to, the 3D objects and selected items), the Settings (the colours and the screen area)
 * and Plus! (window animations, following the host's window, the 3D desktop).
 *
 * Changes show at once; Cancel puts back what was there when the window opened, OK and Apply keep
 * them. A new screen area is asked about: if nobody answers within 15 seconds the old one comes
 * back (the new one might not show at all).
 */
#include "shell.h"
extern BOOLEAN Svga3dDx11Only;   /* drivers/video/svga3d.c */

SHWINDOW DisplayWindow;
static SHWINDOW KeepWindow;

#define FACE   ShY2kFace
#define BLACK  RGB(0, 0, 0)
#define WHITE  RGB(255, 255, 255)
#define SHADOW RGB(128, 128, 128)

/* ApexOS 2003: XP's tabs - Themes first, then Desktop, Screen Saver, Appearance and Settings */
enum { P_THEMES, P_BACK, P_SAVER, P_COLORS, P_SETTINGS, P_COUNT, P_PLUS };
static PCSTR const TabNames[P_COUNT] = { "Themes", "Desktop", "Screen Saver", "Appearance", "Settings" };

enum {
    DS_TAB = EL_FIRST,                      /* + page */
    DS_OK = EL_FIRST + 10, DS_CANCEL, DS_APPLY,
    DS_WALLLIST, DS_BROWSE, DS_WALLPOS,
    DS_SAVER, DS_PREVIEW, DS_WAITUP, DS_WAITDOWN,
    DS_SCHEME, DS_ITEM, DS_SWATCH,          /* DS_SWATCH + colour */
    DS_DEPTH = EL_FIRST + 60, DS_AREA,
    DS_ANIM, DS_FOLLOW, DS_3D,
    DS_THEME, DS_WINSTYLE, DS_XPSCHEME, DS_CLEARTYPE,    /* ApexOS 2003: Themes' theme, Appearance's "Windows and buttons" and "Color scheme" */
    CMD_THEME = 700, CMD_WINSTYLE = 760, CMD_XPSCHEME = 770,
    CMD_RES = 100, CMD_DEPTH = 200, CMD_POS = 600, CMD_SAVER = 620, CMD_SCHEME = 640, CMD_ITEM = 680,
};

enum { KP_KEEP = EL_FIRST, KP_REVERT };
static int Page;
static VIDEO_MODE_LIST Modes;
static ULONG Pending;                       /* index into Modes */
static ULONG OldW, OldH;
static ULONGLONG KeepStarted;
static LONG KeepLeft;
static BOOLEAN CloseAfterKeep;
static CHAR KeepText[96];
static BOOLEAN Keep3d;                      /* the question is about the 3D desktop, not a resolution */

/* what was there when the window opened, for Cancel */
static SH_APPEARANCE SavedLook;
static ULONG SavedSaver, SavedWait;
static BOOLEAN Dirty;

ULONG ShSavedResW, ShSavedResH;            /* [Display] in settings.ini */

static ULONG CurrentIndex(VOID)
{
    for (ULONG i = 0; i < Modes.Count; i++)
        if (Modes.Modes[i].Width == Apxw.Video.Width && Modes.Modes[i].Height == Apxw.Video.Height) return i;
    return 0;
}

/* ------------------------------------------------------------ the wallpapers */
static const WCHAR EdWall[] = L"\\SystemRoot\\WEB\\EDITION.JPG";
#define MAX_WALLS 24
enum { WL_NONE, WL_PICTURE, WL_EDITION, WL_FILE };
static struct { UCHAR Kind; ULONG Theme; CHAR Name[64]; } Walls[MAX_WALLS];
static PCSTR WallNames[MAX_WALLS];
static int WallCount, WallTop;

static VOID BuildWalls(VOID)
{
    WallCount = 0;
    Walls[WallCount].Kind = WL_NONE;
    strcpy(Walls[WallCount++].Name, "(None)");
    for (ULONG slot = 0; slot < SH_WALL_PICTURES && WallCount < MAX_WALLS - 2; slot++) {
        ULONG t = ShWallPictureTheme(slot);
        if (!ShThemes[t].Wallpaper || !ShThemes[t].Name || !ShThemeAllowed(t)) continue;
        BOOLEAN dup = FALSE;
        for (int k = 0; k < WallCount; k++) if (Walls[k].Kind == WL_PICTURE && Walls[k].Theme == t) dup = TRUE;
        if (dup) continue;
        Walls[WallCount].Kind = WL_PICTURE;
        Walls[WallCount].Theme = t;
        _snprintf(Walls[WallCount++].Name, 64, "%s", ShThemes[t].Name);
    }
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, EdWall, FILE_NON_DIRECTORY_FILE))) {
        ZwClose(h);
        Walls[WallCount].Kind = WL_EDITION;
        _snprintf(Walls[WallCount++].Name, 64, "%s", ShEditionName());
    }
    if (ShAppearance.WallSource == WS_FILE && _wcsicmp(ShAppearance.WallPath, EdWall)) {
        PCWSTR leaf = wcsrchr(ShAppearance.WallPath, L'\\');
        leaf = leaf ? leaf + 1 : ShAppearance.WallPath;
        Walls[WallCount].Kind = WL_FILE;
        ShUtf16ToUtf8(Walls[WallCount].Name, 64, leaf, (ULONG)wcslen(leaf));
        WallCount++;
    }
    for (int i = 0; i < WallCount; i++) WallNames[i] = Walls[i].Name;
}

/* the wallpaper in use: its row */
static int WallSelected(VOID)
{
    SH_APPEARANCE *a = &ShAppearance;
    for (int i = 0; i < WallCount; i++) {
        switch (Walls[i].Kind) {
        case WL_PICTURE:
            if ((a->WallSource == WS_BUILTIN && a->WallIndex == Walls[i].Theme) ||
                (a->WallSource == WS_THEME && ShThemes[ShSettings.Theme].Wallpaper &&
                 !_wcsicmp(ShThemes[ShSettings.Theme].Wallpaper, ShThemes[Walls[i].Theme].Wallpaper))) return i;
            break;
        case WL_EDITION: if (a->WallSource == WS_FILE && !_wcsicmp(a->WallPath, EdWall)) return i; break;
        case WL_FILE: if (a->WallSource == WS_FILE) return i; break;
        }
    }
    return 0;
}

/* the desktop's colour, where no picture covers it */
static ULONG DeskColor(VOID)
{
    if (ShAppearance.WallSource == WS_THEME) {
        ULONG b = ShThemes[ShSettings.Theme].Background;
        if (b) return b | 0xFF000000;
    }
    return ShAppearance.WallColor | 0xFF000000;
}

static VOID PickWall(int i)
{
    if (i < 0 || i >= WallCount) return;
    SH_APPEARANCE *a = &ShAppearance;
    ULONG desk = DeskColor() & 0xFFFFFF;
    a->WallColor = desk;
    switch (Walls[i].Kind) {
    case WL_NONE: a->WallSource = WS_COLOR; break;
    case WL_PICTURE: a->WallSource = WS_BUILTIN; a->WallIndex = Walls[i].Theme; break;
    case WL_EDITION: a->WallSource = WS_FILE; wcscpy(a->WallPath, EdWall); break;
    case WL_FILE: a->WallSource = WS_FILE; break;
    }
    Dirty = TRUE;
    ShApplyAppearance(TRUE);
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
        ShErrorBox(&DisplayWindow, "Display Properties", "ApexOS 2003 can't show this picture.\n\nPictures must be BMP, PNG, JPG or GIF files.");
        return;
    }
    ShAppearance.WallColor = DeskColor() & 0xFFFFFF;
    wcsncpy(ShAppearance.WallPath, Path, ARRAYSIZE(ShAppearance.WallPath) - 1);
    ShAppearance.WallSource = WS_FILE;
    Dirty = TRUE;
    ShApplyAppearance(TRUE);
    BuildWalls();
    ShInvalidateWindow(&DisplayWindow);
}

/* ------------------------------------------------------------ colour schemes */
typedef struct { PCSTR Name; ULONG Title, Title2, Face, Hot, Desk; } SCHEME;
static const SCHEME Schemes[] = {
    { "Apex Standard (the theme's own)", 0, 0, 0, 0, 0 },
    { "Teal",      RGB(0, 128, 128),  RGB(64, 192, 192),  RGB(192, 192, 192), RGB(0, 128, 128),  RGB(0, 128, 128) },
    { "Slate",     RGB(64, 80, 104),  RGB(150, 166, 190), RGB(200, 204, 210), RGB(64, 80, 104),  RGB(58, 70, 90) },
    { "Rose",      RGB(128, 40, 72),  RGB(214, 150, 170), RGB(220, 204, 208), RGB(128, 40, 72),  RGB(120, 60, 80) },
    { "Harbour",   RGB(0, 40, 104),   RGB(80, 150, 210),  RGB(198, 210, 220), RGB(0, 64, 128),   RGB(30, 70, 110) },
    { "Pumpkin",   RGB(160, 72, 0),   RGB(240, 180, 90),  RGB(222, 210, 192), RGB(160, 72, 0),   RGB(120, 70, 30) },
    { "Moss",      RGB(56, 88, 40),   RGB(150, 190, 120), RGB(204, 210, 192), RGB(56, 88, 40),   RGB(60, 90, 60) },
    { "Grape",     RGB(80, 40, 120),  RGB(170, 140, 210), RGB(208, 200, 216), RGB(80, 40, 120),  RGB(70, 50, 100) },
    { "Sandstone", RGB(128, 96, 56),  RGB(210, 190, 150), RGB(224, 216, 200), RGB(128, 96, 56),  RGB(150, 120, 80) },
    { "Storm",     RGB(48, 48, 56),   RGB(140, 140, 152), RGB(192, 192, 196), RGB(48, 48, 56),   RGB(40, 40, 48) },
    { "Mono",      RGB(0, 0, 0),      RGB(128, 128, 128), RGB(192, 192, 192), RGB(0, 0, 0),      RGB(128, 128, 128) },
};
#define SCHEME_COUNT ((int)ARRAYSIZE(Schemes))

enum { IT_DESKTOP, IT_TITLE, IT_TITLE2, IT_FACE, IT_HOT, IT_COUNT };
static PCSTR const ItemNames[IT_COUNT] = { "Desktop", "Active Title Bar", "Active Title Bar (fades to)", "3D Objects", "Selected Items" };
static int Item;

/* the 20 colours of the colour button's palette (Apex97's own and a few in between) */
static const ULONG Palette[20] = {
    RGB(0, 0, 0), RGB(128, 128, 128), RGB(128, 0, 0), RGB(128, 128, 0), RGB(0, 128, 0), RGB(0, 128, 128), RGB(0, 0, 128), RGB(128, 0, 128),
    RGB(128, 128, 64), RGB(0, 64, 64),
    RGB(255, 255, 255), RGB(192, 192, 192), RGB(255, 0, 0), RGB(255, 255, 0), RGB(0, 255, 0), RGB(0, 255, 255), RGB(0, 0, 255), RGB(255, 0, 255),
    RGB(212, 208, 200), RGB(166, 202, 240),
};

static int SchemeNow(VOID)
{
    if (!ShAppearance.SchemeCustom) return 0;
    for (int i = 1; i < SCHEME_COUNT; i++) {
        const SCHEME *k = &Schemes[i];
        if ((k->Title & 0xFFFFFF) == (ShAppearance.SchemeTitle & 0xFFFFFF) && (k->Title2 & 0xFFFFFF) == (ShAppearance.SchemeTitle2 & 0xFFFFFF) &&
            (k->Face & 0xFFFFFF) == (ShAppearance.SchemeFace & 0xFFFFFF) && (k->Hot & 0xFFFFFF) == (ShAppearance.SchemeHot & 0xFFFFFF)) return i;
    }
    return -1;                                  /* your own */
}

static ULONG ItemColor(int i)
{
    switch (i) {
    case IT_DESKTOP: return DeskColor();
    case IT_TITLE: return ShY2kTitle;
    case IT_TITLE2: return ShY2kTitle2;
    case IT_FACE: return ShY2kFace;
    default: return ShY2kHot;
    }
}

/* the desktop's colour: shown at once where there's no picture */
static VOID SetDeskColor(ULONG c)
{
    SH_APPEARANCE *a = &ShAppearance;
    if (a->WallSource == WS_THEME && !ShThemes[ShSettings.Theme].Wallpaper) a->WallSource = WS_COLOR;
    a->WallColor = c & 0xFFFFFF;
}

static VOID SetItemColor(int i, ULONG c)
{
    SH_APPEARANCE *a = &ShAppearance;
    if (i == IT_DESKTOP) { SetDeskColor(c); Dirty = TRUE; ShApplyAppearance(TRUE); return; }
    if (!a->SchemeCustom) {                     /* start from what's on the screen */
        a->SchemeTitle = ShY2kTitle & 0xFFFFFF; a->SchemeTitle2 = ShY2kTitle2 & 0xFFFFFF;
        a->SchemeFace = ShY2kFace & 0xFFFFFF; a->SchemeHot = ShY2kHot & 0xFFFFFF;
        a->SchemeCustom = TRUE;
    }
    c &= 0xFFFFFF;
    if (i == IT_TITLE) a->SchemeTitle = c;
    else if (i == IT_TITLE2) a->SchemeTitle2 = c;
    else if (i == IT_FACE) a->SchemeFace = c;
    else a->SchemeHot = c;
    Dirty = TRUE;
    ShApplyAppearance(FALSE);
}

static VOID PickScheme(int i)
{
    SH_APPEARANCE *a = &ShAppearance;
    if (i <= 0) {
        a->SchemeCustom = FALSE;
        if (a->WallSource == WS_COLOR && !ShThemes[ShSettings.Theme].Wallpaper) a->WallSource = WS_THEME;
    } else {
        const SCHEME *k = &Schemes[i];
        a->SchemeCustom = TRUE;
        a->SchemeTitle = k->Title & 0xFFFFFF; a->SchemeTitle2 = k->Title2 & 0xFFFFFF;
        a->SchemeFace = k->Face & 0xFFFFFF; a->SchemeHot = k->Hot & 0xFFFFFF;
        SetDeskColor(k->Desk);
    }
    Dirty = TRUE;
    ShApplyAppearance(TRUE);
}

/* ------------------------------------------------------------ layout */
static RECT PageRect(RECT c) { return (RECT){ c.left + 7, c.top + 27, c.right - 7, c.bottom - 40 }; }
static RECT Button(RECT c, int Id) { return MakeRect(c.right - 7 - (DS_APPLY - Id + 1) * 81 + 6, c.bottom - 32, 75, 23); }
static LONG PageCx(RECT c) { RECT p = PageRect(c); return (p.left + p.right) / 2; }

#define ROW_H 16
#define WALL_ROWS 9
static RECT WallListRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 188, 236, WALL_ROWS * ROW_H + 4); }
static RECT BrowseRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.right - 12 - 110, p.top + 188, 110, 23); }
static RECT WallPosRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.right - 12 - 110, p.top + 240, 110, 21); }

static RECT SaverRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 22, p.top + 200, 180, 21); }
static RECT PreviewRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 216, p.top + 199, 75, 23); }
static RECT WaitRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 60, p.top + 234, 40, 21); }
static RECT SpinRect(RECT c) { RECT w = WaitRect(c); return MakeRect(w.right, w.top, 16, w.bottom - w.top); }

static RECT LookRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 12, p.right - p.left - 24, 160); }
static RECT SchemeRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 200, 250, 21); }
static RECT ItemRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 246, 250, 21); }
static RECT SwatchRect(RECT c, int i) { RECT p = PageRect(c); return MakeRect(p.left + 12 + (i % 10) * 22, p.top + 290 + (i / 10) * 22, 18, 18); }

static RECT DepthRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 22, p.top + 206, 150, 21); }
static RECT AreaRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 244, p.top + 210, p.right - p.left - 296, 22); }

static RECT OptRect(RECT c, int i) { RECT p = PageRect(c); return MakeRect(p.left + 24, p.top + 34 + i * 26, p.right - p.left - 48, 16); }

/* ------------------------------------------------------------ painting */
static VOID DrawScreenPreview(PSURFACE s, RECT scr)
{
    RECT clip = s->Clip, sc;
    if (!IntersectRect(&sc, &clip, &scr)) return;
    GdiSetClip(s, &sc);
    GdiFillRect(s, scr, DeskColor());
    if (Apxw.Wallpaper) GdiStretchSurface(s, scr, Apxw.Wallpaper, MakeRect(0, 0, Apxw.Wallpaper->Width, Apxw.Wallpaper->Height), 0);
    GdiSetClip(s, &clip);
}

/* the Colors tab's picture: an inactive window, an active one with a menu, a message box */
static VOID DrawLook(PSURFACE s, RECT r)
{
    Cl99Sunken(s, r, DeskColor());
    RECT clip = s->Clip, rc, in = InflateRectR(r, -2);
    if (!IntersectRect(&rc, &clip, &in)) return;
    GdiSetClip(s, &rc);
    ULONG face = ShY2kFace;
    RECT a = MakeRect(in.left + 10, in.top + 8, in.right - in.left - 70, 62);
    GdiFillRect(s, a, face); Cl99Raised(s, a);
    Cl99Fade(s, MakeRect(a.left + 3, a.top + 3, a.right - a.left - 6, 18), RGB(128, 128, 128), RGB(192, 192, 192));
    FontDraw(s, Apxw.FontUiBold, a.left + 7, a.top + 16, "Inactive Window", RGB(212, 208, 200));
    RECT b = MakeRect(in.left + 26, in.top + 32, in.right - in.left - 56, 96);
    GdiFillRect(s, b, face); Cl99Raised(s, b);
    Cl99Fade(s, MakeRect(b.left + 3, b.top + 3, b.right - b.left - 6, 18), ShY2kTitle, ShY2kTitle2);
    FontDraw(s, Apxw.FontUiBold, b.left + 7, b.top + 16, "Active Window", WHITE);
    LONG my = b.top + 23;
    FontDraw(s, Apxw.FontUi, b.left + 8, my + 13, "Normal", BLACK);
    Cl99TextDim(s, b.left + 58, my + 13, "Disabled");
    LONG sx = b.left + 112, sw = FontMeasure(Apxw.FontUi, "Selected") + 10;
    GdiFillRect(s, MakeRect(sx, my, sw, 18), ShY2kHot);
    FontDraw(s, Apxw.FontUi, sx + 5, my + 13, "Selected", WHITE);
    RECT wt = MakeRect(b.left + 6, my + 21, b.right - b.left - 12, b.bottom - my - 27);
    Cl99Sunken(s, wt, WHITE);
    FontDraw(s, Apxw.FontUi, wt.left + 6, wt.top + 16, "Window Text", BLACK);
    RECT m = MakeRect(in.left + 60, in.top + 98, 160, 54);
    GdiFillRect(s, m, face); Cl99Raised(s, m);
    Cl99Fade(s, MakeRect(m.left + 3, m.top + 3, m.right - m.left - 6, 16), ShY2kTitle, ShY2kTitle2);
    FontDraw(s, Apxw.FontUiBold, m.left + 7, m.top + 15, "Message Box", WHITE);
    FontDraw(s, Apxw.FontUi, m.left + 8, m.top + 34, "Message Text", BLACK);
    Cl99Button(s, MakeRect(m.right - 52, m.top + 25, 44, 20), "OK", FALSE, TRUE, TRUE);
    GdiSetClip(s, &clip);
}

static PCSTR AreaText(VOID)
{
    static CHAR b[48];
    ULONG i = Pending < Modes.Count ? Pending : 0;
    _snprintf(b, sizeof(b), "%u by %u pixels", Modes.Modes[i].Width, Modes.Modes[i].Height);
    return b;
}

/* ------------------------------------------------------------ ApexOS 2003: Themes, and XP's Appearance */
static RECT ThemeComboRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 44, p.right - p.left - 24, 21); }
static RECT WinStyleRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 214, 220, 21); }
static RECT XpSchemeRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 12, p.top + 264, 220, 21); }
static BOOLEAN IsLunaTheme(ULONG t) { return t < SH_THEME_COUNT && ShThemes[t].Name && ShThemes[t].Style == STYLE_LUNA; }
static ULONG FirstTheme(BOOLEAN Luna) { for (ULONG t = 0; t < SH_THEME_COUNT; t++) if (ShThemes[t].Name && ShThemeAllowed(t) && IsLunaTheme(t) == Luna) return t; return 0; }
/* a little window, as the theme would draw it, on the preview screen */
static VOID ThemeSample(PSURFACE s, RECT scr, ULONG t)
{
    const APX_THEME *th = &ShThemes[t];
    RECT win = MakeRect(scr.left + 14, scr.top + 12, scr.right - scr.left - 28, scr.bottom - scr.top - 30);
    BOOLEAN luna = th->Style == STYLE_LUNA;
    ULONG tc = RGB(th->Tint[0], th->Tint[1], th->Tint[2]);
    ULONG face = luna ? RGB(236, 233, 216) : RGB(th->Taskbar[0], th->Taskbar[1], th->Taskbar[2]);
    GdiFillRect(s, win, face);
    if (luna) {
        GdiRoundRect(s, MakeRect(win.left, win.top, win.right - win.left, 14), 4, ShMix(tc, RGB(255, 255, 255), 60), ShMix(tc, RGB(0, 0, 0), 30));
        GdiRoundFrame(s, MakeRect(win.left - 1, win.top, win.right - win.left + 2, win.bottom - win.top + 1), 4, ShMix(tc, RGB(0, 0, 0), 40));
        GdiRoundRect(s, MakeRect(win.right - 12, win.top + 2, 10, 10), 2, RGB(240, 120, 90), RGB(200, 60, 40));
    } else {
        GdiGradientRect(s, MakeRect(win.left, win.top, win.right - win.left, 12), tc, tc);
        Cl99Edge(s, win, WHITE, SHADOW);
    }
    FontDraw(s, Apxw.FontSmall, win.left + 5, win.top + 11, "Active Window", WHITE);
    RECT tb = MakeRect(scr.left, scr.bottom - 10, scr.right - scr.left, 10);
    if (luna) {
        GdiGradientRect(s, tb, ShMix(tc, RGB(255, 255, 255), 40), tc);
        GdiRoundRect(s, MakeRect(tb.left, tb.top, 26, 10), 4, RGB(110, 200, 90), RGB(40, 140, 30));
    } else { GdiFillRect(s, tb, face); GdiFillRect(s, MakeRect(tb.left, tb.top, tb.right - tb.left, 1), WHITE); }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    RECT p = PageRect(c), tabs[P_COUNT];
    Cl99Tabs(s, p, TabNames, P_COUNT, Page, tabs);
    LONG cx = PageCx(c);
    CHAR b[160];

    switch (Page) {
    case P_THEMES: {
        ShDrawWrapped(s, Apxw.FontUi, p.left + 12, p.top + 20, p.right - p.left - 24,
                      "A theme is a background plus a set of sounds, icons, and other elements to help you personalize your computer.", BLACK, 2);
        FontDraw(s, Apxw.FontUi, p.left + 12, p.top + 40, "Theme:", BLACK);
        RECT tr = ThemeComboRect(c);
        tr.top += 4; tr.bottom += 4;
        Cl99Combo(s, tr, ShThemes[ShSettings.Theme].Name, TRUE);
        FontDraw(s, Apxw.FontUi, p.left + 12, p.top + 92, "Sample:", BLACK);
        RECT scr = Cl99Monitor(s, cx, p.top + 100);
        DrawScreenPreview(s, scr);
        ThemeSample(s, scr, ShSettings.Theme);
        break;
    }
    case P_BACK: {
        DrawScreenPreview(s, Cl99Monitor(s, cx, p.top + 14));
        FontDraw(s, Apxw.FontUi, p.left + 12, p.top + 182, "Select a background picture to use as Wallpaper:", BLACK);
        RECT l = WallListRect(c);
        Cl99List(s, l, WallNames, WallCount, WallTop, WallSelected(), ROW_H);
        Cl99Button(s, BrowseRect(c), "Browse...", w->Pressed == DS_BROWSE, FALSE, !ShWallpaperLocked());
        RECT pr = WallPosRect(c);
        FontDraw(s, Apxw.FontUi, pr.left, pr.top - 6, "Picture Display:", BLACK);
        BOOLEAN pic = ShAppearance.WallSource == WS_BUILTIN || ShAppearance.WallSource == WS_FILE;
        Cl99Combo(s, pr, ShWallPositions[ShAppearance.WallPos], pic);
        if (ShWallpaperLocked())
            ShDrawWrapped(s, Apxw.FontUi, p.left + 12, l.bottom + 18, p.right - p.left - 24,
                          "Your organization chooses the wallpaper on this computer.", BLACK, 2);
        break;
    }
    case P_SAVER: {
        RECT scr = Cl99Monitor(s, cx, p.top + 14);
        GdiFillRect(s, scr, BLACK);
        if (ShSaverKind != SS_NONE) {
            LONG tw = FontMeasure(Apxw.FontUiBold, ShSaverNames[ShSaverKind]);
            FontDraw(s, Apxw.FontUiBold, (scr.left + scr.right - tw) / 2, (scr.top + scr.bottom) / 2 + 4, ShSaverNames[ShSaverKind], RGB(90, 200, 255));
        }
        Cl99Group(s, MakeRect(p.left + 10, p.top + 180, p.right - p.left - 20, 90), "Screen Saver");
        Cl99Combo(s, SaverRect(c), ShSaverNames[ShSaverKind], TRUE);
        Cl99Button(s, PreviewRect(c), "Preview", w->Pressed == DS_PREVIEW, FALSE, ShSaverKind != SS_NONE);
        RECT wr = WaitRect(c);
        BOOLEAN on = ShSaverKind != SS_NONE;
        if (on) FontDraw(s, Apxw.FontUi, p.left + 22, wr.top + 15, "Wait:", BLACK); else Cl99TextDim(s, p.left + 22, wr.top + 15, "Wait:");
        Cl99Sunken(s, wr, on ? WHITE : FACE);
        _snprintf(b, sizeof(b), "%u", ShSaverWait);
        FontDraw(s, Apxw.FontUi, wr.left + 5, wr.top + 15, b, on ? BLACK : SHADOW);
        Cl99Spin(s, SpinRect(c));
        if (on) FontDraw(s, Apxw.FontUi, wr.right + 24, wr.top + 15, "minutes", BLACK); else Cl99TextDim(s, wr.right + 24, wr.top + 15, "minutes");
        ShDrawWrapped(s, Apxw.FontUi, p.left + 12, p.top + 296, p.right - p.left - 24,
                      "The screen saver starts when the mouse and keyboard haven't been used for that long. Move the mouse or press a key to stop it.",
                      BLACK, 3);
        break;
    }
    case P_COLORS: if (ShStyle == STYLE_LUNA) {             /* XP's Appearance: the style and its colour scheme */
        RECT scr = Cl99Monitor(s, cx, p.top + 14);
        DrawScreenPreview(s, scr);
        ThemeSample(s, scr, ShSettings.Theme);
        FontDraw(s, Apxw.FontUi, p.left + 12, p.top + 206, "Windows and buttons:", BLACK);
        Cl99Combo(s, WinStyleRect(c), "Windows XP style", TRUE);
        FontDraw(s, Apxw.FontUi, p.left + 12, p.top + 256, "Color scheme:", BLACK);
        Cl99Combo(s, XpSchemeRect(c), !strcmp(ShThemes[ShSettings.Theme].Name, "Blue") ? "Default (blue)" : ShThemes[ShSettings.Theme].Name, TRUE);
        Cl99CheckLabel(s, p.left + 12, p.top + 304, "Use ClearType to smooth the edges of screen fonts", Apxw.ClearType, TRUE);
        break;
    } else {
        if (Page == P_COLORS) {
        RECT sr0 = WinStyleRect(c);
        (void)sr0;
        }
        DrawLook(s, LookRect(c));
        RECT sr = SchemeRect(c);
        FontDraw(s, Apxw.FontUi, sr.left, sr.top - 6, "Scheme:", BLACK);
        int k = SchemeNow();
        Cl99Combo(s, sr, k < 0 ? "(Your own colors)" : Schemes[k].Name, TRUE);
        RECT ir = ItemRect(c);
        FontDraw(s, Apxw.FontUi, ir.left, ir.top - 6, "Item:", BLACK);
        Cl99Combo(s, ir, ItemNames[Item], TRUE);
        FontDraw(s, Apxw.FontUi, ir.right + 14, ir.top - 6, "Color:", BLACK);
        RECT cur = MakeRect(ir.right + 14, ir.top, 44, 21);
        Cl99Sunken(s, cur, ItemColor(Item));
        for (int i = 0; i < 20; i++) {
            RECT r = SwatchRect(c, i);
            Cl99Sunken(s, r, Palette[i]);
            if ((Palette[i] & 0xFFFFFF) == (ItemColor(Item) & 0xFFFFFF)) Cl99Edge(s, InflateRectR(r, 2), BLACK, BLACK);
        }
        /* back to XP's look */
        RECT ws = MakeRect(p.left + 12, p.bottom - 30, 220, 21);
        Cl99Button(s, ws, "Windows XP style...", w->Pressed == DS_WINSTYLE, FALSE, TRUE);
        break;
    }
    case P_SETTINGS: {
        DrawScreenPreview(s, Cl99Monitor(s, cx, p.top + 14));
        _snprintf(b, sizeof(b), "Display: %s", Apxw.Video.AdapterName);
        FontDrawFit(s, Apxw.FontUi, p.left + 12, p.top + 176, b, BLACK, p.right - p.left - 24);
        Cl99Group(s, MakeRect(p.left + 10, p.top + 186, 184, 82), "Colors");
        Cl99Combo(s, DepthRect(c), ShColorDepthName(ShColorDepth), TRUE);
        RECT bar = MakeRect(p.left + 22, p.top + 236, 150, 14);           /* the colours a depth gives */
        Cl99Sunken(s, bar, 0);
        for (LONG x = 0; x < bar.right - bar.left - 4; x++) {
            ULONG h = (ULONG)(x * 360 / (bar.right - bar.left - 4));
            ULONG col = ShHsvToRgb(h, 100, 100);
            GdiFillRect(s, MakeRect(bar.left + 2 + x, bar.top + 2, 1, 10), ShReduceColor(col, bar.left + 2 + x, bar.top + 2));
        }
        RECT g = MakeRect(p.left + 204, p.top + 186, p.right - p.left - 214, 82);
        Cl99Group(s, g, "Screen area");
        BOOLEAN can = Modes.CanChange || Modes.AtStartup;
        RECT ar = AreaRect(c);
        if (can) { FontDraw(s, Apxw.FontUi, g.left + 10, ar.top + 15, "Less", BLACK); FontDraw(s, Apxw.FontUi, ar.right + 6, ar.top + 15, "More", BLACK); }
        else { Cl99TextDim(s, g.left + 10, ar.top + 15, "Less"); Cl99TextDim(s, ar.right + 6, ar.top + 15, "More"); }
        Cl99Slider(s, ar, Pending, Modes.Count ? Modes.Count - 1 : 0);
        PCSTR at = AreaText();
        LONG tw = FontMeasure(Apxw.FontUi, at);
        FontDraw(s, Apxw.FontUi, (g.left + g.right - tw) / 2, ar.bottom + 18, at, BLACK);
        PCSTR note = Modes.AtStartup ? "This display changes its screen area when ApexOS 2003 starts: pick one, then restart."
                   : !Modes.CanChange ? "This display adapter can't change its screen area while ApexOS 2003 is running." : NULL;
        CHAR follow[64];
        BOOLEAN ga = ShProductInstalled("Apex Guest Additions");
        _snprintf(follow, sizeof(follow), ga ? "Follow the size of the %s window" : "Follow the %s window (needs Guest Additions)", VidHostName());
        RECT fo = OptRect(c, 0);
        Cl99CheckLabel(s, fo.left, p.top + 284, follow, ShAutoResize && ga, ga);
        if (note) ShDrawWrapped(s, Apxw.FontUi, p.left + 12, p.top + 320, p.right - p.left - 24, note, BLACK, 2);
        break;
    }
    case P_PLUS: {
        Cl99Group(s, MakeRect(p.left + 10, p.top + 12, p.right - p.left - 20, 106), "Visual effects");
        CHAR follow[64];
        BOOLEAN ga = ShProductInstalled("Apex Guest Additions");
        _snprintf(follow, sizeof(follow), ga ? "Follow the size of the %s window" : "Follow the %s window (needs Guest Additions)", VidHostName());
        PCSTR const opts[] = { "Animate windows, menus and lists", follow, "Use the graphics card for the desktop (3D)" };
        BOOLEAN on[3] = { ShAnimations, ShAutoResize && ga, Vid3dDesktopActive() };
        BOOLEAN en[3] = { TRUE, ga, TRUE };
        for (int i = 0; i < 3; i++) { RECT o = OptRect(c, i); Cl99CheckLabel(s, o.left, o.top, opts[i], on[i], en[i]); }
        _snprintf(b, sizeof(b), "3D acceleration: %s", Vid3dStatus());
        ShDrawWrapped(s, Apxw.FontUi, p.left + 12, p.top + 138, p.right - p.left - 24, b, BLACK, 3);
        break;
    }
    }

    Cl99Button(s, Button(c, DS_OK), "OK", w->Pressed == DS_OK, TRUE, TRUE);
    Cl99Button(s, Button(c, DS_CANCEL), "Cancel", w->Pressed == DS_CANCEL, FALSE, TRUE);
    BOOLEAN changed = Dirty || Pending != CurrentIndex();
    Cl99Button(s, Button(c, DS_APPLY), "Apply", w->Pressed == DS_APPLY, FALSE, changed);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r, tabs[P_COUNT];
    Cl99Tabs(NULL, PageRect(c), TabNames, P_COUNT, Page, tabs);
    for (int i = 0; i < P_COUNT; i++) if (PtInRect(&tabs[i], x, y)) return DS_TAB + i;
    for (int id = DS_OK; id <= DS_APPLY; id++) { r = Button(c, id); if (PtInRect(&r, x, y)) return id; }
    switch (Page) {
    case P_THEMES:
        r = ThemeComboRect(c); r.top += 4; r.bottom += 4; if (PtInRect(&r, x, y)) return DS_THEME;
        break;
    case P_BACK:
        r = WallListRect(c); if (PtInRect(&r, x, y)) return DS_WALLLIST;
        r = BrowseRect(c); if (PtInRect(&r, x, y)) return DS_BROWSE;
        r = WallPosRect(c); if (PtInRect(&r, x, y)) return DS_WALLPOS;
        break;
    case P_SAVER:
        r = SaverRect(c); if (PtInRect(&r, x, y)) return DS_SAVER;
        r = PreviewRect(c); if (PtInRect(&r, x, y)) return DS_PREVIEW;
        r = SpinRect(c);
        if (PtInRect(&r, x, y)) return y < (r.top + r.bottom) / 2 ? DS_WAITUP : DS_WAITDOWN;
        break;
    case P_COLORS:
        if (ShStyle == STYLE_LUNA) {
            r = WinStyleRect(c); if (PtInRect(&r, x, y)) return DS_WINSTYLE;
            r = XpSchemeRect(c); if (PtInRect(&r, x, y)) return DS_XPSCHEME;
            r = Cl99CheckLabel(NULL, PageRect(c).left + 12, PageRect(c).top + 304, "Use ClearType to smooth the edges of screen fonts", FALSE, TRUE);
            if (PtInRect(&r, x, y)) return DS_CLEARTYPE;
            break;
        }
        { RECT p0 = PageRect(c); r = MakeRect(p0.left + 12, p0.bottom - 30, 220, 21); if (PtInRect(&r, x, y)) return DS_WINSTYLE; }
        r = SchemeRect(c); if (PtInRect(&r, x, y)) return DS_SCHEME;
        r = ItemRect(c); if (PtInRect(&r, x, y)) return DS_ITEM;
        for (int i = 0; i < 20; i++) { r = SwatchRect(c, i); if (PtInRect(&r, x, y)) return DS_SWATCH + i; }
        break;
    case P_SETTINGS:
        r = DepthRect(c); if (PtInRect(&r, x, y)) return DS_DEPTH;
        r = AreaRect(c); r.top -= 6; r.bottom += 4; if (PtInRect(&r, x, y)) return DS_AREA;
        r = Cl99CheckLabel(NULL, OptRect(c, 0).left, PageRect(c).top + 284, "Follow the size of the VirtualBox window", FALSE, TRUE);
        if (PtInRect(&r, x, y)) return DS_FOLLOW;
        break;
    case P_PLUS:
        for (int i = 0; i < 3; i++) {
            RECT o = OptRect(c, i);
            PCSTR t = i == 0 ? "Animate windows, menus and lists" : "Use the graphics card for the desktop (3D) and the host";
            r = Cl99CheckLabel(NULL, o.left, o.top, t, FALSE, TRUE);
            if (PtInRect(&r, x, y)) return DS_ANIM + i;
        }
        break;
    }
    return 0;
}

static VOID Center(PSHWINDOW w)
{
    RECT wa = ShWorkArea();
    ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));         /* the old spot must be repainted too */
    LONG ww = w->Rect.right - w->Rect.left, hh = w->Rect.bottom - w->Rect.top;
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - hh) / 2, ww, hh);
}

/* Milestone 35: on a real PC the resolution changes when ApexOS next starts */
static VOID RestartAnswer(PVOID Ctx, int Button)
{
    if (Ctx) ShCloseWindow(&DisplayWindow);           /* OK was pressed: the window goes either way */
    if (Button == 0) ShExitWindows(TRUE);
}

/* switch now, then ask */
static VOID ApplyMode(BOOLEAN Close)
{
    if (Pending >= Modes.Count || Pending == CurrentIndex()) { if (Close) ShCloseWindow(&DisplayWindow); return; }
    if (Modes.AtStartup) {
        ULONG w = Modes.Modes[Pending].Width, h = Modes.Modes[Pending].Height;
        BOOLEAN native = w == Modes.NativeWidth && h == Modes.NativeHeight;
        NTSTATUS st = ShSetBootResolution(native ? 0 : w, native ? 0 : h);
        if (!NT_SUCCESS(st)) {
            CHAR m[200], why[96];
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "The resolution couldn't be saved for the next start.\n\n%s", why);
            ShErrorBox(&DisplayWindow, "Display Properties", m);
            return;
        }
        static PCSTR const b[] = { "Restart Now", "Restart Later" };
        CHAR m[260];
        _snprintf(m, sizeof(m), "This display switches resolution when the computer starts. ApexOS 2003 will start at %u \xC3\x97 %u "
                  "next time.\n\nRestart now?", w, h);
        ShMessageBox(&DisplayWindow, "Display Properties", m, MB_ICON_QUESTION, b, 2, 0, 1, RestartAnswer, Close ? (PVOID)1 : NULL);
        return;
    }
    OldW = Apxw.Video.Width;
    OldH = Apxw.Video.Height;
    NTSTATUS st = ShChangeResolution(Modes.Modes[Pending].Width, Modes.Modes[Pending].Height);
    if (!NT_SUCCESS(st)) {
        CHAR m[200], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "The display couldn't switch to %u \xC3\x97 %u.\n\n%s", Modes.Modes[Pending].Width,
                  Modes.Modes[Pending].Height, why);
        ShErrorBox(&DisplayWindow, "Display Properties", m);
        Pending = CurrentIndex();
        return;
    }
    CloseAfterKeep = Close;
    Keep3d = FALSE;
    Center(&DisplayWindow);
    KeepStarted = ShTicks();
    KeepLeft = 15;
    Center(&KeepWindow);
    KeepWindow.Owner = &DisplayWindow;
    DisplayWindow.ModalChild = &KeepWindow;
    ShOpenWindow(&KeepWindow);
    ShPlaySound(SND_QUESTION);
}


/* keep what's on the screen now: the settings file, and what Cancel goes back to */
static VOID Commit(VOID)
{
    ShSaveSettings();
    SavedLook = ShAppearance;
    SavedSaver = ShSaverKind;
    SavedWait = ShSaverWait;
    Dirty = FALSE;
}

/* Cancel: everything as it was when the window opened */
static VOID Revert(VOID)
{
    if (!Dirty) return;
    ShAppearance = SavedLook;
    ShSaverKind = SavedSaver;
    ShSaverWait = SavedWait;
    ShApplyAppearance(TRUE);
    Dirty = FALSE;
}

static VOID Toggle3d(PSHWINDOW w)
{
    if (Vid3dDesktopActive()) {
        Vid3dEnableDesktop(FALSE, (ULONG)Apxw.Width, (ULONG)Apxw.Height);
        ShAccelerate3d = FALSE;
        ShSaveSettings();
        ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
    } else if (!Vid3dEnableDesktop(TRUE, (ULONG)Apxw.Width, (ULONG)Apxw.Height)) {
        CHAR m[480];
        if (!strcmp(VidHostName(), "QEMU"))
            _snprintf(m, sizeof(m), "The desktop can't use 3D acceleration.\n\n%s.\n\nIn QEMU: start it with "
                      "-device virtio-vga-gl and -display sdl,gl=on (or gtk,gl=on), using a QEMU built with virglrenderer.",
                      Vid3dStatus() + 5);
        else if (Svga3dDx11Only)
            _snprintf(m, sizeof(m), "The desktop can't use 3D acceleration in this VirtualBox.\n\n%s (VirtualBox 7 on a Windows "
                      "host draws 3D only through its DirectX 11 back end).\n\nNothing is wrong: the desktop and games work "
                      "the same without it, drawn by ApexOS 2003.", Vid3dStatus() + 5);
        else
            _snprintf(m, sizeof(m), "The desktop can't use 3D acceleration.\n\n%s.\n\nIn VirtualBox: Settings > Display > Screen, "
                      "Graphics Controller VMSVGA or VBoxSVGA, and tick Enable 3D Acceleration. In QEMU: -device virtio-vga-gl.",
                      Vid3dStatus() + 5);
        ShErrorBox(w, "Display Properties", m);
    } else {
        /* on: ask, and switch back by itself if nobody can see the question */
        ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
        Keep3d = TRUE;
        CloseAfterKeep = FALSE;
        KeepStarted = ShTicks();
        KeepLeft = 15;
        Center(&KeepWindow);
        KeepWindow.Owner = &DisplayWindow;
        DisplayWindow.ModalChild = &KeepWindow;
        ShOpenWindow(&KeepWindow);
        ShPlaySound(SND_QUESTION);
    }
}

static VOID Combo(PSHWINDOW w, SH_MENU_ITEM *m, ULONG n, RECT r) { ShShowPopupMenu(w, m, n, r.left, r.bottom + 1); }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    static SH_MENU_ITEM m[24];
    if (id >= DS_TAB && id < DS_TAB + P_COUNT) Page = id - DS_TAB;
    else if (id == DS_OK) { Commit(); ApplyMode(TRUE); return; }
    else if (id == DS_CANCEL) { Revert(); ShCloseWindow(w); return; }
    else if (id == DS_APPLY) { Commit(); ApplyMode(FALSE); }
    else if (id == DS_WALLLIST && !ShWallpaperLocked()) {
        RECT l = WallListRect(c);
        int i = WallTop + (int)((y - l.top - 2) / ROW_H);
        if (i >= 0 && i < WallCount && i != WallSelected()) PickWall(i);
    } else if (id == DS_BROWSE && !ShWallpaperLocked())
        ShFileDialog(w, FALSE, "Browse", ShAppearance.WallSource == WS_FILE ? NULL : L"C:\\", NULL, BrowseDone, NULL);
    else if (id == DS_WALLPOS && (ShAppearance.WallSource == WS_BUILTIN || ShAppearance.WallSource == WS_FILE)) {
        for (ULONG i = 0; i < 5; i++) m[i] = (SH_MENU_ITEM){ ShWallPositions[i], CMD_POS + (int)i, FALSE, ShAppearance.WallPos == i, .Radio = TRUE };
        Combo(w, m, 5, WallPosRect(c));
    } else if (id == DS_SAVER) {
        for (ULONG i = 0; i < SS_COUNT; i++) m[i] = (SH_MENU_ITEM){ ShSaverNames[i], CMD_SAVER + (int)i, FALSE, ShSaverKind == i, .Radio = TRUE };
        Combo(w, m, SS_COUNT, SaverRect(c));
    } else if (id == DS_PREVIEW && ShSaverKind != SS_NONE) ShStartScreenSaver(ShSaverKind);
    else if ((id == DS_WAITUP || id == DS_WAITDOWN) && ShSaverKind != SS_NONE) {
        ShSaverWait = CLAMP((LONG)ShSaverWait + (id == DS_WAITUP ? 1 : -1), 1, 999);
        Dirty = TRUE;
    } else if (id == DS_SCHEME) {
        static CHAR own[] = "(Your own colors)";
        int now = SchemeNow(), n = 0;
        for (int i = 0; i < SCHEME_COUNT; i++) m[n++] = (SH_MENU_ITEM){ Schemes[i].Name, CMD_SCHEME + i, FALSE, now == i, .Radio = TRUE };
        if (now < 0) m[n++] = (SH_MENU_ITEM){ own, 0, TRUE, TRUE, .Radio = TRUE };
        Combo(w, m, (ULONG)n, SchemeRect(c));
    } else if (id == DS_ITEM) {
        for (int i = 0; i < IT_COUNT; i++) m[i] = (SH_MENU_ITEM){ ItemNames[i], CMD_ITEM + i, FALSE, Item == i, .Radio = TRUE };
        Combo(w, m, IT_COUNT, ItemRect(c));
    } else if (id >= DS_SWATCH && id < DS_SWATCH + 20) SetItemColor(Item, Palette[id - DS_SWATCH]);
    else if (id == DS_DEPTH) {
        static const ULONG d[5] = { 2, 16, 256, 24, 32 };
        for (int i = 0; i < 5; i++) m[i] = (SH_MENU_ITEM){ ShColorDepthName(d[i]), CMD_DEPTH + (int)d[i], FALSE, ShColorDepth == d[i], .Radio = TRUE };
        Combo(w, m, 5, DepthRect(c));
    } else if (id == DS_AREA && (Modes.CanChange || Modes.AtStartup) && Modes.Count)
        Pending = Cl99SliderPos(AreaRect(c), x, Modes.Count - 1);
    else if (id == DS_THEME) {
        int n = 0;
        for (ULONG t = 0; t < SH_THEME_COUNT && n < 24; t++)
            if (ShThemes[t].Name && ShThemeAllowed(t)) m[n++] = (SH_MENU_ITEM){ ShThemes[t].Name, CMD_THEME + (int)t, FALSE, ShSettings.Theme == t, .Radio = TRUE };
        RECT tr = ThemeComboRect(c); tr.top += 4; tr.bottom += 4;
        Combo(w, m, (ULONG)n, tr);
    } else if (id == DS_WINSTYLE) {
        if (ShStyle != STYLE_LUNA) { ShApplyThemeEx(FirstTheme(TRUE)); }
        else {
            m[0] = (SH_MENU_ITEM){ "Windows XP style", CMD_WINSTYLE, FALSE, TRUE, .Radio = TRUE };
            m[1] = (SH_MENU_ITEM){ "Windows Classic style", CMD_WINSTYLE + 1, FALSE, FALSE, .Radio = TRUE };
            Combo(w, m, 2, WinStyleRect(c));
        }
    } else if (id == DS_XPSCHEME) {
        int n = 0;
        for (ULONG t = 0; t < SH_THEME_COUNT && n < 8; t++)
            if (IsLunaTheme(t) && ShThemeAllowed(t)) m[n++] = (SH_MENU_ITEM){ !strcmp(ShThemes[t].Name, "Blue") ? "Default (blue)" : ShThemes[t].Name, CMD_XPSCHEME + (int)t, FALSE, ShSettings.Theme == t, .Radio = TRUE };
        Combo(w, m, (ULONG)n, XpSchemeRect(c));
    }
    else if (id == DS_ANIM) { ShAnimations = !ShAnimations; ShSaveSettings(); }
    else if (id == DS_CLEARTYPE) { Apxw.ClearType = !Apxw.ClearType; ShSaveSettings(); ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height)); }
    else if (id == DS_FOLLOW && ShProductInstalled("Apex Guest Additions")) { ShAutoResize = !ShAutoResize; ShSaveSettings(); }
    else if (id == DS_3D) Toggle3d(w);
    ShInvalidateWindow(w);
}

/* dragging the screen area's slider */
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id != DS_AREA || !(Modes.CanChange || Modes.AtStartup) || !Modes.Count) return;
    ULONG p = Cl99SliderPos(AreaRect(ShClientRect(w)), x, Modes.Count - 1);
    if (p != Pending) { Pending = p; ShInvalidateWindow(w); }
}

static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_RES && Cmd < CMD_RES + (int)Modes.Count) Pending = (ULONG)(Cmd - CMD_RES);
    else if (Cmd >= CMD_DEPTH && Cmd <= CMD_DEPTH + 300) ShSetColorDepth((ULONG)(Cmd - CMD_DEPTH));     /* at once, as before */
    else if (Cmd >= CMD_POS && Cmd < CMD_POS + 5) { ShAppearance.WallPos = (ULONG)(Cmd - CMD_POS); Dirty = TRUE; ShApplyAppearance(TRUE); }
    else if (Cmd >= CMD_SAVER && Cmd < CMD_SAVER + SS_COUNT) { ShSaverKind = (ULONG)(Cmd - CMD_SAVER); Dirty = TRUE; }
    else if (Cmd >= CMD_SCHEME && Cmd < CMD_SCHEME + SCHEME_COUNT) PickScheme(Cmd - CMD_SCHEME);
    else if (Cmd >= CMD_ITEM && Cmd < CMD_ITEM + IT_COUNT) Item = Cmd - CMD_ITEM;
    else if (Cmd >= CMD_THEME && Cmd < CMD_THEME + SH_THEME_COUNT && Cmd - CMD_THEME < 60) ShApplyThemeEx((ULONG)(Cmd - CMD_THEME));
    else if (Cmd == CMD_WINSTYLE + 1) ShApplyThemeEx(FirstTheme(FALSE));          /* Windows Classic style: Classic Y2K */
    else if (Cmd >= CMD_XPSCHEME && Cmd < CMD_XPSCHEME + SH_THEME_COUNT && Cmd - CMD_XPSCHEME < 40) ShApplyThemeEx((ULONG)(Cmd - CMD_XPSCHEME));
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    if (Page != P_BACK) return;
    WallTop = CLAMP(WallTop - Delta / 120, 0, MAX(0, WallCount - WALL_ROWS));
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { Commit(); ApplyMode(TRUE); }
    else if (k->Code == 0x01 && !k->E0) { Revert(); ShCloseWindow(w); }
    else if (k->Code == 0x0F) { Page = (Page + (k->Shift ? P_COUNT - 1 : 1)) % P_COUNT; ShInvalidateWindow(w); }      /* Tab: the next page */
    else if (Page == P_BACK && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        int i = WallSelected() + (k->Code == 0x50 ? 1 : -1);
        if (i >= 0 && i < WallCount) {
            PickWall(i);
            if (i < WallTop) WallTop = i;
            if (i >= WallTop + WALL_ROWS) WallTop = i - WALL_ROWS + 1;
        }
        ShInvalidateWindow(w);
    }
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Revert();                                   /* the X is Cancel */
    return TRUE;
}

static VOID Opened(PSHWINDOW w)
{
    if (!NT_SUCCESS(ApxwQueryModes(&Modes)) || !Modes.Count) {
        Modes.Count = 1;
        Modes.CanChange = FALSE;
        Modes.Modes[0].Width = (USHORT)Apxw.Video.Width;
        Modes.Modes[0].Height = (USHORT)Apxw.Video.Height;
    }
    Pending = CurrentIndex();
    SavedLook = ShAppearance;
    SavedSaver = ShSaverKind;
    SavedWait = ShSaverWait;
    Dirty = FALSE;
    BuildWalls();
    int sel = WallSelected();
    WallTop = sel >= WALL_ROWS ? sel - WALL_ROWS + 1 : 0;
    /* on a small screen (800 x 600), keep the buttons on it */
    RECT wa = ShWorkArea();
    LONG hh = w->Rect.bottom - w->Rect.top;
    if (w->Rect.bottom > wa.bottom) { w->Rect.top = MAX(wa.top, wa.bottom - hh); w->Rect.bottom = w->Rect.top + hh; }
}

/* Control Panel's Display opens the Background; Settings and Colors open their own page */
VOID DisplayOpenAt(int Which)
{
    Page = CLAMP(Which, 0, P_COUNT - 1);
    ShOpenWindow(&DisplayWindow);
    ShBringToFront(&DisplayWindow);
    ShInvalidateWindow(&DisplayWindow);
}

/* ------------------------------------------------------------ "Do you want to keep these display settings?" */
static RECT KeepButton(RECT c, int Id) { return MakeRect((c.left + c.right) / 2 - 81 + (Id - KP_KEEP) * 87, c.bottom - 36, 75, 23); }

static VOID PaintKeep(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    if (ShIcons.MbQuestion) GdiDrawImage(s, ShIcons.MbQuestion, c.left + 18, c.top + 18, 255);
    FontDraw(s, Apxw.FontUi, c.left + 66, c.top + 32, "You have changed your display settings. Do you want to keep them?", BLACK);
    _snprintf(KeepText, sizeof(KeepText), Keep3d ? "Going back to the 2D desktop in %d second%s." :
              "Going back to the previous screen area in %d second%s.", (int)KeepLeft, KeepLeft == 1 ? "" : "s");
    FontDraw(s, Apxw.FontUi, c.left + 66, c.top + 56, KeepText, BLACK);
    Cl99Button(s, KeepButton(c, KP_KEEP), "Yes", w->Pressed == KP_KEEP, FALSE, TRUE);
    Cl99Button(s, KeepButton(c, KP_REVERT), "No", w->Pressed == KP_REVERT, TRUE, TRUE);
}

static int HitKeep(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int id = KP_KEEP; id <= KP_REVERT; id++) { RECT r = KeepButton(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID FinishKeep(BOOLEAN Keep)
{
    ShCloseWindow(&KeepWindow);
    if (Keep3d) {
        if (Keep) ShAccelerate3d = TRUE;
        else Vid3dEnableDesktop(FALSE, (ULONG)Apxw.Width, (ULONG)Apxw.Height);
        ShSaveSettings();
        ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
        ShInvalidateWindow(&DisplayWindow);
        return;
    }
    if (Keep) {
        ShSavedResW = Apxw.Video.Width;
        ShSavedResH = Apxw.Video.Height;
        ShSaveSettings();
        if (CloseAfterKeep) ShCloseWindow(&DisplayWindow);
    } else {
        ShChangeResolution(OldW, OldH);
        Center(&DisplayWindow);
        Pending = CurrentIndex();
        ShInvalidateWindow(&DisplayWindow);
    }
}

static VOID ClickKeep(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == KP_KEEP) FinishKeep(TRUE);
    else if (id == KP_REVERT) FinishKeep(FALSE);
}

static VOID KeyKeep(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (k->Code == 0x01 && !k->E0) FinishKeep(FALSE);
    else if (k->Code == 0x1C) FinishKeep(FALSE);           /* Enter = the default, Revert, like Windows */
    else if (k->Ch == 'y' || k->Ch == 'Y') FinishKeep(TRUE);
    else if (k->Ch == 'n' || k->Ch == 'N') FinishKeep(FALSE);
}

static BOOLEAN QueryCloseKeep(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    FinishKeep(FALSE);
    return FALSE;
}

static VOID TickKeep(PSHWINDOW w)
{
    LONG left = 15 - (LONG)((ShTicks() - KeepStarted) / 1000);
    if (left != KeepLeft) {
        KeepLeft = left;
        if (left <= 0) { FinishKeep(FALSE); return; }
        ShInvalidate(ShClientRect(w));
    }
}

VOID DisplayInitialize(VOID)
{
    SHWINDOW *w = &DisplayWindow;
    w->Title = "Display Properties";
    w->Icon = ShIcons.Display16;
    w->Rect = MakeRect(240, 60, 410 + 2 * FRAME, 462 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
    w->Wheel = Wheel;
    w->MenuCommand = Menu;
    w->Opened = Opened;
    w->QueryClose = QueryClose;

    w = &KeepWindow;
    w->Title = "Display Settings";
    w->Rect = MakeRect(0, 0, 470 + 2 * FRAME, 120 + TITLE_H + FRAME);
    w->Dialog = TRUE;
    w->FixedSize = TRUE;
    w->Paint = PaintKeep;
    w->HitTest = HitKeep;
    w->Click = ClickKeep;
    w->Key = KeyKeep;
    w->Tick = TickKeep;
    w->QueryClose = QueryCloseKeep;
    ShRegisterWindow(w);
}
