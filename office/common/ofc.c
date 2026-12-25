/*
 * ofc.c - Apex Office's shared parts (see ofc.h): the Ribbon (or the menus and toolbars),
 * Backstage (or the File menu, or the Office menu), the Quick Access Toolbar, the status bar,
 * Super ToolTips, the colour picker and lists, fonts, files, dates.
 *
 * Each ApexOS has its own Apex Office, built from these same sources with OFC_YEAR (ofc.h)
 * saying which, and each one dresses in its own era's clothes:
 *
 *   2000  menus and two toolbars of small buttons in the grey of the day, raised when pointed
 *         at, the File menu with its recent files (Office 2000's look)
 *   2003  the same menus and toolbars, flat, with the blue-bordered hover, white menus with a
 *         grey strip for their pictures, and the New Document task pane (Office XP's)
 *   2008  the Ribbon in pale blue, the round Office Button opening the Office menu with Recent
 *         Documents beside it (Office 2007's)
 *   2011  the Ribbon in silver, golden hover, the File tab in the program's colour and
 *         Backstage (Office 2010's)
 *   2012  flat and white: CAPITAL tabs, the FILE tab and the status bar in the program's
 *         colour, Backstage over the whole window with its back arrow (Office 2013's)
 *   2015  the tabs on a band of the program's colour with "Tell me what you want to do",
 *         a light grey Ribbon, the same Backstage (Office 2016's)
 *   2026  today's: soft grey around a white, rounded Ribbon card, tabs underlined in the
 *         program's colour, a search box, a light Backstage with a home page (Microsoft 365's)
 */
#include "ofc.h"

static ULONG Mix(ULONG a, ULONG b, ULONG t)          /* t/256 of b */
{
    ULONG r = (((a >> 16) & 255) * (256 - t) + ((b >> 16) & 255) * t) >> 8;
    ULONG g = (((a >> 8) & 255) * (256 - t) + ((b >> 8) & 255) * t) >> 8;
    ULONG l = ((a & 255) * (256 - t) + (b & 255) * t) >> 8;
    return 0xFF000000u | r << 16 | g << 8 | l;
}
#define WHITE RGB(255, 255, 255)

/* the era's colours */
#define HOT_TOP     (ERA_2007 ? RGB(255, 244, 204) : ERA_FLAT ? Mix(WHITE, Acc, 30) : RGB(255, 245, 204))
#define HOT_BOTTOM  (ERA_2007 ? RGB(255, 214, 112) : ERA_FLAT ? Mix(WHITE, Acc, 30) : RGB(255, 228, 152))
#define HOT_BORDER  (ERA_2007 ? RGB(219, 182, 92) : ERA_FLAT ? Mix(WHITE, Acc, 70) : ERA_XP ? RGB(10, 36, 106) : RGB(229, 195, 101))
#define DOWN_TOP    (ERA_2007 ? RGB(250, 196, 120) : ERA_FLAT ? Mix(WHITE, Acc, 64) : RGB(254, 220, 152))
#define DOWN_BOTTOM (ERA_2007 ? RGB(252, 160, 70) : ERA_FLAT ? Mix(WHITE, Acc, 64) : RGB(252, 190, 101))
#define DOWN_BORDER (ERA_2007 ? RGB(170, 120, 60) : ERA_FLAT ? Mix(WHITE, Acc, 110) : ERA_XP ? RGB(10, 36, 106) : RGB(194, 150, 60))
#define INK         (ERA_FLAT ? RGB(38, 38, 38) : ERA_2007 ? RGB(21, 66, 139) : ERA_CLASSIC ? RGB(0, 0, 0) : RGB(36, 42, 54))
#define INK_OFF     (ERA_CLASSIC ? RGB(128, 128, 128) : RGB(160, 165, 174))
#define LINE        (ERA_FLAT ? RGB(212, 212, 212) : ERA_2007 ? RGB(141, 178, 227) : RGB(182, 189, 199))
#define FACE        (ERA_XP ? RGB(219, 216, 209) : RGB(212, 208, 200))       /* the classic eras' bars */
#define XP_HOT      RGB(182, 189, 210)
#define XP_DOWN     RGB(133, 146, 181)
static ULONG Acc;                                   /* the program's colour, for the flat eras' hover */

static VOID HLine(PSURFACE s, LONG x, LONG y, LONG w, ULONG c) { GdiFillRect(s, MakeRect(x, y, w, 1), c); }
static VOID VLine(PSURFACE s, LONG x, LONG y, LONG h, ULONG c) { GdiFillRect(s, MakeRect(x, y, 1, h), c); }
static VOID Arrow(PSURFACE s, LONG cx, LONG cy, ULONG c) { for (int k = 0; k < 3; k++) HLine(s, cx - 2 + k, cy + k, 5 - 2 * k, c); }
static VOID Bevel(PSURFACE s, RECT r, BOOLEAN Sunken)       /* the classic thin 3-D edge */
{
    ULONG a = Sunken ? RGB(128, 128, 128) : WHITE, b = Sunken ? WHITE : RGB(128, 128, 128);
    HLine(s, r.left, r.top, r.right - r.left, a); VLine(s, r.left, r.top, r.bottom - r.top, a);
    HLine(s, r.left, r.bottom - 1, r.right - r.left, b); VLine(s, r.right - 1, r.top, r.bottom - r.top, b);
}
static VOID ButtonFace(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Down)
{
    if (ERA_2000) {
        if (Down) { GdiFillRect(s, InflateRectR(r, -1), Mix(FACE, WHITE, 140)); Bevel(s, r, TRUE); }
        else if (Hot) Bevel(s, r, FALSE);
    } else if (ERA_XP) {
        if (Down || Hot) { GdiFillRect(s, r, Down ? XP_DOWN : XP_HOT); GdiRoundFrame(s, r, 0, RGB(10, 36, 106)); }
    } else if (ERA_FLAT) {
        if (Down) { GdiFillRect(s, r, DOWN_TOP); if (!ERA_365) GdiRoundFrame(s, r, 0, DOWN_BORDER); }
        else if (Hot) { if (ERA_365) GdiRoundRect(s, r, 4, RGB(234, 234, 234), RGB(234, 234, 234)); else { GdiFillRect(s, r, HOT_TOP); GdiRoundFrame(s, r, 0, HOT_BORDER); } }
        if (ERA_365 && Down) { GdiRoundRect(s, r, 4, Mix(WHITE, Acc, 50), Mix(WHITE, Acc, 50)); }
    } else {
        if (Down) { GdiRoundRect(s, r, 2, DOWN_TOP, DOWN_BOTTOM); GdiRoundFrame(s, r, 2, DOWN_BORDER); }
        else if (Hot) { GdiRoundRect(s, r, 2, HOT_TOP, HOT_BOTTOM); GdiRoundFrame(s, r, 2, HOT_BORDER); }
    }
}
static LONG TextW(PCSTR t) { return t ? FontMeasure(Apxw.FontUi, t) : 0; }

/* the chrome's rows, by era */
static LONG ToolRows = 2;                           /* the classic eras' toolbar rows */
static LONG TabsH(VOID) { return ERA_CLASSIC ? 22 : ERA_2007 ? 30 : ERA_2016 ? 30 : ERA_365 ? 36 : ERA_2013 ? 27 : OFC_TABS_H; }
static LONG RibbonH(VOID) { return ERA_CLASSIC ? ToolRows * 26 + 2 : ERA_365 ? OFC_RIBBON_H + 8 : OFC_RIBBON_H; }
static LONG StatusH(VOID) { return ERA_CLASSIC ? 20 : ERA_365 ? 24 : OFC_STATUS_H; }
static BOOLEAN QatRowShown(OFC_BAR *B) { return !B->NoQat && (ERA_2007 || ERA_2010); }     /* the others keep it in the tab row, or on the toolbar */
static BOOLEAN QatInTabs(OFC_BAR *B) { return !B->NoQat && ERA_FLAT; }
static BOOLEAN RibbonHidden(OFC_BAR *B) { return B->Minimized && !ERA_CLASSIC; }
static BOOLEAN OverWindow(VOID) { return ERA_FLAT; }         /* Backstage covers the tabs too */

/* ============================================================ layout */
typedef struct { const OFC_ITEM *It; RECT R; BOOLEAN Popup, Tool; } SLOT;
typedef struct { const OFC_GROUP *G; RECT R; BOOLEAN Collapsed; } GSLOT;
static SLOT Slots[200];
static ULONG SlotCount;
static GSLOT Groups[20];
static ULONG GroupCount;
static RECT TabRects[16], FileRect, MinRect, HelpRect, PopupRect, SearchRect, EditRect;
static int TabOf[16];                       /* visible tab -> index */
static ULONG TabCount;
static int PopupGroup = -1;                 /* a collapsed group that's open */
static LONG GalleryScroll[64];              /* per gallery item, its first row of tiles */
static int MoreGallery;                     /* a gallery's "more" grid that's open (its item), or 0 */
static RECT MoreRect;
static LONG LastX, LastY;
static LONG ToolSeps[24];                   /* the classic toolbars' separators: x | row << 16 */
static ULONG ToolSepCount;

/* the classic eras' menus */
#define OFC_MENU_ENTRY 0x500000
#define OFC_OUTSIDE    0x5FFFFF             /* a click outside an open menu: it closes */
#define OFC_TASKPANE   0x5FFF00             /* + n: the task pane's elements */
#define OFC_BSBACK     (OFC_BS + 50)        /* the flat eras' Backstage back arrow */
#define OFC_EDITMENU   0x5FFFF0             /* the classic eras' Edit menu's title */
enum { ME_ITEM, ME_SEP, ME_CMD, ME_RECENT, ME_LAUNCH, ME_TEMPLATE, ME_ABOUT, ME_HELPPAGE };
typedef struct { RECT R; UCHAR Kind, Glyph; const OFC_ITEM *It; int Arg; CHAR Text[64]; } MENTRY;
static MENTRY Ents[96];
static ULONG EntCount;
static int MenuOpen = -1;                   /* -1 none, 0 File, 1 + tab index, 100 Help */
static RECT MenuRect;
static BOOLEAN TaskPane = ERA_XP;           /* Office XP's New Document task pane */
#define TASK_W 196

static BOOLEAN TabVisible(OFC_BAR *B, ULONG i)
{
    const OFC_TAB *t = &B->Tabs[i];
    if (!t->ShowId) return TRUE;
    OFC_STATE st = { 0 };
    if (B->GetState) B->GetState(t->ShowId, &st);
    return st.Checked;
}
/* the tab showing went away (a contextual one, or another part of the program): the first one that's there */
static VOID FixTab(OFC_BAR *B)
{
    if (B->Tab >= 0 && (ULONG)B->Tab < B->TabCount && TabVisible(B, (ULONG)B->Tab)) return;
    for (ULONG i = 0; i < B->TabCount; i++) if (TabVisible(B, i)) { B->Tab = (int)i; return; }
}

static VOID StateOf(OFC_BAR *B, const OFC_ITEM *it, OFC_STATE *st)
{
    memset(st, 0, sizeof(*st));
    if (B->GetState && it->Id) B->GetState(it->Id, st);
    if (!st->TileW) st->TileW = 64;
    if (!st->TileH) st->TileH = 56;
}

/* a tab's name as the era writes it: "HOME" in 2013's */
static VOID TabName(PCSTR In, PCHAR Out, ULONG Size)
{
    ULONG i = 0;
    for (; In[i] && i < Size - 1; i++) Out[i] = ERA_2013 && In[i] >= 'a' && In[i] <= 'z' ? (CHAR)(In[i] - 32) : In[i];
    Out[i] = 0;
}
static LONG TabTextW(PCSTR Name) { CHAR t[48]; TabName(Name, t, sizeof(t)); return TextW(t); }
/* the classic eras call the Ribbon's tabs by their menus' names */
static PCSTR MenuName(PCSTR Tab)
{
    static const struct { PCSTR Tab, Menu; } map[] = { { "Home", "Format" }, { "Review", "Tools" }, { "Page Layout", "Page" }, { "Design", "Table" } };
    for (ULONG i = 0; i < ARRAYSIZE(map); i++) if (!strcmp(Tab, map[i].Tab)) return map[i].Menu;
    return Tab;
}
/* the Edit menu's commands, gathered from wherever they are */
static BOOLEAN EditGlyph(UCHAR g) { return g == G_UNDO || g == G_REDO || g == G_CUT || g == G_COPY || g == G_PASTE || g == G_FIND || g == G_REPLACE || g == G_SELECT || g == G_DELETE; }
static BOOLEAN ClipGlyph(UCHAR g) { return g == G_CUT || g == G_COPY || g == G_PASTE || g == G_PAINTER; }
/* the Standard toolbar's own New and Open */
enum { OFC_STDNEW = 980, OFC_STDOPEN };
static const OFC_ITEM StdNew = { OFC_STDNEW, OB_BUTTON, G_NEW, 0, "New", 0, "New Blank Document" };
static const OFC_ITEM StdOpen = { OFC_STDOPEN, OB_BUTTON, G_OPEN, 0, "Open", 0, "Open" };

static LONG LargeWidth(const OFC_ITEM *it)
{
    LONG w = 0;
    CHAR line[64];
    PCSTR t = it->Text ? it->Text : "";
    while (*t) {
        ULONG n = 0;
        while (t[n] && t[n] != '\n' && n < sizeof(line) - 1) { line[n] = t[n]; n++; }
        line[n] = 0;
        w = MAX(w, TextW(line) + 10);
        t += n;
        if (*t == '\n') t++;
    }
    if (it->Kind == OB_MENU && !strchr(it->Text ? it->Text : "", '\n')) w = MAX(w, 30);
    return MAX(w, 40);
}

static LONG SmallWidth(OFC_BAR *B, const OFC_ITEM *it)
{
    OFC_STATE st;
    StateOf(B, it, &st);
    switch (it->Kind) {
    case OB_DROP: return it->Width ? it->Width : 100;
    case OB_GALLERY: return it->Width ? it->Width : 3 * st.TileW + 22;
    case OB_CHECK: return 20 + TextW(it->Text) + 4;
    case OB_LABEL: return (it->Width ? it->Width : TextW(st.Text ? st.Text : it->Text)) + 6;
    }
    LONG w = it->Glyph ? 22 : 8;
    if (!(it->Flags & OF_NOLABEL) && it->Text && *it->Text) w += TextW(it->Text) + (it->Glyph ? 4 : 0);
    if (it->Kind == OB_MENU || it->Kind == OB_COLOR) w += 11;
    if (it->Width) w = it->Width;
    return w;
}

/* lays out one group's items from x; Emit: record them. Returns the group's width */
#define ITEMS_TOP 3
#define ITEMS_H   66
static LONG LayoutGroup(OFC_BAR *B, const OFC_GROUP *g, LONG x0, LONG top, BOOLEAN Emit, BOOLEAN Popup)
{
    LONG x = x0 + 4;
    for (ULONG i = 0; i < g->Count;) {
        const OFC_ITEM *it = &g->Items[i];
        if (it->Flags & OF_LARGE || it->Kind == OB_GALLERY) {
            LONG w;
            RECT r;
            if (it->Flags & OF_LARGE) { w = LargeWidth(it); r = MakeRect(x, top + ITEMS_TOP, w, ITEMS_H); }
            else { w = SmallWidth(B, it); r = MakeRect(x, top + ITEMS_TOP + 1, w, ITEMS_H - 2); }
            if (Emit && SlotCount < ARRAYSIZE(Slots)) Slots[SlotCount++] = (SLOT){ it, r, Popup, FALSE };
            x += w + 2;
            i++;
            continue;
        }
        /* a block of rows: items until a large one, a gallery or OF_COL */
        ULONG j = i, rows = 1;
        for (; j < g->Count; j++) {
            const OFC_ITEM *k = &g->Items[j];
            if (j > i && (k->Flags & (OF_COL | OF_LARGE) || k->Kind == OB_GALLERY)) break;
            if (j > i && k->Flags & OF_ROW) rows++;
        }
        static const LONG RowY[4][3] = { { 0 }, { 22, 0, 0 }, { 8, 36, 0 }, { 0, 22, 44 } };
        rows = MIN(rows, 3u);
        LONG bw = 0, rx = 0;
        ULONG row = 0;
        for (ULONG k = i; k < j; k++) {
            const OFC_ITEM *it2 = &g->Items[k];
            if (k > i && it2->Flags & OF_ROW) { bw = MAX(bw, rx); rx = 0; row = MIN(row + 1, rows - 1); }
            LONG w = SmallWidth(B, it2);
            if (Emit && SlotCount < ARRAYSIZE(Slots))
                Slots[SlotCount++] = (SLOT){ it2, MakeRect(x + rx, top + ITEMS_TOP + RowY[rows][row], w, 22), Popup, FALSE };
            rx += w + 1;
        }
        bw = MAX(bw, rx);
        x += bw + 3;
        i = j;
    }
    LONG w = x - x0 + 2;
    return MAX(w, TextW(g->Name) + (g->Launcher ? 30 : 16));
}

/* ------------------------------------------------------------ the classic eras: toolbars and menus */
static LONG ToolWidth(OFC_BAR *B, const OFC_ITEM *it)
{
    OFC_STATE st;
    StateOf(B, it, &st);
    if (it->Kind == OB_DROP) return MIN(it->Width ? (LONG)it->Width : 100L, 120L);
    if (it->Kind == OB_GALLERY || it->Kind == OB_LABEL || it->Kind == OB_CHECK) return 0;     /* those are on the menus */
    if (!it->Glyph) return 0;
    return 23 + (it->Kind == OB_MENU || it->Kind == OB_COLOR ? 11 : 0);
}
static VOID LayoutToolbars(OFC_BAR *B, RECT c)
{
    LONG top = c.top + TabsH() + 1, x = c.left + 10, row = 0, maxRows = 3;
    ToolSepCount = 0;
#define TOOL(it) do { LONG w_ = ToolWidth(B, (it)); if (!w_) break; \
        if (x + w_ > c.right - 6 && row < maxRows - 1) { row++; x = c.left + 10; } \
        if (SlotCount < ARRAYSIZE(Slots)) Slots[SlotCount++] = (SLOT){ (it), MakeRect(x, top + 2 + row * 26, w_, 22), FALSE, TRUE }; \
        x += w_ + 1; any = TRUE; } while (0)
#define SEP() do { if (any && ToolSepCount < ARRAYSIZE(ToolSeps)) { ToolSeps[ToolSepCount++] = (x + 2) | row << 16; x += 6; } any = FALSE; } while (0)
    BOOLEAN any = FALSE;
    /* the Standard toolbar: New, Open, the Quick Access commands, the clipboard */
    if (B->App->Backstage & OBS_NEW) TOOL(&StdNew);
    if (B->App->Backstage & OBS_OPEN) TOOL(&StdOpen);
    if (!B->NoQat) for (ULONG i = 0; i < B->QatCount; i++) if (B->Qat[i].Glyph != G_UNDO && B->Qat[i].Glyph != G_REDO) TOOL(&B->Qat[i]);
    SEP();
    const OFC_TAB *t0 = &B->Tabs[0];
    for (ULONG gi = 0; gi < t0->Count; gi++)
        for (ULONG i = 0; i < t0->Groups[gi].Count; i++) if (ClipGlyph(t0->Groups[gi].Items[i].Glyph)) TOOL(&t0->Groups[gi].Items[i]);
    SEP();
    if (!B->NoQat) for (ULONG i = 0; i < B->QatCount; i++) if (B->Qat[i].Glyph == G_UNDO || B->Qat[i].Glyph == G_REDO) TOOL(&B->Qat[i]);
    any = TRUE; SEP();
    if (ToolSepCount) ToolSepCount--;                /* no separator at a toolbar's end */
    /* the Formatting toolbar: the first tab's other commands */
    row = MIN(row + 1, maxRows - 1); x = c.left + 10; any = FALSE;
    for (ULONG gi = 0; gi < t0->Count; gi++) {
        for (ULONG i = 0; i < t0->Groups[gi].Count; i++) if (!ClipGlyph(t0->Groups[gi].Items[i].Glyph)) TOOL(&t0->Groups[gi].Items[i]);
        SEP();
    }
    if (ToolSepCount && !any) ToolSepCount--;
#undef TOOL
#undef SEP
    ToolRows = row + 1;
}

static const OFC_ITEM *FindAnyItem(OFC_BAR *B, int Id)
{
    for (ULONG t = 0; t < B->TabCount; t++)
        for (ULONG g = 0; g < B->Tabs[t].Count; g++)
            for (ULONG i = 0; i < B->Tabs[t].Groups[g].Count; i++) if (B->Tabs[t].Groups[g].Items[i].Id == Id) return &B->Tabs[t].Groups[g].Items[i];
    for (ULONG i = 0; i < B->QatCount; i++) if (B->Qat[i].Id == Id) return &B->Qat[i];
    return NULL;
}

/* recent files */
#define MAX_RECENT 12
static WCHAR Recent[MAX_RECENT][260];
static ULONG RecentCount;
static WCHAR RecentFile[260];
static VOID LoadRecent(OFC_BAR *B);
static VOID SaveRecent(VOID);

