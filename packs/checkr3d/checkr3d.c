/*
 * checkr3d.c - Apex Checkers 3D (on the Apex Board Games CD): checkers on a wooden board you can turn and
 * tilt, against the computer. You have red, nearest you; jumps are a must, a piece that can jump again
 * must keep going, and a piece reaching the far row is crowned and moves both ways. Click a piece, then
 * where it goes; the pieces slide and hop. Drag the board (or use the arrow keys) to
 * turn it; View has the straight-down view too. Beginner, Intermediate or Expert computer.
 * Wins and losses: CHECKR3D.INI in your folder.
 * Drawn in 3D here, in whole numbers: angles 1024 to the turn, sines 4.12 fixed point (GdiSin).
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

/* ------------------------------------------------------------ the rules (as in Game Zone) */
static CHAR B[8][8];                    /* [row][col]: 'r' 'R' mine (rows 5-7 at the start), 'b' 'B' the computer's */
typedef struct { CHAR r0, c0, r1, c1, jr, jc; } CMOVE;
static BOOLEAN Mine(CHAR p) { return p == 'r' || p == 'R'; }
static BOOLEAN Theirs(CHAR p) { return p == 'b' || p == 'B'; }
static int CMoves(BOOLEAN Me, CMOVE *Out, int OnlyR, int OnlyC)
{
    int n = 0, nj = 0;
    static CMOVE tmp[96];
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        CHAR p = B[r][c];
        if (!(Me ? Mine(p) : Theirs(p))) continue;
        if (OnlyR >= 0 && (r != OnlyR || c != OnlyC)) continue;
        BOOLEAN king = p == 'R' || p == 'B';
        int fwd = Me ? -1 : 1;
        for (int dr = -1; dr <= 1; dr += 2) for (int dc = -1; dc <= 1; dc += 2) {
            if (!king && dr != fwd) continue;
            int r1 = r + dr, c1 = c + dc;
            if (r1 < 0 || r1 > 7 || c1 < 0 || c1 > 7) continue;
            if (!B[r1][c1]) { if (n < 96) tmp[n++] = (CMOVE){ (CHAR)r, (CHAR)c, (CHAR)r1, (CHAR)c1, -1, -1 }; }
            else if (Me ? Theirs(B[r1][c1]) : Mine(B[r1][c1])) {
                int r2 = r1 + dr, c2 = c1 + dc;
                if (r2 >= 0 && r2 <= 7 && c2 >= 0 && c2 <= 7 && !B[r2][c2] && n < 96) { tmp[n++] = (CMOVE){ (CHAR)r, (CHAR)c, (CHAR)r2, (CHAR)c2, (CHAR)r1, (CHAR)c1 }; nj++; }
            }
        }
    }
    int k = 0;
    for (int i = 0; i < n; i++) if (!nj || tmp[i].jr >= 0) Out[k++] = tmp[i];
    return k;
}
static BOOLEAN CApply(const CMOVE *m)
{
    CHAR p = B[(int)m->r0][(int)m->c0];
    B[(int)m->r0][(int)m->c0] = 0;
    if (m->jr >= 0) B[(int)m->jr][(int)m->jc] = 0;
    BOOLEAN crowned = FALSE;
    if (p == 'r' && m->r1 == 0) { p = 'R'; crowned = TRUE; }
    if (p == 'b' && m->r1 == 7) { p = 'B'; crowned = TRUE; }
    B[(int)m->r1][(int)m->c1] = p;
    if (m->jr < 0 || crowned) return FALSE;
    CMOVE more[8];
    int n = CMoves(Mine(p), more, m->r1, m->c1);
    return n > 0 && more[0].jr >= 0;
}
static int CEval(VOID)
{
    int s = 0;
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        CHAR p = B[r][c];
        int centre = (c >= 2 && c <= 5) ? 4 : 0;
        if (p == 'b') s += 100 + r * 4 + centre; else if (p == 'B') s += 175 + centre;
        else if (p == 'r') s -= 100 + (7 - r) * 4 + centre; else if (p == 'R') s -= 175 + centre;
    }
    return s;
}
static int CSearch(int depth, BOOLEAN Them, int alpha, int beta)
{
    CMOVE ms[96];
    int n = CMoves(!Them, ms, -1, -1);
    if (!n) return Them ? -50000 - depth : 50000 + depth;
    if (!depth) return CEval();
    int best = Them ? -1000000 : 1000000;
    for (int i = 0; i < n; i++) {
        CHAR save[8][8]; memcpy(save, B, sizeof(B));
        CMOVE m = ms[i];
        while (CApply(&m)) { CMOVE more[8]; if (CMoves(!Them, more, m.r1, m.c1) <= 0) break; m = more[0]; }
        int v = CSearch(depth - 1, !Them, alpha, beta);
        memcpy(B, save, sizeof(B));
        if (Them) { if (v > best) best = v; if (best > alpha) alpha = best; }
        else { if (v < best) best = v; if (best < beta) beta = best; }
        if (alpha >= beta) break;
    }
    return best;
}
static int Count(BOOLEAN Me) { int n = 0; for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) if (Me ? Mine(B[r][c]) : Theirs(B[r][c])) n++; return n; }

