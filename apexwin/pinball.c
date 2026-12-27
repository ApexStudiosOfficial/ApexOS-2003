/*
 * pinball.c - 3D Pinball for Windows - Space Cadet, on ApexOS.
 *
 * The game itself is the decompiled source in spacecadet/ (C++, MIT licence,
 * github.com/k4zmu2a/SpaceCadetPinball). This file is its window: the menu
 * bar, keys, painting, and the bridge the C++ side uses to reach files,
 * sounds and dialogs (the Scp* and ApexPort_* functions).
 *
 * The game's pictures, sounds and music are Microsoft's and don't come with
 * ApexOS. Pinball looks for PINBALL.DAT (or Full Tilt's CADET.DAT) in
 *   X:\Program Files\Windows NT\Pinball   (where Windows XP keeps it)
 *   X:\Pinball   and   X:\    (a disc made from that folder)
 * on every drive; when it finds them on a disc it copies them to
 * C:\Program Files\Windows NT\Pinball so the disc isn't needed again.
 *
 * Everything here runs on the desktop thread: the game uses the FPU.
 */
#include "shell.h"

SHWINDOW PinballWindow;

#define BAR_H   22
#define GAME_W  600
#define GAME_H  416

/* the C++ side (spacecadet/winmain.h) */
int  ScpStart(const char* dataFolder);
void ScpStop(void);
void ScpUpdate(void);
void ScpRender(unsigned int* bits, int stride, int width, int height);
void ScpKey(int sdlKey, int down);
void ScpFocus(int has);
void ScpCommand(int command);
int  ScpState(int what);
void ScpHighScoreName(const char* name);
int  ScpWantsRestart(void);
int  ScpWantsQuit(void);
void ScpRunConstructors(void);
void ShFpuEnable(void);
enum {
    SCP_NEW_GAME = 1, SCP_LAUNCH_BALL, SCP_PAUSE, SCP_HIGH_SCORES, SCP_DEMO, SCP_EXIT,
    SCP_PLAYERS_1, SCP_PLAYERS_2, SCP_PLAYERS_3, SCP_PLAYERS_4,
    SCP_SOUNDS, SCP_MUSIC, SCP_STEREO,
    SCP_PLAYERS = 100, SCP_PAUSED, SCP_LAUNCH_OK, SCP_SCORES_OK
};
enum { CMD_ABOUT = 50, CMD_HOWTO };

static BOOLEAN GameOn, Focus;
static PSURFACE Frame;
static CHAR DataFolder[300];
static BOOLEAN KeyDown[256];
/* a table from Apex Pinball Tables (ShPinballPlayTable): its own folder, title and high scores */
static CHAR TableFolder[300], TableId[32], TableTitle[96];
static PAPXIMAGE TableIcon;
static BOOLEAN TableAsked;

/* ================================================================ the bridge */
PVOID ScpAlloc(ULONG n) { return ExAllocatePoolWithTag(NonPagedPool, n ? n : 1, 'pcpS'); }
VOID ScpFree(PVOID p) { if (p) ExFreePool(p); }

static VOID ToWide(PCSTR Path, PWCHAR Out, ULONG Chars)
{
    /* UTF-8 -> UTF-16 (the game's paths are ASCII, but folder names might not be) */
    const UCHAR *p = (const UCHAR *)Path;
    ULONG n = 0;
    while (*p && n + 1 < Chars) {
        ULONG c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 0x1F) << 6) | (p[0] & 0x3F); p++; }
        Out[n++] = (WCHAR)c;
    }
    Out[n] = 0;
    for (PWCHAR p = Out; *p; p++) if (*p == '/') *p = '\\';
}

int ScpReadFile(PCSTR Path, PVOID *Data, PULONG Size)
{
    WCHAR w[300];
    ToWide(Path, w, ARRAYSIZE(w));
    return NT_SUCCESS(IoReadWholeFile(w, Data, Size)) ? 0 : -1;
}

int ScpWriteFile(PCSTR Path, const void *Data, ULONG Size)
{
    WCHAR w[300];
    ToWide(Path, w, ARRAYSIZE(w));
    return NT_SUCCESS(IoWriteWholeFile(w, (PVOID)Data, Size)) ? 0 : -1;
}

