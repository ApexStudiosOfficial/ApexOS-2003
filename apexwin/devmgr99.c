/*
 * devmgr99.c - Apex99's hardware tools, in Windows 2000's style:
 *
 *  Device Manager          the computer's devices by type in a tree (the computer at the root; Disk drives,
 *                          Display adapters, Network adapters...), each type opened or closed with its box;
 *                          a device's Properties (double-click): where it is and whether it's working.
 *  Keyboard                Control Panel's: the character repeat (delay, rate) and the cursor blink rate.
 *  Add/Remove Hardware     the wizard: it looks for hardware and lists what's installed and working.
 *
 * The devices come from the PCI bus (HalPciEnumerate), the storage devices (IoQueryStorageDevices),
 * the boot drivers (IoQueryBootDrivers: keyboard, mouse, USB), the processor and the network.
 */
#include "shell.h"
#include "../kernel/inc/net.h"

SHWINDOW DeviceManagerWindow, KeyboardPropsWindow, AddHardwareWindow;

#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW RGB(128, 128, 128)
#define DARK   RGB(64, 64, 64)
#define MENU_H 21
#define TB_H   30
#define ROW_H  19
#define STAT_H 22

static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}
static VOID Sunken(PSURFACE s, RECT r) { Edge(s, r, SHADOW, RGB(255, 255, 255)); Edge(s, InflateRectR(r, -1), DARK, FACE); }
static VOID Info(PSHWINDOW w, PCSTR Title, PCSTR Text)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(w, Title, Text, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}

/* ======================================================================== the devices */
enum { DC_COMPUTER, DC_DISK, DC_DISPLAY, DC_CDROM, DC_FLOPPY, DC_IDE, DC_KEYBOARD, DC_MOUSE, DC_NETWORK, DC_PROCESSOR,
       DC_SOUND, DC_SYSTEM, DC_USB, DC_OTHER, DC_COUNT };
static const PCSTR ClassNames[DC_COUNT] = { "Computer", "Disk drives", "Display adapters", "DVD/CD-ROM drives", "Floppy disk controllers",
    "IDE ATA/ATAPI controllers", "Keyboards", "Mice and other pointing devices", "Network adapters", "Processors",
    "Sound, video and game controllers", "System devices", "Universal Serial Bus controllers", "Other devices" };
typedef struct { int Class; CHAR Name[72]; CHAR Where[64]; CHAR Ids[40]; } DEVICE;
#define MAX_DEV 96
static DEVICE Dev[MAX_DEV];
static ULONG DevCount;
static BOOLEAN Open_[DC_COUNT];
static int DmSel = -1, DmTop;             /* the selected line: -1 the computer, DC_*, or 100 + a device */

static PCSTR Vendor(USHORT v)
{
    switch (v) {
    case 0x8086: return "Intel";       case 0x1022: return "AMD";        case 0x10DE: return "NVIDIA";
    case 0x1002: return "ATI";         case 0x10EC: return "Realtek";    case 0x1274: return "Ensoniq";
    case 0x15AD: return "VMware";      case 0x80EE: return "VirtualBox"; case 0x1AF4: return "VirtIO";
    case 0x1234: return "Standard";    case 0x1B36: return "QEMU";       case 0x106B: return "Apple";
    case 0x1106: return "VIA";         case 0x1039: return "SiS";        case 0x14E4: return "Broadcom";
    }
    return NULL;
}

static VOID Add(int Class, PCSTR Name, PCSTR Where, PCSTR Ids)
{
    if (DevCount >= MAX_DEV) return;
    DEVICE *d = &Dev[DevCount++];
    d->Class = Class;
    strncpy(d->Name, Name, sizeof(d->Name) - 1); d->Name[sizeof(d->Name) - 1] = 0;
    strncpy(d->Where, Where ? Where : "", sizeof(d->Where) - 1); d->Where[sizeof(d->Where) - 1] = 0;
    strncpy(d->Ids, Ids ? Ids : "", sizeof(d->Ids) - 1); d->Ids[sizeof(d->Ids) - 1] = 0;
}

