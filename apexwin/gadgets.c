/*
 * gadgets.c - desktop gadgets (Milestone 27), the Windows Vista / 7 idea, for the Aero family
 *
 *   Clock        a glass clock face with a sweeping second hand
 *   CPU Meter    two dials: how busy the processor is, how much memory is used
 *   Calendar     today on a torn-off page
 *   Slide Show   the pictures in \SystemRoot\MEDIA\PICTURES, a new one every eight seconds
 *
 * Right-click the desktop, Gadgets, to show or hide each. They sit down the right of the screen
 * and can be dragged anywhere; the little x on a gadget closes it. Where they are and which are
 * shown is kept in settings.ini. They show with the Aero themes only.
 */
#include "shell.h"

enum { GD_CLOCK, GD_CPU, GD_CALENDAR, GD_SLIDES, GD_COUNT };
PCSTR const ShGadgetNames[GD_COUNT] = { "Clock", "CPU Meter", "Calendar", "Slide Show" };
static const LONG GW[GD_COUNT] = { 130, 160, 130, 170 }, GH[GD_COUNT] = { 130, 104, 130, 128 };

ULONG ShGadgetsShown;                 /* a bit per gadget */
LONG ShGadgetX[GD_COUNT], ShGadgetY[GD_COUNT];   /* 0,0: not placed yet */
static ULONG CpuPct, MemPct;
static PSURFACE Slide;
static ULONG SlideIndex;
static ULONGLONG SlideAt;
static int HotGadget = -1;

static BOOLEAN Active(VOID) { return ShStyle == STYLE_AERO && ShGadgetsShown; }

RECT ShGadgetRect(int g)
{
    if (!ShGadgetX[g] && !ShGadgetY[g]) {                   /* down the right, in order */
        RECT wa = ShWorkArea();
        LONG y = wa.top + 16;
        for (int i = 0; i < g; i++) if (ShGadgetsShown & (1u << i)) y += GH[i] + 14;
        return MakeRect(wa.right - 16 - GW[g], y, GW[g], GH[g]);
    }
    return MakeRect(ShGadgetX[g], ShGadgetY[g], GW[g], GH[g]);
}
static RECT CloseRect(int g) { RECT r = ShGadgetRect(g); return MakeRect(r.right + 2, r.top, 14, 14); }

/* ------------------------------------------------------------ sampling */
static THREAD_SNAPSHOT Snap[96], Old[96];
static ULONG SnapN, OldN;

static VOID SampleCpu(VOID)
{
    memcpy(Old, Snap, sizeof(Snap));
    OldN = SnapN;
    SnapN = KeSnapshotThreads(Snap, ARRAYSIZE(Snap));
    ULONGLONG total = 0, idle = 0;
    for (ULONG i = 0; i < SnapN; i++) {
        ULONGLONG before = Snap[i].CycleTicks;
        for (ULONG j = 0; j < OldN; j++) if (Old[j].ThreadId == Snap[i].ThreadId) { before = Old[j].CycleTicks; break; }
        total += Snap[i].CycleTicks - before;
        if (Snap[i].Idle) idle += Snap[i].CycleTicks - before;
    }
    if (OldN && total) CpuPct = (ULONG)(100 - idle * 100 / total);
    ULONG pages = MAX(MmStatistics.TotalPages, 1u);
    MemPct = (pages - MIN(MmStatistics.FreePages, pages)) * 100 / pages;
}

typedef struct { WCHAR Name[64]; } PIC;
static PIC Pics[24];
static ULONG PicCount;
static BOOLEAN PicsListed;

static VOID ListPictures(VOID)
{
    PicsListed = TRUE;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, L"\\SystemRoot\\MEDIA\\PICTURES", FILE_DIRECTORY_FILE))) return;
    UCHAR buf[600];
    ULONG got;
    BOOLEAN first = TRUE;
    while (PicCount < ARRAYSIZE(Pics) && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, sizeof(buf), TRUE, first, &got))) {
        first = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        ULONG n = MIN(d->FileNameLength / 2, 63u);
        WCHAR name[64];
        memcpy(name, d->FileName, n * 2);
        name[n] = 0;
        if ((d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !ShIsPictureFileName(name)) continue;
        wcscpy(Pics[PicCount++].Name, name);
    }
    ZwClose(h);
}

