/*
 * appearance.c - your own colours and desktop background, on top of the
 * themes: the "Desktop Background" and "Window Color" applets.
 *
 *   Desktop Background  a theme wallpaper, a solid colour, or any picture (BMP, PNG, JPG, GIF)
 *                       on a drive, shown Fill / Fit / Stretch / Tile / Center
 *   Window Color        16 colours or any colour from the mixer (hue,
 *                       saturation, brightness) for the glass, taskbar and
 *                       Start menu, plus intensity and transparency
 *
 * Both apply as you click, like Windows 7; Cancel puts things back. Picking a
 * theme in Personalize resets both to the theme's own.
 */
#include "shell.h"

#ifndef ABS
#define ABS(x) ((x) < 0 ? -(x) : (x))
#endif

SH_APPEARANCE ShAppearance = { FALSE, RGB(40, 160, 230), WS_THEME, 0, L"", RGB(26, 72, 128), WP_FILL, FALSE, RGB(30, 30, 34), SP_LINES, FALSE };
const PCSTR ShStartPatterns[SP_COUNT] = { "Lines", "Circles", "Squares", "None" };

BOOLEAN ShMetro8(VOID) { return ShStyle == STYLE_METRO && ShLook != LOOK_METRO10; }

const PCSTR ShWallPositions[5] = { "Fill", "Fit", "Stretch", "Tile", "Center" };

/* ------------------------------------------------------------ colour helpers */
VOID ShRgbToHsv(ULONG c, PULONG H, PULONG S, PULONG V)
{
    LONG r = GetR(c), g = GetG(c), b = GetB(c);
    LONG mx = MAX(r, MAX(g, b)), mn = MIN(r, MIN(g, b)), d = mx - mn;
    *V = (ULONG)(mx * 100 / 255);
    *S = mx ? (ULONG)(d * 100 / mx) : 0;
    LONG h = 0;
    if (d) {
        if (mx == r) h = 60 * (g - b) / d;
        else if (mx == g) h = 120 + 60 * (b - r) / d;
        else h = 240 + 60 * (r - g) / d;
        if (h < 0) h += 360;
    }
    *H = (ULONG)h;
}

ULONG ShHsvToRgb(ULONG H, ULONG S, ULONG V)
{
    H %= 360;
    LONG v = (LONG)V * 255 / 100, s = (LONG)S;
    LONG c = v * s / 100, x = c * (60 - ABS((LONG)(H % 120) - 60)) / 60, m = v - c;
    LONG r, g, b;
    switch (H / 60) {
    case 0: r = c; g = x; b = 0; break;
    case 1: r = x; g = c; b = 0; break;
    case 2: r = 0; g = c; b = x; break;
    case 3: r = 0; g = x; b = c; break;
    case 4: r = x; g = 0; b = c; break;
    default: r = c; g = 0; b = x; break;
    }
    return RGB(r + m, g + m, b + m);
}

/* the theme-like set of colours that goes with a custom glass colour */
VOID ShCustomPalette(ULONG Tint, PULONG Accent, PULONG Taskbar)
{
    ULONG h, s, v;
    ShRgbToHsv(Tint, &h, &s, &v);
    *Accent = ShHsvToRgb(h, MAX(s, 30u), CLAMP(v, 55u, 85u));
    *Taskbar = ShHsvToRgb(h, MIN(s + 10, 100u), CLAMP(v / 4, 5u, 22u));
}

/* ------------------------------------------------------------ building the wallpaper */
static PSURFACE Solid(ULONG Color)
{
    PSURFACE s = GdiCreateSurface(Apxw.Width, Apxw.Height);
    if (s) GdiFillRect(s, MakeRect(0, 0, Apxw.Width, Apxw.Height), Color | 0xFF000000);
    return s;
}

/* a picture shown in one of the five ways; NULL when the file can't be read */
static PSURFACE FromPicture(PCWSTR Path, ULONG Pos, ULONG Back)
{
    PVOID data;
    ULONG size;
    if (!Path || !NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) return NULL;
    LONG W = Apxw.Width, H = Apxw.Height, sw, sh;
    PSURFACE out = NULL;
    if (!ImgBitmapSize(data, size, &sw, &sh)) { ExFreePool(data); return NULL; }
    if ((Pos == WP_CENTER || Pos == WP_TILE) && (ULONGLONG)sw * sh > 4000000) Pos = WP_FILL;   /* too big to keep whole */
    if (Pos == WP_STRETCH) out = ImgDecodeBitmapScaled(data, size, W, H);
    else {
        LONG tw, th;
        if (Pos == WP_CENTER || Pos == WP_TILE) { tw = sw; th = sh; }
        else if ((Pos == WP_FILL) == ((LONGLONG)W * sh > (LONGLONG)H * sw)) { tw = W; th = (LONG)((LONGLONG)sh * W / sw); }
        else { th = H; tw = (LONG)((LONGLONG)sw * H / sh); }
        tw = MAX(tw, 1);
        th = MAX(th, 1);
        PSURFACE pic = ImgDecodeBitmapScaled(data, size, tw, th);
        out = Solid(Back);
        if (pic && out) {
            GdiSetClip(out, NULL);
            if (Pos == WP_TILE)
                for (LONG y = 0; y < H; y += th) for (LONG x = 0; x < W; x += tw) GdiBlit(out, x, y, pic);
            else GdiBlit(out, (W - tw) / 2, (H - th) / 2, pic);       /* Fill crops, Fit and Center leave bars */
        }
        if (pic) GdiFreeSurface(pic);
        if (!pic && out) { GdiFreeSurface(out); out = NULL; }
    }
    ExFreePool(data);
    return out;
}

PSURFACE ShBuildWallpaper(VOID)
{
    SH_APPEARANCE *a = &ShAppearance;
    switch (a->WallSource) {
    case WS_COLOR: return Solid(a->WallColor);
    case WS_BUILTIN: if (a->WallIndex < SH_THEME_COUNT && ShThemes[a->WallIndex].Wallpaper) return FromPicture(ShThemes[a->WallIndex].Wallpaper, a->WallPos, a->WallColor); break;
    case WS_FILE: return FromPicture(a->WallPath, a->WallPos, a->WallColor);
    default: break;
    }
    return NULL;                                /* the theme's own */
}

