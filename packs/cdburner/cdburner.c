/*
 * cdburner.c - Apex CD Burner Wizard (on the ApexOS 2003 Multimedia CD): the disc maker the CD Writing
 * Wizard grows up into. Four jobs, each a few steps:
 *   - a data CD: any files and folders (not just the ones sent to the CD), with a bar showing how full the
 *     disc is, and a name for it;
 *   - an audio CD: songs (WAV or MP3) in the order you want, up to 80 minutes, with or without the two
 *     seconds between them - written the way music CDs are (a .bin of CD audio and a .cue sheet with the
 *     track names, which CD players, burning programs and emulators read);
 *   - a copy of a CD: everything on the CD in the drive, as a disc image;
 *   - a CD label: a round label with the disc's name and its songs, in one of six styles, with a picture
 *     of yours if you like; save it as a picture or print it.
 * This computer's CD drive can't record, so discs are made as disc images (in My Documents\My CD Images),
 * ready for a virtual CD drive or to record on another computer; the wizard says so.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, IcoData, IcoAudio, IcoCopy, IcoLabel, IcoFile, IcoFolder, IcoSong;
static WCHAR ImgDir[260], WorkDir[260];
enum { J_HOME, J_DATA, J_AUDIO, J_COPY, J_LABEL };
static int Job, Step;                   /* Step: 0 the list, 1 the name, 2 working, 3 done */
static PK_FIELD FName;
static int DiscSize = 1;                /* 0: 650 MB / 74 min, 1: 700 MB / 80 min */
/* ------------------------------------------------------------ the lists */
#define MAX_ITEMS 200
typedef struct { WCHAR Path[220]; BOOLEAN Dir; ULONGLONG Bytes; ULONG Ms; CHAR Title[64]; } ITEM;
static ITEM Data[MAX_ITEMS], Songs[60];
static int NData, NSongs, SelData = -1, SelSong = -1, ListTop;
static BOOLEAN Gaps = TRUE;
/* the worker */
static volatile LONG Prog; static volatile BOOLEAN Busy, Cancel;
static volatile NTSTATUS Result;
static WCHAR OutPath[260], OutCue[260];
static CHAR Status[120];

typedef struct { ULONGLONG Bytes; int Depth; } FB;
static BOOLEAN SizeCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(Leaf);
    FB *f = Ctx;
    if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (f->Depth < 10) { FB sub = { 0, f->Depth + 1 }; PkListDir(Path, SizeCb, &sub); f->Bytes += sub.Bytes; } }
    else f->Bytes += d->EndOfFile.QuadPart;
    return TRUE;
}
static ULONGLONG FolderBytes(PCWSTR Path, int Depth) { FB f = { 0, Depth }; PkListDir(Path, SizeCb, &f); return f.Bytes; }
static ULONGLONG DataBytes(VOID) { ULONGLONG t = 0; for (int i = 0; i < NData; i++) t += Data[i].Bytes; return t; }
static ULONG SongsMs(VOID) { ULONG t = 0; for (int i = 0; i < NSongs; i++) t += Songs[i].Ms + (Gaps && i ? 2000 : 0); return t; }
static ULONGLONG CapBytes(VOID) { return DiscSize ? 703ull * 1024 * 1024 : 650ull * 1024 * 1024; }
static ULONG CapMs(VOID) { return DiscSize ? 80 * 60000 : 74 * 60000; }

/* how long a song is, and its name */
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
static BOOLEAN SongInfo(ITEM *s)
{
    PVOID d; ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(s->Path, &d, &n))) return FALSE;
    BOOLEAN ok = FALSE;
    WAVINFO w;
    if (ParseWav(d, n, &w)) { s->Ms = (ULONG)((ULONGLONG)w.Size / (w.Ch * w.Bits / 8) * 1000 / w.Rate); ok = TRUE; }
    else {
        int r, c, total;
        ApxMp3 *m = ApxMp3Open(d, (int)n, &r, &c, &total);
        if (m) {
            if (total <= 0) { static SHORT buf[1152 * 2]; int k; total = 0; while ((k = ApxMp3Decode(m, buf, 1152)) > 0) total += k; }
            s->Ms = (ULONG)((ULONGLONG)total * 1000 / (ULONG)MAX(r, 1));
            ApxMp3Close(m); ok = TRUE;
        }
    }
    ExFreePool(d);
    CHAR a[220]; PkW2A(a, sizeof(a), ShLeafName(s->Path));
    PCHAR dot = strrchr(a, '.'); if (dot) *dot = 0;
    strncpy(s->Title, a, 63);
    s->Bytes = n;
    return ok;
}

