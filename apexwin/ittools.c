/*
 * ittools.c - ApexOS Enterprise's IT tools (Milestone 38):
 *
 *   System Inventory   this computer for the IT department: the system, its hardware, drives,
 *                      network, the programs installed, the accounts and how it's managed; as a
 *                      report you can save (Documents\Inventory-<computer>.txt) or copy
 *   Policy Editor      what standard users (or everyone) may not do on this computer: the
 *                      Command Prompt, Control Panel, Run, Task Manager, the theme, the games.
 *                      Kept in C:\ApexOS\policy.ini; only administrators change it. Like a small
 *                      Group Policy Editor.
 */
#include "shell.h"

SHWINDOW InventoryWindow, PolicyWindow;

static ULONG Ink = RGB(24, 32, 44), Grey = RGB(96, 110, 126), Line = RGB(214, 220, 228);

/* ================================================================ policies */
enum { POL_NOCMD, POL_NOCPL, POL_NORUN, POL_NOTASKMGR, POL_NOTHEMES, POL_NOGAMES, POL_COUNT };
static const struct { PCSTR Key, Name, Detail; } Policies[POL_COUNT] = {
    { "NoCommandPrompt", "Prevent access to the Command Prompt", "cmd.exe and its window don't open." },
    { "NoControlPanel", "Prohibit access to Control Panel and settings", "Control Panel and the settings pages (Display, Network, User Accounts...) don't open." },
    { "NoRun", "Remove Run from the Start menu", "Win+R and the Run box don't open." },
    { "NoTaskManager", "Remove Task Manager", "Task Manager doesn't open, from the taskbar or Ctrl+Shift+Esc." },
    { "NoThemes", "Prevent changing the theme and colours", "Personalization, Window Color and Desktop Background don't open." },
    { "NoGames", "Turn off the games", "Solitaire, Minesweeper, Pinball and installed games don't start." },
};
static BOOLEAN PolicyOn[POL_COUNT], PolicyAdmins, PolicyLoaded;
static const WCHAR PolicyIni[] = L"C:\\ApexOS\\policy.ini";

static VOID LoadPolicies(VOID)
{
    PolicyLoaded = TRUE;
    memset(PolicyOn, 0, sizeof(PolicyOn));
    PolicyAdmins = FALSE;
    PCHAR d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(PolicyIni, (PVOID *)&d, &n))) return;
    for (ULONG i = 0; i < n; i++) {
        if (i && d[i - 1] != '\n') continue;
        for (int p = 0; p < POL_COUNT; p++) {
            ULONG kl = (ULONG)strlen(Policies[p].Key);
            if (i + kl + 2 <= n && !_strnicmp(d + i, Policies[p].Key, kl) && d[i + kl] == '=') PolicyOn[p] = d[i + kl + 1] == '1';
        }
        if (i + 15 <= n && !_strnicmp(d + i, "AppliesToAdmins=", 16) && i + 16 < n) PolicyAdmins = d[i + 16] == '1';
    }
    ExFreePool(d);
}

static NTSTATUS SavePolicies(VOID)
{
    CHAR t[600];
    int n = _snprintf(t, sizeof(t), "[Policy]\r\n");
    for (int p = 0; p < POL_COUNT; p++) n += _snprintf(t + n, sizeof(t) - n, "%s=%u\r\n", Policies[p].Key, PolicyOn[p] ? 1 : 0);
    n += _snprintf(t + n, sizeof(t) - n, "AppliesToAdmins=%u\r\n", PolicyAdmins ? 1 : 0);
    return IoWriteWholeFile(PolicyIni, t, (ULONG)n);
}

static BOOLEAN Applies(int p)
{
    if (!PolicyLoaded) LoadPolicies();
    return PolicyOn[p] && (PolicyAdmins || !ShIsAdmin());
}

static VOID Refused(VOID)
{
    ShErrorBox(NULL, "Restrictions", "Your organization has turned this off on this computer.\n\nAsk your IT department if you need it.");
}

