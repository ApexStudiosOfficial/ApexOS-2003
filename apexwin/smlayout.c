/*
 * smlayout.c - three more Start menus (startmenu.c has Windows 7's and XP's):
 *
 *   Classic   Windows 95's: grey, a banner up the left side with the logo and "ApexOS <edition>"
 *             in white, and menus that cascade out to the side (Programs > Accessories > ...)
 *   Windows 10 (Metro): a narrow rail of buttons on the left, the list of every app from A to Z,
 *             and tiles in the accent colour, in groups
 *   Windows 11 (Fluent): centred and rounded; a search box, a grid of pinned apps, Recommended,
 *             and your name and the power button along the bottom; "All apps" swaps in the list
 *
 * Typing searches in every one of them. Ids are private to each layout, except SM_THUMB (the scroll
 * box shell.c lets you drag) and the page up and down ids of the scroll bar.
 */
#include "shell.h"
#include "smint.h"

/* ================================================================ shared */
static ULONG A(ULONG c, ULONG Alpha) { return (c & 0xFFFFFF) | (Alpha << 24); }
#ifndef ABS
#define ABS(x) ((x) < 0 ? -(x) : (x))
#endif

static PCSTR FolderName(int f)
{
    static const PCSTR n[] = { NULL, "Accessories", "Games", "System Tools" };
    return f >= 8 ? ShProgramFolders[f - 8] : n[f];
}

static BOOLEAN FolderHasPrograms(int f)
{
    for (ULONG i = 0; i < ShProgramCount; i++) {
        const SH_PROGRAM *p = &ShPrograms[i];
        if (!ShProgramAvailable(p)) continue;
        if (f >= 8 ? (p->Category == PC_INSTALLED && p->Folder == f - 8) : p->Category == (ULONG)f) return TRUE;
    }
    return FALSE;
}

static BOOLEAN InFolder(const SH_PROGRAM *p, int f)
{
    return f >= 8 ? (p->Category == PC_INSTALLED && p->Folder == f - 8) : p->Category == (ULONG)f;
}

static CHAR Upper(CHAR c) { return c >= 'a' && c <= 'z' ? (CHAR)(c - 32) : c; }
static CHAR LetterOf(PCSTR s)
{
    CHAR c = Upper(s[0]);
    return c >= 'A' && c <= 'Z' ? c : '#';
}

static int CompareNames(PCSTR a, PCSTR b)
{
    for (;; a++, b++) {
        CHAR x = Upper(*a), y = Upper(*b);
        if (x != y || !x) return x - y;
    }
}

/* ---------------------------------------------------------------- the A-to-Z list of apps */
enum { AL_HEADER, AL_PROGRAM, AL_FOLDER, AL_SECTION, AL_EMPTY };
typedef struct { UCHAR Kind, Indent; SHORT Index; CHAR Letter; } AL_ENTRY;
#define AL_MAX 200
static AL_ENTRY Al[AL_MAX];
static int AlCount;
static BOOLEAN AlOpen[8 + SH_MAX_FOLDERS];

static VOID AlAdd(UCHAR Kind, UCHAR Indent, SHORT Index, CHAR Letter)
{
    if (AlCount < AL_MAX) Al[AlCount++] = (AL_ENTRY){ Kind, Indent, Index, Letter };
}

static PCSTR SectionName(int i)
{
    static const PCSTR n[] = { "Most used", "Best match", "Apps", "Settings" };
    return n[i];
}

/* Recent: Windows 10's "Most used" first. Search: the matches instead, best one on top. */
static VOID BuildAppList(PCSTR Search, int Recent)
{
    AlCount = 0;
    if (Search && Search[0]) {
        int best = -1;
        for (ULONG i = 0; i < ShProgramCount && best < 0; i++)            /* a name that starts with it */
            if (ShProgramAvailable(&ShPrograms[i]) && SmMatch(ShPrograms[i].Name, Search) &&
                Upper(ShPrograms[i].Name[0]) == Upper(Search[0])) best = (int)i;
        for (ULONG i = 0; i < ShProgramCount && best < 0; i++)
            if (ShProgramAvailable(&ShPrograms[i]) && (SmMatch(ShPrograms[i].Name, Search) || SmMatch(ShPrograms[i].Exe, Search))) best = (int)i;
        if (best < 0) { AlAdd(AL_EMPTY, 0, 0, 0); return; }
        AlAdd(AL_SECTION, 0, 1, 0);
        AlAdd(AL_PROGRAM, 0, (SHORT)best, 0);
        for (int g = 0; g < 2; g++) {
            BOOLEAN head = FALSE;
            for (ULONG i = 0; i < ShProgramCount; i++) {
                const SH_PROGRAM *p = &ShPrograms[i];
                if ((int)i == best || !ShProgramAvailable(p) || (p->Category == PC_CONTROL) != (g == 1)) continue;
                if (!SmMatch(p->Name, Search) && !SmMatch(p->Exe, Search) && !SmMatch(p->Description, Search)) continue;
                if (!head) { AlAdd(AL_SECTION, 0, (SHORT)(2 + g), 0); head = TRUE; }
                AlAdd(AL_PROGRAM, 0, (SHORT)i, 0);
            }
        }
        return;
    }
    if (Recent) {
        SHORT r[8];
        int n = SmRecent(r, Recent);
        AlAdd(AL_SECTION, 0, 0, 0);
        for (int i = 0; i < n; i++) AlAdd(AL_PROGRAM, 0, r[i], 0);
    }
    /* the top level: the main programs and the folders, by name */
    struct { PCSTR Name; SHORT Index; UCHAR Kind; } top[96];
    int n = 0;
    for (ULONG i = 0; i < ShProgramCount && n < 96; i++)
        if (ShPrograms[i].Category == PC_MAIN && ShProgramAvailable(&ShPrograms[i])) { top[n].Name = ShPrograms[i].Name; top[n].Index = (SHORT)i; top[n++].Kind = AL_PROGRAM; }
    for (int f = 1; f < 8 + (int)ShProgramFolderCount && n < 96; f++) {
        if (f > 3 && f < 8) continue;
        if (!FolderHasPrograms(f)) continue;
        top[n].Name = FolderName(f); top[n].Index = (SHORT)f; top[n++].Kind = AL_FOLDER;
    }
    for (int i = 1; i < n; i++)                                       /* insertion sort, by name */
        for (int j = i; j > 0 && CompareNames(top[j - 1].Name, top[j].Name) > 0; j--) {
            __typeof__(top[0]) t = top[j]; top[j] = top[j - 1]; top[j - 1] = t;
        }
    CHAR last = 0;
    for (int i = 0; i < n; i++) {
        CHAR L = LetterOf(top[i].Name);
        if (L != last) { AlAdd(AL_HEADER, 0, 0, L); last = L; }
        AlAdd(top[i].Kind, 0, top[i].Index, 0);
        if (top[i].Kind == AL_FOLDER && AlOpen[top[i].Index]) {
            SHORT kids[48];
            int k = 0;
            for (ULONG j = 0; j < ShProgramCount && k < 48; j++)
                if (ShProgramAvailable(&ShPrograms[j]) && InFolder(&ShPrograms[j], top[i].Index)) kids[k++] = (SHORT)j;
            for (int a = 1; a < k; a++)
                for (int b = a; b > 0 && CompareNames(ShPrograms[kids[b - 1]].Name, ShPrograms[kids[b]].Name) > 0; b--) {
                    SHORT t = kids[b]; kids[b] = kids[b - 1]; kids[b - 1] = t;
                }
            for (int a = 0; a < k; a++) AlAdd(AL_PROGRAM, 1, kids[a], 0);
        }
    }
}

/* ---------------------------------------------------------------- a scrolled list */
typedef struct {
    LONG Top;                   /* pixels scrolled */
    LONG Total, View;           /* content and window heights */
    LONG Grab;
} SCROLLER;

static VOID ScrollClamp(SCROLLER *S) { S->Top = CLAMP(S->Top, 0, MAX(S->Total - S->View, 0)); }
static BOOLEAN ScrollNeeded(const SCROLLER *S) { return S->Total > S->View; }
static RECT ScrollThumb(const SCROLLER *S, RECT Track)
{
    LONG len = Track.bottom - Track.top, th = MAX(28, len * S->View / MAX(S->Total, 1));
    LONG range = MAX(S->Total - S->View, 1), y = Track.top + (len - th) * S->Top / range;
    return MakeRect(Track.left, y, Track.right - Track.left, th);
}
static VOID ScrollDrag(SCROLLER *S, RECT Track, LONG y)
{
    RECT th = ScrollThumb(S, Track);
    LONG len = Track.bottom - Track.top - (th.bottom - th.top);
    if (len > 0) S->Top = (y - S->Grab - Track.top) * MAX(S->Total - S->View, 0) / len;
    ScrollClamp(S);
}

/* ---------------------------------------------------------------- little glyphs */
static VOID Ring(PSURFACE s, LONG cx, LONG cy, LONG r, ULONG c, BOOLEAN GapTop)
{
    LONG r2o = (2 * r + 1) * (2 * r + 1), r2i = (2 * r - 3) * (2 * r - 3);
    for (LONG dy = -r; dy <= r; dy++)
        for (LONG dx = -r; dx <= r; dx++) {
            LONG d = (2 * dx) * (2 * dx) + (2 * dy) * (2 * dy);
            if (d > r2o || d < r2i) continue;
            if (GapTop && dy < -r / 3 && dx >= -r / 2 && dx <= r / 2) continue;
            GdiFillRect(s, MakeRect(cx + dx, cy + dy, 1, 1), c);
        }
}

static VOID GlyphPower(PSURFACE s, LONG cx, LONG cy, ULONG c)
{
    Ring(s, cx, cy, 7, c, TRUE);
    GdiFillRect(s, MakeRect(cx, cy - 8, 1, 8), c);
}

static VOID GlyphGear(PSURFACE s, LONG cx, LONG cy, ULONG c)
{
    Ring(s, cx, cy, 5, c, FALSE);
    Ring(s, cx, cy, 2, c, FALSE);
    static const signed char t[8][2] = { { 0, -7 }, { 0, 7 }, { -7, 0 }, { 7, 0 }, { -5, -5 }, { 5, 5 }, { -5, 5 }, { 5, -5 } };
    for (int i = 0; i < 8; i++) GdiFillRect(s, MakeRect(cx + t[i][0] - 1, cy + t[i][1] - 1, 3, 3), c);
}

static VOID GlyphDoc(PSURFACE s, LONG cx, LONG cy, ULONG c)
{
    LONG x = cx - 5, y = cy - 7;
    GdiFillRect(s, MakeRect(x, y, 7, 1), c);
    GdiFillRect(s, MakeRect(x, y, 1, 15), c);
    GdiFillRect(s, MakeRect(x, y + 14, 11, 1), c);
    GdiFillRect(s, MakeRect(x + 10, y + 4, 1, 11), c);
    GdiLine(s, x + 6, y, x + 10, y + 4, c);
}

static VOID GlyphPicture(PSURFACE s, LONG cx, LONG cy, ULONG c)
{
    LONG x = cx - 8, y = cy - 6;
    GdiRoundFrame(s, MakeRect(x, y, 16, 12), 0, c);
    GdiLine(s, x + 2, y + 9, x + 6, y + 5, c);
    GdiLine(s, x + 6, y + 5, x + 9, y + 8, c);
    GdiLine(s, x + 9, y + 8, x + 11, y + 6, c);
    GdiLine(s, x + 11, y + 6, x + 14, y + 9, c);
    GdiFillRect(s, MakeRect(x + 11, y + 2, 2, 2), c);
}

static VOID GlyphMenu(PSURFACE s, LONG cx, LONG cy, ULONG c)
{
    for (int i = -1; i <= 1; i++) GdiFillRect(s, MakeRect(cx - 8, cy + i * 5, 16, 1), c);
}

enum { CH_RIGHT, CH_DOWN, CH_UP, CH_LEFT };
static VOID GlyphChevron(PSURFACE s, LONG x, LONG y, int Dir, ULONG c)
{
    for (LONG i = 0; i < 4; i++) {
        switch (Dir) {
        case CH_DOWN: GdiFillRect(s, MakeRect(x + i, y + i, 1, 1), c); GdiFillRect(s, MakeRect(x + 7 - i, y + i, 1, 1), c); break;
        case CH_UP: GdiFillRect(s, MakeRect(x + i, y + 3 - i, 1, 1), c); GdiFillRect(s, MakeRect(x + 7 - i, y + 3 - i, 1, 1), c); break;
        case CH_LEFT: GdiFillRect(s, MakeRect(x + 3 - i, y + i, 1, 1), c); GdiFillRect(s, MakeRect(x + 3 - i, y + 7 - i, 1, 1), c); break;
        default: GdiFillRect(s, MakeRect(x + i, y + i, 1, 1), c); GdiFillRect(s, MakeRect(x + i, y + 7 - i, 1, 1), c); break;
        }
    }
}

static VOID GlyphSearch(PSURFACE s, LONG x, LONG y, ULONG c)
{
    Ring(s, x + 5, y + 5, 5, c, FALSE);
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + 9 + i, y + 9 + i, 2, 2), c);
}

/* the user's picture, round-cornered */
static VOID UserPicture(PSURFACE s, RECT r)
{
    GdiDrawImageScaled(s, ShUserPicture(ShUserPictureIndex), r, 255);
    GdiRoundFrame(s, InflateRectR(r, 1), (r.right - r.left) / 2, ARGB(90, 128, 128, 128));
}

static VOID LaunchIndex(int Program)
{
    if (Program < 0 || (ULONG)Program >= ShProgramCount) return;
    ShCloseStartMenu();
    ShLaunchProgram(&ShPrograms[Program]);
}

/* typing goes to the search box: TRUE when the key was text editing */
static BOOLEAN SearchKey(SH_EDIT *E, PKEY_EVENT k)
{
    ULONG before = E->Len;
    CHAR old[260];
    strcpy(old, E->Text);
    if (!ShEditKey(E, k)) return FALSE;
    return E->Len != before || strcmp(old, E->Text) || TRUE;
}

static VOID RunSearchText(SH_EDIT *E)
{
    if (!E->Len) return;
    CHAR cmd[260];
    strcpy(cmd, E->Text);
    ShCloseStartMenu();
    if (!ShLaunch(cmd)) {
        CHAR m[320];
        _snprintf(m, sizeof(m), "ApexOS 2003 cannot find '%s'. Make sure you typed the name correctly, and then try again.", cmd);
        ShErrorBox(NULL, "Run", m);
    }
}

/* ================================================================ Classic: Windows 95's */
#define C9_BANNER   21
#define C9_MAINW    200
#define C9_ROW      34
#define C9_SUBROW   22
#define C9_SEP      8
#define C9_LEVELS   4
#define C9_ITEMS    48

enum { C9_PROGRAMS, C9_DOCUMENTS, C9_SETTINGS, C9_FIND, C9_HELP, C9_RUN, C9_SEP1, C9_LOGOFF, C9_SHUTDOWN, C9_MAINCOUNT };
enum { CI_PROGRAM, CI_FOLDER, CI_SUB, CI_ACTION, CI_SEP };             /* what an item is */
enum { CA_DOCS, CA_PICS, CA_COMPUTER, CA_CPANEL, CA_TASKBAR, CA_THEMES, CA_PRINT, CA_FINDFILES, CA_FINDPROG, CA_HELP };

typedef struct { UCHAR Kind; SHORT Index; } C9_ITEM;     /* Index: a program, a folder (category, 8+), a submenu or an action */
typedef struct { int Count; C9_ITEM I[C9_ITEMS]; LONG Width, Height; RECT Rect; int Parent; } C9_MENU;

static C9_MENU C9[C9_LEVELS];          /* [0] the main menu, [1..] the open cascades */
static int C9Open[C9_LEVELS];          /* in each menu, the item whose cascade is open (-1 none) */
static int C9Levels;                   /* menus shown */
static int C9KeyLevel, C9KeySel;       /* the keyboard's place */

enum { C9S_PROGRAMS = 1, C9S_DOCUMENTS, C9S_SETTINGS, C9S_FIND };    /* submenu kinds (CI_SUB) */

static PCSTR C9ActionText(int a)
{
    static const PCSTR t[] = { "Documents", "Pictures", "Computer", "Control Panel", "Taskbar & Start Menu...", "Themes...",
                               "Printers", "Files or Folders...", "Programs...", "Help" };
    return t[a];
}

static PAPXIMAGE C9ActionIcon(int a)
{
    switch (a) {
    case CA_DOCS: return ShIcons.Folder16;
    case CA_PICS: return ShIcons.Picture16;
    case CA_COMPUTER: return ShIcons.Pc16;
    case CA_CPANEL: return ShIcons.CPanel16;
    case CA_TASKBAR: return ShIcons.Taskbar16;
    case CA_THEMES: return ShIcons.Palette16;
    case CA_FINDFILES: return ShIcons.Folder16;
    case CA_FINDPROG: return ShIcons.Cmd16;
    default: return ShIcons.Doc16;
    }
}

static PCSTR C9MainText(int i)
{
    static CHAR logoff[64];
    switch (i) {
    case C9_PROGRAMS: return "Programs";
    case C9_DOCUMENTS: return "Documents";
    case C9_SETTINGS: return "Settings";
    case C9_FIND: return "Find";
    case C9_HELP: return "Help";
    case C9_RUN: return "Run...";
    case C9_LOGOFF: _snprintf(logoff, sizeof(logoff), "Log Off %s...", SmUserName()); return logoff;
    case C9_SHUTDOWN: return "Shut Down...";
    }
    return "";
}

static PAPXIMAGE C9MainIcon(int i)
{
    switch (i) {
    case C9_PROGRAMS: return ShIcons.Folder;
    case C9_DOCUMENTS: return ShIcons.Doc;
    case C9_SETTINGS: return ShIcons.CPanel;
    case C9_FIND: return ShIcons.Folder;
    case C9_HELP: return ShIcons.MbQuestion ? ShIcons.MbQuestion : ShIcons.Doc;
    case C9_RUN: return ShIcons.Cmd;
    case C9_LOGOFF: return ShIcons.Users;
    case C9_SHUTDOWN: return ShIcons.Pc;
    }
    return NULL;
}

static PCSTR C9ItemText(const C9_ITEM *it)
{
    switch (it->Kind) {
    case CI_PROGRAM: return ShPrograms[it->Index].Name;
    case CI_FOLDER: return FolderName(it->Index);
    case CI_ACTION: return C9ActionText(it->Index);
    }
    return "";
}

