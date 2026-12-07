/*
 * mplayer.c - Media Player: plays MP3 and WAV files with a playlist, a seek bar,
 * shuffle and repeat, its own volume, and three visualizations (Bars, Wave
 * and Ambience) fed by the audio driver's stream tap. It starts with the
 * Sample Music from \SystemRoot\MEDIA\MUSIC; "Add files" (or opening a .mp3 or .wav
 * in Computer) puts more on the playlist. Closing it stops the music.
 */
#include "shell.h"

SHWINDOW MediaPlayerWindow;

#define LIST_W   230
#define CTRL_H   78
#define ROW_H    30
#define MAX_TRACKS 64
#define BANDS    24

typedef struct { WCHAR Path[260]; CHAR Title[80]; CHAR Artist[48]; ULONG Seconds; } TRACK;

static TRACK *Tracks;
static ULONG TrackCount;
static int Current = -1, Sel = -1, ListScroll;
static PVOID Data;                       /* the playing file, kept while the driver reads it */
static ULONG DataSize;
static BOOLEAN Playing, Paused, Shuffle, Repeat, Muted;
static ULONG Volume = 200;              /* 0..256 */
static AUD_STREAM_STATUS Status;
static LONG Bands[BANDS], Peaks[BANDS];
static ULONG VisMode;                   /* 0 bars, 1 wave, 2 ambience */
static ULONGLONG LastQuery;
static BOOLEAN Seeking;
static ULONG SeekFrame;
static CHAR TitleBuf[120];

enum {
    MP_PLAY = EL_FIRST, MP_STOP, MP_PREV, MP_NEXT, MP_SHUFFLE, MP_REPEAT, MP_MUTE, MP_VOLUME, MP_SEEK, MP_ADD, MP_VIS,
    MP_PAUSE, MP_REW, MP_FF, MP_MBAR,       /* + the menu bar's title */
    MP_ROW = 100,
};
enum { MC_PLAY = 1, MC_REMOVE, MC_BARS, MC_WAVE, MC_AMBIENCE, MC_OPEN, MC_CLOSE, MC_SHUFFLE, MC_REPEAT, MC_PLAYPAUSE, MC_STOP,
       MC_PREV, MC_NEXT, MC_MUTE, MC_ABOUT, MC_TRACK = 100 };

static PDEVICE_OBJECT Wave(VOID) { return Apxw.WaveDevice; }

/* ------------------------------------------------------------ the driver */
static VOID Control(ULONG Op, ULONG Value)
{
    if (!Wave()) return;
    AUD_STREAM_CONTROL c = { Op, Value };
    IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_CONTROL, &c, sizeof(c), NULL, 0, NULL);
}

static VOID Query(VOID)
{
    if (!Wave()) { memset(&Status, 0, sizeof(Status)); return; }
    IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_QUERY, NULL, 0, &Status, sizeof(Status), NULL);
}

static ULONG StreamVolume(VOID) { return Muted ? 0 : Volume; }

/* ------------------------------------------------------------ MP3s
   decoded ahead of the playback position into an in-memory WAV that the
   driver's stream voice reads (the Desktop thread does the decoding in Tick) */
static PVOID Mp3File;                   /* the compressed file */
static ApxMp3 *Mp3;
static ULONG Mp3Channels, Mp3Total, Mp3Done;   /* in PCM frames */

static BOOLEAN IsMp3(PCWSTR Path) { SIZE_T n = wcslen(Path); return n > 4 && !_wcsicmp(Path + n - 4, L".mp3"); }

static VOID Mp3Free(VOID)
{
    if (Mp3) { ApxMp3Close(Mp3); Mp3 = NULL; }
    if (Mp3File) { ExFreePool(Mp3File); Mp3File = NULL; }
    Mp3Total = Mp3Done = 0;
}

/* decode until Frames are ready (or the end) */
static VOID Mp3DecodeTo(ULONG Frames)
{
    if (!Mp3 || !Data) return;
    Frames = MIN(Frames, Mp3Total);
    PSHORT pcm = (PSHORT)((PUCHAR)Data + 44);
    while (Mp3Done < Frames) {
        int n = ApxMp3Decode(Mp3, pcm + (SIZE_T)Mp3Done * Mp3Channels, (int)MIN(Frames - Mp3Done, 8192u));
        if (n <= 0) { Mp3Total = Mp3Done; break; }
        Mp3Done += (ULONG)n;
    }
}

/* the title and artist from an ID3v1 tag, or the TIT2/TPE1 frames of an ID3v2.3/2.4 tag */
static VOID Id3(PUCHAR d, ULONG n, PCHAR Title, ULONG TSize, PCHAR Artist, ULONG ASize)
{
    if (n > 10 && !memcmp(d, "ID3", 3) && (d[3] == 3 || d[3] == 4)) {
        ULONG size = ((ULONG)(d[6] & 127) << 21) | ((ULONG)(d[7] & 127) << 14) | ((ULONG)(d[8] & 127) << 7) | (d[9] & 127);
        ULONG pos = 10, end = MIN(n, size + 10);
        while (pos + 10 < end) {
            PUCHAR f = d + pos;
            ULONG fs = d[3] == 4 ? ((ULONG)(f[4] & 127) << 21) | ((ULONG)(f[5] & 127) << 14) | ((ULONG)(f[6] & 127) << 7) | (f[7] & 127)
                                 : ((ULONG)f[4] << 24) | ((ULONG)f[5] << 16) | ((ULONG)f[6] << 8) | f[7];
            if (!f[0] || !fs || pos + 10 + fs > end) break;
            BOOLEAN t = !memcmp(f, "TIT2", 4), a = !memcmp(f, "TPE1", 4);
            if ((t || a) && fs > 1 && (f[10] == 0 || f[10] == 3)) {          /* Latin-1 or UTF-8 text */
                PCHAR out = t ? Title : Artist;
                ULONG cap = t ? TSize : ASize, k = 0;
                for (ULONG i = 1; i < fs && k + 1 < cap && f[10 + i]; i++) out[k++] = (CHAR)f[10 + i];
                out[k] = 0;
            }
            pos += 10 + fs;
        }
    }
    if (n > 128 && !memcmp(d + n - 128, "TAG", 3)) {
        if (!Title[0]) { ULONG k = 0; while (k < 30 && d[n - 125 + k] && k + 1 < TSize) { Title[k] = (CHAR)d[n - 125 + k]; k++; } Title[k] = 0; }
        if (!Artist[0]) { ULONG k = 0; while (k < 30 && d[n - 95 + k] && k + 1 < ASize) { Artist[k] = (CHAR)d[n - 95 + k]; k++; } Artist[k] = 0; }
        for (LONG k = (LONG)strlen(Title) - 1; k >= 0 && Title[k] == ' '; k--) Title[k] = 0;
        for (LONG k = (LONG)strlen(Artist) - 1; k >= 0 && Artist[k] == ' '; k--) Artist[k] = 0;
    }
}

