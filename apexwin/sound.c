/*
 * sound.c - system sounds: the event table, sound schemes, the master volume
 * and the "Sound" window where you choose them (Windows' mmsys.cpl).
 *
 * Every event has a .WAV per scheme under \SystemRoot\MEDIA\<scheme>; a scheme
 * may leave an event silent. Each event can also borrow the sound of another
 * scheme, which turns the scheme name into "... (modified)", like Windows.
 * Sounds are read on first use and kept, so playing one never waits for the
 * disc again. Settings live in the [Sounds] section of settings.ini.
 */
#include "shell.h"

/* the schemes, by number (kept in settings.ini): 3 is "No Sounds" and stays 3, so the family schemes
   of Milestone 27 come after it. Milestone 38's schemes took the places of Calm (1) and Retro (2) and
   follow Kid's Toy (6); each has its own startup sound */
#define SCHEME_COUNT    11
#define SCHEME_ORIGINAL 0
#define SCHEME_FLUENT   2                   /* Classic Y2K: Apex99's sounds (slot 2, MEDIA\\APEX99) */
#define SCHEME_KIDSTOY  6                   /* the default: Kid's Toy, ApexOS 2003's own (slot 6, MEDIA\\PLAY) */
#define SCHEME_METRO15  8                   /* Apex Plus's */
#define SRC_NONE        3                   /* "(None)" */
#define IsFileScheme(i) ((i) < SCHEME_COUNT && (i) != SRC_NONE)
#define SRC_CUSTOM      12                  /* Apex99: a .WAV of your own choosing (Custom[event]) */

typedef struct _SND_EVENT {
    PCSTR Name;                 /* shown in the Sound window */
    PCWSTR File;                /* MEDIA\<scheme>\<File>.WAV */
    PCSTR Group;                /* the first event of a group carries its heading */
} SND_EVENT;

static const SND_EVENT Events[SND_COUNT] = {
    { "Start ApexOS 2003", L"STARTUP", NULL },           /* fixed: not in the list (see ShPlaySound) */
    { "Exit ApexOS 2003", L"SHUTDOWN", "ApexOS 2003" },
    { "Critical Stop", L"CRITICAL", NULL },
    { "Exclamation", L"EXCLAIM", NULL },
    { "Asterisk", L"ASTERISK", NULL },
    { "Question", L"QUESTION", NULL },
    { "Default Beep", L"DING", NULL },
    { "Notification", L"NOTIFY", NULL },
    { "Empty Garbage Bin", L"RECYCLE", "Computer" },
    { "Start Navigation", L"NAVIGATE", NULL },
    { "Minimize", L"MINIMIZE", "Windows" },
    { "Maximize", L"MAXIMIZE", NULL },
    { "Restore Down", L"RESTORE", NULL },
    { "Menu Popup", L"MENU", NULL },
    { "Open Program", L"OPEN", NULL },
    { "Close Program", L"CLOSE", NULL },
    { "ApexOS 2003 Logon", L"LOGON", NULL },
    { "ApexOS 2003 Logoff", L"LOGOFF", NULL },
};

/* the order the Sound window lists them in (the startup sound isn't one you can change) */
static const UCHAR Order[] = {
    SND_SHUTDOWN, SND_LOGOFF, SND_LOGON, SND_CRITICAL, SND_EXCLAIM, SND_ASTERISK, SND_QUESTION, SND_DING, SND_NOTIFY,
    SND_RECYCLE, SND_NAVIGATE, SND_MINIMIZE, SND_MAXIMIZE, SND_RESTORE, SND_MENU, SND_OPEN, SND_CLOSE,
};
#define LISTED ARRAYSIZE(Order)
static ULONG PosOf(ULONG Ev) { for (ULONG i = 0; i < LISTED; i++) if (Order[i] == Ev) return i; return 0; }

#define MEDIA_DIR L"\\SystemRoot\\MEDIA\\"
static const struct { PCSTR Name; PCWSTR Folder; } Schemes[SCHEME_COUNT] = {
    { "ApexOS Original", MEDIA_DIR L"APEX" }, { "Space", MEDIA_DIR L"SPACE" }, { "Classic Y2K", MEDIA_DIR L"APEX99" },
    { "No Sounds", NULL }, { "Fluent (Default)", MEDIA_DIR L"FLUENT" }, { "Metro", MEDIA_DIR L"METRO" },
    { "ApexOS 2003 Default", MEDIA_DIR L"PLAY" }, { "Aero", MEDIA_DIR L"AERO" }, { "Metro 2015", SH_PLUS_FOLDER L"\\Sounds" },
    { "Underwater", MEDIA_DIR L"SEA" }, { "Field", MEDIA_DIR L"FIELD" },
};

/* is the scheme there to pick? (Metro 2015 comes with Apex Plus's themes) */
static BOOLEAN SchemeOffered(ULONG i) { return i == 2 || i == 3 || i == 6; }   /* (ApexOS 2003: Kid's Toy's, Classic Y2K's, or none) */

/* which scheme's file each event plays (SRC_NONE = silent) */
static UCHAR Map[SND_COUNT];
static ULONG OwnScheme(VOID);
static ULONG SchemeBase;                    /* the scheme last picked as a whole */
static BOOLEAN StartupSound = TRUE;
static ULONG Volume = 90;                   /* percent */
static BOOLEAN Muted;

static struct { PVOID Data; ULONG Size; BOOLEAN Tried; } Cache[SCHEME_COUNT][SND_COUNT];
static WCHAR Custom[SND_COUNT][128];        /* SRC_CUSTOM's file, per event */
static struct { PVOID Data; ULONG Size; BOOLEAN Tried; } CustomCache[SND_COUNT];

