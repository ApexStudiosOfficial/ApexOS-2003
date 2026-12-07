/*
 * style.c - the theme families: how window frames, caption buttons, the
 * taskbar, the start menu, popup menus and push buttons are drawn.
 *
 *   Aero       glass with a blurred wallpaper behind it (Windows 7)
 *   Fluent     solid "mica" frames, flat caption buttons, a centred taskbar of
 *              icons and a centred start menu (Windows 11), dark or light
 *   Metro      flat, square, solid colour frames, centred titles (Windows 8)
 *   Kid's Toy  rounded, glossy blue, olive green or silver title bars and a
 *              green start button (Windows XP's Luna)
 *   Classic    grey 3D bevels and navy title bars (Windows 95/98)
 *
 * The window geometry (frame and title height) is the same in every style,
 * so apps never need to know which one is in use.
 */
#include "shell.h"

ULONG ShStyle;
BOOLEAN ShDark;
const PCSTR ShStyleNames[STYLE_COUNT] = { "Aero", "Fluent", "Metro", "Kid's Toy", "Classic" };

/* Apex Plus's looks (Milestone 28): variations within a family. Aero: Helvetica Aqua (gel
   buttons, pinstripes) and Liquid Glass (clear glass that bends the light); Classic: Y2K
   (warm grey and a fading title bar) and 80s (white, black lines, no 3D); Kid's Toy: the three
   Cows (Plex's blue plastic, Slate's frosted silver over dark slate, Jade's smoke and black) */
static BOOLEAN Eighties(VOID) { return ShStyle == STYLE_CLASSIC && (ShLook == LOOK_80S || ShLook == LOOK_MAC84); }   /* flat: white, black lines */
/* Apex Plus's Macintosh eras (Milestone 39): 1984 (black on white, striped title bars, the close box
   on the left) and 1999 (Platinum: light grey, ridged title bars, soft bevels) */
static BOOLEAN Mac84(VOID) { return ShStyle == STYLE_CLASSIC && ShLook == LOOK_MAC84; }
static BOOLEAN Mac99(VOID) { return ShStyle == STYLE_CLASSIC && ShLook == LOOK_MAC99; }
BOOLEAN StyMacFrame(VOID) { return Mac84() || Mac99(); }
static BOOLEAN Cow(VOID) { return ShStyle == STYLE_LUNA && ShLook >= LOOK_PLEX && ShLook <= LOOK_JADE; }
static BOOLEAN Liquid(VOID) { return ShStyle == STYLE_AERO && ShLook == LOOK_LIQUID; }
static BOOLEAN Aqua(VOID) { return ShStyle == STYLE_AERO && (ShLook == LOOK_AQUA || ShLook == LOOK_GLASSCORE); }   /* Glass Core: the same gel and pinstripes, in silver */
BOOLEAN StyOwnCaptionButtons(VOID) { return Liquid() || Aqua(); }
ULONG ShY2kFace = RGB(212, 208, 200), ShY2kTitle = RGB(10, 36, 106), ShY2kTitle2 = RGB(166, 202, 240), ShY2kHot = RGB(10, 36, 106);
ULONG StyClassicFace(VOID) { return ShLook == LOOK_Y2K ? ShY2kFace : (ShLook == LOOK_80S || ShLook == LOOK_MAC84) ? RGB(255, 255, 255) : ShLook == LOOK_MAC99 ? RGB(221, 221, 221) : RGB(192, 192, 192); }
static ULONG Face(VOID) { return ShLook == LOOK_Y2K ? ShY2kFace : (ShLook == LOOK_80S || ShLook == LOOK_MAC84) ? RGB(255, 255, 255) : ShLook == LOOK_MAC99 ? RGB(221, 221, 221) : RGB(192, 192, 192); }
ULONG StyClassicHot(VOID) { return ShLook == LOOK_Y2K ? ShY2kHot : ShLook == LOOK_80S ? RGB(0, 0, 170) : ShLook == LOOK_MAC84 ? RGB(0, 0, 0) : ShLook == LOOK_MAC99 ? RGB(51, 51, 153) : RGB(0, 0, 128); }
static ULONG ClassicHot(VOID) { return ShLook == LOOK_Y2K ? ShY2kHot : ShLook == LOOK_80S ? RGB(0, 0, 170) : ShLook == LOOK_MAC84 ? RGB(0, 0, 0) : ShLook == LOOK_MAC99 ? RGB(51, 51, 153) : RGB(0, 0, 128); }
static ULONG LunaHot(VOID) { return Cow() && ShLook != LOOK_PLEX ? (ShColors.Accent | 0xFF000000) : RGB(49, 106, 197); }
static ULONG LiquidTint(BOOLEAN Active) { return ShSettings.Transparency ? (Active ? ARGB(46, 236, 242, 250) : ARGB(96, 226, 230, 238)) : ARGB(215, 236, 240, 246); }
/* glass: Aero's, or Liquid Glass's */
static VOID PlusGlass(PSURFACE s, RECT r, LONG Radius, ULONG Tint, ULONG Gloss)
{
    if (Liquid()) GdiLiquidGlass(s, Apxw.Wallpaper, Apxw.WallBlur, r, Radius ? Radius + 4 : 0, LiquidTint(TRUE), 8);
    else GdiGlass(s, Apxw.WallBlur, r, Radius, Tint, Gloss);
}
/* Kid's Toy's matte plastic (Milestone 38): a fine, even grain over the colour, like moulded
   plastic, rather than a glossy shine. Only on solid pixels (the rounded corners stay clear). */
static VOID Plastic(PSURFACE s, RECT r, LONG Amount)
{
    RECT c;
    if (!IntersectRect(&c, &s->Clip, &r)) return;
    for (LONG y = c.top; y < c.bottom; y++) {
        PULONG row = s->Bits + y * s->Stride;
        for (LONG x = c.left; x < c.right; x++) {
            ULONG p = row[x];
            if ((p >> 24) != 0xFF) continue;
            ULONG h = (ULONG)(x * 374761393) + (ULONG)(y * 668265263);
            h = (h ^ (h >> 13)) * 1274126177u;
            h ^= h >> 16;
            LONG d = (LONG)(h % (ULONG)(2 * Amount + 1)) - Amount;
            LONG rr = (LONG)((p >> 16) & 0xFF) + d, gg = (LONG)((p >> 8) & 0xFF) + d, bb = (LONG)(p & 0xFF) + d;
            rr = rr < 0 ? 0 : rr > 255 ? 255 : rr; gg = gg < 0 ? 0 : gg > 255 ? 255 : gg; bb = bb < 0 ? 0 : bb > 255 ? 255 : bb;
            row[x] = 0xFF000000 | ((ULONG)rr << 16) | ((ULONG)gg << 8) | (ULONG)bb;
        }
    }
}

/* a matte plastic band: a soft light top, the colour through the middle, a little darker
   underneath and a faint lip of light at the very bottom (plastic catching the light) */
static VOID PlasticBand(PSURFACE s, RECT r, ULONG c)
{
    LONG h = r.bottom - r.top, w = r.right - r.left, a = h * 3 / 10, b = h * 17 / 20;
    GdiGradientRect(s, MakeRect(r.left, r.top, w, a), ShMix(c, RGB(255, 255, 255), 80), ShMix(c, RGB(255, 255, 255), 28));
    GdiGradientRect(s, MakeRect(r.left, r.top + a, w, b - a), ShMix(c, RGB(255, 255, 255), 18), ShMix(c, RGB(0, 0, 0), 26));
    GdiGradientRect(s, MakeRect(r.left, r.top + b, w, h - b), ShMix(c, RGB(0, 0, 0), 26), ShMix(c, RGB(255, 255, 255), 22));
}

static ULONG Tint(VOID) { const APX_THEME *t = &ShThemes[ShSettings.Theme]; return ShAppearance.CustomColor ? ShAppearance.Color & 0xFFFFFF : RGB(t->Tint[0], t->Tint[1], t->Tint[2]); }
static ULONG Luma(ULONG c) { return (GetR(c) * 30 + GetG(c) * 59 + GetB(c) * 11) / 100; }

/* ------------------------------------------------------------ drawing helpers */
static VOID HGradient(PSURFACE s, RECT r, ULONG Left, ULONG Right)
{
    LONG w = r.right - r.left;
    for (LONG x = 0; x < w; x++) GdiFillRect(s, MakeRect(r.left + x, r.top, 1, r.bottom - r.top), ShMix(Left, Right, (ULONG)(x * 255 / MAX(w - 1, 1))));
}

/* Windows 95's pressed-button pattern: every other pixel white over the grey (the active task) */
static VOID Dither(PSURFACE s, RECT r)
{
    RECT c;
    if (!IntersectRect(&c, &s->Clip, &r)) return;
    for (LONG y = c.top; y < c.bottom; y++) {
        PULONG row = s->Bits + y * s->Stride;
        for (LONG x = c.left + ((c.left + y) & 1); x < c.right; x += 2) row[x] = Eighties() ? 0xFF000000 : 0xFFFFFFFF;
    }
}

/* a soft shadow under a rounded shape, Shadow pixels deep */
static VOID SoftShadow(PSURFACE s, RECT r, LONG Radius, LONG Shadow, LONG Dy)
{
    for (LONG i = Shadow; i >= 1; i--)
        GdiRoundRect(s, (RECT){ r.left - i, r.top - i + Dy, r.right + i, r.bottom + i + Dy }, Radius + i, ARGB(7, 0, 0, 0), ARGB(9, 0, 0, 0));
}

/* the Windows 95 3D edge: Raised for buttons and frames, sunken for wells */
VOID StyBevel(PSURFACE s, RECT r, BOOLEAN Raised)
{
    if (Eighties()) { GdiRoundFrame(s, r, 0, RGB(0, 0, 0)); return; }
    if (Mac99()) {                                          /* Platinum: a dark outline, white light above, soft grey below */
        LONG w = r.right - r.left, h = r.bottom - r.top;
        GdiRoundFrame(s, r, 0, Raised ? RGB(68, 68, 68) : RGB(119, 119, 119));
        GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, w - 2, 1), Raised ? RGB(255, 255, 255) : RGB(170, 170, 170));
        GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, h - 2), Raised ? RGB(255, 255, 255) : RGB(170, 170, 170));
        GdiFillRect(s, MakeRect(r.left + 2, r.bottom - 2, w - 3, 1), Raised ? RGB(170, 170, 170) : RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(r.right - 2, r.top + 2, 1, h - 3), Raised ? RGB(170, 170, 170) : RGB(255, 255, 255));
        return;
    }
    ULONG a = Raised ? RGB(255, 255, 255) : RGB(128, 128, 128), b = Raised ? RGB(0, 0, 0) : RGB(255, 255, 255);
    ULONG a2 = Raised ? RGB(223, 223, 223) : RGB(0, 0, 0), b2 = Raised ? RGB(128, 128, 128) : RGB(223, 223, 223);
    LONG w = r.right - r.left, h = r.bottom - r.top;
    GdiFillRect(s, MakeRect(r.left, r.top, w, 1), Raised ? a2 : a);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, h), Raised ? a2 : a);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, w, 1), b);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, h), b);
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, w - 2, 1), Raised ? a : a2);
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, h - 2), Raised ? a : a2);
    GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, w - 2, 1), b2);
    GdiFillRect(s, MakeRect(r.right - 2, r.top + 1, 1, h - 2), b2);
}

