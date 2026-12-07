/*
 * startmenu.c - the Start menu, laid out like Windows 7's: the programs you
 * use most on the left with All Programs and a search box under them, and
 * your picture, your folders and the system places on the right, with Shut
 * down (and a little arrow for the other choices) at the bottom.
 *
 * shell.c owns opening and closing it and passes in where it is on screen;
 * everything inside the menu happens here.
 */
#include "shell.h"
#include "smint.h"

#define MENU_W      452
#define LEFT_W      262
#define ROW_RECENT  40
#define ROW_TREE    26
#define ROW_FOUND   34
#define HEAD_H      22
#define LINK_H      28
#define LINK_SEP    9
#define BOTTOM_H    48
#define PIC         56
#define MAX_RECENT  8
#define MAX_ROWS    24

enum { ROW_PROGRAM, ROW_FOLDER, ROW_HEADER, ROW_EMPTY, ROW_PINNED, ROW_SEP };   /* (PINNED, SEP: XP's Internet and E-mail at the top) */
typedef struct { UCHAR Kind; UCHAR Indent; SHORT Index; RECT Rect; } SM_ROW;

/* ApexOS 2003: XP's right column */
typedef enum { LK_USER, LK_DOCS, LK_PICS, LK_MUSIC, LK_SEP1, LK_COMPUTER, LK_NETWORK, LK_SEP2, LK_CPANEL, LK_PRINTERS, LK_SEP3, LK_HELP, LK_SEARCHLK, LK_RUN, LK_COUNT } LINK;

ULONG ShUserPictureIndex = 1;

static SH_EDIT Search;
static BOOLEAN AllPrograms;
static BOOLEAN Expanded[16];             /* the built-in folders by category; installed ones at 8 + folder */
static int Sel = -1;                    /* keyboard selection in the left list */
static SM_ROW Rows[MAX_ROWS];
static int RowCount;
static int Top, Total, Cap;             /* All Programs scrolls: the first row shown, how many there are, how many fit */
static LONG ThumbGrab;
static PAPXIMAGE Pictures[SH_USER_PICTURES + 1];

/* ------------------------------------------------------------ pictures */
PAPXIMAGE ShUserPicture(ULONG Index)
{
    if (ShIcons.Users) return ShIcons.Users;          /* Apex99: no account pictures, as in Windows 2000; the Users icon */
    if (Index < 1 || Index > SH_USER_PICTURES) Index = 1;
    if (!Pictures[Index]) {
        WCHAR path[64];
        _snwprintf(path, ARRAYSIZE(path), L"\\SystemRoot\\SYSTEM32\\ICONS\\USER%u.AIM", Index);
        PVOID data;
        ULONG size;
        if (NT_SUCCESS(IoReadWholeFile(path, &data, &size))) {
            Pictures[Index] = ImgFromBuffer(data, size);
            if (!Pictures[Index]) ExFreePool(data);
        }
        if (!Pictures[Index]) Pictures[Index] = Apxw.Orb;
    }
    return Pictures[Index];
}