static VOID C9Fill(C9_MENU *M, int Kind, int Folder)
{
    M->Count = 0;
#define ADD(k, i) do { if (M->Count < C9_ITEMS) M->I[M->Count++] = (C9_ITEM){ (UCHAR)(k), (SHORT)(i) }; } while (0)
    if (Kind == C9S_PROGRAMS || Folder) {
        /* folders first, then the programs, each by name (Windows 95's order) */
        if (Kind == C9S_PROGRAMS)
            for (int f = 1; f < 8 + (int)ShProgramFolderCount; f++) {
                if (f > 3 && f < 8) continue;
                if (FolderHasPrograms(f)) ADD(CI_FOLDER, f);
            }
        int first = M->Count;
        for (ULONG i = 0; i < ShProgramCount; i++) {
            const SH_PROGRAM *p = &ShPrograms[i];
            if (!ShProgramAvailable(p)) continue;
            if (Kind == C9S_PROGRAMS ? p->Category == PC_MAIN : InFolder(p, Folder)) ADD(CI_PROGRAM, i);
        }
        for (int a = first + 1; a < M->Count; a++)
            for (int b = a; b > first && CompareNames(ShPrograms[M->I[b - 1].Index].Name, ShPrograms[M->I[b].Index].Name) > 0; b--) {
                C9_ITEM t = M->I[b]; M->I[b] = M->I[b - 1]; M->I[b - 1] = t;
            }
    } else if (Kind == C9S_DOCUMENTS) {
        ADD(CI_ACTION, CA_DOCS); ADD(CI_ACTION, CA_PICS); ADD(CI_SEP, 0); ADD(CI_ACTION, CA_COMPUTER);
    } else if (Kind == C9S_SETTINGS) {
        ADD(CI_ACTION, CA_CPANEL); ADD(CI_ACTION, CA_TASKBAR); ADD(CI_ACTION, CA_THEMES);
    } else if (Kind == C9S_FIND) {
        ADD(CI_ACTION, CA_FINDFILES); ADD(CI_ACTION, CA_FINDPROG);
    }
#undef ADD
    LONG w = 150;
    M->Height = 4;
    for (int i = 0; i < M->Count; i++) {
        if (M->I[i].Kind == CI_SEP) { M->Height += C9_SEP; continue; }
        M->Height += C9_SUBROW;
        w = MAX(w, FontMeasure(Apxw.FontUi, C9ItemText(&M->I[i])) + 64);
    }
    if (!M->Count) M->Height += C9_SUBROW;                  /* "(Empty)" */
    M->Width = MIN(w, 300);
}

static LONG C9MainHeight(VOID)
{
    LONG h = 6;
    for (int i = 0; i < C9_MAINCOUNT; i++) h += i == C9_SEP1 ? C9_SEP : C9_ROW;
    return h;
}

/* where each menu is: the main one at the bottom left, each cascade beside its item, kept on screen */
static VOID C9Layout(RECT m)
{
    C9[0].Width = C9_MAINW;
    C9[0].Height = C9MainHeight();
    C9[0].Rect = MakeRect(m.left, m.bottom - C9[0].Height, C9_MAINW, C9[0].Height);
    for (int l = 1; l < C9Levels; l++) {
        C9_MENU *P = &C9[l - 1], *M = &C9[l];
        int item = C9Open[l - 1];
        LONG y = P->Rect.top + 3;
        if (l == 1) for (int i = 0; i < item; i++) y += i == C9_SEP1 ? C9_SEP : C9_ROW;
        else for (int i = 0; i < item; i++) y += P->I[i].Kind == CI_SEP ? C9_SEP : C9_SUBROW;
        y -= 3;
        if (y + M->Height > m.bottom) y = m.bottom - M->Height;
        if (y < m.top) y = m.top;
        M->Rect = MakeRect(P->Rect.right - 3, y, M->Width, M->Height);
    }
}

static int C9Width(VOID)
{
    LONG w = C9_MAINW;
    for (int l = 1; l < C9Levels; l++) w += C9[l].Width - 3;
    return w + 2;
}

static LONG C9Height(VOID)
{
    /* tall enough for every cascade, wherever it opens */
    LONG h = C9MainHeight();
    for (int l = 1; l < C9Levels; l++) h = MAX(h, C9[l].Height);
    return MIN(h, (LONG)Apxw.Height - 40);
}

static LONG C9W(VOID) { return C9Width(); }
static LONG C9H(VOID) { return C9Height(); }

static VOID C9CloseFrom(int Level)
{
    if (Level < 1) Level = 1;
    if (C9Levels > Level) { ShInvalidateStartMenu(); C9Levels = Level; }
    for (int l = Level - 1; l < C9_LEVELS; l++) C9Open[l] = -1;
}

/* open the cascade of item i in menu l */
static BOOLEAN C9OpenSub(int l, int i)
{
    if (l + 1 >= C9_LEVELS) return FALSE;
    int kind = 0, folder = 0;
    if (l == 0) {
        if (i == C9_PROGRAMS) kind = C9S_PROGRAMS;
        else if (i == C9_DOCUMENTS) kind = C9S_DOCUMENTS;
        else if (i == C9_SETTINGS) kind = C9S_SETTINGS;
        else if (i == C9_FIND) kind = C9S_FIND;
        else return FALSE;
    } else {
        if (C9[l].I[i].Kind != CI_FOLDER) return FALSE;
        folder = C9[l].I[i].Index;
    }
    if (C9Open[l] == i && C9Levels > l + 1) return TRUE;
    ShInvalidateStartMenu();                       /* the old cascades' place */
    C9Levels = l + 1;
    for (int k = l; k < C9_LEVELS; k++) C9Open[k] = -1;
    C9Open[l] = i;
    C9Fill(&C9[l + 1], kind, folder);
    C9[l + 1].Parent = i;
    C9Levels = l + 2;
    ShInvalidateStartMenu();                       /* the new size */
    return TRUE;
}

static RECT C9ItemRect(int l, int i)
{
    C9_MENU *M = &C9[l];
    LONG y = M->Rect.top + 3;
    if (l == 0) {
        for (int k = 0; k < i; k++) y += k == C9_SEP1 ? C9_SEP : C9_ROW;
        return MakeRect(M->Rect.left + C9_BANNER + 3, y, M->Rect.right - M->Rect.left - C9_BANNER - 6, i == C9_SEP1 ? C9_SEP : C9_ROW);
    }
    for (int k = 0; k < i; k++) y += M->I[k].Kind == CI_SEP ? C9_SEP : C9_SUBROW;
    return MakeRect(M->Rect.left + 3, y, M->Rect.right - M->Rect.left - 6, M->I[i].Kind == CI_SEP ? C9_SEP : C9_SUBROW);
}

static int C9Count(int l) { return l == 0 ? C9_MAINCOUNT : C9[l].Count; }
static BOOLEAN C9IsSep(int l, int i) { return l == 0 ? i == C9_SEP1 : C9[l].I[i].Kind == CI_SEP; }
static BOOLEAN C9HasSub(int l, int i)
{
    if (l == 0) return i <= C9_FIND;
    return C9[l].I[i].Kind == CI_FOLDER;
}
static BOOLEAN C9Disabled(int l, int i)
{
    if (l == 0) return i == C9_LOGOFF && !ShAccountsAvailable();
    return C9[l].I[i].Kind == CI_ACTION && (C9[l].I[i].Index == CA_PRINT);
}

static VOID C9Opened(VOID)
{
    C9Levels = 1;
    for (int l = 0; l < C9_LEVELS; l++) C9Open[l] = -1;
    C9KeyLevel = 0;
    C9KeySel = -1;
}

static int C9HitTest(RECT m, LONG x, LONG y)
{
    C9Layout(m);
    for (int l = C9Levels - 1; l >= 0; l--) {
        if (!PtInRect(&C9[l].Rect, x, y)) continue;
        for (int i = 0; i < C9Count(l); i++) {
            RECT r = C9ItemRect(l, i);
            if (!PtInRect(&r, x, y) || C9IsSep(l, i)) continue;
            /* pointing opens a cascade, and closes the ones further out (like Windows 95, minus the delay) */
            if (C9HasSub(l, i)) C9OpenSub(l, i);
            else if (C9Levels > l + 1) C9CloseFrom(l + 1);
            C9KeyLevel = l;
            C9KeySel = i;
            return 1000 + l * 100 + i;
        }
        return 0;
    }
    return 0;
}

static VOID C9Invalidate(RECT m, int Id)
{
    C9Layout(m);
    if (Id < 1000) return;
    int l = (Id - 1000) / 100, i = (Id - 1000) % 100;
    if (l < C9Levels && i < C9Count(l)) ShInvalidate(C9ItemRect(l, i));
}

/* "ApexOS Ultimate" up the banner, bottom to top, in white */
static VOID C9Banner(PSURFACE s, RECT b)
{
    if (ShLook == LOOK_80S) GdiFillRect(s, b, RGB(0, 0, 170));
    else if (ShLook == LOOK_MAC84) GdiFillRect(s, b, RGB(0, 0, 0));
    else if (ShLook == LOOK_Y2K && SH_PALETTED(SH_DEPTH)) GdiFillRect(s, b, RGB(10, 36, 106));
    else if (ShLook == LOOK_Y2K) GdiGradientRect(s, b, RGB(58, 110, 165), RGB(10, 36, 106));
    else GdiGradientRect(s, b, RGB(16, 132, 208), RGB(0, 0, 128));
    PCSTR ed = NULL;                    /* (Apex99: the name alone) */
    LONG w1 = FontMeasure(Apxw.FontUiBold, "ApexOS 2003"), w2 = ed ? FontMeasure(Apxw.FontUi, ed) + 6 : 0;
    LONG tw = w1 + w2 + 4, th = b.right - b.left;
    PSURFACE t = GdiCreateSurface(tw, th);
    if (t) {
        GdiFillRect(t, MakeRect(0, 0, tw, th), RGB(0, 0, 0));
        FontDraw(t, Apxw.FontUiBold, 0, th - 6, "ApexOS 2003", RGB(255, 255, 255));
        if (ed) FontDraw(t, Apxw.FontUi, w1 + 6, th - 6, ed, RGB(255, 255, 255));
        /* turned a quarter to the left: the text's x goes up the banner from just above the logo */
        LONG baseY = b.bottom - 26;
        for (LONG ty = 0; ty < th; ty++)
            for (LONG tx = 0; tx < tw; tx++) {
                ULONG cov = t->Bits[ty * t->Stride + tx] & 0xFF;
                if (!cov) continue;
                LONG dx = b.left + ty, dy = baseY - tx;
                if (dy < b.top + 2) continue;
                GdiFillRect(s, MakeRect(dx, dy, 1, 1), ARGB(cov, 255, 255, 255));
            }
        GdiFreeSurface(t);
    }
    /* the logo, white, at the foot */
    PAPXIMAGE logo = NULL;
    {
        static PAPXIMAGE white;
        static BOOLEAN tried;
        if (!tried) {
            tried = TRUE;
            PVOID d; ULONG n;
            if (NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\SYSTEM32\\LOGOS\\METRO.AIM", &d, &n)) && !(white = ImgFromBuffer(d, n))) ExFreePool(d);
        }
        logo = white;
    }
    if (logo) GdiDrawImageScaled(s, logo, MakeRect(b.left + 2, b.bottom - 20, 17, 17), 255);
}

static VOID C9Etch(PSURFACE s, RECT r)
{
    LONG y = (r.top + r.bottom) / 2 - 1;
    GdiFillRect(s, MakeRect(r.left + 2, y, r.right - r.left - 4, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(r.left + 2, y + 1, r.right - r.left - 4, 1), RGB(255, 255, 255));
}

static VOID C9Arrow(PSURFACE s, LONG x, LONG cy, ULONG c)
{
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + i, cy - 3 + i, 1, 7 - 2 * i), c);
}

static VOID C9Text(PSURFACE s, PAPXFONT f, LONG x, LONG y, PCSTR t, BOOLEAN Hot, BOOLEAN Disabled, LONG MaxW)
{
    if (Disabled && !Hot) {                          /* Windows 95's embossed grey */
        FontDrawFit(s, f, x + 1, y + 1, t, RGB(255, 255, 255), MaxW);
        FontDrawFit(s, f, x, y, t, RGB(128, 128, 128), MaxW);
    } else FontDrawFit(s, f, x, y, t, Disabled ? RGB(160, 160, 160) : Hot ? RGB(255, 255, 255) : RGB(0, 0, 0), MaxW);
}

static VOID C9Paint(PSURFACE s, RECT m, int Hot, int Pressed)
{
    UNREFERENCED_PARAMETER(Pressed);
    C9Layout(m);
    for (int l = 0; l < C9Levels; l++) {
        C9_MENU *M = &C9[l];
        RECT r = M->Rect;
        GdiFillRect(s, r, StyClassicFace());
        StyBevel(s, r, TRUE);
        if (l == 0) C9Banner(s, MakeRect(r.left + 3, r.top + 3, C9_BANNER, r.bottom - r.top - 6));
        if (l > 0 && !M->Count) {
            FontDraw(s, Apxw.FontUi, r.left + 30, r.top + 18, "(Empty)", RGB(128, 128, 128));
            continue;
        }
        for (int i = 0; i < C9Count(l); i++) {
            RECT ir = C9ItemRect(l, i);
            if (C9IsSep(l, i)) { C9Etch(s, ir); continue; }
            BOOLEAN hot = Hot == 1000 + l * 100 + i || C9Open[l] == i || (C9KeyLevel == l && C9KeySel == i);
            BOOLEAN dis = C9Disabled(l, i);
            if (hot) GdiFillRect(s, ir, StyClassicHot());
            if (l == 0) {
                PAPXIMAGE ic = C9MainIcon(i);
                if (ic) GdiDrawImageScaled(s, ic, MakeRect(ir.left + 4, ir.top + 1, 32, 32), dis ? 120 : 255);
                C9Text(s, Apxw.FontUi, ir.left + 44, ir.top + 21, C9MainText(i), hot, dis, ir.right - ir.left - 60);
            } else {
                const C9_ITEM *it = &M->I[i];
                PAPXIMAGE ic = it->Kind == CI_PROGRAM ? *ShPrograms[it->Index].Icon : it->Kind == CI_FOLDER ? ShIcons.Folder16 : C9ActionIcon(it->Index);
                if (ic) GdiDrawImageScaled(s, ic, MakeRect(ir.left + 3, ir.top + 3, 16, 16), dis ? 120 : 255);
                C9Text(s, Apxw.FontUi, ir.left + 26, ir.top + 16, C9ItemText(it), hot, dis, ir.right - ir.left - 44);
            }
            if (C9HasSub(l, i)) C9Arrow(s, ir.right - 12, (ir.top + ir.bottom) / 2, hot ? RGB(255, 255, 255) : RGB(0, 0, 0));
        }
    }
}

static VOID C9Action(int a)
{
    ShCloseStartMenu();
    switch (a) {
    case CA_DOCS: SmOpenUserFolder(L"Documents"); break;
    case CA_PICS: SmOpenUserFolder(L"Pictures"); break;
    case CA_COMPUTER: ShLaunchProgram(ShFindProgram("explorer.exe")); break;
    case CA_CPANEL: ShLaunchProgram(ShFindProgram("control.exe")); break;
    case CA_TASKBAR: ShLaunchProgram(ShFindProgram("taskbar")); break;
    case CA_THEMES: ShLaunchProgram(ShFindProgram("personalize")); break;
    case CA_FINDFILES: ShLaunchProgram(ShFindProgram("explorer.exe")); break;
    case CA_FINDPROG: ShShowRunDialog(); break;
    }
}

static BOOLEAN C9Activate(RECT m, int l, int i)
{
    if (l < 0 || l >= C9Levels || i < 0 || i >= C9Count(l) || C9IsSep(l, i) || C9Disabled(l, i)) return TRUE;
    if (C9HasSub(l, i)) { C9OpenSub(l, i); C9KeyLevel = l + 1; C9KeySel = -1; return TRUE; }
    if (l == 0) {
        switch (i) {
        case C9_HELP: ShCloseStartMenu(); ShLaunchProgram(ShFindProgram("msinfo32.exe")); break;
        case C9_RUN: ShCloseStartMenu(); ShShowRunDialog(); break;
        case C9_LOGOFF: ShCloseStartMenu(); ShPowerCommand(SM_CMD_LOGOFF); break;
        case C9_SHUTDOWN:                    /* Apex99: the Shut Down window, as Windows 2000 had it */
            ShCloseStartMenu();
            ShShutDownDialog();
            break;
        }
        return TRUE;
    }
    const C9_ITEM *it = &C9[l].I[i];
    if (it->Kind == CI_PROGRAM) LaunchIndex(it->Index);
    else if (it->Kind == CI_ACTION) C9Action(it->Index);
    return TRUE;
}

static BOOLEAN C9Click(RECT m, int Id)
{
    if (Id < 1000) return FALSE;
    return C9Activate(m, (Id - 1000) / 100, (Id - 1000) % 100);
}

static BOOLEAN C9Key(RECT m, PKEY_EVENT k)
{
    C9Layout(m);
    int l = MIN(C9KeyLevel, C9Levels - 1), n = C9Count(l);
    if (k->Code == 0x01 && !k->E0) {                       /* Esc: back out one menu, then close */
        if (C9Levels > 1) { C9KeyLevel = C9Levels - 2; C9KeySel = C9Open[C9KeyLevel]; C9CloseFrom(C9Levels - 1); ShInvalidateStartMenu(); return TRUE; }
        return FALSE;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {   /* Up, Down */
        int dir = k->Code == 0x48 ? -1 : 1, i = C9KeySel;
        for (int t = 0; t < n; t++) {
            i = i < 0 ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n;
            if (!C9IsSep(l, i)) break;
        }
        C9KeyLevel = l;
        C9KeySel = i;
        if (C9Levels > l + 1) C9CloseFrom(l + 1);
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->E0 && k->Code == 0x4D) {                        /* Right: into a cascade */
        if (C9KeySel >= 0 && C9HasSub(l, C9KeySel)) { C9OpenSub(l, C9KeySel); C9KeyLevel = l + 1; C9KeySel = 0; ShInvalidateStartMenu(); }
        return TRUE;
    }
    if (k->E0 && k->Code == 0x4B) {                        /* Left: out of one */
        if (l > 0) { C9KeyLevel = l - 1; C9KeySel = C9Open[l - 1]; C9CloseFrom(l); ShInvalidateStartMenu(); }
        return TRUE;
    }
    if (k->Code == 0x1C) return C9Activate(m, l, C9KeySel);
    /* a letter: the next item starting with it */
    CHAR ch = k->Ch;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch >= 'A' && ch <= 'Z') {
        for (int t = 1; t <= n; t++) {
            int i = ((C9KeySel < 0 ? -1 : C9KeySel) + t + n) % n;
            if (C9IsSep(l, i)) continue;
            PCSTR text = l == 0 ? C9MainText(i) : C9ItemText(&C9[l].I[i]);
            if (Upper(text[0]) == ch) { C9KeySel = i; C9KeyLevel = l; ShInvalidateStartMenu(); break; }
        }
        return TRUE;
    }
    return FALSE;
}

static VOID C9Context(RECT m, int Id, LONG x, LONG y)
{
    UNREFERENCED_PARAMETER(m);
    if (Id < 1000) return;
    int l = (Id - 1000) / 100, i = (Id - 1000) % 100;
    if (l > 0 && l < C9Levels && i < C9[l].Count && C9[l].I[i].Kind == CI_PROGRAM) SmProgramMenu(C9[l].I[i].Index, x, y);
}

static VOID C9Wheel(RECT m, LONG d) { UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(d); }
static VOID C9Thumb(RECT m, LONG y) { UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(y); }

const SM_LAYOUT SmClassicLayout = { C9W, C9H, C9Opened, C9Paint, C9HitTest, C9Invalidate, C9Click, C9Key, C9Context, C9Wheel, C9Thumb, C9Thumb };

/* ================================================================ Windows 10 (Metro) */
#define W10_W       668
#define W10_H       560
#define W10_RAIL    48
#define W10_LIST    252
#define W10_ROW     36
#define W10_HEAD    34
#define W10_TILE    98
#define W10_GAP     4

