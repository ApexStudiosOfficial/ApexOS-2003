/*
 * pos.c - Theater POS (ApexOS Embedded, Milestone 38): a sample point-of-sale program for a movie
 * theater's box office and snack bar, and the program ApexOS Embedded's disc starts by itself
 * when the desktop appears (its shortcut is in everyone's Startup folder, \SystemRoot\STARTUP).
 *
 *   Tickets      the movies as cards; pick one, a showtime (with the seats left) and how many
 *                adult, child and senior tickets
 *   Snacks       the snack bar's items, one press each
 *   the order    on the right: the lines, subtotal, tax and total; Cash (with a keypad and the
 *                change) or Card (a pretend terminal), then the receipt
 *   Report       today's sales: orders, tickets for each showing, snacks, tax; Close Day
 *   Manager      behind a PIN (1234 to start with): the theater's name, colours, light or dark,
 *                tax, ticket prices, the movies and their showtimes, the snacks, and whether it
 *                starts with ApexOS and fills the screen
 *
 * Everything is kept in C:\ApexOS\POS\THEATER.INI, and each sale is added to SALES.LOG. Made big
 * and plain for a touch screen: every control is a large button.
 */
#include "shell.h"

SHWINDOW PosWindow;

#define MAX_MOVIES  10
#define MAX_TIMES   6
#define MAX_SNACKS  12
#define MAX_LINES   24
#define PALETTE     10

static const ULONG Palette[PALETTE] = {
    RGB(190, 30, 45), RGB(30, 90, 190), RGB(0, 130, 140), RGB(110, 50, 170), RGB(205, 145, 20),
    RGB(30, 140, 70), RGB(220, 95, 20), RGB(70, 84, 104), RGB(190, 40, 130), RGB(28, 28, 32),
};

typedef struct {
    CHAR Title[48];
    CHAR Rating[8];
    USHORT Minutes, Screen, Seats;
    UCHAR Color, TimeCount;
    USHORT Times[MAX_TIMES];            /* minutes after midnight */
    USHORT Sold[MAX_TIMES];             /* today */
} MOVIE;

typedef struct { CHAR Name[32]; ULONG Cents; ULONG SoldToday; } SNACK;

static struct {
    CHAR Name[48];
    ULONG Accent;                       /* Palette index */
    BOOLEAN Dark, FullScreen;
    ULONG TaxBp;                        /* basis points: 825 = 8.25% */
    ULONG Price[3];                     /* adult, child, senior, in cents */
    CHAR Pin[9];
} Cfg;

static MOVIE Movies[MAX_MOVIES];
static int MovieCount;
static SNACK Snacks[MAX_SNACKS];
static int SnackCount;
static const PCSTR TicketNames[3] = { "Adult", "Child", "Senior" };

/* the order being rung up */
typedef struct { BOOLEAN Ticket; int Movie, Time, Type, Snack; ULONG Qty, Cents; } LINE;
static LINE Lines[MAX_LINES];
static int LineCount, LineSel = -1;
static ULONG OrderNo = 1001;

/* today */
static ULONG DayOrders, DayTickets, DayTicketCents, DaySnackCents, DayTaxCents;

/* what's showing */
enum { TAB_TICKETS, TAB_SNACKS, TAB_REPORT, TAB_MANAGER, TAB_COUNT };
static const PCSTR TabNames[TAB_COUNT] = { "Tickets", "Snacks", "Report", "Manager" };
static int Tab;
static int MovieSel = -1, TimeSel = -1;
static ULONG Qty[3];
enum { OV_NONE, OV_PIN, OV_CASH, OV_CARD, OV_RECEIPT };
static int Overlay;
static CHAR Entry[12];                  /* the keypad's digits */
static ULONGLONG CardSince;
static BOOLEAN ManagerUnlocked;
static CHAR Note[160];                  /* a line under the order: what just happened */
static ULONGLONG NoteAt;
/* the last sale, for the receipt */
static LINE RLines[MAX_LINES];
static int RCount;
static ULONG RSub, RTax, RTotal, RTendered, RNo;
static BOOLEAN RCard;

/* Manager */
enum { SUB_GENERAL, SUB_MOVIES, SUB_SNACKS };
static int Sub;
static int MSel;                        /* the movie being edited */
enum { GE_NAME, GE_TAX, GE_ADULT, GE_CHILD, GE_SENIOR, GE_PIN, GE_COUNT };
enum { ME_TITLE, ME_RATING, ME_MINUTES, ME_SCREEN, ME_SEATS, ME_TIMES, ME_COUNT };
static SH_EDIT GEdit[GE_COUNT], MEdit[ME_COUNT], SEdit[MAX_SNACKS][2];
static int Focus = -1;                  /* an edit's element id */
static ULONG MColor;
static BOOLEAN WantMax;

enum {
    P_TAB = EL_FIRST, P_MOVIE = 20, P_TIME = 40, P_MINUS = 50, P_PLUS = 54, P_ADD = 58, P_SNACK = 60,
    P_LINE = 80, P_CASH = 110, P_CARD, P_REMOVE, P_CLEAR,
    P_KEY = 120, P_TENDER = 136, P_DONE = 144, P_BACK, P_NEWORDER,
    P_SUB = 150, P_GEDIT = 160, P_SWATCH = 170, P_DARK = 182, P_STARTUP, P_FULL, P_SAVE, P_LOCK,
    P_MLIST = 190, P_MADD = 202, P_MDEL, P_MEDIT = 206, P_MCOLOR = 214,
    P_SEDIT = 230, P_SDEL = 260, P_SADD = 275, P_CLOSEDAY = 280,
};

/* ================================================================ colours */
static ULONG Accent(VOID) { return Palette[Cfg.Accent % PALETTE]; }
static ULONG Back(VOID) { return Cfg.Dark ? RGB(22, 23, 27) : RGB(238, 239, 242); }
static ULONG Panel(VOID) { return Cfg.Dark ? RGB(34, 36, 42) : RGB(255, 255, 255); }
static ULONG Panel2(VOID) { return Cfg.Dark ? RGB(46, 48, 56) : RGB(228, 230, 235); }
static ULONG Ink(VOID) { return Cfg.Dark ? RGB(240, 241, 245) : RGB(24, 26, 32); }
static ULONG Dim(VOID) { return Cfg.Dark ? RGB(150, 154, 166) : RGB(100, 106, 118); }
static ULONG Lighter(ULONG c, ULONG t) { return RGB(GetR(c) + (255 - GetR(c)) * t / 100, GetG(c) + (255 - GetG(c)) * t / 100, GetB(c) + (255 - GetB(c)) * t / 100); }
static ULONG Darker(ULONG c, ULONG t) { return RGB(GetR(c) * (100 - t) / 100, GetG(c) * (100 - t) / 100, GetB(c) * (100 - t) / 100); }

