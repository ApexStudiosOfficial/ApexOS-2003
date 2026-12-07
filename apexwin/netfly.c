/*
 * netfly.c - the network chooser above the notification area (Milestone 25), like Windows 7's:
 * what this computer is connected to, the wired connection, and the wireless networks in range
 * with their signal and whether they need a key. Pick one and press Connect; a network with a
 * key asks for it (hidden as it's typed), and "Connect automatically" saves it (the key derived
 * from the password, never the password: kernel/net/wlan.c).
 *
 * The shell owns the flyout (where it is, opening and closing it); this file draws it and
 * answers its clicks. Also in Control Panel as "Connect to a Network".
 */
#include "shell.h"

extern SHWINDOW NetworkWindow;

#define NF_W      300
#define NF_ROW    30
#define NF_ROWS   7

static WLAN_NETWORK Nets[24];
static ULONG NetCount;
static WLAN_STATUS Ws;
static ULONG SeenGen = (ULONG)-1, SeenNetGen = (ULONG)-1;
static int Sel = -1;                         /* the network row picked */
static BOOLEAN AutoConnect = TRUE;
static CHAR Pending[33];                     /* waiting for its key */

enum { NF_NONE, NF_ROW0 = 10, NF_CONNECT = 40, NF_AUTO, NF_SETTINGS, NF_DISCONNECT };

static ULONG RowsShown(VOID) { return MIN(NetCount, (ULONG)NF_ROWS); }

/* signal bars: five, as many lit as the signal is strong */
static VOID Bars(PSURFACE s, LONG x, LONG y, LONG Rssi, ULONG On, ULONG Off)
{
    int lit = Rssi >= -55 ? 5 : Rssi >= -65 ? 4 : Rssi >= -72 ? 3 : Rssi > -81 ? 2 : 1;
    for (int i = 0; i < 5; i++) {
        LONG h = 3 + i * 3;
        GdiFillRect(s, MakeRect(x + i * 4, y + 15 - h, 3, h), i < lit ? On : Off);
    }
}

static VOID Refresh(VOID)
{
    WlanQueryStatus(&Ws);
    NetCount = WlanGetNetworks(Nets, ARRAYSIZE(Nets));
    if (Sel >= (int)NetCount) Sel = -1;
    SeenGen = WlanGeneration;
}

/* the flyout opens: look again */
VOID NfOpened(VOID)
{
    Refresh();
    WlanScan();
}

/* anything new to show? */
BOOLEAN NfChanged(VOID)
{
    if (WlanGeneration == SeenGen && NetGeneration == SeenNetGen) return FALSE;
    SeenNetGen = NetGeneration;
    WLAN_STATE was = Ws.State;
    Refresh();
    if (Pending[0] && was != Ws.State && Ws.State == WLAN_DISCONNECTED && Ws.LastError) {
        CHAR t[200];
        _snprintf(t, sizeof(t), "ApexOS 2003 couldn't connect to \"%s\".\n\n%s", Pending, Ws.Message[0] ? Ws.Message : "");
        Pending[0] = 0;
        ShErrorBox(NULL, "Connect to a Network", t);
    }
    if (Ws.State == WLAN_CONNECTED) Pending[0] = 0;
    return TRUE;
}

static BOOLEAN Wired(NET_CONFIG *c) { NetQueryConfig(c); return c->Present; }

RECT NfRect(RECT Tray, BOOLEAN Top, LONG ScreenW, LONG TaskbarEdge)
{
    NET_CONFIG c;
    BOOLEAN wired = Wired(&c);
    LONG h = 86 + (Ws.State != WLAN_NO_ADAPTER ? (LONG)MAX(RowsShown(), 1u) * NF_ROW + 76 : 46) + (wired ? 52 : 0);
    LONG x = MIN((Tray.left + Tray.right) / 2 - NF_W / 2, ScreenW - NF_W - 8);
    return Top ? MakeRect(x, TaskbarEdge + 6, NF_W, h) : MakeRect(x, TaskbarEdge - h - 6, NF_W, h);
}

