/*
 * aspclient.c - the Apex Server Protocol's line reader and writer (used by both ends), and
 * the client: connect, sign in, send a command, read a list. See asp.h for the protocol.
 */
#include "asp.h"

BOOLEAN AspReadLine(ASP_LINK *l, PCHAR Out, ULONG Size, ULONG TimeoutMs)
{
    ULONG n = 0;
    for (;;) {
        while (l->Pos < l->Len) {
            CHAR c = l->Buf[l->Pos++];
            if (c == '\n') { while (n && Out[n - 1] == '\r') n--; Out[n] = 0; return TRUE; }
            if (n + 1 < Size) Out[n++] = c;
        }
        ULONG got = 0;
        l->Pos = l->Len = 0;
        if (!NT_SUCCESS(NetTcpRecv(l->Sock, l->Buf, sizeof(l->Buf), &got, TimeoutMs)) || !got) { Out[n] = 0; return FALSE; }
        l->Len = got;
    }
}

BOOLEAN AspReadBytes(ASP_LINK *l, PVOID Out, ULONG Length, ULONG TimeoutMs)
{
    PUCHAR o = Out;
    while (Length) {
        if (l->Pos < l->Len) {
            ULONG k = MIN(Length, l->Len - l->Pos);
            memcpy(o, l->Buf + l->Pos, k);
            l->Pos += k; o += k; Length -= k;
            continue;
        }
        ULONG got = 0;
        if (!NT_SUCCESS(NetTcpRecv(l->Sock, o, MIN(Length, 65536u), &got, TimeoutMs)) || !got) return FALSE;
        o += got; Length -= got;
    }
    return TRUE;
}

BOOLEAN AspSend(ASP_LINK *l, PCSTR Format, ...)
{
    CHAR b[1024];
    va_list ap;
    va_start(ap, Format);
    int n = _vsnprintf(b, sizeof(b) - 2, Format, ap);
    va_end(ap);
    if (n < 0) n = (int)strlen(b);
    b[n++] = '\n';
    return NT_SUCCESS(NetTcpSend(l->Sock, b, (ULONG)n, 15000));
}

BOOLEAN AspSendBytes(ASP_LINK *l, const VOID *Data, ULONG Length)
{
    return !Length || NT_SUCCESS(NetTcpSend(l->Sock, Data, Length, 30000));
}

/* ------------------------------------------------------------ the client */
static VOID Fail(ASP_CLIENT *c, PCSTR Why)
{
    strncpy(c->Error, Why, sizeof(c->Error) - 1);
    c->Error[sizeof(c->Error) - 1] = 0;
}

NTSTATUS AspcConnect(ASP_CLIENT *c, PCSTR Host, PCSTR User, PCSTR Password)
{
    memset(c, 0, sizeof(*c));
    ULONG a;
    NTSTATUS st;
    if (!NetParseAddress(Host, &a)) {
        st = NetResolve(Host, &a, 5000);
        if (!NT_SUCCESS(st)) { _snprintf(c->Error, sizeof(c->Error), "There's no server called \"%s\" (the name couldn't be looked up).", Host); return st; }
    }
    st = NetTcpConnect(a, ASP_PORT, 8000, &c->Link.Sock);
    if (!NT_SUCCESS(st)) {
        _snprintf(c->Error, sizeof(c->Error), st == STATUS_CONNECTION_REFUSED
                  ? "%s isn't running Remote Administration or File Server (nothing answered on port 4040)."
                  : "%s can't be reached. Check its address and that it's on.", Host);
        return st;
    }
    c->Connected = TRUE;
    CHAR line[200];
    if (!AspReadLine(&c->Link, line, sizeof(line), 8000) || strncmp(line, "+OK", 3)) {
        Fail(c, "That computer answered, but it isn't an ApexOS 2003 Server.");
        AspcClose(c);
        return STATUS_UNSUCCESSFUL;
    }
    strncpy(c->Server, line[3] == ' ' ? line + 4 : line + 3, sizeof(c->Server) - 1);
    if (!AspcCommand(c, line, sizeof(line), "LOGIN %s|%s", User, Password && Password[0] ? Password : "-")) {
        _snprintf(c->Error, sizeof(c->Error), "The server didn't let you in: %s", line);
        AspcClose(c);
        return STATUS_ACCESS_DENIED;
    }
    c->Admin = strstr(line, "administrator") != NULL;
    return STATUS_SUCCESS;
}

BOOLEAN AspcCommand(ASP_CLIENT *c, PCHAR Reply, ULONG Size, PCSTR Format, ...)
{
    CHAR b[1024], line[400];
    if (!c->Connected) { Fail(c, "Not connected."); if (Reply && Size) Reply[0] = 0; return FALSE; }
    va_list ap;
    va_start(ap, Format);
    _vsnprintf(b, sizeof(b), Format, ap);
    va_end(ap);
    if (!AspSend(&c->Link, "%s", b) || !AspReadLine(&c->Link, line, sizeof(line), 20000)) {
        Fail(c, "The connection to the server was lost.");
        AspcClose(c);
        if (Reply && Size) strncpy(Reply, c->Error, Size - 1), Reply[Size - 1] = 0;
        return FALSE;
    }
    BOOLEAN ok = !strncmp(line, "+OK", 3);
    PCSTR rest = line + (ok ? 3 : !strncmp(line, "-ERR", 4) ? 4 : 0);
    while (*rest == ' ') rest++;
    if (Reply && Size) { strncpy(Reply, rest, Size - 1); Reply[Size - 1] = 0; }
    if (!ok) Fail(c, rest);
    return ok;
}

ULONG AspcReadList(ASP_CLIENT *c, PCSTR Reply, PCHAR Out, ULONG Width, ULONG Max)
{
    ULONG count = 0, got = 0;
    for (PCSTR p = Reply; *p >= '0' && *p <= '9'; p++) count = count * 10 + (ULONG)(*p - '0');
    CHAR line[400];
    for (ULONG i = 0; i < count; i++) {
        if (!AspReadLine(&c->Link, line, sizeof(line), 20000)) { Fail(c, "The connection to the server was lost."); AspcClose(c); break; }
        if (got < Max) { strncpy(Out + got * Width, line, Width - 1); Out[got * Width + Width - 1] = 0; got++; }
    }
    return got;
}

VOID AspcClose(ASP_CLIENT *c)
{
    if (c->Link.Sock) {
        if (c->Connected) { NetTcpSend(c->Link.Sock, "QUIT\n", 5, 1000); }
        NetTcpClose(c->Link.Sock);
    }
    c->Link.Sock = NULL;
    c->Link.Len = c->Link.Pos = 0;
    c->Connected = FALSE;
}
