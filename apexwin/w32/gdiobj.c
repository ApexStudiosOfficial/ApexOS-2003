/*
 * gdiobj.c - gdi32: objects (pens, brushes, fonts, bitmaps, regions, palettes), device
 * contexts, and moving bitmaps between the program's formats and ApexOS surfaces.
 *
 * Every bitmap has a 32-bit surface ApexOS draws on. A DIB section's pixels also live in
 * the program's memory in its own format (1, 4, 8, 16, 24 or 32 bits): before drawing on
 * it the part concerned is brought into the surface, and afterwards written back.
 * A monochrome bitmap's surface holds only black and white.
 */
#include "w32.h"
PAPXFONT WebFont(UCHAR Family, BOOLEAN Bold, BOOLEAN Italic, LONG Size);
enum { FF_SANS, FF_SERIF, FF_MONO };       /* web.h's families */

#define GDI_MAX 16384
static PGDI_OBJ Table[GDI_MAX];
static USHORT Gens[GDI_MAX];
static ULONG NextFree = 1;
static FAST_MUTEX GdiLock;
static HGDIOBJ Stock[STOCK_LAST + 1];
static PSURFACE ScreenStub;               /* where drawing on the screen DC goes: nowhere visible */

/* ------------------------------------------------------------ the handle table */
HGDIOBJ GdiNewObj(GDI_TYPE Type, PGDI_OBJ *Out)
{
    PGDI_OBJ o = ExAllocatePoolZero(NonPagedPool, sizeof(GDI_OBJ), 'jG23');
    if (!o) { W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    o->Type = Type;
    PW32_PROCESS P = W32CurrentProcess();
    o->Pid = P ? P->Pid : 0;
    ExAcquireFastMutex(&GdiLock);
    for (ULONG n = 0; n < GDI_MAX - 1; n++) {
        ULONG i = NextFree + n;
        if (i >= GDI_MAX) i = i - GDI_MAX + 1;
        if (Table[i]) continue;
        Table[i] = o;
        Gens[i] = (USHORT)((Gens[i] + 1) & 0x7F) ?: 1;
        o->Gen = Gens[i];
        NextFree = i + 1;
        ExReleaseFastMutex(&GdiLock);
        if (Out) *Out = o;
        return (HGDIOBJ)(ULONG_PTR)(((ULONG)Type << 24) | ((ULONG)o->Gen << 16) | i);
    }
    ExReleaseFastMutex(&GdiLock);
    ExFreePool(o);
    W32SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return NULL;
}

PGDI_OBJ GdiObj(HGDIOBJ h)
{
    ULONG v = (ULONG)(ULONG_PTR)h, i = v & 0xFFFF;
    if (!i || i >= GDI_MAX) return NULL;
    PGDI_OBJ o = Table[i];
    if (!o || o->Gen != ((v >> 16) & 0xFF)) return NULL;
    return o;
}

HGDIOBJ GdiHandleOf(PGDI_OBJ o)
{
    if (!o) return NULL;
    for (ULONG i = 1; i < GDI_MAX; i++)
        if (Table[i] == o) return (HGDIOBJ)(ULONG_PTR)(((ULONG)o->Type << 24) | ((ULONG)o->Gen << 16) | i);
    return NULL;
}

PGDI_OBJ GdiObjType(HGDIOBJ h, GDI_TYPE Type)
{
    PGDI_OBJ o = GdiObj(h);
    return o && o->Type == Type ? o : NULL;
}

PGDI_DC GdiDc(HDC h)
{
    PGDI_OBJ o = GdiObjType(h, GO_DC);
    return o ? o->Dc : NULL;
}

static VOID FreeObjMem(PGDI_OBJ o)
{
    switch (o->Type) {
    case GO_BITMAP:
        if (o->Bitmap.Bits && o->Bitmap.OwnBits) {
            if ((ULONG)o->Bitmap.Bits < MM_USER_LIMIT) W32VirtualFree(NULL, (ULONG)o->Bitmap.Bits, 0, MEM_RELEASE);
            else ExFreePool(o->Bitmap.Bits);
        }
        break;
    case GO_REGION: if (o->Rgn.Rects) ExFreePool(o->Rgn.Rects); break;
    case GO_DC: if (o->Dc) ExFreePool(o->Dc); break;
    default: break;
    }
}

/* the surface behind a bitmap */
static PSURFACE *SurfSlot(PGDI_OBJ b) { return &b->Bitmap.Surf; }

static VOID DeleteObj(ULONG i)
{
    PGDI_OBJ o = Table[i];
    if (!o) return;
    Table[i] = NULL;
    if (o->Type == GO_BITMAP && *SurfSlot(o)) GdiFreeSurface(*SurfSlot(o));
    FreeObjMem(o);
    ExFreePool(o);
}

BOOL WINAPI gdi32_DeleteObject(HGDIOBJ h)
{
    PGDI_OBJ o = GdiObj(h);
    if (!o || o->Type == GO_DC) return FALSE;
    if (o->Stock) return TRUE;
    if (o->SelectCount > 0) { o->DeletePending = TRUE; return TRUE; }
    ExAcquireFastMutex(&GdiLock);
    DeleteObj((ULONG)(ULONG_PTR)h & 0xFFFF);
    ExReleaseFastMutex(&GdiLock);
    return TRUE;
}

VOID GdiFreeProcessObjects(ULONG Pid)
{
    ExAcquireFastMutex(&GdiLock);
    for (ULONG i = 1; i < GDI_MAX; i++) if (Table[i] && Table[i]->Pid == Pid && !Table[i]->Stock) DeleteObj(i);
    ExReleaseFastMutex(&GdiLock);
}

static VOID Unselect(PGDI_OBJ o)
{
    if (!o) return;
    if (o->SelectCount > 0) o->SelectCount--;
    if (!o->SelectCount && o->DeletePending) {
        HGDIOBJ h = GdiHandleOf(o);
        o->DeletePending = FALSE;
        if (h) gdi32_DeleteObject(h);
    }
}

/* ------------------------------------------------------------ colours */
COLORREF W32SysColor(int Index);

ULONG GdiColor(PGDI_DC dc, COLORREF c)
{
    if ((c >> 24) == 0x01 && dc && dc->Palette) {          /* PALETTEINDEX */
        ULONG i = c & 0xFFFF;
        if (i < dc->Palette->Pal.Count) { PALETTEENTRY *e = &dc->Palette->Pal.Entries[i]; return RGB(e->peRed, e->peGreen, e->peBlue); }
    }
    if ((c >> 24) == 0xFF) c = 0;                            /* CLR_INVALID and the like */
    return RGB(GetRValue(c), GetGValue(c), GetBValue(c));
}

COLORREF GdiColorRef(ULONG Argb) { return W32RGB(GetR(Argb), GetG(Argb), GetB(Argb)); }

/* ------------------------------------------------------------ stock objects */
static HGDIOBJ MakeBrush(UINT Style, COLORREF Color, ULONG Hatch, PGDI_OBJ Pattern)
{
    PGDI_OBJ o;
    HGDIOBJ h = GdiNewObj(GO_BRUSH, &o);
    if (!h) return NULL;
    o->Brush.Style = Style;
    o->Brush.Color = Color;
    o->Brush.Hatch = Hatch;
    o->Brush.Pattern = Pattern;
    return h;
}

static HGDIOBJ MakePen(UINT Style, LONG Width, COLORREF Color)
{
    PGDI_OBJ o;
    HGDIOBJ h = GdiNewObj(GO_PEN, &o);
    if (!h) return NULL;
    o->Pen.Style = Style;
    o->Pen.Width = Width;
    o->Pen.Color = Color;
    return h;
}

HFONT WINAPI gdi32_CreateFontIndirectW(const LOGFONTW *lf);
static HFONT MakeFont(LONG Height, LONG Weight, LPCWSTR Face, BYTE Pitch)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = Height;
    lf.lfWeight = Weight;
    lf.lfPitchAndFamily = Pitch;
    wcsncpy(lf.lfFaceName, Face, LF_FACESIZE - 1);
    return gdi32_CreateFontIndirectW(&lf);
}

PGDI_OBJ GdiGetStock(int Index) { return Index >= 0 && Index <= STOCK_LAST ? GdiObj(Stock[Index]) : NULL; }
HGDIOBJ WINAPI gdi32_GetStockObject(int Index) { return Index >= 0 && Index <= STOCK_LAST ? Stock[Index] : NULL; }
HFONT GdiDefaultGuiFont(VOID) { return Stock[DEFAULT_GUI_FONT]; }

VOID GdiInitialize(VOID)
{
    ExInitializeFastMutex(&GdiLock);
    Stock[WHITE_BRUSH] = MakeBrush(BS_SOLID, W32RGB(255, 255, 255), 0, NULL);
    Stock[LTGRAY_BRUSH] = MakeBrush(BS_SOLID, W32RGB(192, 192, 192), 0, NULL);
    Stock[GRAY_BRUSH] = MakeBrush(BS_SOLID, W32RGB(128, 128, 128), 0, NULL);
    Stock[DKGRAY_BRUSH] = MakeBrush(BS_SOLID, W32RGB(64, 64, 64), 0, NULL);
    Stock[BLACK_BRUSH] = MakeBrush(BS_SOLID, 0, 0, NULL);
    Stock[NULL_BRUSH] = MakeBrush(BS_NULL, 0, 0, NULL);
    Stock[WHITE_PEN] = MakePen(PS_SOLID, 0, W32RGB(255, 255, 255));
    Stock[BLACK_PEN] = MakePen(PS_SOLID, 0, 0);
    Stock[NULL_PEN] = MakePen(PS_NULL, 0, 0);
    Stock[OEM_FIXED_FONT] = MakeFont(-12, FW_NORMAL, L"Terminal", 1);
    Stock[ANSI_FIXED_FONT] = MakeFont(-13, FW_NORMAL, L"Courier", 1);
    Stock[ANSI_VAR_FONT] = MakeFont(-11, FW_NORMAL, L"MS Sans Serif", 2);
    Stock[SYSTEM_FONT] = MakeFont(-13, FW_BOLD, L"System", 2);
    Stock[DEVICE_DEFAULT_FONT] = MakeFont(-13, FW_BOLD, L"System", 2);
    Stock[SYSTEM_FIXED_FONT] = MakeFont(-13, FW_NORMAL, L"Fixedsys", 1);
    Stock[DEFAULT_GUI_FONT] = MakeFont(-11, FW_NORMAL, L"MS Shell Dlg", 2);
    Stock[DC_BRUSH] = MakeBrush(BS_SOLID, W32RGB(255, 255, 255), 0, NULL);
    Stock[DC_PEN] = MakePen(PS_SOLID, 0, 0);
    {
        PGDI_OBJ o;
        Stock[DEFAULT_PALETTE] = GdiNewObj(GO_PALETTE, &o);
        static const BYTE base[20][3] = {
            {0,0,0},{128,0,0},{0,128,0},{128,128,0},{0,0,128},{128,0,128},{0,128,128},{192,192,192},{192,220,192},{166,202,240},
            {255,251,240},{160,160,164},{128,128,128},{255,0,0},{0,255,0},{255,255,0},{0,0,255},{255,0,255},{0,255,255},{255,255,255} };
        o->Pal.Count = 20;
        for (int i = 0; i < 20; i++) { o->Pal.Entries[i].peRed = base[i][0]; o->Pal.Entries[i].peGreen = base[i][1]; o->Pal.Entries[i].peBlue = base[i][2]; }
    }
    for (int i = 0; i <= STOCK_LAST; i++) { PGDI_OBJ o = GdiObj(Stock[i]); if (o) { o->Stock = TRUE; o->Pid = 0; } }
    ScreenStub = GdiCreateSurface(1, 1);
}

/* ------------------------------------------------------------ pens and brushes */
HPEN WINAPI gdi32_CreatePen(int Style, int Width, COLORREF Color) { return MakePen(Style & 0xF, Width, Color); }
HPEN WINAPI gdi32_CreatePenIndirect(const LOGPEN *lp) { return MakePen(lp->lopnStyle & 0xF, lp->lopnWidth.x, lp->lopnColor); }
HPEN WINAPI gdi32_ExtCreatePen(DWORD Style, DWORD Width, const LOGBRUSH *lb, DWORD n, const DWORD *st)
{
    UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(st);
    return MakePen(Style & 0xF, Width, lb ? lb->lbColor : 0);
}
HBRUSH WINAPI gdi32_CreateSolidBrush(COLORREF c) { return MakeBrush(BS_SOLID, c, 0, NULL); }
HBRUSH WINAPI gdi32_CreateHatchBrush(int Hatch, COLORREF c) { return MakeBrush(BS_HATCHED, c, Hatch, NULL); }

/* a pattern brush keeps its own copy of the bitmap */
HBITMAP WINAPI gdi32_CreateBitmap(int w, int h, UINT planes, UINT bpp, const VOID *bits);
static PGDI_OBJ CopyBitmapObj(PGDI_OBJ src);
HBRUSH WINAPI gdi32_CreatePatternBrush(HBITMAP hb)
{
    PGDI_OBJ b = GdiObjType(hb, GO_BITMAP);
    if (!b) return NULL;
    PGDI_OBJ copy = CopyBitmapObj(b);
    if (!copy) return NULL;
    return MakeBrush(BS_PATTERN, 0, 0, copy);
}
HBRUSH WINAPI gdi32_CreateDIBPatternBrushPt(const VOID *Dib, UINT Usage)
{
    HBITMAP hb = GdiBitmapFromDib(Dib, NULL, Usage);
    if (!hb) return NULL;
    HBRUSH r = gdi32_CreatePatternBrush(hb);
    gdi32_DeleteObject(hb);
    return r;
}
HBRUSH WINAPI gdi32_CreateDIBPatternBrush(HGLOBAL h, UINT Usage)
{
    LPVOID WINAPI kernel32_GlobalLock(HGLOBAL h);
    return gdi32_CreateDIBPatternBrushPt(kernel32_GlobalLock(h), Usage);
}
HBRUSH WINAPI gdi32_CreateBrushIndirect(const LOGBRUSH *lb)
{
    if (lb->lbStyle == BS_PATTERN) return gdi32_CreatePatternBrush((HBITMAP)lb->lbHatch);
    if (lb->lbStyle == BS_DIBPATTERNPT) return gdi32_CreateDIBPatternBrushPt((PVOID)lb->lbHatch, lb->lbColor & 0xFFFF);
    return MakeBrush(lb->lbStyle, lb->lbColor, lb->lbHatch, NULL);
}
COLORREF WINAPI gdi32_SetDCBrushColor(HDC h, COLORREF c) { PGDI_OBJ o = GdiObj(Stock[DC_BRUSH]); COLORREF old = o->Brush.Color; o->Brush.Color = c; UNREFERENCED_PARAMETER(h); return old; }
COLORREF WINAPI gdi32_SetDCPenColor(HDC h, COLORREF c) { PGDI_OBJ o = GdiObj(Stock[DC_PEN]); COLORREF old = o->Pen.Color; o->Pen.Color = c; UNREFERENCED_PARAMETER(h); return old; }
COLORREF WINAPI gdi32_GetDCBrushColor(HDC h) { UNREFERENCED_PARAMETER(h); return GdiObj(Stock[DC_BRUSH])->Brush.Color; }
COLORREF WINAPI gdi32_GetDCPenColor(HDC h) { UNREFERENCED_PARAMETER(h); return GdiObj(Stock[DC_PEN])->Pen.Color; }

