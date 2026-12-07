/*
 * print.c - printing (Milestone 38): the printers and the print spooler.
 *
 * Printers:
 *   Apex PDF Printer   always there: what's printed becomes a PDF in your Documents folder
 *                      (each page a picture of the page, as "Print to PDF" makes them)
 *   network printers   added in Devices and Printers by address (ipp://printer.local/ipp/print, or
 *                      just the printer's name or IP address). Jobs go to them with IPP (the
 *                      Internet Printing Protocol every network printer of the last fifteen years
 *                      speaks, over HTTP on port 631): as PDF when the printer takes it, otherwise
 *                      as PWG Raster (IPP Everywhere), at the printer's own resolution.
 *
 * Pages come from programs as pictures (PrnAddPage: 32-bit pixels, normally 96 dots per inch on a
 * Letter page, 816 x 1056): Windows programs through GDI (CreateDC/StartDoc, w32/gdidraw.c), ApexOS's
 * own through ShPrintPages. A job is turned into a file and sent by the spooler thread, so the
 * program carries on; the notification area says when it's done. C:\ApexOS\PRINTERS.INI keeps the list.
 */
#include "shell.h"
#include "http.h"

#define PRN_MAX 8
typedef struct { CHAR Name[64], Uri[200]; } PRINTER;
static PRINTER Printers[PRN_MAX];
static ULONG PrinterCount, DefaultPrinter;
static BOOLEAN Loaded;
static FAST_MUTEX PrnLock;

typedef struct _PRN_PAGE { struct _PRN_PAGE *Next; ULONG Width, Height, Dpi; PUCHAR Rgb; } PRN_PAGE;
typedef struct _PRN_JOB {
    struct _PRN_JOB *Next;
    ULONG Id, Printer, Pages;
    CHAR Title[96], Status[64];
    WCHAR Output[260];
    PRN_PAGE *First, *Last;
    BOOLEAN Done;
} PRN_JOB;
static PRN_JOB *Queue;                     /* finished jobs, waiting for the spooler */
static PRN_JOB *Current;
static KEVENT QueueEvent;
static CHAR LastStatus[96];

/* ------------------------------------------------------------ the list */
static VOID Save(VOID)
{
    CHAR b[2048];
    ULONG n = 0;
    for (ULONG i = 1; i < PrinterCount; i++)
        n += (ULONG)_snprintf(b + n, sizeof(b) - n, "Printer=%s|%s\r\n", Printers[i].Name, Printers[i].Uri);
    n += (ULONG)_snprintf(b + n, sizeof(b) - n, "Default=%s\r\n", Printers[DefaultPrinter].Name);
    IoWriteWholeFile(L"C:\\ApexOS\\PRINTERS.INI", b, n);
}

static VOID Load(VOID)
{
    if (Loaded) return;
    Loaded = TRUE;
    ExInitializeFastMutex(&PrnLock);
    KeInitializeEvent(&QueueEvent, SynchronizationEvent, FALSE);
    strcpy(Printers[0].Name, "Apex PDF Printer");
    strcpy(Printers[0].Uri, "pdf:");
    PrinterCount = 1;
    PCHAR d;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\PRINTERS.INI", (PVOID *)&d, &size))) return;
    CHAR def[64] = "";
    for (ULONG i = 0; i < size;) {
        CHAR line[300];
        ULONG n = 0;
        while (i < size && d[i] != '\r' && d[i] != '\n') { if (n + 1 < sizeof(line)) line[n++] = d[i]; i++; }
        while (i < size && (d[i] == '\r' || d[i] == '\n')) i++;
        line[n] = 0;
        if (!_strnicmp(line, "Printer=", 8) && PrinterCount < PRN_MAX) {
            PCHAR bar = strchr(line + 8, '|');
            if (!bar) continue;
            *bar = 0;
            strncpy(Printers[PrinterCount].Name, line + 8, 63);
            strncpy(Printers[PrinterCount].Uri, bar + 1, 199);
            PrinterCount++;
        } else if (!_strnicmp(line, "Default=", 8)) strncpy(def, line + 8, 63);
    }
    ExFreePool(d);
    for (ULONG i = 0; i < PrinterCount; i++) if (!_stricmp(Printers[i].Name, def)) DefaultPrinter = i;
}

ULONG PrnCount(VOID) { Load(); return PrinterCount; }
ULONG PrnDefault(VOID) { Load(); return DefaultPrinter; }

