/*
 * solitaire.c - Klondike Solitaire, as Windows has played it since 3.0:
 * seven piles, four foundations, Draw One or Draw Three, Windows' standard
 * scoring, drag and drop, double-click to send a card home, one Undo, and
 * the bouncing-cards finale when you win. The cards are drawn here: pips for
 * 2-10 and a framed letter for the court cards.
 * Milestone 24: Standard, Vegas or no scoring, timed games, six card backs,
 * Hint (H), many levels of Undo, and the options kept in solitaire.ini.
 */
#include "shell.h"

SHWINDOW SolitaireWindow;

#define BAR_H    22
#define STATUS_H 22
#define CW       71
#define CH       96
#define GAP      11
#define DOWN_DY  6
#define UP_DY    20
#define MAXPILE  20

typedef struct { UCHAR Card; BOOLEAN Up; } SLOT;
typedef struct {
    SLOT Pile[7][MAXPILE];
    UCHAR PileN[7];
    UCHAR Stock[52], StockN;
    UCHAR Waste[52], WasteN;
    UCHAR Found[4][13], FoundN[4];
    LONG Score;
    ULONG Moves;
    UCHAR Recycles;                             /* times the waste went back to the stock */
} GAME;

#define UNDO_MAX 64
static GAME G, UndoStack[UNDO_MAX];
static ULONG UndoN;
static BOOLEAN CanUndo, DrawThree, Won;
static ULONG Seed;
enum { SC_STANDARD, SC_VEGAS, SC_NONE };
static int Scoring, BackStyle;
static BOOLEAN Timed = TRUE, SettingsLoaded, Started;
static ULONG Seconds;
static ULONGLONG LastSecond;
static RECT HintFrom, HintTo;                   /* gold frames for a moment after Hint */
static ULONGLONG HintUntil;
static PCSTR HintText;
static PCSTR const BackNames[] = { "Blue lattice", "Red weave", "Green checks", "Night sky", "Sunset", "ApexOS 2003 logo" };
#define BACKS 6

/* where cards come from: SRC_WASTE, SRC_FOUND+f, SRC_PILE+col */
enum { SRC_NONE, SRC_STOCK, SRC_WASTE, SRC_FOUND, SRC_PILE = 10 };
enum { SO_MENU = EL_FIRST, SO_STOCK = 20, SO_WASTE, SO_FOUND, SO_PILE = 100, SO_FELT = 400 };
enum { CMD_DEAL = 1, CMD_UNDO, CMD_DRAW1, CMD_DRAW3, CMD_EXIT, CMD_ABOUT, CMD_HINT, CMD_STANDARD, CMD_VEGAS, CMD_NOSCORE,
       CMD_TIMED, CMD_HOWTO, CMD_BACK = 50 };
#define MENUS 3

/* dragging */
static BOOLEAN Dragging, DragMoved;
static int DragSrc, DragIndex, DragCount;
static UCHAR DragCards[MAXPILE];
static LONG DragX, DragY, GrabDX, GrabDY;

/* the finale */
static PSURFACE Trail;
static struct { LONG X, Y, VX, VY; int Card; BOOLEAN Live; } Bouncer;
static int NextFound, NextRank = 12;

static PAPXIMAGE SuitBig[4], SuitSmall[4], SuitMid[4];

static int Suit(int c) { return c / 13; }
static int Rank(int c) { return c % 13; }               /* 0 = ace ... 12 = king */
static BOOLEAN Red(int c) { return Suit(c) == 1 || Suit(c) == 2; }

/* ------------------------------------------------------------ suit pictures */
/* inside test in a 0..S box (S = 64 units), integer maths only */
static BOOLEAN InSuit(int suit, LONG x, LONG y)
{
    #define CIRC(cx, cy, r) (((x) - (cx)) * ((x) - (cx)) + ((y) - (cy)) * ((y) - (cy)) <= (r) * (r))
    switch (suit) {
    case 1: { LONG dx = x > 32 ? x - 32 : 32 - x, dy = y > 32 ? y - 32 : 32 - y; return dx * 32 + dy * 24 <= 24 * 32; }   /* diamond */
    case 2:                                                                                                    /* heart */
        if (CIRC(20, 22, 15) || CIRC(44, 22, 15)) return TRUE;
        return y >= 22 && y <= 60 && (x - 32 >= 0 ? x - 32 : 32 - x) * 38 <= (60 - y) * 29;
    case 3:                                                                                                    /* spade */
        if (CIRC(20, 38, 13) || CIRC(44, 38, 13)) return TRUE;
        if (y <= 38 && y >= 2 && (x - 32 >= 0 ? x - 32 : 32 - x) * 36 <= (y - 2) * 25) return TRUE;
        return y >= 36 && y <= 62 && (x - 32 >= 0 ? x - 32 : 32 - x) * 26 <= (y - 36) * 10 + 26 * 2;
    default:                                                                                                   /* club */
        if (CIRC(32, 17, 13) || CIRC(18, 37, 13) || CIRC(46, 37, 13)) return TRUE;
        if (x >= 28 && x <= 36 && y >= 20 && y <= 46) return TRUE;
        return y >= 44 && y <= 62 && (x - 32 >= 0 ? x - 32 : 32 - x) * 18 <= (y - 44) * 10 + 18 * 2;
    }
    #undef CIRC
}

static PAPXIMAGE MakeSuit(int suit, LONG Size)
{
    PAPXIMAGE img = ExAllocatePoolZero(NonPagedPool, sizeof(APXIMAGE), 'tilS');
    if (!img) return NULL;
    img->Bits = ExAllocatePoolZero(NonPagedPool, Size * Size * 4, 'tilS');
    if (!img->Bits) return NULL;
    img->Width = img->Height = Size;
    ULONG col = (suit == 1 || suit == 2) ? RGB(210, 20, 30) : RGB(20, 20, 24);
    for (LONG y = 0; y < Size; y++)
        for (LONG x = 0; x < Size; x++) {
            ULONG hits = 0;
            for (LONG sy = 0; sy < 4; sy++)
                for (LONG sx = 0; sx < 4; sx++)
                    if (InSuit(suit, ((x * 4 + sx) * 64 + 32) / (Size * 4), ((y * 4 + sy) * 64 + 32) / (Size * 4))) hits++;
            ULONG a = hits * 255 / 16;
            img->Bits[y * Size + x] = (a << 24) | ((GetR(col) * a / 255) << 16) | ((GetG(col) * a / 255) << 8) | (GetB(col) * a / 255);
        }
    return img;
}