/* ------------------------------------------------------------ the playlist */
static ULONG WavSeconds(PUCHAR w, ULONG n)
{
    if (n < 44 || memcmp(w, "RIFF", 4) || memcmp(w + 8, "WAVE", 4)) return 0;
    ULONG off = 12, rate = 0, align = 0;
    while (off + 8 <= n) {
        ULONG len = *(PULONG)(w + off + 4);
        if (!memcmp(w + off, "fmt ", 4) && len >= 16) { rate = *(PULONG)(w + off + 12); align = *(PUSHORT)(w + off + 20); }
        else if (!memcmp(w + off, "data", 4)) return rate && align ? MIN(len, n - off - 8) / align / rate : 0;
        off += 8 + ALIGN_UP(len, 2);
    }
    return 0;
}

static VOID AddTrack(PCWSTR Path, PCSTR Title, PCSTR Artist)
{
    if (!Tracks) Tracks = ExAllocatePoolZero(NonPagedPool, sizeof(TRACK) * MAX_TRACKS, 'reyP');
    if (!Tracks || TrackCount >= MAX_TRACKS) return;
    for (ULONG i = 0; i < TrackCount; i++) if (!_wcsicmp(Tracks[i].Path, Path)) return;
    TRACK *t = &Tracks[TrackCount];
    memset(t, 0, sizeof(*t));
    wcsncpy(t->Path, Path, 259);
    if (Title) strncpy(t->Title, Title, sizeof(t->Title) - 1);
    else {
        PCWSTR leaf = ShLeafName(Path);
        ShUtf16ToUtf8(t->Title, sizeof(t->Title), leaf, (ULONG)wcslen(leaf));
        PCHAR dot = NULL;
        for (PCHAR c = t->Title; *c; c++) if (*c == '.') dot = c;
        if (dot) *dot = 0;
    }
    if (Artist) strncpy(t->Artist, Artist, sizeof(t->Artist) - 1);
    /* the length (and for MP3s, the tags) */
    PVOID d;
    ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(Path, &d, &n))) {
        if (IsMp3(Path)) {
            CHAR ti[80] = "", ar[48] = "";
            Id3(d, n, ti, sizeof(ti), ar, sizeof(ar));
            if (ti[0] && !Title) strcpy(t->Title, ti);
            if (ar[0] && !Artist) strcpy(t->Artist, ar);
            ShFpuEnable();
            int rate, ch, total;
            ApxMp3 *m = ApxMp3Open(d, (int)n, &rate, &ch, &total);
            if (m) { t->Seconds = (ULONG)total / (ULONG)rate; ApxMp3Close(m); }
        } else t->Seconds = WavSeconds(d, n);
        ExFreePool(d);
    }
    if (!t->Artist[0]) strcpy(t->Artist, "Unknown artist");
    TrackCount++;
}

static VOID LoadSampleMusic(VOID)
{
    static const struct { PCWSTR File; PCSTR Title; } samples[] = {
        { L"\\SystemRoot\\MEDIA\\MUSIC\\MORNING.WAV", "Morning Light" },
        { L"\\SystemRoot\\MEDIA\\MUSIC\\GLASS.WAV", "Glass City" },
        { L"\\SystemRoot\\MEDIA\\MUSIC\\PIXEL.MP3", "Pixel Parade" },
        { L"\\SystemRoot\\MEDIA\\MUSIC\\PIXEL.WAV", "Pixel Parade" },
    };
    for (ULONG i = 0; i < ARRAYSIZE(samples); i++) {
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, samples[i].File, 0))) continue;
        ZwClose(h);
        AddTrack(samples[i].File, samples[i].Title, "ApexOS 2003 Sample Music");
    }
}

/* ------------------------------------------------------------ playing */
static VOID SetTitle(VOID)
{
    if (Current >= 0 && Playing) _snprintf(TitleBuf, sizeof(TitleBuf), "%s - Media Player", Tracks[Current].Title);
    else strcpy(TitleBuf, "Media Player");
    MediaPlayerWindow.Title = TitleBuf;
    ShInvalidateTaskbar();
}

static VOID StopAll(VOID)
{
    Control(AUD_STREAM_STOP, 0);
    Playing = Paused = FALSE;
    memset(&Status, 0, sizeof(Status));
    if (Data) { ExFreePool(Data); Data = NULL; }
    Mp3Free();
    memset(Bands, 0, sizeof(Bands));
    memset(Peaks, 0, sizeof(Peaks));
    SetTitle();
}

