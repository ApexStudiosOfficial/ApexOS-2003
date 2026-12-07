/*
 * sysadmin.c - ApexOS Workstation's tools for ApexOS Servers, both over the Apex Server
 * Protocol (asp.h):
 *
 *   SysAdmin Console      a server's state (name, address, uptime, memory, roles), its event
 *                         log, who's connected; roles on and off, a message to its screen,
 *                         restart and shut down (with an administrator's account)
 *   Apex Server Connect   a server's shared folders: browse, download to your Downloads
 *                         folder, upload, new folder, delete
 *
 * Both start with the same bar: the server's name or address, a user name and password for
 * an account on the server. Everything that goes over the network runs on a worker thread;
 * the window shows "Working..." until it's back.
 */
#include "asp.h"

SHWINDOW SysAdminWindow, ServerConnectWindow;

static ULONG Ink = RGB(24, 32, 44), Grey = RGB(96, 110, 126), Line = RGB(214, 220, 228);
#define BAR_H   64

/* ================================================================ the connect bar (both windows) */
typedef struct _CONN {
    SH_EDIT Edit[3];                    /* server, user, password */
    int Focus;                          /* 0..2, -1 = none */
    ASP_CLIENT C;
    volatile BOOLEAN Busy, Dirty;
    CHAR Status[200];
    ULONG StatusColor;
    int Job;
    CHAR Arg[300];
    PSHWINDOW Win;
    VOID (*Run)(struct _CONN *k);       /* the window's jobs, on the worker thread */
} CONN;

static CONN Sa, Sc;

enum { EL_EDIT = EL_FIRST, EL_CONNECT = EL_FIRST + 3 };

static RECT EditRect(RECT c, int i)
{
    static const LONG x[3] = { 14, 236, 412 }, wd[3] = { 210, 164, 150 };
    return MakeRect(c.left + x[i], c.top + 28, wd[i], 24);
}
static RECT ConnectBtn(RECT c) { return MakeRect(c.left + 576, c.top + 26, 112, 28); }

static VOID SetStatus(CONN *k, ULONG Color, PCSTR Format, ...)
{
    va_list ap;
    va_start(ap, Format);
    _vsnprintf(k->Status, sizeof(k->Status), Format, ap);
    va_end(ap);
    k->StatusColor = Color;
    k->Dirty = TRUE;
}

static VOID Worker(PVOID Ctx)
{
    CONN *k = Ctx;
    k->Run(k);
    k->Busy = FALSE;
    k->Dirty = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static BOOLEAN StartJob(CONN *k, int Job, PCSTR Arg, PCSTR What)
{
    if (k->Busy) return FALSE;
    k->Job = Job;
    strncpy(k->Arg, Arg ? Arg : "", sizeof(k->Arg) - 1);
    k->Arg[sizeof(k->Arg) - 1] = 0;
    k->Busy = TRUE;
    SetStatus(k, Grey, "%s", What);
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, Worker, k, 9, "ServerTool"))) { k->Busy = FALSE; SetStatus(k, RGB(190, 60, 40), "The job couldn't be started."); return FALSE; }
    ShInvalidateWindow(k->Win);
    return TRUE;
}

enum { JOB_CONNECT = 1 };

static BOOLEAN DoConnect(CONN *k)
{
    if (k->C.Connected) AspcClose(&k->C);
    NTSTATUS st = AspcConnect(&k->C, k->Edit[0].Text, k->Edit[1].Text, k->Edit[2].Text);
    if (!NT_SUCCESS(st)) { SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); return FALSE; }
    SetStatus(k, RGB(30, 130, 60), "Connected to %s as %s%s.", k->C.Server, k->Edit[1].Text, k->C.Admin ? " (administrator)" : "");
    return TRUE;
}

static VOID PaintBar(PSHWINDOW w, PSURFACE s, RECT c, CONN *k, PAPXIMAGE Icon)
{
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, BAR_H), RGB(255, 255, 255), RGB(232, 240, 250));
    GdiFillRect(s, MakeRect(c.left, c.top + BAR_H - 1, c.right - c.left, 1), RGB(200, 214, 232));
    static const PCSTR labels[3] = { "Server (name or address)", "User name", "Password" };
    for (int i = 0; i < 3; i++) {
        RECT r = EditRect(c, i);
        FontDraw(s, Apxw.FontSmall, r.left, c.top + 20, labels[i], Grey);
        ShEditPaint(s, r, &k->Edit[i], k->Focus == i && !k->C.Connected, ((ShTicks() / ShCaretBlink) & 1) == 0);
    }
    ShDrawButton(s, ConnectBtn(c), k->C.Connected ? "Disconnect" : "Connect", w->Hot == EL_CONNECT, w->Pressed == EL_CONNECT);
    if (Icon && c.right - c.left > 760) GdiDrawImageScaled(s, Icon, MakeRect(c.right - 52, c.top + 12, 40, 40), 255);
    /* the status line, along the bottom */
    GdiFillRect(s, MakeRect(c.left, c.bottom - 24, c.right - c.left, 24), RGB(240, 243, 247));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 24, c.right - c.left, 1), Line);
    if (k->Busy) ShDrawStatusDot(s, c.left + 10, c.bottom - 17, RGB(230, 170, 30));
    else ShDrawStatusDot(s, c.left + 10, c.bottom - 17, k->C.Connected ? RGB(46, 180, 90) : RGB(170, 176, 186));
    FontDrawFit(s, Apxw.FontUi, c.left + 28, c.bottom - 7, k->Status[0] ? k->Status : "Not connected.", k->StatusColor ? k->StatusColor : Grey, c.right - c.left - 40);
}

