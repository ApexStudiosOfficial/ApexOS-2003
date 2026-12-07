/*
 * http.h - the HTTP client (http.c)
 */
#pragma once
#define HTTP_URL_MAX 2048
#define HTTP_USER_AGENT "Mozilla/5.0 (compatible; ApexThundershock/2.0; ApexOS 2003)"

typedef struct _HTTP_URL {
    CHAR Scheme[8];
    CHAR Host[128];
    USHORT Port;
    BOOLEAN Secure;
    CHAR Path[HTTP_URL_MAX];        /* with the query */
} HTTP_URL;

typedef struct _HTTP_RESPONSE {
    ULONG Status;                   /* 200, 404 ... (0 if nothing came) */
    CHAR ContentType[96];
    CHAR FinalUrl[HTTP_URL_MAX];    /* after redirects */
    PCHAR Headers;                  /* the raw header block */
    PUCHAR Body;                    /* NUL-terminated */
    ULONG BodyLen, BodyCap;
    volatile ULONG Progress;        /* bytes so far, for a status bar */
    BOOLEAN CertificateError;
    CHAR Error[160];
} HTTP_RESPONSE;

BOOLEAN  HttpParseUrl(PCSTR Url, HTTP_URL *U);
VOID     HttpFormatUrl(const HTTP_URL *U, PCHAR Out, ULONG Size);
VOID     HttpResolveUrl(PCSTR Base, PCSTR Link, PCHAR Out, ULONG Size);
VOID     HttpUrlEncode(PCSTR In, PCHAR Out, ULONG Size);
/* GET (Method NULL), POST (with a body) or HEAD; follows redirects. Free with HttpFree. */
NTSTATUS HttpRequest(PCSTR Url, PCSTR Method, PCSTR ContentType, const VOID *Post, ULONG PostLen,
                     HTTP_RESPONSE *R, volatile BOOLEAN *Cancel);
/* the same, with a script's own request headers ("Name: value\r\n" lines; Milestone 33) and any method */
NTSTATUS HttpRequestEx(PCSTR Url, PCSTR Method, PCSTR ContentType, const VOID *Post, ULONG PostLen, PCSTR ExtraHeaders,
                       HTTP_RESPONSE *R, volatile BOOLEAN *Cancel);
VOID     HttpFree(HTTP_RESPONSE *R);
VOID     HttpCookieSet(PCSTR Host, PCSTR Cookie);              /* "name=value; path=/..." */
VOID     HttpCookieGet(PCSTR Host, PCHAR Out, ULONG Size);     /* "a=1; b=2" */