/* ------------------------------------------------------------ settings ([StartMenu]) */
BOOLEAN ShStartMenuSetting(PCSTR Key, PCSTR Value)
{
    ULONG v = 0;
    for (PCSTR q = Value; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
    if (!_stricmp(Key, "Picture")) { if (v >= 1 && v <= SH_USER_PICTURES && ShCurrentAccount < 0) ShUserPictureIndex = v; return TRUE; }
    if ((Key[0] == 'U' || Key[0] == 'u') && strlen(Key) > 5 && !memcmp(Key + 1, "sed.", 4)) {
        for (ULONG i = 0; i < ShProgramCount; i++)
            if (!_stricmp(Key + 5, ShPrograms[i].Exe)) ShProgramUses[i] = MIN(v, 1000000u);
        return TRUE;
    }
    return SmWin8Setting(Key, Value);
}

ULONG ShStartMenuWriteSettings(PCHAR Out, ULONG Size)
{
    int n = _snprintf(Out, Size, "[StartMenu]\r\n");
    for (ULONG i = 0; i < ShProgramCount && n > 0 && (ULONG)n < Size; i++)
        if (ShProgramUses[i]) n += _snprintf(Out + n, Size - n, "Used.%s=%u\r\n", ShPrograms[i].Exe, ShProgramUses[i]);
    if (n > 0 && (ULONG)n < Size) n += (int)SmWin8WriteSettings(Out + n, Size - n);
    return n > 0 ? (ULONG)n : 0;
}

/* ------------------------------------------------------------ what's in the left list */
BOOLEAN SmMatch(PCSTR Hay, PCSTR Needle)
{
    SIZE_T nl = strlen(Needle);
    if (!nl) return TRUE;
    for (; *Hay; Hay++) {
        SIZE_T i = 0;
        while (i < nl && Hay[i]) {
            CHAR a = Hay[i], b = Needle[i];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            i++;
        }
        if (i == nl) return TRUE;
    }
    return FALSE;
}

/* the programs used most, topped up with the usual ones (like a fresh Windows 7) */
int SmRecent(SHORT *Out, int Max)
{
    static const PCSTR usual[] = { "setup.exe", "explorer.exe", "notepad.exe", "cmd.exe", "winmine.exe", "taskmgr.exe",
                                   "control.exe", "msinfo32.exe" };
    LONG score[64];
    int n = 0;
    for (ULONG i = 0; i < ShProgramCount && i < 64; i++) {
        const SH_PROGRAM *p = &ShPrograms[i];
        score[i] = 0;
        if (!ShProgramAvailable(p)) continue;
        score[i] = (LONG)MIN(ShProgramUses[i], 100000u) * 16;
        for (ULONG u = 0; u < ARRAYSIZE(usual); u++) if (!_stricmp(p->Exe, usual[u])) score[i] += (LONG)(ARRAYSIZE(usual) - u);
        if (p->DiscOnly) score[i] += 1000000;            /* Install ApexOS stays on top when running from the disc */
    }
    while (n < Max) {
        int best = -1;
        for (ULONG i = 0; i < ShProgramCount && i < 64; i++) if (score[i] > 0 && (best < 0 || score[i] > score[best])) best = (int)i;
        if (best < 0) break;
        Out[n++] = (SHORT)best;
        score[best] = 0;
    }
    return n;
}

static RECT LeftPane(RECT m)
{
    LONG top = m.top + 8 + (ShStyle == STYLE_LUNA ? 56 : 0);
    LONG left = m.left + (ShStyle == STYLE_CLASSIC ? 28 : 8);
    return (RECT){ left, top, m.left + 8 + LEFT_W, m.bottom - BOTTOM_H };
}

static RECT AllProgramsRect(RECT m)
{
    RECT l = LeftPane(m);
    return MakeRect(l.left + 4, l.bottom - 34, l.right - l.left - 8, 30);
}

static int Virtual;                      /* rows offered so far by BuildRows (All Programs counts the hidden ones) */
static LONG RowRight;                    /* where rows end: less when there's a scroll bar */
static VOID AddRow(UCHAR Kind, UCHAR Indent, SHORT Index, LONG *Y, LONG Height, RECT l)
{
    int v = Virtual++;
    if (AllPrograms && !Search.Len && v < Top) return;               /* scrolled off the top */
    if (RowCount >= MAX_ROWS || *Y + Height > l.bottom - 40) return;
    Rows[RowCount++] = (SM_ROW){ Kind, Indent, Index, MakeRect(l.left + 4, *Y, RowRight - l.left - 4, Height) };
    *Y += Height;
}

/* All Programs' scroll bar, beside the rows */
static RECT ScrollRect(RECT m)
{
    RECT l = LeftPane(m);
    return MakeRect(l.right - 16, l.top + 6, 12, Cap * ROW_TREE);
}
static BOOLEAN Scrolls(VOID) { return AllPrograms && !Search.Len && Total > Cap; }
static RECT ThumbRect(RECT m)
{
    RECT sb = ScrollRect(m);
    LONG track = sb.bottom - sb.top - 24, th = MAX(20, track * Cap / MAX(Total, 1));
    LONG range = MAX(Total - Cap, 1), y = sb.top + 12 + (track - th) * Top / range;
    return MakeRect(sb.left, y, sb.right - sb.left, th);
}

static VOID BuildRows(RECT m)
{
    RECT l = LeftPane(m);
    Cap = (l.bottom - 40 - (l.top + 6)) / ROW_TREE;
    for (int pass = 0; pass < 2; pass++) {
    LONG y = l.top + 6;
    RowCount = 0;
    Virtual = 0;
    RowRight = l.right - (pass ? 18 : 4);
    if (Search.Len) {
        static const struct { PCSTR Title; BOOLEAN Control; } groups[] = { { "Programs", FALSE }, { "Control Panel", TRUE } };
        BOOLEAN any = FALSE;
        for (ULONG g = 0; g < 2; g++) {
            int start = RowCount;
            for (ULONG i = 0; i < ShProgramCount; i++) {
                const SH_PROGRAM *p = &ShPrograms[i];
                if (!ShProgramAvailable(p) || (p->Category == PC_CONTROL) != groups[g].Control) continue;
                if (!SmMatch(p->Name, Search.Text) && !SmMatch(p->Exe, Search.Text) && !SmMatch(p->Description, Search.Text)) continue;
                if (RowCount == start) AddRow(ROW_HEADER, 0, (SHORT)g, &y, HEAD_H, l);
                AddRow(ROW_PROGRAM, 0, (SHORT)i, &y, ROW_FOUND, l);
                any = TRUE;
            }
        }
        if (!any) AddRow(ROW_EMPTY, 0, 0, &y, 40, l);
    } else if (AllPrograms) {
        for (ULONG i = 0; i < ShProgramCount; i++)
            if (ShPrograms[i].Category == PC_MAIN && ShProgramAvailable(&ShPrograms[i])) AddRow(ROW_PROGRAM, 0, (SHORT)i, &y, ROW_TREE, l);
        for (UCHAR c = PC_ACCESSORIES; c <= PC_SYSTEM; c++) {
            AddRow(ROW_FOLDER, 0, c, &y, ROW_TREE, l);
            if (!Expanded[c]) continue;
            for (ULONG i = 0; i < ShProgramCount; i++)
                if (ShPrograms[i].Category == c && ShProgramAvailable(&ShPrograms[i])) AddRow(ROW_PROGRAM, 1, (SHORT)i, &y, ROW_TREE, l);
        }
        /* installed programs, in their own folders ("Apex Office") */
        for (UCHAR f = 0; f < ShProgramFolderCount; f++) {
            AddRow(ROW_FOLDER, 0, 8 + f, &y, ROW_TREE, l);
            if (!Expanded[8 + f]) continue;
            for (ULONG i = 0; i < ShProgramCount; i++)
                if (ShPrograms[i].Category == PC_INSTALLED && ShPrograms[i].Folder == f) AddRow(ROW_PROGRAM, 1, (SHORT)i, &y, ROW_TREE, l);
        }
    } else {
        SHORT recent[MAX_RECENT];
        int max = MAX_RECENT;
        if (ShStyle == STYLE_LUNA) {                 /* XP: Internet and E-mail pinned at the top */
            static const PCSTR pins[2] = { "iexplore.exe", "apexmail.exe" };
            int added = 0;
            for (int k = 0; k < 2; k++) {
                const SH_PROGRAM *pp = ShFindProgram(pins[k]);
                if (pp && ShProgramAvailable(pp)) { AddRow(ROW_PINNED, 0, (SHORT)(pp - ShPrograms), &y, ROW_RECENT + 4, l); added++; }
            }
            if (added) AddRow(ROW_SEP, 0, 0, &y, 9, l);
            max = MAX_RECENT - 2;
        }
        int n = SmRecent(recent, max);
        for (int i = 0; i < n; i++) {
            if (ShStyle == STYLE_LUNA && (!_stricmp(ShPrograms[recent[i]].Exe, "iexplore.exe") || !_stricmp(ShPrograms[recent[i]].Exe, "apexmail.exe"))) continue;
            AddRow(ROW_PROGRAM, 0, recent[i], &y, ROW_RECENT, l);
        }
    }
    Total = Virtual;
    if (!AllPrograms || Search.Len) { Top = 0; break; }
    if (Top > MAX(Total - Cap, 0)) { Top = MAX(Total - Cap, 0); pass = -1; continue; }    /* a folder closed: scroll back */
    if (pass == 0 && Total <= Cap) break;                                               /* everything fits: no scroll bar */
    }
    if (Sel >= RowCount) Sel = RowCount - 1;
}

static BOOLEAN Selectable(int i) { return i >= 0 && i < RowCount && (Rows[i].Kind == ROW_PROGRAM || Rows[i].Kind == ROW_FOLDER || Rows[i].Kind == ROW_PINNED); }

/* ------------------------------------------------------------ the right column */
static const struct { PCSTR Text; PAPXIMAGE *Icon; } Links[LK_COUNT] = {
    { NULL, NULL }, { "My Documents", &ShIcons.FDocuments }, { "My Pictures", &ShIcons.FPictures }, { "My Music", &ShIcons.FMusic }, { NULL, NULL },
    { "My Computer", &ShIcons.Pc }, { "My Network Places", &ShIcons.Network }, { NULL, NULL },
    { "Control Panel", &ShIcons.CPanel }, { "Printers and Faxes", &ShIcons.Printer }, { NULL, NULL },
    { "Help and Support", &ShIcons.MbQuestion }, { "Search", &ShIcons.Folder }, { "Run...", &ShIcons.Cmd },
};
static BOOLEAN IsSep(int i) { return i == LK_SEP1 || i == LK_SEP2 || i == LK_SEP3; }

static RECT RightCol(RECT m)
{
    RECT l = LeftPane(m);
    return (RECT){ m.left + 8 + LEFT_W + 8, l.top, m.right - 8, l.bottom };
}

static RECT PictureRect(RECT m)
{
    if (ShStyle == STYLE_LUNA) return MakeRect(m.left + 10, m.top + 6, 44, 44);
    RECT r = RightCol(m);
    return MakeRect((r.left + r.right) / 2 - PIC / 2, r.top + 4, PIC, PIC);
}

static RECT LinkRect(RECT m, int i)
{
    RECT r = RightCol(m);
    LONG y = r.top + (ShStyle == STYLE_LUNA ? 6 : PIC + 14);
    for (int k = 0; k < i; k++) {
        if (k == LK_USER && ShStyle == STYLE_LUNA) continue;     /* XP shows the name in the blue header instead */
        y += IsSep(k) ? LINK_SEP : LINK_H;
    }
    if (i == LK_USER && ShStyle == STYLE_LUNA) return MakeRect(0, 0, 0, 0);
    return MakeRect(r.left, y, r.right - r.left, IsSep(i) ? LINK_SEP : LINK_H - 2);
}

static RECT SearchRect(RECT m) { if (ShStyle == STYLE_LUNA) return MakeRect(0, 0, 0, 0); RECT l = LeftPane(m); return MakeRect(l.left + 6, m.bottom - BOTTOM_H + 10, l.right - l.left - 12, 28); }
/* XP's footer: Log Off and Turn Off Computer, at the right; others: Shut down and its arrow */
static RECT ShutRect(RECT m)
{
    if (ShStyle == STYLE_LUNA) return MakeRect(m.right - 8 - FontMeasure(Apxw.FontUi, "Turn Off Computer") - 36, m.bottom - BOTTOM_H + 8, FontMeasure(Apxw.FontUi, "Turn Off Computer") + 34, 32);
    RECT r = RightCol(m); return MakeRect(r.left + 8, m.bottom - BOTTOM_H + 10, 96, 28);
}
static RECT ArrowRect(RECT m)
{
    RECT s = ShutRect(m);
    if (ShStyle == STYLE_LUNA) return MakeRect(s.left - 12 - FontMeasure(Apxw.FontUi, "Log Off") - 34, s.top, FontMeasure(Apxw.FontUi, "Log Off") + 34, 32);
    return MakeRect(s.right, s.top, 24, 28);
}

/* ------------------------------------------------------------ geometry for shell.c */
static LONG StdWidth(VOID) { return MENU_W; }
static LONG StdHeight(VOID) { return 8 + 6 + MAX_RECENT * ROW_RECENT + 44 + BOTTOM_H + (ShStyle == STYLE_LUNA ? 56 + 16 : 0); }

static int StdHitTest(RECT m, LONG x, LONG y)
{
    BuildRows(m);
    for (int i = 0; i < RowCount; i++) if (Selectable(i) && PtInRect(&Rows[i].Rect, x, y)) return SM_LIST + i;
    RECT r;
    if (Scrolls()) {
        RECT sb = ScrollRect(m), th = ThumbRect(m);
        sb.left -= 2; sb.right += 2;
        if (PtInRect(&sb, x, y)) {
            if (y < sb.top + 12) return SM_SCROLLUP;
            if (y >= sb.bottom - 12) return SM_SCROLLDOWN;
            if (y < th.top) return SM_PAGEUP;
            if (y >= th.bottom) return SM_PAGEDOWN;
            return SM_THUMB;
        }
    }
    r = AllProgramsRect(m);
    if (!Search.Len && PtInRect(&r, x, y)) return SM_ALLPROGS;
    r = SearchRect(m); if (PtInRect(&r, x, y)) return SM_SEARCH;
    r = ShutRect(m); if (PtInRect(&r, x, y)) return SM_SHUTDOWN;
    r = ArrowRect(m); if (PtInRect(&r, x, y)) return SM_ARROW;
    r = PictureRect(m); if (PtInRect(&r, x, y)) return SM_PICTURE;
    for (int i = 0; i < LK_COUNT; i++) {
        if (IsSep(i)) continue;
        r = LinkRect(m, i);
        if (PtInRect(&r, x, y)) return SM_LINK + i;
    }
    return 0;
}

static RECT ElementRect(RECT m, int Id)
{
    if (Id >= SM_LINK) return LinkRect(m, Id - SM_LINK);
    if (Id >= SM_LIST) { BuildRows(m); return Id - SM_LIST < RowCount ? Rows[Id - SM_LIST].Rect : MakeRect(0, 0, 0, 0); }
    switch (Id) {
    case SM_ALLPROGS: return AllProgramsRect(m);
    case SM_SEARCH: return SearchRect(m);
    case SM_SHUTDOWN: return ShutRect(m);
    case SM_ARROW: return ArrowRect(m);
    case SM_PICTURE: return PictureRect(m);
    case SM_SCROLLUP: case SM_SCROLLDOWN: case SM_PAGEUP: case SM_PAGEDOWN: case SM_THUMB: return InflateRectR(ScrollRect(m), 2);
    }
    return MakeRect(0, 0, 0, 0);
}

static VOID StdInvalidateElement(RECT m, int Id)
{
    ShInvalidate(ElementRect(m, Id));
    RECT p = PictureRect(m);            /* the picture shows what the mouse is over */
    ShInvalidate(InflateRectR(p, 6));
}

/* ------------------------------------------------------------ colours for each family */
static ULONG RightText(BOOLEAN Hot)
{
    switch (ShStyle) {
    case STYLE_FLUENT: return ShDark ? RGB(240, 240, 240) : RGB(20, 20, 20);
    case STYLE_LUNA: return Hot ? RGB(255, 255, 255) : RGB(0, 22, 90);
    case STYLE_CLASSIC: return Hot ? RGB(255, 255, 255) : RGB(0, 0, 0);
    default: return RGB(255, 255, 255);
    }
}

static VOID RightHot(PSURFACE s, RECT r)
{
    switch (ShStyle) {
    case STYLE_AERO:
        GdiRoundRect(s, r, 3, ARGB(90, 255, 255, 255), ARGB(30, 255, 255, 255));
        GdiRoundFrame(s, r, 3, ARGB(150, 255, 255, 255));
        break;
    case STYLE_METRO: GdiFillRect(s, r, ARGB(50, 255, 255, 255)); break;
    default: StyDrawMenuHot(s, r); break;
    }
}

static VOID DrawArrowRight(PSURFACE s, LONG x, LONG y, ULONG c)
{
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + i, y + i, 1, 7 - 2 * i), c);
}
static VOID DrawArrowLeft(PSURFACE s, LONG x, LONG y, ULONG c)
{
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + 3 - i, y + i, 1, 7 - 2 * i), c);
}

