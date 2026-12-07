/*
 * notepad.c - Notepad: a plain text editor, modelled on the Windows one.
 *
 *   File    New, Open, Save, Save As, Print, Exit (asks to save unsaved changes)
 *   Edit    Undo (one level, toggles like Notepad), Cut, Copy, Paste, Delete,
 *           Find, Find Next, Replace, Go To, Select All, Time/Date
 *   Format  Word Wrap
 *   View    Status Bar
 *
 * The text lives in one UTF-8 buffer with '\n' line ends. Files are read as
 * UTF-8 (with or without BOM), UTF-16 LE or ANSI (Latin-1) and written back
 * in the same encoding and line-end style (CRLF or LF).
 */
#include "shell.h"

#define NP_MAX_BYTES    (4 * 1024 * 1024)
#define BAR_H           22          /* menu bar */
#define SB              17          /* scroll bar thickness */
#define STATUS_H        22
#define TABW            8
#define PAD             4

enum { NP_EL_MENU = EL_FIRST, NP_EL_TEXT = EL_FIRST + 10, NP_EL_VSCROLL, NP_EL_HSCROLL };
enum {
    CMD_NEW = 1, CMD_OPEN, CMD_SAVE, CMD_SAVEAS, CMD_EXIT, CMD_PRINT,
    CMD_UNDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_DELETE, CMD_FIND, CMD_FINDNEXT, CMD_REPLACE, CMD_GOTO,
    CMD_SELECTALL, CMD_TIMEDATE, CMD_WORDWRAP, CMD_STATUSBAR, CMD_ABOUT,
};
enum { PA_NONE, PA_NEW, PA_OPEN_DIALOG, PA_OPEN_PATH, PA_CLOSE };
enum { ENC_UTF8, ENC_UTF8_BOM, ENC_UTF16LE, ENC_ANSI };
enum { EDIT_NONE, EDIT_TYPE, EDIT_DELETE };

SHWINDOW NotepadWindow;

static PCHAR Buf;
static ULONG Len, Cap;
static PCHAR UndoBuf;
static ULONG UndoLen, UndoCap, UndoCaret;
static BOOLEAN CanUndo;
static int LastEdit;
static ULONG Caret, Anchor;
static LONG GoalCol = -1;

static PULONG Vl;                   /* start offset of each visual line */
static ULONG VlCount, VlCap;
static LONG LayoutWidth = -1;
static LONG MaxCols;
static LONG Top, LeftCol;

static BOOLEAN WordWrap, ShowStatus = TRUE, Modified;
static WCHAR Path[260];
static CHAR FileName[160] = "Untitled";
static CHAR Title[200] = "Untitled - Notepad";
static int Encoding = ENC_UTF8;
static BOOLEAN CrLf = TRUE;

static LONG Adv16, LineH, Ascent;
static CHAR FindText[128];
static BOOLEAN MatchCase;
static CHAR ReplaceFind[128];
static int Pending;
static WCHAR PendingPath[260];
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink;
static int ScrollPart;              /* while dragging a scroll bar: 1 thumb */
static LONG ScrollGrab;

static VOID UpdateTitle(VOID);
static VOID Relayout(VOID);

/* ================================================================ layout */
static RECT BarRect(RECT c) { return (RECT){ c.left, c.top, c.right, c.top + BAR_H }; }
static LONG StatusTop(RECT c) { return ShowStatus ? c.bottom - STATUS_H : c.bottom; }
static RECT TextRect(RECT c)
{
    return (RECT){ c.left, c.top + BAR_H + 1, c.right - SB, StatusTop(c) - (WordWrap ? 0 : SB) };
}
static RECT VScrollRect(RECT c) { RECT t = TextRect(c); return (RECT){ t.right, t.top, c.right, t.bottom }; }
static RECT HScrollRect(RECT c) { RECT t = TextRect(c); return (RECT){ t.left, t.bottom, t.right, t.bottom + SB }; }
static LONG VisibleLines(RECT c) { RECT t = TextRect(c); return MAX(1, (t.bottom - t.top - 2) / LineH); }
static LONG VisibleCols(RECT c) { RECT t = TextRect(c); return MAX(1, (t.right - t.left - 2 * PAD) * 16 / Adv16); }
static LONG ColX(RECT t, LONG Col) { return t.left + PAD + (((Col - LeftCol) * Adv16 + 8) >> 4); }

static PCSTR const MenuNames[] = { "File", "Edit", "Format", "View", "Help" };
static RECT MenuItemRect(RECT c, int i)          /* where Cl99MenuBar puts each name */
{
    LONG x = c.left + 2;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, MenuNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MenuNames[i]) + 14, BAR_H - 2);
}

/* ================================================================ text helpers */
static BOOLEAN IsCont(UCHAR c) { return (c & 0xC0) == 0x80; }
static ULONG NextChar(ULONG i) { if (i >= Len) return Len; i++; while (i < Len && IsCont((UCHAR)Buf[i])) i++; return i; }
static ULONG PrevChar(ULONG i) { if (!i) return 0; i--; while (i && IsCont((UCHAR)Buf[i])) i--; return i; }
static ULONG SelStart(VOID) { return MIN(Caret, Anchor); }
static ULONG SelEnd(VOID) { return MAX(Caret, Anchor); }
static BOOLEAN HasSel(VOID) { return Caret != Anchor; }

static BOOLEAN IsWordChar(UCHAR c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
}

static BOOLEAN Reserve(PCHAR *B, PULONG C, ULONG Need)
{
    if (Need + 1 <= *C) return TRUE;
    ULONG n = MAX(*C ? *C : 4096, 4096u);
    while (n < Need + 1) n *= 2;
    PCHAR nb = ExAllocatePoolWithTag(NonPagedPool, n, 'xtPN');
    if (!nb) return FALSE;
    if (*B) { memcpy(nb, *B, *C); ExFreePool(*B); }
    *B = nb;
    *C = n;
    return TRUE;
}

/* ================================================================ visual lines */
static VOID PushLine(ULONG Start)
{
    if (VlCount + 1 > VlCap) {
        ULONG n = VlCap ? VlCap * 2 : 1024;
        PULONG nv = ExAllocatePoolWithTag(NonPagedPool, n * sizeof(ULONG), 'lvPN');
        if (!nv) return;
        if (Vl) { memcpy(nv, Vl, VlCount * sizeof(ULONG)); ExFreePool(Vl); }
        Vl = nv;
        VlCap = n;
    }
    Vl[VlCount++] = Start;
}

static LONG CharCols(ULONG i, LONG Col)
{
    UCHAR c = (UCHAR)Buf[i];
    if (c == '\t') return TABW - Col % TABW;
    return IsCont(c) ? 0 : 1;
}