/* ------------------------------------------------------------ making the discs */
static VOID SafeName(PCSTR In, PWCHAR Out, ULONG Chars)
{
    ULONG n = 0;
    for (PCSTR p = In; *p && n < Chars - 1; p++) Out[n++] = wcschr(L"\\/:*?\"<>|", (WCHAR)(UCHAR)*p) ? L'_' : (WCHAR)(UCHAR)*p;
    if (!n) { wcscpy(Out, L"New CD"); return; }
    Out[n] = 0;
}
typedef struct { WCHAR (*P)[300]; BOOLEAN *Dir; int N, Max; } DL;
static BOOLEAN CollectCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    UNREFERENCED_PARAMETER(Leaf);
    DL *l = Ctx;
    if (l->N >= l->Max) return FALSE;
    wcsncpy(l->P[l->N], Path, 299); l->P[l->N][299] = 0;
    l->Dir[l->N++] = (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    return TRUE;
}
static VOID ClearFolder(PCWSTR Path, int Depth)
{
    /* everything inside, deepest first (a few at a time, so it needs little memory) */
    for (int round = 0; round < 1000; round++) {
        WCHAR (*p)[300] = ExAllocatePoolWithTag(NonPagedPool, 64 * 300 * sizeof(WCHAR), 'bCpA');
        BOOLEAN dir[64];
        if (!p) return;
        DL l = { p, dir, 0, 64 };
        PkListDir(Path, CollectCb, &l);
        for (int i = 0; i < l.N; i++) { if (dir[i] && Depth < 12) ClearFolder(p[i], Depth + 1); ZwDeleteFile(p[i]); }
        ExFreePool(p);
        if (l.N < 64) return;
    }
}
static VOID DataThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    /* the chosen files and folders, gathered in one folder, then written as the disc */
    strcpy(Status, "Gathering the files...");
    PkMakeFolders(WorkDir);
    ClearFolder(WorkDir, 0);
    PCWSTR src[MAX_ITEMS];
    for (int i = 0; i < NData; i++) src[i] = Data[i].Path;
    NTSTATUS st = STATUS_SUCCESS;
    if (!ShFileOperation(FO_COPY, src, (ULONG)NData, WorkDir)) st = STATUS_UNSUCCESSFUL;
    if (NT_SUCCESS(st) && !Cancel) { strcpy(Status, "Writing the disc..."); Prog = 0; st = CdWriteImage(WorkDir, FName.E.Text[0] ? FName.E.Text : "New CD", OutPath, &Prog, &Cancel); }
    ClearFolder(WorkDir, 0);
    Result = Cancel ? STATUS_CANCELLED : st;
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
static WCHAR CopyFrom[8];
static VOID CopyThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    strcpy(Status, "Reading the CD...");
    Result = CdWriteImage(CopyFrom, FName.E.Text[0] ? FName.E.Text : "CD Copy", OutPath, &Prog, &Cancel);
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
/* an audio CD: 44,100 stereo 16-bit samples, in 2,352-byte sectors (588 samples each) */
static NTSTATUS Put(HANDLE f, PVOID d, ULONG n, PLARGE_INTEGER At) { ULONG put = 0; NTSTATUS st = ZwWriteFile(f, d, n, At, &put); if (NT_SUCCESS(st) && put != n) st = STATUS_DISK_FULL; At->QuadPart += n; return st; }
static VOID Msf(ULONG Sectors, PCHAR Out) { _snprintf(Out, 12, "%02u:%02u:%02u", Sectors / 75 / 60, Sectors / 75 % 60, Sectors % 75); }
static VOID AudioThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ShFpuEnable();
    HANDLE f = NULL;
    NTSTATUS st = ZwCreateFile(&f, OutPath, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, FILE_ATTRIBUTE_ARCHIVE, NULL);
    PSHORT buf = ExAllocatePoolWithTag(NonPagedPool, 588 * 4 * 32, 'bCpA');
    static SHORT mp3[1152 * 2];
    ULONG starts[60] = { 0 }, sector = 0;
    ULONG totalMs = MAX(SongsMs(), 1u), doneMs = 0;
    LARGE_INTEGER at = { .QuadPart = 0 };
    if (!buf) st = STATUS_NO_MEMORY;
    for (int t = 0; t < NSongs && NT_SUCCESS(st) && !Cancel; t++) {
        _snprintf(Status, sizeof(Status), "Writing track %d of %d: %s", t + 1, NSongs, Songs[t].Title);
        starts[t] = sector;
        PVOID d; ULONG n;
        st = IoReadWholeFile(Songs[t].Path, &d, &n);
        if (!NT_SUCCESS(st)) break;
        ULONG fill = 0;                 /* samples in buf */
        ULONGLONG outN = 0;
        WAVINFO w;
        #define EMIT(L, R) do { buf[fill * 2] = (L); buf[fill * 2 + 1] = (R); if (++fill == 588 * 32) { st = Put(f, buf, fill * 4, &at); sector += fill / 588; fill = 0; } outN++; } while (0)
        if (ParseWav(d, n, &w)) {
            ULONG bpf = w.Ch * w.Bits / 8, frames = w.Size / bpf;
            ULONGLONG want = (ULONGLONG)frames * 44100 / w.Rate;
            for (ULONGLONG o = 0; o < want && NT_SUCCESS(st) && !Cancel; o++) {
                ULONG i = (ULONG)(o * w.Rate / 44100); PUCHAR p = w.Data + i * bpf;
                SHORT l = w.Bits == 16 ? *(PSHORT)p : (SHORT)((p[0] - 128) << 8);
                SHORT r = w.Ch == 2 ? (w.Bits == 16 ? *(PSHORT)(p + 2) : (SHORT)((p[1] - 128) << 8)) : l;
                EMIT(l, r);
                if ((o & 0xFFFF) == 0) Prog = (LONG)(((ULONGLONG)doneMs + o * 1000 / 44100) * 1000 / totalMs);
            }
        } else {
            int r, c, total;
            ApxMp3 *m = ApxMp3Open(d, (int)n, &r, &c, &total);
            if (!m) st = STATUS_INVALID_IMAGE_FORMAT;
            else {
                ULONGLONG in = 0; int k;
                while (NT_SUCCESS(st) && !Cancel && (k = ApxMp3Decode(m, mp3, 1152)) > 0) {
                    for (int i = 0; i < k && NT_SUCCESS(st); i++, in++)
                        while (NT_SUCCESS(st) && outN * (ULONG)r / 44100 <= in) EMIT(c == 2 ? mp3[i * 2] : mp3[i], c == 2 ? mp3[i * 2 + 1] : mp3[i]);
                    Prog = (LONG)(((ULONGLONG)doneMs + in * 1000 / (ULONG)r) * 1000 / totalMs);
                }
                ApxMp3Close(m);
            }
        }
        /* the end of the track: whole sectors (and the two seconds of quiet before the next) */
        ULONG pad = (588 - fill % 588) % 588 + (Gaps && t < NSongs - 1 ? 588 * 150 : 0);
        while (pad-- && NT_SUCCESS(st)) EMIT(0, 0);
        if (fill && NT_SUCCESS(st)) { st = Put(f, buf, fill * 4, &at); sector += fill / 588; fill = 0; }
        #undef EMIT
        ExFreePool(d);
        doneMs += Songs[t].Ms + (Gaps ? 2000 : 0);
    }
    if (f) ZwClose(f);
    if (buf) ExFreePool(buf);
    if (NT_SUCCESS(st) && !Cancel) {
        /* the cue sheet */
        CHAR cue[60 * 160 + 400]; ULONG n = 0;
        CHAR leaf[260]; PkW2A(leaf, sizeof(leaf), ShLeafName(OutPath));
        n += (ULONG)_snprintf(cue, sizeof(cue), "REM Made by Apex CD Burner Wizard\r\nTITLE \"%s\"\r\nFILE \"%s\" BINARY\r\n", FName.E.Text, leaf);
        for (int t = 0; t < NSongs; t++) {
            CHAR m[12]; Msf(starts[t], m);
            n += (ULONG)_snprintf(cue + n, sizeof(cue) - n, "  TRACK %02d AUDIO\r\n    TITLE \"%s\"\r\n    INDEX 01 %s\r\n", t + 1, Songs[t].Title, m);
        }
        st = IoWriteWholeFile(OutCue, cue, n);
    }
    if (!NT_SUCCESS(st) || Cancel) { ZwDeleteFile(OutPath); ZwDeleteFile(OutCue); }
    Prog = 1000;
    Result = Cancel ? STATUS_CANCELLED : st;
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}
static VOID Begin(VOID)
{
    WCHAR n[100];
    SafeName(FName.E.Text, n, 90);
    PkMakeFolders(ImgDir);
    Prog = 0; Cancel = FALSE; Busy = TRUE; Result = STATUS_PENDING; Status[0] = 0;
    PKSTART_ROUTINE fn = Job == J_DATA ? DataThread : Job == J_AUDIO ? AudioThread : CopyThread;
    _snwprintf(OutPath, ARRAYSIZE(OutPath), L"%s\\%s.%s", ImgDir, n, Job == J_AUDIO ? L"bin" : L"iso");
    _snwprintf(OutCue, ARRAYSIZE(OutCue), L"%s\\%s.cue", ImgDir, n);
    Step = 2;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, fn, NULL, 8, "CdBurner"))) { Busy = FALSE; Result = STATUS_UNSUCCESSFUL; Step = 3; }
}

