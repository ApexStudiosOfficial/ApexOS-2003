/*
 * font.c - anti-aliased bitmap fonts (APXF format produced by mkassets.py)
 */
#include "apxwin.h"
#include "../boot/inc/apxlz.h"

#pragma pack(push, 1)
typedef struct {
    char Magic[4];
    USHORT Version, Count;
    SHORT Ascent, Descent, LineHeight;
    USHORT PixelSize;
} APXF_HEADER;

typedef struct _APXGLYPH {
    ULONG CodePoint;
    SHORT Advance;          /* 1/16 pixel */
    SHORT BearingX, BearingY;
    USHORT Width, Height;
    ULONG Offset;
} APXGLYPH;
#pragma pack(pop)

static PAPXFONT FontFromMemory(PUCHAR data, ULONG size);

PAPXFONT FontLoad(PCSTR ModuleName)
{
    ULONG size;
    PUCHAR data = KeFindBootModule(ModuleName, &size);
    if (!data || size < sizeof(APXF_HEADER) || memcmp(data, "APXF", 4)) {
        DbgPrint("ApexWin: font %s missing\n", ModuleName);
        return NULL;
    }
    return FontFromMemory(data, size);
}

/* a font file on disk (the browser's), maybe APXZ-compressed; it stays in memory */
PAPXFONT FontLoadFile(PCWSTR Path)
{
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &data, &size))) return NULL;
    ULONG raw = apxlz_size(data, size);
    if (raw) {
        PUCHAR out = ExAllocatePoolWithTag(NonPagedPool, raw, 'tnoF');
        if (!out || apxlz_decompress(data, size, out, raw) != raw) { if (out) ExFreePool(out); ExFreePool(data); return NULL; }
        ExFreePool(data);
        data = out;
        size = raw;
    }
    if (size < sizeof(APXF_HEADER) || memcmp(data, "APXF", 4)) { ExFreePool(data); return NULL; }
    PAPXFONT f = FontFromMemory(data, size);
    if (!f) ExFreePool(data);
    return f;
}

static PAPXFONT FontFromMemory(PUCHAR data, ULONG size)
{
    UNREFERENCED_PARAMETER(size);
    APXF_HEADER *h = (APXF_HEADER *)data;
    PAPXFONT f = ExAllocatePoolZero(NonPagedPool, sizeof(APXFONT), 'tnoF');
    if (!f) return NULL;
    f->Ascent = h->Ascent;
    f->Descent = h->Descent;
    f->LineHeight = h->LineHeight;
    f->PixelSize = (SHORT)h->PixelSize;
    f->GlyphCount = h->Count;
    f->Glyphs = (APXGLYPH *)(h + 1);
    f->Bitmaps = (PUCHAR)(f->Glyphs + h->Count);
    for (ULONG i = 0; i < f->GlyphCount; i++)
        if (f->Glyphs[i].CodePoint < 128)
            f->Ascii[f->Glyphs[i].CodePoint] = &f->Glyphs[i];
    return f;
}

static APXGLYPH *FontFindGlyph(PAPXFONT F, ULONG Cp)
{
    if (Cp < 128) return F->Ascii[Cp] ? F->Ascii[Cp] : F->Ascii['?'];
    if (Cp == 0xA0 || (Cp >= 0x2000 && Cp <= 0x200A) || Cp == 0x202F || Cp == 0x205F || Cp == 0x3000) return F->Ascii[' '];   /* spaces */
    if (Cp == 0xAD || (Cp >= 0x200B && Cp <= 0x200F) || Cp == 0xFEFF || Cp == 0x2060 || (Cp >= 0xFE00 && Cp <= 0xFE0F)) return NULL;  /* invisible */
    ULONG lo = 0, hi = F->GlyphCount;             /* glyphs are stored in code point order */
    while (lo < hi) {
        ULONG mid = (lo + hi) / 2;
        if (F->Glyphs[mid].CodePoint < Cp) lo = mid + 1; else hi = mid;
    }
    if (lo < F->GlyphCount && F->Glyphs[lo].CodePoint == Cp) return &F->Glyphs[lo];
    return F->Ascii['?'];
}

static ULONG Utf8Next(PCSTR *P)
{
    const UCHAR *s = (const UCHAR *)*P;
    ULONG c = *s++;
    if (c >= 0xC0 && c < 0xE0 && (*s & 0xC0) == 0x80) {
        c = ((c & 0x1F) << 6) | (*s++ & 0x3F);
    } else if (c >= 0xE0 && c < 0xF0 && (s[0] & 0xC0) == 0x80 && (s[1] & 0xC0) == 0x80) {
        c = ((c & 0x0F) << 12) | ((s[0] & 0x3F) << 6) | (s[1] & 0x3F);
        s += 2;
    } else if (c >= 0x80) {
        c = '?';
    }
    *P = (PCSTR)s;
    return c;
}

static inline ULONG Mix(ULONG d, ULONG s, ULONG a)
{
    ULONG ia = 255 - a;
    ULONG rb = (s & 0xFF00FF) * a + (d & 0xFF00FF) * ia + 0x800080;
    rb = ((rb + ((rb >> 8) & 0xFF00FF)) >> 8) & 0xFF00FF;
    ULONG g = (s & 0x00FF00) * a + (d & 0x00FF00) * ia + 0x008000;
    g = ((g + ((g >> 8) & 0x00FF00)) >> 8) & 0x00FF00;
    return 0xFF000000 | rb | g;
}

