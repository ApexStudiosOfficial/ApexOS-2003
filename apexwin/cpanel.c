/*
 * cpanel.c - Control Panel, as Apex97 had it: a plain white window with every applet as a large icon
 * and its name underneath, in rows. Click one to pick it (its description shows in the status bar),
 * double-click it or press Enter to open it; the arrow keys move between them, and typing a letter
 * jumps to the next applet starting with it. Each applet is a window of its own.
 *
 * ApexOS 2003: XP's Category View first - the blue task pane down the left ("Switch to Classic View",
 * See Also) and "Pick a category" on the right; a category lists its Control Panel icons. Classic View
 * is the icons above, beside the same task pane.
 */
#include "shell.h"
#include "asp.h"

#define CELL_W  92
#define CELL_H  80
#define STATUS_H 22

SHWINDOW ControlPanelWindow;

typedef struct _CPL_APPLET {
    PCSTR Name;
    PCSTR Description;
    PAPXIMAGE *Icon;
    PSHWINDOW Window;           /* opened with ShOpenWindow, or ... */
    VOID (*Open)(VOID);         /* ... this */
    int Feature;                /* FEAT_* this edition needs, or -1 */
} CPL_APPLET;

static VOID OpenSystem(VOID) { ShOpenWindow(&SysCheckWindow); }
static VOID OpenFolderOptions(VOID) { ExplorerFolderOptions(); }
static VOID OpenFonts(VOID) { FontsFolderOpen(); }

static VOID OpenDisplay(VOID) { DisplayOpenAt(0); }

/* Apex99: in alphabetical order, as Windows 2000's; the looks are in Display and Desktop Themes (Apex97's) */
static const CPL_APPLET Applets[] = {
    { "Add/Remove Hardware", "Add, remove and troubleshoot hardware", &ShIcons.Hardware, &AddHardwareWindow, NULL, -1 },
    { "Add/Remove Programs", "Change or remove the programs you've installed", &ShIcons.Setup, &AppWizWindow, NULL, -1 },
    { "Administrative Tools", "Disk Management, Event Viewer, network tests, maintenance", &ShIcons.Admin, &AdminToolsWindow, NULL, FEAT_ADMIN_TOOLS },
    { "Apex Security", "Antivirus: scans, real-time protection and quarantine", &ShIcons.Security, &SecurityWindow, NULL, -1 },
    { "Apex Firewall", "Which programs may be reached from the network", &ShIcons.Shield, &FirewallWindow, NULL, -1 },
    { "Security Center", "The firewall, Automatic Updates and virus protection at a glance", &ShIcons.Shield, &SecurityCenterWindow, NULL, -1 },
    { "Automatic Updates", "Apex Update: keep ApexOS 2003 up to date", &ShIcons.Network, &ApexUpdateWindow, NULL, -1 },
    { "Date/Time", "The date, the time and the time zone", &ShIcons.Clock, &DateTimeWindow, NULL, -1 },
    { "Desktop Themes", "Wallpaper, colors and sounds that go together", &ShIcons.Themes, &DesktopThemesWindow, NULL, -1 },
    { "Display", "Wallpaper, screen saver, colors and screen area", &ShIcons.Display, NULL, OpenDisplay, -1 },
    { "Folder Options", "Hidden files, protected system files and the title bar's path", &ShIcons.FolderOpt, NULL, OpenFolderOptions, -1 },
    { "Fonts", "The fonts on this computer: OpenType, TrueType and the desktop's own", &ShIcons.Fonts, NULL, OpenFonts, -1 },
    { "Game Controllers", "Joysticks and gamepads, and testing them", &ShIcons.GameCtl, &GameCtlWindow, NULL, -1 },
    { "Keyboard", "Character repeat and the cursor blink rate", &ShIcons.Keyboard, &KeyboardPropsWindow, NULL, -1 },
    { "Log On Screen", "The Welcome screen or the Log On box", &ShIcons.Users, &LogonStyleWindow, NULL, -1 },
    { "Mouse", "Pointer speed, precision, buttons and double-click", &ShIcons.Mouse, &MousePropsWindow, NULL, -1 },
    { "Network and Dial-up Connections", "Your connection, IP address and adapter", &ShIcons.Network, &NetworkWindow, NULL, -1 },
    { "Printers", "Printers, the PDF printer and network printers", &ShIcons.Printer, &PrintersWindow, NULL, -1 },
    { "Server Manager", "Roles: file sharing, the web server and remote administration", &ShIcons.Server, &ServerManagerWindow, NULL, FEAT_SERVER },
    { "Sounds and Multimedia", "Sound schemes, event sounds and volume", &ShIcons.Speaker, &SoundsWindow, NULL, -1 },
    { "System", "Your computer's hardware and status", &ShIcons.System, NULL, OpenSystem, -1 },
    { "System Restore", "Undo system changes with a restore point", &ShIcons.CPanel, &SystemRestoreWindow, NULL, -1 },
    { "Taskbar and Start Menu", "Auto-hide, location, the clock and the Start menu", &ShIcons.Taskbar, &TaskbarPropsWindow, NULL, -1 },
    { "User Accounts", "Accounts, passwords and pictures", &ShIcons.Users, &UserAccountsWindow, NULL, -1 },
    { "Accessibility Options", "Magnifier, the On-Screen Keyboard, high contrast", &ShIcons.Ease, &EaseWindow, NULL, -1 },
};