/* ------------------------------------------------------------ the label */
static int LStyle;
static PCSTR const StyleName[6] = { "Midnight", "Sunrise", "Ocean", "Forest", "Candy", "Silver" };
static const ULONG StyleA[6] = { RGB(20, 24, 60), RGB(255, 190, 70), RGB(30, 110, 200), RGB(40, 110, 50), RGB(250, 130, 190), RGB(210, 214, 222) };
static const ULONG StyleB[6] = { RGB(90, 40, 140), RGB(220, 60, 60), RGB(120, 220, 230), RGB(170, 210, 90), RGB(150, 110, 240), RGB(120, 126, 140) };
static const ULONG StyleText[6] = { RGB(255, 255, 255), RGB(60, 20, 0), RGB(255, 255, 255), RGB(255, 255, 230), RGB(255, 255, 255), RGB(20, 24, 40) };
static PK_FIELD FSub;
static WCHAR LPic[220];
static PSURFACE LPicS;
static BOOLEAN LTracks = TRUE;
static int LFocus;
static VOID DrawLabel(PSURFACE s, LONG Size)
{
    LONG r = Size / 2, c = Size / 2, hole = Size * 21 / 120, ring = Size * 23 / 120 + Size / 60;
    for (LONG y = 0; y < Size; y++) {
        PULONG row = s->Bits + y * s->Stride;
        for (LONG x = 0; x < Size; x++) {
            LONG dx = x - c, dy = y - c, d2 = dx * dx + dy * dy;
            if (d2 > r * r || d2 < ring * ring) { row[x] = d2 < hole * hole ? 0xFFFFFFFF : (d2 < ring * ring ? RGB(236, 236, 240) : 0xFFFFFFFF); continue; }
            ULONG a = StyleA[LStyle], b = StyleB[LStyle];
            LONG t = (x + y) * 256 / (2 * Size);
            ULONG p = RGB((GetR(a) * (256 - t) + GetR(b) * t) / 256, (GetG(a) * (256 - t) + GetG(b) * t) / 256, (GetB(a) * (256 - t) + GetB(b) * t) / 256);
            if (LPicS) {
                LONG sx = x * LPicS->Width / Size, sy = y * LPicS->Height / Size;
                ULONG q = LPicS->Bits[sy * LPicS->Stride + sx];
                LONG k = y < c ? 200 : 110;      /* the picture strong at the top, under the words at the bottom */
                p = RGB((GetR(q) * k + GetR(p) * (256 - k)) / 256, (GetG(q) * k + GetG(p) * (256 - k)) / 256, (GetB(q) * k + GetB(p) * (256 - k)) / 256);
            }
            /* a sheen ring */
            LONG dr = (LONG)(d2 / MAX(r, 1L)) - r * 3 / 4;
            if (dr > -2 && dr < 2) p = RGB(MIN(255u, GetR(p) + 40), MIN(255u, GetG(p) + 40), MIN(255u, GetB(p) + 40));
            row[x] = p | 0xFF000000;
        }
    }
    PAPXFONT big = Size >= 400 ? Apxw.FontDisplay : Apxw.FontUiBold, small = Size >= 400 ? Apxw.FontUi : Apxw.FontSmall;
    ULONG tc = StyleText[LStyle];
    CHAR title[80]; strncpy(title, FName.E.Text[0] ? FName.E.Text : "My CD", 79); title[79] = 0;
    LONG y0 = c - ring - Size / 20;
    LONG tw = FontMeasure(big, title);
    FontDraw(s, big, c - tw / 2, y0, title, tc);
    if (FSub.E.Text[0]) { LONG w2 = FontMeasure(small, FSub.E.Text); FontDraw(s, small, c - w2 / 2, y0 - (Size >= 400 ? 30 : 16), FSub.E.Text, tc); }
    if (LTracks && NSongs) {
        LONG ty = c + ring + (Size >= 400 ? 26 : 12), lh = Size >= 400 ? 18 : 10;
        int cols = NSongs > 8 ? 2 : 1, rows = (MIN(NSongs, 16) + cols - 1) / cols;
        for (int i = 0; i < MIN(NSongs, 16); i++) {
            CHAR line[80]; _snprintf(line, sizeof(line), "%d. %s", i + 1, Songs[i].Title);
            LONG col = i / rows, x = cols == 1 ? c - FontMeasure(small, line) / 2 : c - r * 5 / 8 + col * r * 5 / 8 + (col ? Size / 40 : 0);
            if (Size < 400 && i >= 6 && cols == 1) break;
            FontDrawFit(s, small, x, ty + (i % rows) * lh, line, tc, cols == 1 ? r : r * 5 / 8);
        }
    }
}
/* the label for saving and printing: drawn at 460 (where the words are the right size), then enlarged to
   1380 - a CD label at 300 dots an inch */