LONG FontMeasure(PAPXFONT F, PCSTR Text)
{
    if (!F) return 0;
    LONG pen = 0;
    while (*Text) {
        APXGLYPH *g = FontFindGlyph(F, Utf8Next(&Text));
        if (g) pen += g->Advance;
    }
    return (pen + 8) >> 4;
}

/* the first Length bytes of Text */
LONG FontMeasureN(PAPXFONT F, PCSTR Text, ULONG Length)
{
    if (!F) return 0;
    LONG pen = 0;
    PCSTR end = Text + Length;
    while (Text < end && *Text) {
        APXGLYPH *g = FontFindGlyph(F, Utf8Next(&Text));
        if (g) pen += g->Advance;
    }
    return (pen + 8) >> 4;
}

LONG FontDrawN(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Text, ULONG Length, ULONG Color)
{
    CHAR b[512];
    ULONG n = MIN(Length, (ULONG)sizeof(b) - 1);
    memcpy(b, Text, n);
    b[n] = 0;
    return FontDraw(S, F, X, Baseline, b, Color);
}

LONG FontDraw(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Text, ULONG Color)
{
    if (!F) return 0;
    LONG lh = F->LineHeight > 0 ? F->LineHeight : 32;
    if (Baseline + lh < S->Clip.top || Baseline - lh >= S->Clip.bottom) return FontMeasure(F, Text);   /* off the clip */
    ULONG ca = GetA(Color);
    LONG pen = X << 4;
    while (*Text) {
        APXGLYPH *g = FontFindGlyph(F, Utf8Next(&Text));
        if (!g) continue;
        LONG gx = ((pen + 8) >> 4) + g->BearingX;
        LONG gy = Baseline + g->BearingY;
        if (gx >= S->Clip.right || gx + g->Width <= S->Clip.left) { pen += g->Advance; continue; }
        PUCHAR bm = F->Bitmaps + g->Offset;
        if (Apxw.ClearType) {                        /* ClearType: each of a pixel's red, green and blue stripes */
            for (LONG y = 0; y < g->Height; y++) {  /* takes its own share of the edge, red on the left */
                LONG py = gy + y;
                if (py < S->Clip.top || py >= S->Clip.bottom) continue;
                PULONG row = S->Bits + py * S->Stride;
                PUCHAR line = bm + y * g->Width;
                for (LONG x = -1; x <= g->Width; x++) {
                    LONG px = gx + x;
                    if (px < S->Clip.left || px >= S->Clip.right) continue;
                    ULONG cl = x > 0 ? line[x - 1] : 0, cc = x >= 0 && x < g->Width ? line[x] : 0, cr = x + 1 < g->Width ? line[x + 1] : 0;
                    if (!(cl | cc | cr)) continue;
                    ULONG ar = (2 * cl + 5 * cc + cr) * ca / (8 * 255), ag = (cl + 6 * cc + cr) * ca / (8 * 255), ab = (cl + 5 * cc + 2 * cr) * ca / (8 * 255);
                    ULONG d = row[px];
                    ULONG r = (GetR(d) * (255 - ar) + GetR(Color) * ar) / 255, gg = (GetG(d) * (255 - ag) + GetG(Color) * ag) / 255,
                          b = (GetB(d) * (255 - ab) + GetB(Color) * ab) / 255;
                    row[px] = (d & 0xFF000000) | RGB(r, gg, b);
                }
            }
            pen += g->Advance;
            continue;
        }
        for (LONG y = 0; y < g->Height; y++) {
            LONG py = gy + y;
            if (py < S->Clip.top || py >= S->Clip.bottom) continue;
            PULONG row = S->Bits + py * S->Stride;
            for (LONG x = 0; x < g->Width; x++) {
                LONG px = gx + x;
                if (px < S->Clip.left || px >= S->Clip.right) continue;
                ULONG cov = bm[y * g->Width + x];
                if (!cov) continue;
                ULONG a = (cov * ca + 127) / 255;
                row[px] = Mix(row[px], Color, a);
            }
        }
        pen += g->Advance;
    }
    return (pen - (X << 4) + 8) >> 4;
}

/* text with a soft halo behind it, the classic glass-caption look */
LONG FontDrawGlow(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Text, ULONG Color, ULONG Glow)
{
    static const signed char off[][2] = {
        { -2, 0 }, { 2, 0 }, { 0, -2 }, { 0, 2 }, { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 },
        { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
    for (ULONG i = 0; i < ARRAYSIZE(off); i++)
        FontDraw(S, F, X + off[i][0], Baseline + off[i][1], Text, Glow);
    return FontDraw(S, F, X, Baseline, Text, Color);
}

/* draw, truncating with an ellipsis when wider than MaxWidth */
LONG FontDrawFit(PSURFACE S, PAPXFONT F, LONG X, LONG Baseline, PCSTR Text, ULONG Color, LONG MaxWidth)
{
    if (FontMeasure(F, Text) <= MaxWidth)
        return FontDraw(S, F, X, Baseline, Text, Color);
    CHAR buf[256];
    SIZE_T n = MIN(strlen(Text), sizeof(buf) - 4);
    memcpy(buf, Text, n);
    while (n > 0) {
        n--;
        while (n > 0 && ((UCHAR)buf[n] & 0xC0) == 0x80) n--;   /* don't split UTF-8 */
        strcpy(buf + n, "\xE2\x80\xA6");                        /* … */
        if (FontMeasure(F, buf) <= MaxWidth) break;
    }
    return FontDraw(S, F, X, Baseline, buf, Color);
}