static VOID PlayTrack(int i)
{
    if (i < 0 || (ULONG)i >= TrackCount) return;
    StopAll();
    Current = i;
    if (!Wave()) { ShErrorBox(&MediaPlayerWindow, "Media Player", "Media Player can't play sound: no sound device was found.\n\n"
                              "In VirtualBox, turn on audio with an ICH AC97 or SoundBlaster 16 controller."); return; }
    NTSTATUS st;
    if (IsMp3(Tracks[i].Path)) {
        /* an MP3: a WAV header over room for all of it, the first seconds decoded now, the rest in Tick */
        ULONG fsize;
        Data = NULL;
        st = IoReadWholeFile(Tracks[i].Path, &Mp3File, &fsize);
        int rate = 0, ch = 0, total = 0;
        ULONG bytes = 0;
        if (NT_SUCCESS(st)) {
            ShFpuEnable();
            Mp3 = ApxMp3Open(Mp3File, (int)fsize, &rate, &ch, &total);
            if (!Mp3) st = STATUS_INVALID_PARAMETER;
        }
        if (NT_SUCCESS(st)) {
            Mp3Channels = (ULONG)ch;
            Mp3Total = (ULONG)total;
            Mp3Done = 0;
            bytes = Mp3Total * Mp3Channels * 2;
            DataSize = 44 + bytes;
            Data = ExAllocatePoolZero(NonPagedPool, DataSize, 'reyP');
            if (!Data) st = STATUS_INSUFFICIENT_RESOURCES;
        }
        if (NT_SUCCESS(st)) {
            PUCHAR h = Data;
            memcpy(h, "RIFF", 4); *(PULONG)(h + 4) = DataSize - 8; memcpy(h + 8, "WAVEfmt ", 8);
            *(PULONG)(h + 16) = 16; *(PUSHORT)(h + 20) = 1; *(PUSHORT)(h + 22) = (USHORT)ch; *(PULONG)(h + 24) = (ULONG)rate;
            *(PULONG)(h + 28) = (ULONG)rate * ch * 2; *(PUSHORT)(h + 32) = (USHORT)(ch * 2); *(PUSHORT)(h + 34) = 16;
            memcpy(h + 36, "data", 4); *(PULONG)(h + 40) = bytes;
            Mp3DecodeTo((ULONG)rate * 3);
            Tracks[i].Seconds = Mp3Total / (ULONG)rate;
        }
        if (!NT_SUCCESS(st)) { if (Data) ExFreePool(Data); Data = NULL; Mp3Free(); }
    } else st = IoReadWholeFile(Tracks[i].Path, &Data, &DataSize);
    if (NT_SUCCESS(st)) {
        AUD_STREAM_START rq = { Data, DataSize, StreamVolume(), 0 };
        st = IoSyncDeviceControl(Wave(), IOCTL_AUD_STREAM_START, &rq, sizeof(rq), NULL, 0, NULL);
        if (!NT_SUCCESS(st)) { ExFreePool(Data); Data = NULL; }
    } else Data = NULL;
    if (!NT_SUCCESS(st)) {
        CHAR m[260];
        _snprintf(m, sizeof(m), "Media Player can't play \"%s\".\n\nIt plays MP3 files and uncompressed WAV files.", Tracks[i].Title);
        ShErrorBox(&MediaPlayerWindow, "Media Player", m);
        return;
    }
    Playing = TRUE;
    Paused = FALSE;
    Sel = i;
    SetTitle();
    DbgPrint("MediaPlayer: playing \"%s\"\n", Tracks[i].Title);
    ShInvalidateWindow(&MediaPlayerWindow);
}

static int NextIndex(int Dir)
{
    if (!TrackCount) return -1;
    if (Shuffle && TrackCount > 1) {
        int n;
        do n = (int)((KeQueryTickCount() * 2654435761u >> 8) % TrackCount); while (n == Current);
        return n;
    }
    int n = Current + Dir;
    if (n >= (int)TrackCount) return Repeat ? 0 : -1;
    if (n < 0) return Repeat ? (int)TrackCount - 1 : 0;
    return n;
}

static VOID PlayPause(VOID)
{
    if (!Playing) { PlayTrack(Sel >= 0 ? Sel : Current >= 0 ? Current : 0); return; }
    Paused = !Paused;
    Control(Paused ? AUD_STREAM_PAUSE : AUD_STREAM_RESUME, 0);
    ShInvalidateWindow(&MediaPlayerWindow);
}

static VOID Skip(int Dir)
{
    if (Dir < 0 && Playing && Status.Rate && Status.Position > Status.Rate * 3) { Control(AUD_STREAM_SEEK, 0); return; }   /* back to the start first */
    int n = NextIndex(Dir);
    if (n < 0) n = Dir > 0 ? 0 : 0;
    PlayTrack(n);
}

/* ------------------------------------------------------------ layout
 * Apex99's Media Player looks like Windows Media Player 6.4: a menu bar (File, View, Play, Favorites, Go,
 * Help), the black picture area (the visualization while music plays), the seek bar, the row of flat
 * transport buttons with the mute button and the volume slider, the black Show panel with the clip's name
 * and author, and a status bar. The playlist is the Go menu. */