static int HitBar(RECT c, LONG x, LONG y)
{
    for (int i = 0; i < 3; i++) { RECT r = EditRect(c, i); if (PtInRect(&r, x, y)) return EL_EDIT + i; }
    RECT b = ConnectBtn(c);
    if (PtInRect(&b, x, y)) return EL_CONNECT;
    return 0;
}

static VOID ConnectClicked(CONN *k)
{
    if (k->Busy) return;
    if (k->C.Connected) {
        AspcClose(&k->C);
        SetStatus(k, Grey, "Disconnected.");
        return;
    }
    if (!k->Edit[0].Text[0]) { k->Focus = 0; SetStatus(k, RGB(190, 60, 40), "Type the server's name or address."); return; }
    if (!k->Edit[1].Text[0]) { k->Focus = 1; SetStatus(k, RGB(190, 60, 40), "Type the name of an account on the server."); return; }
    StartJob(k, JOB_CONNECT, NULL, "Connecting...");
}

/* TRUE: the bar took the click */
static BOOLEAN ClickBar(CONN *k, int id, RECT c, LONG x)
{
    if (id >= EL_EDIT && id < EL_EDIT + 3) {
        if (k->C.Connected) return TRUE;
        k->Focus = id - EL_EDIT;
        ShEditClick(&k->Edit[k->Focus], EditRect(c, k->Focus), x);
        return TRUE;
    }
    if (id == EL_CONNECT) { ConnectClicked(k); return TRUE; }
    return FALSE;
}

/* TRUE: the bar took the key */
static BOOLEAN KeyBar(CONN *k, PKEY_EVENT k2)
{
    if (k->C.Connected || k->Focus < 0) return FALSE;
    if (k2->Code == 0x0F) { k->Focus = (k->Focus + (k2->Shift ? 2 : 1)) % 3; ShEditSet(&k->Edit[k->Focus], k->Edit[k->Focus].Text, TRUE); return TRUE; }
    if (k2->Code == 0x1C) { ConnectClicked(k); return TRUE; }
    return ShEditKey(&k->Edit[k->Focus], k2);
}

static VOID InitConn(CONN *k, PSHWINDOW w, VOID (*Run)(CONN *))
{
    memset(k, 0, sizeof(*k));
    k->Win = w;
    k->Run = Run;
    k->Edit[2].Password = TRUE;
    ShEditSet(&k->Edit[1], ShCurrentAccount >= 0 ? ShAccounts[ShCurrentAccount].Name : "Administrator", FALSE);
    k->Focus = 0;
}

static VOID TickConn(CONN *k)
{
    static ULONGLONG blink;
    ULONGLONG now = ShTicks();
    if (k->Dirty) { k->Dirty = FALSE; ShInvalidateWindow(k->Win); }
    else if (!k->C.Connected && k->Focus >= 0 && now - blink > ShCaretBlink) { blink = now; ShInvalidateWindow(k->Win); }
}

/* ================================================================ SysAdmin Console */
enum { SA_OVERVIEW, SA_EVENTS, SA_SESSIONS, SA_PAGES };
static const PCSTR SaPageNames[SA_PAGES] = { "Overview", "Events", "Sessions" };
static ULONG SaPage;
enum { SAJ_REFRESH = 2, SAJ_ROLE, SAJ_MESSAGE, SAJ_POWER };
enum { SA_TAB = EL_FIRST + 10, SA_BTN = EL_FIRST + 20, SA_ROLE = EL_FIRST + 30 };

#define SA_MAX_INFO     16
#define SA_MAX_EVENTS   150
static CHAR SaInfo[SA_MAX_INFO][100];
static ULONG SaInfoCount;
static CHAR SaEvents[SA_MAX_EVENTS][200];
static ULONG SaEventCount;
static LONG SaEventTop;
static CHAR SaSessions[16][120];
static ULONG SaSessionCount;
static BOOLEAN SaHave;

static PCSTR InfoValue(PCSTR Key)
{
    SIZE_T n = strlen(Key);
    for (ULONG i = 0; i < SaInfoCount; i++) if (!_strnicmp(SaInfo[i], Key, n) && SaInfo[i][n] == '=') return SaInfo[i] + n + 1;
    return "";
}

static VOID SaRefresh(CONN *k)
{
    CHAR r[200];
    if (!AspcCommand(&k->C, r, sizeof(r), "INFO")) { SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); SaHave = FALSE; return; }
    SaInfoCount = AspcReadList(&k->C, r, &SaInfo[0][0], sizeof(SaInfo[0]), SA_MAX_INFO);
    if (AspcCommand(&k->C, r, sizeof(r), "EVENTS %u", SA_MAX_EVENTS)) SaEventCount = AspcReadList(&k->C, r, &SaEvents[0][0], sizeof(SaEvents[0]), SA_MAX_EVENTS);
    if (AspcCommand(&k->C, r, sizeof(r), "SESSIONS")) SaSessionCount = AspcReadList(&k->C, r, &SaSessions[0][0], sizeof(SaSessions[0]), 16);
    SaHave = TRUE;
    SaEventTop = 0;
}

static VOID SaRun(CONN *k)
{
    CHAR r[200];
    switch (k->Job) {
    case JOB_CONNECT:
        if (DoConnect(k)) {
            SaRefresh(k);
            if (SaHave) SetStatus(k, RGB(30, 130, 60), "Connected to %s at %s as %s%s.", InfoValue("Name"), k->Edit[0].Text, k->Edit[1].Text, k->C.Admin ? ", an administrator" : "");
        }
        break;
    case SAJ_REFRESH:
        SaRefresh(k);
        if (SaHave) SetStatus(k, RGB(30, 130, 60), "Up to date.");
        break;
    case SAJ_ROLE:
    case SAJ_MESSAGE:
    case SAJ_POWER:
        if (AspcCommand(&k->C, r, sizeof(r), "%s", k->Arg)) {
            SetStatus(k, RGB(30, 130, 60), "%s.", r);
            if (k->Job == SAJ_POWER) { AspcClose(&k->C); SaHave = FALSE; }
            else SaRefresh(k);
        } else SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error);
        break;
    }
}