/* ------------------------------------------------------------ fonts */
static BOOLEAN FaceIs(LPCWSTR Face, PCWSTR const *Names)
{
    for (; *Names; Names++) if (!_wcsnicmp(Face, *Names, wcslen(*Names))) return TRUE;
    return FALSE;
}

PAPXFONT GdiPickFont(LPCWSTR Face, LONG Height, BOOLEAN Bold, BOOLEAN Italic, LONG *ActualHeight)
{
    static PCWSTR const serif[] = { L"Times", L"Georgia", L"Roman", L"Book", L"Garamond", L"MS Serif", L"Serif", L"Century",
                                    L"Palatino", L"Bookman", L"Cambria", NULL };
    static PCWSTR const mono[] = { L"Courier", L"Lucida Console", L"Consolas", L"Fixedsys", L"Terminal", L"Monospace",
                                   L"Lucida Sans Typewriter", L"OCR", NULL };
    UCHAR fam = FF_SANS;
    if (Face && FaceIs(Face, serif)) fam = FF_SERIF;
    else if (Face && FaceIs(Face, mono)) fam = FF_MONO;
    /* Windows' sizes are a little smaller than ApexOS's fonts at the same pixel size */
    LONG em = Height < 0 ? -Height : Height > 0 ? Height * 4 / 5 : 11;
    if (em < 6) em = 6;
    LONG size = em <= 11 ? 13 : em + em / 7;
    PAPXFONT f = WebFont(fam, Bold, Italic, size);
    if (ActualHeight) *ActualHeight = f ? f->Ascent + f->Descent : size;
    return f ? f : Apxw.FontUi;
}

static VOID FontMetrics(GDI_FONT *gf)
{
    PAPXFONT f = gf->Font;
    gf->Ascent = f ? f->Ascent : 11;
    gf->Descent = f ? f->Descent : 3;
    if (gf->Descent < 0) gf->Descent = -gf->Descent;
    gf->Height = gf->Ascent + gf->Descent;
    LONG w = f ? FontMeasure(f, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ") : 52 * 6;
    gf->AvgWidth = (w + 26) / 52;
    gf->MaxWidth = f ? FontMeasure(f, "W") + 1 : 12;
}

HFONT WINAPI gdi32_CreateFontIndirectW(const LOGFONTW *lf)
{
    if (!lf) return NULL;
    PGDI_OBJ o;
    HFONT h = GdiNewObj(GO_FONT, &o);
    if (!h) return NULL;
    o->Font.Log = *lf;
    o->Font.Bold = lf->lfWeight >= 600;
    o->Font.Underline = lf->lfUnderline != 0;
    o->Font.StrikeOut = lf->lfStrikeOut != 0;
    LPCWSTR face = lf->lfFaceName;
    if ((lf->lfPitchAndFamily & 3) == 1 && !face[0]) face = L"Courier";
    if (((lf->lfPitchAndFamily >> 4) & 0xF) == 1 && !face[0]) face = L"Times";
    o->Font.Font = GdiPickFont(face, lf->lfHeight, o->Font.Bold, lf->lfItalic != 0, NULL);
    FontMetrics(&o->Font);
    return h;
}
HFONT WINAPI gdi32_CreateFontIndirectA(const LOGFONTA *lf)
{
    if (!lf) return NULL;
    LOGFONTW w;
    memcpy(&w, lf, FIELD_OFFSET(LOGFONTW, lfFaceName));
    W32AtoW(w.lfFaceName, LF_FACESIZE, lf->lfFaceName, -1);
    return gdi32_CreateFontIndirectW(&w);
}
HFONT WINAPI gdi32_CreateFontW(int h, int w, int esc, int orient, int weight, DWORD italic, DWORD underline, DWORD strike,
                               DWORD charset, DWORD outp, DWORD clip, DWORD quality, DWORD pitch, LPCWSTR face)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = h; lf.lfWidth = w; lf.lfEscapement = esc; lf.lfOrientation = orient; lf.lfWeight = weight;
    lf.lfItalic = (BYTE)italic; lf.lfUnderline = (BYTE)underline; lf.lfStrikeOut = (BYTE)strike; lf.lfCharSet = (BYTE)charset;
    lf.lfOutPrecision = (BYTE)outp; lf.lfClipPrecision = (BYTE)clip; lf.lfQuality = (BYTE)quality; lf.lfPitchAndFamily = (BYTE)pitch;
    if (face) wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1);
    return gdi32_CreateFontIndirectW(&lf);
}
HFONT WINAPI gdi32_CreateFontA(int h, int w, int esc, int orient, int weight, DWORD italic, DWORD underline, DWORD strike,
                               DWORD charset, DWORD outp, DWORD clip, DWORD quality, DWORD pitch, LPCSTR face)
{
    WCHAR f[LF_FACESIZE];
    if (face) W32AtoW(f, LF_FACESIZE, face, -1);
    return gdi32_CreateFontW(h, w, esc, orient, weight, italic, underline, strike, charset, outp, clip, quality, pitch, face ? f : NULL);
}
int WINAPI gdi32_AddFontResourceW(LPCWSTR f) { UNREFERENCED_PARAMETER(f); return 1; }
int WINAPI gdi32_AddFontResourceA(LPCSTR f) { UNREFERENCED_PARAMETER(f); return 1; }
int WINAPI gdi32_AddFontResourceExW(LPCWSTR f, DWORD fl, PVOID r) { UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(fl); UNREFERENCED_PARAMETER(r); return 1; }
BOOL WINAPI gdi32_RemoveFontResourceW(LPCWSTR f) { UNREFERENCED_PARAMETER(f); return TRUE; }
BOOL WINAPI gdi32_RemoveFontResourceA(LPCSTR f) { UNREFERENCED_PARAMETER(f); return TRUE; }
HANDLE WINAPI gdi32_AddFontMemResourceEx(PVOID p, DWORD n, PVOID r, DWORD *c) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(r); if (c) *c = 1; return (HANDLE)1; }

/* EnumFontFamilies: the three families ApexOS draws with, under Windows' names */
typedef int (CALLBACK *FONTENUMPROCW)(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM);
typedef int (CALLBACK *FONTENUMPROCA)(const LOGFONTA *, const TEXTMETRICA *, DWORD, LPARAM);
static PCWSTR const FontNames[] = { L"Arial", L"Courier New", L"MS Sans Serif", L"Tahoma", L"Times New Roman", L"Verdana", L"Courier", L"System" };
int WINAPI gdi32_EnumFontFamiliesExW(HDC hdc, LOGFONTW *Want, FONTENUMPROCW Fn, LPARAM lp, DWORD f)
{
    UNREFERENCED_PARAMETER(hdc); UNREFERENCED_PARAMETER(f);
    int r = 1;
    for (ULONG i = 0; i < ARRAYSIZE(FontNames) && r; i++) {
        if (Want && Want->lfFaceName[0] && _wcsicmp(Want->lfFaceName, FontNames[i])) continue;
        BYTE elf[512];          /* ENUMLOGFONTEXW: LOGFONTW + full name + style + script */
        memset(elf, 0, sizeof(elf));
        LOGFONTW *lf = (LOGFONTW *)elf;
        lf->lfHeight = 16; lf->lfWeight = FW_NORMAL; lf->lfCharSet = 0;
        lf->lfPitchAndFamily = (FontNames[i][0] == L'C') ? 0x31 : (FontNames[i][0] == L'T' && FontNames[i][1] == L'i') ? 0x12 : 0x22;
        wcscpy(lf->lfFaceName, FontNames[i]);
        wcscpy((PWCHAR)(elf + sizeof(LOGFONTW)), FontNames[i]);
        wcscpy((PWCHAR)(elf + sizeof(LOGFONTW) + 128), L"Regular");
        TEXTMETRICW tm;
        memset(&tm, 0, sizeof(tm));
        tm.tmHeight = 16; tm.tmAscent = 13; tm.tmDescent = 3; tm.tmAveCharWidth = 7; tm.tmMaxCharWidth = 14; tm.tmWeight = FW_NORMAL;
        tm.tmPitchAndFamily = 0x06 | (lf->lfPitchAndFamily & 0xF0); tm.tmLastChar = 0xFF; tm.tmDefaultChar = 0x1F; tm.tmBreakChar = 0x20;
        r = Fn(lf, &tm, 4 /* TRUETYPE_FONTTYPE */, lp);
    }
    return r;
}
int WINAPI gdi32_EnumFontFamiliesW(HDC hdc, LPCWSTR Family, FONTENUMPROCW Fn, LPARAM lp)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    if (Family) wcsncpy(lf.lfFaceName, Family, LF_FACESIZE - 1);
    return gdi32_EnumFontFamiliesExW(hdc, &lf, Fn, lp, 0);
}
typedef struct { FONTENUMPROCA Fn; LPARAM Lp; } ENUMA;
static int CALLBACK EnumToA(const LOGFONTW *w, const TEXTMETRICW *tw, DWORD t, LPARAM lp)
{
    ENUMA *e = (ENUMA *)lp;
    BYTE elf[512];
    memset(elf, 0, sizeof(elf));
    LOGFONTA *a = (LOGFONTA *)elf;
    memcpy(a, w, FIELD_OFFSET(LOGFONTA, lfFaceName));
    W32WtoA(a->lfFaceName, LF_FACESIZE, w->lfFaceName, -1);
    W32WtoA((PCHAR)(elf + sizeof(LOGFONTA)), 64, w->lfFaceName, -1);
    W32WtoA((PCHAR)(elf + sizeof(LOGFONTA) + 64), 32, L"Regular", -1);
    TEXTMETRICA ta;
    memcpy(&ta, tw, FIELD_OFFSET(TEXTMETRICA, tmFirstChar));
    ta.tmFirstChar = 0x20; ta.tmLastChar = 0xFF; ta.tmDefaultChar = 0x1F; ta.tmBreakChar = 0x20;
    ta.tmItalic = tw->tmItalic; ta.tmUnderlined = tw->tmUnderlined; ta.tmStruckOut = tw->tmStruckOut;
    ta.tmPitchAndFamily = tw->tmPitchAndFamily; ta.tmCharSet = tw->tmCharSet;
    return e->Fn(a, &ta, t, e->Lp);
}
int WINAPI gdi32_EnumFontFamiliesExA(HDC hdc, LOGFONTA *Want, FONTENUMPROCA Fn, LPARAM lp, DWORD f)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    if (Want) W32AtoW(lf.lfFaceName, LF_FACESIZE, Want->lfFaceName, -1);
    ENUMA e = { Fn, lp };
    return gdi32_EnumFontFamiliesExW(hdc, &lf, EnumToA, (LPARAM)&e, f);
}
int WINAPI gdi32_EnumFontFamiliesA(HDC hdc, LPCSTR Family, FONTENUMPROCA Fn, LPARAM lp)
{
    LOGFONTA lf;
    memset(&lf, 0, sizeof(lf));
    if (Family) strncpy(lf.lfFaceName, Family, LF_FACESIZE - 1);
    return gdi32_EnumFontFamiliesExA(hdc, &lf, Fn, lp, 0);
}
int WINAPI gdi32_EnumFontsW(HDC hdc, LPCWSTR f, FONTENUMPROCW Fn, LPARAM lp) { return gdi32_EnumFontFamiliesW(hdc, f, Fn, lp); }
int WINAPI gdi32_EnumFontsA(HDC hdc, LPCSTR f, FONTENUMPROCA Fn, LPARAM lp) { return gdi32_EnumFontFamiliesA(hdc, f, Fn, lp); }

/* ------------------------------------------------------------ bitmaps */
static LONG RowBytes(LONG Width, WORD Bpp) { return ((Width * Bpp + 31) / 32) * 4; }

static PSURFACE BitmapSurface(PGDI_OBJ b)
{
    PSURFACE *slot = SurfSlot(b);
    if (!*slot) *slot = GdiCreateSurface(MAX(b->Bitmap.Width, 1), MAX(b->Bitmap.Height, 1));
    return *slot;
}

/* the colour of a DIB pixel, from its bits */
static ULONG DibPixel(const GDI_BITMAP *b, const UCHAR *row, LONG x)
{
    switch (b->Bpp) {
    case 1: { ULONG i = (row[x >> 3] >> (7 - (x & 7))) & 1; RGBQUAD q = b->Colors[i]; return RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); }
    case 4: { ULONG i = (row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15; RGBQUAD q = b->Colors[i]; return RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); }
    case 8: { RGBQUAD q = b->Colors[row[x]]; return RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); }
    case 16: {
        USHORT v = ((const USHORT *)row)[x];
        if (b->Masks[1] == 0x07E0) return RGB((v >> 11) << 3 | (v >> 13), ((v >> 5) & 63) << 2 | ((v >> 9) & 3), (v & 31) << 3 | ((v >> 2) & 7));
        return RGB(((v >> 10) & 31) << 3 | ((v >> 12) & 7), ((v >> 5) & 31) << 3 | ((v >> 7) & 7), (v & 31) << 3 | ((v >> 2) & 7));
    }
    case 24: { const UCHAR *p = row + x * 3; return RGB(p[2], p[1], p[0]); }
    default: return ((const ULONG *)row)[x] | 0xFF000000u;
    }
}