#define MENU_H   21
#define SEEK_H   24
#define BTN_H    30
#define INFO_H   54
#define STAT_H   22
#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW   RGB(128, 128, 128)
#define DARK     RGB(64, 64, 64)
static const PCSTR MbNames[6] = { "File", "View", "Play", "Favorites", "Go", "Help" };
static RECT MenuRect(RECT c, int i)
{
    LONG x = c.left + 3;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, MbNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MbNames[i]) + 14, MENU_H - 2);
}
static RECT StageRect(RECT c) { return (RECT){ c.left + 4, c.top + MENU_H + 3, c.right - 4, c.bottom - STAT_H - INFO_H - BTN_H - SEEK_H - 2 }; }
static RECT VisRect(RECT c) { return InflateRectR(StageRect(c), -2); }
static RECT ListRect(RECT c) { UNREFERENCED_PARAMETER(c); return MakeRect(0, 0, 0, 0); }
static RECT SeekRect(RECT c) { RECT st = StageRect(c); return (RECT){ c.left + 12, st.bottom + 10, c.right - 12, st.bottom + 14 }; }
static RECT BtnRect(RECT c, int id)
{
    LONG y = StageRect(c).bottom + SEEK_H + 3, x = c.left + 6;
    static const int order[] = { MP_PLAY, MP_PAUSE, MP_STOP, 0, MP_PREV, MP_REW, MP_FF, MP_NEXT };
    for (ULONG i = 0; i < ARRAYSIZE(order); i++) {
        if (order[i] == id && id) return MakeRect(x, y, 25, 23);
        x += order[i] ? 25 : 8;
    }
    switch (id) {
    case MP_MUTE: return MakeRect(c.right - 112, y, 25, 23);
    case MP_VOLUME: return MakeRect(c.right - 84, y + 4, 74, 16);
    }
    return MakeRect(0, 0, 0, 0);
}
static RECT AddRect(RECT c) { UNREFERENCED_PARAMETER(c); return MakeRect(0, 0, 0, 0); }
static RECT InfoRect(RECT c) { RECT st = StageRect(c); LONG t = st.bottom + SEEK_H + BTN_H + 2; return (RECT){ c.left + 4, t, c.right - 4, t + INFO_H - 4 }; }

/* ------------------------------------------------------------ painting */
static VOID FormatTime(PCHAR Out, ULONG Secs) { _snprintf(Out, 16, "%02u:%02u", Secs / 60, Secs % 60); }
static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}

/* the transport buttons' black pictures */
static VOID Glyph(PSURFACE s, RECT r, int id, ULONG c)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    switch (id) {
    case MP_PLAY: for (LONG i = 0; i < 6; i++) GdiFillRect(s, MakeRect(cx - 3 + i, cy - 6 + i, 1, 12 - 2 * i), c); break;
    case MP_PAUSE: GdiFillRect(s, MakeRect(cx - 4, cy - 5, 3, 10), c); GdiFillRect(s, MakeRect(cx + 1, cy - 5, 3, 10), c); break;
    case MP_STOP: GdiFillRect(s, MakeRect(cx - 4, cy - 4, 9, 9), c); break;
    case MP_PREV: case MP_NEXT: case MP_REW: case MP_FF: {
        LONG d = id == MP_NEXT || id == MP_FF ? 1 : -1;
        for (int k = 0; k < 2; k++)
            for (LONG i = 0; i < 5; i++) {
                LONG x = d > 0 ? cx - 6 + k * 5 + i : cx + 5 - k * 5 - i;
                GdiFillRect(s, MakeRect(x, cy - 4 + i, 1, 9 - 2 * i), c);
            }
        if (id == MP_PREV) GdiFillRect(s, MakeRect(cx - 7, cy - 4, 2, 9), c);
        if (id == MP_NEXT) GdiFillRect(s, MakeRect(cx + 6, cy - 4, 2, 9), c);
        break;
    }
    }
}

static VOID FlatButton(PSURFACE s, RECT r, int id, BOOLEAN Hot, BOOLEAN Down, BOOLEAN En)
{
    if (Down) Edge(s, r, SHADOW, RGB(255, 255, 255));
    else if (Hot && En) Edge(s, r, RGB(255, 255, 255), SHADOW);
    RECT g = r;
    if (Down) { g.left++; g.top++; g.right++; g.bottom++; }
    if (!En) { RECT e = g; e.left++; e.top++; e.right++; e.bottom++; Glyph(s, e, id, RGB(255, 255, 255)); }
    Glyph(s, g, id, En ? RGB(0, 0, 0) : SHADOW);
}

static VOID AlbumArt(PSURFACE s, RECT r, int i) { UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(r); UNREFERENCED_PARAMETER(i); }

