/*
 * fileprops.c - "Name Properties" for files, folders and shortcuts, like Windows' property sheet.
 *
 *   General   the icon and name (rename it here), the type and what opens it, where it is,
 *             its size (a folder's is counted), when it was created, changed and opened,
 *             and the Read-only and Hidden attributes.
 *   Shortcut  (shortcuts only) what it starts - the target can be changed - Open File
 *             Location, and Change Icon: a picture from ApexOS's own set, saved in the
 *             shortcut as Icon=.
 *   Compatibility  (programs, and shortcuts to them) run it in an earlier release's compatibility mode,
 *             in reduced colour, at 640 x 480, or as an administrator (appcompat.h).
 *
 * Opened from a right-click on a file in Computer or on the desktop, or Alt+Enter.
 */
#include "shell.h"
#include "appcompat.h"

#define CLIENT_W    400
#define CLIENT_H    500

SHWINDOW FilePropsWindow;

enum {
    EL_OK = EL_FIRST, EL_CANCEL, EL_APPLY, EL_TAB0, EL_TAB1, EL_NAME, EL_TARGET, EL_RO, EL_HIDDEN,
    EL_LOCATION, EL_CHANGEICON, EL_PICKOK, EL_PICKBACK, EL_TAB2, EL_CMODE, EL_CMODELIST, EL_CCOLOR, EL_CCOLORLIST, EL_C640, EL_CADMIN,
    EL_ICON = EL_FIRST + 40,
};

/* ------------------------------------------------------------ the icons a shortcut can have */
typedef struct { PCSTR Key; PAPXIMAGE *Big, *Small; } ICONDEF;
static const ICONDEF Icons[] = {
    { "Folder", &ShIcons.Folder, &ShIcons.Folder16 }, { "Documents", &ShIcons.FDocuments, &ShIcons.FDocuments16 },
    { "Downloads", &ShIcons.FDownloads, &ShIcons.FDownloads16 }, { "Music", &ShIcons.FMusic, &ShIcons.FMusic16 },
    { "PicturesFolder", &ShIcons.FPictures, &ShIcons.FPictures16 }, { "Videos", &ShIcons.FVideos, &ShIcons.FVideos16 },
    { "Desktop", &ShIcons.FDesktop, &ShIcons.FDesktop16 }, { "Computer", &ShIcons.Pc, &ShIcons.Pc16 },
    { "Disk", &ShIcons.Hdd, &ShIcons.Hdd16 }, { "CD", &ShIcons.Cd, &ShIcons.Cd16 }, { "Floppy", &ShIcons.Floppy, &ShIcons.Floppy16 },
    { "USB", &ShIcons.Usb, &ShIcons.Usb16 }, { "Network", &ShIcons.Network, &ShIcons.Network16 },
    { "Document", &ShIcons.Doc, &ShIcons.Doc16 }, { "Text", &ShIcons.Txt, &ShIcons.Txt16 },
    { "Notepad", &ShIcons.Notepad, &ShIcons.Notepad16 }, { "Picture", &ShIcons.Picture, &ShIcons.Picture16 },
    { "Paint", &ShIcons.Paint, &ShIcons.Paint16 }, { "Photos", &ShIcons.Photos, &ShIcons.Photos16 },
    { "Media", &ShIcons.Media, &ShIcons.Media16 }, { "Speaker", &ShIcons.Speaker, &ShIcons.Speaker16 },
    { "Browser", &ShIcons.Browser, &ShIcons.Browser16 }, { "Program", &ShIcons.Setup, &ShIcons.Setup16 },
    { "Command", &ShIcons.Cmd, &ShIcons.Cmd16 }, { "Cards", &ShIcons.Cards, &ShIcons.Cards16 },
    { "Mines", &ShIcons.Mine, &ShIcons.Mine16 }, { "Pinball", &ShIcons.Pinball, &ShIcons.Pinball16 },
    { "ControlPanel", &ShIcons.CPanel, &ShIcons.CPanel16 }, { "Display", &ShIcons.Display, &ShIcons.Display16 },
    { "ScreenSaver", &ShIcons.ScrSave, &ShIcons.ScrSave16 }, { "Taskbar", &ShIcons.Taskbar, &ShIcons.Taskbar16 },
    { "Palette", &ShIcons.Palette, &ShIcons.Palette16 }, { "TaskManager", &ShIcons.TaskMgr, &ShIcons.TaskMgr16 },
    { "Users", &ShIcons.Users, &ShIcons.Users16 }, { "Shield", &ShIcons.Shield, &ShIcons.Shield16 },
    { "Security", &ShIcons.Security, &ShIcons.Security16 }, { "Admin", &ShIcons.Admin, &ShIcons.Admin16 },
    { "Events", &ShIcons.Events, &ShIcons.Events16 }, { "Garbage", &ShIcons.Garbage, &ShIcons.Garbage16 },
    { "Server", &ShIcons.Server, &ShIcons.Server16 }, { "SysAdmin", &ShIcons.SysAdmin, &ShIcons.SysAdmin16 },
    { "Connect", &ShIcons.Connect, &ShIcons.Connect16 },
};
#define ICON_COUNT ((int)ARRAYSIZE(Icons))
#define PICK_COLS 7
#define PICK_CELL 46

/* the picture an Icon= value names (NULL: none of ours) */
PAPXIMAGE ShNamedIcon(PCSTR Key, BOOLEAN Big)
{
    for (int i = 0; i < ICON_COUNT; i++)
        if (!_stricmp(Icons[i].Key, Key)) { PAPXIMAGE p = Big ? *Icons[i].Big : *Icons[i].Small; return p ? p : *Icons[i].Big; }
    return NULL;
}

