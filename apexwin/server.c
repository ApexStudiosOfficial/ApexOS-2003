/*
 * server.c - ApexOS Server: its roles and Server Manager.
 *
 *   File Server              shared folders, over the Apex Server Protocol (TCP 4040, asp.h):
 *                            Apex Server Connect on a Workstation browses, downloads, uploads
 *   Web Server               a static web site (HTTP, port 80) from C:\Inetpub\wwwroot
 *   Remote Administration    the SysAdmin Console on a Workstation: the server's state, its
 *                            event log, who's connected, roles on and off, restart, shut down
 *
 * The roles run on threads of their own (a listener, and one thread per connection) and start
 * when ApexOS Server starts. C:\ApexOS\SrvRoles.ini keeps which roles are on and the shares:
 *
 *   [Roles]                  [Shares]                          [Web]
 *   Files=1                  Public=C:\Shares\Public           Root=C:\Inetpub\wwwroot
 *   Web=1
 *   Admin=1
 *
 * Server Manager (Control Panel, and the Start menu) shows all of it and changes it.
 */
#include "asp.h"

SHWINDOW ServerManagerWindow;

#define MAX_SHARES      12
#define MAX_SESSIONS    16
#define MAX_ACTIVITY    64
#define SERVER_INI      L"C:\\ApexOS\\SrvRoles.ini"

enum { ROLE_FILES, ROLE_WEB, ROLE_ADMIN, ROLE_COUNT };
static const PCSTR RoleNames[ROLE_COUNT] = { "File Server", "Web Server", "Remote Administration" };
static const PCSTR RoleKeys[ROLE_COUNT] = { "Files", "Web", "Admin" };
static const PCSTR RoleText[ROLE_COUNT] = {
    "Shared folders for the computers on your network (Apex Server Connect, port 4040)",
    "Your web site, from C:\\Inetpub\\wwwroot (HTTP, port 80)",
    "Lets the SysAdmin Console look after this server from a Workstation (port 4040)",
};

typedef struct _SHARE { CHAR Name[32]; WCHAR Path[200]; } SHARE;
typedef struct _SESSION {
    BOOLEAN Used;
    BOOLEAN Web;
    ULONG Address;
    CHAR User[32];
    BOOLEAN Admin;
    ULONGLONG Since;
    ULONG Requests;
    PNET_SOCKET Sock;
} SESSION;

static volatile BOOLEAN RoleOn[ROLE_COUNT];
static volatile BOOLEAN AspRunning, WebRunning;
static volatile BOOLEAN Dirty;
static SHARE Shares[MAX_SHARES];
static ULONG ShareCount;
static WCHAR WebRoot[200] = L"C:\\Inetpub\\wwwroot";
static SESSION Sessions[MAX_SESSIONS];
static FAST_MUTEX Lock;
static BOOLEAN Loaded;
static CHAR Activity[MAX_ACTIVITY][120];
static ULONG ActivityCount;             /* ever: the newest is (count - 1) % MAX */
static ULONG ServedFiles, ServedPages;
static ULONGLONG BytesOut, BytesIn;
static CHAR AspError[120], WebError[120];

/* ================================================================ helpers */
static ULONG Widen(PWCHAR Out, ULONG Chars, PCSTR In)
{
    ULONG n = 0;
    for (const UCHAR *p = (const UCHAR *)In; *p && n + 1 < Chars;) {
        ULONG c = *p++;
        if (c >= 0xE0 && p[0] && p[1]) { c = ((c & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; }
        else if (c >= 0xC0 && p[0]) { c = ((c & 0x1F) << 6) | (p[0] & 0x3F); p++; }
        Out[n++] = (WCHAR)c;
    }
    Out[n] = 0;
    return n;
}

static VOID Narrow(PCHAR Out, ULONG Size, PCWSTR In) { ShUtf16ToUtf8(Out, Size, In, (ULONG)wcslen(In)); }

static ULONGLONG ParseU64(PCSTR p)
{
    ULONGLONG v = 0;
    while (*p == ' ') p++;
    while (*p >= '0' && *p <= '9') v = v * 10 + (ULONG)(*p++ - '0');
    return v;
}

static VOID Log(UCHAR Level, PCSTR Format, ...)
{
    CHAR b[120];
    va_list ap;
    va_start(ap, Format);
    _vsnprintf(b, sizeof(b), Format, ap);
    va_end(ap);
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    TIME_FIELDS tf;
    RtlTimeToTimeFields(&now, &tf);
    ExAcquireFastMutex(&Lock);
    _snprintf(Activity[ActivityCount % MAX_ACTIVITY], sizeof(Activity[0]), "%02u:%02u:%02u  %s", tf.Hour, tf.Minute, tf.Second, b);
    ActivityCount++;
    ExReleaseFastMutex(&Lock);
    UNREFERENCED_PARAMETER(Level);
    DbgPrint("Server: %s\n", b);              /* the event log gets it too (Event Viewer, SysAdmin Console) */
    Dirty = TRUE;
}

static VOID EnsureDir(PCWSTR Path)
{
    /* each level, so C:\Shares\Public works on a new disk */
    WCHAR b[260];
    ULONG n = (ULONG)wcslen(Path);
    if (n >= ARRAYSIZE(b)) return;
    for (ULONG i = 3; i <= n; i++) {
        if (i < n && Path[i] != L'\\') continue;
        memcpy(b, Path, i * 2);
        b[i] = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, b, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    }
}

static BOOLEAN Exists(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, 0)) && !NT_SUCCESS(ZwOpenFile(&h, Path, FILE_DIRECTORY_FILE))) return FALSE;
    ZwClose(h);
    return TRUE;
}

/* ================================================================ server.ini */
static VOID SaveConfig(VOID)
{
    CHAR b[4096];
    ULONG n = (ULONG)_snprintf(b, sizeof(b), "[Roles]\r\n");
    for (int r = 0; r < ROLE_COUNT; r++) n += (ULONG)_snprintf(b + n, sizeof(b) - n, "%s=%u\r\n", RoleKeys[r], RoleOn[r] ? 1 : 0);
    n += (ULONG)_snprintf(b + n, sizeof(b) - n, "\r\n[Shares]\r\n");
    for (ULONG i = 0; i < ShareCount; i++) {
        CHAR p[260];
        Narrow(p, sizeof(p), Shares[i].Path);
        n += (ULONG)_snprintf(b + n, sizeof(b) - n, "%s=%s\r\n", Shares[i].Name, p);
    }
    CHAR w[260];
    Narrow(w, sizeof(w), WebRoot);
    n += (ULONG)_snprintf(b + n, sizeof(b) - n, "\r\n[Web]\r\nRoot=%s\r\n", w);
    IoWriteWholeFile(SERVER_INI, b, n);
}

