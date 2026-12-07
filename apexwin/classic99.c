/*
 * classic99.c - Apex99's classic dialog controls, drawn as Apex97 and Windows 2000 drew them: raised
 * and sunken edges, etched group boxes, push buttons with a black frame round the default one,
 * drop-down lists, check boxes, property-sheet tabs, a slider and a little monitor. Display
 * Properties, Desktop Themes and Control Panel use them. The face colour is the scheme's own
 * (ShY2kFace), so a colour scheme from the Colors tab reaches them too.
 */
#include "shell.h"

#define FACE   ShY2kFace
#define WHITE  RGB(255, 255, 255)
#define SHADOW RGB(128, 128, 128)
#define DARK   RGB(64, 64, 64)
#define BLACK  RGB(0, 0, 0)

VOID Cl99Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}

VOID Cl99Raised(PSURFACE s, RECT r)
{
    Cl99Edge(s, r, WHITE, DARK);
    Cl99Edge(s, InflateRectR(r, -1), FACE, SHADOW);
}

VOID Cl99Sunken(PSURFACE s, RECT r, ULONG Fill)
{
    Cl99Edge(s, r, SHADOW, WHITE);
    Cl99Edge(s, InflateRectR(r, -1), DARK, FACE);
    if (Fill) GdiFillRect(s, InflateRectR(r, -2), Fill);
}

/* an etched frame with its title in a gap of the top line */
VOID Cl99Group(PSURFACE s, RECT r, PCSTR Title)
{
    Cl99Edge(s, MakeRect(r.left, r.top, r.right - r.left - 1, r.bottom - r.top - 1), SHADOW, SHADOW);
    Cl99Edge(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 1, r.bottom - r.top - 1), WHITE, WHITE);
    GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, r.right - r.left - 3, 1), WHITE);
    if (Title && *Title) {
        LONG tw = FontMeasure(Apxw.FontUi, Title);
        GdiFillRect(s, MakeRect(r.left + 6, r.top - 2, tw + 6, 6), FACE);
        FontDraw(s, Apxw.FontUi, r.left + 9, r.top + 4, Title, BLACK);
    }
}

static VOID Dotted(PSURFACE s, RECT r)
{
    for (LONG x = r.left; x < r.right; x += 2) { GdiFillRect(s, MakeRect(x, r.top, 1, 1), BLACK); GdiFillRect(s, MakeRect(x, r.bottom - 1, 1, 1), BLACK); }
    for (LONG y = r.top; y < r.bottom; y += 2) { GdiFillRect(s, MakeRect(r.left, y, 1, 1), BLACK); GdiFillRect(s, MakeRect(r.right - 1, y, 1, 1), BLACK); }
}

/* text that can't be used: white, with the grey on top a pixel up and left (engraved) */
VOID Cl99TextDim(PSURFACE s, LONG x, LONG y, PCSTR Text)
{
    FontDraw(s, Apxw.FontUi, x + 1, y + 1, Text, WHITE);
    FontDraw(s, Apxw.FontUi, x, y, Text, SHADOW);
}

VOID Cl99Button(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Pressed, BOOLEAN Default, BOOLEAN Enabled)
{
    GdiFillRect(s, r, FACE);
    RECT b = r;
    if (Default && Enabled) { Cl99Edge(s, r, BLACK, BLACK); b = InflateRectR(r, -1); }
    if (Pressed && Enabled) { Cl99Edge(s, b, SHADOW, SHADOW); }
    else { Cl99Edge(s, b, WHITE, DARK); Cl99Edge(s, InflateRectR(b, -1), FACE, SHADOW); }
    LONG tw = FontMeasure(Apxw.FontUi, Text);
    LONG x = (r.left + r.right - tw) / 2 + (Pressed ? 1 : 0), y = (r.top + r.bottom) / 2 + 5 + (Pressed ? 1 : 0);
    if (Enabled) FontDraw(s, Apxw.FontUi, x, y, Text, BLACK); else Cl99TextDim(s, x, y, Text);
    if (Default && Enabled) Dotted(s, InflateRectR(r, -4));
}

/* the little down arrow */
static VOID Arrow(PSURFACE s, LONG cx, LONG cy, BOOLEAN Up, ULONG Color)
{
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(cx - 3 + i, Up ? cy + 1 - i : cy - 1 + i, 7 - 2 * i, 1), Color);
}

