/*
 * browser.c - Apex Thundershock, ApexOS's web browser (Apex Browser until
 * Milestone 30).
 *
 * Tabs (Ctrl+T, Ctrl+W, Ctrl+Tab), Back, Forward, Refresh/Stop and Home, an
 * address bar that also searches, a bubble that shows where links go, forms
 * (text boxes, check boxes, lists, buttons - GET and POST), pictures, secure
 * sites over TLS 1.2 and JavaScript (webjs.c).
 *
 * Each tab keeps its own page, history and address; the one on screen lives
 * in this file's globals, and switching tabs swaps them (TABSTATE).
 *
 * Each page loads on its own worker thread ("WebPage"): it downloads the
 * page and its style sheets, parses and styles it, hands the document over,
 * then fetches the pictures one by one. The desktop thread lays out, paints
 * and decodes the pictures (one per pass, so the window stays responsive).
 */
#include "web.h"

SHWINDOW BrowserWindow;

/* Apex Thundershock 1.0 (Apex99) looks like Internet Explorer 5: no tabs; a menu bar, the Standard Buttons with
   their names under them, the Address bar with Go and Links, the logo at the right, a status bar */
#define TAB_H      0
#define MENU_H     21
#define TOOL_H     46                       /* the Standard Buttons */
#define ADDR_H     26                       /* the Address bar */
#define LIVE_H     36                       /* the Apex Live Toolbar, when Apex Live put it in */
static BOOLEAN LiveBarOn(VOID);
static BOOLEAN LiveFocus;                   /* typing in its search box */
#define INFO_H     24                       /* ApexOS 2003: XP SP2's Information Bar (a pop-up was blocked) */
#define BAR_H      (MENU_H + TOOL_H + ADDR_H + (LiveBarOn() ? LIVE_H : 0) + (PopupBlocked[0] ? INFO_H : 0))
#define STATUS_H   22                       /* IE5's status bar: the message, the progress, the zone */
#define MAX_TABS   10
#define APP_NAME   "Apex Thundershock"
#define SCROLL_W   16
#define HISTORY    40
#define HOME_URL   "apex://start"
#define SEARCH_URL "https://html.duckduckgo.com/html/?q="

enum { BR_BACK = EL_FIRST, BR_FORWARD, BR_REFRESH, BR_HOME, BR_ADDRESS, BR_GO, BR_PAGE, BR_SCROLL, BR_NEWTAB, BR_MENU,
       BR_STOP, BR_SEARCH, BR_INFOBAR, BR_MBAR,   /* + the menu bar's title */
       BR_TAB = 60, BR_TABCLOSE = 80,
       BR_LV_ENGINE = 120, BR_LV_SEARCH, BR_LV_GO, BR_LV_CLOSE, BR_LV_BUTTON = 130 };
enum { CMD_NEWTAB = 200, CMD_CLOSETAB, CMD_HOME, CMD_ABOUT, CMD_LIVEBAR, CMD_OPTIONS, CMD_STOP, CMD_REFRESH, CMD_COPYADDR,
       CMD_CLOSE, CMD_SEARCHPAGE, CMD_ENGINE = 220 };

/* ------------------------------------------------------------ a page being loaded */
typedef struct _PAGELOAD {
    struct _PAGELOAD *Next;                 /* the retired list */
    CHAR Url[HTTP_URL_MAX];
    PCHAR Post;
    ULONG PostLen;
    LONG Viewport;
    volatile BOOLEAN Cancel;
    volatile LONG Phase;                    /* 0 downloading, 1 the document is ready, 2 pictures, 3 finished */
    volatile ULONG Bytes;
    volatile ULONG ImagesDone, ImagesTotal;
    WDOC *Doc;
    BOOLEAN Adopted;                        /* the window took the document */
    HTTP_RESPONSE *Resp;                    /* while downloading, for the byte count */
} PAGELOAD;

/* Thundershock Options (Milestone 38), in C:\ApexOS\thundershock.ini: everything on by default */
static struct { BOOLEAN Js, Css, Pictures, Modern; int Search; } Opt = { TRUE, TRUE, TRUE, TRUE, 2 };
static VOID OptLoad(VOID);
static PCSTR AddressSearchUrl(VOID);

static PAGELOAD *Load;                      /* the page in the window (or coming) */
static PAGELOAD *Retired;                   /* replaced loads whose threads may still run */
static WDOC *Doc;
static WLAYOUT Lay;
static LONG ScrollY, LayoutWidth = -1;
static BOOLEAN RelayoutPending;
static ULONGLONG RelayoutAt, RefreshAt;
static CHAR RefreshUrl[HTTP_URL_MAX];
static LONG RestoreScroll = -1;

static struct { CHAR Url[HTTP_URL_MAX]; LONG Scroll; } *History;
static int HistCount, HistPos = -1;

static SH_EDIT Address;
static CHAR AddressUrl[HTTP_URL_MAX];       /* the full address the box shows (it may be cut short) */
static BOOLEAN AddressFocus;
static WNODE *Focus;                        /* a form field */
static WNODE *HotLink, *HotNode;
static CHAR Status[300];
static CHAR PopupBlocked[HTTP_URL_MAX];      /* ApexOS 2003: the pop-up the blocker stopped (the Information Bar shows) */
static CHAR TitleBuf[200];
static BOOLEAN CaretOn;
static ULONGLONG CaretAt;
static LONG DragY0, DragScroll0;
static WNODE *MenuSelect;

/* ------------------------------------------------------------ built-in pages */
static const char StartPage[] =                /* ApexOS 2003: the start page as a portal of 2003 would have built it */
    "<html><head><title>Apex Online - Start Page</title><style>"
    "body{margin:0;background:#ffffff;font-family:Tahoma,Verdana,Arial,sans-serif;font-size:12px;color:#000}"
    "a{color:#0033cc}a:visited{color:#663399}td{font-size:12px}.bb td{font-size:11px}"
    ".hd{background:#003399;border-bottom:4px solid #ff9900}"
    ".hd td{color:#fff}.logo{font-size:26px;font-weight:bold;color:#fff}.logo b{color:#ffcc33}"
    ".nav{background:#e3ebfb;border-bottom:1px solid #a0b4e0;padding:4px 8px;font-size:11px}"
    ".nav a{color:#003399;font-weight:bold;text-decoration:none;margin-right:12px}"
    ".srch{background:#f2f5fd;border:1px solid #a0b4e0;padding:8px}"
    ".box{border:1px solid #a0b4e0;margin-bottom:10px}"
    ".bh{background:#6b8ed6;color:#fff;font-weight:bold;padding:3px 6px;font-size:12px}"
    ".bb{padding:6px 8px;font-size:11px;line-height:150%}"
    ".hl{font-size:13px;font-weight:bold;color:#003399}"
    ".tip{background:#fffbe6;border:1px solid #e6c96b;padding:6px 8px;font-size:11px}"
    ".ft{font-size:10px;color:#666;text-align:center;padding:10px;border-top:1px solid #ccc}"
    "</style></head><body>"
    "<table width='100%' cellpadding=0 cellspacing=0 class=hd><tr>"
    "<td style='padding:8px 12px'><span class=logo><b>Apex</b> Online</span><br><span style='font-size:11px;color:#c8d6ff'>Your start page for ApexOS 2003</span></td>"
    "<td align=right style='padding:8px 12px;font-size:11px;color:#c8d6ff'>Welcome! <a href='https://html.duckduckgo.com/html/' style='color:#fff'>Search</a> | <a href='apex://start' style='color:#fff'>Home</a></td></tr></table>"
    "<div class=nav><a href='https://lite.cnn.com/'>News</a><a href='https://en.wikipedia.org/wiki/Main_Page'>Reference</a>"
    "<a href='https://www.gutenberg.org/'>Books</a><a href='https://news.ycombinator.com/'>Tech</a><a href='https://text.npr.org/'>Radio</a>"
    "<a href='http://frogfind.com/'>Simple Web</a><a href='https://wiby.me/'>Classic Web</a></div>"
    "<table width='100%' cellpadding=10 cellspacing=0><tr>"
    "<td valign=top>"
    "<div class=srch><form action='https://html.duckduckgo.com/html/' method=get><b style='color:#003399'>Search the Web</b>&nbsp; "
    "<input type=text name=q size=36> <input type=submit value='Search'></form></div><br>"
    "<span class=hl>Welcome to ApexOS 2003!</span><br>"
    "<p style='font-size:12px'>Apex Thundershock 6 is ready to go. Type an address in the Address bar, search the Web above, "
    "or start with one of these sites.</p>"
    "<div class=box><div class=bh>Today's Picks</div><div class=bb>"
    "<table width='100%' cellpadding=4 cellspacing=0>"
    "<tr><td width='50%' valign=top style='font-size:11px'><a href='http://frogfind.com/'><b>FrogFind</b></a><br>The search engine that makes the Web simple again.</td>"
    "<td valign=top><a href='http://68k.news/'><b>68k.news</b></a><br>Today's headlines, made for vintage computers.</td></tr>"
    "<tr><td valign=top><a href='https://en.wikipedia.org/wiki/Main_Page'><b>Wikipedia</b></a><br>The free encyclopedia anyone can edit.</td>"
    "<td valign=top><a href='https://www.gutenberg.org/'><b>Project Gutenberg</b></a><br>Thousands of free books to read.</td></tr>"
    "<tr><td valign=top><a href='https://wiby.me/'><b>Wiby</b></a><br>A search engine for the classic Web.</td>"
    "<td valign=top><a href='http://info.cern.ch/hypertext/WWW/TheProject.html'><b>The First Web Site</b></a><br>Where it all began.</td></tr>"
    "</table></div></div>"
    "<div class=tip><b>New in Thundershock 6:</b> the pop-up blocker. When a site tries to open a pop-up window, the yellow "
    "Information Bar tells you, and you can choose to see it anyway.</div>"
    "</td>"
    "<td width=190 valign=top>"
    "<div class=box><div class=bh>Channels</div><div class=bb>"
    "<a href='https://lite.cnn.com/'>News</a><br><a href='https://text.npr.org/'>Radio</a><br>"
    "<a href='https://en.wikipedia.org/wiki/Main_Page'>Reference</a><br><a href='https://www.gutenberg.org/'>Books</a><br>"
    "<a href='https://news.ycombinator.com/'>Computing</a><br><a href='http://info.cern.ch/hypertext/WWW/TheProject.html'>Web History</a></div></div>"
    "<div class=box><div class=bh>Tips</div><div class=bb>"
    "Press <b>F5</b> to refresh a page.<br>Press <b>Alt+Left Arrow</b> to go back.<br>Press <b>Ctrl+L</b> to type an address.<br>"
    "Secure sites (https) work when they offer TLS 1.2.</div></div>"
    "</td></tr></table>"
    "<div class=ft>&copy; 2003 ApexSoft. All rights reserved. | Apex Online</div>"
    "</body></html>";

static PCHAR BuildPage(PCSTR Title, PCSTR Heading, PCSTR Body, PCSTR Detail, PULONG Len)
{
    ULONG n = 2048 + (ULONG)strlen(Body) + (Detail ? (ULONG)strlen(Detail) : 0);
    PCHAR p = ExAllocatePoolWithTag(NonPagedPool, n, 'gPbW');
    if (!p) return NULL;
    _snprintf(p, n,
        "<html><head><title>%s</title><style>body{font-family:sans-serif;margin:40px 60px;color:#222;background:#fff}"
        "h1{font-size:24px;color:#1f4e8c;font-weight:normal}p{font-size:15px;line-height:1.5}"
        ".d{color:#666;font-size:13px;border-top:1px solid #ddd;padding-top:8px;margin-top:24px}</style></head>"
        "<body><h1>%s</h1><p>%s</p>%s%s%s<p><a href='apex://start'>Go to the start page</a></p></body></html>",
        Title, Heading, Body, Detail ? "<p class=d>" : "", Detail ? Detail : "", Detail ? "</p>" : "");
    *Len = (ULONG)strlen(p);
    return p;
}

/* text into HTML-safe text */
static PCHAR Escape(PCSTR S, ULONG Len, PULONG OutLen)
{
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, Len * 5 + 64, 'gPbW');
    if (!o) return NULL;
    ULONG k = 0;
    for (ULONG i = 0; i < Len; i++) {
        CHAR c = S[i];
        if (c == '<') { memcpy(o + k, "&lt;", 4); k += 4; }
        else if (c == '>') { memcpy(o + k, "&gt;", 4); k += 4; }
        else if (c == '&') { memcpy(o + k, "&amp;", 5); k += 5; }
        else o[k++] = c;
    }
    o[k] = 0;
    *OutLen = k;
    return o;
}

/* file:///C:/folder/page.html -> C:\folder\page.html */
static BOOLEAN FilePath(PCSTR Url, PWCHAR Out, ULONG Chars)
{
    if (_strnicmp(Url, "file:", 5)) return FALSE;
    PCSTR p = Url + 5;
    while (*p == '/') p++;
    ULONG n = 0;
    for (; *p && n + 1 < Chars; p++) {
        CHAR c = *p;
        if (c == '%' && isxdigit((UCHAR)p[1]) && isxdigit((UCHAR)p[2])) {
            c = (CHAR)(((isdigit((UCHAR)p[1]) ? p[1] - '0' : (p[1] | 32) - 'a' + 10) << 4) | (isdigit((UCHAR)p[2]) ? p[2] - '0' : (p[2] | 32) - 'a' + 10));
            p += 2;
        }
        Out[n++] = c == '/' ? L'\\' : (WCHAR)(UCHAR)c;
    }
    Out[n] = 0;
    return n > 2;
}

/* ------------------------------------------------------------ the worker */
/* a script's text for the page (an ApexJsMalloc'd copy), on the loader's thread */
static PCHAR FetchScript(PVOID Ctx, PCSTR Url, PULONG Len)
{
    PAGELOAD *P = Ctx;
    PCHAR out = NULL;
    WCHAR fpath[260];
    if (FilePath(Url, fpath, ARRAYSIZE(fpath))) {
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(fpath, &d, &n))) {
            out = ApexJsMalloc(n + 1);
            if (out) { memcpy(out, d, n); out[n] = 0; *Len = n; }
            ExFreePool(d);
        }
        return out;
    }
    if (_strnicmp(Url, "http", 4) || P->Cancel) return NULL;
    HTTP_RESPONSE *R = ExAllocatePoolZero(NonPagedPool, sizeof(HTTP_RESPONSE), 'pRbW');
    if (!R) return NULL;
    if (NT_SUCCESS(HttpRequest(Url, NULL, NULL, NULL, 0, R, &P->Cancel)) && R->Status == 200 && R->Body && R->BodyLen < (4u << 20)) {
        out = ApexJsMalloc(R->BodyLen + 1);
        if (out) { memcpy(out, R->Body, R->BodyLen); out[R->BodyLen] = 0; *Len = R->BodyLen; }
    }
    HttpFree(R);
    ExFreePool(R);
    return out;
}