static VOID Money(PCHAR Out, ULONG Size, ULONG Cents) { _snprintf(Out, Size, "$%u.%02u", Cents / 100, Cents % 100); }
static VOID ClockText(PCHAR Out, ULONG Size, USHORT Min)
{
    ULONG h = Min / 60, m = Min % 60;
    _snprintf(Out, Size, "%u:%02u %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
}
static USHORT NowMinutes(VOID)
{
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    return (USHORT)(tf.Hour * 60 + tf.Minute);
}

/* a big touch button: filled, rounded */
static VOID Button(PSURFACE s, RECT r, PCSTR Text, ULONG Fill, BOOLEAN Hot, BOOLEAN Pressed, BOOLEAN Enabled)
{
    ULONG f = !Enabled ? Panel2() : Pressed ? Darker(Fill, 18) : Hot ? Lighter(Fill, 12) : Fill;
    GdiRoundRect(s, r, 6, f, f);
    ULONG lum = (GetR(f) * 30 + GetG(f) * 59 + GetB(f) * 11) / 100;
    ULONG ink = !Enabled ? Dim() : lum > 150 ? RGB(24, 26, 32) : RGB(255, 255, 255);
    LONG tw = FontMeasure(Apxw.FontUiBold, Text);
    FontDrawFit(s, Apxw.FontUiBold, MAX(r.left + 8, (r.left + r.right - tw) / 2), (r.top + r.bottom) / 2 + 5, Text, ink, r.right - r.left - 16);
}

/* ================================================================ the settings file */
static const WCHAR PosDir[] = L"C:\\ApexOS\\POS", PosIni[] = L"C:\\ApexOS\\POS\\THEATER.INI", PosLog[] = L"C:\\ApexOS\\POS\\SALES.LOG";

static VOID Defaults(VOID)
{
    memset(&Cfg, 0, sizeof(Cfg));
    strcpy(Cfg.Name, "Apex Cinemas");
    Cfg.Accent = 0;
    Cfg.Dark = TRUE;
    Cfg.FullScreen = TRUE;
    Cfg.TaxBp = 825;
    Cfg.Price[0] = 1250; Cfg.Price[1] = 900; Cfg.Price[2] = 1000;
    strcpy(Cfg.Pin, "1234");
    static const struct { PCSTR T, R; USHORT Min, Scr, Seats; UCHAR C; USHORT Times[4]; } m[] = {
        { "Rocket Rangers 3", "PG", 104, 1, 180, 1, { 11 * 60, 13 * 60 + 40, 16 * 60 + 20, 19 * 60 } },
        { "The Quiet Harbor", "PG-13", 128, 2, 120, 2, { 12 * 60 + 15, 15 * 60 + 30, 18 * 60 + 45, 21 * 60 + 50 } },
        { "Neon Run", "R", 117, 3, 140, 8, { 14 * 60, 17 * 60 + 10, 20 * 60 + 15, 22 * 60 + 40 } },
        { "Galaxy Paws", "G", 92, 4, 90, 4, { 10 * 60 + 30, 12 * 60 + 45, 15 * 60, 17 * 60 + 15 } },
        { "Frostbound", "PG-13", 141, 5, 200, 5, { 13 * 60, 16 * 60 + 40, 20 * 60 + 20, 0 } },
        { "Paper Dragons", "PG", 99, 6, 80, 6, { 11 * 60 + 15, 13 * 60 + 30, 15 * 60 + 45, 18 * 60 } },
    };
    MovieCount = (int)ARRAYSIZE(m);
    memset(Movies, 0, sizeof(Movies));
    for (int i = 0; i < MovieCount; i++) {
        MOVIE *v = &Movies[i];
        strcpy(v->Title, m[i].T);
        strcpy(v->Rating, m[i].R);
        v->Minutes = m[i].Min; v->Screen = m[i].Scr; v->Seats = m[i].Seats; v->Color = m[i].C;
        for (int k = 0; k < 4; k++) if (m[i].Times[k]) v->Times[v->TimeCount++] = m[i].Times[k];
    }
    static const struct { PCSTR N; ULONG C; } sn[] = {
        { "Popcorn (Small)", 650 }, { "Popcorn (Medium)", 775 }, { "Popcorn (Large)", 875 }, { "Soda (Small)", 475 },
        { "Soda (Medium)", 550 }, { "Soda (Large)", 625 }, { "Candy", 450 }, { "Nachos", 700 }, { "Hot Dog", 650 },
        { "Bottled Water", 400 }, { "Pretzel Bites", 600 }, { "Combo: Popcorn + Soda", 1250 },
    };
    SnackCount = (int)ARRAYSIZE(sn);
    memset(Snacks, 0, sizeof(Snacks));
    for (int i = 0; i < SnackCount; i++) { strcpy(Snacks[i].Name, sn[i].N); Snacks[i].Cents = sn[i].C; }
}

static ULONG ParseNum(PCSTR v) { ULONG n = 0; while (*v >= '0' && *v <= '9') n = n * 10 + (ULONG)(*v++ - '0'); return n; }

/* "12.50" or "$12.50" or "12" -> 1250 */
static BOOLEAN ParseMoney(PCSTR v, PULONG Cents)
{
    while (*v == ' ' || *v == '$') v++;
    if (!(*v >= '0' && *v <= '9') && *v != '.') return FALSE;
    ULONG d = 0, c = 0, places = 0;
    while (*v >= '0' && *v <= '9') d = d * 10 + (ULONG)(*v++ - '0');
    if (*v == '.') { v++; while (*v >= '0' && *v <= '9' && places < 2) { c = c * 10 + (ULONG)(*v++ - '0'); places++; } }
    if (places == 1) c *= 10;
    *Cents = d * 100 + c;
    return d < 100000;
}

/* "1:00 PM, 4:15 PM, 19:30" -> minutes */
static int ParseTimes(PCSTR v, USHORT *Out)
{
    int n = 0;
    while (*v && n < MAX_TIMES) {
        while (*v == ' ' || *v == ',') v++;
        if (!(*v >= '0' && *v <= '9')) break;
        ULONG h = ParseNum(v), m = 0;
        while (*v >= '0' && *v <= '9') v++;
        if (*v == ':') { v++; m = ParseNum(v); while (*v >= '0' && *v <= '9') v++; }
        while (*v == ' ') v++;
        if ((*v == 'P' || *v == 'p') && h < 12) h += 12;
        else if ((*v == 'A' || *v == 'a') && h == 12) h = 0;
        while (*v && *v != ',') v++;
        if (h < 24 && m < 60) Out[n++] = (USHORT)(h * 60 + m);
    }
    for (int a = 1; a < n; a++) for (int b = a; b > 0 && Out[b - 1] > Out[b]; b--) { USHORT t = Out[b]; Out[b] = Out[b - 1]; Out[b - 1] = t; }
    return n;
}

static VOID TimesText(const MOVIE *v, PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    Out[0] = 0;
    for (int k = 0; k < v->TimeCount && n + 12 < Size; k++) {
        CHAR t[16];
        ClockText(t, sizeof(t), v->Times[k]);
        n += (ULONG)_snprintf(Out + n, Size - n, "%s%s", k ? ", " : "", t);
    }
}

static VOID Load(VOID)
{
    Defaults();
    PCHAR d;
    ULONG len;
    if (!NT_SUCCESS(IoReadWholeFile(PosIni, (PVOID *)&d, &len))) return;
    MovieCount = SnackCount = 0;
    memset(Movies, 0, sizeof(Movies));
    memset(Snacks, 0, sizeof(Snacks));
    int section = 0;                    /* 1 theater, 2 movie, 3 snack */
    for (ULONG i = 0; i < len;) {
        CHAR l[200];
        ULONG n = 0;
        while (i < len && d[i] != '\r' && d[i] != '\n') { if (n + 1 < sizeof(l)) l[n++] = d[i]; i++; }
        while (i < len && (d[i] == '\r' || d[i] == '\n')) i++;
        l[n] = 0;
        if (!_stricmp(l, "[Theater]")) { section = 1; continue; }
        if (!_stricmp(l, "[Movie]")) { section = 2; if (MovieCount < MAX_MOVIES) MovieCount++; continue; }
        if (!_stricmp(l, "[Snack]")) { section = 3; if (SnackCount < MAX_SNACKS) SnackCount++; continue; }
        PCHAR eq = strchr(l, '=');
        if (!eq) continue;
        *eq = 0;
        PCSTR k = l, v = eq + 1;
        if (section == 1) {
            if (!_stricmp(k, "Name")) { strncpy(Cfg.Name, v, sizeof(Cfg.Name) - 1); }
            else if (!_stricmp(k, "Accent")) Cfg.Accent = ParseNum(v) % PALETTE;
            else if (!_stricmp(k, "Dark")) Cfg.Dark = ParseNum(v) != 0;
            else if (!_stricmp(k, "FullScreen")) Cfg.FullScreen = ParseNum(v) != 0;
            else if (!_stricmp(k, "Tax")) Cfg.TaxBp = MIN(ParseNum(v), 5000u);
            else if (!_stricmp(k, "Adult")) Cfg.Price[0] = ParseNum(v);
            else if (!_stricmp(k, "Child")) Cfg.Price[1] = ParseNum(v);
            else if (!_stricmp(k, "Senior")) Cfg.Price[2] = ParseNum(v);
            else if (!_stricmp(k, "Pin")) { strncpy(Cfg.Pin, v, sizeof(Cfg.Pin) - 1); }
            else if (!_stricmp(k, "NextOrder")) OrderNo = MAX(ParseNum(v), 1u);
        } else if (section == 2 && MovieCount) {
            MOVIE *m = &Movies[MovieCount - 1];
            if (!_stricmp(k, "Title")) strncpy(m->Title, v, sizeof(m->Title) - 1);
            else if (!_stricmp(k, "Rating")) strncpy(m->Rating, v, sizeof(m->Rating) - 1);
            else if (!_stricmp(k, "Minutes")) m->Minutes = (USHORT)MIN(ParseNum(v), 600u);
            else if (!_stricmp(k, "Screen")) m->Screen = (USHORT)MIN(ParseNum(v), 99u);
            else if (!_stricmp(k, "Seats")) m->Seats = (USHORT)MIN(ParseNum(v), 999u);
            else if (!_stricmp(k, "Color")) m->Color = (UCHAR)(ParseNum(v) % PALETTE);
            else if (!_stricmp(k, "Times")) m->TimeCount = (UCHAR)ParseTimes(v, m->Times);
        } else if (section == 3 && SnackCount) {
            SNACK *sn = &Snacks[SnackCount - 1];
            if (!_stricmp(k, "Name")) strncpy(sn->Name, v, sizeof(sn->Name) - 1);
            else if (!_stricmp(k, "Price")) sn->Cents = ParseNum(v);
        }
    }
    ExFreePool(d);
    if (!Cfg.Pin[0]) strcpy(Cfg.Pin, "1234");
}

static BOOLEAN EnsureDir(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN, FILE_DIRECTORY_FILE, 0, NULL))) return FALSE;   /* not installed: kept in memory */
    ZwClose(h);
    if (!NT_SUCCESS(ZwCreateFile(&h, PosDir, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static BOOLEAN Save(VOID)
{
    if (!EnsureDir()) return FALSE;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, 8192, 'soPT');
    if (!t) return FALSE;
    int n = _snprintf(t, 8192, "[Theater]\r\nName=%s\r\nAccent=%u\r\nDark=%u\r\nFullScreen=%u\r\nTax=%u\r\nAdult=%u\r\nChild=%u\r\nSenior=%u\r\n"
                      "Pin=%s\r\nNextOrder=%u\r\n", Cfg.Name, Cfg.Accent, Cfg.Dark ? 1 : 0, Cfg.FullScreen ? 1 : 0, Cfg.TaxBp,
                      Cfg.Price[0], Cfg.Price[1], Cfg.Price[2], Cfg.Pin, OrderNo);
    for (int i = 0; i < MovieCount && n < 7600; i++) {
        CHAR times[80];
        ULONG k = 0;
        times[0] = 0;
        for (int j = 0; j < Movies[i].TimeCount; j++)
            k += (ULONG)_snprintf(times + k, sizeof(times) - k, "%s%u:%02u", j ? "," : "", Movies[i].Times[j] / 60, Movies[i].Times[j] % 60);
        n += _snprintf(t + n, 8192 - n, "\r\n[Movie]\r\nTitle=%s\r\nRating=%s\r\nMinutes=%u\r\nScreen=%u\r\nSeats=%u\r\nColor=%u\r\nTimes=%s\r\n",
                       Movies[i].Title, Movies[i].Rating, Movies[i].Minutes, Movies[i].Screen, Movies[i].Seats, Movies[i].Color, times);
    }
    for (int i = 0; i < SnackCount && n < 7900; i++)
        n += _snprintf(t + n, 8192 - n, "\r\n[Snack]\r\nName=%s\r\nPrice=%u\r\n", Snacks[i].Name, Snacks[i].Cents);
    NTSTATUS st = IoWriteWholeFile(PosIni, t, (ULONG)n);
    ExFreePool(t);
    return NT_SUCCESS(st);
}

/* each sale, a line of SALES.LOG */
static VOID LogSale(VOID)
{
    if (!EnsureDir()) return;
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    CHAR l[200];
    int n = _snprintf(l, sizeof(l), "%04u-%02u-%02u %02u:%02u,order %u,%s,subtotal %u,tax %u,total %u\r\n", tf.Year, tf.Month, tf.Day, tf.Hour,
                      tf.Minute, RNo, RCard ? "card" : "cash", RSub, RTax, RTotal);
    PCHAR old = NULL;
    ULONG ol = 0;
    if (!NT_SUCCESS(IoReadWholeFile(PosLog, (PVOID *)&old, &ol))) { old = NULL; ol = 0; }
    if (ol > 256 * 1024) { ExFreePool(old); old = NULL; ol = 0; }        /* a fresh log once it's big */
    PCHAR all = ExAllocatePoolWithTag(NonPagedPool, ol + (ULONG)n, 'soPL');
    if (all) {
        if (old) memcpy(all, old, ol);
        memcpy(all + ol, l, (ULONG)n);
        IoWriteWholeFile(PosLog, all, ol + (ULONG)n);
        ExFreePool(all);
    }
    if (old) ExFreePool(old);
}

static VOID SetNote(PCSTR Format, ...)
{
    va_list ap;
    va_start(ap, Format);
    _vsnprintf(Note, sizeof(Note), Format, ap);
    va_end(ap);
    NoteAt = ShTicks();
}

/* ================================================================ the order */
static ULONG Subtotal(VOID) { ULONG t = 0; for (int i = 0; i < LineCount; i++) t += Lines[i].Cents * Lines[i].Qty; return t; }
static ULONG TaxOf(ULONG Sub) { return (Sub * Cfg.TaxBp + 5000) / 10000; }

static ULONG SeatsLeft(int m, int t)
{
    ULONG held = 0;                     /* already in this order */
    for (int i = 0; i < LineCount; i++) if (Lines[i].Ticket && Lines[i].Movie == m && Lines[i].Time == t) held += Lines[i].Qty;
    ULONG used = Movies[m].Sold[t] + held;
    return used >= Movies[m].Seats ? 0 : Movies[m].Seats - used;
}

static VOID AddLine(LINE l)
{
    for (int i = 0; i < LineCount; i++) {
        LINE *e = &Lines[i];
        if (e->Ticket == l.Ticket && (l.Ticket ? e->Movie == l.Movie && e->Time == l.Time && e->Type == l.Type : e->Snack == l.Snack)) {
            e->Qty += l.Qty;
            LineSel = i;
            return;
        }
    }
    if (LineCount >= MAX_LINES) { SetNote("The order is full: take payment first."); return; }
    Lines[LineCount] = l;
    LineSel = LineCount++;
}

static VOID LineText(const LINE *l, PCHAR Out, ULONG Size)
{
    if (l->Ticket) {
        CHAR t[16];
        ClockText(t, sizeof(t), Movies[l->Movie].Times[l->Time]);
        _snprintf(Out, Size, "%s - %s, %s", Movies[l->Movie].Title, t, TicketNames[l->Type]);
    } else _snprintf(Out, Size, "%s", Snacks[l->Snack].Name);
}

static VOID CompleteSale(BOOLEAN Card, ULONG Tendered)
{
    RSub = Subtotal();
    RTax = TaxOf(RSub);
    RTotal = RSub + RTax;
    RTendered = Card ? RTotal : Tendered;
    RCard = Card;
    RNo = OrderNo++;
    memcpy(RLines, Lines, sizeof(Lines));
    RCount = LineCount;
    for (int i = 0; i < LineCount; i++) {
        LINE *l = &Lines[i];
        if (l->Ticket) { Movies[l->Movie].Sold[l->Time] += (USHORT)l->Qty; DayTickets += l->Qty; DayTicketCents += l->Cents * l->Qty; }
        else { Snacks[l->Snack].SoldToday += l->Qty; DaySnackCents += l->Cents * l->Qty; }
    }
    DayOrders++;
    DayTaxCents += RTax;
    LineCount = 0;
    LineSel = -1;
    LogSale();
    Save();                             /* the next order number */
    Overlay = OV_RECEIPT;
    ShPlaySound(SND_NOTIFY);
}

/* ================================================================ layout */
#define TOP_H   64
#define ORDER_W 360

static RECT TopBar(RECT c) { return MakeRect(c.left, c.top, c.right - c.left, TOP_H); }
static RECT TabRect(RECT c, int i)
{
    LONG w = 118, x = c.right - ORDER_W - TAB_COUNT * (w + 6);
    return MakeRect(MAX(c.left + 300, x) + i * (w + 6), c.top + 12, w, TOP_H - 24);
}
static RECT MainArea(RECT c) { return (RECT){ c.left + 16, c.top + TOP_H + 16, c.right - ORDER_W - 16, c.bottom - 16 }; }
static RECT OrderArea(RECT c) { return (RECT){ c.right - ORDER_W, c.top + TOP_H, c.right, c.bottom }; }

/* Tickets: the movies in a grid of cards, then the showtimes and the ticket counts */
static int MovieCols(RECT a) { return MAX(1, (a.right - a.left + 12) / 300); }
/* the cards get shorter when there are many movies, so the picker below always fits */
static LONG CardH(RECT a)
{
    int rows = MAX(1, (MovieCount + MovieCols(a) - 1) / MovieCols(a));
    return CLAMP((a.bottom - a.top - 320) / rows - 10, 52, 82);
}
static RECT MovieCard(RECT a, int i)
{
    int cols = MovieCols(a);
    LONG w = (a.right - a.left - (cols - 1) * 12) / cols, h = CardH(a);
    return MakeRect(a.left + (i % cols) * (w + 12), a.top + (i / cols) * (h + 10), w, h);
}
static LONG PickTop(RECT a) { return MovieCard(a, MAX(MovieCount - 1, 0)).bottom + 22; }
static RECT TimeRect(RECT a, int k)
{
    int n = MovieSel >= 0 && MovieSel < MovieCount ? MAX(Movies[MovieSel].TimeCount, 1) : 1;
    LONG w = MIN(120, (a.right - a.left - (n - 1) * 8) / n);
    return MakeRect(a.left + k * (w + 8), PickTop(a) + 28, w, 56);
}
static RECT QtyRow(RECT a, int t) { return MakeRect(a.left, PickTop(a) + 96 + t * 62, MIN(a.right - a.left - 236, 400), 56); }
static RECT MinusRect(RECT a, int t) { RECT r = QtyRow(a, t); return MakeRect(r.right - 172, r.top + 4, 48, 48); }
static RECT PlusRect(RECT a, int t) { RECT r = QtyRow(a, t); return MakeRect(r.right - 52, r.top + 4, 48, 48); }
static RECT AddRect(RECT a) { RECT r0 = QtyRow(a, 0), r2 = QtyRow(a, 2); return MakeRect(r0.right + 12, r0.top, MIN(a.right - r0.right - 12, 300), r2.bottom - r0.top); }

static RECT SnackRect(RECT a, int i)
{
    int cols = MAX(1, (a.right - a.left + 12) / 220), rows = MAX(1, (SnackCount + cols - 1) / cols);
    LONG w = (a.right - a.left - (cols - 1) * 12) / cols, h = CLAMP((a.bottom - a.top) / rows - 12, 48, 92);
    return MakeRect(a.left + (i % cols) * (w + 12), a.top + (i / cols) * (h + 12), w, h);
}

static RECT LineRect(RECT o, int i) { return MakeRect(o.left + 12, o.top + 56 + i * 44, o.right - o.left - 24, 40); }
static RECT PayRect(RECT o, int i) { return MakeRect(o.left + 12 + (i % 2) * ((o.right - o.left - 30) / 2 + 6), o.bottom - 128 + (i / 2) * 62, (o.right - o.left - 30) / 2, 56); }
static int VisibleLines(RECT o) { return MAX(1, (int)((o.bottom - 250 - (o.top + 56)) / 44)); }

/* the overlays: a card in the middle */
static RECT OverlayCard(RECT c, LONG w, LONG h) { return MakeRect((c.left + c.right - w) / 2, (c.top + c.bottom - h) / 2, w, h); }
static RECT KeyRect(RECT card, int i)            /* 1..9, C, 0, OK */
{
    return MakeRect(card.left + 24 + (i % 3) * 92, card.top + 150 + (i / 3) * 70, 84, 62);
}
static RECT TenderRect(RECT card, int i) { return MakeRect(card.left + 316, card.top + 150 + i * 47, 140, 41); }
static RECT OvButton(RECT card, int i) { return MakeRect(card.left + 24 + i * ((card.right - card.left - 48) / 2 + 4), card.bottom - 76, (card.right - card.left - 56) / 2, 56); }

/* Manager */
static RECT SubRect(RECT a, int i) { return MakeRect(a.left + i * 132, a.top, 124, 44); }
static RECT GEditRect(RECT a, int i) { return MakeRect(a.left + 180, a.top + 72 + i * 48, i == GE_NAME ? 340 : 140, 32); }
static RECT SwatchRect(RECT a, int i) { return MakeRect(a.left + 180 + i * 40, a.top + 72 + GE_COUNT * 48 + 4, 34, 34); }
static RECT CheckRect(RECT a, int i) { return MakeRect(a.left + 180, a.top + 72 + GE_COUNT * 48 + 64 + i * 34, 380, 26); }
/* along the bottom: Save, Lock, then the page's Add and Delete */
static RECT BottomBtn(RECT a, int i) { LONG w = MIN(140, (a.right - a.left - 36) / 4); return MakeRect(a.left + i * (w + 12), a.bottom - 56, w, 52); }
static RECT SaveRect(RECT a) { return BottomBtn(a, 0); }
static RECT LockRect(RECT a) { return BottomBtn(a, 1); }
static LONG MStep(RECT a) { return CLAMP((a.bottom - a.top - 140) / MAX_MOVIES, 30, 44); }
static RECT MListRect(RECT a, int i) { return MakeRect(a.left, a.top + 60 + i * MStep(a), 210, MStep(a) - 4); }
static RECT MAddRect(RECT a) { return BottomBtn(a, 2); }
static RECT MDelRect(RECT a) { return BottomBtn(a, 3); }
static RECT MEditRect(RECT a, int i)
{
    LONG x = a.left + 330;
    return MakeRect(x, a.top + 60 + i * 46, i == ME_TITLE || i == ME_TIMES ? a.right - x : 110, 32);
}
static RECT MColorRect(RECT a, int i) { return MakeRect(a.left + 330 + (i % 5) * 38, a.top + 60 + ME_COUNT * 46 + 30 + (i / 5) * 38, 32, 32); }
static LONG SStep(RECT a) { return CLAMP((a.bottom - a.top - 140) / MAX(SnackCount, 1), 32, 42); }
static RECT SEditRect(RECT a, int i, int k)
{
    LONG w = a.right - a.left;
    return MakeRect(k ? a.right - 220 : a.left, a.top + 64 + i * SStep(a), k ? 104 : w - 232, SStep(a) - 6);
}
static RECT SDelRect(RECT a, int i) { return MakeRect(a.right - 104, a.top + 64 + i * SStep(a), 104, SStep(a) - 6); }
static RECT SAddRect(RECT a) { return BottomBtn(a, 2); }

/* ================================================================ painting */
static VOID PaintTop(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT t = TopBar(c);
    GdiFillRect(s, t, Accent());
    GdiFillRect(s, MakeRect(t.left, t.bottom - 3, t.right - t.left, 3), Darker(Accent(), 30));
    /* a ticket stub mark, then the theater's name */
    RECT stub = MakeRect(t.left + 16, t.top + 14, 40, 34);
    GdiRoundRect(s, stub, 4, RGB(255, 255, 255), RGB(235, 235, 235));
    GdiFillRect(s, MakeRect(stub.left + 27, stub.top + 3, 1, 28), Accent());
    for (int k = 0; k < 3; k++) GdiFillRect(s, MakeRect(stub.left + 7, stub.top + 9 + k * 6, 15, 2), Accent());
    FontDrawFit(s, Apxw.FontDisplay, t.left + 68, t.top + 44, Cfg.Name, RGB(255, 255, 255), TabRect(c, 0).left - t.left - 84);
    for (int i = 0; i < TAB_COUNT; i++) {
        RECT r = TabRect(c, i);
        BOOLEAN on = Tab == i, hot = w->Hot == P_TAB + i;
        if (on) GdiRoundRect(s, r, 6, RGB(255, 255, 255), RGB(255, 255, 255));
        else if (hot) GdiRoundRect(s, r, 6, Lighter(Accent(), 18), Lighter(Accent(), 18));
        LONG tw = FontMeasure(Apxw.FontUiBold, TabNames[i]);
        FontDraw(s, Apxw.FontUiBold, (r.left + r.right - tw) / 2, r.top + 26, TabNames[i], on ? Accent() : RGB(255, 255, 255));
    }
    /* the time */
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    CHAR b[32];
    ClockText(b, sizeof(b), (USHORT)(tf.Hour * 60 + tf.Minute));
    LONG bw = FontMeasure(Apxw.FontDisplay, b);
    FontDraw(s, Apxw.FontDisplay, c.right - 18 - bw, t.top + 44, b, RGB(255, 255, 255));
}

static VOID PaintTickets(PSHWINDOW w, PSURFACE s, RECT a)
{
    if (!MovieCount) { FontDraw(s, Apxw.FontUi, a.left, a.top + 20, "No movies yet: add them in Manager.", Dim()); return; }
    USHORT now = NowMinutes();
    for (int i = 0; i < MovieCount; i++) {
        RECT r = MovieCard(a, i);
        const MOVIE *m = &Movies[i];
        BOOLEAN sel = MovieSel == i, hot = w->Hot == P_MOVIE + i;
        GdiRoundRect(s, r, 6, sel ? Lighter(Panel(), 4) : Panel(), sel ? Lighter(Panel(), 4) : Panel());
        if (sel) { GdiRoundFrame(s, r, 6, Accent()); GdiRoundFrame(s, InflateRectR(r, -1), 5, Accent()); }
        else if (hot) GdiRoundFrame(s, r, 6, Dim());
        /* the poster: its colour and its initials */
        RECT p = MakeRect(r.left + 8, r.top + 8, 50, r.bottom - r.top - 16);
        ULONG pc = Palette[m->Color % PALETTE];
        GdiGradientRect(s, p, Lighter(pc, 20), Darker(pc, 25));
        CHAR ini[3] = { m->Title[0], 0, 0 };
        PCSTR sp = strchr(m->Title, ' ');
        if (sp && sp[1]) ini[1] = sp[1];
        LONG iw = FontMeasure(Apxw.FontUiBold, ini);
        FontDraw(s, Apxw.FontUiBold, (p.left + p.right - iw) / 2, (p.top + p.bottom) / 2 + 5, ini, RGB(255, 255, 255));
        LONG ch = r.bottom - r.top, ty = r.top + ch / 2 - 14;
        FontDrawFit(s, Apxw.FontUiBold, p.right + 12, ty, m->Title, Ink(), r.right - p.right - 20);
        CHAR b[64];
        _snprintf(b, sizeof(b), "%s  -  %u hr %u min  -  Screen %u", m->Rating, m->Minutes / 60, m->Minutes % 60, m->Screen);
        FontDrawFit(s, Apxw.FontSmall, p.right + 12, ty + 19, b, Dim(), r.right - p.right - 20);
        /* the next showing */
        int next = -1;
        for (int k = 0; k < m->TimeCount; k++) if (m->Times[k] + 15 >= now) { next = k; break; }
        if (next >= 0) { CHAR t[16]; ClockText(t, sizeof(t), m->Times[next]); _snprintf(b, sizeof(b), "Next: %s", t); }
        else strcpy(b, "No more showings today");
        FontDrawFit(s, Apxw.FontSmall, p.right + 12, ty + 38, b, next >= 0 ? Accent() : Dim(), r.right - p.right - 20);
    }
    if (MovieSel < 0 || MovieSel >= MovieCount) {
        FontDraw(s, Apxw.FontUi, a.left, PickTop(a) + 16, "Pick a movie to sell tickets for it.", Dim());
        return;
    }
    const MOVIE *m = &Movies[MovieSel];
    CHAR b[96];
    _snprintf(b, sizeof(b), "Showtimes for %s", m->Title);
    FontDrawFit(s, Apxw.FontUiBold, a.left, PickTop(a) + 16, b, Ink(), a.right - a.left);
    for (int k = 0; k < m->TimeCount; k++) {
        RECT r = TimeRect(a, k);
        if (r.right > a.right) break;
        BOOLEAN past = m->Times[k] + 15 < now;
        ULONG left = SeatsLeft(MovieSel, k);
        BOOLEAN on = TimeSel == k, hot = w->Hot == P_TIME + k;
        ULONG f = past || !left ? Panel2() : on ? Accent() : hot ? Lighter(Panel2(), 8) : Panel();
        GdiRoundRect(s, r, 6, f, f);
        if (!on) GdiRoundFrame(s, r, 6, Panel2());
        CHAR t[16], st[24];
        ClockText(t, sizeof(t), m->Times[k]);
        ULONG ink = on ? RGB(255, 255, 255) : past || !left ? Dim() : Ink();
        LONG tw = FontMeasure(Apxw.FontUiBold, t);
        FontDraw(s, Apxw.FontUiBold, (r.left + r.right - tw) / 2, r.top + 25, t, ink);
        if (past) strcpy(st, "Started");
        else if (!left) strcpy(st, "Sold out");
        else _snprintf(st, sizeof(st), "%u seats left", left);
        tw = FontMeasure(Apxw.FontSmall, st);
        FontDraw(s, Apxw.FontSmall, (r.left + r.right - tw) / 2, r.top + 45, st, on ? RGB(255, 255, 255) : Dim());
    }
    for (int t = 0; t < 3; t++) {
        RECT r = QtyRow(a, t);
        GdiRoundRect(s, r, 6, Panel(), Panel());
        FontDraw(s, Apxw.FontUiBold, r.left + 16, r.top + 25, TicketNames[t], Ink());
        Money(b, sizeof(b), Cfg.Price[t]);
        FontDraw(s, Apxw.FontUi, r.left + 16, r.top + 45, b, Dim());
        Button(s, MinusRect(a, t), "-", Panel2(), w->Hot == P_MINUS + t, w->Pressed == P_MINUS + t, Qty[t] > 0);
        Button(s, PlusRect(a, t), "+", Accent(), w->Hot == P_PLUS + t, w->Pressed == P_PLUS + t, TRUE);
        _snprintf(b, sizeof(b), "%u", Qty[t]);
        RECT mr = MinusRect(a, t), pr = PlusRect(a, t);
        LONG tw = FontMeasure(Apxw.FontDisplay, b);
        FontDraw(s, Apxw.FontDisplay, (mr.right + pr.left - tw) / 2, r.top + 41, b, Ink());
    }
    ULONG n = Qty[0] + Qty[1] + Qty[2];
    BOOLEAN can = n && TimeSel >= 0 && TimeSel < m->TimeCount && SeatsLeft(MovieSel, TimeSel) >= n;
    if (n && TimeSel >= 0) _snprintf(b, sizeof(b), "Add %u ticket%s", n, n == 1 ? "" : "s");
    else strcpy(b, TimeSel < 0 ? "Pick a showtime" : "How many?");
    Button(s, AddRect(a), b, Accent(), w->Hot == P_ADD, w->Pressed == P_ADD, can);
}

static VOID PaintSnacks(PSHWINDOW w, PSURFACE s, RECT a)
{
    if (!SnackCount) { FontDraw(s, Apxw.FontUi, a.left, a.top + 20, "No snacks yet: add them in Manager.", Dim()); return; }
    for (int i = 0; i < SnackCount; i++) {
        RECT r = SnackRect(a, i);
        BOOLEAN hot = w->Hot == P_SNACK + i, pressed = w->Pressed == P_SNACK + i;
        ULONG f = pressed ? Panel2() : Panel();
        GdiRoundRect(s, r, 6, f, f);
        GdiFillRect(s, MakeRect(r.left, r.top + 6, 5, r.bottom - r.top - 12), Accent());
        if (hot) GdiRoundFrame(s, r, 6, Accent());
        CHAR b[16];
        Money(b, sizeof(b), Snacks[i].Cents);
        if (r.bottom - r.top >= 80) {
            FontDrawFit(s, Apxw.FontUiBold, r.left + 18, r.top + 36, Snacks[i].Name, Ink(), r.right - r.left - 28);
            FontDraw(s, Apxw.FontDisplay, r.left + 18, r.top + 76, b, Accent());
        } else {                                                    /* many snacks: the name and price on one line */
            LONG pw = FontMeasure(Apxw.FontUiBold, b), cy = (r.top + r.bottom) / 2 + 5;
            FontDrawFit(s, Apxw.FontUiBold, r.left + 18, cy, Snacks[i].Name, Ink(), r.right - r.left - 44 - pw);
            FontDraw(s, Apxw.FontUiBold, r.right - 14 - pw, cy, b, Accent());
        }
    }
}

static VOID PaintReport(PSHWINDOW w, PSURFACE s, RECT a)
{
    CHAR b[96], m1[16], m2[16];
    FontDraw(s, Apxw.FontDisplay, a.left, a.top + 30, "Today's sales", Ink());
    RECT box = MakeRect(a.left, a.top + 50, MIN(a.right - a.left, 640), 120);
    GdiRoundRect(s, box, 6, Panel(), Panel());
    static const PCSTR labels[4] = { "Orders", "Tickets", "Snacks", "Total with tax" };
    ULONG vals[4] = { DayOrders, DayTickets, DaySnackCents, DayTicketCents + DaySnackCents + DayTaxCents };
    LONG cw = (box.right - box.left) / 4;
    for (int i = 0; i < 4; i++) {
        if (i >= 2) Money(b, sizeof(b), vals[i]); else _snprintf(b, sizeof(b), "%u", vals[i]);
        FontDraw(s, Apxw.FontDisplay, box.left + 18 + i * cw, box.top + 58, b, i == 3 ? Accent() : Ink());
        FontDraw(s, Apxw.FontSmall, box.left + 18 + i * cw, box.top + 86, labels[i], Dim());
    }
    Money(m1, sizeof(m1), DayTicketCents);
    Money(m2, sizeof(m2), DayTaxCents);
    _snprintf(b, sizeof(b), "Ticket sales %s, tax collected %s", m1, m2);
    FontDraw(s, Apxw.FontUi, box.left + 18, box.bottom - 10, b, Dim());
    /* each showing */
    LONG y = box.bottom + 40;
    FontDraw(s, Apxw.FontUiBold, a.left, y, "Showings", Ink());
    y += 12;
    for (int i = 0; i < MovieCount && y < a.bottom - 80; i++) {
        const MOVIE *m = &Movies[i];
        ULONG sold = 0;
        for (int k = 0; k < m->TimeCount; k++) sold += m->Sold[k];
        RECT r = MakeRect(a.left, y, MIN(a.right - a.left, 640), 30);
        GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Panel2());
        FontDrawFit(s, Apxw.FontUi, r.left, r.top + 20, m->Title, Ink(), 220);
        LONG x = r.left + 230;
        for (int k = 0; k < m->TimeCount && x < r.right - 60; k++) {
            CHAR t[16];
            ClockText(t, sizeof(t), m->Times[k]);
            _snprintf(b, sizeof(b), "%s: %u", t, m->Sold[k]);
            x += FontDraw(s, Apxw.FontSmall, x, r.top + 20, b, m->Sold[k] ? Ink() : Dim()) + 16;
        }
        y += 32;
    }
    y += 12;
    BOOLEAN any = FALSE;
    for (int i = 0; i < SnackCount; i++) if (Snacks[i].SoldToday) any = TRUE;
    if (any && y < a.bottom - 100) {
        FontDraw(s, Apxw.FontUiBold, a.left, y + 18, "Snacks", Ink());
        y += 30;
        LONG x = a.left;
        for (int i = 0; i < SnackCount; i++) {
            if (!Snacks[i].SoldToday) continue;
            _snprintf(b, sizeof(b), "%s x %u", Snacks[i].Name, Snacks[i].SoldToday);
            LONG bw = FontMeasure(Apxw.FontSmall, b) + 20;
            if (x + bw > a.right) { x = a.left; y += 22; }
            if (y > a.bottom - 80) break;
            FontDraw(s, Apxw.FontSmall, x, y + 16, b, Ink());
            x += bw;
        }
    }
    Button(s, MakeRect(a.left, a.bottom - 56, 220, 52), "Close day", Panel2(), w->Hot == P_CLOSEDAY, w->Pressed == P_CLOSEDAY, DayOrders > 0);
    FontDrawFit(s, Apxw.FontSmall, a.left + 236, a.bottom - 24, "Close day clears these numbers for tomorrow. Every sale is also in C:\\ApexOS\\POS\\SALES.LOG.",
                Dim(), a.right - a.left - 240);
}

static VOID EditBox(PSURFACE s, RECT r, PSH_EDIT e, BOOLEAN Focused)
{
    ShEditPaint(s, r, e, Focused, ((ShTicks() / ShCaretBlink) & 1) == 0);
}

static VOID PaintManager(PSHWINDOW w, PSURFACE s, RECT a)
{
    static const PCSTR subs[3] = { "General", "Movies", "Snacks" };
    for (int i = 0; i < 3; i++)
        Button(s, SubRect(a, i), subs[i], Sub == i ? Accent() : Panel(), w->Hot == P_SUB + i, w->Pressed == P_SUB + i, TRUE);
    if (Sub == SUB_GENERAL) {
        static const PCSTR labels[GE_COUNT] = { "Theater name", "Sales tax (%)", "Adult ticket ($)", "Child ticket ($)", "Senior ticket ($)", "Manager PIN" };
        for (int i = 0; i < GE_COUNT; i++) {
            RECT r = GEditRect(a, i);
            FontDraw(s, Apxw.FontUi, a.left, r.top + 22, labels[i], Ink());
            EditBox(s, r, &GEdit[i], Focus == P_GEDIT + i);
        }
        RECT sw0 = SwatchRect(a, 0);
        FontDraw(s, Apxw.FontUi, a.left, sw0.top + 25, "Colour", Ink());
        for (int i = 0; i < PALETTE; i++) {
            RECT r = SwatchRect(a, i);
            GdiRoundRect(s, r, 6, Palette[i], Palette[i]);
            if (Cfg.Accent == (ULONG)i) { GdiRoundFrame(s, InflateRectR(r, 3), 8, Ink()); GdiRoundFrame(s, InflateRectR(r, 2), 7, Ink()); }
            else if (w->Hot == P_SWATCH + i) GdiRoundFrame(s, InflateRectR(r, 2), 7, Dim());
        }
        static const PCSTR checks[3] = { "Dark background", "Start Theater POS when ApexOS 2003 starts", "Fill the whole screen" };
        BOOLEAN on[3] = { Cfg.Dark, ShStartupHas(TRUE, "theaterpos.exe"), Cfg.FullScreen };
        for (int i = 0; i < 3; i++) {
            RECT r = CheckRect(a, i);
            ShDrawCheckbox(s, r.left, r.top + 5, on[i], w->Hot == P_DARK + i);
            FontDraw(s, Apxw.FontUi, r.left + 24, r.top + 18, checks[i], Ink());
        }
    } else if (Sub == SUB_MOVIES) {
        for (int i = 0; i < MovieCount; i++) {
            RECT r = MListRect(a, i);
            BOOLEAN sel = MSel == i;
            GdiRoundRect(s, r, 6, sel ? Accent() : Panel(), sel ? Accent() : Panel());
            if (!sel && w->Hot == P_MLIST + i) GdiRoundFrame(s, r, 6, Dim());
            GdiFillRect(s, MakeRect(r.left + 8, r.top + 8, 8, r.bottom - r.top - 16), Palette[Movies[i].Color % PALETTE]);
            FontDrawFit(s, Apxw.FontUi, r.left + 24, (r.top + r.bottom) / 2 + 5, Movies[i].Title, sel ? RGB(255, 255, 255) : Ink(), r.right - r.left - 32);
        }
        Button(s, MAddRect(a), "Add movie", Accent(), w->Hot == P_MADD, w->Pressed == P_MADD, MovieCount < MAX_MOVIES);
        Button(s, MDelRect(a), "Delete", Panel2(), w->Hot == P_MDEL, w->Pressed == P_MDEL, MSel >= 0 && MSel < MovieCount);
        if (MSel >= 0 && MSel < MovieCount) {
            static const PCSTR labels[ME_COUNT] = { "Title", "Rating", "Minutes", "Screen", "Seats", "Showtimes" };
            for (int i = 0; i < ME_COUNT; i++) {
                RECT r = MEditRect(a, i);
                FontDraw(s, Apxw.FontUi, a.left + 226, r.top + 22, labels[i], Ink());
                EditBox(s, r, &MEdit[i], Focus == P_MEDIT + i);
            }
            RECT tr = MEditRect(a, ME_TIMES);
            FontDraw(s, Apxw.FontSmall, tr.left, tr.bottom + 14, "Like 1:00 PM, 4:15 PM, 7:30 PM (up to six)", Dim());
            RECT c0 = MColorRect(a, 0);
            FontDraw(s, Apxw.FontUi, a.left + 226, c0.top + 22, "Poster", Ink());
            for (int i = 0; i < PALETTE; i++) {
                RECT r = MColorRect(a, i);
                GdiRoundRect(s, r, 4, Palette[i], Palette[i]);
                if (MColor == (ULONG)i) GdiRoundFrame(s, InflateRectR(r, 3), 6, Ink());
            }
        }
    } else {
        FontDraw(s, Apxw.FontSmall, a.left, a.top + 58, "Name", Dim());
        FontDraw(s, Apxw.FontSmall, a.right - 220, a.top + 58, "Price ($)", Dim());
        for (int i = 0; i < SnackCount; i++) {
            RECT r0 = SEditRect(a, i, 0), r1 = SEditRect(a, i, 1);
            r0.top += 6; r0.bottom += 6; r1.top += 6; r1.bottom += 6;
            EditBox(s, r0, &SEdit[i][0], Focus == P_SEDIT + i * 2);
            EditBox(s, r1, &SEdit[i][1], Focus == P_SEDIT + i * 2 + 1);
            RECT d = SDelRect(a, i);
            d.top += 6; d.bottom += 6;
            Button(s, d, "Remove", Panel2(), w->Hot == P_SDEL + i, w->Pressed == P_SDEL + i, TRUE);
        }
        Button(s, SAddRect(a), "Add snack", Accent(), w->Hot == P_SADD, w->Pressed == P_SADD, SnackCount < MAX_SNACKS);
    }
    Button(s, SaveRect(a), "Save", Accent(), w->Hot == P_SAVE, w->Pressed == P_SAVE, TRUE);
    Button(s, LockRect(a), "Lock", Panel2(), w->Hot == P_LOCK, w->Pressed == P_LOCK, TRUE);
}

static VOID PaintOrder(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT o = OrderArea(c);
    GdiFillRect(s, o, Panel());
    GdiFillRect(s, MakeRect(o.left, o.top, 1, o.bottom - o.top), Panel2());
    CHAR b[96], m[16];
    _snprintf(b, sizeof(b), "Order #%u", OrderNo);
    FontDraw(s, Apxw.FontUiBold, o.left + 16, o.top + 34, b, Ink());
    int vis = VisibleLines(o), first = MAX(0, LineCount - vis);
    if (!LineCount) FontDraw(s, Apxw.FontUi, o.left + 16, o.top + 84, "Nothing yet: add tickets or snacks.", Dim());
    for (int i = first; i < LineCount; i++) {
        RECT r = LineRect(o, i - first);
        const LINE *l = &Lines[i];
        BOOLEAN sel = LineSel == i;
        if (sel) GdiRoundRect(s, r, 4, Panel2(), Panel2());
        else if (w->Hot == P_LINE + i) GdiRoundFrame(s, r, 4, Panel2());
        LineText(l, b, sizeof(b));
        CHAR q[8];
        _snprintf(q, sizeof(q), "%ux", l->Qty);
        FontDraw(s, Apxw.FontUiBold, r.left + 8, r.top + 25, q, Accent());
        Money(m, sizeof(m), l->Cents * l->Qty);
        LONG mw = FontMeasure(Apxw.FontUi, m);
        FontDraw(s, Apxw.FontUi, r.right - 8 - mw, r.top + 25, m, Ink());
        FontDrawFit(s, Apxw.FontUi, r.left + 44, r.top + 25, b, Ink(), r.right - r.left - 60 - mw);
    }
    ULONG sub = Subtotal(), tax = TaxOf(sub);
    LONG y = o.bottom - 230;
    GdiFillRect(s, MakeRect(o.left + 12, y - 12, o.right - o.left - 24, 1), Panel2());
    _snprintf(b, sizeof(b), "Tax (%u.%02u%%)", Cfg.TaxBp / 100, Cfg.TaxBp % 100);
    PCSTR labels[2] = { "Subtotal", b };
    ULONG vals[2] = { sub, tax };
    for (int i = 0; i < 2; i++) {
        FontDraw(s, Apxw.FontUi, o.left + 16, y + 8 + i * 24, labels[i], Dim());
        Money(m, sizeof(m), vals[i]);
        FontDraw(s, Apxw.FontUi, o.right - 16 - FontMeasure(Apxw.FontUi, m), y + 8 + i * 24, m, Dim());
    }
    FontDraw(s, Apxw.FontUiBold, o.left + 16, y + 74, "Total", Ink());
    Money(m, sizeof(m), sub + tax);
    FontDraw(s, Apxw.FontDisplay, o.right - 16 - FontMeasure(Apxw.FontDisplay, m), y + 78, m, Ink());
    if (Note[0] && ShTicks() - NoteAt < 6000) FontDrawFit(s, Apxw.FontSmall, o.left + 16, o.bottom - 140, Note, Accent(), o.right - o.left - 32);
    static const PCSTR pays[4] = { "Cash", "Card", "Remove item", "Clear order" };
    for (int i = 0; i < 4; i++) {
        BOOLEAN en = i < 2 ? LineCount > 0 : i == 2 ? LineSel >= 0 && LineSel < LineCount : LineCount > 0;
        Button(s, PayRect(o, i), pays[i], i < 2 ? (i ? Darker(Accent(), 25) : RGB(30, 140, 70)) : Panel2(),
               w->Hot == P_CASH + i, w->Pressed == P_CASH + i, en);
    }
}

/* the keypad, for the PIN and for cash */
static VOID PaintKeypad(PSHWINDOW w, PSURFACE s, RECT card)
{
    static const PCSTR keys[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "C", "0", "OK" };
    for (int i = 0; i < 12; i++)
        Button(s, KeyRect(card, i), keys[i], i == 11 ? Accent() : Panel2(), w->Hot == P_KEY + i, w->Pressed == P_KEY + i, TRUE);
}

/* quick amounts for cash: exact, and the next bills up */
static VOID QuickAmounts(ULONG *Out)
{
    ULONG total = Subtotal() + TaxOf(Subtotal());
    static const ULONG bills[] = { 500, 1000, 2000, 5000, 10000 };
    int n = 0;
    Out[n++] = total;
    for (int i = 0; i < (int)ARRAYSIZE(bills) && n < 6; i++) {
        ULONG v = (total + bills[i] - 1) / bills[i] * bills[i];
        if (v > Out[n - 1]) Out[n++] = v;
    }
    while (n < 6) { Out[n] = Out[n - 1] + 2000; n++; }
}

static ULONG EntryCents(VOID) { ULONG v = 0; for (PCSTR p = Entry; *p; p++) v = v * 10 + (ULONG)(*p - '0'); return v; }

static VOID PaintOverlay(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, ARGB(150, 0, 0, 0));
    CHAR b[96], m[16];
    ULONG total = Subtotal() + TaxOf(Subtotal());
    if (Overlay == OV_PIN) {
        RECT card = OverlayCard(c, 324, 470);
        GdiRoundRect(s, card, 8, Panel(), Panel());
        FontDraw(s, Apxw.FontUiBold, card.left + 24, card.top + 40, "Manager PIN", Ink());
        FontDraw(s, Apxw.FontSmall, card.left + 24, card.top + 62, "Type the PIN to change the settings.", Dim());
        RECT f = MakeRect(card.left + 24, card.top + 82, card.right - card.left - 48, 52);
        GdiRoundRect(s, f, 6, Panel2(), Panel2());
        ULONG n = (ULONG)strlen(Entry);
        for (ULONG i = 0; i < n; i++) GdiRoundRect(s, MakeRect(f.left + 18 + (LONG)i * 28, f.top + 18, 16, 16), 8, Ink(), Ink());
        PaintKeypad(w, s, card);
        return;
    }
    if (Overlay == OV_CASH) {
        RECT card = OverlayCard(c, 480, 520);
        GdiRoundRect(s, card, 8, Panel(), Panel());
        Money(m, sizeof(m), total);
        _snprintf(b, sizeof(b), "Cash - total %s", m);
        FontDraw(s, Apxw.FontUiBold, card.left + 24, card.top + 40, b, Ink());
        RECT f = MakeRect(card.left + 24, card.top + 62, card.right - card.left - 48, 66);
        GdiRoundRect(s, f, 6, Panel2(), Panel2());
        ULONG got = EntryCents();
        Money(m, sizeof(m), got);
        FontDraw(s, Apxw.FontSmall, f.left + 14, f.top + 20, "Tendered", Dim());
        FontDraw(s, Apxw.FontDisplay, f.left + 14, f.top + 54, m, Ink());
        if (got >= total) {
            Money(m, sizeof(m), got - total);
            _snprintf(b, sizeof(b), "Change %s", m);
            FontDraw(s, Apxw.FontUiBold, f.right - 14 - FontMeasure(Apxw.FontUiBold, b), f.top + 44, b, RGB(30, 150, 70));
        }
        PaintKeypad(w, s, card);
        ULONG quick[6];
        QuickAmounts(quick);
        for (int i = 0; i < 6; i++) {
            Money(m, sizeof(m), quick[i]);
            _snprintf(b, sizeof(b), i ? "%s" : "Exact %s", m);
            Button(s, TenderRect(card, i), b, Panel2(), w->Hot == P_TENDER + i, w->Pressed == P_TENDER + i, TRUE);
        }
        return;
    }
    if (Overlay == OV_CARD) {
        RECT card = OverlayCard(c, 420, 300);
        GdiRoundRect(s, card, 8, Panel(), Panel());
        Money(m, sizeof(m), total);
        ULONG ms = (ULONG)(ShTicks() - CardSince);
        BOOLEAN ok = ms > 2600;
        FontDraw(s, Apxw.FontUiBold, card.left + 24, card.top + 40, "Card payment", Ink());
        FontDraw(s, Apxw.FontDisplay, card.left + 24, card.top + 88, m, Ink());
        PCSTR st = ms < 1200 ? "Insert, tap or swipe the card..." : !ok ? "Talking to the bank..." : "Approved";
        FontDraw(s, Apxw.FontUi, card.left + 24, card.top + 128, st, ok ? RGB(30, 150, 70) : Dim());
        /* a little terminal with its light */
        RECT t = MakeRect(card.right - 120, card.top + 40, 80, 110);
        GdiRoundRect(s, t, 8, RGB(50, 52, 60), RGB(30, 32, 38));
        GdiFillRect(s, MakeRect(t.left + 10, t.top + 12, 60, 30), RGB(120, 180, 140));
        ULONG lc = ok ? RGB(60, 220, 100) : (ms / 250) & 1 ? RGB(240, 190, 40) : RGB(90, 80, 40);
        GdiRoundRect(s, MakeRect(t.left + 34, t.bottom - 24, 12, 12), 6, lc, lc);
        Button(s, OvButton(card, 0), "Cancel", Panel2(), w->Hot == P_BACK, w->Pressed == P_BACK, !ok);
        return;
    }
    if (Overlay == OV_RECEIPT) {
        LONG h = MIN(c.bottom - c.top - 40, 260 + RCount * 22);
        RECT card = OverlayCard(c, 380, h);
        GdiFillRect(s, card, RGB(255, 255, 252));
        for (LONG x = card.left; x < card.right; x += 12) {           /* a torn edge */
            GdiFillRect(s, MakeRect(x, card.bottom, 6, 4), RGB(255, 255, 252));
        }
        ULONG ink = RGB(30, 30, 34);
        LONG cx = (card.left + card.right) / 2, y = card.top + 34;
        FontDraw(s, Apxw.FontUiBold, cx - FontMeasure(Apxw.FontUiBold, Cfg.Name) / 2, y, Cfg.Name, ink);
        TIME_FIELDS tf;
        HalQueryRealTimeClock(&tf);
        _snprintf(b, sizeof(b), "Order #%u  -  %u/%u/%u", RNo, tf.Month, tf.Day, tf.Year);
        FontDraw(s, Apxw.FontMono, cx - FontMeasure(Apxw.FontMono, b) / 2, y + 22, b, ink);
        y += 52;
        for (int i = 0; i < RCount && y < card.bottom - 150; i++) {
            const LINE *l = &RLines[i];
            CHAR t[96];
            LineText(l, t, sizeof(t));
            _snprintf(b, sizeof(b), "%u %s", l->Qty, t);
            Money(m, sizeof(m), l->Cents * l->Qty);
            LONG mw = FontMeasure(Apxw.FontMono, m);
            FontDrawFit(s, Apxw.FontMono, card.left + 20, y, b, ink, card.right - card.left - 50 - mw);
            FontDraw(s, Apxw.FontMono, card.right - 20 - mw, y, m, ink);
            y += 22;
        }
        y += 8;
        PCSTR lab[4] = { "Subtotal", "Tax", "Total", RCard ? "Card" : "Cash" };
        ULONG val[4] = { RSub, RTax, RTotal, RTendered };
        for (int i = 0; i < 4; i++) {
            Money(m, sizeof(m), val[i]);
            FontDraw(s, Apxw.FontMono, card.left + 20, y, lab[i], ink);
            FontDraw(s, Apxw.FontMono, card.right - 20 - FontMeasure(Apxw.FontMono, m), y, m, ink);
            y += 20;
        }
        if (!RCard && RTendered > RTotal) {
            Money(m, sizeof(m), RTendered - RTotal);
            FontDraw(s, Apxw.FontMono, card.left + 20, y, "Change", ink);
            FontDraw(s, Apxw.FontMono, card.right - 20 - FontMeasure(Apxw.FontMono, m), y, m, ink);
        }
        PCSTR enjoy = "Enjoy the show!";
        FontDraw(s, Apxw.FontUiBold, cx - FontMeasure(Apxw.FontUiBold, enjoy) / 2, card.bottom - 86, enjoy, Accent());
        RECT nb = MakeRect(card.left + 20, card.bottom - 70, card.right - card.left - 40, 54);
        Button(s, nb, "New order", Accent(), w->Hot == P_NEWORDER, w->Pressed == P_NEWORDER, TRUE);
    }
}