/* ------------------------------------------------------------ what's being shown */
static struct {
    WCHAR Path[260], Dir[260], Name[128];
    BOOLEAN Dir_, Shortcut, Exists;
    FILE_BASIC_INFORMATION Basic;
    ULONGLONG Size, Alloc;
    ULONG Files, Folders;
    BOOLEAN Partial;            /* a big folder: counting stopped */
    CHAR Type[48], Opens[48];
    CHAR Target[260], LinkName[128], Icon[32];
    CHAR Title[160];
    int Tab;                    /* 0 General, 1 Shortcut (shortcuts open on it, like Windows) */
    int Focus;                  /* EL_NAME, EL_TARGET or 0 */
    BOOLEAN Ro, Hidden;
    BOOLEAN Picking;            /* Change Icon's list is showing */
    int PickSel;
    CHAR NewIcon[32];
    BOOLEAN Dirty;
    WCHAR CompatPath[260];      /* the program the Compatibility tab is for ("" none) */
    UCHAR CMode, CFlags;        /* CMode 0: off; the list's choice is kept in CPick */
    UCHAR CPick;
    BOOLEAN COn;
} Fp;
static SH_EDIT NameEdit, TargetEdit;
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink;

static VOID Utf8ToUtf16(PWCHAR Out, ULONG Chars, PCSTR In)
{
    ULONG n = 0;
    const UCHAR *s = (const UCHAR *)In;
    while (*s && n + 1 < Chars) {
        ULONG c = *s++;
        if (c >= 0xE0 && s[0] && s[1]) { c = ((c & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63); s += 2; }
        else if (c >= 0xC0 && s[0]) { c = ((c & 31) << 6) | (s[0] & 63); s++; }
        Out[n++] = (WCHAR)c;
    }
    Out[n] = 0;
}

static VOID CountFolder(PCWSTR Dir, int Depth)
{
    if (Depth > 12 || Fp.Files + Fp.Folders > 20000) { Fp.Partial = TRUE; return; }
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'porF');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf;; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    WCHAR sub[300];
                    Fp.Folders++;
                    ShJoinPath(sub, ARRAYSIZE(sub), Dir, name);
                    CountFolder(sub, Depth + 1);
                } else {
                    Fp.Files++;
                    Fp.Size += (ULONGLONG)d->EndOfFile.QuadPart;
                    Fp.Alloc += (ULONGLONG)d->AllocationSize.QuadPart;
                }
            }
            if (!d->NextEntryOffset) break;
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static PCWSTR ExtOf(PCWSTR Name)
{
    PCWSTR dot = wcsrchr(Name, L'.');
    return dot && dot != Name ? dot + 1 : L"";
}

static VOID Describe(VOID)
{
    PCWSTR x = ExtOf(Fp.Name);
    CHAR a[16];
    RtlUnicodeToAnsi(a, sizeof(a), x, (ULONG)wcslen(x));
    for (char *p = a; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    strcpy(Fp.Opens, "");
    if (Fp.Dir_) strcpy(Fp.Type, "File folder");
    else if (Fp.Shortcut) _snprintf(Fp.Type, sizeof(Fp.Type), "Shortcut (.lnk)");
    else if (!_wcsicmp(x, L"txt") || !_wcsicmp(x, L"ini") || !_wcsicmp(x, L"log")) {
        _snprintf(Fp.Type, sizeof(Fp.Type), !_wcsicmp(x, L"txt") ? "Text Document (.txt)" : "%s File (.%s)", a, a);
        strcpy(Fp.Opens, "Notepad");
    } else if (!_wcsicmp(x, L"exe")) { strcpy(Fp.Type, "Application (.exe)"); strcpy(Fp.Opens, "Itself (a program)"); }
    else if (ShIsPictureFileName(Fp.Name)) { _snprintf(Fp.Type, sizeof(Fp.Type), "%s Picture (.%s)", a, a); strcpy(Fp.Opens, "Photos"); }
    else if (ShIsAudioFileName(Fp.Name)) { _snprintf(Fp.Type, sizeof(Fp.Type), "%s Audio (.%s)", a, a); strcpy(Fp.Opens, "Media Player"); }
    else if (!_wcsicmp(x, L"htm") || !_wcsicmp(x, L"html")) { strcpy(Fp.Type, "HTML Document (.htm)"); strcpy(Fp.Opens, "Apex Thundershock"); }
    else if (a[0]) _snprintf(Fp.Type, sizeof(Fp.Type), "%s File (.%s)", a, a);
    else strcpy(Fp.Type, "File");
}

static VOID ReadShortcutKey(PCWSTR Path, PCSTR Key, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    PCHAR data;
    ULONG len, kl = (ULONG)strlen(Key);
    if (!NT_SUCCESS(IoReadWholeFile(Path, (PVOID *)&data, &len))) return;
    for (ULONG i = 0; i + kl < len; i++) {
        if ((i == 0 || data[i - 1] == '\n') && !_strnicmp(data + i, Key, kl) && data[i + kl] == '=') {
            ULONG j = i + kl + 1, n = 0;
            while (j < len && data[j] != '\r' && data[j] != '\n' && n + 1 < Size) Out[n++] = data[j++];
            Out[n] = 0;
            break;
        }
    }
    ExFreePool(data);
}

static VOID Load(PCWSTR Path)
{
    memset(&Fp, 0, sizeof(Fp));
    wcsncpy(Fp.Path, Path, 259);
    SIZE_T n = wcslen(Fp.Path);
    while (n > 3 && Fp.Path[n - 1] == '\\') Fp.Path[--n] = 0;
    PCWSTR slash = wcsrchr(Fp.Path, L'\\');
    if (slash) {
        wcsncpy(Fp.Name, slash + 1, 127);
        ULONG dl = (ULONG)(slash - Fp.Path);
        memcpy(Fp.Dir, Fp.Path, dl * 2);
        Fp.Dir[dl] = 0;
        if (dl == 2) wcscat(Fp.Dir, L"\\");                /* C:\ */
    }
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, Fp.Path, 0))) {
        Fp.Exists = TRUE;
        FILE_STANDARD_INFORMATION si;
        if (NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation))) {
            Fp.Dir_ = si.Directory;
            Fp.Size = (ULONGLONG)si.EndOfFile.QuadPart;
            Fp.Alloc = (ULONGLONG)si.AllocationSize.QuadPart;
        }
        ZwQueryInformationFile(h, &Fp.Basic, sizeof(Fp.Basic), FileBasicInformation);
        ZwClose(h);
    }
    if (Fp.Dir_) { Fp.Size = Fp.Alloc = 0; CountFolder(Fp.Path, 0); }
    Fp.Shortcut = !Fp.Dir_ && ShIsShortcutName(Fp.Name);
    Fp.Ro = (Fp.Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) != 0;
    Fp.Hidden = (Fp.Basic.FileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    Describe();
    CHAR u[260];
    ShUtf16ToUtf8(u, sizeof(u), Fp.Name, (ULONG)wcslen(Fp.Name));
    if (Fp.Shortcut) {
        ReadShortcutKey(Fp.Path, "Target", Fp.Target, sizeof(Fp.Target));
        ReadShortcutKey(Fp.Path, "Name", Fp.LinkName, sizeof(Fp.LinkName));
        ReadShortcutKey(Fp.Path, "Icon", Fp.Icon, sizeof(Fp.Icon));
        strcpy(Fp.NewIcon, Fp.Icon);
        Fp.Tab = 1;
        SIZE_T l = strlen(u);
        if (l > 4) u[l - 4] = 0;                          /* the name without .lnk, as Windows shows it */
    }
    ShEditSet(&NameEdit, u, FALSE);
    ShEditSet(&TargetEdit, Fp.Target, FALSE);
    /* Compatibility: a program, or a shortcut to one */
    PCWSTR ext = ExtOf(Fp.Name);
    if (!Fp.Dir_ && ext && !_wcsicmp(ext, L"exe")) wcscpy(Fp.CompatPath, Fp.Path);
    else if (Fp.Shortcut) {
        SIZE_T tl = strlen(Fp.Target);
        if (tl > 4 && !_stricmp(Fp.Target + tl - 4, ".exe") && strchr(Fp.Target, '\\')) Utf8ToUtf16(Fp.CompatPath, 260, Fp.Target[0] == '"' ? Fp.Target + 1 : Fp.Target);
    }
    if (Fp.CompatPath[0]) {
        CompatLookup(Fp.CompatPath, &Fp.CMode, &Fp.CFlags);
        Fp.COn = Fp.CMode != 0;
        Fp.CPick = Fp.CMode ? Fp.CMode : COMPAT_MODES_HERE >= 3 ? 3 : 1;   /* ApexOS 2003 offered first, as Windows offers XP */
    }
    _snprintf(Fp.Title, sizeof(Fp.Title), "%s Properties", u);
    FilePropsWindow.Title = Fp.Title;
}