PCSTR SmUserName(VOID) { return ShUserName[0] ? ShUserName : "ApexOS 2003"; }
#define UserName SmUserName

/* ------------------------------------------------------------ painting */
static VOID PaintRow(PSURFACE s, int i, BOOLEAN Hot)
{
    SM_ROW *r = &Rows[i];
    RECT rc = r->Rect;
    BOOLEAN hl = Hot || Sel == i;
    if (r->Kind == ROW_HEADER) {
        FontDraw(s, Apxw.FontUiBold, rc.left + 6, rc.top + 16, r->Index ? "Control Panel" : "Programs", ShStyle == STYLE_LUNA ? ShColors.Heading : StyMenuHeading());
        GdiFillRect(s, MakeRect(rc.left + 8 + FontMeasure(Apxw.FontUiBold, r->Index ? "Control Panel" : "Programs") + 6, rc.top + 12,
                                rc.right - rc.left - 120, 1), ARGB(60, 128, 128, 128));
        return;
    }
    if (r->Kind == ROW_SEP) { GdiFillRect(s, MakeRect(rc.left + 6, rc.top + 4, rc.right - rc.left - 12, 1), RGB(214, 220, 232)); return; }
    if (r->Kind == ROW_PINNED) {                          /* XP: the program's bold name over what it is */
        if (hl) StyDrawMenuHot(s, rc);
        const SH_PROGRAM *pp = &ShPrograms[r->Index];
        GdiDrawImageScaled(s, *pp->Icon, MakeRect(rc.left + 8, rc.top + 6, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUiBold, rc.left + 50, rc.top + 19, !_stricmp(pp->Exe, "iexplore.exe") ? "Internet" : "E-mail", StyMenuText(hl, FALSE), rc.right - rc.left - 56);
        FontDrawFit(s, Apxw.FontSmall, rc.left + 50, rc.top + 35, pp->Name, StyMenuText(hl, TRUE), rc.right - rc.left - 56);
        return;
    }
    if (r->Kind == ROW_EMPTY) {
        FontDraw(s, Apxw.FontUi, rc.left + 10, rc.top + 22, "No items match your search.", StyMenuText(FALSE, TRUE));
        return;
    }
    if (hl) StyDrawMenuHot(s, rc);
    LONG x = rc.left + 6 + r->Indent * 18;
    if (r->Kind == ROW_FOLDER) {
        static const PCSTR names[] = { NULL, "Accessories", "Games", "System Tools" };
        GdiDrawImageScaled(s, ShIcons.Folder, MakeRect(x, rc.top + 3, 20, 20), 255);
        PCSTR fn = r->Index >= 8 ? ShProgramFolders[r->Index - 8] : names[r->Index];
        FontDraw(s, Apxw.FontUi, x + 28, rc.top + 18, fn, StyMenuText(hl, FALSE));
        return;
    }
    const SH_PROGRAM *p = &ShPrograms[r->Index];
    if (rc.bottom - rc.top == ROW_RECENT) {
        GdiDrawImageScaled(s, *p->Icon, MakeRect(x + 2, rc.top + 4, 32, 32), 255);
        FontDrawFit(s, Apxw.FontUi, x + 44, rc.top + 25, p->Name, StyMenuText(hl, FALSE), rc.right - x - 50);
    } else if (rc.bottom - rc.top == ROW_FOUND) {
        GdiDrawImageScaled(s, *p->Icon, MakeRect(x + 2, rc.top + 5, 24, 24), 255);
        FontDrawFit(s, Apxw.FontUi, x + 34, rc.top + 15, p->Name, StyMenuText(hl, FALSE), rc.right - x - 40);
        FontDrawFit(s, Apxw.FontSmall, x + 34, rc.top + 29, p->Description, StyMenuText(hl, TRUE), rc.right - x - 40);
    } else {
        GdiDrawImageScaled(s, *p->Icon, MakeRect(x, rc.top + 3, 20, 20), 255);
        FontDrawFit(s, Apxw.FontUi, x + 28, rc.top + 18, p->Name, StyMenuText(hl, FALSE), rc.right - x - 34);
    }
}

static PAPXIMAGE HotPicture(int Hot)
{
    if (Hot >= SM_LINK && Hot - SM_LINK != LK_USER && Links[Hot - SM_LINK].Icon) return *Links[Hot - SM_LINK].Icon;
    if (Hot >= SM_LIST && Hot < SM_LINK && Hot - SM_LIST < RowCount) {
        SM_ROW *r = &Rows[Hot - SM_LIST];
        if (r->Kind == ROW_PROGRAM) return *ShPrograms[r->Index].Icon;
        if (r->Kind == ROW_FOLDER) return ShIcons.Folder;
    }
    return ShUserPicture(ShUserPictureIndex);
}

static VOID PaintPicture(PSURFACE s, RECT m, int Hot)
{
    RECT p = PictureRect(m);
    RECT f = InflateRectR(p, 4);
    if (ShStyle == STYLE_LUNA) GdiRoundRect(s, f, 3, RGB(255, 255, 255), RGB(220, 230, 250));
    else if (ShStyle == STYLE_CLASSIC) { GdiFillRect(s, f, StyClassicFace()); StyBevel(s, f, FALSE); }
    else {
        GdiRoundRect(s, f, 5, ARGB(140, 255, 255, 255), ARGB(70, 255, 255, 255));
        GdiRoundFrame(s, f, 5, ARGB(160, 40, 50, 60));
    }
    PAPXIMAGE img = HotPicture(Hot);
    if (img == ShUserPicture(ShUserPictureIndex)) GdiDrawImageScaled(s, img, p, 255);
    else {
        GdiFillRect(s, p, ARGB(255, 245, 248, 252));
        GdiDrawImageScaled(s, img, MakeRect(p.left + (p.right - p.left - 40) / 2, p.top + (p.bottom - p.top - 40) / 2, 40, 40), 255);
    }
}

static VOID StdPaint(PSURFACE s, RECT m, int Hot, int Pressed)
{
    BuildRows(m);
    RECT l = LeftPane(m);
    StyDrawStartMenu(s, m, l);

    /* XP's blue header: picture and name */
    if (ShStyle == STYLE_LUNA) {
        PaintPicture(s, m, 0);
        ULONG ink = StyMenuHeading();
        if (ink == RGB(255, 255, 255)) FontDraw(s, Apxw.FontUiBold, m.left + 67, m.top + 35, UserName(), ARGB(130, 0, 0, 30));   /* XP's shadow */
        FontDraw(s, Apxw.FontUiBold, m.left + 66, m.top + 34, UserName(), ink);
    }

    for (int i = 0; i < RowCount; i++) PaintRow(s, i, Hot == SM_LIST + i);
    if (Scrolls()) {                                       /* a slim scroll bar, like Windows 7's All Programs */
        RECT sb = ScrollRect(m), th = ThumbRect(m);
        BOOLEAN dark = ShStyle == STYLE_LUNA ? FALSE : ShDark;
        ULONG track = dark ? ARGB(50, 255, 255, 255) : ARGB(28, 0, 0, 0);
        ULONG arrow = dark ? RGB(220, 225, 232) : RGB(70, 78, 90);
        GdiRoundRect(s, sb, 5, track, track);
        BOOLEAN hotThumb = Hot == SM_THUMB || Pressed == SM_THUMB;
        ULONG tc = hotThumb ? (dark ? ARGB(220, 235, 240, 248) : ARGB(220, 60, 110, 180)) : (dark ? ARGB(150, 210, 215, 225) : ARGB(140, 80, 88, 100));
        GdiRoundRect(s, MakeRect(th.left + 2, th.top, th.right - th.left - 4, th.bottom - th.top), 3, tc, tc);
        LONG cx = (sb.left + sb.right) / 2;
        for (LONG k = 0; k < 4; k++) {                     /* little up and down arrows */
            ULONG cu = Hot == SM_SCROLLUP ? ShColors.SelBorder : arrow, cd = Hot == SM_SCROLLDOWN ? ShColors.SelBorder : arrow;
            GdiFillRect(s, MakeRect(cx - k, sb.top + 3 + k, 2 * k + 1, 1), cu);
            GdiFillRect(s, MakeRect(cx - k, sb.bottom - 4 - k, 2 * k + 1, 1), cd);
        }
    }

    if (!Search.Len) {
        RECT a = AllProgramsRect(m);
        GdiFillRect(s, MakeRect(a.left + 6, a.top - 4, a.right - a.left - 12, 1), ARGB(50, 128, 128, 128));
        BOOLEAN hot = Hot == SM_ALLPROGS;
        if (hot) StyDrawMenuHot(s, a);
        ULONG c = StyMenuText(hot, FALSE);
        if (AllPrograms) {
            DrawArrowLeft(s, a.left + 12, a.top + 11, c);
            FontDraw(s, Apxw.FontUiBold, a.left + 28, a.top + 20, "Back", c);
        } else if (ShStyle == STYLE_LUNA) {             /* XP: "All Programs" in the middle, a green arrow after it */
            LONG tw = FontMeasure(Apxw.FontUiBold, "All Programs"), x = (a.left + a.right) / 2 - (tw + 26) / 2;
            FontDraw(s, Apxw.FontUiBold, x, a.top + 20, "All Programs", c);
            RECT g = MakeRect(x + tw + 8, a.top + 7, 16, 16);
            GdiRoundRect(s, g, 3, RGB(90, 186, 70), RGB(36, 132, 28));
            DrawArrowRight(s, g.left + 6, g.top + 4, RGB(255, 255, 255));
        } else {
            DrawArrowRight(s, a.left + 12, a.top + 11, c);
            FontDraw(s, Apxw.FontUiBold, a.left + 28, a.top + 20, "All Programs", c);
        }
    }

    /* the search box (not XP's) */
    RECT sr = SearchRect(m);
    if (sr.right > sr.left) {
    ShEditPaint(s, sr, &Search, TRUE, TRUE);
    if (!Search.Len) FontDraw(s, Apxw.FontUi, sr.left + 8, sr.top + 19, "Search programs and settings", RGB(128, 132, 140));
    /* a little magnifier */
    LONG gx = sr.right - 20, gy = sr.top + 8;
    GdiRoundFrame(s, MakeRect(gx, gy, 9, 9), 4, RGB(90, 100, 115));
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(gx + 8 + i, gy + 8 + i, 2, 2), RGB(90, 100, 115));
    }

    /* the right column */
    if (ShStyle != STYLE_LUNA) PaintPicture(s, m, Hot);
    for (int i = 0; i < LK_COUNT; i++) {
        RECT r = LinkRect(m, i);
        if (r.right <= r.left) continue;
        if (IsSep(i)) {
            ULONG sc = ShStyle == STYLE_LUNA ? RGB(170, 200, 240) : ShStyle == STYLE_CLASSIC ? RGB(128, 128, 128) : ARGB(70, 255, 255, 255);
            if (ShStyle == STYLE_FLUENT && !ShDark) sc = ARGB(40, 0, 0, 0);
            GdiFillRect(s, MakeRect(r.left + 8, r.top + 4, r.right - r.left - 16, 1), sc);
            continue;
        }
        BOOLEAN hot = Hot == SM_LINK + i;
        if (hot) RightHot(s, r);
        PCSTR text = i == LK_USER ? UserName() : Links[i].Text;
        PAPXFONT f = i == LK_USER ? Apxw.FontUiBold : Apxw.FontUi;
        if (ShStyle == STYLE_LUNA && Links[i].Icon) {
            GdiDrawImageScaled(s, *Links[i].Icon, MakeRect(r.left + 6, r.top + 3, 20, 20), 255);
            FontDrawFit(s, f, r.left + 32, r.top + 18, text, RightText(hot), r.right - r.left - 36);
        } else FontDrawFit(s, f, r.left + 12, r.top + 18, text, RightText(hot), r.right - r.left - 16);
    }

    /* XP: Log Off (an orange key) and Turn Off Computer (a red power button) */
    if (ShStyle == STYLE_LUNA) {
        RECT sd = ShutRect(m), lo = ArrowRect(m);
        for (int b = 0; b < 2; b++) {
            RECT r = b ? sd : lo;
            BOOLEAN hot = Hot == (b ? SM_SHUTDOWN : SM_ARROW);
            if (hot) GdiRoundRect(s, r, 3, ARGB(70, 255, 255, 255), ARGB(40, 255, 255, 255));
            RECT ic = MakeRect(r.left + 4, r.top + 5, 22, 22);
            GdiRoundRect(s, ic, 4, b ? RGB(236, 96, 56) : RGB(250, 184, 64), b ? RGB(196, 48, 20) : RGB(216, 132, 20));
            GdiRoundFrame(s, ic, 4, RGB(255, 255, 255));
            LONG cx = ic.left + 11, cy = ic.top + 11;
            if (b) {                                        /* the power symbol */
                GdiRoundFrame(s, MakeRect(cx - 6, cy - 5, 12, 12), 6, RGB(255, 255, 255));
                GdiFillRect(s, MakeRect(cx - 2, cy - 8, 4, 4), b ? RGB(226, 80, 40) : 0);
                GdiFillRect(s, MakeRect(cx - 1, cy - 8, 2, 8), RGB(255, 255, 255));
            } else {                                        /* a key */
                GdiRoundFrame(s, MakeRect(cx - 7, cy - 5, 8, 8), 4, RGB(255, 255, 255));
                GdiFillRect(s, MakeRect(cx, cy - 1, 7, 2), RGB(255, 255, 255));
                GdiFillRect(s, MakeRect(cx + 4, cy + 1, 2, 3), RGB(255, 255, 255));
            }
            FontDraw(s, Apxw.FontUi, r.left + 32, r.top + 21, b ? "Turn Off Computer" : "Log Off", RGB(255, 255, 255));
        }
        return;
    }
    /* Shut down, and the arrow for the other choices */
    RECT sd = ShutRect(m), ar = ArrowRect(m);
    ShDrawButton(s, sd, "Shut down", Hot == SM_SHUTDOWN, Pressed == SM_SHUTDOWN);
    ShDrawButton(s, ar, "", Hot == SM_ARROW, Pressed == SM_ARROW);
    DrawArrowRight(s, ar.left + 10, ar.top + 10, RGB(30, 30, 30));
}

