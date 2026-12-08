/*
 * programs.c - the list of programs and settings pages ApexOS has, and
 * starting them by name. The start menu (All Programs, search, recently
 * used), Task Manager's New Task, the Run dialog and the Command Prompt's
 * START command all go through here, like Windows' App Paths.
 */
#include "shell.h"
#include "asp.h"

static VOID OpenSystem(VOID) { ShOpenWindow(&SysCheckWindow); }
static VOID MagnifierStart(VOID) { ShSetMagnifier(Apxw.Zoom > 100 ? 100 : 200); }      /* Milestone 37 */
static VOID OpenLiveSetup(VOID) { ShRunProgramFile(L"\\SystemRoot\\EXTRAS\\LIVE\\SETUP.EXE", NULL, FALSE); }   /* Milestone 32 */
static VOID OpenNetChooser(VOID) { ShShowNetworkChooser(); }                          /* Milestone 25 */
static VOID OpenDiskMgmt(VOID) { AdminToolsShow(0); }
static VOID OpenEventViewer(VOID) { AdminToolsShow(1); }
static VOID OpenDisplayBack(VOID) { DisplayOpenAt(1); }             /* Apex99: Display Properties, Apex97's */
static VOID OpenDisplayColors(VOID) { DisplayOpenAt(3); }
static VOID OpenDisplaySaver(VOID) { DisplayOpenAt(2); }