/* ------------------------------------------------------------ geometry */
static RECT ButtonRect(RECT c, int Id) { return MakeRect(c.right - 12 - (EL_APPLY - Id + 1) * 88 + 4, c.bottom - 38, 80, 26); }
static RECT PanelRect(RECT c) { return (RECT){ c.left + 10, c.top + 34, c.right - 10, c.bottom - 50 }; }
static RECT TabRect(RECT c, int i) { return MakeRect(c.left + 10 + i * 98, c.top + 10, 96, 25); }
static int TabCount(VOID) { return (Fp.Shortcut ? 2 : 1) + (Fp.CompatPath[0] ? 1 : 0); }
static int TabOf(int i) { if (Fp.Shortcut) return i == 0 ? 1 : i == 1 ? 0 : 2; return i == 0 ? 0 : 2; }   /* Shortcut first, like Windows */
/* Compatibility's places */
static RECT CCheck(RECT c, int i) { RECT p = PanelRect(c); static const LONG ys[4] = { 108, 214, 276, 304 }; return MakeRect(p.left + 24, p.top + ys[i] - 14, p.right - p.left - 48, 18); }
static RECT CModeBox(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 44, p.top + 122, p.right - p.left - 80, 24); }
static RECT CColorBox(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 44, p.top + 226, 200, 24); }
static RECT NameRect(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 124, p.top + 18, p.right - p.left - 138, 24); }
static RECT TargetRect(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 124, p.top + 158, p.right - p.left - 138, 24); }
static LONG AttrY = 330;              /* where Attributes went (below the dates) */
static RECT CheckRect(RECT c, int i) { RECT p = PanelRect(c); return MakeRect(p.left + 124 + i * 110, p.top + AttrY - 14, 100, 18); }
static RECT LocButton(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 14, p.top + 214, 150, 28); }
static RECT IconButton(RECT c) { RECT p = PanelRect(c); return MakeRect(p.left + 176, p.top + 214, 130, 28); }
static RECT PickCell(RECT c, int i)
{
    RECT p = PanelRect(c);
    LONG gw = PICK_COLS * PICK_CELL, x0 = p.left + (p.right - p.left - gw) / 2;
    return MakeRect(x0 + (i % PICK_COLS) * PICK_CELL, p.top + 44 + (i / PICK_COLS) * PICK_CELL, PICK_CELL - 4, PICK_CELL - 4);
}
static RECT PickButton(RECT c, int i) { RECT p = PanelRect(c); return MakeRect(p.right - 14 - (2 - i) * 104, p.bottom - 40, 96, 28); }

/* ------------------------------------------------------------ painting */
static VOID Sep(PSURFACE s, RECT p, LONG y) { GdiFillRect(s, MakeRect(p.left + 12, y, p.right - p.left - 24, 1), RGB(214, 214, 214)); }
static VOID Row(PSURFACE s, RECT p, LONG y, PCSTR Label, PCSTR Value)
{
    FontDraw(s, Apxw.FontUi, p.left + 14, y, Label, RGB(20, 20, 20));
    FontDrawFit(s, Apxw.FontUi, p.left + 124, y, Value, RGB(20, 20, 20), p.right - p.left - 138);
}

