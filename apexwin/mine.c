/*
 * mine.c - Minesweeper.
 *
 * Beginner (9x9, 10 mines), Intermediate (16x16, 40) and Expert (30x16, 99).
 * Left-click opens a square, right-click cycles flag / question mark,
 * clicking an opened number whose flags are all placed opens its neighbours
 * ("chording"). The first click is always safe. The tiles take the colour of
 * the current theme. Best times and win counts are kept in
 * C:\ApexOS\minesweeper.ini.
 */
#include "shell.h"

#define CELL        16                  /* Apex99: the classic 16-pixel squares */
#define MARGIN      9
#define BAR_H       22
#define HEAD_H      37
#define MAX_CELLS   (30 * 24)

enum { MS_EL_MENU = EL_FIRST, MS_EL_FACE = EL_FIRST + 10, MS_EL_CELL = 100 };
enum { GS_READY, GS_PLAYING, GS_WON, GS_LOST };
enum {
    MC_NEW = 1, MC_BEGINNER, MC_INTERMEDIATE, MC_EXPERT, MC_MARKS, MC_STATS, MC_EXIT, MC_HOWTO, MC_ABOUT,
    MC_CUSTOM, MC_SOUND,
};
#define CUSTOM 3                                    /* Level 3: the player's own size */

SHWINDOW MineWindow;

static const struct { PCSTR Name; int Cols, Rows, Mines; } Levels[3] = {
    { "Beginner", 9, 9, 10 }, { "Intermediate", 16, 16, 40 }, { "Expert", 30, 16, 99 } };

static int Level, Cols = 9, Rows = 9, Mines = 10;
static UCHAR Mine[MAX_CELLS], Open[MAX_CELLS], Mark[MAX_CELLS], Num[MAX_CELLS];
static UCHAR Wrong[MAX_CELLS];
static int State, Opened, Flags, Exploded = -1;
static ULONGLONG StartTick;
static ULONG Seconds;
static BOOLEAN Marks = TRUE, Loaded, Sound;
static int CustomRows = 16, CustomCols = 30, CustomMines = 99;
static int Cursor = -1;                             /* the keyboard's square, shown once an arrow key is used */
static ULONGLONG PausedAt;
static ULONG Best[3], Played[3], Won[3];
static ULONG RandState;
static CHAR WinText[300];

/* ================================================================ settings */
static VOID LoadStats(VOID)
{
    Loaded = TRUE;
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\minesweeper.ini", &data, &size))) return;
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
        for (int i = 0; i < 3; i++) {
            CHAR k[24];
            _snprintf(k, sizeof(k), "Best%d", i);   if (!_stricmp(b, k)) Best[i] = v;
            _snprintf(k, sizeof(k), "Played%d", i); if (!_stricmp(b, k)) Played[i] = v;
            _snprintf(k, sizeof(k), "Won%d", i);    if (!_stricmp(b, k)) Won[i] = v;
        }
        if (!_stricmp(b, "Level") && v < 4) Level = (int)v;
        if (!_stricmp(b, "Marks")) Marks = v != 0;
        if (!_stricmp(b, "Sound")) Sound = v != 0;
        if (!_stricmp(b, "Height") && v >= 9 && v <= 24) CustomRows = (int)v;
        if (!_stricmp(b, "Width") && v >= 9 && v <= 30) CustomCols = (int)v;
        if (!_stricmp(b, "Mines") && v >= 10 && v <= 667) CustomMines = (int)v;
    }
    ExFreePool(data);
    CustomMines = MIN(CustomMines, (CustomRows - 1) * (CustomCols - 1));
}

static VOID SaveStats(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) return;
    ZwClose(h);
    CHAR t[500];
    int n = _snprintf(t, sizeof(t),
                      "; ApexOS 2003 Minesweeper\r\nLevel=%d\r\nMarks=%d\r\nSound=%d\r\nHeight=%d\r\nWidth=%d\r\nMines=%d\r\n"
                      "Best0=%u\r\nPlayed0=%u\r\nWon0=%u\r\nBest1=%u\r\nPlayed1=%u\r\nWon1=%u\r\nBest2=%u\r\nPlayed2=%u\r\nWon2=%u\r\n",
                      Level, Marks ? 1 : 0, Sound ? 1 : 0, CustomRows, CustomCols, CustomMines,
                      Best[0], Played[0], Won[0], Best[1], Played[1], Won[1], Best[2], Played[2], Won[2]);
    IoWriteWholeFile(L"C:\\ApexOS\\minesweeper.ini", t, (ULONG)n);
}

