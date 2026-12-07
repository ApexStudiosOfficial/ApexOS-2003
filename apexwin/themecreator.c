/*
 * themecreator.c - Theme Creator (ApexOS Ultimate, Milestone 25): make a theme of your own on
 * top of one of the families (Aero, Fluent, Metro, Kid's Toy, Classic): its name, the window
 * glass, taskbar and highlight colours, light or dark windows, the desktop picture or colour,
 * how strong the glass is, and which Start menu it brings. A preview shows it as you go.
 *
 *   Try It       installs it for this session and switches to it
 *   Save As...   writes a .apxtheme file (themefile.c), picture and all, to share
 *   Save and Install   writes it, then installs it like opening the file would
 *
 * Any edition but Server can install the files; only Ultimate has the program.
 */
#include "shell.h"

SHWINDOW ThemeCreatorWindow;

enum {
    TC_NAME = EL_FIRST, TC_DESC, TC_BASE, TC_DARK, TC_SWATCH,          /* TC_SWATCH + 0..3 */
    TC_PALETTE = 40,                                                   /* + 0..23 */
    TC_CUSTOM = 70, TC_SLIDER, TC_TRANSP, TC_MENU, TC_BROWSE, TC_NOPIC,
    TC_OPEN, TC_SAVE, TC_INSTALL, TC_TRY,
    CMD_BASE = 200, CMD_MENU = 220,
};

static SH_THEME_DEF Def;
static PVOID Wall;                     /* the picture's bytes (pool) */
static WCHAR WallName[80];
static PSURFACE Preview;                /* the picture at the preview's size */
static LONG PreviewW, PreviewH;
static SH_EDIT EdName, EdDesc;
static int Focus = 0;                   /* 0 the name, 1 the description, -1 neither */
static int SelColor;                    /* which colour the palette sets: glass, taskbar, highlights, desktop */
static BOOLEAN CaretOn = TRUE;
static CHAR Status[160];
static WCHAR SavedPath[260];

static const ULONG Palette[24] = {
    RGB(0, 120, 215), RGB(16, 110, 190), RGB(0, 99, 177), RGB(45, 125, 154), RGB(0, 153, 188), RGB(0, 183, 195),
    RGB(0, 178, 148), RGB(16, 124, 16), RGB(73, 130, 5), RGB(132, 117, 69), RGB(255, 185, 0), RGB(247, 99, 12),
    RGB(202, 80, 16), RGB(218, 59, 1), RGB(232, 17, 35), RGB(194, 57, 179), RGB(136, 23, 152), RGB(107, 105, 214),
    RGB(76, 74, 72), RGB(105, 121, 126), RGB(30, 30, 34), RGB(0, 32, 96), RGB(192, 192, 192), RGB(245, 245, 245),
};
static PCSTR const ColorNames[4] = { "Window glass", "Taskbar", "Highlights", "Desktop colour" };

static PUCHAR ColorBytes(int i) { return i == 0 ? Def.Tint : i == 1 ? Def.Taskbar : Def.Accent; }
static ULONG GetColor(int i)
{
    if (i == 3) return Def.Background ? (Def.Background & 0xFFFFFF) : RGB(0, 128, 128);
    PUCHAR b = ColorBytes(i);
    return RGB(b[0], b[1], b[2]);
}
static VOID SetColor(int i, ULONG c)
{
    if (i == 3) { Def.Background = (c & 0xFFFFFF) | 0xFF000000; return; }
    PUCHAR b = ColorBytes(i);
    b[0] = (UCHAR)(c >> 16); b[1] = (UCHAR)(c >> 8); b[2] = (UCHAR)c;
}

