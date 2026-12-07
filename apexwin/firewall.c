/*
 * firewall.c - Control Panel > Apex Firewall (Milestone 38). The firewall itself is in the network
 * stack (kernel/net/firewall.c); this is its window, its settings file and its question:
 *
 *   - Turn Apex Firewall on or off; answer pings or not
 *   - the allowed ports: tick or untick each, "Allow a port..." (8080, 8080/udp), "Remove"
 *   - how many connections it has blocked
 *   - when a program starts listening on a port with no rule: "Apex Firewall has blocked some
 *     features of this program" - Allow access / Keep blocking, remembered either way
 *
 * Saved in C:\ApexOS\FIREWALL.INI (Enabled=, Ping=, Rule=name|port|tcp/udp/any|allow/block).
 */
#include "shell.h"
#include "asp.h"

SHWINDOW FirewallWindow;

enum { FW_ON = EL_FIRST, FW_PING, FW_ADD, FW_REMOVE, FW_ROW = EL_FIRST + 32 };
static ULONG Sel;
static BOOLEAN Loaded;

static VOID Save(VOID)
{
    CHAR b[4096];
    ULONG n = (ULONG)_snprintf(b, sizeof(b), "Enabled=%u\r\nPing=%u\r\n", NetFwEnabled, NetFwAllowPing);
    NET_FW_RULE r;
    for (ULONG i = 0; NetFwGetRule(i, &r) && n < sizeof(b) - 100; i++)
        n += (ULONG)_snprintf(b + n, sizeof(b) - n, "Rule=%s|%u|%s|%s\r\n", r.Name, r.Port, r.Protocol == 6 ? "tcp" : r.Protocol == 17 ? "udp" : "any",
                              r.Allow ? "allow" : "block");
    IoWriteWholeFile(L"C:\\ApexOS\\FIREWALL.INI", b, n);
}

static VOID AddRule(PCSTR Name, USHORT Port, UCHAR Protocol, BOOLEAN Allow)
{
    NET_FW_RULE r;
    memset(&r, 0, sizeof(r));
    strncpy(r.Name, Name, sizeof(r.Name) - 1);
    r.Port = Port;
    r.Protocol = Protocol;
    r.Allow = Allow;
    NetFwSetRule(&r);
}

/* at startup: the saved rules, or the first time ApexOS's own servers' ports (allowed, as Windows does
   for its own services when they're turned on - they only listen when a role is on) */
VOID ShFirewallLoad(VOID)
{
    if (Loaded) return;
    Loaded = TRUE;
    PCHAR d;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\FIREWALL.INI", (PVOID *)&d, &size))) {
        AddRule("Apex Server: web server", 80, 6, TRUE);
        AddRule("Apex Server: file sharing and administration", ASP_PORT, 6, TRUE);
        AddRule("Apex Live chat", 7712, 0, TRUE);
        return;
    }
    for (ULONG i = 0; i < size;) {
        CHAR line[160];
        ULONG n = 0;
        while (i < size && d[i] != '\r' && d[i] != '\n') { if (n + 1 < sizeof(line)) line[n++] = d[i]; i++; }
        while (i < size && (d[i] == '\r' || d[i] == '\n')) i++;
        line[n] = 0;
        if (!_strnicmp(line, "Enabled=", 8)) NetFwEnabled = line[8] != '0';
        else if (!_strnicmp(line, "Ping=", 5)) NetFwAllowPing = line[5] == '1';
        else if (!_strnicmp(line, "Rule=", 5)) {
            PCHAR f[4] = { line + 5, NULL, NULL, NULL };
            for (int k = 1; k < 4; k++) { f[k] = f[k - 1] ? strchr(f[k - 1], '|') : NULL; if (f[k]) *f[k]++ = 0; }
            if (!f[3]) continue;
            ULONG port = 0;
            for (PCSTR p = f[1]; *p >= '0' && *p <= '9'; p++) port = port * 10 + (*p - '0');
            if (!port || port > 65535) continue;
            AddRule(f[0], (USHORT)port, !_stricmp(f[2], "tcp") ? 6 : !_stricmp(f[2], "udp") ? 17 : 0, !_stricmp(f[3], "allow"));
        }
    }
    ExFreePool(d);
}

/* ------------------------------------------------------------ the question */
typedef struct { UCHAR Protocol; USHORT Port; } ASK;
static ASK Asking[4];
static ULONG AskCount;
static BOOLEAN AskOpen;