ULONGLONG ScpMicroseconds(VOID) { return KeQueryTickCount() * 1000ull; }

VOID ScpPlayWave(const void *Wav, ULONG Size, ULONG Volume)
{
    if (!ShGetMute()) ApxwPlaySound((PVOID)Wav, Size, MIN(Volume, 256u));
}

static PDEVICE_OBJECT Wave(VOID) { return Apxw.WaveDevice; }
static BOOLEAN MusicOn;
VOID ScpMusicStart(const void *Wav, ULONG Size, ULONG Volume)
{
    if (!Wave()) return;
    AUD_STREAM_START rq = { (PVOID)Wav, Size, ShGetMute() ? 0 : MIN(Volume, 256u) * 3 / 4, 0 };
    MusicOn = NT_SUCCESS(IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_START, &rq, sizeof(rq), NULL, 0, NULL));
    DbgPrint("Pinball: music %s (%u KB)\n", MusicOn ? "playing" : "can't play", Size / 1024);
}
VOID ScpMusicStop(VOID)
{
    if (!Wave() || !MusicOn) return;
    AUD_STREAM_CONTROL c = { AUD_STREAM_STOP, 0 };
    IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_CONTROL, &c, sizeof(c), NULL, 0, NULL);
    MusicOn = FALSE;
}
int ScpMusicActive(VOID)
{
    if (!Wave() || !MusicOn) return 0;
    static AUD_STREAM_STATUS st;
    IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_QUERY, NULL, 0, &st, sizeof(st), NULL);
    return st.Active;
}
VOID ScpMusicVolume(ULONG Volume)
{
    if (!Wave() || !MusicOn) return;
    AUD_STREAM_CONTROL c = { AUD_STREAM_VOLUME, MIN(Volume, 256u) * 3 / 4 };
    IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_CONTROL, &c, sizeof(c), NULL, 0, NULL);
}

VOID ScpLog(PCSTR Text) { DbgPrint("Pinball: %s", Text); }

VOID ScpFatal(PCSTR Text)
{
    DbgPrint("Pinball: fatal: %s\n", Text);
    KeBugCheckEx(0xDEADBA11, (ULONG_PTR)Text, 0, 0, 0);
}

VOID ScpSettingsPath(PCHAR Out, int Size)
{
    WCHAR dir[260];
    Out[0] = 0;
    if (!ShGetUserFolder(NULL, dir, ARRAYSIZE(dir), TRUE)) return;
    CHAR d[260];
    ShUtf16ToUtf8(d, sizeof(d), dir, (ULONG)wcslen(dir));
    if (TableFolder[0]) _snprintf(Out, Size, "%s\\Pinball-%s.ini", d, TableId);       /* each table keeps its own high scores */
    else _snprintf(Out, Size, "%s\\Pinball.ini", d);
}

/* ---------------------------------------------------------------- dialogs */
static VOID NameAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!GameOn) return;
    ShFpuEnable();
    ScpHighScoreName(Text);
}

VOID ApexPort_AskName(PCSTR Prompt, PCSTR Initial)
{
    ShInputBox(&PinballWindow, "High Scores", Prompt, Initial && Initial[0] ? Initial : ShUserName, "OK", NULL, FALSE,
               NameAnswer, NULL);
}

VOID ApexPort_ShowText(PCSTR Title, PCSTR Text, int Error)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(&PinballWindow, Title, Text, Error ? MB_ICON_ERROR : MB_ICON_NONE, ok, 1, 0, 0, NULL, NULL);
}

VOID ApexPort_Changed(VOID) { ShInvalidateWindow(&PinballWindow); }