static VOID NextSlide(VOID)
{
    if (!PicsListed) ListPictures();
    if (!PicCount) return;
    SlideIndex = (SlideIndex + 1) % PicCount;
    WCHAR path[160];
    ShJoinPath(path, ARRAYSIZE(path), L"\\SystemRoot\\MEDIA\\PICTURES", Pics[SlideIndex].Name);
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(path, &d, &n))) { DbgPrint("Gadgets: %S can't be read\n", path); return; }
    PSURFACE s = ImgDecodePictureCover(d, n, GW[GD_SLIDES] - 16, GH[GD_SLIDES] - 16);
    ExFreePool(d);
    if (s) { if (Slide) GdiFreeSurface(Slide); Slide = s; }
}

/* the desktop loop calls this about every 20 ms */
VOID ShGadgetsTick(VOID)
{
    if (!Active()) return;
    static ULONGLONG lastSec;
    ULONGLONG now = KeQueryTickCount();
    if (now - lastSec >= 1000) {
        lastSec = now;
        SampleCpu();
        if (ShGadgetsShown & (1u << GD_CLOCK)) ShInvalidate(ShGadgetRect(GD_CLOCK));
        if (ShGadgetsShown & (1u << GD_CPU)) ShInvalidate(ShGadgetRect(GD_CPU));
    }
    if ((ShGadgetsShown & (1u << GD_SLIDES)) && (!Slide || now - SlideAt >= 8000)) {
        SlideAt = now;
        NextSlide();
        ShInvalidate(ShGadgetRect(GD_SLIDES));
    }
}

/* ------------------------------------------------------------ painting */
static VOID Hand(PSURFACE s, LONG cx, LONG cy, LONG Angle, LONG Len, LONG Width, ULONG Color)
{
    LONG x = cx + Len * GdiSin(Angle) / 4096, y = cy - Len * GdiCos(Angle) / 4096;
    for (LONG d = -(Width / 2); d <= Width / 2; d++) {
        GdiLine(s, cx + d, cy, x + d, y, Color);
        GdiLine(s, cx, cy + d, x, y + d, Color);
    }
}

static VOID PaintClock(PSURFACE s, RECT r)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2, R = (r.right - r.left) / 2 - 4;
    GdiSoftGlow(s, cx + 3, cy + 5, R + 8, ARGB(90, 0, 0, 0));
    GdiRoundRect(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(250, 252, 255), RGB(214, 224, 238));
    GdiRoundFrame(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(120, 130, 150));
    GdiRoundFrame(s, MakeRect(cx - R + 3, cy - R + 3, 2 * R - 6, 2 * R - 6), R - 3, ARGB(160, 255, 255, 255));
    for (LONG i = 0; i < 12; i++) {
        LONG a = i * 1024 / 12, l = i % 3 ? 5 : 9;
        LONG x0 = cx + (R - 6) * GdiSin(a) / 4096, y0 = cy - (R - 6) * GdiCos(a) / 4096;
        LONG x1 = cx + (R - 6 - l) * GdiSin(a) / 4096, y1 = cy - (R - 6 - l) * GdiCos(a) / 4096;
        GdiLine(s, x0, y0, x1, y1, RGB(60, 70, 90));
        if (!(i % 3)) GdiLine(s, x0 + 1, y0, x1 + 1, y1, RGB(60, 70, 90));
    }
    FontDraw(s, Apxw.FontSmall, cx - FontMeasure(Apxw.FontSmall, "ApexOS 2003") / 2, cy + R / 2, "ApexOS 2003", RGB(130, 140, 160));
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return;
    Hand(s, cx, cy, ((t.Hour % 12) * 60 + t.Minute) * 1024 / 720, R * 5 / 10, 3, RGB(30, 36, 50));
    Hand(s, cx, cy, (t.Minute * 60 + t.Second) * 1024 / 3600, R * 3 / 4, 2, RGB(30, 36, 50));
    Hand(s, cx, cy, t.Second * 1024 / 60, R * 8 / 10, 0, RGB(200, 40, 30));
    GdiRoundRect(s, MakeRect(cx - 3, cy - 3, 7, 7), 3, RGB(200, 40, 30), RGB(150, 20, 10));
}

