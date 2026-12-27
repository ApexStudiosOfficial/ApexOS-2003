/*
 * cdburn.c - ApexOS 2003's CD writing, like XP's: send files to the CD (Explorer's Send to > CD Drive) and
 * they wait in a staging folder ("Files Ready to Be Written to the CD") until the CD Writing Wizard writes
 * them. The wizard names the CD and makes it: an ISO 9660 disc with Joliet long names, the format every CD
 * drive reads. This computer's CD drive (in VirtualBox, and the drives ApexOS knows) can't record, so the
 * wizard saves the disc as a CD image (.iso) in My Documents, ready to put in a virtual CD drive or to
 * record elsewhere; it says so plainly.
 */
#include "shell.h"

SHWINDOW CdWizWindow;

enum { P_FILES, P_NAME, P_WRITING, P_DONE, P_FAILED };
enum { CW_NEXT = EL_FIRST, CW_BACK, CW_CANCEL, CW_NAME, CW_CLEAR };
#define WIZ_W 520
#define WIZ_H 380
#define MAX_NODES 2048
#define SECTOR 2048

/* ------------------------------------------------------------ the staging folder */
BOOLEAN CdStagingFolder(PWCHAR Out, ULONG Chars) { return ShGetUserFolder(L"CD Burning", Out, Chars, TRUE); }

/* Explorer's Send to > CD Drive: copy them to the staging folder, and say so the way XP did */
VOID CdSendFiles(PCWSTR const *Paths, ULONG Count)
{
    WCHAR st[260];
    if (!Count || !CdStagingFolder(st, ARRAYSIZE(st))) return;
    if (ShFileOperation(FO_COPY, Paths, Count, st))
        ShNotifyAction("You have files waiting to be written to the CD.", "To see the files now, click this balloon.", "cdburn.exe");
}

/* ------------------------------------------------------------ the tree to write */
typedef struct {
    WCHAR Name[128];
    CHAR Iso[32];                      /* the ISO 9660 name ("README.TXT;1") */
    BOOLEAN Dir;
    ULONGLONG Size;
    int Parent, First, Count;          /* children: Nodes[First .. First+Count) (breadth-first, so they're together) */
    ULONG Lba, Sectors;                /* a file's data; a directory's records (primary) */
    ULONG JLba, JSectors;              /* a directory's Joliet records */
} NODE;

static NODE *Nodes;
static int NodeCount;
static ULONGLONG TotalBytes;
static int FileTotal;
static volatile LONG Progress;          /* 0..1000 */
static volatile BOOLEAN Busy, Cancel;
static volatile NTSTATUS Result;
static CHAR Label[33] = "", Msg[200];
static WCHAR OutPath[260];
static int Page;
static SH_EDIT NameEdit;
static BOOLEAN CaretOn = TRUE;
static ULONGLONG LastBlink;

