/*
 * security.c - Apex Security: ApexOS's antivirus.
 *
 *   Definitions (secdefs.h, from tools/mksecdefs.py): byte and text signatures of well-known
 *   malware, the EICAR test file, and destructive scripts, plus heuristics: programs hiding
 *   behind a document's extension ("photo.jpg.exe"), autorun.inf worms, and programs whose
 *   contents say they are a program while their name says they are a picture.
 *
 *   Scans: Quick (where programs and downloads live), Full (every fixed and removable drive),
 *   Custom (a folder). They run on a thread of their own; the window shows the progress.
 *
 *   Real-time protection: every Windows program is looked at before it starts (W32ScanHook),
 *   and so is everything dragged in from the host (SecCheckNewFile). Severe and high threats
 *   are blocked and quarantined; potentially unwanted programs are reported and allowed.
 *
 *   Quarantine: C:\ApexOS\Quarantine, each file scrambled so nothing can run or open it,
 *   listed in quarantine.ini; it can be restored or deleted from the window.
 *
 *   Settings and the last scan: C:\ApexOS\security.ini. Everything it does goes in the
 *   event log ("ApexSecurity: ...").
 *
 *   Milestone 24: an Update page (what the definitions hold, and a check for newer ones,
 *   which come with each ApexOS release) and a History page, kept in securitylog.txt:
 *   scans, threats blocked, and what was quarantined, removed, allowed or restored.
 */
#include "shell.h"
#include "w32/w32.h"

typedef struct { PCSTR Name; UCHAR Severity; CHAR Kind, Where; const UCHAR *Pat; ULONG Len; } SEC_DEF;
#include "secdefs.h"

/* the definitions' version follows the release they came with: 1.<milestone>.<signatures> */
static PCSTR SecDefsVersion(VOID)
{
    static CHAR v[24];
    if (!v[0]) _snprintf(v, sizeof(v), "1.%u.%u", APEX_MILESTONE, (ULONG)SEC_DEFS_COUNT);
    return v;
}
#define DEF_COUNT ((ULONG)ARRAYSIZE(SecDefs))

SHWINDOW SecurityWindow;

#define QDIR    L"C:\\ApexOS\\Quarantine"
#define INI     L"C:\\ApexOS\\security.ini"
#define QINI    L"C:\\ApexOS\\Quarantine\\quarantine.ini"
#define HLOG    L"C:\\ApexOS\\securitylog.txt"
#define MAX_HIST 100
#define MAX_FOUND 64
#define MAX_QUAR  64
#define MAX_EXCL  16
#define SCAN_HEAD (2u * 1024 * 1024)    /* how much of a big file is read: its start ... */
#define SCAN_TAIL (256u * 1024)         /* ... and its end */

enum { SEV_NONE, SEV_LOW, SEV_HIGH, SEV_SEVERE };
static const PCSTR SevNames[4] = { "", "Low", "High", "Severe" };

/* ------------------------------------------------------------ state */
typedef struct { WCHAR Path[260]; CHAR Threat[48]; UCHAR Severity; UCHAR Status; } FOUND;   /* Status: 0 found, 1 quarantined, 2 deleted, 3 allowed */
static const PCSTR StatusNames[4] = { "Found", "Quarantined", "Deleted", "Allowed" };
typedef struct { WCHAR File[24]; WCHAR Original[260]; CHAR Threat[48]; LARGE_INTEGER When; } QUAR;

static PUCHAR Dec[64];                  /* the patterns, decoded (and lower-cased for text) */
static UCHAR Bucket[256][8], BucketCount[256];
static BOOLEAN SecReady;
static FAST_MUTEX SecLock;

static BOOLEAN RealTime = TRUE, DetectPua = TRUE;
BOOLEAN SecRealTimeOn(VOID) { return RealTime; }       /* ApexOS 2003: Security Center asks */
static WCHAR Excl[MAX_EXCL][260];
static ULONG ExclCount;
static LARGE_INTEGER LastScan;
static CHAR LastScanKind[16] = "";
static ULONG LastScanFiles, LastScanThreats, BlockedCount;
static LARGE_INTEGER LastCheck;

/* the history: newest last */
enum { H_SCAN, H_BLOCKED, H_QUAR, H_REMOVED, H_ALLOWED, H_RESTORED, H_DELETED, H_SETTING, H_UPDATE, H_KINDS };
static const PCSTR HistNames[H_KINDS] = { "Scan", "Blocked", "Quarantined", "Removed", "Allowed", "Restored", "Deleted", "Setting", "Update" };
typedef struct { LARGE_INTEGER When; UCHAR Kind; CHAR Text[120]; } HIST;
static HIST Hist[MAX_HIST];
static ULONG HistCount;
static FAST_MUTEX HistLock;
static LONG HistScroll;

static FOUND Found[MAX_FOUND];
static ULONG FoundCount;
static QUAR Quar[MAX_QUAR];
static ULONG QuarCount;

/* the scan in progress */
static volatile BOOLEAN Scanning, StopScan, ScanDone;
static volatile ULONG ScanFiles, ScanFolders;
static WCHAR ScanNow[260];
static ULONGLONG ScanStart, ScanTook;
static ULONG ScanKind;                  /* 0 quick, 1 full, 2 custom */
static WCHAR CustomPath[260];
static volatile BOOLEAN Dirty;

/* UTF-8 to UTF-16: ShUtf8ToUtf16 (zip.c, shared since Milestone 33) */

/* ------------------------------------------------------------ definitions */
static UCHAR Lower(UCHAR c) { return c >= 'A' && c <= 'Z' ? (UCHAR)(c + 32) : c; }

static VOID LoadDefinitions(VOID)
{
    for (ULONG i = 0; i < DEF_COUNT && i < 64; i++) {
        Dec[i] = ExAllocatePoolWithTag(NonPagedPool, SecDefs[i].Len + 1, 'ceSA');
        if (!Dec[i]) continue;
        for (ULONG k = 0; k < SecDefs[i].Len; k++) {
            UCHAR c = SecDefs[i].Pat[k] ^ 0x5A;
            Dec[i][k] = SecDefs[i].Kind == 'I' ? Lower(c) : c;
        }
        /* indexed by the first byte (both cases for text) so a file is read once */
        UCHAR f = Dec[i][0];
        if (BucketCount[f] < 8) Bucket[f][BucketCount[f]++] = (UCHAR)i;
        if (SecDefs[i].Kind == 'I' && f >= 'a' && f <= 'z' && BucketCount[f - 32] < 8) Bucket[f - 32][BucketCount[f - 32]++] = (UCHAR)i;
    }
}

static BOOLEAN ExtIn(PCWSTR Ext, PCSTR List)
{
    if (!Ext) return FALSE;
    CHAR e[12];
    ULONG n = 0;
    while (Ext[n] && n < 10) { e[n] = (CHAR)Lower((UCHAR)Ext[n]); n++; }
    e[n] = 0;
    /* List: " exe com scr " */
    for (PCSTR p = List; *p; ) {
        while (*p == ' ') p++;
        PCSTR q = p;
        while (*q && *q != ' ') q++;
        if ((ULONG)(q - p) == n && !strncmp(p, e, n)) return TRUE;
        p = q;
    }
    return FALSE;
}

static PCWSTR ExtOf(PCWSTR Leaf) { PCWSTR d = wcsrchr(Leaf, L'.'); return d ? d + 1 : NULL; }

#define PROGRAM_EXTS "exe com scr pif bat cmd vbs vbe js jse wsf hta ps1 msi cpl"
#define SCRIPT_EXTS  "bat cmd vbs vbe js jse wsf hta ps1"
#define DOC_EXTS     "jpg jpeg png gif bmp txt doc docx rtf pdf mp3 wav avi mp4 xls xlsx htm html zip"
#define TEXT_EXTS    "txt ini inf htm html xml log rtf csv"

