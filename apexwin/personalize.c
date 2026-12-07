/*
 * personalize.c - the Personalize window: pick a theme from one of the five
 * families (Fluent, Aero, Metro, Kid's Toy, Classic), set the colour intensity
 * and turn transparency on or off.
 * Changes apply immediately and are saved to C:\ApexOS\settings.ini.
 */
#include "shell.h"

enum { EL_THEME = 200, EL_PAGEPREV = 190, EL_PAGENEXT, EL_SLIDER = EL_FIRST + 24, EL_TRANSP, EL_DEFAULTS, EL_SOUNDS, EL_DARKAPPS, EL_LINK = 40, EL_TAB = 50,
       EL_BOOT = 60, EL_LOGIN, EL_LOGINLINK, EL_EXIT, EL_EXITPREVIEW, CMD_BOOT = 100, CMD_BOOTPREVIEW = 109, CMD_LOGIN = 110, CMD_EXIT = 120, CMD_ICONS = 140, CMD_DESKICON = 150 };

/* the boot and login screens (Milestone 26): the computer's settings, in logon.ini */
static ULONG BootStyle, LoginStyle;          /* LoginStyle: may be SCREEN_MATCH */
static BOOLEAN LoginBox;
static CHAR ScreenNote[160];
static PCSTR const ScreenShort[BOOT_STYLES] = { "Fluent", "Metro", "Metro 2015", "Aero", "Kid's Toy", "Classic", "Classic Y2K", "Classic 80s" };
static VOID ReadScreens(VOID) { BootStyle = ShBootScreenStyle(); LoginStyle = ShLoginScreenChoice(); LoginBox = ShLogonBoxStyle(); }

#define TILE_W  176
#define TILE_H  150
#define TILE_G  14

SHWINDOW PersonalizeWindow;

static PAPXIMAGE Thumbs[SH_THEME_COUNT];
static ULONG Family = STYLE_FLUENT;         /* the tab being shown */
#define FAMILY_CUSTOM STYLE_COUNT           /* the Custom tab (Milestone 29): installed themes, whatever their family */
static ULONG ThemeTab(ULONG Theme) { return ShThemes[Theme].Custom ? FAMILY_CUSTOM : ShThemes[Theme].Style; }
static const ULONG TabOrder[STYLE_COUNT] = { STYLE_FLUENT, STYLE_AERO, STYLE_METRO, STYLE_LUNA, STYLE_CLASSIC };

/* the themes in the family being shown */
static ULONG AllFamilyThemes(ULONG *Out)
{
    ULONG n = 0;
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) if (ThemeTab(i) == Family && ShThemeAllowed(i)) Out[n++] = i;
    return n;
}
/* six to a page (Apex Plus gives Aero eight): the page being shown */
#define PER_PAGE 6
static ULONG Page, PageFamily = (ULONG)-1;
static ULONG Pages(VOID) { ULONG l[SH_THEME_COUNT], n = AllFamilyThemes(l); return MAX(1u, (n + PER_PAGE - 1) / PER_PAGE); }
static ULONG FamilyThemes(ULONG *Out)
{
    ULONG all[SH_THEME_COUNT], n = AllFamilyThemes(all);
    if (PageFamily != Family) {                         /* a new tab: the page with the current theme */
        PageFamily = Family;
        Page = 0;
        for (ULONG i = 0; i < n; i++) if (all[i] == ShSettings.Theme) Page = i / PER_PAGE;
    }
    if (Page * PER_PAGE >= n) Page = 0;
    ULONG k = 0;
    for (ULONG i = Page * PER_PAGE; i < n && k < PER_PAGE; i++) Out[k++] = all[i];
    return k;
}

/* the families this edition has themes in, in tab order */
static ULONG Tabs(ULONG *Out)
{
    ULONG n = 0;
    for (int i = 0; i < STYLE_COUNT; i++) {
        BOOLEAN any = FALSE;
        for (ULONG t = 0; t < SH_THEME_COUNT && !any; t++) any = ThemeTab(t) == TabOrder[i] && ShThemeAllowed(t);
        if (any) Out[n++] = TabOrder[i];
    }
    for (ULONG t = 0; t < SH_THEME_COUNT; t++)               /* Custom: only once a theme has been installed */
        if (ShThemes[t].Custom && ShThemeAllowed(t)) { Out[n++] = FAMILY_CUSTOM; break; }
    return n;
}
static BOOLEAN ThumbsLoaded;
static ULONG DragStartIntensity;