static VOID Scan(VOID)
{
    DevCount = 0;
    CHAR b[96], wh[64], id[40];
    Add(DC_COMPUTER, "ACPI Uniprocessor PC", "On the system board", NULL);
    Add(DC_PROCESSOR, KeProcessorInfo.BrandString[0] ? KeProcessorInfo.BrandString : KeProcessorInfo.VendorString, "On the system board", NULL);
    /* the storage devices */
    static STORAGE_DEVICE_SUMMARY st[16];
    ULONG ns = IoQueryStorageDevices(st, ARRAYSIZE(st));
    for (ULONG i = 0; i < ns; i++) {
        BOOLEAN cd = st[i].Type == FILE_DEVICE_CD_ROM;
        _snprintf(b, sizeof(b), "%s", st[i].Model[0] ? st[i].Model : cd ? "CD-ROM Drive" : "Disk drive");
        _snprintf(wh, sizeof(wh), "Location %u (%s channel, %s)", st[i].Channel, st[i].Channel ? "Secondary" : "Primary", st[i].Slave ? "slave" : "master");
        Add(cd ? DC_CDROM : DC_DISK, b, wh, NULL);
    }
    if (IoFloppyDriveCount) Add(DC_FLOPPY, "Standard floppy disk controller", "On the system board", NULL);
    /* PS/2: the keyboard and the mouse, as the boot drivers found them */
    static IO_DRIVER_INFO drv[48];
    ULONG nd = IoQueryBootDrivers(drv, ARRAYSIZE(drv));
    BOOLEAN ps2 = FALSE, tablet = FALSE;
    for (ULONG i = 0; i < nd; i++) {
        if (drv[i].State != 1) continue;
        if (!_stricmp(drv[i].Name, "i8042prt")) ps2 = TRUE;
        if (strstr(drv[i].Description, "HID") || strstr(drv[i].Name, "hid")) tablet = TRUE;
    }
    Add(DC_KEYBOARD, "Standard 101/102-Key PS/2 Keyboard", "Plugged into keyboard port", NULL);
    if (ps2) Add(DC_MOUSE, "PS/2 Compatible Mouse", "Plugged into PS/2 mouse port", NULL);
    if (tablet) Add(DC_MOUSE, "HID-compliant pointing device", "Plugged into a USB port", NULL);
    /* the PCI bus */
    static PCI_DEVICE_INFO pci[64];
    ULONG np = HalPciEnumerate(pci, ARRAYSIZE(pci));
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    BOOLEAN netNamed = FALSE;
    for (ULONG i = 0; i < np; i++) {
        PCI_DEVICE_INFO *p = &pci[i];
        PCSTR v = Vendor(p->VendorId), cls = HalPciClassName(p->ClassCode, p->SubClass);
        int dc;
        switch (p->ClassCode) {
        case 0x01: dc = p->SubClass == 0x01 ? DC_IDE : DC_IDE; break;
        case 0x02: dc = DC_NETWORK; break;
        case 0x03: dc = DC_DISPLAY; break;
        case 0x04: dc = DC_SOUND; break;
        case 0x06: case 0x08: case 0x05: dc = DC_SYSTEM; break;
        case 0x0C: dc = p->SubClass == 0x03 ? DC_USB : DC_SYSTEM; break;
        default: dc = DC_OTHER; break;
        }
        if (dc == DC_NETWORK && nc.Present && !netNamed) { strcpy(b, nc.AdapterName); netNamed = TRUE; }
        else if (dc == DC_DISPLAY && p->VendorId == 0x1234) strcpy(b, "Standard VGA Graphics Adapter");
        else if (dc == DC_USB) _snprintf(b, sizeof(b), "%s%sUniversal %s Host Controller", v ? v : "", v ? " " : "",
                                         p->ProgIf == 0x30 ? "Extensible (USB 3)" : p->ProgIf == 0x20 ? "Enhanced (USB 2)" : p->ProgIf == 0x10 ? "Open (USB 1.1)" : "(USB 1.1)");
        else _snprintf(b, sizeof(b), "%s%s%s", v ? v : "", v ? " " : "", cls && cls[0] ? cls : "PCI device");
        _snprintf(wh, sizeof(wh), "PCI bus %u, device %u, function %u", p->Bus, p->Device, p->Function);
        _snprintf(id, sizeof(id), "PCI\\VEN_%04X&DEV_%04X", p->VendorId, p->DeviceId);
        Add(dc, b, wh, id);
        if (dc == DC_USB) Add(DC_USB, "USB Root Hub", wh, NULL);
    }
    if (Apxw.WaveDevice && !np) Add(DC_SOUND, Apxw.WaveDevice->Description[0] ? Apxw.WaveDevice->Description : "Sound device", "", NULL);
    Add(DC_SYSTEM, "System timer", "On the system board", NULL);
    Add(DC_SYSTEM, "System CMOS/real time clock", "On the system board", NULL);
    Add(DC_SYSTEM, "Programmable interrupt controller", "On the system board", NULL);
    Add(DC_SYSTEM, "Direct memory access controller", "On the system board", NULL);
}