enum { W10_RAILBTN = 2000, W10_ROWS = 2100, W10_TILES = 2400 };
enum { RB_MENU, RB_USER, RB_DOCS, RB_PICS, RB_SETTINGS, RB_POWER, RB_COUNT };

static SH_EDIT W10Search;
static SCROLLER W10Scroll;
static BOOLEAN W10Wide;                 /* the rail opened out, with its labels */
static int W10Sel = -1;

static BOOLEAN W10Dark(VOID) { return ShDark; }
static ULONG W10Back(VOID) { return W10Dark() ? RGB(31, 31, 31) : RGB(228, 228, 228); }
static ULONG W10Ink(VOID) { return W10Dark() ? RGB(255, 255, 255) : RGB(0, 0, 0); }
static ULONG W10Dim(VOID) { return W10Dark() ? RGB(170, 170, 170) : RGB(90, 90, 90); }
static ULONG W10HotFill(VOID) { return W10Dark() ? ARGB(40, 255, 255, 255) : ARGB(28, 0, 0, 0); }

static RECT W10ListRect(RECT m) { return (RECT){ m.left + W10_RAIL, m.top + (W10Search.Len ? 52 : 8), m.left + W10_RAIL + W10_LIST, m.bottom - 4 }; }
static RECT W10Track(RECT m) { RECT l = W10ListRect(m); return MakeRect(l.right - 6, l.top + 2, 4, l.bottom - l.top - 4); }
static RECT W10RailButton(RECT m, int k)
{
    LONG y = k == RB_MENU ? m.top + 4 : m.bottom - (RB_COUNT - k) * 48;
    return MakeRect(m.left, y, W10Wide ? 200 : W10_RAIL, 46);
}

static LONG W10RowHeight(int i) { return Al[i].Kind == AL_HEADER || Al[i].Kind == AL_SECTION ? W10_HEAD : W10_ROW; }

/* the tiles: two groups of pinned apps */
static const PCSTR W10TileExes[2][6] = {
    { "explorer.exe", "iexplore.exe", "notepad.exe", "mspaint.exe", "control.exe", "taskmgr.exe" },
    { "wmplayer.exe", "photos.exe", "ehshell.exe", "sol.exe", "winmine.exe", "pinball.exe" },
};
static const PCSTR W10Groups[2] = { "Productivity", "Play & explore" };
static int W10Tiles[2][6];
static int W10TileCount[2];

static VOID W10BuildTiles(VOID)
{
    for (int g = 0; g < 2; g++) {
        W10TileCount[g] = 0;
        for (int i = 0; i < 6; i++) {
            const SH_PROGRAM *p = ShFindProgram(W10TileExes[g][i]);
            if (p && ShProgramAvailable(p)) W10Tiles[g][W10TileCount[g]++] = (int)(p - ShPrograms);
        }
    }
}

static RECT W10TileRect(RECT m, int g, int i)
{
    LONG x0 = m.left + W10_RAIL + W10_LIST + 16, y = m.top + 14;
    for (int k = 0; k < g; k++) y += 30 + ((W10TileCount[k] + 2) / 3) * (W10_TILE + W10_GAP) + 10;
    y += 30;
    return MakeRect(x0 + (i % 3) * (W10_TILE + W10_GAP), y + (i / 3) * (W10_TILE + W10_GAP), W10_TILE, W10_TILE);
}

static VOID W10Build(RECT m)
{
    BuildAppList(W10Search.Text, W10Search.Len ? 0 : 5);
    RECT l = W10ListRect(m);
    W10Scroll.View = l.bottom - l.top;
    W10Scroll.Total = 0;
    for (int i = 0; i < AlCount; i++) W10Scroll.Total += W10RowHeight(i);
    ScrollClamp(&W10Scroll);
    W10BuildTiles();
}

static RECT W10RowRect(RECT m, int i)
{
    RECT l = W10ListRect(m);
    LONG y = l.top - W10Scroll.Top;
    for (int k = 0; k < i; k++) y += W10RowHeight(k);
    return MakeRect(l.left + 4, y, l.right - l.left - 14, W10RowHeight(i));
}

static LONG W10W(VOID) { return W10_W; }
static LONG W10H(VOID) { return MIN(W10_H, (LONG)Apxw.Height - 60); }

static VOID W10Opened(VOID)
{
    ShEditSet(&W10Search, "", FALSE);
    W10Scroll.Top = 0;
    W10Wide = FALSE;
    W10Sel = -1;
}

static int W10HitTest(RECT m, LONG x, LONG y)
{
    W10Build(m);
    for (int k = 0; k < RB_COUNT; k++) {
        RECT r = W10RailButton(m, k);
        if (PtInRect(&r, x, y)) return W10_RAILBTN + k;
    }
    if (W10Wide && x < m.left + 200) return 0;
    RECT l = W10ListRect(m);
    if (ScrollNeeded(&W10Scroll)) {
        RECT t = W10Track(m), th = ScrollThumb(&W10Scroll, t);
        t.left -= 4; t.right += 2;
        if (PtInRect(&t, x, y)) return y < th.top ? SM_PAGEUP : y >= th.bottom ? SM_PAGEDOWN : SM_THUMB;
    }
    if (PtInRect(&l, x, y))
        for (int i = 0; i < AlCount; i++) {
            RECT r = W10RowRect(m, i);
            if (PtInRect(&r, x, y)) return Al[i].Kind == AL_PROGRAM || Al[i].Kind == AL_FOLDER ? W10_ROWS + i : 0;
        }
    for (int g = 0; g < 2; g++)
        for (int i = 0; i < W10TileCount[g]; i++) {
            RECT r = W10TileRect(m, g, i);
            if (PtInRect(&r, x, y)) return W10_TILES + g * 10 + i;
        }
    return 0;
}

static VOID W10Invalidate(RECT m, int Id) { UNREFERENCED_PARAMETER(Id); ShInvalidate(m); }

static VOID W10Paint(PSURFACE s, RECT m, int Hot, int Pressed)
{
    UNREFERENCED_PARAMETER(Pressed);
    W10Build(m);
    ULONG ink = W10Ink(), dim = W10Dim();
    /* the background: acrylic, the wallpaper blurred through the dark (or light) grey */
    for (LONG i = 8; i >= 1; i--) GdiFillRect(s, (RECT){ m.left - i + 2, m.top - i + 2, m.right + i, m.bottom }, ARGB(6, 0, 0, 0));
    GdiGlass(s, Apxw.WallBlur, m, 0, ShColors.MenuGlass, 80);
    GdiFillRect(s, m, A(W10Back(), ShSettings.Transparency ? 225 : 255));
    GdiFillRect(s, MakeRect(m.left, m.top, W10_RAIL, m.bottom - m.top), W10Dark() ? ARGB(40, 0, 0, 0) : ARGB(16, 0, 0, 0));

    /* the list of apps */
    RECT l = W10ListRect(m), clip = s->Clip, lc;
    if (W10Search.Len) {
        RECT sb = MakeRect(l.left + 8, m.top + 10, l.right - l.left - 16, 32);
        GdiFillRect(s, sb, W10Dark() ? RGB(60, 60, 60) : RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(sb.left, sb.bottom - 2, sb.right - sb.left, 2), ShColors.Accent | 0xFF000000);
        GlyphSearch(s, sb.left + 8, sb.top + 9, dim);
        FontDrawFit(s, Apxw.FontUi, sb.left + 30, sb.top + 21, W10Search.Text, ink, sb.right - sb.left - 40);
    }
    if (IntersectRect(&lc, &clip, &l)) {
        GdiSetClip(s, &lc);
        for (int i = 0; i < AlCount; i++) {
            RECT r = W10RowRect(m, i);
            if (r.bottom < l.top || r.top > l.bottom) continue;
            const AL_ENTRY *e = &Al[i];
            BOOLEAN hot = Hot == W10_ROWS + i || W10Sel == i;
            if (e->Kind == AL_HEADER) {
                CHAR t[2] = { e->Letter, 0 };
                FontDraw(s, Apxw.FontUi, r.left + 12, r.top + 22, t, ink);
                continue;
            }
            if (e->Kind == AL_SECTION) { FontDraw(s, Apxw.FontUiBold, r.left + 12, r.top + 22, SectionName(e->Index), ink); continue; }
            if (e->Kind == AL_EMPTY) { FontDraw(s, Apxw.FontUi, r.left + 12, r.top + 22, "No results.", dim); continue; }
            if (hot) GdiFillRect(s, r, W10HotFill());
            LONG x = r.left + 8 + e->Indent * 20;
            if (e->Kind == AL_FOLDER) {
                GdiFillRect(s, MakeRect(x, r.top + 3, 30, 30), ShColors.Accent | 0xFF000000);
                GdiDrawImageScaled(s, ShIcons.Folder, MakeRect(x + 5, r.top + 8, 20, 20), 255);
                FontDrawFit(s, Apxw.FontUi, x + 42, r.top + 23, FolderName(e->Index), ink, r.right - x - 70);
                GlyphChevron(s, r.right - 22, r.top + 15, AlOpen[e->Index] ? CH_UP : CH_DOWN, dim);
                continue;
            }
            const SH_PROGRAM *p = &ShPrograms[e->Index];
            GdiDrawImageScaled(s, *p->Icon, MakeRect(x + 3, r.top + 6, 24, 24), 255);
            FontDrawFit(s, Apxw.FontUi, x + 42, r.top + 23, p->Name, ink, r.right - x - 46);
        }
        if (ScrollNeeded(&W10Scroll)) {
            RECT th = ScrollThumb(&W10Scroll, W10Track(m));
            BOOLEAN hb = Hot == SM_THUMB || Pressed == SM_THUMB;
            GdiFillRect(s, th, W10Dark() ? ARGB(hb ? 200 : 110, 255, 255, 255) : ARGB(hb ? 160 : 90, 0, 0, 0));
        }
        GdiSetClip(s, &clip);
    }

    /* the tiles */
    for (int g = 0; g < 2; g++) {
        if (!W10TileCount[g]) continue;
        RECT t0 = W10TileRect(m, g, 0);
        FontDraw(s, Apxw.FontUi, t0.left, t0.top - 10, W10Groups[g], ink);
        for (int i = 0; i < W10TileCount[g]; i++) {
            RECT r = W10TileRect(m, g, i);
            const SH_PROGRAM *p = &ShPrograms[W10Tiles[g][i]];
            BOOLEAN hot = Hot == W10_TILES + g * 10 + i;
            ULONG acc = ShColors.Accent | 0xFF000000;
            GdiFillRect(s, r, A(acc, ShSettings.Transparency ? 220 : 255));
            if (hot) {
                GdiFillRect(s, r, ARGB(40, 255, 255, 255));
                GdiRoundFrame(s, r, 0, ARGB(170, 255, 255, 255));
                GdiRoundFrame(s, InflateRectR(r, -1), 0, ARGB(90, 255, 255, 255));
            }
            GdiDrawImageScaled(s, *p->Icon, MakeRect(r.left + (W10_TILE - 40) / 2, r.top + 18, 40, 40), 255);
            FontDrawFit(s, Apxw.FontSmall, r.left + 6, r.bottom - 8, p->Name, RGB(255, 255, 255), W10_TILE - 12);
        }
    }

    /* the rail: over the list when opened out */
    if (W10Wide) {
        RECT wr = MakeRect(m.left, m.top, 200, m.bottom - m.top);
        GdiFillRect(s, (RECT){ wr.right, wr.top, wr.right + 6, wr.bottom }, ARGB(40, 0, 0, 0));
        GdiFillRect(s, wr, A(W10Dark() ? RGB(43, 43, 43) : RGB(242, 242, 242), 250));
    }
    static const PCSTR labels[RB_COUNT] = { "START", NULL, "Documents", "Pictures", "Settings", "Power" };
    for (int k = 0; k < RB_COUNT; k++) {
        RECT r = W10RailButton(m, k);
        if (Hot == W10_RAILBTN + k) GdiFillRect(s, r, W10HotFill());
        LONG cx = r.left + W10_RAIL / 2, cy = (r.top + r.bottom) / 2;
        switch (k) {
        case RB_MENU: GlyphMenu(s, cx, cy, ink); break;
        case RB_USER: UserPicture(s, MakeRect(cx - 12, cy - 12, 24, 24)); break;
        case RB_DOCS: GlyphDoc(s, cx, cy, ink); break;
        case RB_PICS: GlyphPicture(s, cx, cy, ink); break;
        case RB_SETTINGS: GlyphGear(s, cx, cy, ink); break;
        case RB_POWER: GlyphPower(s, cx, cy + 1, ink); break;
        }
        if (W10Wide) FontDraw(s, k == RB_MENU ? Apxw.FontUiBold : Apxw.FontUi, r.left + W10_RAIL + 4, cy + 5, k == RB_USER ? SmUserName() : labels[k], ink);
    }
}

static BOOLEAN W10Click(RECT m, int Id)
{
    W10Build(m);
    if (Id >= W10_TILES) {
        int g = (Id - W10_TILES) / 10, i = (Id - W10_TILES) % 10;
        if (g < 2 && i < W10TileCount[g]) LaunchIndex(W10Tiles[g][i]);
        return TRUE;
    }
    if (Id >= W10_ROWS) {
        int i = Id - W10_ROWS;
        if (i >= AlCount) return TRUE;
        if (Al[i].Kind == AL_FOLDER) { AlOpen[Al[i].Index] = !AlOpen[Al[i].Index]; ShInvalidateStartMenu(); }
        else if (Al[i].Kind == AL_PROGRAM) LaunchIndex(Al[i].Index);
        return TRUE;
    }
    if (Id >= W10_RAILBTN) {
        int k = Id - W10_RAILBTN;
        RECT r = W10RailButton(m, k);
        switch (k) {
        case RB_MENU: W10Wide = !W10Wide; ShInvalidateStartMenu(); break;
        case RB_USER: {
            static SH_MENU_ITEM items[4];
            BOOLEAN acc = ShAccountsAvailable();
            items[0] = (SH_MENU_ITEM){ "Change account settings", SM_CMD_ACCOUNT };
            items[1] = (SH_MENU_ITEM){ "Lock", SM_CMD_LOCK, !acc };
            items[2] = (SH_MENU_ITEM){ "Sign out", SM_CMD_LOGOFF, !acc };
            items[3] = (SH_MENU_ITEM){ "Switch user", SM_CMD_SWITCH, !acc };
            ShShowPopupMenu(NULL, items, 4, r.left + 8, r.top - 4 * 26);
            break;
        }
        case RB_DOCS: ShCloseStartMenu(); SmOpenUserFolder(L"Documents"); break;
        case RB_PICS: ShCloseStartMenu(); SmOpenUserFolder(L"Pictures"); break;
        case RB_SETTINGS: ShCloseStartMenu(); ShLaunchProgram(ShFindProgram("control.exe")); break;
        case RB_POWER: SmPowerMenu(r.left + 8, r.top - 6 * 26); break;
        }
        return TRUE;
    }
    if (Id == SM_PAGEUP || Id == SM_PAGEDOWN) {
        W10Scroll.Top += (Id == SM_PAGEUP ? -1 : 1) * (W10Scroll.View - 40);
        ScrollClamp(&W10Scroll);
        ShInvalidateStartMenu();
        return TRUE;
    }
    return Id == SM_THUMB;
}

static BOOLEAN ListKey(RECT m, PKEY_EVENT k, SH_EDIT *E, int *Sel, SCROLLER *S, RECT (*RowRect)(RECT, int), RECT List, BOOLEAN (*Activate)(int))
{
    if (k->Code == 0x01 && !k->E0) {
        if (E->Len) { ShEditSet(E, "", FALSE); *Sel = -1; S->Top = 0; ShInvalidateStartMenu(); return TRUE; }
        return FALSE;
    }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        int dir = k->Code == 0x48 ? -1 : 1, i = *Sel;
        for (int t = 0; t < AlCount; t++) {
            i = i < 0 ? (dir > 0 ? 0 : AlCount - 1) : (i + dir + AlCount) % AlCount;
            if (Al[i].Kind == AL_PROGRAM || Al[i].Kind == AL_FOLDER) break;
        }
        *Sel = i;
        RECT r = RowRect(m, i);                                  /* keep it in view */
        if (r.top < List.top) S->Top -= List.top - r.top;
        else if (r.bottom > List.bottom) S->Top += r.bottom - List.bottom;
        ScrollClamp(S);
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->Code == 0x1C) {
        if ((*Sel < 0 || *Sel >= AlCount) && E->Len)
            for (int i = 0; i < AlCount; i++) if (Al[i].Kind == AL_PROGRAM) { *Sel = i; break; }
        if (*Sel >= 0 && *Sel < AlCount && Activate(*Sel)) return TRUE;
        RunSearchText(E);
        return TRUE;
    }
    if (SearchKey(E, k)) {
        S->Top = 0;
        *Sel = -1;
        ShInvalidateStartMenu();
        return TRUE;
    }
    return FALSE;
}

static BOOLEAN W10ActivateRow(int i)
{
    if (Al[i].Kind == AL_FOLDER) { AlOpen[Al[i].Index] = !AlOpen[Al[i].Index]; ShInvalidateStartMenu(); return TRUE; }
    if (Al[i].Kind == AL_PROGRAM) { LaunchIndex(Al[i].Index); return TRUE; }
    return FALSE;
}

static BOOLEAN W10Key(RECT m, PKEY_EVENT k)
{
    W10Build(m);
    BOOLEAN had = W10Search.Len != 0;
    BOOLEAN r = ListKey(m, k, &W10Search, &W10Sel, &W10Scroll, W10RowRect, W10ListRect(m), W10ActivateRow);
    if (had != (W10Search.Len != 0)) ShInvalidateStartMenu();
    return r;
}

static VOID W10Context(RECT m, int Id, LONG x, LONG y)
{
    W10Build(m);
    if (Id >= W10_TILES) {
        int g = (Id - W10_TILES) / 10, i = (Id - W10_TILES) % 10;
        if (g < 2 && i < W10TileCount[g]) SmProgramMenu(W10Tiles[g][i], x, y);
    } else if (Id >= W10_ROWS && Id - W10_ROWS < AlCount && Al[Id - W10_ROWS].Kind == AL_PROGRAM) SmProgramMenu(Al[Id - W10_ROWS].Index, x, y);
}

static VOID W10Wheel(RECT m, LONG Delta)
{
    W10Build(m);
    LONG old = W10Scroll.Top;
    W10Scroll.Top -= Delta / 120 * W10_ROW * 3;
    ScrollClamp(&W10Scroll);
    if (W10Scroll.Top != old) ShInvalidateStartMenu();
}

static VOID W10ThumbDown(RECT m, LONG y) { W10Build(m); W10Scroll.Grab = y - ScrollThumb(&W10Scroll, W10Track(m)).top; }
static VOID W10ThumbDrag(RECT m, LONG y)
{
    W10Build(m);
    LONG old = W10Scroll.Top;
    ScrollDrag(&W10Scroll, W10Track(m), y);
    if (old != W10Scroll.Top) ShInvalidateStartMenu();
}

const SM_LAYOUT SmWin10Layout = { W10W, W10H, W10Opened, W10Paint, W10HitTest, W10Invalidate, W10Click, W10Key, W10Context, W10Wheel,
                                  W10ThumbDown, W10ThumbDrag };

/* ================================================================ Windows 11 (Fluent) */
#define W11_W       600
#define W11_H       640
#define W11_COLS    6
#define W11_CELLW   88
#define W11_CELLH   80
#define W11_FOOT    64

