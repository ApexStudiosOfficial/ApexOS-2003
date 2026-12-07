/*
 * taskmgr.c - Task Manager: the programs that are open, the kernel's threads
 * (ApexOS's "processes" for now), live CPU and memory graphs, and who is
 * logged on. Opened with Ctrl+Shift+Esc, from the taskbar's right-click menu,
 * or from the start menu.
 */
#include "shell.h"

#define HISTORY     60
#define MAX_THREADS 64
#define ROW_H       20

SHWINDOW TaskManagerWindow;

enum { TM_TAB = EL_FIRST, TM_ENDTASK = 20, TM_SWITCH, TM_NEWTASK, TM_ENDPROC, TM_ROW = 100 };
enum { TAB_APPS, TAB_PROCS, TAB_PERF, TAB_USERS, TAB_COUNT };
static const PCSTR TabNames[TAB_COUNT] = { "Applications", "Processes", "Performance", "Users" };

static ULONG Tab = TAB_APPS;
static LONG SelApp = -1, SelProc = -1;
static THREAD_SNAPSHOT Threads[MAX_THREADS], Prev[MAX_THREADS];
static ULONG ThreadCount, PrevCount;
static ULONG ThreadCpu[MAX_THREADS];        /* percent over the last second */
static UCHAR CpuHist[HISTORY], MemHist[HISTORY];
static ULONG Samples, CpuNow, MemNow;
static ULONGLONG LastSample;

/* ------------------------------------------------------------ sampling */
static VOID Sample(VOID)
{
    memcpy(Prev, Threads, sizeof(Threads));
    PrevCount = ThreadCount;
    ThreadCount = KeSnapshotThreads(Threads, MAX_THREADS);
    ULONGLONG total = 0, idle = 0;
    for (ULONG i = 0; i < ThreadCount; i++) {
        ULONGLONG before = Threads[i].CycleTicks;
        for (ULONG j = 0; j < PrevCount; j++) if (Prev[j].ThreadId == Threads[i].ThreadId) { before = Prev[j].CycleTicks; break; }
        ULONGLONG d = Threads[i].CycleTicks - before;
        ThreadCpu[i] = (ULONG)d;                    /* turned into percent below */
        total += d;
        if (Threads[i].Idle) idle += d;
    }
    for (ULONG i = 0; i < ThreadCount; i++) ThreadCpu[i] = total ? (ULONG)((ULONGLONG)ThreadCpu[i] * 100 / total) : 0;
    CpuNow = PrevCount && total ? (ULONG)(100 - idle * 100 / total) : 0;
    ULONG totalPages = MAX(MmStatistics.TotalPages, 1u);
    MemNow = (totalPages - MIN(MmStatistics.FreePages, totalPages)) * 100 / totalPages;
    memmove(CpuHist, CpuHist + 1, HISTORY - 1);
    memmove(MemHist, MemHist + 1, HISTORY - 1);
    CpuHist[HISTORY - 1] = (UCHAR)CpuNow;
    MemHist[HISTORY - 1] = (UCHAR)MemNow;
    Samples++;
}

/* ------------------------------------------------------------ layout */
static RECT TabRect(RECT c, int i) { return MakeRect(c.left + 8 + i * 98, c.top + 6, 96, 24); }
static RECT PanelRect(RECT c) { return (RECT){ c.left + 8, c.top + 30, c.right - 8, c.bottom - 30 }; }
static RECT ListRect(RECT c) { RECT p = PanelRect(c); return (RECT){ p.left + 10, p.top + 10, p.right - 10, p.bottom - 46 }; }
static RECT BtnRect(RECT c, int i) { RECT p = PanelRect(c); return MakeRect(p.right - 10 - (3 - i) * 100 + 4, p.bottom - 36, 92, 26); }

static VOID StatusLine(PSURFACE s, RECT c)
{
    RECT st = { c.left, c.bottom - 24, c.right, c.bottom };
    GdiFillRect(s, st, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(st.left, st.top, st.right - st.left, 1), RGB(214, 214, 214));
    CHAR b[64];
    _snprintf(b, sizeof(b), "Processes: %u", ThreadCount);
    FontDraw(s, Apxw.FontSmall, st.left + 8, st.top + 16, b, RGB(30, 30, 30));
    _snprintf(b, sizeof(b), "CPU Usage: %u%%", CpuNow);
    FontDraw(s, Apxw.FontSmall, st.left + 140, st.top + 16, b, RGB(30, 30, 30));
    _snprintf(b, sizeof(b), "Physical Memory: %u%%", MemNow);
    FontDraw(s, Apxw.FontSmall, st.left + 270, st.top + 16, b, RGB(30, 30, 30));
}