static VOID Relayout(VOID)
{
    RECT c = ShClientRect(&NotepadWindow);
    LONG wrapCols = VisibleCols(c);
    LayoutWidth = c.right - c.left;
    VlCount = 0;
    MaxCols = 0;
    PushLine(0);
    ULONG lineStart = 0, lastBreak = 0, i = 0;
    LONG col = 0;
    while (i < Len) {
        UCHAR ch = (UCHAR)Buf[i];
        if (ch == '\n') {
            MaxCols = MAX(MaxCols, col);
            i++;
            PushLine(i);
            lineStart = lastBreak = i;
            col = 0;
            continue;
        }
        LONG w = CharCols(i, col);
        if (WordWrap && w && col + w > wrapCols && i > lineStart) {
            ULONG brk = lastBreak > lineStart ? lastBreak : i;
            PushLine(brk);
            lineStart = lastBreak = brk;
            col = 0;
            for (ULONG j = brk; j < i; j++) col += CharCols(j, col);
            continue;
        }
        col += w;
        i++;
        if (ch == ' ' || ch == '\t') lastBreak = i;
    }
    MaxCols = MAX(MaxCols, col);
}

static ULONG LineEnd(ULONG v)
{
    ULONG e = v + 1 < VlCount ? Vl[v + 1] : Len;
    if (e > Vl[v] && Buf[e - 1] == '\n') e--;
    return e;
}

static ULONG LineOf(ULONG Off)
{
    ULONG lo = 0, hi = VlCount - 1;
    while (lo < hi) {
        ULONG mid = (lo + hi + 1) / 2;
        if (Vl[mid] <= Off) lo = mid; else hi = mid - 1;
    }
    return lo;
}

static LONG ColOf(ULONG v, ULONG Off)
{
    LONG col = 0;
    for (ULONG i = Vl[v]; i < Off && i < Len; i++) col += CharCols(i, col);
    return col;
}

static ULONG OffAtCol(ULONG v, LONG Target)
{
    ULONG i = Vl[v], e = LineEnd(v);
    LONG col = 0;
    while (i < e) {
        LONG w = CharCols(i, col);
        if (w && Target < col + (w + 1) / 2) return i;
        col += w;
        i++;
        while (i < e && IsCont((UCHAR)Buf[i])) i++;
    }
    return e;
}

/* the logical (file) line and character column of the caret, for the status bar */
static VOID CaretLineCol(PULONG Line, PULONG Col)
{
    ULONG ln = 1, start = 0;
    for (ULONG i = 0; i < Caret; i++) if (Buf[i] == '\n') { ln++; start = i + 1; }
    ULONG col = 1;
    for (ULONG i = start; i < Caret; i++) if (!IsCont((UCHAR)Buf[i])) col++;
    *Line = ln;
    *Col = col;
}

static VOID ClampScroll(VOID)
{
    RECT c = ShClientRect(&NotepadWindow);
    LONG maxTop = MAX(0, (LONG)VlCount - VisibleLines(c));
    Top = CLAMP(Top, 0, maxTop);
    LONG maxLeft = WordWrap ? 0 : MAX(0, MaxCols + 1 - VisibleCols(c));
    LeftCol = CLAMP(LeftCol, 0, maxLeft);
}

static VOID EnsureCaretVisible(VOID)
{
    RECT c = ShClientRect(&NotepadWindow);
    LONG v = (LONG)LineOf(Caret), vis = VisibleLines(c);
    if (v < Top) Top = v;
    if (v >= Top + vis) Top = v - vis + 1;
    if (!WordWrap) {
        LONG col = ColOf((ULONG)v, Caret), cols = VisibleCols(c);
        if (col < LeftCol) LeftCol = MAX(0, col - cols / 4);
        if (col >= LeftCol + cols) LeftCol = col - cols + cols / 4;
    } else LeftCol = 0;
    ClampScroll();
}

/* what the screen showed after the last change, so the next one can repaint only the lines it touched */
static LONG LastTop = -1, LastLeft, LastMaxCols;
static ULONG LastVlCount, LastLo, LastHi;
static BOOLEAN FullRedraw;

static VOID Changed(BOOLEAN Edit)
{
    if (Edit) {
        Relayout();
        if (!Modified) { Modified = TRUE; UpdateTitle(); }
    }
    CaretOn = TRUE;
    LastBlink = ShTicks();
    EnsureCaretVisible();
    RECT c = ShClientRect(&NotepadWindow);
    ULONG lo = LineOf(SelStart()), hi = LineOf(SelEnd());
    if (!FullRedraw && !WordWrap && LastTop >= 0 && Top == LastTop && LeftCol == LastLeft && VlCount == LastVlCount) {
        /* the same lines are on screen: repaint the rows between the old and new caret/selection,
           the status bar and the horizontal scroll bar */
        RECT t = TextRect(c);
        ULONG a = MIN(lo, LastLo), b = MAX(hi, LastHi);
        LONG y0 = MAX(t.top, t.top + 2 + ((LONG)a - Top) * LineH);
        LONG y1 = MIN(t.bottom, t.top + 2 + ((LONG)b - Top + 1) * LineH);
        if (y1 > y0) ShInvalidate((RECT){ t.left, y0, t.right, y1 });
        if (MaxCols != LastMaxCols) ShInvalidate(HScrollRect(c));
        if (ShowStatus) ShInvalidate((RECT){ c.left, c.bottom - STATUS_H, c.right, c.bottom });
    } else {
        ShInvalidate(c);                                 /* the frame doesn't change while editing */
    }
    FullRedraw = FALSE;
    LastTop = Top;
    LastLeft = LeftCol;
    LastMaxCols = MaxCols;
    LastVlCount = VlCount;
    LastLo = lo;
    LastHi = hi;
}

/* ================================================================ editing */
static VOID Snapshot(VOID)
{
    if (!Reserve(&UndoBuf, &UndoCap, Len)) { CanUndo = FALSE; return; }
    memcpy(UndoBuf, Buf, Len);
    UndoLen = Len;
    UndoCaret = Caret;
    CanUndo = TRUE;
}

static VOID BeginEdit(int Kind)
{
    if (Kind == EDIT_NONE || Kind != LastEdit) Snapshot();
    LastEdit = Kind;
}

static VOID Undo(VOID)
{
    if (!CanUndo) return;
    PCHAR b = Buf; Buf = UndoBuf; UndoBuf = b;
    ULONG t = Len; Len = UndoLen; UndoLen = t;
    t = Cap; Cap = UndoCap; UndoCap = t;
    t = Caret; Caret = Anchor = MIN(UndoCaret, Len); UndoCaret = t;
    LastEdit = EDIT_NONE;                   /* Ctrl+Z again redoes, like Notepad */
    GoalCol = -1;
    FullRedraw = TRUE;
    Changed(TRUE);
}

/* replace [A,B) with Text (already cleaned: '\n' line ends, no NULs) */
static BOOLEAN ReplaceRange(ULONG A, ULONG B, PCSTR Text, ULONG TLen)
{
    if (Len - (B - A) + TLen > NP_MAX_BYTES) { ShDing(); return FALSE; }
    if (!Reserve(&Buf, &Cap, Len - (B - A) + TLen)) { ShDing(); return FALSE; }
    memmove(Buf + A + TLen, Buf + B, Len - B);
    memcpy(Buf + A, Text, TLen);
    Len = Len - (B - A) + TLen;
    Buf[Len] = 0;
    Caret = Anchor = A + TLen;
    GoalCol = -1;
    return TRUE;
}