/* ------------------------------------------------------------ settings */
static ULONG ParseHex(PCSTR v)
{
    ULONG x = 0;
    for (; *v; v++) {
        CHAR c = *v;
        if (c >= '0' && c <= '9') x = x * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f') x = x * 16 + (c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') x = x * 16 + (c - 'A' + 10);
        else break;
    }
    return x & 0xFFFFFF;
}

BOOLEAN ShAppearanceSetting(PCSTR Key, PCSTR Value)
{
    ULONG v = 0;
    for (PCSTR q = Value; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
    SH_APPEARANCE *a = &ShAppearance;
    if (!_stricmp(Key, "CustomColor")) a->CustomColor = v != 0;
    else if (!_stricmp(Key, "Color")) a->Color = ParseHex(Value);
    else if (!_stricmp(Key, "Background")) a->WallSource = MIN(v, (ULONG)WS_COLOR);
    else if (!_stricmp(Key, "BackgroundPicture")) a->WallIndex = MIN(v, (ULONG)SH_THEME_COUNT - 1);
    else if (!_stricmp(Key, "BackgroundFile")) {
        ULONG n = 0;
        const UCHAR *s = (const UCHAR *)Value;
        while (*s && n + 1 < ARRAYSIZE(a->WallPath)) {     /* UTF-8 -> UTF-16 (BMP code points) */
            ULONG c = *s++;
            if (c >= 0xC0 && c < 0xE0 && *s) c = ((c & 0x1F) << 6) | (*s++ & 0x3F);
            else if (c >= 0xE0 && s[0] && s[1]) { c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F); s += 2; }
            a->WallPath[n++] = (WCHAR)c;
        }
        a->WallPath[n] = 0;
    }
    else if (!_stricmp(Key, "BackgroundColor")) a->WallColor = ParseHex(Value);
    else if (!_stricmp(Key, "PicturePosition")) a->WallPos = MIN(v, (ULONG)WP_CENTER);
    else if (!_stricmp(Key, "StartBackground")) { a->StartCustom = !!_stricmp(Value, "theme"); if (a->StartCustom) a->StartColor = ParseHex(Value); }
    else if (!_stricmp(Key, "StartPattern")) a->StartPattern = MIN(v, (ULONG)SP_COUNT - 1);
    else if (!_stricmp(Key, "StartTiles")) a->StartTilesAccent = v == 1;
    else if (!_stricmp(Key, "Scheme")) a->SchemeCustom = v == 1;
    else if (!_stricmp(Key, "SchemeTitle")) a->SchemeTitle = ParseHex(Value);
    else if (!_stricmp(Key, "SchemeTitle2")) a->SchemeTitle2 = ParseHex(Value);
    else if (!_stricmp(Key, "SchemeFace")) a->SchemeFace = ParseHex(Value);
    else if (!_stricmp(Key, "SchemeSelection")) a->SchemeHot = ParseHex(Value);
    else return FALSE;
    return TRUE;
}

ULONG ShAppearanceWriteSettings(PCHAR Out, ULONG Size)
{
    SH_APPEARANCE *a = &ShAppearance;
    CHAR path[300];
    ShUtf16ToUtf8(path, sizeof(path), a->WallPath, (ULONG)wcslen(a->WallPath));
    CHAR sb[8];
    if (a->StartCustom) _snprintf(sb, sizeof(sb), "%06X", a->StartColor & 0xFFFFFF); else strcpy(sb, "theme");
    ULONG n = (ULONG)_snprintf(Out, Size, "[Appearance]\r\nCustomColor=%u\r\nColor=%06X\r\nBackground=%u\r\nBackgroundPicture=%u\r\n"
                            "BackgroundFile=%s\r\nBackgroundColor=%06X\r\nPicturePosition=%u\r\n"
                            "StartBackground=%s\r\nStartPattern=%u\r\nStartTiles=%u\r\n",
                            a->CustomColor ? 1 : 0, a->Color & 0xFFFFFF, a->WallSource, a->WallIndex, path,
                            a->WallColor & 0xFFFFFF, a->WallPos, sb, a->StartPattern, a->StartTilesAccent ? 1 : 0);
    if (n < Size)
        n += (ULONG)_snprintf(Out + n, Size - n, "Scheme=%u\r\nSchemeTitle=%06X\r\nSchemeTitle2=%06X\r\nSchemeFace=%06X\r\nSchemeSelection=%06X\r\n",
                              a->SchemeCustom ? 1 : 0, a->SchemeTitle & 0xFFFFFF, a->SchemeTitle2 & 0xFFFFFF, a->SchemeFace & 0xFFFFFF,
                              a->SchemeHot & 0xFFFFFF);
    return n;
}

/* ================================================================ Desktop Background */
SHWINDOW BackgroundWindow;

enum { BG_THUMB = EL_FIRST, BG_COLOR = 60, BG_BROWSE = 80, BG_POS, BG_SAVE, BG_CANCEL, CMD_POS = 100 };

#define THUMB_W     76
#define THUMB_H     57
#define PICTURES    SH_WALL_PICTURES        /* the themes that have a wallpaper picture */
#define SWATCHES    12

static const ULONG SolidColors[SWATCHES] = {
    RGB(26, 72, 128), RGB(10, 30, 60), RGB(0, 110, 120), RGB(40, 110, 50), RGB(120, 150, 40), RGB(200, 150, 30),
    RGB(170, 70, 30), RGB(150, 30, 60), RGB(90, 40, 120), RGB(60, 60, 70), RGB(130, 130, 140), RGB(0, 0, 0),
};