static const CHAR DefaultPage[] =
    "<!DOCTYPE html>\r\n<html><head><title>ApexOS 2003 Server</title>\r\n"
    "<style>body{font-family:sans-serif;background:#eef4fb;color:#18202c;margin:0}"
    "header{background:linear-gradient(#2d6fc4,#1b4f96);color:white;padding:28px 40px}"
    "h1{margin:0;font-size:30px}main{padding:24px 40px;max-width:720px}"
    "code{background:#dde7f3;padding:1px 5px}</style></head>\r\n"
    "<body><header><h1>It works!</h1><p>This web site is served by ApexOS 2003 Server.</p></header>\r\n"
    "<main><p>This is the default page of the <b>Web Server</b> role. Put your own site in "
    "<code>C:\\Inetpub\\wwwroot</code> on the server: <code>index.htm</code> is the home page.</p>\r\n"
    "<p>Server Manager turns the role on and off, and shows who's visiting.</p></main></body></html>\r\n";

static VOID LoadConfig(VOID)
{
    PCHAR d = NULL;
    ULONG len = 0;
    ShareCount = 0;
    BOOLEAN have = NT_SUCCESS(IoReadWholeFile(SERVER_INI, (PVOID *)&d, &len));
    if (!have) {
        /* first start: every role on, a Public share, and a home page */
        for (int r = 0; r < ROLE_COUNT; r++) RoleOn[r] = TRUE;
        strcpy(Shares[0].Name, "Public");
        wcscpy(Shares[0].Path, L"C:\\Shares\\Public");
        ShareCount = 1;
        EnsureDir(Shares[0].Path);
        static const CHAR readme[] = "This is the Public share on ApexOS 2003 Server.\r\n\r\nEveryone who signs in from Apex Server Connect can open, add and change the files here.\r\n";
        IoWriteWholeFile(L"C:\\Shares\\Public\\Welcome.txt", (PVOID)readme, sizeof(readme) - 1);
        EnsureDir(WebRoot);
        if (!Exists(L"C:\\Inetpub\\wwwroot\\index.htm"))
            IoWriteWholeFile(L"C:\\Inetpub\\wwwroot\\index.htm", (PVOID)DefaultPage, sizeof(DefaultPage) - 1);
        SaveConfig();
        return;
    }
    CHAR sect[16] = "";
    for (ULONG i = 0; i < len;) {
        CHAR line[300];
        ULONG n = 0;
        while (i < len && d[i] != '\n') { if (d[i] != '\r' && n + 1 < sizeof(line)) line[n++] = d[i]; i++; }
        i++;
        line[n] = 0;
        if (line[0] == '[') { strncpy(sect, line + 1, sizeof(sect) - 1); PCHAR e = strchr(sect, ']'); if (e) *e = 0; continue; }
        PCHAR eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (!_stricmp(sect, "Roles")) {
            for (int r = 0; r < ROLE_COUNT; r++) if (!_stricmp(line, RoleKeys[r])) RoleOn[r] = eq[1] == '1';
        } else if (!_stricmp(sect, "Shares") && ShareCount < MAX_SHARES && line[0]) {
            strncpy(Shares[ShareCount].Name, line, sizeof(Shares[0].Name) - 1);
            Widen(Shares[ShareCount].Path, ARRAYSIZE(Shares[0].Path), eq + 1);
            ShareCount++;
        } else if (!_stricmp(sect, "Web") && !_stricmp(line, "Root") && eq[1]) {
            Widen(WebRoot, ARRAYSIZE(WebRoot), eq + 1);
        }
    }
    ExFreePool(d);
}

/* ================================================================ sessions */
static int SessionBegin(PNET_SOCKET Sock, ULONG Address, BOOLEAN Web)
{
    int s = -1;
    ExAcquireFastMutex(&Lock);
    for (int i = 0; i < MAX_SESSIONS; i++) if (!Sessions[i].Used) { s = i; break; }
    if (s >= 0) {
        memset(&Sessions[s], 0, sizeof(SESSION));
        Sessions[s].Used = TRUE;
        Sessions[s].Web = Web;
        Sessions[s].Address = Address;
        Sessions[s].Sock = Sock;
        Sessions[s].Since = KeQueryTickCount();
        strcpy(Sessions[s].User, Web ? "(web visitor)" : "(signing in)");
    }
    ExReleaseFastMutex(&Lock);
    Dirty = TRUE;
    return s;
}

static VOID SessionEnd(int s)
{
    ExAcquireFastMutex(&Lock);
    Sessions[s].Used = FALSE;
    ExReleaseFastMutex(&Lock);
    Dirty = TRUE;
}

static ULONG SessionCount(BOOLEAN Web)
{
    ULONG n = 0;
    for (int i = 0; i < MAX_SESSIONS; i++) if (Sessions[i].Used && Sessions[i].Web == Web) n++;
    return n;
}

/* ================================================================ the Apex Server Protocol */
/* "/Share/folder/file" -> C:\Shares\Share\folder\file; FALSE for unknown shares and ".." */
static BOOLEAN MapPath(PCSTR In, PWCHAR Out, ULONG Chars, BOOLEAN *IsShareRoot)
{
    while (*In == '/' || *In == '\\') In++;
    CHAR name[32];
    ULONG n = 0;
    while (*In && *In != '/' && *In != '\\' && n + 1 < sizeof(name)) name[n++] = *In++;
    name[n] = 0;
    int sh = -1;
    for (ULONG i = 0; i < ShareCount; i++) if (!_stricmp(Shares[i].Name, name)) { sh = (int)i; break; }
    if (sh < 0) return FALSE;
    WCHAR rest[260];
    Widen(rest, ARRAYSIZE(rest), In);
    for (PWCHAR p = rest; *p; p++) {
        if (*p == L'/') *p = L'\\';
        if (*p == L':' || *p == L'*' || *p == L'?') return FALSE;
    }
    /* no ".." anywhere: nothing outside the share */
    for (PWCHAR p = rest; *p; p++) if (p[0] == L'.' && p[1] == L'.' && (p == rest || p[-1] == L'\\')) return FALSE;
    ULONG rl = (ULONG)wcslen(rest);
    while (rl && rest[rl - 1] == L'\\') rest[--rl] = 0;
    _snwprintf(Out, Chars, L"%s%s", Shares[sh].Path, rest);
    if (IsShareRoot) *IsShareRoot = rl == 0;
    return TRUE;
}

