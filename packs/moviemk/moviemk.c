/*
 * moviemk.c - Apex Movie Maker 2 (on the ApexOS 2003 Multimedia CD): home movies from your video clips and
 * pictures. Import video (AVI films, like the ones Apex Movie Maker and Media Center make) and pictures
 * into the Collection; put them on the Storyboard with titles and closing credits between them; give
 * each clip a transition into it (Cut, Fade, Wipe, Slide, Dissolve, Iris or Blinds), a video effect
 * (Black and White, Sepia, Old Film, Brighter, Darker, Soft Edges), a caption, and - for pictures - its
 * time on screen and a pan or zoom. Add music, which plays with the clips' own sound. Watch it in the
 * Monitor, then Save Movie makes an AVI film (Motion JPEG pictures, the music and the clips' sound).
 *
 * Projects are .MMP files (a line for each clip). Its own files: MOVIEMK.EXE, its icons, and a sample clip
 * and tune (ApexSoft's own), put in My Videos and My Music on its first run.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

#define FW 320
#define FH 240
#define TRANS_MS 1000
enum { K_PICTURE, K_TITLE, K_VIDEO, K_CREDITS };
enum { T_CUT, T_FADE, T_WIPE, T_SLIDE, T_DISSOLVE, T_IRIS, T_BLINDS, T_COUNT };
enum { E_NONE, E_ZOOMIN, E_ZOOMOUT, E_PAN, E_COUNT };
static PCSTR const TransName[T_COUNT] = { "Cut", "Fade", "Wipe", "Slide", "Dissolve", "Iris", "Blinds" };
enum { V_NONE, V_GRAY, V_SEPIA, V_OLD, V_BRIGHT, V_DARK, V_SOFT, V_COUNT };
static PCSTR const VfxName[V_COUNT] = { "None", "Black and White", "Sepia", "Old Film", "Brighter", "Darker", "Soft Edges" };
static PCSTR const EffName[E_COUNT] = { "None", "Zoom In", "Zoom Out", "Pan" };
#define NBG 5
static PCSTR const BgName[NBG] = { "Night Blue", "Black", "Sunset", "Forest", "Ocean" };
typedef struct { int Kind; WCHAR Path[200]; ULONG Ms; int Trans, Effect, Vfx; CHAR Text1[60], Text2[60], Caption[60]; int Bg; PSURFACE Still, Thumb;
                 APX_AVI *Avi; PVOID AviData; PULONG AviBuf; LONG AviW, AviH; ULONG AviFrameUs, AviFrames, AviRate; } CLIP;
typedef struct { int Kind; WCHAR Path[200]; ULONG Ms; PSURFACE Still, Thumb; } ITEM;
#define MAX_CLIPS 60
#define MAX_ITEMS 60
static CLIP Clips[MAX_CLIPS];
static int NClips, Sel = -1, StripLeft;
static ITEM Items[MAX_ITEMS];
static int NItems, ISel = -1, ITop;
static WCHAR MusicPath[200];
static PSHORT Music;                    /* 22050 Hz stereo */
static ULONG MusicFrames;
static WCHAR ProjPath[260];
static BOOLEAN Dirty;
static SHWINDOW Win, Props, Prog;
static PAPXIMAGE Icon, Icon16, ITitle, IMusic;
static PSURFACE Mon, SA, SB;            /* the monitor's picture, and two for transitions */
static BOOLEAN PlayingNow;
static ULONGLONG PlayStart;
static LONG PlayFrom, PosMs;
static LONG Snd = -1;
static ULONG SndAt;                     /* the music frame written next */
static WCHAR PicDir[260], VidDir[260], MusDir[260];

/* ------------------------------------------------------------ pictures */
static PSURFACE MakeStill(PCWSTR Path)
{
    ApxImageInfo im;
    if (!ShDecodePictureFile(Path, &im)) return NULL;
    PSURFACE s = GdiCreateSurface(FW, FH);
    if (!s) { ShFreePicture(&im); return NULL; }
    GdiFillRect(s, MakeRect(0, 0, FW, FH), RGB(0, 0, 0));
    APXIMAGE a = { im.Width, im.Height, 0, 0, (PULONG)im.Pixels };
    for (LONG i = 0; i < (LONG)im.Width * im.Height; i++) a.Bits[i] |= 0xFF000000;
    LONG w = FW, h = (LONG)((LONGLONG)im.Height * FW / MAX(im.Width, 1));
    if (h > FH) { h = FH; w = (LONG)((LONGLONG)im.Width * FH / MAX(im.Height, 1)); }
    GdiDrawImageScaled(s, &a, MakeRect((FW - w) / 2, (FH - h) / 2, w, h), 255);
    ShFreePicture(&im);
    return s;
}
static PSURFACE MakeThumb(PSURFACE Still)
{
    PSURFACE t = GdiCreateSurface(80, 60);
    if (t && Still) GdiStretchSurface(t, MakeRect(0, 0, 80, 60), Still, MakeRect(0, 0, FW, FH), 0);
    return t;
}
static ULONG Mix(ULONG a, ULONG b, ULONG t) { return RGB((GetR(a) * (255 - t) + GetR(b) * t) / 255, (GetG(a) * (255 - t) + GetG(b) * t) / 255, (GetB(a) * (255 - t) + GetB(b) * t) / 255); }
static VOID TitleStill(CLIP *c)
{
    if (!c->Still) c->Still = GdiCreateSurface(FW, FH);
    if (!c->Still) return;
    PSURFACE s = c->Still;
    static const ULONG top[NBG] = { RGB(10, 20, 70), RGB(0, 0, 0), RGB(250, 150, 60), RGB(20, 80, 40), RGB(0, 110, 160) };
    static const ULONG bot[NBG] = { RGB(0, 0, 20), RGB(0, 0, 0), RGB(120, 30, 90), RGB(0, 30, 10), RGB(0, 30, 70) };
    int b = CLAMP(c->Bg, 0, NBG - 1);
    for (int y = 0; y < FH; y++) GdiFillRect(s, MakeRect(0, y, FW, 1), Mix(top[b], bot[b], (ULONG)(y * 255 / FH)));
    LONG w1 = FontMeasure(Apxw.FontDisplay, c->Text1), w2 = FontMeasure(Apxw.FontUiBold, c->Text2);
    LONG y1 = c->Text2[0] ? FH / 2 - 4 : FH / 2 + 12;
    FontDraw(s, Apxw.FontDisplay, (FW - w1) / 2 + 2, y1 + 2, c->Text1, RGB(0, 0, 0));
    FontDraw(s, Apxw.FontDisplay, (FW - w1) / 2, y1, c->Text1, RGB(255, 255, 255));
    if (c->Text2[0]) FontDraw(s, Apxw.FontUiBold, (FW - w2) / 2, y1 + 28, c->Text2, RGB(255, 236, 160));
    if (c->Thumb) { GdiFreeSurface(c->Thumb); c->Thumb = NULL; }
    c->Thumb = MakeThumb(s);
}
/* a video clip: the file, read whole, and a buffer for its pictures */
static BOOLEAN IsVideo(PCWSTR Path) { return PkExt(Path, L".avi"); }
static BOOLEAN OpenVideo(CLIP *c)
{
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(c->Path, &c->AviData, &size))) return FALSE;
    c->Avi = AviOpen(c->AviData, size);
    if (!c->Avi) { ExFreePool(c->AviData); c->AviData = NULL; return FALSE; }
    const APX_AVI_INFO *in = AviInfo(c->Avi);
    c->AviW = in->Width; c->AviH = in->Height; c->AviFrameUs = MAX(in->FrameUs, 1000u); c->AviFrames = in->FrameCount; c->AviRate = in->AudioRate;
    c->AviBuf = ExAllocatePoolWithTag(NonPagedPool, (ULONG)(c->AviW * c->AviH * 4), 'kMpA');
    if (!c->AviBuf) { AviClose(c->Avi); c->Avi = NULL; ExFreePool(c->AviData); c->AviData = NULL; return FALSE; }
    return TRUE;
}
static VOID VideoFrame(CLIP *c, PSURFACE Dst, LONG Local)
{
    GdiFillRect(Dst, MakeRect(0, 0, FW, FH), 0xFF000000);
    if (!c->Avi) return;
    ULONG idx = (ULONG)((ULONGLONG)MAX(Local, 0L) * 1000 / c->AviFrameUs);
    if (idx >= c->AviFrames) idx = c->AviFrames ? c->AviFrames - 1 : 0;
    if (!AviFrame(c->Avi, idx, c->AviBuf)) return;
    for (LONG i = 0; i < c->AviW * c->AviH; i++) c->AviBuf[i] |= 0xFF000000;
    APXIMAGE a = { c->AviW, c->AviH, 0, 0, c->AviBuf };
    LONG w = FW, h = (LONG)((LONGLONG)c->AviH * FW / MAX(c->AviW, 1L));
    if (h > FH) { h = FH; w = (LONG)((LONGLONG)c->AviW * FH / MAX(c->AviH, 1L)); }
    GdiDrawImageScaled(Dst, &a, MakeRect((FW - w) / 2, (FH - h) / 2, w, h), 255);
}
/* the closing credits: lines (Text1, then Text2; a | starts a new line) rolling up */
static VOID CreditsFrame(CLIP *c, PSURFACE Dst, LONG Local)
{
    for (int y = 0; y < FH; y++) GdiFillRect(Dst, MakeRect(0, y, FW, 1), RGB(4, 6, 20 + y * 20 / FH));
    CHAR all[130], *lines[16]; int n = 0;
    _snprintf(all, sizeof(all), "%s|%s", c->Text1, c->Text2);
    for (PCHAR p = all; p && n < 16; ) { lines[n++] = p; PCHAR b = strchr(p, '|'); if (b) { *b = 0; p = b + 1; } else p = NULL; }
    LONG total = FH + n * 30, y0 = FH - (LONG)((LONGLONG)Local * total / MAX((LONG)c->Ms, 1L));
    for (int i = 0; i < n; i++) {
        LONG y = y0 + i * 30 + 20;
        if (y < -10 || y > FH + 20) continue;
        PAPXFONT f = i == 0 ? Apxw.FontDisplay : Apxw.FontUiBold;
        LONG tw = FontMeasure(f, lines[i]);
        FontDraw(Dst, f, (FW - tw) / 2, y, lines[i], i == 0 ? RGB(255, 230, 150) : RGB(230, 236, 255));
    }
}
/* the video effects, and the caption, on the finished picture */
static VOID Effects(CLIP *c, PSURFACE Dst, LONG Local)
{
    if (c->Vfx != V_NONE) {
        ULONG seed = (ULONG)(Local / 80) * 2654435761u;
        for (LONG y = 0; y < FH; y++) {
            PULONG row = Dst->Bits + y * Dst->Stride;
            for (LONG x = 0; x < FW; x++) {
                ULONG p = row[x]; LONG r = GetR(p), g = GetG(p), b = GetB(p), l = (r * 30 + g * 59 + b * 11) / 100;
                switch (c->Vfx) {
                case V_GRAY: r = g = b = l; break;
                case V_SEPIA: case V_OLD: r = MIN(255L, l * 110 / 100 + 20); g = l * 92 / 100 + 6; b = l * 70 / 100; break;
                case V_BRIGHT: r = MIN(255L, r + 40); g = MIN(255L, g + 40); b = MIN(255L, b + 40); break;
                case V_DARK: r = r * 6 / 10; g = g * 6 / 10; b = b * 6 / 10; break;
                case V_SOFT: { LONG dx = x - FW / 2, dy = (y - FH / 2) * 4 / 3; LONG d2 = (dx * dx + dy * dy) * 256 / (FW * FW / 4); LONG k = CLAMP(256 - (d2 - 140) * 2, 0L, 256L); r = r * k / 256; g = g * k / 256; b = b * k / 256; break; }
                }
                row[x] = RGB(r, g, b);
            }
        }
        if (c->Vfx == V_OLD) {                  /* flicker, scratches, dust */
            LONG fl = (LONG)(seed >> 28) - 8;
            for (int k = 0; k < 3; k++) { seed = seed * 1103515245 + 12345; if ((seed >> 24) < 120) GdiFillRect(Dst, MakeRect((LONG)((seed >> 8) % FW), 0, 1, FH), ARGB(110, 40, 30, 20)); }
            for (int k = 0; k < 12; k++) { seed = seed * 1103515245 + 12345; GdiFillRect(Dst, MakeRect((LONG)((seed >> 8) % FW), (LONG)((seed >> 16) % FH), 2, 2), ARGB(160, 30, 20, 10)); }
            if (fl > 0) GdiFillRect(Dst, MakeRect(0, 0, FW, FH), ARGB((ULONG)fl * 4, 255, 240, 200)); else GdiFillRect(Dst, MakeRect(0, 0, FW, FH), ARGB((ULONG)(-fl) * 4, 0, 0, 0));
        }
    }
    if (c->Caption[0] && c->Kind != K_TITLE && c->Kind != K_CREDITS) {
        LONG tw = FontMeasure(Apxw.FontUiBold, c->Caption);
        GdiFillRect(Dst, MakeRect(0, FH - 34, FW, 34), ARGB(120, 0, 0, 0));
        FontDraw(Dst, Apxw.FontUiBold, (FW - tw) / 2 + 1, FH - 12, c->Caption, RGB(0, 0, 0));
        FontDraw(Dst, Apxw.FontUiBold, (FW - tw) / 2, FH - 13, c->Caption, RGB(255, 255, 255));
    }
}
static VOID ClipStill(CLIP *c)
{
    if (c->Kind == K_CREDITS) {
        if (!c->Still) c->Still = GdiCreateSurface(FW, FH);
        if (c->Still) CreditsFrame(c, c->Still, (LONG)c->Ms * 2 / 5);
        if (c->Thumb) GdiFreeSurface(c->Thumb);
        c->Thumb = MakeThumb(c->Still);
        return;
    }
    if (c->Kind == K_VIDEO) {
        if (!c->Avi && !OpenVideo(c)) { c->Still = GdiCreateSurface(FW, FH); if (c->Still) { GdiFillRect(c->Still, MakeRect(0, 0, FW, FH), RGB(60, 0, 0)); FontDraw(c->Still, Apxw.FontUi, 20, FH / 2, "This video couldn't be opened.", PK_WHITE); } c->Thumb = MakeThumb(c->Still); return; }
        if (!c->Still) c->Still = GdiCreateSurface(FW, FH);
        if (c->Still) VideoFrame(c, c->Still, 0);
        c->Thumb = MakeThumb(c->Still);
        if (!c->Ms) c->Ms = (ULONG)MIN((ULONGLONG)c->AviFrames * c->AviFrameUs / 1000, 600000ULL);
        return;
    }
    if (c->Kind == K_TITLE) { TitleStill(c); return; }
    if (c->Still) return;
    for (int i = 0; i < NItems; i++) if (!_wcsicmp(Items[i].Path, c->Path) && Items[i].Still) {   /* the Collection has it already: a copy */
        c->Still = GdiCreateSurface(FW, FH);
        if (c->Still) GdiBlit(c->Still, 0, 0, Items[i].Still);
        break;
    }
    if (!c->Still) c->Still = MakeStill(c->Path);
    if (!c->Still) { c->Still = GdiCreateSurface(FW, FH); if (c->Still) { GdiFillRect(c->Still, MakeRect(0, 0, FW, FH), RGB(60, 0, 0)); FontDraw(c->Still, Apxw.FontUi, 20, FH / 2, "This picture couldn't be opened.", PK_WHITE); } }
    c->Thumb = MakeThumb(c->Still);
}
static VOID FreeClip(CLIP *c)
{
    if (c->Still) GdiFreeSurface(c->Still);
    if (c->Thumb) GdiFreeSurface(c->Thumb);
    c->Still = c->Thumb = NULL;
    if (c->Avi) AviClose(c->Avi);
    if (c->AviData) ExFreePool(c->AviData);
    if (c->AviBuf) ExFreePool(c->AviBuf);
    c->Avi = NULL; c->AviData = NULL; c->AviBuf = NULL;
}

