/*
 * web.h - Apex Thundershock's engine: the document tree (webhtml.c), styles
 * (webcss.c), layout and painting (weblayout.c). browser.c is the window.
 *
 * A document lives in one arena that is freed as a whole. The HTML and CSS
 * are parsed and styled on the page's worker thread; layout, painting and
 * the pictures happen on the desktop thread.
 */
#pragma once
#include "shell.h"
#include "http.h"

/* ASCII character classes (no C library here) */
static inline int isdigit(int c) { return c >= '0' && c <= '9'; }
static inline int isalpha(int c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static inline int isalnum(int c) { return isdigit(c) || isalpha(c); }
static inline int isxdigit(int c) { return isdigit(c) || ((c | 32) >= 'a' && (c | 32) <= 'f'); }
static inline int isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
static inline int tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static inline int toupper(int c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }

/* ------------------------------------------------------------ arena */
typedef struct _WARENA {
    PUCHAR Chunk;
    ULONG Used, Size;
    PVOID *Chunks;              /* all chunks, to free them */
    ULONG ChunkCount, ChunkCap;
} WARENA;
PVOID WebAlloc(WARENA *A, ULONG Size);           /* zeroed */
PCHAR WebStrDup(WARENA *A, PCSTR S, ULONG Len);
VOID  WebArenaFree(WARENA *A);

/* ------------------------------------------------------------ styles */
enum { D_NONE, D_BLOCK, D_INLINE, D_INLINE_BLOCK, D_LIST_ITEM, D_TABLE, D_ROW, D_CELL, D_ROW_GROUP, D_CAPTION };
enum { WS_NORMAL, WS_PRE, WS_NOWRAP, WS_PRE_WRAP };
enum { TA_LEFT, TA_CENTER, TA_RIGHT };
enum { FF_SANS, FF_SERIF, FF_MONO };
enum { LS_NONE, LS_DISC, LS_CIRCLE, LS_SQUARE, LS_DECIMAL, LS_ALPHA, LS_ROMAN };
enum { U_AUTO, U_PX, U_PCT, U_FR, U_MINMAX };     /* U_FR: grid fractions; U_MINMAX: minmax(V px, 1fr) */
enum { IN_FLOW, IN_FLEX, IN_GRID };              /* how a box lays out its children */
enum { POS_STATIC, POS_RELATIVE, POS_ABSOLUTE, POS_FIXED, POS_STICKY };
enum { JC_START, JC_END, JC_CENTER, JC_BETWEEN, JC_AROUND, JC_EVENLY };
enum { AI_STRETCH, AI_START, AI_END, AI_CENTER, AI_BASELINE };
#define WGRID_TRACKS 24
enum { VA_BASELINE, VA_MIDDLE, VA_BOTTOM, VA_TOP };

typedef struct { SHORT V; UCHAR U; SHORT Px; } WLEN;   /* a length: auto, pixels or percent (+ Px: calc(100% - 20px), Milestone 30) */

typedef struct _WVAR { struct _WVAR *Next; PCSTR Name, Value; } WVAR;   /* --custom: properties */

typedef struct _WSTYLE {
    UCHAR Display, WhiteSpace, TextAlign, Family, ListStyle, Transform;
    BOOLEAN Bold, Italic, Underline, Strike, Hidden, Nowrap;
    SHORT FontSize, LineHeight;                  /* px; LineHeight 0 = normal */
    ULONG Color, Background;                     /* 0xAARRGGBB; Background alpha 0 = none */
    ULONG BorderColor;
    WLEN Margin[4], Padding[4];                  /* top, right, bottom, left */
    SHORT Border[4];
    WLEN Width, MaxWidth, MinWidth, Height;
    UCHAR Float;                                 /* 0 none, 1 left, 2 right */
    UCHAR VAlign;                                /* VA_* */
    UCHAR Clear;                                 /* 1 left, 2 right, 3 both */
    BOOLEAN Overflow;
    BOOLEAN Collapse;                            /* border-collapse: collapse */                            /* not visible: a new block formatting context */
    WVAR *Vars;
    /* flex and grid containers (Inner), and their items */
    UCHAR Inner;                                 /* IN_* */
    UCHAR FlexDir;                               /* 0 row, 1 row-reverse, 2 column, 3 column-reverse */
    BOOLEAN FlexWrap;
    UCHAR Justify, AlignItems, AlignSelf;        /* JC_*, AI_*; AlignSelf 0 = auto, else AI_* + 1 */
    SHORT Grow, Shrink;                          /* x100 */
    WLEN Basis;
    SHORT Order;
    SHORT RowGap, ColGap;
    UCHAR TrackCount;                            /* grid-template-columns */
    BOOLEAN AutoFill;                            /* repeat(auto-fill/auto-fit, the one track) */
    WLEN Track[WGRID_TRACKS];
    SHORT ColStart, ColEnd, ColSpan;             /* grid-column: 1-based lines (negative from the end), 0 = auto */
    /* positioning */
    UCHAR Position;                              /* POS_* */
    WLEN Inset[4];                               /* top, right, bottom, left */
    WLEN MaxHeight, MinHeight;
    BOOLEAN BorderBox;                           /* box-sizing: border-box */
    UCHAR Radius;                                /* border-radius, px */
    /* Milestone 30: linear-gradient() backgrounds and box-shadow */
    GDI_GRADIENT *Grad;                          /* Milestone 31: a gradient background (NULL = plain) */
    ULONG Shadow;                                /* box-shadow's colour (alpha 0 = none) */
    CHAR ShadowX, ShadowY;
    UCHAR ShadowBlur;
    SHORT TransX, TransY;                        /* transform: translate() */
    BOOLEAN TransXPct, TransYPct;                /* ...in percent of the box */
} WSTYLE;

/* ------------------------------------------------------------ the document tree */
enum { N_ELEMENT, N_TEXT };

typedef struct _WATTR { PCSTR Name, Value; } WATTR;
typedef struct _WIMG WIMG;

typedef struct _WNODE {
    UCHAR Type;
    USHORT Tag;                                  /* TAG_* */
    PCSTR Name;                                  /* lower case */
    WATTR *Attrs;
    USHORT AttrCount;
    PCSTR Text;                                  /* text nodes (UTF-8) */
    ULONG TextLen;
    struct _WNODE *Parent, *First, *Last, *Next, *Prev;
    WSTYLE *Style;
    PCSTR Id, Class;                             /* cached attributes */
    /* forms */
    PCHAR Value;
    ULONG ValueLen, ValueCap;
    BOOLEAN Checked;
    /* pictures */
    WIMG *Img;
    ULONG Order;
    LONG Y;                                      /* layout: where it starts on the page (+1; 0 = not placed) */
} WNODE;

enum {
    TAG_UNKNOWN, TAG_HTML, TAG_HEAD, TAG_BODY, TAG_TITLE, TAG_META, TAG_LINK, TAG_STYLE, TAG_SCRIPT, TAG_NOSCRIPT,
    TAG_BASE, TAG_A, TAG_IMG, TAG_BR, TAG_HR, TAG_P, TAG_DIV, TAG_SPAN, TAG_H1, TAG_H2, TAG_H3, TAG_H4, TAG_H5,
    TAG_H6, TAG_UL, TAG_OL, TAG_LI, TAG_DL, TAG_DT, TAG_DD, TAG_TABLE, TAG_TR, TAG_TD, TAG_TH, TAG_THEAD,
    TAG_TBODY, TAG_TFOOT, TAG_CAPTION, TAG_FORM, TAG_INPUT, TAG_BUTTON, TAG_SELECT, TAG_OPTION, TAG_TEXTAREA,
    TAG_LABEL, TAG_PRE, TAG_CODE, TAG_B, TAG_STRONG, TAG_I, TAG_EM, TAG_U, TAG_FONT, TAG_CENTER, TAG_BLOCKQUOTE,
    TAG_SVG, TAG_IFRAME, TAG_TEMPLATE, TAG_SMALL, TAG_SUP, TAG_SUB, TAG_COL, TAG_COLGROUP, TAG_WBR, TAG_AREA,
    TAG_EMBED, TAG_PARAM, TAG_SOURCE, TAG_TRACK, TAG_PICTURE, TAG_VIDEO, TAG_AUDIO, TAG_CANVAS, TAG_OBJECT,
    TAG_MAP, TAG_FIELDSET, TAG_LEGEND, TAG_NAV, TAG_HEADER, TAG_FOOTER, TAG_SECTION, TAG_ARTICLE, TAG_ASIDE,
    TAG_MAIN, TAG_FIGURE, TAG_FIGCAPTION, TAG_ADDRESS, TAG_DETAILS, TAG_SUMMARY, TAG_MENU, TAG_TT, TAG_KBD,
    TAG_SAMP, TAG_S, TAG_STRIKE, TAG_DEL, TAG_INS, TAG_BIG, TAG_MARK, TAG_ABBR, TAG_CITE, TAG_Q, TAG_VAR,
    TAG_COUNT
};

/* ------------------------------------------------------------ pictures */
enum { IMG_WAITING, IMG_LOADING, IMG_READY, IMG_FAILED };
struct _WIMG {
    struct _WIMG *Next;
    CHAR Url[HTTP_URL_MAX];
    volatile LONG State;
    PUCHAR Data;                                 /* the downloaded file (worker -> desktop) */
    ULONG DataLen;
    PULONG Pixels;                               /* decoded: straight-alpha ARGB, first frame */
    LONG Width, Height;
    PAPXIMAGE Scaled;                            /* desktop thread: the last size it was drawn at */
};

/* ------------------------------------------------------------ CSS */
typedef struct _WSHEET WSHEET;

/* ------------------------------------------------------------ the document */
#define WEB_MAX_HOVER 96
typedef struct _WDOC {
    WARENA Arena;
    WNODE *Root, *Head, *Body;
    CHAR Url[HTTP_URL_MAX];                      /* the document's address (base for links) */
    CHAR Refresh[HTTP_URL_MAX];                  /* <meta http-equiv=refresh> target */
    LONG RefreshDelay;                           /* seconds; -1 = none */
    CHAR Title[160];
    ULONG Status;
    WSHEET *Sheet;                               /* every rule of the page, the browser's first */
    WIMG *Images;
    ULONG ImageCount;
    ULONG NodeCount;
    LONG ViewportWidth;                          /* for @media queries */
    LONG ViewportHeight;                         /* for fixed boxes (the window's page area) */
    ULONG BodyBackground;
    BOOLEAN Quirks;                              /* no <!DOCTYPE html>: old-page rules */
    BOOLEAN Styled;                              /* the sheets are in: restyling only runs the cascade */
    struct _WEBJS *Js;                           /* the page's scripts (js/webjs.c), or NULL */
    /* Milestone 31: :hover and :focus */
    WNODE *Hover;                                /* the innermost element under the mouse */
    WNODE *Focus;                                /* the focused form control */
    PVOID HoverParts[WEB_MAX_HOVER];             /* the selector parts that use :hover */
    ULONG HoverCount;
    BOOLEAN UsesFocus;
    /* Milestone 38: Thundershock Options */
    UCHAR Options;                               /* WOPT_* */
} WDOC;
#define WOPT_NO_CSS     0x01                     /* the page's own style sheets and style="" are ignored */
#define WOPT_NO_MODERN  0x02                     /* flex, grid, sticky and fixed boxes lay out as plain blocks */

/* js/webjs.c: the page's scripts */
VOID    WebJsRunScripts(WDOC *D, PCHAR (*Fetch)(PVOID Ctx, PCSTR Url, PULONG Len), PVOID FetchCtx);  /* Fetch: ExFreePool-able? no: ApexJsFree */
BOOLEAN WebJsEvent(WDOC *D, WNODE *Target, PCSTR Type);   /* FALSE: the page cancelled it */
BOOLEAN WebJsTick(WDOC *D);
BOOLEAN WebJsTakeDirty(WDOC *D);
BOOLEAN WebJsTakeNavigation(WDOC *D, PCHAR Url, ULONG Size);
BOOLEAN WebJsTakePopup(WDOC *D, PCHAR Url, ULONG Size);     /* ApexOS 2003: the pop-up blocker */
BOOLEAN WebJsTakeAlert(WDOC *D, PCHAR Text, ULONG Size);
VOID    WebJsFree(WDOC *D);
void   *ApexJsMalloc(size_t n);

/* webhtml.c */
WDOC   *WebParseHtml(PCSTR Url, PCSTR ContentType, PUCHAR Html, ULONG Length);
VOID    WebFreeDocument(WDOC *D);
PCSTR   WebAttr(WNODE *N, PCSTR Name);
WNODE  *WebNewElement(WDOC *D, PCSTR Name);
VOID    WebAppend(WNODE *Parent, WNODE *Child);
USHORT  WebTagId(PCSTR Name, ULONG Len);
VOID    WebCollectImages(WDOC *D);

/* webcss.c */
VOID    WebSheetAdd(WDOC *D, PCSTR Css, ULONG Length, PCSTR BaseUrl);
VOID    WebComputeStyles(WDOC *D);
ULONG   WebParseColor(PCSTR S, ULONG Len, BOOLEAN *Ok);
BOOLEAN WebHoverMatters(WDOC *D, WNODE *Old, WNODE *New);
/* <link rel=stylesheet> nodes, so the worker can fetch them into Node->Value before WebComputeStyles */
ULONG   WebStyleLinks(WDOC *D, WNODE **Out, ULONG Max);

/* weblayout.c */
enum { DI_RECT, DI_TEXT, DI_IMAGE, DI_LINE, DI_INPUT, DI_BUTTON, DI_CHECK, DI_BULLET, DI_CLIP, DI_UNCLIP };   /* DI_CLIP..DI_UNCLIP: overflow: hidden */
typedef struct _DITEM {
    UCHAR Kind, Underline, Strike, Style;
    LONG X, Y, W, H;                             /* document coordinates; text: Y is the baseline */
    ULONG Color, Back;
    PAPXFONT Font;
    PCSTR Text;
    ULONG Len;
    WNODE *Link;                                 /* the <a> (or NULL) */
    WNODE *Node;                                 /* pictures and form controls */
    WNODE *Elem;                                 /* the element it belongs to */
    /* DI_RECT (Milestone 30): a gradient and a shadow */
    GDI_GRADIENT *Grad;
    ULONG Shadow;
    UCHAR ShadowBlur;
    /* Milestone 31: form controls the page styled itself (Styled), with their corners and edge */
    BOOLEAN Styled;
    UCHAR Radius, EdgeW;
    ULONG Edge;
    CHAR ShadowX, ShadowY;
} DITEM;

/* Milestone 31: runs of items that stay put while the page scrolls (fixed) or until their box ends (sticky) */
enum { PIN_STICKY = 1, PIN_FIXED = 2 };
typedef struct _WPIN {
    ULONG From, To;                              /* items */
    UCHAR Kind;                                  /* PIN_* */
    BOOLEAN HaveCb;
    LONG Top;                                    /* sticky: top: */
    LONG Y0d, H;                                 /* the box's top (from Items[From].Y) and height */
    LONG CbD;                                    /* the bottom of the box it sticks within (from Items[From].Y) */
    WNODE *Parent;
} WPIN;
#define WEB_MAX_PINS 48

typedef struct _WLAYOUT {
    DITEM *Items;
    ULONG Count, Cap;
    LONG Width, Height;
    ULONG Background;
    WPIN Pins[WEB_MAX_PINS];
    ULONG PinCount;
    LONG PaintScroll;                            /* the scroll position last painted, for hit tests */
} WLAYOUT;

VOID     WebLayout(WDOC *D, WLAYOUT *L, LONG Width);
VOID     WebFreeLayout(WLAYOUT *L);
VOID     WebPaint(WLAYOUT *L, PSURFACE S, RECT View, LONG ScrollY, WNODE *Focus, BOOLEAN CaretOn, WNODE *Hot);
DITEM   *WebHitTest(WLAYOUT *L, LONG X, LONG Y);   /* document coordinates */
WNODE   *WebHitElement(WLAYOUT *L, LONG X, LONG Y); /* the innermost element there (Milestone 31) */
LONG     WebItemShift(WLAYOUT *L, ULONG Item, LONG ScrollY);
PAPXFONT WebFont(UCHAR Family, BOOLEAN Bold, BOOLEAN Italic, LONG Size);