/* ShLaunchProgram asks before it starts anything */
BOOLEAN ShPolicyAllows(const SH_PROGRAM *p)
{
    if (!p || !p->Exe) return TRUE;
    BOOLEAN no = FALSE;
    if (!_stricmp(p->Exe, "cmd.exe")) no = Applies(POL_NOCMD);
    else if (!_stricmp(p->Exe, "taskmgr.exe")) no = Applies(POL_NOTASKMGR);
    else if (!_stricmp(p->Exe, "personalize") || !_stricmp(p->Exe, "colors") || !_stricmp(p->Exe, "background") ||
             !_stricmp(p->Exe, "themecreator.exe")) no = Applies(POL_NOTHEMES) || (p->Category == PC_CONTROL && Applies(POL_NOCPL));
    else if (!_stricmp(p->Exe, "control.exe") || (p->Category == PC_CONTROL && _stricmp(p->Exe, "gpedit.msc"))) no = Applies(POL_NOCPL);
    else if (p->Category == PC_GAMES) no = Applies(POL_NOGAMES);
    if (no) { DbgPrint("Policy: %s is turned off\n", p->Exe); Refused(); }
    return !no;
}

BOOLEAN ShPolicyBlocksRun(VOID)
{
    if (!Applies(POL_NORUN)) return FALSE;
    Refused();
    return TRUE;
}

/* ================================================================ Policy Editor */
enum { PE_CHECK = EL_FIRST, PE_ADMINS = EL_FIRST + POL_COUNT, PE_SAVE, PE_CLOSE };
static BOOLEAN PendOn[POL_COUNT], PendAdmins;
static CHAR PeNote[160];

static RECT PeRow(RECT c, int i) { return MakeRect(c.left + 20, c.top + 92 + i * 52, c.right - c.left - 40, 46); }
static RECT PeButton(RECT c, int i) { return MakeRect(c.right - 20 - (2 - i) * 112 + 8, c.bottom - 40, 104, 28); }

static VOID PePaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    BOOLEAN admin = ShIsAdmin();
    GdiFillRect(s, c, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 64), RGB(244, 247, 252), RGB(226, 234, 246));
    if (ShIcons.Policy) GdiDrawImageScaled(s, ShIcons.Policy, MakeRect(c.left + 16, c.top + 8, 48, 48), 255);
    FontDraw(s, Apxw.FontUiBold, c.left + 76, c.top + 28, "Local Computer Policy", Ink);
    FontDraw(s, Apxw.FontUi, c.left + 76, c.top + 48, admin ? "Turn things off for the people who use this computer." :
             "Only an administrator can change these.", Grey);
    FontDraw(s, Apxw.FontSmall, c.left + 20, c.top + 84, "User Configuration > Administrative Templates", Grey);
    for (int i = 0; i < POL_COUNT; i++) {
        RECT r = PeRow(c, i);
        if (w->Hot == PE_CHECK + i && admin) GdiFillRect(s, r, RGB(238, 244, 252));
        ShDrawCheckbox(s, r.left + 6, r.top + 8, PendOn[i], w->Hot == PE_CHECK + i && admin);
        FontDraw(s, Apxw.FontUiBold, r.left + 30, r.top + 20, Policies[i].Name, admin ? Ink : Grey);
        FontDrawFit(s, Apxw.FontSmall, r.left + 30, r.top + 38, Policies[i].Detail, Grey, r.right - r.left - 40);
        FontDraw(s, Apxw.FontSmall, r.right - 70, r.top + 20, PendOn[i] ? "Enabled" : "Not set", PendOn[i] ? RGB(30, 120, 60) : Grey);
    }
    RECT ar = PeRow(c, POL_COUNT);
    ar.top += 10;
    GdiFillRect(s, MakeRect(c.left + 20, ar.top - 6, c.right - c.left - 40, 1), Line);
    ShDrawCheckbox(s, ar.left + 6, ar.top + 8, PendAdmins, w->Hot == PE_ADMINS && admin);
    FontDraw(s, Apxw.FontUi, ar.left + 30, ar.top + 20, "Apply to administrators too", admin ? Ink : Grey);
    FontDraw(s, Apxw.FontSmall, ar.left + 30, ar.top + 38, "Off: administrators keep everything, as with Windows' default.", Grey);
    if (PeNote[0]) FontDrawFit(s, Apxw.FontUi, c.left + 20, c.bottom - 20, PeNote, RGB(30, 120, 60), c.right - c.left - 270);
    ShDrawButton(s, PeButton(c, 0), "Save", w->Hot == PE_SAVE, w->Pressed == PE_SAVE);
    ShDrawButton(s, PeButton(c, 1), "Close", w->Hot == PE_CLOSE, w->Pressed == PE_CLOSE);
}