/* ------------------------------------------------------------ caption buttons */
RECT StyCaptionRect(PSHWINDOW w, int Kind)
{
    RECT r = w->Rect, none = { 0, 0, 0, 0 };
    if (Kind == 0 && w->Dialog) return none;
    if (Kind == 1 && (w->Dialog || w->FixedSize)) return none;
    int slot = Kind == 2 ? 0 : Kind == 1 ? 1 : (w->FixedSize ? 1 : 2);
    switch (ShStyle) {
    case STYLE_FLUENT: return MakeRect(r.right - 46 * (slot + 1) - 1, r.top + 1, 46, 28);
    case STYLE_METRO:
        if (ShLook == LOOK_METRO10) return MakeRect(r.right - 1 - 46 * (slot + 1), r.top + 1, 46, 29);   /* Windows 10's, flush in the corner */
        if (slot == 0) return MakeRect(r.right - FRAME - 46, r.top + 1, 46, 21);
        return MakeRect(r.right - FRAME - 46 - 27 * slot, r.top + 1, 27, 21);
    case STYLE_LUNA: return MakeRect(r.right - 6 - 23 * (slot + 1) + 2, r.top + 5, 21, 21);
    case STYLE_CLASSIC:
        if (StyMacFrame()) {                                 /* the close box on the left, zoom and collapse on the right */
            if (Kind == 2) return MakeRect(r.left + 9, r.top + 6, 13, 13);
            if (Kind == 1) return MakeRect(r.right - 9 - 13, r.top + 6, 13, 13);
            return MakeRect(r.right - 9 - 13 - (w->FixedSize ? 0 : 19), r.top + 6, 13, 13);
        }
        if (slot == 0) return MakeRect(r.right - 6 - 16, r.top + 7, 16, 14);
        return MakeRect(r.right - 6 - 16 - 2 - 16 * slot, r.top + 7, 16, 14);
    default:
        if (StyOwnCaptionButtons()) return MakeRect(r.right - FRAME - 2 - 24 * (slot + 1) + 2, r.top + 6, 20, 20);   /* round ones */
        if (slot == 0) return MakeRect(r.right - FRAME - 44, r.top + 1, 44, 19);
        return MakeRect(r.right - FRAME - 44 - 26 * slot, r.top + 1, 26, 19);
    }
}

/* the thin glyphs of Fluent and Metro */
static VOID ThinGlyph(PSURFACE s, RECT r, int Kind, BOOLEAN Maximized, ULONG c)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    if (Kind == 0) GdiFillRect(s, MakeRect(cx - 5, cy, 10, 1), c);
    else if (Kind == 1 && !Maximized) GdiRoundFrame(s, MakeRect(cx - 5, cy - 5, 10, 10), 0, c);
    else if (Kind == 1) {
        GdiRoundFrame(s, MakeRect(cx - 5, cy - 3, 8, 8), 0, c);
        GdiFillRect(s, MakeRect(cx - 3, cy - 5, 8, 1), c);
        GdiFillRect(s, MakeRect(cx + 4, cy - 5, 1, 8), c);
    } else {
        GdiLine(s, cx - 5, cy - 5, cx + 5, cy + 5, c);
        GdiLine(s, cx + 5, cy - 5, cx - 5, cy + 5, c);
    }
}

/* the chunky glyphs of Kid's Toy and Classic */
static VOID BoldGlyph(PSURFACE s, RECT r, int Kind, BOOLEAN Maximized, ULONG c, LONG Size)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, h = Size / 2;
    if (Kind == 0) GdiFillRect(s, MakeRect(cx - h, cy + h - 2, Size - 2, 2), c);
    else if (Kind == 1 && !Maximized) { GdiRoundFrame(s, MakeRect(cx - h, cy - h, Size, Size), 0, c); GdiFillRect(s, MakeRect(cx - h, cy - h, Size, 2), c); }
    else if (Kind == 1) {
        GdiRoundFrame(s, MakeRect(cx - h + 3, cy - h, Size - 3, Size - 3), 0, c);
        GdiFillRect(s, MakeRect(cx - h + 3, cy - h, Size - 3, 2), c);
        RECT f = MakeRect(cx - h, cy - h + 3, Size - 3, Size - 3);
        GdiRoundFrame(s, f, 0, c);
        GdiFillRect(s, MakeRect(f.left, f.top, Size - 3, 2), c);
    } else {
        for (LONG d = 0; d < 2; d++) {
            GdiLine(s, cx - h + d, cy - h, cx + h - 1 + d - 1, cy + h - 1, c);
            GdiLine(s, cx + h - 1 - d, cy - h, cx - h + 1 - d, cy + h - 1, c);
        }
    }
}

VOID StyDrawCaptionButton(PSURFACE s, RECT r, int Kind, BOOLEAN Hot, BOOLEAN Pressed, BOOLEAN Maximized, BOOLEAN Active)
{
    switch (ShStyle) {
    case STYLE_FLUENT: {
        ULONG ink = ShDark ? (Active ? RGB(255, 255, 255) : RGB(150, 150, 150)) : (Active ? RGB(20, 20, 20) : RGB(140, 140, 140));
        if (Kind == 2 && (Hot || Pressed)) { GdiFillRect(s, r, Pressed ? RGB(150, 30, 20) : RGB(196, 43, 28)); ink = RGB(255, 255, 255); }
        else if (Hot || Pressed) GdiFillRect(s, r, ShDark ? ARGB(Pressed ? 20 : 30, 255, 255, 255) : ARGB(Pressed ? 25 : 15, 0, 0, 0));
        ThinGlyph(s, r, Kind, Maximized, ink);
        return;
    }
    case STYLE_METRO: {
        if (ShLook == LOOK_METRO10) {
            ULONG ink = ShDark ? (Active ? RGB(255, 255, 255) : RGB(130, 130, 130)) : (Active ? RGB(0, 0, 0) : RGB(153, 153, 153));
            if (Kind == 2 && (Hot || Pressed)) { GdiFillRect(s, r, Pressed ? RGB(241, 112, 122) : RGB(232, 17, 35)); ink = RGB(255, 255, 255); }
            else if (Hot || Pressed) GdiFillRect(s, r, ShDark ? (Pressed ? RGB(80, 80, 80) : RGB(60, 60, 60)) : (Pressed ? RGB(204, 204, 204) : RGB(229, 229, 229)));
            ThinGlyph(s, r, Kind, Maximized, ink);
            return;
        }
        ULONG frame = ShColors.TitleBar;
        BOOLEAN light = Luma(frame) > 160;
        ULONG ink = light ? RGB(40, 40, 40) : RGB(255, 255, 255);
        if (Kind == 2) GdiFillRect(s, r, Pressed ? RGB(153, 61, 61) : Hot ? RGB(224, 67, 67) : (Active ? RGB(199, 80, 80) : ShMix(frame, RGB(199, 80, 80), 100)));
        else if (Hot || Pressed) GdiFillRect(s, r, Pressed ? ShMix(frame, RGB(0, 0, 0), 60) : ShMix(frame, RGB(255, 255, 255), 50));
        ThinGlyph(s, r, Kind, Maximized, Kind == 2 ? RGB(255, 255, 255) : ink);
        return;
    }
    case STYLE_LUNA: {
        /* matte plastic keys: a soft gradient, light pooling at the bottom right, a white rim */
        ULONG t = Tint();
        BOOLEAN light = Luma(t) > 170;
        ULONG top, bot;
        if (Kind == 2) { top = Hot ? RGB(236, 132, 104) : RGB(222, 112, 82); bot = Pressed ? RGB(150, 40, 10) : RGB(186, 58, 28); }
        else if (light) { top = Hot ? RGB(255, 255, 255) : RGB(250, 250, 252); bot = Pressed ? ShMix(t, RGB(0, 0, 0), 60) : ShMix(t, RGB(0, 0, 0), 15); }
        else { top = ShMix(t, RGB(255, 255, 255), Hot ? 140 : 100); bot = Pressed ? ShMix(t, RGB(0, 0, 0), 80) : ShMix(t, RGB(0, 0, 0), 25); }
        if (!Active) { top = ShMix(top, RGB(225, 228, 240), 130); bot = ShMix(bot, RGB(205, 210, 228), 130); }
        GdiRoundRect(s, r, 3, top, bot);
        if (!Pressed) GdiSoftGlow(s, r.right - 6, r.bottom - 6, 9, ARGB(Hot ? 90 : 60, 255, 255, 255));
        Plastic(s, InflateRectR(r, -1), 3);
        GdiRoundFrame(s, r, 3, light && Kind != 2 ? ShMix(t, RGB(0, 0, 0), 60) : ARGB(235, 255, 255, 255));
        BoldGlyph(s, r, Kind, Maximized, light && Kind != 2 ? RGB(60, 64, 84) : RGB(255, 255, 255), 9);
        return;
    }
    case STYLE_CLASSIC:
        if (Mac84()) {                                       /* a plain white box in a gap of the stripes; pressed, a starburst */
            GdiFillRect(s, InflateRectR(r, 2), RGB(255, 255, 255));
            if (!Active) return;
            GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
            if (Pressed) {
                LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
                GdiLine(s, cx, r.top + 2, cx, r.bottom - 3, RGB(0, 0, 0));
                GdiLine(s, r.left + 2, cy, r.right - 3, cy, RGB(0, 0, 0));
                GdiLine(s, r.left + 3, r.top + 3, r.right - 4, r.bottom - 4, RGB(0, 0, 0));
                GdiLine(s, r.right - 4, r.top + 3, r.left + 3, r.bottom - 4, RGB(0, 0, 0));
            } else if (Kind == 1) GdiRoundFrame(s, MakeRect(r.left, r.top, 8, 8), 0, RGB(0, 0, 0));          /* zoom: a box in the box */
            else if (Kind == 0) GdiFillRect(s, MakeRect(r.left, (r.top + r.bottom) / 2 - 1, r.right - r.left, 2), RGB(0, 0, 0));   /* collapse */
            return;
        }
        if (Mac99()) {                                       /* small square wells with a soft bevel */
            GdiFillRect(s, InflateRectR(r, 2), Active ? RGB(221, 221, 221) : RGB(238, 238, 238));
            if (!Active) return;
            GdiFillRect(s, r, Pressed ? RGB(150, 150, 150) : (Hot ? RGB(238, 238, 238) : RGB(204, 204, 204)));
            GdiRoundFrame(s, r, 0, RGB(68, 68, 68));
            GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, 1), Pressed ? RGB(110, 110, 110) : RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, r.bottom - r.top - 2), Pressed ? RGB(110, 110, 110) : RGB(255, 255, 255));
            if (Kind == 1) GdiRoundFrame(s, MakeRect(r.left + 3, r.top + 3, 5, 5), 0, RGB(68, 68, 68));
            else if (Kind == 0) GdiFillRect(s, MakeRect(r.left + 3, (r.top + r.bottom) / 2 - 1, r.right - r.left - 6, 2), RGB(68, 68, 68));
            return;
        }
        if (Eighties()) {                                    /* white boxes; pressed, they turn black */
            GdiFillRect(s, r, Pressed ? RGB(0, 0, 0) : RGB(255, 255, 255));
            GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
            BoldGlyph(s, r, Kind, Maximized, Pressed ? RGB(255, 255, 255) : RGB(0, 0, 0), 7);
            return;
        }
        GdiFillRect(s, r, Face());
        StyBevel(s, r, !Pressed);
        {
            RECT g = Pressed ? MakeRect(r.left + 1, r.top + 1, r.right - r.left, r.bottom - r.top) : r;
            BoldGlyph(s, g, Kind, Maximized, RGB(0, 0, 0), 7);
        }
        return;
    default:
        if (Aqua()) {                                       /* gel bubbles: aqua, the close one red */
            ULONG top = Kind == 2 ? RGB(250, 110, 96) : RGB(120, 206, 255), bot = Kind == 2 ? RGB(176, 26, 14) : RGB(8, 108, 204);
            if (!Active && !Hot) { top = RGB(226, 232, 240); bot = RGB(160, 172, 188); }
            if (Pressed) { top = ShMix(top, RGB(0, 0, 0), 60); bot = ShMix(bot, RGB(0, 0, 0), 60); }
            GdiRoundRect(s, r, 10, top, bot);
            GdiSoftGlow(s, (r.left + r.right) / 2, r.bottom - 4, 7, ARGB(Hot ? 150 : 90, 255, 255, 255));
            GdiRoundRect(s, MakeRect(r.left + 4, r.top + 2, 12, 8), 4, ARGB(200, 255, 255, 255), ARGB(30, 255, 255, 255));
            GdiRoundFrame(s, r, 10, ShMix(bot, RGB(0, 0, 0), 80));
            if (Hot || Pressed) BoldGlyph(s, r, Kind, Maximized, ARGB(220, 40, 20, 10), 6);
        } else if (Liquid()) {                              /* clear glass pills; close turns red when pointed at */
            ULONG fill = Kind == 2 && (Hot || Pressed) ? ARGB(Pressed ? 230 : 200, 232, 60, 50) : ARGB(Pressed ? 150 : Hot ? 120 : 64, 255, 255, 255);
            GdiRoundRect(s, r, 10, fill, fill);
            GdiRoundFrame(s, r, 10, ARGB(170, 255, 255, 255));
            GdiRoundFrame(s, InflateRectR(r, 1), 11, ARGB(50, 0, 10, 30));
            ThinGlyph(s, InflateRectR(r, -1), Kind, Maximized, Kind == 2 && (Hot || Pressed) ? RGB(255, 255, 255) : (Active ? RGB(30, 34, 44) : RGB(110, 116, 128)));
        }
        break;
    }
}