static VOID AddEnt(UCHAR Kind, PCSTR Text, UCHAR Glyph, const OFC_ITEM *It, int Arg)
{
    if (EntCount >= ARRAYSIZE(Ents)) return;
    MENTRY *e = &Ents[EntCount++];
    memset(e, 0, sizeof(*e));
    e->Kind = Kind; e->Glyph = Glyph; e->It = It; e->Arg = Arg;
    if (Text) {
        ULONG i = 0, o = 0;
        for (; Text[i] && o < sizeof(e->Text) - 1; i++) e->Text[o++] = Text[i] == '\n' ? ' ' : Text[i];
        e->Text[o] = 0;
    }
}
static VOID BuildMenu(OFC_BAR *B, RECT c, RECT Title)
{
    EntCount = 0;
    if (MenuOpen < 0) return;
    if (MenuOpen == 0) {                            /* File */
        if (B->App->Backstage & OBS_NEW) {
            AddEnt(ME_TEMPLATE, "New", G_NEW, NULL, 0);
            for (ULONG i = 1; i < B->App->TemplateCount && i < 7; i++) { CHAR t[64]; _snprintf(t, sizeof(t), "    %s", B->App->Templates[i]); AddEnt(ME_TEMPLATE, t, 0, NULL, (int)i); }
        }
        if (B->App->Backstage & OBS_OPEN) AddEnt(ME_CMD, "Open...", G_OPEN, NULL, OFC_CMD_OPEN);
        if (B->App->Backstage & OBS_CLOSE) AddEnt(ME_CMD, "Close", 0, NULL, OFC_CMD_CLOSE);
        if (B->App->Backstage & (OBS_SAVE | OBS_SAVEAS)) AddEnt(ME_SEP, NULL, 0, NULL, 0);
        if (B->App->Backstage & OBS_SAVE) AddEnt(ME_CMD, "Save", G_SAVE, NULL, OFC_CMD_SAVE);
        if (B->App->Backstage & OBS_SAVEAS) AddEnt(ME_CMD, "Save As...", 0, NULL, OFC_CMD_SAVEAS);
        if (B->App->Backstage & OBS_INFO) AddEnt(ME_HELPPAGE, "Properties", 0, NULL, 1);
        if (B->App->Backstage & OBS_RECENT) {
            LoadRecent(B);
            if (RecentCount) AddEnt(ME_SEP, NULL, 0, NULL, 0);
            for (ULONG i = 0; i < RecentCount && i < 4; i++) {
                CHAR leaf[56], t[64];
                OfcLeafUtf8(Recent[i], leaf, sizeof(leaf));
                _snprintf(t, sizeof(t), "%lu %s", i + 1, leaf);
                AddEnt(ME_RECENT, t, 0, NULL, (int)i);
            }
        }
        if (B->App->Backstage & OBS_EXIT) { AddEnt(ME_SEP, NULL, 0, NULL, 0); AddEnt(ME_CMD, "Exit", 0, NULL, OFC_CMD_EXIT); }
    } else if (MenuOpen == 50) {                    /* Edit: undo, the clipboard, find */
        for (int pass = 0; pass < 2; pass++)
            for (ULONG t = 0; t < B->TabCount; t++)
                for (ULONG g = 0; g < B->Tabs[t].Count; g++)
                    for (ULONG i = 0; i < B->Tabs[t].Groups[g].Count; i++) {
                        const OFC_ITEM *it = &B->Tabs[t].Groups[g].Items[i];
                        if (!EditGlyph(it->Glyph) || (pass == 0) != (it->Glyph == G_UNDO || it->Glyph == G_REDO || it->Glyph == G_CUT || it->Glyph == G_COPY || it->Glyph == G_PASTE)) continue;
                        BOOLEAN dup = FALSE;
                        for (ULONG k = 0; k < EntCount; k++) if (Ents[k].It && Ents[k].It->Id == it->Id) dup = TRUE;
                        if (!dup) AddEnt(ME_ITEM, it->Text && *it->Text ? it->Text : it->Tip, it->Glyph, it, 0);
                    }
        if (!B->NoQat) for (ULONG q = B->QatCount; q-- > 0;) {        /* backwards: each goes in at the top */
            const OFC_ITEM *it = &B->Qat[q];
            if (it->Glyph != G_UNDO && it->Glyph != G_REDO) continue;
            BOOLEAN dup = FALSE;
            for (ULONG k = 0; k < EntCount; k++) if (Ents[k].It && Ents[k].It->Id == it->Id) dup = TRUE;
            if (!dup) {                              /* Undo and Redo go first */
                memmove(&Ents[1], &Ents[0], sizeof(Ents[0]) * MIN(EntCount, (ULONG)ARRAYSIZE(Ents) - 1));
                ULONG keep = EntCount; EntCount = 0;
                AddEnt(ME_ITEM, it->Glyph == G_UNDO ? "Undo" : "Redo", it->Glyph, it, 0);
                EntCount = MIN(keep + 1, (ULONG)ARRAYSIZE(Ents));
            }
        }
        for (ULONG k = 0; k < EntCount; k++) { PCHAR p = strchr(Ents[k].Text, '('); if (p) { *p = 0; while (p > Ents[k].Text && p[-1] == ' ') *--p = 0; } }
        if (!EntCount) AddEnt(ME_ITEM, "(nothing to edit here)", 0, NULL, 0);
    } else if (MenuOpen == 100) {                   /* Help */
        CHAR t[64];
        _snprintf(t, sizeof(t), "%s Help", B->App->Name);
        AddEnt(ME_HELPPAGE, t, G_HELP, NULL, 0);
        if (ERA_XP) AddEnt(ME_HELPPAGE, TaskPane ? "Hide the Task Pane" : "Show the Task Pane", 0, NULL, 2);
        AddEnt(ME_SEP, NULL, 0, NULL, 0);
        _snprintf(t, sizeof(t), "About %s", B->App->Name);
        AddEnt(ME_ABOUT, t, 0, NULL, 0);
    } else {                                        /* a tab's commands, group by group */
        const OFC_TAB *t = &B->Tabs[MenuOpen - 1];
        for (ULONG gi = 0; gi < t->Count; gi++) {
            const OFC_GROUP *g = &t->Groups[gi];
            if (gi && EntCount) AddEnt(ME_SEP, NULL, 0, NULL, 0);
            for (ULONG i = 0; i < g->Count; i++) {
                const OFC_ITEM *it = &g->Items[i];
                if (it->Kind == OB_LABEL) continue;
                PCSTR text = it->Text && *it->Text ? it->Text : NULL;
                CHAR tip[64];
                if (!text && it->Tip) { ULONG n = 0; while (it->Tip[n] && it->Tip[n] != '\n' && it->Tip[n] != '(' && n < sizeof(tip) - 1) { tip[n] = it->Tip[n]; n++; } while (n && tip[n - 1] == ' ') n--; tip[n] = 0; text = tip; }
                if (!text) continue;
                CHAR t2[64];
                _snprintf(t2, sizeof(t2), "%s%s", text, it->Kind == OB_GALLERY || it->Kind == OB_DROP || it->Kind == OB_MENU ? "..." : "");
                AddEnt(ME_ITEM, it->Kind == OB_GALLERY ? g->Name : t2, it->Glyph, it, 0);
                if (it->Kind == OB_GALLERY) { CHAR gt[64]; _snprintf(gt, sizeof(gt), "%s...", g->Name); strncpy(Ents[EntCount - 1].Text, gt, 63); }
            }
            if (g->Launcher) { CHAR lt[64]; _snprintf(lt, sizeof(lt), "%s Options...", g->Name); AddEnt(ME_LAUNCH, lt, 0, NULL, g->Launcher); }
        }
    }
    /* place them: a column, then more columns if the window is short */
    LONG w = 160;
    for (ULONG i = 0; i < EntCount; i++) w = MAX(w, TextW(Ents[i].Text) + 60);
    LONG maxH = c.bottom - Title.bottom - 8, y = 3, col = 0, cols = 1, colH = 0;
    for (ULONG i = 0; i < EntCount; i++) {
        LONG h = Ents[i].Kind == ME_SEP ? 7 : 21;
        if (y + h > maxH && Ents[i].Kind != ME_SEP) { col++; cols++; y = 3; }
        Ents[i].R = MakeRect(Title.left + 3 + col * w, Title.bottom + y, w - 6, h);
        y += h;
        colH = MAX(colH, y);
    }
    MenuRect = MakeRect(Title.left, Title.bottom, cols * w, colH + 3);
    if (MenuRect.right > c.right - 2) {             /* keep it inside the window */
        LONG dx = MenuRect.right - (c.right - 2);
        MenuRect.left -= dx; MenuRect.right -= dx;
        for (ULONG i = 0; i < EntCount; i++) { Ents[i].R.left -= dx; Ents[i].R.right -= dx; }
    }
}
static RECT MenuTitleRect(int m)
{
    if (m == 0) return FileRect;
    if (m == 100) return HelpRect;
    if (m == 50) return EditRect;
    for (ULONG i = 0; i < TabCount; i++) if (TabOf[i] == m - 1) return TabRects[i];
    return FileRect;
}

static VOID Layout(OFC_BAR *B, RECT c)
{
    SlotCount = GroupCount = TabCount = 0;
    LONG th = TabsH();
    SearchRect = MakeRect(0, 0, 0, 0);
    if (ERA_CLASSIC) {                              /* the menu bar: File, the tabs as menus, Help */
        LONG x = c.left + 8;
        FileRect = MakeRect(x, c.top + 2, TextW("File") + 14, th - 3);
        EditRect = MakeRect(FileRect.right, c.top + 2, TextW("Edit") + 14, th - 3);
        x = EditRect.right;
        for (ULONG i = 0; i < B->TabCount && TabCount < 16; i++) {
            if (!TabVisible(B, i)) continue;
            LONG w = TextW(MenuName(B->Tabs[i].Name)) + 14;
            TabRects[TabCount] = MakeRect(x, c.top + 2, w, th - 3);
            TabOf[TabCount++] = (int)i;
            x += w;
        }
        HelpRect = MakeRect(x, c.top + 2, TextW("Help") + 14, th - 3);
        MinRect = MakeRect(0, 0, 0, 0);
        LayoutToolbars(B, c);
        if (MenuOpen >= 0) BuildMenu(B, c, MenuTitleRect(MenuOpen));
        return;
    }
    /* the tab row */
    if (ERA_2007) FileRect = MakeRect(c.left + 4, c.top + 1, 30, 30);               /* the Office Button */
    else if (ERA_FLAT) FileRect = MakeRect(c.left, c.top + (ERA_365 ? 4 : 1), TextW("FILE") + (ERA_365 ? 22 : 26), th - (ERA_365 ? 6 : 1));
    else FileRect = MakeRect(c.left + 2, c.top + 2, 54, th - 2);
    LONG x = FileRect.right + (ERA_2007 ? 10 : 3);
    for (ULONG i = 0; i < B->TabCount && TabCount < 16; i++) {
        if (!TabVisible(B, i)) continue;
        LONG w = TabTextW(B->Tabs[i].Name) + (ERA_FLAT ? 22 : 20);
        TabRects[TabCount] = ERA_365 ? MakeRect(x, c.top + 4, w, th - 6) : MakeRect(x, c.top + 3, w, th - 2);
        TabOf[TabCount++] = (int)i;
        x += w + 1;
    }
    HelpRect = MakeRect(c.right - 24, c.top + (th - 18) / 2, 20, 18);
    MinRect = MakeRect(c.right - 46, c.top + (th - 18) / 2, 20, 18);
    if (ERA_2016 || ERA_365) {                      /* "Tell me" / the search box, after the tabs */
        LONG qat = QatInTabs(B) ? (LONG)B->QatCount * 24 + 8 : 0;
        LONG sw = MIN(ERA_365 ? 240L : 220L, MinRect.left - qat - x - 16);
        if (sw > 90) SearchRect = MakeRect(x + 12, c.top + (ERA_365 ? 6 : 5), sw, th - (ERA_365 ? 12 : 10));
    }
    if (!TabVisible(B, (ULONG)B->Tab)) B->Tab = 0;
    if (B->Minimized || B->Backstage) return;
    /* the groups of the tab showing; when they don't fit, the right-most fold into buttons */
    const OFC_TAB *t = &B->Tabs[B->Tab];
    LONG inset = ERA_365 ? 8 : 0;
    LONG top = c.top + th + (ERA_365 ? 4 : 0), avail = c.right - c.left - 6 - 2 * inset;
    LONG nat[20] = { 0 }, total = 0;
    ULONG n = MIN((ULONG)t->Count, 20u);
    for (ULONG gi = 0; gi < n; gi++) { nat[gi] = LayoutGroup(B, &t->Groups[gi], 0, top, FALSE, FALSE); total += nat[gi] + 2; }
    BOOLEAN fold[20] = { 0 };
    for (LONG gi = (LONG)n - 1; gi >= 0 && total > avail; gi--) {
        LONG cw = MAX(TextW(t->Groups[gi].Name) + 14, 50);
        total -= nat[gi] - cw;
        fold[gi] = TRUE;
    }
    x = c.left + 3 + inset;
    for (ULONG gi = 0; gi < n; gi++) {
        const OFC_GROUP *g = &t->Groups[gi];
        LONG w = fold[gi] ? MAX(TextW(g->Name) + 14, 50) : nat[gi];
        Groups[GroupCount++] = (GSLOT){ g, MakeRect(x, top, w, OFC_RIBBON_H - 1), fold[gi] };
        if (!fold[gi]) LayoutGroup(B, g, x, top, TRUE, FALSE);
        x += w + 2;
    }
    if (PopupGroup >= (int)GroupCount || (PopupGroup >= 0 && !Groups[PopupGroup].Collapsed)) PopupGroup = -1;
    if (PopupGroup >= 0) {
        GSLOT *gs = &Groups[PopupGroup];
        LONG w = nat[PopupGroup];
        LONG px = MIN(gs->R.left, c.right - w - 4);
        PopupRect = MakeRect(px, top + OFC_RIBBON_H - 1, w, OFC_RIBBON_H - 1);
        LayoutGroup(B, gs->G, px, PopupRect.top, TRUE, TRUE);
    }
}

static LONG ChromeTop(OFC_BAR *B) { return TabsH() + (RibbonHidden(B) ? 0 : RibbonH()) + (QatRowShown(B) ? OFC_QAT_H : 0); }
RECT OfcContentRect(OFC_BAR *B, RECT c)
{
    if (ERA_CLASSIC && B->Tabs && B->TabCount) { SlotCount = 0; LayoutToolbars(B, c); }   /* the toolbar rows depend on the width */
    RECT r = { c.left, c.top + ChromeTop(B), c.right, c.bottom - StatusH() };
    if (ERA_XP && TaskPane && c.right - c.left > 560) r.right -= TASK_W;
    return r;
}
static RECT QatRow(OFC_BAR *B, RECT c) { LONG y = c.top + TabsH() + (RibbonHidden(B) ? 0 : RibbonH()); return MakeRect(c.left, y, c.right - c.left, OFC_QAT_H); }
static RECT QatRect(OFC_BAR *B, RECT c, ULONG i)
{
    if (QatInTabs(B)) {
        LONG th = TabsH(), x0 = MinRect.left - 8 - (LONG)B->QatCount * 24;
        return MakeRect(x0 + (LONG)i * 24, c.top + (th - 22) / 2, 23, 22);
    }
    RECT q = QatRow(B, c);
    return MakeRect(q.left + 6 + (LONG)i * 24, q.top + 2, 23, 22);
}
static BOOLEAN QatHere(OFC_BAR *B) { return QatRowShown(B) || QatInTabs(B); }

RECT OfcItemRect(OFC_BAR *B, RECT c, int Id)
{
    FixTab(B);
    Layout(B, c);
    for (ULONG i = 0; i < SlotCount; i++) if (Slots[i].It->Id == Id) return Slots[i].R;
    for (ULONG i = 0; i < EntCount; i++) if (Ents[i].It && Ents[i].It->Id == Id) return Ents[i].R;
    if (QatHere(B)) for (ULONG i = 0; i < B->QatCount; i++) if (B->Qat[i].Id == Id) return QatRect(B, c, i);
    return MakeRect(c.left + 40, c.top + TabsH() + 20, 10, 10);
}

/* ============================================================ Backstage geometry */
#define BS_NAV_W (ERA_FLAT ? 150 : 140)
enum { BSI_SAVE, BSI_SAVEAS, BSI_OPEN, BSI_CLOSE, BSI_INFO, BSI_RECENT, BSI_NEW, BSI_HELP, BSI_EXIT, BSI_COUNT };
static const struct { ULONG Flag; PCSTR Text; UCHAR Glyph; BOOLEAN Page; } BsItems[BSI_COUNT] = {
    { OBS_SAVE, "Save", G_SAVE, FALSE }, { OBS_SAVEAS, "Save As", G_SAVEAS, FALSE }, { OBS_OPEN, "Open", G_OPEN, FALSE },
    { OBS_CLOSE, "Close", G_CLOSE, FALSE }, { OBS_INFO, "Info", 0, TRUE }, { OBS_RECENT, "Recent", 0, TRUE },
    { OBS_NEW, "New", 0, TRUE }, { OBS_HELP, "Help", 0, TRUE }, { OBS_EXIT, "Exit", G_EXIT, FALSE },
};
/* Office 2007's Office menu: a panel under the Office Button */
static RECT OmRect(RECT c) { return MakeRect(c.left + 2, c.top + TabsH(), MIN(470L, c.right - c.left - 4), MIN(360L, c.bottom - c.top - TabsH() - 4)); }
static RECT BsArea(RECT c)
{
    if (ERA_2007) return OmRect(c);
    return (RECT){ c.left, c.top + (OverWindow() ? 0 : TabsH()), c.right, c.bottom };
}
static RECT BsItemRect(OFC_BAR *B, RECT c, int i)
{
    RECT a = BsArea(c);
    if (ERA_2007) {                                 /* the menu's left column: big buttons */
        LONG y = a.top + 8;
        for (int k = 0; k < BSI_COUNT; k++) {
            if (!(B->App->Backstage & BsItems[k].Flag) || k == BSI_EXIT) continue;
            if (k == i) return MakeRect(a.left + 6, y, 170, 36);
            y += 37;
        }
        if (i == BSI_EXIT && B->App->Backstage & OBS_EXIT) return MakeRect(a.right - 90, a.bottom - 28, 82, 22);
        return MakeRect(0, 0, 0, 0);
    }
    LONG y = a.top + (OverWindow() ? 64 : 8);
    for (int k = 0; k < BSI_COUNT; k++) {
        if (!(B->App->Backstage & BsItems[k].Flag)) continue;
        LONG h = OverWindow() ? 32 : BsItems[k].Page ? 34 : 26;
        if (!OverWindow() && (k == BSI_INFO || k == BSI_EXIT)) y += 8;
        if (OverWindow() && k == BSI_EXIT) y += 12;
        if (k == i) return MakeRect(a.left + (OverWindow() ? 0 : 4), y, BS_NAV_W - (OverWindow() ? 0 : 8), h);
        y += h + (OverWindow() ? 0 : 1);
    }
    return MakeRect(0, 0, 0, 0);
}
static RECT BsBackRect(RECT c) { RECT a = BsArea(c); return MakeRect(a.left + 14, a.top + 14, 34, 34); }
static int FirstPage(OFC_BAR *B)
{
    if (ERA_2007 && B->App->Backstage & OBS_RECENT) return BSI_RECENT;
    if (ERA_365 && B->App->Backstage & OBS_NEW) return BSI_NEW;    /* the Home page: new and recent together */
    for (int k = 0; k < BSI_COUNT; k++) if (BsItems[k].Page && B->App->Backstage & BsItems[k].Flag) return k;
    return -1;
}

static RECT BsRecentRect(RECT c, ULONG i)
{
    RECT a = BsArea(c);
    if (ERA_2007) return MakeRect(a.left + 190, a.top + 34 + (LONG)i * 22, a.right - a.left - 200, 21);
    LONG top = ERA_365 ? a.top + 270 : a.top + 62;
    return MakeRect(a.left + BS_NAV_W + 24, top + (LONG)i * 42, MIN(560, a.right - a.left - BS_NAV_W - 48), 40);
}
static RECT BsTemplateRect(RECT c, ULONG i)
{
    RECT a = BsArea(c);
    if (ERA_2007) return MakeRect(a.left + 190, a.top + 34 + (LONG)i * 22, a.right - a.left - 200, 21);
    LONG per = MAX(1, (a.right - a.left - BS_NAV_W - 40) / 118);
    if (ERA_365) return MakeRect(a.left + BS_NAV_W + 24 + (LONG)i * 118, a.top + 104, 110, 122);    /* one row on Home */
    return MakeRect(a.left + BS_NAV_W + 24 + (LONG)(i % per) * 118, a.top + 64 + (LONG)(i / per) * 130, 110, 122);
}