/* ------------------------------------------------------------ actions */
VOID SmOpenUserFolder(PCWSTR Sub)
{
    WCHAR path[260];
    if (!ShGetUserFolder(Sub, path, ARRAYSIZE(path), TRUE)) {
        ShErrorBox(NULL, "ApexOS 2003", "Your folders are on drive C:, and there isn't one yet.\n\nInstall ApexOS 2003, or set up drive C: in Computer.");
        return;
    }
    ExplorerOpenFolder(path);
}

static VOID RunAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    if (!ShLaunch(Text)) {
        CHAR m[300];
        _snprintf(m, sizeof(m), "ApexOS 2003 cannot find '%s'. Make sure you typed the name correctly, and then try again.", Text);
        ShErrorBox(NULL, "Run", m);
    }
}

VOID ShShowRunDialog(VOID)
{
    if (ShPolicyBlocksRun()) return;                /* Policy Editor (ApexOS Enterprise, Milestone 38) */
    ShInputBox(NULL, "Run", "Type the name of a program, folder or document, and ApexOS 2003 will open it for you.", "", "OK",
               NULL, FALSE, RunAnswer, NULL);
}

static VOID ActivateRow(int i, BOOLEAN Elevated)
{
    if (!Selectable(i)) return;
    if (Rows[i].Kind == ROW_FOLDER) {
        Expanded[Rows[i].Index] = !Expanded[Rows[i].Index];
        ShInvalidateStartMenu();
        return;
    }
    const SH_PROGRAM *p = &ShPrograms[Rows[i].Index];
    ShCloseStartMenu();
    if (Elevated) ShLaunchProgramElevated(p);
    else ShLaunchProgram(p);
}

