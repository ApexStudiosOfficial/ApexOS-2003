/*
 * admintools.c - Administrative Tools, in Control Panel: one window, four tools down the left.
 *
 *   Disk Management     the disks, their partitions and volumes; new / format / delete /
 *                       mark active / initialize (the work runs on a thread of its own)
 *   Event Viewer        the system's event log: every line the kernel and drivers report,
 *                       with when, who and how serious; filter, read, save, clear
 *   Network Utilities   the connection's settings, and ping / name lookup / port check
 *   System              what the computer is and how it's doing, its devices, and
 *                       maintenance jobs (temporary files, disk caches, the IP address)
 *   Services            the drivers started at boot and the kernel's system threads, what
 *                       state each is in and how to turn one off (Milestone 24)
 *   Performance Monitor live graphs of processor, memory, kernel pool, network and threads
 *                       over the last 100 seconds, with last / average / minimum / maximum
 */
#include "shell.h"

SHWINDOW AdminToolsWindow;

enum { TOOL_DISK, TOOL_EVENTS, TOOL_NET, TOOL_SYS, TOOL_SVC, TOOL_PERF, TOOL_COUNT };
static const PCSTR ToolNames[TOOL_COUNT] = { "Disk Management", "Event Viewer", "Network Utilities", "System", "Services", "Performance Monitor" };
static ULONG Tool = TOOL_DISK;

enum {
    EL_TOOL = EL_FIRST,                 /* + tool */
    EL_BTN = 20,                        /* + button index of the current tool */
    EL_VOL = 100,                       /* + volume row */
    EL_PART = 200,                      /* + disk * 16 + slot */
    EL_EVROW = 400,                     /* + visible row */
    EL_FILTER = 380,                    /* + filter */
    EL_HOST = 390,
    EL_SVROW = 520,                     /* + visible row */
    EL_CTR = 620,                       /* + counter */
};

#define NAV_W   196
#define ROW_H   20

static ULONG Ink = RGB(0, 0, 0), Grey = RGB(96, 96, 96), Line = RGB(192, 192, 192);     /* Apex99: Windows 2000's plain colours */

/* ================================================================ shared helpers */
static RECT Pane(RECT c) { return (RECT){ c.left + NAV_W + 1, c.top, c.right, c.bottom }; }

static VOID Header(PSURFACE s, RECT p, PAPXIMAGE Icon, PCSTR Title, PCSTR Sub)
{
    GdiFillRect(s, MakeRect(p.left, p.top, p.right - p.left, 58), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(p.left, p.top + 56, p.right - p.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(p.left, p.top + 57, p.right - p.left, 1), RGB(255, 255, 255));
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(p.left + 14, p.top + 12, 32, 32), 255);
    FontDraw(s, Apxw.FontUiBold, p.left + 60, p.top + 27, Title, RGB(0, 0, 0));
    FontDrawFit(s, Apxw.FontUi, p.left + 60, p.top + 45, Sub, Grey, p.right - p.left - 70);
}

static VOID TableHead(PSURFACE s, RECT l, PCSTR const *Cols, const LONG *X, int N)
{
    Cl99Sunken(s, l, RGB(255, 255, 255));            /* Apex99: a sunken list with raised column buttons */
    for (int i = 0; i < N; i++) {
        if (X[i] >= l.right - l.left - 20) break;
        LONG x0 = i ? l.left + X[i] - 6 : l.left + 2;
        LONG x1 = i + 1 < N && X[i + 1] < l.right - l.left - 20 ? l.left + X[i + 1] - 6 : l.right - 2;
        RECT hb = MakeRect(x0, l.top + 2, x1 - x0, 21);
        GdiFillRect(s, hb, ShY2kFace);
        Cl99Raised(s, hb);
        FontDraw(s, Apxw.FontUi, l.left + X[i], l.top + 16, Cols[i], RGB(0, 0, 0));
    }
}

/* buttons along the bottom of the pane, right to left */
static RECT BtnRect(RECT p, int i, int n)
{
    LONG w = 104, gap = 6;
    LONG x0 = p.right - 12 - n * w - (n - 1) * gap;
    return MakeRect(x0 + i * (w + gap), p.bottom - 34, w, 23);
}
static VOID Buttons(PSHWINDOW w, PSURFACE s, RECT p, PCSTR const *Names, const BOOLEAN *Enabled, int n)
{
    for (int i = 0; i < n; i++) {
        RECT r = BtnRect(p, i, n);
        Cl99Button(s, r, Names[i], w->Pressed == EL_BTN + i, FALSE, !Enabled || Enabled[i]);
    }
}

/* text broken into lines that fit Width; returns the y after the last line */
static LONG DrawWrapped(PSURFACE s, PAPXFONT F, LONG x, LONG y, LONG Width, PCSTR Text, ULONG Color, LONG MaxLines)
{
    ULONG len = (ULONG)strlen(Text), at = 0;
    LONG lines = 0;
    while (at < len && lines < MaxLines) {
        ULONG fit = 0, lastSpace = 0;
        while (at + fit < len && Text[at + fit] != '\n' && FontMeasureN(F, Text + at, fit + 1) <= Width) {
            if (Text[at + fit] == ' ') lastSpace = fit;
            fit++;
        }
        ULONG take = fit;
        if (at + fit < len && Text[at + fit] != '\n' && lastSpace) take = lastSpace;
        if (!take && at + fit < len && Text[at + fit] != '\n') take = 1;
        if (s) FontDrawN(s, F, x, y, Text + at, take, Color);
        at += take;
        while (at < len && (Text[at] == ' ' || Text[at] == '\n')) { BOOLEAN nl = Text[at] == '\n'; at++; if (nl) break; }
        y += F->LineHeight + 2;
        lines++;
    }
    return y;
}

/* a job on a thread of its own, and the shell told when it's done */
static volatile BOOLEAN Busy, Dirty;
static CHAR BusyText[96];

static VOID Message(PCSTR Title, PCSTR Text, SH_MB_ICON Icon)
{
    static const PCSTR ok[] = { "OK" };
    ShMessageBox(&AdminToolsWindow, Title, Text, Icon, ok, 1, 0, 0, NULL, NULL);
}

/* ================================================================ Disk Management */
typedef struct {
    WCHAR Letter;
    ULONG Kind;
    BOOLEAN Present;
    CHAR Label[40], Fs[16];
    ULONGLONG Total, Free;
} VOLINFO;
static VOLINFO Vols[26];
static ULONG VolCount;
static DISK_LAYOUT Disks[4];
static STORAGE_DEVICE_SUMMARY Devs[8];
static ULONG DiskCount, DevCount;

/* one block on a disk's bar: a partition, or space nothing uses */
typedef struct { BOOLEAN Free; ULONG Part; ULONGLONG Start, Sectors; } BLOCK;
static BLOCK Blocks[4][9];
static ULONG BlockCount[4];
static LONG SelDisk = -1, SelBlock = -1, SelVol = -1;

static VOID QueryVol(VOLINFO *v)
{
    WCHAR root[] = L"X:\\";
    root[0] = v->Letter;
    HANDLE h;
    v->Present = FALSE;
    v->Label[0] = v->Fs[0] = 0;
    v->Total = v->Free = 0;
    if (!NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) return;
    FILE_FS_SIZE_INFORMATION si;
    FILE_FS_VOLUME_INFORMATION vi;
    FILE_FS_ATTRIBUTE_INFORMATION ai;
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &si, sizeof(si), FileFsSizeInformation))) {
        ULONGLONG cl = (ULONGLONG)si.SectorsPerAllocationUnit * si.BytesPerSector;
        v->Total = si.TotalAllocationUnits.QuadPart * cl;
        v->Free = si.AvailableAllocationUnits.QuadPart * cl;
    }
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &vi, sizeof(vi), FileFsVolumeInformation)))
        ShUtf16ToUtf8(v->Label, sizeof(v->Label), vi.VolumeLabel, vi.VolumeLabelLength / 2);
    if (NT_SUCCESS(ZwQueryVolumeInformationFile(h, &ai, sizeof(ai), FileFsAttributeInformation))) {
        ShUtf16ToUtf8(v->Fs, sizeof(v->Fs), ai.FileSystemName, ai.FileSystemNameLength / 2);
        if (ai.FileSystemAttributes & FILE_READ_ONLY_VOLUME) v->Free = 0;
    }
    v->Present = TRUE;
    ZwClose(h);
}

static VOID DiskRefresh(VOID)
{
    VolCount = 0;
    for (WCHAR l = 'A'; l <= 'Z'; l++) {
        ULONG k = IoQueryDriveKind(l);
        if (k == DRIVE_KIND_NONE) continue;
        VOLINFO *v = &Vols[VolCount++];
        memset(v, 0, sizeof(*v));
        v->Letter = l;
        v->Kind = k;
        if (k != DRIVE_KIND_FLOPPY) QueryVol(v);
    }
    DevCount = KeHasBootOption("/NODISK") ? 0 : IoQueryStorageDevices(Devs, 8);
    DiskCount = 0;
    for (ULONG i = 0; i < DevCount && DiskCount < 4; i++) {
        if (Devs[i].Type != FILE_DEVICE_DISK) continue;
        DISK_LAYOUT *d = &Disks[DiskCount];
        if (!NT_SUCCESS(IoQueryDiskLayout(Devs[i].Number, d))) continue;
        /* the bar: partitions in disk order, with the gaps between them (1 MB or more) */
        BLOCK *b = Blocks[DiskCount];
        ULONG n = 0;
        ULONGLONG at = 2048;
        for (ULONG p = 0; p < d->Count && n < 8; p++) {
            DISK_PARTITION *q = &d->Partitions[p];
            if (q->StartLba > at + 16384 && n < 8) b[n++] = (BLOCK){ TRUE, 0, at, q->StartLba - at };
            b[n++] = (BLOCK){ FALSE, p, q->StartLba, q->Sectors };
            at = q->StartLba + q->Sectors;
        }
        if (d->Initialized && d->Sectors > at + 16384 && n < 9) b[n++] = (BLOCK){ TRUE, 0, (at + 2047) & ~2047ULL, d->Sectors - ((at + 2047) & ~2047ULL) };
        if (!d->Initialized) n = 0;
        BlockCount[DiskCount] = n;
        DiskCount++;
    }
    if (SelDisk >= (LONG)DiskCount) SelDisk = SelBlock = -1;
    if (SelDisk >= 0 && SelBlock >= (LONG)BlockCount[SelDisk]) SelBlock = -1;
    if (SelVol >= (LONG)VolCount) SelVol = -1;
}

static PCSTR PartType(UCHAR t)
{
    switch (t) {
    case 0x0B: case 0x0C: return "FAT32";
    case 0x06: case 0x0E: case 0x04: case 0x01: return "FAT";
    case 0x07: return "NTFS/exFAT";
    case 0x83: return "Linux";
    case 0x82: return "Linux swap";
    case 0xEE: return "GPT";
    case 0x05: case 0x0F: return "Extended";
    default: return "Unknown";
    }
}

static PCSTR KindName(ULONG k)
{
    switch (k) {
    case DRIVE_KIND_CDROM: return "CD-ROM";
    case DRIVE_KIND_FLOPPY: return "Floppy";
    case DRIVE_KIND_REMOVABLE: return "Removable";
    case DRIVE_KIND_SHARED: return "Shared folder";
    default: return "Basic";
    }
}