static PAPXIMAGE Thumbs[SH_THEME_COUNT];
/* the edition's own wallpaper (Milestone 22, like Windows XP's logo background): after the theme pictures */
static const WCHAR EdWall[] = L"\\SystemRoot\\WEB\\EDITION.JPG";
static PAPXIMAGE EdThumb;
static BOOLEAN EdTried, EdHave;
#define BG_EDITION (BG_THUMB + PICTURES)
static BOOLEAN EdSelected(VOID) { return ShAppearance.WallSource == WS_FILE && !_wcsicmp(ShAppearance.WallPath, EdWall); }
static SH_APPEARANCE SavedLook;
static ULONG SavedTheme;
static BOOLEAN Changed;

VOID ShApplyAppearance(BOOLEAN Background);         /* shell.c */

static RECT BgThumbRect(RECT c, ULONG i) { return MakeRect(c.left + 24 + (i % 7) * (THUMB_W + 8), c.top + 84 + (i / 7) * 92, THUMB_W, THUMB_H); }
static RECT BgSwatchRect(RECT c, ULONG i) { return MakeRect(c.left + 24 + i * 46, c.top + 306, 38, 38); }
static RECT BgBrowseRect(RECT c) { return MakeRect(c.left + 24, c.top + 388, 110, 28); }
static RECT BgPosRect(RECT c) { return MakeRect(c.left + 150, c.top + 458, 160, 26); }
static RECT BgButton(RECT c, int Id) { return MakeRect(c.right - 12 - (BG_CANCEL - Id + 1) * 112 + 4, c.bottom - 38, 104, 26); }

static VOID LoadThumbs(VOID)
{
    if (!EdTried) {
        EdTried = TRUE;
        HANDLE h;
        if (NT_SUCCESS(ZwOpenFile(&h, EdWall, FILE_NON_DIRECTORY_FILE))) { EdHave = TRUE; ZwClose(h); }
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\WEB\\EDTHUMB.AIM", &d, &n)) && !(EdThumb = ImgFromBuffer(d, n))) ExFreePool(d);
    }
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) {
        if (Thumbs[i]) continue;
        PVOID data;
        ULONG size;
        if (ShThemes[i].Thumbnail && NT_SUCCESS(IoReadWholeFile(ShThemes[i].Thumbnail, &data, &size))) {
            Thumbs[i] = ImgFromBuffer(data, size);
            if (!Thumbs[i]) ExFreePool(data);
        }
    }
}

static BOOLEAN ThumbSelected(ULONG i)
{
    i = ShWallPictureTheme(i);
    return (ShAppearance.WallSource == WS_BUILTIN && ShAppearance.WallIndex == i) ||
           (ShAppearance.WallSource == WS_THEME && ShSettings.Theme == i);
}

static VOID SectionTitle(PSURFACE s, RECT c, LONG y, PCSTR Text)
{
    FontDraw(s, Apxw.FontUiBold, c.left + 24, y, Text, RGB(40, 52, 68));
    LONG w = FontMeasure(Apxw.FontUiBold, Text);
    GdiFillRect(s, MakeRect(c.left + 32 + w, y - 5, c.right - c.left - 56 - w, 1), RGB(214, 224, 236));
}

/* ApexOS Enterprise (Milestone 38): the background is the organization's, not yours to change */
static VOID PaintLockedBg(PSHWINDOW w, PSURFACE s, RECT c)
{
    LoadThumbs();
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 28, "Your desktop background is managed", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 52, "ApexOS 2003 Enterprise always uses the ApexOS 2003 background, whatever the theme.", RGB(70, 80, 94));
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 72, "To use a picture of your own, ask your IT department.", RGB(96, 110, 126));
    if (EdThumb) {
        RECT r = MakeRect(c.left + 24, c.top + 100, 320, 240);
        GdiDrawImageScaled(s, EdThumb, r, 255);
        GdiRoundFrame(s, InflateRectR(r, 1), 0, RGB(160, 170, 184));
    }
    ShDrawButton(s, BgButton(c, BG_CANCEL), "Close", w->Hot == BG_CANCEL, w->Pressed == BG_CANCEL);
}