/* what's in a file: the most serious thing found (Threat gets its name) */
static UCHAR ScanData(PCWSTR Path, const UCHAR *d, ULONG n, PCHAR Threat, ULONG Size)
{
    PCWSTR leaf = ShLeafName(Path);
    PCWSTR ext = ExtOf(leaf);
    BOOLEAN exe = n >= 64 && d[0] == 'M' && d[1] == 'Z';
    BOOLEAN script = ExtIn(ext, SCRIPT_EXTS), text = ExtIn(ext, TEXT_EXTS);
    UCHAR best = SEV_NONE;
    PCSTR bestName = NULL;
    for (ULONG p = 0; p < n; p++) {
        UCHAR c = d[p];
        for (ULONG b = 0; b < BucketCount[c]; b++) {
            ULONG i = Bucket[c][b];
            const SEC_DEF *s = &SecDefs[i];
            if (s->Severity <= best || !Dec[i] || p + s->Len > n) continue;
            if (s->Where == 'X' && !exe) continue;
            if (s->Where == 'S' && !script) continue;
            if (s->Where == 'T' && !script && !text) continue;
            if (s->Severity == SEV_LOW && !DetectPua) continue;
            ULONG k = 0;
            if (s->Kind == 'I') { while (k < s->Len && Lower(d[p + k]) == Dec[i][k]) k++; }
            else { while (k < s->Len && d[p + k] == Dec[i][k]) k++; }
            if (k == s->Len) { best = s->Severity; bestName = s->Name; }
        }
    }
    /* heuristics */
    if (best < SEV_HIGH && ExtIn(ext, PROGRAM_EXTS)) {
        /* "holiday.jpg.exe": a program dressed as a document */
        PCWSTR inner = NULL;
        for (PCWSTR q = leaf; q < ext - 1; q++) if (*q == L'.') inner = q + 1;
        if (inner) {
            WCHAR e2[12];
            ULONG m = 0;
            while (inner[m] && inner[m] != L'.' && m < 10) { e2[m] = inner[m]; m++; }
            e2[m] = 0;
            if (ExtIn(e2, DOC_EXTS)) { best = SEV_HIGH; bestName = "Trojan:Win32/DoubleExtension"; }
        }
    }
    if (best < SEV_HIGH && exe && ExtIn(ext, DOC_EXTS)) { best = SEV_HIGH; bestName = "Trojan:Win32/DisguisedProgram"; }
    if (best < SEV_HIGH && !_wcsicmp(leaf, L"autorun.inf") && n < 4096) {
        /* at a drive's root, starting a program by itself */
        CHAR t[4096];
        for (ULONG i = 0; i < n; i++) t[i] = (CHAR)Lower(d[i]);
        t[n] = 0;
        if ((strstr(t, "open=") || strstr(t, "shellexecute=")) && (strstr(t, ".exe") || strstr(t, ".scr") || strstr(t, ".vbs") || strstr(t, ".bat") || strstr(t, ".cmd")) &&
            wcslen(Path) <= 15) { best = SEV_HIGH; bestName = "Worm:INF/Autorun"; }
    }
    if (Threat && Size) { if (bestName) strncpy(Threat, bestName, Size - 1), Threat[Size - 1] = 0; else Threat[0] = 0; }
    return best;
}

static BOOLEAN Excluded(PCWSTR Path)
{
    for (ULONG i = 0; i < ExclCount; i++) {
        ULONG n = (ULONG)wcslen(Excl[i]);
        if (n && !_wcsnicmp(Path, Excl[i], n) && (Path[n] == 0 || Path[n] == L'\\' || Excl[i][n - 1] == L'\\')) return TRUE;
    }
    return FALSE;
}

/* read the start (and, for a big file, the end) and scan that */
static PUCHAR ScanBuf;
static UCHAR ScanFile(PCWSTR Path, PCHAR Threat, ULONG Size)
{
    HANDLE h;
    if (Threat && Size) Threat[0] = 0;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE))) return SEV_NONE;
    FILE_STANDARD_INFORMATION si;
    ULONGLONG size = 0;
    if (NT_SUCCESS(ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation))) size = (ULONGLONG)si.EndOfFile.QuadPart;
    ULONG n = 0, got = 0;
    LARGE_INTEGER off;
    off.QuadPart = 0;
    ULONG head = (ULONG)MIN(size, (ULONGLONG)SCAN_HEAD);
    if (head && NT_SUCCESS(ZwReadFile(h, ScanBuf, head, &off, &got))) n = got;
    if (size > SCAN_HEAD) {
        off.QuadPart = (LONGLONG)(size - SCAN_TAIL);
        if (off.QuadPart < (LONGLONG)n) off.QuadPart = n;
        if (NT_SUCCESS(ZwReadFile(h, ScanBuf + n, (ULONG)(size - off.QuadPart), &off, &got))) n += got;
    }
    ZwClose(h);
    return ScanData(Path, ScanBuf, n, Threat, Size);
}

/* ------------------------------------------------------------ settings, quarantine list */
static VOID SaveSettings(VOID)
{
    static CHAR b[6000];
    ULONG n = 0;
    n += _snprintf(b + n, sizeof(b) - n, "[Security]\r\nRealTime=%u\r\nPua=%u\r\nLastScan=%I64u\r\nLastScanKind=%s\r\nLastScanFiles=%u\r\nLastScanThreats=%u\r\nBlocked=%u\r\nLastCheck=%I64u\r\n",
                   RealTime, DetectPua, (ULONGLONG)LastScan.QuadPart, LastScanKind, LastScanFiles, LastScanThreats, BlockedCount,
                   (ULONGLONG)LastCheck.QuadPart);
    for (ULONG i = 0; i < ExclCount && n < sizeof(b) - 300; i++) {
        CHAR p[260];
        ShUtf16ToUtf8(p, sizeof(p), Excl[i], (ULONG)wcslen(Excl[i]));
        n += _snprintf(b + n, sizeof(b) - n, "Exclude=%s\r\n", p);
    }
    IoWriteWholeFile(INI, b, n);
}

static ULONGLONG ParseU64(PCSTR s) { ULONGLONG v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (ULONG)(*s++ - '0'); return v; }

static VOID LoadSettings(VOID)
{
    PCHAR data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(INI, (PVOID *)&data, &size))) return;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'ceSA');
    if (t) {
        memcpy(t, data, size);
        t[size] = 0;
        for (PCHAR line = t; line && *line; ) {
            PCHAR next = strchr(line, '\n');
            if (next) *next++ = 0;
            ULONG l = (ULONG)strlen(line);
            while (l && (line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
            PCHAR eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                PCSTR v = eq + 1;
                if (!_stricmp(line, "RealTime")) RealTime = ParseU64(v) != 0;
                else if (!_stricmp(line, "Pua")) DetectPua = ParseU64(v) != 0;
                else if (!_stricmp(line, "LastScan")) LastScan.QuadPart = (LONGLONG)ParseU64(v);
                else if (!_stricmp(line, "LastScanKind")) strncpy(LastScanKind, v, sizeof(LastScanKind) - 1);
                else if (!_stricmp(line, "LastScanFiles")) LastScanFiles = (ULONG)ParseU64(v);
                else if (!_stricmp(line, "LastScanThreats")) LastScanThreats = (ULONG)ParseU64(v);
                else if (!_stricmp(line, "Blocked")) BlockedCount = (ULONG)ParseU64(v);
                else if (!_stricmp(line, "LastCheck")) LastCheck.QuadPart = (LONGLONG)ParseU64(v);
                else if (!_stricmp(line, "Exclude") && ExclCount < MAX_EXCL) ShUtf8ToUtf16(Excl[ExclCount++], 260, v, (ULONG)strlen(v));
            }
            line = next;
        }
        ExFreePool(t);
    }
    ExFreePool(data);
}

static VOID SaveQuarantine(VOID)
{
    static CHAR b[MAX_QUAR * 420 + 64];
    ULONG n = 0;
    n += _snprintf(b + n, sizeof(b) - n, "; Apex Security quarantine: file|threat|time|original path\r\n");
    for (ULONG i = 0; i < QuarCount; i++) {
        CHAR f[32], o[300];
        ShUtf16ToUtf8(f, sizeof(f), Quar[i].File, (ULONG)wcslen(Quar[i].File));
        ShUtf16ToUtf8(o, sizeof(o), Quar[i].Original, (ULONG)wcslen(Quar[i].Original));
        n += _snprintf(b + n, sizeof(b) - n, "%s|%s|%I64u|%s\r\n", f, Quar[i].Threat, (ULONGLONG)Quar[i].When.QuadPart, o);
    }
    IoWriteWholeFile(QINI, b, n);
}