static RECT SaBody(RECT c) { return (RECT){ c.left, c.top + BAR_H + 36, c.right, c.bottom - 24 }; }
static RECT SaTab(RECT c, int i) { return MakeRect(c.left + 14 + i * 112, c.top + BAR_H + 6, 106, 28); }
static RECT SaBtn(RECT b, int i) { return MakeRect(b.left + 20 + i * 150, b.bottom - 42, 140, 28); }
static RECT SaRoleBtn(RECT b, int r) { return MakeRect(b.left + 340, b.top + 186 + r * 26, 90, 22); }
static const PCSTR SaRoleKeys[3] = { "Files", "Web", "Admin" };
static const PCSTR SaRoleNames[3] = { "File Server", "Web Server", "Remote Administration" };

static VOID SaPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(250, 251, 253));
    PaintBar(w, s, c, &Sa, ShIcons.SysAdmin);
    for (int i = 0; i < SA_PAGES; i++) {
        RECT t = SaTab(c, i);
        if ((ULONG)i == SaPage) { GdiRoundRect(s, t, 4, RGB(255, 255, 255), RGB(246, 249, 252)); GdiRoundFrame(s, t, 4, RGB(170, 190, 215)); }
        else if (w->Hot == SA_TAB + i) ShDrawSelection(s, t, FALSE, TRUE);
        LONG tw = FontMeasure(Apxw.FontUi, SaPageNames[i]);
        FontDraw(s, (ULONG)i == SaPage ? Apxw.FontUiBold : Apxw.FontUi, t.left + (t.right - t.left - tw) / 2, t.top + 19, SaPageNames[i], Ink);
    }
    RECT b = SaBody(c);
    GdiFillRect(s, MakeRect(b.left, b.top, b.right - b.left, 1), Line);
    if (!Sa.C.Connected || !SaHave) {
        GdiDrawImageScaled(s, ShIcons.SysAdmin, MakeRect(b.left + 24, b.top + 24, 64, 64), 255);
        FontDraw(s, Apxw.FontDisplay, b.left + 104, b.top + 54, "SysAdmin Console", ShColors.Heading);
        FontDrawFit(s, Apxw.FontUi, b.left + 104, b.top + 80, "Look after the ApexOS 2003 Servers on your network. Type a server's name or address and", Grey, b.right - b.left - 120);
        FontDrawFit(s, Apxw.FontUi, b.left + 104, b.top + 100, "an account on it above, then Connect. The server needs its Remote Administration role.", Grey, b.right - b.left - 120);
        return;
    }
    if (SaPage == SA_OVERVIEW) {
        static const PCSTR keys[] = { "Name", "Edition", "Version", "Address", "Uptime", "Memory", "Shares", "Sessions", "Served" };
        static const PCSTR labels[] = { "Computer name", "Edition", "Version", "Address", "Up for", "Memory", "Shared folders", "Connections", "Served" };
        LONG y = b.top + 26;
        for (ULONG i = 0; i < ARRAYSIZE(keys); i++) {
            if (i == 6) y += 142;
            FontDraw(s, Apxw.FontUi, b.left + 20, y, labels[i], Grey);
            FontDraw(s, Apxw.FontUiBold, b.left + 150, y, InfoValue(keys[i]), Ink);
            y += 20;
        }
        LONG ry = b.top + 26 + 6 * 20 + 18;
        FontDraw(s, Apxw.FontUiBold, b.left + 20, ry, "Roles", ShColors.Heading);
        for (int r = 0; r < 3; r++) {
            BOOLEAN on = !_stricmp(InfoValue(SaRoleKeys[r]), "on");
            RECT rb = SaRoleBtn(b, r);
            ShDrawStatusDot(s, b.left + 22, rb.top + 5, on ? RGB(46, 180, 90) : RGB(170, 176, 186));
            FontDraw(s, Apxw.FontUi, b.left + 40, rb.top + 16, SaRoleNames[r], Ink);
            FontDraw(s, Apxw.FontUi, b.left + 220, rb.top + 16, on ? "On" : "Off", Grey);
            if (Sa.C.Admin) ShDrawButton(s, rb, on ? "Turn off" : "Turn on", w->Hot == SA_ROLE + r, w->Pressed == SA_ROLE + r);
        }
        static const PCSTR names[] = { "Refresh", "Send message...", "Restart server", "Shut down server" };
        for (int i = 0; i < 4; i++) {
            BOOLEAN en = i < 2 || Sa.C.Admin;
            if (en) ShDrawButton(s, SaBtn(b, i), names[i], w->Hot == SA_BTN + i, w->Pressed == SA_BTN + i);
            else ShDrawFlatButton(s, SaBtn(b, i), names[i], FALSE, FALSE, FALSE);
        }
        if (!Sa.C.Admin) FontDraw(s, Apxw.FontSmall, b.left + 20, b.bottom - 50, "Sign in with an administrator's account to change roles, restart or shut down.", Grey);
    } else if (SaPage == SA_EVENTS) {
        RECT l = MakeRect(b.left + 14, b.top + 12, b.right - b.left - 28, b.bottom - b.top - 62);
        GdiFillRect(s, l, RGB(255, 255, 255));
        GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
        GdiGradientRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 22), RGB(255, 255, 255), RGB(236, 240, 245));
        FontDraw(s, Apxw.FontUi, l.left + 28, l.top + 16, "Level", Ink);
        FontDraw(s, Apxw.FontUi, l.left + 110, l.top + 16, "Time", Ink);
        FontDraw(s, Apxw.FontUi, l.left + 190, l.top + 16, "Source", Ink);
        FontDraw(s, Apxw.FontUi, l.left + 300, l.top + 16, "Event", Ink);
        LONG rows = (l.bottom - l.top - 26) / 20;
        for (LONG i = 0; i < rows; i++) {
            LONG e = (LONG)SaEventCount - 1 - (SaEventTop + i);        /* the newest first */
            if (e < 0) break;
            CHAR f[200], *parts[4] = { 0 };
            strcpy(f, SaEvents[e]);
            PCHAR p = f;
            for (int k = 0; k < 4 && p; k++) { parts[k] = p; p = k < 3 ? strchr(p, '|') : NULL; if (p) *p++ = 0; }
            if (!parts[3]) continue;
            LONG y = l.top + 24 + i * 20;
            ULONG lv = (ULONG)(parts[0][0] - '0');
            ShDrawStatusDot(s, l.left + 8, y + 5, lv == KD_EVENT_ERROR ? RGB(210, 60, 50) : lv == KD_EVENT_WARNING ? RGB(230, 170, 30) : RGB(80, 140, 220));
            FontDraw(s, Apxw.FontUi, l.left + 28, y + 15, lv == KD_EVENT_ERROR ? "Error" : lv == KD_EVENT_WARNING ? "Warning" : "Information", Ink);
            ULONG ms = 0;
            for (PCSTR q = parts[1]; *q >= '0' && *q <= '9'; q++) ms = ms * 10 + (ULONG)(*q - '0');
            CHAR t[24];
            _snprintf(t, sizeof(t), "%u:%02u:%02u", ms / 3600000, (ms / 60000) % 60, (ms / 1000) % 60);
            FontDraw(s, Apxw.FontUi, l.left + 110, y + 15, t, Grey);
            FontDrawFit(s, Apxw.FontUi, l.left + 190, y + 15, parts[2], Grey, 104);
            FontDrawFit(s, Apxw.FontUi, l.left + 300, y + 15, parts[3], Ink, l.right - l.left - 310);
        }
        CHAR m[80];
        _snprintf(m, sizeof(m), "The newest %u events (time since the server started). Scroll with the wheel.", SaEventCount);
        FontDraw(s, Apxw.FontSmall, b.left + 20 + 160, b.bottom - 24, m, Grey);
        ShDrawButton(s, SaBtn(b, 0), "Refresh", w->Hot == SA_BTN, w->Pressed == SA_BTN);
    } else {
        LONG y = b.top + 30;
        FontDraw(s, Apxw.FontUiBold, b.left + 20, y, "Connected to the server", ShColors.Heading);
        y += 24;
        for (ULONG i = 0; i < SaSessionCount; i++) {
            CHAR f[120], *parts[5] = { 0 };
            strcpy(f, SaSessions[i]);
            PCHAR p = f;
            for (int k = 0; k < 5 && p; k++) { parts[k] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
            if (!parts[4]) continue;
            CHAR line[200];
            _snprintf(line, sizeof(line), "%s  -  %s, connected %s s, %s requests (%s)", parts[0], parts[1], parts[2], parts[3], parts[4]);
            GdiDrawImage(s, ShIcons.Pc16, b.left + 20, y - 12, 255);
            FontDraw(s, Apxw.FontUi, b.left + 44, y, line, Ink);
            y += 22;
        }
        if (!SaSessionCount) FontDraw(s, Apxw.FontUi, b.left + 20, y, "Nobody.", Grey);
        ShDrawButton(s, SaBtn(b, 0), "Refresh", w->Hot == SA_BTN, w->Pressed == SA_BTN);
    }
}