/* ================================================================ layout */
static RECT BarRect(RECT c) { return (RECT){ c.left, c.top, c.right, c.top + BAR_H }; }
static RECT HeadRect(RECT c) { return (RECT){ c.left + MARGIN, c.top + BAR_H + 8, c.right - MARGIN, c.top + BAR_H + 8 + HEAD_H }; }
static RECT FaceRect(RECT c) { RECT h = HeadRect(c); return MakeRect((h.left + h.right) / 2 - 13, h.top + 5, 26, 26); }
static RECT CounterRect(RECT c) { RECT h = HeadRect(c); return MakeRect(h.left + 6, h.top + 5, 3 * 15 + 6, 27); }
static RECT TimerRect(RECT c) { RECT h = HeadRect(c); return MakeRect(h.right - 6 - (3 * 15 + 6), h.top + 5, 3 * 15 + 6, 27); }
static LONG BoardTop(RECT c) { return HeadRect(c).bottom + 8; }
static LONG BoardLeft(RECT c) { return c.left + MAX(MARGIN, (c.right - c.left - Cols * CELL) / 2); }
static RECT CellRect(RECT c, int i) { return MakeRect(BoardLeft(c) + (i % Cols) * CELL, BoardTop(c) + (i / Cols) * CELL, CELL, CELL); }
static RECT MenuItemRect(RECT c, int i) { return MakeRect(c.left + 2 + (i ? FontMeasure(Apxw.FontUi, "Game") + 14 : 0), c.top + 1, FontMeasure(Apxw.FontUi, i ? "Help" : "Game") + 14, BAR_H - 2); }
static PCSTR const MenuNames[] = { "Game", "Help" };

static VOID SizeWindow(VOID)
{
    PSHWINDOW w = &MineWindow;
    LONG cw = MAX(Cols * CELL + 2 * MARGIN, 240), ch = BAR_H + 8 + HEAD_H + 8 + Rows * CELL + MARGIN;
    LONG ww = cw + 2 * FRAME, wh = ch + TITLE_H + FRAME;
    RECT wa = ShWorkArea();
    LONG x = CLAMP(w->Rect.left, 0, wa.right - ww), y = CLAMP(w->Rect.top, 0, wa.bottom - wh);
    ShInvalidateWindow(w);
    w->Rect = MakeRect(x, y, ww, wh);
    w->MinW = ww;
    w->MinH = wh;
    ShInvalidateWindow(w);
}

/* ================================================================ the game */
static ULONG Rand(VOID)
{
    RandState ^= RandState << 13;
    RandState ^= RandState >> 17;
    RandState ^= RandState << 5;
    return RandState;
}

static VOID NewGame(VOID)
{
    if (Level == CUSTOM) { Cols = CustomCols; Rows = CustomRows; Mines = CustomMines; }
    else { Cols = Levels[Level].Cols; Rows = Levels[Level].Rows; Mines = Levels[Level].Mines; }
    if (Cursor >= Rows * Cols) Cursor = -1;
    memset(Mine, 0, sizeof(Mine));
    memset(Open, 0, sizeof(Open));
    memset(Mark, 0, sizeof(Mark));
    memset(Num, 0, sizeof(Num));
    memset(Wrong, 0, sizeof(Wrong));
    State = GS_READY;
    Opened = Flags = 0;
    Exploded = -1;
    Seconds = 0;
    SizeWindow();
}

static BOOLEAN Adjacent(int a, int b)
{
    int ra = a / Cols, ca = a % Cols, rb = b / Cols, cb = b % Cols;
    return ra - rb >= -1 && ra - rb <= 1 && ca - cb >= -1 && ca - cb <= 1;
}

/* neighbours of i into Out (up to 8) */
static int Neighbours(int i, int *Out)
{
    int r = i / Cols, c = i % Cols, n = 0;
    for (int dr = -1; dr <= 1; dr++)
        for (int dc = -1; dc <= 1; dc++) {
            if (!dr && !dc) continue;
            int rr = r + dr, cc = c + dc;
            if (rr >= 0 && rr < Rows && cc >= 0 && cc < Cols) Out[n++] = rr * Cols + cc;
        }
    return n;
}

/* mines go anywhere except the first square clicked and (when there's room) its neighbours */
static VOID PlaceMines(int Safe)
{
    RandState ^= (ULONG)KeQueryTickCount() * 2654435761u ^ ((ULONG)ShMouseX << 16) ^ (ULONG)ShMouseY;
    if (!RandState) RandState = 0x12345678;
    int cells = Rows * Cols;
    BOOLEAN roomy = cells - 9 >= Mines;
    for (int placed = 0; placed < Mines;) {
        int i = (int)(Rand() % (ULONG)cells);
        if (Mine[i] || i == Safe || (roomy && Adjacent(i, Safe))) continue;
        Mine[i] = 1;
        placed++;
    }
    for (int i = 0; i < cells; i++) {
        int nb[8], n = Neighbours(i, nb);
        Num[i] = 0;
        for (int k = 0; k < n; k++) Num[i] += Mine[nb[k]];
    }
}