/* ------------------------------------------------------------ layout */
static RECT TileRect(RECT c, ULONG i)
{
    /* rows of three, each row centred (five themes: three over two; six: three over three) */
    ULONG list[SH_THEME_COUNT];
    ULONG n = FamilyThemes(list), row = i / 3, inRow = MIN(3u, n > row * 3 ? n - row * 3 : 1u);
    LONG rowW = (LONG)inRow * TILE_W + ((LONG)inRow - 1) * TILE_G;
    LONG left = c.left + (c.right - c.left - rowW) / 2;
    LONG top = c.top + 100 + (LONG)row * (TILE_H + TILE_G);
    return MakeRect(left + (LONG)(i % 3) * (TILE_W + TILE_G), top, TILE_W, TILE_H);
}

static LONG GlassTop(RECT c) { return c.top + 100 + 2 * TILE_H + TILE_G + 16; }
static ULONG Tabs(ULONG *Out);
static RECT TabRect(RECT c, int i)
{
    ULONG t[STYLE_COUNT + 1], n = Tabs(t);
    LONG step = MIN(116L, (c.right - c.left - 40) / (LONG)MAX(n, 1u));
    return MakeRect(c.left + 24 + i * step, c.top + 62, step - 4, 26);
}
static RECT SwatchRect(RECT c) { return MakeRect(c.left + 24, GlassTop(c) + 22, 64, 46); }
static RECT TrackRect(RECT c) { return (RECT){ c.left + 230, GlassTop(c) + 34, c.right - 40, GlassTop(c) + 38 }; }
static RECT SliderHitRect(RECT c) { RECT t = TrackRect(c); return (RECT){ t.left - 10, t.top - 12, t.right + 10, t.bottom + 12 }; }
static RECT CheckRect(RECT c) { return MakeRect(c.left + 108, GlassTop(c) + 58, 200, 18); }
static RECT DarkRect(RECT c) { return MakeRect(c.left + 290, GlassTop(c) + 58, 170, 18); }
static RECT DefaultsRect(RECT c) { return MakeRect(c.right - 156, GlassTop(c) + 52, 140, 28); }
static LONG ScreensTop(RECT c) { return GlassTop(c) + 92; }
static RECT BootCombo(RECT c) { return MakeRect(c.left + 112, ScreensTop(c) + 18, 196, 26); }
static RECT LoginCombo(RECT c) { return MakeRect(c.left + 420, ScreensTop(c) + 18, MIN(196, c.right - c.left - 436), 26); }
static RECT LoginLink(RECT c) { return MakeRect(c.left + 24, ScreensTop(c) + 50, c.right - c.left - 48, 16); }
static RECT ExitCombo(RECT c) { return MakeRect(c.left + 160, ScreensTop(c) + 72, 248, 26); }
static RECT ExitPreview(RECT c) { return MakeRect(c.left + 420, ScreensTop(c) + 72, 90, 26); }
static PCSTR const ExitShort[EXIT_STYLES + 1] = { "Fluent", "Metro", "Metro 2015", "Aero", "Kid's Toy", "Classic", "Match the theme" };
static RECT PageArrow(RECT c, BOOLEAN Next) { return MakeRect(Next ? c.right - 30 : c.left + 8, c.top + 100 + TILE_H - 20, 22, 40 + TILE_G); }
static RECT LinkRect(RECT c, int i) { LONG w = (c.right - c.left - 32) / 5; return MakeRect(c.left + 16 + i * w, c.bottom - 58, w - 6, 50); }
static RECT StatusRectP(RECT c) { return MakeRect(c.left + 24, c.bottom - 74, c.right - c.left - 200, 14); }

static VOID LoadThumbs(VOID)
{
    if (ThumbsLoaded) return;
    ThumbsLoaded = TRUE;
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) {
        PVOID data;
        ULONG size;
        if (!ShThemes[i].Name || Thumbs[i]) continue;
        if (ShThemes[i].Custom) { Thumbs[i] = ShCustomThemeThumbnail(i, 160, 100); continue; }   /* Theme Creator's (Milestone 25) */
        if (ShThemes[i].Thumbnail && NT_SUCCESS(IoReadWholeFile(ShThemes[i].Thumbnail, &data, &size))) {
            Thumbs[i] = ImgFromBuffer(data, size);
            if (!Thumbs[i]) ExFreePool(data);
        }
    }
}

/* a theme was installed or removed (Theme Creator, Apex Plus): its pictures are read again */
VOID ShThemesChanged(VOID)
{
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) if (ShThemes[i].Custom || ShThemes[i].Plus || !ShThemes[i].Name) Thumbs[i] = NULL;
    ThumbsLoaded = FALSE;
    ShInvalidateWindow(&PersonalizeWindow);
}