static int SaHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int id = HitBar(c, x, y);
    if (id) return id;
    for (int i = 0; i < SA_PAGES; i++) { RECT t = SaTab(c, i); if (PtInRect(&t, x, y)) return SA_TAB + i; }
    if (!Sa.C.Connected || !SaHave) return 0;
    RECT b = SaBody(c);
    int n = SaPage == SA_OVERVIEW ? 4 : 1;
    for (int i = 0; i < n; i++) { RECT r = SaBtn(b, i); if (PtInRect(&r, x, y)) return SA_BTN + i; }
    if (SaPage == SA_OVERVIEW && Sa.C.Admin) for (int r = 0; r < 3; r++) { RECT rb = SaRoleBtn(b, r); if (PtInRect(&rb, x, y)) return SA_ROLE + r; }
    return 0;
}

static VOID SaMessageTyped(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    CHAR b[260];
    _snprintf(b, sizeof(b), "MESSAGE %s", Text);
    StartJob(&Sa, SAJ_MESSAGE, b, "Sending the message...");
}

static VOID SaPowerConfirmed(PVOID Ctx, int Button)
{
    if (Button != 0) return;
    StartJob(&Sa, SAJ_POWER, Ctx ? "RESTART" : "SHUTDOWN", Ctx ? "Restarting the server..." : "Shutting the server down...");
}

static VOID SaAdminOffConfirmed(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) StartJob(&Sa, SAJ_ROLE, "ROLE Admin off", "Changing the role...");
}

