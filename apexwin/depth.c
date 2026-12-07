/*
 * depth.c - Apex99's colour depths: 2 Colors (Mono), 16 Colors (the default), 256 Colors, 24-Bit
 * Color and 32-Bit True Color (Display Properties, Settings).
 *
 * Everything is drawn in true colour, as always; on its way to the screen (ApxwPresent) each pixel
 * is brought down to the depth chosen:
 *
 *   16 Colors   the standard VGA's 16. A colour that is one of them (or one of the desktop's own
 *               colours, which have a 16-colour stand-in - the warm grey is the VGA's silver, the
 *               desktop's blue its teal) stays solid; anything else is dithered (a 4 x 4 ordered
 *               pattern) from the nearest of the 16.
 *   256 Colors  the halftone palette of the time: a 6 x 6 x 6 colour cube, 16 greys and the 20
 *               system colours, Apex99's own among them, so windows, title bars and the desktop
 *               stay solid; pictures are dithered.
 *   2 Colors    black and white: the desktop's light colours white, its dark ones black, the rest
 *               dithered by brightness.
 *   24 and 32   as drawn (24-Bit Color drops the colour's lowest bits, as a 24-bit screen showed
 *               no difference you could see: the same).
 *
 * Title-bar gradients and other blends need more than 256 colours: Apex99 draws them solid below
 * that (ShColorDepth > 256), as Windows 2000 did.
 */
#include "shell.h"
VOID ShRefreshIconsForDepth(VOID);       /* shell.c */

ULONG ShColorDepth = 32;                    /* settings.ini [Display] Colors= (16 when it isn't there; 32 before the settings are read) */
ULONG ShDepthOverride = 16;                 /* the boot screen and Setup are always in 16 colours, whatever the desktop's
                                               depth (0: the desktop's own; Setup's end and the splash's end clear it) */

static const UCHAR Bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static const ULONG Vga16[16] = {
    RGB(0, 0, 0), RGB(128, 0, 0), RGB(0, 128, 0), RGB(128, 128, 0), RGB(0, 0, 128), RGB(128, 0, 128), RGB(0, 128, 128), RGB(192, 192, 192),
    RGB(128, 128, 128), RGB(255, 0, 0), RGB(0, 255, 0), RGB(255, 255, 0), RGB(0, 0, 255), RGB(255, 0, 255), RGB(0, 255, 255), RGB(255, 255, 255),
};

/* Apex99's own colours and what they are in 16 colours */
static const ULONG Own[][2] = {
    { RGB(212, 208, 200), RGB(192, 192, 192) },     /* the warm grey of windows and buttons: silver */
    { RGB(58, 110, 165), RGB(0, 128, 128) },        /* the desktop's blue: teal */
    { RGB(10, 36, 106), RGB(0, 0, 128) },           /* the title bar's navy */
    { RGB(166, 202, 240), RGB(0, 0, 128) },         /* the title bar's sky blue (no gradient below 256) */
    { RGB(64, 64, 64), RGB(128, 128, 128) },        /* dark edges */
    { RGB(236, 233, 216), RGB(255, 255, 255) },
    { RGB(240, 240, 240), RGB(255, 255, 255) },
    { RGB(16, 48, 160), RGB(0, 0, 128) },
    { RGB(240, 190, 60), RGB(255, 255, 0) },
};

static ULONG Pal256[256];
static UCHAR Lut16[32768], Lut256[32768];   /* 5 bits a channel -> nearest palette entry */
static BOOLEAN Built;

#define R5(c) ((((c) >> 16) & 255) >> 3)
#define G5(c) ((((c) >> 8) & 255) >> 3)
#define B5(c) (((c) & 255) >> 3)

static ULONG Dist(ULONG a, ULONG b)
{
    LONG dr = (LONG)GetR(a) - (LONG)GetR(b), dg = (LONG)GetG(a) - (LONG)GetG(b), db = (LONG)GetB(a) - (LONG)GetB(b);
    return (ULONG)(dr * dr * 3 + dg * dg * 4 + db * db * 2);
}