/* ------------------------------------------------------------ engine */
static VOID ApplySchemeToMap(ULONG Scheme, UCHAR *Out)
{
    for (ULONG i = 0; i < SND_COUNT; i++) Out[i] = (UCHAR)(IsFileScheme(Scheme) ? Scheme : SRC_NONE);
    /* the windows themselves make no sound (they can be given one), as in Apex99 */
    if (Scheme == SCHEME_FLUENT || Scheme == SCHEME_KIDSTOY) {
        static const UCHAR quiet[] = { SND_OPEN, SND_CLOSE, SND_MINIMIZE, SND_MAXIMIZE, SND_MENU, SND_RESTORE };
        for (ULONG k = 0; k < ARRAYSIZE(quiet); k++) Out[quiet[k]] = SRC_NONE;
    }
}

static BOOLEAN LoadSound(ULONG Src, ULONG Ev, PVOID *Data, PULONG Size)
{
    if (Src == SRC_CUSTOM && Ev < SND_COUNT) {
        if (!CustomCache[Ev].Tried) {
            CustomCache[Ev].Tried = TRUE;
            PVOID d;
            ULONG n;
            if (Custom[Ev][0] && NT_SUCCESS(IoReadWholeFile(Custom[Ev], &d, &n))) { CustomCache[Ev].Data = d; CustomCache[Ev].Size = n; }
        }
        *Data = CustomCache[Ev].Data;
        *Size = CustomCache[Ev].Size;
        return *Data != NULL;
    }
    if (!IsFileScheme(Src) || Ev >= SND_COUNT) return FALSE;
    if (!SchemeOffered(Src)) return FALSE;          /* not looked for (or remembered missing) until Apex Plus is there */
    if (!Cache[Src][Ev].Tried) {
        Cache[Src][Ev].Tried = TRUE;
        WCHAR path[128];
        _snwprintf(path, ARRAYSIZE(path), L"%s\\%s.WAV", Schemes[Src].Folder, Events[Ev].File);
        PVOID d;
        ULONG n;
        if (Ev == SND_STARTUP && Src == SCHEME_ORIGINAL) {      /* ApexOS Original's: the boot module copy */
            Cache[Src][Ev].Data = Apxw.StartupWave;
            Cache[Src][Ev].Size = Apxw.StartupWaveSize;
        } else if (NT_SUCCESS(IoReadWholeFile(path, &d, &n))) { Cache[Src][Ev].Data = d; Cache[Src][Ev].Size = n; }
    }
    *Data = Cache[Src][Ev].Data;
    *Size = Cache[Src][Ev].Size;
    return *Data != NULL;
}

/* does this scheme have a file for the event? (the files are fixed, so the answer is too) */
static BOOLEAN HasSound(ULONG Src, ULONG Ev)
{
    PVOID d;
    ULONG n;
    return LoadSound(Src, Ev, &d, &n);
}

static VOID PlayFrom(ULONG Src, ULONG Ev)
{
    PVOID d;
    ULONG n;
    if (Muted || !Apxw.WaveDevice || !LoadSound(Src, Ev, &d, &n)) return;
    if (Ev == SND_STARTUP || Ev == SND_SHUTDOWN || Ev == SND_LOGON || Ev == SND_LOGOFF)
        DbgPrint("Sound: %s (%s, %u KB)\n", Events[Ev].Name, Schemes[Src].Name, n / 1024);
    ApxwPlaySound(d, n, 256);
}

/* where the startup sound comes from: the scheme picked last (as a whole), or ApexOS Original's if
   that scheme has none here (Metro 2015 without Apex Plus) */
static ULONG StartupSource(VOID)
{
    ULONG s = Map[SND_STARTUP];
    if (s == SRC_NONE) return SRC_NONE;
    return IsFileScheme(s) && HasSound(s, SND_STARTUP) ? s : SCHEME_ORIGINAL;
}

VOID ShPlaySound(SH_SOUND Event)
{
    if ((ULONG)Event >= SND_COUNT) return;
    if (Event == SND_STARTUP) {                     /* the scheme's own (Milestone 38); "Play ApexOS Startup sound" turns it off */
        if (StartupSound) PlayFrom(StartupSource(), SND_STARTUP);
        return;
    }
    PlayFrom(Map[Event], Event);
}

/* how long the event's sound lasts, for the shutdown screen */
ULONG ShSoundLengthMs(SH_SOUND Event)
{
    PVOID d;
    ULONG n;
    if (Muted || !Apxw.WaveDevice || (ULONG)Event >= SND_COUNT || !LoadSound(Event == SND_STARTUP ? StartupSource() : Map[Event], Event, &d, &n) || n < 44) return 0;
    PUCHAR w = d;
    ULONG byteRate = *(PULONG)(w + 28);
    return byteRate ? (ULONG)((ULONGLONG)(n - 44) * 1000 / byteRate) : 0;
}

static VOID PushVolume(VOID)
{
    if (!Apxw.WaveDevice) return;
    ULONG v = Muted ? 0 : Volume * 256 / 100;
    IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_SET_VOLUME, &v, sizeof(v), NULL, 0, NULL);
}

ULONG ShGetVolume(VOID) { return Volume; }
BOOLEAN ShGetMute(VOID) { return Muted; }
BOOLEAN ShSoundAvailable(VOID) { return Apxw.WaveDevice != NULL; }
VOID ShSetVolume(ULONG Percent) { Volume = MIN(Percent, 100u); PushVolume(); }
VOID ShSetMute(BOOLEAN Mute) { Muted = Mute; PushVolume(); }

