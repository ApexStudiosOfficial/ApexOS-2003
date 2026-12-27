/*
 * slideshw.c - HTML Slide Show Wizard (in Apex PowerToys): turns a set of pictures into a slide show of web
 * pages, to put on a web site or a CD, or to show in Apex Thundershock. Choose the pictures and their
 * order, give the show a title, pick a size for the pictures and a look (Simple: one picture a page
 * with Previous and Next; Advanced: thumbnails along the side as well), and the wizard writes it -
 * index.html, a page for each picture, and the pictures themselves, made the right size - into a
 * folder in My Documents\My Slide Shows.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

#define MAX_PICS 100
static WCHAR (*Pics)[260];
static int NPics, Sel = -1, Top;
static int Page, SizeK = 1, Look = 1;
static PK_FIELD FTitle;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, Big;
static WCHAR OutDir[300];
static int Made;
static const LONG MaxW[3] = { 480, 640, 800 }, MaxH[3] = { 360, 480, 600 };
static PCSTR const SizeName[3] = { "Small (480 x 360)", "Medium (640 x 480)", "Large (800 x 600)" };
enum { EL_BACK = 20, EL_NEXT, EL_CANCEL, EL_ADD, EL_ADDDIR, EL_REMOVE, EL_UP, EL_DOWN, EL_LIST, EL_TITLE, EL_SIZE = 40, EL_LOOK = 50, EL_OPEN };

static VOID AddPic(PCWSTR Path)
{
    if (NPics >= MAX_PICS || !ShIsPictureFileName(Path)) return;
    for (int i = 0; i < NPics; i++) if (!_wcsicmp(Pics[i], Path)) return;
    wcsncpy(Pics[NPics++], Path, 259);
}
static BOOLEAN DirCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Leaf); if (!(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) AddPic(Path); return NPics < MAX_PICS; }
static VOID Added(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { AddPic(Path); ShInvalidateWindow(&Win); } }
static VOID DirAdded(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { PkListDir(Path, DirCb, NULL); ShInvalidateWindow(&Win); } }

/* a picture, made to fit W x H, as a .jpg */
static BOOLEAN SaveSized(PCWSTR From, PCWSTR To, LONG W, LONG H, LONG *OutW, LONG *OutH)
{
    ApxImageInfo im;
    if (!ShDecodePictureFile(From, &im)) return FALSE;
    LONG w = im.Width, h = im.Height;
    if (w > W || h > H) { if ((LONGLONG)w * H > (LONGLONG)h * W) { h = (LONG)((LONGLONG)h * W / w); w = W; } else { w = (LONG)((LONGLONG)w * H / h); h = H; } }
    w = MAX(w, 1L); h = MAX(h, 1L);
    PSURFACE src = GdiCreateSurface(im.Width, im.Height), dst = GdiCreateSurface(w, h);
    BOOLEAN ok = FALSE;
    if (src && dst) {
        for (LONG y = 0; y < im.Height; y++) memcpy(src->Bits + y * src->Stride, im.Pixels + y * im.Width, im.Width * 4);
        GdiStretchSurface(dst, MakeRect(0, 0, w, h), src, MakeRect(0, 0, im.Width, im.Height), 0);
        ok = NT_SUCCESS(ShSavePicture(To, dst));
    }
    if (src) GdiFreeSurface(src);
    if (dst) GdiFreeSurface(dst);
    ShFreePicture(&im);
    *OutW = w; *OutH = h;
    return ok;
}
static VOID Html(PCHAR o, PULONG n, ULONG cap, PCSTR t) { ULONG l = (ULONG)strlen(t); if (*n + l < cap) { memcpy(o + *n, t, l); *n += l; } }
static VOID Esc(PCHAR o, PULONG n, ULONG cap, PCSTR t) { for (; *t; t++) { if (*t == '<') Html(o, n, cap, "&lt;"); else if (*t == '>') Html(o, n, cap, "&gt;"); else if (*t == '&') Html(o, n, cap, "&amp;"); else if (*n + 1 < cap) o[(*n)++] = *t; } }
static VOID Make(VOID)
{
    WCHAR docs[260], base[260], title[80];
    ShGetUserFolder(L"Documents", docs, ARRAYSIZE(docs), TRUE);
    PkA2W(title, 80, FTitle.E.Text[0] ? FTitle.E.Text : "My Slide Show");
    for (PWCHAR p = title; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p)) *p = L'_';
    _snwprintf(base, ARRAYSIZE(base), L"%s\\My Slide Shows", docs);
    _snwprintf(OutDir, ARRAYSIZE(OutDir), L"%s\\%s", base, title);
    WCHAR pics[320]; _snwprintf(pics, ARRAYSIZE(pics), L"%s\\pictures", OutDir);
    PkMakeFolders(pics);
    ULONG cap = 16000;
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, cap, 'sSpA');
    if (!o) return;
    PCSTR t = FTitle.E.Text[0] ? FTitle.E.Text : "My Slide Show";
    Made = 0;
    static PCSTR const css = "<style>body{background:#1c2b4a;color:#eef;font-family:Tahoma,Verdana,sans-serif;margin:0}h1{font-size:20px;margin:12px 16px;color:#fff}"
        ".nav{margin:10px 16px}.nav a{color:#9cf;margin-right:16px}.pic{text-align:center;margin:10px}.pic img{border:4px solid #fff;box-shadow:0 0 12px #000}"
        ".side{float:left;width:120px;height:90%;overflow:auto;padding:6px;background:#2a3d63}.side img{width:100px;margin:4px 0;border:2px solid #456}.side img.on{border-color:#fc6}"
        ".main{margin-left:140px}.cap{color:#cde;margin-top:6px}</style>";
    for (int i = 0; i < NPics; i++) {
        WCHAR to[400], th[400];
        _snwprintf(to, ARRAYSIZE(to), L"%s\\picture%d.jpg", pics, i + 1);
        _snwprintf(th, ARRAYSIZE(th), L"%s\\thumb%d.jpg", pics, i + 1);
        LONG w, h, tw, tt;
        if (!SaveSized(Pics[i], to, MaxW[SizeK], MaxH[SizeK], &w, &h)) continue;
        if (Look) SaveSized(Pics[i], th, 100, 75, &tw, &tt);
        Made++;
    }
    for (int i = 0; i < NPics; i++) {
        ULONG n = 0; CHAR line[400], name[260];
        PkW2A(name, sizeof(name), ShLeafName(Pics[i]));
        PCHAR dot = strrchr(name, '.'); if (dot) *dot = 0;
        Html(o, &n, cap, "<html><head><meta charset=\"utf-8\"><title>"); Esc(o, &n, cap, t); Html(o, &n, cap, "</title>"); Html(o, &n, cap, css); Html(o, &n, cap, "</head><body>");
        if (Look) {
            Html(o, &n, cap, "<div class=\"side\">");
            for (int k = 0; k < NPics; k++) { _snprintf(line, sizeof(line), "<a href=\"slide%d.html\"><img src=\"pictures/thumb%d.jpg\"%s></a>", k + 1, k + 1, k == i ? " class=\"on\"" : ""); Html(o, &n, cap, line); }
            Html(o, &n, cap, "</div><div class=\"main\">");
        }
        Html(o, &n, cap, "<h1>"); Esc(o, &n, cap, t); Html(o, &n, cap, "</h1><div class=\"nav\">");
        if (i) { _snprintf(line, sizeof(line), "<a href=\"slide%d.html\">&lt; Previous</a>", i); Html(o, &n, cap, line); }
        _snprintf(line, sizeof(line), "<a href=\"index.html\">Home</a> Picture %d of %d", i + 1, NPics); Html(o, &n, cap, line);
        if (i < NPics - 1) { _snprintf(line, sizeof(line), " <a href=\"slide%d.html\">Next &gt;</a>", i + 2); Html(o, &n, cap, line); }
        _snprintf(line, sizeof(line), "</div><div class=\"pic\"><img src=\"pictures/picture%d.jpg\"><div class=\"cap\">", i + 1); Html(o, &n, cap, line);
        Esc(o, &n, cap, name);
        Html(o, &n, cap, Look ? "</div></div></div></body></html>" : "</div></div></body></html>");
        WCHAR p[400]; _snwprintf(p, ARRAYSIZE(p), L"%s\\slide%d.html", OutDir, i + 1);
        IoWriteWholeFile(p, o, n);
    }
    /* index.html: the title and every picture, small */
    ULONG n = 0; CHAR line[300];
    Html(o, &n, cap, "<html><head><meta charset=\"utf-8\"><title>"); Esc(o, &n, cap, t); Html(o, &n, cap, "</title>"); Html(o, &n, cap, css); Html(o, &n, cap, "</head><body><h1>"); Esc(o, &n, cap, t);
    _snprintf(line, sizeof(line), "</h1><div class=\"nav\">%d pictures. <a href=\"slide1.html\">Start the slide show &gt;</a></div><div class=\"pic\">", NPics); Html(o, &n, cap, line);
    for (int k = 0; k < NPics; k++) { _snprintf(line, sizeof(line), "<a href=\"slide%d.html\"><img src=\"pictures/%s%d.jpg\" width=\"%d\" style=\"margin:6px\"></a>", k + 1, Look ? "thumb" : "picture", k + 1, Look ? 100 : 120); Html(o, &n, cap, line); }
    Html(o, &n, cap, "</div><div class=\"nav\" style=\"color:#789;font-size:11px\">Made with the HTML Slide Show Wizard</div></body></html>");
    WCHAR p[400]; _snwprintf(p, ARRAYSIZE(p), L"%s\\index.html", OutDir);
    IoWriteWholeFile(p, o, n);
    ExFreePool(o);
    ShFilesChanged();
}

