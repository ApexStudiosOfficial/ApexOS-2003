/*
 * imgresiz.c - Image Resizer (in Apex PowerToys): make pictures smaller for e-mail or the web. Add pictures
 * (or a folder of them), choose a size - Small (fits 640 x 480), Medium (800 x 600), Large (1024 x 768),
 * Handheld PC (240 x 320) or your own - and Resize. Copies are made beside the originals, named
 * "Picture (Small).jpg", unless you choose to resize the originals. Pictures are made smaller only,
 * never larger, unless you say otherwise. Opened with a picture or a folder, it starts with that.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

#define MAX_PICS 200
static WCHAR (*Pics)[260];
static int NPics, Top;
static int Size = 0;                    /* 0 small .. 3 handheld, 4 custom */
static PCSTR const SizeName[5] = { "Small (fits a 640 x 480 screen)", "Medium (fits an 800 x 600 screen)", "Large (fits a 1024 x 768 screen)", "Handheld PC (fits 240 x 320)", "Custom:" };
static const LONG SizeW[4] = { 640, 800, 1024, 240 }, SizeH[4] = { 480, 600, 768, 320 };
static PCSTR const SuffixName[5] = { "Small", "Medium", "Large", "Handheld PC", "Custom" };
static BOOLEAN Originals, Larger;
static PK_FIELD FW, FH;
static PK_FIELD *Focus;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static int Done, Failed;
enum { EL_ADD = 20, EL_ADDDIR, EL_REMOVE, EL_CLEAR, EL_SIZE = 30, EL_W = 40, EL_H, EL_ORIG, EL_LARGER, EL_GO, EL_CLOSE, EL_LIST };

static VOID AddPic(PCWSTR Path)
{
    if (NPics >= MAX_PICS || !ShIsPictureFileName(Path)) return;
    for (int i = 0; i < NPics; i++) if (!_wcsicmp(Pics[i], Path)) return;
    wcsncpy(Pics[NPics++], Path, 259);
}
static BOOLEAN DirCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Leaf); if (!(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) AddPic(Path); return NPics < MAX_PICS; }
static VOID Added(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { AddPic(Path); ShInvalidateWindow(&Win); } }
static VOID DirAdded(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { PkListDir(Path, DirCb, NULL); ShInvalidateWindow(&Win); } }
static LONG Num(PCSTR t) { LONG n = 0; for (; *t >= '0' && *t <= '9'; t++) n = n * 10 + (*t - '0'); return n; }

static BOOLEAN ResizeOne(PCWSTR Path, LONG MaxW, LONG MaxH)
{
    ApxImageInfo im;
    if (!ShDecodePictureFile(Path, &im)) return FALSE;
    LONG w = im.Width, h = im.Height;
    BOOLEAN ok = FALSE;
    if (w <= MaxW && h <= MaxH && !Larger) { w = im.Width; h = im.Height; }
    else if ((LONGLONG)w * MaxH > (LONGLONG)h * MaxW) { h = (LONG)((LONGLONG)h * MaxW / w); w = MaxW; }
    else { w = (LONG)((LONGLONG)w * MaxH / h); h = MaxH; }
    w = MAX(w, 1L); h = MAX(h, 1L);
    PSURFACE src = GdiCreateSurface(im.Width, im.Height), dst = GdiCreateSurface(w, h);
    if (src && dst) {
        for (LONG y = 0; y < im.Height; y++) memcpy(src->Bits + y * src->Stride, im.Pixels + y * im.Width, im.Width * 4);
        GdiStretchSurface(dst, MakeRect(0, 0, w, h), src, MakeRect(0, 0, im.Width, im.Height), 0);
        WCHAR out[300];
        if (Originals) wcscpy(out, Path);
        else {
            wcscpy(out, Path);
            PWCHAR dot = wcsrchr(out, L'.');
            WCHAR ext[16] = L".jpg";
            if (dot) { wcsncpy(ext, dot, 15); *dot = 0; }
            if (!_wcsicmp(ext, L".gif") || !_wcsicmp(ext, L".webp") || !_wcsicmp(ext, L".svg")) wcscpy(ext, L".png");
            WCHAR suf[40]; PkA2W(suf, 40, SuffixName[Size]);
            _snwprintf(out + wcslen(out), 300 - wcslen(out), L" (%s)%s", suf, ext);
        }
        ok = NT_SUCCESS(ShSavePicture(out, dst));
    }
    if (src) GdiFreeSurface(src);
    if (dst) GdiFreeSurface(dst);
    ShFreePicture(&im);
    return ok;
}
static VOID Go(VOID)
{
    LONG mw = Size < 4 ? SizeW[Size] : Num(FW.E.Text), mh = Size < 4 ? SizeH[Size] : Num(FH.E.Text);
    if (mw < 16 || mh < 16 || mw > 4000 || mh > 4000) { PkInfo(&Win, "Image Resizer", "Type a width and a height between 16 and 4000 pixels."); return; }
    Done = Failed = 0;
    for (int i = 0; i < NPics; i++) { if (ResizeOne(Pics[i], mw, mh)) Done++; else Failed++; }
    ShFilesChanged();
    CHAR m[160];
    _snprintf(m, sizeof(m), Failed ? "%d pictures were resized. %d couldn't be (they may be in a format Image Resizer can't write, or on a disk that can't be written)." : Done == 1 ? "The picture was resized." : "%d pictures were resized.", Done, Failed);
    PkInfo(&Win, "Image Resizer", m);
}