/* start from the theme in use */
static VOID StartFrom(ULONG Index)
{
    const APX_THEME *t = &ShThemes[Index < SH_THEME_COUNT && ShThemes[Index].Name ? Index : 0];
    memset(&Def, 0, sizeof(Def));
    _snprintf(Def.Name, sizeof(Def.Name), "My %s", t->Name);
    strcpy(Def.Description, "");
    strncpy(Def.Author, ShUserName[0] ? ShUserName : "Someone", sizeof(Def.Author) - 1);
    Def.Style = STYLE_CLASSIC;              /* (Apex99: Classic's the one family) */
    Def.Dark = t->Dark;
    memcpy(Def.Tint, t->Tint, 3); memcpy(Def.Taskbar, t->Taskbar, 3); memcpy(Def.Accent, t->Accent, 3);
    Def.Intensity = (UCHAR)ShSettings.Intensity;
    Def.Transparency = ShSettings.Transparency;
    Def.MenuStyle = SMS_DEFAULT;
    Def.Background = 0;
    if (Wall) { ExFreePool(Wall); Wall = NULL; }
    Def.WallData = NULL;
    Def.WallSize = 0;
    WallName[0] = 0;
    PVOID d;
    ULONG n;
    /* the theme's picture comes along */
    if ((t->Custom && ShCustomThemePicture(Index, &d, &n)) || (t->Wallpaper && NT_SUCCESS(IoReadWholeFile(t->Wallpaper, &d, &n)))) {
        Wall = d;
        Def.WallData = d;
        Def.WallSize = n;
        _snwprintf(WallName, ARRAYSIZE(WallName), L"%s", t->Custom ? L"(the theme's picture)" : ShLeafName(t->Wallpaper));
    }
    ShEditSet(&EdName, Def.Name, TRUE);
    ShEditSet(&EdDesc, "", FALSE);
    if (Preview) { GdiFreeSurface(Preview); Preview = NULL; }
    SavedPath[0] = 0;
}

static VOID SyncText(VOID)
{
    strncpy(Def.Name, EdName.Text, sizeof(Def.Name) - 1);
    Def.Name[sizeof(Def.Name) - 1] = 0;
    strncpy(Def.Description, EdDesc.Text, sizeof(Def.Description) - 1);
    Def.Description[sizeof(Def.Description) - 1] = 0;
}

/* ------------------------------------------------------------ layout */
#define LX(c) ((c).left + 20)
#define CX(c) ((c).left + 140)
static RECT NameRect(RECT c) { return MakeRect(CX(c), c.top + 62, 220, 24); }
static RECT DescRect(RECT c) { return MakeRect(CX(c), c.top + 94, 220, 24); }
static RECT BaseRect(RECT c) { return MakeRect(CX(c), c.top + 126, 220, 26); }
static RECT DarkRect(RECT c) { return MakeRect(CX(c), c.top + 160, 200, 18); }
static RECT SwatchRect(RECT c, int i) { return MakeRect(CX(c), c.top + 214 + i * 30, 48, 22); }
static RECT PalRect(RECT c, int i) { return MakeRect(LX(c) + (i % 12) * 28, c.top + 340 + (i / 12) * 26, 24, 22); }
static RECT CustomRect(RECT c) { return MakeRect(LX(c) + 12 * 28 + 2, c.top + 340, 24, 48); }
static RECT SliderRect(RECT c) { return MakeRect(CX(c), c.top + 406, 170, 20); }
static RECT TranspRect(RECT c) { return MakeRect(CX(c), c.top + 434, 220, 18); }
static RECT MenuRect(RECT c) { return MakeRect(CX(c), c.top + 462, 220, 26); }
static RECT PrevRect(RECT c) { LONG w = c.right - c.left - 420 - 20; return MakeRect(c.left + 420, c.top + 82, w, w * 10 / 16); }
static RECT BrowseRect(RECT c) { RECT p = PrevRect(c); return MakeRect(p.left, p.bottom + 40, 96, 26); }
static RECT NoPicRect(RECT c) { RECT p = PrevRect(c); return MakeRect(p.left + 104, p.bottom + 40, 96, 26); }
static RECT BtnRect(RECT c, int i)       /* Open, Save As, Try It, Save and Install */
{
    static const LONG w[4] = { 86, 96, 86, 136 };
    LONG x = c.right - 16;
    for (int k = 3; k >= i; k--) x -= w[k] + 8;
    return MakeRect(x + 8, c.bottom - 42, w[i], 28);
}