/* the lines of the tree: the computer, then each type with devices (and its devices when it's open) */
static int Lines[MAX_DEV + DC_COUNT + 1], LineCount;
static VOID BuildLines(VOID)
{
    LineCount = 0;
    Lines[LineCount++] = -1;
    for (int c = 0; c < DC_COUNT; c++) {
        BOOLEAN any = FALSE;
        for (ULONG i = 0; i < DevCount; i++) if (Dev[i].Class == c) { any = TRUE; break; }
        if (!any) continue;
        Lines[LineCount++] = c;
        if (Open_[c]) for (ULONG i = 0; i < DevCount; i++) if (Dev[i].Class == c) Lines[LineCount++] = 100 + (int)i;
    }
}

/* a little picture for each type (16 x 16) */
static VOID ClassIcon(PSURFACE s, int c, LONG x, LONG y)
{
    PAPXIMAGE im = c == DC_COMPUTER || c == -1 ? ShIcons.Pc16 : c == DC_DISK || c == DC_IDE ? ShIcons.Hdd16 : c == DC_CDROM ? ShIcons.Cd16
                 : c == DC_FLOPPY ? ShIcons.Floppy16 : c == DC_DISPLAY ? ShIcons.Display16 : c == DC_NETWORK ? ShIcons.Network16
                 : c == DC_SOUND ? ShIcons.Speaker16 : c == DC_USB ? ShIcons.Usb16 : c == DC_MOUSE || c == DC_KEYBOARD ? ShIcons.Mouse16
                 : ShIcons.Pc16;
    if (im) { GdiDrawImage(s, im, x, y, 255); return; }
    GdiFillRect(s, MakeRect(x + 2, y + 2, 12, 12), SHADOW);
}

enum { DM_MENU = EL_FIRST, DM_PROPS = 20, DM_REFRESH, DM_LINE = 100 };
enum { DMC_PROPS = 1, DMC_REFRESH, DMC_EXPAND, DMC_CLOSE, DMC_ABOUT, DMC_ADDHW };
static const PCSTR DmMenus[3] = { "Action", "View", "Help" };
static RECT DmMenuRect(RECT c, int i)
{
    LONG x = c.left + 3;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, DmMenus[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, DmMenus[i]) + 14, MENU_H - 2);
}
static RECT DmTool(RECT c, int i) { return MakeRect(c.left + 6 + i * 26, c.top + MENU_H + 3, 24, 23); }
static RECT DmTree(RECT c) { return (RECT){ c.left + 2, c.top + MENU_H + TB_H, c.right - 2, c.bottom - STAT_H }; }