static VOID Statistics(VOID);

static VOID EndAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) { NewGame(); ShInvalidateWindow(&MineWindow); }
}

static VOID GameOver(BOOLEAN Win)
{
    State = Win ? GS_WON : GS_LOST;
    BOOLEAN stats = Level != CUSTOM, record = FALSE;     /* custom games aren't counted, as in Windows */
    if (stats) Played[Level]++;
    if (Win) {
        if (stats) {
            Won[Level]++;
            if (!Best[Level] || Seconds < Best[Level]) { Best[Level] = MAX(Seconds, 1u); record = TRUE; }
        }
        if (Sound) ShPlaySound(SND_NOTIFY);
        for (int i = 0; i < Rows * Cols; i++) if (Mine[i]) Mark[i] = 1;    /* flag the rest */
        Flags = Mines;
    } else {
        for (int i = 0; i < Rows * Cols; i++) {
            if (Mine[i] && Mark[i] != 1) Open[i] = 1;
            if (!Mine[i] && Mark[i] == 1) Wrong[i] = 1;
        }
        if (Sound) ShPlaySound(SND_CRITICAL); else ShDing();
    }
    SaveStats();
    ShInvalidateWindow(&MineWindow);
    static PCSTR const b[] = { "Play again", "Close" };
    if (Win && !stats)
        _snprintf(WinText, sizeof(WinText), "Congratulations, you won the game!\nTime: %u seconds\nCustom board: %d x %d, %d mines",
                  Seconds, Rows, Cols, Mines);
    else if (Win)
        _snprintf(WinText, sizeof(WinText), "Congratulations, you won the game!\nTime: %u seconds%s\nBest %s time: %u seconds\nGames won: %u of %u",
                  Seconds, record ? "  (a new best time!)" : "", Levels[Level].Name, Best[Level], Won[Level], Played[Level]);
    else if (!stats)
        _snprintf(WinText, sizeof(WinText), "Sorry, you hit a mine. Better luck next time!\nTime: %u seconds", Seconds);
    else
        _snprintf(WinText, sizeof(WinText), "Sorry, you hit a mine. Better luck next time!\nTime: %u seconds\nGames won: %u of %u",
                  Seconds, Won[Level], Played[Level]);
    ShMessageBox(&MineWindow, Win ? "Game won" : "Game lost", WinText, Win ? MB_ICON_INFO : MB_ICON_NONE, b, 2, 0, 1,
                 EndAnswer, NULL);
}

static VOID Reveal(int Start)
{
    static int queue[MAX_CELLS];
    int head = 0, tail = 0;
    queue[tail++] = Start;
    while (head < tail) {
        int i = queue[head++];
        if (Open[i] || Mark[i] == 1) continue;
        Open[i] = 1;
        Mark[i] = 0;
        Opened++;
        if (Num[i]) continue;
        int nb[8], n = Neighbours(i, nb);
        for (int k = 0; k < n; k++) if (!Open[nb[k]] && !Mine[nb[k]] && Mark[nb[k]] != 1 && tail < MAX_CELLS) queue[tail++] = nb[k];
    }
}

static VOID OpenCell(int i)
{
    if (State == GS_WON || State == GS_LOST || Open[i] || Mark[i] == 1) return;
    if (State == GS_READY) {
        PlaceMines(i);
        State = GS_PLAYING;
        StartTick = ShTicks();
        Seconds = 1;                                  /* the clock starts at 1, like Windows */
    }
    if (Mine[i]) { Exploded = i; Open[i] = 1; GameOver(FALSE); return; }
    if (Sound) ShPlaySound(SND_NAVIGATE);
    Reveal(i);
    if (Opened == Rows * Cols - Mines) GameOver(TRUE);
}

static VOID Chord(int i)
{
    int nb[8], n = Neighbours(i, nb), flags = 0;
    for (int k = 0; k < n; k++) if (Mark[nb[k]] == 1) flags++;
    if (flags != Num[i]) return;
    for (int k = 0; k < n && State == GS_PLAYING; k++)
        if (!Open[nb[k]] && Mark[nb[k]] != 1) OpenCell(nb[k]);
}

/* ================================================================ painting */
static VOID Segment(PSURFACE s, LONG x, LONG y, int Seg, BOOLEAN On)
{
    static const signed char g[7][4] = {               /* x, y, w, h for segments a..g in a 13x23 cell */
        { 2, 0, 9, 2 }, { 11, 2, 2, 8 }, { 11, 13, 2, 8 }, { 2, 21, 9, 2 }, { 0, 13, 2, 8 }, { 0, 2, 2, 8 }, { 2, 10, 9, 2 } };
    GdiFillRect(s, MakeRect(x + g[Seg][0], y + g[Seg][1], g[Seg][2], g[Seg][3]), On ? RGB(255, 52, 36) : RGB(64, 14, 12));
}