/* ============================================================ painting */
static VOID PaintItem(OFC_BAR *B, PSHWINDOW w, PSURFACE s, const SLOT *sl)
{
    const OFC_ITEM *it = sl->It;
    RECT r = sl->R;
    OFC_STATE st;
    StateOf(B, it, &st);
    BOOLEAN hot = w->Hot == it->Id && !st.Disabled, down = hot && w->Pressed == it->Id;
    ULONG ink = st.Disabled ? INK_OFF : INK;
    if (sl->Tool) {                                 /* a toolbar button: its picture only */
        if (it->Kind == OB_DROP) {
            GdiFillRect(s, r, WHITE);
            if (ERA_2000) { Bevel(s, r, TRUE); Bevel(s, InflateRectR(r, -1), TRUE); }
            else GdiRoundFrame(s, r, 0, hot ? RGB(10, 36, 106) : RGB(128, 128, 128));
            RECT ar = { r.right - 15, r.top + 2, r.right - 2, r.bottom - 2 };
            if (ERA_2000) { GdiFillRect(s, ar, FACE); Bevel(s, ar, FALSE); } else if (hot) GdiFillRect(s, ar, XP_HOT);
            Arrow(s, ar.left + 6, (r.top + r.bottom) / 2 - 1, ink);
            FontDrawFit(s, Apxw.FontUi, r.left + 4, r.top + 15, st.Text ? st.Text : it->Text, ink, r.right - r.left - 22);
            return;
        }
        ButtonFace(s, r, hot, down || st.Checked);
        LONG gx = r.left + 3 + (down && ERA_2000 ? 1 : 0), gy = r.top + 3 + (down && ERA_2000 ? 1 : 0);
        OfcGlyph(s, MakeRect(gx, gy, 16, 16), it->Glyph, ink);
        if (it->Kind == OB_COLOR) GdiFillRect(s, MakeRect(gx, gy + 13, 16, 4), st.Color ? st.Color | 0xFF000000u : WHITE);
        if (it->Kind == OB_MENU || it->Kind == OB_COLOR) {
            if (hot) VLine(s, r.right - 11, r.top + 2, r.bottom - r.top - 4, ERA_2000 ? RGB(128, 128, 128) : RGB(10, 36, 106));
            Arrow(s, r.right - 6, r.top + 10, ink);
        }
        return;
    }
    if (it->Kind == OB_LABEL) {
        FontDrawFit(s, Apxw.FontUi, r.left + 2, r.top + 15, st.Text ? st.Text : it->Text, ink, r.right - r.left - 4);
        return;
    }
    if (it->Kind == OB_GALLERY) {
        GdiFillRect(s, r, WHITE);
        GdiRoundFrame(s, r, ERA_365 ? 4 : 0, hot ? HOT_BORDER : (ERA_FLAT ? RGB(212, 212, 212) : RGB(198, 204, 213)));
        LONG gx = r.right - 15;
        RECT tiles = { r.left + 2, r.top + 2, gx - 1, r.bottom - 2 };
        LONG perRow = MAX(1, (tiles.right - tiles.left) / st.TileW), rowsVis = MAX(1, (tiles.bottom - tiles.top) / st.TileH);
        LONG idx = it->Id - OFC_FIRST;
        LONG *scroll = idx >= 0 && idx < 64 ? &GalleryScroll[idx] : NULL;
        LONG maxRow = MAX(0, (st.Count + perRow - 1) / perRow - rowsVis);
        if (scroll) *scroll = CLAMP(*scroll, 0, maxRow);
        LONG first = (scroll ? *scroll : 0) * perRow;
        RECT clip = s->Clip, cc;
        if (IntersectRect(&cc, &clip, &tiles)) {
            GdiSetClip(s, &cc);
            for (LONG i = first; i < st.Count && i < first + perRow * rowsVis; i++) {
                LONG k = i - first;
                RECT tr = MakeRect(tiles.left + (k % perRow) * st.TileW, tiles.top + (k / perRow) * st.TileH, st.TileW - 1, st.TileH - 1);
                BOOLEAN th = w->Hot == OFC_TILE(it->Id, i);
                if (i == st.Selected) { GdiRoundRect(s, tr, 1, DOWN_TOP, DOWN_BOTTOM); GdiRoundFrame(s, tr, 1, DOWN_BORDER); }
                else if (th) { GdiRoundRect(s, tr, 1, HOT_TOP, HOT_BOTTOM); GdiRoundFrame(s, tr, 1, HOT_BORDER); }
                if (B->DrawTile) B->DrawTile(it->Id, i, s, InflateRectR(tr, -3), th);
            }
            GdiSetClip(s, &clip);
        }
        /* up, down, more */
        LONG bh = (r.bottom - r.top) / 3;
        for (int b = 0; b < 3; b++) {
            RECT br = MakeRect(gx, r.top + b * bh, 15, b == 2 ? r.bottom - r.top - 2 * bh : bh);
            BOOLEAN bhot = w->Hot == OFC_GALBTN(it->Id, b);
            if (ERA_FLAT) GdiFillRect(s, br, bhot ? HOT_TOP : WHITE);
            else GdiGradientRect(s, br, bhot ? HOT_TOP : RGB(246, 248, 251), bhot ? HOT_BOTTOM : RGB(226, 231, 238));
            GdiRoundFrame(s, br, 0, ERA_FLAT ? RGB(212, 212, 212) : RGB(198, 204, 213));
            LONG cx = br.left + 7, cy = (br.top + br.bottom) / 2 - 1;
            if (b == 0) for (int k = 0; k < 3; k++) HLine(s, cx - k, cy - 1 + k, 1 + 2 * k, INK);
            else { Arrow(s, cx, cy, INK); if (b == 2) HLine(s, cx - 3, cy - 3, 7, INK); }
        }
        return;
    }
    if (it->Kind == OB_DROP) {
        GdiFillRect(s, r, st.Disabled ? RGB(244, 245, 247) : WHITE);
        GdiRoundFrame(s, r, ERA_365 ? 3 : 0, hot ? HOT_BORDER : (ERA_FLAT ? RGB(198, 198, 198) : RGB(171, 180, 193)));
        RECT ar = { r.right - 15, r.top + 1, r.right - 1, r.bottom - 1 };
        if (hot && !ERA_FLAT) GdiGradientRect(s, ar, HOT_TOP, HOT_BOTTOM);
        else if (hot) GdiFillRect(s, ar, HOT_TOP);
        Arrow(s, ar.left + 7, (r.top + r.bottom) / 2 - 1, ink);
        FontDrawFit(s, Apxw.FontUi, r.left + 4, r.top + 15, st.Text ? st.Text : it->Text, ink, r.right - r.left - 22);
        return;
    }
    if (it->Kind == OB_CHECK) {
        RECT bx = MakeRect(r.left + 3, r.top + 4, 13, 13);
        if (ERA_FLAT) GdiFillRect(s, bx, hot ? HOT_TOP : WHITE);
        else GdiGradientRect(s, bx, hot ? HOT_TOP : WHITE, hot ? HOT_BOTTOM : RGB(236, 239, 243));
        GdiRoundFrame(s, bx, ERA_365 ? 2 : 0, ERA_FLAT ? RGB(120, 120, 120) : RGB(142, 151, 166));
        if (st.Checked) for (int k = 0; k < 7; k++) GdiFillRect(s, MakeRect(bx.left + 2 + k, bx.top + (k < 3 ? 5 + k : 10 - k), 2, 2), ERA_FLAT ? RGB(38, 38, 38) : RGB(30, 60, 120));
        FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 15, it->Text, ink);
        return;
    }
    ButtonFace(s, r, hot, down || st.Checked);
    if (st.Checked && hot && !down && !ERA_FLAT) GdiRoundFrame(s, r, 2, DOWN_BORDER);
    BOOLEAN split = it->Kind == OB_COLOR;
    if (it->Flags & OF_LARGE) {
        OfcGlyphLarge(s, MakeRect(r.left, r.top + 3, r.right - r.left, 34), it->Glyph);
        if (split && hot) HLine(s, r.left + 2, r.top + 38, r.right - r.left - 4, HOT_BORDER);
        PCSTR t = it->Text ? it->Text : "";
        PCSTR nl = strchr(t, '\n');
        CHAR a[64];
        ULONG n = nl ? (ULONG)MIN((SIZE_T)(nl - t), sizeof(a) - 1) : (ULONG)MIN(strlen(t), sizeof(a) - 1);
        memcpy(a, t, n); a[n] = 0;
        LONG cx = (r.left + r.right) / 2;
        FontDraw(s, Apxw.FontUi, cx - TextW(a) / 2, r.top + 50, a, ink);
        if (nl) {
            LONG tw = TextW(nl + 1) + (it->Kind == OB_MENU ? 9 : 0);
            FontDraw(s, Apxw.FontUi, cx - tw / 2, r.top + 63, nl + 1, ink);
            if (it->Kind == OB_MENU) Arrow(s, cx + tw / 2 - 3, r.top + 58, ink);
        } else if (it->Kind == OB_MENU) Arrow(s, cx, r.top + 58, ink);
        return;
    }
    LONG x = r.left + 3;
    if (it->Glyph) {
        OfcGlyph(s, MakeRect(x, r.top + 3, 16, 16), it->Glyph, ink);
        if (it->Kind == OB_COLOR) GdiFillRect(s, MakeRect(x, r.top + 16, 16, 4), st.Color ? st.Color | 0xFF000000u : WHITE);
        x += 20;
    } else x += 2;
    if (!(it->Flags & OF_NOLABEL) && it->Text && *it->Text) {
        FontDraw(s, Apxw.FontUi, x, r.top + 15, it->Text, ink);
        x += TextW(it->Text) + 2;
    }
    if (it->Kind == OB_MENU || it->Kind == OB_COLOR) {
        if (split && hot) VLine(s, r.right - 11, r.top + 2, r.bottom - r.top - 4, HOT_BORDER);
        Arrow(s, r.right - 6, r.top + 10, ink);
    }
}

static VOID PaintGroupFrame(OFC_BAR *B, PSHWINDOW w, PSURFACE s, GSLOT *gs, RECT r)
{
    UNREFERENCED_PARAMETER(B);
    /* the label, the launcher and the separator */
    LONG ly = r.bottom - 17;
    LONG tw = TextW(gs->G->Name);
    if (ERA_2007) GdiGradientRect(s, MakeRect(r.left + 1, ly, r.right - r.left - 2, 16), RGB(193, 216, 241), RGB(176, 204, 236));
    FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - tw / 2 - (gs->G->Launcher ? 6 : 0), ly + 13, gs->G->Name,
             ERA_FLAT ? RGB(102, 102, 102) : ERA_2007 ? RGB(62, 106, 170) : RGB(88, 98, 114));
    if (gs->G->Launcher) {
        RECT lr = MakeRect(r.right - 16, ly + 2, 13, 13);
        if (w->Hot == gs->G->Launcher) ButtonFace(s, lr, TRUE, w->Pressed == gs->G->Launcher);
        ULONG lc = ERA_FLAT ? RGB(110, 110, 110) : RGB(110, 120, 135), lc2 = ERA_FLAT ? RGB(70, 70, 70) : RGB(60, 70, 90);
        GdiRoundFrame(s, MakeRect(lr.left + 3, lr.top + 3, 7, 7), 0, lc);
        for (int k = 0; k < 3; k++) GdiFillRect(s, MakeRect(lr.left + 7 - k, lr.top + 7 - k, 1, 1), lc2);
        GdiFillRect(s, MakeRect(lr.left + 7, lr.top + 5, 1, 3), lc2);
        GdiFillRect(s, MakeRect(lr.left + 5, lr.top + 7, 3, 1), lc2);
    }
    if (ERA_2007) { GdiRoundFrame(s, MakeRect(r.left, r.top + 2, r.right - r.left + 1, r.bottom - r.top - 3), 3, RGB(158, 191, 230)); return; }
    VLine(s, r.right, r.top + 4, r.bottom - r.top - 8, ERA_FLAT ? RGB(218, 218, 218) : RGB(198, 204, 214));
    if (!ERA_FLAT) VLine(s, r.right + 1, r.top + 4, r.bottom - r.top - 8, WHITE);
}

static VOID PaintToolbars(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT bars = MakeRect(c.left, c.top + TabsH(), c.right - c.left, RibbonH());
    GdiFillRect(s, bars, FACE);
    for (LONG row = 0; row < ToolRows; row++) {     /* each toolbar: its gripper and edge */
        RECT tb = MakeRect(c.left + 2, bars.top + 1 + row * 26, c.right - c.left - 4, 26);
        if (ERA_2000) {
            Bevel(s, tb, FALSE);
            VLine(s, tb.left + 3, tb.top + 3, 20, WHITE); VLine(s, tb.left + 4, tb.top + 3, 20, RGB(128, 128, 128));
            VLine(s, tb.left + 6, tb.top + 3, 20, WHITE); VLine(s, tb.left + 7, tb.top + 3, 20, RGB(128, 128, 128));
        } else {
            GdiFillRect(s, InflateRectR(tb, -1), RGB(239, 237, 230));
            for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(tb.left + 4, tb.top + 4 + k * 3, 2, 2), RGB(128, 128, 128));
        }
    }
    for (ULONG i = 0; i < ToolSepCount; i++) {
        LONG x = ToolSeps[i] & 0xFFFF, row = ToolSeps[i] >> 16, y = bars.top + 1 + row * 26 + 4;
        VLine(s, x, y, 18, RGB(128, 128, 128)); VLine(s, x + 1, y, 18, WHITE);
    }
    for (ULONG i = 0; i < SlotCount; i++) if (Slots[i].Tool) PaintItem(B, w, s, &Slots[i]);
}

static VOID PaintRibbon(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    if (ERA_CLASSIC) { PaintToolbars(B, w, s, c); return; }
    RECT body = MakeRect(c.left, c.top + TabsH(), c.right - c.left, RibbonH());
    if (ERA_2007) GdiGradientRect(s, body, RGB(223, 236, 251), RGB(199, 218, 242));
    else if (ERA_2013) GdiFillRect(s, body, WHITE);
    else if (ERA_2016) GdiFillRect(s, body, RGB(243, 243, 243));
    else if (ERA_365) {
        GdiFillRect(s, body, RGB(240, 240, 240));
        RECT card = MakeRect(body.left + 6, body.top + 2, body.right - body.left - 12, body.bottom - body.top - 6);
        GdiFillRect(s, MakeRect(card.left + 1, card.top + 2, card.right - card.left, card.bottom - card.top), ARGB(18, 0, 0, 0));
        GdiRoundRect(s, card, 8, WHITE, WHITE);
        GdiRoundFrame(s, card, 8, RGB(224, 224, 224));
    } else GdiGradientRect(s, body, RGB(252, 253, 254), RGB(229, 234, 240));
    if (!ERA_365) HLine(s, body.left, body.bottom - 1, body.right - body.left, LINE);
    for (ULONG gi = 0; gi < GroupCount; gi++) {
        GSLOT *gs = &Groups[gi];
        if (gs->Collapsed) {
            RECT br = MakeRect(gs->R.left + 2, gs->R.top + 3, gs->R.right - gs->R.left - 4, gs->R.bottom - gs->R.top - 6);
            BOOLEAN hot = w->Hot == OFC_COLLAPSED + (int)gi, open = PopupGroup == (int)gi;
            ButtonFace(s, br, hot, open);
            const OFC_ITEM *first = gs->G->Count ? &gs->G->Items[0] : NULL;
            RECT ic = MakeRect((br.left + br.right) / 2 - 16, br.top + 6, 32, 32);
            if (ERA_FLAT) GdiFillRect(s, ic, WHITE); else GdiRoundRect(s, ic, 3, WHITE, RGB(232, 236, 242));
            GdiRoundFrame(s, ic, ERA_FLAT ? 0 : 3, ERA_FLAT ? RGB(212, 212, 212) : RGB(190, 197, 208));
            if (first) OfcGlyph(s, InflateRectR(ic, -8), first->Glyph, INK);
            LONG tw = TextW(gs->G->Name);
            FontDraw(s, Apxw.FontUi, (br.left + br.right) / 2 - tw / 2, br.top + 56, gs->G->Name, INK);
            Arrow(s, (br.left + br.right) / 2, br.top + 66, INK);
            VLine(s, gs->R.right, gs->R.top + 4, gs->R.bottom - gs->R.top - 8, ERA_FLAT ? RGB(218, 218, 218) : RGB(198, 204, 214));
            continue;
        }
        PaintGroupFrame(B, w, s, gs, gs->R);
    }
    for (ULONG i = 0; i < SlotCount; i++) if (!Slots[i].Popup && !Slots[i].Tool) PaintItem(B, w, s, &Slots[i]);
}

static VOID PaintPopups(OFC_BAR *B, PSHWINDOW w, PSURFACE s)
{
    if (PopupGroup >= 0) {
        RECT r = PopupRect;
        GdiFillRect(s, MakeRect(r.left + 3, r.top + 4, r.right - r.left, r.bottom - r.top), ARGB(50, 0, 0, 0));
        if (ERA_FLAT) GdiFillRect(s, r, ERA_2016 ? RGB(243, 243, 243) : WHITE);
        else GdiGradientRect(s, r, RGB(252, 253, 254), RGB(229, 234, 240));
        GdiRoundFrame(s, r, 0, ERA_FLAT ? RGB(198, 198, 198) : RGB(150, 160, 174));
        GSLOT g = Groups[PopupGroup];
        PaintGroupFrame(B, w, s, &g, r);
        for (ULONG i = 0; i < SlotCount; i++) if (Slots[i].Popup) PaintItem(B, w, s, &Slots[i]);
    }
    if (MoreGallery) {
        const OFC_ITEM *it = FindAnyItem(B, MoreGallery);
        if (!it) { MoreGallery = 0; return; }
        OFC_STATE st;
        StateOf(B, it, &st);
        RECT r = MoreRect;
        GdiFillRect(s, MakeRect(r.left + 3, r.top + 4, r.right - r.left, r.bottom - r.top), ARGB(50, 0, 0, 0));
        GdiFillRect(s, r, WHITE);
        GdiRoundFrame(s, r, 0, RGB(150, 160, 174));
        LONG per = MAX(1, (r.right - r.left - 4) / st.TileW);
        for (LONG i = 0; i < st.Count; i++) {
            RECT tr = MakeRect(r.left + 2 + (i % per) * st.TileW, r.top + 2 + (i / per) * st.TileH, st.TileW - 1, st.TileH - 1);
            BOOLEAN th = w->Hot == OFC_TILE(it->Id, i);
            if (i == st.Selected) { GdiRoundRect(s, tr, 1, DOWN_TOP, DOWN_BOTTOM); GdiRoundFrame(s, tr, 1, DOWN_BORDER); }
            else if (th) { GdiRoundRect(s, tr, 1, HOT_TOP, HOT_BOTTOM); GdiRoundFrame(s, tr, 1, HOT_BORDER); }
            if (B->DrawTile) B->DrawTile(it->Id, i, s, InflateRectR(tr, -3), th);
        }
    }
}

/* the classic eras' open menu */
static VOID PaintMenu(OFC_BAR *B, PSHWINDOW w, PSURFACE s)
{
    if (MenuOpen < 0) return;
    RECT r = MenuRect;
    GdiFillRect(s, MakeRect(r.left + 3, r.top + 3, r.right - r.left, r.bottom - r.top), ARGB(ERA_XP ? 60 : 0, 0, 0, 0));
    if (ERA_2000) {
        GdiFillRect(s, r, FACE);
        Bevel(s, r, FALSE);
        Bevel(s, InflateRectR(r, -1), FALSE);
    } else {
        GdiFillRect(s, r, RGB(252, 252, 249));
        GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 24, r.bottom - r.top - 2), FACE);
        GdiRoundFrame(s, r, 0, RGB(102, 102, 102));
        HLine(s, MenuTitleRect(MenuOpen).left + 1, r.top, MenuTitleRect(MenuOpen).right - MenuTitleRect(MenuOpen).left - 2, FACE);    /* joined to its title */
    }
    for (ULONG i = 0; i < EntCount; i++) {
        MENTRY *e = &Ents[i];
        if (e->Kind == ME_SEP) {
            if (ERA_2000) { HLine(s, e->R.left + 2, e->R.top + 3, e->R.right - e->R.left - 4, RGB(128, 128, 128)); HLine(s, e->R.left + 2, e->R.top + 4, e->R.right - e->R.left - 4, WHITE); }
            else HLine(s, e->R.left + 30, e->R.top + 3, e->R.right - e->R.left - 32, RGB(166, 166, 166));
            continue;
        }
        BOOLEAN hot = w->Hot == OFC_MENU_ENTRY + (int)i;
        OFC_STATE st = { 0 };
        if (e->It) StateOf(B, e->It, &st);
        ULONG ink = st.Disabled ? INK_OFF : RGB(0, 0, 0);
        if (hot && ERA_2000) { GdiFillRect(s, e->R, RGB(10, 36, 106)); ink = WHITE; }
        else if (hot) { GdiFillRect(s, e->R, XP_HOT); GdiRoundFrame(s, e->R, 0, RGB(10, 36, 106)); }
        if (st.Checked) {
            RECT bx = MakeRect(e->R.left + 2, e->R.top + 1, 19, 19);
            if (ERA_XP) { GdiFillRect(s, bx, hot ? XP_DOWN : XP_HOT); GdiRoundFrame(s, bx, 0, RGB(10, 36, 106)); }
            if (!e->Glyph) for (int k = 0; k < 7; k++) GdiFillRect(s, MakeRect(bx.left + 5 + k, bx.top + (k < 3 ? 8 + k : 13 - k), 2, 2), ink);
        }
        if (e->Glyph) OfcGlyph(s, MakeRect(e->R.left + 4, e->R.top + 2, 16, 16), e->Glyph, ink);
        FontDrawFit(s, Apxw.FontUi, e->R.left + 32, e->R.top + 15, e->Text, ink, e->R.right - e->R.left - 40);
    }
}

/* Office XP's task pane: New Document */
static RECT TaskRect(RECT c) { return MakeRect(c.right - TASK_W, c.top + TabsH() + RibbonH(), TASK_W, c.bottom - StatusH() - c.top - TabsH() - RibbonH()); }
static RECT TaskLink(RECT c, int k) { RECT t = TaskRect(c); return MakeRect(t.left + 12, t.top + 50 + k * 19, TASK_W - 24, 18); }
static BOOLEAN TaskShown(RECT c) { return ERA_XP && TaskPane && c.right - c.left > 560; }
static int TaskLinkCount(OFC_BAR *B, int *Recents, int *Templates)
{
    LoadRecent(B);
    *Recents = (int)MIN(RecentCount, 4u) + 1;                  /* and "More documents..." */
    *Templates = (int)MIN(B->App->TemplateCount, 6u);
    return *Recents + *Templates;
}
static VOID PaintTaskPane(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!TaskShown(c)) return;
    RECT t = TaskRect(c);
    GdiFillRect(s, t, RGB(247, 246, 243));
    VLine(s, t.left, t.top, t.bottom - t.top, RGB(128, 128, 128));
    RECT head = MakeRect(t.left + 1, t.top, t.right - t.left - 1, 24);
    GdiFillRect(s, head, FACE);
    FontDraw(s, Apxw.FontUiBold, head.left + 8, head.top + 16, ERA_XP && B->App->TemplateCount ? "New Document" : "Getting Started", RGB(0, 0, 0));
    RECT x = MakeRect(head.right - 20, head.top + 4, 16, 16);
    if (w->Hot == OFC_TASKPANE) ButtonFace(s, x, TRUE, FALSE);
    for (int k = 0; k < 7; k++) { GdiFillRect(s, MakeRect(x.left + 4 + k, x.top + 4 + k, 2, 1), RGB(0, 0, 0)); GdiFillRect(s, MakeRect(x.left + 10 - k, x.top + 4 + k, 2, 1), RGB(0, 0, 0)); }
    int nr, nt;
    TaskLinkCount(B, &nr, &nt);
    FontDraw(s, Apxw.FontUiBold, t.left + 10, t.top + 44, "Open a document", RGB(0, 36, 120));
    HLine(s, t.left + 10, t.top + 47, TASK_W - 20, RGB(166, 182, 220));
    int k = 0;
    for (; k < nr; k++) {
        RECT l = TaskLink(c, k);
        CHAR leaf[64];
        if (k < nr - 1) OfcLeafUtf8(Recent[k], leaf, sizeof(leaf)); else strcpy(leaf, "More documents...");
        BOOLEAN hot = w->Hot == OFC_TASKPANE + 1 + k;
        if (k < nr - 1) OfcGlyph(s, MakeRect(l.left, l.top + 1, 16, 16), B->App->Glyph, INK);
        FontDrawFit(s, Apxw.FontUi, l.left + (k < nr - 1 ? 20 : 4), l.top + 13, leaf, hot ? RGB(0, 0, 255) : RGB(0, 36, 120), l.right - l.left - 20);
        if (hot) HLine(s, l.left + (k < nr - 1 ? 20 : 4), l.top + 15, MIN(TextW(leaf), l.right - l.left - 24), RGB(0, 0, 255));
    }
    LONG ny = TaskLink(c, k).top + 14;
    FontDraw(s, Apxw.FontUiBold, t.left + 10, ny + 8, "New", RGB(0, 36, 120));
    HLine(s, t.left + 10, ny + 11, TASK_W - 20, RGB(166, 182, 220));
    for (int j = 0; j < nt; j++) {
        RECT l = MakeRect(t.left + 12, ny + 18 + j * 19, TASK_W - 24, 18);
        BOOLEAN hot = w->Hot == OFC_TASKPANE + 20 + j;
        OfcGlyph(s, MakeRect(l.left, l.top + 1, 16, 16), j ? B->App->Glyph : G_NEW, INK);
        PCSTR name = j ? B->App->Templates[j] : "Blank document";
        FontDrawFit(s, Apxw.FontUi, l.left + 20, l.top + 13, name, hot ? RGB(0, 0, 255) : RGB(0, 36, 120), l.right - l.left - 20);
        if (hot) HLine(s, l.left + 20, l.top + 15, MIN(TextW(name), l.right - l.left - 24), RGB(0, 0, 255));
    }
}
static int TaskHit(OFC_BAR *B, RECT c, LONG x, LONG y)
{
    if (!TaskShown(c)) return 0;
    RECT t = TaskRect(c);
    if (!PtInRect(&t, x, y)) return 0;
    RECT xr = MakeRect(t.right - 21, t.top + 4, 16, 16);
    if (PtInRect(&xr, x, y)) return OFC_TASKPANE;
    int nr, nt;
    TaskLinkCount(B, &nr, &nt);
    for (int k = 0; k < nr; k++) { RECT l = TaskLink(c, k); if (PtInRect(&l, x, y)) return OFC_TASKPANE + 1 + k; }
    LONG ny = TaskLink(c, nr).top + 14;
    for (int j = 0; j < nt; j++) { RECT l = MakeRect(t.left + 12, ny + 18 + j * 19, TASK_W - 24, 18); if (PtInRect(&l, x, y)) return OFC_TASKPANE + 20 + j; }
    return -1;
}