/* XP's categories, and the applets in each (by name) */
#define PANE_W 214
static BOOLEAN ClassicView;
static int Category = -1;                   /* -1: "Pick a category" */
static const struct { PCSTR Name; PAPXIMAGE *Icon; PCSTR Applets[6]; } Cats[] = {
    { "Appearance and Themes", &ShIcons.Themes, { "Display", "Desktop Themes", "Taskbar and Start Menu", "Folder Options", "Fonts" } },
    { "Network and Internet Connections", &ShIcons.Network, { "Network and Dial-up Connections" } },
    { "Add or Remove Programs", &ShIcons.Setup, { "Add/Remove Programs" } },
    { "Sounds, Speech, and Audio Devices", &ShIcons.Speaker, { "Sounds and Multimedia" } },
    { "Performance and Maintenance", &ShIcons.System, { "System", "Administrative Tools", "System Restore" } },
    { "Printers and Other Hardware", &ShIcons.Printer, { "Printers", "Keyboard", "Mouse", "Game Controllers", "Add/Remove Hardware" } },
    { "User Accounts", &ShIcons.Users, { "User Accounts", "Log On Screen" } },
    { "Date, Time, Language, and Regional Options", &ShIcons.Clock, { "Date/Time" } },
    { "Accessibility Options", &ShIcons.Ease, { "Accessibility Options" } },
    { "Security Center", &ShIcons.Shield, { "Security Center", "Apex Firewall", "Apex Security", "Automatic Updates" } },
};
#define CAT_COUNT ((int)ARRAYSIZE(Cats))

/* the applets this edition has (Home has no Administrative Tools; only Server has Server Manager) */
static int Vis[ARRAYSIZE(Applets)];
static int VisCount(VOID)
{
    int n = 0;
    for (int i = 0; i < (int)ARRAYSIZE(Applets); i++) if (Applets[i].Feature < 0 || ShEditionHas((ULONG)Applets[i].Feature)) Vis[n++] = i;
    return n;
}

enum { EL_BLANK = EL_FIRST, EL_APPLET, EL_CAT = 200, EL_CATAPP = 240, EL_LINK = 280 };
static int Sel = -1;                        /* into Vis */
static LONG ScrollY;

#define FACE   ShY2kFace
#define BLACK  RGB(0, 0, 0)
#define WHITE  RGB(255, 255, 255)

static RECT Area(RECT c) { return (RECT){ c.left + PANE_W, c.top, c.right, c.bottom - STATUS_H }; }