/* ================================================================ finding the game files */
static BOOLEAN Exists(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static BOOLEAN HasGame(PCWSTR Folder)
{
    static PCWSTR const names[] = { L"PINBALL.DAT", L"CADET.DAT", L"DEMO.DAT" };
    for (ULONG i = 0; i < ARRAYSIZE(names); i++) {
        WCHAR p[300];
        ShJoinPath(p, ARRAYSIZE(p), Folder, names[i]);
        if (Exists(p)) return TRUE;
    }
    return FALSE;
}

static VOID MakeFolders(PCWSTR Path)
{
    WCHAR p[260];
    wcsncpy(p, Path, 259);
    p[259] = 0;
    for (PWCHAR c = p + 3;; c++) {
        BOOLEAN end = !*c;
        if (*c != '\\' && !end) continue;
        WCHAR save = *c;
        *c = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, p, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        *c = save;
        if (end) break;
    }
}

/* copy every file of From into To (one level: the game keeps everything in one folder,
   Full Tilt adds a SOUND folder, which is copied too) */
static NTSTATUS CopyFolder(PCWSTR From, PCWSTR To, ULONG Depth)
{
    if (Depth > 1) return STATUS_SUCCESS;
    MakeFolders(To);
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, From, FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'pcpS');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(st) && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[128], a[300], b[300];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                ShJoinPath(a, ARRAYSIZE(a), From, name);
                ShJoinPath(b, ARRAYSIZE(b), To, name);
                if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (!_wcsicmp(name, L"SOUND")) st = CopyFolder(a, b, Depth + 1);
                } else {
                    PVOID data;
                    ULONG size;
                    st = IoReadWholeFile(a, &data, &size);
                    if (NT_SUCCESS(st)) { st = IoWriteWholeFile(b, data, size); ExFreePool(data); }
                }
            }
            if (!NT_SUCCESS(st) || !d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    return st;
}

static BOOLEAN FindGame(VOID)
{
    static PCWSTR const subs[] = { L"\\Program Files\\Windows NT\\Pinball", L"\\Pinball", L"" };
    WCHAR found[300] = L"";
    ULONG foundKind = 0;
    if (TableFolder[0]) {                        /* an Apex Pinball Tables table */
        WCHAR w[300];
        ShUtf8ToUtf16(w, ARRAYSIZE(w), TableFolder, (ULONG)strlen(TableFolder));
        if (!HasGame(w)) return FALSE;
        strcpy(DataFolder, TableFolder);
        SIZE_T n = strlen(DataFolder);
        if (n && DataFolder[n - 1] != '\\') { DataFolder[n++] = '\\'; DataFolder[n] = 0; }
        DbgPrint("Pinball: the table \"%s\" in %s\n", TableTitle, DataFolder);
        return TRUE;
    }
    /* the copy that comes with ApexOS (\APEX\PINBALL on the disc, C:\ApexOS\PINBALL installed) */
    if (HasGame(L"\\SystemRoot\\PINBALL")) {
        strcpy(DataFolder, "\\SystemRoot\\PINBALL\\");
        DbgPrint("Pinball: game files in %s\n", DataFolder);
        return TRUE;
    }
    for (WCHAR l = 'C'; l <= 'Z' && !found[0]; l++) {
        ULONG kind = IoQueryDriveKind(l);
        if (kind == DRIVE_KIND_NONE) continue;
        for (ULONG i = 0; i < ARRAYSIZE(subs) && !found[0]; i++) {
            WCHAR p[300];
            _snwprintf(p, ARRAYSIZE(p), L"%c:%s", l, subs[i]);
            if (!subs[i][0]) wcscat(p, L"\\");
            if (HasGame(p)) { wcscpy(found, p); foundKind = kind; }
        }
    }
    if (!found[0]) return FALSE;
    /* on a disc or a removable drive: put a copy on C: */
    if (foundKind != DRIVE_KIND_FIXED && IoQueryDriveKind('C') == DRIVE_KIND_FIXED) {
        PCWSTR to = L"C:\\Program Files\\Windows NT\\Pinball";
        if (NT_SUCCESS(CopyFolder(found, to, 0)) && HasGame(to)) {
            DbgPrint("Pinball: copied the game files from %S to %S\n", found, to);
            wcscpy(found, to);
        }
    }
    CHAR u[300];
    ShUtf16ToUtf8(u, sizeof(u), found, (ULONG)wcslen(found));
    SIZE_T n = strlen(u);
    if (n && u[n - 1] != '\\') { u[n++] = '\\'; u[n] = 0; }
    strcpy(DataFolder, u);
    DbgPrint("Pinball: game files in %s\n", DataFolder);
    return TRUE;
}