static UCHAR NearestIndex(const GDI_BITMAP *b, ULONG c)
{
    LONG best = 0x7FFFFFFF;
    UCHAR bi = 0;
    for (ULONG i = 0; i < b->ColorCount; i++) {
        LONG dr = (LONG)GetR(c) - b->Colors[i].rgbRed, dg = (LONG)GetG(c) - b->Colors[i].rgbGreen, db = (LONG)GetB(c) - b->Colors[i].rgbBlue;
        LONG d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < best) { best = d; bi = (UCHAR)i; if (!d) break; }
    }
    return bi;
}

static VOID SetDibPixel(GDI_BITMAP *b, UCHAR *row, LONG x, ULONG c)
{
    switch (b->Bpp) {
    case 1: { UCHAR i = NearestIndex(b, c); if (i) row[x >> 3] |= 0x80 >> (x & 7); else row[x >> 3] &= ~(0x80 >> (x & 7)); break; }
    case 4: { UCHAR i = NearestIndex(b, c); if (x & 1) row[x >> 1] = (row[x >> 1] & 0xF0) | i; else row[x >> 1] = (row[x >> 1] & 0x0F) | (i << 4); break; }
    case 8: row[x] = NearestIndex(b, c); break;
    case 16:
        if (b->Masks[1] == 0x07E0) ((USHORT *)row)[x] = (USHORT)(((GetR(c) >> 3) << 11) | ((GetG(c) >> 2) << 5) | (GetB(c) >> 3));
        else ((USHORT *)row)[x] = (USHORT)(((GetR(c) >> 3) << 10) | ((GetG(c) >> 3) << 5) | (GetB(c) >> 3));
        break;
    case 24: { UCHAR *p = row + x * 3; p[0] = GetB(c); p[1] = GetG(c); p[2] = GetR(c); break; }
    default: ((ULONG *)row)[x] = c & 0x00FFFFFF; break;
    }
}

static PUCHAR DibRow(const GDI_BITMAP *b, LONG y)
{
    return b->Bits + (b->TopDown ? y : b->Height - 1 - y) * b->Stride;
}

/* a DIB section's pixels into its surface, for a rectangle (NULL = all) */
VOID GdiDibToSurface(PGDI_OBJ bo, const RECT *r)
{
    GDI_BITMAP *b = &bo->Bitmap;
    if (!b->DibSection || !b->Bits) return;
    PSURFACE s = BitmapSurface(bo);
    if (!s) return;
    RECT a = { 0, 0, b->Width, b->Height }, c;
    if (r) { if (!IntersectRect(&c, &a, r)) return; } else c = a;
    for (LONG y = c.top; y < c.bottom; y++) {
        PUCHAR row = DibRow(b, y);
        PULONG out = s->Bits + y * s->Stride;
        if (b->Bpp == 32) memcpy(out + c.left, (PULONG)row + c.left, (c.right - c.left) * 4);   /* alpha kept for AlphaBlend */
        else for (LONG x = c.left; x < c.right; x++) out[x] = DibPixel(b, row, x);
    }
}

VOID GdiSurfaceToDib(PGDI_OBJ bo, const RECT *r)
{
    GDI_BITMAP *b = &bo->Bitmap;
    if (!b->DibSection || !b->Bits) return;
    PSURFACE s = *SurfSlot(bo);
    if (!s) return;
    RECT a = { 0, 0, b->Width, b->Height }, c;
    if (r) { if (!IntersectRect(&c, &a, r)) return; } else c = a;
    for (LONG y = c.top; y < c.bottom; y++) {
        PUCHAR row = DibRow(b, y);
        PULONG in = s->Bits + y * s->Stride;
        if (b->Bpp == 32) memcpy((PULONG)row + c.left, in + c.left, (c.right - c.left) * 4);
        else for (LONG x = c.left; x < c.right; x++) SetDibPixel(b, row, x, in[x]);
    }
}