static VOID SaClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (ClickBar(&Sa, id, c, x)) { ShInvalidateWindow(w); return; }
    if (id >= SA_TAB && id < SA_TAB + SA_PAGES) SaPage = (ULONG)(id - SA_TAB);
    else if (id >= SA_ROLE && id < SA_ROLE + 3) {
        int r = id - SA_ROLE;
        BOOLEAN on = !_stricmp(InfoValue(SaRoleKeys[r]), "on");
        if (r == 2 && on) {
            static const PCSTR yn[] = { "Turn it off", "Cancel" };
            ShMessageBox(w, "Remote Administration", "If you turn off Remote Administration, the SysAdmin Console can't reach this server again until it's turned back on at the server.",
                         MB_ICON_WARNING, yn, 2, 1, 1, SaAdminOffConfirmed, NULL);
            ShInvalidateWindow(w);
            return;
        }
        CHAR b[40];
        _snprintf(b, sizeof(b), "ROLE %s %s", SaRoleKeys[r], on ? "off" : "on");
        StartJob(&Sa, SAJ_ROLE, b, "Changing the role...");
    } else if (id >= SA_BTN && id < SA_BTN + 4) {
        int i = id - SA_BTN;
        if (i == 0) StartJob(&Sa, SAJ_REFRESH, NULL, "Refreshing...");
        else if (i == 1) ShInputBox(w, "Send message", "A message to show on the server's screen:", "", "Send", NULL, FALSE, SaMessageTyped, NULL);
        else {
            static const PCSTR yn[] = { "Yes", "No" };
            CHAR m[200];
            _snprintf(m, sizeof(m), "%s %s? Everyone connected to it is disconnected.", i == 2 ? "Restart" : "Shut down", InfoValue("Name"));
            ShMessageBox(w, i == 2 ? "Restart server" : "Shut down server", m, MB_ICON_QUESTION, yn, 2, 1, 1, SaPowerConfirmed, i == 2 ? (PVOID)1 : NULL);
        }
    }
    ShInvalidateWindow(w);
}

static VOID SaKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (KeyBar(&Sa, k)) { ShInvalidateWindow(w); return; }
    if (k->Code == 0x3F && !k->E0 && Sa.C.Connected) StartJob(&Sa, SAJ_REFRESH, NULL, "Refreshing...");     /* F5 */
}

static VOID SaWheel(PSHWINDOW w, LONG Delta)
{
    if (SaPage != SA_EVENTS) return;
    SaEventTop = CLAMP(SaEventTop - Delta * 3, 0, MAX((LONG)SaEventCount - 5, 0));
    ShInvalidateWindow(w);
}

static VOID SaTick(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); TickConn(&Sa); }

/* ================================================================ Apex Server Connect */
#define SC_MAX_ITEMS    300
typedef struct _SC_ITEM { BOOLEAN Dir; CHAR Name[120]; ULONGLONG Size; LARGE_INTEGER Time; } SC_ITEM;
static CHAR ScShares[12][200];
static ULONG ScShareCount;
static SC_ITEM *ScItems;
static ULONG ScItemCount;
static LONG ScSel = -1, ScTop;
static CHAR ScPath[260];                 /* "/Public/Photos", or "" for the list of shares */
static CHAR ScRawList[SC_MAX_ITEMS][200];
enum { SCJ_LIST = 2, SCJ_GET, SCJ_PUT, SCJ_MKDIR, SCJ_DELETE };
enum { SC_BTN = EL_FIRST + 10, SC_ROW = EL_FIRST + 30 };
#define SC_ROWH 22

static int ScCompare(const SC_ITEM *a, const SC_ITEM *b)
{
    if (a->Dir != b->Dir) return a->Dir ? -1 : 1;
    return _stricmp(a->Name, b->Name);
}

static VOID ScList(CONN *k)
{
    CHAR r[200];
    ScItemCount = 0;
    ScSel = -1;
    ScTop = 0;
    if (!ScPath[0]) {
        if (!AspcCommand(&k->C, r, sizeof(r), "SHARES")) { SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); return; }
        ScShareCount = AspcReadList(&k->C, r, &ScShares[0][0], sizeof(ScShares[0]), 12);
        for (ULONG i = 0; i < ScShareCount && i < SC_MAX_ITEMS; i++) {
            SC_ITEM *it = &ScItems[ScItemCount++];
            memset(it, 0, sizeof(*it));
            it->Dir = TRUE;
            strncpy(it->Name, ScShares[i], sizeof(it->Name) - 1);
            PCHAR bar = strchr(it->Name, '|');
            if (bar) *bar = 0;
        }
        SetStatus(k, RGB(30, 130, 60), "%u shared folder%s on %s.", ScShareCount, ScShareCount == 1 ? "" : "s", k->C.Server);
        return;
    }
    if (!AspcCommand(&k->C, r, sizeof(r), "LIST %s", ScPath)) { SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); return; }
    ULONG n = AspcReadList(&k->C, r, &ScRawList[0][0], sizeof(ScRawList[0]), SC_MAX_ITEMS);
    for (ULONG i = 0; i < n; i++) {
        CHAR *f = ScRawList[i], *parts[4] = { 0 };
        for (int j = 0; j < 4 && f; j++) { parts[j] = f; f = strchr(f, '|'); if (f) *f++ = 0; }
        if (!parts[3]) continue;
        SC_ITEM *it = &ScItems[ScItemCount++];
        it->Dir = parts[0][0] == 'D';
        strncpy(it->Name, parts[1], sizeof(it->Name) - 1);
        it->Name[sizeof(it->Name) - 1] = 0;
        it->Size = 0;
        for (PCSTR q = parts[2]; *q >= '0' && *q <= '9'; q++) it->Size = it->Size * 10 + (ULONG)(*q - '0');
        ULONGLONG t = 0;
        for (PCSTR q = parts[3]; *q >= '0' && *q <= '9'; q++) t = t * 10 + (ULONG)(*q - '0');
        it->Time.QuadPart = (LONGLONG)t;
    }
    /* folders first, then by name (a few hundred at most: insertion sort) */
    for (ULONG i = 1; i < ScItemCount; i++) {
        SC_ITEM t = ScItems[i];
        LONG j = (LONG)i - 1;
        while (j >= 0 && ScCompare(&ScItems[j], &t) > 0) { ScItems[j + 1] = ScItems[j]; j--; }
        ScItems[j + 1] = t;
    }
    SetStatus(k, RGB(30, 130, 60), "%u item%s in %s", ScItemCount, ScItemCount == 1 ? "" : "s", ScPath);
}