/* ------------------------------------------------------------ ApexOS 2003: XP's task pane and categories */
static int CatApplets(int Cat, int *Out)
{
    int n = 0, vc = VisCount();
    for (int k = 0; k < 6 && Cats[Cat].Applets[k]; k++)
        for (int i = 0; i < vc; i++) if (!strcmp(Applets[Vis[i]].Name, Cats[Cat].Applets[k])) { Out[n++] = i; break; }
    return n;
}
static RECT CatRect(RECT c, int i) { LONG cw = (c.right - c.left - PANE_W - 48) / 2; return MakeRect(c.left + PANE_W + 24 + (i % 2) * cw, c.top + 66 + (i / 2) * 50, cw - 8, 44); }
static RECT CatAppRect(RECT c, int i) { LONG cw = (c.right - c.left - PANE_W - 48) / 2; return MakeRect(c.left + PANE_W + 24 + (i % 2) * cw, c.top + 96 + (i / 2) * 50, cw - 8, 44); }
/* the task pane's boxes: "Control Panel" (its links) and "See Also" */
static int LinkCount(int Box) { return Box == 0 ? (ClassicView || Category < 0 ? 1 : 2) : 2; }
static PCSTR LinkText(int Box, int k)
{
    if (Box == 1) return k == 0 ? "Apex Update" : "Help and Support";
    if (!ClassicView && Category >= 0 && k == 0) return "Control Panel Home";
    return ClassicView ? "Switch to Category View" : "Switch to Classic View";
}
static RECT BoxRect(RECT c, int Box)
{
    LONG y = c.top + 12;
    if (Box == 1) y += 30 + LinkCount(0) * 22 + 20;
    return MakeRect(c.left + 12, y, PANE_W - 24, 30 + LinkCount(Box) * 22 + 8);
}
static RECT LinkRect(RECT c, int Box, int k) { RECT b = BoxRect(c, Box); return MakeRect(b.left + 10, b.top + 34 + k * 22, b.right - b.left - 16, 20); }

static VOID PaintPane(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT p = MakeRect(c.left, c.top, PANE_W, c.bottom - c.top);
    GdiGradientRect(s, p, RGB(123, 162, 231), RGB(99, 117, 214));          /* XP's blue task pane */
    static PCSTR const titles[2] = { "Control Panel", "See Also" };
    for (int b = 0; b < 2; b++) {
        RECT r = BoxRect(c, b), head = MakeRect(r.left, r.top, r.right - r.left, 26);
        GdiFillRect(s, MakeRect(r.left, r.top + 26, r.right - r.left, r.bottom - r.top - 26), RGB(214, 223, 247));
        GdiRoundRect(s, head, 5, RGB(255, 255, 255), RGB(198, 211, 247));
        GdiFillRect(s, MakeRect(head.left, head.bottom - 5, head.right - head.left, 5), RGB(198, 211, 247));
        FontDraw(s, Apxw.FontUiBold, head.left + 10, head.top + 17, titles[b], RGB(33, 93, 198));
        GdiRoundFrame(s, r, 0, RGB(255, 255, 255));
        for (int k = 0; k < LinkCount(b); k++) {
            RECT l = LinkRect(c, b, k);
            BOOLEAN hot = w->Hot == EL_LINK + b * 4 + k;
            PAPXIMAGE ic = b == 1 ? (k == 0 ? ShIcons.Network16 : ShIcons.MbQuestion) : ShIcons.CPanel16;
            if (ic) GdiDrawImageScaled(s, ic, MakeRect(l.left, l.top + 2, 16, 16), 255);
            PCSTR t = LinkText(b, k);
            FontDrawFit(s, Apxw.FontUi, l.left + 22, l.top + 14, t, hot ? RGB(66, 142, 255) : RGB(33, 93, 198), l.right - l.left - 22);
            if (hot) GdiFillRect(s, MakeRect(l.left + 22, l.top + 16, MIN(FontMeasure(Apxw.FontUi, t), l.right - l.left - 22), 1), RGB(66, 142, 255));
        }
    }
}