static VOID PaintTabs(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    LONG th = TabsH();
    RECT row = MakeRect(c.left, c.top, c.right - c.left, th);
    ULONG a = B->App->Accent, d = B->App->AccentDark;
    if (ERA_CLASSIC) {                              /* the menu bar */
        GdiFillRect(s, row, FACE);
        if (ERA_2000) Bevel(s, MakeRect(row.left + 2, row.top + 1, row.right - row.left - 4, row.bottom - row.top - 1), FALSE);
        else for (LONG k = 0; k < 6; k++) GdiFillRect(s, MakeRect(row.left + 3, row.top + 3 + k * 3, 2, 2), RGB(128, 128, 128));
        for (int m = -2; m <= (int)TabCount; m++) {
            RECT r = m == -2 ? FileRect : m == -1 ? EditRect : m == (int)TabCount ? HelpRect : TabRects[m];
            int id = m == -2 ? OFC_FILE : m == -1 ? OFC_EDITMENU : m == (int)TabCount ? OFC_HELP : OFC_TABID + TabOf[m];
            int menu = m == -2 ? 0 : m == -1 ? 50 : m == (int)TabCount ? 100 : TabOf[m] + 1;
            PCSTR name = m == -2 ? "File" : m == -1 ? "Edit" : m == (int)TabCount ? "Help" : MenuName(B->Tabs[TabOf[m]].Name);
            BOOLEAN open = MenuOpen == menu, hot = w->Hot == id;
            if (ERA_2000) { if (open) Bevel(s, r, TRUE); else if (hot) Bevel(s, r, FALSE); }
            else if (open) { GdiFillRect(s, r, FACE); GdiRoundFrame(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 2), 0, RGB(102, 102, 102)); }
            else if (hot) { GdiFillRect(s, r, XP_HOT); GdiRoundFrame(s, r, 0, RGB(10, 36, 106)); }
            FontDraw(s, Apxw.FontUi, r.left + 7 + (open && ERA_2000 ? 1 : 0), r.top + 14, name, RGB(0, 0, 0));
            GdiFillRect(s, MakeRect(r.left + 7, r.top + 16, FontMeasure(Apxw.FontUi, (CHAR[2]){ name[0], 0 }), 1), RGB(0, 0, 0));   /* its access key */
        }
        return;
    }
    if (ERA_2007) GdiGradientRect(s, row, RGB(213, 228, 247), RGB(191, 214, 243));
    else if (ERA_2013) GdiFillRect(s, row, WHITE);
    else if (ERA_2016) GdiFillRect(s, row, a);
    else if (ERA_365) GdiFillRect(s, row, RGB(240, 240, 240));
    else GdiGradientRect(s, row, RGB(236, 239, 244), RGB(222, 227, 234));
    if (!B->Backstage && !B->Minimized && !ERA_2016 && !ERA_365) HLine(s, row.left, row.bottom - 1, row.right - row.left, LINE);
    if (ERA_2013 && !B->Backstage) HLine(s, row.left, row.bottom - 1, row.right - row.left, RGB(212, 212, 212));
    /* File, or the Office Button */
    BOOLEAN fh = w->Hot == OFC_FILE;
    if (ERA_2007) {
        RECT o = FileRect;
        GdiSoftGlow(s, (o.left + o.right) / 2, (o.top + o.bottom) / 2 + 1, 20, ARGB(fh || B->Backstage ? 120 : 60, 255, 190, 60));
        GdiRoundRect(s, o, 15, fh ? RGB(255, 230, 160) : RGB(235, 242, 252), fh ? RGB(250, 160, 50) : RGB(150, 180, 224));
        GdiRoundFrame(s, o, 15, RGB(96, 128, 180));
        GdiRoundRect(s, InflateRectR(o, -4), 11, Mix(a, WHITE, 70), d);       /* the program's mark, in its colour */
        GdiRoundRect(s, MakeRect(o.left + 7, o.top + 5, 16, 8), 4, ARGB(140, 255, 255, 255), ARGB(20, 255, 255, 255));
        OfcGlyph(s, MakeRect(o.left + 7, o.top + 7, 16, 16), B->App->Glyph, WHITE);
    } else if (ERA_2013 || ERA_2016) {
        ULONG f = ERA_2013 ? (fh ? Mix(a, WHITE, 40) : a) : (fh ? Mix(a, RGB(0, 0, 0), 40) : a);
        GdiFillRect(s, FileRect, f);
        CHAR t[8]; TabName("File", t, sizeof(t));
        FontDraw(s, Apxw.FontUi, (FileRect.left + FileRect.right) / 2 - TextW(t) / 2, FileRect.top + th / 2 + 4, t, WHITE);
    } else if (ERA_365) {
        if (fh) GdiRoundRect(s, FileRect, 4, RGB(224, 224, 224), RGB(224, 224, 224));
        FontDraw(s, Apxw.FontUi, (FileRect.left + FileRect.right) / 2 - TextW("File") / 2, FileRect.top + 18, "File", INK);
    } else {
        GdiRoundRect(s, FileRect, 2, fh || B->Backstage ? Mix(a, WHITE, 50) : a, fh || B->Backstage ? a : d);
        GdiRoundFrame(s, FileRect, 2, d);
        LONG tw = TextW("File");
        FontDraw(s, Apxw.FontUi, (FileRect.left + FileRect.right) / 2 - tw / 2, FileRect.top + 16, "File", WHITE);
    }
    for (ULONG i = 0; i < TabCount; i++) {
        const OFC_TAB *t = &B->Tabs[TabOf[i]];
        RECT r = TabRects[i];
        BOOLEAN sel = TabOf[i] == B->Tab && !B->Backstage && !B->Minimized, hot = w->Hot == OFC_TABID + TabOf[i];
        CHAR name[48];
        TabName(t->Name, name, sizeof(name));
        if (t->Context) {
            if (ERA_FLAT) { HLine(s, r.left, r.top - 2, r.right - r.left, t->ContextColor); HLine(s, r.left, r.top - 1, r.right - r.left, t->ContextColor); }
            else {
                GdiGradientRect(s, MakeRect(r.left, r.top - 3, r.right - r.left, r.bottom - r.top + 2), Mix(WHITE, t->ContextColor, 90), Mix(WHITE, t->ContextColor, 40));
                HLine(s, r.left, r.top - 3, r.right - r.left, t->ContextColor);
                HLine(s, r.left, r.top - 2, r.right - r.left, t->ContextColor);
            }
        }
        ULONG ink = t->Context ? Mix(INK, t->ContextColor, 120) : INK;
        if (ERA_2016) {
            if (sel) GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 1), RGB(243, 243, 243));
            else if (hot) GdiFillRect(s, r, Mix(a, RGB(0, 0, 0), 30));
            ink = sel ? Mix(a, RGB(0, 0, 0), 30) : WHITE;
        } else if (ERA_365) {
            if (hot && !sel) GdiRoundRect(s, r, 4, RGB(228, 228, 228), RGB(228, 228, 228));
            if (sel) { GdiRoundRect(s, MakeRect((r.left + r.right) / 2 - TextW(name) / 2, r.bottom - 4, TextW(name), 3), 1, a, a); ink = Mix(a, RGB(0, 0, 0), 40); }
        } else if (ERA_2013) {
            if (sel) {
                GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 1), WHITE);
                VLine(s, r.left, r.top, r.bottom - r.top, RGB(212, 212, 212));
                VLine(s, r.right - 1, r.top, r.bottom - r.top, RGB(212, 212, 212));
                HLine(s, r.left, r.top, r.right - r.left, RGB(212, 212, 212));
                ink = Mix(a, RGB(0, 0, 0), 20);
            } else if (hot) ink = Mix(a, RGB(0, 0, 0), 20);
        } else if (sel) {
            GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 1), ERA_2007 ? RGB(223, 236, 251) : RGB(252, 253, 254));
            if (ERA_2007) { GdiRoundFrame(s, MakeRect(r.left, r.top, r.right - r.left, r.bottom - r.top + 3), 3, RGB(141, 178, 227)); GdiFillRect(s, MakeRect(r.left + 1, r.bottom - 1, r.right - r.left - 2, 3), RGB(223, 236, 251)); }
            else { VLine(s, r.left, r.top, r.bottom - r.top, LINE); VLine(s, r.right - 1, r.top, r.bottom - r.top, LINE); HLine(s, r.left, r.top, r.right - r.left, LINE); }
        } else if (hot) {
            if (ERA_2007) { GdiRoundRect(s, r, 3, RGB(232, 241, 252), RGB(213, 228, 247)); GdiRoundFrame(s, r, 3, RGB(160, 192, 236)); }
            else { GdiGradientRect(s, r, RGB(248, 249, 251), RGB(238, 241, 245)); GdiRoundFrame(s, r, 1, RGB(202, 208, 217)); }
        }
        FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - TextW(name) / 2, r.top + (r.bottom - r.top) / 2 + 4, name, ink);
    }
    /* "Tell me", or the search box */
    if (SearchRect.right) {
        if (ERA_2016) {
            OfcGlyph(s, MakeRect(SearchRect.left, SearchRect.top + 2, 16, 16), G_STAR, WHITE);
            FontDrawFit(s, Apxw.FontUi, SearchRect.left + 20, SearchRect.top + 14, "Tell me what you want to do...", Mix(a, WHITE, 190), SearchRect.right - SearchRect.left - 20);
        } else {
            GdiRoundRect(s, SearchRect, 4, WHITE, WHITE);
            GdiRoundFrame(s, SearchRect, 4, RGB(209, 209, 209));
            OfcGlyph(s, MakeRect(SearchRect.left + 6, SearchRect.top + 4, 16, 16), G_FIND, RGB(96, 96, 96));
            FontDrawFit(s, Apxw.FontUi, SearchRect.left + 28, SearchRect.top + 16, "Search", RGB(110, 110, 110), SearchRect.right - SearchRect.left - 32);
        }
    }
    /* minimize the ribbon, help */
    ULONG gl = ERA_2016 ? WHITE : INK;
    BOOLEAN mh = w->Hot == OFC_MINIMIZE, hh = w->Hot == OFC_HELP;
    if (ERA_2016) { if (mh) GdiFillRect(s, MinRect, Mix(a, RGB(0, 0, 0), 40)); } else ButtonFace(s, MinRect, mh, FALSE);
    LONG cx = (MinRect.left + MinRect.right) / 2, cy = MinRect.top + 7;
    for (int k = 0; k < 4; k++) HLine(s, B->Minimized ? cx - 3 + k : cx - k, cy + k, B->Minimized ? 7 - 2 * k : 1 + 2 * k, gl);
    if (ERA_2016) { if (hh) GdiFillRect(s, HelpRect, Mix(a, RGB(0, 0, 0), 40)); } else ButtonFace(s, HelpRect, hh, FALSE);
    if (ERA_FLAT) {
        GdiRoundFrame(s, MakeRect(HelpRect.left + 3, HelpRect.top + 2, 14, 14), 7, gl);
        FontDraw(s, Apxw.FontUi, HelpRect.left + 7, HelpRect.top + 13, "?", gl);
    } else {
        GdiRoundRect(s, MakeRect(HelpRect.left + 3, HelpRect.top + 2, 14, 14), 7, RGB(90, 150, 230), RGB(30, 90, 190));
        FontDraw(s, Apxw.FontUiBold, HelpRect.left + 7, HelpRect.top + 13, "?", WHITE);
    }
}

static VOID PaintQat(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!QatHere(B)) return;
    if (QatRowShown(B)) {
        RECT q = QatRow(B, c);
        if (ERA_2007) GdiGradientRect(s, q, RGB(220, 233, 250), RGB(198, 217, 242));
        else GdiGradientRect(s, q, RGB(234, 238, 243), RGB(221, 227, 235));
        HLine(s, q.left, q.bottom - 1, q.right - q.left, ERA_2007 ? RGB(141, 178, 227) : RGB(176, 184, 196));
    }
    for (ULONG i = 0; i < B->QatCount; i++) {
        const OFC_ITEM *it = &B->Qat[i];
        OFC_STATE st;
        StateOf(B, it, &st);
        RECT r = QatRect(B, c, i);
        BOOLEAN hot = w->Hot == it->Id && !st.Disabled;
        ULONG ink = st.Disabled ? INK_OFF : INK;
        if (ERA_2016) { if (hot) GdiFillRect(s, r, Mix(B->App->Accent, RGB(0, 0, 0), 40)); ink = st.Disabled ? Mix(B->App->Accent, WHITE, 120) : WHITE; }
        else ButtonFace(s, r, hot, hot && w->Pressed == it->Id);
        OfcGlyph(s, MakeRect(r.left + 3, r.top + 3, 16, 16), it->Glyph, ink);
    }
}

/* ToolTips */
static int TipId;
static ULONGLONG TipSince;
static BOOLEAN TipShown;
static const OFC_ITEM *FindItem(OFC_BAR *B, int Id, RECT *r)
{
    for (ULONG i = 0; i < SlotCount; i++) if (Slots[i].It->Id == Id) { if (r) *r = Slots[i].R; return Slots[i].It; }
    for (ULONG i = 0; i < B->QatCount; i++) if (B->Qat[i].Id == Id) { if (r) *r = MakeRect(0, 0, 0, 0); return &B->Qat[i]; }
    return NULL;
}
static VOID PaintTip(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!TipShown || TipId != w->Hot || OfcOverlayOpen() || ShPopupMenuOpen() || MenuOpen >= 0) return;
    RECT ir;
    const OFC_ITEM *it = FindItem(B, TipId, &ir);
    PCSTR title = NULL, body = NULL;
    CHAR t[96];
    if (it) {
        PCSTR tip = it->Tip ? it->Tip : it->Text;
        if (!tip) return;
        PCSTR nl = strchr(tip, '\n');
        if (nl) { ULONG n = (ULONG)MIN((SIZE_T)(nl - tip), sizeof(t) - 1); memcpy(t, tip, n); t[n] = 0; title = t; body = nl + 1; }
        else title = tip;
        if (ir.right == 0) ir = QatRect(B, c, (ULONG)(it - B->Qat));
    } else if (TipId == OFC_FILE && !ERA_CLASSIC) {
        if (ERA_2007) { title = "Office Button"; body = "Click here to open, save or print, and to see everything else you can do with your document."; }
        else { title = "File"; body = "Open, save, print and share, in Backstage view."; }
        ir = FileRect;
    }
    else if (TipId == OFC_MINIMIZE && !ERA_CLASSIC) { title = B->Minimized ? "Expand the Ribbon (Ctrl+F1)" : "Minimize the Ribbon (Ctrl+F1)"; body = "Show only the tab names on the Ribbon."; ir = MinRect; }
    else if (TipId == OFC_HELP && !ERA_CLASSIC) { title = "Help (F1)"; body = "About this program, and how to get started."; ir = HelpRect; }
    else return;
    if (ERA_CLASSIC) body = NULL;                   /* the classic eras: a plain yellow tip with the name */
    /* wrap the body to 230 pixels */
    LONG wmax = 240, lines = 0;
    CHAR wrapped[8][80];
    if (body) {
        PCSTR p = body;
        while (*p && lines < 8) {
            ULONG n = 0, last = 0;
            while (p[n] && p[n] != '\n' && n < 79) {
                CHAR save[80];
                memcpy(save, p, n + 1); save[n + 1] = 0;
                if (FontMeasure(Apxw.FontUi, save) > 228 && last) break;
                if (p[n] == ' ') last = n;
                n++;
            }
            if (p[n] && p[n] != '\n' && last) n = last;
            memcpy(wrapped[lines], p, n); wrapped[lines][n] = 0;
            lines++;
            p += n;
            while (*p == ' ' || *p == '\n') p++;
        }
    }
    if (ERA_CLASSIC) {
        CHAR plain[96];
        strncpy(plain, title, sizeof(plain) - 1); plain[sizeof(plain) - 1] = 0;
        PCHAR paren = strstr(plain, " (");
        if (paren) *paren = 0;
        LONG tw = TextW(plain) + 8;
        RECT r = MakeRect(MIN(ir.left + 8, c.right - tw - 4), ir.bottom + 4, tw, 18);
        GdiFillRect(s, r, RGB(255, 255, 225));
        GdiRoundFrame(s, r, 0, RGB(0, 0, 0));
        FontDraw(s, Apxw.FontUi, r.left + 4, r.top + 13, plain, RGB(0, 0, 0));
        return;
    }
    LONG h = 26 + lines * 16 + (lines ? 6 : -4);
    LONG x = MIN(ir.left, c.right - wmax - 4);
    LONG rb = c.top + TabsH() + RibbonH();
    LONG y = it && !(QatRowShown(B) && ir.top > QatRow(B, c).top - 2 && ir.top < QatRow(B, c).bottom) && !B->Minimized && ir.top < rb && ir.top >= c.top + TabsH()
             ? rb + 2 : ir.bottom + 4;
    RECT r = MakeRect(x, y, wmax, h);
    GdiFillRect(s, MakeRect(r.left + 2, r.top + 3, wmax, h), ARGB(60, 0, 0, 0));
    if (ERA_FLAT) GdiFillRect(s, r, WHITE); else GdiGradientRect(s, r, WHITE, RGB(229, 230, 242));
    GdiRoundFrame(s, r, 0, ERA_FLAT ? RGB(190, 190, 190) : RGB(118, 118, 118));
    FontDrawFit(s, Apxw.FontUiBold, r.left + 8, r.top + 18, title, RGB(76, 76, 76), wmax - 16);
    for (LONG i = 0; i < lines; i++) FontDraw(s, Apxw.FontUi, r.left + 14, r.top + 38 + i * 16, wrapped[i], RGB(76, 76, 76));
}