static VOID DrawDigits(PSURFACE s, RECT r, LONG Value)
{
    static const UCHAR masks[10] = { 0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F };
    GdiFillRect(s, r, RGB(0, 0, 0));
    Cl99Edge(s, r, RGB(128, 128, 128), RGB(255, 255, 255));
    BOOLEAN neg = Value < 0;
    ULONG v = (ULONG)(neg ? -Value : Value);
    if (v > 999) v = 999;
    if (neg && v > 99) v = 99;
    for (int d = 0; d < 3; d++) {
        LONG x = r.left + 3 + d * 15, y = r.top + 2;
        int digit = d == 0 ? (int)(v / 100) : d == 1 ? (int)(v / 10 % 10) : (int)(v % 10);
        UCHAR m = masks[digit];
        if (d == 0 && neg) m = 0x40;                  /* a minus sign */
        for (int sg = 0; sg < 7; sg++) Segment(s, x, y, sg, (m >> sg) & 1);
    }
}

static VOID Arc(PSURFACE s, LONG cx, LONG cy, LONG r, BOOLEAN Smile, ULONG Color)
{
    /* a half circle from 9 short lines: the bottom half for a smile, the top half for a frown */
    static const signed char pts[10][2] = { { -10, 0 }, { -10, 2 }, { -9, 4 }, { -7, 6 }, { -4, 8 }, { 0, 9 },
                                            { 4, 8 }, { 7, 6 }, { 9, 4 }, { 10, 2 } };
    for (int k = 0; k + 1 < 10; k++) {
        LONG x0 = cx + pts[k][0] * r / 10, y0 = cy + (Smile ? 1 : -1) * pts[k][1] * r / 10;
        LONG x1 = cx + pts[k + 1][0] * r / 10, y1 = cy + (Smile ? 1 : -1) * pts[k + 1][1] * r / 10;
        GdiLine(s, x0, y0, x1, y1, Color);
        GdiLine(s, x0, y0 + 1, x1, y1 + 1, Color);
    }
}

static VOID DrawFace(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT b = FaceRect(c);
    BOOLEAN pressed = w->Pressed == MS_EL_FACE, hot = w->Hot == MS_EL_FACE;
    UNREFERENCED_PARAMETER(hot);
    GdiFillRect(s, b, RGB(192, 192, 192));
    if (pressed) Cl99Edge(s, b, RGB(128, 128, 128), RGB(128, 128, 128));
    else { Cl99Edge(s, b, RGB(255, 255, 255), RGB(128, 128, 128)); Cl99Edge(s, InflateRectR(b, -1), RGB(255, 255, 255), RGB(128, 128, 128)); }
    LONG cx = (b.left + b.right) / 2 + (pressed ? 1 : 0), cy = (b.top + b.bottom) / 2 + (pressed ? 1 : 0);
    RECT f = MakeRect(cx - 9, cy - 9, 18, 18);
    GdiRoundRect(s, f, 9, RGB(255, 255, 0), RGB(255, 255, 0));
    GdiRoundFrame(s, f, 9, RGB(0, 0, 0));
    ULONG ink = RGB(0, 0, 0);
    BOOLEAN worried = w->Pressed >= MS_EL_CELL && (State == GS_READY || State == GS_PLAYING);
    if (State == GS_WON) {                                            /* sunglasses */
        GdiFillRect(s, MakeRect(cx - 6, cy - 4, 5, 3), ink);
        GdiFillRect(s, MakeRect(cx + 1, cy - 4, 5, 3), ink);
        GdiFillRect(s, MakeRect(cx - 8, cy - 4, 16, 1), ink);
        Arc(s, cx, cy + 2, 4, TRUE, ink);
    } else if (State == GS_LOST) {                                    /* X eyes and a frown */
        for (int e = -1; e <= 1; e += 2) {
            LONG ex = cx + e * 5;
            LONG ex2 = cx + e * 3;
            GdiLine(s, ex2 - 1, cy - 4, ex2 + 1, cy - 2, ink);
            GdiLine(s, ex2 + 1, cy - 4, ex2 - 1, cy - 2, ink);
            UNREFERENCED_PARAMETER(ex);
        }
        Arc(s, cx, cy + 6, 4, FALSE, ink);
    } else {
        GdiFillRect(s, MakeRect(cx - 4, cy - 4, 2, 2), ink);
        GdiFillRect(s, MakeRect(cx + 2, cy - 4, 2, 2), ink);
        if (worried) GdiRoundFrame(s, MakeRect(cx - 2, cy + 1, 5, 5), 2, ink);
        else Arc(s, cx, cy + 1, 5, TRUE, ink);
    }
}