static VOID PaintCategories(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT a = MakeRect(c.left + PANE_W, c.top, c.right - c.left - PANE_W, c.bottom - c.top);
    GdiFillRect(s, a, RGB(255, 255, 255));
    if (Category < 0) {
        FontDraw(s, Apxw.FontDisplay, a.left + 24, a.top + 42, "Pick a category", RGB(84, 106, 178));
        GdiFillRect(s, MakeRect(a.left + 24, a.top + 52, a.right - a.left - 48, 1), RGB(214, 223, 247));
        for (int i = 0; i < CAT_COUNT; i++) {
            RECT r = CatRect(c, i);
            BOOLEAN hot = w->Hot == EL_CAT + i;
            if (*Cats[i].Icon) GdiDrawImageScaled(s, *Cats[i].Icon, MakeRect(r.left, r.top + 6, 32, 32), 255);
            LONG lines = ShDrawWrapped(s, Apxw.FontUi, r.left + 42, r.top + 20, r.right - r.left - 46, Cats[i].Name, hot ? RGB(66, 142, 255) : RGB(33, 93, 198), 2);
            if (hot) GdiFillRect(s, MakeRect(r.left + 42, r.top + 22, MIN(FontMeasure(Apxw.FontUi, Cats[i].Name), r.right - r.left - 46), 1), RGB(66, 142, 255));
            UNREFERENCED_PARAMETER(lines);
        }
        return;
    }
    if (*Cats[Category].Icon) GdiDrawImageScaled(s, *Cats[Category].Icon, MakeRect(a.left + 24, a.top + 14, 32, 32), 255);
    FontDrawFit(s, Apxw.FontDisplay, a.left + 66, a.top + 40, Cats[Category].Name, RGB(84, 106, 178), a.right - a.left - 80);
    GdiFillRect(s, MakeRect(a.left + 24, a.top + 54, a.right - a.left - 48, 1), RGB(214, 223, 247));
    FontDraw(s, Apxw.FontUiBold, a.left + 24, a.top + 80, "Pick a Control Panel icon", RGB(84, 106, 178));
    int list[8], n = CatApplets(Category, list);
    for (int k = 0; k < n; k++) {
        RECT r = CatAppRect(c, k);
        const CPL_APPLET *ap = &Applets[Vis[list[k]]];
        BOOLEAN hot = w->Hot == EL_CATAPP + k;
        if (*ap->Icon) GdiDrawImageScaled(s, *ap->Icon, MakeRect(r.left, r.top + 6, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUi, r.left + 42, r.top + 20, ap->Name, hot ? RGB(66, 142, 255) : RGB(33, 93, 198), r.right - r.left - 46);
        FontDrawFit(s, Apxw.FontSmall, r.left + 42, r.top + 36, ap->Description, RGB(110, 110, 110), r.right - r.left - 46);
    }
}
static int Columns(RECT c) { return (int)MAX(1, (c.right - c.left - 12) / CELL_W); }
static RECT CellRect(RECT c, int i)
{
    int cols = Columns(c);
    return MakeRect(c.left + 6 + (i % cols) * CELL_W, c.top + 6 + (i / cols) * CELL_H - ScrollY, CELL_W, CELL_H);
}
static LONG ContentH(RECT c) { int cols = Columns(c), n = VisCount(); return 12 + ((n + cols - 1) / cols) * CELL_H; }
static VOID ClampScroll(RECT c)
{
    RECT a = Area(c);
    ScrollY = CLAMP(ScrollY, 0, MAX(0, ContentH(c) - (a.bottom - a.top)));
}

/* a name in up to three centred lines, broken between words; the lines' rectangle */
static int SplitName(PCSTR Name, LONG Width, ULONG *Start, ULONG *Len)
{
    int n = 0;
    ULONG pos = 0, total = (ULONG)strlen(Name);
    while (pos < total && n < 3) {
        while (Name[pos] == ' ') pos++;
        ULONG best = 0, k = pos;
        while (k <= total) {
            if (k == total || Name[k] == ' ') {
                if (FontMeasureN(Apxw.FontUi, Name + pos, k - pos) <= Width || !best) best = k - pos; else break;
            }
            k++;
        }
        if (n == 2 && pos + best < total) best = total - pos;      /* the last line takes the rest */
        Start[n] = pos; Len[n] = best; n++;
        pos += best;
    }
    return n;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PaintPane(w, s, c);
    if (!ClassicView) { PaintCategories(w, s, c); return; }
    ClampScroll(c);
    RECT a = Area(c), clip = s->Clip, ac, in = InflateRectR(a, -2);
    Cl99Sunken(s, a, WHITE);
    if (IntersectRect(&ac, &clip, &in)) {
        GdiSetClip(s, &ac);
        int n = VisCount();
        LONG lh = 13;
        for (int i = 0; i < n; i++) {
            RECT r = CellRect(a, i);
            if (r.bottom < a.top || r.top > a.bottom) continue;
            const CPL_APPLET *ap = &Applets[Vis[i]];
            BOOLEAN sel = i == Sel;
            if (*ap->Icon) GdiDrawImageScaled(s, *ap->Icon, MakeRect(r.left + (CELL_W - 32) / 2, r.top + 4, 32, 32), 255);
            if (sel && *ap->Icon) GdiFillRect(s, MakeRect(r.left + (CELL_W - 32) / 2, r.top + 4, 32, 32), (ShY2kHot & 0xFFFFFF) | 0x60000000);
            ULONG st[3], ln[3];
            int lines = SplitName(ap->Name, CELL_W - 6, st, ln);
            LONG mw = 0;
            for (int k = 0; k < lines; k++) mw = MAX(mw, FontMeasureN(Apxw.FontUi, ap->Name + st[k], ln[k]));
            RECT lab = MakeRect(r.left + (CELL_W - mw) / 2 - 2, r.top + 40, mw + 4, lines * lh + 3);
            if (sel) {
                GdiFillRect(s, lab, ShY2kHot);
                for (LONG x = lab.left; x < lab.right; x += 2) { GdiFillRect(s, MakeRect(x, lab.top, 1, 1), WHITE); GdiFillRect(s, MakeRect(x, lab.bottom - 1, 1, 1), WHITE); }
            }
            for (int k = 0; k < lines; k++) {
                LONG tw = FontMeasureN(Apxw.FontUi, ap->Name + st[k], ln[k]);
                FontDrawN(s, Apxw.FontUi, r.left + (CELL_W - tw) / 2, lab.top + 11 + k * lh, ap->Name + st[k], ln[k], sel ? WHITE : BLACK);
            }
        }
        GdiSetClip(s, &clip);
    }
    /* the status bar: how many, or what the picked one does */
    RECT sb = MakeRect(c.left + PANE_W, c.bottom - STATUS_H, c.right - c.left - PANE_W, STATUS_H);
    GdiFillRect(s, sb, FACE);
    RECT pane = MakeRect(sb.left + 2, sb.top + 3, sb.right - sb.left - 4, sb.bottom - sb.top - 4);
    Cl99Edge(s, pane, RGB(128, 128, 128), WHITE);
    CHAR b[160];
    if (Sel >= 0 && Sel < VisCount()) _snprintf(b, sizeof(b), "%s", Applets[Vis[Sel]].Description);
    else _snprintf(b, sizeof(b), "%d object(s)", VisCount());
    FontDrawFit(s, Apxw.FontUi, pane.left + 4, pane.top + 13, b, BLACK, pane.right - pane.left - 8);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int b = 0; b < 2; b++)
        for (int k = 0; k < LinkCount(b); k++) { RECT l = LinkRect(c, b, k); l.right = l.left + 22 + FontMeasure(Apxw.FontUi, LinkText(b, k)); if (PtInRect(&l, x, y)) return EL_LINK + b * 4 + k; }
    if (!ClassicView) {
        if (Category < 0) { for (int i = 0; i < CAT_COUNT; i++) { RECT r = CatRect(c, i); if (PtInRect(&r, x, y)) return EL_CAT + i; } }
        else { int list[8], n = CatApplets(Category, list); for (int k = 0; k < n; k++) { RECT r = CatAppRect(c, k); if (PtInRect(&r, x, y)) return EL_CATAPP + k; } }
        return x >= c.left + PANE_W ? EL_BLANK : 0;
    }
    RECT a = Area(c);
    if (!PtInRect(&a, x, y)) return 0;
    int n = VisCount();
    for (int i = 0; i < n; i++) {
        RECT r = CellRect(a, i);
        RECT hit = MakeRect(r.left + 4, r.top + 2, CELL_W - 8, CELL_H - 6);
        if (PtInRect(&hit, x, y)) return EL_APPLET + i;
    }
    return EL_BLANK;                            /* the white: picks nothing */
}