BOOLEAN PrnGetInfo(ULONG Index, PPRN_INFO Info)
{
    Load();
    if (Index >= PrinterCount) return FALSE;
    memset(Info, 0, sizeof(*Info));
    strcpy(Info->Name, Printers[Index].Name);
    strcpy(Info->Uri, Printers[Index].Uri);
    Info->Pdf = Index == 0;
    Info->Default = Index == DefaultPrinter;
    ExAcquireFastMutex(&PrnLock);
    for (PRN_JOB *j = Queue; j; j = j->Next) if (j->Printer == Index) Info->Jobs++;
    if (Current && Current->Printer == Index) { Info->Jobs++; strcpy(Info->Status, Current->Status); }
    ExReleaseFastMutex(&PrnLock);
    if (!Info->Status[0]) strcpy(Info->Status, Info->Jobs ? "Waiting" : "Ready");
    return TRUE;
}

LONG PrnFind(PCSTR Name)
{
    Load();
    for (ULONG i = 0; Name && i < PrinterCount; i++) if (!_stricmp(Printers[i].Name, Name)) return (LONG)i;
    return -1;
}

VOID PrnSetDefault(ULONG Index) { Load(); if (Index < PrinterCount) { DefaultPrinter = Index; Save(); } }

/* "ipp://host/path", "http://host:631/...", or a bare name/address (then /ipp/print on 631) */
static VOID NormalizeUri(PCSTR In, PCHAR Out, ULONG Size)
{
    while (*In == ' ') In++;
    if (!_strnicmp(In, "ipp://", 6) || !_strnicmp(In, "ipps://", 7) || !_strnicmp(In, "http://", 7) || !_strnicmp(In, "https://", 8))
        strncpy(Out, In, Size - 1);
    else _snprintf(Out, Size, "ipp://%s/ipp/print", In);
    Out[Size - 1] = 0;
    for (ULONG n = (ULONG)strlen(Out); n && Out[n - 1] == ' '; n--) Out[n - 1] = 0;
}

LONG PrnAdd(PCSTR Name, PCSTR Address)
{
    Load();
    if (PrinterCount >= PRN_MAX || !Address || !*Address) return -1;
    PRINTER *p = &Printers[PrinterCount];
    NormalizeUri(Address, p->Uri, sizeof(p->Uri));
    if (Name && *Name) strncpy(p->Name, Name, 63);
    else {
        HTTP_URL u;
        CHAR host[128] = "Network printer";
        CHAR http[220];
        _snprintf(http, sizeof(http), "http%s", strchr(p->Uri, ':'));
        if (HttpParseUrl(http, &u)) strcpy(host, u.Host);
        _snprintf(p->Name, sizeof(p->Name), "Printer on %s", host);
    }
    if (PrnFind(p->Name) >= 0) { ULONG n = (ULONG)strlen(p->Name); _snprintf(p->Name + MIN(n, 58u), 6, " (%u)", PrinterCount); }
    PrinterCount++;
    Save();
    return (LONG)PrinterCount - 1;
}

BOOLEAN PrnRemove(ULONG Index)
{
    Load();
    if (!Index || Index >= PrinterCount) return FALSE;            /* the PDF printer stays */
    memmove(&Printers[Index], &Printers[Index + 1], (PrinterCount - Index - 1) * sizeof(PRINTER));
    PrinterCount--;
    if (DefaultPrinter == Index) DefaultPrinter = 0;
    else if (DefaultPrinter > Index) DefaultPrinter--;
    Save();
    return TRUE;
}

VOID PrnLastStatus(PCHAR Out, ULONG Size) { strncpy(Out, LastStatus, Size - 1); Out[Size - 1] = 0; }

/* ------------------------------------------------------------ jobs */
static VOID FreeJob(PRN_JOB *j)
{
    while (j->First) { PRN_PAGE *p = j->First; j->First = p->Next; if (p->Rgb) ExFreePool(p->Rgb); ExFreePool(p); }
    ExFreePool(j);
}

/* jobs being made, by number (a number, not a pointer, so 32-bit Windows programs can hold one) */
#define OPEN_JOBS 16
static PRN_JOB *Open[OPEN_JOBS];
static ULONG OpenSerial;

static PRN_JOB *JobOf(ULONG Job)
{
    ULONG i = Job & 15;
    return Job && Open[i] && Open[i]->Id == Job ? Open[i] : NULL;
}