/* ------------------------------------------------------------ painting */
static VOID PaintTile(PSHWINDOW w, PSURFACE s, RECT c, ULONG slot, ULONG i)
{
    RECT r = TileRect(c, slot);
    const APX_THEME *t = &ShThemes[i];
    BOOLEAN sel = ShSettings.Theme == i, hot = w->Hot == (int)(EL_THEME + i);
    ShDrawSelection(s, r, sel, hot);
    RECT img = MakeRect(r.left + 8, r.top + 8, 160, 120);
    if (Thumbs[i]) GdiDrawImage(s, Thumbs[i], img.left, img.top, 255);
    else GdiGradientRect(s, img, RGB(t->Accent[0], t->Accent[1], t->Accent[2]), RGB(t->Taskbar[0], t->Taskbar[1], t->Taskbar[2]));
    /* a tiny taskbar and window in the theme's own style, like the Windows 7 theme previews */
    GdiFillRect(s, MakeRect(img.left, img.bottom - 10, 160, 10), ARGB(220, t->Taskbar[0], t->Taskbar[1], t->Taskbar[2]));
    RECT mini = MakeRect(img.left + 92, img.top + 14, 56, 42);
    ULONG tint = RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
    switch (t->Style) {
    case STYLE_FLUENT:
        GdiRoundRect(s, mini, 4, t->Dark ? RGB(36, 36, 38) : RGB(243, 243, 245), t->Dark ? RGB(32, 32, 34) : RGB(240, 240, 242));
        GdiFillRect(s, MakeRect(mini.left + 2, mini.top + 9, 52, 31), RGB(250, 252, 255));
        GdiFillRect(s, MakeRect(img.left + 72, img.bottom - 8, 16, 6), ARGB(200, 255, 255, 255));    /* the centred icons */
        break;
    case STYLE_METRO:
        GdiFillRect(s, mini, t->Dark ? ShMix(RGB(43, 43, 43), tint, 120) : tint);
        GdiFillRect(s, MakeRect(mini.left + 2, mini.top + 9, 52, 31), RGB(250, 252, 255));
        break;
    case STYLE_LUNA:
        GdiRoundRect(s, mini, 3, ShMix(tint, RGB(255, 255, 255), 100), tint);
        GdiFillRect(s, MakeRect(mini.left + 2, mini.top + 9, 52, 31), RGB(250, 252, 255));
        GdiRoundRect(s, MakeRect(img.left, img.bottom - 10, 22, 10), 4, RGB(90, 180, 75), RGB(50, 130, 40));   /* start */
        break;
    case STYLE_CLASSIC:
        GdiFillRect(s, mini, RGB(192, 192, 192));
        StyBevel(s, mini, TRUE);
        GdiGradientRect(s, MakeRect(mini.left + 2, mini.top + 2, 52, 6), RGB(0, 0, 128), RGB(0, 0, 128));
        GdiFillRect(s, MakeRect(mini.left + 3, mini.top + 10, 50, 29), RGB(255, 255, 255));
        break;
    default:
        GdiRoundRect(s, mini, 3, ARGB(150, t->Tint[0], t->Tint[1], t->Tint[2]), ARGB(110, t->Tint[0], t->Tint[1], t->Tint[2]));
        GdiFillRect(s, MakeRect(mini.left + 3, mini.top + 9, 50, 30), RGB(250, 252, 255));
        GdiRoundFrame(s, mini, 3, ARGB(160, 255, 255, 255));
        break;
    }
    GdiRoundFrame(s, img, 0, ARGB(sel ? 200 : 90, 0, 0, 0));
    LONG nw = FontMeasure(sel ? Apxw.FontUiBold : Apxw.FontUi, t->Name);
    FontDraw(s, sel ? Apxw.FontUiBold : Apxw.FontUi, r.left + (TILE_W - nw) / 2, r.top + 143, t->Name, RGB(20, 30, 44));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    LoadThumbs();
    LONG x = c.left + 24;
    FontDraw(s, Apxw.FontUiBold, x, c.top + 28, "Change the look of your desktop", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, x, c.top + 48, "Pick a family, then click a theme to change the windows, wallpaper and taskbar at once.",
             RGB(96, 110, 126));
    /* the five families as tabs */
    GdiFillRect(s, MakeRect(c.left + 16, c.top + 88, c.right - c.left - 32, 1), RGB(190, 204, 222));
    ULONG tabs[STYLE_COUNT + 1], nt = Tabs(tabs);
    for (int i = 0; i < (int)nt; i++) {
        RECT r = TabRect(c, i);
        BOOLEAN cur = tabs[i] == Family, hot = w->Hot == EL_TAB + i;
        if (cur) {
            GdiRoundRect(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 2), 3, RGB(255, 255, 255), RGB(255, 255, 255));
            GdiRoundFrame(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 4), 3, RGB(190, 204, 222));
            GdiFillRect(s, MakeRect(r.left + 1, r.bottom, r.right - r.left - 2, 2), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(r.left + 2, r.top, r.right - r.left - 4, 2), ShColors.Accent);
        } else if (hot) ShDrawSelection(s, r, FALSE, TRUE);
        PCSTR n = tabs[i] == FAMILY_CUSTOM ? "Custom" : ShStyleNames[tabs[i]];
        PAPXFONT f = cur ? Apxw.FontUiBold : Apxw.FontUi;
        FontDraw(s, f, r.left + (r.right - r.left - FontMeasure(f, n)) / 2, r.top + 18, n, cur ? ShColors.Heading : RGB(60, 74, 92));
    }
    ULONG list[SH_THEME_COUNT], n = FamilyThemes(list);
    for (ULONG i = 0; i < n; i++) PaintTile(w, s, c, i, list[i]);
    if (Pages() > 1) {                                  /* more than six: arrows to the other page */
        for (int k = 0; k < 2; k++) {
            RECT a = PageArrow(c, k == 1);
            BOOLEAN on = k == 1 ? Page + 1 < Pages() : Page > 0;
            BOOLEAN hot = on && w->Hot == EL_PAGEPREV + k;
            if (hot) GdiRoundRect(s, a, 4, ShColors.HotTop, ShColors.HotBottom);
            ULONG ink = on ? RGB(60, 74, 92) : RGB(200, 206, 214);
            LONG cx = (a.left + a.right) / 2, cy = (a.top + a.bottom) / 2, d = k == 1 ? 1 : -1;
            for (int t = 0; t < 2; t++) {
                GdiLine(s, cx - 3 * d + t, cy - 7, cx + 4 * d + t, cy, ink);
                GdiLine(s, cx + 4 * d + t, cy, cx - 3 * d + t, cy + 7, ink);
            }
        }
        CHAR pg[24];
        _snprintf(pg, sizeof(pg), "Page %u of %u", Page + 1, Pages());
        FontDraw(s, Apxw.FontSmall, c.right - 24 - FontMeasure(Apxw.FontSmall, pg), c.top + 28, pg, RGB(110, 120, 132));   /* by the heading, clear of the line under it */
    }

    /* glass */
    LONG gy = GlassTop(c);
    FontDraw(s, Apxw.FontUiBold, x, gy + 8, ShStyle == STYLE_AERO ? "Window glass" : "Colour and transparency", RGB(40, 52, 68));
    LONG hw = FontMeasure(Apxw.FontUiBold, ShStyle == STYLE_AERO ? "Window glass" : "Colour and transparency") + 10;
    GdiFillRect(s, MakeRect(x + hw, gy + 3, c.right - x - 24 - hw, 1), RGB(214, 224, 236));
    RECT sw = SwatchRect(c);
    if (ShStyle == STYLE_AERO) GdiGlass(s, Apxw.WallBlur, sw, 6, ShColors.GlassActive, 255);
    else GdiRoundRect(s, sw, 6, ShColors.TitleBar | 0xFF000000, ShColors.TitleBar | 0xFF000000);
    GdiRoundFrame(s, sw, 6, ARGB(160, 30, 40, 60));

    FontDraw(s, Apxw.FontUi, c.left + 108, gy + 41, "Color intensity", RGB(40, 52, 68));
    RECT tr = TrackRect(c);
    LONG tw = tr.right - tr.left;
    LONG tx = tr.left + tw * (LONG)ShSettings.Intensity / 100;
    GdiRoundRect(s, InflateRectR(tr, 1), 2, RGB(190, 196, 204), RGB(225, 228, 232));
    GdiRoundRect(s, (RECT){ tr.left, tr.top, tx, tr.bottom }, 2, ShMix(ShColors.Accent, RGB(255, 255, 255), 60), ShColors.Accent);
    RECT thumb = MakeRect(tx - 6, tr.top - 9, 12, 22);
    BOOLEAN hot = w->Hot == EL_SLIDER || w->Pressed == EL_SLIDER;
    GdiRoundRect(s, thumb, 3, hot ? ShColors.HotTop : RGB(250, 250, 250), hot ? ShColors.SelBottom : RGB(214, 214, 214));
    GdiRoundFrame(s, thumb, 3, hot ? ShColors.SelBorder : RGB(112, 112, 112));
    CHAR b[32];
    _snprintf(b, sizeof(b), "%u%%", ShSettings.Intensity);
    FontDraw(s, Apxw.FontSmall, tr.right - FontMeasure(Apxw.FontSmall, b), tr.top - 12, b, RGB(110, 120, 132));

    RECT ck = CheckRect(c);
    ShDrawCheckbox(s, ck.left, ck.top + 2, ShSettings.Transparency, w->Hot == EL_TRANSP);
    FontDraw(s, Apxw.FontUi, ck.left + 22, ck.top + 14, "Enable transparency", RGB(20, 30, 44));
    RECT dk = DarkRect(c);                           /* Milestone 27: apps drawn dark */
    ShDrawCheckbox(s, dk.left, dk.top + 2, ShDarkApps, w->Hot == EL_DARKAPPS);
    FontDraw(s, Apxw.FontUi, dk.left + 22, dk.top + 14, "Dark mode for apps", RGB(20, 30, 44));

    /* the boot and login screens (read again now and then: Login Screen may have changed the box) */
    static ULONGLONG lastRead;
    if (ShTicks() - lastRead > 1500) { lastRead = ShTicks(); ReadScreens(); }
    LONG sy = ScreensTop(c);
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) goto footer;     /* Server, Enterprise, Business, Embedded: the Login Box and a plain boot screen, always */
    FontDraw(s, Apxw.FontUiBold, x, sy + 8, "Boot and login screens", RGB(40, 52, 68));
    LONG bw2 = FontMeasure(Apxw.FontUiBold, "Boot and login screens") + 10;
    GdiFillRect(s, MakeRect(x + bw2, sy + 3, c.right - x - 24 - bw2, 1), RGB(214, 224, 236));
    FontDraw(s, Apxw.FontUi, x, sy + 36, "Boot screen:", RGB(40, 52, 68));
    ShDrawCombo(s, BootCombo(c), ScreenShort[BootStyle], w->Hot == EL_BOOT, TRUE);
    FontDraw(s, Apxw.FontUi, c.left + 330, sy + 36, "Login screen:", LoginBox ? RGB(150, 156, 166) : RGB(40, 52, 68));
    ShDrawCombo(s, LoginCombo(c), LoginStyle >= SCREEN_STYLES ? "Match the theme" : ScreenShort[LoginStyle], w->Hot == EL_LOGIN && !LoginBox, !LoginBox);
    if (LoginBox) {                                   /* the Login Box replaces the screen: say how to have it back */
        RECT l = LoginLink(c);
        FontDrawFit(s, Apxw.FontSmall, l.left, l.top + 12, "The Login Box is on, so the login screen isn't used. Click here to turn on Login Screen.",
                    w->Hot == EL_LOGINLINK ? RGB(0, 102, 204) : RGB(170, 90, 20), l.right - l.left);
    } else if (ScreenNote[0]) FontDrawFit(s, Apxw.FontSmall, x, sy + 62, ScreenNote, RGB(90, 104, 122), c.right - x - 24);
    FontDraw(s, Apxw.FontUi, x, sy + 90, "Shutdown screen:", RGB(40, 52, 68));
    {
        CHAR t[64];
        if (ShExitStyle >= EXIT_STYLES) _snprintf(t, sizeof(t), "Match the theme (%s)", ExitShort[ShEffectiveExitStyle()]);
        else strcpy(t, ExitShort[ShExitStyle]);
        ShDrawCombo(s, ExitCombo(c), t, w->Hot == EL_EXIT, TRUE);
        ShDrawButton(s, ExitPreview(c), "Preview", w->Hot == EL_EXITPREVIEW, w->Pressed == EL_EXITPREVIEW);
    }

