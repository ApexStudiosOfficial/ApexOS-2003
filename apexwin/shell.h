/*
 * shell.h - the ApexOS desktop shell: window manager, taskbar, start menu, themes
 */
#ifndef _SHELL_H_
#define _SHELL_H_
#include "apxwin.h"

#define TASKBAR_H   40
#define TITLE_H     30
#define FRAME       8
#define MAX_WINDOWS 160

/* element ids inside a window's client area start at this value */
#define EL_FIRST    10

typedef struct _KEY_EVENT {
    USHORT Code;
    BOOLEAN E0;
    CHAR Ch;                    /* printable character, '\b', '\n', or 0 */
    BOOLEAN Shift, Ctrl, Alt;
    BOOLEAN Up;                 /* a key release (only for windows with WantKeyUp) */
} KEY_EVENT, *PKEY_EVENT;

typedef enum { DRAG_BEGIN, DRAG_MOVE, DRAG_END } DRAG_PHASE;

typedef struct _SHWINDOW SHWINDOW, *PSHWINDOW;
struct _SHWINDOW {
    PCSTR Title;
    PAPXIMAGE Icon;
    RECT Rect;
    LONG MinW, MinH;
    BOOLEAN Open;               /* has a taskbar button */
    BOOLEAN Minimized;
    BOOLEAN Maximized;
    BOOLEAN Snapped;            /* half-screen via Aero Snap */
    BOOLEAN FixedSize;
    BOOLEAN Dialog;             /* fixed size, close button only, no taskbar button */
    BOOLEAN Frameless;          /* no frame or title bar: the window draws all of itself (skinned programs) */
    PSHWINDOW Owner;            /* dialogs: the window that opened it */
    PSHWINDOW ModalChild;       /* an open dialog that blocks input to this window */
    RECT Restore;               /* size/position before maximize or snap */
    int Hot, Pressed;           /* client element ids (0 = none) */
    VOID (*Paint)(PSHWINDOW w, PSURFACE s, RECT client);
    int  (*HitTest)(PSHWINDOW w, LONG x, LONG y, RECT client);
    VOID (*Click)(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN DoubleClick);
    VOID (*Drag)(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase);  /* optional: sliders etc. */
    VOID (*Key)(PSHWINDOW w, PKEY_EVENT k);
    VOID (*Wheel)(PSHWINDOW w, LONG Delta);
    VOID (*Tick)(PSHWINDOW w);          /* called every pass of the input loop */
    VOID (*Opened)(PSHWINDOW w);        /* called when shown from the closed state */
    VOID (*ContextMenu)(PSHWINDOW w, int id, LONG x, LONG y);
    VOID (*MenuCommand)(PSHWINDOW w, int Command);
    BOOLEAN (*QueryClose)(PSHWINDOW w);     /* FALSE = not now (for example "save changes?") */
    BOOLEAN Elevated;           /* "Run as administrator": may change protected places (uac.c) */
    BOOLEAN WantKeyUp;          /* games: also send key releases */
    CHAR ElevTitle[96];
    UCHAR SnapL, SnapT, SnapR, SnapB;   /* a snap layout's zone, in twelfths of the work area (SnapR 0: a half by Aero Snap) (Milestone 27) */
    BOOLEAN NoDarkFilter;       /* draws itself (games, pictures, Windows programs): dark mode leaves it alone */
    BOOLEAN Quiet;              /* opens and closes without a sound or an animation (host windows' menus, tooltips) */
#ifdef APEX_WOW64
    ULONG WowShadow;            /* WoW64: the 64-bit kernel's copy of this window (apexwin/wow64.c) */
#endif
};

/* popup (context) menus */
typedef struct _SH_MENU_ITEM {
    PCSTR Text;                 /* NULL = separator; "Text\tCtrl+S" shows a shortcut on the right */
    int Command;
    BOOLEAN Disabled;
    BOOLEAN Checked;            /* a tick; with Radio, a dot */
    const struct _SH_MENU_ITEM *Sub;    /* a submenu that opens to the side ("View  >") */
    ULONG SubCount;
    BOOLEAN Radio;
    BOOLEAN Bold;               /* the default action (Open) */
} SH_MENU_ITEM;

/* themes */
typedef struct _APX_THEME {
    PCSTR Name;
    PCSTR Description;
    PCWSTR Wallpaper;           /* on the CD, under \SystemRoot\WEB */
    PCWSTR Thumbnail;
    UCHAR Tint[3];              /* window glass */
    UCHAR Taskbar[3];
    UCHAR Accent[3];            /* selections, highlights */
    UCHAR Style;                /* STYLE_* */
    BOOLEAN Dark;
    /* custom themes (themefile.c, Milestone 25) */
    ULONG Background;           /* ARGB: the desktop colour when there's no picture (0: the usual) */
    UCHAR Intensity;            /* glass colour intensity, 0-100 */
    BOOLEAN Transparency;
    UCHAR MenuStyle;            /* SMS_* */
    BOOLEAN Custom;
    /* Apex Plus (Milestone 28) */
    UCHAR Look;                 /* LOOK_*: a variation on its family's drawing */
    BOOLEAN Plus;               /* only once Apex Plus has installed its themes */
    UCHAR Title2[3];            /* Apex99: the far end of the title bar's fade (0,0,0: sky blue) */
} APX_THEME;
extern ULONG ShY2kFace, ShY2kTitle, ShY2kTitle2, ShY2kHot;   /* Apex99: the current theme's Classic Y2K colours */
enum { LOOK_NONE, LOOK_AQUA, LOOK_LIQUID, LOOK_Y2K, LOOK_80S, LOOK_PLEX, LOOK_SLATE, LOOK_JADE, LOOK_METRO10,
       LOOK_GLASSCORE, LOOK_MAC84, LOOK_MAC99 };   /* the last three: Apex Plus, Milestone 39 */
extern ULONG ShLook;
extern ULONG ShColorDepth;      /* Apex99: 2, 16, 256, 24 or 32 (depth.c) */
extern BOOLEAN ShSetup16;       /* ApexOS 2003: Setup in 16 colours (from the disc), not the GUI Setup or the OOBE */
extern ULONG ShDepthOverride;   /* Apex99: 16 for the boot screen and Setup, else 0 (depth.c) */
#define SH_DEPTH (ShDepthOverride ? ShDepthOverride : ShColorDepth)   /* the depth on the screen now */
#define SH_PALETTED(d) ((d) == 2 || (d) == 16 || (d) == 256)   /* 2, 16 or 256 colours (24 and 32 are bits: true colour) */
ULONG ShReduceColor(ULONG c, LONG X, LONG Y);
VOID ShBootPaletteFrom(PSURFACE S, const ULONG *Keep, ULONG NKeep);   /* the boot screen's own 16 colours (depth.c) */
VOID ShBootPaletteOff(VOID);
BOOLEAN ShColorDepthValid(ULONG Depth);
PCSTR ShColorDepthName(ULONG Depth);
VOID ShSetColorDepth(ULONG Depth);            /* the current theme's */

/* theme families (style.c) */
enum { STYLE_AERO, STYLE_FLUENT, STYLE_METRO, STYLE_LUNA, STYLE_CLASSIC, STYLE_COUNT };
extern const PCSTR ShStyleNames[STYLE_COUNT];
extern ULONG ShStyle;           /* the current theme's family */
extern BOOLEAN ShDark;

#define SH_BUILTIN_THEMES 12     /* Apex99: Classic Y2K and the Desktop Themes from Apex Plus 97 */
#define SH_THEME_COUNT 40       /* the built-in ones, then slots for installed custom themes (empty: Name NULL) */
#define SH_DEFAULT_THEME 0      /* Kid's Toy Blue */
#define SH_CLASSIC_THEME 3      /* Classic Y2K: Setup's wizard keeps it */
extern APX_THEME ShThemes[SH_THEME_COUNT];

/* a theme as the .apxtheme file holds it (themefile.c) */
typedef struct _SH_THEME_DEF {
    CHAR Name[48], Description[96], Author[48];
    UCHAR Style;
    BOOLEAN Dark;
    UCHAR Tint[3], Taskbar[3], Accent[3];
    UCHAR Intensity;
    BOOLEAN Transparency;
    UCHAR MenuStyle;
    ULONG Background;
    PVOID WallData;             /* JPEG, PNG or BMP */
    ULONG WallSize;
} SH_THEME_DEF;
NTSTATUS  ShWriteThemeFile(PCWSTR Path, const SH_THEME_DEF *Def);
BOOLEAN   ShReadThemeFile(PCWSTR Path, SH_THEME_DEF *Def, PVOID *Buffer);   /* Def's picture points into *Buffer */
BOOLEAN   ShCustomThemePicture(ULONG Index, PVOID *Data, PULONG Size);
PAPXIMAGE ShCustomThemeThumbnail(ULONG Index, LONG W, LONG H);
VOID      ShLoadCustomThemes(VOID);
VOID      ShOpenThemeFile(PSHWINDOW Owner, PCWSTR Path);   /* "Install and use this theme?" */
BOOLEAN   ShIsThemeFileName(PCWSTR Path);
VOID      ShThemesChanged(VOID);                    /* Personalize's pictures are out of date */
VOID      ShApplyThemeEx(ULONG Index);              /* use a theme, with its glass and Start menu, and save */
LONG      ShInstallThemeDef(const SH_THEME_DEF *Def);    /* into a slot, not saved: its index, or -1 */
extern SHWINDOW ThemeCreatorWindow;
VOID      ThemeCreatorInitialize(VOID);
#define SH_WALL_PICTURES 12     /* the theme pictures (Fluent's two themes share one; Classic has none) */
ULONG ShWallPictureTheme(ULONG Slot);   /* the n-th of them: its theme number */

typedef struct _SH_SETTINGS {
    ULONG Theme;                /* 0..4 */
    ULONG Intensity;            /* glass colour intensity 0..100 */
    BOOLEAN Transparency;
    ULONG DeskIconSize;         /* 0 small, 1 medium, 2 large */
    ULONG DeskSort;             /* 0 name, 1 size, 2 type, 3 date */
    BOOLEAN DeskHideIcons;
    BOOLEAN DeskAutoArrange;    /* FALSE: icons stay where they're put (on a grid) */
    ULONG DeskIcons;            /* DESKICON_* shown on the desktop (Milestone 32) */
} SH_SETTINGS;
enum { DESKICON_COMPUTER = 1, DESKICON_USER = 2, DESKICON_EXPLORER = 4, DESKICON_GARBAGE = 8,
       DESKICON_DEFAULT = DESKICON_GARBAGE };      /* ApexOS 2003: XP's clean desktop, just the Garbage Bin */
VOID ShSetDesktopIcons(ULONG Icons);   /* DESKICON_* bits: shows them, and saves the choice */
extern SH_SETTINGS ShSettings;

typedef struct _SH_COLORS {
    ULONG GlassActive, GlassInactive, Taskbar, MenuGlass;
    ULONG SelTop, SelBottom, SelBorder;
    ULONG HotTop, HotBottom, HotBorder;
    ULONG Heading, Accent;
    ULONG TitleBar, TitleBarInactive, TitleText, TitleTextInactive;
} SH_COLORS;
extern SH_COLORS ShColors;

/* programs.c: every program and settings page, started by name */
enum { PC_MAIN, PC_ACCESSORIES, PC_GAMES, PC_SYSTEM, PC_CONTROL, PC_INSTALLED };
typedef struct _SH_PROGRAM {
    PCSTR Name, Exe, Description;
    PAPXIMAGE *Icon;
    struct _SHWINDOW *Window;   /* opened with ShOpenWindow, or ... */
    VOID (*Open)(VOID);         /* ... this, or ... */
    ULONG Category;
    BOOLEAN DiscOnly;
    PCWSTR Path;                /* ... an installed program's file (installed.c) */
    UCHAR Folder;               /* PC_INSTALLED: its Start menu folder (ShProgramFolders) */
    PCSTR Extensions;           /* installed: the file types it opens, ".rtf .txt" */
} SH_PROGRAM;
#define SH_MAX_PROGRAMS 96
extern SH_PROGRAM ShPrograms[SH_MAX_PROGRAMS];
extern ULONG ShProgramCount;
extern ULONG ShProgramUses[SH_MAX_PROGRAMS];
VOID    ShProgramsInitialize(VOID);                  /* the built-in ones, then the installed ones */