/* ------------------------------------------------------------ drawing cards */
static VOID DrawBackDesign(PSURFACE s, RECT in, int Style)
{
    LONG w = in.right - in.left, h = in.bottom - in.top;
    switch (Style) {
    default:                                                     /* blue lattice */
        GdiFillRect(s, in, RGB(0, 0, 160));
        for (LONG k = -h; k < w + h; k += 6) {
            GdiLine(s, in.left + k, in.top, in.left + k + h, in.top + h, RGB(80, 120, 255));
            GdiLine(s, in.left + k, in.bottom, in.left + k + h, in.bottom - h, RGB(80, 120, 255));
        }
        break;
    case 1:                                                      /* red weave: over-and-under bands */
        GdiFillRect(s, in, RGB(176, 0, 0));
        for (LONG y = 0; y < h; y += 8)
            for (LONG x = 0; x < w; x += 8) {
                BOOLEAN across = ((x / 8) + (y / 8)) & 1;
                RECT b = across ? MakeRect(in.left + x, in.top + y + 2, 8, 4) : MakeRect(in.left + x + 2, in.top + y, 4, 8);
                GdiFillRect(s, b, ARGB(90, 255, 220, 200));
                GdiFillRect(s, across ? MakeRect(b.left, b.bottom, 8, 1) : MakeRect(b.right, b.top, 1, 8), ARGB(80, 60, 0, 0));
            }
        GdiRoundFrame(s, InflateRectR(in, -3), 2, ARGB(160, 255, 230, 200));
        break;
    case 2:                                                      /* green checks */
        GdiFillRect(s, in, RGB(30, 120, 70));
        for (LONG y = 0; y < h; y += 6)
            for (LONG x = (y / 6) & 1 ? 6 : 0; x < w; x += 12) GdiFillRect(s, MakeRect(in.left + x, in.top + y, 6, 6), RGB(60, 160, 96));
        GdiRoundFrame(s, InflateRectR(in, -4), 2, RGB(240, 230, 170));
        GdiRoundFrame(s, InflateRectR(in, -6), 2, RGB(240, 230, 170));
        break;
    case 3: {                                                    /* night sky with a crescent moon */
        GdiGradientRect(s, in, RGB(14, 20, 60), RGB(40, 30, 96));
        ULONG r = 0x2545F491;
        for (int i = 0; i < 40; i++) {
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            LONG sx = in.left + (LONG)(r % (ULONG)w), sy = in.top + (LONG)((r >> 8) % (ULONG)h);
            ULONG a = 120 + (r >> 24) % 135;
            GdiFillRect(s, MakeRect(sx, sy, 1, 1), ARGB(a, 255, 255, 230));
            if (i % 9 == 0) { GdiFillRect(s, MakeRect(sx - 1, sy, 3, 1), ARGB(a / 2, 255, 255, 230)); GdiFillRect(s, MakeRect(sx, sy - 1, 1, 3), ARGB(a / 2, 255, 255, 230)); }
        }
        LONG mx = in.left + w / 2 + 2, my = in.top + h / 2 - 4;
        GdiRoundRect(s, MakeRect(mx - 14, my - 14, 28, 28), 14, RGB(250, 240, 190), RGB(235, 215, 150));
        GdiRoundRect(s, MakeRect(mx - 7, my - 18, 28, 28), 14, RGB(22, 26, 72), RGB(28, 28, 80));
        break;
    }
    case 4: {                                                    /* sunset over the sea */
        GdiGradientRect(s, MakeRect(in.left, in.top, w, h * 3 / 5), RGB(250, 120, 60), RGB(250, 200, 90));
        GdiGradientRect(s, MakeRect(in.left, in.top + h * 3 / 5, w, h - h * 3 / 5), RGB(110, 40, 110), RGB(40, 20, 70));
        LONG sy = in.top + h * 3 / 5;
        GdiRoundRect(s, MakeRect(in.left + w / 2 - 16, sy - 16, 32, 32), 16, RGB(255, 245, 190), RGB(255, 220, 120));
        GdiGradientRect(s, MakeRect(in.left, sy, w, h - h * 3 / 5), RGB(110, 40, 110), RGB(40, 20, 70));
        for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(in.left + w / 2 - 14 + k * 2, sy + 4 + k * 5, 28 - k * 4, 2), ARGB(140, 255, 210, 120));
        break;
    }
    case 5:                                                      /* the theme's colour and a big Apex orb */
        GdiFillRect(s, in, RGB(0, 0, 128));
        GdiDrawImageScaled(s, Apxw.Logo ? Apxw.Logo : Apxw.Orb, MakeRect(in.left + w / 2 - 24, in.top + h / 2 - 24, 48, 48), 255);
        break;
    }
}

static VOID DrawBack(PSURFACE s, LONG x, LONG y)
{
    RECT r = MakeRect(x, y, CW, CH);
    GdiRoundRect(s, r, 3, RGB(255, 255, 255), RGB(255, 255, 255));
    RECT in = InflateRectR(r, -3);
    RECT old = s->Clip, cl;
    if (IntersectRect(&cl, &old, &in)) {
        GdiSetClip(s, &cl);
        DrawBackDesign(s, in, BackStyle);
        GdiSetClip(s, &old);
    }
    GdiRoundFrame(s, r, 3, RGB(0, 0, 0));
}