static HBITMAP NewBitmap(LONG w, LONG h, WORD bpp, PGDI_OBJ *Out)
{
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    PGDI_OBJ o;
    HBITMAP hb = GdiNewObj(GO_BITMAP, &o);
    if (!hb) return NULL;
    o->Bitmap.Width = w;
    o->Bitmap.Height = h;
    o->Bitmap.Bpp = bpp;
    o->Bitmap.Stride = RowBytes(w, bpp);
    PSURFACE s = BitmapSurface(o);
    if (!s) { gdi32_DeleteObject(hb); W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    /* new bitmaps are black, like Windows' */
    for (LONG y = 0; y < h; y++) for (LONG x = 0; x < w; x++) s->Bits[y * s->Stride + x] = 0xFF000000u;
    if (Out) *Out = o;
    return hb;
}

PSURFACE GdiBitmapSurface(PGDI_OBJ b) { return BitmapSurface(b); }

/* bits in Windows' "device-dependent" layout: rows of RowBytes rounded to 16 bits (CreateBitmap) */
static VOID SetDdbBits(PGDI_OBJ o, const VOID *bits, LONG bpp)
{
    PSURFACE s = BitmapSurface(o);
    LONG w = o->Bitmap.Width, h = o->Bitmap.Height, stride = ((w * bpp + 15) / 16) * 2;
    const UCHAR *p = bits;
    for (LONG y = 0; y < h; y++, p += stride) {
        PULONG out = s->Bits + y * s->Stride;
        for (LONG x = 0; x < w; x++) {
            ULONG c;
            if (bpp == 1) c = ((p[x >> 3] >> (7 - (x & 7))) & 1) ? 0xFFFFFFFFu : 0xFF000000u;
            else if (bpp == 4 || bpp == 8) { ULONG i = bpp == 8 ? p[x] : (p[x >> 1] >> ((x & 1) ? 0 : 4)) & 15; c = RGB(i * 17, i * 17, i * 17); }
            else if (bpp == 16) { USHORT v = ((const USHORT *)p)[x]; c = RGB((v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3); }
            else if (bpp == 24) c = RGB(p[x * 3 + 2], p[x * 3 + 1], p[x * 3]);
            else c = ((const ULONG *)p)[x] | 0xFF000000u;
            out[x] = c;
        }
    }
}

HBITMAP WINAPI gdi32_CreateBitmap(int w, int h, UINT planes, UINT bpp, const VOID *bits)
{
    UNREFERENCED_PARAMETER(planes);
    PGDI_OBJ o;
    WORD b = bpp <= 1 ? 1 : bpp <= 4 ? 4 : bpp <= 8 ? 8 : bpp <= 16 ? 16 : bpp <= 24 ? 24 : 32;
    if (w == 0 || h == 0) { w = 1; h = 1; b = 1; }
    HBITMAP hb = NewBitmap(w, h, b, &o);
    if (!hb) return NULL;
    if (b == 1) { o->Bitmap.Colors[1].rgbRed = o->Bitmap.Colors[1].rgbGreen = o->Bitmap.Colors[1].rgbBlue = 255; o->Bitmap.ColorCount = 2; }
    if (bits) SetDdbBits(o, bits, b);
    return hb;
}
HBITMAP WINAPI gdi32_CreateBitmapIndirect(const BITMAP *bm) { return gdi32_CreateBitmap(bm->bmWidth, bm->bmHeight, bm->bmPlanes, bm->bmBitsPixel, bm->bmBits); }
HBITMAP WINAPI gdi32_CreateCompatibleBitmap(HDC hdc, int w, int h)
{
    PGDI_DC dc = GdiDc(hdc);
    /* compatible with a memory DC means like the bitmap in it (a mono one stays mono) */
    if (dc && dc->Memory && dc->Bitmap && dc->Bitmap->Bitmap.Bpp == 1) return gdi32_CreateBitmap(w, h, 1, 1, NULL);
    if (w <= 0 || h <= 0) return gdi32_CreateBitmap(1, 1, 1, 1, NULL);
    return NewBitmap(w, h, 32, NULL);
}
HBITMAP WINAPI gdi32_CreateDiscardableBitmap(HDC hdc, int w, int h) { return gdi32_CreateCompatibleBitmap(hdc, w, h); }

static PGDI_OBJ CopyBitmapObj(PGDI_OBJ src)
{
    PGDI_OBJ o;
    HBITMAP h = NewBitmap(src->Bitmap.Width, src->Bitmap.Height, src->Bitmap.Bpp == 1 ? 1 : 32, &o);
    if (!h) return NULL;
    GdiDibToSurface(src, NULL);
    PSURFACE a = BitmapSurface(src), b = BitmapSurface(o);
    if (a && b) for (LONG y = 0; y < b->Height; y++) memcpy(b->Bits + y * b->Stride, a->Bits + y * a->Stride, b->Width * 4);
    o->Pid = 0;
    return o;
}

/* a DIB's header: BITMAPINFOHEADER or the old BITMAPCOREHEADER */
static BOOLEAN ReadDibHeader(const VOID *Info, LONG *w, LONG *h, WORD *bpp, DWORD *comp, ULONG *ncolors, const UCHAR **colors, ULONG *colorSize, DWORD *masks)
{
    const BITMAPINFOHEADER *bi = Info;
    if (!bi) return FALSE;
    if (bi->biSize == sizeof(BITMAPCOREHEADER)) {
        const BITMAPCOREHEADER *bc = Info;
        *w = bc->bcWidth; *h = bc->bcHeight; *bpp = bc->bcBitCount; *comp = BI_RGB;
        *ncolors = *bpp <= 8 ? 1u << *bpp : 0;
        *colors = (const UCHAR *)Info + bc->bcSize;
        *colorSize = 3;
        return TRUE;
    }
    if (bi->biSize < 40) return FALSE;
    *w = bi->biWidth; *h = bi->biHeight; *bpp = bi->biBitCount; *comp = bi->biCompression;
    *ncolors = bi->biClrUsed ? bi->biClrUsed : (*bpp <= 8 ? 1u << *bpp : 0);
    if (*ncolors > 256) *ncolors = 256;
    *colors = (const UCHAR *)Info + bi->biSize;
    *colorSize = 4;
    if (*comp == BI_BITFIELDS && masks) {
        const DWORD *m = (const DWORD *)((const UCHAR *)Info + bi->biSize);
        masks[0] = m[0]; masks[1] = m[1]; masks[2] = m[2];
        if (bi->biSize == 40) *colors += 12;
    } else if (masks) {
        if (*bpp == 16) { masks[0] = 0x7C00; masks[1] = 0x03E0; masks[2] = 0x001F; }
        else { masks[0] = 0xFF0000; masks[1] = 0xFF00; masks[2] = 0xFF; }
    }
    return TRUE;
}

/* the colour table: RGBQUADs, or indexes into the DC's palette (DIB_PAL_COLORS) */
static VOID LoadColors(GDI_BITMAP *b, const UCHAR *colors, ULONG n, ULONG size, UINT Usage, PGDI_DC dc)
{
    b->ColorCount = n;
    for (ULONG i = 0; i < n && i < 256; i++) {
        if (Usage == DIB_PAL_COLORS) {
            USHORT idx = ((const USHORT *)colors)[i];
            PGDI_OBJ pal = dc && dc->Palette ? dc->Palette : GdiObj(Stock[DEFAULT_PALETTE]);
            PALETTEENTRY e = pal && idx < pal->Pal.Count ? pal->Pal.Entries[idx] : (PALETTEENTRY){ 0, 0, 0, 0 };
            b->Colors[i].rgbRed = e.peRed; b->Colors[i].rgbGreen = e.peGreen; b->Colors[i].rgbBlue = e.peBlue;
        } else {
            b->Colors[i].rgbBlue = colors[i * size];
            b->Colors[i].rgbGreen = colors[i * size + 1];
            b->Colors[i].rgbRed = colors[i * size + 2];
        }
    }
}

/* RLE8 / RLE4 into plain rows (bottom-up), returning a pool buffer */
static PUCHAR DecodeRle(const UCHAR *src, ULONG srcSize, LONG w, LONG h, WORD bpp)
{
    LONG stride = RowBytes(w, bpp);
    PUCHAR out = ExAllocatePoolZero(NonPagedPool, stride * h + 16, 'eR23');
    if (!out) return NULL;
    LONG x = 0, y = 0;
    const UCHAR *p = src, *end = src + (srcSize ? srcSize : 0x7FFFFFF);
#define PUT(v) do { if (x < w && y < h) { if (bpp == 8) out[y * stride + x] = (v); else { UCHAR *q = out + y * stride + x / 2; if (x & 1) *q = (*q & 0xF0) | ((v) & 15); else *q = (*q & 0x0F) | ((v) << 4); } } x++; } while (0)
    while (p + 1 < end && y < h) {
        UCHAR n = p[0], v = p[1];
        p += 2;
        if (n) {
            for (UCHAR k = 0; k < n; k++) PUT(bpp == 8 ? v : (k & 1 ? v & 15 : v >> 4));
        } else if (v == 0) { x = 0; y++; }
        else if (v == 1) break;
        else if (v == 2) { if (p + 1 >= end) break; x += p[0]; y += p[1]; p += 2; }
        else {
            for (UCHAR k = 0; k < v; k++) PUT(bpp == 8 ? p[k] : (k & 1 ? p[k / 2] & 15 : p[k / 2] >> 4));
            ULONG used = bpp == 8 ? v : (v + 1) / 2;
            p += (used + 1) & ~1u;
        }
    }
#undef PUT
    return out;
}

/* a DIB (header, colours, bits) into a new 32-bit bitmap */
HBITMAP GdiBitmapFromDib(const BITMAPINFO *bi, const VOID *Bits, UINT Usage)
{
    LONG w, h;
    WORD bpp;
    DWORD comp, masks[3];
    ULONG nc, cs;
    const UCHAR *colors;
    if (!ReadDibHeader(bi, &w, &h, &bpp, &comp, &nc, &colors, &cs, masks)) return NULL;
    BOOLEAN topDown = h < 0;
    if (h < 0) h = -h;
    if (!Bits) Bits = colors + nc * (Usage == DIB_PAL_COLORS ? 2 : cs);
    PGDI_OBJ o;
    HBITMAP hb = NewBitmap(w, h, bpp == 1 ? 1 : 32, &o);
    if (!hb) return NULL;
    GDI_BITMAP tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.Width = w; tmp.Height = h; tmp.Bpp = bpp; tmp.TopDown = topDown;
    tmp.Stride = RowBytes(w, bpp);
    memcpy(tmp.Masks, masks, sizeof(masks));
    LoadColors(&tmp, colors, nc, cs, Usage, NULL);
    PUCHAR rle = NULL;
    if (comp == BI_RLE8 || comp == BI_RLE4) {
        rle = DecodeRle(Bits, bi->bmiHeader.biSizeImage, w, h, bpp);
        tmp.Bits = rle;
        tmp.TopDown = FALSE;
    } else tmp.Bits = (PUCHAR)Bits;
    if (bpp == 1) { o->Bitmap.Colors[0] = tmp.Colors[0]; o->Bitmap.Colors[1] = tmp.Colors[1]; o->Bitmap.ColorCount = 2; }
    PSURFACE s = BitmapSurface(o);
    if (tmp.Bits && s)
        for (LONG y = 0; y < h; y++) {
            PUCHAR row = DibRow(&tmp, y);
            for (LONG x = 0; x < w; x++) {
                ULONG c = DibPixel(&tmp, row, x);
                /* a mono bitmap made from a DIB keeps black and white only */
                if (bpp == 1) c = (((row[x >> 3] >> (7 - (x & 7))) & 1) ? 0xFFFFFFFFu : 0xFF000000u);
                s->Bits[y * s->Stride + x] = c;
            }
        }
    if (rle) ExFreePool(rle);
    return hb;
}

#define CBM_INIT 4
HBITMAP WINAPI gdi32_CreateDIBitmap(HDC hdc, const BITMAPINFOHEADER *hdr, DWORD Init, const VOID *Bits, const BITMAPINFO *bi, UINT Usage)
{
    if (Init & CBM_INIT) {
        if (!bi) return NULL;
        HBITMAP h = GdiBitmapFromDib(bi, Bits, Usage);
        /* the result is "compatible with the DC": colour, even from a mono DIB, unless the DC is mono */
        PGDI_OBJ b = GdiObjType(h, GO_BITMAP);
        PGDI_DC dc = GdiDc(hdc);
        if (b && b->Bitmap.Bpp == 1 && !(dc && dc->Memory && dc->Bitmap && dc->Bitmap->Bitmap.Bpp == 1)) b->Bitmap.Bpp = 32;
        return h;
    }
    LONG w = hdr->biWidth, h = hdr->biHeight < 0 ? -hdr->biHeight : hdr->biHeight;
    return gdi32_CreateCompatibleBitmap(hdc, w, h);
}

HBITMAP WINAPI gdi32_CreateDIBSection(HDC hdc, const BITMAPINFO *bi, UINT Usage, PVOID *BitsOut, HANDLE Section, DWORD Offset)
{
    UNREFERENCED_PARAMETER(Section); UNREFERENCED_PARAMETER(Offset);
    LONG w, h;
    WORD bpp;
    DWORD comp, masks[3];
    ULONG nc, cs;
    const UCHAR *colors;
    if (BitsOut) *BitsOut = NULL;
    if (!ReadDibHeader(bi, &w, &h, &bpp, &comp, &nc, &colors, &cs, masks)) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    if (comp != BI_RGB && comp != BI_BITFIELDS) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    BOOLEAN topDown = h < 0;
    if (h < 0) h = -h;
    PGDI_OBJ o;
    HBITMAP hb = NewBitmap(w, h, bpp, &o);
    if (!hb) return NULL;
    GDI_BITMAP *b = &o->Bitmap;
    b->DibSection = TRUE;
    b->TopDown = topDown;
    b->Stride = RowBytes(w, bpp);
    memcpy(b->Masks, masks, sizeof(masks));
    LoadColors(b, colors, nc, cs, Usage, GdiDc(hdc));
    /* the pixels live in the program's memory, where it can reach them */
    ULONG bytes = ALIGN_UP(b->Stride * h, PAGE_SIZE);
    b->Bits = W32VirtualAlloc(W32CurrentProcess(), 0, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!b->Bits) { gdi32_DeleteObject(hb); W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    b->OwnBits = TRUE;
    if (BitsOut) *BitsOut = b->Bits;
    return hb;
}

LONG WINAPI gdi32_GetBitmapBits(HBITMAP hb, LONG Count, LPVOID Out)
{
    PGDI_OBJ o = GdiObjType(hb, GO_BITMAP);
    if (!o) return 0;
    GDI_BITMAP *b = &o->Bitmap;
    LONG bpp = b->Bpp == 1 ? 1 : 32;
    LONG stride = ((b->Width * bpp + 15) / 16) * 2, total = stride * b->Height;
    if (!Out) return total;
    GdiDibToSurface(o, NULL);
    PSURFACE s = BitmapSurface(o);
    PUCHAR p = Out;
    LONG n = MIN(Count, total);
    memset(Out, 0, n);
    for (LONG y = 0; y < b->Height && (y + 1) * stride <= n; y++, p += stride)
        for (LONG x = 0; x < b->Width; x++) {
            ULONG c = s->Bits[y * s->Stride + x];
            if (bpp == 1) { if ((c & 0xFFFFFF) == 0xFFFFFF) p[x >> 3] |= 0x80 >> (x & 7); }
            else ((PULONG)p)[x] = c & 0xFFFFFF;
        }
    return n;
}
LONG WINAPI gdi32_SetBitmapBits(HBITMAP hb, DWORD Count, const VOID *Bits)
{
    PGDI_OBJ o = GdiObjType(hb, GO_BITMAP);
    if (!o || !Bits) return 0;
    SetDdbBits(o, Bits, o->Bitmap.Bpp == 1 ? 1 : 32);
    GdiSurfaceToDib(o, NULL);
    return Count;
}

int WINAPI gdi32_GetDIBits(HDC hdc, HBITMAP hb, UINT Start, UINT Lines, LPVOID Bits, BITMAPINFO *bi, UINT Usage)
{
    PGDI_OBJ o = GdiObjType(hb, GO_BITMAP);
    if (!o || !bi) return 0;
    GDI_BITMAP *b = &o->Bitmap;
    BITMAPINFOHEADER *h = &bi->bmiHeader;
    if (h->biSize < sizeof(BITMAPINFOHEADER) && h->biSize != sizeof(BITMAPCOREHEADER)) return 0;
    if (!h->biBitCount || !Bits) {
        /* describe the bitmap */
        if (h->biSize == sizeof(BITMAPCOREHEADER)) return 0;
        BOOLEAN askColors = h->biBitCount != 0;
        WORD bpp = askColors ? h->biBitCount : (b->Bpp == 1 ? 1 : b->DibSection ? b->Bpp : 32);
        h->biWidth = b->Width;
        h->biHeight = b->TopDown && b->DibSection ? -b->Height : b->Height;
        h->biPlanes = 1;
        h->biBitCount = bpp;
        h->biCompression = BI_RGB;
        h->biSizeImage = RowBytes(b->Width, bpp) * b->Height;
        h->biClrUsed = 0;
        if (bpp <= 8) {
            ULONG n = 1u << bpp;
            for (ULONG i = 0; i < n; i++) {
                RGBQUAD q = { 0, 0, 0, 0 };
                if (b->Bpp <= 8 && i < b->ColorCount) q = b->Colors[i];
                else if (bpp == 1) q.rgbRed = q.rgbGreen = q.rgbBlue = i ? 255 : 0;
                bi->bmiColors[i] = q;
            }
        }
        return b->Height;
    }
    LONG w = h->biWidth, hh = h->biHeight < 0 ? -h->biHeight : h->biHeight;
    BOOLEAN top = h->biHeight < 0;
    WORD bpp = h->biBitCount;
    GDI_BITMAP out;
    memset(&out, 0, sizeof(out));
    out.Width = w; out.Height = hh; out.Bpp = bpp; out.TopDown = top; out.Stride = RowBytes(w, bpp); out.Bits = Bits;
    if (h->biCompression == BI_BITFIELDS) { DWORD *m = (DWORD *)bi->bmiColors; memcpy(out.Masks, m, 12); }
    else if (bpp == 16) { out.Masks[0] = 0x7C00; out.Masks[1] = 0x03E0; out.Masks[2] = 0x1F; }
    /* the colour table for indexed formats: the bitmap's own, or a standard one */
    if (bpp <= 8) {
        ULONG n = 1u << bpp;
        out.ColorCount = n;
        for (ULONG i = 0; i < n; i++) {
            RGBQUAD q = { 0, 0, 0, 0 };
            if (b->Bpp <= 8 && i < b->ColorCount) q = b->Colors[i];
            else if (bpp == 1) q.rgbRed = q.rgbGreen = q.rgbBlue = i ? 255 : 0;
            else if (bpp == 4) { static const BYTE v4[16][3] = {{0,0,0},{128,0,0},{0,128,0},{128,128,0},{0,0,128},{128,0,128},{0,128,128},{128,128,128},{192,192,192},{255,0,0},{0,255,0},{255,255,0},{0,0,255},{255,0,255},{0,255,255},{255,255,255}}; q.rgbRed = v4[i][0]; q.rgbGreen = v4[i][1]; q.rgbBlue = v4[i][2]; }
            else { q.rgbRed = (BYTE)((i >> 5) * 255 / 7); q.rgbGreen = (BYTE)(((i >> 2) & 7) * 255 / 7); q.rgbBlue = (BYTE)((i & 3) * 255 / 3); }
            out.Colors[i] = q;
            if (Usage == DIB_RGB_COLORS) bi->bmiColors[i] = q;
        }
    }
    GdiDibToSurface(o, NULL);
    PSURFACE s = BitmapSurface(o);
    UINT done = 0;
    for (UINT k = 0; k < Lines; k++) {
        LONG dy = (LONG)(Start + k);                        /* in DIB scan order: 0 = bottom (for bottom-up) */
        if (dy >= hh) break;
        LONG srcY = top ? dy : b->Height - 1 - dy;
        if (srcY < 0 || srcY >= b->Height) continue;
        PUCHAR row = (PUCHAR)Bits + (LONG)k * out.Stride;
        for (LONG x = 0; x < w && x < b->Width; x++) SetDibPixel(&out, row, x, s->Bits[srcY * s->Stride + x]);
        done++;
    }
    UNREFERENCED_PARAMETER(hdc);
    return (int)done;
}

int WINAPI gdi32_SetDIBits(HDC hdc, HBITMAP hb, UINT Start, UINT Lines, const VOID *Bits, const BITMAPINFO *bi, UINT Usage)
{
    PGDI_OBJ o = GdiObjType(hb, GO_BITMAP);
    if (!o || !bi || !Bits) return 0;
    LONG w, h;
    WORD bpp;
    DWORD comp, masks[3];
    ULONG nc, cs;
    const UCHAR *colors;
    if (!ReadDibHeader(bi, &w, &h, &bpp, &comp, &nc, &colors, &cs, masks)) return 0;
    BOOLEAN top = h < 0;
    if (h < 0) h = -h;
    GDI_BITMAP in;
    memset(&in, 0, sizeof(in));
    in.Width = w; in.Height = h; in.Bpp = bpp; in.Stride = RowBytes(w, bpp); in.Bits = (PUCHAR)Bits;
    memcpy(in.Masks, masks, sizeof(masks));
    LoadColors(&in, colors, nc, cs, Usage, GdiDc(hdc));
    PUCHAR rle = NULL;
    if (comp == BI_RLE8 || comp == BI_RLE4) { rle = DecodeRle(Bits, bi->bmiHeader.biSizeImage, w, h, bpp); in.Bits = rle; Start = 0; Lines = h; top = FALSE; }
    PSURFACE s = BitmapSurface(o);
    GDI_BITMAP *b = &o->Bitmap;
    UINT done = 0;
    for (UINT k = 0; k < Lines && in.Bits; k++) {
        LONG sy = (LONG)(Start + k);
        if (sy >= h) break;
        LONG dstY = top ? sy : b->Height - 1 - sy;
        if (dstY < 0 || dstY >= b->Height) continue;
        PUCHAR row = in.Bits + (LONG)k * in.Stride;
        if (rle) row = in.Bits + sy * in.Stride;
        for (LONG x = 0; x < w && x < b->Width; x++) {
            ULONG c = DibPixel(&in, row, x);
            if (b->Bpp == 1) c = ((c & 0xFFFFFF) == 0xFFFFFF || (GetR(c) + GetG(c) + GetB(c)) >= 384) ? 0xFFFFFFFFu : 0xFF000000u;
            s->Bits[dstY * s->Stride + x] = c;
        }
        done++;
    }
    if (rle) ExFreePool(rle);
    GdiSurfaceToDib(o, NULL);
    return (int)done;
}

UINT WINAPI gdi32_GetDIBColorTable(HDC hdc, UINT Start, UINT n, RGBQUAD *q)
{
    PGDI_DC dc = GdiDc(hdc);
    if (!dc || !dc->Bitmap) return 0;
    GDI_BITMAP *b = &dc->Bitmap->Bitmap;
    UINT k = 0;
    for (; k < n && Start + k < b->ColorCount; k++) q[k] = b->Colors[Start + k];
    return k;
}
UINT WINAPI gdi32_SetDIBColorTable(HDC hdc, UINT Start, UINT n, const RGBQUAD *q)
{
    PGDI_DC dc = GdiDc(hdc);
    if (!dc || !dc->Bitmap) return 0;
    GDI_BITMAP *b = &dc->Bitmap->Bitmap;
    UINT k = 0;
    for (; k < n && Start + k < 256 && Start + k < (1u << MIN(b->Bpp, (WORD)8)); k++) b->Colors[Start + k] = q[k];
    if (Start + k > b->ColorCount) b->ColorCount = Start + k;
    return k;
}

BOOL WINAPI gdi32_GetBitmapDimensionEx(HBITMAP h, LPSIZE s) { UNREFERENCED_PARAMETER(h); s->cx = s->cy = 0; return TRUE; }
BOOL WINAPI gdi32_SetBitmapDimensionEx(HBITMAP h, int x, int y, LPSIZE s) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); if (s) s->cx = s->cy = 0; return TRUE; }

/* a 32-bit copy of a bitmap (the user32 side: icons, the clipboard) */
PSURFACE GdiBitmapToSurface(PGDI_OBJ bmp)
{
    if (!bmp || bmp->Type != GO_BITMAP) return NULL;
    GdiDibToSurface(bmp, NULL);
    PSURFACE a = BitmapSurface(bmp);
    PSURFACE s = a ? GdiCreateSurface(a->Width, a->Height) : NULL;
    if (s) for (LONG y = 0; y < s->Height; y++) memcpy(s->Bits + y * s->Stride, a->Bits + y * a->Stride, s->Width * 4);
    return s;
}

/* ------------------------------------------------------------ regions */
static PGDI_OBJ NewRgn(HRGN *Out)
{
    PGDI_OBJ o;
    *Out = GdiNewObj(GO_REGION, &o);
    return *Out ? o : NULL;
}

static VOID RgnSet(GDI_REGION *r, const RECT *rects, ULONG n)
{
    RECT *nr = n ? ExAllocatePoolWithTag(NonPagedPool, n * sizeof(RECT), 'gR23') : NULL;
    ULONG k = 0;
    for (ULONG i = 0; i < n && nr; i++) if (!RectEmpty(&rects[i])) nr[k++] = rects[i];
    if (r->Rects) ExFreePool(r->Rects);
    r->Rects = nr;
    r->Count = k;
    r->Bounds = (RECT){ 0, 0, 0, 0 };
    for (ULONG i = 0; i < k; i++) { if (!i) r->Bounds = nr[0]; else UnionRect(&r->Bounds, &nr[i]); }
}

/* a growing list of rectangles */
typedef struct { RECT *R; ULONG N, Cap; } RLIST;
static VOID RAdd(RLIST *l, RECT r)
{
    if (RectEmpty(&r)) return;
    if (l->N == l->Cap) {
        ULONG cap = l->Cap ? l->Cap * 2 : 16;
        RECT *n = ExAllocatePoolWithTag(NonPagedPool, cap * sizeof(RECT), 'gR23');
        if (!n) return;
        if (l->R) { memcpy(n, l->R, l->N * sizeof(RECT)); ExFreePool(l->R); }
        l->R = n;
        l->Cap = cap;
    }
    l->R[l->N++] = r;
}

static VOID RSubtract(RLIST *out, RECT a, RECT b)
{
    RECT i;
    if (!IntersectRect(&i, &a, &b)) { RAdd(out, a); return; }
    RAdd(out, (RECT){ a.left, a.top, a.right, i.top });
    RAdd(out, (RECT){ a.left, i.bottom, a.right, a.bottom });
    RAdd(out, (RECT){ a.left, i.top, i.left, i.bottom });
    RAdd(out, (RECT){ i.right, i.top, a.right, i.bottom });
}

static VOID RgnSubtractList(RLIST *Out, const RECT *A, ULONG na, const RECT *B, ULONG nb)
{
    RLIST cur = { 0 };
    for (ULONG i = 0; i < na; i++) RAdd(&cur, A[i]);
    for (ULONG j = 0; j < nb; j++) {
        RLIST next = { 0 };
        for (ULONG i = 0; i < cur.N; i++) RSubtract(&next, cur.R[i], B[j]);
        if (cur.R) ExFreePool(cur.R);
        cur = next;
    }
    *Out = cur;
}

int GdiCombine(GDI_REGION *Dst, const GDI_REGION *A, const GDI_REGION *B, int Mode)
{
    RLIST out = { 0 };
    switch (Mode) {
    case RGN_COPY: for (ULONG i = 0; i < A->Count; i++) RAdd(&out, A->Rects[i]); break;
    case RGN_AND:
        for (ULONG i = 0; i < A->Count; i++)
            for (ULONG j = 0; j < B->Count; j++) { RECT r; if (IntersectRect(&r, &A->Rects[i], &B->Rects[j])) RAdd(&out, r); }
        break;
    case RGN_OR: case RGN_XOR: case RGN_DIFF: {
        RLIST ab;
        RgnSubtractList(&ab, A->Rects, A->Count, B->Rects, B->Count);
        if (Mode == RGN_DIFF) { out = ab; break; }
        if (Mode == RGN_OR) {
            out = ab;
            for (ULONG j = 0; j < B->Count; j++) RAdd(&out, B->Rects[j]);
            break;
        }
        RLIST ba;
        RgnSubtractList(&ba, B->Rects, B->Count, A->Rects, A->Count);
        out = ab;
        for (ULONG j = 0; j < ba.N; j++) RAdd(&out, ba.R[j]);
        if (ba.R) ExFreePool(ba.R);
        break;
    }
    }
    RgnSet(Dst, out.R, out.N);
    if (out.R) ExFreePool(out.R);
    return Dst->Count == 0 ? NULLREGION : Dst->Count == 1 ? SIMPLEREGION : COMPLEXREGION;
}

HRGN WINAPI gdi32_CreateRectRgn(int l, int t, int r, int b)
{
    HRGN h;
    PGDI_OBJ o = NewRgn(&h);
    if (!o) return NULL;
    RECT rc = { MIN(l, r), MIN(t, b), MAX(l, r), MAX(t, b) };
    RgnSet(&o->Rgn, &rc, 1);
    return h;
}
HRGN WINAPI gdi32_CreateRectRgnIndirect(const RECT *r) { return gdi32_CreateRectRgn(r->left, r->top, r->right, r->bottom); }

/* shapes become rows of rectangles */
static HRGN RowsRgn(LONG top, LONG bottom, VOID (*Span)(PVOID ctx, LONG y, LONG *x0, LONG *x1), PVOID ctx)
{
    RLIST l = { 0 };
    for (LONG y = top; y < bottom; y++) {
        LONG a, b;
        Span(ctx, y, &a, &b);
        if (b > a) {
            /* merge with the row above when it has the same span */
            if (l.N && l.R[l.N - 1].bottom == y && l.R[l.N - 1].left == a && l.R[l.N - 1].right == b) l.R[l.N - 1].bottom++;
            else RAdd(&l, (RECT){ a, y, b, y + 1 });
        }
    }
    HRGN h;
    PGDI_OBJ o = NewRgn(&h);
    if (o) RgnSet(&o->Rgn, l.R, l.N);
    if (l.R) ExFreePool(l.R);
    return h;
}

typedef struct { LONG l, t, r, b, rw, rh; } ELL;
static ULONG ISqrt(ULONGLONG v) { ULONGLONG r = 0, b = 1ULL << 62; while (b > v) b >>= 2; while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; } return (ULONG)r; }
static VOID EllSpan(PVOID c, LONG y, LONG *x0, LONG *x1)
{
    ELL *e = c;
    /* a rounded rectangle; an ellipse is one with the whole size as the corners */
    LONG rx = e->rw / 2, ry = e->rh / 2;
    LONG dy = 0;
    if (y < e->t + ry) dy = e->t + ry - y;
    else if (y >= e->b - ry) dy = y - (e->b - ry) + 1;
    LONG inset = 0;
    if (dy > 0 && ry > 0) {
        LONGLONG ddy = (LONGLONG)dy * 2 - 1;
        LONGLONG q = (LONGLONG)ry * ry * 4 - ddy * ddy;
        if (q < 0) { *x0 = *x1 = 0; return; }
        LONG w = (LONG)((ULONGLONG)rx * ISqrt((ULONGLONG)q) / (ULONG)MAX(ry * 2, 1));
        inset = rx - w;
    }
    *x0 = e->l + inset;
    *x1 = e->r - inset;
}
HRGN WINAPI gdi32_CreateRoundRectRgn(int l, int t, int r, int b, int w, int h)
{
    ELL e = { l, t, r, b, MIN(w, r - l), MIN(h, b - t) };
    return RowsRgn(t, b, EllSpan, &e);
}
HRGN WINAPI gdi32_CreateEllipticRgn(int l, int t, int r, int b) { return gdi32_CreateRoundRectRgn(l, t, r, b, r - l, b - t); }
HRGN WINAPI gdi32_CreateEllipticRgnIndirect(const RECT *r) { return gdi32_CreateEllipticRgn(r->left, r->top, r->right, r->bottom); }