static VOID DmPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!DevCount) { Scan(); Open_[DC_DISK] = TRUE; BuildLines(); }
    GdiFillRect(s, c, FACE);
    for (int i = 0; i < 3; i++) {
        RECT m = DmMenuRect(c, i);
        if (w->Pressed == DM_MENU + i) Edge(s, m, SHADOW, RGB(255, 255, 255)); else if (w->Hot == DM_MENU + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, DmMenus[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ DmMenus[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H - 1, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H, c.right - c.left, 1), RGB(255, 255, 255));
    /* the toolbar: Properties (a page with a hand), Refresh (Scan for hardware changes: a computer and a magnifier) */
    for (int i = 0; i < 2; i++) {
        RECT r = DmTool(c, i);
        BOOLEAN en = i == 1 || DmSel >= 100;
        if (en && w->Pressed == DM_PROPS + i) Edge(s, r, SHADOW, RGB(255, 255, 255)); else if (en && w->Hot == DM_PROPS + i) Edge(s, r, RGB(255, 255, 255), SHADOW);
        ULONG k = en ? RGB(0, 0, 0) : SHADOW;
        if (i == 0) { GdiFillRect(s, MakeRect(r.left + 5, r.top + 4, 12, 15), en ? RGB(255, 255, 255) : FACE); Edge(s, MakeRect(r.left + 5, r.top + 4, 12, 15), k, k);
                      for (int l = 0; l < 4; l++) GdiFillRect(s, MakeRect(r.left + 7, r.top + 7 + l * 3, 8, 1), en ? RGB(0, 0, 128) : SHADOW); }
        else { if (ShIcons.Pc16) GdiDrawImage(s, ShIcons.Pc16, r.left + 3, r.top + 3, 255); GdiRoundFrame(s, MakeRect(r.left + 11, r.top + 9, 8, 8), 4, k); GdiLine(s, r.left + 18, r.top + 16, r.left + 21, r.top + 19, k); }
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TB_H - 2, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TB_H - 1, c.right - c.left, 1), RGB(255, 255, 255));
    RECT t = DmTree(c);
    GdiFillRect(s, t, RGB(255, 255, 255));
    Sunken(s, t);
    RECT clip = s->Clip, tc;
    IntersectRect(&tc, &clip, &(RECT){ t.left + 2, t.top + 2, t.right - 2, t.bottom - 2 });
    GdiSetClip(s, &tc);
    CHAR name[96];
    for (int k = DmTop; k < LineCount; k++) {
        LONG y = t.top + 4 + (k - DmTop) * ROW_H;
        if (y > t.bottom) break;
        int L = Lines[k];
        LONG indent = L < 0 ? 0 : L < 100 ? 18 : 54;
        LONG x = t.left + 6 + indent;
        if (L >= 0 && L < 100) {                          /* the box that opens and closes the type */
            RECT bx = MakeRect(x - 13, y + 4, 9, 9);
            GdiFillRect(s, bx, RGB(255, 255, 255));
            Edge(s, bx, SHADOW, SHADOW);
            GdiFillRect(s, MakeRect(bx.left + 2, bx.top + 4, 5, 1), RGB(0, 0, 0));
            if (!Open_[L]) GdiFillRect(s, MakeRect(bx.left + 4, bx.top + 2, 1, 5), RGB(0, 0, 0));
        }
        if (L >= 100) for (LONG d = y; d < y + 10; d += 2) GdiFillRect(s, MakeRect(x - 26, d, 1, 1), SHADOW);
        ClassIcon(s, L < 0 ? -1 : L < 100 ? L : Dev[L - 100].Class, x, y + 1);
        if (L < 0) strcpy(name, ShComputerName[0] ? ShComputerName : "APEX2003-PC");
        else if (L < 100) strcpy(name, ClassNames[L]);
        else strcpy(name, Dev[L - 100].Name);
        LONG tw = FontMeasure(Apxw.FontUi, name);
        BOOLEAN sel = DmSel == L;
        if (sel) GdiFillRect(s, MakeRect(x + 19, y, tw + 4, ROW_H - 1), ShY2kHot);
        FontDraw(s, Apxw.FontUi, x + 21, y + 14, name, sel ? RGB(255, 255, 255) : RGB(0, 0, 0));
    }
    GdiSetClip(s, &clip);
    RECT sb = MakeRect(c.left, c.bottom - STAT_H, c.right - c.left, STAT_H), p1 = MakeRect(sb.left + 2, sb.top + 3, sb.right - sb.left - 4, STAT_H - 5);
    Edge(s, p1, SHADOW, RGB(255, 255, 255));
    CHAR st[96];
    _snprintf(st, sizeof(st), "%u devices. All are working properly.", DevCount);
    FontDraw(s, Apxw.FontUi, p1.left + 5, p1.top + 13, st, RGB(0, 0, 0));
}

