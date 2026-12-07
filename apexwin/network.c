/*
 * network.c - the Network settings page (ncpa.cpl): the adapter, whether
 * it's connected, the address DHCP gave this computer, and buttons to renew
 * it and test the connection. Also draws the network icon in the taskbar.
 */
#include "shell.h"

SHWINDOW NetworkWindow;

enum { NW_RENEW = EL_FIRST, NW_TEST, NW_BROWSER };

static volatile BOOLEAN Busy;
static CHAR Result[200];
static ULONG ResultColor;
static ULONG SeenGen = (ULONG)-1;

/* ------------------------------------------------------------ the taskbar icon */
VOID ShDrawNetworkTray(PSURFACE s, LONG x, LONG y, ULONG Color)
{
    NET_CONFIG c;
    NetQueryConfig(&c);
    /* a little monitor with a cable */
    GdiFillRect(s, MakeRect(x + 1, y + 1, 14, 1), Color);
    GdiFillRect(s, MakeRect(x + 1, y + 10, 14, 1), Color);
    GdiFillRect(s, MakeRect(x + 1, y + 1, 1, 10), Color);
    GdiFillRect(s, MakeRect(x + 14, y + 1, 1, 10), Color);
    GdiFillRect(s, MakeRect(x + 3, y + 3, 10, 6), c.Configured ? ARGB(200, 90, 180, 255) : ARGB(110, 160, 160, 160));
    GdiFillRect(s, MakeRect(x + 7, y + 11, 2, 2), Color);
    GdiFillRect(s, MakeRect(x + 4, y + 13, 8, 1), Color);
    if (!c.LinkUp) {
        for (LONG d = 0; d < 2; d++) {
            GdiLine(s, x + 9 + d, y + 9, x + 14 + d, y + 14, RGB(220, 50, 40));
            GdiLine(s, x + 14 + d, y + 9, x + 9 + d, y + 14, RGB(220, 50, 40));
        }
    } else if (!c.Configured) {
        GdiRoundRect(s, MakeRect(x + 9, y + 8, 7, 7), 3, RGB(240, 190, 30), RGB(220, 160, 20));
        GdiFillRect(s, MakeRect(x + 12, y + 9, 1, 3), RGB(40, 30, 0));
        GdiFillRect(s, MakeRect(x + 12, y + 13, 1, 1), RGB(40, 30, 0));
    }
}

/* ------------------------------------------------------------ the tests (on a worker thread) */
static VOID TestThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NET_CONFIG c;
    NetQueryConfig(&c);
    if (!c.Configured) {
        strcpy(Result, "This computer doesn't have a network address. Try Renew address.");
        ResultColor = RGB(190, 60, 40);
        Busy = FALSE;
        PsTerminateSystemThread(STATUS_SUCCESS);
    }
    ULONG a = 0, rtt = 0;
    UCHAR ttl;
    NTSTATUS st = NetResolve("www.example.com", &a, 5000);
    if (!NT_SUCCESS(st)) {
        strcpy(Result, "Names can't be looked up (DNS isn't answering).");
        ResultColor = RGB(190, 60, 40);
    } else {
        /* a TCP connection to port 80 proves more than a ping (some networks block ping) */
        PNET_SOCKET sk;
        ULONGLONG t0 = KeQueryTickCount();
        st = NetTcpConnect(a, 80, 6000, &sk);
        if (NT_SUCCESS(st)) {
            rtt = (ULONG)(KeQueryTickCount() - t0);
            NetTcpClose(sk);
            _snprintf(Result, sizeof(Result), "Connected to the Internet. example.com answered in %u ms.", rtt);
            ResultColor = RGB(30, 130, 60);
        } else if (NT_SUCCESS(NetPing(c.Gateway, 1, 2000, &rtt, &ttl))) {
            strcpy(Result, "The router answers, but the Internet can't be reached.");
            ResultColor = RGB(190, 120, 20);
        } else {
            strcpy(Result, "The Internet can't be reached.");
            ResultColor = RGB(190, 60, 40);
        }
    }
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID RenewThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NTSTATUS st = NetRenew();
    NET_CONFIG c;
    NetQueryConfig(&c);
    if (NT_SUCCESS(st) && c.Configured) {
        CHAR ip[16];
        NetFormatAddress(c.Address, ip);
        _snprintf(Result, sizeof(Result), "Renewed: this computer is %s.", ip);
        ResultColor = RGB(30, 130, 60);
    } else {
        strcpy(Result, "No DHCP server answered. Check the network cable (in VirtualBox: the adapter is attached to NAT).");
        ResultColor = RGB(190, 60, 40);
    }
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID Run(PKSTART_ROUTINE Fn, PCSTR What)
{
    if (Busy) return;
    Busy = TRUE;
    strcpy(Result, What);
    ResultColor = RGB(80, 86, 96);
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, Fn, NULL, 9, "NetTest"))) Busy = FALSE;
    ShInvalidateWindow(&NetworkWindow);
}