static VOID Bytes(PCHAR Out, ULONG Size, ULONGLONG v)
{
    CHAR rev[32], h[32];
    ULONG n = 0, digits = 0;
    do { if (digits && digits % 3 == 0) rev[n++] = ','; rev[n++] = (CHAR)('0' + v % 10); v /= 10; digits++; } while (v && n < 28);
    CHAR num[32];
    ULONG i = 0;
    while (n) num[i++] = rev[--n];
    num[i] = 0;
    UNREFERENCED_PARAMETER(h);
    _snprintf(Out, Size, "%s bytes", num);
}

static PAPXIMAGE BigIcon(VOID)
{
    if (Fp.Shortcut) {
        PAPXIMAGE n = Fp.NewIcon[0] ? ShNamedIcon(Fp.NewIcon, TRUE) : NULL;
        return n ? n : ShShortcutIcon(Fp.Path, TRUE);
    }
    if (Fp.Dir_) return ShIcons.Folder;
    PCWSTR x = ExtOf(Fp.Name);
    if (!_wcsicmp(x, L"txt") || !_wcsicmp(x, L"ini") || !_wcsicmp(x, L"log")) return ShIcons.Txt;
    if (ShIsPictureFileName(Fp.Name)) return ShIcons.Picture;
    if (ShIsAudioFileName(Fp.Name)) return ShIcons.Media;
    if (!_wcsicmp(x, L"exe")) return ShIcons.Setup;
    return ShIcons.Doc;
}

static VOID Check(PSURFACE s, RECT r, BOOLEAN On, BOOLEAN Hot, PCSTR Text)
{
    ShDrawCheckbox(s, r.left, r.top + 2, On, Hot);
    FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 14, Text, RGB(20, 20, 20));
}

static VOID PaintGeneral(PSHWINDOW w, PSURFACE s, RECT c, RECT p)
{
    CHAR b[300], t[64];
    LONG y = p.top + 14;
    PAPXIMAGE ic = BigIcon();
    if (ic) GdiDrawImageScaled(s, ic, MakeRect(p.left + 10, y - 4, 40, 40), 255);
    if (ic && Fp.Shortcut) ShDrawShortcutArrow(s, MakeRect(p.left + 10, y - 4, 40, 40));
    ShEditPaint(s, NameRect(c), &NameEdit, ShIsActive(w) && Fp.Focus == EL_NAME, CaretOn);
    y += 50;
    Sep(s, p, y);
    y += 22;
    Row(s, p, y, "Type of file:", Fp.Type);
    if (Fp.Opens[0]) { y += 22; Row(s, p, y, "Opens with:", Fp.Opens); }
    y += 12;
    Sep(s, p, y);
    y += 22;
    ShUtf16ToUtf8(b, sizeof(b), Fp.Dir, (ULONG)wcslen(Fp.Dir));
    Row(s, p, y, "Location:", b);
    y += 22;
    ShFormatSize(t, sizeof(t), Fp.Size);
    CHAR by[48];
    Bytes(by, sizeof(by), Fp.Size);
    _snprintf(b, sizeof(b), "%s (%s)", t, by);
    Row(s, p, y, "Size:", b);
    y += 22;
    ShFormatSize(t, sizeof(t), Fp.Alloc);
    Bytes(by, sizeof(by), Fp.Alloc);
    _snprintf(b, sizeof(b), "%s (%s)", t, by);
    Row(s, p, y, "Size on disk:", b);
    if (Fp.Dir_) {
        y += 22;
        _snprintf(b, sizeof(b), "%u Files, %u Folders%s", Fp.Files, Fp.Folders, Fp.Partial ? " (and more)" : "");
        Row(s, p, y, "Contains:", b);
    }
    y += 12;
    Sep(s, p, y);
    y += 22;
    static const PCSTR labels[3] = { "Created:", "Modified:", "Accessed:" };
    LARGE_INTEGER times[3] = { Fp.Basic.CreationTime, Fp.Basic.LastWriteTime, Fp.Basic.LastAccessTime };
    for (int i = 0; i < 3; i++) {
        if (times[i].QuadPart) ShFormatTime(t, sizeof(t), times[i]); else strcpy(t, "Unknown");
        Row(s, p, y, labels[i], t);
        y += 22;
    }
    Sep(s, p, y - 10);
    y += 14;
    AttrY = y - p.top;
    FontDraw(s, Apxw.FontUi, p.left + 14, y, "Attributes:", RGB(20, 20, 20));
    Check(s, CheckRect(c, 0), Fp.Ro, w->Hot == EL_RO, "Read-only");
    Check(s, CheckRect(c, 1), Fp.Hidden, w->Hot == EL_HIDDEN, "Hidden");
}

static VOID PaintShortcut(PSHWINDOW w, PSURFACE s, RECT c, RECT p)
{
    CHAR b[300];
    LONG y = p.top + 14;
    PAPXIMAGE ic = BigIcon();
    if (ic) { GdiDrawImageScaled(s, ic, MakeRect(p.left + 10, y - 4, 40, 40), 255); ShDrawShortcutArrow(s, MakeRect(p.left + 10, y - 4, 40, 40)); }
    ShEditPaint(s, NameRect(c), &NameEdit, ShIsActive(w) && Fp.Focus == EL_NAME, CaretOn);
    y += 50;
    Sep(s, p, y);
    y += 22;
    const SH_PROGRAM *prog = ShFindProgram(TargetEdit.Text);
    SIZE_T tl = strlen(TargetEdit.Text);
    PCSTR kind = prog ? "Application (part of ApexOS 2003)" : tl && TargetEdit.Text[tl - 1] == '\\' ? "File folder"
               : tl > 4 && !_stricmp(TargetEdit.Text + tl - 4, ".exe") ? "Application" : "File";
    Row(s, p, y, "Target type:", kind);
    y += 22;
    if (prog) strcpy(b, "ApexOS 2003");
    else {
        strncpy(b, TargetEdit.Text, sizeof(b) - 1);
        b[sizeof(b) - 1] = 0;
        PCHAR sl = strrchr(b, '\\');
        if (sl && sl[1]) *sl = 0;
        if (!b[0]) strcpy(b, "-");
    }
    Row(s, p, y, "Target location:", b);
    y += 24;
    FontDraw(s, Apxw.FontUi, p.left + 14, TargetRect(c).top + 17, "Target:", RGB(20, 20, 20));
    ShEditPaint(s, TargetRect(c), &TargetEdit, ShIsActive(w) && Fp.Focus == EL_TARGET, CaretOn);
    if (prog) {
        _snprintf(b, sizeof(b), "Starts %s", prog->Name);
        FontDrawFit(s, Apxw.FontSmall, TargetRect(c).left, TargetRect(c).bottom + 14, b, RGB(96, 110, 126), p.right - TargetRect(c).left - 14);
    }
    ShDrawButton(s, LocButton(c), "Open File Location", w->Hot == EL_LOCATION, w->Pressed == EL_LOCATION);
    ShDrawButton(s, IconButton(c), "Change Icon...", w->Hot == EL_CHANGEICON, w->Pressed == EL_CHANGEICON);
    y = LocButton(c).bottom + 26;
    Sep(s, p, y - 12);
    ShUtf16ToUtf8(b, sizeof(b), Fp.Path, (ULONG)wcslen(Fp.Path));
    Row(s, p, y + 4, "Shortcut file:", b);
}

