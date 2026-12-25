/*
 * ofc.h - what every Apex Office program shares (in its ApexOS's era's style, OFC_YEAR below):
 *
 *   the Ribbon       tabs of groups of large and small buttons, drop-downs, galleries and
 *                    check boxes, with dialog launchers, contextual tabs, collapsing groups
 *                    when the window is narrow, Super ToolTips, and Minimize the Ribbon;
 *   Backstage        the File tab: Info, Recent, New, Save, Save As, Open, Close, Help, Exit;
 *   the Quick Access Toolbar, under the Ribbon, and the status bar;
 *   glyphs           the buttons' pictures, drawn (16 or 32 pixels);
 *   fonts            twenty families (the Office disc's FONTS), shown in their own type;
 *   pickers          colours, lists, popup menus;
 *   OFC_TEXT         a multi-line text box (ofcedit.c);
 *   and files, buffers and UTF-8 helpers.
 */
#pragma once
#include "apexprog.h"

/* ------------------------------------------------------------ which Apex Office this is
 * Every ApexOS has its own, built from these sources with -DOFC_YEAR=<year> (the Makefile):
 * 2000 Apex99's (Office 2000's look), 2003 ApexOS 2003's (Office XP's), 2008 ApexOS 2008's
 * (Office 2007's), 2011 ApexOS 2011's (Office 2010's), 2012 ApexOS 2012's and Touch's (Office
 * 2013's), 2015 ApexOS 15's (Office 2016's), 2026 Apex26's (Microsoft 365's). */
#ifndef OFC_YEAR
#define OFC_YEAR 2011
#endif
#define ERA_2000    (OFC_YEAR <= 2000)
#define ERA_XP      (OFC_YEAR > 2000 && OFC_YEAR <= 2003)
#define ERA_CLASSIC (OFC_YEAR <= 2003)              /* menus and toolbars */
#define ERA_2007    (OFC_YEAR > 2003 && OFC_YEAR <= 2008)
#define ERA_2010    (OFC_YEAR > 2008 && OFC_YEAR <= 2011)
#define ERA_2013    (OFC_YEAR > 2011 && OFC_YEAR <= 2012)
#define ERA_2016    (OFC_YEAR > 2012 && OFC_YEAR <= 2015)
#define ERA_365     (OFC_YEAR > 2015)
#define ERA_FLAT    (OFC_YEAR > 2011)               /* 2013 onwards */
#define OFC_STR2(x) #x
#define OFC_STR(x)  OFC_STR2(x)
#define OFC_PRODUCT "Apex Office " OFC_STR(OFC_YEAR)
#if OFC_YEAR <= 2000
#define OFC_LIKE "Office 2000"
#elif OFC_YEAR <= 2003
#define OFC_LIKE "Office XP"
#elif OFC_YEAR <= 2008
#define OFC_LIKE "Office 2007"
#elif OFC_YEAR <= 2011
#define OFC_LIKE "Office 2010"
#elif OFC_YEAR <= 2012
#define OFC_LIKE "Office 2013"
#elif OFC_YEAR <= 2015
#define OFC_LIKE "Office 2016"
#else
#define OFC_LIKE "Microsoft 365"
#endif

/* ------------------------------------------------------------ the program */
enum {                                      /* Backstage's commands and pages (OFC_APP.Backstage) */
    OBS_SAVE = 1, OBS_SAVEAS = 2, OBS_OPEN = 4, OBS_CLOSE = 8, OBS_INFO = 16, OBS_RECENT = 32,
    OBS_NEW = 64, OBS_HELP = 128, OBS_EXIT = 256,
    OBS_DOCUMENT = 511,                     /* all of them: a program of documents */
};
typedef struct _OFC_APP {
    PCSTR Name;                 /* "Apex Write" */
    ULONG Accent, AccentDark;   /* the File tab and Backstage */
    ULONG Backstage;            /* OBS_* */
    PCSTR const *Templates;     /* Backstage New: [0] is the blank one */
    ULONG TemplateCount;
    UCHAR Glyph;                /* the program's own glyph (G_*) */
    PCSTR Tagline;              /* Help: what it is */
} OFC_APP;

#define OFC_TABS_H   25
#define OFC_RIBBON_H 94
#define OFC_QAT_H    26
#define OFC_STATUS_H 23