static VOID IsoName(PCWSTR In, BOOLEAN Dir, PCHAR Out)
{
    CHAR base[32], ext[8];
    ULONG nb = 0, ne = 0;
    PCWSTR dot = Dir ? NULL : wcsrchr(In, '.');
    for (PCWSTR p = In; *p && p != dot && nb < (Dir ? 30u : 26u); p++) {
        WCHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        base[nb++] = (CHAR)((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ? c : '_');
    }
    if (dot) for (PCWSTR p = dot + 1; *p && ne < 3; p++) {
        WCHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        ext[ne++] = (CHAR)((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_');
    }
    base[nb] = 0;
    ext[ne] = 0;
    if (Dir) strcpy(Out, nb ? base : "_");
    else _snprintf(Out, 32, "%s.%s;1", nb ? base : "_", ext);
}

/* the staging folder's contents, breadth-first */
static BOOLEAN Gather(PCWSTR Root)
{
    if (!Nodes) Nodes = ExAllocatePoolZero(NonPagedPool, sizeof(NODE) * MAX_NODES, 'nrbC');
    if (!Nodes) return FALSE;
    NodeCount = 1;
    memset(&Nodes[0], 0, sizeof(NODE));
    Nodes[0].Dir = TRUE;
    Nodes[0].Parent = 0;
    TotalBytes = 0;
    FileTotal = 0;
    static WCHAR paths[MAX_NODES][128];                    /* each directory's path, relative */
    paths[0][0] = 0;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'nrbC');
    if (!buf) return FALSE;
    for (int d = 0; d < NodeCount; d++) {
        if (!Nodes[d].Dir) continue;
        WCHAR full[260];
        if (paths[d][0]) _snwprintf(full, ARRAYSIZE(full), L"%s\\%s", Root, paths[d]); else wcscpy(full, Root);
        HANDLE h;
        Nodes[d].First = NodeCount;
        Nodes[d].Count = 0;
        if (!NT_SUCCESS(ZwOpenFile(&h, full, FILE_DIRECTORY_FILE))) continue;
        BOOLEAN restart = TRUE;
        ULONG got;
        while (NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
            restart = FALSE;
            PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
            for (;;) {
                WCHAR name[128];
                ULONG n = MIN(e->FileNameLength / 2, 127u);
                memcpy(name, e->FileName, n * 2);
                name[n] = 0;
                if (wcscmp(name, L".") && wcscmp(name, L"..") && NodeCount < MAX_NODES) {
                    NODE *x = &Nodes[NodeCount];
                    memset(x, 0, sizeof(*x));
                    wcscpy(x->Name, name);
                    x->Dir = (e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                    x->Size = x->Dir ? 0 : e->EndOfFile.QuadPart;
                    x->Parent = d;
                    IsoName(name, x->Dir, x->Iso);
                    if (x->Dir) { if (paths[d][0]) _snwprintf(paths[NodeCount], 128, L"%s\\%s", paths[d], name); else wcsncpy(paths[NodeCount], name, 127); }
                    else { TotalBytes += x->Size; FileTotal++; }
                    NodeCount++;
                    Nodes[d].Count++;
                }
                if (!e->NextEntryOffset) break;
                e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
            }
        }
        ZwClose(h);
        /* the children in ISO order (by name); a directory's own children aren't gathered yet, so moving is safe */
        for (int i = Nodes[d].First + 1; i < Nodes[d].First + Nodes[d].Count; i++)
            for (int j = i; j > Nodes[d].First && strcmp(Nodes[j - 1].Iso, Nodes[j].Iso) > 0; j--) {
                NODE t = Nodes[j]; Nodes[j] = Nodes[j - 1]; Nodes[j - 1] = t;
                WCHAR tp[128]; memcpy(tp, paths[j], sizeof(tp)); memcpy(paths[j], paths[j - 1], sizeof(tp)); memcpy(paths[j - 1], tp, sizeof(tp));
            }
        /* two names the same: make them different (_1, _2...) */
        for (int i = Nodes[d].First + 1; i < Nodes[d].First + Nodes[d].Count; i++)
            if (!strcmp(Nodes[i].Iso, Nodes[i - 1].Iso)) {
                CHAR *semi = strchr(Nodes[i].Iso, Nodes[i].Dir ? 0 : '.');
                CHAR tail[12];
                strcpy(tail, semi ? semi : "");
                if (semi) *semi = 0;
                Nodes[i].Iso[MIN(strlen(Nodes[i].Iso), (SIZE_T)22)] = 0;
                _snprintf(Nodes[i].Iso + strlen(Nodes[i].Iso), 32 - strlen(Nodes[i].Iso), "_%d%s", i % 100, tail);
            }
    }
    ExFreePool(buf);
    return TRUE;
}

/* the path from the root to a node (for reading the file) */
static VOID NodePath(PCWSTR Root, int i, PWCHAR Out, ULONG Chars)
{
    int chain[32], n = 0;
    for (int k = i; k && n < 32; k = Nodes[k].Parent) chain[n++] = k;
    wcsncpy(Out, Root, Chars - 1);
    Out[Chars - 1] = 0;
    while (n--) ShJoinPath(Out, Chars, Out, Nodes[chain[n]].Name);
}

/* ------------------------------------------------------------ ISO 9660 + Joliet */
static VOID Both16(PUCHAR p, USHORT v) { p[0] = (UCHAR)v; p[1] = (UCHAR)(v >> 8); p[2] = (UCHAR)(v >> 8); p[3] = (UCHAR)v; }
static VOID Both32(PUCHAR p, ULONG v)
{
    for (int i = 0; i < 4; i++) { p[i] = (UCHAR)(v >> (8 * i)); p[7 - i] = (UCHAR)(v >> (8 * i)); }
}
static TIME_FIELDS Now;
static VOID RecDate(PUCHAR p)
{
    p[0] = (UCHAR)(Now.Year - 1900); p[1] = (UCHAR)Now.Month; p[2] = (UCHAR)Now.Day;
    p[3] = (UCHAR)Now.Hour; p[4] = (UCHAR)Now.Minute; p[5] = (UCHAR)Now.Second; p[6] = 0;
}
static VOID VolDate(PUCHAR p)
{
    CHAR t[20];
    _snprintf(t, sizeof(t), "%04u%02u%02u%02u%02u%02u00", Now.Year, Now.Month, Now.Day, Now.Hour, Now.Minute, Now.Second);
    memcpy(p, t, 16);
    p[16] = 0;
}

/* a directory's name in a record: ISO (bytes) or Joliet (UCS-2, big-endian) */
static ULONG RecName(int i, BOOLEAN J, PUCHAR Out)
{
    if (!J) { ULONG n = (ULONG)strlen(Nodes[i].Iso); memcpy(Out, Nodes[i].Iso, n); return n; }
    ULONG n = 0;
    for (PCWSTR p = Nodes[i].Name; *p && n < 2 * 64; p++) { Out[n++] = (UCHAR)(*p >> 8); Out[n++] = (UCHAR)*p; }
    return n;
}

static ULONG Record(PUCHAR r, ULONG Lba, ULONG Size, BOOLEAN Dir, const UCHAR *Name, ULONG NameLen)
{
    ULONG len = 33 + NameLen;
    if (len & 1) len++;
    memset(r, 0, len);
    r[0] = (UCHAR)len;
    Both32(r + 2, Lba);
    Both32(r + 10, Size);
    RecDate(r + 18);
    r[25] = Dir ? 2 : 0;
    Both16(r + 28, 1);
    r[32] = (UCHAR)NameLen;
    memcpy(r + 33, Name, NameLen);
    return len;
}

/* a directory's records, sector by sector (a record never crosses a sector): sizes only when Out is NULL */
static ULONG DirBytes(int d, BOOLEAN J, PUCHAR Out)
{
    ULONG off = 0;
    UCHAR rec[300], nm[160];
    for (int k = -2; k < Nodes[d].Count; k++) {
        ULONG len;
        if (k == -2) { UCHAR z = 0; len = Record(rec, J ? Nodes[d].JLba : Nodes[d].Lba, (J ? Nodes[d].JSectors : Nodes[d].Sectors) * SECTOR, TRUE, &z, 1); }
        else if (k == -1) {
            int p = Nodes[d].Parent;
            UCHAR one = 1;
            len = Record(rec, J ? Nodes[p].JLba : Nodes[p].Lba, (J ? Nodes[p].JSectors : Nodes[p].Sectors) * SECTOR, TRUE, &one, 1);
        } else {
            int i = Nodes[d].First + k;
            ULONG nl = RecName(i, J, nm);
            NODE *x = &Nodes[i];
            len = Record(rec, x->Dir ? (J ? x->JLba : x->Lba) : x->Lba,
                         x->Dir ? (J ? x->JSectors : x->Sectors) * SECTOR : (ULONG)x->Size, x->Dir, nm, nl);
        }
        if (off / SECTOR != (off + len - 1) / SECTOR) off = (off + SECTOR - 1) / SECTOR * SECTOR;
        if (Out) memcpy(Out + off, rec, len);
        off += len;
    }
    return off;
}

/* the path table: each directory (breadth-first), its LBA and its parent's number */
static ULONG PathTable(BOOLEAN J, BOOLEAN Msb, PUCHAR Out)
{
    static USHORT num[MAX_NODES];
    ULONG off = 0;
    USHORT n = 0;
    UCHAR nm[160];
    for (int i = 0; i < NodeCount; i++) {
        if (!Nodes[i].Dir) continue;
        num[i] = ++n;
        ULONG nl = i ? RecName(i, J, nm) : 1;
        if (!i) nm[0] = 0;
        if (Out) {
            PUCHAR r = Out + off;
            r[0] = (UCHAR)nl; r[1] = 0;
            ULONG lba = J ? Nodes[i].JLba : Nodes[i].Lba;
            USHORT par = num[Nodes[i].Parent];
            if (Msb) { r[2] = (UCHAR)(lba >> 24); r[3] = (UCHAR)(lba >> 16); r[4] = (UCHAR)(lba >> 8); r[5] = (UCHAR)lba; r[6] = (UCHAR)(par >> 8); r[7] = (UCHAR)par; }
            else { *(PULONG)(r + 2) = lba; r[6] = (UCHAR)par; r[7] = (UCHAR)(par >> 8); }
            memcpy(r + 8, nm, nl);
            if (nl & 1) r[8 + nl] = 0;
        }
        off += 8 + nl + (nl & 1);
    }
    return off;
}

static NTSTATUS WriteAt(HANDLE h, ULONG Lba, PVOID Data, ULONG Bytes)
{
    LARGE_INTEGER o;
    o.QuadPart = (LONGLONG)Lba * SECTOR;
    ULONG done;
    return ZwWriteFile(h, Data, Bytes, &o, &done);
}

static VOID Descriptor(PUCHAR d, BOOLEAN J, ULONG Total, ULONG PtSize, ULONG PtL, ULONG PtM)
{
    memset(d, 0, SECTOR);
    d[0] = J ? 2 : 1;
    memcpy(d + 1, "CD001", 5);
    d[6] = 1;
    /* system and volume names, space-filled (UCS-2 spaces for Joliet) */
    for (int i = 0; i < 32; i += J ? 2 : 1) { if (J) { d[8 + i] = 0; d[9 + i] = ' '; d[40 + i] = 0; d[41 + i] = ' '; } else { d[8 + i] = ' '; d[40 + i] = ' '; } }
    for (ULONG i = 0; Label[i] && i < (J ? 16u : 32u); i++) {
        CHAR c = Label[i];
        if (J) { d[40 + 2 * i] = 0; d[41 + 2 * i] = (UCHAR)c; }
        else { if (c >= 'a' && c <= 'z') c -= 32; d[40 + i] = (UCHAR)((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : '_'); }
    }
    Both32(d + 80, Total);
    if (J) { d[88] = '%'; d[89] = '/'; d[90] = 'E'; }      /* UCS-2 level 3 */
    Both16(d + 120, 1);
    Both16(d + 124, 1);
    Both16(d + 128, SECTOR);
    Both32(d + 132, PtSize);
    *(PULONG)(d + 140) = PtL;
    d[148] = (UCHAR)(PtM >> 24); d[149] = (UCHAR)(PtM >> 16); d[150] = (UCHAR)(PtM >> 8); d[151] = (UCHAR)PtM;
    UCHAR z = 0;
    Record(d + 156, J ? Nodes[0].JLba : Nodes[0].Lba, (J ? Nodes[0].JSectors : Nodes[0].Sectors) * SECTOR, TRUE, &z, 1);
    for (int i = 190; i < 813; i += J ? 2 : 1) { if (J) { d[i] = 0; d[i + 1] = ' '; } else d[i] = ' '; }   /* the other names: blank */
    if (J) memset(d + 702, 0, 111);
    static const char app[] = "APEXOS 2003 CD WRITING WIZARD";
    if (!J) memcpy(d + 574, app, sizeof(app) - 1);
    VolDate(d + 813); VolDate(d + 830);
    memcpy(d + 847, "0000000000000000", 16); memcpy(d + 864, "0000000000000000", 16);
    d[881] = 1;
}

/* make an ISO 9660 + Joliet image of a folder (synchronously: call it on a thread of your own). Used by the CD
   Writing Wizard, and by programs (the CD Burner Wizard). One at a time. */
static volatile LONG ImageBusy;
NTSTATUS CdWriteImage(PCWSTR Root, PCSTR VolumeLabel, PCWSTR OutIso, volatile LONG *Prog, volatile BOOLEAN *Stop)
{
    static volatile LONG dummyP; static volatile BOOLEAN dummyS;
    if (!Prog) Prog = &dummyP;
    if (!Stop) Stop = &dummyS;
    if (!__sync_bool_compare_and_swap(&ImageBusy, 0, 1)) return STATUS_DEVICE_BUSY;
    CHAR savedLabel[33]; WCHAR savedOut[260];
    memcpy(savedLabel, Label, sizeof(savedLabel)); memcpy(savedOut, OutPath, sizeof(savedOut));
    strncpy(Label, VolumeLabel ? VolumeLabel : "CD", sizeof(Label) - 1); Label[sizeof(Label) - 1] = 0;
    wcsncpy(OutPath, OutIso, ARRAYSIZE(OutPath) - 1);
    NTSTATUS st = STATUS_SUCCESS;
    PUCHAR sec = NULL, dirbuf = NULL, pt = NULL, data = NULL;
    HANDLE out = NULL;
    WCHAR root[260];
    wcsncpy(root, Root, ARRAYSIZE(root) - 1); root[ARRAYSIZE(root) - 1] = 0;
    LARGE_INTEGER t;
    KeQuerySystemTime(&t);
    RtlTimeToTimeFields(&t, &Now);
    if (!Gather(root)) { st = STATUS_INSUFFICIENT_RESOURCES; goto done; }

    /* the layout: descriptors at 16-18, the four path tables, the directories (ISO, then Joliet), the files */
    ULONG ptSize = PathTable(FALSE, FALSE, NULL), jptSize = PathTable(TRUE, FALSE, NULL);
    ULONG ptSec = (ptSize + SECTOR - 1) / SECTOR, jptSec = (jptSize + SECTOR - 1) / SECTOR;
    ULONG lba = 19, ptL = lba, ptM = (lba += ptSec), jptL = (lba += ptSec), jptM = (lba += jptSec);
    lba += jptSec;
    /* a directory's size depends on its children's names only, so two passes settle it */
    for (int pass = 0; pass < 2; pass++) {
        ULONG l = lba;
        for (int i = 0; i < NodeCount; i++) if (Nodes[i].Dir) { Nodes[i].Lba = l; Nodes[i].Sectors = (DirBytes(i, FALSE, NULL) + SECTOR - 1) / SECTOR; l += Nodes[i].Sectors; }
        for (int i = 0; i < NodeCount; i++) if (Nodes[i].Dir) { Nodes[i].JLba = l; Nodes[i].JSectors = (DirBytes(i, TRUE, NULL) + SECTOR - 1) / SECTOR; l += Nodes[i].JSectors; }
        if (pass == 1) lba = l;
    }
    for (int i = 0; i < NodeCount; i++)
        if (!Nodes[i].Dir) { Nodes[i].Lba = Nodes[i].Size ? lba : 0; lba += (ULONG)((Nodes[i].Size + SECTOR - 1) / SECTOR); }
    ULONG total = lba;

    sec = ExAllocatePoolZero(NonPagedPool, SECTOR, 'nrbC');
    pt = ExAllocatePoolZero(NonPagedPool, MAX(ptSec, jptSec) * SECTOR + SECTOR, 'nrbC');
    data = ExAllocatePoolWithTag(NonPagedPool, 64 * 1024, 'nrbC');
    if (!sec || !pt || !data) { st = STATUS_INSUFFICIENT_RESOURCES; goto done; }
    ZwDeleteFile(OutPath);
    st = ZwCreateFile(&out, OutPath, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, 0, NULL);
    if (!NT_SUCCESS(st)) goto done;
    for (ULONG s = 0; s < 16 && NT_SUCCESS(st); s++) st = WriteAt(out, s, sec, SECTOR);    /* the system area: empty */
    Descriptor(sec, FALSE, total, ptSize, ptL, ptM);  if (NT_SUCCESS(st)) st = WriteAt(out, 16, sec, SECTOR);
    Descriptor(sec, TRUE, total, jptSize, jptL, jptM); if (NT_SUCCESS(st)) st = WriteAt(out, 17, sec, SECTOR);
    memset(sec, 0, SECTOR); sec[0] = 255; memcpy(sec + 1, "CD001", 5); sec[6] = 1;
    if (NT_SUCCESS(st)) st = WriteAt(out, 18, sec, SECTOR);
    static const struct { BOOLEAN J, Msb; } tabs[4] = { { FALSE, FALSE }, { FALSE, TRUE }, { TRUE, FALSE }, { TRUE, TRUE } };
    ULONG at[4] = { ptL, ptM, jptL, jptM };
    for (int k = 0; k < 4 && NT_SUCCESS(st); k++) {
        ULONG n = tabs[k].J ? jptSec : ptSec;
        memset(pt, 0, n * SECTOR);
        PathTable(tabs[k].J, tabs[k].Msb, pt);
        st = WriteAt(out, at[k], pt, n * SECTOR);
    }
    for (int J = 0; J < 2 && NT_SUCCESS(st); J++)
        for (int i = 0; i < NodeCount && NT_SUCCESS(st); i++) {
            if (!Nodes[i].Dir) continue;
            ULONG n = J ? Nodes[i].JSectors : Nodes[i].Sectors;
            dirbuf = ExAllocatePoolZero(NonPagedPool, n * SECTOR, 'nrbC');
            if (!dirbuf) { st = STATUS_INSUFFICIENT_RESOURCES; break; }
            DirBytes(i, J != 0, dirbuf);
            st = WriteAt(out, J ? Nodes[i].JLba : Nodes[i].Lba, dirbuf, n * SECTOR);
            ExFreePool(dirbuf);
            dirbuf = NULL;
        }
    /* the files */
    ULONGLONG written = 0;
    for (int i = 0; i < NodeCount && NT_SUCCESS(st); i++) {
        if (Nodes[i].Dir || !Nodes[i].Size) continue;
        if (*Stop) { st = STATUS_CANCELLED; break; }
        WCHAR p[260];
        NodePath(root, i, p, ARRAYSIZE(p));
        HANDLE in;
        st = ZwOpenFile(&in, p, FILE_NON_DIRECTORY_FILE);
        if (!NT_SUCCESS(st)) break;
        ULONGLONG left = Nodes[i].Size, pos = 0;
        while (left && NT_SUCCESS(st)) {
            ULONG chunk = (ULONG)MIN(left, 64ull * 1024), got = 0;
            LARGE_INTEGER o; o.QuadPart = (LONGLONG)pos;
            st = ZwReadFile(in, data, chunk, &o, &got);
            if (!NT_SUCCESS(st) || !got) { if (NT_SUCCESS(st)) st = STATUS_UNSUCCESSFUL; break; }
            ULONG pad = (got + SECTOR - 1) / SECTOR * SECTOR;
            if (pad > got) memset(data + got, 0, pad - got);
            st = WriteAt(out, Nodes[i].Lba + (ULONG)(pos / SECTOR), data, pad);
            pos += got; left -= got; written += got;
            *Prog = (LONG)(TotalBytes ? written * 1000 / TotalBytes : 1000);
        }
        ZwClose(in);
    }
done:
    if (out) ZwClose(out);
    if (!NT_SUCCESS(st)) ZwDeleteFile(OutPath);
    if (sec) ExFreePool(sec);
    if (pt) ExFreePool(pt);
    if (data) ExFreePool(data);
    DbgPrint("CD: \"%s\": %d items, %u KB -> %S (%08X)\n", Label, NodeCount - 1, (ULONG)(TotalBytes / 1024), OutPath, st);
    *Prog = 1000;
    memcpy(Label, savedLabel, sizeof(savedLabel)); memcpy(OutPath, savedOut, sizeof(savedOut));
    __sync_lock_release(&ImageBusy);
    return st;
}
static VOID WriteThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    WCHAR root[260], out[260]; CHAR lab[33];
    memcpy(lab, Label, sizeof(lab)); wcscpy(out, OutPath);
    Result = CdStagingFolder(root, ARRAYSIZE(root)) ? CdWriteImage(root, lab, out, &Progress, &Cancel) : STATUS_OBJECT_PATH_NOT_FOUND;
    Progress = 1000;
    Busy = FALSE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ------------------------------------------------------------ the staging folder's list, for the first page */
static CHAR ListNames[12][96];
static BOOLEAN ListDir[12];
static int ListCount, ListMore;
static VOID ReadStaging(VOID)
{
    ListCount = ListMore = 0;
    WCHAR st[260];
    if (!CdStagingFolder(st, ARRAYSIZE(st))) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, st, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'nrbC');
    BOOLEAN restart = TRUE;
    ULONG got;
    while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR name[128];
            ULONG n = MIN(e->FileNameLength / 2, 127u);
            memcpy(name, e->FileName, n * 2);
            name[n] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..")) {
                if (ListCount < 12) { ListDir[ListCount] = (e->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; ShUtf16ToUtf8(ListNames[ListCount++], 96, name, n); }
                else ListMore++;
            }
            if (!e->NextEntryOffset) break;
            e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
}

static VOID ClearStaging(VOID)
{
    WCHAR st[260];
    if (!CdStagingFolder(st, ARRAYSIZE(st))) return;
    /* the folder's contents to the Garbage Bin (the folder itself stays) */
    static WCHAR paths[FO_MAX_ITEMS][260];
    PCWSTR p[FO_MAX_ITEMS];
    ULONG n = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, st, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'nrbC');
    BOOLEAN restart = TRUE;
    ULONG got;
    while (buf && n < FO_MAX_ITEMS && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION e = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR name[128];
            ULONG k = MIN(e->FileNameLength / 2, 127u);
            memcpy(name, e->FileName, k * 2);
            name[k] = 0;
            if (wcscmp(name, L".") && wcscmp(name, L"..") && n < FO_MAX_ITEMS) { ShJoinPath(paths[n], 260, st, name); p[n] = paths[n]; n++; }
            if (!e->NextEntryOffset) break;
            e = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)e + e->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    if (n) ShFileOperation(FO_DELETE, p, n, NULL);
}

/* ------------------------------------------------------------ the wizard */
static RECT BtnRect(RECT c, int i) { return MakeRect(c.right - 12 - (3 - i) * 82, c.bottom - 36, 76, 23); }
static RECT NameRect(RECT c) { return MakeRect(c.left + 190, c.top + 112, c.right - c.left - 220, 22); }
static RECT ClearRect(RECT c) { return MakeRect(c.left + 20, c.bottom - 36, 150, 23); }

static LONG Wrap(PSURFACE s, LONG x, LONG y, LONG MaxW, PCSTR Text)
{
    CHAR line[200];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0, lastSpace = 0;
        PCSTR lastP = NULL;
        while (*p && *p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastSpace = n - 1; lastP = p; }
            if (FontMeasure(Apxw.FontUi, line) > MaxW && lastP) { n = lastSpace; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        if (*p == '\n' || *p == ' ') p++;
        FontDraw(s, Apxw.FontUi, x, y, line, RGB(0, 0, 0));
        y += Apxw.FontUi->LineHeight + 4;
    }
    return y;
}

/* a CD, drawn: silver with a rainbow sheen */
static VOID DrawDisc(PSURFACE s, LONG cx, LONG cy, LONG r)
{
    GdiRoundRect(s, MakeRect(cx - r, cy - r, 2 * r, 2 * r), r, RGB(236, 238, 244), RGB(190, 196, 210));
    GdiRoundRect(s, MakeRect(cx - r + 6, cy - r + 6, r, r / 2), r / 4, ARGB(70, 255, 200, 120), ARGB(40, 120, 200, 255));
    GdiRoundRect(s, MakeRect(cx - r / 3, cy - r / 3, 2 * r / 3, 2 * r / 3), r / 3, RGB(210, 214, 224), RGB(200, 204, 216));
    GdiRoundRect(s, MakeRect(cx - r / 8, cy - r / 8, r / 4, r / 4), r / 8, RGB(40, 104, 210), RGB(40, 104, 210));
    GdiRoundFrame(s, MakeRect(cx - r, cy - r, 2 * r, 2 * r), r, RGB(150, 156, 172));
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, ShY2kFace);
    BOOLEAN exterior = Page != P_NAME && Page != P_WRITING;
    RECT b;
    if (exterior) {
        RECT band = MakeRect(c.left, c.top, 150, c.bottom - c.top - 48);
        GdiGradientRect(s, band, RGB(40, 104, 210), RGB(120, 180, 245));
        DrawDisc(s, band.left + 75, band.top + 110, 46);
        GdiFillRect(s, MakeRect(c.left + 150, c.top, c.right - c.left - 150, c.bottom - c.top - 48), RGB(255, 255, 255));
        b = MakeRect(c.left + 170, c.top + 20, c.right - c.left - 190, c.bottom - c.top - 80);
    } else {
        GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, 58), RGB(255, 255, 255));
        Cl99Edge(s, MakeRect(c.left, c.top + 58, c.right - c.left, 2), RGB(128, 128, 128), RGB(255, 255, 255));
        DrawDisc(s, c.right - 36, c.top + 29, 19);
        b = MakeRect(c.left + 30, c.top + 80, c.right - c.left - 60, c.bottom - c.top - 140);
    }
    GdiFillRect(s, MakeRect(c.left, c.bottom - 48, c.right - c.left, 1), RGB(128, 128, 128));
    GdiFillRect(s, MakeRect(c.left, c.bottom - 47, c.right - c.left, 1), RGB(255, 255, 255));
    ULONG ink = RGB(0, 0, 0);
    switch (Page) {
    case P_FILES: {
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, "Welcome to the CD", ink);
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 52, "Writing Wizard", ink);
        if (!ListCount) {
            Wrap(s, b.left, b.top + 84, b.right - b.left, "There are no files waiting to be written to the CD.\n\n"
                 "To add some, right-click files or folders in My Computer and choose Send to > CD Drive. Then start this "
                 "wizard again (Start > All Programs > Accessories > CD Writing Wizard), or click the balloon.");
            break;
        }
        LONG y = Wrap(s, b.left, b.top + 84, b.right - b.left, "Files Ready to Be Written to the CD:") + 2;
        RECT lr = MakeRect(b.left, y - 14, b.right - b.left, MIN(150L, (LONG)(ListCount + (ListMore ? 1 : 0)) * 18 + 8));
        Cl99Sunken(s, lr, RGB(255, 255, 255));
        for (int i = 0; i < ListCount && y + 4 < lr.bottom; i++, y += 18) {
            GdiDrawImage(s, ListDir[i] ? ShIcons.Folder16 : ShIcons.Doc16, lr.left + 6, y - 12, 255);
            FontDrawFit(s, Apxw.FontUi, lr.left + 26, y, ListNames[i], ink, lr.right - lr.left - 32);
        }
        if (ListMore) { CHAR t[40]; _snprintf(t, sizeof(t), "...and %d more", ListMore); FontDraw(s, Apxw.FontUi, lr.left + 26, y, t, RGB(90, 90, 90)); }
        Wrap(s, b.left, lr.bottom + 20, b.right - b.left, "To continue, click Next.");
        break;
    }
    case P_NAME: {
        FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, "Name the CD", ink);
        FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, "Type a name for this CD, or click Next to use this one.", ink);
        FontDraw(s, Apxw.FontUi, c.left + 30, c.top + 128, "CD name:", ink);
        RECT nr = NameRect(c);
        Cl99Sunken(s, nr, RGB(255, 255, 255));
        ShEditPaintBare(s, MakeRect(nr.left + 4, nr.top + 1, nr.right - nr.left - 8, nr.bottom - nr.top - 2), &NameEdit, TRUE, CaretOn);
        CHAR t[96], sz[32];
        ShFormatSize(sz, sizeof(sz), TotalBytes ? TotalBytes : 0);
        _snprintf(t, sizeof(t), "Up to 16 letters. A CD holds up to 700 MB.");
        FontDrawFit(s, Apxw.FontUi, c.left + 190, c.top + 156, t, RGB(80, 80, 80), c.right - c.left - 220);
        Wrap(s, c.left + 30, c.top + 200, c.right - c.left - 60,
             "This computer's CD drive can't record CDs, so the wizard will save this CD as a CD image (an .iso file) "
             "in My Documents. You can put it in a virtual CD drive (in VirtualBox: Devices > Optical Drives), or "
             "record it on a computer that has a CD recorder.");
        break;
    }
    case P_WRITING: {
        FontDraw(s, Apxw.FontUiBold, c.left + 20, c.top + 22, "Please wait...", ink);
        FontDraw(s, Apxw.FontUi, c.left + 36, c.top + 42, "The wizard is writing the CD image.", ink);
        FontDraw(s, Apxw.FontUi, b.left, b.top + 40, "Adding data files to the CD image...", ink);
        RECT bar = MakeRect(b.left, b.top + 54, b.right - b.left, 18);
        Cl99Sunken(s, bar, RGB(255, 255, 255));
        LONG n = (bar.right - bar.left - 6) * Progress / 1000 / 10;
        for (LONG i = 0; i < n; i++) GdiFillRect(s, MakeRect(bar.left + 3 + i * 10, bar.top + 3, 8, 12), RGB(0, 0, 128));
        CHAR t[64];
        _snprintf(t, sizeof(t), "%d%% done", (int)(Progress / 10));
        FontDraw(s, Apxw.FontUi, b.left, b.top + 92, t, ink);
        break;
    }
    case P_DONE: {
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, "Completing the CD", ink);
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 52, "Writing Wizard", ink);
        CHAR p[260], t[400];
        ShUtf16ToUtf8(p, sizeof(p), OutPath, (ULONG)wcslen(OutPath));
        _snprintf(t, sizeof(t), "You have written your files to the CD image:\n\n%s\n\nThe files are still waiting in the CD "
                  "Burning folder. To remove them, click the button below. To close this wizard, click Finish.", p);
        Wrap(s, b.left, b.top + 84, b.right - b.left, t);
        Cl99Button(s, ClearRect(c), "Delete waiting files", w->Pressed == CW_CLEAR, FALSE, TRUE);
        break;
    }
    case P_FAILED:
        FontDraw(s, Apxw.FontDisplay, b.left, b.top + 24, "The CD wasn't written", ink);
        Wrap(s, b.left, b.top + 60, b.right - b.left, Msg);
        break;
    }
    BOOLEAN last = Page == P_DONE || Page == P_FAILED;
    BOOLEAN can = Page == P_NAME || (Page == P_FILES && ListCount);
    Cl99Button(s, BtnRect(c, 0), "< Back", w->Pressed == CW_BACK, FALSE, Page == P_NAME);
    Cl99Button(s, BtnRect(c, 1), last || (Page == P_FILES && !ListCount) ? "Finish" : "Next >", w->Pressed == CW_NEXT, TRUE, can || last || (Page == P_FILES && !ListCount));
    Cl99Button(s, BtnRect(c, 2), "Cancel", w->Pressed == CW_CANCEL, FALSE, !last);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = BtnRect(c, i); if (PtInRect(&r, x, y)) return i == 0 ? CW_BACK : i == 1 ? CW_NEXT : CW_CANCEL; }
    if (Page == P_NAME) { r = NameRect(c); if (PtInRect(&r, x, y)) return CW_NAME; }
    if (Page == P_DONE) { r = ClearRect(c); if (PtInRect(&r, x, y)) return CW_CLEAR; }
    return 0;
}