static VOID DrawFlag(PSURFACE s, RECT r)
{
    LONG x = r.left, y = r.top;                                       /* the classic flag: black foot, red pennant */
    GdiFillRect(s, MakeRect(x + 4, y + 12, 8, 2), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(x + 6, y + 11, 4, 1), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(x + 8, y + 3, 1, 9), RGB(0, 0, 0));
    for (int i = 0; i <= 4; i++) {
        int len = 5 - (i < 2 ? 2 - i : i - 2) * 2;
        GdiFillRect(s, MakeRect(x + 8 - len, y + 3 + i, len, 1), RGB(255, 0, 0));
    }
}

static VOID DrawMine(PSURFACE s, RECT r)
{
    LONG cx = r.left + 8, cy = r.top + 8;                             /* the classic mine: a black ball with spikes and a shine */
    GdiFillRect(s, MakeRect(cx - 6, cy, 13, 1), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(cx, cy - 6, 1, 13), RGB(0, 0, 0));
    GdiLine(s, cx - 4, cy - 4, cx + 4, cy + 4, RGB(0, 0, 0));
    GdiLine(s, cx + 4, cy - 4, cx - 4, cy + 4, RGB(0, 0, 0));
    GdiRoundRect(s, MakeRect(cx - 4, cy - 4, 9, 9), 4, RGB(0, 0, 0), RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(cx - 2, cy - 2, 2, 2), RGB(255, 255, 255));
}

static __attribute__((unused)) ULONG PanelTop(VOID) { return ShMix(RGB(255, 255, 255), ShColors.Accent, 22); }
static __attribute__((unused)) ULONG PanelBottom(VOID) { return ShMix(RGB(255, 255, 255), ShColors.Accent, 50); }

static PSURFACE TileSurf[2];
static ULONG TileAccent = 0xFFFFFFFF;

static __attribute__((unused)) PSURFACE Tile(BOOLEAN Hot)
{
    if (TileAccent != ShColors.Accent) {                  /* the theme changed: redraw the two tiles */
        TileAccent = ShColors.Accent;
        ULONG acc = ShColors.Accent, bg = ShMix(PanelTop(), PanelBottom(), 160);
        for (int h = 0; h < 2; h++) {
            if (!TileSurf[h]) TileSurf[h] = GdiCreateSurface(CELL, CELL);
            PSURFACE t = TileSurf[h];
            if (!t) continue;
            GdiSetClip(t, NULL);
            GdiFillRect(t, MakeRect(0, 0, CELL, CELL), bg);
            RECT r = MakeRect(1, 1, CELL - 2, CELL - 2);
            GdiRoundRect(t, r, 3, ShMix(acc, RGB(255, 255, 255), h ? 170 : 120), ShMix(acc, RGB(0, 0, 0), h ? 0 : 30));
            GdiRoundRect(t, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, (r.bottom - r.top) / 2), 2,
                         ARGB(h ? 150 : 110, 255, 255, 255), ARGB(25, 255, 255, 255));
            GdiRoundFrame(t, r, 3, ARGB(170, 10, 20, 40));
        }
    }
    return TileSurf[Hot ? 1 : 0];
}

static BOOLEAN ShowPressed(PSHWINDOW w, int i)
{
    if (State == GS_WON || State == GS_LOST || w->Pressed < MS_EL_CELL) return FALSE;
    int p = w->Pressed - MS_EL_CELL;
    if (Open[i] || Mark[i] == 1) return FALSE;
    if (p == i) return TRUE;
    return Open[p] && Num[p] && Adjacent(i, p);                       /* chord preview */
}

