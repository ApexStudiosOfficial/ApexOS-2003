/*
 * games99.c - Apex99's new games, from the Apex Entertainment Pack: FreeCell, Mahjong (the pack's Tile
 * Garden, grown a storey) and War. Each is a window with Windows 2000's look: a menu bar (Game, Help),
 * the playing area and a status bar. The cards are Solitaire's (ShDrawCard, its back from its Options).
 *
 *  FreeCell  all 52 cards face up in eight columns; four free cells hold one card each; build the four
 *            home cells up by suit from the ace. Down a column in alternating colours; as many cards
 *            move at once as the free cells and empty columns allow. Numbered games (1 to 32000).
 *  Mahjong   72 tiles in three storeys; take off pairs of matching tiles that are free (nothing on top,
 *            and nothing to the left or to the right). Hint, Shuffle, Undo.
 *  War       you and the computer split the deck; each turns up a card, the higher takes both. A tie is
 *            war: three face down and one up, the higher takes the lot. Whoever ends with all 52 wins.
 */
#include "shell.h"

SHWINDOW FreeCellWindow, MahjongWindow, WarWindow;

#define MENU_H   21
#define STAT_H   22
#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW   RGB(128, 128, 128)
#define DARK     RGB(64, 64, 64)
#define FELT     RGB(0, 128, 0)
#define CW       SH_CARD_W
#define CH       SH_CARD_H

static ULONG Rng = 1;
static ULONG Rand(ULONG n) { Rng = Rng * 1103515245u + 12345u; return n ? ((Rng >> 16) & 0x7FFF) % n : 0; }
static int Suit(int c) { return c / 13; }
static int Rank(int c) { return c % 13; }
static BOOLEAN Red(int c) { return Suit(c) == 1 || Suit(c) == 2; }

static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}