static VOID PaintVis(PSURFACE s, RECT v)
{
    GdiFillRect(s, v, RGB(0, 0, 0));
    BOOLEAN live = Playing && !Paused;
    LONG w = v.right - v.left, h = v.bottom - v.top;
    if (!live) {                                     /* the logo in the middle of the black, as 6.4 showed its own */
        LONG sz = MIN(h - 30, 72);
        if (Apxw.Logo && sz > 16) GdiDrawImageScaled(s, Apxw.Logo, MakeRect((v.left + v.right - sz) / 2, v.top + (h - sz) / 2 - 8, sz, sz), 255);
        PCSTR t = !Wave() ? "No sound device" : Paused ? "Paused" : "";
        if (t[0]) FontDraw(s, Apxw.FontUi, (v.left + v.right - FontMeasure(Apxw.FontUi, t)) / 2, v.bottom - 10, t, RGB(192, 192, 192));
        return;
    }
    if (VisMode == 0) {                              /* bars, in the 16 colours: green, yellow at the top, red peaks */
        LONG bw = (w - 16) / BANDS;
        for (int b = 0; b < BANDS; b++) {
            LONG bh = MIN(Bands[b], h - 20);
            RECT r = MakeRect(v.left + 8 + b * bw + 1, v.bottom - 8 - bh, bw - 3, bh);
            if (bh > 0) { GdiFillRect(s, r, RGB(0, 255, 0)); GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, MIN(bh, 6)), RGB(255, 255, 0)); }
            LONG pk = MIN(Peaks[b], h - 20);
            GdiFillRect(s, MakeRect(r.left, v.bottom - 10 - pk, bw - 3, 2), RGB(255, 0, 0));
        }
    } else if (VisMode == 1) {                       /* the wave, an oscilloscope's green */
        LONG mid = (v.top + v.bottom) / 2, px = v.left, py = mid;
        for (LONG i = 0; i < AUD_TAP; i += 2) {
            LONG x = v.left + 6 + i * (w - 12) / AUD_TAP;
            LONG y = mid - Status.Tap[i] * (h / 2 - 8) / 32768;
            if (i) { GdiLine(s, px, py, x, y, RGB(0, 255, 0)); GdiLine(s, px, py + 1, x, y + 1, RGB(0, 128, 0)); }
            px = x; py = y;
        }
    } else {                                         /* ambience: circles that grow with the music */
        LONG level = 0;
        for (int b = 0; b < BANDS; b++) level += Bands[b];
        level /= BANDS;
        static const ULONG col[6] = { RGB(0, 0, 255), RGB(0, 255, 255), RGB(255, 0, 255), RGB(0, 255, 0), RGB(255, 255, 0), RGB(255, 0, 0) };
        RECT old = s->Clip, cl;
        if (IntersectRect(&cl, &old, &v)) {
            GdiSetClip(s, &cl);
            for (int k = 0; k < 6; k++) {
                LONG rr = 6 + (level + Bands[k * 3]) / 3 + k * 4;
                GdiRoundFrame(s, MakeRect((v.left + v.right) / 2 - rr, (v.top + v.bottom) / 2 - rr, 2 * rr, 2 * rr), rr, col[k]);
            }
            GdiSetClip(s, &old);
        }
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!TrackCount) LoadSampleMusic();
    GdiFillRect(s, c, FACE);
    /* the menu bar */
    for (int i = 0; i < 6; i++) {
        RECT m = MenuRect(c, i);
        if (w->Pressed == MP_MBAR + i) Edge(s, m, SHADOW, RGB(255, 255, 255));
        else if (w->Hot == MP_MBAR + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, MbNames[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ MbNames[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H - 1, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H, c.right - c.left, 1), RGB(255, 255, 255));
    /* the picture */
    RECT st = StageRect(c);
    Edge(s, st, SHADOW, RGB(255, 255, 255));
    Edge(s, InflateRectR(st, -1), DARK, FACE);
    PaintVis(s, VisRect(c));
    /* the seek bar: a sunken groove, a raised thumb */
    RECT sk = SeekRect(c);
    Edge(s, sk, SHADOW, RGB(255, 255, 255));
    Edge(s, InflateRectR(sk, -1), DARK, FACE);
    int shown = Current >= 0 ? Current : Sel;
    ULONG pos = Seeking ? SeekFrame : Status.Position;
    LONG tx = sk.left;
    if (Status.Frames && Playing) tx = sk.left + (LONG)((ULONGLONG)pos * (ULONG)(sk.right - sk.left - 10) / Status.Frames);
    RECT thumb = MakeRect(tx, sk.top - 7, 10, 18);
    GdiFillRect(s, thumb, FACE);
    Edge(s, thumb, RGB(255, 255, 255), DARK);
    Edge(s, InflateRectR(thumb, -1), FACE, SHADOW);
    /* the transport buttons */
    BOOLEAN have = TrackCount > 0;
    static const int btns[] = { MP_PLAY, MP_PAUSE, MP_STOP, MP_PREV, MP_REW, MP_FF, MP_NEXT };
    for (ULONG i = 0; i < ARRAYSIZE(btns); i++) {
        int id = btns[i];
        BOOLEAN en = id == MP_PLAY ? have : id == MP_PAUSE || id == MP_STOP || id == MP_REW || id == MP_FF ? Playing : have;
        BOOLEAN down = (id == MP_PLAY && Playing && !Paused) || (id == MP_PAUSE && Paused) || (en && w->Pressed == id);
        FlatButton(s, BtnRect(c, id), id, w->Hot == id, down, en);
    }
    LONG sepx = BtnRect(c, MP_STOP).right + 3;
    GdiFillRect(s, MakeRect(sepx, BtnRect(c, MP_STOP).top + 2, 1, 19), SHADOW);
    GdiFillRect(s, MakeRect(sepx + 1, BtnRect(c, MP_STOP).top + 2, 1, 19), RGB(255, 255, 255));
    RECT mr = BtnRect(c, MP_MUTE);
    if (Muted) Edge(s, mr, SHADOW, RGB(255, 255, 255)); else if (w->Hot == MP_MUTE) Edge(s, mr, RGB(255, 255, 255), SHADOW);
    ShDrawSpeaker(s, mr.left + 4, mr.top + 4, RGB(0, 0, 0), Muted, Volume > 170 ? 3 : Volume > 80 ? 2 : 1);
    /* the volume: a wedge that fills, and a thumb */
    RECT vr = BtnRect(c, MP_VOLUME);
    LONG vw = vr.right - vr.left;
    for (LONG x = 0; x < vw; x++) {
        LONG hgt = 1 + x * 10 / vw;
        GdiFillRect(s, MakeRect(vr.left + x, vr.bottom - 3 - hgt, 1, hgt), x * 256 / vw < (LONG)Volume ? RGB(0, 128, 0) : SHADOW);
    }
    LONG vx = vr.left + (LONG)(Volume * (ULONG)(vw - 6) / 256);
    RECT vt = MakeRect(vx, vr.top, 6, vr.bottom - vr.top);
    GdiFillRect(s, vt, FACE);
    Edge(s, vt, RGB(255, 255, 255), DARK);
    /* the Show panel: black, the clip and its author */
    RECT inf = InfoRect(c);
    GdiFillRect(s, inf, RGB(0, 0, 0));
    Edge(s, inf, SHADOW, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, inf.left + 8, inf.top + 16, "Show:", RGB(192, 192, 192));
    FontDraw(s, Apxw.FontUi, inf.left + 60, inf.top + 16, "Clip:", RGB(192, 192, 192));
    FontDraw(s, Apxw.FontUi, inf.left + 60, inf.top + 34, "Author:", RGB(192, 192, 192));
    FontDrawFit(s, Apxw.FontUi, inf.left + 120, inf.top + 16, shown >= 0 ? Tracks[shown].Title : "", RGB(255, 255, 255), inf.right - inf.left - 128);
    FontDrawFit(s, Apxw.FontUi, inf.left + 120, inf.top + 34, shown >= 0 ? Tracks[shown].Artist : "", RGB(255, 255, 255), inf.right - inf.left - 128);
    /* the status bar: what it's doing, the time */
    RECT sb = MakeRect(c.left, c.bottom - STAT_H, c.right - c.left, STAT_H);
    RECT p1 = MakeRect(sb.left + 2, sb.top + 3, sb.right - sb.left - 130, STAT_H - 5), p2 = MakeRect(p1.right + 2, p1.top, 122, p1.bottom - p1.top);
    Edge(s, p1, SHADOW, RGB(255, 255, 255)); Edge(s, p2, SHADOW, RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, p1.left + 5, p1.top + 13, !Wave() ? "No sound device" : Playing ? (Paused ? "Paused" : "Playing") : have ? "Ready" : "No clips", RGB(0, 0, 0));
    CHAR a[16], b[16], t[40];
    FormatTime(a, Status.Rate && Playing ? pos / Status.Rate : 0);
    FormatTime(b, Status.Rate && Playing ? Status.Frames / Status.Rate : (shown >= 0 ? Tracks[shown].Seconds : 0));
    _snprintf(t, sizeof(t), "%s / %s", a, b);
    FontDraw(s, Apxw.FontUi, p2.right - 6 - FontMeasure(Apxw.FontUi, t), p2.top + 13, t, RGB(0, 0, 0));
    (void)ListRect; (void)AddRect; (void)AlbumArt; (void)LIST_W; (void)CTRL_H;
}

/* ------------------------------------------------------------ the visualizer's numbers */
static VOID Analyse(VOID)
{
    for (int b = 0; b < BANDS; b++) {
        LONG target = 0;
        if (Playing && !Paused) {
            /* a small DFT over the tap: bands spaced roughly logarithmically */
            ULONG k = 1 + (ULONG)b + (ULONG)(b * b) / 20;
            LONGLONG re = 0, im = 0;
            for (ULONG n = 0; n < AUD_TAP; n++) {
                LONG ang = (LONG)((k * n * 4) & 1023);
                re += (LONGLONG)Status.Tap[n] * GdiCos(ang);
                im += (LONGLONG)Status.Tap[n] * GdiSin(ang);
            }
            LONGLONG mag = (re < 0 ? -re : re) + (im < 0 ? -im : im);
            target = (LONG)(mag >> 26);
            target = target * (4 + b * 3) / 4;
            target = MIN(target, 160);
        }
        Bands[b] = target > Bands[b] ? target : Bands[b] - (Bands[b] - target) / 4 - 1;
        if (Bands[b] < 0) Bands[b] = 0;
        Peaks[b] = Bands[b] > Peaks[b] ? Bands[b] : MAX(Peaks[b] - 2, 0);
    }
}

static VOID Tick(PSHWINDOW w)
{
    if (!Playing) return;
    ULONGLONG now = KeQueryTickCount();
    if (now - LastQuery < 60) return;
    LastQuery = now;
    Query();
    if (Mp3 && Mp3Done < Mp3Total) {                      /* stay several seconds ahead of the music */
        ULONG rate = Status.Rate ? Status.Rate : 44100;
        ULONG want = MAX(Status.Position, Seeking ? SeekFrame : 0) + rate * 6;
        if (want > Mp3Done) Mp3DecodeTo(MIN(want, Mp3Done + rate * 2));
    }
    if (!Status.Active && !Paused) {                     /* the song ended */
        int n = NextIndex(1);
        if (n >= 0) PlayTrack(n);
        else { StopAll(); Current = -1; }
        ShInvalidateWindow(w);
        return;
    }
    Analyse();
    if (w->Minimized) return;
    RECT c = ShClientRect(w);
    ShInvalidate(VisRect(c));
    RECT st = StageRect(c);
    ShInvalidate(MakeRect(c.left, st.bottom, c.right - c.left, c.bottom - st.bottom));
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    static const int btns[] = { MP_PLAY, MP_PAUSE, MP_STOP, MP_PREV, MP_REW, MP_FF, MP_NEXT, MP_MUTE };
    RECT r;
    for (int i = 0; i < 6; i++) { r = MenuRect(c, i); if (PtInRect(&r, x, y)) return MP_MBAR + i; }
    for (ULONG i = 0; i < ARRAYSIZE(btns); i++) { r = BtnRect(c, btns[i]); if (PtInRect(&r, x, y)) return btns[i]; }
    r = InflateRectR(BtnRect(c, MP_VOLUME), 3); if (PtInRect(&r, x, y)) return MP_VOLUME;
    r = SeekRect(c); r.top -= 9; r.bottom += 9; if (PtInRect(&r, x, y)) return MP_SEEK;
    r = VisRect(c); if (PtInRect(&r, x, y)) return MP_VIS;
    return 0;
}

static VOID SetVolumeAt(RECT c, LONG x)
{
    RECT vr = BtnRect(c, MP_VOLUME);
    Volume = (ULONG)CLAMP((x - vr.left) * 256 / (vr.right - vr.left), 0, 256);
    Muted = FALSE;
    Control(AUD_STREAM_VOLUME, StreamVolume());
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id == MP_VOLUME) SetVolumeAt(c, x);
    else if (id == MP_SEEK && Status.Frames) {
        RECT sk = SeekRect(c);
        SeekFrame = (ULONG)((ULONGLONG)CLAMP(x - sk.left, 0, sk.right - sk.left) * Status.Frames / (ULONG)(sk.right - sk.left));
        if (!Playing) return;
        Seeking = Phase != DRAG_END;
        if (Phase == DRAG_END) {
            if (Mp3) Mp3DecodeTo(SeekFrame + Status.Rate * 2);       /* decode up to there first */
            Control(AUD_STREAM_SEEK, SeekFrame);
            Status.Position = SeekFrame;
        }
    }
    ShInvalidateWindow(w);
}