static VOID PageWorker(PVOID Context)
{
    PAGELOAD *P = Context;
    PUCHAR body = NULL;
    ULONG len = 0;
    CHAR type[96] = "text/html";
    CHAR url[HTTP_URL_MAX];
    strcpy(url, P->Url);
    HTTP_RESPONSE *R = ExAllocatePoolZero(NonPagedPool, sizeof(HTTP_RESPONSE), 'pRbW');
    BOOLEAN ownBody = FALSE;                    /* body is R->Body */
    WCHAR fpath[260];

    if (!_strnicmp(url, "apex:", 5) || !_stricmp(url, "about:home")) {
        body = (PUCHAR)StartPage;
        len = sizeof(StartPage) - 1;
    } else if (!_stricmp(url, "about:blank")) {
        body = (PUCHAR)"<html><head><title>Blank page</title></head><body></body></html>";
        len = (ULONG)strlen((PCSTR)body);
    } else if (FilePath(url, fpath, ARRAYSIZE(fpath))) {
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(fpath, &d, &n))) {
            body = d; len = n; ownBody = TRUE;
            if (R) { R->Body = d; R->BodyLen = n; }
            ULONG ul = (ULONG)strlen(url);
            if (ul > 4 && (!_stricmp(url + ul - 4, ".txt") || !_stricmp(url + ul - 4, ".ini") || !_stricmp(url + ul - 4, ".log"))) strcpy(type, "text/plain");
            else if (ul > 4 && (!_stricmp(url + ul - 4, ".png") || !_stricmp(url + ul - 4, ".jpg") || !_stricmp(url + ul - 4, ".gif") || !_stricmp(url + ul - 5, ".jpeg") ||
                                !_stricmp(url + ul - 5, ".webp") || !_stricmp(url + ul - 4, ".svg"))) strcpy(type, "image/");
        } else {
            body = (PUCHAR)BuildPage("Can't find the file", APP_NAME " can't find this file", "Check the name and try again.", url, &len);
            ownBody = 2;
        }
    } else if (R) {
        P->Resp = R;
        NTSTATUS st = HttpRequest(url, P->Post ? "POST" : NULL, P->Post ? "application/x-www-form-urlencoded" : NULL, P->Post, P->PostLen, R, &P->Cancel);
        P->Resp = NULL;
        if (P->Cancel) goto done;
        if (R->FinalUrl[0]) strcpy(url, R->FinalUrl);
        if (!NT_SUCCESS(st) || !R->Status) {
            PCSTR why = R->Error[0] ? R->Error : "The site didn't answer.";
            if (R->CertificateError)
                body = (PUCHAR)BuildPage("Security problem", "There's a problem with this site's security certificate", why,
                                         "The page wasn't opened, because someone could be pretending to be the site.", &len);
            else
                body = (PUCHAR)BuildPage("Can't reach this page", APP_NAME " can't reach this page", why,
                                         "Check the address, and that this computer is connected to a network (Control Panel, Network).", &len);
            ownBody = 2;
        } else {
            body = R->Body;
            len = R->BodyLen;
            ownBody = TRUE;
            if (R->ContentType[0]) strncpy(type, R->ContentType, sizeof(type) - 1);
            if (!body) { body = (PUCHAR)""; len = 0; ownBody = FALSE; }
        }
    }
    if (!body) goto done;

    /* what kind of thing came */
    PUCHAR html = body;
    ULONG hlen = len;
    PCHAR made = NULL;
    BOOLEAN image = !_strnicmp(type, "image/", 6);
    if (image) {
        CHAR esc[HTTP_URL_MAX + 200];
        _snprintf(esc, sizeof(esc), "<html><head><title>Picture</title></head><body style='margin:0;background:#222;text-align:center'>"
                  "<img src=\"%s\"></body></html>", url);
        made = ExAllocatePoolWithTag(NonPagedPool, strlen(esc) + 1, 'gPbW');
        if (made) { strcpy(made, esc); html = (PUCHAR)made; hlen = (ULONG)strlen(made); }
    } else if (!_strnicmp(type, "text/plain", 10) || !_strnicmp(type, "text/css", 8) || !_strnicmp(type, "application/json", 16) ||
               !_strnicmp(type, "text/javascript", 15) || !_strnicmp(type, "application/javascript", 22)) {
        ULONG el;
        PCHAR e = Escape((PCSTR)body, MIN(len, 4u << 20), &el);
        if (e) {
            made = ExAllocatePoolWithTag(NonPagedPool, el + 128, 'gPbW');
            if (made) {
                strcpy(made, "<html><body><pre style='white-space:pre-wrap'>");
                memcpy(made + strlen(made), e, el + 1);
                strcat(made, "</pre></body></html>");
                html = (PUCHAR)made;
                hlen = (ULONG)strlen(made);
            }
            ExFreePool(e);
        }
    } else if (_strnicmp(type, "text/html", 9) && _strnicmp(type, "application/xhtml", 17) && _strnicmp(type, "text/xml", 8) &&
               _strnicmp(type, "application/xml", 15) && len && body[0] != '<' && !(len > 3 && body[0] == 0xEF)) {
        CHAR msg[300];
        _snprintf(msg, sizeof(msg), "This is a file of type <b>%s</b> (%u KB), which " APP_NAME " can't show.", type, (ULONG)(len + 1023) / 1024);
        made = BuildPage("Can't show this file", APP_NAME " can't show this kind of file", msg, url, &hlen);
        if (made) html = (PUCHAR)made;
    }
    ULONGLONG t0 = KeQueryTickCount();
    BOOLEAN ours = made != NULL;            /* a page we made: no scripts */
    WDOC *D = WebParseHtml(url, type, html, hlen);
    DbgPrint("Web: %s: %u bytes, parsed in %u ms (%u nodes)\n", url, hlen, (ULONG)(KeQueryTickCount() - t0), D ? D->NodeCount : 0);
    if (made) ExFreePool(made);
    if (!D) goto done;
    D->Status = R ? R->Status : 200;
    D->ViewportWidth = P->Viewport;
    if (!ours) D->Options = (Opt.Css ? 0 : WOPT_NO_CSS) | (Opt.Modern ? 0 : WOPT_NO_MODERN);

    /* style sheets */
    WNODE *links[10];
    ULONG nl = D->Options & WOPT_NO_CSS ? 0 : WebStyleLinks(D, links, ARRAYSIZE(links));
    HTTP_RESPONSE *SR = ExAllocatePoolWithTag(NonPagedPool, sizeof(HTTP_RESPONSE), 'pRbW');
    for (ULONG i = 0; i < nl && SR && !P->Cancel; i++) {
        CHAR su[HTTP_URL_MAX];
        HttpResolveUrl(D->Url, WebAttr(links[i], "href"), su, sizeof(su));
        if (_strnicmp(su, "http", 4)) continue;
        if (NT_SUCCESS(HttpRequest(su, NULL, NULL, NULL, 0, SR, &P->Cancel)) && SR->Status == 200 && SR->Body && SR->BodyLen < (2u << 20)) {
            links[i]->Value = WebStrDup(&D->Arena, (PCSTR)SR->Body, SR->BodyLen);
            links[i]->ValueLen = SR->BodyLen;
        }
        HttpFree(SR);
    }
    if (SR) ExFreePool(SR);
    if (P->Cancel) { WebFreeDocument(D); goto done; }
    /* the page's scripts, before it's styled and shown */
    if (!image && !ours && Opt.Js) WebJsRunScripts(D, FetchScript, P);
    if (P->Cancel) { WebFreeDocument(D); goto done; }
    t0 = KeQueryTickCount();
    WebComputeStyles(D);
    DbgPrint("Web: styled in %u ms (%u style sheets)\n", (ULONG)(KeQueryTickCount() - t0), nl);
    WebCollectImages(D);
    /* a picture opened on its own: we already have it */
    if (image && D->Images && ownBody == TRUE && R && R->Body) {
        D->Images->Data = R->Body;
        D->Images->DataLen = R->BodyLen;
        R->Body = NULL;
        ownBody = FALSE;
        D->Images->State = IMG_LOADING;
    }
    P->ImagesTotal = D->ImageCount;
    P->Doc = D;
    P->Phase = 1;

    /* the pictures */
    if (ownBody == 2) ExFreePool(body);
    ownBody = FALSE;
    if (R) HttpFree(R);
    for (WIMG *im = D->Images; im && !P->Cancel; im = im->Next) {
        if (im->State != IMG_WAITING) { P->ImagesDone++; continue; }
        if (!R) break;
        if (!Opt.Pictures && !image) { im->State = IMG_FAILED; P->ImagesDone++; continue; }
        NTSTATUS st = HttpRequest(im->Url, NULL, NULL, NULL, 0, R, &P->Cancel);
        if (NT_SUCCESS(st) && R->Status == 200 && R->Body && R->BodyLen && R->BodyLen < (6u << 20)) {
            im->Data = R->Body;
            im->DataLen = R->BodyLen;
            R->Body = NULL;
            im->State = IMG_LOADING;          /* the desktop thread decodes it */
        } else im->State = IMG_FAILED;
        HttpFree(R);
        P->ImagesDone++;
        P->Phase = 2;
    }
done:
    if (ownBody == 2 && body) ExFreePool(body);
    if (R) { if (ownBody != 2) HttpFree(R); ExFreePool(R); }
    P->Phase = 3;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ------------------------------------------------------------ navigation */
static RECT PageRect(RECT c) { return (RECT){ c.left, c.top + BAR_H, c.right - SCROLL_W, c.bottom - STATUS_H }; }

static CHAR Fragment[128];
static WNODE *FindAnchor(WNODE *n, PCSTR Name);

static VOID SetTitle(VOID)
{
    if (Doc && Doc->Title[0] && strcmp(Doc->Title, APP_NAME)) _snprintf(TitleBuf, sizeof(TitleBuf), "%s - " APP_NAME, Doc->Title);
    else strcpy(TitleBuf, APP_NAME);
    BrowserWindow.Title = TitleBuf;
    ShInvalidateTaskbar();
}

static VOID SetAddress(PCSTR Url)
{
    strncpy(AddressUrl, Url, sizeof(AddressUrl) - 1);
    AddressUrl[sizeof(AddressUrl) - 1] = 0;
    ShEditSet(&Address, !strcmp(Url, HOME_URL) ? "" : Url, FALSE);
}

static VOID RetireLoad(VOID)
{
    if (!Load) return;
    Load->Cancel = TRUE;
    if (Load->Resp) { }
    Load->Next = Retired;
    Retired = Load;
    Load = NULL;
}

/* free loads whose threads have finished */
static BOOLEAN DocShown(WDOC *D);
static VOID Reap(VOID)
{
    for (PAGELOAD **pp = &Retired; *pp;) {
        PAGELOAD *p = *pp;
        if (p->Phase == 3) {
            *pp = p->Next;
            if (p->Doc && !DocShown(p->Doc)) WebFreeDocument(p->Doc);
            if (p->Post) ExFreePool(p->Post);
            ExFreePool(p);
        } else pp = &p->Next;
    }
}

static VOID StartLoad(PCSTR Url, PCSTR Post, ULONG PostLen)
{
    RetireLoad();
    PAGELOAD *P = ExAllocatePoolZero(NonPagedPool, sizeof(PAGELOAD), 'dLbW');
    if (!P) return;
    strncpy(P->Url, Url, sizeof(P->Url) - 1);
    /* the #fragment is for us, not the server */
    PCHAR frag = _strnicmp(Url, "apex:", 5) ? strchr(P->Url, '#') : NULL;
    Fragment[0] = 0;
    if (frag) { strncpy(Fragment, frag + 1, sizeof(Fragment) - 1); *frag = 0; }
    if (Post) {
        P->Post = ExAllocatePoolWithTag(NonPagedPool, PostLen + 1, 'dLbW');
        if (P->Post) { memcpy(P->Post, Post, PostLen); P->PostLen = PostLen; }
    }
    RECT c = ShClientRect(&BrowserWindow);
    RECT pr = PageRect(c);
    P->Viewport = MAX(pr.right - pr.left, 320);
    Load = P;
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, PageWorker, P, 9, "WebPage"))) {
        Load = NULL;
        ExFreePool(P);
        strcpy(Status, APP_NAME " couldn't start loading the page.");
        return;
    }
    _snprintf(Status, sizeof(Status), "Opening %s...", Url);
    DbgPrint("Web: [%u] start loading %s\n", (ULONG)KeQueryTickCount(), Url);
    RefreshAt = 0;
    ShInvalidateWindow(&BrowserWindow);
}

/* what was typed into an address */
static VOID Normalize(PCSTR In, PCHAR Out, ULONG Size)
{
    while (*In == ' ') In++;
    CHAR t[HTTP_URL_MAX];
    strncpy(t, In, sizeof(t) - 1);
    t[sizeof(t) - 1] = 0;
    ULONG n = (ULONG)strlen(t);
    while (n && t[n - 1] == ' ') t[--n] = 0;
    if (!n) { strncpy(Out, HOME_URL, Size); return; }
    if (strstr(t, "://") || !_strnicmp(t, "about:", 6) || !_strnicmp(t, "apex:", 5) || !_strnicmp(t, "file:", 5)) { strncpy(Out, t, Size - 1); Out[Size - 1] = 0; return; }
    /* C:\folder\page.html */
    if (n > 2 && t[1] == ':' && (t[2] == '\\' || t[2] == '/')) {
        _snprintf(Out, Size, "file:///%s", t);
        for (PCHAR p = Out; *p; p++) if (*p == '\\') *p = '/';
        return;
    }
    BOOLEAN space = strchr(t, ' ') != NULL, dot = strchr(t, '.') != NULL;
    if (space || !dot) {
        if (!_stricmp(t, "localhost") || !strncmp(t, "localhost:", 10)) { _snprintf(Out, Size, "http://%s/", t); return; }
        CHAR q[HTTP_URL_MAX];
        HttpUrlEncode(t, q, sizeof(q) - 64);
        _snprintf(Out, Size, "%s%s", AddressSearchUrl(), q);
        return;
    }
    _snprintf(Out, Size, "http://%s", t);
}

static VOID SaveScroll(VOID)
{
    if (HistPos >= 0 && HistPos < HistCount) History[HistPos].Scroll = ScrollY;
}

static VOID Navigate(PCSTR Url, PCSTR Post, ULONG PostLen)
{
    PopupBlocked[0] = 0;                            /* a new page: the Information Bar goes */
    if (!History) History = ExAllocatePoolZero(NonPagedPool, sizeof(*History) * HISTORY, 'tsHW');
    if (!strncmp(Url, "javascript:", 11)) { strcpy(Status, APP_NAME " runs a page's scripts, not ones typed as an address."); ShInvalidateWindow(&BrowserWindow); return; }
    if (!strncmp(Url, "mailto:", 7)) { _snprintf(Status, sizeof(Status), "E-mail: %s", Url + 7); ShInvalidateWindow(&BrowserWindow); return; }
    SaveScroll();
    if (History) {
        if (HistPos + 1 >= HISTORY) { memmove(&History[0], &History[1], sizeof(*History) * (HISTORY - 1)); HistPos--; }
        HistPos++;
        strncpy(History[HistPos].Url, Url, HTTP_URL_MAX - 1);
        History[HistPos].Scroll = 0;
        HistCount = HistPos + 1;
    }
    RestoreScroll = 0;
    SetAddress(Url);
    StartLoad(Url, Post, PostLen);
}

static VOID GoHistory(int Delta)
{
    int to = HistPos + Delta;
    if (!History || to < 0 || to >= HistCount) return;
    SaveScroll();
    HistPos = to;
    RestoreScroll = History[to].Scroll;
    SetAddress(History[to].Url);
    StartLoad(History[to].Url, NULL, 0);
}

static VOID Refresh(VOID)
{
    if (Load && Load->Phase < 3) {                  /* Stop */
        Load->Cancel = TRUE;
        strcpy(Status, "Stopped.");
        ShInvalidateWindow(&BrowserWindow);
        return;
    }
    RestoreScroll = ScrollY;
    StartLoad(AddressUrl[0] ? AddressUrl : HOME_URL, NULL, 0);
}

/* ------------------------------------------------------------ layout */
static VOID DoLayout(BOOLEAN KeepScroll)
{
    if (!Doc) return;
    RECT c = ShClientRect(&BrowserWindow);
    RECT pr = PageRect(c);
    LONG w = MAX(pr.right - pr.left, 200);
    ULONGLONG t0 = KeQueryTickCount();
    Doc->ViewportHeight = MAX(pr.bottom - pr.top, 200);
    WebLayout(Doc, &Lay, w);
    DbgPrint("Web: laid out in %u ms (%u items, %u px high)\n", (ULONG)(KeQueryTickCount() - t0), Lay.Count, Lay.Height);
    LayoutWidth = w;
    LONG vh = pr.bottom - pr.top;
    LONG maxs = MAX(Lay.Height - vh, 0);
    if (!KeepScroll) ScrollY = 0;
    ScrollY = CLAMP(ScrollY, 0, maxs);
    RelayoutPending = FALSE;
}

static VOID Adopt(PAGELOAD *P)
{
    WDOC *old = Doc;
    Doc = P->Doc;
    P->Adopted = TRUE;
    Focus = NULL;
    HotLink = HotNode = NULL;
    ScrollY = 0;
    /* the previous document belongs to a retired load, or to this window */
    BOOLEAN owned = FALSE;
    for (PAGELOAD *r = Retired; r; r = r->Next) if (r->Doc == old) owned = TRUE;
    if (old && !owned) WebFreeDocument(old);
    DoLayout(FALSE);
    if (RestoreScroll > 0) {
        RECT pr = PageRect(ShClientRect(&BrowserWindow));
        ScrollY = CLAMP(RestoreScroll, 0, MAX(Lay.Height - (pr.bottom - pr.top), 0));
    }
    RestoreScroll = -1;
    if (Fragment[0]) {
        WNODE *t = FindAnchor(Doc->Root, Fragment);
        if (t && t->Y) {
            RECT pr = PageRect(ShClientRect(&BrowserWindow));
            ScrollY = CLAMP(t->Y - 1 - 8, 0, MAX(Lay.Height - (pr.bottom - pr.top), 0));
        }
    }
    /* show the address we ended up at (after redirects) */
    if (strcmp(Doc->Url, AddressUrl) && strncmp(AddressUrl, "apex:", 5)) {
        SetAddress(Doc->Url);
        if (History && HistPos >= 0) strncpy(History[HistPos].Url, Doc->Url, HTTP_URL_MAX - 1);
    }
    if (Doc->RefreshDelay >= 0 && Doc->Refresh[0] && strcmp(Doc->Refresh, Doc->Url)) {
        strcpy(RefreshUrl, Doc->Refresh);
        RefreshAt = ShTicks() + (ULONGLONG)Doc->RefreshDelay * 1000 + 1;
    }
    SetTitle();
}