static LONG ListTop(RECT r) { NET_CONFIG c; return r.top + 74 + (Wired(&c) ? 52 : 0); }
static RECT RowRect(RECT r, ULONG i) { return MakeRect(r.left + 10, ListTop(r) + (LONG)i * NF_ROW, r.right - r.left - 20, NF_ROW - 2); }
static RECT ButtonRect(RECT r) { LONG y = ListTop(r) + (LONG)MAX(RowsShown(), 1u) * NF_ROW + 8; return MakeRect(r.right - 104, y, 90, 24); }
static RECT AutoRect(RECT r) { RECT b = ButtonRect(r); return MakeRect(r.left + 14, b.top + 4, 170, 16); }
static RECT SettingsRect(RECT r) { return MakeRect(r.left + 14, r.bottom - 30, 160, 18); }

int NfHit(RECT r, LONG x, LONG y)
{
    RECT b = SettingsRect(r);
    if (PtInRect(&b, x, y)) return NF_SETTINGS;
    if (Ws.State == WLAN_NO_ADAPTER) return NF_NONE;
    for (ULONG i = 0; i < RowsShown(); i++) { b = RowRect(r, i); if (PtInRect(&b, x, y)) return NF_ROW0 + (int)i; }
    if (Sel >= 0) {
        b = ButtonRect(r);
        if (PtInRect(&b, x, y)) return Ws.State == WLAN_CONNECTED && !strcmp(Ws.Ssid, Nets[Sel].Ssid) ? NF_DISCONNECT : NF_CONNECT;
        b = AutoRect(r);
        if (PtInRect(&b, x, y)) return NF_AUTO;
    }
    return NF_NONE;
}

/* the key was typed */
static VOID KeyEntered(PVOID Context, PCSTR Text, BOOLEAN Hide)
{
    UNREFERENCED_PARAMETER(Context); UNREFERENCED_PARAMETER(Hide);
    if (!Text) { Pending[0] = 0; return; }
    ULONG l = (ULONG)strlen(Text);
    if (l < 8 || l > 63) {
        ShErrorBox(NULL, "Connect to a Network", "A WPA2 network security key is 8 to 63 characters long.");
        Pending[0] = 0;
        return;
    }
    WlanConnect(Pending, Text, AutoConnect);
}

/* why a network can't be joined */
static VOID Explain(const WLAN_NETWORK *n)
{
    CHAR t[300];
    _snprintf(t, sizeof(t), "ApexOS 2003 can't connect to \"%s\" yet: it uses a kind of security (WEP, WPA3 or Enterprise) that ApexOS 2003 doesn't "
              "support. ApexOS 2003 connects to open and WPA2-Personal networks.", n->Ssid);
    ShErrorBox(NULL, "Connect to a Network", t);
}

VOID NfClick(RECT r, int El)
{
    UNREFERENCED_PARAMETER(r);
    if (El == NF_SETTINGS) { ShOpenWindow(&NetworkWindow); ShBringToFront(&NetworkWindow); return; }
    if (El >= NF_ROW0 && El < NF_ROW0 + NF_ROWS) { Sel = El - NF_ROW0; return; }
    if (El == NF_AUTO) { AutoConnect = !AutoConnect; return; }
    if (El == NF_DISCONNECT) { WlanDisconnect(); return; }
    if (El != NF_CONNECT || Sel < 0 || Sel >= (int)NetCount) return;
    WLAN_NETWORK *n = &Nets[Sel];
    if (n->Security == WLAN_SEC_WEP || n->Security == WLAN_SEC_WPA3 || n->Security == WLAN_SEC_ENTERPRISE) { Explain(n); return; }
    strcpy(Pending, n->Ssid);
    if (n->Security == WLAN_SEC_OPEN || WlanHasProfile(n->Ssid)) {
        NTSTATUS st = WlanConnect(n->Ssid, NULL, AutoConnect);
        if (st == STATUS_NOT_FOUND) {
            CHAR t[96];
            _snprintf(t, sizeof(t), "\"%s\" isn't in range anymore.", n->Ssid);
            ShErrorBox(NULL, "Connect to a Network", t);
            Pending[0] = 0;
            return;
        }
        if (st != STATUS_WRONG_PASSWORD) return;               /* joining with the saved key */
    }
    CHAR prompt[96];
    _snprintf(prompt, sizeof(prompt), "Type the network security key for \"%s\":", n->Ssid);
    ShInputBox(NULL, "Connect to a Network", prompt, "", "OK", "Hide characters", TRUE, KeyEntered, NULL);
}