static RECT VolList(RECT p) { return (RECT){ p.left + 14, p.top + 70, p.right - 14, p.top + 70 + 26 + 6 * ROW_H }; }
static RECT DiskRow(RECT p, ULONG i) { RECT l = VolList(p); return MakeRect(p.left + 14, l.bottom + 14 + (LONG)i * 74, p.right - p.left - 28, 66); }
static RECT BlockRect(RECT p, ULONG d, ULONG b)
{
    RECT r = DiskRow(p, d);
    LONG x0 = r.left + 130, w = r.right - x0 - 4;
    ULONGLONG total = MAX(Disks[d].Sectors, 1ULL);
    /* proportional, but every block at least 70 pixels so it can be read and clicked */
    ULONG n = BlockCount[d];
    LONG minw = 70, room = w - (LONG)n * minw;
    if (room < 0) room = 0;
    LONG x = x0;
    for (ULONG i = 0; i < b; i++) x += minw + (LONG)(Blocks[d][i].Sectors * (ULONGLONG)room / total);
    LONG bw = minw + (LONG)(Blocks[d][b].Sectors * (ULONGLONG)room / total);
    if (b == n - 1) bw = r.right - 4 - x;
    return MakeRect(x, r.top + 4, bw - 3, r.bottom - r.top - 8);
}

static DISK_PARTITION *SelPart(VOID)
{
    if (SelDisk < 0 || SelBlock < 0) return NULL;
    BLOCK *b = &Blocks[SelDisk][SelBlock];
    return b->Free ? NULL : &Disks[SelDisk].Partitions[b->Part];
}

enum { DB_NEW, DB_FORMAT, DB_DELETE, DB_ACTIVE, DB_INIT, DB_REFRESH, DB_COUNT };
static const PCSTR DiskBtns[DB_COUNT] = { "New Partition", "Format...", "Delete", "Mark Active", "Initialize Disk", "Refresh" };

static VOID DiskEnabled(BOOLEAN *e)
{
    DISK_PARTITION *q = SelPart();
    BOOLEAN sys = q && q->Letter == 'C';
    BOOLEAN freeSel = SelDisk >= 0 && SelBlock >= 0 && Blocks[SelDisk][SelBlock].Free;
    BOOLEAN uninit = SelDisk >= 0 && !Disks[SelDisk].Initialized;
    e[DB_NEW] = !Busy && freeSel && !Disks[SelDisk].Gpt && Disks[SelDisk].Count < 4;
    e[DB_FORMAT] = !Busy && q && !sys;
    e[DB_DELETE] = !Busy && q && !sys;
    e[DB_ACTIVE] = !Busy && q && !q->Active;
    e[DB_INIT] = !Busy && uninit;
    e[DB_REFRESH] = !Busy;
}

static VOID PaintDisk(PSHWINDOW w, PSURFACE s, RECT p)
{
    Header(s, p, ShIcons.Hdd, "Disk Management", "Volumes, the disks they're on, and their partitions. Click a block on a disk to work with it.");
    RECT l = VolList(p);
    static const PCSTR cols[] = { "Volume", "Type", "File System", "Status", "Capacity", "Free Space", "% Free" };
    LONG lw = l.right - l.left;
    LONG xs[] = { 8, lw * 27 / 100, lw * 39 / 100, lw * 51 / 100, lw * 67 / 100, lw * 78 / 100, lw * 90 / 100 };
    TableHead(s, l, cols, xs, 7);
    for (ULONG i = 0; i < VolCount && i < 6; i++) {
        VOLINFO *v = &Vols[i];
        RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)i * ROW_H, lw - 2, ROW_H);
        BOOLEAN sel = (LONG)i == SelVol;
        if (sel) GdiFillRect(s, r, ShY2kHot);
        else if (w->Hot == EL_VOL + (int)i) GdiFillRect(s, r, RGB(232, 242, 252));
        ULONG ink = sel ? RGB(255, 255, 255) : Ink;
        CHAR b[64], t[32];
        PAPXIMAGE ic = v->Kind == DRIVE_KIND_CDROM ? ShIcons.Cd16 : v->Kind == DRIVE_KIND_FLOPPY ? ShIcons.Floppy16
                     : v->Kind == DRIVE_KIND_REMOVABLE ? ShIcons.Usb16 : v->Kind == DRIVE_KIND_SHARED ? ShIcons.Network16 : ShIcons.Hdd16;
        if (ic) GdiDrawImage(s, ic, r.left + 6, r.top + 2, 255);
        _snprintf(b, sizeof(b), "%s (%c:)", v->Label[0] ? v->Label : v->Kind == DRIVE_KIND_CDROM ? "CD Drive" : v->Kind == DRIVE_KIND_FLOPPY ? "Floppy" : "Local Disk", (CHAR)v->Letter);
        FontDrawFit(s, Apxw.FontUi, r.left + 26, r.top + 15, b, ink, xs[1] - 30);
        FontDraw(s, Apxw.FontUi, l.left + xs[1], r.top + 15, KindName(v->Kind), ink);
        FontDraw(s, Apxw.FontUi, l.left + xs[2], r.top + 15, v->Present ? (v->Fs[0] ? v->Fs : "RAW") : "", ink);
        PCSTR st = !v->Present ? (v->Kind == DRIVE_KIND_CDROM || v->Kind == DRIVE_KIND_FLOPPY ? "No media" : "Not ready")
                 : v->Letter == 'C' ? "Healthy (System)" : "Healthy";
        FontDrawFit(s, Apxw.FontUi, l.left + xs[3], r.top + 15, st, ink, xs[4] - xs[3] - 8);
        if (v->Present && v->Total) {
            ShFormatSize(t, sizeof(t), v->Total);
            FontDraw(s, Apxw.FontUi, l.left + xs[4], r.top + 15, t, ink);
            ShFormatSize(t, sizeof(t), v->Free);
            FontDraw(s, Apxw.FontUi, l.left + xs[5], r.top + 15, t, ink);
            _snprintf(t, sizeof(t), "%u %%", (ULONG)(v->Free * 100 / v->Total));
            FontDraw(s, Apxw.FontUi, l.left + xs[6], r.top + 15, t, ink);
        }
    }
    if (!VolCount) FontDraw(s, Apxw.FontUi, l.left + 10, l.top + 44, "No drives.", Grey);

    /* the disks */
    ULONG row = 0;
    for (ULONG i = 0; i < DevCount && row < 5; i++) {
        BOOLEAN cd = Devs[i].Type != FILE_DEVICE_DISK;
        ULONG d = 0;
        if (!cd) { while (d < DiskCount && Disks[d].Disk != Devs[i].Number) d++; if (d >= DiskCount) continue; }
        RECT r = DiskRow(p, row);
        if (r.bottom > p.bottom - 48) break;
        GdiFillRect(s, r, RGB(250, 251, 253));
        GdiRoundFrame(s, r, 0, RGB(170, 178, 190));
        GdiFillRect(s, MakeRect(r.left + 1, r.top + 1, 124, r.bottom - r.top - 2), RGB(232, 236, 242));
        CHAR b[64], t[32];
        _snprintf(b, sizeof(b), cd ? "CD-ROM %u" : "Disk %u", Devs[i].Number);
        FontDraw(s, Apxw.FontUiBold, r.left + 8, r.top + 18, b, Ink);
        ShFormatSize(t, sizeof(t), Devs[i].SizeBytes);
        FontDraw(s, Apxw.FontSmall, r.left + 8, r.top + 34, cd ? "DVD / CD" : (Disks[d].Initialized ? "Basic" : "Not initialized"), Grey);
        FontDraw(s, Apxw.FontSmall, r.left + 8, r.top + 48, cd ? "" : t, Grey);
        FontDraw(s, Apxw.FontSmall, r.left + 8, r.top + 61, "Online", Grey);
        if (cd) {
            RECT b2 = MakeRect(r.left + 130, r.top + 4, r.right - r.left - 134, r.bottom - r.top - 8);
            GdiFillRect(s, b2, RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(b2.left, b2.top, b2.right - b2.left, 6), RGB(90, 90, 200));
            WCHAR letter = 0;
            for (ULONG v = 0; v < VolCount; v++) if (Vols[v].Kind == DRIVE_KIND_CDROM) { letter = Vols[v].Letter; if (Vols[v].Present) break; }
            VOLINFO *cv = NULL;
            for (ULONG v = 0; v < VolCount; v++) if (Vols[v].Letter == letter) cv = &Vols[v];
            _snprintf(b, sizeof(b), "%s (%c:)", cv && cv->Present && cv->Label[0] ? cv->Label : "CD Drive", letter ? (CHAR)letter : '?');
            FontDrawFit(s, Apxw.FontUiBold, b2.left + 8, b2.top + 24, b, Ink, b2.right - b2.left - 16);
            FontDraw(s, Apxw.FontSmall, b2.left + 8, b2.top + 42, cv && cv->Present ? "Healthy" : "No media", Grey);
        } else if (!Disks[d].Initialized) {
            RECT b2 = MakeRect(r.left + 130, r.top + 4, r.right - r.left - 134, r.bottom - r.top - 8);
            BOOLEAN sel = SelDisk == (LONG)d;
            GdiFillRect(s, b2, sel ? RGB(220, 234, 252) : RGB(255, 255, 255));
            for (LONG x = b2.left; x < b2.right; x += 8) GdiFillRect(s, MakeRect(x, b2.top, 4, 6), RGB(30, 30, 30));
            FontDraw(s, Apxw.FontUiBold, b2.left + 8, b2.top + 24, "Unallocated", Ink);
            FontDraw(s, Apxw.FontSmall, b2.left + 8, b2.top + 42, "No partition table: Initialize Disk to use it", Grey);
            if (sel) GdiRoundFrame(s, b2, 0, ShY2kHot);
        } else for (ULONG k = 0; k < BlockCount[d]; k++) {
            BLOCK *bl = &Blocks[d][k];
            RECT br = BlockRect(p, d, k);
            BOOLEAN sel = SelDisk == (LONG)d && SelBlock == (LONG)k;
            BOOLEAN hot = w->Hot == EL_PART + (int)(d * 16 + k);
            GdiFillRect(s, br, sel ? RGB(220, 234, 252) : hot ? RGB(240, 246, 253) : RGB(255, 255, 255));
            ShFormatSize(t, sizeof(t), bl->Sectors * 512);
            LONG maxw = br.right - br.left - 12;
            if (bl->Free) {
                for (LONG x = br.left; x < br.right; x += 8) GdiFillRect(s, MakeRect(x, br.top, 4, 6), RGB(30, 30, 30));
                FontDrawFit(s, Apxw.FontUiBold, br.left + 6, br.top + 24, t, Ink, maxw);
                FontDrawFit(s, Apxw.FontSmall, br.left + 6, br.top + 42, "Unallocated", Grey, maxw);
            } else {
                DISK_PARTITION *q = &Disks[d].Partitions[bl->Part];
                GdiFillRect(s, MakeRect(br.left, br.top, br.right - br.left, 6), q->Active ? RGB(40, 150, 70) : RGB(40, 90, 200));
                if (q->Letter) {
                    VOLINFO *v = NULL;
                    for (ULONG j = 0; j < VolCount; j++) if (Vols[j].Letter == q->Letter) v = &Vols[j];
                    _snprintf(b, sizeof(b), "%s (%c:)", v && v->Label[0] ? v->Label : "Local Disk", (CHAR)q->Letter);
                } else _snprintf(b, sizeof(b), "Partition %u", q->Number);
                FontDrawFit(s, Apxw.FontUiBold, br.left + 6, br.top + 22, b, Ink, maxw);
                _snprintf(b, sizeof(b), "%s %s", t, PartType(q->Type));
                FontDrawFit(s, Apxw.FontSmall, br.left + 6, br.top + 37, b, Grey, maxw);
                FontDrawFit(s, Apxw.FontSmall, br.left + 6, br.top + 50, q->Letter == 'C' ? "Healthy (System, Active)" : q->Active ? "Healthy (Active)" : "Healthy", Grey, maxw);
            }
            if (sel) GdiRoundFrame(s, br, 0, ShY2kHot);
            else GdiRoundFrame(s, br, 0, RGB(200, 206, 214));
        }
        row++;
    }
    if (!DevCount) FontDraw(s, Apxw.FontUi, p.left + 16, DiskRow(p, 0).top + 20, "No disks were found (or ApexOS 2003 was started with /NODISK).", Grey);

    BOOLEAN en[DB_COUNT];
    DiskEnabled(en);
    Buttons(w, s, p, DiskBtns, en, DB_COUNT);
    if (Busy) FontDraw(s, Apxw.FontUi, p.left + 16, p.bottom - 20, BusyText, RGB(0, 0, 0));
}