static int DmHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = DmMenuRect(c, i); if (PtInRect(&r, x, y)) return DM_MENU + i; }
    for (int i = 0; i < 2; i++) { r = DmTool(c, i); if (PtInRect(&r, x, y)) return DM_PROPS + i; }
    RECT t = DmTree(c);
    if (PtInRect(&t, x, y)) {
        int k = DmTop + (y - t.top - 4) / ROW_H;
        if (k >= 0 && k < LineCount) return DM_LINE + k;
    }
    return 0;
}

static VOID DmProps(PSHWINDOW w)
{
    if (DmSel < 100) return;
    DEVICE *d = &Dev[DmSel - 100];
    static CHAR t[400];
    _snprintf(t, sizeof(t), "%s\n\nDevice type: %s\nManufacturer: %s\nLocation: %s%s%s\n\nDevice status\nThis device is working properly.",
              d->Name, ClassNames[d->Class], strchr(d->Name, ' ') && Vendor(0) == NULL ? "(Standard system devices)" : "", d->Where,
              d->Ids[0] ? "\nHardware ID: " : "", d->Ids);
    Info(w, "Properties", t);
}

static VOID DmCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case DMC_PROPS: DmProps(w); return;
    case DMC_REFRESH: Scan(); BuildLines(); break;
    case DMC_EXPAND: for (int c = 0; c < DC_COUNT; c++) Open_[c] = TRUE; BuildLines(); break;
    case DMC_CLOSE: ShRequestClose(w); return;
    case DMC_ADDHW: ShOpenWindow(&AddHardwareWindow); return;
    case DMC_ABOUT: Info(w, "About Device Manager", "Device Manager\nfor ApexOS 2003\n\nCopyright (C) 1999 ApexSoft"); return;
    }
    ShInvalidateWindow(w);
}

static VOID DmClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id >= DM_MENU && id < DM_MENU + 3) {
        static SH_MENU_ITEM m[6];
        ULONG n = 0;
        if (id == DM_MENU) {
            m[n++] = (SH_MENU_ITEM){ "Scan for hardware changes", DMC_REFRESH };
            m[n++] = (SH_MENU_ITEM){ "Add/Remove Hardware...", DMC_ADDHW };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Properties", DMC_PROPS, DmSel < 100 };
        } else if (id == DM_MENU + 1) m[n++] = (SH_MENU_ITEM){ "Expand all", DMC_EXPAND };
        else m[n++] = (SH_MENU_ITEM){ "About Device Manager", DMC_ABOUT };
        RECT r = DmMenuRect(c, id - DM_MENU);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
        return;
    }
    if (id == DM_PROPS) { DmProps(w); return; }
    if (id == DM_REFRESH) { DmCommand(w, DMC_REFRESH); return; }
    if (id >= DM_LINE && id < DM_LINE + LineCount) {
        int L = Lines[id - DM_LINE];
        RECT t = DmTree(c);
        LONG bx = t.left + 6 + 18 - 13;
        DmSel = L;
        if (L >= 0 && L < 100 && (Dbl || (x >= bx - 2 && x <= bx + 11))) { Open_[L] = !Open_[L]; BuildLines(); }
        else if (L >= 100 && Dbl) DmProps(w);
    }
    ShInvalidateWindow(w);
}

static VOID DmKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x3F && !k->E0) { DmCommand(w, DMC_REFRESH); return; }
    int cur = 0;
    for (int i = 0; i < LineCount; i++) if (Lines[i] == DmSel) cur = i;
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) cur = CLAMP(cur + (k->Code == 0x50 ? 1 : -1), 0, LineCount - 1);
    else if (k->E0 && (k->Code == 0x4D || k->Code == 0x4B) && DmSel >= 0 && DmSel < 100) { Open_[DmSel] = k->Code == 0x4D; BuildLines(); }
    else if (k->Code == 0x1C) { if (DmSel >= 100) DmProps(w); else if (DmSel >= 0) { Open_[DmSel] = !Open_[DmSel]; BuildLines(); } }
    if (cur < LineCount) DmSel = Lines[cur];
    ShInvalidateWindow(w);
}

