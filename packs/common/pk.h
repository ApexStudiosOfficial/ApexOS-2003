/*
 * pk.h - what ApexOS 2003's packs' programs share (Messenger, Multimedia, PowerToys, Pinball Tables and
 * the rest): Windows' look - a menu bar, a status bar, push buttons, edit boxes, dialogs - and
 * settings files, folders and files, a random number source. Each program is still an .EXE of its own,
 * with its own files; this is only code they're each built with.
 */
#pragma once
#include "apexprog.h"

#define PK_FACE     ShY2kFace
#define PK_WHITE    RGB(255, 255, 255)
#define PK_SHADOW   RGB(128, 128, 128)
#define PK_DARK     RGB(64, 64, 64)
#define PK_BLACK    RGB(0, 0, 0)
#define PK_NAVY     RGB(10, 36, 106)
#define PK_MENU_H   20
#define PK_STATUS_H 22
enum { PK_MENU = 2, PK_MENU_MAX = 7 };          /* the menu bar's element ids: PK_MENU + i */

/* the menu bar */
RECT PkMenuRect(RECT c, PCSTR const *Names, int i);
VOID PkPaintMenu(PSHWINDOW w, PSURFACE s, RECT c, PCSTR const *Names, int Count);
int  PkHitMenu(RECT c, PCSTR const *Names, int Count, LONG x, LONG y);
VOID PkOpenMenu(PSHWINDOW w, PCSTR const *Names, int i, const SH_MENU_ITEM *Items, ULONG Count);
/* the status bar: Parts texts, Widths (the last -1: the rest) */
VOID PkPaintStatus(PSURFACE s, RECT c, PCSTR const *Parts, const LONG *Widths, int Count);
RECT PkBody(RECT c, BOOLEAN Menu, BOOLEAN Status);       /* between them */
VOID PkFace(PSURFACE s, RECT r);
VOID PkButton(PSHWINDOW w, PSURFACE s, RECT r, int Id, PCSTR Text, BOOLEAN Default, BOOLEAN Enabled);
VOID PkTool(PSHWINDOW w, PSURFACE s, RECT r, int Id, PCSTR Text, PAPXIMAGE Icon, BOOLEAN Down);   /* a flat toolbar button */
VOID PkLabel(PSURFACE s, LONG x, LONG y, PCSTR Text);    /* y: the top of the line */
LONG PkWrap(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG Width, PCSTR Text, ULONG Color);    /* returns the y below */
VOID PkCentered(PSURFACE s, PAPXFONT f, RECT r, PCSTR Text, ULONG Color);
VOID PkProgress(PSURFACE s, RECT r, ULONG Done, ULONG Total);      /* Windows 2000's blocks */
RECT PkRadio(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN On, BOOLEAN Enabled);   /* s NULL: just where it is */
RECT PkCheck(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN On, BOOLEAN Enabled);
VOID PkList(PSHWINDOW w, PSURFACE s, RECT r, PCSTR const *Items, int Count, int Top, int Sel, PAPXIMAGE Icon);   /* rows of 18 */
int  PkListHit(RECT r, LONG y, int Top, int Count);

/* edit boxes: the window keeps which one has the focus */
typedef struct { SH_EDIT E; RECT R; int Id; } PK_FIELD;
VOID PkField(PSURFACE s, PK_FIELD *f, BOOLEAN Focus);
BOOLEAN PkFieldKey(PK_FIELD *f, PKEY_EVENT k);
VOID PkFieldClick(PK_FIELD *f, LONG x);
BOOLEAN PkCaret(VOID);                                   /* the caret's on (blinking) */

/* message boxes and dialogs */
VOID PkInfo(PSHWINDOW w, PCSTR Title, PCSTR Text);
VOID PkError(PSHWINDOW w, PCSTR Title, PCSTR Text);
VOID PkAsk(PSHWINDOW w, PCSTR Title, PCSTR Text, PCSTR const *Buttons, int Count, SH_MSGBOX_CALLBACK Cb, PVOID Ctx);
VOID PkAbout(PSHWINDOW w, PCSTR Name, PCSTR Version, PCSTR Text);
VOID PkDialog(PSHWINDOW d, PSHWINDOW Owner, PCSTR Title, LONG ClientW, LONG ClientH);    /* centred on its owner, which waits for it */

/* files */
BOOLEAN PkExists(PCWSTR Path);
BOOLEAN PkIsFolder(PCWSTR Path);
VOID    PkMakeFolders(PCWSTR Path);
PCHAR   PkReadText(PCWSTR Path, PULONG Len);             /* ends in a 0; ExFreePool it */
typedef BOOLEAN (*PK_DIR_CB)(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d);   /* FALSE: stop */
VOID    PkListDir(PCWSTR Dir, PK_DIR_CB Cb, PVOID Ctx);
VOID    PkW2A(PCHAR Out, ULONG Size, PCWSTR In);
VOID    PkA2W(PWCHAR Out, ULONG Chars, PCSTR In);
BOOLEAN PkExt(PCWSTR Name, PCWSTR Ext);                  /* L".mp3" */
PAPXIMAGE PkIcon(PAPEX_PROGRAM_ARGS Args, PCWSTR Name);  /* next to the program */

/* settings: Key=Value lines in a file of the program's own, in the user's folder (or Path itself when it's a full path) */
VOID    PkIniPath(PWCHAR Out, ULONG Chars, PCWSTR Name);
BOOLEAN PkIniGet(PCWSTR Path, PCSTR Key, PCHAR Out, ULONG Size);
int     PkIniInt(PCWSTR Path, PCSTR Key, int Default);
VOID    PkIniSet(PCWSTR Path, PCSTR Key, PCSTR Value);  /* Value NULL: the line taken out */
VOID    PkIniSetInt(PCWSTR Path, PCSTR Key, int Value);

/* chance, and the time */
VOID  PkSeed(ULONG Extra);
ULONG PkRand(ULONG n);                                   /* 0 .. n-1 */
VOID  PkNow(TIME_FIELDS *t);