static VOID PaintBg(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (ShWallpaperLocked()) { PaintLockedBg(w, s, c); return; }
    LoadThumbs();
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 28, "Choose your desktop background", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 48, "Click a picture or a colour to use it. The desktop changes straight away.", RGB(96, 110, 126));
    SectionTitle(s, c, c.top + 76, "ApexOS 2003 Wallpapers");
    for (ULONG i = 0; i < PICTURES; i++) {
        RECT r = BgThumbRect(c, i);
        BOOLEAN sel = ThumbSelected(i);
        ULONG t = ShWallPictureTheme(i);
        if (sel || w->Hot == (int)(BG_THUMB + i)) ShDrawSelection(s, InflateRectR(r, 4), sel, w->Hot == (int)(BG_THUMB + i));
        if (Thumbs[t]) GdiDrawImageScaled(s, Thumbs[t], r, 255);
        else GdiFillRect(s, r, RGB(ShThemes[t].Accent[0], ShThemes[t].Accent[1], ShThemes[t].Accent[2]));
        GdiRoundFrame(s, r, 0, ARGB(120, 0, 0, 0));
        PCSTR nm = t == 5 ? "Fluent" : ShThemes[t].Name;
        LONG nw = FontMeasure(Apxw.FontSmall, nm);
        FontDrawFit(s, Apxw.FontSmall, r.left + MAX(0, (THUMB_W - nw) / 2), r.bottom + 14, nm, RGB(40, 52, 68), THUMB_W);
    }
    if (EdHave) {
        RECT r = BgThumbRect(c, PICTURES);
        BOOLEAN sel = EdSelected(), hot = w->Hot == BG_EDITION;
        if (sel || hot) ShDrawSelection(s, InflateRectR(r, 4), sel, hot);
        if (EdThumb) GdiDrawImageScaled(s, EdThumb, r, 255);
        else GdiFillRect(s, r, RGB(48, 110, 230));
        GdiRoundFrame(s, r, 0, ARGB(120, 0, 0, 0));
        PCSTR nm = ShEditionName();
        LONG nw = FontMeasure(Apxw.FontSmall, nm);
        FontDrawFit(s, Apxw.FontSmall, r.left + MAX(0, (THUMB_W - nw) / 2), r.bottom + 14, nm, RGB(40, 52, 68), THUMB_W);
    }
    SectionTitle(s, c, c.top + 298, "Solid Colors");
    for (ULONG i = 0; i < SWATCHES; i++) {
        RECT r = BgSwatchRect(c, i);
        BOOLEAN sel = ShAppearance.WallSource == WS_COLOR && (ShAppearance.WallColor & 0xFFFFFF) == (SolidColors[i] & 0xFFFFFF);
        if (sel || w->Hot == (int)(BG_COLOR + i)) ShDrawSelection(s, InflateRectR(r, 4), sel, w->Hot == (int)(BG_COLOR + i));
        GdiFillRect(s, r, SolidColors[i]);
        GdiRoundFrame(s, r, 0, ARGB(120, 0, 0, 0));
    }
    SectionTitle(s, c, c.top + 380, "Your Own Picture");
    ShDrawButton(s, BgBrowseRect(c), "Browse...", w->Hot == BG_BROWSE, w->Pressed == BG_BROWSE);
    CHAR b[300];
    if (ShAppearance.WallSource == WS_FILE && !EdSelected()) {
        ShUtf16ToUtf8(b, sizeof(b), ShAppearance.WallPath, (ULONG)wcslen(ShAppearance.WallPath));
        FontDrawFit(s, Apxw.FontUi, c.left + 146, c.top + 408, b, RGB(20, 70, 150), c.right - c.left - 170);
    } else {
        FontDrawFit(s, Apxw.FontUi, c.left + 146, c.top + 408, "Pick a picture (BMP, PNG, JPG or GIF) from any drive.", RGB(110, 120, 132),
                    c.right - c.left - 170);
    }
    BOOLEAN pic = ShAppearance.WallSource == WS_BUILTIN || ShAppearance.WallSource == WS_FILE;
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 476, "Picture position:", pic ? RGB(20, 20, 20) : RGB(150, 150, 150));
    ShDrawCombo(s, BgPosRect(c), ShWallPositions[ShAppearance.WallPos], w->Hot == BG_POS && pic, pic);
    if (pic && (ShAppearance.WallPos == WP_FIT || ShAppearance.WallPos == WP_CENTER))
        FontDrawFit(s, Apxw.FontSmall, c.left + 326, c.top + 476, "The bars use the selected solid colour.", RGB(110, 120, 132),
                    c.right - c.left - 340);

    RECT f = { c.left, c.bottom - 50, c.right, c.bottom };
    GdiFillRect(s, f, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(223, 223, 223));
    ShDrawButton(s, BgButton(c, BG_SAVE), "Save changes", w->Hot == BG_SAVE, w->Pressed == BG_SAVE);
    ShDrawButton(s, BgButton(c, BG_CANCEL), "Cancel", w->Hot == BG_CANCEL, w->Pressed == BG_CANCEL);
}

static int HitBg(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (ShWallpaperLocked()) { r = BgButton(c, BG_CANCEL); return PtInRect(&r, x, y) ? BG_CANCEL : 0; }
    for (ULONG i = 0; i < PICTURES; i++) { r = BgThumbRect(c, i); if (PtInRect(&r, x, y)) return BG_THUMB + (int)i; }
    if (EdHave) { r = BgThumbRect(c, PICTURES); if (PtInRect(&r, x, y)) return BG_EDITION; }
    for (ULONG i = 0; i < SWATCHES; i++) { r = BgSwatchRect(c, i); if (PtInRect(&r, x, y)) return BG_COLOR + (int)i; }
    r = BgBrowseRect(c); if (PtInRect(&r, x, y)) return BG_BROWSE;
    r = BgPosRect(c); if (PtInRect(&r, x, y)) return BG_POS;
    for (int id = BG_SAVE; id <= BG_CANCEL; id++) { r = BgButton(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID Restore(VOID)
{
    BOOLEAN themeChanged = ShSettings.Theme != SavedTheme;
    ShAppearance = SavedLook;
    if (themeChanged) ShSettings.Theme = SavedTheme;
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
        ShErrorBox(&BackgroundWindow, "Desktop Background",
                   "ApexOS 2003 can't show this picture.\n\nPictures must be BMP, PNG, JPG or GIF files.");
        return;
    }
    wcsncpy(ShAppearance.WallPath, Path, ARRAYSIZE(ShAppearance.WallPath) - 1);
    ShAppearance.WallSource = WS_FILE;
    Changed = TRUE;
    ShApplyAppearance(TRUE);
    ShInvalidateWindow(&BackgroundWindow);
}

static VOID ClickBg(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (id >= BG_THUMB && id < BG_THUMB + PICTURES) {
        ShAppearance.WallSource = WS_BUILTIN;
        ShAppearance.WallIndex = ShWallPictureTheme((ULONG)(id - BG_THUMB));
        Changed = TRUE;
        ShApplyAppearance(TRUE);
    } else if (id == BG_EDITION) {
        wcscpy(ShAppearance.WallPath, EdWall);
        ShAppearance.WallSource = WS_FILE;
        Changed = TRUE;
        ShApplyAppearance(TRUE);
    } else if (id >= BG_COLOR && id < BG_COLOR + SWATCHES) {
        ShAppearance.WallColor = SolidColors[id - BG_COLOR] & 0xFFFFFF;
        if (ShAppearance.WallSource != WS_FILE && ShAppearance.WallSource != WS_BUILTIN) ShAppearance.WallSource = WS_COLOR;
        else if (ShAppearance.WallPos != WP_FIT && ShAppearance.WallPos != WP_CENTER) ShAppearance.WallSource = WS_COLOR;
        Changed = TRUE;
        ShApplyAppearance(TRUE);
    } else if (id == BG_BROWSE) {
        ShFileDialog(w, FALSE, "Browse for a picture", ShAppearance.WallSource == WS_FILE ? NULL : L"C:\\", NULL, BrowseDone, NULL);
    } else if (id == BG_POS && (ShAppearance.WallSource == WS_BUILTIN || ShAppearance.WallSource == WS_FILE)) {
        SH_MENU_ITEM m[5];
        for (ULONG i = 0; i < 5; i++) m[i] = (SH_MENU_ITEM){ ShWallPositions[i], CMD_POS + (int)i, FALSE, ShAppearance.WallPos == i, .Radio = TRUE };
        RECT r = BgPosRect(c);
        ShShowPopupMenu(w, m, 5, r.left, r.bottom + 1);
    } else if (id == BG_SAVE) {
        ShSaveSettings();
        Changed = FALSE;
        ShCloseWindow(w);
        return;
    } else if (id == BG_CANCEL) {
        if (Changed) Restore();
        Changed = FALSE;
        ShCloseWindow(w);
        return;
    }
    ShInvalidateWindow(w);
}

static VOID MenuBg(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_POS && Cmd < CMD_POS + 5) {
        ShAppearance.WallPos = (ULONG)(Cmd - CMD_POS);
        Changed = TRUE;
        ShApplyAppearance(TRUE);
    }
    ShInvalidateWindow(w);
}

static BOOLEAN QueryCloseBg(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Changed) Restore();                     /* closing with X = Cancel */
    Changed = FALSE;
    return TRUE;
}

