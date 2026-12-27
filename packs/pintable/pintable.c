/*
 * pintable.c - Apex Pinball Tables (on its own CD): five new tables for 3D Pinball. Each one keeps the
 * game everyone knows - the same flippers, ramps, missions and physics - and dresses it all new: its own
 * playfield art, lights, colours, sounds and music. Pick a table and play; each keeps its own high scores.
 *   Grid Runner, The Future We Were Promised, The Apex Guard, Pixel Quest, Christmas Eve Express.
 * Each table lives in a folder beside this program (its PINBALL.DAT, PINBALL.MID and sounds), with a
 * picture of it (SCREEN.JPG) and a small icon (TABLE16.AIM). Pinball itself plays it.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

typedef struct { PCWSTR Folder; PCSTR Id, Title, Blurb; PAPXIMAGE Icon, Icon16; PSURFACE Shot; } TABLE;
static TABLE Tables[] = {
    { L"GRID", "GRID", "Grid Runner", "Ride the light cycles across an endless neon grid. Every wall glows, every ramp hums - and the grid never sleeps." },
    { L"AERO", "AERO", "The Future We Were Promised", "Blue skies, glossy bubbles and rolling green hills: the bright, clean tomorrow everyone was sure was just around the corner." },
    { L"GUARD", "GUARD", "The Apex Guard", "The heroes of the Multiverse stand together over the city. Light up their powers, and keep the Void-Master's shadows at bay." },
    { L"PIXEL", "PIXEL", "Pixel Quest", "An 8-bit adventure in big chunky pixels: gems to grab, stone blocks to break, and a little knight on a quest. Press Start!" },
    { L"XMAS", "XMAS", "Christmas Eve Express", "Snow is falling, the trees are lit, and the presents are on their way. All aboard for the night before Christmas." },
};
#define NT ((int)ARRAYSIZE(Tables))
static int Sel;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static WCHAR Folder[260], Ini[260];

static PSURFACE LoadShot(PCWSTR Path)
{
    ApxImageInfo im;
    if (!ShDecodePictureFile(Path, &im)) return NULL;
    PSURFACE s = GdiCreateSurface(im.Width, im.Height);
    if (s) for (LONG y = 0; y < (LONG)im.Height; y++) for (LONG x = 0; x < (LONG)im.Width; x++) s->Bits[y * s->Stride + x] = im.Pixels[y * im.Width + x] | 0xFF000000;
    ShFreePicture(&im);
    return s;
}
static VOID Play(int i)
{
    WCHAR f[260];
    _snwprintf(f, ARRAYSIZE(f), L"%s\\%s", Folder, Tables[i].Folder);
    if (!PkExists(f)) { PkError(&Win, "Apex Pinball Tables", "That table's files are missing. Run Setup from the Apex Pinball Tables CD again."); return; }
    ShPinballPlayTable(f, Tables[i].Title, Tables[i].Id, Tables[i].Icon16 ? Tables[i].Icon16 : Icon16);
}

enum { EL_TABLE = 20, EL_PLAY = 40, EL_SPACE, EL_CLOSE };
#define LIST_W 230
static RECT ItemR(RECT c, int i) { return MakeRect(c.left + 10, c.top + 70 + i * 62, LIST_W, 56); }
static RECT ShotR(RECT c) { return MakeRect(c.left + LIST_W + 26, c.top + 70, 330, 229); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, c.bottom - c.top), RGB(20, 24, 52), RGB(6, 6, 18));
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.left + 12, c.top + 8, 48, 48), 255);
    FontDraw(s, Apxw.FontDisplay, c.left + 70, c.top + 32, "Apex Pinball Tables", RGB(255, 220, 90));
    FontDraw(s, Apxw.FontUi, c.left + 70, c.top + 50, "Five new tables for 3D Pinball. Pick one and play.", RGB(190, 200, 230));
    for (int i = 0; i < NT; i++) {
        RECT r = ItemR(c, i);
        BOOLEAN on = i == Sel, hot = w->Hot == EL_TABLE + i;
        GdiRoundRect(s, r, 6, on ? RGB(60, 90, 200) : hot ? RGB(40, 50, 100) : RGB(26, 30, 64), on ? RGB(30, 50, 140) : hot ? RGB(30, 36, 80) : RGB(18, 20, 46));
        GdiRoundFrame(s, r, 6, on ? RGB(140, 180, 255) : RGB(60, 70, 120));
        if (Tables[i].Icon) GdiDrawImageScaled(s, Tables[i].Icon, MakeRect(r.left + 8, r.top + 4, 48, 48), 255);
        FontDrawFit(s, Apxw.FontUiBold, r.left + 64, r.top + 24, Tables[i].Title, PK_WHITE, r.right - r.left - 70);
        FontDraw(s, Apxw.FontSmall, r.left + 64, r.top + 42, "Double-click to play", on ? RGB(210, 220, 255) : RGB(130, 140, 180));
    }
    RECT sr = ShotR(c);
    GdiFillRect(s, InflateRectR(sr, 3), RGB(90, 100, 140));
    GdiFillRect(s, sr, 0xFF000000);
    if (Tables[Sel].Shot) GdiStretchSurface(s, sr, Tables[Sel].Shot, MakeRect(0, 0, Tables[Sel].Shot->Width, Tables[Sel].Shot->Height), 0);
    else PkCentered(s, Apxw.FontUi, sr, "(no picture)", RGB(160, 160, 180));
    FontDraw(s, Apxw.FontUiBold, sr.left, sr.bottom + 24, Tables[Sel].Title, RGB(255, 220, 90));
    PkWrap(s, Apxw.FontUi, sr.left, sr.bottom + 42, sr.right - sr.left, Tables[Sel].Blurb, RGB(210, 216, 240));
    PkButton(w, s, MakeRect(c.right - 196, c.bottom - 40, 90, 28), EL_PLAY, "Play", TRUE, TRUE);
    PkButton(w, s, MakeRect(c.right - 100, c.bottom - 40, 90, 28), EL_CLOSE, "Close", FALSE, TRUE);
    FontDraw(s, Apxw.FontSmall, c.left + 12, c.bottom - 20, "Flippers: Z and /   Launch: Space   Bump: X, . and Up arrow", RGB(130, 140, 180));
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < NT; i++) { r = ItemR(c, i); if (PtInRect(&r, x, y)) return EL_TABLE + i; }
    r = ShotR(c); if (PtInRect(&r, x, y)) return EL_SPACE;
    r = MakeRect(c.right - 196, c.bottom - 40, 90, 28); if (PtInRect(&r, x, y)) return EL_PLAY;
    r = MakeRect(c.right - 100, c.bottom - 40, 90, 28); if (PtInRect(&r, x, y)) return EL_CLOSE;
    return 0;
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= EL_TABLE && id < EL_TABLE + NT) { Sel = id - EL_TABLE; if (Dbl) Play(Sel); }
    else if (id == EL_PLAY || (id == EL_SPACE && Dbl)) Play(Sel);
    else if (id == EL_CLOSE) { ShRequestClose(w); return; }
    PkIniSetInt(Ini, "Table", Sel);
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->E0 && k->Code == 0x48) Sel = (Sel + NT - 1) % NT;
    else if (k->E0 && k->Code == 0x50) Sel = (Sel + 1) % NT;
    else if (k->Code == 0x1C) Play(Sel);
    else if (k->Code == 0x01) { ShRequestClose(w); return; }
    ShInvalidateWindow(w);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        wcsncpy(Folder, Args->Folder, ARRAYSIZE(Folder) - 1);
        PkIniPath(Ini, ARRAYSIZE(Ini), L"PINTABLE.INI");
        Icon = PkIcon(Args, L"PINTABLE.AIM"); Icon16 = PkIcon(Args, L"PINTAB16.AIM");
        for (int i = 0; i < NT; i++) {
            WCHAR p[300];
            _snwprintf(p, ARRAYSIZE(p), L"%s\\%s\\TABLE.AIM", Folder, Tables[i].Folder); Tables[i].Icon = ShLoadImageFile(p);
            _snwprintf(p, ARRAYSIZE(p), L"%s\\%s\\TABLE16.AIM", Folder, Tables[i].Folder); Tables[i].Icon16 = ShLoadImageFile(p);
            _snwprintf(p, ARRAYSIZE(p), L"%s\\%s\\SCREEN.JPG", Folder, Tables[i].Folder); Tables[i].Shot = LoadShot(p);
        }
        Sel = CLAMP((int)PkIniInt(Ini, "Table", 0), 0, NT - 1);
        Win.Title = "Apex Pinball Tables"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        LONG W = MIN(640L, wa.right - wa.left), H = MIN(470L, wa.bottom - wa.top);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