/* ------------------------------------------------------------ painting */
static VOID Label(PSURFACE s, RECT c, LONG y, PCSTR t) { FontDraw(s, Apxw.FontUi, LX(c), y, t, RGB(30, 36, 46)); }

static VOID PaintPreview(PSURFACE s, RECT p)
{
    LONG w = p.right - p.left, h = p.bottom - p.top;
    if (Def.WallSize && (!Preview || PreviewW != w || PreviewH != h)) {
        if (Preview) GdiFreeSurface(Preview);
        Preview = ImgDecodeBitmapScaled(Def.WallData, Def.WallSize, w, h);
        PreviewW = w; PreviewH = h;
    }
    RECT old = s->Clip, cl;
    if (!IntersectRect(&cl, &old, &p)) return;
    GdiSetClip(s, &cl);
    if (Def.WallSize && Preview) GdiBlit(s, p.left, p.top, Preview);
    else GdiFillRect(s, p, GetColor(3) | 0xFF000000);
    ULONG tint = GetColor(0), bar = GetColor(1), acc = GetColor(2);
    UCHAR st = Def.Style;
    /* a window */
    RECT win = MakeRect(p.left + w / 8, p.top + h / 9, w * 5 / 8, h * 5 / 9);
    LONG th = 18;
    ULONG glassA = 90 + Def.Intensity * 150 / 100;
    switch (st) {
    case STYLE_CLASSIC:
        GdiFillRect(s, win, RGB(192, 192, 192));
        GdiGradientRect(s, MakeRect(win.left + 3, win.top + 3, win.right - win.left - 6, th - 2), tint, ShMix(tint, RGB(255, 255, 255), 120));
        break;
    case STYLE_LUNA:
        GdiRoundRect(s, MakeRect(win.left, win.top, win.right - win.left, th + 4), 6, ShMix(tint, RGB(255, 255, 255), 90), tint);
        GdiFillRect(s, MakeRect(win.left, win.top + th, win.right - win.left, win.bottom - win.top - th), tint);
        break;
    case STYLE_METRO:
        GdiFillRect(s, win, tint | 0xFF000000);
        break;
    case STYLE_FLUENT:
        GdiRoundRect(s, win, 6, Def.Dark ? RGB(44, 44, 48) : RGB(240, 242, 246), Def.Dark ? RGB(36, 36, 40) : RGB(232, 236, 242));
        break;
    default:                                                     /* Aero: coloured glass */
        GdiRoundRect(s, win, 6, ((Def.Transparency ? glassA : 255) << 24) | ShMix(tint, RGB(255, 255, 255), 60),
                     ((Def.Transparency ? glassA : 255) << 24) | tint);
        GdiRoundFrame(s, win, 6, ARGB(160, 255, 255, 255));
        break;
    }
    ULONG titleInk = st == STYLE_FLUENT && !Def.Dark ? RGB(20, 20, 20) : RGB(255, 255, 255);
    FontDraw(s, Apxw.FontSmall, win.left + 8, win.top + 14, Def.Name[0] ? Def.Name : "Untitled", titleInk);
    RECT body = MakeRect(win.left + (st == STYLE_FLUENT || st == STYLE_METRO ? 1 : 5), win.top + th + 2,
                         win.right - win.left - (st == STYLE_FLUENT || st == STYLE_METRO ? 2 : 10), win.bottom - win.top - th - 7);
    BOOLEAN dark = Def.Dark && (st == STYLE_FLUENT || st == STYLE_METRO);
    GdiFillRect(s, body, dark ? RGB(30, 30, 32) : RGB(255, 255, 255));
    ULONG ink = dark ? RGB(230, 230, 230) : RGB(30, 30, 30);
    for (int i = 0; i < 4; i++) {
        RECT row = MakeRect(body.left + 4, body.top + 6 + i * 16, body.right - body.left - 8, 15);
        if (i == 1) GdiFillRect(s, row, acc | 0xFF000000);
        FontDraw(s, Apxw.FontSmall, row.left + 4, row.top + 11, i == 0 ? "Documents" : i == 1 ? "Selected item" : i == 2 ? "Pictures" : "Music",
                 i == 1 ? RGB(255, 255, 255) : ink);
    }
    /* the taskbar */
    LONG tb = MAX(14, h / 12);
    RECT bar_r = MakeRect(p.left, p.bottom - tb, w, tb);
    if (st == STYLE_CLASSIC) { GdiFillRect(s, bar_r, RGB(192, 192, 192)); GdiFillRect(s, MakeRect(p.left, bar_r.top, w, 1), RGB(255, 255, 255)); }
    else GdiFillRect(s, bar_r, ((st == STYLE_AERO && Def.Transparency ? 200u : 255u) << 24) | bar);
    LONG ox = st == STYLE_FLUENT ? p.left + w / 2 - tb * 2 : p.left + 4;
    if (st == STYLE_LUNA) GdiRoundRect(s, MakeRect(p.left, bar_r.top, tb * 3, tb), 4, RGB(80, 170, 80), RGB(40, 130, 40));
    else GdiDrawImageScaled(s, Apxw.Orb, MakeRect(ox, bar_r.top + 1, tb - 2, tb - 2), 255);
    for (int i = 0; i < 3; i++) GdiFillRect(s, MakeRect(ox + tb + 6 + i * (tb + 4), bar_r.top + 3, tb - 4, tb - 6), ARGB(110, 255, 255, 255));
    GdiFillRect(s, MakeRect(ox + tb + 6, bar_r.bottom - 2, tb - 4, 2), acc | 0xFF000000);
    GdiSetClip(s, &old);
    GdiRoundFrame(s, InflateRectR(p, 1), 0, RGB(120, 130, 145));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(250, 251, 253));
    FontDraw(s, Apxw.FontUiBold, LX(c), c.top + 24, "Create a theme", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, LX(c), c.top + 42, "Build on a family, pick its colours and picture, then save it to share or install it.", RGB(96, 104, 116));

    Label(s, c, c.top + 79, "Theme name:");
    ShEditPaint(s, NameRect(c), &EdName, Focus == 0, CaretOn);
    Label(s, c, c.top + 111, "Description:");
    ShEditPaint(s, DescRect(c), &EdDesc, Focus == 1, CaretOn);
    Label(s, c, c.top + 144, "Based on:");
    CHAR base[48];
    _snprintf(base, sizeof(base), "%s", ShStyleNames[Def.Style]);
    ShDrawCombo(s, BaseRect(c), base, w->Hot == TC_BASE, TRUE);
    RECT dr = DarkRect(c);
    ShDrawCheckbox(s, dr.left, dr.top, Def.Dark, w->Hot == TC_DARK);
    FontDraw(s, Apxw.FontUi, dr.left + 22, dr.top + 13, "Dark windows", RGB(30, 36, 46));

    FontDraw(s, Apxw.FontUiBold, LX(c), c.top + 204, "Colours", ShColors.Heading);
    for (int i = 0; i < 4; i++) {
        RECT r = SwatchRect(c, i);
        if (i == SelColor) GdiRoundRect(s, MakeRect(LX(c) - 6, r.top - 3, r.right - LX(c) + 120, r.bottom - r.top + 6), 3, RGB(221, 236, 252), RGB(221, 236, 252));
        Label(s, c, r.top + 16, ColorNames[i]);
        GdiFillRect(s, r, GetColor(i) | 0xFF000000);
        GdiRoundFrame(s, r, 0, w->Hot == TC_SWATCH + i ? ShColors.Accent : RGB(120, 130, 145));
        CHAR hex[16];
        ULONG v = GetColor(i);
        _snprintf(hex, sizeof(hex), i == 3 && !Def.Background ? "(not used)" : "#%02X%02X%02X", (v >> 16) & 255, (v >> 8) & 255, v & 255);
        if (i == 3 && Def.Background) _snprintf(hex, sizeof(hex), "#%02X%02X%02X", (v >> 16) & 255, (v >> 8) & 255, v & 255);
        FontDraw(s, Apxw.FontSmall, r.right + 10, r.top + 15, i == 3 && Def.WallSize ? "(the picture covers it)" : hex, RGB(96, 104, 116));
    }
    for (int i = 0; i < 24; i++) {
        RECT r = PalRect(c, i);
        GdiFillRect(s, r, Palette[i] | 0xFF000000);
        GdiRoundFrame(s, r, 0, w->Hot == TC_PALETTE + i ? RGB(0, 0, 0) : RGB(170, 176, 186));
    }
    RECT cr = CustomRect(c);
    ShDrawButton(s, cr, "...", w->Hot == TC_CUSTOM, w->Pressed == TC_CUSTOM);

    Label(s, c, c.top + 421, "Glass intensity:");
    RECT sl = SliderRect(c);
    GdiFillRect(s, MakeRect(sl.left, sl.top + 9, sl.right - sl.left, 3), RGB(190, 196, 206));
    GdiFillRect(s, MakeRect(sl.left, sl.top + 9, (sl.right - sl.left) * Def.Intensity / 100, 3), ShColors.Accent);
    LONG kx = sl.left + (sl.right - sl.left) * Def.Intensity / 100;
    GdiRoundRect(s, MakeRect(kx - 5, sl.top + 2, 10, 17), 3, RGB(250, 250, 250), RGB(220, 224, 230));
    GdiRoundFrame(s, MakeRect(kx - 5, sl.top + 2, 10, 17), 3, RGB(110, 120, 135));
    CHAR pct[8];
    _snprintf(pct, sizeof(pct), "%u%%", Def.Intensity);
    FontDraw(s, Apxw.FontUi, sl.right + 12, sl.top + 15, pct, RGB(30, 36, 46));
    RECT tr = TranspRect(c);
    ShDrawCheckbox(s, tr.left, tr.top, Def.Transparency, w->Hot == TC_TRANSP);
    FontDraw(s, Apxw.FontUi, tr.left + 22, tr.top + 13, "Transparent glass", RGB(30, 36, 46));
    Label(s, c, c.top + 480, "Start menu:");
    ShDrawCombo(s, MenuRect(c), Def.MenuStyle == SMS_CLASSIC ? "Classic (Windows 95)" : "The family's own", w->Hot == TC_MENU, TRUE);

    RECT p = PrevRect(c);
    FontDraw(s, Apxw.FontUiBold, p.left, c.top + 74, "Preview", ShColors.Heading);
    PaintPreview(s, p);
    FontDraw(s, Apxw.FontUiBold, p.left, p.bottom + 26, "Desktop picture", ShColors.Heading);
    CHAR wn[96];
    if (Def.WallSize) ShUtf16ToUtf8(wn, sizeof(wn), WallName, (ULONG)wcslen(WallName));
    else strcpy(wn, "None: the desktop colour");
    FontDrawFit(s, Apxw.FontSmall, p.left + 120, p.bottom + 26, wn, RGB(96, 104, 116), p.right - p.left - 120);
    ShDrawButton(s, BrowseRect(c), "Browse...", w->Hot == TC_BROWSE, w->Pressed == TC_BROWSE);
    if (Def.WallSize) ShDrawButton(s, NoPicRect(c), "No picture", w->Hot == TC_NOPIC, w->Pressed == TC_NOPIC);
    else ShDrawFlatButton(s, NoPicRect(c), "No picture", FALSE, FALSE, FALSE);
    FontDrawFit(s, Apxw.FontSmall, p.left, p.bottom + 86, "Themes are saved as .apxtheme files with their picture inside.",
                RGB(110, 118, 130), p.right - p.left);
    FontDrawFit(s, Apxw.FontSmall, p.left, p.bottom + 100, "Open one on any edition of ApexOS 2003 but Server to install it.",
                RGB(110, 118, 130), p.right - p.left);

    GdiFillRect(s, MakeRect(c.left, c.bottom - 56, c.right - c.left, 1), RGB(220, 224, 230));
    if (Status[0]) FontDrawFit(s, Apxw.FontUi, LX(c), c.bottom - 23, Status, RGB(40, 110, 60), BtnRect(c, 0).left - LX(c) - 10);
    static PCSTR const names[4] = { "Open...", "Save As...", "Try It", "Save and Install" };
    static const int ids[4] = { TC_OPEN, TC_SAVE, TC_TRY, TC_INSTALL };
    for (int i = 0; i < 4; i++) ShDrawButton(s, BtnRect(c, i), names[i], w->Hot == ids[i], w->Pressed == ids[i]);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