static ULONG MatchingScheme(const UCHAR *M)
{
    for (ULONG s = 0; s < SCHEME_COUNT; s++) {
        UCHAR ref[SND_COUNT];
        ApplySchemeToMap(s, ref);
        BOOLEAN same = TRUE;
        for (ULONG i = 0; i < SND_COUNT && same; i++) {
            if (i == SND_STARTUP) continue;
            /* an event the scheme has no file for counts as silent either way */
            if (M[i] == SRC_CUSTOM) { same = FALSE; break; }
            BOOLEAN a = M[i] != SRC_NONE && HasSound(M[i], i), b = ref[i] != SRC_NONE && HasSound(ref[i], i);
            same = a == b && (!a || M[i] == ref[i]);
        }
        if (same) return s;
    }
    return 0xFFFFFFFF;
}

/* ------------------------------------------------------------ settings */
BOOLEAN ShSoundSetting(PCSTR Key, PCSTR Value)
{
    ULONG v = 0;
    for (PCSTR q = Value; *q >= '0' && *q <= '9'; q++) v = v * 10 + (*q - '0');
    if (!_stricmp(Key, "SoundScheme")) { SchemeBase = MIN(v, (ULONG)SCHEME_COUNT - 1); ApplySchemeToMap(SchemeBase, Map); }
    else if (!_stricmp(Key, "SoundMap")) {          /* one digit per event, after SoundScheme */
        for (ULONG i = 0; i < SND_COUNT && Value[i] >= '0' && Value[i] <= '0' + SRC_CUSTOM; i++) Map[i] = (UCHAR)(Value[i] - '0');
    }
    else if (!_strnicmp(Key, "SoundFile", 9)) {       /* SoundFile<event>=path, for SRC_CUSTOM */
        ULONG ev = 0;
        for (PCSTR q = Key + 9; *q >= '0' && *q <= '9'; q++) ev = ev * 10 + (*q - '0');
        if (ev < SND_COUNT) {
            ULONG n = 0;
            for (PCSTR q = Value; *q && n + 1 < ARRAYSIZE(Custom[ev]); q++) Custom[ev][n++] = (WCHAR)(UCHAR)*q;
            Custom[ev][n] = 0;
            CustomCache[ev].Tried = FALSE;
        }
    }
    else if (!_stricmp(Key, "StartupSound")) StartupSound = v != 0;
    else if (!_stricmp(Key, "Volume")) Volume = MIN(v, 100u);
    else if (!_stricmp(Key, "Mute")) Muted = v != 0;
    else return FALSE;
    return TRUE;
}

ULONG ShSoundWriteSettings(PCHAR Out, ULONG Size)
{
    CHAR map[SND_COUNT + 1];
    for (ULONG i = 0; i < SND_COUNT; i++) map[i] = (CHAR)('0' + Map[i]);
    map[SND_COUNT] = 0;
    ULONG m = MatchingScheme(Map);
    ULONG n = (ULONG)_snprintf(Out, Size, "[Sounds]\r\nSoundScheme=%u\r\nSchemeName=%s\r\nSoundMap=%s\r\nStartupSound=%u\r\n"
                            "Volume=%u\r\nMute=%u\r\n", SchemeBase, m < SCHEME_COUNT ? Schemes[m].Name : "modified", map,
                            StartupSound ? 1 : 0, Volume, Muted ? 1 : 0);
    for (ULONG i = 0; i < SND_COUNT && n < Size; i++)
        if (Map[i] == SRC_CUSTOM && Custom[i][0]) {
            CHAR p[200];
            ShUtf16ToUtf8(p, sizeof(p), Custom[i], (ULONG)wcslen(Custom[i]));
            n += (ULONG)_snprintf(Out + n, Size - n, "SoundFile%u=%s\r\n", i, p);
        }
    return n;
}

/* call after settings.ini was read and the wave device opened */
VOID ShSoundsInitialize(VOID) { PushVolume(); }

VOID ShSoundsDefaults(VOID) { SchemeBase = SCHEME_KIDSTOY; ApplySchemeToMap(SCHEME_KIDSTOY, Map); }

/* Milestone 27: a theme family's own scheme, used when a theme is picked - unless the sounds were
   chosen by hand (not one scheme as it comes) or are off */
VOID ShSoundsForTheme(ULONG Theme)
{
    if (Theme >= SH_THEME_COUNT) return;
    ULONG Style = ShThemes[Theme].Style;
    ULONG want = Style == STYLE_FLUENT ? SCHEME_FLUENT : Style == STYLE_METRO ? 5 : Style == STYLE_LUNA ? 6 : Style == STYLE_CLASSIC ? 2 : 7;
    if (Style == STYLE_METRO && ShThemes[Theme].Look == LOOK_METRO10 && SchemeOffered(SCHEME_METRO15)) want = SCHEME_METRO15;   /* Metro 2015's look */
    ULONG m = MatchingScheme(Map);
    /* hand-picked, No Sounds, or a scheme that isn't a family's (Original, Space, Underwater, Field): left alone */
    if (m >= SCHEME_COUNT || m == SRC_NONE || m == SCHEME_ORIGINAL || m == 1 || m == 9 || m == 10 || m == want) return;
    SchemeBase = want;
    ApplySchemeToMap(want, Map);
    DbgPrint("Sound: the %s scheme, with the theme\n", Schemes[want].Name);
}