static VOID PosPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, Back());
    PaintTop(w, s, c);
    RECT a = MainArea(c);
    RECT clip = s->Clip, ac;
    if (IntersectRect(&ac, &clip, &a)) {
        GdiSetClip(s, &ac);
        switch (Tab) {
        case TAB_TICKETS: PaintTickets(w, s, a); break;
        case TAB_SNACKS: PaintSnacks(w, s, a); break;
        case TAB_REPORT: PaintReport(w, s, a); break;
        default: PaintManager(w, s, a); break;
        }
        GdiSetClip(s, &clip);
    }
    PaintOrder(w, s, c);
    if (Overlay) PaintOverlay(w, s, c);
}

/* ================================================================ hit testing */
static int PosHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
#define HIT(rc, id) do { r = (rc); if (PtInRect(&r, x, y)) return (id); } while (0)
    if (Overlay == OV_PIN || Overlay == OV_CASH) {
        RECT card = Overlay == OV_PIN ? OverlayCard(c, 324, 470) : OverlayCard(c, 480, 520);
        for (int i = 0; i < 12; i++) HIT(KeyRect(card, i), P_KEY + i);
        if (Overlay == OV_CASH) for (int i = 0; i < 6; i++) HIT(TenderRect(card, i), P_TENDER + i);
        if (!PtInRect(&card, x, y)) return P_BACK;                    /* outside: cancel */
        return 0;
    }
    if (Overlay == OV_CARD) { HIT(OvButton(OverlayCard(c, 420, 300), 0), P_BACK); return 0; }
    if (Overlay == OV_RECEIPT) {
        LONG h = MIN(c.bottom - c.top - 40, 260 + RCount * 22);
        RECT card = OverlayCard(c, 380, h);
        HIT(MakeRect(card.left + 20, card.bottom - 70, card.right - card.left - 40, 54), P_NEWORDER);
        return 0;
    }
    for (int i = 0; i < TAB_COUNT; i++) HIT(TabRect(c, i), P_TAB + i);
    RECT o = OrderArea(c);
    int vis = VisibleLines(o), first = MAX(0, LineCount - vis);
    for (int i = first; i < LineCount; i++) HIT(LineRect(o, i - first), P_LINE + i);
    for (int i = 0; i < 4; i++) HIT(PayRect(o, i), P_CASH + i);
    RECT a = MainArea(c);
    if (!PtInRect(&a, x, y)) return 0;
    if (Tab == TAB_TICKETS) {
        for (int i = 0; i < MovieCount; i++) HIT(MovieCard(a, i), P_MOVIE + i);
        if (MovieSel >= 0 && MovieSel < MovieCount) {
            for (int k = 0; k < Movies[MovieSel].TimeCount; k++) HIT(TimeRect(a, k), P_TIME + k);
            for (int t = 0; t < 3; t++) { HIT(MinusRect(a, t), P_MINUS + t); HIT(PlusRect(a, t), P_PLUS + t); }
            HIT(AddRect(a), P_ADD);
        }
    } else if (Tab == TAB_SNACKS) {
        for (int i = 0; i < SnackCount; i++) HIT(SnackRect(a, i), P_SNACK + i);
    } else if (Tab == TAB_REPORT) {
        HIT(MakeRect(a.left, a.bottom - 56, 220, 52), P_CLOSEDAY);
    } else {
        for (int i = 0; i < 3; i++) HIT(SubRect(a, i), P_SUB + i);
        HIT(SaveRect(a), P_SAVE);
        HIT(LockRect(a), P_LOCK);
        if (Sub == SUB_GENERAL) {
            for (int i = 0; i < GE_COUNT; i++) HIT(GEditRect(a, i), P_GEDIT + i);
            for (int i = 0; i < PALETTE; i++) HIT(SwatchRect(a, i), P_SWATCH + i);
            for (int i = 0; i < 3; i++) HIT(CheckRect(a, i), P_DARK + i);
        } else if (Sub == SUB_MOVIES) {
            for (int i = 0; i < MovieCount; i++) HIT(MListRect(a, i), P_MLIST + i);
            HIT(MAddRect(a), P_MADD);
            HIT(MDelRect(a), P_MDEL);
            if (MSel >= 0 && MSel < MovieCount) {
                for (int i = 0; i < ME_COUNT; i++) HIT(MEditRect(a, i), P_MEDIT + i);
                for (int i = 0; i < PALETTE; i++) HIT(MColorRect(a, i), P_MCOLOR + i);
            }
        } else {
            for (int i = 0; i < SnackCount; i++) {
                for (int k = 0; k < 2; k++) { RECT er = SEditRect(a, i, k); er.top += 6; er.bottom += 6; HIT(er, P_SEDIT + i * 2 + k); }
                RECT d = SDelRect(a, i); d.top += 6; d.bottom += 6; HIT(d, P_SDEL + i);
            }
            HIT(SAddRect(a), P_SADD);
        }
    }