static VOID DrawCell(PSHWINDOW w, PSURFACE s, RECT c, int i)
{
    RECT r = CellRect(c, i);
    static const ULONG numColors[9] = { 0, RGB(25, 80, 215), RGB(30, 130, 30), RGB(210, 30, 30), RGB(30, 30, 140),
                                        RGB(130, 20, 20), RGB(0, 128, 128), RGB(0, 0, 0), RGB(110, 110, 110) };
    if (Open[i] || ShowPressed(w, i)) {
        BOOLEAN boom = i == Exploded;
        GdiFillRect(s, r, boom ? RGB(255, 0, 0) : RGB(192, 192, 192));
        GdiFillRect(s, MakeRect(r.left, r.top, CELL, 1), RGB(128, 128, 128));
        GdiFillRect(s, MakeRect(r.left, r.top, 1, CELL), RGB(128, 128, 128));
        if (!Open[i]) return;
        if (Mine[i]) { DrawMine(s, r); return; }
        if (Num[i]) {
            CHAR t[2] = { (CHAR)('0' + Num[i]), 0 };
            LONG tw = FontMeasure(Apxw.FontUiBold, t);
            FontDraw(s, Apxw.FontUiBold, r.left + (CELL - tw) / 2 + 1, r.top + 13, t, numColors[Num[i]]);
        }
        return;
    }
    /* an unopened square: grey and raised, two pixels of edge, as in its day */
    GdiFillRect(s, r, RGB(192, 192, 192));
    Cl99Edge(s, r, RGB(255, 255, 255), RGB(128, 128, 128));
    Cl99Edge(s, InflateRectR(r, -1), RGB(255, 255, 255), RGB(128, 128, 128));
    if (Mark[i] == 1) {
        DrawFlag(s, r);
        if (Wrong[i]) {                                               /* a flag on a square without a mine */
            GdiLine(s, r.left + 4, r.top + 4, r.right - 5, r.bottom - 5, RGB(230, 20, 20));
            GdiLine(s, r.left + 5, r.top + 4, r.right - 4, r.bottom - 5, RGB(230, 20, 20));
            GdiLine(s, r.right - 5, r.top + 4, r.left + 4, r.bottom - 5, RGB(230, 20, 20));
            GdiLine(s, r.right - 4, r.top + 4, r.left + 5, r.bottom - 5, RGB(230, 20, 20));
        }
    } else if (Mark[i] == 2) {
        LONG tw = FontMeasure(Apxw.FontUiBold, "?");
        FontDraw(s, Apxw.FontUiBold, r.left + (CELL - tw) / 2, r.top + 13, "?", RGB(0, 0, 0));
    }
}

static VOID DrawCursor(PSURFACE s, RECT c)
{
    if (Cursor < 0 || Cursor >= Rows * Cols) return;
    RECT r = InflateRectR(CellRect(c, Cursor), -1);
    GdiRoundFrame(s, r, 2, RGB(255, 190, 40));
    GdiRoundFrame(s, InflateRectR(r, -1), 2, RGB(30, 40, 60));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    /* menu bar */
    RECT bar = BarRect(c);
    Cl99MenuBar(s, (RECT){ bar.left, bar.top, bar.right, bar.bottom + 1 }, MenuNames, 2, w->Hot - MS_EL_MENU, w->Pressed - MS_EL_MENU, NULL);
    /* Apex97's: grey, the counters and the face in a sunken strip, the board sunken under it */
    RECT game = { c.left, bar.bottom + 1, c.right, c.bottom };
    GdiFillRect(s, game, RGB(192, 192, 192));
    Cl99Edge(s, game, RGB(255, 255, 255), RGB(128, 128, 128));
    RECT h = HeadRect(c);
    Cl99Edge(s, h, RGB(128, 128, 128), RGB(255, 255, 255));
    Cl99Edge(s, InflateRectR(h, -1), RGB(128, 128, 128), RGB(255, 255, 255));
    DrawDigits(s, CounterRect(c), Mines - Flags);
    DrawDigits(s, TimerRect(c), (LONG)Seconds);
    DrawFace(w, s, c);
    /* board */
    RECT board = { BoardLeft(c) - 3, BoardTop(c) - 3, BoardLeft(c) + Cols * CELL + 3, BoardTop(c) + Rows * CELL + 3 };
    Cl99Edge(s, board, RGB(128, 128, 128), RGB(255, 255, 255));
    Cl99Edge(s, InflateRectR(board, -1), RGB(128, 128, 128), RGB(255, 255, 255));
    Cl99Edge(s, InflateRectR(board, -2), RGB(128, 128, 128), RGB(255, 255, 255));
    RECT clip = s->Clip;
    for (int i = 0; i < Rows * Cols; i++) {
        RECT r = CellRect(c, i), x;
        if (IntersectRect(&x, &clip, &r)) DrawCell(w, s, c, i);
    }
    DrawCursor(s, c);
}