/* ------------------------------------------------------------ the Ribbon's items */
enum {
    OB_BUTTON,                  /* does something */
    OB_TOGGLE,                  /* on or off (State.Checked) */
    OB_DROP,                    /* a box showing a choice (State.Text) that opens a list */
    OB_MENU,                    /* a button with an arrow: opens a menu */
    OB_COLOR,                   /* a colour button: the bar under its glyph is State.Color; its arrow opens the colours */
    OB_GALLERY,                 /* a row of tiles drawn by OFC_BAR.DrawTile; State.Count, State.Selected */
    OB_CHECK,                   /* a check box with its label */
    OB_LABEL,                   /* text */
};
enum {                          /* OFC_ITEM.Flags */
    OF_LARGE = 1,               /* a big button: 32-pixel glyph, label underneath; takes the group's height */
    OF_NOLABEL = 2,             /* small: the glyph only */
    OF_ROW = 4,                 /* starts a new row */
    OF_COL = 8,                 /* starts a new column of rows */
};
typedef struct _OFC_ITEM {
    int Id;                     /* >= OFC_FIRST */
    UCHAR Kind, Glyph;
    USHORT Flags;
    PCSTR Text;                 /* the label ("Format\nPainter" breaks a large button's label) */
    SHORT Width;                /* drop-downs and galleries: their width; 0 = automatic */
    PCSTR Tip;                  /* the Super ToolTip's text ("Bold (Ctrl+B)\nMake the text bold.") */
} OFC_ITEM;
typedef struct _OFC_GROUP {
    PCSTR Name;
    const OFC_ITEM *Items;
    USHORT Count;
    int Launcher;               /* the dialog launcher's command, or 0 */
} OFC_GROUP;
typedef struct _OFC_TAB {
    PCSTR Name;
    const OFC_GROUP *Groups;
    USHORT Count;
    int ShowId;                 /* a contextual tab: shown while GetState(ShowId).Checked */
    PCSTR Context;              /* "Picture Tools" */
    ULONG ContextColor;
} OFC_TAB;
#define OFC_GROUP_OF(name, items, launcher) { name, items, ARRAYSIZE(items), launcher }
#define OFC_TAB_OF(name, groups) { name, groups, ARRAYSIZE(groups), 0, NULL, 0 }

#define OFC_FIRST    1000
#define OFC_PALETTE  900        /* + index: a colour in the open colour picker */
#define OFC_LISTITEM 700        /* + index: a row of the open list (OfcListOpen); 699 = its scroll bar */
#define OFC_TABID    950        /* + index: a tab */
enum { OFC_MINIMIZE = 990, OFC_HELP, OFC_FILE = 999 };
#define OFC_TILE(item, i)  (0x100000 + ((item) - OFC_FIRST) * 256 + (i))    /* a gallery's tile */
#define OFC_GALBTN(item, b) (0x200000 + ((item) - OFC_FIRST) * 4 + (b))    /* its up, down and more buttons */
#define OFC_BS       0x300000   /* + n: Backstage's own elements */
#define OFC_COLLAPSED 0x400000  /* + group: a collapsed group's button */

/* what a click on the chrome comes to (OfcClick) */
enum {
    OFC_CMD_NONE, OFC_CMD_ITEM,             /* Id (Index: a gallery's tile, or -1), Anchor: where to drop a list from */
    OFC_CMD_NEW, OFC_CMD_OPEN, OFC_CMD_SAVE, OFC_CMD_SAVEAS, OFC_CMD_CLOSE, OFC_CMD_EXIT,
    OFC_CMD_RECENT,                         /* Path */
};
typedef struct _OFC_COMMAND {
    int Kind, Id, Index;
    RECT Anchor;
    WCHAR Path[260];
} OFC_COMMAND;

typedef struct _OFC_STATE {
    BOOLEAN Checked, Disabled;
    PCSTR Text;                 /* drop-downs: what to show */
    ULONG Color;                /* colour buttons: the bar under the glyph */
    LONG Count, Selected;       /* galleries */
    LONG TileW, TileH;          /* galleries: the tiles' size (default 64 x 56) */
} OFC_STATE;
typedef VOID (*OFC_GETSTATE)(int Id, OFC_STATE *State);
typedef VOID (*OFC_DRAWTILE)(int Id, LONG Index, PSURFACE s, RECT r, BOOLEAN Hot);