static VOID PaintPicker(PSHWINDOW w, PSURFACE s, RECT c, RECT p)
{
    FontDraw(s, Apxw.FontUiBold, p.left + 14, p.top + 26, "Select an icon from the list below:", RGB(20, 20, 20));
    for (int i = 0; i < ICON_COUNT; i++) {
        RECT r = PickCell(c, i);
        BOOLEAN sel = Fp.PickSel == i, hot = w->Hot == EL_ICON + i;
        if (sel || hot) ShDrawSelection(s, r, sel, hot);
        PAPXIMAGE img = *Icons[i].Big;
        if (img) GdiDrawImageScaled(s, img, MakeRect(r.left + 5, r.top + 5, 32, 32), 255);
    }
    ShDrawButton(s, PickButton(c, 0), "OK", w->Hot == EL_PICKOK, w->Pressed == EL_PICKOK);
    ShDrawButton(s, PickButton(c, 1), "Cancel", w->Hot == EL_PICKBACK, w->Pressed == EL_PICKBACK);
}

static VOID DropBox(PSURFACE s, RECT r, PCSTR Text, BOOLEAN En, BOOLEAN Hot)
{
    GdiFillRect(s, r, En ? RGB(255, 255, 255) : RGB(240, 240, 240));
    GdiRoundFrame(s, r, 0, Hot && En ? RGB(60, 120, 200) : RGB(160, 160, 160));
    FontDrawFit(s, Apxw.FontUi, r.left + 6, r.top + 17, Text, En ? RGB(20, 20, 20) : RGB(150, 150, 150), r.right - r.left - 30);
    LONG ax = r.right - 16, ay = r.top + 10;
    for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(ax + k, ay + k, 8 - 2 * k, 1), En ? RGB(60, 60, 60) : RGB(160, 160, 160));
}
static VOID Group(PSURFACE s, RECT r, PCSTR Title)
{
    GdiRoundFrame(s, r, 2, RGB(214, 214, 214));
    LONG tw = FontMeasure(Apxw.FontUi, Title);
    GdiFillRect(s, MakeRect(r.left + 6, r.top - 8, tw + 8, 16), RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, r.left + 10, r.top + 5, Title, RGB(20, 20, 20));
}
static VOID PaintCompat(PSHWINDOW w, PSURFACE s, RECT c, RECT p)
{
    FontDrawFit(s, Apxw.FontUi, p.left + 14, p.top + 24, "If this program isn't working correctly on this release,", RGB(20, 20, 20), p.right - p.left - 28);
    FontDrawFit(s, Apxw.FontUi, p.left + 14, p.top + 42, "try running it in compatibility mode for an earlier one.", RGB(20, 20, 20), p.right - p.left - 28);
    Group(s, MakeRect(p.left + 12, p.top + 78, p.right - p.left - 24, 82), "Compatibility mode");
    Check(s, CCheck(c, 0), Fp.COn, w->Hot == EL_CMODE, "Run this program in compatibility mode for:");
    DropBox(s, CModeBox(c), CompatModeNames[Fp.CPick], Fp.COn, w->Hot == EL_CMODELIST);
    Group(s, MakeRect(p.left + 12, p.top + 184, p.right - p.left - 24, 140), "Settings");
    Check(s, CCheck(c, 1), (Fp.CFlags & (COMPAT_256 | COMPAT_16BIT)) != 0, w->Hot == EL_CCOLOR, "Reduced color mode");
    DropBox(s, CColorBox(c), (Fp.CFlags & COMPAT_16BIT) ? "16-bit (65536) color" : "8-bit (256) color", (Fp.CFlags & (COMPAT_256 | COMPAT_16BIT)) != 0, w->Hot == EL_CCOLORLIST);
    Check(s, CCheck(c, 2), (Fp.CFlags & COMPAT_640) != 0, w->Hot == EL_C640, "Run in 640 x 480 screen resolution");
    Check(s, CCheck(c, 3), (Fp.CFlags & COMPAT_ADMIN) != 0, w->Hot == EL_CADMIN, "Run this program as an administrator");
    FontDrawFit(s, Apxw.FontSmall, p.left + 14, p.top + 350, "A program in a mode is told that release's (or that Windows') version.", RGB(96, 110, 126), p.right - p.left - 28);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = PanelRect(c);
    int tabs = TabCount();
    static const PCSTR names[3] = { "General", "Shortcut", "Compatibility" };
    for (int i = 0; i < tabs; i++) {
        int tab = TabOf(i);
        RECT r = TabRect(c, i);
        BOOLEAN on = Fp.Tab == tab;
        if (!on) r.top += 2;
        GdiFillRect(s, r, on ? RGB(255, 255, 255) : w->Hot == EL_TAB0 + i ? RGB(232, 240, 250) : RGB(236, 236, 236));
        GdiRoundFrame(s, r, 1, RGB(137, 140, 149));
        FontDraw(s, Apxw.FontUi, r.left + 12, r.top + 17, names[tab], RGB(20, 20, 20));
    }
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 1, RGB(137, 140, 149));
    for (int i = 0; i < tabs; i++) {
        int tab = TabOf(i);
        if (Fp.Tab == tab) { RECT r = TabRect(c, i); GdiFillRect(s, MakeRect(r.left + 1, p.top, r.right - r.left - 2, 1), RGB(255, 255, 255)); }
    }
    if (Fp.Picking) PaintPicker(w, s, c, p);
    else if (Fp.Tab == 2) PaintCompat(w, s, c, p);
    else if (Fp.Tab == 1) PaintShortcut(w, s, c, p);
    else PaintGeneral(w, s, c, p);
    ShDrawButton(s, ButtonRect(c, EL_OK), "OK", w->Hot == EL_OK, w->Pressed == EL_OK);
    ShDrawButton(s, ButtonRect(c, EL_CANCEL), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
    ShDrawFlatButton(s, ButtonRect(c, EL_APPLY), "Apply", w->Hot == EL_APPLY, w->Pressed == EL_APPLY, Fp.Dirty);
    if (Fp.Dirty) GdiRoundFrame(s, ButtonRect(c, EL_APPLY), 2, RGB(172, 172, 172));
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = EL_OK; id <= EL_APPLY; id++) { r = ButtonRect(c, id); if (PtInRect(&r, x, y)) return id; }
    for (int i = 0; i < TabCount(); i++) { r = TabRect(c, i); if (PtInRect(&r, x, y)) return i == 2 ? EL_TAB2 : EL_TAB0 + i; }
    if (Fp.Picking) {
        for (int i = 0; i < ICON_COUNT; i++) { r = PickCell(c, i); if (PtInRect(&r, x, y)) return EL_ICON + i; }
        r = PickButton(c, 0); if (PtInRect(&r, x, y)) return EL_PICKOK;
        r = PickButton(c, 1); if (PtInRect(&r, x, y)) return EL_PICKBACK;
        return 0;
    }
    if (Fp.Tab == 2) {
        for (int i = 0; i < 4; i++) { r = CCheck(c, i); r.right = r.left + 20 + FontMeasure(Apxw.FontUi, i == 0 ? "Run this program in compatibility mode for:" : i == 1 ? "Reduced color mode" : "Run this program as an administrator") + 8;
                                      if (PtInRect(&r, x, y)) return i == 0 ? EL_CMODE : i == 1 ? EL_CCOLOR : i == 2 ? EL_C640 : EL_CADMIN; }
        r = CModeBox(c); if (PtInRect(&r, x, y)) return EL_CMODELIST;
        r = CColorBox(c); if (PtInRect(&r, x, y)) return EL_CCOLORLIST;
        return 0;
    }
    r = NameRect(c); if (PtInRect(&r, x, y)) return EL_NAME;
    if (Fp.Tab == 1) {
        r = TargetRect(c); if (PtInRect(&r, x, y)) return EL_TARGET;
        r = LocButton(c); if (PtInRect(&r, x, y)) return EL_LOCATION;
        r = IconButton(c); if (PtInRect(&r, x, y)) return EL_CHANGEICON;
    } else {
        r = CheckRect(c, 0); if (PtInRect(&r, x, y)) return EL_RO;
        r = CheckRect(c, 1); if (PtInRect(&r, x, y)) return EL_HIDDEN;
    }
    return 0;
}