static VOID KeyBg(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) ShRequestClose(w);
}

static VOID OpenedLook(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    SavedLook = ShAppearance;
    SavedTheme = ShSettings.Theme;
    Changed = FALSE;
}

/* ================================================================ Window Color */
SHWINDOW WindowColorWindow;

enum { WC_SWATCH = EL_FIRST, WC_TRANSP = 40, WC_INTENSITY, WC_HUE, WC_SAT, WC_BRI, WC_SAVE, WC_CANCEL };

#define COLORS  16
static const struct { PCSTR Name; ULONG Color; } Presets[COLORS] = {
    { "Theme", 0 }, { "Sky", RGB(40, 160, 230) }, { "Twilight", RGB(30, 60, 150) }, { "Sea", RGB(0, 130, 140) },
    { "Leaf", RGB(50, 150, 50) }, { "Lime", RGB(140, 200, 30) }, { "Sun", RGB(240, 200, 20) }, { "Pumpkin", RGB(240, 120, 20) },
    { "Blush", RGB(230, 90, 140) }, { "Heart", RGB(200, 20, 40) }, { "Violet", RGB(150, 40, 170) }, { "Lavender", RGB(150, 120, 220) },
    { "Taupe", RGB(150, 130, 110) }, { "Chocolate", RGB(100, 60, 30) }, { "Slate", RGB(90, 100, 110) }, { "Frost", RGB(200, 215, 230) },
};
static ULONG Mh, Ms, Mv;                    /* the mixer's colour */
static ULONG SavedIntensity;
static BOOLEAN SavedTransp, ColorChanged;

/* Metro Light and Dark (Windows 8's look) get Windows 8's page instead: flat colours, and the Start
   screen's background, pattern and tiles */
static BOOLEAN WcMetro;
enum { MC_START = 50, MC_PATTERN = 70, MC_TILES = 80 };
#define MCOLORS 16
static const ULONG MetroWindow[MCOLORS] = {
    0, RGB(0, 130, 153), RGB(0, 120, 215), RGB(30, 90, 190), RGB(28, 40, 110), RGB(88, 52, 176), RGB(140, 80, 200),
    RGB(180, 50, 150), RGB(170, 28, 66), RGB(200, 40, 40), RGB(214, 76, 36), RGB(220, 150, 0), RGB(120, 170, 30),
    RGB(0, 138, 0), RGB(0, 120, 100), RGB(70, 70, 78),
};
static const ULONG MetroStart[MCOLORS] = {
    0, RGB(30, 30, 34), RGB(24, 18, 40), RGB(10, 40, 80), RGB(14, 50, 30), RGB(60, 20, 80), RGB(70, 14, 40),
    RGB(0, 90, 100), RGB(30, 70, 160), RGB(80, 40, 150), RGB(150, 20, 50), RGB(190, 70, 20), RGB(90, 100, 20),
    RGB(232, 236, 240), RGB(240, 230, 210), RGB(248, 222, 230),
};
static RECT McStart(RECT c, int i) { return MakeRect(c.left + 24 + i * 36, c.top + 306, 30, 30); }
static RECT McPattern(RECT c, int i) { return MakeRect(c.left + 24 + i * 124, c.top + 372, 110, 62); }
static RECT McTiles(RECT c) { return MakeRect(c.left + 24, c.top + 470, 300, 18); }
static RECT McPreview(RECT c) { return MakeRect(c.right - 24 - 250, c.top + 70, 250, 156); }

static RECT WcSwatch(RECT c, int i)
{
    if (WcMetro) return MakeRect(c.left + 24 + (i % 8) * 40, c.top + 70 + (i / 8) * 40, 34, 34);
    return MakeRect(c.left + 24 + (i % 8) * 64, c.top + 70 + (i / 8) * 66, 54, 40);
}
static RECT WcTransp(RECT c) { return MakeRect(c.left + 24, c.top + 214, 200, 18); }
static RECT WcTrack(RECT c, int Id)
{
    if (WcMetro) {
        LONG y = Id == WC_HUE ? 172 : Id == WC_SAT ? 202 : 232;
        return (RECT){ c.left + 130, c.top + y, c.left + 340, c.top + y + 6 };
    }
    LONG y = Id == WC_INTENSITY ? 252 : Id == WC_HUE ? 314 : Id == WC_SAT ? 346 : 378;
    return (RECT){ c.left + 150, c.top + y, c.right - 40, c.top + y + 6 };
}
static RECT WcHit(RECT c, int Id) { RECT t = WcTrack(c, Id); return (RECT){ t.left - 8, t.top - 10, t.right + 8, t.bottom + 10 }; }
static RECT WcButton(RECT c, int Id) { return MakeRect(c.right - 12 - (WC_CANCEL - Id + 1) * 112 + 4, c.bottom - 38, 104, 26); }