static VOID InsertText(PCSTR Text, ULONG TLen, int Kind)
{
    BeginEdit(Kind);
    if (ReplaceRange(SelStart(), SelEnd(), Text, TLen)) Changed(TRUE);
}

/* clipboard text -> '\n' line ends, no NULs */
static VOID InsertClean(PCSTR Text, ULONG TLen)
{
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, TLen + 1, 'tpPN');
    if (!t) return;
    ULONG n = 0;
    for (ULONG i = 0; i < TLen; i++) {
        CHAR ch = Text[i];
        if (ch == '\r') { t[n++] = '\n'; if (i + 1 < TLen && Text[i + 1] == '\n') i++; }
        else if (ch) t[n++] = ch;
    }
    InsertText(t, n, EDIT_NONE);
    ExFreePool(t);
}

/* copy the selection to the clipboard with Windows line ends */
static VOID CopySelection(VOID)
{
    ULONG a = SelStart(), b = SelEnd(), lines = 0;
    if (a == b) return;
    for (ULONG i = a; i < b; i++) if (Buf[i] == '\n') lines++;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, b - a + lines + 1, 'pcPN');
    if (!t) return;
    ULONG n = 0;
    for (ULONG i = a; i < b; i++) { if (Buf[i] == '\n') t[n++] = '\r'; t[n++] = Buf[i]; }
    ShSetClipboardText(t, n);
    ExFreePool(t);
}

static VOID DeleteSelectionOr(BOOLEAN Forward)
{
    if (HasSel()) { BeginEdit(EDIT_DELETE); ReplaceRange(SelStart(), SelEnd(), "", 0); Changed(TRUE); return; }
    if (Forward ? Caret >= Len : Caret == 0) return;
    BeginEdit(EDIT_DELETE);
    if (Forward) ReplaceRange(Caret, NextChar(Caret), "", 0);
    else ReplaceRange(PrevChar(Caret), Caret, "", 0);
    Changed(TRUE);
}

static VOID MoveTo(ULONG Off, BOOLEAN Extend, BOOLEAN KeepGoal)
{
    Caret = MIN(Off, Len);
    if (!Extend) Anchor = Caret;
    if (!KeepGoal) GoalCol = -1;
    LastEdit = EDIT_NONE;
    Changed(FALSE);
}

static VOID MoveVertical(LONG Lines, BOOLEAN Extend)
{
    LONG v = (LONG)LineOf(Caret);
    if (GoalCol < 0) GoalCol = ColOf((ULONG)v, Caret);
    LONG nv = CLAMP(v + Lines, 0, (LONG)VlCount - 1);
    if (nv == v) { MoveTo(Lines < 0 ? 0 : Len, Extend, FALSE); return; }
    MoveTo(OffAtCol((ULONG)nv, GoalCol), Extend, TRUE);
}

static ULONG WordLeft(ULONG i)
{
    while (i && !IsWordChar((UCHAR)Buf[i - 1])) i--;
    while (i && IsWordChar((UCHAR)Buf[i - 1])) i--;
    return i;
}

static ULONG WordRight(ULONG i)
{
    while (i < Len && IsWordChar((UCHAR)Buf[i])) i++;
    while (i < Len && !IsWordChar((UCHAR)Buf[i]) && Buf[i] != '\n') i++;
    return i;
}

/* ================================================================ files */
static VOID SetName(PCWSTR P)
{
    if (!P) { Path[0] = 0; strcpy(FileName, "Untitled"); UpdateTitle(); return; }
    wcsncpy(Path, P, ARRAYSIZE(Path) - 1);
    Path[ARRAYSIZE(Path) - 1] = 0;
    PCWSTR leaf = Path;
    for (PCWSTR p = Path; *p; p++) if (*p == '\\') leaf = p + 1;
    ShUtf16ToUtf8(FileName, sizeof(FileName), leaf, (ULONG)wcslen(leaf));
    UpdateTitle();
}

static VOID UpdateTitle(VOID)
{
    _snprintf(Title, sizeof(Title), "%s%s - Notepad", Modified ? "*" : "", FileName);
    ShInvalidateWindow(&NotepadWindow);
    ShInvalidateTaskbar();
}

static VOID NewDocument(VOID)
{
    Len = 0;
    if (Reserve(&Buf, &Cap, 0)) Buf[0] = 0;
    Caret = Anchor = 0;
    Top = LeftCol = 0;
    CanUndo = FALSE;
    LastEdit = EDIT_NONE;
    Encoding = ENC_UTF8;
    CrLf = TRUE;
    Modified = FALSE;
    SetName(NULL);
    Relayout();
    ShInvalidateWindow(&NotepadWindow);
}

static VOID Message(PCSTR Text, SH_MB_ICON Icon)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(&NotepadWindow, "Notepad", Text, Icon, ok, 1, 0, 0, NULL, NULL);
}

static BOOLEAN ValidUtf8(const UCHAR *s, ULONG n)
{
    for (ULONG i = 0; i < n;) {
        UCHAR c = s[i];
        ULONG extra = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 9;
        if (extra == 9 || (extra && c < 0xC2 && extra == 1) || i + extra >= n + (extra ? 0 : 1)) return FALSE;
        for (ULONG k = 1; k <= extra; k++) if (i + k >= n || (s[i + k] & 0xC0) != 0x80) return FALSE;
        i += extra + 1;
    }
    return TRUE;
}

