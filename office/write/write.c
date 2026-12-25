/*
 * write.c - Apex Write, Apex Office's word processor.
 *
 * Pages laid out the way they'll look (Letter size, one-inch margins), with
 * three font families in sizes from 8 to 48 points, bold, italic,
 * underline, strikethrough, text colour and highlighting, paragraph
 * alignment, bullets, numbering and indents, quick styles (Title, Heading
 * 1 and 2), cut/copy/paste, undo/redo and Find. Documents are saved as
 * Rich Text (.rtf), which WordPad and Word open, or plain text (.txt).
 */
#include "write.h"

static SHWINDOW Win;
static const PCSTR Templates[] = { "Blank document", "Letter", "Report", "Resume", "Memo", "Flyer" };
static const OFC_APP App = { "Apex Write", RGB(43, 87, 154), RGB(28, 62, 116), OBS_DOCUMENT, Templates, ARRAYSIZE(Templates),
                             G_WRITE, "Word processing: letters, reports, resumes and more" };

#define PAGE_W   816
#define PAGE_H   1056
#define MARGIN   96
#define TEXT_W   (PAGE_W - 2 * MARGIN)
#define TEXT_H   (PAGE_H - 2 * MARGIN)
#define GAP      24
#define SCROLL_W 15
#define INDENT   36
#define PARA_GAP 8

enum { EL_PAGE = 50, EL_SCROLL };
enum {
    ID_PASTE = OFC_FIRST, ID_CUT, ID_COPY, ID_PAINTER, ID_FONT, ID_SIZE, ID_GROW, ID_SHRINK, ID_CLEAR, ID_CASE, ID_BOLD, ID_ITALIC,
    ID_UNDER, ID_STRIKE, ID_COLOR, ID_HILITE, ID_ALEFT, ID_ACENTER, ID_ARIGHT, ID_BULLETS, ID_NUMBERS, ID_OUTDENT, ID_INDENT,
    ID_STYLES, ID_FIND, ID_REPLACE, ID_SELECT, ID_PAGEBREAK, ID_DATETIME, ID_SYMBOL, ID_WORDCOUNT, ID_SAVE, ID_UNDO, ID_REDO,
    ID_FONTDLG, ID_PARADLG,
};
enum { M_CASE = 2000, M_SYMBOL = 2100, M_DATE = 2200 };

static const OFC_ITEM ClipItems[] = {
    { ID_PASTE, OB_BUTTON, G_PASTE, OF_LARGE, "Paste", 0, "Paste (Ctrl+V)\nAdd content from the Clipboard to your document." },
    { ID_CUT, OB_BUTTON, G_CUT, 0, "Cut", 0, "Cut (Ctrl+X)\nCut the selection and put it on the Clipboard." },
    { ID_COPY, OB_BUTTON, G_COPY, OF_ROW, "Copy", 0, "Copy (Ctrl+C)\nCopy the selection and put it on the Clipboard." },
    { ID_PAINTER, OB_TOGGLE, G_PAINTER, OF_ROW, "Format Painter", 0, "Format Painter\nCopy formatting from one place and apply it to another: click, then select the text to format." },
};
static const OFC_ITEM FontItems[] = {
    { ID_FONT, OB_DROP, 0, 0, "Apex Body", 132, "Font\nChange the font face." },
    { ID_SIZE, OB_DROP, 0, 0, "11", 44, "Font Size\nChange the font size." },
    { ID_GROW, OB_BUTTON, G_GROW, OF_NOLABEL, NULL, 0, "Grow Font\nIncrease the font size." },
    { ID_SHRINK, OB_BUTTON, G_SHRINK, OF_NOLABEL, NULL, 0, "Shrink Font\nDecrease the font size." },
    { ID_CASE, OB_MENU, G_CASE, OF_NOLABEL, NULL, 0, "Change Case\nChange all the selected text to UPPERCASE, lowercase or other common capitalizations." },
    { ID_CLEAR, OB_BUTTON, G_CLEARFMT, OF_NOLABEL, NULL, 0, "Clear Formatting\nClear all the formatting from the selection, leaving only the plain text." },
    { ID_BOLD, OB_TOGGLE, G_BOLD, OF_NOLABEL | OF_ROW, NULL, 0, "Bold (Ctrl+B)\nMake the selected text bold." },
    { ID_ITALIC, OB_TOGGLE, G_ITALIC, OF_NOLABEL, NULL, 0, "Italic (Ctrl+I)\nItalicize the selected text." },
    { ID_UNDER, OB_TOGGLE, G_UNDERLINE, OF_NOLABEL, NULL, 0, "Underline (Ctrl+U)\nUnderline the selected text." },
    { ID_STRIKE, OB_TOGGLE, G_STRIKE, OF_NOLABEL, NULL, 0, "Strikethrough\nDraw a line through the middle of the selected text." },
    { ID_HILITE, OB_COLOR, G_HIGHLIGHT, OF_NOLABEL, NULL, 0, "Text Highlight Color\nMake text look like it was marked with a highlighter pen." },
    { ID_COLOR, OB_COLOR, G_TEXTCOLOR, OF_NOLABEL, NULL, 0, "Font Color\nChange the text color." },
};
static const OFC_ITEM ParaItems[] = {
    { ID_BULLETS, OB_TOGGLE, G_BULLETS, OF_NOLABEL, NULL, 0, "Bullets\nStart a bulleted list." },
    { ID_NUMBERS, OB_TOGGLE, G_NUMBERS, OF_NOLABEL, NULL, 0, "Numbering\nStart a numbered list." },
    { ID_OUTDENT, OB_BUTTON, G_OUTDENT, OF_NOLABEL, NULL, 0, "Decrease Indent\nDecrease the indent level of the paragraph." },
    { ID_INDENT, OB_BUTTON, G_INDENT, OF_NOLABEL, NULL, 0, "Increase Indent\nIncrease the indent level of the paragraph." },
    { ID_ALEFT, OB_TOGGLE, G_ALEFT, OF_NOLABEL | OF_ROW, NULL, 0, "Align Text Left (Ctrl+L)\nAlign text to the left." },
    { ID_ACENTER, OB_TOGGLE, G_ACENTER, OF_NOLABEL, NULL, 0, "Center (Ctrl+E)\nCenter text." },
    { ID_ARIGHT, OB_TOGGLE, G_ARIGHT, OF_NOLABEL, NULL, 0, "Align Text Right (Ctrl+R)\nAlign text to the right." },
};
static const OFC_ITEM StyleItems[] = {
    { ID_STYLES, OB_GALLERY, 0, 0, NULL, 340, "Quick Styles\nFormat titles, headings, quotes and other text with a ready-made style." },
};
static const OFC_ITEM EditItems[] = {
    { ID_FIND, OB_BUTTON, G_FIND, 0, "Find", 0, "Find (Ctrl+F)\nFind text in the document." },
    { ID_REPLACE, OB_BUTTON, G_REPLACE, OF_ROW, "Replace", 0, "Replace (Ctrl+H)\nReplace text in the document." },
    { ID_SELECT, OB_BUTTON, G_SELECT, OF_ROW, "Select All", 0, "Select All (Ctrl+A)\nSelect all the text in the document." },
};
static const OFC_GROUP HomeGroups[] = {
    OFC_GROUP_OF("Clipboard", ClipItems, 0), OFC_GROUP_OF("Font", FontItems, ID_FONTDLG), OFC_GROUP_OF("Paragraph", ParaItems, ID_PARADLG),
    OFC_GROUP_OF("Styles", StyleItems, 0), OFC_GROUP_OF("Editing", EditItems, 0),
};
static const OFC_ITEM PageItems[] = {
    { ID_PAGEBREAK, OB_BUTTON, G_PAGEBREAK, OF_LARGE, "Page\nBreak", 0, "Page Break (Ctrl+Enter)\nStart the next page at the current position." },
};
static const OFC_ITEM TextItems[] = {
    { ID_DATETIME, OB_MENU, G_DATETIME, OF_LARGE, "Date &\nTime", 0, "Date and Time\nInsert the current date or time." },
};
static const OFC_ITEM SymItems[] = {
    { ID_SYMBOL, OB_MENU, G_SYMBOL, OF_LARGE, "Symbol", 0, "Symbol\nInsert symbols that are not on your keyboard, such as copyright symbols, trademark symbols and currency." },
};
static const OFC_GROUP InsertGroups[] = { OFC_GROUP_OF("Pages", PageItems, 0), OFC_GROUP_OF("Text", TextItems, 0), OFC_GROUP_OF("Symbols", SymItems, 0) };
static const OFC_ITEM ProofItems[] = {
    { ID_WORDCOUNT, OB_BUTTON, G_WORDCOUNT, OF_LARGE, "Word\nCount", 0, "Word Count\nFind out the number of words, characters, paragraphs and lines in the document." },
};
static const OFC_GROUP ReviewGroups[] = { OFC_GROUP_OF("Proofing", ProofItems, 0) };
static const OFC_TAB Tabs[] = { OFC_TAB_OF("Home", HomeGroups), OFC_TAB_OF("Insert", InsertGroups), OFC_TAB_OF("Review", ReviewGroups) };
static const OFC_ITEM Qat[] = {
    { ID_SAVE, OB_BUTTON, G_SAVE, 0, "Save", 0, "Save (Ctrl+S)" },
    { ID_UNDO, OB_BUTTON, G_UNDO, 0, "Undo", 0, "Undo (Ctrl+Z)" },
    { ID_REDO, OB_BUTTON, G_REDO, 0, "Redo", 0, "Redo (Ctrl+Y)" },
};

static WDOC Doc;
static ULONG Caret, Anchor;
static CSTYLE Pending;
static BOOLEAN HavePending;
static LONG ScrollY, PrefX = -1;
static BOOLEAN Modified;
static WCHAR Path[260];
static CHAR DocName[128] = "Document1";
static CHAR TitleBuf[200];
static BOOLEAN CaretOn = TRUE;
static ULONGLONG CaretAt;
static LONG DragY0, DragScroll0;
static CHAR FindText[128];
static CHAR Status[160];
static BOOLEAN Painting;                 /* Format Painter: the next selection gets PaintStyle */
static CSTYLE PaintStyle;
static VOID Execute(OFC_COMMAND *c);
static VOID FromTemplate(LONG T);
static LONG NewTemplate = -1;

