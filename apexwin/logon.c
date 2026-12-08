/*
 * logon.c - the Welcome screen: a tile for each account, a password box,
 * "Switch User", and Restart / Shut down in the corner. It also shows the
 * locked screen (Win+L) and the "Welcome" / "Logging off" moments between.
 *
 * shell.c paints it instead of the desktop while it's up and sends it the
 * keyboard and mouse.
 *
 * Milestone 26: five looks (Personalize > Login screen, bootstyle.c); Milestone 39 redrew them as
 * ApexOS's own designs (scenes.c), keeping only the spirit of each era:
 *   Aero        Glasswater: the accounts on a glass panel, a glass strip along the bottom, the time
 *               on a glass chip, round glass power buttons
 *   Kid's Toy   our own toy box over rolling hills (Milestone 32)
 *   Metro       Stripes: the time on a flat block in the top right, the accounts as square tiles
 *   Metro 2015  Panes: the time on a dark pane in the top left, the accounts down a pane on the left
 *   Fluent      Bloom: the time at the left by an accent bar, the account on a frosted card, the
 *               others as chips along the bottom
 *   Classic     Pixel: a grey panel on the dithered slate, a striped sidebar, the accounts in rows
 * The lock screen goes up when you click or press a key (Metro, Metro 2015 and Fluent).
 */
#include "shell.h"
#include "fp_codec.h"

enum { LG_PW = 1, LG_GO, LG_SWITCH, LG_RESTART, LG_SHUTDOWN, LG_PIC, LG_OPTIONS, LG_TILE = 100,
       LB_USER = 200, LB_PW, LB_OK, LB_CANCEL, LB_SHUTDOWN };

#define TILE_W  150
#define TILE_H  176
#define TILE_GAP 20

static ULONG Mode;
static LONG SW, SH;
static int Chosen = -1;             /* the account whose password box is showing */
static int Hot, Focus = 0;          /* Focus: keyboard tile in the list */
static SH_EDIT Pw;
static CHAR Error[96];
static PCSTR Message;               /* "Welcome", "Logging off..." */
static BOOLEAN Busy;                /* a ring of dots spins beside the message, like Windows 7's */

static BOOLEAN ListView(VOID) { return Chosen < 0; }

/* ------------------------------------------------------------ the Log On box
   The Control Panel's "Login Screen" can swap the Welcome screen for the box Windows 95 to 2000
   used (and XP with the Welcome screen turned off): a plain background and a "Log On to ApexOS"
   dialog where you type your user name and password. C:\ApexOS\logon.ini: Style=Box. */
static BOOLEAN BoxMode;
static SH_EDIT BoxUser, BoxPw;
static int BoxFocus;                /* LB_USER or LB_PW */
#define BOX_BACK RGB(58, 110, 165)  /* Windows 2000's desktop */

static RECT BoxRect(VOID) { return MakeRect(SW / 2 - 210, SH / 2 - 150, 420, Mode == LOGON_LOCKED ? 290 : 262); }
static RECT BoxField(int Id) { RECT b = BoxRect(); return MakeRect(b.left + 130, b.top + (Mode == LOGON_LOCKED ? 150 : 122) + (Id == LB_PW ? 34 : 0), 250, 22); }
static RECT BoxButton(int Id)
{
    RECT b = BoxRect();
    static const LONG xs[] = { 0, 92, 184 };
    LONG w = Id == LB_SHUTDOWN ? 96 : 84;
    return MakeRect(b.right - 296 + xs[Id - LB_OK], b.bottom - 40, w, 24);
}

/* ------------------------------------------------------------ the five looks */
static ULONG LStyle = SCREEN_FLUENT;
static BOOLEAN Curtain;             /* Windows 8-11: the lock screen is down */
static ULONGLONG LiftStart;         /* ...and going up since then */
#define LIFT_MS 340
static BOOLEAN Modern(VOID) { return LStyle == SCREEN_METRO8 || LStyle == SCREEN_METRO10 || LStyle == SCREEN_FLUENT; }
static BOOLEAN Rounded(VOID) { return LStyle == SCREEN_METRO10 || LStyle == SCREEN_FLUENT; }  /* Windows 10 / 11's sign-in */
static BOOLEAN ListAlways(VOID) { return LStyle == SCREEN_XP || LStyle == SCREEN_CLASSIC || Rounded(); }   /* the accounts stay listed */
/* Classic (Milestone 39): a grey panel on the dithered slate - a striped sidebar with the pixel mark on
   the left, the accounts as rows in a sunken list on the right, the password under it */
#define CL_SIDE 132
static RECT ClassicDlg(VOID)
{
    LONG n = MAX((LONG)ShAccountCount, 1);
    LONG h = MAX(23 + 54 + MIN(n, 6) * 30 + 10 + 46 + 56, 316);        /* tall enough for the sidebar */
    return MakeRect(SW / 2 - 260, SH / 2 - h / 2, 520, h);
}
static RECT ClassicList(VOID)
{
    RECT d = ClassicDlg();
    LONG n = MAX((LONG)ShAccountCount, 1);
    return MakeRect(d.left + 3 + CL_SIDE + 14, d.top + 23 + 46, d.right - d.left - CL_SIDE - 34, MIN(n, 6) * 30 + 6);
}
/* Kid's Toy (Milestone 32): a toy box of chunky tiles on a sky over rolling hills */
#define TOY_TILE 124
#define TOY_GAP  14
static RECT ToyCard(VOID)
{
    LONG n = MAX((LONG)ShAccountCount, 1), rows = (n + 3) / 4, cols = MIN(n, 4);
    LONG w = MAX(cols * TOY_TILE + (cols - 1) * TOY_GAP + 64, 460), h = 66 + rows * (TOY_TILE + TOY_GAP) + 70;
    return MakeRect(SW / 2 - w / 2, SH / 2 - h / 2 - 10, w, h);
}

/* ------------------------------------------------------------ layout */
#define M10_SIDE 300                                       /* Metro 2015: the accounts' pane on the left */
static LONG CX(VOID) { return LStyle == SCREEN_METRO10 ? M10_SIDE + (SW - M10_SIDE) / 2 : SW / 2; }   /* where the account is centred */
#define CL_ROW 30                                          /* Classic: a row in the accounts list */
static RECT TileRect(int i)
{
    LONG n = (LONG)ShAccountCount;
    if (LStyle == SCREEN_XP) {                          /* Kid's Toy: chunky tiles in the toy box, four to a row */
        RECT c = ToyCard();
        LONG row = i / 4, inRow = MIN(n - row * 4, 4);
        LONG x0 = SW / 2 - (inRow * TOY_TILE + (inRow - 1) * TOY_GAP) / 2;
        return MakeRect(x0 + (i % 4) * (TOY_TILE + TOY_GAP), c.top + 66 + row * (TOY_TILE + TOY_GAP), TOY_TILE, TOY_TILE);
    }
    if (LStyle == SCREEN_CLASSIC) { RECT l = ClassicList(); return MakeRect(l.left + 3, l.top + 3 + i * CL_ROW, l.right - l.left - 6, CL_ROW); }
    if (LStyle == SCREEN_METRO10) return MakeRect(14, 96 + i * 60, M10_SIDE - 28, 54);                    /* down the pane */
    if (LStyle == SCREEN_FLUENT) {                                                                        /* chips along the bottom */
        LONG w = 196, gap = 10, total = n * w + (n - 1) * gap;
        return MakeRect(SW / 2 - total / 2 + i * (w + gap), SH - 96, w, 50);
    }
    LONG total = n * TILE_W + (n - 1) * TILE_GAP;
    return MakeRect(SW / 2 - total / 2 + i * (TILE_W + TILE_GAP), SH / 2 - 120, TILE_W, TILE_H);
}
static RECT BigPicRect(VOID)
{
    switch (LStyle) {
    case SCREEN_XP: { RECT t = TileRect(Chosen); return MakeRect(t.left + 22, t.top + 12, 80, 80); }
    case SCREEN_CLASSIC: return MakeRect(0, 0, 0, 0);                     /* the list is the pictures */
    case SCREEN_METRO8: return MakeRect(SW / 2 - 236, SH / 2 - 96, 192, 192);
    case SCREEN_METRO10: return MakeRect(CX() - 84, SH / 2 - 210, 168, 168);
    case SCREEN_FLUENT: return MakeRect(SW / 2 - 64, SH / 2 - 236, 128, 128);
    default: return MakeRect(SW / 2 - 64, SH / 2 - 170, 128, 128);
    }
}
static RECT PwRect(VOID)
{
    switch (LStyle) {
    case SCREEN_XP: { RECT c = ToyCard(); return MakeRect(SW / 2 - 130, c.bottom - 56, 220, 30); }
    case SCREEN_CLASSIC: { RECT l = ClassicList(), d = ClassicDlg(); return MakeRect(l.left + 80, l.bottom + 14, d.right - 16 - l.left - 80, 22); }
    case SCREEN_METRO8: { RECT p = BigPicRect(); return MakeRect(p.right + 22, p.top + 104, 238, 32); }
    case SCREEN_METRO10: return MakeRect(CX() - 150, SH / 2 + 30, 264, 36);
    case SCREEN_FLUENT: return MakeRect(SW / 2 - 140, SH / 2 - 20, 244, 38);
    default: return MakeRect(SW / 2 - 116, SH / 2 + 44, 220, 30);
    }
}
static RECT GoRect(VOID)
{
    BOOLEAN pw = ShAccountHasPassword(Chosen);
    RECT p = PwRect();
    switch (LStyle) {
    case SCREEN_XP: return pw ? MakeRect(p.right + 8, p.top - 2, 34, 34)
                              : MakeRect(SW / 2 + FontMeasure(Apxw.FontUi, "Click the arrow to start") / 2 - 10, p.top - 2, 34, 34);
    case SCREEN_CLASSIC: { RECT d = ClassicDlg(); return MakeRect(d.right - 16 - 104 - 8 - 92 - 8 - 80, d.bottom - 40, 80, 24); }   /* OK */
    case SCREEN_METRO8: return pw ? MakeRect(p.right, p.top, 32, 32) : MakeRect(p.left, p.top, 110, 32);
    case SCREEN_METRO10: return pw ? MakeRect(p.right, p.top, 36, 36) : MakeRect(CX() - 70, p.top, 140, 36);
    case SCREEN_FLUENT: return pw ? MakeRect(p.right, p.top, 36, 38) : MakeRect(SW / 2 - 70, p.top, 140, 38);
    default: return pw ? MakeRect(SW / 2 + 110, SH / 2 + 44, 30, 30) : MakeRect(SW / 2 - 15, SH / 2 + 44, 30, 30);
    }
}
static RECT OptionsRect(VOID) { RECT g = GoRect(); LONG w = FontMeasure(Apxw.FontUi, "Sign-in options"); return MakeRect(CX() - w / 2, g.bottom + 14, w, 22); }
static RECT SwitchRect(VOID)
{
    if (LStyle == SCREEN_METRO8) { RECT p = BigPicRect(); return MakeRect(p.left - 64, p.top + 76, 40, 40); }  /* the back arrow */
    return MakeRect(SW / 2 - 64, SH / 2 + 126, 128, 30);
}
/* Aero: two glass buttons in the strip along the bottom */
#define AERO_STRIP 64
static RECT RestartRect(VOID)
{
    if (LStyle == SCREEN_XP) return MakeRect(0, 0, 0, 0);
    if (LStyle == SCREEN_CLASSIC) { RECT d = ClassicDlg(); return MakeRect(d.right - 16 - 104 - 8 - 92, d.bottom - 40, 92, 24); }
    if (LStyle == SCREEN_AERO) return MakeRect(SW - 110, SH - AERO_STRIP / 2 - 19, 38, 38);
    if (Modern()) return MakeRect(SW - 112, SH - 64, 40, 40);
    return MakeRect(SW - 222, SH - 52, 100, 30);
}
static RECT ShutRect(VOID)
{
    if (LStyle == SCREEN_XP) return MakeRect(24, SH - 66, 190, 46);
    if (LStyle == SCREEN_CLASSIC) { RECT d = ClassicDlg(); return MakeRect(d.right - 16 - 104, d.bottom - 40, 104, 24); }
    if (LStyle == SCREEN_AERO) return MakeRect(SW - 62, SH - AERO_STRIP / 2 - 19, 38, 38);
    if (Modern()) return MakeRect(SW - 64, SH - 64, 40, 40);
    return MakeRect(SW - 116, SH - 52, 100, 30);
}
static BOOLEAN ShowSwitch(VOID)
{
    if (ListAlways() || ListView()) return FALSE;
    if (LStyle == SCREEN_METRO8) return ShAccountCount > 1;      /* the back arrow leads to the other accounts: none, no arrow */
    return ShAccountCount > 1 || Mode != LOGON_WELCOME;
}

/* ------------------------------------------------------------ painting */
static VOID ClockText(PCHAR Time, ULONG TSize, PCHAR Date, ULONG DSize);
static ULONG Metro8Color(VOID);
static ULONG Ms(VOID) { return (ULONG)ShTicks(); }

/* Aero (Milestone 39): Glasswater (scenes.c), a glass strip along the bottom with the mark and the
   edition on the left, and the time on a glass chip in the top right */
static VOID GlassChip(PSURFACE s, RECT r, LONG Radius)
{
    GdiRoundRect(s, r, Radius, ARGB(70, 160, 220, 255), ARGB(30, 60, 140, 200));
    GdiRoundRect(s, MakeRect(r.left + 2, r.top + 1, r.right - r.left - 4, (r.bottom - r.top) / 2), Radius - 1, ARGB(60, 255, 255, 255), ARGB(5, 255, 255, 255));
    GdiRoundFrame(s, r, Radius, ARGB(120, 190, 235, 255));
}
static VOID Background(PSURFACE s)
{
    SceneDrawBack(s, SCENE_AERO, SW, SH, 0);
    RECT strip = MakeRect(0, SH - AERO_STRIP, SW, AERO_STRIP);
    GdiGradientRect(s, strip, ARGB(70, 120, 200, 255), ARGB(110, 0, 12, 30));
    GdiFillRect(s, MakeRect(0, strip.top, SW, 1), ARGB(110, 200, 240, 255));
    PCSTR brand = ShEditionName();
    GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(24, strip.top + 16, 32, 32), 255);
    FontDrawGlow(s, Apxw.FontDisplay, 66, strip.top + 41, brand, RGB(235, 248, 255), ARGB(90, 0, 30, 60));
    CHAR t[16], d[48];
    ClockText(t, sizeof(t), d, sizeof(d));
    LONG dw = MAX(FontMeasure(Apxw.FontUi, d), FontMeasure(Apxw.FontDisplay, t)) + 32;
    RECT chip = MakeRect(SW - dw - 24, 22, dw, 60);
    GlassChip(s, chip, 10);
    FontDraw(s, Apxw.FontDisplay, chip.left + 16, chip.top + 30, t, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, chip.left + 16, chip.top + 50, d, RGB(190, 230, 245));
}