static VOID LoadQuarantine(VOID)
{
    PCHAR data;
    ULONG size;
    QuarCount = 0;
    if (!NT_SUCCESS(IoReadWholeFile(QINI, (PVOID *)&data, &size))) return;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'ceSA');
    if (t) {
        memcpy(t, data, size);
        t[size] = 0;
        for (PCHAR line = t; line && *line && QuarCount < MAX_QUAR; ) {
            PCHAR next = strchr(line, '\n');
            if (next) *next++ = 0;
            ULONG l = (ULONG)strlen(line);
            while (l && line[l - 1] == '\r') line[--l] = 0;
            PCHAR f[4];
            int k = 0;
            f[k++] = line;
            for (PCHAR p = line; *p && k < 4; p++) if (*p == '|') { *p = 0; f[k++] = p + 1; }
            if (k == 4 && line[0] != ';') {
                QUAR *q = &Quar[QuarCount++];
                ShUtf8ToUtf16(q->File, 24, f[0], (ULONG)strlen(f[0]));
                strncpy(q->Threat, f[1], sizeof(q->Threat) - 1);
                q->When.QuadPart = (LONGLONG)ParseU64(f[2]);
                ShUtf8ToUtf16(q->Original, 260, f[3], (ULONG)strlen(f[3]));
            }
            line = next;
        }
        ExFreePool(t);
    }
    ExFreePool(data);
}

/* move a file into quarantine: scrambled, so nothing can run or read it */
static VOID SaveHistory(VOID)
{
    static CHAR b[MAX_HIST * 150];
    ULONG n = 0;
    for (ULONG i = 0; i < HistCount && n < sizeof(b) - 160; i++)
        n += _snprintf(b + n, sizeof(b) - n, "%I64u|%u|%s\r\n", (ULONGLONG)Hist[i].When.QuadPart, Hist[i].Kind, Hist[i].Text);
    IoWriteWholeFile(HLOG, b, n);
}

static VOID LoadHistory(VOID)
{
    PCHAR data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(HLOG, (PVOID *)&data, &size))) return;
    PCHAR p = data, end = data + size;
    while (p < end && HistCount < MAX_HIST) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR l[200];
        ULONG n = MIN((ULONG)(p - line), 199u);
        memcpy(l, line, n);
        l[n] = 0;
        p++;
        while (n && (l[n - 1] == '\r' || l[n - 1] == ' ')) l[--n] = 0;
        PCHAR a = strchr(l, '|'), b = a ? strchr(a + 1, '|') : NULL;
        if (!b) continue;
        HIST *h = &Hist[HistCount++];
        h->When.QuadPart = (LONGLONG)ParseU64(l);
        h->Kind = (UCHAR)MIN(ParseU64(a + 1), (ULONGLONG)(H_KINDS - 1));
        strncpy(h->Text, b + 1, sizeof(h->Text) - 1);
        h->Text[sizeof(h->Text) - 1] = 0;
    }
    ExFreePool(data);
}

/* note something in the history (any thread) */
static VOID History(UCHAR Kind, PCSTR Fmt, ...)
{
    __builtin_va_list ap;                           /* w32.h has its own va_list */
    __builtin_va_start(ap, Fmt);
    ExAcquireFastMutex(&HistLock);
    if (HistCount == MAX_HIST) { memmove(Hist, Hist + 1, sizeof(HIST) * (MAX_HIST - 1)); HistCount--; }
    HIST *h = &Hist[HistCount++];
    KeQuerySystemTime(&h->When);
    h->Kind = Kind;
    _vsnprintf(h->Text, sizeof(h->Text), Fmt, ap);
    h->Text[sizeof(h->Text) - 1] = 0;
    for (PCHAR c = h->Text; *c; c++) if (*c == '|' || *c == '\r' || *c == '\n') *c = ' ';
    SaveHistory();
    ExReleaseFastMutex(&HistLock);
    __builtin_va_end(ap);
    Dirty = TRUE;
}

static VOID LeafUtf8(PCWSTR Path, PCHAR Out, ULONG Size)
{
    PCWSTR lw = ShLeafName(Path);
    ShUtf16ToUtf8(Out, Size, lw, (ULONG)wcslen(lw));
}

static NTSTATUS Quarantine(PCWSTR Path, PCSTR Threat)
{
    PUCHAR data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(Path, (PVOID *)&data, &size);
    if (!NT_SUCCESS(st)) return st;
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, QDIR, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    ExAcquireFastMutex(&SecLock);
    if (QuarCount >= MAX_QUAR) { ExReleaseFastMutex(&SecLock); ExFreePool(data); return STATUS_INSUFFICIENT_RESOURCES; }
    QUAR *q = &Quar[QuarCount];
    static ULONG seq;
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    _snwprintf(q->File, 24, L"Q%08X.QTN", (ULONG)(now.QuadPart / 10000) + seq++);
    WCHAR qpath[280];
    ShJoinPath(qpath, 280, QDIR, q->File);
    for (ULONG i = 0; i < size; i++) data[i] ^= (UCHAR)(0xA5 + i * 7);
    st = IoWriteWholeFile(qpath, data, size);
    ExFreePool(data);
    if (NT_SUCCESS(st)) {
        st = ZwDeleteFile(Path);
        if (!NT_SUCCESS(st)) ZwDeleteFile(qpath);
    }
    if (NT_SUCCESS(st)) {
        wcsncpy(q->Original, Path, 259);
        strncpy(q->Threat, Threat, sizeof(q->Threat) - 1);
        q->When = now;
        QuarCount++;
        SaveQuarantine();
    }
    ExReleaseFastMutex(&SecLock);
    DbgPrint("ApexSecurity: %s %S quarantined: %s\n", Threat, Path, NT_SUCCESS(st) ? "done" : "failed");
    if (NT_SUCCESS(st)) { CHAR leaf[80]; LeafUtf8(Path, leaf, sizeof(leaf)); History(H_QUAR, "%s (%s)", Threat, leaf); }
    return st;
}

static NTSTATUS Restore(ULONG i)
{
    QUAR *q = &Quar[i];
    WCHAR qpath[280];
    ShJoinPath(qpath, 280, QDIR, q->File);
    PUCHAR data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(qpath, (PVOID *)&data, &size);
    if (!NT_SUCCESS(st)) return st;
    for (ULONG k = 0; k < size; k++) data[k] ^= (UCHAR)(0xA5 + k * 7);
    st = IoWriteWholeFile(q->Original, data, size);
    ExFreePool(data);
    if (!NT_SUCCESS(st)) return st;
    ZwDeleteFile(qpath);
    /* it was let back in on purpose: don't block it again */
    if (ExclCount < MAX_EXCL) wcscpy(Excl[ExclCount++], q->Original);
    DbgPrint("ApexSecurity: %S restored from quarantine and allowed\n", q->Original);
    { CHAR leaf[80]; LeafUtf8(q->Original, leaf, sizeof(leaf)); History(H_RESTORED, "%s (%s), now excluded from scans", q->Threat, leaf); }
    memmove(&Quar[i], &Quar[i + 1], (QuarCount - i - 1) * sizeof(QUAR));
    QuarCount--;
    SaveQuarantine();
    SaveSettings();
    return STATUS_SUCCESS;
}

static VOID DeleteQuarantined(ULONG i)
{
    WCHAR qpath[280];
    ShJoinPath(qpath, 280, QDIR, Quar[i].File);
    ZwDeleteFile(qpath);
    DbgPrint("ApexSecurity: quarantined %s deleted\n", Quar[i].Threat);
    History(H_DELETED, "%s, deleted from quarantine", Quar[i].Threat);
    memmove(&Quar[i], &Quar[i + 1], (QuarCount - i - 1) * sizeof(QUAR));
    QuarCount--;
    SaveQuarantine();
}

/* ------------------------------------------------------------ real-time protection */
static BOOLEAN RealTimeHook(PCWSTR Path, const UCHAR *Data, ULONG Size, PCHAR Threat, ULONG ThreatSize)
{
    if (!RealTime || !SecReady || Excluded(Path)) return FALSE;
    CHAR name[48];
    UCHAR sev = ScanData(Path, Data, Size, name, sizeof(name));
    if (sev == SEV_NONE) return FALSE;
    CHAR msg[200], leaf[100];
    PCWSTR lw = ShLeafName(Path);
    ShUtf16ToUtf8(leaf, sizeof(leaf), lw, (ULONG)wcslen(lw));
    if (sev == SEV_LOW) {
        DbgPrint("ApexSecurity: warning: %S is potentially unwanted (%s); allowed to run\n", Path, name);
        _snprintf(msg, sizeof(msg), "%s is potentially unwanted (%s). It was allowed to run.", leaf, name);
        History(H_ALLOWED, "%s (%s): potentially unwanted, allowed to run", name, leaf);
        ShNotify("Apex Security", msg);
        return FALSE;
    }
    DbgPrint("ApexSecurity: threat blocked: %s in %S\n", name, Path);
    History(H_BLOCKED, "%s in %s, stopped before it ran", name, leaf);
    Quarantine(Path, name);
    BlockedCount++;
    SaveSettings();
    _snprintf(msg, sizeof(msg), "Threat blocked: %s in %s. It's in quarantine now.", name, leaf);
    ShNotify("Apex Security", msg);
    if (Threat && ThreatSize) { strncpy(Threat, name, ThreatSize - 1); Threat[ThreatSize - 1] = 0; }
    Dirty = TRUE;
    return TRUE;
}