static VOID OpenApplet(int i)
{
    if (i < 0 || i >= VisCount()) return;
    const CPL_APPLET *a = &Applets[Vis[i]];
    if (a->Window) ShOpenWindow(a->Window);
    else if (a->Open) a->Open();
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= EL_LINK && id < EL_LINK + 8) {
        int b = (id - EL_LINK) / 4, k = (id - EL_LINK) % 4;
        if (b == 1) ShOpenWindow(k == 0 ? &ApexUpdateWindow : &HelpCenterWindow);
        else if (!ClassicView && Category >= 0 && k == 0) Category = -1;
        else { ClassicView = !ClassicView; Category = -1; Sel = -1; ScrollY = 0; }
        ShInvalidateWindow(w);
        return;
    }
    if (id >= EL_CAT && id < EL_CAT + CAT_COUNT) {
        int c = id - EL_CAT, list[8], n = CatApplets(c, list);
        if (n == 1 && !strcmp(Cats[c].Name, "Add or Remove Programs")) OpenApplet(list[0]);   /* XP: straight there */
        else Category = c;
        ShInvalidateWindow(w);
        return;
    }
    if (id >= EL_CATAPP && id < EL_CATAPP + 8) {
        int list[8], n = CatApplets(Category, list);
        if (id - EL_CATAPP < n) OpenApplet(list[id - EL_CATAPP]);
        return;
    }
    if (id >= EL_APPLET && id < EL_APPLET + VisCount()) {
        Sel = id - EL_APPLET;
        if (Dbl) OpenApplet(Sel);
    } else if (id == EL_BLANK) Sel = -1;
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    LONG old = ScrollY;
    ScrollY -= Delta / 120 * CELL_H / 2;
    ClampScroll(ShClientRect(w));
    if (old != ScrollY) ShInvalidateWindow(w);
}

