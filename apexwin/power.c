/*
 * power.c - the battery in the notification area, its flyout, and what ApexOS does when the
 * battery runs low or the lid shuts (Milestone 35, with ACPI from kernel/acpi).
 *
 * The icon shows on a computer with a battery: how full it is, a lightning bolt while it charges,
 * a plug on mains power. Click it for the flyout: the charge, the time left (or to full), the AC
 * state, the battery's make and how worn it is, and the temperature. On battery at 10% a
 * notification says so; at 5% it says it'll shut down; at 3% ApexOS shuts down properly before
 * the battery dies. Shutting the lid puts the computer to sleep.
 */
#include "shell.h"
#include "../kernel/acpi/apxacpi.h"

static APX_POWER_STATUS Ps;
static ULONG SeenEvents = (ULONG)-1;
static int Warned;                          /* 1: low, 2: critical, 3: shutting down */
static int LastLid = -1;

BOOLEAN PwTrayVisible(VOID) { return Ps.Batteries > 0; }
int PwPercent(VOID) { return Ps.Percent; }

/* ------------------------------------------------------------ pictures */
/* a battery on its side, Width wide: filled to Percent; a bolt while charging, a plug on mains power */
VOID PwDrawBattery(PSURFACE s, LONG x, LONG y, LONG Width, ULONG Color, int Percent, BOOLEAN Charging, BOOLEAN Plugged)
{
    LONG h = Width * 9 / 18, nub = MAX(2, Width / 9);
    LONG bw = Width - nub;
    GdiRoundFrame(s, MakeRect(x, y, bw, h), MAX(1, Width / 12), Color);
    GdiFillRect(s, MakeRect(x + bw, y + h / 3, nub, h - 2 * (h / 3)), Color);
    int p = Percent < 0 ? 0 : Percent > 100 ? 100 : Percent;
    ULONG fill = !Charging && !Plugged && p <= 10 ? RGB(230, 50, 40) : !Charging && !Plugged && p <= 25 ? RGB(240, 180, 20) : Color;
    LONG inner = bw - 4, fw = inner * p / 100;
    if (fw > 0) GdiFillRect(s, MakeRect(x + 2, y + 2, fw, h - 4), fill);
    if (Charging) {
        /* a lightning bolt across the middle */
        LONG cx = x + bw / 2, cy = y + h / 2, k = MAX(2, h / 3);
        ULONG bolt = RGB(255, 255, 255), edge = RGB(30, 30, 30);
        for (int pass = 0; pass < 2; pass++) {
            ULONG c = pass ? bolt : edge;
            LONG o = pass ? 0 : 1;
            for (LONG i = 0; i <= k; i++) GdiFillRect(s, MakeRect(cx - i / 2 + o, cy - k + i, MAX(2, k / 2), 1), c);
            for (LONG i = 0; i <= k; i++) GdiFillRect(s, MakeRect(cx - k / 2 + i / 2 - o, cy + i, MAX(2, k / 2), 1), c);
        }
    } else if (Plugged) {
        /* a plug: two prongs and a body, left of the battery */
        LONG px = x - Width / 3, py = y + h / 2;
        GdiFillRect(s, MakeRect(px, py - 1, Width / 6, 3), Color);
        GdiFillRect(s, MakeRect(px - 2, py - 3, 2, 2), Color);
        GdiFillRect(s, MakeRect(px - 2, py + 2, 2, 2), Color);
    }
}

VOID PwDrawTrayIcon(PSURFACE s, LONG x, LONG y, ULONG Color)
{
    PwDrawBattery(s, x, y + 4, 18, Color, Ps.Percent, Ps.Charging, Ps.OnAc == 1);
}

/* ------------------------------------------------------------ the flyout */
#define PF_W 300
#define PF_H 196
#define PF_BRIGHT 58                        /* the brightness row, on a laptop whose firmware offers it */

RECT PwFlyRect(RECT Tray, BOOLEAN Top, LONG ScreenW, LONG TaskbarEdge)
{
    LONG x = MIN(Tray.left + (Tray.right - Tray.left) / 2 - PF_W / 2, ScreenW - PF_W - 8);
    LONG h = PF_H + (AcpiMgrBrightness() >= 0 ? PF_BRIGHT : 0);
    return Top ? MakeRect(x, TaskbarEdge + 6, PF_W, h) : MakeRect(x, TaskbarEdge - h - 6, PF_W, h);
}