/* ------------------------------------------------------------ the film */
static LONG FilmMs(VOID) { LONG t = 0; for (int i = 0; i < NClips; i++) t += (LONG)Clips[i].Ms; return t; }
static LONG ClipStart(int k) { LONG t = 0; for (int i = 0; i < k; i++) t += (LONG)Clips[i].Ms; return t; }
static VOID Frame(PSURFACE Dst, int i, LONG Local)      /* clip i at Local ms, with its effect */
{
    CLIP *c = &Clips[i];
    if (c->Kind == K_VIDEO) { VideoFrame(c, Dst, Local); Effects(c, Dst, Local); return; }
    if (c->Kind == K_CREDITS) { CreditsFrame(c, Dst, Local); return; }
    if (!c->Still) { GdiFillRect(Dst, MakeRect(0, 0, FW, FH), 0xFF000000); return; }
    LONG d = MAX((LONG)c->Ms, 1L), p = CLAMP(Local, 0L, d) * 256 / d;     /* 0..256 through the clip */
    RECT src = MakeRect(0, 0, FW, FH);
    switch (c->Effect) {
    case E_ZOOMIN: { LONG m = p * 40 / 256; src = MakeRect(m, m * 3 / 4, FW - 2 * m, FH - 2 * m * 3 / 4); break; }
    case E_ZOOMOUT: { LONG m = (256 - p) * 40 / 256; src = MakeRect(m, m * 3 / 4, FW - 2 * m, FH - 2 * m * 3 / 4); break; }
    case E_PAN: { LONG x = p * 48 / 256; src = MakeRect(x, 18, FW - 48, FH - 36); break; }
    default: GdiBlit(Dst, 0, 0, c->Still); Effects(c, Dst, Local); return;
    }
    GdiStretchSurface(Dst, MakeRect(0, 0, FW, FH), c->Still, src, 0);
    Effects(c, Dst, Local);
}
static VOID RenderWith(PSURFACE Dst, LONG T, PSURFACE SA, PSURFACE SB)
{
    GdiSetClip(Dst, NULL);
    if (!NClips) { GdiFillRect(Dst, MakeRect(0, 0, FW, FH), 0xFF000000); return; }
    int i = 0; LONG start = 0;
    while (i < NClips - 1 && T >= start + (LONG)Clips[i].Ms) { start += (LONG)Clips[i].Ms; i++; }
    LONG local = T - start;
    CLIP *c = &Clips[i];
    LONG tl = MIN((LONG)TRANS_MS, (LONG)c->Ms / 2);
    if (i == 0 || c->Trans == T_CUT || local >= tl || !SA || !SB) { Frame(Dst, i, local); return; }
    Frame(SA, i - 1, (LONG)Clips[i - 1].Ms);
    Frame(SB, i, local);
    ULONG t = (ULONG)(local * 256 / MAX(tl, 1L));
    switch (c->Trans) {
    case T_FADE: GdiCrossfade(Dst, SA, SB, t); break;
    case T_WIPE: GdiBlit(Dst, 0, 0, SA); GdiCopySurface(Dst, SB, MakeRect(0, 0, (LONG)(FW * t / 256), FH)); GdiFillRect(Dst, MakeRect((LONG)(FW * t / 256), 0, 2, FH), RGB(255, 255, 255)); break;
    case T_SLIDE: GdiBlit(Dst, -(LONG)(FW * t / 256), 0, SA); GdiBlit(Dst, FW - (LONG)(FW * t / 256), 0, SB); break;
    case T_DISSOLVE:
        GdiBlit(Dst, 0, 0, SA);
        for (LONG by = 0; by < FH; by += 8) for (LONG bx = 0; bx < FW; bx += 8) {
            ULONG h = (ULONG)(bx * 7919 + by * 104729) * 2654435761u >> 24;
            if (h < t) GdiCopySurface(Dst, SB, MakeRect(bx, by, 8, 8));
        }
        break;
    case T_IRIS: {                              /* a circle opening from the middle */
        GdiBlit(Dst, 0, 0, SA);
        LONG R = (LONG)(t * 210 / 256);
        for (LONG y = 0; y < FH; y++) { LONG dy = y - FH / 2; LONG w2 = R * R - dy * dy; if (w2 <= 0) continue; LONG w = 0; while ((w + 1) * (w + 1) <= w2) w++; GdiCopySurface(Dst, SB, MakeRect(FW / 2 - w, y, 2 * w, 1)); }
        break;
    }
    case T_BLINDS:
        GdiBlit(Dst, 0, 0, SA);
        for (LONG y = 0; y < FH; y += 24) GdiCopySurface(Dst, SB, MakeRect(0, y, FW, (LONG)(24 * t / 256)));
        break;
    }
}

static VOID Render(PSURFACE Dst, LONG T) { RenderWith(Dst, T, SA, SB); }