/* ------------------------------------------------------------ window frames */
VOID StyDrawShadow(PSURFACE s, RECT r, BOOLEAN Maximized, BOOLEAN Active)
{
    /* a soft drop shadow, like Windows 7's: wider and darker under the active window, a little
       lower than the window so it falls under it; drawn as rings so only the edge is touched */
    if (Maximized || ShStyle == STYLE_CLASSIC) return;
    LONG n = ShStyle == STYLE_FLUENT ? 20 : ShStyle == STYLE_METRO ? 12 : ShStyle == STYLE_LUNA ? 9 : 18;
    if (!Active) n = n * 2 / 3;
    LONG peak = ShStyle == STYLE_LUNA ? (Active ? 70 : 45) : (Active ? 96 : 56);
    LONG dy = n / 4, radius = ShStyle == STYLE_METRO ? 0 : 7;
    for (LONG i = n; i >= 1; i--) {
        LONG k = n - i + 1;                                  /* 1 at the outside, n next to the window */
        LONG a = peak * k * k / (n * n);
        if (a < 2) continue;
        RECT sr = { r.left - i, r.top - i + dy, r.right + i, r.bottom + i + dy };
        GdiRoundFrame(s, sr, radius ? radius + i / 3 : 0, ARGB((ULONG)a, 0, 8, 22));
    }
    /* the rings are lower than the window: the strip just under it is the darkest part */
    if (dy > 0) GdiFillRect(s, MakeRect(r.left, r.bottom, r.right - r.left, dy), ARGB((ULONG)peak, 0, 8, 22));
}

/* frame, title bar and title; Right = where the caption buttons begin */
/* Mica (Milestone 27): remade when the wallpaper or light/dark changes */
static PSURFACE Mica;
static ULONG MicaSum;
static BOOLEAN MicaDark;
static PSURFACE StyMica(VOID)
{
    PSURFACE b = Apxw.WallBlur;
    if (!b) return NULL;
    ULONG sum = (ULONG)b->Width * 31 + (ULONG)b->Height;
    for (LONG i = 0; i < 64; i++) sum = sum * 33 + b->Bits[(i * 7919u) % (ULONG)(b->Height) * b->Stride + (i * 104729u) % (ULONG)b->Width];
    if (!Mica || sum != MicaSum || MicaDark != ShDark) {
        if (Mica) GdiFreeSurface(Mica);
        Mica = GdiMakeMica(b, ShDark);
        MicaSum = sum;
        MicaDark = ShDark;
    }
    return Mica;
}