enum { W11_SEARCH = 3000, W11_ALLAPPS, W11_BACK, W11_USER, W11_POWER, W11_PINNED = 3100, W11_RECOMMENDED = 3200, W11_ROWS = 3300 };

static SH_EDIT W11Search;
static BOOLEAN W11All;                 /* "All apps" instead of Pinned and Recommended */
static SCROLLER W11Scroll;
static int W11Sel = -1;
static int W11Pins[18], W11PinCount;
static SHORT W11Rec[6];
static int W11RecCount;

static BOOLEAN W11Dark(VOID) { return ShDark; }
static ULONG W11Ink(VOID) { return W11Dark() ? RGB(255, 255, 255) : RGB(26, 26, 26); }
static ULONG W11Dim(VOID) { return W11Dark() ? RGB(170, 170, 170) : RGB(96, 96, 96); }
static ULONG W11Hot(VOID) { return W11Dark() ? ARGB(26, 255, 255, 255) : ARGB(170, 255, 255, 255); }

static const PCSTR W11PinExes[] = { "iexplore.exe", "explorer.exe", "notepad.exe", "mspaint.exe", "photos.exe", "wmplayer.exe",
                                    "control.exe", "taskmgr.exe", "cmd.exe", "sol.exe", "winmine.exe", "pinball.exe",
                                    "ehshell.exe", "msinfo32.exe", "apexsec.exe", "eventvwr.exe", "setup.exe", "garbage" };

static VOID W11BuildPins(VOID)
{
    W11PinCount = 0;
    for (ULONG i = 0; i < ARRAYSIZE(W11PinExes) && W11PinCount < 18; i++) {
        const SH_PROGRAM *p = ShFindProgram(W11PinExes[i]);
        if (p && ShProgramAvailable(p)) {
            BOOLEAN dup = FALSE;
            for (int k = 0; k < W11PinCount; k++) if (W11Pins[k] == (int)(p - ShPrograms)) dup = TRUE;
            if (!dup) W11Pins[W11PinCount++] = (int)(p - ShPrograms);
        }
    }
    W11RecCount = SmRecent(W11Rec, 6);
}

static RECT W11SearchRect(RECT m) { return MakeRect(m.left + 32, m.top + 28, m.right - m.left - 64, 36); }
static RECT W11HeadButton(RECT m) { return MakeRect(m.right - 32 - 92, m.top + 84, 92, 26); }
static RECT W11PinRect(RECT m, int i)
{
    LONG x0 = m.left + (m.right - m.left - W11_COLS * W11_CELLW) / 2;
    return MakeRect(x0 + (i % W11_COLS) * W11_CELLW, m.top + 120 + (i / W11_COLS) * W11_CELLH, W11_CELLW - 4, W11_CELLH - 4);
}
static RECT W11RecRect(RECT m, int i)
{
    LONG w = (m.right - m.left - 64) / 2;
    return MakeRect(m.left + 32 + (i % 2) * w, m.top + 120 + 3 * W11_CELLH + 48 + (i / 2) * 52, w - 8, 48);
}
static RECT W11Foot(RECT m) { return MakeRect(m.left, m.bottom - W11_FOOT, m.right - m.left, W11_FOOT); }
static RECT W11UserRect(RECT m) { RECT f = W11Foot(m); return MakeRect(f.left + 40, f.top + 12, 200, 40); }
static RECT W11PowerRect(RECT m) { RECT f = W11Foot(m); return MakeRect(f.right - 40 - 40, f.top + 12, 40, 40); }
static BOOLEAN W11Listing(VOID) { return W11All || W11Search.Len; }
static RECT W11ListRect(RECT m) { return (RECT){ m.left + 24, m.top + (W11Search.Len ? 80 : 120), m.right - 24, m.bottom - W11_FOOT - 8 }; }
static RECT W11Track(RECT m) { RECT l = W11ListRect(m); return MakeRect(l.right - 4, l.top + 2, 4, l.bottom - l.top - 4); }
static LONG W11RowHeight(int i) { return Al[i].Kind == AL_HEADER || Al[i].Kind == AL_SECTION ? 36 : 42; }
static RECT W11RowRect(RECT m, int i)
{
    RECT l = W11ListRect(m);
    LONG y = l.top - W11Scroll.Top;
    for (int k = 0; k < i; k++) y += W11RowHeight(k);
    return MakeRect(l.left + 8, y, l.right - l.left - 24, W11RowHeight(i));
}

static VOID W11Build(RECT m)
{
    W11BuildPins();
    if (W11Listing()) {
        BuildAppList(W11Search.Text, 0);
        RECT l = W11ListRect(m);
        W11Scroll.View = l.bottom - l.top;
        W11Scroll.Total = 0;
        for (int i = 0; i < AlCount; i++) W11Scroll.Total += W11RowHeight(i);
        ScrollClamp(&W11Scroll);
    }
}

static LONG W11W(VOID) { return W11_W; }
static LONG W11H(VOID) { return MIN(W11_H, (LONG)Apxw.Height - 70); }

static VOID W11Opened(VOID)
{
    ShEditSet(&W11Search, "", FALSE);
    W11All = FALSE;
    W11Scroll.Top = 0;
    W11Sel = -1;
}

static int W11HitTest(RECT m, LONG x, LONG y)
{
    W11Build(m);
    RECT r = W11SearchRect(m);
    if (PtInRect(&r, x, y)) return W11_SEARCH;
    r = W11UserRect(m); if (PtInRect(&r, x, y)) return W11_USER;
    r = W11PowerRect(m); if (PtInRect(&r, x, y)) return W11_POWER;
    if (!W11Search.Len) { r = W11HeadButton(m); if (PtInRect(&r, x, y)) return W11All ? W11_BACK : W11_ALLAPPS; }
    if (W11Listing()) {
        if (ScrollNeeded(&W11Scroll)) {
            RECT t = W11Track(m), th = ScrollThumb(&W11Scroll, t);
            t.left -= 6; t.right += 2;
            if (PtInRect(&t, x, y)) return y < th.top ? SM_PAGEUP : y >= th.bottom ? SM_PAGEDOWN : SM_THUMB;
        }
        RECT l = W11ListRect(m);
        if (PtInRect(&l, x, y))
            for (int i = 0; i < AlCount; i++) {
                RECT rr = W11RowRect(m, i);
                if (PtInRect(&rr, x, y)) return Al[i].Kind == AL_PROGRAM || Al[i].Kind == AL_FOLDER ? W11_ROWS + i : 0;
            }
        return 0;
    }
    for (int i = 0; i < W11PinCount; i++) { r = W11PinRect(m, i); if (r.bottom <= W11Foot(m).top - 4 && PtInRect(&r, x, y)) return W11_PINNED + i; }
    for (int i = 0; i < W11RecCount; i++) { r = W11RecRect(m, i); if (r.bottom <= W11Foot(m).top - 4 && PtInRect(&r, x, y)) return W11_RECOMMENDED + i; }
    return 0;
}

static VOID W11Invalidate(RECT m, int Id) { UNREFERENCED_PARAMETER(Id); ShInvalidate(InflateRectR(m, 12)); }

static VOID W11Pill(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Back, BOOLEAN Hot)
{
    ULONG f = W11Dark() ? ARGB(Hot ? 40 : 22, 255, 255, 255) : ARGB(Hot ? 255 : 200, 255, 255, 255);
    GdiRoundRect(s, r, 5, f, f);
    GdiRoundFrame(s, r, 5, W11Dark() ? ARGB(40, 255, 255, 255) : ARGB(30, 0, 0, 0));
    LONG tw = FontMeasure(Apxw.FontUi, Text), x = r.left + (r.right - r.left - tw - 14) / 2;
    if (Back) GlyphChevron(s, x + 2, r.top + 9, CH_LEFT, W11Ink());
    FontDraw(s, Apxw.FontUi, Back ? x + 12 : x, r.top + 18, Text, W11Ink());
    if (!Back) GlyphChevron(s, x + tw + 8, r.top + 9, CH_RIGHT, W11Ink());
}

static VOID W11Paint(PSURFACE s, RECT m, int Hot, int Pressed)
{
    UNREFERENCED_PARAMETER(Pressed);
    W11Build(m);
    ULONG ink = W11Ink(), dim = W11Dim();
    /* mica: rounded, the wallpaper faintly through it, a soft shadow */
    for (LONG i = 12; i >= 1; i--)
        GdiRoundRect(s, (RECT){ m.left - i, m.top - i + 4, m.right + i, m.bottom + i + 4 }, 8 + i, ARGB(5, 0, 0, 0), ARGB(7, 0, 0, 0));
    GdiGlass(s, Apxw.WallBlur, m, 8, ShColors.MenuGlass, 120);
    GdiRoundRect(s, m, 8, W11Dark() ? ARGB(232, 36, 36, 38) : ARGB(232, 242, 243, 246), W11Dark() ? ARGB(240, 32, 32, 34) : ARGB(240, 238, 239, 243));
    GdiRoundFrame(s, m, 8, W11Dark() ? RGB(68, 68, 70) : RGB(206, 206, 210));

    /* the search box: a rounded field with a magnifier */
    RECT sr = W11SearchRect(m);
    ULONG sf = W11Dark() ? RGB(44, 44, 46) : RGB(251, 251, 252);
    GdiRoundRect(s, sr, 18, sf, sf);
    GdiRoundFrame(s, sr, 18, W11Dark() ? RGB(70, 70, 72) : RGB(214, 214, 218));
    if (W11Search.Len) GdiFillRect(s, MakeRect(sr.left + 18, sr.bottom - 2, sr.right - sr.left - 36, 2), ShColors.Accent | 0xFF000000);
    GlyphSearch(s, sr.left + 16, sr.top + 11, dim);
    if (W11Search.Len) FontDrawFit(s, Apxw.FontUi, sr.left + 42, sr.top + 23, W11Search.Text, ink, sr.right - sr.left - 60);
    else FontDraw(s, Apxw.FontUi, sr.left + 42, sr.top + 23, "Search for apps, settings, and documents", dim);

    if (W11Listing()) {
        if (!W11Search.Len) {
            FontDraw(s, Apxw.FontUiBold, m.left + 40, m.top + 103, "All apps", ink);
            W11Pill(s, W11HeadButton(m), "Back", TRUE, Hot == W11_BACK);
        }
        RECT l = W11ListRect(m), clip = s->Clip, lc;
        if (IntersectRect(&lc, &clip, &l)) {
            GdiSetClip(s, &lc);
            for (int i = 0; i < AlCount; i++) {
                RECT r = W11RowRect(m, i);
                if (r.bottom < l.top || r.top > l.bottom) continue;
                const AL_ENTRY *e = &Al[i];
                BOOLEAN hot = Hot == W11_ROWS + i || W11Sel == i;
                if (e->Kind == AL_HEADER) { CHAR t[2] = { e->Letter, 0 }; FontDraw(s, Apxw.FontUiBold, r.left + 12, r.top + 24, t, ink); continue; }
                if (e->Kind == AL_SECTION) { FontDraw(s, Apxw.FontUiBold, r.left + 12, r.top + 24, SectionName(e->Index), ink); continue; }
                if (e->Kind == AL_EMPTY) { FontDraw(s, Apxw.FontUi, r.left + 12, r.top + 24, "No results found.", dim); continue; }
                if (hot) GdiRoundRect(s, r, 4, W11Hot(), W11Hot());
                LONG x = r.left + 10 + e->Indent * 24;
                if (e->Kind == AL_FOLDER) {
                    GdiDrawImageScaled(s, ShIcons.Folder, MakeRect(x, r.top + 9, 24, 24), 255);
                    FontDrawFit(s, Apxw.FontUi, x + 38, r.top + 26, FolderName(e->Index), ink, r.right - x - 70);
                    GlyphChevron(s, r.right - 24, r.top + 18, AlOpen[e->Index] ? CH_UP : CH_DOWN, dim);
                    continue;
                }
                const SH_PROGRAM *p = &ShPrograms[e->Index];
                GdiDrawImageScaled(s, *p->Icon, MakeRect(x, r.top + 9, 24, 24), 255);
                FontDrawFit(s, Apxw.FontUi, x + 38, r.top + 26, p->Name, ink, r.right - x - 44);
            }
            if (ScrollNeeded(&W11Scroll)) {
                RECT th = ScrollThumb(&W11Scroll, W11Track(m));
                ULONG tc = W11Dark() ? ARGB(Hot == SM_THUMB ? 200 : 120, 255, 255, 255) : ARGB(Hot == SM_THUMB ? 150 : 90, 0, 0, 0);
                GdiRoundRect(s, th, 2, tc, tc);
            }
            GdiSetClip(s, &clip);
        }
    } else {
        /* Pinned */
        FontDraw(s, Apxw.FontUiBold, m.left + 40, m.top + 103, "Pinned", ink);
        W11Pill(s, W11HeadButton(m), "All apps", FALSE, Hot == W11_ALLAPPS);
        LONG room = W11Foot(m).top - 4;            /* a short screen (display scaling): what fits */
        for (int i = 0; i < W11PinCount; i++) {
            RECT r = W11PinRect(m, i);
            if (r.bottom > room) break;
            const SH_PROGRAM *p = &ShPrograms[W11Pins[i]];
            if (Hot == W11_PINNED + i) GdiRoundRect(s, r, 4, W11Hot(), W11Hot());
            GdiDrawImageScaled(s, *p->Icon, MakeRect(r.left + (r.right - r.left - 32) / 2, r.top + 10, 32, 32), 255);
            LONG tw = MIN(FontMeasure(Apxw.FontSmall, p->Name), r.right - r.left - 6);
            FontDrawFit(s, Apxw.FontSmall, r.left + (r.right - r.left - tw) / 2, r.top + 60, p->Name, ink, r.right - r.left - 6);
        }
        /* Recommended */
        RECT r0 = W11RecRect(m, 0);
        if (r0.bottom <= room) FontDraw(s, Apxw.FontUiBold, m.left + 40, r0.top - 14, "Recommended", ink);
        for (int i = 0; i < W11RecCount; i++) {
            RECT r = W11RecRect(m, i);
            if (r.bottom > room) break;
            const SH_PROGRAM *p = &ShPrograms[W11Rec[i]];
            if (Hot == W11_RECOMMENDED + i) GdiRoundRect(s, r, 4, W11Hot(), W11Hot());
            GdiDrawImageScaled(s, *p->Icon, MakeRect(r.left + 10, r.top + 8, 32, 32), 255);
            FontDrawFit(s, Apxw.FontUi, r.left + 54, r.top + 21, p->Name, ink, r.right - r.left - 60);
            FontDrawFit(s, Apxw.FontSmall, r.left + 54, r.top + 38, ShProgramUses[W11Rec[i]] ? "Recently used" : p->Description, dim, r.right - r.left - 60);
        }
    }

    /* the bottom: you, and the power button */
    RECT f = W11Foot(m);
    GdiFillRect(s, MakeRect(f.left + 1, f.top, f.right - f.left - 2, 1), W11Dark() ? ARGB(40, 255, 255, 255) : ARGB(26, 0, 0, 0));
    GdiRoundRect(s, MakeRect(f.left + 1, f.top + 1, f.right - f.left - 2, f.bottom - f.top - 2), 7,
                 W11Dark() ? ARGB(40, 0, 0, 0) : ARGB(12, 0, 0, 0), W11Dark() ? ARGB(50, 0, 0, 0) : ARGB(16, 0, 0, 0));
    RECT u = W11UserRect(m), pw = W11PowerRect(m);
    if (Hot == W11_USER) GdiRoundRect(s, u, 4, W11Hot(), W11Hot());
    if (Hot == W11_POWER) GdiRoundRect(s, pw, 4, W11Hot(), W11Hot());
    UserPicture(s, MakeRect(u.left + 8, u.top + 6, 28, 28));
    FontDrawFit(s, Apxw.FontUi, u.left + 46, u.top + 25, SmUserName(), ink, u.right - u.left - 50);
    GlyphPower(s, (pw.left + pw.right) / 2, (pw.top + pw.bottom) / 2 + 1, ink);
}

static BOOLEAN W11ActivateRow(int i)
{
    if (Al[i].Kind == AL_FOLDER) { AlOpen[Al[i].Index] = !AlOpen[Al[i].Index]; ShInvalidateStartMenu(); return TRUE; }
    if (Al[i].Kind == AL_PROGRAM) { LaunchIndex(Al[i].Index); return TRUE; }
    return FALSE;
}

static BOOLEAN W11Click(RECT m, int Id)
{
    W11Build(m);
    if (Id >= W11_ROWS) { if (Id - W11_ROWS < AlCount) W11ActivateRow(Id - W11_ROWS); return TRUE; }
    if (Id >= W11_RECOMMENDED) { if (Id - W11_RECOMMENDED < W11RecCount) LaunchIndex(W11Rec[Id - W11_RECOMMENDED]); return TRUE; }
    if (Id >= W11_PINNED) { if (Id - W11_PINNED < W11PinCount) LaunchIndex(W11Pins[Id - W11_PINNED]); return TRUE; }
    switch (Id) {
    case W11_ALLAPPS: W11All = TRUE; W11Scroll.Top = 0; W11Sel = -1; ShInvalidateStartMenu(); return TRUE;
    case W11_BACK: W11All = FALSE; W11Sel = -1; ShInvalidateStartMenu(); return TRUE;
    case W11_SEARCH: ShEditClick(&W11Search, W11SearchRect(m), ShMouseX); ShInvalidateStartMenu(); return TRUE;
    case W11_USER: {
        static SH_MENU_ITEM items[4];
        BOOLEAN acc = ShAccountsAvailable();
        RECT u = W11UserRect(m);
        items[0] = (SH_MENU_ITEM){ "Change account settings", SM_CMD_ACCOUNT };
        items[1] = (SH_MENU_ITEM){ "Lock", SM_CMD_LOCK, !acc };
        items[2] = (SH_MENU_ITEM){ "Sign out", SM_CMD_LOGOFF, !acc };
        items[3] = (SH_MENU_ITEM){ "Switch user", SM_CMD_SWITCH, !acc };
        ShShowPopupMenu(NULL, items, 4, u.left, u.top - 4 * 26 - 8);
        return TRUE;
    }
    case W11_POWER: { RECT p = W11PowerRect(m); SmPowerMenu(p.left - 120, p.top - 6 * 26 - 8); return TRUE; }
    case SM_PAGEUP: case SM_PAGEDOWN:
        W11Scroll.Top += (Id == SM_PAGEUP ? -1 : 1) * (W11Scroll.View - 40);
        ScrollClamp(&W11Scroll);
        ShInvalidateStartMenu();
        return TRUE;
    }
    return Id == SM_THUMB;
}