/* right-click a program: Open / Run as administrator */
static int MenuRow = -1;
VOID SmProgramMenu(int Program, LONG x, LONG y)
{
    if (Program < 0 || (ULONG)Program >= ShProgramCount) return;
    MenuRow = Program;
    static SH_MENU_ITEM items[5];
    items[0] = (SH_MENU_ITEM){ "Open", SM_CMD_OPEN, .Bold = TRUE };
    items[1] = (SH_MENU_ITEM){ "Run as administrator", SM_CMD_RUNAS, !ShPrograms[MenuRow].Window || ShCurrentAccount < 0 };
    items[2] = ShIsPinnedToTaskbar(ShPrograms[MenuRow].Exe) ? (SH_MENU_ITEM){ "Unpin from taskbar", SM_CMD_UNPIN }
                                                           : (SH_MENU_ITEM){ "Pin to taskbar", SM_CMD_PIN };
    items[3] = (SH_MENU_ITEM){ NULL, 0 };
    items[4] = (SH_MENU_ITEM){ "Create shortcut on desktop", SM_CMD_SHORTCUT };
    ShShowPopupMenu(NULL, items, 5, x, y);
}

static VOID StdContextMenu(RECT m, int Id, LONG x, LONG y)
{
    BuildRows(m);
    int i = Id - SM_LIST;
    if (Id < SM_LIST || Id >= SM_LINK || !Selectable(i) || Rows[i].Kind != ROW_PROGRAM) return;
    SmProgramMenu(Rows[i].Index, x, y);
}