static VOID ListFrame(PSURFACE s, RECT l, PCSTR const *Cols, const LONG *X, int N)
{
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 0, RGB(130, 135, 144));
    GdiGradientRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 22), RGB(255, 255, 255), RGB(236, 240, 245));
    GdiFillRect(s, MakeRect(l.left + 1, l.top + 23, l.right - l.left - 2, 1), RGB(214, 220, 228));
    for (int i = 0; i < N; i++) {
        FontDraw(s, Apxw.FontUi, l.left + X[i], l.top + 16, Cols[i], RGB(40, 52, 68));
        if (i) GdiFillRect(s, MakeRect(l.left + X[i] - 6, l.top + 4, 1, 16), RGB(214, 220, 228));
    }
}

static int OpenApps(PSHWINDOW *Out, int Max);

/* the open programs: everything with a taskbar button */
extern int ShOpenWindows(PSHWINDOW *Out, int Max);
static int OpenApps(PSHWINDOW *Out, int Max) { return ShOpenWindows(Out, Max); }

static VOID PaintApps(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT l = ListRect(c);
    static const PCSTR cols[] = { "Task", "Status" };
    LONG xs[] = { 28, l.right - l.left - 110 };
    ListFrame(s, l, cols, xs, 2);
    PSHWINDOW apps[32];
    int n = OpenApps(apps, 32);
    if (SelApp >= n) SelApp = n - 1;
    for (int i = 0; i < n; i++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + i * ROW_H, l.right - l.left - 2, ROW_H);
        if (i == SelApp) GdiFillRect(s, r, ShColors.Accent);
        ULONG ink = i == SelApp ? RGB(255, 255, 255) : RGB(20, 20, 20);
        GdiDrawImageScaled(s, apps[i]->Icon ? apps[i]->Icon : Apxw.Orb, MakeRect(r.left + 6, r.top + 2, 16, 16), 255);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[0], r.top + 15, ShTitle(apps[i]), ink, xs[1] - xs[0] - 10);
        FontDraw(s, Apxw.FontUi, l.left + xs[1], r.top + 15, "Running", ink);
    }
    if (!n) FontDraw(s, Apxw.FontUi, l.left + 28, l.top + 44, "No programs are open.", RGB(120, 120, 120));
    static const PCSTR b[] = { "End Task", "Switch To", "New Task..." };
    for (int i = 0; i < 3; i++) {
        if (i < 2 && SelApp < 0) ShDrawFlatButton(s, BtnRect(c, i), b[i], FALSE, FALSE, FALSE);
        else ShDrawButton(s, BtnRect(c, i), b[i], w->Hot == TM_ENDTASK + i, w->Pressed == TM_ENDTASK + i);
    }
}

static PCSTR StateName(UCHAR St)
{
    switch (St) { case Running: return "Running"; case Ready: return "Ready"; case Waiting: return "Waiting"; default: return "Starting"; }
}

static VOID PaintProcs(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT l = ListRect(c);
    static const PCSTR cols[] = { "Image Name", "User Name", "CPU", "State", "Stack" };
    LONG W = l.right - l.left;
    LONG xs[] = { 8, W * 38 / 100, W * 58 / 100, W * 68 / 100, W * 84 / 100 };
    ListFrame(s, l, cols, xs, 5);
    LONG rows = (l.bottom - l.top - 26) / ROW_H;
    if (SelProc >= (LONG)ThreadCount) SelProc = (LONG)ThreadCount - 1;
    RECT clip = s->Clip, lc;
    IntersectRect(&lc, &clip, &(RECT){ l.left + 1, l.top + 24, l.right - 1, l.bottom - 1 });
    GdiSetClip(s, &lc);
    for (LONG i = 0; i < (LONG)ThreadCount && i < rows + 1; i++) {
        THREAD_SNAPSHOT *t = &Threads[i];
        RECT r = MakeRect(l.left + 1, l.top + 25 + i * ROW_H, W - 2, ROW_H);
        if (i == SelProc) GdiFillRect(s, r, ShColors.Accent);
        ULONG ink = i == SelProc ? RGB(255, 255, 255) : RGB(20, 20, 20);
        CHAR b[48];
        if (t->Idle) strcpy(b, "System Idle Process");
        else _snprintf(b, sizeof(b), "%s", t->Name[0] ? t->Name : "Thread");
        FontDrawFit(s, Apxw.FontUi, l.left + xs[0], r.top + 15, b, ink, xs[1] - xs[0] - 8);
        PCSTR user = !strcmp(t->Name, "Desktop") && ShUserName[0] ? ShUserName : "SYSTEM";
        FontDrawFit(s, Apxw.FontUi, l.left + xs[1], r.top + 15, user, ink, xs[2] - xs[1] - 8);
        _snprintf(b, sizeof(b), "%02u", MIN(ThreadCpu[i], 99u));
        FontDraw(s, Apxw.FontUi, l.left + xs[2], r.top + 15, b, ink);
        FontDraw(s, Apxw.FontUi, l.left + xs[3], r.top + 15, StateName(t->State), ink);
        _snprintf(b, sizeof(b), "%u K", t->StackSize / 1024);
        FontDraw(s, Apxw.FontUi, l.left + xs[4], r.top + 15, b, ink);
    }
    GdiSetClip(s, &clip);
    if (SelProc < 0) ShDrawFlatButton(s, BtnRect(c, 2), "End Process", FALSE, FALSE, FALSE);
    else ShDrawButton(s, BtnRect(c, 2), "End Process", w->Hot == TM_ENDPROC, w->Pressed == TM_ENDPROC);
}