static RECT ListR(RECT c) { return MakeRect(c.left + 12, c.top + 64, c.right - c.left - 130, 120); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.left + 12, c.top + 10, 40, 40), 255);
    PkWrap(s, Apxw.FontUi, c.left + 60, c.top + 12, c.right - c.left - 72, "Image Resizer makes copies of your pictures in the size you choose, ready for e-mail or a web page.", PK_BLACK);
    RECT l = ListR(c), keep = s->Clip, cl, in = InflateRectR(l, -2);
    Cl99Sunken(s, l, PK_WHITE);
    IntersectRect(&cl, &in, &keep);
    GdiSetClip(s, &cl);
    for (int i = Top; i < NPics; i++) {
        LONG y = in.top + (i - Top) * 18;
        if (y > in.bottom) break;
        GdiDrawImageScaled(s, ShIcons.Picture16, MakeRect(in.left + 3, y + 1, 16, 16), 255);
        CHAR n[260]; PkW2A(n, sizeof(n), ShLeafName(Pics[i]));
        FontDrawFit(s, Apxw.FontUi, in.left + 22, y + 13, n, PK_BLACK, in.right - in.left - 26);
    }
    if (!NPics) PkWrap(s, Apxw.FontUi, in.left + 8, in.top + 8, in.right - in.left - 16, "Click Add Pictures, or Add Folder for every picture in a folder.", PK_SHADOW);
    GdiSetClip(s, &keep);
    PkButton(w, s, MakeRect(c.right - 110, l.top, 98, 24), EL_ADD, "Add Pictures...", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 110, l.top + 30, 98, 24), EL_ADDDIR, "Add Folder...", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 110, l.top + 66, 98, 24), EL_CLEAR, "Clear List", FALSE, NPics > 0);
    RECT g = MakeRect(c.left + 12, l.bottom + 14, c.right - c.left - 24, 150);
    Cl99Group(s, g, "Choose a size");
    for (int i = 0; i < 5; i++) PkRadio(s, g.left + 14, g.top + 20 + i * 22, SizeName[i], Size == i, TRUE);
    FW.R = MakeRect(g.left + 100, g.top + 106, 60, 22); FH.R = MakeRect(g.left + 190, g.top + 106, 60, 22);
    PkField(s, &FW, Focus == &FW && Size == 4); FontDraw(s, Apxw.FontUi, g.left + 168, g.top + 122, "by", PK_BLACK); PkField(s, &FH, Focus == &FH && Size == 4);
    FontDraw(s, Apxw.FontUi, g.left + 258, g.top + 122, "pixels", PK_BLACK);
    PkCheck(s, c.left + 14, g.bottom + 10, "Make pictures smaller but not larger", !Larger, TRUE);
    PkCheck(s, c.left + 14, g.bottom + 32, "Resize the original pictures (don't make copies)", Originals, TRUE);
    PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 84, 24), EL_GO, "Resize", TRUE, NPics > 0);
    PkButton(w, s, MakeRect(c.right - 96, c.bottom - 36, 84, 24), EL_CLOSE, "Close", FALSE, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT l = ListR(c), r;
    r = MakeRect(c.right - 110, l.top, 98, 24); if (PtInRect(&r, x, y)) return EL_ADD;
    r = MakeRect(c.right - 110, l.top + 30, 98, 24); if (PtInRect(&r, x, y)) return EL_ADDDIR;
    r = MakeRect(c.right - 110, l.top + 66, 98, 24); if (PtInRect(&r, x, y)) return EL_CLEAR;
    RECT g = MakeRect(c.left + 12, l.bottom + 14, c.right - c.left - 24, 150);
    for (int i = 0; i < 5; i++) { r = PkRadio(NULL, g.left + 14, g.top + 20 + i * 22, i == 4 ? "Custom:" : SizeName[i], 0, 1); if (PtInRect(&r, x, y)) return EL_SIZE + i; }
    if (PtInRect(&FW.R, x, y)) return EL_W;
    if (PtInRect(&FH.R, x, y)) return EL_H;
    r = PkCheck(NULL, c.left + 14, g.bottom + 10, "Make pictures smaller but not larger", 0, 1); if (PtInRect(&r, x, y)) return EL_LARGER;
    r = PkCheck(NULL, c.left + 14, g.bottom + 32, "Resize the original pictures (don't make copies)", 0, 1); if (PtInRect(&r, x, y)) return EL_ORIG;
    r = MakeRect(c.right - 186, c.bottom - 36, 84, 24); if (PtInRect(&r, x, y)) return EL_GO;
    r = MakeRect(c.right - 96, c.bottom - 36, 84, 24); if (PtInRect(&r, x, y)) return EL_CLOSE;
    return 0;
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    WCHAR d[260]; ShGetUserFolder(L"Pictures", d, ARRAYSIZE(d), TRUE);
    switch (id) {
    case EL_ADD: ShFileDialogEx(w, FALSE, "Add a Picture", d, L"", L".jpg", "Pictures (.jpg, .png, .gif, .bmp)", Added, NULL); break;
    case EL_ADDDIR: ShFolderDialog(w, "Add a Folder of Pictures", d, "Every picture in the folder is added.", DirAdded, NULL); break;
    case EL_CLEAR: NPics = 0; Top = 0; break;
    case EL_W: Size = 4; Focus = &FW; PkFieldClick(&FW, x); break;
    case EL_H: Size = 4; Focus = &FH; PkFieldClick(&FH, x); break;
    case EL_LARGER: Larger = !Larger; break;
    case EL_ORIG: Originals = !Originals; break;
    case EL_GO: Go(); break;
    case EL_CLOSE: ShCloseWindow(w); return;
    default: if (id >= EL_SIZE && id < EL_SIZE + 5) { Size = id - EL_SIZE; if (Size == 4) Focus = &FW; } break;
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x01) { ShCloseWindow(w); return; }
    if (k->Code == 0x0F) { Focus = Focus == &FW ? &FH : &FW; ShInvalidateWindow(w); return; }
    if (Size == 4 && Focus && k->Ch && k->Ch != '\n' && !(k->Ch >= '0' && k->Ch <= '9') && k->Ch != 8) return;
    if (Size == 4 && Focus && PkFieldKey(Focus, k)) ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { Top = CLAMP(Top - d * 3, 0, MAX(0, NPics - 6)); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w) { static ULONG b; if (Size == 4 && (ULONG)KeQueryTickCount() / 530 != b) { b = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); } }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Pics = ExAllocatePoolZero(NonPagedPool, sizeof(*Pics) * MAX_PICS, 'zRpA');
        if (!Pics) return STATUS_NO_MEMORY;
        Icon = PkIcon(Args, L"IMGRESIZ.AIM"); Icon16 = PkIcon(Args, L"IMGRES16.AIM");
        ShEditSet(&FW.E, "320", FALSE); ShEditSet(&FH.E, "240", FALSE);
        Win.Title = "Image Resizer"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 480) / 2, wa.top + (wa.bottom - wa.top - 470) / 2, 480, 470);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick;
        ShRegisterWindow(&Win);
    }
    if (Args->Document && Args->Document[0]) { if (PkIsFolder(Args->Document)) PkListDir(Args->Document, DirCb, NULL); else AddPic(Args->Document); }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