static ULONG Widen(PWCHAR Out, ULONG Chars, PCSTR In)
{
    ULONG n = 0;
    for (const UCHAR *p = (const UCHAR *)In; *p && n + 1 < Chars;) {
        ULONG c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 0x1F) << 6) | (p[0] & 0x3F); p++; }
        Out[n++] = (WCHAR)c;
    }
    Out[n] = 0;
    return n;
}

static WCHAR ScUploadPath[260];

static VOID ScRun(CONN *k)
{
    CHAR r[200];
    switch (k->Job) {
    case JOB_CONNECT:
        ScPath[0] = 0;
        if (DoConnect(k)) ScList(k);
        break;
    case SCJ_LIST:
        ScList(k);
        break;
    case SCJ_GET: {
        /* Arg: the file's name in ScPath */
        if (!AspcCommand(&k->C, r, sizeof(r), "GET %s/%s", ScPath, k->Arg)) { SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); break; }
        ULONG size = 0;
        for (PCSTR q = r; *q >= '0' && *q <= '9'; q++) size = size * 10 + (ULONG)(*q - '0');
        PVOID data = ExAllocatePoolWithTag(NonPagedPool, size ? size : 1, 'cnoC');
        if (!data) { SetStatus(k, RGB(190, 60, 40), "There isn't enough memory for a file that size."); AspcClose(&k->C); break; }
        if (!AspReadBytes(&k->C.Link, data, size, 30000)) { ExFreePool(data); SetStatus(k, RGB(190, 60, 40), "The connection was lost during the download."); AspcClose(&k->C); break; }
        WCHAR dir[260], name[130], path[400];
        if (!ShGetUserFolder(L"Downloads", dir, ARRAYSIZE(dir), TRUE)) wcscpy(dir, L"C:\\");
        Widen(name, ARRAYSIZE(name), k->Arg);
        ShJoinPath(path, ARRAYSIZE(path), dir, name);
        NTSTATUS st = IoWriteWholeFile(path, data, size);
        ExFreePool(data);
        if (NT_SUCCESS(st)) { SetStatus(k, RGB(30, 130, 60), "Downloaded %s (%u bytes) to your Downloads folder.", k->Arg, size); ShFilesChanged(); }
        else SetStatus(k, RGB(190, 60, 40), "%s couldn't be saved in Downloads.", k->Arg);
        break;
    }
    case SCJ_PUT: {
        PVOID data = NULL;
        ULONG size = 0;
        if (!NT_SUCCESS(IoReadWholeFile(ScUploadPath, &data, &size))) { SetStatus(k, RGB(190, 60, 40), "That file can't be read."); break; }
        if (size > ASP_MAX_FILE) { ExFreePool(data); SetStatus(k, RGB(190, 60, 40), "Files up to 16 MB can be uploaded."); break; }
        if (!AspcCommand(&k->C, r, sizeof(r), "PUT %s/%s %u", ScPath, k->Arg, size)) { ExFreePool(data); SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error); break; }
        BOOLEAN sent = AspSendBytes(&k->C.Link, data, size);
        ExFreePool(data);
        CHAR line[200];
        if (!sent || !AspReadLine(&k->C.Link, line, sizeof(line), 30000)) { SetStatus(k, RGB(190, 60, 40), "The connection was lost during the upload."); AspcClose(&k->C); break; }
        if (strncmp(line, "+OK", 3)) { SetStatus(k, RGB(190, 60, 40), "%s", line[0] == '-' ? line + 5 : line); break; }
        ScList(k);
        SetStatus(k, RGB(30, 130, 60), "Uploaded %s (%u bytes).", k->Arg, size);
        break;
    }
    case SCJ_MKDIR:
    case SCJ_DELETE:
        if (AspcCommand(&k->C, r, sizeof(r), "%s %s/%s", k->Job == SCJ_MKDIR ? "MKDIR" : "DELETE", ScPath, k->Arg)) {
            ScList(k);
            SetStatus(k, RGB(30, 130, 60), k->Job == SCJ_MKDIR ? "Made the folder %s." : "Deleted %s.", k->Arg);
        } else SetStatus(k, RGB(190, 60, 40), "%s", k->C.Error);
        break;
    }
}

static RECT ScBody(RECT c) { return (RECT){ c.left, c.top + BAR_H + 40, c.right, c.bottom - 24 }; }
static RECT ScBtn(RECT c, int i) { return MakeRect(c.left + 12 + i * 106, c.top + BAR_H + 6, 100, 28); }
static const PCSTR ScBtnNames[] = { "Up", "Download", "Upload...", "New folder", "Delete", "Refresh" };

static BOOLEAN ScBtnEnabled(int i)
{
    if (!Sc.C.Connected || Sc.Busy) return FALSE;
    BOOLEAN inShare = ScPath[0] != 0;
    BOOLEAN fileSel = ScSel >= 0 && (ULONG)ScSel < ScItemCount && !ScItems[ScSel].Dir;
    switch (i) {
    case 0: return inShare;
    case 1: return inShare && fileSel;
    case 2: case 3: return inShare;
    case 4: return inShare && ScSel >= 0;
    default: return TRUE;
    }
}