#define HIT(R, ID) do { r = (R); if (PtInRect(&r, x, y)) return (ID); } while (0)
    HIT(NameRect(c), TC_NAME);
    HIT(DescRect(c), TC_DESC);
    HIT(BaseRect(c), TC_BASE);
    HIT(DarkRect(c), TC_DARK);
    for (int i = 0; i < 4; i++) HIT(MakeRect(LX(c), SwatchRect(c, i).top, 340, 22), TC_SWATCH + i);
    for (int i = 0; i < 24; i++) HIT(PalRect(c, i), TC_PALETTE + i);
    HIT(CustomRect(c), TC_CUSTOM);
    HIT(InflateRectR(SliderRect(c), 4), TC_SLIDER);
    HIT(TranspRect(c), TC_TRANSP);
    HIT(MenuRect(c), TC_MENU);
    HIT(BrowseRect(c), TC_BROWSE);
    HIT(NoPicRect(c), TC_NOPIC);
    static const int ids[4] = { TC_OPEN, TC_SAVE, TC_TRY, TC_INSTALL };
    for (int i = 0; i < 4; i++) HIT(BtnRect(c, i), ids[i]);
#undef HIT
    return 0;
}

/* ------------------------------------------------------------ actions */
static VOID SetStatus(PCSTR t) { strncpy(Status, t, sizeof(Status) - 1); Status[sizeof(Status) - 1] = 0; }