static VOID AskNext(PVOID Ctx);
static VOID Answer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    ASK a = Asking[0];
    memmove(Asking, Asking + 1, sizeof(ASK) * (ARRAYSIZE(Asking) - 1));
    AskCount--;
    CHAR name[56];
    _snprintf(name, sizeof(name), "Port %u (%s)", a.Port, a.Protocol == 17 ? "UDP" : "TCP");
    AddRule(name, a.Port, a.Protocol, Button == 0);
    Save();
    AskOpen = FALSE;
    if (FirewallWindow.Open) ShInvalidateWindow(&FirewallWindow);
    if (AskCount) AskNext(NULL);
}
static VOID AskNext(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (AskOpen || !AskCount) return;
    AskOpen = TRUE;
    CHAR m[300];
    _snprintf(m, sizeof(m), "Apex Firewall has blocked some features of a program.\n\nIt wants to accept connections from other "
              "computers on %s port %u. Allow it on this network?", Asking[0].Protocol == 17 ? "UDP" : "TCP", Asking[0].Port);
    static PCSTR const b[] = { "Allow access", "Keep blocking" };
    ShMessageBox(NULL, "Apex Firewall", m, MB_ICON_WARNING, b, 2, 0, 1, Answer, NULL);
}
/* ApexOS Server's own roles (the Apex Server Protocol and the web server) are allowed without a
   question, as Windows Server does for its roles: they only listen when a role is turned on */
static BOOLEAN OwnService(UCHAR Protocol, USHORT Port)
{
    return (Protocol == 6 && (Port == ASP_PORT || Port == 80) && ShEditionHas(FEAT_SERVER)) ||
           (Protocol == 6 && Port == RDP_PORT && ShEditionHas(FEAT_ENTERPRISE)) ||   /* Remote Desktop (Milestone 38) */
           (Protocol == 6 && Port == CLASSROOM_PORT && ShEditionHas(FEAT_STUDENT));  /* Classroom (Milestone 39) */
}

/* the network's thread, when something starts listening on a port with no rule */
static VOID Listening(UCHAR Protocol, USHORT Port)
{
    if (OwnService(Protocol, Port)) {
        AddRule(Port == CLASSROOM_PORT ? "Classroom" : Port == RDP_PORT ? "Remote Desktop" : Port == 80 ? "Apex Server: web server" : "Apex Server: file sharing and administration", Port, 6, TRUE);
        Save();
        return;
    }
    for (ULONG i = 0; i < AskCount; i++) if (Asking[i].Port == Port) return;
    if (AskCount >= ARRAYSIZE(Asking)) return;
    Asking[AskCount].Protocol = Protocol;
    Asking[AskCount].Port = Port;
    AskCount++;
    ShRunOnDesktop(AskNext, NULL);
}

/* ------------------------------------------------------------ the window */
static RECT OnRect(RECT c) { return MakeRect(c.left + 20, c.top + 52, 300, 20); }
static RECT PingRect(RECT c) { return MakeRect(c.left + 20, c.top + 80, 300, 20); }
static RECT RowRect(RECT c, ULONG i) { return MakeRect(c.left + 20, c.top + 154 + (LONG)i * 26, c.right - c.left - 40, 24); }
static RECT BtnRect(RECT c, int i) { return MakeRect(c.left + 20 + i * 140, c.bottom - 44, 130, 28); }

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    BOOLEAN dk = ShDarkApps;
    ULONG bg = dk ? RGB(32, 33, 38) : RGB(255, 255, 255), fg = dk ? RGB(236, 238, 242) : RGB(30, 36, 46), dim = dk ? RGB(150, 156, 166) : RGB(110, 118, 130);
    GdiFillRect(s, c, bg);
    /* the state, as a coloured band */
    ULONG band = NetFwEnabled ? RGB(40, 150, 70) : RGB(200, 60, 50);
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 6), band);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 32, NetFwEnabled ? "Apex Firewall is on: connections from other computers are blocked unless allowed below"
                                                                 : "Apex Firewall is off: other computers can reach anything that listens", fg);
    RECT r = OnRect(c);
    ShDrawCheckbox(s, r.left, r.top, NetFwEnabled, w->Hot == FW_ON);
    FontDraw(s, Apxw.FontUi, r.left + 22, r.top + 13, "Turn on Apex Firewall", fg);
    r = PingRect(c);
    ShDrawCheckbox(s, r.left, r.top, NetFwAllowPing, w->Hot == FW_PING);
    FontDraw(s, Apxw.FontUi, r.left + 22, r.top + 13, "Answer pings from other computers", fg);
    CHAR t[96];
    _snprintf(t, sizeof(t), "Blocked since ApexOS 2003 started: %u", NetFwBlocked);
    FontDraw(s, Apxw.FontSmall, c.left + 20, c.top + 116, t, dim);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 142, "Allowed programs and ports (ticked: allowed)", ShColors.Heading);
    NET_FW_RULE rule;
    for (ULONG i = 0; NetFwGetRule(i, &rule) && i < 10; i++) {
        RECT rr = RowRect(c, i);
        ShDrawSelection(s, rr, i == Sel, w->Hot == FW_ROW + (int)i);
        ShDrawCheckbox(s, rr.left + 6, rr.top + 3, rule.Allow, FALSE);
        FontDraw(s, Apxw.FontUi, rr.left + 30, rr.top + 17, rule.Name, fg);
        _snprintf(t, sizeof(t), "%s %u", rule.Protocol == 6 ? "TCP" : rule.Protocol == 17 ? "UDP" : "TCP+UDP", rule.Port);
        FontDraw(s, Apxw.FontSmall, rr.right - 110, rr.top + 16, t, dim);
    }
    ShDrawFlatButton(s, BtnRect(c, 0), "Allow a port...", w->Hot == FW_ADD, w->Pressed == FW_ADD, TRUE);
    ShDrawFlatButton(s, BtnRect(c, 1), "Remove", w->Hot == FW_REMOVE, w->Pressed == FW_REMOVE, NetFwRuleCount() > 0);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = OnRect(c); if (PtInRect(&r, x, y)) return FW_ON;
    r = PingRect(c); if (PtInRect(&r, x, y)) return FW_PING;
    for (ULONG i = 0; i < NetFwRuleCount() && i < 10; i++) { r = RowRect(c, i); if (PtInRect(&r, x, y)) return FW_ROW + (int)i; }
    for (int i = 0; i < 2; i++) { r = BtnRect(c, i); if (PtInRect(&r, x, y)) return FW_ADD + i; }
    return 0;
}