/* ------------------------------------------------------------ layout */
typedef struct { ULONG Start, End; LONG Page, Y, H, Asc, X0, Indent; ULONG ListNo; BOOLEAN First; } WLINE;
static WLINE *Lines;
static ULONG LineCount, LineCap;
static LONG PageCount = 1;
static BOOLEAN Dirty = TRUE;

static PAPXFONT FontAt(ULONG i)
{
    const CSTYLE *s = &Styles[Doc.Style[i]];
    return OfcFont(s->Family, s->Size, s->Bold, s->Italic);
}

static ULONG ParaEnd(ULONG i) { while (i < Doc.Len && Doc.Text[i] != '\n') i++; return MIN(i, Doc.Len - 1); }
static ULONG ParaStart(ULONG i) { while (i && Doc.Text[i - 1] != '\n') i--; return i; }

/* the run that starts at i: same style, no tab, stops at Limit */
static ULONG RunEnd(ULONG i, ULONG Limit)
{
    if (i < Limit && Doc.Text[i] == '\t') return i + 1;
    ULONG e = i;
    while (e < Limit && Doc.Style[e] == Doc.Style[i] && Doc.Text[e] != '\t') e++;
    return e;
}

static LONG TabStop(LONG x) { return (x / 48 + 1) * 48; }

/* the width of [s, e) on a line that starts at text x 0 (x carries tabs along) */
static LONG Measure(ULONG s, ULONG e, LONG x)
{
    for (ULONG i = s; i < e;) {
        ULONG r = RunEnd(i, e);
        if (Doc.Text[i] == '\t') x = TabStop(x);
        else x += FontMeasureN(FontAt(i), Doc.Text + i, r - i);
        i = r;
    }
    return x;
}

static VOID AddLine(WLINE *l)
{
    if (LineCount == LineCap) {
        ULONG cap = LineCap ? LineCap * 2 : 256;
        WLINE *n = ExAllocatePoolWithTag(NonPagedPool, cap * sizeof(WLINE), 'nlWA');
        if (!n) return;
        if (Lines) { memcpy(n, Lines, LineCount * sizeof(WLINE)); ExFreePool(Lines); }
        Lines = n;
        LineCap = cap;
    }
    Lines[LineCount++] = *l;
}

static VOID Layout(VOID)
{
    if (!Dirty) return;
    Dirty = FALSE;
    LineCount = 0;
    LONG page = 0, y = 0;
    ULONG listNo = 0;
    UCHAR prevList = 0, prevIndent = 0;
    for (ULONG ps = 0; ps < Doc.Len;) {
        ULONG pe = ParaEnd(ps);
        UCHAR pa = Doc.Para[pe];
        if (pe == ps + 1 && Doc.Text[ps] == '\f') {           /* a page break */
            PAPXFONT f = FontAt(ps);
            LONG h = (f->Ascent + f->Descent) * 115 / 100;
            WLINE l = { ps, pe, page, y, h, f->Ascent, 0, 0, 0, TRUE };
            AddLine(&l);
            page++;
            y = 0;
            ps = pe + 1;
            continue;
        }
        LONG indent = PA_INDENT(pa) * INDENT + (PA_LIST(pa) ? INDENT : 0);
        LONG width = TEXT_W - indent;
        if (PA_LIST(pa) == 2) listNo = prevList == 2 && prevIndent == PA_INDENT(pa) ? listNo + 1 : 1;
        prevList = PA_LIST(pa);
        prevIndent = PA_INDENT(pa);
        ULONG ls = ps;
        BOOLEAN first = TRUE;
        for (;;) {
            /* fit as much as will go on this line */
            ULONG i = ls, lastBreak = 0;
            LONG x = 0;
            while (i < pe) {
                ULONG nx = OfcNextChar(Doc.Text, i, pe);
                LONG w = Doc.Text[i] == '\t' ? TabStop(x) - x : FontMeasureN(FontAt(i), Doc.Text + i, nx - i);
                if (x + w > width && i > ls && Doc.Text[i] != ' ') break;
                x += w;
                if (Doc.Text[i] == ' ' || Doc.Text[i] == '\t' || Doc.Text[i] == '-') lastBreak = nx;
                i = nx;
            }
            ULONG le = i;
            if (i < pe && lastBreak > ls) le = lastBreak;
            /* the line's height: its tallest font */
            LONG asc = 0, desc = 0;
            for (ULONG k = ls; k < MAX(le, ls + 1) && k <= pe;) {
                PAPXFONT f = FontAt(k);
                asc = MAX(asc, f->Ascent);
                desc = MAX(desc, f->Descent);
                k = RunEnd(k, pe + 1);
                if (k == ls) k++;
            }
            LONG h = (asc + desc) * 115 / 100;
            if (y + h > TEXT_H && y > 0) { page++; y = 0; }
            WLINE l = { ls, le, page, y, h, asc + (h - asc - desc) / 2, 0, indent, PA_LIST(pa) == 2 ? listNo : 0, first };
            /* alignment: the width without trailing spaces */
            ULONG te = le;
            while (te > ls && (Doc.Text[te - 1] == ' ')) te--;
            LONG lw = Measure(ls, te, 0);
            if (PA_ALIGN(pa) == 1) l.X0 = (width - lw) / 2;
            else if (PA_ALIGN(pa) == 2) l.X0 = width - lw;
            if (l.X0 < 0) l.X0 = 0;
            AddLine(&l);
            y += h;
            first = FALSE;
            if (le >= pe) break;
            ls = le;
        }
        if (y > 0) y += PARA_GAP;
        ps = pe + 1;
    }
    PageCount = page + 1;
}

/* ------------------------------------------------------------ geometry */
static OFC_BAR Bar;
static RECT View(VOID) { RECT c = OfcContentRect(&Bar, ShClientRect(&Win)); c.right -= SCROLL_W; return c; }
static LONG PageX(RECT v) { LONG w = v.right - v.left; return v.left + (w > PAGE_W + 32 ? (w - PAGE_W) / 2 : 16); }
static LONG PageTop(LONG p) { return GAP + p * (PAGE_H + GAP); }
static LONG DocHeight(VOID) { return PageTop(PageCount); }
static LONG LineScreenY(RECT v, WLINE *l) { return v.top + PageTop(l->Page) + MARGIN + l->Y - ScrollY; }
static LONG TextLeft(RECT v, WLINE *l) { return PageX(v) + MARGIN + l->Indent + l->X0; }

static ULONG LineOf(ULONG idx)
{
    for (ULONG i = 0; i < LineCount; i++) {
        WLINE *l = &Lines[i];
        BOOLEAN lastOfPara = l->End >= ParaEnd(l->Start);
        if (idx >= l->Start && (idx < l->End || (idx == l->End && (lastOfPara || i + 1 == LineCount)))) return i;
    }
    return LineCount ? LineCount - 1 : 0;
}

static LONG XOf(WLINE *l, ULONG idx) { return Measure(l->Start, MIN(idx, l->End), 0); }

static ULONG IndexAtX(WLINE *l, LONG x)
{
    ULONG i = l->Start;
    LONG px = 0;
    while (i < l->End) {
        ULONG nx = OfcNextChar(Doc.Text, i, l->End);
        LONG cx = Measure(l->Start, nx, 0);
        if (x < (px + cx) / 2) return i;
        px = cx;
        i = nx;
    }
    /* don't put the caret after the space a line wrapped at */
    if (i > l->Start && i == l->End && l->End < ParaEnd(l->Start) && Doc.Text[i - 1] == ' ') return i - 1;
    return i;
}

static ULONG IndexAt(LONG sx, LONG sy)
{
    Layout();
    RECT v = View();
    for (ULONG k = 0; k < LineCount; k++) {
        WLINE *l = &Lines[k];
        LONG y = LineScreenY(v, l);
        BOOLEAN lastOnPage = k + 1 == LineCount || Lines[k + 1].Page != l->Page;
        if (sy < y + l->H || (lastOnPage && sy < v.top + PageTop(l->Page + 1) - ScrollY)) {
            if (sy < y && k > 0 && Lines[k - 1].Page == l->Page) l = &Lines[k - 1];
            return IndexAtX(l, sx - TextLeft(v, l));
        }
    }
    return Doc.Len - 1;
}

static VOID ShowCaret(VOID)
{
    Layout();
    RECT v = View();
    WLINE *l = &Lines[LineOf(Caret)];
    LONG y = PageTop(l->Page) + MARGIN + l->Y;
    LONG vh = v.bottom - v.top;
    if (y < ScrollY + 8) ScrollY = MAX(0, y - 40);
    else if (y + l->H > ScrollY + vh - 8) ScrollY = y + l->H - vh + 40;
    CaretOn = TRUE;
    CaretAt = ShTicks();
}

/* ------------------------------------------------------------ undo */
typedef struct { PCHAR Text; PUSHORT Style; PUCHAR Para; ULONG Len, Caret, Anchor; } SNAP;
#define UNDOS 40
static SNAP Undo[UNDOS], Redo[UNDOS];
static ULONG UndoCount, RedoCount;
static int LastKind;
enum { UK_OTHER, UK_TYPE, UK_DELETE };

static VOID FreeSnap(SNAP *s) { if (s->Text) { ExFreePool(s->Text); ExFreePool(s->Style); ExFreePool(s->Para); } memset(s, 0, sizeof(*s)); }

static BOOLEAN TakeSnap(SNAP *s)
{
    s->Text = ExAllocatePoolWithTag(NonPagedPool, Doc.Len + 1, 'odnU');
    s->Style = ExAllocatePoolWithTag(NonPagedPool, Doc.Len * 2 + 2, 'odnU');
    s->Para = ExAllocatePoolWithTag(NonPagedPool, Doc.Len + 1, 'odnU');
    if (!s->Text || !s->Style || !s->Para) { FreeSnap(s); return FALSE; }
    memcpy(s->Text, Doc.Text, Doc.Len); memcpy(s->Style, Doc.Style, Doc.Len * 2); memcpy(s->Para, Doc.Para, Doc.Len);
    s->Len = Doc.Len; s->Caret = Caret; s->Anchor = Anchor;
    return TRUE;
}

static VOID RestoreSnap(SNAP *s)
{
    Doc.Len = 0;
    WDocInsert(&Doc, 0, s->Text, s->Len, 0, 0);
    memcpy(Doc.Style, s->Style, s->Len * 2);
    memcpy(Doc.Para, s->Para, s->Len);
    Caret = MIN(s->Caret, Doc.Len - 1);
    Anchor = MIN(s->Anchor, Doc.Len - 1);
    Dirty = TRUE;
}