static BOOLEAN NameGiven(VOID)
{
    SyncText();
    if (Def.Name[0]) return TRUE;
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(&ThemeCreatorWindow, "Theme Creator", "Give the theme a name first.", MB_ICON_WARNING, ok, 1, 0, 0, NULL, NULL);
    return FALSE;
}

static VOID PictureChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    PVOID d;
    ULONG n;
    LONG pw, ph;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &d, &n))) { SetStatus("That picture couldn't be read."); return; }
    if (n > 12 * 1024 * 1024 || !ImgBitmapSize(d, n, &pw, &ph)) {
        ExFreePool(d);
        SetStatus("Pick a JPEG, PNG or BMP picture (up to 12 MB).");
        ShInvalidateWindow(&ThemeCreatorWindow);
        return;
    }
    if (Wall) ExFreePool(Wall);
    Wall = d;
    Def.WallData = d;
    Def.WallSize = n;
    wcsncpy(WallName, ShLeafName(Path), ARRAYSIZE(WallName) - 1);
    if (Preview) { GdiFreeSurface(Preview); Preview = NULL; }
    SetStatus("");
    ShInvalidateWindow(&ThemeCreatorWindow);
}

static BOOLEAN InstallAfterSave;
static VOID SaveChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    NTSTATUS st = ShWriteThemeFile(Path, &Def);
    if (!NT_SUCCESS(st)) {
        CHAR m[120];
        _snprintf(m, sizeof(m), "The theme couldn't be saved (error %08X).", st);
        ShErrorBox(&ThemeCreatorWindow, "Theme Creator", m);
        return;
    }
    wcsncpy(SavedPath, Path, ARRAYSIZE(SavedPath) - 1);
    CHAR leaf[100], m[160];
    ShUtf16ToUtf8(leaf, sizeof(leaf), ShLeafName(Path), (ULONG)wcslen(ShLeafName(Path)));
    _snprintf(m, sizeof(m), "Saved as %s.", leaf);
    SetStatus(m);
    if (InstallAfterSave) ShOpenThemeFile(&ThemeCreatorWindow, Path);
    ShInvalidateWindow(&ThemeCreatorWindow);
}