/* the menu bar (Game, Help) and the status bar every game here has */
enum { GM_MENU = EL_FIRST, GM_AREA = 30 };
static const PCSTR GmNames[2] = { "Game", "Help" };
static RECT GmMenuRect(RECT c, int i)
{
    LONG x = c.left + 3;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, GmNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, GmNames[i]) + 14, MENU_H - 2);
}
static RECT GmArea(RECT c) { return (RECT){ c.left, c.top + MENU_H + 1, c.right, c.bottom - STAT_H }; }
static VOID GmFrame(PSHWINDOW w, PSURFACE s, RECT c, PCSTR Left, PCSTR Right)
{
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, MENU_H + 1), FACE);
    for (int i = 0; i < 2; i++) {
        RECT m = GmMenuRect(c, i);
        if (w->Pressed == GM_MENU + i) Edge(s, m, SHADOW, RGB(255, 255, 255));
        else if (w->Hot == GM_MENU + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, GmNames[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ GmNames[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H - 1, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H, c.right - c.left, 1), RGB(255, 255, 255));
    RECT sb = MakeRect(c.left, c.bottom - STAT_H, c.right - c.left, STAT_H);
    GdiFillRect(s, sb, FACE);
    LONG rw = Right && Right[0] ? FontMeasure(Apxw.FontUi, Right) + 16 : 0;
    RECT p1 = MakeRect(sb.left + 2, sb.top + 3, sb.right - sb.left - 4 - (rw ? rw + 2 : 0), STAT_H - 5);
    Edge(s, p1, SHADOW, RGB(255, 255, 255));
    FontDrawFit(s, Apxw.FontUi, p1.left + 5, p1.top + 13, Left, RGB(0, 0, 0), p1.right - p1.left - 10);
    if (rw) {
        RECT p2 = MakeRect(p1.right + 2, p1.top, rw, p1.bottom - p1.top);
        Edge(s, p2, SHADOW, RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUi, p2.left + 8, p2.top + 13, Right, RGB(0, 0, 0));
    }
}
static int GmHitMenu(RECT c, LONG x, LONG y)
{
    for (int i = 0; i < 2; i++) { RECT r = GmMenuRect(c, i); if (PtInRect(&r, x, y)) return GM_MENU + i; }
    return 0;
}
static VOID GmInfo(PSHWINDOW w, PCSTR Title, PCSTR Text)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(w, Title, Text, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}
static VOID GmWindow(PSHWINDOW w, PCSTR Title, LONG W, LONG H)
{
    w->Title = Title;
    w->Icon = ShIcons.Cards16;
    w->Rect = MakeRect(120, 60, W + 2 * FRAME, H + TITLE_H + FRAME);
    w->MinW = W + 2 * FRAME;
    w->MinH = H + TITLE_H + FRAME;
    w->NoDarkFilter = TRUE;
}

/* ======================================================================== FreeCell */
enum { FC_FREE = 40, FC_HOME = 50, FC_COL = 60, FC_FELT = 200 };          /* FC_COL + col * 32 + index */
enum { FCM_NEW = 1, FCM_SELECT, FCM_RESTART, FCM_UNDO, FCM_EXIT, FCM_HOW, FCM_ABOUT };
typedef struct { signed char Col[8][40]; UCHAR N[8]; signed char Free[4]; signed char Home[4]; } FCSTATE;   /* Home: top rank per suit, -1 none */
static FCSTATE Fc, FcUndo[64];
static ULONG FcUndoN, FcGame;
static int FcSel = -1;                   /* FC_FREE + i, or FC_COL + col (its top card, or a run from it) */
static BOOLEAN FcWon;

#define FC_GAP 11
static LONG FcLeft(RECT a) { return a.left + (a.right - a.left - (8 * CW + 7 * FC_GAP)) / 2; }
static RECT FcFreeRect(RECT a, int i) { return MakeRect(a.left + 8 + i * CW, a.top + 8, CW, CH); }
static RECT FcHomeRect(RECT a, int i) { return MakeRect(a.right - 8 - (4 - i) * CW, a.top + 8, CW, CH); }
static LONG FcFan(RECT a, int col)
{
    LONG room = a.bottom - (a.top + CH + 30) - CH - 6;
    return Fc.N[col] > 1 ? MAX(6L, MIN(24L, room / (Fc.N[col] - 1))) : 24;
}
static RECT FcCardRect(RECT a, int col, int i) { return MakeRect(FcLeft(a) + col * (CW + FC_GAP), a.top + CH + 30 + i * FcFan(a, col), CW, CH); }

static VOID FcDeal(ULONG Game)
{
    FcGame = Game;
    Rng = Game * 2654435761u + 7;
    int deck[52];
    for (int i = 0; i < 52; i++) deck[i] = i;
    for (int i = 51; i > 0; i--) { int j = (int)Rand((ULONG)i + 1), t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    memset(&Fc, 0, sizeof(Fc));
    for (int i = 0; i < 4; i++) { Fc.Free[i] = -1; Fc.Home[i] = -1; }
    for (int i = 0; i < 52; i++) { int col = i % 8; Fc.Col[col][Fc.N[col]++] = (signed char)deck[i]; }
    FcUndoN = 0;
    FcSel = -1;
    FcWon = FALSE;
    ShInvalidateWindow(&FreeCellWindow);
}

static int FcCardsLeft(VOID) { int n = 52; for (int s = 0; s < 4; s++) n -= Fc.Home[s] + 1; return n; }
static VOID FcSnap(VOID) { if (FcUndoN == ARRAYSIZE(FcUndo)) { memmove(FcUndo, FcUndo + 1, sizeof(FcUndo[0]) * (ARRAYSIZE(FcUndo) - 1)); FcUndoN--; } FcUndo[FcUndoN++] = Fc; }
static BOOLEAN FcStacks(int Lower, int Upper) { return Rank(Upper) == Rank(Lower) + 1 && Red(Upper) != Red(Lower); }
static BOOLEAN FcCanHome(int c) { return Fc.Home[Suit(c)] == Rank(c) - 1; }
static int FcFreeCells(VOID) { int n = 0; for (int i = 0; i < 4; i++) n += Fc.Free[i] < 0; return n; }
static int FcEmptyCols(int Except) { int n = 0; for (int i = 0; i < 8; i++) n += i != Except && !Fc.N[i]; return n; }

/* the cards a column can give from its top: the run in order, and how many at most may move to To */
static int FcRun(int col)
{
    int n = Fc.N[col];
    if (!n) return 0;
    int k = 1;
    while (k < n && FcStacks(Fc.Col[col][n - k], Fc.Col[col][n - k - 1])) k++;
    return k;
}
static int FcMaxMove(int ToCol) { return (FcFreeCells() + 1) << FcEmptyCols(ToCol); }

static VOID FcCheckWin(VOID)
{
    if (FcCardsLeft()) return;
    FcWon = TRUE;
    ShPlaySound(SND_NOTIFY);
    GmInfo(&FreeCellWindow, "Game Over", "Congratulations, you win!\n\nPress F2 for another game.");
}

/* the cards that can't be needed any more go home by themselves, as FreeCell does */
static VOID FcAutoHome(VOID)
{
    BOOLEAN moved = TRUE;
    while (moved) {
        moved = FALSE;
        for (int src = 0; src < 12 && !moved; src++) {
            int c = src < 8 ? (Fc.N[src] ? Fc.Col[src][Fc.N[src] - 1] : -1) : Fc.Free[src - 8];
            if (c < 0 || !FcCanHome(c)) continue;
            int r = Rank(c);
            /* safe: both cards of the other colour one lower are home (aces and twos always) */
            BOOLEAN safe = r <= 1;
            if (!safe) {
                int need = 0;
                for (int s = 0; s < 4; s++) if ((s == 1 || s == 2) != Red(c) && Fc.Home[s] >= r - 1) need++;
                safe = need == 2;
            }
            if (!safe) continue;
            Fc.Home[Suit(c)] = (signed char)r;
            if (src < 8) Fc.N[src]--; else Fc.Free[src - 8] = -1;
            moved = TRUE;
        }
    }
    FcCheckWin();
}

/* a move from the selection to a target; FALSE if it isn't allowed */
static BOOLEAN FcMove(int From, int To)
{
    if (From >= FC_FREE && From < FC_FREE + 4) {
        int c = Fc.Free[From - FC_FREE];
        if (c < 0) return FALSE;
        if (To >= FC_HOME && To < FC_HOME + 4) { if (!FcCanHome(c)) return FALSE; FcSnap(); Fc.Home[Suit(c)] = (signed char)Rank(c); Fc.Free[From - FC_FREE] = -1; return TRUE; }
        if (To >= FC_FREE && To < FC_FREE + 4) { if (Fc.Free[To - FC_FREE] >= 0) return FALSE; FcSnap(); Fc.Free[To - FC_FREE] = (signed char)c; Fc.Free[From - FC_FREE] = -1; return TRUE; }
        int col = To - FC_COL;
        if (Fc.N[col] && !FcStacks(c, Fc.Col[col][Fc.N[col] - 1])) return FALSE;
        FcSnap(); Fc.Col[col][Fc.N[col]++] = (signed char)c; Fc.Free[From - FC_FREE] = -1; return TRUE;
    }
    int fc = From - FC_COL;
    if (!Fc.N[fc]) return FALSE;
    int top = Fc.Col[fc][Fc.N[fc] - 1];
    if (To >= FC_HOME && To < FC_HOME + 4) { if (!FcCanHome(top)) return FALSE; FcSnap(); Fc.Home[Suit(top)] = (signed char)Rank(top); Fc.N[fc]--; return TRUE; }
    if (To >= FC_FREE && To < FC_FREE + 4) { if (Fc.Free[To - FC_FREE] >= 0) return FALSE; FcSnap(); Fc.Free[To - FC_FREE] = (signed char)top; Fc.N[fc]--; return TRUE; }
    int tc = To - FC_COL;
    if (tc == fc) return FALSE;
    int run = FcRun(fc), k;
    if (Fc.N[tc]) {                                      /* onto a card: the part of the run that fits */
        int dest = Fc.Col[tc][Fc.N[tc] - 1];
        for (k = 1; k <= run; k++) if (FcStacks(Fc.Col[fc][Fc.N[fc] - k], dest)) break;
        if (k > run || k > FcMaxMove(tc)) return FALSE;
    } else k = MIN(run, FcMaxMove(tc));                  /* into an empty column: as many as may go */
    FcSnap();
    for (int i = 0; i < k; i++) Fc.Col[tc][Fc.N[tc]++] = Fc.Col[fc][Fc.N[fc] - k + i];
    Fc.N[fc] -= (UCHAR)k;
    return TRUE;
}

static VOID FcPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT a = GmArea(c);
    GdiFillRect(s, a, FELT);
    for (int i = 0; i < 4; i++) {
        RECT f = FcFreeRect(a, i), h = FcHomeRect(a, i);
        Edge(s, f, RGB(0, 0, 0), RGB(0, 255, 0));
        Edge(s, h, RGB(0, 0, 0), RGB(0, 255, 0));
        if (Fc.Free[i] >= 0) ShDrawCard(s, f.left, f.top, Fc.Free[i], TRUE);
        if (Fc.Home[i] >= 0) ShDrawCard(s, h.left, h.top, i * 13 + Fc.Home[i], TRUE);
        if (FcSel == FC_FREE + i && Fc.Free[i] >= 0) GdiFillRect(s, MakeRect(f.left + 2, f.top + 2, CW - 4, 4), RGB(0, 0, 128));
    }
    /* the king in the middle looks the way the selection goes: the Apex mark */
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect((a.left + a.right) / 2 - 24, a.top + 30, 48, 48), 255);
    for (int col = 0; col < 8; col++) {
        RECT base = FcCardRect(a, col, 0);
        if (!Fc.N[col]) Edge(s, base, RGB(0, 0, 0), RGB(0, 255, 0));
        for (int i = 0; i < Fc.N[col]; i++) {
            RECT r = FcCardRect(a, col, i);
            ShDrawCard(s, r.left, r.top, Fc.Col[col][i], TRUE);
        }
        if (FcSel == FC_COL + col && Fc.N[col]) {            /* the selected card: inverted, as FreeCell shows it */
            RECT r = FcCardRect(a, col, Fc.N[col] - 1);
            GdiFillRect(s, MakeRect(r.left + 2, r.top + 2, CW - 4, 4), RGB(0, 0, 128));
            GdiFillRect(s, MakeRect(r.left + 2, r.bottom - 6, CW - 4, 4), RGB(0, 0, 128));
        }
    }
    CHAR l[64], r[40];
    _snprintf(l, sizeof(l), FcWon ? "You won! Press F2 for another game." : FcSel >= 0 ? "Click where the card goes." : "Cards Left: %d", FcCardsLeft());
    _snprintf(r, sizeof(r), "Game #%u", FcGame);
    GmFrame(w, s, c, l, r);
}