ULONG PrnStartJob(ULONG Printer, PCSTR Title, PCWSTR Output)
{
    Load();
    PRN_JOB *j = ExAllocatePoolZero(NonPagedPool, sizeof(PRN_JOB), 'JnrP');
    if (!j) return 0;
    j->Printer = Printer < PrinterCount ? Printer : DefaultPrinter;
    strncpy(j->Title, Title && *Title ? Title : "Document", sizeof(j->Title) - 1);
    if (Output) wcsncpy(j->Output, Output, 259);
    ExAcquireFastMutex(&PrnLock);
    ULONG id = 0;
    for (ULONG i = 0; i < OPEN_JOBS; i++)
        if (!Open[i]) { id = (++OpenSerial << 4) | i; j->Id = id; Open[i] = j; break; }
    ExReleaseFastMutex(&PrnLock);
    if (!id) ExFreePool(j);
    return id;
}

/* a page as 32-bit pixels (0x00RRGGBB), Stride in pixels (negative: Pixels is the top row of a
   bottom-up picture); kept as RGB until the job is sent */
BOOLEAN PrnAddPage(ULONG Job, const ULONG *Pixels, ULONG Width, ULONG Height, LONG Stride, ULONG Dpi)
{
    PRN_JOB *j = JobOf(Job);
    if (!j || !Pixels || !Width || !Height || Width > 10000 || Height > 14000) return FALSE;
    PRN_PAGE *p = ExAllocatePoolZero(NonPagedPool, sizeof(PRN_PAGE), 'PnrP');
    PUCHAR rgb = ExAllocatePoolWithTag(NonPagedPool, Width * Height * 3, 'PnrP');
    if (!p || !rgb) { if (p) ExFreePool(p); if (rgb) ExFreePool(rgb); return FALSE; }
    for (ULONG y = 0; y < Height; y++) {
        const ULONG *s = Pixels + (LONG_PTR)y * Stride;      /* negative: bottom-up */
        PUCHAR o = rgb + (SIZE_T)y * Width * 3;
        for (ULONG x = 0; x < Width; x++) { ULONG c = s[x]; o[0] = (UCHAR)(c >> 16); o[1] = (UCHAR)(c >> 8); o[2] = (UCHAR)c; o += 3; }
    }
    p->Width = Width; p->Height = Height; p->Dpi = Dpi ? Dpi : 96; p->Rgb = rgb;
    if (j->Last) j->Last->Next = p; else j->First = p;
    j->Last = p;
    j->Pages++;
    return TRUE;
}

static VOID StartSpooler(VOID);

/* hand it to the spooler (or throw it away) */
VOID PrnEndJob(ULONG Job, BOOLEAN Cancel)
{
    ExAcquireFastMutex(&PrnLock);
    PRN_JOB *j = JobOf(Job);
    if (j) Open[Job & 15] = NULL;
    ExReleaseFastMutex(&PrnLock);
    if (!j) return;
    if (Cancel || !j->Pages) { FreeJob(j); return; }
    StartSpooler();
    ExAcquireFastMutex(&PrnLock);
    PRN_JOB **pp = &Queue;
    while (*pp) pp = &(*pp)->Next;
    *pp = j;
    ExReleaseFastMutex(&PrnLock);
    KeSetEvent(&QueueEvent, 0, FALSE);
}

/* ------------------------------------------------------------ PDF */
typedef struct { PUCHAR Data; ULONG Len, Cap; BOOLEAN Failed; } BUF;
static VOID Put(BUF *b, const VOID *p, ULONG n)
{
    if (b->Failed) return;
    if (b->Len + n > b->Cap) {
        ULONG cap = MAX(b->Cap * 2, b->Len + n + 65536);
        PUCHAR d = ExAllocatePoolWithTag(NonPagedPool, cap, 'BnrP');
        if (!d) { b->Failed = TRUE; return; }
        if (b->Data) { memcpy(d, b->Data, b->Len); ExFreePool(b->Data); }
        b->Data = d;
        b->Cap = cap;
    }
    memcpy(b->Data + b->Len, p, n);
    b->Len += n;
}
static VOID PutF(BUF *b, PCSTR Fmt, ...)
{
    CHAR t[512];
    va_list ap;
    va_start(ap, Fmt);
    int n = _vsnprintf(t, sizeof(t), Fmt, ap);
    va_end(ap);
    if (n > 0) Put(b, t, (ULONG)n);
}

