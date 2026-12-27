/*
 * pk.c - ApexOS 2003's packs' programs' shared parts (pk.h).
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

/* ------------------------------------------------------------ the menu bar and the status bar */
RECT PkMenuRect(RECT c, PCSTR const *Names, int i)
{
    LONG x = c.left + 2;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, Names[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, Names[i]) + 14, PK_MENU_H - 2);
}

VOID PkPaintMenu(PSHWINDOW w, PSURFACE s, RECT c, PCSTR const *Names, int Count)
{
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, PK_MENU_H), PK_FACE);
    for (int i = 0; i < Count; i++) {
        RECT m = PkMenuRect(c, Names, i);
        if (w->Pressed == PK_MENU + i) Cl99Edge(s, m, PK_SHADOW, PK_WHITE);
        else if (w->Hot == PK_MENU + i) Cl99Edge(s, m, PK_WHITE, PK_SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 13, Names[i], PK_BLACK);
        CHAR f[2] = { Names[i][0], 0 };
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 15, FontMeasure(Apxw.FontUi, f), 1), PK_BLACK);
    }
    GdiFillRect(s, MakeRect(c.left, c.top + PK_MENU_H - 2, c.right - c.left, 1), PK_SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + PK_MENU_H - 1, c.right - c.left, 1), PK_WHITE);
}

int PkHitMenu(RECT c, PCSTR const *Names, int Count, LONG x, LONG y)
{
    for (int i = 0; i < Count; i++) { RECT r = PkMenuRect(c, Names, i); if (PtInRect(&r, x, y)) return PK_MENU + i; }
    return 0;
}

VOID PkOpenMenu(PSHWINDOW w, PCSTR const *Names, int i, const SH_MENU_ITEM *Items, ULONG Count)
{
    RECT r = PkMenuRect(ShClientRect(w), Names, i);
    ShShowPopupMenu(w, Items, Count, r.left, r.bottom + 1);
}

VOID PkPaintStatus(PSURFACE s, RECT c, PCSTR const *Parts, const LONG *Widths, int Count)
{
    RECT sb = MakeRect(c.left, c.bottom - PK_STATUS_H, c.right - c.left, PK_STATUS_H);
    GdiFillRect(s, sb, PK_FACE);
    LONG x = sb.left + 2;
    for (int i = 0; i < Count; i++) {
        LONG wdt = Widths[i] < 0 || i == Count - 1 ? sb.right - 2 - x : Widths[i];
        if (wdt < 8) break;
        RECT p = MakeRect(x, sb.top + 3, wdt, PK_STATUS_H - 5);
        Cl99Edge(s, p, PK_SHADOW, PK_WHITE);
        if (Parts[i]) FontDrawFit(s, Apxw.FontUi, p.left + 5, p.top + 13, Parts[i], PK_BLACK, p.right - p.left - 10);
        x += wdt + 2;
    }
}

RECT PkBody(RECT c, BOOLEAN Menu, BOOLEAN Status)
{
    return (RECT){ c.left, c.top + (Menu ? PK_MENU_H : 0), c.right, c.bottom - (Status ? PK_STATUS_H : 0) };
}

VOID PkFace(PSURFACE s, RECT r) { GdiFillRect(s, r, PK_FACE); }

VOID PkButton(PSHWINDOW w, PSURFACE s, RECT r, int Id, PCSTR Text, BOOLEAN Default, BOOLEAN Enabled)
{
    Cl99Button(s, r, Text, Enabled && w->Pressed == Id && w->Hot == Id, Default, Enabled);
}

VOID PkTool(PSHWINDOW w, PSURFACE s, RECT r, int Id, PCSTR Text, PAPXIMAGE Icon, BOOLEAN Down)
{
    Cl99ToolButton(s, r, w->Hot == Id, Down || (w->Pressed == Id && w->Hot == Id));
    LONG off = (Down || (w->Pressed == Id && w->Hot == Id)) ? 1 : 0;
    if (Icon && Text) {
        GdiDrawImageScaled(s, Icon, MakeRect(r.left + (r.right - r.left - 16) / 2 + off, r.top + 4 + off, 16, 16), 255);
        PkCentered(s, Apxw.FontSmall, MakeRect(r.left + off, r.top + 20 + off, r.right - r.left, r.bottom - r.top - 22), Text, PK_BLACK);
    } else if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(r.left + (r.right - r.left - 16) / 2 + off, r.top + (r.bottom - r.top - 16) / 2 + off, 16, 16), 255);
    else if (Text) PkCentered(s, Apxw.FontUi, MakeRect(r.left + off, r.top + off, r.right - r.left, r.bottom - r.top), Text, PK_BLACK);
}