/* a graph in the Windows style: green on black with a scrolling grid */
static VOID Graph(PSURFACE s, RECT g, const UCHAR *Hist, ULONG Color)
{
    GdiFillRect(s, g, RGB(0, 0, 0));
    LONG W = g.right - g.left, H = g.bottom - g.top;
    LONG cell = 12, shift = (LONG)(Samples % 3) * cell / 3;
    for (LONG x = g.right - shift; x > g.left; x -= cell) GdiFillRect(s, MakeRect(x, g.top, 1, H), RGB(0, 70, 32));
    for (LONG y = g.bottom - cell; y > g.top; y -= cell) GdiFillRect(s, MakeRect(g.left, y, W, 1), RGB(0, 70, 32));
    LONG px = -1, py = 0;
    for (int i = 0; i < HISTORY; i++) {
        LONG x = g.left + (LONG)i * (W - 1) / (HISTORY - 1);
        LONG y = g.bottom - 1 - (LONG)Hist[i] * (H - 2) / 100;
        if (px >= 0 && i >= HISTORY - (int)Samples) GdiLine(s, px, py, x, y, Color);
        px = x;
        py = y;
    }
    GdiRoundFrame(s, g, 0, RGB(120, 120, 120));
}

static VOID Gauge(PSURFACE s, RECT g, ULONG Pct, PCSTR Label)
{
    GdiFillRect(s, g, RGB(0, 0, 0));
    LONG bars = (g.bottom - g.top - 26) / 3;
    LONG lit = bars * (LONG)Pct / 100;
    for (LONG i = 0; i < bars; i++) {
        LONG y = g.bottom - 22 - i * 3;
        ULONG col = i < lit ? RGB(60, 255, 60) : RGB(0, 70, 32);
        GdiFillRect(s, MakeRect(g.left + 12, y, (g.right - g.left) / 2 - 14, 2), col);
        GdiFillRect(s, MakeRect((g.left + g.right) / 2 + 2, y, (g.right - g.left) / 2 - 14, 2), col);
    }
    FontDraw(s, Apxw.FontSmall, g.left + (g.right - g.left - FontMeasure(Apxw.FontSmall, Label)) / 2, g.bottom - 6, Label, RGB(60, 255, 60));
    GdiRoundFrame(s, g, 0, RGB(120, 120, 120));
}

static VOID Group(PSURFACE s, RECT r, PCSTR Title)
{
    GdiRoundFrame(s, MakeRect(r.left, r.top + 6, r.right - r.left, r.bottom - r.top - 6), 2, RGB(200, 204, 210));
    LONG tw = FontMeasure(Apxw.FontUi, Title);
    GdiFillRect(s, MakeRect(r.left + 6, r.top, tw + 8, 12), RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, r.left + 10, r.top + 10, Title, RGB(30, 60, 120));
}