static VOID Picture(PSURFACE s, RECT r, int Account, BOOLEAN Hot)
{
    RECT f = InflateRectR(r, 6);
    GdiRoundRect(s, f, 8, ARGB(Hot ? 150 : 90, 255, 255, 255), ARGB(Hot ? 90 : 40, 255, 255, 255));
    GdiRoundFrame(s, f, 8, ARGB(Hot ? 230 : 140, 255, 255, 255));
    GdiDrawImageScaled(s, ShUserPicture(ShAccounts[Account].Picture), r, 255);
}

static VOID CenterText(PSURFACE s, PAPXFONT f, LONG y, PCSTR t, ULONG c)
{
    FontDraw(s, f, SW / 2 - FontMeasure(f, t) / 2, y, t, c);
}

static VOID GlassButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot)
{
    GdiRoundRect(s, r, 4, ARGB(Hot ? 120 : 70, 255, 255, 255), ARGB(Hot ? 70 : 30, 255, 255, 255));
    GdiRoundFrame(s, r, 4, ARGB(Hot ? 220 : 140, 255, 255, 255));
    LONG w = FontMeasure(Apxw.FontUi, Text);
    FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - w / 2, r.top + (r.bottom - r.top) / 2 + 5, Text, RGB(255, 255, 255));
}

static VOID ClassicButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Default, BOOLEAN Hot)
{
    UNREFERENCED_PARAMETER(Hot);
    GdiFillRect(s, r, LStyle == SCREEN_CLASSIC && !BoxMode ? RGB(192, 192, 192) : RGB(212, 208, 200));
    if (Default) { GdiRoundFrame(s, r, 0, RGB(0, 0, 0)); r = InflateRectR(r, -1); }
    if (LStyle == SCREEN_CLASSIC && !BoxMode) SceneBevel(s, r, TRUE); else StyBevel(s, r, TRUE);
    LONG w = FontMeasure(Apxw.FontUi, Text);
    FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - w / 2, r.top + (r.bottom - r.top) / 2 + 5, Text, RGB(0, 0, 0));
}

/* large text, drawn at its real size so it stays sharp (Milestone 26): the clock face (120 px,
   digits and the colon) for "Scale4" 12 and over, the 48 px light face otherwise; both are read
   from \SystemRoot\FONTS the first time, the display font standing in if they can't be */
static PAPXFONT ClockFont, LargeFont;
static BOOLEAN BigFontsTried;
static PAPXFONT BigFont(LONG Scale4)
{
    if (!BigFontsTried) {
        BigFontsTried = TRUE;
        ClockFont = FontLoadFile(L"\\SystemRoot\\FONTS\\APXCLOCK.FNT");
        LargeFont = FontLoadFile(L"\\SystemRoot\\FONTS\\APXLARGE.FNT");
        if (!ClockFont || !LargeFont) DbgPrint("Logon: the large fonts are missing; using the display font\n");
    }
    PAPXFONT f = Scale4 >= 12 ? ClockFont : LargeFont;
    return f ? f : Apxw.FontDisplay;
}
static LONG BigTextWidth(PCSTR t, LONG Scale4) { return FontMeasure(BigFont(Scale4), t); }
static VOID BigText(PSURFACE s, LONG x, LONG y, PCSTR t, LONG Scale4, ULONG Color)
{
    PAPXFONT f = BigFont(Scale4);
    FontDraw(s, f, x, y + f->Ascent, t, Color);
}

/* an account picture in a circle, its edge smoothed (Windows 10 / 11) */
static PSURFACE RoundTmp;
static VOID RoundPicture(PSURFACE s, RECT r, int Account)
{
    LONG d = r.right - r.left;
    if (!RoundTmp || RoundTmp->Width < d || RoundTmp->Height < d) {
        if (RoundTmp) GdiFreeSurface(RoundTmp);
        RoundTmp = GdiCreateSurface(MAX(d, 200), MAX(d, 200));
        if (!RoundTmp) return;
    }
    GdiSetClip(RoundTmp, NULL);
    GdiFillRect(RoundTmp, MakeRect(0, 0, d, d), RGB(200, 200, 200));
    GdiDrawImageScaled(RoundTmp, ShUserPicture(ShAccounts[Account].Picture), MakeRect(0, 0, d, d), 255);
    RECT v;
    if (!IntersectRect(&v, &r, &s->Clip)) return;
    LONG rr = d * d, inner = (d - 3) * (d - 3);           /* in half-pixel units, squared */
    for (LONG py = v.top; py < v.bottom; py++)
        for (LONG px = v.left; px < v.right; px++) {
            LONG dx = 2 * (px - r.left) + 1 - d, dy = 2 * (py - r.top) + 1 - d, q = dx * dx + dy * dy;
            if (q >= rr) continue;
            ULONG a = q <= inner ? 255 : (ULONG)((rr - q) * 255 / MAX(rr - inner, 1));
            ULONG p = s->Bits[py * s->Stride + px], c = RoundTmp->Bits[(py - r.top) * RoundTmp->Stride + (px - r.left)];
            s->Bits[py * s->Stride + px] = 0xFF000000 | ShMix(p, c, a);
        }
}

/* small white glyphs for the corner buttons */
static VOID Ring(PSURFACE s, LONG cx, LONG cy, LONG R, LONG From, LONG Len, ULONG Color)
{
    for (LONG k = 0; k <= Len; k += 8) {
        LONG ang = From + k;
        GdiFillRect(s, MakeRect(cx + R * GdiCos(ang) / 4096 - 1, cy + R * GdiSin(ang) / 4096 - 1, 2, 2), Color);
    }
}
static VOID PowerGlyph(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Restart)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    if (Hot) GdiRoundRect(s, r, Rounded() ? 4 : (r.right - r.left) / 2, ARGB(60, 255, 255, 255), ARGB(60, 255, 255, 255));
    if (Restart) {
        Ring(s, cx, cy, 8, 896 + 64, 860, RGB(255, 255, 255));
        LONG ax = cx + 8 * GdiCos(896 + 64) / 4096, ay = cy + 8 * GdiSin(896 + 64) / 4096;
        GdiFillRect(s, MakeRect(ax - 4, ay - 1, 5, 2), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(ax - 1, ay - 4, 2, 5), RGB(255, 255, 255));
    } else {
        Ring(s, cx, cy, 8, 768 + 90, 1024 - 180, RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(cx - 1, cy - 11, 2, 10), RGB(255, 255, 255));
    }
}

/* the arrow on the go buttons */
static VOID Arrow(PSURFACE s, RECT g, ULONG Color)
{
    LONG cx = (g.left + g.right) / 2, cy = (g.top + g.bottom) / 2;
    GdiFillRect(s, MakeRect(cx - 7, cy - 1, 12, 2), Color);
    for (LONG i = 0; i < 5; i++) {
        GdiFillRect(s, MakeRect(cx + 1 + i, cy - 5 + i, 2, 1), Color);
        GdiFillRect(s, MakeRect(cx + 1 + i, cy + 4 - i, 2, 1), Color);
    }
}

static int Weekday(int y, int m, int d)             /* 0 = Sunday */
{
    static const int t[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[(m - 1) % 12] + d) % 7;
}
static VOID ClockText(PCHAR Time, ULONG TSize, PCHAR Date, ULONG DSize)
{
    static PCSTR const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static PCSTR const months[] = { "January", "February", "March", "April", "May", "June", "July", "August",
                                    "September", "October", "November", "December" };
    TIME_FIELDS n;
    HalQueryRealTimeClock(&n);
    ULONG h12 = n.Hour % 12 ? n.Hour % 12 : 12;
    _snprintf(Time, TSize, "%u:%02u", h12, n.Minute);
    _snprintf(Date, DSize, "%s, %s %u", days[Weekday(n.Year, n.Month, n.Day)], months[(n.Month + 11) % 12], n.Day);
}

/* ---------------------------------------------------- the background (Milestone 40) */
/* Fluent, Metro and Metro 2015 can show a picture or a colour of your own instead of their design
   (Control Panel's Login Screen); the lock screen can show it too */
static LOGON_BACK Back, PreviewBack;
static BOOLEAN BackRead, UsePreview;
static PSURFACE BackPic, BackPicBlur;       /* the picture at SW x SH, and a blurred copy */
static LONG BackW, BackH;
static WCHAR BackPath[260];

static const LOGON_BACK *CurBack(VOID)
{
    if (UsePreview) return &PreviewBack;
    if (!BackRead) { ShGetLogonBack(&Back); BackRead = TRUE; }
    return &Back;
}
VOID LogonReloadBack(VOID) { BackRead = FALSE; }
VOID LogonPreviewBack(const LOGON_BACK *b)
{
    if (b) { PreviewBack = *b; UsePreview = TRUE; }
    else UsePreview = FALSE;
}

/* the picture, decoded once for this size */
static PSURFACE BackPicture(BOOLEAN Blur)
{
    const LOGON_BACK *b = CurBack();
    if (BackW != SW || BackH != SH || wcscmp(BackPath, b->Path)) {
        if (BackPic) GdiFreeSurface(BackPic);
        if (BackPicBlur) GdiFreeSurface(BackPicBlur);
        BackPic = BackPicBlur = NULL;
        BackW = SW; BackH = SH;
        wcsncpy(BackPath, b->Path, ARRAYSIZE(BackPath) - 1);
        BackPath[ARRAYSIZE(BackPath) - 1] = 0;
        if (b->Path[0]) BackPic = ShLoadFillPicture(b->Path, SW, SH);
    }
    if (!BackPic || !Blur) return BackPic;
    if (!BackPicBlur && (BackPicBlur = GdiCreateSurface(SW, SH))) GdiBoxBlur(BackPicBlur, BackPic, 18, 3);
    return BackPicBlur ? BackPicBlur : BackPic;
}

/* the chosen picture or colour behind the accounts; FALSE: draw the screen's own design */
static BOOLEAN CustomBack(PSURFACE s)
{
    const LOGON_BACK *b = CurBack();
    if (!ShLogonBackApplies(LStyle) || b->Kind == LBACK_DESIGN) return FALSE;
    RECT c = s->Clip;
    if (b->Kind == LBACK_COLOR) { GdiFillRect(s, c, b->Color | 0xFF000000); return TRUE; }
    PSURFACE p = BackPicture(b->Blur);
    if (!p) return FALSE;                               /* the picture has gone: the design instead */
    GdiCopySurface(s, p, c);
    GdiFillRect(s, c, ARGB(b->Blur ? 70 : 85, 0, 0, 0));   /* a little darker, so the white names stay clear */
    return TRUE;
}

/* the lock screen of Windows 8 to 11: the wallpaper and the time, Off pixels up */
static VOID PaintCurtain(PSURFACE s, LONG Off)
{
    RECT v, full = MakeRect(0, 0, SW, SH - Off);
    if (!IntersectRect(&v, &full, &s->Clip)) return;
    PSURFACE wp = Apxw.Wallpaper;
    ULONG fill = RGB(10, 40, 90);
    BOOLEAN own = FALSE;                                /* a picture of the login screen's: maybe bright, so a deeper shadow */
    const LOGON_BACK *b = CurBack();                    /* Milestone 40: the login screen's picture or colour, if wanted */
    if (b->Lock && b->Kind == LBACK_PICTURE) { PSURFACE p = BackPicture(FALSE); if (p) { wp = p; own = TRUE; } }
    else if (b->Lock && b->Kind == LBACK_COLOR) { wp = NULL; fill = b->Color | 0xFF000000; }
    for (LONG y = v.top; y < v.bottom; y++) {
        LONG sy = y + Off;
        if (wp && sy < wp->Height && v.right <= wp->Width) memcpy(s->Bits + y * s->Stride + v.left, wp->Bits + sy * wp->Stride + v.left, (SIZE_T)(v.right - v.left) * 4);
        else GdiFillRect(s, MakeRect(v.left, y, v.right - v.left, 1), fill);
    }
    CHAR t[16], d[48];
    ClockText(t, sizeof(t), d, sizeof(d));
    RECT old = s->Clip;
    GdiSetClip(s, &v);
    LONG tw = BigTextWidth(t, 16), dw = BigTextWidth(d, 5);
    if (LStyle == SCREEN_FLUENT) {                          /* the left, half way down, an accent bar beside it */
        LONG x = SW / 12 + 18, y = SH / 2 - 130 - Off;
        GdiSoftGlow(s, x + tw / 2, y + 110, tw / 2 + 90, ARGB(own ? 110 : 50, 0, 0, 0));
        if (own) GdiSoftGlow(s, x + dw / 2, y + 200, dw / 2 + 60, ARGB(90, 0, 0, 0));
        GdiRoundRect(s, MakeRect(x - 22, y + 30, 5, 190), 2, ShColors.Accent, ShColors.Accent);
        BigText(s, x, y, t, 16, RGB(255, 255, 255));
        BigText(s, x + 4, y + 168, d, 5, RGB(235, 238, 245));
    } else if (LStyle == SCREEN_METRO8) {                   /* a flat block of colour in the top right holding the time */
        RECT blk = MakeRect(SW - MAX(tw, dw) - 100, 50 - Off, MAX(tw, dw) + 60, 250);
        GdiFillRect(s, blk, (Metro8Color() & 0xFFFFFF) | 0xE6000000);
        GdiFillRect(s, MakeRect(blk.left, blk.bottom - 6, blk.right - blk.left, 6), ARGB(60, 255, 255, 255));
        BigText(s, blk.left + 30, blk.top + 8, t, 16, RGB(255, 255, 255));
        BigText(s, blk.left + 34, blk.top + 170, d, 5, RGB(235, 245, 255));
    } else {                                                /* Metro 2015: a dark pane in the top left */
        RECT pane = MakeRect(36, 36 - Off, MAX(tw, dw) + 64, 262);
        GdiFillRect(s, pane, ARGB(130, 0, 10, 30));
        GdiFillRect(s, MakeRect(pane.left, pane.top, 4, pane.bottom - pane.top), RGB(80, 170, 255));
        BigText(s, pane.left + 30, pane.top + 12, t, 16, RGB(255, 255, 255));
        BigText(s, pane.left + 34, pane.top + 176, d, 5, RGB(210, 228, 250));
    }
    /* how to go on, on a pill at the bottom */
    PCSTR hint = "Press a key or click to sign in";
    LONG hw = FontMeasure(Apxw.FontUi, hint) + 36;
    RECT pill = MakeRect(SW / 2 - hw / 2, SH - 70 - Off, hw, 30);
    GdiRoundRect(s, pill, LStyle == SCREEN_FLUENT ? 15 : 0, ARGB(110, 0, 0, 0), ARGB(110, 0, 0, 0));
    FontDraw(s, Apxw.FontUi, pill.left + 18, pill.top + 20, hint, RGB(240, 244, 250));
    GdiSetClip(s, &old);
}