/* installed programs (installed.c): C:\ApexOS\programs.ini */
#define SH_MAX_FOLDERS 8
extern CHAR ShProgramFolders[SH_MAX_FOLDERS][48];
extern ULONG ShProgramFolderCount;
/* ABI: programs built since Milestone 13 pass these to ShInstallProduct, so the layout of
   SH_INSTALL_PROGRAM never changes (an older Apex Office disc must still install). New fields
   go in SH_INSTALL_PROGRAM_EX, which ShInstallProductEx takes. */
typedef struct _SH_INSTALL_PROGRAM {
    PCSTR Name;                 /* "Apex Write" */
    PCSTR Exe;                  /* the name Run knows it by: "write.exe" */
    PCSTR File;                 /* in the product's folder: "WRITE.EXE" */
    PCSTR Icon;                 /* in the product's folder: "WRITE.AIM" (48x48), or NULL */
    PCSTR Description;
    PCSTR Extensions;           /* ".rtf .awd", or NULL */
} SH_INSTALL_PROGRAM;
typedef struct _SH_INSTALL_PROGRAM_EX {
    PCSTR Name, Exe, File, Icon, Description, Extensions;
    PCSTR Flags;                /* "startup": also started (with Document L"/startup") each time ApexOS starts */
} SH_INSTALL_PROGRAM_EX;
typedef struct _SH_PRODUCT {
    CHAR Name[48], Publisher[48], Version[16], Installed[24];
    WCHAR Folder[200];
    ULONG SizeKB;
    PAPXIMAGE Icon;
} SH_PRODUCT;
#define SH_MAX_PRODUCTS 16
extern SH_PRODUCT ShProducts[SH_MAX_PRODUCTS];
extern ULONG ShProductCount;
NTSTATUS ShInstallProduct(PCSTR Product, PCSTR Publisher, PCSTR Version, PCWSTR Folder, ULONG SizeKB,
                          const SH_INSTALL_PROGRAM *Programs, ULONG Count);
NTSTATUS ShInstallProductEx(PCSTR Product, PCSTR Publisher, PCSTR Version, PCWSTR Folder, ULONG SizeKB,
                            const SH_INSTALL_PROGRAM_EX *Programs, ULONG Count);
NTSTATUS ShUninstallProduct(PCSTR Product);         /* removes its files and its Start menu entries */
/* Milestone 38: Setups ask about desktop icons instead of always making them */
#define SH_INSTALL_NO_DESKTOP 1
VOID    ShInstallOptions(ULONG Flags);              /* for the next ShInstallProduct(Ex) only */
ULONG   ShProductDesktopShortcuts(PCSTR Product);   /* icons on the desktop for its programs; how many */
VOID    ShAskDesktopIcons(PSHWINDOW Owner, PCSTR Title, const PCSTR *Products, ULONG Count);   /* Yes: those */
VOID     ShInstalledChanged(VOID);                  /* re-read programs.ini, rebuild the Start menu */
VOID     ShRunStartupPrograms(VOID);                /* the installed programs marked "startup" (at boot) */
BOOLEAN  ShProductInstalled(PCSTR Product);
/* Apex Plus (Milestone 28) */
#define SH_PLUS_FOLDER L"C:\\Program Files\\Apex Plus"
enum { PLUS_THEMECREATOR = 1, PLUS_MEDIACENTER = 2, PLUS_THEMES = 4, PLUS_GAMES = 8 };
ULONG    ShPlusParts(VOID);                         /* what it added (its folder's PLUS.INI) */
BOOLEAN  ShPlusHas(ULONG Part);
/* Apex Live (Milestone 32) */
#define SH_LIVE_FOLDER L"C:\\Program Files\\Apex Live"
enum { LIVE_TOOLBAR = 1, LIVE_FAMILY = 2, LIVE_CHAT = 4 };
BOOLEAN  ShLiveHas(ULONG Part);                    /* its folder's LIVE.INI */
NTSTATUS ShRunProgramFile(PCWSTR Path, PCWSTR Document, BOOLEAN Elevated);   /* an Apex program (.EXE) */
const SH_PROGRAM *ShProgramForFile(PCWSTR Name);    /* the installed program that opens this kind of file */
NTSTATUS ShDeleteTree(PCWSTR Path);                 /* a folder and everything in it */
extern SHWINDOW AppWizWindow;                       /* Control Panel: Programs and Features */
VOID     AppWizInitialize(VOID);
PAPXIMAGE ShLoadImageFile(PCWSTR Path);
#define SH_MOD_SHIFT 1
#define SH_MOD_CTRL  2
#define SH_MOD_ALT   4
ULONG    ShModifiers(VOID);
VOID     ShSetFullScreen(PSHWINDOW w, BOOLEAN On);   /* the window covers the whole screen (slide shows) */                         /* which of Shift, Ctrl and Alt are held now */             /* an .AIM picture (icons) */
BOOLEAN ShProgramAvailable(const SH_PROGRAM *p);
const SH_PROGRAM *ShFindProgram(PCSTR Name);
VOID    ShLaunchProgram(const SH_PROGRAM *p);
BOOLEAN ShLaunch(PCSTR Command);
VOID    ShRunOnDesktop(VOID (*Fn)(PVOID), PVOID Ctx);   /* runs Fn on the desktop thread (now, or soon) */
BOOLEAN ExplorerFolderAt(LONG X, LONG Y, PWCHAR Out, ULONG Chars);   /* the folder window under a point */
VOID    ShNotify(PCSTR Title, PCSTR Text);           /* a balloon over the notification area */
VOID    ShNotifyAction(PCSTR Title, PCSTR Text, PCSTR Action);   /* ...that runs Action (ShLaunch) when it's clicked */
VOID    ShProgramsChanged(VOID);                  /* shell.c: the recent list changed */

/* the Start menu (startmenu.c); shell.c opens and closes it */
enum { SM_ALLPROGS = 1, SM_SEARCH, SM_SHUTDOWN, SM_ARROW, SM_PICTURE, SM_SCROLLUP, SM_SCROLLDOWN, SM_PAGEUP, SM_PAGEDOWN, SM_THUMB,
       SM_LIST = 100, SM_LINK = 200 };
enum { SM_CMD_SHUTDOWN = 900, SM_CMD_RESTART, SM_CMD_LOGOFF, SM_CMD_LOCK, SM_CMD_SWITCH, SM_CMD_OPEN, SM_CMD_RUNAS, SM_CMD_SHORTCUT, SM_CMD_ACCOUNT, SM_CMD_PIN, SM_CMD_UNPIN };
#define SM_CMD_W8 940                             /* 940..959: the Start screen's tile and app menus (SmWin8Command) */
VOID    SmWin8Command(int Cmd);
enum { SMSCREEN_NONE, SMSCREEN_SHOWING, SMSCREEN_OPAQUE };   /* SmScreen: beside the taskbar; the whole screen, fading in; covering it */
int     SmScreen(VOID);
BOOLEAN SmDragBegin(RECT m, int Id, LONG x, LONG y);
VOID    SmDragMove(RECT m, LONG x, LONG y);
BOOLEAN SmDragEnd(RECT m, LONG x, LONG y);
BOOLEAN SmTick(RECT m);
LONG    SmWidth(VOID);
LONG    SmHeight(VOID);
VOID    SmOpened(VOID);
VOID    SmPaint(PSURFACE s, RECT m, int Hot, int Pressed);
int     SmHitTest(RECT m, LONG x, LONG y);
VOID    SmInvalidateElement(RECT m, int Id);
BOOLEAN SmClick(RECT m, int Id);
BOOLEAN SmKey(RECT m, PKEY_EVENT k);
VOID    SmContextMenu(RECT m, int Id, LONG x, LONG y);
VOID    SmWheel(RECT m, LONG Delta);                /* the mouse wheel over the menu */
VOID    SmThumbDown(RECT m, LONG y);               /* All Programs' scroll box: pressed, dragged */
VOID    SmThumbDrag(RECT m, LONG y);
VOID    SmCommand(int Cmd);                       /* SM_CMD_OPEN, SM_CMD_RUNAS */
BOOLEAN ShStartMenuSetting(PCSTR Key, PCSTR Value);
ULONG   ShStartMenuWriteSettings(PCHAR Out, ULONG Size);
#define SH_USER_PICTURES 17        /* ApexOS 2003: tools/userpics2003.py */
extern ULONG ShUserPictureIndex;                  /* 1..SH_USER_PICTURES */
PAPXIMAGE ShUserPicture(ULONG Index);
VOID    ShShowRunDialog(VOID);
VOID    ShCloseStartMenu(VOID);                   /* shell.c */
VOID    ShInvalidateStartMenu(VOID);
VOID    ShPowerCommand(int Cmd);                  /* SM_CMD_* */
BOOLEAN ShAccountsAvailable(VOID);                /* Log off, Lock and Switch user */
VOID    ShPictureClicked(VOID);

/* style.c: drawing for each family */
VOID    StyBevel(PSURFACE s, RECT r, BOOLEAN Raised);
RECT    StyCaptionRect(PSHWINDOW w, int Kind);         /* 0 minimize, 1 maximize, 2 close */
VOID    StyDrawCaptionButton(PSURFACE s, RECT r, int Kind, BOOLEAN Hot, BOOLEAN Pressed, BOOLEAN Maximized, BOOLEAN Active);
VOID    StyDrawShadow(PSURFACE s, RECT r, BOOLEAN Maximized, BOOLEAN Active);
VOID    StyDrawFrame(PSURFACE s, PSHWINDOW w, BOOLEAN Active, LONG Right);
VOID    StyDrawClientBack(PSURFACE s, RECT cr);
BOOLEAN StyCentered(VOID);
BOOLEAN StyIconButtons(VOID);
LONG    StyStartWidth(LONG TbH);
BOOLEAN StyOrbOverhangs(VOID);
VOID    StyDrawTaskbar(PSURFACE s, RECT tb, BOOLEAN Top);
VOID    StyDrawTray(PSURFACE s, RECT r);
ULONG   StyTrayText(VOID);
BOOLEAN StyTrayGlow(VOID);
VOID    StyDrawTaskButton(PSURFACE s, RECT b, PSHWINDOW w, BOOLEAN Active, BOOLEAN Hot, BOOLEAN Small);
VOID    StyDrawTaskItem(PSURFACE s, RECT b, PAPXIMAGE Icon, PCSTR Title, BOOLEAN Active, BOOLEAN Hot, int Count, BOOLEAN Minimized, BOOLEAN Small);
VOID    StyDrawStart(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Open);
PAPXIMAGE StyLogo(BOOLEAN Hot);              /* the ApexOS logo in the current theme family's style */
BOOLEAN StyMenuCentered(VOID);
VOID    StyDrawStartMenu(PSURFACE s, RECT m, RECT Left);
ULONG   StyMenuText(BOOLEAN Hot, BOOLEAN Sub);
ULONG   StyMenuHeading(VOID);
VOID    StyDrawMenuHot(PSURFACE s, RECT r);
VOID    StyDrawPopup(PSURFACE s, RECT R);
VOID    StyDrawPopupHot(PSURFACE s, RECT r);
ULONG   StyPopupText(BOOLEAN Disabled, BOOLEAN Hot);
ULONG   StyPopupSeparator(VOID);
BOOLEAN StyPopupGutter(VOID);
BOOLEAN StyDrawButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Pressed);
BOOLEAN StyDrawCheckbox(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN Hot);

/* shell services */
VOID ShRegisterWindow(PSHWINDOW w);
RECT ShClientRect(PSHWINDOW w);
RECT ShWorkArea(VOID);
VOID ShInvalidate(RECT r);
VOID ShInvalidateWindow(PSHWINDOW w);
VOID ShOpenWindow(PSHWINDOW w);
VOID ShCloseWindow(PSHWINDOW w);
BOOLEAN ShRequestClose(PSHWINDOW w);       /* asks QueryClose first */
VOID ShBringToFront(PSHWINDOW w);
VOID ShDing(VOID);                        /* the Default Beep */
VOID ShInvalidateTaskbar(VOID);
VOID ShWantFrames(VOID);                  /* games: run the loop at ~60 Hz for a moment */
BOOLEAN ShIsActive(PSHWINDOW w);
VOID ShShowPopupMenu(PSHWINDOW Owner, const SH_MENU_ITEM *Items, ULONG Count, LONG X, LONG Y);
BOOLEAN ShPopupMenuOpen(VOID);                 /* a popup menu is showing */
VOID ShClosePopupMenu(VOID);
PSHWINDOW ShWindowAtPoint(LONG X, LONG Y, BOOLEAN *InClient);   /* the window under a point, if any */
BOOLEAN ShWindowBlocked(PSHWINDOW w);           /* an open dialog blocks it */
VOID ShWakeDesktop(VOID);                       /* gamewin.c: run the desktop loop now */
VOID HostDesktopTick(VOID);                     /* hostwin.c */
VOID HostInitialize(VOID);
VOID ShApplyTheme(ULONG Index, BOOLEAN Animate);
VOID ShApplyGlass(ULONG Intensity, BOOLEAN Transparency);
NTSTATUS ShSaveSettings(VOID);
VOID ShDrawButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Pressed);
/* text broken into lines that fit Width (Milestone 32); returns the baseline after the last line.
   With s NULL it only measures. */
