/*
 * autoplay.c - AutoRun and AutoPlay for discs (Milestone 38).
 *
 * A disc can carry AUTORUN.INF in its root, as Windows discs do:
 *
 *     [autorun]
 *     open=Setup-x86.exe          the program to start
 *     label=Apex Office           the disc's name
 *     [autorun.amd64]
 *     open=Setup-x86-64.exe       on 64-bit ApexOS, this one instead (Windows x64 reads the same section)
 *
 * When a disc goes in, AutoPlay asks what to do: run its program, open it to see the files, or
 * nothing. Double-clicking the drive in Computer runs the program too (right-click > Open just
 * opens it). A program named in AUTORUN.INF is only run from a CD or DVD, never from a hard disk
 * or a USB drive (where a file like that is how worms spread, and Apex Security says so).
 */
#include "shell.h"

/* the program a disc wants run (its full path), and the disc's name; FALSE: none */
BOOLEAN ShReadAutorun(WCHAR Letter, PWCHAR Program, ULONG Chars, PCHAR Label, ULONG LabelSize)
{
    if (Label && LabelSize) Label[0] = 0;
    if (IoQueryDriveKind(Letter) != DRIVE_KIND_CDROM) return FALSE;
    WCHAR inf[] = L"X:\\AUTORUN.INF";
    inf[0] = Letter;
    PCHAR d;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(inf, (PVOID *)&d, &size))) return FALSE;
    if (size > 16384) size = 16384;
    CHAR open[2][128] = { "", "" };           /* [autorun], [autorun.amd64] */
    int section = -1;
    for (ULONG i = 0; i < size;) {
        CHAR line[200];
        ULONG n = 0;
        while (i < size && d[i] != '\r' && d[i] != '\n') { if (n + 1 < sizeof(line)) line[n++] = d[i]; i++; }
        while (i < size && (d[i] == '\r' || d[i] == '\n')) i++;
        line[n] = 0;
        PCHAR p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == ';' || !*p) continue;
        if (*p == '[') {
            section = !_strnicmp(p, "[autorun]", 9) ? 0 : !_strnicmp(p, "[autorun.amd64]", 15) ? 1 : -1;
            continue;
        }
        if (section < 0) continue;
        PCHAR eq = strchr(p, '=');
        if (!eq) continue;
        *eq = 0;
        PCHAR key = p, val = eq + 1;
        for (ULONG k = (ULONG)strlen(key); k && (key[k - 1] == ' ' || key[k - 1] == '\t'); k--) key[k - 1] = 0;
        while (*val == ' ' || *val == '\t') val++;
        for (ULONG k = (ULONG)strlen(val); k && (val[k - 1] == ' ' || val[k - 1] == '\t'); k--) val[k - 1] = 0;
        if (!_stricmp(key, "open") || (!_stricmp(key, "shellexecute") && !open[section][0])) {
            /* the program, without its arguments ("setup.exe /s"); quotes allowed */
            PCHAR v = val;
            BOOLEAN q = *v == '"';
            if (q) v++;
            ULONG k = 0;
            while (v[k] && (q ? v[k] != '"' : v[k] != ' ') && k + 1 < sizeof(open[0])) { open[section][k] = v[k]; k++; }
            open[section][k] = 0;
        } else if (!_stricmp(key, "label") && Label && LabelSize && section == 0) {
            strncpy(Label, val, LabelSize - 1);
            Label[LabelSize - 1] = 0;
        }
    }
    ExFreePool(d);
#ifdef __x86_64__
    PCSTR pick = open[1][0] ? open[1] : open[0];      /* this is 64-bit ApexOS */
#else
    PCSTR pick = open[0];
#endif
    if (!pick[0] || strstr(pick, "..") || pick[1] == ':') return FALSE;   /* only what's on the disc itself */
    while (*pick == '\\' || *pick == '/') pick++;
    WCHAR path[200];
    path[0] = Letter; path[1] = ':'; path[2] = '\\';
    ULONG n = 3;
    for (PCSTR s = pick; *s && n + 1 < ARRAYSIZE(path); s++) path[n++] = *s == '/' ? '\\' : (UCHAR)*s;
    path[n] = 0;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, path, 0))) return FALSE;
    ZwClose(h);
    wcsncpy(Program, path, Chars - 1);
    Program[Chars - 1] = 0;
    return TRUE;
}