/* ------------------------------------------------------------ the game */
static int Skill = 1, SelR = -1, SelC = -1, ChainR = -1, ChainC = -1;
static BOOLEAN MyTurn = TRUE, Over;
static int Winner;
static ULONGLONG ThinkAt;
static CHAR Note[100];
static WCHAR Ini[260];
/* a piece moving: from (r0,c0) to (r1,c1), hopping if it jumps */
static struct { BOOLEAN On; int r0, c0, r1, c1; CHAR Piece; BOOLEAN Hop; ULONGLONG Start; } Anim;
static CMOVE AiQueue[12]; static int AiN, AiI;
#define ANIM_MS 320

static VOID NewGame(VOID)
{
    memset(B, 0, sizeof(B));
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) if ((r + c) & 1) { if (r < 3) B[r][c] = 'b'; else if (r > 4) B[r][c] = 'r'; }
    MyTurn = TRUE; Over = FALSE; SelR = SelC = ChainR = ChainC = -1; Anim.On = FALSE; AiN = AiI = 0;
    strcpy(Note, "Your move: you have red. Click a piece, then where it goes.");
}
static VOID Finish(int W)
{
    Over = TRUE; Winner = W;
    PkIniSetInt(Ini, W == 1 ? "Won" : "Lost", PkIniInt(Ini, W == 1 ? "Won" : "Lost", 0) + 1);
    strcpy(Note, W == 1 ? "You win!" : "The computer wins.");
    ShPlaySound(W == 1 ? SND_ASTERISK : SND_DING);
}
static VOID StartAnim(const CMOVE *m)
{
    Anim.On = TRUE; Anim.r0 = m->r0; Anim.c0 = m->c0; Anim.r1 = m->r1; Anim.c1 = m->c1; Anim.Hop = m->jr >= 0; Anim.Start = KeQueryTickCount();
    Anim.Piece = B[(int)m->r0][(int)m->c0];
}
static VOID AiPlan(VOID)
{
    CMOVE ms[96];
    int n = CMoves(FALSE, ms, -1, -1);
    if (!n) { Finish(1); return; }
    int depth = Skill == 0 ? 1 : Skill == 1 ? 3 : 6, best = 0, bv = -2000000;
    for (int i = 0; i < n; i++) {
        CHAR save[8][8]; memcpy(save, B, sizeof(B));
        CMOVE m = ms[i];
        while (CApply(&m)) { CMOVE more[8]; if (CMoves(FALSE, more, m.r1, m.c1) <= 0) break; m = more[0]; }
        int v = CSearch(depth, FALSE, -2000000, 2000000) + (int)PkRand(Skill == 0 ? 80 : 6);
        memcpy(B, save, sizeof(B));
        if (v > bv) { bv = v; best = i; }
    }
    /* the whole chain, to show one hop at a time */
    CHAR save[8][8]; memcpy(save, B, sizeof(B));
    AiN = 0; AiI = 0;
    CMOVE m = ms[best];
    AiQueue[AiN++] = m;
    while (CApply(&m) && AiN < 12) { CMOVE more[8]; if (CMoves(FALSE, more, m.r1, m.c1) <= 0) break; m = more[0]; AiQueue[AiN++] = m; }
    memcpy(B, save, sizeof(B));
}