static ULONG ThemeTint(VOID)
{
    const APX_THEME *t = &ShThemes[ShSettings.Theme];
    return RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
}

static VOID SyncMixer(VOID)
{
    ShRgbToHsv(ShAppearance.CustomColor ? ShAppearance.Color : ThemeTint(), &Mh, &Ms, &Mv);
}

static VOID PaintSlider(PSHWINDOW w, PSURFACE s, RECT c, int Id, PCSTR Label, LONG Value, LONG Max)
{
    RECT t = WcTrack(c, Id);
    FontDraw(s, Apxw.FontUi, c.left + 40, t.top + 9, Label, RGB(20, 20, 20));
    /* the track shows what the slider changes */
    LONG wdt = t.right - t.left;
    RECT tt = InflateRectR(t, 2);
    for (LONG x = 0; x < wdt; x++) {
        ULONG col;
        if (Id == WC_HUE) col = ShHsvToRgb((ULONG)(x * 359 / MAX(wdt - 1, 1)), 90, 90);
        else if (Id == WC_SAT) col = ShHsvToRgb(Mh, (ULONG)(x * 100 / MAX(wdt - 1, 1)), MAX(Mv, 30u));
        else if (Id == WC_BRI) col = ShHsvToRgb(Mh, Ms, (ULONG)(x * 100 / MAX(wdt - 1, 1)));
        else col = ShMix(RGB(225, 228, 232), ShColors.Accent, (ULONG)(x * 255 / MAX(wdt - 1, 1)));
        GdiFillRect(s, MakeRect(t.left + x, tt.top, 1, tt.bottom - tt.top), col);
    }
    GdiRoundFrame(s, tt, 1, RGB(150, 156, 164));
    LONG tx = t.left + wdt * Value / MAX(Max, 1);
    RECT thumb = MakeRect(tx - 6, t.top - 8, 12, 22);
    BOOLEAN hot = w->Hot == Id || w->Pressed == Id;
    GdiRoundRect(s, thumb, 3, hot ? ShColors.HotTop : RGB(250, 250, 250), hot ? ShColors.SelBottom : RGB(214, 214, 214));
    GdiRoundFrame(s, thumb, 3, hot ? ShColors.SelBorder : RGB(112, 112, 112));
}

static VOID FlatSwatch(PSURFACE s, RECT r, ULONG Col, BOOLEAN Sel, BOOLEAN Hot)
{
    GdiFillRect(s, r, Col | 0xFF000000);
    GdiRoundFrame(s, r, 0, ARGB(60, 0, 0, 0));
    if (Sel || Hot) {
        GdiRoundFrame(s, InflateRectR(r, 3), 0, Sel ? RGB(20, 20, 20) : RGB(140, 140, 140));
        if (Sel) GdiRoundFrame(s, InflateRectR(r, 2), 0, RGB(20, 20, 20));
    }
}

static VOID PaintMetro(PSHWINDOW w, PSURFACE s, RECT c)
{
    ULONG head = RGB(30, 30, 34), soft = RGB(96, 100, 108);
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 28, "Colours for your windows, taskbar and Start screen", head);
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 48, "Pick a colour, or mix your own. The first ones are the theme's.", soft);
    /* the window colour */
    ULONG cur = ShAppearance.CustomColor ? ShAppearance.Color & 0xFFFFFF : 0;
    for (int i = 0; i < MCOLORS; i++) {
        RECT r = WcSwatch(c, i);
        BOOLEAN sel = i == 0 ? !ShAppearance.CustomColor : ShAppearance.CustomColor && cur == MetroWindow[i];
        FlatSwatch(s, r, i == 0 ? ThemeTint() : MetroWindow[i], sel, w->Hot == WC_SWATCH + i);
        if (i == 0) FontDraw(s, Apxw.FontSmall, r.left + 3, r.bottom - 5, "Auto", RGB(255, 255, 255));
    }
    PaintSlider(w, s, c, WC_HUE, "Hue:", (LONG)Mh, 359);
    PaintSlider(w, s, c, WC_SAT, "Saturation:", (LONG)Ms, 100);
    PaintSlider(w, s, c, WC_BRI, "Brightness:", (LONG)Mv, 100);
    /* what it looks like */
    RECT pv = McPreview(c);
    SmWin8PaintPreview(s, pv);
    GdiRoundFrame(s, InflateRectR(pv, 1), 0, RGB(160, 160, 160));
    /* the Start screen */
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 286, "Start screen background", head);
    GdiFillRect(s, MakeRect(c.left + 200, c.top + 281, c.right - c.left - 224, 1), RGB(220, 220, 224));
    for (int i = 0; i < MCOLORS; i++) {
        RECT r = McStart(c, i);
        BOOLEAN sel = i == 0 ? !ShAppearance.StartCustom : ShAppearance.StartCustom && (ShAppearance.StartColor & 0xFFFFFF) == MetroStart[i];
        ULONG col = MetroStart[i];
        if (i == 0) {                                            /* the theme's: a shade of the accent */
            ULONG a = ShColors.Accent | 0xFF000000;
            col = ShDark ? ShMix(a, RGB(12, 10, 16), 200) : ShMix(a, RGB(255, 255, 255), 214);
        }
        FlatSwatch(s, r, col, sel, w->Hot == MC_START + i);
        if (i == 0) FontDraw(s, Apxw.FontSmall, r.left + 2, r.bottom - 4, "Auto", ShDark ? RGB(255, 255, 255) : RGB(30, 30, 30));
    }
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 362, "Pattern:", head);
    for (int i = 0; i < SP_COUNT; i++) {
        RECT r = McPattern(c, i);
        r.top += 4;
        ULONG keep = ShAppearance.StartPattern;
        ShAppearance.StartPattern = (ULONG)i;                    /* each drawn in its own pattern */
        RECT pr = MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top - 18);
        RECT clip = s->Clip, cc;
        if (IntersectRect(&cc, &clip, &pr)) { SmWin8PaintPreview(s, pr); }
        ShAppearance.StartPattern = keep;
        BOOLEAN sel = ShAppearance.StartPattern == (ULONG)i, hot = w->Hot == MC_PATTERN + i;
        if (sel || hot) GdiRoundFrame(s, InflateRectR(pr, 3), 0, sel ? RGB(20, 20, 20) : RGB(140, 140, 140));
        if (sel) GdiRoundFrame(s, InflateRectR(pr, 2), 0, RGB(20, 20, 20));
        FontDraw(s, Apxw.FontSmall, r.left, r.bottom + 2, ShStartPatterns[i], RGB(40, 40, 46));
    }
    RECT ck = McTiles(c);
    ShDrawCheckbox(s, ck.left, ck.top + 1, ShAppearance.StartTilesAccent, w->Hot == MC_TILES);
    FontDraw(s, Apxw.FontUi, ck.left + 22, ck.top + 13, "Show every tile in the accent colour", RGB(20, 20, 20));

    RECT f = { c.left, c.bottom - 50, c.right, c.bottom };
    GdiFillRect(s, f, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(223, 223, 223));
    ShDrawButton(s, WcButton(c, WC_SAVE), "Save changes", w->Hot == WC_SAVE, w->Pressed == WC_SAVE);
    ShDrawButton(s, WcButton(c, WC_CANCEL), "Cancel", w->Hot == WC_CANCEL, w->Pressed == WC_CANCEL);
}