VOID StyDrawFrame(PSURFACE s, PSHWINDOW w, BOOLEAN Active, LONG Right)
{
    RECT r = w->Rect, clip = s->Clip, tc;
    BOOLEAN max = w->Maximized;
    LONG iconX = r.left + 9, titleX = r.left + 34;
    BOOLEAN noIcon = w->Dialog && !w->Icon;
    if (noIcon) titleX = r.left + 12;
    ULONG titleInk = Active ? ShColors.TitleText : ShColors.TitleTextInactive;
    PAPXFONT font = Apxw.FontUi;
    BOOLEAN center = FALSE, glow = FALSE;
    LONG baseline = r.top + 20;

    switch (ShStyle) {
    case STYLE_FLUENT: {
        /* Windows 11: Mica on the active window (a hint of the wallpaper's colour, fixed to the
           screen, not to the window), plain on the others; plain everywhere without transparency */
        LONG rad = max ? 0 : 8;
        PSURFACE mica = Active && ShSettings.Transparency ? StyMica() : NULL;
        if (mica) GdiStretchSurface(s, r, mica, r, rad);
        else {
            ULONG base = Active ? ShColors.TitleBar : ShColors.TitleBarInactive;
            GdiRoundRect(s, r, rad, base | 0xFF000000, base | 0xFF000000);
        }
        GdiRoundFrame(s, r, rad, ShDark ? RGB(70, 70, 70) : RGB(200, 200, 200));
        baseline = r.top + 20;
        break;
    }
    case STYLE_METRO: {
        ULONG f = Active ? ShColors.TitleBar : ShColors.TitleBarInactive;
        GdiFillRect(s, r, f);
        if (ShLook == LOOK_METRO10) {                    /* a one-pixel edge in the accent; the title on the left */
            GdiRoundFrame(s, r, 0, Active ? (ShColors.Accent | 0xFF000000) : (ShDark ? RGB(70, 70, 70) : RGB(170, 170, 170)));
            iconX = r.left + 8;
            titleX = noIcon ? r.left + 12 : r.left + 32;
            baseline = r.top + 20;
            break;
        }
        GdiRoundFrame(s, r, 0, ShMix(f, RGB(0, 0, 0), 60));
        center = TRUE;
        break;
    }
    case STYLE_LUNA: {
        /* Kid's Toy: moulded matte plastic (Milestone 38). The frame is the title's colour a shade
           darker, with a light inner edge; the title bar is a soft plastic band with a fine grain
           and rounded top corners. Inactive windows fade towards a pale, washed-out tint. */
        ULONG t = Tint();
        if (!Active) t = ShMix(t, Luma(t) > 170 ? RGB(236, 236, 240) : RGB(200, 210, 235), 140);
        ULONG lo = ShMix(t, RGB(0, 0, 0), 50);
        LONG rad = max ? 0 : 8;
        RECT bar = { r.left, r.top, r.right, r.top + TITLE_H }, clip2;
        GdiRoundRect(s, r, rad, t, lo);                                   /* the frame colour all round */
        GdiFillRect(s, MakeRect(r.left, r.top + 16, r.right - r.left, r.bottom - r.top - 16), lo);
        if (!max) {                                                       /* the plastic's edge: light inside, dark out */
            GdiFillRect(s, MakeRect(r.left + 1, bar.bottom, 1, r.bottom - bar.bottom - 1), ShMix(lo, RGB(255, 255, 255), 70));
            GdiFillRect(s, MakeRect(r.right - 2, bar.bottom, 1, r.bottom - bar.bottom - 1), ShMix(lo, RGB(0, 0, 0), 40));
            GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, r.right - r.left - 2, 1), ShMix(lo, RGB(0, 0, 0), 40));
        }
        if (IntersectRect(&clip2, &clip, &bar)) {
            GdiSetClip(s, &clip2);
            RECT band = { bar.left + (max ? 0 : 1), bar.top + 1, bar.right - (max ? 0 : 1), bar.bottom };
            PlasticBand(s, band, t);
            /* the rounded corners: the band is square, so the corners are cut back to the frame's shape */
            if (rad) {
                RECT top = { bar.left, bar.top, bar.right, bar.top + rad };
                RECT tc2;
                if (IntersectRect(&tc2, &clip2, &top)) {
                    GdiSetClip(s, &tc2);
                    GdiRoundRect(s, MakeRect(bar.left, bar.top, bar.right - bar.left, TITLE_H), rad, ShMix(t, RGB(255, 255, 255), 90), ShMix(t, RGB(255, 255, 255), 30));
                    GdiSetClip(s, &clip2);
                }
            }
            GdiFillRect(s, MakeRect(bar.left + rad / 2 + 2, bar.top + 1, bar.right - bar.left - rad - 4, 1), ARGB(140, 255, 255, 255));
            if (ShLook == LOOK_SLATE)                                     /* Cow Slate: the deep blue band under a frosted title */
                GdiGradientRect(s, MakeRect(band.left, bar.bottom - 5, band.right - band.left, 5),
                                Active ? RGB(44, 74, 156) : RGB(140, 152, 180), Active ? RGB(26, 48, 116) : RGB(120, 132, 160));
            else if (ShLook == LOOK_PLEX && Active)                       /* Cow Plex: a bright rim of light along the bottom */
                GdiFillRect(s, MakeRect(band.left, bar.bottom - 2, band.right - band.left, 1), ARGB(150, 190, 225, 255));
            else if (ShLook == LOOK_JADE && Active)                       /* Cow Jade: frosted, with a thin jade line */
                GdiFillRect(s, MakeRect(band.left, bar.bottom - 2, band.right - band.left, 2), ShColors.Accent | 0xC0000000);
            Plastic(s, bar, Cow() ? 4 : 5);
            GdiSetClip(s, &clip);
        }
        if (!max) Plastic(s, MakeRect(r.left, bar.bottom, r.right - r.left, r.bottom - bar.bottom), 3);
        font = Apxw.FontUiBold;
        baseline = r.top + 21;
        break;
    }
    case STYLE_CLASSIC: {
        if (Mac84() || Mac99()) {
            /* 1984: white, a black line and a hard shadow, the title bar striped with six black lines
               and the title in a white gap in the middle. 1999 (Platinum): light grey with a dark line
               and soft bevels, the title bar ridged in grey and white. Inactive, both go plain. */
            BOOLEAN m84 = Mac84();
            ULONG body = m84 ? RGB(255, 255, 255) : RGB(221, 221, 221);
            GdiFillRect(s, MakeRect(r.left + 2, r.top + 2, r.right - r.left, r.bottom - r.top), m84 ? RGB(0, 0, 0) : ARGB(80, 0, 0, 0));
            GdiFillRect(s, r, body);
            GdiRoundFrame(s, r, 0, m84 ? RGB(0, 0, 0) : RGB(68, 68, 68));
            if (!m84) {
                GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, 1), RGB(255, 255, 255));
                GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 1, r.bottom - r.top - 2), RGB(255, 255, 255));
                GdiFillRect(s, MakeRect(r.right - 2, r.top + 1, 1, r.bottom - r.top - 2), RGB(170, 170, 170));
                GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 2, r.right - r.left - 2, 1), RGB(170, 170, 170));
            }
            RECT bar = { r.left + 1, r.top + 1, r.right - 1, r.top + 24 };
            if (Active)
                for (LONG y = bar.top + 4, k = 0; k < 6 && y < bar.bottom - 3; y += m84 ? 2 : 3, k++) {
                    if (m84) GdiFillRect(s, MakeRect(bar.left + 3, y, bar.right - bar.left - 6, 1), RGB(0, 0, 0));
                    else {
                        GdiFillRect(s, MakeRect(bar.left + 5, y, bar.right - bar.left - 10, 1), RGB(255, 255, 255));
                        GdiFillRect(s, MakeRect(bar.left + 5, y + 1, bar.right - bar.left - 10, 1), RGB(153, 153, 153));
                    }
                }
            GdiFillRect(s, MakeRect(r.left + 1, bar.bottom, r.right - r.left - 2, 1), m84 ? RGB(0, 0, 0) : RGB(136, 136, 136));
            font = Apxw.FontUiBold;
            LONG tw = FontMeasure(font, ShTitle(w));
            LONG tx = MAX(r.left + 32, (r.left + r.right) / 2 - tw / 2);
            GdiFillRect(s, MakeRect(tx - 8, bar.top + 2, MIN(tw + 16, r.right - 32 - (tx - 8)), bar.bottom - bar.top - 3), body);   /* the gap for the title */
            titleInk = Active ? RGB(0, 0, 0) : RGB(m84 ? 0 : 120, m84 ? 0 : 120, m84 ? 0 : 120);
            center = TRUE;
            noIcon = TRUE;
            titleX = r.left + 32;
            baseline = r.top + 18;
            break;
        }
        if (Eighties()) {
            /* the first windowing PCs: white, thick black lines, a solid title bar and the system font */
            GdiFillRect(s, r, RGB(255, 255, 255));
            GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
            GdiRoundFrame(s, InflateRectR(r, -1), 0, RGB(0, 0, 0));
            GdiRoundFrame(s, InflateRectR(r, -3), 0, RGB(0, 0, 0));
            RECT bar = { r.left + 4, r.top + 4, r.right - 4, r.top + 25 };
            GdiFillRect(s, bar, Active ? RGB(0, 0, 170) : RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(bar.left, bar.bottom - 1, bar.right - bar.left, 1), RGB(0, 0, 0));
            titleInk = Active ? RGB(255, 255, 255) : RGB(0, 0, 0);
            font = Apxw.FontMono ? Apxw.FontMono : Apxw.FontUiBold;
            center = TRUE;
            noIcon = TRUE;
            titleX = r.left + 8;
            baseline = r.top + 19;
            break;
        }
        GdiFillRect(s, r, Face());
        StyBevel(s, r, TRUE);
        RECT bar = { r.left + 4, r.top + 4, r.right - 4, r.top + 24 };
        if (ShLook == LOOK_Y2K && SH_PALETTED(SH_DEPTH)) GdiFillRect(s, bar, Active ? ShY2kTitle : RGB(128, 128, 128));   /* (no gradients in 256 colours or fewer) */
        else if (ShLook == LOOK_Y2K) {                             /* the turn of the century's longer fade */
            if (Active) HGradient(s, bar, ShY2kTitle, ShY2kTitle2);
            else HGradient(s, bar, RGB(128, 128, 128), RGB(192, 192, 192));
        }
        else if (Active) HGradient(s, bar, RGB(0, 0, 128), RGB(16, 132, 208));
        else HGradient(s, bar, RGB(128, 128, 128), Face());
        iconX = r.left + 6;
        titleX = noIcon ? r.left + 8 : r.left + 26;
        font = Apxw.FontUiBold;
        baseline = r.top + 19;
        break;
    }
    default:                                                             /* Aero */
        if (Liquid()) {
            GdiLiquidGlass(s, Apxw.Wallpaper, Apxw.WallBlur, r, max ? 0 : 12, LiquidTint(Active), 10);
            glow = TRUE;
            break;
        }
        GdiGlass(s, Apxw.WallBlur, r, max ? 0 : 8, Active ? ShColors.GlassActive : ShColors.GlassInactive, Active ? 255 : 170);
        if (Aqua()) {                                                    /* pinstripes and a gel shine over the title */
            RECT bar = { r.left + 2, r.top + 2, r.right - 2, r.top + TITLE_H - 2 }, clip2;
            if (IntersectRect(&clip2, &clip, &bar)) {
                GdiSetClip(s, &clip2);
                for (LONG y = bar.top; y < bar.bottom; y += 2) GdiFillRect(s, MakeRect(bar.left, y, bar.right - bar.left, 1), ARGB(26, 255, 255, 255));
                GdiRoundRect(s, MakeRect(bar.left + 4, bar.top + 1, bar.right - bar.left - 8, 12), 6, ARGB(Active ? 170 : 110, 255, 255, 255), ARGB(10, 255, 255, 255));
                GdiSetClip(s, &clip);
            }
        }
        glow = TRUE;
        break;
    }

    if (!noIcon) {
        LONG isz = ShStyle == STYLE_CLASSIC ? 16 : 18;
        LONG iy = ShStyle == STYLE_CLASSIC ? r.top + 6 : ShStyle == STYLE_LUNA ? r.top + 7 : r.top + 6;
        GdiDrawImageScaled(s, w->Icon ? w->Icon : Apxw.Orb, MakeRect(iconX, iy, isz, isz), 255);
    }
    RECT tclip = { r.left, r.top, Right - 4, r.top + TITLE_H };
    if (!IntersectRect(&tc, &clip, &tclip)) return;
    GdiSetClip(s, &tc);
    LONG x = titleX;
    if (center) {
        LONG tw = FontMeasure(font, ShTitle(w));
        x = MAX(titleX, (r.left + r.right) / 2 - tw / 2);
    }
    if (glow) FontDrawGlow(s, font, x, baseline, ShTitle(w), titleInk, ARGB(60, 255, 255, 255));
    else if (ShStyle == STYLE_LUNA && Luma(Tint()) < 170) {
        FontDraw(s, font, x + 1, baseline + 1, ShTitle(w), ARGB(140, 0, 0, 40));         /* XP's title shadow */
        FontDraw(s, font, x, baseline, ShTitle(w), titleInk);
    }
    else FontDraw(s, font, x, baseline, ShTitle(w), titleInk);
    GdiSetClip(s, &clip);
}

/* the white area apps paint into, and its edge */
VOID StyDrawClientBack(PSURFACE s, RECT cr)
{
    switch (ShStyle) {
    case STYLE_AERO:
        GdiRoundRect(s, cr, 2, RGB(255, 255, 255), RGB(244, 247, 251));
        GdiRoundFrame(s, InflateRectR(cr, 1), 3, ARGB(150, 40, 60, 80));
        break;
    case STYLE_CLASSIC:
        GdiFillRect(s, cr, RGB(255, 255, 255));
        break;
    case STYLE_LUNA:
        GdiFillRect(s, cr, RGB(255, 255, 255));
        break;
    default:
        GdiFillRect(s, cr, RGB(255, 255, 255));
        GdiRoundFrame(s, InflateRectR(cr, 1), 0, ShDark ? ARGB(120, 0, 0, 0) : ARGB(60, 0, 0, 0));
        break;
    }
}

/* ------------------------------------------------------------ taskbar */
BOOLEAN StyCentered(VOID) { return ShStyle == STYLE_FLUENT; }
BOOLEAN StyIconButtons(VOID) { return ShStyle == STYLE_FLUENT; }

/* the thin Aero taskbar: Vista's orb, bigger than the bar and standing out over its top edge (Milestone 25) */
BOOLEAN StyOrbOverhangs(VOID) { return ShStyle == STYLE_AERO && ShTaskbar.Small; }

LONG StyStartWidth(LONG TbH)
{
    if (ShStyle == STYLE_LUNA) return TbH < 36 ? 78 : 98;
    if (ShStyle == STYLE_CLASSIC) return 58;
    if (ShStyle == STYLE_AERO && ShTaskbar.Small) return 40;
    return TbH;
}