/* the old document goes with the load that made it (freed by Reap), unless it was the window's own */
static VOID FreeAll(VOID)
{
    RetireLoad();
    for (PAGELOAD *r = Retired; r; r = r->Next) if (r->Doc == Doc) Doc = NULL;
    if (Doc) WebFreeDocument(Doc);
    Doc = NULL;
    WebFreeLayout(&Lay);
}

/* ------------------------------------------------------------ pictures */
static BOOLEAN DecodeOne(VOID)
{
    if (!Doc) return FALSE;
    for (WIMG *im = Doc->Images; im; im = im->Next) {
        if (im->State != IMG_LOADING || !im->Data) continue;
        ApxImageInfo info;
        memset(&info, 0, sizeof(info));
        if (ShDecodePictureData(im->Data, im->DataLen, &info) && info.Width > 0 && info.Height > 0 &&
            (ULONGLONG)info.Width * info.Height <= 6000000ull) {
            im->Pixels = info.Pixels;
            im->Width = info.Width;
            im->Height = info.Height;
            if (info.Delays) ShCodecFree(info.Delays);
            im->State = IMG_READY;
        } else {
            ShFreePicture(&info);
            im->State = IMG_FAILED;
        }
        ExFreePool(im->Data);
        im->Data = NULL;
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------ forms */
static WNODE *FormOf(WNODE *n)
{
    for (WNODE *p = n; p; p = p->Parent) if (p->Tag == TAG_FORM) return p;
    return NULL;
}

static VOID EnsureValue(WNODE *n)
{
    if (n->Value && n->ValueCap > n->ValueLen + 1 && n->ValueCap >= 256) return;
    PCSTR v = n->Value ? n->Value : WebAttr(n, "value");
    ULONG vl = n->Value ? n->ValueLen : v ? (ULONG)strlen(v) : 0;
    ULONG cap = MAX(vl * 2 + 64, 1024u);
    PCHAR b = WebAlloc(&Doc->Arena, cap);
    if (!b) return;
    if (v) memcpy(b, v, vl);
    b[vl] = 0;
    n->Value = b;
    n->ValueLen = vl;
    n->ValueCap = cap;
}

typedef struct { PCHAR Buf; ULONG Len, Cap; } QBUF;

static VOID QAdd(QBUF *Q, PCSTR Name, PCSTR Value, ULONG ValueLen)
{
    if (!Name || !*Name) return;
    CHAR v[1024];
    ULONG vl = MIN(ValueLen, (ULONG)sizeof(v) - 1);
    memcpy(v, Value ? Value : "", vl);
    v[vl] = 0;
    CHAR en[256], ev[3072];
    HttpUrlEncode(Name, en, sizeof(en));
    HttpUrlEncode(v, ev, sizeof(ev));
    ULONG need = (ULONG)(strlen(en) + strlen(ev) + 2);
    if (Q->Len + need + 1 > Q->Cap) return;
    if (Q->Len) Q->Buf[Q->Len++] = '&';
    strcpy(Q->Buf + Q->Len, en); Q->Len += (ULONG)strlen(en);
    Q->Buf[Q->Len++] = '=';
    strcpy(Q->Buf + Q->Len, ev); Q->Len += (ULONG)strlen(ev);
}

static PCSTR OptionValue(WNODE *o)
{
    PCSTR v = WebAttr(o, "value");
    if (v) return v;
    for (WNODE *c = o->First; c; c = c->Next) if (c->Type == N_TEXT) return c->Text;
    return "";
}

static WNODE *Selected(WNODE *sel)
{
    WNODE *first = NULL, *pick = NULL;
    for (WNODE *c = sel->First; c; c = c->Next) {
        WNODE *o = c;
        if (o->Type != N_ELEMENT) continue;
        if (o->Tag == TAG_OPTION) {
            if (!first) first = o;
            if (o->Checked) return o;
            if (!pick && WebAttr(o, "selected")) pick = o;
        } else for (WNODE *d = o->First; d; d = d->Next) if (d->Type == N_ELEMENT && d->Tag == TAG_OPTION) {
            if (!first) first = d;
            if (d->Checked) return d;
            if (!pick && WebAttr(d, "selected")) pick = d;
        }
    }
    return pick ? pick : first;
}

static VOID CollectFields(WNODE *n, QBUF *Q, WNODE *Submitter)
{
    for (WNODE *c = n->First; c; c = c->Next) {
        if (c->Type != N_ELEMENT) continue;
        PCSTR name = WebAttr(c, "name");
        if (WebAttr(c, "disabled")) continue;
        if (c->Tag == TAG_INPUT) {
            PCSTR t = WebAttr(c, "type");
            if (!t) t = "text";
            if (!_stricmp(t, "checkbox") || !_stricmp(t, "radio")) {
                if (c->Checked) { PCSTR v = WebAttr(c, "value"); QAdd(Q, name, v ? v : "on", v ? (ULONG)strlen(v) : 2); }
            } else if (!_stricmp(t, "submit") || !_stricmp(t, "image")) {
                if (c == Submitter) {
                    PCSTR v = WebAttr(c, "value");
                    if (!_stricmp(t, "image")) {
                        CHAR nx[128];
                        if (name) { _snprintf(nx, sizeof(nx), "%s.x", name); QAdd(Q, nx, "1", 1); _snprintf(nx, sizeof(nx), "%s.y", name); QAdd(Q, nx, "1", 1); }
                    } else if (v) QAdd(Q, name, v, (ULONG)strlen(v));
                }
            } else if (!_stricmp(t, "button") || !_stricmp(t, "reset") || !_stricmp(t, "file")) {
            } else {
                PCSTR v = c->Value ? c->Value : WebAttr(c, "value");
                ULONG vl = c->Value ? c->ValueLen : v ? (ULONG)strlen(v) : 0;
                QAdd(Q, name, v, vl);
            }
        } else if (c->Tag == TAG_TEXTAREA) {
            QAdd(Q, name, c->Value ? c->Value : "", c->Value ? c->ValueLen : 0);
        } else if (c->Tag == TAG_SELECT) {
            WNODE *o = Selected(c);
            if (o) { PCSTR v = OptionValue(o); QAdd(Q, name, v, (ULONG)strlen(v)); }
        } else if (c->Tag == TAG_BUTTON) {
            if (c == Submitter) { PCSTR v = WebAttr(c, "value"); if (v) QAdd(Q, name, v, (ULONG)strlen(v)); }
        } else if (c->First) CollectFields(c, Q, Submitter);
    }
}

static VOID Submit(WNODE *Form, WNODE *Submitter)
{
    if (!Form || !Doc) return;
    if (!WebJsEvent(Doc, Form, "submit")) return;
    QBUF q;
    q.Cap = 16384;
    q.Len = 0;
    q.Buf = ExAllocatePoolWithTag(NonPagedPool, q.Cap, 'mFbW');
    if (!q.Buf) return;
    q.Buf[0] = 0;
    CollectFields(Form, &q, Submitter);
    q.Buf[q.Len] = 0;
    PCSTR action = Submitter ? WebAttr(Submitter, "formaction") : NULL;
    if (!action) action = WebAttr(Form, "action");
    CHAR url[HTTP_URL_MAX];
    HttpResolveUrl(Doc->Url, action && *action ? action : Doc->Url, url, sizeof(url));
    PCSTR method = WebAttr(Form, "method");
    if (method && !_stricmp(method, "post")) {
        Navigate(url, q.Buf, q.Len);
    } else {
        PCHAR h = strchr(url, '#');
        if (h) *h = 0;
        PCHAR qm = strchr(url, '?');
        if (qm) *qm = 0;
        ULONG ul = (ULONG)strlen(url);
        if (ul + q.Len + 2 < sizeof(url)) { url[ul] = '?'; memcpy(url + ul + 1, q.Buf, q.Len + 1); }
        Navigate(url, NULL, 0);
    }
    ExFreePool(q.Buf);
}

static VOID SetRadio(WNODE *n)
{
    PCSTR name = WebAttr(n, "name");
    WNODE *root = FormOf(n);
    if (!root) root = Doc->Body;
    if (name && root) {
        /* walk the form: uncheck the others in the group */
        WNODE *stack[64];
        int top = 0;
        WNODE *c = root->First;
        while (c) {
            if (c->Type == N_ELEMENT && c->Tag == TAG_INPUT) {
                PCSTR t = WebAttr(c, "type"), nm = WebAttr(c, "name");
                if (t && !_stricmp(t, "radio") && nm && !strcmp(nm, name)) c->Checked = FALSE;
            }
            if (c->First && top < 64) { stack[top++] = c; c = c->First; continue; }
            while (!c->Next && top) c = stack[--top];
            c = c->Next;
        }
    }
    n->Checked = TRUE;
}

/* ------------------------------------------------------------ tabs (Milestone 30)
   The tab on screen uses the globals above; the others keep theirs in a TABSTATE. */
typedef struct {
    PAGELOAD *Load;
    WDOC *Doc;
    WLAYOUT Lay;
    LONG ScrollY, LayoutWidth, RestoreScroll;
    BOOLEAN RelayoutPending, AddressFocus;
    ULONGLONG RelayoutAt, RefreshAt;
    CHAR RefreshUrl[HTTP_URL_MAX];
    PVOID History;
    int HistCount, HistPos;
    SH_EDIT Address;
    CHAR AddressUrl[HTTP_URL_MAX];
    CHAR Status[300];
    CHAR Fragment[128];
    CHAR Title[96];                         /* what its tab says */
} TABSTATE;
static TABSTATE *Tabs[MAX_TABS];
static int TabCount, Cur;

static VOID SaveTab(TABSTATE *t)
{
    t->Load = Load; t->Doc = Doc; t->Lay = Lay;
    t->ScrollY = ScrollY; t->LayoutWidth = LayoutWidth; t->RestoreScroll = RestoreScroll;
    t->RelayoutPending = RelayoutPending; t->AddressFocus = AddressFocus;
    t->RelayoutAt = RelayoutAt; t->RefreshAt = RefreshAt;
    memcpy(t->RefreshUrl, RefreshUrl, sizeof(RefreshUrl));
    t->History = History; t->HistCount = HistCount; t->HistPos = HistPos;
    t->Address = Address;
    memcpy(t->AddressUrl, AddressUrl, sizeof(AddressUrl));
    memcpy(t->Status, Status, sizeof(Status));
    memcpy(t->Fragment, Fragment, sizeof(Fragment));
}

static VOID RestoreTab(TABSTATE *t)
{
    Load = t->Load; Doc = t->Doc; Lay = t->Lay;
    ScrollY = t->ScrollY; LayoutWidth = -1; RestoreScroll = t->RestoreScroll;    /* laid out again at the window's width */
    RelayoutPending = t->RelayoutPending; AddressFocus = t->AddressFocus;
    RelayoutAt = t->RelayoutAt; RefreshAt = t->RefreshAt;
    memcpy(RefreshUrl, t->RefreshUrl, sizeof(RefreshUrl));
    History = t->History; HistCount = t->HistCount; HistPos = t->HistPos;
    Address = t->Address;
    memcpy(AddressUrl, t->AddressUrl, sizeof(AddressUrl));
    memcpy(Status, t->Status, sizeof(Status));
    memcpy(Fragment, t->Fragment, sizeof(Fragment));
    Focus = NULL;
    HotLink = HotNode = NULL;
    MenuSelect = NULL;
    SetTitle();
}

/* a document some tab still shows (so a retired load mustn't free it) */
static BOOLEAN DocShown(WDOC *D)
{
    if (D == Doc) return TRUE;
    for (int i = 0; i < TabCount; i++) if (i != Cur && Tabs[i] && Tabs[i]->Doc == D) return TRUE;
    return FALSE;
}

static PCSTR TabTitle(int i)
{
    if (i == Cur) {
        if (Doc && Doc->Title[0]) return Doc->Title;
        return Load && Load->Phase < 1 ? "Loading..." : "Start Page";
    }
    return Tabs[i]->Title[0] ? Tabs[i]->Title : "Start Page";
}

static VOID FreshGlobals(VOID)
{
    Load = NULL; Doc = NULL;
    memset(&Lay, 0, sizeof(Lay));
    ScrollY = 0; LayoutWidth = -1; RestoreScroll = -1;
    RelayoutPending = FALSE; AddressFocus = FALSE;
    RelayoutAt = RefreshAt = 0;
    RefreshUrl[0] = 0;
    History = NULL; HistCount = 0; HistPos = -1;
    memset(&Address, 0, sizeof(Address));
    AddressUrl[0] = 0;
    strcpy(Status, "Done");
    Fragment[0] = 0;
    Focus = NULL; HotLink = HotNode = NULL;
}

static VOID NewTab(PCSTR Url)
{
    if (TabCount >= MAX_TABS) { strcpy(Status, "That's as many tabs as " APP_NAME " keeps open: close one first."); ShInvalidateWindow(&BrowserWindow); return; }
    TABSTATE *t = ExAllocatePoolZero(NonPagedPool, sizeof(TABSTATE), 'baTW');
    if (!t) return;
    if (TabCount) { SaveTab(Tabs[Cur]); strncpy(Tabs[Cur]->Title, TabTitle(Cur), sizeof(Tabs[Cur]->Title) - 1); }
    Tabs[TabCount] = t;
    Cur = TabCount++;
    FreshGlobals();
    Navigate(Url, NULL, 0);
    if (!strcmp(Url, HOME_URL)) { AddressFocus = TRUE; LiveFocus = FALSE; CaretOn = TRUE; }       /* a new tab: ready to type */
    SetTitle();
    ShInvalidateWindow(&BrowserWindow);
}

static VOID SwitchTab(int i)
{
    if (i < 0 || i >= TabCount || i == Cur) return;
    SaveTab(Tabs[Cur]);
    strncpy(Tabs[Cur]->Title, TabTitle(Cur), sizeof(Tabs[Cur]->Title) - 1);
    Cur = i;
    RestoreTab(Tabs[i]);
    ShInvalidateWindow(&BrowserWindow);
}

static VOID FreeAll(VOID);
static VOID CloseTab(int i)
{
    if (i < 0 || i >= TabCount) return;
    if (TabCount == 1) { ShCloseWindow(&BrowserWindow); return; }
    if (i != Cur) SwitchTab(i);
    FreeAll();
    if (History) ExFreePool(History);
    History = NULL;
    ExFreePool(Tabs[i]);
    for (int k = i; k < TabCount - 1; k++) Tabs[k] = Tabs[k + 1];
    TabCount--;
    Cur = MIN(i, TabCount - 1);
    RestoreTab(Tabs[Cur]);
    ShInvalidateWindow(&BrowserWindow);
}

/* ------------------------------------------------------------ painting
   Thundershock's chrome (Milestone 30): a storm-dark strip of tabs, the active one joined to a light
   toolbar of round buttons and a pill-shaped address bar, a line of lightning yellow while a page
   loads, and a bubble over the page's corner instead of a status bar */
#define C_STORM  RGB(26, 30, 48)
#define C_TOOL   RGB(246, 247, 251)
#define C_BOLT   RGB(255, 196, 0)

static LONG TabW(RECT c) { return MAX(70L, MIN(220L, (c.right - c.left - 60) / MAX(TabCount, 1))); }
static RECT TabRect(RECT c, int i) { LONG w = TabW(c); return MakeRect(c.left + 8 + i * w, c.top + 6, w - 2, TAB_H - 6); }
static RECT TabCloseRect(RECT c, int i) { RECT t = TabRect(c, i); return MakeRect(t.right - 24, t.top + 6, 18, 18); }

static const PCSTR MbNames[6] = { "File", "Edit", "View", "Favorites", "Tools", "Help" };
static const struct { int Id; PCSTR Label; } TbBtns[] = {
    { BR_BACK, "Back" }, { BR_FORWARD, "Forward" }, { BR_STOP, "Stop" }, { BR_REFRESH, "Refresh" }, { BR_HOME, "Home" },
    { 0, NULL }, { BR_SEARCH, "Search" },
};
#define TB_W 54
/* ApexOS 2003 (Kid's Toy): IE6's buttons - the picture with its name to the right ("Back", "Search"), or the picture alone */
static BOOLEAN Ie6(VOID) { return ShStyle == STYLE_LUNA; }
static BOOLEAN Ie6Label(int id) { return id == BR_BACK || id == BR_SEARCH; }
static LONG TbWidth(int id) { if (!Ie6()) return TB_W; return !id ? 8 : Ie6Label(id) ? 34 + FontMeasure(Apxw.FontUi, id == BR_BACK ? "Back" : "Search") + 8 : 38; }
static RECT ButtonRect(RECT c, int id)
{
    if (id >= BR_MBAR && id < BR_MBAR + 6) {
        LONG x = c.left + 3;
        for (int k = 0; k < id - BR_MBAR; k++) x += FontMeasure(Apxw.FontUi, MbNames[k]) + 14;
        return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MbNames[id - BR_MBAR]) + 14, MENU_H - 2);
    }
    LONG x = c.left + 6, y = c.top + MENU_H + 2;
    for (ULONG i = 0; i < ARRAYSIZE(TbBtns); i++) {
        if (TbBtns[i].Id == id && id) return Ie6() ? MakeRect(x, y + 4, TbWidth(id), TOOL_H - 12) : MakeRect(x, y, TB_W, TOOL_H - 4);
        x += TbBtns[i].Id ? TbWidth(TbBtns[i].Id) : 8;
    }
    LONG ay = c.top + MENU_H + TOOL_H + 3;
    switch (id) {
    case BR_ADDRESS: return MakeRect(c.left + 82, ay + 2, c.right - c.left - 82 - 150, ADDR_H - 10);
    case BR_GO: return MakeRect(c.right - 120, ay, 46, ADDR_H - 6);
    }
    return MakeRect(0, 0, 0, 0);                                  /* (the tabs, the new-tab button and the menu button: not in 1.0) */
}