static VOID PaintWc(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (WcMetro) { PaintMetro(w, s, c); return; }
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 28, "Change the colour of your windows, Start menu and taskbar", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 48, "Click a colour, or mix your own below.", RGB(96, 110, 126));
    ULONG cur = ShAppearance.CustomColor ? ShAppearance.Color & 0xFFFFFF : 0;
    for (int i = 0; i < COLORS; i++) {
        RECT r = WcSwatch(c, i);
        BOOLEAN sel = i == 0 ? !ShAppearance.CustomColor : ShAppearance.CustomColor && cur == (Presets[i].Color & 0xFFFFFF);
        BOOLEAN hot = w->Hot == WC_SWATCH + i;
        if (sel || hot) ShDrawSelection(s, InflateRectR(r, 4), sel, hot);
        ULONG col = i == 0 ? ThemeTint() : Presets[i].Color;
        GdiRoundRect(s, r, 5, ShMix(col, RGB(255, 255, 255), 70), col);
        GdiRoundRect(s, MakeRect(r.left + 3, r.top + 2, r.right - r.left - 6, 14), 4, ARGB(140, 255, 255, 255), ARGB(20, 255, 255, 255));
        GdiRoundFrame(s, r, 5, ARGB(150, 0, 0, 0));
        if (i == 0) FontDraw(s, Apxw.FontSmall, r.left + 9, r.top + 30, "Theme", RGB(255, 255, 255));
    }
    if (w->Hot >= WC_SWATCH && w->Hot < WC_SWATCH + COLORS) {
        RECT r = WcSwatch(c, w->Hot - WC_SWATCH);
        PCSTR n = Presets[w->Hot - WC_SWATCH].Name;
        FontDraw(s, Apxw.FontSmall, r.left + (54 - FontMeasure(Apxw.FontSmall, n)) / 2, r.bottom + 13, n, RGB(60, 70, 82));
    }
    RECT ck = WcTransp(c);
    ShDrawCheckbox(s, ck.left, ck.top + 1, ShSettings.Transparency, w->Hot == WC_TRANSP);
    FontDraw(s, Apxw.FontUi, ck.left + 22, ck.top + 13, "Enable transparency", RGB(20, 20, 20));
    PaintSlider(w, s, c, WC_INTENSITY, "Colour intensity:", (LONG)ShSettings.Intensity, 100);
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 294, "Colour mixer", RGB(40, 52, 68));
    GdiFillRect(s, MakeRect(c.left + 124, c.top + 289, c.right - c.left - 148, 1), RGB(214, 224, 236));
    PaintSlider(w, s, c, WC_HUE, "Hue:", (LONG)Mh, 359);
    PaintSlider(w, s, c, WC_SAT, "Saturation:", (LONG)Ms, 100);
    PaintSlider(w, s, c, WC_BRI, "Brightness:", (LONG)Mv, 100);

    RECT f = { c.left, c.bottom - 50, c.right, c.bottom };
    GdiFillRect(s, f, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(f.left, f.top, f.right - f.left, 1), RGB(223, 223, 223));
    ShDrawButton(s, WcButton(c, WC_SAVE), "Save changes", w->Hot == WC_SAVE, w->Pressed == WC_SAVE);
    ShDrawButton(s, WcButton(c, WC_CANCEL), "Cancel", w->Hot == WC_CANCEL, w->Pressed == WC_CANCEL);
}