static const SH_PROGRAM BuiltIn[] = {
    /* first of the Explorer windows' programs, so they all sit on its taskbar button, like Windows 7's */
    { "Apex Explorer", "fileexplorer.exe", "Your files and folders", &ShIcons.Folder, &ExplorerWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Computer", "explorer.exe", "Browse drives, folders and files", &ShIcons.Pc, &ExplorerWindow, NULL, PC_MAIN, FALSE },
    { "Apex Internal PC", "vpc.exe", "Virtual PCs: run ApexOS 2003, Windows 9x or NT, MS-DOS or Linux in a window", &ShIcons.Vpc, &IpcWindow, NULL, PC_ACCESSORIES, FALSE },
    { "ApexZIP", "apexzip.exe", "Make .zip archives, and open and extract them", &ShIcons.Zip, &ApexZipWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Notepad", "notepad.exe", "Write and edit text files", &ShIcons.Notepad, &NotepadWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Apex Paint", "mspaint.exe", "Draw and edit pictures", &ShIcons.Paint, &PaintWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Apex Thundershock", "iexplore.exe", "Browse the web: search, read and follow links", &ShIcons.Browser, &BrowserWindow, NULL, PC_MAIN, FALSE },
    { "Picture and Fax Viewer", "photos.exe", "Look at your pictures, and the Sample Pictures", &ShIcons.Photos, &PhotosWindow, NULL, PC_MAIN, FALSE },
    { "Apex Media Center", "ehshell.exe", "Your pictures, music and videos on the big screen", &ShIcons.MediaCenter, &MediaCenterWindow, NULL, PC_MAIN, FALSE },
    { "Apex Mail", "apexmail.exe", "Read and write e-mail", &ShIcons.Mail, &MailWindow, NULL, PC_MAIN, FALSE },
    { "Media Player", "wmplayer.exe", "Play music: WAV files and the Sample Music", &ShIcons.Media, &MediaPlayerWindow, NULL, PC_MAIN, FALSE },
    { "Command Prompt", "cmd.exe", "Type commands: dir, cd, copy, type...", &ShIcons.Cmd, &CmdWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Solitaire", "sol.exe", "Klondike: build each suit from Ace to King", &ShIcons.Cards, &SolitaireWindow, NULL, PC_GAMES, FALSE },
    { "FreeCell", "freecell.exe", "Move every card home, with four free cells to help", &ShIcons.Cards, &FreeCellWindow, NULL, PC_GAMES, FALSE },
    { "Apex Update", "wuapp.exe", "Get the latest updates for ApexOS 2003", &ShIcons.Network, &ApexUpdateWindow, NULL, PC_MAIN, FALSE },
    { "Help and Support", "helpctr.exe", "Help topics, tasks and articles about ApexOS 2003", &ShIcons.MbQuestion, &HelpCenterWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Tour ApexOS 2003", "tourstart.exe", "A quick look at what's new in ApexOS 2003", &ShIcons.Pc, &TourWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Security Center", "wscui.cpl", "The firewall, Automatic Updates and virus protection at a glance", &ShIcons.Shield, &SecurityCenterWindow, NULL, PC_CONTROL, FALSE },
    { "3D Pinball", "pinball.exe", "3D Pinball for Windows - Space Cadet (needs the game files from Windows XP)", &ShIcons.Pinball, &PinballWindow, NULL, PC_GAMES, FALSE },
    { "Mahjong", "mahjong.exe", "Take the tiles off in matching pairs", &ShIcons.Cards, &MahjongWindow, NULL, PC_GAMES, FALSE },
    { "Files and Settings Transfer Wizard", "migwiz.exe", "Move your files and settings from your old computer", &ShIcons.Pc, &FastWizWindow, NULL, PC_SYSTEM, FALSE },
    { "CD Writing Wizard", "cdburn.exe", "Write the files waiting for the CD", &ShIcons.Cd, &CdWizWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Search", "search", "Find files and folders on this computer", &ShIcons.Folder, &SearchCompWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Spider Solitaire", "spider.exe", "Build runs from king to ace with two decks", &ShIcons.Cards, &SpiderWindow, NULL, PC_GAMES, FALSE },
    { "Hearts", "mshearts.exe", "Don't take the hearts or the queen of spades", &ShIcons.Cards, &HeartsWindow, NULL, PC_GAMES, FALSE },
    { "War", "war.exe", "The card game: the higher card takes both", &ShIcons.Cards, &WarWindow, NULL, PC_GAMES, FALSE },
    { "Minesweeper", "winmine.exe", "Clear the field without hitting a mine", &ShIcons.Mine, &MineWindow, NULL, PC_GAMES, FALSE },
    { "Task Manager", "taskmgr.exe", "See running programs and how busy the computer is", &ShIcons.TaskMgr, &TaskManagerWindow, NULL, PC_SYSTEM, FALSE },
    { "Administrative Tools", "admintools", "Disk Management, Event Viewer, network tests and maintenance", &ShIcons.Admin, &AdminToolsWindow, NULL, PC_SYSTEM, FALSE },
    { "Disk Management", "diskmgmt.msc", "Disks, partitions and volumes", &ShIcons.Hdd, NULL, OpenDiskMgmt, PC_CONTROL, FALSE },
    { "Device Manager", "devmgmt.msc", "The computer's devices by type, and whether they're working", &ShIcons.Hardware, &DeviceManagerWindow, NULL, PC_CONTROL, FALSE },
    { "Event Viewer", "eventvwr.exe", "The system's event log: errors, warnings and information", &ShIcons.Events, NULL, OpenEventViewer, PC_CONTROL, FALSE },
    { "Theme Creator", "themecreator.exe", "Make your own theme and share it as a .apxtheme file", &ShIcons.Palette, &ThemeCreatorWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Connect to a Network", "netconnect", "Wired and wireless networks in range: connect or disconnect", &ShIcons.Network, NULL, OpenNetChooser, PC_MAIN, FALSE },
    { "Apex Security", "apexsec.exe", "Antivirus: scan for threats, quarantine, real-time protection", &ShIcons.Security, &SecurityWindow, NULL, PC_SYSTEM, FALSE },
    { "System Restore", "rstrui.exe", "Undo system changes with a restore point", &ShIcons.CPanel, &SystemRestoreWindow, NULL, PC_SYSTEM, FALSE },
    { "About ApexOS 2003", "apxver.exe", "The version of ApexOS 2003, and who it's licensed to", &ShIcons.Pc, &ApxVerWindow, NULL, PC_SYSTEM, FALSE },
    { "System Information", "msinfo32.exe", "Your computer's hardware and status", &ShIcons.Pc, NULL, OpenSystem, PC_SYSTEM, FALSE },
    { "Control Panel", "control.exe", "Display, background, sounds, taskbar...", &ShIcons.CPanel, &ControlPanelWindow, NULL, PC_MAIN, FALSE },
    { "Garbage Bin", "garbage", "Deleted files, until you empty it", &ShIcons.Garbage, &GarbageWindow, NULL, PC_SYSTEM, FALSE },
    { "Server Manager", "servermanager.exe", "This server's roles: file shares, the web site and remote administration", &ShIcons.Server, &ServerManagerWindow, NULL, PC_SYSTEM, FALSE },
    { "SysAdmin Console", "sysadmin.exe", "Look after ApexOS 2003 Servers on your network: roles, events, sessions, restart", &ShIcons.SysAdmin, &SysAdminWindow, NULL, PC_SYSTEM, FALSE },
    { "Apex Server Connect", "srvconnect.exe", "Open an ApexOS 2003 Server's shared folders: browse, download and upload", &ShIcons.Connect, &ServerConnectWindow, NULL, PC_MAIN, FALSE },
    { "Get Apex Live", "livesetup", "Film Editor, Slideshow, Journal Writer, Chat and more: pick the ones you want", &ShIcons.Setup, NULL, OpenLiveSetup, PC_ACCESSORIES, FALSE },
    /* Milestone 38: ApexOS Enterprise's and Embedded's */
    { "Remote Desktop Connection", "mstsc.exe", "See and use another ApexOS 2003 Enterprise computer's desktop over the network", &ShIcons.Rdp, &RdpWindow, NULL, PC_ACCESSORIES, FALSE },
    { "System Inventory", "inventory.exe", "This computer's hardware, programs and settings, as a report for IT", &ShIcons.Inventory, &InventoryWindow, NULL, PC_SYSTEM, FALSE },
    { "Policy Editor", "gpedit.msc", "Turn off things standard users may not use: Command Prompt, Control Panel, Run...", &ShIcons.Policy, &PolicyWindow, NULL, PC_SYSTEM, FALSE },
    /* Milestone 39: ApexOS Educator's and Student's */
    { "Classroom", "classroom.exe", "See every computer in the lab, lock them, send messages and websites, take one over", &ShIcons.Classroom, &ClassroomWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Classroom Settings", "classjoin", "The class this computer is in, so its teacher can see it", &ShIcons.Classroom, &ClassSettingsWindow, NULL, PC_CONTROL, FALSE },
    { "Theater POS", "theaterpos.exe", "Sell movie tickets and snacks: ApexOS 2003 Embedded's sample point of sale", &ShIcons.Pos, &PosWindow, NULL, PC_MAIN, FALSE },
    { "Install ApexOS 2003", "setup.exe", "Put ApexOS 2003 on this computer's hard disk", &ShIcons.Setup, &SetupWindow, NULL, PC_SYSTEM, TRUE },
    /* settings pages */
    { "Desktop Themes", "personalize", "Wallpaper, colors and sounds that go together", &ShIcons.Themes, &DesktopThemesWindow, NULL, PC_CONTROL, FALSE },
    { "Display", "desk.cpl", "Wallpaper, screen saver, colors and screen area", &ShIcons.Display, NULL, OpenDisplayBack, PC_CONTROL, FALSE },
    { "Display: Colors", "colors", "The colors of the desktop, title bars and 3D objects", &ShIcons.Palette, NULL, OpenDisplayColors, PC_CONTROL, FALSE },
    { "Display: Screen Saver", "scrnsave", "Pick a screen saver and when it starts", &ShIcons.ScrSave, NULL, OpenDisplaySaver, PC_CONTROL, FALSE },
    { "Programs and Features", "appwiz.cpl", "Uninstall programs you've installed, like Apex Office", &ShIcons.Setup, &AppWizWindow, NULL, PC_CONTROL, FALSE },
    { "Network", "ncpa.cpl", "Network adapters, your IP address and connection status", &ShIcons.Network, &NetworkWindow, NULL, PC_CONTROL, FALSE },
    { "Sounds and Multimedia", "mmsys.cpl", "Sound schemes, event sounds and volume", &ShIcons.Speaker, &SoundsWindow, NULL, PC_CONTROL, FALSE },
    { "User Accounts", "nusrmgr.cpl", "Accounts, passwords and pictures", &ShIcons.Users, &UserAccountsWindow, NULL, PC_CONTROL, FALSE },
    { "Apex Firewall", "firewall.cpl", "What other computers may connect to", &ShIcons.Shield, &FirewallWindow, NULL, PC_CONTROL, FALSE },
    { "Devices and Printers", "control printers", "Printers, the PDF printer and network printers", &ShIcons.Pc, &PrintersWindow, NULL, PC_CONTROL, FALSE },
    { "Game Controllers", "joy.cpl", "Joysticks and gamepads, and testing them", &ShIcons.Mouse, &GameCtlWindow, NULL, PC_CONTROL, FALSE },
    { "Mouse", "main.cpl", "Pointer speed, precision, buttons and double-click", &ShIcons.Mouse, &MousePropsWindow, NULL, PC_CONTROL, FALSE },
    { "Login Screen", "logonui", "The Welcome screen or the Log On box, and the login screen's background", &ShIcons.Users, &LogonStyleWindow, NULL, PC_CONTROL, FALSE },
    { "Speech", "sapi.cpl", "The voice programs and Narrator speak with, and how fast", &ShIcons.Speaker, &SpeechWindow, NULL, PC_CONTROL, FALSE },
    { "Ease of Access Center", "utilman", "Magnifier, high contrast and the On-Screen Keyboard", &ShIcons.Ease, &EaseWindow, NULL, PC_CONTROL, FALSE },
    { "On-Screen Keyboard", "osk", "Type with the mouse", &ShIcons.Ease, &OskWindow, NULL, PC_ACCESSORIES, FALSE },
    { "Magnifier", "magnify", "Make part of the screen bigger", &ShIcons.Ease, NULL, MagnifierStart, PC_ACCESSORIES, FALSE },
    { "Multitasking", "multitasking", "Virtual desktops and hot corners", &ShIcons.Taskbar, &MultitaskWindow, NULL, PC_CONTROL, FALSE },
    { "Date and Time", "timedate.cpl", "The time zone, daylight saving time and internet time", &ShIcons.Clock, &DateTimeWindow, NULL, PC_CONTROL, FALSE },
    { "Taskbar and Start Menu", "taskbar", "Auto-hide, button size, location and clock", &ShIcons.Taskbar, &TaskbarPropsWindow, NULL, PC_CONTROL, FALSE },
};
SH_PROGRAM ShPrograms[SH_MAX_PROGRAMS];
ULONG ShProgramCount;
ULONG ShProgramUses[SH_MAX_PROGRAMS];               /* for the start menu's recently used list */

VOID ShLoadInstalledPrograms(VOID);                 /* installed.c */

VOID ShProgramsInitialize(VOID)
{
    memcpy(ShPrograms, BuiltIn, sizeof(BuiltIn));
    ShProgramCount = ARRAYSIZE(BuiltIn);
    ShLoadInstalledPrograms();
}

/* the optional parts Setup lets you leave out (setup.ini Components=) */
static PCSTR ProgramComponent(const SH_PROGRAM *p)
{
    static const struct { PCSTR Exe, Component; } map[] = {
        { "mspaint.exe", "Paint" }, { "iexplore.exe", "Browser" }, { "photos.exe", "Media" }, { "wmplayer.exe", "Media" },
        { "sol.exe", "Games" }, { "winmine.exe", "Games" }, { "pinball.exe", "Games" },
    };                                  /* Administrative Tools and Apex Security aren't Setup choices: always there */
    if (!p->Exe || p->Path) return NULL;                       /* an installed program */
    for (ULONG i = 0; i < ARRAYSIZE(map); i++) if (!_stricmp(p->Exe, map[i].Exe)) return map[i].Component;
    return NULL;
}

/* what the edition (the product key) comes with: Home has no Administrative Tools; Workstation
   adds the tools for ApexOS Servers; Server is bare: no games, Paint, Photos, Media or Browser;
   Starter (Milestone 30) has the essentials only: no Photos or Pinball, no Administrative Tools */
static int ProgramFeature(const SH_PROGRAM *p)
{
    static const struct { PCSTR Exe; int Feature; } map[] = {
        { "mspaint.exe", FEAT_DESKTOP_APPS }, { "iexplore.exe", FEAT_BROWSER }, { "photos.exe", FEAT_FULL_DESKTOP },
        { "wmplayer.exe", FEAT_DESKTOP_APPS }, { "sol.exe", FEAT_DESKTOP_APPS }, { "winmine.exe", FEAT_DESKTOP_APPS },
        { "pinball.exe", FEAT_FULL_DESKTOP },
        { "admintools", FEAT_ADMIN_TOOLS }, { "diskmgmt.msc", FEAT_ADMIN_TOOLS }, { "eventvwr.exe", FEAT_ADMIN_TOOLS },
        { "sysadmin.exe", FEAT_SYSADMIN }, { "srvconnect.exe", FEAT_SYSADMIN },
        { "servermanager.exe", FEAT_SERVER }, { "ehshell.exe", FEAT_MEDIACENTER },
        { "themecreator.exe", FEAT_ULTIMATE }, { "vpc.exe", FEAT_VIRTUAL_PC },
        { "mstsc.exe", FEAT_ENTERPRISE }, { "inventory.exe", FEAT_ENTERPRISE }, { "gpedit.msc", FEAT_ENTERPRISE },
        { "theaterpos.exe", FEAT_EMBEDDED },
        { "classroom.exe", FEAT_CLASSROOM }, { "classjoin", FEAT_STUDENT },
        { "apexzip.exe", FEAT_NOT_EMBEDDED }, { "joy.cpl", FEAT_NOT_EMBEDDED }, { "sapi.cpl", FEAT_NOT_EMBEDDED },
    };
    if (!p->Exe || p->Path) return -1;
    for (ULONG i = 0; i < ARRAYSIZE(map); i++) if (!_stricmp(p->Exe, map[i].Exe)) return map[i].Feature;
    return -1;
}

/* Apex99 keeps the programs of its era (what Windows 2000 had something like) and leaves out
   ApexOS's later ones */
static BOOLEAN NotInApex99(const SH_PROGRAM *p)
{
    static const PCSTR gone[] = { "vpc.exe", "apexzip.exe", "ehshell.exe", "themecreator.exe", "netconnect", "apexsec.exe",
                                  "servermanager.exe", "sysadmin.exe", "srvconnect.exe", "livesetup", "mstsc.exe", "inventory.exe",
                                  "gpedit.msc", "classroom.exe", "classjoin", "theaterpos.exe", "firewall.cpl", "logonui", "multitasking",
                                  };
    if (!p->Exe || p->Path) return FALSE;
    for (ULONG i = 0; i < ARRAYSIZE(gone); i++) if (!_stricmp(p->Exe, gone[i])) return TRUE;
    return FALSE;
}

BOOLEAN ShProgramAvailable(const SH_PROGRAM *p)
{
    if (NotInApex99(p)) return FALSE;
    if (p->DiscOnly && !KeHasBootOption("/BOOTMEDIA=CD")) return FALSE;
    if (p->Exe && !_stricmp(p->Exe, "livesetup")) {                   /* until Apex Live is installed (then its own Setup is listed) */
        if (!ShEditionHas(FEAT_ULTIMATE) || KeHasBootOption("/BOOTMEDIA=CD") || ShProductInstalled("Apex Live")) return FALSE;
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, L"\\SystemRoot\\EXTRAS\\LIVE\\SETUP.EXE", 0))) return FALSE;
        ZwClose(h);
        return TRUE;
    }
    int f = ProgramFeature(p);
    if (f >= 0 && !ShEditionHas((ULONG)f)) {
        /* Apex Plus brings Media Center and Theme Creator to the editions without them */
        if (f == FEAT_MEDIACENTER) return ShPlusHas(PLUS_MEDIACENTER);
        if (f == FEAT_ULTIMATE && !_stricmp(p->Exe, "themecreator.exe"))
            return ShPlusHas(PLUS_THEMECREATOR) && ShEditionHas(FEAT_FULL_DESKTOP);     /* not on Starter */
        return FALSE;
    }
    PCSTR c = ProgramComponent(p);
    return !c || ShComponentInstalled(c);
}

static BOOLEAN NameMatches(const SH_PROGRAM *p, PCSTR n)
{
    if (!_stricmp(n, p->Name) || !_stricmp(n, p->Exe)) return TRUE;
    /* "notepad" for "notepad.exe" */
    CHAR b[40];
    strncpy(b, p->Exe, sizeof(b) - 1);
    b[sizeof(b) - 1] = 0;
    SIZE_T el = strlen(b);
    if (el > 4 && !_stricmp(b + el - 4, ".exe")) { b[el - 4] = 0; return !_stricmp(b, n); }
    return FALSE;
}

const SH_PROGRAM *ShFindProgram(PCSTR Name)
{
    static const struct { PCSTR Alias, Exe; } aliases[] = {
        { "minesweeper", "winmine.exe" }, { "mine", "winmine.exe" }, { "computer", "explorer.exe" }, { "file explorer", "fileexplorer.exe" }, { "files", "fileexplorer.exe" },
        { "syscheck", "msinfo32.exe" }, { "winver", "apxver.exe" }, { "sounds", "mmsys.cpl" }, { "display", "desk.cpl" },
        { "themes", "personalize" }, { "control panel", "control.exe" }, { "setup", "setup.exe" },
        { "netplwiz", "nusrmgr.cpl" }, { "recycle bin", "garbage" }, { "paint", "mspaint.exe" }, { "solitaire", "sol.exe" }, { "music", "wmplayer.exe" }, { "pinball", "pinball.exe" }, { "pictures", "photos.exe" }, { "photo viewer", "photos.exe" }, { "mplayer", "wmplayer.exe" }, { "klondike", "sol.exe" }, { "pbrush", "mspaint.exe" }, { "trash", "garbage" }, { "users", "nusrmgr.cpl" }, { "user accounts", "nusrmgr.cpl" },
        { "mail", "apexmail.exe" }, { "email", "apexmail.exe" }, { "browser", "iexplore.exe" }, { "thundershock", "iexplore.exe" }, { "apex thundershock", "iexplore.exe" }, { "apex browser", "iexplore.exe" }, { "internet explorer", "iexplore.exe" }, { "internet", "iexplore.exe" }, { "web", "iexplore.exe" },
        { "edge", "iexplore.exe" }, { "msedge", "iexplore.exe" }, { "network", "ncpa.cpl" }, { "uninstall", "appwiz.cpl" }, { "add or remove programs", "appwiz.cpl" }, { "network connections", "ncpa.cpl" },
    };
    for (ULONG i = 0; i < ShProgramCount; i++) if (ShProgramAvailable(&ShPrograms[i]) && NameMatches(&ShPrograms[i], Name)) return &ShPrograms[i];
    for (ULONG a = 0; a < ARRAYSIZE(aliases); a++)
        if (!_stricmp(Name, aliases[a].Alias)) return ShFindProgram(aliases[a].Exe);
    return NULL;
}

static BOOLEAN FamilyAllowed;                       /* a parent said yes: this once */
static VOID LaunchAllowed(PVOID Ctx) { FamilyAllowed = TRUE; ShLaunchProgram(Ctx); FamilyAllowed = FALSE; }

VOID ShLaunchProgram(const SH_PROGRAM *p)
{
    if (!p) return;
    /* Family Controls: blocked programs, and games above the rating allowed */
    if (!FamilyAllowed && !FamilyMayRun(p->Name, p->Category == PC_GAMES, LaunchAllowed, (PVOID)p)) return;
    if (!ShPolicyAllows(p)) return;                 /* Policy Editor (ApexOS Enterprise, Milestone 38) */
    ULONG i = (ULONG)(p - ShPrograms);
    if (i < ShProgramCount && ShProgramUses[i] < 1000000) ShProgramUses[i]++;
    WCHAR home[260];
    if (p->Window == &ExplorerWindow && !_stricmp(p->Exe, "fileexplorer.exe") && ShGetUserFolder(NULL, home, ARRAYSIZE(home), FALSE))
        ExplorerOpenFolder(home);                              /* File Explorer: your own folder */
    else if (p->Window == &ExplorerWindow) ExplorerOpenNew();  /* each "Computer" is a window of its own, like Windows */
    else if (p->Window) ShOpenWindow(p->Window);
    else if (p->Open) p->Open();
    else if (p->Path) ShRunProgramFile(p->Path, NULL, FALSE);
    ShProgramsChanged();
}

/* a program name, or a file or folder path */
/* one quoted argument loses its quotes; several (a program's argument list) keep them */
static PCHAR Unquote(PCHAR Arg)
{
    ULONG al = (ULONG)strlen(Arg), quotes = 0;
    for (ULONG i = 0; i < al; i++) quotes += Arg[i] == '"';
    if (al > 1 && quotes == 2 && Arg[0] == '"' && Arg[al - 1] == '"') { Arg[al - 1] = 0; Arg++; }
    return Arg;
}

NTSTATUS ShRunProgramArgs(PCWSTR Path, PCWSTR Args, PCWSTR Document);
BOOLEAN ShLaunch(PCSTR Command)
{
    CHAR n[260];
    ULONG len = 0;
    while (*Command == ' ') Command++;
    while (Command[len] && len < sizeof(n) - 1) { n[len] = Command[len]; len++; }
    while (len && n[len - 1] == ' ') len--;
    n[len] = 0;
    /* "C:\Program Files\Game\Game.exe" arguments...: a quoted program with something after it */
    if (n[0] == '"') {
        PCHAR close = strchr(n + 1, '"');
        if (close && close[1] == ' ') {
            PCHAR arg = close + 1;
            while (*arg == ' ') arg++;
            *close = 0;
            if (*arg && n[2] == ':') {
                WCHAR exe[260], doc[260];
                RtlAnsiToUnicode(exe, ARRAYSIZE(exe), n + 1);
                WCHAR raw[260];
                RtlAnsiToUnicode(raw, ARRAYSIZE(raw), arg);
                RtlAnsiToUnicode(doc, ARRAYSIZE(doc), Unquote(arg));
                HANDLE h;
                if (!NT_SUCCESS(ZwOpenFile(&h, exe, 0))) return FALSE;
                ZwClose(h);
                ShRunProgramArgs(exe, raw, doc);
                return TRUE;
            }
            *close = '"';
        }
    }
    if (n[0] == '"' && len > 1 && n[len - 1] == '"') { memmove(n, n + 1, len - 2); n[len - 2] = 0; }
    if (!n[0]) return FALSE;
    /* a web address, or "iexplore <address>" */
    if (!_strnicmp(n, "http://", 7) || !_strnicmp(n, "https://", 8) || !_strnicmp(n, "www.", 4)) { BrowserOpenUrl(n); return TRUE; }
    PCHAR sp = strchr(n, ' ');
    if (sp) {
        *sp = 0;
        const SH_PROGRAM *bp = ShFindProgram(n);
        if (bp && bp->Window == &BrowserWindow) { ShProgramUses[bp - ShPrograms]++; BrowserOpenUrl(sp + 1); return TRUE; }
        if (bp && bp->Path) {                            /* "write C:\letter.rtf" */
            PCHAR arg = sp + 1;
            while (*arg == ' ') arg++;
            arg = Unquote(arg);
            WCHAR w[260];
            RtlAnsiToUnicode(w, ARRAYSIZE(w), arg);
            ShProgramUses[bp - ShPrograms]++;
            ShRunProgramFile(bp->Path, w, FALSE);
            return TRUE;
        }
        *sp = ' ';
    }
    const SH_PROGRAM *p = ShFindProgram(n);
    if (p) { ShLaunchProgram(p); return TRUE; }
    if (n[1] == ':') {
        /* "C:\folder\PROGRAM.EXE document": a program with a file to open */
        for (PCHAR q = n; *q; q++) {
            if (_strnicmp(q, ".exe ", 5)) continue;
            q[4] = 0;
            PCHAR arg = q + 5;
            while (*arg == ' ') arg++;
            WCHAR exe[260], doc[260], raw[260];
            RtlAnsiToUnicode(raw, ARRAYSIZE(raw), arg);
            arg = Unquote(arg);
            RtlAnsiToUnicode(exe, ARRAYSIZE(exe), n);
            RtlAnsiToUnicode(doc, ARRAYSIZE(doc), arg);
            ShRunProgramArgs(exe, raw, doc);
            return TRUE;
        }
    }
    if (n[1] == ':') {                                   /* a path: open it like a double-click */
        WCHAR w[260];
        RtlAnsiToUnicode(w, ARRAYSIZE(w), n);
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, w, 0))) return FALSE;
        ZwClose(h);
        ShOpenPath(NULL, w);
        return TRUE;
    }
    return FALSE;
}

/* "Run as administrator": ask first, then open the window elevated */
static VOID ElevateAnswer(PVOID Ctx, BOOLEAN Allowed)
{
    const SH_PROGRAM *p = Ctx;
    if (!Allowed) return;
    if (p->Window) p->Window->Elevated = ShCurrentAccount >= 0;
    ShLaunchProgram(p);
}

VOID ShLaunchProgramElevated(const SH_PROGRAM *p)
{
    if (!p) return;
    if (p->Window && p->Window->Open) {
        if (p->Window->Elevated) { ShLaunchProgram(p); return; }
        CHAR m[200];
        _snprintf(m, sizeof(m), "%s is already running. Close it first, then run it as administrator.", p->Name);
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(NULL, p->Name, m, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    ShElevate(p->Name, *p->Icon, ElevateAnswer, (PVOID)p);
}