/* ------------------------------------------------------------ the music */
typedef struct { USHORT Fmt, Ch; ULONG Rate; USHORT Bits; PUCHAR Data; ULONG Size; } WAVINFO;
static BOOLEAN ParseWav(PUCHAR d, ULONG n, WAVINFO *w)
{
    if (n < 44 || memcmp(d, "RIFF", 4) || memcmp(d + 8, "WAVE", 4)) return FALSE;
    memset(w, 0, sizeof(*w));
    for (ULONG at = 12; at + 8 <= n; ) {
        ULONG len = *(PULONG)(d + at + 4);
        if (!memcmp(d + at, "fmt ", 4) && len >= 16) { w->Fmt = *(PUSHORT)(d + at + 8); w->Ch = *(PUSHORT)(d + at + 10); w->Rate = *(PULONG)(d + at + 12); w->Bits = *(PUSHORT)(d + at + 22); }
        else if (!memcmp(d + at, "data", 4)) { w->Data = d + at + 8; w->Size = MIN(len, n - at - 8); break; }
        at += 8 + ((len + 1) & ~1u);
    }
    return w->Data && w->Fmt == 1 && (w->Bits == 16 || w->Bits == 8) && w->Ch >= 1 && w->Ch <= 2 && w->Rate;
}
#define MUSIC_MAX (22050 * 600)         /* ten minutes */
static volatile BOOLEAN MusicBusy;
static VOID MusicThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    PVOID data = NULL; ULONG size = 0;
    PSHORT out = NULL; ULONG n = 0;
    if (!NT_SUCCESS(IoReadWholeFile(MusicPath, &data, &size))) goto done;
    out = ExAllocatePoolWithTag(NonPagedPool, MUSIC_MAX * 4, 'sMpA');
    if (!out) goto done;
    WAVINFO w;
    if (ParseWav(data, size, &w)) {
        ULONG bpf = w.Ch * w.Bits / 8, frames = w.Size / bpf;
        for (ULONG o = 0; o < MUSIC_MAX; o++) {
            ULONG i = (ULONG)((ULONGLONG)o * w.Rate / 22050);
            if (i >= frames) break;
            PUCHAR p = w.Data + i * bpf;
            SHORT l = w.Bits == 16 ? *(PSHORT)p : (SHORT)((p[0] - 128) << 8);
            SHORT r = w.Ch == 2 ? (w.Bits == 16 ? *(PSHORT)(p + 2) : (SHORT)((p[1] - 128) << 8)) : l;
            out[o * 2] = l; out[o * 2 + 1] = r; n = o + 1;
        }
    } else {
        int r, c, total;
        ApxMp3 *m = ApxMp3Open(data, (int)size, &r, &c, &total);
        if (m) {
            static SHORT buf[1152 * 2];
            ULONGLONG in = 0;
            int k;
            while ((k = ApxMp3Decode(m, buf, 1152)) > 0 && n < MUSIC_MAX) {
                for (int i = 0; i < k; i++, in++) {
                    while (n < MUSIC_MAX && (ULONGLONG)n * (ULONG)r / 22050 <= in) {
                        out[n * 2] = c == 2 ? buf[i * 2] : buf[i]; out[n * 2 + 1] = c == 2 ? buf[i * 2 + 1] : buf[i]; n++;
                    }
                }
            }
            ApxMp3Close(m);
        }
    }
done:
    if (data) ExFreePool(data);
    if (Music) ExFreePool(Music);
    Music = n ? out : NULL;
    if (!n && out) ExFreePool(out);
    MusicFrames = n;
    MusicBusy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
static VOID LoadMusic(VOID)
{
    if (MusicBusy) return;
    if (!MusicPath[0]) { if (Music) ExFreePool(Music); Music = NULL; MusicFrames = 0; return; }
    MusicBusy = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, MusicThread, NULL, 8, "MovieMusic"))) MusicBusy = FALSE;
}

/* ------------------------------------------------------------ playing in the monitor */
static VOID StopPlay(VOID) { PlayingNow = FALSE; if (Snd >= 0) { AudStreamClose(Snd); Snd = -1; } }
static VOID StartPlay(VOID)
{
    if (!NClips) return;
    StopPlay();
    if (PosMs >= FilmMs() - 50) PosMs = 0;
    PlayFrom = PosMs; PlayStart = KeQueryTickCount(); PlayingNow = TRUE;
    if (Music && AudStreamOutputRate()) { Snd = AudStreamOpen(22050, 2); SndAt = (ULONG)((ULONGLONG)PosMs * 22050 / 1000); }
}
static VOID FeedMusic(VOID)
{
    if (Snd < 0 || !Music) return;
    ULONG end = MIN(MusicFrames, (ULONG)((ULONGLONG)FilmMs() * 22050 / 1000));
    while (SndAt < end && AudStreamQueued(Snd) < 22050 / 3) {
        ULONG n = MIN(2048u, end - SndAt);
        AudStreamWrite(Snd, Music + SndAt * 2, n, 2, TRUE);
        SndAt += n;
    }
}