/* ------------------------------------------------------------ small drawings shared with the taskbar */
VOID ShDrawSpeaker(PSURFACE s, LONG x, LONG y, ULONG Color, BOOLEAN Muted, ULONG Waves)
{
    /* a 16x16 speaker: a box, a cone, and arcs for the volume */
    GdiFillRect(s, MakeRect(x + 1, y + 5, 4, 6), Color);
    for (LONG i = 0; i < 5; i++) GdiFillRect(s, MakeRect(x + 5 + i, y + 5 - i, 1, 6 + 2 * i), Color);
    if (Muted) {
        for (LONG d = 0; d < 2; d++) {
            GdiLine(s, x + 11 + d, y + 5, x + 15 + d, y + 10, RGB(220, 50, 40));
            GdiLine(s, x + 15 + d, y + 5, x + 11 + d, y + 10, RGB(220, 50, 40));
        }
        return;
    }
    for (ULONG w = 0; w < Waves && w < 3; w++) {
        LONG r = 3 + (LONG)w * 3;
        for (LONG a = -r + 1; a < r; a++) {         /* a ")" arc */
            LONG dx = 0;
            while ((dx + 1) * (dx + 1) + a * a <= r * r) dx++;
            GdiFillRect(s, MakeRect(x + 10 + dx - 1, y + 8 + a, 1, 1), Color);
        }
    }
}

VOID ShDrawCombo(PSURFACE s, RECT r, PCSTR Text, BOOLEAN Hot, BOOLEAN Enabled)
{
    GdiGradientRect(s, r, Hot && Enabled ? RGB(248, 252, 255) : RGB(252, 252, 252), Hot && Enabled ? RGB(226, 240, 252) : RGB(236, 236, 236));
    GdiRoundFrame(s, r, 2, Hot && Enabled ? ShColors.SelBorder : RGB(172, 172, 172));
    RECT clip = s->Clip, tc;
    if (IntersectRect(&tc, &clip, &(RECT){ r.left + 2, r.top, r.right - 22, r.bottom })) {
        GdiSetClip(s, &tc);
        FontDraw(s, Apxw.FontUi, r.left + 7, r.top + (r.bottom - r.top) / 2 + 5, Text, Enabled ? RGB(16, 16, 16) : RGB(150, 150, 150));
        GdiSetClip(s, &clip);
    }
    GdiFillRect(s, MakeRect(r.right - 20, r.top + 4, 1, r.bottom - r.top - 8), RGB(200, 200, 200));
    LONG ax = r.right - 14, ay = r.top + (r.bottom - r.top) / 2 - 1;
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(ax + i, ay + i, 7 - 2 * i, 1), Enabled ? RGB(60, 60, 60) : RGB(160, 160, 160));
}

/* ================================================================ Sounds and Multimedia Properties
 * Windows 2000's: three tabs. Sounds - the events (a speaker beside each that has a sound), the Name of the
 * selected one's sound with Browse... and a play button, the Scheme, and the Sound Volume with "Show volume
 * control on the taskbar". Audio - the playback and recording devices. Hardware - the sound devices. */
SHWINDOW SoundsWindow;

#define FACE   ShY2kFace
#define BLACK  RGB(0, 0, 0)
#define WHITE  RGB(255, 255, 255)
#define SHADOW RGB(128, 128, 128)

enum { SM_SOUNDS, SM_AUDIO, SM_HARDWARE, SM_COUNT };
static PCSTR const TabNames[SM_COUNT] = { "Sounds", "Audio", "Hardware" };
enum {
    EL_TAB = EL_FIRST, EL_SCHEME = EL_FIRST + 8, EL_NAME, EL_BROWSE, EL_TEST, EL_VOLUME, EL_TRAY, EL_OK, EL_CANCEL, EL_APPLY,
    EL_LIST, EL_DEVPROPS,
};
enum { CMD_SCHEME = 100, CMD_FILE = 200 };

#define ROW_H 17
static int Page;
static UCHAR Pending[SND_COUNT];
static WCHAR PendingCustom[SND_COUNT][128];
static ULONG PendingBase;
static ULONG OwnScheme(VOID) { return PendingBase == SCHEME_FLUENT ? SCHEME_FLUENT : SCHEME_KIDSTOY; }   /* where the Name list's files are */
static BOOLEAN PendingTray, Dirty;
static ULONG SelEvent = SND_CRITICAL;
static LONG ListTop;                        /* the first row shown */
static PVOID PreviewData;                   /* a file played from the window, kept while it plays */

/* the files the Name list offers: the .WAVs in MEDIA\APEX99 */
#define MAX_FILES 40
static WCHAR Files[MAX_FILES][24];
static CHAR FileLabels[MAX_FILES][24];
static ULONG FileCount;

static VOID ListFiles(VOID)
{
    FileCount = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Schemes[OwnScheme()].Folder, FILE_DIRECTORY_FILE))) return;
    UCHAR buf[2048];
    ULONG got;
    BOOLEAN restart = TRUE;
    while (FileCount < MAX_FILES && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, sizeof(buf), FALSE, restart, &got))) {
        restart = FALSE;
        for (PFILE_DIRECTORY_INFORMATION d = (PVOID)buf; FileCount < MAX_FILES; d = (PVOID)((PUCHAR)d + d->NextEntryOffset)) {
            ULONG n = MIN(d->FileNameLength / 2, 23u);
            if (n > 4 && !_wcsnicmp(d->FileName + n - 4, L".WAV", 4) && !(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                memcpy(Files[FileCount], d->FileName, n * 2);
                Files[FileCount][n] = 0;
                for (ULONG k = 0; k <= n; k++) {
                    WCHAR c = Files[FileCount][k];
                    FileLabels[FileCount][k] = (CHAR)(c >= 'A' && c <= 'Z' ? c + 32 : c);
                }
                FileCount++;
            }
            if (!d->NextEntryOffset) break;
        }
    }
    ZwClose(h);
}

