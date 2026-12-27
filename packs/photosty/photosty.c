/*
 * photosty.c - Apex Photo Story (on the ApexOS 2003 Multimedia CD): your pictures as a story, a step at a
 * time - the way Photo Story did it. Import and arrange the pictures (rotate the ones on their side); put
 * words on them and choose an effect; set each picture's motion (where the camera starts and where it
 * ends, drawn on the picture - or let Photo Story choose a gentle pan and zoom) and how long it stays;
 * choose music - a song of yours, or music Photo Story makes for you in the style and mood you pick;
 * and save the story as a video (AVI) to watch in Media Center or put in Movie Maker.
 * Projects: .APS files. Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

#define FW 320
#define FH 240
#define MAX_PICS 40
typedef struct {
    WCHAR Path[200]; int Rot;           /* quarter turns */
    CHAR Text[60]; int TextPos, Fx;     /* top, middle, bottom; none, black and white, sepia */
    RECT A, B;                          /* the motion: from A to B, in the picture's 320 x 240 frame (x 16) */
    BOOLEAN Custom; int Secs;           /* 0: automatic */
    PSURFACE Pic, Thumb;                /* 640 x 480, made to fill */
} PIC;
static PIC Pics[MAX_PICS];
static int NPics, Sel = -1, StripLeft;
static int Page;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, Big;
static WCHAR PicDir[260], VidDir[260], MusDir[260], ProjPath[260];
static PK_FIELD FText;
/* music */
static int MusicKind;                   /* 0 none, 1 a song, 2 made */
static WCHAR SongPath[200];
static int Genre, Mood, Tempo = 1;
static PCSTR const GenreName[5] = { "Ambient", "Classical", "Jazz", "Pop", "Country" };
static PCSTR const MoodName[4] = { "Calm", "Happy", "Dreamy", "Bold" };
static PSHORT Music; static ULONG MusicFrames; static volatile BOOLEAN MusicBusy;
static LONG Snd = -1; static ULONG SndAt;
static BOOLEAN Previewing; static ULONGLONG PrevStart;
static PSURFACE Mon, SA, SB;
enum { P_WELCOME, P_IMPORT, P_TITLE, P_MOTION, P_MUSIC, P_SAVE, P_DONE, P_COUNT };

/* ------------------------------------------------------------ pictures */
static PSURFACE Load(PCWSTR Path, int Rot)      /* 640 x 480, the picture filling it (cropped) */
{
    ApxImageInfo im;
    if (!ShDecodePictureFile(Path, &im)) return NULL;
    LONG w = im.Width, h = im.Height;
    PSURFACE src = GdiCreateSurface(Rot & 1 ? h : w, Rot & 1 ? w : h), dst = GdiCreateSurface(640, 480);
    if (!src || !dst) { if (src) GdiFreeSurface(src); if (dst) GdiFreeSurface(dst); ShFreePicture(&im); return NULL; }
    for (LONG y = 0; y < h; y++) for (LONG x = 0; x < w; x++) {
        ULONG p = im.Pixels[y * w + x] | 0xFF000000;
        LONG X = x, Y = y;
        switch (Rot & 3) { case 1: X = h - 1 - y; Y = x; break; case 2: X = w - 1 - x; Y = h - 1 - y; break; case 3: X = y; Y = w - 1 - x; break; }
        src->Bits[Y * src->Stride + X] = p;
    }
    LONG sw = src->Width, sh = src->Height;
    RECT s = (LONGLONG)sw * 3 > (LONGLONG)sh * 4 ? MakeRect((sw - sh * 4 / 3) / 2, 0, sh * 4 / 3, sh) : MakeRect(0, (sh - sw * 3 / 4) / 2, sw, sw * 3 / 4);
    GdiStretchSurface(dst, MakeRect(0, 0, 640, 480), src, s, 0);
    GdiFreeSurface(src);
    ShFreePicture(&im);
    return dst;
}
static VOID Thumbify(PIC *p)
{
    if (p->Thumb) GdiFreeSurface(p->Thumb);
    p->Thumb = GdiCreateSurface(80, 60);
    if (p->Thumb && p->Pic) GdiStretchSurface(p->Thumb, MakeRect(0, 0, 80, 60), p->Pic, MakeRect(0, 0, 640, 480), 0);
}
static VOID AutoMotion(PIC *p, int i)
{
    /* a gentle zoom in or out, drifting a little; in 640 x 480 picture units */
    RECT full = MakeRect(0, 0, 640, 480), in = MakeRect(64 + (LONG)PkRand(48) - 24, 48 + (LONG)PkRand(36) - 18, 512, 384);
    if (i & 1) { p->A = full; p->B = in; } else { p->A = in; p->B = full; }
}
static BOOLEAN AddPic(PCWSTR Path)
{
    if (NPics >= MAX_PICS || !ShIsPictureFileName(Path)) return FALSE;
    PIC *p = &Pics[NPics];
    memset(p, 0, sizeof(*p));
    wcsncpy(p->Path, Path, 199);
    p->Pic = Load(Path, 0);
    if (!p->Pic) return FALSE;
    Thumbify(p);
    AutoMotion(p, NPics);
    NPics++;
    return TRUE;
}
static VOID FreePic(PIC *p) { if (p->Pic) GdiFreeSurface(p->Pic); if (p->Thumb) GdiFreeSurface(p->Thumb); p->Pic = p->Thumb = NULL; }
static LONG PicMs(int i) { return Pics[i].Secs ? Pics[i].Secs * 1000 : 5000 + (LONG)strlen(Pics[i].Text) * 60; }
static LONG StoryMs(VOID) { LONG t = 0; for (int i = 0; i < NPics; i++) t += PicMs(i); return t; }