/* ------------------------------------------------------------ projects */
static VOID AddItem(PCWSTR Path)
{
    for (int i = 0; i < NItems; i++) if (!_wcsicmp(Items[i].Path, Path)) return;
    if (NItems >= MAX_ITEMS) return;
    ITEM *it = &Items[NItems];
    memset(it, 0, sizeof(*it));
    wcsncpy(it->Path, Path, 199);
    if (IsVideo(Path)) {                        /* a video: its first picture, and its length */
        static CLIP tmp; memset(&tmp, 0, sizeof(tmp)); wcsncpy(tmp.Path, Path, 199); tmp.Kind = K_VIDEO;
        if (!OpenVideo(&tmp)) return;
        it->Kind = K_VIDEO;
        it->Still = GdiCreateSurface(FW, FH);
        if (it->Still) VideoFrame(&tmp, it->Still, 0);
        it->Ms = (ULONG)MIN((ULONGLONG)tmp.AviFrames * tmp.AviFrameUs / 1000, 600000ULL);
        FreeClip(&tmp);
        if (!it->Still) return;
        it->Thumb = MakeThumb(it->Still);
        NItems++;
        return;
    }
    it->Still = MakeStill(Path);
    if (!it->Still) return;
    it->Thumb = MakeThumb(it->Still);
    NItems++;
}
static VOID NewProject(VOID)
{
    StopPlay();
    for (int i = 0; i < NClips; i++) FreeClip(&Clips[i]);
    NClips = 0; Sel = -1; StripLeft = 0; PosMs = 0;
    MusicPath[0] = 0; LoadMusic();
    ProjPath[0] = 0; Dirty = FALSE;
}
static BOOLEAN SaveProject(PCWSTR Path)
{
    ULONG cap = 2000 + NClips * 600 + NItems * 260, n = 0;
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, cap, 'sMpA');
    if (!o) return FALSE;
    CHAR a[260];
    n += (ULONG)_snprintf(o, cap, "; Apex Movie Maker project\r\n");
    PkW2A(a, sizeof(a), MusicPath);
    n += (ULONG)_snprintf(o + n, cap - n, "Music=%s\r\n", a);
    for (int i = 0; i < NItems; i++) { PkW2A(a, sizeof(a), Items[i].Path); n += (ULONG)_snprintf(o + n, cap - n, "Collection=%s\r\n", a); }
    for (int i = 0; i < NClips; i++) {
        CLIP *c = &Clips[i];
        PkW2A(a, sizeof(a), c->Path);
        n += (ULONG)_snprintf(o + n, cap - n, "Clip=%d|%s|%u|%d|%d|%s|%s|%d|%d|%s\r\n", c->Kind, a, c->Ms, c->Trans, c->Effect, c->Text1, c->Text2, c->Bg, c->Vfx, c->Caption);
    }
    NTSTATUS st = IoWriteWholeFile(Path, o, n);
    ExFreePool(o);
    if (NT_SUCCESS(st)) { wcscpy(ProjPath, Path); Dirty = FALSE; ShFilesChanged(); }
    return NT_SUCCESS(st);
}
static BOOLEAN LoadProject(PCWSTR Path)
{
    PCHAR t = PkReadText(Path, NULL);
    if (!t) return FALSE;
    NewProject();
    for (PCHAR l = t; *l; ) {
        PCHAR e = l; while (*e && *e != '\n') e++;
        BOOLEAN end = !*e; *e = 0;
        PCHAR r = strchr(l, '\r'); if (r) *r = 0;
        if (!strncmp(l, "Music=", 6)) PkA2W(MusicPath, 200, l + 6);
        else if (!strncmp(l, "Collection=", 11)) { WCHAR p[260]; PkA2W(p, 260, l + 11); if (PkExists(p)) AddItem(p); }
        else if (!strncmp(l, "Clip=", 5) && NClips < MAX_CLIPS) {
            PCHAR f[10] = { 0 }; int nf = 0; PCHAR p = l + 5;
            while (p && nf < 10) { f[nf++] = p; PCHAR b = strchr(p, '|'); if (b) { *b = 0; p = b + 1; } else p = NULL; }
            if (nf >= 8) {
                CLIP *c = &Clips[NClips++];
                memset(c, 0, sizeof(*c));
                c->Kind = CLAMP(f[0][0] - '0', 0, 3);
                PkA2W(c->Path, 200, f[1]);
                for (PCSTR q = f[2]; *q >= '0' && *q <= '9'; q++) c->Ms = c->Ms * 10 + (ULONG)(*q - '0');
                if (c->Kind != K_VIDEO) c->Ms = CLAMP(c->Ms, 1000u, 30000u);
                c->Trans = CLAMP(f[3][0] - '0', 0, T_COUNT - 1); c->Effect = CLAMP(f[4][0] - '0', 0, E_COUNT - 1);
                strncpy(c->Text1, f[5], 59); strncpy(c->Text2, f[6], 59); c->Bg = CLAMP(f[7][0] - '0', 0, NBG - 1);
                if (nf >= 10) { c->Vfx = CLAMP(f[8][0] - '0', 0, V_COUNT - 1); strncpy(c->Caption, f[9], 59); }
                ClipStill(c);
            }
        }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
    LoadMusic();
    wcscpy(ProjPath, Path); Dirty = FALSE;
    return TRUE;
}

/* ------------------------------------------------------------ saving the movie: an AVI, on a thread */
typedef struct { PUCHAR B; ULONG N, Cap; } BYTES;
static BOOLEAN Need(BYTES *b, ULONG More)
{
    if (b->N + More <= b->Cap) return TRUE;
    ULONG cap = MAX(b->Cap * 2, b->N + More + 4096);
    PUCHAR n = ExAllocatePoolWithTag(NonPagedPool, cap, 'sMpA');
    if (!n) return FALSE;
    if (b->B) { memcpy(n, b->B, b->N); ExFreePool(b->B); }
    b->B = n; b->Cap = cap;
    return TRUE;
}
static VOID P32(BYTES *b, ULONG v) { if (Need(b, 4)) { b->B[b->N++] = (UCHAR)v; b->B[b->N++] = (UCHAR)(v >> 8); b->B[b->N++] = (UCHAR)(v >> 16); b->B[b->N++] = (UCHAR)(v >> 24); } }
static VOID P16(BYTES *b, USHORT v) { if (Need(b, 2)) { b->B[b->N++] = (UCHAR)v; b->B[b->N++] = (UCHAR)(v >> 8); } }
static VOID P4(BYTES *b, PCSTR s) { if (Need(b, 4)) { memcpy(b->B + b->N, s, 4); b->N += 4; } }
static VOID Set32(BYTES *b, ULONG At, ULONG v) { b->B[At] = (UCHAR)v; b->B[At + 1] = (UCHAR)(v >> 8); b->B[At + 2] = (UCHAR)(v >> 16); b->B[At + 3] = (UCHAR)(v >> 24); }
static struct { WCHAR Path[260]; ULONG Fps, Quality, Total; volatile ULONG Done; volatile BOOLEAN Running, Cancel, Finished, Failed; ULONGLONG Started; } Ex;
static VOID Headers(BYTES *h, ULONG Frames, ULONG Samples, ULONG MoviBytes, ULONG IdxBytes, ULONG MaxChunk)
{
    h->N = 0;
    P4(h, "RIFF"); ULONG riffLen = h->N; P32(h, 0); P4(h, "AVI ");
    P4(h, "LIST"); ULONG hdrlLen = h->N; P32(h, 0); P4(h, "hdrl");
    P4(h, "avih"); P32(h, 56);
    P32(h, 1000000 / Ex.Fps); P32(h, MaxChunk * Ex.Fps + 88200); P32(h, 0); P32(h, 0x10 | 0x100);
    P32(h, Frames); P32(h, 0); P32(h, 2); P32(h, MaxChunk + 8);
    P32(h, FW); P32(h, FH); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    P4(h, "LIST"); ULONG v = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56);
    P4(h, "vids"); P4(h, "MJPG"); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, Ex.Fps); P32(h, 0); P32(h, Frames); P32(h, MaxChunk); P32(h, 0xFFFFFFFF); P32(h, 0);
    P16(h, 0); P16(h, 0); P16(h, FW); P16(h, FH);
    P4(h, "strf"); P32(h, 40);
    P32(h, 40); P32(h, FW); P32(h, FH); P16(h, 1); P16(h, 24); P4(h, "MJPG"); P32(h, FW * FH * 3); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    Set32(h, v, h->N - v - 4);
    P4(h, "LIST"); ULONG a = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56);
    P4(h, "auds"); P32(h, 0); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, 22050); P32(h, 0); P32(h, Samples); P32(h, 22050 / Ex.Fps * 4 + 16); P32(h, 0xFFFFFFFF); P32(h, 4);
    P16(h, 0); P16(h, 0); P16(h, 0); P16(h, 0);
    P4(h, "strf"); P32(h, 18);
    P16(h, 1); P16(h, 2); P32(h, 22050); P32(h, 88200); P16(h, 4); P16(h, 16); P16(h, 0);
    Set32(h, a, h->N - a - 4);
    Set32(h, hdrlLen, h->N - hdrlLen - 4);
    ULONG pad = 2048 - 12 - h->N - 8;
    P4(h, "JUNK"); P32(h, pad);
    if (Need(h, pad)) { memset(h->B + h->N, 0, pad); h->N += pad; }
    P4(h, "LIST"); P32(h, MoviBytes + 4); P4(h, "movi");
    Set32(h, riffLen, 2048 + MoviBytes + 8 + IdxBytes - 8);
}
static NTSTATUS Put(HANDLE f, PVOID d, ULONG n, PLARGE_INTEGER At)
{
    ULONG put = 0;
    NTSTATUS st = ZwWriteFile(f, d, n, At, &put);
    if (NT_SUCCESS(st) && put != n) st = STATUS_DISK_FULL;
    At->QuadPart += n;
    return st;
}
static VOID ExportThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    BYTES hdr = { 0 }, idx = { 0 };
    PSURFACE s = GdiCreateSurface(FW, FH), a = GdiCreateSurface(FW, FH), b = GdiCreateSurface(FW, FH);
    PSHORT pcm = ExAllocatePoolWithTag(NonPagedPool, 22050 / 5 * 4 + 64, 'sMpA');
    HANDLE f = NULL;
    NTSTATUS st = STATUS_NO_MEMORY;
    if (!s || !a || !b || !pcm) goto done;
    st = ZwCreateFile(&f, Ex.Path, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, FILE_ATTRIBUTE_ARCHIVE, NULL);
    if (!NT_SUCCESS(st)) { f = NULL; goto done; }
    Headers(&hdr, 0, 0, 0, 0, 0);
    LARGE_INTEGER at = { .QuadPart = 0 };
    st = Put(f, hdr.B, hdr.N, &at);
    ULONG movi = 4, maxChunk = 0, samples = 0;
    for (ULONG k = 0; k < Ex.Total && NT_SUCCESS(st) && !Ex.Cancel; k++) {
        LONG t = (LONG)((ULONGLONG)k * 1000 / Ex.Fps);
        RenderWith(s, t, a, b);
        int len = 0;
        unsigned char *jpg = ApxEncodeJpg((unsigned int *)s->Bits, FW, FH, (int)Ex.Quality, &len);
        if (!jpg) { st = STATUS_NO_MEMORY; break; }
        UCHAR head[8] = { '0', '0', 'd', 'c' };
        *(PULONG)(head + 4) = (ULONG)len;
        P4(&idx, "00dc"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, (ULONG)len);
        st = Put(f, head, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, jpg, (ULONG)len, &at);
        static UCHAR zero[2];
        if (NT_SUCCESS(st) && (len & 1)) st = Put(f, zero, 1, &at);
        movi += 8 + (((ULONG)len + 1) & ~1u);
        maxChunk = MAX(maxChunk, (ULONG)len);
        ShCodecFree(jpg);
        ULONG s0 = (ULONG)((ULONGLONG)k * 22050 / Ex.Fps), s1 = (ULONG)((ULONGLONG)(k + 1) * 22050 / Ex.Fps), n = s1 - s0;
        /* this picture's clip: if it's a video with sound, its sound for this moment */
        static SHORT clipPcm[48000 / 5 * 2 + 64];
        ULONG clipN = 0, clipRate = 0;
        {
            int ci = 0; LONG start = 0;
            while (ci < NClips - 1 && t >= start + (LONG)Clips[ci].Ms) { start += (LONG)Clips[ci].Ms; ci++; }
            CLIP *cc = &Clips[ci];
            if (cc->Kind == K_VIDEO && cc->Avi && cc->AviRate) {
                clipRate = cc->AviRate;
                ULONG from = (ULONG)((ULONGLONG)(t - start) * clipRate / 1000), want = MIN((ULONG)((ULONGLONG)n * clipRate / 22050 + 2), (ULONG)(ARRAYSIZE(clipPcm) / 2));
                clipN = AviAudio(cc->Avi, from, clipPcm, want);
            }
        }
        for (ULONG i = 0; i < n; i++) {
            ULONG m = s0 + i;
            LONG fade = 256;
            ULONG endF = Ex.Total * 22050 / Ex.Fps;
            if (endF - m < 22050) fade = (LONG)((endF - m) * 256 / 22050);       /* the music fades out over the last second */
            LONG l = Music && m < MusicFrames ? Music[m * 2] * fade / 256 : 0, r = Music && m < MusicFrames ? Music[m * 2 + 1] * fade / 256 : 0;
            if (clipN) { ULONG j = (ULONG)((ULONGLONG)i * clipRate / 22050); if (j < clipN) { l = l * 2 / 3 + clipPcm[j * 2]; r = r * 2 / 3 + clipPcm[j * 2 + 1]; } }
            pcm[i * 2] = (SHORT)CLAMP(l, -32767L, 32767L);
            pcm[i * 2 + 1] = (SHORT)CLAMP(r, -32767L, 32767L);
        }
        UCHAR ah[8] = { '0', '1', 'w', 'b' };
        *(PULONG)(ah + 4) = n * 4;
        P4(&idx, "01wb"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, n * 4);
        if (NT_SUCCESS(st)) st = Put(f, ah, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, pcm, n * 4, &at);
        movi += 8 + n * 4;
        samples += n;
        Ex.Done = k + 1;
    }
    if (NT_SUCCESS(st) && !Ex.Cancel) {
        UCHAR ih[8] = { 'i', 'd', 'x', '1' };
        *(PULONG)(ih + 4) = idx.N;
        st = Put(f, ih, 8, &at);
        if (NT_SUCCESS(st) && idx.N) st = Put(f, idx.B, idx.N, &at);
        Headers(&hdr, Ex.Done, samples, movi - 4, idx.N + 8, maxChunk);
        LARGE_INTEGER z = { .QuadPart = 0 };
        if (NT_SUCCESS(st)) st = Put(f, hdr.B, hdr.N, &z);
    }
done:
    if (f) ZwClose(f);
    if ((Ex.Cancel || !NT_SUCCESS(st)) && f) ZwDeleteFile(Ex.Path);
    Ex.Failed = !NT_SUCCESS(st) && !Ex.Cancel;
    if (s) GdiFreeSurface(s);
    if (a) GdiFreeSurface(a);
    if (b) GdiFreeSurface(b);
    if (pcm) ExFreePool(pcm);
    if (hdr.B) ExFreePool(hdr.B);
    if (idx.B) ExFreePool(idx.B);
    Ex.Finished = !Ex.Cancel && !Ex.Failed;
    Ex.Running = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
/* the progress dialog */
enum { PG_CANCEL = 20, PG_PLAY, PG_CLOSE };
static VOID PgPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    CHAR l[160], leaf[120];
    PkW2A(leaf, sizeof(leaf), ShLeafName(Ex.Path));
    if (Ex.Running) {
        _snprintf(l, sizeof(l), "Making the movie \"%s\"...", leaf);
        FontDraw(s, Apxw.FontUi, c.left + 16, c.top + 26, l, PK_BLACK);
        PkProgress(s, MakeRect(c.left + 16, c.top + 40, c.right - c.left - 32, 18), Ex.Done, MAX(Ex.Total, 1u));
        ULONG el = (ULONG)((KeQueryTickCount() - Ex.Started) / 1000), left = Ex.Done ? el * (Ex.Total - Ex.Done) / Ex.Done : 0;
        _snprintf(l, sizeof(l), "Picture %u of %u. About %u s left.", Ex.Done, Ex.Total, left);
        Cl99TextDim(s, c.left + 16, c.top + 76, l);
        PkButton(w, s, MakeRect(c.right - 96, c.bottom - 34, 84, 24), PG_CANCEL, "Cancel", TRUE, TRUE);
    } else {
        _snprintf(l, sizeof(l), Ex.Finished ? "The movie \"%s\" is made." : Ex.Failed ? "The movie couldn't be written: check there's room on the disk." : "The movie wasn't made.", leaf);
        PkWrap(s, Apxw.FontUi, c.left + 16, c.top + 14, c.right - c.left - 32, l, PK_BLACK);
        if (Ex.Finished) PkButton(w, s, MakeRect(c.right - 228, c.bottom - 34, 124, 24), PG_PLAY, "Watch It Now", TRUE, TRUE);
        PkButton(w, s, MakeRect(c.right - 96, c.bottom - 34, 84, 24), PG_CLOSE, "Close", !Ex.Finished, TRUE);
    }
}
static int PgHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT a = MakeRect(c.right - 96, c.bottom - 34, 84, 24), b = MakeRect(c.right - 228, c.bottom - 34, 124, 24);
    if (PtInRect(&a, x, y)) return Ex.Running ? PG_CANCEL : PG_CLOSE;
    if (!Ex.Running && Ex.Finished && PtInRect(&b, x, y)) return PG_PLAY;
    return 0;
}
static VOID PgClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == PG_CANCEL) Ex.Cancel = TRUE;
    if (id == PG_CLOSE) ShCloseWindow(w);
    if (id == PG_PLAY) { ShCloseWindow(w); ShOpenPath(&Win, Ex.Path); }
}
static VOID PgKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x01) PgClick(w, Ex.Running ? PG_CANCEL : PG_CLOSE, 0, 0, FALSE);
    else if (k->Ch == '\n' && !Ex.Running) PgClick(w, Ex.Finished ? PG_PLAY : PG_CLOSE, 0, 0, FALSE);
}
static VOID PgTick(PSHWINDOW w) { static ULONG b; if ((ULONG)KeQueryTickCount() / 250 != b) { b = (ULONG)KeQueryTickCount() / 250; ShInvalidateWindow(w); } }
static BOOLEAN PgClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Ex.Running) { Ex.Cancel = TRUE; return FALSE; } return TRUE; }
static VOID SaveMovieTo(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path || Ex.Running) return;
    StopPlay();
    wcsncpy(Ex.Path, Path, 259);
    Ex.Fps = 12; Ex.Quality = 80;
    Ex.Total = (ULONG)((ULONGLONG)FilmMs() * Ex.Fps / 1000);
    Ex.Done = 0; Ex.Cancel = Ex.Finished = Ex.Failed = FALSE;
    Ex.Started = KeQueryTickCount();
    Ex.Running = TRUE;
    static BOOLEAN reg;
    Prog.Paint = PgPaint; Prog.HitTest = PgHit; Prog.Click = PgClick; Prog.Tick = PgTick; Prog.Key = PgKey; Prog.QueryClose = PgClose; Prog.Icon = Icon16;
    if (!reg) { ShRegisterWindow(&Prog); reg = TRUE; }
    PkDialog(&Prog, &Win, "Save Movie", 420, 140);
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, ExportThread, NULL, 8, "MovieSave"))) { Ex.Running = FALSE; Ex.Failed = TRUE; }
}