static BOOLEAN LoadFile(PCWSTR P)
{
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(P, &data, &size);
    CHAR name[200], m[300];
    PCWSTR leaf = P;
    for (PCWSTR p = P; *p; p++) if (*p == '\\') leaf = p + 1;
    ShUtf16ToUtf8(name, sizeof(name), leaf, (ULONG)wcslen(leaf));
    if (!NT_SUCCESS(st)) {
        _snprintf(m, sizeof(m), "%s\nCannot open this file (status %08X).", name, st);
        Message(m, MB_ICON_ERROR);
        return FALSE;
    }
    if (size > NP_MAX_BYTES) {
        ExFreePool(data);
        _snprintf(m, sizeof(m), "%s\nThis file is too large for Notepad (the limit is 4 MB).", name);
        Message(m, MB_ICON_WARNING);
        return FALSE;
    }
    const UCHAR *s = data;
    ULONG n = size;
    int enc = ENC_UTF8;
    PCHAR utf8 = NULL;
    ULONG ulen = 0;
    if (n >= 2 && s[0] == 0xFF && s[1] == 0xFE) {
        enc = ENC_UTF16LE;
        utf8 = ExAllocatePoolWithTag(NonPagedPool, (n / 2) * 3 + 1, 'ldPN');
        for (ULONG i = 2; utf8 && i + 1 < n; i += 2) {
            ULONG c = s[i] | (s[i + 1] << 8);
            if (c >= 0xD800 && c < 0xE000) c = '?';           /* outside the BMP: not drawable anyway */
            if (c < 0x80) utf8[ulen++] = (CHAR)c;
            else if (c < 0x800) { utf8[ulen++] = (CHAR)(0xC0 | (c >> 6)); utf8[ulen++] = (CHAR)(0x80 | (c & 0x3F)); }
            else {
                utf8[ulen++] = (CHAR)(0xE0 | (c >> 12)); utf8[ulen++] = (CHAR)(0x80 | ((c >> 6) & 0x3F));
                utf8[ulen++] = (CHAR)(0x80 | (c & 0x3F));
            }
        }
    } else {
        if (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF) { enc = ENC_UTF8_BOM; s += 3; n -= 3; }
        if (enc == ENC_UTF8 && !ValidUtf8(s, n)) enc = ENC_ANSI;
        utf8 = ExAllocatePoolWithTag(NonPagedPool, enc == ENC_ANSI ? n * 2 + 1 : n + 1, 'ldPN');
        for (ULONG i = 0; utf8 && i < n; i++) {
            UCHAR c = s[i];
            if (enc == ENC_ANSI && c >= 0x80) { utf8[ulen++] = (CHAR)(0xC0 | (c >> 6)); utf8[ulen++] = (CHAR)(0x80 | (c & 0x3F)); }
            else utf8[ulen++] = (CHAR)c;
        }
    }
    ExFreePool(data);
    if (!utf8) { Message("Not enough memory to open this file.", MB_ICON_ERROR); return FALSE; }

    /* line ends: remember the style, keep '\n' inside */
    BOOLEAN sawCrLf = FALSE, sawLf = FALSE;
    ULONG out = 0;
    for (ULONG i = 0; i < ulen; i++) {
        CHAR c = utf8[i];
        if (c == '\r') {
            if (i + 1 < ulen && utf8[i + 1] == '\n') { i++; sawCrLf = TRUE; }
            utf8[out++] = '\n';
        } else if (c == '\n') { sawLf = TRUE; utf8[out++] = '\n'; }
        else utf8[out++] = c ? c : ' ';
    }
    if (!Reserve(&Buf, &Cap, out)) { ExFreePool(utf8); Message("Not enough memory to open this file.", MB_ICON_ERROR); return FALSE; }
    memcpy(Buf, utf8, out);
    Len = out;
    Buf[Len] = 0;
    ExFreePool(utf8);
    Encoding = enc;
    CrLf = sawCrLf || !sawLf;
    Caret = Anchor = 0;
    Top = LeftCol = 0;
    CanUndo = FALSE;
    LastEdit = EDIT_NONE;
    GoalCol = -1;
    Modified = FALSE;
    SetName(P);
    Relayout();
    ShInvalidateWindow(&NotepadWindow);
    DbgPrint("Notepad: opened %S (%u bytes)\n", P, Len);
    return TRUE;
}

static BOOLEAN WriteFile(PCWSTR P)
{
    ULONG lines = 0;
    for (ULONG i = 0; i < Len; i++) if (Buf[i] == '\n') lines++;
    ULONG max = (Len + lines) * 2 + 4;
    PUCHAR out = ExAllocatePoolWithTag(NonPagedPool, max, 'wsPN');
    if (!out) { Message("Not enough memory to save this file.", MB_ICON_ERROR); return FALSE; }
    ULONG n = 0;
    if (Encoding == ENC_UTF8_BOM) { out[n++] = 0xEF; out[n++] = 0xBB; out[n++] = 0xBF; }
    if (Encoding == ENC_UTF16LE) { out[n++] = 0xFF; out[n++] = 0xFE; }
    const UCHAR *s = (const UCHAR *)Buf;
    for (ULONG i = 0; i < Len;) {
        ULONG c = s[i++];
        if (c >= 0xC0 && c < 0xE0 && i < Len) c = ((c & 0x1F) << 6) | (s[i++] & 0x3F);
        else if (c >= 0xE0 && c < 0xF0 && i + 1 < Len) { c = ((c & 0x0F) << 12) | ((s[i] & 0x3F) << 6) | (s[i + 1] & 0x3F); i += 2; }
        else if (c >= 0xF0 && c < 0xF8) { i += 3; c = '?'; }
        if (c == '\n' && CrLf) {
            if (Encoding == ENC_UTF16LE) { out[n++] = '\r'; out[n++] = 0; }
            else out[n++] = '\r';
        }
        if (Encoding == ENC_UTF16LE) { out[n++] = (UCHAR)c; out[n++] = (UCHAR)(c >> 8); }
        else if (Encoding == ENC_ANSI) out[n++] = c < 0x100 ? (UCHAR)c : '?';
        else if (c < 0x80) out[n++] = (UCHAR)c;
        else if (c < 0x800) { out[n++] = (UCHAR)(0xC0 | (c >> 6)); out[n++] = (UCHAR)(0x80 | (c & 0x3F)); }
        else { out[n++] = (UCHAR)(0xE0 | (c >> 12)); out[n++] = (UCHAR)(0x80 | ((c >> 6) & 0x3F)); out[n++] = (UCHAR)(0x80 | (c & 0x3F)); }
    }
    NTSTATUS st = ShMayWrite(&NotepadWindow, P) ? IoWriteWholeFile(P, out, n) : STATUS_ACCESS_DENIED;
    ExFreePool(out);
    if (!NT_SUCCESS(st)) {
        CHAR name[200], m[320];
        PCWSTR leaf = P;
        for (PCWSTR p = P; *p; p++) if (*p == '\\') leaf = p + 1;
        ShUtf16ToUtf8(name, sizeof(name), leaf, (ULONG)wcslen(leaf));
        _snprintf(m, sizeof(m), "%s\n%s", name,
                  st == STATUS_MEDIA_WRITE_PROTECTED ? "This drive is read-only. Use Save As to save it on drive C:." :
                  st == STATUS_DISK_FULL ? "There is not enough space on the disk." :
                  st == STATUS_ACCESS_DENIED ? "Access is denied. You don't have permission to save in this location.\n"
                                               "Save it in your Documents folder, or run Notepad as administrator." :
                  "Cannot save this file. Check that drive C: is set up (open Computer).");
        Message(m, MB_ICON_ERROR);
        DbgPrint("Notepad: save %S failed %08X\n", P, st);
        return FALSE;
    }
    Modified = FALSE;
    SetName(P);
    ExplorerRefresh();
    DbgPrint("Notepad: saved %S (%u bytes)\n", P, n);
    return TRUE;
}

/* ================================================================ save prompts and pending actions */
static VOID OpenDialogDone(PVOID Ctx, PCWSTR P);
static VOID SaveAs(BOOLEAN ContinueAfter);

static VOID RunPending(VOID)
{
    int pa = Pending;
    Pending = PA_NONE;
    switch (pa) {
    case PA_NEW: NewDocument(); break;
    case PA_OPEN_DIALOG: {
        WCHAR folder[260] = L"";
        if (Path[0]) {
            wcscpy(folder, Path);
            SIZE_T n = wcslen(folder);
            while (n && folder[n - 1] != '\\') n--;
            folder[n] = 0;
        }
        ShFileDialog(&NotepadWindow, FALSE, "Open", folder, NULL, OpenDialogDone, NULL);
        break;
    }
    case PA_OPEN_PATH: LoadFile(PendingPath); break;
    case PA_CLOSE: NewDocument(); ShCloseWindow(&NotepadWindow); break;
    default: break;
    }
}