LONG ShDrawWrapped(PSURFACE s, PAPXFONT F, LONG X, LONG Baseline, LONG Width, PCSTR Text, ULONG Color, LONG MaxLines);

/* .zip archives (zip.c, Milestone 33): ApexZIP's and File Explorer's compressed folders */
typedef struct _APX_ZIP_ENTRY {
    CHAR Name[260];                 /* UTF-8, '/' between folders; a folder's ends with '/' */
    ULONGLONG Size, Packed, Offset; /* Offset: its local header */
    ULONG Crc;
    USHORT Method, Flags, DosTime, DosDate;   /* Flags & 1: has a password */
    LARGE_INTEGER Mtime;
    BOOLEAN Dir;
} APX_ZIP_ENTRY;
typedef struct _APX_ZIP {
    HANDLE File;
    WCHAR Path[260];
    ULONGLONG FileSize;
    APX_ZIP_ENTRY *Entries;
    ULONG Count;
    CHAR Comment[256];
} APX_ZIP, *PAPX_ZIP;
typedef struct _APX_ZIP_WRITER *PAPX_ZIP_WRITER;
typedef BOOLEAN (*ZIP_PROGRESS)(PVOID Ctx, ULONGLONG Bytes);   /* FALSE cancels */
ULONG    ApxCrc32(ULONG Crc, const VOID *Data, ULONG Length);
PUCHAR   ApxDeflate(const UCHAR *Data, ULONG Length, int Level, PULONG OutLength);   /* raw DEFLATE; ExFreePool */
ULONG    ShUtf8ToUtf16(PWCHAR Out, ULONG OutChars, PCSTR In, ULONG InBytes);
NTSTATUS ZipOpen(PCWSTR Path, PAPX_ZIP *Zip);
VOID     ZipClose(PAPX_ZIP Zip);
int      ZipFind(PAPX_ZIP Zip, PCSTR Name);
BOOLEAN  ZipCanRead(const APX_ZIP_ENTRY *e);                 /* stored or deflated, no password */
PCSTR    ZipMethodName(USHORT Method);
NTSTATUS ZipReadEntry(PAPX_ZIP Zip, ULONG Index, PUCHAR *Data, PULONG Size);   /* CRC-checked; ExFreePool */
NTSTATUS ZipExtractTo(PAPX_ZIP Zip, ULONG Index, PCWSTR Target, ZIP_PROGRESS Progress, PVOID Ctx);
BOOLEAN  ZipTargetPath(PCWSTR Dir, PCSTR Name, PCSTR StripPrefix, PWCHAR Out, ULONG Chars);   /* safe: no "..", no drive */
NTSTATUS ZipMakeFolders(PCWSTR Path, BOOLEAN IncludeLast);
NTSTATUS ZipCreate(PCWSTR Path, PAPX_ZIP_WRITER *Writer);
NTSTATUS ZipAddFolder(PAPX_ZIP_WRITER w, PCSTR Name, PLARGE_INTEGER Mtime);
NTSTATUS ZipAddData(PAPX_ZIP_WRITER w, PCSTR Name, const VOID *Data, ULONG Size, PLARGE_INTEGER Mtime, int Level);   /* Level 0 stores */
NTSTATUS ZipAddFile(PAPX_ZIP_WRITER w, PCSTR Name, PCWSTR Path, int Level, ZIP_PROGRESS Progress, PVOID Ctx);
NTSTATUS ZipCopyEntry(PAPX_ZIP_WRITER w, PAPX_ZIP From, ULONG Index, PCSTR NewName);   /* as it is (NewName NULL: same) */
NTSTATUS ZipFinish(PAPX_ZIP_WRITER w, BOOLEAN Keep);         /* writes the directory and closes (Keep FALSE: deletes) */
ULONG    ZipWriterCount(PAPX_ZIP_WRITER w);

/* ApexZIP and compressed folders (apexzip.c, Milestone 33): jobs run on a thread with a progress window */
typedef VOID (*ZIPJOB_DONE)(PVOID Ctx, NTSTATUS Status);
extern SHWINDOW ApexZipWindow, ZipJobWindow;
VOID    ApexZipInitialize(VOID);
/* Apex Internal PC: virtual PCs, run by Bochs (ipc.c, Milestone 34) */
extern SHWINDOW IpcWindow, IpcDlgWindow;
VOID    IpcInitialize(VOID);
VOID    IpcOpenFile(PCWSTR Path);                  /* a .vpc: start that virtual PC */
VOID    ApexZipOpenFile(PCWSTR Path);
VOID    ShZipJobTick(VOID);
BOOLEAN ShZipJobBusy(VOID);
BOOLEAN ShIsZipFileName(PCWSTR Name);
BOOLEAN ShSplitZipPath(PCWSTR Path, PWCHAR Zip, ULONG Chars, PCHAR Inner, ULONG InnerSize);   /* "X.zip\a\b" -> X.zip, "a/b/" */
BOOLEAN ShZipTempFolder(PCWSTR Sub, PWCHAR Out, ULONG Chars);
BOOLEAN ZipJobAdd(PCWSTR Zip, PCWSTR const *Paths, ULONG Count, PCSTR Prefix, int Level, ZIPJOB_DONE Done, PVOID Ctx);
BOOLEAN ZipJobExtract(PCWSTR Zip, PCSTR const *Names, ULONG Count, PCWSTR Dest, PCSTR Strip, BOOLEAN KeepPaths, ZIPJOB_DONE Done, PVOID Ctx);
BOOLEAN ZipJobDelete(PCWSTR Zip, PCSTR const *Names, ULONG Count, ZIPJOB_DONE Done, PVOID Ctx);   /* "dir/" takes all under it */
BOOLEAN ZipJobTest(PCWSTR Zip, ZIPJOB_DONE Done, PVOID Ctx);
VOID    ShExtractAllPrompt(PSHWINDOW Owner, PCWSTR Zip);
VOID    ShCompressItems(PSHWINDOW Owner, PCWSTR const *Paths, ULONG Count);   /* Send to > Compressed (zipped) folder */
VOID    ShOpenZipItem(PCWSTR Zip, PCSTR Name);
ULONG   ShFileClipboardGet(PCWSTR *Paths, ULONG Max, PBOOLEAN Cut);

/* AVI films: Motion JPEG pictures, PCM sound (avi.c, Milestone 32) - Apex Film Editor's own */
typedef struct _APX_AVI APX_AVI;
typedef struct _APX_AVI_INFO {
    LONG Width, Height;
    ULONG FrameUs, FrameCount, DurationMs;
    ULONG AudioRate, AudioFrames;      /* AudioRate 0: no sound */
} APX_AVI_INFO;
APX_AVI *AviOpen(PVOID Data, ULONG Size);                    /* the data must stay until AviClose */
const APX_AVI_INFO *AviInfo(APX_AVI *A);
BOOLEAN  AviFrame(APX_AVI *A, ULONG Index, PULONG Argb);     /* Width x Height, 0xAARRGGBB */
ULONG    AviAudio(APX_AVI *A, ULONG From, PSHORT Out, ULONG Frames);   /* 16-bit stereo; how many frames */
VOID     AviClose(APX_AVI *A);
VOID ShDrawFlatButton(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Pressed, BOOLEAN Enabled);
VOID ShDrawSelection(PSURFACE s, RECT r, BOOLEAN Selected, BOOLEAN Hot);
VOID ShDrawStatusDot(PSURFACE s, LONG x, LONG y, ULONG Color);
VOID ShDrawCheckbox(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN Hot);
ULONG ShUtf16ToUtf8(PCHAR Out, ULONG OutSize, PCWSTR In, ULONG InChars);
VOID ShFormatSize(PCHAR Out, ULONG Size, ULONGLONG Bytes);
VOID ShFormatTime(PCHAR Out, ULONG Size, LARGE_INTEGER Time);
ULONGLONG ShTicks(VOID);
ULONG ShMix(ULONG A, ULONG B, ULONG T);     /* T 0..255 */

/* ------------------------------------------------------------ system sounds (sound.c) */
typedef enum {
    SND_STARTUP, SND_SHUTDOWN, SND_CRITICAL, SND_EXCLAIM, SND_ASTERISK, SND_QUESTION, SND_DING, SND_NOTIFY,
    SND_RECYCLE, SND_NAVIGATE, SND_MINIMIZE, SND_MAXIMIZE, SND_RESTORE, SND_MENU, SND_OPEN, SND_CLOSE,
    SND_LOGON, SND_LOGOFF,      /* Milestone 22 (added at the end: programs built before keep their numbers) */
    SND_COUNT
} SH_SOUND;
/* SND_STARTUP is ApexOS's own startup sound (MEDIA\STARTUP.WAV): like Windows 7's, no scheme
   changes it; the Sound window can only turn it off */
VOID    ShPlaySound(SH_SOUND Event);
ULONG   ShSoundLengthMs(SH_SOUND Event);
VOID    ShSoundsInitialize(VOID);
VOID    ShSoundsDefaults(VOID);
BOOLEAN ShSoundSetting(PCSTR Key, PCSTR Value);       /* settings.ini [Sounds] */
ULONG   ShSoundWriteSettings(PCHAR Out, ULONG Size);
ULONG   ShGetVolume(VOID);
VOID    ShSetVolume(ULONG Percent);
BOOLEAN ShGetMute(VOID);
VOID    ShSetMute(BOOLEAN Mute);
BOOLEAN ShSoundAvailable(VOID);
VOID    ShVolumeChanged(VOID);                        /* repaint the taskbar speaker and the Sound window */
VOID    ShDrawSpeaker(PSURFACE s, LONG x, LONG y, ULONG Color, BOOLEAN Muted, ULONG Waves);
VOID    ShDrawCombo(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Enabled);
extern SHWINDOW SoundsWindow;
VOID    SoundsInitialize(VOID);

/* ------------------------------------------------------------ errors */
VOID ShStatusText(NTSTATUS Status, PCHAR Out, ULONG Size);   /* "Access is denied." */
VOID ShErrorBox(PSHWINDOW Owner, PCSTR Title, PCSTR Text);    /* red X, OK, Critical Stop sound */