static VOID PushUndo(int Kind)
{
    if (Kind != UK_OTHER && Kind == LastKind) return;           /* one undo for a run of typing */
    LastKind = Kind;
    if (UndoCount == UNDOS) { FreeSnap(&Undo[0]); memmove(&Undo[0], &Undo[1], sizeof(SNAP) * (UNDOS - 1)); UndoCount--; }
    if (TakeSnap(&Undo[UndoCount])) UndoCount++;
    while (RedoCount) FreeSnap(&Redo[--RedoCount]);
}

static VOID DoUndo(BOOLEAN IsRedo)
{
    SNAP *from = IsRedo ? Redo : Undo, *to = IsRedo ? Undo : Redo;
    ULONG *fc = IsRedo ? &RedoCount : &UndoCount, *tc = IsRedo ? &UndoCount : &RedoCount;
    if (!*fc) return;
    if (*tc < UNDOS && TakeSnap(&to[*tc])) (*tc)++;
    RestoreSnap(&from[*fc - 1]);
    FreeSnap(&from[--*fc]);
    LastKind = UK_OTHER;
    Modified = TRUE;
    HavePending = FALSE;
}

static VOID ClearUndo(VOID)
{
    while (UndoCount) FreeSnap(&Undo[--UndoCount]);
    while (RedoCount) FreeSnap(&Redo[--RedoCount]);
    LastKind = UK_OTHER;
}

/* ------------------------------------------------------------ editing */
static ULONG SelStart(VOID) { return MIN(Caret, Anchor); }
static ULONG SelEnd(VOID) { return MAX(Caret, Anchor); }

static VOID Changed(VOID)
{
    Modified = TRUE;
    Dirty = TRUE;
    PrefX = -1;
    ShowCaret();
    ShInvalidateWindow(&Win);
}

/* the style typing uses: what's pending, else the character before the caret */
static CSTYLE CurrentStyle(VOID)
{
    if (HavePending) return Pending;
    ULONG i = SelStart();
    if (Caret != Anchor) return Styles[Doc.Style[i]];
    if (i > 0 && Doc.Text[i - 1] != '\n') return Styles[Doc.Style[i - 1]];
    return Styles[Doc.Style[i]];
}

static VOID DeleteRange(ULONG s, ULONG e)
{
    e = MIN(e, Doc.Len - 1);
    if (e <= s) return;
    /* the merged paragraph keeps the first paragraph's formatting */
    UCHAR firstPara = Doc.Para[ParaEnd(s)];
    BOOLEAN joins = FALSE;
    for (ULONG i = s; i < e; i++) if (Doc.Text[i] == '\n') joins = TRUE;
    WDocDelete(&Doc, s, e - s);
    if (joins) Doc.Para[ParaEnd(s)] = firstPara;
    Caret = Anchor = s;
}

static VOID InsertText(PCSTR t, ULONG n, int Kind)
{
    PushUndo(Kind);
    CSTYLE st = CurrentStyle();
    if (Caret != Anchor) DeleteRange(SelStart(), SelEnd());
    USHORT sid = WStyleId(&st);
    UCHAR pa = Doc.Para[ParaEnd(Caret)];
    WDocInsert(&Doc, Caret, t, n, sid, pa);
    Caret = Anchor = Caret + n;
    HavePending = FALSE;
    Pending = st;
    Changed();
}

static VOID Enter(VOID)
{
    ULONG pe = ParaEnd(Caret), ps = ParaStart(Caret);
    UCHAR pa = Doc.Para[pe];
    /* Enter in an empty list item ends the list */
    if (Caret == Anchor && ps == pe && (PA_LIST(pa) || PA_INDENT(pa))) {
        PushUndo(UK_OTHER);
        Doc.Para[pe] = PA_MAKE(PA_ALIGN(pa), 0, 0);
        Changed();
        return;
    }
    InsertText("\n", 1, UK_OTHER);
}

static VOID Backspace(BOOLEAN Word)
{
    if (Caret != Anchor) { PushUndo(UK_DELETE); DeleteRange(SelStart(), SelEnd()); Changed(); return; }
    if (!Caret) return;
    ULONG ps = ParaStart(Caret), pe = ParaEnd(Caret);
    UCHAR pa = Doc.Para[pe];
    if (Caret == ps && (PA_LIST(pa) || PA_INDENT(pa))) {          /* first take the bullet off */
        PushUndo(UK_OTHER);
        Doc.Para[pe] = PA_MAKE(PA_ALIGN(pa), 0, PA_LIST(pa) ? PA_INDENT(pa) : PA_INDENT(pa) - 1);
        Changed();
        return;
    }
    ULONG s = OfcPrevChar(Doc.Text, Caret);
    if (Word) { while (s && Doc.Text[s - 1] == ' ') s--; while (s && OfcIsWord(Doc.Text[s - 1])) s--; }
    PushUndo(UK_DELETE);
    DeleteRange(s, Caret);
    Changed();
}

static VOID DeleteForward(VOID)
{
    if (Caret != Anchor) { PushUndo(UK_DELETE); DeleteRange(SelStart(), SelEnd()); Changed(); return; }
    if (Caret >= Doc.Len - 1) return;
    PushUndo(UK_DELETE);
    DeleteRange(Caret, OfcNextChar(Doc.Text, Caret, Doc.Len));
    Changed();
}

/* ------------------------------------------------------------ formatting */
typedef VOID (*STYLE_FN)(CSTYLE *S, ULONG Arg);
static VOID FnBold(CSTYLE *s, ULONG a) { s->Bold = (BOOLEAN)a; }
static VOID FnItalic(CSTYLE *s, ULONG a) { s->Italic = (BOOLEAN)a; }
static VOID FnUnder(CSTYLE *s, ULONG a) { s->Underline = (BOOLEAN)a; }
static VOID FnStrike(CSTYLE *s, ULONG a) { s->Strike = (BOOLEAN)a; }
static VOID FnFamily(CSTYLE *s, ULONG a) { s->Family = (UCHAR)a; }
static VOID FnSize(CSTYLE *s, ULONG a) { s->Size = (UCHAR)a; }
static VOID FnColor(CSTYLE *s, ULONG a) { s->Color = a; }
static VOID FnBack(CSTYLE *s, ULONG a) { s->Back = a; }
static VOID FnGrow(CSTYLE *s, ULONG a)
{
    ULONG i = 0;
    while (i < OfcSizeCount && OfcSizes[i] < s->Size) i++;
    if (a) { if (i < OfcSizeCount && OfcSizes[i] == s->Size) i++; s->Size = OfcSizes[MIN(i, OfcSizeCount - 1)]; }
    else s->Size = OfcSizes[i ? i - 1 : 0];
}

static VOID ApplyStyle(STYLE_FN Fn, ULONG Arg)
{
    if (Caret == Anchor) {
        Pending = CurrentStyle();
        Fn(&Pending, Arg);
        HavePending = TRUE;
        ShInvalidateWindow(&Win);
        return;
    }
    PushUndo(UK_OTHER);
    for (ULONG i = SelStart(); i < SelEnd(); i++) {
        CSTYLE s = Styles[Doc.Style[i]];
        Fn(&s, Arg);
        Doc.Style[i] = WStyleId(&s);
    }
    Changed();
}

/* toggles: on unless the whole selection already has it */
static BOOLEAN AllHave(BOOLEAN (*Test)(const CSTYLE *))
{
    if (Caret == Anchor) { CSTYLE c = CurrentStyle(); return Test(&c); }
    for (ULONG i = SelStart(); i < SelEnd(); i++) if (Doc.Text[i] != '\n' && !Test(&Styles[Doc.Style[i]])) return FALSE;
    return TRUE;
}
static BOOLEAN IsBold(const CSTYLE *s) { return s->Bold; }
static BOOLEAN IsItalic(const CSTYLE *s) { return s->Italic; }
static BOOLEAN IsUnder(const CSTYLE *s) { return s->Underline; }
static BOOLEAN IsStrike(const CSTYLE *s) { return s->Strike; }

static VOID Toggle(BOOLEAN (*Test)(const CSTYLE *), STYLE_FN Fn) { ApplyStyle(Fn, !AllHave(Test)); }

/* paragraphs in the selection */
typedef UCHAR (*PARA_FN)(UCHAR Para, ULONG Arg);
static UCHAR PfAlign(UCHAR p, ULONG a) { return PA_MAKE(a, PA_LIST(p), PA_INDENT(p)); }
static UCHAR PfList(UCHAR p, ULONG a) { return PA_MAKE(PA_ALIGN(p), PA_LIST(p) == a ? 0 : a, PA_INDENT(p)); }
static UCHAR PfIndent(UCHAR p, ULONG a) { LONG i = PA_INDENT(p) + (a ? 1 : -1); return PA_MAKE(PA_ALIGN(p), PA_LIST(p), CLAMP(i, 0, 7)); }

static VOID ApplyPara(PARA_FN Fn, ULONG Arg)
{
    PushUndo(UK_OTHER);
    ULONG s = ParaStart(SelStart()), e = ParaEnd(SelEnd() > SelStart() ? SelEnd() - 1 : SelEnd());
    UCHAR first = Doc.Para[ParaEnd(s)];
    for (ULONG i = s; i <= e; i++) if (Doc.Text[i] == '\n') Doc.Para[i] = (Fn == PfList) ? PfList(first, Arg) : Fn(Doc.Para[i], Arg);
    Changed();
}

/* quick styles, as Word 2010's: Apex Headings (Cambria) for titles and headings, Apex Body (Calibri) for text */
static const PCSTR QuickNames[] = { "Normal", "Title", "Subtitle", "Heading 1", "Heading 2", "Heading 3", "Quote", "Strong", "Emphasis" };
static const CSTYLE Quick[] = {
    { DF_BODY, 11, FALSE, FALSE, FALSE, FALSE, 0, 0 },
    { DF_HEADINGS, 26, FALSE, FALSE, FALSE, FALSE, 0xFF17365D, 0 },
    { DF_HEADINGS, 12, FALSE, TRUE, FALSE, FALSE, 0xFF4F81BD, 0 },
    { DF_HEADINGS, 14, TRUE, FALSE, FALSE, FALSE, 0xFF365F91, 0 },
    { DF_HEADINGS, 13, TRUE, FALSE, FALSE, FALSE, 0xFF4F81BD, 0 },
    { DF_HEADINGS, 11, TRUE, FALSE, FALSE, FALSE, 0xFF4F81BD, 0 },
    { DF_BODY, 11, FALSE, TRUE, FALSE, FALSE, 0xFF404040, 0 },
    { DF_BODY, 11, TRUE, FALSE, FALSE, FALSE, 0, 0 },
    { DF_BODY, 11, FALSE, TRUE, FALSE, FALSE, 0, 0 },
};
#define QUICK_QUOTE 6