typedef struct { const POINT *P; const INT *Counts; int Polys; int Mode; } POLYSPAN;
static VOID PolySpanRow(const POLYSPAN *ps, LONG y, RLIST *out)
{
    LONG xs[512];
    int winds[512], n = 0;
    const POINT *p = ps->P;
    for (int k = 0; k < ps->Polys; k++) {
        int c = ps->Counts[k];
        for (int i = 0; i < c; i++) {
            POINT a = p[i], b = p[(i + 1) % c];
            if (a.y == b.y) continue;
            int dir = a.y < b.y ? 1 : -1;
            if (a.y > b.y) { POINT t = a; a = b; b = t; }
            /* the pixel row's centre against the edge */
            if (y < a.y || y >= b.y) continue;
            if (n < 512) { xs[n] = a.x + (LONG)(((LONGLONG)(y - a.y) * 2 + 1) * (b.x - a.x) / (2 * (b.y - a.y))); winds[n] = dir; n++; }
        }
        p += c;
    }
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && xs[j - 1] > xs[j]; j--) { LONG t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; int w = winds[j]; winds[j] = winds[j - 1]; winds[j - 1] = w; }
    if (ps->Mode == WINDING) {
        int w = 0;
        for (int i = 0; i < n - 1; i++) { w += winds[i]; if (w) RAdd(out, (RECT){ xs[i], y, xs[i + 1], y + 1 }); }
    } else for (int i = 0; i + 1 < n; i += 2) RAdd(out, (RECT){ xs[i], y, xs[i + 1], y + 1 });
}

/* the rows a polygon covers: shared by regions and Polygon */
VOID GdiPolygonRows(const POINT *P, const INT *Counts, int Polys, int Mode, RLIST *Out, LONG *Top, LONG *Bottom)
{
    POLYSPAN ps = { P, Counts, Polys, Mode };
    LONG t = 0x7FFFFFFF, b = -0x7FFFFFFF;
    int total = 0;
    for (int k = 0; k < Polys; k++) total += Counts[k];
    for (int i = 0; i < total; i++) { if (P[i].y < t) t = P[i].y; if (P[i].y > b) b = P[i].y; }
    if (Top) *Top = t;
    if (Bottom) *Bottom = b;
    for (LONG y = t; y < b; y++) PolySpanRow(&ps, y, Out);
}

HRGN WINAPI gdi32_CreatePolyPolygonRgn(const POINT *p, const INT *counts, int polys, int mode)
{
    RLIST l = { 0 };
    GdiPolygonRows(p, counts, polys, mode, &l, NULL, NULL);
    HRGN h;
    PGDI_OBJ o = NewRgn(&h);
    if (o) RgnSet(&o->Rgn, l.R, l.N);
    if (l.R) ExFreePool(l.R);
    return h;
}
HRGN WINAPI gdi32_CreatePolygonRgn(const POINT *p, int n, int mode) { return gdi32_CreatePolyPolygonRgn(p, &n, 1, mode); }

int WINAPI gdi32_CombineRgn(HRGN d, HRGN a, HRGN b, int Mode)
{
    PGDI_OBJ od = GdiObjType(d, GO_REGION), oa = GdiObjType(a, GO_REGION), ob = GdiObjType(b, GO_REGION);
    if (!od || !oa || (Mode != RGN_COPY && !ob)) return RGN_ERROR;
    GDI_REGION ra = { oa->Rgn.Bounds, 0, NULL }, rb = { { 0, 0, 0, 0 }, 0, NULL };
    /* copies: Dst may be one of the sources */
    RgnSet(&ra, oa->Rgn.Rects, oa->Rgn.Count);
    if (ob) RgnSet(&rb, ob->Rgn.Rects, ob->Rgn.Count);
    int r = GdiCombine(&od->Rgn, &ra, &rb, Mode);
    if (ra.Rects) ExFreePool(ra.Rects);
    if (rb.Rects) ExFreePool(rb.Rects);
    return r;
}
BOOL WINAPI gdi32_SetRectRgn(HRGN h, int l, int t, int r, int b)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return FALSE;
    RECT rc = { l, t, r, b };
    RgnSet(&o->Rgn, &rc, 1);
    return TRUE;
}
int WINAPI gdi32_OffsetRgn(HRGN h, int x, int y)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return RGN_ERROR;
    for (ULONG i = 0; i < o->Rgn.Count; i++) { o->Rgn.Rects[i].left += x; o->Rgn.Rects[i].right += x; o->Rgn.Rects[i].top += y; o->Rgn.Rects[i].bottom += y; }
    o->Rgn.Bounds.left += x; o->Rgn.Bounds.right += x; o->Rgn.Bounds.top += y; o->Rgn.Bounds.bottom += y;
    return o->Rgn.Count == 0 ? NULLREGION : o->Rgn.Count == 1 ? SIMPLEREGION : COMPLEXREGION;
}
int WINAPI gdi32_GetRgnBox(HRGN h, LPRECT r)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return RGN_ERROR;
    *r = o->Rgn.Bounds;
    return o->Rgn.Count == 0 ? NULLREGION : o->Rgn.Count == 1 ? SIMPLEREGION : COMPLEXREGION;
}
BOOL WINAPI gdi32_PtInRegion(HRGN h, int x, int y)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return FALSE;
    for (ULONG i = 0; i < o->Rgn.Count; i++) if (PtInRect(&o->Rgn.Rects[i], x, y)) return TRUE;
    return FALSE;
}
BOOL WINAPI gdi32_RectInRegion(HRGN h, const RECT *r)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return FALSE;
    for (ULONG i = 0; i < o->Rgn.Count; i++) { RECT x; if (IntersectRect(&x, &o->Rgn.Rects[i], r)) return TRUE; }
    return FALSE;
}
BOOL WINAPI gdi32_EqualRgn(HRGN a, HRGN b)
{
    PGDI_OBJ oa = GdiObjType(a, GO_REGION), ob = GdiObjType(b, GO_REGION);
    if (!oa || !ob) return FALSE;
    HRGN x = gdi32_CreateRectRgn(0, 0, 0, 0);
    int r = gdi32_CombineRgn(x, a, b, RGN_XOR);
    gdi32_DeleteObject(x);
    return r == NULLREGION;
}
typedef struct { DWORD dwSize, iType, nCount, nRgnSize; RECT rcBound; } RGNDATAHEADER;
DWORD WINAPI gdi32_GetRegionData(HRGN h, DWORD n, PVOID out)
{
    PGDI_OBJ o = GdiObjType(h, GO_REGION);
    if (!o) return 0;
    DWORD need = sizeof(RGNDATAHEADER) + o->Rgn.Count * sizeof(RECT);
    if (!out || n < need) return need;
    RGNDATAHEADER *hd = out;
    hd->dwSize = sizeof(RGNDATAHEADER); hd->iType = 1; hd->nCount = o->Rgn.Count; hd->nRgnSize = o->Rgn.Count * sizeof(RECT); hd->rcBound = o->Rgn.Bounds;
    memcpy(hd + 1, o->Rgn.Rects, o->Rgn.Count * sizeof(RECT));
    return need;
}
HRGN WINAPI gdi32_ExtCreateRegion(const VOID *xf, DWORD n, const RGNDATAHEADER *d)
{
    UNREFERENCED_PARAMETER(xf); UNREFERENCED_PARAMETER(n);
    HRGN h;
    PGDI_OBJ o = NewRgn(&h);
    if (o && d) RgnSet(&o->Rgn, (const RECT *)(d + 1), d->nCount);
    return h;
}