footer:
    /* footer */
    ShDrawButton(s, DefaultsRect(c), "Restore defaults", w->Hot == EL_DEFAULTS, w->Pressed == EL_DEFAULTS);
    /* the links along the bottom, like Windows 7 */
    GdiFillRect(s, MakeRect(c.left, c.bottom - 64, c.right - c.left, 64), RGB(240, 245, 251));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 64, c.right - c.left, 1), RGB(214, 224, 236));
    static const PCSTR links[5] = { "Desktop Background", "Window Color", "Sounds", "Screen Saver", "Icons" };
    PAPXIMAGE icons[5] = { ShIcons.Picture, ShIcons.Palette, ShIcons.Speaker, ShIcons.ScrSave, ShIcons.Pc };
    CHAR sub[5][48];
    strcpy(sub[0], ShAppearance.WallSource == WS_THEME ? ShThemes[ShSettings.Theme].Name
                   : ShAppearance.WallSource == WS_COLOR ? "Solid colour" : ShAppearance.WallSource == WS_FILE ? "Your picture"
                   : ShThemes[ShAppearance.WallIndex % SH_THEME_COUNT].Name);
    strcpy(sub[1], ShAppearance.CustomColor ? "Custom" : ShThemes[ShSettings.Theme].Name);
    strcpy(sub[2], ShGetMute() ? "Muted" : "Sound scheme");
    strcpy(sub[3], ShSaverNames[ShSaverKind]);
    strcpy(sub[4], ShIconSet ? ShIconSetNames[ShIconSet] : "Match the theme");
    for (int i = 0; i < 5; i++) {
        RECT r = LinkRect(c, i);
        if (w->Hot == EL_LINK + i) ShDrawSelection(s, r, FALSE, TRUE);
        GdiDrawImageScaled(s, icons[i], MakeRect(r.left + 4, r.top + 9, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUi, r.left + 40, r.top + 22, links[i], RGB(20, 70, 150), r.right - r.left - 44);
        FontDrawFit(s, Apxw.FontSmall, r.left + 40, r.top + 38, sub[i], RGB(96, 110, 126), r.right - r.left - 44);
    }
    BOOLEAN bad = !strncmp(ShSettingsStatus, "Not saved", 9);
    FontDrawFit(s, Apxw.FontSmall, x, c.bottom - 74, ShSettingsStatus[0] ? ShSettingsStatus : "Using default settings",
                bad ? RGB(170, 90, 20) : RGB(90, 104, 122), StatusRectP(c).right - x);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    { ULONG tabs[STYLE_COUNT + 1], nt = Tabs(tabs); for (int i = 0; i < (int)nt; i++) { RECT r = TabRect(c, i); if (PtInRect(&r, x, y)) return EL_TAB + i; } }
    ULONG list[SH_THEME_COUNT], n = FamilyThemes(list);
    for (ULONG i = 0; i < n; i++) { RECT r = TileRect(c, i); if (PtInRect(&r, x, y)) return EL_THEME + (int)list[i]; }
    if (Pages() > 1) for (int k = 0; k < 2; k++) { RECT a = PageArrow(c, k == 1); if (PtInRect(&a, x, y)) return EL_PAGEPREV + k; }
    RECT r = SliderHitRect(c);
    if (PtInRect(&r, x, y)) return EL_SLIDER;
    r = CheckRect(c);
    if (PtInRect(&r, x, y)) return EL_TRANSP;
    r = DarkRect(c);
    if (PtInRect(&r, x, y)) return EL_DARKAPPS;
    r = DefaultsRect(c);
    if (PtInRect(&r, x, y)) return EL_DEFAULTS;
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) goto links;
    r = BootCombo(c);
    if (PtInRect(&r, x, y)) return EL_BOOT;
    r = LoginCombo(c);
    if (PtInRect(&r, x, y) && !LoginBox) return EL_LOGIN;
    r = LoginLink(c);
    if (PtInRect(&r, x, y) && LoginBox) return EL_LOGINLINK;
    r = ExitCombo(c);
    if (PtInRect(&r, x, y)) return EL_EXIT;
    r = ExitPreview(c);
    if (PtInRect(&r, x, y)) return EL_EXITPREVIEW;