static VOID OpenDialogDone(PVOID Ctx, PCWSTR P)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (P) LoadFile(P);
}

static BOOLEAN ContinueAfterSave;

static VOID SaveAsDone(PVOID Ctx, PCWSTR P)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!P) { Pending = PA_NONE; return; }
    if (WriteFile(P) && ContinueAfterSave) RunPending();
    else Pending = PA_NONE;
}

static VOID SaveAs(BOOLEAN ContinueAfter)
{
    ContinueAfterSave = ContinueAfter;
    WCHAR folder[260] = L"", name[160];
    if (Path[0]) {
        wcscpy(folder, Path);
        SIZE_T n = wcslen(folder);
        while (n && folder[n - 1] != '\\') n--;
        wcscpy(name, folder + n);
        folder[n] = 0;
    }
    ShFileDialog(&NotepadWindow, TRUE, "Save As", folder, Path[0] ? name : L"Untitled.txt", SaveAsDone, NULL);
}

static VOID Save(BOOLEAN ContinueAfter)
{
    if (!Path[0]) { SaveAs(ContinueAfter); return; }
    if (WriteFile(Path)) { if (ContinueAfter) RunPending(); }
    else Pending = PA_NONE;
}

static VOID SaveAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) Save(TRUE);
    else if (Button == 1) RunPending();
    else Pending = PA_NONE;
}

static VOID AskSaveThen(int Action)
{
    Pending = Action;
    if (!Modified) { RunPending(); return; }
    CHAR m[240];
    _snprintf(m, sizeof(m), "The text in the %s file has changed.\n\nDo you want to save the changes?", Path[0] ? FileName : "Untitled");
    static PCSTR const b[] = { "Yes", "No", "Cancel" };            /* Windows 2000's words */
    ShMessageBox(&NotepadWindow, "Notepad", m, MB_ICON_WARNING, b, 3, 0, 2, SaveAnswer, NULL);
}

VOID NotepadOpenFile(PCWSTR P)
{
    ShOpenWindow(&NotepadWindow);
    if (Path[0] && !_wcsicmp(Path, P) && !Modified) return;
    wcsncpy(PendingPath, P, ARRAYSIZE(PendingPath) - 1);
    AskSaveThen(PA_OPEN_PATH);
}

/* ================================================================ find, replace, go to */
static BOOLEAN MatchAt(ULONG i, PCSTR T, ULONG TLen, BOOLEAN Case)
{
    if (i + TLen > Len) return FALSE;
    for (ULONG k = 0; k < TLen; k++) {
        CHAR a = Buf[i + k], b = T[k];
        if (!Case) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
        if (a != b) return FALSE;
    }
    return TRUE;
}

static VOID FindNext(VOID)
{
    ULONG tl = (ULONG)strlen(FindText);
    if (!tl) return;
    ULONG from = SelEnd();
    for (ULONG pass = 0; pass < 2; pass++) {
        ULONG a = pass ? 0 : from, b = pass ? MIN(from + tl, Len) : Len;
        for (ULONG i = a; i + tl <= b; i++)
            if (MatchAt(i, FindText, tl, MatchCase)) {
                Anchor = i;
                Caret = i + tl;
                LastEdit = EDIT_NONE;
                GoalCol = -1;
                Changed(FALSE);
                return;
            }
    }
    CHAR m[200];
    _snprintf(m, sizeof(m), "Cannot find \"%s\"", FindText);
    Message(m, MB_ICON_INFO);
}

static VOID FindAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Text || !*Text) return;
    strncpy(FindText, Text, sizeof(FindText) - 1);
    MatchCase = Checked;
    FindNext();
}

static VOID SelectionAsInitial(PCHAR Out, ULONG Size, PCSTR Fallback)
{
    ULONG a = SelStart(), b = SelEnd();
    if (a < b && b - a < Size) {
        BOOLEAN oneLine = TRUE;
        for (ULONG i = a; i < b; i++) if (Buf[i] == '\n') oneLine = FALSE;
        if (oneLine) { memcpy(Out, Buf + a, b - a); Out[b - a] = 0; return; }
    }
    strncpy(Out, Fallback, Size - 1);
    Out[Size - 1] = 0;
}

static VOID ShowFind(VOID)
{
    CHAR init[128];
    SelectionAsInitial(init, sizeof(init), FindText);
    ShInputBox(&NotepadWindow, "Find", "Find what:", init, "Find Next", "Match case", MatchCase, FindAnswer, NULL);
}

static VOID ReplaceWithAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    ULONG fl = (ULONG)strlen(ReplaceFind), rl = (ULONG)strlen(Text), count = 0;
    if (!fl) return;
    for (ULONG i = 0; i + fl <= Len;) { if (MatchAt(i, ReplaceFind, fl, MatchCase)) { count++; i += fl; } else i++; }
    CHAR m[200];
    if (!count) {
        _snprintf(m, sizeof(m), "Cannot find \"%s\"", ReplaceFind);
        Message(m, MB_ICON_INFO);
        return;
    }
    ULONG newLen = Len - count * fl + count * rl;
    if (newLen > NP_MAX_BYTES) { ShDing(); return; }
    PCHAR nb = ExAllocatePoolWithTag(NonPagedPool, newLen + 4096, 'xtPN');
    if (!nb) return;
    BeginEdit(EDIT_NONE);
    ULONG n = 0;
    for (ULONG i = 0; i < Len;) {
        if (i + fl <= Len && MatchAt(i, ReplaceFind, fl, MatchCase)) { memcpy(nb + n, Text, rl); n += rl; i += fl; }
        else nb[n++] = Buf[i++];
    }
    nb[n] = 0;
    ExFreePool(Buf);
    Buf = nb;
    Cap = newLen + 4096;
    Len = n;
    Caret = Anchor = MIN(Caret, Len);
    FullRedraw = TRUE;
    Changed(TRUE);
    _snprintf(m, sizeof(m), "Replaced %u occurrence%s of \"%s\".", count, count == 1 ? "" : "s", ReplaceFind);
    Message(m, MB_ICON_INFO);
}

static VOID ReplaceFindAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Text || !*Text) return;
    strncpy(ReplaceFind, Text, sizeof(ReplaceFind) - 1);
    strncpy(FindText, Text, sizeof(FindText) - 1);
    MatchCase = Checked;
    ShInputBox(&NotepadWindow, "Replace", "Replace every match with:", "", "Replace All", NULL, FALSE, ReplaceWithAnswer, NULL);
}

static VOID ShowReplace(VOID)
{
    CHAR init[128];
    SelectionAsInitial(init, sizeof(init), FindText);
    ShInputBox(&NotepadWindow, "Replace", "Find what:", init, "Next", "Match case", MatchCase, ReplaceFindAnswer, NULL);
}