static VOID DrawFace(PSURFACE s, LONG x, LONG y, int c)
{
    static const PCSTR ranks[] = { "A", "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K" };
    RECT r = MakeRect(x, y, CW, CH);
    GdiRoundRect(s, r, 3, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiRoundFrame(s, r, 3, RGB(0, 0, 0));
    int su = Suit(c), rk = Rank(c);
    ULONG ink = Red(c) ? RGB(210, 20, 30) : RGB(20, 20, 24);
    FontDraw(s, Apxw.FontUiBold, x + 5, y + 15, ranks[rk], ink);
    GdiDrawImage(s, SuitSmall[su], x + 5, y + 19, 255);
    LONG rw = FontMeasure(Apxw.FontUiBold, ranks[rk]);
    FontDraw(s, Apxw.FontUiBold, x + CW - 6 - rw, y + CH - 18, ranks[rk], ink);
    GdiDrawImage(s, SuitSmall[su], x + CW - 15, y + CH - 14, 255);
    if (rk == 0) { GdiDrawImage(s, SuitBig[su], x + CW / 2 - 15, y + CH / 2 - 15, 255); return; }
    if (rk >= 10) {                                         /* court cards: a framed letter */
        RECT f = MakeRect(x + 16, y + 14, CW - 32, CH - 28);
        GdiFillRect(s, f, Red(c) ? RGB(255, 255, 192) : RGB(208, 224, 255));
        Cl99Edge(s, f, ink, ink);
        static const PCSTR big[] = { "J", "Q", "K" };
        LONG bw = FontMeasure(Apxw.FontDisplay, big[rk - 10]);
        FontDraw(s, Apxw.FontDisplay, x + CW / 2 - bw / 2, y + CH / 2 + 2, big[rk - 10], ink);
        GdiDrawImage(s, SuitMid[su], x + CW / 2 - 8, y + CH / 2 + 10, 255);
        return;
    }
    /* pips: columns L M R, rows in 1/8ths of the card */
    static const UCHAR layouts[10][10][2] = {
        { { 0 } }, { { 1, 2 }, { 1, 14 } }, { { 1, 2 }, { 1, 8 }, { 1, 14 } },
        { { 0, 2 }, { 2, 2 }, { 0, 14 }, { 2, 14 } }, { { 0, 2 }, { 2, 2 }, { 1, 8 }, { 0, 14 }, { 2, 14 } },
        { { 0, 2 }, { 2, 2 }, { 0, 8 }, { 2, 8 }, { 0, 14 }, { 2, 14 } },
        { { 0, 2 }, { 2, 2 }, { 1, 5 }, { 0, 8 }, { 2, 8 }, { 0, 14 }, { 2, 14 } },
        { { 0, 2 }, { 2, 2 }, { 1, 5 }, { 0, 8 }, { 2, 8 }, { 1, 11 }, { 0, 14 }, { 2, 14 } },
        { { 0, 2 }, { 2, 2 }, { 0, 6 }, { 2, 6 }, { 1, 8 }, { 0, 10 }, { 2, 10 }, { 0, 14 }, { 2, 14 } },
        { { 0, 2 }, { 2, 2 }, { 1, 4 }, { 0, 6 }, { 2, 6 }, { 0, 10 }, { 2, 10 }, { 1, 12 }, { 0, 14 }, { 2, 14 } },
    };
    static const LONG cols[3] = { 20, 35, 50 };
    for (int i = 0; i <= rk; i++) {
        LONG px = x + cols[layouts[rk][i][0]] - 8, py = y + 10 + layouts[rk][i][1] * 76 / 16 - 8 + 4;
        GdiDrawImage(s, SuitMid[su], px, py, 255);
    }
}

static VOID DrawCard(PSURFACE s, LONG x, LONG y, int c, BOOLEAN Up)
{
    if (Up) DrawFace(s, x, y, c); else DrawBack(s, x, y);
}

/* the cards for other card games (Apex Plus, Milestone 28): the same faces, and the back
   picked in Solitaire's Options */
static VOID MakeSuits(VOID)
{
    if (!SuitBig[0]) for (int i = 0; i < 4; i++) { SuitBig[i] = MakeSuit(i, 30); SuitMid[i] = MakeSuit(i, 16); SuitSmall[i] = MakeSuit(i, 10); }
}
static VOID LoadSettings(VOID);
VOID ShDrawCard(PSURFACE s, LONG x, LONG y, int Card, BOOLEAN FaceUp)
{
    if (!SettingsLoaded) LoadSettings();
    MakeSuits();
    DrawCard(s, x, y, Card, FaceUp);
}

static VOID DrawSpace(PSURFACE s, LONG x, LONG y, BOOLEAN Ring)
{
    RECT r = MakeRect(x, y, CW, CH);
    GdiRoundFrame(s, r, 3, RGB(0, 64, 0));
    if (Ring) { GdiRoundFrame(s, MakeRect(x + 20, y + 32, 31, 31), 15, RGB(0, 255, 0)); GdiRoundFrame(s, MakeRect(x + 21, y + 33, 29, 29), 14, RGB(0, 255, 0)); }
}
VOID ShDrawCardSpace(PSURFACE s, LONG x, LONG y, BOOLEAN Ring) { DrawSpace(s, x, y, Ring); }
static VOID SaveSettings(VOID);
ULONG ShCardBackCount(VOID) { return BACKS; }
PCSTR ShCardBackName(ULONG i) { return i < BACKS ? BackNames[i] : NULL; }
ULONG ShCardBack(VOID) { if (!SettingsLoaded) LoadSettings(); return (ULONG)BackStyle; }
VOID ShSetCardBack(ULONG i) { if (!SettingsLoaded) LoadSettings(); if (i < BACKS) { BackStyle = (int)i; SaveSettings(); } }

/* ------------------------------------------------------------ layout */
static LONG ColX(RECT c, int i) { return c.left + 14 + i * (CW + GAP); }
static LONG TopY(RECT c) { return c.top + BAR_H + 12; }
static LONG PileY(RECT c) { return TopY(c) + CH + 18; }
static RECT StockRect(RECT c) { return MakeRect(ColX(c, 0), TopY(c), CW, CH); }
static RECT FoundRect(RECT c, int f) { return MakeRect(ColX(c, 3 + f), TopY(c), CW, CH); }
static LONG WasteFan(VOID) { return DrawThree ? MIN(G.WasteN, 3) : (G.WasteN ? 1 : 0); }
static RECT WasteTop(RECT c)
{
    LONG n = WasteFan();
    return MakeRect(ColX(c, 1) + (n ? (n - 1) * 14 : 0), TopY(c), CW, CH);
}

/* the offset of card i in pile col; tall piles squeeze */
static LONG CardDY(RECT c, int col, int i)
{
    LONG down = 0, up = 0;
    for (int k = 0; k < i; k++) { if (G.Pile[col][k].Up) up++; else down++; }
    LONG ups = 0;
    for (int k = 0; k < G.PileN[col]; k++) if (G.Pile[col][k].Up) ups++;
    LONG room = c.bottom - STATUS_H - 8 - PileY(c) - CH;
    LONG dy = UP_DY;
    if (ups > 1 && (ups - 1) * UP_DY + G.PileN[col] * DOWN_DY > room) dy = MAX(8, (room - G.PileN[col] * DOWN_DY) / (ups - 1));
    return down * DOWN_DY + up * dy;
}
static RECT PileCard(RECT c, int col, int i) { return MakeRect(ColX(c, col), PileY(c) + CardDY(c, col, i), CW, CH); }

/* ------------------------------------------------------------ the deal */
static ULONG Rand(VOID) { Seed = Seed * 1103515245 + 12345; return (Seed >> 16) & 0x7FFF; }

static VOID Deal(VOID)
{
    UCHAR deck[52];
    for (int i = 0; i < 52; i++) deck[i] = (UCHAR)i;
    Seed ^= (ULONG)KeQueryTickCount() * 2654435761u;
    for (int i = 51; i > 0; i--) { int j = (int)(Rand() % (ULONG)(i + 1)); UCHAR t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    memset(&G, 0, sizeof(G));
    int n = 0;
    for (int col = 0; col < 7; col++)
        for (int k = 0; k <= col; k++) G.Pile[col][G.PileN[col]++] = (SLOT){ deck[n++], k == col };
    while (n < 52) G.Stock[G.StockN++] = deck[n++];
    G.Score = Scoring == SC_VEGAS ? -52 : 0;           /* Vegas: the deck costs $52, each card home pays $5 */
    CanUndo = FALSE;
    UndoN = 0;
    Started = FALSE;
    Seconds = 0;
    HintUntil = 0;
    HintText = NULL;
    Won = FALSE;
    Dragging = FALSE;
    if (Trail) { GdiFreeSurface(Trail); Trail = NULL; }
    ShInvalidateWindow(&SolitaireWindow);
}

static VOID Snapshot(VOID)
{
    if (UndoN == UNDO_MAX) { memmove(UndoStack, UndoStack + 1, sizeof(GAME) * (UNDO_MAX - 1)); UndoN--; }
    UndoStack[UndoN++] = G;
    CanUndo = TRUE;
    if (!Started) { Started = TRUE; LastSecond = KeQueryTickCount(); }    /* the clock starts with the first move */
    HintUntil = 0;
}
static VOID AddScore(LONG d) { if (Scoring == SC_STANDARD) G.Score = MAX(0, G.Score + d); }
static VOID AddVegas(LONG d) { if (Scoring == SC_VEGAS) G.Score += d; }

static VOID LoadSettings(VOID)
{
    SettingsLoaded = TRUE;
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\solitaire.ini", &data, &size))) return;
    PCHAR p = data, end = p + size;
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR b[64];
        ULONG n = MIN((ULONG)(p - line), 63u);
        memcpy(b, line, n);
        b[n] = 0;
        p++;
        PCHAR eq = strchr(b, '=');
        if (!eq) continue;
        *eq = 0;
        ULONG v = 0;
        for (PCHAR q = eq + 1; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
        if (!_stricmp(b, "DrawThree")) DrawThree = v != 0;
        else if (!_stricmp(b, "Scoring") && v <= SC_NONE) Scoring = (int)v;
        else if (!_stricmp(b, "Timed")) Timed = v != 0;
        else if (!_stricmp(b, "Back") && v < BACKS) BackStyle = (int)v;
    }
    ExFreePool(data);
}

static VOID SaveSettings(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) return;
    ZwClose(h);
    CHAR t[200];
    int n = _snprintf(t, sizeof(t), "; ApexOS 2003 Solitaire\r\nDrawThree=%d\r\nScoring=%d\r\nTimed=%d\r\nBack=%d\r\n",
                      DrawThree ? 1 : 0, Scoring, Timed ? 1 : 0, BackStyle);
    IoWriteWholeFile(L"C:\\ApexOS\\solitaire.ini", t, (ULONG)n);
}

static BOOLEAN CanFound(int card, int f) { return G.FoundN[f] ? (Suit(G.Found[f][0]) == Suit(card) && Rank(card) == G.FoundN[f]) : Rank(card) == 0; }
static BOOLEAN CanPile(int card, int col)
{
    if (!G.PileN[col]) return Rank(card) == 12;
    SLOT *t = &G.Pile[col][G.PileN[col] - 1];
    return t->Up && Red(t->Card) != Red(card) && Rank(t->Card) == Rank(card) + 1;
}

static VOID CheckWin(VOID);

static VOID FlipIfNeeded(int col)
{
    if (G.PileN[col] && !G.Pile[col][G.PileN[col] - 1].Up) { G.Pile[col][G.PileN[col] - 1].Up = TRUE; AddScore(5); }
}

/* take DragCount cards from DragSrc (already copied into DragCards) */
static VOID RemoveFromSource(VOID)
{
    if (DragSrc == SRC_WASTE) G.WasteN--;
    else if (DragSrc >= SRC_FOUND && DragSrc < SRC_FOUND + 4) G.FoundN[DragSrc - SRC_FOUND]--;
    else if (DragSrc >= SRC_PILE) G.PileN[DragSrc - SRC_PILE] = (UCHAR)DragIndex;
}

static BOOLEAN DropOn(int Target)
{
    if (Target == DragSrc) return FALSE;
    int card = DragCards[0];
    if (Target >= SRC_FOUND && Target < SRC_FOUND + 4) {
        int f = Target - SRC_FOUND;
        if (DragCount != 1 || !CanFound(card, f)) return FALSE;
        Snapshot();
        RemoveFromSource();
        G.Found[f][G.FoundN[f]++] = (UCHAR)card;
        if (DragSrc == SRC_WASTE || DragSrc >= SRC_PILE) { AddScore(10); AddVegas(5); }
    } else if (Target >= SRC_PILE) {
        int col = Target - SRC_PILE;
        if (!CanPile(card, col) || G.PileN[col] + DragCount > MAXPILE) return FALSE;
        Snapshot();
        RemoveFromSource();
        for (int k = 0; k < DragCount; k++) G.Pile[col][G.PileN[col]++] = (SLOT){ DragCards[k], TRUE };
        if (DragSrc == SRC_WASTE) AddScore(5);
        else if (DragSrc >= SRC_FOUND && DragSrc < SRC_FOUND + 4) { AddScore(-15); AddVegas(-5); }
    } else return FALSE;
    if (DragSrc >= SRC_PILE) FlipIfNeeded(DragSrc - SRC_PILE);
    G.Moves++;
    CheckWin();
    return TRUE;
}

/* pick up from a source; FALSE when there's nothing movable there */
static BOOLEAN PickUp(int Src, int Index)
{
    DragSrc = Src;
    DragCount = 0;
    if (Src == SRC_WASTE && G.WasteN) { DragCards[0] = G.Waste[G.WasteN - 1]; DragCount = 1; }
    else if (Src >= SRC_FOUND && Src < SRC_FOUND + 4 && G.FoundN[Src - SRC_FOUND]) {
        int f = Src - SRC_FOUND;
        DragCards[0] = G.Found[f][G.FoundN[f] - 1];
        DragCount = 1;
    } else if (Src >= SRC_PILE) {
        int col = Src - SRC_PILE;
        if (Index < 0 || Index >= G.PileN[col] || !G.Pile[col][Index].Up) return FALSE;
        DragIndex = Index;
        for (int k = Index; k < G.PileN[col]; k++) DragCards[DragCount++] = G.Pile[col][k].Card;
    }
    return DragCount > 0;
}

/* double-click (or right-click): send the card to a foundation if it fits */
static BOOLEAN AutoHome(int Src)
{
    int idx = Src >= SRC_PILE ? G.PileN[Src - SRC_PILE] - 1 : 0;
    if (!PickUp(Src, idx) || DragCount != 1) return FALSE;
    for (int f = 0; f < 4; f++) if (DropOn(SRC_FOUND + f)) return TRUE;
    return FALSE;
}

/* Vegas allows three passes through the deck with Draw Three, one with Draw One */
static BOOLEAN CanRecycle(VOID) { return Scoring != SC_VEGAS || G.Recycles < (DrawThree ? 2 : 0); }

static VOID DealFromStock(VOID)
{
    if (!G.StockN && (!G.WasteN || !CanRecycle())) return;
    Snapshot();
    if (!G.StockN) {
        while (G.WasteN) G.Stock[G.StockN++] = G.Waste[--G.WasteN];
        G.Recycles++;
        AddScore(DrawThree ? -20 : -100);
    } else {
        int n = DrawThree ? 3 : 1;
        while (n-- && G.StockN) G.Waste[G.WasteN++] = G.Stock[--G.StockN];
    }
    G.Moves++;
}

/* ------------------------------------------------------------ winning */
static VOID CheckWin(VOID)
{
    if (G.FoundN[0] + G.FoundN[1] + G.FoundN[2] + G.FoundN[3] != 52 || Won) return;
    Won = TRUE;
    if (Timed && Scoring == SC_STANDARD && Seconds >= 30) G.Score += 700000 / Seconds;   /* Windows' time bonus */
    NextRank = 12;
    NextFound = 0;
    Bouncer.Live = FALSE;
    DbgPrint("Solitaire: won, score %d in %u moves\n", G.Score, G.Moves);
    ShPlaySound(SND_NOTIFY);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c);
static BOOLEAN Capturing;

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    ULONGLONG now = KeQueryTickCount();
    if (HintUntil && now >= HintUntil) { HintUntil = 0; HintText = NULL; ShInvalidateWindow(w); }
    if (!Won && Started && w->Open) {
        if (w->Minimized) LastSecond = now;              /* the clock waits while it's minimized */
        while (now - LastSecond >= 1000) {
            LastSecond += 1000;
            if (Seconds < 32767) Seconds++;
            if (Timed && Scoring == SC_STANDARD && Seconds % 10 == 0) AddScore(-2);
            RECT c = ShClientRect(w);
            ShInvalidate(MakeRect(c.left, c.bottom - STATUS_H, c.right - c.left, STATUS_H));
        }
    }
    if (!Won || !w->Open || w->Minimized) return;
    if (now - last < 25) return;
    last = now;
    RECT c = ShClientRect(w);
    LONG cw = c.right - c.left, ch = c.bottom - c.top;
    if (!Trail) {                                      /* the cards bounce over a still picture of the table */
        Trail = GdiCreateSurface(cw, ch);
        if (!Trail) return;
        Capturing = TRUE;
        Paint(w, Trail, MakeRect(0, 0, cw, ch));
        Capturing = FALSE;
    }
    for (int step = 0; step < 7; step++) {
        if (!Bouncer.Live) {
            if (NextRank < 0) return;
            int f = NextFound;
            if (G.FoundN[f] > NextRank) {
                RECT fr = FoundRect(c, f);
                Bouncer = (typeof(Bouncer)){ (fr.left - c.left) * 16, (fr.top - c.top) * 16,
                                             (LONG)(Rand() % 2 ? 1 : -1) * (LONG)(60 + Rand() % 110), -(LONG)(Rand() % 160), G.Found[f][NextRank], TRUE };
                G.FoundN[f] = (UCHAR)NextRank;            /* it leaves the foundation */
            }
            if (++NextFound == 4) { NextFound = 0; NextRank--; }
            if (!Bouncer.Live) continue;
        }
        Bouncer.X += Bouncer.VX;
        Bouncer.Y += Bouncer.VY;
        Bouncer.VY += 14;                                 /* gravity, in 1/16 px */
        LONG floor = (ch - STATUS_H - CH) * 16;
        if (Bouncer.Y > floor) { Bouncer.Y = floor; Bouncer.VY = -Bouncer.VY * 3 / 4; }
        if (Bouncer.X < -CW * 16 || Bouncer.X > cw * 16) { Bouncer.Live = FALSE; continue; }
        DrawFace(Trail, Bouncer.X / 16, Bouncer.Y / 16, Bouncer.Card);
    }
    ShInvalidate(MakeRect(c.left, c.top + BAR_H, cw, ch - BAR_H - STATUS_H));
}