#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW RGB(128, 128, 128)
#define DARK   RGB(64, 64, 64)
static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}
static VOID Px(PSURFACE s, LONG x, LONG y, LONG w, LONG h, ULONG Color, BOOLEAN En)
{
    if (!En) { GdiFillRect(s, MakeRect(x + 1, y + 1, w, h), RGB(255, 255, 255)); Color = SHADOW; }
    GdiFillRect(s, MakeRect(x, y, w, h), Color);
}

/* IE6's pictures (24 x 24 at x, y): round green arrows, a red Stop, a page with green arrows, a house, a magnifier */
static VOID Ie6Glyph(PSURFACE s, LONG x, LONG y, int id, BOOLEAN En)
{
    ULONG g0 = En ? RGB(130, 214, 106) : RGB(214, 214, 214), g1 = En ? RGB(36, 140, 30) : RGB(160, 160, 160);
    switch (id) {
    case BR_BACK: case BR_FORWARD: case BR_GO: {
        LONG d = id == BR_GO ? 18 : 24;
        RECT b = MakeRect(x + (24 - d) / 2, y + (24 - d) / 2, d, d);
        GdiRoundRect(s, b, d / 2, g0, g1);
        GdiRoundFrame(s, b, d / 2, En ? RGB(26, 110, 22) : RGB(150, 150, 150));
        LONG cx = b.left + d / 2, cy = b.top + d / 2, k = d / 4;
        BOOLEAN left = id == BR_BACK;
        for (LONG i = 0; i <= k; i++) GdiFillRect(s, MakeRect(left ? cx - k + i : cx + k - i, cy - i, 1, 2 * i + 1), RGB(255, 255, 255));
        GdiFillRect(s, MakeRect(left ? cx : cx - k - 1, cy - 1, k + 1, 3), RGB(255, 255, 255));
        break;
    }
    case BR_STOP:
        GdiRoundRect(s, MakeRect(x + 2, y + 1, 20, 22), 3, En ? RGB(250, 250, 252) : RGB(236, 236, 236), En ? RGB(214, 220, 232) : RGB(214, 214, 214));
        GdiRoundFrame(s, MakeRect(x + 2, y + 1, 20, 22), 3, RGB(130, 140, 160));
        GdiRoundRect(s, MakeRect(x + 7, y + 7, 14, 14), 7, En ? RGB(250, 110, 80) : RGB(200, 200, 200), En ? RGB(200, 40, 30) : RGB(160, 160, 160));
        for (LONG i = 0; i < 6; i++) { GdiFillRect(s, MakeRect(x + 10 + i, y + 10 + i, 2, 2), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(x + 16 - i, y + 10 + i, 2, 2), RGB(255, 255, 255)); }
        break;
    case BR_REFRESH:
        GdiRoundRect(s, MakeRect(x + 2, y + 1, 20, 22), 3, RGB(250, 250, 252), RGB(214, 220, 232));
        GdiRoundFrame(s, MakeRect(x + 2, y + 1, 20, 22), 3, RGB(130, 140, 160));
        GdiRoundFrame(s, MakeRect(x + 7, y + 7, 12, 12), 6, g1); GdiRoundFrame(s, MakeRect(x + 8, y + 8, 10, 10), 5, g1);
        GdiFillRect(s, MakeRect(x + 14, y + 5, 6, 5), RGB(250, 250, 252));
        GdiFillRect(s, MakeRect(x + 15, y + 6, 5, 2), g1); GdiFillRect(s, MakeRect(x + 18, y + 6, 2, 5), g1);
        break;
    case BR_HOME:
        for (LONG i = 0; i < 11; i++) GdiFillRect(s, MakeRect(x + 12 - i, y + 1 + i, 2 * i + 1, 1), ShMix(RGB(250, 140, 60), RGB(200, 70, 30), (ULONG)(i * 23)));
        GdiRoundRect(s, MakeRect(x + 5, y + 12, 15, 11), 1, RGB(255, 246, 210), RGB(236, 214, 150));
        GdiRoundFrame(s, MakeRect(x + 5, y + 12, 15, 11), 1, RGB(150, 120, 60));
        GdiRoundRect(s, MakeRect(x + 10, y + 15, 5, 8), 1, RGB(90, 140, 230), RGB(40, 90, 190));
        break;
    case BR_SEARCH:
        GdiRoundRect(s, MakeRect(x + 2, y + 1, 15, 15), 7, RGB(230, 244, 255), RGB(150, 200, 250));
        GdiRoundFrame(s, MakeRect(x + 2, y + 1, 15, 15), 7, RGB(90, 110, 150));
        for (LONG i = 0; i < 7; i++) GdiFillRect(s, MakeRect(x + 14 + i, y + 14 + i, 4, 3), RGB(200, 140, 60));
        break;
    }
}

/* the Standard Buttons' pictures (20 x 20 at x, y), in the 16 colours; grey and embossed when unavailable */
static VOID Glyph(PSURFACE s, RECT r, int id, BOOLEAN En)
{
    if (Ie6()) { Ie6Glyph(s, Ie6Label(id) ? r.left + 5 : (r.left + r.right) / 2 - 12, (r.top + r.bottom) / 2 - 12, id, En); return; }
    LONG x = (r.left + r.right) / 2 - 10, y = r.top + 3;
    switch (id) {
    case BR_BACK: case BR_FORWARD: case BR_GO: {        /* a green arrow */
        BOOLEAN left = id == BR_BACK;
        LONG h = id == BR_GO ? 6 : 9, ox = id == BR_GO ? x + 3 : x;
        for (LONG i = 0; i < h; i++) Px(s, left ? ox + 1 + i : ox + 2 * h - i, y + 10 - i, 1, 2 * i + 1, RGB(0, 128, 0), En);
        Px(s, left ? ox + 1 + h : ox + 2, y + 6, h, 9, RGB(0, 128, 0), En);
        if (En) GdiFillRect(s, MakeRect(left ? ox + 1 + h : ox + 2, y + 6, h, 3), RGB(0, 255, 0));
        break;
    }
    case BR_STOP:                                       /* a red sign with a white cross */
        Px(s, x + 3, y + 1, 14, 18, RGB(255, 0, 0), En); Px(s, x + 1, y + 3, 18, 14, RGB(255, 0, 0), En);
        if (En) for (LONG i = 0; i < 9; i++) { GdiFillRect(s, MakeRect(x + 5 + i, y + 5 + i, 2, 2), RGB(255, 255, 255)); GdiFillRect(s, MakeRect(x + 13 - i, y + 5 + i, 2, 2), RGB(255, 255, 255)); }
        break;
    case BR_REFRESH:                                    /* a page with two green turning arrows */
        Px(s, x + 3, y + 1, 13, 18, RGB(0, 0, 0), En); Px(s, x + 4, y + 2, 11, 16, RGB(255, 255, 255), En);
        if (En) {
            GdiRoundFrame(s, MakeRect(x + 5, y + 5, 10, 10), 5, RGB(0, 128, 0));
            GdiRoundFrame(s, MakeRect(x + 6, y + 6, 8, 8), 4, RGB(0, 128, 0));
            GdiFillRect(s, MakeRect(x + 11, y + 3, 5, 4), RGB(255, 255, 255));
            GdiFillRect(s, MakeRect(x + 12, y + 4, 4, 1), RGB(0, 128, 0)); GdiFillRect(s, MakeRect(x + 15, y + 4, 1, 4), RGB(0, 128, 0));
        }
        break;
    case BR_HOME:                                       /* a house: a red roof, yellow walls, a door */
        for (LONG i = 0; i < 9; i++) Px(s, x + 10 - i, y + 1 + i, 2 * i + 1, 1, RGB(255, 0, 0), En);
        Px(s, x + 3, y + 10, 15, 9, RGB(255, 255, 0), En);
        if (En) { Edge(s, MakeRect(x + 3, y + 10, 15, 9), RGB(0, 0, 0), RGB(0, 0, 0)); GdiFillRect(s, MakeRect(x + 9, y + 13, 4, 6), RGB(128, 0, 0)); }
        break;
    case BR_SEARCH:                                     /* a magnifying glass over a globe */
        GdiRoundRect(s, MakeRect(x + 2, y + 1, 13, 13), 6, En ? RGB(0, 0, 255) : SHADOW, En ? RGB(0, 0, 255) : SHADOW);
        if (En) { GdiFillRect(s, MakeRect(x + 5, y + 4, 4, 3), RGB(0, 255, 0)); GdiFillRect(s, MakeRect(x + 9, y + 8, 3, 3), RGB(0, 255, 0)); }
        GdiRoundFrame(s, MakeRect(x + 2, y + 1, 13, 13), 6, En ? RGB(0, 0, 0) : SHADOW);
        for (LONG i = 0; i < 6; i++) Px(s, x + 13 + i, y + 12 + i, 3, 2, RGB(0, 0, 0), En);
        break;
    }
}

static VOID PaintScrollbar(PSURFACE s, RECT c)
{
    RECT pr = PageRect(c);
    RECT sb = { pr.right, pr.top, c.right, pr.bottom };
    for (LONG y = sb.top; y < sb.bottom; y++)                     /* the track: Windows' dither of silver and white */
        for (LONG x = sb.left + (y & 1); x < sb.right; x += 2) { GdiFillRect(s, MakeRect(x, y, 1, 1), RGB(255, 255, 255)); if (x + 1 < sb.right) GdiFillRect(s, MakeRect(x + 1, y, 1, 1), FACE); }
    RECT up = MakeRect(sb.left, sb.top, SCROLL_W, 16), dn = MakeRect(sb.left, sb.bottom - 16, SCROLL_W, 16);
    ShDrawButton(s, up, "", FALSE, FALSE);
    ShDrawButton(s, dn, "", FALSE, FALSE);
    for (LONG i = 0; i < 4; i++) {
        GdiFillRect(s, MakeRect(up.left + 7 - i, up.top + 6 + i, 2 * i + 1, 1), RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(dn.left + 7 - i, dn.top + 9 - i, 2 * i + 1, 1), RGB(0, 0, 0));
    }
    LONG vh = pr.bottom - pr.top;
    if (Lay.Height <= vh) return;
    LONG track = vh - 32, th = MAX(12, track * vh / Lay.Height);
    LONG ty = sb.top + 16 + (track - th) * ScrollY / MAX(Lay.Height - vh, 1);
    ShDrawButton(s, MakeRect(sb.left, ty, SCROLL_W, th), "", FALSE, FALSE);
}

/* ------------------------------------------------------------ the Apex Live Toolbar (Milestone 32)
 * Like the toolbars of the 2000s, but tidy: a search box with the search site of your choice,
 * quick searches for pictures, videos, news and maps, translating the page, writing about it in
 * Apex Journal Writer, copying its link, and Apex Chat. Apex Live Setup turns it on (LIVE.INI);
 * the menu (and its X) hides it, remembered in C:\ApexOS\livebar.ini. */
static const struct { PCSTR Name; PCSTR Url; } Engines[] = {
    { "Google",     "https://www.google.com/search?q=" },
    { "Bing",       "https://www.bing.com/search?q=" },
    { "DuckDuckGo", "https://html.duckduckgo.com/html/?q=" },
    { "Wikipedia",  "https://en.wikipedia.org/w/index.php?search=" },
    { "YouTube",    "https://www.youtube.com/results?search_query=" },
    { "Yahoo",      "https://search.yahoo.com/search?p=" },
};
enum { LB_IMAGES, LB_VIDEOS, LB_NEWS, LB_MAPS, LB_TRANSLATE, LB_JOURNAL, LB_SHARE, LB_CHAT, LB_COUNT };
static PCSTR const LiveButtons[LB_COUNT] = { "Images", "Videos", "News", "Maps", "Translate", "Journal", "Share", "Chat" };
static SH_EDIT LiveSearch;
static BOOLEAN LiveHidden, LiveLoaded;
static int Engine;
static ULONGLONG LiveNoteUntil;
static CHAR LiveNote[64];

static VOID LiveLoad(VOID)
{
    if (LiveLoaded) return;
    LiveLoaded = TRUE;
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\livebar.ini", &d, &n))) return;
    CHAR t[128];
    ULONG k = MIN(n, (ULONG)sizeof(t) - 1);
    memcpy(t, d, k);
    t[k] = 0;
    ExFreePool(d);
    LiveHidden = strstr(t, "Hidden=1") != NULL;
    PCSTR e = strstr(t, "Engine=");
    if (e && e[7] >= '0' && e[7] < '0' + (int)ARRAYSIZE(Engines)) Engine = e[7] - '0';
}
static VOID LiveSave(VOID)
{
    CHAR t[64];
    int n = _snprintf(t, sizeof(t), "Hidden=%d\r\nEngine=%d\r\n", LiveHidden ? 1 : 0, Engine);
    IoWriteWholeFile(L"C:\\ApexOS\\livebar.ini", t, (ULONG)n);
}
/* ------------------------------------------------------------ Thundershock Options (Milestone 38)
 * Run JavaScript, use the pages' style sheets, show pictures, modern web standards (flex, grid,
 * sticky and fixed boxes) - all on unless you turn them off - and the address bar's search site. */
SHWINDOW BrowserOptionsWindow;
enum { OP_JS = EL_FIRST, OP_CSS, OP_PICS, OP_MODERN, OP_SEARCH, OP_OK, OP_CANCEL, OP_APPLY, CMD_OPSEARCH = 240 };
static BOOLEAN OptLoaded;
static typeof(Opt) OptPend;
static BOOLEAN OptDirty;

static PCSTR AddressSearchUrl(VOID) { OptLoad(); return Opt.Search >= 0 && Opt.Search < (int)ARRAYSIZE(Engines) ? Engines[Opt.Search].Url : SEARCH_URL; }