static VOID GoToAnswer(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    ULONG want = 0;
    for (PCSTR p = Text; *p; p++) {
        if (*p == ' ') continue;
        if (*p < '0' || *p > '9') { Message("Please type a line number.", MB_ICON_WARNING); return; }
        want = want * 10 + (*p - '0');
    }
    ULONG total = 1;
    for (ULONG i = 0; i < Len; i++) if (Buf[i] == '\n') total++;
    if (want < 1 || want > total) { Message("The line number is beyond the total number of lines", MB_ICON_INFO); return; }
    ULONG ln = 1, off = 0;
    while (ln < want && off < Len) { if (Buf[off] == '\n') ln++; off++; }
    MoveTo(off, FALSE, FALSE);
}

static VOID ShowGoTo(VOID)
{
    ULONG ln, col;
    CaretLineCol(&ln, &col);
    CHAR init[16];
    _snprintf(init, sizeof(init), "%u", ln);
    ShInputBox(&NotepadWindow, "Go To Line", "Line number:", init, "Go To", NULL, FALSE, GoToAnswer, NULL);
}

static VOID InsertTimeDate(VOID)
{
    TIME_FIELDS tf;
    HalQueryRealTimeClock(&tf);
    CHAR t[48];
    ULONG h12 = tf.Hour % 12 ? tf.Hour % 12 : 12;
    int n = _snprintf(t, sizeof(t), "%u:%02u %s %u/%u/%u", h12, tf.Minute, tf.Hour < 12 ? "AM" : "PM", tf.Month, tf.Day, tf.Year);
    InsertText(t, (ULONG)n, EDIT_NONE);
}

/* ================================================================ commands and menus */
/* the Print dialog's answer: the text goes to that printer, named after the file */
static VOID PrintChosen(PVOID Context, LONG Printer)
{
    UNREFERENCED_PARAMETER(Context);
    if (Printer < 0) return;
    CHAR name[200];
    strncpy(name, Title, sizeof(name) - 1);
    name[sizeof(name) - 1] = 0;
    PCHAR at = strstr(name, " - Notepad");
    if (at) *at = 0;
    if (name[0] == '*') memmove(name, name + 1, strlen(name));     /* the unsaved-changes mark */
    ShPrintText((ULONG)Printer, name, Buf ? Buf : "", Buf ? Len : 0);
}

static VOID Command(int Cmd)
{
    switch (Cmd) {
    case CMD_NEW: AskSaveThen(PA_NEW); break;
    case CMD_OPEN: AskSaveThen(PA_OPEN_DIALOG); break;
    case CMD_SAVE: Pending = PA_NONE; Save(FALSE); break;
    case CMD_SAVEAS: Pending = PA_NONE; SaveAs(FALSE); break;
    case CMD_PRINT: ShPrintDialog(&NotepadWindow, "Print", PrintChosen, NULL); break;
    case CMD_EXIT: ShRequestClose(&NotepadWindow); break;
    case CMD_UNDO: Undo(); break;
    case CMD_CUT: if (HasSel()) { CopySelection(); DeleteSelectionOr(FALSE); LastEdit = EDIT_NONE; } break;
    case CMD_COPY: CopySelection(); break;
    case CMD_PASTE: { ULONG n; PCSTR t = ShGetClipboardText(&n); if (t) InsertClean(t, n); break; }
    case CMD_DELETE: if (HasSel()) { DeleteSelectionOr(TRUE); LastEdit = EDIT_NONE; } break;
    case CMD_FIND: ShowFind(); break;
    case CMD_FINDNEXT: if (FindText[0]) FindNext(); else ShowFind(); break;
    case CMD_REPLACE: ShowReplace(); break;
    case CMD_GOTO: ShowGoTo(); break;
    case CMD_SELECTALL: Anchor = 0; Caret = Len; LastEdit = EDIT_NONE; Changed(FALSE); break;
    case CMD_TIMEDATE: InsertTimeDate(); break;
    case CMD_WORDWRAP: WordWrap = !WordWrap; LeftCol = 0; Relayout(); Changed(FALSE); break;
    case CMD_STATUSBAR: ShowStatus = !ShowStatus; Changed(FALSE); break;
    case CMD_ABOUT: {
        CHAR m[200];
        _snprintf(m, sizeof(m), "ApexOS 2003 Notepad\nVersion %u.%u, build %u\nA plain text editor for .txt files and more.", APEX_VERSION_MAJOR, APEX_VERSION_MINOR,
                  NtBuildNumber);
        Message(m, MB_ICON_INFO);
        break;
    }
    default: break;
    }
}

static VOID ShowMenu(PSHWINDOW w, int i)
{
    RECT c = ShClientRect(w), r = MenuItemRect(c, i);
    BOOLEAN sel = HasSel();
    ULONG clipLen;
    BOOLEAN clip = ShGetClipboardText(&clipLen) != NULL;
    switch (i) {
    case 0: {
        SH_MENU_ITEM m[] = {
            { "New\tCtrl+N", CMD_NEW }, { "Open...\tCtrl+O", CMD_OPEN }, { "Save\tCtrl+S", CMD_SAVE },
            { "Save As...\tCtrl+Shift+S", CMD_SAVEAS }, { NULL }, { "Print...\tCtrl+P", CMD_PRINT }, { NULL }, { "Exit", CMD_EXIT } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
        break;
    }
    case 1: {
        SH_MENU_ITEM m[] = {
            { "Undo\tCtrl+Z", CMD_UNDO, !CanUndo }, { NULL },
            { "Cut\tCtrl+X", CMD_CUT, !sel }, { "Copy\tCtrl+C", CMD_COPY, !sel }, { "Paste\tCtrl+V", CMD_PASTE, !clip },
            { "Delete\tDel", CMD_DELETE, !sel }, { NULL },
            { "Find...\tCtrl+F", CMD_FIND, !Len }, { "Find Next\tF3", CMD_FINDNEXT, !Len },
            { "Replace...\tCtrl+H", CMD_REPLACE, !Len }, { "Go To...\tCtrl+G", CMD_GOTO }, { NULL },
            { "Select All\tCtrl+A", CMD_SELECTALL }, { "Time/Date\tF5", CMD_TIMEDATE } };
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom);
        break;
    }
    case 2: { SH_MENU_ITEM m[] = { { "Word Wrap", CMD_WORDWRAP, FALSE, WordWrap } }; ShShowPopupMenu(w, m, 1, r.left, r.bottom); break; }
    case 3: { SH_MENU_ITEM m[] = { { "Status Bar", CMD_STATUSBAR, FALSE, ShowStatus } }; ShShowPopupMenu(w, m, 1, r.left, r.bottom); break; }
    default: { SH_MENU_ITEM m[] = { { "About Notepad", CMD_ABOUT } }; ShShowPopupMenu(w, m, 1, r.left, r.bottom); break; }
    }
}

static VOID MenuCommand(PSHWINDOW w, int Cmd) { UNREFERENCED_PARAMETER(w); Command(Cmd); }

static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    if (id != NP_EL_TEXT) return;
    BOOLEAN sel = HasSel();
    ULONG clipLen;
    BOOLEAN clip = ShGetClipboardText(&clipLen) != NULL;
    SH_MENU_ITEM m[] = {
        { "Undo", CMD_UNDO, !CanUndo }, { NULL },
        { "Cut", CMD_CUT, !sel }, { "Copy", CMD_COPY, !sel }, { "Paste", CMD_PASTE, !clip }, { "Delete", CMD_DELETE, !sel },
        { NULL }, { "Select All", CMD_SELECTALL } };
    ShShowPopupMenu(w, m, ARRAYSIZE(m), x, y);
}

