/*
 * shell.c - the ApexOS desktop shell and window manager
 *
 * Owns the screen after boot: wallpaper, desktop icon, overlapping glass
 * windows (move, resize from any edge, maximize, Aero Snap, minimize), the
 * taskbar, the start menu, popup menus, the cursor, Alt+Tab and the theme.
 * Runs as the "Desktop" kernel thread and reads input from
 * \Device\KeyboardClass0 and \Device\PointerClass0 with IRPs, like win32k's
 * raw input thread.
 */
#include "shell.h"
#include "asp.h"

#define MAX_DESK    128
#define EDGE        6           /* resize border thickness */
#define CORNER      16
#define POPUP_ROW   24
#define POPUP_SEP   9
#define MAX_POPUP   48

typedef enum {
    HP_NONE, HP_DESKTOP, HP_DESKICON, HP_TASKBAR, HP_ORB, HP_TASKBTN, HP_SHOWDESK, HP_MENU, HP_MENU_ITEM,
    HP_WIN_TITLE, HP_WIN_CLOSE, HP_WIN_MAX, HP_WIN_MIN, HP_WIN_CLIENT, HP_WIN_EDGE, HP_POPUP, HP_SUBPOPUP,
    HP_SPEAKER, HP_VOLUME, HP_NETTRAY, HP_APPTRAY, HP_BALLOON,
    HP_CLOCK, HP_GADGET, HP_ACTION, HP_PREVIEW, HP_SNAPLAYOUT, HP_BATTRAY, HP_BATFLY, HP_NETFLY,
} HIT_PART;

enum { EDGE_L = 1, EDGE_T = 2, EDGE_R = 4, EDGE_B = 8 };
enum {
    DESK_PERSONALIZE = 1, DESK_REFRESH, DESK_VIEW_SMALL, DESK_VIEW_MEDIUM, DESK_VIEW_LARGE, DESK_SHOWICONS,
    DESK_SORT_NAME, DESK_SORT_SIZE, DESK_SORT_TYPE, DESK_SORT_DATE, DESK_PASTE, DESK_NEWFOLDER, DESK_NEWTEXT,
    DESK_OPEN, DESK_OPENNOTEPAD, DESK_CUT, DESK_COPY, DESK_DELETE, DESK_RENAME, DESK_PROPERTIES,
    DESK_SOUNDS, DESK_DATETIME, DESK_MUTE, DESK_VOLUME, DESK_SHOWDESK, DESK_TBPROPS, DESK_CLOSEWIN, DESK_MINWIN, DESK_RESTOREWIN, DESK_RESOLUTION, DESK_TASKMGR, DESK_EMPTYGARBAGE, DESK_DELETENOW,
    DESK_AUTOARRANGE, DESK_SELECTALL, DESK_OPENLOCATION, DESK_DESKICON, DESK_DESKICON_LAST = DESK_DESKICON + 3,
    DESK_GADGET, DESK_GADGET_LAST = DESK_GADGET + 3, DESK_PIN, DESK_UNPIN, DESK_NEWWINDOW, DESK_CLOSEALL,
    DESK_GROUPWIN, DESK_GROUPWIN_LAST = DESK_GROUPWIN + 31,     /* ApexOS 2003: a window picked from a group's list */
};
enum { DK_COMPUTER, DK_USER, DK_EXPLORER, DK_SETUP, DK_GARBAGE, DK_ITEM };       /* desktop icon kinds (User, Explorer: Milestone 32) */
typedef enum { CUR_ARROW, CUR_WE, CUR_NS, CUR_NWSE, CUR_NESW } CURSOR_KIND;
typedef enum { DRAG_NONE, DRAG_MOVE_WIN, DRAG_RESIZE, DRAG_CLIENT, DRAG_VOLUME, DRAG_FILES, DRAG_DESKPRESS, DRAG_BAND, DRAG_MENUSCROLL, DRAG_ACSLIDER, DRAG_GADGET, DRAG_MENUITEM } DRAG_MODE;

typedef struct _HIT {
    HIT_PART Part;
    PSHWINDOW Win;
    int Element;
} HIT;

/* taskbar items (Milestone 25): the pinned programs, then the running ones, each program's
   windows on one button (or not: Taskbar Properties' "Combine taskbar buttons") */
#define TB_MAX_ITEMS 40
#define TB_MAX_WINS  16
#define TB_MAX_PINS  12
typedef struct _TB_ITEM {
    const SH_PROGRAM *Prog;     /* pinned or recognised; NULL: a program of its own (an .EXE's window) */
    PAPXIMAGE Icon;
    PSHWINDOW Win[TB_MAX_WINS];
    int N;
    BOOLEAN Pinned;
    RECT Rect;
} TB_ITEM;
static TB_ITEM TbItems[TB_MAX_ITEMS];
static int TbItemCount;
static BOOLEAN TbLabels;                     /* buttons with titles ("Never combine", or "when full" with room) */
static int TbMenuItem = -1;                  /* the item whose button was right-clicked */
static VOID LayoutItems(VOID);
static RECT ItemRect(int i);
static CHAR TbPins[TB_MAX_PINS][32];
static int TbPinCount = -1;                  /* -1: never set, the defaults */
static VOID SetPins(PCSTR List);
static VOID PinsText(PCHAR Out, ULONG Size);

/* taskbar previews, Aero Peek and snap layouts (Milestone 27) */
#define PV_MAX 16
static RECT PvRect;
static int PvItem = -1, PvHot = -1, PvCount, PvPending = -1;
static PSHWINDOW PvWin[PV_MAX];
static PSURFACE PvThumb[PV_MAX];
static ULONGLONG PvSince, PvLeftAt, PvHotSince, SdHotSince;
static PSHWINDOW PeekWin;
static BOOLEAN PeekAll;
static BOOLEAN Peeking(VOID) { return PeekWin != NULL || PeekAll; }
static PSHWINDOW SlWin;
static RECT SlRect;
static int PvHitTest(LONG x, LONG y);
static int SlHitTest(LONG x, LONG y);
static VOID DrawPreview(PSURFACE s);
static VOID DrawSnapLayouts(PSURFACE s);
static VOID DrawGhost(PSURFACE s, PSHWINDOW w);

/* ------------------------------------------------------------ themes */
APX_THEME ShThemes[SH_THEME_COUNT] = {
    /* ApexOS 2003: Kid's Toy (Windows XP's era) in its three colours, Blue first and the default, then
       Classic Y2K (XP's "Windows Classic"), then the Desktop Themes from Apex Plus 97 and custom themes */
    { "Blue", "Matte blue plastic title bars over green hills and white clouds", L"\\SystemRoot\\WEB\\LUNAB.JPG", L"\\SystemRoot\\WEB\\THUMB10.AIM",
      { 0, 84, 227 }, { 36, 94, 220 }, { 49, 106, 197 }, STYLE_LUNA, FALSE },
    { "Olive Green", "Soft olive title bars, golden hour over rolling hills", L"\\SystemRoot\\WEB\\LUNAG.JPG", L"\\SystemRoot\\WEB\\THUMB11.AIM",
      { 132, 154, 96 }, { 150, 168, 110 }, { 120, 140, 80 }, STYLE_LUNA, FALSE },
    { "Silver", "Matte silver title bars and a pale silver taskbar", L"\\SystemRoot\\WEB\\LUNAS.JPG", L"\\SystemRoot\\WEB\\THUMB12.AIM",
      { 196, 198, 214 }, { 204, 206, 220 }, { 120, 124, 150 }, STYLE_LUNA, FALSE },
    { "Classic Y2K", "Warm grey buttons and a fading blue title bar, as at the turn of the century", NULL, L"\\SystemRoot\\WEB\\THUMB13.AIM",
      { 10, 36, 106 }, { 212, 208, 200 }, { 10, 36, 106 }, STYLE_CLASSIC, FALSE, .Background = 0xFF3A6EA5, .Look = LOOK_Y2K },
    /* the Desktop Themes from Apex Plus 97, redrawn for Apex99: each one's colours and a new, larger picture */
    { "Cyberspace", "A neon sun sinking over the grid (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSCYB.JPG", NULL,
      { 102, 0, 153 }, { 204, 204, 255 }, { 153, 0, 204 }, STYLE_CLASSIC, FALSE, .Background = 0xFF140028, .Look = LOOK_Y2K, .Title2 = { 255, 0, 204 } },
    { "Deep Space", "Ringed planets among the nebulae (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSSPC.JPG", NULL,
      { 0, 0, 51 }, { 170, 170, 190 }, { 0, 0, 102 }, STYLE_CLASSIC, FALSE, .Background = 0xFF000014, .Look = LOOK_Y2K, .Title2 = { 51, 102, 204 } },
    { "Ocean Floor", "Fish, coral and shafts of sunlight (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSSEA.JPG", NULL,
      { 0, 102, 153 }, { 180, 220, 220 }, { 0, 102, 153 }, STYLE_CLASSIC, FALSE, .Background = 0xFF003366, .Look = LOOK_Y2K, .Title2 = { 0, 204, 204 } },
    { "Rainforest", "A parrot in the leaves (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSJNG.JPG", NULL,
      { 0, 102, 0 }, { 200, 210, 170 }, { 0, 128, 0 }, STYLE_CLASSIC, FALSE, .Background = 0xFF00501E, .Look = LOOK_Y2K, .Title2 = { 102, 204, 51 } },
    { "Haunted Manor", "A full moon over the old house (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSHAU.JPG", NULL,
      { 51, 0, 51 }, { 180, 170, 190 }, { 102, 0, 102 }, STYLE_CLASSIC, FALSE, .Background = 0xFF14001E, .Look = LOOK_Y2K, .Title2 = { 153, 51, 153 } },
    { "Memphis Party", "Squiggles, triangles and confetti (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSMEM.JPG", NULL,
      { 255, 51, 153 }, { 230, 230, 220 }, { 153, 51, 255 }, STYLE_CLASSIC, FALSE, .Background = 0xFF00B4AA, .Look = LOOK_Y2K, .Title2 = { 0, 204, 204 } },
    { "Circuit Board", "Inside your computer (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSPCB.JPG", NULL,
      { 0, 102, 51 }, { 190, 200, 190 }, { 0, 128, 64 }, STYLE_CLASSIC, FALSE, .Background = 0xFF005A28, .Look = LOOK_Y2K, .Title2 = { 204, 170, 51 } },
    { "Arcade", "Little aliens, row on row (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSARC.JPG", NULL,
      { 0, 0, 153 }, { 200, 200, 200 }, { 255, 51, 0 }, STYLE_CLASSIC, FALSE, .Background = 0xFF000000, .Look = LOOK_Y2K, .Title2 = { 255, 0, 0 } },
    { "Dinosaurs", "A long neck by the volcano (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSDIN.JPG", NULL,
      { 102, 51, 0 }, { 210, 195, 160 }, { 153, 76, 0 }, STYLE_CLASSIC, FALSE, .Background = 0xFF5A3C1E, .Look = LOOK_Y2K, .Title2 = { 204, 153, 51 } },
    { "Desert Highway", "The road into the sunset (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSDSR.JPG", NULL,
      { 153, 51, 51 }, { 220, 200, 170 }, { 204, 102, 51 }, STYLE_CLASSIC, FALSE, .Background = 0xFF965032, .Look = LOOK_Y2K, .Title2 = { 255, 153, 51 } },
    { "Mainframe", "READY. in green on black (from Apex Plus 97)", L"\\SystemRoot\\WEB\\PLUSMFR.JPG", NULL,
      { 0, 80, 0 }, { 170, 190, 170 }, { 0, 102, 0 }, STYLE_CLASSIC, FALSE, .Background = 0xFF001400, .Look = LOOK_Y2K, .Title2 = { 0, 160, 0 } },
};
ULONG ShLook;

SH_SETTINGS ShSettings = { SH_DEFAULT_THEME, 55, TRUE, 1, 0, FALSE, FALSE, DESKICON_DEFAULT };
SH_COLORS ShColors;
CHAR ShSettingsStatus[96];

/* ------------------------------------------------------------ state */
static PSHWINDOW Windows[MAX_WINDOWS];
static int WinCount;
static PSHWINDOW ZOrder[MAX_WINDOWS];       /* last = topmost */
static int ZCount;

LONG ShMouseX, ShMouseY;
ULONG ShClicks, ShKeysPressed;
CHAR ShLastKey[64] = "none yet";
SH_ICONS ShIcons;

static LONG W, H;
static BOOLEAN CursorVisible;
static CURSOR_KIND CursorKind;
static RECT Dirty;                  /* everything waiting to be drawn, as one rectangle */
/* ...and as a few separate ones, so a menu at one end of the screen and the clock at the other
   don't redraw everything between them: Flush draws these one by one */
#define DIRTY_MAX 8
static RECT DirtyList[DIRTY_MAX];
static int DirtyN;
static VOID ClearDirty(VOID) { Dirty = (RECT){ 0, 0, 0, 0 }; DirtyN = 0; }
static VOID SlowFrame(PCSTR What, RECT R, ULONGLONG Start);
static HIT Hot, Pressed;
static int GadgetDrag;
static PAPXIMAGE FamilyArrow[STYLE_COUNT];          /* each family's pointer (Milestone 27); Aero's is ARROW.AIM */
static BOOLEAN MenuOpen;
static DRAG_MODE DragMode;
static PSHWINDOW DragWin;
static LONG DragDX, DragDY, DragEdges;
static RECT DragStartRect;
static LONG DragStartX, DragStartY;
static BOOLEAN DragMoved;
static RECT SnapPreview;
static int SnapKind;                         /* 0 none, 1 left, 2 right, 3 maximize */
static HIT LastClick;
static ULONGLONG LastClickTime;
static int IconSelected = -1;              /* desktop icon index */
static BOOLEAN FromDisc;                    /* running from the ApexOS disc (Setup is offered) */
CHAR ShUserName[64], ShComputerName[64] = "APEXOS-PC";
CHAR ShOwnerName[64], ShOrgName[64], ShWorkgroup[32] = "WORKGROUP";
static BOOLEAN ShiftDown, CtrlDown, AltDown, CapsLock, RightCtrlDown, WinDown, WinCombo;
ULONG ShModifiers(VOID) { return (ShiftDown ? SH_MOD_SHIFT : 0) | (CtrlDown ? SH_MOD_CTRL : 0) | (AltDown ? SH_MOD_ALT : 0); }
BOOLEAN ShSetupMode;                         /* the Setup environment: no taskbar, desktop or Start menu */
BOOLEAN ShFirstBoot;
static BOOLEAN LogonActive;                  /* the Welcome or locked screen is up */
static ULONG LogonMode;
static PSURFACE UacBack;                     /* the dimmed screen behind a UAC prompt */
static ULONG CrashScrollCount;
static ULONGLONG LastAbsoluteTick;
static TIME_FIELDS Now;
static PDEVICE_OBJECT KbdDev, MouDev;
static BOOLEAN SafeMode;
static PSHWINDOW PeekHidden[MAX_WINDOWS];   /* windows hidden by "show desktop" */
static int PeekCount;

/* popup menu, with one level of submenus */
static BOOLEAN PopupOpen;
static PSHWINDOW PopupOwner;
static SH_MENU_ITEM PopupItems[MAX_POPUP];
static ULONG PopupCount;
static RECT PopupRect;
static int PopupHot = -1;
static BOOLEAN SubOpen;
static int SubParent = -1;                  /* the item in the main menu that owns the submenu */
static SH_MENU_ITEM SubItems[MAX_POPUP];
static ULONG SubCount;
static RECT SubRect;
static int SubHot = -1;

/* the desktop */
typedef struct _DESK_ITEM {
    int Kind;
    WCHAR Name[128];
    CHAR Utf8[192];
    ULONG Attr;
    ULONGLONG Size;
    LARGE_INTEGER Mtime;
    LONG Col, Row;                          /* its cell on the desktop's grid */
    BOOLEAN Sel;
    BOOLEAN Shortcut;
} DESK_ITEM;
static DESK_ITEM *Desk, *OldDesk;
static int DeskCount, OldDeskCount;
static WCHAR DeskPath[260], OldDeskPath[260];
static BOOLEAN DeskPathOk, DesktopFocused;
static BOOLEAN DeskResort;                  /* "Sort by": lay every icon out again in order */

/* dragging files: from the desktop or a window, onto a folder, the desktop or the Garbage Bin */
static struct {
    BOOLEAN Active;
    PSHWINDOW Source;                       /* NULL: the desktop */
    WCHAR Paths[FO_MAX_ITEMS][260];
    ULONG Count;
    PAPXIMAGE Icon;
    RECT Ghost;                             /* where it was last drawn */
    CHAR Label[128];
    PSHWINDOW HoverWin;
    int HoverIcon;                          /* a desktop icon it would go into */
    SH_DROP_KIND Kind;
    WCHAR Dir[260];
    BOOLEAN Copy;
    BOOLEAN DeskMove;                       /* desktop icons moving around the desktop */
    BOOLEAN OnDesktop;                      /* the pointer is over the desktop itself */
} FDrag;
static int DeskPress = -1;                  /* the icon the button went down on */
static LONG BandX0, BandY0;
static RECT BandRect;
static BOOLEAN BandOn;
static BOOLEAN BandBase[MAX_DESK];          /* what was selected when a Ctrl+band began */
static struct { LONG X, Y; ULONGLONG Until; } DeskPlace;     /* where items dropped on the desktop go */
static struct { PSHWINDOW W; SH_DROP_TARGET Fn; } DropTargets[16];
static int DropTargetCount;

/* the speaker in the notification area and its volume slider */
static BOOLEAN VolOpen;
static PSHWINDOW TbMenuWin;                 /* the window whose taskbar button was right-clicked */

ULONGLONG ShTicks(VOID) { return KeQueryTickCount(); }

/* ------------------------------------------------------------ clipboard */
static PCHAR ClipText;
static ULONG ClipLen;

VOID ShSetClipboardText(PCSTR Text, ULONG Length)
{
    PCHAR copy = Length ? ExAllocatePoolWithTag(NonPagedPool, Length + 1, 'pilC') : NULL;
    if (Length && !copy) return;
    if (copy) { memcpy(copy, Text, Length); copy[Length] = 0; }
    if (ClipText) ExFreePool(ClipText);
    ClipText = copy;
    ClipLen = Length;
    if (Length) ShClipHistoryAdd(Text, Length);        /* Win+V (Milestone 36) */
}

PCSTR ShGetClipboardText(PULONG Length)
{
    if (Length) *Length = ClipLen;
    return ClipLen ? ClipText : NULL;
}

VOID ShDing(VOID) { ShPlaySound(SND_DING); }

BOOLEAN ShIsTextFileName(PCWSTR Name)
{
    static const PCWSTR exts[] = { L"TXT", L"INI", L"LOG", L"MD", L"CFG", L"BAT", L"CMD", L"C", L"H", L"ASM",
                                   L"CSV", L"JSON", L"XML", L"HTM", L"HTML", L"CSS", L"JS", L"PY", L"INF", L"NFO" };
    PCWSTR dot = NULL;
    for (PCWSTR p = Name; *p; p++) if (*p == '.') dot = p;
    if (!dot) return FALSE;
    for (ULONG i = 0; i < ARRAYSIZE(exts); i++) {
        PCWSTR a = dot + 1, b = exts[i];
        while (*a && *b && (*a >= 'a' && *a <= 'z' ? *a - 32 : *a) == *b) { a++; b++; }
        if (!*a && !*b) return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------ helpers */
ULONG ShMix(ULONG A, ULONG B, ULONG T)
{
    ULONG r = (GetR(A) * (255 - T) + GetR(B) * T) / 255;
    ULONG g = (GetG(A) * (255 - T) + GetG(B) * T) / 255;
    ULONG b = (GetB(A) * (255 - T) + GetB(B) * T) / 255;
    return RGB(r, g, b);
}

ULONG ShUtf16ToUtf8(PCHAR Out, ULONG OutSize, PCWSTR In, ULONG InChars)
{
    ULONG n = 0;
    for (ULONG i = 0; i < InChars && In[i]; i++) {
        WCHAR c = In[i];
        if (c < 0x80) { if (n + 1 >= OutSize) break; Out[n++] = (CHAR)c; }
        else if (c < 0x800) {
            if (n + 2 >= OutSize) break;
            Out[n++] = (CHAR)(0xC0 | (c >> 6)); Out[n++] = (CHAR)(0x80 | (c & 0x3F));
        } else {
            if (n + 3 >= OutSize) break;
            Out[n++] = (CHAR)(0xE0 | (c >> 12)); Out[n++] = (CHAR)(0x80 | ((c >> 6) & 0x3F));
            Out[n++] = (CHAR)(0x80 | (c & 0x3F));
        }
    }
    if (OutSize) Out[n] = 0;
    return n;
}

VOID ShFormatSize(PCHAR Out, ULONG Size, ULONGLONG Bytes)
{
    if (Bytes < 1024) _snprintf(Out, Size, "%u bytes", (ULONG)Bytes);
    else if (Bytes < 1024 * 1024) _snprintf(Out, Size, "%u KB", (ULONG)((Bytes + 1023) / 1024));
    else if (Bytes < 1024ull * 1024 * 1024) {
        ULONG t = (ULONG)(Bytes * 10 / (1024 * 1024));
        _snprintf(Out, Size, "%u.%u MB", t / 10, t % 10);
    } else {
        ULONG t = (ULONG)(Bytes * 100 / (1024ull * 1024 * 1024));
        _snprintf(Out, Size, "%u.%02u GB", t / 100, t % 100);
    }
}

VOID ShFormatTime(PCHAR Out, ULONG Size, LARGE_INTEGER Time)
{
    if (!Time.QuadPart) { if (Size) Out[0] = 0; return; }
    TIME_FIELDS tf;
    RtlTimeToTimeFields(&Time, &tf);
    ULONG h12 = tf.Hour % 12 ? tf.Hour % 12 : 12;
    _snprintf(Out, Size, "%u/%u/%u %u:%02u %s", tf.Month, tf.Day, tf.Year, h12, tf.Minute, tf.Hour < 12 ? "AM" : "PM");
}

/* ------------------------------------------------------------ icon sets (Milestone 29)
   Every icon has a copy in each era's style in ICONS\<set> beside it (tools/iconsets.py): the
   system's in SYSTEM32\ICONS\<set>, Apex Office's and Apex Plus's in their folders' ICONS\<set>.
   Loading an .AIM picks the copy for the set in use, when there is one. */
ULONG ShIconSet;
const PCSTR ShIconSetNames[ICONSET_COUNT] = { "Match the theme", "Fluent (Windows 11)", "Metro Classic (Windows 8)", "Metro 2015 (Windows 10)",
                                              "Aero (Windows Vista/7)", "Kid's Toy (Windows XP)", "Classic (Windows 9x)" };
static PCWSTR const IconSetDirs[ICONSET_COUNT] = { NULL, NULL, L"M8", L"M10", L"AERO", NULL, L"CLASSIC" };   /* (ApexOS 2003: Kid's Toy's are the base icons, XP's style) */
ULONG ShEffectiveIconSet(VOID)
{
    if (ShIconSet && ShIconSet < ICONSET_COUNT) return ShIconSet;
    switch (ShStyle) {
    case STYLE_FLUENT: return ICONSET_FLUENT;
    case STYLE_METRO: return ShLook == LOOK_METRO10 ? ICONSET_METRO10 : ICONSET_METRO8;
    case STYLE_LUNA: return ICONSET_LUNA;
    case STYLE_CLASSIC: return ICONSET_CLASSIC;
    default: return ICONSET_AERO;
    }
}

static BOOLEAN IconSetPath(PCWSTR Path, PWCHAR Out, ULONG Chars)
{
    ULONG set = ShEffectiveIconSet();
    PCWSTR dir = set == ICONSET_CLASSIC ? (ShColorDepth <= 16 ? L"W2K16" : L"W2K") : IconSetDirs[set];   /* Apex99: 2000's icons, 16- or 256-colour */
    SIZE_T n = wcslen(Path);
    if (!dir || n < 5 || n + 24 >= Chars || _wcsicmp(Path + n - 4, L".AIM")) return FALSE;
    PCWSTR leaf = wcsrchr(Path, L'\\');
    if (!leaf) return FALSE;
    SIZE_T d = (SIZE_T)(leaf - Path);
    BOOLEAN inIcons = d >= 6 && !_wcsnicmp(leaf - 6, L"\\ICONS", 6);
    wcsncpy(Out, Path, d);
    Out[d] = 0;
    _snwprintf(Out + d, Chars - d, inIcons ? L"\\%s%s" : L"\\ICONS\\%s%s", dir, leaf);
    return TRUE;
}

PAPXIMAGE ShLoadImageFile(PCWSTR Path)
{
    PVOID data;
    ULONG size;
    WCHAR alt[300];
    if (IconSetPath(Path, alt, ARRAYSIZE(alt)) && NT_SUCCESS(IoReadWholeFile(alt, &data, &size))) {
        PAPXIMAGE img = ImgFromBuffer(data, size);
        if (img) return img;
        ExFreePool(data);
    }
    if (!NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) return NULL;
    PAPXIMAGE img = ImgFromBuffer(data, size);
    if (!img) ExFreePool(data);
    return img;
}

static VOID ShLoadIcons(VOID)
{
    PAPXIMAGE *slots[] = { &ShIcons.Folder, &ShIcons.Folder16, &ShIcons.Doc, &ShIcons.Doc16, &ShIcons.Txt,
                           &ShIcons.Txt16, &ShIcons.Hdd, &ShIcons.Hdd16, &ShIcons.Cd, &ShIcons.Cd16,
                           &ShIcons.Pc, &ShIcons.Pc16, &ShIcons.Notepad, &ShIcons.Notepad16,
                           &ShIcons.Cmd, &ShIcons.Cmd16, &ShIcons.Mine, &ShIcons.Mine16,
                           &ShIcons.Setup, &ShIcons.Setup16, &ShIcons.Speaker, &ShIcons.Speaker16,
                           &ShIcons.Copy, &ShIcons.Copy16,
                           &ShIcons.MbError, &ShIcons.MbWarn, &ShIcons.MbInfo, &ShIcons.MbQuestion,
                           &ShIcons.Display, &ShIcons.Display16, &ShIcons.ScrSave, &ShIcons.ScrSave16,
                           &ShIcons.Taskbar, &ShIcons.Taskbar16, &ShIcons.Palette, &ShIcons.Palette16,
                           &ShIcons.Picture, &ShIcons.Picture16, &ShIcons.CPanel, &ShIcons.CPanel16,
                           &ShIcons.TaskMgr, &ShIcons.TaskMgr16, &ShIcons.Users, &ShIcons.Users16,
                           &ShIcons.Shield, &ShIcons.Shield16, &ShIcons.Garbage, &ShIcons.Garbage16,
                           &ShIcons.GarbageFull, &ShIcons.GarbageFull16, &ShIcons.Paint, &ShIcons.Paint16,
                           &ShIcons.Cards, &ShIcons.Cards16, &ShIcons.Media, &ShIcons.Media16,
                           &ShIcons.Pinball, &ShIcons.Pinball16, &ShIcons.Photos, &ShIcons.Photos16,
                           &ShIcons.Floppy, &ShIcons.Floppy16, &ShIcons.Usb, &ShIcons.Usb16,
                           &ShIcons.Browser, &ShIcons.Browser16, &ShIcons.Network, &ShIcons.Network16,
                           &ShIcons.Admin, &ShIcons.Admin16, &ShIcons.Events, &ShIcons.Events16, &ShIcons.Security, &ShIcons.Security16,
                           &ShIcons.FDesktop, &ShIcons.FDesktop16, &ShIcons.FDownloads, &ShIcons.FDownloads16, &ShIcons.FDocuments, &ShIcons.FDocuments16,
                           &ShIcons.FMusic, &ShIcons.FMusic16, &ShIcons.FPictures, &ShIcons.FPictures16, &ShIcons.FVideos, &ShIcons.FVideos16,
                           &ShIcons.Server, &ShIcons.Server16, &ShIcons.SysAdmin, &ShIcons.SysAdmin16, &ShIcons.Connect, &ShIcons.Connect16,
                           &ShIcons.MediaCenter, &ShIcons.MediaCenter16, &ShIcons.Mouse, &ShIcons.Mouse16, &ShIcons.Zip, &ShIcons.Zip16, &ShIcons.Vpc, &ShIcons.Vpc16, &ShIcons.Clock, &ShIcons.Clock16, &ShIcons.Ease, &ShIcons.Ease16,
                           &ShIcons.Pos, &ShIcons.Pos16, &ShIcons.Rdp, &ShIcons.Rdp16, &ShIcons.Inventory, &ShIcons.Inventory16, &ShIcons.Policy, &ShIcons.Policy16,
                           &ShIcons.Classroom, &ShIcons.Classroom16,
                           &ShIcons.Keyboard, &ShIcons.Keyboard16, &ShIcons.Fonts, &ShIcons.Fonts16, &ShIcons.Printer, &ShIcons.Printer16,
                           &ShIcons.GameCtl, &ShIcons.GameCtl16, &ShIcons.Hardware, &ShIcons.Hardware16, &ShIcons.Mail, &ShIcons.Mail16,
                           &ShIcons.Themes, &ShIcons.Themes16, &ShIcons.System, &ShIcons.System16, &ShIcons.FolderOpt, &ShIcons.FolderOpt16 };
    static const PCWSTR names[] = { L"FOLDER", L"FOLDER16", L"DOC", L"DOC16", L"TXT", L"TXT16", L"HDD", L"HDD16",
                                    L"CD", L"CD16", L"PC", L"PC16", L"NOTE", L"NOTE16",
                                    L"CMD", L"CMD16", L"MINE", L"MINE16",
                                    L"SETUP", L"SETUP16", L"SPEAKER", L"SPEA16", L"COPY", L"COPY16",
                                    L"MBERROR", L"MBWARN", L"MBINFO", L"MBQUEST",
                                    L"DISPLAY", L"DISP16", L"SCRSAVE", L"SCRS16", L"TASKBAR", L"TASK16",
                                    L"PALETTE", L"PALE16", L"PICTURE", L"PICT16", L"CPANEL", L"CPAN16",
                                    L"TASKMGR", L"TMGR16", L"USERS", L"USERS16", L"SHIELD", L"SHLD16",
                                    L"GARBAGE", L"GARB16", L"GARBFULL", L"GARBF16", L"PAINT", L"PAINT16", L"CARDS", L"CARDS16", L"MEDIA", L"MEDIA16", L"PINBALL", L"PINB16", L"PHOTOS", L"PHOT16", L"FLOPPY", L"FLOP16", L"USBDRV", L"USB16",
                                    L"BROWSER", L"BROW16", L"NETWORK", L"NET16", L"ADMIN", L"ADMIN16", L"EVENTS", L"EVENT16", L"SECURE", L"SECUR16",
                                    L"FDESK", L"FDESK16", L"FDOWN", L"FDOWN16", L"FDOCS", L"FDOCS16", L"FMUSIC", L"FMUS16", L"FPICS", L"FPICS16", L"FVIDS", L"FVIDS16",
                                    L"SERVER", L"SERV16", L"SYSADMIN", L"SYSA16", L"CONNECT", L"CONN16", L"MEDIACTR", L"MCTR16", L"MOUSE", L"MOUSE16", L"ZIP", L"ZIP16", L"VPC", L"VPC16", L"DATETIME", L"DATE16", L"EASE", L"EASE16",
                                    L"POS", L"POS16", L"RDP", L"RDP16", L"INVENT", L"INVEN16", L"POLICY", L"POLIC16", L"CLASS", L"CLASS16",
                                    L"KEYBD", L"KEYB16", L"FONTS", L"FONTS16", L"PRINTER", L"PRNT16", L"GAMECTL", L"GAME16", L"HARDWR", L"HARD16",
                                    L"MAIL", L"MAIL16", L"THEMES", L"THEM16", L"SYSTEM", L"SYST16", L"FOLDOPT", L"FOPT16" };
    ULONG loaded = 0;
    PAPXIMAGE orb48 = ImgScale(Apxw.Orb, 48, 48), orb16 = ImgScale(Apxw.Orb, 16, 16);
    for (ULONG i = 0; i < ARRAYSIZE(names); i++) {
        WCHAR path[64] = L"\\SystemRoot\\SYSTEM32\\ICONS\\";
        SIZE_T n = wcslen(path), m = wcslen(names[i]);
        memcpy(path + n, names[i], m * 2);
        memcpy(path + n + m, L".AIM", 10);
        *slots[i] = ShLoadImageFile(path);
        if (*slots[i]) loaded++;
        else if (i < 24 || i >= 28) *slots[i] = (i & 1) ? orb16 : orb48;   /* no CD file system: fall back to the orb */
    }
    /* the user folders' icons: a plain folder if they're missing */
    PAPXIMAGE *ff[] = { &ShIcons.FDesktop, &ShIcons.FDesktop16, &ShIcons.FDownloads, &ShIcons.FDownloads16, &ShIcons.FDocuments,
                        &ShIcons.FDocuments16, &ShIcons.FMusic, &ShIcons.FMusic16, &ShIcons.FPictures, &ShIcons.FPictures16,
                        &ShIcons.FVideos, &ShIcons.FVideos16 };
    for (ULONG i = 0; i < ARRAYSIZE(ff); i++) if (*ff[i] == orb48 || *ff[i] == orb16) *ff[i] = (i & 1) ? ShIcons.Folder16 : ShIcons.Folder;
    FamilyArrow[STYLE_FLUENT] = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\ARROWFL.AIM");   /* Milestone 27 */
    FamilyArrow[STYLE_METRO] = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\ARROWME.AIM");
    FamilyArrow[STYLE_LUNA] = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\ARROWLU.AIM");
    FamilyArrow[STYLE_CLASSIC] = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\ARROWCL.AIM");
    Apxw.CursorWE = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\SIZEWE.AIM");
    Apxw.CursorNS = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\SIZENS.AIM");
    Apxw.CursorNWSE = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\SIZENWSE.AIM");
    Apxw.CursorNESW = ShLoadImageFile(L"\\SystemRoot\\CURSORS\\SIZENESW.AIM");
    DbgPrint("Shell: %u of %u icons loaded from \\SystemRoot, resize cursors %s\n", loaded, (ULONG)ARRAYSIZE(names),
             Apxw.CursorWE ? "loaded" : "missing");
}

/* the set in use changed: its icons (each set loaded once, then kept), and the windows that
   show the old ones change to the new */
#define ICON_SLOTS (sizeof(SH_ICONS) / sizeof(PAPXIMAGE))
static PAPXIMAGE IconCache[ICONSET_COUNT][ICON_SLOTS];
static ULONG IconsShown = (ULONG)-1;
VOID ShLoadInstalledPrograms(VOID);                     /* installed.c */
static VOID ShRefreshIcons(VOID)
{
    if (!ShIcons.Folder) return;                         /* not loaded yet (early in start-up) */
    ULONG set = ShEffectiveIconSet();
    if (set == ICONSET_MATCH) set = ICONSET_FLUENT;
    if (set == ICONSET_CLASSIC && ShColorDepth <= 16) set = ICONSET_METRO8;       /* (the 16-colour W2K icons' own slot; ApexOS 2003 has no Metro) */
    if (IconsShown == (ULONG)-1) { IconsShown = set == ICONSET_FLUENT ? set : ICONSET_FLUENT; memcpy(IconCache[ICONSET_FLUENT], &ShIcons, sizeof(ShIcons)); }
    if (set == IconsShown) return;
    PAPXIMAGE old[ICON_SLOTS];
    memcpy(old, &ShIcons, sizeof(ShIcons));
    if (IconCache[set][0]) memcpy(&ShIcons, IconCache[set], sizeof(ShIcons));
    else { ShLoadIcons(); memcpy(IconCache[set], &ShIcons, sizeof(ShIcons)); }
    PAPXIMAGE *now = (PAPXIMAGE *)&ShIcons;
    for (int i = 0; i < WinCount; i++)
        for (ULONG k = 0; k < ICON_SLOTS; k++) if (Windows[i]->Icon && Windows[i]->Icon == old[k]) { Windows[i]->Icon = now[k]; break; }
    IconsShown = set;
    ShLoadInstalledPrograms();                       /* Apex Office's and Apex Plus's in the Start menu */
    ShInvalidateStartMenu();
    ShInvalidate(MakeRect(0, 0, W, H));
    DbgPrint("Shell: icons: %s\n", ShIconSetNames[set]);
}
VOID ShRefreshIconsForDepth(VOID) { ShRefreshIcons(); }

VOID ShSetIconSet(ULONG Set)
{
    ShIconSet = Set < ICONSET_COUNT ? Set : ICONSET_MATCH;
    ShRefreshIcons();
}

BOOLEAN ShIconSetMissing(PCSTR Product)
{
    for (ULONG k = 0; k < ShProductCount; k++) {
        if (_stricmp(ShProducts[k].Name, Product)) continue;
        WCHAR p[260];
        ShJoinPath(p, ARRAYSIZE(p), ShProducts[k].Folder, L"ICONS\\M8");
        HANDLE h;
        if (NT_SUCCESS(ZwOpenFile(&h, p, FILE_DIRECTORY_FILE))) { ZwClose(h); return FALSE; }
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------ settings
   C:\Users\<you>\settings.ini once accounts exist, otherwise C:\ApexOS\settings.ini.
   A new account starts from the machine's C:\ApexOS\settings.ini, like Windows' Default profile. */
static BOOLEAN UserSettingsPath(PWCHAR Out, ULONG Chars, BOOLEAN Create)
{
    if (ShCurrentAccount < 0) return FALSE;
    WCHAR dir[260];
    if (!ShGetUserFolder(NULL, dir, ARRAYSIZE(dir), Create)) return FALSE;
    ShJoinPath(Out, Chars, dir, L"settings.ini");
    return TRUE;
}

static VOID ShLoadSettingsFile(VOID);
static VOID ShLoadSettings(VOID)
{
    ShLoadSettingsFile();
    /* a theme this edition doesn't come with (settings from another edition, or the default on Server) */
    if (!ShThemeAllowed(ShSettings.Theme)) ShSettings.Theme = ShFirstAllowedTheme(ShEffectiveEdition());
}

static VOID ShLoadSettingsFile(VOID)
{
    PVOID data;
    ULONG size;
    WCHAR path[260];
    BOOLEAN mine = UserSettingsPath(path, ARRAYSIZE(path), FALSE) && NT_SUCCESS(IoReadWholeFile(path, &data, &size));
    if (!mine && !NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\settings.ini", &data, &size))) {
        strcpy(ShSettingsStatus, "Using default settings");
        return;
    }
    ShColorDepth = 32;                      /* (ApexOS 2003: an installed system starts in 32-bit colour) */
    PCHAR p = data, end = p + size;
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR buf[512];
        ULONG n = MIN((ULONG)(p - line), (ULONG)sizeof(buf) - 1);
        memcpy(buf, line, n);
        buf[n] = 0;
        if (n && buf[n - 1] == '\r') buf[n - 1] = 0;
        p++;
        PCHAR eq = strchr(buf, '=');
        if (!eq) continue;
        *eq = 0;
        ULONG v = 0;
        for (PCHAR q = eq + 1; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
        if (!_stricmp(buf, "Theme") && v < SH_THEME_COUNT) ShSettings.Theme = v;
        else if (!_stricmp(buf, "GlassIntensity") && v <= 100) ShSettings.Intensity = v;
        else if (!_stricmp(buf, "GlassTransparency")) ShSettings.Transparency = v != 0;
        else if (!_stricmp(buf, "IconSize") && v <= 2) ShSettings.DeskIconSize = v;
        else if (!_stricmp(buf, "SortBy") && v <= 3) ShSettings.DeskSort = v;
        else if (!_stricmp(buf, "HideIcons")) ShSettings.DeskHideIcons = v != 0;
        else if (!_stricmp(buf, "AutoArrange")) ShSettings.DeskAutoArrange = v != 0;
        else if (!_stricmp(buf, "DesktopIcons")) ShSettings.DeskIcons = v & 15;
        else if (!_stricmp(buf, "AutoHide")) ShTaskbar.AutoHide = v != 0;
        else if (!_stricmp(buf, "Width") && v >= 640 && v <= 4096) ShSavedResW = v;
        else if (!_stricmp(buf, "Scale") && v >= 100 && v <= 300 && v % 25 == 0) ShDisplayScale = v;
        else if (!_stricmp(buf, "Colors") && ShColorDepthValid(v)) ShColorDepth = v;
        else if (!_stricmp(buf, "ClearType")) Apxw.ClearType = v != 0;
        else if (!_stricmp(buf, "Height") && v >= 480 && v <= 4096) ShSavedResH = v;
        else if (!_stricmp(buf, "Accelerate3D")) ShAccelerate3d = FALSE;        /* Apex99: no 3D desktop */
        else if (!_stricmp(buf, "PointerSpeed") && v >= 1 && v <= 20) ShPointerSpeed = (LONG)v;
        else if (!_stricmp(buf, "PointerPrecision")) ShPointerPrecision = v != 0;
        else if (!_stricmp(buf, "SwapButtons")) ShSwapButtons = v != 0;
        else if (!_stricmp(buf, "DoubleClickMs") && v >= 200 && v <= 900) ShDoubleClickMs = v;
        else if (!_stricmp(buf, "ShutdownScreen") && v <= EXIT_MATCH) ShExitStyle = v;
        else if (!_stricmp(buf, "IconSet") && v < ICONSET_COUNT) ShIconSet = v;
        else if (!_stricmp(buf, "NightLight")) ShNightLight = v != 0;
        else if (!_stricmp(buf, "FocusAssist")) ShFocusAssist = v != 0;
        else if (!_stricmp(buf, "DarkApps")) ShDarkApps = v != 0;
        else if (!_stricmp(buf, "Gadgets")) ShGadgetsShown = v & 15;
        else if (!_stricmp(buf, "GadgetPos")) {         /* x,y for each gadget */
            PCSTR q = eq + 1;
            for (int g = 0; g < 4 && *q; g++) {
                LONG xy[2] = { 0, 0 };
                for (int k = 0; k < 2; k++) { while (*q >= '0' && *q <= '9') xy[k] = xy[k] * 10 + (*q++ - '0'); if (*q == ',') q++; }
                ShGadgetX[g] = xy[0]; ShGadgetY[g] = xy[1];
            }
        }
        else if (!_stricmp(buf, "Animations")) ShAnimations = FALSE;            /* Apex99: windows aren't animated */
        else if (!_stricmp(buf, "ShowHidden")) ShShowHiddenFiles = v != 0;
        else if (!_stricmp(buf, "ShowSuperHidden")) ShShowSuperHidden = v != 0;
        else if (!_stricmp(buf, "FullPathTitle")) ShFullPathTitle = v != 0;
        else if (!_stricmp(buf, "KeyDelay")) { ShKeyRepeatDelay = MIN(v, 3u); I8042SetTypematic(ShKeyRepeatDelay, ShKeyRepeatRate); }
        else if (!_stricmp(buf, "KeyRate")) { ShKeyRepeatRate = MIN(v, 31u); I8042SetTypematic(ShKeyRepeatDelay, ShKeyRepeatRate); }
        else if (!_stricmp(buf, "CaretBlink") && v >= 100 && v <= 2000) ShCaretBlink = v;
        else if (!_stricmp(buf, "FollowWindow")) ShAutoResize = v != 0;
        else if (!_stricmp(buf, "SmallButtons")) ShTaskbar.Small = TRUE;            /* Apex99: always */
        else if (!_stricmp(buf, "Combine")) ShTaskbar.Combine = v == TBC_NEVER ? TBC_NEVER : TBC_FULL;   /* ApexOS 2003: XP's "Group similar taskbar buttons", on or off */
        else if (!_stricmp(buf, "Pins")) SetPins(eq + 1);
        else if (!_stricmp(buf, "Location")) ShTaskbar.Top = v == 1;
        else if (!_stricmp(buf, "Clock")) ShTaskbar.Clock = v != 0;
        else if (!_stricmp(buf, "VolumeIcon")) ShTaskbar.Speaker = v != 0;
        else if (!_stricmp(buf, "ShowDesktopButton")) ShTaskbar.ShowDesktop = FALSE;      /* Apex99: none */
        else if (!_stricmp(buf, "StartMenu") && v <= SMS_CLASSIC) ShTaskbar.MenuStyle = SMS_DEFAULT;      /* Apex99: Classic, always */
        else if (!ShScreenSaverSetting(buf, eq + 1) && !ShAppearanceSetting(buf, eq + 1) && !ShStartMenuSetting(buf, eq + 1) &&
                 !ShVdSetting(buf, eq + 1) && !ShAccessSetting(buf, eq + 1))
            ShSoundSetting(buf, eq + 1);
    }
    ExFreePool(data);
    strcpy(ShSettingsStatus, mine ? "Loaded from your settings.ini" : "Loaded from C:\\ApexOS\\settings.ini");
}

NTSTATUS ShSaveSettings(VOID)
{
    HANDLE h;
    NTSTATUS st = ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL);
    if (NT_SUCCESS(st)) {
        ZwClose(h);
        static CHAR text[8192];                         /* the Start screen's tiles made 4 KB tight */
        int n = _snprintf(text, sizeof(text),
                          "; ApexOS 2003 settings (the registry arrives later)\r\n"
                          "[Personalize]\r\nTheme=%u\r\nThemeName=%s\r\nGlassIntensity=%u\r\nGlassTransparency=%u\r\n"
                          "[Desktop]\r\nIconSize=%u\r\nSortBy=%u\r\nHideIcons=%u\r\nAutoArrange=%u\r\nDesktopIcons=%u\r\n",
                          ShSettings.Theme, ShThemes[ShSettings.Theme].Name, ShSettings.Intensity,
                          ShSettings.Transparency ? 1 : 0, ShSettings.DeskIconSize, ShSettings.DeskSort,
                          ShSettings.DeskHideIcons ? 1 : 0, ShSettings.DeskAutoArrange ? 1 : 0, ShSettings.DeskIcons);
        n += _snprintf(text + n, sizeof(text) - n, "[Display]\r\n");
        if (ShSavedResW) n += _snprintf(text + n, sizeof(text) - n, "Width=%u\r\nHeight=%u\r\n", ShSavedResW, ShSavedResH);
        n += _snprintf(text + n, sizeof(text) - n, "Scale=%u\r\nColors=%u\r\nClearType=%u\r\n", ShDisplayScale, ShColorDepth, Apxw.ClearType ? 1 : 0);
        n += _snprintf(text + n, sizeof(text) - n, "Accelerate3D=%u\r\nAnimations=%u\r\nFollowWindow=%u\r\n",
                       ShAccelerate3d ? 1 : 0, ShAnimations ? 1 : 0, ShAutoResize ? 1 : 0);
        n += _snprintf(text + n, sizeof(text) - n, "ShowHidden=%u\r\nShowSuperHidden=%u\r\nFullPathTitle=%u\r\n",
                       ShShowHiddenFiles ? 1 : 0, ShShowSuperHidden ? 1 : 0, ShFullPathTitle ? 1 : 0);
        n += _snprintf(text + n, sizeof(text) - n, "KeyDelay=%u\r\nKeyRate=%u\r\nCaretBlink=%u\r\n", ShKeyRepeatDelay, ShKeyRepeatRate, ShCaretBlink);
        n += _snprintf(text + n, sizeof(text) - n, "PointerSpeed=%d\r\nPointerPrecision=%u\r\nSwapButtons=%u\r\nDoubleClickMs=%u\r\nShutdownScreen=%u\r\n"
                       "NightLight=%u\r\nFocusAssist=%u\r\nDarkApps=%u\r\nGadgets=%u\r\nGadgetPos=%d,%d,%d,%d,%d,%d,%d,%d\r\nIconSet=%u\r\n",
                       ShPointerSpeed, ShPointerPrecision ? 1 : 0, ShSwapButtons ? 1 : 0, ShDoubleClickMs, ShExitStyle,
                       ShNightLight ? 1 : 0, ShFocusAssist ? 1 : 0, ShDarkApps ? 1 : 0, ShGadgetsShown,
                       ShGadgetX[0], ShGadgetY[0], ShGadgetX[1], ShGadgetY[1], ShGadgetX[2], ShGadgetY[2], ShGadgetX[3], ShGadgetY[3], ShIconSet);
        n += _snprintf(text + n, sizeof(text) - n, "[Taskbar]\r\nAutoHide=%u\r\nSmallButtons=%u\r\nLocation=%u\r\nClock=%u\r\n"
                       "VolumeIcon=%u\r\nShowDesktopButton=%u\r\nStartMenu=%u\r\n", ShTaskbar.AutoHide, ShTaskbar.Small, ShTaskbar.Top,
                       ShTaskbar.Clock, ShTaskbar.Speaker, ShTaskbar.ShowDesktop, ShTaskbar.MenuStyle);
        if (TbPinCount >= 0) {
            CHAR pins[TB_MAX_PINS * 34];
            PinsText(pins, sizeof(pins));
            n += _snprintf(text + n, sizeof(text) - n, "Combine=%u\r\nPins=%s\r\n", ShTaskbar.Combine, pins);
        } else n += _snprintf(text + n, sizeof(text) - n, "Combine=%u\r\n", ShTaskbar.Combine);
        n += (int)ShVdWriteSettings(text + n, sizeof(text) - n);
        n += (int)ShAccessWriteSettings(text + n, sizeof(text) - n);
        n += (int)ShSoundWriteSettings(text + n, sizeof(text) - n);
        n += (int)ShScreenSaverWriteSettings(text + n, sizeof(text) - n);
        n += (int)ShAppearanceWriteSettings(text + n, sizeof(text) - n);
        n += (int)ShStartMenuWriteSettings(text + n, sizeof(text) - n);
        WCHAR path[260];
        BOOLEAN mine = UserSettingsPath(path, ARRAYSIZE(path), TRUE);
        st = IoWriteWholeFile(mine ? path : L"C:\\ApexOS\\settings.ini", text, (ULONG)n);
    }
    strcpy(ShSettingsStatus, NT_SUCCESS(st) ? (ShCurrentAccount >= 0 ? "Saved to your settings.ini" : "Saved to C:\\ApexOS\\settings.ini")
                             : KeHasBootOption("/NODISK") ? "Not saved: disk drivers are off in this boot mode"
                                                          : "Not saved: set up drive C: in Computer to keep settings");
    return st;
}

/* the names Setup asked for (C:\ApexOS\setup.ini) */
static VOID ShLoadIdentity(VOID)
{
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\setup.ini", &data, &size))) return;
    PCHAR p = data, end = p + size;
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR b[256];
        ULONG n = MIN((ULONG)(p - line), 255u);
        memcpy(b, line, n);
        b[n] = 0;
        if (n && b[n - 1] == '\r') b[n - 1] = 0;
        p++;
        PCHAR eq = strchr(b, '=');
        if (!eq) continue;
        *eq = 0;
        if (!_stricmp(b, "UserName")) strncpy(ShUserName, eq + 1, sizeof(ShUserName) - 1);
        else if (!_stricmp(b, "ComputerName") && eq[1]) strncpy(ShComputerName, eq + 1, sizeof(ShComputerName) - 1);
        else if (!_stricmp(b, "ProductKey")) ShEdition = ShCheckProductKey(eq + 1);
        else if (!_stricmp(b, "Components")) strncpy(ShComponents, eq + 1, sizeof(ShComponents) - 1);
        else if (!_stricmp(b, "FirstBoot")) ShFirstBoot = eq[1] == '1';
        else if (!_stricmp(b, "RegisteredOwner")) strncpy(ShOwnerName, eq + 1, sizeof(ShOwnerName) - 1);
        else if (!_stricmp(b, "RegisteredOrganization")) strncpy(ShOrgName, eq + 1, sizeof(ShOrgName) - 1);
        else if (!_stricmp(b, "Workgroup") && eq[1]) strncpy(ShWorkgroup, eq + 1, sizeof(ShWorkgroup) - 1);
    }
    ExFreePool(data);
}

/* ------------------------------------------------------------ theme engine */
static VOID ShComputeColors(VOID)
{
    const APX_THEME *t = &ShThemes[ShSettings.Theme];
    ULONG tint = RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
    ULONG accent = RGB(t->Accent[0], t->Accent[1], t->Accent[2]);
    ULONG bar = RGB(t->Taskbar[0], t->Taskbar[1], t->Taskbar[2]);
    if (ShAppearance.CustomColor) {                 /* Window Color: your own glass colour */
        tint = ShAppearance.Color & 0xFFFFFF;
        ShCustomPalette(tint, &accent, &bar);
    }
    ULONG i = ShSettings.Intensity;
    ULONG a = ShSettings.Transparency ? 40 + i * 13 / 10 : 235;            /* 40..170 */
    ShColors.GlassActive = (a << 24) | (tint & 0xFFFFFF);
    ShColors.GlassInactive = ((a * 3 / 4) << 24) | (ShMix(tint, RGB(200, 210, 220), 110) & 0xFFFFFF);
    ULONG ta = ShSettings.Transparency ? 110 + i * 7 / 10 : 245;
    ShColors.Taskbar = (ta << 24) | (bar & 0xFFFFFF);
    ShColors.MenuGlass = (MIN(a + 50, 245u) << 24) | (ShMix(tint, RGB(0, 0, 0), 90) & 0xFFFFFF);
    ShColors.Accent = accent;
    ShColors.SelTop = ShMix(RGB(255, 255, 255), accent, 36);
    ShColors.SelBottom = ShMix(RGB(255, 255, 255), accent, 70);
    ShColors.SelBorder = ShMix(RGB(255, 255, 255), accent, 150);
    ShColors.HotTop = ShMix(RGB(255, 255, 255), accent, 12);
    ShColors.HotBottom = ShMix(RGB(255, 255, 255), accent, 34);
    ShColors.HotBorder = ShMix(RGB(255, 255, 255), accent, 90);
    ShColors.Heading = ShMix(accent, RGB(10, 20, 40), 120);

    /* the family's own frame colours */
    ShStyle = t->Style;
    ShDark = t->Dark;
    ShLook = t->Look;
    if (ShStyle == STYLE_CLASSIC && ShLook == LOOK_Y2K) {          /* Apex99: the theme's own Classic colours */
        ShY2kTitle = RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
        ShY2kFace = RGB(t->Taskbar[0], t->Taskbar[1], t->Taskbar[2]);
        ShY2kHot = RGB(t->Accent[0], t->Accent[1], t->Accent[2]);
        ShY2kTitle2 = t->Title2[0] | t->Title2[1] | t->Title2[2] ? RGB(t->Title2[0], t->Title2[1], t->Title2[2]) : RGB(166, 202, 240);
        if (ShAppearance.SchemeCustom) {            /* Display Properties' Colors: a scheme of your own */
            ShY2kTitle = ShAppearance.SchemeTitle | 0xFF000000;
            ShY2kTitle2 = ShAppearance.SchemeTitle2 | 0xFF000000;
            ShY2kFace = ShAppearance.SchemeFace | 0xFF000000;
            ShY2kHot = ShAppearance.SchemeHot | 0xFF000000;
        }
    }
    else if (ShStyle == STYLE_LUNA) {                               /* ApexOS 2003: XP's beige dialogs and buttons, its blue selection */
        ShY2kFace = RGB(236, 233, 216);
        ShY2kHot = RGB(49, 106, 197);
        ShY2kTitle = RGB(t->Tint[0], t->Tint[1], t->Tint[2]);
        ShY2kTitle2 = ShMix(ShY2kTitle, RGB(255, 255, 255), 90);
    }
    ShCrashScreenUpdate();                         /* a stop now looks like this family's */
    ShColors.TitleText = RGB(8, 16, 28);
    ShColors.TitleTextInactive = RGB(70, 84, 100);
    switch (ShStyle) {
    case STYLE_FLUENT:
        ShColors.TitleBar = ShDark ? ShMix(RGB(32, 32, 34), tint, 18) : ShMix(RGB(243, 243, 245), tint, 22);
        ShColors.TitleBarInactive = ShDark ? RGB(40, 40, 42) : RGB(249, 249, 249);
        ShColors.TitleText = ShDark ? RGB(255, 255, 255) : RGB(16, 16, 16);
        ShColors.TitleTextInactive = ShDark ? RGB(150, 150, 150) : RGB(130, 130, 130);
        break;
    case STYLE_METRO:
        if (ShLook == LOOK_METRO10) {                    /* Windows 10: plain title bars, the colour only round the edge */
            ShColors.TitleBar = ShDark ? RGB(31, 31, 31) : RGB(255, 255, 255);
            ShColors.TitleBarInactive = ShDark ? RGB(43, 43, 43) : RGB(255, 255, 255);
            ShColors.TitleText = ShDark ? RGB(255, 255, 255) : RGB(0, 0, 0);
            ShColors.TitleTextInactive = ShDark ? RGB(130, 130, 130) : RGB(153, 153, 153);
            break;
        }
        ShColors.TitleBar = ShDark ? ShMix(RGB(43, 43, 43), tint, 120) : tint;
        ShColors.TitleBarInactive = ShDark ? RGB(60, 60, 60) : RGB(235, 235, 235);
        ShColors.TitleText = RGB(255, 255, 255);
        ShColors.TitleTextInactive = ShDark ? RGB(160, 160, 160) : RGB(110, 110, 110);
        if (!ShDark && (GetR(tint) * 30 + GetG(tint) * 59 + GetB(tint) * 11) / 100 > 160) ShColors.TitleText = RGB(20, 20, 20);
        break;
    case STYLE_LUNA: {
        ULONG lum = (GetR(tint) * 30 + GetG(tint) * 59 + GetB(tint) * 11) / 100;
        ShColors.TitleBar = ShColors.TitleBarInactive = tint;
        ShColors.TitleText = lum > 170 ? RGB(20, 20, 40) : RGB(255, 255, 255);
        ShColors.TitleTextInactive = lum > 170 ? RGB(110, 110, 130) : RGB(230, 235, 250);
        break;
    }
    case STYLE_CLASSIC:
        ShColors.TitleBar = ShLook == LOOK_Y2K ? ShY2kTitle : ShLook == LOOK_80S ? RGB(0, 0, 170) : ShLook == LOOK_MAC84 ? RGB(0, 0, 0) : ShLook == LOOK_MAC99 ? RGB(102, 102, 204) : RGB(0, 0, 128);
        ShColors.TitleBarInactive = RGB(128, 128, 128);
        ShColors.TitleText = RGB(255, 255, 255);
        ShColors.TitleTextInactive = RGB(212, 208, 200);
        break;
    default:
        ShColors.TitleBar = ShColors.TitleBarInactive = tint;
        break;
    }
    ShRefreshIcons();                              /* the theme's icons (Milestone 29) */
}

ULONG ShWallPictureTheme(ULONG Slot)
{
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) {
        if (!ShThemes[i].Wallpaper) continue;
        BOOLEAN dup = FALSE;                        /* Fluent Dark and Light share one picture */
        for (ULONG k = 0; k < i; k++) if (ShThemes[k].Wallpaper && !_wcsicmp(ShThemes[k].Wallpaper, ShThemes[i].Wallpaper)) dup = TRUE;
        if (!dup && Slot-- == 0) return i;
    }
    return 0;
}

/* a picture filling the screen, cropping what doesn't fit (the pictures are 16:9, screens often 4:3) */
PSURFACE ShLoadFillPicture(PCWSTR Path, LONG Fw, LONG Fh)
{
    PVOID data;
    ULONG size;
    PSURFACE wp = NULL;
    if (Fw <= 0 || Fh <= 0) return NULL;
    if (NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) {
        LONG sw, sh;
        if (ImgBitmapSize(data, size, &sw, &sh) && sw > 0 && sh > 0) {
            LONG tw, th;
            if ((LONGLONG)Fw * sh > (LONGLONG)Fh * sw) { tw = Fw; th = (LONG)((LONGLONG)sh * Fw / sw); }
            else { th = Fh; tw = (LONG)((LONGLONG)sw * Fh / sh); }
            PSURFACE pic = ImgDecodeBitmapScaled(data, size, MAX(tw, Fw), MAX(th, Fh));
            if (pic) {
                wp = GdiCreateSurface(Fw, Fh);
                if (wp) GdiBlit(wp, (Fw - MAX(tw, Fw)) / 2, (Fh - MAX(th, Fh)) / 2, pic);
                GdiFreeSurface(pic);
            }
        }
        if (!wp) wp = ImgDecodeBitmapScaled(data, size, Fw, Fh);
        ExFreePool(data);
    }
    return wp;
}
static PSURFACE LoadFillPicture(PCWSTR Path) { return ShLoadFillPicture(Path, W, H); }

/* ApexOS Enterprise (Milestone 38): the ApexOS logo background, whatever the theme or Desktop Background */
BOOLEAN ShWallpaperLocked(VOID) { return ShEditionHas(FEAT_LOCKED_LOOK); }

static PSURFACE ShLoadWallpaper(ULONG Index)
{
    PSURFACE wp = NULL;
    if (ShWallpaperLocked() && (wp = LoadFillPicture(L"\\SystemRoot\\WEB\\EDITION.JPG"))) return wp;
    if (!ShThemes[Index].Wallpaper) {                            /* Classic: the plain teal desktop */
        wp = GdiCreateSurface(W, H);
        if (!wp) return NULL;
        const APX_THEME *t = &ShThemes[Index];
        GdiFillRect(wp, MakeRect(0, 0, W, H), t->Background ? t->Background | 0xFF000000 : RGB(0, 128, 128));
        if (t->Look == LOOK_MAC84 || t->Look == LOOK_80S)        /* 1984's 50% grey of black and white dots; the 80s' grey dots */
            for (LONG y = 0; y < H; y++) {
                PULONG row = wp->Bits + y * wp->Stride;
                if (t->Look == LOOK_MAC84) for (LONG x = 0; x < W; x++) row[x] = ((x + y) & 1) ? 0xFFFFFFFF : 0xFF000000;
                else for (LONG x = 0; x < W; x++) row[x] = ((x + y) & 1) ? 0xFFFFFFFF : 0xFFAAAAAA;
            }
        else if (t->Look == LOOK_MAC99)                           /* 1999's violet, with a faint woven texture */
            for (LONG y = 0; y < H; y++) {
                PULONG row = wp->Bits + y * wp->Stride;
                for (LONG x = 0; x < W; x++) if (((x >> 1) + (y >> 1)) % 3 == 0) row[x] = 0xFF000000 | RGB(96, 96, 196);
            }
        return wp;
    }
    wp = LoadFillPicture(ShThemes[Index].Wallpaper);
    if (!wp && Index == 0) wp = ImgLoadBitmapScaled("\\APEX\\WEB\\AURORA.BMP", W, H);   /* boot copy */
    if (!wp) {
        const APX_THEME *t = &ShThemes[Index];
        wp = GdiCreateSurface(W, H);
        if (wp) GdiGradientRect(wp, MakeRect(0, 0, W, H), ShMix(RGB(t->Tint[0], t->Tint[1], t->Tint[2]), RGB(0, 0, 0), 100),
                                RGB(t->Accent[0], t->Accent[1], t->Accent[2]));
    }
    return wp;
}

static VOID RenderRegion(RECT r);
static VOID DrawFileDrag(PSURFACE s);
static VOID PresentRect(RECT r);

/* swap in a new wallpaper (and its blurred copy for the glass), optionally crossfading */
static BOOLEAN InstallWallpaper(PSURFACE wp, BOOLEAN Animate)
{
    if (!wp) return FALSE;
    PSURFACE blur = GdiCreateSurface(W, H);
    if (!blur) { GdiFreeSurface(wp); return FALSE; }
    GdiBoxBlur(blur, wp, 10, 3);
    PSURFACE oldWp = Apxw.Wallpaper, oldBlur = Apxw.WallBlur;
    PSURFACE before = NULL;                    /* ApexOS 2003: the new wallpaper just appears */
    UNREFERENCED_PARAMETER(Animate);
    if (before) GdiCopySurface(before, Apxw.Back, MakeRect(0, 0, W, H));
    Apxw.Wallpaper = wp;
    Apxw.WallBlur = blur;
    ShComputeColors();
    RenderRegion(MakeRect(0, 0, W, H));
    if (before) {
        PSURFACE fade = GdiCreateSurface(W, H);
        if (fade) {
            for (ULONG t = 40; t < 256; t += 40) {
                GdiCrossfade(fade, before, Apxw.Back, t);
                ApxwPresent(fade, MakeRect(0, 0, W, H));
                KeSleepMs(10);
            }
            GdiFreeSurface(fade);
        }
        GdiFreeSurface(before);
    }
    PresentRect(MakeRect(0, 0, W, H));
    ClearDirty();
    if (oldWp) GdiFreeSurface(oldWp);
    if (oldBlur) GdiFreeSurface(oldBlur);
    return TRUE;
}

/* the wallpaper as Desktop Background says, or the theme's own */
static PSURFACE CurrentWallpaper(VOID)
{
    PSURFACE wp = ShWallpaperLocked() ? NULL : ShBuildWallpaper();
    return wp ? wp : ShLoadWallpaper(ShSettings.Theme);
}

VOID ShApplyTheme(ULONG Index, BOOLEAN Animate)
{
    if (Index >= SH_THEME_COUNT) Index = 0;
    /* a theme brings its own picture and colour, like Windows */
    ShAppearance.CustomColor = FALSE;
    ShAppearance.SchemeCustom = FALSE;
    ShAppearance.StartCustom = FALSE;
    ShAppearance.WallSource = WS_THEME;
    ShSettings.Theme = Index;
    InstallWallpaper(ShLoadWallpaper(Index), Animate);
    if (Animate) ShSoundsForTheme(Index);       /* picked now (not at start): its family's sounds */
    DbgPrint("Shell: theme \"%s\"\n", ShThemes[Index].Name);
}

/* a theme with everything it carries (Theme Creator's, Milestone 25): glass, transparency, Start menu */
VOID ShApplyThemeEx(ULONG Index)
{
    if (Index >= SH_THEME_COUNT || !ShThemes[Index].Name) Index = 0;
    const APX_THEME *t = &ShThemes[Index];
    if (t->Custom) {
        ShSettings.Intensity = t->Intensity;
        ShSettings.Transparency = t->Transparency;
        ShTaskbar.MenuStyle = t->MenuStyle;
    }
    ShApplyTheme(Index, TRUE);
    ShComputeColors();
    ShApplyTaskbar();
    ShSaveSettings();
}

VOID ShApplyAppearance(BOOLEAN Background)
{
    if (Background) InstallWallpaper(CurrentWallpaper(), FALSE);
    else { ShComputeColors(); ShInvalidate(MakeRect(0, 0, W, H)); }
}

VOID ShApplyGlass(ULONG Intensity, BOOLEAN Transparency)
{
    ShSettings.Intensity = MIN(Intensity, 100u);
    ShSettings.Transparency = Transparency;
    ShComputeColors();
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* ------------------------------------------------------------ window list */
VOID ShRegisterWindow(PSHWINDOW w)
{
    if (WinCount >= MAX_WINDOWS) { KeBugCheckEx(NO_MORE_SYSTEM_PTES, 0x5348, WinCount, 0, 0); return; }   /* raise MAX_WINDOWS */
    Windows[WinCount++] = w;
    if (ZCount < MAX_WINDOWS) {
        for (int i = ZCount; i > 0; i--) ZOrder[i] = ZOrder[i - 1];   /* new windows start at the bottom */
        ZOrder[0] = w;
        ZCount++;
    }
    if (!w->MinW) w->MinW = 320;
    if (!w->MinH) w->MinH = 200;
}

/* ------------------------------------------------------------ taskbar geometry (Taskbar Properties) */
SH_TASKBAR_SETTINGS ShTaskbar = { FALSE, TRUE, FALSE, TRUE, TRUE, FALSE, 0, TBC_FULL };   /* ApexOS 2003: small, grouped when the taskbar fills up (XP's) */
static LONG TbShown = 40;                   /* pixels of the taskbar on screen (auto-hide slides it) */
static ULONGLONG TbLeaveTick;

static LONG TbH(VOID) { return ShTaskbar.Small ? 30 : TASKBAR_H; }
static LONG TbY(VOID) { return ShTaskbar.Top ? TbShown - TbH() : H - TbShown; }

RECT ShWorkArea(VOID)
{
    if (ShSetupMode) return MakeRect(0, 0, W, H);
    LONG top = APXW_MAG_DOCKED ? APXW_MAG_H : 0;           /* Apex99: the docked Magnifier's half */
    if (ShTaskbar.AutoHide) return MakeRect(0, top, W, H - top);
    return ShTaskbar.Top ? MakeRect(0, MAX(top, TbH()), W, H - MAX(top, TbH())) : MakeRect(0, top, W, H - TbH() - top);
}

/* Windows 7-style window animations (below) */
enum { ANIM_OPEN = 1, ANIM_CLOSE, ANIM_MIN, ANIM_RESTORE };
static BOOLEAN AnimCapture(PSHWINDOW w);
static VOID AnimStart(PSHWINDOW w, int Kind);
static PSHWINDOW AnimHide;                   /* the window the animation draws instead */
BOOLEAN ShAnimations = FALSE;                /* Apex99: never (Windows 2000 just showed them) */
BOOLEAN ShShowHiddenFiles, ShShowSuperHidden, ShFullPathTitle;   /* Apex99: Folder Options (explorer.c) */
BOOLEAN ShAccelerate3d;                      /* the desktop on the host's GPU (experimental) */
LONG ShPointerSpeed = 10;                     /* Mouse settings: 1-20 */
BOOLEAN ShPointerPrecision = TRUE, ShSwapButtons;
ULONG ShDoubleClickMs = 500;
BOOLEAN ShAutoResize = TRUE;                 /* follow the VirtualBox window's size */

static BOOLEAN IsVisible(PSHWINDOW w)
{
    if (!w->Open || w->Minimized) return FALSE;
    return !w->Owner || IsVisible(w->Owner);         /* a dialog hides with its minimized owner */
}

static BOOLEAN HasTaskButton(PSHWINDOW w) { return w->Open && !w->Dialog; }

/* the dialog that currently blocks a window, following chains (a message box over a file dialog) */
static PSHWINDOW BlockingDialog(PSHWINDOW w)
{
    PSHWINDOW d = NULL;
    while (w && w->ModalChild && w->ModalChild->Open) { d = w->ModalChild; w = d; }
    return d;
}

PSHWINDOW ShFloatingWindow;          /* the On-Screen Keyboard (Milestone 37): always on top, never takes the keyboard */
static PSHWINDOW TopWindow(VOID)
{
    for (int i = ZCount - 1; i >= 0; i--) if (IsVisible(ZOrder[i]) && ZOrder[i] != ShFloatingWindow) return ZOrder[i];
    return NULL;
}

BOOLEAN ShIsActive(PSHWINDOW w) { return TopWindow() == w; }
PSHWINDOW ShTopWindow(VOID) { return DesktopFocused ? NULL : TopWindow(); }

/* a key press as if typed into that window (clipboard history's Ctrl+V) */
VOID ShSendKey(PSHWINDOW w, USHORT Code, BOOLEAN E0, CHAR Ch, BOOLEAN Shift, BOOLEAN Ctrl, BOOLEAN Alt)
{
    if (!w || !w->Key) return;
    KEY_EVENT ev = { Code, E0, Ch, Shift, Ctrl, Alt };
    w->Key(w, &ev);
}

/* the programs that are open (Task Manager's Applications tab) */
int ShOpenWindows(PSHWINDOW *Out, int Max)
{
    int n = 0;
    for (int i = 0; i < WinCount && n < Max; i++) if (HasTaskButton(Windows[i])) Out[n++] = Windows[i];
    return n;
}

static VOID ToggleMenu(BOOLEAN Open);
static RECT MenuRect(VOID);
/* a program was started (its count for the Start menu went up): saved a moment later, not while it
   opens - writing settings.ini on the spot made every program and menu wait for the disk */
static ULONGLONG SettingsDueAt;
VOID ShProgramsChanged(VOID) { if (!SettingsDueAt) SettingsDueAt = KeQueryTickCount() + 3000; }
static VOID FlushSettings(VOID) { if (SettingsDueAt) { SettingsDueAt = 0; ShSaveSettings(); } }

VOID ShCloseStartMenu(VOID) { ToggleMenu(FALSE); }
VOID ShInvalidateStartMenu(VOID) { if (MenuOpen) ShInvalidate(InflateRectR(MenuRect(), 12)); }
BOOLEAN ShAccountsAvailable(VOID) { return ShAccountCount > 0 && ShCurrentAccount >= 0; }
VOID ShPictureClicked(VOID)
{
    if (ShAccountsAvailable()) { UserAccountsOpen(ShCurrentAccount); return; }
    WCHAR p[260];
    if (ShGetUserFolder(NULL, p, ARRAYSIZE(p), TRUE)) ExplorerOpenFolder(p);
}

/* ------------------------------------------------------------ layout */
static RECT TaskbarRect(VOID) { return MakeRect(0, TbY(), W, TbH()); }
static int TaskButtonCount(VOID);
static RECT OrbRect(VOID)
{
    LONG sw = StyStartWidth(TbH());
    if (StyCentered()) {                        /* Fluent: the start button leads a centred row of icons */
        LONG n = TaskButtonCount();
        LONG total = sw + n * 44;
        return MakeRect(W / 2 - total / 2, TbY(), sw, TbH());
    }
    if (StyOrbOverhangs()) {                    /* centred on the thin bar, standing out over its inner edge */
        LONG cy = ShTaskbar.Top ? TbY() + TbH() / 2 + 2 : TbY() + TbH() / 2 - 2;
        return MakeRect(4, cy - sw / 2, sw, sw);
    }
    return MakeRect(ShStyle == STYLE_LUNA || ShStyle == STYLE_CLASSIC ? 0 : 4, TbY(), sw, TbH());
}
static RECT ShowDeskRect(VOID) { return MakeRect(W - (ShTaskbar.ShowDesktop ? 14 : 0), TbY(), ShTaskbar.ShowDesktop ? 14 : 0, TbH()); }
static RECT ClockRect(VOID);
VOID InvalidateTaskbarClock(VOID) { ShInvalidate(ClockRect()); }

static RECT ClockRect(VOID)
{
    LONG right = ShowDeskRect().left - (ShTaskbar.ShowDesktop ? 4 : 8);
    LONG w = ShTaskbar.Clock ? (ShTaskbar.Small ? 70 : 88) : 0;
    return MakeRect(right - w, TbY(), w, TbH());
}
static RECT MenuRect(VOID)
{
    if (SmScreen()) return MakeRect(0, 0, W, H);   /* Windows 8's Start screen: all of it, over the taskbar */
    LONG mw = SmWidth(), mh = SmHeight();
    LONG x = StyMenuCentered() ? W / 2 - mw / 2 : 0;
    LONG gap = StyMenuCentered() ? 10 : 0;
    return ShTaskbar.Top ? MakeRect(x, TbY() + TbH() + gap, mw, mh) : MakeRect(x, TbY() - mh - gap, mw, mh);
}
static RECT SpeakerRect(VOID)
{
    RECT ck = ClockRect();
    if (!ShTaskbar.Speaker) return MakeRect(ck.left, TbY(), 0, 0);
    return MakeRect(ck.left - 30, TbY() + (TbH() - 28) / 2, 28, 28);
}
/* the network in the notification area: shown when there's an adapter */
static NET_CONFIG NetState;
static ULONG NetStateGen = (ULONG)-1;
static VOID UpdateNetState(VOID)
{
    if (NetStateGen == NetGeneration && NetState.Present) return;
    NetStateGen = NetGeneration;
    NetQueryConfig(&NetState);
}
/* the battery (Milestone 35), left of the speaker */
static RECT BatTrayRect(VOID)
{
    RECT sp = SpeakerRect();
    LONG right = ShTaskbar.Speaker ? sp.left : sp.left + 2;
    if (!PwTrayVisible() || !(ShTaskbar.Speaker || ShTaskbar.Clock) || ShSetupMode) return MakeRect(right, TbY(), 0, 0);
    return MakeRect(right - 30, TbY() + (TbH() - 28) / 2, 28, 28);
}
static RECT NetTrayRect(VOID)
{
    RECT bt = BatTrayRect();
    LONG right = bt.right > bt.left ? bt.left : bt.right;
    if (!(NetState.Present || NfTrayVisible()) || !(ShTaskbar.Speaker || ShTaskbar.Clock)) return MakeRect(right, TbY(), 0, 0);
    return MakeRect(right - 30, TbY() + (TbH() - 28) / 2, 28, 28);
}
static BOOLEAN NetFlyOpen, BatFlyOpen;
static RECT NetFlyRect(VOID) { return NfRect(NetTrayRect(), ShTaskbar.Top, W, ShTaskbar.Top ? TbY() + TbH() : TbY()); }
static RECT BatFlyRect(VOID) { return PwFlyRect(BatTrayRect(), ShTaskbar.Top, W, ShTaskbar.Top ? TbY() + TbH() : TbY()); }
static VOID InvalidateNetFly(VOID) { ShInvalidate(InflateRectR(NetFlyRect(), 10)); }
static VOID ToggleNetFly(BOOLEAN Open)
{
    if (NetFlyOpen == Open) return;
    InvalidateNetFly();
    NetFlyOpen = Open;
    if (Open) NfOpened();
    InvalidateNetFly();
    ShInvalidate(NetTrayRect());
}
static VOID ToggleBatFly(BOOLEAN Open)
{
    if (BatFlyOpen == Open) return;
    ShInvalidate(InflateRectR(BatFlyRect(), 10));
    BatFlyOpen = Open;
    ShInvalidate(InflateRectR(BatFlyRect(), 10));
}
VOID ShShowNetworkChooser(VOID) { ToggleNetFly(TRUE); }
/* Windows programs' notification icons, left of the network */
int W32TrayCount(VOID);
VOID W32TrayDraw(PSURFACE s, int n, RECT r);
VOID W32TrayMouse(int n, UINT Msg);
/* the notification-area icons of Windows programs: 64-bit ones', then (x86-64) 32-bit ones' (WoW64) */
#ifdef __x86_64__
int WowTrayCount(VOID);
VOID WowTrayDraw(PSURFACE s, int n, RECT r);
VOID WowTrayMouse(int n, UINT Msg);
#else
static int WowTrayCount(VOID) { return 0; }
static VOID WowTrayDraw(PSURFACE s, int n, RECT r) { UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(r); }
static VOID WowTrayMouse(int n, UINT Msg) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(Msg); }
#endif
static int AppTrayCount(VOID) { return W32TrayCount() + WowTrayCount(); }
static VOID AppTrayDraw(PSURFACE s, int n, RECT r) { int k = W32TrayCount(); if (n < k) W32TrayDraw(s, n, r); else WowTrayDraw(s, n - k, r); }
static VOID AppTrayMouse(int n, UINT Msg) { int k = W32TrayCount(); if (n < k) W32TrayMouse(n, Msg); else WowTrayMouse(n - k, Msg); }
static RECT AppTrayRect(int i)
{
    RECT nt = NetTrayRect();
    LONG right = nt.right > nt.left ? nt.left : nt.left - 2;
    if (!(ShTaskbar.Speaker || ShTaskbar.Clock)) return MakeRect(right, TbY(), 0, 0);
    return MakeRect(right - 26 * (i + 1), TbY() + (TbH() - 28) / 2, 26, 28);
}
static LONG TrayLeft(VOID)
{
    int n = AppTrayCount();
    return n ? AppTrayRect(n - 1).left : NetTrayRect().left;
}

/* balloon notifications (Shell_NotifyIcon's NIF_INFO) above the notification area */
static struct { BOOLEAN Open; CHAR Title[64]; CHAR Text[256]; ULONGLONG Until; CHAR Action[64]; } Balloon;   /* Action: run when clicked (ApexOS 2003) */
static RECT BalloonRect(VOID)
{
    RECT tb = TaskbarRect();
    LONG w = 300, h = 86;
    LONG x = W - w - 12;
    return ShTaskbar.Top ? MakeRect(x, tb.bottom + 8, w, h) : MakeRect(x, tb.top - h - 8, w, h);
}
VOID ShNotify(PCSTR Title, PCSTR Text) { ShNotifyAction(Title, Text, NULL); }
VOID ShNotifyAction(PCSTR Title, PCSTR Text, PCSTR Action)
{
    strncpy(Balloon.Action, Action ? Action : "", sizeof(Balloon.Action) - 1);
    Balloon.Action[sizeof(Balloon.Action) - 1] = 0;
    ShAcAddNote(Title, Text);                    /* kept for the notification panel (Milestone 27) */
    if (ShFocusAssist) return;                   /* Focus: collected quietly */
    if (Balloon.Open) ShInvalidate(InflateRectR(BalloonRect(), 8));
    strncpy(Balloon.Title, Title ? Title : "", sizeof(Balloon.Title) - 1);
    strncpy(Balloon.Text, Text ? Text : "", sizeof(Balloon.Text) - 1);
    Balloon.Open = TRUE;
    Balloon.Until = KeQueryTickCount() + 8000;
    ShSpeakf("Notification: %s. %s", Balloon.Title, Balloon.Text);
    ShInvalidate(InflateRectR(BalloonRect(), 8));
    ShPlaySound(SND_NOTIFY);
}
static VOID CloseBalloon(VOID)
{
    if (!Balloon.Open) return;
    Balloon.Open = FALSE;
    ShInvalidate(InflateRectR(BalloonRect(), 8));
}
static VOID DrawBalloon(PSURFACE s)
{
    if (!Balloon.Open) return;
    RECT r = BalloonRect();
    StyDrawPopup(s, r);
    PAPXFONT b = Apxw.FontUiBold ? Apxw.FontUiBold : Apxw.FontUi;
    FontDrawFit(s, b, r.left + 14, r.top + 24, Balloon.Title, StyPopupText(FALSE, FALSE), r.right - r.left - 40);
    FontDraw(s, Apxw.FontUi, r.right - 22, r.top + 22, "x", StyPopupText(FALSE, FALSE));
    /* the text, wrapped by words over three lines */
    PCSTR p = Balloon.Text;
    LONG y = r.top + 46, maxw = r.right - r.left - 28;
    for (int line = 0; line < 3 && *p; line++, y += 18) {
        ULONG n = 0, fit = 0;
        while (p[n]) {
            ULONG k = n;
            while (p[k] && p[k] != ' ' && p[k] != '\n') k++;
            if (FontMeasureN(Apxw.FontUi, p, k) > maxw && fit) break;
            fit = k;
            n = k;
            if (p[n] == '\n') break;
            if (p[n]) n++;
        }
        if (!fit) fit = n;
        FontDrawN(s, Apxw.FontUi, r.left + 14, y, p, fit, StyPopupText(FALSE, FALSE));
        p += fit;
        while (*p == ' ' || *p == '\n') p++;
    }
}

static RECT VolRect(VOID)
{
    RECT sp = SpeakerRect();
    return ShTaskbar.Top ? MakeRect(sp.left - 26, TbY() + TbH() + 6, 80, 226) : MakeRect(sp.left - 26, TbY() - 232, 80, 226);
}
static RECT VolTrackRect(VOID) { RECT v = VolRect(); return (RECT){ v.left + 37, v.top + 44, v.left + 43, v.bottom - 62 }; }
static RECT VolMuteRect(VOID) { RECT v = VolRect(); return MakeRect(v.left + 24, v.bottom - 46, 32, 32); }

/* desktop icons: each in a cell of a grid. They stay where they're put (DesktopLayout.ini in
   the profile remembers it); "Auto arrange" lines them up column by column instead. */
static const struct { LONG Icon, CellW, CellH; } DeskSizes[3] = { { 32, 76, 70 }, { 48, 84, 86 }, { 64, 100, 104 } };
static int DeskIconCount(VOID) { return ShSettings.DeskHideIcons ? 0 : DeskCount; }
static LONG DeskPitchX(VOID) { return DeskSizes[ShSettings.DeskIconSize].CellW + 6; }
static LONG DeskPitchY(VOID) { return DeskSizes[ShSettings.DeskIconSize].CellH + 6; }
static LONG DeskRows(VOID) { RECT wa = ShWorkArea(); return MAX(1, (wa.bottom - wa.top - 10) / DeskPitchY()); }
static LONG DeskCols(VOID) { return MAX(1, (W - 16) / DeskPitchX()); }
static RECT DeskCellRect(LONG Col, LONG Row)
{
    RECT wa = ShWorkArea();
    return MakeRect(8 + Col * DeskPitchX(), wa.top + 8 + Row * DeskPitchY(), DeskSizes[ShSettings.DeskIconSize].CellW, DeskSizes[ShSettings.DeskIconSize].CellH);
}
static RECT DeskIconRect(int i) { return DeskCellRect(Desk[i].Col, Desk[i].Row); }
static VOID DeskCellAt(LONG x, LONG y, PLONG Col, PLONG Row)
{
    RECT wa = ShWorkArea();
    *Col = CLAMP((x - 8) / DeskPitchX(), 0, DeskCols() - 1);
    *Row = CLAMP((y - wa.top - 8) / DeskPitchY(), 0, DeskRows() - 1);
}
static RECT CloseRect(PSHWINDOW w) { return StyCaptionRect(w, 2); }
static RECT MaxRect(PSHWINDOW w) { return StyCaptionRect(w, 1); }
static RECT MinRect(PSHWINDOW w) { return StyCaptionRect(w, 0); }
static RECT WinBounds(PSHWINDOW w) { RECT r = w->Rect; r.left -= 22; r.top -= 18; r.right += 22; r.bottom += 28; return r; }   /* with the shadow */

static PSHWINDOW FullWin;                    /* a window showing full screen (a slide show) */
static BOOLEAN BackStale;                     /* a full-screen game drew straight to the screen (Flush) */

RECT ShClientRect(PSHWINDOW w)
{
    if (w && w == FullWin) return (RECT){ 0, 0, W, H };
    if (w->Frameless) return w->Rect;
    return (RECT){ w->Rect.left + FRAME, w->Rect.top + TITLE_H, w->Rect.right - FRAME, w->Rect.bottom - FRAME };
}

/* ------------------------------------------------------------ taskbar items (Milestone 25) */
static const PCSTR TbDefaultPins[] = { NULL };     /* a fresh install: nothing beside the Start button (an upgrade keeps its Pins=) */

/* "Pins=" in settings.ini: the programs' .exe names, | between them */
static VOID SetPins(PCSTR List)
{
    TbPinCount = 0;
    while (List && *List && TbPinCount < TB_MAX_PINS) {
        PCSTR e = strchr(List, '|');
        ULONG n = e ? (ULONG)(e - List) : (ULONG)strlen(List);
        if (n && n < sizeof(TbPins[0])) {
            memcpy(TbPins[TbPinCount], List, n);
            TbPins[TbPinCount][n] = 0;
            if (!_stricmp(TbPins[TbPinCount], "explorer.exe")) strcpy(TbPins[TbPinCount], "fileexplorer.exe");   /* the old default */
            TbPinCount++;
        }
        List = e ? e + 1 : NULL;
    }
}

static VOID PinsText(PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    Out[0] = 0;
    for (int i = 0; i < TbPinCount; i++) n += (ULONG)_snprintf(Out + n, Size - n, "%s%s", i ? "|" : "", TbPins[i]);
}

static VOID EnsurePins(VOID)
{
    if (TbPinCount >= 0) return;
    TbPinCount = 0;
    for (ULONG i = 0; i < ARRAYSIZE(TbDefaultPins); i++)
        if (TbDefaultPins[i] && ShFindProgram(TbDefaultPins[i])) strcpy(TbPins[TbPinCount++], TbDefaultPins[i]);
}

BOOLEAN ShIsPinnedToTaskbar(PCSTR Command)
{
    EnsurePins();
    const SH_PROGRAM *p = ShFindProgram(Command);
    for (int i = 0; i < TbPinCount; i++)
        if (!_stricmp(TbPins[i], Command) || (p && ShFindProgram(TbPins[i]) == p)) return TRUE;
    return FALSE;
}

VOID ShPinToTaskbar(PCSTR Command, BOOLEAN Pin)
{
    EnsurePins();
    const SH_PROGRAM *p = ShFindProgram(Command);
    if (!p) return;
    if (Pin) {
        if (ShIsPinnedToTaskbar(Command) || TbPinCount >= TB_MAX_PINS) return;
        strncpy(TbPins[TbPinCount], p->Exe, sizeof(TbPins[0]) - 1);
        TbPins[TbPinCount++][sizeof(TbPins[0]) - 1] = 0;
    } else {
        for (int i = 0; i < TbPinCount; i++)
            if (ShFindProgram(TbPins[i]) == p) {
                memmove(TbPins[i], TbPins[i + 1], (TbPinCount - i - 1) * sizeof(TbPins[0]));
                TbPinCount--;
                break;
            }
    }
    ShSaveSettings();
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* the built-in program a window belongs to: the first in the list that opens it (so every
   Explorer window is File Explorer's) */
static const SH_PROGRAM *ProgramOf(PSHWINDOW w)
{
    for (ULONG i = 0; i < ShProgramCount; i++) if (ShPrograms[i].Window == w) return &ShPrograms[i];
    return NULL;
}

static BOOLEAN SameProgram(const TB_ITEM *t, PSHWINDOW w, const SH_PROGRAM *p)
{
    if (p) return t->Prog == p;
    return !t->Prog && t->N && t->Win[0]->Icon == w->Icon && w->Icon;     /* an .EXE's windows share its icon */
}

static int BuildItems(BOOLEAN Combine)
{
    EnsurePins();
    TbItemCount = 0;
    if (!ShSetupMode)
        for (int i = 0; i < TbPinCount && TbItemCount < TB_MAX_ITEMS; i++) {
            const SH_PROGRAM *p = ShFindProgram(TbPins[i]);
            if (!p) continue;
            TB_ITEM *t = &TbItems[TbItemCount++];
            memset(t, 0, sizeof(*t));
            t->Prog = p;
            t->Icon = p->Icon ? *p->Icon : NULL;
            t->Pinned = TRUE;
        }
    for (int i = 0; i < WinCount; i++) {
        PSHWINDOW w = Windows[i];
        if (!HasTaskButton(w) || !ShOnCurrentDesk(w)) continue;
        const SH_PROGRAM *p = ProgramOf(w);
        TB_ITEM *t = NULL;
        for (int k = 0; k < TbItemCount && !t; k++)
            if (SameProgram(&TbItems[k], w, p) && (Combine || TbItems[k].N == 0) && TbItems[k].N < TB_MAX_WINS) t = &TbItems[k];
        if (!t) {
            if (TbItemCount >= TB_MAX_ITEMS) continue;
            t = &TbItems[TbItemCount++];
            memset(t, 0, sizeof(*t));
            t->Prog = p;
            t->Icon = w->Icon;
        }
        if (!t->Icon) t->Icon = w->Icon;
        t->Win[t->N++] = w;
    }
    return TbItemCount;
}

static LONG IconItemW(VOID) { return ShTaskbar.Small && ShStyle != STYLE_FLUENT ? 34 : 44; }

/* the width of a labelled button; pinned programs that aren't running stay icon-sized, as in Windows 7 */
static LONG ItemW(VOID)
{
    if (!TbLabels) return IconItemW();
    LONG x0 = OrbRect().right + (ShStyle == STYLE_CLASSIC || StyOrbOverhangs() ? 4 : 8), avail = TrayLeft() - x0 - 8;
    int labelled = 0;
    for (int i = 0; i < TbItemCount; i++) if (TbItems[i].N) labelled++; else avail -= IconItemW() + 4;
    return MAX(IconItemW(), MIN(176, labelled ? avail / labelled - 4 : 176));
}

static VOID LayoutItems(VOID)
{
    /* "Combine when taskbar is full": labelled buttons while they fit at 120 px or more */
    UCHAR mode = ShTaskbar.Combine == TBC_NEVER ? TBC_NEVER : TBC_FULL;     /* ApexOS 2003: XP's grouping, when it's on */
    LONG orbRight = OrbRect().right;
    TbLabels = mode != TBC_ALWAYS;
    BuildItems(mode != TBC_NEVER);
    if (mode == TBC_FULL) {
        BuildItems(FALSE);
        LONG avail = TrayLeft() - orbRight - 16;
        int labelled = 0;
        for (int i = 0; i < TbItemCount; i++) if (TbItems[i].N) labelled++; else avail -= IconItemW() + 4;
        if (labelled && avail / labelled < 120) BuildItems(TRUE);
    }
    LONG x = orbRight + (ShStyle == STYLE_CLASSIC || StyOrbOverhangs() ? 4 : TbLabels ? 8 : 0), bw = ItemW();
    for (int i = 0; i < TbItemCount; i++) {
        LONG iw = TbLabels && TbItems[i].N ? bw : IconItemW();
        TbItems[i].Rect = TbLabels ? MakeRect(x, TbY() + 3, iw, TbH() - 6) : MakeRect(x, TbY() + 2, iw, TbH() - 4);
        x += iw + (TbLabels ? 4 : 0);
    }
}

static RECT ItemRect(int i)
{
    if (i < 0 || i >= TbItemCount) return MakeRect(0, 0, 0, 0);
    return TbItems[i].Rect;
}

static int ItemOfWindow(PSHWINDOW w)
{
    for (int i = 0; i < TbItemCount; i++)
        for (int k = 0; k < TbItems[i].N; k++) if (TbItems[i].Win[k] == w) return i;
    return -1;
}

static int TaskButtonCount(VOID) { return BuildItems(TRUE); }     /* for the centred Fluent row (always combined) */

static RECT TaskButtonRect(PSHWINDOW w)
{
    LayoutItems();
    return ItemRect(ItemOfWindow(w));
}

static LONGLONG RectArea(RECT r) { return RectEmpty(&r) ? 0 : (LONGLONG)(r.right - r.left) * (r.bottom - r.top); }

VOID ShInvalidate(RECT r)
{
    RECT full = { 0, 0, W, H };
    if (W && H && !IntersectRect(&r, &r, &full)) return;
    if (RectEmpty(&r)) return;
    UnionRect(&Dirty, &r);
    /* into the list: merged with a rectangle it touches (or nearly), else one of its own */
    RECT near = InflateRectR(r, 16), x;
    for (int i = 0; i < DirtyN; i++)
        if (IntersectRect(&x, &near, &DirtyList[i])) {
            UnionRect(&r, &DirtyList[i]);
            DirtyList[i] = DirtyList[--DirtyN];
            near = InflateRectR(r, 16);
            i = -1;                                 /* what it grew into may touch others now */
        }
    if (DirtyN == DIRTY_MAX) {                      /* full: into the one it grows least */
        int best = 0;
        LONGLONG grow = -1;
        for (int i = 0; i < DirtyN; i++) {
            RECT u = DirtyList[i];
            UnionRect(&u, &r);
            LONGLONG g = RectArea(u) - RectArea(DirtyList[i]);
            if (grow < 0 || g < grow) { grow = g; best = i; }
        }
        UnionRect(&DirtyList[best], &r);
        return;
    }
    DirtyList[DirtyN++] = r;
}

static VOID BringToFront(PSHWINDOW w);
VOID ShSetFullScreen(PSHWINDOW w, BOOLEAN On)
{
    if (On) { FullWin = w; BringToFront(w); }
    else if (FullWin == w) FullWin = NULL;
    ShInvalidate(MakeRect(0, 0, W, H));
}
VOID ShInvalidateWindow(PSHWINDOW w) { ShInvalidate(WinBounds(w)); }

static VOID InvalidateTaskbar(VOID) { ShInvalidate(TaskbarRect()); if (StyOrbOverhangs()) ShInvalidate(OrbRect()); }
VOID ShInvalidateTaskbar(VOID) { InvalidateTaskbar(); }

static VOID BringToFront(PSHWINDOW w);
static VOID RaiseOne(PSHWINDOW w)
{
    int pos = -1;
    for (int i = 0; i < ZCount; i++) if (ZOrder[i] == w) pos = i;
    if (pos < 0 || pos == ZCount - 1) return;
    PSHWINDOW oldTop = TopWindow();
    for (int i = pos; i < ZCount - 1; i++) ZOrder[i] = ZOrder[i + 1];
    ZOrder[ZCount - 1] = w;
    if (ShFloatingWindow && w != ShFloatingWindow && ShFloatingWindow->Open)    /* it stays above */
        for (int i = 0; i < ZCount - 1; i++)
            if (ZOrder[i] == ShFloatingWindow) { memmove(&ZOrder[i], &ZOrder[i + 1], (ZCount - 1 - i) * sizeof(ZOrder[0])); ZOrder[ZCount - 1] = ShFloatingWindow; break; }
    ShInvalidateWindow(w);
    if (oldTop) ShInvalidateWindow(oldTop);
    InvalidateTaskbar();
}

static VOID BringToFront(PSHWINDOW w)
{
    RaiseOne(w);
    for (PSHWINDOW d = w->ModalChild; d && d->Open; d = d->ModalChild) RaiseOne(d);   /* dialogs stay on top */
}

VOID ShBringToFront(PSHWINDOW w) { BringToFront(w); }

VOID ShOpenWindow(PSHWINDOW w)
{
    BOOLEAN wasClosed = !w->Open, wasMin = w->Open && w->Minimized;
    if (wasClosed) DbgPrint("Shell: open \"%s\"\n", w->Title);
    if (wasClosed && !w->Dialog && !w->Quiet) ShPlaySound(SND_OPEN);
    else if (wasMin && !w->Quiet) ShPlaySound(SND_RESTORE);
    DesktopFocused = FALSE;
    w->Open = TRUE;
    w->Minimized = FALSE;
    PeekCount = 0;
    if (wasClosed && w->Opened) w->Opened(w);
    BringToFront(w);
    ShInvalidateWindow(w);
    InvalidateTaskbar();
    if ((wasClosed || wasMin) && IsVisible(w) && !w->Quiet) AnimStart(w, wasMin ? ANIM_RESTORE : ANIM_OPEN);
}

VOID ShCloseWindow(PSHWINDOW w)
{
    BOOLEAN anim = !w->Quiet && IsVisible(w) && AnimCapture(w);
    if (w->Open && !w->Dialog && !w->Quiet) ShPlaySound(SND_CLOSE);
    w->Open = FALSE;
    w->Minimized = FALSE;
    w->Elevated = FALSE;
    if (w->Owner && w->Owner->ModalChild == w) w->Owner->ModalChild = NULL;
    ShInvalidateWindow(w);
    InvalidateTaskbar();
    if (w->Owner && IsVisible(w->Owner)) BringToFront(w->Owner);
    if (anim) AnimStart(w, ANIM_CLOSE);
}

BOOLEAN ShRequestClose(PSHWINDOW w)
{
    if (BlockingDialog(w)) { BringToFront(w); ShDing(); return FALSE; }
    if (w->QueryClose && !w->QueryClose(w)) return FALSE;
    ShCloseWindow(w);
    return TRUE;
}

static VOID MinimizeWindow(PSHWINDOW w)
{
    if (ShSetupMode) return;                     /* no taskbar to bring it back from */
    BOOLEAN anim = !w->Minimized && IsVisible(w) && AnimCapture(w);
    if (!w->Minimized) ShPlaySound(SND_MINIMIZE);
    w->Minimized = TRUE;
    ShInvalidateWindow(w);
    InvalidateTaskbar();
    if (anim) AnimStart(w, ANIM_MIN);
}

static VOID SetWindowRect(PSHWINDOW w, RECT r)
{
    ShInvalidateWindow(w);
    w->Rect = r;
    ShInvalidateWindow(w);
}

static VOID ToggleMaximize(PSHWINDOW w)
{
    if (w->FixedSize) return;
    if (w->Maximized || w->Snapped) {
        w->Maximized = w->Snapped = FALSE;
        ShPlaySound(SND_RESTORE);
        SetWindowRect(w, w->Restore);
    } else {
        w->Restore = w->Rect;
        w->Maximized = TRUE;
        ShPlaySound(SND_MAXIMIZE);
        SetWindowRect(w, ShWorkArea());
    }
}
VOID ShToggleMaximize(PSHWINDOW w) { ToggleMaximize(w); }

/* ------------------------------------------------------------ hit testing */
static int EdgesAt(PSHWINDOW w, LONG x, LONG y)
{
    if (w->FixedSize || w->Maximized) return 0;
    RECT r = w->Rect;
    int e = 0;
    if (x < r.left + EDGE) e |= EDGE_L;
    if (x >= r.right - EDGE) e |= EDGE_R;
    if (y < r.top + 4) e |= EDGE_T;
    if (y >= r.bottom - EDGE) e |= EDGE_B;
    /* generous corners */
    if (e & (EDGE_L | EDGE_R)) { if (y < r.top + CORNER) e |= EDGE_T; if (y >= r.bottom - CORNER) e |= EDGE_B; }
    if (e & (EDGE_T | EDGE_B)) { if (x < r.left + CORNER) e |= EDGE_L; if (x >= r.right - CORNER) e |= EDGE_R; }
    return e;
}

static int MenuItemAt(const SH_MENU_ITEM *Items, ULONG Count, RECT R, LONG x, LONG y)
{
    if (!PtInRect(&R, x, y)) return -1;
    LONG cy = R.top + 3;
    for (ULONG i = 0; i < Count; i++) {
        LONG h = Items[i].Text ? POPUP_ROW : POPUP_SEP;
        if (y >= cy && y < cy + h) return Items[i].Text && !Items[i].Disabled ? (int)i : -1;
        cy += h;
    }
    return -1;
}
static int PopupItemAt(LONG x, LONG y) { return MenuItemAt(PopupItems, PopupCount, PopupRect, x, y); }
static int SubItemAt(LONG x, LONG y) { return SubOpen ? MenuItemAt(SubItems, SubCount, SubRect, x, y) : -1; }

static HIT HitTest(LONG x, LONG y)
{
    HIT h = { HP_NONE, NULL, 0 };
    if (PopupOpen && SubOpen && PtInRect(&SubRect, x, y)) { h.Part = HP_SUBPOPUP; h.Element = SubItemAt(x, y); return h; }
    if (PopupOpen && PtInRect(&PopupRect, x, y)) { h.Part = HP_POPUP; h.Element = PopupItemAt(x, y); return h; }
    if (PvItem >= 0 && PtInRect(&PvRect, x, y)) { h.Part = HP_PREVIEW; h.Element = PvHitTest(x, y); return h; }
    if (SlWin && PtInRect(&SlRect, x, y)) { h.Part = HP_SNAPLAYOUT; h.Element = SlHitTest(x, y); return h; }
    if (ShAcOpen()) { int e = ShAcHitTest(x, y); if (e >= 0) { h.Part = HP_ACTION; h.Element = e; return h; } }
    if (FullWin && IsVisible(FullWin)) {
        h.Win = FullWin;
        h.Part = HP_WIN_CLIENT;
        h.Element = FullWin->HitTest ? FullWin->HitTest(FullWin, x, y, (RECT){ 0, 0, W, H }) : 0;
        return h;
    }
    if (NetFlyOpen) { RECT f = NetFlyRect(); if (PtInRect(&f, x, y)) { h.Part = HP_NETFLY; h.Element = NfHit(f, x, y); return h; } }
    if (BatFlyOpen) { RECT f = BatFlyRect(); if (PtInRect(&f, x, y)) { h.Part = HP_BATFLY; h.Element = PwFlyHit(f, x, y); return h; } }
    if (VolOpen) {
        RECT v = VolRect();
        if (PtInRect(&v, x, y)) {
            RECT t = VolTrackRect(), m = VolMuteRect();
            t.left -= 14; t.right += 14; t.top -= 10; t.bottom += 10;
            h.Part = HP_VOLUME;
            h.Element = PtInRect(&t, x, y) ? 1 : PtInRect(&m, x, y) ? 2 : 0;
            return h;
        }
    }
    if (MenuOpen) {
        RECT m = MenuRect();
        if (PtInRect(&m, x, y)) {
            h.Part = HP_MENU;
            h.Element = SmHitTest(m, x, y);
            if (h.Element) h.Part = HP_MENU_ITEM;
            return h;
        }
    }
    RECT tb = TaskbarRect(), orb = OrbRect(), sd = ShowDeskRect();
    if (ShSetupMode) tb = orb = sd = (RECT){ 0, 0, 0, 0 };
    RECT bl = BalloonRect();
    if (Balloon.Open && PtInRect(&bl, x, y)) { h.Part = HP_BALLOON; return h; }
    if (PtInRect(&orb, x, y)) { h.Part = HP_ORB; return h; }
    if (PtInRect(&sd, x, y)) { h.Part = HP_SHOWDESK; return h; }
    RECT ckr = ClockRect();
    if (!ShSetupMode && ShTaskbar.Clock && PtInRect(&ckr, x, y)) { h.Part = HP_CLOCK; return h; }
    RECT spk = SpeakerRect();
    if (!ShSetupMode && PtInRect(&spk, x, y)) { h.Part = HP_SPEAKER; return h; }
    RECT ntr = NetTrayRect();
    if (!ShSetupMode && PtInRect(&ntr, x, y)) { h.Part = HP_NETTRAY; return h; }
    RECT btr = BatTrayRect();
    if (!ShSetupMode && PtInRect(&btr, x, y)) { h.Part = HP_BATTRAY; return h; }
    for (int i = 0, n = ShSetupMode ? 0 : AppTrayCount(); i < n; i++) {
        RECT ar = AppTrayRect(i);
        if (PtInRect(&ar, x, y)) { h.Part = HP_APPTRAY; h.Element = i; return h; }
    }
    if (PtInRect(&tb, x, y)) {
        h.Part = HP_TASKBAR;
        LayoutItems();
        for (int i = 0; i < TbItemCount; i++) {
            RECT r = ItemRect(i);
            if (PtInRect(&r, x, y)) { h.Part = HP_TASKBTN; h.Element = i; h.Win = TbItems[i].N ? TbItems[i].Win[0] : NULL; }
        }
        return h;
    }
    for (int i = ZCount - 1; i >= 0; i--) {
        PSHWINDOW w = ZOrder[i];
        if (!IsVisible(w) || !PtInRect(&w->Rect, x, y)) continue;
        h.Win = w;
        if (w->Frameless) {
            h.Part = HP_WIN_CLIENT;
            h.Element = w->HitTest ? w->HitTest(w, x, y, w->Rect) : 0;
            return h;
        }
        int edges = EdgesAt(w, x, y);
        if (edges) { h.Part = HP_WIN_EDGE; h.Element = edges; return h; }
        RECT r = CloseRect(w);
        if (PtInRect(&r, x, y)) { h.Part = HP_WIN_CLOSE; return h; }
        if (!w->FixedSize && !w->Dialog) { r = MaxRect(w); if (PtInRect(&r, x, y)) { h.Part = HP_WIN_MAX; return h; } }
        r = MinRect(w);
        if (PtInRect(&r, x, y)) { h.Part = HP_WIN_MIN; return h; }
        RECT c = ShClientRect(w);
        if (PtInRect(&c, x, y)) {
            h.Part = HP_WIN_CLIENT;
            h.Element = w->HitTest ? w->HitTest(w, x, y, c) : 0;
            return h;
        }
        h.Part = (y < w->Rect.top + TITLE_H) ? HP_WIN_TITLE : HP_WIN_CLIENT;
        return h;
    }
    if (ShSetupMode) return h;                   /* the Setup background does nothing */
    { int g = ShGadgetHitTest(x, y); if (g >= 0) { h.Part = HP_GADGET; h.Element = g; return h; } }   /* Milestone 27 */
    for (int i = 0; i < DeskIconCount(); i++) {
        RECT ic = DeskIconRect(i);
        if (PtInRect(&ic, x, y)) { h.Part = HP_DESKICON; h.Element = i; return h; }
    }
    h.Part = HP_DESKTOP;
    return h;
}

BOOLEAN ShWindowBlocked(PSHWINDOW w) { return BlockingDialog(w) != NULL; }

/* the window under a point, if any (popups and the taskbar hide windows) */
PSHWINDOW ShWindowAtPoint(LONG X, LONG Y, BOOLEAN *InClient)
{
    HIT h = HitTest(X, Y);
    if (InClient) *InClient = h.Part == HP_WIN_CLIENT;
    switch (h.Part) {
    case HP_WIN_TITLE: case HP_WIN_CLOSE: case HP_WIN_MAX: case HP_WIN_MIN: case HP_WIN_CLIENT: case HP_WIN_EDGE: return h.Win;
    default: return NULL;
    }
}

static BOOLEAN SameHit(HIT a, HIT b) { return a.Part == b.Part && a.Win == b.Win && a.Element == b.Element; }

static VOID InvalidateHit(HIT h)
{
    switch (h.Part) {
    case HP_ORB: ShInvalidate(OrbRect()); break;
    case HP_TASKBTN: ShInvalidate(ItemRect(h.Element)); break;
    case HP_SHOWDESK: ShInvalidate(ShowDeskRect()); break;
    case HP_MENU_ITEM: SmInvalidateElement(MenuRect(), h.Element); break;
    case HP_DESKICON: ShInvalidate(DeskIconRect(h.Element)); break;
    case HP_POPUP: ShInvalidate(PopupRect); break;
    case HP_SUBPOPUP: ShInvalidate(SubRect); break;
    case HP_SPEAKER: ShInvalidate(SpeakerRect()); break;
    case HP_NETTRAY: ShInvalidate(NetTrayRect()); break;
    case HP_BATTRAY: ShInvalidate(BatTrayRect()); break;
    case HP_NETFLY: InvalidateNetFly(); break;
    case HP_CLOCK: ShInvalidate(ClockRect()); break;
    case HP_APPTRAY: ShInvalidate(AppTrayRect(h.Element)); break;
    case HP_VOLUME: ShInvalidate(VolRect()); break;
    case HP_WIN_CLIENT:                          /* hover inside a window only changes its client area */
        if (h.Win) ShInvalidate(ShClientRect(h.Win));
        break;
    case HP_WIN_CLOSE: case HP_WIN_MAX: case HP_WIN_MIN: case HP_WIN_TITLE: case HP_WIN_EDGE:
        if (h.Win) ShInvalidateWindow(h.Win);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------ cursor */
static PAPXIMAGE CurrentCursor(VOID)
{
    PAPXIMAGE c = NULL;
    switch (CursorKind) {
    case CUR_WE: c = Apxw.CursorWE; break;
    case CUR_NS: c = Apxw.CursorNS; break;
    case CUR_NWSE: c = Apxw.CursorNWSE; break;
    case CUR_NESW: c = Apxw.CursorNESW; break;
    default: break;
    }
    if (!c && ShStyle < STYLE_COUNT) c = FamilyArrow[ShStyle];
    return c ? c : Apxw.Cursor;
}

static RECT CursorRect(VOID)
{
    PAPXIMAGE c = CurrentCursor();
    return MakeRect(ShMouseX - c->HotX, ShMouseY - c->HotY, c->Width, c->Height);
}

/* the SVGA adapter draws the pointer itself: nothing to redraw when it moves */
static BOOLEAN HwCursor;
static PAPXIMAGE HwCursorImage;

static VOID HwCursorSync(VOID)
{
    if (!HwCursor) return;
    PAPXIMAGE c = CurrentCursor();
    if (c != HwCursorImage) {
        VidDefineCursor(c->Bits, (ULONG)c->Width, (ULONG)c->Height, (ULONG)c->HotX, (ULONG)c->HotY);
        HwCursorImage = c;
    }
    if (Apxw.Zoom > 100 && !APXW_MAG_DOCKED) {           /* Magnifier: where the pointer is on the enlarged picture */
        LONG f = (LONG)(Apxw.Scale * Apxw.Zoom / 100);
        VidMoveCursor((ShMouseX - Apxw.ViewX) * f / 100, (ShMouseY - Apxw.ViewY) * f / 100, CursorVisible);
    } else
        VidMoveCursor(ShMouseX * (LONG)Apxw.Scale / 100, ShMouseY * (LONG)Apxw.Scale / 100, CursorVisible);
}

/* a full-screen game drew straight to the screen: the back buffer is behind; the drawn pointer needs it */
static VOID FreshenBack(VOID)
{
    if (!BackStale) return;
    BackStale = FALSE;
    RenderRegion(MakeRect(0, 0, W, H));
}

static VOID DrawCursorToScreen(RECT Clip)
{
    if (HwCursor) { HwCursorSync(); return; }
    FreshenBack();
    PAPXIMAGE c = CurrentCursor();
    RECT cr = CursorRect(), r, full = { 0, 0, W, H };
    if (!IntersectRect(&r, &cr, &Clip) || !IntersectRect(&r, &r, &full)) return;
    PSURFACE s = Apxw.Scratch;
    for (LONG y = r.top; y < r.bottom; y++)
        for (LONG x = r.left; x < r.right; x++) {
            ULONG d = Apxw.Back->Bits[y * W + x];
            ULONG p = c->Bits[(y - cr.top) * c->Width + (x - cr.left)];
            ULONG a = p >> 24, ia = 255 - a;
            ULONG rr = GetR(p) + (GetR(d) * ia + 127) / 255;
            ULONG gg = GetG(p) + (GetG(d) * ia + 127) / 255;
            ULONG bb = GetB(p) + (GetB(d) * ia + 127) / 255;
            s->Bits[y * W + x] = RGB(MIN(rr, 255u), MIN(gg, 255u), MIN(bb, 255u));
        }
    ApxwPresent(s, r);
}

VOID ShSetPointerHidden(BOOLEAN Hidden)
{
    if (CursorVisible == !Hidden) return;
    CursorVisible = !Hidden;
    if (HwCursor) { HwCursorSync(); return; }
    FreshenBack();
    if (Hidden) ApxwPresent(Apxw.Back, CursorRect());
    else DrawCursorToScreen(CursorRect());
}

static VOID PresentRect(RECT r)
{
    ApxwPresent(Apxw.Back, r);
    if (CursorVisible) DrawCursorToScreen(r);
}

static VOID SetCursorKind(CURSOR_KIND k)
{
    if (k == CursorKind) return;
    RECT old = CursorRect();
    CursorKind = k;
    if (HwCursor) { HwCursorSync(); return; }
    FreshenBack();
    ApxwPresent(Apxw.Back, old);
    if (CursorVisible) DrawCursorToScreen(CursorRect());
}

static CURSOR_KIND CursorForEdges(int e)
{
    if (((e & EDGE_L) && (e & EDGE_T)) || ((e & EDGE_R) && (e & EDGE_B))) return CUR_NWSE;
    if (((e & EDGE_R) && (e & EDGE_T)) || ((e & EDGE_L) && (e & EDGE_B))) return CUR_NESW;
    if (e & (EDGE_L | EDGE_R)) return CUR_WE;
    if (e & (EDGE_T | EDGE_B)) return CUR_NS;
    return CUR_ARROW;
}

static VOID MoveCursor(LONG x, LONG y)
{
    x = CLAMP(x, 0, W - 1);
    y = CLAMP(y, 0, H - 1);
    if (x == ShMouseX && y == ShMouseY) return;
    RECT old = CursorRect();
    ShMouseX = x;
    ShMouseY = y;
    if (Apxw.Zoom > 100 && ShMagnifierFollow(x, y)) {   /* the enlarged view moved with the pointer: show it all again */
        if (HwCursor) HwCursorSync();
        FreshenBack();
        PresentRect(MakeRect(0, 0, W, H));
        return;
    }
    if (HwCursor) { HwCursorSync(); return; }
    FreshenBack();
    ApxwPresent(Apxw.Back, old);
    DrawCursorToScreen(CursorRect());
}

/* ------------------------------------------------------------ widgets */
VOID ShDrawSelection(PSURFACE s, RECT r, BOOLEAN Selected, BOOLEAN IsHot)
{
    if (!Selected && !IsHot) return;
    GdiRoundRect(s, r, 3, Selected ? ShColors.SelTop : ShColors.HotTop, Selected ? ShColors.SelBottom : ShColors.HotBottom);
    GdiRoundFrame(s, r, 3, Selected ? ShColors.SelBorder : ShColors.HotBorder);
    GdiRoundFrame(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, r.bottom - r.top - 2), 2, ARGB(120, 255, 255, 255));
}

VOID ShDrawButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN IsHot, BOOLEAN IsPressed)
{
    if (StyDrawButton(s, r, Text, IsHot, IsPressed)) return;
    LONG mid = r.top + (r.bottom - r.top) / 2;
    RECT top = { r.left, r.top, r.right, mid }, bot = { r.left, mid, r.right, r.bottom };
    RECT clip = s->Clip, c;
    ULONG t0, t1, b0, b1, border;
    ULONG acc = ShColors.Accent, white = RGB(255, 255, 255);
    if (IsPressed) {
        t0 = ShMix(white, acc, 30); t1 = ShMix(white, acc, 70);
        b0 = ShMix(white, acc, 110); b1 = ShMix(white, acc, 160);
        border = ShMix(acc, RGB(0, 0, 0), 100);
    } else if (IsHot) {
        t0 = ShMix(white, acc, 20); t1 = ShMix(white, acc, 40);
        b0 = ShMix(white, acc, 75); b1 = ShMix(white, acc, 105);
        border = ShMix(acc, RGB(0, 0, 0), 60);
    } else {
        t0 = RGB(250, 250, 250); t1 = RGB(236, 236, 236); b0 = RGB(221, 221, 221); b1 = RGB(207, 207, 207);
        border = RGB(112, 112, 112);
    }
    if (IntersectRect(&c, &clip, &top)) { GdiSetClip(s, &c); GdiRoundRect(s, r, 3, t0, t1); }
    if (IntersectRect(&c, &clip, &bot)) { GdiSetClip(s, &c); GdiRoundRect(s, r, 3, b0, b1); }
    GdiSetClip(s, &clip);
    GdiRoundFrame(s, r, 3, border);
    GdiRoundFrame(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 2, r.bottom - r.top - 2), 2,
                  ARGB(150, 255, 255, 255));
    LONG tw = FontMeasure(Apxw.FontUi, Text);
    FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, r.top + (r.bottom - r.top) / 2 + 5,
             Text, RGB(20, 20, 20));
}

/* toolbar-style button: only shows a frame when hovered (like Explorer's command bar) */
VOID ShDrawFlatButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN IsHot, BOOLEAN IsPressed, BOOLEAN Enabled)
{
    if (Enabled && (IsHot || IsPressed)) ShDrawSelection(s, r, IsPressed, IsHot);
    LONG tw = FontMeasure(Apxw.FontUi, Text);
    FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, r.top + (r.bottom - r.top) / 2 + 5, Text,
             Enabled ? RGB(24, 40, 64) : RGB(160, 168, 178));
}

VOID ShDrawStatusDot(PSURFACE s, LONG x, LONG y, ULONG Color)
{
    RECT r = MakeRect(x, y, 10, 10);
    GdiRoundRect(s, r, 5, Color, Color);
    GdiRoundRect(s, MakeRect(x + 2, y + 1, 6, 4), 2, ARGB(150, 255, 255, 255), ARGB(20, 255, 255, 255));
    GdiRoundFrame(s, r, 5, ARGB(90, 0, 0, 0));
}

VOID ShDrawCheckbox(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN IsHot)
{
    if (StyDrawCheckbox(s, x, y, Checked, IsHot)) return;
    RECT r = MakeRect(x, y, 14, 14);
    GdiRoundRect(s, r, 2, IsHot ? ShColors.HotTop : RGB(236, 236, 236), RGB(255, 255, 255));
    GdiRoundFrame(s, r, 2, IsHot ? ShColors.SelBorder : RGB(142, 143, 143));
    if (Checked) {
        ULONG ink = ShMix(ShColors.Accent, RGB(0, 0, 0), 80);
        for (int d = 0; d < 2; d++) {
            GdiLine(s, x + 3, y + 7 + d, x + 6, y + 10 + d, ink);
            GdiLine(s, x + 6, y + 10 + d, x + 11, y + 3 + d, ink);
        }
    }
}

static VOID DrawCaptionButton(PSURFACE s, RECT r, int Kind, BOOLEAN IsHot, BOOLEAN IsPressed, BOOLEAN Maximized)
{
    ULONG top, bottom;
    if (Kind == 2) {                             /* close */
        top = IsPressed ? RGB(170, 50, 30) : IsHot ? RGB(240, 120, 100) : RGB(222, 112, 94);
        bottom = IsPressed ? RGB(130, 20, 10) : IsHot ? RGB(220, 40, 20) : RGB(196, 43, 28);
    } else {
        top = IsHot ? ARGB(160, 255, 255, 255) : ARGB(90, 255, 255, 255);
        bottom = IsHot ? ARGB(110, 160, 220, 255) : ARGB(40, 255, 255, 255);
        if (IsPressed) { top = ARGB(120, 120, 190, 240); bottom = ARGB(160, 60, 140, 220); }
    }
    GdiRoundRect(s, r, 3, top, bottom);
    RECT gloss = { r.left + 1, r.top + 1, r.right - 1, r.top + (r.bottom - r.top) / 2 };
    GdiRoundRect(s, gloss, 2, ARGB(110, 255, 255, 255), ARGB(30, 255, 255, 255));
    GdiRoundFrame(s, r, 3, ARGB(200, 30, 40, 60));
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    if (Kind == 1) {                             /* maximize / restore glyph */
        ULONG shadow = ARGB(120, 0, 0, 0), white = RGB(255, 255, 255);
        if (!Maximized) {
            RECT g = MakeRect(cx - 5, cy - 4, 10, 8);
            GdiRoundFrame(s, InflateRectR(g, 1), 0, shadow);
            GdiFillRect(s, MakeRect(g.left, g.top, 10, 2), white);
            GdiRoundFrame(s, g, 0, white);
        } else {
            RECT back = MakeRect(cx - 2, cy - 5, 8, 6), front = MakeRect(cx - 5, cy - 2, 8, 6);
            GdiRoundFrame(s, InflateRectR(back, 1), 0, shadow);
            GdiFillRect(s, MakeRect(back.left, back.top, 8, 2), white);
            GdiRoundFrame(s, back, 0, white);
            GdiFillRect(s, front, ARGB(160, 60, 80, 110));
            GdiRoundFrame(s, InflateRectR(front, 1), 0, shadow);
            GdiFillRect(s, MakeRect(front.left, front.top, 8, 2), white);
            GdiRoundFrame(s, front, 0, white);
        }
        return;
    }
    PCSTR glyph = Kind == 2 ? "\xC3\x97" : "\xE2\x80\x93";
    LONG gw = FontMeasure(Apxw.FontUiBold, glyph);
    FontDrawGlow(s, Apxw.FontUiBold, r.left + (r.right - r.left - gw) / 2, r.top + 14, glyph,
                 RGB(255, 255, 255), ARGB(70, 0, 0, 0));
}

/* ------------------------------------------------------------ painting */
static VOID DrawWindow(PSURFACE s, PSHWINDOW w)
{
    RECT clip = s->Clip, c;
    if (!IntersectRect(&c, &clip, &(RECT){ w->Rect.left - 14, w->Rect.top - 14, w->Rect.right + 14, w->Rect.bottom + 20 }))
        return;
    BOOLEAN active = ShIsActive(w);
    if (w->Frameless) {
        RECT in;
        if (IntersectRect(&in, &clip, &w->Rect)) {
            GdiSetClip(s, &in);
            w->Hot = (Hot.Win == w && Hot.Part == HP_WIN_CLIENT) ? Hot.Element : 0;
            w->Pressed = (Pressed.Win == w && Pressed.Part == HP_WIN_CLIENT) ? Pressed.Element : 0;
            if (w->Paint) w->Paint(w, s, w->Rect);
            GdiSetClip(s, &clip);
        }
        return;
    }
    StyDrawShadow(s, w->Rect, w->Maximized, active);
    StyDrawFrame(s, w, active, StyMacFrame() && w->Dialog ? w->Rect.right - 8 : w->Dialog ? CloseRect(w).left : MinRect(w).left);
    BOOLEAN hc = Hot.Win == w && Hot.Part == HP_WIN_CLOSE, pc = Pressed.Win == w && Pressed.Part == HP_WIN_CLOSE;
    BOOLEAN hx = Hot.Win == w && Hot.Part == HP_WIN_MAX, px = Pressed.Win == w && Pressed.Part == HP_WIN_MAX;
    BOOLEAN hm = Hot.Win == w && Hot.Part == HP_WIN_MIN, pm = Pressed.Win == w && Pressed.Part == HP_WIN_MIN;
    if (ShStyle == STYLE_AERO && !StyOwnCaptionButtons()) {         /* Aqua, Glass Core and Liquid Glass draw their own */
        if (!w->Dialog) DrawCaptionButton(s, MinRect(w), 0, hm, pm, FALSE);
        if (!w->FixedSize && !w->Dialog) DrawCaptionButton(s, MaxRect(w), 1, hx, px, w->Maximized || w->Snapped);
        DrawCaptionButton(s, CloseRect(w), 2, hc, pc, FALSE);
    } else {
        if (!w->Dialog) StyDrawCaptionButton(s, MinRect(w), 0, hm, pm, FALSE, active);
        if (!w->FixedSize && !w->Dialog) StyDrawCaptionButton(s, MaxRect(w), 1, hx, px, w->Maximized || w->Snapped, active);
        StyDrawCaptionButton(s, CloseRect(w), 2, hc, pc, FALSE, active);
    }

    RECT cr = ShClientRect(w);
    StyDrawClientBack(s, cr);
    RECT inner;
    if (IntersectRect(&inner, &clip, &cr)) {
        GdiSetClip(s, &inner);
        w->Hot = (Hot.Win == w && Hot.Part == HP_WIN_CLIENT) ? Hot.Element : 0;
        w->Pressed = (Pressed.Win == w && Pressed.Part == HP_WIN_CLIENT) ? Pressed.Element : 0;
        if (w->Paint) w->Paint(w, s, cr);
        if (ShDarkApps && !w->NoDarkFilter) StyDarkFilter(s, inner);      /* dark mode (Milestone 27) */
    }
    GdiSetClip(s, &clip);
}

/* a label under an icon: up to two lines, the second cut with "..." (all of it when selected) */
static VOID DrawIconLabel(PSURFACE s, RECT r, LONG y, PCSTR Text, BOOLEAN Full)
{
    LONG maxw = r.right - r.left - 6;
    PCSTR p = Text;
    for (int line = 0; line < (Full ? 4 : 2) && *p; line++) {
        CHAR l[96];
        ULONG n = 0, cut = 0;
        BOOLEAN more = FALSE;
        while (p[n] && n < sizeof(l) - 4) {
            l[n] = p[n];
            l[n + 1] = 0;
            if (p[n] == ' ') cut = n;
            if (FontMeasure(Apxw.FontUi, l) > maxw) { more = TRUE; break; }
            n++;
        }
        BOOLEAN last = line == (Full ? 3 : 1);
        if (more && last) {                         /* the last line ends with "..." */
            while (n && (l[n] = 0, strcat(l, "..."), FontMeasure(Apxw.FontUi, l) > maxw)) n--;
            l[n] = 0;
            strcat(l, "...");
            p += strlen(p);
        } else if (more) {
            if (cut) n = cut;                       /* break at a space when there is one */
            l[n] = 0;
            p += n;
            while (*p == ' ') p++;
        } else {
            l[n] = 0;
            p += n;
        }
        LONG tw = FontMeasure(Apxw.FontUi, l);
        FontDrawGlow(s, Apxw.FontUi, r.left + (r.right - r.left - tw) / 2, y + line * 15, l, RGB(255, 255, 255), ARGB(90, 0, 16, 34));
    }
}

static BOOLEAN DeskItemPath(int i, PWCHAR Out, ULONG Chars);
static PAPXIMAGE DeskIcon(DESK_ITEM *d)
{
    if (d->Shortcut) {
        WCHAR p[260];
        if (DeskItemPath((int)(d - Desk), p, ARRAYSIZE(p))) return ShShortcutIcon(p, TRUE);
    }
    if (d->Kind == DK_COMPUTER) return ShIcons.Pc;
    if (d->Kind == DK_USER) return ShIcons.Users;
    if (d->Kind == DK_EXPLORER) return ShIcons.Folder;
    if (d->Kind == DK_SETUP) return ShIcons.Setup;
    if (d->Kind == DK_GARBAGE) return ShGarbageCount() ? ShIcons.GarbageFull : ShIcons.Garbage;
    if (d->Attr & FILE_ATTRIBUTE_DIRECTORY) return ShIcons.Folder;
    if (ShIsPictureFileName(d->Name)) return ShIcons.Picture;
    if (ShIsAudioFileName(d->Name)) return ShIcons.Media;
    return ShIsTextFileName(d->Name) ? ShIcons.Txt : ShIcons.Doc;
}

static BOOLEAN DeskItemPath(int i, PWCHAR Out, ULONG Chars)
{
    if (i < 0 || i >= DeskCount || Desk[i].Kind != DK_ITEM || !DeskPathOk) return FALSE;
    ShJoinPath(Out, Chars, DeskPath, Desk[i].Name);
    return Out[0] != 0;
}

static VOID DrawDesktopIcons(PSURFACE s)
{
    LONG isz = DeskSizes[ShSettings.DeskIconSize].Icon;
    for (int i = 0; i < DeskIconCount(); i++) {
        RECT r = DeskIconRect(i), c;
        if (!IntersectRect(&c, &s->Clip, &r)) continue;
        BOOLEAN dropHot = FDrag.Active && FDrag.HoverIcon == i;
        BOOLEAN sel = Desk[i].Sel, hot = (Hot.Part == HP_DESKICON && Hot.Element == i && !FDrag.Active) || dropHot;
        if (sel || hot) {
            ULONG a0 = sel ? (DesktopFocused ? 100 : 60) : 50;
            if (dropHot) a0 = 120;
            GdiRoundRect(s, r, 3, ARGB(a0, 200, 230, 255), ARGB(a0 * 2 / 3, 150, 200, 255));
            GdiRoundFrame(s, r, 3, ARGB(sel || dropHot ? 170 : 110, 220, 240, 255));
        }
        if (i == IconSelected && DesktopFocused && !sel)       /* the keyboard's place, Ctrl+clicked off */
            GdiRoundFrame(s, r, 3, ARGB(140, 220, 240, 255));
        PAPXIMAGE icon = DeskIcon(&Desk[i]);
        WCHAR path[260];
        BOOLEAN cut = DeskItemPath(i, path, ARRAYSIZE(path)) && ShFileClipboardIsCut(path);
        RECT ir = MakeRect(r.left + (r.right - r.left - isz) / 2, r.top + 4, isz, isz);
        if (icon) GdiDrawImageScaled(s, icon, ir, cut ? 120 : 255);
        if (Desk[i].Shortcut) ShDrawShortcutArrow(s, ir);
        DrawIconLabel(s, r, r.top + isz + 20, Desk[i].Utf8, FALSE);
    }
    /* the selection rectangle */
    if (BandOn && !RectEmpty(&BandRect)) {
        GdiFillRect(s, BandRect, ARGB(60, 90, 160, 255));
        GdiRoundFrame(s, BandRect, 0, ARGB(200, 120, 180, 255));
    }
}

static VOID DrawTaskbar(PSURFACE s)
{
    RECT tb = TaskbarRect(), c, orb = OrbRect();
    if (!IntersectRect(&c, &s->Clip, &tb)) {
        if (StyOrbOverhangs() && IntersectRect(&c, &s->Clip, &orb)) StyDrawStart(s, orb, Hot.Part == HP_ORB, MenuOpen);   /* only the orb's top */
        return;
    }
    StyDrawTaskbar(s, tb, ShTaskbar.Top);
    UpdateNetState();
    RECT tray = { TrayLeft() - 6, tb.top, ShowDeskRect().left, tb.bottom };
    if (ShTaskbar.Clock || ShTaskbar.Speaker) StyDrawTray(s, tray);

    PSHWINDOW top = TopWindow();
    while (top && top->Owner) top = top->Owner;          /* a dialog's owner keeps its button lit */
    LayoutItems();
    for (int i = 0; i < TbItemCount; i++) {
        TB_ITEM *t = &TbItems[i];
        BOOLEAN active = FALSE, allMin = t->N > 0;
        for (int k = 0; k < t->N; k++) { if (t->Win[k] == top) active = TRUE; if (!t->Win[k]->Minimized) allMin = FALSE; }
        PCSTR title = t->N == 1 ? ShTitle(t->Win[0]) : t->Prog ? t->Prog->Name : t->N ? ShTitle(t->Win[0]) : "";
        StyDrawTaskItem(s, t->Rect, t->Icon, TbLabels && t->N ? title : NULL, active, Hot.Part == HP_TASKBTN && Hot.Element == i,
                        t->N, allMin, ShTaskbar.Small);
    }
    ULONG trayInk = StyTrayText();
    BOOLEAN glow = StyTrayGlow();

    /* the speaker in the notification area */
    RECT sp = SpeakerRect();
    BOOLEAN sph = Hot.Part == HP_SPEAKER || VolOpen;
    if (sph) {
        GdiRoundRect(s, sp, 3, ARGB(70, 255, 255, 255), ARGB(25, 200, 230, 255));
        GdiRoundFrame(s, sp, 3, ARGB(110, 255, 255, 255));
    }
    if (ShTaskbar.Speaker) {
        ULONG v = ShGetVolume();
        BOOLEAN muted = ShGetMute() || !ShSoundAvailable();
        ShDrawSpeaker(s, sp.left + 6, sp.top + 6, trayInk, muted, v == 0 ? 0 : v < 34 ? 1 : v < 67 ? 2 : 3);
    }

    /* Windows programs' icons */
    for (int i = 0, n = AppTrayCount(); i < n; i++) {
        RECT ar = AppTrayRect(i);
        if (Hot.Part == HP_APPTRAY && Hot.Element == i) {
            GdiRoundRect(s, ar, 3, ARGB(70, 255, 255, 255), ARGB(25, 200, 230, 255));
            GdiRoundFrame(s, ar, 3, ARGB(110, 255, 255, 255));
        }
        AppTrayDraw(s, i, ar);
    }

    /* the network */
    RECT nt = NetTrayRect();
    if (nt.right > nt.left) {
        if (Hot.Part == HP_NETTRAY) {
            GdiRoundRect(s, nt, 3, ARGB(70, 255, 255, 255), ARGB(25, 200, 230, 255));
            GdiRoundFrame(s, nt, 3, ARGB(110, 255, 255, 255));
        }
        NfDrawTrayIcon(s, nt.left + 6, nt.top + 6, trayInk);
    }
    RECT bt = BatTrayRect();                             /* the battery (Milestone 35) */
    if (bt.right > bt.left) {
        if (Hot.Part == HP_BATTRAY || BatFlyOpen) {
            GdiRoundRect(s, bt, 3, ARGB(70, 255, 255, 255), ARGB(25, 200, 230, 255));
            GdiRoundFrame(s, bt, 3, ARGB(110, 255, 255, 255));
        }
        PwDrawTrayIcon(s, bt.left + 4, bt.top + 8, trayInk);
    }

    RECT ck = ClockRect();
    if (ShTaskbar.Clock) {
        CHAR t[32], d[32];
        ULONG h12 = Now.Hour % 12 ? Now.Hour % 12 : 12;
        _snprintf(t, sizeof(t), "%u:%02u %s", h12, Now.Minute, Now.Hour < 12 ? "AM" : "PM");
        _snprintf(d, sizeof(d), "%u/%u/%u", Now.Month, Now.Day, Now.Year);
        LONG tw = FontMeasure(Apxw.FontUi, t), dw = FontMeasure(Apxw.FontUi, d);
        LONG cx = (ck.left + ck.right) / 2;
        ULONG g = glow ? ARGB(40, 0, 0, 0) : 0;
        if (ShTaskbar.Small) FontDrawGlow(s, Apxw.FontUi, cx - tw / 2, ck.top + 20, t, trayInk, g);
        else {
            FontDrawGlow(s, Apxw.FontUi, cx - tw / 2, ck.top + 17, t, trayInk, g);
            FontDrawGlow(s, Apxw.FontUi, cx - dw / 2, ck.top + 33, d, trayInk, g);
        }
    }

    /* the "show desktop" strip at the far right, like Windows 7 */
    RECT sd = ShowDeskRect();
    if (ShTaskbar.ShowDesktop) {
        BOOLEAN sdh = Hot.Part == HP_SHOWDESK;
        GdiGradientRect(s, sd, ARGB(sdh ? 110 : 40, 255, 255, 255), ARGB(sdh ? 60 : 15, 255, 255, 255));
        GdiFillRect(s, MakeRect(sd.left, sd.top + 1, 1, sd.bottom - sd.top - 1), ARGB(130, 255, 255, 255));
        GdiFillRect(s, MakeRect(sd.left - 1, sd.top + 1, 1, sd.bottom - sd.top - 1), ARGB(90, 0, 0, 0));
    }

    StyDrawStart(s, OrbRect(), Hot.Part == HP_ORB, MenuOpen);
}

/* the Start menu opening (Milestone 28): Fluent and Metro slide it up out of the taskbar, the
   others fade it in, growing a little from the corner it opens from. Classic menus just appear. */
static VOID BlendScaled(PSURFACE s, RECT Dst, const ULONG *Img, LONG iw, LONG ih, ULONG Alpha, RECT Clip);
static ULONGLONG MenuOpenedAt;
static PSURFACE MenuSurf;
static ULONG MenuSlowMo = 1;                    /* Shift held as it opened: slow motion, as for windows */
static ULONG MenuAnimMs(VOID) { return (ShStyle == STYLE_FLUENT || ShStyle == STYLE_METRO ? 220 : 160) * MenuSlowMo; }
static BOOLEAN MenuAnimating(VOID)
{
    if (!MenuOpen || !ShAnimations || ShStyle == STYLE_CLASSIC || SmScreen()) return FALSE;   /* the Start screen animates itself */
    return KeQueryTickCount() - MenuOpenedAt < MenuAnimMs();
}
static BOOLEAN MenuSlides(VOID) { return ShStyle == STYLE_FLUENT || ShStyle == STYLE_METRO; }
/* what changes while it moves: the menu and its shadow, never the taskbar. The picture that
   grows or slides holds the scene behind the menu too, so taking in a strip of the taskbar
   drew a shrunken copy of the taskbar's buttons over the real ones while the menu opened. */
static RECT MenuAnimArea(VOID)
{
    RECT m = InflateRectR(MenuRect(), 12), full = { 0, 0, W, H };
    if (ShTaskbar.Top) m.top = MAX(m.top, TbY() + TbH()); else m.bottom = MIN(m.bottom, TbY());
    IntersectRect(&m, &m, &full);
    return m;
}

/* the opening menu's picture, made once each time it opens (the menu over the scene behind it),
   and the scene behind on its own, so each frame of the animation is a copy and a blend */
static PULONG MenuImg, MenuBehind;
static ULONG MenuImgCap;
static RECT MenuImgRect;
static ULONGLONG MenuImgFor;

static ULONG MenuEase(VOID)
{
    ULONG t = (ULONG)((KeQueryTickCount() - MenuOpenedAt) * 256 / MenuAnimMs());
    if (t > 256) t = 256;
    return 256 - (256 - t) * (256 - t) / 256;                   /* quick, then settling */
}

static VOID MenuBlendFrame(PSURFACE s, RECT Clip)
{
    RECT b = MenuImgRect;
    LONG bw = b.right - b.left, bh = b.bottom - b.top;
    ULONG e = MenuEase();
    RECT dst;
    if (MenuSlides()) {
        LONG off = (LONG)((256 - e) * 48 / 256);
        if (ShTaskbar.Top) off = -off;
        dst = MakeRect(b.left, b.top + off, bw, bh);
    } else {
        /* grows from the orb's corner: 94% to 100% */
        LONG sw = bw * (240 + (LONG)e * 16 / 256) / 256, sh = bh * (240 + (LONG)e * 16 / 256) / 256;
        dst = ShTaskbar.Top ? MakeRect(b.left, b.top, sw, sh) : MakeRect(b.left, b.bottom - sh, sw, sh);
    }
    BlendScaled(s, dst, MenuImg, bw, bh, e, Clip);
}

static VOID DrawStartMenu(PSURFACE s)
{
    RECT m = MenuRect(), c, b = InflateRectR(m, 12);
    int hot = Hot.Part == HP_MENU_ITEM ? Hot.Element : 0, pressed = Pressed.Part == HP_MENU_ITEM ? Pressed.Element : 0;
    if (!MenuOpen) return;
    if (!MenuAnimating()) {
        if (IntersectRect(&c, &s->Clip, &b)) SmPaint(s, m, hot, pressed);
        return;
    }
    b = MenuAnimArea();
    if (!IntersectRect(&c, &s->Clip, &b)) return;
    LONG bw = b.right - b.left, bh = b.bottom - b.top;
    if (MenuImgFor != MenuOpenedAt || memcmp(&MenuImgRect, &b, sizeof(b))) {
        /* the scene behind is all drawn only when the whole area is: else just this frame, the slow way */
        BOOLEAN whole = s->Clip.left <= b.left && s->Clip.top <= b.top && s->Clip.right >= b.right && s->Clip.bottom >= b.bottom;
        if (MenuSurf && (MenuSurf->Width != W || MenuSurf->Height != H)) { GdiFreeSurface(MenuSurf); MenuSurf = NULL; }
        if (!MenuSurf) MenuSurf = GdiCreateSurface(W, H);
        if (MenuImgCap < (ULONG)(bw * bh)) {
            if (MenuImg) ExFreePool(MenuImg);
            if (MenuBehind) ExFreePool(MenuBehind);
            MenuImg = ExAllocatePoolWithTag(NonPagedPool, bw * bh * 4, 'mnSA');
            MenuBehind = ExAllocatePoolWithTag(NonPagedPool, bw * bh * 4, 'mnSA');
            MenuImgCap = MenuImg && MenuBehind ? bw * bh : 0;
            MenuImgFor = 0;
        }
        if (!MenuSurf || !MenuImgCap) { SmPaint(s, m, hot, pressed); return; }
        /* the menu on its own, with how see-through each pixel is: drawn once on black and once on
           white, the difference is what shows through (its shadow, its rounded corners). Only the
           menu then grows or slides - not a copy of whatever was behind it. */
        GdiSetClip(MenuSurf, &b);
        GdiFillRect(MenuSurf, b, RGB(0, 0, 0));
        SmPaint(MenuSurf, m, hot, pressed);
        for (LONG y = 0; y < bh; y++) memcpy(MenuImg + y * bw, MenuSurf->Bits + (b.top + y) * MenuSurf->Stride + b.left, bw * 4);
        GdiFillRect(MenuSurf, b, RGB(255, 255, 255));
        SmPaint(MenuSurf, m, hot, pressed);
        GdiSetClip(MenuSurf, NULL);
        for (LONG y = 0; y < bh; y++) {
            PULONG k = MenuImg + y * bw;
            const ULONG *wt = MenuSurf->Bits + (b.top + y) * MenuSurf->Stride + b.left;
            for (LONG x = 0; x < bw; x++) {
                ULONG kp = k[x], wp = wt[x];
                LONG through = ((LONG)GetR(wp) - (LONG)GetR(kp) + (LONG)GetG(wp) - (LONG)GetG(kp) + (LONG)GetB(wp) - (LONG)GetB(kp)) / 3;
                ULONG a = (ULONG)(255 - CLAMP(through, 0, 255));
                ULONG r = MIN(GetR(kp), a), g = MIN(GetG(kp), a), bl = MIN(GetB(kp), a);   /* premultiplied */
                k[x] = (a << 24) | (r << 16) | (g << 8) | bl;
            }
            memcpy(MenuBehind + y * bw, s->Bits + (b.top + y) * s->Stride + b.left, bw * 4);
        }
        MenuImgRect = b;
        MenuImgFor = whole ? MenuOpenedAt : 0;
    }
    MenuBlendFrame(s, c);
}

/* a frame of the opening menu without drawing the scene again: FALSE = draw it the usual way */
static BOOLEAN MenuAnimFast(VOID)
{
    RECT area = MenuAnimArea(), x;
    if (MenuImgFor != MenuOpenedAt || memcmp(&MenuImgRect, &area, sizeof(area)) || IntersectRect(&x, &Dirty, &area)) return FALSE;
    LONG bw = area.right - area.left;
    PSURFACE s = Apxw.Back;
    for (LONG y = area.top; y < area.bottom; y++)
        memcpy(s->Bits + y * s->Stride + area.left, MenuBehind + (y - area.top) * bw, bw * 4);
    GdiSetClip(s, &area);
    MenuBlendFrame(s, area);
    GdiSetClip(s, NULL);
    PresentRect(area);
    return TRUE;
}

static RECT MenuBounds(RECT R) { return (RECT){ R.left - 6, R.top - 6, R.right + 9, R.bottom + 9 }; }
static RECT PopupBounds(VOID) { return MenuBounds(PopupRect); }

static VOID DrawMenu(PSURFACE s, const SH_MENU_ITEM *Items, ULONG Count, RECT R, int HotIndex, int OpenIndex)
{
    RECT c, b = MenuBounds(R);
    if (!IntersectRect(&c, &s->Clip, &b)) return;
    StyDrawPopup(s, R);
    LONG y = R.top + 3;
    for (ULONG i = 0; i < Count; i++) {
        const SH_MENU_ITEM *it = &Items[i];
        if (!it->Text) {
            GdiFillRect(s, MakeRect(R.left + (StyPopupGutter() ? 32 : 6), y + 4, R.right - R.left - (StyPopupGutter() ? 36 : 12), 1),
                        StyPopupSeparator());
            if (ShStyle == STYLE_CLASSIC) GdiFillRect(s, MakeRect(R.left + 6, y + 5, R.right - R.left - 12, 1), RGB(255, 255, 255));
            y += POPUP_SEP;
            continue;
        }
        RECT r = MakeRect(R.left + 3, y, R.right - R.left - 6, POPUP_ROW);
        BOOLEAN hot = ((int)i == HotIndex || (int)i == OpenIndex) && !it->Disabled;
        if (hot) StyDrawPopupHot(s, r);
        ULONG ink = StyPopupText(it->Disabled, hot);
        CHAR label[96];
        strncpy(label, it->Text, sizeof(label) - 1);
        label[sizeof(label) - 1] = 0;
        PCHAR tab = strchr(label, '\t');
        if (tab) {
            *tab = 0;
            LONG kw = FontMeasure(Apxw.FontUi, tab + 1);
            FontDraw(s, Apxw.FontUi, R.right - 18 - kw, y + 16, tab + 1, it->Disabled || hot ? ink : ShMix(ink, StyPopupSeparator(), 120));
        }
        FontDraw(s, it->Bold ? Apxw.FontUiBold : Apxw.FontUi, R.left + 36, y + 16, label, ink);
        if (it->Sub) {                              /* the submenu arrow */
            LONG ax = R.right - 14, ay = y + 8;
            for (LONG k = 0; k < 4; k++) GdiFillRect(s, MakeRect(ax + k, ay + k, 1, 8 - 2 * k), ink);
        }
        if (it->Checked && it->Radio) {
            RECT dot = MakeRect(R.left + 11, y + 8, 8, 8);
            GdiRoundRect(s, dot, 4, ink, ink);
        } else if (it->Checked) {
            RECT ck = MakeRect(R.left + 6, y + 2, 20, 20);
            GdiRoundRect(s, ck, 3, ShColors.HotTop, ShColors.HotBottom);
            GdiRoundFrame(s, ck, 3, ShColors.HotBorder);
            for (int d = 0; d < 2; d++) {
                GdiLine(s, ck.left + 5, ck.top + 10 + d, ck.left + 8, ck.top + 13 + d, ink);
                GdiLine(s, ck.left + 8, ck.top + 13 + d, ck.left + 14, ck.top + 6 + d, ink);
            }
        }
        y += POPUP_ROW;
    }
}

/* menus fade in (Milestone 29): for their first moments they're mixed with what's under them */
#define POPUP_FADE_MS 140
static ULONGLONG PopupShownAt;
static BOOLEAN PopupFading(VOID) { return PopupOpen && PopupShownAt && KeQueryTickCount() - PopupShownAt < POPUP_FADE_MS; }
/* the menu fading in, made once: what's under it and the menu itself, blended frame by frame */
static PULONG PopUnder, PopOver;
static ULONG PopCap;
static RECT PopImgRect;
static ULONGLONG PopImgFor;

static VOID PopupBlend(PSURFACE s, RECT Clip)
{
    RECT fb;
    if (!IntersectRect(&fb, &Clip, &PopImgRect)) return;
    ULONG a = (ULONG)((KeQueryTickCount() - PopupShownAt) * 255 / POPUP_FADE_MS), ia;
    if (a > 255) a = 255;
    ia = 255 - a;
    LONG iw = PopImgRect.right - PopImgRect.left;
    for (LONG y = fb.top; y < fb.bottom; y++) {
        PULONG d = s->Bits + y * s->Stride + fb.left;
        const ULONG *m = PopOver + (y - PopImgRect.top) * iw + (fb.left - PopImgRect.left);
        const ULONG *u = PopUnder + (y - PopImgRect.top) * iw + (fb.left - PopImgRect.left);
        for (LONG x = 0; x < fb.right - fb.left; x++) {
            ULONG mm = m[x], o = u[x];
            ULONG rb = ((mm & 0xFF00FF) * a + (o & 0xFF00FF) * ia) >> 8 & 0xFF00FF;
            ULONG g = ((mm & 0x00FF00) * a + (o & 0x00FF00) * ia) >> 8 & 0x00FF00;
            d[x] = 0xFF000000 | rb | g;
        }
    }
}

static VOID DrawPopup(PSURFACE s)
{
    if (!PopupOpen) return;
    RECT fb, b = PopupBounds(), full = { 0, 0, W, H };
    IntersectRect(&b, &b, &full);
    if (PopupFading() && IntersectRect(&fb, &s->Clip, &b)) {
        if (PopImgFor != PopupShownAt || memcmp(&PopImgRect, &b, sizeof(b))) {
            BOOLEAN whole = s->Clip.left <= b.left && s->Clip.top <= b.top && s->Clip.right >= b.right && s->Clip.bottom >= b.bottom;
            LONG bw = b.right - b.left, bh = b.bottom - b.top;
            if (PopCap < (ULONG)(bw * bh)) {
                if (PopUnder) ExFreePool(PopUnder);
                if (PopOver) ExFreePool(PopOver);
                PopUnder = ExAllocatePoolWithTag(NonPagedPool, bw * bh * 4, 'edaF');
                PopOver = ExAllocatePoolWithTag(NonPagedPool, bw * bh * 4, 'edaF');
                PopCap = PopUnder && PopOver ? bw * bh : 0;
            }
            if (!whole || !PopCap) {                        /* only part of it here: no fading this time */
                DrawMenu(s, PopupItems, PopupCount, PopupRect, PopupHot, SubOpen ? SubParent : -1);
                if (SubOpen) DrawMenu(s, SubItems, SubCount, SubRect, SubHot, -1);
                return;
            }
            for (LONG y = 0; y < bh; y++) memcpy(PopUnder + y * bw, s->Bits + (b.top + y) * s->Stride + b.left, bw * 4);
            DrawMenu(s, PopupItems, PopupCount, PopupRect, PopupHot, SubOpen ? SubParent : -1);
            for (LONG y = 0; y < bh; y++) memcpy(PopOver + y * bw, s->Bits + (b.top + y) * s->Stride + b.left, bw * 4);
            PopImgRect = b;
            PopImgFor = PopupShownAt;
        }
        PopupBlend(s, fb);
    } else DrawMenu(s, PopupItems, PopupCount, PopupRect, PopupHot, SubOpen ? SubParent : -1);
    if (SubOpen) DrawMenu(s, SubItems, SubCount, SubRect, SubHot, -1);
}

/* a frame of the fading menu without drawing what's under it again: FALSE = the usual way */
static BOOLEAN PopupFadeFast(VOID)
{
    RECT b = PopupBounds(), full = { 0, 0, W, H }, x;
    IntersectRect(&b, &b, &full);
    if (SubOpen || PopImgFor != PopupShownAt || memcmp(&PopImgRect, &b, sizeof(b)) || IntersectRect(&x, &Dirty, &b)) return FALSE;
    PopupBlend(Apxw.Back, b);
    PresentRect(b);
    return TRUE;
}

/* the volume slider that pops up from the speaker */
static VOID DrawVolume(PSURFACE s)
{
    RECT v = VolRect(), c, vb = MenuBounds(VolRect());
    if (!VolOpen || !IntersectRect(&c, &s->Clip, &vb)) return;
    for (LONG i = 5; i >= 1; i--)
        GdiRoundRect(s, (RECT){ v.left - i + 2, v.top - i + 3, v.right + i + 2, v.bottom + i + 3 }, i + 4, ARGB(9, 0, 0, 0), ARGB(12, 0, 0, 0));
    GdiGlass(s, Apxw.WallBlur, v, 6, ShColors.MenuGlass, 220);
    RECT pane = InflateRectR(v, -5);
    GdiRoundRect(s, pane, 4, RGB(250, 252, 255), RGB(232, 239, 247));
    GdiRoundFrame(s, pane, 4, ARGB(150, 30, 50, 80));
    CHAR b[16];
    BOOLEAN muted = ShGetMute();
    _snprintf(b, sizeof(b), "%u", ShGetVolume());
    LONG tw = FontMeasure(Apxw.FontUiBold, b);
    FontDraw(s, Apxw.FontUiBold, (v.left + v.right - tw) / 2, v.top + 28, b, muted ? RGB(150, 150, 150) : RGB(20, 30, 44));
    RECT t = VolTrackRect();
    LONG th = t.bottom - t.top;
    LONG ty = t.bottom - th * (LONG)ShGetVolume() / 100;
    GdiRoundRect(s, InflateRectR(t, 1), 3, RGB(190, 196, 204), RGB(225, 228, 232));
    if (!muted) GdiRoundRect(s, (RECT){ t.left, ty, t.right, t.bottom }, 3, ShColors.Accent, ShMix(ShColors.Accent, RGB(255, 255, 255), 60));
    BOOLEAN hot = (Hot.Part == HP_VOLUME && Hot.Element == 1) || DragMode == DRAG_VOLUME;
    RECT thumb = MakeRect(t.left - 8, ty - 6, 22, 12);
    GdiRoundRect(s, thumb, 3, hot ? ShColors.HotTop : RGB(250, 250, 250), hot ? ShColors.SelBottom : RGB(214, 214, 214));
    GdiRoundFrame(s, thumb, 3, hot ? ShColors.SelBorder : RGB(112, 112, 112));
    RECT m = VolMuteRect();
    BOOLEAN mh = Hot.Part == HP_VOLUME && Hot.Element == 2;
    if (mh || muted) ShDrawSelection(s, m, muted, mh);
    ShDrawSpeaker(s, m.left + 8, m.top + 8, RGB(40, 56, 80), muted, 2);
}

static VOID DrawSnapPreview(PSURFACE s)
{
    if (!SnapKind) return;
    RECT r = InflateRectR(SnapPreview, -6), c;
    if (!IntersectRect(&c, &s->Clip, &r)) return;
    GdiGlass(s, Apxw.WallBlur, r, 8, (ShColors.GlassActive & 0xFFFFFF) | 0x50000000, 200);
    GdiRoundRect(s, r, 8, ARGB(40, 255, 255, 255), ARGB(15, 255, 255, 255));
    GdiRoundFrame(s, r, 8, ARGB(160, 255, 255, 255));
}

static VOID DrawWatermark(PSURFACE s)
{
    if (SafeMode) {                              /* like Windows: "Safe Mode" in the corners */
        LONG sw = FontMeasure(Apxw.FontUiBold, "Safe Mode");
        FontDrawGlow(s, Apxw.FontUiBold, W - sw - 12, 22, "Safe Mode", RGB(255, 255, 255), ARGB(160, 0, 0, 0));
        FontDrawGlow(s, Apxw.FontUiBold, 12, ShWorkArea().bottom - 30, "Safe Mode", RGB(255, 255, 255), ARGB(160, 0, 0, 0));
        FontDrawGlow(s, Apxw.FontUiBold, W / 2 - sw / 2, 22, "Safe Mode", RGB(255, 255, 255), ARGB(160, 0, 0, 0));
    }
    if (ShEffectiveEdition() == ED_SERVER) {     /* like Windows Server's corner text */
        PCSTR a = "ApexOS 2003 Server", b = "Milestone " APEX_MILESTONE_STR;
        LONG y = ShWorkArea().bottom - 14;
        FontDrawGlow(s, Apxw.FontUiBold, W - FontMeasure(Apxw.FontUiBold, a) - 14, y - 18, a, RGB(255, 255, 255), ARGB(140, 0, 0, 0));
        FontDrawGlow(s, Apxw.FontUi, W - FontMeasure(Apxw.FontUi, b) - 14, y, b, RGB(235, 240, 248), ARGB(140, 0, 0, 0));
    }
}

/* ------------------------------------------------------------ window animations
   Like Windows 7: a window grows in and fades up when it opens, shrinks and fades when
   it closes, and flies into its taskbar button when minimized (and back out). The
   window is drawn once into a picture with its shadow - over black and over white,
   which gives each pixel's coverage - and the screen without it is kept, so a frame
   is just the saved screen plus the picture scaled, at 60 frames a second. */
typedef struct _ANIM {
    BOOLEAN Active, Captured;
    PSHWINDOW Win;
    int Kind;
    ULONGLONG Start;
    ULONG Ms;
    PULONG Img;                 /* premultiplied ARGB */
    LONG ImgW, ImgH;
    RECT ImgRect;               /* where the picture sits at full size */
    RECT Target;                /* minimize / restore: the taskbar button */
    RECT Last;                  /* what the last frame drew over */
    BOOLEAN Gpu;                /* the host's graphics card draws the frames (svga3d.c) */
    ULONG Frames;
    ULONGLONG LastFrame;        /* when the last frame was drawn */
} ANIM;
static ANIM Anim;
static PSURFACE AnimBack;       /* the screen without the window */
static ULONGLONG FramesUntil;

static RECT AnimExtent(PSHWINDOW w)
{
    RECT e = { w->Rect.left - 14, w->Rect.top - 14, w->Rect.right + 14, w->Rect.bottom + 20 }, full = { 0, 0, W, H };
    IntersectRect(&e, &e, &full);
    return e;
}

static VOID AnimFinish(VOID)
{
    if (!Anim.Active && !Anim.Captured) return;
    BOOLEAN was = Anim.Active;
    if (was) DbgPrint("Shell: animation %d of \"%s\": %u frames in %u ms%s\n", Anim.Kind, Anim.Win ? Anim.Win->Title : "?", Anim.Frames,
                      (ULONG)(KeQueryTickCount() - Anim.Start), Anim.Gpu ? " (GPU)" : "");
    Anim.Active = Anim.Captured = FALSE;
    AnimHide = NULL;
    if (Anim.Img) { ExFreePool(Anim.Img); Anim.Img = NULL; }
    if (was) {
        ShInvalidate(Anim.Last);
        ShInvalidate(Anim.ImgRect);
        if (Anim.Win && IsVisible(Anim.Win)) ShInvalidateWindow(Anim.Win);
    }
}

/* the window's picture, with coverage, from two drawings */
static BOOLEAN AnimCapture(PSHWINDOW w)
{
    if (!ShAnimations || SafeMode || LogonActive || UacBack || FullWin || !Apxw.Scratch) return FALSE;
    AnimFinish();
    RECT e = AnimExtent(w);
    LONG iw = e.right - e.left, ih = e.bottom - e.top;
    if (iw <= 0 || ih <= 0 || (ULONGLONG)iw * ih > 4u * 1024 * 1024) return FALSE;
    PULONG img = ExAllocatePoolWithTag(NonPagedPool, (SIZE_T)iw * ih * 4, 'minA');
    if (!img) return FALSE;
    PSURFACE s = Apxw.Scratch;
    RECT clip = s->Clip;
    for (int pass = 0; pass < 2; pass++) {
        GdiSetClip(s, &e);
        ULONG bg = pass ? RGB(255, 255, 255) : RGB(0, 0, 0);
        for (LONG y = e.top; y < e.bottom; y++) {
            PULONG row = s->Bits + y * s->Stride + e.left;
            for (LONG x = 0; x < iw; x++) row[x] = bg;
        }
        DrawWindow(s, w);
        for (LONG y = 0; y < ih; y++) {
            PULONG row = s->Bits + (y + e.top) * s->Stride + e.left, out = img + y * iw;
            if (!pass) { for (LONG x = 0; x < iw; x++) out[x] = row[x] & 0xFFFFFF; continue; }
            for (LONG x = 0; x < iw; x++) {
                ULONG k = out[x], wt = row[x];
                /* over white minus over black = what shows through */
                LONG through = (LONG)GetG(wt) - (LONG)GetG(k);
                ULONG a = (ULONG)CLAMP(255 - through, 0, 255);
                ULONG r = MIN(GetR(k), a), g = MIN(GetG(k), a), b = MIN(GetB(k), a);
                out[x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
    GdiSetClip(s, &clip);
    Anim.Img = img;
    Anim.ImgW = iw;
    Anim.ImgH = ih;
    Anim.ImgRect = e;
    Anim.Win = w;
    Anim.Captured = TRUE;
    return TRUE;
}

static BOOLEAN AnimStep(VOID);

static VOID AnimStart(PSHWINDOW w, int Kind)
{
    if (Kind == ANIM_OPEN || Kind == ANIM_RESTORE) {
        if (!AnimCapture(w)) return;
        AnimHide = w;                               /* drawn by the animation until it ends */
    }
    if (!Anim.Captured || Anim.Win != w) return;
    if (!AnimBack || AnimBack->Width != W || AnimBack->Height != H) {
        if (AnimBack) GdiFreeSurface(AnimBack);
        AnimBack = GdiCreateSurface(W, H);
        if (!AnimBack) { AnimFinish(); return; }
    }
    /* the screen as it is without the window: only the window's area (and anything still waiting
       to be drawn) needs drawing again; the rest of the back buffer is the screen already. Drawing
       and showing the whole screen first took a good part of the animation's 200 ms (Milestone 34). */
    RECT full = { 0, 0, W, H }, redo = AnimExtent(w);
    if (BackStale) { BackStale = FALSE; redo = full; }
    if (!RectEmpty(&Dirty)) UnionRect(&redo, &Dirty);
    ClearDirty();
    RenderRegion(redo);
    GdiCopySurface(AnimBack, Apxw.Back, full);
    Anim.Kind = Kind;
    Anim.Ms = Kind == ANIM_OPEN ? 200 : Kind == ANIM_CLOSE ? 160 : 230;
    if (ShiftDown) Anim.Ms *= 10;                   /* Shift: slow motion, like Windows Vista's */
    Anim.Target = HasTaskButton(w) && !ShSetupMode ? TaskButtonRect(w) : MakeRect((Anim.ImgRect.left + Anim.ImgRect.right) / 2 - 40, H - 4, 80, 4);
    Anim.Start = KeQueryTickCount();
    Anim.Last = Anim.ImgRect;
    Anim.Frames = 0;
    Anim.Active = TRUE;
    FramesUntil = Anim.Start + Anim.Ms + 100;
    if (Vid3dDesktopActive()) {
        PresentRect(full);                          /* the desktop surface now has the screen without the window */
        Anim.Gpu = Vid3dAnimBegin(Anim.Img, (ULONG)Anim.ImgW, (ULONG)Anim.ImgH);
    }
    if (Anim.Gpu) {
        AnimStep();
    } else {
        AnimStep();                                 /* the first frame, then whatever else changed */
        PresentRect(redo);
    }
}

/* a premultiplied picture, scaled into Dst (bilinear), at Alpha (0..256), within Clip */
static VOID BlendScaled(PSURFACE s, RECT Dst, const ULONG *Img, LONG iw, LONG ih, ULONG Alpha, RECT Clip)
{
    RECT r;
    LONG dw = Dst.right - Dst.left, dh = Dst.bottom - Dst.top;
    if (dw <= 0 || dh <= 0 || !IntersectRect(&r, &Dst, &Clip)) return;
    if (dw == iw && dh == ih) {                     /* not scaled (the Start menu): a plain blend */
        for (LONG y = r.top; y < r.bottom; y++) {
            const ULONG *src = Img + (y - Dst.top) * iw + (r.left - Dst.left);
            PULONG out = s->Bits + y * s->Stride + r.left;
            for (LONG x = 0; x < r.right - r.left; x++) {
                ULONG p = src[x], a = (p >> 24) * Alpha >> 8;
                if (!a) continue;
                ULONG d = out[x], ia = 255 - a;
                ULONG cr = GetR(p) * Alpha >> 8, cg = GetG(p) * Alpha >> 8, cb = GetB(p) * Alpha >> 8;
                out[x] = 0xFF000000 | (MIN(cr + GetR(d) * ia / 255, 255u) << 16) | (MIN(cg + GetG(d) * ia / 255, 255u) << 8) |
                         MIN(cb + GetB(d) * ia / 255, 255u);
            }
        }
        return;
    }
    LONG sxStep = (LONG)(((LONGLONG)iw << 16) / dw), syStep = (LONG)(((LONGLONG)ih << 16) / dh);
    for (LONG y = r.top; y < r.bottom; y++) {
        LONG sy = (y - Dst.top) * syStep + syStep / 2 - 32768;
        if (sy < 0) sy = 0;
        LONG y0 = sy >> 16, fy = (sy >> 8) & 255, y1 = MIN(y0 + 1, ih - 1);
        if (y0 >= ih) { y0 = y1 = ih - 1; fy = 0; }
        const ULONG *r0 = Img + y0 * iw, *r1 = Img + y1 * iw;
        PULONG out = s->Bits + y * s->Stride;
        LONG sx = (r.left - Dst.left) * sxStep + sxStep / 2 - 32768;
        for (LONG x = r.left; x < r.right; x++, sx += sxStep) {
            LONG cx = sx < 0 ? 0 : sx;
            LONG x0 = cx >> 16, fx = (cx >> 8) & 255, x1 = MIN(x0 + 1, iw - 1);
            if (x0 >= iw) { x0 = x1 = iw - 1; fx = 0; }
            ULONG p00 = r0[x0], p01 = r0[x1], p10 = r1[x0], p11 = r1[x1];
            ULONG w00 = (256 - fx) * (256 - fy), w01 = fx * (256 - fy), w10 = (256 - fx) * fy, w11 = fx * fy;
            ULONG a = ((p00 >> 24) * w00 + (p01 >> 24) * w01 + (p10 >> 24) * w10 + (p11 >> 24) * w11) >> 16;
            ULONG cr = (GetR(p00) * w00 + GetR(p01) * w01 + GetR(p10) * w10 + GetR(p11) * w11) >> 16;
            ULONG cg = (GetG(p00) * w00 + GetG(p01) * w01 + GetG(p10) * w10 + GetG(p11) * w11) >> 16;
            ULONG cb = (GetB(p00) * w00 + GetB(p01) * w01 + GetB(p10) * w10 + GetB(p11) * w11) >> 16;
            a = a * Alpha >> 8; cr = cr * Alpha >> 8; cg = cg * Alpha >> 8; cb = cb * Alpha >> 8;
            if (!a) continue;
            ULONG d = out[x], ia = 255 - a;
            out[x] = 0xFF000000 | (MIN(cr + GetR(d) * ia / 255, 255u) << 16) | (MIN(cg + GetG(d) * ia / 255, 255u) << 8) |
                     MIN(cb + GetB(d) * ia / 255, 255u);
        }
    }
}

static LONG Lerp(LONG a, LONG b, LONG t) { return a + (b - a) * t / 4096; }

/* one frame; FALSE when there's no animation */
static BOOLEAN AnimStep(VOID)
{
    if (!Anim.Active) return FALSE;
    ULONGLONG now = KeQueryTickCount();
    /* the desktop thread was busy (a program starting up in the window that's opening): the
       animation waits for it instead of skipping to its end, so it's always seen whole */
    if (Anim.Frames && now - Anim.LastFrame > 33) {
        Anim.Start += now - Anim.LastFrame - 16;
        FramesUntil = Anim.Start + Anim.Ms + 100;
    }
    Anim.LastFrame = now;
    if (now >= Anim.Start + Anim.Ms || AnimBack->Width != W || AnimBack->Height != H) { AnimFinish(); return FALSE; }
    LONG t = (LONG)((now - Anim.Start) * 4096 / Anim.Ms);           /* 0..4096 */
    /* ease out for things arriving, ease in for things leaving */
    LONG eo = 4096 - (LONG)((LONGLONG)(4096 - t) * (4096 - t) / 4096), ei = (LONG)((LONGLONG)t * t / 4096);
    RECT from = Anim.ImgRect, dst;
    ULONG alpha;
    LONG cx = (from.left + from.right) / 2, cy = (from.top + from.bottom) / 2, fw = from.right - from.left, fh = from.bottom - from.top;
    switch (Anim.Kind) {
    case ANIM_OPEN: {
        LONG sc = 3770 + (4096 - 3770) * eo / 4096;                  /* 92% -> 100% */
        LONG w2 = fw * sc / 4096 / 2, h2 = fh * sc / 4096 / 2;
        dst = (RECT){ cx - w2, cy - h2, cx + w2, cy + h2 };
        alpha = (ULONG)(eo * 256 / 4096);
        break;
    }
    case ANIM_CLOSE: {
        LONG sc = 4096 - (4096 - 3770) * ei / 4096;
        LONG w2 = fw * sc / 4096 / 2, h2 = fh * sc / 4096 / 2;
        dst = (RECT){ cx - w2, cy - h2, cx + w2, cy + h2 };
        alpha = (ULONG)((4096 - ei) * 256 / 4096);
        break;
    }
    default: {                                                       /* into or out of the taskbar button */
        LONG p = Anim.Kind == ANIM_MIN ? ei : 4096 - eo;             /* 0 = the window, 4096 = the button */
        RECT b = Anim.Target;
        dst = (RECT){ Lerp(from.left, b.left, p), Lerp(from.top, b.top, p), Lerp(from.right, b.right, p), Lerp(from.bottom, b.bottom, p) };
        alpha = (ULONG)(256 - p * 200 / 4096);
        break;
    }
    }
    RECT region = Anim.Last, full = { 0, 0, W, H };
    UnionRect(&region, &dst);
    if (!IntersectRect(&region, &region, &full)) return TRUE;
    Anim.Frames++;
    if (Anim.Gpu) {
        Vid3dAnimFrame(region.left, region.top, region.right - region.left, region.bottom - region.top,
                        dst.left, dst.top, dst.right, dst.bottom, MIN(alpha, 255u));
        Anim.Last = dst;
        return TRUE;
    }
    GdiCopySurface(Apxw.Back, AnimBack, region);
    BlendScaled(Apxw.Back, dst, Anim.Img, Anim.ImgW, Anim.ImgH, alpha, region);
    PresentRect(region);
    Anim.Last = dst;
    return TRUE;
}

static VOID RenderRegion(RECT r)
{
    PSURFACE s = Apxw.Back;
    RECT full = { 0, 0, W, H };
    if (!IntersectRect(&r, &r, &full)) return;
    GdiSetClip(s, &r);
    if (LogonActive) { LogonPaint(s, W, H); GdiSetClip(s, NULL); return; }
    if (UacBack) { GdiCopySurface(s, UacBack, r); UacPaint(s, W, H); GdiSetClip(s, NULL); return; }
    if (FullWin && IsVisible(FullWin)) { FullWin->Paint(FullWin, s, full); GdiSetClip(s, NULL); return; }
    if (MenuOpen && !ShSetupMode && SmScreen() == SMSCREEN_OPAQUE) {    /* the Start screen hides everything else */
        DrawStartMenu(s);
        DrawPopup(s);
        ShSwitcherPaint(s);
        ShOsdPaint(s);
        ClassPaintOverlay(s);
        GdiSetClip(s, NULL);
        return;
    }
    /* occlusion: when the area lies inside the (opaque) frame of the topmost window that
       touches it, nothing underneath can show, so start compositing at that window. This keeps
       typing in Notepad from redrawing the wallpaper, the glass and every window below. */
    int first = -1;
    for (int i = ZCount - 1; i >= 0 && !Peeking(); i--) {
        PSHWINDOW w = ZOrder[i];
        if (!IsVisible(w) || w == AnimHide) continue;
        RECT ext = { w->Rect.left - 14, w->Rect.top - 14, w->Rect.right + 14, w->Rect.bottom + 20 }, x;
        if (!IntersectRect(&x, &ext, &r)) continue;
        RECT c = InflateRectR(w->Rect, -3);          /* the glass is opaque inside the rounded frame */
        if (r.left >= c.left && r.top >= c.top && r.right <= c.right && r.bottom <= c.bottom) first = i;
        break;
    }
    if (first < 0) {
        first = 0;
        GdiCopySurface(s, Apxw.Wallpaper, r);   /* in Setup, the Setup background */
        if (ShSetupMode && ShSetupBackdrop) ShSetupBackdrop(s, W, H);
        if (!ShSetupMode) {
            DrawWatermark(s);
            DrawDesktopIcons(s);
            ShGadgetsPaint(s);
        }
    }
    for (int i = first; i < ZCount; i++)
        if (IsVisible(ZOrder[i]) && ZOrder[i] != AnimHide) {
            if (Peeking() && ZOrder[i] != PeekWin) DrawGhost(s, ZOrder[i]);
            else DrawWindow(s, ZOrder[i]);
        }
    DrawSnapPreview(s);
    DrawSnapLayouts(s);
    if (!ShSetupMode) {
        DrawTaskbar(s);
        DrawPreview(s);
        DrawStartMenu(s);
        DrawVolume(s);
        RECT f, x;
        if (NetFlyOpen && IntersectRect(&x, &s->Clip, (f = InflateRectR(NetFlyRect(), 8), &f))) NfPaint(s, NetFlyRect());
        if (BatFlyOpen && IntersectRect(&x, &s->Clip, (f = InflateRectR(BatFlyRect(), 8), &f))) PwFlyPaint(s, BatFlyRect());
        ShAcPaint(s);
        DrawBalloon(s);
    }
    DrawPopup(s);
    DrawFileDrag(s);
    ShSwitcherPaint(s);
    ShOsdPaint(s);
    ClassPaintOverlay(s);                       /* "Eyes on your teacher", over everything (Milestone 39) */
    GdiSetClip(s, NULL);
}

BOOLEAN ShGamePresentFull(PSHWINDOW w);

/* the debugger hears about a frame that took long, so a stutter can be traced (a few a minute at most) */
static VOID SlowFrame(PCSTR What, RECT R, ULONGLONG Start)
{
    if (!Start) return;
    static ULONGLONG lastSaid;
    static ULONG quiet;
    ULONGLONG now = KeQueryTickCount(), ms = now - Start;
    if (ms < 60) return;
    if (now - lastSaid < 10000) { quiet++; return; }
    DbgPrint("Shell: slow: %s took %u ms (%dx%d at %d,%d)%s\n", What, (ULONG)ms, R.right - R.left, R.bottom - R.top, R.left, R.top,
             quiet ? " and others" : "");
    lastSaid = now;
    quiet = 0;
}

static VOID Flush(VOID)
{
    if (RectEmpty(&Dirty)) return;
    RECT r = Dirty, parts[DIRTY_MAX];
    int n = DirtyN;
    memcpy(parts, DirtyList, sizeof(parts));
    ClearDirty();
    /* a full-screen game: its frame goes straight to the screen (one pass, not two). The back
       buffer is left behind, so only when nothing reads it: no drawn pointer, no menu or prompt. */
    if (FullWin && IsVisible(FullWin) && !LogonActive && !UacBack && !PopupOpen && (HwCursor || !CursorVisible) &&
        r.left <= 0 && r.top <= 0 && r.right >= W && r.bottom >= H && ShGamePresentFull(FullWin)) {
        BackStale = TRUE;
        return;
    }
    if (BackStale) { BackStale = FALSE; r = (RECT){ 0, 0, W, H }; n = 0; }      /* bring the back buffer up to date */
    ULONGLONG t0 = KeQueryTickCount();
    LONGLONG sum = 0;
    for (int i = 0; i < n; i++) sum += RectArea(parts[i]);
    if (n > 1 && sum * 4 < RectArea(r) * 3) {      /* apart: each on its own */
        for (int i = 0; i < n; i++) RenderRegion(parts[i]);
        for (int i = 0; i < n; i++) PresentRect(parts[i]);
    } else {
        RenderRegion(r);
        PresentRect(r);
    }
    SlowFrame("a frame", r, t0);
}

/* ------------------------------------------------------------ popup menus */
static RECT LayoutMenu(const SH_MENU_ITEM *Items, ULONG Count, LONG X, LONG Y, LONG FlipX)
{
    LONG w = 150, h = 6;
    for (ULONG i = 0; i < Count; i++) {
        if (Items[i].Text) {
            CHAR label[96];
            strncpy(label, Items[i].Text, sizeof(label) - 1);
            label[sizeof(label) - 1] = 0;
            PCHAR tab = strchr(label, '\t');
            LONG extra = Items[i].Sub ? 24 : 0;
            if (tab) { *tab = 0; extra = FontMeasure(Apxw.FontUi, tab + 1) + 40; }
            w = MAX(w, FontMeasure(Items[i].Bold ? Apxw.FontUiBold : Apxw.FontUi, label) + extra + 64);
            h += POPUP_ROW;
        }
        else h += POPUP_SEP;
    }
    if (X + w > W - 2) X = FlipX ? FlipX - w : W - w - 2;
    LONG bottom = ShTaskbar.Top || ShTaskbar.AutoHide ? H : H - TbH();
    if (Y + h > bottom) Y = MAX(0, FlipX ? bottom - h : Y - h);
    return MakeRect(X, Y, w, h);
}

static VOID CloseSub(VOID)
{
    if (!SubOpen) return;
    SubOpen = FALSE;
    SubParent = SubHot = -1;
    ShInvalidate(MenuBounds(SubRect));
    ShInvalidate(PopupRect);
}

static VOID OpenSub(int Index)
{
    if (SubOpen && SubParent == Index) return;
    CloseSub();
    if (Index < 0 || (ULONG)Index >= PopupCount || !PopupItems[Index].Sub || PopupItems[Index].Disabled) return;
    SubCount = MIN(PopupItems[Index].SubCount, (ULONG)MAX_POPUP);
    memcpy(SubItems, PopupItems[Index].Sub, SubCount * sizeof(SH_MENU_ITEM));
    LONG y = PopupRect.top + 3;
    for (int i = 0; i < Index; i++) y += PopupItems[i].Text ? POPUP_ROW : POPUP_SEP;
    SubRect = LayoutMenu(SubItems, SubCount, PopupRect.right - 3, y - 3, PopupRect.left + 3);
    SubOpen = TRUE;
    SubParent = Index;
    SubHot = -1;
    ShInvalidate(MenuBounds(SubRect));
    ShInvalidate(PopupRect);
}

VOID ShShowPopupMenu(PSHWINDOW Owner, const SH_MENU_ITEM *Items, ULONG Count, LONG X, LONG Y)
{
    if (PopupOpen) { CloseSub(); ShInvalidate(PopupBounds()); }
    PopupCount = MIN(Count, (ULONG)MAX_POPUP);
    memcpy(PopupItems, Items, PopupCount * sizeof(SH_MENU_ITEM));
    PopupOwner = Owner;
    PopupRect = LayoutMenu(PopupItems, PopupCount, X, Y, 0);
    PopupOpen = TRUE;
    PopupHot = -1;
    PopupShownAt = 0;                         /* ApexOS 2003: menus just appear (no fades) */
    ShInvalidate(PopupBounds());
    ShPlaySound(SND_MENU);
}

static VOID ClosePopup(VOID)
{
    if (!PopupOpen) return;
    CloseSub();
    PopupOpen = FALSE;
    ShInvalidate(PopupBounds());
}

BOOLEAN ShPopupMenuOpen(VOID) { return PopupOpen; }
VOID ShClosePopupMenu(VOID) { ClosePopup(); }

static VOID DesktopCommand(int Cmd);

static VOID InvokeItem(const SH_MENU_ITEM *It)
{
    int cmd = It->Command;
    PSHWINDOW owner = PopupOwner;
    ClosePopup();
    if (owner && owner->MenuCommand) owner->MenuCommand(owner, cmd);
    else if (!owner) DesktopCommand(cmd);
}

static VOID PopupInvoke(int Index)
{
    if (Index < 0 || (ULONG)Index >= PopupCount) return;
    if (PopupItems[Index].Sub) { OpenSub(Index); return; }
    InvokeItem(&PopupItems[Index]);
}

static VOID SubInvoke(int Index)
{
    if (Index < 0 || (ULONG)Index >= SubCount) return;
    SH_MENU_ITEM it = SubItems[Index];
    InvokeItem(&it);
}

/* ------------------------------------------------------------ actions */
static VOID ToggleMenu(BOOLEAN Open)
{
    if (MenuOpen == Open) return;
    MenuOpen = Open;
    if (Open) { SmOpened(); MenuOpenedAt = KeQueryTickCount(); MenuSlowMo = ShiftDown ? 10 : 1; }
    ShInvalidate(Open ? MenuAnimArea() : InflateRectR(MenuRect(), 12));
    ShInvalidate(OrbRect());
}

/* the desktop fades into the shutdown screen of the chosen era (Milestone 27), whose spinner
   then turns for Ms milliseconds */
static VOID FullScreenMessage(BOOLEAN Restart, ULONG Ms)
{
    CursorVisible = FALSE;
    HwCursorSync();
    ULONG style = ShEffectiveExitStyle();
    DbgPrint("Shell: %s screen: %s\n", Restart ? "restart" : "shutdown", ShExitStyleNames[style]);
    PSURFACE s = Apxw.Back, fade = GdiCreateSurface(W, H), screen = GdiCreateSurface(W, H);
    if (fade && screen) {
        GdiCopySurface(Apxw.Scratch, Apxw.Back, MakeRect(0, 0, W, H));
        LogonPaintExit(screen, W, H, style, Restart);
        ULONG step = 256;                                     /* ApexOS 2003: no fade (the Turn Off box's grey is the only one) */
        for (ULONG t = step; t < 256; t += step) {
            GdiCrossfade(fade, Apxw.Scratch, screen, t);
            ApxwPresent(fade, MakeRect(0, 0, W, H));
            KeSleepMs(16);
        }
    }
    LogonPaintExit(s, W, H, style, Restart);
    ApxwPresent(s, MakeRect(0, 0, W, H));
    RECT spin = LogonExitSpinnerRect(W, H, style);
    for (ULONG elapsed = 0; elapsed < Ms; elapsed += 40) {
        if (spin.right > spin.left) {
            LogonPaintExit(s, W, H, style, Restart);
            ApxwPresent(s, spin);
        }
        KeSleepMs(40);
    }
    if (fade) GdiFreeSurface(fade);
    if (screen) GdiFreeSurface(screen);
}

/* Personalize's Preview of a boot screen (Milestone 39): five seconds of it, then back to the desktop */
VOID ShPreviewBootScreen(ULONG Style)
{
    BOOLEAN cur = CursorVisible;
    CursorVisible = FALSE;
    HwCursorSync();
    ApxwPreviewSplash(Style, 5000);
    CursorVisible = cur;
    HwCursorSync();
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* SCREENS LOGIN PREVIEW (Milestone 39): a login screen for five seconds. With no accounts yet (the
   disc), two examples stand in while it shows. */
VOID ShPreviewLoginScreen(ULONG Style)
{
    BOOLEAN cur = CursorVisible, fake = ShAccountCount == 0;
    CursorVisible = FALSE;
    HwCursorSync();
    if (fake) {
        memset(ShAccounts, 0, 2 * sizeof(SH_ACCOUNT));
        strcpy(ShAccounts[0].Name, "ApexOS 2003"); ShAccounts[0].Admin = TRUE; strcpy(ShAccounts[0].Hash, "example"); ShAccounts[0].Picture = 1;
        strcpy(ShAccounts[1].Name, "Guest"); ShAccounts[1].Picture = 3;
        ShAccountCount = 2;
    }
    LogonPaintPreview(Apxw.Back, W, H, FALSE, Style);
    ApxwPresent(Apxw.Back, MakeRect(0, 0, W, H));
    KeSleepMs(5000);
    if (fake) { ShAccountCount = 0; memset(ShAccounts, 0, 2 * sizeof(SH_ACCOUNT)); }
    CursorVisible = cur;
    HwCursorSync();
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* Personalize's Preview: the screen for three seconds, then back to the desktop */
VOID ShPreviewExitScreen(ULONG Style, BOOLEAN Restart)
{
    ULONG saved = ShExitStyle;
    ShExitStyle = Style;
    BOOLEAN cur = CursorVisible;
    FullScreenMessage(Restart, 3000);
    ShExitStyle = saved;
    CursorVisible = cur;
    HwCursorSync();
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* like Windows asking apps to close: an app with unsaved work can say "not yet" */
static BOOLEAN CloseAllForExit(VOID)
{
    for (int i = 0; i < WinCount; i++) {
        PSHWINDOW w = Windows[i];
        if (w->Open && w->QueryClose && !w->QueryClose(w)) return FALSE;
    }
    FlushSettings();
    return TRUE;
}

/* the "Exit ApexOS" sound plays over the shutdown screen, which waits for it to finish */
static ULONG ExitSound(ULONG Minimum)
{
    ShSetMute(ShGetMute());                     /* make sure the volume is applied */
    ShPlaySound(SND_SHUTDOWN);
    ULONG ms = ShSoundLengthMs(SND_SHUTDOWN);
    return MAX(Minimum, MIN(ms + 300, 6000u));
}

static VOID DoRestart(VOID)
{
    if (!CloseAllForExit()) return;
    FullScreenMessage(TRUE, ExitSound(1400));
    IoShutdownSystem();                         /* the volumes marked clean (Milestone 38) */
    HalReturnToFirmware(HalRebootRoutine);
}

static VOID DoShutdown(VOID)
{
    if (!CloseAllForExit()) return;
    FullScreenMessage(FALSE, ExitSound(1600));
    IoShutdownSystem();
    _disable();
    HalpAcpiPowerOff();
    _enable();
    PSURFACE s = Apxw.Back;
    GdiFillRect(s, MakeRect(0, 0, W, H), RGB(0, 0, 0));
    PCSTR msg = "It's now safe to turn off your computer.";
    LONG w = FontMeasure(Apxw.FontDisplay, msg);
    FontDraw(s, Apxw.FontDisplay, W / 2 - w / 2, H / 2, msg, RGB(255, 160, 40));
    ApxwPresent(s, MakeRect(0, 0, W, H));
    for (;;) KeSleepMs(1000000);
}

static VOID BeginLogon(ULONG Mode);
static VOID LogOff(VOID);
VOID ShPowerCommand(int Cmd)
{
    ToggleMenu(FALSE);
    if (Cmd == SM_CMD_RESTART) DoRestart();
    else if (Cmd == SM_CMD_SHUTDOWN) DoShutdown();
    else if (!ShAccountsAvailable()) ShDing();
    else if (Cmd == SM_CMD_LOCK) BeginLogon(LOGON_LOCKED);
    else if (Cmd == SM_CMD_SWITCH) BeginLogon(LOGON_SWITCH);
    else if (Cmd == SM_CMD_LOGOFF) LogOff();
}

VOID ShExitWindows(BOOLEAN Restart) { if (Restart) DoRestart(); else DoShutdown(); }

static VOID ShowDesktop(VOID)
{
    if (PeekCount) {                             /* second click: bring them back */
        int n = PeekCount;
        PeekCount = 0;
        for (int i = 0; i < n; i++) {
            if (!PeekHidden[i]->Open) continue;
            PeekHidden[i]->Minimized = FALSE;
            ShInvalidateWindow(PeekHidden[i]);
        }
    } else {
        for (int i = 0; i < ZCount; i++)         /* bottom to top, so restoring keeps the order */
            if (IsVisible(ZOrder[i]) && !ZOrder[i]->Dialog) {
                if (!PeekCount) ShPlaySound(SND_MINIMIZE);
                PeekHidden[PeekCount++] = ZOrder[i];
                ZOrder[i]->Minimized = TRUE;
                ShInvalidateWindow(ZOrder[i]);
            }
    }
    InvalidateTaskbar();
}

/* ------------------------------------------------------------ the desktop folder */
static int CompareDesk(DESK_ITEM *a, DESK_ITEM *b)
{
    if (a->Kind != b->Kind) return a->Kind - b->Kind;          /* Computer and Setup first */
    BOOLEAN da = (a->Attr & FILE_ATTRIBUTE_DIRECTORY) != 0, db = (b->Attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if (da != db) return da ? -1 : 1;                          /* then folders, like Windows */
    switch (ShSettings.DeskSort) {
    case 1: if (a->Size != b->Size) return a->Size < b->Size ? -1 : 1; break;
    case 2: {
        PCWSTR ea = L"", eb = L"";
        for (PCWSTR p = a->Name; *p; p++) if (*p == '.') ea = p;
        for (PCWSTR p = b->Name; *p; p++) if (*p == '.') eb = p;
        int c = _wcsicmp(ea, eb);
        if (c) return c;
        break;
    }
    case 3: if (a->Mtime.QuadPart != b->Mtime.QuadPart) return a->Mtime.QuadPart > b->Mtime.QuadPart ? -1 : 1; break;
    default: break;
    }
    return _wcsicmp(a->Name, b->Name);
}

static VOID InvalidateDesktop(VOID)
{
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* ------------------------------------------------------------ where the icons are */
static BOOLEAN LayoutPath(PWCHAR Out, ULONG Chars)
{
    WCHAR prof[260];
    if (!ShGetUserFolder(NULL, prof, ARRAYSIZE(prof), FALSE)) return FALSE;
    ShJoinPath(Out, Chars, prof, L"DesktopLayout.ini");
    return Out[0] != 0;
}

/* the key an icon is remembered by: its file name, or "::Computer" for the ones that aren't files */
static VOID DeskKey(DESK_ITEM *d, PWCHAR Out, ULONG Chars)
{
    if (d->Kind == DK_ITEM) wcsncpy(Out, d->Name, Chars - 1);
    else _snwprintf(Out, Chars, L"::%s", d->Name);
    Out[Chars - 1] = 0;
}

static VOID SaveDeskLayout(VOID)
{
    WCHAR path[260];
    if (ShSettings.DeskAutoArrange || !LayoutPath(path, ARRAYSIZE(path))) return;
    ULONG cap = (ULONG)DeskCount * 220 + 64, n = 0;
    PCHAR b = ExAllocatePoolWithTag(NonPagedPool, cap, 'kseD');
    if (!b) return;
    n += (ULONG)_snprintf(b + n, cap - n, "; where the desktop's icons are: column,row,name\r\n");
    for (int i = 0; i < DeskCount; i++) {
        WCHAR k[140];
        CHAR u[200];
        DeskKey(&Desk[i], k, ARRAYSIZE(k));
        ShUtf16ToUtf8(u, sizeof(u), k, (ULONG)wcslen(k));
        n += (ULONG)_snprintf(b + n, cap - n, "%d,%d,%s\r\n", Desk[i].Col, Desk[i].Row, u);
    }
    IoWriteWholeFile(path, b, n);
    ExFreePool(b);
}

static ULONG Utf8ToWide(PWCHAR Out, ULONG Max, PCSTR In)
{
    ULONG n = 0;
    while (*In && n + 1 < Max) {
        UCHAR c = (UCHAR)*In++;
        ULONG cp = c;
        if ((c & 0xE0) == 0xC0 && *In) cp = ((c & 0x1Fu) << 6) | ((UCHAR)*In++ & 0x3F);
        else if ((c & 0xF0) == 0xE0 && In[0] && In[1]) { cp = ((c & 0x0Fu) << 12) | (((UCHAR)In[0] & 0x3Fu) << 6) | ((UCHAR)In[1] & 0x3F); In += 2; }
        Out[n++] = (WCHAR)cp;
    }
    Out[n] = 0;
    return n;
}

/* a cell nothing is in, nearest to (Col, Row) (Occ: cols x rows, TRUE = taken) */
static BOOLEAN NearestFree(PBOOLEAN Occ, LONG Cols, LONG Rows, LONG Col, LONG Row, PLONG OutCol, PLONG OutRow)
{
    Col = CLAMP(Col, 0, Cols - 1);
    Row = CLAMP(Row, 0, Rows - 1);
    for (LONG d = 0; d < Cols + Rows; d++) {
        /* the ring at distance d: down the column first, like Windows */
        for (LONG dc = -d; dc <= d; dc++)
            for (LONG dr = -d; dr <= d; dr++) {
                if (MAX(dc < 0 ? -dc : dc, dr < 0 ? -dr : dr) != d) continue;
                LONG c = Col + dc, r = Row + dr;
                if (c < 0 || r < 0 || c >= Cols || r >= Rows || Occ[c * Rows + r]) continue;
                *OutCol = c; *OutRow = r;
                return TRUE;
            }
    }
    return FALSE;
}

static BOOLEAN FirstFree(PBOOLEAN Occ, LONG Cols, LONG Rows, PLONG OutCol, PLONG OutRow)
{
    for (LONG c = 0; c < Cols; c++)
        for (LONG r = 0; r < Rows; r++)
            if (!Occ[c * Rows + r]) { *OutCol = c; *OutRow = r; return TRUE; }
    return FALSE;
}

/* every icon gets a cell: where it was, where DesktopLayout.ini says, where something was just
   dropped, or the first free one */
static VOID LayoutDesktop(VOID)
{
    LONG cols = DeskCols(), rows = DeskRows();
    PBOOLEAN occ = ExAllocatePoolZero(NonPagedPool, (SIZE_T)cols * rows, 'kseD');
    if (!occ) return;
    BOOLEAN placed[MAX_DESK] = { 0 }, changed = FALSE;
    if (ShSettings.DeskAutoArrange || DeskResort) {
        for (int i = 0; i < DeskCount; i++) { Desk[i].Col = i / rows; Desk[i].Row = i % rows; }
        if (DeskResort && !ShSettings.DeskAutoArrange) SaveDeskLayout();
        DeskResort = FALSE;
        ExFreePool(occ);
        return;
    }
    BOOLEAN samePlace = !wcscmp(OldDeskPath, DeskPath);
    /* 1. where they were a moment ago */
    for (int i = 0; samePlace && i < DeskCount; i++)
        for (int k = 0; k < OldDeskCount; k++)
            if (OldDesk[k].Kind == Desk[i].Kind && !wcscmp(OldDesk[k].Name, Desk[i].Name)) {
                LONG c = OldDesk[k].Col, r = OldDesk[k].Row;
                if (c >= 0 && r >= 0 && c < cols && r < rows && !occ[c * rows + r]) {
                    Desk[i].Col = c; Desk[i].Row = r; occ[c * rows + r] = TRUE; placed[i] = TRUE;
                }
                break;
            }
    /* 2. the file */
    WCHAR path[260];
    PCHAR data;
    ULONG size;
    if (LayoutPath(path, ARRAYSIZE(path)) && NT_SUCCESS(IoReadWholeFile(path, (PVOID *)&data, &size))) {
        PCHAR text = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'kseD');
        if (text) {
            memcpy(text, data, size);
            text[size] = 0;
            for (PCHAR line = text; line && *line; ) {
                PCHAR next = strchr(line, '\n');
                if (next) *next++ = 0;
                ULONG l = (ULONG)strlen(line);
                if (l && line[l - 1] == '\r') line[l - 1] = 0;
                LONG c = 0, r = 0;
                PCHAR q = line;
                while (*q >= '0' && *q <= '9') c = c * 10 + (*q++ - '0');
                if (*q == ',') {
                    q++;
                    while (*q >= '0' && *q <= '9') r = r * 10 + (*q++ - '0');
                    if (*q == ',') {
                        WCHAR name[140];
                        Utf8ToWide(name, ARRAYSIZE(name), q + 1);
                        for (int i = 0; i < DeskCount; i++) {
                            if (placed[i]) continue;
                            WCHAR k[140];
                            DeskKey(&Desk[i], k, ARRAYSIZE(k));
                            if (wcscmp(k, name)) continue;
                            if (c < cols && r < rows && !occ[c * rows + r]) { Desk[i].Col = c; Desk[i].Row = r; occ[c * rows + r] = TRUE; placed[i] = TRUE; }
                            break;
                        }
                    }
                }
                line = next;
            }
            ExFreePool(text);
        }
        ExFreePool(data);
    }
    /* 3. the rest: near where something was dropped, else the first free cell */
    BOOLEAN dropped = DeskPlace.Until && ShTicks() < DeskPlace.Until;
    LONG dc = 0, dr = 0;
    if (dropped) DeskCellAt(DeskPlace.X, DeskPlace.Y, &dc, &dr);
    for (int i = 0; i < DeskCount; i++) {
        if (placed[i]) continue;
        LONG c, r;
        BOOLEAN ok = dropped && Desk[i].Kind == DK_ITEM ? NearestFree(occ, cols, rows, dc, dr, &c, &r) : FirstFree(occ, cols, rows, &c, &r);
        if (!ok) { c = cols - 1; r = rows - 1; }
        Desk[i].Col = c; Desk[i].Row = r;
        occ[c * rows + r] = TRUE;
        changed = TRUE;
    }
    if (changed) SaveDeskLayout();
    ExFreePool(occ);
}

static VOID ReloadDesktop(VOID)
{
    if (!Desk) return;
    /* what was there, to keep places and the selection */
    if (OldDesk) { memcpy(OldDesk, Desk, sizeof(DESK_ITEM) * DeskCount); OldDeskCount = DeskCount; }
    wcscpy(OldDeskPath, DeskPathOk ? DeskPath : L"");
    WCHAR focus[128] = L"";
    if (IconSelected >= 0 && IconSelected < DeskCount) wcscpy(focus, Desk[IconSelected].Name);
    DeskCount = 0;
    memset(Desk, 0, sizeof(DESK_ITEM) * 5);
    if (ShSettings.DeskIcons & DESKICON_COMPUTER) {
        Desk[DeskCount].Kind = DK_COMPUTER;
        wcscpy(Desk[DeskCount].Name, L"My Computer");
        strcpy(Desk[DeskCount++].Utf8, "My Computer");
    }
    WCHAR home[260];
    if ((ShSettings.DeskIcons & DESKICON_USER) && ShGetUserFolder(NULL, home, ARRAYSIZE(home), FALSE)) {
        /* the user's own folder, under their name, as Windows shows it */
        PCSTR who = ShCurrentAccount >= 0 && ShCurrentAccount < (int)ShAccountCount ? ShAccounts[ShCurrentAccount].Name : "User";
        Desk[DeskCount].Kind = DK_USER;
        Utf8ToWide(Desk[DeskCount].Name, ARRAYSIZE(Desk[DeskCount].Name), who);
        strncpy(Desk[DeskCount++].Utf8, who, sizeof(Desk[0].Utf8) - 1);
    }
    if (ShSettings.DeskIcons & DESKICON_EXPLORER) {
        Desk[DeskCount].Kind = DK_EXPLORER;
        wcscpy(Desk[DeskCount].Name, L"File Explorer");
        strcpy(Desk[DeskCount++].Utf8, "File Explorer");
    }
    if ((ShSettings.DeskIcons & DESKICON_GARBAGE) && !KeHasBootOption("/NODISK")) {
        Desk[DeskCount].Kind = DK_GARBAGE;
        wcscpy(Desk[DeskCount].Name, L"Garbage Bin");
        strcpy(Desk[DeskCount++].Utf8, "Garbage Bin");
    }
    if (FromDisc) {
        Desk[DeskCount].Kind = DK_SETUP;
        wcscpy(Desk[DeskCount].Name, L"Install ApexOS 2003");
        strcpy(Desk[DeskCount++].Utf8, "Install ApexOS 2003");
    }
    DeskPathOk = ShGetDesktopPath(DeskPath, ARRAYSIZE(DeskPath), FALSE);
    if (!DeskPathOk) DeskPath[0] = 0;
    ShShortcutsChanged();
    HANDLE h;
    if (DeskPathOk && NT_SUCCESS(ZwOpenFile(&h, DeskPath, FILE_DIRECTORY_FILE))) {
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'kseD');
        BOOLEAN restart = TRUE;
        ULONG got;
        while (buf && DeskCount < MAX_DESK && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
            restart = FALSE;
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            for (;;) {
                if (DeskCount >= MAX_DESK) break;
                DESK_ITEM *e = &Desk[DeskCount++];
                memset(e, 0, sizeof(*e));
                ULONG n = MIN(d->FileNameLength / 2, (ULONG)ARRAYSIZE(e->Name) - 1);
                memcpy(e->Name, d->FileName, n * 2);
                e->Name[n] = 0;
                e->Shortcut = ShIsShortcutName(e->Name);
                ShUtf16ToUtf8(e->Utf8, sizeof(e->Utf8), e->Name, e->Shortcut ? n - 4 : n);   /* shortcuts without .lnk */
                e->Kind = DK_ITEM;
                e->Attr = d->FileAttributes;
                e->Size = d->EndOfFile.QuadPart;
                e->Mtime = d->LastWriteTime;
                if (!d->NextEntryOffset) break;
                d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
            }
        }
        if (buf) ExFreePool(buf);
        ZwClose(h);
    }
    for (int i = 1; i < DeskCount; i++) {                    /* insertion sort: lists are small */
        DESK_ITEM tmp = Desk[i];
        int j = i - 1;
        while (j >= 0 && CompareDesk(&Desk[j], &tmp) > 0) { Desk[j + 1] = Desk[j]; j--; }
        Desk[j + 1] = tmp;
    }
    /* the selection carries over by name */
    IconSelected = -1;
    BOOLEAN samePlace = !wcscmp(OldDeskPath, DeskPath);
    for (int i = 0; i < DeskCount; i++) {
        if (!wcscmp(Desk[i].Name, focus)) IconSelected = i;
        for (int k = 0; samePlace && k < OldDeskCount; k++)
            if (OldDesk[k].Sel && OldDesk[k].Kind == Desk[i].Kind && !wcscmp(OldDesk[k].Name, Desk[i].Name)) Desk[i].Sel = TRUE;
    }
    LayoutDesktop();
    InvalidateDesktop();
}

/* the selection */
static VOID DeskSelectNone(VOID) { for (int i = 0; i < DeskCount; i++) Desk[i].Sel = FALSE; }
static VOID DeskSelectOnly(int i) { DeskSelectNone(); if (i >= 0 && i < DeskCount) Desk[i].Sel = TRUE; IconSelected = i; }
static int DeskSelCount(VOID) { int n = 0; for (int i = 0; i < DeskCount; i++) if (Desk[i].Sel) n++; return n; }

/* the selected files and folders (not Computer and the like) */
static ULONG DeskSelectedPaths(WCHAR (*Buf)[260], PCWSTR *Ptrs, ULONG Max)
{
    ULONG n = 0;
    for (int i = 0; i < DeskCount && n < Max; i++)
        if (Desk[i].Sel && DeskItemPath(i, Buf[n], 260)) { Ptrs[n] = Buf[n]; n++; }
    return n;
}

/* "Try ApexOS without installing": from the Setup environment to the desktop */
SH_BACKDROP_FN ShSetupBackdrop;
BOOLEAN ShSetup16 = TRUE;
static BOOLEAN SavedAnimations = FALSE, InSetupLook;
static ULONG SavedTheme;
/* ApexOS 2003: the disc's Setup in 16 colours with nothing animated (Windows 2000's); the GUI Setup and the
   OOBE from the hard disk in full colour. Setup's wizard stays in Classic Y2K either way. */
static VOID SetupLook(BOOLEAN On, BOOLEAN Colors16)
{
    if (On) {
        if (!InSetupLook) { SavedAnimations = ShAnimations; SavedTheme = ShSettings.Theme; }
        InSetupLook = TRUE;
        ShSetupMode = TRUE;                     /* (before the boot screen's end looks: it keeps the 16 colours) */
        ShSetup16 = Colors16;
        if (Colors16) { ShDepthOverride = 16; ShAnimations = FALSE; } else ShDepthOverride = 0;
        ShSettings.Theme = SH_CLASSIC_THEME;
        ShComputeColors();
        return;
    }
    if (!InSetupLook) return;
    InSetupLook = FALSE;
    ShSetup16 = FALSE;
    ShDepthOverride = 0;
    ShAnimations = SavedAnimations;
    ShSettings.Theme = SavedTheme;
    ShComputeColors();
}

VOID ShLeaveSetupMode(VOID)
{
    if (!ShSetupMode) return;
    ShSetupMode = FALSE;
    SetupLook(FALSE, FALSE);
    DbgPrint("Shell: the desktop in %u colours (override %u)\n", ShColorDepth, ShDepthOverride);
    /* the disc's edition may not have Setup's Fluent (Server, Embedded: Classic) */
    if (!ShThemeAllowed(ShSettings.Theme)) ShApplyTheme(ShFirstAllowedTheme(ShEffectiveEdition()), FALSE);
    ShApplyAppearance(TRUE);                     /* the real wallpaper */
    ReloadDesktop();
    ShInvalidate(MakeRect(0, 0, W, H));
    ShRunStartupFolders();                       /* "Try ApexOS" reaches the desktop too: the Startup folders (Milestone 38) */
}

static VOID SelectDeskByName(PCWSTR Name)
{
    for (int i = 0; i < DeskCount; i++) if (Desk[i].Kind == DK_ITEM && !_wcsicmp(Desk[i].Name, Name)) DeskSelectOnly(i);
    InvalidateDesktop();
}

VOID ShDesktopSelect(PCWSTR Name) { SelectDeskByName(Name); }

VOID W32OnDesktopAsync(VOID (*Fn)(PVOID), PVOID Ctx);
VOID ShRunOnDesktop(VOID (*Fn)(PVOID), PVOID Ctx) { W32OnDesktopAsync(Fn, Ctx); }

VOID ShFilesChanged(VOID)
{
    ExplorerRefresh();
    ReloadDesktop();
}

VOID ShVolumeChanged(VOID)
{
    ShInvalidate(SpeakerRect());
    if (VolOpen) ShInvalidate(VolRect());
    if (SoundsWindow.Open) ShInvalidateWindow(&SoundsWindow);
}

static VOID ToggleVolume(BOOLEAN Open)
{
    if (VolOpen == Open) return;
    VolOpen = Open;
    ShInvalidate(MenuBounds(VolRect()));
    ShInvalidate(SpeakerRect());
}

static VOID SetVolumeFromY(LONG y)
{
    RECT t = VolTrackRect();
    LONG v = (t.bottom - y) * 100 / MAX(1, t.bottom - t.top);
    v = CLAMP(v, 0, 100);
    if ((ULONG)v != ShGetVolume() || ShGetMute()) {
        if (ShGetMute()) ShSetMute(FALSE);
        ShSetVolume((ULONG)v);
        ShVolumeChanged();
    }
}

static BOOLEAN CDriveReady(VOID)
{
    HANDLE h;
    if (KeHasBootOption("/NODISK") || !NT_SUCCESS(ZwOpenFile(&h, L"C:\\", FILE_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static VOID OpenDeskItem(int i)
{
    if (i < 0 || i >= DeskCount) return;
    if (Desk[i].Kind == DK_COMPUTER) { ExplorerOpenNew(); return; }
    if (Desk[i].Kind == DK_USER) {
        WCHAR home[260];
        if (ShGetUserFolder(NULL, home, ARRAYSIZE(home), TRUE)) ExplorerOpenFolder(home);
        return;
    }
    if (Desk[i].Kind == DK_EXPLORER) { ShLaunch("fileexplorer.exe"); return; }
    if (Desk[i].Kind == DK_SETUP) { ShOpenWindow(&SetupWindow); return; }
    if (Desk[i].Kind == DK_GARBAGE) { ShOpenWindow(&GarbageWindow); return; }
    WCHAR p[260];
    if (DeskItemPath(i, p, ARRAYSIZE(p))) ShOpenPath(NULL, p);
}

static VOID DesktopNewItem(BOOLEAN Folder)
{
    WCHAR dir[260], name[64];
    if (!ShGetDesktopPath(dir, ARRAYSIZE(dir), TRUE)) {
        ShErrorBox(NULL, "ApexOS 2003", KeHasBootOption("/NODISK") ? "The desktop folder isn't available: disk drivers are off in this boot mode."
                   : "The desktop folder isn't available. Set up drive C: in Computer first.");
        return;
    }
    if (!ShCreateNewItem(dir, Folder, name, ARRAYSIZE(name))) return;
    ReloadDesktop();
    SelectDeskByName(name);
    DesktopFocused = TRUE;
    WCHAR full[260];
    ShJoinPath(full, ARRAYSIZE(full), dir, name);
    ShRenamePrompt(NULL, full);
}

static VOID DesktopPaste(VOID)
{
    WCHAR dir[260];
    if (!ShFileClipboardHas()) return;
    if (!ShGetDesktopPath(dir, ARRAYSIZE(dir), TRUE)) { ShDing(); return; }
    ShPasteFiles(dir);
}


/* Alt+F4 on the desktop, like Windows */
extern SHWINDOW MsgBoxWindow;
static BOOLEAN MsgBoxOpen(VOID) { return MsgBoxWindow.Open; }


static VOID DesktopCommand(int Cmd)
{
    WCHAR p[260];
    BOOLEAN item = DeskItemPath(IconSelected, p, ARRAYSIZE(p));
    static WCHAR selBuf[FO_MAX_ITEMS][260];
    PCWSTR sel[FO_MAX_ITEMS];
    ULONG nsel = DeskSelectedPaths(selBuf, sel, FO_MAX_ITEMS);
    switch (Cmd) {
    case DESK_PERSONALIZE: DisplayOpenAt(0); break;          /* Apex99: Properties, Apex97's Display Properties */
    case DESK_GADGET: case DESK_GADGET + 1: case DESK_GADGET + 2: case DESK_GADGET + 3: ShGadgetToggle(Cmd - DESK_GADGET); break;
    case DESK_SOUNDS: ShOpenWindow(&SoundsWindow); break;
    case DESK_REFRESH: ReloadDesktop(); ShInvalidate(MakeRect(0, 0, W, H)); break;
    case DESK_VIEW_SMALL: case DESK_VIEW_MEDIUM: case DESK_VIEW_LARGE:
        ShSettings.DeskIconSize = (ULONG)(Cmd - DESK_VIEW_SMALL);
        ShSettings.DeskHideIcons = FALSE;
        ShSaveSettings();
        InvalidateDesktop();
        break;
    case DESK_DESKICON: case DESK_DESKICON + 1: case DESK_DESKICON + 2: case DESK_DESKICON_LAST:
        ShSetDesktopIcons(ShSettings.DeskIcons ^ (1u << (Cmd - DESK_DESKICON)));
        break;
    case DESK_SHOWICONS:
        ShSettings.DeskHideIcons = !ShSettings.DeskHideIcons;
        DeskSelectOnly(-1);
        ShSaveSettings();
        InvalidateDesktop();
        break;
    case DESK_SORT_NAME: case DESK_SORT_SIZE: case DESK_SORT_TYPE: case DESK_SORT_DATE:
        ShSettings.DeskSort = (ULONG)(Cmd - DESK_SORT_NAME);
        ShSaveSettings();
        DeskResort = TRUE;                       /* like Windows: sorting lines them all up again */
        ReloadDesktop();
        break;
    case DESK_PASTE: DesktopPaste(); break;
    case DESK_NEWFOLDER: DesktopNewItem(TRUE); break;
    case DESK_NEWTEXT: DesktopNewItem(FALSE); break;
    case DESK_OPEN: OpenDeskItem(IconSelected); break;
    case DESK_OPENNOTEPAD: if (item) NotepadOpenFile(p); break;
    case DESK_CUT: case DESK_COPY:
        if (nsel) { ShFileClipboardSet(sel, nsel, Cmd == DESK_CUT); InvalidateDesktop(); }
        break;
    case DESK_DELETE: case DESK_DELETENOW: if (nsel) ShConfirmDeleteEx(NULL, sel, nsel, Cmd == DESK_DELETENOW); break;
    case DESK_AUTOARRANGE:
        ShSettings.DeskAutoArrange = !ShSettings.DeskAutoArrange;
        ShSaveSettings();
        if (!ShSettings.DeskAutoArrange) SaveDeskLayout();       /* they stay where auto arrange put them */
        ReloadDesktop();
        break;
    case DESK_OPENLOCATION: {
        /* the folder the shortcut's program is in */
        CHAR tg[260];
        WCHAR where[260] = L"";
        if (item && ShReadShortcut(p, tg, sizeof(tg))) {
            const SH_PROGRAM *pr = ShFindProgram(tg);
            if (pr && pr->Path) wcsncpy(where, pr->Path, 259);
            else if (tg[0] && tg[1] == ':') RtlAnsiToUnicode(where, ARRAYSIZE(where), tg[0] == '"' ? tg + 1 : tg);
        }
        PWCHAR slash = wcsrchr(where, L'\\');
        if (slash && slash > where + 2) { *slash = 0; ExplorerOpenFolder(where); }
        else ShErrorBox(NULL, "Shortcut", "This shortcut starts a program that's part of ApexOS 2003, so it has no folder to show.");
        break;
    }
    case DESK_SELECTALL: for (int i = 0; i < DeskIconCount(); i++) Desk[i].Sel = TRUE; InvalidateDesktop(); break;
    case DESK_EMPTYGARBAGE: ShEmptyGarbage(NULL); break;
    case DESK_RENAME: if (item) ShRenamePrompt(NULL, p); break;
    case DESK_PROPERTIES:
        if (IconSelected >= 0 && IconSelected < DeskCount && Desk[IconSelected].Kind == DK_COMPUTER) ShOpenWindow(&SysCheckWindow);
        else if (item) ShShowFileProperties(p);
        break;
    case DESK_MUTE: ShSetMute(!ShGetMute()); ShVolumeChanged(); ShSaveSettings(); break;
    case DESK_SHOWDESK: ShowDesktop(); break;
    case DESK_RESOLUTION: DisplayOpenAt(4); break;
    case DESK_TASKMGR: ShOpenWindow(&TaskManagerWindow); break;
    case SM_CMD_SHUTDOWN: case SM_CMD_RESTART: case SM_CMD_LOGOFF: case SM_CMD_LOCK: case SM_CMD_SWITCH: ShPowerCommand(Cmd); break;
    case SM_CMD_OPEN: case SM_CMD_RUNAS: case SM_CMD_SHORTCUT: case SM_CMD_ACCOUNT: case SM_CMD_PIN: case SM_CMD_UNPIN: SmCommand(Cmd); break;
    case SM_CMD_W8 ... SM_CMD_W8 + 19: SmWin8Command(Cmd); break;
    case DESK_TBPROPS: ShOpenWindow(&TaskbarPropsWindow); break;
    case DESK_DATETIME: ShOpenWindow(&DateTimeWindow); break;
    case DESK_CLOSEWIN: if (TbMenuWin && TbMenuWin->Open) ShRequestClose(TbMenuWin); break;
    case DESK_PIN: case DESK_UNPIN: case DESK_NEWWINDOW: case DESK_CLOSEALL:
        if (TbMenuItem < 0 || TbMenuItem >= TbItemCount) break;
        if (Cmd == DESK_CLOSEALL) {
            TB_ITEM t = TbItems[TbMenuItem];
            for (int k = 0; k < t.N; k++) if (t.Win[k]->Open) ShRequestClose(t.Win[k]);
        } else if (TbItems[TbMenuItem].Prog) {
            if (Cmd == DESK_NEWWINDOW) ShLaunchProgram(TbItems[TbMenuItem].Prog);
            else ShPinToTaskbar(TbItems[TbMenuItem].Prog->Exe, Cmd == DESK_PIN);
        }
        break;
    case DESK_GROUPWIN ... DESK_GROUPWIN_LAST:
        if (TbMenuItem >= 0 && TbMenuItem < TbItemCount && Cmd - DESK_GROUPWIN < TbItems[TbMenuItem].N) {
            PSHWINDOW gw = TbItems[TbMenuItem].Win[Cmd - DESK_GROUPWIN];
            if (gw->Open) { if (gw->Minimized) ShOpenWindow(gw); else BringToFront(gw); }
        }
        break;
    case DESK_MINWIN: if (TbMenuWin && TbMenuWin->Open) MinimizeWindow(TbMenuWin); break;
    case DESK_RESTOREWIN: if (TbMenuWin && TbMenuWin->Open) ShOpenWindow(TbMenuWin); break;
    case DESK_VOLUME: ToggleVolume(TRUE); break;
    default: break;
    }
}

static VOID DesktopContextMenu(int Icon, LONG x, LONG y)
{
    if (Icon >= 0 && Icon < DeskCount) {
        if (!Desk[Icon].Sel) DeskSelectOnly(Icon);
        IconSelected = Icon;
        DesktopFocused = TRUE;
        InvalidateDesktop();
        DESK_ITEM *d = &Desk[Icon];
        if (d->Kind == DK_COMPUTER) {
            static const SH_MENU_ITEM m[] = { { "Open", DESK_OPEN, .Bold = TRUE }, { NULL, 0 }, { "Properties", DESK_PROPERTIES } };
            ShShowPopupMenu(NULL, m, ARRAYSIZE(m), x, y);
        } else if (d->Kind == DK_SETUP || d->Kind == DK_USER || d->Kind == DK_EXPLORER) {
            static const SH_MENU_ITEM m[] = { { "Open", DESK_OPEN, .Bold = TRUE } };
            ShShowPopupMenu(NULL, m, ARRAYSIZE(m), x, y);
        } else if (d->Kind == DK_GARBAGE) {
            static SH_MENU_ITEM m[3];
            m[0] = (SH_MENU_ITEM){ "Open", DESK_OPEN, .Bold = TRUE };
            m[1] = (SH_MENU_ITEM){ NULL, 0 };
            m[2] = (SH_MENU_ITEM){ "Empty Garbage Bin", DESK_EMPTYGARBAGE, ShGarbageCount() == 0 };
            ShShowPopupMenu(NULL, m, ARRAYSIZE(m), x, y);
        } else {
            BOOLEAN file = !(d->Attr & FILE_ATTRIBUTE_DIRECTORY) && !d->Shortcut;
            BOOLEAN many = DeskSelCount() > 1;
            SH_MENU_ITEM m[] = {
                { "Open", DESK_OPEN, many, .Bold = TRUE }, { d->Shortcut ? "Open file location" : "Open with Notepad", d->Shortcut ? DESK_OPENLOCATION : DESK_OPENNOTEPAD, (!file && !d->Shortcut) || many }, { NULL, 0 },
                { "Cut", DESK_CUT }, { "Copy", DESK_COPY }, { NULL, 0 },
                { "Delete", DESK_DELETE }, { "Rename", DESK_RENAME, many }, { NULL, 0 }, { "Properties", DESK_PROPERTIES, many } };
            ShShowPopupMenu(NULL, m, ARRAYSIZE(m), x, y);
        }
        return;
    }
    /* the desktop background: View, Sort by, Refresh, Paste, New, Personalize */
    static SH_MENU_ITEM view[12], sort[4], newm[3], m[12];
    ULONG sz = ShSettings.DeskIconSize;
    view[0] = (SH_MENU_ITEM){ "Large icons", DESK_VIEW_LARGE, FALSE, sz == 2, .Radio = TRUE };
    view[1] = (SH_MENU_ITEM){ "Medium icons", DESK_VIEW_MEDIUM, FALSE, sz == 1, .Radio = TRUE };
    view[2] = (SH_MENU_ITEM){ "Small icons", DESK_VIEW_SMALL, FALSE, sz == 0, .Radio = TRUE };
    view[3] = (SH_MENU_ITEM){ NULL, 0 };
    view[4] = (SH_MENU_ITEM){ "Auto arrange icons", DESK_AUTOARRANGE, FALSE, ShSettings.DeskAutoArrange };
    view[5] = (SH_MENU_ITEM){ "Show desktop icons", DESK_SHOWICONS, FALSE, !ShSettings.DeskHideIcons };
    view[6] = (SH_MENU_ITEM){ NULL, 0 };                  /* which icons (Milestone 32) */
    static const PCSTR deskIcons[4] = { "My Computer", "My Documents", "File Explorer", "Garbage Bin" };
    for (int k = 0; k < 4; k++) view[7 + k] = (SH_MENU_ITEM){ deskIcons[k], DESK_DESKICON + k, FALSE, (ShSettings.DeskIcons >> k) & 1 };
    static const PCSTR sorts[] = { "Name", "Size", "Item type", "Date modified" };
    for (ULONG i = 0; i < 4; i++)
        sort[i] = (SH_MENU_ITEM){ sorts[i], DESK_SORT_NAME + (int)i, FALSE, ShSettings.DeskSort == i, .Radio = TRUE };
    BOOLEAN disk = CDriveReady();
    newm[0] = (SH_MENU_ITEM){ "Folder", DESK_NEWFOLDER, !disk };
    newm[1] = (SH_MENU_ITEM){ NULL, 0 };
    newm[2] = (SH_MENU_ITEM){ "Text Document", DESK_NEWTEXT, !disk };
    ULONG n = 0;
    m[n++] = (SH_MENU_ITEM){ "View", 0, .Sub = view, .SubCount = 11 };
    m[n++] = (SH_MENU_ITEM){ "Sort by", 0, .Sub = sort, .SubCount = 4 };
    m[n++] = (SH_MENU_ITEM){ "Refresh", DESK_REFRESH };
    m[n++] = (SH_MENU_ITEM){ NULL, 0 };
    m[n++] = (SH_MENU_ITEM){ "Paste", DESK_PASTE, !ShFileClipboardHas() || !disk };
    m[n++] = (SH_MENU_ITEM){ NULL, 0 };
    m[n++] = (SH_MENU_ITEM){ "New", 0, .Sub = newm, .SubCount = 3 };
    m[n++] = (SH_MENU_ITEM){ NULL, 0 };
    static SH_MENU_ITEM gad[4];
    if (ShStyle == STYLE_AERO) {                  /* Windows 7's gadgets, with the Aero themes (Milestone 27) */
        for (int g = 0; g < 4; g++) gad[g] = (SH_MENU_ITEM){ ShGadgetNames[g], DESK_GADGET + g, FALSE, (ShGadgetsShown >> g) & 1 };
        m[n++] = (SH_MENU_ITEM){ "Gadgets", 0, .Sub = gad, .SubCount = 4 };
    }
    m[n++] = (SH_MENU_ITEM){ "Properties", DESK_PERSONALIZE };
    DeskSelectOnly(-1);
    DesktopFocused = TRUE;
    InvalidateDesktop();
    ShShowPopupMenu(NULL, m, n, x, y);
}

static VOID DesktopKey(PKEY_EVENT k)
{
    int n = DeskIconCount();
    if (k->Ctrl && !k->E0) {
        if (k->Code == 0x2F) DesktopPaste();                                   /* Ctrl+V */
        else if ((k->Code == 0x2E || k->Code == 0x2D)) DesktopCommand(k->Code == 0x2E ? DESK_COPY : DESK_CUT);
        else if (k->Code == 0x31 && k->Shift) DesktopNewItem(TRUE);            /* Ctrl+Shift+N */
        else if (k->Code == 0x1E) DesktopCommand(DESK_SELECTALL);             /* Ctrl+A */
        return;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50 || k->Code == 0x4B || k->Code == 0x4D) && n) {
        /* the nearest icon that way on the grid */
        int i = IconSelected;
        if (i < 0 || i >= n) i = 0;
        else {
            LONG dx = k->Code == 0x4B ? -1 : k->Code == 0x4D ? 1 : 0, dy = k->Code == 0x48 ? -1 : k->Code == 0x50 ? 1 : 0;
            LONG best = 0x7FFFFFFF;
            int bi = i;
            for (int j = 0; j < n; j++) {
                LONG ddx = Desk[j].Col - Desk[i].Col, ddy = Desk[j].Row - Desk[i].Row;
                LONG along = dx ? ddx * dx : ddy * dy, across = dx ? ddy : ddx;
                if (j == i || along <= 0) continue;
                LONG score = along * 4 + (across < 0 ? -across : across) * 9;
                if (score < best) { best = score; bi = j; }
            }
            i = bi;
        }
        DeskSelectOnly(i);
        InvalidateDesktop();
    }
    else if (k->Code == 0x1C) OpenDeskItem(IconSelected);
    else if (k->E0 && k->Code == 0x53) DesktopCommand(k->Shift ? DESK_DELETENOW : DESK_DELETE);   /* Shift+Delete skips the bin */
    else if (k->Code == 0x3C && !k->E0) DesktopCommand(DESK_RENAME);          /* F2 */
    else if (k->Code == 0x3F && !k->E0) DesktopCommand(DESK_REFRESH);         /* F5 */
    else if (k->E0 && k->Code == 0x5D) {                                       /* the Menu key */
        RECT r = IconSelected >= 0 ? DeskIconRect(IconSelected) : MakeRect(W / 2, H / 3, 1, 1);
        DesktopContextMenu(IconSelected, r.left + 20, r.top + 20);
    }
}


/* ------------------------------------------------------------ taskbar previews and Aero Peek (Milestone 27)
   Resting the pointer on a taskbar button shows its windows above it: thumbnails in Aero, Fluent
   and Metro (Windows 7 - 11), a list of titles in Kid's Toy and Classic (XP and 9x had no
   thumbnails). Resting on a thumbnail turns every other window into a glass outline (Aero Peek),
   and so does resting on Show desktop. A click picks the window; the x closes it. */
#define PV_TW 184
#define PV_TH 116

static BOOLEAN PvThumbs(VOID) { return ShStyle == STYLE_AERO || ShStyle == STYLE_FLUENT || ShStyle == STYLE_METRO; }

static RECT PvCell(int k)
{
    if (PvThumbs()) return MakeRect(PvRect.left + 8 + k * (PV_TW + 16), PvRect.top + 8, PV_TW + 8, PV_TH + 30);
    return MakeRect(PvRect.left + 3, PvRect.top + 3 + k * 24, PvRect.right - PvRect.left - 6, 24);
}
static RECT PvCloseRect(int k) { RECT c = PvCell(k); return MakeRect(c.right - 22, c.top + 4, 18, 18); }

static VOID PeekSet(PSHWINDOW w, BOOLEAN All)
{
    if (PeekWin == w && PeekAll == All) return;
    PeekWin = w;
    PeekAll = All;
    ShInvalidate(MakeRect(0, 0, W, H));
}

static VOID PvClose(VOID)
{
    if (PvItem < 0) return;
    ShInvalidate(InflateRectR(PvRect, 8));
    for (int k = 0; k < PvCount; k++) if (PvThumb[k]) { GdiFreeSurface(PvThumb[k]); PvThumb[k] = NULL; }
    PvItem = -1;
    PvHot = -1;
    PeekSet(NULL, FALSE);
}

static VOID PvOpen(int i)
{
    PvClose();
    LayoutItems();
    if (i < 0 || i >= TbItemCount || !TbItems[i].N || MenuOpen || PopupOpen || ShSwitcherActive()) return;
    TB_ITEM *t = &TbItems[i];
    PvCount = MIN(t->N, (int)((W - 40) / (PV_TW + 16)));
    for (int k = 0; k < PvCount; k++) {
        PvWin[k] = t->Win[k];
        PvThumb[k] = PvThumbs() ? ShWindowThumbnail(t->Win[k], PV_TW, PV_TH) : NULL;
    }
    LONG pw = PvThumbs() ? PvCount * (PV_TW + 16) + 8 : 260, ph = PvThumbs() ? PV_TH + 46 : PvCount * 24 + 6;
    RECT b = ItemRect(i);
    LONG x = CLAMP((b.left + b.right) / 2 - pw / 2, 4, W - pw - 4);
    LONG y = ShTaskbar.Top ? b.bottom + 6 : b.top - ph - 6;
    PvRect = MakeRect(x, y, pw, ph);
    PvItem = i;
    PvHot = -1;
    ShInvalidate(InflateRectR(PvRect, 8));
}

static int PvHitTest(LONG x, LONG y)
{
    for (int k = 0; k < PvCount; k++) {
        RECT c = PvCell(k), cl = PvCloseRect(k);
        if (PtInRect(&cl, x, y) && k == PvHot) return 100 + k;
        if (PtInRect(&c, x, y)) return k;
    }
    return -1;
}

static VOID DrawPreview(PSURFACE s)
{
    if (PvItem < 0) return;
    RECT r = PvRect, x;
    if (!IntersectRect(&x, &r, &(RECT){ s->Clip.left - 8, s->Clip.top - 8, s->Clip.right + 8, s->Clip.bottom + 8 })) return;
    switch (ShStyle) {
    case STYLE_AERO:
        StyDrawShadow(s, r, FALSE, TRUE);
        if (Apxw.WallBlur) GdiGlass(s, Apxw.WallBlur, r, 6, ARGB(110, 40, 70, 110), 70);
        else GdiRoundRect(s, r, 6, RGB(70, 100, 140), RGB(40, 60, 90));
        break;
    case STYLE_FLUENT:
        StyDrawShadow(s, r, FALSE, TRUE);
        if (Apxw.WallBlur) GdiGlass(s, Apxw.WallBlur, r, 8, ShDark ? ARGB(215, 38, 38, 42) : ARGB(215, 238, 238, 242), 0);
        else GdiRoundRect(s, r, 8, RGB(40, 40, 44), RGB(40, 40, 44));
        GdiRoundFrame(s, r, 8, ARGB(80, 128, 128, 128));
        break;
    case STYLE_METRO:
        GdiFillRect(s, r, RGB(43, 43, 43));
        GdiRoundFrame(s, r, 0, RGB(70, 70, 70));
        break;
    case STYLE_LUNA:
        GdiFillRect(s, r, RGB(255, 255, 225));
        GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
        break;
    default:
        GdiFillRect(s, r, RGB(255, 255, 225));
        GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
        break;
    }
    BOOLEAN lightText = ShStyle == STYLE_AERO || ShStyle == STYLE_METRO || (ShStyle == STYLE_FLUENT && ShDark);
    for (int k = 0; k < PvCount; k++) {
        RECT c = PvCell(k);
        PSHWINDOW w = PvWin[k];
        if (k == PvHot) {
            if (ShStyle == STYLE_LUNA) GdiFillRect(s, c, RGB(49, 106, 197));
            else if (ShStyle == STYLE_CLASSIC) GdiFillRect(s, c, StyClassicHot());
            else GdiRoundRect(s, c, ShStyle == STYLE_METRO ? 0 : 5, ARGB(60, 255, 255, 255), ARGB(40, 255, 255, 255));
        }
        BOOLEAN white = lightText || (k == PvHot && !PvThumbs());
        GdiDrawImageScaled(s, w->Icon, MakeRect(c.left + 4, c.top + 4, 16, 16), 255);
        FontDrawFit(s, Apxw.FontUi, c.left + 24, c.top + 17, ShTitle(w), white ? RGB(255, 255, 255) : RGB(0, 0, 0), c.right - c.left - (k == PvHot ? 54 : 30));
        if (PvThumbs() && PvThumb[k]) {
            PSURFACE t = PvThumb[k];
            LONG tx = c.left + 4 + (PV_TW - t->Width) / 2, ty = c.top + 26 + (PV_TH - t->Height) / 2;
            GdiStretchSurface(s, MakeRect(tx, ty, t->Width, t->Height), t, MakeRect(0, 0, t->Width, t->Height), ShStyle == STYLE_FLUENT ? 4 : 0);
        }
        if (k == PvHot) {                                        /* the close button */
            RECT cl = PvCloseRect(k);
            BOOLEAN hc = Hot.Part == HP_PREVIEW && Hot.Element == 100 + k;
            if (hc || PvThumbs()) GdiRoundRect(s, cl, 3, hc ? RGB(232, 17, 35) : ARGB(60, 255, 255, 255), hc ? RGB(200, 10, 25) : ARGB(60, 255, 255, 255));
            LONG cx = (cl.left + cl.right) / 2, cy = (cl.top + cl.bottom) / 2;
            ULONG xc = white || hc ? RGB(255, 255, 255) : RGB(0, 0, 0);
            GdiLine(s, cx - 4, cy - 4, cx + 4, cy + 4, xc);
            GdiLine(s, cx - 4, cy + 4, cx + 4, cy - 4, xc);
        }
    }
}

/* each pass of the desktop loop */
static VOID PreviewTick(VOID)
{
    ULONGLONG now = KeQueryTickCount();
    BOOLEAN overBtn = Hot.Part == HP_TASKBTN && DragMode == DRAG_NONE && !MenuOpen && !PopupOpen;
    BOOLEAN overPv = PvItem >= 0 && PtInRect(&PvRect, ShMouseX, ShMouseY);
    if (overBtn) {
        if (Hot.Element != PvPending) { PvPending = Hot.Element; PvSince = now; }
        if (PvItem != PvPending && now - PvSince >= (PvItem >= 0 ? 60u : 450u)) PvOpen(PvPending);
    } else PvPending = -1;
    if (PvItem >= 0 && !overBtn && !overPv) {
        if (!PvLeftAt) PvLeftAt = now;
        else if (now - PvLeftAt > 350) PvClose();
    } else PvLeftAt = 0;
    int k = overPv ? PvHitTest(ShMouseX, ShMouseY) : -1;
    if (k >= 100) k -= 100;
    if (PvItem >= 0 && k != PvHot) { PvHot = k; PvHotSince = now; ShInvalidate(PvRect); }
    BOOLEAN peekable = ShStyle != STYLE_CLASSIC && ShStyle != STYLE_LUNA;
    if (Hot.Part == HP_SHOWDESK && peekable) {
        if (!SdHotSince) SdHotSince = now;
        if (now - SdHotSince >= 500) PeekSet(NULL, TRUE);
        return;
    }
    SdHotSince = 0;
    if (PvItem >= 0 && PvHot >= 0 && peekable && now - PvHotSince >= 500) PeekSet(PvWin[PvHot], FALSE);
    else PeekSet(NULL, FALSE);
}

static VOID PreviewClick(int Element)
{
    if (Element < 0) return;
    BOOLEAN close = Element >= 100;
    PSHWINDOW w = PvWin[close ? Element - 100 : Element];
    PvClose();
    if (!w->Open) return;
    if (close) { ShCloseWindow(w); return; }
    if (w->Minimized) ShOpenWindow(w);
    else BringToFront(w);
}

/* a window's ghost while another is peeked at */
static VOID DrawGhost(PSURFACE s, PSHWINDOW w)
{
    RECT r = w->Rect;
    GdiRoundRect(s, r, 6, ARGB(28, 255, 255, 255), ARGB(18, 255, 255, 255));
    GdiRoundFrame(s, r, 6, ARGB(150, 255, 255, 255));
    GdiRoundFrame(s, InflateRectR(r, -1), 5, ARGB(90, 0, 0, 0));
}


/* ------------------------------------------------------------ snap layouts (Milestone 27)
   Fluent, like Windows 11: resting on a window's maximize button shows the layouts the screen can
   be split into; clicking a zone puts the window there. */
typedef struct { UCHAR L, T, R, B; } SNAP_ZONE;           /* twelfths */
static const struct { int N; SNAP_ZONE Z[4]; } Layouts[6] = {
    { 2, { { 0, 0, 6, 12 }, { 6, 0, 12, 12 } } },
    { 2, { { 0, 0, 8, 12 }, { 8, 0, 12, 12 } } },
    { 3, { { 0, 0, 4, 12 }, { 4, 0, 8, 12 }, { 8, 0, 12, 12 } } },
    { 3, { { 0, 0, 6, 12 }, { 6, 0, 12, 6 }, { 6, 6, 12, 12 } } },
    { 4, { { 0, 0, 6, 6 }, { 6, 0, 12, 6 }, { 0, 6, 6, 12 }, { 6, 6, 12, 12 } } },
    { 3, { { 0, 0, 3, 12 }, { 3, 0, 9, 12 }, { 9, 0, 12, 12 } } },
};
#define SL_W 92
#define SL_H 60
static int SlHot = -1;                       /* layout * 8 + zone */
static ULONGLONG SlSince, SlLeftAt;

RECT SnapZoneRect(PSHWINDOW w, RECT wa)
{
    LONG ww = wa.right - wa.left, hh = wa.bottom - wa.top;
    return (RECT){ wa.left + ww * w->SnapL / 12, wa.top + hh * w->SnapT / 12, wa.left + ww * w->SnapR / 12, wa.top + hh * w->SnapB / 12 };
}

static RECT SlCell(int i) { return MakeRect(SlRect.left + 12 + (i % 3) * (SL_W + 10), SlRect.top + 12 + (i / 3) * (SL_H + 10), SL_W, SL_H); }
static RECT SlZone(int i, int z)
{
    RECT c = SlCell(i);
    const SNAP_ZONE *q = &Layouts[i].Z[z];
    LONG w = c.right - c.left, h = c.bottom - c.top;
    return (RECT){ c.left + w * q->L / 12 + 2, c.top + h * q->T / 12 + 2, c.left + w * q->R / 12 - 2, c.top + h * q->B / 12 - 2 };
}

static int SlHitTest(LONG x, LONG y)
{
    for (int i = 0; i < 6; i++)
        for (int z = 0; z < Layouts[i].N; z++) { RECT r = SlZone(i, z); if (PtInRect(&r, x, y)) return i * 8 + z; }
    return -1;
}

static VOID SlClose(VOID)
{
    if (!SlWin) return;
    ShInvalidate(InflateRectR(SlRect, 12));
    SlWin = NULL;
    SlHot = -1;
}

static VOID SlOpen(PSHWINDOW w)
{
    SlClose();
    RECT mx = MaxRect(w);
    LONG fw = 3 * SL_W + 2 * 10 + 24, fh = 2 * SL_H + 10 + 24;
    SlRect = MakeRect(CLAMP((mx.left + mx.right) / 2 - fw / 2, 4, W - fw - 4), mx.bottom + 6, fw, fh);
    if (SlRect.bottom > H - 4) { LONG d = fh + (mx.bottom - mx.top) + 12; SlRect.top -= d; SlRect.bottom -= d; }
    SlWin = w;
    ShInvalidate(InflateRectR(SlRect, 12));
}

static VOID DrawSnapLayouts(PSURFACE s)
{
    if (!SlWin) return;
    RECT r = SlRect;
    StyDrawShadow(s, r, FALSE, TRUE);
    if (ShSettings.Transparency && Apxw.WallBlur) GdiAcrylic(s, Apxw.WallBlur, r, 8, ShDark ? ARGB(225, 44, 44, 46) : ARGB(225, 249, 249, 251));
    else GdiRoundRect(s, r, 8, ShDark ? RGB(44, 44, 46) : RGB(249, 249, 251), ShDark ? RGB(44, 44, 46) : RGB(249, 249, 251));
    GdiRoundFrame(s, r, 8, ShDark ? RGB(70, 70, 72) : RGB(210, 210, 212));
    for (int i = 0; i < 6; i++)
        for (int z = 0; z < Layouts[i].N; z++) {
            RECT q = SlZone(i, z);
            BOOLEAN hot = SlHot == i * 8 + z;
            ULONG c = hot ? ShColors.Accent : ShDark ? RGB(80, 80, 84) : RGB(222, 222, 226);
            GdiRoundRect(s, q, 3, c | 0xFF000000, c | 0xFF000000);
            GdiRoundFrame(s, q, 3, hot ? ShColors.Accent : ShDark ? RGB(110, 110, 114) : RGB(190, 190, 194));
        }
}

static VOID SnapLayoutTick(VOID)
{
    ULONGLONG now = KeQueryTickCount();
    BOOLEAN overMax = Hot.Part == HP_WIN_MAX && Hot.Win && ShStyle == STYLE_FLUENT && !Hot.Win->FixedSize && !Hot.Win->Dialog && DragMode == DRAG_NONE;
    BOOLEAN overSl = SlWin && PtInRect(&SlRect, ShMouseX, ShMouseY);
    if (overMax && !SlWin) {
        if (!SlSince) SlSince = now;
        else if (now - SlSince >= 500) SlOpen(Hot.Win);
    } else if (!overMax) SlSince = 0;
    if (SlWin && !overMax && !overSl) {
        if (!SlLeftAt) SlLeftAt = now;
        else if (now - SlLeftAt > 400) SlClose();
    } else SlLeftAt = 0;
    int h = overSl ? SlHitTest(ShMouseX, ShMouseY) : -1;
    if (SlWin && h != SlHot) { SlHot = h; ShInvalidate(SlRect); }
}

static VOID SnapLayoutClick(int Element)
{
    PSHWINDOW w = SlWin;
    SlClose();
    if (Element < 0 || !w || !w->Open) return;
    const SNAP_ZONE *q = &Layouts[Element / 8].Z[Element % 8];
    if (!w->Maximized && !w->Snapped) w->Restore = w->Rect;
    w->Maximized = FALSE;
    w->Snapped = TRUE;
    w->SnapL = q->L; w->SnapT = q->T; w->SnapR = q->R; w->SnapB = q->B;
    if (w->Minimized) w->Minimized = FALSE;
    ShInvalidate(InflateRectR(w->Rect, 20));
    SetWindowRect(w, SnapZoneRect(w, ShWorkArea()));
    BringToFront(w);
    DbgPrint("Shell: snapped \"%s\" to layout %d, zone %d\n", ShTitle(w), Element / 8, Element % 8);
}

static VOID ActivateHit(HIT h, BOOLEAN Dbl, LONG x, LONG y)
{
    switch (h.Part) {
    case HP_ORB: ToggleMenu(!MenuOpen); break;
    case HP_SHOWDESK: ShowDesktop(); break;
    case HP_TASKBTN: {
        if (h.Element < 0 || h.Element >= TbItemCount) break;
        TB_ITEM *t = &TbItems[h.Element];
        if (!t->N) { if (t->Prog) ShLaunchProgram(t->Prog); break; }      /* a pinned program that isn't running */
        if (t->N > 1) {                                                    /* a group: XP's list of its windows */
            static SH_MENU_ITEM m[TB_MAX_WINS + 2];
            int n = 0;
            for (int k = 0; k < t->N && k < 32; k++) m[n++] = (SH_MENU_ITEM){ ShTitle(t->Win[k]), DESK_GROUPWIN + k };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Close Group", DESK_CLOSEALL };
            TbMenuItem = h.Element;
            RECT ir = t->Rect;
            ShShowPopupMenu(NULL, m, n, ir.left, ir.top - 4 - n * 20);
            break;
        }
        if (h.Win->Minimized) ShOpenWindow(h.Win);
        else if (ShIsActive(h.Win)) MinimizeWindow(h.Win);
        else BringToFront(h.Win);
        break;
    }
    case HP_WIN_CLOSE: ShRequestClose(h.Win); break;
    case HP_WIN_MAX: ToggleMaximize(h.Win); break;
    case HP_WIN_MIN: MinimizeWindow(h.Win); break;
    case HP_WIN_TITLE: if (Dbl) ToggleMaximize(h.Win); break;
    case HP_WIN_CLIENT:
        if (h.Win->Click) h.Win->Click(h.Win, h.Element, x, y, Dbl);
        break;
    case HP_DESKICON:
        if (Dbl) OpenDeskItem(h.Element);
        break;
    case HP_POPUP: PopupInvoke(h.Element); break;
    case HP_SUBPOPUP: SubInvoke(h.Element); break;
    case HP_SPEAKER: if (ShStyle == STYLE_FLUENT) ShAcShow(3); else ToggleVolume(!VolOpen); break;
    case HP_NETTRAY: ToggleNetFly(!NetFlyOpen); break;
    case HP_BATTRAY: ToggleBatFly(!BatFlyOpen); break;
    case HP_NETFLY: NfClick(NetFlyRect(), h.Element); InvalidateNetFly(); break;
    case HP_BATFLY: PwFlyClick(BatFlyRect(), h.Element, x); ShInvalidate(BatFlyRect()); break;
    case HP_CLOCK: ShAcShow(2); break;
    case HP_ACTION: ShAcClick(h.Element, x); break;
    case HP_GADGET: ShGadgetClick(h.Element); break;
    case HP_PREVIEW: PreviewClick(h.Element); break;
    case HP_SNAPLAYOUT: SnapLayoutClick(h.Element); break;
    case HP_APPTRAY: AppTrayMouse(h.Element, Dbl ? 0x203 /* WM_LBUTTONDBLCLK */ : 0x202 /* WM_LBUTTONUP */); break;
    case HP_BALLOON: { CHAR a[64]; strcpy(a, Balloon.Action); CloseBalloon(); if (a[0] && x < BalloonRect().right - 26) ShLaunch(a); break; }   /* XP: clicking the balloon does its thing */
    case HP_VOLUME:
        if (h.Element == 2) { ShSetMute(!ShGetMute()); ShVolumeChanged(); ShSaveSettings(); if (!ShGetMute()) ShDing(); }
        break;
    case HP_MENU_ITEM:
        SmClick(MenuRect(), h.Element);
        break;
    default: break;
    }
}

/* ------------------------------------------------------------ input */
static const char KeymapNormal[0x3A] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ' };
static const char KeymapShift[0x3A] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ' };

static PCSTR KeyName(USHORT Code, BOOLEAN E0, CHAR Ch, PCHAR Buf)
{
    if (E0) {
        switch (Code) {
        case 0x48: return "Up"; case 0x50: return "Down"; case 0x4B: return "Left"; case 0x4D: return "Right";
        case 0x47: return "Home"; case 0x4F: return "End"; case 0x49: return "Page Up"; case 0x51: return "Page Down";
        case 0x52: return "Insert"; case 0x53: return "Delete"; case 0x5B: case 0x5C: return "Windows";
        case 0x5D: return "Menu"; case 0x1C: return "Enter (keypad)"; case 0x1D: return "Right Ctrl";
        case 0x38: return "Right Alt"; case 0x35: return "/ (keypad)";
        default: break;
        }
    }
    switch (Code) {
    case 0x01: return "Esc"; case 0x0E: return "Backspace"; case 0x0F: return "Tab"; case 0x1C: return "Enter";
    case 0x1D: return "Ctrl"; case 0x2A: return "Left Shift"; case 0x36: return "Right Shift";
    case 0x38: return "Alt"; case 0x39: return "Space"; case 0x3A: return "Caps Lock";
    case 0x45: return "Num Lock"; case 0x46: return "Scroll Lock"; case 0x57: return "F11"; case 0x58: return "F12";
    default: break;
    }
    if (Code >= 0x3B && Code <= 0x44) { _snprintf(Buf, 16, "F%u", Code - 0x3A); return Buf; }
    if (Ch > 32 && Ch < 127) { Buf[0] = Ch; Buf[1] = 0; return Buf; }
    _snprintf(Buf, 16, "key 0x%02X", Code);
    return Buf;
}

/* Milestone 27: for switcher.c - the windows with taskbar buttons, top first, and drawing one */
int ShEnumTaskWindows(PSHWINDOW *Out, int Max)
{
    int n = 0;
    for (int i = ZCount - 1; i >= 0 && n < Max; i--) if (HasTaskButton(ZOrder[i])) Out[n++] = ZOrder[i];
    return n;
}
VOID ShDrawWindowTo(PSURFACE s, PSHWINDOW w) { DrawWindow(s, w); }

static VOID HandleKey(PKEYBOARD_INPUT_DATA k);
/* the On-Screen Keyboard presses keys as if they were typed (Milestone 37) */
VOID ShInjectKey(USHORT Code, BOOLEAN E0, BOOLEAN Up)
{
    KEYBOARD_INPUT_DATA k = { 0, Code, (USHORT)((Up ? KEY_BREAK : 0) | (E0 ? KEY_E0 : 0)), 0, 0 };
    HandleKey(&k);
}

static VOID HandleMouse(PMOUSE_INPUT_DATA m);
/* Remote Desktop (Milestone 38): the pointer at (X, Y) with these buttons down (bit 0 left, 1 right,
   2 middle), and the wheel, as if from the mouse */
VOID ShInjectMouse(LONG X, LONG Y, ULONG Buttons, SHORT Wheel)
{
    static ULONG was;
    MOUSE_INPUT_DATA m;
    memset(&m, 0, sizeof(m));
    m.Flags = MOUSE_MOVE_ABSOLUTE;
    m.LastX = (LONG)((ULONGLONG)CLAMP(X, 0, W - 1) * 0xFFFF / (ULONG)MAX(W - 1, 1));
    m.LastY = (LONG)((ULONGLONG)CLAMP(Y, 0, H - 1) * 0xFFFF / (ULONG)MAX(H - 1, 1));
    static const USHORT down[3] = { MOUSE_LEFT_BUTTON_DOWN, MOUSE_RIGHT_BUTTON_DOWN, MOUSE_MIDDLE_BUTTON_DOWN };
    for (int b = 0; b < 3; b++) {
        ULONG bit = 1u << b;
        if ((Buttons & bit) && !(was & bit)) m.ButtonFlags |= down[b];
        else if (!(Buttons & bit) && (was & bit)) m.ButtonFlags |= (USHORT)(down[b] << 1);
    }
    was = Buttons;
    if (Wheel) { m.ButtonFlags |= MOUSE_WHEEL; m.ButtonData = Wheel; }
    HandleMouse(&m);
}

static VOID HandleKey(PKEYBOARD_INPUT_DATA k)
{
    BOOLEAN up = (k->Flags & KEY_BREAK) != 0, e0 = (k->Flags & KEY_E0) != 0;
    USHORT code = k->MakeCode;
    if (code == 0x2A || code == 0x36) ShiftDown = !up;
    else if (code == 0x1D) { CtrlDown = !up; if (e0) RightCtrlDown = !up; }
    else if (code == 0x38) AltDown = !up;
    if (ShSwitcherKey(code, e0, up, ShiftDown)) return;           /* Alt+Tab is showing (Milestone 27) */
    if (!up && CtrlDown && AltDown && (code == 0x1D || code == 0x38)) ShGameReleaseMouse();   /* Ctrl+Alt frees a captured mouse */
    if (up && !(e0 && (code == 0x5B || code == 0x5C || code == 0x2A)) && !LogonActive && !UacBack) {   /* releases go to games that ask for them */
        PSHWINDOW top = TopWindow();
        if (top && top->WantKeyUp && top->Key && !DesktopFocused && !MenuOpen && !PopupOpen) {
            KEY_EVENT ev = { code, e0, 0, ShiftDown, CtrlDown, AltDown, TRUE };
            top->Key(top, &ev);
        }
    }
    if (e0 && (code == 0x5B || code == 0x5C)) {    /* the Windows key opens the menu when it's let go alone */
        if (ShSetupMode) return;                 /* no Start menu in Setup */
        if (!up) { if (!WinDown) WinCombo = FALSE; WinDown = TRUE; ShGameReleaseMouse(); }
        else {
            BOOLEAN alone = WinDown && !WinCombo;
            WinDown = FALSE;
            if (alone && !LogonActive && !PopupOpen) ToggleMenu(!MenuOpen);
        }
        return;
    }
    if (up) return;
    ShKeysPressed++;
    if (code == 0x46 && !e0 && RightCtrlDown) {          /* NT's CrashOnCtrlScroll */
        if (++CrashScrollCount >= 2) KeBugCheckEx(MANUALLY_INITIATED_CRASH, 0, 0, 0, 0);
    } else if (code != 0x1D) {
        CrashScrollCount = 0;
    }
    if (code == 0x3A) CapsLock = !CapsLock;

    KEY_EVENT ev = { code, e0, 0, ShiftDown, CtrlDown, AltDown };
    if (!e0 && code < sizeof(KeymapNormal)) {
        BOOLEAN shift = ShiftDown;
        CHAR base = KeymapNormal[code];
        if (CapsLock && base >= 'a' && base <= 'z') shift = !shift;
        ev.Ch = shift ? KeymapShift[code] : base;
        if (ev.Ch == 27 || ev.Ch == '\t') ev.Ch = 0;
    }
    CHAR nb[16];
    PCSTR name = KeyName(code, e0, ev.Ch, nb);
    _snprintf(ShLastKey, sizeof(ShLastKey), "%s%s%s%s  (scan %s%02X)", CtrlDown && code != 0x1D ? "Ctrl+" : "",
              AltDown && code != 0x38 ? "Alt+" : "",
              ShiftDown && ev.Ch == 0 && code != 0x2A && code != 0x36 ? "Shift+" : "",
              name, e0 ? "E0 " : "", code);
    SysCheckNoteKey();                                   /* it shows the last key (repaints at most 10x a second) */

    if (UacBack) { UacKey(&ev); return; }
    if (LogonActive) { LogonKey(&ev); return; }
    if (!WinDown) ShNarratorKey(&ev);                    /* Narrator echoes typing (never on the login screen) */
    if (NetFlyOpen && !WinDown) {                         /* the network chooser has the keyboard */
        if (code == 0x01 && !e0) { ToggleNetFly(FALSE); return; }
        if (NfKey(&ev)) { InvalidateNetFly(); return; }
    }
    if (WinDown && CtrlDown && !ShSetupMode && ShVdKey(code, e0, ShiftDown)) { WinCombo = TRUE; return; }   /* virtual desktops (Milestone 36) */
    if (WinDown && ShAccessKey(code, e0, CtrlDown, ShiftDown)) { WinCombo = TRUE; return; }                   /* Magnifier and the rest */
    if (((code == 0x37 && e0) || code == 0x54) && AltDown && ShiftDown) { ShToggleHighContrast(); return; }  /* Left Alt+Left Shift+PrtScn: high contrast (Alt makes PrtScn SysRq, 0x54) */
    if (WinDown && ShSetupMode) { WinCombo = TRUE; return; }   /* the Setup environment isn't the desktop: no Win+E, Win+R, Win+D, Win+L... (Milestone 38) */
    if (WinDown && code == 0x0F && !e0 && !ShSetupMode) { WinCombo = TRUE; ToggleMenu(FALSE); ShShowTaskView(); return; }   /* Win+Tab */
    if (WinDown && !e0) {                                /* Win+L lock, Win+D desktop, Win+E Computer, Win+R Run */
        WinCombo = TRUE;
        if (code == 0x26) ShPowerCommand(SM_CMD_LOCK);
        else if (code == 0x20) ShowDesktop();
        else if (code == 0x1E) ShAcShow(0);                  /* Win+A (Milestone 27) */
        else if (code == 0x31) ShAcShow(1);                  /* Win+N */
        else if (code == 0x12) ShLaunchProgram(ShFindProgram("explorer.exe"));
        else if (code == 0x13) { ToggleMenu(FALSE); ShShowRunDialog(); }
        else if (code == 0x2F) { ToggleMenu(FALSE); ShShowClipHistory(); }          /* Win+V (Milestone 36) */
        else if (code == 0x1F) { ToggleMenu(FALSE); ShShowSearch(); }               /* Win+S: Apex Search */
        return;
    }
    if (PopupOpen) {
        BOOLEAN inSub = SubOpen && SubHot >= 0;
        if (code == 0x01 && !e0) { if (SubOpen) CloseSub(); else ClosePopup(); }
        else if (e0 && (code == 0x48 || code == 0x50)) {
            const SH_MENU_ITEM *items = inSub ? SubItems : PopupItems;
            int count = (int)(inSub ? SubCount : PopupCount);
            int *hot = inSub ? &SubHot : &PopupHot;
            int dir = code == 0x48 ? -1 : 1, i = *hot < 0 && dir < 0 ? 0 : *hot;
            for (int n = 0; n < count; n++) {
                i = (i + dir + count) % count;
                if (items[i].Text && !items[i].Disabled) break;
            }
            *hot = i;
            ShInvalidate(inSub ? SubRect : PopupRect);
        } else if (e0 && code == 0x4D && !inSub && PopupHot >= 0 && PopupItems[PopupHot].Sub) {   /* Right: into the submenu */
            OpenSub(PopupHot);
            for (ULONG i = 0; i < SubCount; i++) if (SubItems[i].Text && !SubItems[i].Disabled) { SubHot = (int)i; break; }
            ShInvalidate(SubRect);
        } else if (e0 && code == 0x4B && SubOpen) CloseSub();                                   /* Left: back out */
        else if (code == 0x1C) {
            if (inSub) SubInvoke(SubHot);
            else if (PopupHot >= 0 && PopupItems[PopupHot].Sub) {
                OpenSub(PopupHot);
                for (ULONG i = 0; i < SubCount; i++) if (SubItems[i].Text && !SubItems[i].Disabled) { SubHot = (int)i; break; }
            } else PopupInvoke(PopupHot);
        }
        return;
    }
    if (VolOpen && code == 0x01 && !e0) { ToggleVolume(FALSE); return; }
    if (ShSetupMode && ShiftDown && code == 0x44 && !e0) { ShOpenWindow(&CmdWindow); return; }   /* Shift+F10, like Windows Setup */
    if (AltDown && code == 0x0F && !e0 && ShSwitcherStart(ShiftDown)) return;
    if (AltDown && !CtrlDown && code == 0x39 && !e0 && !ShSetupMode && !LogonActive) { ToggleMenu(FALSE); ShShowSearch(); return; }   /* Alt+Space */
    if (CtrlDown && ShiftDown && code == 0x01 && !e0) { ShOpenWindow(&TaskManagerWindow); return; }   /* Ctrl+Shift+Esc */
    if (AltDown && code == 0x3E && !e0) {                /* Alt+F4 closes the active window; on the desktop, shut down */
        PSHWINDOW top = TopWindow();
        if (top && !DesktopFocused) ShRequestClose(top);
        else if (!MsgBoxOpen()) ShShutDownDialog();
        return;
    }
    if (MenuOpen) {                                      /* typing searches; arrows and Enter pick */
        if (SmKey(MenuRect(), &ev)) return;
        if (code == 0x01 && !e0) { ToggleMenu(FALSE); return; }
        if (ev.Ch || code == 0x1C) return;
    }
    PSHWINDOW top = TopWindow();
    if (DesktopFocused || !top) { DesktopKey(&ev); return; }
    if (top->Key) top->Key(top, &ev);
}

static VOID UpdateHot(VOID)
{
    HIT h;
    if (DragMode == DRAG_MOVE_WIN || DragMode == DRAG_RESIZE) h = (HIT){ HP_WIN_TITLE, DragWin, 0 };
    else if (DragMode == DRAG_CLIENT) h = Pressed;
    else h = HitTest(ShMouseX, ShMouseY);
    if (PopupOpen) {
        BOOLEAN overSub = SubOpen && PtInRect(&SubRect, ShMouseX, ShMouseY);
        if (overSub) {
            int sh = SubItemAt(ShMouseX, ShMouseY);
            if (sh != SubHot) { SubHot = sh; ShInvalidate(SubRect); }
        } else {
            int ph = PopupItemAt(ShMouseX, ShMouseY);
            if (ph != PopupHot && (ph >= 0 || PtInRect(&PopupRect, ShMouseX, ShMouseY))) {
                PopupHot = ph;
                ShInvalidate(PopupRect);
                if (ph >= 0 && PopupItems[ph].Sub) OpenSub(ph);       /* hovering "View" opens it */
                else if (ph >= 0) CloseSub();
            }
            if (SubOpen && SubHot >= 0 && !overSub) { SubHot = -1; ShInvalidate(SubRect); }
        }
    }
    CURSOR_KIND want = CUR_ARROW;
    if (DragMode == DRAG_RESIZE) want = CursorForEdges(DragEdges);
    else if (DragMode == DRAG_NONE && h.Part == HP_WIN_EDGE) want = CursorForEdges(h.Element);
    SetCursorKind(want);
    ShAcHover(h.Part == HP_ACTION ? h.Element : 0);
    ShGadgetHover(h.Part == HP_GADGET ? h.Element : -1);
    if (SameHit(h, Hot)) return;
    InvalidateHit(Hot);
    InvalidateHit(h);
    Hot = h;
}

/* ------------------------------------------------------------ dragging files and icons */
static VOID OffsetRect(RECT *r, LONG dx, LONG dy) { r->left += dx; r->right += dx; r->top += dy; r->bottom += dy; }
VOID ShSetDropTarget(PSHWINDOW w, SH_DROP_TARGET Fn)
{
    for (int i = 0; i < DropTargetCount; i++) if (DropTargets[i].W == w) { DropTargets[i].Fn = Fn; return; }
    if (DropTargetCount < (int)ARRAYSIZE(DropTargets)) { DropTargets[DropTargetCount].W = w; DropTargets[DropTargetCount++].Fn = Fn; }
}
static SH_DROP_TARGET DropFnOf(PSHWINDOW w)
{
    for (int i = 0; i < DropTargetCount; i++) if (DropTargets[i].W == w) return DropTargets[i].Fn;
    return NULL;
}
BOOLEAN ShFileDragging(VOID) { return FDrag.Active; }

static BOOLEAN ParentIs(PCWSTR Path, PCWSTR Dir)
{
    PCWSTR leaf = ShLeafName(Path);
    SIZE_T n = (SIZE_T)(leaf - Path);
    if (n && Path[n - 1] == '\\' && n > 3) n--;          /* "C:\a\b" -> "C:\a"; "C:\b" -> "C:\" */
    SIZE_T dl = wcslen(Dir);
    if (dl > 3 && Dir[dl - 1] == '\\') dl--;
    return n == dl && !_wcsnicmp(Path, Dir, n);
}

static BOOLEAN InsideOrSame(PCWSTR Dir, PCWSTR Item)
{
    SIZE_T n = wcslen(Item);
    return !_wcsnicmp(Dir, Item, n) && (Dir[n] == 0 || Dir[n] == '\\');
}

/* a short name for a place, for "Move to ..." */
static VOID PlaceName(PCWSTR Dir, PCHAR Out, ULONG Size)
{
    if (DeskPathOk && !_wcsicmp(Dir, DeskPath)) { strncpy(Out, "Desktop", Size); return; }
    if (Dir[0] && Dir[1] == ':' && (!Dir[2] || (Dir[2] == '\\' && !Dir[3]))) { _snprintf(Out, Size, "(%c:)", (CHAR)Dir[0]); return; }
    PCWSTR leaf = ShLeafName(Dir);
    ShUtf16ToUtf8(Out, Size, leaf, (ULONG)wcslen(leaf));
}

/* what's under (x, y), and what dropping there would do */
static VOID FileDragTarget(LONG x, LONG y)
{
    HIT h = HitTest(x, y);
    SH_DROP_KIND kind = SH_DROP_NONE;
    WCHAR dir[260] = L"";
    PSHWINDOW hw = NULL;
    int hi = -1;
    BOOLEAN onDesk = FALSE;
    if (h.Win && h.Part == HP_WIN_CLIENT && !BlockingDialog(h.Win)) {
        SH_DROP_TARGET fn = DropFnOf(h.Win);
        hw = h.Win;
        if (fn) kind = fn(h.Win, x, y, dir, ARRAYSIZE(dir), TRUE);
    } else if (h.Part == HP_DESKICON && h.Element < DeskCount) {
        DESK_ITEM *d = &Desk[h.Element];
        if (d->Kind == DK_GARBAGE && !(FDrag.DeskMove && d->Sel)) { kind = SH_DROP_GARBAGE; hi = h.Element; }
        else if (d->Kind == DK_ITEM && (d->Attr & FILE_ATTRIBUTE_DIRECTORY) && !d->Sel && DeskItemPath(h.Element, dir, ARRAYSIZE(dir))) {
            kind = SH_DROP_FOLDER; hi = h.Element;
        } else onDesk = TRUE;
    } else if (h.Part == HP_DESKTOP) onDesk = TRUE;
    if (onDesk && DeskPathOk && !ShSetupMode) { kind = SH_DROP_FOLDER; wcscpy(dir, DeskPath); }
    /* nothing to do: dropping a folder into itself, or things back where they are */
    if (kind == SH_DROP_FOLDER) {
        BOOLEAN allHere = FDrag.Count > 0;
        for (ULONG i = 0; i < FDrag.Count; i++) {
            if (InsideOrSame(dir, FDrag.Paths[i])) { kind = SH_DROP_NONE; break; }
            if (!ParentIs(FDrag.Paths[i], dir)) allHere = FALSE;
        }
        if (kind == SH_DROP_FOLDER && allHere && !(onDesk && FDrag.DeskMove)) kind = SH_DROP_NONE;
        if (!FDrag.Count && !(onDesk && FDrag.DeskMove)) kind = SH_DROP_NONE;
    }
    if (kind == SH_DROP_GARBAGE && !FDrag.Count) kind = SH_DROP_NONE;
    /* a window that's no longer under the pointer drops its highlight */
    if (FDrag.HoverWin && FDrag.HoverWin != hw) {
        SH_DROP_TARGET fn = DropFnOf(FDrag.HoverWin);
        if (fn) fn(FDrag.HoverWin, -1, -1, NULL, 0, TRUE);
    }
    FDrag.HoverWin = hw;
    if (FDrag.HoverIcon != hi) {
        if (FDrag.HoverIcon >= 0 && FDrag.HoverIcon < DeskCount) ShInvalidate(DeskIconRect(FDrag.HoverIcon));
        if (hi >= 0) ShInvalidate(DeskIconRect(hi));
        FDrag.HoverIcon = hi;
    }
    FDrag.Kind = kind;
    FDrag.OnDesktop = onDesk;
    wcscpy(FDrag.Dir, dir);
    /* copy or move: Ctrl copies, Shift moves; otherwise a move on the same drive, a copy to another (like Windows) */
    BOOLEAN other = FDrag.Count && dir[0] && RtlUpcaseUnicodeChar(FDrag.Paths[0][0]) != RtlUpcaseUnicodeChar(dir[0]);
    BOOLEAN fromCd = FDrag.Count && IoQueryDriveKind(FDrag.Paths[0][0]) == DRIVE_KIND_CDROM;
    FDrag.Copy = CtrlDown || fromCd || (other && !ShiftDown);
    CHAR place[96];
    FDrag.Label[0] = 0;
    if (kind == SH_DROP_GARBAGE) strcpy(FDrag.Label, "\xE2\x86\x92 Move to Garbage Bin");
    else if (kind == SH_DROP_FOLDER && !(onDesk && FDrag.DeskMove && !FDrag.Copy)) {
        PlaceName(dir, place, sizeof(place));
        _snprintf(FDrag.Label, sizeof(FDrag.Label), "%s %s to %s", FDrag.Copy ? "+" : "\xE2\x86\x92", FDrag.Copy ? "Copy" : "Move", place);
    }
}

/* the ghost under the pointer: the icon(s), how many, and what dropping does */
static RECT FileDragGhostRect(LONG x, LONG y)
{
    RECT r = MakeRect(x - 30, y - 30, 64, 64);
    if (FDrag.Label[0]) {
        LONG lw = FontMeasure(Apxw.FontUi, FDrag.Label) + 20;
        RECT l = MakeRect(x + 12, y + 24, lw, 24);
        UnionRect(&r, &l);
    }
    if (FDrag.DeskMove && !FDrag.Copy) {
        LONG dx = x - DragStartX, dy = y - DragStartY;
        for (int i = 0; i < DeskCount; i++)
            if (Desk[i].Sel) { RECT ir = DeskIconRect(i); OffsetRect(&ir, dx, dy); UnionRect(&r, &ir); }
    }
    return InflateRectR(r, 4);
}

static VOID DrawFileDrag(PSURFACE s)
{
    if (!FDrag.Active) return;
    LONG x = ShMouseX, y = ShMouseY;
    if (FDrag.DeskMove && !FDrag.Copy && !FDrag.HoverWin) {
        /* desktop icons follow the pointer */
        LONG dx = x - DragStartX, dy = y - DragStartY, isz = DeskSizes[ShSettings.DeskIconSize].Icon;
        for (int i = 0; i < DeskCount; i++) {
            if (!Desk[i].Sel) continue;
            RECT r = DeskIconRect(i);
            OffsetRect(&r, dx, dy);
            PAPXIMAGE icon = DeskIcon(&Desk[i]);
            if (icon) GdiDrawImageScaled(s, icon, MakeRect(r.left + (r.right - r.left - isz) / 2, r.top + 4, isz, isz), 150);
        }
    } else {
        PAPXIMAGE icon = FDrag.Icon ? FDrag.Icon : ShIcons.Doc;
        GdiDrawImageScaled(s, icon, MakeRect(x - 24, y - 24, 48, 48), 170);
        if (FDrag.Count > 1) {
            CHAR n[8];
            _snprintf(n, sizeof(n), "%u", FDrag.Count);
            LONG nw = MAX(18, FontMeasure(Apxw.FontSmall, n) + 10);
            GdiRoundRect(s, MakeRect(x + 12, y - 28, nw, 18), 9, ShColors.Accent, ShMix(ShColors.Accent, RGB(0, 0, 0), 40));
            FontDraw(s, Apxw.FontSmall, x + 12 + (nw - FontMeasure(Apxw.FontSmall, n)) / 2, y - 15, n, RGB(255, 255, 255));
        }
    }
    if (FDrag.Label[0]) {
        LONG lw = FontMeasure(Apxw.FontUi, FDrag.Label) + 20;
        RECT l = MakeRect(x + 12, y + 24, lw, 24);
        GdiRoundRect(s, l, 3, RGB(255, 255, 255), RGB(240, 244, 250));
        GdiRoundFrame(s, l, 3, RGB(150, 165, 185));
        FontDraw(s, Apxw.FontUi, l.left + 10, l.top + 17, FDrag.Label, RGB(20, 40, 70));
    }
}

static VOID FileDragMoved(VOID)
{
    ShInvalidate(FDrag.Ghost);
    FileDragTarget(ShMouseX, ShMouseY);
    FDrag.Ghost = FileDragGhostRect(ShMouseX, ShMouseY);
    ShInvalidate(FDrag.Ghost);
}

VOID ShBeginFileDrag(PSHWINDOW Source, PCWSTR const *Paths, ULONG Count, PAPXIMAGE Icon)
{
    /* the window that was being dragged in hears that its drag is over */
    if (DragMode == DRAG_CLIENT && DragWin && DragWin->Drag) {
        PSHWINDOW dw = DragWin;
        DragMode = DRAG_NONE;
        dw->Drag(dw, Pressed.Element, ShMouseX, ShMouseY, DRAG_END);
    }
    memset(&FDrag, 0, sizeof(FDrag));
    FDrag.Source = Source;
    FDrag.Count = MIN(Count, (ULONG)FO_MAX_ITEMS);
    for (ULONG i = 0; i < FDrag.Count; i++) wcsncpy(FDrag.Paths[i], Paths[i], 259);
    FDrag.Icon = Icon;
    FDrag.HoverIcon = -1;
    FDrag.Active = TRUE;
    DragMode = DRAG_FILES;
    DragWin = NULL;
    FileDragMoved();
}

/* desktop icons put down somewhere else on the desktop: the one under the pointer goes to the
   cell there, the others keep their places around it */
static VOID DeskMoveSelection(LONG x, LONG y)
{
    if (ShSettings.DeskAutoArrange || DeskPress < 0 || DeskPress >= DeskCount) return;
    LONG cols = DeskCols(), rows = DeskRows(), tc, tr;
    RECT pr = DeskIconRect(DeskPress);
    DeskCellAt(pr.left + (pr.right - pr.left) / 2 + x - DragStartX, pr.top + (pr.bottom - pr.top) / 2 + y - DragStartY, &tc, &tr);
    LONG dc = tc - Desk[DeskPress].Col, dr = tr - Desk[DeskPress].Row;
    if (!dc && !dr) return;
    PBOOLEAN occ = ExAllocatePoolZero(NonPagedPool, (SIZE_T)cols * rows, 'kseD');
    if (!occ) return;
    for (int i = 0; i < DeskCount; i++)
        if (!Desk[i].Sel && Desk[i].Col < cols && Desk[i].Row < rows) occ[Desk[i].Col * rows + Desk[i].Row] = TRUE;
    /* the one that was grabbed first, then the rest */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < DeskCount; i++) {
            if (!Desk[i].Sel || (pass == 0) != (i == DeskPress)) continue;
            LONG c, r;
            if (NearestFree(occ, cols, rows, Desk[i].Col + dc, Desk[i].Row + dr, &c, &r)) {
                Desk[i].Col = c; Desk[i].Row = r;
                occ[c * rows + r] = TRUE;
            }
        }
    ExFreePool(occ);
    SaveDeskLayout();
    InvalidateDesktop();
}

static VOID FileDragDrop(VOID)
{
    FileDragTarget(ShMouseX, ShMouseY);
    if (FDrag.HoverWin) {
        SH_DROP_TARGET fn = DropFnOf(FDrag.HoverWin);
        if (fn) fn(FDrag.HoverWin, -1, -1, NULL, 0, TRUE);
    }
    if (FDrag.HoverIcon >= 0 && FDrag.HoverIcon < DeskCount) ShInvalidate(DeskIconRect(FDrag.HoverIcon));
    ShInvalidate(FDrag.Ghost);
    FDrag.Active = FALSE;
    FDrag.HoverIcon = -1;
    PCWSTR src[FO_MAX_ITEMS];
    for (ULONG i = 0; i < FDrag.Count; i++) src[i] = FDrag.Paths[i];
    if (FDrag.Kind == SH_DROP_GARBAGE) { ShConfirmDelete(NULL, src, FDrag.Count); return; }
    if (FDrag.Kind != SH_DROP_FOLDER) return;
    if (FDrag.OnDesktop && FDrag.DeskMove && !FDrag.Copy) { DeskMoveSelection(ShMouseX, ShMouseY); return; }
    if (FDrag.OnDesktop) { DeskPlace.X = ShMouseX; DeskPlace.Y = ShMouseY; DeskPlace.Until = ShTicks() + 30000; }
    ShFileOperation(FDrag.Copy ? FO_COPY : FO_MOVE, src, FDrag.Count, FDrag.Dir);
}

/* the button went down on the desktop: select, and get ready to drag icons or a rectangle */
static VOID DeskMouseDown(int i)
{
    if (i >= 0) {
        if (CtrlDown) { Desk[i].Sel = !Desk[i].Sel; IconSelected = i; }
        else if (ShiftDown && IconSelected >= 0 && IconSelected < DeskCount) {
            int a = MIN(IconSelected, i), b = MAX(IconSelected, i);
            DeskSelectNone();
            for (int k = a; k <= b; k++) Desk[k].Sel = TRUE;
        } else if (!Desk[i].Sel) DeskSelectOnly(i);
        else IconSelected = i;
        DeskPress = Desk[i].Sel ? i : -1;
        if (DeskPress >= 0) DragMode = DRAG_DESKPRESS;
    } else {
        for (int k = 0; k < DeskCount; k++) BandBase[k] = CtrlDown && Desk[k].Sel;
        if (!CtrlDown) { DeskSelectNone(); IconSelected = -1; }
        DragMode = DRAG_BAND;
        BandX0 = ShMouseX; BandY0 = ShMouseY;
        BandRect = (RECT){ 0, 0, 0, 0 };
        BandOn = FALSE;
    }
    InvalidateDesktop();
}

static VOID DeskBandMoved(VOID)
{
    RECT old = BandRect;
    BandRect = (RECT){ MIN(BandX0, ShMouseX), MIN(BandY0, ShMouseY), MAX(BandX0, ShMouseX) + 1, MAX(BandY0, ShMouseY) + 1 };
    if (!BandOn && BandRect.right - BandRect.left < 4 && BandRect.bottom - BandRect.top < 4) return;
    BandOn = TRUE;
    RECT dirty = old;
    UnionRect(&dirty, &BandRect);
    for (int i = 0; i < DeskIconCount(); i++) {
        RECT ir = DeskIconRect(i), x;
        BOOLEAN in = IntersectRect(&x, &ir, &BandRect) || BandBase[i];
        if (in != Desk[i].Sel) {
            Desk[i].Sel = in;
            if (in) IconSelected = i;
            UnionRect(&dirty, &ir);
        }
    }
    ShInvalidate(InflateRectR(dirty, 2));
}

static VOID DeskPressMoved(VOID)
{
    LONG dx = ShMouseX - DragStartX, dy = ShMouseY - DragStartY;
    if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) < 6) return;
    /* the selected files and folders go; Computer and the like can only move about the desktop */
    static WCHAR buf[FO_MAX_ITEMS][260];
    PCWSTR ptrs[FO_MAX_ITEMS];
    ULONG n = DeskSelectedPaths(buf, ptrs, FO_MAX_ITEMS);
    int press = DeskPress;
    ShBeginFileDrag(NULL, ptrs, n, press >= 0 ? DeskIcon(&Desk[press]) : NULL);
    DeskPress = press;
    FDrag.DeskMove = TRUE;
    FileDragMoved();
}

static VOID UpdateDrag(VOID)
{
    if (DragMode == DRAG_VOLUME) { SetVolumeFromY(ShMouseY); return; }
    if (DragMode == DRAG_ACSLIDER) { ShAcSlide(ShMouseX); return; }
    if (DragMode == DRAG_GADGET) { ShGadgetMove(GadgetDrag, ShMouseX - DragDX, ShMouseY - DragDY); return; }
    if (DragMode == DRAG_MENUSCROLL) { if (MenuOpen) SmThumbDrag(MenuRect(), ShMouseY); return; }
    if (DragMode == DRAG_MENUITEM) { if (MenuOpen) SmDragMove(MenuRect(), ShMouseX, ShMouseY); return; }
    if (DragMode == DRAG_FILES) { FileDragMoved(); return; }
    if (DragMode == DRAG_DESKPRESS) { DeskPressMoved(); return; }
    if (DragMode == DRAG_BAND) { DeskBandMoved(); return; }
    PSHWINDOW w = DragWin;
    if (!w) return;
    LONG dx = ShMouseX - DragStartX, dy = ShMouseY - DragStartY;
    if (dx || dy) DragMoved = TRUE;
    if (DragMode == DRAG_MOVE_WIN) {
        if (w->Maximized || w->Snapped) {
            if (dx * dx + dy * dy <= 36) return;
            /* pulling a maximized or snapped window off restores its size under the cursor */
            LONG rw = w->Restore.right - w->Restore.left, rh = w->Restore.bottom - w->Restore.top;
            LONG ow = MAX(1, w->Rect.right - w->Rect.left);
            DragDX = (DragStartX - w->Rect.left) * rw / ow;
            DragDY = MIN(DragDY, (LONG)TITLE_H - 8);
            w->Maximized = w->Snapped = FALSE;
            DragStartRect = w->Restore;
            SetWindowRect(w, MakeRect(ShMouseX - DragDX, MAX(0, ShMouseY - DragDY), rw, rh));
            return;
        }
        LONG ww = w->Rect.right - w->Rect.left, wh = w->Rect.bottom - w->Rect.top;
        LONG wx = CLAMP(ShMouseX - DragDX, -ww + 80, W - 80);
        RECT dwa = ShWorkArea();
        LONG wy = CLAMP(ShMouseY - DragDY, dwa.top, dwa.bottom - TITLE_H);
        if (wx != w->Rect.left || wy != w->Rect.top) SetWindowRect(w, MakeRect(wx, wy, ww, wh));
        /* Aero Snap: touch the left or right edge for half the screen, the top to maximize */
        int kind = 0;                           /* Apex99: no snapping to the edges (Windows 2000 had none) */
        if (kind != SnapKind) {
            if (SnapKind) ShInvalidate(SnapPreview);
            SnapKind = kind;
            RECT wa = ShWorkArea();
            SnapPreview = kind == 1 ? MakeRect(0, wa.top, W / 2, wa.bottom - wa.top)
                        : kind == 2 ? MakeRect(W / 2, wa.top, W - W / 2, wa.bottom - wa.top) : wa;
            if (SnapKind) ShInvalidate(SnapPreview);
        }
    } else if (DragMode == DRAG_RESIZE) {
        RECT r = DragStartRect;
        if (DragEdges & EDGE_L) r.left = MIN(r.left + dx, r.right - w->MinW);
        if (DragEdges & EDGE_R) r.right = MAX(r.right + dx, r.left + w->MinW);
        if (DragEdges & EDGE_T) r.top = CLAMP(r.top + dy, 0, r.bottom - w->MinH);
        if (DragEdges & EDGE_B) r.bottom = MAX(r.bottom + dy, r.top + w->MinH);
        if (r.left != w->Rect.left || r.top != w->Rect.top || r.right != w->Rect.right || r.bottom != w->Rect.bottom) {
            w->Snapped = FALSE;
            SetWindowRect(w, r);
        }
    } else if (DragMode == DRAG_CLIENT && w->Drag) {
        w->Drag(w, Pressed.Element, ShMouseX, ShMouseY, DRAG_MOVE);
    }
}

static VOID EndDrag(VOID)
{
    PSHWINDOW w = DragWin;
    if (DragMode == DRAG_MOVE_WIN && w && SnapKind) {
        w->Restore = DragStartRect;
        if (SnapKind == 3) { w->Maximized = TRUE; w->Snapped = FALSE; }
        else { w->Snapped = TRUE; w->Maximized = FALSE; }
        w->SnapR = 0;
        ShInvalidate(SnapPreview);
        SetWindowRect(w, SnapPreview);
    }
    if (DragMode == DRAG_CLIENT && w && w->Drag) w->Drag(w, Pressed.Element, ShMouseX, ShMouseY, DRAG_END);
    if (DragMode == DRAG_VOLUME) { ShSaveSettings(); ShInvalidate(VolRect()); ShDing(); }   /* Windows plays the new level */
    if (DragMode == DRAG_ACSLIDER) { ShSaveSettings(); ShDing(); }
    if (DragMode == DRAG_GADGET) ShSaveSettings();
    if (DragMode == DRAG_FILES) FileDragDrop();
    if (DragMode == DRAG_BAND) { BandOn = FALSE; ShInvalidate(InflateRectR(BandRect, 2)); BandRect = (RECT){ 0, 0, 0, 0 }; }
    SnapKind = 0;
    DragMode = DRAG_NONE;
    DragWin = NULL;
}

BOOLEAN W32ShellMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, BOOLEAN Free);   /* w32: Windows programs' windows */
BOOLEAN HwShellMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, BOOLEAN Free);    /* hostwin.c: 64-bit Linux programs' (Wine's) */
#ifdef __x86_64__
BOOLEAN WowShellMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, BOOLEAN Free);   /* and 32-bit ones' (WoW64) */
#else
#define WowShellMouse(m, x, y, f) FALSE
#endif

static VOID HandleMouse(PMOUSE_INPUT_DATA m)
{
    if (ShSwapButtons) {                              /* for the left-handed: the buttons trade places */
        USHORT f = m->ButtonFlags, out = f & ~0x000Fu;
        if (f & 0x1) out |= 0x4;
        if (f & 0x4) out |= 0x1;
        if (f & 0x2) out |= 0x8;
        if (f & 0x8) out |= 0x2;
        m->ButtonFlags = out;
    }
    LONG nx = ShMouseX, ny = ShMouseY, rdx = 0, rdy = 0;
    static LONG absX = -1, absY = -1;
    if (m->Flags & MOUSE_MOVE_ABSOLUTE) {
        LastAbsoluteTick = KeQueryTickCount();
        nx = (LONG)((ULONGLONG)m->LastX * (W - 1) / 0xFFFF);
        ny = (LONG)((ULONGLONG)m->LastY * (H - 1) / 0xFFFF);
        if (absX >= 0) { rdx = nx - absX; rdy = ny - absY; }
        absX = nx; absY = ny;
    } else {
        rdx = m->LastX; rdy = m->LastY;
    }
    /* ported programs: a captured mouse sends movements and leaves the pointer alone */
    PSHWINDOW gtop = TopWindow();
    BOOLEAN gfree = !UacBack && !LogonActive && DragMode == DRAG_NONE && !MenuOpen && !PopupOpen && !VolOpen && gtop && !gtop->Minimized;
    if (gfree && ShGameIsCaptured(gtop)) { ShGameMouse(m, ShMouseX, ShMouseY, rdx, rdy, gtop, TRUE); return; }
    if (m->Flags & MOUSE_MOVE_ABSOLUTE) {
    } else if ((m->LastX || m->LastY) &&
               (!LastAbsoluteTick || KeQueryTickCount() - LastAbsoluteTick > 1000)) {
        /* the pointer's speed and "Enhance pointer precision" (Mouse settings, Milestone 27): a smooth
           curve instead of the old jumps to x1.5 and x3, with the fractions of a pixel carried over,
           so a slow move lands where it's aimed and a quick one still crosses the screen */
        static LONG fracX, fracY;
        LONG dx = m->LastX, dy = m->LastY;
        LONG speed = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
        LONG gain = 256 * ShPointerSpeed / 10;           /* x1 at the middle speed (10 of 20) */
        if (ShPointerPrecision && speed > 3) gain = gain * (256 + MIN(speed - 3, 20) * 13) / 256;   /* up to about x2 */
        LONG ax = dx * gain + fracX, ay = dy * gain + fracY;
        fracX = ax % 256; fracY = ay % 256;
        nx += ax / 256;
        ny += ay / 256;
    }
    MoveCursor(nx, ny);
    if (UacBack) { UacMouse(ShMouseX, ShMouseY, (m->ButtonFlags & MOUSE_LEFT_BUTTON_DOWN) != 0); return; }
    if (LogonActive) { LogonMouse(ShMouseX, ShMouseY, (m->ButtonFlags & MOUSE_LEFT_BUTTON_DOWN) != 0); return; }
    if (ShSwitcherActive() && (m->ButtonFlags & MOUSE_LEFT_BUTTON_DOWN)) { ShSwitcherClick(ShMouseX, ShMouseY); return; }
    BOOLEAN free = !UacBack && !LogonActive && DragMode == DRAG_NONE && !MenuOpen && !PopupOpen && !VolOpen;
    if (W32ShellMouse(m, ShMouseX, ShMouseY, free) || WowShellMouse(m, ShMouseX, ShMouseY, free) || HwShellMouse(m, ShMouseX, ShMouseY, free)) return;
    if (gfree && ShGameMouse(m, ShMouseX, ShMouseY, rdx, rdy, gtop, TRUE)) return;
    if (DragMode != DRAG_NONE) UpdateDrag();

    if (m->ButtonFlags & (MOUSE_LEFT_BUTTON_DOWN | MOUSE_RIGHT_BUTTON_DOWN)) {
        HIT h = HitTest(ShMouseX, ShMouseY);
        if (h.Win && h.Part != HP_TASKBTN && BlockingDialog(h.Win)) {
            /* a window with an open dialog ignores the mouse, like Windows; the dialog comes forward */
            ShClicks++;
            ClosePopup();
            BringToFront(h.Win);
            ShDing();
            UpdateHot();
            return;
        }
    }
    if (m->ButtonFlags & MOUSE_LEFT_BUTTON_DOWN) {
        ShClicks++;
        HIT h = HitTest(ShMouseX, ShMouseY);
        Pressed = h;
        InvalidateHit(h);
        if (PopupOpen && h.Part != HP_POPUP && h.Part != HP_SUBPOPUP) ClosePopup();
        if (MenuOpen && h.Part != HP_ORB && h.Part != HP_MENU && h.Part != HP_MENU_ITEM && h.Part != HP_POPUP && h.Part != HP_SUBPOPUP)
            ToggleMenu(FALSE);                          /* its own right-click menu (Resize) leaves it open */
        if (VolOpen && h.Part != HP_VOLUME && h.Part != HP_SPEAKER) ToggleVolume(FALSE);
        if (NetFlyOpen && h.Part != HP_NETFLY && h.Part != HP_NETTRAY) ToggleNetFly(FALSE);
        if (BatFlyOpen && h.Part != HP_BATFLY && h.Part != HP_BATTRAY) ToggleBatFly(FALSE);
        if (ShAcOpen() && h.Part != HP_ACTION && h.Part != HP_CLOCK && h.Part != HP_SPEAKER) ShAcClose();
        if (h.Win && h.Part != HP_TASKBTN) { BringToFront(h.Win); DesktopFocused = FALSE; }
        if (h.Part == HP_DESKTOP || h.Part == HP_DESKICON) {
            if (!DesktopFocused) InvalidateDesktop();
            DesktopFocused = TRUE;
        }
        DeskPress = -1;
        if (h.Part == HP_DESKTOP || h.Part == HP_DESKICON) DeskMouseDown(h.Part == HP_DESKICON ? h.Element : -1);
        if (h.Part == HP_VOLUME && h.Element == 1) { DragMode = DRAG_VOLUME; SetVolumeFromY(ShMouseY); }
        if (h.Part == HP_ACTION && h.Element == 20) { DragMode = DRAG_ACSLIDER; ShAcSlide(ShMouseX); }
        if (h.Part == HP_GADGET && !(h.Element & 1)) {
            RECT gr = ShGadgetRect(h.Element / 2);
            DragMode = DRAG_GADGET; GadgetDrag = h.Element; DragDX = ShMouseX - gr.left; DragDY = ShMouseY - gr.top;
        }
        if (h.Part == HP_MENU_ITEM && h.Element == SM_THUMB) { DragMode = DRAG_MENUSCROLL; SmThumbDown(MenuRect(), ShMouseY); }
        else if (h.Part == HP_MENU_ITEM && SmDragBegin(MenuRect(), h.Element, ShMouseX, ShMouseY)) DragMode = DRAG_MENUITEM;   /* a tile */
        if (h.Part == HP_APPTRAY) AppTrayMouse(h.Element, 0x201 /* WM_LBUTTONDOWN */);
        DragStartX = ShMouseX;
        DragStartY = ShMouseY;
        DragMoved = FALSE;
        if (DragMode == DRAG_VOLUME) {
            /* the volume slider is being dragged */
        } else if (h.Part == HP_WIN_TITLE || h.Part == HP_WIN_EDGE) {
            DragMode = h.Part == HP_WIN_TITLE ? DRAG_MOVE_WIN : DRAG_RESIZE;
            DragWin = h.Win;
            DragEdges = h.Element;
            DragStartRect = h.Win->Rect;
            DragDX = ShMouseX - h.Win->Rect.left;
            DragDY = ShMouseY - h.Win->Rect.top;
        } else if (h.Part == HP_WIN_CLIENT && h.Element && h.Win->Drag) {
            DragMode = DRAG_CLIENT;
            DragWin = h.Win;
            h.Win->Drag(h.Win, h.Element, ShMouseX, ShMouseY, DRAG_BEGIN);
        }
    }
    if (m->ButtonFlags & MOUSE_LEFT_BUTTON_UP) {
        BOOLEAN wasMoving = DragMode == DRAG_MOVE_WIN || DragMode == DRAG_RESIZE;
        BOOLEAN wasFiles = DragMode == DRAG_FILES || (DragMode == DRAG_BAND && BandOn);
        BOOLEAN wasPress = DragMode == DRAG_DESKPRESS;
        BOOLEAN wasItem = DragMode == DRAG_MENUITEM;
        BOOLEAN moved = DragMoved;
        if (DragMode != DRAG_NONE) EndDrag();
        if (wasItem && MenuOpen && SmDragEnd(MenuRect(), ShMouseX, ShMouseY)) {    /* a tile moved: no click */
            HIT was = Pressed;
            Pressed = (HIT){ HP_NONE, NULL, 0 };
            LastClick = Pressed;
            InvalidateHit(was);
            UpdateHot();
            return;
        }
        /* a plain click on one of several selected icons selects just that one */
        if (wasPress && !CtrlDown && !ShiftDown && DeskPress >= 0 && DeskSelCount() > 1) { DeskSelectOnly(DeskPress); InvalidateDesktop(); }
        DeskPress = -1;
        if (wasFiles) { Pressed = (HIT){ HP_NONE, NULL, 0 }; LastClick = Pressed; UpdateHot(); return; }
        HIT h = HitTest(ShMouseX, ShMouseY);
        HIT was = Pressed;
        Pressed = (HIT){ HP_NONE, NULL, 0 };
        InvalidateHit(was);
        if (SameHit(h, was) && h.Part != HP_NONE && !(wasMoving && moved)) {
            ULONGLONG now = KeQueryTickCount();
            BOOLEAN dbl = SameHit(h, LastClick) && now - LastClickTime < ShDoubleClickMs;
            LastClick = dbl ? (HIT){ HP_NONE, NULL, 0 } : h;
            LastClickTime = now;
            ActivateHit(h, dbl, ShMouseX, ShMouseY);
        }
    }
    if (m->ButtonFlags & MOUSE_RIGHT_BUTTON_DOWN) {
        ShClicks++;
        HIT h = HitTest(ShMouseX, ShMouseY);
        if (h.Part == HP_APPTRAY) AppTrayMouse(h.Element, 0x204 /* WM_RBUTTONDOWN */);
    }
    if (m->ButtonFlags & MOUSE_RIGHT_BUTTON_UP) {
        HIT h = HitTest(ShMouseX, ShMouseY);
        if (MenuOpen && (h.Part == HP_MENU_ITEM || h.Part == HP_MENU)) {
            ClosePopup();
            if (h.Part == HP_MENU_ITEM) SmContextMenu(MenuRect(), h.Element, ShMouseX, ShMouseY);
        } else if (h.Part != HP_POPUP && h.Part != HP_SUBPOPUP && !(h.Win && BlockingDialog(h.Win))) {
            ClosePopup();
            if (MenuOpen) ToggleMenu(FALSE);
            if (VolOpen) ToggleVolume(FALSE);
            if (h.Win) { BringToFront(h.Win); DesktopFocused = FALSE; }
            if (h.Part == HP_WIN_CLIENT && h.Win->ContextMenu) {
                h.Win->ContextMenu(h.Win, h.Element, ShMouseX, ShMouseY);
            } else if (h.Part == HP_DESKTOP || h.Part == HP_DESKICON) {
                DesktopContextMenu(h.Part == HP_DESKICON ? h.Element : -1, ShMouseX, ShMouseY);
            } else if (h.Part == HP_TASKBTN && h.Element >= 0 && h.Element < TbItemCount) {
                /* Windows 7's jump list, the short of it: the program, pin or unpin, close */
                static SH_MENU_ITEM m[7];
                TB_ITEM *t = &TbItems[h.Element];
                ULONG n = 0;
                TbMenuItem = h.Element;
                TbMenuWin = h.Win;
                if (t->Prog) m[n++] = (SH_MENU_ITEM){ t->Prog->Name, DESK_NEWWINDOW, .Bold = t->N == 0 };
                if (t->Prog && !ShSetupMode)
                    m[n++] = ShIsPinnedToTaskbar(t->Prog->Exe) ? (SH_MENU_ITEM){ "Unpin this program from taskbar", DESK_UNPIN }
                                                               : (SH_MENU_ITEM){ "Pin this program to taskbar", DESK_PIN };
                if (t->N == 1) {
                    if (n) m[n++] = (SH_MENU_ITEM){ NULL, 0 };
                    m[n++] = h.Win->Minimized ? (SH_MENU_ITEM){ "Restore", DESK_RESTOREWIN, .Bold = TRUE }
                                              : (SH_MENU_ITEM){ "Minimize", DESK_MINWIN };
                    m[n++] = (SH_MENU_ITEM){ "Close window", DESK_CLOSEWIN };
                } else if (t->N > 1) {
                    if (n) m[n++] = (SH_MENU_ITEM){ NULL, 0 };
                    m[n++] = (SH_MENU_ITEM){ "Close all windows", DESK_CLOSEALL };
                }
                if (n) ShShowPopupMenu(NULL, m, n, ShMouseX, ShMouseY);
            } else if (h.Part == HP_TASKBAR || h.Part == HP_ORB || h.Part == HP_SHOWDESK) {
                static const SH_MENU_ITEM m[] = { { "Show the desktop", DESK_SHOWDESK }, { NULL, 0 }, { "Start Task Manager", DESK_TASKMGR },
                                                  { NULL, 0 }, { "Properties", DESK_TBPROPS } };
                ShShowPopupMenu(NULL, m, ARRAYSIZE(m), ShMouseX, ShMouseY);
            } else if (h.Part == HP_CLOCK) {
                static const SH_MENU_ITEM m[] = { { "Adjust date/time", DESK_DATETIME, .Bold = TRUE }, { NULL, 0 },
                                                  { "Start Task Manager", DESK_TASKMGR }, { NULL, 0 }, { "Properties", DESK_TBPROPS } };
                ShShowPopupMenu(NULL, m, ARRAYSIZE(m), ShMouseX, ShMouseY);
            } else if (h.Part == HP_APPTRAY) {
                AppTrayMouse(h.Element, 0x205 /* WM_RBUTTONUP */);
                AppTrayMouse(h.Element, 0x7B /* WM_CONTEXTMENU */);
            } else if (h.Part == HP_SPEAKER) {
                static SH_MENU_ITEM m[4];
                m[0] = (SH_MENU_ITEM){ "Volume", DESK_VOLUME, !ShSoundAvailable(), .Bold = TRUE };
                m[1] = (SH_MENU_ITEM){ "Mute", DESK_MUTE, !ShSoundAvailable(), ShGetMute() };
                m[2] = (SH_MENU_ITEM){ NULL, 0 };
                m[3] = (SH_MENU_ITEM){ "Sounds", DESK_SOUNDS };
                ShShowPopupMenu(NULL, m, 4, ShMouseX, ShMouseY);
            }
        }
    }
    if (m->ButtonFlags & MOUSE_WHEEL) {
        HIT h = HitTest(ShMouseX, ShMouseY);
        if (MenuOpen && (h.Part == HP_MENU || h.Part == HP_MENU_ITEM)) SmWheel(MenuRect(), (SHORT)m->ButtonData);
        else if (h.Win && h.Win->Wheel) h.Win->Wheel(h.Win, m->ButtonData);
    }
    UpdateHot();
}

/* ------------------------------------------------------------ auto-hide and taskbar settings */
static VOID InvalidateTaskbarBand(VOID)
{
    ShInvalidate(ShTaskbar.Top ? MakeRect(0, 0, W, TbH() + 2) : MakeRect(0, H - TbH() - 2, W, TbH() + 2));
}

static VOID UpdateAutoHide(VOID)
{
    LONG want = TbH();
    ULONGLONG now = KeQueryTickCount();
    if (ShTaskbar.AutoHide) {
        RECT tb = TaskbarRect();
        BOOLEAN edge = ShTaskbar.Top ? ShMouseY <= 1 : ShMouseY >= H - 2;
        BOOLEAN over = TbShown >= TbH() - 1 && PtInRect(&tb, ShMouseX, ShMouseY);
        BOOLEAN keep = MenuOpen || VolOpen || (PopupOpen && !PopupOwner);
        if (edge || over || keep) TbLeaveTick = now;
        else if (now - TbLeaveTick > 700) want = 2;
        else want = TbShown;
    }
    if (want == TbShown) return;
    InvalidateTaskbarBand();
    TbShown = want > TbShown ? MIN(want, TbShown + 10) : MAX(want, TbShown - 6);
    InvalidateTaskbarBand();
}

/* after Taskbar Properties: move everything that depends on the work area */
VOID ShApplyTaskbar(VOID)
{
    ShTaskbar.Small = TRUE;                 /* small icons, whatever a file says */
    if (ShTaskbar.Combine != TBC_NEVER) ShTaskbar.Combine = TBC_FULL;        /* grouped (XP) or not */
    ShTaskbar.ShowDesktop = FALSE;          /* no "Show desktop" button at the end */
    ShTaskbar.MenuStyle = SMS_DEFAULT;      /* the Start menu is the Classic one, always */
    TbShown = TbH();
    TbLeaveTick = KeQueryTickCount();
    RECT wa = ShWorkArea();
    for (int i = 0; i < WinCount; i++) {
        PSHWINDOW w = Windows[i];
        if (w->Maximized) w->Rect = wa;
        else if (w->Snapped && w->SnapR) w->Rect = SnapZoneRect(w, wa);
        else if (w->Snapped) {
            BOOLEAN left = w->Rect.left == 0;
            w->Rect = left ? MakeRect(0, wa.top, W / 2, wa.bottom - wa.top) : MakeRect(W / 2, wa.top, W - W / 2, wa.bottom - wa.top);
        } else if (w->Rect.top < wa.top) {
            LONG d = wa.top - w->Rect.top;
            w->Rect.top += d;
            w->Rect.bottom += d;
        }
    }
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* ------------------------------------------------------------ screen resolution */
/* keep a window on the screen after the resolution changes */
static VOID FitWindowToScreen(PSHWINDOW w, RECT wa)
{
    if (w->Maximized) { w->Rect = wa; return; }
    if (w->Snapped && w->SnapR) { w->Rect = SnapZoneRect(w, wa); return; }
    if (w->Snapped) {
        BOOLEAN left = w->Rect.left == 0;
        w->Rect = left ? MakeRect(0, wa.top, W / 2, wa.bottom - wa.top) : MakeRect(W / 2, wa.top, W - W / 2, wa.bottom - wa.top);
        return;
    }
    LONG ww = w->Rect.right - w->Rect.left, hh = w->Rect.bottom - w->Rect.top;
    if (!w->FixedSize) {
        ww = MIN(ww, MAX(w->MinW, wa.right - wa.left));
        hh = MIN(hh, MAX(w->MinH, wa.bottom - wa.top));
    }
    LONG x = CLAMP(w->Rect.left, wa.left, MAX(wa.left, wa.right - ww));
    LONG y = CLAMP(w->Rect.top, wa.top, MAX(wa.top, wa.bottom - hh));
    w->Rect = MakeRect(x, y, ww, hh);
}

/* VirtualBox's "Auto-resize guest display": the screen follows the VM window's size */
static ULONG SaverRunning;                  /* the kind running full screen, 0 = none */
static VOID FollowHostWindow(VOID)
{
    static ULONG seen;
    ULONG w, h, gen;
    VidGetDisplayHint(&w, &h, &gen);
    if (gen == seen || !ShAutoResize || SaverRunning || DragMode != DRAG_NONE) return;
    if (ShSetupMode || !ShProductInstalled("Apex Guest Additions")) return;   /* only with Apex Guest Additions */
    seen = gen;
    VIDEO_MODE_LIST modes;
    if (!NT_SUCCESS(ApxwQueryModes(&modes)) || !modes.AnySize) return;
    w = MIN(w, (ULONG)modes.MaxWidth);
    h = MIN(h, (ULONG)modes.MaxHeight);
    if (w < 640 || h < 480) return;
    if (NT_SUCCESS(ShChangeResolution(w, h))) DbgPrint("Shell: following the %s window, %ux%u\n", VidHostName(), w, h);
}

/* after the screen's size or its scaling changed: everything fitted to the new desktop size */
static VOID ScreenChanged(VOID)
{
    W = Apxw.Width;
    H = Apxw.Height;
    TbShown = TbH();
    RECT wa = ShWorkArea();
    for (int i = 0; i < WinCount; i++) FitWindowToScreen(Windows[i], wa);
    ShMouseX = MIN(ShMouseX, W - 1);
    ShMouseY = MIN(ShMouseY, H - 1);
    ClearDirty();
    InstallWallpaper(CurrentWallpaper(), FALSE);
}

ULONG ShDisplayScale = 100;                       /* settings.ini [Display] Scale= (Milestone 27) */
NTSTATUS ShSetDisplayScale(ULONG Percent)
{
    if (Percent == Apxw.Scale) { ShDisplayScale = Percent; return STATUS_SUCCESS; }
    ClosePopup();
    if (MenuOpen) ToggleMenu(FALSE);
    NTSTATUS st = ApxwSetScale(Percent);
    if (!NT_SUCCESS(st)) return st;
    ShDisplayScale = Percent;
    ScreenChanged();
    HwCursorImage = NULL;
    HwCursorSync();
    return STATUS_SUCCESS;
}

NTSTATUS ShChangeResolution(ULONG Width, ULONG Height)
{
    if (Width == Apxw.Video.Width && Height == Apxw.Video.Height) return STATUS_SUCCESS;
    ClosePopup();
    if (MenuOpen) ToggleMenu(FALSE);
    if (VolOpen) ToggleVolume(FALSE);
    NTSTATUS st = ApxwSetMode(Width, Height);
    if (!NT_SUCCESS(st)) return st;
    ScreenChanged();                                        /* rebuilds the wallpaper at the new size and repaints */
    DbgPrint("Shell: resolution %ux%u\n", Width, Height);
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ the screen saver */
VOID ShWantFrames(VOID) { FramesUntil = KeQueryTickCount() + 200; }
static ULONGLONG LastInput, SaverLastFrame, SaverStarted;

VOID ShStartScreenSaver(ULONG Kind)
{
    if (Kind == SS_NONE || Kind >= SS_COUNT || SaverRunning) return;
    ClosePopup();
    if (MenuOpen) ToggleMenu(FALSE);
    CursorVisible = FALSE;
    HwCursorSync();
    SaverRunning = Kind;
    SaverStarted = KeQueryTickCount();
    ShSaverBegin(Kind, Apxw.Back);
    ApxwPresent(Apxw.Back, MakeRect(0, 0, W, H));
    DbgPrint("Desktop: screen saver \"%s\" started\n", ShSaverNames[Kind]);
}

/* ------------------------------------------------------------ sleep (Milestone 35)
   The sleep button, Sleep in the Start menu or a shut lid: the screen goes black and stays so until
   a key, the mouse, the power button or the lid opening. ApexOS keeps running underneath (it has no
   S3 yet); the screen and the desktop's drawing are what sleep. */
static BOOLEAN Asleep;
static ULONGLONG AsleepSince;
static VOID StopScreenSaver(VOID);
static VOID EnterSleep(VOID)
{
    if (Asleep || LogonActive) return;
    Asleep = TRUE;
    AsleepSince = KeQueryTickCount();
    GdiSetClip(Apxw.Back, NULL);
    GdiFillRect(Apxw.Back, MakeRect(0, 0, W, H), RGB(0, 0, 0));
    ApxwPresent(Apxw.Back, MakeRect(0, 0, W, H));
    DbgPrint("Power: sleeping (screen off until a key, the mouse or the power button)\n");
}
static VOID WakeFromSleep(VOID)
{
    if (!Asleep) return;
    Asleep = FALSE;
    DbgPrint("Power: awake after %u s\n", (ULONG)((KeQueryTickCount() - AsleepSince) / 1000));
    StopScreenSaver();
    ShInvalidate(MakeRect(0, 0, W, H));
}
VOID ShSleep(VOID) { ToggleMenu(FALSE); EnterSleep(); }

static VOID StopScreenSaver(VOID)
{
    SaverRunning = 0;
    ClearDirty();
    RenderRegion(MakeRect(0, 0, W, H));
    CursorVisible = TRUE;
    HwCursorSync();
    PresentRect(MakeRect(0, 0, W, H));
}

/* ------------------------------------------------------------ signing in and out */
static SH_SETTINGS DefSettings;
static SH_TASKBAR_SETTINGS DefTaskbar;
static SH_APPEARANCE DefAppearance;
static ULONG DefSaverKind, DefSaverWait;

static VOID BeginLogon(ULONG Mode)
{
    FlushSettings();                                /* the account leaving keeps its counts */
    ClosePopup();
    ToggleMenu(FALSE);
    ToggleVolume(FALSE);
    DragMode = DRAG_NONE;
    LogonActive = TRUE;
    LogonMode = Mode;
    LogonBegin(Mode, W, H);
    CursorVisible = TRUE;
    HwCursorSync();
    ShInvalidate(MakeRect(0, 0, W, H));
    DbgPrint("Shell: %s screen\n", Mode == LOGON_LOCKED ? "locked" : Mode == LOGON_SWITCH ? "switch user" : "Welcome");
}

static VOID CloseEveryWindow(VOID)
{
    for (int i = 0; i < WinCount; i++) if (Windows[i]->Open) ShCloseWindow(Windows[i]);
}

/* load and apply the signed-in user's look: theme, wallpaper, taskbar, sounds, screen size */
static VOID ApplyUserSettings(VOID)
{
    ShSettings = DefSettings;
    ShTaskbar = DefTaskbar;
    ShAppearance = DefAppearance;
    ShSaverKind = DefSaverKind;
    ShSaverWait = DefSaverWait;
    ShSoundsDefaults();
    memset(ShProgramUses, 0, ShProgramCount * sizeof(ULONG));
    ULONG oldW = ShSavedResW, oldH = ShSavedResH;
    ShSavedResW = ShSavedResH = 0;
    ShLoadSettings();
    if (ShSavedResW && ShSavedResH && (ShSavedResW != Apxw.Video.Width || ShSavedResH != Apxw.Video.Height)) {
        if (!NT_SUCCESS(ShChangeResolution(ShSavedResW, ShSavedResH))) InstallWallpaper(CurrentWallpaper(), FALSE);
    } else {
        if (!ShSavedResW) { ShSavedResW = oldW; ShSavedResH = oldH; }
        InstallWallpaper(CurrentWallpaper(), FALSE);
    }
    ShApplyTaskbar();
    ShVolumeChanged();
    ShMakeMissingShortcuts();
    ReloadDesktop();
    ShInvalidate(MakeRect(0, 0, W, H));
}

static VOID LogonMessage(PCSTR Text, ULONG Ms)
{
    LogonSetMessage(Text);
    RenderRegion(MakeRect(0, 0, W, H));
    PresentRect(MakeRect(0, 0, W, H));
    ClearDirty();
    KeSleepMs(Ms);
}

/* the message screen with its spinner turning, for Ms (only the spinner is redrawn) */
static VOID LogonSpin(ULONG Ms)
{
    ULONGLONG end = ShTicks() + Ms;
    do {
        RECT r = LogonSpinnerRect();
        RenderRegion(r);
        PresentRect(r);
        KeSleepMs(30);
    } while (ShTicks() < end);
    ClearDirty();
}

/* From the Welcome screen to the desktop, like Windows 7: the background melts into the
   wallpaper, then the icons and the taskbar fade in on it. From = the last Welcome frame. */
static VOID RevealDesktop(PSURFACE From)
{
    UNREFERENCED_PARAMETER(From);                       /* ApexOS 2003: no dissolve; the desktop just appears */
    RenderRegion(MakeRect(0, 0, W, H));
    PresentRect(MakeRect(0, 0, W, H));
    ClearDirty();
}

VOID ShLogonFinished(int Account)
{
    {   /* Family Controls: outside the hours allowed, or the day's time used up */
        CHAR why[200];
        if (!FamilyMaySignIn(Account, why, sizeof(why))) { LogonRefuse(why); return; }
    }
    if (Account == ShCurrentAccount && LogonMode != LOGON_WELCOME) {     /* unlocked */
        LogonActive = FALSE;
        ShInvalidate(MakeRect(0, 0, W, H));
        DbgPrint("Shell: unlocked by \"%s\"\n", ShUserName);
        return;
    }
    if (ShCurrentAccount >= 0 && LogonMode != LOGON_WELCOME) {           /* someone else: sign the first user out */
        if (!CloseAllForExit()) { LogonActive = FALSE; ShInvalidate(MakeRect(0, 0, W, H)); return; }
        CloseEveryWindow();
        ShSaveSettings();
    }
    ShSelectAccount(Account);
    ShProfilesUnlocked = FALSE;
    /* "Welcome" with the spinner while the account's settings load behind it (the Welcome screen
       stays up: LogonActive keeps the desktop from being drawn yet), then the desktop fades in */
    ULONGLONG t0 = ShTicks();
    LogonSetBusy(TRUE);
    LogonMessage("Welcome", 0);
    LogonSpin(400);
    ApplyUserSettings();
    ShPlaySound(SND_LOGON);                       /* the user's scheme (the startup sound played at boot) */
    XpAfterLogon();                               /* ApexOS 2003: the first time, a balloon offers the Tour */
    ULONGLONG spent = ShTicks() - t0;
    LogonSpin(spent < 1300 ? (ULONG)(1300 - spent) : 200);
    RenderRegion(MakeRect(0, 0, W, H));
    PSURFACE welcome = GdiCreateSurface(W, H);
    if (welcome) GdiCopySurface(welcome, Apxw.Back, MakeRect(0, 0, W, H));
    LogonSetBusy(FALSE);
    LogonSetMessage(NULL);
    LogonActive = FALSE;
    RevealDesktop(welcome);
    if (welcome) GdiFreeSurface(welcome);
    DbgPrint("Shell: \"%s\" signed in (%s)\n", ShUserName, ShIsAdmin() ? "administrator" : "standard user");
    ShCrashNoticeAfterLogon();
    ShRestoreNoticeAfterLogon();
    ShRestoreWeeklyPoint();
    ShRunStartupFolders();                        /* the Startup folders (Milestone 38) */
}

/* First Boot, before Ultimate's extras are set up: the new account's folders, so their Start menu
   entries and any desktop icons land in its profile (Milestone 38) */
VOID ShFirstBootSelectUser(PCSTR Name)
{
    ShLoadIdentity();
    ShLoadAccounts();
    for (ULONG i = 0; i < ShAccountCount; i++) if (!_stricmp(ShAccounts[i].Name, Name)) { ShSelectAccount((int)i); return; }
}

/* First Boot saved the account, theme and network: sign the new account in, like Windows after OOBE */
VOID ShFirstBootDone(BOOLEAN HasPassword)
{
    UNREFERENCED_PARAMETER(HasPassword);     /* Windows signs you in once after OOBE; the password counts from the next start */
    ShFirstBoot = FALSE;
    ShLoadIdentity();
    ShLoadAccounts();
    ShSetupMode = FALSE;
    SetupLook(FALSE, FALSE);
    ShInvalidate(MakeRect(0, 0, W, H));
    if (!ShAccountCount) { ShLeaveSetupMode(); return; }
    BeginLogon(LOGON_WELCOME);                  /* ApexOS 2003: the Welcome screen, with the new account on it */
    ShApplyAppearance(TRUE);                     /* the real wallpaper behind it */
    /* ApexOS Ultimate's Apex Office and Apex Games: Setup set them up in First Boot (setup.c, Milestone 38) */
}


VOID ShLogonPower(int Cmd)
{
    if (Cmd == SM_CMD_LOGOFF) { LogOff(); return; }            /* the locked Log On box's "Log Off..." */
    LogonActive = FALSE;
    if (Cmd == SM_CMD_RESTART) DoRestart(); else DoShutdown();
    LogonActive = TRUE;
}

static VOID LogOff(VOID)
{
    if (!CloseAllForExit()) return;
    CloseEveryWindow();
    ShSaveSettings();
    DbgPrint("Shell: \"%s\" logged off\n", ShUserName);
    ShPlaySound(SND_LOGOFF);                      /* while "Logging off..." shows; not the Exit ApexOS sound */
    ULONG ms = ShSoundLengthMs(SND_LOGOFF);
    /* the desktop fades into "Logging off..." */
    RenderRegion(MakeRect(0, 0, W, H));
    PSURFACE desk = GdiCreateSurface(W, H), fade = GdiCreateSurface(W, H);
    if (desk) GdiCopySurface(desk, Apxw.Back, MakeRect(0, 0, W, H));
    LogonActive = TRUE;
    LogonMode = LOGON_WELCOME;
    LogonBegin(LOGON_WELCOME, W, H);
    LogonSetBusy(TRUE);
    LogonSetMessage("Logging off...");
    RenderRegion(MakeRect(0, 0, W, H));
    if (desk && fade && FALSE)                    /* ApexOS 2003: no fade into "Logging off..." */
        for (ULONG i = 1; i <= 10; i++) {
            GdiCrossfade(fade, desk, Apxw.Back, i * 256 / 10);
            ApxwPresent(fade, MakeRect(0, 0, W, H));
            KeSleepMs(25);
        }
    if (desk) GdiFreeSurface(desk);
    if (fade) GdiFreeSurface(fade);
    PresentRect(MakeRect(0, 0, W, H));
    LogonSpin(MAX(900u, MIN(ms + 200, 3000u)));
    LogonSetBusy(FALSE);
    LogonSetMessage(NULL);
    ShCurrentAccount = -1;
    BeginLogon(LOGON_WELCOME);
}

/* the "secure desktop": a dimmed picture of the screen, and only the prompt takes input */
VOID ShUacShow(BOOLEAN On)
{
    if (On) {
        ClosePopup();
        ToggleMenu(FALSE);
        ToggleVolume(FALSE);
        DragMode = DRAG_NONE;
        Flush();
        PSURFACE b = GdiCreateSurface(W, H);
        if (!b) return;
        GdiCopySurface(b, Apxw.Back, MakeRect(0, 0, W, H));
        GdiFillRect(b, MakeRect(0, 0, W, H), ARGB(150, 0, 0, 0));
        UacBack = b;
    } else if (UacBack) {
        GdiFreeSurface(UacBack);
        UacBack = NULL;
    }
    ShInvalidate(MakeRect(0, 0, W, H));
}

VOID ShAccountsChanged(VOID)
{
    ShSaveAccounts();
    if (ShCurrentAccount >= 0) ShSelectAccount(ShCurrentAccount);
    ShInvalidateStartMenu();
    InvalidateTaskbar();
}

/* ------------------------------------------------------------ the thread */

/* ------------------------------------------------------------ what Narrator reads (Milestone 37) */
static PSHWINDOW NarrLastTop;
VOID ShNarratorSpoken(PSHWINDOW w) { NarrLastTop = w; }

static VOID SayMenuItem(const SH_MENU_ITEM *m)
{
    if (!m->Text) return;
    CHAR t[96];
    ULONG n = 0;
    for (PCSTR p = m->Text; *p && n + 3 < sizeof(t); p++) {
        if (*p == '\t') { t[n++] = ','; t[n++] = ' '; } else if (*p != '&') t[n++] = *p;
    }
    t[n] = 0;
    ShSpeakf("%s%s%s%s", t, m->Sub ? ", submenu" : "", m->Checked ? ", checked" : "", m->Disabled ? ", unavailable" : "");
}

static VOID NarratorPoll(VOID)
{
    static int lastPopup = -2, lastSub = -2, lastTask = -2;
    static BOOLEAN lastMenu;
    if (!ShNarratorOn) return;
    PSHWINDOW top = DesktopFocused ? NULL : TopWindow();
    if (top != NarrLastTop) {
        NarrLastTop = top;
        if (top) ShSpeakf("%s, window", top->Title && *top->Title ? top->Title : "Untitled");
        else if (!MenuOpen) ShSpeak("Desktop");
    }
    if (MenuOpen != lastMenu) { lastMenu = MenuOpen; if (MenuOpen) ShSpeak("Start menu. Type to search."); }
    if (PopupOpen) {
        if (PopupHot != lastPopup) { lastPopup = PopupHot; if (PopupHot >= 0 && (ULONG)PopupHot < PopupCount) SayMenuItem(&PopupItems[PopupHot]); }
        if (SubHot != lastSub) { lastSub = SubHot; if (SubHot >= 0 && (ULONG)SubHot < SubCount) SayMenuItem(&SubItems[SubHot]); }
    } else lastPopup = lastSub = -2;
    int task = Hot.Part == HP_TASKBTN ? Hot.Element : -1;
    if (task != lastTask) {
        lastTask = task;
        if (task >= 0 && task < TbItemCount) {
            TB_ITEM *t = &TbItems[task];
            if (t->N == 1 && t->Win[0]->Title) ShSpeakf("%s, taskbar button", t->Win[0]->Title);
            else ShSpeakf("%s, %d window%s", t->Prog ? t->Prog->Name : "Program", t->N, t->N == 1 ? "" : "s");
        }
    }
}

/* ------------------------------------------------------------ a built-in program that faults (Milestone 35)
 * The desktop's programs run in the kernel, so a bad pointer in one of them used to stop the computer.
 * Now a fault in the Desktop thread jumps back to the top of its loop; the windows whose code was on
 * the stack (a frame in their Paint, Click, Key, Tick... function) are closed, like "stopped working"
 * on Windows, and a report goes to C:\ApexOS\Logs. A fault with interrupts off or the IRQL raised, or
 * the third in a minute, still stops the computer: then something underneath is broken. */
/* kernel/ke/interrupt.c: a fault in kernel code the shell may recover from; TRUE = Tf now resumes elsewhere */
extern BOOLEAN (*KiShellFaultHandler)(PKTRAP_FRAME Tf, ULONG Code, ULONG_PTR Address);
static PVOID ShRecoverBuf[5];
static volatile BOOLEAN ShRecoverArmed;
static PKTHREAD ShDesktopKThread;
static struct { ULONG Code; ULONG_PTR Address, Pc; ULONGLONG Frames[16]; ULONG FrameCount; } ShFault;
static ULONGLONG ShFaultTimes[3];

static VOID ShRecoverStub(VOID) { __builtin_longjmp(ShRecoverBuf, 1); }

static BOOLEAN ShellFault(PKTRAP_FRAME Tf, ULONG Code, ULONG_PTR Address)
{
    if (!ShRecoverArmed || KeGetCurrentThread() != ShDesktopKThread || KeGetCurrentIrql() != PASSIVE_LEVEL ||
        !(Tf->EFlags & 0x200) || KeBugCheckInProgress)
        return FALSE;
    ULONGLONG now = KeQueryTickCount();
    if (ShFaultTimes[0] && now - ShFaultTimes[0] < 60000) return FALSE;        /* the third in a minute */
    ShFaultTimes[0] = ShFaultTimes[1]; ShFaultTimes[1] = ShFaultTimes[2]; ShFaultTimes[2] = now;
    ShRecoverArmed = FALSE;
    ShFault.Code = Code;
    ShFault.Address = Address;
#ifdef __x86_64__
    ShFault.Pc = Tf->Rip;
    ShFault.FrameCount = KeCaptureStack(Tf->Rsp, Tf->Rip, ShFault.Frames, 16);
    Tf->Rsp = ((Tf->Rsp - 256) & ~(ULONG_PTR)15) - 8;     /* as if ShRecoverStub had been called */
    Tf->Rip = (ULONG_PTR)ShRecoverStub;
#else
    ShFault.Pc = Tf->Eip;
    ShFault.FrameCount = KeCaptureStack((ULONG_PTR)&Tf->HardwareEsp, Tf->Eip, ShFault.Frames, 16);
    Tf->Eip = (ULONG_PTR)ShRecoverStub;
#endif
    Tf->EFlags &= ~0x400u;
    return TRUE;
}

static BOOLEAN WindowOnStack(PSHWINDOW w)
{
    const PVOID fns[] = { (PVOID)w->Paint, (PVOID)w->HitTest, (PVOID)w->Click, (PVOID)w->Drag, (PVOID)w->Key, (PVOID)w->Wheel,
                          (PVOID)w->Tick, (PVOID)w->Opened, (PVOID)w->ContextMenu, (PVOID)w->MenuCommand, (PVOID)w->QueryClose };
    for (ULONG k = 0; k < ShFault.FrameCount; k++) {
        ULONG_PTR f = k == 0 ? (ULONG_PTR)ShFault.Frames[0] + 1 : (ULONG_PTR)ShFault.Frames[k];   /* frame 0 is the faulting instruction */
        ULONG_PTR start = KeFunctionStart(f);
        if (!start) continue;
        for (ULONG i = 0; i < ARRAYSIZE(fns); i++) if (fns[i] && (ULONG_PTR)fns[i] == start) return TRUE;
    }
    return FALSE;
}

static VOID AfterShellFault(VOID)
{
    CHAR names[160] = "", sym[96], line[200];
    ULONG closed = 0;
    for (int i = 0; i < WinCount; i++) {
        PSHWINDOW w = Windows[i];
        if (!w->Open || !WindowOnStack(w)) continue;
        if (closed < 3) {
            ULONG n = (ULONG)strlen(names);
            _snprintf(names + n, sizeof(names) - n, "%s%s", n ? ", " : "", w->Title ? w->Title : "a window");
        }
        closed++;
        w->ModalChild = NULL;
        ShCloseWindow(w);
    }
    KeLookupSymbol(ShFault.Pc, sym, sizeof(sym));
    DbgPrint("Shell: fault %08x at %s (address %p) in the Desktop thread: %s\n", ShFault.Code, sym, (PVOID)ShFault.Address,
             closed ? names : "no program's window on the stack; the desktop carried on");
    DragMode = DRAG_NONE;
    ClosePopup();
    ShInvalidate(MakeRect(0, 0, W, H));
    InvalidateTaskbar();

    /* the report */
    static CHAR rep[2048];
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    ULONG n = (ULONG)_snprintf(rep, sizeof(rep),
        "ApexOS 2003 program error report\r\n===========================\r\n\r\n"
        "When:     %04u-%02u-%02u %02u:%02u:%02u\r\n"
        "Program:  %s\r\n"
        "Error:    0x%08X at %s, address %p\r\n\r\nThe stack, innermost first:\r\n",
        tf.Year, tf.Month, tf.Day, tf.Hour, tf.Minute, tf.Second, closed ? names : "the desktop (nothing was closed)",
        ShFault.Code, sym, (PVOID)ShFault.Address);
    for (ULONG k = 0; k < ShFault.FrameCount && n + 100 < sizeof(rep); k++) {
        if (k) KeLookupReturnAddress((ULONG_PTR)ShFault.Frames[k], sym, sizeof(sym)); else KeLookupSymbol((ULONG_PTR)ShFault.Frames[k], sym, sizeof(sym));
        n += (ULONG)_snprintf(rep + n, sizeof(rep) - n, "  %2u  %p  %s\r\n", k, (PVOID)(ULONG_PTR)ShFault.Frames[k], sym);
    }
    CHAR path[64];
    WCHAR wpath[64];
    _snprintf(path, sizeof(path), "C:\\ApexOS\\Logs\\APPERR-%04u%02u%02u-%02u%02u%02u.LOG", tf.Year, tf.Month, tf.Day, tf.Hour, tf.Minute, tf.Second);
    RtlAnsiToUnicode(wpath, ARRAYSIZE(wpath), path);
    HANDLE h;
    BOOLEAN saved = FALSE;
    if (!FromDisc) {
        if (NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS\\Logs", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        saved = NT_SUCCESS(IoWriteWholeFile(wpath, rep, n));
    }
    _snprintf(line, sizeof(line), "%s stopped working and was closed (0x%08X at %s).%s%s", closed ? names : "The desktop",
              ShFault.Code, sym, saved ? " Report: " : "", saved ? path : "");
    KdLogEvent(KD_EVENT_ERROR, "Application Error", line);

    static CHAR text[400];
    if (closed)
        _snprintf(text, sizeof(text), "%s stopped working, so ApexOS 2003 closed it. The rest of the computer is fine; "
                  "anything it hadn't saved is lost.%s%s", names, saved ? "\n\nThe report is in " : "", saved ? path : "");
    else
        _snprintf(text, sizeof(text), "The desktop hit a problem and recovered. If it keeps happening, restart the computer.%s%s",
                  saved ? "\n\nThe report is in " : "", saved ? path : "");
    static const PCSTR ok[] = { "OK" };
    ShMessageBox(NULL, closed ? "Program stopped working" : "ApexOS 2003", text, MB_ICON_ERROR, ok, 1, 0, 0, NULL, NULL);
}

VOID DesktopThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    W = Apxw.Width;
    H = Apxw.Height;
    SafeMode = KeHasBootOption("/SAFEMODE");
    ShMouseX = W / 2 + 140;
    ShMouseY = H / 2 + 80;
    FromDisc = KeHasBootOption("/BOOTMEDIA=CD");
    ShLoadDiscEdition();                                   /* which edition's disc (or installed from it) */
    ShLoadIcons();
    HwCursor = VidHasCursor() && Apxw.Cursor && Apxw.Cursor->Width <= 64 && Apxw.Cursor->Height <= 64;
    if (HwCursor) DbgPrint("Shell: the adapter draws the mouse pointer\n");
    ShProgramsInitialize();
    DefSettings = ShSettings;
    DefTaskbar = ShTaskbar;
    DefAppearance = ShAppearance;
    DefSaverKind = ShSaverKind;
    DefSaverWait = ShSaverWait;
    ShLoadIdentity();
    if (!FromDisc) ShLoadAccounts();                       /* the disc runs without accounts, like Windows Setup */
    int autoLogon = ShAccountCount ? ShAutoLogonAccount() : -1;
    if (autoLogon >= 0) ShSelectAccount(autoLogon);
    if (!FromDisc) ShLoadSettings();                   /* Setup always starts fresh: Fluent, 1024 x 768, its own background */
    else strcpy(ShSettingsStatus, "Setup: default settings");
    TbShown = TbH();
    IoGetDeviceObjectPointer(L"\\Device\\KeyboardClass0", &KbdDev);
    IoGetDeviceObjectPointer(L"\\Device\\PointerClass0", &MouDev);
    SysCheckInitialize();
    ExplorerInitialize();
    PersonalizeInitialize();
    ControlPanelInitialize();
    AdminToolsInitialize();
    SecurityInitialize();
    TaskManagerInitialize();
    UserAccountsInitialize();
    GarbageInitialize();
    PaintInitialize();
    SolitaireInitialize();
    Games99Initialize();                         /* Apex99: FreeCell, Mahjong, War */
    XpExtrasInitialize();                        /* ApexOS 2003: Apex Update, Security Center, Help and Support, the Tour */
    SearchCompInitialize();                      /* ApexOS 2003: the Search Companion */
    FastWizInitialize();                         /* ApexOS 2003: the Files and Settings Transfer Wizard */
    CdWizInitialize();                           /* ApexOS 2003: CD writing */
    MailInitialize();                            /* Apex99: Apex Mail */
    HardwareInitialize();
    FontViewInitialize();
    DesktopThemesInitialize();                   /* Apex99: Apex97's Desktop Themes */                        /* Apex99: OpenType fonts */                        /* Apex99: Device Manager, Keyboard, Add/Remove Hardware */
    MediaPlayerInitialize();
    PinballInitialize();
    PhotosInitialize();
    BrowserInitialize();
    NetworkInitialize();
    AppWizInitialize();
    ShGameInitialize();
    HostInitialize();
    AudStreamInitialize();
    DisplayInitialize();
    TaskbarPropsInitialize();
    DateTimeInitialize();
    ClipHistoryInitialize();
    VdeskInitialize();
    SearchInitialize();
    QuickLookInitialize();
    AccessInitialize();
    MousePropsInitialize();
    SpeechInitialize();
    GameCtlInitialize();
    PrintersInitialize();
    FirewallInitialize();
    AutoPlayInitialize();
    SystemRestoreInitialize();
    ThemeCreatorInitialize();
    ApxVerInitialize();
    AppearanceInitialize();
    ScreenSaverInitialize();
    NotepadInitialize();
    CmdInitialize();
    MineInitialize();
    SetupInitialize();
    ComDlgInitialize();
    SoundsInitialize();
    LogonStyleInitialize();
    FileOpsInitialize();
    ApexZipInitialize();
    IpcInitialize();
    DrivePropsInitialize();
    FilePropsInitialize();
    MediaCenterInitialize();
    ServerInitialize();
    SysAdminInitialize();
    RdpInitialize();                                  /* Milestone 38: Enterprise's and Embedded's programs */
    ItToolsInitialize();
    PosInitialize();
    ClassroomInitialize();
    ShSoundsInitialize();
    ShRegisterWindow(&DrivePropsWindow);
    ShRegisterWindow(&FilePropsWindow);
    ShRegisterWindow(&MediaCenterWindow);
    ShRegisterWindow(&FileOpWindow);
    ShRegisterWindow(&SoundsWindow);
    ShRegisterWindow(&LogonStyleWindow);
    ShRegisterWindow(&SetupWindow);
    ShRegisterWindow(&MineWindow);
    ShRegisterWindow(&CmdWindow);
    ShRegisterWindow(&NotepadWindow);
    ShRegisterWindow(&PersonalizeWindow);
    ShRegisterWindow(&ControlPanelWindow);
    ShRegisterWindow(&TaskManagerWindow);
    ShRegisterWindow(&UserAccountsWindow);
    ShRegisterWindow(&GarbageWindow);
    ShRegisterWindow(&PaintWindow);
    ShRegisterWindow(&SolitaireWindow);
    ShRegisterWindow(&MediaPlayerWindow);
    ShRegisterWindow(&PinballWindow);
    ShRegisterWindow(&PhotosWindow);
    ShRegisterWindow(&BrowserWindow);
    ShRegisterWindow(&BrowserOptionsWindow);
    ShRegisterWindow(&NetworkWindow);
    ShRegisterWindow(&AdminToolsWindow);
    ShRegisterWindow(&SecurityWindow);
    ShRegisterWindow(&AppWizWindow);
    ShRegisterWindow(&DisplayWindow);
    ShRegisterWindow(&TaskbarPropsWindow);
    ShRegisterWindow(&DateTimeWindow);
    ShRegisterWindow(&ClipHistoryWindow);
    ShRegisterWindow(&TaskViewWindow);       /* Milestones 36-38: these were missing from the rebuild, so */
    ShRegisterWindow(&MultitaskWindow);      /* Task View, Multitasking, Apex Search, Quick Look, the */
    ShRegisterWindow(&SearchWindow);         /* On-Screen Keyboard, the Ease of Access Center and Apex */
    ShRegisterWindow(&QuickLookWindow);      /* Firewall never came up */
    ShRegisterWindow(&OskWindow);
    ShRegisterWindow(&EaseWindow);
    ShRegisterWindow(&MousePropsWindow);
    ShRegisterWindow(&SpeechWindow);
    ShRegisterWindow(&GameCtlWindow);
    ShRegisterWindow(&PrintersWindow);
    ShRegisterWindow(&PrintDlgWindow);
    ShRegisterWindow(&FirewallWindow);
    ShRegisterWindow(&SystemRestoreWindow);
    ShRegisterWindow(&ThemeCreatorWindow);
    ShRegisterWindow(&ApxVerWindow);
    ShRegisterWindow(&BackgroundWindow);
    ShRegisterWindow(&WindowColorWindow);
    ShRegisterWindow(&ScreenSaverWindow);
    ShRegisterWindow(&ExplorerWindow);
    ShRegisterWindow(&SysCheckWindow);
    ShRegisterWindow(&ServerManagerWindow);
    ShRegisterWindow(&SysAdminWindow);
    ShRegisterWindow(&RdpWindow);
    ShRegisterWindow(&InventoryWindow);
    ShRegisterWindow(&PolicyWindow);
    ShRegisterWindow(&PosWindow);
    ShRegisterWindow(&ClassroomWindow);
    ShRegisterWindow(&ClassSettingsWindow);
    ShRegisterWindow(&ServerConnectWindow);
    if (!FromDisc && ShEffectiveEdition() == ED_SERVER) ServerStartRoles();   /* ApexOS Server: the roles start with it */
    RdpStartHost();                                   /* Enterprise: Remote Desktop, if it's allowed */
    ClassStartAgent();                                /* Student: its teacher can see it (Milestone 39) */
    HalQueryRealTimeClock(&Now);

    /* the saved screen resolution (the boot screens run at the loader's 1024 x 768) */
    BOOLEAN resized = FALSE;
    if (ShDisplayScale != 100) ApxwSetScale(ShDisplayScale);   /* display scaling (Milestone 27): before the mode, which keeps it */
    if (ShSavedResW && ShSavedResH && (ShSavedResW != Apxw.Video.Width || ShSavedResH != Apxw.Video.Height) &&
        NT_SUCCESS(ApxwSetMode(ShSavedResW, ShSavedResH))) {
        W = Apxw.Width;
        H = Apxw.Height;
        TbShown = TbH();
        RECT wa = ShWorkArea();
        for (int i = 0; i < WinCount; i++) FitWindowToScreen(Windows[i], wa);
        ShMouseX = W / 2 + 140;
        ShMouseY = H / 2 + 80;
        resized = TRUE;
        PSURFACE nb = GdiCreateSurface(W, H);
        if (nb) { GdiFreeSurface(Apxw.WallBlur); Apxw.WallBlur = nb; }
    }
    /* the saved theme's wallpaper, or your own (the boot splash used the built-in Aurora) */
    if (resized || ShSettings.Theme != 0 || ShAppearance.WallSource != WS_THEME) {
        PSURFACE wp = CurrentWallpaper();
        if (wp) {
            GdiFreeSurface(Apxw.Wallpaper);
            Apxw.Wallpaper = wp;
            GdiBoxBlur(Apxw.WallBlur, wp, 10, 3);
        } else {
            ShSettings.Theme = 0;
        }
    }
    ShComputeColors();
    Desk = ExAllocatePoolZero(NonPagedPool, sizeof(DESK_ITEM) * MAX_DESK, 'kseD');
    OldDesk = ExAllocatePoolZero(NonPagedPool, sizeof(DESK_ITEM) * MAX_DESK, 'kseD');
    if (!FromDisc) ShMakeMissingShortcuts();
    ReloadDesktop();
    BOOLEAN upFinish = !FromDisc && SetupUpgradeFinishPending();    /* ApexOS 2003: an upgrade from the running ApexOS, after its restart */
    BOOLEAN guiSetup = !FromDisc && !upFinish && SetupGuiPending();     /* Apex99: the Setup Wizard, after the text screens' restart */
    BOOLEAN firstBoot = !FromDisc && !guiSetup && !upFinish && ShFirstBoot && !ShAccountCount;
    if (FromDisc || firstBoot || guiSetup || upFinish) SetupLook(TRUE, FromDisc);   /* the disc's Setup in 16 colours, nothing animated */
    if (upFinish) {
        ShSetupMode = TRUE;
        {   /* Setup's screens in the colours Apex99 was set to (16 unless its user chose more) */
            ULONG c = SetupUpgradeColors();
            ShDepthOverride = c >= ShColorDepth ? 0 : c;
            ShComputeColors();
        }
        InstallWallpaper(SetupUpgradeFinishStage() >= 2 ? SetupBuildToyBackground(W, H, "Setup") : SetupBuildBackground(W, H), FALSE);
        SetupBeginUpgradeFinish();
    } else if (FromDisc) {                                       /* like booting a Windows disc: the Setup environment */
        ShSetupMode = TRUE;
        InstallWallpaper(SetupBuildBackground(W, H), FALSE);
        SetupStartTextMode();                             /* Apex99: Windows 2000's blue text screens first, then the wizard */
    } else if (guiSetup) {
        ShSetupMode = TRUE;
        InstallWallpaper(SetupBuildToyBackground(W, H, "Setup"), FALSE);
        SetupBeginGuiPhase();
    } else if (firstBoot) {                               /* installed, never started: the OOBE (ApexOS 2003: oobe.c) */
        ShSetupMode = TRUE;
        InstallWallpaper(SetupBuildToyBackground(W, H, NULL), FALSE);
        OobeBegin();
    }
    if (ShAccountCount && autoLogon < 0 && !guiSetup && !upFinish) BeginLogon(LOGON_WELCOME);
    else if (autoLogon >= 0) DbgPrint("Shell: \"%s\" signed in automatically\n", ShUserName);
    if (!ShSetupMode) ShRunStartupPrograms();         /* installed services: Apex Guest Additions */

    RenderRegion(MakeRect(0, 0, W, H));
    ClearDirty();
    PSURFACE fade = GdiCreateSurface(W, H);
    if (!ShSetupMode) ShPlaySound(SND_STARTUP);           /* not in Setup or First Boot: like Windows, the sound is for the desktop */
    if (fade && FALSE) {                                  /* Apex99: no fade (Windows 2000's desktop just appears) */
        for (ULONG t = 16; t <= 256; t += 24) {
            GdiCrossfade(fade, Apxw.Scratch, Apxw.Back, t);
            ApxwPresent(fade, MakeRect(0, 0, W, H));
            KeSleepMs(16);
        }
        GdiFreeSurface(fade);
    }
    CursorVisible = TRUE;
    HwCursorSync();
    PresentRect(MakeRect(0, 0, W, H));
    DbgPrint("Desktop: ready, theme \"%s\"\n", ShThemes[ShSettings.Theme].Name);
    if (!ShSetupMode && !LogonActive) ShRunStartupFolders();   /* signed in automatically (or no accounts): the Startup folders now */
    if (ShAccelerate3d && !Vid3dEnableDesktop(TRUE, (ULONG)W, (ULONG)H)) DbgPrint("Desktop: 3D: %s\n", Vid3dStatus());

    KEYBOARD_INPUT_DATA kbuf[16];
    MOUSE_INPUT_DATA mbuf[32];
    KEVENT kev, mev;
    IO_STATUS_BLOCK kio, mio;
    PIRP kirp = NULL, mirp = NULL;
    KeInitializeEvent(&kev, NotificationEvent, FALSE);
    KeInitializeEvent(&mev, NotificationEvent, FALSE);
    volatile ULONGLONG lastSecond = 0, lastPower = 0;
    ULONG SeenWlanGen = 0;
    ShDesktopKThread = KeGetCurrentThread();
    KiShellFaultHandler = ShellFault;
    for (;;) {
        if (__builtin_setjmp(ShRecoverBuf)) AfterShellFault();      /* a program faulted: back here (Milestone 35) */
        ShRecoverArmed = TRUE;
        if (KbdDev && !kirp) {
            KeClearEvent(&kev);
            kirp = IoBuildSynchronousFsdRequest(IRP_MJ_READ, KbdDev, kbuf, sizeof(kbuf), NULL, &kev, &kio);
            if (kirp && IoCallDriver(KbdDev, kirp) != STATUS_PENDING) KeSetEvent(&kev, 0, FALSE);
        }
        if (MouDev && !mirp) {
            KeClearEvent(&mev);
            mirp = IoBuildSynchronousFsdRequest(IRP_MJ_READ, MouDev, mbuf, sizeof(mbuf), NULL, &mev, &mio);
            if (mirp && IoCallDriver(MouDev, mirp) != STATUS_PENDING) KeSetEvent(&mev, 0, FALSE);
        }
        PVOID objs[3] = { &kev, &mev, ShGameWakeEvent() };
        LARGE_INTEGER timeout;
        timeout.QuadPart = KE_MS_TO_RELATIVE(SaverRunning ? 20 : KeQueryTickCount() < FramesUntil ? 8 : 50);
        KeWaitForMultipleObjects(objs[2] ? 3 : 2, objs, WaitAny, UserRequest, KernelMode, FALSE, &timeout, NULL);

        BOOLEAN input = FALSE;
        ULONGLONG inputStart = KeQueryTickCount();
        if (kirp && KeReadStateEvent(&kev)) {
            ULONG n = (ULONG)kirp->IoStatus.Information / sizeof(KEYBOARD_INPUT_DATA);
            IoFreeIrp(kirp);
            kirp = NULL;
            if (n) input = TRUE;
            /* input that wakes the screen saver is swallowed, like Windows (key releases don't wake it) */
            if (SaverRunning) {
                BOOLEAN press = FALSE;
                for (ULONG i = 0; i < n; i++) if (!(kbuf[i].Flags & KEY_BREAK)) press = TRUE;
                for (ULONG i = 0; i < n; i++) {           /* keep the modifier state right */
                    USHORT c = kbuf[i].MakeCode;
                    BOOLEAN up = (kbuf[i].Flags & KEY_BREAK) != 0;
                    if (c == 0x2A || c == 0x36) ShiftDown = !up;
                    else if (c == 0x1D) CtrlDown = !up;
                    else if (c == 0x38) AltDown = !up;
                }
                if (press) StopScreenSaver();
            }
            else if (!ClassBlocksLocalInput()) for (ULONG i = 0; i < n; i++) HandleKey(&kbuf[i]);   /* not while the teacher has locked it */
        }
        if (mirp && KeReadStateEvent(&mev)) {
            ULONG n = (ULONG)mirp->IoStatus.Information / sizeof(MOUSE_INPUT_DATA);
            IoFreeIrp(mirp);
            mirp = NULL;
            if (n) input = TRUE;
            if (SaverRunning) {
                /* ignore the first moments, so the click on Preview doesn't end it straight away */
                if (KeQueryTickCount() - SaverStarted > 600) StopScreenSaver();
            }
            else if (!ClassBlocksLocalInput()) for (ULONG i = 0; i < n; i++) HandleMouse(&mbuf[i]);
        }
        if (input) SlowFrame("a click or key (and what it opened)", MakeRect(ShMouseX, ShMouseY, 0, 0), inputStart);
        ULONGLONG tick = KeQueryTickCount();
        if (input || !LastInput) LastInput = tick;
        if (SaverRunning) {
            if (tick - SaverLastFrame >= 40) {
                SaverLastFrame = tick;
                ShSaverFrame(Apxw.Back);
                ApxwPresent(Apxw.Back, MakeRect(0, 0, W, H));
            }
            continue;
        }
        if (ShSaverKind != SS_NONE && !ShSetupMode && tick - LastInput >= (ULONGLONG)ShSaverWait * 60000 && DragMode == DRAG_NONE) {     /* (never during Setup) */
            ShStartScreenSaver(ShSaverKind);
            continue;
        }
        /* the power and sleep buttons and the lid (Milestone 35) */
        ULONG button = HalAcpiPollButtons();
        if (button && Asleep) WakeFromSleep();
        else if (button == 1 && !ShSetupMode) {
            DbgPrint("Power: the power button was pressed: shutting down\n");
            if (CloseAllForExit()) DoShutdown();
        } else if (button == 2 && !ShSetupMode) EnterSleep();
        if (input && Asleep) WakeFromSleep();
        if (tick - lastPower >= 1000) {
            lastPower = tick;
            ULONG pw = PwTick();
            if (pw & PW_CHANGED) { ShInvalidate(BatTrayRect()); if (BatFlyOpen) ShInvalidate(BatFlyRect()); }
            if (pw & PW_LID_OPENED) WakeFromSleep();
            else if ((pw & PW_LID_SHUT) && !ShSetupMode) EnterSleep();
            PwBrightnessChanged();
        }
        if (Asleep) continue;
        NarratorPoll();                                 /* what changed on the screen, read out (Milestone 37) */
        if (RdpPumpInput()) input = TRUE;               /* Remote Desktop's pointer and keys (Milestone 38) */
        if (ClassPump()) input = TRUE;                  /* the teacher's (Classroom, Milestone 39) */
        {
            static BOOLEAN wasAnimating;
            BOOLEAN animating = MenuAnimating();
            if (animating) { if (!MenuAnimFast()) ShInvalidate(MenuAnimArea()); ShWantFrames(); }
            else if (wasAnimating) ShInvalidate(InflateRectR(MenuRect(), 12));    /* once more at the end: the menu itself */
            wasAnimating = animating;
            if (MenuOpen && SmTick(MenuRect())) ShWantFrames();                    /* the Start screen's own animations */
        }
        if (LogonActive && LogonNeedsFrame()) {         /* the lock screen lifting, its clock, a refusal timing out */
            ShInvalidate(MakeRect(0, 0, W, H));
            ShWantFrames();
        }
        ShGameDesktopTick();
        HostDesktopTick();
        ShVdTick(ShSetupMode || LogonActive || DragMode != DRAG_NONE || MenuOpen || PopupOpen || FullWin != NULL);
        if (!ShSetupMode && !LogonActive) { PreviewTick(); SnapLayoutTick(); ShGadgetsTick(); }
        if (NetFlyOpen && NfChanged()) InvalidateNetFly();
        else if (!NetFlyOpen && WlanGeneration != SeenWlanGen) { SeenWlanGen = WlanGeneration; ShInvalidate(NetTrayRect()); }
        if (PopupShownAt) {                             /* the menu fading in: once more after it ends, at full strength */
            if (PopupFading()) { if (!PopupFadeFast()) ShInvalidate(PopupBounds()); ShWantFrames(); }
            else { ShInvalidate(PopupBounds()); PopupShownAt = 0; }
        }
        for (int i = 0; i < WinCount; i++)
            if (Windows[i]->Open && Windows[i]->Tick) Windows[i]->Tick(Windows[i]);
        ShFileOpsTick();
        ShZipJobTick();
        if (!ShSetupMode) {
            static ULONGLONG lastFamily;                  /* Family Controls' time limits */
            if (tick - lastFamily >= 1000) { lastFamily = tick; FamilyTick(LogonActive); }
        }
        if (!ShSetupMode) UpdateAutoHide();

        ULONGLONG now = KeQueryTickCount();
        if (SettingsDueAt && now >= SettingsDueAt && !input) FlushSettings();
        if (Balloon.Open && now > Balloon.Until) CloseBalloon();
        if (now - lastSecond >= 1000) {
            lastSecond = now;
            USHORT oldMinute = Now.Minute;
            HalQueryRealTimeClock(&Now);
            if (Now.Minute != oldMinute) ShInvalidate(ClockRect());
            if (NetGeneration != NetStateGen) { UpdateNetState(); InvalidateTaskbar(); }
            FollowHostWindow();
            if (!ShSetupMode) DtTick();                       /* daylight saving time and internet time (Milestone 36) */
        }
        if (!AnimStep()) Flush();          /* the rest waits while a window animates */
    }
}

/* the windows on the screen changed with a virtual desktop switch (vdesk.c, Milestone 36) */
VOID ShDesktopChanged(VOID)
{
    PvClose();
    PSHWINDOW top = TopWindow();
    if (top && !ShOnCurrentDesk(top)) DesktopFocused = TRUE;
    ShInvalidate(MakeRect(0, 0, W, H));
}

/* a hot corner's action (HC_*) */
VOID ShRunHotCorner(ULONG Action)
{
    switch (Action) {
    case HC_TASKVIEW: ToggleMenu(FALSE); ShShowTaskView(); break;
    case HC_DESKTOP: ShowDesktop(); break;
    case HC_START: ToggleMenu(!MenuOpen); break;
    case HC_ACTION: ShAcShow(0); break;
    case HC_SAVER: if (ShSaverKind != SS_NONE) ShStartScreenSaver(ShSaverKind); break;
    case HC_LOCK: ShPowerCommand(SM_CMD_LOCK); break;
    default: break;
    }
}

/* Milestone 32: which of Computer, the user's folder, File Explorer and the Garbage Bin the desktop shows */
VOID ShSetDesktopIcons(ULONG Icons)
{
    ShSettings.DeskIcons = Icons & 15;
    ReloadDesktop();
    ShSaveSettings();
}

/* text broken into lines that fit Width; returns the baseline after the last line (Milestone 32) */
LONG ShDrawWrapped(PSURFACE s, PAPXFONT F, LONG x, LONG y, LONG Width, PCSTR Text, ULONG Color, LONG MaxLines)
{
    ULONG len = (ULONG)strlen(Text), at = 0;
    LONG lines = 0;
    while (at < len && lines < MaxLines) {
        ULONG fit = 0, lastSpace = 0;
        while (at + fit < len && Text[at + fit] != '\n' && FontMeasureN(F, Text + at, fit + 1) <= Width) {
            if (Text[at + fit] == ' ') lastSpace = fit;
            fit++;
        }
        ULONG take = fit;
        if (at + fit < len && Text[at + fit] != '\n' && lastSpace) take = lastSpace;
        if (!take && at + fit < len && Text[at + fit] != '\n') take = 1;
        if (s) FontDrawN(s, F, x, y, Text + at, take, Color);
        at += take;
        while (at < len && (Text[at] == ' ' || Text[at] == '\n')) { BOOLEAN nl = Text[at] == '\n'; at++; if (nl) break; }
        y += F->LineHeight + 2;
        lines++;
    }
    return y;
}