static VOID OpenChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    SH_THEME_DEF t;
    PVOID data;
    if (!ShReadThemeFile(Path, &t, &data)) { ShErrorBox(&ThemeCreatorWindow, "Theme Creator", "This isn't an ApexOS 2003 theme file, or it's damaged."); return; }
    if (Wall) { ExFreePool(Wall); Wall = NULL; }
    Def = t;
    Def.WallData = NULL;
    Def.WallSize = 0;
    if (t.WallSize && (Wall = ExAllocatePoolWithTag(PagedPool, t.WallSize, 'mehT'))) {
        memcpy(Wall, t.WallData, t.WallSize);
        Def.WallData = Wall;
        Def.WallSize = t.WallSize;
        wcscpy(WallName, L"(the theme's picture)");
    }
    ExFreePool(data);
    ShEditSet(&EdName, Def.Name, TRUE);
    ShEditSet(&EdDesc, Def.Description, FALSE);
    if (Preview) { GdiFreeSurface(Preview); Preview = NULL; }
    wcsncpy(SavedPath, Path, ARRAYSIZE(SavedPath) - 1);
    SetStatus("");
    ShInvalidateWindow(&ThemeCreatorWindow);
}

static VOID SaveDialog(BOOLEAN Install)
{
    if (!NameGiven()) return;
    InstallAfterSave = Install;
    WCHAR folder[260], name[80];
    BOOLEAN docs = ShGetUserFolder(L"Documents", folder, ARRAYSIZE(folder), TRUE);
    ULONG n = 0;
    for (PCSTR p = Def.Name; *p && n < 60; p++) name[n++] = strchr("\\/:*?\"<>|", *p) ? '_' : (WCHAR)(UCHAR)*p;
    wcscpy(name + n, L".apxtheme");
    ShFileDialogEx(&ThemeCreatorWindow, TRUE, "Save Theme", docs ? folder : NULL, name, L"apxtheme", "ApexOS 2003 themes (*.apxtheme)", SaveChosen, NULL);
}