static VOID Dial(PSURFACE s, LONG cx, LONG cy, LONG R, ULONG Pct, PCSTR Label)
{
    GdiRoundRect(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(70, 76, 90), RGB(20, 22, 30));
    GdiRoundFrame(s, MakeRect(cx - R, cy - R, 2 * R, 2 * R), R, RGB(150, 160, 180));
    for (LONG v = 0; v <= 100; v += 10) {                   /* the scale: 225 degrees, from bottom left */
        LONG a = -320 + (LONG)v * 640 / 100;
        LONG x0 = cx + (R - 4) * GdiSin(a) / 4096, y0 = cy - (R - 4) * GdiCos(a) / 4096;
        LONG x1 = cx + (R - 8) * GdiSin(a) / 4096, y1 = cy - (R - 8) * GdiCos(a) / 4096;
        GdiLine(s, x0, y0, x1, y1, v >= 80 ? RGB(240, 90, 80) : RGB(220, 230, 240));
    }
    Hand(s, cx, cy, -320 + (LONG)MIN(Pct, 100u) * 640 / 100, R - 8, 0, RGB(255, 170, 60));
    GdiRoundRect(s, MakeRect(cx - 2, cy - 2, 5, 5), 2, RGB(200, 200, 210), RGB(150, 150, 160));
    CHAR b[8];
    _snprintf(b, sizeof(b), "%u%%", Pct);
    FontDraw(s, Apxw.FontSmall, cx - FontMeasure(Apxw.FontSmall, b) / 2, cy + R / 2 + 4, b, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontSmall, cx - FontMeasure(Apxw.FontSmall, Label) / 2, cy + R + 14, Label, RGB(220, 230, 245));
}

static VOID PaintCpu(PSURFACE s, RECT r)
{
    GdiRoundRect(s, r, 10, RGB(60, 66, 80), RGB(18, 20, 28));
    GdiRoundFrame(s, r, 10, RGB(140, 150, 170));
    Dial(s, r.left + 46, r.top + 44, 34, CpuPct, "CPU");
    Dial(s, r.right - 40, r.top + 50, 26, MemPct, "Memory");
}

