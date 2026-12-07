/*
 * http.c - an HTTP/1.1 client (what WinINet is for Internet Explorer): URLs,
 * http and https (TLS from the kernel), redirects, chunked bodies and a
 * small cookie jar. It blocks, so it runs on worker threads (the browser's
 * "Web" threads, the console's curl).
 */
#include "shell.h"
extern BOOLEAN NetTrace;
#include "http.h"
#include "inflate.h"

#define MAX_BODY   (16u << 20)
#define TIMEOUT    20000

/* ------------------------------------------------------------ URLs */
BOOLEAN HttpParseUrl(PCSTR Url, HTTP_URL *U)
{
    memset(U, 0, sizeof(*U));
    PCSTR p = Url;
    while (*p == ' ') p++;
    PCSTR colon = strstr(p, "://");
    if (colon) {
        ULONG n = (ULONG)(colon - p);
        if (n >= sizeof(U->Scheme)) return FALSE;
        for (ULONG i = 0; i < n; i++) U->Scheme[i] = (CHAR)((p[i] >= 'A' && p[i] <= 'Z') ? p[i] + 32 : p[i]);
        p = colon + 3;
    } else strcpy(U->Scheme, "http");
    if (strcmp(U->Scheme, "http") && strcmp(U->Scheme, "https")) return FALSE;
    U->Secure = !strcmp(U->Scheme, "https");
    U->Port = U->Secure ? 443 : 80;
    ULONG h = 0;
    while (*p && *p != '/' && *p != '?' && *p != '#' && *p != ':' && h + 1 < sizeof(U->Host)) {
        CHAR c = *p++;
        U->Host[h++] = (CHAR)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    }
    U->Host[h] = 0;
    if (*p == ':') {
        p++;
        ULONG port = 0;
        while (*p >= '0' && *p <= '9') port = port * 10 + (ULONG)(*p++ - '0');
        if (!port || port > 65535) return FALSE;
        U->Port = (USHORT)port;
    }
    if (!U->Host[0]) return FALSE;
    ULONG n = 0;
    if (*p != '/') U->Path[n++] = '/';
    while (*p && *p != '#' && n + 1 < sizeof(U->Path)) {
        UCHAR c = (UCHAR)*p++;
        if (c == ' ' && n + 3 < sizeof(U->Path)) { memcpy(U->Path + n, "%20", 3); n += 3; continue; }
        U->Path[n++] = (CHAR)c;
    }
    U->Path[n] = 0;
    return TRUE;
}

VOID HttpFormatUrl(const HTTP_URL *U, PCHAR Out, ULONG Size)
{
    BOOLEAN defPort = U->Port == (U->Secure ? 443 : 80);
    if (defPort) _snprintf(Out, Size, "%s://%s%s", U->Scheme, U->Host, U->Path);
    else _snprintf(Out, Size, "%s://%s:%u%s", U->Scheme, U->Host, U->Port, U->Path);
}