/* ------------------------------------------------------------ 3D */
static LONG Yaw = 0, Pitch = 150, Dist = 1500;          /* the camera: Pitch 256 = straight down */
static BOOLEAN TopDown;
static LONG CX, CY, Focal;
typedef struct { LONG x, y, z; } V3;
static BOOLEAN Proj(V3 p, LONG *X, LONG *Y, LONG *Z)
{
    LONG c = GdiCos(Yaw), s = GdiSin(Yaw);
    LONG x = (p.x * c - p.z * s) >> 12, z = (p.x * s + p.z * c) >> 12, y = p.y;
    LONG pc = GdiCos(Pitch), ps = GdiSin(Pitch);
    LONG y2 = (y * pc + z * ps) >> 12, z2 = (y * ps - z * pc) >> 12;
    /* (the camera looks along +z from in front; z2 is depth) */
    LONG zz = Dist - z2;
    if (zz < 50) return FALSE;
    *X = CX + x * Focal / zz; *Y = CY - y2 * Focal / zz; if (Z) *Z = zz;
    return TRUE;
}
static VOID Span(PSURFACE s, LONG y, LONG x0, LONG x1, ULONG c)
{
    if (y < s->Clip.top || y >= s->Clip.bottom) return;
    if (x0 > x1) { LONG t = x0; x0 = x1; x1 = t; }
    x0 = MAX(x0, s->Clip.left); x1 = MIN(x1, s->Clip.right - 1);
    PULONG p = s->Bits + y * s->Stride;
    for (LONG x = x0; x <= x1; x++) p[x] = c;
}
static VOID Poly(PSURFACE s, LONG *x, LONG *y, int n, ULONG c)       /* a convex polygon */
{
    LONG top = y[0], bot = y[0];
    for (int i = 1; i < n; i++) { top = MIN(top, y[i]); bot = MAX(bot, y[i]); }
    for (LONG yy = MAX(top, s->Clip.top); yy <= MIN(bot, s->Clip.bottom - 1); yy++) {
        LONG lo = 0x7FFFFFF, hi = -0x7FFFFFF;
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n;
            LONG ya = y[i], yb = y[j];
            if ((yy < ya && yy < yb) || (yy > ya && yy > yb) || ya == yb) { if (ya == yb && yy == ya) { lo = MIN(lo, MIN(x[i], x[j])); hi = MAX(hi, MAX(x[i], x[j])); } continue; }
            LONG xx = x[i] + (x[j] - x[i]) * (yy - ya) / (yb - ya);
            lo = MIN(lo, xx); hi = MAX(hi, xx);
        }
        if (lo <= hi) Span(s, yy, lo, hi, c);
    }
}
static ULONG Shade(ULONG c, LONG L) { L = CLAMP(L, 0L, 320L); return RGB(MIN(255L, (LONG)GetR(c) * L / 256), MIN(255L, (LONG)GetG(c) * L / 256), MIN(255L, (LONG)GetB(c) * L / 256)); }
#define SQ 100
static V3 SqCorner(int r, int c) { V3 v = { (c - 4) * SQ, 0, (4 - r) * SQ }; return v; }          /* the top left corner of a square */
static BOOLEAN SqPoly(int r, int c, LONG *x, LONG *y)
{
    V3 a = SqCorner(r, c), b = { a.x + SQ, 0, a.z }, d = { a.x, 0, a.z - SQ }, e = { a.x + SQ, 0, a.z - SQ };
    return Proj(a, &x[0], &y[0], NULL) && Proj(b, &x[1], &y[1], NULL) && Proj(e, &x[2], &y[2], NULL) && Proj(d, &x[3], &y[3], NULL);
}
static BOOLEAN Inside(LONG *x, LONG *y, int n, LONG px, LONG py)
{
    int sign = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        LONGLONG cr = (LONGLONG)(x[j] - x[i]) * (py - y[i]) - (LONGLONG)(y[j] - y[i]) * (px - x[i]);
        int sg = cr > 0 ? 1 : cr < 0 ? -1 : 0;
        if (sg && sign && sg != sign) return FALSE;
        if (sg) sign = sg;
    }
    return TRUE;
}
/* a piece: a short cylinder at world (x, z), raised by h */
static VOID Piece(PSURFACE s, LONG wx, LONG wz, LONG h, CHAR p, BOOLEAN Hi)
{
    BOOLEAN me = Mine(p), king = p == 'R' || p == 'B';
    ULONG base = me ? RGB(210, 36, 30) : RGB(48, 48, 56);
    LONG R = 40, H = 18;
    int layers = king ? 2 : 1;
    for (int L = 0; L < layers; L++) {
        LONG y0 = h + L * (H + 2), y1 = y0 + H;
        LONG bx[24], by[24], tx[24], ty[24];
        BOOLEAN ok = TRUE;
        for (int i = 0; i < 24; i++) {
            LONG a = i * 1024 / 24;
            V3 b = { wx + R * GdiCos(a) / 4096, y0, wz + R * GdiSin(a) / 4096 }, t = { b.x, y1, b.z };
            if (!Proj(b, &bx[i], &by[i], NULL) || !Proj(t, &tx[i], &ty[i], NULL)) ok = FALSE;
        }
        if (!ok) return;
        /* the side: a band of quads, lit from the front left */
        for (int i = 0; i < 24; i++) {
            int j = (i + 1) % 24;
            LONG qx[4] = { bx[i], bx[j], tx[j], tx[i] }, qy[4] = { by[i], by[j], ty[j], ty[i] };
            LONG L2 = 150 + GdiCos((i * 1024 / 24 - Yaw - 128) & 1023) * 90 / 4096;
            Poly(s, qx, qy, 4, Shade(base, L2));
        }
        Poly(s, tx, ty, 24, Shade(base, 230));
        /* rings on the top */
        LONG rx[24], ry[24];
        for (int i = 0; i < 24; i++) { LONG a = i * 1024 / 24; V3 q = { wx + R * 7 / 10 * GdiCos(a) / 4096, y1, wz + R * 7 / 10 * GdiSin(a) / 4096 }; Proj(q, &rx[i], &ry[i], NULL); }
        for (int i = 0; i < 24; i++) { int j = (i + 1) % 24; GdiLine(s, rx[i], ry[i], rx[j], ry[j], Shade(base, 150)); }
        if (king && L == layers - 1) {
            LONG cx, cy; V3 q = { wx, y1, wz }; Proj(q, &cx, &cy, NULL);
            LONG kx[5], ky[5]; static const int pts[5][2] = { { -14, 0 }, { -14, 10 }, { 0, 4 }, { 14, 10 }, { 14, 0 } };
            for (int i = 0; i < 5; i++) { V3 c2 = { wx + pts[i][0], y1 + 1, wz + pts[i][1] - 5 }; Proj(c2, &kx[i], &ky[i], NULL); }
            Poly(s, kx, ky, 5, RGB(250, 200, 40));
        }
        if (Hi) for (int i = 0; i < 24; i++) { int j = (i + 1) % 24; GdiLine(s, tx[i], ty[i], tx[j], ty[j], RGB(255, 230, 0)); GdiLine(s, tx[i], ty[i] + 1, tx[j], ty[j] + 1, RGB(255, 230, 0)); }
    }
}
static BOOLEAN IsTarget(int r, int c)
{
    if (SelR < 0 || !MyTurn || Over || Anim.On) return FALSE;
    CMOVE ms[96]; int n = CMoves(TRUE, ms, ChainR, ChainC);
    for (int i = 0; i < n; i++) if (ms[i].r0 == SelR && ms[i].c0 == SelC && ms[i].r1 == r && ms[i].c1 == c) return TRUE;
    return FALSE;
}