typedef struct _OFC_BAR {
    const OFC_APP *App;
    const OFC_TAB *Tabs;
    ULONG TabCount;
    OFC_GETSTATE GetState;
    OFC_DRAWTILE DrawTile;
    const OFC_ITEM *Qat;        /* the Quick Access Toolbar */
    ULONG QatCount;
    PCSTR DocName;              /* "Letter.rtf" */
    PCSTR (*Info)(VOID);        /* Backstage Info: "Label\tValue\n" lines */
    int Tab;                    /* the tab showing */
    BOOLEAN Minimized;          /* only the tabs show (Ctrl+F1, or double-click a tab) */
    BOOLEAN Backstage;          /* File is open */
    int BsPage;
    BOOLEAN NoQat;
} OFC_BAR;

VOID  OfcInit(OFC_BAR *B, PAPEX_PROGRAM_ARGS Args);            /* at the first run: fonts, recent files */
RECT  OfcContentRect(OFC_BAR *B, RECT Client);                 /* between the chrome's top and the status bar */
VOID  OfcPaintChrome(PSHWINDOW w, PSURFACE s, RECT c, OFC_BAR *B, PCSTR Status, PCSTR StatusRight);
int   OfcHitTest(OFC_BAR *B, RECT c, LONG x, LONG y);         /* > 0 an element, -1 the chrome's background, 0 not the chrome */
BOOLEAN OfcClick(OFC_BAR *B, PSHWINDOW w, RECT c, int Id, BOOLEAN Dbl, OFC_COMMAND *Out);   /* TRUE: Out says what to do */
BOOLEAN OfcKey(OFC_BAR *B, PSHWINDOW w, PKEY_EVENT k);         /* TRUE: the chrome took it (Ctrl+F1, Esc in Backstage...) */
VOID  OfcTick(OFC_BAR *B, PSHWINDOW w);                        /* ToolTips */
RECT  OfcItemRect(OFC_BAR *B, RECT c, int Id);                 /* where an item is (to drop a list under it) */
VOID  OfcShowTab(OFC_BAR *B, PSHWINDOW w, PCSTR Name);         /* e.g. a contextual tab when its object is picked */
VOID  OfcCloseBackstage(OFC_BAR *B, PSHWINDOW w);
VOID  OfcGlyph(PSURFACE s, RECT r, UCHAR Glyph, ULONG Ink);    /* 16 pixels, centred in r */
VOID  OfcGlyphLarge(PSURFACE s, RECT r, UCHAR Glyph);          /* 32 pixels */
/* shows the program's window: the first time, after a moment of its splash screen (Milestone 29) */
VOID  OfcOpen(OFC_BAR *B, PSHWINDOW Main, PAPEX_PROGRAM_ARGS Args);
VOID  OfcTitle(PSHWINDOW w, OFC_BAR *B, PCHAR Buf, ULONG Size, BOOLEAN Modified);   /* "Letter.rtf - Apex Write" */
/* the grey (or blue) around the pages, in the era's colour */
#define OFC_WORKSPACE (ERA_CLASSIC ? RGB(144, 144, 144) : ERA_2007 ? RGB(171, 190, 217) : ERA_2010 ? RGB(225, 228, 233) : ERA_365 ? RGB(240, 240, 240) : RGB(230, 230, 230))

/* recent files (Backstage Recent), kept per user and program */
VOID  OfcAddRecent(OFC_BAR *B, PCWSTR Path);