#undef HIT
    return 0;
}

/* ================================================================ Manager's edits */
static VOID MoneyEdit(PSH_EDIT e, ULONG Cents) { CHAR b[16]; _snprintf(b, sizeof(b), "%u.%02u", Cents / 100, Cents % 100); ShEditSet(e, b, FALSE); }

static VOID LoadEdits(VOID)
{
    ShEditSet(&GEdit[GE_NAME], Cfg.Name, FALSE);
    CHAR b[16];
    _snprintf(b, sizeof(b), "%u.%02u", Cfg.TaxBp / 100, Cfg.TaxBp % 100);
    ShEditSet(&GEdit[GE_TAX], b, FALSE);
    for (int i = 0; i < 3; i++) MoneyEdit(&GEdit[GE_ADULT + i], Cfg.Price[i]);
    ShEditSet(&GEdit[GE_PIN], Cfg.Pin, FALSE);
    GEdit[GE_PIN].Password = TRUE;
    for (int i = 0; i < SnackCount; i++) { ShEditSet(&SEdit[i][0], Snacks[i].Name, FALSE); MoneyEdit(&SEdit[i][1], Snacks[i].Cents); }
}

static VOID LoadMovieEdits(VOID)
{
    if (MSel < 0 || MSel >= MovieCount) return;
    const MOVIE *m = &Movies[MSel];
    CHAR b[96];
    ShEditSet(&MEdit[ME_TITLE], m->Title, FALSE);
    ShEditSet(&MEdit[ME_RATING], m->Rating, FALSE);
    _snprintf(b, sizeof(b), "%u", m->Minutes); ShEditSet(&MEdit[ME_MINUTES], b, FALSE);
    _snprintf(b, sizeof(b), "%u", m->Screen); ShEditSet(&MEdit[ME_SCREEN], b, FALSE);
    _snprintf(b, sizeof(b), "%u", m->Seats); ShEditSet(&MEdit[ME_SEATS], b, FALSE);
    TimesText(m, b, sizeof(b));
    ShEditSet(&MEdit[ME_TIMES], b, FALSE);
    MColor = m->Color;
}