/* the selected event's sound, as the Name box shows it */
static PCSTR NameOf(ULONG Ev)
{
    static CHAR b[64];
    if (Pending[Ev] == SRC_CUSTOM && PendingCustom[Ev][0]) {
        PCWSTR leaf = wcsrchr(PendingCustom[Ev], L'\\');
        leaf = leaf ? leaf + 1 : PendingCustom[Ev];
        ShUtf16ToUtf8(b, sizeof(b), leaf, (ULONG)wcslen(leaf));
        for (PCHAR q = b; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32;
        return b;
    }
    if (Pending[Ev] != SRC_NONE && HasSound(Pending[Ev], Ev)) {
        CHAR f[24];
        ShUtf16ToUtf8(f, sizeof(f), Events[Ev].File, (ULONG)wcslen(Events[Ev].File));
        for (PCHAR q = f; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 32;
        _snprintf(b, sizeof(b), "%s.wav", f);
        return b;
    }
    return "(None)";
}
static BOOLEAN HasPending(ULONG Ev) { return Pending[Ev] == SRC_CUSTOM ? PendingCustom[Ev][0] != 0 : Pending[Ev] != SRC_NONE && HasSound(Pending[Ev], Ev); }

static VOID PlayPending(ULONG Ev)
{
    if (Pending[Ev] != SRC_CUSTOM) { if (Pending[Ev] != SRC_NONE) PlayFrom(Pending[Ev], Ev); return; }
    PVOID d;
    ULONG n;
    if (Muted || !Apxw.WaveDevice || !NT_SUCCESS(IoReadWholeFile(PendingCustom[Ev], &d, &n))) return;
    if (PreviewData) ExFreePool(PreviewData);
    PreviewData = d;
    ApxwPlaySound(d, n, 256);
}

/* the rows: a heading before each group, then its events */
static int RowCount(VOID) { int n = 0; for (ULONG i = 0; i < LISTED; i++) n += Events[Order[i]].Group ? 2 : 1; return n; }
static int RowOf(ULONG Ev)
{
    int row = 0;
    ULONG pos = PosOf(Ev);
    for (ULONG i = 0; i <= pos; i++) { if (Events[Order[i]].Group) row++; if (i < pos) row++; }
    return row;
}

static RECT PageRect(RECT c) { return (RECT){ c.left + 7, c.top + 27, c.right - 7, c.bottom - 40 }; }
static RECT ListRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 10, p.top + 28, p.right - p.left - 20, 9 * ROW_H + 4); }
#define LIST_VIS 9
static RECT NameRect(RECT c) { RECT l = ListRect(c); return MakeRect(l.left, l.bottom + 24, 190, 21); }
static RECT BrowseRect(RECT c) { RECT n = NameRect(c); return MakeRect(n.right + 8, n.top - 1, 75, 23); }
static RECT TestRect(RECT c) { RECT l = ListRect(c); return MakeRect(l.right - 26, l.bottom + 23, 26, 23); }
static RECT SchemeRect(RECT c) { RECT l = ListRect(c); return MakeRect(l.left, l.bottom + 70, l.right - l.left, 21); }
static RECT VolGroup(RECT c) { RECT l = ListRect(c); return MakeRect(l.left, l.bottom + 108, l.right - l.left, 76); }
static RECT VolTrack(RECT c) { RECT g = VolGroup(c); return MakeRect(g.left + 70, g.top + 16, g.right - g.left - 120, 22); }
static RECT TrayRect(RECT c) { RECT g = VolGroup(c); return MakeRect(g.left + 12, g.top + 50, 0, 0); }
static RECT ButtonRect(RECT c, int Id) { return MakeRect(c.right - 7 - (EL_APPLY - Id + 1) * 81 + 6, c.bottom - 32, 75, 23); }
static RECT DevListRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.left + 10, p.top + 28, p.right - p.left - 20, 96); }
static RECT DevPropsRect(RECT c) { RECT p = PageRect(c); return MakeRect(p.right - 10 - 75, p.bottom - 34, 75, 23); }

static VOID Speaker32(PSURFACE s, LONG x, LONG y)
{
    if (ShIcons.Speaker) GdiDrawImageScaled(s, ShIcons.Speaker, MakeRect(x, y, 32, 32), 255);
}