/* the brightness row: a sun, the bar, its value */
static RECT BrightBar(RECT r) { return MakeRect(r.left + 50, r.bottom - 34, r.right - r.left - 110, 8); }

int PwFlyHit(RECT r, LONG x, LONG y)
{
    if (AcpiMgrBrightness() < 0) return 0;
    RECT b = InflateRectR(BrightBar(r), 10);
    return PtInRect(&b, x, y) ? 1 : 0;
}

/* a click (or a drag) on the bar: that brightness */
VOID PwFlyClick(RECT r, int Element, LONG x)
{
    if (Element != 1) return;
    RECT b = BrightBar(r);
    LONG pct = CLAMP((x - b.left) * 100 / MAX(1, b.right - b.left), 0, 100);
    AcpiMgrSetBrightness((int)MAX(pct, 5));
}

static VOID Duration(PCHAR Out, ULONG Size, int Minutes)
{
    if (Minutes >= 60) _snprintf(Out, Size, "%d hr %02d min", Minutes / 60, Minutes % 60);
    else _snprintf(Out, Size, "%d min", Minutes);
}

VOID PwFlyPaint(PSURFACE s, RECT r)
{
    for (LONG i = 5; i >= 1; i--)
        GdiRoundRect(s, (RECT){ r.left - i + 2, r.top - i + 3, r.right + i + 2, r.bottom + i + 3 }, i + 4, ARGB(9, 0, 0, 0), ARGB(12, 0, 0, 0));
    GdiGlass(s, Apxw.WallBlur, r, 6, ShColors.MenuGlass, 220);
    RECT pane = InflateRectR(r, -5);
    GdiRoundRect(s, pane, 4, RGB(250, 252, 255), RGB(238, 243, 249));
    GdiRoundFrame(s, pane, 4, ARGB(150, 30, 50, 80));
    ULONG ink = RGB(20, 30, 44), grey = RGB(96, 106, 120);
    CHAR b[160], t[48];
    LONG x = r.left + 18, y = r.top + 20;

    PwDrawBattery(s, x, y, 54, RGB(60, 70, 84), Ps.Percent, Ps.Charging, Ps.OnAc == 1);
    if (Ps.Percent >= 0) _snprintf(b, sizeof(b), "%d%%", Ps.Percent); else strcpy(b, "Battery");
    FontDraw(s, Apxw.FontDisplay ? Apxw.FontDisplay : Apxw.FontUiBold, x + 70, y + 26, b, ink);
    if (Ps.Charging) {
        /* time to full: what's missing over the charge rate */
        if (Ps.RateMw && Ps.FullMwh > Ps.NowMwh) {
            Duration(t, sizeof(t), (int)((Ps.FullMwh - Ps.NowMwh) * 60ull / Ps.RateMw));
            _snprintf(b, sizeof(b), "Charging: %s until full", t);
        } else strcpy(b, "Plugged in, charging");
    } else if (Ps.OnAc == 1) strcpy(b, Ps.Percent >= 95 ? "Fully charged, plugged in" : "Plugged in, not charging");
    else if (Ps.MinutesLeft >= 0) { Duration(t, sizeof(t), Ps.MinutesLeft); _snprintf(b, sizeof(b), "%s remaining", t); }
    else strcpy(b, "On battery");
    y += 64;
    FontDraw(s, Apxw.FontUiBold, x, y, b, ink);
    GdiFillRect(s, MakeRect(r.left + 12, y + 12, r.right - r.left - 24, 1), RGB(214, 222, 232));
    y += 34;
    if (Ps.Model[0] || Ps.Maker[0]) {
        _snprintf(b, sizeof(b), "%s%s%s", Ps.Maker, Ps.Maker[0] && Ps.Model[0] ? " " : "", Ps.Model);
        FontDrawFit(s, Apxw.FontUi, x, y, b, grey, PF_W - 36);
        y += 20;
    }
    if (Ps.DesignMwh && Ps.FullMwh) {
        ULONG wear = (ULONG)(Ps.FullMwh * 100ull / Ps.DesignMwh);
        _snprintf(b, sizeof(b), "Battery health: %u%% of its original capacity", MIN(wear, 100u));
        FontDrawFit(s, Apxw.FontUi, x, y, b, grey, PF_W - 36);
        y += 20;
    }
    int br = AcpiMgrBrightness();
    if (br >= 0) {
        RECT bar = BrightBar(r);
        GdiFillRect(s, MakeRect(r.left + 12, bar.top - 22, r.right - r.left - 24, 1), RGB(214, 222, 232));
        /* a sun */
        LONG cx = r.left + 28, cy = bar.top + 4;
        GdiRoundRect(s, MakeRect(cx - 5, cy - 5, 11, 11), 5, RGB(240, 170, 30), RGB(200, 130, 10));
        for (int i = 0; i < 8; i++) {
            static const signed char dx[8] = { 0, 6, 9, 6, 0, -6, -9, -6 }, dy[8] = { -9, -6, 0, 6, 9, 6, 0, -6 };
            GdiFillRect(s, MakeRect(cx + dx[i] - 1, cy + dy[i] - 1, 2, 2), RGB(220, 150, 20));
        }
        GdiRoundRect(s, bar, 4, RGB(214, 222, 232), RGB(214, 222, 232));
        GdiRoundRect(s, MakeRect(bar.left, bar.top, (bar.right - bar.left) * br / 100, bar.bottom - bar.top), 4, ShColors.Accent, ShColors.Accent);
        LONG kx = bar.left + (bar.right - bar.left) * br / 100;
        GdiRoundRect(s, MakeRect(kx - 7, bar.top - 4, 14, 16), 7, RGB(255, 255, 255), RGB(120, 130, 144));
        _snprintf(b, sizeof(b), "%d%%", br);
        FontDraw(s, Apxw.FontUi, bar.right + 14, bar.top + 9, b, ink);
    }
    if (Ps.TempTenthsC >= 0) {
        _snprintf(b, sizeof(b), "Temperature: %d.%d \xC2\xB0" "C%s", Ps.TempTenthsC / 10, Ps.TempTenthsC % 10,
                  Ps.CriticalTenthsC > 0 && Ps.TempTenthsC + 100 >= Ps.CriticalTenthsC ? " (hot!)" : "");
        FontDraw(s, Apxw.FontUi, x, y, b, grey);
    }
}