VOID SmCommand(int Cmd)
{
    if (Cmd == SM_CMD_ACCOUNT) { ShCloseStartMenu(); ShLaunchProgram(ShFindProgram("nusrmgr.cpl")); return; }
    if (MenuRow < 0 || (ULONG)MenuRow >= ShProgramCount) return;
    const SH_PROGRAM *p = &ShPrograms[MenuRow];
    MenuRow = -1;
    ShCloseStartMenu();
    if (Cmd == SM_CMD_SHORTCUT) {
        NTSTATUS st = ShCreateDesktopShortcut(p->Name, p->Exe);
        if (!NT_SUCCESS(st)) ShErrorBox(NULL, "Create Shortcut", "The shortcut couldn't be made: the desktop folder isn't available.");
        return;
    }
    if (Cmd == SM_CMD_PIN || Cmd == SM_CMD_UNPIN) { ShPinToTaskbar(p->Exe, Cmd == SM_CMD_PIN); return; }
    if (Cmd == SM_CMD_RUNAS) ShLaunchProgramElevated(p);
    else ShLaunchProgram(p);
}

VOID SmPowerMenu(LONG x, LONG y)
{
    static SH_MENU_ITEM items[6];
    BOOLEAN accounts = ShAccountsAvailable();
    items[0] = (SH_MENU_ITEM){ "Switch user", SM_CMD_SWITCH, !accounts };
    items[1] = (SH_MENU_ITEM){ "Log off", SM_CMD_LOGOFF, !accounts };
    items[2] = (SH_MENU_ITEM){ "Lock", SM_CMD_LOCK, !accounts };
    items[3] = (SH_MENU_ITEM){ NULL };
    items[4] = (SH_MENU_ITEM){ "Restart", SM_CMD_RESTART };
    items[5] = (SH_MENU_ITEM){ "Shut down", SM_CMD_SHUTDOWN, .Bold = TRUE };
    ShShowPopupMenu(NULL, items, ARRAYSIZE(items), x, y);
}
static VOID ShowPowerMenu(RECT m) { RECT a = ArrowRect(m); SmPowerMenu(a.right + 2, a.top); }