/* ------------------------------------------------------------ glyphs */
enum {
    G_NONE, G_BOLD, G_ITALIC, G_UNDERLINE, G_STRIKE, G_ALEFT, G_ACENTER, G_ARIGHT, G_BULLETS, G_NUMBERS,
    G_UNDO, G_REDO, G_TEXTCOLOR, G_HIGHLIGHT, G_FILL, G_SUM, G_CHART, G_NEWSLIDE, G_TEXTBOX, G_SHAPE, G_PICTURE,
    G_PLAY, G_SAVE, G_OPEN, G_NEW, G_CUT, G_COPY, G_PASTE, G_SORTUP, G_SORTDOWN, G_DELETE, G_GROW, G_SHRINK,
    G_INDENT, G_OUTDENT, G_BORDER, G_MERGE, G_WRAP, G_FIND, G_THEME, G_UP, G_DOWN,
    /* Office 2010's */
    G_AJUSTIFY, G_REPLACE, G_SELECT, G_PAINTER, G_CLEARFMT, G_SUBSCRIPT, G_SUPERSCRIPT, G_CASE, G_TABLE,
    G_PAGEBREAK, G_DATETIME, G_SYMBOL, G_LINK, G_HEADER, G_PAGENUM, G_MARGINS, G_ORIENT, G_PAGESIZE, G_COLUMNS,
    G_WORDCOUNT, G_SPELL, G_ZOOM, G_PRINT, G_MAIL, G_REPLY, G_REPLYALL, G_FORWARD, G_CALENDAR, G_CONTACT,
    G_TASK, G_SENDRECV, G_FLAG, G_ATTACH, G_INBOX, G_FOLDER, G_NOTEBOOK, G_SECTION, G_PAGE, G_TODO, G_STAR,
    G_DATABASE, G_QUERY, G_FORM, G_REPORT, G_KEY, G_FILTER, G_ROWADD, G_ROWDEL, G_FIELD, G_RUN, G_DATASHEET,
    G_DESIGN, G_CHECKBOX, G_DROPDOWN, G_DATE, G_OPTION, G_LAYOUT, G_PREVIEW, G_PUBLISH, G_SYNC, G_PEOPLE,
    G_DISCUSS, G_DOCLIB, G_WEB, G_CODE, G_SPLIT, G_HRULE, G_FORWARDOBJ, G_BACKOBJ, G_ROTATE, G_PAGES, G_REFRESH,
    G_PREV, G_NEXT, G_FX, G_CURRENCY, G_PERCENT, G_COMMA, G_DECINC, G_DECDEC, G_INSROW, G_INSCOL, G_FREEZE,
    G_TRANSITION, G_SORTER, G_NOTES, G_WRITE, G_SHEETS, G_SHOW, G_PUBLISHER, G_BASE, G_MAILAPP, G_NOTEAPP,
    G_FORMSAPP, G_FILLAPP, G_WORKSPACE, G_PAGESAPP, G_TEXTFIELD, G_NUMBERFIELD, G_HEADING, G_LINE, G_ELLIPSE,
    G_HELP, G_EXIT, G_INFO, G_RECENT, G_CLOSE, G_SAVEAS, G_STYLES, G_INVITE, G_LIST, G_TAG, G_ACCOUNT, G_PEN,
    G_COUNT
};

/* ------------------------------------------------------------ the colour picker: a drop-down drawn over the window */
extern const ULONG OfcColors[40];
VOID    OfcPaletteOpen(PSHWINDOW w, RECT Anchor, int ForId, BOOLEAN AllowNone);
BOOLEAN OfcPaletteIsOpen(VOID);
int     OfcPaletteFor(VOID);
VOID    OfcPaletteClose(PSHWINDOW w);
VOID    OfcPalettePaint(PSURFACE s, int Hot);
int     OfcPaletteHit(LONG x, LONG y);                        /* OFC_PALETTE + i, OFC_PALETTE + 40 = none, or 0 */
BOOLEAN OfcPaletteColor(int Element, PULONG Color);          /* FALSE: "No colour" */

/* ------------------------------------------------------------ a list drawn over the window (fonts, sizes...) */
typedef PCSTR (*OFC_LISTTEXT)(LONG Index, PAPXFONT *Font);   /* Font: draw the row in it (NULL: the UI's) */
VOID    OfcListOpen(PSHWINDOW w, RECT Anchor, int ForId, LONG Count, OFC_LISTTEXT Text, LONG Current, LONG RowH, LONG Width);
BOOLEAN OfcListIsOpen(VOID);
int     OfcListFor(VOID);
VOID    OfcListClose(PSHWINDOW w);
VOID    OfcListPaint(PSURFACE s, int Hot);
int     OfcListHit(LONG x, LONG y);                          /* OFC_LISTITEM + i, 699 (inside, not a row), or 0 */
BOOLEAN OfcListWheel(PSHWINDOW w, LONG Delta);
/* the overlays (palette, list) together: paint after everything; hit before everything */
VOID    OfcOverlaysPaint(PSURFACE s, int Hot);
int     OfcOverlaysHit(LONG x, LONG y);
BOOLEAN OfcOverlayOpen(VOID);
VOID    OfcOverlaysClose(PSHWINDOW w);