static VOID ApplyQuick(ULONG q)
{
    PushUndo(UK_OTHER);
    ULONG s = ParaStart(SelStart()), e = ParaEnd(SelEnd());
    USHORT id = WStyleId(&Quick[q]);
    for (ULONG i = s; i <= e; i++) Doc.Style[i] = id;
    if (q == QUICK_QUOTE) for (ULONG i = s; i <= e; i++) if (Doc.Text[i] == '\n') Doc.Para[i] = PA_MAKE(PA_ALIGN(Doc.Para[i]), 0, 1);
    Pending = Quick[q];
    HavePending = Caret == Anchor;
    Changed();
}

static int QuickOf(const CSTYLE *c)
{
    for (int q = 0; q < (int)ARRAYSIZE(Quick); q++) if (!memcmp(c, &Quick[q], sizeof(CSTYLE))) return q;
    return -1;
}

/* ------------------------------------------------------------ clipboard */
static struct { PCHAR Text; PUSHORT Style; PUCHAR Para; ULONG Len; } Clip;

static VOID Copy(VOID)
{
    ULONG s = SelStart(), e = SelEnd();
    if (s == e) return;
    if (Clip.Text) { ExFreePool(Clip.Text); ExFreePool(Clip.Style); ExFreePool(Clip.Para); Clip.Text = NULL; }
    Clip.Text = ExAllocatePoolWithTag(NonPagedPool, e - s + 1, 'pilC');
    Clip.Style = ExAllocatePoolWithTag(NonPagedPool, (e - s) * 2, 'pilC');
    Clip.Para = ExAllocatePoolWithTag(NonPagedPool, e - s, 'pilC');
    if (!Clip.Text || !Clip.Style || !Clip.Para) return;
    memcpy(Clip.Text, Doc.Text + s, e - s); memcpy(Clip.Style, Doc.Style + s, (e - s) * 2); memcpy(Clip.Para, Doc.Para + s, e - s);
    Clip.Len = e - s;
    Clip.Text[Clip.Len] = 0;
    /* other programs get plain text, with Windows line ends */
    OFC_BUF b = { 0 };
    for (ULONG i = s; i < e; i++) { if (Doc.Text[i] == '\n') OfcPut(&b, "\r\n", 2); else OfcPut(&b, Doc.Text + i, 1); }
    if (b.Data) ShSetClipboardText(b.Data, b.Len);
    OfcBufFree(&b);
}

static VOID Paste(VOID)
{
    ULONG n;
    PCSTR t = ShGetClipboardText(&n);
    if (!t || !n) return;
    /* our own copy, with its formatting, if the clipboard still holds it */
    BOOLEAN rich = Clip.Text && Clip.Len;
    if (rich) {
        ULONG k = 0, j = 0;
        while (j < n && k < Clip.Len) {
            if (t[j] == '\r') { j++; continue; }
            if (t[j] != Clip.Text[k]) break;
            j++; k++;
        }
        rich = k == Clip.Len && j == n;
    }
    PushUndo(UK_OTHER);
    if (Caret != Anchor) DeleteRange(SelStart(), SelEnd());
    if (rich) {
        UCHAR pa = Doc.Para[ParaEnd(Caret)];
        WDocInsert(&Doc, Caret, Clip.Text, Clip.Len, 0, pa);
        memcpy(Doc.Style + Caret, Clip.Style, Clip.Len * 2);
        for (ULONG i = 0; i < Clip.Len; i++) Doc.Para[Caret + i] = Clip.Text[i] == '\n' ? Clip.Para[i] : pa;
        Caret = Anchor = Caret + Clip.Len;
    } else {
        CSTYLE st = CurrentStyle();
        USHORT sid = WStyleId(&st);
        UCHAR pa = Doc.Para[ParaEnd(Caret)];
        for (ULONG i = 0; i < n; i++) {
            if (t[i] == '\r') continue;
            WDocInsert(&Doc, Caret, &t[i], 1, sid, pa);
            Caret++;
        }
        Anchor = Caret;
    }
    LastKind = UK_OTHER;
    Changed();
}

/* ------------------------------------------------------------ files */
static VOID SetTitle(VOID)
{
    OfcTitle(&Win, &Bar, TitleBuf, sizeof(TitleBuf), Modified);
    ShInvalidateTaskbar();
}

static VOID NewDocument(VOID)
{
    WDocFree(&Doc);
    StyleCount = 0;
    WDocInit(&Doc);
    Caret = Anchor = 0;
    HavePending = FALSE;
    ScrollY = 0;
    Modified = FALSE;
    Path[0] = 0;
    static ULONG docNo;
    _snprintf(DocName, sizeof(DocName), "Document%lu", ++docNo);
    ClearUndo();
    Dirty = TRUE;
    SetTitle();
}

static BOOLEAN LoadFile(PCWSTR File)
{
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(File, &data, &size);
    if (!NT_SUCCESS(st)) {
        CHAR m[300], n[160], why[96];
        OfcLeafUtf8(File, n, sizeof(n));
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "%s\n\nApex Write can't open this file. %s", n, why);
        ShErrorBox(&Win, "Apex Write", m);
        return FALSE;
    }
    StyleCount = 0;
    if (RtfLooksLikeRtf(data, size)) st = RtfLoad(&Doc, data, size);
    else {
        /* plain text: UTF-8, or Windows' code page if it isn't valid UTF-8 */
        WDocFree(&Doc);
        WDocInit(&Doc);
        USHORT sid = WStyleId(&DefaultStyle);
        PCSTR t = data;
        ULONG o = 0;
        if (size >= 3 && (UCHAR)t[0] == 0xEF && (UCHAR)t[1] == 0xBB && (UCHAR)t[2] == 0xBF) o = 3;
        for (ULONG i = o; i < size; i++) {
            if (t[i] == '\r') continue;
            if ((UCHAR)t[i] >= 0x80 && (UCHAR)t[i] < 0xC0) { CHAR u[4]; ULONG k = OfcEncode((UCHAR)t[i], u); WDocInsert(&Doc, Doc.Len - 1, u, k, sid, 0); continue; }
            WDocInsert(&Doc, Doc.Len - 1, &t[i], 1, sid, 0);
        }
        st = STATUS_SUCCESS;
    }
    ExFreePool(data);
    wcsncpy(Path, File, 259);
    OfcLeafUtf8(File, DocName, sizeof(DocName));
    OfcAddRecent(&Bar, File);
    Caret = Anchor = 0;
    ScrollY = 0;
    HavePending = FALSE;
    Modified = FALSE;
    ClearUndo();
    Dirty = TRUE;
    SetTitle();
    ShInvalidateWindow(&Win);
    return NT_SUCCESS(st);
}

static BOOLEAN SaveTo(PCWSTR File)
{
    OFC_BUF b = { 0 };
    if (OfcHasExt(File, L".txt")) {
        for (ULONG i = 0; i + 1 < Doc.Len; i++) { if (Doc.Text[i] == '\n') OfcPut(&b, "\r\n", 2); else OfcPut(&b, Doc.Text + i, 1); }
        if (!b.Data) OfcPut(&b, "", 0);
    } else RtfSave(&Doc, &b);
    NTSTATUS st = b.Failed ? STATUS_INSUFFICIENT_RESOURCES : IoWriteWholeFile(File, b.Data ? b.Data : "", b.Len);
    OfcBufFree(&b);
    if (!NT_SUCCESS(st)) {
        CHAR m[300], why[96];
        ShStatusText(st, why, sizeof(why));
        _snprintf(m, sizeof(m), "The document couldn't be saved.\n\n%s", why);
        ShErrorBox(&Win, "Apex Write", m);
        return FALSE;
    }
    wcsncpy(Path, File, 259);
    OfcLeafUtf8(File, DocName, sizeof(DocName));
    OfcAddRecent(&Bar, File);
    Modified = FALSE;
    SetTitle();
    ShFilesChanged();
    _snprintf(Status, sizeof(Status), "Saved %s", DocName);
    return TRUE;
}

/* what to do once a save (or "don't save") is done */
enum { AFTER_NOTHING, AFTER_CLOSE, AFTER_NEW, AFTER_OPEN, AFTER_OPENFILE };
static int After;
static WCHAR AfterFile[260];

static VOID OpenDone(PVOID Ctx, PCWSTR File);
static VOID RunAfter(VOID)
{
    int a = After;
    After = AFTER_NOTHING;
    switch (a) {
    case AFTER_CLOSE: Modified = FALSE; ShCloseWindow(&Win); NewDocument(); break;
    case AFTER_NEW: FromTemplate(NewTemplate); NewTemplate = -1; ShInvalidateWindow(&Win); break;
    case AFTER_OPEN: {
        WCHAR f[260];
        OfcDocumentsFolder(f, ARRAYSIZE(f));
        ShFileDialogEx(&Win, FALSE, "Open", f, NULL, L".rtf", "Rich Text (.rtf) or text (.txt)", OpenDone, NULL);
        break;
    }
    case AFTER_OPENFILE: LoadFile(AfterFile); break;
    }
}

static VOID SaveAsDone(PVOID Ctx, PCWSTR File)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!File) { After = AFTER_NOTHING; return; }
    if (SaveTo(File)) RunAfter();
    ShInvalidateWindow(&Win);
}

static VOID SaveAs(VOID)
{
    WCHAR f[260], name[140];
    OfcDocumentsFolder(f, ARRAYSIZE(f));
    if (Path[0]) { wcscpy(f, Path); PWCHAR s = wcsrchr(f, L'\\'); if (s) *s = 0; }
    RtlAnsiToUnicode(name, ARRAYSIZE(name), DocName);
    if (!OfcHasExt(name, L".rtf") && !OfcHasExt(name, L".txt")) wcscat(name, L".rtf");
    ShFileDialogEx(&Win, TRUE, "Save As", f, name, L".rtf", "Rich Text (.rtf) keeps the formatting; .txt is plain text", SaveAsDone, NULL);
}

static VOID Save(VOID)
{
    if (Path[0]) { if (SaveTo(Path)) RunAfter(); ShInvalidateWindow(&Win); }
    else SaveAs();
}

static VOID AskDone(int Choice)
{
    if (Choice == 0) Save();
    else if (Choice == 1) RunAfter();
    else After = AFTER_NOTHING;
}