VOID StyDrawTaskbar(PSURFACE s, RECT tb, BOOLEAN Top)
{
    LONG edge = Top ? tb.bottom - 1 : tb.top;
    switch (ShStyle) {
    case STYLE_FLUENT:                                    /* acrylic (Milestone 27) */
        if (ShSettings.Transparency && Apxw.WallBlur) GdiAcrylic(s, Apxw.WallBlur, tb, 0, ShDark ? ARGB(200, 28, 28, 30) : ARGB(200, 238, 240, 244));
        else GdiFillRect(s, tb, ShDark ? RGB(28, 28, 30) : RGB(238, 240, 244));
        GdiFillRect(s, MakeRect(tb.left, edge, tb.right - tb.left, 1), ShDark ? ARGB(60, 255, 255, 255) : ARGB(40, 0, 0, 0));
        break;
    case STYLE_METRO:
        GdiGlass(s, Apxw.WallBlur, InflateRectR(tb, 1), 0, ShColors.Taskbar, 120);
        GdiFillRect(s, tb, (ShColors.Taskbar & 0xFFFFFF) | ((ShSettings.Transparency ? 215u : 255u) << 24));
        break;
    case STYLE_LUNA: {
        /* XP's bar: a bright rim, a short shine under it, the body darkening downwards and a dark
           line at the very bottom, so it looks like a rounded bar rather than a flat strip */
        ULONG c = ShColors.Taskbar | 0xFF000000;
        LONG w = tb.right - tb.left, h = tb.bottom - tb.top, band = MAX(h / 5, 4);
        RECT shine = Top ? MakeRect(tb.left, tb.bottom - band, w, band) : MakeRect(tb.left, tb.top, w, band);
        RECT body = Top ? MakeRect(tb.left, tb.top, w, h - band) : MakeRect(tb.left, tb.top + band, w, h - band);
        GdiGradientRect(s, shine, Top ? ShMix(c, RGB(255, 255, 255), 30) : ShMix(c, RGB(255, 255, 255), 95),
                        Top ? ShMix(c, RGB(255, 255, 255), 95) : ShMix(c, RGB(255, 255, 255), 35));
        GdiGradientRect(s, body, Top ? ShMix(c, RGB(0, 0, 0), 40) : ShMix(c, RGB(255, 255, 255), 30),
                        Top ? ShMix(c, RGB(255, 255, 255), 30) : ShMix(c, RGB(0, 0, 0), 40));
        GdiFillRect(s, MakeRect(tb.left, edge, w, 1), ShMix(c, RGB(0, 0, 0), 90));                      /* the outer edge */
        GdiFillRect(s, MakeRect(tb.left, Top ? edge - 1 : edge + 1, w, 1), ShMix(c, RGB(255, 255, 255), 170));   /* the rim */
        GdiFillRect(s, MakeRect(tb.left, Top ? tb.top : tb.bottom - 1, w, 1), ShMix(c, RGB(0, 0, 0), 110));
        Plastic(s, tb, 3);                                      /* matte plastic (Milestone 38) */
        break;
    }
    case STYLE_CLASSIC:
        GdiFillRect(s, tb, Face());
        if (Eighties()) { GdiFillRect(s, MakeRect(tb.left, edge, tb.right - tb.left, Mac84() ? 1 : 2), RGB(0, 0, 0)); break; }
        if (Mac99()) {
            GdiFillRect(s, MakeRect(tb.left, edge, tb.right - tb.left, 1), RGB(68, 68, 68));
            GdiFillRect(s, MakeRect(tb.left, Top ? edge - 1 : edge + 1, tb.right - tb.left, 1), RGB(255, 255, 255));
            break;
        }
        GdiFillRect(s, MakeRect(tb.left, edge, tb.right - tb.left, 1), Top ? RGB(0, 0, 0) : RGB(223, 223, 223));
        GdiFillRect(s, MakeRect(tb.left, Top ? edge - 1 : edge + 1, tb.right - tb.left, 1), Top ? RGB(128, 128, 128) : RGB(255, 255, 255));
        break;
    default: {
        /* Aero: the glass, a gloss over the top half, a shade at the bottom, and a bright edge
           with a dark line under it, like Windows 7's taskbar */
        if (Liquid()) {
            GdiLiquidGlass(s, Apxw.Wallpaper, Apxw.WallBlur, tb, 0, ShSettings.Transparency ? ARGB(70, 230, 236, 246) : ARGB(220, 230, 236, 246), 6);
            break;
        }
        GdiGlass(s, Apxw.WallBlur, InflateRectR(tb, 1), 0, ShColors.Taskbar, 150);
        if (Aqua()) for (LONG y = tb.top + 1; y < tb.bottom; y += 2) GdiFillRect(s, MakeRect(tb.left, y, tb.right - tb.left, 1), ARGB(18, 255, 255, 255));
        LONG h = tb.bottom - tb.top, half = h / 2;
        GdiGradientRect(s, MakeRect(tb.left, tb.top, tb.right - tb.left, half), ARGB(58, 255, 255, 255), ARGB(14, 255, 255, 255));
        GdiGradientRect(s, MakeRect(tb.left, tb.top + half, tb.right - tb.left, h - half), ARGB(0, 0, 0, 0), ARGB(46, 0, 6, 16));
        GdiFillRect(s, MakeRect(0, edge, tb.right, 1), ARGB(130, 255, 255, 255));
        GdiFillRect(s, MakeRect(0, Top ? edge - 1 : edge + 1, tb.right, 1), ARGB(70, 0, 10, 24));
        break;
    }
    }
}

/* the area around the clock and speaker (XP's lighter tray, 95's sunken well) */
VOID StyDrawTray(PSURFACE s, RECT r)
{
    if (ShStyle == STYLE_LUNA) {
        ULONG c = ShColors.Taskbar | 0xFF000000;
        /* XP's notification area: a lighter, bluer panel with its own shine, set off by an etched
           edge and a soft shadow falling on it from the buttons' side */
        LONG h = r.bottom - r.top, band = MAX(h / 5, 4);
        /* Blue's sky-blue panel; Olive Green's and Silver's in their own colour, a shade lighter */
        BOOLEAN blue = !Cow() && GetB(c & 0xFFFFFF) > GetR(c & 0xFFFFFF) + 80;
        ULONG lt = Cow() ? ShMix(ShColors.Accent & 0xFFFFFF, RGB(255, 255, 255), 60) : blue ? RGB(110, 200, 255) : ShMix(c & 0xFFFFFF, RGB(255, 255, 255), 110);
        ULONG dk = Cow() ? (ShColors.Accent & 0xFFFFFF) : blue ? RGB(40, 140, 240) : ShMix(c & 0xFFFFFF, RGB(0, 0, 0), 10);
        ULONG hi = Cow() ? ShMix(lt, RGB(255, 255, 255), 120) : blue ? RGB(200, 240, 255) : ShMix(lt, RGB(255, 255, 255), 120);
        ULONG mixA = ShLook == LOOK_JADE || ShLook == LOOK_SLATE ? 40 : 110;
        GdiGradientRect(s, MakeRect(r.left, r.top + band, r.right - r.left, h - band), ShMix(c, lt, mixA), ShMix(c, dk, mixA * 7 / 11));
        GdiGradientRect(s, MakeRect(r.left, r.top, r.right - r.left, band), ShMix(c, hi, mixA + 40), ShMix(c, lt, mixA));
        for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(r.left + 2 + i, r.top, 1, h), ARGB(50 - i * 12, 0, 20, 60));
        GdiFillRect(s, MakeRect(r.left, r.top, 1, h), ShMix(c, RGB(0, 0, 0), 110));
        GdiFillRect(s, MakeRect(r.left + 1, r.top, 1, h), ShMix(c, RGB(255, 255, 255), 130));
        GdiFillRect(s, MakeRect(r.left, r.top + 1, r.right - r.left, 1), ARGB(110, 255, 255, 255));
        Plastic(s, r, 3);
    } else if (ShStyle == STYLE_CLASSIC) {
        /* Windows 95's tray: a well one pixel deep */
        RECT w = InflateRectR(r, -3);
        GdiFillRect(s, MakeRect(w.left, w.top, w.right - w.left, 1), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(w.left, w.top, 1, w.bottom - w.top), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(w.left, w.bottom - 1, w.right - w.left, 1), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(w.right - 1, w.top, 1, w.bottom - w.top), RGB(255, 255, 255));
    }
}

ULONG StyTrayText(VOID)
{
    if (ShStyle == STYLE_CLASSIC) return RGB(0, 0, 0);
    if (ShStyle == STYLE_FLUENT && !ShDark) return RGB(20, 20, 20);
    if (ShStyle == STYLE_LUNA && Luma(ShColors.Taskbar & 0xFFFFFF) > 150) return RGB(20, 20, 40);
    return RGB(255, 255, 255);
}

BOOLEAN StyTrayGlow(VOID) { return ShStyle == STYLE_AERO; }

/* a taskbar button (Milestone 25): Count windows of one program (0: pinned, not running), with
   its title or (Title NULL) the icon alone */