/* ------------------------------------------------------------ painting */
static PCSTR const MenuNames[MENUS] = { "Game", "Options", "Help" };
static RECT MenuRect(RECT c, int i)
{
    LONG x = c.left + 2;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, MenuNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MenuNames[i]) + 14, BAR_H - 2);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    MakeSuits();
    Cl99MenuBar(s, MakeRect(c.left, c.top, c.right - c.left, BAR_H), MenuNames, MENUS, w->Hot - SO_MENU, w->Pressed - SO_MENU, NULL);
    RECT felt = { c.left, c.top + BAR_H, c.right, c.bottom - STATUS_H };
    if (Won && Trail && !Capturing) {
        RECT old = s->Clip, cl;
        if (IntersectRect(&cl, &old, &felt)) {
            GdiSetClip(s, &cl);
            GdiBlit(s, c.left, c.top, Trail);
            GdiSetClip(s, &old);
        }
    } else {
        GdiFillRect(s, felt, RGB(0, 128, 0));
        /* stock */
        RECT sr = StockRect(c);
        if (G.StockN) DrawBack(s, sr.left, sr.top);
        else {
            DrawSpace(s, sr.left, sr.top, CanRecycle());
            if (!CanRecycle()) {                           /* Vegas: no more passes, an X like Windows */
                GdiLine(s, sr.left + 22, sr.top + 34, sr.left + 48, sr.top + 60, RGB(255, 0, 0));
                GdiLine(s, sr.left + 48, sr.top + 34, sr.left + 22, sr.top + 60, RGB(255, 0, 0));
            }
        }
        /* waste (fanned for Draw Three) */
        LONG fan = WasteFan();
        if (!G.WasteN) DrawSpace(s, ColX(c, 1), TopY(c), FALSE);
        for (LONG k = 0; k < fan; k++) {
            int idx = G.WasteN - fan + (int)k;
            BOOLEAN dragged = Dragging && DragMoved && DragSrc == SRC_WASTE && idx == G.WasteN - 1;
            if (!dragged) DrawFace(s, ColX(c, 1) + k * 14, TopY(c), G.Waste[idx]);
            else if (G.WasteN - fan > 0 && k == 0) DrawFace(s, ColX(c, 1), TopY(c), G.Waste[G.WasteN - fan - 1]);
        }
        /* foundations */
        for (int f = 0; f < 4; f++) {
            RECT r = FoundRect(c, f);
            int n = G.FoundN[f];
            if (Dragging && DragMoved && DragSrc == SRC_FOUND + f) n--;
            if (n > 0) DrawFace(s, r.left, r.top, G.Found[f][n - 1]);
            else DrawSpace(s, r.left, r.top, FALSE);
        }
        /* piles */
        for (int col = 0; col < 7; col++) {
            int n = G.PileN[col];
            if (Dragging && DragMoved && DragSrc == SRC_PILE + col) n = DragIndex;
            if (!G.PileN[col]) DrawSpace(s, ColX(c, col), PileY(c), FALSE);
            for (int k = 0; k < n; k++) { RECT r = PileCard(c, col, k); DrawCard(s, r.left, r.top, G.Pile[col][k].Card, G.Pile[col][k].Up); }
        }
        /* the hint */
        if (HintUntil) {
            if (!RectEmpty(&HintFrom)) { GdiRoundFrame(s, InflateRectR(HintFrom, 2), 6, RGB(255, 200, 40)); GdiRoundFrame(s, InflateRectR(HintFrom, 3), 7, RGB(255, 200, 40)); }
            if (!RectEmpty(&HintTo)) { GdiRoundFrame(s, InflateRectR(HintTo, 2), 6, RGB(120, 230, 255)); GdiRoundFrame(s, InflateRectR(HintTo, 3), 7, RGB(120, 230, 255)); }
        }
        /* what's being dragged */
        if (Dragging && DragMoved)
            for (int k = 0; k < DragCount; k++) {
                DrawFace(s, DragX - GrabDX, DragY - GrabDY + k * UP_DY, DragCards[k]);
            }
    }
    RECT sb = { c.left, c.bottom - STATUS_H, c.right, c.bottom };
    CHAR t[128], sc[32], tm[32];
    if (Scoring == SC_VEGAS) _snprintf(sc, sizeof(sc), "Score: %s$%d     ", G.Score < 0 ? "-" : "", G.Score < 0 ? -G.Score : G.Score);
    else if (Scoring == SC_STANDARD) _snprintf(sc, sizeof(sc), "Score: %d     ", G.Score);
    else sc[0] = 0;
    if (Timed) _snprintf(tm, sizeof(tm), "Time: %u:%02u     ", Seconds / 60, Seconds % 60); else tm[0] = 0;
    _snprintf(t, sizeof(t), "%s%sMoves: %u     %s", sc, tm, G.Moves, DrawThree ? "Draw Three" : "Draw One");
    PCSTR right = Won ? "You won! Press F2 for a new game." : HintText;
    PCSTR panes[2] = { right ? right : "", t };
    LONG widths[2] = { 0, FontMeasure(Apxw.FontUi, t) + 16 };
    Cl99StatusBar(s, sb, panes, widths, 2);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < MENUS; i++) { r = MenuRect(c, i); if (PtInRect(&r, x, y)) return SO_MENU + i; }
    if (Won) return y > c.top + BAR_H ? SO_FELT : 0;
    r = StockRect(c); if (PtInRect(&r, x, y)) return SO_STOCK;
    r = WasteTop(c); if (G.WasteN && PtInRect(&r, x, y)) return SO_WASTE;
    for (int f = 0; f < 4; f++) { r = FoundRect(c, f); if (PtInRect(&r, x, y)) return SO_FOUND + f; }
    for (int col = 0; col < 7; col++)
        for (int k = G.PileN[col] - 1; k >= 0; k--) { r = PileCard(c, col, k); if (PtInRect(&r, x, y)) return SO_PILE + col * 32 + k; }
    if (y > c.top + BAR_H && y < c.bottom - STATUS_H) return SO_FELT;
    return 0;
}