/* ---------------------------------------------------- Kid's Toy (Milestone 32: our own, after XP's friendly blue) */
/* the four toy colours the tiles take in turn */
static const ULONG ToyColors[4] = { RGB(255, 150, 40), RGB(80, 190, 70), RGB(150, 100, 230), RGB(40, 170, 230) };

/* a hill: the top of an ellipse centred at Cx, its crest at Top, Rx wide each way, filled to the bottom */
static VOID ToyHill(PSURFACE s, LONG Cx, LONG Top, LONG Rx, ULONG Crest, ULONG Foot)
{
    LONG ry = (SH - Top) * 3 / 4 + 40;
    for (LONG x = MAX(Cx - Rx, 0); x < MIN(Cx + Rx, SW); x++) {
        LONG dx = x - Cx;
        LONGLONG f = (1LL << 24) - (LONGLONG)dx * dx * (1LL << 24) / ((LONGLONG)Rx * Rx);   /* 1 - (dx/rx)^2, in 2^-24ths */
        LONG lo = 0, hi = 4096;                                                           /* sqrt, in 1/4096ths */
        while (lo < hi) { LONG mid = (lo + hi + 1) / 2; if ((LONGLONG)mid * mid <= f) lo = mid; else hi = mid - 1; }
        LONG y = Top + ry - ry * lo / 4096;
        if (y >= SH) continue;
        GdiGradientRect(s, MakeRect(x, y, 1, SH - y), Crest, Foot);
        GdiFillRect(s, MakeRect(x, y, 1, 2), ARGB(90, 255, 255, 255));                  /* a lit edge */
    }
}

static VOID ToySky(PSURFACE s)
{
    /* a clear sky, a sun's glow and a few soft clouds */
    GdiGradientRect(s, MakeRect(0, 0, SW, SH), RGB(58, 128, 228), RGB(140, 196, 250));
    GdiSoftGlow(s, SW * 4 / 5, SH / 6, SW / 4, ARGB(90, 255, 244, 200));
    GdiSoftGlow(s, SW / 6, SH / 5, SW / 9, ARGB(90, 255, 255, 255));
    GdiSoftGlow(s, SW / 6 + SW / 14, SH / 5 + 10, SW / 11, ARGB(80, 255, 255, 255));
    GdiSoftGlow(s, SW * 3 / 5, SH / 9, SW / 12, ARGB(70, 255, 255, 255));
    /* rolling hills, back to front */
    ToyHill(s, SW / 5, SH - SH / 4, SW * 9 / 20, RGB(126, 204, 96), RGB(72, 150, 52));
    ToyHill(s, SW * 4 / 5, SH - SH / 5, SW * 11 / 20, RGB(106, 192, 74), RGB(58, 134, 42));
    ToyHill(s, SW / 2, SH - SH / 9, SW * 3 / 4, RGB(88, 176, 60), RGB(46, 116, 32));
}

/* the shelf along the top: the logo, the name and a little tag (the edition, or "Setup") */
static VOID ToyShelf(PSURFACE s, PCSTR Tag)
{
    GdiRoundRect(s, MakeRect(16, 14, SW - 32, 52), 26, ARGB(110, 255, 255, 255), ARGB(70, 255, 255, 255));
    GdiRoundFrame(s, MakeRect(16, 14, SW - 32, 52), 26, ARGB(160, 255, 255, 255));
    GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(30, 20, 40, 40), 255);
    FontDrawGlow(s, Apxw.FontDisplay, 80, 50, "ApexOS 2003", RGB(255, 255, 255), ARGB(120, 10, 50, 140));
    if (!Tag || !Tag[0] || !strcmp(Tag, "2003")) return;     /* (no "2003" tag after "ApexOS 2003") */
    LONG ex = 88 + FontMeasure(Apxw.FontDisplay, "ApexOS 2003"), ew = FontMeasure(Apxw.FontUiBold, Tag) + 20;
    GdiRoundRect(s, MakeRect(ex, 28, ew, 24), 12, RGB(255, 186, 60), RGB(240, 140, 20));
    FontDraw(s, Apxw.FontUiBold, ex + 10, 45, Tag, RGB(255, 255, 255));
}

static VOID ToyBackground(PSURFACE s)
{
    ToySky(s);
    ToyShelf(s, ShEditionName() + 7);
}

/* the toy box: a big rounded white panel with a coloured lid */
static VOID ToyBox(PSURFACE s, RECT c, PCSTR Title)
{
    GdiRoundRect(s, MakeRect(c.left + 4, c.top + 8, c.right - c.left, c.bottom - c.top), 26, ARGB(60, 10, 40, 100), ARGB(30, 10, 40, 100));
    GdiRoundRect(s, c, 26, ARGB(235, 255, 255, 255), ARGB(225, 236, 244, 255));
    GdiRoundRect(s, MakeRect(c.left, c.top, c.right - c.left, 50), 26, RGB(70, 140, 235), RGB(40, 104, 210));
    GdiFillRect(s, MakeRect(c.left, c.top + 36, c.right - c.left, 14), RGB(40, 104, 210));
    GdiFillRect(s, MakeRect(c.left, c.top + 50, c.right - c.left, 3), RGB(255, 196, 60));
    GdiRoundFrame(s, c, 26, ARGB(200, 255, 255, 255));
    if (Title) FontDraw(s, Apxw.FontDisplay, c.left + 26, c.top + 34, Title, RGB(255, 255, 255));
}

/* a round bubble button */
static VOID ToyBubble(PSURFACE s, RECT b, ULONG Color, BOOLEAN Hot)
{
    LONG r = (b.bottom - b.top) / 2;
    ULONG top = ShMix(Color | 0xFF000000, RGB(255, 255, 255), Hot ? 110 : 70), bot = ShMix(Color | 0xFF000000, RGB(0, 0, 0), 40);
    GdiRoundRect(s, MakeRect(b.left + 1, b.top + 3, b.right - b.left, b.bottom - b.top), r, ARGB(70, 0, 30, 80), ARGB(40, 0, 30, 80));
    GdiRoundRect(s, b, r, top, bot);
    GdiRoundRect(s, MakeRect(b.left + 4, b.top + 2, b.right - b.left - 8, (b.bottom - b.top) / 2 - 2), r, ARGB(120, 255, 255, 255), ARGB(20, 255, 255, 255));
    GdiRoundFrame(s, b, r, RGB(255, 255, 255));
}

/* the three bouncing balls of "please wait" */
static VOID ToyBalls(PSURFACE s, LONG cx, LONG cy)
{
    ULONG t = (ULONG)ShTicks();
    for (LONG i = 0; i < 3; i++) {
        LONG ph = (LONG)((t / 3 + (ULONG)i * 120) % 360);
        LONG up = ph < 180 ? GdiSin(ph * 1024 / 360) * 12 / 4096 : 0;
        RECT b = MakeRect(cx - 34 + i * 26, cy - 8 - up, 16, 16);
        ToyBubble(s, b, ToyColors[i], FALSE);
    }
}

static VOID PaintXp(PSURFACE s)
{
    ToyBackground(s);
    if (Message) {
        PCSTR m = !strcmp(Message, "Welcome") ? "Welcome!" : Message;
        RECT c = MakeRect(SW / 2 - 220, SH / 2 - 90, 440, 170);
        ToyBox(s, c, NULL);
        LONG w = BigTextWidth(m, 7);
        BigText(s, SW / 2 - w / 2, c.top + 64, m, 7, RGB(40, 90, 190));
        ToyBalls(s, SW / 2, c.bottom - 30);
        return;
    }
    RECT c = ToyCard();
    ToyBox(s, c, Mode == LOGON_LOCKED ? "This computer is locked" : "Who's playing today?");
    for (ULONG i = 0; i < ShAccountCount; i++) {
        RECT t = TileRect((int)i);
        BOOLEAN chosen = Chosen == (int)i, hot = Hot == LG_TILE + (int)i || (ListView() && Focus == (int)i);
        ULONG col = ToyColors[i % 4];
        LONG lift = chosen ? 4 : hot ? 2 : 0;
        RECT f = MakeRect(t.left, t.top - lift, TOY_TILE, TOY_TILE);
        GdiRoundRect(s, MakeRect(f.left + 2, t.top + 5, TOY_TILE, TOY_TILE), 18, ARGB(lift ? 80 : 50, 10, 40, 100), ARGB(20, 10, 40, 100));
        GdiRoundRect(s, f, 18, ShMix(col | 0xFF000000, RGB(255, 255, 255), chosen ? 60 : hot ? 110 : 170), ShMix(col | 0xFF000000, RGB(255, 255, 255), chosen ? 20 : 120));
        GdiRoundFrame(s, f, 18, chosen ? (col | 0xFF000000) : RGB(255, 255, 255));
        if (chosen) GdiRoundFrame(s, InflateRectR(f, -1), 17, col | 0xFF000000);
        RECT p = MakeRect(f.left + 22, f.top + 12, 80, 80);
        GdiRoundRect(s, InflateRectR(p, 4), 14, RGB(255, 255, 255), RGB(240, 244, 250));
        GdiDrawImageScaled(s, ShUserPicture(ShAccounts[i].Picture), p, 255);
        LONG nw = FontMeasure(Apxw.FontUiBold, ShAccounts[i].Name);
        FontDrawFit(s, Apxw.FontUiBold, f.left + MAX(6, (TOY_TILE - nw) / 2), f.top + 112, ShAccounts[i].Name,
                    chosen ? RGB(255, 255, 255) : RGB(30, 50, 90), TOY_TILE - 12);
        if (!chosen && Mode != LOGON_WELCOME && (int)i == ShCurrentAccount) {
            RECT tag = MakeRect(f.right - 64, f.top - 8, 70, 20);
            GdiRoundRect(s, tag, 10, RGB(80, 190, 70), RGB(50, 150, 40));
            FontDraw(s, Apxw.FontSmall, tag.left + 9, tag.top + 14, "Logged on", RGB(255, 255, 255));
        }
    }
    if (Chosen >= 0 && Chosen < (int)ShAccountCount) {
        if (ShAccountHasPassword(Chosen)) {
            RECT pr = PwRect();
            GdiRoundRect(s, InflateRectR(pr, 3), 8, RGB(255, 196, 60), RGB(240, 150, 30));
            ShEditPaint(s, pr, &Pw, TRUE, TRUE);
            if (!Pw.Len) FontDraw(s, Apxw.FontSmall, pr.left + 8, pr.top + 19, "Type your password", RGB(150, 150, 150));
        } else {
            LONG mw = FontMeasure(Apxw.FontUi, "Click the arrow to start");
            FontDraw(s, Apxw.FontUi, SW / 2 - mw / 2 - 30, PwRect().top + 20, "Click the arrow to start", RGB(60, 80, 120));
        }
        RECT g = GoRect();
        ToyBubble(s, g, RGB(80, 190, 70), Hot == LG_GO);
        Arrow(s, InflateRectR(g, -3), RGB(255, 255, 255));
        if (Error[0]) { LONG ew = FontMeasure(Apxw.FontSmall, Error); FontDraw(s, Apxw.FontSmall, SW / 2 - ew / 2, c.bottom - 8, Error, RGB(200, 60, 40)); }
    }
    if (Mode == LOGON_WELCOME) {
        RECT r = ShutRect(), b = MakeRect(r.left, r.top + 2, 42, 42);
        ToyBubble(s, b, RGB(240, 90, 50), Hot == LG_SHUTDOWN);
        PowerGlyph(s, InflateRectR(b, -2), FALSE, FALSE);
        FontDrawGlow(s, Apxw.FontUiBold, b.right + 10, b.top + 27, "Turn off ApexOS 2003", RGB(255, 255, 255), ARGB(140, 20, 70, 20));
    }
    PCSTR note = "You can add or change accounts in Control Panel's User Accounts.";
    LONG nw = FontMeasure(Apxw.FontSmall, note);
    FontDrawGlow(s, Apxw.FontSmall, SW - nw - 28, SH - 34, note, RGB(255, 255, 255), ARGB(140, 20, 70, 20));
}

/* ---------------------------------------------------- Windows 8 */
static ULONG Metro8Color(VOID) { return ShMix(ShColors.Accent, RGB(20, 10, 40), 150); }
/* Metro (Milestone 39): the flat colour cut by diagonal bands (scenes.c), the mark and name in the top
   left; the accounts as square tiles, the picture filling each with the name on a band across it */