static int HitDisk(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < DB_COUNT; i++) { RECT r = BtnRect(p, i, DB_COUNT); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    RECT l = VolList(p);
    for (ULONG i = 0; i < VolCount && i < 6; i++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)i * ROW_H, l.right - l.left - 2, ROW_H);
        if (PtInRect(&r, x, y)) return EL_VOL + (int)i;
    }
    ULONG row = 0;
    for (ULONG i = 0; i < DevCount && row < 5; i++) {
        if (Devs[i].Type != FILE_DEVICE_DISK) { row++; continue; }
        ULONG d = 0;
        while (d < DiskCount && Disks[d].Disk != Devs[i].Number) d++;
        if (d >= DiskCount) continue;
        RECT r = DiskRow(p, row);
        if (!Disks[d].Initialized) { if (PtInRect(&r, x, y)) return EL_PART + (int)(d * 16 + 15); }
        else for (ULONG k = 0; k < BlockCount[d]; k++) { RECT br = BlockRect(p, d, k); if (PtInRect(&br, x, y)) return EL_PART + (int)(d * 16 + k); }
        row++;
    }
    return 0;
}

/* the disk work, on a thread of its own */
enum { DOP_NEW, DOP_FORMAT, DOP_DELETE, DOP_ACTIVE, DOP_INIT };
static struct { ULONG Op, Disk, Part; ULONGLONG Start, Sectors; CHAR Label[33]; NTSTATUS Status; volatile BOOLEAN Done; } DiskJob;

static VOID DiskWorker(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    NTSTATUS st;
    switch (DiskJob.Op) {
    case DOP_NEW: {
        ULONG num = 0;
        st = IoCreatePartition(DiskJob.Disk, DiskJob.Start, DiskJob.Sectors, &num);
        if (NT_SUCCESS(st)) st = IoFormatPartition(DiskJob.Disk, num, DiskJob.Label[0] ? DiskJob.Label : NULL);
        break;
    }
    case DOP_FORMAT: st = IoFormatPartition(DiskJob.Disk, DiskJob.Part, DiskJob.Label[0] ? DiskJob.Label : NULL); break;
    case DOP_DELETE: st = IoDeletePartition(DiskJob.Disk, DiskJob.Part); break;
    case DOP_ACTIVE: st = IoSetActivePartition(DiskJob.Disk, DiskJob.Part); break;
    default: st = IoInitializeDisk(DiskJob.Disk, DiskJob.Label[0] ? DiskJob.Label : "NEW VOLUME"); break;
    }
    static const PCSTR names[] = { "New partition", "Format", "Delete partition", "Mark active", "Initialize disk" };
    DbgPrint("DiskMgmt: %s on disk %u: %s (%08x)\n", names[DiskJob.Op], DiskJob.Disk, NT_SUCCESS(st) ? "done" : "failed", st);
    DiskJob.Status = st;
    DiskJob.Done = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID StartDiskJob(ULONG Op, PCSTR Text)
{
    if (Busy) return;
    Busy = TRUE;
    DiskJob.Done = FALSE;
    DiskJob.Op = Op;
    strncpy(BusyText, Text, sizeof(BusyText) - 1);
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, DiskWorker, NULL, 8, "Disk Management"))) { Busy = FALSE; Message("Disk Management", "The job couldn't be started.", MB_ICON_ERROR); }
    ShInvalidateWindow(&AdminToolsWindow);
}

static VOID LabelThen(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Checked);
    if (!Text) return;
    ULONG op = (ULONG)(ULONG_PTR)Ctx;
    ULONG n = 0;
    for (; Text[n] && n < 11; n++) DiskJob.Label[n] = (CHAR)(Text[n] >= 'a' && Text[n] <= 'z' ? Text[n] - 32 : Text[n]);    /* FAT labels: 11 capitals */
    DiskJob.Label[n] = 0;
    StartDiskJob(op, op == DOP_NEW ? "Creating and formatting the partition..." : op == DOP_INIT ? "Initializing the disk..." : "Formatting...");
}

static VOID ConfirmThen(PVOID Ctx, int Button)
{
    if (Button != 0) return;
    ULONG op = (ULONG)(ULONG_PTR)Ctx;
    if (op == DOP_FORMAT) ShInputBox(&AdminToolsWindow, "Format", "Volume label (up to 11 letters):", "NEW VOLUME", "Format", NULL, FALSE, LabelThen, Ctx);
    else StartDiskJob(op, op == DOP_DELETE ? "Deleting the partition..." : "Working...");
}

static BOOLEAN AdminOnly(VOID)
{
    if (ShIsAdmin()) return TRUE;
    Message("Disk Management", "Changing disks needs an administrator. Sign in with an administrator's account to do this.", MB_ICON_WARNING);
    return FALSE;
}

static VOID DiskButton(int b)
{
    BOOLEAN en[DB_COUNT];
    DiskEnabled(en);
    if (!en[b]) return;
    if (b == DB_REFRESH) { DiskRefresh(); return; }
    if (!AdminOnly()) return;
    DISK_PARTITION *q = SelPart();
    DiskJob.Disk = SelDisk >= 0 ? Disks[SelDisk].Disk : 0;
    DiskJob.Part = q ? q->Number : 0;
    static const PCSTR yesno[] = { "Yes", "No" };
    CHAR msg[200];
    switch (b) {
    case DB_NEW: {
        BLOCK *bl = &Blocks[SelDisk][SelBlock];
        DiskJob.Start = bl->Start;
        DiskJob.Sectors = bl->Sectors;
        ShInputBox(&AdminToolsWindow, "New Partition", "A FAT32 partition fills the free space. Volume label:", "NEW VOLUME", "Create", NULL, FALSE, LabelThen, (PVOID)(ULONG_PTR)DOP_NEW);
        break;
    }
    case DB_FORMAT:
        _snprintf(msg, sizeof(msg), "Formatting erases everything on partition %u of disk %u%s. Format it?", q->Number, DiskJob.Disk, q->Letter ? " (its drive letter stays)" : "");
        ShMessageBox(&AdminToolsWindow, "Format", msg, MB_ICON_WARNING, yesno, 2, 1, 1, ConfirmThen, (PVOID)(ULONG_PTR)DOP_FORMAT);
        break;
    case DB_DELETE:
        _snprintf(msg, sizeof(msg), "Deleting partition %u of disk %u erases everything on it. Delete it?", q->Number, DiskJob.Disk);
        ShMessageBox(&AdminToolsWindow, "Delete Partition", msg, MB_ICON_WARNING, yesno, 2, 1, 1, ConfirmThen, (PVOID)(ULONG_PTR)DOP_DELETE);
        break;
    case DB_ACTIVE:
        _snprintf(msg, sizeof(msg), "The computer starts from the active partition. Make partition %u of disk %u the active one?", q->Number, DiskJob.Disk);
        ShMessageBox(&AdminToolsWindow, "Mark Active", msg, MB_ICON_QUESTION, yesno, 2, 1, 1, ConfirmThen, (PVOID)(ULONG_PTR)DOP_ACTIVE);
        break;
    case DB_INIT:
        ShInputBox(&AdminToolsWindow, "Initialize Disk", "The disk gets a partition table and one FAT32 volume. Volume label:", "NEW VOLUME", "Initialize", NULL, FALSE, LabelThen, (PVOID)(ULONG_PTR)DOP_INIT);
        break;
    }
}

/* ================================================================ Event Viewer */
#define EV_MAX 512
static KD_EVENT *Events;                /* a snapshot, newest first */
static ULONG EventCount, EvTotal[3];
static LONG EvSel = -1, EvTop;
static ULONG EvFilter;                  /* 0 all, 1 errors, 2 warnings, 3 information */
static ULONG EvIndex[EV_MAX], EvShown;
static const PCSTR FilterNames[4] = { "All events", "Errors", "Warnings", "Information" };

static VOID EventsRefresh(VOID)
{
    if (!Events) Events = ExAllocatePoolZero(NonPagedPool, sizeof(KD_EVENT) * EV_MAX, 'vEdA');
    if (!Events) return;
    static KD_EVENT tmp[EV_MAX];
    ULONG n = KdReadEvents(tmp, EV_MAX);
    for (ULONG i = 0; i < n; i++) Events[i] = tmp[n - 1 - i];
    EventCount = n;
    EvTotal[0] = EvTotal[1] = EvTotal[2] = 0;
    EvShown = 0;
    for (ULONG i = 0; i < n; i++) {
        EvTotal[MIN(Events[i].Level, 2u)]++;
        UCHAR lv = Events[i].Level;
        if (!EvFilter || (EvFilter == 1 && lv == KD_EVENT_ERROR) || (EvFilter == 2 && lv == KD_EVENT_WARNING) || (EvFilter == 3 && lv == KD_EVENT_INFO))
            EvIndex[EvShown++] = i;
    }
    if (EvSel >= (LONG)EvShown) EvSel = (LONG)EvShown - 1;
}

static VOID EventTime(const KD_EVENT *e, PCHAR Out, ULONG Size)
{
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    ULONGLONG ago = KeQueryTickCount() - e->TimeMs;
    now.QuadPart -= (LONGLONG)(ago * 10000);
    TIME_FIELDS tf;
    RtlTimeToTimeFields(&now, &tf);
    ULONG h12 = tf.Hour % 12 ? tf.Hour % 12 : 12;
    _snprintf(Out, Size, "%u/%u/%u %u:%02u:%02u %s", tf.Month, tf.Day, tf.Year, h12, tf.Minute, tf.Second, tf.Hour < 12 ? "AM" : "PM");
}

static PCSTR LevelName(UCHAR l) { return l == KD_EVENT_ERROR ? "Error" : l == KD_EVENT_WARNING ? "Warning" : "Information"; }

static VOID LevelIcon(PSURFACE s, LONG x, LONG y, UCHAR l)
{
    PAPXIMAGE ic = l == KD_EVENT_ERROR ? ShIcons.MbError : l == KD_EVENT_WARNING ? ShIcons.MbWarn : ShIcons.MbInfo;
    if (ic) GdiDrawImageScaled(s, ic, MakeRect(x, y, 16, 16), 255);
}