static VOID CustomAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    while (*Text == ' ' || *Text == '#') Text++;
    ULONG v = 0;
    int digits = 0;
    for (; *Text; Text++) {
        int d = *Text >= '0' && *Text <= '9' ? *Text - '0' : *Text >= 'a' && *Text <= 'f' ? *Text - 'a' + 10 : *Text >= 'A' && *Text <= 'F' ? *Text - 'A' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + (ULONG)d;
        digits++;
    }
    if (digits != 6) { SetStatus("Type a colour as six hex digits, like #3A7BD5."); ShInvalidateWindow(&ThemeCreatorWindow); return; }
    SetColor(SelColor, v);
    ShInvalidateWindow(&ThemeCreatorWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl); UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    SyncText();
    if (id == TC_NAME) { Focus = 0; ShEditClick(&EdName, NameRect(c), x); }
    else if (id == TC_DESC) { Focus = 1; ShEditClick(&EdDesc, DescRect(c), x); }
    else if (id == TC_BASE) {
        static SH_MENU_ITEM m[1];
        m[0] = (SH_MENU_ITEM){ ShStyleNames[STYLE_CLASSIC], CMD_BASE + STYLE_CLASSIC, FALSE, TRUE, .Radio = TRUE };     /* (Apex99: Classic only) */
        RECT r = BaseRect(c);
        ShShowPopupMenu(w, m, 1, r.left, r.bottom + 1);
    }
    else if (id == TC_DARK) Def.Dark = !Def.Dark;
    else if (id >= TC_SWATCH && id < TC_SWATCH + 4) SelColor = id - TC_SWATCH;
    else if (id >= TC_PALETTE && id < TC_PALETTE + 24) SetColor(SelColor, Palette[id - TC_PALETTE]);
    else if (id == TC_CUSTOM) {
        CHAR init[16], prompt[80];
        ULONG v = GetColor(SelColor);
        _snprintf(init, sizeof(init), "#%02X%02X%02X", (v >> 16) & 255, (v >> 8) & 255, v & 255);
        _snprintf(prompt, sizeof(prompt), "%s, as a hex colour (#RRGGBB):", ColorNames[SelColor]);
        ShInputBox(w, "Custom Colour", prompt, init, "OK", NULL, FALSE, CustomAnswer, NULL);
    }
    else if (id == TC_TRANSP) Def.Transparency = !Def.Transparency;
    else if (id == TC_MENU) {
        static SH_MENU_ITEM m[2];
        m[0] = (SH_MENU_ITEM){ "The family's own", CMD_MENU + SMS_DEFAULT, FALSE, Def.MenuStyle != SMS_CLASSIC, .Radio = TRUE };
        m[1] = (SH_MENU_ITEM){ "Classic (Windows 95)", CMD_MENU + SMS_CLASSIC, FALSE, Def.MenuStyle == SMS_CLASSIC, .Radio = TRUE };
        RECT r = MenuRect(c);
        ShShowPopupMenu(w, m, 2, r.left, r.bottom + 1);
    }
    else if (id == TC_BROWSE) {
        WCHAR folder[260];
        BOOLEAN pics = ShGetUserFolder(L"Pictures", folder, ARRAYSIZE(folder), FALSE);
        ShFileDialogEx(w, FALSE, "Choose a Desktop Picture", pics ? folder : NULL, NULL, NULL, "Pictures (JPEG, PNG, BMP)", PictureChosen, NULL);
    }
    else if (id == TC_NOPIC && Def.WallSize) {
        if (Wall) ExFreePool(Wall);
        Wall = NULL;
        Def.WallData = NULL;
        Def.WallSize = 0;
        if (!Def.Background) Def.Background = 0xFF000000 | RGB(0, 99, 140);
        SelColor = 3;
    }
    else if (id == TC_OPEN) {
        WCHAR folder[260];
        BOOLEAN docs = ShGetUserFolder(L"Documents", folder, ARRAYSIZE(folder), FALSE);
        ShFileDialogEx(w, FALSE, "Open Theme", docs ? folder : NULL, NULL, L"apxtheme", "ApexOS 2003 themes (*.apxtheme)", OpenChosen, NULL);
    }
    else if (id == TC_SAVE) SaveDialog(FALSE);
    else if (id == TC_INSTALL) SaveDialog(TRUE);
    else if (id == TC_TRY && NameGiven()) {
        LONG idx = ShInstallThemeDef(&Def);
        if (idx >= 0) {
            ShApplyThemeEx((ULONG)idx);
            CHAR m[120];
            _snprintf(m, sizeof(m), "\"%s\" is in use until you pick another theme. Save it to keep it.", Def.Name);
            SetStatus(m);
        } else SetStatus("There's no room for another theme.");
    }
    if (id != TC_NAME && id != TC_DESC && !(id >= TC_OPEN && id <= TC_TRY)) Focus = -1;
    ShInvalidateWindow(w);
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id != TC_SLIDER) return;
    RECT sl = SliderRect(ShClientRect(w));
    Def.Intensity = (UCHAR)CLAMP((x - sl.left) * 100 / (sl.right - sl.left), 0, 100);
    ShInvalidateWindow(w);
}