static VOID ScPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(250, 251, 253));
    PaintBar(w, s, c, &Sc, ShIcons.Connect);
    for (int i = 0; i < 6; i++) {
        if (ScBtnEnabled(i)) ShDrawButton(s, ScBtn(c, i), ScBtnNames[i], w->Hot == SC_BTN + i, w->Pressed == SC_BTN + i);
        else ShDrawFlatButton(s, ScBtn(c, i), ScBtnNames[i], FALSE, FALSE, FALSE);
    }
    RECT b = ScBody(c);
    if (!Sc.C.Connected) {
        GdiDrawImageScaled(s, ShIcons.Connect, MakeRect(b.left + 24, b.top + 24, 64, 64), 255);
        FontDraw(s, Apxw.FontDisplay, b.left + 104, b.top + 54, "Apex Server Connect", ShColors.Heading);
        FontDrawFit(s, Apxw.FontUi, b.left + 104, b.top + 80, "Open the shared folders on an ApexOS 2003 Server. Type its name or address and an account", Grey, b.right - b.left - 120);
        FontDrawFit(s, Apxw.FontUi, b.left + 104, b.top + 100, "on it above, then Connect. Downloads go to your Downloads folder.", Grey, b.right - b.left - 120);
        return;
    }
    /* where we are */
    CHAR where[300];
    _snprintf(where, sizeof(where), "\\\\%s%s", Sc.Edit[0].Text, ScPath[0] ? ScPath : "");
    for (PCHAR p = where + 2; *p; p++) if (*p == '/') *p = '\\';
    RECT l = MakeRect(b.left + 12, b.top + 30, b.right - b.left - 24, b.bottom - b.top - 40);
    GdiDrawImage(s, ShIcons.Network16, b.left + 14, b.top + 6, 255);
    FontDrawFit(s, Apxw.FontUiBold, b.left + 36, b.top + 19, where, Ink, b.right - b.left - 50);
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
    GdiGradientRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 22), RGB(255, 255, 255), RGB(236, 240, 245));
    FontDraw(s, Apxw.FontUi, l.left + 30, l.top + 16, "Name", Ink);
    LONG cDate = l.right - 330, cSize = l.right - 120;
    if (ScPath[0]) {
        FontDraw(s, Apxw.FontUi, cDate, l.top + 16, "Date modified", Ink);
        FontDraw(s, Apxw.FontUi, cSize, l.top + 16, "Size", Ink);
    } else FontDraw(s, Apxw.FontUi, cDate, l.top + 16, "Folder on the server", Ink);
    LONG rows = (l.bottom - l.top - 26) / SC_ROWH;
    for (LONG i = 0; i < rows && ScTop + i < (LONG)ScItemCount; i++) {
        LONG e = ScTop + i;
        SC_ITEM *it = &ScItems[e];
        RECT r = MakeRect(l.left + 1, l.top + 24 + i * SC_ROWH, l.right - l.left - 2, SC_ROWH);
        if (e == ScSel) ShDrawSelection(s, r, TRUE, FALSE);
        else if (w->Hot == SC_ROW + i) ShDrawSelection(s, r, FALSE, TRUE);
        GdiDrawImage(s, !ScPath[0] ? ShIcons.Network16 : it->Dir ? ShIcons.Folder16 : ShIcons.Doc16, r.left + 7, r.top + 3, 255);
        FontDrawFit(s, Apxw.FontUi, r.left + 29, r.top + 16, it->Name, Ink, cDate - r.left - 40);
        if (ScPath[0]) {
            CHAR t[48];
            ShFormatTime(t, sizeof(t), it->Time);
            FontDraw(s, Apxw.FontUi, cDate, r.top + 16, t, Grey);
            if (!it->Dir) { ShFormatSize(t, sizeof(t), it->Size); FontDraw(s, Apxw.FontUi, cSize, r.top + 16, t, Grey); }
        } else {
            PCSTR bar = strchr(ScShares[e], '|');
            if (bar) FontDrawFit(s, Apxw.FontUi, cDate, r.top + 16, bar + 1, Grey, l.right - cDate - 8);
        }
    }
    if (!ScItemCount && !Sc.Busy) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 46, ScPath[0] ? "This folder is empty." : "This server doesn't share any folders.", Grey);
}

static int ScHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int id = HitBar(c, x, y);
    if (id) return id;
    for (int i = 0; i < 6; i++) { RECT r = ScBtn(c, i); if (PtInRect(&r, x, y)) return ScBtnEnabled(i) ? SC_BTN + i : 0; }
    if (!Sc.C.Connected) return 0;
    RECT b = ScBody(c);
    RECT l = MakeRect(b.left + 12, b.top + 30, b.right - b.left - 24, b.bottom - b.top - 40);
    if (PtInRect(&l, x, y) && y >= l.top + 24) {
        LONG i = (y - l.top - 24) / SC_ROWH;
        if (ScTop + i < (LONG)ScItemCount && i < 60) return SC_ROW + i;
    }
    return 0;
}

static VOID ScUp(VOID)
{
    PCHAR s = strrchr(ScPath, '/');
    if (s) *s = 0;
    StartJob(&Sc, SCJ_LIST, NULL, "Opening...");
}

static VOID ScUploadChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    wcsncpy(ScUploadPath, Path, ARRAYSIZE(ScUploadPath) - 1);
    PCWSTR n = wcsrchr(Path, L'\\');
    n = n ? n + 1 : Path;
    CHAR name[200], what[260];
    ShUtf16ToUtf8(name, sizeof(name), n, (ULONG)wcslen(n));
    _snprintf(what, sizeof(what), "Uploading %s...", name);
    StartJob(&Sc, SCJ_PUT, name, what);
}

static VOID ScFolderNamed(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    BOOLEAN badch = FALSE;
    for (PCSTR q = Text; *q; q++) if (strchr("/\\:*?\"<>|", *q)) badch = TRUE;
    if (badch) { ShErrorBox(&ServerConnectWindow, "New folder", "A folder's name can't have any of / \\ : * ? \" < > |"); return; }
    StartJob(&Sc, SCJ_MKDIR, Text, "Making the folder...");
}