/* double-clicking the drive in Computer: TRUE if the disc's program was started */
BOOLEAN ShRunAutorun(WCHAR Letter)
{
    WCHAR prog[200];
    if (!ShReadAutorun(Letter, prog, ARRAYSIZE(prog), NULL, 0)) return FALSE;
    DbgPrint("AutoPlay: %c: runs %S\n", (CHAR)Letter, prog);
    ShOpenPath(NULL, prog);
    return TRUE;
}

/* ------------------------------------------------------------ AutoPlay: a disc went in */
typedef struct { WCHAR Letter; WCHAR Program[200]; CHAR Label[64]; } AUTOPLAY;
static AUTOPLAY Pending;
static BOOLEAN Asking;

static VOID Answer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    Asking = FALSE;
    if (Button == 0) { DbgPrint("AutoPlay: running %S\n", Pending.Program); ShOpenPath(NULL, Pending.Program); }
    else if (Button == 1) { WCHAR root[] = L"X:\\"; root[0] = Pending.Letter; ExplorerOpenFolder(root); }
}

static VOID RunNow(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    DbgPrint("AutoPlay: an ApexOS disc - running %S\n", Pending.Program);
    ShOpenPath(NULL, Pending.Program);
}

static VOID Ask(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Asking) return;
    Asking = TRUE;
    PCWSTR leaf = Pending.Program;
    for (PCWSTR p = Pending.Program; *p; p++) if (*p == '\\') leaf = p + 1;
    CHAR title[96], m[300], run[80];
    _snprintf(title, sizeof(title), "AutoPlay - %s (%c:)", Pending.Label[0] ? Pending.Label : "CD Drive", (CHAR)Pending.Letter);
    _snprintf(m, sizeof(m), "%s is in drive %c:. What would you like ApexOS 2003 to do?\n\nRun %S: install or start the program on the disc.\n"
              "Open folder: see the files on the disc.", Pending.Label[0] ? Pending.Label : "A disc", (CHAR)Pending.Letter, leaf);
    _snprintf(run, sizeof(run), "Run %S", leaf);
    static CHAR runText[80];
    strcpy(runText, run);
    static PCSTR b[3];
    b[0] = runText; b[1] = "Open folder"; b[2] = "Do nothing";
    ShMessageBox(NULL, title, m, MB_ICON_QUESTION, b, 3, 0, 2, Answer, NULL);
}

/* every two seconds: which CD drives have a disc, and is it a new one? */
static VOID Watch(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ULONG serial[26];
    BOOLEAN first = TRUE;
    memset(serial, 0, sizeof(serial));
    for (;;) {
        for (WCHAR l = 'A'; l <= 'Z'; l++) {
            if (IoQueryDriveKind(l) != DRIVE_KIND_CDROM) { serial[l - 'A'] = 0; continue; }
            WCHAR root[] = L"X:\\";
            root[0] = l;
            HANDLE h;
            ULONG now = 0;
            if (NT_SUCCESS(ZwOpenFile(&h, root, FILE_DIRECTORY_FILE))) {
                FILE_FS_VOLUME_INFORMATION vi;
                now = NT_SUCCESS(ZwQueryVolumeInformationFile(h, &vi, sizeof(vi), FileFsVolumeInformation)) ? vi.VolumeSerialNumber | 1 : 1;
                ZwClose(h);
            }
            if (now && now != serial[l - 'A'] && !first && !Asking) {
                AUTOPLAY a;
                memset(&a, 0, sizeof(a));
                a.Letter = l;
                if (ShReadAutorun(l, a.Program, ARRAYSIZE(a.Program), a.Label, sizeof(a.Label))) {
                    DbgPrint("AutoPlay: a disc in %c: (%s) wants %S\n", (CHAR)l, a.Label, a.Program);
                    Pending = a;
                    WCHAR k[] = L"X:\\APEX\\SYSTEM32\\APEXKRNL.EXE";
                    k[0] = l;
                    HANDLE kh;
                    BOOLEAN apexDisc = NT_SUCCESS(ZwOpenFile(&kh, k, 0));      /* an ApexOS disc: its Setup opens at once, as Windows Setup's did */
                    if (apexDisc) ZwClose(kh);
                    ShRunOnDesktop(apexDisc ? RunNow : Ask, NULL);
                }
            }
            serial[l - 'A'] = now;
        }
        first = FALSE;
        KeSleepMs(2000);
    }
}

VOID AutoPlayInitialize(VOID)
{
    PsCreateSystemThread(NULL, Watch, NULL, 8, "AutoPlay");
}