VOID StyDrawTaskItem(PSURFACE s, RECT b, PAPXIMAGE Icon, PCSTR Title, BOOLEAN Active, BOOLEAN Hot, int Count, BOOLEAN Minimized, BOOLEAN Small)
{
    if (!Icon) Icon = Apxw.Orb;
    if (Count == 0 && !Hot) {                       /* pinned and not running: the icon on the bare taskbar */
        LONG isz = Small ? 16 : (ShStyle == STYLE_CLASSIC ? 16 : 22);
        LONG cx = Title ? b.left + 8 + isz / 2 : (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2 - (ShStyle == STYLE_FLUENT ? 1 : 0);
        GdiDrawImageScaled(s, Icon, MakeRect(cx - isz / 2, cy - isz / 2, isz, isz), 255);
        return;
    }
    if (Count > 1 && ShStyle != STYLE_FLUENT && ShStyle != STYLE_CLASSIC) {   /* Windows 7: a stack of buttons */
        RECT e = MakeRect(b.right - 4, b.top + 2, 3, b.bottom - b.top - 4);
        GdiRoundRect(s, e, 1, ARGB(70, 255, 255, 255), ARGB(30, 255, 255, 255));
        b.right -= 3;
    }
    RECT clip = s->Clip, tc;
    LONG isz = Small ? 16 : (ShStyle == STYLE_CLASSIC ? 16 : 22);
    ULONG ink = StyTrayText();
    switch (ShStyle) {
    case STYLE_FLUENT: {
        if (Active || Hot) GdiRoundRect(s, b, 4, ShDark ? ARGB(Active ? 40 : 25, 255, 255, 255) : ARGB(Active ? 200 : 120, 255, 255, 255),
                                         ShDark ? ARGB(Active ? 30 : 18, 255, 255, 255) : ARGB(Active ? 170 : 100, 255, 255, 255));
        LONG cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2 - 1;
        GdiDrawImageScaled(s, Icon, MakeRect(cx - isz / 2, cy - isz / 2, isz, isz), 255);
        if (!Count) return;
        LONG pw = Active ? 16 : Count > 1 ? 10 : 6;                               /* the little pill under open apps */
        GdiRoundRect(s, MakeRect(cx - pw / 2, b.bottom - 3, pw, 3), 1, Active ? ShColors.Accent : RGB(140, 140, 140),
                     Active ? ShColors.Accent : RGB(140, 140, 140));
        return;
    }
    case STYLE_METRO:
        if (Active) GdiFillRect(s, b, ARGB(70, 255, 255, 255));
        else if (Hot) GdiFillRect(s, b, ARGB(40, 255, 255, 255));
        GdiFillRect(s, MakeRect(b.left, b.bottom - 3, b.right - b.left, 3), Active ? (ShColors.Accent | 0xFF000000) : ARGB(Hot ? 160 : 90, 255, 255, 255));
        break;
    case STYLE_LUNA: {
        /* XP's task buttons: raised and shiny, or pressed in (darker, shaded at the top) */
        ULONG c = ShColors.Taskbar | 0xFF000000;
        LONG bw = b.right - b.left, bh = b.bottom - b.top;
        ULONG top = Active ? ShMix(c, RGB(0, 0, 0), 75) : ShMix(c, RGB(255, 255, 255), Hot ? 120 : 90);
        ULONG bot = Active ? ShMix(c, RGB(0, 0, 0), 30) : ShMix(c, RGB(255, 255, 255), Hot ? 55 : 30);
        GdiRoundRect(s, b, 3, top, bot);
        if (Active) {
            GdiFillRect(s, MakeRect(b.left + 2, b.top + 1, bw - 4, 2), ARGB(70, 0, 0, 30));          /* pressed in */
            GdiFillRect(s, MakeRect(b.left + 1, b.top + 2, 1, bh - 4), ARGB(50, 0, 0, 30));
        } else {
            GdiGradientRect(s, MakeRect(b.left + 2, b.top + 1, bw - 4, bh / 2 - 1), ARGB(Hot ? 90 : 70, 255, 255, 255), ARGB(5, 255, 255, 255));
            GdiFillRect(s, MakeRect(b.left + 3, b.top + 1, bw - 6, 1), ARGB(150, 255, 255, 255));   /* the shine along the top */
        }
        GdiRoundFrame(s, b, 3, ShMix(c, RGB(0, 0, 0), Active ? 120 : 95));
        break;
    }
    case STYLE_CLASSIC:
        GdiFillRect(s, b, Face());
        if (Active) Dither(s, InflateRectR(b, -2));           /* Windows 95: the pressed task is checkered */
        StyBevel(s, b, !Active);
        break;
    default: {
        ULONG a0 = Active ? 90 : Hot ? 80 : 45, a1 = Active ? 40 : Hot ? 35 : 12;
        GdiRoundRect(s, b, 3, ARGB(a0, 255, 255, 255), ARGB(a1, 200, 230, 255));
        /* Windows 7's colour hot-track: a glow in the accent colour rising from the bottom */
        if (Active || Hot) {
            RECT gc;
            if (IntersectRect(&gc, &clip, &b)) {
                GdiSetClip(s, &gc);
                ULONG acc = ShColors.Accent & 0xFFFFFF;
                GdiSoftGlow(s, (b.left + b.right) / 2, b.bottom + 4, (b.right - b.left) / 2, (acc | ((Active ? 150u : 90u) << 24)));
                GdiSoftGlow(s, (b.left + b.right) / 2, b.bottom + 2, (b.right - b.left) / 4, ARGB(Active ? 90 : 50, 255, 255, 255));
                GdiSetClip(s, &clip);
            }
        }
        GdiGradientRect(s, MakeRect(b.left + 2, b.top + 2, b.right - b.left - 4, (b.bottom - b.top) / 2 - 2), ARGB(Active || Hot ? 60 : 30, 255, 255, 255),
                        ARGB(4, 255, 255, 255));                     /* the gloss */
        GdiRoundFrame(s, b, 3, ARGB(140, 10, 20, 30));
        GdiRoundFrame(s, MakeRect(b.left + 1, b.top + 1, b.right - b.left - 2, b.bottom - b.top - 2), 2, ARGB(Active || Hot ? 160 : 90, 255, 255, 255));
        break;
    }
    }
    LONG off = ShStyle == STYLE_CLASSIC && Active ? 1 : 0;
    if (!Title) {
        GdiDrawImageScaled(s, Icon, MakeRect((b.left + b.right - isz) / 2 + off, b.top + (b.bottom - b.top - isz) / 2 + off, isz, isz),
                           Minimized ? 170 : 255);
        return;
    }
    GdiDrawImageScaled(s, Icon, MakeRect(b.left + 8 + off, b.top + (b.bottom - b.top - isz) / 2 + off, isz, isz),
                       Minimized ? 170 : 255);
    RECT label = { b.left + 12 + isz, b.top, b.right - 4, b.bottom };
    if (IntersectRect(&tc, &clip, &label)) {
        GdiSetClip(s, &tc);
        PAPXFONT f = ShStyle == STYLE_CLASSIC && Active ? Apxw.FontUiBold : Apxw.FontUi;
        LONG y = b.top + (b.bottom - b.top) / 2 + 5 + off;
        if (ShStyle == STYLE_AERO) FontDrawGlow(s, f, label.left + 2 + off, y, Title, ink, ARGB(40, 0, 0, 0));
        else FontDraw(s, f, label.left + 2 + off, y, Title, ink);
        GdiSetClip(s, &clip);
    }
}

VOID StyDrawTaskButton(PSURFACE s, RECT b, PSHWINDOW w, BOOLEAN Active, BOOLEAN Hot, BOOLEAN Small)
{
    StyDrawTaskItem(s, b, w->Icon, StyIconButtons() ? NULL : ShTitle(w), Active, Hot, 1, w->Minimized, Small);
}

/* the ApexOS logo in each family's style (tools/mklogo.py): Fluent like Windows 11's, Metro like
   10's, Kid's Toy like XP's, Classic like 95's; Aero keeps the glass orb (Apxw.Orb), like 7's */
enum { LG_FLUENT, LG_FLUENTH, LG_FLUENTB, LG_FLUENTBH, LG_METRO, LG_METROH, LG_LUNA, LG_CLASSIC, LG_COUNT };
static PAPXIMAGE Logos[LG_COUNT];
static BOOLEAN LogosLoaded;

static PAPXIMAGE Logo(int Which)
{
    if (!LogosLoaded) {
        static const PCWSTR files[LG_COUNT] = { L"FLUENT", L"FLUENTH", L"FLUENTB", L"FLUENTBH", L"METRO", L"METROH", L"LUNA", L"CLASSIC" };
        LogosLoaded = TRUE;
        for (int i = 0; i < LG_COUNT; i++) {
            WCHAR p[96];
            _snwprintf(p, ARRAYSIZE(p), L"\\SystemRoot\\SYSTEM32\\LOGOS\\%s.AIM", files[i]);
            PVOID d;
            ULONG n;
            if (NT_SUCCESS(IoReadWholeFile(p, &d, &n)) && !(Logos[i] = ImgFromBuffer(d, n))) ExFreePool(d);
        }
    }
    return Logos[Which] ? Logos[Which] : Apxw.Orb;          /* an older installation: the orb */
}

/* the logo the current theme family uses, at about Size pixels (window icons, banners) */
PAPXIMAGE StyLogo(BOOLEAN Hot)
{
    switch (ShStyle) {
    case STYLE_FLUENT: return Logo(ShDark ? (Hot ? LG_FLUENTH : LG_FLUENT) : (Hot ? LG_FLUENTBH : LG_FLUENTB));   /* Fluent Light: black */
    case STYLE_METRO: return Logo(Hot ? LG_METROH : LG_METRO);
    case STYLE_LUNA: return Logo(LG_LUNA);
    case STYLE_CLASSIC: return Logo(LG_CLASSIC);
    default: return Hot ? Apxw.OrbHot : Apxw.Orb;
    }
}

VOID StyDrawStart(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Open)
{
    LONG h = r.bottom - r.top;
    switch (ShStyle) {
    case STYLE_LUNA: {
        /* XP's green start button: rounded on the right, a glassy shine over the top, darker at the
           bottom, a dark green edge, and a shadow it throws on the taskbar */
        ULONG top = Open ? RGB(38, 116, 38) : Hot ? RGB(98, 196, 82) : RGB(76, 172, 64);
        ULONG bot = Open ? RGB(28, 92, 26) : Hot ? RGB(46, 140, 40) : RGB(36, 118, 32);
        if (ShLook == LOOK_PLEX || ShLook == LOOK_JADE) {  /* Plex: a blue key; Jade: a smoky grey one (Slate keeps the green) */
            ULONG base = ShLook == LOOK_PLEX ? RGB(52, 112, 214) : RGB(96, 100, 106);
            top = ShMix(base, RGB(255, 255, 255), Open ? 0 : Hot ? 90 : 50);
            bot = ShMix(base, RGB(0, 0, 0), Open ? 120 : 70);
        }
        RECT b = MakeRect(r.left - 12, r.top, r.right - r.left + 12, h);
        RECT clip = s->Clip, gc, band = MakeRect(r.left, r.top, r.right - r.left + 10, h);
        if (IntersectRect(&gc, &clip, &band)) {
            GdiSetClip(s, &gc);
            for (LONG i = 6; i >= 1; i--)
                GdiRoundRect(s, MakeRect(b.left, b.top, b.right - b.left + i, h), h / 2, ARGB(14, 0, 10, 40), ARGB(22, 0, 10, 40));
            GdiRoundRect(s, b, h / 2, top, bot);
            if (!Open) GdiRoundRect(s, MakeRect(b.left, b.top + 1, b.right - b.left - 2, h * 9 / 20), h / 3, ARGB(Hot ? 90 : 70, 255, 255, 255),
                                     ARGB(10, 255, 255, 255));
            else GdiFillRect(s, MakeRect(r.left, r.top + 1, r.right - r.left - h / 2, 2), ARGB(70, 0, 30, 0));
            Plastic(s, b, 4);                                    /* matte plastic (Milestone 38) */
            GdiRoundFrame(s, b, h / 2, ShLook == LOOK_PLEX || ShLook == LOOK_JADE ? ShMix(bot, RGB(0, 0, 0), 100) : Open ? RGB(16, 70, 16) : RGB(26, 92, 26));
            GdiSetClip(s, &clip);
        }
        LONG isz = h - 12;
        GdiDrawImageScaled(s, Logo(LG_LUNA), MakeRect(r.left + 7, r.top + 6, isz, isz), 255);
        FontDraw(s, Apxw.FontUiBold, r.left + 14 + isz + 1, r.top + h / 2 + 6, "start", ARGB(170, 0, 40, 0));
        FontDraw(s, Apxw.FontUiBold, r.left + 14 + isz + 2, r.top + h / 2 + 7, "start", ARGB(60, 0, 40, 0));
        FontDraw(s, Apxw.FontUiBold, r.left + 14 + isz, r.top + h / 2 + 5, "start", RGB(255, 255, 255));
        return;
    }
    case STYLE_CLASSIC: {
        RECT b = MakeRect(r.left + 2, r.top + 4, r.right - r.left - 2, h - 7);
        GdiFillRect(s, b, Face());
        StyBevel(s, b, !Open);
        LONG off = Open ? 1 : 0;
        if (Open) Dither(s, MakeRect(b.left + 2, b.top + 2, b.right - b.left - 4, b.bottom - b.top - 4));
        GdiDrawImage(s, Logo(LG_CLASSIC), b.left + 4 + off, b.top + (b.bottom - b.top - 16) / 2 + off, 255);   /* pixel art: no scaling */
        FontDraw(s, Apxw.FontUiBold, b.left + 23 + off, b.top + (b.bottom - b.top) / 2 + 5 + off, "Start", RGB(0, 0, 0));
        if (Open)                                             /* Windows 95's dotted focus rectangle */
            for (LONG x = b.left + 3; x < b.right - 3; x += 2) {
                GdiFillRect(s, MakeRect(x + off, b.top + 3 + off, 1, 1), RGB(0, 0, 0));
                GdiFillRect(s, MakeRect(x + off, b.bottom - 4 + off, 1, 1), RGB(0, 0, 0));
            }
        return;
    }
    case STYLE_FLUENT: {
        RECT b = InflateRectR(r, -3);
        if (Hot || Open) GdiRoundRect(s, b, 4, ShDark ? ARGB(30, 255, 255, 255) : ARGB(150, 255, 255, 255),
                                      ShDark ? ARGB(20, 255, 255, 255) : ARGB(120, 255, 255, 255));
        LONG isz = MIN(h - 12, 26);
        if (Open) isz -= 2;                                   /* pressed */
        GdiDrawImageScaled(s, StyLogo(Hot || Open), MakeRect((r.left + r.right - isz) / 2, (r.top + r.bottom - isz) / 2, isz, isz), 255);
        return;
    }
    case STYLE_METRO: {
        /* Windows 10's: a white logo on the bar, the button lit up in the accent when pointed at */
        if (Hot || Open) GdiFillRect(s, r, Open ? (ShColors.Accent | 0xFF000000) : ARGB(50, 255, 255, 255));
        LONG isz = MIN(h - 14, 22);
        GdiDrawImageScaled(s, Logo(Hot && !Open ? LG_METROH : LG_METRO), MakeRect((r.left + r.right - isz) / 2, (r.top + r.bottom - isz) / 2, isz, isz), 255);
        return;
    }
    default: {
        /* Aero: a halo behind the orb that brightens when you point at it; open, it glows warmer */
        LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        ULONG acc = ShColors.Accent & 0xFFFFFF;
        RECT clip = s->Clip, band = MakeRect(r.left - 12, r.top, r.right - r.left + 24, r.bottom - r.top), gc;   /* stay on the taskbar */
        if (IntersectRect(&gc, &clip, &band)) {
            GdiSetClip(s, &gc);
            GdiSoftGlow(s, cx, cy, (r.right - r.left) * 3 / 4, (acc | ((Open ? 130u : Hot ? 110u : 55u) << 24)));
            if (Hot || Open) GdiSoftGlow(s, cx, cy + 2, (r.right - r.left) / 2, ARGB(Open ? 120 : 90, 190, 240, 255));
            GdiSetClip(s, &clip);
        }
        RECT o = Open ? InflateRectR(r, -1) : r;              /* pressed in a little while the menu is open */
        GdiDrawImageScaled(s, Hot || Open ? Apxw.OrbHot : Apxw.Orb, o, 255);
        return;
    }
    }
}

/* ------------------------------------------------------------ start menu */
BOOLEAN StyMenuCentered(VOID) { return ShStyle == STYLE_FLUENT; }

/* the menu's background: Left is the white list of programs; the right column and the
   strip along the bottom (search box, Shut down) are whatever is left */
VOID StyDrawStartMenu(PSURFACE s, RECT m, RECT Left)
{
    LONG divx = Left.right + 4;
    switch (ShStyle) {
    case STYLE_FLUENT:
        for (LONG i = 10; i >= 1; i--)
            GdiRoundRect(s, (RECT){ m.left - i, m.top - i + 4, m.right + i, m.bottom + i + 4 }, 8 + i, ARGB(6, 0, 0, 0), ARGB(8, 0, 0, 0));
        if (ShSettings.Transparency && Apxw.WallBlur) GdiAcrylic(s, Apxw.WallBlur, m, 8, ShDark ? ARGB(205, 36, 36, 38) : ARGB(205, 242, 243, 246));
        else GdiRoundRect(s, m, 8, ShDark ? RGB(36, 36, 38) : RGB(242, 243, 246), ShDark ? RGB(32, 32, 34) : RGB(238, 239, 243));
        GdiRoundFrame(s, m, 8, ShDark ? RGB(70, 70, 70) : RGB(200, 200, 200));
        GdiFillRect(s, MakeRect(divx, Left.top + 6, 1, Left.bottom - Left.top - 12), ShDark ? ARGB(40, 255, 255, 255) : ARGB(30, 0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 1, Left.bottom, m.right - m.left - 2, m.bottom - Left.bottom - 1), ShDark ? ARGB(60, 0, 0, 0) : ARGB(10, 0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 1, Left.bottom, m.right - m.left - 2, 1), ShDark ? ARGB(40, 255, 255, 255) : ARGB(30, 0, 0, 0));
        break;
    case STYLE_METRO:
        if (ShLook == LOOK_METRO10) {                    /* Windows 10's: near-black, whatever the theme */
            if (ShSettings.Transparency && Apxw.WallBlur) GdiAcrylic(s, Apxw.WallBlur, m, 0, ARGB(225, 31, 31, 31));
            else GdiFillRect(s, m, RGB(31, 31, 31));
            GdiFillRect(s, Left, ARGB(40, 0, 0, 0));
            break;
        }
        GdiFillRect(s, m, ShColors.TitleBar | 0xFF000000);
        GdiFillRect(s, Left, ARGB(50, 0, 0, 0));
        break;
    case STYLE_LUNA: {
        /* XP's menu, with its depth: a shadow, the blue header shining at the top, an etched white
           list, the light blue column with a soft edge, and the bottom bar lit along its top */
        /* the header and the bottom bar are in the theme's colour (Slate's and Jade's in their dark
           stone, under light title bars), moulded plastic like the title bars */
        ULONG t = ShLook == LOOK_SLATE ? RGB(66, 80, 100) : ShLook == LOOK_JADE ? RGB(30, 32, 34) : Tint();
        LONG mw = m.right - m.left;
        SoftShadow(s, m, 6, 5, 3);
        GdiRoundRect(s, m, 6, ShMix(t, RGB(255, 255, 255), 70), ShMix(t, RGB(0, 0, 0), 20));
        RECT head = { m.left, m.top, m.right, Left.top - 8 }, mc = s->Clip, hc;
        if (IntersectRect(&hc, &mc, &head)) {
            GdiSetClip(s, &hc);
            PlasticBand(s, MakeRect(m.left + 1, m.top + 6, mw - 2, head.bottom - head.top - 6), t);
            GdiRoundRect(s, MakeRect(m.left + 1, m.top + 1, mw - 2, 12), 5, ShMix(t, RGB(255, 255, 255), 80), ShMix(t, RGB(255, 255, 255), 50));
            GdiFillRect(s, MakeRect(m.left + 6, m.top + 1, mw - 12, 1), ARGB(150, 255, 255, 255));
            Plastic(s, head, 4);
            GdiSetClip(s, &mc);
        }
        RECT body = { m.left + 2, Left.top - 8, m.right - 2, Left.bottom + 2 };
        GdiFillRect(s, body, RGB(255, 255, 255));
        /* the right column: XP's pale blue for Blue, pale olive for Olive Green, pale silver for Silver */
        ULONG tt = Tint();
        BOOLEAN blue = !Cow() && GetB(tt) > GetR(tt) + 80;
        if (ShLook == LOOK_PLEX) blue = TRUE;                             /* Cow Plex: XP's pale blue too */
        ULONG col = blue ? RGB(211, 229, 250) : ShMix(Cow() ? (ShColors.Accent & 0xFFFFFF) : tt, RGB(255, 255, 255), Cow() ? 225 : 190);
        ULONG edge = blue ? RGB(149, 189, 236) : ShMix(col, RGB(0, 0, 0), 50);
        GdiFillRect(s, MakeRect(divx, body.top, body.right - divx, body.bottom - body.top), col);
        for (LONG i = 0; i < 6; i++) GdiFillRect(s, MakeRect(divx + 1 + i, body.top, 1, body.bottom - body.top), (ShMix(edge, RGB(0, 0, 0), 80) & 0xFFFFFF) | ((ULONG)(28 - i * 4) << 24));
        GdiFillRect(s, MakeRect(divx, body.top, 1, body.bottom - body.top), edge);
        GdiFillRect(s, MakeRect(body.left, body.top, body.right - body.left, 2), Cow() ? (ShColors.Accent | 0xFF000000) : RGB(240, 160, 60));       /* XP's orange line */
        GdiFillRect(s, MakeRect(body.left, body.top + 2, body.right - body.left, 1), Cow() ? ShMix(ShColors.Accent & 0xFFFFFF, RGB(255, 255, 255), 140) : RGB(250, 205, 140));
        GdiFillRect(s, MakeRect(body.left, body.top, 1, body.bottom - body.top), ShMix(t, RGB(0, 0, 0), 60));
        GdiFillRect(s, MakeRect(body.right - 1, body.top, 1, body.bottom - body.top), ShMix(t, RGB(0, 0, 0), 60));
        RECT foot = MakeRect(m.left + 2, Left.bottom + 2, mw - 4, m.bottom - Left.bottom - 4);
        PlasticBand(s, foot, t);
        GdiFillRect(s, MakeRect(foot.left, foot.top, foot.right - foot.left, 1), ShMix(t, RGB(255, 255, 255), 140));
        Plastic(s, foot, 4);
        GdiRoundFrame(s, m, 6, ShMix(t, RGB(0, 0, 0), 110));
        break;
    }
    case STYLE_CLASSIC:
        GdiFillRect(s, m, Face());
        StyBevel(s, m, TRUE);
        if (Mac84()) GdiFillRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), RGB(0, 0, 0));
        else if (Mac99()) GdiGradientRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), RGB(153, 153, 221), RGB(51, 51, 153));
        else if (Eighties()) GdiFillRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), RGB(0, 0, 170));
        else if (ShLook == LOOK_Y2K && SH_PALETTED(SH_DEPTH)) GdiFillRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), ShY2kTitle);
        else if (ShLook == LOOK_Y2K) GdiGradientRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), ShY2kTitle2, ShY2kTitle);
        else GdiGradientRect(s, MakeRect(m.left + 3, m.top + 3, 22, m.bottom - m.top - 6), RGB(16, 132, 208), RGB(0, 0, 128));
        GdiDrawImage(s, Logo(LG_CLASSIC), m.left + 6, m.bottom - 22, 255);
        GdiFillRect(s, MakeRect(divx, Left.top, 1, Left.bottom - Left.top), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(divx + 1, Left.top, 1, Left.bottom - Left.top), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(m.left + 28, Left.bottom + 1, m.right - m.left - 34, 1), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(m.left + 28, Left.bottom + 2, m.right - m.left - 34, 1), RGB(255, 255, 255));
        break;
    default:
        PlusGlass(s, m, 7, ShColors.MenuGlass, 200);
        if (Aqua()) for (LONG y = m.top + 2; y < Left.top - 2; y += 2) GdiFillRect(s, MakeRect(m.left + 2, y, m.right - m.left - 4, 1), ARGB(22, 255, 255, 255));
        GdiRoundRect(s, Left, 3, RGB(255, 255, 255), RGB(243, 247, 251));
        GdiRoundFrame(s, InflateRectR(Left, 1), 4, ARGB(140, 20, 40, 60));
        break;
    }
}