BOOLEAN NfKey(PKEY_EVENT k)
{
    if (!NetCount) return FALSE;
    if (k->Code == 0x48 && k->E0) { Sel = Sel <= 0 ? 0 : Sel - 1; return TRUE; }                      /* up */
    if (k->Code == 0x50 && k->E0) { Sel = MIN(Sel + 1, (int)RowsShown() - 1); return TRUE; }          /* down */
    if (k->Code == 0x1C && Sel >= 0) { NfClick(MakeRect(0, 0, 0, 0), NF_CONNECT); return TRUE; }      /* Enter */
    return FALSE;
}

/* the notification area: the screen with a cable, or the bars on Wi-Fi */
BOOLEAN NfTrayVisible(VOID)
{
    WLAN_STATUS w;
    WlanQueryStatus(&w);
    return w.State != WLAN_NO_ADAPTER;
}

VOID NfDrawTrayIcon(PSURFACE s, LONG x, LONG y, ULONG Color)
{
    WLAN_STATUS w;
    NET_CONFIG c;
    WlanQueryStatus(&w);
    NetQueryConfig(&c);
    if (w.State == WLAN_CONNECTED && (c.Wireless || !c.LinkUp)) {
        Bars(s, x - 1, y, w.Bars >= 5 ? -50 : w.Bars == 4 ? -60 : w.Bars == 3 ? -70 : w.Bars == 2 ? -78 : -85, Color, ARGB(80, 128, 128, 128));
        return;
    }
    if (c.Present) { ShDrawNetworkTray(s, x, y, Color); return; }
    Bars(s, x - 1, y, -100, ARGB(90, 128, 128, 128), ARGB(90, 128, 128, 128));       /* Wi-Fi, not connected */
    GdiFillRect(s, MakeRect(x + 12, y + 9, 5, 5), RGB(230, 170, 20));
}