static VOID CmdList(ASP_LINK *l, PCWSTR Dir)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Dir, FILE_DIRECTORY_FILE))) { AspSend(l, "-ERR That folder doesn't exist."); return; }
    static const ULONG cap = 400;
    PCHAR out = ExAllocatePoolWithTag(NonPagedPool, cap * 200, 'vrsA');
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'vrsA');
    ULONG count = 0;
    BOOLEAN restart = TRUE;
    ULONG got;
    while (out && buf && count < cap && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            WCHAR nm[130];
            ULONG nl = MIN(d->FileNameLength / 2, 129u);
            memcpy(nm, d->FileName, nl * 2);
            nm[nl] = 0;
            if (wcscmp(nm, L".") && wcscmp(nm, L"..") && count < cap) {
                CHAR u[200];
                Narrow(u, sizeof(u), nm);
                _snprintf(out + count * 200, 200, "%c|%s|%I64u|%I64u", (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 'D' : 'F', u,
                          (ULONGLONG)d->EndOfFile.QuadPart, (ULONGLONG)d->LastWriteTime.QuadPart);
                count++;
            }
            if (!d->NextEntryOffset) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    ZwClose(h);
    AspSend(l, "+OK %u lines", count);
    for (ULONG i = 0; i < count; i++) AspSend(l, "%s", out + i * 200);
    if (out) ExFreePool(out);
    if (buf) ExFreePool(buf);
}

static VOID AddInfo(PCHAR b, ULONG *n, ULONG Size, PCSTR Key, PCSTR Value) { *n += (ULONG)_snprintf(b + *n, Size - *n, "%s=%s\n", Key, Value); }

static VOID CmdInfo(ASP_LINK *l)
{
    CHAR b[1200], v[96];
    ULONG n = 0, lines = 0;
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    AddInfo(b, &n, sizeof(b), "Name", ShComputerName); lines++;
    AddInfo(b, &n, sizeof(b), "Edition", ShEditionName()); lines++;
    AddInfo(b, &n, sizeof(b), "Version", "ApexOS 2003 Milestone " APEX_MILESTONE_STR); lines++;
    if (nc.Configured) NetFormatAddress(nc.Address, v); else strcpy(v, "(no network address)");
    AddInfo(b, &n, sizeof(b), "Address", v); lines++;
    ULONG up = (ULONG)(KeQueryTickCount() / 1000);
    _snprintf(v, sizeof(v), "%u h %u min", up / 3600, (up / 60) % 60);
    AddInfo(b, &n, sizeof(b), "Uptime", v); lines++;
    _snprintf(v, sizeof(v), "%u MB free of %u MB", MmStatistics.FreePages / 256, MmStatistics.TotalPages / 256);
    AddInfo(b, &n, sizeof(b), "Memory", v); lines++;
    for (int r = 0; r < ROLE_COUNT; r++) { AddInfo(b, &n, sizeof(b), RoleKeys[r], RoleOn[r] ? "on" : "off"); lines++; }
    _snprintf(v, sizeof(v), "%u", ShareCount);
    AddInfo(b, &n, sizeof(b), "Shares", v); lines++;
    _snprintf(v, sizeof(v), "%u connected, %u web visitors", SessionCount(FALSE), SessionCount(TRUE));
    AddInfo(b, &n, sizeof(b), "Sessions", v); lines++;
    _snprintf(v, sizeof(v), "%u file%s and %u web page%s sent", ServedFiles, ServedFiles == 1 ? "" : "s", ServedPages, ServedPages == 1 ? "" : "s");
    AddInfo(b, &n, sizeof(b), "Served", v); lines++;
    AspSend(l, "+OK %u lines", lines);
    AspSendBytes(l, b, n);
}

typedef struct _DESK_MSG { CHAR Title[80]; CHAR Text[200]; BOOLEAN Restart, Power; } DESK_MSG;
static DESK_MSG PendingMsg;
static VOID OnDesktop(PVOID Ctx)
{
    DESK_MSG *m = Ctx;
    if (m->Power) ShExitWindows(m->Restart);
    else ShNotify(m->Title, m->Text);
}

static VOID AspSession(PVOID Ctx)
{
    int s = (int)(ULONG_PTR)Ctx;
    ASP_LINK *l = ExAllocatePoolZero(NonPagedPool, sizeof(ASP_LINK), 'vrsA');
    CHAR addr[16], line[600];
    NetFormatAddress(Sessions[s].Address, addr);
    if (!l) { NetTcpClose(Sessions[s].Sock); SessionEnd(s); PsTerminateSystemThread(STATUS_SUCCESS); }
    l->Sock = Sessions[s].Sock;
    AspSend(l, "+OK ApexOS 2003 Server %s (Apex Server Protocol 1)", ShComputerName);
    int account = -2;            /* -2: not signed in */
    while (AspReadLine(l, line, sizeof(line), 10 * 60 * 1000)) {
        PCHAR arg = strchr(line, ' ');
        if (arg) { *arg++ = 0; while (*arg == ' ') arg++; } else arg = line + strlen(line);
        Sessions[s].Requests++;
        Dirty = TRUE;
        BOOLEAN admin = account != -2 && Sessions[s].Admin;
        if (!_stricmp(line, "QUIT")) { AspSend(l, "+OK Goodbye"); break; }
        if (!_stricmp(line, "HELLO")) { AspSend(l, "+OK ApexOS 2003 Server %s", ShComputerName); continue; }
        if (!_stricmp(line, "LOGIN")) {
            PCHAR bar = strchr(arg, '|');
            PCSTR pw = bar ? bar + 1 : "";
            if (bar) *bar = 0;
            if (!strcmp(pw, "-")) pw = "";
            int i = ShFindAccount(arg);
            BOOLEAN ok = i >= 0 && (ShAccountHasPassword(i) ? ShCheckPassword(i, pw) : pw[0] == 0);
            if (!ShAccountCount && !_stricmp(arg, "Administrator")) { ok = TRUE; i = -1; }
            if (!ok) {
                Log(KD_EVENT_WARNING, "Sign-in refused for \"%s\" from %s", arg, addr);
                AspSend(l, "-ERR The user name or password is incorrect.");
                continue;
            }
            account = i;
            strncpy(Sessions[s].User, i >= 0 ? ShAccounts[i].Name : arg, sizeof(Sessions[s].User) - 1);
            Sessions[s].Admin = i < 0 || ShAccounts[i].Admin;
            Log(KD_EVENT_INFO, "%s signed in from %s", Sessions[s].User, addr);
            AspSend(l, "+OK Welcome, %s (%s)", Sessions[s].User, Sessions[s].Admin ? "administrator" : "standard user");
            continue;
        }
        if (account == -2) { AspSend(l, "-ERR Sign in first."); continue; }

        BOOLEAN files = !_stricmp(line, "SHARES") || !_stricmp(line, "LIST") || !_stricmp(line, "GET") || !_stricmp(line, "PUT") ||
                        !_stricmp(line, "MKDIR") || !_stricmp(line, "DELETE");
        if (files && !RoleOn[ROLE_FILES]) { AspSend(l, "-ERR The File Server role is off on this server."); continue; }
        if (!files && !RoleOn[ROLE_ADMIN]) { AspSend(l, "-ERR Remote Administration is off on this server."); continue; }

        if (!_stricmp(line, "SHARES")) {
            AspSend(l, "+OK %u lines", ShareCount);
            for (ULONG i = 0; i < ShareCount; i++) {
                CHAR p[200];
                Narrow(p, sizeof(p), Shares[i].Path);
                AspSend(l, "%s|%s", Shares[i].Name, p);
            }
        } else if (!_stricmp(line, "LIST")) {
            WCHAR p[300];
            if (!MapPath(arg, p, ARRAYSIZE(p), NULL)) AspSend(l, "-ERR There's no such share.");
            else CmdList(l, p);
        } else if (!_stricmp(line, "GET")) {
            WCHAR p[300];
            PVOID data = NULL;
            ULONG size = 0;
            if (!MapPath(arg, p, ARRAYSIZE(p), NULL)) AspSend(l, "-ERR There's no such share.");
            else if (!NT_SUCCESS(IoReadWholeFile(p, &data, &size))) AspSend(l, "-ERR The file can't be read.");
            else if (size > ASP_MAX_FILE) { ExFreePool(data); AspSend(l, "-ERR The file is larger than 16 MB."); }
            else {
                AspSend(l, "+OK %u bytes", size);
                AspSendBytes(l, data, size);
                ExFreePool(data);
                ServedFiles++;
                BytesOut += size;
                Log(KD_EVENT_INFO, "%s downloaded %s", Sessions[s].User, arg);
            }
        } else if (!_stricmp(line, "PUT")) {
            PCHAR sp = strrchr(arg, ' ');
            ULONG size = sp ? (ULONG)ParseU64(sp + 1) : 0;
            if (sp) *sp = 0;
            WCHAR p[300];
            BOOLEAN root;
            if (!sp || !MapPath(arg, p, ARRAYSIZE(p), &root) || root) { AspSend(l, "-ERR Where should the file go?"); continue; }
            if (size > ASP_MAX_FILE) { AspSend(l, "-ERR Files up to 16 MB can be uploaded."); continue; }
            PVOID data = ExAllocatePoolWithTag(NonPagedPool, size ? size : 1, 'vrsA');
            if (!data) { AspSend(l, "-ERR The server is out of memory."); continue; }
            AspSend(l, "+OK Send %u bytes", size);
            if (!AspReadBytes(l, data, size, 30000)) { ExFreePool(data); break; }
            NTSTATUS st = IoWriteWholeFile(p, data, size);
            ExFreePool(data);
            BytesIn += size;
            if (NT_SUCCESS(st)) { AspSend(l, "+OK Saved"); Log(KD_EVENT_INFO, "%s uploaded %s", Sessions[s].User, arg); ShFilesChanged(); }
            else { CHAR why[96]; ShStatusText(st, why, sizeof(why)); AspSend(l, "-ERR It couldn't be saved: %s", why); }
        } else if (!_stricmp(line, "MKDIR")) {
            WCHAR p[300];
            BOOLEAN root;
            HANDLE h;
            if (!MapPath(arg, p, ARRAYSIZE(p), &root) || root) AspSend(l, "-ERR That isn't a place for a folder.");
            else if (!NT_SUCCESS(ZwCreateFile(&h, p, FILE_CREATE, FILE_DIRECTORY_FILE, 0, NULL))) AspSend(l, "-ERR The folder couldn't be made (is the name taken?).");
            else { ZwClose(h); AspSend(l, "+OK Made"); Log(KD_EVENT_INFO, "%s made the folder %s", Sessions[s].User, arg); ShFilesChanged(); }
        } else if (!_stricmp(line, "DELETE")) {
            WCHAR p[300];
            BOOLEAN root;
            if (!MapPath(arg, p, ARRAYSIZE(p), &root) || root) AspSend(l, "-ERR That can't be deleted.");
            else if (!NT_SUCCESS(ShDeleteTree(p))) AspSend(l, "-ERR It couldn't be deleted.");
            else { AspSend(l, "+OK Deleted"); Log(KD_EVENT_INFO, "%s deleted %s", Sessions[s].User, arg); ShFilesChanged(); }
        } else if (!_stricmp(line, "INFO")) {
            CmdInfo(l);
        } else if (!_stricmp(line, "EVENTS")) {
            ULONG want = (ULONG)ParseU64(arg);
            if (!want || want > 200) want = 50;
            KD_EVENT *ev = ExAllocatePoolWithTag(NonPagedPool, sizeof(KD_EVENT) * want, 'vrsA');
            ULONG n = ev ? KdReadEvents(ev, want) : 0;
            AspSend(l, "+OK %u lines", n);
            for (ULONG i = 0; i < n; i++)
                AspSend(l, "%u|%I64u|%s|%s", ev[i].Level, ev[i].TimeMs, ev[i].Source, ev[i].Text);
            if (ev) ExFreePool(ev);
        } else if (!_stricmp(line, "SESSIONS")) {
            CHAR rows[MAX_SESSIONS][120];
            ULONG n = 0;
            ULONGLONG now = KeQueryTickCount();
            ExAcquireFastMutex(&Lock);
            for (int i = 0; i < MAX_SESSIONS; i++) if (Sessions[i].Used) {
                CHAR a[16];
                NetFormatAddress(Sessions[i].Address, a);
                _snprintf(rows[n++], 120, "%s|%s|%u|%u|%s", a, Sessions[i].User, (ULONG)((now - Sessions[i].Since) / 1000),
                          Sessions[i].Requests, Sessions[i].Web ? "Web" : "Apex Server Protocol");
            }
            ExReleaseFastMutex(&Lock);
            AspSend(l, "+OK %u lines", n);
            for (ULONG i = 0; i < n; i++) AspSend(l, "%s", rows[i]);
        } else if (!_stricmp(line, "MESSAGE")) {
            _snprintf(PendingMsg.Title, sizeof(PendingMsg.Title), "Message from %s", Sessions[s].User);
            strncpy(PendingMsg.Text, arg, sizeof(PendingMsg.Text) - 1);
            PendingMsg.Power = FALSE;
            ShRunOnDesktop(OnDesktop, &PendingMsg);
            Log(KD_EVENT_INFO, "%s sent a message: %s", Sessions[s].User, arg);
            AspSend(l, "+OK Shown on the server's screen");
        } else if (!admin) {
            AspSend(l, "-ERR Only an administrator can do that.");
        } else if (!_stricmp(line, "ROLE")) {
            PCHAR sp = strchr(arg, ' ');
            int r = -1;
            if (sp) *sp++ = 0;
            for (int i = 0; i < ROLE_COUNT; i++) if (!_stricmp(arg, RoleKeys[i])) r = i;
            if (r < 0 || !sp) { AspSend(l, "-ERR Which role? files, web or admin, then on or off."); continue; }
            BOOLEAN on = !_stricmp(sp, "on");
            RoleOn[r] = on;
            SaveConfig();
            ServerStartRoles();
            Log(KD_EVENT_INFO, "%s turned %s %s", Sessions[s].User, RoleNames[r], on ? "on" : "off");
            AspSend(l, "+OK %s is %s", RoleNames[r], on ? "on" : "off");
        } else if (!_stricmp(line, "RESTART") || !_stricmp(line, "SHUTDOWN")) {
            BOOLEAN restart = !_stricmp(line, "RESTART");
            Log(KD_EVENT_WARNING, "%s asked the server to %s", Sessions[s].User, restart ? "restart" : "shut down");
            AspSend(l, "+OK The server is %s", restart ? "restarting" : "shutting down");
            PendingMsg.Power = TRUE;
            PendingMsg.Restart = restart;
            ShRunOnDesktop(OnDesktop, &PendingMsg);
        } else {
            AspSend(l, "-ERR Unknown command.");
        }
    }
    if (account != -2) Log(KD_EVENT_INFO, "%s (%s) disconnected", Sessions[s].User, addr);
    NetTcpClose(l->Sock);
    ExFreePool(l);
    SessionEnd(s);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ================================================================ the web server */
static PCSTR ContentType(PCWSTR Path)
{
    PCWSTR dot = wcsrchr(Path, L'.');
    static const struct { PCWSTR Ext; PCSTR Type; } t[] = {
        { L".htm", "text/html" }, { L".html", "text/html" }, { L".css", "text/css" }, { L".js", "text/javascript" },
        { L".txt", "text/plain" }, { L".png", "image/png" }, { L".jpg", "image/jpeg" }, { L".jpeg", "image/jpeg" },
        { L".gif", "image/gif" }, { L".bmp", "image/bmp" }, { L".svg", "image/svg+xml" }, { L".ico", "image/x-icon" },
        { L".json", "application/json" }, { L".wav", "audio/wav" }, { L".mp3", "audio/mpeg" },
    };
    if (dot) for (ULONG i = 0; i < ARRAYSIZE(t); i++) if (!_wcsicmp(dot, t[i].Ext)) return t[i].Type;
    return "application/octet-stream";
}

static VOID WebReply(PNET_SOCKET k, ULONG Code, PCSTR Reason, PCSTR Type, const VOID *Body, ULONG Len, BOOLEAN Head)
{
    CHAR h[300];
    int n = _snprintf(h, sizeof(h), "HTTP/1.0 %u %s\r\nServer: ApexOS-Server/17\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
                      Code, Reason, Type, Len);
    NetTcpSend(k, h, (ULONG)n, 15000);
    if (!Head && Len) NetTcpSend(k, Body, Len, 30000);
    BytesOut += Len;
}

static VOID WebSession(PVOID Ctx)
{
    int s = (int)(ULONG_PTR)Ctx;
    PNET_SOCKET k = Sessions[s].Sock;
    CHAR req[2048], addr[16];
    ULONG n = 0;
    NetFormatAddress(Sessions[s].Address, addr);
    /* the request line and headers, up to the blank line */
    while (n < sizeof(req) - 1) {
        ULONG got = 0;
        if (!NT_SUCCESS(NetTcpRecv(k, req + n, sizeof(req) - 1 - n, &got, 10000)) || !got) break;
        n += got;
        req[n] = 0;
        if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n")) break;
    }
    req[n] = 0;
    PCHAR sp1 = strchr(req, ' '), sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
    if (sp1 && sp2) {
        *sp1 = 0; *sp2 = 0;
        PCSTR method = req;
        PCHAR url = sp1 + 1;
        PCHAR q = strchr(url, '?');
        if (q) *q = 0;
        BOOLEAN head = !strcmp(method, "HEAD");
        Sessions[s].Requests++;
        if (strcmp(method, "GET") && !head) {
            static const CHAR m[] = "<h1>405 Method Not Allowed</h1>";
            WebReply(k, 405, "Method Not Allowed", "text/html", m, sizeof(m) - 1, FALSE);
        } else {
            /* %20 and friends */
            CHAR path[512];
            ULONG pn = 0;
            for (PCSTR p = url; *p && pn + 1 < sizeof(path); p++) {
                if (*p == '%' && p[1] && p[2]) {
                    CHAR hx[3] = { p[1], p[2], 0 };
                    ULONG v = 0;
                    for (int i = 0; i < 2; i++) v = v * 16 + (ULONG)(hx[i] >= 'a' ? hx[i] - 'a' + 10 : hx[i] >= 'A' ? hx[i] - 'A' + 10 : hx[i] - '0');
                    path[pn++] = (CHAR)v;
                    p += 2;
                } else path[pn++] = *p == '/' ? '\\' : *p;
            }
            path[pn] = 0;
            WCHAR full[400], wp[300];
            Widen(wp, ARRAYSIZE(wp), path);
            BOOLEAN bad = wcschr(wp, L':') != NULL;
            for (PWCHAR q = wp; *q; q++) if (q[0] == L'.' && q[1] == L'.') bad = TRUE;
            _snwprintf(full, ARRAYSIZE(full), L"%s%s", WebRoot, wp);
            ULONG fl = (ULONG)wcslen(full);
            HANDLE h;
            if (!bad && fl && (full[fl - 1] == L'\\' || NT_SUCCESS(ZwOpenFile(&h, full, FILE_DIRECTORY_FILE)))) {
                if (full[fl - 1] != L'\\') { ZwClose(h); wcscat(full, L"\\"); }
                WCHAR idx[420];
                _snwprintf(idx, ARRAYSIZE(idx), L"%sindex.htm", full);
                if (!Exists(idx)) _snwprintf(idx, ARRAYSIZE(idx), L"%sindex.html", full);
                wcscpy(full, idx);
            }
            PVOID data = NULL;
            ULONG size = 0;
            if (!bad && NT_SUCCESS(IoReadWholeFile(full, &data, &size))) {
                WebReply(k, 200, "OK", ContentType(full), data, size, head);
                ExFreePool(data);
                ServedPages++;
                Log(KD_EVENT_INFO, "Web: %s %s from %s (200)", method, url, addr);
            } else {
                static const CHAR nf[] = "<html><head><title>Not found</title></head><body style=\"font-family:sans-serif\">"
                                         "<h1>404 Not Found</h1><p>There's no page here on this ApexOS 2003 Server.</p></body></html>";
                WebReply(k, 404, "Not Found", "text/html", nf, sizeof(nf) - 1, head);
                Log(KD_EVENT_WARNING, "Web: %s %s from %s (404)", method, url, addr);
            }
        }
    }
    NetTcpClose(k);
    SessionEnd(s);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ================================================================ the listeners */
static BOOLEAN AspWanted(VOID) { return RoleOn[ROLE_FILES] || RoleOn[ROLE_ADMIN]; }
static BOOLEAN WebWanted(VOID) { return RoleOn[ROLE_WEB]; }

static VOID Listener(PVOID Ctx)
{
    BOOLEAN web = Ctx != NULL;
    USHORT port = web ? 80 : ASP_PORT;
    PNET_LISTENER ls;
    NTSTATUS st = NetTcpListen(port, &ls);
    PCHAR err = web ? WebError : AspError;
    if (!NT_SUCCESS(st)) {
        _snprintf(err, 120, "Port %u couldn't be opened (0x%08X).", port, st);
        Log(KD_EVENT_ERROR, "%s", err);
        if (web) WebRunning = FALSE; else AspRunning = FALSE;
        PsTerminateSystemThread(st);
    }
    err[0] = 0;
    Log(KD_EVENT_INFO, "Listening on port %u (%s)", port, web ? "Web Server" : "Apex Server Protocol");
    for (;;) {
        if (!(web ? WebWanted() : AspWanted())) break;
        PNET_SOCKET k;
        ULONG from = 0;
        if (!NT_SUCCESS(NetTcpAccept(ls, 500, &k, &from))) continue;
        int s = SessionBegin(k, from, web);
        if (s < 0) { NetTcpAbort(k); NetTcpClose(k); continue; }
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, web ? WebSession : AspSession, (PVOID)(ULONG_PTR)s, 8, web ? "WebSession" : "AspSession"))) {
            NetTcpClose(k);
            SessionEnd(s);
        }
    }
    NetTcpStopListening(ls);
    Log(KD_EVENT_INFO, "Stopped listening on port %u", port);
    if (web) WebRunning = FALSE; else AspRunning = FALSE;
    Dirty = TRUE;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

VOID ServerStartRoles(VOID)
{
    if (!ShEditionHas(FEAT_SERVER)) return;
    if (!Loaded) { LoadConfig(); Loaded = TRUE; DbgPrint("Server: %u shares; File Server %s, Web Server %s, Remote Administration %s\n", ShareCount,
                                                         RoleOn[0] ? "on" : "off", RoleOn[1] ? "on" : "off", RoleOn[2] ? "on" : "off"); }
    if (AspWanted() && !AspRunning) {
        AspRunning = TRUE;
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, Listener, NULL, 9, "AspListener"))) AspRunning = FALSE;
    }
    if (WebWanted() && !WebRunning) {
        WebRunning = TRUE;
        if (!NT_SUCCESS(PsCreateSystemThread(NULL, Listener, (PVOID)1, 9, "WebListener"))) WebRunning = FALSE;
    }
    Dirty = TRUE;
}