static PSURFACE BigLabel(VOID)
{
    PSURFACE m = GdiCreateSurface(460, 460), s = GdiCreateSurface(1380, 1380);
    if (!m || !s) { if (m) GdiFreeSurface(m); if (s) GdiFreeSurface(s); return NULL; }
    DrawLabel(m, 460);
    GdiStretchSurface(s, MakeRect(0, 0, 1380, 1380), m, MakeRect(0, 0, 460, 460), 0);
    GdiFreeSurface(m);
    return s;
}
static VOID PicChosen(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    ApxImageInfo im;
    if (!ShDecodePictureFile(Path, &im)) { PkError(&Win, "CD Label", "That picture couldn't be opened."); return; }
    if (LPicS) GdiFreeSurface(LPicS);
    LPicS = GdiCreateSurface(240, 240);
    if (LPicS) {
        LONG w = im.Width, h = im.Height, side = MIN(w, h);
        for (LONG y = 0; y < 240; y++) for (LONG x = 0; x < 240; x++) LPicS->Bits[y * LPicS->Stride + x] = im.Pixels[((h - side) / 2 + y * side / 240) * w + (w - side) / 2 + x * side / 240] | 0xFF000000;
    }
    ShFreePicture(&im);
    wcsncpy(LPic, Path, 219);
    ShInvalidateWindow(&Win);
}
static VOID LabelSaved(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    PSURFACE s = BigLabel();
    if (!s) return;
    if (!NT_SUCCESS(ShSavePicture(Path, s))) PkError(&Win, "CD Label", "The label couldn't be saved there.");
    else { ShFilesChanged(); PkInfo(&Win, "CD Label", "The label was saved: 1380 x 1380, a CD label (4.6 inches, or 11.7 cm, across) at 300 dots an inch."); }
    GdiFreeSurface(s);
}
static VOID LabelPrint(PVOID Ctx, LONG Printer)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Printer < 0) return;
    PSURFACE s = BigLabel();
    if (!s) return;
    if (!ShPrintSurface((ULONG)Printer, "CD Label", s)) PkError(&Win, "Print", "The label couldn't be printed.");
    GdiFreeSurface(s);
}

/* ------------------------------------------------------------ the window */
enum { EL_TASK = 20, EL_BACK = 30, EL_NEXT, EL_CANCEL, EL_LIST, EL_ADD, EL_ADDDIR, EL_REMOVE, EL_UP, EL_DOWN, EL_SIZE650, EL_SIZE700, EL_GAPS,
       EL_NAME, EL_SUB, EL_STYLE = 50, EL_PIC = 60, EL_NOPIC, EL_TRACKS, EL_SAVELABEL, EL_PRINT, EL_DRIVE = 70, EL_OPENFOLDER = 100 };