static int FcHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = GmHitMenu(c, x, y);
    if (m) return m;
    RECT a = GmArea(c), r;
    for (int i = 0; i < 4; i++) {
        r = FcFreeRect(a, i); if (PtInRect(&r, x, y)) return FC_FREE + i;
        r = FcHomeRect(a, i); if (PtInRect(&r, x, y)) return FC_HOME + i;
    }
    for (int col = 0; col < 8; col++) {
        RECT top = FcCardRect(a, col, 0), bot = FcCardRect(a, col, MAX(Fc.N[col] - 1, 0));
        RECT all = { top.left, top.top, top.right, bot.bottom };
        if (PtInRect(&all, x, y)) return FC_COL + col;
    }
    return PtInRect(&a, x, y) ? FC_FELT : 0;
}

static VOID FcMenu(PSHWINDOW w, int i)
{
    static SH_MENU_ITEM m[8];
    ULONG n = 0;
    if (i == 0) {
        m[n++] = (SH_MENU_ITEM){ "New Game\tF2", FCM_NEW };
        m[n++] = (SH_MENU_ITEM){ "Restart Game", FCM_RESTART };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "Undo\tCtrl+Z", FCM_UNDO, !FcUndoN };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "Exit", FCM_EXIT };
    } else {
        m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", FCM_HOW };
        m[n++] = (SH_MENU_ITEM){ NULL, 0 };
        m[n++] = (SH_MENU_ITEM){ "About FreeCell", FCM_ABOUT };
    }
    RECT r = GmMenuRect(ShClientRect(w), i);
    ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
}