/* Backstage's pages, wherever they're drawn */
static VOID PaintInfo(OFC_BAR *B, PSURFACE s, LONG x, LONG y, LONG right, PAPXFONT big, PAPXFONT mid, ULONG TitleC)
{
    CHAR t[300];
    _snprintf(t, sizeof(t), "Information about %s", B->DocName ? B->DocName : "this document");
    FontDrawFit(s, big, x, y, t, TitleC, right - x - 16);
    y += 34;
    PCSTR info = B->Info ? B->Info() : NULL;
    if (!info || !*info) { FontDraw(s, Apxw.FontUi, x, y, "The document hasn't been saved yet.", RGB(90, 96, 108)); return; }
    FontDraw(s, mid, x, y + 6, "Properties", INK);
    y += 30;
    while (*info) {
        PCSTR tab = strchr(info, '\t'), nl = strchr(info, '\n');
        if (!nl) nl = info + strlen(info);
        ULONG n = (ULONG)MIN((SIZE_T)(nl - info), sizeof(t) - 1);
        memcpy(t, info, n); t[n] = 0;
        if (tab && tab < nl) {
            t[tab - info] = 0;
            FontDraw(s, Apxw.FontUi, x, y, t, RGB(90, 96, 108));
            FontDrawFit(s, Apxw.FontUi, x + 130, y, t + (tab - info) + 1, INK, right - x - 150);
        } else FontDraw(s, Apxw.FontUi, x, y, t, INK);
        y += 20;
        info = *nl ? nl + 1 : nl;
    }
}
static VOID PaintHelpPage(OFC_BAR *B, PSURFACE s, LONG x, LONG y, LONG right, PAPXFONT big, PAPXFONT mid, ULONG TitleC)
{
    ULONG acc = B->App->Accent;
    CHAR t[160];
    FontDraw(s, big, x, y, ERA_FLAT ? "Account" : "Support", TitleC);
    RECT logo = MakeRect(x, y + 24, 72, 72);
    if (ERA_FLAT) GdiFillRect(s, logo, acc); else GdiRoundRect(s, logo, 8, Mix(acc, WHITE, 60), B->App->AccentDark);
    OfcGlyphLarge(s, MakeRect(logo.left + 20, logo.top + 20, 32, 32), B->App->Glyph);
    PAPXFONT h1 = WebFont(APEX_FONT_SANS, TRUE, FALSE, 20);
    FontDraw(s, h1, x + 90, y + 46, B->App->Name, INK);
    FontDraw(s, Apxw.FontUi, x + 90, y + 66, B->App->Tagline ? B->App->Tagline : "Part of Apex Office", RGB(90, 96, 108));
    FontDraw(s, Apxw.FontUi, x + 90, y + 84, OFC_PRODUCT ", in the style of " OFC_LIKE, RGB(90, 96, 108));
    _snprintf(t, sizeof(t), "Product Activated  -  %s, %s", ShEditionName(), APEX_BITS == 64 ? "64-bit" : "32-bit");
    FontDraw(s, mid, x, y + 128, t, RGB(30, 120, 50));
    LONG hy = y + 160;
    static PCSTR const tips[] = {
        "Getting started",
        "  The Ribbon has your commands: pick a tab (Home, Insert...), then a button in one of its groups.",
        "  Point at a button for a moment to see what it does. The arrows by group names open more options.",
        "  Ctrl+F1 (or double-clicking a tab) hides the Ribbon to give the document more room.",
        "  The Quick Access Toolbar keeps Save, Undo and Redo one click away.",
        "  File opens this Backstage view: new, open, save, recent documents and information.",
    };
    for (ULONG i = 0; i < ARRAYSIZE(tips); i++) {
        PCSTR tip = tips[i];
        if (ERA_2007 && i == 5) tip = "  The Office Button opens the Office menu: new, open, save and your recent documents.";
        FontDrawFit(s, i ? Apxw.FontUi : Apxw.FontUiBold, x, hy, tip, i ? RGB(70, 76, 88) : INK, right - x - 16);
        hy += 20;
    }
}
static VOID PaintTemplate(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT r, ULONG i)
{
    ULONG acc = B->App->Accent;
    BOOLEAN hot = w->Hot == OFC_BS + 200 + (int)i;
    if (hot) { if (ERA_FLAT) GdiFillRect(s, r, ERA_365 ? RGB(240, 240, 240) : Mix(WHITE, acc, 30)); else { GdiRoundRect(s, r, 2, HOT_TOP, HOT_BOTTOM); GdiRoundFrame(s, r, 2, HOT_BORDER); } }
    RECT pg = MakeRect(r.left + 23, r.top + 8, 64, 78);
    GdiFillRect(s, MakeRect(pg.left + 2, pg.top + 3, 64, 78), ARGB(50, 0, 0, 0));
    GdiFillRect(s, pg, WHITE);
    GdiRoundFrame(s, pg, 0, RGB(180, 186, 196));
    if (i) { GdiFillRect(s, MakeRect(pg.left + 6, pg.top + 8, 52, 8), Mix(WHITE, acc, 160)); for (int l = 0; l < 6; l++) HLine(s, pg.left + 6, pg.top + 24 + l * 7, l % 3 == 2 ? 30 : 52, RGB(196, 200, 208)); }
    OfcGlyphLarge(s, MakeRect(pg.left + 16, pg.top + 30, 32, 32), i ? B->App->Glyph : G_NONE);
    LONG tw = TextW(B->App->Templates[i]);
    FontDrawFit(s, Apxw.FontUi, MAX(r.left + 4, (r.left + r.right) / 2 - tw / 2), r.top + 104, B->App->Templates[i], INK, r.right - r.left - 8);
}
static VOID PaintRecentRow(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT r, ULONG i)
{
    if (w->Hot == OFC_BS + 100 + (int)i) { if (ERA_FLAT) GdiFillRect(s, r, ERA_365 ? RGB(240, 240, 240) : Mix(WHITE, B->App->Accent, 30)); else GdiRoundRect(s, r, 2, HOT_TOP, HOT_BOTTOM); }
    OfcGlyph(s, MakeRect(r.left + 8, r.top + 12, 16, 16), B->App->Glyph, INK);
    CHAR leaf[128], path[300];
    OfcLeafUtf8(Recent[i], leaf, sizeof(leaf));
    ShUtf16ToUtf8(path, sizeof(path), Recent[i], (ULONG)wcslen(Recent[i]));
    FontDrawFit(s, ERA_FLAT ? Apxw.FontUi : Apxw.FontUiBold, r.left + 34, r.top + 17, leaf, INK, r.right - r.left - 40);
    FontDrawFit(s, Apxw.FontSmall, r.left + 34, r.top + 33, path, RGB(110, 116, 126), r.right - r.left - 40);
}

/* Office 2007's Office menu */
static VOID PaintOfficeMenu(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT a = BsArea(c);
    GdiFillRect(s, MakeRect(a.left + 4, a.top + 5, a.right - a.left, a.bottom - a.top), ARGB(60, 0, 0, 0));
    GdiGradientRect(s, a, RGB(221, 234, 250), RGB(194, 214, 240));
    GdiRoundFrame(s, a, 3, RGB(125, 159, 210));
    RECT left = MakeRect(a.left + 4, a.top + 4, 176, a.bottom - a.top - 36), right = MakeRect(left.right + 2, a.top + 4, a.right - left.right - 6, a.bottom - a.top - 36);
    GdiFillRect(s, left, WHITE);
    GdiFillRect(s, right, RGB(250, 251, 253));
    VLine(s, right.left, right.top, right.bottom - right.top, RGB(197, 210, 230));
    for (int k = 0; k < BSI_COUNT; k++) {
        if (!(B->App->Backstage & BsItems[k].Flag) || k == BSI_EXIT) continue;
        RECT r = BsItemRect(B, c, k);
        BOOLEAN hot = w->Hot == OFC_BS + k, sel = BsItems[k].Page && B->BsPage == k;
        ButtonFace(s, r, hot || sel, FALSE);
        UCHAR g = BsItems[k].Glyph ? BsItems[k].Glyph : k == BSI_INFO ? G_INFO : k == BSI_RECENT ? G_RECENT : k == BSI_NEW ? G_NEW : G_HELP;
        OfcGlyphLarge(s, MakeRect(r.left + 2, r.top + 2, 32, 32), g);
        static PCSTR const names[BSI_COUNT] = { "Save", "Save As", "Open", "Close", "Prepare", "Recent", "New", "Help", "Exit" };
        FontDraw(s, Apxw.FontUi, r.left + 42, r.top + 23, names[k], INK);
        if (BsItems[k].Page) Arrow(s, r.right - 8, r.top + 16, INK);
    }
    /* the right side: what the page on the left points at */
    LONG x = right.left + 8, y = right.top + 18;
    switch (B->BsPage) {
    case BSI_NEW:
        FontDraw(s, Apxw.FontUiBold, x, y, "New Document", INK);
        HLine(s, x, y + 6, right.right - x - 8, RGB(197, 210, 230));
        for (ULONG i = 0; i < B->App->TemplateCount; i++) {
            RECT r = BsTemplateRect(c, i);
            if (r.bottom > right.bottom) break;
            if (w->Hot == OFC_BS + 200 + (int)i) ButtonFace(s, r, TRUE, FALSE);
            OfcGlyph(s, MakeRect(r.left + 4, r.top + 2, 16, 16), i ? B->App->Glyph : G_NEW, INK);
            FontDrawFit(s, Apxw.FontUi, r.left + 26, r.top + 15, B->App->Templates[i], INK, r.right - r.left - 30);
        }
        break;
    case BSI_INFO:
        PaintInfo(B, s, x, y, right.right, Apxw.FontUiBold, Apxw.FontUiBold, INK);
        break;
    case BSI_HELP:
        FontDraw(s, Apxw.FontUiBold, x, y, B->App->Name, INK);
        HLine(s, x, y + 6, right.right - x - 8, RGB(197, 210, 230));
        FontDrawFit(s, Apxw.FontUi, x, y + 26, B->App->Tagline ? B->App->Tagline : "Part of Apex Office", INK, right.right - x - 8);
        FontDrawFit(s, Apxw.FontUi, x, y + 46, OFC_PRODUCT ", in the style of " OFC_LIKE, RGB(90, 96, 108), right.right - x - 8);
        FontDrawFit(s, Apxw.FontUi, x, y + 76, "The Office Button opens this menu. The Ribbon's tabs have", RGB(70, 76, 88), right.right - x - 8);
        FontDrawFit(s, Apxw.FontUi, x, y + 94, "everything else; Ctrl+F1 hides the Ribbon.", RGB(70, 76, 88), right.right - x - 8);
        break;
    default:
        FontDraw(s, Apxw.FontUiBold, x, y, "Recent Documents", INK);
        HLine(s, x, y + 6, right.right - x - 8, RGB(197, 210, 230));
        LoadRecent(B);
        if (!RecentCount) FontDraw(s, Apxw.FontUi, x, y + 28, "Documents you open show up here.", RGB(90, 96, 108));
        for (ULONG i = 0; i < RecentCount; i++) {
            RECT r = BsRecentRect(c, i);
            if (r.bottom > right.bottom) break;
            if (w->Hot == OFC_BS + 100 + (int)i) ButtonFace(s, r, TRUE, FALSE);
            CHAR leaf[128], t[140];
            OfcLeafUtf8(Recent[i], leaf, sizeof(leaf));
            _snprintf(t, sizeof(t), "%lu  %s", i + 1, leaf);
            FontDrawFit(s, Apxw.FontUi, r.left + 6, r.top + 15, t, INK, r.right - r.left - 10);
        }
    }
    if (B->App->Backstage & OBS_EXIT) {
        RECT ex = BsItemRect(B, c, BSI_EXIT);
        BOOLEAN hot = w->Hot == OFC_BS + BSI_EXIT;
        GdiRoundRect(s, ex, 2, hot ? HOT_TOP : RGB(247, 250, 254), hot ? HOT_BOTTOM : RGB(218, 230, 246));
        GdiRoundFrame(s, ex, 2, hot ? HOT_BORDER : RGB(141, 178, 227));
        FontDrawFit(s, Apxw.FontUi, ex.left + 8, ex.top + 15, "Exit", INK, ex.right - ex.left - 10);
    }
}

static VOID PaintBackstage(OFC_BAR *B, PSHWINDOW w, PSURFACE s, RECT c)
{
    if (ERA_2007) { PaintOfficeMenu(B, w, s, c); return; }
    RECT a = BsArea(c);
    ULONG acc = B->App->Accent;
    RECT nav = MakeRect(a.left, a.top, BS_NAV_W, a.bottom - a.top);
    if (ERA_2013 || ERA_2016) GdiFillRect(s, nav, acc);
    else if (ERA_365) GdiFillRect(s, nav, RGB(240, 240, 240));
    else {
        GdiGradientRect(s, nav, Mix(WHITE, acc, 34), Mix(WHITE, acc, 18));
        VLine(s, nav.right - 1, nav.top, nav.bottom - nav.top, Mix(WHITE, acc, 90));
    }
    GdiFillRect(s, MakeRect(nav.right, a.top, a.right - nav.right, a.bottom - a.top), WHITE);
    if (OverWindow()) {                             /* the back arrow */
        RECT b = BsBackRect(c);
        BOOLEAN hot = w->Hot == OFC_BSBACK;
        ULONG ink = ERA_365 ? INK : WHITE;
        if (hot) GdiRoundRect(s, b, 17, ERA_365 ? RGB(224, 224, 224) : Mix(acc, RGB(0, 0, 0), 40), ERA_365 ? RGB(224, 224, 224) : Mix(acc, RGB(0, 0, 0), 40));
        GdiRoundFrame(s, b, 17, ink);
        LONG ax = b.left + 10, ay = b.top + 17;
        GdiFillRect(s, MakeRect(ax, ay - 1, 15, 2), ink);
        for (LONG k = 0; k < 6; k++) { GdiFillRect(s, MakeRect(ax + k, ay - 1 - k, 2, 1), ink); GdiFillRect(s, MakeRect(ax + k, ay + k, 2, 1), ink); }
    }
    for (int k = 0; k < BSI_COUNT; k++) {
        if (!(B->App->Backstage & BsItems[k].Flag)) continue;
        RECT r = BsItemRect(B, c, k);
        BOOLEAN hot = w->Hot == OFC_BS + k, sel = BsItems[k].Page && B->BsPage == k;
        ULONG ink = INK;
        PCSTR text = BsItems[k].Text;
        if (ERA_365 && k == BSI_NEW) text = "Home";
        if (ERA_2013 || ERA_2016) {
            if (sel) GdiFillRect(s, r, Mix(acc, RGB(0, 0, 0), 50));
            else if (hot) GdiFillRect(s, r, Mix(acc, WHITE, 40));
            ink = WHITE;
            FontDraw(s, WebFont(APEX_FONT_SANS, FALSE, FALSE, 15), r.left + 24, r.top + 21, text, ink);
            continue;
        }
        if (ERA_365) {
            if (sel || hot) GdiRoundRect(s, InflateRectR(r, -4), 4, sel ? RGB(224, 224, 224) : RGB(232, 232, 232), sel ? RGB(224, 224, 224) : RGB(232, 232, 232));
            if (sel) GdiRoundRect(s, MakeRect(r.left + 6, r.top + 10, 3, r.bottom - r.top - 20), 1, acc, acc);
            UCHAR g = BsItems[k].Glyph ? BsItems[k].Glyph : k == BSI_INFO ? G_INFO : k == BSI_RECENT ? G_RECENT : k == BSI_NEW ? G_PAGE : G_HELP;
            OfcGlyph(s, MakeRect(r.left + 16, r.top + 8, 16, 16), g, INK);
            FontDraw(s, Apxw.FontUi, r.left + 40, r.top + 20, text, INK);
            continue;
        }
        if (sel) {
            GdiGradientRect(s, r, Mix(acc, WHITE, 40), B->App->AccentDark);
            for (int i = 0; i < 8; i++) VLine(s, r.right + 1 + i, (r.top + r.bottom) / 2 - 8 + i, 16 - 2 * i, WHITE);
        } else if (hot) GdiRoundRect(s, r, 2, Mix(WHITE, acc, 60), Mix(WHITE, acc, 90));
        ink = sel ? WHITE : INK;
        if (BsItems[k].Glyph) {
            OfcGlyph(s, MakeRect(r.left + 8, r.top + 5, 16, 16), BsItems[k].Glyph, ink);
            FontDraw(s, Apxw.FontUi, r.left + 32, r.top + 17, text, ink);
        } else FontDraw(s, Apxw.FontUiBold, r.left + 12, r.top + 22, text, ink);
    }
    LONG x = nav.right + (ERA_FLAT ? 36 : 24), y = a.top + (ERA_FLAT ? 52 : 40);
    PAPXFONT big = WebFont(APEX_FONT_SANS, FALSE, FALSE, ERA_FLAT ? 30 : 24), mid = WebFont(APEX_FONT_SANS, TRUE, FALSE, 16);
    ULONG tc = ERA_FLAT ? (ERA_365 ? INK : Mix(acc, RGB(0, 0, 0), 30)) : Mix(acc, RGB(0, 0, 0), 60);
    switch (B->BsPage) {
    case BSI_INFO: PaintInfo(B, s, x, y, a.right, big, mid, tc); break;
    case BSI_RECENT:
        FontDraw(s, big, x, y, ERA_FLAT ? "Open" : "Recent Documents", tc);
        if (ERA_FLAT) FontDraw(s, mid, x, y + 30, "Recent Documents", INK);
        if (!RecentCount) FontDraw(s, Apxw.FontUi, x, y + (ERA_FLAT ? 54 : 34), "Documents you open and save show up here.", RGB(90, 96, 108));
        for (ULONG i = 0; i < RecentCount; i++) {
            RECT r = BsRecentRect(c, i);
            if (ERA_FLAT) r.top += 24, r.bottom += 24, r.left += 12, r.right += 12;
            if (r.bottom > a.bottom) break;
            PaintRecentRow(B, w, s, r, i);
        }
        break;
    case BSI_NEW: {
        if (ERA_365) {                              /* Home: a greeting, new, and recent underneath */
            LONG hour = OfcNowMinutes() / 60;
            FontDraw(s, big, x, y, hour < 12 ? "Good morning" : hour < 18 ? "Good afternoon" : "Good evening", INK);
            FontDraw(s, mid, x, y + 36, "New", INK);
            for (ULONG i = 0; i < B->App->TemplateCount; i++) {
                RECT r = BsTemplateRect(c, i);
                if (r.right > a.right) break;
                PaintTemplate(B, w, s, r, i);
            }
            FontDraw(s, mid, x, a.top + 262, "Recent", INK);
            LoadRecent(B);
            if (!RecentCount) FontDraw(s, Apxw.FontUi, x, a.top + 290, "Documents you open and save show up here.", RGB(90, 96, 108));
            for (ULONG i = 0; i < RecentCount; i++) { RECT r = BsRecentRect(c, i); if (r.bottom > a.bottom) break; PaintRecentRow(B, w, s, r, i); }
            break;
        }
        FontDraw(s, big, x, y, ERA_FLAT ? "New" : "Available Templates", tc);
        for (ULONG i = 0; i < B->App->TemplateCount; i++) {
            RECT r = BsTemplateRect(c, i);
            if (ERA_FLAT) r.top += 16, r.bottom += 16, r.left += 12, r.right += 12;
            if (r.bottom > a.bottom) break;
            PaintTemplate(B, w, s, r, i);
        }
        break;
    }
    case BSI_HELP: PaintHelpPage(B, s, x, y, a.right, big, mid, tc); break;
    }
}

/* the status bar */
static VOID PaintStatus(OFC_BAR *B, PSURFACE s, RECT c, PCSTR Status, PCSTR StatusRight)
{
    LONG h = StatusH();
    RECT sb = MakeRect(c.left, c.bottom - h, c.right - c.left, h);
    ULONG ink = RGB(50, 56, 68);
    if (ERA_2000) { GdiFillRect(s, sb, FACE); Bevel(s, MakeRect(sb.left + 2, sb.top + 2, sb.right - sb.left - 4 - 120, h - 3), TRUE); Bevel(s, MakeRect(sb.right - 120, sb.top + 2, 118, h - 3), TRUE); ink = RGB(0, 0, 0); }
    else if (ERA_XP) { GdiFillRect(s, sb, RGB(236, 233, 216)); HLine(s, sb.left, sb.top, sb.right - sb.left, RGB(172, 168, 153)); ink = RGB(0, 0, 0); }
    else if (ERA_2007) { GdiGradientRect(s, sb, RGB(221, 234, 250), RGB(190, 212, 240)); HLine(s, sb.left, sb.top, sb.right - sb.left, RGB(141, 178, 227)); ink = RGB(21, 66, 139); }
    else if (ERA_2013 || ERA_2016) { GdiFillRect(s, sb, B->App->Accent); ink = WHITE; }
    else if (ERA_365) { GdiFillRect(s, sb, RGB(240, 240, 240)); ink = RGB(66, 66, 66); }
    else { GdiGradientRect(s, sb, RGB(232, 236, 241), RGB(208, 215, 225)); HLine(s, sb.left, sb.top, sb.right - sb.left, RGB(172, 180, 192)); }
    LONG rw = StatusRight ? FontMeasure(Apxw.FontSmall, StatusRight) : 0, ty = sb.top + h / 2 + 4;
    FontDrawFit(s, Apxw.FontSmall, sb.left + 10, ty, Status ? Status : "Ready", ink, sb.right - sb.left - rw - 40);
    if (StatusRight) FontDraw(s, Apxw.FontSmall, sb.right - rw - 12, ty, StatusRight, ink);
}

VOID OfcPaintChrome(PSHWINDOW w, PSURFACE s, RECT c, OFC_BAR *B, PCSTR Status, PCSTR StatusRight)
{
    Acc = B->App->Accent;
    FixTab(B);
    Layout(B, c);
    if (B->Backstage && OverWindow()) { PaintBackstage(B, w, s, c); return; }
    PaintTabs(B, w, s, c);
    if (B->Backstage && !ERA_2007) { PaintBackstage(B, w, s, c); return; }
    if (!RibbonHidden(B)) PaintRibbon(B, w, s, c);
    PaintQat(B, w, s, c);
    PaintTaskPane(B, w, s, c);
    PaintStatus(B, s, c, Status, StatusRight);
    PaintPopups(B, w, s);
    PaintMenu(B, w, s);
    if (B->Backstage && ERA_2007) PaintBackstage(B, w, s, c);
    PaintTip(B, w, s, c);
}