/* ------------------------------------------------------------ the clip's Properties */
static CLIP Ed;
static int EdIndex;
static PK_FIELD PT1, PT2;
static PK_FIELD *PFocus;
static int EdSecs;
enum { PR_OK = 20, PR_CANCEL, PR_SECS = 30, PR_TRANS = 40, PR_EFF = 50, PR_BG = 60, PR_T1 = 70, PR_T2 };
static const int SecsOpt[6] = { 2, 3, 4, 5, 8, 12 };
enum { PR_VFX = 80 };
/* the dialog's rows, top to bottom */
static LONG RowY(RECT c, int Row) { static const LONG y[] = { 12, 42, 96, 126, 180 }; return c.top + y[Row]; }
static VOID PrPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    LONG x = c.left + 14, y = RowY(c, 0);
    PkLabel(s, x, y, "Time on screen:");
    if (Ed.Kind == K_VIDEO) { CHAR t[60]; _snprintf(t, sizeof(t), "%u.%u s (the whole clip)", Ed.Ms / 1000, Ed.Ms % 1000 / 100); FontDraw(s, Apxw.FontUi, x + 120, y + 13, t, PK_BLACK); }
    else for (int i = 0; i < 6; i++) { CHAR t[12]; _snprintf(t, sizeof(t), "%d s", SecsOpt[i]); PkRadio(s, x + 120 + i * 56, y, t, EdSecs == SecsOpt[i], TRUE); }
    y = RowY(c, 1);
    PkLabel(s, x, y, "Transition into it:");
    for (int i = 0; i < T_COUNT; i++) PkRadio(s, x + 120 + (i % 4) * 88, y + (i / 4) * 22, TransName[i], Ed.Trans == i, EdIndex != 0);
    y = RowY(c, 2);
    PkLabel(s, x, y, "Pan and zoom:");
    for (int i = 0; i < E_COUNT; i++) PkRadio(s, x + 120 + i * 88, y, EffName[i], Ed.Effect == i, Ed.Kind == K_PICTURE || Ed.Kind == K_TITLE);
    y = RowY(c, 3);
    PkLabel(s, x, y, "Video effect:");
    for (int i = 0; i < V_COUNT; i++) PkRadio(s, x + 120 + (i % 4) * 88, y + (i / 4) * 22, VfxName[i], Ed.Vfx == i, Ed.Kind != K_CREDITS);
    y = RowY(c, 4);
    GdiFillRect(s, MakeRect(x, y - 6, c.right - c.left - 28, 1), PK_SHADOW);
    if (Ed.Kind == K_TITLE) {
        PkLabel(s, x, y + 4, "Title:"); PT1.R = MakeRect(x + 120, y, 300, 22); PkField(s, &PT1, PFocus == &PT1);
        PkLabel(s, x, y + 34, "Under it:"); PT2.R = MakeRect(x + 120, y + 30, 300, 22); PkField(s, &PT2, PFocus == &PT2);
        PkLabel(s, x, y + 64, "Background:");
        for (int i = 0; i < NBG; i++) PkRadio(s, x + 120 + (i % 3) * 110, y + 64 + (i / 3) * 22, BgName[i], Ed.Bg == i, TRUE);
    } else if (Ed.Kind == K_CREDITS) {
        PkLabel(s, x, y + 4, "Heading:"); PT1.R = MakeRect(x + 120, y, 300, 22); PkField(s, &PT1, PFocus == &PT1);
        PkLabel(s, x, y + 34, "Names:"); PT2.R = MakeRect(x + 120, y + 30, 300, 22); PkField(s, &PT2, PFocus == &PT2);
        Cl99TextDim(s, x + 120, y + 70, "(put a | between names: each goes on a line of its own)");
    } else {
        PkLabel(s, x, y + 4, "Caption:"); PT1.R = MakeRect(x + 120, y, 300, 22); PkField(s, &PT1, PFocus == &PT1);
        Cl99TextDim(s, x + 120, y + 40, "(words shown along the bottom of the clip; leave it empty for none)");
    }
    PkButton(w, s, MakeRect(c.right - 180, c.bottom - 36, 80, 24), PR_OK, "OK", TRUE, TRUE);
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), PR_CANCEL, "Cancel", FALSE, TRUE);
}
static int PrHit(PSHWINDOW w, LONG x0, LONG y0, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    #define HT(rr, id) do { r = (rr); if (PtInRect(&r, x0, y0)) return (id); } while (0)
    HT(MakeRect(c.right - 180, c.bottom - 36, 80, 24), PR_OK);
    HT(MakeRect(c.right - 92, c.bottom - 36, 80, 24), PR_CANCEL);
    LONG x = c.left + 14;
    if (Ed.Kind != K_VIDEO) for (int i = 0; i < 6; i++) HT(PkRadio(NULL, x + 120 + i * 56, RowY(c, 0), "12 s", 0, 1), PR_SECS + i);
    for (int i = 0; i < T_COUNT; i++) HT(PkRadio(NULL, x + 120 + (i % 4) * 88, RowY(c, 1) + (i / 4) * 22, TransName[i], 0, 1), PR_TRANS + i);
    if (Ed.Kind == K_PICTURE || Ed.Kind == K_TITLE) for (int i = 0; i < E_COUNT; i++) HT(PkRadio(NULL, x + 120 + i * 88, RowY(c, 2), EffName[i], 0, 1), PR_EFF + i);
    if (Ed.Kind != K_CREDITS) for (int i = 0; i < V_COUNT; i++) HT(PkRadio(NULL, x + 120 + (i % 4) * 88, RowY(c, 3) + (i / 4) * 22, VfxName[i], 0, 1), PR_VFX + i);
    HT(PT1.R, PR_T1);
    if (Ed.Kind == K_TITLE || Ed.Kind == K_CREDITS) HT(PT2.R, PR_T2);
    if (Ed.Kind == K_TITLE) for (int i = 0; i < NBG; i++) HT(PkRadio(NULL, x + 120 + (i % 3) * 110, RowY(c, 4) + 64 + (i / 3) * 22, BgName[i], 0, 1), PR_BG + i);
    #undef HT
    return 0;
}
static VOID PrFinish(BOOLEAN Ok)
{
    if (Ok && EdIndex >= 0 && EdIndex < NClips) {
        CLIP *c = &Clips[EdIndex];
        BOOLEAN text = (Ed.Kind == K_TITLE || Ed.Kind == K_CREDITS) && (strcmp(c->Text1, PT1.E.Text) || strcmp(c->Text2, PT2.E.Text) || c->Bg != Ed.Bg);
        if (Ed.Kind != K_VIDEO) c->Ms = (ULONG)EdSecs * 1000;
        c->Trans = Ed.Trans; c->Effect = Ed.Effect; c->Bg = Ed.Bg; c->Vfx = Ed.Vfx;
        if (Ed.Kind == K_TITLE || Ed.Kind == K_CREDITS) { strncpy(c->Text1, PT1.E.Text, 59); strncpy(c->Text2, PT2.E.Text, 59); }
        else strncpy(c->Caption, PT1.E.Text, 59);
        if (text) ClipStill(c);
        Dirty = TRUE;
    }
    ShCloseWindow(&Props);
    ShInvalidateWindow(&Win);
}
static VOID PrClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == PR_OK || id == PR_CANCEL) { PrFinish(id == PR_OK); return; }
    if (id >= PR_SECS && id < PR_SECS + 6) EdSecs = SecsOpt[id - PR_SECS];
    if (id >= PR_TRANS && id < PR_TRANS + T_COUNT && EdIndex != 0) Ed.Trans = id - PR_TRANS;
    if (id >= PR_EFF && id < PR_EFF + E_COUNT) Ed.Effect = id - PR_EFF;
    if (id >= PR_VFX && id < PR_VFX + V_COUNT) Ed.Vfx = id - PR_VFX;
    if (id >= PR_BG && id < PR_BG + NBG) Ed.Bg = id - PR_BG;
    if (id == PR_T1) { PFocus = &PT1; PkFieldClick(&PT1, x); }
    if (id == PR_T2) { PFocus = &PT2; PkFieldClick(&PT2, x); }
    ShInvalidateWindow(w);
}
static VOID PrKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Code == 0x01) { PrFinish(FALSE); return; }
    if (k->Ch == '\n') { PrFinish(TRUE); return; }
    if (k->Code == 0x0F && (Ed.Kind == K_TITLE || Ed.Kind == K_CREDITS)) { PFocus = PFocus == &PT1 ? &PT2 : &PT1; ShInvalidateWindow(w); return; }
    if (PFocus && PkFieldKey(PFocus, k)) ShInvalidateWindow(w);
}
static VOID PrTick(PSHWINDOW w) { static ULONG b; if (PFocus && (ULONG)KeQueryTickCount() / 530 != b) { b = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); } }
static VOID ClipProps(int i)
{
    if (i < 0 || i >= NClips) return;
    EdIndex = i; Ed = Clips[i]; EdSecs = (int)(Ed.Ms / 1000);
    BOOLEAN two = Ed.Kind == K_TITLE || Ed.Kind == K_CREDITS;
    ShEditSet(&PT1.E, two ? Ed.Text1 : Ed.Caption, FALSE); ShEditSet(&PT2.E, Ed.Text2, FALSE);
    PFocus = &PT1;
    static BOOLEAN reg;
    Props.Paint = PrPaint; Props.HitTest = PrHit; Props.Click = PrClick; Props.Key = PrKey; Props.Tick = PrTick; Props.Icon = Icon16;
    if (!reg) { ShRegisterWindow(&Props); reg = TRUE; }
    PkDialog(&Props, &Win, Ed.Kind == K_TITLE ? "Title Properties" : Ed.Kind == K_CREDITS ? "Credits Properties" : Ed.Kind == K_VIDEO ? "Video Clip Properties" : "Picture Properties", 520, Ed.Kind == K_TITLE ? 330 : 290);
}