static VOID AddDone(PVOID Ctx, PCWSTR P)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!P) return;
    ULONG before = TrackCount;
    AddTrack(P, NULL, NULL);
    if (TrackCount > before) PlayTrack((int)TrackCount - 1);
    ShInvalidateWindow(&MediaPlayerWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y);
    RECT c = ShClientRect(w);
    if (id >= MP_MBAR && id < MP_MBAR + 6) {
        static SH_MENU_ITEM m[MAX_TRACKS + 4], vis[3];
        ULONG n = 0;
        vis[0] = (SH_MENU_ITEM){ "Bars", MC_BARS, FALSE, VisMode == 0, .Radio = TRUE };
        vis[1] = (SH_MENU_ITEM){ "Wave", MC_WAVE, FALSE, VisMode == 1, .Radio = TRUE };
        vis[2] = (SH_MENU_ITEM){ "Ambience", MC_AMBIENCE, FALSE, VisMode == 2, .Radio = TRUE };
        switch (id - MP_MBAR) {
        case 0: m[n++] = (SH_MENU_ITEM){ "Open...\tCtrl+O", MC_OPEN }; m[n++] = (SH_MENU_ITEM){ NULL, 0 }; m[n++] = (SH_MENU_ITEM){ "Exit", MC_CLOSE }; break;
        case 1: m[n++] = (SH_MENU_ITEM){ "Visualization", 0, .Sub = vis, .SubCount = 3 }; break;
        case 2:
            m[n++] = (SH_MENU_ITEM){ Playing && !Paused ? "Pause\tCtrl+P" : "Play\tCtrl+P", MC_PLAYPAUSE, !TrackCount };
            m[n++] = (SH_MENU_ITEM){ "Stop\tCtrl+S", MC_STOP, !Playing };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Previous\tCtrl+B", MC_PREV, !TrackCount };
            m[n++] = (SH_MENU_ITEM){ "Next\tCtrl+F", MC_NEXT, !TrackCount };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Shuffle", MC_SHUFFLE, FALSE, Shuffle };
            m[n++] = (SH_MENU_ITEM){ "Repeat", MC_REPEAT, FALSE, Repeat };
            m[n++] = (SH_MENU_ITEM){ "Mute", MC_MUTE, FALSE, Muted };
            break;
        case 3: case 4:                                  /* the clips: Favorites and Go (the playlist) */
            for (ULONG i = 0; i < TrackCount && n < MAX_TRACKS; i++) m[n++] = (SH_MENU_ITEM){ Tracks[i].Title, MC_TRACK + (int)i, FALSE, Current == (int)i, .Radio = TRUE };
            if (!n) m[n++] = (SH_MENU_ITEM){ "(No clips)", 0, TRUE };
            break;
        default: m[n++] = (SH_MENU_ITEM){ "About Media Player", MC_ABOUT }; break;
        }
        RECT r = MenuRect(c, id - MP_MBAR);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
        return;
    }
    switch (id) {
    case MP_PLAY: if (!Playing || Paused) PlayPause(); break;
    case MP_PAUSE: if (Playing && !Paused) PlayPause(); break;
    case MP_REW: case MP_FF:
        if (Playing && Status.Rate) {
            LONG to = (LONG)Status.Position + (id == MP_FF ? 1 : -1) * (LONG)Status.Rate * 5;
            to = CLAMP(to, 0, (LONG)Status.Frames - 1);
            if (Mp3) Mp3DecodeTo((ULONG)to + Status.Rate * 2);
            Control(AUD_STREAM_SEEK, (ULONG)to);
            Status.Position = (ULONG)to;
        }
        break;
    case MP_STOP: StopAll(); break;
    case MP_PREV: Skip(-1); break;
    case MP_NEXT: Skip(1); break;
    case MP_SHUFFLE: Shuffle = !Shuffle; break;
    case MP_REPEAT: Repeat = !Repeat; break;
    case MP_MUTE: Muted = !Muted; Control(AUD_STREAM_VOLUME, StreamVolume()); break;
    case MP_VOLUME: SetVolumeAt(c, x); break;
    case MP_VIS: VisMode = (VisMode + 1) % 3; break;
    case MP_SEEK:
        if (Playing && Status.Frames) {
            RECT sk = SeekRect(c);
            ULONG to = (ULONG)((ULONGLONG)CLAMP(x - sk.left, 0, sk.right - sk.left) * Status.Frames / (ULONG)(sk.right - sk.left));
            if (Mp3) Mp3DecodeTo(to + Status.Rate * 2);
            Control(AUD_STREAM_SEEK, to);
            Status.Position = to;
        }
        break;
    case MP_ADD: {
        WCHAR f[260];
        if (!ShGetUserFolder(L"Music", f, ARRAYSIZE(f), TRUE)) f[0] = 0;
        ShFileDialog(w, FALSE, "Add to Playlist", f, NULL, AddDone, NULL);
        return;
    }
    default:
        if (id >= MP_ROW) { Sel = id - MP_ROW; if (Dbl) PlayTrack(Sel); }
        break;
    }
    ShInvalidateWindow(w);
}