/* ------------------------------------------------------------ palettes */
HPALETTE WINAPI gdi32_CreatePalette(const LOGPALETTE *lp)
{
    PGDI_OBJ o;
    HPALETTE h = GdiNewObj(GO_PALETTE, &o);
    if (!h) return NULL;
    o->Pal.Count = MIN(lp->palNumEntries, (WORD)256);
    memcpy(o->Pal.Entries, lp->palPalEntry, o->Pal.Count * sizeof(PALETTEENTRY));
    return h;
}
HPALETTE WINAPI gdi32_CreateHalftonePalette(HDC hdc)
{
    UNREFERENCED_PARAMETER(hdc);
    BYTE buf[sizeof(LOGPALETTE) + 256 * sizeof(PALETTEENTRY)];
    LOGPALETTE *lp = (LOGPALETTE *)buf;
    lp->palVersion = 0x300;
    lp->palNumEntries = 216;
    for (int i = 0; i < 216; i++) { lp->palPalEntry[i].peRed = (BYTE)((i / 36) * 51); lp->palPalEntry[i].peGreen = (BYTE)((i / 6 % 6) * 51); lp->palPalEntry[i].peBlue = (BYTE)((i % 6) * 51); lp->palPalEntry[i].peFlags = 0; }
    return gdi32_CreatePalette(lp);
}
UINT WINAPI gdi32_GetPaletteEntries(HPALETTE h, UINT s, UINT n, PALETTEENTRY *e)
{
    PGDI_OBJ o = GdiObjType(h, GO_PALETTE);
    if (!o) return 0;
    if (!e) return o->Pal.Count;
    UINT k = 0;
    for (; k < n && s + k < o->Pal.Count; k++) e[k] = o->Pal.Entries[s + k];
    return k;
}
UINT WINAPI gdi32_SetPaletteEntries(HPALETTE h, UINT s, UINT n, const PALETTEENTRY *e)
{
    PGDI_OBJ o = GdiObjType(h, GO_PALETTE);
    if (!o) return 0;
    UINT k = 0;
    for (; k < n && s + k < 256; k++) o->Pal.Entries[s + k] = e[k];
    if (s + k > o->Pal.Count) o->Pal.Count = s + k;
    return k;
}
BOOL WINAPI gdi32_AnimatePalette(HPALETTE h, UINT s, UINT n, const PALETTEENTRY *e) { return gdi32_SetPaletteEntries(h, s, n, e) != 0; }
BOOL WINAPI gdi32_ResizePalette(HPALETTE h, UINT n) { PGDI_OBJ o = GdiObjType(h, GO_PALETTE); if (!o) return FALSE; o->Pal.Count = MIN(n, 256u); return TRUE; }
UINT WINAPI gdi32_GetNearestPaletteIndex(HPALETTE h, COLORREF c)
{
    PGDI_OBJ o = GdiObjType(h, GO_PALETTE);
    if (!o) return CLR_INVALID;
    LONG best = 0x7FFFFFFF;
    UINT bi = 0;
    for (UINT i = 0; i < o->Pal.Count; i++) {
        LONG dr = (LONG)GetRValue(c) - o->Pal.Entries[i].peRed, dg = (LONG)GetGValue(c) - o->Pal.Entries[i].peGreen, db = (LONG)GetBValue(c) - o->Pal.Entries[i].peBlue;
        LONG d = dr * dr + dg * dg + db * db;
        if (d < best) { best = d; bi = i; }
    }
    return bi;
}
HPALETTE WINAPI gdi32_SelectPalette(HDC hdc, HPALETTE h, BOOL bg)
{
    UNREFERENCED_PARAMETER(bg);
    PGDI_DC dc = GdiDc(hdc);
    PGDI_OBJ o = GdiObjType(h, GO_PALETTE);
    if (!dc || !o) return NULL;
    HPALETTE old = GdiHandleOf(dc->Palette ? dc->Palette : GdiObj(Stock[DEFAULT_PALETTE]));
    dc->Palette = o;
    return old;
}
UINT WINAPI gdi32_RealizePalette(HDC hdc) { UNREFERENCED_PARAMETER(hdc); return 0; }
UINT WINAPI gdi32_GetSystemPaletteEntries(HDC hdc, UINT s, UINT n, PALETTEENTRY *e)
{
    UNREFERENCED_PARAMETER(hdc);
    PGDI_OBJ def = GdiObj(Stock[DEFAULT_PALETTE]);
    for (UINT k = 0; k < n && e; k++) {
        UINT i = s + k;
        if (i < 10) e[k] = def->Pal.Entries[i];
        else if (i >= 246) e[k] = def->Pal.Entries[i - 236];
        else { e[k].peRed = (BYTE)(((i - 10) / 36) * 51); e[k].peGreen = (BYTE)(((i - 10) / 6 % 6) * 51); e[k].peBlue = (BYTE)(((i - 10) % 6) * 51); e[k].peFlags = 0; }
    }
    return n;
}
UINT WINAPI gdi32_GetSystemPaletteUse(HDC hdc) { UNREFERENCED_PARAMETER(hdc); return 1; }
UINT WINAPI gdi32_SetSystemPaletteUse(HDC hdc, UINT u) { UNREFERENCED_PARAMETER(hdc); UNREFERENCED_PARAMETER(u); return 1; }
BOOL WINAPI gdi32_UnrealizeObject(HGDIOBJ h) { UNREFERENCED_PARAMETER(h); return TRUE; }
COLORREF WINAPI gdi32_GetNearestColor(HDC hdc, COLORREF c) { UNREFERENCED_PARAMETER(hdc); return c & 0xFFFFFF; }
BOOL WINAPI gdi32_UpdateColors(HDC hdc) { UNREFERENCED_PARAMETER(hdc); return TRUE; }

/* ------------------------------------------------------------ device contexts */
static PGDI_DC NewDc(HDC *Out)
{
    PGDI_OBJ o;
    HDC h = GdiNewObj(GO_DC, &o);
    if (!h) return NULL;
    PGDI_DC dc = ExAllocatePoolZero(NonPagedPool, sizeof(GDI_DC), 'cD23');
    if (!dc) { gdi32_DeleteObject(h); return NULL; }
    o->Dc = dc;
    dc->Handle = h;
    dc->Pen = GdiObj(Stock[BLACK_PEN]);
    dc->Brush = GdiObj(Stock[WHITE_BRUSH]);
    dc->Font = GdiObj(Stock[SYSTEM_FONT]);
    dc->Palette = GdiObj(Stock[DEFAULT_PALETTE]);
    dc->TextColor = 0;
    dc->BkColor = W32RGB(255, 255, 255);
    dc->BkMode = OPAQUE;
    dc->Rop2 = R2_COPYPEN;
    dc->StretchMode = 1;
    dc->MapMode = MM_TEXT;
    dc->PolyFill = ALTERNATE;
    dc->ViewportExt = (SIZE){ 1, 1 };
    dc->WindowExt = (SIZE){ 1, 1 };
    dc->ArcDir = 1;
    dc->Tid = KeGetCurrentThread()->ThreadId;
    *Out = h;
    return dc;
}

static VOID FreeDc(HDC h)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return;
    Unselect(dc->Pen);
    Unselect(dc->Brush);
    Unselect(dc->Font);
    if (dc->Bitmap) { Unselect(dc->Bitmap); dc->Bitmap->Bitmap.SelectedInto = NULL; }
    if (dc->ClipRgn) { HGDIOBJ c = GdiHandleOf(dc->ClipRgn); dc->ClipRgn->Stock = FALSE; if (c) gdi32_DeleteObject(c); }
    GdiSetVisRgn(dc, NULL);
    while (dc->Saved) { PGDI_DC s = dc->Saved; dc->Saved = s->Saved; ExFreePool(s); }
    ULONG i = (ULONG)(ULONG_PTR)h & 0xFFFF;
    ExAcquireFastMutex(&GdiLock);
    DeleteObj(i);
    ExReleaseFastMutex(&GdiLock);
}

HDC WINAPI gdi32_CreateCompatibleDC(HDC hdc)
{
    UNREFERENCED_PARAMETER(hdc);
    HDC h;
    PGDI_DC dc = NewDc(&h);
    if (!dc) return NULL;
    dc->Memory = TRUE;
    /* a 1 x 1 monochrome bitmap until the program selects its own */
    HBITMAP b = gdi32_CreateBitmap(1, 1, 1, 1, NULL);
    dc->DefBitmap = GdiObj(b);
    dc->Bitmap = dc->DefBitmap;
    if (dc->Bitmap) dc->Bitmap->SelectCount++;
    return h;
}

HDC W32CreatePrinterDc(LPCWSTR Driver, LPCWSTR Device);
HDC WINAPI gdi32_CreateDCW(LPCWSTR Driver, LPCWSTR Device, LPCWSTR Port, const VOID *Mode)
{
    UNREFERENCED_PARAMETER(Port); UNREFERENCED_PARAMETER(Mode);
    HDC p = W32CreatePrinterDc(Driver, Device);
    if (p) return p;
    HDC h;
    PGDI_DC dc = NewDc(&h);
    if (!dc) return NULL;
    dc->Screen = TRUE;
    dc->Info = Driver && _wcsicmp(Driver, L"DISPLAY") != 0;
    return h;
}
HDC WINAPI gdi32_CreateDCA(LPCSTR Driver, LPCSTR Device, LPCSTR Port, const VOID *Mode)
{
    WCHAR d[64], v[64];
    if (Driver) W32AtoW(d, 64, Driver, -1);
    if (Device) W32AtoW(v, 64, Device, -1);
    UNREFERENCED_PARAMETER(Port);
    return gdi32_CreateDCW(Driver ? d : NULL, Device ? v : NULL, NULL, Mode);
}
HDC WINAPI gdi32_CreateICW(LPCWSTR a, LPCWSTR b, LPCWSTR c, const VOID *m) { return gdi32_CreateDCW(a, b, c, m); }
HDC WINAPI gdi32_CreateICA(LPCSTR a, LPCSTR b, LPCSTR c, const VOID *m) { return gdi32_CreateDCA(a, b, c, m); }
BOOL WINAPI gdi32_DeleteDC(HDC h)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return FALSE;
    if (dc->Wnd && !dc->Memory) { GdiReleaseWindowDc(h); return TRUE; }
    VOID W32PrinterDcGone(PGDI_DC Dc);
    if (dc->Printer) W32PrinterDcGone(dc);
    PGDI_OBJ def = dc->DefBitmap;
    FreeDc(h);
    if (def) { HGDIOBJ d = GdiHandleOf(def); if (d) gdi32_DeleteObject(d); }
    return TRUE;
}

/* user32 asks for these */
HDC GdiCreateWindowDc(struct _W32_WND *Wnd, BOOLEAN Client, BOOLEAN Paint)
{
    HDC h;
    PGDI_DC dc = NewDc(&h);
    if (!dc) return NULL;
    dc->Wnd = Wnd;
    dc->Client = Client;
    dc->Paint = Paint;
    dc->Font = GdiObj(Stock[SYSTEM_FONT]);
    return h;
}
VOID GdiReleaseWindowDc(HDC h) { FreeDc(h); }

VOID GdiSetVisRgn(PGDI_DC dc, HRGN Rgn)
{
    if (dc->VisRgn) {
        dc->VisRgn->Stock = FALSE;
        HGDIOBJ v = GdiHandleOf(dc->VisRgn);
        dc->VisRgn = NULL;
        if (v) gdi32_DeleteObject(v);
    }
    PGDI_OBJ o = Rgn ? GdiObjType(Rgn, GO_REGION) : NULL;
    if (o) { o->Stock = TRUE; dc->VisRgn = o; }
}

/* where drawing on this DC goes: the surface, the visible part (surface coordinates) and the offset of (0,0) */
VOID W32WindowDcTarget(struct _W32_WND *Wnd, BOOLEAN Client, PSURFACE *S, RECT *Clip, POINT *Off);
VOID GdiDcTarget(PGDI_DC dc, PSURFACE *S, RECT *Clip, POINT *Off)
{
    *S = NULL;
    *Off = (POINT){ 0, 0 };
    *Clip = (RECT){ 0, 0, 0, 0 };
    if (dc->Memory) {
        if (!dc->Bitmap) return;
        *S = BitmapSurface(dc->Bitmap);
        if (*S) *Clip = (RECT){ 0, 0, (*S)->Width, (*S)->Height };
        return;
    }
    if (dc->Wnd) { W32WindowDcTarget(dc->Wnd, dc->Client, S, Clip, Off); return; }
    *S = ScreenStub;
    *Clip = (RECT){ 0, 0, 1, 1 };
}

