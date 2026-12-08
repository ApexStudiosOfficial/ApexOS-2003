/*
 * apxwin.h - ApexWin, the ApexOS graphics and windowing subsystem
 * (the counterpart of NT's win32k: GDI surfaces, fonts, the desktop).
 */
#ifndef _APXWIN_H_
#define _APXWIN_H_
#include "../kernel/inc/apex.h"

/* ------------------------------------------------------------ public entry points */
NTSTATUS ApxwInitialize(VOID);
VOID     ApxwStartSplash(VOID);
VOID     ApxwSplashStatus(PCSTR Text);
VOID     ApxwStartDesktop(VOID);

/* ------------------------------------------------------------ GDI */
typedef struct _RECT { LONG left, top, right, bottom; } RECT, *PRECT;

#define ARGB(a, r, g, b)   (((ULONG)(a) << 24) | ((ULONG)(r) << 16) | ((ULONG)(g) << 8) | (ULONG)(b))
#define RGB(r, g, b)       ARGB(255, r, g, b)
#define GetA(c)            (((c) >> 24) & 0xFF)
#define GetR(c)            (((c) >> 16) & 0xFF)
#define GetG(c)            (((c) >> 8) & 0xFF)
#define GetB(c)            ((c) & 0xFF)

typedef struct _SURFACE {
    LONG Width, Height;
    LONG Stride;                /* in pixels */
    PULONG Bits;                /* 0xAARRGGBB */
    RECT Clip;
} SURFACE, *PSURFACE;

typedef struct _APXIMAGE {      /* premultiplied ARGB */
    LONG Width, Height;
    LONG HotX, HotY;
    PULONG Bits;
} APXIMAGE, *PAPXIMAGE;

static inline RECT MakeRect(LONG x, LONG y, LONG w, LONG h) { RECT r = { x, y, x + w, y + h }; return r; }
static inline BOOLEAN PtInRect(const RECT *r, LONG x, LONG y) { return x >= r->left && x < r->right && y >= r->top && y < r->bottom; }
static inline BOOLEAN RectEmpty(const RECT *r) { return r->right <= r->left || r->bottom <= r->top; }
BOOLEAN IntersectRect(RECT *Out, const RECT *A, const RECT *B);
VOID    UnionRect(RECT *Inout, const RECT *Add);
static inline RECT InflateRectR(RECT r, LONG d) { r.left -= d; r.top -= d; r.right += d; r.bottom += d; return r; }

PSURFACE GdiCreateSurface(LONG Width, LONG Height);
VOID     GdiSetClip(PSURFACE S, const RECT *Clip);         /* NULL = whole surface */
VOID     GdiFillRect(PSURFACE S, RECT R, ULONG Color);      /* alpha in Color blends */
VOID     GdiGradientRect(PSURFACE S, RECT R, ULONG Top, ULONG Bottom);
VOID     GdiRoundRect(PSURFACE S, RECT R, LONG Radius, ULONG Top, ULONG Bottom);
VOID     GdiRoundFrame(PSURFACE S, RECT R, LONG Radius, ULONG Color);
VOID     GdiGlass(PSURFACE S, PSURFACE Blur, RECT R, LONG Radius, ULONG Tint, ULONG Gloss);
VOID     GdiLiquidGlass(PSURFACE S, PSURFACE Sharp, PSURFACE Blur, RECT R, LONG Radius, ULONG Tint, LONG Band);   /* Milestone 28 */
/* Milestone 31: CSS-style gradients - linear at any angle or radial, any number of stops, repeating,
   clipped to a rounded rectangle */