static RECT FilterRect(RECT p, int i) { return MakeRect(p.left + 14 + i * 112, p.top + 68, 106, 24); }
static RECT EvList(RECT p) { return (RECT){ p.left + 14, p.top + 100, p.right - 14, p.bottom - 170 }; }
static LONG EvRows(RECT p) { RECT l = EvList(p); return MAX((l.bottom - l.top - 26) / ROW_H, 1); }

enum { EB_REFRESH, EB_SAVE, EB_CLEAR, EB_COUNT };
static const PCSTR EvBtns[EB_COUNT] = { "Refresh", "Save Log As...", "Clear Log" };

static VOID PaintEvents(PSHWINDOW w, PSURFACE s, RECT p)
{
    CHAR b[200];
    _snprintf(b, sizeof(b), "The System log: %u events  \xC2\xB7  %u errors, %u warnings, %u information", EventCount, EvTotal[2], EvTotal[1], EvTotal[0]);
    Header(s, p, ShIcons.Events, "Event Viewer", b);
    for (int i = 0; i < 4; i++) {
        RECT r = FilterRect(p, i);
        BOOLEAN on = (ULONG)i == EvFilter;
        if (on) { GdiFillRect(s, r, ShY2kHot); FontDraw(s, Apxw.FontUi, r.left + (r.right - r.left - FontMeasure(Apxw.FontUi, FilterNames[i])) / 2, r.top + 16, FilterNames[i], RGB(255, 255, 255)); }
        else Cl99Button(s, r, FilterNames[i], w->Pressed == EL_FILTER + i, FALSE, TRUE);
    }
    RECT l = EvList(p);
    LONG lw = l.right - l.left;
    static const PCSTR cols[] = { "Level", "Date and Time", "Source", "Event ID", "Message" };
    LONG xs[] = { 8, 110, 270, 380, 450 };
    TableHead(s, l, cols, xs, 5);
    LONG rows = EvRows(p);
    if (EvTop > (LONG)EvShown - rows) EvTop = MAX((LONG)EvShown - rows, 0);
    for (LONG i = 0; i < rows && EvTop + i < (LONG)EvShown; i++) {
        KD_EVENT *e = &Events[EvIndex[EvTop + i]];
        RECT r = MakeRect(l.left + 1, l.top + 25 + i * ROW_H, lw - 2, ROW_H);
        BOOLEAN sel = EvTop + i == EvSel;
        if (sel) GdiFillRect(s, r, ShY2kHot);
        else if (w->Hot == EL_EVROW + i) GdiFillRect(s, r, RGB(232, 242, 252));
        ULONG ink = sel ? RGB(255, 255, 255) : Ink;
        LevelIcon(s, r.left + 6, r.top + 2, e->Level);
        FontDraw(s, Apxw.FontUi, r.left + 26, r.top + 15, LevelName(e->Level), ink);
        EventTime(e, b, sizeof(b));
        FontDrawFit(s, Apxw.FontUi, l.left + xs[1], r.top + 15, b, ink, xs[2] - xs[1] - 8);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[2], r.top + 15, e->Source, ink, xs[3] - xs[2] - 8);
        _snprintf(b, sizeof(b), "%u", e->Number);
        FontDraw(s, Apxw.FontUi, l.left + xs[3], r.top + 15, b, ink);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[4], r.top + 15, e->Text, ink, lw - xs[4] - 22);
    }
    if (!EvShown) FontDraw(s, Apxw.FontUi, l.left + 10, l.top + 44, "There are no events to show.", Grey);
    /* a scroll bar when it doesn't all fit */
    if ((LONG)EvShown > rows) {
        LONG th = l.bottom - l.top - 26, bh = MAX(th * rows / (LONG)EvShown, 16);
        LONG by = l.top + 25 + (th - bh) * EvTop / MAX((LONG)EvShown - rows, 1);
        GdiFillRect(s, MakeRect(l.right - 10, l.top + 25, 8, th), RGB(240, 242, 245));
        GdiFillRect(s, MakeRect(l.right - 9, by, 6, bh), RGB(170, 178, 190));
    }
    /* the selected event */
    RECT dt = { l.left, l.bottom + 8, l.right, p.bottom - 48 };
    GdiFillRect(s, dt, RGB(250, 251, 253));
    GdiRoundFrame(s, dt, 0, RGB(200, 206, 214));
    if (EvSel >= 0 && EvSel < (LONG)EvShown) {
        KD_EVENT *e = &Events[EvIndex[EvSel]];
        CHAR t[48];
        EventTime(e, t, sizeof(t));
        _snprintf(b, sizeof(b), "Event %u, %s", e->Number, e->Source);
        LevelIcon(s, dt.left + 10, dt.top + 10, e->Level);
        FontDraw(s, Apxw.FontUiBold, dt.left + 32, dt.top + 23, b, Ink);
        _snprintf(b, sizeof(b), "%s  \xC2\xB7  %s  \xC2\xB7  %u.%03u s after start", LevelName(e->Level), t, (ULONG)(e->TimeMs / 1000), (ULONG)(e->TimeMs % 1000));
        FontDrawFit(s, Apxw.FontSmall, dt.left + 32, dt.top + 40, b, Grey, dt.right - dt.left - 40);
        DrawWrapped(s, Apxw.FontUi, dt.left + 12, dt.top + 62, dt.right - dt.left - 24, e->Text, Ink, 3);
    } else FontDraw(s, Apxw.FontUi, dt.left + 12, dt.top + 22, "Click an event to read it.", Grey);
    Buttons(w, s, p, EvBtns, NULL, EB_COUNT);
}

static int HitEvents(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < EB_COUNT; i++) { RECT r = BtnRect(p, i, EB_COUNT); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    for (int i = 0; i < 4; i++) { RECT r = FilterRect(p, i); if (PtInRect(&r, x, y)) return EL_FILTER + i; }
    RECT l = EvList(p);
    LONG rows = EvRows(p);
    for (LONG i = 0; i < rows && EvTop + i < (LONG)EvShown; i++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + i * ROW_H, l.right - l.left - 12, ROW_H);
        if (PtInRect(&r, x, y)) return EL_EVROW + (int)i;
    }
    return 0;
}

static VOID SaveLogTo(PVOID Ctx, PCWSTR Path)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Path) return;
    ULONG size = EventCount * 220 + 256, n = 0;
    PCHAR buf = ExAllocatePoolWithTag(NonPagedPool, size, 'vEdA');
    if (!buf) return;
    n += _snprintf(buf + n, size - n, "ApexOS 2003 System log, %u events\r\nLevel\tDate and Time\tSource\tEvent ID\tMessage\r\n", EventCount);
    for (LONG i = (LONG)EventCount - 1; i >= 0 && n < size - 220; i--) {
        CHAR t[48];
        EventTime(&Events[i], t, sizeof(t));
        n += _snprintf(buf + n, size - n, "%s\t%s\t%s\t%u\t%s\r\n", LevelName(Events[i].Level), t, Events[i].Source, Events[i].Number, Events[i].Text);
    }
    NTSTATUS st = IoWriteWholeFile(Path, buf, n);
    ExFreePool(buf);
    if (!NT_SUCCESS(st)) Message("Event Viewer", "The log couldn't be saved there.", MB_ICON_ERROR);
}

static VOID ClearThen(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    KdClearEvents();
    KdLogEvent(KD_EVENT_INFO, "EventLog", "The System log was cleared.");
    EvSel = -1;
    EvTop = 0;
    EventsRefresh();
    ShInvalidateWindow(&AdminToolsWindow);
}

static VOID EventsButton(int b)
{
    if (b == EB_REFRESH) EventsRefresh();
    else if (b == EB_SAVE) ShFileDialogEx(&AdminToolsWindow, TRUE, "Save Log As", L"C:\\", L"System.log", L"log", "Text files", SaveLogTo, NULL);
    else {
        static const PCSTR yesno[] = { "Clear", "Cancel" };
        ShMessageBox(&AdminToolsWindow, "Event Viewer", "Clear every event from the System log?", MB_ICON_QUESTION, yesno, 2, 1, 1, ClearThen, NULL);
    }
}

/* ================================================================ Network Utilities */
static SH_EDIT Host;
static BOOLEAN HostFocus;
#define NET_OUT 8192
static CHAR NetOut[NET_OUT];
static ULONG NetOutLen;
static FAST_MUTEX NetLock;

static VOID NetPrint(PCSTR Fmt, ...)
{
    CHAR b[256];
    va_list ap;
    va_start(ap, Fmt);
    int n = _vsnprintf(b, sizeof(b), Fmt, ap);
    va_end(ap);
    if (n < 0) return;
    n = MIN(n, (int)sizeof(b) - 1);
    ExAcquireFastMutex(&NetLock);
    if (NetOutLen + (ULONG)n >= NET_OUT) {
        /* keep the newer half */
        ULONG cut = NetOutLen / 2;
        while (cut < NetOutLen && NetOut[cut] != '\n') cut++;
        memmove(NetOut, NetOut + cut + 1, NetOutLen - cut - 1);
        NetOutLen -= cut + 1;
    }
    memcpy(NetOut + NetOutLen, b, (ULONG)n);
    NetOutLen += (ULONG)n;
    NetOut[NetOutLen] = 0;
    ExReleaseFastMutex(&NetLock);
    Dirty = TRUE;
}

enum { NB_PING, NB_LOOKUP, NB_PORT, NB_RENEW, NB_CLEAR, NB_COUNT };
static const PCSTR NetBtns[NB_COUNT] = { "Ping", "Look Up Name", "Check Port", "Renew Address", "Clear" };
static ULONG NetJobKind;
static CHAR NetJobHost[128];

static BOOLEAN ResolveFor(PCSTR Name, PULONG Addr)
{
    if (NetParseAddress(Name, Addr)) return TRUE;
    if (NT_SUCCESS(NetResolve(Name, Addr, 5000))) return TRUE;
    NetPrint("Can't find %s: the name couldn't be looked up.\n", Name);
    return FALSE;
}