/* ------------------------------------------------------------ fonts */
typedef struct _OFC_FAMILY {
    PCSTR Name;                 /* "Apex Body" */
    PCSTR Stands;               /* the Office font it stands in for, written to files beside it ("Calibri") */
    PCSTR Also;                 /* other names it answers to when a file asks ("arial|helvetica") */
    UCHAR Generic;              /* DF_SANS, DF_SERIF or DF_MONO: the RTF family and the stand-in when it's missing */
    UCHAR Styles;               /* 1 regular, 2 bold, 4 italic, 8 bold italic */
} OFC_FAMILY;
enum { DF_SANS, DF_SERIF, DF_MONO, DF_BODY, DF_HEADINGS, DF_GROTESK, DF_ROMAN, DF_TYPEWRITER, DF_OLDSTYLE, DF_GEOMETRIC, DF_BOOK,
       DF_GOTHIC, DF_BASKERVILLE, DF_CODE, DF_MODERN, DF_CONDENSED, DF_POSTER, DF_DECO, DF_HANDWRITING, DF_PIXEL, DF_COUNT };
#define DF_DEFAULT DF_BODY      /* new documents, like Calibri 11 */
extern const OFC_FAMILY OfcFamilies[DF_COUNT];
extern const UCHAR OfcSizes[];
extern const ULONG OfcSizeCount;
PAPXFONT OfcFont(UCHAR Family, UCHAR Points, BOOLEAN Bold, BOOLEAN Italic);
PAPXFONT OfcFontPx(UCHAR Family, LONG Pixels, BOOLEAN Bold, BOOLEAN Italic);
int      OfcFamilyByName(PCSTR Name);                      /* -1 if unknown */
BOOLEAN  OfcFontsInstalled(VOID);
VOID     OfcFontList(PSHWINDOW w, RECT Anchor, int ForId, UCHAR Current);   /* the Font box's list, each in its type */
VOID     OfcSizeList(PSHWINDOW w, RECT Anchor, int ForId, UCHAR Current);

/* a popup menu of text items (ids Base + index) */
VOID OfcMenu(PSHWINDOW w, LONG x, LONG y, PCSTR const *Items, ULONG Count, int Base, int Checked);

/* ------------------------------------------------------------ OFC_TEXT: a multi-line box of one style (ofcedit.c)
 * Paragraphs may start with a mark: OFC_MARK_TODO / OFC_MARK_DONE (a check box) or OFC_MARK_BULLET. */
#define OFC_MARK_TODO   '\x01'
#define OFC_MARK_DONE   '\x02'
#define OFC_MARK_BULLET '\x03'
#define OFC_MARK_STAR   '\x04'     /* an Important tag: a gold star */
typedef struct _OFC_TEXT {
    PCHAR Text;
    ULONG Len, Cap;
    ULONG Caret, Anchor;
    PAPXFONT Font;
    ULONG Color;
    UCHAR Align;                /* 0 left, 1 centre, 2 right */
    BOOLEAN SingleLine, ReadOnly, Password;
    LONG Width;                 /* wrap width (set by Layout) */
    LONG ScrollY;               /* for boxes that scroll (OfcTextPaint keeps the caret in view) */
    struct { ULONG Start, End; LONG Y; } *Lines;
    ULONG LineCount, LineCap;
    LONG LineH;
    LONG PrefX;
    BOOLEAN Dirty;
} OFC_TEXT;
VOID    OfcTextInit(OFC_TEXT *t, PAPXFONT Font);
VOID    OfcTextFree(OFC_TEXT *t);
VOID    OfcTextSet(OFC_TEXT *t, PCSTR Text, ULONG Len);
BOOLEAN OfcTextInsert(OFC_TEXT *t, PCSTR Text, ULONG Len);   /* replaces the selection */
VOID    OfcTextLayout(OFC_TEXT *t, LONG Width);
LONG    OfcTextHeight(OFC_TEXT *t, LONG Width);              /* lays out, then the height of all the lines */
VOID    OfcTextPaint(OFC_TEXT *t, PSURFACE s, RECT r, BOOLEAN Focused, BOOLEAN CaretOn);   /* scrolls if r is short */
VOID    OfcTextClick(OFC_TEXT *t, RECT r, LONG x, LONG y, BOOLEAN Extend, BOOLEAN Dbl);
VOID    OfcTextDrag(OFC_TEXT *t, RECT r, LONG x, LONG y);
BOOLEAN OfcTextKey(OFC_TEXT *t, PKEY_EVENT k);               /* TRUE: it changed or moved */
BOOLEAN OfcTextChanged(OFC_TEXT *t);                         /* since the last call */
VOID    OfcTextSelectAll(OFC_TEXT *t);
VOID    OfcTextCopy(OFC_TEXT *t);
BOOLEAN OfcTextToggleMark(OFC_TEXT *t, CHAR Mark);           /* the caret's paragraph: add / remove a mark */
BOOLEAN OfcTextMarkAt(OFC_TEXT *t, RECT r, LONG x, LONG y);  /* a click on a check box: ticks it */