/* ============================================================ hit testing and clicks */
int OfcHitTest(OFC_BAR *B, RECT c, LONG x, LONG y)
{
    FixTab(B);
    LastX = x; LastY = y;
    Layout(B, c);
    /* an open menu takes everything */
    if (MenuOpen >= 0) {
        for (ULONG i = 0; i < EntCount; i++) if (Ents[i].Kind != ME_SEP && PtInRect(&Ents[i].R, x, y)) return OFC_MENU_ENTRY + (int)i;
        if (PtInRect(&MenuRect, x, y)) return -1;
    }
    if (B->Backstage && ERA_2007) {
        RECT a = BsArea(c);
        if (PtInRect(&FileRect, x, y)) return OFC_FILE;
        if (!PtInRect(&a, x, y)) return OFC_OUTSIDE;
        for (int k = 0; k < BSI_COUNT; k++) {
            if (!(B->App->Backstage & BsItems[k].Flag)) continue;
            RECT r = BsItemRect(B, c, k);
            if (PtInRect(&r, x, y)) return OFC_BS + k;
        }
        if (B->BsPage == BSI_NEW) for (ULONG i = 0; i < B->App->TemplateCount; i++) { RECT r = BsTemplateRect(c, i); if (PtInRect(&r, x, y)) return OFC_BS + 200 + (int)i; }
        if (B->BsPage == BSI_RECENT) for (ULONG i = 0; i < RecentCount; i++) { RECT r = BsRecentRect(c, i); if (PtInRect(&r, x, y)) return OFC_BS + 100 + (int)i; }
        return -1;
    }
    if (!(B->Backstage && OverWindow())) {
        if (PtInRect(&FileRect, x, y)) return OFC_FILE;
        if (ERA_CLASSIC && PtInRect(&EditRect, x, y)) return OFC_EDITMENU;
        for (ULONG i = 0; i < TabCount; i++) if (PtInRect(&TabRects[i], x, y)) return OFC_TABID + TabOf[i];
        if (PtInRect(&MinRect, x, y)) return OFC_MINIMIZE;
        if (PtInRect(&HelpRect, x, y)) return OFC_HELP;
        if (QatInTabs(B)) for (ULONG i = 0; i < B->QatCount; i++) {
            RECT r = QatRect(B, c, i);
            if (PtInRect(&r, x, y)) { OFC_STATE st; StateOf(B, &B->Qat[i], &st); return st.Disabled ? -1 : B->Qat[i].Id; }
        }
        if (MenuOpen >= 0) return OFC_OUTSIDE;
        if (y >= c.top && y < c.top + TabsH()) return -1;
    }
    if (B->Backstage) {
        RECT a = BsArea(c);
        if (!PtInRect(&a, x, y)) return 0;
        if (OverWindow()) { RECT b = BsBackRect(c); if (PtInRect(&b, x, y)) return OFC_BSBACK; }
        for (int k = 0; k < BSI_COUNT; k++) {
            if (!(B->App->Backstage & BsItems[k].Flag)) continue;
            RECT r = BsItemRect(B, c, k);
            if (PtInRect(&r, x, y)) return OFC_BS + k;
        }
        LONG dx = ERA_FLAT && !ERA_365 ? 12 : 0;
        if (B->BsPage == BSI_RECENT || (ERA_365 && B->BsPage == BSI_NEW))
            for (ULONG i = 0; i < RecentCount; i++) {
                RECT r = BsRecentRect(c, i);
                if (ERA_FLAT && B->BsPage == BSI_RECENT) r.top += 24, r.bottom += 24, r.left += dx, r.right += dx;
                if (PtInRect(&r, x, y)) return OFC_BS + 100 + (int)i;
            }
        if (B->BsPage == BSI_NEW) for (ULONG i = 0; i < B->App->TemplateCount; i++) {
            RECT r = BsTemplateRect(c, i);
            if (ERA_FLAT && !ERA_365) r.top += 16, r.bottom += 16, r.left += dx, r.right += dx;
            if (PtInRect(&r, x, y)) return OFC_BS + 200 + (int)i;
        }
        return -1;
    }
    /* the open popups first */
    if (MoreGallery) {
        if (PtInRect(&MoreRect, x, y)) {
            const OFC_ITEM *mg = FindAnyItem(B, MoreGallery);
            if (mg) {
                OFC_STATE st;
                StateOf(B, mg, &st);
                LONG per = MAX(1, (MoreRect.right - MoreRect.left - 4) / st.TileW);
                LONG k = (x - MoreRect.left - 2) / st.TileW + (y - MoreRect.top - 2) / st.TileH * per;
                if (x - MoreRect.left - 2 < per * st.TileW && k >= 0 && k < st.Count) return OFC_TILE(MoreGallery, k);
            }
            return -1;
        }
    }
    { int t = TaskHit(B, c, x, y); if (t) return t; }
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && (PopupGroup < 0 || !PtInRect(&PopupRect, x, y))) continue;
        for (ULONG i = 0; i < SlotCount; i++) {
            SLOT *sl = &Slots[i];
            if (sl->Popup != (pass == 0) || !PtInRect(&sl->R, x, y)) continue;
            const OFC_ITEM *it = sl->It;
            if (it->Kind == OB_LABEL) return -1;
            OFC_STATE st;
            StateOf(B, it, &st);
            if (st.Disabled) return -1;
            if (it->Kind == OB_GALLERY && !sl->Tool) {
                LONG gx = sl->R.right - 15;
                if (x >= gx) { LONG bh = (sl->R.bottom - sl->R.top) / 3; return OFC_GALBTN(it->Id, MIN((y - sl->R.top) / MAX(bh, 1), 2)); }
                LONG perRow = MAX(1, (gx - 1 - sl->R.left - 2) / st.TileW);
                LONG idx = it->Id - OFC_FIRST, first = (idx >= 0 && idx < 64 ? GalleryScroll[idx] : 0) * perRow;
                LONG col = (x - sl->R.left - 2) / st.TileW, row = (y - sl->R.top - 2) / st.TileH;
                LONG k = first + row * perRow + col;
                if (col < perRow && k < st.Count) return OFC_TILE(it->Id, k);
                return -1;
            }
            return it->Id;
        }
        if (pass == 0) {
            const OFC_GROUP *g = Groups[PopupGroup].G;
            if (g->Launcher && x >= PopupRect.right - 18 && y >= PopupRect.bottom - 17) return g->Launcher;
            return -1;
        }
    }
    RECT body = MakeRect(c.left, c.top + TabsH(), c.right - c.left, RibbonHidden(B) ? 0 : RibbonH());
    if (PtInRect(&body, x, y)) {
        for (ULONG gi = 0; gi < GroupCount; gi++) {
            GSLOT *gs = &Groups[gi];
            if (!PtInRect(&gs->R, x, y)) continue;
            if (gs->Collapsed) return OFC_COLLAPSED + (int)gi;
            if (gs->G->Launcher && x >= gs->R.right - 18 && y >= gs->R.bottom - 17) return gs->G->Launcher;
        }
        return -1;
    }
    if (QatRowShown(B)) {
        RECT q = QatRow(B, c);
        if (PtInRect(&q, x, y)) {
            for (ULONG i = 0; i < B->QatCount; i++) {
                RECT r = QatRect(B, c, i);
                if (PtInRect(&r, x, y)) {
                    OFC_STATE st;
                    StateOf(B, &B->Qat[i], &st);
                    return st.Disabled ? -1 : B->Qat[i].Id;
                }
            }
            return -1;
        }
    }
    RECT sb = MakeRect(c.left, c.bottom - StatusH(), c.right - c.left, StatusH());
    if (PtInRect(&sb, x, y)) return -1;
    return 0;
}

VOID OfcCloseBackstage(OFC_BAR *B, PSHWINDOW w) { if (B->Backstage) { B->Backstage = FALSE; ShInvalidateWindow(w); } }

VOID OfcShowTab(OFC_BAR *B, PSHWINDOW w, PCSTR Name)
{
    for (ULONG i = 0; i < B->TabCount; i++)
        if (!strcmp(B->Tabs[i].Name, Name) && TabVisible(B, i)) { B->Tab = (int)i; ShInvalidateWindow(w); return; }
}

static VOID OpenBackstage(OFC_BAR *B, BOOLEAN On)
{
    B->Backstage = On;
    if (On) { LoadRecent(B); B->BsPage = FirstPage(B); }
    PopupGroup = -1; MoreGallery = 0;
}

static VOID AboutBox(OFC_BAR *B, PSHWINDOW w)
{
    CHAR t[400], title[80];
    _snprintf(title, sizeof(title), "About %s", B->App->Name);
    _snprintf(t, sizeof(t), "%s\n%s\n\n%s (" OFC_LIKE " style)\n%s, %s\n\nCopyright (c) Apex Studios",
              B->App->Name, B->App->Tagline ? B->App->Tagline : "Part of Apex Office", OFC_PRODUCT, ShEditionName(), APEX_BITS == 64 ? "64-bit" : "32-bit");
    OfcMessage(w, title, t);
}

BOOLEAN OfcClick(OFC_BAR *B, PSHWINDOW w, RECT c, int Id, BOOLEAN Dbl, OFC_COMMAND *Out)
{
    FixTab(B);
    memset(Out, 0, sizeof(*Out));
    Out->Index = -1;
    TipShown = FALSE;
    ShInvalidateWindow(w);
    BOOLEAN keepPopup = FALSE;
    if (Id == OFC_OUTSIDE) { MenuOpen = -1; if (ERA_2007) B->Backstage = FALSE; return FALSE; }
    if (Id == OFC_STDNEW) { Out->Kind = OFC_CMD_NEW; Out->Index = 0; return TRUE; }
    if (Id == OFC_STDOPEN) { Out->Kind = OFC_CMD_OPEN; return TRUE; }
    if (ERA_CLASSIC && (Id == OFC_FILE || Id == OFC_HELP || Id == OFC_EDITMENU || (Id >= OFC_TABID && Id < OFC_TABID + 16))) {   /* a menu's title */
        int m = Id == OFC_FILE ? 0 : Id == OFC_HELP ? 100 : Id == OFC_EDITMENU ? 50 : Id - OFC_TABID + 1;
        MenuOpen = MenuOpen == m ? -1 : m;
        PopupGroup = -1; MoreGallery = 0;
        return FALSE;
    }
    if (Id >= OFC_MENU_ENTRY && Id < OFC_MENU_ENTRY + (int)ARRAYSIZE(Ents)) {
        Layout(B, c);
        MENTRY e = Ents[Id - OFC_MENU_ENTRY];
        MenuOpen = -1;
        switch (e.Kind) {
        case ME_CMD: Out->Kind = e.Arg; return TRUE;
        case ME_TEMPLATE: Out->Kind = OFC_CMD_NEW; Out->Index = e.Arg; return TRUE;
        case ME_RECENT: Out->Kind = OFC_CMD_RECENT; wcsncpy(Out->Path, Recent[e.Arg], 259); return TRUE;
        case ME_ABOUT: AboutBox(B, w); return FALSE;
        case ME_HELPPAGE:
            if (e.Arg == 2) { TaskPane = !TaskPane; return FALSE; }
            if (e.Arg == 1) { if (B->Info) { PCSTR i = B->Info(); CHAR t[600]; strncpy(t, i && *i ? i : "The document hasn't been saved yet.", sizeof(t) - 1); t[sizeof(t) - 1] = 0; for (PCHAR p = t; *p; p++) if (*p == '\t') *p = ':'; OfcMessage(w, "Properties", t); } return FALSE; }
            AboutBox(B, w);
            return FALSE;
        case ME_LAUNCH: Out->Kind = OFC_CMD_ITEM; Out->Id = e.Arg; Out->Anchor = e.R; return TRUE;
        case ME_ITEM:
            if (!e.It) return FALSE;
            if (e.It->Kind == OB_GALLERY) {             /* its tiles, in a grid where the menu was */
                OFC_STATE st;
                StateOf(B, e.It, &st);
                LONG per = MAX(3, MIN(6, (LONG)st.Count));
                LONG rows = (st.Count + per - 1) / per;
                MoreRect = MakeRect(MIN(e.R.left, c.right - per * st.TileW - 8), MenuRect.top, per * st.TileW + 4, rows * st.TileH + 4);
                MoreGallery = e.It->Id;
                return FALSE;
            }
            Out->Kind = OFC_CMD_ITEM; Out->Id = e.It->Id; Out->Anchor = e.R;
            if (e.It->Kind == OB_COLOR) Out->Index = 1;
            return TRUE;
        }
        return FALSE;
    }
    if (Id >= OFC_TASKPANE && Id < OFC_TASKPANE + 64) {
        int n = Id - OFC_TASKPANE, nr, nt;
        if (n == 0) { TaskPane = FALSE; return FALSE; }
        TaskLinkCount(B, &nr, &nt);
        if (n >= 1 && n <= nr) {
            if (n == nr) { Out->Kind = OFC_CMD_OPEN; return TRUE; }
            Out->Kind = OFC_CMD_RECENT; wcsncpy(Out->Path, Recent[n - 1], 259); return TRUE;
        }
        if (n >= 20 && n < 20 + nt) { Out->Kind = OFC_CMD_NEW; Out->Index = n - 20; return TRUE; }
        return FALSE;
    }
    if (Id == OFC_FILE) { OpenBackstage(B, !B->Backstage); return FALSE; }
    if (Id == OFC_BSBACK) { B->Backstage = FALSE; return FALSE; }
    if (Id >= OFC_TABID && Id < OFC_TABID + 16) {
        BOOLEAN same = Id - OFC_TABID == B->Tab;
        B->Tab = Id - OFC_TABID;
        if (B->Backstage) B->Backstage = FALSE;
        else if (Dbl && same) B->Minimized = !B->Minimized;
        else if (B->Minimized && !Dbl) B->Minimized = FALSE;
        PopupGroup = -1; MoreGallery = 0;
        return FALSE;
    }
    if (Id == OFC_MINIMIZE) { B->Minimized = !B->Minimized; PopupGroup = -1; return FALSE; }
    if (Id == OFC_HELP) { if (B->App->Backstage & OBS_HELP) { B->Backstage = TRUE; B->BsPage = BSI_HELP; } return FALSE; }
    if (Id >= OFC_COLLAPSED && Id < OFC_COLLAPSED + 20) { PopupGroup = PopupGroup == Id - OFC_COLLAPSED ? -1 : Id - OFC_COLLAPSED; MoreGallery = 0; return FALSE; }
    if (Id >= OFC_BS && Id < OFC_BS + 0x1000) {
        int n = Id - OFC_BS;
        if (n < BSI_COUNT) {
            if (BsItems[n].Page) { B->BsPage = n; if (n == BSI_RECENT) LoadRecent(B); return FALSE; }
            B->Backstage = FALSE;
            static const int map[BSI_COUNT] = { OFC_CMD_SAVE, OFC_CMD_SAVEAS, OFC_CMD_OPEN, OFC_CMD_CLOSE, 0, 0, 0, 0, OFC_CMD_EXIT };
            Out->Kind = map[n];
            return Out->Kind != 0;
        }
        if (n >= 100 && n < 100 + (int)RecentCount) {
            B->Backstage = FALSE;
            Out->Kind = OFC_CMD_RECENT;
            wcsncpy(Out->Path, Recent[n - 100], 259);
            return TRUE;
        }
        if (n >= 200 && n < 200 + (int)B->App->TemplateCount) { B->Backstage = FALSE; Out->Kind = OFC_CMD_NEW; Out->Index = n - 200; return TRUE; }
        return FALSE;
    }
    if (Id >= 0x200000 && Id < 0x300000) {                   /* a gallery's buttons */
        int item = OFC_FIRST + (Id - 0x200000) / 4, b = (Id - 0x200000) % 4, idx = item - OFC_FIRST;
        if (b == 2) {
            RECT r = OfcItemRect(B, c, item);
            const OFC_ITEM *it = FindItem(B, item, NULL);
            OFC_STATE st;
            if (it) StateOf(B, it, &st); else return FALSE;
            LONG per = MAX(3, (r.right - r.left) / st.TileW);
            LONG rows = (st.Count + per - 1) / per;
            MoreRect = MakeRect(r.left, r.top, per * st.TileW + 4, rows * st.TileH + 4);
            MoreGallery = MoreGallery == item ? 0 : item;
        } else if (idx >= 0 && idx < 64) GalleryScroll[idx] += b ? 1 : -1;
        return FALSE;
    }
    if (Id >= 0x100000 && Id < 0x200000) {
        Out->Kind = OFC_CMD_ITEM;
        Out->Id = OFC_FIRST + (Id - 0x100000) / 256;
        Out->Index = (Id - 0x100000) % 256;
        Out->Anchor = OfcItemRect(B, c, Out->Id);
        MoreGallery = 0;
        PopupGroup = -1;
        return TRUE;
    }
    /* an item */
    const OFC_ITEM *it = FindItem(B, Id, &Out->Anchor);
    Out->Kind = OFC_CMD_ITEM;
    Out->Id = Id;
    if (it) {
        if (Out->Anchor.right == 0) Out->Anchor = OfcItemRect(B, c, Id);
        if (it->Kind == OB_COLOR) Out->Index = LastX >= Out->Anchor.right - 11 || (it->Flags & OF_LARGE && LastY >= Out->Anchor.top + 38) ? 1 : 0;
        keepPopup = it->Kind == OB_DROP || it->Kind == OB_MENU || (it->Kind == OB_COLOR && Out->Index == 1);
    }
    if (!keepPopup) { PopupGroup = -1; MoreGallery = 0; }
    return TRUE;
}

BOOLEAN OfcKey(OFC_BAR *B, PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return FALSE;
    if (k->Code == 0x3B && k->Ctrl && !ERA_CLASSIC) { B->Minimized = !B->Minimized; ShInvalidateWindow(w); return TRUE; }
    if (k->Code == 0x3B && !k->Ctrl && (B->App->Backstage & OBS_HELP)) {
        if (ERA_CLASSIC) AboutBox(B, w);
        else { B->Backstage = TRUE; B->BsPage = BSI_HELP; }
        ShInvalidateWindow(w);
        return TRUE;
    }
    if (k->Code == 0x01) {
        if (MenuOpen >= 0) { MenuOpen = -1; ShInvalidateWindow(w); return TRUE; }
        if (OfcOverlayOpen()) { OfcOverlaysClose(w); return TRUE; }
        if (PopupGroup >= 0 || MoreGallery) { PopupGroup = -1; MoreGallery = 0; ShInvalidateWindow(w); return TRUE; }
        if (B->Backstage) { B->Backstage = FALSE; ShInvalidateWindow(w); return TRUE; }
    }
    /* Alt+F opens Backstage (or the File menu); Alt+another letter goes to the tab (or menu) that starts with it */
    if (k->Alt && !k->Ctrl && k->Ch && (UCHAR)k->Ch > 32) {
        CHAR ch = (CHAR)tolower_(k->Ch);
        if (ch == 'f') {
            if (ERA_CLASSIC) MenuOpen = MenuOpen == 0 ? -1 : 0;
            else OpenBackstage(B, !B->Backstage);
        } else if (ERA_CLASSIC && ch == 'h') MenuOpen = 100;
        else if (ERA_CLASSIC && ch == 'e') MenuOpen = 50;
        else {
            static const struct { CHAR K; PCSTR Tab; } tips[] = { { 'h', "Home" }, { 'n', "Insert" }, { 'r', "Review" }, { 'w', "View" } };
            int found = -1;
            for (ULONG t = 0; t < ARRAYSIZE(tips) && found < 0 && !ERA_CLASSIC; t++)
                if (tips[t].K == ch) for (ULONG i = 0; i < B->TabCount; i++) if (!strcmp(B->Tabs[i].Name, tips[t].Tab) && TabVisible(B, i)) { found = (int)i; break; }
            if (ERA_CLASSIC && ch == 'o') for (ULONG i = 0; i < B->TabCount && found < 0; i++) if (!strcmp(MenuName(B->Tabs[i].Name), "Format")) found = (int)i;
            for (ULONG i = 0; i < B->TabCount && found < 0; i++)
                if ((CHAR)tolower_((ERA_CLASSIC ? MenuName(B->Tabs[i].Name) : B->Tabs[i].Name)[0]) == ch && TabVisible(B, i)) found = (int)i;
            if (found >= 0) {
                if (ERA_CLASSIC) MenuOpen = found + 1;
                else { B->Tab = found; B->Backstage = FALSE; B->Minimized = FALSE; }
            }
        }
        ShInvalidateWindow(w);
        return TRUE;
    }
    if (MenuOpen >= 0) { MenuOpen = -1; ShInvalidateWindow(w); }
    if (B->Backstage) return TRUE;
    if (PopupGroup >= 0 || MoreGallery) { PopupGroup = -1; MoreGallery = 0; ShInvalidateWindow(w); }
    return FALSE;
}

VOID OfcTick(OFC_BAR *B, PSHWINDOW w)
{
    /* the classic eras: with a menu open, pointing at another menu's title opens that one */
    if (ERA_CLASSIC && MenuOpen >= 0 && w->Hot != TipId) {
        int m = w->Hot == OFC_FILE ? 0 : w->Hot == OFC_HELP ? 100 : w->Hot == OFC_EDITMENU ? 50 : w->Hot >= OFC_TABID && w->Hot < OFC_TABID + 16 ? w->Hot - OFC_TABID + 1 : -1;
        if (m >= 0 && m != MenuOpen) { MenuOpen = m; ShInvalidateWindow(w); }
    }
    if (w->Hot != TipId) {
        if (TipShown) ShInvalidateWindow(w);
        TipId = w->Hot;
        TipSince = ShTicks();
        TipShown = FALSE;
        return;
    }
    if (!TipShown && TipId && w->Pressed != TipId && ShTicks() - TipSince > 650) {
        BOOLEAN chrome = TipId == OFC_FILE || TipId == OFC_MINIMIZE || TipId == OFC_HELP || FindItem(B, TipId, NULL);
        if (chrome && ShIsActive(w) && !ShPopupMenuOpen()) { TipShown = TRUE; ShInvalidateWindow(w); }
    }
}

VOID OfcTitle(PSHWINDOW w, OFC_BAR *B, PCHAR Buf, ULONG Size, BOOLEAN Modified)
{
    _snprintf(Buf, Size, "%s%s - %s", B->DocName ? B->DocName : (ERA_CLASSIC ? "Document1" : "Untitled"), Modified ? "*" : "", B->App->Name);
    w->Title = Buf;
    ShInvalidateWindow(w);
}

/* ============================================================ recent files */
static PCSTR RecentApp;
static VOID LoadRecent(OFC_BAR *B)
{
    if (RecentApp == B->App->Name && RecentFile[0]) return;
    RecentApp = B->App->Name;
    RecentCount = 0;
    WCHAR dir[260], name[64];
    if (!ShGetUserFolder(L"AppData", dir, ARRAYSIZE(dir), TRUE)) return;
    ShJoinPath(dir, ARRAYSIZE(dir), dir, L"Apex Office");
    OfcMakeFolder(dir);
    RtlAnsiToUnicode(name, ARRAYSIZE(name), B->App->Name);
    wcscat(name, L".mru");
    ShJoinPath(RecentFile, ARRAYSIZE(RecentFile), dir, name);
    OFC_LINES L;
    if (!OfcLinesOpen(&L, RecentFile)) return;
    PCHAR line;
    while ((line = OfcNextLine(&L)) != NULL && RecentCount < MAX_RECENT)
        if (*line) OfcToWide(Recent[RecentCount++], 260, line, (ULONG)strlen(line));
    OfcLinesClose(&L);
}
static VOID SaveRecent(VOID)
{
    if (!RecentFile[0]) return;
    OFC_BUF b = { 0 };
    for (ULONG i = 0; i < RecentCount; i++) {
        CHAR u[520];
        ShUtf16ToUtf8(u, sizeof(u), Recent[i], (ULONG)wcslen(Recent[i]));
        OfcPrintf(&b, "%s\r\n", u);
    }
    if (!b.Failed) IoWriteWholeFile(RecentFile, b.Data ? b.Data : "", b.Len);
    OfcBufFree(&b);
}
VOID OfcAddRecent(OFC_BAR *B, PCWSTR Path)
{
    LoadRecent(B);
    if (!RecentFile[0] || !Path || !*Path) return;
    ULONG i = 0;
    while (i < RecentCount && _wcsicmp(Recent[i], Path)) i++;
    if (i == RecentCount) i = MIN(RecentCount, (ULONG)MAX_RECENT - 1);
    for (; i > 0; i--) wcscpy(Recent[i], Recent[i - 1]);
    wcsncpy(Recent[0], Path, 259);
    Recent[0][259] = 0;
    RecentCount = MIN(RecentCount + (RecentCount < MAX_RECENT ? 1 : 0), (ULONG)MAX_RECENT);
    /* the count went up only if it wasn't there before */
    ULONG n = 0;
    for (ULONG k = 0; k < MAX_RECENT && Recent[k][0]; k++) n = k + 1;
    RecentCount = n;
    SaveRecent();
}