VOID Cl99Combo(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Enabled)
{
    Cl99Sunken(s, r, Enabled ? WHITE : FACE);
    RECT b = MakeRect(r.right - 18, r.top + 2, 16, r.bottom - r.top - 4);
    GdiFillRect(s, b, FACE);
    Cl99Edge(s, b, FACE, DARK);
    Cl99Edge(s, InflateRectR(b, -1), WHITE, SHADOW);
    Arrow(s, b.left + 8, (b.top + b.bottom) / 2, FALSE, Enabled ? BLACK : SHADOW);
    RECT clip = s->Clip, tc;
    if (IntersectRect(&tc, &clip, &(RECT){ r.left + 2, r.top, b.left - 1, r.bottom })) {
        GdiSetClip(s, &tc);
        FontDraw(s, Apxw.FontUi, r.left + 5, (r.top + r.bottom) / 2 + 5, Text, Enabled ? BLACK : SHADOW);
        GdiSetClip(s, &clip);
    }
}

VOID Cl99Check(PSURFACE s, LONG x, LONG y, BOOLEAN Checked, BOOLEAN Enabled)
{
    RECT r = MakeRect(x, y, 13, 13);
    Cl99Sunken(s, r, Enabled ? WHITE : FACE);
    if (!Checked) return;
    ULONG c = Enabled ? BLACK : SHADOW;
    for (LONG i = 0; i < 7; i++) {             /* the tick: down for three, up for four */
        LONG yy = i < 3 ? y + 5 + i : y + 7 - (i - 2);
        GdiFillRect(s, MakeRect(x + 3 + i, yy, 1, 3), c);
    }
}

/* a check box with its label: the rectangle to click */
RECT Cl99CheckLabel(PSURFACE s, LONG x, LONG y, PCSTR Text, BOOLEAN Checked, BOOLEAN Enabled)
{
    if (s) {
        Cl99Check(s, x, y, Checked, Enabled);
        if (Enabled) FontDraw(s, Apxw.FontUi, x + 19, y + 11, Text, BLACK); else Cl99TextDim(s, x + 19, y + 11, Text);
    }
    return MakeRect(x, y - 2, 22 + FontMeasure(Apxw.FontUi, Text), 17);
}

/* property-sheet tabs along the top of Page; the chosen one joins the page. Out gets each tab's rectangle */
VOID Cl99Tabs(PSURFACE s, RECT Page, PCSTR const *Names, int Count, int Current, RECT *Out)
{
    LONG x = Page.left + 2;
    for (int i = 0; i < Count; i++) {
        LONG w = FontMeasure(Apxw.FontUi, Names[i]) + 14;
        Out[i] = MakeRect(x, Page.top - 18, w, 18);
        x += w;
    }
    if (!s) return;
    GdiFillRect(s, Page, FACE);
    Cl99Edge(s, Page, WHITE, DARK);
    Cl99Edge(s, InflateRectR(Page, -1), FACE, SHADOW);
    for (int i = 0; i < Count; i++) {
        RECT t = Out[i];
        BOOLEAN on = i == Current;
        if (on) t = (RECT){ t.left - 2, t.top - 2, t.right + 2, t.bottom + 1 };
        GdiFillRect(s, t, FACE);
        GdiFillRect(s, MakeRect(t.left, t.top + 2, 1, t.bottom - t.top - 2), WHITE);          /* left */
        GdiFillRect(s, MakeRect(t.left + 1, t.top + 1, 1, 1), WHITE);
        GdiFillRect(s, MakeRect(t.left + 2, t.top, t.right - t.left - 4, 1), WHITE);          /* top */
        GdiFillRect(s, MakeRect(t.right - 2, t.top + 1, 1, 1), DARK);
        GdiFillRect(s, MakeRect(t.right - 1, t.top + 2, 1, t.bottom - t.top - 2), DARK);     /* right */
        GdiFillRect(s, MakeRect(t.right - 2, t.top + 2, 1, t.bottom - t.top - 2), SHADOW);
        if (on) GdiFillRect(s, MakeRect(t.left + 1, Page.top, t.right - t.left - 3, 1), FACE);   /* no line under it */
        LONG tw = FontMeasure(Apxw.FontUi, Names[i]);
        FontDraw(s, Apxw.FontUi, (t.left + t.right - tw) / 2, t.top + (on ? 14 : 13), Names[i], BLACK);
    }
}

/* a horizontal slider: Pos of Max */
VOID Cl99Slider(PSURFACE s, RECT r, ULONG Pos, ULONG Max)
{
    LONG cy = (r.top + r.bottom) / 2;
    Cl99Sunken(s, MakeRect(r.left, cy - 2, r.right - r.left, 4), FACE);
    for (ULONG i = 0; i <= Max; i++) {
        LONG tx = r.left + 5 + (LONG)((r.right - r.left - 11) * (LONGLONG)i / MAX(Max, 1u));
        GdiFillRect(s, MakeRect(tx, r.bottom - 3, 1, 4), BLACK);
    }
    LONG x = r.left + (LONG)((r.right - r.left - 11) * (LONGLONG)MIN(Pos, Max) / MAX(Max, 1u));
    RECT t = MakeRect(x, cy - 10, 11, 18);
    GdiFillRect(s, t, FACE);
    Cl99Edge(s, t, WHITE, DARK);
    Cl99Edge(s, InflateRectR(t, -1), FACE, SHADOW);
}