static VOID PaintSounds(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    RECT p = PageRect(c), tabs[SM_COUNT];
    Cl99Tabs(s, p, TabNames, SM_COUNT, Page, tabs);
    CHAR b[160];
    if (Page == SM_SOUNDS) {
        FontDraw(s, Apxw.FontUi, p.left + 10, p.top + 20, "Sound Events:", BLACK);
        RECT l = ListRect(c);
        Cl99Sunken(s, l, WHITE);
        RECT clip = s->Clip, lc, in = InflateRectR(l, -2);
        if (IntersectRect(&lc, &clip, &in)) {
            GdiSetClip(s, &lc);
            for (ULONG pp = 0; pp < LISTED; pp++) {
                ULONG i = Order[pp];
                LONG row = RowOf(i) - ListTop;
                LONG y = in.top + row * ROW_H;
                if (Events[i].Group && row - 1 >= 0 && row - 1 < LIST_VIS) {
                    LONG gy = y - ROW_H;
                    PAPXIMAGE ic = pp == 0 ? (Apxw.Logo ? Apxw.Logo : ShIcons.Pc16) : i == SND_RECYCLE ? ShIcons.Garbage16 : ShIcons.Folder16;
                    if (ic) GdiDrawImageScaled(s, ic, MakeRect(in.left + 3, gy + 1, 15, 15), 255);
                    FontDraw(s, Apxw.FontUi, in.left + 22, gy + 13, Events[i].Group, BLACK);
                }
                if (row < 0 || row >= LIST_VIS) continue;
                BOOLEAN sel = i == SelEvent;
                if (HasPending(i)) ShDrawSpeaker(s, in.left + 20, y, sel ? RGB(0, 0, 128) : RGB(0, 0, 0), FALSE, 1);
                LONG tw = FontMeasure(Apxw.FontUi, Events[i].Name);
                if (sel) GdiFillRect(s, MakeRect(in.left + 40, y, tw + 4, ROW_H - 1), ShY2kHot);
                FontDraw(s, Apxw.FontUi, in.left + 42, y + 13, Events[i].Name, sel ? WHITE : BLACK);
            }
            GdiSetClip(s, &clip);
        }
        RECT nr = NameRect(c);
        FontDraw(s, Apxw.FontUi, nr.left, nr.top - 6, "Name:", BLACK);
        Cl99Combo(s, nr, NameOf(SelEvent), TRUE);
        Cl99Button(s, BrowseRect(c), "Browse...", w->Pressed == EL_BROWSE, FALSE, TRUE);
        RECT tr = TestRect(c);
        FontDraw(s, Apxw.FontUi, tr.left - 92, tr.top - 5, "Preview:", BLACK);
        Speaker32(s, tr.left - 38, tr.top - 6);
        BOOLEAN can = HasPending(SelEvent) && ShSoundAvailable();
        Cl99Button(s, tr, "", w->Pressed == EL_TEST, FALSE, can);
        for (LONG k = 0; k < 5; k++)
            GdiFillRect(s, MakeRect(tr.left + 10 + k, tr.top + 6 + k, 1, 11 - 2 * k), can ? BLACK : SHADOW);
        RECT sr = SchemeRect(c);
        FontDraw(s, Apxw.FontUi, sr.left, sr.top - 6, "Scheme:", BLACK);
        ULONG m = MatchingScheme(Pending);
        for (ULONG i = 0; i < SND_COUNT && m < SCHEME_COUNT; i++) if (Pending[i] == SRC_CUSTOM) m = 0xFFFFFFFF;
        if (m < SCHEME_COUNT) strcpy(b, m == SRC_NONE ? "No Sounds" : Schemes[m].Name);
        else strcpy(b, "(Modified)");
        Cl99Combo(s, sr, b, TRUE);
        RECT g = VolGroup(c);
        Cl99Group(s, g, "Sound Volume");
        Speaker32(s, g.left + 12, g.top + 12);
        RECT vt = VolTrack(c);
        FontDraw(s, Apxw.FontUi, vt.left - 26, vt.top + 15, "Low", BLACK);
        FontDraw(s, Apxw.FontUi, vt.right + 6, vt.top + 15, "High", BLACK);
        Cl99Slider(s, vt, Volume / 10, 10);
        RECT tk = TrayRect(c);
        Cl99CheckLabel(s, tk.left, tk.top, "Show volume control on the taskbar", ShTaskbar.Speaker, TRUE);
        if (!ShSoundAvailable())
            FontDrawFit(s, Apxw.FontSmall, p.left + 10, p.bottom - 6, "No sound card was found, so sounds can't play.", RGB(128, 0, 0), p.right - p.left - 20);
    } else if (Page == SM_AUDIO) {
        PCSTR dev = Apxw.WaveDevice ? (Apxw.WaveDevice->Description[0] ? Apxw.WaveDevice->Description : "Sound device") : "No playback devices";
        RECT g = MakeRect(p.left + 10, p.top + 16, p.right - p.left - 20, 96);
        Cl99Group(s, g, "Sound Playback");
        Speaker32(s, g.left + 12, g.top + 18);
        FontDraw(s, Apxw.FontUi, g.left + 56, g.top + 24, "Preferred device:", BLACK);
        Cl99Combo(s, MakeRect(g.left + 56, g.top + 30, g.right - g.left - 70, 21), dev, Apxw.WaveDevice != NULL);
        _snprintf(b, sizeof(b), "Volume: %u%%%s", Volume, Muted ? " (muted)" : "");
        FontDraw(s, Apxw.FontUi, g.left + 56, g.top + 76, b, BLACK);
        g = MakeRect(p.left + 10, p.top + 124, p.right - p.left - 20, 80);
        Cl99Group(s, g, "Sound Recording");
        FontDraw(s, Apxw.FontUi, g.left + 56, g.top + 26, "Preferred device:", BLACK);
        Cl99Combo(s, MakeRect(g.left + 56, g.top + 32, g.right - g.left - 70, 21), "No recording devices", FALSE);
        Cl99CheckLabel(s, p.left + 12, p.top + 220, "Use only preferred devices", FALSE, FALSE);
    } else {
        FontDraw(s, Apxw.FontUi, p.left + 10, p.top + 20, "Devices:", BLACK);
        RECT l = DevListRect(c);
        Cl99Sunken(s, l, WHITE);
        Cl99Raised(s, MakeRect(l.left + 2, l.top + 2, (l.right - l.left) * 2 / 3, 18));
        Cl99Raised(s, MakeRect(l.left + 2 + (l.right - l.left) * 2 / 3, l.top + 2, (l.right - l.left) / 3 - 4, 18));
        FontDraw(s, Apxw.FontUi, l.left + 8, l.top + 15, "Name", BLACK);
        FontDraw(s, Apxw.FontUi, l.left + 8 + (l.right - l.left) * 2 / 3, l.top + 15, "Type", BLACK);
        if (Apxw.WaveDevice) {
            if (ShIcons.Speaker16) GdiDrawImage(s, ShIcons.Speaker16, l.left + 6, l.top + 23, 255);
            FontDrawFit(s, Apxw.FontUi, l.left + 26, l.top + 36, Apxw.WaveDevice->Description[0] ? Apxw.WaveDevice->Description : "Sound device",
                        BLACK, (l.right - l.left) * 2 / 3 - 30);
            FontDraw(s, Apxw.FontUi, l.left + 8 + (l.right - l.left) * 2 / 3, l.top + 36, "Sound, video...", BLACK);
        } else FontDraw(s, Apxw.FontUi, l.left + 8, l.top + 36, "No sound devices were found.", SHADOW);
        RECT g = MakeRect(p.left + 10, l.bottom + 16, p.right - p.left - 20, 96);
        Cl99Group(s, g, "Device Properties");
        FontDraw(s, Apxw.FontUi, g.left + 12, g.top + 26, "Manufacturer: (Standard audio devices)", BLACK);
        FontDraw(s, Apxw.FontUi, g.left + 12, g.top + 46, "Location: PCI bus", BLACK);
        FontDraw(s, Apxw.FontUi, g.left + 12, g.top + 66, Apxw.WaveDevice ? "Device Status: This device is working properly."
                 : "Device Status: No device", BLACK);
        Cl99Button(s, DevPropsRect(c), "Properties", w->Pressed == EL_DEVPROPS, FALSE, TRUE);
    }
    Cl99Button(s, ButtonRect(c, EL_OK), "OK", w->Pressed == EL_OK, TRUE, TRUE);
    Cl99Button(s, ButtonRect(c, EL_CANCEL), "Cancel", w->Pressed == EL_CANCEL, FALSE, TRUE);
    Cl99Button(s, ButtonRect(c, EL_APPLY), "Apply", w->Pressed == EL_APPLY, FALSE, Dirty);
}