/* ------------------------------------------------------------ files */
BOOLEAN OfcDocumentsFolder(PWCHAR Out, ULONG Chars);
BOOLEAN OfcDataFolder(PCWSTR Sub, PWCHAR Out, ULONG Chars);   /* Documents\<Sub>, made if missing */
VOID    OfcLeafUtf8(PCWSTR Path, PCHAR Out, ULONG Size);     /* "Letter.rtf" */
BOOLEAN OfcHasExt(PCWSTR Path, PCWSTR Ext);
BOOLEAN OfcMakeFolder(PCWSTR Path);
typedef VOID (*OFC_ASK_CALLBACK)(int Choice);                /* 0 save, 1 don't save, 2 cancel */
VOID    OfcAskSave(PSHWINDOW w, PCSTR App, PCSTR DocName, OFC_ASK_CALLBACK Done);
VOID    OfcMessage(PSHWINDOW w, PCSTR Title, PCSTR Text);
/* every file in a folder (not folders): the callback gets each name */
typedef VOID (*OFC_EACH_FILE)(PVOID Ctx, PCWSTR Name, BOOLEAN Folder, ULONGLONG Size, LONGLONG Written);
NTSTATUS OfcListFolder(PCWSTR Folder, OFC_EACH_FILE Fn, PVOID Ctx);
NTSTATUS OfcCopyFile(PCWSTR From, PCWSTR To);
NTSTATUS OfcDeleteFile(PCWSTR Path);

/* growing byte buffers */
typedef struct { PCHAR Data; ULONG Len, Cap; BOOLEAN Failed; } OFC_BUF;
VOID OfcPut(OFC_BUF *B, PCSTR Text, ULONG Len);
VOID OfcPuts(OFC_BUF *B, PCSTR Text);
VOID OfcPrintf(OFC_BUF *B, PCSTR Format, ...);
VOID OfcBufFree(OFC_BUF *B);
VOID OfcPutEscaped(OFC_BUF *B, PCSTR Text, ULONG Len);      /* \\ \n \t escaped: one line of a text file */
ULONG OfcUnescape(PCHAR Text);                               /* in place; the new length */
PVOID OfcAlloc(ULONG Size);                                  /* zeroed */
PCHAR OfcStrDup(PCSTR s);
PCHAR OfcStrDupN(PCSTR s, ULONG n);

/* reading a text file line by line */
typedef struct { PCHAR Data; ULONG Size, Pos; } OFC_LINES;
BOOLEAN OfcLinesOpen(OFC_LINES *L, PCWSTR Path);
PCHAR   OfcNextLine(OFC_LINES *L);                           /* NULL at the end; the line is in L->Data (changed in place) */
VOID    OfcLinesClose(OFC_LINES *L);
PCHAR   OfcField(PCHAR *Line);                               /* the next tab-separated field, unescaped */