/* a file that just arrived (dragged in from the host): TRUE = it was a threat and is gone */
BOOLEAN SecCheckNewFile(PCWSTR Path)
{
    if (!RealTime || !SecReady || Excluded(Path)) return FALSE;
    CHAR name[48];
    ExAcquireFastMutex(&SecLock);
    static PUCHAR buf;
    if (!buf) buf = ExAllocatePoolWithTag(NonPagedPool, SCAN_HEAD + SCAN_TAIL, 'ceSA');
    PUCHAR save = ScanBuf;
    if (Scanning || !buf) { ExReleaseFastMutex(&SecLock); return FALSE; }
    ScanBuf = buf;
    UCHAR sev = ScanFile(Path, name, sizeof(name));
    ScanBuf = save;
    ExReleaseFastMutex(&SecLock);
    if (sev < SEV_HIGH) return FALSE;
    Quarantine(Path, name);
    BlockedCount++;
    SaveSettings();
    CHAR msg[200];
    _snprintf(msg, sizeof(msg), "A file you dragged in contained %s. It's in quarantine now.", name);
    { CHAR leaf[80]; LeafUtf8(Path, leaf, sizeof(leaf)); History(H_BLOCKED, "%s in %s, a file dragged in", name, leaf); }
    ShNotify("Apex Security", msg);
    Dirty = TRUE;
    return TRUE;
}

/* ------------------------------------------------------------ scanning */
static VOID AddFound(PCWSTR Path, PCSTR Threat, UCHAR Sev)
{
    ExAcquireFastMutex(&SecLock);
    for (ULONG i = 0; i < FoundCount; i++) if (!_wcsicmp(Found[i].Path, Path)) { ExReleaseFastMutex(&SecLock); return; }
    if (FoundCount < MAX_FOUND) {
        FOUND *f = &Found[FoundCount++];
        wcsncpy(f->Path, Path, 259);
        strncpy(f->Threat, Threat, sizeof(f->Threat) - 1);
        f->Severity = Sev;
        f->Status = 0;
    }
    ExReleaseFastMutex(&SecLock);
    DbgPrint("ApexSecurity: %s found in %S (severity: %s)\n", Threat, Path, SevNames[Sev]);
}

static VOID Walk(PCWSTR Dir, ULONG Depth)
{
    if (StopScan || Depth > 14) return;
    if (!_wcsicmp(Dir, QDIR)) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) return;
    ScanFolders++;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'ceSA');
    PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 520, 'ceSA');
    ULONG got;
    BOOLEAN restart = TRUE;
    while (buf && child && !StopScan && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR name[128];
            ULONG n = MIN(e->FileNameLength / 2, 127u);
            memcpy(name, e->FileName, n * 2);
            name[n] = 0;
            BOOLEAN dots = (n == 1 && name[0] == '.') || (n == 2 && name[0] == '.' && name[1] == '.');
            if (!dots) {
                ShJoinPath(child, 260, Dir, name);
                if (e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) Walk(child, Depth + 1);
                else if (!Excluded(child)) {
                    wcsncpy(ScanNow, child, 259);
                    CHAR threat[48];
                    UCHAR sev = ScanFile(child, threat, sizeof(threat));
                    ScanFiles++;
                    if (sev) AddFound(child, threat, sev);
                    if ((ScanFiles & 15) == 0) Dirty = TRUE;
                }
            }
            if (!e->NextEntryOffset || StopScan) break;
            e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    if (child) ExFreePool(child);
    ZwClose(h);
}

static VOID ScanWorker(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    static const PCSTR kinds[] = { "Quick", "Full", "Custom" };
    DbgPrint("ApexSecurity: %s scan started\n", kinds[ScanKind]);
    if (!ScanBuf) ScanBuf = ExAllocatePoolWithTag(NonPagedPool, SCAN_HEAD + SCAN_TAIL, 'ceSA');
    ULONG before = FoundCount;
    if (ScanBuf) {
        if (ScanKind == 0) {
            /* where programs, downloads and what was dragged in end up */
            static const PCWSTR quick[] = { L"C:\\Users", L"C:\\ApexOS\\Temp", L"C:\\Program Files", L"C:\\Desktop", L"C:\\Downloads", L"C:\\ApexOS\\Desktop" };
            for (ULONG i = 0; i < ARRAYSIZE(quick) && !StopScan; i++) Walk(quick[i], 0);
            /* and the files at the top of C: (autorun.inf and friends) */
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, L"C:\\", FILE_DIRECTORY_FILE))) {
                PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'ceSA');
                ULONG got;
                BOOLEAN restart = TRUE;
                while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
                    restart = FALSE;
                    PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
                    for (;;) {
                        if (!(e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                            WCHAR p[140] = L"C:\\";
                            ULONG n = MIN(e->FileNameLength / 2, 127u);
                            memcpy(p + 3, e->FileName, n * 2);
                            p[3 + n] = 0;
                            if (!Excluded(p)) {
                                wcsncpy(ScanNow, p, 259);
                                CHAR threat[48];
                                UCHAR sev = ScanFile(p, threat, sizeof(threat));
                                ScanFiles++;
                                if (sev) AddFound(p, threat, sev);
                            }
                        }
                        if (!e->NextEntryOffset) break;
                        e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
                    }
                }
                if (buf) ExFreePool(buf);
                ZwClose(h);
            }
        } else if (ScanKind == 1) {
            for (WCHAR l = 'C'; l <= 'Z' && !StopScan; l++) {
                ULONG k = IoQueryDriveKind(l);
                if (k != DRIVE_KIND_FIXED && k != DRIVE_KIND_REMOVABLE) continue;
                WCHAR root[] = L"X:\\";
                root[0] = l;
                Walk(root, 0);
            }
        } else Walk(CustomPath, 0);
    }
    ScanTook = ShTicks() - ScanStart;
    KeQuerySystemTime(&LastScan);
    strcpy(LastScanKind, kinds[ScanKind]);
    LastScanFiles = ScanFiles;
    LastScanThreats = FoundCount - before;
    DbgPrint("ApexSecurity: %s scan %s: %u files in %u folders, %u threats, %u ms\n", kinds[ScanKind], StopScan ? "stopped" : "finished",
             ScanFiles, ScanFolders, LastScanThreats, (ULONG)ScanTook);
    SaveSettings();
    History(H_SCAN, "%s scan %s: %u files, %u threat%s, %u:%02u", kinds[ScanKind], StopScan ? "stopped" : "finished", ScanFiles,
            LastScanThreats, LastScanThreats == 1 ? "" : "s", (ULONG)(ScanTook / 60000), (ULONG)(ScanTook / 1000 % 60));
    Scanning = FALSE;
    ScanDone = TRUE;
    Dirty = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID StartScan(ULONG Kind)
{
    if (Scanning) return;
    ScanKind = Kind;
    ScanFiles = ScanFolders = 0;
    ScanNow[0] = 0;
    StopScan = FALSE;
    ScanStart = ShTicks();
    /* a new scan starts a new list; what was dealt with stays out of it */
    ExAcquireFastMutex(&SecLock);
    ULONG k = 0;
    for (ULONG i = 0; i < FoundCount; i++) if (Found[i].Status == 0) Found[k++] = Found[i];
    FoundCount = k;
    ExReleaseFastMutex(&SecLock);
    Scanning = TRUE;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, ScanWorker, NULL, 6, "Apex Security scan"))) Scanning = FALSE;
}

/* ================================================================ the window */
enum { PAGE_HOME, PAGE_UPDATE, PAGE_HISTORY, PAGE_THREATS, PAGE_QUAR, PAGE_SETTINGS, PAGE_COUNT };
static const PCSTR PageNames[PAGE_COUNT] = { "Home", "Update", "History", "Threats", "Quarantine", "Settings" };
static BOOLEAN Checking;
static ULONGLONG CheckStart;
static BOOLEAN Checked;
static ULONG Page;
static LONG Sel = -1;

enum {
    EL_PAGE = EL_FIRST, EL_BTN = 20, EL_ROW = 100, EL_RT = 300, EL_PUA, EL_EXROW = 320,
};
#define NAV_W 170
#define ROW_H 22
static const ULONG Ink = RGB(24, 32, 44), Grey = RGB(96, 110, 126);