static int HitSounds(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r, tabs[SM_COUNT];
#define TRY(R, ID) do { r = (R); if (PtInRect(&r, x, y)) return (ID); } while (0)
    Cl99Tabs(NULL, PageRect(c), TabNames, SM_COUNT, Page, tabs);
    for (int i = 0; i < SM_COUNT; i++) TRY(tabs[i], EL_TAB + i);
    TRY(ButtonRect(c, EL_OK), EL_OK);
    TRY(ButtonRect(c, EL_CANCEL), EL_CANCEL);
    TRY(ButtonRect(c, EL_APPLY), EL_APPLY);
    if (Page == SM_SOUNDS) {
        TRY(ListRect(c), EL_LIST);
        TRY(NameRect(c), EL_NAME);
        TRY(BrowseRect(c), EL_BROWSE);
        TRY(TestRect(c), EL_TEST);
        TRY(SchemeRect(c), EL_SCHEME);
        RECT vt = VolTrack(c);
        TRY(InflateRectR(vt, 4), EL_VOLUME);
        RECT tk = TrayRect(c);
        TRY(Cl99CheckLabel(NULL, tk.left, tk.top, "Show volume control on the taskbar", FALSE, TRUE), EL_TRAY);
    } else if (Page == SM_HARDWARE) TRY(DevPropsRect(c), EL_DEVPROPS);
#undef TRY
    return 0;
}

static VOID Commit(VOID)
{
    memcpy(Map, Pending, sizeof(Map));
    for (ULONG i = 0; i < SND_COUNT; i++)
        if (wcscmp(Custom[i], PendingCustom[i])) { wcscpy(Custom[i], PendingCustom[i]); CustomCache[i].Tried = FALSE; }
    SchemeBase = PendingBase;
    if (ShTaskbar.Speaker != PendingTray) { ShTaskbar.Speaker = PendingTray; ShApplyTaskbar(); }
    Dirty = FALSE;
    ShSaveSettings();
}

static VOID SetVolumeFromX(PSHWINDOW w, LONG x)
{
    ULONG v = Cl99SliderPos(VolTrack(ShClientRect(w)), x, 10) * 10;
    if (v != Volume) { ShSetVolume(v); ShInvalidateWindow(w); ShVolumeChanged(); }
}

static VOID DragSounds(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(y);
    if (id != EL_VOLUME) return;
    SetVolumeFromX(w, x);
    if (Phase == DRAG_END) { ShPlaySound(SND_DING); ShSaveSettings(); }
}

static VOID Ensure(VOID)
{
    int row = RowOf(SelEvent);
    if (row < ListTop) ListTop = row - (Events[SelEvent].Group ? 1 : 0);
    if (row >= ListTop + LIST_VIS) ListTop = row - LIST_VIS + 1;
    ListTop = CLAMP(ListTop, 0, MAX(0, RowCount() - LIST_VIS));
}

static VOID BrowseDone(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    wcsncpy(PendingCustom[SelEvent], Path, ARRAYSIZE(PendingCustom[0]) - 1);
    Pending[SelEvent] = SRC_CUSTOM;
    Dirty = TRUE;
    ShInvalidateWindow(&SoundsWindow);
}