HGDIOBJ WINAPI gdi32_SelectObject(HDC hdc, HGDIOBJ h)
{
    PGDI_DC dc = GdiDc(hdc);
    PGDI_OBJ o = GdiObj(h);
    if (!dc || !o) { W32SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    PGDI_OBJ *slot = NULL;
    switch (o->Type) {
    case GO_PEN: case GO_EXTPEN: slot = &dc->Pen; break;
    case GO_BRUSH: slot = &dc->Brush; break;
    case GO_FONT: slot = &dc->Font; break;
    case GO_BITMAP:
        if (!dc->Memory) return NULL;
        if (o->Bitmap.SelectedInto && o->Bitmap.SelectedInto != hdc) return NULL;   /* in another DC */
        slot = &dc->Bitmap;
        break;
    case GO_REGION: {
        int SelectClipRgnI(PGDI_DC dc, PGDI_OBJ r, int Mode);
        return (HGDIOBJ)(ULONG_PTR)SelectClipRgnI(dc, o, RGN_COPY);
    }
    case GO_PALETTE: { HGDIOBJ old = GdiHandleOf(dc->Palette); dc->Palette = o; return old; }
    default: return NULL;
    }
    PGDI_OBJ old = *slot;
    if (old == o) return h;
    *slot = o;
    o->SelectCount++;
    if (o->Type == GO_BITMAP) {
        o->Bitmap.SelectedInto = hdc;
        if (old) old->Bitmap.SelectedInto = NULL;
    }
    HGDIOBJ oh = old ? GdiHandleOf(old) : NULL;
    Unselect(old);
    return oh;
}

HGDIOBJ WINAPI gdi32_GetCurrentObject(HDC hdc, UINT Type)
{
    PGDI_DC dc = GdiDc(hdc);
    if (!dc) return NULL;
    switch (Type) {
    case OBJ_PEN: return GdiHandleOf(dc->Pen);
    case OBJ_BRUSH: return GdiHandleOf(dc->Brush);
    case OBJ_FONT: return GdiHandleOf(dc->Font);
    case OBJ_BITMAP: return GdiHandleOf(dc->Bitmap);
    case OBJ_PAL: return GdiHandleOf(dc->Palette);
    }
    return NULL;
}

DWORD WINAPI gdi32_GetObjectType(HGDIOBJ h)
{
    PGDI_OBJ o = GdiObj(h);
    if (!o) return 0;
    switch (o->Type) {
    case GO_PEN: return OBJ_PEN;
    case GO_EXTPEN: return OBJ_EXTPEN;
    case GO_BRUSH: return OBJ_BRUSH;
    case GO_FONT: return OBJ_FONT;
    case GO_BITMAP: return OBJ_BITMAP;
    case GO_REGION: return OBJ_REGION;
    case GO_PALETTE: return OBJ_PAL;
    case GO_DC: return o->Dc && o->Dc->Memory ? OBJ_MEMDC : OBJ_DC;
    default: return 0;
    }
}

int WINAPI gdi32_GetObjectW(HGDIOBJ h, int n, LPVOID out)
{
    PGDI_OBJ o = GdiObj(h);
    if (!o) return 0;
    switch (o->Type) {
    case GO_PEN:
        if (!out) return sizeof(LOGPEN);
        if (n >= (int)sizeof(LOGPEN)) { LOGPEN *lp = out; lp->lopnStyle = o->Pen.Style; lp->lopnWidth.x = o->Pen.Width; lp->lopnWidth.y = 0; lp->lopnColor = o->Pen.Color; return sizeof(LOGPEN); }
        return 0;
    case GO_BRUSH:
        if (!out) return sizeof(LOGBRUSH);
        if (n >= (int)sizeof(LOGBRUSH)) { LOGBRUSH *lb = out; lb->lbStyle = o->Brush.Style; lb->lbColor = o->Brush.Color; lb->lbHatch = o->Brush.Hatch; return sizeof(LOGBRUSH); }
        return 0;
    case GO_FONT:
        if (!out) return sizeof(LOGFONTW);
        memcpy(out, &o->Font.Log, MIN(n, (int)sizeof(LOGFONTW)));
        return MIN(n, (int)sizeof(LOGFONTW));
    case GO_BITMAP: {
        GDI_BITMAP *b = &o->Bitmap;
        BITMAP bm = { 0, b->Width, b->Height, b->DibSection ? RowBytes(b->Width, b->Bpp) : ((b->Width * (b->Bpp == 1 ? 1 : 32) + 15) / 16) * 2,
                      1, (WORD)(b->DibSection ? b->Bpp : b->Bpp == 1 ? 1 : 32), b->DibSection ? b->Bits : NULL };
        if (!out) return b->DibSection ? (int)sizeof(DIBSECTION) : (int)sizeof(BITMAP);
        if (b->DibSection && n >= (int)sizeof(DIBSECTION)) {
            DIBSECTION *ds = out;
            memset(ds, 0, sizeof(*ds));
            ds->dsBm = bm;
            ds->dsBmih.biSize = sizeof(BITMAPINFOHEADER);
            ds->dsBmih.biWidth = b->Width;
            ds->dsBmih.biHeight = b->TopDown ? -b->Height : b->Height;
            ds->dsBmih.biPlanes = 1;
            ds->dsBmih.biBitCount = b->Bpp;
            ds->dsBmih.biSizeImage = RowBytes(b->Width, b->Bpp) * b->Height;
            ds->dsBmih.biClrUsed = b->ColorCount;
            memcpy(ds->dsBitfields, b->Masks, 12);
            return sizeof(DIBSECTION);
        }
        if (n >= (int)sizeof(BITMAP)) { memcpy(out, &bm, sizeof(bm)); return sizeof(BITMAP); }
        return 0;
    }
    case GO_PALETTE:
        if (!out) return 2;
        if (n >= 2) { *(PWORD)out = (WORD)o->Pal.Count; return 2; }
        return 0;
    default: return 0;
    }
}
int WINAPI gdi32_GetObjectA(HGDIOBJ h, int n, LPVOID out)
{
    PGDI_OBJ o = GdiObj(h);
    if (o && o->Type == GO_FONT) {
        if (!out) return sizeof(LOGFONTA);
        LOGFONTA a;
        memcpy(&a, &o->Font.Log, FIELD_OFFSET(LOGFONTA, lfFaceName));
        W32WtoA(a.lfFaceName, LF_FACESIZE, o->Font.Log.lfFaceName, -1);
        memcpy(out, &a, MIN(n, (int)sizeof(a)));
        return MIN(n, (int)sizeof(a));
    }
    return gdi32_GetObjectW(h, n, out);
}

/* DC state */
COLORREF WINAPI gdi32_SetTextColor(HDC h, COLORREF c) { PGDI_DC dc = GdiDc(h); if (!dc) return CLR_INVALID; COLORREF o = dc->TextColor; dc->TextColor = c; return o; }
COLORREF WINAPI gdi32_GetTextColor(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->TextColor : CLR_INVALID; }
COLORREF WINAPI gdi32_SetBkColor(HDC h, COLORREF c) { PGDI_DC dc = GdiDc(h); if (!dc) return CLR_INVALID; COLORREF o = dc->BkColor; dc->BkColor = c; return o; }
COLORREF WINAPI gdi32_GetBkColor(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->BkColor : CLR_INVALID; }
int WINAPI gdi32_SetBkMode(HDC h, int m) { PGDI_DC dc = GdiDc(h); if (!dc) return 0; int o = dc->BkMode; dc->BkMode = m; return o; }
int WINAPI gdi32_GetBkMode(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->BkMode : 0; }
int WINAPI gdi32_SetROP2(HDC h, int m) { PGDI_DC dc = GdiDc(h); if (!dc) return 0; int o = dc->Rop2; dc->Rop2 = m; return o; }
int WINAPI gdi32_GetROP2(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->Rop2 : 0; }
int WINAPI gdi32_SetStretchBltMode(HDC h, int m) { PGDI_DC dc = GdiDc(h); if (!dc) return 0; int o = dc->StretchMode; dc->StretchMode = m; return o; }
int WINAPI gdi32_GetStretchBltMode(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->StretchMode : 0; }
int WINAPI gdi32_SetPolyFillMode(HDC h, int m) { PGDI_DC dc = GdiDc(h); if (!dc) return 0; int o = dc->PolyFill; dc->PolyFill = m; return o; }
int WINAPI gdi32_GetPolyFillMode(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->PolyFill : 0; }
UINT WINAPI gdi32_SetTextAlign(HDC h, UINT a) { PGDI_DC dc = GdiDc(h); if (!dc) return (UINT)-1; UINT o = dc->TextAlign; dc->TextAlign = a; return o; }
UINT WINAPI gdi32_GetTextAlign(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? (UINT)dc->TextAlign : 0xFFFFFFFFu; }
int WINAPI gdi32_SetTextCharacterExtra(HDC h, int e) { PGDI_DC dc = GdiDc(h); if (!dc) return 0; int o = dc->CharExtra; dc->CharExtra = e; return o; }
int WINAPI gdi32_GetTextCharacterExtra(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->CharExtra : 0; }
BOOL WINAPI gdi32_SetTextJustification(HDC h, int a, int b) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); return TRUE; }
int WINAPI gdi32_SetMapMode(HDC h, int m)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return 0;
    int o = dc->MapMode;
    dc->MapMode = m;
    if (m == MM_TEXT) { dc->ViewportExt = (SIZE){ 1, 1 }; dc->WindowExt = (SIZE){ 1, 1 }; }
    return o;
}
int WINAPI gdi32_GetMapMode(HDC h) { PGDI_DC dc = GdiDc(h); return dc ? dc->MapMode : 0; }
BOOL WINAPI gdi32_SetViewportOrgEx(HDC h, int x, int y, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; if (p) *p = dc->ViewportOrg; dc->ViewportOrg = (POINT){ x, y }; return TRUE; }
BOOL WINAPI gdi32_GetViewportOrgEx(HDC h, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *p = dc->ViewportOrg; return TRUE; }
BOOL WINAPI gdi32_OffsetViewportOrgEx(HDC h, int x, int y, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; if (p) *p = dc->ViewportOrg; dc->ViewportOrg.x += x; dc->ViewportOrg.y += y; return TRUE; }
BOOL WINAPI gdi32_SetWindowOrgEx(HDC h, int x, int y, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; if (p) *p = dc->WindowOrg; dc->WindowOrg = (POINT){ x, y }; return TRUE; }
BOOL WINAPI gdi32_GetWindowOrgEx(HDC h, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *p = dc->WindowOrg; return TRUE; }
BOOL WINAPI gdi32_OffsetWindowOrgEx(HDC h, int x, int y, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; if (p) *p = dc->WindowOrg; dc->WindowOrg.x += x; dc->WindowOrg.y += y; return TRUE; }
BOOL WINAPI gdi32_SetViewportExtEx(HDC h, int x, int y, LPSIZE s)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return FALSE;
    if (s) *s = dc->ViewportExt;
    if (dc->MapMode == MM_ANISOTROPIC || dc->MapMode == MM_ISOTROPIC) if (x && y) dc->ViewportExt = (SIZE){ x, y };
    return TRUE;
}
BOOL WINAPI gdi32_GetViewportExtEx(HDC h, LPSIZE s) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *s = dc->ViewportExt; return TRUE; }
BOOL WINAPI gdi32_SetWindowExtEx(HDC h, int x, int y, LPSIZE s)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return FALSE;
    if (s) *s = dc->WindowExt;
    if (dc->MapMode == MM_ANISOTROPIC || dc->MapMode == MM_ISOTROPIC) if (x && y) dc->WindowExt = (SIZE){ x, y };
    return TRUE;
}
BOOL WINAPI gdi32_GetWindowExtEx(HDC h, LPSIZE s) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *s = dc->WindowExt; return TRUE; }
BOOL WINAPI gdi32_ScaleViewportExtEx(HDC h, int xn, int xd, int yn, int yd, LPSIZE s)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc || !xd || !yd) return FALSE;
    if (s) *s = dc->ViewportExt;
    dc->ViewportExt.cx = dc->ViewportExt.cx * xn / xd;
    dc->ViewportExt.cy = dc->ViewportExt.cy * yn / yd;
    return TRUE;
}
BOOL WINAPI gdi32_ScaleWindowExtEx(HDC h, int xn, int xd, int yn, int yd, LPSIZE s)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc || !xd || !yd) return FALSE;
    if (s) *s = dc->WindowExt;
    dc->WindowExt.cx = dc->WindowExt.cx * xn / xd;
    dc->WindowExt.cy = dc->WindowExt.cy * yn / yd;
    return TRUE;
}
BOOL WINAPI gdi32_SetBrushOrgEx(HDC h, int x, int y, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; if (p) *p = dc->BrushOrg; dc->BrushOrg = (POINT){ x, y }; return TRUE; }
BOOL WINAPI gdi32_GetBrushOrgEx(HDC h, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *p = dc->BrushOrg; return TRUE; }
BOOL WINAPI gdi32_GetCurrentPositionEx(HDC h, LPPOINT p) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; *p = dc->Cur; return TRUE; }
int WINAPI gdi32_SetGraphicsMode(HDC h, int m) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); return 1; }
int WINAPI gdi32_GetGraphicsMode(HDC h) { UNREFERENCED_PARAMETER(h); return 1; }
DWORD WINAPI gdi32_SetLayout(HDC h, DWORD l) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(l); return 0; }
DWORD WINAPI gdi32_GetLayout(HDC h) { UNREFERENCED_PARAMETER(h); return 0; }
int WINAPI gdi32_SetICMMode(HDC h, int m) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); return 1; }
BOOL WINAPI gdi32_SetWorldTransform(HDC h, const VOID *x) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(x); return FALSE; }
BOOL WINAPI gdi32_GdiFlush(VOID) { return TRUE; }
DWORD WINAPI gdi32_GdiSetBatchLimit(DWORD n) { UNREFERENCED_PARAMETER(n); return 1; }
DWORD WINAPI gdi32_GdiGetBatchLimit(VOID) { return 1; }
BOOL WINAPI gdi32_CancelDC(HDC h) { UNREFERENCED_PARAMETER(h); return TRUE; }

int WINAPI gdi32_SaveDC(HDC h)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return 0;
    PGDI_DC s = ExAllocatePoolWithTag(NonPagedPool, sizeof(GDI_DC), 'cD23');
    if (!s) return 0;
    *s = *dc;
    if (s->ClipRgn) {
        /* the saved state keeps its own copy of the clip region */
        HRGN c = gdi32_CreateRectRgn(0, 0, 0, 0);
        PGDI_OBJ co = GdiObj(c);
        if (co) { RgnSet(&co->Rgn, dc->ClipRgn->Rgn.Rects, dc->ClipRgn->Rgn.Count); co->Stock = TRUE; }
        s->ClipRgn = co;
    }
    dc->Saved = s;
    return ++dc->SaveLevel;
}
BOOL WINAPI gdi32_RestoreDC(HDC h, int Level)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return FALSE;
    if (Level < 0) Level = dc->SaveLevel + Level + 1;
    if (Level <= 0 || Level > dc->SaveLevel) return FALSE;
    while (dc->SaveLevel >= Level && dc->Saved) {
        PGDI_DC s = dc->Saved;
        BOOLEAN hit = dc->SaveLevel == Level;
        if (hit) {
            HDC handle = dc->Handle;
            PGDI_OBJ bmp = dc->Bitmap, clip = dc->ClipRgn;
            struct _W32_WND *wnd = dc->Wnd;
            BOOLEAN mem = dc->Memory, cl = dc->Client, pt = dc->Paint;
            *dc = *s;
            dc->Handle = handle; dc->Wnd = wnd; dc->Memory = mem; dc->Client = cl; dc->Paint = pt;
            if (dc->Bitmap != bmp) { dc->Bitmap = bmp; }
            if (clip) { clip->Stock = FALSE; HGDIOBJ ch = GdiHandleOf(clip); if (ch) gdi32_DeleteObject(ch); }
            if (dc->ClipRgn) dc->ClipRgn->Stock = TRUE;
        } else {
            dc->Saved = s->Saved;
            if (s->ClipRgn) { s->ClipRgn->Stock = FALSE; HGDIOBJ ch = GdiHandleOf(s->ClipRgn); if (ch) gdi32_DeleteObject(ch); }
        }
        if (hit) { dc->SaveLevel = Level - 1; ExFreePool(s); break; }
        ExFreePool(s);
        dc->SaveLevel--;
    }
    return TRUE;
}