/* the edits back into the settings; FALSE (and a note) when something doesn't read */
static BOOLEAN ApplyEdits(VOID)
{
    if (GEdit[GE_NAME].Text[0]) strncpy(Cfg.Name, GEdit[GE_NAME].Text, sizeof(Cfg.Name) - 1);
    ULONG v;
    if (!ParseMoney(GEdit[GE_TAX].Text, &v) || v > 5000) { SetNote("The tax should be a percentage, like 8.25."); return FALSE; }
    Cfg.TaxBp = v;
    for (int i = 0; i < 3; i++) {
        if (!ParseMoney(GEdit[GE_ADULT + i].Text, &v)) { SetNote("The %s price should be an amount, like 12.50.", TicketNames[i]); return FALSE; }
        Cfg.Price[i] = v;
    }
    if (GEdit[GE_PIN].Len < 4) { SetNote("The PIN needs at least four digits."); return FALSE; }
    for (PCSTR p = GEdit[GE_PIN].Text; *p; p++) if (*p < '0' || *p > '9') { SetNote("The PIN is digits only."); return FALSE; }
    strncpy(Cfg.Pin, GEdit[GE_PIN].Text, sizeof(Cfg.Pin) - 1);
    Cfg.Pin[MIN(GEdit[GE_PIN].Len, sizeof(Cfg.Pin) - 1)] = 0;
    if (MSel >= 0 && MSel < MovieCount) {
        MOVIE *m = &Movies[MSel];
        if (!MEdit[ME_TITLE].Text[0]) { SetNote("A movie needs a title."); return FALSE; }
        strncpy(m->Title, MEdit[ME_TITLE].Text, sizeof(m->Title) - 1);
        strncpy(m->Rating, MEdit[ME_RATING].Text, sizeof(m->Rating) - 1);
        m->Rating[sizeof(m->Rating) - 1] = 0;
        m->Minutes = (USHORT)MIN(ParseNum(MEdit[ME_MINUTES].Text), 600u);
        m->Screen = (USHORT)MIN(ParseNum(MEdit[ME_SCREEN].Text), 99u);
        m->Seats = (USHORT)MAX(MIN(ParseNum(MEdit[ME_SEATS].Text), 999u), 1u);
        USHORT t[MAX_TIMES];
        int n = ParseTimes(MEdit[ME_TIMES].Text, t);
        if (!n && MEdit[ME_TIMES].Text[0]) { SetNote("The showtimes should look like 1:00 PM, 4:15 PM."); return FALSE; }
        if (n != m->TimeCount || memcmp(t, m->Times, sizeof(USHORT) * (ULONG)n)) memset(m->Sold, 0, sizeof(m->Sold));   /* new times: new counts */
        memcpy(m->Times, t, sizeof(t));
        m->TimeCount = (UCHAR)n;
        m->Color = (UCHAR)MColor;
        LoadMovieEdits();
    }
    for (int i = 0; i < SnackCount; i++) {
        if (SEdit[i][0].Text[0]) strncpy(Snacks[i].Name, SEdit[i][0].Text, sizeof(Snacks[i].Name) - 1);
        Snacks[i].Name[sizeof(Snacks[i].Name) - 1] = 0;
        if (!ParseMoney(SEdit[i][1].Text, &v)) { SetNote("The price of %s should be an amount, like 6.50.", Snacks[i].Name); return FALSE; }
        Snacks[i].Cents = v;
    }
    return TRUE;
}