static VOID Build(VOID)
{
    ULONG n = 0;
    for (ULONG r = 0; r < 6; r++) for (ULONG g = 0; g < 6; g++) for (ULONG b = 0; b < 6; b++) Pal256[n++] = RGB(r * 51, g * 51, b * 51);
    for (ULONG i = 0; i < 16; i++) Pal256[n++] = Vga16[i];
    for (ULONG i = 0; i < ARRAYSIZE(Own); i++) Pal256[n++] = Own[i][0];
    for (ULONG k = 1; n < 256; k++) { ULONG v = k * 255 / 25; Pal256[n++] = RGB(v, v, v); }       /* greys */
    for (ULONG i = 0; i < 32768; i++) {
        ULONG c = RGB(((i >> 10) & 31) * 255 / 31, ((i >> 5) & 31) * 255 / 31, (i & 31) * 255 / 31);
        ULONG best = 0, bd = 0xFFFFFFFF;
        for (ULONG k = 0; k < 16; k++) { ULONG d = Dist(c, Vga16[k]); if (d < bd) { bd = d; best = k; } }
        Lut16[i] = (UCHAR)best;
        best = 0; bd = 0xFFFFFFFF;
        for (ULONG k = 0; k < 256; k++) { ULONG d = Dist(c, Pal256[k]); if (d < bd) { bd = d; best = k; } }
        Lut256[i] = (UCHAR)best;
    }
    Built = TRUE;
}

static ULONG Clamp(LONG v) { return v < 0 ? 0 : v > 255 ? 255 : (ULONG)v; }

/* one pixel at (X, Y) in the colours there are */
ULONG ShReduceColor(ULONG c, LONG X, LONG Y)
{
    c &= 0xFFFFFF;
    ULONG depth = SH_DEPTH;
    if (!SH_PALETTED(depth)) return c;
    if (!Built) Build();
    LONG t = (LONG)Bayer[Y & 3][X & 3] * 2 - 15;          /* -15 .. +15 */
    if (depth <= 2) {
        if (c == RGB(255, 255, 255) || c == RGB(212, 208, 200) || c == RGB(192, 192, 192) || c == RGB(240, 240, 240)) return RGB(255, 255, 255);
        if (c == RGB(0, 0, 0) || c == RGB(10, 36, 106)) return RGB(0, 0, 0);
        LONG l = (LONG)(GetR(c) * 30 + GetG(c) * 59 + GetB(c) * 11) / 100;
        return l + t * 8 >= 128 ? RGB(255, 255, 255) : RGB(0, 0, 0);
    }
    for (ULONG i = 0; i < ARRAYSIZE(Own); i++) if (c == Own[i][0]) return depth <= 16 ? Own[i][1] : c;
    if (depth <= 16) {
        for (ULONG i = 0; i < 16; i++) if (c == Vga16[i]) return c;
        ULONG n = Vga16[Lut16[(R5(c) << 10) | (G5(c) << 5) | B5(c)]];
        if (Dist(c, n) < 2400) return n;                   /* near enough to one of the 16 (a pale grey, a soft navy): solid */
        LONG k = t * 3;
        ULONG d = RGB(Clamp((LONG)GetR(c) + k), Clamp((LONG)GetG(c) + k), Clamp((LONG)GetB(c) + k));
        return Vga16[Lut16[(R5(d) << 10) | (G5(d) << 5) | B5(d)]];
    }
    return Pal256[Lut256[(R5(c) << 10) | (G5(c) << 5) | B5(c)]];   /* 256: the nearest colour, never dithered (only 16 colours dither) */
}

BOOLEAN ShColorDepthValid(ULONG Depth) { return Depth == 2 || Depth == 16 || Depth == 256 || Depth == 24 || Depth == 32; }

PCSTR ShColorDepthName(ULONG Depth)
{
    switch (Depth) {
    case 2: return "2 Colors (Mono)";
    case 16: return "16 Colors (Default)";
    case 256: return "256 Colors";
    case 24: return "24-Bit Color";
    default: return "32-Bit True Color";
    }
}

VOID ShSetColorDepth(ULONG Depth)
{
    if (!ShColorDepthValid(Depth)) return;
    ShColorDepth = Depth;
    ShRefreshIconsForDepth();               /* (16 colours or fewer: the 16-colour icons) */
    ShApplyAppearance(TRUE);                /* (gradients on or off) */
    ShInvalidate(MakeRect(0, 0, Apxw.Width, Apxw.Height));
    ShSaveSettings();
}