static BOOLEAN W11Key(RECT m, PKEY_EVENT k)
{
    W11Build(m);
    if (k->Code == 0x01 && !k->E0 && !W11Search.Len && W11All) { W11All = FALSE; ShInvalidateStartMenu(); return TRUE; }
    if (!W11Listing() && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { W11All = TRUE; ShInvalidateStartMenu(); W11Build(m); }
    return ListKey(m, k, &W11Search, &W11Sel, &W11Scroll, W11RowRect, W11ListRect(m), W11ActivateRow);
}

static VOID W11Context(RECT m, int Id, LONG x, LONG y)
{
    W11Build(m);
    if (Id >= W11_ROWS) { if (Id - W11_ROWS < AlCount && Al[Id - W11_ROWS].Kind == AL_PROGRAM) SmProgramMenu(Al[Id - W11_ROWS].Index, x, y); }
    else if (Id >= W11_RECOMMENDED) { if (Id - W11_RECOMMENDED < W11RecCount) SmProgramMenu(W11Rec[Id - W11_RECOMMENDED], x, y); }
    else if (Id >= W11_PINNED && Id - W11_PINNED < W11PinCount) SmProgramMenu(W11Pins[Id - W11_PINNED], x, y);
}

static VOID W11Wheel(RECT m, LONG Delta)
{
    W11Build(m);
    if (!W11Listing()) return;
    LONG old = W11Scroll.Top;
    W11Scroll.Top -= Delta / 120 * 42 * 3;
    ScrollClamp(&W11Scroll);
    if (old != W11Scroll.Top) ShInvalidateStartMenu();
}

static VOID W11ThumbDown(RECT m, LONG y) { W11Build(m); W11Scroll.Grab = y - ScrollThumb(&W11Scroll, W11Track(m)).top; }
static VOID W11ThumbDrag(RECT m, LONG y)
{
    W11Build(m);
    LONG old = W11Scroll.Top;
    ScrollDrag(&W11Scroll, W11Track(m), y);
    if (old != W11Scroll.Top) ShInvalidateStartMenu();
}

const SM_LAYOUT SmWin11Layout = { W11W, W11H, W11Opened, W11Paint, W11HitTest, W11Invalidate, W11Click, W11Key, W11Context, W11Wheel,
                                  W11ThumbDown, W11ThumbDrag };

/* ================================================================ Windows 8's Start screen (Metro Light and Dark)
 *
 * The whole screen, over the taskbar: "Start" and your name along the top, tiles in groups that
 * scroll sideways, and the arrow in the corner for every app (Apps, by name). Metro 2015 keeps
 * Windows 10's menu.
 *   Tiles come in four sizes - small, medium, wide and large - and pack into columns the way
 *   Windows 8.1's did: drag one and the others make room; drop it in the gap between two groups
 *   (or past the last) and it starts a group of its own. Right-click resizes or unpins it. The
 *   Desktop tile shows the wallpaper; Date and Time is a live tile with the time, turning over to
 *   the date. Apps' right-click menu pins to Start. Typing searches, as Windows 8's did.
 *   Animations: the tiles sweep in from the right as it opens, column by column; tiles glide to
 *   their new places; Apps slides up from below; scrolling eases; a pressed tile sinks.
 *   The tiles are kept in [StartMenu] as Tiles=n and Tile.1=explorer.exe,1,0 (size, group).
 */
#define W8_MAXTILES 48
#define W8_MAXAPPS  160
#define W8_GROUPS   16
#define W8_DESKTOP  (-1)                /* the Desktop tile's "program" */
#define W8_GROW     (-0x7FFF0000)       /* a tile just pinned: grows from its middle */

enum { TS_SMALL, TS_MEDIUM, TS_WIDE, TS_LARGE };
static const UCHAR W8SizeW[4] = { 1, 2, 4, 4 }, W8SizeH[4] = { 1, 2, 2, 4 };
static const PCSTR W8SizeName[4] = { "Small", "Medium", "Wide", "Large" };

enum { W8_TILE = 4000, W8_USER = 4100, W8_POWER, W8_FIND, W8_ARROW, W8_HBAR, W8_SEARCHBOX, W8_BACK, W8_APP = 4200 };
enum { W8C_OPEN, W8C_RUNAS, W8C_STARTPIN, W8C_STARTUNPIN, W8C_TBPIN, W8C_TBUNPIN, W8C_SHORTCUT, W8C_SIZE = 8, W8C_PERSONALIZE = 12 };   /* + SM_CMD_W8 */

typedef struct {
    SHORT Prog;                         /* ShPrograms index, or W8_DESKTOP */
    UCHAR Size, Group;
    SHORT Col, Row;                     /* where it packed, in small-tile units within its group */
    LONG X, Y;                          /* there in pixels: x across the content, y down the screen */
    LONG Ax, Ay, Aw, Ah;                /* where it's shown, gliding toward that (1/16 px) */
} W8_TILE_T;

static W8_TILE_T W8T[W8_MAXTILES];
static int W8Count;
static BOOLEAN W8Ready;                 /* the tiles were made (from the settings, or the first ones) */
static BOOLEAN W8Custom;                /* changed by the user: saved */
static BOOLEAN W8Placed;                /* the shown places start at the targets */

/* [StartMenu] Tiles: kept by name until the programs are there to match them */
typedef struct { CHAR Exe[48]; UCHAR Size, Group; } W8_SAVED;
static W8_SAVED W8Saved[W8_MAXTILES];
static int W8SavedCount = -1;           /* -1: nothing saved, so the first tiles */

/* the grid, from the screen's size */
static LONG W8U, W8Gap = 8, W8GroupGap = 64, W8Rows, W8Left, W8Top, W8ScreenW, W8ScreenH;
static LONG W8GroupX[W8_GROUPS], W8GroupW[W8_GROUPS];
static int W8NumGroups;
static LONG W8ContentW;

/* motion */
static ULONGLONG W8OpenedAt, W8LastTick;
static LONG W8ScrollTo, W8ScrollAt16;   /* the Start view's scroll: wanted, and shown (1/16 px) */
static LONG W8AppsScrollTo, W8AppsScrollAt16;
static BOOLEAN W8AppsOn;                /* Apps, or the tiles */
static ULONGLONG W8AppsSince;           /* when it last changed */
static LONG W8AppsFrom;                 /* the slide's position then, 0..256 */
static int W8Sel = -1, W8AppSel = -1;
static SH_EDIT W8Search;

/* dragging a tile, or the scroll bar */
static int W8DragTile = -1;             /* pressed on: a tile's index */
static BOOLEAN W8Dragging, W8DragBar;
static LONG W8DragX, W8DragY, W8GrabX, W8GrabY, W8BarGrab;
static SHORT W8LastSwap = -2;           /* the tile last swapped with (by program) */
static int W8NewGroupAt = -1;           /* dropping here starts a group before this one */

/* the live Date and Time tile */
static ULONGLONG W8LiveAt;
static int W8LiveFace;
static USHORT W8LiveMinute = 0xFFFF;

/* the menus' program and tile */
static int W8MenuProg = -2, W8MenuTile = -1;

/* the Apps view */
enum { WA_HEADER, WA_PROGRAM, WA_SECTION, WA_EMPTY };
typedef struct { UCHAR Kind; SHORT Index; CHAR Letter; SHORT Col, Row; } W8_APP_T;
static W8_APP_T W8A[W8_MAXAPPS];
static int W8ACount, W8ACols, W8ARows;
#define W8_APPW   272
#define W8_APPH   52

/* ---------------------------------------------------------------- colours */
static ULONG Mix(ULONG a, ULONG b, ULONG t)            /* t 0..256: a to b */
{
    ULONG r = (GetR(a) * (256 - t) + GetR(b) * t) >> 8, g = (GetG(a) * (256 - t) + GetG(b) * t) >> 8,
          bl = (GetB(a) * (256 - t) + GetB(b) * t) >> 8;
    return RGB(r, g, bl);
}
static ULONG W8Accent(VOID) { return ShColors.Accent | 0xFF000000; }
/* the background: the theme's (a deep or a pale shade of the accent), or your own from Window Color */
static ULONG W8Back(VOID)
{
    if (ShAppearance.StartCustom) return ShAppearance.StartColor | 0xFF000000;
    return ShDark ? Mix(W8Accent(), RGB(12, 10, 16), 200) : Mix(W8Accent(), RGB(255, 255, 255), 214);
}
static BOOLEAN W8DarkBack(VOID)                         /* white writing on it */
{
    ULONG b = W8Back();
    return (GetR(b) * 30 + GetG(b) * 59 + GetB(b) * 11) / 100 < 150;
}
static ULONG W8Ink(VOID) { return W8DarkBack() ? RGB(255, 255, 255) : RGB(24, 24, 28); }
static ULONG W8Dim(VOID) { return W8DarkBack() ? RGB(180, 180, 188) : RGB(84, 84, 92); }
static ULONG W8Hover(VOID) { return W8DarkBack() ? ARGB(36, 255, 255, 255) : ARGB(26, 0, 0, 0); }

/* each program keeps a colour of its own, the way Windows 8's tiles had theirs */
static ULONG W8TileColor(int Prog)
{
    static const ULONG pal[] = { RGB(0, 138, 0), RGB(0, 130, 153), RGB(30, 90, 190), RGB(88, 52, 176), RGB(170, 28, 66),
                                 RGB(214, 76, 36), RGB(0, 112, 192), RGB(140, 92, 40), RGB(0, 120, 100), RGB(180, 50, 150),
                                 RGB(50, 110, 60), RGB(200, 112, 0) };
    if (Prog < 0 || (ULONG)Prog >= ShProgramCount || ShAppearance.StartTilesAccent) return W8Accent();
    ULONG h = 5381;
    for (PCSTR q = ShPrograms[Prog].Exe; *q; q++) h = h * 33 + (UCHAR)(*q | 0x20);
    return pal[h % ARRAYSIZE(pal)];
}

/* 0..256 eased: quick, then settling */
static LONG EaseOut(LONG t) { t = CLAMP(t, 0, 256); LONG u = 256 - t; return 256 - u * u / 256 * u / 256; }
static LONG EaseInOut(LONG t)
{
    t = CLAMP(t, 0, 256);
    return t < 128 ? 2 * t * t / 256 : 256 - 2 * (256 - t) * (256 - t) / 256;
}

/* ---------------------------------------------------------------- the tiles */
static PCSTR W8TileExe(const W8_TILE_T *t) { return t->Prog == W8_DESKTOP ? "*desktop" : ShPrograms[t->Prog].Exe; }

static int W8FindTile(int Prog)
{
    for (int i = 0; i < W8Count; i++) if (W8T[i].Prog == Prog) return i;
    return -1;
}

static BOOLEAN W8AddTile(int Prog, UCHAR Size, UCHAR Group)
{
    if (W8Count >= W8_MAXTILES || W8FindTile(Prog) >= 0) return FALSE;
    if (Prog != W8_DESKTOP && (Prog < 0 || (ULONG)Prog >= ShProgramCount || !ShProgramAvailable(&ShPrograms[Prog]))) return FALSE;
    W8T[W8Count++] = (W8_TILE_T){ .Prog = (SHORT)Prog, .Size = (UCHAR)MIN(Size, TS_LARGE), .Group = (UCHAR)MIN(Group, W8_GROUPS - 1) };
    return TRUE;
}

static int W8ProgByExe(PCSTR Exe)
{
    if (!_stricmp(Exe, "*desktop")) return W8_DESKTOP;
    const SH_PROGRAM *p = ShFindProgram(Exe);
    return p ? (int)(p - ShPrograms) : -2;
}

/* groups numbered 0, 1, 2 ... in order, none empty */
static VOID W8Normalize(VOID)
{
    int map[W8_GROUPS], n = 0;
    BOOLEAN used[W8_GROUPS] = { 0 };
    for (int i = 0; i < W8Count; i++) used[W8T[i].Group] = TRUE;
    for (int g = 0; g < W8_GROUPS; g++) map[g] = used[g] ? n++ : 0;
    for (int i = 0; i < W8Count; i++) W8T[i].Group = (UCHAR)map[W8T[i].Group];
}

static VOID W8EnsureTiles(VOID)
{
    if (W8Ready) return;
    W8Ready = TRUE;
    W8Count = 0;
    if (W8SavedCount >= 0) {
        for (int i = 0; i < W8SavedCount; i++) {
            int p = W8ProgByExe(W8Saved[i].Exe);
            if (p != -2) W8AddTile(p, W8Saved[i].Size, W8Saved[i].Group);
        }
        W8Custom = TRUE;
    } else {
        /* the first ones: everyday things, then entertainment */
        static const struct { PCSTR Exe; UCHAR Size, Group; } first[] = {
            { "*desktop", TS_WIDE, 0 }, { "explorer.exe", TS_MEDIUM, 0 }, { "iexplore.exe", TS_MEDIUM, 0 },
            { "timedate.cpl", TS_WIDE, 0 }, { "mspaint.exe", TS_MEDIUM, 0 }, { "notepad.exe", TS_SMALL, 0 },
            { "cmd.exe", TS_SMALL, 0 }, { "control.exe", TS_SMALL, 0 }, { "taskmgr.exe", TS_SMALL, 0 },
            { "photos.exe", TS_WIDE, 1 }, { "wmplayer.exe", TS_MEDIUM, 1 }, { "ehshell.exe", TS_MEDIUM, 1 },
            { "sol.exe", TS_MEDIUM, 1 }, { "winmine.exe", TS_SMALL, 1 }, { "pinball.exe", TS_SMALL, 1 },
            { "apexzip.exe", TS_SMALL, 1 }, { "msinfo32.exe", TS_SMALL, 1 },
        };
        for (int i = 0; i < (int)ARRAYSIZE(first); i++) {
            int p = W8ProgByExe(first[i].Exe);
            if (p != -2) W8AddTile(p, first[i].Size, first[i].Group);
        }
        /* and the programs you've installed, small, in a group of their own */
        for (ULONG i = 0; i < ShProgramCount; i++)
            if (ShPrograms[i].Category == PC_INSTALLED && ShProgramAvailable(&ShPrograms[i])) W8AddTile((int)i, TS_MEDIUM, 2);
    }
    W8Normalize();
}

/* [StartMenu] Tiles=n, Tile.1=explorer.exe,1,0 */
BOOLEAN SmWin8Setting(PCSTR Key, PCSTR Value)
{
    if (!_stricmp(Key, "Tiles")) {
        ULONG v = 0;
        for (PCSTR q = Value; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
        W8SavedCount = (int)MIN(v, W8_MAXTILES);
        for (int i = 0; i < W8SavedCount; i++) W8Saved[i].Exe[0] = 0;
        W8Ready = FALSE;
        return TRUE;
    }
    if (_strnicmp(Key, "Tile.", 5)) return FALSE;
    ULONG n = 0;
    for (PCSTR q = Key + 5; *q >= '0' && *q <= '9'; q++) n = n * 10 + (*q - '0');
    if (n < 1 || n > W8_MAXTILES) return TRUE;
    W8_SAVED *t = &W8Saved[n - 1];
    ULONG k = 0;
    PCSTR q = Value;
    while (*q && *q != ',' && k < sizeof(t->Exe) - 1) t->Exe[k++] = *q++;
    t->Exe[k] = 0;
    ULONG f[2] = { TS_MEDIUM, 0 };
    for (int j = 0; j < 2 && *q == ','; j++) { q++; f[j] = 0; while (*q >= '0' && *q <= '9') f[j] = f[j] * 10 + (*q++ - '0'); }
    t->Size = (UCHAR)MIN(f[0], TS_LARGE);
    t->Group = (UCHAR)MIN(f[1], W8_GROUPS - 1);
    if ((int)n > W8SavedCount) W8SavedCount = (int)n;
    W8Ready = FALSE;
    return TRUE;
}

ULONG SmWin8WriteSettings(PCHAR Out, ULONG Size)
{
    if (!W8Custom || !W8Ready) {                /* not changed here: what was read, as it was */
        if (W8SavedCount < 0) return 0;
        int n = _snprintf(Out, Size, "Tiles=%d\r\n", W8SavedCount);
        for (int i = 0; i < W8SavedCount && n > 0 && (ULONG)n < Size; i++)
            if (W8Saved[i].Exe[0]) n += _snprintf(Out + n, Size - n, "Tile.%d=%s,%u,%u\r\n", i + 1, W8Saved[i].Exe, W8Saved[i].Size, W8Saved[i].Group);
        return n > 0 && (ULONG)n < Size ? (ULONG)n : 0;
    }
    int n = _snprintf(Out, Size, "Tiles=%d\r\n", W8Count);
    for (int i = 0; i < W8Count && n > 0 && (ULONG)n < Size; i++)
        n += _snprintf(Out + n, Size - n, "Tile.%d=%s,%u,%u\r\n", i + 1, W8TileExe(&W8T[i]), W8T[i].Size, W8T[i].Group);
    return n > 0 && (ULONG)n < Size ? (ULONG)n : 0;
}

/* changed: saved a moment later, with the rest of the settings */
static VOID W8Changed(VOID)
{
    W8Custom = TRUE;
    W8Normalize();
    ShProgramsChanged();
}

/* ---------------------------------------------------------------- the grid */
static VOID W8Metrics(RECT m)
{
    W8ScreenW = m.right - m.left;
    W8ScreenH = m.bottom - m.top;
    W8Left = W8ScreenW >= 1200 ? 116 : W8ScreenW >= 900 ? 84 : 44;
    W8Top = W8ScreenH >= 700 ? 148 : 112;
    W8Gap = 8;
    W8GroupGap = W8ScreenW >= 900 ? 72 : 48;
    LONG avail = W8ScreenH - W8Top - (W8ScreenH >= 700 ? 92 : 72);
    W8Rows = (avail + W8Gap) / (64 + W8Gap);
    W8Rows &= ~1;
    W8Rows = CLAMP(W8Rows, 4, 12);
    W8U = (avail - (W8Rows - 1) * W8Gap) / W8Rows;
    W8U = CLAMP(W8U, 36, 72);
}

static LONG W8Cell(int n) { return n * (W8U + W8Gap) - W8Gap; }     /* n units across, gaps between */

/* packs each group's tiles into columns, the way Windows 8.1 did: each in the first place it fits,
   wide and large ones (and medium) on even rows and columns */
static VOID W8Layout(RECT m)
{
    W8Metrics(m);
    W8EnsureTiles();
    W8NumGroups = 0;
    for (int i = 0; i < W8Count; i++) W8NumGroups = MAX(W8NumGroups, W8T[i].Group + 1);
    LONG x = W8Left;
    for (int g = 0; g < W8NumGroups; g++) {
        static USHORT occ[160];
        memset(occ, 0, sizeof(occ));
        int cols = 0;
        for (int i = 0; i < W8Count; i++) {
            W8_TILE_T *t = &W8T[i];
            if (t->Group != g) continue;
            int w = W8SizeW[t->Size], h = W8SizeH[t->Size], a = w >= 2 ? 2 : 1;
            USHORT mask = (USHORT)((1u << h) - 1);
            int pc = 0, pr = 0;
            BOOLEAN done = FALSE;
            for (int c = 0; c + w <= 160 && !done; c += a)
                for (int r = 0; r + h <= W8Rows && !done; r += a) {
                    BOOLEAN free = TRUE;
                    for (int k = 0; k < w && free; k++) if (occ[c + k] & (mask << r)) free = FALSE;
                    if (free) { pc = c; pr = r; done = TRUE; }
                }
            for (int k = 0; k < w && pc + k < 160; k++) occ[pc + k] |= (USHORT)(mask << pr);
            t->Col = (SHORT)pc;
            t->Row = (SHORT)pr;
            cols = MAX(cols, pc + w);
        }
        W8GroupX[g] = x;
        W8GroupW[g] = W8Cell(MAX(cols, 1));
        for (int i = 0; i < W8Count; i++)
            if (W8T[i].Group == g) {
                W8T[i].X = x + W8T[i].Col * (W8U + W8Gap);
                W8T[i].Y = W8Top + W8T[i].Row * (W8U + W8Gap);
            }
        x += W8GroupW[g] + W8GroupGap;
    }
    W8ContentW = (W8NumGroups ? x - W8GroupGap : x) + W8Left;
    W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0));
    if (!W8Placed) {
        for (int i = 0; i < W8Count; i++) {
            W8_TILE_T *t = &W8T[i];
            t->Ax = t->X * 16; t->Ay = t->Y * 16;
            t->Aw = W8Cell(W8SizeW[t->Size]) * 16; t->Ah = W8Cell(W8SizeH[t->Size]) * 16;
        }
        W8Placed = TRUE;
    }
}