static int SourceOf(int id, int *Index)
{
    *Index = 0;
    if (id == SO_WASTE) return SRC_WASTE;
    if (id >= SO_FOUND && id < SO_FOUND + 4) return SRC_FOUND + (id - SO_FOUND);
    if (id >= SO_PILE && id < SO_FELT) { *Index = (id - SO_PILE) % 32; return SRC_PILE + (id - SO_PILE) / 32; }
    return SRC_NONE;
}

/* where the dragged cards land: the pile or foundation under the cards' centre */
static int TargetAt(RECT c, LONG x, LONG y)
{
    LONG cx = x - GrabDX + CW / 2, cy = y - GrabDY + CH / 2;
    for (int f = 0; f < 4; f++) { RECT r = InflateRectR(FoundRect(c, f), 10); if (PtInRect(&r, cx, cy)) return SRC_FOUND + f; }
    for (int col = 0; col < 7; col++) {
        RECT r = MakeRect(ColX(c, col) - GAP / 2, PileY(c) - 20, CW + GAP, c.bottom - PileY(c) + 20);
        if (PtInRect(&r, cx, cy)) return SRC_PILE + col;
    }
    return SRC_NONE;
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    RECT c = ShClientRect(w);
    if (Phase == DRAG_BEGIN) {
        int idx, src = SourceOf(id, &idx);
        Dragging = src != SRC_NONE && !Won && PickUp(src, idx);
        DragMoved = FALSE;
        if (!Dragging) return;
        RECT r = src == SRC_WASTE ? WasteTop(c) : src >= SRC_PILE ? PileCard(c, src - SRC_PILE, idx) : FoundRect(c, src - SRC_FOUND);
        GrabDX = x - r.left;
        GrabDY = y - r.top;
        DragX = x; DragY = y;
        return;
    }
    if (!Dragging) return;
    if (!DragMoved && (x - DragX) * (x - DragX) + (y - DragY) * (y - DragY) < 16 && Phase != DRAG_END) return;
    if (Phase == DRAG_MOVE) { DragMoved = TRUE; DragX = x; DragY = y; ShInvalidateWindow(w); return; }
    /* DRAG_END */
    if (DragMoved) {
        int t = TargetAt(c, x, y);
        if (t != SRC_NONE) DropOn(t);
    }
    Dragging = DragMoved = FALSE;
    ShInvalidateWindow(w);
}