/* ------------------------------------------------------------ applying */
static BOOLEAN Apply(VOID)
{
    CHAR why[96], m[300];
    /* the shortcut's own settings first (the file may be renamed after) */
    if (Fp.Shortcut && (strcmp(TargetEdit.Text, Fp.Target) || strcmp(Fp.NewIcon, Fp.Icon))) {
        if (!TargetEdit.Text[0]) { ShErrorBox(&FilePropsWindow, "Properties", "A shortcut needs a target: the program, file or folder it opens."); return FALSE; }
        CHAR text[800];
        int n = _snprintf(text, sizeof(text), "[Shortcut]\r\nTarget=%s\r\nName=%s\r\n", TargetEdit.Text, Fp.LinkName[0] ? Fp.LinkName : NameEdit.Text);
        if (Fp.NewIcon[0]) n += _snprintf(text + n, sizeof(text) - n, "Icon=%s\r\n", Fp.NewIcon);
        NTSTATUS st = IoWriteWholeFile(Fp.Path, text, (ULONG)n);
        if (!NT_SUCCESS(st)) {
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "The shortcut couldn't be changed.\n\n%s", why);
            ShErrorBox(&FilePropsWindow, "Properties", m);
            return FALSE;
        }
        strcpy(Fp.Target, TargetEdit.Text);
        strcpy(Fp.Icon, Fp.NewIcon);
        ShShortcutsChanged();
    }
    /* Compatibility: C:\ApexOS\appcompat.ini, this program's line replaced */
    if (Fp.CompatPath[0]) {
        UCHAR om, of;
        CompatLookup(Fp.CompatPath, &om, &of);
        UCHAR nm = Fp.COn ? Fp.CPick : 0;
        if (om != nm || of != Fp.CFlags) {
            PCHAR d = NULL;
            ULONG n = 0;
            IoReadWholeFile(COMPAT_INI, (PVOID *)&d, &n);
            PCHAR out = ExAllocatePoolWithTag(NonPagedPool, n + 400, 'pmoC');
            if (out) {
                ULONG o = 0;
                CHAR me[300];
                ShUtf16ToUtf8(me, sizeof(me), Fp.CompatPath, (ULONG)wcslen(Fp.CompatPath));
                ULONG ml = (ULONG)strlen(me);
                for (ULONG i = 0; d && i < n;) {
                    ULONG j = i;
                    while (j < n && d[j] != '\n') j++;
                    BOOLEAN mine = j - i > ml && d[i + ml] == '|' && !_strnicmp(d + i, me, ml);
                    if (!mine && j > i) { memcpy(out + o, d + i, j - i); o += j - i; if (out[o - 1] != '\r') out[o++] = '\r'; out[o++] = '\n'; }
                    i = j + 1;
                }
                if (nm || Fp.CFlags) o += (ULONG)_snprintf(out + o, 400 - 8, "%s|%u|%u\r\n", me, nm, Fp.CFlags);
                IoWriteWholeFile(COMPAT_INI, out, o);
                ExFreePool(out);
            }
            if (d) ExFreePool(d);
        }
    }
    /* attributes */
    BOOLEAN ro = (Fp.Basic.FileAttributes & FILE_ATTRIBUTE_READONLY) != 0, hid = (Fp.Basic.FileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    if (ro != Fp.Ro || hid != Fp.Hidden) {
        HANDLE h;
        NTSTATUS st = ZwOpenFile(&h, Fp.Path, 0);
        if (NT_SUCCESS(st)) {
            FILE_BASIC_INFORMATION b;
            memset(&b, 0, sizeof(b));
            ULONG a = Fp.Basic.FileAttributes & ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN);
            if (Fp.Ro) a |= FILE_ATTRIBUTE_READONLY;
            if (Fp.Hidden) a |= FILE_ATTRIBUTE_HIDDEN;
            b.FileAttributes = a ? a : FILE_ATTRIBUTE_NORMAL;
            st = ZwSetInformationFile(h, &b, sizeof(b), FileBasicInformation);
            ZwClose(h);
        }
        if (!NT_SUCCESS(st)) {
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "The attributes couldn't be changed.\n\n%s", why);
            ShErrorBox(&FilePropsWindow, "Properties", m);
            return FALSE;
        }
        Fp.Basic.FileAttributes = (Fp.Basic.FileAttributes & ~(FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_HIDDEN)) |
                                  (Fp.Ro ? FILE_ATTRIBUTE_READONLY : 0) | (Fp.Hidden ? FILE_ATTRIBUTE_HIDDEN : 0);
    }
    /* the name */
    WCHAR want[128];
    CHAR nm[200];
    strncpy(nm, NameEdit.Text, sizeof(nm) - 5);
    nm[sizeof(nm) - 5] = 0;
    if (Fp.Shortcut) strcat(nm, ".lnk");
    Utf8ToUtf16(want, ARRAYSIZE(want), nm);
    if (NameEdit.Text[0] && wcscmp(want, Fp.Name)) {
        for (PWCHAR q = want; *q; q++)
            if (wcschr(L"\\/:*?\"<>|", *q)) { ShErrorBox(&FilePropsWindow, "Properties", "A file name can't contain any of these characters:\n\\ / : * ? \" < > |"); return FALSE; }
        NTSTATUS st = ShRenameItem(Fp.Path, want);
        if (st != STATUS_PENDING && !NT_SUCCESS(st)) {
            ShStatusText(st, why, sizeof(why));
            _snprintf(m, sizeof(m), "\"%s\" couldn't be renamed.\n\n%s", nm, why);
            ShErrorBox(&FilePropsWindow, "Properties", m);
            return FALSE;
        }
        if (NT_SUCCESS(st)) {
            WCHAR np[260];
            ShJoinPath(np, ARRAYSIZE(np), Fp.Dir, want);
            wcscpy(Fp.Path, np);
            wcscpy(Fp.Name, want);
        }
    }
    Fp.Dirty = FALSE;
    ShFilesChanged();
    return TRUE;
}