static VOID NetWorker(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    CHAR host[128], a[16];
    strcpy(host, NetJobHost);
    ULONG addr;
    switch (NetJobKind) {
    case NB_PING: {
        if (!ResolveFor(host, &addr)) break;
        NetFormatAddress(addr, a);
        NetPrint("Pinging %s [%s]:\n", host, a);
        ULONG ok = 0, minMs = ~0u, maxMs = 0, sum = 0;
        for (USHORT i = 1; i <= 4; i++) {
            ULONG rtt = 0; UCHAR ttl = 0;
            NTSTATUS st = NetPing(addr, i, 3000, &rtt, &ttl);
            if (NT_SUCCESS(st)) {
                NetPrint("  Reply from %s: time=%ums TTL=%u\n", a, rtt, ttl);
                ok++; sum += rtt; minMs = MIN(minMs, rtt); maxMs = MAX(maxMs, rtt);
            } else NetPrint("  Request timed out.\n");
            if (i < 4) KeSleepMs(800);
        }
        NetPrint("  Sent 4, received %u, lost %u (%u%% loss)", ok, 4 - ok, (4 - ok) * 25);
        if (ok) NetPrint(", times %u-%u ms, average %u ms", minMs, maxMs, sum / ok);
        NetPrint(".\n\n");
        break;
    }
    case NB_LOOKUP: {
        NetPrint("Looking up %s...\n", host);
        if (NT_SUCCESS(NetResolve(host, &addr, 8000))) { NetFormatAddress(addr, a); NetPrint("  Name: %s\n  Address: %s\n\n", host, a); }
        else NetPrint("  %s wasn't found.\n\n", host);
        break;
    }
    case NB_PORT: {
        /* host:port, or host alone for the web port */
        USHORT port = 80;
        PCHAR colon = strrchr(host, ':');
        if (colon) { ULONG v = 0; for (PCSTR q = colon + 1; *q >= '0' && *q <= '9'; q++) v = v * 10 + (ULONG)(*q - '0'); port = (USHORT)v; *colon = 0; }
        if (!port) { NetPrint("That port number isn't right. Type host:port, like example.com:443.\n\n"); break; }
        if (!ResolveFor(host, &addr)) break;
        NetFormatAddress(addr, a);
        NetPrint("Connecting to %s [%s] port %u...\n", host, a, port);
        ULONGLONG t0 = KeQueryTickCount();
        PNET_SOCKET sk = NULL;
        NTSTATUS st = NetTcpConnect(addr, port, 6000, &sk);
        if (NT_SUCCESS(st)) {
            NetPrint("  Port %u is open (connected in %u ms).\n\n", port, (ULONG)(KeQueryTickCount() - t0));
            NetTcpClose(sk);
        } else NetPrint("  Port %u is %s.\n\n", port, st == STATUS_IO_TIMEOUT ? "not answering (filtered, or the computer is off)" : "closed");
        break;
    }
    case NB_RENEW: {
        NetPrint("Asking DHCP for an address...\n");
        NTSTATUS st = NetRenew();
        NET_CONFIG c;
        NetQueryConfig(&c);
        NetFormatAddress(c.Address, a);
        if (NT_SUCCESS(st) && c.Configured) NetPrint("  Got %s.\n\n", a);
        else NetPrint("  No answer from a DHCP server.\n\n");
        break;
    }
    }
    Busy = FALSE;
    Dirty = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static RECT HostRect(RECT p) { return MakeRect(p.left + 100, p.top + 196, p.right - p.left - 114, 26); }
static RECT NetBtnRect(RECT p, int i) { return MakeRect(p.left + 14 + i * 124, p.top + 230, 116, 26); }
static RECT NetOutRect(RECT p) { return (RECT){ p.left + 14, p.top + 266, p.right - 14, p.bottom - 14 }; }

static VOID PaintNet(PSHWINDOW w, PSURFACE s, RECT p)
{
    Header(s, p, ShIcons.Network, "Network Utilities", "This computer's connection, and tools to test it: ping, name lookup and port check.");
    NET_CONFIG c;
    NetQueryConfig(&c);
    CHAR b[160], a[16], m[16], g[16], d1[16], d2[16];
    LONG x = p.left + 16, y = p.top + 82, v = x + 120;
    FontDraw(s, Apxw.FontUi, x, y, "Adapter", Grey);
    FontDrawFit(s, Apxw.FontUi, v, y, c.Present ? c.AdapterName : "No network adapter", Ink, p.right - v - 14);
    y += 20;
    if (c.Present) {
        _snprintf(b, sizeof(b), "%02X-%02X-%02X-%02X-%02X-%02X  \xC2\xB7  %s", c.Mac[0], c.Mac[1], c.Mac[2], c.Mac[3], c.Mac[4], c.Mac[5],
                  !c.LinkUp ? "cable unplugged" : c.Configured ? "connected" : "no address yet");
        FontDraw(s, Apxw.FontUi, x, y, "Physical address", Grey);
        FontDraw(s, Apxw.FontUi, v, y, b, Ink);
        y += 20;
        NetFormatAddress(c.Address, a); NetFormatAddress(c.Mask, m); NetFormatAddress(c.Gateway, g);
        NetFormatAddress(c.Dns[0], d1); NetFormatAddress(c.Dns[1], d2);
        _snprintf(b, sizeof(b), "%s  /  %s  \xC2\xB7  gateway %s", a, m, g);
        FontDraw(s, Apxw.FontUi, x, y, "IPv4 address", Grey);
        FontDraw(s, Apxw.FontUi, v, y, c.Configured ? b : "-", Ink);
        y += 20;
        _snprintf(b, sizeof(b), "%s%s%s", d1, c.Dns[1] ? ",  " : "", c.Dns[1] ? d2 : "");
        FontDraw(s, Apxw.FontUi, x, y, "DNS servers", Grey);
        FontDraw(s, Apxw.FontUi, v, y, c.Configured ? b : "-", Ink);
        y += 20;
        CHAR tx[24], rx[24];
        ShFormatSize(tx, sizeof(tx), c.TxBytes);
        ShFormatSize(rx, sizeof(rx), c.RxBytes);
        _snprintf(b, sizeof(b), "%u packets sent (%s), %u received (%s)", c.TxPackets, tx, c.RxPackets, rx);
        FontDraw(s, Apxw.FontUi, x, y, "Activity", Grey);
        FontDraw(s, Apxw.FontUi, v, y, b, Ink);
    }
    FontDraw(s, Apxw.FontUi, x, HostRect(p).top + 17, "Computer:", Grey);
    ShEditPaint(s, HostRect(p), &Host, HostFocus, ((ShTicks() / ShCaretBlink) & 1) == 0);
    for (int i = 0; i < NB_COUNT; i++) {
        RECT r = NetBtnRect(p, i);
        if (Busy && i != NB_CLEAR) ShDrawFlatButton(s, r, NetBtns[i], FALSE, FALSE, FALSE);
        else Cl99Button(s, r, NetBtns[i], w->Pressed == EL_BTN + i, FALSE, TRUE);
    }
    RECT o = NetOutRect(p);
    GdiFillRect(s, o, RGB(16, 18, 22));
    /* the newest lines that fit */
    ExAcquireFastMutex(&NetLock);
    LONG lh = Apxw.FontMono->LineHeight + 1, rows = (o.bottom - o.top - 12) / lh;
    ULONG lines = 0, at = NetOutLen;
    while (at > 0 && (LONG)lines <= rows) { at--; if (NetOut[at] == '\n' && at != NetOutLen - 1) lines++; }
    if ((LONG)lines > rows) at++;
    if (at && NetOut[at - 1] != '\n' && at < NetOutLen && NetOut[at] == '\n') at++;
    LONG ly = o.top + 6 + Apxw.FontMono->Ascent;
    while (at < NetOutLen && ly < o.bottom) {
        ULONG e = at;
        while (e < NetOutLen && NetOut[e] != '\n') e++;
        FontDrawN(s, Apxw.FontMono, o.left + 8, ly, NetOut + at, e - at, RGB(210, 220, 230));
        ly += lh;
        at = e + 1;
    }
    if (!NetOutLen) FontDraw(s, Apxw.FontMono, o.left + 8, o.top + 6 + Apxw.FontMono->Ascent, "Type a computer's name or address above, then pick a test.", RGB(120, 130, 140));
    ExReleaseFastMutex(&NetLock);
}

static int HitNet(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < NB_COUNT; i++) { RECT r = NetBtnRect(p, i); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    RECT h = HostRect(p);
    if (PtInRect(&h, x, y)) return EL_HOST;
    return 0;
}

static VOID NetButton(int b)
{
    if (b == NB_CLEAR) { ExAcquireFastMutex(&NetLock); NetOutLen = 0; NetOut[0] = 0; ExReleaseFastMutex(&NetLock); return; }
    if (Busy) return;
    if (b != NB_RENEW && !Host.Len) { NetPrint("Type a computer's name or address first.\n"); return; }
    NetJobKind = (ULONG)b;
    strncpy(NetJobHost, Host.Text, sizeof(NetJobHost) - 1);
    Busy = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, NetWorker, NULL, 8, "Network Utilities"))) Busy = FALSE;
}

/* ================================================================ System */
enum { SB_TEMP, SB_FLUSH, SB_TASKMGR, SB_CMD, SB_RESTART, SB_COUNT };
static const PCSTR SysBtns[SB_COUNT] = { "Clean Temp Files", "Flush Disk Caches", "Task Manager", "Command Prompt", "Restart..." };

static VOID Row(PSURFACE s, LONG x, LONG y, LONG w, PCSTR Label, PCSTR Value)
{
    FontDraw(s, Apxw.FontUi, x, y, Label, Grey);
    FontDrawFit(s, Apxw.FontUi, x + 128, y, Value, Ink, w - 128);
}

static VOID PaintSys(PSHWINDOW w, PSURFACE s, RECT p)
{
    Header(s, p, ShIcons.Admin, "System", "What this computer is, how it's doing, its devices, and maintenance jobs.");
    CHAR b[192], t1[32], t2[32];
    LONG x = p.left + 16, y = p.top + 84, cw = (p.right - p.left - 48) / 2, x2 = x + cw + 16;
    FontDraw(s, Apxw.FontUiBold, x, y, "This computer", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUiBold, x2, y, "Devices", RGB(0, 0, 0));
    y += 22;
    LONG y0 = y;
    _snprintf(b, sizeof(b), "%s %u.%u, build %u", ShEditionName(), APEX_VERSION_MAJOR, APEX_VERSION_MINOR, NtBuildNumber);
    Row(s, x, y, cw, "Operating system", b); y += 20;
    Row(s, x, y, cw, "Started from", KeHasBootOption("/BOOTMEDIA=HDD") ? "the hard disk (C:)" : "the disc"); y += 20;
    Row(s, x, y, cw, "Processor", KeProcessorInfo.BrandString); y += 20;
    _snprintf(b, sizeof(b), "%u (%u working)", KeProcessorInfo.ProcessorCount, KeProcessorInfo.ProcessorsOnline);
    Row(s, x, y, cw, "Logical processors", b); y += 20;
    _snprintf(b, sizeof(b), "%u MB, %u MB free", MmStatistics.InstalledMegabytes, MmStatistics.FreePages / 256);
    Row(s, x, y, cw, "Memory", b); y += 20;
    POOL_STATISTICS ps;
    ExQueryPoolStatistics(&ps);
    ShFormatSize(t1, sizeof(t1), ps.BytesAllocated);
    ShFormatSize(t2, sizeof(t2), ps.BytesFree);
    _snprintf(b, sizeof(b), "%s in use, %s free, %u blocks", t1, t2, ps.Allocations);
    Row(s, x, y, cw, "Kernel pool", b); y += 20;
    ULONG secs = (ULONG)(ShTicks() / 1000);
    _snprintf(b, sizeof(b), "%u days, %u:%02u:%02u", secs / 86400, (secs / 3600) % 24, (secs / 60) % 60, secs % 60);
    Row(s, x, y, cw, "Up for", b); y += 20;
    static THREAD_SNAPSHOT snap[128];
    _snprintf(b, sizeof(b), "%u", KeSnapshotThreads(snap, ARRAYSIZE(snap)));
    Row(s, x, y, cw, "Threads", b); y += 20;
    _snprintf(b, sizeof(b), "%s%s", ShIsAdmin() ? "an administrator" : "a standard user", KeHasBootOption("/SAFEMODE") ? " (Safe Mode)" : "");
    Row(s, x, y, cw, "Signed in as", b); y += 20;
    _snprintf(b, sizeof(b), "%u errors, %u warnings since start", EvTotal[2], EvTotal[1]);
    Row(s, x, y, cw, "Event log", b);

    y = y0;
    _snprintf(b, sizeof(b), "%s, %u \xC3\x97 %u", Apxw.Video.AdapterName, Apxw.Video.Width, Apxw.Video.Height);
    Row(s, x2, y, cw, "Display", b); y += 20;
    for (ULONG i = 0; i < DevCount && i < 4; i++) {
        ShFormatSize(t1, sizeof(t1), Devs[i].SizeBytes);
        _snprintf(b, sizeof(b), Devs[i].Type == FILE_DEVICE_DISK ? "%s, %s" : "%s", Devs[i].Model[0] ? Devs[i].Model : "Disk", t1);
        Row(s, x2, y, cw, Devs[i].Type == FILE_DEVICE_DISK ? "Disk" : "CD/DVD drive", b); y += 20;
    }
    NET_CONFIG c;
    NetQueryConfig(&c);
    Row(s, x2, y, cw, "Network", c.Present ? c.AdapterName : "none"); y += 20;
    if (Apxw.WaveDevice) {
        AUD_DEVICE_INFO ai;
        memset(&ai, 0, sizeof(ai));
        IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_QUERY_INFO, NULL, 0, &ai, sizeof(ai), NULL);
        _snprintf(b, sizeof(b), "%s, %u Hz", ai.HardwareName, ai.SampleRate);
        Row(s, x2, y, cw, "Sound", b);
    } else Row(s, x2, y, cw, "Sound", "none");
    y += 20;
    Row(s, x2, y, cw, "Guest Additions", !VBoxHgcmAvailable() ? "not in a VirtualBox VM"
        : ShProductInstalled("Apex Guest Additions") ? "installed (clipboard, folders, drag and drop)" : "not installed: use the Apex Guest Additions disc");
    y += 20;

    LONG my = p.bottom - 92;
    GdiFillRect(s, MakeRect(x, my - 10, p.right - p.left - 32, 1), Line);
    FontDraw(s, Apxw.FontUiBold, x, my + 8, "Maintenance", RGB(0, 0, 0));
    FontDrawFit(s, Apxw.FontSmall, x + 110, my + 8, Busy ? BusyText : "Temporary files are what programs leave in C:\\ApexOS\\Temp.", Busy ? RGB(0, 0, 0) : Grey, p.right - x - 130);
    BOOLEAN en[SB_COUNT] = { !Busy, !Busy, TRUE, TRUE, TRUE };
    Buttons(w, s, p, SysBtns, en, SB_COUNT);
}

