/*
 * backgamn.c - Apex Backgammon (on the Apex Board Games CD): the oldest board game there is, against the
 * computer. Roll the dice, then move your white checkers home (the bottom right, round to the left
 * and up) and bear them off; the computer, with red, goes the other way. A lone checker that's hit goes
 * to the bar and must come back in before anything else moves. Doubles move four times. First to bear
 * off all fifteen wins - a gammon (two games) if the other hasn't borne any off.
 * Click a checker, then where it goes (the places it can go light up); double-click a checker to move
 * it by the higher die. The computer plays at Beginner or Expert strength. Your games won and lost are in
 * BACKGAMN.INI in your folder.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"
typedef signed char SCHAR;

/* points 1..24 from my side: I (+) move 24 -> 1 and bear off below 1; the computer (-) moves 1 -> 24 */
typedef struct { SCHAR P[26]; int Bar[2], Off[2]; } POS;     /* P[i] > 0: mine; < 0: theirs. Bar/Off [0] mine [1] theirs */
static POS G;
static int Dice[4], NDice, Used[4];
static int Turn;                        /* 0 me, 1 them */
static BOOLEAN Rolled, Over;
static int Winner, Points;
static int Sel = -1;                    /* the point picked (25 = the bar) */
static int Skill = 1;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static WCHAR Ini[260];
static ULONGLONG AiAt, RollAnim;
static POS Undo; static int UndoUsed[4]; static BOOLEAN CanUndo;
static CHAR Note[100];