/* ================================================================ painting */
static VOID PaintScrollBar(PSURFACE s, RECT r, BOOLEAN Vertical, LONG Pos, LONG Page, LONG Total)
{
    Cl99ScrollBar(s, r, Vertical, Pos, Page, Total);         /* Apex99: Windows 2000's */
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (c.right - c.left != LayoutWidth) { Relayout(); ClampScroll(); }
    BOOLEAN active = ShIsActive(w);

    /* menu bar */
    RECT bar = BarRect(c);
    Cl99MenuBar(s, (RECT){ bar.left, bar.top, bar.right, bar.bottom + 1 }, MenuNames, 5, w->Hot - NP_EL_MENU, w->Pressed - NP_EL_MENU, NULL);

    /* text */
    RECT t = TextRect(c), clip = s->Clip, tc;
    GdiFillRect(s, t, RGB(255, 255, 255));
    if (IntersectRect(&tc, &clip, &t)) {
        GdiSetClip(s, &tc);
        LONG vis = VisibleLines(c), cols = VisibleCols(c);
        ULONG s0 = SelStart(), s1 = SelEnd();
        ULONG selColor = active ? ShY2kHot : RGB(192, 192, 192);
        CHAR line[640];
        for (LONG k = 0; k <= vis && Top + k < (LONG)VlCount; k++) {
            ULONG v = (ULONG)(Top + k), a = Vl[v], e = LineEnd(v);
            LONG y = t.top + 2 + k * LineH, base = y + Ascent;
            if (y >= tc.bottom || y + LineH <= tc.top) continue;      /* not being repainted */
            /* expand tabs, keep only the visible columns */
            ULONG n = 0;
            LONG col = 0;
            for (ULONG i = a; i < e && col < LeftCol + cols + 1 && n < sizeof(line) - 8; i++) {
                UCHAR ch = (UCHAR)Buf[i];
                LONG wcol = CharCols(i, col);
                if (ch == '\t') { for (LONG q = 0; q < wcol; q++) { if (col + q >= LeftCol) line[n++] = ' '; } }
                else if (col >= LeftCol) line[n++] = ch < 32 ? ' ' : (CHAR)ch;
                col += wcol;
            }
            while (n && IsCont((UCHAR)line[0])) { memmove(line, line + 1, --n); }
            line[n] = 0;
            /* selection */
            BOOLEAN nlSel = e < Len && s0 <= e && s1 > e && Buf[e] == '\n';
            ULONG sa = MAX(s0, a), sb = MIN(s1, e);
            RECT selR = { 0, 0, 0, 0 };
            if (s0 < s1 && (sa < sb || nlSel) && sa <= e) {
                LONG c0 = ColOf(v, sa), c1 = ColOf(v, sb) + (nlSel ? 1 : 0);
                c0 = MAX(c0, LeftCol);
                if (c1 > c0) {
                    selR = (RECT){ ColX(t, c0), y, ColX(t, c1), y + LineH };
                    GdiFillRect(s, selR, selColor);
                }
            }
            FontDraw(s, Apxw.FontMono, t.left + PAD, base, line, RGB(0, 0, 0));
            RECT sc;
            if (!RectEmpty(&selR) && active && IntersectRect(&sc, &tc, &selR)) {
                GdiSetClip(s, &sc);
                FontDraw(s, Apxw.FontMono, t.left + PAD, base, line, RGB(255, 255, 255));
                GdiSetClip(s, &tc);
            }
        }
        /* caret */
        if (active && CaretOn && !HasSel() && !w->ModalChild) {
            ULONG v = LineOf(Caret);
            LONG k = (LONG)v - Top;
            if (k >= 0 && k <= vis) {
                LONG x = ColX(t, ColOf(v, Caret));
                GdiFillRect(s, MakeRect(x, t.top + 2 + k * LineH, 1, LineH), RGB(0, 0, 0));
            }
        }
        GdiSetClip(s, &clip);
    }

    /* scroll bars */
    PaintScrollBar(s, VScrollRect(c), TRUE, Top, VisibleLines(c), (LONG)VlCount);
    if (!WordWrap) {
        PaintScrollBar(s, HScrollRect(c), FALSE, LeftCol, VisibleCols(c), MaxCols + 1);
        GdiFillRect(s, MakeRect(c.right - SB, HScrollRect(c).top, SB, SB), ShY2kFace);
    }

    /* status bar: Windows 2000's, a sunken pane for the line and column */
    if (ShowStatus) {
        RECT st = { c.left, c.bottom - STATUS_H, c.right, c.bottom };
        ULONG ln, col;
        CaretLineCol(&ln, &col);
        CHAR b[48];
        _snprintf(b, sizeof(b), "   Ln %u, Col %u", ln, col);
        PCSTR parts[2] = { "", b };
        static const LONG widths[2] = { 0, 150 };
        Cl99StatusBar(s, st, parts, widths, 2);
    }
}