VOID NfPaint(PSURFACE s, RECT r)
{
    for (LONG i = 5; i >= 1; i--)
        GdiRoundRect(s, (RECT){ r.left - i + 2, r.top - i + 3, r.right + i + 2, r.bottom + i + 3 }, i + 4, ARGB(9, 0, 0, 0), ARGB(12, 0, 0, 0));
    if (Apxw.WallBlur) GdiGlass(s, Apxw.WallBlur, r, 6, ShColors.MenuGlass, 220);
    RECT pane = InflateRectR(r, -5);
    GdiRoundRect(s, pane, 4, RGB(250, 252, 255), RGB(238, 243, 249));
    GdiRoundFrame(s, pane, 4, ARGB(150, 30, 50, 80));
    ULONG ink = RGB(20, 30, 44), grey = RGB(96, 106, 120), head = RGB(30, 60, 120);
    LONG x = r.left + 16, y = r.top + 24;
    NET_CONFIG c;
    BOOLEAN wired = Wired(&c);

    /* what this computer is connected to */
    FontDraw(s, Apxw.FontUi, x, y, "Currently connected to:", grey);
    y += 22;
    BOOLEAN online = c.Configured;
    PCSTR what = Ws.State == WLAN_CONNECTED && c.Wireless ? Ws.Ssid : c.Configured ? "Network" : "Not connected";
    FontDrawFit(s, Apxw.FontUiBold, x + 26, y, what, ink, NF_W - 60);
    if (Ws.State == WLAN_CONNECTED && c.Wireless) Bars(s, x, y - 14, -50, head, RGB(200, 206, 216));
    else ShDrawNetworkTray(s, x, y - 14, head);
    FontDraw(s, Apxw.FontSmall, x + 26, y + 16, online ? (c.Gateway ? "Internet access" : "No network access") : "", grey);
    y += 30;

    if (wired) {
        GdiFillRect(s, MakeRect(r.left + 12, y - 8, NF_W - 24, 1), RGB(214, 222, 232));
        FontDraw(s, Apxw.FontUiBold, x, y + 10, "Local Area Connection", head);
        PCSTR st = !c.LinkUp && !c.Wireless ? "Network cable unplugged" : c.Wireless ? "Wi-Fi has the connection" :
                   c.Configured ? "Connected" : "Getting an address...";
        FontDraw(s, Apxw.FontSmall, x, y + 28, st, grey);
        y += 52;
    }

    GdiFillRect(s, MakeRect(r.left + 12, y - 8, NF_W - 24, 1), RGB(214, 222, 232));
    FontDraw(s, Apxw.FontUiBold, x, y + 10, "Wireless Network Connection", head);
    if (Ws.State == WLAN_NO_ADAPTER) {
        FontDrawFit(s, Apxw.FontSmall, x, y + 30, Ws.HardwareNote[0] ? Ws.HardwareNote : "No wireless adapter was found.", grey, NF_W - 32);
        if (!Ws.HardwareNote[0]) FontDraw(s, Apxw.FontSmall, x, y + 46, "Start with F8 > simulated Wi-Fi to try it in a VM.", grey);
    } else {
        if (!NetCount) FontDraw(s, Apxw.FontUi, x + 4, ListTop(r) + 18, Ws.State == WLAN_SCANNING ? "Searching for networks..." : "No wireless networks are in range.", grey);
        for (ULONG i = 0; i < RowsShown(); i++) {
            RECT rr = RowRect(r, i);
            WLAN_NETWORK *n = &Nets[i];
            BOOLEAN connected = Ws.State == WLAN_CONNECTED && !strcmp(Ws.Ssid, n->Ssid);
            BOOLEAN busy = (Ws.State == WLAN_ASSOCIATING || Ws.State == WLAN_AUTHENTICATING) && !strcmp(Ws.Ssid, n->Ssid);
            ShDrawSelection(s, rr, (int)i == Sel, FALSE);
            FontDrawFit(s, Apxw.FontUi, rr.left + 8, rr.top + 14, n->Ssid, ink, NF_W - 120);
            PCSTR sub = connected ? "Connected" : busy ? (Ws.State == WLAN_AUTHENTICATING ? "Checking the security key..." : "Connecting...")
                                  : n->Security == WLAN_SEC_OPEN ? "Open" : WlanSecurityNames[n->Security % 5];
            FontDraw(s, Apxw.FontSmall, rr.left + 8, rr.top + 26, sub, connected ? RGB(20, 120, 40) : grey);
            if (n->Security != WLAN_SEC_OPEN) {                         /* a padlock */
                GdiRoundFrame(s, MakeRect(rr.right - 46, rr.top + 6, 6, 6), 3, grey);
                GdiFillRect(s, MakeRect(rr.right - 47, rr.top + 10, 8, 6), grey);
            }
            Bars(s, rr.right - 28, rr.top + 6, n->Rssi, head, RGB(200, 206, 216));
        }
        if (Sel >= 0 && Sel < (int)NetCount) {
            BOOLEAN connected = Ws.State == WLAN_CONNECTED && !strcmp(Ws.Ssid, Nets[Sel].Ssid);
            if (!connected) {
                RECT a = AutoRect(r);
                ShDrawCheckbox(s, a.left, a.top, AutoConnect, FALSE);
                FontDraw(s, Apxw.FontSmall, a.left + 20, a.top + 12, "Connect automatically", ink);
            }
            ShDrawButton(s, ButtonRect(r), connected ? "Disconnect" : "Connect", FALSE, FALSE);
        }
    }
    RECT st = SettingsRect(r);
    FontDraw(s, Apxw.FontUi, st.left, st.top + 13, "Open Network settings", RGB(0, 102, 204));
}