static VOID Then(int What)
{
    After = What;
    if (Modified) OfcAskSave(&Win, "Apex Write", DocName, AskDone);
    else RunAfter();
}

static VOID OpenDone(PVOID Ctx, PCWSTR File)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (File) LoadFile(File);
}

/* ------------------------------------------------------------ find */
static VOID FindNext(VOID)
{
    ULONG n = (ULONG)strlen(FindText);
    if (!n) return;
    for (ULONG pass = 0; pass < 2; pass++) {
        ULONG from = pass ? 0 : SelEnd();
        for (ULONG i = from; i + n <= Doc.Len; i++)
            if (!_strnicmp(Doc.Text + i, FindText, n)) {
                Anchor = i;
                Caret = i + n;
                ShowCaret();
                _snprintf(Status, sizeof(Status), pass ? "Found \"%s\" (from the top)" : "Found \"%s\"", FindText);
                ShInvalidateWindow(&Win);
                return;
            }
    }
    _snprintf(Status, sizeof(Status), "\"%s\" isn't in the document", FindText);
    ShDing();
    ShInvalidateWindow(&Win);
}

static VOID FindAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    strncpy(FindText, Text, sizeof(FindText) - 1);
    FindNext();
}

/* ------------------------------------------------------------ the Ribbon's state */
static CHAR SizeText[8];
static VOID GetState(int Id, OFC_STATE *s)
{
    CSTYLE c = CurrentStyle();
    UCHAR pa = Doc.Para[ParaEnd(Caret)];
    switch (Id) {
    case ID_BOLD: s->Checked = AllHave(IsBold); break;
    case ID_ITALIC: s->Checked = AllHave(IsItalic); break;
    case ID_UNDER: s->Checked = AllHave(IsUnder); break;
    case ID_STRIKE: s->Checked = AllHave(IsStrike); break;
    case ID_ALEFT: s->Checked = PA_ALIGN(pa) == 0 || PA_ALIGN(pa) == 3; break;
    case ID_ACENTER: s->Checked = PA_ALIGN(pa) == 1; break;
    case ID_ARIGHT: s->Checked = PA_ALIGN(pa) == 2; break;
    case ID_BULLETS: s->Checked = PA_LIST(pa) == 1; break;
    case ID_NUMBERS: s->Checked = PA_LIST(pa) == 2; break;
    case ID_FONT: s->Text = OfcFamilies[MIN(c.Family, DF_COUNT - 1)].Name; break;
    case ID_SIZE: _snprintf(SizeText, sizeof(SizeText), "%u", c.Size); s->Text = SizeText; break;
    case ID_STYLES: s->Count = ARRAYSIZE(Quick); s->Selected = QuickOf(&c); s->TileW = 74; s->TileH = 60; break;
    case ID_COLOR: s->Color = c.Color ? c.Color : RGB(255, 0, 0); break;
    case ID_HILITE: s->Color = c.Back ? c.Back : RGB(255, 255, 0); break;
    case ID_UNDO: s->Disabled = !UndoCount; break;
    case ID_REDO: s->Disabled = !RedoCount; break;
    case ID_CUT: case ID_COPY: s->Disabled = Caret == Anchor; break;
    case ID_PAINTER: s->Checked = Painting; break;
    }
}

static VOID DrawTile(int Id, LONG Index, PSURFACE s, RECT r, BOOLEAN Hot)
{
    UNREFERENCED_PARAMETER(Id); UNREFERENCED_PARAMETER(Hot);
    if (Index < 0 || Index >= (LONG)ARRAYSIZE(Quick)) return;
    const CSTYLE *q = &Quick[Index];
    PAPXFONT f = OfcFont(q->Family, (UCHAR)MIN(q->Size, 14), q->Bold, q->Italic);
    FontDrawFit(s, f, r.left + 2, r.top + 26, "AaBbCcDd", q->Color ? q->Color : RGB(0, 0, 0), r.right - r.left - 4);
    LONG tw = FontMeasure(Apxw.FontSmall, QuickNames[Index]);
    FontDraw(s, Apxw.FontSmall, (r.left + r.right - tw) / 2, r.bottom - 4, QuickNames[Index], RGB(60, 60, 60));
}

static CHAR InfoBuf[400];
static PCSTR Info(VOID)
{
    ULONG words = 0, chars = 0, paras = 0;
    BOOLEAN in = FALSE;
    for (ULONG i = 0; i < Doc.Len; i++) {
        BOOLEAN wc = Doc.Text[i] != ' ' && Doc.Text[i] != '\n' && Doc.Text[i] != '\t';
        if (wc && !in) words++;
        in = wc;
        if (((UCHAR)Doc.Text[i] & 0xC0) != 0x80 && Doc.Text[i] != '\n') chars++;
        if (Doc.Text[i] == '\n') paras++;
    }
    CHAR where[300] = "Not saved yet";
    if (Path[0]) ShUtf16ToUtf8(where, sizeof(where), Path, (ULONG)wcslen(Path));
    _snprintf(InfoBuf, sizeof(InfoBuf), "Location\t%s\nPages\t%ld\nWords\t%lu\nCharacters\t%lu\nParagraphs\t%lu\nTemplate\tNormal\nStatus\t%s",
              where, PageCount, words, chars, paras, !Path[0] ? "Not saved yet" : Modified ? "Changed since it was last saved" : "Saved");
    return InfoBuf;
}

static OFC_BAR Bar = { &App, Tabs, ARRAYSIZE(Tabs), GetState, DrawTile, Qat, ARRAYSIZE(Qat), DocName, Info };

/* ------------------------------------------------------------ painting */
static VOID PaintLine(PSURFACE s, RECT v, WLINE *l, ULONG ss, ULONG se)
{
    LONG y = LineScreenY(v, l), base = y + l->Asc;
    LONG left = TextLeft(v, l);
    /* the list mark */
    if (l->First) {
        ULONG pe = ParaEnd(l->Start);
        UCHAR pa = Doc.Para[pe];
        if (PA_LIST(pa)) {
            PAPXFONT f = FontAt(l->Start < pe ? l->Start : pe);
            CHAR mark[16];
            if (PA_LIST(pa) == 1) strcpy(mark, PA_INDENT(pa) % 2 ? "\xE2\x97\xA6" : "\xE2\x80\xA2");
            else _snprintf(mark, sizeof(mark), "%u.", l->ListNo);
            const CSTYLE *cs = &Styles[Doc.Style[l->Start < pe ? l->Start : pe]];
            FontDraw(s, f, left - l->X0 - 26 + (PA_LIST(pa) == 2 ? 0 : 6), base, mark, cs->Color ? cs->Color : RGB(0, 0, 0));
        }
    }
    LONG x = 0;
    for (ULONG i = l->Start; i < l->End;) {
        ULONG r = RunEnd(i, l->End);
        const CSTYLE *cs = &Styles[Doc.Style[i]];
        PAPXFONT f = OfcFont(cs->Family, cs->Size, cs->Bold, cs->Italic);
        LONG w = Doc.Text[i] == '\t' ? TabStop(x) - x : FontMeasureN(f, Doc.Text + i, r - i);
        LONG sx = left + x;
        if (cs->Back) GdiFillRect(s, MakeRect(sx, y, w, l->H), cs->Back | 0xFF000000u);
        /* the selected part */
        ULONG a = MAX(i, ss), b = MIN(r, se);
        if (a < b) {
            LONG xa = a == i ? 0 : FontMeasureN(f, Doc.Text + i, a - i), xb = b == r ? w : FontMeasureN(f, Doc.Text + i, b - i);
            GdiFillRect(s, MakeRect(sx + xa, y, xb - xa, l->H), ARGB(110, 51, 153, 255));
        }
        if (Doc.Text[i] == '\f') { x += w; i = r; continue; }
        if (Doc.Text[i] != '\t') {
            ULONG col = cs->Color ? cs->Color | 0xFF000000u : RGB(0, 0, 0);
            FontDrawN(s, f, sx, base, Doc.Text + i, r - i, col);
            if (cs->Underline) GdiFillRect(s, MakeRect(sx, base + MAX(2, f->Descent / 2), w, MAX(1, cs->Size / 14)), col);
            if (cs->Strike) GdiFillRect(s, MakeRect(sx, base - f->Ascent / 3, w, 1), col);
        }
        x += w;
        i = r;
    }
    /* a selected paragraph end shows as a sliver */
    if (l->End == ParaEnd(l->Start) && l->End >= ss && l->End < se) GdiFillRect(s, MakeRect(left + x, y, 6, l->H), ARGB(110, 51, 153, 255));
}