/* UTF-8 */
ULONG OfcNextChar(PCSTR s, ULONG i, ULONG len);                /* the index after the character at i */
ULONG OfcPrevChar(PCSTR s, ULONG i);
ULONG OfcDecode(PCSTR s, ULONG i, ULONG len, PULONG next);     /* the code point at i */
ULONG OfcEncode(ULONG cp, PCHAR out);
VOID  OfcToWide(PWCHAR Out, ULONG Chars, PCSTR Utf8, ULONG Len);    /* UTF-8 to UTF-16 */
static inline int isalpha_(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static inline int isdigit_(int c) { return c >= '0' && c <= '9'; }
static inline int isspace_(int c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
static inline int tolower_(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int toupper_(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static inline BOOLEAN OfcIsWord(CHAR c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (UCHAR)c >= 0x80 || c == '_' || c == '\''; }
int OfcStrICmp(PCSTR a, PCSTR b);
PCSTR OfcStrIStr(PCSTR Hay, PCSTR Needle);

/* dates: days since 1 January 2000 (0 = none) */
LONG  OfcToday(VOID);
VOID  OfcDateText(LONG Day, PCHAR Out, ULONG Size);          /* "11/11/2026" */
VOID  OfcDateLong(LONG Day, PCHAR Out, ULONG Size);          /* "Wednesday, November 11, 2026" */
LONG  OfcParseDate(PCSTR Text);                              /* "11/11/2026", "2026-11-11"; 0 if not a date */
VOID  OfcDateParts(LONG Day, PLONG Y, PLONG M, PLONG D);
LONG  OfcDateMake(LONG Y, LONG M, LONG D);
LONG  OfcWeekday(LONG Day);                                  /* 0 Sunday */
LONG  OfcDaysInMonth(LONG Y, LONG M);
extern const PCSTR OfcMonthNames[12], OfcDayNames[7];
VOID  OfcNowText(PCHAR Out, ULONG Size);                     /* "11/11/2026 10:39 AM" */
LONG  OfcNowMinutes(VOID);                                   /* minutes since midnight */

/* ------------------------------------------------------------ pictures (ofcdoc.c) */
typedef struct _OFC_PICTURE {
    PUCHAR Data;                /* the file, as it came */
    ULONG Len;
    PULONG Pixels;              /* decoded, 0xAARRGGBB */
    LONG W, H;
    PAPXIMAGE Scaled;           /* drawn at its last size */
} OFC_PICTURE;
BOOLEAN OfcPicSet(OFC_PICTURE *p, const VOID *Data, ULONG Len);       /* copies the data, decodes it */
BOOLEAN OfcPicLoadFile(OFC_PICTURE *p, PCWSTR Path);
VOID    OfcPicDraw(OFC_PICTURE *p, PSURFACE s, RECT r);
VOID    OfcPicFree(OFC_PICTURE *p);
VOID    OfcBase64(OFC_BUF *b, const UCHAR *d, ULONG n);
ULONG   OfcUnbase64(PCSTR s, PUCHAR o, ULONG max);

/* ------------------------------------------------------------ a program's document: New, Open, Save, Save As, Recent (ofcdoc.c) */
typedef struct _OFC_DOC {
    PSHWINDOW Win;
    OFC_BAR *Bar;
    PCWSTR Ext;                 /* L".apub" */
    PCSTR Hint;                 /* the file dialog's hint */
    PCSTR Noun;                 /* "Publication": new ones are Publication1, 2... */
    VOID (*New)(LONG Template); /* clear, then a template (0 = blank) */
    BOOLEAN (*Load)(PCWSTR Path);
    BOOLEAN (*Save)(PCWSTR Path);
    BOOLEAN Modified;
    WCHAR Path[260];
    CHAR Name[128];
    CHAR Title[200];
    /* internal */
    int After;
    LONG Template;
    WCHAR AfterFile[260];
    ULONG Number;
} OFC_DOC;
VOID    OfcDocInit(OFC_DOC *D);                                  /* a blank one */
BOOLEAN OfcDocCommand(OFC_DOC *D, OFC_COMMAND *c);               /* Backstage's commands; FALSE: not one of them */
VOID    OfcDocNew(OFC_DOC *D, LONG Template);
VOID    OfcDocOpen(OFC_DOC *D, PCWSTR File);                     /* NULL: ask which */
VOID    OfcDocSave(OFC_DOC *D);
VOID    OfcDocSaveAs(OFC_DOC *D);
BOOLEAN OfcDocQueryClose(OFC_DOC *D);                            /* for QueryClose */
VOID    OfcDocChanged(OFC_DOC *D);                               /* Modified, and the title */
VOID    OfcDocTitle(OFC_DOC *D);
VOID    OfcDocFileError(OFC_DOC *D, PCWSTR File, NTSTATUS St, BOOLEAN Saving);