/* ================================================================ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 2; i++) { RECT r = MenuItemRect(c, i); if (PtInRect(&r, x, y)) return MS_EL_MENU + i; }
    RECT f = FaceRect(c);
    if (PtInRect(&f, x, y)) return MS_EL_FACE;
    LONG bx = x - BoardLeft(c), by = y - BoardTop(c);
    if (bx >= 0 && by >= 0 && bx < Cols * CELL && by < Rows * CELL) return MS_EL_CELL + (int)(by / CELL) * Cols + (int)(bx / CELL);
    return 0;
}

static VOID SetLevel(int L)
{
    if (L == Level && State == GS_READY) return;
    Level = L;
    NewGame();
    SaveStats();
}

static VOID StatsAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 1) {
        memset(Best, 0, sizeof(Best));
        memset(Played, 0, sizeof(Played));
        memset(Won, 0, sizeof(Won));
        SaveStats();
    }
}

static VOID Statistics(VOID)
{
    CHAR t[300];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        CHAR best[24];
        best[0] = 0;
        if (Best[i]) _snprintf(best, sizeof(best), "%u s", Best[i]); else strcpy(best, "none yet");
        n += _snprintf(t + n, sizeof(t) - n, "%s: best time %s, won %u of %u%s", Levels[i].Name, best, Won[i], Played[i], i < 2 ? "\n" : "");
    }
    static PCSTR const b[] = { "OK", "Reset" };
    ShMessageBox(&MineWindow, "Minesweeper Statistics", t, MB_ICON_INFO, b, 2, 0, 0, StatsAnswer, NULL);
}

static int ReadNumber(PCSTR *p)
{
    while (**p && (**p < '0' || **p > '9')) (*p)++;
    if (!**p) return -1;
    int v = 0;
    while (**p >= '0' && **p <= '9') { v = v * 10 + (**p - '0'); (*p)++; if (v > 9999) v = 9999; }
    return v;
}

static VOID CustomAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    PCSTR p = Text;
    int h = ReadNumber(&p), w = ReadNumber(&p), m = ReadNumber(&p);
    if (h < 0 || w < 0 || m < 0) {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&MineWindow, "Custom Field", "Type the height, width and number of mines, such as \"16 30 99\".",
                     MB_ICON_WARNING, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    CustomRows = CLAMP(h, 9, 24);                    /* clamped to Windows' limits */
    CustomCols = CLAMP(w, 9, 30);
    CustomMines = CLAMP(m, 10, (CustomRows - 1) * (CustomCols - 1));
    Level = CUSTOM;
    NewGame();
    SaveStats();
    ShInvalidateWindow(&MineWindow);
}

static VOID Command(int Cmd)
{
    switch (Cmd) {
    case MC_NEW: NewGame(); break;
    case MC_CUSTOM: {
        CHAR init[32];
        _snprintf(init, sizeof(init), "%d %d %d", CustomRows, CustomCols, CustomMines);
        ShInputBox(&MineWindow, "Custom Field", "Height (9-24), width (9-30) and mines (10 up to (height-1) x (width-1)):",
                   init, "OK", NULL, FALSE, CustomAnswer, NULL);
        break;
    }
    case MC_SOUND: Sound = !Sound; SaveStats(); if (Sound) ShPlaySound(SND_DING); break;
    case MC_BEGINNER: SetLevel(0); break;
    case MC_INTERMEDIATE: SetLevel(1); break;
    case MC_EXPERT: SetLevel(2); break;
    case MC_MARKS:
        Marks = !Marks;
        if (!Marks) for (int i = 0; i < Rows * Cols; i++) if (Mark[i] == 2) Mark[i] = 0;
        SaveStats();
        break;
    case MC_STATS: Statistics(); break;
    case MC_EXIT: ShRequestClose(&MineWindow); break;
    case MC_HOWTO: {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&MineWindow, "How to Play",
                     "Open every square that doesn't hide a mine.\n"
                     "Left-click opens a square. A number tells how many of the 8 squares around it hide mines.\n"
                     "Right-click marks a square with a flag (and then a question mark).\n"
                     "Click an opened number when all its mines are flagged to open the squares around it.\n"
                     "With the keyboard: the arrow keys move, Space or Enter opens, F flags.\n"
                     "The first click is always safe. F2 starts a new game. The clock stops while the window is minimized.",
                     MB_ICON_QUESTION, ok, 1, 0, 0, NULL, NULL);
        break;
    }
    case MC_ABOUT: {
        static PCSTR const ok[] = { "OK" };
        CHAR m[160];
        _snprintf(m, sizeof(m), "ApexOS 2003 Minesweeper\nVersion %u.%u, build %u", APEX_VERSION_MAJOR, APEX_VERSION_MINOR, NtBuildNumber);
        ShMessageBox(&MineWindow, "About Minesweeper", m, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        break;
    }
    default: break;
    }
    ShInvalidateWindow(&MineWindow);
}