static PSH_EDIT FocusedEdit(VOID)
{
    if (Focus >= P_GEDIT && Focus < P_GEDIT + GE_COUNT) return &GEdit[Focus - P_GEDIT];
    if (Focus >= P_MEDIT && Focus < P_MEDIT + ME_COUNT) return &MEdit[Focus - P_MEDIT];
    if (Focus >= P_SEDIT && Focus < P_SEDIT + MAX_SNACKS * 2) return &SEdit[(Focus - P_SEDIT) / 2][(Focus - P_SEDIT) % 2];
    return NULL;
}

/* ================================================================ clicks */
static VOID KeypadPress(int i)
{
    ULONG n = (ULONG)strlen(Entry);
    if (i == 9) { Entry[0] = 0; return; }                     /* C */
    if (i == 11) {                                            /* OK */
        if (Overlay == OV_PIN) {
            if (!strcmp(Entry, Cfg.Pin)) { ManagerUnlocked = TRUE; Tab = TAB_MANAGER; Overlay = OV_NONE; LoadEdits(); LoadMovieEdits(); SetNote("Manager unlocked."); }
            else { SetNote("That PIN isn't right."); ShPlaySound(SND_EXCLAIM); }
            Entry[0] = 0;
        } else if (Overlay == OV_CASH) {
            ULONG total = Subtotal() + TaxOf(Subtotal()), got = EntryCents();
            if (got < total) { ShPlaySound(SND_EXCLAIM); return; }
            CompleteSale(FALSE, got);
            Entry[0] = 0;
        }
        return;
    }
    if (n + 1 >= sizeof(Entry) || (Overlay == OV_PIN && n >= 8)) return;
    Entry[n] = (CHAR)(i == 10 ? '0' : '1' + i);
    Entry[n + 1] = 0;
}