static VOID DmWheel(PSHWINDOW w, LONG Delta) { DmTop = CLAMP(DmTop - Delta / 40, 0, MAX(0, LineCount - 5)); ShInvalidateWindow(w); }

/* ======================================================================== Keyboard */
ULONG ShKeyRepeatDelay = 1, ShKeyRepeatRate = 31, ShCaretBlink = 530;       /* delay 0..3 (250..1000 ms), rate 0..31 */
static ULONG KbDelay, KbRate, KbBlink;
enum { KB_DELAY = EL_FIRST, KB_RATE, KB_BLINK, KB_OK, KB_CANCEL, KB_APPLY };
static RECT KbSlider(RECT c, int i) { return MakeRect(c.left + 90, c.top + (i == 2 ? 214 : 66 + i * 56), 230, 22); }
static RECT KbBtn(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 84, c.bottom - 36, 76, 24); }

static VOID KbSliderPaint(PSURFACE s, RECT r, ULONG Pos, ULONG Max, PCSTR Lo, PCSTR Hi)
{
    RECT g = MakeRect(r.left, r.top + 9, r.right - r.left, 4);
    Edge(s, g, SHADOW, RGB(255, 255, 255));
    for (ULONG k = 0; k <= MIN(Max, 10u); k++) { LONG x = r.left + 5 + (LONG)(k * (ULONG)(r.right - r.left - 10) / MIN(Max, 10u)); GdiFillRect(s, MakeRect(x, r.bottom, 1, 4), RGB(0, 0, 0)); }
    LONG tx = r.left + (LONG)(Pos * (ULONG)(r.right - r.left - 11) / MAX(Max, 1u));
    RECT th = MakeRect(tx, r.top, 11, 21);
    GdiFillRect(s, th, FACE);
    Edge(s, th, RGB(255, 255, 255), DARK);
    FontDraw(s, Apxw.FontUi, r.left - 50, r.top + 15, Lo, RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, r.right + 10, r.top + 15, Hi, RGB(0, 0, 0));
}

static VOID KbPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    RECT tab = MakeRect(c.left + 10, c.top + 8, 56, 23);
    GdiFillRect(s, MakeRect(tab.left, tab.top, tab.right - tab.left, 1), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(tab.left, tab.top, 1, 23), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(tab.right - 1, tab.top + 1, 1, 22), DARK);
    FontDraw(s, Apxw.FontUi, tab.left + 10, tab.top + 16, "Speed", RGB(0, 0, 0));
    Edge(s, MakeRect(c.left + 8, c.top + 30, c.right - c.left - 16, c.bottom - c.top - 76), RGB(255, 255, 255), DARK);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 52, "Character repeat", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 74 + 4 - 2, "Repeat delay:", RGB(0, 0, 0));
    KbSliderPaint(s, KbSlider(c, 0), 3 - KbDelay, 3, "Long", "Short");
    FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 132 - 2, "Repeat rate:", RGB(0, 0, 0));
    KbSliderPaint(s, KbSlider(c, 1), KbRate, 31, "Slow", "Fast");
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 200, "Cursor blink rate", RGB(0, 0, 0));
    KbSliderPaint(s, KbSlider(c, 2), (1200 - KbBlink) / 100, 10, "Slow", "Fast");
    static const PCSTR b[3] = { "OK", "Cancel", "Apply" };
    for (int i = 0; i < 3; i++) ShDrawButton(s, KbBtn(c, i), b[i], w->Hot == KB_OK + i, w->Pressed == KB_OK + i);
}

static int KbHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = InflateRectR(KbSlider(c, i), 4); if (PtInRect(&r, x, y)) return KB_DELAY + i; }
    for (int i = 0; i < 3; i++) { r = KbBtn(c, i); if (PtInRect(&r, x, y)) return KB_OK + i; }
    return 0;
}