static int PeHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < POL_COUNT; i++) { r = PeRow(c, i); if (PtInRect(&r, x, y)) return PE_CHECK + i; }
    r = PeRow(c, POL_COUNT); r.top += 10; if (PtInRect(&r, x, y)) return PE_ADMINS;
    for (int i = 0; i < 2; i++) { r = PeButton(c, i); if (PtInRect(&r, x, y)) return PE_SAVE + i; }
    return 0;
}

static VOID PeClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    BOOLEAN admin = ShIsAdmin();
    if (id >= PE_CHECK && id < PE_CHECK + POL_COUNT && admin) { PendOn[id - PE_CHECK] = !PendOn[id - PE_CHECK]; PeNote[0] = 0; }
    else if (id == PE_ADMINS && admin) { PendAdmins = !PendAdmins; PeNote[0] = 0; }
    else if (id == PE_SAVE) {
        if (!admin) { ShErrorBox(w, "Policy Editor", "Only an administrator can change the policy."); return; }
        memcpy(PolicyOn, PendOn, sizeof(PolicyOn));
        PolicyAdmins = PendAdmins;
        PolicyLoaded = TRUE;
        NTSTATUS st = SavePolicies();
        int n = 0;
        for (int i = 0; i < POL_COUNT; i++) n += PolicyOn[i];
        if (NT_SUCCESS(st)) _snprintf(PeNote, sizeof(PeNote), "Saved: %d polic%s in effect.", n, n == 1 ? "y" : "ies");
        else _snprintf(PeNote, sizeof(PeNote), "In effect until restart (C: isn't writable: %08X).", st);
        DbgPrint("Policy: %d in effect%s\n", n, PolicyAdmins ? " (administrators too)" : "");
    }
    else if (id == PE_CLOSE) { ShCloseWindow(w); return; }
    ShInvalidateWindow(w);
}

static VOID PeOpened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    LoadPolicies();
    memcpy(PendOn, PolicyOn, sizeof(PendOn));
    PendAdmins = PolicyAdmins;
    PeNote[0] = 0;
}

/* ================================================================ System Inventory */
#define INV_MAX 160
typedef struct { CHAR Key[40]; CHAR Value[120]; BOOLEAN Head; } INV_ROW;
static INV_ROW *Inv;
static int InvCount, InvTop;
static CHAR InvNote[200];
enum { IV_REFRESH = EL_FIRST, IV_SAVE, IV_COPY, IV_LIST };

static VOID Head(PCSTR t) { if (InvCount < INV_MAX) { memset(&Inv[InvCount], 0, sizeof(INV_ROW)); strncpy(Inv[InvCount].Key, t, 39); Inv[InvCount++].Head = TRUE; } }
static VOID Row(PCSTR k, PCSTR Format, ...)
{
    if (InvCount >= INV_MAX) return;
    INV_ROW *r = &Inv[InvCount++];
    memset(r, 0, sizeof(*r));
    strncpy(r->Key, k, sizeof(r->Key) - 1);
    va_list ap;
    va_start(ap, Format);
    _vsnprintf(r->Value, sizeof(r->Value), Format, ap);
    va_end(ap);
}
static VOID SizeText(PCHAR b, ULONG n, ULONGLONG v)
{
    if (v >= (1ull << 30)) _snprintf(b, n, "%u.%u GB", (ULONG)(v >> 30), (ULONG)((v % (1ull << 30)) * 10 >> 30));
    else _snprintf(b, n, "%u MB", (ULONG)(v >> 20));
}
static PCSTR Ip(ULONG a, PCHAR b) { _snprintf(b, 16, "%u.%u.%u.%u", (a >> 24) & 255, (a >> 16) & 255, (a >> 8) & 255, a & 255); return b; }

