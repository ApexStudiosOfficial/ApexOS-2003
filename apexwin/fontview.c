/*
 * fontview.c - Apex99's Font Viewer: opening an OpenType (.otf) or TrueType (.ttf) font shows what it
 * looks like, as Windows 2000's did: its name, the kind of font, the file's size and version, the
 * alphabet, then a sentence at 12, 18, 24, 36, 48, 60 and 72 pixels. Done closes it. The glyphs come
 * from fp_otf.c (stb_truetype: CFF and TrueType outlines, with kerning).
 *
 * Control Panel's Fonts opens the system's FONTS folder, where Apex99's own fonts are: the bitmap
 * .FNT fonts the desktop draws with, and the OpenType ones (Apex Sans OT, Apex Serif).
 */
#include "shell.h"
#include "fp_codec.h"

SHWINDOW FontViewWindow;

static ApxOtf *Font;
static CHAR Family[96], Full[120], Version[96], Kind[48], FileName[120], SizeText[32];
static LONG Scroll, ContentH;
static WCHAR FontPath[260];

#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW RGB(128, 128, 128)
#define DARK   RGB(64, 64, 64)
enum { FV_DONE = EL_FIRST, FV_PRINT };

/* a line of text in the font: each glyph's coverage blended onto the surface (clipped); the width */
static LONG OtfDraw(PSURFACE s, LONG X, LONG Baseline, PCSTR Text, int Px, ULONG Color)
{
    if (!Font) return 0;
    LONG pen64 = (LONG)X * 64;
    ULONG r = GetR(Color), g = GetG(Color), b = GetB(Color);
    RECT cl = s->Clip;
    for (PCSTR p = Text; *p; p++) {
        int w, h, xo, yo, adv;
        unsigned char *bm = ApxOtfGlyph(Font, (UCHAR)*p, (UCHAR)p[1], Px, &w, &h, &xo, &yo, &adv);
        LONG gx = pen64 / 64 + xo, gy = Baseline + yo;
        if (bm) {
            for (int y = 0; y < h; y++) {
                LONG sy = gy + y;
                if (sy < cl.top || sy >= cl.bottom) continue;
                PULONG row = s->Bits + sy * s->Stride;
                for (int x = 0; x < w; x++) {
                    LONG sx = gx + x;
                    ULONG a = bm[y * w + x];
                    if (!a || sx < cl.left || sx >= cl.right) continue;
                    ULONG d = row[sx];
                    ULONG nr = (r * a + GetR(d) * (255 - a)) / 255, ng = (g * a + GetG(d) * (255 - a)) / 255, nb = (b * a + GetB(d) * (255 - a)) / 255;
                    row[sx] = 0xFF000000 | (nr << 16) | (ng << 8) | nb;
                }
            }
            ShCodecFree(bm);
        }
        pen64 += adv;
    }
    return pen64 / 64 - X;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    /* the buttons along the top: Done, Print */
    ShDrawButton(s, MakeRect(c.left + 8, c.top + 6, 76, 24), "Done", w->Hot == FV_DONE, w->Pressed == FV_DONE);
    ShDrawButton(s, MakeRect(c.left + 90, c.top + 6, 76, 24), "Print", w->Hot == FV_PRINT, w->Pressed == FV_PRINT);
    RECT pg = (RECT){ c.left + 4, c.top + 36, c.right - 4, c.bottom - 4 };
    GdiFillRect(s, pg, RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(pg.left, pg.top, pg.right - pg.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(pg.left, pg.top, 1, pg.bottom - pg.top), SHADOW);
    RECT clip = s->Clip, pc;
    RECT inner = { pg.left + 2, pg.top + 2, pg.right - 2, pg.bottom - 2 };
    IntersectRect(&pc, &clip, &inner);
    GdiSetClip(s, &pc);
    LONG x = pg.left + 16, y = pg.top + 14 - Scroll;
    if (!Font) {
        ShDrawWrapped(s, Apxw.FontUi, x, y + 16, pg.right - pg.left - 32, "This isn't an OpenType or TrueType font ApexOS 2003 can read.", RGB(0, 0, 0), 4);
        GdiSetClip(s, &clip);
        return;
    }
    OtfDraw(s, x, y + 30, Full[0] ? Full : Family, 30, RGB(0, 0, 0));
    y += 44;
    GdiFillRect(s, MakeRect(x, y, pg.right - pg.left - 32, 1), SHADOW);
    y += 20;
    CHAR b[200];
    _snprintf(b, sizeof(b), "%s", Kind); FontDraw(s, Apxw.FontUiBold, x, y, b, RGB(0, 0, 0)); y += 18;
    _snprintf(b, sizeof(b), "Typeface name: %s", Family); FontDraw(s, Apxw.FontUi, x, y, b, RGB(0, 0, 0)); y += 17;
    _snprintf(b, sizeof(b), "File size: %s", SizeText); FontDraw(s, Apxw.FontUi, x, y, b, RGB(0, 0, 0)); y += 17;
    if (Version[0]) { _snprintf(b, sizeof(b), "%s", Version); FontDrawFit(s, Apxw.FontUi, x, y, b, RGB(0, 0, 0), pg.right - x - 16); y += 17; }
    y += 8;
    GdiFillRect(s, MakeRect(x, y, pg.right - pg.left - 32, 1), SHADOW);
    y += 30;
    OtfDraw(s, x, y, "abcdefghijklmnopqrstuvwxyz", 18, RGB(0, 0, 0)); y += 24;
    OtfDraw(s, x, y, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 18, RGB(0, 0, 0)); y += 24;
    OtfDraw(s, x, y, "1234567890.:,;'\"(!?) +-*/=", 18, RGB(0, 0, 0)); y += 18;
    GdiFillRect(s, MakeRect(x, y, pg.right - pg.left - 32, 1), SHADOW);
    static const int sizes[] = { 12, 18, 24, 36, 48, 60, 72 };
    for (ULONG i = 0; i < ARRAYSIZE(sizes); i++) {
        y += sizes[i] + 14;
        _snprintf(b, sizeof(b), "%d", sizes[i]);
        FontDraw(s, Apxw.FontSmall, x, y, b, RGB(0, 0, 0));
        OtfDraw(s, x + 28, y, "The quick brown fox jumps over the lazy dog. 1234567890", sizes[i], RGB(0, 0, 0));
    }
    ContentH = y + 30 + Scroll - (pg.top + 14);
    GdiSetClip(s, &clip);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = MakeRect(c.left + 8, c.top + 6, 76, 24);
    if (PtInRect(&r, x, y)) return FV_DONE;
    r = MakeRect(c.left + 90, c.top + 6, 76, 24);
    if (PtInRect(&r, x, y)) return FV_PRINT;
    return 0;
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    static PCSTR const ok[] = { "OK" };
    if (id == FV_DONE) ShCloseWindow(w);
    else if (id == FV_PRINT) ShMessageBox(w, "Print", "There is no printer installed.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    RECT c = ShClientRect(w);
    LONG view = c.bottom - c.top - 40;
    Scroll = CLAMP(Scroll - Delta, 0, MAX(0, ContentH - view));
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && (k->Code == 0x50 || k->Code == 0x48)) Wheel(w, k->Code == 0x50 ? -40 : 40);
    else if (k->E0 && (k->Code == 0x51 || k->Code == 0x49)) Wheel(w, k->Code == 0x51 ? -300 : 300);
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Font) { ApxOtfClose(Font); Font = NULL; } return TRUE; }