/* zlib around raw DEFLATE: what PDF's FlateDecode reads */
static PUCHAR Zlib(const UCHAR *Data, ULONG Len, PULONG Out)
{
    ULONG n = 0;
    PUCHAR raw = ApxDeflate(Data, Len, 6, &n);
    if (!raw) return NULL;
    PUCHAR z = ExAllocatePoolWithTag(NonPagedPool, n + 6, 'ZnrP');
    if (z) {
        ULONG a = 1, b = 0;
        for (ULONG i = 0; i < Len; i++) { a = (a + Data[i]) % 65521; b = (b + a) % 65521; }
        z[0] = 0x78; z[1] = 0x9C;
        memcpy(z + 2, raw, n);
        ULONG adler = (b << 16) | a;
        z[n + 2] = (UCHAR)(adler >> 24); z[n + 3] = (UCHAR)(adler >> 16); z[n + 4] = (UCHAR)(adler >> 8); z[n + 5] = (UCHAR)adler;
        *Out = n + 6;
    }
    ExFreePool(raw);
    return z;
}

static BOOLEAN MakePdf(PRN_JOB *j, BUF *b)
{
    ULONG off[3 + 3 * 64 + 2], obj = 0;
    ULONG pages = MIN(j->Pages, 64u);
    PutF(b, "%%PDF-1.4\n%%\xE2\xE3\xCF\xD3\n");
    /* 1: catalog, 2: pages, 3: info; then each page: page, contents, image */
    off[++obj] = b->Len; PutF(b, "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");
    off[++obj] = b->Len; PutF(b, "2 0 obj\n<< /Type /Pages /Count %u /Kids [", pages);
    for (ULONG i = 0; i < pages; i++) PutF(b, " %u 0 R", 4 + i * 3);
    PutF(b, " ] >>\nendobj\n");
    off[++obj] = b->Len;
    CHAR title[96];
    ULONG k = 0;
    for (PCSTR t = j->Title; *t && k + 2 < sizeof(title); t++) { if (*t == '(' || *t == ')' || *t == '\\') title[k++] = '\\'; title[k++] = *t; }
    title[k] = 0;
    PutF(b, "3 0 obj\n<< /Title (%s) /Producer (ApexOS 2003 Apex PDF Printer) /Creator (ApexOS 2003) >>\nendobj\n", title);
    PRN_PAGE *p = j->First;
    for (ULONG i = 0; i < pages && p; i++, p = p->Next) {
        ULONG wpt = p->Width * 72 / p->Dpi, hpt = p->Height * 72 / p->Dpi;
        ULONG po = 4 + i * 3;
        off[++obj] = b->Len;
        PutF(b, "%u 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %u %u] /Resources << /XObject << /Im0 %u 0 R >> >> /Contents %u 0 R >>\nendobj\n",
             po, wpt, hpt, po + 2, po + 1);
        CHAR content[96];
        int cn = _snprintf(content, sizeof(content), "q %u 0 0 %u 0 0 cm /Im0 Do Q\n", wpt, hpt);
        off[++obj] = b->Len;
        PutF(b, "%u 0 obj\n<< /Length %d >>\nstream\n%s\nendstream\nendobj\n", po + 1, cn, content);
        ULONG zn = 0;
        PUCHAR z = Zlib(p->Rgb, p->Width * p->Height * 3, &zn);
        if (!z) return FALSE;
        off[++obj] = b->Len;
        PutF(b, "%u 0 obj\n<< /Type /XObject /Subtype /Image /Width %u /Height %u /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /FlateDecode /Length %u >>\nstream\n",
             po + 2, p->Width, p->Height, zn);
        Put(b, z, zn);
        ExFreePool(z);
        PutF(b, "\nendstream\nendobj\n");
    }
    ULONG xref = b->Len;
    PutF(b, "xref\n0 %u\n0000000000 65535 f \n", obj + 1);
    for (ULONG i = 1; i <= obj; i++) PutF(b, "%010u 00000 n \n", off[i]);
    PutF(b, "trailer\n<< /Size %u /Root 1 0 R /Info 3 0 R >>\nstartxref\n%u\n%%%%EOF\n", obj + 1, xref);
    return !b->Failed;
}

/* ------------------------------------------------------------ PWG Raster (IPP Everywhere) */
static VOID Be32(PUCHAR p, ULONG v) { p[0] = (UCHAR)(v >> 24); p[1] = (UCHAR)(v >> 16); p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v; }

/* each page scaled to the printer's resolution; lines in PWG's run-length form (repeated lines
   once, with a count) */