static BOOLEAN IniFlag(PCSTR t, PCSTR Key, BOOLEAN Def)
{
    PCSTR k = strstr(t, Key);
    if (!k) return Def;
    k += strlen(Key);
    return *k != '0';
}
static VOID OptLoad(VOID)
{
    if (OptLoaded) return;
    OptLoaded = TRUE;
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\thundershock.ini", &d, &n))) return;
    CHAR t[256];
    ULONG k = MIN(n, (ULONG)sizeof(t) - 1);
    memcpy(t, d, k);
    t[k] = 0;
    ExFreePool(d);
    Opt.Js = IniFlag(t, "JavaScript=", TRUE);
    Opt.Css = IniFlag(t, "StyleSheets=", TRUE);
    Opt.Pictures = IniFlag(t, "Pictures=", TRUE);
    Opt.Modern = IniFlag(t, "ModernStandards=", TRUE);
    PCSTR e = strstr(t, "Search=");
    if (e && e[7] >= '0' && e[7] < '0' + (int)ARRAYSIZE(Engines)) Opt.Search = e[7] - '0';
}
static VOID OptSave(VOID)
{
    CHAR t[160];
    int n = _snprintf(t, sizeof(t), "[Thundershock]\r\nJavaScript=%d\r\nStyleSheets=%d\r\nPictures=%d\r\nModernStandards=%d\r\nSearch=%d\r\n",
                      Opt.Js, Opt.Css, Opt.Pictures, Opt.Modern, Opt.Search);
    IoWriteWholeFile(L"C:\\ApexOS\\thundershock.ini", t, (ULONG)n);
}

static BOOLEAN *OptFlag(int Id)
{
    switch (Id) {
    case OP_JS: return &OptPend.Js;
    case OP_CSS: return &OptPend.Css;
    case OP_PICS: return &OptPend.Pictures;
    case OP_MODERN: return &OptPend.Modern;
    default: return NULL;
    }
}
static RECT OptCheck(RECT c, int Id) { return MakeRect(c.left + 28, c.top + 50 + (Id - OP_JS) * 44, c.right - c.left - 56, 18); }
static RECT OptSearchRect(RECT c) { return MakeRect(c.left + 28, c.top + 266, MIN(220, c.right - c.left - 56), 26); }
static RECT OptButton(RECT c, int Id) { return MakeRect(c.right - 12 - (OP_APPLY - Id + 1) * 88 + 4, c.bottom - 38, 80, 26); }

static VOID OptPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    static const PCSTR labels[] = { "Run JavaScript", "Use the pages' style sheets (CSS)", "Show pictures", "Use modern web standards" };
    static const PCSTR notes[] = { "Lets pages run scripts: menus, forms that check what you type, live content.",
                                   "Off shows every page in plain black and white text, the way it was written.",
                                   "Off makes pages load faster; pictures you open on their own still show.",
                                   "Flex and grid layouts, sticky and fixed boxes. Off lays pages out as simple blocks." };
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = { c.left + 10, c.top + 8, c.right - 10, c.bottom - 50 };
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 1, RGB(180, 184, 192));
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 32, "Web content", ShColors.Heading);
    for (int id = OP_JS; id <= OP_MODERN; id++) {
        RECT r = OptCheck(c, id);
        ShDrawCheckbox(s, r.left, r.top + 1, *OptFlag(id), w->Hot == id);
        FontDrawFit(s, Apxw.FontUi, r.left + 22, r.top + 13, labels[id - OP_JS], RGB(20, 20, 20), r.right - r.left - 24);
        FontDrawFit(s, Apxw.FontSmall, r.left + 22, r.top + 31, notes[id - OP_JS], RGB(96, 104, 116), r.right - r.left - 24);
    }
    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 248, "Searching from the address bar", ShColors.Heading);
    ShDrawCombo(s, OptSearchRect(c), Engines[OptPend.Search].Name, w->Hot == OP_SEARCH, TRUE);
    ShDrawButton(s, OptButton(c, OP_OK), "OK", w->Hot == OP_OK, w->Pressed == OP_OK);
    ShDrawButton(s, OptButton(c, OP_CANCEL), "Cancel", w->Hot == OP_CANCEL, w->Pressed == OP_CANCEL);
    ShDrawFlatButton(s, OptButton(c, OP_APPLY), "Apply", w->Hot == OP_APPLY, w->Pressed == OP_APPLY, OptDirty);
    if (OptDirty) GdiRoundFrame(s, OptButton(c, OP_APPLY), 2, RGB(172, 172, 172));
}

static int OptHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int id = OP_JS; id <= OP_MODERN; id++) {
        r = OptCheck(c, id);
        r.right = r.left + 24 + FontMeasure(Apxw.FontUi, "Use the pages' style sheets (CSS)");
        if (PtInRect(&r, x, y)) return id;
    }
    r = OptSearchRect(c); if (PtInRect(&r, x, y)) return OP_SEARCH;
    for (int id = OP_OK; id <= OP_APPLY; id++) { r = OptButton(c, id); if (PtInRect(&r, x, y)) return id; }
    return 0;
}

static VOID OptCommit(VOID)
{
    BOOLEAN reload = OptPend.Js != Opt.Js || OptPend.Css != Opt.Css || OptPend.Pictures != Opt.Pictures || OptPend.Modern != Opt.Modern;
    Opt = OptPend;
    OptDirty = FALSE;
    OptSave();
    if (reload && BrowserWindow.Open && TabCount) {             /* the page again, as the new options show it */
        RestoreScroll = ScrollY;
        StartLoad(AddressUrl[0] ? AddressUrl : HOME_URL, NULL, 0);
    }
}

static VOID OptClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (OptFlag(id)) { *OptFlag(id) = !*OptFlag(id); OptDirty = TRUE; }
    else if (id == OP_SEARCH) {
        static SH_MENU_ITEM m[ARRAYSIZE(Engines)];
        for (ULONG i = 0; i < ARRAYSIZE(Engines); i++)
            m[i] = (SH_MENU_ITEM){ Engines[i].Name, CMD_OPSEARCH + (int)i, FALSE, (int)i == OptPend.Search, .Radio = TRUE };
        RECT r = OptSearchRect(c);
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom + 1);
    } else if (id == OP_OK) { if (OptDirty) OptCommit(); ShCloseWindow(w); return; }
    else if (id == OP_CANCEL) { ShCloseWindow(w); return; }
    else if (id == OP_APPLY) { if (OptDirty) OptCommit(); }
    ShInvalidateWindow(w);
}

static VOID OptMenu(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_OPSEARCH && Cmd < CMD_OPSEARCH + (int)ARRAYSIZE(Engines)) { OptPend.Search = Cmd - CMD_OPSEARCH; OptDirty = TRUE; }
    ShInvalidateWindow(w);
}

static VOID OptKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { if (OptDirty) OptCommit(); ShCloseWindow(w); }
    else if (k->Code == 0x01 && !k->E0) ShCloseWindow(w);
}

static VOID OptOpened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    OptLoad();
    OptPend = Opt;
    OptDirty = FALSE;
}

static BOOLEAN LiveBarOn(VOID) { LiveLoad(); return !LiveHidden && ShLiveHas(LIVE_TOOLBAR); }
static BOOLEAN LiveInstalled(VOID) { return ShLiveHas(LIVE_TOOLBAR); }

static RECT LiveRect(RECT c) { return MakeRect(c.left, c.top + MENU_H + TOOL_H + ADDR_H, c.right - c.left, LIVE_H); }
static RECT LiveEngineRect(RECT c) { RECT b = LiveRect(c); return MakeRect(b.left + 34, b.top + 5, 104, 26); }
static RECT LiveSearchRect(RECT c) { RECT b = LiveRect(c); LONG w = CLAMP((b.right - b.left) / 4, 160, 300); return MakeRect(b.left + 142, b.top + 5, w, 26); }
static RECT LiveGoRect(RECT c) { RECT r = LiveSearchRect(c); return MakeRect(r.right - 30, r.top, 30, 26); }
static RECT LiveCloseRect(RECT c) { RECT b = LiveRect(c); return MakeRect(b.right - 30, b.top + 8, 20, 20); }
static RECT LiveButtonRect(RECT c, int k)
{
    RECT b = LiveRect(c);
    LONG x = LiveSearchRect(c).right + 10;
    for (int i = 0; i < k; i++) x += FontMeasure(Apxw.FontUi, LiveButtons[i]) + 30;
    LONG w = FontMeasure(Apxw.FontUi, LiveButtons[k]) + 26;
    if (x + w > b.right - 36) return MakeRect(0, 0, 0, 0);       /* no room for it at this width */
    return MakeRect(x, b.top + 5, w, 26);
}

/* each button's little picture, drawn at (x, y) - 14 px square */
static VOID LiveGlyph(PSURFACE s, LONG x, LONG y, int k)
{
    switch (k) {
    case LB_IMAGES:
        GdiRoundRect(s, MakeRect(x, y + 1, 14, 12), 2, RGB(120, 190, 250), RGB(70, 140, 220));
        for (int i = 0; i < 5; i++) GdiFillRect(s, MakeRect(x + 2 + i, y + 11 - i, 1, i + 1), RGB(60, 150, 70));
        for (int i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + 7 + i, y + 8 - i / 2, 1, 3 + i / 2), RGB(40, 120, 60));
        GdiRoundRect(s, MakeRect(x + 9, y + 3, 3, 3), 1, RGB(255, 220, 80), RGB(255, 220, 80));
        break;
    case LB_VIDEOS:
        GdiRoundRect(s, MakeRect(x, y + 2, 14, 10), 3, RGB(230, 60, 50), RGB(200, 40, 40));
        for (int i = 0; i < 3; i++) GdiFillRect(s, MakeRect(x + 5 + i, y + 4 + i, 1, 6 - 2 * i), RGB(255, 255, 255));
        break;
    case LB_NEWS:
        GdiRoundRect(s, MakeRect(x, y + 1, 14, 12), 1, RGB(255, 255, 255), RGB(110, 118, 134));
        GdiFillRect(s, MakeRect(x + 2, y + 3, 10, 2), RGB(60, 70, 90));
        for (int i = 0; i < 3; i++) GdiFillRect(s, MakeRect(x + 2, y + 7 + 2 * i, 10, 1), RGB(150, 156, 170));
        break;
    case LB_MAPS:
        GdiRoundRect(s, MakeRect(x + 3, y, 9, 9), 4, RGB(235, 70, 60), RGB(200, 50, 40));
        for (int i = 0; i < 5; i++) GdiFillRect(s, MakeRect(x + 4 + i / 2, y + 8 + i, 7 - i, 1), RGB(200, 50, 40));
        GdiRoundRect(s, MakeRect(x + 6, y + 3, 3, 3), 1, RGB(255, 255, 255), RGB(255, 255, 255));
        break;
    case LB_TRANSLATE:
        GdiRoundRect(s, MakeRect(x, y, 9, 9), 2, RGB(60, 120, 220), RGB(60, 120, 220));
        FontDraw(s, Apxw.FontSmall, x + 2, y + 8, "A", RGB(255, 255, 255));
        GdiRoundRect(s, MakeRect(x + 5, y + 5, 9, 9), 2, RGB(250, 250, 252), RGB(120, 128, 140));
        GdiFillRect(s, MakeRect(x + 7, y + 8, 5, 1), RGB(60, 70, 90));
        GdiFillRect(s, MakeRect(x + 9, y + 7, 1, 5), RGB(60, 70, 90));
        break;
    case LB_JOURNAL:
        GdiRoundRect(s, MakeRect(x + 1, y, 10, 14), 1, RGB(255, 250, 230), RGB(180, 150, 90));
        for (int i = 0; i < 3; i++) GdiFillRect(s, MakeRect(x + 3, y + 3 + 3 * i, 6, 1), RGB(180, 160, 120));
        for (int i = 0; i < 7; i++) GdiFillRect(s, MakeRect(x + 6 + i, y + 12 - i, 2, 2), RGB(40, 110, 200));
        break;
    case LB_SHARE:
        GdiRoundRect(s, MakeRect(x, y + 5, 5, 5), 2, RGB(0, 140, 110), RGB(0, 140, 110));
        GdiRoundRect(s, MakeRect(x + 9, y, 5, 5), 2, RGB(0, 140, 110), RGB(0, 140, 110));
        GdiRoundRect(s, MakeRect(x + 9, y + 9, 5, 5), 2, RGB(0, 140, 110), RGB(0, 140, 110));
        GdiLine(s, x + 3, y + 7, x + 11, y + 2, RGB(0, 140, 110));
        GdiLine(s, x + 3, y + 7, x + 11, y + 11, RGB(0, 140, 110));
        break;
    case LB_CHAT:
        GdiRoundRect(s, MakeRect(x, y + 1, 12, 9), 4, RGB(255, 196, 60), RGB(230, 150, 30));
        for (int i = 0; i < 3; i++) GdiFillRect(s, MakeRect(x + 3 + i, y + 10 + i, 3 - i, 1), RGB(230, 150, 30));
        GdiRoundRect(s, MakeRect(x + 6, y + 5, 8, 7), 3, RGB(120, 200, 255), RGB(60, 150, 230));
        break;
    }
}

static VOID LivePaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT b = LiveRect(c);
    GdiGradientRect(s, b, RGB(240, 246, 253), RGB(226, 236, 248));
    GdiFillRect(s, MakeRect(b.left, b.bottom - 1, b.right - b.left, 1), RGB(200, 212, 228));
    /* the Apex Live ring: four arcs of colour */
    LONG cx = b.left + 17, cy = b.top + 18;
    static const ULONG ring[4] = { RGB(0, 120, 212), RGB(0, 170, 90), RGB(255, 170, 0), RGB(230, 60, 80) };
    for (LONG dy = -10; dy <= 10; dy++)
        for (LONG dx = -10; dx <= 10; dx++) {
            LONG d2 = dx * dx + dy * dy;
            if (d2 < 49 || d2 > 100) continue;
            int q = dy < 0 ? (dx >= 0 ? 0 : 3) : (dx >= 0 ? 1 : 2);
            GdiFillRect(s, MakeRect(cx + dx, cy + dy, 1, 1), ring[q]);
        }
    /* which site searches */
    RECT e = LiveEngineRect(c);
    if (w->Hot == BR_LV_ENGINE) GdiRoundRect(s, e, 5, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiRoundFrame(s, e, 5, w->Hot == BR_LV_ENGINE ? RGB(120, 160, 220) : RGB(196, 208, 226));
    FontDrawFit(s, Apxw.FontUiBold, e.left + 9, e.top + 18, Engines[Engine].Name, RGB(30, 60, 110), e.right - e.left - 26);
    for (int i = 0; i < 4; i++) GdiFillRect(s, MakeRect(e.right - 15 + i, e.top + 11 + i, 8 - 2 * i, 1), RGB(70, 90, 120));
    /* the search box */
    RECT r = LiveSearchRect(c), clip = s->Clip, cc;
    GdiRoundRect(s, r, 13, RGB(255, 255, 255), RGB(255, 255, 255));
    GdiRoundFrame(s, r, 13, LiveFocus ? RGB(0, 120, 212) : RGB(176, 192, 214));
    RECT ed = MakeRect(r.left + 10, r.top + 1, r.right - r.left - 44, 24);
    if (IntersectRect(&cc, &clip, &ed)) {
        GdiSetClip(s, &cc);
        GdiFillRect(s, ed, RGB(255, 255, 255));
        if (!LiveSearch.Len && !LiveFocus) {
            CHAR h[64];
            _snprintf(h, sizeof(h), "Search %s", Engines[Engine].Name);
            FontDraw(s, Apxw.FontUi, ed.left + 2, ed.top + 17, h, RGB(150, 160, 176));
        } else ShEditPaintBare(s, ed, &LiveSearch, LiveFocus, CaretOn);
        GdiSetClip(s, &clip);
    }
    RECT g = LiveGoRect(c);                                 /* a magnifier */
    if (w->Hot == BR_LV_GO) GdiRoundRect(s, InflateRectR(g, -2), 11, RGB(222, 234, 250), RGB(222, 234, 250));
    LONG mx = g.left + 13, my = g.top + 11;
    GdiRoundFrame(s, MakeRect(mx - 5, my - 5, 10, 10), 5, RGB(0, 100, 190));
    GdiRoundFrame(s, MakeRect(mx - 4, my - 4, 8, 8), 4, RGB(0, 100, 190));
    for (int i = 0; i < 5; i++) GdiFillRect(s, MakeRect(mx + 3 + i, my + 3 + i, 2, 2), RGB(0, 100, 190));
    /* the buttons */
    for (int k = 0; k < LB_COUNT; k++) {
        RECT br = LiveButtonRect(c, k);
        if (br.right <= br.left) break;
        BOOLEAN en = k != LB_CHAT || ShLiveHas(LIVE_CHAT);
        if (en && w->Hot == BR_LV_BUTTON + k) {
            GdiRoundRect(s, br, 5, w->Pressed == BR_LV_BUTTON + k ? RGB(208, 224, 246) : RGB(250, 252, 255), RGB(250, 252, 255));
            GdiRoundFrame(s, br, 5, RGB(150, 180, 220));
        }
        LiveGlyph(s, br.left + 6, br.top + 6, k);
        FontDraw(s, Apxw.FontUi, br.left + 24, br.top + 18, LiveButtons[k], en ? RGB(30, 44, 70) : RGB(160, 168, 180));
    }
    /* a word about what happened ("Link copied") */
    if (LiveNote[0] && ShTicks() < LiveNoteUntil) {
        LONG nw = FontMeasure(Apxw.FontSmall, LiveNote) + 16;
        RECT n = MakeRect(b.right - 40 - nw, b.top + 8, nw, 20);
        GdiRoundRect(s, n, 10, RGB(0, 120, 212), RGB(0, 120, 212));
        FontDraw(s, Apxw.FontSmall, n.left + 8, n.top + 14, LiveNote, RGB(255, 255, 255));
    }
    RECT x = LiveCloseRect(c);
    if (w->Hot == BR_LV_CLOSE) GdiRoundRect(s, x, 4, RGB(214, 224, 240), RGB(214, 224, 240));
    LONG xx = (x.left + x.right) / 2, xy = (x.top + x.bottom) / 2;
    GdiLine(s, xx - 4, xy - 4, xx + 4, xy + 4, RGB(90, 100, 120));
    GdiLine(s, xx + 4, xy - 4, xx - 4, xy + 4, RGB(90, 100, 120));
}