/* ------------------------------------------------------------ the window */
#define COLL_W 196
#define STRIP_H 128
static PCSTR const Menus[] = { "File", "Edit", "Clip", "Play", "Help" };
enum { M_NEW = 1, M_OPEN, M_SAVE, M_SAVEAS, M_MOVIE, M_EXIT, M_DELETE, M_LEFT, M_RIGHT, M_PROPS, M_IMPORT, M_TOSTORY, M_TITLE, M_MUSIC, M_NOMUSIC, M_PLAY, M_STOPP, M_START, M_HELP, M_ABOUT, M_REMOVEITEM, M_CREDITS };
enum { EL_TOOL = 20, EL_ITEMS = 30, EL_MON, EL_PLAY, EL_STOP, EL_SEEK, EL_STRIP, EL_SLEFT, EL_SRIGHT, EL_MUSIC };
static PCSTR const ToolText[] = { "Import", "Add Title", "Add Credits", "Music", "Save Movie" };
static RECT ToolR(RECT c, int i) { return MakeRect(c.left + 4 + i * 80, c.top + PK_MENU_H + 2, 78, 40); }
static RECT CollR(RECT c) { return MakeRect(c.left + 4, c.top + PK_MENU_H + 66, COLL_W, c.bottom - c.top - PK_MENU_H - 70 - STRIP_H - PK_STATUS_H - 18); }
static RECT MonR(RECT c) { RECT k = CollR(c); LONG aw = c.right - k.right - 16, ah = k.bottom - k.top - 44; LONG w = MIN(aw, ah * 4 / 3); return MakeRect(k.right + 8 + (aw - w) / 2, k.top, w, w * 3 / 4); }
static RECT StripR(RECT c) { return MakeRect(c.left + 4, c.bottom - PK_STATUS_H - STRIP_H, c.right - c.left - 8, STRIP_H - 26); }
static RECT MusicR(RECT c) { RECT s = StripR(c); return MakeRect(s.left, s.bottom + 2, s.right - s.left, 22); }
static RECT CellR(RECT c, int i) { RECT s = StripR(c); return MakeRect(s.left + 24 + i * 108 - StripLeft, s.top + 8, 92, 86); }
static RECT ItemR(RECT c, int i) { RECT k = CollR(c); return MakeRect(k.left + 8 + (i % 2) * 92, k.top + 8 + (i / 2 - ITop) * 84, 84, 78); }
static RECT PlayR(RECT c) { RECT m = MonR(c); return MakeRect(m.left, m.bottom + 8, 30, 26); }
static RECT StopR(RECT c) { RECT m = MonR(c); return MakeRect(m.left + 34, m.bottom + 8, 30, 26); }
static RECT SeekR(RECT c) { RECT m = MonR(c); return MakeRect(m.left + 72, m.bottom + 14, m.right - m.left - 160, 14); }
static VOID Thumb(PSURFACE s, PSURFACE t, LONG x, LONG y)
{
    RECT keep = s->Clip, r = MakeRect(x, y, 80, 60), cl;
    if (!t) return;
    IntersectRect(&cl, &r, &keep);
    if (RectEmpty(&cl)) return;
    GdiSetClip(s, &cl);
    GdiBlit(s, x, y, t);
    GdiSetClip(s, &keep);
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    PkPaintMenu(w, s, c, Menus, 5);
    PAPXIMAGE ti[5] = { ShIcons.Picture16, ITitle ? ITitle : Icon16, ITitle ? ITitle : Icon16, IMusic ? IMusic : Icon16, Icon16 };
    for (int i = 0; i < 5; i++) PkTool(w, s, ToolR(c, i), EL_TOOL + i, ToolText[i], ti[i] ? ti[i] : Icon16, FALSE);
    GdiFillRect(s, MakeRect(c.left, c.top + PK_MENU_H + 43, c.right - c.left, 1), PK_SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + PK_MENU_H + 44, c.right - c.left, 1), PK_WHITE);
    /* the Collection */
    RECT k = CollR(c);
    FontDraw(s, Apxw.FontUiBold, k.left, k.top - 6, "Collection", PK_BLACK);
    Cl99Sunken(s, k, PK_WHITE);
    RECT keep = s->Clip, cl, kin = InflateRectR(k, -2);
    IntersectRect(&cl, &kin, &keep);
    GdiSetClip(s, &cl);
    for (int i = 0; i < NItems; i++) {
        RECT r = ItemR(c, i);
        if (r.bottom < k.top || r.top > k.bottom) continue;
        if (i == ISel) GdiFillRect(s, InflateRectR(r, 1), PK_NAVY);
        Thumb(s, Items[i].Thumb, r.left + 2, r.top + 2);
        CHAR n[40]; PkW2A(n, sizeof(n), ShLeafName(Items[i].Path));
        FontDrawFit(s, Apxw.FontSmall, r.left + 2, r.top + 74, n, i == ISel ? PK_WHITE : PK_BLACK, 80);
    }
    if (!NItems) PkWrap(s, Apxw.FontUi, k.left + 10, k.top + 10, k.right - k.left - 20, "Click Import to bring pictures in. Double-click one to put it on the storyboard.", RGB(100, 100, 100));
    GdiSetClip(s, &keep);
    /* the Monitor */
    RECT m = MonR(c);
    Cl99Sunken(s, InflateRectR(m, 2), RGB(0, 0, 0));
    if (Mon) {
        if (!Ex.Running) Render(Mon, PosMs);      /* (while the movie is being saved, the saving owns the clips) */
        if (m.right - m.left == FW) { RECT mc; IntersectRect(&mc, &m, &keep); GdiSetClip(s, &mc); GdiBlit(s, m.left, m.top, Mon); GdiSetClip(s, &keep); }
        else GdiStretchSurface(s, m, Mon, MakeRect(0, 0, FW, FH), 0);
    }
    RECT pr = PlayR(c), sr = StopR(c), sk = SeekR(c);
    Cl99Button(s, pr, "", w->Pressed == EL_PLAY && w->Hot == EL_PLAY, FALSE, NClips > 0);
    Cl99Button(s, sr, "", w->Pressed == EL_STOP && w->Hot == EL_STOP, FALSE, TRUE);
    LONG cx = (pr.left + pr.right) / 2, cy = (pr.top + pr.bottom) / 2;
    if (PlayingNow) { GdiFillRect(s, MakeRect(cx - 5, cy - 6, 4, 12), PK_BLACK); GdiFillRect(s, MakeRect(cx + 1, cy - 6, 4, 12), PK_BLACK); }
    else for (int i = 0; i < 10; i++) GdiFillRect(s, MakeRect(cx - 4 + i, cy - 6 + i * 6 / 10, 1, 12 - (i * 6 / 10) * 2), NClips ? PK_BLACK : PK_SHADOW);
    cx = (sr.left + sr.right) / 2;
    GdiFillRect(s, MakeRect(cx - 5, cy - 5, 10, 10), PK_BLACK);
    LONG len = FilmMs();
    Cl99Slider(s, sk, (ULONG)MIN(PosMs, len), (ULONG)MAX(len, 1L));
    CHAR tm[40]; _snprintf(tm, sizeof(tm), "%ld:%02ld / %ld:%02ld", PosMs / 60000, PosMs / 1000 % 60, len / 60000, len / 1000 % 60);
    FontDraw(s, Apxw.FontUi, sk.right + 8, sk.top + 11, tm, PK_BLACK);
    /* the Storyboard */
    RECT st = StripR(c);
    FontDraw(s, Apxw.FontUiBold, st.left, st.top - 6, "Storyboard", PK_BLACK);
    Cl99Sunken(s, st, RGB(96, 104, 120));
    RECT sin = InflateRectR(st, -2);
    IntersectRect(&cl, &sin, &keep);
    GdiSetClip(s, &cl);
    for (int i = 0; i <= NClips; i++) {
        RECT r = CellR(c, i);
        if (r.left > st.right || r.right < st.left) continue;
        if (i == NClips) { Cl99Edge(s, r, RGB(150, 156, 170), RGB(150, 156, 170)); PkWrap(s, Apxw.FontSmall, r.left + 6, r.top + 22, r.right - r.left - 12, NClips ? "Add more here" : "Double-click a picture to put it here", RGB(220, 226, 240)); break; }
        CLIP *k2 = &Clips[i];
        GdiFillRect(s, r, i == Sel ? RGB(255, 236, 140) : RGB(220, 224, 232));
        Cl99Edge(s, r, PK_WHITE, PK_DARK);
        Thumb(s, k2->Thumb, r.left + 6, r.top + 5);
        CHAR d[40]; _snprintf(d, sizeof(d), "%s%u s%s%s", k2->Kind == K_VIDEO ? "Video, " : k2->Kind == K_CREDITS ? "Credits, " : "", k2->Ms / 1000, k2->Vfx ? "  " : "", k2->Vfx ? VfxName[k2->Vfx] : "");
        FontDrawFit(s, Apxw.FontSmall, r.left + 6, r.top + 78, d, PK_BLACK, 82);
        if (i > 0) {                    /* the transition, between the cells */
            RECT t = MakeRect(r.left - 15, r.top + 26, 14, 20);
            GdiFillRect(s, t, k2->Trans == T_CUT ? RGB(140, 146, 160) : RGB(80, 150, 240));
            CHAR one[2] = { TransName[k2->Trans][0], 0 };
            PkCentered(s, Apxw.FontSmall, t, one, PK_WHITE);
        }
    }
    GdiSetClip(s, &keep);
    if (StripLeft > 0) { RECT a = MakeRect(st.left + 2, st.top + 2, 16, st.bottom - st.top - 4); GdiFillRect(s, a, RGB(60, 66, 80)); PkCentered(s, Apxw.FontUiBold, a, "<", PK_WHITE); }
    if (CellR(c, NClips).right > st.right) { RECT a = MakeRect(st.right - 18, st.top + 2, 16, st.bottom - st.top - 4); GdiFillRect(s, a, RGB(60, 66, 80)); PkCentered(s, Apxw.FontUiBold, a, ">", PK_WHITE); }
    /* the music line */
    RECT mu = MusicR(c);
    GdiFillRect(s, mu, MusicPath[0] ? RGB(200, 230, 200) : RGB(230, 230, 230));
    Cl99Edge(s, mu, PK_SHADOW, PK_WHITE);
    if (IMusic) GdiDrawImageScaled(s, IMusic, MakeRect(mu.left + 4, mu.top + 3, 16, 16), 255);
    CHAR ml[200], leaf[120];
    PkW2A(leaf, sizeof(leaf), MusicPath[0] ? ShLeafName(MusicPath) : L"");
    _snprintf(ml, sizeof(ml), MusicPath[0] ? (MusicBusy ? "Music: %s (getting it ready...)" : "Music: %s") : "No music: click Music to choose a song (WAV or MP3).", leaf);
    FontDrawFit(s, Apxw.FontUi, mu.left + 24, mu.top + 15, ml, PK_BLACK, mu.right - mu.left - 30);
    /* the status bar */
    CHAR a[80], b[260];
    _snprintf(a, sizeof(a), NClips == 1 ? "1 clip" : "%d clips", NClips);
    PkW2A(leaf, sizeof(leaf), ProjPath[0] ? ShLeafName(ProjPath) : L"Untitled");
    _snprintf(b, sizeof(b), "%s%s", leaf, Dirty ? " (changed)" : "");
    PCSTR parts[] = { a, b }; LONG wd[] = { 100, -1 };
    PkPaintStatus(s, c, parts, wd, 2);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = PkHitMenu(c, Menus, 5, x, y);
    if (m) return m;
    RECT r;
    for (int i = 0; i < 5; i++) { r = ToolR(c, i); if (PtInRect(&r, x, y)) return EL_TOOL + i; }
    r = CollR(c); if (PtInRect(&r, x, y)) return EL_ITEMS;
    r = PlayR(c); if (PtInRect(&r, x, y)) return EL_PLAY;
    r = StopR(c); if (PtInRect(&r, x, y)) return EL_STOP;
    r = SeekR(c); if (PtInRect(&r, x, y)) return EL_SEEK;
    r = StripR(c);
    if (PtInRect(&r, x, y)) {
        if (StripLeft > 0 && x < r.left + 18) return EL_SLEFT;
        if (CellR(c, NClips).right > r.right && x > r.right - 18) return EL_SRIGHT;
        return EL_STRIP;
    }
    r = MusicR(c); if (PtInRect(&r, x, y)) return EL_MUSIC;
    return 0;
}
static VOID AddClip(int Kind, PCWSTR Path, int At)
{
    if (NClips >= MAX_CLIPS) { PkInfo(&Win, "Movie Maker", "The storyboard is full."); return; }
    if (Kind == K_PICTURE && Path && IsVideo(Path)) Kind = K_VIDEO;
    if (At < 0 || At > NClips) At = NClips;
    memmove(&Clips[At + 1], &Clips[At], (NClips - At) * sizeof(CLIP));
    CLIP *c = &Clips[At];
    memset(c, 0, sizeof(*c));
    c->Kind = Kind; c->Ms = Kind == K_TITLE ? 3000 : Kind == K_CREDITS ? 8000 : Kind == K_VIDEO ? 0 : 4000; c->Trans = At ? T_FADE : T_CUT;
    if (Path) wcsncpy(c->Path, Path, 199);
    if (Kind == K_TITLE) { strcpy(c->Text1, NClips ? "The End" : "My Movie"); c->Text2[0] = 0; }
    if (Kind == K_CREDITS) { strcpy(c->Text1, "Starring"); strcpy(c->Text2, "Everyone in the family|Directed by Me|Made with Apex Movie Maker"); }
    NClips++;
    ClipStill(c);
    Sel = At;
    Dirty = TRUE;
}
static VOID Imported(PVOID Ctx, PCWSTR Path);
static BOOLEAN ImportCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Leaf);
    if (!(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (ShIsPictureFileName(Path) || IsVideo(Path))) AddItem(Path);
    return NItems < MAX_ITEMS;
}
static VOID Imported(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    if (!ShIsPictureFileName(Path) && !IsVideo(Path)) { PkError(&Win, "Import", "Movie Maker can bring in video (.avi) and pictures (.jpg, .png, .gif and .bmp)."); return; }
    int before = NItems;
    AddItem(Path);
    if (NItems == before && NItems < MAX_ITEMS) PkError(&Win, "Import", IsVideo(Path) ? "That video couldn't be opened: Movie Maker reads AVI films of Motion JPEG pictures." : "That picture couldn't be opened.");
    ISel = NItems - 1;
    Dirty = TRUE;
    ShInvalidateWindow(&Win);
}
static VOID FolderImported(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (!Path) return; PkListDir(Path, ImportCb, NULL); Dirty = TRUE; ShInvalidateWindow(&Win); }
static VOID MusicChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    if (!PkExt(Path, L".wav") && !PkExt(Path, L".mp3")) { PkError(&Win, "Music", "Choose a song: a .wav or .mp3 file."); return; }
    StopPlay();
    wcsncpy(MusicPath, Path, 199);
    LoadMusic();
    Dirty = TRUE;
    ShInvalidateWindow(&Win);
}
static VOID ProjOpened(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !LoadProject(Path)) PkError(&Win, "Open Project", "That project couldn't be opened."); ShInvalidateWindow(&Win); }
static VOID ProjSaved(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !SaveProject(Path)) PkError(&Win, "Save Project", "The project couldn't be saved there."); ShInvalidateWindow(&Win); }
static int AfterSave;                   /* what to do once "save changes?" is answered: 1 new, 2 open, 3 exit */
static VOID Proceed(VOID)
{
    WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE);
    if (AfterSave == 1) NewProject();
    else if (AfterSave == 2) ShFileDialogEx(&Win, FALSE, "Open Project", d, L"", L".mmp", "Movie Maker projects (.mmp)", ProjOpened, NULL);
    else if (AfterSave == 3) { Dirty = FALSE; ShRequestClose(&Win); }
    ShInvalidateWindow(&Win);
}
static VOID SaveAnswer(PVOID Ctx, int B)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (B == 2) return;
    if (B == 0) { if (ProjPath[0]) SaveProject(ProjPath); else { WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE); ShFileDialogEx(&Win, TRUE, "Save Project", d, L"My Movie.mmp", L".mmp", NULL, ProjSaved, NULL); return; } }
    Dirty = FALSE;
    Proceed();
}
static VOID AskSave(int Then)
{
    static PCSTR const b[] = { "Yes", "No", "Cancel" };
    AfterSave = Then;
    if (!Dirty) { Proceed(); return; }
    ShMessageBox(&Win, "Movie Maker", "Save the changes to this project?", MB_ICON_QUESTION, b, 3, 0, 2, SaveAnswer, NULL);
}
static VOID Command(PSHWINDOW w, int Cmd)
{
    WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE);
    switch (Cmd) {
    case M_NEW: AskSave(1); break;
    case M_OPEN: AskSave(2); break;
    case M_SAVE: if (ProjPath[0]) { if (!SaveProject(ProjPath)) PkError(w, "Save Project", "The project couldn't be saved."); break; } /* fall through */
    case M_SAVEAS: ShFileDialogEx(w, TRUE, "Save Project As", d, L"My Movie.mmp", L".mmp", NULL, ProjSaved, NULL); break;
    case M_MOVIE:
        if (!NClips) { PkInfo(w, "Save Movie", "Put some pictures or titles on the storyboard first."); break; }
        if (MusicBusy) { PkInfo(w, "Save Movie", "The music is still being got ready: try again in a moment."); break; }
        ShFileDialogEx(w, TRUE, "Save Movie", VidDir, L"My Movie.avi", L".avi", "AVI films (.avi): Motion JPEG pictures, 320 x 240", SaveMovieTo, NULL);
        break;
    case M_EXIT: ShRequestClose(w); return;
    case M_DELETE: if (Sel >= 0 && Sel < NClips) { StopPlay(); FreeClip(&Clips[Sel]); memmove(&Clips[Sel], &Clips[Sel + 1], (NClips - Sel - 1) * sizeof(CLIP)); NClips--; if (Sel >= NClips) Sel = NClips - 1; if (NClips) Clips[0].Trans = T_CUT; Dirty = TRUE; } break;
    case M_LEFT: case M_RIGHT: {
        int to = Sel + (Cmd == M_LEFT ? -1 : 1);
        if (Sel >= 0 && to >= 0 && to < NClips) { CLIP t = Clips[Sel]; Clips[Sel] = Clips[to]; Clips[to] = t; Sel = to; Clips[0].Trans = T_CUT; if (NClips > 1 && Clips[1].Trans == T_CUT) Clips[1].Trans = T_FADE; Dirty = TRUE; }
        break;
    }
    case M_PROPS: ClipProps(Sel); break;
    case M_IMPORT: ShFileDialogEx(w, FALSE, "Import Video or a Picture", VidDir, L"", L".avi", "Video (.avi) and pictures (.jpg, .png, .gif, .bmp)", Imported, NULL); break;
    case M_REMOVEITEM: if (ISel >= 0 && ISel < NItems) { if (Items[ISel].Still) GdiFreeSurface(Items[ISel].Still); if (Items[ISel].Thumb) GdiFreeSurface(Items[ISel].Thumb); memmove(&Items[ISel], &Items[ISel + 1], (NItems - ISel - 1) * sizeof(ITEM)); NItems--; ISel = -1; Dirty = TRUE; } break;
    case M_TOSTORY: if (ISel >= 0) AddClip(K_PICTURE, Items[ISel].Path, Sel >= 0 ? Sel + 1 : -1); break;
    case M_TITLE: AddClip(K_TITLE, NULL, Sel >= 0 ? Sel + 1 : -1); ClipProps(Sel); break;
    case M_CREDITS: AddClip(K_CREDITS, NULL, -1); ClipProps(Sel); break;
    case M_MUSIC: ShFileDialogEx(w, FALSE, "Choose Music", MusDir, L"", L".wav", "Songs (.wav, .mp3)", MusicChosen, NULL); break;
    case M_NOMUSIC: StopPlay(); MusicPath[0] = 0; LoadMusic(); Dirty = TRUE; break;
    case M_PLAY: if (PlayingNow) StopPlay(); else StartPlay(); break;
    case M_STOPP: StopPlay(); PosMs = 0; break;
    case M_START: StopPlay(); PosMs = Sel >= 0 ? ClipStart(Sel) : 0; break;
    case M_HELP: PkInfo(w, "Movie Maker Help",
        "1. Import video clips (.avi) and pictures into the Collection (or a folder of them: Clip, Import Folder).\n2. Double-click one to put it on the Storyboard, after the clip selected. "
        "Add Title puts a title card there; Add Credits puts closing credits at the end.\n3. Double-click a clip on the storyboard for its transition, video effect, caption and (for pictures) time on screen and pan or zoom. "
        "Edit, Move Left and Move Right change the order.\n4. Music: choose a song to play under the film.\n5. Play shows it in the Monitor; Save Movie makes an AVI film of it."); break;
    case M_ABOUT: PkAbout(w, "Apex Movie Maker", "2.0", "Home movies from your video clips and pictures."); break;
    }
    ShInvalidateWindow(w);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    RECT c = ShClientRect(w);
    if (id >= PK_MENU && id < PK_MENU + 5) {
        SH_MENU_ITEM m[14];
        ULONG n = 0;
        switch (id - PK_MENU) {
        case 0: m[n++] = (SH_MENU_ITEM){ "New Project\tCtrl+N", M_NEW }; m[n++] = (SH_MENU_ITEM){ "Open Project...\tCtrl+O", M_OPEN };
                m[n++] = (SH_MENU_ITEM){ "Save Project\tCtrl+S", M_SAVE }; m[n++] = (SH_MENU_ITEM){ "Save Project As...", M_SAVEAS }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Save Movie...", M_MOVIE, !NClips }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Exit", M_EXIT }; break;
        case 1: m[n++] = (SH_MENU_ITEM){ "Delete Clip\tDel", M_DELETE, Sel < 0 }; m[n++] = (SH_MENU_ITEM){ "Move Left\tCtrl+Left", M_LEFT, Sel <= 0 };
                m[n++] = (SH_MENU_ITEM){ "Move Right\tCtrl+Right", M_RIGHT, Sel < 0 || Sel >= NClips - 1 }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Properties...\tEnter", M_PROPS, Sel < 0 }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Remove from Collection", M_REMOVEITEM, ISel < 0 }; break;
        case 2: m[n++] = (SH_MENU_ITEM){ "Import Picture...", M_IMPORT }; m[n++] = (SH_MENU_ITEM){ "Import Folder of Pictures...", 900 };
                m[n++] = (SH_MENU_ITEM){ "Add to Storyboard", M_TOSTORY, ISel < 0 }; m[n++] = (SH_MENU_ITEM){ "Add Title...", M_TITLE }; m[n++] = (SH_MENU_ITEM){ "Add Credits...", M_CREDITS }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Choose Music...", M_MUSIC }; m[n++] = (SH_MENU_ITEM){ "No Music", M_NOMUSIC, !MusicPath[0] }; break;
        case 3: m[n++] = (SH_MENU_ITEM){ PlayingNow ? "Pause\tSpace" : "Play\tSpace", M_PLAY, !NClips }; m[n++] = (SH_MENU_ITEM){ "Stop", M_STOPP };
                m[n++] = (SH_MENU_ITEM){ "Go to the Selected Clip", M_START, Sel < 0 }; break;
        default: m[n++] = (SH_MENU_ITEM){ "Help Topics\tF1", M_HELP }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "About Movie Maker", M_ABOUT }; break;
        }
        PkOpenMenu(w, Menus, id - PK_MENU, m, n);
        return;
    }
    switch (id) {
    case EL_TOOL: Command(w, M_IMPORT); return;
    case EL_TOOL + 1: Command(w, M_TITLE); return;
    case EL_TOOL + 2: Command(w, M_CREDITS); return;
    case EL_TOOL + 3: case EL_MUSIC: Command(w, M_MUSIC); return;
    case EL_TOOL + 4: Command(w, M_MOVIE); return;
    case EL_PLAY: Command(w, M_PLAY); return;
    case EL_STOP: Command(w, M_STOPP); return;
    case EL_SEEK: { RECT sk = SeekR(c); StopPlay(); PosMs = (LONG)Cl99SliderPos(sk, x, (ULONG)MAX(FilmMs(), 1L)); break; }
    case EL_SLEFT: StripLeft = MAX(0L, StripLeft - 324); break;
    case EL_SRIGHT: StripLeft += 324; break;
    case EL_ITEMS: {
        ISel = -1;
        for (int i = 0; i < NItems; i++) { RECT r = ItemR(c, i); if (PtInRect(&r, x, y)) ISel = i; }
        if (Dbl && ISel >= 0) Command(w, M_TOSTORY);
        break;
    }
    case EL_STRIP: {
        int hit = -1;
        for (int i = 0; i < NClips; i++) { RECT r = CellR(c, i); if (PtInRect(&r, x, y)) hit = i; }
        Sel = hit;
        if (hit >= 0) { StopPlay(); PosMs = ClipStart(hit); if (Dbl) ClipProps(hit); }
        break;
    }
    }
    ShInvalidateWindow(w);
}
static VOID MenuCmd(PSHWINDOW w, int Cmd)
{
    if (Cmd == 900) { ShFolderDialog(w, "Import Folder of Pictures", PicDir, "Every picture in the folder comes into the Collection.", FolderImported, NULL); return; }
    Command(w, Cmd);
}
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(Phase);
    if (id == EL_SEEK) Click(w, id, x, y, FALSE);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ctrl && k->Code == 0x31) { Command(w, M_NEW); return; }
    if (k->Ctrl && k->Code == 0x18) { Command(w, M_OPEN); return; }
    if (k->Ctrl && k->Code == 0x1F) { Command(w, M_SAVE); return; }
    if (k->Ctrl && k->E0 && k->Code == 0x4B) { Command(w, M_LEFT); return; }
    if (k->Ctrl && k->E0 && k->Code == 0x4D) { Command(w, M_RIGHT); return; }
    if (k->Code == 0x53 && k->E0) { Command(w, M_DELETE); return; }
    if (k->Ch == ' ') { Command(w, M_PLAY); return; }
    if (k->Ch == '\n') { Command(w, M_PROPS); return; }
    if (k->Code == 0x3B) { Command(w, M_HELP); return; }
    if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D) && NClips) {
        Sel = CLAMP(Sel + (k->Code == 0x4D ? 1 : -1), 0, NClips - 1);
        StopPlay(); PosMs = ClipStart(Sel);
        RECT c = ShClientRect(w), r = CellR(c, Sel), st = StripR(c);
        if (r.left < st.left + 20) StripLeft = MAX(0L, StripLeft - (st.left + 20 - r.left));
        if (r.right > st.right - 20) StripLeft += r.right - (st.right - 20);
        ShInvalidateWindow(w);
    }
}
static VOID Wheel(PSHWINDOW w, LONG d)
{
    RECT c = ShClientRect(w), k = CollR(c);
    if (ShMouseX < k.right) ITop = CLAMP(ITop - d, 0, MAX(0, (NItems + 1) / 2 - 1));
    else StripLeft = MAX(0L, StripLeft - d * 108);
    ShInvalidateWindow(w);
}
static VOID Tick(PSHWINDOW w)
{
    static BOOLEAN wasBusy;
    if (wasBusy && !MusicBusy) ShInvalidateWindow(w);
    wasBusy = MusicBusy;
    if (!PlayingNow) return;
    static ULONGLONG last;
    ULONGLONG now = KeQueryTickCount();
    FeedMusic();
    if (now - last < 66) return;
    last = now;
    PosMs = PlayFrom + (LONG)(now - PlayStart);
    if (PosMs >= FilmMs()) { PosMs = FilmMs(); StopPlay(); }
    ShInvalidateWindow(w);
}
static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Ex.Running) return FALSE;
    if (Dirty) { AskSave(3); return FALSE; }
    StopPlay();
    return TRUE;
}