static BOOLEAN MakePwg(PRN_JOB *j, ULONG Dpi, BUF *b)
{
    Put(b, "RaS2", 4);
    ULONG pageNo = 0;
    for (PRN_PAGE *p = j->First; p && !b->Failed; p = p->Next, pageNo++) {
        ULONG W = (ULONG)((ULONGLONG)p->Width * Dpi / p->Dpi), H = (ULONG)((ULONGLONG)p->Height * Dpi / p->Dpi);
        UCHAR h[1796];
        memset(h, 0, sizeof(h));
        strcpy((PCHAR)h, "PwgRaster");
        Be32(h + 276, Dpi); Be32(h + 280, Dpi);                       /* HWResolution */
        Be32(h + 340, 1);                                             /* NumCopies */
        Be32(h + 352, p->Width * 72 / p->Dpi); Be32(h + 356, p->Height * 72 / p->Dpi);   /* PageSize, points */
        Be32(h + 372, W); Be32(h + 376, H);                           /* Width, Height */
        Be32(h + 384, 8); Be32(h + 388, 24); Be32(h + 392, W * 3);    /* bits per color, per pixel, bytes per line */
        Be32(h + 400, 19);                                            /* sRGB */
        Be32(h + 420, 3);                                             /* NumColors */
        Be32(h + 452, j->Pages);                                      /* TotalPageCount */
        Be32(h + 452 + 4, 1); Be32(h + 452 + 8, 1);                   /* Cross/FeedTransform */
        Be32(h + 452 + 32, 4);                                        /* PrintQuality: normal */
        BOOLEAN letter = p->Width * 100 / p->Dpi == 850;
        strcpy((PCHAR)h + 1732, letter ? "na_letter_8.5x11in" : "iso_a4_210x297mm");
        Put(b, h, sizeof(h));
        PUCHAR line = ExAllocatePoolWithTag(NonPagedPool, W * 3, 'LnrP'), prev = ExAllocatePoolWithTag(NonPagedPool, W * 3, 'LnrP');
        PUCHAR enc = ExAllocatePoolWithTag(NonPagedPool, W * 4 + 16, 'LnrP');
        if (!line || !prev || !enc) { b->Failed = TRUE; }
        ULONG y = 0;
        while (!b->Failed && y < H) {
            /* this output line, and how many after it are the same */
            ULONG sy = (ULONG)((ULONGLONG)y * p->Height / H);
            const UCHAR *src = p->Rgb + (SIZE_T)sy * p->Width * 3;
            for (ULONG x = 0; x < W; x++) { ULONG sx = (ULONG)((ULONGLONG)x * p->Width / W); memcpy(line + x * 3, src + sx * 3, 3); }
            ULONG rep = 1;
            while (y + rep < H && rep < 256 && (ULONG)((ULONGLONG)(y + rep) * p->Height / H) == sy) rep++;
            ULONG n = 0;
            enc[n++] = (UCHAR)(rep - 1);
            for (ULONG x = 0; x < W;) {
                ULONG run = 1;
                while (x + run < W && run < 128 && !memcmp(line + x * 3, line + (x + run) * 3, 3)) run++;
                if (run > 1) { enc[n++] = (UCHAR)(run - 1); memcpy(enc + n, line + x * 3, 3); n += 3; x += run; continue; }
                ULONG lit = 1;              /* pixels that don't repeat */
                while (x + lit < W && lit < 128 && (x + lit + 1 >= W || memcmp(line + (x + lit) * 3, line + (x + lit + 1) * 3, 3))) lit++;
                enc[n++] = (UCHAR)(257 - lit);
                memcpy(enc + n, line + x * 3, lit * 3); n += lit * 3;
                x += lit;
            }
            Put(b, enc, n);
            y += rep;
        }
        if (line) ExFreePool(line);
        if (prev) ExFreePool(prev);
        if (enc) ExFreePool(enc);
    }
    return !b->Failed;
}

/* ------------------------------------------------------------ IPP */
static VOID IppAttr(BUF *b, UCHAR Tag, PCSTR Name, const VOID *Value, ULONG Len)
{
    UCHAR t[3] = { Tag, (UCHAR)(strlen(Name) >> 8), (UCHAR)strlen(Name) };
    Put(b, t, 3);
    Put(b, Name, (ULONG)strlen(Name));
    UCHAR l[2] = { (UCHAR)(Len >> 8), (UCHAR)Len };
    Put(b, l, 2);
    Put(b, Value, Len);
}
static VOID IppStr(BUF *b, UCHAR Tag, PCSTR Name, PCSTR Value) { IppAttr(b, Tag, Name, Value, (ULONG)strlen(Value)); }