#define GDI_GRAD_STOPS 12
typedef struct _GDI_GRADIENT {
    UCHAR Radial;                 /* 0 linear, 1 ellipse, 2 circle */
    UCHAR Repeat;
    UCHAR Count;
    SHORT Angle;                  /* linear: degrees, CSS (0 = to top, 90 = to right) */
    ULONG Color[GDI_GRAD_STOPS];
    SHORT Pos[GDI_GRAD_STOPS];    /* -1 = automatic; else per mille, or px when the PosPx bit is set */
    USHORT PosPx;                 /* bit i: Pos[i] is in pixels */
} GDI_GRADIENT;
VOID     GdiGradient(PSURFACE S, RECT R, LONG Radius, const GDI_GRADIENT *G);
VOID     GdiCopySurface(PSURFACE Dst, PSURFACE Src, RECT R);
VOID     GdiBlit(PSURFACE Dst, LONG X, LONG Y, PSURFACE Src);
VOID     GdiCrossfade(PSURFACE Dst, PSURFACE A, PSURFACE B, ULONG T);   /* T 0..256 */
VOID     GdiDrawImage(PSURFACE S, PAPXIMAGE Img, LONG X, LONG Y, ULONG Alpha);
VOID     GdiDrawImageScaled(PSURFACE S, PAPXIMAGE Img, RECT Dst, ULONG Alpha);
VOID     GdiLine(PSURFACE S, LONG X0, LONG Y0, LONG X1, LONG Y1, ULONG Color);
VOID     GdiStretchSurface(PSURFACE Dst, RECT D, PSURFACE Src, RECT S, LONG Radius);
PSURFACE GdiMakeMica(PSURFACE Blur, BOOLEAN Dark);
VOID     GdiAcrylic(PSURFACE S, PSURFACE Blur, RECT R, LONG Radius, ULONG Tint);
VOID     GdiBoxBlur(PSURFACE Dst, PSURFACE Src, LONG Radius, LONG Passes);
VOID     GdiSoftGlow(PSURFACE S, LONG Cx, LONG Cy, LONG Radius, ULONG Color);
LONG     GdiSin(LONG Angle);            /* Angle: 1024 = full turn; result 4.12 fixed point */
LONG     GdiCos(LONG Angle);

/* ------------------------------------------------------------ fonts */
typedef struct _APXFONT {
    SHORT Ascent, Descent, LineHeight, PixelSize;
    ULONG GlyphCount;
    struct _APXGLYPH *Glyphs;
    PUCHAR Bitmaps;
    struct _APXGLYPH *Ascii[128];
} APXFONT, *PAPXFONT;

PAPXFONT FontLoad(PCSTR ModuleName);
LONG     FontDraw(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Utf8, ULONG Color);
LONG     FontMeasure(PAPXFONT F, PCSTR Utf8);
PAPXFONT FontLoadFile(PCWSTR Path);
LONG     FontMeasureN(PAPXFONT F, PCSTR Utf8, ULONG Length);
LONG     FontDrawN(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Utf8, ULONG Length, ULONG Color);
LONG     FontDrawGlow(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Utf8, ULONG Color, ULONG Glow);
LONG     FontDrawFit(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Utf8, ULONG Color, LONG MaxWidth);

/* ------------------------------------------------------------ images */
PAPXIMAGE ImgLoad(PCSTR ModuleName);
PAPXIMAGE ImgFromBuffer(PVOID Data, ULONG Size);
PAPXIMAGE ImgScale(PAPXIMAGE Src, LONG Width, LONG Height);
PSURFACE  ImgLoadBitmapScaled(PCSTR ModuleName, LONG Width, LONG Height);
PSURFACE  ImgDecodeBitmapScaled(PVOID Data, ULONG Size, LONG Width, LONG Height);
PSURFACE  ImgDecodePictureCover(PVOID Data, ULONG Size, LONG Width, LONG Height);   /* cropped to fit, not stretched */
BOOLEAN   ImgBitmapSize(PVOID Data, ULONG Size, PLONG Width, PLONG Height);
VOID      GdiFreeSurface(PSURFACE S);