static int LiveHit(RECT c, LONG x, LONG y)
{
    RECT r = LiveCloseRect(c);
    if (PtInRect(&r, x, y)) return BR_LV_CLOSE;
    r = LiveGoRect(c); if (PtInRect(&r, x, y)) return BR_LV_GO;
    r = LiveSearchRect(c); if (PtInRect(&r, x, y)) return BR_LV_SEARCH;
    r = LiveEngineRect(c); if (PtInRect(&r, x, y)) return BR_LV_ENGINE;
    for (int k = 0; k < LB_COUNT; k++) { r = LiveButtonRect(c, k); if (PtInRect(&r, x, y)) return BR_LV_BUTTON + k; }
    return 0;
}

static VOID LiveFlash(PCSTR Text) { strncpy(LiveNote, Text, sizeof(LiveNote) - 1); LiveNoteUntil = ShTicks() + 2500; }

static VOID LiveGo(PCSTR Base, PCSTR Tail)
{
    CHAR q[600], u[HTTP_URL_MAX];
    HttpUrlEncode(LiveSearch.Text, q, sizeof(q));
    _snprintf(u, sizeof(u), "%s%s%s", Base, q, Tail ? Tail : "");
    LiveFocus = FALSE;
    Navigate(u, NULL, 0);
}

static VOID LiveRunProgram(PCWSTR Exe, PCWSTR Doc, PCSTR Missing)
{
    WCHAR p[260];
    _snwprintf(p, 260, L"%s\\%s", SH_LIVE_FOLDER, Exe);
    if (!NT_SUCCESS(ShRunProgramFile(p, Doc, FALSE))) {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&BrowserWindow, "Apex Live Toolbar", Missing, MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    }
}

static VOID LiveButton(int k)
{
    BOOLEAN have = LiveSearch.Text[0] != 0;
    PCSTR page = Doc ? Doc->Url : AddressUrl;
    BOOLEAN web = !_strnicmp(page, "http", 4);
    switch (k) {
    case LB_IMAGES: if (have) LiveGo(Engine == 1 ? "https://www.bing.com/images/search?q=" : "https://www.google.com/search?tbm=isch&q=", NULL); else Navigate("https://images.google.com/", NULL, 0); break;
    case LB_VIDEOS: if (have) LiveGo("https://www.youtube.com/results?search_query=", NULL); else Navigate("https://www.youtube.com/", NULL, 0); break;
    case LB_NEWS:   if (have) LiveGo(Engine == 1 ? "https://www.bing.com/news/search?q=" : "https://news.google.com/search?q=", NULL); else Navigate("https://news.google.com/", NULL, 0); break;
    case LB_MAPS:   if (have) LiveGo("https://www.openstreetmap.org/search?query=", NULL); else Navigate("https://www.openstreetmap.org/", NULL, 0); break;
    case LB_TRANSLATE:
        if (have) LiveGo("https://translate.google.com/?sl=auto&tl=en&op=translate&text=", NULL);
        else if (web) {
            CHAR q[HTTP_URL_MAX], u[HTTP_URL_MAX];
            HttpUrlEncode(page, q, sizeof(q));
            _snprintf(u, sizeof(u), "https://translate.google.com/translate?sl=auto&tl=en&u=%s", q);
            Navigate(u, NULL, 0);
        } else Navigate("https://translate.google.com/", NULL, 0);
        break;
    case LB_JOURNAL: {
        /* Blog This: the page's title and address, for a new journal entry */
        CHAR t[HTTP_URL_MAX + 200];
        int n = _snprintf(t, sizeof(t), "%s\n%s\n", Doc && Doc->Title[0] ? Doc->Title : page, page);
        IoWriteWholeFile(L"C:\\ApexOS\\blogthis.txt", t, (ULONG)MAX(n, 0));
        LiveRunProgram(L"WRITER.EXE", L"C:\\ApexOS\\blogthis.txt",
                       "Apex Journal Writer isn't installed. Apex Live Setup (on the Apex Live disc) can add it.");
        break;
    }
    case LB_SHARE:
        ShSetClipboardText(page, (ULONG)strlen(page));
        LiveFlash("Link copied - paste it anywhere");
        break;
    case LB_CHAT:
        if (ShLiveHas(LIVE_CHAT)) LiveRunProgram(L"CHAT.EXE", NULL, "Apex Chat couldn't be started.");
        else LiveFlash("Apex Live Setup can add Apex Chat");
        break;
    }
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    RECT clip = s->Clip;
    /* the menu bar */
    GdiFillRect(s, MakeRect(c.left, c.top, c.right - c.left, MENU_H + TOOL_H + ADDR_H), FACE);
    for (int i = 0; i < 6; i++) {
        RECT m = ButtonRect(c, BR_MBAR + i);
        if (w->Pressed == BR_MBAR + i) Edge(s, m, SHADOW, RGB(255, 255, 255));
        else if (w->Hot == BR_MBAR + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, MbNames[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ MbNames[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    /* the logo, at the right of the menu bar and the buttons */
    RECT lg = MakeRect(c.right - 48, c.top, 48, MENU_H + TOOL_H);
    if (!Ie6()) GdiFillRect(s, lg, RGB(0, 0, 0));        /* (IE6: the logo on its own, no box) */
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(lg.left + 6, lg.top + (lg.bottom - lg.top - 36) / 2, 36, 36), 255);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H - 1, lg.left - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H, lg.left - c.left, 1), RGB(255, 255, 255));
    /* the Standard Buttons: a picture, its name under it; flat, raised under the pointer */
    BOOLEAN loading = Load && Load->Phase < 3 && !Load->Cancel;
    LONG sx = c.left + 6;
    for (ULONG i = 0; i < ARRAYSIZE(TbBtns); i++) {
        int id = TbBtns[i].Id;
        if (!id) {
            GdiFillRect(s, MakeRect(sx + 3, c.top + MENU_H + 6, 1, TOOL_H - 12), SHADOW);
            GdiFillRect(s, MakeRect(sx + 4, c.top + MENU_H + 6, 1, TOOL_H - 12), RGB(255, 255, 255));
            sx += 8;
            continue;
        }
        sx += TbWidth(id);
        RECT r = ButtonRect(c, id);
        BOOLEAN en = id == BR_BACK ? HistPos > 0 : id == BR_FORWARD ? HistPos + 1 < HistCount : id == BR_STOP ? loading : TRUE;
        BOOLEAN down = en && w->Pressed == id;
        if (Ie6()) {                                    /* XP: a soft rounded frame under the pointer */
            if (down || (en && w->Hot == id)) {
                GdiRoundRect(s, r, 3, down ? RGB(225, 222, 208) : RGB(250, 250, 246), down ? RGB(236, 233, 216) : RGB(236, 233, 220));
                GdiRoundFrame(s, r, 3, RGB(170, 166, 150));
            }
            Glyph(s, r, id, en);
            if (Ie6Label(id)) FontDraw(s, Apxw.FontUi, r.left + 34, (r.top + r.bottom) / 2 + 5, TbBtns[i].Label, en ? RGB(0, 0, 0) : SHADOW);
            continue;
        }
        if (down) Edge(s, r, SHADOW, RGB(255, 255, 255));
        else if (en && w->Hot == id) Edge(s, r, RGB(255, 255, 255), SHADOW);
        RECT gr = r;
        if (down) { gr.left++; gr.top++; gr.right++; }
        Glyph(s, gr, id, en);
        LONG tw = FontMeasure(Apxw.FontUi, TbBtns[i].Label), tx = (r.left + r.right) / 2 - tw / 2 + (down ? 1 : 0), ty = r.bottom - 6 + (down ? 1 : 0);
        if (en) FontDraw(s, Apxw.FontUi, tx, ty, TbBtns[i].Label, RGB(0, 0, 0));
        else { FontDraw(s, Apxw.FontUi, tx + 1, ty + 1, TbBtns[i].Label, RGB(255, 255, 255)); FontDraw(s, Apxw.FontUi, tx, ty, TbBtns[i].Label, SHADOW); }
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TOOL_H - 2, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TOOL_H - 1, c.right - c.left, 1), RGB(255, 255, 255));
    /* the Address bar: "Address", the box (the page's icon, the address, the drop-down arrow), Go, Links */
    LONG ay = c.top + MENU_H + TOOL_H;
    FontDraw(s, Apxw.FontUi, c.left + 8, ay + 17, "Address", RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(c.left + 8, ay + 19, FontMeasure(Apxw.FontUi, "A"), 1), RGB(0, 0, 0));
    RECT ar = ButtonRect(c, BR_ADDRESS);
    RECT box = MakeRect(c.left + 60, ay + 3, ar.right - c.left - 60 + 20, ADDR_H - 6);
    BOOLEAN focus = AddressFocus && ShIsActive(w);
    GdiFillRect(s, box, RGB(255, 255, 255));
    Edge(s, box, SHADOW, RGB(255, 255, 255)); Edge(s, InflateRectR(box, -1), DARK, FACE);
    if (ShIcons.Browser16) GdiDrawImageScaled(s, ShIcons.Browser16, MakeRect(box.left + 3, box.top + 2, 16, 16), 255);
    RECT dd = MakeRect(box.right - 18, box.top + 2, 16, box.bottom - box.top - 4);
    ShDrawButton(s, dd, "", FALSE, FALSE);
    for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(dd.left + 4 + i, dd.top + 6 + i, 7 - 2 * i, 1), RGB(0, 0, 0));
    {
        RECT ac = MakeRect(ar.left, box.top + 2, dd.left - ar.left - 2, box.bottom - box.top - 4), cc;
        if (IntersectRect(&cc, &clip, &ac)) {
            GdiSetClip(s, &cc);
            ShEditPaintBare(s, ar, &Address, focus, CaretOn);
            GdiSetClip(s, &clip);
        }
    }
    RECT go = ButtonRect(c, BR_GO);
    if (w->Pressed == BR_GO) Edge(s, go, SHADOW, RGB(255, 255, 255));
    else if (w->Hot == BR_GO) Edge(s, go, RGB(255, 255, 255), SHADOW);
    Glyph(s, MakeRect(go.left - 4, go.top - 2, 20, 20), BR_GO, TRUE);
    FontDraw(s, Apxw.FontUi, go.left + 22, go.top + 14, "Go", RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(go.right + 6, ay + 4, 1, ADDR_H - 8), SHADOW);
    GdiFillRect(s, MakeRect(go.right + 7, ay + 4, 1, ADDR_H - 8), RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, go.right + 14, ay + 17, "Links", RGB(0, 0, 0));
    if (LiveBarOn()) LivePaint(w, s, c);
    if (PopupBlocked[0]) {                           /* the Information Bar: pale yellow, a shield, the message */
        RECT ib = MakeRect(c.left, c.top + BAR_H - INFO_H, c.right - c.left, INFO_H);
        BOOLEAN hot = w->Hot == BR_INFOBAR;
        GdiFillRect(s, ib, hot ? RGB(49, 106, 197) : RGB(255, 255, 225));
        GdiFillRect(s, MakeRect(ib.left, ib.bottom - 1, ib.right - ib.left, 1), RGB(160, 160, 150));
        if (ShIcons.Shield16) GdiDrawImageScaled(s, ShIcons.Shield16, MakeRect(ib.left + 6, ib.top + 4, 16, 16), 255);
        FontDrawFit(s, Apxw.FontUi, ib.left + 28, ib.top + 16, "Pop-up blocked. To see this pop-up or additional options click here...",
                    hot ? RGB(255, 255, 255) : RGB(0, 0, 0), ib.right - ib.left - 36);
    }

    /* the page */
    RECT pr = PageRect(c), pc;
    if (IntersectRect(&pc, &clip, &pr)) {
        GdiSetClip(s, &pc);
        if (Doc) WebPaint(&Lay, s, pr, ScrollY, Focus, CaretOn && !AddressFocus && ShIsActive(w), HotLink ? HotLink : HotNode);
        else {
            GdiFillRect(s, pr, RGB(255, 255, 255));
            FontDraw(s, Apxw.FontUi, pr.left + 20, pr.top + 30, "Opening the page...", RGB(110, 110, 110));
        }
        GdiSetClip(s, &clip);
    }
    PaintScrollbar(s, c);
    /* the status bar: where a link goes or how loading is going; the progress; the zone */
    {
        RECT st = MakeRect(c.left, c.bottom - STATUS_H, c.right - c.left, STATUS_H);
        GdiFillRect(s, st, FACE);
        CHAR t[400];
        t[0] = 0;
        if (HotLink) {
            CHAR u[HTTP_URL_MAX];
            PCSTR href = WebAttr(HotLink, "href");
            HttpResolveUrl(Doc ? Doc->Url : "", href ? href : "", u, sizeof(u));
            _snprintf(t, sizeof(t), "Shortcut to %s", u);
        } else if (Load && Load->Phase == 0) {
            ULONG b = Load->Resp ? Load->Resp->Progress : 0;
            if (b) _snprintf(t, sizeof(t), "Opening page %s... (%u KB)", AddressUrl, (b + 1023) / 1024);
            else _snprintf(t, sizeof(t), "Finding site: %s", AddressUrl);
        } else if (Load && Load->Phase < 3 && Load->ImagesTotal) {
            _snprintf(t, sizeof(t), "(%u items remaining) Downloading pictures...", Load->ImagesTotal - MIN(Load->ImagesDone, Load->ImagesTotal));
        } else strncpy(t, Status[0] ? Status : "Done", sizeof(t) - 1);
        t[sizeof(t) - 1] = 0;
        LONG zoneW = 150, progW = 110;
        RECT p1 = MakeRect(st.left + 2, st.top + 3, st.right - st.left - zoneW - progW - 18, STATUS_H - 5);
        RECT p2 = MakeRect(p1.right + 2, p1.top, progW, p1.bottom - p1.top);
        RECT p3 = MakeRect(p2.right + 2, p1.top, zoneW, p1.bottom - p1.top);
        Edge(s, p1, SHADOW, RGB(255, 255, 255)); Edge(s, p2, SHADOW, RGB(255, 255, 255)); Edge(s, p3, SHADOW, RGB(255, 255, 255));
        if (ShIcons.Browser16) GdiDrawImageScaled(s, ShIcons.Browser16, MakeRect(p1.left + 2, p1.top + 1, 14, 14), 255);
        FontDrawFit(s, Apxw.FontUi, p1.left + 20, p1.top + 13, t, RGB(0, 0, 0), p1.right - p1.left - 24);
        if (loading) {                                         /* IE5's blocks */
            LONG frac = Load->Phase == 0 ? 25 + (LONG)MIN(Load->Resp ? Load->Resp->Progress / 4096 : 0, 40u) :
                        Load->ImagesTotal ? 70 + (LONG)(Load->ImagesDone * 30 / Load->ImagesTotal) : 85;
            LONG fw = (p2.right - p2.left - 4) * frac / 100;
            for (LONG x = 0; x + 6 <= fw; x += 8) GdiFillRect(s, MakeRect(p2.left + 2 + x, p2.top + 2, 6, p2.bottom - p2.top - 4), RGB(0, 0, 128));
        }
        /* the zone: a globe, "Internet" */
        GdiRoundRect(s, MakeRect(p3.left + 4, p3.top + 1, 14, 14), 7, RGB(0, 0, 255), RGB(0, 0, 255));
        GdiFillRect(s, MakeRect(p3.left + 7, p3.top + 4, 4, 3), RGB(0, 255, 0)); GdiFillRect(s, MakeRect(p3.left + 11, p3.top + 8, 4, 4), RGB(0, 255, 0));
        FontDraw(s, Apxw.FontUi, p3.left + 24, p3.top + 13, !strncmp(AddressUrl, "apex:", 5) ? "My Computer" : "Internet", RGB(0, 0, 0));
    }
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    if (y < c.top + TAB_H) {
        for (int i = 0; i < TabCount; i++) {
            RECT t = TabRect(c, i), xr = TabCloseRect(c, i);
            if (PtInRect(&xr, x, y)) return BR_TABCLOSE + i;
            if (PtInRect(&t, x, y)) return BR_TAB + i;
        }
        RECT n = ButtonRect(c, BR_NEWTAB);
        if (TabCount < MAX_TABS && PtInRect(&n, x, y)) return BR_NEWTAB;
        return 0;
    }
    static const int ids[] = { BR_BACK, BR_FORWARD, BR_STOP, BR_REFRESH, BR_HOME, BR_SEARCH, BR_ADDRESS, BR_GO,
                               BR_MBAR, BR_MBAR + 1, BR_MBAR + 2, BR_MBAR + 3, BR_MBAR + 4, BR_MBAR + 5 };
    for (ULONG i = 0; i < ARRAYSIZE(ids); i++) { RECT r = ButtonRect(c, ids[i]); if (PtInRect(&r, x, y)) return ids[i]; }
    if (LiveBarOn()) { RECT lb = LiveRect(c); if (PtInRect(&lb, x, y)) return LiveHit(c, x, y); }
    if (PopupBlocked[0]) { RECT ib = MakeRect(c.left, c.top + BAR_H - INFO_H, c.right - c.left, INFO_H); if (PtInRect(&ib, x, y)) return BR_INFOBAR; }
    RECT ar = ButtonRect(c, BR_ADDRESS), pill = MakeRect(c.left + 60, ar.top - 3, ar.right - c.left - 60 + 20, ar.bottom - ar.top + 6);
    if (PtInRect(&pill, x, y)) return BR_ADDRESS;
    RECT pr = PageRect(c);
    if (PtInRect(&pr, x, y)) return BR_PAGE;
    RECT sb = { pr.right, pr.top, c.right, pr.bottom };
    if (PtInRect(&sb, x, y)) return BR_SCROLL;
    return 0;
}