static VOID PaintMetro8(PSURFACE s)
{
    if (!CustomBack(s)) SceneDrawBack(s, SCENE_METRO, SW, SH, Metro8Color() & 0xFFFFFF);
    GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(40, 36, 36, 36), 255);
    FontDraw(s, Apxw.FontDisplay, 88, 64, "ApexOS 2003", RGB(255, 255, 255));
    if (Message) {
        SceneMetroMarquee(s, SW / 2, SH / 2 - 40, Ms(), RGB(255, 255, 255));
        CenterText(s, Apxw.FontDisplay, SH / 2 + 14, Message, RGB(255, 255, 255));
        return;
    }
    if (ListView()) {
        for (ULONG i = 0; i < ShAccountCount; i++) {
            RECT t = TileRect((int)i);
            BOOLEAN hot = Hot == LG_TILE + (int)i || Focus == (int)i;
            RECT p = MakeRect(t.left, t.top, TILE_W, TILE_W);
            GdiFillRect(s, MakeRect(p.left + 6, p.top + 6, TILE_W, TILE_W), ARGB(50, 0, 0, 0));
            GdiFillRect(s, p, ShMix(Metro8Color(), RGB(255, 255, 255), 40));
            GdiDrawImageScaled(s, ShUserPicture(ShAccounts[i].Picture), InflateRectR(p, -14), 255);
            GdiFillRect(s, MakeRect(p.left, p.bottom - 34, TILE_W, 34), ARGB(170, 0, 0, 0));
            FontDrawFit(s, Apxw.FontUiBold, p.left + 10, p.bottom - 12, ShAccounts[i].Name, RGB(255, 255, 255), TILE_W - 16);
            if (hot) { GdiRoundFrame(s, p, 0, RGB(255, 255, 255)); GdiRoundFrame(s, InflateRectR(p, -1), 0, RGB(255, 255, 255)); }
        }
    } else {
        RECT p = BigPicRect();
        GdiDrawImageScaled(s, ShUserPicture(ShAccounts[Chosen].Picture), p, 255);
        BigText(s, p.right + 18, p.top + 14, ShAccounts[Chosen].Name, 7, RGB(255, 255, 255));
        if (Mode == LOGON_LOCKED) FontDraw(s, Apxw.FontUi, p.right + 22, p.top + 90, "Locked", RGB(220, 220, 235));
        RECT g = GoRect();
        if (ShAccountHasPassword(Chosen)) {
            RECT pw = PwRect();
            GdiFillRect(s, pw, RGB(255, 255, 255));
            GdiRoundFrame(s, pw, 0, RGB(255, 255, 255));
            ShEditPaintBare(s, InflateRectR(pw, -2), &Pw, TRUE, TRUE);
            if (!Pw.Len) FontDraw(s, Apxw.FontUi, pw.left + 8, pw.top + 21, "Password", RGB(130, 130, 130));
            GdiFillRect(s, g, Hot == LG_GO ? RGB(70, 70, 70) : RGB(40, 40, 40));
            Arrow(s, g, RGB(255, 255, 255));
        } else {
            GdiFillRect(s, g, Hot == LG_GO ? ARGB(90, 255, 255, 255) : ARGB(50, 255, 255, 255));
            GdiRoundFrame(s, g, 0, RGB(255, 255, 255));
            LONG w = FontMeasure(Apxw.FontUi, "Sign in");
            FontDraw(s, Apxw.FontUi, (g.left + g.right) / 2 - w / 2, g.top + 21, "Sign in", RGB(255, 255, 255));
        }
        if (Error[0]) FontDrawFit(s, Apxw.FontUi, p.right + 22, PwRect().bottom + 24, Error, RGB(255, 230, 200), 300);
        if (ShowSwitch()) {                                  /* the back arrow, in a circle */
            RECT b = SwitchRect();
            LONG cx = (b.left + b.right) / 2, cy = (b.top + b.bottom) / 2;
            if (Hot == LG_SWITCH) GdiRoundRect(s, b, 20, ARGB(60, 255, 255, 255), ARGB(60, 255, 255, 255));
            Ring(s, cx, cy, 18, 0, 1024, RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(cx - 7, cy - 1, 14, 2), RGB(255, 255, 255));
            for (LONG i = 0; i < 6; i++) { GdiFillRect(s, MakeRect(cx - 7 + i, cy - 1 - i, 2, 1), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(cx - 7 + i, cy + i, 2, 1), RGB(255, 255, 255)); }
        }
    }
}

/* ---------------------------------------------------- Fluent and Metro 2015 (Milestone 39)
   Fluent: the Bloom (scenes.c), the account on a frosted card in the middle, the others as chips
   along the bottom. Metro 2015: the Panes, the accounts listed down a dark pane on the left, the
   one signing in on the right with a square picture. */
static VOID PasswordBox(PSURFACE s, BOOLEAN Round)
{
    RECT g = GoRect(), pw = PwRect(), all = (RECT){ pw.left, pw.top, g.right, g.bottom };
    if (ShAccountHasPassword(Chosen)) {
        if (Round) {
            GdiRoundRect(s, all, 8, RGB(250, 250, 252), RGB(242, 243, 247));
            GdiFillRect(s, MakeRect(all.left + 8, all.bottom - 2, all.right - all.left - 16, 2), ShColors.Accent);
        } else {
            GdiFillRect(s, all, RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(all.left, all.top, 3, all.bottom - all.top), RGB(80, 170, 255));
        }
        ShEditPaintBare(s, InflateRectR(pw, -4), &Pw, TRUE, TRUE);
        if (!Pw.Len) FontDraw(s, Apxw.FontUi, pw.left + 12, pw.top + (pw.bottom - pw.top) / 2 + 5, "Password", RGB(120, 120, 128));
        if (Round) {
            RECT gi = InflateRectR(g, -5);
            GdiRoundRect(s, gi, 6, Hot == LG_GO ? ShColors.Accent : ShMix(ShColors.Accent, RGB(255, 255, 255), 40), ShColors.Accent);
            Arrow(s, g, RGB(255, 255, 255));
        } else {
            GdiFillRect(s, g, Hot == LG_GO ? RGB(60, 150, 240) : RGB(30, 110, 200));
            Arrow(s, g, RGB(255, 255, 255));
        }
    } else {
        GdiRoundRect(s, g, Round ? 8 : 0, Hot == LG_GO ? ARGB(120, 255, 255, 255) : ARGB(70, 255, 255, 255), Hot == LG_GO ? ARGB(100, 255, 255, 255) : ARGB(50, 255, 255, 255));
        GdiRoundFrame(s, g, Round ? 8 : 0, ARGB(140, 255, 255, 255));
        LONG w = FontMeasure(Apxw.FontUi, "Sign in");
        FontDraw(s, Apxw.FontUi, (g.left + g.right) / 2 - w / 2, g.top + (g.bottom - g.top) / 2 + 5, "Sign in", RGB(255, 255, 255));
    }
    if (Error[0]) FontDraw(s, Apxw.FontUi, CX() - FontMeasure(Apxw.FontUi, Error) / 2, g.bottom + 30, Error, RGB(255, 225, 210));
    else if (ShAccountHasPassword(Chosen)) {                      /* "Sign-in options", a link under the box */
        RECT o = OptionsRect();
        ULONG col = Hot == LG_OPTIONS ? RGB(255, 255, 255) : RGB(215, 222, 236);
        FontDraw(s, Apxw.FontUi, o.left, o.top + 16, "Sign-in options", col);
        if (Hot == LG_OPTIONS) GdiFillRect(s, MakeRect(o.left, o.top + 19, o.right - o.left, 1), col);
    }
}

static VOID PaintFluent(PSURFACE s)
{
    if (!CustomBack(s)) SceneDrawBack(s, SCENE_FLUENT, SW, SH, ShColors.Accent & 0xFFFFFF);
    if (Message) {
        SceneFluentTracer(s, SW / 2, SH / 2 - 44, 40, Ms(), RGB(255, 255, 255), TRUE);
        CenterText(s, Apxw.FontDisplay, SH / 2 + 22, Message, RGB(255, 255, 255));
        return;
    }
    if (Chosen >= 0) {
        RECT p = BigPicRect();
        RECT card = MakeRect(SW / 2 - 190, p.top - 34, 380, 340);
        GdiRoundRect(s, MakeRect(card.left, card.top + 6, card.right - card.left, card.bottom - card.top), 18, ARGB(40, 0, 0, 0), ARGB(40, 0, 0, 0));
        GdiRoundRect(s, card, 18, ARGB(64, 255, 255, 255), ARGB(30, 255, 255, 255));
        GdiRoundFrame(s, card, 18, ARGB(70, 255, 255, 255));
        GdiSoftGlow(s, SW / 2, (p.top + p.bottom) / 2, 92, (ShColors.Accent & 0xFFFFFF) | 0x50000000);
        RoundPicture(s, p, Chosen);
        CenterText(s, Apxw.FontDisplay, p.bottom + 40, ShAccounts[Chosen].Name, RGB(255, 255, 255));
        if (Mode == LOGON_LOCKED) CenterText(s, Apxw.FontUi, p.bottom + 62, "Locked", RGB(225, 230, 240));
        PasswordBox(s, TRUE);
    }
    if (ShAccountCount > 1)
        for (ULONG i = 0; i < ShAccountCount; i++) {
            RECT t = TileRect((int)i);
            BOOLEAN sel = Chosen == (int)i, hot = Hot == LG_TILE + (int)i;
            GdiRoundRect(s, t, 25, ARGB(sel ? 90 : hot ? 70 : 40, 255, 255, 255), ARGB(sel ? 70 : hot ? 50 : 24, 255, 255, 255));
            if (sel) GdiRoundFrame(s, t, 25, ARGB(160, 255, 255, 255));
            RoundPicture(s, MakeRect(t.left + 6, t.top + 6, 38, 38), (int)i);
            FontDrawFit(s, Apxw.FontUi, t.left + 54, t.top + 30, ShAccounts[i].Name, RGB(255, 255, 255), t.right - t.left - 64);
        }
}

static VOID PaintMetro10(PSURFACE s)
{
    if (!CustomBack(s)) SceneDrawBack(s, SCENE_METRO10, SW, SH, 0);
    if (Message) {
        SceneMetro10Beam(s, SW / 2, SH / 2 - 36, 240, Ms());
        CenterText(s, Apxw.FontDisplay, SH / 2 + 14, Message, RGB(255, 255, 255));
        return;
    }
    /* the pane, and the accounts down it */
    GdiFillRect(s, MakeRect(0, 0, M10_SIDE, SH), ARGB(130, 0, 6, 22));
    GdiFillRect(s, MakeRect(M10_SIDE - 1, 0, 1, SH), ARGB(70, 140, 200, 255));
    GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(18, 26, 28, 28), 255);
    FontDraw(s, Apxw.FontUiBold, 56, 46, "ApexOS 2003", RGB(235, 242, 252));
    FontDraw(s, Apxw.FontSmall, 18, 84, "ACCOUNTS", RGB(130, 170, 220));
    for (ULONG i = 0; i < ShAccountCount; i++) {
        RECT t = TileRect((int)i);
        BOOLEAN sel = Chosen == (int)i, hot = Hot == LG_TILE + (int)i;
        if (sel || hot) GdiFillRect(s, t, ARGB(sel ? 70 : 40, 120, 190, 255));
        if (sel) GdiFillRect(s, MakeRect(t.left, t.top, 3, t.bottom - t.top), RGB(80, 170, 255));
        GdiDrawImageScaled(s, ShUserPicture(ShAccounts[i].Picture), MakeRect(t.left + 10, t.top + 7, 40, 40), 255);
        FontDrawFit(s, Apxw.FontUi, t.left + 62, t.top + 24, ShAccounts[i].Name, RGB(255, 255, 255), t.right - t.left - 70);
        FontDraw(s, Apxw.FontSmall, t.left + 62, t.top + 42, ShAccounts[i].Admin ? "Administrator" : "Standard user", RGB(150, 180, 215));
    }
    if (Chosen >= 0) {
        RECT p = BigPicRect();
        GdiFillRect(s, MakeRect(p.left + 8, p.top + 8, p.right - p.left, p.bottom - p.top), ARGB(70, 0, 0, 0));
        GdiDrawImageScaled(s, ShUserPicture(ShAccounts[Chosen].Picture), p, 255);
        GdiRoundFrame(s, InflateRectR(p, 1), 0, ARGB(120, 170, 220, 255));
        LONG nw = FontMeasure(Apxw.FontDisplay, ShAccounts[Chosen].Name);
        FontDraw(s, Apxw.FontDisplay, CX() - nw / 2, p.bottom + 42, ShAccounts[Chosen].Name, RGB(255, 255, 255));
        if (Mode == LOGON_LOCKED) FontDraw(s, Apxw.FontUi, CX() - FontMeasure(Apxw.FontUi, "Locked") / 2, p.bottom + 64, "Locked", RGB(190, 210, 240));
        PasswordBox(s, FALSE);
    }
}

/* the dialog: a navy title bar, the ApexOS banner, then the fields (or a message) */

/* Apex99's banner, across the top of the log-on box and the shutting-down window: the Apex mark,
   ApexSoft Apex99, the navy rule under them (Windows 2000's way) */
static RECT Y2kBanner(PSURFACE s, RECT b, LONG Top)
{
    RECT bn = MakeRect(b.left + 3, Top, b.right - b.left - 6, 72);
    GdiGradientRect(s, bn, RGB(255, 255, 255), RGB(226, 232, 242));
    PAPXIMAGE logo = Apxw.Logo ? Apxw.Logo : Apxw.Orb;
    GdiDrawImageScaled(s, logo, MakeRect(bn.left + 22, bn.top + 10, 52, 52), 255);
    FontDraw(s, Apxw.FontUiBold, bn.left + 88, bn.top + 22, "ApexSoft", RGB(70, 90, 140));
    FontDraw(s, Apxw.FontDisplay, bn.left + 86, bn.top + 54, "ApexOS 2003", RGB(10, 36, 106));
    GdiFillRect(s, MakeRect(bn.left, bn.bottom - 3, bn.right - bn.left, 3), RGB(10, 36, 106));
    return bn;
}