static VOID Collect(VOID)
{
    InvCount = 0;
    InvTop = 0;
    CHAR a[64], b[64];
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    Head("System");
    Row("Computer name", "%s", ShComputerName[0] ? ShComputerName : "APEXOS-PC");
    Row("Operating system", "%s (%s), Milestone %s", ShEditionName(), APEX_BITS == 64 ? "x86-64" : "x86", APEX_MILESTONE_STR);
    Row("Version", "%u.%u build %u", APEX_VERSION_MAJOR, APEX_VERSION_MINOR, NtBuildNumber);
    Row("Signed in", "%s%s", ShUserName[0] ? ShUserName : "(nobody)", ShIsAdmin() ? " (administrator)" : "");
    ULONG up = (ULONG)(KeQueryTickCount() / 1000);
    Row("Up for", "%u h %u min", up / 3600, up / 60 % 60);
    Row("Collected", "%u/%u/%u %u:%02u", tf.Month, tf.Day, tf.Year, tf.Hour, tf.Minute);
    Head("Hardware");
    Row("Processor", "%s", KeProcessorInfo.BrandString);
    Row("Processors", "%u logical, %u working", KeProcessorInfo.ProcessorCount, KeProcessorInfo.ProcessorsOnline);
    Row("Memory", "%u MB", MmStatistics.InstalledMegabytes);
    Row("Display", "%s, %u x %u", Apxw.Video.AdapterName, Apxw.Video.Width, Apxw.Video.Height);
    STORAGE_DEVICE_SUMMARY st[8];
    ULONG nd = KeHasBootOption("/NODISK") ? 0 : IoQueryStorageDevices(st, 8);
    for (ULONG i = 0; i < nd; i++) {
        SizeText(a, sizeof(a), st[i].SizeBytes);
        _snprintf(b, sizeof(b), "Disk %u", i);
        Row(b, "%s, %s", st[i].Model[0] ? st[i].Model : "Disk drive", st[i].Type == FILE_DEVICE_CD_ROM ? "CD/DVD drive" : a);
    }
    Head("Drives");
    for (WCHAR L = 'A'; L <= 'Z'; L++) {
        ULONG kind = IoQueryDriveKind(L);
        if (kind == DRIVE_KIND_NONE) continue;
        WCHAR root[] = L"X:\\";
        root[0] = L;
        HANDLE h;
        CHAR k[8];
        _snprintf(k, sizeof(k), "%c:", (CHAR)L);
        PCSTR what = kind == DRIVE_KIND_CDROM ? "CD-ROM" : kind == DRIVE_KIND_FLOPPY ? "Floppy" : kind == DRIVE_KIND_REMOVABLE ? "Removable" :
                     kind == DRIVE_KIND_SHARED ? "Shared folder" : "Fixed disk";
        if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) { Row(k, "%s, no media", what); continue; }
        FILE_FS_SIZE_INFORMATION si;
        if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation))) {
            ULONGLONG cl = (ULONGLONG)si.SectorsPerAllocationUnit * si.BytesPerSector;
            SizeText(a, sizeof(a), si.TotalAllocationUnits.QuadPart * cl);
            SizeText(b, sizeof(b), si.AvailableAllocationUnits.QuadPart * cl);
            Row(k, "%s, %s (%s free)", what, a, b);
        } else Row(k, "%s", what);
        ZwClose(h);
    }
    Head("Network");
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    if (!nc.Present) Row("Adapter", "None");
    else {
        Row("Adapter", "%s", nc.AdapterName);
        Row("MAC address", "%02X:%02X:%02X:%02X:%02X:%02X", nc.Mac[0], nc.Mac[1], nc.Mac[2], nc.Mac[3], nc.Mac[4], nc.Mac[5]);
        Row("IP address", "%s", nc.Configured ? Ip(nc.Address, a) : "Not configured");
        if (nc.Configured) { Row("Gateway", "%s", Ip(nc.Gateway, a)); Row("DNS server", "%s", Ip(nc.Dns[0], b)); }
    }
    Head("Installed programs");
    int progs = 0;
    for (ULONG i = 0; i < ShProgramCount; i++)
        if (ShPrograms[i].Path) { Row(ShPrograms[i].Name, "%s", ShPrograms[i].Description ? ShPrograms[i].Description : ""); progs++; }
    if (!progs) Row("(none)", "Only what comes with ApexOS 2003");
    Head("Accounts");
    for (ULONG i = 0; i < ShAccountCount; i++)
        Row(ShAccounts[i].Name, "%s, %s", ShAccounts[i].Admin ? "Administrator" : "Standard user", ShAccountHasPassword((int)i) ? "has a password" : "no password");
    if (!ShAccountCount) Row("(none)", "Running from the disc");
    Head("Management");
    if (!PolicyLoaded) LoadPolicies();
    int on = 0;
    for (int i = 0; i < POL_COUNT; i++) if (PolicyOn[i]) { Row("Policy", "%s", Policies[i].Name); on++; }
    if (!on) Row("Policies", "None in effect");
    {
        PCHAR d;
        ULONG n;
        BOOLEAN on = FALSE;
        if (NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\rdp.ini", (PVOID *)&d, &n))) {
            for (ULONG i = 0; i + 9 <= n; i++) if (!_strnicmp(d + i, "Enabled=1", 9)) on = TRUE;
            ExFreePool(d);
        }
        Row("Remote Desktop", "%s", on ? "On: others can connect (port 3390)" : "Off");
    }
    Row("Desktop background", "%s", ShWallpaperLocked() ? "Managed: the ApexOS 2003 background" : "The user's choice");
}