static VOID NewGame(VOID)
{
    memset(&G, 0, sizeof(G));
    G.P[24] = 2; G.P[13] = 5; G.P[8] = 3; G.P[6] = 5;
    G.P[1] = -2; G.P[12] = -5; G.P[17] = -3; G.P[19] = -5;
    Over = FALSE; Rolled = FALSE; NDice = 0; Sel = -1; CanUndo = FALSE;
    /* who starts: each rolls one die */
    int a, b; do { a = (int)PkRand(6) + 1; b = (int)PkRand(6) + 1; } while (a == b);
    Turn = a > b ? 0 : 1;
    Dice[0] = MAX(a, b); Dice[1] = MIN(a, b); NDice = 2; Used[0] = Used[1] = 0; Rolled = TRUE;
    _snprintf(Note, sizeof(Note), Turn ? "The computer rolled %d to your %d, and goes first." : "You rolled %d to the computer's %d: you go first.", Turn ? b : a, Turn ? a : b);
    AiAt = KeQueryTickCount() + 1500; RollAnim = KeQueryTickCount();
}
/* ------------------------------------------------------------ the rules, for side s (0 me, 1 them) */
static int Own(POS *p, int i, int s) { return s ? -p->P[i] : p->P[i]; }
static BOOLEAN AllHome(POS *p, int s)
{
    if (p->Bar[s]) return FALSE;
    for (int i = 1; i <= 24; i++) if (Own(p, i, s) > 0 && (s ? i < 19 : i > 6)) return FALSE;
    return TRUE;
}
/* where a checker from 'from' (25 = the bar) goes with die d; 0 = borne off; -1 = can't */
static int Dest(POS *p, int s, int from, int d)
{
    if (p->Bar[s] && from != 25) return -1;
    if (from == 25) { int to = s ? d : 25 - d; return Own(p, to, s) >= -1 ? to : -1; }
    if (Own(p, from, s) <= 0) return -1;
    int to = s ? from + d : from - d;
    if (to >= 1 && to <= 24) return Own(p, to, s) >= -1 ? to : -1;
    if (!AllHome(p, s)) return -1;
    /* bearing off: exactly, or with a bigger die from the furthest point */
    int dist = s ? 25 - from : from;
    if (d == dist) return 0;
    if (d > dist) { for (int i = 1; i <= 24; i++) if (Own(p, i, s) > 0) { int di = s ? 25 - i : i; if (di > dist) return -1; } return 0; }
    return -1;
}
static VOID Apply(POS *p, int s, int from, int to)
{
    SCHAR one = (SCHAR)(s ? -1 : 1);
    if (from == 25) p->Bar[s]--; else p->P[from] -= one;
    if (to == 0) { p->Off[s]++; return; }
    if (Own(p, to, s) == -1) { p->P[to] = 0; p->Bar[1 - s]++; }    /* a hit */
    p->P[to] += one;
}
static BOOLEAN AnyMove(POS *p, int s, int d)
{
    if (Dest(p, s, 25, d) >= 0 && p->Bar[s]) return TRUE;
    for (int i = 1; i <= 24; i++) if (Dest(p, s, i, d) >= 0) return TRUE;
    return FALSE;
}
/* the most dice that can be used from here (the rules say you must use as many as you can) */
static int MaxUse(POS *p, int s, const int *ds, const int *used, int n, int depth)
{
    int best = depth;
    for (int k = 0; k < n; k++) {
        if (used[k]) continue;
        for (int from = 1; from <= 25; from++) {
            if (from == 25 && !p->Bar[s]) continue;
            int to = Dest(p, s, from, ds[k]);
            if (to < 0) continue;
            POS q = *p; int u[4]; memcpy(u, used, sizeof(u)); u[k] = 1;
            Apply(&q, s, from, to);
            int m = MaxUse(&q, s, ds, u, n, depth + 1);
            if (m > best) best = m;
            if (best == n) return best;
        }
    }
    return best;
}
static int Remaining(VOID) { int n = 0; for (int k = 0; k < NDice; k++) n += !Used[k]; return n; }
static BOOLEAN CanUseAny(VOID) { for (int k = 0; k < NDice; k++) if (!Used[k] && AnyMove(&G, Turn, Dice[k])) return TRUE; return FALSE; }
/* is moving from->with die k allowed (it must keep the most dice usable) */
static BOOLEAN Legal(int from, int k)
{
    if (Used[k]) return FALSE;
    int to = Dest(&G, Turn, from, Dice[k]);
    if (to < 0) return FALSE;
    int can = MaxUse(&G, Turn, Dice, Used, NDice, 0);
    POS q = G; int u[4]; memcpy(u, Used, sizeof(u)); u[k] = 1;
    Apply(&q, Turn, from, to);
    if (MaxUse(&q, Turn, Dice, u, NDice, 1) < can) return FALSE;
    /* with two different dice and only one usable, the higher one must be used */
    if (NDice == 2 && can == 1 && Dice[0] != Dice[1]) { int other = 1 - k; if (Dice[other] > Dice[k]) { for (int f = 1; f <= 25; f++) if (Dest(&G, Turn, f, Dice[other]) >= 0 && (f != 25 || G.Bar[Turn])) return FALSE; } }
    return TRUE;
}
static VOID Roll(VOID)
{
    int a = (int)PkRand(6) + 1, b = (int)PkRand(6) + 1;
    if (a == b) { NDice = 4; Dice[0] = Dice[1] = Dice[2] = Dice[3] = a; }
    else { NDice = 2; Dice[0] = MAX(a, b); Dice[1] = MIN(a, b); }
    memset(Used, 0, sizeof(Used));
    Rolled = TRUE; RollAnim = KeQueryTickCount(); CanUndo = FALSE;
    Undo = G; memcpy(UndoUsed, Used, sizeof(Used));
}
static VOID CheckWin(VOID)
{
    for (int s = 0; s < 2; s++) if (G.Off[s] == 15) {
        Over = TRUE; Winner = s;
        Points = G.Off[1 - s] ? 1 : 2;
        PkIniSetInt(Ini, s ? "Lost" : "Won", PkIniInt(Ini, s ? "Lost" : "Won", 0) + 1);
        _snprintf(Note, sizeof(Note), s ? (Points == 2 ? "The computer wins a gammon (two games)." : "The computer wins.") : (Points == 2 ? "You win a gammon (two games)!" : "You win!"));
        ShPlaySound(s ? SND_DING : SND_ASTERISK);
    }
}
static VOID EndTurn(VOID)
{
    CheckWin();
    if (Over) return;
    Turn = 1 - Turn; Rolled = FALSE; NDice = 0; Sel = -1; CanUndo = FALSE;
    if (Turn == 1) { AiAt = KeQueryTickCount() + 700; Note[0] = 0; }
    else strcpy(Note, "Your turn: click the dice (or press R) to roll.");
}
static VOID AfterMove(VOID)
{
    CheckWin();
    if (Over) return;
    if (!Remaining() || !CanUseAny()) {
        if (Turn == 0 && Remaining() && !CanUseAny()) strcpy(Note, "No more moves can be made with these dice.");
        if (Turn == 0) { AiAt = KeQueryTickCount() + 900; }    /* a moment to see the last move */
        else EndTurn();
    }
}
static BOOLEAN MoveMine(int from, int to)
{
    for (int k = 0; k < NDice; k++) if (!Used[k] && Dest(&G, 0, from, Dice[k]) == to && Legal(from, k)) {
        if (!CanUndo) { Undo = G; memcpy(UndoUsed, Used, sizeof(Used)); CanUndo = TRUE; }
        Apply(&G, 0, from, to); Used[k] = 1; Sel = -1;
        AfterMove();
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------ the computer */
static int Eval(POS *p)                 /* good for them (1) */
{
    int s = 0, pipMe = 0, pipThem = 0;
    for (int i = 1; i <= 24; i++) {
        int v = p->P[i];
        if (v > 0) pipMe += v * i; else if (v < 0) pipThem += -v * (25 - i);
        if (v == -1) { int danger = 0; for (int j = 1; j <= 24; j++) if (p->P[j] > 0 && j > i && j - i <= 12) danger++; s -= 8 + danger * 2 + (i > 12 ? 4 : 0); }
        if (v <= -2) s += i >= 19 ? 10 : i >= 13 ? 5 : 3;
        if (v == 1) s += 4;
    }
    pipMe += p->Bar[0] * 25; pipThem += p->Bar[1] * 25;
    s += (pipMe - pipThem) * 2 + p->Off[1] * 12 - p->Off[0] * 12 + p->Bar[0] * 14 - p->Bar[1] * 18;
    return s;
}
static int BestS;
static POS BestP;
static VOID Search(POS *p, int *used, int depth)
{
    BOOLEAN any = FALSE;
    for (int k = 0; k < NDice; k++) {
        if (used[k]) continue;
        if (k > 0 && Dice[k] == Dice[k - 1] && !used[k - 1]) continue;     /* (the same die twice: once is enough) */
        for (int from = 1; from <= 25; from++) {
            if (from == 25 && !p->Bar[1]) continue;
            int to = Dest(p, 1, from, Dice[k]);
            if (to < 0) continue;
            any = TRUE;
            POS q = *p; used[k] = 1;
            Apply(&q, 1, from, to);
            Search(&q, used, depth + 1);
            used[k] = 0;
        }
    }
    if (!any) {
        int v = Eval(p) * 10 + depth * 1000 + (Skill == 0 ? (int)PkRand(400) : (int)PkRand(3));
        if (v > BestS) { BestS = v; BestP = *p; }
    }
}
static VOID AiTurn(VOID)
{
    if (!Rolled) { Roll(); AiAt = KeQueryTickCount() + 900; return; }
    BestS = -0x7FFFFFFF; BestP = G;
    int used[4] = { 0 };
    Search(&G, used, 0);
    G = BestP;
    memset(Used, 1, sizeof(Used));
    EndTurn();
}

/* ------------------------------------------------------------ drawing */
static PCSTR const Menus[] = { "Game", "Help" };
enum { M_NEW = 1, M_UNDO, M_BEG, M_EXP, M_STATS, M_EXIT, M_HELP, M_ABOUT };
enum { EL_POINT = 20, EL_BAR = 50, EL_OFF, EL_DICE, EL_DONE };
static RECT Board(RECT c) { return MakeRect(c.left + 14, c.top + PK_MENU_H + 10, c.right - c.left - 28, c.bottom - c.top - PK_MENU_H - 20 - PK_STATUS_H - 30); }
static LONG PW(RECT b) { return (b.right - b.left - 40 - 60) / 12; }       /* a point's width: the bar is 40, the tray 60 */
static RECT PointR(RECT b, int i)
{
    LONG w = PW(b), h = (b.bottom - b.top) / 2 - 12;
    int col; BOOLEAN top = i >= 13;
    col = top ? i - 13 : 12 - i;                          /* 13..24 left to right on top; 12..1 left to right on the bottom */
    LONG x = b.left + 10 + col * w + (col >= 6 ? 40 : 0);
    return top ? MakeRect(x, b.top + 10, w, h) : MakeRect(x, b.bottom - 10 - h, w, h);
}
static VOID Checker(PSURFACE s, LONG cx, LONG cy, LONG r, BOOLEAN Mine, BOOLEAN Hi)
{
    ULONG a = Mine ? RGB(250, 248, 240) : RGB(210, 40, 36), b = Mine ? RGB(200, 196, 184) : RGB(130, 10, 10);
    GdiRoundRect(s, MakeRect(cx - r + 1, cy - r + 2, 2 * r, 2 * r), r, RGB(40, 24, 10), RGB(40, 24, 10));
    GdiRoundRect(s, MakeRect(cx - r, cy - r, 2 * r, 2 * r), r, a, b);
    GdiRoundFrame(s, MakeRect(cx - r * 2 / 3, cy - r * 2 / 3, r * 4 / 3, r * 4 / 3), r * 2 / 3, Mine ? RGB(180, 176, 164) : RGB(150, 20, 20));
    if (Hi) GdiRoundFrame(s, MakeRect(cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4), r + 2, RGB(255, 220, 0));
}
static VOID Stack(PSURFACE s, RECT r, int n, BOOLEAN Top, BOOLEAN Mine, BOOLEAN Hi)
{
    LONG rad = MIN((r.right - r.left) / 2 - 1, 15L), step = MIN(2 * rad, (r.bottom - r.top - 2 * rad) / MAX(n - 1, 1));
    for (int k = 0; k < n; k++) {
        LONG cy = Top ? r.top + rad + k * step : r.bottom - rad - k * step;
        Checker(s, (r.left + r.right) / 2, cy, rad, Mine, Hi && k == n - 1);
    }
    if (n > 5 && step < 2 * rad) { CHAR t[8]; _snprintf(t, sizeof(t), "%d", n); PkCentered(s, Apxw.FontUiBold, MakeRect(r.left, Top ? r.top + rad + (n - 1) * step - rad : r.bottom - rad - (n - 1) * step - rad, r.right - r.left, 2 * rad), t, Mine ? PK_BLACK : PK_WHITE); }
}
static VOID Die(PSURFACE s, RECT r, int v, BOOLEAN Used_, BOOLEAN Red)
{
    GdiRoundRect(s, r, 6, Used_ ? RGB(190, 190, 190) : Red ? RGB(230, 60, 50) : PK_WHITE, Used_ ? RGB(150, 150, 150) : Red ? RGB(160, 20, 20) : RGB(220, 220, 214));
    GdiRoundFrame(s, r, 6, RGB(60, 40, 20));
    static const signed char pip[7][7] = { {0}, {4}, {0, 8}, {0, 4, 8}, {0, 2, 6, 8}, {0, 2, 4, 6, 8}, {0, 2, 3, 5, 6, 8} };
    static const int cnt[7] = { 0, 1, 2, 3, 4, 5, 6 };
    LONG w = r.right - r.left;
    for (int k = 0; k < cnt[v]; k++) {
        int c = v == 1 ? 4 : pip[v][k];
        LONG px = r.left + w / 4 + (c % 3) * w / 4, py = r.top + w / 4 + (c / 3) * w / 4;
        GdiRoundRect(s, MakeRect(px - 3, py - 3, 7, 7), 3, Red && !Used_ ? PK_WHITE : RGB(30, 30, 30), Red && !Used_ ? PK_WHITE : RGB(30, 30, 30));
    }
}
static BOOLEAN Target(int to)
{
    if (Sel < 0 || Turn || !Rolled) return FALSE;
    for (int k = 0; k < NDice; k++) if (!Used[k] && Dest(&G, 0, Sel, Dice[k]) == to && Legal(Sel, k)) return TRUE;
    return FALSE;
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    PkPaintMenu(w, s, c, Menus, 2);
    RECT b = Board(c);
    GdiRoundRect(s, b, 6, RGB(120, 70, 30), RGB(80, 44, 18));          /* the wooden case */
    RECT felt = InflateRectR(b, -8); felt.right -= 60;
    GdiFillRect(s, felt, RGB(20, 96, 60));
    LONG pw = PW(b);
    RECT bar = MakeRect(b.left + 10 + 6 * pw, b.top + 8, 40, b.bottom - b.top - 16);
    GdiGradientRect(s, bar, RGB(110, 64, 26), RGB(80, 44, 18));
    RECT tray = MakeRect(b.right - 62, b.top + 8, 54, b.bottom - b.top - 16);
    GdiFillRect(s, tray, RGB(60, 34, 14));
    for (int i = 1; i <= 24; i++) {
        RECT r = PointR(b, i);
        BOOLEAN top = i >= 13;
        ULONG col = (i & 1) ? RGB(236, 210, 160) : RGB(170, 40, 30);
        if (Target(i)) col = RGB(255, 236, 90);
        LONG wd = r.right - r.left, hh = r.bottom - r.top;
        for (LONG y = 0; y < hh; y++) {
            LONG half = wd * (hh - y) / hh / 2;
            GdiFillRect(s, MakeRect(r.left + wd / 2 - half, top ? r.top + y : r.bottom - 1 - y, half * 2, 1), col);
        }
        int n = G.P[i];
        if (n) Stack(s, r, n > 0 ? n : -n, top, n > 0, Sel == i);
        CHAR num[4]; _snprintf(num, sizeof(num), "%d", i);
        FontDraw(s, Apxw.FontSmall, r.left + wd / 2 - 4, top ? b.top + 8 + 0 : b.bottom - 0, num, RGB(230, 210, 170));
    }
    /* the bar and the borne-off checkers */
    if (G.Bar[0]) Stack(s, MakeRect(bar.left + 4, (bar.top + bar.bottom) / 2 + 10, 32, (bar.bottom - bar.top) / 2 - 20), G.Bar[0], TRUE, TRUE, Sel == 25);
    if (G.Bar[1]) Stack(s, MakeRect(bar.left + 4, bar.top + 10, 32, (bar.bottom - bar.top) / 2 - 20), G.Bar[1], FALSE, FALSE, FALSE);
    for (int k = 0; k < G.Off[1]; k++) GdiRoundRect(s, MakeRect(tray.left + 6, tray.top + 6 + k * 8, 42, 7), 2, RGB(210, 40, 36), RGB(130, 10, 10));
    for (int k = 0; k < G.Off[0]; k++) GdiRoundRect(s, MakeRect(tray.left + 6, tray.bottom - 13 - k * 8, 42, 7), 2, RGB(250, 248, 240), RGB(200, 196, 184));
    if (Target(0)) GdiRoundFrame(s, MakeRect(tray.left + 2, (tray.top + tray.bottom) / 2, 50, (tray.bottom - tray.top) / 2 - 2), 4, RGB(255, 220, 0));
    /* the dice, on the right half of the felt */
    LONG dx = b.left + 10 + 9 * pw + 40 - 60, dy = (b.top + b.bottom) / 2 - 18;
    if (Rolled && NDice) {
        BOOLEAN anim = KeQueryTickCount() - RollAnim < 500;
        for (int k = 0; k < NDice; k++) Die(s, MakeRect(dx + k * 42, dy, 36, 36), anim ? (int)(PkRand(6) + 1) : Dice[k], Used[k] && !anim, Turn == 1);
    } else if (!Over && Turn == 0) {
        RECT r = MakeRect(dx, dy, 120, 36);
        GdiRoundRect(s, r, 6, w->Hot == EL_DICE ? RGB(255, 250, 200) : PK_WHITE, RGB(230, 226, 210));
        GdiRoundFrame(s, r, 6, RGB(60, 40, 20));
        PkCentered(s, Apxw.FontUiBold, r, "Roll the dice", PK_BLACK);
    }
    if (Turn == 0 && Rolled && !Over && (!Remaining() || !CanUseAny())) {
        RECT r = MakeRect(b.left + 10 + 2 * pw, dy, 120, 36);
        GdiRoundRect(s, r, 6, PK_WHITE, RGB(230, 226, 210)); GdiRoundFrame(s, r, 6, RGB(60, 40, 20));
        PkCentered(s, Apxw.FontUiBold, r, "End my turn", PK_BLACK);
    }
    FontDrawFit(s, Apxw.FontUiBold, c.left + 16, c.bottom - PK_STATUS_H - 10, Note, RGB(20, 40, 100), c.right - c.left - 32);
    CHAR a[60], st[80];
    _snprintf(a, sizeof(a), Over ? "Game over" : Turn ? "The computer's turn" : "Your turn");
    _snprintf(st, sizeof(st), "Borne off: you %d, the computer %d   (%s)", G.Off[0], G.Off[1], Skill ? "Expert" : "Beginner");
    PCSTR parts[] = { a, st }; LONG wd[] = { 160, -1 };
    PkPaintStatus(s, c, parts, wd, 2);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = PkHitMenu(c, Menus, 2, x, y);
    if (m) return m;
    RECT b = Board(c), r;
    LONG pw = PW(b), dx = b.left + 10 + 9 * pw + 40 - 60, dy = (b.top + b.bottom) / 2 - 18;
    if (!Rolled && Turn == 0 && !Over) { r = MakeRect(dx, dy, 120, 36); if (PtInRect(&r, x, y)) return EL_DICE; }
    r = MakeRect(b.left + 10 + 2 * pw, dy, 120, 36); if (Turn == 0 && Rolled && PtInRect(&r, x, y) && (!Remaining() || !CanUseAny())) return EL_DONE;
    for (int i = 1; i <= 24; i++) { r = PointR(b, i); if (PtInRect(&r, x, y)) return EL_POINT + i; }
    r = MakeRect(b.left + 10 + 6 * pw, b.top + 8, 40, b.bottom - b.top - 16); if (PtInRect(&r, x, y)) return EL_BAR;
    r = MakeRect(b.right - 62, b.top + 8, 54, b.bottom - b.top - 16); if (PtInRect(&r, x, y)) return EL_OFF;
    return 0;
}
static VOID Answer(PVOID Ctx, int B) { if (B == 0) { if (Ctx) { Skill = (int)(ULONG_PTR)Ctx - 1; PkIniSetInt(Ini, "Skill", Skill); } NewGame(); ShInvalidateWindow(&Win); } }
static VOID Command(PSHWINDOW w, int Cmd)
{
    static PCSTR const yn[] = { "Yes", "No" };
    switch (Cmd) {
    case M_NEW: if (!Over) PkAsk(w, "Backgammon", "Start a new game? (This one counts as lost.)", yn, 2, Answer, NULL); else NewGame(); if (!Over) {} break;
    case M_UNDO: if (CanUndo && Turn == 0) { G = Undo; memcpy(Used, UndoUsed, sizeof(Used)); CanUndo = FALSE; Sel = -1; } break;
    case M_BEG: case M_EXP: Skill = Cmd == M_EXP; PkIniSetInt(Ini, "Skill", Skill); break;
    case M_STATS: { CHAR m[100]; _snprintf(m, sizeof(m), "Games won: %d\nGames lost: %d", PkIniInt(Ini, "Won", 0), PkIniInt(Ini, "Lost", 0)); PkInfo(w, "Statistics", m); break; }
    case M_EXIT: ShRequestClose(w); return;
    case M_HELP: PkInfo(w, "How to Play Backgammon",
        "You have the white checkers. They move round the board from 24 down to 1 (the bottom right is your home), and leave from there.\n\n"
        "Roll the dice, then move a checker by each die: click it, then a lit point. Double-click a checker to move it by the higher die. Doubles move four times.\n\n"
        "A point with two or more of the computer's checkers is closed. A lone checker can be hit: it goes to the bar, and must come back in at the far end before anything else moves.\n\n"
        "When all fifteen are home, bear them off (click a checker, then the tray on the right). First to bear off all fifteen wins."); break;
    case M_ABOUT: PkAbout(w, "Apex Backgammon", "1.0", "Backgammon against the computer."); break;
    }
    ShInvalidateWindow(w);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= PK_MENU && id < PK_MENU + 2) {
        SH_MENU_ITEM m[10]; ULONG n = 0;
        if (id == PK_MENU) { m[n++] = (SH_MENU_ITEM){ "New Game\tF2", M_NEW }; m[n++] = (SH_MENU_ITEM){ "Undo\tCtrl+Z", M_UNDO, !CanUndo || Turn }; m[n++] = (SH_MENU_ITEM){ NULL };
                             m[n++] = (SH_MENU_ITEM){ "Beginner", M_BEG, FALSE, Skill == 0, .Radio = TRUE }; m[n++] = (SH_MENU_ITEM){ "Expert", M_EXP, FALSE, Skill == 1, .Radio = TRUE };
                             m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Statistics...", M_STATS }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Exit", M_EXIT }; }
        else { m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", M_HELP }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "About Backgammon", M_ABOUT }; }
        PkOpenMenu(w, Menus, id - PK_MENU, m, n);
        return;
    }
    if (Over || Turn) return;
    if (id == EL_DICE) { Roll(); if (!CanUseAny()) { strcpy(Note, "You can't move with that roll."); } else Note[0] = 0; }
    else if (id == EL_DONE) EndTurn();
    else if (Rolled && id >= EL_POINT && id <= EL_OFF) {
        int pt = id == EL_BAR ? 25 : id == EL_OFF ? 0 : id - EL_POINT;
        if (Sel >= 0 && Target(pt)) MoveMine(Sel, pt);
        else if (pt == 25 ? G.Bar[0] > 0 : pt && G.P[pt] > 0) {
            Sel = pt;
            if (Dbl) {                              /* the higher die first, then the other */
                int order[4] = { 0, 1, 2, 3 };
                for (int j = 0; j < NDice; j++) { int k = order[j]; int to = Dest(&G, 0, pt, Dice[k]); if (!Used[k] && to >= 0 && Legal(pt, k)) { MoveMine(pt, to); break; } }
            } else {
                BOOLEAN any = FALSE;
                for (int k = 0; k < NDice; k++) if (!Used[k] && Legal(pt, k)) any = TRUE;
                if (!any) { Sel = -1; strcpy(Note, G.Bar[0] && pt != 25 ? "Your checker on the bar must come in first." : "That checker can't move with these dice."); }
                else Note[0] = 0;
            }
        } else Sel = -1;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x3C) Command(w, M_NEW);
    else if (k->Code == 0x3B) Command(w, M_HELP);
    else if (k->Ctrl && k->Code == 0x2C) Command(w, M_UNDO);
    else if (k->Code == 0x13 && !Rolled && !Turn && !Over) Click(w, EL_DICE, 0, 0, FALSE);
    else if (k->Code == 0x01) { Sel = -1; ShInvalidateWindow(w); }
}
static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = KeQueryTickCount();
    if (!Over && now >= AiAt && AiAt) {
        if (Turn == 1) { AiTurn(); AiAt = Turn == 1 ? AiAt : 0; ShInvalidateWindow(w); }
        else if (Rolled && (!Remaining() || !CanUseAny())) { AiAt = 0; EndTurn(); ShInvalidateWindow(w); }
        else AiAt = 0;
    }
    if (now - RollAnim < 600) ShInvalidateWindow(w);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"BACKGAMN.AIM"); Icon16 = PkIcon(Args, L"BACKGA16.AIM");
        PkIniPath(Ini, ARRAYSIZE(Ini), L"BACKGAMN.INI");
        Skill = PkIniInt(Ini, "Skill", 1) ? 1 : 0;
        PkSeed(0);
        NewGame();
        Win.Title = "Backgammon"; Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        LONG W = MIN(760L, wa.right - wa.left - 10), H = MIN(540L, wa.bottom - wa.top - 10);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.MinW = 620; Win.MinH = 440;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Tick = Tick; Win.MenuCommand = Command;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