/* ============================================================ the colour picker */
const ULONG OfcColors[40] = {
    RGB(0, 0, 0), RGB(64, 64, 64), RGB(127, 127, 127), RGB(191, 191, 191), RGB(255, 255, 255),
    RGB(31, 73, 125), RGB(79, 129, 189), RGB(192, 80, 77), RGB(155, 187, 89), RGB(128, 100, 162),
    RGB(192, 0, 0), RGB(255, 0, 0), RGB(255, 192, 0), RGB(255, 255, 0), RGB(146, 208, 80),
    RGB(0, 176, 80), RGB(0, 176, 240), RGB(0, 112, 192), RGB(0, 32, 96), RGB(112, 48, 160),
    RGB(75, 172, 198), RGB(247, 150, 70), RGB(198, 217, 241), RGB(219, 229, 241), RGB(242, 220, 219),
    RGB(235, 241, 222), RGB(229, 224, 236), RGB(219, 238, 244), RGB(253, 234, 218), RGB(238, 236, 225),
    RGB(132, 60, 12), RGB(191, 143, 0), RGB(84, 130, 53), RGB(47, 85, 151), RGB(32, 55, 100),
    RGB(255, 153, 204), RGB(204, 153, 255), RGB(153, 204, 255), RGB(153, 255, 204), RGB(255, 204, 153),
};
static struct { BOOLEAN Open, None; RECT R; int For; } Pal;
#define SW 22

VOID OfcPaletteOpen(PSHWINDOW w, RECT Anchor, int ForId, BOOLEAN AllowNone)
{
    Pal.Open = TRUE;
    Pal.None = AllowNone;
    Pal.For = ForId;
    Pal.R = MakeRect(Anchor.left, Anchor.bottom + 2, 5 * SW + 16, 8 * SW + 40 + (AllowNone ? 28 : 0));
    ShInvalidateWindow(w);
}
BOOLEAN OfcPaletteIsOpen(VOID) { return Pal.Open; }
int OfcPaletteFor(VOID) { return Pal.For; }
VOID OfcPaletteClose(PSHWINDOW w) { if (Pal.Open) { Pal.Open = FALSE; ShInvalidateWindow(w); } }

static RECT SwatchRect(int i) { return MakeRect(Pal.R.left + 8 + (i % 5) * SW, Pal.R.top + 30 + (i / 5) * SW, SW - 2, SW - 2); }
static RECT NoneRect(VOID) { return MakeRect(Pal.R.left + 8, Pal.R.bottom - 30, Pal.R.right - Pal.R.left - 16, 22); }

VOID OfcPalettePaint(PSURFACE s, int Hot)
{
    if (!Pal.Open) return;
    GdiFillRect(s, MakeRect(Pal.R.left + 3, Pal.R.top + 4, Pal.R.right - Pal.R.left, Pal.R.bottom - Pal.R.top), ARGB(60, 0, 0, 0));
    GdiFillRect(s, Pal.R, RGB(250, 250, 250));
    GdiRoundFrame(s, Pal.R, 0, RGB(134, 134, 134));
    GdiFillRect(s, MakeRect(Pal.R.left + 1, Pal.R.top + 1, Pal.R.right - Pal.R.left - 2, 22), RGB(221, 231, 238));
    FontDraw(s, Apxw.FontUiBold, Pal.R.left + 8, Pal.R.top + 16, "Theme Colors", RGB(40, 40, 40));
    for (int i = 0; i < 40; i++) {
        RECT r = SwatchRect(i);
        GdiFillRect(s, r, OfcColors[i]);
        GdiRoundFrame(s, r, 0, Hot == OFC_PALETTE + i ? RGB(242, 148, 54) : RGB(197, 197, 197));
        if (Hot == OFC_PALETTE + i) GdiRoundFrame(s, InflateRectR(r, -1), 0, RGB(255, 226, 148));
    }
    if (Pal.None) {
        RECT r = NoneRect();
        if (Hot == OFC_PALETTE + 40) ButtonFace(s, r, TRUE, FALSE);
        FontDraw(s, Apxw.FontUi, r.left + 8, r.top + 16, "No Color", RGB(30, 30, 30));
    }
}

int OfcPaletteHit(LONG x, LONG y)
{
    if (!Pal.Open) return 0;
    for (int i = 0; i < 40; i++) { RECT r = SwatchRect(i); if (PtInRect(&r, x, y)) return OFC_PALETTE + i; }
    if (Pal.None) { RECT r = NoneRect(); if (PtInRect(&r, x, y)) return OFC_PALETTE + 40; }
    return PtInRect(&Pal.R, x, y) ? OFC_PALETTE + 41 : 0;
}

BOOLEAN OfcPaletteColor(int Element, PULONG Color)
{
    int i = Element - OFC_PALETTE;
    if (i >= 0 && i < 40) { *Color = OfcColors[i]; return TRUE; }
    *Color = 0;
    return FALSE;
}

/* ============================================================ the list */
static struct { BOOLEAN Open; RECT R; int For; LONG Count, Current, RowH, Top; OFC_LISTTEXT Text; } Lst;
#define LIST_ROWS_MAX 14

VOID OfcListOpen(PSHWINDOW w, RECT Anchor, int ForId, LONG Count, OFC_LISTTEXT Text, LONG Current, LONG RowH, LONG Width)
{
    Lst.Open = TRUE;
    Lst.For = ForId;
    Lst.Count = Count;
    Lst.Text = Text;
    Lst.Current = Current;
    Lst.RowH = RowH ? RowH : 20;
    LONG rows = MIN(Count, (LONG)LIST_ROWS_MAX);
    Lst.R = MakeRect(Anchor.left, Anchor.bottom + 1, Width ? Width : MAX(Anchor.right - Anchor.left, 120), rows * Lst.RowH + 4);
    Lst.Top = CLAMP(Current - rows / 2, 0, MAX(0, Count - rows));
    ShInvalidateWindow(w);
}
BOOLEAN OfcListIsOpen(VOID) { return Lst.Open; }
int OfcListFor(VOID) { return Lst.For; }
VOID OfcListClose(PSHWINDOW w) { if (Lst.Open) { Lst.Open = FALSE; ShInvalidateWindow(w); } }
static BOOLEAN ListScrolls(VOID) { return Lst.Count > LIST_ROWS_MAX; }

VOID OfcListPaint(PSURFACE s, int Hot)
{
    if (!Lst.Open) return;
    RECT r = Lst.R;
    GdiFillRect(s, MakeRect(r.left + 3, r.top + 4, r.right - r.left, r.bottom - r.top), ARGB(60, 0, 0, 0));
    GdiFillRect(s, r, RGB(252, 252, 252));
    GdiRoundFrame(s, r, 0, RGB(134, 134, 134));
    LONG rows = MIN(Lst.Count, (LONG)LIST_ROWS_MAX), sw = ListScrolls() ? 12 : 0;
    RECT clip = s->Clip, cc;
    if (!IntersectRect(&cc, &clip, &r)) return;
    GdiSetClip(s, &cc);
    for (LONG i = 0; i < rows; i++) {
        LONG k = Lst.Top + i;
        if (k >= Lst.Count) break;
        RECT rr = MakeRect(r.left + 2, r.top + 2 + i * Lst.RowH, r.right - r.left - 4 - sw, Lst.RowH);
        if (Hot == OFC_LISTITEM + k) ButtonFace(s, rr, TRUE, FALSE);
        else if (k == Lst.Current) ButtonFace(s, rr, FALSE, TRUE);
        PAPXFONT f = NULL;
        PCSTR t = Lst.Text(k, &f);
        if (!t) continue;
        if (*t == '#') {                    /* a heading row */
            GdiFillRect(s, rr, RGB(221, 231, 238));
            FontDraw(s, Apxw.FontUiBold, rr.left + 6, rr.top + Lst.RowH / 2 + 5, t + 1, RGB(40, 40, 40));
            continue;
        }
        if (!f) f = Apxw.FontUi;
        LONG base = rr.top + (Lst.RowH + f->Ascent - f->Descent) / 2;
        FontDrawFit(s, f, rr.left + 8, base, t, RGB(20, 20, 20), rr.right - rr.left - 12);
    }
    if (sw) {
        RECT sb = { r.right - 13, r.top + 2, r.right - 2, r.bottom - 2 };
        GdiFillRect(s, sb, RGB(234, 236, 240));
        LONG th = MAX(20, (sb.bottom - sb.top) * rows / Lst.Count);
        LONG ty = sb.top + (sb.bottom - sb.top - th) * Lst.Top / MAX(1, Lst.Count - rows);
        GdiRoundRect(s, MakeRect(sb.left + 2, ty, 7, th), 3, RGB(180, 186, 196), RGB(166, 172, 184));
    }
    GdiSetClip(s, &clip);
}

int OfcListHit(LONG x, LONG y)
{
    if (!Lst.Open || !PtInRect(&Lst.R, x, y)) return 0;
    if (ListScrolls() && x >= Lst.R.right - 14) return OFC_LISTITEM - 1;
    LONG k = Lst.Top + (y - Lst.R.top - 2) / Lst.RowH;
    if (k >= 0 && k < Lst.Count) {
        PAPXFONT f;
        PCSTR t = Lst.Text(k, &f);
        if (t && *t != '#') return OFC_LISTITEM + k;
    }
    return OFC_LISTITEM - 1;
}

BOOLEAN OfcListWheel(PSHWINDOW w, LONG Delta)
{
    if (!Lst.Open) return FALSE;
    LONG rows = MIN(Lst.Count, (LONG)LIST_ROWS_MAX);
    Lst.Top = CLAMP(Lst.Top - Delta * 3, 0, MAX(0, Lst.Count - rows));
    ShInvalidateWindow(w);
    return TRUE;
}
static VOID ListScrollTo(LONG y)
{
    LONG rows = MIN(Lst.Count, (LONG)LIST_ROWS_MAX);
    Lst.Top = CLAMP((y - Lst.R.top) * Lst.Count / MAX(1, Lst.R.bottom - Lst.R.top) - rows / 2, 0, MAX(0, Lst.Count - rows));
}

VOID OfcOverlaysPaint(PSURFACE s, int Hot) { OfcPalettePaint(s, Hot); OfcListPaint(s, Hot); }
int OfcOverlaysHit(LONG x, LONG y) { int h = OfcPaletteHit(x, y); if (h) return h; h = OfcListHit(x, y); if (h == OFC_LISTITEM - 1 && x >= Lst.R.right - 14) ListScrollTo(y); return h; }
BOOLEAN OfcOverlayOpen(VOID) { return Pal.Open || Lst.Open; }
VOID OfcOverlaysClose(PSHWINDOW w) { OfcPaletteClose(w); OfcListClose(w); }

/* ============================================================ fonts */
const OFC_FAMILY OfcFamilies[DF_COUNT] = {
    { "Apex Sans", "Segoe UI", "segoe|tahoma|helvetica|sans|swiss|inter", DF_SANS, 15 },
    { "Apex Serif", "Georgia", "georgia|serif|roman|bookman", DF_SERIF, 15 },
    { "Apex Mono", "Lucida Console", "lucida console|mono|modern|fixed", DF_MONO, 3 },
    { "Apex Body", "Calibri", "calibri|carlito", DF_SANS, 15 },
    { "Apex Headings", "Cambria", "cambria|caladea", DF_SERIF, 15 },
    { "Apex Grotesk", "Arial", "arial|liberation sans|arimo|helvetica", DF_SANS, 15 },
    { "Apex Roman", "Times New Roman", "times|liberation serif|tinos", DF_SERIF, 15 },
    { "Apex Typewriter", "Courier New", "courier|liberation mono|cousine", DF_MONO, 15 },
    { "Apex Oldstyle", "Garamond", "garamond|crimson|minion", DF_SERIF, 7 },
    { "Apex Geometric", "Century Gothic", "century gothic|futura|avant|poppins", DF_SANS, 15 },
    { "Apex Book", "Book Antiqua", "book antiqua|palatino|lora", DF_SERIF, 15 },
    { "Apex Gothic", "Franklin Gothic Book", "franklin|work sans|trebuchet|verdana", DF_SANS, 15 },
    { "Apex Baskerville", "Baskerville Old Face", "baskerville", DF_SERIF, 1 },
    { "Apex Code", "Consolas", "consolas|jetbrains|menlo|monaco", DF_MONO, 3 },
    { "Apex Modern", "Tw Cen MT", "tw cen|outfit|gill sans", DF_SANS, 3 },
    { "Apex Condensed", "Impact", "impact|haettenschweiler|big shoulders|agency", DF_SANS, 3 },
    { "Apex Poster", "Rockwell", "rockwell|cooper|young serif|bookman old", DF_SERIF, 1 },
    { "Apex Deco", "Harlow Solid", "harlow|broadway|poiret|parchment", DF_SANS, 1 },
    { "Apex Handwriting", "Segoe Print", "segoe print|comic|bradley|script|handwriting", DF_SANS, 1 },
    { "Apex Pixel", "Fixedsys", "fixedsys|terminal|pixel", DF_MONO, 1 },
};
const UCHAR OfcSizes[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72 };
const ULONG OfcSizeCount = sizeof(OfcSizes);
static const UCHAR Px[] = { 11, 12, 13, 15, 16, 19, 21, 24, 27, 32, 37, 48, 64, 96 };
static PAPXFONT FontCache[DF_COUNT][4][ARRAYSIZE(Px)];
static UCHAR FontTried[DF_COUNT][4][ARRAYSIZE(Px)];
static WCHAR FontDir[260];
static int FontsThere = -1;

BOOLEAN OfcFontsInstalled(VOID)
{
    if (FontsThere < 0) {
        WCHAR p[300];
        ShJoinPath(p, ARRAYSIZE(p), FontDir, L"03R15.FNT");
        HANDLE h;
        FontsThere = FontDir[0] && NT_SUCCESS(ZwOpenFile(&h, p, FILE_NON_DIRECTORY_FILE)) ? 1 : 0;
        if (FontsThere) ZwClose(h);
    }
    return FontsThere == 1;
}

PAPXFONT OfcFontPx(UCHAR Family, LONG Pixels, BOOLEAN Bold, BOOLEAN Italic)
{
    if (Family >= DF_COUNT) Family = DF_SANS;
    if (Family < DF_BODY || !OfcFontsInstalled()) {
        UCHAR g = OfcFamilies[Family].Generic;
        return WebFont(g == DF_SERIF ? APEX_FONT_SERIF : g == DF_MONO ? APEX_FONT_MONO : APEX_FONT_SANS, Bold, Italic, Pixels);
    }
    ULONG si = 0;
    LONG best = 1000;
    for (ULONG i = 0; i < ARRAYSIZE(Px); i++) {
        LONG d = Pixels - Px[i];
        if (d < 0) d = -d;
        if (d < best || (d == best && Px[i] < Pixels)) { best = d; si = i; }
    }
    ULONG st = (Bold ? 1 : 0) + (Italic ? 2 : 0);
    UCHAR has = OfcFamilies[Family].Styles;
    if (!(has & (1 << st))) st = (st & 1) && (has & 2) ? 1 : (st & 2) && (has & 4) ? 2 : 0;
    if (si == ARRAYSIZE(Px) - 1 && st >= 2) si--;            /* no 72-point italics: the 48 */
    if (!FontTried[Family][st][si]) {
        FontTried[Family][st][si] = 1;
        WCHAR name[24], path[300];
        static const CHAR sty[4] = { 'R', 'B', 'I', 'X' };
        CHAR a[24];
        _snprintf(a, sizeof(a), "%02u%c%u.FNT", Family, sty[st], Px[si]);
        RtlAnsiToUnicode(name, ARRAYSIZE(name), a);
        ShJoinPath(path, ARRAYSIZE(path), FontDir, name);
        FontCache[Family][st][si] = FontLoadFile(path);
    }
    PAPXFONT f = FontCache[Family][st][si];
    if (f) return f;
    UCHAR g = OfcFamilies[Family].Generic;
    return WebFont(g == DF_SERIF ? APEX_FONT_SERIF : g == DF_MONO ? APEX_FONT_MONO : APEX_FONT_SANS, Bold, Italic, Pixels);
}

PAPXFONT OfcFont(UCHAR Family, UCHAR Points, BOOLEAN Bold, BOOLEAN Italic) { return OfcFontPx(Family, (Points * 4 + 1) / 3, Bold, Italic); }

int OfcFamilyByName(PCSTR Name)
{
    if (!Name || !*Name) return -1;
    CHAR n[64];
    ULONG i = 0;
    for (; Name[i] && i < sizeof(n) - 1; i++) n[i] = (CHAR)tolower_(Name[i]);
    n[i] = 0;
    while (i && n[i - 1] == ' ') n[--i] = 0;
    for (int f = 0; f < DF_COUNT; f++) if (!OfcStrICmp(OfcFamilies[f].Name, n) || !OfcStrICmp(OfcFamilies[f].Stands, n)) return f;
    for (int f = 0; f < DF_COUNT; f++) {
        PCSTR a = OfcFamilies[f].Also;
        while (a && *a) {
            CHAR w[40];
            ULONG k = 0;
            while (a[k] && a[k] != '|' && k < sizeof(w) - 1) { w[k] = a[k]; k++; }
            w[k] = 0;
            if (k && strstr(n, w)) return f;
            a += k;
            if (*a == '|') a++;
        }
    }
    return -1;
}

static PCSTR FontRow(LONG i, PAPXFONT *f)
{
    /* Theme Fonts, then All Fonts */
    if (i == 0) return "#Theme Fonts";
    if (i == 1) { *f = OfcFont(DF_HEADINGS, 12, FALSE, FALSE); return "Apex Headings  (Headings)"; }
    if (i == 2) { *f = OfcFont(DF_BODY, 12, FALSE, FALSE); return "Apex Body  (Body)"; }
    if (i == 3) return "#All Fonts";
    int fam = (int)i - 4;
    if (fam < 0 || fam >= DF_COUNT) return NULL;
    *f = OfcFont((UCHAR)fam, 12, FALSE, FALSE);
    return OfcFamilies[fam].Name;
}
static LONG FontRowOf(UCHAR Family) { return (LONG)Family + 4; }
VOID OfcFontList(PSHWINDOW w, RECT Anchor, int ForId, UCHAR Current)
{
    OfcListOpen(w, Anchor, ForId, DF_COUNT + 4, FontRow, FontRowOf(Current), 24, 250);
}
static PCSTR SizeRow(LONG i, PAPXFONT *f)
{
    static CHAR t[ARRAYSIZE(OfcSizes)][4];
    UNREFERENCED_PARAMETER(f);
    if (i < 0 || i >= (LONG)OfcSizeCount) return NULL;
    _snprintf(t[i], 4, "%u", OfcSizes[i]);
    return t[i];
}
VOID OfcSizeList(PSHWINDOW w, RECT Anchor, int ForId, UCHAR Current)
{
    LONG cur = -1;
    for (ULONG i = 0; i < OfcSizeCount; i++) if (OfcSizes[i] == Current) cur = (LONG)i;
    OfcListOpen(w, Anchor, ForId, (LONG)OfcSizeCount, SizeRow, cur, 19, MAX(Anchor.right - Anchor.left, 48));
}

VOID OfcMenu(PSHWINDOW w, LONG x, LONG y, PCSTR const *Items, ULONG Count, int Base, int Checked)
{
    static SH_MENU_ITEM m[40];
    ULONG n = MIN(Count, 40u);
    for (ULONG i = 0; i < n; i++) {
        m[i] = (SH_MENU_ITEM){ Items[i], Items[i] ? Base + (int)i : 0 };
        m[i].Checked = (int)i == Checked;
        m[i].Radio = Checked >= 0;
    }
    ShShowPopupMenu(w, m, n, x, y);
}

/* ============================================================ start-up */
VOID OfcInit(OFC_BAR *B, PAPEX_PROGRAM_ARGS Args)
{
    UNREFERENCED_PARAMETER(B);
    if (!FontDir[0] && Args && Args->Folder) {
        ShJoinPath(FontDir, ARRAYSIZE(FontDir), Args->Folder, L"FONTS");
        FontsThere = -1;
        if (!OfcFontsInstalled()) {
            /* run from the disc: the fonts are beside the program folder (OFFICE\.. \FONTS) */
            WCHAR up[260];
            wcsncpy(up, Args->Folder, 259);
            up[259] = 0;
            PWCHAR sl = wcsrchr(up, L'\\');
            if (sl) { *sl = 0; ShJoinPath(FontDir, ARRAYSIZE(FontDir), up, L"FONTS"); FontsThere = -1; }
        }
    }
}

/* ============================================================ the splash (Milestone 29)
   In its era's manner (Office 2000's and XP's picture card, 2007's orb, 2010's white card with
   the coloured band, 2013's and later the program's colour all over): the program's mark, its
   name, and "Starting..." while it gets ready; then the window. A click on it, or Esc, skips it. */
static SHWINDOW Splash;
static PSHWINDOW SplashMain;
static OFC_BAR *SplashBar;
static ULONGLONG SplashAt;
#define SPLASH_MS 1600

static VOID SplashDone(VOID)
{
    if (!SplashMain) return;
    PSHWINDOW m = SplashMain;
    SplashMain = NULL;
    ShCloseWindow(&Splash);
    ShOpenWindow(m);
    ShBringToFront(m);
}