/* ------------------------------------------------------------ files (fileops.c, drvprops.c) */
typedef enum { FO_COPY, FO_MOVE, FO_DELETE, FO_RECYCLE } SH_FILEOP;
#define FO_MAX_ITEMS 32
BOOLEAN ShFileOperation(SH_FILEOP Op, PCWSTR const *Sources, ULONG Count, PCWSTR DestDir);
VOID    ShFileClipboardSet(PCWSTR const *Paths, ULONG Count, BOOLEAN Cut);
BOOLEAN ShFileClipboardHas(VOID);
BOOLEAN ShFileClipboardIsCut(PCWSTR Path);           /* draw cut items faded */
VOID    ShPasteFiles(PCWSTR DestDir);
VOID    ShFilesChanged(VOID);                         /* refresh Computer and the desktop */
VOID    ShDesktopSelect(PCWSTR Name);
VOID    ShConfirmDelete(PSHWINDOW Owner, PCWSTR const *Paths, ULONG Count);              /* to the Garbage Bin when it can */
BOOLEAN ShIsKeySystemPath(PCWSTR Path);       /* Apex99: deleting it asks first (fileops.c) */
VOID    ShConfirmDeleteEx(PSHWINDOW Owner, PCWSTR const *Paths, ULONG Count, BOOLEAN Permanent);   /* Shift+Delete */
/* the Garbage Bin (garbage.c) */
extern SHWINDOW GarbageWindow;
VOID    GarbageInitialize(VOID);
BOOLEAN ShGarbageDir(PWCHAR Out, ULONG Chars, BOOLEAN Create);
BOOLEAN ShIsInGarbage(PCWSTR Path);
BOOLEAN ShCanRecycle(PCWSTR Path);
NTSTATUS ShRecycle(PCWSTR Path);
VOID    ShRecycleItems(PCWSTR const *Paths, ULONG Count);
ULONG   ShGarbageCount(VOID);
VOID    ShEmptyGarbage(PSHWINDOW Owner);
/* M10 apps */
extern SHWINDOW PaintWindow;
VOID    PaintInitialize(VOID);
VOID    PaintOpenFile(PCWSTR Path);
/* pictures (codec.c over the bundled stb_image) */
#include "fp_codec.h"
BOOLEAN  ShDecodePictureFile(PCWSTR Path, ApxImageInfo *Out);
BOOLEAN  ShDecodePictureData(PVOID Data, ULONG Size, ApxImageInfo *Out);
VOID     ShFreePicture(ApxImageInfo *I);
NTSTATUS ShSavePicture(PCWSTR Path, PSURFACE S);       /* .png .jpg .gif .bmp, by extension */
BOOLEAN  ShIsPictureFileName(PCWSTR Name);
PSURFACE ShPictureThumbnail(PCWSTR Path, LONG Max);   /* ApexOS 2003 (photos.c) */
BOOLEAN  ShIsAudioFileName(PCWSTR Name);
extern SHWINDOW SolitaireWindow;
extern SHWINDOW FreeCellWindow, MahjongWindow, WarWindow;   /* Apex99 (games99.c) */
extern SHWINDOW SpiderWindow, HeartsWindow;                 /* ApexOS 2003 (games99.c) */
VOID Games99Initialize(VOID);
/* ApexOS 2003 (xpextras.c): Apex Update, Security Center, Help and Support, the Tour */
extern SHWINDOW ApexUpdateWindow, SecurityCenterWindow, HelpCenterWindow, TourWindow;
VOID XpExtrasInitialize(VOID);
VOID XpAfterLogon(VOID);
BOOLEAN XpInternetTest(VOID);
VOID XpStartUpdateScan(VOID);
LONG XpUpdateState(VOID);
VOID XpSetAutoUpdates(BOOLEAN On);
extern SHWINDOW SearchCompWindow; /* search.c */
VOID SearchCompInitialize(VOID);
extern SHWINDOW FastWizWindow;    /* fastwiz.c */
VOID FastWizInitialize(VOID);
extern SHWINDOW CdWizWindow;      /* cdburn.c */
VOID CdWizInitialize(VOID);
VOID CdSendFiles(PCWSTR const *Paths, ULONG Count);
BOOLEAN CdStagingFolder(PWCHAR Out, ULONG Chars);
NTSTATUS CdWriteImage(PCWSTR Root, PCSTR VolumeLabel, PCWSTR OutIso, volatile LONG *Progress, volatile BOOLEAN *Cancel);
BOOLEAN XpAutoUpdatesOn(VOID);
extern SHWINDOW MailWindow;                  /* Apex99: Apex Mail (mail99.c) */
VOID MailInitialize(VOID);
extern SHWINDOW DeviceManagerWindow, KeyboardPropsWindow, AddHardwareWindow;   /* Apex99 (devmgr99.c) */
VOID HardwareInitialize(VOID);
extern ULONG ShKeyRepeatDelay, ShKeyRepeatRate, ShCaretBlink;   /* Keyboard: 0..3, 0..31, ms */
VOID I8042SetTypematic(ULONG Delay, ULONG Rate);                /* drivers/input/i8042prt.c */
VOID ExplorerFolderOptions(VOID);
extern SHWINDOW FontViewWindow;                                 /* Apex99: Font Viewer (fontview.c) */
VOID FontViewInitialize(VOID);
VOID FontViewOpenFile(PCWSTR Path);
BOOLEAN ShIsFontFileName(PCWSTR Name);
VOID FontsFolderOpen(VOID);                               /* Tools > Folder Options (explorer.c) */
extern SHWINDOW ApxVerWindow;                /* About ApexOS: apxver, winver (Milestone 29) */
VOID ApxVerInitialize(VOID);
/* playing cards, as Solitaire draws them (Milestone 28: for the Apex Plus card games).
   Card = suit * 13 + rank: suits clubs, diamonds, hearts, spades; rank 0 = ace .. 12 = king */
#define SH_CARD_W 71
#define SH_CARD_H 96
VOID  ShDrawCard(PSURFACE s, LONG x, LONG y, int Card, BOOLEAN FaceUp);
VOID  ShDrawCardSpace(PSURFACE s, LONG x, LONG y, BOOLEAN Ring);   /* an empty place for a card */
ULONG ShCardBackCount(VOID);
PCSTR ShCardBackName(ULONG i);
ULONG ShCardBack(VOID);                      /* the back picked in Solitaire (solitaire.ini) */
VOID  ShSetCardBack(ULONG i);
VOID    SolitaireInitialize(VOID);
extern SHWINDOW MediaPlayerWindow;
VOID    MediaPlayerInitialize(VOID);
VOID    MediaPlayerOpenFile(PCWSTR Path);
extern SHWINDOW PinballWindow;
VOID    PinballInitialize(VOID);
VOID    ShPinballPlayTable(PCWSTR Folder, PCSTR Title, PCSTR Id, PAPXIMAGE Icon16);   /* Apex Pinball Tables: a table in its own folder; NULL Folder for Space Cadet */
extern SHWINDOW BrowserWindow, BrowserOptionsWindow;
VOID    BrowserInitialize(VOID);
VOID    BrowserOpenUrl(PCSTR Url);
VOID    BrowserOpenFile(PCWSTR Path);
extern SHWINDOW NetworkWindow;
VOID    NetworkInitialize(VOID);
VOID    ShDrawNetworkTray(PSURFACE s, LONG x, LONG y, ULONG Color);
extern SHWINDOW PhotosWindow;
VOID    PhotosInitialize(VOID);
VOID    PhotosOpenFile(PCWSTR Path);
VOID    ShOpenPath(PSHWINDOW Owner, PCWSTR Path);     /* like double-clicking it */
BOOLEAN ShGetDesktopPath(PWCHAR Out, ULONG Chars, BOOLEAN Create);
BOOLEAN ShGetUserFolder(PCWSTR Sub, PWCHAR Out, ULONG Chars, BOOLEAN Create);   /* Sub NULL = the profile folder */
BOOLEAN ShCreateNewItem(PCWSTR Dir, BOOLEAN Folder, PWCHAR NameOut, ULONG NameChars);
VOID    ShRenamePrompt(PSHWINDOW Owner, PCWSTR Path);
NTSTATUS ShRenameItem(PCWSTR Path, PCWSTR NewName);   /* STATUS_PENDING while UAC asks */
VOID    ShJoinPath(PWCHAR Out, ULONG Chars, PCWSTR Dir, PCWSTR Name);
/* shortcuts (shortcut.c): Name.lnk files that start a program */
BOOLEAN ShIsShortcutName(PCWSTR Name);
BOOLEAN ShReadShortcut(PCWSTR Path, PCHAR Target, ULONG Size);
NTSTATUS ShCreateShortcut(PCWSTR Dir, PCSTR Name, PCSTR Target);
NTSTATUS ShCreateDesktopShortcut(PCSTR Name, PCSTR Target);
VOID    ShDeleteShortcutsTo(PCWSTR Dir, PCSTR Target);
VOID    ShOpenShortcut(PSHWINDOW Owner, PCWSTR Path);
VOID     ShRunStartupFolders(VOID);                 /* the Startup folders' shortcuts, after signing in (Milestone 38) */
BOOLEAN  ShStartupHas(BOOLEAN AllUsers, PCSTR Target);
NTSTATUS ShSetStartup(BOOLEAN AllUsers, PCSTR Name, PCSTR Target, BOOLEAN On);
PAPXIMAGE ShShortcutIcon(PCWSTR Path, BOOLEAN Big);
VOID    ShShortcutsChanged(VOID);
VOID    ShMakeMissingShortcuts(VOID);              /* installed.c: shortcuts for installed programs, once per account */
VOID    ShDrawShortcutArrow(PSURFACE s, RECT Icon);
/* the user's folders (C:\Users\<you>\...), as Computer shows them */
enum { UF_DESKTOP, UF_DOWNLOADS, UF_DOCUMENTS, UF_MUSIC, UF_PICTURES, UF_VIDEOS, UF_COUNT };
extern const PCWSTR ShUserFolderNames[UF_COUNT];
PAPXIMAGE ShUserFolderIcon(ULONG Which, BOOLEAN Big);
int     ShWhichUserFolder(PCWSTR Path);               /* UF_*, or -1 */
VOID    ShEnsureUserFolders(VOID);
/* dragging files and folders (shell.c): between Computer, the desktop, folders and the Garbage Bin */
typedef enum { SH_DROP_NONE, SH_DROP_FOLDER, SH_DROP_GARBAGE } SH_DROP_KIND;
VOID    ShBeginFileDrag(PSHWINDOW Source, PCWSTR const *Paths, ULONG Count, PAPXIMAGE Icon);
BOOLEAN ShFileDragging(VOID);
/* a window that takes dropped files says where they'd go (Dir), with Hover TRUE while they're
   over it (it highlights the folder under the pointer); X < 0 = they left. Kept outside SHWINDOW
   so programs built for older ApexOS still fit. */
typedef SH_DROP_KIND (*SH_DROP_TARGET)(PSHWINDOW w, LONG x, LONG y, PWCHAR Dir, ULONG Chars, BOOLEAN Hover);
VOID    ShSetDropTarget(PSHWINDOW w, SH_DROP_TARGET Fn);
PCWSTR  ShLeafName(PCWSTR Path);
extern SHWINDOW FileOpWindow;
VOID    FileOpsInitialize(VOID);
VOID    ShFileOpsTick(VOID);
VOID    ShShowDriveProperties(WCHAR Letter);
VOID    ShShowFileProperties(PCWSTR Path);           /* fileprops.c: a file, folder or shortcut */
PAPXIMAGE ShNamedIcon(PCSTR Key, BOOLEAN Big);       /* a shortcut's Icon= picture */
extern SHWINDOW FilePropsWindow;
VOID    FilePropsInitialize(VOID);
extern SHWINDOW MediaCenterWindow;
VOID    MediaCenterInitialize(VOID);
VOID    MediaCenterOpenFile(PCWSTR Path);            /* plays a film (.mpg, .avi) - Milestone 32 */
VOID    ShToggleMaximize(PSHWINDOW w);
extern SHWINDOW DrivePropsWindow;
VOID    DrivePropsInitialize(VOID);

/* the clipboard (text only, UTF-8) */
VOID  ShSetClipboardText(PCSTR Text, ULONG Length);
PCSTR ShGetClipboardText(PULONG Length);   /* NULL when empty */

/* ------------------------------------------------------------ common dialogs (comdlg.c) */
/* single-line text box */
typedef struct _SH_EDIT {
    CHAR Text[260];
    ULONG Len, Caret;
    BOOLEAN AllSelected;        /* typing replaces everything */
    LONG Scroll;                /* pixels */
    BOOLEAN Password;           /* shows dots, can't be copied */
} SH_EDIT, *PSH_EDIT;
VOID    ShEditSet(PSH_EDIT e, PCSTR Text, BOOLEAN SelectAll);
BOOLEAN ShEditKey(PSH_EDIT e, PKEY_EVENT k);                /* TRUE = changed or moved */
VOID    ShEditClick(PSH_EDIT e, RECT r, LONG x);
VOID    ShEditPaint(PSURFACE s, RECT r, PSH_EDIT e, BOOLEAN Focused, BOOLEAN CaretOn);
VOID    ShEditPaintBare(PSURFACE s, RECT r, PSH_EDIT e, BOOLEAN Focused, BOOLEAN CaretOn);

typedef enum { MB_ICON_NONE, MB_ICON_INFO, MB_ICON_QUESTION, MB_ICON_WARNING, MB_ICON_ERROR } SH_MB_ICON;
/* Buttons: up to 3 labels. The callback gets the button index, or Cancel when closed with X/Esc. */
typedef VOID (*SH_MSGBOX_CALLBACK)(PVOID Context, int Button);
VOID TsShowAbout(PSHWINDOW Owner, int Version);   /* Apex Thundershock's About box (1 = 1.0/1999 .. 8 = 8.0/2026) */
VOID ShMessageBox(PSHWINDOW Owner, PCSTR Title, PCSTR Text, SH_MB_ICON Icon, PCSTR const *Buttons, int Count,
                  int Default, int Cancel, SH_MSGBOX_CALLBACK Callback, PVOID Context);
/* Open / Save As. The callback gets the full path, or NULL when cancelled. */
typedef VOID (*SH_FILEDLG_CALLBACK)(PVOID Context, PCWSTR Path);
VOID ShFileDialog(PSHWINDOW Owner, BOOLEAN Save, PCSTR Title, PCWSTR Folder, PCWSTR Name,
                  SH_FILEDLG_CALLBACK Callback, PVOID Context);