static VOID KbSet(RECT c, int id, LONG x)
{
    RECT r = KbSlider(c, id - KB_DELAY);
    LONG f = CLAMP((x - r.left) * 1000 / MAX(r.right - r.left, 1), 0, 1000);
    if (id == KB_DELAY) KbDelay = 3 - (ULONG)((f * 3 + 500) / 1000);
    else if (id == KB_RATE) KbRate = (ULONG)((f * 31 + 500) / 1000);
    else KbBlink = 1200 - (ULONG)((f * 10 + 500) / 1000) * 100;
}

static VOID KbApply(VOID) { ShKeyRepeatDelay = KbDelay; ShKeyRepeatRate = KbRate; ShCaretBlink = KbBlink; ShSaveSettings(); }

static VOID KbClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= KB_DELAY && id <= KB_BLINK) KbSet(ShClientRect(w), id, x);
    else if (id == KB_OK) { KbApply(); ShCloseWindow(w); return; }
    else if (id == KB_CANCEL) { ShCloseWindow(w); return; }
    else if (id == KB_APPLY) KbApply();
    ShInvalidateWindow(w);
}
static VOID KbDrag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id >= KB_DELAY && id <= KB_BLINK) { KbSet(ShClientRect(w), id, x); ShInvalidateWindow(w); }
}
static VOID KbOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); KbDelay = ShKeyRepeatDelay; KbRate = ShKeyRepeatRate; KbBlink = ShCaretBlink; }

/* ======================================================================== Add/Remove Hardware */
enum { AH_BACK = EL_FIRST, AH_NEXT, AH_CANCEL, AH_DEVMGR };
static int AhPage;                        /* 0 welcome, 1 the hardware found, 2 done */
static RECT AhBtn(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 84 - (i == 2 ? 0 : 8), c.bottom - 35, 76, 24); }