static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id == EL_OK) { if (Apply()) ShCloseWindow(w); return; }
    if (id == EL_CANCEL) { ShCloseWindow(w); return; }
    if (id == EL_APPLY) { if (Fp.Dirty) Apply(); ShInvalidateWindow(w); return; }
    if (id == EL_TAB0 || id == EL_TAB1 || id == EL_TAB2) {
        int i = id == EL_TAB2 ? 2 : id - EL_TAB0;
        Fp.Tab = TabOf(i);
        Fp.Picking = FALSE;
        Fp.Focus = 0;
    } else if (id == EL_NAME) { Fp.Focus = EL_NAME; ShEditClick(&NameEdit, NameRect(c), x); }
    else if (id == EL_TARGET) { Fp.Focus = EL_TARGET; ShEditClick(&TargetEdit, TargetRect(c), x); }
    else if (id == EL_RO) { Fp.Ro = !Fp.Ro; Fp.Dirty = TRUE; }
    else if (id == EL_CMODE) { Fp.COn = !Fp.COn; Fp.Dirty = TRUE; }
    else if (id == EL_CCOLOR) { if (Fp.CFlags & (COMPAT_256 | COMPAT_16BIT)) Fp.CFlags &= ~(COMPAT_256 | COMPAT_16BIT); else Fp.CFlags |= COMPAT_256; Fp.Dirty = TRUE; }
    else if (id == EL_C640) { Fp.CFlags ^= COMPAT_640; Fp.Dirty = TRUE; }
    else if (id == EL_CADMIN) { Fp.CFlags ^= COMPAT_ADMIN; Fp.Dirty = TRUE; }
    else if (id == EL_CMODELIST && Fp.COn) {
        UCHAR modes[COMPAT_MAX];
        int n = CompatListed(modes);
        static SH_MENU_ITEM m[COMPAT_MAX + 1];
        int k = 0;
        for (int i = 0; i < n; i++) {
            if (i && modes[i] >= COMPAT_WIN_FIRST && modes[i - 1] < COMPAT_WIN_FIRST) m[k++] = (SH_MENU_ITEM){ NULL, 0 };   /* the Windows modes, under a line */
            m[k++] = (SH_MENU_ITEM){ CompatModeNames[modes[i]], 1000 + modes[i], FALSE, Fp.CPick == modes[i], .Radio = TRUE };
        }
        RECT b = CModeBox(c);
        ShShowPopupMenu(w, m, (ULONG)k, b.left, b.bottom);
    } else if (id == EL_CCOLORLIST && (Fp.CFlags & (COMPAT_256 | COMPAT_16BIT))) {
        static SH_MENU_ITEM m[2];
        m[0] = (SH_MENU_ITEM){ "8-bit (256) color", 1100, FALSE, (Fp.CFlags & COMPAT_256) != 0, .Radio = TRUE };
        m[1] = (SH_MENU_ITEM){ "16-bit (65536) color", 1101, FALSE, (Fp.CFlags & COMPAT_16BIT) != 0, .Radio = TRUE };
        RECT b = CColorBox(c);
        ShShowPopupMenu(w, m, 2, b.left, b.bottom);
    }
    else if (id == EL_HIDDEN) { Fp.Hidden = !Fp.Hidden; Fp.Dirty = TRUE; }
    else if (id == EL_LOCATION) {
        CHAR t[260];
        strcpy(t, TargetEdit.Text);
        PCHAR sl = strrchr(t, '\\');
        if (ShFindProgram(t) || !sl) ShErrorBox(w, "Shortcut", "This shortcut starts a program that's part of ApexOS 2003, so it has no folder to show.");
        else {
            if (sl[1]) *sl = 0; else if (sl > t) { *sl = 0; sl = strrchr(t, '\\'); if (sl) *sl = 0; }
            if (strlen(t) == 2) strcat(t, "\\");
            WCHAR p[260];
            Utf8ToUtf16(p, ARRAYSIZE(p), t);
            ExplorerOpenFolder(p);
        }
    } else if (id == EL_CHANGEICON) {
        Fp.Picking = TRUE;
        Fp.PickSel = -1;
        for (int i = 0; i < ICON_COUNT; i++) if (!_stricmp(Icons[i].Key, Fp.NewIcon)) Fp.PickSel = i;
    } else if (id >= EL_ICON && id < EL_ICON + ICON_COUNT) {
        Fp.PickSel = id - EL_ICON;
        if (Dbl) { strcpy(Fp.NewIcon, Icons[Fp.PickSel].Key); Fp.Picking = FALSE; Fp.Dirty = TRUE; }
    } else if (id == EL_PICKOK) {
        if (Fp.PickSel >= 0) { strcpy(Fp.NewIcon, Icons[Fp.PickSel].Key); Fp.Dirty = TRUE; }
        Fp.Picking = FALSE;
    } else if (id == EL_PICKBACK) Fp.Picking = FALSE;
    else Fp.Focus = 0;
    CaretOn = TRUE;
    LastBlink = ShTicks();
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { if (Fp.Picking) { Fp.Picking = FALSE; ShInvalidateWindow(w); } else ShCloseWindow(w); return; }
    if (k->Code == 0x1C) { if (Fp.Picking) Click(w, EL_PICKOK, 0, 0, FALSE); else Click(w, EL_OK, 0, 0, FALSE); return; }
    if (k->Code == 0x0F && k->Ctrl && !Fp.Picking) {       /* Ctrl+Tab: the next tab */
        int n = TabCount(), i = 0;
        while (i < n && TabOf(i) != Fp.Tab) i++;
        Fp.Tab = TabOf((i + (k->Shift ? n - 1 : 1)) % n);
        Fp.Focus = 0;
        ShInvalidateWindow(w);
        return;
    }
    if (k->Code == 0x0F && !Fp.Picking) {                  /* Tab: the next box */
        Fp.Focus = Fp.Focus == EL_NAME && Fp.Tab == 1 ? EL_TARGET : EL_NAME;
        ShInvalidateWindow(w);
        return;
    }
    PSH_EDIT e = Fp.Focus == EL_NAME ? &NameEdit : Fp.Focus == EL_TARGET && Fp.Tab == 1 ? &TargetEdit : NULL;
    if (e && !Fp.Picking) {
        CHAR before[260];
        strcpy(before, e->Text);
        if (ShEditKey(e, k)) {
            if (strcmp(before, e->Text)) Fp.Dirty = TRUE;
            CaretOn = TRUE;
            LastBlink = ShTicks();
            ShInvalidateWindow(w);
        }
    }
}