/* ------------------------------------------------------------ drawing a moment of the story */
static VOID PicFrame(PSURFACE Dst, int i, LONG Local)
{
    PIC *p = &Pics[i];
    LONG d = PicMs(i), t = CLAMP(Local, 0L, d) * 1024 / MAX(d, 1L);
    /* ease in and out */
    t = t < 512 ? t * t / 512 : 1024 - (1024 - t) * (1024 - t) / 512;
    RECT r = MakeRect(p->A.left + (p->B.left - p->A.left) * t / 1024, p->A.top + (p->B.top - p->A.top) * t / 1024,
                      (p->A.right - p->A.left) + ((p->B.right - p->B.left) - (p->A.right - p->A.left)) * t / 1024,
                      (p->A.bottom - p->A.top) + ((p->B.bottom - p->B.top) - (p->A.bottom - p->A.top)) * t / 1024);
    GdiStretchSurface(Dst, MakeRect(0, 0, FW, FH), p->Pic, r, 0);
    if (p->Fx) for (LONG y = 0; y < FH; y++) { PULONG row = Dst->Bits + y * Dst->Stride; for (LONG x = 0; x < FW; x++) { ULONG q = row[x]; LONG l = (GetR(q) * 30 + GetG(q) * 59 + GetB(q) * 11) / 100; row[x] = p->Fx == 1 ? RGB(l, l, l) : RGB(MIN(255L, l * 110 / 100 + 20), l * 92 / 100 + 6, l * 70 / 100); } }
    if (p->Text[0]) {
        LONG tw = FontMeasure(Apxw.FontUiBold, p->Text), y = p->TextPos == 0 ? 30 : p->TextPos == 1 ? FH / 2 + 6 : FH - 16;
        if (tw > FW - 20) { /* (long: smaller) */ }
        FontDraw(Dst, Apxw.FontUiBold, (FW - tw) / 2 + 1, y + 1, p->Text, RGB(0, 0, 0));
        FontDraw(Dst, Apxw.FontUiBold, (FW - tw) / 2, y, p->Text, RGB(255, 255, 255));
    }
}
#define XFADE 800
static VOID Render(PSURFACE Dst, LONG T, PSURFACE A, PSURFACE B)
{
    GdiSetClip(Dst, NULL);
    if (!NPics) { GdiFillRect(Dst, MakeRect(0, 0, FW, FH), 0xFF000000); return; }
    int i = 0; LONG start = 0;
    while (i < NPics - 1 && T >= start + PicMs(i)) { start += PicMs(i); i++; }
    LONG local = T - start;
    if (i == 0 || local >= XFADE) { PicFrame(Dst, i, local); return; }
    PicFrame(A, i - 1, PicMs(i - 1) + local);
    PicFrame(B, i, local);
    GdiCrossfade(Dst, A, B, (ULONG)(local * 256 / XFADE));
}

/* ------------------------------------------------------------ music: a song, or music made here */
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
#define MUSIC_MAX (22050 * 600)
static LONG Note(int Semi) { static const USHORT f[12] = { 26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388 }; int o = Semi / 12, k = Semi % 12; if (k < 0) { k += 12; o--; } LONG v = f[k]; while (o > 0) { v *= 2; o--; } while (o < 0) { v /= 2; o++; } return v; }   /* Hz x 100 */
static VOID MakeMusic(PSHORT Out, ULONG Frames)
{
    /* chords and a melody, in the style and mood chosen; all in whole numbers */
    static const int prog[4][4] = { { 0, 5, 7, 5 }, { 0, 9, 5, 7 }, { 0, 7, 9, 5 }, { 0, 4, 5, 7 } };
    static const int major[7] = { 0, 2, 4, 5, 7, 9, 11 }, minor_[7] = { 0, 2, 3, 5, 7, 8, 10 };
    const int *scale = Mood == 2 || Mood == 3 ? minor_ : major;
    ULONG bpm = (Genre == 0 ? 70 : Genre == 1 ? 84 : Genre == 2 ? 100 : Genre == 3 ? 116 : 104) * (Tempo == 0 ? 80 : Tempo == 1 ? 100 : 125) / 100;
    ULONG beat = 22050 * 60 / bpm, bar = beat * 4;
    ULONG seed = (ULONG)(Genre * 7 + Mood * 13 + 5);
    int root = Genre == 1 ? 0 : Genre == 2 ? 5 : Genre == 4 ? 7 : 2;
    int melody[64];
    for (int i = 0; i < 64; i++) { seed = seed * 1103515245 + 12345; melody[i] = (seed >> 16) % 7; if ((seed >> 8) % 5 == 0) melody[i] = -1; }
    ULONG ph[8] = { 0 };
    for (ULONG n = 0; n < Frames; n++) {
        ULONG b = n / bar, inBar = n % bar, bt = inBar / beat, inBeat = inBar % beat;
        int ch = prog[Mood][b % 4];
        LONG v = 0;
        /* the pad: the chord's three notes */
        for (int k = 0; k < 3; k++) {
            int deg = (k * 2) % 7, semi = root + ch + scale[deg] - scale[0] + 12 * 0;
            LONG f = Note(semi + (Genre == 0 ? 0 : 0));
            ph[k] += (ULONG)(f * 1024 / 22050);        /* 1024 a turn, at 22050 Hz: f/100 * 1024 / 22050 */
            LONG env = Genre == 0 ? 900 : inBar < 2000 ? (LONG)inBar * 900 / 2000 : 900 - (LONG)MIN(inBar, bar) * 400 / (LONG)bar;
            v += GdiSin((LONG)((ph[k] / 100) & 1023)) * env / 4096;
        }
        /* the bass, on the beat */
        if (Genre) { LONG f = Note(root + ch - 24); ph[3] += (ULONG)(f * 1024 / 22050); LONG env = 2600 - (LONG)MIN(inBeat, beat) * 2600 / (LONG)beat; v += (GdiSin((LONG)((ph[3] / 100) & 1023)) > 0 ? env : -env) / 3; }
        /* the melody: a note each half beat */
        ULONG half = beat / 2, mi = (n / half) % 64, inHalf = n % half;
        if (melody[mi] >= 0 && Mood != 0) {
            int semi = root + 12 + scale[(melody[mi] + ch / 2) % 7];
            LONG f = Note(semi); ph[4] += (ULONG)(f * 1024 / 22050);
            LONG env = 2200 - (LONG)inHalf * 2200 / (LONG)half;
            LONG s = GdiSin((LONG)((ph[4] / 100) & 1023));
            if (Genre == 2 || Genre == 4) s = s * 3 / 4 + GdiSin((LONG)((ph[4] / 50) & 1023)) / 4;
            v += s * env / 4096;
        }
        /* a soft beat */
        if (Genre >= 2 && inBeat < 600) { seed = seed * 1103515245 + 12345; LONG nz = (LONG)((seed >> 16) & 2047) - 1024; v += nz * (600 - (LONG)inBeat) / 600 * (bt & 1 ? 3 : 1) / 2; }
        /* the end: fade over two seconds */
        LONG fade = Frames - n < 44100 ? (LONG)(Frames - n) * 256 / 44100 : 256;
        v = v * 7 * fade / 256;
        v = CLAMP(v, -30000L, 30000L);
        Out[n * 2] = (SHORT)v; Out[n * 2 + 1] = (SHORT)v;
    }
}
static VOID MusicThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    ULONG want = (ULONG)MIN((ULONGLONG)StoryMs() * 22050 / 1000 + 22050, (ULONGLONG)MUSIC_MAX);
    PSHORT out = ExAllocatePoolWithTag(NonPagedPool, want * 4 + 16, 'sPpA');
    ULONG n = 0;
    if (out && MusicKind == 2) { MakeMusic(out, want); n = want; }
    else if (out && MusicKind == 1) {
        PVOID data; ULONG size;
        if (NT_SUCCESS(IoReadWholeFile(SongPath, &data, &size))) {
            WAVINFO w;
            if (ParseWav(data, size, &w)) {
                ULONG bpf = w.Ch * w.Bits / 8, frames = w.Size / bpf;
                for (; n < want; n++) { ULONG i = (ULONG)((ULONGLONG)n * w.Rate / 22050); if (i >= frames) break; PUCHAR p = w.Data + i * bpf; SHORT l = w.Bits == 16 ? *(PSHORT)p : (SHORT)((p[0] - 128) << 8); SHORT r = w.Ch == 2 ? (w.Bits == 16 ? *(PSHORT)(p + 2) : (SHORT)((p[1] - 128) << 8)) : l; out[n * 2] = l; out[n * 2 + 1] = r; }
            } else {
                int r, c, total;
                ApxMp3 *m = ApxMp3Open(data, (int)size, &r, &c, &total);
                if (m) {
                    static SHORT buf[1152 * 2]; ULONGLONG in = 0; int k;
                    while ((k = ApxMp3Decode(m, buf, 1152)) > 0 && n < want)
                        for (int i = 0; i < k; i++, in++) while (n < want && (ULONGLONG)n * (ULONG)r / 22050 <= in) { out[n * 2] = c == 2 ? buf[i * 2] : buf[i]; out[n * 2 + 1] = c == 2 ? buf[i * 2 + 1] : buf[i]; n++; }
                    ApxMp3Close(m);
                }
            }
            ExFreePool(data);
        }
    }
    if (Music) ExFreePool(Music);
    Music = n ? out : NULL; MusicFrames = n;
    if (!n && out) ExFreePool(out);
    MusicBusy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