static VOID PosClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    RECT a = MainArea(c);
    if (id >= P_KEY && id < P_KEY + 12) KeypadPress(id - P_KEY);
    else if (id >= P_TENDER && id < P_TENDER + 6) {
        ULONG quick[6];
        QuickAmounts(quick);
        _snprintf(Entry, sizeof(Entry), "%u", quick[id - P_TENDER]);
    }
    else if (id == P_BACK) { Overlay = OV_NONE; Entry[0] = 0; }
    else if (id == P_NEWORDER) { Overlay = OV_NONE; MovieSel = TimeSel = -1; memset(Qty, 0, sizeof(Qty)); Tab = TAB_TICKETS; }
    else if (id >= P_TAB && id < P_TAB + TAB_COUNT) {
        int t = id - P_TAB;
        if (t == TAB_MANAGER && !ManagerUnlocked) { Overlay = OV_PIN; Entry[0] = 0; }
        else Tab = t;
        Focus = -1;
    }
    else if (id >= P_MOVIE && id < P_MOVIE + MovieCount) {
        if (MovieSel != id - P_MOVIE) { MovieSel = id - P_MOVIE; TimeSel = -1; memset(Qty, 0, sizeof(Qty)); }
        USHORT now = NowMinutes();                            /* the next showing that has seats, picked for you */
        for (int k = 0; k < Movies[MovieSel].TimeCount && TimeSel < 0; k++)
            if (Movies[MovieSel].Times[k] + 15 >= now && SeatsLeft(MovieSel, k)) TimeSel = k;
    }
    else if (id >= P_TIME && id < P_TIME + MAX_TIMES && MovieSel >= 0) {
        int k = id - P_TIME;
        if (Movies[MovieSel].Times[k] + 15 >= NowMinutes() && SeatsLeft(MovieSel, k)) TimeSel = k;
    }
    else if (id >= P_MINUS && id < P_MINUS + 3) { if (Qty[id - P_MINUS]) Qty[id - P_MINUS]--; }
    else if (id >= P_PLUS && id < P_PLUS + 3) { if (Qty[id - P_PLUS] < 20) Qty[id - P_PLUS]++; }
    else if (id == P_ADD && MovieSel >= 0 && TimeSel >= 0) {
        ULONG n = Qty[0] + Qty[1] + Qty[2];
        if (!n) {}
        else if (SeatsLeft(MovieSel, TimeSel) < n) SetNote("Not enough seats left for that showing.");
        else {
            for (int t = 0; t < 3; t++)
                if (Qty[t]) AddLine((LINE){ TRUE, MovieSel, TimeSel, t, -1, Qty[t], Cfg.Price[t] });
            SetNote("Added %u ticket%s for %s.", n, n == 1 ? "" : "s", Movies[MovieSel].Title);
            memset(Qty, 0, sizeof(Qty));
        }
    }
    else if (id >= P_SNACK && id < P_SNACK + SnackCount) AddLine((LINE){ FALSE, -1, -1, -1, id - P_SNACK, 1, Snacks[id - P_SNACK].Cents });
    else if (id >= P_LINE && id < P_LINE + LineCount) LineSel = id - P_LINE;
    else if (id == P_CASH && LineCount) { Overlay = OV_CASH; Entry[0] = 0; }
    else if (id == P_CARD && LineCount) { Overlay = OV_CARD; CardSince = ShTicks(); }
    else if (id == P_REMOVE && LineSel >= 0 && LineSel < LineCount) {
        if (Lines[LineSel].Qty > 1) Lines[LineSel].Qty--;
        else { for (int i = LineSel; i < LineCount - 1; i++) Lines[i] = Lines[i + 1]; LineCount--; LineSel = MIN(LineSel, LineCount - 1); }
    }
    else if (id == P_CLEAR) { LineCount = 0; LineSel = -1; SetNote("Order cleared."); }
    else if (id == P_CLOSEDAY && DayOrders) {
        DayOrders = DayTickets = DayTicketCents = DaySnackCents = DayTaxCents = 0;
        for (int i = 0; i < MovieCount; i++) memset(Movies[i].Sold, 0, sizeof(Movies[i].Sold));
        for (int i = 0; i < SnackCount; i++) Snacks[i].SoldToday = 0;
        SetNote("The day is closed. Good night!");
    }
    else if (id >= P_SUB && id < P_SUB + 3) { if (ApplyEdits()) { Sub = id - P_SUB; Focus = -1; LoadEdits(); } }
    else if ((id >= P_GEDIT && id < P_GEDIT + GE_COUNT) || (id >= P_MEDIT && id < P_MEDIT + ME_COUNT) ||
             (id >= P_SEDIT && id < P_SEDIT + MAX_SNACKS * 2)) {
        Focus = id;
        RECT r = id < P_SWATCH ? GEditRect(a, id - P_GEDIT) : id < P_SEDIT ? MEditRect(a, id - P_MEDIT) : SEditRect(a, (id - P_SEDIT) / 2, (id - P_SEDIT) % 2);
        ShEditClick(FocusedEdit(), r, x);
    }
    else if (id >= P_SWATCH && id < P_SWATCH + PALETTE) Cfg.Accent = (ULONG)(id - P_SWATCH);
    else if (id == P_DARK) Cfg.Dark = !Cfg.Dark;
    else if (id == P_STARTUP) {
        BOOLEAN on = !ShStartupHas(TRUE, "theaterpos.exe");
        NTSTATUS st = ShSetStartup(TRUE, "Theater POS", "theaterpos.exe", on);
        if (NT_SUCCESS(st)) SetNote(on ? "Theater POS will start with ApexOS 2003." : "Theater POS won't start with ApexOS 2003.");
        else SetNote("The Startup folder couldn't be changed (%08X).", st);
    }
    else if (id == P_FULL) Cfg.FullScreen = !Cfg.FullScreen;
    else if (id == P_SAVE) {
        if (ApplyEdits()) SetNote(Save() ? "Saved." : "Saved for now: ApexOS 2003 isn't installed, so it's kept until you restart.");
        LoadEdits();
    }
    else if (id == P_LOCK) { if (ApplyEdits()) Save(); ManagerUnlocked = FALSE; Tab = TAB_TICKETS; Focus = -1; SetNote("Manager locked."); }
    else if (id >= P_MLIST && id < P_MLIST + MovieCount) { if (ApplyEdits()) { MSel = id - P_MLIST; LoadMovieEdits(); Focus = -1; } }
    else if (id == P_MADD && MovieCount < MAX_MOVIES && ApplyEdits()) {
        MOVIE *m = &Movies[MovieCount];
        memset(m, 0, sizeof(*m));
        strcpy(m->Title, "New Movie");
        strcpy(m->Rating, "PG");
        m->Minutes = 110; m->Screen = (USHORT)(MovieCount + 1); m->Seats = 100; m->Color = (UCHAR)(MovieCount % PALETTE);
        m->TimeCount = (UCHAR)ParseTimes("1:00 PM, 4:00 PM, 7:00 PM", m->Times);
        MSel = MovieCount++;
        LoadMovieEdits();
        Focus = P_MEDIT + ME_TITLE;
        ShEditSet(&MEdit[ME_TITLE], m->Title, TRUE);
    }
    else if (id == P_MDEL && MSel >= 0 && MSel < MovieCount) {
        for (int i = MSel; i < MovieCount - 1; i++) Movies[i] = Movies[i + 1];
        MovieCount--;
        for (int i = 0; i < LineCount; i++) if (Lines[i].Ticket) { LineCount = 0; break; }   /* tickets in the order may point at it */
        MovieSel = TimeSel = -1;
        MSel = MIN(MSel, MovieCount - 1);
        LoadMovieEdits();
        Focus = -1;
    }
    else if (id >= P_MCOLOR && id < P_MCOLOR + PALETTE) MColor = (ULONG)(id - P_MCOLOR);
    else if (id >= P_SDEL && id < P_SDEL + SnackCount) {
        ApplyEdits();
        int i = id - P_SDEL;
        for (int k = i; k < SnackCount - 1; k++) Snacks[k] = Snacks[k + 1];
        SnackCount--;
        for (int k = 0; k < LineCount; k++) if (!Lines[k].Ticket) { LineCount = 0; break; }
        LoadEdits();
        Focus = -1;
    }
    else if (id == P_SADD && SnackCount < MAX_SNACKS) {
        ApplyEdits();
        strcpy(Snacks[SnackCount].Name, "New snack");
        Snacks[SnackCount].Cents = 500;
        Snacks[SnackCount].SoldToday = 0;
        SnackCount++;
        LoadEdits();
        Focus = P_SEDIT + (SnackCount - 1) * 2;
        ShEditSet(&SEdit[SnackCount - 1][0], Snacks[SnackCount - 1].Name, TRUE);
    }
    ShInvalidateWindow(w);
}