static VOID PaintPerf(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT p = PanelRect(c);
    LONG gw = 92, x = p.left + 10, x2 = x + gw + 10, right = p.right - 10;
    CHAR b[64];
    Group(s, MakeRect(x, p.top + 8, gw, 120), "CPU Usage");
    _snprintf(b, sizeof(b), "%u %%", CpuNow);
    Gauge(s, MakeRect(x + 8, p.top + 24, gw - 16, 96), CpuNow, b);
    Group(s, MakeRect(x2, p.top + 8, right - x2, 120), "CPU Usage History");
    Graph(s, MakeRect(x2 + 8, p.top + 24, right - x2 - 16, 96), CpuHist, RGB(60, 255, 60));
    Group(s, MakeRect(x, p.top + 136, gw, 120), "Memory");
    ULONG usedMb = (MmStatistics.TotalPages - MIN(MmStatistics.FreePages, MmStatistics.TotalPages)) / 256;
    _snprintf(b, sizeof(b), "%u MB", usedMb);
    Gauge(s, MakeRect(x + 8, p.top + 152, gw - 16, 96), MemNow, b);
    Group(s, MakeRect(x2, p.top + 136, right - x2, 120), "Physical Memory Usage History");
    Graph(s, MakeRect(x2 + 8, p.top + 152, right - x2 - 16, 96), MemHist, RGB(255, 230, 60));

    /* the numbers */
    LONG y = p.top + 286, half = (p.left + p.right) / 2;
    Group(s, MakeRect(x, y - 16, half - x - 6, 100), "Physical Memory (MB)");
    Group(s, MakeRect(half + 2, y - 16, right - half - 2, 100), "System");
    struct { PCSTR L; ULONG V; } mem[] = { { "Total", MmStatistics.TotalPages / 256 }, { "In use", usedMb },
                                          { "Available", MmStatistics.FreePages / 256 }, { "Installed", MmStatistics.InstalledMegabytes } };
    for (int i = 0; i < 4; i++) {
        FontDraw(s, Apxw.FontUi, x + 10, y + 10 + i * 18, mem[i].L, RGB(30, 30, 30));
        _snprintf(b, sizeof(b), "%u", mem[i].V);
        FontDraw(s, Apxw.FontUi, half - 16 - FontMeasure(Apxw.FontUi, b), y + 10 + i * 18, b, RGB(30, 30, 30));
    }
    ULONGLONG up = KeTickCount / 1000;
    CHAR upt[32];
    _snprintf(upt, sizeof(upt), "%u:%02u:%02u:%02u", (ULONG)(up / 86400), (ULONG)(up / 3600 % 24), (ULONG)(up / 60 % 60), (ULONG)(up % 60));
    _snprintf(b, sizeof(b), "%u", ThreadCount);
    PCSTR labels[] = { "Threads", "Up Time", "Processors" };
    CHAR procs[24];
    _snprintf(procs, sizeof(procs), KeProcessorInfo.ProcessorsOnline > 1 ? "%u (%u helping)" : "%u", KeProcessorInfo.ProcessorsOnline, KeProcessorInfo.ProcessorsOnline - 1);
    PCSTR vals[] = { b, upt, procs };
    for (int i = 0; i < 3; i++) {
        FontDraw(s, Apxw.FontUi, half + 12, y + 10 + i * 18, labels[i], RGB(30, 30, 30));
        FontDraw(s, Apxw.FontUi, right - 10 - FontMeasure(Apxw.FontUi, vals[i]), y + 10 + i * 18, vals[i], RGB(30, 30, 30));
    }
}

static VOID PaintUsers(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT l = ListRect(c);
    static const PCSTR cols[] = { "User", "ID", "Status", "Session" };
    LONG xs[] = { 28, 180, 230, 320 };
    ListFrame(s, l, cols, xs, 4);
    RECT r = MakeRect(l.left + 1, l.top + 25, l.right - l.left - 2, ROW_H);
    GdiDrawImageScaled(s, ShIcons.Pc16, MakeRect(r.left + 6, r.top + 2, 16, 16), 255);
    FontDraw(s, Apxw.FontUi, l.left + xs[0], r.top + 15, ShUserName[0] ? ShUserName : "ApexOS 2003", RGB(20, 20, 20));
    FontDraw(s, Apxw.FontUi, l.left + xs[1], r.top + 15, "1", RGB(20, 20, 20));
    FontDraw(s, Apxw.FontUi, l.left + xs[2], r.top + 15, "Active", RGB(20, 20, 20));
    FontDraw(s, Apxw.FontUi, l.left + xs[3], r.top + 15, "Console", RGB(20, 20, 20));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = PanelRect(c);
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 0, RGB(137, 140, 149));
    for (int i = 0; i < TAB_COUNT; i++) {
        RECT r = TabRect(c, i);
        BOOLEAN cur = (ULONG)i == Tab;
        if (cur) r.top -= 2;
        GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + (cur ? 1 : 0)), cur ? RGB(255, 255, 255) : w->Hot == TM_TAB + i ? RGB(232, 242, 252) : RGB(236, 236, 236));
        GdiRoundFrame(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + (cur ? 1 : 0)), 1, RGB(137, 140, 149));
        if (cur) GdiFillRect(s, MakeRect(r.left + 1, r.bottom, r.right - r.left - 2, 1), RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - FontMeasure(Apxw.FontUi, TabNames[i])) / 2, r.top + 17, TabNames[i], RGB(20, 20, 20));
    }
    RECT clip = s->Clip, pc;
    IntersectRect(&pc, &clip, &(RECT){ p.left + 1, p.top + 1, p.right - 1, p.bottom - 1 });
    GdiSetClip(s, &pc);
    if (Tab == TAB_APPS) PaintApps(w, s, c);
    else if (Tab == TAB_PROCS) PaintProcs(w, s, c);
    else if (Tab == TAB_PERF) PaintPerf(w, s, c);
    else PaintUsers(w, s, c);
    GdiSetClip(s, &clip);
    StatusLine(s, c);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < TAB_COUNT; i++) { r = TabRect(c, i); if (PtInRect(&r, x, y)) return TM_TAB + i; }
    if (Tab == TAB_APPS) for (int i = 0; i < 3; i++) { r = BtnRect(c, i); if (PtInRect(&r, x, y)) return TM_ENDTASK + i; }
    if (Tab == TAB_PROCS) { r = BtnRect(c, 2); if (PtInRect(&r, x, y)) return TM_ENDPROC; }
    RECT l = ListRect(c);
    if ((Tab == TAB_APPS || Tab == TAB_PROCS) && PtInRect(&l, x, y) && y >= l.top + 25) return TM_ROW + (y - l.top - 25) / ROW_H;
    return 0;
}