/* ------------------------------------------------------------ the wizard */
static RECT ListR(RECT c) { return MakeRect(c.left + 30, c.top + 100, c.right - c.left - 170, c.bottom - c.top - 170); }
static LONG Head(PSURFACE s, RECT c, PCSTR Title, PCSTR Sub)
{
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 58), PK_WHITE);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, Title, PK_BLACK);
    FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, Sub, PK_BLACK);
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.right - 56, c.top + 5, 48, 48), 255);
    GdiFillRect(s, MakeRect(c.left, c.top + 58, c.right - c.left, 1), PK_SHADOW);
    return c.top + 76;
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    if (Page == 0 || Page == 3) {
        GdiGradientRect(s, MakeRect(c.left, c.top, 164, c.bottom - c.top - 48), RGB(86, 140, 230), RGB(18, 60, 170));
        if (Big) GdiDrawImageScaled(s, Big, MakeRect(c.left + 34, c.top + 36, 96, 96), 255);
        GdiFillRect(s, MakeRect(c.left + 164, c.top, c.right - c.left - 164, c.bottom - c.top - 48), PK_WHITE);
        LONG x = c.left + 184;
        if (!Page) {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 44, "Welcome to the HTML", PK_BLACK);
            FontDraw(s, Apxw.FontDisplay, x, c.top + 72, "Slide Show Wizard", PK_BLACK);
            PkWrap(s, Apxw.FontUi, x, c.top + 96, c.right - x - 20, "This wizard makes a slide show of web pages from your pictures: one page for each picture, with Previous and Next, and a page that shows them all.\n\nPut it on a web site or a CD, or watch it in Apex Thundershock.\n\nTo continue, click Next.", PK_BLACK);
        } else {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 44, "Your slide show is ready", PK_BLACK);
            CHAR m[300], d[260]; PkW2A(d, sizeof(d), OutDir);
            _snprintf(m, sizeof(m), "%d pictures went into the slide show. It's in:\n\n%s\n\nOpen index.html to watch it.", Made, d);
            LONG y = PkWrap(s, Apxw.FontUi, x, c.top + 70, c.right - x - 20, m, PK_BLACK);
            PkButton(w, s, MakeRect(x, y + 12, 170, 26), EL_OPEN, "Watch the Slide Show", TRUE, Made > 0);
        }
    } else if (Page == 1) {
        Head(s, c, "Pictures", "Choose the pictures for the slide show, in the order they'll be shown.");
        RECT l = ListR(c), keep = s->Clip, cl, in = InflateRectR(l, -2);
        Cl99Sunken(s, l, PK_WHITE);
        IntersectRect(&cl, &in, &keep); GdiSetClip(s, &cl);
        for (int i = Top; i < NPics; i++) {
            LONG y = in.top + (i - Top) * 18; if (y > in.bottom) break;
            if (i == Sel) GdiFillRect(s, MakeRect(in.left, y, in.right - in.left, 18), PK_NAVY);
            CHAR n[260], t[280]; PkW2A(n, sizeof(n), ShLeafName(Pics[i])); _snprintf(t, sizeof(t), "%d. %s", i + 1, n);
            FontDrawFit(s, Apxw.FontUi, in.left + 4, y + 13, t, i == Sel ? PK_WHITE : PK_BLACK, in.right - in.left - 8);
        }
        if (!NPics) PkWrap(s, Apxw.FontUi, in.left + 8, in.top + 8, in.right - in.left - 16, "Click Add Pictures or Add Folder.", PK_SHADOW);
        GdiSetClip(s, &keep);
        PCSTR bt[5] = { "Add Pictures...", "Add Folder...", "Remove", "Move Up", "Move Down" };
        for (int i = 0; i < 5; i++) PkButton(w, s, MakeRect(l.right + 10, l.top + i * 30, 110, 24), EL_ADD + i, bt[i], FALSE, i < 2 || (Sel >= 0 && (i != 3 || Sel > 0) && (i != 4 || Sel < NPics - 1)));
    } else {
        LONG y = Head(s, c, "The Slide Show", "Give it a title, and choose how it looks.");
        PkLabel(s, c.left + 30, y + 4, "Title:");
        FTitle.R = MakeRect(c.left + 110, y, 300, 22); PkField(s, &FTitle, TRUE);
        PkLabel(s, c.left + 30, y + 46, "Picture size:");
        for (int i = 0; i < 3; i++) PkRadio(s, c.left + 130, y + 46 + i * 22, SizeName[i], SizeK == i, TRUE);
        PkLabel(s, c.left + 30, y + 128, "Look:");
        PkRadio(s, c.left + 130, y + 128, "Simple: a picture a page, with Previous and Next", Look == 0, TRUE);
        PkRadio(s, c.left + 130, y + 150, "Advanced: thumbnails of every picture down the side too", Look == 1, TRUE);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), PK_SHADOW);
    if (Page < 3) {
        PkButton(w, s, MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK, "< Back", FALSE, Page > 0);
        PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT, Page == 2 ? "Finish" : "Next >", TRUE, Page != 1 || NPics > 0);
    }
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, Page == 3 ? "Close" : "Cancel", Page == 3, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (Page < 3) { r = MakeRect(c.right - 270, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_BACK; r = MakeRect(c.right - 186, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_NEXT; }
    r = MakeRect(c.right - 92, c.bottom - 36, 80, 24); if (PtInRect(&r, x, y)) return EL_CANCEL;
    if (Page == 1) { RECT l = ListR(c); if (PtInRect(&l, x, y)) return EL_LIST; for (int i = 0; i < 5; i++) { r = MakeRect(l.right + 10, l.top + i * 30, 110, 24); if (PtInRect(&r, x, y)) return EL_ADD + i; } }
    if (Page == 2) {
        LONG y0 = c.top + 76;
        if (PtInRect(&FTitle.R, x, y)) return EL_TITLE;
        for (int i = 0; i < 3; i++) { r = PkRadio(NULL, c.left + 130, y0 + 46 + i * 22, SizeName[i], 0, 1); if (PtInRect(&r, x, y)) return EL_SIZE + i; }
        for (int i = 0; i < 2; i++) { r = MakeRect(c.left + 130, y0 + 128 + i * 22, 330, 20); if (PtInRect(&r, x, y)) return EL_LOOK + i; }
    }
    if (Page == 3) { r = MakeRect(c.left + 184, c.top + 70, 300, 200); if (PtInRect(&r, x, y)) return EL_OPEN; }
    return 0;
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    WCHAR d[260]; ShGetUserFolder(L"Pictures", d, ARRAYSIZE(d), TRUE);
    switch (id) {
    case EL_CANCEL: ShCloseWindow(w); return;
    case EL_BACK: if (Page > 0) Page--; break;
    case EL_NEXT: if (Page == 2) { Make(); Page = 3; } else if (Page != 1 || NPics) Page++; break;
    case EL_ADD: ShFileDialogEx(w, FALSE, "Add a Picture", d, L"", L".jpg", "Pictures (.jpg, .png, .gif, .bmp)", Added, NULL); break;
    case EL_ADDDIR: ShFolderDialog(w, "Add a Folder of Pictures", d, "Every picture in the folder is added.", DirAdded, NULL); break;
    case EL_ADD + 2: if (Sel >= 0) { memmove(Pics[Sel], Pics[Sel + 1], (NPics - Sel - 1) * sizeof(Pics[0])); NPics--; if (Sel >= NPics) Sel = NPics - 1; } break;
    case EL_ADD + 3: case EL_ADD + 4: { int to = Sel + (id == EL_ADD + 3 ? -1 : 1); if (Sel >= 0 && to >= 0 && to < NPics) { WCHAR t[260]; wcscpy(t, Pics[Sel]); wcscpy(Pics[Sel], Pics[to]); wcscpy(Pics[to], t); Sel = to; } break; }
    case EL_LIST: { RECT l = ListR(c); int i = Top + (int)(y - l.top - 2) / 18; Sel = i >= 0 && i < NPics ? i : -1; break; }
    case EL_TITLE: PkFieldClick(&FTitle, x); break;
    case EL_OPEN: if (Made) { WCHAR p[400]; _snwprintf(p, ARRAYSIZE(p), L"%s\\index.html", OutDir); ShOpenPath(w, p); } break;
    default: if (id >= EL_SIZE && id < EL_SIZE + 3) SizeK = id - EL_SIZE; if (id >= EL_LOOK && id < EL_LOOK + 2) Look = id - EL_LOOK; break;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x01) { ShCloseWindow(w); return; }
    if (k->Ch == '\n') { Click(w, Page == 3 ? EL_OPEN : EL_NEXT, 0, 0, FALSE); return; }
    if (Page == 2 && PkFieldKey(&FTitle, k)) ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { Top = CLAMP(Top - d * 3, 0, MAX(0, NPics - 8)); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w) { static ULONG b; if (Page == 2 && (ULONG)KeQueryTickCount() / 530 != b) { b = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); } }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Pics = ExAllocatePoolZero(NonPagedPool, sizeof(*Pics) * MAX_PICS, 'sSpA');
        if (!Pics) return STATUS_NO_MEMORY;
        Icon = PkIcon(Args, L"SLIDESHW.AIM"); Icon16 = PkIcon(Args, L"SLIDES16.AIM"); Big = Icon;
        ShEditSet(&FTitle.E, "My Slide Show", FALSE);
        Win.Title = "HTML Slide Show Wizard"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 540) / 2, wa.top + (wa.bottom - wa.top - 420) / 2, 540, 420);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick;
        ShRegisterWindow(&Win);
    }
    if (Args->Document && Args->Document[0]) { if (PkIsFolder(Args->Document)) PkListDir(Args->Document, DirCb, NULL); else AddPic(Args->Document); }
    Page = 0;
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