VOID ShFileDialogEx(PSHWINDOW Owner, BOOLEAN Save, PCSTR Title, PCWSTR Folder, PCWSTR Name, PCWSTR DefaultExt, PCSTR Hint,
                    SH_FILEDLG_CALLBACK Callback, PVOID Context);
VOID ShFolderDialog(PSHWINDOW Owner, PCSTR Title, PCWSTR Folder, PCSTR Hint, SH_FILEDLG_CALLBACK Callback, PVOID Context);   /* Milestone 33 */
/* one-line question ("Go To Line", "Find"). Text is NULL when cancelled. */
typedef VOID (*SH_INPUT_CALLBACK)(PVOID Context, PCSTR Text, BOOLEAN Checked);
VOID ShInputBox(PSHWINDOW Owner, PCSTR Title, PCSTR Prompt, PCSTR Initial, PCSTR OkText,
                PCSTR CheckText, BOOLEAN Checked, SH_INPUT_CALLBACK Callback, PVOID Context);
VOID ComDlgInitialize(VOID);

/* shell-wide input state the windows can read */
extern LONG ShMouseX, ShMouseY;
extern LONG ShPointerSpeed;                       /* Mouse settings (mouseprops.c): 1-20, 10 is x1 */
extern BOOLEAN ShPointerPrecision, ShSwapButtons;
extern ULONG ShDoubleClickMs;
extern SHWINDOW MousePropsWindow;
VOID MousePropsInitialize(VOID);
extern SHWINDOW SpeechWindow;               /* speechcpl.c (Milestone 38) */
extern SHWINDOW OskWindow, EaseWindow;       /* access.c (Milestone 37) */
extern SHWINDOW FirewallWindow;              /* firewall.c (Milestone 26) */
extern SHWINDOW SearchWindow, QuickLookWindow;   /* spotlight.c, quicklook.c (Milestone 36) */
extern SHWINDOW TaskViewWindow, MultitaskWindow;   /* vdesk.c (Milestone 31) */
VOID SpeechInitialize(VOID);
extern SHWINDOW GameCtlWindow;              /* gamectl.c (Milestone 38) */
VOID GameCtlInitialize(VOID);

/* print.c, printers.c (Milestone 38): printers, the spooler, Devices and Printers and the Print dialog */
typedef struct _PRN_INFO { CHAR Name[64], Uri[200], Status[64]; BOOLEAN Pdf, Default; USHORT Reserved; ULONG Jobs; } PRN_INFO, *PPRN_INFO;
ULONG   PrnCount(VOID);                          /* 0 is always the Apex PDF Printer */
ULONG   PrnDefault(VOID);
BOOLEAN PrnGetInfo(ULONG Index, PPRN_INFO Info);
LONG    PrnFind(PCSTR Name);                     /* -1: no such printer */
VOID    PrnSetDefault(ULONG Index);
LONG    PrnAdd(PCSTR Name, PCSTR Address);       /* Name NULL: "Printer on <host>"; the new index or -1 */
BOOLEAN PrnRemove(ULONG Index);
VOID    PrnLastStatus(PCHAR Out, ULONG Size);
ULONG   PrnStartJob(ULONG Printer, PCSTR Title, PCWSTR Output);   /* a job number (0: failed); Output: the PDF printer's file (NULL: Documents) */
BOOLEAN PrnAddPage(ULONG Job, const ULONG *Pixels, ULONG Width, ULONG Height, LONG Stride, ULONG Dpi);   /* 0x00RRGGBB, Stride in pixels */
VOID    PrnEndJob(ULONG Job, BOOLEAN Cancel);
ULONG   ShPrintText(ULONG Printer, PCSTR Title, PCSTR Text, ULONG Len);   /* pages printed */
ULONG   ShPrintSurface(ULONG Printer, PCSTR Title, PSURFACE Picture);
typedef VOID (*SH_PRINT_CALLBACK)(PVOID Context, LONG Printer);           /* -1: cancelled */
VOID    ShPrintDialog(PSHWINDOW Owner, PCSTR Title, SH_PRINT_CALLBACK Callback, PVOID Context);
extern SHWINDOW PrintersWindow, PrintDlgWindow;
VOID    PrintersInitialize(VOID);
extern ULONG ShClicks, ShKeysPressed;
extern CHAR ShLastKey[64];
extern CHAR ShSettingsStatus[96];

/* the windows */
extern SHWINDOW SysCheckWindow;
extern SHWINDOW ExplorerWindow;
extern SHWINDOW PersonalizeWindow;
extern SHWINDOW NotepadWindow;
VOID SysCheckInitialize(VOID);
VOID SysCheckNoteKey(VOID);
VOID ExplorerInitialize(VOID);
VOID PersonalizeInitialize(VOID);
VOID NotepadInitialize(VOID);
extern SHWINDOW CmdWindow;
extern SHWINDOW MineWindow;
VOID CmdInitialize(VOID);
extern SHWINDOW SetupWindow;
VOID SetupInitialize(VOID);
extern BOOLEAN ShAnimations, ShAccelerate3d, ShAutoResize;   /* [Display] in settings.ini */
extern BOOLEAN ShShowHiddenFiles, ShShowSuperHidden, ShFullPathTitle;   /* Apex99: Folder Options */
extern BOOLEAN ShSetupMode;                  /* started from the disc: the Setup environment (shell.c) */
VOID ShLeaveSetupMode(VOID);                 /* on to the desktop ("Try ApexOS") */
extern BOOLEAN ShFirstBoot;                  /* setup.ini FirstBoot=1: the account, theme and network are still to be chosen */
VOID SetupBeginFirstBoot(VOID);
/* ApexOS 2003's OOBE (oobe.c), and what it asks Setup to do (setup.c) */
extern SHWINDOW OobeWindow;
VOID     OobeBegin(VOID);
BOOLEAN  SetupMigratedUser(PCHAR Name, ULONG Size);
NTSTATUS SetupCreateFirstAccount(PCSTR Name, PCSTR Password, PCSTR Computer);
VOID SetupBeginFirstBoot(VOID);              /* setup.c: the First Boot pages, in the Setup environment */
VOID SetupBeginGuiPhase(VOID);                 /* Apex99: the Setup Wizard, after the text screens copied the files */
BOOLEAN SetupGuiPending(VOID);                 /* ...when \SystemRoot\GUISETUP.INI says so */
VOID ShFirstBootSelectUser(PCSTR Name);      /* shell.c: First Boot's new account, before Ultimate's extras go in */
VOID ShFirstBootDone(BOOLEAN HasPassword);   /* shell.c: load what First Boot saved and go to the desktop */
VOID SetupStartTextMode(VOID);
ULONG SetupUpgradeColors(VOID);             /* setup.c: Apex99's colour depth, for the upgrade's screens */
BOOLEAN SetupUpgradeFinishPending(VOID);     /* ApexOS 2003: an upgrade from the running ApexOS finishes (UPFINISH.INI) */
int     SetupUpgradeFinishStage(VOID);
VOID    SetupBeginUpgradeFinish(VOID);      /* Apex99: Setup from the disc starts in its text screens (setup.c) */
PSURFACE SetupBuildBackground(LONG W, LONG H);
PSURFACE SetupBuildToyBackground(LONG W, LONG H, PCSTR Tag);   /* ApexOS 2003: the GUI Setup's and the OOBE's */
/* product keys (prodkey.c) */
enum { ED_NONE = -1, ED_HOME, ED_PROFESSIONAL, ED_WORKSTATION, ED_SERVER, ED_MEDIACENTER, ED_ULTIMATE, ED_STARTER /* Milestone 30 */,
       ED_ENTERPRISE, ED_BUSINESS, ED_EMBEDDED /* Milestone 38 */, ED_STUDENT, ED_EDUCATOR /* Milestone 39 */, ED_COUNT };
enum { ARCH_X86, ARCH_X64, ARCH_LEGACY = -1 };
extern const PCSTR ShEditionNames[ED_COUNT];
extern const PCSTR ShArchNames[2];           /* "x86", "x86-64" */
extern BOOLEAN ShServerDisc;                 /* booted from (or installed from) the ApexOS Server disc */
extern int ShDiscEdition, ShDiscArch;        /* the disc's \APEX\EDITION.INI (ED_NONE: a disc without one) */
enum { FEAT_DESKTOP_APPS, FEAT_ADMIN_TOOLS, FEAT_SYSADMIN, FEAT_SERVER, FEAT_MEDIACENTER, FEAT_ULTIMATE, FEAT_FULL_DESKTOP /* not Starter */,
       FEAT_VIRTUAL_PC /* Apex Internal PC: Professional, Workstation, Ultimate (Milestone 34) */,
       FEAT_OFFICE_BUILTIN /* Apex Office installed with the system: Ultimate, Business */,
       FEAT_ENTERPRISE /* Remote Desktop and the IT tools */,
       FEAT_LOCKED_LOOK /* Enterprise: the logo background, always */,
       FEAT_EMBEDDED /* the Theater POS sample, the lean install */,
       FEAT_PLAIN_SCREENS /* the plain boot screen and the Login Box only: Server, Enterprise, Business, Embedded */,
       FEAT_NOT_EMBEDDED /* the extras Embedded leaves out: ApexZIP, Game Controllers, Speech */,
       FEAT_BROWSER /* Apex Thundershock: not Server or Embedded */,
       FEAT_SCHOOL /* Student and Educator (Milestone 39): a classroom's computers */,
       FEAT_CLASSROOM /* Classroom, to watch and guide a lab's computers: Educator */,
       FEAT_STUDENT /* a lab computer the teacher's Classroom can see: Student */ };