/* ================================================================ Server Manager */
enum { PG_DASH, PG_SHARES, PG_WEB, PG_ACTIVITY, PG_COUNT };
static const PCSTR PageNames[PG_COUNT] = { "Dashboard", "File Shares", "Web Server", "Sessions and Activity" };
static ULONG Page;
static LONG ShareSel = -1;

enum { EL_PAGE = EL_FIRST, EL_ROLE = 30, EL_BTN = 40, EL_SHARE = 60 };
#define NAV_W 190

static ULONG Ink = RGB(24, 32, 44), Grey = RGB(96, 110, 126), Line = RGB(214, 220, 228);

static RECT RoleBtn(RECT p, int r) { return MakeRect(p.right - 130, p.top + 84 + r * 78 + 22, 110, 28); }
static RECT PageBtn(RECT p, int i) { return MakeRect(p.left + 20 + i * 140, p.bottom - 44, 130, 28); }

static VOID Header(PSURFACE s, RECT p, PCSTR Title, PCSTR Sub)
{
    GdiGradientRect(s, MakeRect(p.left, p.top, p.right - p.left, 62), RGB(255, 255, 255), RGB(236, 244, 252));
    GdiFillRect(s, MakeRect(p.left, p.top + 61, p.right - p.left, 1), RGB(214, 226, 240));
    GdiDrawImageScaled(s, ShIcons.Server, MakeRect(p.left + 14, p.top + 11, 40, 40), 255);
    FontDraw(s, Apxw.FontUiBold, p.left + 64, p.top + 28, Title, ShColors.Heading);
    FontDrawFit(s, Apxw.FontUi, p.left + 64, p.top + 47, Sub, Grey, p.right - p.left - 80);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    Dirty = FALSE;
    GdiFillRect(s, c, RGB(250, 251, 253));
    /* the pages, down the left */
    RECT nav = MakeRect(c.left, c.top, NAV_W, c.bottom - c.top);
    GdiGradientRect(s, nav, RGB(232, 240, 250), RGB(214, 226, 242));
    GdiFillRect(s, MakeRect(c.left + NAV_W, c.top, 1, c.bottom - c.top), RGB(190, 204, 222));
    FontDraw(s, Apxw.FontUiBold, c.left + 16, c.top + 28, "Server Manager", ShColors.Heading);
    FontDraw(s, Apxw.FontUi, c.left + 16, c.top + 46, ShComputerName, Grey);
    for (int i = 0; i < PG_COUNT; i++) {
        RECT r = MakeRect(c.left + 8, c.top + 66 + i * 32, NAV_W - 16, 28);
        if ((ULONG)i == Page || w->Hot == EL_PAGE + i) ShDrawSelection(s, r, (ULONG)i == Page, w->Hot == EL_PAGE + i);
        FontDraw(s, (ULONG)i == Page ? Apxw.FontUiBold : Apxw.FontUi, r.left + 10, r.top + 19, PageNames[i], Ink);
    }
    NET_CONFIG nc;
    NetQueryConfig(&nc);
    CHAR ip[16], b[200];
    if (nc.Configured) NetFormatAddress(nc.Address, ip); else strcpy(ip, "no address");
    FontDraw(s, Apxw.FontSmall, c.left + 16, c.bottom - 34, ShEditionName(), Grey);
    _snprintf(b, sizeof(b), "Address: %s", ip);
    FontDraw(s, Apxw.FontSmall, c.left + 16, c.bottom - 18, b, Grey);

    RECT p = { c.left + NAV_W + 1, c.top, c.right, c.bottom };
    if (Page == PG_DASH) {
        _snprintf(b, sizeof(b), "%s at %s: %u connected, %u file%s and %u web page%s served", ShComputerName, ip,
                  SessionCount(FALSE), ServedFiles, ServedFiles == 1 ? "" : "s", ServedPages, ServedPages == 1 ? "" : "s");
        Header(s, p, "Roles", b);
        FontDraw(s, Apxw.FontUiBold, p.left + 20, p.top + 84, "This server's roles", ShColors.Heading);
        for (int r = 0; r < ROLE_COUNT; r++) {
            RECT card = MakeRect(p.left + 20, p.top + 96 + r * 78, p.right - p.left - 40, 68);
            GdiRoundRect(s, card, 6, RGB(255, 255, 255), RGB(246, 249, 252));
            GdiRoundFrame(s, card, 6, Line);
            BOOLEAN running = r == ROLE_WEB ? WebRunning : (AspRunning && RoleOn[r]);
            PCSTR err = r == ROLE_WEB ? WebError : AspError;
            ULONG dot = !RoleOn[r] ? RGB(170, 176, 186) : running ? RGB(46, 180, 90) : RGB(220, 70, 50);
            ShDrawStatusDot(s, card.left + 14, card.top + 14, dot);
            FontDraw(s, Apxw.FontUiBold, card.left + 32, card.top + 24, RoleNames[r], Ink);
            FontDraw(s, Apxw.FontUi, card.left + 32 + FontMeasure(Apxw.FontUiBold, RoleNames[r]) + 10, card.top + 24,
                     !RoleOn[r] ? "Off" : running ? "Running" : err[0] ? err : "Starting...", Grey);
            FontDrawFit(s, Apxw.FontUi, card.left + 32, card.top + 46, RoleText[r], Grey, card.right - card.left - 180);
            ShDrawButton(s, RoleBtn(p, r), RoleOn[r] ? "Turn off" : "Turn on", w->Hot == EL_ROLE + r, w->Pressed == EL_ROLE + r);
        }
        LONG y = p.top + 96 + ROLE_COUNT * 78 + 24;
        FontDraw(s, Apxw.FontUiBold, p.left + 20, y, "Connect from a Workstation", ShColors.Heading);
        y += 22;
        _snprintf(b, sizeof(b), "Apex Server Connect and the SysAdmin Console: server %s, with an account on this server.", ip);
        FontDrawFit(s, Apxw.FontUi, p.left + 20, y, b, Grey, p.right - p.left - 40);
        y += 20;
        _snprintf(b, sizeof(b), "Apex Thundershock: http://%s/", ip);
        FontDrawFit(s, Apxw.FontUi, p.left + 20, y, b, Grey, p.right - p.left - 40);
    } else if (Page == PG_SHARES) {
        Header(s, p, "File Shares", "Folders the computers on your network can open with Apex Server Connect");
        RECT l = MakeRect(p.left + 20, p.top + 80, p.right - p.left - 40, p.bottom - p.top - 140);
        GdiFillRect(s, l, RGB(255, 255, 255));
        GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
        GdiGradientRect(s, MakeRect(l.left + 1, l.top + 1, l.right - l.left - 2, 22), RGB(255, 255, 255), RGB(236, 240, 245));
        FontDraw(s, Apxw.FontUi, l.left + 32, l.top + 16, "Share", Ink);
        FontDraw(s, Apxw.FontUi, l.left + 200, l.top + 16, "Folder", Ink);
        for (ULONG i = 0; i < ShareCount; i++) {
            RECT r = MakeRect(l.left + 1, l.top + 24 + (LONG)i * 24, l.right - l.left - 2, 24);
            if ((LONG)i == ShareSel) ShDrawSelection(s, r, TRUE, FALSE);
            GdiDrawImage(s, ShIcons.Network16, r.left + 8, r.top + 4, 255);
            FontDraw(s, Apxw.FontUi, r.left + 31, r.top + 17, Shares[i].Name, Ink);
            CHAR pp[260];
            Narrow(pp, sizeof(pp), Shares[i].Path);
            FontDrawFit(s, Apxw.FontUi, r.left + 199, r.top + 17, pp, Grey, r.right - r.left - 210);
        }
        if (!ShareCount) FontDraw(s, Apxw.FontUi, l.left + 12, l.top + 46, "Nothing is shared. Click New share.", Grey);
        static const PCSTR names[] = { "New share...", "Stop sharing", "Open folder" };
        for (int i = 0; i < 3; i++) {
            BOOLEAN en = i == 0 || ShareSel >= 0;
            if (en) ShDrawButton(s, PageBtn(p, i), names[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
            else ShDrawFlatButton(s, PageBtn(p, i), names[i], FALSE, FALSE, FALSE);
        }
    } else if (Page == PG_WEB) {
        Header(s, p, "Web Server", "Serves the files in the web site's folder over HTTP, like IIS");
        LONG y = p.top + 92;
        CHAR root[260];
        Narrow(root, sizeof(root), WebRoot);
        FontDraw(s, Apxw.FontUi, p.left + 20, y, "State", Grey);
        FontDraw(s, Apxw.FontUiBold, p.left + 150, y, !RoleOn[ROLE_WEB] ? "Off (turn it on in Dashboard)" : WebRunning ? "Running on port 80" : WebError[0] ? WebError : "Starting...", Ink);
        y += 24;
        FontDraw(s, Apxw.FontUi, p.left + 20, y, "Site folder", Grey);
        FontDraw(s, Apxw.FontUi, p.left + 150, y, root, Ink);
        y += 24;
        _snprintf(b, sizeof(b), "http://%s/", ip);
        FontDraw(s, Apxw.FontUi, p.left + 20, y, "Address", Grey);
        FontDraw(s, Apxw.FontUi, p.left + 150, y, nc.Configured ? b : "(this server has no network address)", Ink);
        y += 24;
        _snprintf(b, sizeof(b), "%u pages and files, %u visitors now", ServedPages, SessionCount(TRUE));
        FontDraw(s, Apxw.FontUi, p.left + 20, y, "Served", Grey);
        FontDraw(s, Apxw.FontUi, p.left + 150, y, b, Ink);
        y += 40;
        FontDrawFit(s, Apxw.FontUi, p.left + 20, y, "index.htm (or index.html) is a folder's home page. HTML, CSS, JavaScript, pictures and sounds are sent with their types.", Grey, p.right - p.left - 40);
        static const PCSTR names[] = { "Open site folder", "Edit home page" };
        for (int i = 0; i < 2; i++) ShDrawButton(s, PageBtn(p, i), names[i], w->Hot == EL_BTN + i, w->Pressed == EL_BTN + i);
    } else {
        Header(s, p, "Sessions and Activity", "Who's connected, and what the roles have been doing");
        LONG y = p.top + 86;
        FontDraw(s, Apxw.FontUiBold, p.left + 20, y, "Connected now", ShColors.Heading);
        y += 20;
        ULONG shown = 0;
        ULONGLONG now = KeQueryTickCount();
        ExAcquireFastMutex(&Lock);
        for (int i = 0; i < MAX_SESSIONS; i++) if (Sessions[i].Used) {
            CHAR a[16];
            NetFormatAddress(Sessions[i].Address, a);
            _snprintf(b, sizeof(b), "%s   %s   (%s, %u s, %u requests)", a, Sessions[i].User, Sessions[i].Web ? "web" : "Apex Server Protocol",
                      (ULONG)((now - Sessions[i].Since) / 1000), Sessions[i].Requests);
            GdiDrawImage(s, ShIcons.Pc16, p.left + 20, y - 12, 255);
            FontDraw(s, Apxw.FontUi, p.left + 42, y, b, Ink);
            y += 20;
            shown++;
        }
        ExReleaseFastMutex(&Lock);
        if (!shown) { FontDraw(s, Apxw.FontUi, p.left + 20, y, "Nobody is connected.", Grey); y += 20; }
        y += 14;
        FontDraw(s, Apxw.FontUiBold, p.left + 20, y, "Activity", ShColors.Heading);
        y += 8;
        RECT l = MakeRect(p.left + 20, y, p.right - p.left - 40, p.bottom - y - 16);
        GdiFillRect(s, l, RGB(255, 255, 255));
        GdiRoundFrame(s, l, 0, RGB(170, 178, 190));
        LONG rows = (l.bottom - l.top - 8) / 18;
        ExAcquireFastMutex(&Lock);
        ULONG have = MIN(ActivityCount, (ULONG)MAX_ACTIVITY);
        for (LONG i = 0; i < rows && (ULONG)i < have; i++) {
            ULONG idx = (ActivityCount - 1 - (ULONG)i) % MAX_ACTIVITY;
            FontDrawFit(s, Apxw.FontMono, l.left + 8, l.top + 18 + i * 18, Activity[idx], Ink, l.right - l.left - 16);
        }
        ExReleaseFastMutex(&Lock);
        if (!have) FontDraw(s, Apxw.FontUi, l.left + 8, l.top + 20, "Nothing yet.", Grey);
    }
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    for (int i = 0; i < PG_COUNT; i++) { RECT r = MakeRect(c.left + 8, c.top + 66 + i * 32, NAV_W - 16, 28); if (PtInRect(&r, x, y)) return EL_PAGE + i; }
    RECT p = { c.left + NAV_W + 1, c.top, c.right, c.bottom };
    if (Page == PG_DASH) for (int r = 0; r < ROLE_COUNT; r++) { RECT b = RoleBtn(p, r); if (PtInRect(&b, x, y)) return EL_ROLE + r; }
    if (Page == PG_SHARES || Page == PG_WEB) for (int i = 0; i < 3; i++) { RECT b = PageBtn(p, i); if (PtInRect(&b, x, y)) return EL_BTN + i; }
    if (Page == PG_SHARES) {
        RECT l = MakeRect(p.left + 20, p.top + 80, p.right - p.left - 40, p.bottom - p.top - 140);
        if (PtInRect(&l, x, y) && y >= l.top + 24) { LONG i = (y - l.top - 24) / 24; return EL_SHARE + (i < (LONG)ShareCount ? i : 15); }
    }
    return 0;
}

static CHAR NewShareName[32];
static VOID NewSharePath(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0] || ShareCount >= MAX_SHARES) return;
    strcpy(Shares[ShareCount].Name, NewShareName);
    Widen(Shares[ShareCount].Path, ARRAYSIZE(Shares[0].Path), Text);
    ULONG n = (ULONG)wcslen(Shares[ShareCount].Path);
    while (n > 3 && Shares[ShareCount].Path[n - 1] == L'\\') Shares[ShareCount].Path[--n] = 0;
    EnsureDir(Shares[ShareCount].Path);
    ShareCount++;
    SaveConfig();
    Log(KD_EVENT_INFO, "Shared %s as \"%s\"", Text, NewShareName);
    ShInvalidateWindow(&ServerManagerWindow);
}