static RECT Pane(RECT c) { return (RECT){ c.left + NAV_W + 1, c.top, c.right, c.bottom }; }
static RECT NavRect(RECT c, int i) { return MakeRect(c.left + 8, c.top + 70 + i * 40, NAV_W - 16, 36); }
static RECT Btn(RECT p, int i, int n, LONG w) { LONG x0 = p.right - 16 - n * w - (n - 1) * 8; return MakeRect(x0 + i * (w + 8), p.bottom - 40, w, 28); }
static RECT ListR(RECT p) { return (RECT){ p.left + 16, p.top + 70, p.right - 16, p.bottom - 52 }; }

static ULONG ActiveThreats(VOID) { ULONG n = 0; for (ULONG i = 0; i < FoundCount; i++) if (Found[i].Status == 0) n++; return n; }

static VOID Table(PSURFACE s, RECT l, PCSTR const *Cols, const LONG *X, int N)
{
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
    GdiGradientRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 22), RGB(255, 255, 255), RGB(236, 240, 245));
    GdiFillRect(s, MakeRect(l.left + 1, l.top + 23, l.right - l.left - 2, 1), RGB(214, 220, 228));
    for (int i = 0; i < N; i++) FontDraw(s, Apxw.FontUi, l.left + X[i], l.top + 16, Cols[i], RGB(40, 52, 68));
}