static BOOLEAN ReportText(PCHAR t, ULONG Size, PULONG Len)
{
    ULONG n = (ULONG)_snprintf(t, Size, "ApexOS 2003 System Inventory\r\n=======================\r\n");
    for (int i = 0; i < InvCount && n + 200 < Size; i++) {
        if (Inv[i].Head) n += (ULONG)_snprintf(t + n, Size - n, "\r\n[%s]\r\n", Inv[i].Key);
        else n += (ULONG)_snprintf(t + n, Size - n, "%-22s %s\r\n", Inv[i].Key, Inv[i].Value);
    }
    *Len = n;
    return TRUE;
}

static RECT IvList(RECT c) { return (RECT){ c.left + 12, c.top + 72, c.right - 12, c.bottom - 30 }; }
static RECT IvButton(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 128 + 8, c.top + 22, 120, 28); }
static int IvRows(RECT c) { RECT l = IvList(c); return MAX(1, (int)((l.bottom - l.top) / 22)); }

static VOID IvPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 64), RGB(244, 247, 252), RGB(226, 234, 246));
    if (ShIcons.Inventory) GdiDrawImageScaled(s, ShIcons.Inventory, MakeRect(c.left + 14, c.top + 8, 48, 48), 255);
    FontDraw(s, Apxw.FontUiBold, c.left + 72, c.top + 28, "System Inventory", Ink);
    FontDrawFit(s, Apxw.FontUi, c.left + 72, c.top + 48, "This computer, for the IT department", Grey, IvButton(c, 0).left - c.left - 80);
    static const PCSTR btn[3] = { "Refresh", "Save report...", "Copy" };
    for (int i = 0; i < 3; i++) ShDrawButton(s, IvButton(c, i), btn[i], w->Hot == IV_REFRESH + i, w->Pressed == IV_REFRESH + i);
    RECT l = IvList(c);
    GdiRoundFrame(s, InflateRectR(l, 1), 0, Line);
    int rows = IvRows(c);
    for (int i = 0; i < rows && InvTop + i < InvCount; i++) {
        const INV_ROW *r = &Inv[InvTop + i];
        LONG y = l.top + i * 22;
        if (r->Head) {
            GdiFillRect(s, MakeRect(l.left, y, l.right - l.left, 22), RGB(236, 242, 250));
            FontDraw(s, Apxw.FontUiBold, l.left + 8, y + 16, r->Key, RGB(30, 70, 140));
        } else {
            FontDrawFit(s, Apxw.FontUi, l.left + 16, y + 16, r->Key, Grey, 200);
            FontDrawFit(s, Apxw.FontUi, l.left + 230, y + 16, r->Value, Ink, l.right - l.left - 240);
        }
    }
    if (InvCount > rows) {                                      /* where in the list */
        LONG th = MAX(20, (l.bottom - l.top) * rows / InvCount), ty = l.top + (l.bottom - l.top - th) * InvTop / MAX(InvCount - rows, 1);
        GdiFillRect(s, MakeRect(l.right - 6, ty, 4, th), RGB(180, 190, 204));
    }
    FontDrawFit(s, Apxw.FontSmall, c.left + 12, c.bottom - 10, InvNote[0] ? InvNote : "Scroll with the wheel.", Grey, c.right - c.left - 24);
}