static VOID FcCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case FCM_NEW: FcDeal(1 + (ULONG)(KeQueryTickCount() % 32000)); break;
    case FCM_RESTART: FcDeal(FcGame); break;
    case FCM_UNDO: if (FcUndoN) { Fc = FcUndo[--FcUndoN]; FcSel = -1; FcWon = FALSE; } break;
    case FCM_EXIT: ShRequestClose(w); return;
    case FCM_HOW: GmInfo(w, "How to Play FreeCell", "Move all the cards to the four home cells, building each suit up from the ace to the king.\n\n"
                         "Click a card, then click where it goes. Down the columns, put a card on one a rank higher of the other colour. "
                         "Each free cell (top left) holds one card; any card can go into an empty column.\n\n"
                         "Several cards in order move at once when there are enough free cells and empty columns. "
                         "Double-click a card to send it to a free cell."); return;
    case FCM_ABOUT: GmInfo(w, "About FreeCell", "FreeCell\nfrom the Apex Entertainment Pack, for ApexOS 2003\n\nCopyright (C) 1999 ApexSoft"); return;
    }
    ShInvalidateWindow(w);
}

static VOID FcClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= GM_MENU && id < GM_MENU + 2) { FcMenu(w, id - GM_MENU); return; }
    if (FcWon) return;
    if (Dbl && id >= FC_COL && id < FC_COL + 8) {            /* double-click: to a free cell (or home) */
        FcSel = -1;
        int col = id - FC_COL;
        if (Fc.N[col] && FcCanHome(Fc.Col[col][Fc.N[col] - 1])) FcMove(id, FC_HOME);
        else for (int i = 0; i < 4; i++) if (Fc.Free[i] < 0) { FcMove(id, FC_FREE + i); break; }
        FcAutoHome();
    } else if (FcSel < 0) {
        if ((id >= FC_FREE && id < FC_FREE + 4 && Fc.Free[id - FC_FREE] >= 0) || (id >= FC_COL && id < FC_COL + 8 && Fc.N[id - FC_COL])) FcSel = id;
    } else if (id == FcSel || id == FC_FELT) FcSel = -1;
    else if (id >= FC_FREE && id < FC_COL + 8) {
        if (FcMove(FcSel, id)) { FcSel = -1; FcAutoHome(); }
        else {
            ShDing();
            if ((id >= FC_FREE && id < FC_FREE + 4 && Fc.Free[id - FC_FREE] >= 0) || (id >= FC_COL && id < FC_COL + 8 && Fc.N[id - FC_COL])) FcSel = id;
        }
    }
    ShInvalidateWindow(w);
}

static VOID FcKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x3C && !k->E0) FcCommand(w, FCM_NEW);           /* F2 */
    else if (k->Code == 0x3B && !k->E0) FcCommand(w, FCM_HOW);      /* F1 */
    else if (k->Ctrl && k->Code == 0x2C) FcCommand(w, FCM_UNDO);    /* Ctrl+Z */
    else if (k->Code == 0x01 && !k->E0) { FcSel = -1; ShInvalidateWindow(w); }
}

static VOID FcOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); FcDeal(1 + (ULONG)(KeQueryTickCount() % 32000)); }

/* ======================================================================== Mahjong */
#define TW 38
#define TH 50
#define TD 5                             /* a tile's edge, each storey */
#define NTILE 76
enum { MJ_TILE = 40, MJ_FELT = 200 };
enum { MJM_NEW = 1, MJM_UNDO, MJM_HINT, MJM_SHUFFLE, MJM_EXIT, MJM_HOW, MJM_ABOUT };
typedef struct { signed char X, Y, Z, Face; } TILE;           /* Face -1: taken off */
static TILE Tile[NTILE], TileUndo[NTILE];
static int MjSel = -1, MjHintA = -1, MjHintB = -1, MjLeft;
static BOOLEAN MjUndoOk, MjStuck;

static VOID MjLayout(VOID)
{
    int i = 0;
    for (int y = 0; y < 6; y++) for (int x = 0; x < 8; x++) Tile[i++] = (TILE){ (signed char)x, (signed char)y, 0, 0 };
    for (int y = 0; y < 4; y++) for (int x = 0; x < 6; x++) Tile[i++] = (TILE){ (signed char)(x + 1), (signed char)(y + 1), 1, 0 };
    for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) Tile[i++] = (TILE){ (signed char)(x + 3), (signed char)(y + 2), 2, 0 };
}
static BOOLEAN MjAt(int x, int y, int z, const signed char *Gone)
{
    for (int i = 0; i < NTILE; i++) if (!Gone[i] && Tile[i].X == x && Tile[i].Y == y && Tile[i].Z == z) return TRUE;
    return FALSE;
}
static BOOLEAN MjFree(int i, const signed char *Gone)
{
    TILE *t = &Tile[i];
    if (MjAt(t->X, t->Y, t->Z + 1, Gone)) return FALSE;
    return !MjAt(t->X - 1, t->Y, t->Z, Gone) || !MjAt(t->X + 1, t->Y, t->Z, Gone);
}
static VOID MjGone(signed char *g) { for (int i = 0; i < NTILE; i++) g[i] = Tile[i].Face < 0; }

