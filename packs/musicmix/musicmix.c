/*
 * musicmix.c - Apex Music Mixer (on the ApexOS 2003 Multimedia CD): make a song from loops. Pick a loop
 * from the library on the left - drum beats, bass lines, chords, melodies, effects - and click the bars
 * of a track to paint it in; choose the chord for each bar along the top, and the loops follow it. Set
 * the tempo and each track's volume, mute a track to hear the rest, and Play. Export makes a WAV file of
 * the song (for Jukebox, Movie Maker, Photo Story or a CD).
 * Every sound is made here as the song plays, by a small synthesizer in whole numbers: no samples.
 * Projects: .AMX files. Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"
typedef signed char SCHAR;

#define RATE 22050
#define TRACKS 6
#define BARS 16
enum { C_DRUMS, C_BASS, C_KEYS, C_LEAD, C_FX, C_COUNT };
static PCSTR const CatName[C_COUNT] = { "Drums", "Bass", "Keys", "Lead", "Effects" };
static const ULONG CatColor[C_COUNT] = { RGB(230, 90, 60), RGB(60, 120, 230), RGB(80, 180, 90), RGB(220, 170, 40), RGB(170, 90, 210) };
typedef struct { PCSTR Name; int Cat; } LOOP;
static const LOOP Loops[] = {
    { "Rock Beat", C_DRUMS }, { "Disco Beat", C_DRUMS }, { "Break Beat", C_DRUMS }, { "Shuffle", C_DRUMS }, { "Drum Fill", C_DRUMS }, { "Hi-Hats", C_DRUMS },
    { "Root Pulse", C_BASS }, { "Walking Bass", C_BASS }, { "Funky Bass", C_BASS }, { "Octave Bass", C_BASS },
    { "Soft Pad", C_KEYS }, { "Piano Stabs", C_KEYS }, { "Arpeggio", C_KEYS }, { "Organ", C_KEYS },
    { "Melody A", C_LEAD }, { "Melody B", C_LEAD }, { "Bells", C_LEAD }, { "Synth Lead", C_LEAD },
    { "Riser", C_FX }, { "Sweep", C_FX }, { "Claps", C_FX }, { "Laser Zaps", C_FX },
};
#define NLOOPS ((int)ARRAYSIZE(Loops))
static SCHAR Grid[TRACKS][BARS];         /* -1 empty, else a loop */
static int Chord[BARS];                 /* 0 I, 1 ii, 2 iii, 3 IV, 4 V, 5 vi */
static PCSTR const ChordName[6] = { "I", "ii", "iii", "IV", "V", "vi" };
static int Vol[TRACKS] = { 200, 200, 180, 170, 150, 150 };
static BOOLEAN Mute[TRACKS];
static int Tempo = 112, MusKey = 0, CurLoop = 0;
static PCSTR const KeyName[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static WCHAR ProjPath[260];
static LONG LibScroll;                  /* the library, scrolled with the wheel */
static BOOLEAN Dirty;

/* ------------------------------------------------------------ the synthesizer */
static ULONG Seed = 22222;
static LONG Noise(VOID) { Seed = Seed * 1103515245 + 12345; return (LONG)((Seed >> 16) & 0x7FFF) - 16384; }
static LONG Hz100(int Semi)              /* the frequency x 100 of a note, semitones from middle C */
{
    static const USHORT f[12] = { 26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388 };
    int o = Semi >= 0 ? Semi / 12 : -((11 - Semi) / 12), k = Semi - o * 12;
    LONG v = f[k];
    while (o > 0) { v *= 2; o--; } while (o < 0) { v /= 2; o++; }
    return v;
}
/* one voice's waveform at phase Ph (1024 a turn): 0 sine, 1 square, 2 saw, 3 soft square */
static LONG Wave(int Kind, ULONG Ph)
{
    Ph &= 1023;
    switch (Kind) {
    case 1: return Ph < 512 ? 3000 : -3000;
    case 2: return (LONG)Ph * 6 - 3072;
    case 3: return (GdiSin((LONG)Ph) + GdiSin((LONG)(Ph * 3 & 1023)) / 3) * 3 / 4;
    default: return GdiSin((LONG)Ph) * 3 / 4;
    }
}
/* a note: Kind, semitone, starting at sample T0 for Len samples, at sample t; with an attack and decay */
static LONG Tone(int Kind, int Semi, LONG t, LONG Len, LONG Attack, LONG Sustain)
{
    if (t < 0 || t >= Len) return 0;
    ULONG ph = (ULONG)((LONGLONG)t * Hz100(Semi) * 1024 / (RATE * 100LL));
    LONG env = t < Attack ? t * 256 / MAX(Attack, 1L) : Sustain ? 256 - (t - Attack) * 128 / MAX(Len - Attack, 1L) : 256 - (t - Attack) * 256 / MAX(Len - Attack, 1L);
    return Wave(Kind, ph) * MAX(env, 0L) / 256;
}
static LONG Kick(LONG t) { if (t < 0 || t > 4000) return 0; ULONG ph = (ULONG)(t * 6 + t * 900 / (t + 300)); return GdiSin((LONG)(ph & 1023)) * (4000 - t) / 4000 * 2; }
static LONG Snare(LONG t) { if (t < 0 || t > 3000) return 0; return (Noise() + GdiSin((LONG)((t * 9) & 1023)) * 2) * (3000 - t) / 3000 / 2; }
static LONG Hat(LONG t, LONG L) { if (t < 0 || t > L) return 0; LONG n = Noise(); static LONG prev; LONG hp = n - prev; prev = n; return hp * (L - t) / L / 3; }
static LONG Clap(LONG t) { if (t < 0 || t > 2600) return 0; LONG burst = (t < 300 || (t > 500 && t < 800) || t > 1000) ? 1 : 0; return burst * Noise() * (2600 - t) / 2600 / 2; }
static const int Scale[7] = { 0, 2, 4, 5, 7, 9, 11 };
static int ChordRoot(int c) { return Scale[c % 7]; }
static int ChordNote(int c, int k) { int deg = (c + 2 * k) % 7, oct = (c + 2 * k) / 7; return Scale[deg] + 12 * oct; }   /* k: 0 root, 1 third, 2 fifth */
/* loop L at sample t within its bar (Bar samples long), for chord c */
static LONG LoopSample(int L, LONG t, LONG Bar, int c)
{
    LONG beat = Bar / 4, e8 = Bar / 8, s16 = Bar / 16, v = 0;
    int k = MusKey;
    switch (L) {
    case 0: v = Kick(t % (beat * 2)) + Snare((t - beat) % (beat * 2) + (t < beat ? -999999 : 0)) + Hat(t % e8, e8 / 2); break;      /* rock */
    case 1: v = Kick(t % beat) + Hat((t + e8) % beat, e8) * 2 + (t % (beat * 2) >= beat ? Snare(t % beat) : 0); break;              /* disco */
    case 2: { static const int kk[16] = { 1,0,0,0, 0,0,1,0, 0,0,1,0, 0,0,0,0 }, sn[16] = { 0,0,0,0, 1,0,0,0, 0,0,0,0, 1,0,0,1 }; int i = (int)(t / s16); LONG u = t % s16 + (LONG)0; v = (kk[i] ? Kick(u) : 0) + (sn[i] ? Snare(u) : 0) + Hat(t % e8, e8 / 3); if (i > 0 && kk[i - 1]) v += Kick(u + s16); if (i > 0 && sn[i - 1]) v += Snare(u + s16); break; }
    case 3: { LONG tr = beat / 3; v = Kick(t % (beat * 2)) + (t % (beat * 2) >= beat ? Snare(t % beat) : 0) + Hat(t % tr, tr / 2) * ((t % beat) / tr != 1); break; }
    case 4: { int i = (int)(t / s16); LONG u = t % s16; v = (i >= 8 ? Snare(u) * (i - 6) / 4 : Kick(t % beat)) + Hat(t % e8, e8 / 3); break; }
    case 5: v = Hat(t % s16, s16 * 2 / 3) * ((t / s16) % 4 == 2 ? 3 : 2); break;
    case 6: v = Tone(1, k + ChordRoot(c) - 24, t % e8, e8, 60, 0) / 2 + Tone(0, k + ChordRoot(c) - 24, t % e8, e8, 60, 0); break;
    case 7: { int n = (int)(t / beat); static const int walk[4] = { 0, 1, 2, 1 }; v = Tone(2, k + ChordNote(c, walk[n]) - 24, t % beat, beat, 80, 0) * 2 / 3 + Tone(0, k + ChordNote(c, walk[n]) - 24, t % beat, beat, 80, 0) / 2; break; }
    case 8: { static const int pat[16] = { 0,-1,0,2, -1,0,1,-1, 0,-1,3,-1, 2,-1,1,0 }; int i = (int)(t / s16); if (pat[i] >= 0) { int semi = k + (pat[i] == 3 ? ChordRoot(c) + 12 : ChordNote(c, pat[i])) - 24; v = Tone(1, semi, t % s16, s16, 40, 0) * 2 / 3; } break; }
    case 9: { int n = (int)(t / e8); int semi = k + ChordRoot(c) - 24 + (n & 1 ? 12 : 0); v = Tone(3, semi, t % e8, e8, 40, 0); break; }
    case 10: for (int j = 0; j < 3; j++) v += Tone(0, k + ChordNote(c, j), t, Bar, Bar / 4, 1) / 3; v = v * 2 / 3; break;
    case 11: { if ((t / e8) % 3 == 0 || (t / e8) == 7) for (int j = 0; j < 3; j++) v += Tone(3, k + ChordNote(c, j), t % e8, e8, 30, 0) / 3; break; }
    case 12: { int i = (int)(t / s16); static const int ar[4] = { 0, 1, 2, 1 }; v = Tone(3, k + ChordNote(c, ar[i % 4]) + (i >= 8 ? 12 : 0), t % s16, s16, 30, 0) * 2 / 3; break; }
    case 13: for (int j = 0; j < 3; j++) v += (Tone(1, k + ChordNote(c, j), t, Bar, 200, 1) + Tone(0, k + ChordNote(c, j) + 12, t, Bar, 200, 1)) / 6; break;
    case 14: { static const int m[8] = { 2, 1, 0, 1, 2, 2, 2, -1 }; int i = (int)(t / e8); if (m[i] >= 0) v = Tone(0, k + ChordNote(c, m[i]) + 12, t % e8, e8, 50, 0); break; }
    case 15: { static const int m[8] = { 0, -1, 2, 1, -1, 0, 2, 3 }; int i = (int)(t / e8); if (m[i] >= 0) v = Tone(3, k + (m[i] == 3 ? ChordRoot(c) + 24 : ChordNote(c, m[i]) + 12), t % e8, e8, 50, 0); break; }
    case 16: { int i = (int)(t / beat); v = Tone(0, k + ChordNote(c, i % 3) + 24, t % beat, beat, 10, 0) + Tone(0, k + ChordNote(c, i % 3) + 24 + 19, t % beat, beat, 10, 0) / 3; break; }
    case 17: { static const int m[16] = { 0,-1,-1,1, -1,2,-1,-1, 3,-1,2,-1, 1,-1,0,-1 }; static int last; int i = (int)(t / s16); if (m[i] >= 0) last = m[i]; int semi = k + (last == 3 ? ChordRoot(c) + 24 : ChordNote(c, last) + 12); v = Wave(2, (ULONG)((LONGLONG)(t % (Bar / 2)) * Hz100(semi) * 1024 / (RATE * 100LL))) / 3; break; }
    case 18: v = Noise() * t / Bar / 3 + Wave(0, (ULONG)((LONGLONG)t * t / Bar * 3)) * t / Bar / 2; break;
    case 19: { LONG f = 200 + 1800 * (t < Bar / 2 ? t : Bar - t) / (Bar / 2); static LONG lp; lp += (Noise() - lp) * f / 4000; v = lp / 2; break; }
    case 20: v = (t % (beat * 2) >= beat) ? Clap(t % beat) : 0; break;
    case 21: { LONG u = t % e8; if ((t / e8) % 2 == 0) v = Wave(1, (ULONG)(u * (2000 - u * 1600 / e8) / 100)) * (e8 - u) / e8 / 2; break; }
    }
    return v;
}
/* the song at sample n: every track's loop, mixed; stereo */
static VOID MixSample(ULONG n, LONG Bar, PLONG L, PLONG R)
{
    LONG l = 0, r = 0;
    int b = (int)(n / (ULONG)Bar);
    LONG t = (LONG)(n % (ULONG)Bar);
    if (b < BARS) for (int tr = 0; tr < TRACKS; tr++) {
        if (Mute[tr] || Grid[tr][b] < 0) continue;
        LONG v = LoopSample(Grid[tr][b], t, Bar, Chord[b]) * Vol[tr] / 256;
        static const int pan[TRACKS] = { 128, 100, 160, 90, 170, 128 };
        l += v * (256 - pan[tr]) / 128; r += v * pan[tr] / 128;
    }
    *L = CLAMP(l, -32000L, 32000L); *R = CLAMP(r, -32000L, 32000L);
}
static LONG BarLen(VOID) { return RATE * 60 / Tempo * 4; }
static int LastBar(VOID) { int last = -1; for (int b = 0; b < BARS; b++) for (int t = 0; t < TRACKS; t++) if (Grid[t][b] >= 0) last = b; return last; }

/* ------------------------------------------------------------ playing */
static LONG Snd = -1;
static ULONG PlayAt, PlayEnd, PlayStart;
static BOOLEAN Playing;
static ULONGLONG PlayTick;
static VOID Stop(VOID) { Playing = FALSE; if (Snd >= 0) { AudStreamClose(Snd); Snd = -1; } }
static VOID Play(int FromBar)
{
    Stop();
    int last = LastBar();
    if (last < 0) { PkInfo(&Win, "Music Mixer", "Put some loops in the tracks first: choose a loop on the left, then click the bars of a track."); return; }
    if (!AudStreamOutputRate()) { PkInfo(&Win, "Music Mixer", "There's no sound card to play the song on. You can still export it as a WAV file."); return; }
    Snd = AudStreamOpen(RATE, 2);
    if (Snd < 0) return;
    PlayStart = PlayAt = (ULONG)(FromBar * BarLen()); PlayEnd = (ULONG)((last + 1) * BarLen());
    Playing = TRUE; PlayTick = KeQueryTickCount();
}
static VOID Feed(VOID)
{
    if (!Playing || Snd < 0) return;
    static SHORT buf[2048 * 2];
    LONG bar = BarLen();
    while (PlayAt < PlayEnd && AudStreamQueued(Snd) < RATE / 2) {
        ULONG n = MIN(2048u, PlayEnd - PlayAt);
        for (ULONG i = 0; i < n; i++) { LONG l, r; MixSample(PlayAt + i, bar, &l, &r); buf[i * 2] = (SHORT)l; buf[i * 2 + 1] = (SHORT)r; }
        AudStreamWrite(Snd, buf, n, 2, TRUE);
        PlayAt += n;
    }
    if (PlayAt >= PlayEnd && !AudStreamQueued(Snd)) Stop();
}
static ULONG PlayPos(VOID) { if (!Playing) return 0; ULONG q = Snd >= 0 ? AudStreamQueued(Snd) : 0; return PlayAt > q ? PlayAt - q : 0; }

/* ------------------------------------------------------------ export: a WAV file */
static VOID Exported(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    int last = LastBar();
    if (last < 0) return;
    LONG bar = BarLen();
    ULONG frames = (ULONG)((last + 1) * bar) + RATE;        /* a second at the end for the last notes */
    ULONG bytes = frames * 4;
    PUCHAR o = ExAllocatePoolWithTag(NonPagedPool, bytes + 44, 'xMpA');
    if (!o) { PkError(&Win, "Export", "There isn't enough memory to make the file."); return; }
    memcpy(o, "RIFF", 4); *(PULONG)(o + 4) = bytes + 36; memcpy(o + 8, "WAVEfmt ", 8); *(PULONG)(o + 16) = 16;
    *(PUSHORT)(o + 20) = 1; *(PUSHORT)(o + 22) = 2; *(PULONG)(o + 24) = RATE; *(PULONG)(o + 28) = RATE * 4; *(PUSHORT)(o + 32) = 4; *(PUSHORT)(o + 34) = 16;
    memcpy(o + 36, "data", 4); *(PULONG)(o + 40) = bytes;
    PSHORT d = (PSHORT)(o + 44);
    for (ULONG i = 0; i < frames; i++) { LONG l, r; MixSample(i, bar, &l, &r); if (i >= frames - RATE) { LONG f = (LONG)(frames - i) * 256 / RATE; l = l * f / 256; r = r * f / 256; } d[i * 2] = (SHORT)l; d[i * 2 + 1] = (SHORT)r; }
    NTSTATUS st = IoWriteWholeFile(Path, o, bytes + 44);
    ExFreePool(o);
    if (!NT_SUCCESS(st)) PkError(&Win, "Export", "The file couldn't be written there.");
    else { ShFilesChanged(); CHAR m[120]; _snprintf(m, sizeof(m), "The song was saved: %ld seconds.", (LONG)(frames / RATE)); PkInfo(&Win, "Export", m); }
}

/* ------------------------------------------------------------ projects */
static VOID NewSong(VOID)
{
    memset(Grid, -1, sizeof(Grid));
    static const int prog[BARS] = { 0, 5, 3, 4, 0, 5, 3, 4, 3, 4, 0, 5, 3, 4, 0, 0 };
    memcpy(Chord, prog, sizeof(Chord));
    for (int b = 0; b < 8; b++) { Grid[0][b] = 0; Grid[1][b] = 6; }
    for (int b = 4; b < 8; b++) Grid[2][b] = 10;
    Grid[0][7] = 4;
    Tempo = 112; MusKey = 0; ProjPath[0] = 0; Dirty = FALSE;
    for (int t = 0; t < TRACKS; t++) Mute[t] = FALSE;
}
static BOOLEAN Save(PCWSTR Path)
{
    CHAR o[2000]; ULONG n = 0;
    n += (ULONG)_snprintf(o, sizeof(o), "; Apex Music Mixer song\r\nTempo=%d\r\nKey=%d\r\nChords=", Tempo, MusKey);
    for (int b = 0; b < BARS; b++) n += (ULONG)_snprintf(o + n, sizeof(o) - n, "%d%s", Chord[b], b < BARS - 1 ? "," : "\r\n");
    for (int t = 0; t < TRACKS; t++) {
        n += (ULONG)_snprintf(o + n, sizeof(o) - n, "Track=%d,%d", Vol[t], Mute[t]);
        for (int b = 0; b < BARS; b++) n += (ULONG)_snprintf(o + n, sizeof(o) - n, ",%d", Grid[t][b]);
        n += (ULONG)_snprintf(o + n, sizeof(o) - n, "\r\n");
    }
    NTSTATUS st = IoWriteWholeFile(Path, o, n);
    if (NT_SUCCESS(st)) { wcscpy(ProjPath, Path); Dirty = FALSE; }
    return NT_SUCCESS(st);
}
static LONG Num(PCSTR *p) { LONG v = 0, neg = **p == '-'; if (neg) (*p)++; while (**p >= '0' && **p <= '9') v = v * 10 + (*(*p)++ - '0'); if (**p == ',') (*p)++; return neg ? -v : v; }
static BOOLEAN Open(PCWSTR Path)
{
    PCHAR t = PkReadText(Path, NULL);
    if (!t) return FALSE;
    memset(Grid, -1, sizeof(Grid));
    int tr = 0;
    for (PCHAR l = t; *l; ) {
        PCHAR e = l; while (*e && *e != '\n') e++;
        BOOLEAN end = !*e; *e = 0;
        PCSTR p = strchr(l, '='); if (p) p++;
        if (p && !strncmp(l, "Tempo=", 6)) Tempo = CLAMP((int)Num(&p), 60, 180);
        else if (p && !strncmp(l, "Key=", 4)) MusKey = CLAMP((int)Num(&p), 0, 11);
        else if (p && !strncmp(l, "Chords=", 7)) for (int b = 0; b < BARS; b++) Chord[b] = CLAMP((int)Num(&p), 0, 5);
        else if (p && !strncmp(l, "Track=", 6) && tr < TRACKS) { Vol[tr] = CLAMP((int)Num(&p), 0, 256); Mute[tr] = Num(&p) != 0; for (int b = 0; b < BARS; b++) { LONG v = Num(&p); Grid[tr][b] = (SCHAR)(v >= 0 && v < NLOOPS ? v : -1); } tr++; }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
    wcscpy(ProjPath, Path); Dirty = FALSE;
    return TRUE;
}

/* ------------------------------------------------------------ the window */
static PCSTR const Menus[] = { "File", "Edit", "Play", "Help" };
enum { M_NEW = 1, M_OPEN, M_SAVE, M_SAVEAS, M_EXPORT, M_EXIT, M_CLEARTRACK, M_CLEARALL, M_PLAY, M_STOP, M_HELP, M_ABOUT };
enum { EL_LOOP = 20, EL_GRID = 60, EL_CHORD = 70, EL_MUTE = 90, EL_VOL = 100, EL_PLAY = 110, EL_STOP, EL_TEMPOUP, EL_TEMPODN, EL_KEYUP, EL_KEYDN, EL_EXPORT };
#define LIB_W 160
#define TRK_H 40
#define HEAD_W 110
static RECT LibR(RECT c) { return MakeRect(c.left + 6, c.top + PK_MENU_H + 46, LIB_W, c.bottom - c.top - PK_MENU_H - 52 - PK_STATUS_H); }
static RECT GridR(RECT c) { return MakeRect(c.left + LIB_W + 14, c.top + PK_MENU_H + 72, c.right - c.left - LIB_W - 20, TRACKS * TRK_H); }
static LONG CellW(RECT c) { RECT g = GridR(c); return (g.right - g.left - HEAD_W) / BARS; }
static RECT CellR(RECT c, int t, int b) { RECT g = GridR(c); LONG w = CellW(c); return MakeRect(g.left + HEAD_W + b * w, g.top + t * TRK_H, w, TRK_H); }
static RECT ChordR(RECT c, int b) { RECT g = GridR(c); LONG w = CellW(c); return MakeRect(g.left + HEAD_W + b * w, g.top - 24, w - 1, 20); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    PkPaintMenu(w, s, c, Menus, 4);
    /* the transport */
    LONG y0 = c.top + PK_MENU_H + 8;
    PkButton(w, s, MakeRect(c.left + 6, y0, 70, 28), EL_PLAY, Playing ? "Pause" : "Play", TRUE, TRUE);
    PkButton(w, s, MakeRect(c.left + 82, y0, 70, 28), EL_STOP, "Stop", FALSE, Playing);
    CHAR t[40]; _snprintf(t, sizeof(t), "Tempo: %d", Tempo);
    FontDraw(s, Apxw.FontUiBold, c.left + 170, y0 + 19, t, PK_BLACK);
    PkButton(w, s, MakeRect(c.left + 262, y0 + 2, 24, 24), EL_TEMPODN, "-", FALSE, Tempo > 60);
    PkButton(w, s, MakeRect(c.left + 290, y0 + 2, 24, 24), EL_TEMPOUP, "+", FALSE, Tempo < 180);
    _snprintf(t, sizeof(t), "Key: %s", KeyName[MusKey]);
    FontDraw(s, Apxw.FontUiBold, c.left + 334, y0 + 19, t, PK_BLACK);
    PkButton(w, s, MakeRect(c.left + 400, y0 + 2, 24, 24), EL_KEYDN, "-", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.left + 428, y0 + 2, 24, 24), EL_KEYUP, "+", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 106, y0, 100, 28), EL_EXPORT, "Export WAV...", FALSE, LastBar() >= 0);
    /* the library */
    RECT lib = LibR(c), keep = s->Clip, cl;
    Cl99Sunken(s, lib, PK_WHITE);
    IntersectRect(&cl, &lib, &keep); GdiSetClip(s, &cl);
    LONG y = lib.top + 4 - LibScroll;
    for (int cat = 0; cat < C_COUNT; cat++) {
        FontDraw(s, Apxw.FontUiBold, lib.left + 6, y + 13, CatName[cat], CatColor[cat]);
        y += 18;
        for (int i = 0; i < NLOOPS; i++) if (Loops[i].Cat == cat) {
            RECT r = MakeRect(lib.left + 4, y, lib.right - lib.left - 8, 18);
            if (i == CurLoop) GdiRoundRect(s, r, 3, CatColor[cat], CatColor[cat]);
            GdiRoundRect(s, MakeRect(r.left + 6, r.top + 5, 8, 8), 2, CatColor[cat], CatColor[cat]);
            FontDraw(s, Apxw.FontUi, r.left + 20, r.top + 13, Loops[i].Name, i == CurLoop ? PK_WHITE : PK_BLACK);
            y += 18;
        }
        y += 4;
    }
    GdiSetClip(s, &keep);
    /* the chords along the top, the tracks, the grid */
    RECT g = GridR(c);
    FontDraw(s, Apxw.FontUiBold, g.left, g.top - 10, "Chords:", PK_BLACK);
    for (int b = 0; b < BARS; b++) {
        RECT r = ChordR(c, b);
        GdiRoundRect(s, r, 3, w->Hot == EL_CHORD + b ? RGB(255, 250, 210) : RGB(250, 250, 246), RGB(226, 226, 216));
        GdiRoundFrame(s, r, 3, RGB(160, 160, 150));
        PkCentered(s, Apxw.FontUi, r, ChordName[Chord[b]], PK_BLACK);
    }
    for (int tr = 0; tr < TRACKS; tr++) {
        RECT h = MakeRect(g.left, g.top + tr * TRK_H, HEAD_W - 4, TRK_H - 2);
        GdiGradientRect(s, h, RGB(236, 240, 248), RGB(206, 214, 230));
        CHAR n[16]; _snprintf(n, sizeof(n), "Track %d", tr + 1);
        FontDraw(s, Apxw.FontUiBold, h.left + 6, h.top + 15, n, PK_BLACK);
        PkButton(w, s, MakeRect(h.left + 4, h.top + 20, 20, 16), EL_MUTE + tr, Mute[tr] ? "M" : "m", FALSE, TRUE);
        RECT vs = MakeRect(h.left + 30, h.top + 22, h.right - h.left - 36, 12);
        GdiFillRect(s, MakeRect(vs.left, vs.top + 4, vs.right - vs.left, 3), RGB(140, 140, 150));
        LONG vx = vs.left + Vol[tr] * (vs.right - vs.left - 6) / 256;
        GdiRoundRect(s, MakeRect(vx, vs.top, 6, 12), 2, RGB(250, 250, 250), RGB(180, 180, 190));
        for (int b = 0; b < BARS; b++) {
            RECT r = CellR(c, tr, b);
            GdiFillRect(s, r, (b / 4) & 1 ? RGB(236, 236, 230) : RGB(248, 248, 244));
            GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), RGB(210, 210, 200));
            GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), RGB(210, 210, 200));
            int L = Grid[tr][b];
            if (L >= 0) {
                ULONG col = Mute[tr] ? RGB(170, 170, 170) : CatColor[Loops[L].Cat];
                BOOLEAN cont = b > 0 && Grid[tr][b - 1] == L, more = b < BARS - 1 && Grid[tr][b + 1] == L;
                RECT k = MakeRect(r.left + (cont ? 0 : 2), r.top + 3, r.right - r.left - (cont ? 0 : 2) - (more ? 0 : 3), r.bottom - r.top - 7);
                GdiRoundRect(s, k, cont || more ? 0 : 4, col, RGB(GetR(col) * 3 / 4, GetG(col) * 3 / 4, GetB(col) * 3 / 4));
                if (!cont) { RECT tc; IntersectRect(&tc, &k, &keep); GdiSetClip(s, &tc); FontDraw(s, Apxw.FontSmall, k.left + 3, k.top + 12, Loops[L].Name, PK_WHITE); GdiSetClip(s, &keep); }
                /* a little wave drawn along it */
                for (LONG x = k.left + 2; x < k.right - 2; x += 2) { LONG a = (LONG)((x * 37 + L * 91) % 9) - 4; GdiFillRect(s, MakeRect(x, k.top + 20 - MAX(1L, a < 0 ? -a : a), 1, 2 * MAX(1L, a < 0 ? -a : a)), ARGB(120, 255, 255, 255)); }
            }
        }
    }
    /* the play head */
    if (Playing) { LONG pos = (LONG)((ULONGLONG)PlayPos() * CellW(c) / (ULONG)BarLen()); GdiFillRect(s, MakeRect(g.left + HEAD_W + pos, g.top - 26, 2, TRACKS * TRK_H + 26), RGB(220, 30, 30)); }
    PkWrap(s, Apxw.FontUi, g.left, g.bottom + 12, g.right - g.left, "Choose a loop on the left, then click (or drag along) the bars of a track to paint it in. Click a painted bar to clear it. "
           "Click a chord to change it: the bass, keys and melodies follow the chords.", RGB(80, 80, 90));
    CHAR a[60], b2[80];
    int last = LastBar();
    _snprintf(a, sizeof(a), "%d bars", last + 1);
    LONG secs = (last + 1) * BarLen() / RATE;
    _snprintf(b2, sizeof(b2), "%ld:%02ld long%s", secs / 60, secs % 60, Dirty ? "  (changed)" : "");
    PCSTR parts[] = { a, b2 }; LONG wd[] = { 100, -1 };
    PkPaintStatus(s, c, parts, wd, 2);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = PkHitMenu(c, Menus, 4, x, y);
    if (m) return m;
    RECT r;
    LONG y0 = c.top + PK_MENU_H + 8;
    r = MakeRect(c.left + 6, y0, 70, 28); if (PtInRect(&r, x, y)) return EL_PLAY;
    r = MakeRect(c.left + 82, y0, 70, 28); if (PtInRect(&r, x, y)) return EL_STOP;
    r = MakeRect(c.left + 262, y0 + 2, 24, 24); if (PtInRect(&r, x, y)) return EL_TEMPODN;
    r = MakeRect(c.left + 290, y0 + 2, 24, 24); if (PtInRect(&r, x, y)) return EL_TEMPOUP;
    r = MakeRect(c.left + 400, y0 + 2, 24, 24); if (PtInRect(&r, x, y)) return EL_KEYDN;
    r = MakeRect(c.left + 428, y0 + 2, 24, 24); if (PtInRect(&r, x, y)) return EL_KEYUP;
    r = MakeRect(c.right - 106, y0, 100, 28); if (PtInRect(&r, x, y)) return EL_EXPORT;
    RECT lib = LibR(c);
    if (PtInRect(&lib, x, y)) {
        LONG yy = lib.top + 4 - LibScroll;
        for (int cat = 0; cat < C_COUNT; cat++) { yy += 18; for (int i = 0; i < NLOOPS; i++) if (Loops[i].Cat == cat) { if (y >= yy && y < yy + 18) return EL_LOOP + i; yy += 18; } yy += 4; }
        return 0;
    }
    for (int b = 0; b < BARS; b++) { r = ChordR(c, b); if (PtInRect(&r, x, y)) return EL_CHORD + b; }
    RECT g = GridR(c);
    for (int tr = 0; tr < TRACKS; tr++) {
        RECT h = MakeRect(g.left, g.top + tr * TRK_H, HEAD_W - 4, TRK_H - 2);
        r = MakeRect(h.left + 4, h.top + 20, 20, 16); if (PtInRect(&r, x, y)) return EL_MUTE + tr;
        r = MakeRect(h.left + 28, h.top + 18, h.right - h.left - 30, 20); if (PtInRect(&r, x, y)) return EL_VOL + tr;
    }
    r = MakeRect(g.left + HEAD_W, g.top, CellW(c) * BARS, TRACKS * TRK_H); if (PtInRect(&r, x, y)) return EL_GRID;
    return 0;
}
static int PaintTo = -2;                /* while dragging along a track: what's being painted (-1 clearing) */
static VOID CellAt(RECT c, LONG x, LONG y, int *T, int *B) { RECT g = GridR(c); *T = (int)((y - g.top) / TRK_H); *B = (int)((x - g.left - HEAD_W) / MAX(CellW(c), 1L)); }
static VOID Opened(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !Open(Path)) PkError(&Win, "Open", "That song couldn't be opened."); ShInvalidateWindow(&Win); }
static VOID Saved(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path && !Save(Path)) PkError(&Win, "Save", "The song couldn't be saved there."); ShInvalidateWindow(&Win); }
static int Selected = -1;               /* the track picked for Edit, Clear Track */
static VOID Command(PSHWINDOW w, int Cmd)
{
    WCHAR d[260]; ShGetUserFolder(L"Music", d, ARRAYSIZE(d), TRUE);
    switch (Cmd) {
    case M_NEW: Stop(); NewSong(); break;
    case M_OPEN: ShFileDialogEx(w, FALSE, "Open a Song", d, L"", L".amx", "Music Mixer songs (.amx)", Opened, NULL); break;
    case M_SAVE: if (ProjPath[0]) { Save(ProjPath); break; } /* fall through */
    case M_SAVEAS: ShFileDialogEx(w, TRUE, "Save the Song", d, L"My Song.amx", L".amx", NULL, Saved, NULL); break;
    case M_EXPORT: ShFileDialogEx(w, TRUE, "Export a WAV File", d, L"My Song.wav", L".wav", "Wave sound (.wav)", Exported, NULL); break;
    case M_EXIT: ShRequestClose(w); return;
    case M_CLEARTRACK: if (Selected >= 0) { memset(Grid[Selected], -1, BARS); Dirty = TRUE; } break;
    case M_CLEARALL: memset(Grid, -1, sizeof(Grid)); Dirty = TRUE; break;
    case M_PLAY: if (Playing) Stop(); else Play(0); break;
    case M_STOP: Stop(); break;
    case M_HELP: PkInfo(w, "Music Mixer Help",
        "1. Choose a loop in the library on the left: drums, bass, keys, lead and effects.\n2. Click a bar of a track to paint the loop in; drag along the track for more bars. Click a painted bar to clear it.\n"
        "3. Click a chord along the top to change it (I, ii, iii, IV, V, vi): the bass, keys and melodies follow.\n4. Set the tempo and the key; each track has a volume slider and a mute button (m).\n"
        "5. Play to listen, and Export WAV to make a sound file of the song."); break;
    case M_ABOUT: PkAbout(w, "Apex Music Mixer", "1.0", "Make songs from loops."); break;
    }
    ShInvalidateWindow(w);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (id >= PK_MENU && id < PK_MENU + 4) {
        SH_MENU_ITEM m[10]; ULONG n = 0;
        switch (id - PK_MENU) {
        case 0: m[n++] = (SH_MENU_ITEM){ "New Song", M_NEW }; m[n++] = (SH_MENU_ITEM){ "Open...", M_OPEN }; m[n++] = (SH_MENU_ITEM){ "Save", M_SAVE }; m[n++] = (SH_MENU_ITEM){ "Save As...", M_SAVEAS };
                m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Export WAV...", M_EXPORT, LastBar() < 0 }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Exit", M_EXIT }; break;
        case 1: m[n++] = (SH_MENU_ITEM){ "Clear the Selected Track", M_CLEARTRACK, Selected < 0 }; m[n++] = (SH_MENU_ITEM){ "Clear Everything", M_CLEARALL }; break;
        case 2: m[n++] = (SH_MENU_ITEM){ Playing ? "Stop\tSpace" : "Play\tSpace", M_PLAY }; break;
        default: m[n++] = (SH_MENU_ITEM){ "Help Topics\tF1", M_HELP }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "About Music Mixer", M_ABOUT }; break;
        }
        PkOpenMenu(w, Menus, id - PK_MENU, m, n);
        return;
    }
    if (id >= EL_LOOP && id < EL_LOOP + NLOOPS) {
        CurLoop = id - EL_LOOP;
        /* a taste of the loop: one bar */
        if (!Playing && AudStreamOutputRate()) {
            LONG bar = BarLen(); static SHORT buf[RATE * 60 / 60 * 4 * 2 + 64];
            ULONG n = (ULONG)MIN((LONG)(ARRAYSIZE(buf) / 2), bar);
            for (ULONG i = 0; i < n; i++) { LONG v = CLAMP(LoopSample(CurLoop, (LONG)i, bar, 0) * 200 / 256, -32000L, 32000L); buf[i * 2] = buf[i * 2 + 1] = (SHORT)v; }
            if (Snd < 0) Snd = AudStreamOpen(RATE, 2);
            if (Snd >= 0) AudStreamWrite(Snd, buf, n, 2, TRUE);
        }
    }
    else if (id >= EL_CHORD && id < EL_CHORD + BARS) { Chord[id - EL_CHORD] = (Chord[id - EL_CHORD] + 1) % 6; Dirty = TRUE; }
    else if (id >= EL_MUTE && id < EL_MUTE + TRACKS) { Mute[id - EL_MUTE] = !Mute[id - EL_MUTE]; Selected = id - EL_MUTE; }
    else if (id >= EL_VOL && id < EL_VOL + TRACKS) { RECT g = GridR(c); LONG l = g.left + 30, r = g.left + HEAD_W - 10; Vol[id - EL_VOL] = CLAMP((x - l) * 256 / MAX(r - l, 1L), 0L, 256L); Selected = id - EL_VOL; Dirty = TRUE; }
    else if (id == EL_GRID && PaintTo == -2) { int t, b; CellAt(c, x, y, &t, &b); if (t >= 0 && t < TRACKS && b >= 0 && b < BARS) { Grid[t][b] = (SCHAR)(Grid[t][b] == CurLoop ? -1 : CurLoop); Selected = t; Dirty = TRUE; } }
    else if (id == EL_PLAY) Command(w, M_PLAY);
    else if (id == EL_STOP) Stop();
    else if (id == EL_TEMPOUP) Tempo = MIN(180, Tempo + 4);
    else if (id == EL_TEMPODN) Tempo = MAX(60, Tempo - 4);
    else if (id == EL_KEYUP) MusKey = (MusKey + 1) % 12;
    else if (id == EL_KEYDN) MusKey = (MusKey + 11) % 12;
    else if (id == EL_EXPORT) Command(w, M_EXPORT);
    PaintTo = -2;
    ShInvalidateWindow(w);
}
static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    RECT c = ShClientRect(w);
    if (id >= EL_VOL && id < EL_VOL + TRACKS) { Click(w, id, x, y, FALSE); return; }
    if (id != EL_GRID) return;
    int t, b; CellAt(c, x, y, &t, &b);
    static int track;
    if (Phase == DRAG_BEGIN) { if (t < 0 || t >= TRACKS || b < 0 || b >= BARS) return; track = t; PaintTo = Grid[t][b] == CurLoop ? -1 : CurLoop; }
    if (PaintTo == -2) return;
    if (b >= 0 && b < BARS) { Grid[track][b] = (SCHAR)PaintTo; Dirty = TRUE; Selected = track; }
    if (Phase == DRAG_END) PaintTo = -3;     /* (so the click that ends the drag doesn't undo it) */
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ch == ' ') Command(w, M_PLAY);
    else if (k->Code == 0x3B) Command(w, M_HELP);
    else if (k->Code == 0x01) Stop();
}
static VOID Wheel(PSHWINDOW w, LONG d)
{
    RECT lib = LibR(ShClientRect(w));
    LONG full = C_COUNT * 22 + NLOOPS * 18 + 8, maxs = MAX(0L, full - (lib.bottom - lib.top));
    LibScroll = CLAMP(LibScroll - d * 36, 0L, maxs);
    ShInvalidateWindow(w);
}
static VOID Tick(PSHWINDOW w)
{
    if (Playing) { Feed(); static ULONGLONG last; if (KeQueryTickCount() - last > 50) { last = KeQueryTickCount(); ShInvalidateWindow(w); } }
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); Stop(); return TRUE; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"MUSICMIX.AIM"); Icon16 = PkIcon(Args, L"MUSICM16.AIM");
        NewSong();
        Win.Title = "Apex Music Mixer"; Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        LONG W = MIN(780L, wa.right - wa.left - 10), H = MIN(500L, wa.bottom - wa.top - 10);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.MinW = 700; Win.MinH = 480;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Drag = Drag; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick; Win.QueryClose = QueryClose; Win.MenuCommand = Command;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    if (Args->Document && Args->Document[0] && PkExt(Args->Document, L".amx")) Open(Args->Document);
    return STATUS_SUCCESS;
}