static VOID ShowMenu(PSHWINDOW w, int i)
{
    RECT c = ShClientRect(w), r = MenuItemRect(c, i);
    if (i == 0) {
        SH_MENU_ITEM m[] = {
            { "New Game\tF2", MC_NEW }, { NULL },
            { "Beginner", MC_BEGINNER, FALSE, Level == 0 }, { "Intermediate", MC_INTERMEDIATE, FALSE, Level == 1 },
            { "Expert", MC_EXPERT, FALSE, Level == 2 }, { "Custom...", MC_CUSTOM, FALSE, Level == CUSTOM }, { NULL },
            { "Marks (?)", MC_MARKS, FALSE, Marks }, { "Sound", MC_SOUND, FALSE, Sound }, { NULL },
            { "Statistics...\tF4", MC_STATS }, { NULL }, { "Exit", MC_EXIT } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
    } else {
        SH_MENU_ITEM m[] = { { "How to Play\tF1", MC_HOWTO }, { "About Minesweeper", MC_ABOUT } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
    }
}

static VOID MenuCommand(PSHWINDOW w, int Cmd) { UNREFERENCED_PARAMETER(w); Command(Cmd); }

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= MS_EL_MENU && id < MS_EL_MENU + 2) { ShowMenu(w, id - MS_EL_MENU); return; }
    if (id == MS_EL_FACE) { NewGame(); ShInvalidateWindow(w); return; }
    if (id >= MS_EL_CELL) {
        int i = id - MS_EL_CELL;
        if (Open[i] && Num[i] && State == GS_PLAYING) Chord(i);
        else OpenCell(i);
        ShInvalidateWindow(w);
    }
}

/* right-click: flag, question mark (when Marks is on), nothing */
static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id < MS_EL_CELL || State == GS_WON || State == GS_LOST) return;
    int i = id - MS_EL_CELL;
    if (Open[i]) return;
    if (Sound) ShPlaySound(SND_MENU);
    if (Mark[i] == 0) { Mark[i] = 1; Flags++; }
    else if (Mark[i] == 1) { Mark[i] = Marks ? 2 : 0; Flags--; }
    else Mark[i] = 0;
    ShInvalidate(CellRect(ShClientRect(w), i));
    ShInvalidate(CounterRect(ShClientRect(w)));
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    /* playing with the keyboard: the arrows (main or keypad) move a highlighted square */
    int dx = 0, dy = 0;
    if (k->Code == 0x48) dy = -1; else if (k->Code == 0x50) dy = 1; else if (k->Code == 0x4B) dx = -1; else if (k->Code == 0x4D) dx = 1;
    if ((dx || dy) && !k->Alt) {
        if (Cursor < 0) Cursor = (Rows / 2) * Cols + Cols / 2;
        else {
            int r = CLAMP(Cursor / Cols + dy, 0, Rows - 1), cc = CLAMP(Cursor % Cols + dx, 0, Cols - 1);
            Cursor = r * Cols + cc;
        }
        ShInvalidateWindow(w);
        return;
    }
    if (Cursor >= 0 && !k->Alt && !k->Ctrl && (k->Ch == ' ' || k->Ch == '\n')) {
        Click(w, MS_EL_CELL + Cursor, 0, 0, FALSE);
        return;
    }
    if (Cursor >= 0 && !k->Alt && !k->Ctrl && (k->Ch == 'f' || k->Ch == 'F')) {
        ContextMenu(w, MS_EL_CELL + Cursor, 0, 0);
        return;
    }
    if (k->E0) return;
    if (k->Alt) { if (k->Code == 0x22) ShowMenu(w, 0); else if (k->Code == 0x23) ShowMenu(w, 1); return; }
    if (k->Code == 0x3C) { Command(MC_NEW); return; }                 /* F2 */
    if (k->Code == 0x3E && !k->Alt) { Command(MC_STATS); return; }    /* F4 */
    if (k->Code == 0x3B) { Command(MC_HOWTO); return; }               /* F1 */
}

static VOID Tick(PSHWINDOW w)
{
    if (State != GS_PLAYING) { PausedAt = 0; return; }
    ULONGLONG now = ShTicks();
    if (w->Minimized) {                               /* the clock stops while the game is out of sight */
        if (!PausedAt) PausedAt = now;
        return;
    }
    if (PausedAt) { StartTick += now - PausedAt; PausedAt = 0; }
    ULONG s = (ULONG)((now - StartTick) / 1000) + 1;
    if (s > 999) s = 999;
    if (s != Seconds) {
        Seconds = s;
        ShInvalidate(TimerRect(ShClientRect(w)));
    }
}

static VOID WindowOpened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!Loaded) LoadStats();
    NewGame();
}

VOID MineInitialize(VOID)
{
    SHWINDOW *w = &MineWindow;
    w->Title = "Minesweeper";
    w->Icon = ShIcons.Mine;
    w->Rect = MakeRect(380, 120, 300, 360);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Click = Click;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = MenuCommand;
    w->Key = Key;
    w->Tick = Tick;
    w->Opened = WindowOpened;
    RandState = 0x9E3779B9;
    NewGame();
}