static VOID NewShareNamed(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Checked);
    if (!Text || !Text[0]) return;
    for (PCSTR p = Text; *p; p++)
        if (strchr("/\\:*?\"<>|= ", *p)) { ShErrorBox(&ServerManagerWindow, "New share", "A share's name can't have spaces or any of / \\ : * ? \" < > | ="); return; }
    for (ULONG i = 0; i < ShareCount; i++)
        if (!_stricmp(Shares[i].Name, Text)) { ShErrorBox(&ServerManagerWindow, "New share", "There's already a share with that name."); return; }
    strncpy(NewShareName, Text, sizeof(NewShareName) - 1);
    CHAR def[80];
    _snprintf(def, sizeof(def), "C:\\Shares\\%s", Text);
    ShInputBox(&ServerManagerWindow, "New share", "The folder to share (it's made if it isn't there):", def, "Share", NULL, FALSE, NewSharePath, NULL);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    if (id >= EL_PAGE && id < EL_PAGE + PG_COUNT) Page = (ULONG)(id - EL_PAGE);
    else if (id >= EL_ROLE && id < EL_ROLE + ROLE_COUNT) {
        int r = id - EL_ROLE;
        RoleOn[r] = !RoleOn[r];
        SaveConfig();
        Log(KD_EVENT_INFO, "%s turned %s in Server Manager", RoleNames[r], RoleOn[r] ? "on" : "off");
        ServerStartRoles();
    } else if (id >= EL_SHARE && id < EL_SHARE + 16) {
        ShareSel = id - EL_SHARE < (int)ShareCount ? id - EL_SHARE : -1;
        if (Dbl && ShareSel >= 0) ExplorerOpenFolder(Shares[ShareSel].Path);
    } else if (Page == PG_SHARES && id == EL_BTN) {
        if (ShareCount >= MAX_SHARES) ShErrorBox(w, "New share", "This server has as many shares as it can have (12).");
        else ShInputBox(w, "New share", "A name for the share (what other computers see):", "", "Next", NULL, FALSE, NewShareNamed, NULL);
    } else if (Page == PG_SHARES && id == EL_BTN + 1 && ShareSel >= 0) {
        Log(KD_EVENT_INFO, "Stopped sharing \"%s\"", Shares[ShareSel].Name);
        memmove(&Shares[ShareSel], &Shares[ShareSel + 1], (ShareCount - (ULONG)ShareSel - 1) * sizeof(SHARE));
        ShareCount--;
        ShareSel = -1;
        SaveConfig();
    } else if (Page == PG_SHARES && id == EL_BTN + 2 && ShareSel >= 0) {
        ExplorerOpenFolder(Shares[ShareSel].Path);
    } else if (Page == PG_WEB && id == EL_BTN) {
        EnsureDir(WebRoot);
        ExplorerOpenFolder(WebRoot);
    } else if (Page == PG_WEB && id == EL_BTN + 1) {
        WCHAR idx[260];
        _snwprintf(idx, ARRAYSIZE(idx), L"%s\\index.htm", WebRoot);
        if (!Exists(idx)) { EnsureDir(WebRoot); IoWriteWholeFile(idx, (PVOID)DefaultPage, sizeof(DefaultPage) - 1); }
        NotepadOpenFile(idx);
    }
    ShInvalidateWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    static ULONGLONG last;
    ULONGLONG now = ShTicks();
    if (Dirty || (Page != PG_SHARES && now - last > 1000)) { last = now; ShInvalidateWindow(w); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!Loaded) { LoadConfig(); Loaded = TRUE; }
}

VOID ServerInitialize(VOID)
{
    ExInitializeFastMutex(&Lock);
    SHWINDOW *w = &ServerManagerWindow;
    w->Title = "Server Manager";
    w->Icon = ShIcons.Server16;
    RECT wa = ShWorkArea();
    w->Rect = MakeRect(wa.left + (wa.right - wa.left - 820) / 2, wa.top + (wa.bottom - wa.top - 560) / 2, 820, 560);
    w->MinW = 700;
    w->MinH = 480;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Tick = Tick;
    w->Opened = Opened;
}