ULONG StyMenuText(BOOLEAN Hot, BOOLEAN Sub)
{
    if (ShStyle == STYLE_FLUENT && ShDark) return Sub ? RGB(170, 170, 170) : RGB(255, 255, 255);
    if (ShStyle == STYLE_METRO) return Sub ? ARGB(255, 210, 225, 235) : RGB(255, 255, 255);
    if ((ShStyle == STYLE_LUNA || ShStyle == STYLE_CLASSIC) && Hot) return Sub ? RGB(220, 230, 255) : RGB(255, 255, 255);
    return Sub ? RGB(100, 110, 122) : RGB(16, 24, 34);
}

ULONG StyMenuHeading(VOID)
{
    if (ShStyle == STYLE_LUNA) return Luma(Tint()) > 170 && ShLook != LOOK_SLATE && ShLook != LOOK_JADE ? RGB(24, 28, 44) : RGB(255, 255, 255);
    if ((ShStyle == STYLE_FLUENT && ShDark) || ShStyle == STYLE_METRO) return RGB(255, 255, 255);
    if (ShStyle == STYLE_CLASSIC) return RGB(0, 0, 0);
    return ShColors.Heading;
}

VOID StyDrawMenuHot(PSURFACE s, RECT r)
{
    switch (ShStyle) {
    case STYLE_FLUENT: GdiRoundRect(s, r, 4, ShDark ? ARGB(30, 255, 255, 255) : ARGB(18, 0, 0, 0), ShDark ? ARGB(30, 255, 255, 255) : ARGB(18, 0, 0, 0)); break;
    case STYLE_METRO: GdiFillRect(s, r, ARGB(45, 255, 255, 255)); break;
    case STYLE_LUNA: GdiFillRect(s, r, LunaHot()); break;
    case STYLE_CLASSIC: GdiFillRect(s, r, ClassicHot()); break;
    default: ShDrawSelection(s, r, FALSE, TRUE); break;
    }
}