/* a Windows 2000 window: grey, raised, its title bar navy into sky blue */
static RECT Y2kWindow(PSURFACE s, RECT b, PCSTR Title)
{
    GdiFillRect(s, MakeRect(b.left + 4, b.top + 4, b.right - b.left, b.bottom - b.top), ARGB(70, 0, 0, 0));
    GdiFillRect(s, b, RGB(212, 208, 200));
    StyBevel(s, b, TRUE);
    RECT t = MakeRect(b.left + 3, b.top + 3, b.right - b.left - 6, 20);
    if (SH_PALETTED(SH_DEPTH)) GdiFillRect(s, t, RGB(10, 36, 106));     /* no gradients in 256 colours or fewer */
    else for (LONG x = 0; x < t.right - t.left; x++)
        GdiFillRect(s, MakeRect(t.left + x, t.top, 1, 20), ShMix(RGB(10, 36, 106), RGB(166, 202, 240), (ULONG)(x * 255 / (t.right - t.left))));
    FontDraw(s, Apxw.FontUiBold, t.left + 6, t.top + 15, Title, RGB(255, 255, 255));
    return t;
}

/* Apex99: behind the Log On box and the shutting-down window, the desktop itself (like Apex97's, a window on it) */
static VOID DeskBack(PSURFACE s)
{
    if (Apxw.Wallpaper) GdiStretchSurface(s, MakeRect(0, 0, SW, SH), Apxw.Wallpaper, MakeRect(0, 0, Apxw.Wallpaper->Width, Apxw.Wallpaper->Height), 0);
    else GdiFillRect(s, MakeRect(0, 0, SW, SH), BOX_BACK);
}

static VOID PaintBox(PSURFACE s)
{
    DeskBack(s);
    RECT b = BoxRect();
    if (Message) b = MakeRect(SW / 2 - 170, SH / 2 - 60, 340, 120);
    GdiFillRect(s, MakeRect(b.left + 4, b.top + 4, b.right - b.left, b.bottom - b.top), ARGB(70, 0, 0, 0));
    GdiFillRect(s, b, RGB(212, 208, 200));
    StyBevel(s, b, TRUE);
    /* title bar: navy into blue, left to right, like Windows 2000 */
    RECT t = MakeRect(b.left + 3, b.top + 3, b.right - b.left - 6, 20);
    if (SH_PALETTED(SH_DEPTH)) GdiFillRect(s, t, RGB(10, 36, 106));     /* no gradients in 256 colours or fewer */
    else for (LONG x = 0; x < t.right - t.left; x++)
        GdiFillRect(s, MakeRect(t.left + x, t.top, 1, 20), ShMix(RGB(10, 36, 106), RGB(166, 202, 240), (ULONG)(x * 255 / (t.right - t.left))));
    PCSTR title = Message ? "ApexOS 2003" : Mode == LOGON_LOCKED ? "Unlock Computer" : "Log On to ApexOS 2003";
    FontDraw(s, Apxw.FontUiBold, t.left + 6, t.top + 15, title, RGB(255, 255, 255));
    if (Message) {
        /* Windows 2000's wording */
        PCSTR m = !strcmp(Message, "Welcome") ? "Applying your personal settings..." : !strcmp(Message, "Logging off...") ? "Saving your settings..." : Message;
        LONG w = FontMeasure(Apxw.FontUi, m);
        FontDraw(s, Apxw.FontUi, (b.left + b.right) / 2 - w / 2, b.top + 72, m, RGB(0, 0, 0));
        return;
    }
    RECT bn = Y2kBanner(s, b, t.bottom);
    LONG y = bn.bottom + 18;
    if (Mode == LOGON_LOCKED) {
        CHAR m[160];
        _snprintf(m, sizeof(m), "This computer is in use and has been locked. Only %s or an administrator can unlock it.",
                  ShCurrentAccount >= 0 ? ShAccounts[ShCurrentAccount].Name : "its user");
        FontDrawFit(s, Apxw.FontUi, b.left + 18, y + 4, m, RGB(0, 0, 0), b.right - b.left - 36);
        y += 28;
    }
    for (int id = LB_USER; id <= LB_PW; id++) {
        RECT f = BoxField(id);
        FontDraw(s, Apxw.FontUi, b.left + 24, f.top + 16, id == LB_USER ? "User name:" : "Password:", RGB(0, 0, 0));
        GdiFillRect(s, f, RGB(255, 255, 255));
        StyBevel(s, f, FALSE);
        RECT in = InflateRectR(f, -2);
        ShEditPaint(s, in, id == LB_USER ? &BoxUser : &BoxPw, BoxFocus == id, BoxFocus == id);
    }
    if (Error[0]) FontDrawFit(s, Apxw.FontUi, b.left + 24, BoxField(LB_PW).bottom + 22, Error, RGB(170, 0, 0), b.right - b.left - 48);
    ClassicButton(s, BoxButton(LB_OK), "OK", TRUE, Hot == LB_OK);
    ClassicButton(s, BoxButton(LB_CANCEL), "Cancel", FALSE, Hot == LB_CANCEL);
    ClassicButton(s, BoxButton(LB_SHUTDOWN), Mode == LOGON_LOCKED ? "Log Off..." : "Shut Down...", FALSE, Hot == LB_SHUTDOWN);
}

/* ---------------------------------------------------- Classic (Milestone 39): the 9x era in ApexOS's own way */
/* the sidebar: a striped panel of the four ApexOS colours behind the pixel mark */
static VOID ClassicSidebar(PSURFACE s, RECT r)
{
    for (LONG y = r.top; y < r.bottom; y++)
        GdiFillRect(s, MakeRect(r.left, y, r.right - r.left, 1), ShMix(RGB(16, 40, 96), RGB(20, 130, 150), (ULONG)((y - r.top) * 255 / MAX(r.bottom - r.top, 1))));
    SceneClassicStripe(s, MakeRect(r.left, r.bottom - 14, r.right - r.left, 10), 0);
    ScenePixelImage(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, (r.left + r.right) / 2 - 48, r.top + 22, 24, 4);
    PAPXFONT f = Apxw.FontUiBold;
    LONG w = ScenePixelWidth(f, "ApexOS 2003", 2);
    ScenePixelText(s, f, (r.left + r.right) / 2 - w / 2, r.top + 130, "ApexOS 2003", 2, RGB(255, 255, 255), RGB(0, 0, 40));
    PCSTR ed = ShEditionName() + 7;
    FontDraw(s, Apxw.FontSmall, (r.left + r.right) / 2 - FontMeasure(Apxw.FontSmall, ed) / 2, r.top + 186, ed, RGB(250, 215, 100));
}