static VOID IppStart(BUF *b, USHORT Op, PCSTR Uri)
{
    UCHAR h[9] = { 2, 0, (UCHAR)(Op >> 8), (UCHAR)Op, 0, 0, 0, 1, 0x01 };
    Put(b, h, 9);
    IppStr(b, 0x47, "attributes-charset", "utf-8");
    IppStr(b, 0x48, "attributes-natural-language", "en");
    IppStr(b, 0x45, "printer-uri", Uri);
}

/* the printer's http:// address (port 631 when it doesn't say) */
static VOID HttpOf(PCSTR Uri, PCHAR Out, ULONG Size)
{
    BOOLEAN secure = !_strnicmp(Uri, "ipps://", 7) || !_strnicmp(Uri, "https://", 8);
    PCSTR rest = strstr(Uri, "://");
    rest = rest ? rest + 3 : Uri;
    PCSTR slash = strchr(rest, '/');
    ULONG hostLen = slash ? (ULONG)(slash - rest) : (ULONG)strlen(rest);
    CHAR host[160];
    _snprintf(host, sizeof(host), "%.*s", (int)hostLen, rest);
    BOOLEAN hasPort = strchr(host, ':') != NULL;
    _snprintf(Out, Size, "%s://%s%s%s", secure ? "https" : "http", host, hasPort || !_strnicmp(Uri, "http", 4) ? "" : ":631", slash ? slash : "/");
}

/* what the printer takes: PDF? PWG Raster, and at which resolution? */
static VOID IppAsk(PCSTR Uri, PCSTR Http, BOOLEAN *Pdf, BOOLEAN *Pwg, PULONG Dpi)
{
    *Pdf = FALSE; *Pwg = FALSE; *Dpi = 0;
    BUF b = { 0 };
    IppStart(&b, 0x000B, Uri);                                        /* Get-Printer-Attributes */
    UCHAR end = 0x03;
    Put(&b, &end, 1);
    if (b.Failed) return;
    HTTP_RESPONSE r;
    memset(&r, 0, sizeof(r));
    if (NT_SUCCESS(HttpRequest(Http, "POST", "application/ipp", b.Data, b.Len, &r, NULL)) && r.Status == 200 && r.BodyLen > 8) {
        PUCHAR d = r.Body;
        CHAR name[64] = "";
        for (ULONG o = 8; o + 3 <= r.BodyLen;) {
            UCHAR tag = d[o++];
            if (tag < 0x10) continue;                                 /* a group */
            ULONG nl = (d[o] << 8) | d[o + 1]; o += 2;
            if (o + nl + 2 > r.BodyLen) break;
            if (nl) { _snprintf(name, sizeof(name), "%.*s", (int)MIN(nl, 63u), d + o); }
            o += nl;
            ULONG vl = (d[o] << 8) | d[o + 1]; o += 2;
            if (o + vl > r.BodyLen) break;
            if (!strcmp(name, "document-format-supported")) {
                if (vl == 15 && !memcmp(d + o, "application/pdf", 15)) *Pdf = TRUE;
                if (vl == 16 && !memcmp(d + o, "image/pwg-raster", 16)) *Pwg = TRUE;
            } else if (!strcmp(name, "pwg-raster-document-resolution-supported") && tag == 0x32 && vl == 9) {
                ULONG x = ((ULONG)d[o] << 24) | (d[o + 1] << 16) | (d[o + 2] << 8) | d[o + 3];
                if (d[o + 8] == 4) x = x * 254 / 100;                 /* dots per cm */
                if (!*Dpi || (x >= 300 && (*Dpi < 300 || x < *Dpi))) *Dpi = x;   /* 300 if it's there, else the closest above */
            }
            o += vl;
        }
    }
    HttpFree(&r);
    if (b.Data) ExFreePool(b.Data);
    if (!*Dpi) *Dpi = 300;
}