/* the sample pictures and tune go into My Pictures and My Music the first time */
static WCHAR CopyTo[300];
static BOOLEAN CopyCb(PVOID x, PCWSTR p, PCWSTR leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(x);
    if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) return TRUE;
    WCHAR to[360]; _snwprintf(to, ARRAYSIZE(to), L"%s\\%s", CopyTo, leaf);
    PVOID data; ULONG n;
    if (!PkExists(to) && NT_SUCCESS(IoReadWholeFile(p, &data, &n))) { IoWriteWholeFile(to, data, n); ExFreePool(data); }
    return TRUE;
}
static VOID Samples(PCWSTR Folder, PCWSTR Ini)
{
    if (PkIniInt(Ini, "Samples", 0)) return;
    PkIniSetInt(Ini, "Samples", 1);
    WCHAR src[300];
    _snwprintf(src, ARRAYSIZE(src), L"%s\\Sample Pictures", Folder);
    _snwprintf(CopyTo, ARRAYSIZE(CopyTo), L"%s\\Sample Pictures", PicDir);
    if (PkIsFolder(src)) { PkMakeFolders(CopyTo); PkListDir(src, CopyCb, NULL); }
    _snwprintf(src, ARRAYSIZE(src), L"%s\\Sample Music", Folder);
    _snwprintf(CopyTo, ARRAYSIZE(CopyTo), L"%s\\Sample Music", MusDir);
    if (PkIsFolder(src)) { PkMakeFolders(CopyTo); PkListDir(src, CopyCb, NULL); }
    _snwprintf(src, ARRAYSIZE(src), L"%s\\Sample Videos", Folder);
    _snwprintf(CopyTo, ARRAYSIZE(CopyTo), L"%s\\Sample Videos", VidDir);
    if (PkIsFolder(src)) { PkMakeFolders(CopyTo); PkListDir(src, CopyCb, NULL); }
    /* a first project to start from: the samples in the Collection */
    PkListDir(CopyTo, ImportCb, NULL);
    _snwprintf(src, ARRAYSIZE(src), L"%s\\Sample Pictures", PicDir);
    PkListDir(src, ImportCb, NULL);
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"MOVIEMK.AIM"); Icon16 = PkIcon(Args, L"MOVIEM16.AIM"); ITitle = PkIcon(Args, L"TITLE16.AIM"); IMusic = PkIcon(Args, L"MUSIC16.AIM");
        Mon = GdiCreateSurface(FW, FH); SA = GdiCreateSurface(FW, FH); SB = GdiCreateSurface(FW, FH);
        if (!Mon || !SA || !SB) return STATUS_NO_MEMORY;
        ShGetUserFolder(L"Pictures", PicDir, ARRAYSIZE(PicDir), TRUE);
        ShGetUserFolder(L"Music", MusDir, ARRAYSIZE(MusDir), TRUE);
        if (!ShGetUserFolder(L"Videos", VidDir, ARRAYSIZE(VidDir), TRUE)) ShGetUserFolder(L"Documents", VidDir, ARRAYSIZE(VidDir), TRUE);
        WCHAR ini[260]; PkIniPath(ini, ARRAYSIZE(ini), L"MOVIEMK.INI");
        Samples(Args->Folder, ini);
        Win.Title = "Movie Maker 2";
        Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        LONG W = MIN(780L, wa.right - wa.left - 20), H = MIN(560L, wa.bottom - wa.top - 10);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.MinW = 700; Win.MinH = 500;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Drag = Drag; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick; Win.QueryClose = QueryClose; Win.MenuCommand = MenuCmd;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    if (Args->Document && Args->Document[0] && PkExt(Args->Document, L".mmp")) LoadProject(Args->Document);
    return STATUS_SUCCESS;
}