/* faces for the tiles still there such that they can all come off: pairs of free places are taken in turn (as a
   player would) and given the same face, so every deal (and every Shuffle) can be won */
static BOOLEAN MjFaces(VOID)
{
    signed char gone[NTILE];
    int faces[NTILE], nf = 0;
    MjGone(gone);
    for (int i = 0; i < NTILE; i++) if (!gone[i]) faces[nf++] = Tile[i].Face;
    for (int tries = 0; tries < 60; tries++) {
        signed char g[NTILE];
        memcpy(g, gone, sizeof(g));
        int pairs[NTILE / 2], np = 0, f2[NTILE];
        memcpy(f2, faces, sizeof(int) * nf);
        for (int a = 0; a < nf; a++) for (int b = a + 1; b < nf; b++) if (f2[a] >= 0 && f2[a] == f2[b]) { pairs[np++] = f2[a]; f2[a] = f2[b] = -1; break; }
        for (int a = np - 1; a > 0; a--) { int b = (int)Rand((ULONG)a + 1), t = pairs[a]; pairs[a] = pairs[b]; pairs[b] = t; }
        int left = nf, k = 0;
        while (left > 0) {
            int fr[NTILE], nfr = 0;
            for (int i = 0; i < NTILE; i++) if (!g[i] && MjFree(i, g)) fr[nfr++] = i;
            if (nfr < 2) break;
            int a = (int)Rand((ULONG)nfr), b = (int)Rand((ULONG)nfr - 1);
            if (b >= a) b++;
            Tile[fr[a]].Face = Tile[fr[b]].Face = (signed char)pairs[k++];
            g[fr[a]] = g[fr[b]] = 1;
            left -= 2;
        }
        if (!left) return TRUE;
    }
    return FALSE;
}
static VOID MjNew(VOID)
{
    Rng = (ULONG)KeQueryTickCount() * 2654435761u + 1;
    MjLayout();
    for (int i = 0; i < NTILE; i++) Tile[i].Face = (signed char)(i / 4);      /* 19 faces, four of each */
    MjFaces();
    MjLeft = NTILE;
    MjSel = MjHintA = MjHintB = -1;
    MjUndoOk = MjStuck = FALSE;
    ShInvalidateWindow(&MahjongWindow);
}
static BOOLEAN MjFindPair(int *A, int *B)
{
    signed char g[NTILE];
    MjGone(g);
    for (int a = 0; a < NTILE; a++) {
        if (g[a] || !MjFree(a, g)) continue;
        for (int b = a + 1; b < NTILE; b++) if (!g[b] && Tile[b].Face == Tile[a].Face && MjFree(b, g)) { *A = a; *B = b; return TRUE; }
    }
    return FALSE;
}

static LONG MjOx(RECT a) { return a.left + (a.right - a.left - 8 * TW) / 2; }
static LONG MjOy(RECT a) { return a.top + (a.bottom - a.top - 6 * TH) / 2 + TD; }
static RECT MjRect(RECT a, int i) { TILE *t = &Tile[i]; return MakeRect(MjOx(a) + t->X * TW + t->Z * TD, MjOy(a) + t->Y * TH - t->Z * TD, TW - 2, TH - 2); }

