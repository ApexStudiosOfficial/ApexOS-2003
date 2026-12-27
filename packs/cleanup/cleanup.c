/*
 * cleanup.c - Desktop Cleanup Wizard (its own floppy): the desktop gets crowded, so the wizard lists its
 * shortcuts with the date each was last used, ticks the ones not used in 60 days, and moves the ticked
 * ones into an "Unused Desktop Shortcuts" folder on the desktop (nothing is deleted: open the folder
 * and drag one back). It can remind you every 60 days: at logon it looks, and if any shortcut hasn't
 * been used, a balloon offers to run it. Its settings: CLEANUP.INI in your folder.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

typedef struct { WCHAR Path[260]; CHAR Name[80]; LARGE_INTEGER Used; BOOLEAN Never, Tick; } ITEM;
#define MAX_ITEMS 200
static ITEM *Items;
static int NItems, Top, Moved;
static WCHAR Desk[260], Ini[260];
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, Big, LnkIcon;
static int Page;                        /* 0 welcome, 1 the shortcuts, 2 finish, 3 done */
static BOOLEAN Remind = TRUE;
#define DAY_100NS 864000000000LL
enum { EL_BACK = 20, EL_NEXT, EL_CANCEL, EL_LIST, EL_ALL, EL_NONE, EL_REMIND };

static LONGLONG Now(VOID) { LARGE_INTEGER t; KeQuerySystemTime(&t); return t.QuadPart; }
static BOOLEAN Cb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (NItems >= MAX_ITEMS || (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !PkExt(Path, L".lnk")) return TRUE;
    ITEM *it = &Items[NItems++];
    memset(it, 0, sizeof(*it));
    wcsncpy(it->Path, Path, 259);
    PkW2A(it->Name, sizeof(it->Name), Leaf);
    PCHAR dot = strrchr(it->Name, '.'); if (dot) *dot = 0;
    /* last used: when it was last opened (its access date), or never if that's when it was made */
    it->Never = d->LastAccessTime.QuadPart <= d->CreationTime.QuadPart + DAY_100NS;
    it->Used = it->Never ? d->CreationTime : d->LastAccessTime;
    it->Tick = Now() - it->Used.QuadPart > 60 * DAY_100NS;
    return TRUE;
}
static VOID Scan(VOID)
{
    NItems = 0; Top = 0;
    PkListDir(Desk, Cb, NULL);
    for (int i = 1; i < NItems; i++) for (int j = i; j > 0 && _stricmp(Items[j].Name, Items[j - 1].Name) < 0; j--) { ITEM t = Items[j]; Items[j] = Items[j - 1]; Items[j - 1] = t; }
}
static int Ticked(VOID) { int n = 0; for (int i = 0; i < NItems; i++) n += Items[i].Tick; return n; }
static VOID MoveThem(VOID)
{
    WCHAR dir[300];
    _snwprintf(dir, ARRAYSIZE(dir), L"%s\\Unused Desktop Shortcuts", Desk);
    PkMakeFolders(dir);
    Moved = 0;
    for (int i = 0; i < NItems; i++) {
        if (!Items[i].Tick) continue;
        WCHAR to[400];
        _snwprintf(to, ARRAYSIZE(to), L"%s\\%s", dir, ShLeafName(Items[i].Path));
        PVOID data; ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(Items[i].Path, &data, &n))) {
            if (NT_SUCCESS(IoWriteWholeFile(to, data, n))) { ZwDeleteFile(Items[i].Path); Moved++; }
            ExFreePool(data);
        }
    }
    LARGE_INTEGER t; KeQuerySystemTime(&t);
    CHAR v[32]; _snprintf(v, sizeof(v), "%I64d", t.QuadPart / DAY_100NS);
    PkIniSet(Ini, "LastRun", v);
    ShFilesChanged();
}