static VOID NewTaskAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    if (!ShLaunch(Text)) {
        CHAR m[300];
        _snprintf(m, sizeof(m), "ApexOS 2003 cannot find '%s'. Make sure you typed the name correctly, and then try again.", Text);
        ShErrorBox(&TaskManagerWindow, "Create New Task", m);
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    PSHWINDOW apps[32];
    int n = OpenApps(apps, 32);
    if (id >= TM_TAB && id < TM_TAB + TAB_COUNT) Tab = (ULONG)(id - TM_TAB);
    else if (id >= TM_ROW) {
        LONG row = id - TM_ROW;
        if (Tab == TAB_APPS) { SelApp = row < n ? row : -1; if (Dbl && SelApp >= 0) ShBringToFront(apps[SelApp]); }
        else SelProc = row < (LONG)ThreadCount ? row : -1;
    } else if (id == TM_ENDTASK && SelApp >= 0 && SelApp < n) ShRequestClose(apps[SelApp]);
    else if (id == TM_SWITCH && SelApp >= 0 && SelApp < n) { ShOpenWindow(apps[SelApp]); }
    else if (id == TM_NEWTASK)
        ShInputBox(w, "Create New Task", "Type the name of a program, folder or document, and ApexOS 2003 will open it for you.", "", "OK",
                   NULL, FALSE, NewTaskAnswer, NULL);
    else if (id == TM_ENDPROC && SelProc >= 0) {
        CHAR m[200];
        _snprintf(m, sizeof(m), "Unable to terminate \"%s\".\n\nAccess is denied. This is a part of ApexOS 2003 itself; ending it would stop the computer.",
                  Threads[SelProc].Idle ? "System Idle Process" : Threads[SelProc].Name);
        ShErrorBox(w, "Unable to Terminate Process", m);
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x0F && !k->E0 && k->Ctrl) Tab = (Tab + (k->Shift ? TAB_COUNT - 1 : 1)) % TAB_COUNT;
    else if (k->E0 && k->Code == 0x48) { if (Tab == TAB_APPS && SelApp > 0) SelApp--; else if (Tab == TAB_PROCS && SelProc > 0) SelProc--; }
    else if (k->E0 && k->Code == 0x50) { if (Tab == TAB_APPS) SelApp++; else if (Tab == TAB_PROCS) SelProc++; }
    else if (k->E0 && k->Code == 0x53 && Tab == TAB_APPS) { Click(w, TM_ENDTASK, 0, 0, FALSE); return; }
    else if (k->Code == 0x01 && !k->E0) { ShCloseWindow(w); return; }
    else return;
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (now - LastSample < 1000) return;
    LastSample = now;
    Sample();
    if (!w->Minimized) ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    memset(CpuHist, 0, sizeof(CpuHist));
    memset(MemHist, 0, sizeof(MemHist));
    Samples = 0;
    ThreadCount = 0;
    Sample();
    LastSample = ShTicks();
}

VOID TaskManagerInitialize(VOID)
{
    SHWINDOW *w = &TaskManagerWindow;
    w->Title = "ApexOS 2003 Task Manager";
    w->Icon = ShIcons.TaskMgr16;
    w->Rect = MakeRect(280, 70, 440 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 440;
    w->MinH = 420;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->Opened = Opened;
}