static VOID ScrollTo(LONG y)
{
    RECT pr = PageRect(ShClientRect(&BrowserWindow));
    LONG maxs = MAX(Lay.Height - (pr.bottom - pr.top), 0);
    y = CLAMP(y, 0, maxs);
    if (y == ScrollY) return;
    ScrollY = y;
    ShInvalidateWindow(&BrowserWindow);
}

static VOID GoAddress(VOID)
{
    CHAR u[HTTP_URL_MAX];
    /* the box may hold a shortened copy of a long address that wasn't changed */
    if (!strncmp(AddressUrl, Address.Text, strlen(Address.Text)) && strlen(Address.Text) == sizeof(Address.Text) - 1) strcpy(u, AddressUrl);
    else Normalize(Address.Text, u, sizeof(u));
    AddressFocus = FALSE;
    Navigate(u, NULL, 0);
}

static WNODE *MenuOptions[40];

/* a <select>: its options as a menu (MenuOptions holds them) */
static VOID OpenSelect(PSHWINDOW w, WNODE *sel, LONG x, LONG y)
{
    static SH_MENU_ITEM items[40];
    ULONG n = 0;
    WNODE *cur = Selected(sel);
    for (; n < 40 && MenuOptions[n]; n++) {
        WNODE *o = MenuOptions[n];
        PCSTR t = "";
        for (WNODE *tx = o->First; tx; tx = tx->Next) if (tx->Type == N_TEXT) { t = tx->Text; break; }
        while (*t == ' ' || *t == '\n') t++;
        items[n] = (SH_MENU_ITEM){ t, 100 + (int)n };
        items[n].Checked = o == cur;
        items[n].Radio = TRUE;
    }
    if (!n) return;
    MenuSelect = sel;
    ShShowPopupMenu(w, items, n, x, y);
}

/* the element with id= (or <a name=>) for a #fragment */
static WNODE *FindAnchor(WNODE *n, PCSTR Name)
{
    WNODE *stack[128];
    int top = 0;
    while (n) {
        if (n->Type == N_ELEMENT) {
            if (n->Id && !strcmp(n->Id, Name)) return n;
            if (n->Tag == TAG_A) { PCSTR nm = WebAttr(n, "name"); if (nm && !strcmp(nm, Name)) return n; }
            if (n->First && top < 128) { stack[top++] = n; n = n->First; continue; }
        }
        while (!n->Next && top) n = stack[--top];
        n = n->Next;
    }
    return NULL;
}

/* after scripts ran: restyle and lay out what they changed, go where they asked, show their alerts */
static VOID AlertDone(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Button); }
static VOID ScriptsChanged(VOID)
{
    if (!Doc) return;
    if (WebJsTakeDirty(Doc)) {
        WebComputeStyles(Doc);
        DoLayout(TRUE);
        SetTitle();
        ShInvalidateWindow(&BrowserWindow);
    }
    static CHAR text[512];
    if (WebJsTakeAlert(Doc, text, sizeof(text))) {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(&BrowserWindow, "Message from the page", text, MB_ICON_INFO, ok, 1, 0, 0, AlertDone, NULL);
    }
    CHAR u[HTTP_URL_MAX];
    if (WebJsTakeNavigation(Doc, u, sizeof(u))) Navigate(u, NULL, 0);
    if (WebJsTakePopup(Doc, u, sizeof(u))) {         /* XP SP2: the pop-up is blocked, and the Information Bar says so */
        strcpy(PopupBlocked, u);
        strcpy(Status, "Pop-up blocked. To see this pop-up or additional options click the Information Bar.");
        ShPlaySound(SND_NOTIFY);
        ShInvalidateWindow(&BrowserWindow);
    }
}

static VOID ClickPage(PSHWINDOW w, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    RECT pr = PageRect(c);
    AddressFocus = FALSE;
    if (!Doc) return;
    DITEM *it = WebHitTest(&Lay, x - pr.left, y - pr.top + ScrollY);
    WNODE *prevFocus = Focus;
    Focus = NULL;
    /* the page's scripts see the click first */
    if (it && Doc->Js) {
        WNODE *target = it->Node ? it->Node : it->Elem ? it->Elem : it->Link;
        if (target) {
            if (it->Kind == DI_CHECK) {
                PCSTR t = WebAttr(target, "type");
                if (t && !_stricmp(t, "radio")) SetRadio(target); else target->Checked = !target->Checked;
            }
            BOOLEAN go = WebJsEvent(Doc, target, "click");
            if (it->Kind == DI_CHECK) { WebJsEvent(Doc, target, "change"); ScriptsChanged(); ShInvalidateWindow(w); return; }
            ScriptsChanged();
            if (!go) { ShInvalidateWindow(w); return; }
            /* the click may have rebuilt the page under the pointer */
            it = WebHitTest(&Lay, x - pr.left, y - pr.top + ScrollY);
            if (!it) { ShInvalidateWindow(w); return; }
        }
    }
    if (it && it->Node && (it->Kind == DI_INPUT || it->Kind == DI_BUTTON || it->Kind == DI_CHECK || it->Kind == DI_IMAGE)) {
        WNODE *n = it->Node;
        if (it->Kind == DI_INPUT) { Focus = n; EnsureValue(n); CaretOn = TRUE; CaretAt = ShTicks(); }
        else if (it->Kind == DI_CHECK) {
            PCSTR t = WebAttr(n, "type");
            if (t && !_stricmp(t, "radio")) SetRadio(n); else n->Checked = !n->Checked;
        } else if (n->Tag == TAG_SELECT) {
            /* the options, as a menu */
            ULONG k = 0;
            memset(MenuOptions, 0, sizeof(MenuOptions));
            for (WNODE *o = n->First; o && k < 40; o = o->Next) {
                if (o->Type == N_ELEMENT && o->Tag == TAG_OPTION) MenuOptions[k++] = o;
                else if (o->Type == N_ELEMENT) for (WNODE *d = o->First; d && k < 40; d = d->Next) if (d->Type == N_ELEMENT && d->Tag == TAG_OPTION) MenuOptions[k++] = d;
            }
            OpenSelect(w, n, x, y);
        } else {
            PCSTR t = n->Tag == TAG_INPUT ? WebAttr(n, "type") : WebAttr(n, "type");
            BOOLEAN submit = n->Tag == TAG_BUTTON ? !t || !_stricmp(t, "submit") : t && (!_stricmp(t, "submit") || !_stricmp(t, "image"));
            if (t && !_stricmp(t, "reset")) { }
            else if (submit) { Submit(FormOf(n), n); return; }
            else if (it->Link) goto link;
        }
        ShInvalidateWindow(w);
        return;
    }
    if (it && it->Link) {
link:   {
            PCSTR href = WebAttr(it->Link, "href");
            if (!href) return;
            while (*href == ' ') href++;
            if (href[0] == '#') {
                /* a place on this page */
                if (!href[1] || !_stricmp(href, "#top")) { ScrollTo(0); return; }
                WNODE *t = FindAnchor(Doc->Root, href + 1);
                if (t && t->Y) ScrollTo(t->Y - 1 - 8);
                return;
            }
            CHAR u[HTTP_URL_MAX];
            HttpResolveUrl(Doc->Url, href, u, sizeof(u));
            PCSTR hash = strchr(href, '#');
            if (hash && hash[1] && !strcmp(u, Doc->Url)) {         /* this page, another place */
                WNODE *t = FindAnchor(Doc->Root, hash + 1);
                if (t && t->Y) { ScrollTo(t->Y - 1 - 8); return; }
            }
            ShPlaySound(SND_NAVIGATE);
            Navigate(u, NULL, 0);
        }
        return;
    }
    if (prevFocus) ShInvalidateWindow(w);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    RECT c = ShClientRect(w);
    if (id >= BR_TABCLOSE && id < BR_TABCLOSE + MAX_TABS) { CloseTab(id - BR_TABCLOSE); return; }
    if (id >= BR_TAB && id < BR_TAB + MAX_TABS) { SwitchTab(id - BR_TAB); return; }
    if (id != BR_LV_SEARCH && id != BR_LV_GO) LiveFocus = FALSE;
    if (id >= BR_LV_BUTTON && id < BR_LV_BUTTON + LB_COUNT) { LiveButton(id - BR_LV_BUTTON); ShInvalidateWindow(w); return; }
    if (id == BR_INFOBAR && PopupBlocked[0]) {       /* the Information Bar: show the pop-up after all (it opens here: no tabs) */
        CHAR u[HTTP_URL_MAX];
        strcpy(u, PopupBlocked);
        PopupBlocked[0] = 0;
        Navigate(u, NULL, 0);
        return;
    }
    switch (id) {
    case BR_LV_ENGINE: {
        static SH_MENU_ITEM m[ARRAYSIZE(Engines)];
        for (ULONG i = 0; i < ARRAYSIZE(Engines); i++) { m[i].Text = Engines[i].Name; m[i].Command = CMD_ENGINE + (int)i; m[i].Checked = (int)i == Engine; m[i].Radio = TRUE; }
        RECT r = LiveEngineRect(c);
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.left, r.bottom + 2);
        return;
    }
    case BR_LV_SEARCH:
        if (!LiveFocus) { LiveFocus = TRUE; AddressFocus = FALSE; Focus = NULL; LiveSearch.AllSelected = TRUE; LiveSearch.Caret = LiveSearch.Len; }
        else ShEditClick(&LiveSearch, MakeRect(LiveSearchRect(c).left + 10, LiveSearchRect(c).top + 1, LiveSearchRect(c).right - LiveSearchRect(c).left - 44, 24), x);
        CaretOn = TRUE;
        break;
    case BR_LV_GO: if (LiveSearch.Text[0]) LiveGo(Engines[Engine].Url, NULL); else { LiveFocus = TRUE; AddressFocus = FALSE; } break;
    case BR_LV_CLOSE: LiveHidden = TRUE; LiveSave(); LiveFocus = FALSE; DoLayout(TRUE); break;
    case BR_NEWTAB: NewTab(HOME_URL); return;
    case BR_MENU: {
        static SH_MENU_ITEM m[] = {
            { "New tab\tCtrl+T", CMD_NEWTAB }, { "Close tab\tCtrl+W", CMD_CLOSETAB }, { NULL, 0 },
            { "Start page", CMD_HOME }, { NULL, 0 }, { "Apex Live Toolbar", CMD_LIVEBAR }, { NULL, 0 },
            { "Options...", CMD_OPTIONS }, { "About " APP_NAME, CMD_ABOUT } };
        m[5].Disabled = !LiveInstalled();
        m[5].Checked = LiveBarOn();
        RECT r = ButtonRect(c, BR_MENU);
        ShShowPopupMenu(w, m, ARRAYSIZE(m), r.right - 200, r.bottom + 2);
        return;
    }
    case BR_BACK: GoHistory(-1); break;
    case BR_FORWARD: GoHistory(1); break;
    case BR_STOP: if (Load && Load->Phase < 3) { Load->Cancel = TRUE; strcpy(Status, "Stopped."); } break;
    case BR_SEARCH: Navigate(AddressSearchUrl(), NULL, 0); break;
    case BR_MBAR: case BR_MBAR + 1: case BR_MBAR + 2: case BR_MBAR + 3: case BR_MBAR + 4: case BR_MBAR + 5: {
        static SH_MENU_ITEM m[8], fav[ARRAYSIZE(Engines) + 2];
        ULONG k = 0;
        switch (id - BR_MBAR) {
        case 0: m[k++] = (SH_MENU_ITEM){ "Close", CMD_CLOSE }; break;
        case 1: m[k++] = (SH_MENU_ITEM){ "Copy Address", CMD_COPYADDR, !AddressUrl[0] }; break;
        case 2:
            m[k++] = (SH_MENU_ITEM){ "Apex Live Toolbar", CMD_LIVEBAR, !LiveInstalled(), LiveBarOn() };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            m[k++] = (SH_MENU_ITEM){ "Stop\tEsc", CMD_STOP, !(Load && Load->Phase < 3) };
            m[k++] = (SH_MENU_ITEM){ "Refresh\tF5", CMD_REFRESH };
            break;
        case 3:
            m[k++] = (SH_MENU_ITEM){ "ApexOS 2003 Start Page", CMD_HOME };
            m[k++] = (SH_MENU_ITEM){ NULL, 0 };
            for (ULONG j = 0; j < ARRAYSIZE(Engines) && k < ARRAYSIZE(m); j++) m[k++] = (SH_MENU_ITEM){ Engines[j].Name, CMD_ENGINE + 10 + (int)j };
            break;
        case 4: m[k++] = (SH_MENU_ITEM){ "Internet Options...", CMD_OPTIONS }; break;
        default: m[k++] = (SH_MENU_ITEM){ "About " APP_NAME, CMD_ABOUT }; break;
        }
        (void)fav;
        RECT r = ButtonRect(c, id);
        ShShowPopupMenu(w, m, k, r.left, r.bottom + 1);
        return;
    }
    case BR_REFRESH: Refresh(); break;
    case BR_HOME: Navigate(HOME_URL, NULL, 0); break;
    case BR_GO: GoAddress(); break;
    case BR_ADDRESS:
        if (!AddressFocus) { AddressFocus = TRUE; Focus = NULL; Address.AllSelected = TRUE; Address.Caret = Address.Len; }
        else ShEditClick(&Address, ButtonRect(c, BR_ADDRESS), x);
        if (Dbl) { Address.AllSelected = TRUE; Address.Caret = Address.Len; }
        CaretOn = TRUE;
        break;
    case BR_PAGE: ClickPage(w, x, y, Dbl); return;
    case BR_SCROLL: {
        RECT pr = PageRect(c);
        LONG vh = pr.bottom - pr.top;
        LONG th = MAX(30, Lay.Height ? vh * vh / Lay.Height : vh);
        LONG ty = pr.top + (vh - th) * ScrollY / MAX(Lay.Height - vh, 1);
        if (y < ty) ScrollTo(ScrollY - vh + 40);
        else if (y > ty + th) ScrollTo(ScrollY + vh - 40);
        break;
    }
    }
    ShInvalidateWindow(w);
}