static LONG W8Scroll(VOID) { return W8ScrollAt16 / 16; }
static LONG W8AppsPos(VOID)                     /* 0 the tiles .. 256 Apps */
{
    if (!ShAnimations) return W8AppsOn ? 256 : 0;
    LONG t = (LONG)MIN(KeQueryTickCount() - W8AppsSince, 400ULL) * 256 / 340;
    LONG e = EaseInOut(t), to = W8AppsOn ? 256 : 0;
    return W8AppsFrom + (to - W8AppsFrom) * e / 256;
}
static BOOLEAN W8AppsMoving(VOID) { LONG p = W8AppsPos(); return p != (W8AppsOn ? 256 : 0); }

/* the opening sweep: how far along a tile at this x is (0..256) */
static LONG W8Entrance(LONG ScreenX)
{
    if (!ShAnimations) return 256;
    LONG delay = 30 + CLAMP(ScreenX - W8Left, 0, W8ScreenW) * 240 / MAX(W8ScreenW, 1);
    LONG t = (LONG)(KeQueryTickCount() - W8OpenedAt) - delay;
    return CLAMP(t * 256 / 420, 0, 256);
}
static BOOLEAN W8Entering(VOID) { return ShAnimations && KeQueryTickCount() - W8OpenedAt < 760; }
static LONG W8FadeIn(VOID) { return ShAnimations ? (LONG)CLAMP((LONG)(KeQueryTickCount() - W8OpenedAt) * 256 / 150, 0, 256) : 256; }

/* a tile on screen, as shown (gliding), in the Start view's place (sliding up for Apps) */
static RECT W8TileShown(RECT m, int i)
{
    const W8_TILE_T *t = &W8T[i];
    LONG yoff = -W8AppsPos() * W8ScreenH / 256;
    return MakeRect(m.left + t->Ax / 16 - W8Scroll(), m.top + t->Ay / 16 + yoff, t->Aw / 16, t->Ah / 16);
}
static RECT W8TileTarget(RECT m, int i)
{
    const W8_TILE_T *t = &W8T[i];
    return MakeRect(m.left + t->X - W8Scroll(), m.top + t->Y, W8Cell(W8SizeW[t->Size]), W8Cell(W8SizeH[t->Size]));
}

/* ---------------------------------------------------------------- the Apps view's list */
static VOID W8BuildApps(VOID)
{
    W8ACount = 0;
    SHORT idx[SH_MAX_PROGRAMS];
    int n = 0;
    PCSTR q = W8Search.Text;
    for (ULONG i = 0; i < ShProgramCount; i++) {
        const SH_PROGRAM *p = &ShPrograms[i];
        if (!ShProgramAvailable(p)) continue;
        if (q[0]) { if (!SmMatch(p->Name, q) && !SmMatch(p->Exe, q) && !(p->Description && SmMatch(p->Description, q))) continue; }
        else if (p->Category == PC_CONTROL) continue;          /* Settings are found by searching, as in Windows 8 */
        idx[n++] = (SHORT)i;
    }
    for (int a = 1; a < n; a++)
        for (int b = a; b > 0 && CompareNames(ShPrograms[idx[b - 1]].Name, ShPrograms[idx[b]].Name) > 0; b--) {
            SHORT t = idx[b]; idx[b] = idx[b - 1]; idx[b - 1] = t;
        }
    if (q[0]) {
        if (!n) { W8A[W8ACount++] = (W8_APP_T){ WA_EMPTY }; }
        for (int g = 0; g < 2; g++) {
            BOOLEAN head = FALSE;
            for (int k = 0; k < n && W8ACount < W8_MAXAPPS; k++) {
                if ((ShPrograms[idx[k]].Category == PC_CONTROL) != (g == 1)) continue;
                if (!head) { W8A[W8ACount++] = (W8_APP_T){ WA_SECTION, (SHORT)(2 + g) }; head = TRUE; }
                W8A[W8ACount++] = (W8_APP_T){ WA_PROGRAM, idx[k] };
            }
        }
    } else {
        CHAR last = 0;
        for (int k = 0; k < n && W8ACount < W8_MAXAPPS - 1; k++) {
            CHAR L = LetterOf(ShPrograms[idx[k]].Name);
            if (L != last) { W8A[W8ACount++] = (W8_APP_T){ WA_HEADER, 0, L }; last = L; }
            W8A[W8ACount++] = (W8_APP_T){ WA_PROGRAM, idx[k] };
        }
    }
    /* in columns, top to bottom; a heading never last in its column */
    W8ARows = MAX(3, (W8ScreenH - W8Top - 80) / W8_APPH);
    int c = 0, r = 0;
    for (int i = 0; i < W8ACount; i++) {
        if (W8A[i].Kind != WA_PROGRAM && r) r++;                          /* a little room above a heading */
        if (r >= W8ARows || (W8A[i].Kind != WA_PROGRAM && r >= W8ARows - 1)) { c++; r = 0; }
        W8A[i].Col = (SHORT)c;
        W8A[i].Row = (SHORT)r;
        r++;
    }
    W8ACols = W8ACount ? c + 1 : 0;
    W8AppsScrollTo = CLAMP(W8AppsScrollTo, 0, MAX(W8Left * 2 + W8ACols * W8_APPW - W8ScreenW, 0));
}

static RECT W8AppRect(RECT m, int i)
{
    LONG yoff = W8ScreenH - W8AppsPos() * W8ScreenH / 256;
    return MakeRect(m.left + W8Left + W8A[i].Col * W8_APPW - W8AppsScrollAt16 / 16, m.top + W8Top + yoff + W8A[i].Row * W8_APPH,
                    W8_APPW - 16, W8_APPH - 6);
}

static RECT W8SearchRect(RECT m)
{
    LONG yoff = W8ScreenH - W8AppsPos() * W8ScreenH / 256;
    LONG w = MIN(300, W8ScreenW / 3);
    return MakeRect(m.right - W8Left - w, m.top + W8Top - 92 + yoff, w, 34);
}

/* the header's buttons, top right: search, power, you */
static RECT W8HeadButton(RECT m, int Id)
{
    LONG yoff = -W8AppsPos() * W8ScreenH / 256, y = m.top + W8Top - 104 + yoff;
    LONG nw = FontMeasure(Apxw.FontUi, SmUserName());
    RECT user = MakeRect(m.right - W8Left / 2 - 48 - nw - 14, y, nw + 14 + 48, 48);
    if (Id == W8_USER) return user;
    if (Id == W8_POWER) return MakeRect(user.left - 52, y + 4, 40, 40);
    return MakeRect(user.left - 100, y + 4, 40, 40);
}

/* the arrow, bottom left: down to Apps, or up from it */
static RECT W8ArrowRect(RECT m) { return MakeRect(m.left + W8Left - 6, m.bottom - (W8ScreenH >= 700 ? 70 : 56), 40, 40); }

static RECT W8BarTrack(RECT m) { return MakeRect(m.left + 8, m.bottom - 14, W8ScreenW - 16, 6); }
static BOOLEAN W8BarShown(VOID) { return !W8AppsOn && W8ContentW > W8ScreenW; }
static RECT W8BarThumb(RECT m)
{
    RECT t = W8BarTrack(m);
    LONG len = t.right - t.left, th = MAX(40, len * W8ScreenW / MAX(W8ContentW, 1));
    LONG range = MAX(W8ContentW - W8ScreenW, 1);
    return MakeRect(t.left + (len - th) * W8Scroll() / range, t.top, th, t.bottom - t.top);
}

/* ---------------------------------------------------------------- the layout's callbacks */
static LONG W8W(VOID) { return (LONG)Apxw.Width; }
static LONG W8H(VOID) { return (LONG)Apxw.Height; }
static int W8ScreenKind(VOID) { return W8FadeIn() >= 256 ? SMSCREEN_OPAQUE : SMSCREEN_SHOWING; }

static VOID W8Opened(VOID)
{
    W8OpenedAt = W8LastTick = KeQueryTickCount();
    W8AppsOn = FALSE;
    W8AppsFrom = 0;
    W8AppsSince = 0;
    ShEditSet(&W8Search, "", FALSE);
    W8Sel = W8AppSel = -1;
    W8ScrollTo = W8ScrollAt16 = 0;
    W8AppsScrollTo = W8AppsScrollAt16 = 0;
    W8DragTile = -1;
    W8Dragging = W8DragBar = FALSE;
    W8Placed = FALSE;
    W8LiveAt = W8OpenedAt;
    W8LiveFace = 0;
}

static VOID W8ShowApps(BOOLEAN On)
{
    if (W8AppsOn == On) return;
    W8AppsFrom = W8AppsPos();
    W8AppsOn = On;
    W8AppsSince = KeQueryTickCount();
    if (On) { W8AppSel = -1; W8AppsScrollTo = W8AppsScrollAt16 = 0; }
    else { ShEditSet(&W8Search, "", FALSE); W8Sel = -1; }
    ShInvalidateStartMenu();
}

static int W8HitTest(RECT m, LONG x, LONG y)
{
    W8Layout(m);
    RECT a = W8ArrowRect(m);
    if (PtInRect(&a, x, y)) return W8_ARROW;
    if (W8AppsMoving()) return 0;
    if (W8AppsOn) {
        RECT sb = W8SearchRect(m);
        if (PtInRect(&sb, x, y)) return W8_SEARCHBOX;
        W8BuildApps();
        for (int i = 0; i < W8ACount; i++) {
            if (W8A[i].Kind != WA_PROGRAM) continue;
            RECT r = W8AppRect(m, i);
            if (PtInRect(&r, x, y)) return W8_APP + i;
        }
        return 0;
    }
    for (int id = W8_USER; id <= W8_FIND; id++) { RECT r = W8HeadButton(m, id); if (PtInRect(&r, x, y)) return id; }
    if (W8BarShown()) { RECT t = W8BarTrack(m); t.top -= 10; t.bottom += 6; if (PtInRect(&t, x, y)) return W8_HBAR; }
    for (int i = W8Count - 1; i >= 0; i--) {
        RECT r = W8TileShown(m, i);
        if (PtInRect(&r, x, y)) return W8_TILE + i;
    }
    return W8_BACK;                                             /* the background: its own right-click menu */
}

static VOID W8Invalidate(RECT m, int Id)
{
    if (Id == W8_BACK) return;
    if (Id >= W8_TILE && Id < W8_TILE + W8Count) { ShInvalidate(InflateRectR(W8TileShown(m, Id - W8_TILE), 6)); return; }
    if (Id >= W8_APP && Id < W8_APP + W8ACount) { ShInvalidate(InflateRectR(W8AppRect(m, Id - W8_APP), 4)); return; }
    if (Id >= W8_USER && Id <= W8_FIND) { ShInvalidate(InflateRectR(W8HeadButton(m, Id), 4)); return; }
    if (Id == W8_ARROW) { ShInvalidate(InflateRectR(W8ArrowRect(m), 4)); return; }
    if (Id == W8_HBAR) { RECT t = W8BarTrack(m); t.top -= 6; ShInvalidate(t); return; }
    ShInvalidate(m);
}

/* ---------------------------------------------------------------- drawing */
/* Metro's own background: the colour, and a pattern that drifts slower than the tiles as they
   scroll - two ribbons of fine diagonal lines (the first), rings, or squares like faint tiles */
static VOID W8Circle(PSURFACE s, LONG cx, LONG cy, LONG r, ULONG c)
{
    LONG px = cx + r, py = cy;
    for (LONG k = 1; k <= 64; k++) {
        LONG x = cx + r * GdiCos(k * 16) / 4096, y = cy + r * GdiSin(k * 16) / 4096;
        GdiLine(s, px, py, x, y, c);
        px = x; py = y;
    }
}

static VOID W8PaintPattern(PSURFACE s, RECT m, ULONG a, LONG par)
{
    ULONG line = W8DarkBack() ? A(Mix(W8Accent(), RGB(255, 255, 255), 90), a * 40 / 255) : A(W8Accent(), a * 46 / 255);
    LONG w = m.right - m.left, h = m.bottom - m.top;
    switch (ShAppearance.StartPattern) {
    case SP_CIRCLES: {
        LONG cx = m.left + w * 4 / 5 - par, cy = m.top + h + h / 10, step = MAX(4, w / 40);
        for (LONG r = step * 4; r < w * 3 / 4; r += step) W8Circle(s, cx, cy, r, line);
        cx = m.left + w / 6 - par / 2; cy = m.top - h / 8;
        for (LONG r = step * 3; r < w / 4; r += step * 2) W8Circle(s, cx, cy, r, line);
        break;
    }
    case SP_SQUARES: {
        LONG sz = MAX(6, w / 18), gap = MAX(2, sz / 8);
        ULONG fill = A(line, (line >> 24) / 2);
        for (LONG j = 0; j < 7; j++)
            for (LONG i = 0; i < 9; i++) {
                if (i + j > 9 || i * j < 2) continue;    /* gathering toward the bottom right */
                ULONG k = (ULONG)(i * 7 + j * 13 + i * j) % 5;
                if (k == 0) continue;
                RECT r = MakeRect(m.right - par - (i + 1) * (sz + gap), m.bottom - (j + 1) * (sz + gap), sz, sz);
                if (k == 1) GdiFillRect(s, r, fill); else GdiRoundFrame(s, r, 0, line);
            }
        break;
    }
    case SP_NONE: break;
    default:
        for (int band = 0; band < 2; band++) {
            LONG x0 = (band ? w * 5 / 8 : w / 5) - par, len = band ? h * 3 / 5 : h * 2 / 5, n = band ? 22 : 14;
            LONG step = MAX(2, (band ? 9 : 13) * w / 1024), y0 = band ? h : h * 3 / 5;
            for (LONG i = 0; i < n; i++) {
                LONG x = m.left + x0 + i * step;
                GdiLine(s, x, m.top + y0, x + len, m.top + y0 - len, line);
            }
        }
        break;
    }
}

static VOID W8PaintBack(PSURFACE s, RECT m, LONG Alpha)
{
    ULONG a = (ULONG)CLAMP(Alpha, 0, 255);
    GdiFillRect(s, m, A(W8Back(), a));
    W8PaintPattern(s, m, a, W8Scroll() / 6);
}

/* a little Start screen, for Window Color's preview: the background, its pattern, a few tiles, and
   a window in front in the window colour */
VOID SmWin8PaintPreview(PSURFACE s, RECT r)
{
    RECT clip = s->Clip, c;
    if (!IntersectRect(&c, &clip, &r)) return;
    GdiSetClip(s, &c);
    LONG w = r.right - r.left, h = r.bottom - r.top, u = h / 9, g = MAX(1, u / 8);
    GdiFillRect(s, r, W8Back());
    W8PaintPattern(s, r, 255, 0);
    BOOLEAN tiny = h < 100;                                     /* the pattern choices' thumbnails */
    if (!tiny) FontDraw(s, Apxw.FontUi, r.left + u, r.top + u + 8, "Start", W8Ink());
    static const PCSTR exes[] = { "explorer.exe", "iexplore.exe", "mspaint.exe", "photos.exe", "wmplayer.exe", "sol.exe" };
    static const signed char at[6][4] = { { 0, 0, 2, 2 }, { 2, 0, 2, 2 }, { 0, 2, 4, 2 }, { 5, 0, 4, 2 }, { 5, 2, 2, 2 }, { 7, 2, 2, 2 } };
    LONG x0 = r.left + u, y0 = tiny ? r.top + u * 2 : r.top + u * 2 + 4;
    for (int i = 0; i < 6; i++) {
        const SH_PROGRAM *p = ShFindProgram(exes[i]);
        ULONG col = W8TileColor(p ? (int)(p - ShPrograms) : -1);
        if (i == 0) col = W8Accent();
        RECT t = MakeRect(x0 + at[i][0] * (u + g), y0 + at[i][1] * (u + g), at[i][2] * (u + g) - g, at[i][3] * (u + g) - g);
        GdiFillRect(s, t, col);
        if (p) GdiDrawImageScaled(s, *p->Icon, MakeRect((t.left + t.right) / 2 - u / 2, (t.top + t.bottom) / 2 - u / 2, u, u), 255);
    }
    if (tiny) { GdiSetClip(s, &clip); return; }
    /* a window, in front */
    RECT win = MakeRect(r.left + w * 11 / 20, r.top + h * 11 / 20, w * 2 / 5, h * 2 / 5);
    GdiFillRect(s, win, ShColors.TitleBar | 0xFF000000);
    GdiFillRect(s, MakeRect(win.left + 3, win.top + 14, win.right - win.left - 6, win.bottom - win.top - 17), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(win.right - 16, win.top + 3, 12, 8), RGB(199, 80, 80));
    GdiSetClip(s, &clip);
}

static VOID W8Arrow(PSURFACE s, RECT r, BOOLEAN Up, BOOLEAN Hot, ULONG Ink, ULONG Alpha)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    if (Hot) GdiFillRect(s, InflateRectR(r, -6), W8Hover());
    Ring(s, cx, cy, 15, A(Ink, Alpha), FALSE);
    LONG d = Up ? -1 : 1;
    for (LONG k = 0; k < 2; k++) {
        GdiLine(s, cx - 6, cy - 3 * d + k, cx, cy + 3 * d + k, A(Ink, Alpha));
        GdiLine(s, cx, cy + 3 * d + k, cx + 6, cy - 3 * d + k, A(Ink, Alpha));
    }
}

static VOID W8DayAndDate(PCHAR Day, ULONG DaySize, PCHAR Date, ULONG DateSize, PCHAR Time, ULONG TimeSize)
{
    static const PCSTR days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const PCSTR months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September",
                                      "October", "November", "December" };
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    int y = tf.Year, mo = CLAMP(tf.Month, 1, 12), d = tf.Day;              /* the day of the week (Sakamoto's) */
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int yy = mo < 3 ? y - 1 : y;
    int wd = (yy + yy / 4 - yy / 100 + yy / 400 + t[mo - 1] + d) % 7;
    if (Day) _snprintf(Day, DaySize, "%s", days[wd]);
    if (Date) _snprintf(Date, DateSize, "%s %d", months[mo - 1], d);
    if (Time) _snprintf(Time, TimeSize, "%u:%02u", tf.Hour % 12 ? tf.Hour % 12 : 12, tf.Minute);
}