VOID ShLoadDiscEdition(VOID);
int  ShCheckProductKeyEx(PCSTR Key, int *Arch);  /* the edition and its architecture (ARCH_LEGACY: a key from before Milestone 20) */
int     ShEffectiveEdition(VOID);
BOOLEAN ShEditionHas(ULONG Feature);         /* what this edition comes with */
BOOLEAN ShThemeAllowedFor(int Edition, ULONG Theme);   /* the themes each edition comes with */
BOOLEAN ShThemeAllowed(ULONG Theme);         /* ... this installation's */
ULONG   ShFirstAllowedTheme(int Edition);    /* its default when the usual one isn't there (Server: Classic) */
PCSTR   ShEditionName(VOID);                 /* "ApexOS Professional" */
int  ShCheckProductKey(PCSTR Key);           /* the edition, or ED_NONE */
VOID ShFormatProductKey(PCSTR In, PCHAR Out); /* XXXXX-XXXXX-... from what was typed */
extern int  ShEdition;                       /* from setup.ini */
extern CHAR ShComponents[200];               /* "Paint,Browser,..." from setup.ini; empty = everything */
BOOLEAN ShComponentInstalled(PCSTR Name);
VOID ShHashPassword(PCSTR Folder, PCSTR Password, PCHAR Out);   /* accounts.c, 16 hex digits */
extern CHAR ShUserName[64], ShComputerName[64];     /* from Setup (C:\ApexOS\setup.ini) */
extern CHAR ShOwnerName[64], ShOrgName[64], ShWorkgroup[32];   /* Apex99: the registered owner, organization and workgroup */
/* user accounts (accounts.c) */
#define SH_MAX_ACCOUNTS 8
typedef struct _SH_ACCOUNT {
    CHAR Name[32];
    CHAR Folder[40];            /* under C:\Users */
    BOOLEAN Admin;
    CHAR Hash[17];              /* empty = no password */
    ULONG Picture;              /* 1..8 */
} SH_ACCOUNT;
extern SH_ACCOUNT ShAccounts[SH_MAX_ACCOUNTS];
extern ULONG ShAccountCount;
extern int ShCurrentAccount;                        /* -1 = nobody (the disc, or not installed) */
extern CHAR ShUserFolder[64];
VOID     ShLoadAccounts(VOID);
NTSTATUS ShSaveAccounts(VOID);
int      ShAutoLogonAccount(VOID);
VOID     ShSelectAccount(int i);
int      ShFindAccount(PCSTR Name);
int      ShCreateAccount(PCSTR Name, BOOLEAN Admin);
VOID     ShDeleteAccount(int i);
BOOLEAN  ShRenameAccount(int i, PCSTR Name);
BOOLEAN  ShAccountHasPassword(int i);
BOOLEAN  ShCheckPassword(int i, PCSTR Password);
VOID     ShSetPassword(int i, PCSTR Password);
ULONG    ShAdminCount(VOID);
BOOLEAN  ShIsAdmin(VOID);                           /* the signed-in user */
BOOLEAN  ShValidAccountName(PCSTR Name, PCHAR Why, ULONG WhySize);
VOID     ShAccountsChanged(VOID);                   /* shell.c: save, and repaint what shows them */
/* User Account Control (uac.c) */
typedef VOID (*SH_UAC_CALLBACK)(PVOID Context, BOOLEAN Allowed);
VOID     ShElevate(PCSTR Program, PAPXIMAGE Icon, SH_UAC_CALLBACK Callback, PVOID Context);
BOOLEAN  ShElevated(PSHWINDOW w);                   /* TRUE without accounts */
BOOLEAN  ShPathProtected(PCWSTR Path);              /* C:\ApexOS, other people's folders */
BOOLEAN  ShPathPrivate(PCWSTR Path);                /* other people's folders */
BOOLEAN  ShMayWrite(PSHWINDOW w, PCWSTR Path);
PCSTR    ShTitle(PSHWINDOW w);                      /* "Administrator: ..." when elevated */
extern BOOLEAN ShProfilesUnlocked;
BOOLEAN  ShUacShowing(VOID);
VOID     UacPaint(PSURFACE s, LONG W, LONG H);
VOID     UacMouse(LONG x, LONG y, BOOLEAN Down);
VOID     UacKey(PKEY_EVENT k);
VOID     ShUacShow(BOOLEAN On);                     /* shell.c: dim the screen and hand it input */
VOID     ShLaunchProgramElevated(const SH_PROGRAM *p);
/* Family Controls (family.c, Milestone 32): set in Apex Family Controls, kept here */
#define FAMILY_GAME_LEVELS 6                     /* Early Childhood .. Adults Only */
#define FAMILY_MOVIE_LEVELS 5                    /* G .. NC-17 */
extern PCSTR const FamilyGameRatings[FAMILY_GAME_LEVELS], FamilyMovieRatings[FAMILY_MOVIE_LEVELS];
typedef struct _FAMILY_RULES {
    BOOLEAN On;
    ULONG DayMinutes[7];                         /* Sunday..Saturday; 0 = no daily limit */
    CHAR Hours[7][25];                           /* '1' = that hour allowed */
    UCHAR GameRating, MovieRating;               /* the highest allowed */
    BOOLEAN GameUnrated, MovieUnrated, InstallAsk;
    CHAR Blocked[256];                           /* program names, comma-separated */
} FAMILY_RULES;
VOID     FamilyLoad(VOID);
NTSTATUS FamilySave(VOID);
VOID     FamilyDefaults(FAMILY_RULES *R);
FAMILY_RULES *FamilyRules(int Account);
BOOLEAN  FamilyControlled(int Account);
BOOLEAN  FamilyActive(VOID);                     /* the signed-in account is controlled */
ULONG    FamilyMinutesUsed(int Account);
LONG     FamilyMinutesLeft(int Account);         /* -1 = no limit */
BOOLEAN  FamilyMaySignIn(int Account, PCHAR Why, ULONG WhySize);
VOID     FamilyTick(BOOLEAN AtLogon);
int      FamilyGameRating(PCSTR Name);           /* -1 unrated */
VOID     FamilySetGameRating(PCSTR Name, int Rating);
int      FamilyMovieRating(PCWSTR Path);
VOID     FamilySetMovieRating(PCWSTR Path, int Rating);   /* -1 removes */
BOOLEAN  FamilyMayRun(PCSTR Name, BOOLEAN Game, VOID (*Run)(PVOID), PVOID Ctx);
BOOLEAN  FamilyMayWatch(PCWSTR Path, VOID (*Run)(PVOID), PVOID Ctx);
BOOLEAN  FamilyIsInstaller(PCWSTR Path);
BOOLEAN  FamilyPathProtected(PCWSTR Path);
BOOLEAN  FamilyInstallCheck(PCWSTR Path, VOID (*Run)(PVOID), PVOID Ctx);
VOID     FamilyLog(int Account, PCSTR What);
VOID     LogonRefuse(PCSTR Why);                 /* logon.c: a message over the Welcome screen */
/* the Welcome screen (logon.c) */
enum { LOGON_WELCOME, LOGON_LOCKED, LOGON_SWITCH };
VOID     LogonBegin(ULONG Mode, LONG W, LONG H);
VOID     LogonSetMessage(PCSTR Text);             /* NULL = back to the tiles */
VOID     LogonSetBusy(BOOLEAN Busy);              /* the spinning ring beside "Welcome" / "Logging off..." */
RECT     LogonSpinnerRect(VOID);                  /* where it is (to redraw just that) */
VOID     LogonPaint(PSURFACE s, LONG W, LONG H);
VOID     LogonPaintPreview(PSURFACE s, LONG W, LONG H, BOOLEAN Box, ULONG Style);   /* previews (Login Screen, Personalize) */
BOOLEAN  LogonNeedsFrame(VOID);                   /* the lock screen's clock or its lifting wants a redraw */
BOOLEAN  ShLogonBoxStyle(VOID);                   /* the Log On box instead of the Welcome screen (logon.ini) */
NTSTATUS ShSetLogonBoxStyle(BOOLEAN Box);
/* the boot screen's and login screen's looks (bootstyle.c, Milestone 26) */
enum { SCREEN_FLUENT, SCREEN_METRO8, SCREEN_METRO10, SCREEN_AERO, SCREEN_XP, SCREEN_CLASSIC, SCREEN_STYLES,
       SCREEN_MATCH = SCREEN_STYLES };        /* login screen only: the theme's own (the default, Milestone 32) */
enum { BOOT_Y2K = SCREEN_STYLES, BOOT_80S, BOOT_STYLES };   /* boot screens only, with Apex Plus's themes (Milestone 39) */
extern PCSTR const ShScreenStyleNames[BOOT_STYLES];
VOID     ShPreviewBootScreen(ULONG Style);        /* shell.c: the boot screen for a few seconds */
VOID     ShPreviewLoginScreen(ULONG Style);       /* shell.c: the login screen for a few seconds */
ULONG    ShBootScreenStyle(VOID);
ULONG    ShLoginScreenStyle(VOID);                /* the look in use (SCREEN_MATCH worked out) */
ULONG    ShLoginScreenChoice(VOID);               /* what's chosen: one of the looks, or SCREEN_MATCH */
NTSTATUS ShSetBootScreenStyle(ULONG Style);       /* STATUS_NOT_FOUND: saved, but not started from an installed ApexOS */
NTSTATUS ShSetLoginScreenStyle(ULONG Style);
extern SHWINDOW LogonStyleWindow;
/* the Fluent, Metro and Metro 2015 login screens' background (Milestone 40), in logon.ini */
enum { LBACK_DESIGN, LBACK_PICTURE, LBACK_COLOR };
typedef struct _LOGON_BACK {
    ULONG   Kind;                   /* LBACK_DESIGN: the screen's own; or a picture, or a colour */
    ULONG   Color;                  /* RGB */
    BOOLEAN Blur;                   /* the picture blurred behind the accounts, like Windows 11 */
    BOOLEAN Lock;                   /* the lock screen shows it too (otherwise the desktop picture) */
    WCHAR   Path[260];              /* the picture: C:\ApexOS\logonpic.* (a copy, so every account sees it) */
} LOGON_BACK;
VOID     ShGetLogonBack(LOGON_BACK *Back);
NTSTATUS ShSetLogonBack(const LOGON_BACK *Back);
BOOLEAN  ShLogonBackApplies(ULONG Style);         /* Fluent, Metro and Metro 2015 */
VOID     LogonPreviewBack(const LOGON_BACK *Back); /* logon.c: the preview's background (NULL: the saved one) */
VOID     LogonPreviewLock(BOOLEAN On);              /* logon.c: previews show the lock screen instead */
VOID     LogonReloadBack(VOID);                    /* logon.c: read logon.ini's background again */
PSURFACE ShLoadFillPicture(PCWSTR Path, LONG W, LONG H);   /* shell.c: a picture filling W x H, cropped */
/* the shutdown and restart screens (Milestone 27): one per Windows era, or the theme's own */
enum { EXIT_FLUENT, EXIT_METRO8, EXIT_METRO10, EXIT_AERO, EXIT_XP, EXIT_CLASSIC, EXIT_STYLES, EXIT_MATCH = EXIT_STYLES };
extern PCSTR const ShExitStyleNames[EXIT_STYLES + 1];
extern ULONG ShExitStyle;                       /* EXIT_MATCH (the default) or one of the styles; settings.ini */
ULONG   ShEffectiveExitStyle(VOID);
VOID    LogonPaintExit(PSURFACE s, LONG W, LONG H, ULONG Style, BOOLEAN Restart);
RECT    LogonExitSpinnerRect(LONG W, LONG H, ULONG Style);
VOID    ShPreviewExitScreen(ULONG Style, BOOLEAN Restart);
VOID     LogonStyleInitialize(VOID);
VOID     LogonMouse(LONG x, LONG y, BOOLEAN Down);
VOID     LogonKey(PKEY_EVENT k);
VOID     ShLogonFinished(int Account);              /* shell.c: sign in (or unlock) */
VOID     ShLogonPower(int Cmd);                     /* shell.c: shut down or restart from the Welcome screen */
extern SHWINDOW UserAccountsWindow;
VOID     UserAccountsInitialize(VOID);
VOID     UserAccountsOpen(int Account);             /* opens on that account's page (-1 = the list) */
VOID MineInitialize(VOID);
extern SHWINDOW ControlPanelWindow;
extern SHWINDOW TaskManagerWindow;
VOID TaskManagerInitialize(VOID);
/* Screen Resolution (display.c) */
extern SHWINDOW DisplayWindow;
extern ULONG ShSavedResW, ShSavedResH;
VOID     DisplayInitialize(VOID);
NTSTATUS ShChangeResolution(ULONG Width, ULONG Height);   /* shell.c: switch and re-lay-out everything */
/* Taskbar Properties (tbprops.c) */
typedef struct _SH_TASKBAR_SETTINGS {
    BOOLEAN AutoHide, Small, Top, Clock, Speaker, ShowDesktop;
    UCHAR MenuStyle;            /* SMS_*: the Start menu */
    UCHAR Combine;              /* TBC_* (Milestone 25) */
} SH_TASKBAR_SETTINGS;
enum { TBC_ALWAYS, TBC_FULL, TBC_NEVER };   /* "Always combine, hide labels", "Combine when taskbar is full", "Never combine" */
enum { SMS_DEFAULT, SMS_STANDARD, SMS_CLASSIC };   /* the theme's (Classic: Windows 95's), the theme's modern one, Classic */
extern SH_TASKBAR_SETTINGS ShTaskbar;
VOID ShApplyTaskbar(VOID);
extern SHWINDOW TaskbarPropsWindow;
/* datetime.c (Milestone 36): time zones, daylight saving time and internet time */
extern SHWINDOW DateTimeWindow;
VOID DateTimeInitialize(VOID);
VOID DtTick(VOID);
int  DtZoneCount(VOID);
PCSTR DtZoneName(int Zone);
int  DtCurrentZone(VOID);
VOID DtSetZone(int Zone);
VOID InvalidateTaskbarClock(VOID);
/* cliphist.c (Milestone 36): Win+V */
extern SHWINDOW ClipHistoryWindow;
VOID ClipHistoryInitialize(VOID);
VOID ShClipHistoryAdd(PCSTR Text, ULONG Length);
VOID ShShowClipHistory(VOID);
PSHWINDOW ShTopWindow(VOID);                   /* the active window, NULL when the desktop has the focus */
VOID ShSendKey(PSHWINDOW w, USHORT Code, BOOLEAN E0, CHAR Ch, BOOLEAN Shift, BOOLEAN Ctrl, BOOLEAN Alt);
VOID TaskbarPropsInitialize(VOID);
/* your own colours and background (appearance.c) */
enum { WS_THEME, WS_BUILTIN, WS_FILE, WS_COLOR };                 /* where the wallpaper comes from */
enum { WP_FILL, WP_FIT, WP_STRETCH, WP_TILE, WP_CENTER };         /* picture position */
typedef struct _SH_APPEARANCE {
    BOOLEAN CustomColor;        /* the glass colour is Color instead of the theme's */
    ULONG Color;
    ULONG WallSource, WallIndex;
    WCHAR WallPath[260];
    ULONG WallColor, WallPos;
    /* Metro Light and Dark's Start screen (Windows 8's): its own background, pattern and tiles */
    BOOLEAN StartCustom;        /* the background is StartColor instead of the theme's */
    ULONG StartColor;
    ULONG StartPattern;         /* SP_* */
    BOOLEAN StartTilesAccent;   /* every tile in the accent colour, not each app's own */
    /* Apex99: Display Properties' Colors tab (Apex97's): the scheme's own colours instead of the theme's */
    BOOLEAN SchemeCustom;
    ULONG SchemeTitle, SchemeTitle2, SchemeFace, SchemeHot;
} SH_APPEARANCE;
enum { SP_LINES, SP_CIRCLES, SP_SQUARES, SP_NONE, SP_COUNT };
extern const PCSTR ShStartPatterns[SP_COUNT];
VOID    SmWin8PaintPreview(PSURFACE s, RECT r);      /* smlayout.c: a little Start screen, for Window Color */
BOOLEAN ShMetro8(VOID);                             /* Metro Light or Dark (Windows 8's look), not Metro 2015 */
BOOLEAN ShWallpaperLocked(VOID);                     /* shell.c: Enterprise keeps the ApexOS background (Milestone 38) */
extern SH_APPEARANCE ShAppearance;
extern const PCSTR ShWallPositions[5];
PSURFACE ShBuildWallpaper(VOID);                    /* NULL = use the theme's */
BOOLEAN ShAppearanceSetting(PCSTR Key, PCSTR Value);
ULONG   ShAppearanceWriteSettings(PCHAR Out, ULONG Size);
VOID    ShApplyAppearance(BOOLEAN Background);      /* shell.c: recolour, and rebuild the wallpaper */
VOID    ShRgbToHsv(ULONG c, PULONG H, PULONG S, PULONG V);
ULONG   ShHsvToRgb(ULONG H, ULONG S, ULONG V);
VOID    ShCustomPalette(ULONG Tint, PULONG Accent, PULONG Taskbar);
extern SHWINDOW BackgroundWindow, WindowColorWindow;
VOID    AppearanceInitialize(VOID);
/* screen savers (scrsave.c) */
enum { SS_NONE, SS_BUBBLES, SS_AURORA, SS_STARFIELD, SS_MYSTIFY, SS_LOGO, SS_BLANK, SS_COUNT };
extern const PCSTR ShSaverNames[SS_COUNT];
extern ULONG ShSaverKind, ShSaverWait;
VOID    ShSaverBegin(ULONG Kind, PSURFACE Screen);
VOID    ShSaverFrame(PSURFACE Screen);
BOOLEAN ShScreenSaverSetting(PCSTR Key, PCSTR Value);
ULONG   ShScreenSaverWriteSettings(PCHAR Out, ULONG Size);
VOID    ShStartScreenSaver(ULONG Kind);            /* shell.c: runs it full screen until input */
extern SHWINDOW ScreenSaverWindow;
VOID    ScreenSaverInitialize(VOID);
VOID ControlPanelInitialize(VOID);
/* Apex99's classic controls (classic99.c) */
VOID Cl99Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br);
VOID Cl99Raised(PSURFACE s, RECT r);
VOID Cl99Sunken(PSURFACE s, RECT r, ULONG Fill);         /* Fill 0: just the edge */
VOID Cl99Group(PSURFACE s, RECT r, PCSTR Title);
VOID Cl99TextDim(PSURFACE s, LONG x, LONG y, PCSTR Text);
VOID Cl99Button(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Pressed, BOOLEAN Default, BOOLEAN Enabled);
VOID Cl99Combo(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Enabled);
VOID Cl99Check(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN Enabled);
RECT Cl99CheckLabel(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN Checked, BOOLEAN Enabled);   /* s NULL: just the rectangle */
VOID Cl99Tabs(PSURFACE s, RECT Page, PCSTR const *Names, int Count, int Current, RECT *Out);
VOID Cl99Slider(PSURFACE s, RECT r, ULONG Pos, ULONG Max);
ULONG Cl99SliderPos(RECT r, LONG X, ULONG Max);
VOID Cl99Spin(PSURFACE s, RECT r);
VOID Cl99Fade(PSURFACE s, RECT r, ULONG A, ULONG B);
RECT Cl99Monitor(PSURFACE s, LONG Cx, LONG Top);         /* its screen */
VOID Cl99List(PSURFACE s, RECT r, PCSTR const *Items, int Count, int Top, int Sel, LONG RowH);
VOID Cl99MenuBar(PSURFACE s, RECT Bar, PCSTR const *Names, int Count, int Hot, int Pressed, RECT *Out);
VOID Cl99ScrollBar(PSURFACE s, RECT r, BOOLEAN Vertical, LONG Pos, LONG Page, LONG Total);
VOID Cl99StatusBar(PSURFACE s, RECT r, PCSTR const *Texts, const LONG *Widths, int Count);
VOID Cl99ToolButton(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Down);
VOID DisplayOpenAt(int Page);                            /* 0 Background, 1 Screen Saver, 2 Colors, 3 Settings, 4 Plus! */
extern SHWINDOW DesktopThemesWindow;
VOID DesktopThemesInitialize(VOID);
/* Administrative Tools (admintools.c): 0 Disk Management, 1 Event Viewer, 2 Network Utilities, 3 System */
extern SHWINDOW AdminToolsWindow;
VOID AdminToolsInitialize(VOID);
VOID AdminToolsShow(ULONG Which);
/* Apex Security (security.c) */
extern SHWINDOW SecurityWindow;
VOID SecurityInitialize(VOID);
BOOLEAN SecCheckNewFile(PCWSTR Path);       /* a file that just arrived: TRUE = it was a threat and is in quarantine */
VOID ShShutDownDialog(VOID);
VOID ShLogOffDialog(VOID);                  /* ApexOS 2003: Start > Log Off (logon.c) */                /* Apex99: Start > Shut Down... (logon.c) */
VOID ShExitWindows(BOOLEAN Restart);       /* asks apps with unsaved work first */
NTSTATUS ShSetBootResolution(ULONG Width, ULONG Height);   /* Milestone 35: EDITION.INI's Resolution= */
VOID NotepadOpenFile(PCWSTR Path);         /* from Computer: opens it (asks to save first) */
VOID ExplorerRefresh(VOID);                /* re-read the current folder if Computer is open */
VOID ExplorerOpenFolder(PCWSTR Path);       /* opens a Computer window at a folder (a new one if one is open) */
VOID ExplorerOpenNew(VOID);                  /* "Computer": a new window when one is open already */
PSHWINDOW ExplorerActiveWindow(VOID);        /* the Computer window used last */
BOOLEAN ShIsTextFileName(PCWSTR Name);

