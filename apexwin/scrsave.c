/*
 * scrsave.c - screen savers and the Screen Saver Settings applet.
 *
 * Every saver draws into a surface rectangle, so the same code runs full
 * screen (started by the shell after the idle time, or by Preview) and in
 * the little monitor in the settings window. Savers:
 *
 *   Bubbles      glass bubbles drift over the desktop (like Windows 7)
 *   Aurora       glowing ribbons of light ripple across the night sky
 *   Starfield    flying through space
 *   Mystify      bouncing, colour-shifting polygons with trails
 *   Apex99 Logo  Apex99's mark and name drift around the screen
 *   Blank        a black screen
 */
#include "shell.h"

#define MAX_BUB     10
#define STARS       260
#define HIST        9

typedef struct _BUB { LONG X, Y, Vx, Vy, R; RECT Old; } BUB;     /* positions in 1/16 pixel */

typedef struct _SAVER {
    ULONG Kind;
    RECT A;
    ULONG Frame, Seed;
    BOOLEAN Preview;
    PSURFACE Snap;                  /* Bubbles: the picture underneath */
    BUB Bub[MAX_BUB];
    ULONG BubCount;
    LONG Px[2][4], Py[2][4], Vx[2][4], Vy[2][4];        /* Mystify */
    LONG Hx[2][HIST][4], Hy[2][HIST][4];
    LONG Sx[STARS], Sy[STARS], Sz[STARS];               /* Starfield */
    LONG Lx, Ly, Lvx, Lvy;                              /* Logo */
    RECT LOld;
} SAVER;

const PCSTR ShSaverNames[SS_COUNT] = { "(None)", "Bubbles", "Aurora", "Starfield", "Mystify", "ApexOS 2003 Logo", "Blank" };

ULONG ShSaverKind = SS_BUBBLES, ShSaverWait = 10;          /* minutes */
static PAPXIMAGE BubbleImg;

static LONG Rand(SAVER *s, LONG Lo, LONG Hi) { return Lo + (LONG)(RtlRandom(&s->Seed) % (ULONG)MAX(1, Hi - Lo)); }

/* a rainbow colour, Hue 0..1535 */
static ULONG Hue(ULONG H, ULONG Alpha)
{
    H %= 1536;
    ULONG f = H % 256, r, g, b;
    switch (H / 256) {
    case 0: r = 255; g = f; b = 0; break;
    case 1: r = 255 - f; g = 255; b = 0; break;
    case 2: r = 0; g = 255; b = f; break;
    case 3: r = 0; g = 255 - f; b = 255; break;
    case 4: r = f; g = 0; b = 255; break;
    default: r = 255; g = 0; b = 255 - f; break;
    }
    return ARGB(Alpha, r, g, b);
}

static VOID FillBlack(PSURFACE S, RECT A) { GdiFillRect(S, A, RGB(0, 0, 0)); }