static VOID Start(VOID)
{
    if (GameOn) return;
    if (!FindGame()) {
        ApexPort_ShowText("3D Pinball",
            "The 3D Pinball game files aren't on this computer.\n\n"
            "Copy PINBALL.DAT and the other files from the Pinball folder of Windows XP "
            "(C:\\Program Files\\Windows NT\\Pinball) to the same folder on drive C:, "
            "or insert a disc or drive that has them, then open Pinball again.", 0);
        ShCloseWindow(&PinballWindow);
        return;
    }
    ShFpuEnable();
    ScpRunConstructors();
    if (ScpStart(DataFolder)) {
        ApexPort_ShowText("3D Pinball", "The 3D Pinball game files couldn't be loaded.", 1);
        ShCloseWindow(&PinballWindow);
        return;
    }
    GameOn = TRUE;
    Focus = TRUE;
    memset(KeyDown, 0, sizeof(KeyDown));
}

static VOID Stop(VOID)
{
    if (!GameOn) return;
    ShFpuEnable();
    ScpStop();
    GameOn = FALSE;
    if (Frame) { GdiFreeSurface(Frame); Frame = NULL; }
}

/* ================================================================ the window */
static RECT BarRect(RECT c) { return MakeRect(c.left, c.top, c.right - c.left, BAR_H); }
static RECT GameRect(RECT c) { return (RECT){ c.left, c.top + BAR_H, c.right, c.bottom }; }
static PCSTR const MenuNames[] = { "Game", "Options", "Help" };
static RECT MenuItemRect(RECT c, int i)
{
    static const LONG xs[] = { 0, 46, 108 }, ws[] = { 44, 60, 40 };
    return MakeRect(c.left + 2 + xs[i], c.top + 1, ws[i], BAR_H - 2);
}
enum { PB_MENU = EL_FIRST };

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT bar = BarRect(c);
    GdiGradientRect(s, bar, RGB(255, 255, 255), RGB(236, 241, 248));
    GdiFillRect(s, MakeRect(bar.left, bar.bottom - 1, bar.right - bar.left, 1), RGB(214, 222, 232));
    for (int i = 0; i < 3; i++) {
        RECT r = MenuItemRect(c, i);
        ShDrawSelection(s, r, w->Pressed == PB_MENU + i, w->Hot == PB_MENU + i);
        LONG tw = FontMeasure(Apxw.FontUi, MenuNames[i]);
        FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, r.top + 14, MenuNames[i], RGB(20, 20, 20));
    }
    RECT g = GameRect(c);
    LONG gw = g.right - g.left, gh = g.bottom - g.top;
    if (gw <= 0 || gh <= 0) return;
    if (!GameOn) { GdiFillRect(s, g, RGB(0, 0, 0)); return; }
    if (!Frame || Frame->Width != gw || Frame->Height != gh) {
        if (Frame) GdiFreeSurface(Frame);
        Frame = GdiCreateSurface(gw, gh);
        if (!Frame) return;
    }
    ShFpuEnable();
    ScpRender((unsigned int *)Frame->Bits, (int)Frame->Stride, gw, gh);
    GdiBlit(s, g.left, g.top, Frame);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 3; i++) { RECT r = MenuItemRect(c, i); if (PtInRect(&r, x, y)) return PB_MENU + i; }
    return 0;
}