static BOOLEAN SendIpp(PRN_JOB *j, PCSTR Uri, PCHAR Why, ULONG WhySize)
{
    CHAR http[260];
    HttpOf(Uri, http, sizeof(http));
    BOOLEAN pdf, pwg;
    ULONG dpi;
    strcpy(j->Status, "Connecting");
    IppAsk(Uri, http, &pdf, &pwg, &dpi);
    BUF doc = { 0 };
    PCSTR format = pdf || !pwg ? "application/pdf" : "image/pwg-raster";
    strcpy(j->Status, "Preparing");
    BOOLEAN ok = pdf || !pwg ? MakePdf(j, &doc) : MakePwg(j, dpi, &doc);
    if (!ok) { _snprintf(Why, WhySize, "There wasn't enough memory for the job."); if (doc.Data) ExFreePool(doc.Data); return FALSE; }
    BUF b = { 0 };
    IppStart(&b, 0x0002, Uri);                                        /* Print-Job */
    IppStr(&b, 0x42, "requesting-user-name", ShUserName[0] ? ShUserName : "ApexOS 2003");
    IppStr(&b, 0x42, "job-name", j->Title);
    IppStr(&b, 0x49, "document-format", format);
    UCHAR end = 0x03;
    Put(&b, &end, 1);
    Put(&b, doc.Data, doc.Len);
    ExFreePool(doc.Data);
    if (b.Failed) { _snprintf(Why, WhySize, "There wasn't enough memory for the job."); if (b.Data) ExFreePool(b.Data); return FALSE; }
    strcpy(j->Status, "Printing");
    HTTP_RESPONSE r;
    memset(&r, 0, sizeof(r));
    NTSTATUS st = HttpRequest(http, "POST", "application/ipp", b.Data, b.Len, &r, NULL);
    ExFreePool(b.Data);
    ok = NT_SUCCESS(st) && r.Status == 200 && r.BodyLen >= 4 && r.Body[2] == 0 && r.Body[3] < 0x80 && (r.Body[2] << 8 | r.Body[3]) < 0x0400;
    if (!ok) {
        if (!r.Status) _snprintf(Why, WhySize, "The printer didn't answer at %s.", http);
        else if (r.Status != 200) _snprintf(Why, WhySize, "The printer said HTTP %u.", r.Status);
        else _snprintf(Why, WhySize, "The printer turned the job down (IPP status %02x%02x).", r.BodyLen >= 4 ? r.Body[2] : 0, r.BodyLen >= 4 ? r.Body[3] : 0);
    }
    DbgPrint("Print: \"%s\" to %s as %s (%u pages%s): %s\n", j->Title, Uri, format, j->Pages, pdf || !pwg ? "" : ", PWG", ok ? "sent" : Why);
    HttpFree(&r);
    return ok;
}

/* ------------------------------------------------------------ the spooler */
static VOID PdfName(PRN_JOB *j, PWCHAR Out, ULONG Chars)
{
    if (j->Output[0]) { wcsncpy(Out, j->Output, Chars - 1); Out[Chars - 1] = 0; return; }
    WCHAR dir[200];
    if (!ShGetUserFolder(L"Documents", dir, ARRAYSIZE(dir), TRUE)) wcscpy(dir, L"C:\\ApexOS\\Temp");
    WCHAR base[100];
    ULONG n = 0;
    for (PCSTR t = j->Title; *t && n < 80; t++) base[n++] = strchr("\\/:*?\"<>|", *t) ? '_' : (UCHAR)*t;
    base[n] = 0;
    for (ULONG k = n; k > 0; k--) if (base[k - 1] == '.') { if (n - k <= 4) base[k - 1] = 0; break; }   /* "Letter.txt" -> "Letter" */
    for (ULONG i = 0; i < 100; i++) {
        if (i) _snwprintf(Out, Chars, L"%s\\%s (%u).pdf", dir, base, i + 1);
        else _snwprintf(Out, Chars, L"%s\\%s.pdf", dir, base);
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, Out, 0))) return;
        ZwClose(h);
    }
}

static VOID Spooler(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    for (;;) {
        KeWaitForSingleObject(&QueueEvent, Executive, KernelMode, FALSE, NULL);
        for (;;) {
            ExAcquireFastMutex(&PrnLock);
            PRN_JOB *j = Queue;
            if (j) { Queue = j->Next; Current = j; strcpy(j->Status, "Printing"); }
            ExReleaseFastMutex(&PrnLock);
            if (!j) break;
            CHAR why[160] = "", msg[300];
            PRINTER p = Printers[j->Printer < PrinterCount ? j->Printer : 0];
            BOOLEAN ok;
            if (!_stricmp(p.Uri, "pdf:")) {
                BUF b = { 0 };
                WCHAR path[260];
                PdfName(j, path, ARRAYSIZE(path));
                ok = MakePdf(j, &b) && NT_SUCCESS(IoWriteWholeFile(path, b.Data, b.Len));
                if (b.Data) ExFreePool(b.Data);
                PCWSTR leaf = path;
                for (PCWSTR q = path; *q; q++) if (*q == '\\') leaf = q + 1;
                if (ok) _snprintf(msg, sizeof(msg), "\"%s\" was saved as %S in your Documents folder.", j->Title, leaf);
                else _snprintf(msg, sizeof(msg), "\"%s\" couldn't be saved as a PDF.", j->Title);
                DbgPrint("Print: \"%s\" (%u pages) to %S: %s\n", j->Title, j->Pages, path, ok ? "saved" : "failed");
            } else {
                ok = SendIpp(j, p.Uri, why, sizeof(why));
                if (ok) _snprintf(msg, sizeof(msg), "\"%s\" (%u page%s) was sent to %s.", j->Title, j->Pages, j->Pages == 1 ? "" : "s", p.Name);
                else _snprintf(msg, sizeof(msg), "\"%s\" didn't print on %s. %s", j->Title, p.Name, why);
            }
            strncpy(LastStatus, msg, sizeof(LastStatus) - 1);
            ShNotify(ok ? "Printing" : "Printing problem", msg);
            ExAcquireFastMutex(&PrnLock);
            Current = NULL;
            ExReleaseFastMutex(&PrnLock);
            FreeJob(j);
            ShInvalidateWindow(&PrintersWindow);
        }
    }
}