/* which of 0..Max a click at X on the slider means */
ULONG Cl99SliderPos(RECT r, LONG X, ULONG Max)
{
    LONG span = MAX(r.right - r.left - 11, 1);
    LONG v = ((X - r.left - 5) * (LONG)Max + span / 2) / span;
    return (ULONG)CLAMP(v, 0, (LONG)Max);
}

/* the up and down arrows of a spin box: 0 the top half, 1 the bottom */
VOID Cl99Spin(PSURFACE s, RECT r)
{
    LONG h = (r.bottom - r.top) / 2;
    for (int i = 0; i < 2; i++) {
        RECT b = MakeRect(r.left, r.top + i * h, r.right - r.left, h);
        GdiFillRect(s, b, FACE);
        Cl99Edge(s, b, WHITE, DARK);
        Arrow(s, (b.left + b.right) / 2, (b.top + b.bottom) / 2 - (i ? 1 : 0), i == 0, BLACK);
    }
}

/* a horizontal fade, for title bars */
VOID Cl99Fade(PSURFACE s, RECT r, ULONG A, ULONG B)
{
    if (SH_PALETTED(SH_DEPTH)) { GdiFillRect(s, r, A); return; }      /* like Windows: no gradients in 256 colours or fewer */
    LONG w = MAX(r.right - r.left, 1);
    for (LONG x = 0; x < w; x++) {
        ULONG t = (ULONG)(x * 255 / w);
        ULONG c = RGB((GetR(A) * (255 - t) + GetR(B) * t) / 255, (GetG(A) * (255 - t) + GetG(B) * t) / 255, (GetB(A) * (255 - t) + GetB(B) * t) / 255);
        GdiFillRect(s, MakeRect(r.left + x, r.top, 1, r.bottom - r.top), c);
    }
}

/* the monitor of Display Properties and Desktop Themes; its screen's rectangle */
RECT Cl99Monitor(PSURFACE s, LONG Cx, LONG Top)
{
    RECT body = MakeRect(Cx - 92, Top, 184, 136);
    RECT scr = MakeRect(body.left + 12, body.top + 11, 160, 112);
    if (!s) return scr;
    GdiFillRect(s, body, RGB(212, 208, 200));
    Cl99Edge(s, body, WHITE, DARK);
    Cl99Edge(s, InflateRectR(body, -1), RGB(212, 208, 200), SHADOW);
    Cl99Edge(s, InflateRectR(scr, 1), SHADOW, WHITE);
    GdiFillRect(s, MakeRect(body.right - 22, body.bottom - 7, 8, 3), RGB(40, 170, 60));            /* the power light */
    RECT neck = MakeRect(Cx - 26, body.bottom, 52, 8);
    GdiFillRect(s, neck, RGB(192, 192, 192));
    GdiFillRect(s, MakeRect(neck.right - 1, neck.top, 1, neck.bottom - neck.top), SHADOW);
    RECT foot = MakeRect(Cx - 50, neck.bottom, 100, 7);
    GdiFillRect(s, foot, RGB(212, 208, 200));
    Cl99Edge(s, foot, WHITE, DARK);
    return scr;
}

/* a list box's white well with the rows' text; Sel highlighted (the scheme's selection colour) */
VOID Cl99List(PSURFACE s, RECT r, PCSTR const *Items, int Count, int Top, int Sel, LONG RowH)
{
    Cl99Sunken(s, r, WHITE);
    RECT clip = s->Clip, in = InflateRectR(r, -2), ic;
    if (!IntersectRect(&ic, &clip, &in)) return;
    GdiSetClip(s, &ic);
    for (int i = Top; i < Count; i++) {
        LONG y = in.top + (i - Top) * RowH;
        if (y >= in.bottom) break;
        BOOLEAN sel = i == Sel;
        if (sel) GdiFillRect(s, MakeRect(in.left, y, in.right - in.left, RowH), ShY2kHot);
        FontDraw(s, Apxw.FontUi, in.left + 3, y + RowH - 4, Items[i], sel ? WHITE : BLACK);
    }
    GdiSetClip(s, &clip);
}