static VOID Start(VOID)
{
    strncpy(Label, NameEdit.Text[0] ? NameEdit.Text : "New CD", sizeof(Label) - 1);
    WCHAR docs[260], name[40];
    if (!ShGetUserFolder(L"Documents", docs, ARRAYSIZE(docs), TRUE)) {
        strcpy(Msg, "Your My Documents folder couldn't be found, so there's nowhere to save the CD image.");
        Page = P_FAILED;
        return;
    }
    ULONG n = 0;
    for (PCSTR p = Label; *p && n < ARRAYSIZE(name) - 1; p++) name[n++] = wcschr(L"\\/:*?\"<>|", (WCHAR)*p) ? '_' : (WCHAR)(UCHAR)*p;
    name[n] = 0;
    _snwprintf(OutPath, ARRAYSIZE(OutPath), L"%s\\%s.iso", docs, name);
    Progress = 0;
    Cancel = FALSE;
    Busy = TRUE;
    Page = P_WRITING;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, WriteThread, NULL, 8, "CdWrite"))) { Busy = FALSE; Result = STATUS_UNSUCCESSFUL; }
}

static VOID Next(VOID)
{
    if (Page == P_FILES) { if (ListCount) Page = P_NAME; else ShCloseWindow(&CdWizWindow); }
    else if (Page == P_NAME) Start();
    else if (Page == P_DONE || Page == P_FAILED) { ShCloseWindow(&CdWizWindow); return; }
    ShInvalidateWindow(&CdWizWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == CW_NEXT && Page != P_WRITING) Next();
    else if (id == CW_BACK && Page == P_NAME) Page = P_FILES;
    else if (id == CW_CANCEL) { if (Busy) Cancel = TRUE; else ShCloseWindow(w); }
    else if (id == CW_NAME) ShEditClick(&NameEdit, NameRect(ShClientRect(w)), x);
    else if (id == CW_CLEAR) { ClearStaging(); ShCloseWindow(w); return; }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { if (Page != P_WRITING) Next(); return; }
    if (k->Code == 0x01 && !k->E0) { if (Busy) Cancel = TRUE; else if (Page == P_NAME) { Page = P_FILES; ShInvalidateWindow(w); } else ShCloseWindow(w); return; }
    if (Page == P_NAME && ShEditKey(&NameEdit, k)) {
        if (NameEdit.Len > 16) { NameEdit.Text[16] = 0; NameEdit.Len = 16; if (NameEdit.Caret > 16) NameEdit.Caret = 16; }
        CaretOn = TRUE; LastBlink = ShTicks(); ShInvalidateWindow(w);
    }
}