/* clipping (device coordinates, relative to the DC's origin) */
int SelectClipRgnI(PGDI_DC dc, PGDI_OBJ r, int Mode)
{
    if (!r && Mode == RGN_COPY) {
        if (dc->ClipRgn) { dc->ClipRgn->Stock = FALSE; HGDIOBJ ch = GdiHandleOf(dc->ClipRgn); if (ch) gdi32_DeleteObject(ch); dc->ClipRgn = NULL; }
        return SIMPLEREGION;
    }
    if (!dc->ClipRgn) {
        /* the starting point is the whole DC */
        HRGN c = gdi32_CreateRectRgn(-0x4000000, -0x4000000, 0x4000000, 0x4000000);
        dc->ClipRgn = GdiObj(c);
        if (!dc->ClipRgn) return RGN_ERROR;
        dc->ClipRgn->Stock = TRUE;          /* owned by the DC */
    }
    GDI_REGION copy = { { 0, 0, 0, 0 }, 0, NULL }, empty = { { 0, 0, 0, 0 }, 0, NULL };
    RgnSet(&copy, dc->ClipRgn->Rgn.Rects, dc->ClipRgn->Rgn.Count);
    int res = GdiCombine(&dc->ClipRgn->Rgn, Mode == RGN_COPY ? &r->Rgn : &copy, Mode == RGN_COPY ? &empty : &r->Rgn, Mode);
    if (copy.Rects) ExFreePool(copy.Rects);
    return res;
}
int WINAPI gdi32_ExtSelectClipRgn(HDC h, HRGN r, int Mode)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return RGN_ERROR;
    return SelectClipRgnI(dc, GdiObjType(r, GO_REGION), Mode);
}
int WINAPI gdi32_SelectClipRgn(HDC h, HRGN r) { return gdi32_ExtSelectClipRgn(h, r, RGN_COPY); }
static POINT LpToDpPt(PGDI_DC dc, LONG x, LONG y);
int WINAPI gdi32_IntersectClipRect(HDC h, int l, int t, int r, int b)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return RGN_ERROR;
    POINT a = LpToDpPt(dc, l, t), c = LpToDpPt(dc, r, b);
    HRGN rg = gdi32_CreateRectRgn(a.x, a.y, c.x, c.y);
    int res = SelectClipRgnI(dc, GdiObj(rg), RGN_AND);
    gdi32_DeleteObject(rg);
    return res;
}
int WINAPI gdi32_ExcludeClipRect(HDC h, int l, int t, int r, int b)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return RGN_ERROR;
    POINT a = LpToDpPt(dc, l, t), c = LpToDpPt(dc, r, b);
    HRGN rg = gdi32_CreateRectRgn(a.x, a.y, c.x, c.y);
    int res = SelectClipRgnI(dc, GdiObj(rg), RGN_DIFF);
    gdi32_DeleteObject(rg);
    return res;
}
int WINAPI gdi32_OffsetClipRgn(HDC h, int x, int y)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc || !dc->ClipRgn) return SIMPLEREGION;
    HGDIOBJ ch = GdiHandleOf(dc->ClipRgn);
    return gdi32_OffsetRgn(ch, x, y);
}
int WINAPI gdi32_GetClipRgn(HDC h, HRGN r)
{
    PGDI_DC dc = GdiDc(h);
    PGDI_OBJ o = GdiObjType(r, GO_REGION);
    if (!dc || !o) return -1;
    if (!dc->ClipRgn) return 0;
    RgnSet(&o->Rgn, dc->ClipRgn->Rgn.Rects, dc->ClipRgn->Rgn.Count);
    return 1;
}
static POINT DpToLpPt(PGDI_DC dc, LONG x, LONG y);
int WINAPI gdi32_GetClipBox(HDC h, LPRECT r)
{
    PGDI_DC dc = GdiDc(h);
    if (!dc) return RGN_ERROR;
    PSURFACE s;
    RECT clip;
    POINT off;
    GdiDcTarget(dc, &s, &clip, &off);
    RECT d = { clip.left - off.x, clip.top - off.y, clip.right - off.x, clip.bottom - off.y };
    if (dc->ClipRgn) { RECT x; if (!IntersectRect(&x, &d, &dc->ClipRgn->Rgn.Bounds)) x = (RECT){ 0, 0, 0, 0 }; d = x; }
    POINT a = DpToLpPt(dc, d.left, d.top), b = DpToLpPt(dc, d.right, d.bottom);
    *r = (RECT){ MIN(a.x, b.x), MIN(a.y, b.y), MAX(a.x, b.x), MAX(a.y, b.y) };
    return RectEmpty(r) ? NULLREGION : (dc->ClipRgn && dc->ClipRgn->Rgn.Count > 1) ? COMPLEXREGION : SIMPLEREGION;
}
BOOL WINAPI gdi32_PtVisible(HDC h, int x, int y)
{
    RECT r;
    if (gdi32_GetClipBox(h, &r) == RGN_ERROR) return FALSE;
    return PtInRect(&r, x, y);
}
BOOL WINAPI gdi32_RectVisible(HDC h, const RECT *rc)
{
    RECT r, x;
    if (gdi32_GetClipBox(h, &r) == RGN_ERROR) return FALSE;
    return IntersectRect(&x, &r, rc);
}
int WINAPI gdi32_GetRandomRgn(HDC h, HRGN r, int n)
{
    UNREFERENCED_PARAMETER(n);
    RECT b;
    gdi32_GetClipBox(h, &b);
    gdi32_SetRectRgn(r, b.left, b.top, b.right, b.bottom);
    return 1;
}

/* ------------------------------------------------------------ coordinates */
static POINT LpToDpPt(PGDI_DC dc, LONG x, LONG y)
{
    POINT p;
    if (dc->MapMode == MM_TEXT || !dc->WindowExt.cx || !dc->WindowExt.cy) {
        p.x = x - dc->WindowOrg.x + dc->ViewportOrg.x;
        p.y = y - dc->WindowOrg.y + dc->ViewportOrg.y;
    } else {
        p.x = (LONG)((LONGLONG)(x - dc->WindowOrg.x) * dc->ViewportExt.cx / dc->WindowExt.cx) + dc->ViewportOrg.x;
        p.y = (LONG)((LONGLONG)(y - dc->WindowOrg.y) * dc->ViewportExt.cy / dc->WindowExt.cy) + dc->ViewportOrg.y;
    }
    return p;
}
static POINT DpToLpPt(PGDI_DC dc, LONG x, LONG y)
{
    POINT p;
    if (dc->MapMode == MM_TEXT || !dc->ViewportExt.cx || !dc->ViewportExt.cy) {
        p.x = x - dc->ViewportOrg.x + dc->WindowOrg.x;
        p.y = y - dc->ViewportOrg.y + dc->WindowOrg.y;
    } else {
        p.x = (LONG)((LONGLONG)(x - dc->ViewportOrg.x) * dc->WindowExt.cx / dc->ViewportExt.cx) + dc->WindowOrg.x;
        p.y = (LONG)((LONGLONG)(y - dc->ViewportOrg.y) * dc->WindowExt.cy / dc->ViewportExt.cy) + dc->WindowOrg.y;
    }
    return p;
}
POINT GdiLpToDp(PGDI_DC dc, LONG x, LONG y) { return LpToDpPt(dc, x, y); }
LONG GdiScaleX(PGDI_DC dc, LONG v) { return dc->MapMode == MM_TEXT || !dc->WindowExt.cx ? v : (LONG)((LONGLONG)v * dc->ViewportExt.cx / dc->WindowExt.cx); }
LONG GdiScaleY(PGDI_DC dc, LONG v) { return dc->MapMode == MM_TEXT || !dc->WindowExt.cy ? v : (LONG)((LONGLONG)v * dc->ViewportExt.cy / dc->WindowExt.cy); }
BOOL WINAPI gdi32_LPtoDP(HDC h, LPPOINT p, int n) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; for (int i = 0; i < n; i++) p[i] = LpToDpPt(dc, p[i].x, p[i].y); return TRUE; }
BOOL WINAPI gdi32_DPtoLP(HDC h, LPPOINT p, int n) { PGDI_DC dc = GdiDc(h); if (!dc) return FALSE; for (int i = 0; i < n; i++) p[i] = DpToLpPt(dc, p[i].x, p[i].y); return TRUE; }

/* the DC's clip, in surface coordinates, as a list of rectangles (caller frees when *Owned) */
static ULONG ClipRectsNoVis(PGDI_DC dc, PSURFACE *S, POINT *Off, RECT **Rects, BOOLEAN *Owned)
{
    RECT base;
    GdiDcTarget(dc, S, &base, Off);
    *Owned = FALSE;
    static RECT single[1];
    if (!*S || RectEmpty(&base)) { *Rects = single; return 0; }
    RECT sb = { 0, 0, (*S)->Width, (*S)->Height };
    if (!IntersectRect(&base, &base, &sb)) { *Rects = single; return 0; }
    if (!dc->ClipRgn) {
        RECT *r = ExAllocatePoolWithTag(NonPagedPool, sizeof(RECT), 'lC23');
        if (!r) { *Rects = single; return 0; }
        *r = base;
        *Rects = r;
        *Owned = TRUE;
        return 1;
    }
    ULONG n = dc->ClipRgn->Rgn.Count, k = 0;
    RECT *r = ExAllocatePoolWithTag(NonPagedPool, (n + 1) * sizeof(RECT), 'lC23');
    if (!r) { *Rects = single; return 0; }
    for (ULONG i = 0; i < n; i++) {
        RECT c = dc->ClipRgn->Rgn.Rects[i];
        c.left += Off->x; c.right += Off->x; c.top += Off->y; c.bottom += Off->y;
        if (IntersectRect(&c, &c, &base)) r[k++] = c;
    }
    *Rects = r;
    *Owned = TRUE;
    return k;
}

ULONG GdiClipRects(PGDI_DC dc, PSURFACE *S, POINT *Off, RECT **Rects, BOOLEAN *Owned)
{
    ULONG n = ClipRectsNoVis(dc, S, Off, Rects, Owned);
    if (!dc->VisRgn || !n) return n;
    /* the window's visible region cuts each rectangle */
    ULONG vn = dc->VisRgn->Rgn.Count, k = 0;
    RECT *out = ExAllocatePoolWithTag(NonPagedPool, (n * vn + 1) * sizeof(RECT), 'lC23');
    if (!out) return n;
    for (ULONG i = 0; i < n; i++)
        for (ULONG j = 0; j < vn; j++) {
            RECT v = dc->VisRgn->Rgn.Rects[j];
            v.left += Off->x; v.right += Off->x; v.top += Off->y; v.bottom += Off->y;
            RECT c;
            if (IntersectRect(&c, &(*Rects)[i], &v)) out[k++] = c;
        }
    if (*Owned) ExFreePool(*Rects);
    *Rects = out;
    *Owned = TRUE;
    return k;
}

/* device caps */
int W32PrinterCaps(PGDI_DC Dc, int Index);
int WINAPI gdi32_GetDeviceCaps(HDC h, int Index)
{
    PGDI_DC dc = GdiDc(h);
    if (dc && dc->Printer) return W32PrinterCaps(dc, Index);
    BOOLEAN mono = dc && dc->Memory && dc->Bitmap && dc->Bitmap->Bitmap.Bpp == 1;
    switch (Index) {
    case 0: return 0x300;                     /* DRIVERVERSION */
    case TECHNOLOGY: return 1;                /* DT_RASDISPLAY */
    case HORZSIZE: return Apxw.Width * 254 / 960;
    case VERTSIZE: return Apxw.Height * 254 / 960;
    case HORZRES: return Apxw.Width;
    case VERTRES: return Apxw.Height;
    case BITSPIXEL: { PW32_PROCESS P = W32CurrentProcess(); return mono ? 1 : P && (P->CompatFlags & 0x01) ? 8 : P && (P->CompatFlags & 0x02) ? 16 : 32; }   /* Compatibility: reduced colour */
    case PLANES: return 1;
    case 18: return 0;                        /* NUMBRUSHES */
    case 20: return 0;                        /* NUMPENS */
    case 22: return 0;                        /* NUMFONTS */
    case NUMCOLORS: return -1;
    case 26: return 0;                        /* PDEVICESIZE */
    case 28: return 0xFF;                     /* CURVECAPS */
    case 30: return 0xFE;                     /* LINECAPS */
    case 32: return 0xFF;                     /* POLYGONALCAPS */
    case 34: return 0x7807;                   /* TEXTCAPS */
    case 36: return 1;                        /* CLIPCAPS */
    case RASTERCAPS: return 0x7E99;           /* BITBLT | BANDING | SCALING | BITMAP64 | GDI20 | DI_BITMAP | DIBTODEV | BIGFONT | STRETCHBLT | FLOODFILL | STRETCHDIB */
    case 40: return 36;                       /* ASPECTX */
    case 42: return 36;                       /* ASPECTY */
    case 44: return 51;                       /* ASPECTXY */
    case LOGPIXELSX: case LOGPIXELSY: return 96;
    case SIZEPALETTE: return 0;
    case NUMRESERVED: return 20;
    case 108: return 24;                      /* COLORRES */
    case 110: case 111: return 0;             /* PHYSICALWIDTH/HEIGHT */
    case 116: return 60;                      /* VREFRESH */
    case 117: return Apxw.Width;              /* DESKTOPVERTRES */
    case 118: return Apxw.Width;
    case 119: return 0;                       /* BLTALIGNMENT */
    case 120: return 0xFFFF;                  /* SHADEBLENDCAPS */
    case 121: return 0;                       /* COLORMGMTCAPS */
    }
    return 0;
}