/* ------------------------------------------------------------ setup */
static VOID SaverInit(SAVER *s, ULONG Kind, PSURFACE S, RECT A, BOOLEAN Preview)
{
    PSURFACE keep = s->Snap;
    memset(s, 0, sizeof(*s));
    s->Snap = keep;
    s->Kind = Kind;
    s->A = A;
    s->Preview = Preview;
    s->Seed = (ULONG)ShTicks() | 1;
    LONG W = A.right - A.left, H = A.bottom - A.top;
    if (!BubbleImg) {
        PVOID data;
        ULONG size;
        if (NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\SYSTEM32\\BUBBLE.AIM", &data, &size))) BubbleImg = ImgFromBuffer(data, size);
    }
    switch (Kind) {
    case SS_BUBBLES:
        if (!s->Snap || s->Snap->Width != S->Width || s->Snap->Height != S->Height) {
            if (s->Snap) GdiFreeSurface(s->Snap);
            s->Snap = GdiCreateSurface(S->Width, S->Height);
        }
        if (Preview) {                                   /* a little desktop to float over */
            GdiGradientRect(S, A, RGB(10, 60, 130), RGB(40, 170, 220));
            GdiFillRect(S, MakeRect(A.left, A.bottom - H / 12, W, H / 12), ARGB(160, 8, 28, 52));
        }
        if (s->Snap) GdiCopySurface(s->Snap, S, A);
        s->BubCount = Preview ? 5 : MAX_BUB;
        for (ULONG i = 0; i < s->BubCount; i++) {
            BUB *b = &s->Bub[i];
            b->R = Rand(s, H / 14, H / 7);
            b->X = Rand(s, A.left + b->R, A.right - b->R) * 16;
            b->Y = Rand(s, A.top + b->R, A.bottom - b->R) * 16;
            b->Vx = Rand(s, 8, 30) * (Rand(s, 0, 2) ? 1 : -1) * W / 1024;
            b->Vy = Rand(s, 8, 30) * (Rand(s, 0, 2) ? 1 : -1) * W / 1024;
            if (!b->Vx) b->Vx = 4;
            if (!b->Vy) b->Vy = -4;
        }
        break;
    case SS_MYSTIFY:
        FillBlack(S, A);
        for (int p = 0; p < 2; p++)
            for (int v = 0; v < 4; v++) {
                s->Px[p][v] = Rand(s, A.left, A.right) * 16;
                s->Py[p][v] = Rand(s, A.top, A.bottom) * 16;
                s->Vx[p][v] = Rand(s, 20, 70) * (Rand(s, 0, 2) ? 1 : -1) * W / 1024 + 1;
                s->Vy[p][v] = Rand(s, 20, 70) * (Rand(s, 0, 2) ? 1 : -1) * W / 1024 + 1;
                for (int h = 0; h < HIST; h++) { s->Hx[p][h][v] = s->Px[p][v] / 16; s->Hy[p][h][v] = s->Py[p][v] / 16; }
            }
        break;
    case SS_STARFIELD:
        FillBlack(S, A);
        for (int i = 0; i < STARS; i++) { s->Sx[i] = Rand(s, -2048, 2048); s->Sy[i] = Rand(s, -2048, 2048); s->Sz[i] = Rand(s, 64, 1024); }
        break;
    case SS_LOGO:
        FillBlack(S, A);
        s->Lx = (A.left + W / 3) * 16;
        s->Ly = (A.top + H / 4) * 16;
        s->Lvx = 30 * W / 1024 + 2;
        s->Lvy = 22 * W / 1024 + 2;
        break;
    case SS_AURORA:
        GdiGradientRect(S, A, RGB(1, 4, 14), RGB(4, 18, 36));
        break;
    default:
        FillBlack(S, A);
        break;
    }
}

/* ------------------------------------------------------------ frames */
static VOID FrameBubbles(SAVER *s, PSURFACE S)
{
    RECT A = s->A;
    for (ULONG i = 0; i < s->BubCount; i++)              /* erase all, then draw all, so overlaps stay clean */
        if (s->Snap && !RectEmpty(&s->Bub[i].Old)) { RECT o; if (IntersectRect(&o, &s->Bub[i].Old, &A)) GdiCopySurface(S, s->Snap, o); }
    for (ULONG i = 0; i < s->BubCount; i++) {
        BUB *b = &s->Bub[i];
        b->X += b->Vx;
        b->Y += b->Vy;
        if (b->X / 16 - b->R < A.left) b->Vx = b->Vx < 0 ? -b->Vx : b->Vx;
        if (b->X / 16 + b->R > A.right) b->Vx = b->Vx > 0 ? -b->Vx : b->Vx;
        if (b->Y / 16 - b->R < A.top) b->Vy = b->Vy < 0 ? -b->Vy : b->Vy;
        if (b->Y / 16 + b->R > A.bottom) b->Vy = b->Vy > 0 ? -b->Vy : b->Vy;
        RECT r = MakeRect(b->X / 16 - b->R, b->Y / 16 - b->R, 2 * b->R, 2 * b->R);
        if (BubbleImg) GdiDrawImageScaled(S, BubbleImg, r, 255);
        else GdiRoundFrame(S, r, b->R, ARGB(200, 220, 240, 255));
        b->Old = r;
    }
}

static VOID FrameAurora(SAVER *s, PSURFACE S)
{
    RECT A = s->A;
    LONG W = A.right - A.left, H = A.bottom - A.top;
    LONG band0 = A.top + H / 8, band1 = A.top + H * 7 / 8;
    /* the night sky behind the ribbons (only the band they move in) */
    GdiGradientRect(S, (RECT){ A.left, band0, A.right, band1 },
                    ShMix(RGB(1, 4, 14), RGB(4, 18, 36), 32), ShMix(RGB(1, 4, 14), RGB(4, 18, 36), 224));
    static const UCHAR cols[3][3] = { { 60, 255, 180 }, { 80, 200, 255 }, { 170, 120, 255 } };
    LONG step = MAX(1, W / 400);
    for (int k = 0; k < 3; k++) {
        LONG t = (LONG)s->Frame * (5 + k * 2);
        for (LONG x = 0; x < W; x += step) {
            LONG ax = x * 1024 / MAX(W, 1);
            LONG y = H / 2 + (H / 8 - k * H / 40) * GdiSin(ax * (2 + k) / 2 + t + k * 300) / 4096
                           + (H / 18) * GdiSin(ax * (5 + k) / 2 - t * 2 + k * 170) / 4096
                           - H / 10 + k * H / 12;
            LONG th = H / 7 + (H / 14) * GdiSin(ax * 3 + t * 3 + k * 90) / 4096;
            LONG fade = 140 + 110 * GdiSin(ax + t + k * 400) / 4096;           /* brightness along the ribbon */
            ULONG a = (ULONG)CLAMP(fade, 20, 250);
            ULONG c0 = ARGB(0, cols[k][0], cols[k][1], cols[k][2]);
            ULONG c1 = ARGB(a * 2 / 3, cols[k][0], cols[k][1], cols[k][2]);
            LONG top = CLAMP(A.top + y - th, band0, band1), bot = CLAMP(A.top + y, band0, band1);
            if (bot > top) GdiGradientRect(S, (RECT){ A.left + x, top, A.left + x + step, bot }, c0, c1);
            if (bot > band0 && bot < band1) {
                ULONG edge = ShMix(RGB(cols[k][0], cols[k][1], cols[k][2]), RGB(255, 255, 255), 120);
                GdiFillRect(S, MakeRect(A.left + x, bot - 1, step, 2), (edge & 0xFFFFFF) | (a << 24));
            }
        }
    }
}

static VOID FrameStars(SAVER *s, PSURFACE S)
{
    RECT A = s->A;
    LONG W = A.right - A.left, H = A.bottom - A.top, cx = A.left + W / 2, cy = A.top + H / 2;
    LONG speed = s->Preview ? 10 : 12;
    for (int i = 0; i < STARS; i++) {
        LONG ox = cx + s->Sx[i] * (W / 2) / 2048 * 256 / s->Sz[i], oy = cy + s->Sy[i] * (W / 2) / 2048 * 256 / s->Sz[i];
        LONG os = s->Sz[i] < 200 ? 3 : s->Sz[i] < 500 ? 2 : 1;
        GdiFillRect(S, MakeRect(ox - 1, oy - 1, os + 2, os + 2), RGB(0, 0, 0));
        s->Sz[i] -= speed;
        if (s->Sz[i] < 16) { s->Sx[i] = Rand(s, -2048, 2048); s->Sy[i] = Rand(s, -2048, 2048); s->Sz[i] = 1024; }
        LONG x = cx + s->Sx[i] * (W / 2) / 2048 * 256 / s->Sz[i], y = cy + s->Sy[i] * (W / 2) / 2048 * 256 / s->Sz[i];
        if (x < A.left || x >= A.right - 3 || y < A.top || y >= A.bottom - 3) { s->Sz[i] = 1024; continue; }
        LONG sz = s->Sz[i] < 200 ? 3 : s->Sz[i] < 500 ? 2 : 1;
        ULONG v = (ULONG)CLAMP(300 - s->Sz[i] / 4, 60, 255);
        GdiFillRect(S, MakeRect(x, y, sz, sz), RGB(v, v, MIN(v + 20, 255u)));
    }
}

static VOID MovePoint(LONG *P, LONG *V, LONG Lo, LONG Hi)
{
    *P += *V;
    if (*P < Lo * 16) { *P = Lo * 16; *V = -*V; }
    if (*P >= Hi * 16) { *P = Hi * 16 - 1; *V = -*V; }
}

static VOID Poly(PSURFACE S, LONG *X, LONG *Y, ULONG Color)
{
    for (int v = 0; v < 4; v++) GdiLine(S, X[v], Y[v], X[(v + 1) % 4], Y[(v + 1) % 4], Color);
}

static VOID FrameMystify(SAVER *s, PSURFACE S)
{
    RECT A = s->A;
    for (int p = 0; p < 2; p++) {
        Poly(S, s->Hx[p][HIST - 1], s->Hy[p][HIST - 1], RGB(0, 0, 0));          /* the oldest trail line goes */
        for (int h = HIST - 1; h > 0; h--)
            for (int v = 0; v < 4; v++) { s->Hx[p][h][v] = s->Hx[p][h - 1][v]; s->Hy[p][h][v] = s->Hy[p][h - 1][v]; }
        for (int v = 0; v < 4; v++) {
            MovePoint(&s->Px[p][v], &s->Vx[p][v], A.left, A.right - 1);
            MovePoint(&s->Py[p][v], &s->Vy[p][v], A.top, A.bottom - 1);
            s->Hx[p][0][v] = s->Px[p][v] / 16;
            s->Hy[p][0][v] = s->Py[p][v] / 16;
        }
        ULONG c = Hue(s->Frame * 4 + p * 768, 255);
        for (int h = HIST - 2; h >= 0; h--) Poly(S, s->Hx[p][h], s->Hy[p][h], ShMix(RGB(0, 0, 0), c, 255 - h * 22));
    }
}

static VOID FrameLogo(SAVER *s, PSURFACE S)
{
    RECT A = s->A;
    LONG W = A.right - A.left;
    LONG size = s->Preview ? 40 : 128;
    PAPXFONT f = s->Preview ? Apxw.FontSmall : Apxw.FontDisplay;
    LONG tw = FontMeasure(f, "ApexOS 2003"), bw = MAX(size, tw), bh = size + (s->Preview ? 14 : 50);
    if (!RectEmpty(&s->LOld)) FillBlack(S, s->LOld);
    MovePoint(&s->Lx, &s->Lvx, A.left, A.right - bw);
    MovePoint(&s->Ly, &s->Lvy, A.top, A.bottom - bh);
    LONG x = s->Lx / 16, y = s->Ly / 16;
    /* Apex99's own mark: the A with its trail of coloured diamonds (no glow, as in its day) */
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.LogoBlack ? Apxw.LogoBlack : Apxw.OrbBig;
    GdiDrawImageScaled(S, mark, MakeRect(x + (bw - size) / 2, y, size, size), 255);
    FontDraw(S, f, x + (bw - tw) / 2, y + size + (s->Preview ? 11 : 40), "ApexOS 2003", RGB(236, 248, 255));
    s->LOld = InflateRectR(MakeRect(x, y, bw, bh), size * 3 / 4 + 2);
    RECT clip;
    if (IntersectRect(&clip, &s->LOld, &A)) s->LOld = clip;
    UNREFERENCED_PARAMETER(W);
}

static VOID SaverFrame(SAVER *s, PSURFACE S)
{
    RECT clip = S->Clip;
    GdiSetClip(S, &s->A);
    switch (s->Kind) {
    case SS_BUBBLES: FrameBubbles(s, S); break;
    case SS_AURORA: FrameAurora(s, S); break;
    case SS_STARFIELD: FrameStars(s, S); break;
    case SS_MYSTIFY: FrameMystify(s, S); break;
    case SS_LOGO: FrameLogo(s, S); break;
    default: break;
    }
    GdiSetClip(S, &clip);
    s->Frame++;
}

/* ------------------------------------------------------------ full screen (driven by the shell) */
static SAVER Full;

VOID ShSaverBegin(ULONG Kind, PSURFACE Screen)
{
    SaverInit(&Full, Kind, Screen, MakeRect(0, 0, Screen->Width, Screen->Height), FALSE);
}

VOID ShSaverFrame(PSURFACE Screen) { SaverFrame(&Full, Screen); }

/* ------------------------------------------------------------ settings */
BOOLEAN ShScreenSaverSetting(PCSTR Key, PCSTR Value)
{
    ULONG v = 0;
    for (PCSTR q = Value; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
    if (!_stricmp(Key, "Saver")) ShSaverKind = MIN(v, (ULONG)SS_COUNT - 1);
    else if (!_stricmp(Key, "WaitMinutes")) ShSaverWait = CLAMP(v, 1u, 999u);
    else return FALSE;
    return TRUE;
}

ULONG ShScreenSaverWriteSettings(PCHAR Out, ULONG Size)
{
    return (ULONG)_snprintf(Out, Size, "[ScreenSaver]\r\nSaver=%u\r\nSaverName=%s\r\nWaitMinutes=%u\r\n",
                            ShSaverKind, ShSaverNames[ShSaverKind], ShSaverWait);
}

/* ================================================================ the applet */
SHWINDOW ScreenSaverWindow;

enum { EL_COMBO = EL_FIRST, EL_PREVIEW, EL_MINUS, EL_PLUS, EL_OK, EL_CANCEL, EL_APPLY, CMD_SAVER = 100 };

static SAVER Small;
static PSURFACE SmallSurf;
static ULONG PendKind, PendWait, SmallKind = 0xFFFFFFFF;
static BOOLEAN PendDirty;
static ULONGLONG LastSmall;

#define MON_W   220
#define MON_H   165

static RECT MonitorRect(RECT c) { return MakeRect((c.left + c.right) / 2 - MON_W / 2 - 12, c.top + 20, MON_W + 24, MON_H + 24); }
static RECT ScreenRect(RECT c) { RECT m = MonitorRect(c); return MakeRect(m.left + 12, m.top + 12, MON_W, MON_H); }
static RECT ComboRect(RECT c) { return MakeRect(c.left + 30, c.top + 268, 200, 26); }
static RECT PreviewRect(RECT c) { return MakeRect(c.left + 240, c.top + 268, 90, 26); }
static RECT MinusRect(RECT c) { return MakeRect(c.left + 116, c.top + 308, 24, 24); }
static RECT PlusRect(RECT c) { return MakeRect(c.left + 188, c.top + 308, 24, 24); }
static RECT ButtonRect(RECT c, int Id) { return MakeRect(c.right - 12 - (EL_APPLY - Id + 1) * 88 + 4, c.bottom - 38, 80, 26); }

static VOID PaintApplet(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = { c.left + 10, c.top + 8, c.right - 10, c.bottom - 50 };
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 1, RGB(180, 184, 192));

    /* the monitor with the live preview */
    RECT m = MonitorRect(c);
    GdiRoundRect(s, m, 6, RGB(84, 90, 100), RGB(30, 34, 40));
    GdiRoundFrame(s, m, 6, RGB(20, 22, 26));
    RECT stand = MakeRect((m.left + m.right) / 2 - 18, m.bottom, 36, 12);
    GdiGradientRect(s, stand, RGB(120, 128, 140), RGB(80, 86, 96));
    GdiRoundRect(s, MakeRect((m.left + m.right) / 2 - 50, m.bottom + 12, 100, 7), 3, RGB(150, 158, 170), RGB(100, 108, 120));
    RECT sr = ScreenRect(c);
    if (SmallSurf && PendKind != SS_NONE) GdiBlit(s, sr.left, sr.top, SmallSurf);
    else {
        GdiGradientRect(s, sr, RGB(10, 60, 130), RGB(40, 170, 220));
        GdiFillRect(s, MakeRect(sr.left, sr.bottom - 12, MON_W, 12), ARGB(170, 8, 28, 52));
    }

    LONG x = c.left + 24;
    FontDraw(s, Apxw.FontUiBold, x, c.top + 252, "Screen saver", ShColors.Heading);
    ShDrawCombo(s, ComboRect(c), ShSaverNames[PendKind], w->Hot == EL_COMBO, TRUE);
    ShDrawButton(s, PreviewRect(c), "Preview", w->Hot == EL_PREVIEW, w->Pressed == EL_PREVIEW);
    FontDraw(s, Apxw.FontUi, c.left + 30, c.top + 325, "Wait:", PendKind ? RGB(20, 20, 20) : RGB(150, 150, 150));
    ShDrawButton(s, MinusRect(c), "-", w->Hot == EL_MINUS, w->Pressed == EL_MINUS);
    RECT box = MakeRect(c.left + 142, c.top + 308, 44, 24);
    GdiFillRect(s, box, RGB(255, 255, 255));
    GdiRoundFrame(s, box, 1, RGB(171, 173, 179));
    CHAR b[16];
    _snprintf(b, sizeof(b), "%u", PendWait);
    FontDraw(s, Apxw.FontUi, box.left + (44 - FontMeasure(Apxw.FontUi, b)) / 2, box.top + 17, b, RGB(20, 20, 20));
    ShDrawButton(s, PlusRect(c), "+", w->Hot == EL_PLUS, w->Pressed == EL_PLUS);
    FontDraw(s, Apxw.FontUi, c.left + 222, c.top + 325, "minutes", RGB(20, 20, 20));
    FontDrawFit(s, Apxw.FontSmall, x, c.top + 360, "The screen saver starts when the mouse and keyboard haven't been used for this long.",
                RGB(96, 110, 126), c.right - x - 24);

    ShDrawButton(s, ButtonRect(c, EL_OK), "OK", w->Hot == EL_OK, w->Pressed == EL_OK);
    ShDrawButton(s, ButtonRect(c, EL_CANCEL), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
    ShDrawFlatButton(s, ButtonRect(c, EL_APPLY), "Apply", w->Hot == EL_APPLY, w->Pressed == EL_APPLY, PendDirty);
    if (PendDirty) GdiRoundFrame(s, ButtonRect(c, EL_APPLY), 2, RGB(172, 172, 172));
}

static int HitApplet(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
#define TRY(R, ID) do { r = (R); if (PtInRect(&r, x, y)) return (ID); } while (0)
    TRY(ComboRect(c), EL_COMBO);
    TRY(PreviewRect(c), EL_PREVIEW);
    TRY(MinusRect(c), EL_MINUS);
    TRY(PlusRect(c), EL_PLUS);
    for (int id = EL_OK; id <= EL_APPLY; id++) TRY(ButtonRect(c, id), id);
#undef TRY
    return 0;
}

static VOID Commit(VOID)
{
    ShSaverKind = PendKind;
    ShSaverWait = PendWait;
    PendDirty = FALSE;
    ShSaveSettings();
}

static VOID ClickApplet(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    switch (id) {
    case EL_COMBO: {
        SH_MENU_ITEM m[SS_COUNT];
        for (ULONG i = 0; i < SS_COUNT; i++) m[i] = (SH_MENU_ITEM){ ShSaverNames[i], CMD_SAVER + (int)i, FALSE, PendKind == i, .Radio = TRUE };
        RECT r = ComboRect(c);
        ShShowPopupMenu(w, m, SS_COUNT, r.left, r.bottom + 1);
        break;
    }
    case EL_PREVIEW: if (PendKind != SS_NONE) ShStartScreenSaver(PendKind); break;
    case EL_MINUS: if (PendWait > 1) { PendWait = PendWait > 15 ? PendWait - 5 : PendWait - 1; PendDirty = TRUE; } break;
    case EL_PLUS: if (PendWait < 999) { PendWait = PendWait >= 15 ? PendWait + 5 : PendWait + 1; PendDirty = TRUE; } break;
    case EL_OK: if (PendDirty) Commit(); ShCloseWindow(w); return;
    case EL_CANCEL: ShCloseWindow(w); return;
    case EL_APPLY: if (PendDirty) Commit(); break;
    default: break;
    }
    ShInvalidateWindow(w);
}

static VOID MenuApplet(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_SAVER && Cmd < CMD_SAVER + SS_COUNT) { PendKind = (ULONG)(Cmd - CMD_SAVER); PendDirty = TRUE; SmallKind = 0xFFFFFFFF; }
    ShInvalidateWindow(w);
}

static VOID KeyApplet(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { if (PendDirty) Commit(); ShCloseWindow(w); }
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

/* the little preview animates while the window is open */
static VOID TickApplet(PSHWINDOW w)
{
    if (w->Minimized || PendKind == SS_NONE) return;
    ULONGLONG now = ShTicks();
    if (now - LastSmall < 60) return;
    LastSmall = now;
    if (!SmallSurf) SmallSurf = GdiCreateSurface(MON_W, MON_H);
    if (!SmallSurf) return;
    if (SmallKind != PendKind) { SaverInit(&Small, PendKind, SmallSurf, MakeRect(0, 0, MON_W, MON_H), TRUE); SmallKind = PendKind; }
    SaverFrame(&Small, SmallSurf);
    ShInvalidate(ScreenRect(ShClientRect(w)));
}

static VOID OpenedApplet(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    PendKind = ShSaverKind;
    PendWait = ShSaverWait;
    PendDirty = FALSE;
    SmallKind = 0xFFFFFFFF;
}

VOID ScreenSaverInitialize(VOID)
{
    SHWINDOW *w = &ScreenSaverWindow;
    w->Title = "Screen Saver Settings";
    w->Icon = ShIcons.ScrSave16;
    w->Rect = MakeRect(340, 90, 400 + 2 * FRAME, 440 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = PaintApplet;
    w->HitTest = HitApplet;
    w->Click = ClickApplet;
    w->Key = KeyApplet;
    w->Tick = TickApplet;
    w->MenuCommand = MenuApplet;
    w->Opened = OpenedApplet;
}