static VOID ClickSounds(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    RECT c = ShClientRect(w);
    static SH_MENU_ITEM m[MAX_FILES + 2];
    if (id >= EL_TAB && id < EL_TAB + SM_COUNT) Page = id - EL_TAB;
    else if (id == EL_LIST) {
        RECT l = ListRect(c);
        int row = ListTop + (int)((y - l.top - 2) / ROW_H);
        for (ULONG pp = 0; pp < LISTED; pp++) if (RowOf(Order[pp]) == row) {
            SelEvent = Order[pp];
            if (Dbl) PlayPending(SelEvent);
        }
    } else if (id == EL_NAME) {
        ListFiles();
        ULONG n = 0;
        PCSTR now = NameOf(SelEvent);
        m[n++] = (SH_MENU_ITEM){ "(None)", CMD_FILE, FALSE, !strcmp(now, "(None)"), .Radio = TRUE };
        for (ULONG i = 0; i < FileCount && n < ARRAYSIZE(m); i++)
            m[n++] = (SH_MENU_ITEM){ FileLabels[i], CMD_FILE + 1 + (int)i, FALSE, !strcmp(now, FileLabels[i]), .Radio = TRUE };
        RECT r = NameRect(c);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
    } else if (id == EL_BROWSE) ShFileDialog(w, FALSE, "Browse for a sound", Schemes[OwnScheme()].Folder, NULL, BrowseDone, NULL);
    else if (id == EL_TEST) PlayPending(SelEvent);
    else if (id == EL_SCHEME) {
        ULONG cur = MatchingScheme(Pending);
        m[0] = (SH_MENU_ITEM){ "ApexOS 2003 Default", CMD_SCHEME + SCHEME_KIDSTOY, FALSE, cur == SCHEME_KIDSTOY, .Radio = TRUE };
        m[1] = (SH_MENU_ITEM){ "Classic Y2K", CMD_SCHEME + SCHEME_FLUENT, FALSE, cur == SCHEME_FLUENT, .Radio = TRUE };
        m[2] = (SH_MENU_ITEM){ "No Sounds", CMD_SCHEME + SRC_NONE, FALSE, cur == SRC_NONE, .Radio = TRUE };
        RECT r = SchemeRect(c);
        ShShowPopupMenu(w, m, 3, r.left, r.bottom + 1);
    } else if (id == EL_VOLUME) SetVolumeFromX(w, x);
    else if (id == EL_TRAY) { PendingTray = !PendingTray; ShTaskbar.Speaker = PendingTray; ShApplyTaskbar(); ShSaveSettings(); }
    else if (id == EL_DEVPROPS) ShOpenWindow(&DeviceManagerWindow);
    else if (id == EL_OK) { if (Dirty) Commit(); ShCloseWindow(w); return; }
    else if (id == EL_CANCEL) { ShCloseWindow(w); return; }
    else if (id == EL_APPLY) { if (Dirty) Commit(); }
    ShInvalidateWindow(w);
}

static VOID MenuSounds(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_SCHEME && Cmd < CMD_SCHEME + SCHEME_COUNT) {
        PendingBase = (ULONG)(Cmd - CMD_SCHEME);
        ApplySchemeToMap(PendingBase, Pending);
        Dirty = TRUE;
    } else if (Cmd == CMD_FILE) { Pending[SelEvent] = SRC_NONE; Dirty = TRUE; }
    else if (Cmd > CMD_FILE && Cmd <= CMD_FILE + (int)FileCount) {
        PCWSTR f = Files[Cmd - CMD_FILE - 1];
        WCHAR own[32];
        _snwprintf(own, ARRAYSIZE(own), L"%s.WAV", Events[SelEvent].File);
        if (!_wcsicmp(f, own)) Pending[SelEvent] = (UCHAR)OwnScheme();           /* the event's own sound */
        else {
            _snwprintf(PendingCustom[SelEvent], ARRAYSIZE(PendingCustom[0]), L"%s\\%s", Schemes[OwnScheme()].Folder, f);
            Pending[SelEvent] = SRC_CUSTOM;
        }
        PlayPending(SelEvent);
        Dirty = TRUE;
    }
    ShInvalidateWindow(w);
}

static VOID WheelSounds(PSHWINDOW w, LONG Delta)
{
    if (Page != SM_SOUNDS) return;
    ListTop = CLAMP(ListTop - Delta / 120 * 3, 0, MAX(0, RowCount() - LIST_VIS));
    ShInvalidateWindow(w);
}

static VOID KeySounds(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->E0 && k->Code == 0x48 && PosOf(SelEvent) > 0) SelEvent = Order[PosOf(SelEvent) - 1];
    else if (k->E0 && k->Code == 0x50 && PosOf(SelEvent) + 1 < LISTED) SelEvent = Order[PosOf(SelEvent) + 1];
    else if (k->Code == 0x0F) Page = (Page + (k->Shift ? SM_COUNT - 1 : 1)) % SM_COUNT;
    else if (k->Code == 0x1C) { if (Dirty) Commit(); ShCloseWindow(w); return; }
    else if (k->Code == 0x01 && !k->E0) { ShCloseWindow(w); return; }
    else if (k->Ch == ' ') PlayPending(SelEvent);
    else return;
    Ensure();
    ShInvalidateWindow(w);
}

static VOID OpenedSounds(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    memcpy(Pending, Map, sizeof(Pending));
    memcpy(PendingCustom, Custom, sizeof(PendingCustom));
    PendingBase = SchemeBase;
    PendingTray = ShTaskbar.Speaker;
    Dirty = FALSE;
    Page = SM_SOUNDS;
    Ensure();
}

VOID SoundsInitialize(VOID)
{
    SHWINDOW *w = &SoundsWindow;
    w->Title = "Sounds and Multimedia Properties";
    w->Icon = ShIcons.Speaker16;
    w->Rect = MakeRect(300, 40, 404 + 2 * FRAME, 444 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = PaintSounds;
    w->HitTest = HitSounds;
    w->Click = ClickSounds;
    w->Drag = DragSounds;
    w->Key = KeySounds;
    w->Wheel = WheelSounds;
    w->MenuCommand = MenuSounds;
    w->Opened = OpenedSounds;
}