static VOID PrepareMusic(VOID)
{
    if (MusicBusy) return;
    if (!MusicKind) { if (Music) ExFreePool(Music); Music = NULL; MusicFrames = 0; return; }
    MusicBusy = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, MusicThread, NULL, 8, "PhotoStoryMusic"))) MusicBusy = FALSE;
}
static VOID StopPreview(VOID) { Previewing = FALSE; if (Snd >= 0) { AudStreamClose(Snd); Snd = -1; } }
static VOID StartPreview(VOID)
{
    StopPreview();
    if (!NPics) return;
    Previewing = TRUE; PrevStart = KeQueryTickCount();
    if (Music && AudStreamOutputRate()) { Snd = AudStreamOpen(22050, 2); SndAt = 0; }
}

/* ------------------------------------------------------------ saving the story: an AVI */
typedef struct { PUCHAR B; ULONG N, Cap; } BYTES;
static BOOLEAN Need(BYTES *b, ULONG More)
{
    if (b->N + More <= b->Cap) return TRUE;
    ULONG cap = MAX(b->Cap * 2, b->N + More + 4096);
    PUCHAR n = ExAllocatePoolWithTag(NonPagedPool, cap, 'sPpA');
    if (!n) return FALSE;
    if (b->B) { memcpy(n, b->B, b->N); ExFreePool(b->B); }
    b->B = n; b->Cap = cap;
    return TRUE;
}
static VOID P32(BYTES *b, ULONG v) { if (Need(b, 4)) { memcpy(b->B + b->N, &v, 4); b->N += 4; } }
static VOID P16(BYTES *b, USHORT v) { if (Need(b, 2)) { memcpy(b->B + b->N, &v, 2); b->N += 2; } }
static VOID P4(BYTES *b, PCSTR s) { if (Need(b, 4)) { memcpy(b->B + b->N, s, 4); b->N += 4; } }
static VOID Set32(BYTES *b, ULONG At, ULONG v) { memcpy(b->B + At, &v, 4); }
static struct { WCHAR Path[260]; ULONG Fps, Total; volatile ULONG Done; volatile BOOLEAN Running, Cancel, Finished, Failed; } Ex;
static VOID Headers(BYTES *h, ULONG Frames, ULONG Samples, ULONG MoviBytes, ULONG IdxBytes, ULONG MaxChunk)
{
    h->N = 0;
    P4(h, "RIFF"); ULONG riffLen = h->N; P32(h, 0); P4(h, "AVI ");
    P4(h, "LIST"); ULONG hdrlLen = h->N; P32(h, 0); P4(h, "hdrl");
    P4(h, "avih"); P32(h, 56); P32(h, 1000000 / Ex.Fps); P32(h, MaxChunk * Ex.Fps + 88200); P32(h, 0); P32(h, 0x10 | 0x100);
    P32(h, Frames); P32(h, 0); P32(h, 2); P32(h, MaxChunk + 8); P32(h, FW); P32(h, FH); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    P4(h, "LIST"); ULONG v = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56); P4(h, "vids"); P4(h, "MJPG"); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, Ex.Fps); P32(h, 0); P32(h, Frames); P32(h, MaxChunk); P32(h, 0xFFFFFFFF); P32(h, 0); P16(h, 0); P16(h, 0); P16(h, FW); P16(h, FH);
    P4(h, "strf"); P32(h, 40); P32(h, 40); P32(h, FW); P32(h, FH); P16(h, 1); P16(h, 24); P4(h, "MJPG"); P32(h, FW * FH * 3); P32(h, 0); P32(h, 0); P32(h, 0); P32(h, 0);
    Set32(h, v, h->N - v - 4);
    P4(h, "LIST"); ULONG a = h->N; P32(h, 0); P4(h, "strl");
    P4(h, "strh"); P32(h, 56); P4(h, "auds"); P32(h, 0); P32(h, 0); P16(h, 0); P16(h, 0); P32(h, 0);
    P32(h, 1); P32(h, 22050); P32(h, 0); P32(h, Samples); P32(h, 22050 / Ex.Fps * 4 + 16); P32(h, 0xFFFFFFFF); P32(h, 4); P16(h, 0); P16(h, 0); P16(h, 0); P16(h, 0);
    P4(h, "strf"); P32(h, 18); P16(h, 1); P16(h, 2); P32(h, 22050); P32(h, 88200); P16(h, 4); P16(h, 16); P16(h, 0);
    Set32(h, a, h->N - a - 4);
    Set32(h, hdrlLen, h->N - hdrlLen - 4);
    ULONG pad = 2048 - 12 - h->N - 8;
    P4(h, "JUNK"); P32(h, pad);
    if (Need(h, pad)) { memset(h->B + h->N, 0, pad); h->N += pad; }
    P4(h, "LIST"); P32(h, MoviBytes + 4); P4(h, "movi");
    Set32(h, riffLen, 2048 + MoviBytes + 8 + IdxBytes - 8);
}
static NTSTATUS Put(HANDLE f, PVOID d, ULONG n, PLARGE_INTEGER At) { ULONG put = 0; NTSTATUS st = ZwWriteFile(f, d, n, At, &put); if (NT_SUCCESS(st) && put != n) st = STATUS_DISK_FULL; At->QuadPart += n; return st; }
static VOID ExportThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    BYTES hdr = { 0 }, idx = { 0 };
    PSURFACE s = GdiCreateSurface(FW, FH), a = GdiCreateSurface(FW, FH), b = GdiCreateSurface(FW, FH);
    PSHORT pcm = ExAllocatePoolWithTag(NonPagedPool, 22050 / 5 * 4 + 64, 'sPpA');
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
        Render(s, (LONG)((ULONGLONG)k * 1000 / Ex.Fps), a, b);
        int len = 0;
        unsigned char *jpg = ApxEncodeJpg((unsigned int *)s->Bits, FW, FH, 82, &len);
        if (!jpg) { st = STATUS_NO_MEMORY; break; }
        UCHAR head[8] = { '0', '0', 'd', 'c' }; *(PULONG)(head + 4) = (ULONG)len;
        P4(&idx, "00dc"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, (ULONG)len);
        st = Put(f, head, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, jpg, (ULONG)len, &at);
        static UCHAR zero[2];
        if (NT_SUCCESS(st) && (len & 1)) st = Put(f, zero, 1, &at);
        movi += 8 + (((ULONG)len + 1) & ~1u); maxChunk = MAX(maxChunk, (ULONG)len);
        ShCodecFree(jpg);
        ULONG s0 = (ULONG)((ULONGLONG)k * 22050 / Ex.Fps), s1 = (ULONG)((ULONGLONG)(k + 1) * 22050 / Ex.Fps), n = s1 - s0;
        for (ULONG i = 0; i < n; i++) { ULONG m = s0 + i; pcm[i * 2] = Music && m < MusicFrames ? Music[m * 2] : 0; pcm[i * 2 + 1] = Music && m < MusicFrames ? Music[m * 2 + 1] : 0; }
        UCHAR ah[8] = { '0', '1', 'w', 'b' }; *(PULONG)(ah + 4) = n * 4;
        P4(&idx, "01wb"); P32(&idx, 0x10); P32(&idx, movi); P32(&idx, n * 4);
        if (NT_SUCCESS(st)) st = Put(f, ah, 8, &at);
        if (NT_SUCCESS(st)) st = Put(f, pcm, n * 4, &at);
        movi += 8 + n * 4; samples += n;
        Ex.Done = k + 1;
    }
    if (NT_SUCCESS(st) && !Ex.Cancel) {
        UCHAR ih[8] = { 'i', 'd', 'x', '1' }; *(PULONG)(ih + 4) = idx.N;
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
static PK_FIELD FName;
static VOID StartSave(VOID)
{
    WCHAR n[100]; PkA2W(n, 90, FName.E.Text[0] ? FName.E.Text : "My Story");
    for (PWCHAR p = n; *p; p++) if (wcschr(L"\\/:*?\"<>|", *p)) *p = L'_';
    PkMakeFolders(VidDir);
    _snwprintf(Ex.Path, ARRAYSIZE(Ex.Path), L"%s\\%s.avi", VidDir, n);
    Ex.Fps = 12; Ex.Total = (ULONG)((ULONGLONG)StoryMs() * Ex.Fps / 1000); Ex.Done = 0;
    Ex.Cancel = Ex.Finished = Ex.Failed = FALSE; Ex.Running = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, ExportThread, NULL, 8, "PhotoStorySave"))) { Ex.Running = FALSE; Ex.Failed = TRUE; }
}