static VOID Tick(PSHWINDOW w)
{
    if (!Fp.Focus || !ShIsActive(w)) return;
    ULONGLONG now = ShTicks();
    if (now - LastBlink < ShCaretBlink) return;
    LastBlink = now;
    CaretOn = !CaretOn;
    RECT c = ShClientRect(w);
    ShInvalidate(Fp.Focus == EL_NAME ? NameRect(c) : TargetRect(c));
}

VOID ShShowFileProperties(PCWSTR Path)
{
    Load(Path);
    PSHWINDOW w = &FilePropsWindow;
    if (!w->Open) {
        RECT wa = ShWorkArea();
        LONG ww = CLIENT_W + 2 * FRAME, hh = CLIENT_H + TITLE_H + FRAME;
        w->Rect = MakeRect((wa.right - ww) / 2 + 40, MAX(0, (wa.bottom - hh) / 2), ww, hh);
    }
    w->Icon = ShIcons.Doc16;
    ShOpenWindow(w);
    ShBringToFront(w);
    ShInvalidateWindow(w);
}

static VOID MenuCommand(PSHWINDOW w, int Cmd)
{
    if (Cmd >= 1000 && Cmd < 1000 + COMPAT_MAX) { Fp.CPick = (UCHAR)(Cmd - 1000); Fp.Dirty = TRUE; }
    else if (Cmd == 1100 || Cmd == 1101) { Fp.CFlags = (UCHAR)((Fp.CFlags & ~(COMPAT_256 | COMPAT_16BIT)) | (Cmd == 1100 ? COMPAT_256 : COMPAT_16BIT)); Fp.Dirty = TRUE; }
    ShInvalidateWindow(w);
}

VOID FilePropsInitialize(VOID)
{
    SHWINDOW *w = &FilePropsWindow;
    w->Title = "Properties";
    w->Icon = ShIcons.Doc16;
    w->Rect = MakeRect(300, 60, CLIENT_W + 2 * FRAME, CLIENT_H + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->MenuCommand = MenuCommand;
}