/* the faces: nine of "pebbles" (one to nine dots), nine of "reeds" (one to nine stems), and the flower */
static VOID MjFace(PSURFACE s, RECT r, int f)
{
    static const signed char pos[9][9][2] = {
        { {1, 1} }, { {0, 0}, {2, 2} }, { {0, 0}, {1, 1}, {2, 2} }, { {0, 0}, {2, 0}, {0, 2}, {2, 2} }, { {0, 0}, {2, 0}, {1, 1}, {0, 2}, {2, 2} },
        { {0, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {2, 2} }, { {0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2}, {2, 2} },
        { {0, 0}, {1, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2} }, { {0, 0}, {1, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2} } };
    LONG x = r.left + 4, y = r.top + 5;
    if (f == 18) {                                              /* the flower */
        static const ULONG pet[4] = { RGB(255, 0, 0), RGB(255, 0, 255), RGB(255, 0, 0), RGB(255, 0, 255) };
        LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        for (int k = 0; k < 4; k++) GdiRoundRect(s, MakeRect(cx - 5 + (k == 1 ? 6 : k == 3 ? -6 : 0), cy - 5 + (k == 0 ? -6 : k == 2 ? 6 : 0), 10, 10), 5, pet[k], pet[k]);
        GdiRoundRect(s, MakeRect(cx - 3, cy - 3, 6, 6), 3, RGB(255, 255, 0), RGB(255, 255, 0));
        GdiFillRect(s, MakeRect(cx - 1, cy + 9, 2, 10), RGB(0, 128, 0));
        return;
    }
    int n = f % 9 + 1;
    if (f < 9) {
        static const ULONG cols[3] = { RGB(255, 0, 0), RGB(0, 0, 255), RGB(0, 128, 0) };
        for (int k = 0; k < n; k++) {
            LONG cx = x + 3 + pos[n - 1][k][0] * 10, cy = y + 4 + pos[n - 1][k][1] * 13;
            GdiRoundRect(s, MakeRect(cx, cy, 9, 9), 4, cols[(k + f) % 3], cols[(k + f) % 3]);
            GdiRoundFrame(s, MakeRect(cx, cy, 9, 9), 4, RGB(0, 0, 0));
        }
    } else {
        for (int k = 0; k < n; k++) {
            LONG cx = x + 2 + (k % 5) * 6 + (n > 5 && k >= 5 ? 3 : 0), cy = y + 3 + (n > 5 ? (k / 5) * 18 : 8);
            GdiFillRect(s, MakeRect(cx, cy, 4, 16), RGB(0, 128, 0));
            GdiFillRect(s, MakeRect(cx, cy + 7, 4, 1), RGB(0, 0, 0));
            GdiFillRect(s, MakeRect(cx + 1, cy, 2, 1), RGB(0, 255, 0));
        }
    }
}

static VOID MjPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT a = GmArea(c);
    GdiFillRect(s, a, RGB(0, 128, 128));
    /* storey by storey, left to right, back to front: the edges show below and to the left */
    for (int z = 0; z < 3; z++)
        for (int i = 0; i < NTILE; i++) {
            if (Tile[i].Z != z || Tile[i].Face < 0) continue;
            RECT r = MjRect(a, i);
            for (int d = TD; d > 0; d--) {                       /* the edge */
                RECT e = MakeRect(r.left - d, r.top + d, r.right - r.left, r.bottom - r.top);
                GdiFillRect(s, e, d == TD ? RGB(0, 0, 0) : RGB(192, 192, 192));
            }
            BOOLEAN sel = i == MjSel, hint = i == MjHintA || i == MjHintB;
            GdiFillRect(s, r, sel ? RGB(255, 255, 0) : hint ? RGB(0, 255, 255) : RGB(255, 255, 255));
            Edge(s, r, RGB(0, 0, 0), RGB(0, 0, 0));
            MjFace(s, r, Tile[i].Face);
        }
    CHAR l[80], rr[40];
    if (!MjLeft) strcpy(l, "You cleared the garden! Press F2 for a new game.");
    else if (MjStuck) strcpy(l, "No more pairs can come off. Try Shuffle or Undo.");
    else strcpy(l, MjSel >= 0 ? "Click the matching tile." : "Take off pairs of matching free tiles.");
    _snprintf(rr, sizeof(rr), "Tiles left: %d", MjLeft);
    GmFrame(w, s, c, l, rr);
}

static int MjHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = GmHitMenu(c, x, y);
    if (m) return m;
    RECT a = GmArea(c);
    for (int z = 2; z >= 0; z--)                              /* the top storey first */
        for (int i = 0; i < NTILE; i++) {
            if (Tile[i].Z != z || Tile[i].Face < 0) continue;
            RECT r = MjRect(a, i);
            if (PtInRect(&r, x, y)) return MJ_TILE + i;
        }
    return PtInRect(&a, x, y) ? MJ_FELT : 0;
}

static VOID MjCheck(VOID)
{
    int a, b;
    MjStuck = MjLeft && !MjFindPair(&a, &b);
    if (!MjLeft) { ShPlaySound(SND_NOTIFY); GmInfo(&MahjongWindow, "Mahjong", "You cleared the garden! Well done.\n\nPress F2 for a new game."); }
}

static VOID MjCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case MJM_NEW: MjNew(); break;
    case MJM_UNDO: if (MjUndoOk) { memcpy(Tile, TileUndo, sizeof(Tile)); MjLeft += 2; MjUndoOk = FALSE; MjSel = MjHintA = MjHintB = -1; MjCheck(); } break;
    case MJM_HINT: { int a, b; if (MjFindPair(&a, &b)) { MjHintA = a; MjHintB = b; } else ShDing(); break; }
    case MJM_SHUFFLE: if (MjLeft) { MjFaces(); MjSel = MjHintA = MjHintB = -1; MjUndoOk = FALSE; MjCheck(); } break;
    case MJM_EXIT: ShRequestClose(w); return;
    case MJM_HOW: GmInfo(w, "How to Play Mahjong", "Take all the tiles off the board in pairs.\n\nClick two tiles with the same picture to take them off. "
                         "A tile can come off when it's free: nothing on top of it, and no tile next to it on the left or on the right.\n\n"
                         "Hint (H) shows a pair that can come off; Shuffle mixes the tiles that are left."); return;
    case MJM_ABOUT: GmInfo(w, "About Mahjong", "Mahjong\nfrom the Apex Entertainment Pack's Tile Garden, for ApexOS 2003\n\nCopyright (C) 1999 ApexSoft"); return;
    }
    ShInvalidateWindow(w);
}

