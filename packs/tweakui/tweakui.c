/*
 * tweakui.c - Tweak UI (in Apex PowerToys): the settings ApexOS 2003 keeps but doesn't show you, on one
 * page each - like XP's Tweak UI, a tree on the left and the page on the right. Mouse (speed, precision,
 * double-click speed, swapped buttons, with a test area), Keyboard (repeat delay and rate, caret
 * blink), General (window animations, the full path in Explorer's title bar), Explorer (hidden and
 * protected files), Taskbar and Desktops (what the taskbar and Alt+Tab show), Repair (rebuild the
 * icons, open the settings file). Apply saves them with the rest of your settings.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

static PCSTR const Pages[] = { "About", "General", "Mouse", "Keyboard", "Explorer", "Taskbar", "Repair" };
#define NPAGES 7
static int Page;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, Folder16;
/* the settings being changed (applied on OK or Apply) */
static LONG PSpeed, DblMs; static BOOLEAN Prec, Swap, Anim, FullPath, Hidden, Super, TbAll, AltAll; static ULONG RepDelay, RepRate, Blink;
static BOOLEAN Dirty;
static ULONGLONG LastClick; static BOOLEAN TestOpen;
enum { EL_TREE = 20, EL_OK = 40, EL_CANCEL, EL_APPLY, EL_OPT = 50, EL_SLIDE = 80, EL_TEST = 90, EL_BTN = 100 };

static VOID Load(VOID)
{
    PSpeed = ShPointerSpeed; DblMs = (LONG)ShDoubleClickMs; Prec = ShPointerPrecision; Swap = ShSwapButtons;
    Anim = ShAnimations; FullPath = ShFullPathTitle; Hidden = ShShowHiddenFiles; Super = ShShowSuperHidden;
    TbAll = ShTaskbarAllDesks; AltAll = ShAltTabAllDesks;
    RepDelay = ShKeyRepeatDelay; RepRate = ShKeyRepeatRate; Blink = ShCaretBlink;
    Dirty = FALSE;
}
static VOID Apply(VOID)
{
    ShPointerSpeed = PSpeed; ShDoubleClickMs = (ULONG)DblMs; ShPointerPrecision = Prec; ShSwapButtons = Swap;
    ShAnimations = Anim; ShFullPathTitle = FullPath; ShShowHiddenFiles = Hidden; ShShowSuperHidden = Super;
    ShTaskbarAllDesks = TbAll; ShAltTabAllDesks = AltAll;
    ShKeyRepeatDelay = RepDelay; ShKeyRepeatRate = RepRate; ShCaretBlink = Blink;
    ShSaveSettings();
    ShFilesChanged();
    ShInvalidate(MakeRect(0, 0, 4000, 4000));
    Dirty = FALSE;
}