/* ------------------------------------------------------------ shared state */
typedef struct _APXW_GLOBALS {
    VIDEO_FRAMEBUFFER_INFO Video;
    LONG Width, Height;
    PSURFACE Back;              /* composition buffer */
    PSURFACE Wallpaper;
    PSURFACE WallBlur;
    PSURFACE Scratch;
    PAPXFONT FontUi, FontUiBold, FontDisplay, FontSmall, FontMono;
    PAPXIMAGE Cursor, Orb, OrbHot, OrbBig, Logo;   /* Logo: the plain ApexOS mark (Milestone 22) */
    PAPXIMAGE LogoBlack;                            /* the black mark: Setup and First Boot (the disc's boot files) */
    PAPXIMAGE CursorWE, CursorNS, CursorNWSE, CursorNESW;
    PVOID StartupWave, ClickWave;
    ULONG StartupWaveSize, ClickWaveSize;
    PDEVICE_OBJECT WaveDevice;
    FAST_MUTEX ScreenLock;      /* serializes access to the framebuffer */
    ULONG Scale;                /* display scaling, percent (Milestone 27): Width/Height are Video's * 100 / Scale */
    ULONG Zoom;                 /* Apex99: Magnifier docks along the top half of the screen (APXW_MAG_DOCKED) */
#define APXW_MAG_DOCKED (Apxw.Zoom > 100 && Apxw.Scale <= 100)
#define APXW_MAG_H (Apxw.Height / 2)     /* the docked Magnifier's height */
                    /* Magnifier (Milestone 37): 100 off, 150..1600; the screen shows the back buffer from View* */
    LONG ViewX, ViewY;
    ULONG Filter;               /* colour filter (Milestone 37): APXW_FILTER_* */
    BOOLEAN ClearType;          /* ApexOS 2003: text smoothed per colour stripe (font.c) */
} APXW_GLOBALS;
enum { APXW_FILTER_NONE, APXW_FILTER_HIGHCONTRAST, APXW_FILTER_INVERT, APXW_FILTER_GRAY, APXW_FILTER_GRAYINVERT,
       APXW_FILTER_DEUTERANOPIA, APXW_FILTER_PROTANOPIA, APXW_FILTER_TRITANOPIA, APXW_FILTER_COUNT };
extern APXW_GLOBALS Apxw;

VOID ApxwPresent(PSURFACE Src, RECT R);     /* copy to the framebuffer (no cursor) */
BOOLEAN ApxwPresentScaled(const ULONG *Src, LONG SrcW, LONG SrcH);   /* a picture straight to the whole screen, scaled (full-screen games) */
VOID ApxwPlaySound(PVOID Wave, ULONG Size, ULONG Volume);
NTSTATUS ApxwQueryModes(VIDEO_MODE_LIST *Out);
NTSTATUS ApxwSetMode(ULONG Width, ULONG Height);
NTSTATUS ApxwSetScale(ULONG Percent);             /* 100, 125, 150, 200: recreates the back buffers */   /* switches the display and recreates the back buffers */


VOID     ApxwPreviewSplash(ULONG Style, ULONG Ms);                   /* apxinit.c: a boot screen, shown for a while */
/* scenes.c (Milestone 39): the boot, login and shutdown screens' looks */
enum { SCENE_AERO, SCENE_FLUENT, SCENE_METRO, SCENE_METRO10, SCENE_CLASSIC };
PSURFACE SceneBack(ULONG Kind, LONG W, LONG H, ULONG Key);            /* drawn once for the size, kept */
VOID     SceneDrawBack(PSURFACE s, ULONG Kind, LONG W, LONG H, ULONG Key);
VOID     SceneAeroSphere(PSURFACE s, LONG cx, LONG cy, LONG r, PAPXIMAGE Mark, ULONG Alpha, ULONG Pulse);
VOID     SceneAeroComet(PSURFACE s, RECT Track, ULONG Ms);
VOID     SceneFluentTracer(PSURFACE s, LONG cx, LONG cy, LONG Size, ULONG Ms, ULONG Color, BOOLEAN Track);
VOID     SceneMetroMarquee(PSURFACE s, LONG cx, LONG cy, ULONG Ms, ULONG Color);
VOID     SceneMetro10Beam(PSURFACE s, LONG cx, LONG cy, LONG Width, ULONG Ms);
VOID     SceneBevel(PSURFACE s, RECT r, BOOLEAN Raised);
RECT     SceneClassicPanel(PSURFACE s, RECT r, PCSTR Title);
VOID     SceneHourglass(PSURFACE s, LONG x, LONG y, LONG P, ULONG Ms);
VOID     SceneClassicBlocks(PSURFACE s, RECT Bar, ULONG Ms, ULONG Color);
VOID     SceneClassicStripe(PSURFACE s, RECT R, ULONG Ms);
VOID     ScenePixelText(PSURFACE s, PAPXFONT F, LONG x, LONG y, PCSTR Text, LONG Scale, ULONG Color, ULONG Shadow);
LONG     ScenePixelWidth(PAPXFONT F, PCSTR Text, LONG Scale);
VOID     ScenePixelImage(PSURFACE s, PAPXIMAGE Img, LONG x, LONG y, LONG Cells, LONG Block);
#endif