static VOID MjClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= GM_MENU && id < GM_MENU + 2) {
        static SH_MENU_ITEM m[8];
        ULONG n = 0;
        if (id == GM_MENU) {
            m[n++] = (SH_MENU_ITEM){ "New Game\tF2", MJM_NEW };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Undo\tCtrl+Z", MJM_UNDO, !MjUndoOk };
            m[n++] = (SH_MENU_ITEM){ "Hint\tH", MJM_HINT, !MjLeft };
            m[n++] = (SH_MENU_ITEM){ "Shuffle", MJM_SHUFFLE, !MjLeft };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Exit", MJM_EXIT };
        } else {
            m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", MJM_HOW };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "About Mahjong", MJM_ABOUT };
        }
        RECT r = GmMenuRect(ShClientRect(w), id - GM_MENU);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
        return;
    }
    MjHintA = MjHintB = -1;
    if (id >= MJ_TILE && id < MJ_TILE + NTILE) {
        int i = id - MJ_TILE;
        signed char g[NTILE];
        MjGone(g);
        if (!MjFree(i, g)) ShDing();
        else if (MjSel < 0 || MjSel == i) MjSel = MjSel == i ? -1 : i;
        else if (Tile[MjSel].Face == Tile[i].Face) {
            memcpy(TileUndo, Tile, sizeof(Tile));
            MjUndoOk = TRUE;
            Tile[MjSel].Face = Tile[i].Face = -1;
            MjLeft -= 2;
            MjSel = -1;
            MjCheck();
        } else MjSel = i;
    } else MjSel = -1;
    ShInvalidateWindow(w);
}

static VOID MjKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x3C && !k->E0) MjCommand(w, MJM_NEW);
    else if (k->Code == 0x3B && !k->E0) MjCommand(w, MJM_HOW);
    else if (k->Ctrl && k->Code == 0x2C) MjCommand(w, MJM_UNDO);
    else if (k->Ch == 'h' || k->Ch == 'H') MjCommand(w, MJM_HINT);
}
static VOID MjOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); MjNew(); }

/* ======================================================================== War */
enum { WR_YOU = 40, WR_FELT = 200 };
enum { WRM_NEW = 1, WRM_EXIT, WRM_HOW, WRM_ABOUT };
static UCHAR You[52], Cpu[52];
static int YouN, CpuN;
static UCHAR Pot[52];                    /* the cards on the table this turn, in the order they were put down */
static int PotN, ShowYou = -1, ShowCpu = -1, WarDepth;
static CHAR WarMsg[96];
static BOOLEAN WarOver;

static VOID WrDeal(VOID)
{
    Rng = (ULONG)KeQueryTickCount() * 2246822519u + 3;
    int deck[52];
    for (int i = 0; i < 52; i++) deck[i] = i;
    for (int i = 51; i > 0; i--) { int j = (int)Rand((ULONG)i + 1), t = deck[i]; deck[i] = deck[j]; deck[j] = t; }
    YouN = CpuN = 0;
    for (int i = 0; i < 52; i++) { if (i & 1) Cpu[CpuN++] = (UCHAR)deck[i]; else You[YouN++] = (UCHAR)deck[i]; }
    PotN = 0;
    ShowYou = ShowCpu = -1;
    WarDepth = 0;
    WarOver = FALSE;
    strcpy(WarMsg, "Click your deck to turn up a card.");
    ShInvalidateWindow(&WarWindow);
}
static int Pop(UCHAR *Pile, int *N) { int c = Pile[0]; memmove(Pile, Pile + 1, (size_t)(--*N)); return c; }
static VOID Push(UCHAR *Pile, int *N, int Card) { Pile[(*N)++] = (UCHAR)Card; }
static int WarRank(int c) { return Rank(c) == 0 ? 14 : Rank(c) + 1; }  /* 2..14: aces high */

static VOID WrTurn(VOID)
{
    static const PCSTR names[] = { "", "", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine", "Ten", "Jack", "Queen", "King", "Ace" };
    if (WarOver) return;
    if (!WarDepth) PotN = 0;
    if (!YouN || !CpuN) return;
    int y = Pop(You, &YouN), k = Pop(Cpu, &CpuN);
    Pot[PotN++] = (UCHAR)y; Pot[PotN++] = (UCHAR)k;
    ShowYou = y; ShowCpu = k;
    int ry = WarRank(y), rk = WarRank(k);
    if (ry == rk) {                                       /* war: three down each (as many as there are), then one up */
        for (int i = 0; i < 3 && YouN > 1; i++) Pot[PotN++] = (UCHAR)Pop(You, &YouN);
        for (int i = 0; i < 3 && CpuN > 1; i++) Pot[PotN++] = (UCHAR)Pop(Cpu, &CpuN);
        WarDepth++;
        _snprintf(WarMsg, sizeof(WarMsg), "War! Two %ss. Three cards each go face down. Click to turn up the next.", names[ry]);
        ShPlaySound(SND_EXCLAIM);
        if (!YouN || !CpuN) { WarDepth = 0; }
        return;
    }
    BOOLEAN youWin = ry > rk;
    for (int i = 0; i < PotN; i++) { if (youWin) Push(You, &YouN, Pot[i]); else Push(Cpu, &CpuN, Pot[i]); }
    _snprintf(WarMsg, sizeof(WarMsg), "%s %s beats %s: %s %d cards.", youWin ? "Your" : "The computer's", names[youWin ? ry : rk],
              names[youWin ? rk : ry], youWin ? "you take" : "it takes", PotN);
    PotN = 0;
    WarDepth = 0;
    if (!CpuN || !YouN) {
        WarOver = TRUE;
        strcpy(WarMsg, CpuN ? "The computer has all the cards. Press F2 to play again." : "You have all 52 cards - you win the war! Press F2 to play again.");
        ShPlaySound(CpuN ? SND_EXCLAIM : SND_NOTIFY);
    }
}

static RECT WrPile(RECT a, BOOLEAN Cpu_) { return MakeRect(a.left + 40, Cpu_ ? a.top + 24 : a.bottom - 24 - CH, CW, CH); }
static RECT WrShow(RECT a, BOOLEAN Cpu_) { return MakeRect((a.left + a.right) / 2 - CW / 2, Cpu_ ? a.top + 24 : a.bottom - 24 - CH, CW, CH); }

static VOID WrPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT a = GmArea(c);
    GdiFillRect(s, a, FELT);
    CHAR b[64];
    for (int side = 0; side < 2; side++) {
        BOOLEAN cpu = side == 0;
        RECT p = WrPile(a, cpu), sh = WrShow(a, cpu);
        int n = cpu ? CpuN : YouN;
        if (n) for (int k = MIN(n - 1, 4); k >= 0; k--) ShDrawCard(s, p.left - k * 2, p.top - k * 2, 0, FALSE);
        else Edge(s, p, RGB(0, 0, 0), RGB(0, 255, 0));
        _snprintf(b, sizeof(b), "%s: %d card%s", cpu ? "Computer" : "You", n, n == 1 ? "" : "s");
        FontDraw(s, Apxw.FontUiBold, p.right + 14, p.top + CH / 2 + 5, b, RGB(255, 255, 255));
        int shown = cpu ? ShowCpu : ShowYou;
        if (shown >= 0) {
            for (int k = 0; k < WarDepth * 3 && k < 9; k++) ShDrawCard(s, sh.left + 40 + k * 14, sh.top, 0, FALSE);   /* the war's face-down cards */
            ShDrawCard(s, sh.left, sh.top, shown, TRUE);
        }
    }
    LONG tw = FontMeasure(Apxw.FontUiBold, WarMsg);
    FontDraw(s, Apxw.FontUiBold, MAX(a.left + 10, (a.left + a.right) / 2 - tw / 2), (a.top + a.bottom) / 2 + 5, WarMsg, RGB(255, 255, 0));
    _snprintf(b, sizeof(b), "You %d - %d Computer", YouN, CpuN);
    GmFrame(w, s, c, WarOver ? "Game over" : "Click your deck (or press Space) to play a card.", b);
}