static VOID PaintScroll(PSURFACE s, RECT v)
{
    RECT sb = { v.right, v.top, v.right + SCROLL_W, v.bottom };
    GdiFillRect(s, sb, RGB(240, 240, 240));
    LONG vh = v.bottom - v.top, dh = DocHeight();
    if (dh <= vh) return;
    LONG th = MAX(30, vh * vh / dh);
    LONG ty = sb.top + (vh - th) * ScrollY / MAX(dh - vh, 1);
    GdiRoundRect(s, MakeRect(sb.left + 3, ty + 2, SCROLL_W - 6, th - 4), 4, RGB(192, 192, 192), RGB(182, 182, 182));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    Layout();
    RECT v = View(), clip = s->Clip, vc;
    LONG vh = v.bottom - v.top;
    ScrollY = CLAMP(ScrollY, 0, MAX(DocHeight() - vh, 0));
    if (IntersectRect(&vc, &clip, &v)) {
        GdiSetClip(s, &vc);
        GdiFillRect(s, v, OFC_WORKSPACE);
        LONG px = PageX(v);
        for (LONG p = 0; p < PageCount; p++) {
            LONG py = v.top + PageTop(p) - ScrollY;
            if (py > v.bottom || py + PAGE_H < v.top) continue;
            GdiFillRect(s, MakeRect(px + 3, py + 4, PAGE_W, PAGE_H), ARGB(50, 0, 0, 0));
            GdiFillRect(s, MakeRect(px, py, PAGE_W, PAGE_H), RGB(255, 255, 255));
            GdiRoundFrame(s, MakeRect(px, py, PAGE_W, PAGE_H), 0, RGB(200, 204, 210));
        }
        ULONG ss = SelStart(), se = SelEnd();
        for (ULONG k = 0; k < LineCount; k++) {
            WLINE *l = &Lines[k];
            LONG y = LineScreenY(v, l);
            if (y > v.bottom || y + l->H < v.top) continue;
            PaintLine(s, v, l, ss, se);
        }
        /* the caret */
        if (Caret == Anchor && CaretOn && ShIsActive(w) && !OfcPaletteIsOpen()) {
            WLINE *l = &Lines[LineOf(Caret)];
            LONG x = TextLeft(v, l) + XOf(l, Caret);
            CSTYLE cs = CurrentStyle();
            PAPXFONT f = OfcFont(cs.Family, cs.Size, cs.Bold, cs.Italic);
            LONG base = LineScreenY(v, l) + l->Asc;
            GdiFillRect(s, MakeRect(x, base - f->Ascent, cs.Size >= 20 ? 2 : 1, f->Ascent + f->Descent), RGB(0, 0, 0));
        }
        GdiSetClip(s, &clip);
    }
    PaintScroll(s, v);
    /* the status bar */
    ULONG words = 0;
    BOOLEAN in = FALSE;
    for (ULONG i = 0; i < Doc.Len; i++) { BOOLEAN wc = Doc.Text[i] != ' ' && Doc.Text[i] != '\n' && Doc.Text[i] != '\t'; if (wc && !in) words++; in = wc; }
    CHAR left[160];
    WLINE *cl = &Lines[LineOf(Caret)];
    if (Status[0]) strcpy(left, Status);
    else _snprintf(left, sizeof(left), "Page: %ld of %ld     Words: %u     English (U.S.)", cl->Page + 1, PageCount, words);
    Bar.DocName = DocName;
    OfcPaintChrome(w, s, c, &Bar, left, "100%");
    OfcOverlaysPaint(s, w->Hot);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int p = OfcOverlaysHit(x, y);
    if (p) return p;
    int t = OfcHitTest(&Bar, c, x, y);
    if (t > 0) return t;
    if (t < 0) return 0;
    RECT v = View();
    if (PtInRect(&v, x, y)) return EL_PAGE;
    RECT sb = { v.right, v.top, v.right + SCROLL_W, v.bottom };
    if (PtInRect(&sb, x, y)) return EL_SCROLL;
    return 0;
}

static VOID MoveCaret(ULONG To, BOOLEAN Extend)
{
    Caret = MIN(To, Doc.Len - 1);
    if (!Extend) Anchor = Caret;
    HavePending = FALSE;
    LastKind = UK_OTHER;
    ShowCaret();
    ShInvalidateWindow(&Win);
}

/* ------------------------------------------------------------ the Ribbon's commands */
static VOID ChangeCase(ULONG How)
{
    ULONG ss = SelStart(), se = SelEnd();
    if (ss == se) { ULONG a = ss, b = ss; while (a && OfcIsWord(Doc.Text[a - 1])) a--; while (b < Doc.Len - 1 && OfcIsWord(Doc.Text[b])) b++; ss = a; se = b; }
    if (ss == se) return;
    PushUndo(UK_OTHER);
    BOOLEAN start = TRUE;
    for (ULONG i = ss; i < se; i++) {
        CHAR c = Doc.Text[i];
        BOOLEAN prevWord = i > 0 && OfcIsWord(Doc.Text[i - 1]);
        switch (How) {
        case 0: c = start && isalpha_(c) ? (CHAR)toupper_(c) : (CHAR)tolower_(c); break;              /* Sentence case. */
        case 1: c = (CHAR)tolower_(c); break;
        case 2: c = (CHAR)toupper_(c); break;
        case 3: c = prevWord ? (CHAR)tolower_(c) : (CHAR)toupper_(c); break;                            /* Capitalize Each Word */
        case 4: c = c >= 'a' && c <= 'z' ? (CHAR)toupper_(c) : (CHAR)tolower_(c); break;               /* tOGGLE cASE */
        }
        if (isalpha_(Doc.Text[i])) start = FALSE;
        if (Doc.Text[i] == '.' || Doc.Text[i] == '!' || Doc.Text[i] == '?' || Doc.Text[i] == '\n') start = TRUE;
        Doc.Text[i] = c;
    }
    Changed();
}

static PCSTR const Symbols[] = { "\xC2\xA9", "\xC2\xAE", "\xE2\x84\xA2", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xC2\xB0", "\xC2\xB1",
                                 "\xC3\x97", "\xC3\xB7", "\xE2\x80\x94", "\xE2\x80\xA6", "\xE2\x80\xA2", "\xC2\xA7", "\xC2\xB6", "\xC2\xBD",
                                 "\xC2\xBC", "\xC2\xBE", "\xE2\x80\x9C", "\xE2\x80\x9D", "\xC2\xB5", "\xE2\x86\x92", "\xE2\x9C\x93", "\xE2\x99\xA5" };
static PCSTR const SymbolNames[] = { "\xC2\xA9  Copyright", "\xC2\xAE  Registered", "\xE2\x84\xA2  Trademark", "\xE2\x82\xAC  Euro", "\xC2\xA3  Pound",
                                     "\xC2\xA5  Yen", "\xC2\xB0  Degree", "\xC2\xB1  Plus-minus", "\xC3\x97  Multiply", "\xC3\xB7  Divide",
                                     "\xE2\x80\x94  Em dash", "\xE2\x80\xA6  Ellipsis", "\xE2\x80\xA2  Bullet", "\xC2\xA7  Section", "\xC2\xB6  Pilcrow",
                                     "\xC2\xBD  One half", "\xC2\xBC  One quarter", "\xC2\xBE  Three quarters", "\xE2\x80\x9C  Left quote",
                                     "\xE2\x80\x9D  Right quote", "\xC2\xB5  Micro", "\xE2\x86\x92  Arrow", "\xE2\x9C\x93  Check mark", "\xE2\x99\xA5  Heart" };

static VOID PageBreak(VOID)
{
    /* the break is a paragraph of its own */
    PushUndo(UK_OTHER);
    if (Caret != Anchor) DeleteRange(SelStart(), SelEnd());
    CSTYLE st = CurrentStyle();
    USHORT sid = WStyleId(&st);
    UCHAR pa = PA_MAKE(0, 0, 0);
    ULONG at = Caret;
    if (at != ParaStart(at)) { WDocInsert(&Doc, at, "\n", 1, sid, Doc.Para[ParaEnd(at)]); at++; }
    WDocInsert(&Doc, at, "\f\n", 2, sid, pa);
    Caret = Anchor = at + 2;
    LastKind = UK_OTHER;
    Changed();
}

static VOID ReplaceWith(PVOID Ctx, PCSTR Text, BOOLEAN Checked);
static CHAR ReplaceText[128];
static VOID ReplaceFind(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !*Text) return;
    strncpy(FindText, Text, sizeof(FindText) - 1);
    ShInputBox(&Win, "Replace", "Replace with:", ReplaceText, "Replace All", NULL, FALSE, ReplaceWith, NULL);
}
static VOID ReplaceWith(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    strncpy(ReplaceText, Text, sizeof(ReplaceText) - 1);
    ULONG n = (ULONG)strlen(FindText), rn = (ULONG)strlen(ReplaceText), count = 0;
    if (!n) return;
    PushUndo(UK_OTHER);
    for (ULONG i = 0; i + n <= Doc.Len - 1;) {
        if (_strnicmp(Doc.Text + i, FindText, n)) { i++; continue; }
        USHORT sid = Doc.Style[i];
        UCHAR pa = Doc.Para[ParaEnd(i)];
        WDocDelete(&Doc, i, n);
        WDocInsert(&Doc, i, ReplaceText, rn, sid, pa);
        i += rn;
        count++;
    }
    Caret = Anchor = MIN(Caret, Doc.Len - 1);
    _snprintf(Status, sizeof(Status), "Apex Write has completed its search and has made %lu replacements.", count);
    Changed();
}

static VOID WordCount(VOID)
{
    ULONG words = 0, chars = 0, nospace = 0, paras = 0;
    BOOLEAN in = FALSE;
    Layout();
    for (ULONG i = 0; i + 1 < Doc.Len; i++) {
        CHAR c = Doc.Text[i];
        BOOLEAN wc = c != ' ' && c != '\n' && c != '\t' && c != '\f';
        if (wc && !in) words++;
        in = wc;
        if (((UCHAR)c & 0xC0) != 0x80 && c != '\n' && c != '\f') { chars++; if (c != ' ' && c != '\t') nospace++; }
        if (c == '\n' && i && Doc.Text[i - 1] != '\n') paras++;
    }
    if (Doc.Len > 1 && Doc.Text[Doc.Len - 2] != '\n') paras++;
    CHAR m[300];
    _snprintf(m, sizeof(m), "Statistics:\n\nPages\t\t\t%ld\nWords\t\t\t%lu\nCharacters (no spaces)\t%lu\nCharacters (with spaces)\t%lu\nParagraphs\t\t%lu\nLines\t\t\t%lu",
              PageCount, words, nospace, chars, paras, LineCount);
    OfcMessage(&Win, "Word Count", m);
}

static VOID InsertDate(ULONG Which)
{
    CHAR t[80];
    LONG d = OfcToday();
    if (Which == 0) OfcDateText(d, t, sizeof(t));
    else if (Which == 1) OfcDateLong(d, t, sizeof(t));
    else if (Which == 2) { LONG y, mo, dd; OfcDateParts(d, &y, &mo, &dd); _snprintf(t, sizeof(t), "%s %ld, %ld", OfcMonthNames[mo - 1], dd, y); }
    else { LONG m = OfcNowMinutes(), h = m / 60; _snprintf(t, sizeof(t), "%ld:%02ld %s", h % 12 ? h % 12 : 12, m % 60, h < 12 ? "AM" : "PM"); }
    InsertText(t, (ULONG)strlen(t), UK_OTHER);
}