static VOID ContextMenu(PSHWINDOW w, int id, LONG x, LONG y)
{
    static SH_MENU_ITEM m[6];
    ULONG n = 0;
    if (id >= MP_ROW) {
        Sel = id - MP_ROW;
        m[n++] = (SH_MENU_ITEM){ "Play", MC_PLAY, .Bold = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Remove from list", MC_REMOVE };
    } else {
        m[n++] = (SH_MENU_ITEM){ "Bars", MC_BARS, FALSE, VisMode == 0, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Wave", MC_WAVE, FALSE, VisMode == 1, .Radio = TRUE };
        m[n++] = (SH_MENU_ITEM){ "Ambience", MC_AMBIENCE, FALSE, VisMode == 2, .Radio = TRUE };
    }
    ShInvalidateWindow(w);
    ShShowPopupMenu(w, m, n, x, y);
}

static VOID RemoveSelected(VOID)
{
    if (Sel < 0 || (ULONG)Sel >= TrackCount) return;
    if (Sel == Current) { StopAll(); Current = -1; }
    else if (Current > Sel) Current--;
    for (ULONG k = (ULONG)Sel; k + 1 < TrackCount; k++) Tracks[k] = Tracks[k + 1];
    TrackCount--;
    if (Sel >= (int)TrackCount) Sel = (int)TrackCount - 1;
}

static VOID AddDone(PVOID Ctx, PCWSTR P);
static VOID Menu(PSHWINDOW w, int Cmd)
{
    if (Cmd >= MC_TRACK) { Sel = Cmd - MC_TRACK; PlayTrack(Sel); ShInvalidateWindow(w); return; }
    switch (Cmd) {
    case MC_OPEN: { WCHAR f[260]; if (!ShGetUserFolder(L"Music", f, ARRAYSIZE(f), TRUE)) f[0] = 0; ShFileDialog(w, FALSE, "Open", f, NULL, AddDone, NULL); return; }
    case MC_CLOSE: ShRequestClose(w); return;
    case MC_PLAYPAUSE: PlayPause(); ShInvalidateWindow(w); return;
    case MC_STOP: StopAll(); ShInvalidateWindow(w); return;
    case MC_PREV: Skip(-1); ShInvalidateWindow(w); return;
    case MC_NEXT: Skip(1); ShInvalidateWindow(w); return;
    case MC_SHUFFLE: Shuffle = !Shuffle; ShInvalidateWindow(w); return;
    case MC_REPEAT: Repeat = !Repeat; ShInvalidateWindow(w); return;
    case MC_MUTE: Muted = !Muted; Control(AUD_STREAM_VOLUME, StreamVolume()); ShInvalidateWindow(w); return;
    case MC_ABOUT: {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(w, "About Media Player", "Media Player\nVersion 6.4 for ApexOS 2003\n\nCopyright (C) 1999 ApexSoft", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    }
    if (Cmd == MC_PLAY) PlayTrack(Sel);
    else if (Cmd == MC_REMOVE) RemoveSelected();
    else if (Cmd >= MC_BARS) VisMode = (ULONG)(Cmd - MC_BARS);
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x39 || (k->Ctrl && k->Code == 0x19)) PlayPause();            /* Space, Ctrl+P */
    else if (k->Ctrl && k->Code == 0x21) Skip(1);                                /* Ctrl+F */
    else if (k->Ctrl && k->Code == 0x30) Skip(-1);                               /* Ctrl+B */
    else if (k->Ctrl && k->Code == 0x1F) StopAll();                              /* Ctrl+S */
    else if (k->Ctrl && k->Code == 0x18) { Menu(w, MC_OPEN); return; }          /* Ctrl+O */
    else if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && TrackCount)
        Sel = CLAMP(Sel + (k->Code == 0x48 ? -1 : 1), 0, (int)TrackCount - 1);
    else if (k->Code == 0x1C && Sel >= 0) PlayTrack(Sel);
    else if (k->E0 && k->Code == 0x53) RemoveSelected();
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    RECT c = ShClientRect(w);
    if (FALSE) {
        LONG vis = (ListRect(c).bottom - ListRect(c).top) / ROW_H;
        ListScroll = CLAMP(ListScroll - Delta / 40, 0, MAX(0, (LONG)TrackCount - vis));
    } else {
        Volume = (ULONG)CLAMP((LONG)Volume + (Delta > 0 ? 16 : -16), 0, 256);
        Control(AUD_STREAM_VOLUME, StreamVolume());
    }
    ShInvalidateWindow(w);
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    StopAll();
    Current = -1;
    return TRUE;
}

VOID MediaPlayerOpenFile(PCWSTR Path)
{
    ShOpenWindow(&MediaPlayerWindow);
    if (!TrackCount) LoadSampleMusic();
    AddTrack(Path, NULL, NULL);
    for (ULONG i = 0; i < TrackCount; i++) if (!_wcsicmp(Tracks[i].Path, Path)) { PlayTrack((int)i); break; }
}

VOID MediaPlayerInitialize(VOID)
{
    SHWINDOW *w = &MediaPlayerWindow;
    strcpy(TitleBuf, "Media Player");
    w->Title = TitleBuf;
    w->Icon = ShIcons.Media16;
    w->Rect = MakeRect(200, 90, 430 + 2 * FRAME, 380 + TITLE_H + FRAME);
    w->MinW = 380;
    w->MinH = 320;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->ContextMenu = ContextMenu;
    w->MenuCommand = Menu;
    w->QueryClose = QueryClose;
}