static int HitSys(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < SB_COUNT; i++) { RECT r = BtnRect(p, i, SB_COUNT); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    return 0;
}

static ULONG SysJob;
static VOID SysWorker(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (SysJob == SB_TEMP) {
        /* everything in C:\ApexOS\Temp, keeping the folder */
        ULONG gone = 0, kept = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwOpenFile(&h, L"C:\\ApexOS\\Temp", FILE_DIRECTORY_FILE))) {
            static UCHAR buf[4096];
            WCHAR names[64][64];
            BOOLEAN dirs[64];
            ULONG n = 0;
            BOOLEAN first = TRUE;
            ULONG got;
            while (n < 64 && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, sizeof(buf), FALSE, first, &got))) {
                first = FALSE;
                PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
                for (;;) {
                    ULONG len = e->FileNameLength / 2;
                    if (!(len == 1 && e->FileName[0] == '.') && !(len == 2 && e->FileName[0] == '.' && e->FileName[1] == '.') && len < 50 && n < 64) {
                        wcscpy(names[n], L"C:\\ApexOS\\Temp\\");
                        memcpy(names[n] + 15, e->FileName, len * 2);
                        names[n][15 + len] = 0;
                        dirs[n] = (e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                        n++;
                    }
                    if (!e->NextEntryOffset) break;
                    e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
                }
            }
            ZwClose(h);
            for (ULONG i = 0; i < n; i++) {
                NTSTATUS st = dirs[i] ? ShDeleteTree(names[i]) : ZwDeleteFile(names[i]);
                if (NT_SUCCESS(st)) gone++; else kept++;
            }
        }
        DbgPrint("Maintenance: %u temporary files deleted, %u in use\n", gone, kept);
        _snprintf(BusyText, sizeof(BusyText), "Done: %u temporary items deleted%s.", gone, kept ? ", some are in use" : "");
    } else {
        ULONG n = 0;
        for (WCHAR l = 'C'; l <= 'Z'; l++) {
            ULONG k = IoQueryDriveKind(l);
            if (k != DRIVE_KIND_FIXED && k != DRIVE_KIND_REMOVABLE) continue;
            WCHAR root[] = L"X:\\";
            root[0] = l;
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) { if (NT_SUCCESS(ZwFlushBuffersFile(h))) n++; ZwClose(h); }
        }
        DbgPrint("Maintenance: disk caches flushed on %u volumes\n", n);
        _snprintf(BusyText, sizeof(BusyText), "Done: the caches of %u volumes are written to disk.", n);
    }
    Busy = FALSE;
    Dirty = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID RestartThen(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); if (Button == 0) ShExitWindows(TRUE); else if (Button == 1) ShExitWindows(FALSE); }

static VOID SysButton(int b)
{
    switch (b) {
    case SB_TEMP: case SB_FLUSH:
        if (Busy) return;
        SysJob = (ULONG)b;
        Busy = TRUE;
        strcpy(BusyText, b == SB_TEMP ? "Cleaning up temporary files..." : "Writing the disk caches...");
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, SysWorker, NULL, 8, "Maintenance"))) Busy = FALSE;
        break;
    case SB_TASKMGR: ShOpenWindow(&TaskManagerWindow); break;
    case SB_CMD: ShOpenWindow(&CmdWindow); break;
    default: {
        static const PCSTR btn[] = { "Restart", "Shut Down", "Cancel" };
        ShMessageBox(&AdminToolsWindow, "Restart", "Restart or shut down the computer? Programs are asked to close first.", MB_ICON_QUESTION, btn, 3, 0, 2, RestartThen, NULL);
    }
    }
}

/* ================================================================ Services */
#define SV_MAXDRV 48
#define SV_MAXTH  96
static IO_DRIVER_INFO Drv[SV_MAXDRV];
static ULONG DrvCount;
static THREAD_SNAPSHOT SvTh[SV_MAXTH];
static ULONG SvThCount;                  /* without the idle thread */
static LONG SvSel = -1, SvTop;

static VOID ServicesRefresh(VOID)
{
    DrvCount = IoQueryBootDrivers(Drv, SV_MAXDRV);
    THREAD_SNAPSHOT all[SV_MAXTH];
    ULONG n = KeSnapshotThreads(all, SV_MAXTH);
    SvThCount = 0;
    for (ULONG i = 0; i < n; i++) if (!all[i].Idle) SvTh[SvThCount++] = all[i];
    if (SvSel >= (LONG)(DrvCount + SvThCount)) SvSel = -1;
}

static RECT SvList(RECT p) { return (RECT){ p.left + 14, p.top + 70, p.right - 14, p.bottom - 158 }; }
static LONG SvRows(RECT p) { RECT l = SvList(p); return MAX((l.bottom - l.top - 26) / ROW_H, 1); }
static PCSTR const DrvState[4] = { "Stopped", "Running", "Failed", "Disabled" };

enum { VB_REFRESH, VB_TASKMGR, VB_COUNT };
static const PCSTR SvBtns[VB_COUNT] = { "Refresh", "Task Manager" };

static VOID PaintSvc(PSHWINDOW w, PSURFACE s, RECT p)
{
    Header(s, p, ShIcons.SysAdmin ? ShIcons.SysAdmin : ShIcons.Admin, "Services",
           "The drivers started at boot and the system threads that keep ApexOS 2003 running.");
    RECT l = SvList(p);
    LONG lw = l.right - l.left;
    PCSTR cols[] = { "Name", "Description", "Status", "Startup Type", "Type" };
    LONG xs[] = { 12, 196, lw - 300, lw - 210, lw - 100 };
    TableHead(s, l, cols, xs, 5);
    ULONG total = DrvCount + SvThCount;
    LONG rows = SvRows(p);
    CHAR b[96];
    for (LONG k = 0; k < rows && SvTop + k < (LONG)total; k++) {
        LONG i = SvTop + k;
        RECT r = MakeRect(l.left + 1, l.top + 25 + k * ROW_H, lw - 2, ROW_H);
        BOOLEAN sel = i == SvSel;
        if (sel) GdiFillRect(s, r, ShY2kHot);
        else if (w->Hot == EL_SVROW + k) GdiFillRect(s, r, RGB(232, 242, 252));
        ULONG ink = sel ? RGB(255, 255, 255) : Ink;
        LONG ty = r.top + 15;
        if (i < (LONG)DrvCount) {
            IO_DRIVER_INFO *d = &Drv[i];
            FontDrawFit(s, Apxw.FontUi, l.left + xs[0], ty, d->Name, ink, xs[1] - xs[0] - 8);
            FontDrawFit(s, Apxw.FontUi, l.left + xs[1], ty, d->Description, ink, xs[2] - xs[1] - 8);
            FontDraw(s, Apxw.FontUi, l.left + xs[2], ty, DrvState[d->State & 3], sel ? ink : d->State == 2 ? RGB(190, 40, 30) : ink);
            FontDraw(s, Apxw.FontUi, l.left + xs[3], ty, d->State == 3 ? "Disabled" : "Automatic", ink);
            FontDraw(s, Apxw.FontUi, l.left + xs[4], ty, "Driver", ink);
        } else {
            THREAD_SNAPSHOT *t = &SvTh[i - DrvCount];
            FontDrawFit(s, Apxw.FontUi, l.left + xs[0], ty, t->Name[0] ? t->Name : "(unnamed)", ink, xs[1] - xs[0] - 8);
            _snprintf(b, sizeof(b), "System thread %u at priority %d", t->ThreadId, t->Priority);
            FontDrawFit(s, Apxw.FontUi, l.left + xs[1], ty, b, ink, xs[2] - xs[1] - 8);
            FontDraw(s, Apxw.FontUi, l.left + xs[2], ty, "Running", ink);
            FontDraw(s, Apxw.FontUi, l.left + xs[3], ty, "Automatic", ink);
            FontDraw(s, Apxw.FontUi, l.left + xs[4], ty, "Thread", ink);
        }
    }
    /* the selected service's details */
    RECT d = { p.left + 14, l.bottom + 10, p.right - 14, p.bottom - 52 };
    GdiFillRect(s, d, RGB(247, 249, 252));
    GdiRoundFrame(s, d, 0, Line);
    LONG x = d.left + 12, y = d.top + 20;
    if (SvSel < 0) {
        _snprintf(b, sizeof(b), "%u drivers and %u system threads. Select one to see more about it.", DrvCount, SvThCount);
        FontDraw(s, Apxw.FontUi, x, y, b, Grey);
    } else if (SvSel < (LONG)DrvCount) {
        IO_DRIVER_INFO *v = &Drv[SvSel];
        FontDraw(s, Apxw.FontUiBold, x, y, v->Name, RGB(0, 0, 0));
        FontDrawFit(s, Apxw.FontUi, x, y + 20, v->Description, Ink, d.right - x - 12);
        CHAR st[120];
        if (v->State == 2) _snprintf(st, sizeof(st), "Status: failed to start (error %08X).", v->Status);
        else if (v->State == 3) _snprintf(st, sizeof(st), "Status: turned off for this boot by the %s boot option.", v->Switch);
        else _snprintf(st, sizeof(st), "Status: %s.", v->State == 1 ? "running" : "not started (no hardware for it was found)");
        FontDrawFit(s, Apxw.FontUi, x, y + 40, st, Ink, d.right - x - 12);
        if (v->Switch[0] && v->State != 3) {
            _snprintf(st, sizeof(st), "To start ApexOS 2003 without it, add %s to the boot options (press F8 at the boot menu).", v->Switch);
            FontDrawFit(s, Apxw.FontSmall, x, y + 60, st, Grey, d.right - x - 12);
        }
    } else {
        THREAD_SNAPSHOT *t = &SvTh[SvSel - (LONG)DrvCount];
        static const PCSTR states[] = { "Initialized", "Ready", "Running", "Waiting", "Terminated" };
        FontDraw(s, Apxw.FontUiBold, x, y, t->Name[0] ? t->Name : "(unnamed)", RGB(0, 0, 0));
        _snprintf(b, sizeof(b), "Thread ID %u  \xC2\xB7  priority %d  \xC2\xB7  %s", t->ThreadId, t->Priority, t->State < ARRAYSIZE(states) ? states[t->State] : "?");
        FontDraw(s, Apxw.FontUi, x, y + 20, b, Ink);
        CHAR sz[32];
        ShFormatSize(sz, sizeof(sz), t->StackSize);
        _snprintf(b, sizeof(b), "Processor time %u.%03u s  \xC2\xB7  stack %s", (ULONG)(t->CycleTicks / 1000), (ULONG)(t->CycleTicks % 1000), sz);
        FontDraw(s, Apxw.FontUi, x, y + 40, b, Ink);
        FontDrawFit(s, Apxw.FontSmall, x, y + 60, "System threads are part of ApexOS 2003: they start with it and end with it. Task Manager shows how busy each one is.", Grey, d.right - x - 12);
    }
    BOOLEAN en[VB_COUNT] = { TRUE, TRUE };
    Buttons(w, s, p, SvBtns, en, VB_COUNT);
}