static int WrHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = GmHitMenu(c, x, y);
    if (m) return m;
    RECT a = GmArea(c), p = InflateRectR(WrPile(a, FALSE), 8);
    if (PtInRect(&p, x, y)) return WR_YOU;
    return PtInRect(&a, x, y) ? WR_FELT : 0;
}

static VOID WrCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case WRM_NEW: WrDeal(); break;
    case WRM_EXIT: ShRequestClose(w); return;
    case WRM_HOW: GmInfo(w, "How to Play War", "You and the computer each have half the deck. Click your deck: you each turn up a card, "
                         "and the higher card (aces are high) takes both.\n\nWhen the cards are the same, it's war: three cards each go face "
                         "down and the next ones up decide who takes them all.\n\nWhoever ends up with all 52 cards wins."); return;
    case WRM_ABOUT: GmInfo(w, "About War", "War\nfrom the Apex Entertainment Pack, for ApexOS 2003\n\nCopyright (C) 1999 ApexSoft"); return;
    }
    ShInvalidateWindow(w);
}

static VOID WrClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= GM_MENU && id < GM_MENU + 2) {
        static SH_MENU_ITEM m[6];
        ULONG n = 0;
        if (id == GM_MENU) { m[n++] = (SH_MENU_ITEM){ "New Game\tF2", WRM_NEW }; m[n++] = (SH_MENU_ITEM){ NULL, 0 }; m[n++] = (SH_MENU_ITEM){ "Exit", WRM_EXIT }; }
        else { m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", WRM_HOW }; m[n++] = (SH_MENU_ITEM){ NULL, 0 }; m[n++] = (SH_MENU_ITEM){ "About War", WRM_ABOUT }; }
        RECT r = GmMenuRect(ShClientRect(w), id - GM_MENU);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
        return;
    }
    if (id == WR_YOU) WrTurn();
    ShInvalidateWindow(w);
}

static VOID WrKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x3C && !k->E0) WrCommand(w, WRM_NEW);
    else if (k->Code == 0x3B && !k->E0) WrCommand(w, WRM_HOW);
    else if (k->Code == 0x39 || k->Code == 0x1C) { WrTurn(); ShInvalidateWindow(w); }
}
static VOID WrOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); WrDeal(); }

/* ======================================================================== */
VOID Games99Initialize(VOID)
{
    SHWINDOW *w = &FreeCellWindow;
    GmWindow(w, "FreeCell", 8 * CW + 7 * FC_GAP + 40, 560);
    w->Paint = FcPaint; w->HitTest = FcHitTest; w->Click = FcClick; w->Key = FcKey; w->MenuCommand = FcCommand; w->Opened = FcOpened;
    ShRegisterWindow(w);
    w = &MahjongWindow;
    GmWindow(w, "Mahjong", 8 * TW + 80, 6 * TH + 100);
    w->Paint = MjPaint; w->HitTest = MjHitTest; w->Click = MjClick; w->Key = MjKey; w->MenuCommand = MjCommand; w->Opened = MjOpened;
    ShRegisterWindow(w);
    w = &WarWindow;
    GmWindow(w, "War", 600, 420);
    w->Paint = WrPaint; w->HitTest = WrHitTest; w->Click = WrClick; w->Key = WrKey; w->MenuCommand = WrCommand; w->Opened = WrOpened;
    ShRegisterWindow(w);
}