static VOID ShowMenu(PSHWINDOW w, int i)
{
    RECT c = ShClientRect(w), r = MenuItemRect(c, i);
    if (!GameOn) return;
    ShFpuEnable();
    int players = ScpState(SCP_PLAYERS);
    switch (i) {
    case 0: {
        static SH_MENU_ITEM m[8];
        m[0] = (SH_MENU_ITEM){ "New Game\tF2", SCP_NEW_GAME };
        m[1] = (SH_MENU_ITEM){ "Launch Ball", SCP_LAUNCH_BALL, !ScpState(SCP_LAUNCH_OK) };
        m[2] = (SH_MENU_ITEM){ ScpState(SCP_PAUSED) ? "Resume Game\tF3" : "Pause Game\tF3", SCP_PAUSE };
        m[3] = (SH_MENU_ITEM){ NULL };
        m[4] = (SH_MENU_ITEM){ "High Scores...", SCP_HIGH_SCORES, !ScpState(SCP_SCORES_OK) };
        m[5] = (SH_MENU_ITEM){ "Demo", SCP_DEMO, FALSE, ScpState(SCP_DEMO) != 0 };
        m[6] = (SH_MENU_ITEM){ NULL };
        m[7] = (SH_MENU_ITEM){ "Exit", SCP_EXIT };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
        break;
    }
    case 1: {
        static SH_MENU_ITEM pl[4], m[6];
        static PCSTR const pn[] = { "1 Player", "2 Players", "3 Players", "4 Players" };
        for (int k = 0; k < 4; k++) pl[k] = (SH_MENU_ITEM){ pn[k], SCP_PLAYERS_1 + k, FALSE, players == k + 1, NULL, 0, TRUE };
        m[0] = (SH_MENU_ITEM){ "Select Players", 0, FALSE, FALSE, pl, 4 };
        m[1] = (SH_MENU_ITEM){ NULL };
        m[2] = (SH_MENU_ITEM){ "Sounds\tF5", SCP_SOUNDS, FALSE, ScpState(SCP_SOUNDS) != 0 };
        m[3] = (SH_MENU_ITEM){ "Music\tF6", SCP_MUSIC, FALSE, ScpState(SCP_MUSIC) != 0 };
        m[4] = (SH_MENU_ITEM){ "Stereo Sound", SCP_STEREO, FALSE, ScpState(SCP_STEREO) != 0 };
        ShShowPopupMenu(w, m, 5, r.left, r.bottom);
        break;
    }
    default: {
        static const SH_MENU_ITEM m[] = { { "How to Play", CMD_HOWTO }, { NULL }, { "About 3D Pinball", CMD_ABOUT } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
        break;
    }
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= PB_MENU && id < PB_MENU + 3) ShowMenu(w, id - PB_MENU);
}

static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd == CMD_ABOUT) {
        ApexPort_ShowText("About 3D Pinball",
            "3D Pinball for Windows - Space Cadet\n\n"
            "The game was made by Cinematronics and Maxis for Microsoft. This version runs the "
            "decompiled source code by Andrey Muzychenko and others (github.com/k4zmu2a/SpaceCadetPinball, "
            "MIT licence), ported to ApexOS 2003.", 0);
        return;
    }
    if (Cmd == CMD_HOWTO) {
        ApexPort_ShowText("How to Play",
            "Z - left flipper\n/ - right flipper\nSpace - plunger (hold, then let go)\n"
            "X, . and Up arrow - bump the table\n\nF2 new game, F3 pause, F5 sounds, F6 music.", 0);
        return;
    }
    if (!GameOn) return;
    ShFpuEnable();
    ScpCommand(Cmd);
    if (Cmd == SCP_EXIT) ShRequestClose(w);
}