static int HitSvc(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < VB_COUNT; i++) { RECT r = BtnRect(p, i, VB_COUNT); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    RECT l = SvList(p);
    LONG rows = SvRows(p);
    for (LONG k = 0; k < rows && SvTop + k < (LONG)(DrvCount + SvThCount); k++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + k * ROW_H, l.right - l.left - 2, ROW_H);
        if (PtInRect(&r, x, y)) return EL_SVROW + (int)k;
    }
    return 0;
}

/* ================================================================ Performance Monitor */
#define PERF_N 100
enum { PC_CPU, PC_MEM, PC_POOL, PC_RX, PC_TX, PC_THREADS, PC_COUNT };
static const struct { PCSTR Name, Unit; ULONG Color; LONG Scale10; } Counters[PC_COUNT] = {   /* Scale10: tenths */
    { "% Processor Time", "%", RGB(220, 40, 40), 10 },
    { "% Memory In Use", "%", RGB(30, 110, 220), 10 },
    { "Kernel Pool", "MB", RGB(40, 160, 70), 10 },
    { "Network Received", "KB/s", RGB(200, 120, 0), 10 },
    { "Network Sent", "KB/s", RGB(150, 60, 190), 10 },
    { "Threads", "", RGB(0, 150, 160), 10 },
};
static LONG PerfVal[PC_COUNT][PERF_N];
static ULONG PerfCount;
static BOOLEAN PerfShow[PC_COUNT] = { TRUE, TRUE, TRUE, TRUE, TRUE, FALSE };
static BOOLEAN PerfFrozen;
static LONG PerfSel = PC_CPU;
static ULONGLONG PerfLast;
static THREAD_SNAPSHOT PerfTh[SV_MAXTH], PerfPrev[SV_MAXTH];
static ULONG PerfThN, PerfPrevN;
static ULONGLONG PerfRx, PerfTx;

static VOID PerfSample(VOID)
{
    memcpy(PerfPrev, PerfTh, sizeof(PerfTh));
    PerfPrevN = PerfThN;
    PerfThN = KeSnapshotThreads(PerfTh, SV_MAXTH);
    ULONGLONG total = 0, idle = 0;
    for (ULONG i = 0; i < PerfThN; i++) {
        ULONGLONG before = PerfTh[i].CycleTicks;
        for (ULONG j = 0; j < PerfPrevN; j++) if (PerfPrev[j].ThreadId == PerfTh[i].ThreadId) { before = PerfPrev[j].CycleTicks; break; }
        total += PerfTh[i].CycleTicks - before;
        if (PerfTh[i].Idle) idle += PerfTh[i].CycleTicks - before;
    }
    LONG v[PC_COUNT];
    v[PC_CPU] = PerfPrevN && total ? (LONG)(100 - idle * 100 / total) : 0;
    ULONG tp = MAX(MmStatistics.TotalPages, 1u);
    v[PC_MEM] = (LONG)((tp - MIN(MmStatistics.FreePages, tp)) * 100 / tp);
    POOL_STATISTICS ps;
    ExQueryPoolStatistics(&ps);
    v[PC_POOL] = (LONG)(ps.BytesAllocated / (1024 * 1024));
    NET_CONFIG c;
    NetQueryConfig(&c);
    v[PC_RX] = PerfCount ? (LONG)((c.RxBytes - MIN(PerfRx, c.RxBytes)) / 1024) : 0;
    v[PC_TX] = PerfCount ? (LONG)((c.TxBytes - MIN(PerfTx, c.TxBytes)) / 1024) : 0;
    PerfRx = c.RxBytes; PerfTx = c.TxBytes;
    v[PC_THREADS] = 0;                                   /* without the idle thread, as Services and Task Manager count */
    for (ULONG i = 0; i < PerfThN; i++) if (!PerfTh[i].Idle) v[PC_THREADS]++;
    for (int k = 0; k < PC_COUNT; k++) {
        memmove(PerfVal[k], PerfVal[k] + 1, sizeof(LONG) * (PERF_N - 1));
        PerfVal[k][PERF_N - 1] = v[k];
    }
    if (PerfCount < PERF_N) PerfCount++;
}

static RECT GraphRect(RECT p) { return (RECT){ p.left + 50, p.top + 76, p.right - 18, p.bottom - 52 - 26 - PC_COUNT * ROW_H - 16 }; }
static RECT LegendRect(RECT p) { RECT g = GraphRect(p); return (RECT){ p.left + 14, g.bottom + 22, p.right - 14, g.bottom + 22 + 26 + PC_COUNT * ROW_H }; }

enum { PB_FREEZE, PB_CLEAR, PB_COUNT };

static VOID PaintPerf(PSHWINDOW w, PSURFACE s, RECT p)
{
    Header(s, p, ShIcons.TaskMgr ? ShIcons.TaskMgr : ShIcons.Admin, "Performance Monitor",
           "How busy the computer has been over the last 100 seconds. Click a counter to show or hide it.");
    RECT g = GraphRect(p);
    LONG gw = g.right - g.left, gh = g.bottom - g.top;
    GdiFillRect(s, g, RGB(255, 255, 255));
    for (int i = 0; i <= 10; i++) {                       /* the grid and the scale, 0-100 */
        LONG y = g.bottom - gh * i / 10;
        GdiFillRect(s, MakeRect(g.left, y, gw, 1), i == 0 || i == 10 ? RGB(150, 160, 175) : RGB(226, 231, 238));
        CHAR n[8];
        _snprintf(n, sizeof(n), "%d", i * 10);
        LONG nw = FontMeasure(Apxw.FontSmall, n);
        FontDraw(s, Apxw.FontSmall, g.left - 6 - nw, y + 4, n, Grey);
    }
    for (int i = 0; i <= 10; i++) GdiFillRect(s, MakeRect(g.left + gw * i / 10, g.top, 1, gh), i == 0 || i == 10 ? RGB(150, 160, 175) : RGB(240, 243, 247));
    FontDraw(s, Apxw.FontSmall, g.left, g.bottom + 14, "100 s ago", Grey);
    LONG nw = FontMeasure(Apxw.FontSmall, "now");
    FontDraw(s, Apxw.FontSmall, g.right - nw, g.bottom + 14, "now", Grey);
    RECT old = s->Clip, cl;
    if (IntersectRect(&cl, &old, &g)) {
        GdiSetClip(s, &cl);
        for (int pass = 0; pass < 2; pass++)              /* the selected counter last, on top and thicker */
            for (int k = 0; k < PC_COUNT; k++) {
                if (!PerfShow[k] || (pass == 0) == (k == PerfSel)) continue;
                LONG px = 0, py = 0;
                for (ULONG i = PERF_N - PerfCount; i < PERF_N; i++) {
                    LONG v = CLAMP(PerfVal[k][i] * Counters[k].Scale10 / 10, 0, 100);
                    LONG x = g.left + (LONG)i * (gw - 1) / (PERF_N - 1), y = g.bottom - 1 - v * (gh - 2) / 100;
                    if (i > PERF_N - PerfCount) {
                        GdiLine(s, px, py, x, y, Counters[k].Color);
                        if (k == PerfSel) { GdiLine(s, px, py - 1, x, y - 1, Counters[k].Color); GdiLine(s, px, py + 1, x, y + 1, Counters[k].Color); }
                    }
                    px = x; py = y;
                }
            }
        GdiSetClip(s, &old);
    }
    if (PerfFrozen) FontDraw(s, Apxw.FontUiBold, g.left + 8, g.top + 18, "Display frozen", RGB(190, 90, 0));
    /* the legend: last, average, minimum, maximum */
    RECT l = LegendRect(p);
    LONG lw = l.right - l.left;
    PCSTR cols[] = { "Show", "Counter", "Last", "Average", "Minimum", "Maximum", "Scale" };
    LONG xs[] = { 10, 70, lw - 420, lw - 340, lw - 260, lw - 180, lw - 90 };
    TableHead(s, l, cols, xs, 7);
    for (int k = 0; k < PC_COUNT; k++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + k * ROW_H, lw - 2, ROW_H);
        if (k == PerfSel) GdiFillRect(s, r, RGB(221, 236, 252));
        else if (w->Hot == EL_CTR + k) GdiFillRect(s, r, RGB(240, 246, 253));
        Cl99Check(s, l.left + xs[0] + 6, r.top + 3, PerfShow[k], TRUE);
        GdiFillRect(s, MakeRect(l.left + xs[1], r.top + 9, 18, 3), Counters[k].Color);
        CHAR b[64];
        if (Counters[k].Unit[0]) _snprintf(b, sizeof(b), "%s (%s)", Counters[k].Name, Counters[k].Unit); else strcpy(b, Counters[k].Name);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[1] + 26, r.top + 15, b, Ink, xs[2] - xs[1] - 34);
        LONG last = 0, sum = 0, mn = 0, mx = 0;
        for (ULONG i = PERF_N - PerfCount; i < PERF_N; i++) {
            LONG v = PerfVal[k][i];
            if (i == PERF_N - PerfCount) mn = mx = v;
            mn = MIN(mn, v); mx = MAX(mx, v); sum += v; last = v;
        }
        LONG vals[4] = { last, PerfCount ? sum / (LONG)PerfCount : 0, mn, mx };
        for (int c = 0; c < 4; c++) {
            if (!PerfCount) strcpy(b, "-"); else _snprintf(b, sizeof(b), "%d", vals[c]);
            FontDraw(s, Apxw.FontUi, l.left + xs[2 + c], r.top + 15, b, Ink);
        }
        FontDraw(s, Apxw.FontUi, l.left + xs[6], r.top + 15, "1.0", Grey);
    }
    PCSTR btns[PB_COUNT] = { PerfFrozen ? "Unfreeze Display" : "Freeze Display", "Clear" };
    BOOLEAN en[PB_COUNT] = { TRUE, PerfCount > 0 };
    Buttons(w, s, p, btns, en, PB_COUNT);
}