/* icons loaded from \SystemRoot\SYSTEM32\ICONS */
typedef struct _SH_ICONS {
    PAPXIMAGE Folder, Folder16, Doc, Doc16, Txt, Txt16, Hdd, Hdd16, Cd, Cd16, Pc, Pc16, Notepad, Notepad16;
    PAPXIMAGE Cmd, Cmd16, Mine, Mine16, Setup, Setup16;
    PAPXIMAGE Speaker, Speaker16, Copy, Copy16;
    PAPXIMAGE MbError, MbWarn, MbInfo, MbQuestion;   /* 32x32, NULL if missing */
    PAPXIMAGE Display, Display16, ScrSave, ScrSave16, Taskbar, Taskbar16, Palette, Palette16;
    PAPXIMAGE Picture, Picture16, CPanel, CPanel16, TaskMgr, TaskMgr16, Users, Users16, Shield, Shield16,
              Garbage, Garbage16, GarbageFull, GarbageFull16, Paint, Paint16, Cards, Cards16, Media, Media16, Pinball, Pinball16, Photos, Photos16,
              Floppy, Floppy16, Usb, Usb16, Browser, Browser16, Network, Network16,
              Admin, Admin16, Events, Events16, Security, Security16,
              FDesktop, FDesktop16, FDownloads, FDownloads16, FDocuments, FDocuments16, FMusic, FMusic16,
              FPictures, FPictures16, FVideos, FVideos16,
              Server, Server16, SysAdmin, SysAdmin16, Connect, Connect16, MediaCenter, MediaCenter16, Mouse, Mouse16;
    PAPXIMAGE Zip, Zip16;                        /* Milestone 33: compressed folders, ApexZIP */
    PAPXIMAGE Vpc, Vpc16;                        /* Milestone 34: Apex Internal PC */
    PAPXIMAGE Clock, Clock16;                    /* Milestone 36: Date and Time */
    PAPXIMAGE Ease, Ease16;                      /* Milestone 37: Ease of Access */
    PAPXIMAGE Pos, Pos16, Rdp, Rdp16, Inventory, Inventory16, Policy, Policy16;   /* Milestone 38: the new editions' programs */
    PAPXIMAGE Classroom, Classroom16;            /* Milestone 39: Educator's Classroom */
    PAPXIMAGE Keyboard, Keyboard16, Fonts, Fonts16, Printer, Printer16, GameCtl, GameCtl16, Hardware, Hardware16;   /* Apex99 */
    PAPXIMAGE Mail, Mail16, Themes, Themes16, System, System16, FolderOpt, FolderOpt16;
} SH_ICONS;
extern SH_ICONS ShIcons;
/* icon sets (Milestone 29): the icons in each era's style, in ICONS\<set> beside each icon */
enum { ICONSET_MATCH, ICONSET_FLUENT, ICONSET_METRO8, ICONSET_METRO10, ICONSET_AERO, ICONSET_LUNA, ICONSET_CLASSIC, ICONSET_COUNT };
extern ULONG ShIconSet;                      /* the choice (settings.ini IconSet=); MATCH follows the theme */
extern const PCSTR ShIconSetNames[ICONSET_COUNT];
ULONG ShEffectiveIconSet(VOID);
VOID  ShSetIconSet(ULONG Set);               /* and puts the icons on screen */
BOOLEAN ShIconSetMissing(PCSTR Product);     /* an installed product that came before icon sets (reinstall it for them) */


/* windows for ported programs (gamewin.c): usable from the program's own threads */
typedef struct _APEX_EVENT {
    int Type;                   /* APEX_EV_* */
    int Key;                    /* keys: the scan code, | 0x100 for E0 keys */
    int Ch;                     /* keys: the character typed, or 0 */
    int Mods;                   /* APEX_MOD_* */
    int X, Y;                   /* mouse: position in the client area */
    int DX, DY;                 /* mouse: movement (what a captured mouse sends) */
    int Button;                 /* 1 left, 2 right, 3 middle */
    int Wheel;                  /* +120 = one notch away from you */
    int W, H;                   /* resize: the new client size */
} APEX_EVENT;
enum { APEX_EV_NONE, APEX_EV_KEYDOWN, APEX_EV_KEYUP, APEX_EV_MOUSEMOVE, APEX_EV_BUTTONDOWN, APEX_EV_BUTTONUP,
       APEX_EV_WHEEL, APEX_EV_RESIZE, APEX_EV_FOCUS, APEX_EV_BLUR, APEX_EV_CLOSE, APEX_EV_MOUSELOST };
#define APEX_MOD_SHIFT 1
#define APEX_MOD_CTRL  2
#define APEX_MOD_ALT   4
int  ApexWinCreate(const char *Title, int Width, int Height, unsigned Flags);   /* a handle, or 0 */
void ApexWinDestroy(int h);
void ApexWinGetSize(int h, int *Width, int *Height);
void ApexWinSetSize(int h, int Width, int Height);
void ApexWinSetTitle(int h, const char *Title);
void ApexWinSetFullscreen(int h, int On);
int  ApexWinIsFullscreen(int h);
void ApexWinCaptureMouse(int h, int On);
int  ApexWinHasFocus(int h);
int  ApexWinPollEvent(int h, APEX_EVENT *Out);
int  ApexWinWaitEvent(int h, APEX_EVENT *Out, int TimeoutMs);       /* -1 = wait for ever */
void ApexWinPresent(int h, const uint32_t *Pixels, int Width, int Height, int Pitch);
void ApexWinSetIcon(int h, const char *Path);                                 /* an .AIM picture */
void ApexScreenGetSize(int *Width, int *Height);
void ApexMessageBox(int h, const char *Title, const char *Text);              /* waits for OK */
int  ApexClipboardGetText(char *Out, int Size);                               /* its length */
void ApexClipboardSetText(const char *Text, int Length);
void ApexOpenUrl(const char *Url);                                            /* in Apex Thundershock */
/* the shell's side */
VOID    ShGameInitialize(VOID);
VOID    ShGameDesktopTick(VOID);
PKEVENT ShGameWakeEvent(VOID);
BOOLEAN ShGameMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, LONG DX, LONG DY, PSHWINDOW Top, BOOLEAN Free);
BOOLEAN ShGameIsCaptured(PSHWINDOW Top);
VOID    ShGameReleaseMouse(VOID);
VOID    ShSetPointerHidden(BOOLEAN Hidden);