static VOID Tick(PSHWINDOW w)
{
    if (!w->Open) return;
    ULONGLONG now = ShTicks();
    if (Page == P_WRITING) {
        ShInvalidateWindow(w);
        if (!Busy) {
            if (NT_SUCCESS(Result)) { Page = P_DONE; ShPlaySound(SND_NOTIFY); }
            else {
                CHAR why[96];
                ShStatusText(Result, why, sizeof(why));
                _snprintf(Msg, sizeof(Msg), Result == STATUS_CANCELLED ? "You cancelled it. Nothing was saved." :
                          "The CD image couldn't be written.\n\n%s", why);
                Page = P_FAILED;
            }
        }
    }
    if (Page == P_NAME && now - LastBlink >= ShCaretBlink) { LastBlink = now; CaretOn = !CaretOn; ShInvalidateWindow(w); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    Page = P_FILES;
    ReadStaging();
    /* the default name, like XP's: the date */
    LARGE_INTEGER t;
    KeQuerySystemTime(&t);
    TIME_FIELDS f;
    RtlTimeToTimeFields(&t, &f);
    static const char *const mon[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    CHAR d[24];
    _snprintf(d, sizeof(d), "%s %02u %u", mon[(f.Month + 11) % 12], f.Day, f.Year);
    ShEditSet(&NameEdit, d, FALSE);
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); if (Busy) { Cancel = TRUE; return FALSE; } return TRUE; }

VOID CdWizInitialize(VOID)
{
    SHWINDOW *w = &CdWizWindow;
    w->Title = "CD Writing Wizard";
    w->Icon = ShIcons.Cd16;
    w->Rect = MakeRect(150, 100, WIZ_W + 2 * FRAME, WIZ_H + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Dialog = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    ShRegisterWindow(w);
}