/* ------------------------------------------------------------ the wizard */
static RECT ListR(RECT c) { return MakeRect(c.left + 30, c.top + 110, c.right - c.left - 60, c.bottom - c.top - 200); }
static LONG Head(PSURFACE s, RECT c, PCSTR Title, PCSTR Sub)
{
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 58), PK_WHITE);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, Title, PK_BLACK);
    FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, Sub, PK_BLACK);
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.right - 56, c.top + 5, 48, 48), 255);
    GdiFillRect(s, MakeRect(c.left, c.top + 58, c.right - c.left, 1), PK_SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + 59, c.right - c.left, 1), PK_WHITE);
    return c.top + 76;
}
static VOID Date(PCHAR Out, ULONG Size, LARGE_INTEGER t)
{
    TIME_FIELDS f; RtlTimeToTimeFields(&t, &f);
    _snprintf(Out, Size, "%u/%u/%u", f.Month, f.Day, f.Year);
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    if (Page == 0 || Page >= 2) {
        RECT side = MakeRect(c.left, c.top, 164, c.bottom - c.top - 48);
        GdiGradientRect(s, side, RGB(86, 140, 230), RGB(18, 60, 170));
        if (Big) GdiDrawImageScaled(s, Big, MakeRect(c.left + 34, c.top + 36, 96, 96), 255);
        GdiFillRect(s, MakeRect(c.left + 164, c.top, c.right - c.left - 164, c.bottom - c.top - 48), PK_WHITE);
        LONG x = c.left + 184;
        if (Page == 0) {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 44, "Welcome to the Desktop", PK_BLACK);
            FontDraw(s, Apxw.FontDisplay, x, c.top + 72, "Cleanup Wizard", PK_BLACK);
            PkWrap(s, Apxw.FontUi, x, c.top + 96, c.right - x - 20,
                   "This wizard helps you clean up your desktop by moving shortcuts you don't use into a desktop folder called Unused Desktop Shortcuts.\n\n"
                   "The shortcuts are moved, not deleted: you can open the folder and drag them back at any time.\n\nTo continue, click Next.", PK_BLACK);
            PkCheck(s, x, c.bottom - 82, "Remind me every 60 days", Remind, TRUE);
        } else if (Page == 2) {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 44, "Completing the Desktop", PK_BLACK);
            FontDraw(s, Apxw.FontDisplay, x, c.top + 72, "Cleanup Wizard", PK_BLACK);
            int n = Ticked();
            CHAR m[160];
            _snprintf(m, sizeof(m), n == 1 ? "This shortcut will be moved to the Unused Desktop Shortcuts folder:" : n ? "These %d shortcuts will be moved to the Unused Desktop Shortcuts folder:" : "No shortcuts will be moved.", n);
            LONG y = PkWrap(s, Apxw.FontUi, x, c.top + 96, c.right - x - 20, m, PK_BLACK) + 6;
            for (int i = 0, k = 0; i < NItems && y < c.bottom - 80; i++) if (Items[i].Tick) {
                if (k++ == 10) { FontDraw(s, Apxw.FontUi, x + 10, y + 13, "...", PK_BLACK); break; }
                if (LnkIcon) GdiDrawImageScaled(s, LnkIcon, MakeRect(x + 10, y, 16, 16), 255);
                FontDrawFit(s, Apxw.FontUi, x + 32, y + 13, Items[i].Name, PK_BLACK, c.right - x - 60);
                y += 18;
            }
            FontDraw(s, Apxw.FontUi, x, c.bottom - 70, "To move them and close the wizard, click Finish.", PK_BLACK);
        } else {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 44, "Your desktop is tidier", PK_BLACK);
            CHAR m[200];
            _snprintf(m, sizeof(m), Moved == 1 ? "1 shortcut was moved to Unused Desktop Shortcuts on your desktop." : "%d shortcuts were moved to Unused Desktop Shortcuts on your desktop.", Moved);
            PkWrap(s, Apxw.FontUi, x, c.top + 70, c.right - x - 20, m, PK_BLACK);
        }
    } else {
        LONG y = Head(s, c, "Shortcuts", "Choose the shortcuts you want to move to the Unused Desktop Shortcuts folder.");
        PkWrap(s, Apxw.FontUi, c.left + 30, y, c.right - c.left - 60, "Shortcuts not used in the last 60 days are ticked. To keep one on your desktop, clear its box.", PK_BLACK);
        RECT l = ListR(c), keep = s->Clip, cl, in = InflateRectR(l, -2);
        Cl99Sunken(s, l, PK_WHITE);
        IntersectRect(&cl, &in, &keep);
        GdiSetClip(s, &cl);
        RECT h = MakeRect(in.left, in.top, in.right - in.left, 20);
        Cl99Raised(s, h); GdiFillRect(s, InflateRectR(h, -2), PK_FACE);
        FontDraw(s, Apxw.FontUi, h.left + 6, h.top + 14, "Shortcut", PK_BLACK);
        FontDraw(s, Apxw.FontUi, h.right - 140, h.top + 14, "Date last used", PK_BLACK);
        for (int i = Top; i < NItems; i++) {
            LONG ry = in.top + 22 + (i - Top) * 20;
            if (ry > in.bottom) break;
            PkCheck(s, in.left + 6, ry + 2, "", Items[i].Tick, TRUE);
            if (LnkIcon) GdiDrawImageScaled(s, LnkIcon, MakeRect(in.left + 26, ry + 2, 16, 16), 255);
            FontDrawFit(s, Apxw.FontUi, in.left + 48, ry + 15, Items[i].Name, PK_BLACK, in.right - in.left - 200);
            CHAR d[32]; if (Items[i].Never) strcpy(d, "Never"); else Date(d, sizeof(d), Items[i].Used);
            FontDraw(s, Apxw.FontUi, h.right - 140, ry + 15, d, PK_BLACK);
        }
        if (!NItems) PkWrap(s, Apxw.FontUi, in.left + 10, in.top + 30, in.right - in.left - 20, "There are no shortcuts on your desktop.", PK_SHADOW);
        GdiSetClip(s, &keep);
        PkButton(w, s, MakeRect(l.left, l.bottom + 8, 90, 24), EL_ALL, "Select All", FALSE, NItems > 0);
        PkButton(w, s, MakeRect(l.left + 96, l.bottom + 8, 90, 24), EL_NONE, "Clear All", FALSE, NItems > 0);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), PK_SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.bottom - 47, c.right - c.left, 1), PK_WHITE);
    if (Page < 3) {
        PkButton(w, s, MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK, "< Back", FALSE, Page > 0);
        PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT, Page == 2 ? "Finish" : "Next >", TRUE, TRUE);
        PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, "Cancel", FALSE, TRUE);
    } else PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, "Close", TRUE, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (Page < 3) {
        r = MakeRect(c.right - 270, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_BACK;
        r = MakeRect(c.right - 186, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_NEXT;
    }
    r = MakeRect(c.right - 92, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_CANCEL;
    if (Page == 0) { r = PkCheck(NULL, c.left + 184, c.bottom - 82, "Remind me every 60 days", 0, 1); if (PtInRect(&r, x, y)) return EL_REMIND; }
    if (Page == 1) {
        RECT l = ListR(c);
        if (PtInRect(&l, x, y)) return EL_LIST;
        r = MakeRect(l.left, l.bottom + 8, 90, 24); if (PtInRect(&r, x, y)) return EL_ALL;
        r = MakeRect(l.left + 96, l.bottom + 8, 90, 24); if (PtInRect(&r, x, y)) return EL_NONE;
    }
    return 0;
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    switch (id) {
    case EL_CANCEL: ShCloseWindow(w); return;
    case EL_BACK: if (Page > 0) Page--; break;
    case EL_NEXT: if (Page == 0) { PkIniSetInt(Ini, "Remind", Remind); Scan(); Page = 1; } else if (Page == 1) Page = 2; else if (Page == 2) { MoveThem(); Page = 3; } break;
    case EL_REMIND: Remind = !Remind; break;
    case EL_ALL: case EL_NONE: for (int i = 0; i < NItems; i++) Items[i].Tick = id == EL_ALL; break;
    case EL_LIST: { RECT l = ListR(c); int i = Top + (int)(y - l.top - 24) / 20; if (y > l.top + 22 && i >= 0 && i < NItems) Items[i].Tick = !Items[i].Tick; break; }
    }
    ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { RECT l = ListR(ShClientRect(w)); int rows = (l.bottom - l.top - 26) / 20; Top = CLAMP(Top - d * 3, 0, MAX(0, NItems - rows)); ShInvalidateWindow(w); }
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ch == '\n') Click(w, Page == 3 ? EL_CANCEL : EL_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01) ShCloseWindow(w);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Items = ExAllocatePoolZero(NonPagedPool, sizeof(ITEM) * MAX_ITEMS, 'lCpA');
        if (!Items) return STATUS_NO_MEMORY;
        Icon = PkIcon(Args, L"CLEANUP.AIM"); Icon16 = PkIcon(Args, L"CLEANU16.AIM"); Big = PkIcon(Args, L"CLEANBIG.AIM"); LnkIcon = PkIcon(Args, L"LNK16.AIM");
        if (!Big) Big = Icon;
        ShGetUserFolder(L"Desktop", Desk, ARRAYSIZE(Desk), TRUE);
        PkIniPath(Ini, ARRAYSIZE(Ini), L"CLEANUP.INI");
        Remind = PkIniInt(Ini, "Remind", 1);
    }
    /* at logon: every 60 days, if any shortcut hasn't been used, a balloon */
    if (Args->Document && !_wcsicmp(Args->Document, L"/startup")) {
        if (!Remind) return STATUS_SUCCESS;
        LONGLONG today = Now() / DAY_100NS;
        CHAR v[32] = "";
        PkIniGet(Ini, "LastRun", v, sizeof(v));
        LONGLONG last = 0; for (PCSTR q = v; *q >= '0' && *q <= '9'; q++) last = last * 10 + (*q - '0');
        if (!last) { _snprintf(v, sizeof(v), "%I64d", today); PkIniSet(Ini, "LastRun", v); return STATUS_SUCCESS; }
        if (today - last < 60) return STATUS_SUCCESS;
        Scan();
        _snprintf(v, sizeof(v), "%I64d", today); PkIniSet(Ini, "LastRun", v);
        if (Ticked()) ShNotifyAction("Unused desktop icons", "There are unused icons on your desktop. Click here to run the Desktop Cleanup Wizard.", "cleanup.exe");
        return STATUS_SUCCESS;
    }
    if (Args->FirstRun) {
        Win.Title = "Desktop Cleanup Wizard"; Win.Icon = Icon16;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Wheel = Wheel; Win.Key = Key;
        Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 520) / 2, wa.top + (wa.bottom - wa.top - 400) / 2, 520, 400);
        ShRegisterWindow(&Win);
    }
    Page = 0;
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