static VOID ScDeleteConfirmed(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0 || ScSel < 0 || (ULONG)ScSel >= ScItemCount) return;
    StartJob(&Sc, SCJ_DELETE, ScItems[ScSel].Name, "Deleting...");
}

static VOID ScOpen(LONG e)
{
    if (e < 0 || (ULONG)e >= ScItemCount) return;
    if (ScItems[e].Dir) {
        SIZE_T n = strlen(ScPath);
        _snprintf(ScPath + n, sizeof(ScPath) - n, "/%s", ScItems[e].Name);
        StartJob(&Sc, SCJ_LIST, NULL, "Opening...");
    } else {
        CHAR what[200];
        _snprintf(what, sizeof(what), "Downloading %s...", ScItems[e].Name);
        StartJob(&Sc, SCJ_GET, ScItems[e].Name, what);
    }
}

static VOID ScClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (ClickBar(&Sc, id, c, x)) { if (!Sc.C.Connected) ScItemCount = 0; ShInvalidateWindow(w); return; }
    if (id >= SC_ROW && id < SC_ROW + 60) {
        ScSel = ScTop + (id - SC_ROW);
        if (Dbl && !Sc.Busy) ScOpen(ScSel);
    } else if (id >= SC_BTN && id < SC_BTN + 6) {
        switch (id - SC_BTN) {
        case 0: ScUp(); break;
        case 1: ScOpen(ScSel); break;
        case 2: {
            WCHAR docs[260];
            if (!ShGetUserFolder(L"Documents", docs, ARRAYSIZE(docs), FALSE)) wcscpy(docs, L"C:\\");
            ShFileDialog(w, FALSE, "Upload a file", docs, NULL, ScUploadChosen, NULL);
            break;
        }
        case 3: ShInputBox(w, "New folder", "A name for the new folder on the server:", "New folder", "Make", NULL, FALSE, ScFolderNamed, NULL); break;
        case 4: {
            static const PCSTR yn[] = { "Delete", "Cancel" };
            CHAR m[260];
            _snprintf(m, sizeof(m), "Delete %s from the server? %s", ScItems[ScSel].Name,
                      ScItems[ScSel].Dir ? "Everything in it is deleted too, and it doesn't go to a Garbage Bin." : "It doesn't go to a Garbage Bin.");
            ShMessageBox(w, "Delete", m, MB_ICON_WARNING, yn, 2, 1, 1, ScDeleteConfirmed, NULL);
            break;
        }
        case 5: StartJob(&Sc, SCJ_LIST, NULL, "Refreshing..."); break;
        }
    }
    ShInvalidateWindow(w);
}

static VOID ScKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (KeyBar(&Sc, k)) { ShInvalidateWindow(w); return; }
    if (!Sc.C.Connected || Sc.Busy) return;
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && ScItemCount) {
        ScSel = CLAMP(ScSel + (k->Code == 0x50 ? 1 : -1), 0, (LONG)ScItemCount - 1);
        if (ScSel < ScTop) ScTop = ScSel;
        if (ScSel >= ScTop + 12) ScTop = ScSel - 11;
    } else if (k->Code == 0x1C) ScOpen(ScSel);
    else if (k->Code == 0x0E && ScPath[0]) ScUp();
    else if (k->Code == 0x3F && !k->E0) StartJob(&Sc, SCJ_LIST, NULL, "Refreshing...");
    ShInvalidateWindow(w);
}

static VOID ScWheel(PSHWINDOW w, LONG Delta)
{
    ScTop = CLAMP(ScTop - Delta * 3, 0, MAX((LONG)ScItemCount - 5, 0));
    ShInvalidateWindow(w);
}

static VOID ScTick(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); TickConn(&Sc); }

/* ================================================================ */
VOID SysAdminInitialize(VOID)
{
    RECT wa = ShWorkArea();
    ScItems = ExAllocatePoolZero(NonPagedPool, sizeof(SC_ITEM) * SC_MAX_ITEMS, 'cnoC');

    InitConn(&Sa, &SysAdminWindow, SaRun);
    SysAdminWindow.Title = "SysAdmin Console";
    SysAdminWindow.Icon = ShIcons.SysAdmin16;
    SysAdminWindow.Rect = MakeRect(wa.left + (wa.right - wa.left - 800) / 2, wa.top + (wa.bottom - wa.top - 560) / 2, 800, 560);
    SysAdminWindow.MinW = 720;
    SysAdminWindow.MinH = 480;
    SysAdminWindow.Paint = SaPaint;
    SysAdminWindow.HitTest = SaHitTest;
    SysAdminWindow.Click = SaClick;
    SysAdminWindow.Key = SaKey;
    SysAdminWindow.Wheel = SaWheel;
    SysAdminWindow.Tick = SaTick;

    InitConn(&Sc, &ServerConnectWindow, ScRun);
    ServerConnectWindow.Title = "Apex Server Connect";
    ServerConnectWindow.Icon = ShIcons.Connect16;
    ServerConnectWindow.Rect = MakeRect(wa.left + (wa.right - wa.left - 780) / 2 + 30, wa.top + (wa.bottom - wa.top - 540) / 2 + 30, 780, 540);
    ServerConnectWindow.MinW = 720;
    ServerConnectWindow.MinH = 420;
    ServerConnectWindow.Paint = ScPaint;
    ServerConnectWindow.HitTest = ScHitTest;
    ServerConnectWindow.Click = ScClick;
    ServerConnectWindow.Key = ScKey;
    ServerConnectWindow.Wheel = ScWheel;
    ServerConnectWindow.Tick = ScTick;
}