static VOID PaintHome(PSHWINDOW w, PSURFACE s, RECT p)
{
    ULONG threats = ActiveThreats();
    ULONG top, bottom;
    PCSTR head, sub;
    CHAR b[220];
    if (threats) { top = RGB(222, 70, 60); bottom = RGB(170, 30, 30); head = "Action needed"; _snprintf(b, sizeof(b), "%u threat%s found. Open Threats to quarantine or remove %s.", threats, threats == 1 ? " was" : "s were", threats == 1 ? "it" : "them"); sub = b; }
    else if (!RealTime) { top = RGB(240, 180, 40); bottom = RGB(200, 130, 10); head = "Real-time protection is off"; sub = "Programs aren't checked before they run. Turn it back on in Settings."; }
    else { top = RGB(60, 180, 90); bottom = RGB(30, 130, 60); head = "Your computer is protected"; sub = "Real-time protection is on, and no threats are waiting for you."; }
    RECT ban = MakeRect(p.left + 16, p.top + 16, p.right - p.left - 32, 96);
    GdiGradientRect(s, ban, top, bottom);
    if (ShIcons.Security) GdiDrawImageScaled(s, ShIcons.Security, MakeRect(ban.left + 18, ban.top + 16, 64, 64), 255);
    FontDraw(s, Apxw.FontDisplay ? Apxw.FontDisplay : Apxw.FontUiBold, ban.left + 100, ban.top + 44, head, RGB(255, 255, 255));
    FontDrawFit(s, Apxw.FontUi, ban.left + 100, ban.top + 70, sub, RGB(255, 255, 255), ban.right - ban.left - 116);

    LONG x = p.left + 20, y = ban.bottom + 34;
    if (Scanning || ScanDone) {
        static const PCSTR kinds[] = { "Quick scan", "Full scan", "Custom scan" };
        FontDraw(s, Apxw.FontUiBold, x, y, Scanning ? kinds[ScanKind] : "Scan finished", ShColors.Heading);
        ULONG secs = (ULONG)((Scanning ? ShTicks() - ScanStart : ScanTook) / 1000);
        _snprintf(b, sizeof(b), "%u files in %u folders  \xC2\xB7  %u threats  \xC2\xB7  %u:%02u", ScanFiles, ScanFolders, ActiveThreats(), secs / 60, secs % 60);
        FontDraw(s, Apxw.FontUi, x + 150, y, b, Grey);
        y += 14;
        RECT bar = MakeRect(x, y, p.right - x - 20, 14);
        GdiFillRect(s, bar, RGB(230, 234, 240));
        if (Scanning) {
            /* no total is known up front: a band that sweeps across */
            LONG bw = (bar.right - bar.left) / 4, span = bar.right - bar.left - bw;
            LONG pos = (LONG)((ShTicks() / 8) % (ULONGLONG)(2 * span));
            if (pos > span) pos = 2 * span - pos;
            GdiGradientRect(s, MakeRect(bar.left + pos, bar.top, bw, 14), RGB(110, 200, 120), RGB(40, 150, 70));
        } else GdiGradientRect(s, bar, RGB(110, 200, 120), RGB(40, 150, 70));
        y += 32;
        if (Scanning) {
            CHAR now[260];
            ShUtf16ToUtf8(now, sizeof(now), ScanNow, (ULONG)wcslen(ScanNow));
            FontDrawFit(s, Apxw.FontSmall, x, y - 10, now, Grey, p.right - x - 20);
        }
        y += 10;
    }
    FontDraw(s, Apxw.FontUiBold, x, y, "Last scan", Grey);
    if (LastScan.QuadPart) {
        CHAR t[48];
        ShFormatTime(t, sizeof(t), LastScan);
        _snprintf(b, sizeof(b), "%s scan, %s: %u files, %u threats", LastScanKind, t, LastScanFiles, LastScanThreats);
    } else strcpy(b, "Never. Run a quick scan to check the places threats usually are.");
    FontDrawFit(s, Apxw.FontUi, x + 150, y, b, Ink, p.right - x - 170);
    y += 22;
    FontDraw(s, Apxw.FontUiBold, x, y, "Real-time protection", Grey);
    FontDraw(s, Apxw.FontUi, x + 150, y, RealTime ? "On: programs are checked before they run" : "Off", RealTime ? Ink : RGB(190, 90, 0));
    y += 22;
    FontDraw(s, Apxw.FontUiBold, x, y, "Definitions", Grey);
    _snprintf(b, sizeof(b), "Version %s  \xC2\xB7  %u signatures and 3 heuristics", SecDefsVersion(), DEF_COUNT);
    FontDraw(s, Apxw.FontUi, x + 150, y, b, Ink);
    y += 22;
    FontDraw(s, Apxw.FontUiBold, x, y, "Blocked so far", Grey);
    _snprintf(b, sizeof(b), "%u  \xC2\xB7  %u in quarantine", BlockedCount, QuarCount);
    FontDraw(s, Apxw.FontUi, x + 150, y, b, Ink);

    static const PCSTR btns[] = { "Quick Scan", "Full Scan", "Custom Scan...", "Stop" };
    for (int i = 0; i < 4; i++) {
        RECT r = Btn(p, i, 4, 126);
        BOOLEAN en = i == 3 ? Scanning : !Scanning;
        if (!en) ShDrawFlatButton(s, r, btns[i], FALSE, FALSE, FALSE);
        else ShDrawButton(s, r, btns[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
    }
}

static VOID PaintThreats(PSHWINDOW w, PSURFACE s, RECT p)
{
    CHAR b[300];
    _snprintf(b, sizeof(b), "Threats: %u waiting for you", ActiveThreats());
    FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 32, b, ShColors.Heading);
    FontDraw(s, Apxw.FontUi, p.left + 16, p.top + 52, "What scans found. Quarantine keeps a copy you can restore; Remove deletes it.", Grey);
    RECT l = ListR(p);
    LONG lw = l.right - l.left;
    static const PCSTR cols[] = { "Threat", "Severity", "Status", "Where" };
    LONG xs[] = { 30, 230, 310, 410 };
    Table(s, l, cols, xs, 4);
    ExAcquireFastMutex(&SecLock);
    for (ULONG i = 0; i < FoundCount && 25 + (LONG)(i + 1) * ROW_H < l.bottom - l.top; i++) {
        FOUND *f = &Found[i];
        RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)i * ROW_H, lw - 2, ROW_H);
        BOOLEAN sel = (LONG)i == Sel;
        if (sel) GdiFillRect(s, r, ShColors.Accent);
        else if (w->Hot == EL_ROW + (int)i) GdiFillRect(s, r, RGB(232, 242, 252));
        ULONG ink = sel ? RGB(255, 255, 255) : f->Status ? RGB(130, 136, 146) : Ink;
        ShDrawStatusDot(s, r.left + 10, r.top + 5, f->Status ? RGB(150, 150, 150) : f->Severity >= SEV_SEVERE ? RGB(210, 40, 40) : f->Severity == SEV_HIGH ? RGB(235, 140, 20) : RGB(230, 200, 40));
        FontDrawFit(s, Apxw.FontUi, l.left + xs[0], r.top + 16, f->Threat, ink, xs[1] - xs[0] - 8);
        FontDraw(s, Apxw.FontUi, l.left + xs[1], r.top + 16, SevNames[f->Severity], ink);
        FontDraw(s, Apxw.FontUi, l.left + xs[2], r.top + 16, StatusNames[f->Status], ink);
        ShUtf16ToUtf8(b, sizeof(b), f->Path, (ULONG)wcslen(f->Path));
        FontDrawFit(s, Apxw.FontUi, l.left + xs[3], r.top + 16, b, ink, lw - xs[3] - 8);
    }
    BOOLEAN active = Sel >= 0 && Sel < (LONG)FoundCount && Found[Sel].Status == 0;
    ExReleaseFastMutex(&SecLock);
    if (!FoundCount) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 46, "No threats. Scans list what they find here.", Grey);
    static const PCSTR btns[] = { "Quarantine", "Remove", "Allow", "Quarantine All" };
    BOOLEAN en[4] = { active, active, active, ActiveThreats() > 0 };
    for (int i = 0; i < 4; i++) {
        RECT r = Btn(p, i, 4, 120);
        if (!en[i]) ShDrawFlatButton(s, r, btns[i], FALSE, FALSE, FALSE);
        else ShDrawButton(s, r, btns[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
    }
}

static VOID PaintQuar(PSHWINDOW w, PSURFACE s, RECT p)
{
    CHAR b[300], t[48];
    _snprintf(b, sizeof(b), "Quarantine: %u item%s", QuarCount, QuarCount == 1 ? "" : "s");
    FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 32, b, ShColors.Heading);
    FontDraw(s, Apxw.FontUi, p.left + 16, p.top + 52, "Locked away, scrambled so they can't run. Restore one only if you're sure it's safe.", Grey);
    RECT l = ListR(p);
    LONG lw = l.right - l.left;
    static const PCSTR cols[] = { "Threat", "Quarantined", "Was at" };
    LONG xs[] = { 12, 220, 370 };
    Table(s, l, cols, xs, 3);
    for (ULONG i = 0; i < QuarCount && 25 + (LONG)(i + 1) * ROW_H < l.bottom - l.top; i++) {
        QUAR *q = &Quar[i];
        RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)i * ROW_H, lw - 2, ROW_H);
        BOOLEAN sel = (LONG)i == Sel;
        if (sel) GdiFillRect(s, r, ShColors.Accent);
        else if (w->Hot == EL_ROW + (int)i) GdiFillRect(s, r, RGB(232, 242, 252));
        ULONG ink = sel ? RGB(255, 255, 255) : Ink;
        FontDrawFit(s, Apxw.FontUi, l.left + xs[0], r.top + 16, q->Threat, ink, xs[1] - xs[0] - 8);
        ShFormatTime(t, sizeof(t), q->When);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[1], r.top + 16, t, ink, xs[2] - xs[1] - 8);
        ShUtf16ToUtf8(b, sizeof(b), q->Original, (ULONG)wcslen(q->Original));
        FontDrawFit(s, Apxw.FontUi, l.left + xs[2], r.top + 16, b, ink, lw - xs[2] - 8);
    }
    if (!QuarCount) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 46, "Nothing is in quarantine.", Grey);
    static const PCSTR btns[] = { "Restore", "Delete", "Delete All" };
    BOOLEAN en[3] = { Sel >= 0 && Sel < (LONG)QuarCount, Sel >= 0 && Sel < (LONG)QuarCount, QuarCount > 0 };
    for (int i = 0; i < 3; i++) {
        RECT r = Btn(p, i, 3, 120);
        if (!en[i]) ShDrawFlatButton(s, r, btns[i], FALSE, FALSE, FALSE);
        else ShDrawButton(s, r, btns[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
    }
}

static VOID PaintUpdate(PSHWINDOW w, PSURFACE s, RECT p)
{
    CHAR b[220];
    RECT ban = MakeRect(p.left + 16, p.top + 16, p.right - p.left - 32, 96);
    if (Checking) GdiGradientRect(s, ban, RGB(70, 140, 220), RGB(30, 90, 170));
    else GdiGradientRect(s, ban, RGB(60, 180, 90), RGB(30, 130, 60));
    if (ShIcons.Security) GdiDrawImageScaled(s, ShIcons.Security, MakeRect(ban.left + 18, ban.top + 16, 64, 64), 255);
    FontDraw(s, Apxw.FontDisplay ? Apxw.FontDisplay : Apxw.FontUiBold, ban.left + 100, ban.top + 44,
             Checking ? "Checking for updates..." : "Definitions are up to date", RGB(255, 255, 255));
    FontDrawFit(s, Apxw.FontUi, ban.left + 100, ban.top + 70,
                Checking ? "Looking for definitions newer than the ones you have." :
                Checked ? "You have the newest definitions for this release of ApexOS 2003." :
                          "New definitions come with each release of ApexOS 2003.", RGB(255, 255, 255), ban.right - ban.left - 116);
    if (Checking) {                                     /* a band that sweeps across while it checks */
        RECT bar = MakeRect(ban.left + 100, ban.bottom - 14, ban.right - ban.left - 120, 6);
        GdiFillRect(s, bar, ARGB(80, 255, 255, 255));
        LONG bw = (bar.right - bar.left) / 4, span = bar.right - bar.left - bw, pos = (LONG)((ShTicks() / 6) % (ULONGLONG)(2 * span));
        if (pos > span) pos = 2 * span - pos;
        GdiFillRect(s, MakeRect(bar.left + pos, bar.top, bw, 6), RGB(255, 255, 255));
    }
    ULONG sev[4] = { 0 };
    for (ULONG i = 0; i < DEF_COUNT; i++) sev[SecDefs[i].Severity & 3]++;
    LONG x = p.left + 20, y = ban.bottom + 40;
    struct { PCSTR K; CHAR V[160]; } rows[6];
    rows[0].K = "Definitions version";  _snprintf(rows[0].V, 160, "%s", SecDefsVersion());
    rows[1].K = "Signatures";           _snprintf(rows[1].V, 160, "%u: %u severe, %u high, %u potentially unwanted", DEF_COUNT, sev[SEV_SEVERE], sev[SEV_HIGH], sev[SEV_LOW]);
    rows[2].K = "Heuristics";           strcpy(rows[2].V, "3: hidden extensions, autorun worms, programs posing as pictures");
    rows[3].K = "Engine version";       _snprintf(rows[3].V, 160, "1.%u.%u (ApexOS 2003 Milestone %s)", APEX_MILESTONE, NtBuildNumber, APEX_MILESTONE_STR);
    rows[4].K = "Built";                _snprintf(rows[4].V, 160, "%s", __DATE__);
    rows[5].K = "Last checked";
    if (LastCheck.QuadPart) ShFormatTime(rows[5].V, 160, LastCheck); else strcpy(rows[5].V, "Never");
    for (int i = 0; i < 6; i++, y += 24) {
        FontDraw(s, Apxw.FontUiBold, x, y, rows[i].K, Grey);
        FontDrawFit(s, Apxw.FontUi, x + 170, y, rows[i].V, Ink, p.right - x - 190);
    }
    y += 10;
    FontDrawFit(s, Apxw.FontSmall, x, y, "Apex Security works offline: its definitions are part of ApexOS 2003, so installing a newer release brings newer ones.",
                Grey, p.right - x - 20);
    RECT r = Btn(p, 0, 1, 150);
    if (Checking) ShDrawFlatButton(s, r, "Check for Updates", FALSE, FALSE, FALSE);
    else ShDrawButton(s, r, "Check for Updates", w->Hot == EL_BTN, w->Pressed == EL_BTN);
    UNREFERENCED_PARAMETER(b);
}

static ULONG HistVisible(RECT p) { RECT l = ListR(p); return (ULONG)MAX(0, (l.bottom - l.top - 26) / ROW_H); }

static VOID PaintHistory(PSHWINDOW w, PSURFACE s, RECT p)
{
    CHAR b[160], t[48];
    FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 32, "History", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, p.left + 16, p.top + 52, "Scans, threats stopped, and what was done with them, newest first.", Grey);
    RECT l = ListR(p);
    LONG lw = l.right - l.left;
    static const PCSTR cols[] = { "When", "What", "Details" };
    LONG xs[] = { 12, 170, 280 };
    Table(s, l, cols, xs, 3);
    ExAcquireFastMutex(&HistLock);
    ULONG vis = HistVisible(p);
    for (ULONG k = 0; k < vis && (ULONG)HistScroll + k < HistCount; k++) {
        HIST *h = &Hist[HistCount - 1 - (ULONG)HistScroll - k];
        RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)k * ROW_H, lw - 2, ROW_H);
        if (k & 1) GdiFillRect(s, r, RGB(247, 249, 252));
        ShFormatTime(t, sizeof(t), h->When);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[0], r.top + 16, t, Ink, xs[1] - xs[0] - 8);
        ULONG dot = h->Kind == H_BLOCKED ? RGB(210, 40, 40) : h->Kind == H_QUAR || h->Kind == H_REMOVED ? RGB(235, 140, 20) :
                    h->Kind == H_SCAN || h->Kind == H_UPDATE ? RGB(40, 160, 80) : RGB(120, 130, 145);
        ShDrawStatusDot(s, l.left + xs[1], r.top + 5, dot);
        FontDraw(s, Apxw.FontUi, l.left + xs[1] + 16, r.top + 16, HistNames[h->Kind], Ink);
        FontDrawFit(s, Apxw.FontUi, l.left + xs[2], r.top + 16, h->Text, Ink, lw - xs[2] - 8);
    }
    ULONG n = HistCount;
    ExReleaseFastMutex(&HistLock);
    if (!n) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 46, "Nothing yet. Scans and what real-time protection stops will show here.", Grey);
    else if (n > vis) {
        _snprintf(b, sizeof(b), "%u-%u of %u  (scroll for more)", (ULONG)HistScroll + 1, MIN((ULONG)HistScroll + vis, n), n);
        FontDraw(s, Apxw.FontSmall, l.left, l.bottom + 26, b, Grey);
    }
    RECT r = Btn(p, 0, 1, 130);
    if (!n) ShDrawFlatButton(s, r, "Clear History", FALSE, FALSE, FALSE);
    else ShDrawButton(s, r, "Clear History", w->Hot == EL_BTN, w->Pressed == EL_BTN);
}