links:
    for (int i = 0; i < 5; i++) { r = LinkRect(c, i); if (PtInRect(&r, x, y)) return EL_LINK + i; }
    return 0;
}

static VOID SetIntensityFromX(PSHWINDOW w, LONG x)
{
    RECT tr = TrackRect(ShClientRect(w));
    LONG v = (x - tr.left) * 100 / MAX(1, tr.right - tr.left);
    v = CLAMP(v, 0, 100);
    if ((ULONG)v != ShSettings.Intensity) ShApplyGlass((ULONG)v, ShSettings.Transparency);
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y);
    if (id != EL_SLIDER) return;
    if (Phase == DRAG_BEGIN) DragStartIntensity = ShSettings.Intensity;
    SetIntensityFromX(w, x);
    if (Phase == DRAG_END && ShSettings.Intensity != DragStartIntensity) {
        ShSaveSettings();
        ShInvalidateWindow(w);
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == EL_PAGEPREV || id == EL_PAGENEXT) {
        if (id == EL_PAGENEXT && Page + 1 < Pages()) Page++;
        else if (id == EL_PAGEPREV && Page > 0) Page--;
    } else if (id >= EL_THEME && id < EL_THEME + SH_THEME_COUNT) {
        if ((ULONG)(id - EL_THEME) != ShSettings.Theme) {
            ShApplyTheme((ULONG)(id - EL_THEME), TRUE);
            ShSaveSettings();
        }
    } else if (id == EL_DARKAPPS) {
        ShSetDarkApps(!ShDarkApps);
        ShSaveSettings();
    } else if (id == EL_TRANSP) {
        ShApplyGlass(ShSettings.Intensity, !ShSettings.Transparency);
        ShSaveSettings();
    } else if (id == EL_BOOT || id == EL_LOGIN) {
        static SH_MENU_ITEM m[BOOT_STYLES + 3];
        ULONG cur = id == EL_BOOT ? BootStyle : LoginStyle;
        int n = 0;
        if (id == EL_LOGIN) m[n++] = (SH_MENU_ITEM){ "Match the theme", CMD_LOGIN + SCREEN_MATCH, FALSE, cur == SCREEN_MATCH, .Radio = TRUE };
        /* the boot screen: Apex Plus's two as well, when its themes are installed (Milestone 39) */
        int count = id == EL_BOOT && ShPlusHas(PLUS_THEMES) ? BOOT_STYLES : SCREEN_STYLES;
        for (int i = 0; i < count; i++)
            m[n++] = (SH_MENU_ITEM){ ShScreenStyleNames[i], (id == EL_BOOT ? CMD_BOOT : CMD_LOGIN) + i, FALSE, cur == (ULONG)i, .Radio = TRUE };
        if (id == EL_BOOT) { m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Preview the boot screen", CMD_BOOTPREVIEW }; }
        RECT r = id == EL_BOOT ? BootCombo(ShClientRect(w)) : LoginCombo(ShClientRect(w));
        ShShowPopupMenu(w, m, (ULONG)n, r.left, r.bottom + 1);
        return;
    } else if (id == EL_EXIT) {
        static SH_MENU_ITEM m[EXIT_STYLES + 1];
        static const int order[EXIT_STYLES + 1] = { EXIT_MATCH, EXIT_FLUENT, EXIT_METRO10, EXIT_METRO8, EXIT_AERO, EXIT_XP, EXIT_CLASSIC };
        for (int i = 0; i <= EXIT_STYLES; i++)
            m[i] = (SH_MENU_ITEM){ ShExitStyleNames[order[i]], CMD_EXIT + order[i], FALSE, ShExitStyle == (ULONG)order[i], .Radio = TRUE };
        RECT r = ExitCombo(ShClientRect(w));
        ShShowPopupMenu(w, m, EXIT_STYLES + 1, r.left, r.bottom + 1);
    } else if (id == EL_EXITPREVIEW) {
        ShPreviewExitScreen(ShEffectiveExitStyle(), FALSE);
    } else if (id == EL_LOGINLINK) {
        ShOpenWindow(&LogonStyleWindow);
        return;
    } else if (id == EL_LINK + 4) {                   /* Icons (Milestone 29): each era's set, or the theme's */
        static SH_MENU_ITEM m[ICONSET_COUNT + 6];
        int n = 0;
        for (int i = 0; i < ICONSET_COUNT; i++)
            m[n++] = (SH_MENU_ITEM){ ShIconSetNames[i], CMD_ICONS + i, FALSE, ShIconSet == (ULONG)i, .Radio = TRUE };
        /* and which icons the desktop shows (Milestone 32) */
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        static const PCSTR deskIcons[4] = { "Computer on the desktop", "User folder on the desktop", "File Explorer on the desktop",
                                            "Garbage Bin on the desktop" };
        for (int k = 0; k < 4; k++) m[n++] = (SH_MENU_ITEM){ deskIcons[k], CMD_DESKICON + k, FALSE, (ShSettings.DeskIcons >> k) & 1 };
        RECT r = LinkRect(ShClientRect(w), 4);
        ShShowPopupMenu(w, m, (ULONG)n, r.left, r.top - 4 - ICONSET_COUNT * 24 - 5 * 24);
        return;
    } else if (id >= EL_LINK && id < EL_LINK + 4) {
        static PSHWINDOW const targets[4] = { &BackgroundWindow, &WindowColorWindow, &SoundsWindow, &ScreenSaverWindow };
        ShOpenWindow(targets[id - EL_LINK]);
        return;
    } else if (id >= EL_TAB && id < EL_TAB + STYLE_COUNT + 1) {
        ULONG tabs[STYLE_COUNT + 1], nt = Tabs(tabs);
        if ((ULONG)(id - EL_TAB) < nt) Family = tabs[id - EL_TAB];
    } else if (id == EL_DEFAULTS) {
        if (ShSettings.Theme != SH_DEFAULT_THEME) ShApplyTheme(SH_DEFAULT_THEME, TRUE);
        Family = ThemeTab(ShSettings.Theme);
        ShApplyGlass(55, TRUE);
        ShSaveSettings();
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    /* Left / Right pick the previous / next theme */
    if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D)) {
        ULONG t = ShSettings.Theme;
        do t = (t + (k->Code == 0x4D ? 1 : SH_THEME_COUNT - 1)) % SH_THEME_COUNT; while (!ShThemeAllowed(t) && t != ShSettings.Theme);
        ShApplyTheme(t, TRUE);
        Family = ThemeTab(ShSettings.Theme);
        ShSaveSettings();
        ShInvalidateWindow(w);
    }
}