VOID PkLabel(PSURFACE s, LONG x, LONG y, PCSTR Text) { FontDraw(s, Apxw.FontUi, x, y + 13, Text, PK_BLACK); }

LONG PkWrap(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG Width, PCSTR Text, ULONG Color)
{
    CHAR line[300];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0;
        PCSTR lastP = NULL;
        ULONG lastN = 0;
        while (*p && *p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastN = n - 1; lastP = p; }
            if (FontMeasure(f, line) > Width && lastP) { n = lastN; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        if (s) FontDraw(s, f, x, y + f->Ascent, line, Color);
        y += f->LineHeight + 1;
        if (*p == ' ' || *p == '\n') p++;
    }
    return y;
}

VOID PkCentered(PSURFACE s, PAPXFONT f, RECT r, PCSTR Text, ULONG Color)
{
    LONG tw = FontMeasure(f, Text);
    FontDraw(s, f, r.left + (r.right - r.left - tw) / 2, r.top + (r.bottom - r.top) / 2 + f->Ascent / 2 - 1, Text, Color);
}

VOID PkProgress(PSURFACE s, RECT r, ULONG Done, ULONG Total)
{
    Cl99Sunken(s, r, PK_WHITE);
    if (!Total) return;
    while (Total > 0x10000) { Total >>= 1; Done >>= 1; }
    if (!Total) return;
    LONG inner = r.right - r.left - 4, n = (LONG)((ULONG)inner * MIN(Done, Total) / Total);
    for (LONG x = 0; x + 7 <= n; x += 9) GdiFillRect(s, MakeRect(r.left + 2 + x, r.top + 2, 7, r.bottom - r.top - 4), PK_NAVY);
}

RECT PkRadio(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN On, BOOLEAN Enabled)
{
    RECT r = MakeRect(x, y, 18 + FontMeasure(Apxw.FontUi, Text) + 4, 16);
    if (!s) return r;
    GdiRoundRect(s, MakeRect(x, y + 1, 12, 12), 6, PK_SHADOW, PK_WHITE);
    GdiRoundRect(s, MakeRect(x + 1, y + 2, 10, 10), 5, PK_DARK, PK_FACE);
    GdiRoundRect(s, MakeRect(x + 2, y + 3, 8, 8), 4, PK_WHITE, PK_WHITE);
    if (On) GdiRoundRect(s, MakeRect(x + 4, y + 5, 4, 4), 2, PK_BLACK, PK_BLACK);
    if (Enabled) FontDraw(s, Apxw.FontUi, x + 18, y + 12, Text, PK_BLACK); else Cl99TextDim(s, x + 18, y + 12, Text);
    return r;
}
RECT PkCheck(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN On, BOOLEAN Enabled) { return Cl99CheckLabel(s, x, y, Text, On, Enabled); }
VOID PkList(PSHWINDOW w, PSURFACE s, RECT r, PCSTR const *Items, int Count, int Top, int Sel, PAPXIMAGE Icon)
{
    UNREFERENCED_PARAMETER(w);
    Cl99Sunken(s, r, PK_WHITE);
    RECT in = InflateRectR(r, -2), clip = s->Clip, cl;
    IntersectRect(&cl, &in, &clip);
    GdiSetClip(s, &cl);
    for (int i = Top; i < Count; i++) {
        LONG y = in.top + (i - Top) * 18;
        if (y >= in.bottom) break;
        if (i == Sel) GdiFillRect(s, MakeRect(in.left, y, in.right - in.left, 18), PK_NAVY);
        LONG x = in.left + 4;
        if (Icon) { GdiDrawImageScaled(s, Icon, MakeRect(x, y + 1, 16, 16), 255); x += 20; }
        FontDrawFit(s, Apxw.FontUi, x, y + 13, Items[i], i == Sel ? PK_WHITE : PK_BLACK, in.right - x - 4);
    }
    GdiSetClip(s, &clip);
}
int PkListHit(RECT r, LONG y, int Top, int Count) { int i = Top + (int)(y - r.top - 2) / 18; return i >= 0 && i < Count ? i : -1; }