/* one tile, in r, Alpha 0..255 */
static VOID W8DrawTile(PSURFACE s, RECT r, int i, BOOLEAN Hot, BOOLEAN Pressed, BOOLEAN Sel, ULONG Alpha)
{
    const W8_TILE_T *t = &W8T[i];
    if (Pressed) {                                               /* sinks a little */
        LONG dx = (r.right - r.left) * 3 / 100 + 1, dy = (r.bottom - r.top) * 3 / 100 + 1;
        r.left += dx; r.right -= dx; r.top += dy; r.bottom -= dy;
    }
    LONG tw = r.right - r.left, th = r.bottom - r.top;
    if (tw <= 4 || th <= 4) return;
    RECT clip = s->Clip, c;
    if (!IntersectRect(&c, &clip, &r)) return;
    GdiSetClip(s, &c);
    BOOLEAN small = W8SizeW[t->Size] == 1 || tw < W8U * 3 / 2;
    if (t->Prog == W8_DESKTOP) {
        /* the wallpaper, as the desktop shows it */
        if (Apxw.Wallpaper) {
            LONG sw = Apxw.Wallpaper->Width, sh = Apxw.Wallpaper->Height;
            LONG cw = sw, ch = sw * th / MAX(tw, 1);                 /* cropped to the tile's shape */
            if (ch > sh) { ch = sh; cw = sh * tw / MAX(th, 1); }
            RECT src = MakeRect((sw - cw) / 2, (sh - ch) / 2, cw, ch);
            GdiStretchSurface(s, r, Apxw.Wallpaper, src, 0);
            if (Alpha < 255) GdiFillRect(s, r, A(W8Back(), 255 - Alpha));
        } else GdiFillRect(s, r, A(W8Accent(), Alpha));
        GdiGradientRect(s, MakeRect(r.left, r.bottom - 34, tw, 34), ARGB(0, 0, 0, 0), ARGB(Alpha * 110 / 255, 0, 0, 0));
        if (!small) FontDraw(s, Apxw.FontSmall, r.left + 10, r.bottom - 10, "Desktop", A(RGB(255, 255, 255), Alpha));
    } else {
        const SH_PROGRAM *p = &ShPrograms[t->Prog];
        ULONG col = W8TileColor(t->Prog);
        GdiFillRect(s, r, A(col, Alpha));
        GdiGradientRect(s, r, ARGB(Alpha * 22 / 255, 255, 255, 255), ARGB(0, 255, 255, 255));   /* a faint sheen */
        BOOLEAN live = !_stricmp(p->Exe, "timedate.cpl") && !small;
        if (live) {
            /* the live tile: the time, turning over to the date every few seconds */
            CHAR day[16], date[24], tm[8];
            W8DayAndDate(day, sizeof(day), date, sizeof(date), tm, sizeof(tm));
            LONG flip = ShAnimations ? (LONG)MIN(KeQueryTickCount() - W8LiveAt, 600ULL) * 256 / 600 : 256;
            LONG e = EaseInOut(flip), off = (W8LiveFace ? e : 256 - e) * th / 256;   /* face 1 slides up over face 0 */
            ULONG white = A(RGB(255, 255, 255), Alpha), soft = A(RGB(255, 255, 255), Alpha * 200 / 255);
            LONG y0 = r.top - off;                                   /* face 0: the time */
            FontDraw(s, Apxw.FontDisplay, r.left + 12, y0 + th / 2 + 10, tm, white);
            FontDraw(s, Apxw.FontUi, r.left + 14, y0 + th / 2 + 32, day, soft);
            LONG y1 = y0 + th;                                       /* face 1: the date */
            FontDraw(s, Apxw.FontDisplay, r.left + 12, y1 + th / 2 + 4, date, white);
            FontDraw(s, Apxw.FontUi, r.left + 14, y1 + th / 2 + 28, day, soft);
            FontDraw(s, Apxw.FontSmall, r.left + 10, r.bottom - 10, "", white);
        } else {
            LONG is = small ? MIN(32, tw - 12) : t->Size == TS_LARGE ? 72 : 48;
            LONG iy = small ? r.top + (th - is) / 2 : r.top + (th - is) / 2 - 8;
            GdiDrawImageScaled(s, *p->Icon, MakeRect(r.left + (tw - is) / 2, iy, is, is), Alpha);
            if (!small) FontDrawFit(s, Apxw.FontSmall, r.left + 10, r.bottom - 10, p->Name, A(RGB(255, 255, 255), Alpha), tw - 20);
        }
    }
    if (Hot) {
        GdiFillRect(s, r, ARGB(Alpha * 34 / 255, 255, 255, 255));
        GdiRoundFrame(s, r, 0, ARGB(Alpha * 150 / 255, 255, 255, 255));
    }
    GdiSetClip(s, &clip);
    if (Sel) {                                                   /* the keyboard's: a white frame round it */
        GdiRoundFrame(s, InflateRectR(r, 3), 0, A(W8Ink(), Alpha));
        GdiRoundFrame(s, InflateRectR(r, 4), 0, A(W8Ink(), Alpha));
    }
}

static VOID W8PaintStart(PSURFACE s, RECT m, int Hot, int Pressed, LONG Fade)
{
    LONG yoff = -W8AppsPos() * W8ScreenH / 256;
    ULONG ink = W8Ink(), dim = W8Dim();
    ULONG fa = (ULONG)CLAMP(Fade, 0, 255);
    /* "Start", sliding in with the first column */
    LONG e0 = EaseOut(W8Entrance(m.left + W8Left));
    LONG hx = m.left + W8Left + (256 - e0) * 90 / 256;
    ULONG ha = (ULONG)(e0 * 255 / 256);
    FontDraw(s, Apxw.FontDisplay, hx, m.top + W8Top - 60 + yoff, "Start", A(ink, ha));
    /* you, top right; search and power beside */
    RECT u = W8HeadButton(m, W8_USER);
    if (Hot == W8_USER) GdiFillRect(s, u, W8Hover());
    LONG nw = FontMeasure(Apxw.FontUi, SmUserName());
    FontDraw(s, Apxw.FontUi, u.left + 6, u.top + 30, SmUserName(), A(ink, ha));
    UNREFERENCED_PARAMETER(nw);
    GdiDrawImageScaled(s, ShUserPicture(ShUserPictureIndex), MakeRect(u.right - 46, u.top + 2, 44, 44), ha);
    RECT pw = W8HeadButton(m, W8_POWER), fd = W8HeadButton(m, W8_FIND);
    if (Hot == W8_POWER) GdiFillRect(s, pw, W8Hover());
    if (Hot == W8_FIND) GdiFillRect(s, fd, W8Hover());
    GlyphPower(s, (pw.left + pw.right) / 2, (pw.top + pw.bottom) / 2 + 1, A(ink, ha));
    GlyphSearch(s, (fd.left + fd.right) / 2 - 6, (fd.top + fd.bottom) / 2 - 6, A(ink, ha));

    /* the tiles: each sweeps in from the right, a column at a time, as it opens */
    RECT clip = s->Clip;
    RECT area = { m.left, m.top + W8Top - 8 + yoff, m.right, m.bottom - 20 + yoff }, ac;
    if (IntersectRect(&ac, &clip, &area)) {
        GdiSetClip(s, &ac);
        for (int i = 0; i < W8Count; i++) {
            if (W8Dragging && i == W8DragTile) {                 /* where it will land: an outline */
                RECT tg = W8TileTarget(m, i);
                tg.top += yoff; tg.bottom += yoff;
                GdiRoundFrame(s, tg, 0, A(ink, 70));
                continue;
            }
            RECT r = W8TileShown(m, i);
            if (r.right < m.left || r.left > m.right) continue;
            LONG e = EaseOut(W8Entrance(r.left));
            if (e <= 0) continue;
            LONG dx = (256 - e) * 220 / 256;
            r.left += dx; r.right += dx;
            ULONG al = (ULONG)MIN(255, e * fa / 256);
            W8DrawTile(s, r, i, Hot == W8_TILE + i && !W8Dragging, Pressed == W8_TILE + i && !W8Dragging, W8Sel == i, al);
        }
        /* a new group: a bar in the gap it would go in */
        if (W8Dragging && W8NewGroupAt >= 0) {
            LONG gx = W8NewGroupAt < W8NumGroups ? W8GroupX[W8NewGroupAt] - W8GroupGap / 2
                                                  : W8GroupX[W8NumGroups - 1] + W8GroupW[W8NumGroups - 1] + W8GroupGap / 2;
            GdiFillRect(s, MakeRect(m.left + gx - W8Scroll() - 2, m.top + W8Top + yoff, 4, W8Cell(W8Rows)), A(ink, 150));
        }
        GdiSetClip(s, &clip);
    }
    /* the scroll bar */
    if (W8BarShown()) {
        RECT th = W8BarThumb(m);
        th.top += yoff; th.bottom += yoff;
        BOOLEAN hb = Hot == W8_HBAR || W8DragBar;
        RECT tr = W8BarTrack(m);
        tr.top += yoff; tr.bottom += yoff;
        GdiFillRect(s, tr, A(ink, hb ? 40 : 20));
        GdiFillRect(s, th, A(ink, hb ? 170 : 90));
    }
    UNREFERENCED_PARAMETER(dim);
}

static VOID W8PaintApps(PSURFACE s, RECT m, int Hot, int Pressed)
{
    UNREFERENCED_PARAMETER(Pressed);
    LONG yoff = W8ScreenH - W8AppsPos() * W8ScreenH / 256;
    ULONG ink = W8Ink(), dim = W8Dim();
    W8BuildApps();
    LONG hx = m.left + W8Left, hy = m.top + W8Top - 60 + yoff;
    if (W8Search.Len) {
        LONG x = hx + FontDraw(s, Apxw.FontDisplay, hx, hy, "Results", ink) + 14;
        CHAR q[300];
        _snprintf(q, sizeof(q), "for \"%s\"", W8Search.Text);
        FontDrawFit(s, Apxw.FontUi, x, hy, q, dim, W8ScreenW / 2);
    } else {
        LONG x = FontDraw(s, Apxw.FontDisplay, hx, hy, "Apps", ink);
        FontDraw(s, Apxw.FontUi, hx + x + 14, hy, "by name", dim);
    }
    /* the search box, top right */
    RECT sb = W8SearchRect(m);
    GdiFillRect(s, sb, ShDark ? RGB(255, 255, 255) : RGB(255, 255, 255));
    GdiRoundFrame(s, sb, 0, Hot == W8_SEARCHBOX ? W8Accent() : ARGB(80, 0, 0, 0));
    GlyphSearch(s, sb.right - 26, sb.top + 10, RGB(60, 60, 60));
    if (W8Search.Len) {
        LONG tx = sb.left + 10 + FontDrawFit(s, Apxw.FontUi, sb.left + 10, sb.top + 23, W8Search.Text, RGB(20, 20, 20), sb.right - sb.left - 50);
        GdiFillRect(s, MakeRect(tx + 1, sb.top + 8, 1, 18), RGB(20, 20, 20));
    } else {
        FontDraw(s, Apxw.FontUi, sb.left + 10, sb.top + 23, "Search", RGB(120, 120, 120));
        GdiFillRect(s, MakeRect(sb.left + 10, sb.top + 8, 1, 18), RGB(20, 20, 20));
    }
    /* the apps in columns */
    RECT clip = s->Clip, area = { m.left, m.top + W8Top - 6 + yoff, m.right, m.bottom - 80 + yoff }, ac;
    if (IntersectRect(&ac, &clip, &area)) {
        GdiSetClip(s, &ac);
        for (int i = 0; i < W8ACount; i++) {
            RECT r = W8AppRect(m, i);
            if (r.right < m.left || r.left > m.right) continue;
            const W8_APP_T *a = &W8A[i];
            if (a->Kind == WA_HEADER) { CHAR t[2] = { a->Letter, 0 }; FontDraw(s, Apxw.FontDisplay, r.left + 4, r.top + 36, t, ink); continue; }
            if (a->Kind == WA_SECTION) { FontDraw(s, Apxw.FontUiBold, r.left + 4, r.top + 30, SectionName(a->Index), ink); continue; }
            if (a->Kind == WA_EMPTY) { FontDraw(s, Apxw.FontUi, r.left + 4, r.top + 30, "No apps match your search.", dim); continue; }
            const SH_PROGRAM *p = &ShPrograms[a->Index];
            BOOLEAN hot = Hot == W8_APP + i, sel = W8AppSel == i;
            if (hot || sel) GdiFillRect(s, r, W8Hover());
            if (sel) GdiRoundFrame(s, r, 0, ink);
            RECT box = MakeRect(r.left + 4, r.top + 3, 40, 40);
            GdiFillRect(s, box, W8TileColor(a->Index));
            GdiDrawImageScaled(s, *p->Icon, MakeRect(box.left + 6, box.top + 6, 28, 28), 255);
            FontDrawFit(s, Apxw.FontUi, box.right + 12, r.top + 28, p->Name, ink, r.right - box.right - 16);
        }
        GdiSetClip(s, &clip);
    }
}

static VOID W8Paint(PSURFACE s, RECT m, int Hot, int Pressed)
{
    W8Layout(m);
    LONG fade = W8FadeIn();
    W8PaintBack(s, m, fade * 255 / 256);
    LONG ap = W8AppsPos();
    if (ap < 256) W8PaintStart(s, m, Hot, Pressed, fade * 255 / 256);
    if (ap > 0) W8PaintApps(s, m, Hot, Pressed);
    /* the arrow, bottom left: turns over as the views change */
    W8Arrow(s, W8ArrowRect(m), ap >= 128, Hot == W8_ARROW, W8Ink(), (ULONG)(EaseOut(W8Entrance(m.left)) * 255 / 256));
    /* the tile being dragged, over everything, a little larger and see-through */
    if (W8Dragging && W8DragTile >= 0 && W8DragTile < W8Count) {
        const W8_TILE_T *t = &W8T[W8DragTile];
        LONG w = t->Aw / 16, h = t->Ah / 16, gw = w / 20, gh = h / 20;
        RECT r = MakeRect(W8DragX - W8GrabX - gw, W8DragY - W8GrabY - gh, w + 2 * gw, h + 2 * gh);
        for (LONG k = 6; k >= 1; k--) GdiFillRect(s, (RECT){ r.left - k + 4, r.top - k + 6, r.right + k + 4, r.bottom + k + 6 }, ARGB(10, 0, 0, 0));
        W8DrawTile(s, r, W8DragTile, FALSE, FALSE, FALSE, 225);
    }
}

/* ---------------------------------------------------------------- doing */
static VOID W8Launch(int Prog)
{
    if (Prog == W8_DESKTOP) { ShCloseStartMenu(); return; }
    LaunchIndex(Prog);
}

static BOOLEAN W8Click(RECT m, int Id)
{
    W8Layout(m);
    if (Id >= W8_TILE && Id < W8_TILE + W8Count) { W8Launch(W8T[Id - W8_TILE].Prog); return TRUE; }
    if (Id >= W8_APP && Id < W8_APP + W8ACount) { if (W8A[Id - W8_APP].Kind == WA_PROGRAM) LaunchIndex(W8A[Id - W8_APP].Index); return TRUE; }
    switch (Id) {
    case W8_ARROW: W8ShowApps(!W8AppsOn); return TRUE;
    case W8_FIND: W8ShowApps(TRUE); return TRUE;
    case W8_POWER: { RECT r = W8HeadButton(m, W8_POWER); SmPowerMenu(r.left - 100, r.bottom + 4); return TRUE; }
    case W8_USER: {
        RECT r = W8HeadButton(m, W8_USER);
        static SH_MENU_ITEM items[4];
        BOOLEAN acc = ShAccountsAvailable();
        items[0] = (SH_MENU_ITEM){ "Change account picture", SM_CMD_ACCOUNT };
        items[1] = (SH_MENU_ITEM){ "Lock", SM_CMD_LOCK, !acc };
        items[2] = (SH_MENU_ITEM){ "Sign out", SM_CMD_LOGOFF, !acc };
        items[3] = (SH_MENU_ITEM){ "Switch user", SM_CMD_SWITCH, !acc };
        ShShowPopupMenu(NULL, items, 4, r.right - 200, r.bottom + 4);
        return TRUE;
    }
    case W8_SEARCHBOX: case W8_HBAR: case W8_BACK: return TRUE;
    }
    return FALSE;
}

/* the keyboard on the tiles: the nearest tile that way */
static int W8Nearest(int From, int dx, int dy)
{
    if (From < 0 || From >= W8Count) return W8Count ? 0 : -1;
    const W8_TILE_T *f = &W8T[From];
    LONG fx = f->X + W8Cell(W8SizeW[f->Size]) / 2, fy = f->Y + W8Cell(W8SizeH[f->Size]) / 2;
    int best = -1;
    LONG bestD = 0x7FFFFFFF;
    for (int i = 0; i < W8Count; i++) {
        if (i == From) continue;
        const W8_TILE_T *t = &W8T[i];
        LONG tx = t->X + W8Cell(W8SizeW[t->Size]) / 2, ty = t->Y + W8Cell(W8SizeH[t->Size]) / 2;
        LONG ddx = tx - fx, ddy = ty - fy;
        if ((dx && ddx * dx <= 0) || (dy && ddy * dy <= 0)) continue;
        LONG along = dx ? ABS(ddx) : ABS(ddy), across = dx ? ABS(ddy) : ABS(ddx);
        LONG d = along + across * 3;
        if (d < bestD) { bestD = d; best = i; }
    }
    return best < 0 ? From : best;
}

static VOID W8ScrollInto(RECT m, int i)
{
    UNREFERENCED_PARAMETER(m);
    const W8_TILE_T *t = &W8T[i];
    LONG l = t->X - W8Left, r = t->X + W8Cell(W8SizeW[t->Size]) + W8Left;
    if (l < W8ScrollTo) W8ScrollTo = l;
    else if (r > W8ScrollTo + W8ScreenW) W8ScrollTo = r - W8ScreenW;
    W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0));
}