static VOID OpenedP(PSHWINDOW w)
{
    Family = ThemeTab(ShSettings.Theme);        /* start on the current theme's tab */
    ReadScreens();
    /* Server has no boot and login screen section: the window is that much shorter */
    LONG h = ShEditionHas(FEAT_PLAIN_SCREENS) ? 632 : 748;
    w->MinH = h;
    w->Rect.bottom = w->Rect.top + h;
    ScreenNote[0] = 0;
}

static VOID ScreenCommand(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_DESKICON && Cmd < CMD_DESKICON + 4) {
        ShSetDesktopIcons(ShSettings.DeskIcons ^ (1u << (Cmd - CMD_DESKICON)));
        return;
    }
    if (Cmd >= CMD_ICONS && Cmd < CMD_ICONS + ICONSET_COUNT) {
        ShSetIconSet((ULONG)(Cmd - CMD_ICONS));
        ShSaveSettings();
        /* Apex Office or Apex Plus from before icon sets: their own icons stay as they were */
        BOOLEAN o = ShIconSetMissing("Apex Office"), p = ShIconSetMissing("Apex Plus");
        if ((o || p) && ShEffectiveIconSet() != ICONSET_FLUENT)
            _snprintf(ScreenNote, sizeof(ScreenNote), "%s%s%s came before icon sets: install %s again from %s disc to get %s icons in this style too.",
                      o ? "Apex Office" : "", o && p ? " and " : "", p ? "Apex Plus" : "", o && p ? "them" : "it", o && p ? "their" : "its", o && p ? "their" : "its");
        else ScreenNote[0] = 0;
        ShInvalidateWindow(w);
        return;
    }
    if (Cmd >= CMD_EXIT && Cmd <= CMD_EXIT + EXIT_MATCH) {          /* the shutdown screen: each account's own choice */
        ShExitStyle = (ULONG)(Cmd - CMD_EXIT);
        ShSaveSettings();
        _snprintf(ScreenNote, sizeof(ScreenNote), "Shutting down and restarting will show the %s screen.", ExitShort[ShEffectiveExitStyle()]);
        ShInvalidateWindow(w);
        return;
    }
    if (Cmd == CMD_BOOTPREVIEW) { ShPreviewBootScreen(BootStyle); return; }
    BOOLEAN boot = Cmd >= CMD_BOOT && Cmd < CMD_BOOT + BOOT_STYLES;
    ULONG style = (ULONG)(Cmd - (boot ? CMD_BOOT : CMD_LOGIN));
    if (style > (boot ? BOOT_STYLES - 1u : (ULONG)SCREEN_MATCH)) return;
    if (!ShIsAdmin()) {
        ShErrorBox(w, "Personalize", "The boot and login screens are the computer's: only an administrator can change them.");
        return;
    }
    NTSTATUS st = boot ? ShSetBootScreenStyle(style) : ShSetLoginScreenStyle(style);
    if (boot && st == STATUS_NOT_FOUND)
        strcpy(ScreenNote, "Saved. ApexOS 2003 shows it when it starts from the hard disk it's installed on, not from the disc.");
    else if (!NT_SUCCESS(st))
        _snprintf(ScreenNote, sizeof(ScreenNote), "That couldn't be saved (error %08X): drive C: may not be available.", st);
    else _snprintf(ScreenNote, sizeof(ScreenNote), "The %s screen will be %s.", boot ? "boot" : "login", ScreenShort[style]);
    ReadScreens();
    ShInvalidateWindow(w);
}

VOID PersonalizeInitialize(VOID)
{
    SHWINDOW *w = &PersonalizeWindow;
    w->Title = "Personalize";
    w->Icon = Apxw.OrbHot;
    w->Rect = MakeRect(190, 8, 640, 748);
    w->MinW = 640;
    w->MinH = 748;
    w->MenuCommand = ScreenCommand;
    w->Paint = Paint;
    w->Opened = OpenedP;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
}