/* ------------------------------------------------------------ edit boxes */
VOID PkField(PSURFACE s, PK_FIELD *f, BOOLEAN Focus)
{
    Cl99Sunken(s, f->R, PK_WHITE);
    ShEditPaintBare(s, InflateRectR(f->R, -2), &f->E, Focus, Focus && PkCaret());
}
BOOLEAN PkFieldKey(PK_FIELD *f, PKEY_EVENT k) { return ShEditKey(&f->E, k); }
VOID PkFieldClick(PK_FIELD *f, LONG x) { ShEditClick(&f->E, InflateRectR(f->R, -2), x); }
BOOLEAN PkCaret(VOID) { return ((ULONG)KeQueryTickCount() / 530) % 2 == 0; }

/* ------------------------------------------------------------ message boxes and dialogs */
VOID PkInfo(PSHWINDOW w, PCSTR Title, PCSTR Text)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(w, Title, Text, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}
VOID PkError(PSHWINDOW w, PCSTR Title, PCSTR Text)
{
    static PCSTR const ok[] = { "OK" };
    ShMessageBox(w, Title, Text, MB_ICON_ERROR, ok, 1, 0, 0, NULL, NULL);
}
VOID PkAsk(PSHWINDOW w, PCSTR Title, PCSTR Text, PCSTR const *Buttons, int Count, SH_MSGBOX_CALLBACK Cb, PVOID Ctx)
{
    ShMessageBox(w, Title, Text, MB_ICON_QUESTION, Buttons, Count, 0, Count - 1, Cb, Ctx);
}
VOID PkAbout(PSHWINDOW w, PCSTR Name, PCSTR Version, PCSTR Text)
{
    static CHAR t[600];
    _snprintf(t, sizeof(t), "%s\nVersion %s, for ApexOS 2003\n\n%s\n\nCopyright (C) 2003 ApexSoft. All rights reserved.", Name, Version, Text ? Text : "");
    PkInfo(w, "About", t);
}
VOID PkDialog(PSHWINDOW d, PSHWINDOW Owner, PCSTR Title, LONG ClientW, LONG ClientH)
{
    RECT o = Owner && Owner->Open ? Owner->Rect : ShWorkArea();
    LONG W = ClientW + 2 * FRAME, H = ClientH + TITLE_H + FRAME;
    RECT wa = ShWorkArea();
    LONG x = CLAMP(o.left + (o.right - o.left - W) / 2, wa.left, MAX(wa.left, wa.right - W));
    LONG y = CLAMP(o.top + (o.bottom - o.top - H) / 2, wa.top, MAX(wa.top, wa.bottom - H));
    d->Title = Title;
    d->Rect = MakeRect(x, y, W, H);
    d->Dialog = TRUE;
    d->FixedSize = TRUE;
    d->Owner = Owner;
    if (Owner) Owner->ModalChild = d;
    if (!d->Icon && Owner) d->Icon = Owner->Icon;
    ShOpenWindow(d);
    ShBringToFront(d);
}

/* ------------------------------------------------------------ files */
BOOLEAN PkExists(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}
BOOLEAN PkIsFolder(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, FILE_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}
VOID PkMakeFolders(PCWSTR Path)
{
    WCHAR p[260];
    wcsncpy(p, Path, 259);
    p[259] = 0;
    for (PWCHAR c = p + 3;; c++) {
        BOOLEAN end = !*c;
        if (*c != '\\' && !end) continue;
        WCHAR save = *c;
        *c = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, p, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        *c = save;
        if (end) break;
    }
}
PCHAR PkReadText(PCWSTR Path, PULONG Len)
{
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) return NULL;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'kPpA');
    if (t) { memcpy(t, data, size); t[size] = 0; if (Len) *Len = size; }
    ExFreePool(data);
    return t;
}
VOID PkListDir(PCWSTR Dir, PK_DIR_CB Cb, PVOID Ctx)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'kPpA');
    BOOLEAN restart = TRUE, go = TRUE;
    ULONG got;
    while (go && buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR leaf[130], path[300];
            ULONG n = MIN(d->FileNameLength / 2, 129u);
            memcpy(leaf, d->FileName, n * 2);
            leaf[n] = 0;
            if (!(leaf[0] == '.' && (!leaf[1] || (leaf[1] == '.' && !leaf[2])))) {
                ShJoinPath(path, ARRAYSIZE(path), Dir, leaf);
                if (!Cb(Ctx, path, leaf, d)) { go = FALSE; break; }
            }
            if (!d->NextEntryOffset) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}