/* crashscreen.c (Milestone 27): the stop screen in the theme's style, and the report after a crash */
VOID ShCrashScreenUpdate(VOID);
VOID ShCrashReportAtStart(VOID);
VOID ShCrashNoticeAfterLogon(VOID);

/* restore.c (Milestone 27): System Restore */
extern SHWINDOW SystemRestoreWindow;
VOID SystemRestoreInitialize(VOID);
NTSTATUS ShCreateRestorePoint(PCSTR Description, PCSTR Type);
VOID ShRestoreWeeklyPoint(VOID);
VOID ShRestoreAtStart(VOID (*Status)(PCSTR));
VOID ShRestoreNoticeAfterLogon(VOID);

/* switcher.c (Milestone 27): Alt+Tab and window thumbnails */
int      ShEnumTaskWindows(PSHWINDOW *Out, int Max);
VOID     ShDrawWindowTo(PSURFACE s, PSHWINDOW w);
PSURFACE ShWindowThumbnail(PSHWINDOW w, LONG MaxW, LONG MaxH);
VOID     ShSwitcherPaint(PSURFACE s);
BOOLEAN  ShSwitcherActive(VOID);
RECT     ShSwitcherBounds(VOID);
BOOLEAN  ShSwitcherStart(BOOLEAN Back);
BOOLEAN  ShSwitcherKey(USHORT Code, BOOLEAN E0, BOOLEAN Up, BOOLEAN Shift);
BOOLEAN  ShSwitcherClick(LONG X, LONG Y);

/* actioncenter.c (Milestone 27): notifications, quick settings, the calendar */
extern BOOLEAN ShNightLight, ShFocusAssist, ShAirplane, ShDarkApps;
VOID     ShAcAddNote(PCSTR Title, PCSTR Text);
VOID     ShAcPaint(PSURFACE s);
BOOLEAN  ShAcOpen(VOID);
RECT     ShAcBounds(VOID);
VOID     ShAcClose(VOID);
VOID     ShAcShow(int Which);
int      ShAcHitTest(LONG x, LONG y);
VOID     ShAcHover(int El);
VOID     ShAcClick(int El, LONG x);
VOID     ShAcSlide(LONG x);
VOID     ShSetDarkApps(BOOLEAN On);
VOID     ShSoundsForTheme(ULONG Theme);       /* sound.c */
extern ULONG ShDisplayScale;
NTSTATUS ShSetDisplayScale(ULONG Percent);       /* shell.c: 100, 125, 150 or 200 */
/* gadgets.c (Milestone 27) */
extern PCSTR const ShGadgetNames[4];
extern ULONG ShGadgetsShown;
extern LONG ShGadgetX[4], ShGadgetY[4];
RECT     ShGadgetRect(int g);
VOID     ShGadgetsTick(VOID);
VOID     ShGadgetsPaint(PSURFACE s);
int      ShGadgetHitTest(LONG x, LONG y);
VOID     ShGadgetHover(int Hit);
VOID     ShGadgetToggle(int g);
VOID     ShGadgetClick(int Hit);
VOID     ShGadgetMove(int Hit, LONG X, LONG Y);
VOID     StyDarkFilter(PSURFACE s, RECT r);

/* ------------------------------------------------------------ Milestones 28 - 38 */
/* power.c (Milestone 35): the battery, the lid and the battery flyout */
#define PW_CHANGED      1
#define PW_LID_SHUT     2
#define PW_LID_OPENED   4
BOOLEAN  PwTrayVisible(VOID);
int      PwPercent(VOID);
VOID     PwDrawBattery(PSURFACE s, LONG x, LONG y, LONG Width, ULONG Color, int Percent, BOOLEAN Charging, BOOLEAN Plugged);
VOID     PwDrawTrayIcon(PSURFACE s, LONG x, LONG y, ULONG Color);
RECT     PwFlyRect(RECT Tray, BOOLEAN Top, LONG ScreenW, LONG TaskbarEdge);
int      PwFlyHit(RECT r, LONG x, LONG y);
VOID     PwFlyClick(RECT r, int Element, LONG x);
VOID     PwFlyPaint(PSURFACE s, RECT r);
ULONG    PwTick(VOID);
VOID     PwBrightnessChanged(VOID);
/* vdesk.c (Milestone 36): virtual desktops, Task View and hot corners */
enum { HC_NOTHING, HC_TASKVIEW, HC_DESKTOP, HC_START, HC_ACTION, HC_SAVER, HC_LOCK, HC_COUNT };
extern ULONG ShDeskCount, ShCurDesk;
extern BOOLEAN ShTaskbarAllDesks, ShAltTabAllDesks;
extern UCHAR ShHotCorners[4];
extern PCSTR const ShHotCornerNames[HC_COUNT];
ULONG    ShWindowDesk(PSHWINDOW w);
VOID     ShSetWindowDesk(PSHWINDOW w, ULONG Desk);
BOOLEAN  ShOnCurrentDesk(PSHWINDOW w);
VOID     ShSwitchDesktop(ULONG Desk);
VOID     ShNewDesktop(BOOLEAN Go);
VOID     ShCloseDesktop(ULONG Desk);
VOID     ShMoveWindowToDesk(PSHWINDOW w, ULONG Desk, BOOLEAN Follow);
BOOLEAN  ShVdKey(USHORT Code, BOOLEAN E0, BOOLEAN Shift);
VOID     ShShowTaskView(VOID);
VOID     ShHotCornerTick(BOOLEAN Busy);
BOOLEAN  ShVdSetting(PCSTR Key, PCSTR Value);
ULONG    ShVdWriteSettings(PCHAR Out, ULONG Size);
VOID     ShShowOsd(PCSTR Text);                  /* the on-screen note in the middle ("Desktop 2", "Magnifier 200%"); NULL hides it */
VOID     ShOsdPaint(PSURFACE s);
VOID     ShVdTick(BOOLEAN Busy);                 /* the note, and the hot corners */
VOID     ShDesktopChanged(VOID);                 /* shell.c: windows came or went with a desktop switch */
VOID     ShRunHotCorner(ULONG Action);           /* shell.c: HC_* */
/* spotlight.c, quicklook.c (Milestone 36) */
VOID     ShShowSearch(VOID);
BOOLEAN  ShQuickLookOpen(VOID);
VOID     ShQuickLook(PSHWINDOW From, PCWSTR File);
VOID     ShQuickLookFollow(PCWSTR File);
/* Ease of Access (Milestone 37): narrator/narrator.c, access.c */
extern BOOLEAN ShNarratorOn;
extern ULONG ShNarratorRate;
extern PSHWINDOW ShFloatingWindow;           /* the On-Screen Keyboard: always on top, never takes the keyboard */
VOID     ShSpeak(PCSTR Text);
VOID     ShSpeakf(PCSTR Fmt, ...);
VOID     ShSpeakStop(VOID);
VOID     ShSetNarrator(BOOLEAN On);
VOID     ShNarratorKey(PKEY_EVENT k);
VOID     ShNarratorSpoken(PSHWINDOW w);
BOOLEAN  ShMagnifierFollow(LONG x, LONG y);
VOID     ShSetMagnifier(ULONG Zoom);
VOID     ShSetFilter(ULONG Filter);
VOID     ShToggleHighContrast(VOID);
BOOLEAN  ShAccessKey(USHORT Code, BOOLEAN E0, BOOLEAN Ctrl, BOOLEAN Shift);
BOOLEAN  ShAccessSetting(PCSTR Key, PCSTR Value);
ULONG    ShAccessWriteSettings(PCHAR Out, ULONG Size);
VOID     ShInjectKey(USHORT Code, BOOLEAN E0, BOOLEAN Up);     /* shell.c: a key as if typed (On-Screen Keyboard) */
VOID     ShInjectMouse(LONG X, LONG Y, ULONG Buttons, SHORT Wheel);   /* shell.c: the pointer, for Remote Desktop */
/* Remote Desktop (rdp.c, ApexOS Enterprise, Milestone 38) */
#define  RDP_PORT 3390
extern SHWINDOW RdpWindow;
VOID     RdpInitialize(VOID);
/* Classroom (classroom.c, Milestone 39): Educator watches and guides Student computers */
#define  CLASSROOM_PORT 3391
extern SHWINDOW ClassroomWindow, ClassSettingsWindow;
VOID     ClassroomInitialize(VOID);
VOID     ClassStartAgent(VOID);                     /* Student: the computer a teacher can watch */
BOOLEAN  ClassPump(VOID);                           /* the shell's loop: the teacher's commands and input */
BOOLEAN  ClassBlocksLocalInput(VOID);               /* "Eyes on your teacher": the keyboard and mouse are off */
VOID     ClassPaintOverlay(PSURFACE s);
VOID     RdpStartHost(VOID);                        /* at startup: listens if "Allow remote connections" is on */
BOOLEAN  RdpPumpInput(VOID);                        /* the shell's loop: a remote user's input, injected */
/* the IT tools (ittools.c, ApexOS Enterprise) and Theater POS (pos.c, ApexOS Embedded) */
extern SHWINDOW InventoryWindow, PolicyWindow, PosWindow;
VOID     ItToolsInitialize(VOID);
VOID     PosInitialize(VOID);
BOOLEAN  ShPolicyAllows(const SH_PROGRAM *p);       /* Policy Editor's restrictions for standard users */
BOOLEAN  ShPolicyBlocksRun(VOID);
/* autoplay.c, firewall.c (Milestone 38) */
BOOLEAN  ShReadAutorun(WCHAR Letter, PWCHAR Program, ULONG Chars, PCHAR Label, ULONG LabelSize);
BOOLEAN  ShRunAutorun(WCHAR Letter);
VOID     ShFirewallLoad(VOID);
BOOLEAN  SmMatch(PCSTR Hay, PCSTR Needle);           /* startmenu.c: case-insensitive "contains" */
/* shell.c */
VOID     ShShowNetworkChooser(VOID);             /* the Windows 7 network chooser above the tray (Milestone 25) */
BOOLEAN  ShIsPinnedToTaskbar(PCSTR Command);
VOID     ShPinToTaskbar(PCSTR Command, BOOLEAN Pin);
VOID     ShSleep(VOID);                          /* Milestone 35: the screen off, waiting for a key, the mouse or the power button */
int      ShOpenWindows(PSHWINDOW *Out, int Max);
/* style.c */
BOOLEAN  StyOwnCaptionButtons(VOID);
BOOLEAN  StyMacFrame(VOID);            /* Apex Plus 1984 and 1999: the close box on the left (Milestone 39) */
ULONG    StyClassicFace(VOID);
ULONG    StyClassicHot(VOID);

/* netfly.c (Milestone 25): the network chooser */
VOID     NfOpened(VOID);
BOOLEAN  NfChanged(VOID);
RECT     NfRect(RECT Tray, BOOLEAN Top, LONG ScreenW, LONG TaskbarEdge);
int      NfHit(RECT r, LONG x, LONG y);
VOID     NfClick(RECT r, int Element);
BOOLEAN  NfKey(PKEY_EVENT k);
VOID     NfPaint(PSURFACE s, RECT r);
BOOLEAN  NfTrayVisible(VOID);
VOID     NfDrawTrayIcon(PSURFACE s, LONG x, LONG y, ULONG Color);
/* the windows' initializers (Milestones 36 - 38) */
VOID     VdeskInitialize(VOID);
VOID     SearchInitialize(VOID);
VOID     QuickLookInitialize(VOID);
VOID     AccessInitialize(VOID);
VOID     FirewallInitialize(VOID);
VOID     AutoPlayInitialize(VOID);

/* logon.c: the Kid's Toy pieces, for Setup and the OOBE (ApexOS 2003) */
extern const ULONG ShToyColors[4];
VOID ShToyScene(PSURFACE s, LONG Width, LONG Height, PCSTR Tag);
VOID ShToyBox(PSURFACE s, RECT c, PCSTR Title);
VOID ShToyBubble(PSURFACE s, RECT b, ULONG Color, BOOLEAN Hot);
VOID ShToyBalls(PSURFACE s, LONG Cx, LONG Cy);
/* shell.c: Setup paints over its background (the GUI Setup's steps and billboards) */
typedef VOID (*SH_BACKDROP_FN)(PSURFACE s, LONG Width, LONG Height);
extern SH_BACKDROP_FN ShSetupBackdrop;

#endif