/* ------------------------------------------------------------ popup menus */
VOID StyDrawPopup(PSURFACE s, RECT R)
{
    switch (ShStyle) {
    case STYLE_FLUENT:
        for (LONG i = 6; i >= 1; i--)
            GdiRoundRect(s, (RECT){ R.left - i + 1, R.top - i + 3, R.right + i + 1, R.bottom + i + 3 }, 6 + i, ARGB(8, 0, 0, 0), ARGB(10, 0, 0, 0));
        GdiRoundRect(s, R, 6, ShDark ? RGB(44, 44, 46) : RGB(249, 249, 249), ShDark ? RGB(40, 40, 42) : RGB(246, 246, 246));
        GdiRoundFrame(s, R, 6, ShDark ? RGB(70, 70, 72) : RGB(210, 210, 210));
        break;
    case STYLE_METRO:
        for (LONG i = 3; i >= 1; i--) GdiFillRect(s, (RECT){ R.left - i + 2, R.top - i + 2, R.right + i + 2, R.bottom + i + 2 }, ARGB(14, 0, 0, 0));
        GdiFillRect(s, R, ShDark ? RGB(43, 43, 43) : RGB(255, 255, 255));
        GdiRoundFrame(s, R, 0, ShDark ? RGB(80, 80, 80) : RGB(204, 204, 204));
        break;
    case STYLE_LUNA:
        GdiFillRect(s, (RECT){ R.left + 3, R.top + 3, R.right + 3, R.bottom + 3 }, ARGB(50, 0, 0, 0));
        GdiFillRect(s, R, RGB(255, 255, 255));
        GdiRoundFrame(s, R, 0, RGB(172, 168, 153));
        break;
    case STYLE_CLASSIC:
        GdiFillRect(s, R, Face());
        StyBevel(s, R, TRUE);
        break;
    default:
        for (LONG i = 5; i >= 1; i--)
            GdiRoundRect(s, (RECT){ R.left - i + 2, R.top - i + 3, R.right + i + 2, R.bottom + i + 3 }, i + 2, ARGB(9, 0, 0, 0), ARGB(12, 0, 0, 0));
        GdiGradientRect(s, R, RGB(250, 251, 252), RGB(240, 242, 245));
        GdiFillRect(s, MakeRect(R.left + 28, R.top + 2, 1, R.bottom - R.top - 4), RGB(226, 227, 227));
        GdiRoundFrame(s, R, 2, RGB(151, 151, 151));
        break;
    }
}

VOID StyDrawPopupHot(PSURFACE s, RECT r)
{
    switch (ShStyle) {
    case STYLE_FLUENT: GdiRoundRect(s, InflateRectR(r, -1), 4, ShDark ? RGB(62, 62, 64) : RGB(232, 232, 232), ShDark ? RGB(62, 62, 64) : RGB(232, 232, 232)); break;
    case STYLE_METRO: GdiFillRect(s, r, ShDark ? RGB(70, 70, 70) : RGB(229, 241, 251)); break;
    case STYLE_LUNA: GdiFillRect(s, r, LunaHot()); break;
    case STYLE_CLASSIC: GdiFillRect(s, r, ClassicHot()); break;
    default: ShDrawSelection(s, r, FALSE, TRUE); break;
    }
}

ULONG StyPopupText(BOOLEAN Disabled, BOOLEAN Hot)
{
    BOOLEAN dark = (ShStyle == STYLE_FLUENT || ShStyle == STYLE_METRO) && ShDark;
    if (Disabled) return dark ? RGB(110, 110, 110) : RGB(160, 160, 160);
    if (Hot && (ShStyle == STYLE_LUNA || ShStyle == STYLE_CLASSIC)) return RGB(255, 255, 255);
    return dark ? RGB(240, 240, 240) : RGB(20, 20, 20);
}

ULONG StyPopupSeparator(VOID)
{
    if (ShStyle == STYLE_CLASSIC) return RGB(128, 128, 128);
    return ((ShStyle == STYLE_FLUENT || ShStyle == STYLE_METRO) && ShDark) ? RGB(80, 80, 80) : RGB(215, 215, 215);
}

BOOLEAN StyPopupGutter(VOID) { return ShStyle == STYLE_AERO; }

/* ------------------------------------------------------------ push buttons and check boxes (used by every app) */
BOOLEAN StyDrawButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Pressed)
{
    LONG tw = FontMeasure(Apxw.FontUi, Text);
    LONG tx = r.left + (r.right - r.left - tw) / 2, ty = r.top + (r.bottom - r.top) / 2 + 5;
    switch (ShStyle) {
    case STYLE_FLUENT:
        GdiRoundRect(s, r, 4, Pressed ? RGB(240, 240, 240) : Hot ? RGB(246, 246, 246) : RGB(253, 253, 253),
                     Pressed ? RGB(240, 240, 240) : Hot ? RGB(243, 243, 243) : RGB(250, 250, 250));
        GdiRoundFrame(s, r, 4, RGB(208, 208, 208));
        GdiFillRect(s, MakeRect(r.left + 3, r.bottom - 1, r.right - r.left - 6, 1), RGB(184, 184, 184));
        FontDraw(s, Apxw.FontUi, tx, ty, Text, Pressed ? RGB(90, 90, 90) : RGB(20, 20, 20));
        return TRUE;
    case STYLE_METRO:
        GdiFillRect(s, r, Pressed ? RGB(204, 228, 247) : Hot ? RGB(229, 241, 251) : RGB(225, 225, 225));
        GdiRoundFrame(s, r, 0, Hot || Pressed ? RGB(0, 120, 215) : RGB(173, 173, 173));
        FontDraw(s, Apxw.FontUi, tx, ty, Text, RGB(0, 0, 0));
        return TRUE;
    case STYLE_LUNA:
        GdiRoundRect(s, r, 3, Pressed ? RGB(226, 225, 218) : RGB(255, 255, 255), Pressed ? RGB(240, 240, 234) : RGB(236, 235, 230));
        GdiRoundFrame(s, r, 3, RGB(0, 60, 116));
        if (Hot && !Pressed) GdiRoundFrame(s, InflateRectR(r, -1), 2, RGB(248, 179, 48));
        FontDraw(s, Apxw.FontUi, tx, ty, Text, RGB(0, 0, 0));
        return TRUE;
    case STYLE_CLASSIC:
        GdiFillRect(s, r, Face());
        StyBevel(s, r, !Pressed);
        FontDraw(s, Apxw.FontUi, tx + (Pressed ? 1 : 0), ty + (Pressed ? 1 : 0), Text, RGB(0, 0, 0));
        return TRUE;
    default:
        return FALSE;                               /* Aero: the glossy button in shell.c */
    }
}

BOOLEAN StyDrawCheckbox(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN Hot)
{
    if (ShStyle != STYLE_CLASSIC && ShStyle != STYLE_METRO) return FALSE;
    RECT r = MakeRect(x, y, 14, 14);
    GdiFillRect(s, r, RGB(255, 255, 255));
    if (ShStyle == STYLE_CLASSIC) StyBevel(s, r, FALSE);
    else GdiRoundFrame(s, r, 0, Hot ? RGB(0, 120, 215) : RGB(51, 51, 51));
    if (Checked)
        for (int d = 0; d < 2; d++) {
            GdiLine(s, x + 3, y + 7 + d, x + 6, y + 10 + d, RGB(0, 0, 0));
            GdiLine(s, x + 6, y + 10 + d, x + 11, y + 3 + d, RGB(0, 0, 0));
        }
    return TRUE;
}

/* ------------------------------------------------------------ dark mode for apps (Milestone 27)
   Windows 10 and 11's "Choose your app mode: Dark". ApexOS's own windows were drawn light, so a
   window that hasn't been drawn dark itself (NoDarkFilter) is turned dark after it's painted: the
   greys flip (white paper becomes dark grey, black text light grey) and anything with colour -
   icons, pictures, the accent - keeps it, a little darker if it was very light. */
BOOLEAN ShDarkApps;

VOID ShSetDarkApps(BOOLEAN On)
{
    ShDarkApps = On;
    ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
    DbgPrint("Shell: dark mode for apps %s\n", On ? "on" : "off");
}

static UCHAR DarkLut[256];
static BOOLEAN DarkLutReady;

VOID StyDarkFilter(PSURFACE s, RECT r)
{
    RECT c = r;
    if (!IntersectRect(&c, &c, &s->Clip)) return;
    if (!DarkLutReady) {
        for (int v = 0; v < 256; v++) DarkLut[v] = (UCHAR)(232 - (v * (232 - 30)) / 255);   /* 0 -> 232, 255 -> 30 */
        DarkLutReady = TRUE;
    }
    for (LONG y = c.top; y < c.bottom; y++) {
        PULONG row = s->Bits + y * s->Stride;
        for (LONG x = c.left; x < c.right; x++) {
            ULONG p = row[x];
            LONG R = (p >> 16) & 255, G = (p >> 8) & 255, B = p & 255;
            LONG mx = MAX(R, MAX(G, B)), mn = MIN(R, MIN(G, B));
            if (mx - mn <= 24) {                                   /* a grey: flip it, keeping the slight tint */
                LONG l = (R * 77 + G * 150 + B * 29) >> 8, nl = DarkLut[l];
                R = CLAMP(nl + (R - l), 0, 255); G = CLAMP(nl + (G - l), 0, 255); B = CLAMP(nl + (B - l), 0, 255);
            } else if ((R * 77 + G * 150 + B * 29) >> 8 < 115) {
                /* a dark colour (headings, labels, links): made light the same way, keeping its hue -
                   left alone it stayed dark on the dark background, and only the soft grey edges of
                   its letters turned light, so the words looked hollow */
                LONG l = (R * 77 + G * 150 + B * 29) >> 8, nl = DarkLut[l];
                LONG k = (nl - l) * 256 / MAX(255 - l, 1);
                R += (255 - R) * k / 256; G += (255 - G) * k / 256; B += (255 - B) * k / 256;
            } else if (mn > 200) {                                 /* pale colour (a selection): deepen it */
                R = R * 45 / 100; G = G * 45 / 100; B = B * 55 / 100;
            }
            row[x] = (p & 0xFF000000) | ((ULONG)R << 16) | ((ULONG)G << 8) | (ULONG)B;
        }
    }
}