VOID PkW2A(PCHAR Out, ULONG Size, PCWSTR In) { ShUtf16ToUtf8(Out, Size, In, (ULONG)wcslen(In)); }
VOID PkA2W(PWCHAR Out, ULONG Chars, PCSTR In) { RtlAnsiToUnicode(Out, Chars, In); }
BOOLEAN PkExt(PCWSTR Name, PCWSTR Ext)
{
    PCWSTR d = wcsrchr(Name, L'.');
    return d && !_wcsicmp(d, Ext);
}
PAPXIMAGE PkIcon(PAPEX_PROGRAM_ARGS Args, PCWSTR Name)
{
    WCHAR p[260];
    ShJoinPath(p, ARRAYSIZE(p), Args->Folder, Name);
    PAPXIMAGE i = ShLoadImageFile(p);
    if (i) return i;
    _snwprintf(p, ARRAYSIZE(p), L"%s\\ICONS\\%s", Args->Folder, Name);
    return ShLoadImageFile(p);
}

/* ------------------------------------------------------------ settings */
VOID PkIniPath(PWCHAR Out, ULONG Chars, PCWSTR Name)
{
    WCHAR dir[260];
    if (Name[1] == L':') { wcsncpy(Out, Name, Chars - 1); Out[Chars - 1] = 0; return; }
    if (!ShGetUserFolder(NULL, dir, ARRAYSIZE(dir), TRUE)) wcscpy(dir, L"C:\\");
    ShJoinPath(Out, Chars, dir, Name);
}
BOOLEAN PkIniGet(PCWSTR Path, PCSTR Key, PCHAR Out, ULONG Size)
{
    PCHAR t = PkReadText(Path, NULL);
    ULONG kl = (ULONG)strlen(Key);
    BOOLEAN found = FALSE;
    if (!t) return FALSE;
    for (PCHAR l = t; *l && !found; ) {
        PCHAR e = l;
        while (*e && *e != '\n') e++;
        if (!_strnicmp(l, Key, kl) && l[kl] == '=') {
            ULONG n = (ULONG)(e - l - kl - 1);
            while (n && (l[kl + n] == '\r')) n--;
            n = MIN(n, Size - 1);
            memcpy(Out, l + kl + 1, n);
            Out[n] = 0;
            found = TRUE;
        }
        l = *e ? e + 1 : e;
    }
    ExFreePool(t);
    return found;
}
int PkIniInt(PCWSTR Path, PCSTR Key, int Default)
{
    CHAR v[24];
    if (!PkIniGet(Path, Key, v, sizeof(v))) return Default;
    int n = 0, neg = v[0] == '-';
    for (PCHAR p = v + neg; *p >= '0' && *p <= '9'; p++) n = n * 10 + (*p - '0');
    return neg ? -n : n;
}
VOID PkIniSet(PCWSTR Path, PCSTR Key, PCSTR Value)
{
    ULONG len = 0, kl = (ULONG)strlen(Key);
    PCHAR t = PkReadText(Path, &len);
    ULONG cap = len + kl + (Value ? (ULONG)strlen(Value) : 0) + 8;
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, cap, 'kPpA');
    ULONG n = 0;
    BOOLEAN done = FALSE;
    if (!o) { if (t) ExFreePool(t); return; }
    for (PCHAR l = t; l && *l; ) {
        PCHAR e = l;
        while (*e && *e != '\n') e++;
        ULONG ll = (ULONG)(e - l);
        if (!_strnicmp(l, Key, kl) && l[kl] == '=') {
            if (Value && !done) n += (ULONG)_snprintf(o + n, cap - n, "%s=%s\r\n", Key, Value);
            done = TRUE;
        } else if (ll) { memcpy(o + n, l, ll); n += ll; if (o[n - 1] != '\r') o[n++] = '\r'; o[n++] = '\n'; }
        l = *e ? e + 1 : e;
    }
    if (!done && Value) n += (ULONG)_snprintf(o + n, cap - n, "%s=%s\r\n", Key, Value);
    IoWriteWholeFile(Path, o, n);
    ExFreePool(o);
    if (t) ExFreePool(t);
}
VOID PkIniSetInt(PCWSTR Path, PCSTR Key, int Value) { CHAR v[16]; _snprintf(v, sizeof(v), "%d", Value); PkIniSet(Path, Key, v); }

/* ------------------------------------------------------------ chance, and the time */
static ULONG Seed = 1;
VOID PkSeed(ULONG Extra) { Seed = (ULONG)KeQueryTickCount() * 2654435761u ^ Extra ^ 0x9E3779B9; if (!Seed) Seed = 1; }
ULONG PkRand(ULONG n) { Seed = Seed * 1103515245u + 12345u; return n ? ((Seed >> 16) & 0x7FFF) % n : 0; }
VOID PkNow(TIME_FIELDS *t)
{
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    RtlTimeToTimeFields(&now, t);
}