/* TRUE when the click was used */
static BOOLEAN StdClick(RECT m, int Id)
{
    BuildRows(m);
    if (Id >= SM_LINK) {
        int k = Id - SM_LINK;
        if (k != LK_RUN) ShCloseStartMenu();
        switch (k) {
        case LK_USER: SmOpenUserFolder(NULL); break;
        case LK_DOCS: SmOpenUserFolder(L"Documents"); break;
        case LK_PICS: SmOpenUserFolder(L"Pictures"); break;
        case LK_MUSIC: SmOpenUserFolder(L"Music"); break;
        case LK_COMPUTER: ShLaunchProgram(ShFindProgram("explorer.exe")); break;
        case LK_NETWORK: ShLaunch("ncpa.cpl"); break;
        case LK_CPANEL: ShLaunchProgram(ShFindProgram("control.exe")); break;
        case LK_PRINTERS: ShLaunch("control printers"); break;
        case LK_HELP: ShLaunch("helpctr.exe"); break;
        case LK_SEARCHLK: ShLaunchProgram(ShFindProgram("explorer.exe")); break;
        case LK_RUN: ShCloseStartMenu(); ShShowRunDialog(); break;
        }
        return TRUE;
    }
    if (Id >= SM_LIST) { ActivateRow(Id - SM_LIST, FALSE); return TRUE; }
    switch (Id) {
    case SM_SCROLLUP: case SM_SCROLLDOWN: case SM_PAGEUP: case SM_PAGEDOWN: {
        int step = Id == SM_SCROLLUP ? -1 : Id == SM_SCROLLDOWN ? 1 : Id == SM_PAGEUP ? -(Cap - 1) : Cap - 1;
        Top = CLAMP(Top + step, 0, MAX(Total - Cap, 0));
        Sel = -1;
        ShInvalidateStartMenu();
        return TRUE;
    }
    case SM_THUMB: return TRUE;
    case SM_ALLPROGS:
        AllPrograms = !AllPrograms;
        Top = 0;
        Sel = -1;
        ShInvalidateStartMenu();
        return TRUE;
    case SM_SEARCH: ShEditClick(&Search, SearchRect(m), ShMouseX); ShInvalidate(SearchRect(m)); return TRUE;
    case SM_SHUTDOWN: ShCloseStartMenu(); if (ShStyle == STYLE_LUNA) ShShutDownDialog(); else ShPowerCommand(SM_CMD_SHUTDOWN); return TRUE;
    case SM_ARROW: if (ShStyle == STYLE_LUNA) { ShCloseStartMenu(); ShLogOffDialog(); } else ShowPowerMenu(m); return TRUE;
    case SM_PICTURE: ShCloseStartMenu(); ShPictureClicked(); return TRUE;
    }
    return FALSE;
}

static VOID StdOpened(VOID)
{
    ShEditSet(&Search, "", FALSE);
    AllPrograms = FALSE;
    Top = 0;
    Sel = -1;
}

static VOID StdWheel(RECT m, LONG Delta)
{
    BuildRows(m);
    if (!Scrolls()) return;
    int old = Top;
    Top = CLAMP(Top - (int)(Delta / 120) * 3, 0, MAX(Total - Cap, 0));
    if (Top != old) { Sel = -1; ShInvalidateStartMenu(); }
}

static VOID StdThumbDown(RECT m, LONG y)
{
    BuildRows(m);
    ThumbGrab = y - ThumbRect(m).top;
}