static VOID PaintCalendar(PSURFACE s, RECT r)
{
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return;
    static PCSTR const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    static PCSTR const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const int k[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = t.Year - (t.Month < 3);
    int wd = (y + y / 4 - y / 100 + y / 400 + k[(t.Month - 1) % 12] + t.Day) % 7;
    GdiSoftGlow(s, (r.left + r.right) / 2 + 3, (r.top + r.bottom) / 2 + 5, 70, ARGB(70, 0, 0, 0));
    GdiRoundRect(s, r, 6, RGB(255, 255, 255), RGB(236, 238, 242));
    GdiRoundRect(s, MakeRect(r.left, r.top, r.right - r.left, 26), 6, RGB(240, 90, 60), RGB(200, 50, 30));
    FontDraw(s, Apxw.FontUiBold, r.left + (r.right - r.left - FontMeasure(Apxw.FontUiBold, days[wd])) / 2, r.top + 18, days[wd], RGB(255, 255, 255));
    CHAR b[8];
    _snprintf(b, sizeof(b), "%u", t.Day);
    FontDraw(s, Apxw.FontDisplay, r.left + (r.right - r.left - FontMeasure(Apxw.FontDisplay, b)) / 2, r.top + 80, b, RGB(30, 36, 50));
    CHAR my[32];
    _snprintf(my, sizeof(my), "%s %u", months[(t.Month - 1) % 12], t.Year);
    FontDraw(s, Apxw.FontSmall, r.left + (r.right - r.left - FontMeasure(Apxw.FontSmall, my)) / 2, r.bottom - 14, my, RGB(100, 108, 120));
}

static VOID PaintSlides(PSURFACE s, RECT r)
{
    GdiRoundRect(s, r, 6, RGB(40, 44, 54), RGB(12, 14, 20));
    GdiRoundFrame(s, r, 6, RGB(120, 130, 150));
    RECT p = InflateRectR(r, -8);
    if (Slide) GdiStretchSurface(s, p, Slide, MakeRect(0, 0, Slide->Width, Slide->Height), 3);
    else FontDraw(s, Apxw.FontSmall, p.left + 8, p.top + 20, "No pictures", RGB(200, 200, 210));
}

VOID ShGadgetsPaint(PSURFACE s)
{
    if (!Active()) return;
    for (int g = 0; g < GD_COUNT; g++) {
        if (!(ShGadgetsShown & (1u << g))) continue;
        RECT r = ShGadgetRect(g), x;
        if (!IntersectRect(&x, &(RECT){ r.left - 12, r.top - 12, r.right + 20, r.bottom + 14 }, &s->Clip)) continue;
        switch (g) {
        case GD_CLOCK: PaintClock(s, r); break;
        case GD_CPU: PaintCpu(s, r); break;
        case GD_CALENDAR: PaintCalendar(s, r); break;
        default: PaintSlides(s, r); break;
        }
        if (g == HotGadget) {                       /* the close button beside it, on hover */
            RECT c = CloseRect(g);
            GdiRoundRect(s, c, 3, RGB(90, 96, 110), RGB(50, 54, 66));
            GdiLine(s, c.left + 4, c.top + 4, c.right - 5, c.bottom - 5, RGB(255, 255, 255));
            GdiLine(s, c.left + 4, c.bottom - 5, c.right - 5, c.top + 4, RGB(255, 255, 255));
        }
    }
}

/* ------------------------------------------------------------ input */
int ShGadgetHitTest(LONG x, LONG y)                /* gadget * 2, +1 for its close button; -1 none */
{
    if (!Active()) return -1;
    for (int g = GD_COUNT - 1; g >= 0; g--) {
        if (!(ShGadgetsShown & (1u << g))) continue;
        RECT r = ShGadgetRect(g), c = CloseRect(g);
        if (g == HotGadget && PtInRect(&c, x, y)) return g * 2 + 1;
        if (PtInRect(&r, x, y)) return g * 2;
    }
    return -1;
}

VOID ShGadgetHover(int Hit)
{
    int g = Hit < 0 ? -1 : Hit / 2;
    if (g == HotGadget) return;
    if (HotGadget >= 0) ShInvalidate(InflateRectR(ShGadgetRect(HotGadget), 20));
    HotGadget = g;
    if (g >= 0) ShInvalidate(InflateRectR(ShGadgetRect(g), 20));
}

VOID ShGadgetToggle(int g)
{
    if (g < 0 || g >= GD_COUNT) return;
    for (int i = 0; i < GD_COUNT; i++) if (ShGadgetsShown & (1u << i)) ShInvalidate(InflateRectR(ShGadgetRect(i), 20));
    ShGadgetsShown ^= 1u << g;
    for (int i = 0; i < GD_COUNT; i++) if (ShGadgetsShown & (1u << i)) ShInvalidate(InflateRectR(ShGadgetRect(i), 20));
    if (g == GD_SLIDES) SlideAt = 0;
    ShSaveSettings();
}

VOID ShGadgetClick(int Hit)
{
    if (Hit >= 0 && (Hit & 1)) { HotGadget = -1; ShGadgetToggle(Hit / 2); }
}

/* dragging one: the offset is from its corner */
VOID ShGadgetMove(int Hit, LONG X, LONG Y)
{
    int g = Hit / 2;
    if (g < 0 || g >= GD_COUNT) return;
    ShInvalidate(InflateRectR(ShGadgetRect(g), 20));
    RECT wa = ShWorkArea();
    ShGadgetX[g] = CLAMP(X, wa.left, wa.right - GW[g]);
    ShGadgetY[g] = CLAMP(Y, wa.top, wa.bottom - GH[g]);
    if (!ShGadgetX[g] && !ShGadgetY[g]) ShGadgetX[g] = 1;
    ShInvalidate(InflateRectR(ShGadgetRect(g), 20));
}