static VOID PaintClassic(PSURFACE s)
{
    SceneDrawBack(s, SCENE_CLASSIC, SW, SH, 0);
    if (Message) {
        RECT b = MakeRect(SW / 2 - 190, SH / 2 - 60, 380, 120);
        RECT in = SceneClassicPanel(s, b, "ApexOS 2003");
        PCSTR m = !strcmp(Message, "Welcome") ? "Getting your desktop ready..." : !strcmp(Message, "Logging off...") ? "Saving your settings..." : Message;
        SceneHourglass(s, in.left + 22, in.top + 22, 3, Ms());
        FontDraw(s, Apxw.FontUi, in.left + 72, in.top + 44, m, RGB(0, 0, 0));
        return;
    }
    RECT d = ClassicDlg();
    RECT in = SceneClassicPanel(s, d, Mode == LOGON_LOCKED ? "Computer Locked" : "Welcome to ApexOS 2003");
    RECT side = MakeRect(in.left + 8, in.top + 8, CL_SIDE, in.bottom - in.top - 60);
    GdiFillRect(s, side, RGB(0, 0, 0));
    ClassicSidebar(s, InflateRectR(side, -1));
    SceneBevel(s, InflateRectR(side, 1), FALSE);
    LONG x = side.right + 14;
    FontDraw(s, Apxw.FontUiBold, x, in.top + 24, Mode == LOGON_LOCKED ? "This computer is locked." : "Who's there?", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, x, in.top + 42, Mode == LOGON_LOCKED ? "Type the password to unlock it." : "Pick your name, then type your password.", RGB(0, 0, 0));
    /* the accounts: rows in a sunken white list */
    RECT l = ClassicList();
    GdiFillRect(s, l, RGB(255, 255, 255));
    SceneBevel(s, l, FALSE);
    for (ULONG i = 0; i < ShAccountCount && i < 6; i++) {
        RECT t = TileRect((int)i);
        BOOLEAN sel = Chosen == (int)i;
        if (sel) GdiFillRect(s, t, RGB(16, 40, 120));
        else if (Hot == LG_TILE + (int)i) GdiFillRect(s, t, RGB(222, 230, 240));
        GdiDrawImageScaled(s, ShUserPicture(ShAccounts[i].Picture), MakeRect(t.left + 4, t.top + 3, 24, 24), 255);
        FontDrawFit(s, Apxw.FontUi, t.left + 36, t.top + 20, ShAccounts[i].Name, sel ? RGB(255, 255, 255) : RGB(0, 0, 0), t.right - t.left - 140);
        PCSTR kind = ShAccounts[i].Admin ? "Administrator" : "User";
        FontDraw(s, Apxw.FontSmall, t.right - 8 - FontMeasure(Apxw.FontSmall, kind), t.top + 19, kind, sel ? RGB(200, 215, 240) : RGB(100, 100, 100));
    }
    /* the password */
    RECT pw = PwRect();
    FontDraw(s, Apxw.FontUi, l.left, pw.top + 16, "Password:", RGB(0, 0, 0));
    BOOLEAN needs = Chosen >= 0 && ShAccountHasPassword(Chosen);
    GdiFillRect(s, pw, needs ? RGB(255, 255, 255) : RGB(192, 192, 192));
    SceneBevel(s, pw, FALSE);
    if (needs) ShEditPaint(s, InflateRectR(pw, -2), &Pw, TRUE, TRUE);
    else FontDraw(s, Apxw.FontUi, pw.left + 6, pw.top + 16, "(none needed)", RGB(110, 110, 110));
    if (Error[0]) FontDrawFit(s, Apxw.FontUi, l.left, pw.bottom + 18, Error, RGB(170, 0, 0), d.right - l.left - 20);
    /* the buttons */
    GdiFillRect(s, MakeRect(d.left + 10, d.bottom - 52, d.right - d.left - 20, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(d.left + 10, d.bottom - 51, d.right - d.left - 20, 1), RGB(255, 255, 255));
    ClassicButton(s, GoRect(), "OK", TRUE, Hot == LG_GO);
    if (Mode == LOGON_WELCOME) {
        ClassicButton(s, RestartRect(), "Restart", FALSE, Hot == LG_RESTART);
        ClassicButton(s, ShutRect(), "Shut Down", FALSE, Hot == LG_SHUTDOWN);
    }
}

static VOID LogonPaintScreen(PSURFACE s, LONG W, LONG H);
/* Family Controls' "not now" (LogonRefuse): over whichever screen, until a click or a key */
static CHAR Refuse[200];
static ULONGLONG RefuseAt;
VOID LogonRefuse(PCSTR Why)
{
    strncpy(Refuse, Why, sizeof(Refuse) - 1);
    RefuseAt = ShTicks();
    ShPlaySound(SND_EXCLAIM);
    ShInvalidate(MakeRect(0, 0, SW, SH));
}
VOID LogonPaint(PSURFACE s, LONG W, LONG H)
{
    LogonPaintScreen(s, W, H);
    if (!Refuse[0]) return;
    LONG bw = MIN(560, W - 40), bh = 150;
    RECT b = MakeRect(W / 2 - bw / 2, H / 2 - bh / 2, bw, bh);
    GdiFillRect(s, MakeRect(0, 0, W, H), ARGB(110, 0, 0, 0));
    GdiRoundRect(s, b, 10, RGB(250, 251, 253), RGB(236, 240, 246));
    GdiRoundFrame(s, b, 10, RGB(150, 160, 176));
    GdiDrawImageScaled(s, ShIcons.Users, MakeRect(b.left + 20, b.top + 22, 40, 40), 255);
    FontDraw(s, Apxw.FontUiBold, b.left + 76, b.top + 36, "Family Controls", RGB(20, 40, 80));
    ShDrawWrapped(s, Apxw.FontUi, b.left + 76, b.top + 62, bw - 96, Refuse, RGB(30, 36, 48), 4);
    FontDraw(s, Apxw.FontSmall, b.left + 76, b.bottom - 16, "Click anywhere or press a key to go back.", RGB(100, 110, 125));
}

static VOID LogonPaintScreen(PSURFACE s, LONG W, LONG H)
{
    SW = W; SH = H;
    if (BoxMode) { PaintBox(s); return; }
    if (LStyle == SCREEN_CLASSIC) { PaintClassic(s); return; }
    if (LStyle != SCREEN_AERO) {
        LONG off = 0;
        if (Curtain && LiftStart) {                         /* the lock screen going up, quick then settling */
            ULONG t = (ULONG)(ShTicks() - LiftStart);
            if (t >= LIFT_MS) { Curtain = FALSE; LiftStart = 0; }
            else { ULONG u = 256 - t * 256 / LIFT_MS; off = SH - (LONG)((ULONGLONG)SH * u * u * u / (256 * 256 * 256)); }
        }
        if (!Curtain || off) {
            if (LStyle == SCREEN_XP) PaintXp(s);
            else if (LStyle == SCREEN_METRO8) PaintMetro8(s);
            else if (LStyle == SCREEN_FLUENT) PaintFluent(s);
            else PaintMetro10(s);
            if (Modern() && Mode == LOGON_WELCOME && !Message) {
                PowerGlyph(s, RestartRect(), Hot == LG_RESTART, TRUE);
                PowerGlyph(s, ShutRect(), Hot == LG_SHUTDOWN, FALSE);
            }
        }
        if (Curtain) PaintCurtain(s, off);
        return;
    }
    Background(s);
    if (Message) {                                          /* the sphere, the words, the comet when busy */
        ULONG pulse = (ULONG)((GdiSin((LONG)(Ms() % 3000) * 1024 / 3000) + 4096) * 255 / 8192);
        SceneAeroSphere(s, SW / 2, SH / 2 - 100, 52, Apxw.Logo ? Apxw.Logo : Apxw.OrbBig, 255, pulse);
        LONG tw = FontMeasure(Apxw.FontDisplay, Message);
        FontDrawGlow(s, Apxw.FontDisplay, SW / 2 - tw / 2, SH / 2 + 8, Message, RGB(255, 255, 255), ARGB(90, 0, 30, 60));
        if (Busy) SceneAeroComet(s, MakeRect(SW / 2 - 110, SH / 2 + 34, 220, 9), Ms());
        return;
    }
    if (ListView() && ShAccountCount) {
        RECT first = TileRect(0), last = TileRect((int)ShAccountCount - 1);
        RECT panel = { first.left - 34, first.top - 64, last.right + 34, first.bottom + 26 };
        GdiRoundRect(s, panel, 16, ARGB(60, 150, 215, 255), ARGB(26, 40, 120, 180));
        GdiRoundRect(s, MakeRect(panel.left + 2, panel.top + 1, panel.right - panel.left - 4, 40), 15, ARGB(55, 255, 255, 255), ARGB(0, 255, 255, 255));
        GdiRoundFrame(s, panel, 16, ARGB(110, 190, 235, 255));
        CenterText(s, Apxw.FontUi, panel.top + 30, Mode == LOGON_SWITCH ? "Pick who wants to use the computer" : "Who's using ApexOS 2003?", RGB(225, 242, 252));
        for (ULONG i = 0; i < ShAccountCount; i++) {
            RECT t = TileRect((int)i);
            BOOLEAN hot = Hot == LG_TILE + (int)i || Focus == (int)i;
            if (hot) GdiRoundRect(s, t, 10, ARGB(50, 160, 230, 255), ARGB(20, 160, 230, 255));
            Picture(s, MakeRect(t.left + 27, t.top + 12, 96, 96), (int)i, hot);
            LONG w = FontMeasure(Apxw.FontUiBold, ShAccounts[i].Name);
            FontDrawFit(s, Apxw.FontUiBold, t.left + MAX(4, (TILE_W - w) / 2), t.top + 138, ShAccounts[i].Name, RGB(255, 255, 255), TILE_W - 8);
            PCSTR sub = (int)i == ShCurrentAccount && Mode != LOGON_WELCOME ? "Signed in" : ShAccounts[i].Admin ? "Administrator" : "Standard user";
            w = FontMeasure(Apxw.FontSmall, sub);
            FontDraw(s, Apxw.FontSmall, t.left + (TILE_W - w) / 2, t.top + 158, sub, RGB(160, 220, 235));
        }
    } else if (Chosen >= 0) {
        RECT panel = MakeRect(SW / 2 - 200, SH / 2 - 204, 400, ShowSwitch() ? 380 : 330);
        GdiRoundRect(s, panel, 16, ARGB(60, 150, 215, 255), ARGB(26, 40, 120, 180));
        GdiRoundRect(s, MakeRect(panel.left + 2, panel.top + 1, panel.right - panel.left - 4, 50), 15, ARGB(55, 255, 255, 255), ARGB(0, 255, 255, 255));
        GdiRoundFrame(s, panel, 16, ARGB(110, 190, 235, 255));
        Picture(s, BigPicRect(), Chosen, Hot == LG_PIC);
        CenterText(s, Apxw.FontDisplay, SH / 2 + 2, ShAccounts[Chosen].Name, RGB(255, 255, 255));
        if (Mode == LOGON_LOCKED) CenterText(s, Apxw.FontUi, SH / 2 + 26, "Locked", RGB(170, 220, 235));
        if (ShAccountHasPassword(Chosen)) {
            RECT p = PwRect();
            ShEditPaint(s, p, &Pw, TRUE, TRUE);
            if (!Pw.Len) FontDraw(s, Apxw.FontUi, p.left + 8, p.top + 20, "Password", RGB(140, 144, 152));
        }
        RECT g = GoRect();
        BOOLEAN gh = Hot == LG_GO;
        GdiRoundRect(s, g, 15, gh ? RGB(90, 230, 220) : RGB(30, 180, 180), gh ? RGB(20, 140, 160) : RGB(8, 100, 120));
        GdiRoundRect(s, MakeRect(g.left + 3, g.top + 2, g.right - g.left - 6, (g.bottom - g.top) / 2), 12, ARGB(120, 255, 255, 255), ARGB(10, 255, 255, 255));
        GdiRoundFrame(s, g, 15, ARGB(200, 220, 255, 255));
        Arrow(s, g, RGB(255, 255, 255));
        if (Error[0]) CenterText(s, Apxw.FontUi, SH / 2 + 100, Error, RGB(255, 200, 190));
        if (ShowSwitch()) GlassButton(s, SwitchRect(), "Switch User", Hot == LG_SWITCH);
    }
    if (Mode == LOGON_WELCOME)                              /* restart and shut down: glass buttons in the strip */
        for (int k = 0; k < 2; k++) {
            RECT b = k ? RestartRect() : ShutRect();
            BOOLEAN hot = Hot == (k ? LG_RESTART : LG_SHUTDOWN);
            LONG r = (b.right - b.left) / 2;
            GdiRoundRect(s, b, r, hot ? RGB(80, 200, 230) : RGB(30, 120, 160), hot ? RGB(10, 90, 130) : RGB(6, 50, 80));
            GdiRoundRect(s, MakeRect(b.left + 4, b.top + 2, b.right - b.left - 8, (b.bottom - b.top) / 2), r - 3, ARGB(110, 255, 255, 255), ARGB(5, 255, 255, 255));
            GdiRoundFrame(s, b, r, ARGB(170, 190, 235, 255));
            PowerGlyph(s, b, FALSE, k == 1);
        }
}

/* ------------------------------------------------------------ input */
static int HitTest(LONG x, LONG y)
{
    RECT r;
    if (Message || Curtain) return 0;
    if (BoxMode) {
        for (int id = LB_USER; id <= LB_PW; id++) { r = BoxField(id); if (PtInRect(&r, x, y)) return id; }
        for (int id = LB_OK; id <= LB_SHUTDOWN; id++) { r = BoxButton(id); if (PtInRect(&r, x, y)) return id; }
        return 0;
    }
    if (Mode == LOGON_WELCOME) {
        r = RestartRect(); if (PtInRect(&r, x, y)) return LG_RESTART;
        r = ShutRect(); if (PtInRect(&r, x, y)) return LG_SHUTDOWN;
    }
    if (!ListView()) {
        r = BigPicRect(); if (PtInRect(&r, x, y)) return LG_PIC;
        r = GoRect(); if (PtInRect(&r, x, y)) return LG_GO;
        if (ShAccountHasPassword(Chosen)) { r = PwRect(); if (PtInRect(&r, x, y)) return LG_PW; }
        if (Rounded() && ShAccountHasPassword(Chosen) && !Error[0]) { r = OptionsRect(); if (PtInRect(&r, x, y)) return LG_OPTIONS; }
        if (ShowSwitch()) { r = SwitchRect(); if (PtInRect(&r, x, y)) return LG_SWITCH; }
    }
    if (ListView() || (ListAlways() && (LStyle == SCREEN_XP || ShAccountCount > 1)))
        for (ULONG i = 0; i < ShAccountCount; i++) { r = TileRect((int)i); if (PtInRect(&r, x, y)) return LG_TILE + (int)i; }
    return 0;
}

static VOID Redraw(VOID) { ShInvalidate(MakeRect(0, 0, SW, SH)); }

static VOID Choose(int i)
{
    Chosen = i;
    Error[0] = 0;
    ShEditSet(&Pw, "", FALSE);
    Pw.Password = TRUE;
    Redraw();
}

static VOID Submit(VOID)
{
    if (Chosen < 0) return;
    if (!ShCheckPassword(Chosen, Pw.Text)) {
        strcpy(Error, "The password is incorrect. Try again.");
        ShEditSet(&Pw, "", FALSE);
        ShPlaySound(SND_CRITICAL);
        Redraw();
        return;
    }
    int who = Chosen;
    ShEditSet(&Pw, "", FALSE);
    ShLogonFinished(who);
}

/* the box: the account by its name, then its password, like Windows 2000 */
static VOID BoxSubmit(VOID)
{
    int who = -1;
    for (ULONG i = 0; i < ShAccountCount; i++) if (!_stricmp(ShAccounts[i].Name, BoxUser.Text)) who = (int)i;
    if (Mode == LOGON_LOCKED && who != ShCurrentAccount && (who < 0 || !ShAccounts[who].Admin)) who = -1;
    if (who < 0 || !ShCheckPassword(who, BoxPw.Text)) {
        strcpy(Error, "ApexOS 2003 couldn't log you on. Check your user name and password, and type them again.");
        ShEditSet(&BoxPw, "", FALSE);
        BoxPw.Password = TRUE;
        BoxFocus = who < 0 ? LB_USER : LB_PW;
        ShPlaySound(SND_CRITICAL);
        Redraw();
        return;
    }
    if (Mode == LOGON_LOCKED && who != ShCurrentAccount) who = ShCurrentAccount;     /* an administrator unlocks it */
    ShEditSet(&BoxPw, "", FALSE);
    BoxPw.Password = TRUE;
    Error[0] = 0;
    ShLogonFinished(who);
}

static VOID BackToList(VOID)
{
    Focus = Chosen >= 0 ? Chosen : 0;
    Chosen = -1;
    Error[0] = 0;
    Redraw();
}

VOID LogonBegin(ULONG M, LONG W, LONG H)
{
    Mode = M;
    SW = W; SH = H;
    Message = NULL;
    Hot = 0;
    Error[0] = 0;
    ShEditSet(&Pw, "", FALSE);
    Pw.Password = TRUE;
    Chosen = -1;
    Focus = ShCurrentAccount >= 0 ? ShCurrentAccount : 0;
    if (M == LOGON_LOCKED && ShCurrentAccount >= 0) Chosen = ShCurrentAccount;
    else if (ShAccountCount == 1) Chosen = 0;            /* one account: straight to its password */
    BoxMode = ShLogonBoxStyle();        /* ApexOS 2003: the Welcome screen, or the Log On box when chosen */
    LStyle = ShLoginScreenStyle();
    LogonReloadBack();                                  /* Control Panel may have changed it */
    if ((Rounded() || LStyle == SCREEN_CLASSIC) && Chosen < 0 && ShAccountCount) Chosen = Focus < (int)ShAccountCount ? Focus : 0;   /* Windows 10/11, Classic: the last user */
    Curtain = Modern() && !BoxMode && (M == LOGON_WELCOME || M == LOGON_LOCKED);
    LiftStart = 0;
    if (BoxMode) {
        /* the last user's name is filled in, like Windows 2000 */
        int last = ShCurrentAccount >= 0 ? ShCurrentAccount : 0;
        ShEditSet(&BoxUser, ShAccountCount ? ShAccounts[last].Name : "", FALSE);
        ShEditSet(&BoxPw, "", FALSE);
        BoxPw.Password = TRUE;
        BoxFocus = BoxUser.Len ? LB_PW : LB_USER;
    }
    Redraw();
}

VOID LogonSetMessage(PCSTR Text) { Message = Text; Redraw(); }

/* the Control Panel's preview: either style as it would look now, without touching the real screen's state */
static BOOLEAN PreviewLock;
VOID LogonPreviewLock(BOOLEAN On) { PreviewLock = On; }     /* Milestone 40: the preview shows the lock screen */
VOID LogonPaintPreview(PSURFACE s, LONG W, LONG H, BOOLEAN Box, ULONG Style)
{
    ULONG style = LStyle;
    BOOLEAN curtain = Curtain;
    ULONGLONG lift = LiftStart;
    LStyle = MIN(Style, SCREEN_STYLES - 1u);
    Curtain = PreviewLock && !Box && Modern();
    LiftStart = 0;
    LONG sw = SW, sh = SH;
    ULONG mode = Mode;
    int chosen = Chosen, hot = Hot, focus = BoxFocus;
    PCSTR msg = Message;
    BOOLEAN box = BoxMode;
    SH_EDIT user = BoxUser, pw = BoxPw;
    CHAR err[sizeof(Error)];
    strcpy(err, Error);
    Mode = LOGON_WELCOME;
    Chosen = ShAccountCount == 1 || ((Rounded() || LStyle == SCREEN_CLASSIC) && ShAccountCount) ? 0 : -1;
    Hot = 0;
    Message = NULL;
    Error[0] = 0;
    BoxMode = Box;
    ShEditSet(&BoxUser, ShAccountCount ? ShAccounts[ShCurrentAccount >= 0 ? ShCurrentAccount : 0].Name : "Administrator", FALSE);
    ShEditSet(&BoxPw, "", FALSE);
    BoxFocus = LB_PW;
    GdiSetClip(s, NULL);
    LogonPaint(s, W, H);
    SW = sw; SH = sh; Mode = mode; Chosen = chosen; Hot = hot; Message = msg; BoxMode = box;
    BoxUser = user; BoxPw = pw; BoxFocus = focus;
    LStyle = style; Curtain = curtain; LiftStart = lift;
    strcpy(Error, err);
}

/* the lock screen's clock ticks over, or it's going up */
BOOLEAN LogonNeedsFrame(VOID)
{
    static ULONGLONG last;
    if (Refuse[0] && ShTicks() - RefuseAt > 8000) { Refuse[0] = 0; return TRUE; }
    if (LiftStart) return TRUE;
    if (Curtain && ShTicks() - last >= 1000) { last = ShTicks(); return TRUE; }
    return FALSE;
}
VOID LogonSetBusy(BOOLEAN B) { Busy = B; Redraw(); }

RECT LogonSpinnerRect(VOID)
{
    switch (LStyle) {
    case SCREEN_XP: return MakeRect(SW / 2 - 44, SH / 2 + 24, 88, 36);      /* Kid's Toy: the bouncing balls */
    case SCREEN_CLASSIC: return MakeRect(SW / 2 - 190, SH / 2 - 60, 380, 120);
    case SCREEN_METRO8: return MakeRect(SW / 2 - 60, SH / 2 - 56, 120, 30);
    case SCREEN_METRO10: return MakeRect(SW / 2 - 140, SH / 2 - 50, 280, 30);
    case SCREEN_FLUENT: return MakeRect(SW / 2 - 34, SH / 2 - 78, 68, 68);
    default: return MakeRect(SW / 2 - 140, SH / 2 - 210, 280, 260);        /* Aero: the sphere and the comet */
    }
}

VOID LogonMouse(LONG x, LONG y, BOOLEAN Down)
{
    if (Refuse[0]) { if (Down) { Refuse[0] = 0; Redraw(); } return; }
    if (Curtain) {                                         /* a click sends the lock screen up */
        if (Down && !LiftStart && !Message) { LiftStart = ShTicks(); Redraw(); }
        return;
    }
    int h = HitTest(x, y);
    if (h != Hot) { Hot = h; Redraw(); }
    if (!Down) return;
    if (BoxMode) {
        switch (h) {
        case LB_USER: case LB_PW: BoxFocus = h; ShEditClick(h == LB_USER ? &BoxUser : &BoxPw, InflateRectR(BoxField(h), -2), x); Redraw(); break;
        case LB_OK: BoxSubmit(); break;
        case LB_CANCEL: ShEditSet(&BoxPw, "", FALSE); BoxPw.Password = TRUE; Error[0] = 0; BoxFocus = LB_PW; Redraw(); break;
        case LB_SHUTDOWN:
            if (Mode == LOGON_LOCKED) ShLogonPower(SM_CMD_LOGOFF);
            else ShLogonPower(SM_CMD_SHUTDOWN);
            break;
        }
        return;
    }
    if (h >= LG_TILE) {
        int i = h - LG_TILE;
        if (i == Chosen) return;
        if (!ShAccountHasPassword(i)) ShLogonFinished(i);
        else Choose(i);
        return;
    }
    switch (h) {
    case LG_PIC: case LG_GO:
        Submit();
        break;
    case LG_PW: ShEditClick(&Pw, PwRect(), x); Redraw(); break;
    case LG_OPTIONS: strcpy(Error, "This account signs in with its password."); Redraw(); break;
    case LG_SWITCH: if (Mode == LOGON_LOCKED) Mode = LOGON_SWITCH; BackToList(); break;
    case LG_RESTART: ShLogonPower(SM_CMD_RESTART); break;
    case LG_SHUTDOWN: ShLogonPower(SM_CMD_SHUTDOWN); break;
    }
}

VOID LogonKey(PKEY_EVENT k)
{
    if (Refuse[0]) { if (!k->Up) { Refuse[0] = 0; Redraw(); } return; }
    if (Message) return;
    if (Curtain) { if (!LiftStart) { LiftStart = ShTicks(); Redraw(); } return; }
    if (BoxMode) {
        if (k->Code == 0x1C) { BoxSubmit(); return; }
        if (k->Code == 0x0F && !k->E0) { BoxFocus = BoxFocus == LB_USER ? LB_PW : LB_USER; Redraw(); return; }
        if (k->Code == 0x01 && !k->E0) { ShEditSet(&BoxPw, "", FALSE); BoxPw.Password = TRUE; Error[0] = 0; Redraw(); return; }
        if (Mode == LOGON_LOCKED && BoxFocus == LB_USER && k->Ch) return;
        if (ShEditKey(BoxFocus == LB_USER ? &BoxUser : &BoxPw, k)) { Error[0] = 0; Redraw(); }
        return;
    }
    if (ListView()) {
        int n = (int)ShAccountCount;
        if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D || k->Code == 0x48 || k->Code == 0x50)) {
            Focus = (Focus + (k->Code == 0x4D || k->Code == 0x50 ? 1 : -1) + n) % n;
            Redraw();
        }
        else if (k->Code == 0x1C && Focus < n) {
            if (!ShAccountHasPassword(Focus)) ShLogonFinished(Focus);
            else Choose(Focus);
        }
        return;
    }
    if (k->Code == 0x1C) { Submit(); return; }
    if (k->Code == 0x01 && !k->E0) {
        if (ShowSwitch()) { if (Mode == LOGON_LOCKED) Mode = LOGON_SWITCH; BackToList(); }
        return;
    }
    if (ShAccountHasPassword(Chosen) && ShEditKey(&Pw, k)) { Error[0] = 0; Redraw(); }
}