/* ------------------------------------------------------------ watching it (the shell asks every second) */
/* returns PW_CHANGED when the icon needs drawing again, PW_LID_SHUT / PW_LID_OPENED when the lid moved */
ULONG PwTick(VOID)
{
    AcpiMgrPowerStatus(&Ps);
    ULONG r = Ps.Events != SeenEvents ? PW_CHANGED : 0;
    SeenEvents = Ps.Events;
    if (Ps.LidOpen >= 0 && LastLid >= 0 && Ps.LidOpen != LastLid) r |= Ps.LidOpen ? PW_LID_OPENED : PW_LID_SHUT;
    LastLid = Ps.LidOpen;
    if (!Ps.Batteries) return r;

    /* running low: tell, then shut down properly before the battery gives out */
    if (Ps.OnAc != 1 && !Ps.Charging && Ps.Percent >= 0) {
        if (Ps.Percent <= 3 && Warned < 3) {
            Warned = 3;
            DbgPrint("Power: the battery is at %d%%: shutting down\n", Ps.Percent);
            ShNotify("Battery critically low", "ApexOS 2003 is shutting down to keep your work from being lost.");
            ShExitWindows(FALSE);
        } else if ((Ps.Percent <= 5 || Ps.Critical) && Warned < 2) {
            Warned = 2;
            ShNotify("Your battery is almost empty", "Plug your computer in now. At 3% ApexOS 2003 shuts down by itself.");
        } else if (Ps.Percent <= 10 && Warned < 1) {
            Warned = 1;
            ShNotify("Your battery is running low", "Plug your computer in, or save your work.");
        }
    } else if (Ps.OnAc == 1 || Ps.Charging) Warned = 0;
    return r;
}

/* the brightness keys changed the screen's brightness: say how bright it is now (Milestone 35) */
VOID PwBrightnessChanged(VOID)
{
    static ULONG seen = (ULONG)-1;
    ULONG e = AcpiMgrBrightnessEvents();
    if (e == seen) return;
    BOOLEAN first = seen == (ULONG)-1;
    seen = e;
    int b = AcpiMgrBrightness();
    if (first || b < 0) return;
    CHAR t[32];
    _snprintf(t, sizeof(t), "Brightness %d%%", b);
    ShShowOsd(t);
}