static VOID ShowMenu(PSHWINDOW w, int i);

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= SO_MENU && id < SO_MENU + MENUS) { ShowMenu(w, id - SO_MENU); return; }
    if (Won) return;
    if (id == SO_STOCK) DealFromStock();
    else if (id >= SO_PILE && id < SO_FELT) {
        int col = (id - SO_PILE) / 32, k = (id - SO_PILE) % 32;
        if (k == G.PileN[col] - 1 && !G.Pile[col][k].Up) { Snapshot(); G.Pile[col][k].Up = TRUE; AddScore(5); G.Moves++; }
        else if (Dbl && k == G.PileN[col] - 1) AutoHome(SRC_PILE + col);
    } else if (id == SO_WASTE && Dbl) AutoHome(SRC_WASTE);
    ShInvalidateWindow(w);
}

/* right-click: everything that can go home does, like Windows */
static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (Won) return;
    BOOLEAN moved;
    do {
        moved = AutoHome(SRC_WASTE);
        for (int col = 0; col < 7 && !moved; col++) moved = G.PileN[col] && AutoHome(SRC_PILE + col);
    } while (moved && !Won);
    ShInvalidateWindow(w);
}

/* ------------------------------------------------------------ hint */
static RECT PileRun(RECT c, int col, int from)              /* from card 'from' to the bottom of the pile */
{
    RECT a = PileCard(c, col, from), b = PileCard(c, col, G.PileN[col] - 1);
    return (RECT){ a.left, a.top, b.right, b.bottom };
}
static RECT PileTarget(RECT c, int col)
{
    return G.PileN[col] ? PileCard(c, col, G.PileN[col] - 1) : MakeRect(ColX(c, col), PileY(c), CW, CH);
}