static BOOLEAN W8Key(RECT m, PKEY_EVENT k)
{
    W8Layout(m);
    BOOLEAN arrow = k->E0 && (k->Code == 0x48 || k->Code == 0x50 || k->Code == 0x4B || k->Code == 0x4D);
    if (k->Ctrl && k->Code == 0x0F && !k->E0) { W8ShowApps(!W8AppsOn); return TRUE; }     /* Ctrl+Tab: Apps */
    if (!W8AppsOn) {
        if (arrow) {
            int dx = k->Code == 0x4B ? -1 : k->Code == 0x4D ? 1 : 0, dy = k->Code == 0x48 ? -1 : k->Code == 0x50 ? 1 : 0;
            W8Sel = W8Sel < 0 ? (W8Count ? 0 : -1) : W8Nearest(W8Sel, dx, dy);
            if (W8Sel >= 0) W8ScrollInto(m, W8Sel);
            ShInvalidateStartMenu();
            return TRUE;
        }
        if (k->Code == 0x1C && !k->E0 && W8Sel >= 0 && W8Sel < W8Count) { W8Launch(W8T[W8Sel].Prog); return TRUE; }
        if (k->Code == 0x47 && k->E0) { W8ScrollTo = 0; ShInvalidateStartMenu(); return TRUE; }                 /* Home, End */
        if (k->Code == 0x4F && k->E0) { W8ScrollTo = MAX(W8ContentW - W8ScreenW, 0); ShInvalidateStartMenu(); return TRUE; }
        if (k->Ch && (UCHAR)k->Ch > ' ' && !k->Ctrl && !k->Alt) {           /* typing: searches, in Apps */
            W8ShowApps(TRUE);
            SearchKey(&W8Search, k);
            W8AppSel = -1;
            ShInvalidateStartMenu();
            return TRUE;
        }
        return FALSE;                                            /* Esc: shell.c closes it */
    }
    W8BuildApps();
    if (k->Code == 0x01 && !k->E0) {
        if (W8Search.Len) { ShEditSet(&W8Search, "", FALSE); W8AppSel = -1; W8AppsScrollTo = 0; ShInvalidateStartMenu(); }
        else W8ShowApps(FALSE);
        return TRUE;
    }
    if (k->Ch == '\b' && !W8Search.Len) { W8ShowApps(FALSE); return TRUE; }
    if (arrow) {
        int i = W8AppSel;
        if (i < 0 || i >= W8ACount) {
            for (i = 0; i < W8ACount && W8A[i].Kind != WA_PROGRAM; i++) { }
        } else if (k->Code == 0x48 || k->Code == 0x50) {
            int d = k->Code == 0x48 ? -1 : 1, j = i;
            do j += d; while (j >= 0 && j < W8ACount && W8A[j].Kind != WA_PROGRAM);
            if (j >= 0 && j < W8ACount) i = j;
        } else {                                                 /* the same row, the next column */
            int col = W8A[i].Col + (k->Code == 0x4B ? -1 : 1), best = -1;
            for (int j = 0; j < W8ACount; j++)
                if (W8A[j].Kind == WA_PROGRAM && W8A[j].Col == col && (best < 0 || ABS(W8A[j].Row - W8A[i].Row) < ABS(W8A[best].Row - W8A[i].Row))) best = j;
            if (best >= 0) i = best;
        }
        if (i < W8ACount) {
            W8AppSel = i;
            LONG l = W8A[i].Col * W8_APPW, r = l + W8_APPW + 2 * W8Left;
            if (l < W8AppsScrollTo) W8AppsScrollTo = l;
            else if (r > W8AppsScrollTo + W8ScreenW) W8AppsScrollTo = r - W8ScreenW;
        }
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (k->Code == 0x1C && !k->E0) {
        if (W8AppSel < 0 || W8AppSel >= W8ACount) for (int i = 0; i < W8ACount; i++) if (W8A[i].Kind == WA_PROGRAM) { W8AppSel = i; break; }
        if (W8AppSel >= 0 && W8AppSel < W8ACount && W8A[W8AppSel].Kind == WA_PROGRAM) { LaunchIndex(W8A[W8AppSel].Index); return TRUE; }
        RunSearchText(&W8Search);
        return TRUE;
    }
    if (SearchKey(&W8Search, k)) {
        W8AppSel = -1;
        W8AppsScrollTo = 0;
        ShInvalidateStartMenu();
        return TRUE;
    }
    return FALSE;
}

/* the right-click menus: a tile's, and an app's */
static VOID W8Context(RECT m, int Id, LONG x, LONG y)
{
    W8Layout(m);
    static SH_MENU_ITEM items[8], sizes[4];
    int n = 0, prog;
    if (Id == W8_BACK) {                                        /* Windows 8.1's "Personalize" */
        W8MenuProg = W8_DESKTOP;
        items[0] = (SH_MENU_ITEM){ "Personalize colours...", SM_CMD_W8 + W8C_PERSONALIZE, .Bold = TRUE };
        ShShowPopupMenu(NULL, items, 1, x, y);
        return;
    }
    if (Id >= W8_TILE && Id < W8_TILE + W8Count) {
        W8MenuTile = Id - W8_TILE;
        prog = W8MenuProg = W8T[W8MenuTile].Prog;
        for (int k = 0; k < 4; k++)
            sizes[k] = (SH_MENU_ITEM){ W8SizeName[k], SM_CMD_W8 + W8C_SIZE + k, .Checked = W8T[W8MenuTile].Size == k, .Radio = TRUE };
        items[n++] = (SH_MENU_ITEM){ "Open", SM_CMD_W8 + W8C_OPEN, .Bold = TRUE };
        items[n++] = (SH_MENU_ITEM){ "Resize", 0, .Sub = sizes, .SubCount = 4 };
        items[n++] = (SH_MENU_ITEM){ "Unpin from Start", SM_CMD_W8 + W8C_STARTUNPIN };
    } else if (Id >= W8_APP && Id < W8_APP + W8ACount && W8A[Id - W8_APP].Kind == WA_PROGRAM) {
        W8MenuTile = -1;
        prog = W8MenuProg = W8A[Id - W8_APP].Index;
        items[n++] = (SH_MENU_ITEM){ "Open", SM_CMD_W8 + W8C_OPEN, .Bold = TRUE };
        items[n++] = W8FindTile(prog) >= 0 ? (SH_MENU_ITEM){ "Unpin from Start", SM_CMD_W8 + W8C_STARTUNPIN }
                                          : (SH_MENU_ITEM){ "Pin to Start", SM_CMD_W8 + W8C_STARTPIN };
    } else return;
    if (prog >= 0) {
        const SH_PROGRAM *p = &ShPrograms[prog];
        items[n++] = ShIsPinnedToTaskbar(p->Exe) ? (SH_MENU_ITEM){ "Unpin from taskbar", SM_CMD_W8 + W8C_TBUNPIN }
                                                 : (SH_MENU_ITEM){ "Pin to taskbar", SM_CMD_W8 + W8C_TBPIN };
        items[n++] = (SH_MENU_ITEM){ NULL, 0 };
        items[n++] = (SH_MENU_ITEM){ "Run as administrator", SM_CMD_W8 + W8C_RUNAS, !p->Window || ShCurrentAccount < 0 };
        items[n++] = (SH_MENU_ITEM){ "Create shortcut on desktop", SM_CMD_W8 + W8C_SHORTCUT };
    }
    ShShowPopupMenu(NULL, items, (ULONG)n, x, y);
}

VOID SmWin8Command(int Cmd)
{
    int c = Cmd - SM_CMD_W8, prog = W8MenuProg;
    if (prog == -2) return;
    BOOLEAN real = prog >= 0 && (ULONG)prog < ShProgramCount;
    if (c >= W8C_SIZE && c < W8C_SIZE + 4) {                     /* resized: it grows or shrinks into its new place */
        int i = W8FindTile(prog);
        if (i >= 0 && W8T[i].Size != c - W8C_SIZE) { W8T[i].Size = (UCHAR)(c - W8C_SIZE); W8Changed(); ShInvalidateStartMenu(); }
        return;
    }
    switch (c) {
    case W8C_PERSONALIZE: ShCloseStartMenu(); ShOpenWindow(&WindowColorWindow); break;
    case W8C_OPEN: W8Launch(prog); break;
    case W8C_RUNAS: if (real) { ShCloseStartMenu(); ShLaunchProgramElevated(&ShPrograms[prog]); } break;
    case W8C_STARTPIN: {
        int g = 0;
        for (int i = 0; i < W8Count; i++) g = MAX(g, W8T[i].Group);
        if (W8AddTile(prog, TS_MEDIUM, (UCHAR)g)) {
            W8_TILE_T *t = &W8T[W8Count - 1];
            t->Aw = t->Ah = 0;                                     /* grows from nothing, once it's placed */
            t->Ax = t->Ay = W8_GROW;
            W8Changed();
        }
        ShInvalidateStartMenu();
        break;
    }
    case W8C_STARTUNPIN: {
        int i = W8FindTile(prog);
        if (i < 0) break;
        for (int k = i; k < W8Count - 1; k++) W8T[k] = W8T[k + 1];
        W8Count--;
        if (W8Sel >= W8Count) W8Sel = -1;
        W8Changed();
        ShInvalidateStartMenu();
        break;
    }
    case W8C_TBPIN: case W8C_TBUNPIN: if (real) ShPinToTaskbar(ShPrograms[prog].Exe, c == W8C_TBPIN); break;
    case W8C_SHORTCUT:
        if (real && !NT_SUCCESS(ShCreateDesktopShortcut(ShPrograms[prog].Name, ShPrograms[prog].Exe)))
            ShErrorBox(NULL, "Create Shortcut", "The shortcut couldn't be made: the desktop folder isn't available.");
        break;
    }
    W8MenuProg = -2;
}

static VOID W8Wheel(RECT m, LONG Delta)
{
    W8Layout(m);
    if (W8AppsOn) { W8BuildApps(); W8AppsScrollTo -= Delta / 120 * 220; W8AppsScrollTo = CLAMP(W8AppsScrollTo, 0, MAX(W8Left * 2 + W8ACols * W8_APPW - W8ScreenW, 0)); }
    else { W8ScrollTo -= Delta / 120 * 200; W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0)); }
    ShInvalidateStartMenu();
}

static VOID W8Thumb(RECT m, LONG y) { UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(y); }

/* ---------------------------------------------------------------- dragging tiles */
static BOOLEAN W8DragBegin(RECT m, int Id, LONG x, LONG y)
{
    W8Layout(m);
    if (Id == W8_HBAR && W8BarShown()) {
        RECT th = W8BarThumb(m);
        if (x < th.left || x >= th.right) {                      /* on the track: jump there, then drag */
            W8ScrollTo = (x - (th.right - th.left) / 2 - W8BarTrack(m).left) * MAX(W8ContentW - W8ScreenW, 0) /
                         MAX(W8BarTrack(m).right - W8BarTrack(m).left - (th.right - th.left), 1);
            W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0));
            W8ScrollAt16 = W8ScrollTo * 16;
            th = W8BarThumb(m);
        }
        W8DragBar = TRUE;
        W8BarGrab = x - th.left;
        ShInvalidateStartMenu();
        return TRUE;
    }
    if (Id < W8_TILE || Id >= W8_TILE + W8Count || W8AppsOn) return FALSE;
    W8DragTile = Id - W8_TILE;
    RECT r = W8TileShown(m, W8DragTile);
    W8GrabX = x - r.left;
    W8GrabY = y - r.top;
    W8DragX = x;
    W8DragY = y;
    W8Dragging = FALSE;
    W8LastSwap = -2;
    W8NewGroupAt = -1;
    return TRUE;
}

/* how far the pointer is from the middle of tile i's place (across the content) */
static LONG W8DragDistance(LONG cx, LONG cy, int i)
{
    const W8_TILE_T *t = &W8T[i];
    LONG dx = t->X + W8Cell(W8SizeW[t->Size]) / 2 - cx, dy = t->Y + W8Cell(W8SizeH[t->Size]) / 2 - cy;
    return ABS(dx) + ABS(dy);
}

/* where the dragged tile goes for the pointer at (cx, cy) across the content */
static VOID W8DragPlace(RECT m)
{
    int d = W8DragTile;
    if (d < 0 || d >= W8Count) return;
    LONG cx = W8DragX - m.left + W8Scroll(), cy = W8DragY - m.top;
    W8NewGroupAt = -1;
    /* in a gap between groups, or before the first or past the last: a new group there */
    BOOLEAN alone = TRUE;
    for (int i = 0; i < W8Count; i++) if (i != d && W8T[i].Group == W8T[d].Group) alone = FALSE;
    for (int g = 0; g <= W8NumGroups; g++) {
        LONG l = g ? W8GroupX[g - 1] + W8GroupW[g - 1] + 10 : -100000, r = g < W8NumGroups ? W8GroupX[g] - 10 : 100000;
        if (cx >= l && cx < r && cy >= W8Top - 20) {
            BOOLEAN same = alone && (W8T[d].Group == g || W8T[d].Group + 1 == g);   /* it's alone already, just here */
            if (!same) W8NewGroupAt = g;
            return;
        }
    }
    /* over a tile: it takes that one's place, and the rest move along */
    int over = -1;
    for (int i = 0; i < W8Count; i++) {
        if (i == d) continue;
        const W8_TILE_T *t = &W8T[i];
        RECT r = MakeRect(t->X, t->Y, W8Cell(W8SizeW[t->Size]), W8Cell(W8SizeH[t->Size]));
        if (PtInRect(&r, cx, cy)) { over = i; break; }
    }
    if (over < 0) {
        W8LastSwap = -2;
        /* within a group but over no tile: to the end of that group */
        for (int g = 0; g < W8NumGroups; g++) {
            if (cx < W8GroupX[g] - 10 || cx >= W8GroupX[g] + W8GroupW[g] + 10 || W8T[d].Group == g) continue;
            W8_TILE_T t = W8T[d];
            for (int k = d; k < W8Count - 1; k++) W8T[k] = W8T[k + 1];
            t.Group = (UCHAR)g;
            W8T[W8Count - 1] = t;
            W8DragTile = W8Count - 1;
            W8Layout(m);
            return;
        }
        return;
    }
    if (W8T[over].Prog == W8LastSwap) return;
    /* tried, and kept only if it brings the tile's place nearer the pointer: tiles of different
       sizes could otherwise trade places back and forth under a still pointer */
    static W8_TILE_T keep[W8_MAXTILES];
    memcpy(keep, W8T, sizeof(W8_TILE_T) * W8Count);
    LONG before = W8DragDistance(cx, cy, d);
    SHORT overProg = W8T[over].Prog;
    W8_TILE_T t = W8T[d];
    t.Group = W8T[over].Group;
    int to = over;
    if (d < over) for (int k = d; k < over; k++) W8T[k] = W8T[k + 1];
    else for (int k = d; k > over; k--) W8T[k] = W8T[k - 1];
    W8T[to] = t;
    W8Layout(m);
    if (W8DragDistance(cx, cy, to) >= before) {
        memcpy(W8T, keep, sizeof(W8_TILE_T) * W8Count);
        W8Layout(m);
        return;
    }
    W8LastSwap = overProg;
    W8DragTile = to;
}

static VOID W8DragMove(RECT m, LONG x, LONG y)
{
    if (W8DragBar) {
        RECT tr = W8BarTrack(m), th = W8BarThumb(m);
        LONG len = tr.right - tr.left - (th.right - th.left);
        if (len > 0) W8ScrollTo = (x - W8BarGrab - tr.left) * MAX(W8ContentW - W8ScreenW, 0) / len;
        W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0));
        W8ScrollAt16 = W8ScrollTo * 16;
        ShInvalidateStartMenu();
        return;
    }
    if (W8DragTile < 0) return;
    W8DragX = x;
    W8DragY = y;
    if (!W8Dragging) {
        RECT r = W8TileShown(m, W8DragTile);
        LONG sx = r.left + W8GrabX, sy = r.top + W8GrabY;
        if (ABS(x - sx) < 6 && ABS(y - sy) < 6) return;
        W8Dragging = TRUE;
        W8Sel = -1;
    }
    W8Layout(m);
    W8DragPlace(m);
    ShInvalidateStartMenu();
}

static BOOLEAN W8DragEnd(RECT m, LONG x, LONG y)
{
    if (W8DragBar) { W8DragBar = FALSE; ShInvalidateStartMenu(); return TRUE; }
    int d = W8DragTile;
    W8DragTile = -1;
    if (!W8Dragging || d < 0 || d >= W8Count) { W8Dragging = FALSE; return FALSE; }
    W8Dragging = FALSE;
    W8DragX = x;
    W8DragY = y;
    W8Layout(m);
    W8_TILE_T *t = &W8T[d];
    /* it glides from where it was let go to its place */
    t->Ax = (x - W8GrabX - m.left + W8Scroll()) * 16;
    t->Ay = (y - W8GrabY - m.top) * 16;
    if (W8NewGroupAt >= 0) {
        int g = W8NewGroupAt;
        for (int i = 0; i < W8Count; i++) if (W8T[i].Group >= g) W8T[i].Group++;
        t->Group = (UCHAR)g;
        W8_TILE_T keep = *t;                                     /* last in the list: its group's only tile */
        for (int k = d; k < W8Count - 1; k++) W8T[k] = W8T[k + 1];
        W8T[W8Count - 1] = keep;
    }
    W8NewGroupAt = -1;
    W8Changed();
    W8Layout(m);
    ShInvalidateStartMenu();
    return TRUE;
}

/* ---------------------------------------------------------------- each turn of the loop */
static BOOLEAN W8Tick(RECT m)
{
    W8Layout(m);
    ULONGLONG now = KeQueryTickCount();
    LONG dt = (LONG)MIN(now - W8LastTick, 100ULL);
    W8LastTick = now;
    BOOLEAN moving = FALSE;
    LONG f = ShAnimations ? MIN(256, dt * 256 / 70) : 256;      /* how far toward the target this turn */
    /* dragged to an edge: it scrolls */
    if (W8Dragging) {
        LONG old = W8ScrollTo;
        if (W8DragX < m.left + 40) W8ScrollTo -= dt;
        else if (W8DragX > m.right - 40) W8ScrollTo += dt;
        W8ScrollTo = CLAMP(W8ScrollTo, 0, MAX(W8ContentW - W8ScreenW, 0));
        if (old != W8ScrollTo) { W8ScrollAt16 = W8ScrollTo * 16; W8DragPlace(m); moving = TRUE; }
    }
    /* tiles gliding, growing and shrinking */
    for (int i = 0; i < W8Count; i++) {
        W8_TILE_T *t = &W8T[i];
        LONG tw = W8Cell(W8SizeW[t->Size]) * 16, th = W8Cell(W8SizeH[t->Size]) * 16;
        if (t->Ax == W8_GROW) { t->Ax = t->X * 16 + tw / 2; t->Ay = t->Y * 16 + th / 2; }   /* just pinned: from its middle */
        LONG want[4] = { t->X * 16, t->Y * 16, tw, th }, *have[4] = { &t->Ax, &t->Ay, &t->Aw, &t->Ah };
        for (int k = 0; k < 4; k++) {
            LONG dlt = want[k] - *have[k];
            if (!dlt) continue;
            LONG step = dlt * f / 256;
            if (!step) step = dlt > 0 ? MIN(dlt, 8) : MAX(dlt, -8);
            *have[k] += step;
            if (ABS(want[k] - *have[k]) < 4) *have[k] = want[k];
            moving = TRUE;
        }
    }
    /* scrolling eases */
    LONG targets[2] = { W8ScrollTo * 16, W8AppsScrollTo * 16 }, *shown[2] = { &W8ScrollAt16, &W8AppsScrollAt16 };
    for (int k = 0; k < 2; k++) {
        LONG dlt = targets[k] - *shown[k];
        if (!dlt) continue;
        LONG step = dlt * f / 256;
        if (!step) step = dlt;
        *shown[k] += step;
        if (ABS(targets[k] - *shown[k]) < 8) *shown[k] = targets[k];
        moving = TRUE;
    }
    if (W8Entering() || W8AppsMoving() || W8Dragging || W8FadeIn() < 256) moving = TRUE;
    static BOOLEAN was;
    if (moving || was) ShInvalidate(m);                          /* once more after it settles */
    was = moving;
    /* the live tile: turns over every few seconds, and shows the new minute */
    int lt = -1;
    for (int i = 0; i < W8Count; i++)
        if (W8T[i].Prog >= 0 && !_stricmp(ShPrograms[W8T[i].Prog].Exe, "timedate.cpl") && W8SizeW[W8T[i].Size] > 1) lt = i;
    if (lt >= 0 && !moving && !W8AppsOn) {
        TIME_FIELDS tf;
        HalQueryRealTimeClock(&tf);
        BOOLEAN flipping = now - W8LiveAt < 600;
        if (now - W8LiveAt > 6000) { W8LiveAt = now; W8LiveFace ^= 1; flipping = TRUE; }
        if (flipping || tf.Minute != W8LiveMinute) {
            W8LiveMinute = tf.Minute;
            ShInvalidate(W8TileShown(m, lt));
            if (flipping) return TRUE;
        }
    }
    return moving;
}

const SM_LAYOUT SmWin8Layout = { W8W, W8H, W8Opened, W8Paint, W8HitTest, W8Invalidate, W8Click, W8Key, W8Context, W8Wheel,
                                 W8Thumb, W8Thumb, W8ScreenKind, W8DragBegin, W8DragMove, W8DragEnd, W8Tick };