static VOID PosKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (Overlay == OV_PIN || Overlay == OV_CASH) {               /* the keypad from the keyboard too */
        if (k->Ch >= '0' && k->Ch <= '9') KeypadPress(k->Ch == '0' ? 10 : k->Ch - '1');
        else if (k->Ch == '\b') { ULONG n = (ULONG)strlen(Entry); if (n) Entry[n - 1] = 0; }
        else if (k->Ch == '\n' || (k->Code == 0x1C && !k->E0)) KeypadPress(11);
        else if (k->Code == 0x01) { Overlay = OV_NONE; Entry[0] = 0; }
        ShInvalidateWindow(w);
        return;
    }
    if (Overlay == OV_RECEIPT && (k->Code == 0x1C || k->Code == 0x01)) { Overlay = OV_NONE; MovieSel = TimeSel = -1; Tab = TAB_TICKETS; ShInvalidateWindow(w); return; }
    PSH_EDIT e = FocusedEdit();
    if (e && Tab == TAB_MANAGER) {
        if (k->Code == 0x0F && !k->E0) {                          /* Tab: the next box on this page */
            int lo = Sub == SUB_GENERAL ? P_GEDIT : Sub == SUB_MOVIES ? P_MEDIT : P_SEDIT;
            int n = Sub == SUB_GENERAL ? GE_COUNT : Sub == SUB_MOVIES ? ME_COUNT : SnackCount * 2;
            if (n) Focus = lo + (Focus - lo + (k->Shift ? n - 1 : 1)) % n;
            PSH_EDIT f = FocusedEdit();
            if (f) ShEditSet(f, f->Text, TRUE);
        } else if (k->Code == 0x1C && !k->E0) {
            if (ApplyEdits()) SetNote(Save() ? "Saved." : "Saved for now.");
        } else ShEditKey(e, k);
        ShInvalidateWindow(w);
        return;
    }
    if (k->Code == 0x01 && Tab != TAB_TICKETS) { Tab = TAB_TICKETS; ShInvalidateWindow(w); }
}

/* ================================================================ every pass */
static VOID PosTick(PSHWINDOW w)
{
    if (WantMax && Cfg.FullScreen && !w->Maximized && !w->Minimized) ShToggleMaximize(w);
    WantMax = FALSE;
    static ULONG lastMinute = 0xFFFF, lastBlink;
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    ULONG blink = (ULONG)(ShTicks() / ShCaretBlink);
    if ((ULONG)tf.Minute != lastMinute) { lastMinute = tf.Minute; ShInvalidateWindow(w); }       /* the clock, and showings starting */
    if (Overlay == OV_CARD) {
        if (ShTicks() - CardSince > 3400) CompleteSale(TRUE, 0);
        ShInvalidateWindow(w);
    } else if (Focus >= 0 && blink != lastBlink) ShInvalidateWindow(w);
    if (Note[0] && ShTicks() - NoteAt > 6000 && ShTicks() - NoteAt < 6200) ShInvalidateWindow(w);
    lastBlink = blink;
}

static VOID PosOpened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Load();
    Tab = TAB_TICKETS;
    Overlay = OV_NONE;
    ManagerUnlocked = FALSE;
    MovieSel = TimeSel = -1;
    memset(Qty, 0, sizeof(Qty));
    LineCount = 0;
    LineSel = -1;
    MSel = MovieCount ? 0 : -1;
    Focus = -1;
    WantMax = TRUE;
    DbgPrint("POS: %s, %d movies, %d snacks\n", Cfg.Name, MovieCount, SnackCount);
}

static BOOLEAN PosQueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (LineCount) { SetNote("Finish or clear the order before closing."); ShInvalidateWindow(&PosWindow); return FALSE; }
    return TRUE;
}

VOID PosInitialize(VOID)
{
    RECT wa = ShWorkArea();
    SHWINDOW *w = &PosWindow;
    w->Title = "Theater POS";
    w->Icon = ShIcons.Pos16;
    LONG ww = MIN(1180, wa.right - wa.left), wh = MIN(760, wa.bottom - wa.top);
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh);
    w->MinW = 980;
    w->MinH = 640;
    w->Paint = PosPaint;
    w->HitTest = PosHitTest;
    w->Click = PosClick;
    w->Key = PosKey;
    w->Tick = PosTick;
    w->Opened = PosOpened;
    w->QueryClose = PosQueryClose;
    w->NoDarkFilter = TRUE;
    Defaults();
}