static VOID Hint(VOID)
{
    RECT c = ShClientRect(&SolitaireWindow);
    HintFrom = HintTo = MakeRect(0, 0, 0, 0);
    HintText = NULL;
    if (Won) return;
    /* 1: anything that can go home */
    for (int f = 0; f < 4; f++) {
        if (G.WasteN && CanFound(G.Waste[G.WasteN - 1], f)) { HintFrom = WasteTop(c); HintTo = FoundRect(c, f); goto shown; }
        for (int col = 0; col < 7; col++)
            if (G.PileN[col] && G.Pile[col][G.PileN[col] - 1].Up && CanFound(G.Pile[col][G.PileN[col] - 1].Card, f)) {
                HintFrom = PileCard(c, col, G.PileN[col] - 1); HintTo = FoundRect(c, f); goto shown;
            }
    }
    /* 2: a face-up run that uncovers a card (or frees a column for a king) when it moves */
    for (int pass = 0; pass < 2; pass++)
        for (int col = 0; col < 7; col++) {
            int first = 0;
            while (first < G.PileN[col] && !G.Pile[col][first].Up) first++;
            if (first >= G.PileN[col]) continue;
            if (pass == 0 && first == 0) continue;
            int card = G.Pile[col][first].Card;
            if (first == 0 && Rank(card) == 12) continue;                 /* a king already at the top of its column */
            for (int to = 0; to < 7; to++)
                if (to != col && CanPile(card, to) && (G.PileN[to] || first > 0)) {
                    HintFrom = PileRun(c, col, first); HintTo = PileTarget(c, to); goto shown;
                }
        }
    /* 3: the waste card onto a pile */
    if (G.WasteN)
        for (int to = 0; to < 7; to++)
            if (CanPile(G.Waste[G.WasteN - 1], to)) { HintFrom = WasteTop(c); HintTo = PileTarget(c, to); goto shown; }
    /* 4: turn over a card from the stock */
    if (G.StockN || (G.WasteN && CanRecycle())) { HintFrom = StockRect(c); HintText = G.StockN ? "Deal from the deck." : "Turn the deck over."; goto shown; }
    HintText = "No more moves. Press F2 to deal again.";
shown:
    HintUntil = KeQueryTickCount() + 2200;
}