/* a menu bar: the names, the hot one raised, the open (pressed) one sunken, as Windows 2000's */
VOID Cl99MenuBar(PSURFACE s, RECT Bar, PCSTR const *Names, int Count, int Hot, int Pressed, RECT *Out)
{
    GdiFillRect(s, Bar, FACE);
    LONG x = Bar.left + 2;
    for (int i = 0; i < Count; i++) {
        LONG w = FontMeasure(Apxw.FontUi, Names[i]) + 14;
        RECT r = MakeRect(x, Bar.top + 1, w, Bar.bottom - Bar.top - 2);
        if (Out) Out[i] = r;
        if (i == Pressed) Cl99Edge(s, r, SHADOW, WHITE);
        else if (i == Hot) Cl99Edge(s, r, WHITE, SHADOW);
        FontDraw(s, Apxw.FontUi, r.left + 7 + (i == Pressed), (r.top + r.bottom) / 2 + 5 + (i == Pressed), Names[i], BLACK);
        x += w;
    }
}

/* a scroll bar: raised arrow buttons, a dotted track, a raised thumb (Pos of Total, Page showing) */
VOID Cl99ScrollBar(PSURFACE s, RECT r, BOOLEAN Vertical, LONG Pos, LONG Page, LONG Total)
{
    LONG sb = Vertical ? r.right - r.left : r.bottom - r.top;
    for (LONG y = r.top; y < r.bottom; y++)                 /* the track: white and face, alternating */
        for (LONG x = r.left + ((y ^ r.left) & 1); x < r.right; x += 2) GdiFillRect(s, MakeRect(x, y, 1, 1), WHITE);
    for (LONG y = r.top; y < r.bottom; y++)
        for (LONG x = r.left + (((y ^ r.left) & 1) ^ 1); x < r.right; x += 2) GdiFillRect(s, MakeRect(x, y, 1, 1), FACE);
    for (int k = 0; k < 2; k++) {
        RECT a = Vertical ? (k ? MakeRect(r.left, r.bottom - sb, sb, sb) : MakeRect(r.left, r.top, sb, sb))
                          : (k ? MakeRect(r.right - sb, r.top, sb, sb) : MakeRect(r.left, r.top, sb, sb));
        GdiFillRect(s, a, FACE);
        Cl99Edge(s, a, FACE, DARK);
        Cl99Edge(s, InflateRectR(a, -1), WHITE, SHADOW);
        LONG cx = (a.left + a.right) / 2, cy = (a.top + a.bottom) / 2;
        for (LONG d = 0; d < 4; d++) {
            if (Vertical) GdiFillRect(s, MakeRect(cx - d, k ? cy + 1 - d : cy - 2 + d, d * 2 + 1, 1), BLACK);
            else GdiFillRect(s, MakeRect(k ? cx + 1 - d : cx - 2 + d, cy - d, 1, d * 2 + 1), BLACK);
        }
    }
    LONG len = Vertical ? r.bottom - r.top : r.right - r.left, track = len - 2 * sb;
    if (track <= 8 || Total <= Page) return;
    LONG thumb = MAX(8, track * Page / Total), at = (track - thumb) * Pos / MAX(1, Total - Page);
    RECT t = Vertical ? MakeRect(r.left, r.top + sb + at, sb, thumb) : MakeRect(r.left + sb + at, r.top, thumb, sb);
    GdiFillRect(s, t, FACE);
    Cl99Edge(s, t, FACE, DARK);
    Cl99Edge(s, InflateRectR(t, -1), WHITE, SHADOW);
}

/* a status bar: sunken panes, from the right (Widths[0] is the leftmost; 0 = the rest) */
VOID Cl99StatusBar(PSURFACE s, RECT r, PCSTR const *Texts, const LONG *Widths, int Count)
{
    GdiFillRect(s, r, FACE);
    LONG x = r.right - 2;
    for (int i = Count - 1; i >= 0; i--) {
        LONG w = Widths[i] ? Widths[i] : x - r.left - 2;
        RECT p = MakeRect(x - w, r.top + 2, w, r.bottom - r.top - 3);
        if (p.left < r.left) p.left = r.left;
        Cl99Edge(s, p, SHADOW, WHITE);
        RECT clip = s->Clip, pc, in = InflateRectR(p, -1);
        if (Texts[i] && IntersectRect(&pc, &clip, &in)) {
            GdiSetClip(s, &pc);
            FontDraw(s, Apxw.FontUi, p.left + 4, (p.top + p.bottom) / 2 + 5, Texts[i], BLACK);
            GdiSetClip(s, &clip);
        }
        x = p.left - 2;
    }
}

/* a toolbar button: flat until hot (raised) or pressed / on (sunken) */
VOID Cl99ToolButton(PSURFACE s, RECT r, BOOLEAN Hot, BOOLEAN Down)
{
    if (Down) {
        for (LONG y = r.top + 1; y < r.bottom - 1; y++)
            for (LONG x = r.left + 1 + ((y + r.left) & 1); x < r.right - 1; x += 2) GdiFillRect(s, MakeRect(x, y, 1, 1), WHITE);
        Cl99Edge(s, r, SHADOW, WHITE);
    } else if (Hot) Cl99Edge(s, r, WHITE, SHADOW);
}