/* templates: a few paragraphs in the quick styles */
static VOID AddPara(ULONG q, UCHAR Align, PCSTR Text)
{
    USHORT sid = WStyleId(&Quick[q]);
    ULONG at = Doc.Len - 1;
    WDocInsert(&Doc, at, Text, (ULONG)strlen(Text), sid, 0);
    WDocInsert(&Doc, at + (ULONG)strlen(Text), "\n", 1, sid, PA_MAKE(Align, 0, 0));
}
static VOID FromTemplate(LONG T)
{
    NewDocument();
    if (T <= 0) return;
    CHAR today[64];
    OfcDateLong(OfcToday(), today, sizeof(today));
    switch (T) {
    case 1:
        AddPara(0, 2, "Your Name\n123 Your Street\nYour City, ST 12345");
        AddPara(0, 2, today);
        AddPara(0, 0, "Recipient Name\nTitle\nCompany\n456 Their Street\nTheir City, ST 67890");
        AddPara(0, 0, "Dear Recipient Name:");
        AddPara(0, 0, "Type the body of your letter here. Keep it to the point: say why you are writing in the first paragraph, give the details in the next, and close with what you would like to happen.");
        AddPara(0, 0, "Sincerely,\n\n\nYour Name");
        break;
    case 2:
        AddPara(1, 0, "Report Title");
        AddPara(2, 0, "A subtitle that sums up the report");
        AddPara(3, 0, "Introduction");
        AddPara(0, 0, "Say what this report is about and why it matters.");
        AddPara(3, 0, "Findings");
        AddPara(4, 0, "First finding");
        AddPara(0, 0, "Describe what you found, with the facts that back it up.");
        AddPara(4, 0, "Second finding");
        AddPara(0, 0, "Describe the next thing you found.");
        AddPara(3, 0, "Conclusion");
        AddPara(0, 0, "Sum up, and say what should happen next.");
        break;
    case 3:
        AddPara(1, 0, "Your Name");
        AddPara(0, 0, "123 Your Street, Your City, ST 12345  \xE2\x80\xA2  (555) 555-0100  \xE2\x80\xA2  you@example.com");
        AddPara(3, 0, "Objective");
        AddPara(0, 0, "The job you want, and what you bring to it.");
        AddPara(3, 0, "Experience");
        AddPara(5, 0, "Job Title, Company  \xE2\x80\x94  2022 to now");
        AddPara(0, 0, "What you did there, and what came of it.");
        AddPara(3, 0, "Education");
        AddPara(5, 0, "Degree, School  \xE2\x80\x94  2021");
        AddPara(3, 0, "Skills");
        AddPara(0, 0, "Skills that fit the job you want.");
        break;
    case 4:
        AddPara(1, 0, "Memo");
        AddPara(7, 0, "To:");
        AddPara(7, 0, "From:");
        AddPara(7, 0, "CC:");
        AddPara(0, 0, today);
        AddPara(7, 0, "Re:");
        AddPara(0, 0, "Type your memo here.");
        break;
    case 5:
        AddPara(1, 1, "EVENT NAME");
        AddPara(2, 1, "Saturday, at 2 o'clock");
        AddPara(0, 1, "Join us for an afternoon of music, food and friends.");
        AddPara(4, 1, "Location of the event");
        AddPara(0, 1, "Call (555) 555-0100 for more information.");
        break;
    }
    /* drop the document's original empty paragraph at the end */
    if (Doc.Len >= 2 && Doc.Text[Doc.Len - 2] == '\n') WDocDelete(&Doc, Doc.Len - 1, 1);
    _snprintf(DocName, sizeof(DocName), "%s", Templates[T]);
    Caret = Anchor = 0;
    Dirty = TRUE;
    Modified = TRUE;
    ClearUndo();
    SetTitle();
}

static VOID Execute(OFC_COMMAND *c)
{
    RECT r = c->Anchor;
    Status[0] = 0;
    switch (c->Kind) {
    case OFC_CMD_NEW: NewTemplate = c->Index; Then(AFTER_NEW); return;
    case OFC_CMD_OPEN: Then(AFTER_OPEN); return;
    case OFC_CMD_SAVE: Save(); return;
    case OFC_CMD_SAVEAS: SaveAs(); return;
    case OFC_CMD_CLOSE: Then(AFTER_NEW); return;
    case OFC_CMD_EXIT: ShRequestClose(&Win); return;
    case OFC_CMD_RECENT: wcsncpy(AfterFile, c->Path, 259); Then(AFTER_OPENFILE); return;
    }
    switch (c->Id) {
    case ID_PASTE: Paste(); break;
    case ID_CUT: if (Caret != Anchor) { Copy(); PushUndo(UK_OTHER); DeleteRange(SelStart(), SelEnd()); Changed(); } break;
    case ID_COPY: Copy(); break;
    case ID_PAINTER:
        Painting = !Painting;
        if (Painting) { PaintStyle = CurrentStyle(); strcpy(Status, "Format Painter: select the text to apply the formatting to"); }
        break;
    case ID_STYLES: if (c->Index >= 0) ApplyQuick((ULONG)c->Index); break;
    case ID_FONT: OfcFontList(&Win, r, ID_FONT, CurrentStyle().Family); break;
    case ID_SIZE: OfcSizeList(&Win, r, ID_SIZE, CurrentStyle().Size); break;
    case ID_GROW: ApplyStyle(FnGrow, 1); break;
    case ID_SHRINK: ApplyStyle(FnGrow, 0); break;
    case ID_CLEAR: { ULONG s = SelStart(), e = SelEnd(); if (s == e) { HavePending = TRUE; Pending = DefaultStyle; break; }
        PushUndo(UK_OTHER); USHORT d = WStyleId(&DefaultStyle); for (ULONG i = s; i < e; i++) Doc.Style[i] = d; Changed(); break; }
    case ID_CASE: { static PCSTR const m[] = { "Sentence case.", "lowercase", "UPPERCASE", "Capitalize Each Word", "tOGGLE cASE" }; OfcMenu(&Win, r.left, r.bottom, m, ARRAYSIZE(m), M_CASE, -1); break; }
    case ID_BOLD: Toggle(IsBold, FnBold); break;
    case ID_ITALIC: Toggle(IsItalic, FnItalic); break;
    case ID_UNDER: Toggle(IsUnder, FnUnder); break;
    case ID_STRIKE: Toggle(IsStrike, FnStrike); break;
    case ID_COLOR: if (c->Index == 1) OfcPaletteOpen(&Win, r, ID_COLOR, TRUE); else { CSTYLE cs = CurrentStyle(); ULONG col = cs.Color; ApplyStyle(FnColor, col ? col : RGB(255, 0, 0)); } break;
    case ID_HILITE: if (c->Index == 1) OfcPaletteOpen(&Win, r, ID_HILITE, TRUE); else ApplyStyle(FnBack, CurrentStyle().Back ? 0 : RGB(255, 255, 0)); break;
    case ID_ALEFT: ApplyPara(PfAlign, 0); break;
    case ID_ACENTER: ApplyPara(PfAlign, 1); break;
    case ID_ARIGHT: ApplyPara(PfAlign, 2); break;
    case ID_BULLETS: ApplyPara(PfList, 1); break;
    case ID_NUMBERS: ApplyPara(PfList, 2); break;
    case ID_INDENT: ApplyPara(PfIndent, 1); break;
    case ID_OUTDENT: ApplyPara(PfIndent, 0); break;
    case ID_UNDO: DoUndo(FALSE); ShowCaret(); break;
    case ID_REDO: DoUndo(TRUE); ShowCaret(); break;
    case ID_SAVE: Save(); break;
    case ID_FIND: ShInputBox(&Win, "Find", "Find what:", FindText, "Find Next", NULL, FALSE, FindAnswer, NULL); break;
    case ID_REPLACE: ShInputBox(&Win, "Replace", "Find what:", FindText, "Next", NULL, FALSE, ReplaceFind, NULL); break;
    case ID_SELECT: Anchor = 0; Caret = Doc.Len - 1; break;
    case ID_PAGEBREAK: PageBreak(); break;
    case ID_DATETIME: { static PCSTR const m[] = { "11/11/2026 (short date)", "Wednesday, November 11, 2026 (long date)", "November 11, 2026", "10:39 AM (time)" };
        static CHAR t[4][64];
        static PCSTR live[4];
        LONG d = OfcToday();
        CHAR a[48]; OfcDateText(d, a, sizeof(a)); _snprintf(t[0], 64, "%s", a);
        OfcDateLong(d, t[1], 64);
        { LONG y, mo, dd; OfcDateParts(d, &y, &mo, &dd); _snprintf(t[2], 64, "%s %ld, %ld", OfcMonthNames[mo - 1], dd, y); }
        { LONG mi = OfcNowMinutes(), h = mi / 60; _snprintf(t[3], 64, "%ld:%02ld %s", h % 12 ? h % 12 : 12, mi % 60, h < 12 ? "AM" : "PM"); }
        for (int k = 0; k < 4; k++) live[k] = t[k];
        UNREFERENCED_PARAMETER(m);
        OfcMenu(&Win, r.left, r.bottom, live, 4, M_DATE, -1);
        break; }
    case ID_SYMBOL: OfcMenu(&Win, r.left, r.bottom, SymbolNames, ARRAYSIZE(SymbolNames), M_SYMBOL, -1); break;
    case ID_WORDCOUNT: WordCount(); break;
    case ID_FONTDLG: OfcFontList(&Win, OfcItemRect(&Bar, ShClientRect(&Win), ID_FONT), ID_FONT, CurrentStyle().Family); break;
    case ID_PARADLG: { CHAR m[200]; UCHAR pa = Doc.Para[ParaEnd(Caret)]; static PCSTR const al[4] = { "Left", "Centered", "Right", "Justified" };
        _snprintf(m, sizeof(m), "Alignment: %s\nIndentation: %u level(s)\nList: %s\nSpacing: 6 pt after, multiple 1.15", al[PA_ALIGN(pa)], PA_INDENT(pa),
                  PA_LIST(pa) == 1 ? "Bullets" : PA_LIST(pa) == 2 ? "Numbering" : "None");
        OfcMessage(&Win, "Paragraph", m); break; }
    }
    ShInvalidateWindow(&Win);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    RECT c = ShClientRect(w);
    if (id >= OFC_PALETTE && id <= OFC_PALETTE + 41) {
        if (id <= OFC_PALETTE + 40) {
            ULONG col;
            BOOLEAN has = OfcPaletteColor(id, &col);
            int f = OfcPaletteFor();
            OfcPaletteClose(w);
            ApplyStyle(f == ID_COLOR ? FnColor : FnBack, has ? col | 0xFF000000u : 0);
        }
        return;
    }
    if (id >= OFC_LISTITEM - 1 && id < OFC_LISTITEM + 64 && OfcListIsOpen()) {
        if (id == OFC_LISTITEM - 1) return;
        LONG k = id - OFC_LISTITEM;
        int f = OfcListFor();
        OfcListClose(w);
        if (f == ID_FONT) ApplyStyle(FnFamily, k == 1 ? DF_HEADINGS : k == 2 ? DF_BODY : (ULONG)(k - 4));
        else if (f == ID_SIZE && k < (LONG)OfcSizeCount) ApplyStyle(FnSize, OfcSizes[k]);
        return;
    }
    if (OfcOverlayOpen()) { OfcOverlaysClose(w); if (id != EL_PAGE) return; }
    if (id != EL_PAGE && id != EL_SCROLL && id != 0) {
        OFC_COMMAND cmd;
        if (OfcClick(&Bar, w, c, id, Dbl, &cmd)) Execute(&cmd);
        return;
    }
    if (id == EL_PAGE && Dbl) {
        /* a double click picks the word */
        ULONG i = IndexAt(x, y), s = i, e = i;
        while (s && OfcIsWord(Doc.Text[s - 1])) s--;
        while (e < Doc.Len - 1 && OfcIsWord(Doc.Text[e])) e++;
        while (e < Doc.Len - 1 && Doc.Text[e] == ' ') e++;
        Anchor = s;
        Caret = e;
        ShInvalidateWindow(w);
    }
    if (id == EL_SCROLL) {
        RECT v = View();
        LONG vh = v.bottom - v.top, dh = DocHeight();
        LONG th = MAX(30, vh * vh / MAX(dh, 1)), ty = v.top + (vh - th) * ScrollY / MAX(dh - vh, 1);
        ScrollY += y < ty ? -vh + 40 : y > ty + th ? vh - 40 : 0;
        ShInvalidateWindow(w);
    }
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    RECT v = View();
    if (id == EL_PAGE) {
        if (OfcPaletteIsOpen()) return;
        ULONG i = IndexAt(x, CLAMP(y, v.top, v.bottom - 1));
        if (Phase == DRAG_BEGIN) MoveCaret(i, (ShModifiers() & SH_MOD_SHIFT) != 0);
        else if (Phase == DRAG_MOVE) {
            if (y < v.top) ScrollY -= 20; else if (y > v.bottom) ScrollY += 20;
            Caret = i;
            ShInvalidateWindow(w);
        } else if (Phase == DRAG_END && Painting && Caret != Anchor) {
            Painting = FALSE;
            Status[0] = 0;
            PushUndo(UK_OTHER);
            USHORT id2 = WStyleId(&PaintStyle);
            for (ULONG k = SelStart(); k < SelEnd(); k++) Doc.Style[k] = id2;
            Changed();
        }
        return;
    }
    if (id == EL_SCROLL) {
        LONG vh = v.bottom - v.top, dh = DocHeight();
        if (Phase == DRAG_BEGIN) { DragY0 = y; DragScroll0 = ScrollY; return; }
        LONG th = MAX(30, vh * vh / MAX(dh, 1));
        ScrollY = DragScroll0 + (y - DragY0) * MAX(dh - vh, 0) / MAX(vh - th, 1);
        ShInvalidateWindow(w);
    }
}