static int IvHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 3; i++) { RECT r = IvButton(c, i); if (PtInRect(&r, x, y)) return IV_REFRESH + i; }
    RECT l = IvList(c);
    return PtInRect(&l, x, y) ? IV_LIST : 0;
}

static VOID IvSaved(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, 32768, 'vnIT');
    if (!t) return;
    ULONG n;
    ReportText(t, 32768, &n);
    NTSTATUS st = IoWriteWholeFile(Path, t, n);
    ExFreePool(t);
    CHAR p[260];
    ShUtf16ToUtf8(p, sizeof(p), Path, (ULONG)wcslen(Path));
    if (NT_SUCCESS(st)) { _snprintf(InvNote, sizeof(InvNote), "Saved to %s", p); ShFilesChanged(); }
    else _snprintf(InvNote, sizeof(InvNote), "The report couldn't be saved (%08X).", st);
    ShInvalidateWindow(&InventoryWindow);
}

static VOID IvClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == IV_REFRESH) { Collect(); strcpy(InvNote, "Collected again."); }
    else if (id == IV_SAVE) {
        WCHAR dir[260], name[96];
        if (!ShGetUserFolder(L"Documents", dir, ARRAYSIZE(dir), TRUE)) wcscpy(dir, L"C:\\");
        _snwprintf(name, ARRAYSIZE(name), L"Inventory-%S.txt", ShComputerName[0] ? ShComputerName : "APEXOS-PC");
        ShFileDialogEx(w, TRUE, "Save report", dir, name, L".txt", "Text files", IvSaved, NULL);
    } else if (id == IV_COPY) {
        PCHAR t = ExAllocatePoolWithTag(NonPagedPool, 32768, 'vnIT');
        if (t) {
            ULONG n;
            ReportText(t, 32768, &n);
            ShSetClipboardText(t, n);
            ExFreePool(t);
            strcpy(InvNote, "The report is on the Clipboard.");
        }
    }
    ShInvalidateWindow(w);
}

static VOID IvWheel(PSHWINDOW w, LONG Delta)
{
    int rows = IvRows(ShClientRect(w));
    InvTop = CLAMP(InvTop - Delta / 40, 0, MAX(InvCount - rows, 0));
    ShInvalidateWindow(w);
}

static VOID IvOpened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Collect(); InvNote[0] = 0; }

/* ================================================================ */
VOID ItToolsInitialize(VOID)
{
    RECT wa = ShWorkArea();
    Inv = ExAllocatePoolZero(NonPagedPool, sizeof(INV_ROW) * INV_MAX, 'vnIT');
    SHWINDOW *w = &InventoryWindow;
    w->Title = "System Inventory";
    w->Icon = ShIcons.Inventory16;
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - 720) / 2, wa.top + 30, 720, 560);
    w->MinW = 600;
    w->MinH = 400;
    w->Paint = IvPaint;
    w->HitTest = IvHitTest;
    w->Click = IvClick;
    w->Wheel = IvWheel;
    w->Opened = IvOpened;

    w = &PolicyWindow;
    w->Title = "Policy Editor";
    w->Icon = ShIcons.Policy16;
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - 640) / 2 + 30, wa.top + 50, 640, 92 + (POL_COUNT + 1) * 52 + 110);
    w->FixedSize = TRUE;
    w->Paint = PePaint;
    w->HitTest = PeHitTest;
    w->Click = PeClick;
    w->Opened = PeOpened;
}