/* a page's items: check boxes and sliders, laid out top to bottom */
typedef struct { int Kind; PCSTR Text; PVOID Var; LONG Min, Max; PCSTR Lo, Hi; } ITEM;   /* Kind 0 a check box (BOOLEAN), 1 a slider (LONG), 2 a slider (ULONG), 3 a button */
static int Items(int p, ITEM *o)
{
    int n = 0;
    switch (p) {
    case 1: o[n++] = (ITEM){ 0, "Enable window animation (opening, closing, minimizing)", &Anim };
            o[n++] = (ITEM){ 0, "Show the full path in Explorer's title bar", &FullPath }; break;
    case 2: o[n++] = (ITEM){ 1, "Pointer speed", &PSpeed, 1, 20, "Slow", "Fast" };
            o[n++] = (ITEM){ 0, "Enhance pointer precision", &Prec };
            o[n++] = (ITEM){ 1, "Double-click speed", &DblMs, 200, 900, "Fast", "Slow" };
            o[n++] = (ITEM){ 0, "Swap the primary and secondary buttons", &Swap }; break;
    case 3: o[n++] = (ITEM){ 2, "Repeat delay", &RepDelay, 0, 3, "Short", "Long" };
            o[n++] = (ITEM){ 2, "Repeat rate", &RepRate, 0, 31, "Slow", "Fast" };
            o[n++] = (ITEM){ 2, "Cursor blink rate (ms)", &Blink, 200, 1200, "Fast", "Slow" }; break;
    case 4: o[n++] = (ITEM){ 0, "Show hidden files and folders", &Hidden };
            o[n++] = (ITEM){ 0, "Show protected operating system files", &Super }; break;
    case 5: o[n++] = (ITEM){ 0, "The taskbar shows windows from every desktop", &TbAll };
            o[n++] = (ITEM){ 0, "Alt+Tab shows windows from every desktop", &AltAll }; break;
    case 6: o[n++] = (ITEM){ 3, "Rebuild Icons" }; o[n++] = (ITEM){ 3, "Open Your Settings Folder" }; o[n++] = (ITEM){ 3, "Restore the Defaults on This Page..." }; break;
    }
    return n;
}
static RECT PageR(RECT c) { return MakeRect(c.left + 190, c.top + 10, c.right - c.left - 200, c.bottom - c.top - 56); }
static RECT ItemR(RECT c, int i, int Kind)
{
    RECT p = PageR(c);
    LONG y = p.top + 60;
    ITEM it[8]; int n = Items(Page, it);
    for (int k = 0; k < i && k < n; k++) y += it[k].Kind == 0 ? 26 : it[k].Kind == 3 ? 34 : 56;
    return MakeRect(p.left + 14, y, p.right - p.left - 28, Kind == 0 ? 20 : Kind == 3 ? 26 : 50);
}
static RECT SlideR(RECT r) { return MakeRect(r.left + 50, r.top + 20, r.right - r.left - 120, 22); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    RECT t = MakeRect(c.left + 10, c.top + 10, 170, c.bottom - c.top - 56);
    Cl99Sunken(s, t, PK_WHITE);
    for (int i = 0; i < NPAGES; i++) {
        LONG y = t.top + 6 + i * 20;
        RECT r = MakeRect(t.left + 24, y, FontMeasure(Apxw.FontUi, Pages[i]) + 6, 18);
        if (i == Page) GdiFillRect(s, r, PK_NAVY);
        if (i) GdiDrawImageScaled(s, Folder16 ? Folder16 : ShIcons.Folder16, MakeRect(t.left + 6, y + 1, 16, 16), 255);
        else if (Icon16) GdiDrawImageScaled(s, Icon16, MakeRect(t.left + 6, y + 1, 16, 16), 255);
        FontDraw(s, Apxw.FontUi, r.left + 3, y + 13, Pages[i], i == Page ? PK_WHITE : PK_BLACK);
    }
    RECT p = PageR(c);
    Cl99Group(s, p, Pages[Page]);
    if (Page == 0) {
        if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(p.left + 16, p.top + 24, 48, 48), 255);
        FontDraw(s, Apxw.FontUiBold, p.left + 76, p.top + 44, "Tweak UI for ApexOS 2003", PK_BLACK);
        PkWrap(s, Apxw.FontUi, p.left + 16, p.top + 84, p.right - p.left - 32,
               "Tweak UI gives you the settings ApexOS 2003 keeps but doesn't put in Control Panel.\n\nChoose a page on the left. Changes take effect when you click Apply or OK, "
               "and they're saved with the rest of your settings.\n\nTweak UI is a PowerToy: it comes as it is, without support.", PK_BLACK);
    } else {
        static PCSTR const intro[NPAGES] = { "", "How windows and Explorer behave.", "How the mouse moves and clicks. Try a double-click in the test area.",
            "How keys repeat when you hold them down, and how fast the cursor blinks.", "What Explorer shows.", "What the taskbar and Alt+Tab show when you use more than one desktop.", "Fixes for things that go wrong." };
        PkWrap(s, Apxw.FontUi, p.left + 14, p.top + 24, p.right - p.left - 28, intro[Page], PK_BLACK);
        ITEM it[8]; int n = Items(Page, it);
        for (int i = 0; i < n; i++) {
            RECT r = ItemR(c, i, it[i].Kind);
            if (it[i].Kind == 0) PkCheck(s, r.left, r.top, it[i].Text, *(PBOOLEAN)it[i].Var, TRUE);
            else if (it[i].Kind == 3) PkButton(w, s, MakeRect(r.left, r.top, 230, 26), EL_BTN + i, it[i].Text, FALSE, TRUE);
            else {
                LONG v = it[i].Kind == 1 ? *(PLONG)it[i].Var : (LONG)*(PULONG)it[i].Var;
                FontDraw(s, Apxw.FontUi, r.left, r.top + 13, it[i].Text, PK_BLACK);
                RECT sl = SlideR(r);
                FontDraw(s, Apxw.FontSmall, r.left, sl.top + 15, it[i].Lo, PK_BLACK);
                FontDraw(s, Apxw.FontSmall, sl.right + 8, sl.top + 15, it[i].Hi, PK_BLACK);
                Cl99Slider(s, sl, (ULONG)(v - it[i].Min), (ULONG)(it[i].Max - it[i].Min));
            }
        }
        if (Page == 2) {
            RECT ta = MakeRect(p.right - 110, p.bottom - 90, 90, 76);
            Cl99Sunken(s, ta, TestOpen ? RGB(255, 250, 200) : PK_WHITE);
            PkCentered(s, Apxw.FontUi, MakeRect(ta.left, ta.top, 90, 40), TestOpen ? "Opened!" : "Test area:", PK_BLACK);
            PkCentered(s, Apxw.FontSmall, MakeRect(ta.left, ta.top + 36, 90, 30), "double-click here", RGB(90, 90, 90));
        }
    }
    PkButton(w, s, MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_OK, "OK", TRUE, TRUE);
    PkButton(w, s, MakeRect(c.right - 182, c.bottom - 36, 80, 24), EL_CANCEL, "Cancel", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 94, c.bottom - 36, 80, 24), EL_APPLY, "Apply", FALSE, Dirty);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    RECT t = MakeRect(c.left + 10, c.top + 10, 170, c.bottom - c.top - 56);
    if (PtInRect(&t, x, y)) { int i = (int)(y - t.top - 6) / 20; return i >= 0 && i < NPAGES ? EL_TREE + i : 0; }
    r = MakeRect(c.right - 270, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_OK;
    r = MakeRect(c.right - 182, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_CANCEL;
    r = MakeRect(c.right - 94, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_APPLY;
    ITEM it[8]; int n = Items(Page, it);
    for (int i = 0; i < n; i++) {
        r = ItemR(c, i, it[i].Kind);
        if (it[i].Kind == 0) { RECT k = PkCheck(NULL, r.left, r.top, it[i].Text, 0, 1); if (PtInRect(&k, x, y)) return EL_OPT + i; }
        else if (it[i].Kind == 3) { RECT k = MakeRect(r.left, r.top, 230, 26); if (PtInRect(&k, x, y)) return EL_BTN + i; }
        else { RECT sl = SlideR(r); if (PtInRect(&sl, x, y)) return EL_SLIDE + i; }
    }
    if (Page == 2) { RECT p = PageR(c); r = MakeRect(p.right - 110, p.bottom - 90, 90, 76); if (PtInRect(&r, x, y)) return EL_TEST; }
    return 0;
}
static VOID SetSlider(RECT c, int i, LONG x)
{
    ITEM it[8]; Items(Page, it);
    RECT sl = SlideR(ItemR(c, i, it[i].Kind));
    LONG v = it[i].Min + (LONG)Cl99SliderPos(sl, x, (ULONG)(it[i].Max - it[i].Min));
    if (it[i].Kind == 1) *(PLONG)it[i].Var = v; else *(PULONG)it[i].Var = (ULONG)v;
    Dirty = TRUE;
}
static VOID Defaults(PVOID Ctx, int B)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (B != 0) return;
    PSpeed = 10; DblMs = 500; Prec = TRUE; Swap = FALSE; Anim = TRUE; FullPath = FALSE; Hidden = FALSE; Super = FALSE; TbAll = FALSE; AltAll = FALSE; RepDelay = 1; RepRate = 31; Blink = 530;
    Dirty = TRUE;
    ShInvalidateWindow(&Win);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    static PCSTR const yn[] = { "Yes", "No" };
    if (id >= EL_TREE && id < EL_TREE + NPAGES) Page = id - EL_TREE;
    else if (id == EL_OK) { if (Dirty) Apply(); ShCloseWindow(w); return; }
    else if (id == EL_CANCEL) { ShCloseWindow(w); return; }
    else if (id == EL_APPLY) Apply();
    else if (id >= EL_OPT && id < EL_OPT + 8) { ITEM it[8]; Items(Page, it); *(PBOOLEAN)it[id - EL_OPT].Var = !*(PBOOLEAN)it[id - EL_OPT].Var; Dirty = TRUE; }
    else if (id >= EL_SLIDE && id < EL_SLIDE + 8) SetSlider(c, id - EL_SLIDE, x);
    else if (id == EL_TEST) { ULONGLONG now = KeQueryTickCount(); if (Dbl || now - LastClick <= (ULONGLONG)DblMs) TestOpen = !TestOpen; LastClick = now; }
    else if (id >= EL_BTN && id < EL_BTN + 3) {
        int k = id - EL_BTN;
        if (k == 0) { ShFilesChanged(); ShInvalidate(MakeRect(0, 0, 4000, 4000)); PkInfo(w, "Tweak UI", "The icons were rebuilt."); }
        else if (k == 1) { WCHAR d[260]; ShGetUserFolder(NULL, d, ARRAYSIZE(d), TRUE); ShOpenPath(w, d); }
        else PkAsk(w, "Tweak UI", "Put every Tweak UI setting back as ApexOS 2003 comes? (Click Apply to keep it.)", yn, 2, Defaults, NULL);
    }
    ShInvalidateWindow(w);
}
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Phase);
    if (id >= EL_SLIDE && id < EL_SLIDE + 8) { SetSlider(ShClientRect(w), id - EL_SLIDE, x); ShInvalidateWindow(w); }
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { Page = CLAMP(Page + (k->Code == 0x50 ? 1 : -1), 0, NPAGES - 1); ShInvalidateWindow(w); }
    else if (k->Ch == '\n') Click(w, EL_OK, 0, 0, FALSE);
    else if (k->Code == 0x01) ShCloseWindow(w);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"TWEAKUI.AIM"); Icon16 = PkIcon(Args, L"TWEAKU16.AIM"); Folder16 = ShIcons.Folder16;
        Win.Title = "Tweak UI"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 600) / 2, wa.top + (wa.bottom - wa.top - 430) / 2, 600, 430);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Drag = Drag; Win.Key = Key;
        ShRegisterWindow(&Win);
    }
    Load(); Page = 0; TestOpen = FALSE;
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