static VOID StdThumbDrag(RECT m, LONG y)
{
    BuildRows(m);
    if (!Scrolls()) return;
    RECT sb = ScrollRect(m), th = ThumbRect(m);
    LONG track = sb.bottom - sb.top - 24 - (th.bottom - th.top);
    int range = Total - Cap;
    int t = track > 0 ? (int)(((y - ThumbGrab - (sb.top + 12)) * range + track / 2) / track) : 0;
    t = CLAMP(t, 0, range);
    if (t != Top) { Top = t; ShInvalidateStartMenu(); }
}

/* typing goes to the search box; arrows move through the list; Enter opens */
static BOOLEAN StdKey(RECT m, PKEY_EVENT k)
{
    BuildRows(m);
    if (k->Code == 0x01 && !k->E0) {                       /* Esc: clear the search, leave All Programs, then close */
        if (Search.Len) { ShEditSet(&Search, "", FALSE); Sel = -1; }
        else if (AllPrograms) { AllPrograms = FALSE; Top = 0; Sel = -1; }
        else return FALSE;
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {   /* Up / Down */
        int dir = k->Code == 0x48 ? -1 : 1, i = Sel;
        if (Scrolls() && ((dir > 0 && Sel == RowCount - 1 && Top + Cap < Total) || (dir < 0 && Sel == 0 && Top > 0))) {
            Top += dir;                                    /* the selection stays put and the list moves under it */
            BuildRows(m);
            ShInvalidateStartMenu();
            return TRUE;
        }
        for (int n = 0; n < RowCount; n++) {
            i = i < 0 ? (dir > 0 ? 0 : RowCount - 1) : (i + dir + RowCount) % RowCount;
            if (Selectable(i)) break;
        }
        if (Selectable(i)) Sel = i;
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->E0 && (k->Code == 0x4D || k->Code == 0x4B) && !Search.Len && Selectable(Sel) && Rows[Sel].Kind == ROW_FOLDER) {
        Expanded[Rows[Sel].Index] = k->Code == 0x4D;
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->Code == 0x1C) {                                  /* Enter */
        if (!Selectable(Sel) && Search.Len) for (int i = 0; i < RowCount; i++) if (Selectable(i)) { Sel = i; break; }
        if (Selectable(Sel)) { ActivateRow(Sel, k->Ctrl && k->Shift); return TRUE; }      /* Ctrl+Shift+Enter: as administrator */
        if (Search.Len) {
            CHAR cmd[260];
            strcpy(cmd, Search.Text);
            ShCloseStartMenu();
            if (!ShLaunch(cmd)) RunAnswer(NULL, cmd, FALSE);
        }
        return TRUE;
    }
    if (ShStyle == STYLE_LUNA) return FALSE;              /* XP's menu has no search box */
    ULONG before = Search.Len;
    CHAR old[260];
    strcpy(old, Search.Text);
    if (ShEditKey(&Search, k)) {
        if (Search.Len != before || strcmp(old, Search.Text)) Sel = Search.Len ? 0 : -1;
        if (Search.Len && !Selectable(Sel)) { BuildRows(m); Sel = -1; for (int i = 0; i < RowCount; i++) if (Selectable(i)) { Sel = i; break; } }
        ShInvalidateStartMenu();
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------ which menu: the theme's, or Classic */
static const SM_LAYOUT StdLayout = { StdWidth, StdHeight, StdOpened, StdPaint, StdHitTest, StdInvalidateElement, StdClick, StdKey,
                                     StdContextMenu, StdWheel, StdThumbDown, StdThumbDrag };

/* Taskbar Properties' "Start menu" choice: the theme's own (Classic's is the Windows 95 one), or Classic
   whatever the theme. Aero and Kid's Toy have Windows 7's and XP's, Metro Light and Dark Windows 8's Start screen,
   Metro 2015 Windows 10's menu, Fluent 11's. */
int SmLayoutKind(VOID)
{
    if (ShTaskbar.MenuStyle == SMS_CLASSIC || (ShTaskbar.MenuStyle == SMS_DEFAULT && ShStyle == STYLE_CLASSIC)) return SML_CLASSIC;
    if (ShStyle == STYLE_FLUENT) return SML_WIN11;
    if (ShStyle == STYLE_METRO) return ShLook == LOOK_METRO10 ? SML_WIN10 : SML_WIN8;   /* Metro 2015: Windows 10's */
    return SML_STD;
}

static const SM_LAYOUT *L(VOID)
{
    switch (SmLayoutKind()) {
    case SML_CLASSIC: return &SmClassicLayout;
    case SML_WIN10: return &SmWin10Layout;
    case SML_WIN11: return &SmWin11Layout;
    case SML_WIN8: return &SmWin8Layout;
    default: return &StdLayout;
    }
}

LONG SmWidth(VOID) { return L()->Width(); }
LONG SmHeight(VOID) { return L()->Height(); }
VOID SmOpened(VOID) { L()->Opened(); }
VOID SmPaint(PSURFACE s, RECT m, int Hot, int Pressed) { L()->Paint(s, m, Hot, Pressed); }
int SmHitTest(RECT m, LONG x, LONG y) { return L()->HitTest(m, x, y); }
VOID SmInvalidateElement(RECT m, int Id) { L()->Invalidate(m, Id); }
BOOLEAN SmClick(RECT m, int Id) { return L()->Click(m, Id); }
BOOLEAN SmKey(RECT m, PKEY_EVENT k) { return L()->Key(m, k); }
VOID SmContextMenu(RECT m, int Id, LONG x, LONG y) { L()->Context(m, Id, x, y); }
VOID SmWheel(RECT m, LONG Delta) { L()->Wheel(m, Delta); }
VOID SmThumbDown(RECT m, LONG y) { L()->ThumbDown(m, y); }
VOID SmThumbDrag(RECT m, LONG y) { L()->ThumbDrag(m, y); }
int SmScreen(VOID) { return L()->Screen ? L()->Screen() : SMSCREEN_NONE; }
BOOLEAN SmDragBegin(RECT m, int Id, LONG x, LONG y) { return L()->DragBegin && L()->DragBegin(m, Id, x, y); }
VOID SmDragMove(RECT m, LONG x, LONG y) { if (L()->DragMove) L()->DragMove(m, x, y); }
BOOLEAN SmDragEnd(RECT m, LONG x, LONG y) { return L()->DragEnd && L()->DragEnd(m, x, y); }
BOOLEAN SmTick(RECT m) { return L()->Tick && L()->Tick(m); }