static VOID StartSpooler(VOID)
{
    static BOOLEAN started;
    Load();
    if (started) return;
    started = TRUE;
    PsCreateSystemThread(NULL, Spooler, NULL, 8, "Spooler");
}

/* ------------------------------------------------------------ ApexOS's own programs */
/* a page of text (Notepad's): lines broken to the width, Margin dots in from each side */
ULONG ShPrintText(ULONG Printer, PCSTR Title, PCSTR Text, ULONG Len)
{
    const LONG W = 816, H = 1056, margin = 72, lineH = 18;
    PSURFACE s = GdiCreateSurface(W, H);
    if (!s) return 0;
    ULONG job = PrnStartJob(Printer, Title, NULL);
    ULONG pages = 0;
    PAPXFONT f = Apxw.FontMono ? Apxw.FontMono : Apxw.FontUi;
    LONG charW = MAX(FontMeasure(f, "M"), 1), perLine = (W - 2 * margin) / charW;
    ULONG i = 0;
    while (job && (i < Len || !pages)) {
        GdiFillRect(s, MakeRect(0, 0, W, H), RGB(255, 255, 255));
        LONG y = margin + 12;
        while (i < Len && y + lineH < H - margin) {
            CHAR line[256];
            ULONG n = 0;
            while (i < Len && Text[i] != '\n' && (LONG)n < MIN(perLine, 255)) {
                if (Text[i] == '\t') { do line[n++] = ' '; while (n % 4 && (LONG)n < perLine); }
                else if (Text[i] != '\r') line[n++] = Text[i];
                i++;
            }
            if (i < Len && Text[i] == '\n') i++;
            line[n] = 0;
            FontDraw(s, f, margin, y, line, RGB(0, 0, 0));
            y += lineH;
        }
        CHAR foot[32];
        _snprintf(foot, sizeof(foot), "Page %u", pages + 1);
        FontDraw(s, Apxw.FontSmall, W / 2 - FontMeasure(Apxw.FontSmall, foot) / 2, H - margin / 2, foot, RGB(90, 90, 90));
        PrnAddPage(job, s->Bits, W, H, s->Stride, 96);
        pages++;
    }
    PrnEndJob(job, FALSE);
    GdiFreeSurface(s);
    return pages;
}

/* a picture (Photos, Paint), fitted to the page inside the margins */
ULONG ShPrintSurface(ULONG Printer, PCSTR Title, PSURFACE Picture)
{
    const LONG W = 816, H = 1056, margin = 48;
    if (!Picture) return 0;
    PSURFACE s = GdiCreateSurface(W, H);
    if (!s) return 0;
    GdiFillRect(s, MakeRect(0, 0, W, H), RGB(255, 255, 255));
    LONG pw = Picture->Width, ph = Picture->Height, aw = W - 2 * margin, ah = H - 2 * margin;
    LONG fw = pw, fh = ph;
    if (fw > aw) { fh = (LONG)((LONGLONG)fh * aw / fw); fw = aw; }
    if (fh > ah) { fw = (LONG)((LONGLONG)fw * ah / fh); fh = ah; }
    GdiStretchSurface(s, MakeRect((W - fw) / 2, margin, fw, fh), Picture, MakeRect(0, 0, pw, ph), 0);
    ULONG job = PrnStartJob(Printer, Title, NULL);
    PrnAddPage(job, s->Bits, W, H, s->Stride, 96);
    PrnEndJob(job, FALSE);
    GdiFreeSurface(s);
    return 1;
}