/* ------------------------------------------------------------ the shutdown screens (Milestone 27)
   Each era's look, in ApexOS's words: Windows 11's blurred picture and turning arc, Windows 10's
   blue and Windows 8's colour with the chasing dots, Windows 7's Welcome picture and its ring,
   XP's two-tone blue, and the 9x screen with the logo on a sky. */
PCSTR const ShExitStyleNames[EXIT_STYLES + 1] = {
    "Fluent", "Metro", "Metro 2015", "Aero", "Kid's Toy", "Classic", "Match the theme",
};
ULONG ShExitStyle = EXIT_MATCH;

ULONG ShEffectiveExitStyle(VOID)
{
    if (ShEffectiveEdition() == ED_SERVER) return EXIT_CLASSIC;
    if (ShExitStyle < EXIT_STYLES) return ShExitStyle;
    switch (ShStyle) {
    case STYLE_FLUENT:  return EXIT_FLUENT;
    case STYLE_METRO:   return EXIT_METRO10;
    case STYLE_LUNA:    return EXIT_XP;
    case STYLE_CLASSIC: return EXIT_CLASSIC;
    default:            return EXIT_AERO;
    }
}

RECT LogonExitSpinnerRect(LONG W, LONG H, ULONG Style)
{
    switch (Style) {
    case EXIT_FLUENT: return MakeRect(W / 2 - 40, H / 2 - 90, 80, 80);
    case EXIT_METRO8: return MakeRect(W / 2 - 60, H / 2 - 56, 120, 30);
    case EXIT_METRO10: return MakeRect(W / 2 - 140, H / 2 - 44, 280, 30);
    case EXIT_AERO: return MakeRect(W / 2 - 150, H / 2 - 220, 300, 290);
    case EXIT_CLASSIC: return MakeRect(W / 2 - 210, H / 2 - 100, 420, 200);
    default: return MakeRect(0, 0, 0, 0);
    }
}

/* the shutdown screens (Milestone 39): each family's scene, with its own way of saying "wait" */
VOID LogonPaintExit(PSURFACE s, LONG W, LONG H, ULONG Style, BOOLEAN Restart)
{
    SW = W; SH = H;
    GdiSetClip(s, NULL);
    PCSTR modern = Restart ? "Restarting" : "Shutting down";
    switch (Style) {
    case EXIT_FLUENT:
        SceneDrawBack(s, SCENE_FLUENT, W, H, ShColors.Accent & 0xFFFFFF);
        GdiFillRect(s, MakeRect(0, 0, W, H), ARGB(70, 0, 0, 0));
        SceneFluentTracer(s, W / 2, H / 2 - 50, 44, Ms(), RGB(255, 255, 255), TRUE);
        CenterText(s, Apxw.FontDisplay, H / 2 + 24, modern, RGB(255, 255, 255));
        break;
    case EXIT_METRO8:
        SceneDrawBack(s, SCENE_METRO, W, H, Metro8Color() & 0xFFFFFF);
        SceneMetroMarquee(s, W / 2, H / 2 - 40, Ms(), RGB(255, 255, 255));
        CenterText(s, Apxw.FontDisplay, H / 2 + 16, modern, RGB(255, 255, 255));
        break;
    case EXIT_METRO10:
        SceneDrawBack(s, SCENE_METRO10, W, H, 0);
        GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(W / 2 - 30, H / 2 - 130, 60, 60), 255);
        SceneMetro10Beam(s, W / 2, H / 2 - 30, 240, Ms());
        CenterText(s, Apxw.FontDisplay, H / 2 + 24, modern, RGB(255, 255, 255));
        break;
    case EXIT_AERO: {
        Background(s);
        ULONG pulse = (ULONG)((GdiSin((LONG)(Ms() % 3000) * 1024 / 3000) + 4096) * 255 / 8192);
        SceneAeroSphere(s, W / 2, H / 2 - 100, 54, Apxw.Logo ? Apxw.Logo : Apxw.OrbBig, 255, pulse);
        PCSTR t = Restart ? "Restarting..." : "Shutting down...";
        LONG tw = FontMeasure(Apxw.FontDisplay, t);
        FontDrawGlow(s, Apxw.FontDisplay, W / 2 - tw / 2, H / 2 + 8, t, RGB(255, 255, 255), ARGB(90, 0, 20, 60));
        SceneAeroComet(s, MakeRect(W / 2 - 110, H / 2 + 34, 220, 9), Ms());
        break;
    }
    case EXIT_CLASSIC: {                /* Apex99: the desktop, and a window with the banner */
        DeskBack(s);
        RECT b = MakeRect(W / 2 - 210, H / 2 - 100, 420, 200);
        RECT t = Y2kWindow(s, b, Restart ? "Restarting ApexOS 2003" : "Shutting Down ApexOS 2003");
        RECT bn = Y2kBanner(s, b, t.bottom);
        PCSTR m = Restart ? "Please wait while ApexOS 2003 restarts..." : "Please wait while ApexOS 2003 shuts down...";
        LONG mw = FontMeasure(Apxw.FontUi, m);
        FontDraw(s, Apxw.FontUi, (b.left + b.right) / 2 - mw / 2, bn.bottom + 30, m, RGB(0, 0, 0));
        SceneClassicBlocks(s, MakeRect(b.left + 60, b.bottom - 44, b.right - b.left - 120, 20), Ms(), RGB(16, 48, 160));
        break;
    }
    case EXIT_XP: {                                           /* Kid's Toy: the toy box, packing up */
        ToyBackground(s);
        RECT c = MakeRect(W / 2 - 230, H / 2 - 100, 460, 190);
        ToyBox(s, c, Restart ? "Be right back!" : "See you soon!");
        PCSTR t = Restart ? "ApexOS 2003 is restarting..." : "ApexOS 2003 is shutting down...";
        LONG tw = FontMeasure(Apxw.FontUiBold, t);
        FontDraw(s, Apxw.FontUiBold, W / 2 - tw / 2, c.top + 96, t, RGB(40, 70, 130));
        ToyBalls(s, W / 2, c.bottom - 40);
        break;
    }
    }
}

/* ---------------------------------------------------- Apex99's Shut Down window (Apex97's, with the banner)
 * Start > Shut Down... (or Alt+F4 on the desktop): the screen behind is greyed out with a fine checkerboard, as
 * Apex97 did, and a window asks what the computer should do - Log off, Shut down or Restart - with OK, Cancel
 * and Help. */
static SHWINDOW ShutWin;
static PSURFACE ShutSnap;
/* ApexOS 2003 (Kid's Toy): XP's Turn Off Computer and Log Off boxes, as toy boxes like the Welcome screen's.
   The screen behind slowly loses its colour: the desktop, the taskbar and every window going grey. */
static BOOLEAN ShutXp;                      /* the XP boxes (Kid's Toy), not Apex99's window */
static BOOLEAN ShutLogOff;                  /* the Log Off box, not Turn Off Computer */
static PSURFACE ShutGrey, ShutMix;
static ULONGLONG ShutStart;
static ULONG ShutFade;                      /* 0 (in colour) .. 256 (grey) */
#define SHUT_FADE_MS 2200
enum { SX_STANDBY = EL_FIRST + 20, SX_OFF, SX_RESTART, SX_CANCEL, SX_SWITCH, SX_LOGOFF };
static RECT XpBox(RECT c) { return MakeRect((c.left + c.right) / 2 - 190, (c.top + c.bottom) / 2 - 110, 380, 220); }
static RECT XpBtn(RECT c, int Id)
{
    RECT b = XpBox(c);
    if (Id == SX_CANCEL) return MakeRect(b.right - 104, b.bottom - 42, 84, 26);
    int n = ShutLogOff ? 2 : 3, i = ShutLogOff ? Id - SX_SWITCH : Id - SX_STANDBY;
    LONG gap = (b.right - b.left) / (n + 1);
    return MakeRect(b.left + gap * (i + 1) - 24, b.top + 78, 48, 48);
}
static int ShutChoice = 1;                  /* 0 log off, 1 shut down, 2 restart */
enum { SD_OPT = EL_FIRST, SD_OK = EL_FIRST + 8, SD_CANCEL, SD_HELP };

static RECT ShutBox(RECT c) { return MakeRect((c.left + c.right) / 2 - 200, (c.top + c.bottom) / 2 - 150, 400, 300); }
static RECT ShutOpt(RECT c, int i) { RECT b = ShutBox(c); return MakeRect(b.left + 74, b.top + 3 + 20 + 72 + 40 + i * 24, 300, 20); }
static RECT ShutBtn(RECT c, int Id) { RECT b = ShutBox(c); return MakeRect(b.right - 12 - (SD_HELP - Id + 1) * 81 + 6, b.bottom - 34, 75, 23); }
static PCSTR ShutText(int i)
{
    static CHAR b[96];
    if (i == 0) { _snprintf(b, sizeof(b), "Log off %s", ShUserName[0] ? ShUserName : "Administrator"); return b; }
    return i == 1 ? "Shut down" : "Restart";
}