static VOID Command(int Cmd)
{
    switch (Cmd) {
    case CMD_DEAL: Deal(); break;
    case CMD_UNDO:
        if (UndoN && !Won) {
            G = UndoStack[--UndoN];
            CanUndo = UndoN > 0;
        }
        break;
    case CMD_HINT: Hint(); break;
    case CMD_DRAW1: case CMD_DRAW3: DrawThree = Cmd == CMD_DRAW3; SaveSettings(); Deal(); break;
    case CMD_STANDARD: case CMD_VEGAS: case CMD_NOSCORE:
        Scoring = Cmd == CMD_STANDARD ? SC_STANDARD : Cmd == CMD_VEGAS ? SC_VEGAS : SC_NONE;
        SaveSettings();
        Deal();
        break;
    case CMD_TIMED: Timed = !Timed; SaveSettings(); break;
    case CMD_HOWTO: {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&SolitaireWindow, "How to Play Solitaire",
                     "Build the four foundations up by suit from Ace to King.\n"
                     "On the seven piles, build down in alternating colours; only a King can fill an empty pile.\n"
                     "Click the deck to turn cards over. Double-click a card to send it home; right-click to send everything that fits.\n\n"
                     "Standard scoring: +10 for a card home, +5 from the deck to a pile, +5 for turning a card, -15 for taking one back, "
                     "and with a timed game -2 every 10 seconds plus a bonus when you win.\n"
                     "Vegas: the deck costs $52 and each card home pays $5; Draw Three allows three passes, Draw One one.\n\n"
                     "F2 deals, H shows a hint, Ctrl+Z undoes, Space turns the deck.",
                     MB_ICON_QUESTION, ok, 1, 0, 0, NULL, NULL);
        break;
    }
    case CMD_EXIT: ShCloseWindow(&SolitaireWindow); break;
    case CMD_ABOUT: {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&SolitaireWindow, "About Solitaire", "Solitaire\nApexOS 2003 Milestone " APEX_MILESTONE_STR "\n\n"
                     "Build each suit up from Ace to King. Drag cards between piles (red on black, one rank lower), "
                     "double-click to send a card home, right-click to send everything that fits.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        break;
    }
    default:
        if (Cmd >= CMD_BACK && Cmd < CMD_BACK + BACKS) { BackStyle = Cmd - CMD_BACK; SaveSettings(); }
        break;
    }
    ShInvalidateWindow(&SolitaireWindow);
}

static VOID ShowMenu(PSHWINDOW w, int i)
{
    RECT r = MenuRect(ShClientRect(w), i);
    static SH_MENU_ITEM m[20], backs[BACKS];
    ULONG n = 0;
    if (i == 0) {
        m[n++] = (SH_MENU_ITEM){ "Deal\tF2", CMD_DEAL };
        m[n++] = (SH_MENU_ITEM){ "Undo\tCtrl+Z", CMD_UNDO, !CanUndo || Won };
        m[n++] = (SH_MENU_ITEM){ "Hint\tH", CMD_HINT, Won };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "Exit", CMD_EXIT };
    } else if (i == 1) {
        m[n++] = (SH_MENU_ITEM){ "Draw One", CMD_DRAW1, FALSE, !DrawThree, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Draw Three", CMD_DRAW3, FALSE, DrawThree, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "Standard scoring", CMD_STANDARD, FALSE, Scoring == SC_STANDARD, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Vegas scoring", CMD_VEGAS, FALSE, Scoring == SC_VEGAS, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "No scoring", CMD_NOSCORE, FALSE, Scoring == SC_NONE, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "Timed game", CMD_TIMED, FALSE, Timed };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        for (int b = 0; b < BACKS; b++) backs[b] = (SH_MENU_ITEM){ BackNames[b], CMD_BACK + b, FALSE, BackStyle == b, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Card back", 0, .Sub = backs, .SubCount = BACKS };
    } else {
        m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", CMD_HOWTO };
        m[n++] = (SH_MENU_ITEM){ "About Solitaire", CMD_ABOUT };
    }
    ShShowPopupMenu(w, m, n, r.left, r.bottom);
}

static VOID MenuCommand(PSHWINDOW w, int Cmd) { UNREFERENCED_PARAMETER(w); Command(Cmd); }

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    if (k->Code == 0x3C && !k->E0) Command(CMD_DEAL);                      /* F2 */
    else if (k->Ctrl && k->Code == 0x2C) Command(CMD_UNDO);
    else if (k->Code == 0x3B && !k->E0) Command(CMD_HOWTO);                 /* F1 */
    else if (k->Ch == 'h' || k->Ch == 'H') Command(CMD_HINT);
    else if (k->Code == 0x39 && !Won) { DealFromStock(); ShInvalidateWindow(w); }   /* Space deals */
    else if (k->Alt && k->Shift && k->Code == 0x03 && !Won) {      /* Alt+Shift+2: Windows 7's "win now" */
        memset(&G.PileN, 0, sizeof(G.PileN));
        G.StockN = G.WasteN = 0;
        for (int f = 0; f < 4; f++) { for (int r = 0; r < 13; r++) G.Found[f][r] = (UCHAR)(f * 13 + r); G.FoundN[f] = 13; }
        CheckWin();
        ShInvalidateWindow(w);
    }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!SettingsLoaded) LoadSettings();
    Deal();
}

VOID SolitaireInitialize(VOID)
{
    SHWINDOW *w = &SolitaireWindow;
    w->Title = "Solitaire";
    w->Icon = ShIcons.Cards16;
    LONG cw = 14 * 2 + 7 * CW + 6 * GAP;
    w->Rect = MakeRect(150, 50, cw + 2 * FRAME, 560 + TITLE_H + FRAME);
    w->MinW = w->Rect.right - w->Rect.left;
    w->MinH = 420;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
    w->Tick = Tick;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = MenuCommand;
    w->Opened = Opened;
}