static VOID Wheel(PSHWINDOW w, LONG Delta) { if (OfcListWheel(w, Delta)) return; ScrollY -= Delta * 60; ShInvalidateWindow(w); }

static VOID VerticalMove(LONG Lines_, BOOLEAN Extend)
{
    Layout();
    ULONG li = LineOf(Caret);
    WLINE *l = &Lines[li];
    if (PrefX < 0) PrefX = XOf(l, Caret);
    LONG target = (LONG)li + Lines_;
    LONG keep = PrefX;
    if (target < 0) { MoveCaret(0, Extend); PrefX = keep; return; }
    if (target >= (LONG)LineCount) { MoveCaret(Doc.Len - 1, Extend); PrefX = keep; return; }
    MoveCaret(IndexAtX(&Lines[target], PrefX), Extend);
    PrefX = keep;
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (OfcKey(&Bar, w, k)) return;
    if (OfcOverlayOpen()) { OfcOverlaysClose(w); if (k->Code == 0x01) return; }
    if (k->Code == 0x01 && Painting) { Painting = FALSE; Status[0] = 0; ShInvalidateWindow(w); return; }
    BOOLEAN sh = k->Shift;
    Status[0] = 0;
    if (k->Ctrl) {
        switch (k->Code) {
        case 0x1E: Anchor = 0; Caret = Doc.Len - 1; ShInvalidateWindow(w); return;        /* A */
        case 0x30: Toggle(IsBold, FnBold); return;
        case 0x17: Toggle(IsItalic, FnItalic); return;
        case 0x16: Toggle(IsUnder, FnUnder); return;
        case 0x2E: Copy(); return;
        case 0x2D: { OFC_COMMAND c = { OFC_CMD_ITEM, ID_CUT, -1 }; Execute(&c); return; }
        case 0x2F: Paste(); return;
        case 0x2C: DoUndo(FALSE); ShowCaret(); ShInvalidateWindow(w); return;
        case 0x15: DoUndo(TRUE); ShowCaret(); ShInvalidateWindow(w); return;
        case 0x1F: Save(); ShInvalidateWindow(w); return;
        case 0x18: Then(AFTER_OPEN); return;
        case 0x31: Then(AFTER_NEW); return;
        case 0x21: { OFC_COMMAND c = { OFC_CMD_ITEM, ID_FIND, -1 }; Execute(&c); return; }
        case 0x23: { OFC_COMMAND c = { OFC_CMD_ITEM, ID_REPLACE, -1 }; Execute(&c); return; }
        case 0x12: ApplyPara(PfAlign, 1); return;
        case 0x26: ApplyPara(PfAlign, 0); return;
        case 0x13: ApplyPara(PfAlign, 2); return;
        case 0x47: MoveCaret(0, sh); return;
        case 0x4F: MoveCaret(Doc.Len - 1, sh); return;
        case 0x4B: { ULONG i = Caret; while (i && !OfcIsWord(Doc.Text[i - 1])) i--; while (i && OfcIsWord(Doc.Text[i - 1])) i--; MoveCaret(i, sh); return; }
        case 0x4D: { ULONG i = Caret; while (i < Doc.Len - 1 && OfcIsWord(Doc.Text[i])) i++; while (i < Doc.Len - 1 && !OfcIsWord(Doc.Text[i])) i++; MoveCaret(i, sh); return; }
        }
        if (k->Ch == '\b') { Backspace(TRUE); return; }
        if (k->Ch == '\n') { PageBreak(); return; }
        return;
    }
    switch (k->Code) {
    case 0x4B: if (Caret != Anchor && !sh) MoveCaret(SelStart(), FALSE); else MoveCaret(OfcPrevChar(Doc.Text, Caret), sh); return;
    case 0x4D: if (Caret != Anchor && !sh) MoveCaret(SelEnd(), FALSE); else MoveCaret(OfcNextChar(Doc.Text, Caret, Doc.Len - 1), sh); return;
    case 0x48: VerticalMove(-1, sh); return;
    case 0x50: VerticalMove(1, sh); return;
    case 0x49: VerticalMove(-((View().bottom - View().top) / 22), sh); return;
    case 0x51: VerticalMove((View().bottom - View().top) / 22, sh); return;
    case 0x47: { Layout(); MoveCaret(Lines[LineOf(Caret)].Start, sh); return; }
    case 0x4F: { Layout(); WLINE *l = &Lines[LineOf(Caret)]; ULONG e = l->End; if (e > l->Start && e < ParaEnd(l->Start) && Doc.Text[e - 1] == ' ') e--; MoveCaret(e, sh); return; }
    case 0x53: if (k->E0 || !k->Ch) { DeleteForward(); return; } break;
    }
    if (k->Ch == '\b') { Backspace(FALSE); return; }
    if (k->Ch == '\n') { Enter(); return; }
    if (k->Ch == '\t') {
        /* Tab in a list indents it, like Word */
        UCHAR pa = Doc.Para[ParaEnd(Caret)];
        if (PA_LIST(pa) && Caret == ParaStart(Caret)) { ApplyPara(PfIndent, !sh); return; }
        InsertText("\t", 1, UK_TYPE);
        return;
    }
    if ((UCHAR)k->Ch >= 32) {
        CHAR c = k->Ch;
        InsertText(&c, 1, c == ' ' ? UK_OTHER : UK_TYPE);
        if (c == ' ') LastKind = UK_TYPE;
    }
}

static VOID MenuCommand(PSHWINDOW w, int Cmd)
{
    if (Cmd >= M_CASE && Cmd < M_CASE + 5) ChangeCase((ULONG)(Cmd - M_CASE));
    else if (Cmd >= M_SYMBOL && Cmd < M_SYMBOL + (int)ARRAYSIZE(Symbols)) { PCSTR t = Symbols[Cmd - M_SYMBOL]; InsertText(t, (ULONG)strlen(t), UK_OTHER); }
    else if (Cmd >= M_DATE && Cmd < M_DATE + 4) InsertDate((ULONG)(Cmd - M_DATE));
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    OfcTick(&Bar, w);
    if (ShIsActive(w) && ShTicks() - CaretAt > 530) {
        CaretAt = ShTicks();
        CaretOn = !CaretOn;
        ShInvalidate(View());
    }
    static BOOLEAN wasModified;
    if (wasModified != Modified) { wasModified = Modified; SetTitle(); }
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Modified) { Then(AFTER_CLOSE); return FALSE; }
    NewDocument();
    return TRUE;
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        OfcInit(&Bar, Args);
        WDocInit(&Doc);
        Win.Icon = ShIcons.Doc16;
        PAPXIMAGE ic = NULL;
        WCHAR ip[260];
        ShJoinPath(ip, ARRAYSIZE(ip), Args->Folder, L"WRITE16.AIM");
        if ((ic = ShLoadImageFile(ip)) != NULL) Win.Icon = ic;
        RECT wa = ShWorkArea();
        LONG ww = MIN(1000, wa.right - wa.left - 20), wh = MIN(740, wa.bottom - wa.top - 20);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - ww) / 2, wa.top + 10, ww, wh);
        Win.MinW = 560;
        Win.MinH = 360;
        Win.Paint = Paint;
        Win.HitTest = HitTest;
        Win.Click = Click;
        Win.Drag = Drag;
        Win.Wheel = Wheel;
        Win.Key = Key;
        Win.Tick = Tick;
        Win.MenuCommand = MenuCommand;
        Win.QueryClose = QueryClose;
        NewDocument();
        ShRegisterWindow(&Win);
    }
    if (Args->Document) {
        if (Modified && Win.Open) { wcsncpy(AfterFile, Args->Document, 259); Then(AFTER_OPENFILE); }
        else LoadFile(Args->Document);
    }
    OfcOpen(&Bar, &Win, Args);                  /* the splash first, the first time (Milestone 29) */
    return STATUS_SUCCESS;
}