/* ------------------------------------------------------------ projects */
static BOOLEAN SaveProject(PCWSTR Path)
{
    ULONG cap = 4000 + NPics * 500, n = 0;
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, cap, 'sPpA');
    if (!o) return FALSE;
    CHAR a[260];
    PkW2A(a, sizeof(a), SongPath);
    n += (ULONG)_snprintf(o, cap, "; Apex Photo Story project\r\nMusic=%d|%s|%d|%d|%d\r\nName=%s\r\n", MusicKind, a, Genre, Mood, Tempo, FName.E.Text);
    for (int i = 0; i < NPics; i++) {
        PIC *p = &Pics[i]; PkW2A(a, sizeof(a), p->Path);
        n += (ULONG)_snprintf(o + n, cap - n, "Pic=%s|%d|%s|%d|%d|%ld,%ld,%ld,%ld|%ld,%ld,%ld,%ld|%d|%d\r\n", a, p->Rot, p->Text, p->TextPos, p->Fx,
                              p->A.left, p->A.top, p->A.right, p->A.bottom, p->B.left, p->B.top, p->B.right, p->B.bottom, p->Custom, p->Secs);
    }
    NTSTATUS st = IoWriteWholeFile(Path, o, n);
    ExFreePool(o);
    if (NT_SUCCESS(st)) wcscpy(ProjPath, Path);
    return NT_SUCCESS(st);
}
static LONG Num(PCSTR *p) { LONG v = 0, neg = **p == '-'; if (neg) (*p)++; while (**p >= '0' && **p <= '9') v = v * 10 + (*(*p)++ - '0'); if (**p == ',') (*p)++; return neg ? -v : v; }
static BOOLEAN LoadProject(PCWSTR Path)
{
    PCHAR t = PkReadText(Path, NULL);
    if (!t) return FALSE;
    for (int i = 0; i < NPics; i++) FreePic(&Pics[i]);
    NPics = 0;
    for (PCHAR l = t; *l; ) {
        PCHAR e = l; while (*e && *e != '\n') e++;
        BOOLEAN end = !*e; *e = 0;
        PCHAR r = strchr(l, '\r'); if (r) *r = 0;
        PCHAR f[12] = { 0 }; int nf = 0;
        PCHAR v = strchr(l, '='), p = v ? v + 1 : NULL;
        while (p && nf < 12) { f[nf++] = p; PCHAR b = strchr(p, '|'); if (b) { *b = 0; p = b + 1; } else p = NULL; }
        if (!strncmp(l, "Music=", 6) && nf >= 5) { MusicKind = f[0][0] - '0'; PkA2W(SongPath, 200, f[1]); Genre = CLAMP(f[2][0] - '0', 0, 4); Mood = CLAMP(f[3][0] - '0', 0, 3); Tempo = CLAMP(f[4][0] - '0', 0, 2); }
        else if (!strncmp(l, "Name=", 5) && nf) ShEditSet(&FName.E, f[0], FALSE);
        else if (!strncmp(l, "Pic=", 4) && nf >= 9 && NPics < MAX_PICS) {
            WCHAR w[200]; PkA2W(w, 200, f[0]);
            PIC *q = &Pics[NPics]; memset(q, 0, sizeof(*q)); wcscpy(q->Path, w);
            q->Rot = f[1][0] - '0'; strncpy(q->Text, f[2], 59); q->TextPos = f[3][0] - '0'; q->Fx = f[4][0] - '0';
            PCSTR s2 = f[5]; q->A.left = Num(&s2); q->A.top = Num(&s2); q->A.right = Num(&s2); q->A.bottom = Num(&s2);
            s2 = f[6]; q->B.left = Num(&s2); q->B.top = Num(&s2); q->B.right = Num(&s2); q->B.bottom = Num(&s2);
            q->Custom = f[7][0] == '1'; s2 = f[8]; q->Secs = (int)Num(&s2);
            q->Pic = Load(w, q->Rot);
            if (q->Pic) { Thumbify(q); NPics++; }
        }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
    wcscpy(ProjPath, Path);
    Page = P_IMPORT; Sel = NPics ? 0 : -1;
    return TRUE;
}

/* ------------------------------------------------------------ the wizard */
static PCSTR const PageTitle[P_COUNT] = { "", "Import and arrange your pictures", "Add a title to your pictures", "Customize motion",
                                          "Add background music", "Save your story", "" };
static PCSTR const PageSub[P_COUNT] = { "", "Choose the pictures for your story, and put them in order.", "Put words on any picture, and choose an effect.",
    "Show where the camera starts (green) and ends (red) on each picture, and how long it stays.", "Choose a song, or let Photo Story make music for you.", "Name your story: it's saved as a video in My Videos.", "" };
enum { EL_BACK = 20, EL_NEXT, EL_CANCEL, EL_STRIP, EL_IMPORT, EL_REMOVE, EL_LEFT, EL_RIGHT, EL_ROTL, EL_ROTR, EL_TEXT, EL_POS = 40, EL_FX = 45, EL_AUTO = 50,
       EL_SECS = 51, EL_RECTA = 60, EL_RECTB, EL_PREVIEW, EL_MKIND = 70, EL_SONG, EL_GENRE = 80, EL_MOOD = 90, EL_TEMPO = 95, EL_NAME, EL_VIEW, EL_NEWPROJ, EL_OPENPROJ, EL_SAVEPROJ };
static RECT StripR(RECT c) { return MakeRect(c.left + 10, c.bottom - 150, c.right - c.left - 20, 94); }
static RECT ThumbR(RECT c, int i) { RECT s = StripR(c); return MakeRect(s.left + 10 + i * 96 - StripLeft, s.top + 12, 84, 64); }
static RECT PicR(RECT c) { return MakeRect(c.left + 20, c.top + 76, 320, 240); }
static LONG Head(PSURFACE s, RECT c)
{
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 58), PK_WHITE);
    FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, PageTitle[Page], PK_BLACK);
    FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, PageSub[Page], PK_BLACK);
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.right - 56, c.top + 5, 48, 48), 255);
    GdiFillRect(s, MakeRect(c.left, c.top + 58, c.right - c.left, 1), PK_SHADOW);
    return c.top + 76;
}
static VOID Strip(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT st = StripR(c), keep = s->Clip, cl;
    Cl99Sunken(s, st, RGB(40, 44, 56));
    IntersectRect(&cl, &st, &keep); GdiSetClip(s, &cl);
    for (int i = 0; i < NPics; i++) {
        RECT r = ThumbR(c, i);
        if (i == Sel) GdiFillRect(s, InflateRectR(r, 3), RGB(255, 210, 60));
        if (Pics[i].Thumb) { RECT tc; IntersectRect(&tc, &r, &cl); GdiSetClip(s, &tc); GdiBlit(s, r.left + 2, r.top + 2, Pics[i].Thumb); GdiSetClip(s, &cl); }
        CHAR n[8]; _snprintf(n, sizeof(n), "%d", i + 1);
        FontDraw(s, Apxw.FontSmall, r.left + 2, r.bottom + 12, n, PK_WHITE);
    }
    if (!NPics) PkCentered(s, Apxw.FontUi, st, "Click Import Pictures to begin.", RGB(200, 206, 220));
    GdiSetClip(s, &keep);
    UNREFERENCED_PARAMETER(w);
}
static RECT ScaleRect(RECT r, RECT p) { return MakeRect(p.left + r.left / 2, p.top + r.top / 2, (r.right - r.left) / 2, (r.bottom - r.top) / 2); }   /* 640 x 480 -> the 320 x 240 view */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    if (Page == P_WELCOME || Page == P_DONE) {
        GdiGradientRect(s, MakeRect(c.left, c.top, 180, c.bottom - c.top - 48), RGB(250, 170, 60), RGB(200, 70, 30));
        if (Big) GdiDrawImageScaled(s, Big, MakeRect(c.left + 42, c.top + 40, 96, 96), 255);
        GdiFillRect(s, MakeRect(c.left + 180, c.top, c.right - c.left - 180, c.bottom - c.top - 48), PK_WHITE);
        LONG x = c.left + 200;
        if (Page == P_WELCOME) {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 50, "Welcome to Apex Photo Story", PK_BLACK);
            PkWrap(s, Apxw.FontUi, x, c.top + 74, c.right - x - 20, "Photo Story turns your pictures into a video story, with words, motion and music: to watch on the computer, or to send to family and friends.\n\nWhat would you like to do?", PK_BLACK);
            PkButton(w, s, MakeRect(x, c.top + 180, 220, 28), EL_NEWPROJ, "Begin a new story", TRUE, TRUE);
            PkButton(w, s, MakeRect(x, c.top + 216, 220, 28), EL_OPENPROJ, "Edit a project...", FALSE, TRUE);
        } else {
            FontDraw(s, Apxw.FontDisplay, x, c.top + 50, Ex.Finished ? "Your story is saved" : Ex.Running ? "Saving your story..." : "The story wasn't saved", PK_BLACK);
            if (Ex.Running) { PkProgress(s, MakeRect(x, c.top + 80, c.right - x - 30, 18), Ex.Done, MAX(Ex.Total, 1u)); CHAR t[60]; _snprintf(t, sizeof(t), "Frame %u of %u", Ex.Done, Ex.Total); Cl99TextDim(s, x, c.top + 116, t); }
            else if (Ex.Finished) { CHAR d[260], m[320]; PkW2A(d, sizeof(d), Ex.Path); _snprintf(m, sizeof(m), "Your story was saved as:\n\n%s", d); PkWrap(s, Apxw.FontUi, x, c.top + 74, c.right - x - 20, m, PK_BLACK);
                                PkButton(w, s, MakeRect(x, c.top + 170, 180, 28), EL_VIEW, "View your story", TRUE, TRUE); PkButton(w, s, MakeRect(x, c.top + 206, 180, 28), EL_SAVEPROJ, "Save the project...", FALSE, TRUE); }
            else PkWrap(s, Apxw.FontUi, x, c.top + 74, c.right - x - 20, "Check there's room on the disk, then click Back and try again.", PK_BLACK);
        }
    } else {
        Head(s, c);
        RECT pr = PicR(c);
        if (Page != P_MUSIC && Page != P_SAVE) {
            Cl99Sunken(s, InflateRectR(pr, 2), PK_BLACK);
            if (Sel >= 0 && Sel < NPics) {
                if (Page == P_MOTION && Previewing) { Render(Mon, (LONG)(KeQueryTickCount() - PrevStart) + 0, SA, SB); GdiBlit(s, pr.left, pr.top, Mon); }
                else if (Page == P_TITLE) { RECT keep = s->Clip, cl; IntersectRect(&cl, &pr, &keep); GdiSetClip(s, &cl); PicFrame(Mon, Sel, PicMs(Sel) / 2); GdiBlit(s, pr.left, pr.top, Mon); GdiSetClip(s, &keep); }
                else GdiStretchSurface(s, pr, Pics[Sel].Pic, MakeRect(0, 0, 640, 480), 0);
                if (Page == P_MOTION && !Previewing) {
                    RECT a = ScaleRect(Pics[Sel].A, pr), b = ScaleRect(Pics[Sel].B, pr);
                    for (int k = 0; k < 2; k++) { GdiRoundFrame(s, InflateRectR(a, -k), 0, RGB(40, 230, 60)); GdiRoundFrame(s, InflateRectR(b, -k), 0, RGB(240, 50, 50)); }
                    FontDraw(s, Apxw.FontSmall, a.left + 4, a.top + 12, "Start", RGB(40, 230, 60)); FontDraw(s, Apxw.FontSmall, b.left + 4, b.bottom - 4, "End", RGB(240, 50, 50));
                }
            }
        }
        LONG x = pr.right + 20, y = pr.top;
        if (Page == P_IMPORT) {
            PCSTR bt[6] = { "Import Pictures...", "Remove", "Move Left", "Move Right", "Rotate Left", "Rotate Right" };
            for (int i = 0; i < 6; i++) PkButton(w, s, MakeRect(x, y + i * 32, 150, 26), EL_IMPORT + i, bt[i], FALSE, i == 0 || Sel >= 0);
            CHAR m[80]; _snprintf(m, sizeof(m), "%d pictures (up to %d).", NPics, MAX_PICS);
            Cl99TextDim(s, x, y + 210, m);
        } else if (Page == P_TITLE && Sel >= 0) {
            PkLabel(s, x, y, "Words on this picture:");
            FText.R = MakeRect(x, y + 18, c.right - x - 20, 22); PkField(s, &FText, TRUE);
            PkLabel(s, x, y + 54, "Where:");
            PCSTR pos[3] = { "Top", "Middle", "Bottom" };
            for (int i = 0; i < 3; i++) PkRadio(s, x + 10, y + 74 + i * 22, pos[i], Pics[Sel].TextPos == i, TRUE);
            PkLabel(s, x, y + 144, "Effect:");
            PCSTR fx[3] = { "None", "Black and white", "Sepia" };
            for (int i = 0; i < 3; i++) PkRadio(s, x + 10, y + 164 + i * 22, fx[i], Pics[Sel].Fx == i, TRUE);
        } else if (Page == P_MOTION && Sel >= 0) {
            PkCheck(s, x, y, "Let Photo Story choose the motion", !Pics[Sel].Custom, TRUE);
            PkWrap(s, Apxw.FontUi, x, y + 26, c.right - x - 20, Pics[Sel].Custom ? "Drag the green (start) or red (end) box to move it; drag near its bottom right corner to change its size." : "A gentle zoom and pan. Clear the box to draw your own.", RGB(80, 80, 80));
            PkLabel(s, x, y + 100, "Time on screen:");
            PCSTR secs[5] = { "Automatic", "3 s", "5 s", "7 s", "10 s" }; static const int sv[5] = { 0, 3, 5, 7, 10 };
            for (int i = 0; i < 5; i++) PkRadio(s, x + 10, y + 120 + i * 20, secs[i], Pics[Sel].Secs == sv[i], TRUE);
            PkButton(w, s, MakeRect(x, y + 226, 150, 26), EL_PREVIEW, Previewing ? "Stop" : "Preview the Story", FALSE, NPics > 0);
        } else if (Page == P_MUSIC) {
            LONG y0 = c.top + 80;
            PCSTR mk[3] = { "No music", "A song of mine (WAV or MP3):", "Music made by Photo Story:" };
            for (int i = 0; i < 3; i++) PkRadio(s, c.left + 30, y0 + i * 70, mk[i], MusicKind == i, TRUE);
            CHAR sp[260]; PkW2A(sp, sizeof(sp), SongPath[0] ? ShLeafName(SongPath) : L"(none chosen)");
            Cl99Sunken(s, MakeRect(c.left + 50, y0 + 92, 300, 22), PK_WHITE); FontDrawFit(s, Apxw.FontUi, c.left + 54, y0 + 108, sp, PK_BLACK, 292);
            PkButton(w, s, MakeRect(c.left + 360, y0 + 91, 90, 24), EL_SONG, "Select...", FALSE, TRUE);
            y0 += 160;
            PkLabel(s, c.left + 50, y0, "Style:"); for (int i = 0; i < 5; i++) PkRadio(s, c.left + 110 + i * 92, y0, GenreName[i], Genre == i, MusicKind == 2);
            PkLabel(s, c.left + 50, y0 + 26, "Mood:"); for (int i = 0; i < 4; i++) PkRadio(s, c.left + 110 + i * 92, y0 + 26, MoodName[i], Mood == i, MusicKind == 2);
            PkLabel(s, c.left + 50, y0 + 52, "Tempo:"); PCSTR tp[3] = { "Slow", "Medium", "Fast" }; for (int i = 0; i < 3; i++) PkRadio(s, c.left + 110 + i * 92, y0 + 52, tp[i], Tempo == i, MusicKind == 2);
            PkButton(w, s, MakeRect(c.left + 50, y0 + 90, 160, 26), EL_PREVIEW, Previewing ? "Stop" : MusicBusy ? "Getting it ready..." : "Play the Story", FALSE, NPics > 0 && !MusicBusy);
            if (Previewing) { RECT m = MakeRect(c.right - 180, c.top + 80, 160, 120); Render(Mon, (LONG)(KeQueryTickCount() - PrevStart), SA, SB); GdiStretchSurface(s, m, Mon, MakeRect(0, 0, FW, FH), 0); }
        } else if (Page == P_SAVE) {
            LONG y0 = c.top + 90;
            PkLabel(s, c.left + 30, y0 + 4, "Story name:");
            FName.R = MakeRect(c.left + 130, y0, 300, 22); PkField(s, &FName, TRUE);
            CHAR m[200], d[260]; PkW2A(d, sizeof(d), VidDir);
            LONG ms = StoryMs();
            _snprintf(m, sizeof(m), "It will be saved in %s, as a video 320 x 240, %ld:%02ld long (%d pictures).", d, ms / 60000, ms / 1000 % 60, NPics);
            PkWrap(s, Apxw.FontUi, c.left + 30, y0 + 40, c.right - c.left - 60, m, PK_BLACK);
            PkButton(w, s, MakeRect(c.left + 30, y0 + 100, 160, 26), EL_SAVEPROJ, "Save the Project...", FALSE, NPics > 0);
        }
        if (Page != P_MUSIC && Page != P_SAVE) Strip(w, s, c);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), PK_SHADOW);
    if (Page != P_WELCOME) PkButton(w, s, MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK, "< Back", FALSE, !Ex.Running);
    if (Page != P_WELCOME && Page != P_DONE) PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT, Page == P_SAVE ? "Save" : "Next >", TRUE, NPics > 0 && !MusicBusy);
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, Page == P_DONE && !Ex.Running ? "Exit" : "Cancel", FALSE, TRUE);
}
static RECT *DragRect; static int DragMode; static LONG DragX0, DragY0; static RECT DragStart0;
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    #define HT(rr, id) do { r = (rr); if (PtInRect(&r, x, y)) return (id); } while (0)
    HT(MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK);
    HT(MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT);
    HT(MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL);
    LONG x0 = c.left + 200;
    if (Page == P_WELCOME) { HT(MakeRect(x0, c.top + 180, 220, 28), EL_NEWPROJ); HT(MakeRect(x0, c.top + 216, 220, 28), EL_OPENPROJ); return 0; }
    if (Page == P_DONE) { HT(MakeRect(x0, c.top + 170, 180, 28), EL_VIEW); HT(MakeRect(x0, c.top + 206, 180, 28), EL_SAVEPROJ); return 0; }
    if (Page != P_MUSIC && Page != P_SAVE) HT(StripR(c), EL_STRIP);
    RECT pr = PicR(c);
    LONG px = pr.right + 20, py = pr.top;
    if (Page == P_IMPORT) for (int i = 0; i < 6; i++) HT(MakeRect(px, py + i * 32, 150, 26), EL_IMPORT + i);
    if (Page == P_TITLE) { HT(FText.R, EL_TEXT); for (int i = 0; i < 3; i++) { HT(PkRadio(NULL, px + 10, py + 74 + i * 22, "Middle", 0, 1), EL_POS + i); HT(PkRadio(NULL, px + 10, py + 164 + i * 22, "Black and white", 0, 1), EL_FX + i); } }
    if (Page == P_MOTION) {
        HT(PkCheck(NULL, px, py, "Let Photo Story choose the motion", 0, 1), EL_AUTO);
        for (int i = 0; i < 5; i++) HT(PkRadio(NULL, px + 10, py + 120 + i * 20, "Automatic", 0, 1), EL_SECS + i);
        HT(MakeRect(px, py + 226, 150, 26), EL_PREVIEW);
        if (Sel >= 0 && Pics[Sel].Custom) { HT(ScaleRect(Pics[Sel].A, pr), EL_RECTA); HT(ScaleRect(Pics[Sel].B, pr), EL_RECTB); }
    }
    if (Page == P_MUSIC) {
        LONG y0 = c.top + 80;
        for (int i = 0; i < 3; i++) HT(PkRadio(NULL, c.left + 30, y0 + i * 70, "Music made by Photo Story:", 0, 1), EL_MKIND + i);
        HT(MakeRect(c.left + 360, y0 + 91, 90, 24), EL_SONG);
        y0 += 160;
        for (int i = 0; i < 5; i++) HT(PkRadio(NULL, c.left + 110 + i * 92, y0, GenreName[i], 0, 1), EL_GENRE + i);
        for (int i = 0; i < 4; i++) HT(PkRadio(NULL, c.left + 110 + i * 92, y0 + 26, MoodName[i], 0, 1), EL_MOOD + i);
        for (int i = 0; i < 3; i++) HT(PkRadio(NULL, c.left + 110 + i * 92, y0 + 52, "Medium", 0, 1), EL_TEMPO + i);
        HT(MakeRect(c.left + 50, y0 + 90, 160, 26), EL_PREVIEW);
    }
    if (Page == P_SAVE) { HT(FName.R, EL_NAME); HT(MakeRect(c.left + 30, c.top + 190, 160, 26), EL_SAVEPROJ); }
    #undef HT
    return 0;
}
static VOID Imported(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { if (!AddPic(Path) && NPics < MAX_PICS) PkError(&Win, "Import", "That picture couldn't be opened."); Sel = NPics - 1; ShInvalidateWindow(&Win); } }
static VOID SongChosen(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { wcsncpy(SongPath, Path, 199); MusicKind = 1; ShInvalidateWindow(&Win); } }
static VOID ProjSaved(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !SaveProject(Path)) PkError(&Win, "Save Project", "The project couldn't be saved there."); }
static VOID ProjOpened(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !LoadProject(Path)) PkError(&Win, "Edit a Project", "That project couldn't be opened."); ShInvalidateWindow(&Win); }
static VOID SyncText(VOID) { if (Sel >= 0 && Sel < NPics) strncpy(Pics[Sel].Text, FText.E.Text, 59); }
static VOID SelectPic(int i) { SyncText(); Sel = i; if (Sel >= 0) ShEditSet(&FText.E, Pics[Sel].Text, FALSE); }
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE);
    switch (id) {
    case EL_CANCEL: if (Ex.Running) Ex.Cancel = TRUE; else ShRequestClose(w); return;
    case EL_BACK: StopPreview(); SyncText(); if (Page == P_DONE) Page = P_SAVE; else if (Page > P_IMPORT) Page--; else Page = P_WELCOME; break;
    case EL_NEXT:
        StopPreview(); SyncText();
        if (Page == P_MUSIC) PrepareMusic();
        if (Page == P_SAVE) { if (MusicBusy) return; StartSave(); Page = P_DONE; }
        else if (Page < P_SAVE) Page++;
        break;
    case EL_NEWPROJ: Page = P_IMPORT; break;
    case EL_OPENPROJ: ShFileDialogEx(w, FALSE, "Edit a Project", d, L"", L".aps", "Photo Story projects (.aps)", ProjOpened, NULL); break;
    case EL_SAVEPROJ: ShFileDialogEx(w, TRUE, "Save the Project", d, L"My Story.aps", L".aps", NULL, ProjSaved, NULL); break;
    case EL_VIEW: ShOpenPath(w, Ex.Path); break;
    case EL_STRIP: { int hit = -1; for (int i = 0; i < NPics; i++) { RECT r = ThumbR(c, i); if (PtInRect(&r, x, y)) hit = i; } if (hit >= 0) SelectPic(hit); break; }
    case EL_IMPORT: ShFileDialogEx(w, FALSE, "Import Pictures", PicDir, L"", L".jpg", "Pictures (.jpg, .png, .gif, .bmp)", Imported, NULL); break;
    case EL_IMPORT + 1: if (Sel >= 0) { FreePic(&Pics[Sel]); memmove(&Pics[Sel], &Pics[Sel + 1], (NPics - Sel - 1) * sizeof(PIC)); NPics--; if (Sel >= NPics) Sel = NPics - 1; } break;
    case EL_IMPORT + 2: case EL_IMPORT + 3: { int to = Sel + (id == EL_IMPORT + 2 ? -1 : 1); if (Sel >= 0 && to >= 0 && to < NPics) { PIC t = Pics[Sel]; Pics[Sel] = Pics[to]; Pics[to] = t; Sel = to; } break; }
    case EL_IMPORT + 4: case EL_IMPORT + 5: if (Sel >= 0) { PIC *p = &Pics[Sel]; p->Rot = (p->Rot + (id == EL_IMPORT + 4 ? 3 : 1)) & 3; PSURFACE n = Load(p->Path, p->Rot); if (n) { GdiFreeSurface(p->Pic); p->Pic = n; Thumbify(p); } } break;
    case EL_TEXT: PkFieldClick(&FText, x); break;
    case EL_AUTO: if (Sel >= 0) { Pics[Sel].Custom = !Pics[Sel].Custom; if (!Pics[Sel].Custom) AutoMotion(&Pics[Sel], Sel); } break;
    case EL_PREVIEW: if (Previewing) StopPreview(); else { if (Page == P_MUSIC) { if (Music || !MusicKind) StartPreview(); else PrepareMusic(); } else StartPreview(); } break;
    case EL_SONG: ShFileDialogEx(w, FALSE, "Select Music", MusDir, L"", L".wav", "Songs (.wav, .mp3)", SongChosen, NULL); break;
    case EL_NAME: PkFieldClick(&FName, x); break;
    default:
        if (id >= EL_POS && id < EL_POS + 3 && Sel >= 0) Pics[Sel].TextPos = id - EL_POS;
        if (id >= EL_FX && id < EL_FX + 3 && Sel >= 0) Pics[Sel].Fx = id - EL_FX;
        if (id >= EL_SECS && id < EL_SECS + 5 && Sel >= 0) { static const int sv[5] = { 0, 3, 5, 7, 10 }; Pics[Sel].Secs = sv[id - EL_SECS]; }
        if (id >= EL_MKIND && id < EL_MKIND + 3) { MusicKind = id - EL_MKIND; if (Music) { ExFreePool(Music); Music = NULL; MusicFrames = 0; } }
        if (id >= EL_GENRE && id < EL_GENRE + 5) { Genre = id - EL_GENRE; MusicKind = 2; if (Music) { ExFreePool(Music); Music = NULL; } }
        if (id >= EL_MOOD && id < EL_MOOD + 4) { Mood = id - EL_MOOD; MusicKind = 2; if (Music) { ExFreePool(Music); Music = NULL; } }
        if (id >= EL_TEMPO && id < EL_TEMPO + 3) { Tempo = id - EL_TEMPO; MusicKind = 2; if (Music) { ExFreePool(Music); Music = NULL; } }
        break;
    }
    ShInvalidateWindow(w);
}
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    RECT pr = PicR(ShClientRect(w));
    if (Phase == DRAG_BEGIN) {
        DragRect = NULL;
        if (Sel < 0 || (id != EL_RECTA && id != EL_RECTB)) return;
        DragRect = id == EL_RECTA ? &Pics[Sel].A : &Pics[Sel].B;
        RECT v = ScaleRect(*DragRect, pr);
        DragMode = (x > v.right - 14 && y > v.bottom - 14) ? 1 : 0;
        DragX0 = x; DragY0 = y; DragStart0 = *DragRect;
        return;
    }
    if (!DragRect) return;
    LONG dx = (x - DragX0) * 2, dy = (y - DragY0) * 2;
    RECT r = DragStart0;
    if (DragMode == 0) { LONG w2 = r.right - r.left, h2 = r.bottom - r.top; r.left = CLAMP(r.left + dx, 0L, 640 - w2); r.top = CLAMP(r.top + dy, 0L, 480 - h2); r.right = r.left + w2; r.bottom = r.top + h2; }
    else { LONG w2 = CLAMP(r.right - r.left + dx, 120L, 640 - r.left); LONG h2 = w2 * 3 / 4; if (r.top + h2 > 480) { h2 = 480 - r.top; w2 = h2 * 4 / 3; } r.right = r.left + w2; r.bottom = r.top + h2; }
    *DragRect = r;
    if (Phase == DRAG_END) DragRect = NULL;
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (Page == P_TITLE && PkFieldKey(&FText, k)) { SyncText(); ShInvalidateWindow(w); return; }
    if (Page == P_SAVE && PkFieldKey(&FName, k)) { ShInvalidateWindow(w); return; }
    if (k->E0 && (k->Code == 0x4B || k->Code == 0x4D) && NPics) { SelectPic(CLAMP(Sel + (k->Code == 0x4D ? 1 : -1), 0, NPics - 1)); ShInvalidateWindow(w); }
}
static VOID Wheel(PSHWINDOW w, LONG d) { StripLeft = MAX(0L, StripLeft - d * 96); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w)
{
    static BOOLEAN wasBusy, wasRunning;
    if (wasBusy && !MusicBusy) { if (Page == P_MUSIC && Music) StartPreview(); ShInvalidateWindow(w); }
    wasBusy = MusicBusy;
    if (Ex.Running || wasRunning) { static ULONG b; if ((ULONG)KeQueryTickCount() / 250 != b) { b = (ULONG)KeQueryTickCount() / 250; ShInvalidateWindow(w); } }
    wasRunning = Ex.Running;
    if (Previewing) {
        if (Snd >= 0 && Music) { ULONG end = MIN(MusicFrames, (ULONG)((ULONGLONG)StoryMs() * 22050 / 1000)); while (SndAt < end && AudStreamQueued(Snd) < 22050 / 3) { ULONG n = MIN(2048u, end - SndAt); AudStreamWrite(Snd, Music + SndAt * 2, n, 2, TRUE); SndAt += n; } }
        if ((LONG)(KeQueryTickCount() - PrevStart) > StoryMs()) StopPreview();
        static ULONGLONG last; if (KeQueryTickCount() - last > 66) { last = KeQueryTickCount(); ShInvalidateWindow(w); }
    }
    static ULONG cb; if ((Page == P_TITLE || Page == P_SAVE) && (ULONG)KeQueryTickCount() / 530 != cb) { cb = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); }
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Ex.Running) { Ex.Cancel = TRUE; return FALSE; } StopPreview(); return TRUE; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"PHOTOSTY.AIM"); Icon16 = PkIcon(Args, L"PHOTOS16.AIM"); Big = Icon;
        Mon = GdiCreateSurface(FW, FH); SA = GdiCreateSurface(FW, FH); SB = GdiCreateSurface(FW, FH);
        if (!Mon || !SA || !SB) return STATUS_NO_MEMORY;
        PkSeed(0);
        ShGetUserFolder(L"Pictures", PicDir, ARRAYSIZE(PicDir), TRUE);
        ShGetUserFolder(L"Music", MusDir, ARRAYSIZE(MusDir), TRUE);
        if (!ShGetUserFolder(L"Videos", VidDir, ARRAYSIZE(VidDir), TRUE)) ShGetUserFolder(L"Documents", VidDir, ARRAYSIZE(VidDir), TRUE);
        ShEditSet(&FName.E, "My Story", FALSE);
        Win.Title = "Apex Photo Story"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        LONG W = MIN(700L, wa.right - wa.left), H = MIN(540L, wa.bottom - wa.top);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Drag = Drag; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick; Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    if (Args->Document && Args->Document[0] && PkExt(Args->Document, L".aps")) LoadProject(Args->Document);
    return STATUS_SUCCESS;
}