/* PS/2 set 1 scan codes -> SDL keycodes */
static int SdlKey(PKEY_EVENT k)
{
    static const char row1[] = "qwertyuiop[]", row2[] = "asdfghjkl;'`", row3[] = "\\zxcvbnm,./";
    USHORT c = k->Code;
    if (k->E0) {
        switch (c) {
        case 0x48: return 0x40000052;            /* up */
        case 0x50: return 0x40000051;            /* down */
        case 0x4B: return 0x40000050;            /* left */
        case 0x4D: return 0x4000004F;            /* right */
        case 0x1D: return 0x400000E4;            /* right ctrl */
        case 0x38: return 0x400000E6;            /* right alt */
        case 0x1C: return '\r';
        case 0x35: return '/';
        default: return 0;
        }
    }
    if (c >= 0x02 && c <= 0x0A) return '1' + (c - 0x02);
    if (c == 0x0B) return '0';
    if (c >= 0x10 && c <= 0x1B) return row1[c - 0x10];
    if (c >= 0x1E && c <= 0x29) return row2[c - 0x1E];
    if (c >= 0x2B && c <= 0x35) return row3[c - 0x2B];
    if (c >= 0x3B && c <= 0x44) return 0x4000003A + (c - 0x3B);     /* F1..F10 */
    switch (c) {
    case 0x01: return 27;
    case 0x0C: return '-';
    case 0x0D: return '=';
    case 0x0E: return 8;
    case 0x0F: return 9;
    case 0x1C: return '\r';
    case 0x39: return ' ';
    case 0x57: return 0x40000044;                /* F11 */
    case 0x58: return 0x40000045;                /* F12 */
    case 0x2A: return 0x400000E1;                /* left shift */
    case 0x36: return 0x400000E5;                /* right shift */
    case 0x1D: return 0x400000E0;                /* left ctrl */
    case 0x38: return 0x400000E2;                /* left alt */
    default: return 0;
    }
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (!GameOn) return;
    if (k->Alt) return;                          /* Alt+F4 and friends belong to the shell */
    int key = SdlKey(k);
    if (!key) return;
    UCHAR slot = (UCHAR)((k->Code & 0x7F) | (k->E0 ? 0x80 : 0));
    BOOLEAN down = !k->Up;
    if (down && KeyDown[slot]) return;           /* the keyboard's auto-repeat */
    KeyDown[slot] = down;
    ShFpuEnable();
    ScpKey(key, down);
    if (ScpWantsQuit()) ShRequestClose(w);
}

static VOID Tick(PSHWINDOW w)
{
    if (!GameOn) return;
    BOOLEAN focus = w->Open && !w->Minimized && ShIsActive(w);
    ShFpuEnable();
    if (focus != Focus) {
        Focus = focus;
        if (!focus) memset(KeyDown, 0, sizeof(KeyDown));
        ScpFocus(focus);
    }
    if (ScpWantsRestart()) { Stop(); Start(); if (!GameOn) return; }
    if (ScpWantsQuit()) { ShRequestClose(w); return; }
    if (!focus) return;
    ShWantFrames();
    ScpUpdate();
    RECT g = GameRect(ShClientRect(w));
    ShInvalidate(g);
}

static VOID SetTitle(VOID)
{
    PinballWindow.Title = TableFolder[0] ? TableTitle : "3D Pinball for Windows - Space Cadet";
    PinballWindow.Icon = TableFolder[0] && TableIcon ? TableIcon : ShIcons.Pinball16;
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!TableAsked) { TableFolder[0] = 0; SetTitle(); }      /* opened as 3D Pinball itself: Space Cadet */
    TableAsked = FALSE;
    Start();
    ShWantFrames();
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Stop();
    return TRUE;
}

/* Apex Pinball Tables: play the table in Folder (its PINBALL.DAT, sounds and music); NULL for Space Cadet */
VOID ShPinballPlayTable(PCWSTR Folder, PCSTR Title, PCSTR Id, PAPXIMAGE Icon16)
{
    CHAR f[300] = "";
    if (Folder) ShUtf16ToUtf8(f, sizeof(f), Folder, (ULONG)wcslen(Folder));
    BOOLEAN change = strcmp(f, TableFolder) != 0;
    strncpy(TableFolder, f, sizeof(TableFolder) - 1);
    strncpy(TableTitle, Title ? Title : "Apex Pinball", sizeof(TableTitle) - 1);
    strncpy(TableId, Id ? Id : "Table", sizeof(TableId) - 1);
    TableIcon = Icon16;
    SetTitle();
    if (PinballWindow.Open) {
        if (change || !GameOn) { Stop(); Start(); }
        ShBringToFront(&PinballWindow);
        ShInvalidateWindow(&PinballWindow);
    } else {
        TableAsked = TRUE;
        ShOpenWindow(&PinballWindow);
    }
}

VOID PinballInitialize(VOID)
{
    SHWINDOW *w = &PinballWindow;
    w->Title = "3D Pinball for Windows - Space Cadet";
    w->Icon = ShIcons.Pinball16;
    w->Rect = MakeRect(140, 40, GAME_W + 2 * FRAME, GAME_H + BAR_H + TITLE_H + FRAME);
    w->MinW = 320;
    w->MinH = 240;
    w->WantKeyUp = TRUE;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->MenuCommand = Menu;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
}