static int HitPerf(RECT p, LONG x, LONG y)
{
    for (int i = 0; i < PB_COUNT; i++) { RECT r = BtnRect(p, i, PB_COUNT); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    RECT l = LegendRect(p);
    for (int k = 0; k < PC_COUNT; k++) {
        RECT r = MakeRect(l.left + 1, l.top + 25 + k * ROW_H, l.right - l.left - 2, ROW_H);
        if (PtInRect(&r, x, y)) return EL_CTR + k;
    }
    return 0;
}

/* ================================================================ the window */
/* Apex99: the tree on the left, as Windows 2000's Computer Management had it */
static RECT NavRect(RECT c, int i) { return MakeRect(c.left + 30, c.top + 30 + i * 20, NAV_W - 36, 18); }

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, ShY2kFace);
    RECT tree = (RECT){ c.left + 2, c.top + 2, c.left + NAV_W - 2, c.bottom - 2 };
    Cl99Sunken(s, tree, RGB(255, 255, 255));
    if (ShIcons.Admin16) GdiDrawImage(s, ShIcons.Admin16, c.left + 8, c.top + 8, 255);
    FontDrawFit(s, Apxw.FontUi, c.left + 28, c.top + 21, "Administrative Tools (Local)", Ink, NAV_W - 34);
    PAPXIMAGE icons[TOOL_COUNT] = { ShIcons.Hdd16, ShIcons.Events16, ShIcons.Network16, ShIcons.System16 ? ShIcons.System16 : ShIcons.Admin16,
                                    ShIcons.SysAdmin16 ? ShIcons.SysAdmin16 : ShIcons.Admin16, ShIcons.TaskMgr16 };
    for (int i = 0; i < TOOL_COUNT; i++) {
        RECT r = NavRect(c, i);
        for (LONG y = r.top - 10 + (i ? 0 : 8); y < r.top + 9; y += 2) GdiFillRect(s, MakeRect(c.left + 15, y, 1, 1), RGB(128, 128, 128));  /* the dotted lines */
        for (LONG x = c.left + 15; x < r.left - 2; x += 2) GdiFillRect(s, MakeRect(x, r.top + 9, 1, 1), RGB(128, 128, 128));
        if (icons[i]) GdiDrawImageScaled(s, icons[i], MakeRect(r.left, r.top + 1, 16, 16), 255);
        LONG tw = FontMeasure(Apxw.FontUi, ToolNames[i]);
        BOOLEAN sel = (ULONG)i == Tool;
        if (sel) GdiFillRect(s, MakeRect(r.left + 19, r.top, tw + 4, 18), ShY2kHot);
        FontDraw(s, Apxw.FontUi, r.left + 21, r.top + 14, ToolNames[i], sel ? RGB(255, 255, 255) : Ink);
    }
    RECT p = Pane(c);
    p.left += 2; p.top += 2; p.right -= 2; p.bottom -= 2;
    Cl99Sunken(s, InflateRectR(p, 0), RGB(255, 255, 255));
    p = InflateRectR(p, -2);
    switch (Tool) {
    case TOOL_DISK: PaintDisk(w, s, p); break;
    case TOOL_EVENTS: PaintEvents(w, s, p); break;
    case TOOL_NET: PaintNet(w, s, p); break;
    case TOOL_SVC: PaintSvc(w, s, p); break;
    case TOOL_PERF: PaintPerf(w, s, p); break;
    default: PaintSys(w, s, p); break;
    }
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < TOOL_COUNT; i++) { RECT r = NavRect(c, i); if (PtInRect(&r, x, y)) return EL_TOOL + i; }
    RECT p = Pane(c);
    switch (Tool) {
    case TOOL_DISK: return HitDisk(p, x, y);
    case TOOL_EVENTS: return HitEvents(p, x, y);
    case TOOL_NET: return HitNet(p, x, y);
    case TOOL_SVC: return HitSvc(p, x, y);
    case TOOL_PERF: return HitPerf(p, x, y);
    default: return HitSys(p, x, y);
    }
}

static VOID ShowTool(ULONG t)
{
    Tool = t;
    HostFocus = t == TOOL_NET;
    if (t == TOOL_DISK && !Busy) DiskRefresh();
    if (t == TOOL_EVENTS) EventsRefresh();
    if (t == TOOL_SVC) ServicesRefresh();
    if (t == TOOL_SYS) { DevCount = KeHasBootOption("/NODISK") ? 0 : IoQueryStorageDevices(Devs, 8); EventsRefresh(); }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_TOOL && id < EL_TOOL + TOOL_COUNT) ShowTool((ULONG)(id - EL_TOOL));
    else if (id >= EL_BTN && id < EL_BTN + 10) {
        int b = id - EL_BTN;
        if (Tool == TOOL_DISK) DiskButton(b);
        else if (Tool == TOOL_EVENTS) EventsButton(b);
        else if (Tool == TOOL_NET) NetButton(b);
        else if (Tool == TOOL_SVC) { if (b == VB_REFRESH) ServicesRefresh(); else SysButton(SB_TASKMGR); }
        else if (Tool == TOOL_PERF) {
            if (b == PB_FREEZE) PerfFrozen = !PerfFrozen;
            else { PerfCount = 0; memset(PerfVal, 0, sizeof(PerfVal)); }
        }
        else SysButton(b);
    } else if (id >= EL_VOL && id < EL_VOL + 26) {
        SelVol = id - EL_VOL;
        /* select the volume's block on its disk too */
        SelDisk = SelBlock = -1;
        for (ULONG d = 0; d < DiskCount; d++)
            for (ULONG k = 0; k < BlockCount[d]; k++)
                if (!Blocks[d][k].Free && Disks[d].Partitions[Blocks[d][k].Part].Letter == Vols[SelVol].Letter) { SelDisk = (LONG)d; SelBlock = (LONG)k; }
        if (Dbl) { WCHAR root[] = L"X:\\"; root[0] = Vols[SelVol].Letter; ExplorerOpenFolder(root); }
    } else if (id >= EL_PART && id < EL_PART + 64) {
        int v = id - EL_PART;
        SelDisk = v / 16;
        SelBlock = v % 16 == 15 ? -1 : v % 16;
        SelVol = -1;
        if (SelBlock >= 0 && !Blocks[SelDisk][SelBlock].Free) {
            WCHAR l = Disks[SelDisk].Partitions[Blocks[SelDisk][SelBlock].Part].Letter;
            for (ULONG i = 0; i < VolCount; i++) if (Vols[i].Letter == l) SelVol = (LONG)i;
        }
    } else if (id >= EL_FILTER && id < EL_FILTER + 4) {
        EvFilter = (ULONG)(id - EL_FILTER);
        EvSel = -1;
        EvTop = 0;
        EventsRefresh();
    } else if (id >= EL_SVROW && id < EL_SVROW + 100) {
        SvSel = SvTop + (id - EL_SVROW);
    } else if (id >= EL_CTR && id < EL_CTR + PC_COUNT) {
        int k = id - EL_CTR;
        if (PerfSel == k || !PerfShow[k]) PerfShow[k] = !PerfShow[k];      /* first click selects, the next hides */
        PerfSel = k;
    } else if (id >= EL_EVROW && id < EL_EVROW + 100) {
        EvSel = EvTop + (id - EL_EVROW);
    } else if (id == EL_HOST) {
        HostFocus = TRUE;
        RECT c = ShClientRect(w);
        ShEditClick(&Host, HostRect(Pane(c)), x);
    }
    UNREFERENCED_PARAMETER(y);
    ShInvalidateWindow(w);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    if (Tool == TOOL_SVC) {
        LONG rows = SvRows(Pane(ShClientRect(w)));
        SvTop = CLAMP(SvTop - Delta / 40 * 3, 0, MAX(0, (LONG)(DrvCount + SvThCount) - rows));
        ShInvalidateWindow(w);
        return;
    }
    if (Tool != TOOL_EVENTS) return;
    EvTop = MAX(EvTop - Delta / 40, 0);             /* 120 a notch: three rows */
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (Tool == TOOL_NET && HostFocus) {
        if (k->Code == 0x1C && !k->E0) { NetButton(NB_PING); ShInvalidateWindow(w); return; }
        if (ShEditKey(&Host, k)) { ShInvalidateWindow(w); return; }
    }
    if (Tool == TOOL_EVENTS && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) {
        RECT c = ShClientRect(w);
        LONG rows = EvRows(Pane(c));
        EvSel = CLAMP(EvSel + (k->Code == 0x50 ? 1 : -1), 0, (LONG)EvShown - 1);
        if (EvSel < EvTop) EvTop = EvSel;
        if (EvSel >= EvTop + rows) EvTop = EvSel - rows + 1;
        ShInvalidateWindow(w);
    }
    if (k->Code == 0x3F && !k->E0) { ShowTool(Tool); ShInvalidateWindow(w); }       /* F5: refresh */
}

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    ULONGLONG now = ShTicks();
    if (DiskJob.Done) {
        DiskJob.Done = FALSE;
        Busy = FALSE;
        DiskRefresh();
        if (!NT_SUCCESS(DiskJob.Status)) {
            CHAR b[120];
            _snprintf(b, sizeof(b), "That didn't work (error %08X). The disk may be in use, or full of partitions already.", DiskJob.Status);
            Message("Disk Management", b, MB_ICON_ERROR);
        }
        ShInvalidateWindow(w);
    }
    if (Dirty) { Dirty = FALSE; ShInvalidateWindow(w); }
    if (now - PerfLast >= 1000) {                       /* Performance Monitor samples every second while the window is open */
        PerfLast = now;
        if (!PerfFrozen) { PerfSample(); if (Tool == TOOL_PERF) ShInvalidateWindow(w); }
    }
    /* the caret blinks in Network Utilities; System and Event Viewer stay current */
    if (now - last >= (Tool == TOOL_NET ? 530u : 2000u)) {
        last = now;
        if (Tool == TOOL_SYS || (Tool == TOOL_NET)) ShInvalidateWindow(w);
    }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    ShowTool(Tool);
}

VOID AdminToolsShow(ULONG Which)
{
    ShowTool(MIN(Which, (ULONG)TOOL_COUNT - 1));
    ShOpenWindow(&AdminToolsWindow);
    ShInvalidateWindow(&AdminToolsWindow);
}

VOID AdminToolsInitialize(VOID)
{
    SHWINDOW *w = &AdminToolsWindow;
    ExInitializeFastMutex(&NetLock);
    w->Title = "Administrative Tools";
    w->Icon = ShIcons.Admin16;
    w->Rect = MakeRect(54, 30, 900 + 2 * FRAME, 600 + TITLE_H + FRAME);
    w->MinW = 820;
    w->MinH = 520;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->Tick = Tick;
    w->Opened = Opened;
    ShEditSet(&Host, "www.example.com", TRUE);
}