static VOID AhPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    RECT body = (RECT){ c.left, c.top, c.right, c.bottom - 46 };
    if (AhPage != 1) {                     /* the outside pages: the navy watermark */
        GdiFillRect(s, MakeRect(c.left, c.top, 150, body.bottom - c.top), RGB(0, 0, 128));
        if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(c.left + 35, c.top + 30, 80, 80), 255);
        GdiFillRect(s, MakeRect(c.left + 150, c.top, c.right - c.left - 150, body.bottom - c.top), RGB(255, 255, 255));
        LONG x = c.left + 170, wd = c.right - c.left - 190;
        LONG y = ShDrawWrapped(s, Apxw.FontDisplay, x, c.top + 36, wd, AhPage ? "Completing the Add/Remove Hardware Wizard" : "Welcome to the Add/Remove Hardware Wizard", RGB(0, 0, 0), 2) + 20;
        y = ShDrawWrapped(s, Apxw.FontUi, x, y, wd, AhPage ? "Setup found no new hardware. The devices on this computer are installed and working properly."
                          : "This wizard helps you add, remove and troubleshoot your hardware. ApexOS 2003 looks for hardware it doesn't know about yet "
                            "and sets it up for you.", RGB(0, 0, 0), 6) + 14;
        if (AhPage) ShDrawWrapped(s, Apxw.FontUi, x, y, wd, "To see your devices, open Device Manager.", RGB(0, 0, 0), 2);
        ShDrawWrapped(s, Apxw.FontUi, x, body.bottom - 14, wd, AhPage ? "To close this wizard, click Finish." : "To continue, click Next.", RGB(0, 0, 0), 1);
    } else {
        GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 56), RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, "Installed Hardware", RGB(0, 0, 0));
        FontDraw(s, Apxw.FontUi, c.left + 40, c.top + 42, "ApexOS 2003 found these devices; they are all working.", RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(c.left, c.top + 56, c.right - c.left, 1), SHADOW);
        RECT l = MakeRect(c.left + 30, c.top + 76, c.right - c.left - 60, body.bottom - c.top - 90);
        GdiFillRect(s, l, RGB(255, 255, 255));
        Sunken(s, l);
        RECT clip = s->Clip, lc;
        IntersectRect(&lc, &clip, &(RECT){ l.left + 2, l.top + 2, l.right - 2, l.bottom - 2 });
        GdiSetClip(s, &lc);
        for (ULONG i = 0; i < DevCount; i++) {
            LONG y = l.top + 4 + (LONG)i * ROW_H;
            ClassIcon(s, Dev[i].Class, l.left + 6, y + 1);
            FontDraw(s, Apxw.FontUi, l.left + 28, y + 14, Dev[i].Name, RGB(0, 0, 0));
        }
        GdiSetClip(s, &clip);
    }
    GdiFillRect(s, MakeRect(c.left, body.bottom, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, body.bottom + 1, c.right - c.left, 1), RGB(255, 255, 255));
    if (AhPage) ShDrawButton(s, AhBtn(c, 0), "< Back", w->Hot == AH_BACK, w->Pressed == AH_BACK);
    else ShDrawFlatButton(s, AhBtn(c, 0), "< Back", FALSE, FALSE, FALSE);
    ShDrawButton(s, AhBtn(c, 1), AhPage == 2 ? "Finish" : "Next >", w->Hot == AH_NEXT, w->Pressed == AH_NEXT);
    if (AhPage < 2) ShDrawButton(s, AhBtn(c, 2), "Cancel", w->Hot == AH_CANCEL, w->Pressed == AH_CANCEL);
    else ShDrawButton(s, AhBtn(c, 2), "Device Mgr", w->Hot == AH_DEVMGR, w->Pressed == AH_DEVMGR);
}
static int AhHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    r = AhBtn(c, 0); if (AhPage && PtInRect(&r, x, y)) return AH_BACK;
    r = AhBtn(c, 1); if (PtInRect(&r, x, y)) return AH_NEXT;
    r = AhBtn(c, 2); if (PtInRect(&r, x, y)) return AhPage < 2 ? AH_CANCEL : AH_DEVMGR;
    return 0;
}
static VOID AhClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == AH_BACK && AhPage) AhPage--;
    else if (id == AH_NEXT) { if (AhPage == 2) { ShCloseWindow(w); return; } if (AhPage == 0) Scan(); AhPage++; }
    else if (id == AH_CANCEL) { ShCloseWindow(w); return; }
    else if (id == AH_DEVMGR) { ShCloseWindow(w); ShOpenWindow(&DeviceManagerWindow); return; }
    ShInvalidateWindow(w);
}
static VOID AhOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); AhPage = 0; }

/* ======================================================================== */
VOID HardwareInitialize(VOID)
{
    SHWINDOW *w = &DeviceManagerWindow;
    w->Title = "Device Manager";
    w->Icon = ShIcons.System16;
    w->Rect = MakeRect(180, 70, 480 + 2 * FRAME, 440 + TITLE_H + FRAME);
    w->MinW = 360; w->MinH = 300;
    w->Paint = DmPaint; w->HitTest = DmHitTest; w->Click = DmClick; w->Key = DmKey; w->Wheel = DmWheel; w->MenuCommand = DmCommand;
    ShRegisterWindow(w);
    w = &KeyboardPropsWindow;
    w->Title = "Keyboard Properties";
    w->Icon = ShIcons.Keyboard16;
    w->Rect = MakeRect(240, 110, 400 + 2 * FRAME, 330 + TITLE_H + FRAME);
    w->Dialog = TRUE; w->FixedSize = TRUE;
    w->Paint = KbPaint; w->HitTest = KbHitTest; w->Click = KbClick; w->Drag = KbDrag; w->Opened = KbOpened;
    ShRegisterWindow(w);
    w = &AddHardwareWindow;
    w->Title = "Add/Remove Hardware Wizard";
    w->Icon = ShIcons.Hardware16;
    w->Rect = MakeRect(200, 100, 500 + 2 * FRAME, 360 + TITLE_H + FRAME);
    w->Dialog = TRUE; w->FixedSize = TRUE;
    w->Paint = AhPaint; w->HitTest = AhHitTest; w->Click = AhClick; w->Opened = AhOpened;
    ShRegisterWindow(w);
}