static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_BASE && Cmd < CMD_BASE + STYLE_COUNT) Def.Style = (UCHAR)(Cmd - CMD_BASE);
    if (Cmd == CMD_MENU + SMS_DEFAULT || Cmd == CMD_MENU + SMS_CLASSIC) Def.MenuStyle = (UCHAR)(Cmd - CMD_MENU);
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x0F && !k->E0) { Focus = Focus == 0 ? 1 : 0; ShInvalidateWindow(w); return; }   /* Tab */
    PSH_EDIT e = Focus == 0 ? &EdName : Focus == 1 ? &EdDesc : NULL;
    if (e && ShEditKey(e, k)) { CaretOn = TRUE; SyncText(); ShInvalidateWindow(w); }
}

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    ULONGLONG now = ShTicks();
    if (Focus >= 0 && now - last > ShCaretBlink) { last = now; CaretOn = !CaretOn; ShInvalidateWindow(w); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    StartFrom(ShSettings.Theme);
    Focus = 0;
    SelColor = 0;
    SetStatus("");
}

VOID ThemeCreatorInitialize(VOID)
{
    SHWINDOW *w = &ThemeCreatorWindow;
    w->Title = "Theme Creator";
    w->Icon = ShIcons.Palette16;
    w->Rect = MakeRect(90, 40, 820 + 2 * FRAME, 560 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
    w->Tick = Tick;
    w->MenuCommand = Menu;
    w->Opened = Opened;
}