/* ------------------------------------------------------------ the window */
static RECT BtnRect(RECT c, int id)
{
    LONG y = c.bottom - 46;
    switch (id) {
    case NW_RENEW: return MakeRect(c.left + 20, y, 130, 30);
    case NW_TEST: return MakeRect(c.left + 160, y, 130, 30);
    case NW_BROWSER: return MakeRect(c.right - 170, y, 150, 30);
    }
    return MakeRect(0, 0, 0, 0);
}

static VOID Row(PSURFACE s, LONG x, LONG *y, PCSTR Label, PCSTR Value)
{
    FontDraw(s, Apxw.FontUi, x, *y, Label, RGB(90, 96, 108));
    FontDraw(s, Apxw.FontUi, x + 170, *y, Value, RGB(20, 24, 32));
    *y += 22;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(250, 251, 253));
    NET_CONFIG n;
    NetQueryConfig(&n);
    SeenGen = NetGeneration;
    if (ShIcons.Network) GdiDrawImage(s, ShIcons.Network, c.left + 20, c.top + 18, 255);
    FontDraw(s, Apxw.FontDisplay, c.left + 82, c.top + 40, "Network", ShColors.Heading);
    PCSTR state = !n.Present ? "No network adapter was found" : !n.LinkUp ? "Network cable unplugged" :
                  !n.Configured ? "Connected, but no address yet (waiting for DHCP)" : "Connected";
    ShDrawStatusDot(s, c.left + 84, c.top + 56, !n.Present || !n.LinkUp ? RGB(210, 60, 50) : !n.Configured ? RGB(230, 170, 30) : RGB(40, 170, 80));
    FontDraw(s, Apxw.FontUi, c.left + 100, c.top + 64, state, RGB(50, 56, 66));
    GdiFillRect(s, MakeRect(c.left + 20, c.top + 84, c.right - c.left - 40, 1), RGB(222, 226, 232));

    LONG x = c.left + 24, y = c.top + 110;
    CHAR t[96], a[16], b[16];
    if (n.Present) {
        Row(s, x, &y, "Adapter", n.AdapterName);
        _snprintf(t, sizeof(t), "%02X-%02X-%02X-%02X-%02X-%02X", n.Mac[0], n.Mac[1], n.Mac[2], n.Mac[3], n.Mac[4], n.Mac[5]);
        Row(s, x, &y, "Physical address", t);
        if (n.Configured) {
            NetFormatAddress(n.Address, a);
            Row(s, x, &y, "IPv4 address", a);
            NetFormatAddress(n.Mask, a);
            Row(s, x, &y, "Subnet mask", a);
            NetFormatAddress(n.Gateway, a);
            Row(s, x, &y, "Default gateway", a);
            NetFormatAddress(n.Dns[0], a);
            if (n.Dns[1]) { NetFormatAddress(n.Dns[1], b); _snprintf(t, sizeof(t), "%s, %s", a, b); } else strcpy(t, a);
            Row(s, x, &y, "DNS servers", t);
            NetFormatAddress(n.DhcpServer, a);
            ULONG mins = (ULONG)((KeQueryTickCount() - n.LeaseObtained) / 60000);
            if (n.LeaseSeconds >= 30u * 86400) _snprintf(t, sizeof(t), "%s (lease doesn't expire, obtained %u min ago)", a, mins);
            else if (n.LeaseSeconds >= 7200) _snprintf(t, sizeof(t), "%s (lease %u hours, obtained %u min ago)", a, n.LeaseSeconds / 3600, mins);
            else _snprintf(t, sizeof(t), "%s (lease %u min, obtained %u min ago)", a, n.LeaseSeconds / 60, mins);
            Row(s, x, &y, "DHCP server", t);
        } else {
            Row(s, x, &y, "IPv4 address", "(none)");
        }
        CHAR sb[32], rb[32];
        ShFormatSize(sb, sizeof(sb), n.TxBytes);
        ShFormatSize(rb, sizeof(rb), n.RxBytes);
        _snprintf(t, sizeof(t), "%u packets (%s) sent, %u (%s) received", n.TxPackets, sb, n.RxPackets, rb);
        Row(s, x, &y, "Activity", t);
    } else {
        FontDraw(s, Apxw.FontUi, x, y, "ApexOS 2003 works with these network adapters:", RGB(40, 44, 52)); y += 24;
        FontDraw(s, Apxw.FontUi, x + 12, y, "AMD PCnet-PCI II / PCnet-FAST III (VirtualBox's default)", RGB(40, 44, 52)); y += 20;
        FontDraw(s, Apxw.FontUi, x + 12, y, "Intel PRO/1000 MT Desktop (82540EM) and friends", RGB(40, 44, 52)); y += 20;
        FontDraw(s, Apxw.FontUi, x + 12, y, "Realtek RTL8029 (NE2000)", RGB(40, 44, 52)); y += 30;
        FontDraw(s, Apxw.FontUi, x, y, "In VirtualBox: Settings, Network, Adapter 1, Enable, Attached to NAT.", RGB(90, 96, 108)); y += 22;
    }
    y += 8;
    FontDrawFit(s, Apxw.FontSmall, x, y, "Wi-Fi: virtual machines get a wired adapter. If your computer uses Wi-Fi, ApexOS 2003 shares it through that.", RGB(110, 116, 128), c.right - x - 20);
    y += 26;
    if (Result[0]) FontDrawFit(s, Apxw.FontUi, x, c.bottom - 62, Result, ResultColor, c.right - x - 20);
    ShDrawButton(s, BtnRect(c, NW_RENEW), Busy ? "Working..." : "Renew address", w->Hot == NW_RENEW, w->Pressed == NW_RENEW);
    ShDrawButton(s, BtnRect(c, NW_TEST), "Test connection", w->Hot == NW_TEST, w->Pressed == NW_TEST);
    ShDrawButton(s, BtnRect(c, NW_BROWSER), "Open Apex Thundershock", w->Hot == NW_BROWSER, w->Pressed == NW_BROWSER);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int id = NW_RENEW; id <= NW_BROWSER; id++) { RECT r = BtnRect(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    switch (id) {
    case NW_RENEW: Run(RenewThread, "Asking the DHCP server for an address..."); break;
    case NW_TEST: Run(TestThread, "Testing the connection..."); break;
    case NW_BROWSER: ShLaunch("iexplore.exe"); break;
    }
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    static BOOLEAN wasBusy;
    if (SeenGen != NetGeneration || wasBusy != Busy) { wasBusy = Busy; ShInvalidateWindow(w); }
    static ULONGLONG last;
    if (KeQueryTickCount() - last > 2000) { last = KeQueryTickCount(); ShInvalidateWindow(w); }   /* the counters */
}

VOID NetworkInitialize(VOID)
{
    SHWINDOW *w = &NetworkWindow;
    w->Title = "Network";
    w->Icon = ShIcons.Network16;
    w->Rect = MakeRect(200, 110, 620 + 2 * FRAME, 470 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Tick = Tick;
}