/* keep the picked one on screen */
static VOID ShowSel(PSHWINDOW w)
{
    RECT c = ShClientRect(w), a = Area(c);
    if (Sel < 0) return;
    LONG save = ScrollY;
    ScrollY = 0;
    RECT r = CellRect(a, Sel);
    ScrollY = save;
    LONG top = r.top - a.top, h = a.bottom - a.top;
    if (top - 6 < ScrollY) ScrollY = top - 6;
    if (top + CELL_H > ScrollY + h) ScrollY = top + CELL_H - h;
    ClampScroll(c);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (!ClassicView) {                         /* Category View: Esc or Backspace goes back home, then closes */
        if ((k->Code == 0x01 && !k->E0) || k->Code == 0x0E) {
            if (Category >= 0) { Category = -1; ShInvalidateWindow(w); }
            else if (k->Code == 0x01) ShCloseWindow(w);
        }
        return;
    }
    int n = VisCount(), cols = Columns(Area(ShClientRect(w)));
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50 || k->Code == 0x4B || k->Code == 0x4D)) {
        int d = k->Code == 0x48 ? -cols : k->Code == 0x50 ? cols : k->Code == 0x4B ? -1 : 1;
        Sel = Sel < 0 ? 0 : CLAMP(Sel + d, 0, n - 1);
    } else if (k->E0 && k->Code == 0x47) Sel = 0;
    else if (k->E0 && k->Code == 0x4F) Sel = n - 1;
    else if (k->Code == 0x1C) { OpenApplet(Sel); return; }
    else if (k->Code == 0x01 && !k->E0) { ShCloseWindow(w); return; }
    else if (k->Ch > ' ') {                     /* the next one starting with that letter */
        CHAR ch = k->Ch >= 'a' && k->Ch <= 'z' ? (CHAR)(k->Ch - 32) : k->Ch;
        for (int step = 1; step <= n; step++) {
            int i = ((Sel < 0 ? -1 : Sel) + step) % n;
            CHAR f = Applets[Vis[i]].Name[0];
            if (f >= 'a' && f <= 'z') f -= 32;
            if (f == ch) { Sel = i; break; }
        }
    } else return;
    ShowSel(w);
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    ScrollY = 0;
    Sel = -1;
    Category = -1;
}

VOID ControlPanelInitialize(VOID)
{
    SHWINDOW *w = &ControlPanelWindow;
    w->Title = "Control Panel";
    w->Icon = ShIcons.CPanel16;
    w->Rect = MakeRect(60, 30, PANE_W + 5 * CELL_W + 16 + 2 * FRAME, 5 * CELL_H + 16 + STATUS_H + TITLE_H + FRAME);
    w->MinW = PANE_W + 260;
    w->MinH = 200;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Opened = Opened;
}