static VOID SplashPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    const OFC_APP *a = SplashBar ? SplashBar->App : NULL;
    ULONG acc = a ? a->Accent : RGB(43, 87, 154), dark = a ? a->AccentDark : RGB(28, 62, 116);
    PCSTR name = a ? a->Name : "Apex Office";
    ULONG t = (ULONG)(KeQueryTickCount() - SplashAt);
    if (ERA_CLASSIC) {                  /* Office 2000's and XP's: a picture card, the name, the year */
        GdiFillRect(s, c, WHITE);
        GdiRoundFrame(s, c, 0, RGB(0, 0, 0));
        RECT art = MakeRect(c.left + 1, c.top + 1, c.right - c.left - 2, 96);
        GdiGradientRect(s, art, ERA_XP ? Mix(acc, WHITE, 120) : Mix(acc, WHITE, 60), ERA_XP ? acc : dark);
        for (int k = 0; k < 4; k++) GdiSoftGlow(s, art.left + 60 + k * 110, art.top + 30 + (k & 1) * 40, 50, ARGB(50, 255, 255, 255));
        RECT tile = MakeRect(c.left + 24, c.top + 64, 64, 64);
        GdiFillRect(s, tile, WHITE);
        GdiRoundFrame(s, tile, 0, RGB(128, 128, 128));
        if (a) OfcGlyphLarge(s, MakeRect(tile.left + 16, tile.top + 16, 32, 32), a->Glyph);
        PAPXFONT big = WebFont(APEX_FONT_SANS, TRUE, FALSE, 26), yr = WebFont(APEX_FONT_SANS, TRUE, FALSE, 30);
        FontDraw(s, big, c.left + 104, c.top + 136, name, RGB(0, 0, 0));
        FontDraw(s, yr, c.left + 104 + FontMeasure(big, name) + 10, c.top + 136, OFC_STR(OFC_YEAR), ERA_XP ? RGB(230, 120, 20) : acc);
        FontDraw(s, Apxw.FontSmall, c.left + 104, c.top + 160, "Part of " OFC_PRODUCT, RGB(80, 80, 80));
        FontDraw(s, Apxw.FontSmall, c.left + 24, c.bottom - 16, "Copyright (c) 1983-" OFC_STR(OFC_YEAR) " Apex Studios. All rights reserved.", RGB(80, 80, 80));
        return;
    }
    if (ERA_FLAT) {                     /* 2013 onwards: the program's colour, its mark and name, dots running */
        if (ERA_365) GdiRoundRect(s, c, 8, acc, acc); else GdiFillRect(s, c, acc);
        RECT tile = MakeRect(c.left + 32, c.top + 40, 64, 64);
        if (ERA_365) GdiRoundRect(s, tile, 10, WHITE, WHITE); else GdiRoundFrame(s, tile, 0, WHITE);
        if (a) OfcGlyphLarge(s, MakeRect(tile.left + 16, tile.top + 16, 32, 32), a->Glyph);
        PAPXFONT big = WebFont(APEX_FONT_SANS, FALSE, FALSE, 34);
        FontDraw(s, big, c.left + 32, c.top + 150, name, WHITE);
        FontDraw(s, Apxw.FontUi, c.left + 34, c.top + 172, OFC_PRODUCT, Mix(acc, WHITE, 200));
        for (int k = 0; k < 5; k++) {
            LONG p = (LONG)((t / 5 + (ULONG)k * 14) % 260);
            if (p > 220) continue;
            LONG e = p < 110 ? p * p / 110 : p;        /* they gather, then run on */
            GdiFillRect(s, MakeRect(c.left + 32 + e * (c.right - c.left - 70) / 220, c.bottom - 30, 4, 4), WHITE);
        }
        FontDraw(s, Apxw.FontSmall, c.right - 20 - FontMeasure(Apxw.FontSmall, "Apex Studios"), c.top + 22, "Apex Studios", Mix(acc, WHITE, 200));
        return;
    }
    for (LONG i = 8; i >= 1; i--)                                     /* its shadow */
        GdiRoundRect(s, (RECT){ c.left + 8 - i, c.top + 8 - i + 3, c.right - 8 + i, c.bottom - 8 + i + 3 }, 6 + i, ARGB(8, 0, 0, 0), ARGB(10, 0, 0, 0));
    RECT card = { c.left + 8, c.top + 8, c.right - 8, c.bottom - 8 };
    if (ERA_2007) {                     /* Office 2007's: white, the name in grey and colour, an orange band */
        GdiRoundRect(s, card, 4, WHITE, RGB(240, 244, 250));
        GdiRoundFrame(s, card, 4, RGB(160, 176, 200));
        GdiGradientRect(s, MakeRect(card.left + 1, card.bottom - 26, card.right - card.left - 2, 25), RGB(255, 200, 90), RGB(240, 140, 30));
        RECT orb = MakeRect(card.left + 28, card.top + 40, 76, 76);
        GdiSoftGlow(s, orb.left + 38, orb.top + 40, 50, ARGB(70, 255, 180, 60));
        GdiRoundRect(s, orb, 38, Mix(acc, WHITE, 70), dark);
        GdiRoundRect(s, MakeRect(orb.left + 12, orb.top + 6, 52, 26), 13, ARGB(130, 255, 255, 255), ARGB(10, 255, 255, 255));
        if (a) OfcGlyphLarge(s, MakeRect(orb.left + 22, orb.top + 22, 32, 32), a->Glyph);
        LONG x = orb.right + 24;
        FontDraw(s, Apxw.FontUi, x, card.top + 52, "Apex Office", RGB(110, 116, 126));
        FontDraw(s, Apxw.FontDisplay, x, card.top + 92, name, acc);
        FontDraw(s, WebFont(APEX_FONT_SANS, FALSE, FALSE, 20), x + FontMeasure(Apxw.FontDisplay, name) + 8, card.top + 92, OFC_STR(OFC_YEAR), RGB(150, 156, 166));
        FontDraw(s, Apxw.FontUi, x, card.bottom - 40, "Starting...", RGB(70, 76, 86));
        FontDraw(s, Apxw.FontSmall, card.right - 16 - FontMeasure(Apxw.FontSmall, "Copyright (c) Apex Studios"), card.bottom - 8, "Copyright (c) Apex Studios", RGB(90, 50, 0));
        return;
    }
    GdiRoundRect(s, card, 6, WHITE, RGB(246, 247, 249));
    GdiRoundFrame(s, card, 6, RGB(200, 204, 212));
    /* a band of the program's colour down the left, with its mark */
    RECT band = { card.left, card.top, card.left + 120, card.bottom };
    GdiRoundRect(s, band, 6, acc, dark);
    GdiFillRect(s, MakeRect(band.right - 6, band.top, 6, band.bottom - band.top), dark);
    GdiSoftGlow(s, band.left + 60, band.top + 70, 70, ARGB(70, 255, 255, 255));
    RECT tile = MakeRect(band.left + 28, band.top + 46, 64, 64);
    GdiRoundRect(s, tile, 8, WHITE, RGB(236, 240, 246));
    if (a) OfcGlyphLarge(s, MakeRect(tile.left + 16, tile.top + 16, 32, 32), a->Glyph);
    LONG x = band.right + 24;
    FontDraw(s, Apxw.FontUi, x, card.top + 40, OFC_PRODUCT, RGB(110, 116, 126));
    FontDraw(s, Apxw.FontDisplay, x, card.top + 84, name, acc);
    FontDraw(s, Apxw.FontSmall, x, card.top + 106, a && a->Tagline ? a->Tagline : "", RGB(110, 116, 126));
    /* starting: dots that run along */
    FontDraw(s, Apxw.FontUi, x, card.bottom - 30, "Starting...", RGB(70, 76, 86));
    for (int k = 0; k < 5; k++) {
        LONG p = (LONG)((t / 6 + (ULONG)k * 18) % 240);
        if (p > 200) continue;
        LONG dx = x + 90 + p;
        GdiRoundRect(s, MakeRect(dx, card.bottom - 38, 5, 5), 2, acc, acc);
    }
    FontDraw(s, Apxw.FontSmall, card.right - 16 - FontMeasure(Apxw.FontSmall, "Copyright (c) Apex Studios"), card.top + 22, "Copyright (c) Apex Studios", RGB(150, 154, 162));
}

static int SplashHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return 1; }
static VOID SplashClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl); SplashDone(); }
static VOID SplashKey(PSHWINDOW w, PKEY_EVENT k) { UNREFERENCED_PARAMETER(w); if (!k->Up) SplashDone(); }
static VOID SplashTick(PSHWINDOW w)
{
    if (!SplashMain) return;
    if (KeQueryTickCount() - SplashAt >= SPLASH_MS) { SplashDone(); return; }
    ShInvalidateWindow(w);
    ShWantFrames();
}

VOID OfcOpen(OFC_BAR *B, PSHWINDOW Main, PAPEX_PROGRAM_ARGS Args)
{
    static BOOLEAN registered;
    if (!Args || !Args->FirstRun || Main->Open || SplashMain) { ShOpenWindow(Main); ShBringToFront(Main); return; }
    if (!registered) {
        registered = TRUE;
        Splash.Title = B && B->App ? B->App->Name : "Apex Office";
        Splash.Icon = Main->Icon;
        Splash.Frameless = TRUE;
        Splash.Dialog = TRUE;
        Splash.FixedSize = TRUE;
        Splash.NoDarkFilter = TRUE;
        Splash.Paint = SplashPaint;
        Splash.HitTest = SplashHit;
        Splash.Click = SplashClick;
        Splash.Key = SplashKey;
        Splash.Tick = SplashTick;
        ShRegisterWindow(&Splash);
    }
    RECT wa = ShWorkArea();
    Splash.Rect = MakeRect(wa.left + (wa.right - wa.left - 476) / 2, wa.top + (wa.bottom - wa.top - 236) / 2, 476, 236);
    SplashBar = B;
    SplashMain = Main;
    SplashAt = KeQueryTickCount();
    ShOpenWindow(&Splash);
    ShBringToFront(&Splash);
}

/* ============================================================ files */
BOOLEAN OfcDocumentsFolder(PWCHAR Out, ULONG Chars)
{
    if (ShGetUserFolder(L"Documents", Out, Chars, TRUE)) return TRUE;
    wcsncpy(Out, L"C:\\", Chars);
    return FALSE;
}

BOOLEAN OfcMakeFolder(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwCreateFile(&h, Path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) return FALSE;
    ZwClose(h);
    return TRUE;
}

BOOLEAN OfcDataFolder(PCWSTR Sub, PWCHAR Out, ULONG Chars)
{
    WCHAR d[260];
    if (!OfcDocumentsFolder(d, ARRAYSIZE(d))) return FALSE;
    ShJoinPath(Out, Chars, d, Sub);
    return OfcMakeFolder(Out);
}

VOID OfcLeafUtf8(PCWSTR Path, PCHAR Out, ULONG Size)
{
    PCWSTR leaf = ShLeafName(Path);
    ShUtf16ToUtf8(Out, Size, leaf, (ULONG)wcslen(leaf));
}

BOOLEAN OfcHasExt(PCWSTR Path, PCWSTR Ext)
{
    SIZE_T n = wcslen(Path), e = wcslen(Ext);
    return n > e && !_wcsicmp(Path + n - e, Ext);
}

static OFC_ASK_CALLBACK AskDone;
static VOID AskAnswer(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); if (AskDone) AskDone(Button); }

VOID OfcAskSave(PSHWINDOW w, PCSTR App, PCSTR DocName, OFC_ASK_CALLBACK Done)
{
    CHAR m[240];
    _snprintf(m, sizeof(m), "Do you want to save the changes you made to %s?", DocName ? DocName : "Untitled");
    static PCSTR const b[] = { "Save", "Don't Save", "Cancel" };
    AskDone = Done;
    ShMessageBox(w, App, m, MB_ICON_WARNING, b, 3, 0, 2, AskAnswer, NULL);
}

VOID OfcMessage(PSHWINDOW w, PCSTR Title, PCSTR Text)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(w, Title, Text, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}

NTSTATUS OfcListFolder(PCWSTR Folder, OFC_EACH_FILE Fn, PVOID Ctx)
{
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Folder, FILE_DIRECTORY_FILE);
    if (!NT_SUCCESS(st)) return st;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'dlfO');
    if (!buf) { ZwClose(h); return STATUS_INSUFFICIENT_RESOURCES; }
    BOOLEAN restart = TRUE;
    ULONG got;
    while (NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got)) && got) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;; d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset)) {
            WCHAR name[260];
            ULONG n = MIN(d->FileNameLength / 2, 259u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L".."))
                Fn(Ctx, name, (d->FileAttributes & 0x10) != 0, (ULONGLONG)d->EndOfFile.QuadPart, d->LastWriteTime.QuadPart);
            if (!d->NextEntryOffset) break;
        }
    }
    ExFreePool(buf);
    ZwClose(h);
    return STATUS_SUCCESS;
}

NTSTATUS OfcCopyFile(PCWSTR From, PCWSTR To)
{
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(From, &data, &size);
    if (!NT_SUCCESS(st)) return st;
    st = IoWriteWholeFile(To, data, size);
    ExFreePool(data);
    return st;
}

NTSTATUS OfcDeleteFile(PCWSTR Path) { return ZwDeleteFile(Path); }

/* ============================================================ buffers */
VOID OfcPut(OFC_BUF *B, PCSTR Text, ULONG Len)
{
    if (B->Failed) return;
    if (B->Len + Len + 1 > B->Cap) {
        ULONG cap = MAX(B->Cap * 2, B->Len + Len + 4096);
        PCHAR n = ExAllocatePoolWithTag(NonPagedPool, cap, 'fuBO');
        if (!n) { B->Failed = TRUE; return; }
        if (B->Data) { memcpy(n, B->Data, B->Len); ExFreePool(B->Data); }
        B->Data = n;
        B->Cap = cap;
    }
    memcpy(B->Data + B->Len, Text, Len);
    B->Len += Len;
    B->Data[B->Len] = 0;
}
VOID OfcPuts(OFC_BUF *B, PCSTR Text) { OfcPut(B, Text, (ULONG)strlen(Text)); }
VOID OfcPrintf(OFC_BUF *B, PCSTR Format, ...)
{
    CHAR t[1024];
    va_list ap;
    va_start(ap, Format);
    int n = _vsnprintf(t, sizeof(t), Format, ap);
    va_end(ap);
    if (n > 0) OfcPut(B, t, MIN((ULONG)n, (ULONG)sizeof(t) - 1));
}
VOID OfcBufFree(OFC_BUF *B) { if (B->Data) ExFreePool(B->Data); memset(B, 0, sizeof(*B)); }
VOID OfcPutEscaped(OFC_BUF *B, PCSTR Text, ULONG Len)
{
    ULONG s = 0;
    for (ULONG i = 0; i < Len; i++) {
        PCSTR e = Text[i] == '\\' ? "\\\\" : Text[i] == '\n' ? "\\n" : Text[i] == '\t' ? "\\t" : Text[i] == '\r' ? "" : NULL;
        if (!e) continue;
        OfcPut(B, Text + s, i - s);
        OfcPuts(B, e);
        s = i + 1;
    }
    OfcPut(B, Text + s, Len - s);
}
ULONG OfcUnescape(PCHAR t)
{
    ULONG o = 0;
    for (ULONG i = 0; t[i]; i++) {
        if (t[i] == '\\' && t[i + 1]) {
            i++;
            t[o++] = t[i] == 'n' ? '\n' : t[i] == 't' ? '\t' : t[i];
        } else t[o++] = t[i];
    }
    t[o] = 0;
    return o;
}
PVOID OfcAlloc(ULONG Size)
{
    PVOID p = ExAllocatePoolWithTag(NonPagedPool, Size ? Size : 1, 'cfOA');
    if (p) memset(p, 0, Size ? Size : 1);
    return p;
}
PCHAR OfcStrDupN(PCSTR s, ULONG n)
{
    PCHAR p = ExAllocatePoolWithTag(NonPagedPool, n + 1, 'rtSO');
    if (!p) return NULL;
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}
PCHAR OfcStrDup(PCSTR s) { return OfcStrDupN(s ? s : "", s ? (ULONG)strlen(s) : 0); }

BOOLEAN OfcLinesOpen(OFC_LINES *L, PCWSTR Path)
{
    memset(L, 0, sizeof(*L));
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &d, &n))) return FALSE;
    L->Data = ExAllocatePoolWithTag(NonPagedPool, n + 1, 'nilO');
    if (!L->Data) { ExFreePool(d); return FALSE; }
    memcpy(L->Data, d, n);
    L->Data[n] = 0;
    L->Size = n;
    ExFreePool(d);
    if (n >= 3 && (UCHAR)L->Data[0] == 0xEF && (UCHAR)L->Data[1] == 0xBB && (UCHAR)L->Data[2] == 0xBF) L->Pos = 3;
    return TRUE;
}
PCHAR OfcNextLine(OFC_LINES *L)
{
    if (!L->Data || L->Pos >= L->Size) return NULL;
    PCHAR s = L->Data + L->Pos;
    ULONG i = L->Pos;
    while (i < L->Size && L->Data[i] != '\n') i++;
    ULONG e = i;
    if (e > L->Pos && L->Data[e - 1] == '\r') e--;
    L->Data[e] = 0;
    L->Pos = i + 1;
    return s;
}
VOID OfcLinesClose(OFC_LINES *L) { if (L->Data) ExFreePool(L->Data); memset(L, 0, sizeof(*L)); }
PCHAR OfcField(PCHAR *Line)
{
    PCHAR s = *Line;
    if (!s) return (PCHAR)"";
    PCHAR t = strchr(s, '\t');
    if (t) { *t = 0; *Line = t + 1; } else *Line = NULL;
    OfcUnescape(s);
    return s;
}

int OfcStrICmp(PCSTR a, PCSTR b)
{
    for (;; a++, b++) {
        int x = tolower_((UCHAR)*a), y = tolower_((UCHAR)*b);
        if (x != y || !x) return x - y;
    }
}
PCSTR OfcStrIStr(PCSTR Hay, PCSTR Needle)
{
    if (!*Needle) return Hay;
    for (; *Hay; Hay++) {
        ULONG i = 0;
        while (Needle[i] && tolower_((UCHAR)Hay[i]) == tolower_((UCHAR)Needle[i])) i++;
        if (!Needle[i]) return Hay;
    }
    return NULL;
}

/* ============================================================ UTF-8 */
ULONG OfcNextChar(PCSTR s, ULONG i, ULONG len)
{
    if (i >= len) return len;
    i++;
    while (i < len && ((UCHAR)s[i] & 0xC0) == 0x80) i++;
    return i;
}
ULONG OfcPrevChar(PCSTR s, ULONG i)
{
    if (!i) return 0;
    i--;
    while (i && ((UCHAR)s[i] & 0xC0) == 0x80) i--;
    return i;
}
ULONG OfcDecode(PCSTR s, ULONG i, ULONG len, PULONG next)
{
    UCHAR c = (UCHAR)s[i];
    ULONG cp = c, n = 0;
    if (c >= 0xF0) { cp = c & 7; n = 3; } else if (c >= 0xE0) { cp = c & 15; n = 2; } else if (c >= 0xC0) { cp = c & 31; n = 1; }
    ULONG j = i + 1;
    for (ULONG k = 0; k < n && j < len; k++, j++) cp = (cp << 6) | ((UCHAR)s[j] & 63);
    if (next) *next = j;
    return cp;
}
ULONG OfcEncode(ULONG c, PCHAR o)
{
    if (c < 0x80) { o[0] = (CHAR)c; return 1; }
    if (c < 0x800) { o[0] = (CHAR)(0xC0 | (c >> 6)); o[1] = (CHAR)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { o[0] = (CHAR)(0xE0 | (c >> 12)); o[1] = (CHAR)(0x80 | ((c >> 6) & 63)); o[2] = (CHAR)(0x80 | (c & 63)); return 3; }
    o[0] = (CHAR)(0xF0 | (c >> 18)); o[1] = (CHAR)(0x80 | ((c >> 12) & 63)); o[2] = (CHAR)(0x80 | ((c >> 6) & 63)); o[3] = (CHAR)(0x80 | (c & 63));
    return 4;
}

VOID OfcToWide(PWCHAR Out, ULONG Chars, PCSTR s, ULONG Len)
{
    ULONG o = 0;
    for (ULONG i = 0; i < Len && s[i] && o + 1 < Chars;) {
        ULONG n, cp = OfcDecode(s, i, Len, &n);
        Out[o++] = cp < 0x10000 ? (WCHAR)cp : L'?';
        i = n;
    }
    if (Chars) Out[o] = 0;
}

/* ============================================================ dates */
const PCSTR OfcMonthNames[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
const PCSTR OfcDayNames[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static BOOLEAN Leap(LONG y) { return (y % 4 == 0 && y % 100) || y % 400 == 0; }
LONG OfcDaysInMonth(LONG y, LONG m) { static const UCHAR d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 }; return m == 2 && Leap(y) ? 29 : d[(m - 1) % 12]; }
LONG OfcDateMake(LONG y, LONG m, LONG d)
{
    /* days since 1999-12-31, so 1 January 2000 is 1 and 0 means none */
    LONG n = 0;
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > OfcDaysInMonth(y, m)) return 0;
    for (LONG k = 2000; k < y; k++) n += Leap(k) ? 366 : 365;
    for (LONG k = y; k < 2000; k++) n -= Leap(k) ? 366 : 365;
    for (LONG k = 1; k < m; k++) n += OfcDaysInMonth(y, k);
    return n + d;
}
VOID OfcDateParts(LONG Day, PLONG Y, PLONG M, PLONG D)
{
    LONG y = 2000, n = Day - 1;
    while (n < 0) { y--; n += Leap(y) ? 366 : 365; }
    while (n >= (Leap(y) ? 366 : 365)) { n -= Leap(y) ? 366 : 365; y++; }
    LONG m = 1;
    while (n >= OfcDaysInMonth(y, m)) { n -= OfcDaysInMonth(y, m); m++; }
    *Y = y; *M = m; *D = n + 1;
}
LONG OfcWeekday(LONG Day) { LONG w = (Day + 5) % 7; return w < 0 ? w + 7 : w; }   /* 1 Jan 2000 was a Saturday */
LONG OfcToday(VOID)
{
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return OfcDateMake(2026, 1, 1);
    return OfcDateMake(t.Year, t.Month, t.Day);
}
LONG OfcNowMinutes(VOID)
{
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return 9 * 60;
    return t.Hour * 60 + t.Minute;
}
VOID OfcDateText(LONG Day, PCHAR Out, ULONG Size)
{
    if (!Day) { if (Size) Out[0] = 0; return; }
    LONG y, m, d;
    OfcDateParts(Day, &y, &m, &d);
    _snprintf(Out, Size, "%ld/%ld/%ld", m, d, y);
}
VOID OfcDateLong(LONG Day, PCHAR Out, ULONG Size)
{
    LONG y, m, d;
    OfcDateParts(Day, &y, &m, &d);
    _snprintf(Out, Size, "%s, %s %ld, %ld", OfcDayNames[OfcWeekday(Day)], OfcMonthNames[m - 1], d, y);
}
LONG OfcParseDate(PCSTR t)
{
    LONG v[3] = { 0 }, n = 0;
    CHAR sep = 0;
    while (*t == ' ') t++;
    for (; *t && n < 3; t++) {
        if (isdigit_(*t)) v[n] = v[n] * 10 + (*t - '0');
        else if ((*t == '/' || *t == '-' || *t == '.') && n < 2) { if (!sep) sep = *t; n++; }
        else if (*t == ' ') break;
        else return 0;
    }
    if (n != 2) return 0;
    if (sep == '-' && v[0] > 31) return OfcDateMake(v[0], v[1], v[2]);
    LONG y = v[2] < 100 ? v[2] + 2000 : v[2];
    return OfcDateMake(y, v[0], v[1]);
}
VOID OfcNowText(PCHAR Out, ULONG Size)
{
    CHAR d[32];
    OfcDateText(OfcToday(), d, sizeof(d));
    LONG m = OfcNowMinutes(), h = m / 60;
    _snprintf(Out, Size, "%s %ld:%02ld %s", d, h % 12 ? h % 12 : 12, m % 60, h < 12 ? "AM" : "PM");
}