static int HitWc(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (WcMetro) {
        for (int i = 0; i < MCOLORS; i++) { r = WcSwatch(c, i); if (PtInRect(&r, x, y)) return WC_SWATCH + i; }
        for (int i = 0; i < MCOLORS; i++) { r = McStart(c, i); if (PtInRect(&r, x, y)) return MC_START + i; }
        for (int i = 0; i < SP_COUNT; i++) { r = McPattern(c, i); if (PtInRect(&r, x, y)) return MC_PATTERN + i; }
        r = McTiles(c); if (PtInRect(&r, x, y)) return MC_TILES;
        for (int id = WC_HUE; id <= WC_BRI; id++) { r = WcHit(c, id); if (PtInRect(&r, x, y)) return id; }
        for (int id = WC_SAVE; id <= WC_CANCEL; id++) { r = WcButton(c, id); if (PtInRect(&r, x, y)) return id; }
        return 0;
    }
    for (int i = 0; i < COLORS; i++) { r = WcSwatch(c, i); if (PtInRect(&r, x, y)) return WC_SWATCH + i; }
    r = WcTransp(c); if (PtInRect(&r, x, y)) return WC_TRANSP;
    for (int id = WC_INTENSITY; id <= WC_BRI; id++) { r = WcHit(c, id); if (PtInRect(&r, x, y)) return id; }
    for (int id = WC_SAVE; id <= WC_CANCEL; id++) { r = WcButton(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID SetColor(ULONG Color)
{
    ShAppearance.CustomColor = TRUE;
    ShAppearance.Color = Color & 0xFFFFFF;
    ColorChanged = TRUE;
    ShApplyAppearance(FALSE);
}

static VOID SliderTo(PSHWINDOW w, int Id, LONG x)
{
    RECT t = WcTrack(ShClientRect(w), Id);
    LONG max = Id == WC_HUE ? 359 : 100;
    LONG v = CLAMP((x - t.left) * max / MAX(t.right - t.left, 1), 0, max);
    if (Id == WC_INTENSITY) { if ((ULONG)v != ShSettings.Intensity) { ShApplyGlass((ULONG)v, ShSettings.Transparency); ColorChanged = TRUE; } }
    else {
        if (Id == WC_HUE) Mh = (ULONG)v; else if (Id == WC_SAT) Ms = (ULONG)v; else Mv = (ULONG)v;
        SetColor(ShHsvToRgb(Mh, Ms, Mv));
    }
    ShInvalidateWindow(w);
}

static VOID DragWc(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id >= WC_INTENSITY && id <= WC_BRI) SliderTo(w, id, x);
}

static VOID RestoreColor(VOID)
{
    ShAppearance.CustomColor = SavedLook.CustomColor;
    ShAppearance.Color = SavedLook.Color;
    ShAppearance.StartCustom = SavedLook.StartCustom;
    ShAppearance.StartColor = SavedLook.StartColor;
    ShAppearance.StartPattern = SavedLook.StartPattern;
    ShAppearance.StartTilesAccent = SavedLook.StartTilesAccent;
    ShApplyGlass(SavedIntensity, SavedTransp);
    ShApplyAppearance(FALSE);
}

static VOID ClickWc(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (WcMetro && id >= WC_SWATCH && id < WC_SWATCH + MCOLORS) {
        if (id == WC_SWATCH) { ShAppearance.CustomColor = FALSE; ColorChanged = TRUE; ShApplyAppearance(FALSE); }
        else SetColor(MetroWindow[id - WC_SWATCH]);
        SyncMixer();
    } else if (WcMetro && id >= MC_START && id < MC_START + MCOLORS) {
        ShAppearance.StartCustom = id != MC_START;
        ShAppearance.StartColor = MetroStart[id - MC_START];
        ColorChanged = TRUE;
    } else if (WcMetro && id >= MC_PATTERN && id < MC_PATTERN + SP_COUNT) {
        ShAppearance.StartPattern = (ULONG)(id - MC_PATTERN);
        ColorChanged = TRUE;
    } else if (WcMetro && id == MC_TILES) {
        ShAppearance.StartTilesAccent = !ShAppearance.StartTilesAccent;
        ColorChanged = TRUE;
    } else if (id >= WC_SWATCH && id < WC_SWATCH + COLORS) {
        if (id == WC_SWATCH) { ShAppearance.CustomColor = FALSE; ColorChanged = TRUE; ShApplyAppearance(FALSE); }
        else SetColor(Presets[id - WC_SWATCH].Color);
        SyncMixer();
    } else if (id == WC_TRANSP) {
        ShApplyGlass(ShSettings.Intensity, !ShSettings.Transparency);
        ColorChanged = TRUE;
    } else if (id >= WC_INTENSITY && id <= WC_BRI) {
        SliderTo(w, id, x);
    } else if (id == WC_SAVE) {
        ShSaveSettings();
        ColorChanged = FALSE;
        ShCloseWindow(w);
        return;
    } else if (id == WC_CANCEL) {
        if (ColorChanged) RestoreColor();
        ColorChanged = FALSE;
        ShCloseWindow(w);
        return;
    }
    ShInvalidateWindow(w);
}

static BOOLEAN QueryCloseWc(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (ColorChanged) RestoreColor();
    ColorChanged = FALSE;
    return TRUE;
}

static VOID KeyWc(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) ShRequestClose(w);
}

static VOID OpenedWc(PSHWINDOW w)
{
    SavedLook = ShAppearance;
    SavedIntensity = ShSettings.Intensity;
    SavedTransp = ShSettings.Transparency;
    ColorChanged = FALSE;
    SyncMixer();
    /* Metro Light and Dark: Windows 8's page, a little bigger, with the Start screen's colours */
    WcMetro = ShMetro8();
    LONG cw = WcMetro ? 640 : 560, ch = WcMetro ? 560 : 460;
    w->Title = WcMetro ? "Colour and Appearance" : "Window Color and Appearance";
    LONG top = MIN(w->Rect.top, MAX(0, (LONG)Apxw.Height - 48 - ch - TITLE_H - FRAME));
    w->Rect = MakeRect(w->Rect.left, top, cw + 2 * FRAME, ch + TITLE_H + FRAME);
}

VOID AppearanceInitialize(VOID)
{
    SHWINDOW *w = &BackgroundWindow;
    w->Title = "Desktop Background";
    w->Icon = ShIcons.Picture16;
    w->Rect = MakeRect(200, 40, 620 + 2 * FRAME, 566 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = PaintBg;
    w->HitTest = HitBg;
    w->Click = ClickBg;
    w->Key = KeyBg;
    w->MenuCommand = MenuBg;
    w->QueryClose = QueryCloseBg;
    w->Opened = OpenedLook;

    w = &WindowColorWindow;
    w->Title = "Window Color and Appearance";
    w->Icon = ShIcons.Palette16;
    w->Rect = MakeRect(230, 80, 560 + 2 * FRAME, 460 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = PaintWc;
    w->HitTest = HitWc;
    w->Click = ClickWc;
    w->Drag = DragWc;
    w->Key = KeyWc;
    w->QueryClose = QueryCloseWc;
    w->Opened = OpenedWc;
}