/* ------------------------------------------------------------ the window */
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static PCSTR const Menus[] = { "Game", "View", "Help" };
enum { M_NEW = 1, M_BEG, M_INT, M_EXP, M_STATS, M_EXIT, M_3D, M_TOP, M_LEFT, M_RIGHT, M_HELP, M_ABOUT };
enum { EL_BOARD = 20 };
static RECT Area(RECT c) { return MakeRect(c.left, c.top + PK_MENU_H, c.right - c.left, c.bottom - c.top - PK_MENU_H - PK_STATUS_H - 24); }
static VOID Setup(RECT c)
{
    RECT a = Area(c);
    CX = (a.left + a.right) / 2; CY = (a.top + a.bottom) / 2 + (TopDown ? 0 : 10);
    Focal = MIN(a.right - a.left, a.bottom - a.top) * 3 / 2;
    if (TopDown) { Pitch = 256; Yaw = 0; }
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    PkPaintMenu(w, s, c, Menus, 3);
    RECT a = Area(c), keep = s->Clip, cl;
    IntersectRect(&cl, &a, &keep);
    GdiSetClip(s, &cl);
    GdiGradientRect(s, a, RGB(60, 80, 120), RGB(16, 22, 40));
    Setup(c);
    /* the board's frame and edge */
    LONG fx[4], fy[4];
    V3 f[4] = { { -4 * SQ - 30, 0, 4 * SQ + 30 }, { 4 * SQ + 30, 0, 4 * SQ + 30 }, { 4 * SQ + 30, 0, -4 * SQ - 30 }, { -4 * SQ - 30, 0, -4 * SQ - 30 } };
    BOOLEAN ok = TRUE;
    for (int i = 0; i < 4; i++) ok &= Proj(f[i], &fx[i], &fy[i], NULL);
    if (ok) {
        LONG ex[4], ey[4];
        for (int i = 0; i < 4; i++) { V3 d = f[i]; d.y = -40; Proj(d, &ex[i], &ey[i], NULL); }
        for (int i = 0; i < 4; i++) { int j = (i + 1) % 4; LONG qx[4] = { fx[i], fx[j], ex[j], ex[i] }, qy[4] = { fy[i], fy[j], ey[j], ey[i] }; Poly(s, qx, qy, 4, Shade(RGB(110, 60, 24), 120 + i * 25)); }
        Poly(s, fx, fy, 4, RGB(140, 80, 34));
    }
    for (int r = 0; r < 8; r++) for (int col = 0; col < 8; col++) {
        LONG x[4], y[4];
        if (!SqPoly(r, col, x, y)) continue;
        BOOLEAN dark = (r + col) & 1;
        ULONG cc = dark ? RGB(60, 40, 26) : RGB(232, 208, 160);
        if (r == SelR && col == SelC) cc = RGB(70, 150, 70);
        if (IsTarget(r, col)) cc = RGB(110, 170, 90);
        Poly(s, x, y, 4, cc);
    }
    /* the pieces, far to near */
    typedef struct { LONG z, x, wz, h; CHAR p; BOOLEAN hi; } DRAW;
    DRAW d[26]; int nd = 0;
    LONG ax = 0, az = 0, ah = 0;
    if (Anim.On) {
        LONG t = (LONG)MIN((ULONGLONG)ANIM_MS, KeQueryTickCount() - Anim.Start) * 1024 / ANIM_MS;
        V3 p0 = SqCorner(Anim.r0, Anim.c0), p1 = SqCorner(Anim.r1, Anim.c1);
        ax = p0.x + SQ / 2 + (p1.x - p0.x) * t / 1024; az = p0.z - SQ / 2 + (p1.z - p0.z) * t / 1024;
        ah = Anim.Hop ? GdiSin(t / 2) * 90 / 4096 : 0;
    }
    for (int r = 0; r < 8; r++) for (int col = 0; col < 8; col++) {
        if (!B[r][col] || (Anim.On && r == Anim.r0 && col == Anim.c0)) continue;
        V3 cn = SqCorner(r, col); V3 m = { cn.x + SQ / 2, 0, cn.z - SQ / 2 };
        LONG X, Y, Z; if (!Proj(m, &X, &Y, &Z)) continue;
        d[nd++] = (DRAW){ Z, m.x, m.z, 0, B[r][col], r == SelR && col == SelC };
    }
    if (Anim.On) { V3 m = { ax, 0, az }; LONG X, Y, Z; if (Proj(m, &X, &Y, &Z)) d[nd++] = (DRAW){ Z - 1, ax, az, ah, Anim.Piece, FALSE }; }
    for (int i = 1; i < nd; i++) for (int j = i; j > 0 && d[j].z > d[j - 1].z; j--) { DRAW t = d[j]; d[j] = d[j - 1]; d[j - 1] = t; }
    for (int i = 0; i < nd; i++) Piece(s, d[i].x, d[i].wz, d[i].h, d[i].p, d[i].hi);
    GdiSetClip(s, &keep);
    FontDrawFit(s, Apxw.FontUiBold, c.left + 12, c.bottom - PK_STATUS_H - 7, Note, RGB(20, 40, 100), c.right - c.left - 24);
    CHAR st[80], sc[60];
    _snprintf(st, sizeof(st), "%s", Over ? "Game over" : MyTurn ? "Your move" : "The computer is thinking...");
    _snprintf(sc, sizeof(sc), "Red %d - Black %d   (%s)", Count(TRUE), Count(FALSE), Skill == 0 ? "Beginner" : Skill == 1 ? "Intermediate" : "Expert");
    PCSTR parts[] = { st, sc }; LONG wd[] = { 200, -1 };
    PkPaintStatus(s, c, parts, wd, 2);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = PkHitMenu(c, Menus, 3, x, y);
    if (m) return m;
    RECT a = Area(c);
    return PtInRect(&a, x, y) ? EL_BOARD : 0;
}
static BOOLEAN SquareAt(LONG px, LONG py, int *R, int *C)
{
    for (int r = 0; r < 8; r++) for (int col = 0; col < 8; col++) { LONG x[4], y[4]; if (SqPoly(r, col, x, y) && Inside(x, y, 4, px, py)) { *R = r; *C = col; return TRUE; } }
    return FALSE;
}
static VOID Answer(PVOID Ctx, int Bt) { UNREFERENCED_PARAMETER(Ctx); if (Bt == 0) { NewGame(); ShInvalidateWindow(&Win); } }
static VOID Command(PSHWINDOW w, int Cmd)
{
    static PCSTR const yn[] = { "Yes", "No" };
    switch (Cmd) {
    case M_NEW: if (!Over && Count(TRUE) < 12) PkAsk(w, "Checkers 3D", "Start a new game?", yn, 2, Answer, NULL); else NewGame(); break;
    case M_BEG: case M_INT: case M_EXP: Skill = Cmd - M_BEG; PkIniSetInt(Ini, "Skill", Skill); break;
    case M_STATS: { CHAR m[100]; _snprintf(m, sizeof(m), "Games won: %d\nGames lost: %d", PkIniInt(Ini, "Won", 0), PkIniInt(Ini, "Lost", 0)); PkInfo(w, "Statistics", m); break; }
    case M_EXIT: ShRequestClose(w); return;
    case M_3D: TopDown = FALSE; Pitch = 150; break;
    case M_TOP: TopDown = TRUE; break;
    case M_LEFT: TopDown = FALSE; Yaw = (Yaw - 32) & 1023; break;
    case M_RIGHT: TopDown = FALSE; Yaw = (Yaw + 32) & 1023; break;
    case M_HELP: PkInfo(w, "How to Play Checkers 3D",
        "You have the red pieces, nearest you. Pieces move one square diagonally forward onto a dark square.\n\nJump over an opponent's piece to an empty square beyond to take it: jumps are a must, "
        "and a piece that can jump again must keep going.\n\nReach the far row to be crowned: a king moves forward and backward.\n\nClick a piece, then the square to move to. "
        "Drag the board with the mouse (or press the arrow keys) to turn and tilt it; View, Straight Down shows it from above."); break;
    case M_ABOUT: PkAbout(w, "Apex Checkers 3D", "1.0", "Checkers on a board you can turn."); break;
    }
    ShInvalidateWindow(w);
}
static VOID AfterMine(VOID)
{
    if (!Count(FALSE)) { Finish(1); return; }
    CMOVE t[96]; if (!CMoves(FALSE, t, -1, -1)) { Finish(1); return; }
    MyTurn = FALSE; ThinkAt = KeQueryTickCount() + 500; Note[0] = 0;
}
static CMOVE Pending; static BOOLEAN HavePending;
static LONG DragX, DragY; static BOOLEAN Dragging, Dragged;
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    if (id >= PK_MENU && id < PK_MENU + 3) {
        SH_MENU_ITEM m[10]; ULONG n = 0;
        if (id == PK_MENU) { m[n++] = (SH_MENU_ITEM){ "New Game\tF2", M_NEW }; m[n++] = (SH_MENU_ITEM){ NULL };
                             m[n++] = (SH_MENU_ITEM){ "Beginner", M_BEG, FALSE, Skill == 0, .Radio = TRUE }; m[n++] = (SH_MENU_ITEM){ "Intermediate", M_INT, FALSE, Skill == 1, .Radio = TRUE };
                             m[n++] = (SH_MENU_ITEM){ "Expert", M_EXP, FALSE, Skill == 2, .Radio = TRUE }; m[n++] = (SH_MENU_ITEM){ NULL };
                             m[n++] = (SH_MENU_ITEM){ "Statistics...", M_STATS }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Exit", M_EXIT }; }
        else if (id == PK_MENU + 1) { m[n++] = (SH_MENU_ITEM){ "3D", M_3D, FALSE, !TopDown, .Radio = TRUE }; m[n++] = (SH_MENU_ITEM){ "Straight Down", M_TOP, FALSE, TopDown, .Radio = TRUE };
                                      m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Turn Left\tLeft", M_LEFT }; m[n++] = (SH_MENU_ITEM){ "Turn Right\tRight", M_RIGHT }; }
        else { m[n++] = (SH_MENU_ITEM){ "How to Play\tF1", M_HELP }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "About Checkers 3D", M_ABOUT }; }
        PkOpenMenu(w, Menus, id - PK_MENU, m, n);
        return;
    }
    if (Dragged) { Dragged = FALSE; return; }
    if (id != EL_BOARD || Over || !MyTurn || Anim.On) return;
    int r, col;
    Setup(ShClientRect(w));
    if (!SquareAt(x, y, &r, &col)) return;
    CMOVE ms[96];
    int n = CMoves(TRUE, ms, ChainR, ChainC);
    if (!n) { Finish(2); ShInvalidateWindow(w); return; }
    if (Mine(B[r][col]) && ChainR < 0) { SelR = r; SelC = col; Note[0] = 0; }
    else if (SelR >= 0 && !B[r][col]) {
        int k = -1;
        for (int i = 0; i < n; i++) if (ms[i].r0 == SelR && ms[i].c0 == SelC && ms[i].r1 == r && ms[i].c1 == col) k = i;
        if (k < 0) { strcpy(Note, ms[0].jr >= 0 ? "You must jump." : "That piece can't go there."); ShInvalidateWindow(w); return; }
        StartAnim(&ms[k]); Pending = ms[k]; HavePending = TRUE;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x3C) Command(w, M_NEW);
    else if (k->Code == 0x3B) Command(w, M_HELP);
    else if (k->E0 && k->Code == 0x4B) Command(w, M_LEFT);
    else if (k->E0 && k->Code == 0x4D) Command(w, M_RIGHT);
    else if (k->E0 && k->Code == 0x48) { TopDown = FALSE; Pitch = MIN(250L, Pitch + 12); ShInvalidateWindow(w); }
    else if (k->E0 && k->Code == 0x50) { TopDown = FALSE; Pitch = MAX(70L, Pitch - 12); ShInvalidateWindow(w); }
}
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(id);
    if (Phase == DRAG_BEGIN) { DragX = x; DragY = y; Dragging = TRUE; Dragged = FALSE; return; }
    if (!Dragging) return;
    LONG dx = x - DragX, dy = y - DragY;
    if (!Dragged && dx * dx + dy * dy < 36) return;
    Dragged = TRUE;
    TopDown = FALSE; Yaw = (Yaw + dx * 2) & 1023; Pitch = CLAMP(Pitch + dy, 70L, 250L); DragX = x; DragY = y;
    if (Phase == DRAG_END) Dragging = FALSE;
    ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { Dist = CLAMP(Dist - d * 80, 1000L, 2600L); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = KeQueryTickCount();
    if (Anim.On) {
        if (now - Anim.Start >= ANIM_MS) {
            Anim.On = FALSE;
            if (HavePending) {
                HavePending = FALSE;
                if (CApply(&Pending)) { ChainR = SelR = Pending.r1; ChainC = SelC = Pending.c1; strcpy(Note, "Jump again!"); }
                else { ChainR = ChainC = SelR = SelC = -1; AfterMine(); }
            } else if (AiI < AiN) {
                CApply(&AiQueue[AiI++]);
                if (AiI < AiN) { StartAnim(&AiQueue[AiI]); }
                else { CMOVE t[96]; if (!Count(TRUE) || !CMoves(TRUE, t, -1, -1)) Finish(2); else { MyTurn = TRUE; } }
            }
        }
        ShWantFrames();
        ShInvalidateWindow(w);
    } else if (!MyTurn && !Over && now >= ThinkAt) {
        AiPlan();
        if (!Over && AiN) StartAnim(&AiQueue[0]);
        ShInvalidateWindow(w);
    }
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"CHECKR3D.AIM"); Icon16 = PkIcon(Args, L"CHECKR16.AIM");
        PkIniPath(Ini, ARRAYSIZE(Ini), L"CHECKR3D.INI");
        Skill = CLAMP(PkIniInt(Ini, "Skill", 1), 0, 2);
        PkSeed(0);
        NewGame();
        Win.Title = "Checkers 3D"; Win.Icon = Icon16; Win.NoDarkFilter = TRUE;
        RECT wa = ShWorkArea();
        LONG W = MIN(720L, wa.right - wa.left - 10), H = MIN(560L, wa.bottom - wa.top - 10);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.MinW = 480; Win.MinH = 420;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Tick = Tick; Win.Wheel = Wheel; Win.Drag = Drag; Win.MenuCommand = Command;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