static VOID ClearHistoryThen(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    ExAcquireFastMutex(&HistLock);
    HistCount = 0;
    HistScroll = 0;
    SaveHistory();
    ExReleaseFastMutex(&HistLock);
    ShInvalidateWindow(&SecurityWindow);
}

static RECT RtRect(RECT p) { return MakeRect(p.left + 16, p.top + 70, p.right - p.left - 32, 52); }
static RECT PuaRect(RECT p) { return MakeRect(p.left + 16, p.top + 130, p.right - p.left - 32, 52); }
static RECT ExList(RECT p) { return (RECT){ p.left + 16, p.top + 222, p.right - 16, p.bottom - 52 }; }

static VOID PaintSettings(PSHWINDOW w, PSURFACE s, RECT p)
{
    FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 32, "Settings", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, p.left + 16, p.top + 52, "Saved in C:\\ApexOS\\security.ini.", Grey);
    RECT r = RtRect(p);
    ShDrawSelection(s, r, FALSE, w->Hot == EL_RT);
    ShDrawCheckbox(s, r.left + 10, r.top + 10, RealTime, w->Hot == EL_RT);
    FontDraw(s, Apxw.FontUiBold, r.left + 36, r.top + 22, "Real-time protection", Ink);
    FontDrawFit(s, Apxw.FontSmall, r.left + 36, r.top + 40, "Check every Windows program before it runs, and files dragged in from your computer. Threats are blocked and quarantined.", Grey, r.right - r.left - 46);
    r = PuaRect(p);
    ShDrawSelection(s, r, FALSE, w->Hot == EL_PUA);
    ShDrawCheckbox(s, r.left + 10, r.top + 10, DetectPua, w->Hot == EL_PUA);
    FontDraw(s, Apxw.FontUiBold, r.left + 36, r.top + 22, "Report potentially unwanted programs", Ink);
    FontDrawFit(s, Apxw.FontSmall, r.left + 36, r.top + 40, "Key generators, cracks and the like. They're reported, and you decide.", Grey, r.right - r.left - 46);
    FontDraw(s, Apxw.FontUiBold, p.left + 16, p.top + 212, "Exclusions: files and folders that are never scanned or blocked", Ink);
    RECT l = ExList(p);
    GdiFillRect(s, l, RGB(255, 255, 255));
    GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
    for (ULONG i = 0; i < ExclCount && (LONG)(i + 1) * ROW_H + 4 < l.bottom - l.top; i++) {
        RECT rr = MakeRect(l.left + 1, l.top + 2 + (LONG)i * ROW_H, l.right - l.left - 2, ROW_H);
        BOOLEAN sel = (LONG)i == Sel;
        if (sel) GdiFillRect(s, rr, ShColors.Accent);
        else if (w->Hot == EL_EXROW + (int)i) GdiFillRect(s, rr, RGB(232, 242, 252));
        CHAR b[300];
        ShUtf16ToUtf8(b, sizeof(b), Excl[i], (ULONG)wcslen(Excl[i]));
        FontDrawFit(s, Apxw.FontUi, rr.left + 10, rr.top + 16, b, sel ? RGB(255, 255, 255) : Ink, rr.right - rr.left - 20);
    }
    if (!ExclCount) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 22, "None.", Grey);
    static const PCSTR btns[] = { "Add Exclusion...", "Remove" };
    for (int i = 0; i < 2; i++) {
        RECT rb = Btn(p, i, 2, 130);
        if (i == 1 && (Sel < 0 || Sel >= (LONG)ExclCount)) ShDrawFlatButton(s, rb, btns[i], FALSE, FALSE, FALSE);
        else ShDrawButton(s, rb, btns[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, (RECT){ c.left, c.top, c.left + NAV_W, c.bottom }, RGB(28, 44, 36));
    if (ShIcons.Security) GdiDrawImageScaled(s, ShIcons.Security, MakeRect(c.left + 14, c.top + 14, 36, 36), 255);
    FontDraw(s, Apxw.FontUiBold, c.left + 56, c.top + 30, "Apex Security", RGB(255, 255, 255));
    FontDraw(s, Apxw.FontSmall, c.left + 56, c.top + 46, "Antivirus", RGB(170, 200, 180));
    for (int i = 0; i < PAGE_COUNT; i++) {
        RECT r = NavRect(c, i);
        BOOLEAN on = (ULONG)i == Page;
        if (on) GdiFillRect(s, r, RGB(46, 120, 76));
        else if (w->Hot == EL_PAGE + i) GdiFillRect(s, r, RGB(40, 64, 52));
        FontDraw(s, on ? Apxw.FontUiBold : Apxw.FontUi, r.left + 14, r.top + 23, PageNames[i], RGB(255, 255, 255));
        if (i == PAGE_THREATS && ActiveThreats()) {
            CHAR n[8];
            _snprintf(n, sizeof(n), "%u", ActiveThreats());
            GdiFillRect(s, MakeRect(r.right - 34, r.top + 9, 24, 18), RGB(210, 50, 40));
            FontDraw(s, Apxw.FontSmall, r.right - 28, r.top + 22, n, RGB(255, 255, 255));
        }
    }
    RECT p = Pane(c);
    GdiFillRect(s, p, RGB(255, 255, 255));
    switch (Page) {
    case PAGE_HOME: PaintHome(w, s, p); break;
    case PAGE_THREATS: PaintThreats(w, s, p); break;
    case PAGE_QUAR: PaintQuar(w, s, p); break;
    case PAGE_UPDATE: PaintUpdate(w, s, p); break;
    case PAGE_HISTORY: PaintHistory(w, s, p); break;
    default: PaintSettings(w, s, p); break;
    }
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < PAGE_COUNT; i++) { RECT r = NavRect(c, i); if (PtInRect(&r, x, y)) return EL_PAGE + i; }
    RECT p = Pane(c);
    int nb = Page == PAGE_HOME ? 4 : Page == PAGE_THREATS ? 4 : Page == PAGE_QUAR ? 3 : Page == PAGE_SETTINGS ? 2 : 1;
    LONG bw = Page == PAGE_HOME ? 126 : Page == PAGE_SETTINGS ? 130 : Page == PAGE_UPDATE ? 150 : Page == PAGE_HISTORY ? 130 : 120;
    for (int i = 0; i < nb; i++) { RECT r = Btn(p, i, nb, bw); if (PtInRect(&r, x, y)) return EL_BTN + i; }
    if (Page == PAGE_THREATS || Page == PAGE_QUAR) {
        RECT l = ListR(p);
        ULONG n = Page == PAGE_THREATS ? FoundCount : QuarCount;
        for (ULONG i = 0; i < n; i++) { RECT r = MakeRect(l.left + 1, l.top + 25 + (LONG)i * ROW_H, l.right - l.left - 2, ROW_H); if (PtInRect(&r, x, y)) return EL_ROW + (int)i; }
    }
    if (Page == PAGE_SETTINGS) {
        RECT r = RtRect(p);
        if (PtInRect(&r, x, y)) return EL_RT;
        r = PuaRect(p);
        if (PtInRect(&r, x, y)) return EL_PUA;
        RECT l = ExList(p);
        for (ULONG i = 0; i < ExclCount; i++) { RECT rr = MakeRect(l.left + 1, l.top + 2 + (LONG)i * ROW_H, l.right - l.left - 2, ROW_H); if (PtInRect(&rr, x, y)) return EL_EXROW + (int)i; }
    }
    return 0;
}