/* ================================================================ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < 5; i++) { RECT r = MenuItemRect(c, i); if (PtInRect(&r, x, y)) return NP_EL_MENU + i; }
    RECT r = TextRect(c);
    if (PtInRect(&r, x, y)) return NP_EL_TEXT;
    r = VScrollRect(c);
    if (PtInRect(&r, x, y)) return NP_EL_VSCROLL;
    r = HScrollRect(c);
    if (!WordWrap && PtInRect(&r, x, y)) return NP_EL_HSCROLL;
    return 0;
}

static ULONG OffsetAtPoint(LONG x, LONG y)
{
    RECT c = ShClientRect(&NotepadWindow), t = TextRect(c);
    LONG v = Top + (y - t.top - 2) / LineH;
    if (y < t.top + 2) v = Top - 1;
    v = CLAMP(v, 0, (LONG)VlCount - 1);
    LONG col = LeftCol + ((x - t.left - PAD) * 16 + Adv16 / 2) / Adv16;
    if (x < t.left + PAD) col = LeftCol - 1;
    return OffAtCol((ULONG)v, MAX(col, 0));
}

static VOID ScrollBarDrag(PSHWINDOW w, BOOLEAN Vertical, LONG x, LONG y, DRAG_PHASE Phase)
{
    RECT c = ShClientRect(w), r = Vertical ? VScrollRect(c) : HScrollRect(c);
    LONG page = Vertical ? VisibleLines(c) : VisibleCols(c);
    LONG total = Vertical ? (LONG)VlCount : MaxCols + 1;
    LONG *pos = Vertical ? &Top : &LeftCol;
    LONG p = Vertical ? y - r.top : x - r.left, len = Vertical ? r.bottom - r.top : r.right - r.left;
    LONG track = len - 2 * SB;
    LONG thumb = total > page ? MAX(16, track * page / total) : track;
    LONG at = SB + (track - thumb) * *pos / MAX(1, total - page);
    if (Phase == DRAG_BEGIN) {
        ScrollPart = 0;
        if (p < SB) *pos -= Vertical ? 1 : 4;
        else if (p >= len - SB) *pos += Vertical ? 1 : 4;
        else if (p < at) *pos -= page;
        else if (p >= at + thumb) *pos += page;
        else { ScrollPart = 1; ScrollGrab = p - at; }
    } else if (Phase == DRAG_MOVE && ScrollPart == 1) {
        LONG np = (p - ScrollGrab - SB) * MAX(1, total - page) / MAX(1, track - thumb);
        *pos = np;
    } else if (Phase == DRAG_END) ScrollPart = 0;
    ClampScroll();
    ShInvalidateWindow(w);
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    if (id == NP_EL_VSCROLL || id == NP_EL_HSCROLL) { ScrollBarDrag(w, id == NP_EL_VSCROLL, x, y, Phase); return; }
    if (id != NP_EL_TEXT) return;
    RECT c = ShClientRect(w), t = TextRect(c);
    if (Phase == DRAG_BEGIN) { MoveTo(OffsetAtPoint(x, y), FALSE, FALSE); return; }
    if (Phase == DRAG_MOVE) {
        if (y < t.top) Top--;
        else if (y >= t.bottom) Top++;
        ClampScroll();
        Caret = OffsetAtPoint(x, y);
        GoalCol = -1;
        Changed(FALSE);
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= NP_EL_MENU && id < NP_EL_MENU + 5) { ShowMenu(w, id - NP_EL_MENU); return; }
    if (id == NP_EL_TEXT && Dbl) {                       /* double-click selects a word */
        ULONG a = Caret, b = Caret;
        if (a < Len && IsWordChar((UCHAR)Buf[a])) {
            while (a && IsWordChar((UCHAR)Buf[a - 1])) a--;
            while (b < Len && IsWordChar((UCHAR)Buf[b])) b++;
        } else if (a < Len && Buf[a] != '\n') b = NextChar(a);
        Anchor = a;
        Caret = b;
        Changed(FALSE);
    }
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    UNREFERENCED_PARAMETER(w);
    BOOLEAN sh = k->Shift;
    if (k->Alt && !k->Ctrl && !k->E0) {                  /* Alt+F, Alt+E, ... opens a menu */
        static const USHORT codes[] = { 0x21, 0x12, 0x18, 0x2F, 0x23 };
        for (int i = 0; i < 5; i++) if (k->Code == codes[i]) { ShowMenu(w, i); return; }
        return;
    }
    if (k->Ctrl && !k->E0) {
        switch (k->Code) {
        case 0x31: Command(CMD_NEW); return;
        case 0x18: Command(CMD_OPEN); return;
        case 0x1F: Command(sh ? CMD_SAVEAS : CMD_SAVE); return;
        case 0x19: Command(CMD_PRINT); return;
        case 0x1E: Command(CMD_SELECTALL); return;
        case 0x2E: Command(CMD_COPY); return;
        case 0x2D: Command(CMD_CUT); return;
        case 0x2F: Command(CMD_PASTE); return;
        case 0x2C: Command(CMD_UNDO); return;
        case 0x21: Command(CMD_FIND); return;
        case 0x23: Command(CMD_REPLACE); return;
        case 0x22: Command(CMD_GOTO); return;
        default: break;
        }
    }
    if (!k->E0 && k->Code == 0x3D) { Command(CMD_FINDNEXT); return; }      /* F3 */
    if (!k->E0 && k->Code == 0x3F) { Command(CMD_TIMEDATE); return; }      /* F5 */
    if (k->E0) {
        RECT c = ShClientRect(&NotepadWindow);
        LONG page = VisibleLines(c);
        switch (k->Code) {
        case 0x4B:                                                          /* Left */
            if (HasSel() && !sh) MoveTo(SelStart(), FALSE, FALSE);
            else MoveTo(k->Ctrl ? WordLeft(Caret) : PrevChar(Caret), sh, FALSE);
            return;
        case 0x4D:                                                          /* Right */
            if (HasSel() && !sh) MoveTo(SelEnd(), FALSE, FALSE);
            else MoveTo(k->Ctrl ? WordRight(Caret) : NextChar(Caret), sh, FALSE);
            return;
        case 0x48: MoveVertical(-1, sh); return;
        case 0x50: MoveVertical(1, sh); return;
        case 0x49: Top -= page; MoveVertical(-page, sh); return;
        case 0x51: Top += page; MoveVertical(page, sh); return;
        case 0x47: MoveTo(k->Ctrl ? 0 : Vl[LineOf(Caret)], sh, FALSE); return;
        case 0x4F: MoveTo(k->Ctrl ? Len : LineEnd(LineOf(Caret)), sh, FALSE); return;
        case 0x53: if (sh && HasSel()) Command(CMD_CUT); else DeleteSelectionOr(TRUE); return;
        case 0x52: if (k->Ctrl) Command(CMD_COPY); else if (sh) Command(CMD_PASTE); return;
        case 0x1C: InsertText("\n", 1, EDIT_TYPE); return;
        default: return;
        }
    }
    if (k->Ctrl) return;
    if (k->Code == 0x0F) { InsertText("\t", 1, EDIT_TYPE); return; }
    if (k->Ch == '\b') { DeleteSelectionOr(FALSE); return; }
    if (k->Ch == '\n') { InsertText("\n", 1, EDIT_TYPE); return; }
    if (k->Ch >= 32 && k->Ch < 127) { CHAR ch = k->Ch; InsertText(&ch, 1, EDIT_TYPE); }
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    Top -= Delta / 40;
    ClampScroll();
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    if (now - LastBlink < 530 || w->Minimized || !ShIsActive(w)) return;
    LastBlink = now;
    CaretOn = !CaretOn;
    RECT c = ShClientRect(w), t = TextRect(c);
    ULONG v = LineOf(Caret);
    LONG k = (LONG)v - Top;
    if (k < 0 || k > VisibleLines(c)) return;
    LONG x = ColX(t, ColOf(v, Caret));
    ShInvalidate(MakeRect(x - 1, t.top + 2 + k * LineH, 3, LineH));
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Modified) { AskSaveThen(PA_CLOSE); return FALSE; }
    NewDocument();                       /* closing Notepad ends the "process": next time it starts empty */
    return TRUE;
}

VOID NotepadInitialize(VOID)
{
    PAPXFONT f = Apxw.FontMono ? Apxw.FontMono : Apxw.FontUi;
    Apxw.FontMono = f;
    Adv16 = MAX(16, FontMeasure(f, "MMMMMMMMMMMMMMMM"));
    LineH = f->LineHeight > 0 ? f->LineHeight : 16;
    Ascent = f->Ascent > 0 ? f->Ascent : 12;

    SHWINDOW *w = &NotepadWindow;
    w->Title = Title;
    w->Icon = ShIcons.Notepad;
    w->Rect = MakeRect(150, 70, 700, 520);
    w->MinW = 320;
    w->MinH = 200;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = MenuCommand;
    w->QueryClose = QueryClose;
    NewDocument();
}