static WCHAR Drives[8]; static int NDrives, Drive;
static VOID FindDrives(VOID) { NDrives = 0; for (WCHAR l = L'D'; l <= L'Z' && NDrives < 8; l++) if (IoQueryDriveKind(l) == DRIVE_KIND_CDROM) Drives[NDrives++] = l; Drive = 0; }
static PCSTR const TaskName[4] = { "Make a data CD", "Make an audio CD", "Copy a CD", "Make a CD label" };
static PCSTR const TaskHint[4] = { "Files, pictures and folders, to keep or share.", "Your songs, to play in any CD player.", "Everything on the CD in the drive.", "A label for your disc, to print." };
static BOOLEAN CanNext(VOID)
{
    if (Busy || Job == J_HOME || Job == J_LABEL) return FALSE;
    if (Step == 0 && Job == J_DATA) return NData > 0 && DataBytes() <= CapBytes();
    if (Step == 0 && Job == J_AUDIO) return NSongs > 0 && SongsMs() <= CapMs();
    if (Step == 0 && Job == J_COPY) return NDrives > 0;
    return TRUE;
}
static RECT TaskR(RECT c, int i) { return MakeRect(c.left + 40 + (i % 2) * ((c.right - c.left - 100) / 2 + 20), c.top + 110 + (i / 2) * 110, (c.right - c.left - 100) / 2, 92); }
static RECT ListR(RECT c) { return MakeRect(c.left + 20, c.top + 76, c.right - c.left - 200, c.bottom - c.top - 76 - 110); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    /* the band along the top */
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 60), RGB(40, 90, 190), RGB(110, 170, 240));
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(c.left + 12, c.top + 6, 48, 48), 255);
    FontDraw(s, Apxw.FontDisplay, c.left + 72, c.top + 28, Job == J_HOME ? "Apex CD Burner Wizard" : TaskName[Job - 1], PK_WHITE);
    PCSTR sub = Job == J_HOME ? "What would you like to make?" : Step == 0 ? (Job == J_DATA ? "Add the files and folders to put on the CD." : Job == J_AUDIO ? "Add the songs, in the order you want them." : Job == J_COPY ? "Put the CD to copy in the drive." : "Design the label.")
              : Step == 1 ? "Name the disc." : Step == 2 ? "Making the disc..." : "Finished.";
    FontDraw(s, Apxw.FontUi, c.left + 72, c.top + 48, sub, RGB(220, 234, 255));
    if (Job == J_HOME) {
        PAPXIMAGE ic[4] = { IcoData, IcoAudio, IcoCopy, IcoLabel };
        for (int i = 0; i < 4; i++) {
            RECT r = TaskR(c, i);
            BOOLEAN hot = w->Hot == EL_TASK + i;
            GdiRoundRect(s, r, 6, hot ? RGB(232, 242, 255) : PK_WHITE, hot ? RGB(200, 222, 252) : RGB(244, 246, 250));
            GdiRoundFrame(s, r, 6, hot ? RGB(60, 120, 220) : RGB(180, 190, 210));
            if (ic[i]) GdiDrawImageScaled(s, ic[i], MakeRect(r.left + 14, r.top + 22, 48, 48), 255);
            FontDraw(s, Apxw.FontUiBold, r.left + 76, r.top + 38, TaskName[i], RGB(20, 50, 130));
            PkWrap(s, Apxw.FontUi, r.left + 76, r.top + 56, r.right - r.left - 86, TaskHint[i], RGB(70, 70, 80));
        }
        PkWrap(s, Apxw.FontUi, c.left + 40, c.bottom - 104, c.right - c.left - 80, "This computer's CD drive can't record, so the wizard makes each disc as a disc image in My Documents\\My CD Images: use it in a virtual CD drive, or record it on a computer with a CD writer.", RGB(90, 90, 100));
        PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, "Close", FALSE, TRUE);
        return;
    }
    LONG bx = c.right - 166;
    if (Step == 0 && (Job == J_DATA || Job == J_AUDIO)) {
        RECT lr = ListR(c), keep = s->Clip, cl;
        Cl99Sunken(s, lr, PK_WHITE);
        IntersectRect(&cl, &lr, &keep); GdiSetClip(s, &cl);
        int n = Job == J_DATA ? NData : NSongs, sel = Job == J_DATA ? SelData : SelSong;
        ITEM *it = Job == J_DATA ? Data : Songs;
        for (int i = ListTop; i < n; i++) {
            LONG y = lr.top + 2 + (i - ListTop) * 20;
            if (y > lr.bottom) break;
            if (i == sel) GdiFillRect(s, MakeRect(lr.left + 2, y, lr.right - lr.left - 4, 20), RGB(49, 106, 197));
            ULONG tc = i == sel ? PK_WHITE : PK_BLACK;
            PAPXIMAGE ic = Job == J_AUDIO ? IcoSong : it[i].Dir ? IcoFolder : IcoFile;
            if (ic) GdiDrawImageScaled(s, ic, MakeRect(lr.left + 6, y + 2, 16, 16), 255);
            CHAR nm[220], sz[40];
            if (Job == J_AUDIO) { _snprintf(nm, sizeof(nm), "%d.  %s", i + 1, it[i].Title); _snprintf(sz, sizeof(sz), "%lu:%02lu", it[i].Ms / 60000, it[i].Ms / 1000 % 60); }
            else { PkW2A(nm, sizeof(nm), ShLeafName(it[i].Path)); ULONGLONG b = it[i].Bytes; if (b >= 1024 * 1024) _snprintf(sz, sizeof(sz), "%lu.%lu MB", (ULONG)(b >> 20), (ULONG)((b & 0xFFFFF) * 10 >> 20)); else _snprintf(sz, sizeof(sz), "%lu KB", (ULONG)((b + 1023) >> 10)); }
            FontDrawFit(s, Apxw.FontUi, lr.left + 28, y + 15, nm, tc, lr.right - lr.left - 120);
            FontDraw(s, Apxw.FontUi, lr.right - 8 - FontMeasure(Apxw.FontUi, sz), y + 15, sz, tc);
        }
        if (!n) PkCentered(s, Apxw.FontUi, lr, Job == J_DATA ? "Click Add Files or Add a Folder." : "Click Add Songs (WAV or MP3).", RGB(130, 130, 140));
        GdiSetClip(s, &keep);
        PkButton(w, s, MakeRect(bx, lr.top, 146, 26), EL_ADD, Job == J_DATA ? "Add Files..." : "Add Songs...", FALSE, n < (Job == J_DATA ? MAX_ITEMS : 60));
        if (Job == J_DATA) PkButton(w, s, MakeRect(bx, lr.top + 32, 146, 26), EL_ADDDIR, "Add a Folder...", FALSE, n < MAX_ITEMS);
        PkButton(w, s, MakeRect(bx, lr.top + 64, 146, 26), EL_REMOVE, "Remove", FALSE, sel >= 0);
        PkButton(w, s, MakeRect(bx, lr.top + 96, 146, 26), EL_UP, "Move Up", FALSE, sel > 0);
        PkButton(w, s, MakeRect(bx, lr.top + 128, 146, 26), EL_DOWN, "Move Down", FALSE, sel >= 0 && sel < n - 1);
        PkLabel(s, bx, lr.top + 176, "The disc:");
        PkRadio(s, bx + 6, lr.top + 196, Job == J_DATA ? "650 MB" : "74 minutes", DiscSize == 0, TRUE);
        PkRadio(s, bx + 6, lr.top + 218, Job == J_DATA ? "700 MB" : "80 minutes", DiscSize == 1, TRUE);
        if (Job == J_AUDIO) PkCheck(s, bx, lr.top + 250, "2 seconds between", Gaps, TRUE);
        /* how full */
        LONG y = lr.bottom + 16;
        ULONGLONG used = Job == J_DATA ? DataBytes() : SongsMs(), cap = Job == J_DATA ? CapBytes() : CapMs();
        RECT bar = MakeRect(lr.left, y, lr.right - lr.left, 18);
        Cl99Sunken(s, bar, PK_WHITE);
        LONG fw = (LONG)(MIN(used, cap) * (ULONGLONG)(bar.right - bar.left - 4) / cap);
        GdiGradientRect(s, MakeRect(bar.left + 2, bar.top + 2, fw, 14), used > cap ? RGB(240, 90, 80) : RGB(110, 200, 110), used > cap ? RGB(190, 30, 30) : RGB(40, 150, 60));
        CHAR m[120];
        if (Job == J_DATA) _snprintf(m, sizeof(m), "%lu MB of %lu MB%s", (ULONG)(used >> 20), (ULONG)(cap >> 20), used > cap ? ": too much for one CD - remove some." : "");
        else _snprintf(m, sizeof(m), "%lu:%02lu of %lu:00%s", (ULONG)(used / 60000), (ULONG)(used / 1000 % 60), (ULONG)(cap / 60000), used > cap ? ": too long for one CD - remove a song." : "");
        FontDraw(s, Apxw.FontUi, lr.left, y + 36, m, used > cap ? RGB(190, 30, 30) : PK_BLACK);
    } else if (Step == 0 && Job == J_COPY) {
        LONG y = c.top + 90;
        if (!NDrives) PkWrap(s, Apxw.FontUi, c.left + 40, y, c.right - c.left - 80, "This computer has no CD drive.", PK_BLACK);
        else {
            PkLabel(s, c.left + 40, y, "Copy the CD in drive:");
            for (int i = 0; i < NDrives; i++) {
                CHAR d[40]; _snprintf(d, sizeof(d), "CD Drive (%c:)", (CHAR)Drives[i]);
                PkRadio(s, c.left + 56, y + 24 + i * 22, d, Drive == i, TRUE);
            }
            PkWrap(s, Apxw.FontUi, c.left + 40, y + 40 + NDrives * 22, c.right - c.left - 80, "Everything on the CD - its files and folders, with their long names - is copied into a disc image you can use in a virtual drive or record on another computer. (Music CDs and copy-protected discs can't be copied.)", RGB(80, 80, 90));
        }
    } else if (Step == 0 && Job == J_LABEL) {
        RECT pv = MakeRect(c.left + 24, c.top + 74, 300, 300);
        PSURFACE t = GdiCreateSurface(300, 300);
        if (t) { DrawLabel(t, 300); RECT keep = s->Clip, cl; IntersectRect(&cl, &pv, &keep); GdiSetClip(s, &cl); GdiBlit(s, pv.left, pv.top, t); GdiSetClip(s, &keep); GdiFreeSurface(t); }
        LONG x = c.left + 344, y = c.top + 76;
        PkLabel(s, x, y + 4, "Title:"); FName.R = MakeRect(x + 70, y, c.right - x - 90, 22); PkField(s, &FName, LFocus == EL_NAME || LFocus == 0);
        PkLabel(s, x, y + 34, "Under it:"); FSub.R = MakeRect(x + 70, y + 30, c.right - x - 90, 22); PkField(s, &FSub, LFocus == EL_SUB);
        PkLabel(s, x, y + 68, "Style:");
        for (int i = 0; i < 6; i++) {
            RECT r = MakeRect(x + 70 + (i % 3) * 82, y + 64 + (i / 3) * 34, 76, 28);
            GdiGradientRect(s, r, StyleA[i], StyleB[i]);
            if (i == LStyle) for (int k = 0; k < 2; k++) GdiRoundFrame(s, InflateRectR(r, 2 + k), 0, PK_BLACK);
            PkCentered(s, Apxw.FontSmall, r, StyleName[i], StyleText[i]);
        }
        PkButton(w, s, MakeRect(x, y + 146, 120, 26), EL_PIC, "Picture...", FALSE, TRUE);
        PkButton(w, s, MakeRect(x + 128, y + 146, 120, 26), EL_NOPIC, "No Picture", FALSE, LPicS != NULL);
        PkCheck(s, x, y + 188, NSongs ? "List the audio CD's songs" : "List the songs (make an audio CD first)", LTracks && NSongs, NSongs > 0);
        PkButton(w, s, MakeRect(x, y + 230, 120, 28), EL_SAVELABEL, "Save Picture...", TRUE, TRUE);
        PkButton(w, s, MakeRect(x + 128, y + 230, 120, 28), EL_PRINT, "Print...", FALSE, TRUE);
    } else if (Step == 1) {
        LONG y = c.top + 100;
        PkLabel(s, c.left + 40, y + 4, "CD name:");
        FName.R = MakeRect(c.left + 130, y, 280, 22); PkField(s, &FName, TRUE);
        CHAR d[260], m[400]; PkW2A(d, sizeof(d), ImgDir);
        _snprintf(m, sizeof(m), Job == J_AUDIO ? "The disc will be made in %s as two files: <name>.bin (the music, as CD audio) and <name>.cue (the list of tracks). Open the .cue file to record it or play it." :
                  "The disc will be made in %s as a disc image, <name>.iso.", d);
        PkWrap(s, Apxw.FontUi, c.left + 40, y + 44, c.right - c.left - 80, m, RGB(60, 60, 70));
    } else if (Step >= 2) {
        LONG y = c.top + 100;
        if (Busy) {
            PkProgress(s, MakeRect(c.left + 40, y, c.right - c.left - 80, 20), (ULONG)Prog, 1000);
            FontDraw(s, Apxw.FontUi, c.left + 40, y + 42, Status, PK_BLACK);
        } else if (NT_SUCCESS(Result)) {
            CHAR d[260], m[400]; PkW2A(d, sizeof(d), OutPath);
            _snprintf(m, sizeof(m), "The disc is made:\n\n%s%s", d, Job == J_AUDIO ? "\n(and its .cue sheet beside it)" : "");
            PkWrap(s, Apxw.FontUi, c.left + 40, y, c.right - c.left - 80, m, PK_BLACK);
            PkButton(w, s, MakeRect(c.left + 40, y + 110, 180, 26), EL_OPENFOLDER, "Open My CD Images", FALSE, TRUE);
        } else PkWrap(s, Apxw.FontUi, c.left + 40, y, c.right - c.left - 80, Result == STATUS_CANCELLED ? "The disc wasn't made: you cancelled." :
                      Result == STATUS_DEVICE_BUSY ? "The CD Writing Wizard is making a disc: wait for it to finish, then try again." :
                      Job == J_COPY ? "The CD couldn't be read. Check there's a CD in the drive (a data CD, not a music CD)." : "The disc couldn't be made. Check that the files are all still there and that there's room on the disk.", PK_BLACK);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), PK_SHADOW);
    BOOLEAN can = CanNext();
    PkButton(w, s, MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK, "< Back", FALSE, !Busy);
    if (Job != J_LABEL && Step < 2) PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT, Step == 1 ? "Make CD" : "Next >", TRUE, can);
    if (Step == 3 || (Step == 2 && !Busy)) PkButton(w, s, MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT, "Finish", TRUE, TRUE);
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL, Busy ? "Cancel" : "Close", FALSE, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    #define HT(rr, id) do { r = (rr); if (PtInRect(&r, x, y)) return (id); } while (0)
    HT(MakeRect(c.right - 92, c.bottom - 36, 80, 24), EL_CANCEL);
    if (Job == J_HOME) { for (int i = 0; i < 4; i++) HT(TaskR(c, i), EL_TASK + i); return 0; }
    HT(MakeRect(c.right - 270, c.bottom - 36, 80, 24), EL_BACK);
    HT(MakeRect(c.right - 186, c.bottom - 36, 80, 24), EL_NEXT);
    LONG bx = c.right - 166;
    if (Step == 0 && (Job == J_DATA || Job == J_AUDIO)) {
        RECT lr = ListR(c);
        HT(lr, EL_LIST);
        HT(MakeRect(bx, lr.top, 146, 26), EL_ADD);
        if (Job == J_DATA) HT(MakeRect(bx, lr.top + 32, 146, 26), EL_ADDDIR);
        HT(MakeRect(bx, lr.top + 64, 146, 26), EL_REMOVE);
        HT(MakeRect(bx, lr.top + 96, 146, 26), EL_UP);
        HT(MakeRect(bx, lr.top + 128, 146, 26), EL_DOWN);
        HT(PkRadio(NULL, bx + 6, lr.top + 196, "80 minutes", 0, 1), EL_SIZE650);
        HT(PkRadio(NULL, bx + 6, lr.top + 218, "80 minutes", 0, 1), EL_SIZE700);
        if (Job == J_AUDIO) HT(PkCheck(NULL, bx, lr.top + 250, "2 seconds between", 0, 1), EL_GAPS);
    }
    if (Step == 0 && Job == J_COPY) for (int i = 0; i < NDrives; i++) HT(PkRadio(NULL, c.left + 56, c.top + 114 + i * 22, "CD Drive (D:)", 0, 1), EL_DRIVE + i);
    if (Step == 0 && Job == J_LABEL) {
        LONG lx = c.left + 344, ly = c.top + 76;
        HT(MakeRect(lx + 70, ly, c.right - lx - 90, 22), EL_NAME);
        HT(MakeRect(lx + 70, ly + 30, c.right - lx - 90, 22), EL_SUB);
        for (int i = 0; i < 6; i++) HT(MakeRect(lx + 70 + (i % 3) * 82, ly + 64 + (i / 3) * 34, 76, 28), EL_STYLE + i);
        HT(MakeRect(lx, ly + 146, 120, 26), EL_PIC);
        HT(MakeRect(lx + 128, ly + 146, 120, 26), EL_NOPIC);
        HT(PkCheck(NULL, lx, ly + 188, "List the audio CD's songs", 0, 1), EL_TRACKS);
        HT(MakeRect(lx, ly + 230, 120, 28), EL_SAVELABEL);
        HT(MakeRect(lx + 128, ly + 230, 120, 28), EL_PRINT);
    }
    if (Step == 1) HT(MakeRect(c.left + 130, c.top + 100, 280, 22), EL_NAME);
    if (Step >= 2 && !Busy && NT_SUCCESS(Result)) HT(MakeRect(c.left + 40, c.top + 210, 180, 26), EL_OPENFOLDER);
    #undef HT
    return 0;
}
static VOID AddData(PCWSTR Path, BOOLEAN Dir)
{
    if (!Path || NData >= MAX_ITEMS) return;
    for (int i = 0; i < NData; i++) if (!_wcsicmp(Data[i].Path, Path)) return;
    ITEM *it = &Data[NData];
    memset(it, 0, sizeof(*it));
    wcsncpy(it->Path, Path, 219);
    it->Dir = Dir || PkIsFolder(Path);
    if (it->Dir) it->Bytes = FolderBytes(Path, 0);
    else { HANDLE h; FILE_STANDARD_INFORMATION fi; if (NT_SUCCESS(ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE))) { if (NT_SUCCESS(ZwQueryInformationFile(h, &fi, sizeof(fi), FileStandardInformation))) it->Bytes = fi.EndOfFile.QuadPart; ZwClose(h); } }
    SelData = NData++;
    ShInvalidateWindow(&Win);
}
static VOID FilePicked(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); AddData(Path, FALSE); }
static VOID FolderPicked(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); AddData(Path, TRUE); }
static VOID SongPicked(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path || NSongs >= 60) return;
    ITEM *it = &Songs[NSongs];
    memset(it, 0, sizeof(*it));
    wcsncpy(it->Path, Path, 219);
    if (!SongInfo(it)) { PkError(&Win, "Add Songs", "That song couldn't be read: the wizard takes WAV and MP3 files."); return; }
    SelSong = NSongs++;
    ShInvalidateWindow(&Win);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    WCHAR d[260];
    ITEM *it = Job == J_DATA ? Data : Songs;
    int *n = Job == J_DATA ? &NData : &NSongs, *sel = Job == J_DATA ? &SelData : &SelSong;
    switch (id) {
    case EL_CANCEL: if (Busy) Cancel = TRUE; else ShRequestClose(w); return;
    case EL_TASK: case EL_TASK + 1: case EL_TASK + 2: case EL_TASK + 3:
        Job = J_DATA + id - EL_TASK; Step = 0; ListTop = 0;
        if (Job == J_COPY) { FindDrives(); ShEditSet(&FName.E, "Copy of a CD", FALSE); }
        else if (Job == J_AUDIO && !FName.E.Text[0]) ShEditSet(&FName.E, "My Music CD", FALSE);
        else if (!FName.E.Text[0]) ShEditSet(&FName.E, "My CD", FALSE);
        LFocus = 0;
        break;
    case EL_BACK: if (Step > 0 && Step < 2) Step--; else if (Step >= 2) Step = 1; else Job = J_HOME; break;
    case EL_NEXT:
        if (Step == 0) Step = 1;
        else if (Step == 1) Begin();
        else { Job = J_HOME; Step = 0; }
        break;
    case EL_LIST: { RECT lr = ListR(c); int i = ListTop + (int)((y - lr.top - 2) / 20); *sel = i >= 0 && i < *n ? i : -1; break; }
    case EL_ADD:
        if (Job == J_DATA) { ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE); ShFileDialogEx(w, FALSE, "Add Files", d, L"", L"", "All files", FilePicked, NULL); }
        else { ShGetUserFolder(L"Music", d, ARRAYSIZE(d), TRUE); ShFileDialogEx(w, FALSE, "Add Songs", d, L"", L".mp3", "Songs (.mp3, .wav)", SongPicked, NULL); }
        break;
    case EL_ADDDIR: ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE); ShFolderDialog(w, "Add a Folder", d, "Choose a folder to put on the CD:", FolderPicked, NULL); break;
    case EL_REMOVE: if (*sel >= 0) { memmove(&it[*sel], &it[*sel + 1], (*n - *sel - 1) * sizeof(ITEM)); (*n)--; if (*sel >= *n) *sel = *n - 1; } break;
    case EL_UP: case EL_DOWN: { int to = *sel + (id == EL_UP ? -1 : 1); if (*sel >= 0 && to >= 0 && to < *n) { ITEM t = it[*sel]; it[*sel] = it[to]; it[to] = t; *sel = to; } break; }
    case EL_SIZE650: DiscSize = 0; break;
    case EL_SIZE700: DiscSize = 1; break;
    case EL_GAPS: Gaps = !Gaps; break;
    case EL_NAME: LFocus = EL_NAME; PkFieldClick(&FName, x); break;
    case EL_SUB: LFocus = EL_SUB; PkFieldClick(&FSub, x); break;
    case EL_PIC: ShGetUserFolder(L"Pictures", d, ARRAYSIZE(d), TRUE); ShFileDialogEx(w, FALSE, "Choose a Picture", d, L"", L".jpg", "Pictures (.jpg, .png, .gif, .bmp)", PicChosen, NULL); break;
    case EL_NOPIC: if (LPicS) { GdiFreeSurface(LPicS); LPicS = NULL; } break;
    case EL_TRACKS: LTracks = !LTracks; break;
    case EL_SAVELABEL: { ShGetUserFolder(L"Pictures", d, ARRAYSIZE(d), TRUE); WCHAR nm[100], f[110]; SafeName(FName.E.Text, nm, 90); _snwprintf(f, ARRAYSIZE(f), L"%s label.png", nm); ShFileDialogEx(w, TRUE, "Save the Label", d, f, L".png", "Pictures (.png, .jpg)", LabelSaved, NULL); break; }
    case EL_PRINT: ShPrintDialog(w, "Print the CD Label", LabelPrint, NULL); break;
    case EL_OPENFOLDER: ShOpenPath(w, ImgDir); break;
    default:
        if (id >= EL_STYLE && id < EL_STYLE + 6) LStyle = id - EL_STYLE;
        if (id >= EL_DRIVE && id < EL_DRIVE + 8) Drive = id - EL_DRIVE;
        break;
    }
    if (Job == J_COPY && Step == 1 && NDrives) _snwprintf(CopyFrom, ARRAYSIZE(CopyFrom), L"%c:\\", Drives[Drive]);
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if ((Step == 1 || (Job == J_LABEL && LFocus != EL_SUB)) && PkFieldKey(&FName, k)) { ShInvalidateWindow(w); return; }
    if (Job == J_LABEL && LFocus == EL_SUB && PkFieldKey(&FSub, k)) { ShInvalidateWindow(w); return; }
    if (k->Code == 0x53 && Step == 0) Click(w, EL_REMOVE, 0, 0, FALSE);
    else if (k->Code == 0x1C && CanNext()) Click(w, EL_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01) Click(w, EL_CANCEL, 0, 0, FALSE);
}
static VOID Wheel(PSHWINDOW w, LONG d) { int n = Job == J_DATA ? NData : NSongs; ListTop = CLAMP(ListTop - (int)d * 3, 0, MAX(0, n - 5)); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w)
{
    static BOOLEAN was; static ULONG b;
    if (Busy || was) { if ((ULONG)KeQueryTickCount() / 200 != b) { b = (ULONG)KeQueryTickCount() / 200; ShInvalidateWindow(w); } }
    if (was && !Busy) { Step = 3; ShFilesChanged(); ShInvalidateWindow(w); }
    was = Busy;
    static ULONG cb; if ((Step == 1 || Job == J_LABEL) && (ULONG)KeQueryTickCount() / 530 != cb) { cb = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); }
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Busy) { Cancel = TRUE; return FALSE; } return TRUE; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"CDBURNER.AIM"); Icon16 = PkIcon(Args, L"CDBURN16.AIM");
        IcoData = PkIcon(Args, L"CDDATA.AIM"); IcoAudio = PkIcon(Args, L"CDAUDIO.AIM"); IcoCopy = PkIcon(Args, L"CDCOPY.AIM"); IcoLabel = PkIcon(Args, L"CDLABEL.AIM");
        IcoFile = PkIcon(Args, L"FILE16.AIM"); IcoFolder = PkIcon(Args, L"FOLDER16.AIM"); IcoSong = PkIcon(Args, L"SONG16.AIM");
        WCHAR docs[260];
        ShGetUserFolder(L"Documents", docs, ARRAYSIZE(docs), TRUE);
        _snwprintf(ImgDir, ARRAYSIZE(ImgDir), L"%s\\My CD Images", docs);
        _snwprintf(WorkDir, ARRAYSIZE(WorkDir), L"%s\\My CD Images\\Being Written", docs);
        ShEditSet(&FSub.E, "", FALSE);
        Win.Title = "Apex CD Burner Wizard"; Win.Icon = Icon16; Win.FixedSize = TRUE;
        RECT wa = ShWorkArea();
        LONG W = MIN(680L, wa.right - wa.left), H = MIN(500L, wa.bottom - wa.top);
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - W) / 2, wa.top + (wa.bottom - wa.top - H) / 2, W, H);
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick; Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