/* "8080", "8080/udp", "Game server 27015/udp" */
static VOID PortAdded(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    PCSTR p = Text;
    ULONG port = 0;
    PCSTR digits = NULL;
    for (PCSTR q = Text; *q; q++) if (*q >= '0' && *q <= '9' && (q == Text || q[-1] == ' ')) { digits = q; }
    if (!digits) { ShErrorBox(&FirewallWindow, "Apex Firewall", "Type a port number, such as 8080 or 27015/udp."); return; }
    for (p = digits; *p >= '0' && *p <= '9'; p++) port = port * 10 + (*p - '0');
    if (!port || port > 65535) { ShErrorBox(&FirewallWindow, "Apex Firewall", "A port is a number from 1 to 65535."); return; }
    UCHAR proto = strstr(p, "udp") || strstr(p, "UDP") ? 17 : strstr(p, "any") ? 0 : 6;
    CHAR name[56];
    ULONG n = (ULONG)(digits - Text);
    while (n && Text[n - 1] == ' ') n--;
    if (n) _snprintf(name, sizeof(name), "%.*s", (int)MIN(n, 50u), Text);
    else _snprintf(name, sizeof(name), "Port %u (%s)", port, proto == 17 ? "UDP" : proto ? "TCP" : "TCP+UDP");
    AddRule(name, (USHORT)port, proto, TRUE);
    Save();
    ShInvalidateWindow(&FirewallWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    NET_FW_RULE r;
    if (id == FW_ON) { NetFwEnabled = !NetFwEnabled; Save(); }
    else if (id == FW_PING) { NetFwAllowPing = !NetFwAllowPing; Save(); }
    else if (id >= FW_ROW && id < FW_ROW + 10) {
        Sel = (ULONG)(id - FW_ROW);
        RECT rr = RowRect(ShClientRect(w), Sel);
        if (x < rr.left + 28 && NetFwGetRule(Sel, &r)) { r.Allow = !r.Allow; NetFwSetRule(&r); Save(); }
    } else if (id == FW_ADD)
        ShInputBox(w, "Allow a port", "The port to let connections in on (for example 8080, or 27015/udp), with a name if you like:", "", "Allow",
                   NULL, FALSE, PortAdded, NULL);
    else if (id == FW_REMOVE && NetFwRemoveRule(Sel)) { if (Sel && Sel >= NetFwRuleCount()) Sel--; Save(); }
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    static ULONG last;
    if (NetFwBlocked != last) { last = NetFwBlocked; ShInvalidateWindow(w); }
}

VOID FirewallInitialize(VOID)
{
    ShFirewallLoad();
    NetFwListenHook = Listening;
    SHWINDOW *w = &FirewallWindow;
    w->Title = "Apex Firewall";
    w->Icon = ShIcons.Shield16 ? ShIcons.Shield16 : ShIcons.CPanel16;
    w->Rect = MakeRect(230, 90, 600 + 2 * FRAME, 480 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->NoDarkFilter = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Tick = Tick;
}