static VOID Drag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase)
{
    UNREFERENCED_PARAMETER(x);
    if (id != BR_SCROLL) return;
    RECT pr = PageRect(ShClientRect(w));
    LONG vh = pr.bottom - pr.top;
    if (Phase == DRAG_BEGIN) { DragY0 = y; DragScroll0 = ScrollY; return; }
    LONG th = MAX(30, Lay.Height ? vh * vh / Lay.Height : vh);
    LONG range = MAX(vh - th, 1);
    ScrollTo(DragScroll0 + (y - DragY0) * MAX(Lay.Height - vh, 0) / range);
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    UNREFERENCED_PARAMETER(w);
    ScrollTo(ScrollY - Delta * 48);
}

static VOID FieldKey(PKEY_EVENT k)
{
    WNODE *n = Focus;
    EnsureValue(n);
    if (!n->Value) return;
    BOOLEAN multi = n->Tag == TAG_TEXTAREA;
    if (k->Ctrl && (k->Code == 0x2F)) {             /* Ctrl+V */
        ULONG cl;
        PCSTR t = ShGetClipboardText(&cl);
        for (ULONG i = 0; t && i < cl && n->ValueLen + 2 < n->ValueCap; i++)
            if (t[i] != '\r' && (multi || t[i] != '\n')) n->Value[n->ValueLen++] = t[i];
        n->Value[n->ValueLen] = 0;
        return;
    }
    if (k->Ch == '\b') {
        if (n->ValueLen) {
            do n->ValueLen--; while (n->ValueLen && ((UCHAR)n->Value[n->ValueLen] & 0xC0) == 0x80);
            n->Value[n->ValueLen] = 0;
        }
        return;
    }
    if (k->Ch == '\n') {
        if (multi && n->ValueLen + 2 < n->ValueCap) { n->Value[n->ValueLen++] = '\n'; n->Value[n->ValueLen] = 0; return; }
        if (!multi) Submit(FormOf(n), NULL);
        return;
    }
    if (k->Ch == '\t') return;
    if ((UCHAR)k->Ch >= 32 && n->ValueLen + 2 < n->ValueCap) {
        n->Value[n->ValueLen++] = k->Ch;
        n->Value[n->ValueLen] = 0;
    }
    if (Doc && Doc->Js) { WebJsEvent(Doc, n, "input"); ScriptsChanged(); }
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    RECT pr = PageRect(ShClientRect(w));
    LONG vh = pr.bottom - pr.top;
    /* keys that work everywhere */
    /* (Ctrl+T: Thundershock 1.0 has no tabs) */
    if (k->Ctrl && k->Code == 0x11) { CloseTab(Cur); return; }                                   /* Ctrl+W */
    if (k->Ctrl && k->Code == 0x0F) { SwitchTab((Cur + (k->Shift ? TabCount - 1 : 1)) % TabCount); return; }   /* Ctrl+Tab */
    if (k->Code == 0x3F) { Refresh(); ShInvalidateWindow(w); return; }                          /* F5 */
    if (k->Alt && k->Code == 0x4B) { GoHistory(-1); return; }                                    /* Alt+Left */
    if (k->Alt && k->Code == 0x4D) { GoHistory(1); return; }                                     /* Alt+Right */
    if ((k->Ctrl && k->Code == 0x26) || (k->Alt && k->Code == 0x20) || (k->Code == 0x3E && !k->Ctrl)) {   /* Ctrl+L, Alt+D, F4 */
        AddressFocus = TRUE;
        LiveFocus = FALSE;
        Focus = NULL;
        Address.AllSelected = TRUE;
        Address.Caret = Address.Len;
        ShInvalidateWindow(w);
        return;
    }
    if (k->Code == 0x01 && Load && Load->Phase < 3) { Load->Cancel = TRUE; strcpy(Status, "Stopped."); ShInvalidateWindow(w); return; }
    if (k->Ctrl && k->Code == 0x12 && LiveBarOn()) {                 /* Ctrl+E: the toolbar's search */
        LiveFocus = TRUE; AddressFocus = FALSE; Focus = NULL;
        LiveSearch.AllSelected = TRUE; LiveSearch.Caret = LiveSearch.Len;
        ShInvalidateWindow(w);
        return;
    }
    if (LiveFocus && LiveBarOn()) {
        if (k->Ch == '\n') { if (LiveSearch.Text[0]) LiveGo(Engines[Engine].Url, NULL); ShInvalidateWindow(w); return; }
        if (k->Code == 0x01) { LiveFocus = FALSE; ShInvalidateWindow(w); return; }
        if (ShEditKey(&LiveSearch, k)) { CaretOn = TRUE; CaretAt = ShTicks(); }
        ShInvalidateWindow(w);
        return;
    }
    if (AddressFocus) {
        if (k->Ch == '\n') { GoAddress(); return; }
        if (k->Code == 0x01) { AddressFocus = FALSE; SetAddress(AddressUrl); ShInvalidateWindow(w); return; }
        if (ShEditKey(&Address, k)) { CaretOn = TRUE; CaretAt = ShTicks(); }
        ShInvalidateWindow(w);
        return;
    }
    if (Focus) {
        if (k->Code == 0x01) { Focus = NULL; ShInvalidateWindow(w); return; }
        FieldKey(k);
        CaretOn = TRUE;
        CaretAt = ShTicks();
        ShInvalidateWindow(w);
        return;
    }
    switch (k->Code) {
    case 0x48: ScrollTo(ScrollY - 40); break;                   /* Up */
    case 0x50: ScrollTo(ScrollY + 40); break;                   /* Down */
    case 0x49: ScrollTo(ScrollY - vh + 40); break;              /* Page Up */
    case 0x51: case 0x39: ScrollTo(ScrollY + (k->Shift ? -(vh - 40) : vh - 40)); break;   /* Page Down, Space */
    case 0x47: ScrollTo(0); break;                              /* Home */
    case 0x4F: ScrollTo(Lay.Height); break;                     /* End */
    case 0x0E: GoHistory(k->Shift ? 1 : -1); break;             /* Backspace */
    }
}

static VOID MenuCommand(PSHWINDOW w, int Cmd)
{
    switch (Cmd) {
    case CMD_NEWTAB: NewTab(HOME_URL); return;
    case CMD_STOP: if (Load && Load->Phase < 3) { Load->Cancel = TRUE; strcpy(Status, "Stopped."); } ShInvalidateWindow(w); return;
    case CMD_REFRESH: Refresh(); ShInvalidateWindow(w); return;
    case CMD_CLOSE: ShRequestClose(w); return;
    case CMD_COPYADDR: ShSetClipboardText(AddressUrl, (ULONG)strlen(AddressUrl)); return;
    case CMD_CLOSETAB: CloseTab(Cur); return;
    case CMD_HOME: Navigate(HOME_URL, NULL, 0); ShInvalidateWindow(w); return;
    case CMD_LIVEBAR: LiveHidden = !LiveHidden; LiveSave(); DoLayout(TRUE); ShInvalidateWindow(w); return;
    case CMD_OPTIONS: ShOpenWindow(&BrowserOptionsWindow); return;
    case CMD_ABOUT: {
        static PCSTR const ok[] = { "OK" };
        ShMessageBox(w, "About " APP_NAME, APP_NAME "\nThe web browser of ApexOS 2003 (Apex Browser until Milestone 30)\n\n"
                     "Tabs, CSS flex and grid, calc(), gradients and shadows, JavaScript, and secure sites over TLS 1.2.",
                     MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    }
    if (Cmd >= CMD_ENGINE + 10 && Cmd < CMD_ENGINE + 10 + (int)ARRAYSIZE(Engines)) {      /* Favorites: the site's front page */
        CHAR u[HTTP_URL_MAX];
        strncpy(u, Engines[Cmd - CMD_ENGINE - 10].Url, sizeof(u) - 1);
        u[sizeof(u) - 1] = 0;
        PCHAR p = strstr(u, "://");
        p = p ? strchr(p + 3, '/') : NULL;
        if (p) p[1] = 0;
        Navigate(u, NULL, 0);
        ShInvalidateWindow(w);
        return;
    }
    if (Cmd >= CMD_ENGINE && Cmd < CMD_ENGINE + (int)ARRAYSIZE(Engines)) {
        Engine = Cmd - CMD_ENGINE;
        LiveSave();
        LiveFocus = TRUE;
        AddressFocus = FALSE;
        ShInvalidateWindow(w);
        return;
    }
    if (Cmd >= 100 && Cmd < 140 && MenuSelect) {
        WNODE *o = MenuOptions[Cmd - 100];
        if (o) {
            for (int i = 0; i < 40; i++) if (MenuOptions[i]) MenuOptions[i]->Checked = FALSE;
            o->Checked = TRUE;
            DoLayout(TRUE);
        }
        MenuSelect = NULL;
        ShInvalidateWindow(w);
    }
}

static VOID Tick(PSHWINDOW w)
{
    Reap();
    BOOLEAN dirty = FALSE;
    if (Load && Load->Phase >= 1 && !Load->Adopted && Load->Doc) {
        Adopt(Load);
        ScriptsChanged();
        if (Load->Phase == 3) strcpy(Status, "Done");
        dirty = TRUE;
    }
    if (Load && Load->Phase == 3 && !Load->Adopted && !Load->Doc && !Load->Cancel) {
        strcpy(Status, "The page couldn't be opened.");
        Load->Adopted = TRUE;
        dirty = TRUE;
    }
    static LONG lastPhase = -1;
    LONG ph = Load ? Load->Phase : -1;
    if (ph != lastPhase) {
        lastPhase = ph;
        if (ph == 3) {
            if (Load && Load->Cancel) strcpy(Status, "Stopped.");
            else if (Doc && Doc->Status >= 400) _snprintf(Status, sizeof(Status), "Done (the site said %u)", Doc->Status);
            else strcpy(Status, "Done");
        }
        dirty = TRUE;
    }
    if (Load && Load->Phase < 3) {
        static ULONGLONG last;
        if (ShTicks() - last > 100) { last = ShTicks(); ShInvalidateWindow(w); }      /* the tab's spinner, the line of lightning */
    }
    /* the page's timers */
    if (Doc && Doc->Js && Load && Load->Adopted) {
        if (WebJsTick(Doc)) dirty = TRUE;
        ScriptsChanged();
    } else if (Doc && Doc->Js && !Load) { WebJsTick(Doc); ScriptsChanged(); }
    /* pictures */
    if (DecodeOne()) { RelayoutPending = TRUE; if (!RelayoutAt) RelayoutAt = ShTicks() + 250; }
    if (RelayoutPending && ShTicks() >= RelayoutAt) {
        RelayoutAt = 0;
        DoLayout(TRUE);
        dirty = TRUE;
    }
    /* the window was resized */
    if (Doc) {
        RECT pr = PageRect(ShClientRect(w));
        if (pr.right - pr.left != LayoutWidth && pr.right - pr.left > 0) { DoLayout(TRUE); dirty = TRUE; }
    }
    /* <meta http-equiv=refresh> */
    if (RefreshAt && ShTicks() >= RefreshAt) {
        RefreshAt = 0;
        if (History && HistPos >= 0) HistPos--;      /* the redirecting page doesn't stay in the history */
        Navigate(RefreshUrl, NULL, 0);
    }
    /* what the mouse is over */
    if (Doc && ShIsActive(w)) {
        RECT c = ShClientRect(w);
        RECT pr = PageRect(c);
        WNODE *hl = NULL, *hn = NULL;
        if (PtInRect(&pr, ShMouseX, ShMouseY)) {
            DITEM *it = WebHitTest(&Lay, ShMouseX - pr.left, ShMouseY - pr.top + ScrollY);
            if (it) { hl = it->Link; if (it->Kind == DI_BUTTON) hn = it->Node; }
        }
        if (hl != HotLink || hn != HotNode) { HotLink = hl; HotNode = hn; dirty = TRUE; }
        /* :hover (Milestone 31): restyle when the element under the mouse changes and a rule cares */
        WNODE *he = PtInRect(&pr, ShMouseX, ShMouseY) ? WebHitElement(&Lay, ShMouseX - pr.left, ShMouseY - pr.top + ScrollY) : NULL;
        if (he != Doc->Hover) {
            WNODE *old = Doc->Hover;
            Doc->Hover = he;
            if (WebHoverMatters(Doc, old, he)) {
                WebComputeStyles(Doc);
                DoLayout(TRUE);
                dirty = TRUE;
            }
        }
    }
    if (Doc && Doc->Focus != Focus) {                /* :focus and :focus-within */
        Doc->Focus = Focus;
        if (Doc->UsesFocus) { WebComputeStyles(Doc); DoLayout(TRUE); dirty = TRUE; }
    }
    /* the caret */
    if ((AddressFocus || Focus) && ShTicks() - CaretAt > ShCaretBlink) {
        CaretAt = ShTicks();
        CaretOn = !CaretOn;
        if (AddressFocus) ShInvalidate(ButtonRect(ShClientRect(w), BR_ADDRESS));
        else dirty = TRUE;
    }
    if (dirty) ShInvalidateWindow(w);
}

static CHAR PendingUrl[HTTP_URL_MAX];

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    OptLoad();
    if (PendingUrl[0]) { CHAR u[HTTP_URL_MAX]; strcpy(u, PendingUrl); PendingUrl[0] = 0; if (TabCount) Navigate(u, NULL, 0); else NewTab(u); }
    else if (!TabCount) NewTab(HOME_URL);
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    /* every tab's page goes */
    while (TabCount > 1) {
        int last = TabCount - 1;
        if (Cur != last) SwitchTab(last);
        FreeAll();
        if (History) ExFreePool(History);
        History = NULL;
        ExFreePool(Tabs[last]);
        TabCount--;
        Cur = TabCount - 1;
        RestoreTab(Tabs[Cur]);
    }
    FreeAll();
    if (History) ExFreePool(History);
    History = NULL;
    if (TabCount) ExFreePool(Tabs[0]);
    TabCount = 0;
    Cur = 0;
    HistCount = 0;
    HistPos = -1;
    Focus = NULL;
    HotLink = HotNode = NULL;
    AddressUrl[0] = 0;
    ShEditSet(&Address, "", FALSE);
    SetTitle();
    return TRUE;
}

/* "iexplore http://..." from Run, or a .html file from Computer */
VOID BrowserOpenUrl(PCSTR Url)
{
    CHAR u[HTTP_URL_MAX];
    Normalize(Url, u, sizeof(u));
    if (!BrowserWindow.Open) {
        strcpy(PendingUrl, u);
        ShOpenWindow(&BrowserWindow);
        if (!PendingUrl[0]) { ShBringToFront(&BrowserWindow); return; }
        PendingUrl[0] = 0;
    }
    ShBringToFront(&BrowserWindow);
    Navigate(u, NULL, 0);
}

VOID BrowserOpenFile(PCWSTR Path)
{
    CHAR p[300], u[400];
    ShUtf16ToUtf8(p, sizeof(p), Path, (ULONG)wcslen(Path));
    for (PCHAR c = p; *c; c++) if (*c == '\\') *c = '/';
    _snprintf(u, sizeof(u), "file:///%s", p);
    BrowserOpenUrl(u);
}

VOID BrowserInitialize(VOID)
{
    SHWINDOW *w = &BrowserWindow;
    strcpy(TitleBuf, APP_NAME);
    w->Title = TitleBuf;
    w->Icon = ShIcons.Browser16;
    w->Rect = MakeRect(70, 20, 880 + 2 * FRAME, 640 + TITLE_H + FRAME);
    w->MinW = 480;
    w->MinH = 320;
    w->Paint = Paint;
    w->NoDarkFilter = TRUE;              /* draws its own colours (dark mode leaves it, Milestone 27) */
    w->HitTest = HitTest;
    w->Click = Click;
    w->Drag = Drag;
    w->Wheel = Wheel;
    w->Key = Key;
    w->Tick = Tick;
    w->MenuCommand = MenuCommand;
    w->Opened = Opened;
    w->QueryClose = QueryClose;
    strcpy(Status, "Done");

    w = &BrowserOptionsWindow;
    w->Title = APP_NAME " Options";
    w->Icon = ShIcons.Browser16;
    w->Rect = MakeRect(240, 110, 460 + 2 * FRAME, 360 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = OptPaint;
    w->HitTest = OptHitTest;
    w->Click = OptClick;
    w->Key = OptKey;
    w->MenuCommand = OptMenu;
    w->Opened = OptOpened;
}