static VOID XpShutPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    /* the screen behind, as far as it has gone grey */
    if (ShutSnap && ShutGrey && ShutMix) {
        if (ShutFade >= 256) GdiBlit(s, c.left, c.top, ShutGrey);
        else { GdiCrossfade(ShutMix, ShutSnap, ShutGrey, ShutFade); GdiBlit(s, c.left, c.top, ShutMix); }
    } else GdiFillRect(s, c, RGB(90, 90, 90));
    RECT b = XpBox(c);
    ToyBox(s, b, ShutLogOff ? "Log Off ApexOS 2003" : "Turn off computer");
    GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(b.right - 52, b.top + 9, 32, 32), 255);
    int first = ShutLogOff ? SX_SWITCH : SX_STANDBY, last = ShutLogOff ? SX_LOGOFF : SX_RESTART;
    static const ULONG cols[6] = { RGB(250, 190, 50), RGB(236, 84, 48), RGB(76, 176, 64), 0, RGB(76, 176, 64), RGB(250, 160, 40) };
    static PCSTR const names[6] = { "Stand By", "Turn Off", "Restart", NULL, "Switch User", "Log Off" };
    for (int id = first; id <= last; id++) {
        RECT r = XpBtn(c, id);
        BOOLEAN hot = w->Hot == id;
        ToyBubble(s, r, cols[id - SX_STANDBY], hot || w->Pressed == id);
        LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        switch (id) {
        case SX_STANDBY:                                    /* a moon */
            GdiRoundRect(s, MakeRect(cx - 10, cy - 10, 20, 20), 10, RGB(255, 255, 255), RGB(255, 255, 255));
            GdiRoundRect(s, MakeRect(cx - 4, cy - 14, 20, 20), 10, ShMix(cols[0] | 0xFF000000, RGB(255, 255, 255), hot ? 110 : 70), ShMix(cols[0] | 0xFF000000, RGB(0, 0, 0), 20));
            break;
        case SX_OFF: PowerGlyph(s, InflateRectR(r, -10), FALSE, FALSE); break;
        case SX_RESTART: PowerGlyph(s, InflateRectR(r, -10), FALSE, TRUE); break;
        case SX_SWITCH:                                     /* two people */
            for (int k = 0; k < 2; k++) {
                LONG px = cx - 9 + k * 10, py = cy - 9 + k * 3;
                GdiRoundRect(s, MakeRect(px, py, 9, 9), 4, RGB(255, 255, 255), RGB(255, 255, 255));
                GdiRoundRect(s, MakeRect(px - 3, py + 10, 15, 9), 5, RGB(255, 255, 255), RGB(235, 240, 250));
            }
            break;
        case SX_LOGOFF:                                     /* a key */
            GdiRoundFrame(s, MakeRect(cx - 12, cy - 6, 12, 12), 6, RGB(255, 255, 255));
            GdiRoundFrame(s, MakeRect(cx - 11, cy - 5, 10, 10), 5, RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(cx - 1, cy - 1, 13, 3), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(cx + 6, cy + 2, 3, 5), RGB(255, 255, 255));
            break;
        }
        LONG tw = FontMeasure(Apxw.FontUiBold, names[id - SX_STANDBY]);
        FontDraw(s, Apxw.FontUiBold, cx - tw / 2, r.bottom + 22, names[id - SX_STANDBY], RGB(30, 60, 120));
    }
    RECT cn = XpBtn(c, SX_CANCEL);
    GdiRoundRect(s, cn, 6, w->Hot == SX_CANCEL ? RGB(255, 255, 255) : RGB(246, 248, 252), w->Pressed == SX_CANCEL ? RGB(200, 212, 235) : RGB(214, 224, 242));
    GdiRoundFrame(s, cn, 6, RGB(60, 110, 200));
    LONG cw = FontMeasure(Apxw.FontUi, "Cancel");
    FontDraw(s, Apxw.FontUi, (cn.left + cn.right) / 2 - cw / 2, cn.top + 18, "Cancel", RGB(20, 40, 90));
}

static VOID ShutPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (ShutXp) { XpShutPaint(w, s, c); return; }
    if (ShutSnap) GdiBlit(s, c.left, c.top, ShutSnap);
    else GdiFillRect(s, c, RGB(64, 64, 64));
    RECT b = ShutBox(c);
    RECT t = Y2kWindow(s, b, "Shut Down ApexOS 2003");
    RECT bn = Y2kBanner(s, b, t.bottom);
    if (ShIcons.Pc) GdiDrawImageScaled(s, ShIcons.Pc, MakeRect(b.left + 22, bn.bottom + 14, 32, 32), 255);
    FontDraw(s, Apxw.FontUi, b.left + 74, bn.bottom + 26, "What do you want the computer to do?", RGB(0, 0, 0));
    for (int i = 0; i < 3; i++) {
        RECT o = ShutOpt(c, i);
        RECT rb = MakeRect(o.left, o.top + 3, 12, 12);                                   /* a round option button */
        GdiRoundRect(s, rb, 6, RGB(128, 128, 128), RGB(255, 255, 255));
        GdiRoundRect(s, InflateRectR(rb, -1), 5, RGB(64, 64, 64), RGB(212, 208, 200));
        GdiRoundRect(s, InflateRectR(rb, -2), 4, RGB(255, 255, 255), RGB(255, 255, 255));
        if (ShutChoice == i) GdiRoundRect(s, MakeRect(o.left + 4, o.top + 7, 4, 4), 2, RGB(0, 0, 0), RGB(0, 0, 0));
        FontDraw(s, Apxw.FontUi, o.left + 20, o.top + 14, ShutText(i), RGB(0, 0, 0));
    }
    static PCSTR const desc[3] = { "Ends your session, leaving the computer running on full power.",
                                   "Ends your session and shuts down ApexOS 2003 so you can turn off the power.",
                                   "Ends your session, shuts down ApexOS 2003, and starts ApexOS 2003 again." };
    ShDrawWrapped(s, Apxw.FontUi, b.left + 74, ShutOpt(c, 2).bottom + 20, b.right - b.left - 90, desc[ShutChoice], RGB(0, 0, 0), 2);
    Cl99Button(s, ShutBtn(c, SD_OK), "OK", w->Pressed == SD_OK, TRUE, TRUE);
    Cl99Button(s, ShutBtn(c, SD_CANCEL), "Cancel", w->Pressed == SD_CANCEL, FALSE, TRUE);
    Cl99Button(s, ShutBtn(c, SD_HELP), "Help", w->Pressed == SD_HELP, FALSE, TRUE);
}

static int ShutHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (ShutXp) {
        for (int id = SX_STANDBY; id <= SX_LOGOFF; id++) {
            if (id != SX_CANCEL && (ShutLogOff ? id < SX_SWITCH : id > SX_RESTART)) continue;
            r = XpBtn(c, id);
            if (PtInRect(&r, x, y)) return id;
        }
        return EL_FIRST + 7;
    }
    for (int i = 0; i < 3; i++) { r = ShutOpt(c, i); if (PtInRect(&r, x, y)) return SD_OPT + i; }
    for (int id = SD_OK; id <= SD_HELP; id++) { r = ShutBtn(c, id); if (PtInRect(&r, x, y)) return id; }
    return EL_FIRST + 7;                        /* the greyed screen: nothing, but it's ours */
}

static VOID ShutFree(VOID)
{
    if (ShutSnap) { GdiFreeSurface(ShutSnap); ShutSnap = NULL; }
    if (ShutGrey) { GdiFreeSurface(ShutGrey); ShutGrey = NULL; }
    if (ShutMix) { GdiFreeSurface(ShutMix); ShutMix = NULL; }
}
static VOID ShutClose(VOID)
{
    ShSetFullScreen(&ShutWin, FALSE);
    ShCloseWindow(&ShutWin);
    ShutFree();
}

static VOID ShutGo(VOID)
{
    int c = ShutChoice;
    ShutClose();
    ShPowerCommand(c == 0 ? SM_CMD_LOGOFF : c == 1 ? SM_CMD_SHUTDOWN : SM_CMD_RESTART);
}

static VOID ShutClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    static PCSTR const ok[] = { "OK" };
    if (ShutXp) {
        int cmd = id == SX_STANDBY ? SM_CMD_LOCK : id == SX_OFF ? SM_CMD_SHUTDOWN : id == SX_RESTART ? SM_CMD_RESTART
                : id == SX_SWITCH ? SM_CMD_SWITCH : id == SX_LOGOFF ? SM_CMD_LOGOFF : 0;
        if (id == SX_CANCEL) { ShutClose(); return; }
        if (cmd) { ShutClose(); ShPowerCommand(cmd); }
        return;
    }
    if (id >= SD_OPT && id < SD_OPT + 3) { ShutChoice = id - SD_OPT; if (Dbl) { ShutGo(); return; } }
    else if (id == SD_OK) { ShutGo(); return; }
    else if (id == SD_CANCEL) { ShutClose(); return; }
    else if (id == SD_HELP)
        ShMessageBox(w, "Shut Down ApexOS 2003", "Log off ends your session; the next person can log on.\n\nShut down closes your programs and "
                     "ApexOS 2003, so you can turn the power off.\n\nRestart does the same, then starts ApexOS 2003 again.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    ShInvalidateWindow(w);
}

static VOID ShutKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (ShutXp) {                                   /* XP's letters: S(tand By), U (Turn Off), R(estart); Esc */
        if (k->Code == 0x01 && !k->E0) ShutClose();
        else if (!ShutLogOff && k->Code == 0x1F) ShutClick(w, SX_STANDBY, 0, 0, FALSE);
        else if (!ShutLogOff && (k->Code == 0x16 || k->Code == 0x1C)) ShutClick(w, SX_OFF, 0, 0, FALSE);
        else if (!ShutLogOff && k->Code == 0x13) ShutClick(w, SX_RESTART, 0, 0, FALSE);
        else if (ShutLogOff && k->Code == 0x11) ShutClick(w, SX_SWITCH, 0, 0, FALSE);
        else if (ShutLogOff && (k->Code == 0x26 || k->Code == 0x1C)) ShutClick(w, SX_LOGOFF, 0, 0, FALSE);
        return;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { ShutChoice = (ShutChoice + (k->Code == 0x50 ? 1 : 2)) % 3; ShInvalidateWindow(w); }
    else if (k->Code == 0x1C) ShutGo();
    else if (k->Code == 0x01 && !k->E0) ShutClose();
}

static BOOLEAN ShutQueryClose(PSHWINDOW w) { ShSetFullScreen(w, FALSE); ShutFree(); return TRUE; }

/* the grey creeping in */
static VOID ShutTick(PSHWINDOW w)
{
    if (!ShutXp || ShutFade >= 256) return;
    ULONGLONG el = ShTicks() - ShutStart;
    ULONG f = el >= SHUT_FADE_MS ? 256 : (ULONG)(el * 256 / SHUT_FADE_MS);
    if (f != ShutFade) { ShutFade = f; ShInvalidateWindow(w); }
}

static VOID OpenShut(BOOLEAN LogOff);
VOID ShLogOffDialog(VOID) { OpenShut(TRUE); }
VOID ShShutDownDialog(VOID) { OpenShut(FALSE); }
static VOID OpenShut(BOOLEAN LogOff)
{
    if (ShutWin.Open) { ShBringToFront(&ShutWin); return; }
    LONG W = Apxw.Width, H = Apxw.Height;
    ShutXp = ShStyle == STYLE_LUNA;
    ShutLogOff = LogOff && ShutXp;
    if (LogOff && !ShutXp) { ShPowerCommand(SM_CMD_LOGOFF); return; }
    if (ShutXp) {                                   /* the screen as it is, and a grey copy of it to fade to */
        ShutFree();
        ShutSnap = GdiCreateSurface(W, H);
        ShutGrey = GdiCreateSurface(W, H);
        ShutMix = GdiCreateSurface(W, H);
        if (ShutSnap && ShutGrey && ShutMix) {
            GdiCopySurface(ShutSnap, Apxw.Back, MakeRect(0, 0, W, H));
            LONG n = ShutSnap->Width * ShutSnap->Height;
            for (LONG i = 0; i < n; i++) {
                ULONG p = ShutSnap->Bits[i];
                ULONG l = (((p >> 16) & 255) * 30 + ((p >> 8) & 255) * 59 + (p & 255) * 11) / 100;
                ShutGrey->Bits[i] = 0xFF000000 | (l << 16) | (l << 8) | l;
            }
        }
        ShutFade = 0;
        ShutStart = ShTicks();
    }
    /* the screen as it is, greyed out: every other pixel black, like Apex97's */
    if (!ShutXp) {
    if (ShutSnap) GdiFreeSurface(ShutSnap);
    ShutSnap = GdiCreateSurface(W, H);
    }
    if (!ShutXp && ShutSnap) {
        GdiCopySurface(ShutSnap, Apxw.Back, MakeRect(0, 0, W, H));
        for (LONG y = 0; y < H; y++) {
            PULONG row = ShutSnap->Bits + y * ShutSnap->Stride;
            for (LONG x = y & 1; x < W; x += 2) row[x] = 0xFF000000;
        }
    }
    SHWINDOW *t = &ShutWin;
    t->Title = ShutLogOff ? "Log Off ApexOS 2003" : ShutXp ? "Turn off computer" : "Shut Down ApexOS 2003";
    t->Rect = MakeRect(0, 0, W, H);
    t->Frameless = TRUE;
    t->FixedSize = TRUE;
    t->Dialog = TRUE;
    t->Quiet = TRUE;
    t->Paint = ShutPaint;
    t->HitTest = ShutHit;
    t->Click = ShutClick;
    t->Key = ShutKey;
    t->QueryClose = ShutQueryClose;
    t->Tick = ShutTick;
    static BOOLEAN registered;
    if (!registered) { ShRegisterWindow(t); registered = TRUE; }
    ShutChoice = 1;
    ShOpenWindow(t);
    ShSetFullScreen(t, TRUE);                   /* over the taskbar too: it greys with the rest */
    ShBringToFront(t);
    ShInvalidateWindow(t);
}

/* ---------------------------------------------------- the Kid's Toy pieces, for Setup and the OOBE (ApexOS 2003) */
const ULONG ShToyColors[4] = { RGB(255, 150, 40), RGB(80, 190, 70), RGB(150, 100, 230), RGB(40, 170, 230) };
VOID ShToyScene(PSURFACE s, LONG Width, LONG Height, PCSTR Tag)
{
    LONG ow = SW, oh = SH;
    SW = Width;
    SH = Height;
    ToySky(s);
    if (Tag) ToyShelf(s, Tag);
    SW = ow;
    SH = oh;
}
VOID ShToyBox(PSURFACE s, RECT c, PCSTR Title) { ToyBox(s, c, Title); }
VOID ShToyBubble(PSURFACE s, RECT b, ULONG Color, BOOLEAN Hot) { ToyBubble(s, b, Color, Hot); }
VOID ShToyBalls(PSURFACE s, LONG Cx, LONG Cy) { ToyBalls(s, Cx, Cy); }