static VOID CustomThen(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    ShUtf8ToUtf16(CustomPath, 260, Text, (ULONG)strlen(Text));
    ULONG n = (ULONG)wcslen(CustomPath);
    while (n > 3 && CustomPath[n - 1] == L'\\') CustomPath[--n] = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, CustomPath, FILE_DIRECTORY_FILE))) {
        static const PCSTR ok[] = { "OK" };
        ShMessageBox(&SecurityWindow, "Custom Scan", "That folder wasn't found.", MB_ICON_WARNING, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    ZwClose(h);
    StartScan(2);
    ShInvalidateWindow(&SecurityWindow);
}

static VOID ExclThen(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0] || ExclCount >= MAX_EXCL) return;
    ShUtf8ToUtf16(Excl[ExclCount++], 260, Text, (ULONG)strlen(Text));
    DbgPrint("ApexSecurity: exclusion added: %s\n", Text);
    SaveSettings();
    ShInvalidateWindow(&SecurityWindow);
}

static VOID FoundAction(ULONG i, int Action)
{
    FOUND *f = &Found[i];
    if (f->Status) return;
    CHAR leaf[80];
    LeafUtf8(f->Path, leaf, sizeof(leaf));
    if (Action == 0) { if (NT_SUCCESS(Quarantine(f->Path, f->Threat))) f->Status = 1; }
    else if (Action == 1) {
        if (NT_SUCCESS(ZwDeleteFile(f->Path))) {
            f->Status = 2;
            DbgPrint("ApexSecurity: %s removed: %S deleted\n", f->Threat, f->Path);
            History(H_REMOVED, "%s (%s), deleted", f->Threat, leaf);
        }
    } else {
        History(H_ALLOWED, "%s (%s), allowed by you and excluded from scans", f->Threat, leaf);
        if (ExclCount < MAX_EXCL) wcscpy(Excl[ExclCount++], f->Path);
        f->Status = 3;
        DbgPrint("ApexSecurity: %S allowed by the user (%s)\n", f->Path, f->Threat);
        SaveSettings();
    }
}

static VOID DeleteAllThen(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    while (QuarCount) DeleteQuarantined(0);
    Sel = -1;
    ShInvalidateWindow(&SecurityWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_PAGE && id < EL_PAGE + PAGE_COUNT) { Page = (ULONG)(id - EL_PAGE); Sel = -1; if (Page == PAGE_QUAR) LoadQuarantine(); }
    else if (id >= EL_ROW && id < EL_ROW + 64) Sel = id - EL_ROW;
    else if (id >= EL_EXROW && id < EL_EXROW + MAX_EXCL) Sel = id - EL_EXROW;
    else if (id == EL_RT) {
        RealTime = !RealTime;
        DbgPrint("ApexSecurity: real-time protection turned %s\n", RealTime ? "on" : "off");
        History(H_SETTING, "Real-time protection turned %s", RealTime ? "on" : "off");
        SaveSettings();
    }
    else if (id == EL_PUA) { DetectPua = !DetectPua; History(H_SETTING, "Reporting potentially unwanted programs turned %s", DetectPua ? "on" : "off"); SaveSettings(); }
    else if (id >= EL_BTN && id < EL_BTN + 8) {
        int b = id - EL_BTN;
        switch (Page) {
        case PAGE_UPDATE:
            if (!Checking) { Checking = TRUE; CheckStart = ShTicks(); }
            break;
        case PAGE_HISTORY:
            if (HistCount) {
                static const PCSTR yn[] = { "Clear", "Cancel" };
                ShMessageBox(w, "History", "Clear Apex Security's history?", MB_ICON_QUESTION, yn, 2, 1, 1, ClearHistoryThen, NULL);
            }
            break;
        case PAGE_HOME:
            if (b == 3) StopScan = TRUE;
            else if (b == 2 && !Scanning) ShInputBox(w, "Custom Scan", "The folder to scan (for example E:\\ or C:\\Users):", "C:\\", "Scan", NULL, FALSE, CustomThen, NULL);
            else StartScan((ULONG)b);
            break;
        case PAGE_THREATS:
            if (b == 3) { for (ULONG i = 0; i < FoundCount; i++) FoundAction(i, 0); }
            else if (Sel >= 0 && Sel < (LONG)FoundCount) FoundAction((ULONG)Sel, b);
            break;
        case PAGE_QUAR:
            if (b == 2) {
                static const PCSTR yn[] = { "Delete All", "Cancel" };
                ShMessageBox(w, "Quarantine", "Delete everything in quarantine for good?", MB_ICON_QUESTION, yn, 2, 1, 1, DeleteAllThen, NULL);
            } else if (Sel >= 0 && Sel < (LONG)QuarCount) {
                if (b == 0 && !NT_SUCCESS(Restore((ULONG)Sel))) {
                    static const PCSTR ok[] = { "OK" };
                    ShMessageBox(w, "Quarantine", "It couldn't be put back where it was.", MB_ICON_ERROR, ok, 1, 0, 0, NULL, NULL);
                } else if (b == 1) DeleteQuarantined((ULONG)Sel);
                Sel = -1;
            }
            break;
        default:
            if (b == 0) ShInputBox(w, "Add Exclusion", "A file or folder that Apex Security should leave alone:", "C:\\", "Add", NULL, FALSE, ExclThen, NULL);
            else if (Sel >= 0 && Sel < (LONG)ExclCount) {
                memmove(&Excl[Sel], &Excl[Sel + 1], (ExclCount - (ULONG)Sel - 1) * sizeof(Excl[0]));
                ExclCount--;
                Sel = -1;
                SaveSettings();
            }
        }
    }
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    if (ScanDone) {
        ScanDone = FALSE;
        CHAR m[160];
        ULONG t = ActiveThreats();
        if (t) _snprintf(m, sizeof(m), "The scan found %u threat%s. Open Apex Security to deal with %s.", t, t == 1 ? "" : "s", t == 1 ? "it" : "them");
        else _snprintf(m, sizeof(m), "No threats were found in %u files.", ScanFiles);
        ShNotify("Apex Security", m);
        ShInvalidateWindow(w);
    }
    if (Checking && ShTicks() - CheckStart > 1800) {
        Checking = FALSE;
        Checked = TRUE;
        KeQuerySystemTime(&LastCheck);
        SaveSettings();
        History(H_UPDATE, "Checked for updates: definitions %s are the newest for this release", SecDefsVersion());
        DbgPrint("ApexSecurity: update check: definitions %s are current\n", SecDefsVersion());
    }
    if (Dirty || ((Scanning || Checking) && ShTicks() - last > 120)) { Dirty = FALSE; last = ShTicks(); ShInvalidateWindow(w); }
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    if (Page != PAGE_HISTORY) return;
    LONG vis = (LONG)HistVisible(Pane(ShClientRect(w)));
    HistScroll = CLAMP(HistScroll - Delta / 40, 0, MAX(0, (LONG)HistCount - vis));
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); LoadQuarantine(); }

VOID SecurityInitialize(VOID)
{
    ExInitializeFastMutex(&SecLock);
    ExInitializeFastMutex(&HistLock);
    LoadHistory();
    LoadDefinitions();
    LoadSettings();
    LoadQuarantine();
    SecReady = TRUE;
    W32ScanHook = RealTimeHook;
    DbgPrint("ApexSecurity: definitions %s loaded (%u signatures), real-time protection %s\n", SecDefsVersion(), DEF_COUNT, RealTime ? "on" : "off");
    SHWINDOW *w = &SecurityWindow;
    w->Title = "Apex Security";
    w->Icon = ShIcons.Security16;
    w->Rect = MakeRect(150, 60, 820 + 2 * FRAME, 540 + TITLE_H + FRAME);
    w->MinW = 760;
    w->MinH = 520;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Tick = Tick;
    w->Wheel = Wheel;
    w->Opened = Opened;
}