static CHAR TitleBuf[140];
VOID FontViewOpenFile(PCWSTR Path)
{
    if (Font) { ApxOtfClose(Font); Font = NULL; }
    wcsncpy(FontPath, Path, ARRAYSIZE(FontPath) - 1);
    Family[0] = Full[0] = Version[0] = 0;
    PCWSTR leaf = wcsrchr(Path, L'\\');
    ShUtf16ToUtf8(FileName, sizeof(FileName), leaf ? leaf + 1 : Path, (ULONG)wcslen(leaf ? leaf + 1 : Path));
    PVOID data;
    ULONG size;
    if (NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) {
        Font = ApxOtfOpen(data, (int)size);
        ExFreePool(data);
        ShFormatSize(SizeText, sizeof(SizeText), size);
    }
    if (Font) {
        ApxOtfName(Font, 1, Family, sizeof(Family));
        ApxOtfName(Font, 4, Full, sizeof(Full));
        ApxOtfName(Font, 5, Version, sizeof(Version));
        strcpy(Kind, ApxOtfIsCff(Font) ? "OpenType Font (PostScript outlines)" : "OpenType Font (TrueType outlines)");
        if (!Family[0]) strcpy(Family, FileName);
    }
    _snprintf(TitleBuf, sizeof(TitleBuf), "%s (%s)", Full[0] ? Full : FileName, Font && ApxOtfIsCff(Font) ? "OpenType" : "TrueType");
    FontViewWindow.Title = TitleBuf;
    Scroll = 0;
    ShOpenWindow(&FontViewWindow);
    ShBringToFront(&FontViewWindow);
    ShInvalidateWindow(&FontViewWindow);
}

BOOLEAN ShIsFontFileName(PCWSTR Name)
{
    SIZE_T n = wcslen(Name);
    return n > 4 && (!_wcsicmp(Name + n - 4, L".otf") || !_wcsicmp(Name + n - 4, L".ttf"));
}

/* Control Panel's Fonts: the system's FONTS folder */
VOID FontsFolderOpen(VOID)
{
    HANDLE h;
    if (NT_SUCCESS(ZwOpenFile(&h, L"C:\\ApexOS\\FONTS", FILE_DIRECTORY_FILE))) { ZwClose(h); ExplorerOpenFolder(L"C:\\ApexOS\\FONTS"); return; }
    for (WCHAR l = 'D'; l <= 'Z'; l++) {                 /* not installed: the disc's */
        WCHAR p[32];
        _snwprintf(p, ARRAYSIZE(p), L"%c:\\APEX\\FONTS", l);
        if (NT_SUCCESS(ZwOpenFile(&h, p, FILE_DIRECTORY_FILE))) { ZwClose(h); ExplorerOpenFolder(p); return; }
    }
}

VOID FontViewInitialize(VOID)
{
    SHWINDOW *w = &FontViewWindow;
    w->Title = "Font Viewer";
    w->Icon = ShIcons.Fonts16;
    w->Rect = MakeRect(150, 50, 640 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 400; w->MinH = 300;
    w->Paint = Paint; w->HitTest = HitTest; w->Click = Click; w->Wheel = Wheel; w->Key = Key; w->QueryClose = QueryClose;
    ShRegisterWindow(w);
}