/* Base + a link (absolute, //host, /path, relative, ?query, #fragment) */
VOID HttpResolveUrl(PCSTR Base, PCSTR Link, PCHAR Out, ULONG Size)
{
    while (*Link == ' ' || *Link == '\t' || *Link == '\n' || *Link == '\r') Link++;
    /* the #fragment never goes to the server */
    CHAR lk[HTTP_URL_MAX];
    strncpy(lk, Link, sizeof(lk) - 1);
    lk[sizeof(lk) - 1] = 0;
    PCHAR frag = strchr(lk, '#');
    if (frag) *frag = 0;
    for (ULONG k = (ULONG)strlen(lk); k && (lk[k - 1] == ' ' || lk[k - 1] == '\n' || lk[k - 1] == '\r'); k--) lk[k - 1] = 0;
    Link = lk;
    /* already absolute: "https://...", "mailto:...", "javascript:..." */
    ULONG sl = 0;
    while ((Link[sl] >= 'a' && Link[sl] <= 'z') || (Link[sl] >= 'A' && Link[sl] <= 'Z') || (sl && ((Link[sl] >= '0' && Link[sl] <= '9') || Link[sl] == '+' || Link[sl] == '-' || Link[sl] == '.'))) sl++;
    if (sl >= 2 && sl < 16 && Link[sl] == ':') { strncpy(Out, Link, Size - 1); Out[Size - 1] = 0; return; }
    HTTP_URL b;
    if (!HttpParseUrl(Base, &b)) { strncpy(Out, Link, Size - 1); Out[Size - 1] = 0; return; }
    if (Link[0] == '/' && Link[1] == '/') { _snprintf(Out, Size, "%s:%s", b.Scheme, Link); return; }
    CHAR path[1024];
    if (Link[0] == '/') strncpy(path, Link, sizeof(path) - 1), path[sizeof(path) - 1] = 0;
    else if (Link[0] == '?') {
        strncpy(path, b.Path, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
        PCHAR q = strchr(path, '?');
        if (q) *q = 0;
        strncat(path, Link, sizeof(path) - strlen(path) - 1);
    } else if (Link[0] == '#' || !Link[0]) {
        strncpy(path, b.Path, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
    } else {
        strncpy(path, b.Path, sizeof(path) - 1); path[sizeof(path) - 1] = 0;
        PCHAR q = strchr(path, '?');
        if (q) *q = 0;
        PCHAR slash = strrchr(path, '/');
        if (slash) slash[1] = 0; else strcpy(path, "/");
        strncat(path, Link, sizeof(path) - strlen(path) - 1);
    }
    /* "a/./b" and "a/../b" */
    CHAR clean[1024];
    ULONG n = 0;
    PCHAR q = strchr(path, '?');
    ULONG pathEnd = q ? (ULONG)(q - path) : (ULONG)strlen(path);
    for (ULONG i = 0; i < pathEnd;) {
        /* "/." and "/.." at the very end stand for the folder: "a/." is "a/", "a/b/.." is "a/" */
        if (path[i] == '/' && path[i + 1] == '.' && (path[i + 2] == '/' || i + 2 == pathEnd)) {
            i += 2;
            if (i == pathEnd && n + 1 < sizeof(clean)) clean[n++] = '/';
            continue;
        }
        if (path[i] == '/' && path[i + 1] == '.' && path[i + 2] == '.' && (path[i + 3] == '/' || i + 3 == pathEnd)) {
            while (n && clean[n - 1] != '/') n--;
            if (n) n--;
            i += 3;
            if (i == pathEnd && n + 1 < sizeof(clean)) clean[n++] = '/';
            continue;
        }
        if (n + 1 < sizeof(clean)) clean[n++] = path[i];
        i++;
    }
    if (n + 2 >= sizeof(clean)) n = sizeof(clean) - 2;
    if (!n || clean[0] != '/') { memmove(clean + 1, clean, n); clean[0] = '/'; n++; }
    clean[n] = 0;
    if (q) strncat(clean, q, sizeof(clean) - n - 1);
    strncpy(b.Path, clean, sizeof(b.Path) - 1);
    b.Path[sizeof(b.Path) - 1] = 0;
    HttpFormatUrl(&b, Out, Size);
}

/* ------------------------------------------------------------ cookies */
#define COOKIES 64
static struct { CHAR Host[96]; CHAR Name[64]; CHAR Value[256]; BOOLEAN Domain; } Jar[COOKIES];
static FAST_MUTEX JarLock;
static BOOLEAN JarReady;

static VOID JarInit(VOID) { if (!JarReady) { ExInitializeFastMutex(&JarLock); JarReady = TRUE; } }

static BOOLEAN HostMatches(PCSTR CookieHost, BOOLEAN Domain, PCSTR Host)
{
    if (!_stricmp(CookieHost, Host)) return TRUE;
    if (!Domain) return FALSE;
    SIZE_T a = strlen(CookieHost), b = strlen(Host);
    return b > a && !_stricmp(Host + b - a, CookieHost) && Host[b - a - 1] == '.';
}

static VOID JarSet(PCSTR Host, PCSTR Header)
{
    CHAR name[64], value[256], domain[96] = "";
    ULONG i = 0;
    while (*Header == ' ') Header++;
    while (*Header && *Header != '=' && *Header != ';' && i + 1 < sizeof(name)) name[i++] = *Header++;
    name[i] = 0;
    if (*Header != '=' || !name[0]) return;
    Header++;
    i = 0;
    while (*Header && *Header != ';' && i + 1 < sizeof(value)) value[i++] = *Header++;
    value[i] = 0;
    for (PCSTR a = Header; (a = strchr(a, ';')); a++) {
        while (a[1] == ' ') a++;
        if (!_strnicmp(a + 1, "domain=", 7)) {
            PCSTR d = a + 8;
            if (*d == '.') d++;
            ULONG k = 0;
            while (*d && *d != ';' && k + 1 < sizeof(domain)) domain[k++] = *d++;
            domain[k] = 0;
        }
    }
    PCSTR host = domain[0] ? domain : Host;
    ExAcquireFastMutex(&JarLock);
    int slot = -1;
    for (int k = 0; k < COOKIES; k++)
        if (Jar[k].Name[0] && !_stricmp(Jar[k].Host, host) && !strcmp(Jar[k].Name, name)) { slot = k; break; }
    if (slot < 0) for (int k = 0; k < COOKIES; k++) if (!Jar[k].Name[0]) { slot = k; break; }
    if (slot < 0) slot = (int)(KeQueryTickCount() % COOKIES);
    strncpy(Jar[slot].Host, host, sizeof(Jar[slot].Host) - 1);
    strcpy(Jar[slot].Name, name);
    strcpy(Jar[slot].Value, value);
    Jar[slot].Domain = domain[0] != 0;
    ExReleaseFastMutex(&JarLock);
}

static VOID JarHeader(PCSTR Host, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    ExAcquireFastMutex(&JarLock);
    for (int k = 0; k < COOKIES; k++) {
        if (!Jar[k].Name[0] || !HostMatches(Jar[k].Host, Jar[k].Domain, Host)) continue;
        SIZE_T n = strlen(Out);
        _snprintf(Out + n, Size - n, "%s%s=%s", n ? "; " : "Cookie: ", Jar[k].Name, Jar[k].Value);
    }
    ExReleaseFastMutex(&JarLock);
    if (Out[0]) { SIZE_T n = strlen(Out); _snprintf(Out + n, Size - n, "\r\n"); }
}

/* document.cookie (Milestone 33): the same jar the requests use */
VOID HttpCookieSet(PCSTR Host, PCSTR Cookie) { JarInit(); JarSet(Host, Cookie); }
VOID HttpCookieGet(PCSTR Host, PCHAR Out, ULONG Size)
{
    JarInit();
    CHAR h[1200];
    JarHeader(Host, h, sizeof(h));
    PCSTR v = !strncmp(h, "Cookie: ", 8) ? h + 8 : h;
    strncpy(Out, v, Size - 1);
    Out[Size - 1] = 0;
    SIZE_T n = strlen(Out);
    while (n && (Out[n - 1] == '\r' || Out[n - 1] == '\n')) Out[--n] = 0;
}

/* ------------------------------------------------------------ one connection */
typedef struct { PNET_SOCKET Tcp; PNET_TLS Tls; volatile BOOLEAN *Cancel; } CONN;

static NTSTATUS ConnSend(CONN *c, const VOID *d, ULONG n)
{
    return c->Tls ? NetTlsSend(c->Tls, d, n, TIMEOUT) : NetTcpSend(c->Tcp, d, n, TIMEOUT);
}

static NTSTATUS ConnRecv(CONN *c, PVOID b, ULONG n, PULONG got)
{
    for (int waited = 0;; waited += 500) {
        NTSTATUS st = c->Tls ? NetTlsRecv(c->Tls, b, n, got, 500) : NetTcpRecv(c->Tcp, b, n, got, 500);
        if (NetTrace) DbgPrint("http: [%u] connrecv %x got %u of %u\n", (ULONG)KeQueryTickCount(), st, *got, n);
        if (st != STATUS_IO_TIMEOUT) return st;
        if ((c->Cancel && *c->Cancel)) return STATUS_CANCELLED;
        if (waited >= TIMEOUT) return STATUS_IO_TIMEOUT;
    }
}

static VOID ConnClose(CONN *c)
{
    if (c->Tls) NetTlsClose(c->Tls);
    else if (c->Tcp) NetTcpClose(c->Tcp);
    c->Tls = NULL;
    c->Tcp = NULL;
}

static PCSTR NetMessage(NTSTATUS st)
{
    switch (st) {
    case STATUS_IO_TIMEOUT: return "The server didn't answer in time.";
    case STATUS_NETWORK_UNREACHABLE: return "This computer isn't connected to a network.";
    case STATUS_BAD_NETWORK_NAME: return "The server's name couldn't be found (DNS).";
    case STATUS_CONNECTION_REFUSED: return "The server refused the connection.";
    case STATUS_CONNECTION_RESET: return "The connection was reset.";
    case STATUS_HOST_UNREACHABLE: return "The server can't be reached.";
    case STATUS_CANCELLED: return "Stopped.";
    default: return "The page couldn't be loaded.";
    }
}

/* growable body buffer */
static BOOLEAN Append(HTTP_RESPONSE *R, const UCHAR *d, ULONG n)
{
    if (R->BodyLen + n > MAX_BODY) return FALSE;
    if (R->BodyLen + n + 1 > R->BodyCap) {
        ULONG cap = MAX(R->BodyCap * 2, R->BodyLen + n + 1);
        cap = MAX(cap, 16384u);
        PUCHAR nb = ExAllocatePoolWithTag(NonPagedPool, cap, 'ptth');
        if (!nb) return FALSE;
        if (R->Body) { memcpy(nb, R->Body, R->BodyLen); ExFreePool(R->Body); }
        R->Body = nb;
        R->BodyCap = cap;
    }
    memcpy(R->Body + R->BodyLen, d, n);
    R->BodyLen += n;
    R->Body[R->BodyLen] = 0;
    return TRUE;
}

static NTSTATUS Fetch(const HTTP_URL *U, PCSTR Method, PCSTR ContentType, const VOID *Post, ULONG PostLen, PCSTR Extra,
                      HTTP_RESPONSE *R, volatile BOOLEAN *Cancel, PCHAR Location, ULONG LocSize)
{
    Location[0] = 0;
    ULONG ip;
    NTSTATUS st = NetResolve(U->Host, &ip, 8000);
    if (!NT_SUCCESS(st)) { strcpy(R->Error, NetMessage(st)); return st; }
    if (Cancel && *Cancel) { strcpy(R->Error, NetMessage(STATUS_CANCELLED)); return STATUS_CANCELLED; }
    CONN c = { NULL, NULL, Cancel };
    if (U->Secure) {
        st = NetTlsConnect(U->Host, ip, U->Port, TIMEOUT, &c.Tls);
        if (!NT_SUCCESS(st)) {
            strncpy(R->Error, c.Tls ? NetTlsLastError(c.Tls) : NetMessage(st), sizeof(R->Error) - 1);
            if (c.Tls) NetTlsClose(c.Tls);
            R->CertificateError = st == STATUS_INVALID_CERTIFICATE;
            return st;
        }
    } else {
        st = NetTcpConnect(ip, U->Port, TIMEOUT, &c.Tcp);
        if (!NT_SUCCESS(st)) { strcpy(R->Error, NetMessage(st)); return st; }
    }

    /* the request */
    PCHAR req = ExAllocatePoolWithTag(NonPagedPool, 8192, 'ptth');
    if (!req) { ConnClose(&c); return STATUS_INSUFFICIENT_RESOURCES; }
    CHAR cookie[1200], hostHdr[140];
    JarHeader(U->Host, cookie, sizeof(cookie));
    if (U->Port == (U->Secure ? 443 : 80)) _snprintf(hostHdr, sizeof(hostHdr), "%s", U->Host);
    else _snprintf(hostHdr, sizeof(hostHdr), "%s:%u", U->Host, U->Port);
    /* a script's own headers (Milestone 33) come as "Name: value\r\n" lines; its Accept replaces ours */
    BOOLEAN ownAccept = Extra && (!_strnicmp(Extra, "Accept:", 7) || strstr(Extra, "\nAccept:") || strstr(Extra, "\naccept:"));
    int n = _snprintf(req, 8192,
        "%s %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: " HTTP_USER_AGENT "\r\n%s"
        "Accept-Language: en-US,en;q=0.8\r\nAccept-Encoding: gzip, deflate\r\nConnection: close\r\n%s",
        Method, U->Path, hostHdr, ownAccept ? "" : "Accept: text/html,application/xhtml+xml,image/png,image/jpeg,image/gif,*/*;q=0.5\r\n", cookie);
    if (Extra && strlen(Extra) < 3000) n += _snprintf(req + n, 8192 - n, "%s", Extra);
    if (Post) n += _snprintf(req + n, 8192 - n, "Content-Type: %s\r\nContent-Length: %u\r\n",
                             ContentType ? ContentType : "application/x-www-form-urlencoded", PostLen);
    n += _snprintf(req + n, 8192 - n, "\r\n");
    st = ConnSend(&c, req, (ULONG)n);
    if (NT_SUCCESS(st) && Post && PostLen) st = ConnSend(&c, Post, PostLen);
    ExFreePool(req);
    if (!NT_SUCCESS(st)) { strcpy(R->Error, NetMessage(st)); ConnClose(&c); return st; }

    /* the answer: headers first */
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 16384, 'ptth');
    if (!buf) { ConnClose(&c); return STATUS_INSUFFICIENT_RESOURCES; }
    ULONG have = 0, got;
    PCHAR end = NULL;
    while (!end) {
        if (have >= 16383) { st = STATUS_UNSUCCESSFUL; break; }
        st = ConnRecv(&c, buf + have, 16383 - have, &got);
        if (!NT_SUCCESS(st)) break;
        if (!got) { st = STATUS_CONNECTION_RESET; break; }
        have += got;
        buf[have] = 0;
        end = strstr((PCHAR)buf, "\r\n\r\n");
    }
    if (!end) {
        strcpy(R->Error, st == STATUS_UNSUCCESSFUL ? "The server's answer wasn't understood." : NetMessage(st));
        ExFreePool(buf);
        ConnClose(&c);
        return NT_SUCCESS(st) ? STATUS_UNSUCCESSFUL : st;
    }
    *end = 0;
    PCHAR hdr = (PCHAR)buf;
    if (strncmp(hdr, "HTTP/", 5) || !strchr(hdr, ' ')) {
        strcpy(R->Error, "The server's answer wasn't understood.");
        ExFreePool(buf);
        ConnClose(&c);
        return STATUS_UNSUCCESSFUL;
    }
    R->Status = 0;
    for (PCHAR s = strchr(hdr, ' ') + 1; *s >= '0' && *s <= '9'; s++) R->Status = R->Status * 10 + (ULONG)(*s - '0');
    LONG contentLength = -1;
    BOOLEAN chunked = FALSE;
    ULONG encoding = 0;                         /* Milestone 31: INFLATE_GZIP or INFLATE_AUTO when compressed */
    BOOLEAN packed = FALSE;
    for (PCHAR line = strstr(hdr, "\r\n"); line; line = strstr(line, "\r\n")) {
        line += 2;
        PCHAR eol = strstr(line, "\r\n");
        CHAR l[1024];
        ULONG ll = eol ? (ULONG)(eol - line) : (ULONG)strlen(line);
        ll = MIN(ll, 1023u);
        memcpy(l, line, ll);
        l[ll] = 0;
        PCHAR v = strchr(l, ':');
        if (!v) continue;
        *v++ = 0;
        while (*v == ' ') v++;
        if (!_stricmp(l, "Content-Length")) { contentLength = 0; for (PCHAR d = v; *d >= '0' && *d <= '9'; d++) contentLength = contentLength * 10 + (*d - '0'); }
        else if (!_stricmp(l, "Transfer-Encoding") && strstr(v, "chunked")) chunked = TRUE;
        else if (!_stricmp(l, "Content-Encoding")) {
            if (strstr(v, "gzip")) { encoding = INFLATE_GZIP; packed = TRUE; }
            else if (strstr(v, "deflate")) { encoding = INFLATE_AUTO; packed = TRUE; }       /* zlib-wrapped, or raw from old servers */
        }
        else if (!_stricmp(l, "Content-Type")) { strncpy(R->ContentType, v, sizeof(R->ContentType) - 1); }
        else if (!_stricmp(l, "Location")) { strncpy(Location, v, LocSize - 1); Location[LocSize - 1] = 0; }
        else if (!_stricmp(l, "Set-Cookie")) JarSet(U->Host, v);
        if (!eol) break;
    }
    if (R->Headers) ExFreePool(R->Headers);
    R->Headers = ExAllocatePoolWithTag(NonPagedPool, (ULONG)strlen(hdr) + 1, 'ptth');
    if (R->Headers) strcpy(R->Headers, hdr);

    /* the body */
    PUCHAR body = (PUCHAR)end + 4;
    ULONG pending = have - (ULONG)(body - buf);
    R->BodyLen = 0;
    BOOLEAN headOnly = !strcmp(Method, "HEAD") || R->Status == 204 || R->Status == 304 || (R->Status >= 100 && R->Status < 200);
    st = STATUS_SUCCESS;
    if (headOnly) { }
    else if (!chunked) {
        if (pending && !Append(R, body, contentLength >= 0 ? MIN(pending, (ULONG)contentLength) : pending)) st = STATUS_BUFFER_TOO_SMALL;
        while (NT_SUCCESS(st) && (contentLength < 0 || R->BodyLen < (ULONG)contentLength)) {
            st = ConnRecv(&c, buf, 16384, &got);
            if (NetTrace) DbgPrint("http: [%u] recv %x %u (%u of %d)\n", (ULONG)KeQueryTickCount(), st, got, R->BodyLen, contentLength);
            if (!NT_SUCCESS(st) || !got) break;
            if (contentLength >= 0) got = MIN(got, (ULONG)contentLength - R->BodyLen);
            if (!Append(R, buf, got)) { st = STATUS_BUFFER_TOO_SMALL; break; }
            R->Progress = R->BodyLen;
        }
    } else {
        /* chunked: "size\r\n data \r\n" ... "0\r\n\r\n" */
        PUCHAR raw = ExAllocatePoolWithTag(NonPagedPool, 16384 + 64, 'ptth');
        ULONG rlen = 0;
        if (!raw) st = STATUS_INSUFFICIENT_RESOURCES;
        else { memcpy(raw, body, pending); rlen = pending; }
        ULONG chunkLeft = 0;
        BOOLEAN inData = FALSE, done = FALSE;
        while (NT_SUCCESS(st) && !done) {
            ULONG used = 0;
            for (;;) {
                if (inData) {
                    ULONG n2 = MIN(chunkLeft, rlen - used);
                    if (n2 && !Append(R, raw + used, n2)) { st = STATUS_BUFFER_TOO_SMALL; break; }
                    used += n2;
                    chunkLeft -= n2;
                    if (chunkLeft) break;
                    inData = FALSE;
                    /* skip the CRLF after the data */
                    if (rlen - used < 2) { chunkLeft = 0; break; }
                    used += 2;
                }
                /* a size line */
                PUCHAR nl = NULL;
                for (ULONG k = used; k + 1 < rlen; k++) if (raw[k] == '\r' && raw[k + 1] == '\n') { nl = raw + k; break; }
                if (!nl) break;
                ULONG size = 0;
                for (PUCHAR q = raw + used; q < nl; q++) {
                    UCHAR ch = *q;
                    int dv = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
                    if (dv < 0) break;
                    size = size * 16 + (ULONG)dv;
                }
                used = (ULONG)(nl - raw) + 2;
                if (!size) { done = TRUE; break; }
                chunkLeft = size;
                inData = TRUE;
            }
            if (!NT_SUCCESS(st) || done) break;
            memmove(raw, raw + used, rlen - used);
            rlen -= used;
            if (rlen >= 16384) { st = STATUS_UNSUCCESSFUL; break; }
            st = ConnRecv(&c, raw + rlen, 16384 - rlen, &got);
            if (!NT_SUCCESS(st) || !got) break;
            rlen += got;
            R->Progress = R->BodyLen;
        }
        /* a pending CRLF after the last data chunk is fine */
        if (raw) ExFreePool(raw);
    }
    ExFreePool(buf);
    ConnClose(&c);
    /* Content-Encoding: gzip or deflate (Milestone 31) */
    if (packed && R->Body && R->BodyLen) {
        ULONG n2;
        PUCHAR plain = ApxInflate(R->Body, R->BodyLen, encoding, MAX_BODY, &n2);
        if (plain) {
            if (NetTrace) DbgPrint("http: inflated %u bytes to %u\n", R->BodyLen, n2);
            ExFreePool(R->Body);
            R->Body = plain;
            R->BodyLen = n2;
            R->BodyCap = n2 + 1;
        } else DbgPrint("http: %s: the compressed body couldn't be unpacked\n", U->Host);
    }
    if (st == STATUS_CANCELLED) { strcpy(R->Error, NetMessage(st)); return st; }
    if (st == STATUS_BUFFER_TOO_SMALL) { strcpy(R->Error, "The page is too big."); return st; }
    return STATUS_SUCCESS;              /* a cut-off body still shows what came */
}

NTSTATUS HttpRequest(PCSTR Url, PCSTR Method, PCSTR ContentType, const VOID *Post, ULONG PostLen,
                     HTTP_RESPONSE *R, volatile BOOLEAN *Cancel)
{
    return HttpRequestEx(Url, Method, ContentType, Post, PostLen, NULL, R, Cancel);
}

NTSTATUS HttpRequestEx(PCSTR Url, PCSTR Method, PCSTR ContentType, const VOID *Post, ULONG PostLen, PCSTR Extra,
                       HTTP_RESPONSE *R, volatile BOOLEAN *Cancel)
{
    JarInit();
    memset(R, 0, sizeof(*R));
    CHAR url[HTTP_URL_MAX], loc[HTTP_URL_MAX];
    strncpy(url, Url, sizeof(url) - 1);
    url[sizeof(url) - 1] = 0;
    PCSTR method = Method ? Method : "GET";
    for (int hops = 0; hops < 10; hops++) {
        HTTP_URL u;
        if (!HttpParseUrl(url, &u)) { strcpy(R->Error, "That isn't a web address ApexOS 2003 can open."); return STATUS_INVALID_PARAMETER; }
        HttpFormatUrl(&u, R->FinalUrl, sizeof(R->FinalUrl));
        NTSTATUS st = Fetch(&u, method, ContentType, Post, PostLen, Extra, R, Cancel, loc, sizeof(loc));
        if (!NT_SUCCESS(st)) return st;
        if ((R->Status == 301 || R->Status == 302 || R->Status == 303 || R->Status == 307 || R->Status == 308) && loc[0]) {
            HttpResolveUrl(R->FinalUrl, loc, url, sizeof(url));
            if (R->Status == 303 || ((R->Status == 301 || R->Status == 302) && strcmp(method, "GET"))) { method = "GET"; Post = NULL; PostLen = 0; }
            if (R->Body) { ExFreePool(R->Body); R->Body = NULL; R->BodyCap = R->BodyLen = 0; }
            ContentType = ContentType;
            R->ContentType[0] = 0;
            continue;
        }
        return STATUS_SUCCESS;
    }
    strcpy(R->Error, "The page keeps redirecting.");
    return STATUS_UNSUCCESSFUL;
}

VOID HttpFree(HTTP_RESPONSE *R)
{
    if (R->Body) ExFreePool(R->Body);
    if (R->Headers) ExFreePool(R->Headers);
    R->Body = NULL;
    R->Headers = NULL;
    R->BodyLen = R->BodyCap = 0;
}

/* "a b&c" -> "a+b%26c" */
VOID HttpUrlEncode(PCSTR In, PCHAR Out, ULONG Size)
{
    static const char hex[] = "0123456789ABCDEF";
    ULONG n = 0;
    for (; *In && n + 4 < Size; In++) {
        UCHAR c = (UCHAR)*In;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            Out[n++] = (CHAR)c;
        else if (c == ' ') Out[n++] = '+';
        else { Out[n++] = '%'; Out[n++] = hex[c >> 4]; Out[n++] = hex[c & 15]; }
    }
    Out[n] = 0;
}
