/*
 * webjs.c - JavaScript for Apex Thundershock: QuickJS (apexwin/qjs, ES2023: classes, arrow functions,
 * let and const, template strings, destructuring, promises, async and await, modules, Proxy, Map
 * and Set) since Milestone 31, in place of Duktape; and the page's objects: window, document,
 * elements, events and timers.
 *
 * Each document has its own runtime. The page's <script>s run on the loader's thread before the
 * page is shown; after that everything (events, timers, promise jobs) runs on the desktop thread.
 * Elements are wrapped once (a table keyed by the WNODE's address), so properties a script puts on
 * an element stay. Scripts change the tree directly; Dirty tells the browser to restyle and lay the
 * page out again.
 */
#include "../shell.h"
#include "../web.h"
#include "../http.h"
#include "quickjs.h"
#include "webnet.h"

#define JS_TIMERS       64
#define JS_NETS         24          /* requests a page can have going at once (Milestone 33) */
#define JS_TIMEOUT_MS   4000

typedef struct {
    ULONG Id;
    ULONGLONG Due;
    ULONG Interval;             /* 0: once */
    JSValue Fn, Args;
    BOOLEAN Running, Cancelled;
} JSTIMER;

typedef struct { WNODE *N; JSValue V; } WRAP;

/* a request from a script (fetch, XMLHttpRequest): made on a thread of its own; the page and the
   thread each hold it, so a page closed mid-request doesn't pull it from under the thread */
typedef struct _JSNET {
    ULONG Id;
    volatile LONG Refs;
    volatile BOOLEAN Done, Cancel;
    CHAR Url[HTTP_URL_MAX];
    CHAR Method[16];
    CHAR ContentType[160];
    PCHAR Extra;
    PUCHAR Body;
    ULONG BodyLen;
    BOOLEAN HasBody;
    HTTP_RESPONSE R;
    NTSTATUS St;
} JSNET;

typedef struct _WEBJS {
    JSRuntime *Rt;
    JSContext *Ctx;
    WDOC *D;
    BOOLEAN Dirty;
    ULONGLONG Started;          /* this entry into the engine (for the time limit) */
    ULONGLONG Born;             /* for performance.now() */
    BOOLEAN Running, TimedOut;
    JSTIMER Timers[JS_TIMERS];
    ULONG NextTimer;
    PCHAR Write;                /* document.write output while a script runs */
    ULONG WriteLen, WriteCap;
    CHAR Navigate[HTTP_URL_MAX];
    CHAR Popup[HTTP_URL_MAX];               /* ApexOS 2003: a window.open the pop-up blocker stopped */
    CHAR Alert[512];
    BOOLEAN AlertPending;
    ULONG Errors;
    WRAP *Wraps;                /* WNODE -> its JS object */
    ULONG WrapCap, WrapCount;
    JSValue ElementProto, TextProto;
    PCHAR (*Fetch)(PVOID Ctx, PCSTR Url, PULONG Len);       /* while the loader runs the scripts: for modules */
    PVOID FetchCtx;
    JSNET *Nets[JS_NETS];
    ULONG NextNet;
} WEBJS;

static WEBJS *JsOf(JSContext *ctx) { return JS_GetContextOpaque(ctx); }

/* ================================================================ the tree */
static PCHAR Dup(WDOC *D, PCSTR s) { return WebStrDup(&D->Arena, s, (ULONG)strlen(s)); }

static VOID SetAttr(WDOC *D, WNODE *n, PCSTR Name, PCSTR Value)
{
    for (USHORT i = 0; i < n->AttrCount; i++)
        if (!strcmp(n->Attrs[i].Name, Name)) { n->Attrs[i].Value = Dup(D, Value); goto cache; }
    {
        WATTR *a = WebAlloc(&D->Arena, (n->AttrCount + 1) * sizeof(WATTR));
        if (!a) return;
        if (n->AttrCount) memcpy(a, n->Attrs, n->AttrCount * sizeof(WATTR));
        a[n->AttrCount].Name = Dup(D, Name);
        a[n->AttrCount].Value = Dup(D, Value);
        n->Attrs = a;
        n->AttrCount++;
    }
cache:
    if (!strcmp(Name, "id")) n->Id = WebAttr(n, "id");
    else if (!strcmp(Name, "class")) n->Class = WebAttr(n, "class");
}

static VOID RemoveAttr(WNODE *n, PCSTR Name)
{
    for (USHORT i = 0; i < n->AttrCount; i++)
        if (!strcmp(n->Attrs[i].Name, Name)) {
            n->Attrs[i] = n->Attrs[n->AttrCount - 1];
            n->AttrCount--;
            break;
        }
    if (!strcmp(Name, "id")) n->Id = NULL;
    else if (!strcmp(Name, "class")) n->Class = NULL;
}

static VOID Detach(WNODE *c)
{
    WNODE *p = c->Parent;
    if (!p) return;
    if (c->Prev) c->Prev->Next = c->Next; else p->First = c->Next;
    if (c->Next) c->Next->Prev = c->Prev; else p->Last = c->Prev;
    c->Parent = c->Prev = c->Next = NULL;
}

static VOID InsertBefore(WNODE *p, WNODE *c, WNODE *ref)
{
    Detach(c);
    if (!ref || ref->Parent != p) { WebAppend(p, c); return; }
    c->Parent = p;
    c->Next = ref;
    c->Prev = ref->Prev;
    if (ref->Prev) ref->Prev->Next = c; else p->First = c;
    ref->Prev = c;
}

static BOOLEAN Contains(WNODE *a, WNODE *b) { for (; b; b = b->Parent) if (a == b) return TRUE; return FALSE; }

static WNODE *NewText(WDOC *D, PCSTR s, ULONG n)
{
    WNODE *t = WebAlloc(&D->Arena, sizeof(WNODE));
    if (!t) return NULL;
    t->Type = N_TEXT;
    t->Text = WebStrDup(&D->Arena, s, n);
    t->TextLen = n;
    t->Order = D->NodeCount++;
    return t;
}

/* a growing text buffer in the pool */
typedef struct { PCHAR B; ULONG N, Cap; } SBUF;
static VOID Put(SBUF *s, PCSTR t, ULONG n)
{
    if (s->N + n + 1 > s->Cap) {
        ULONG cap = MAX(s->Cap * 2, s->N + n + 256);
        PCHAR b = ApexJsMalloc(cap);
        if (!b) return;
        if (s->B) { memcpy(b, s->B, s->N); ApexJsFree(s->B); }
        s->B = b;
        s->Cap = cap;
    }
    memcpy(s->B + s->N, t, n);
    s->N += n;
    s->B[s->N] = 0;
}
static VOID PutS(SBUF *s, PCSTR t) { Put(s, t, (ULONG)strlen(t)); }
static VOID PutEsc(SBUF *s, PCSTR t, ULONG n, BOOLEAN Attr)
{
    for (ULONG i = 0; i < n; i++) {
        CHAR c = t[i];
        if (c == '<') PutS(s, "&lt;"); else if (c == '>') PutS(s, "&gt;"); else if (c == '&') PutS(s, "&amp;");
        else if (Attr && c == '"') PutS(s, "&quot;"); else Put(s, &c, 1);
    }
}

static BOOLEAN IsVoid(USHORT t)
{
    return t == TAG_BR || t == TAG_IMG || t == TAG_INPUT || t == TAG_HR || t == TAG_META || t == TAG_LINK || t == TAG_COL ||
           t == TAG_WBR || t == TAG_AREA || t == TAG_BASE || t == TAG_EMBED || t == TAG_PARAM || t == TAG_SOURCE || t == TAG_TRACK;
}

static VOID Serialize(SBUF *s, WNODE *n, BOOLEAN Self)
{
    if (n->Type == N_TEXT) {
        BOOLEAN raw = n->Parent && (n->Parent->Tag == TAG_SCRIPT || n->Parent->Tag == TAG_STYLE);
        if (raw) Put(s, n->Text, n->TextLen); else PutEsc(s, n->Text, n->TextLen, FALSE);
        return;
    }
    if (Self) {
        PutS(s, "<"); PutS(s, n->Name);
        for (USHORT i = 0; i < n->AttrCount; i++) {
            PutS(s, " "); PutS(s, n->Attrs[i].Name); PutS(s, "=\"");
            PutEsc(s, n->Attrs[i].Value, (ULONG)strlen(n->Attrs[i].Value), TRUE);
            PutS(s, "\"");
        }
        PutS(s, ">");
        if (IsVoid(n->Tag)) return;
    }
    for (WNODE *c = n->First; c; c = c->Next) Serialize(s, c, TRUE);
    if (Self) { PutS(s, "</"); PutS(s, n->Name); PutS(s, ">"); }
}

static VOID TextOf(SBUF *s, WNODE *n)
{
    if (n->Type == N_TEXT) { Put(s, n->Text, n->TextLen); return; }
    if (n->Tag == TAG_BR) { PutS(s, "\n"); return; }
    for (WNODE *c = n->First; c; c = c->Next) TextOf(s, c);
}

/* a copy of a node (from another document's arena) into D */
static WNODE *CopyNode(WDOC *D, WNODE *n, BOOLEAN Deep)
{
    WNODE *c;
    if (n->Type == N_TEXT) return NewText(D, n->Text, n->TextLen);
    c = WebNewElement(D, Dup(D, n->Name));
    if (!c) return NULL;
    for (USHORT i = 0; i < n->AttrCount; i++) SetAttr(D, c, n->Attrs[i].Name, n->Attrs[i].Value);
    if (n->Value) { c->Value = WebStrDup(&D->Arena, n->Value, n->ValueLen); c->ValueLen = c->ValueCap = n->ValueLen; }
    c->Checked = n->Checked;
    if (Deep) for (WNODE *k = n->First; k; k = k->Next) { WNODE *x = CopyNode(D, k, TRUE); if (x) WebAppend(c, x); }
    return c;
}

/* HTML text into nodes of D, appended to Parent (before Before, if given) */
static VOID ParseInto(WDOC *D, WNODE *Parent, WNODE *Before, PCSTR Html, ULONG Len)
{
    static const char pre[] = "<!DOCTYPE html><html><body>";
    PCHAR buf = ApexJsMalloc(Len + sizeof(pre) + 16);
    if (!buf) return;
    memcpy(buf, pre, sizeof(pre) - 1);
    memcpy(buf + sizeof(pre) - 1, Html, Len);
    ULONG total = (ULONG)(sizeof(pre) - 1 + Len);
    buf[total] = 0;
    WDOC *T = WebParseHtml(D->Url, "text/html", (PUCHAR)buf, total);
    ApexJsFree(buf);
    if (!T) return;
    /* <head> things (a <style> at the start, say) land in the head: take them too */
    WNODE *srcs[2] = { T->Head, T->Body };
    for (int k = 0; k < 2; k++) {
        if (!srcs[k]) continue;
        for (WNODE *c = srcs[k]->First; c; c = c->Next) {
            if (k == 0 && c->Tag == TAG_TITLE) continue;
            WNODE *x = CopyNode(D, c, TRUE);
            if (x) InsertBefore(Parent, x, Before);
        }
    }
    WebFreeDocument(T);
}

static VOID ClearChildren(WNODE *n) { while (n->First) Detach(n->First); }

/* ================================================================ selectors */
/* compound selectors (tag, #id, .class, [attr], [attr=value], *) with descendant and child combinators, comma lists */
static BOOLEAN HasClass(WNODE *n, PCSTR c, ULONG len)
{
    PCSTR p = n->Class;
    if (!p) return FALSE;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        PCSTR s = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
        if ((ULONG)(p - s) == len && !memcmp(s, c, len)) return TRUE;
    }
    return FALSE;
}

static BOOLEAN MatchCompound(WNODE *n, PCSTR s, ULONG len)
{
    if (n->Type != N_ELEMENT) return FALSE;
    ULONG i = 0;
    while (i < len) {
        CHAR c = s[i];
        if (c == '*') { i++; continue; }
        if (c == '#' || c == '.') {
            ULONG j = ++i;
            while (j < len && s[j] != '#' && s[j] != '.' && s[j] != '[' && s[j] != ':') j++;
            if (c == '#') { if (!n->Id || strlen(n->Id) != j - i || memcmp(n->Id, s + i, j - i)) return FALSE; }
            else if (!HasClass(n, s + i, j - i)) return FALSE;
            i = j;
        } else if (c == '[') {
            ULONG j = ++i;
            while (j < len && s[j] != ']' && s[j] != '=') j++;
            CHAR name[48];
            ULONG nl = MIN(j - i, 47u);
            for (ULONG k = 0; k < nl; k++) name[k] = (CHAR)tolower(s[i + k]);
            name[nl] = 0;
            PCSTR v = WebAttr(n, name);
            if (!v) return FALSE;
            if (j < len && s[j] == '=') {
                ULONG a = j + 1, b;
                CHAR q = 0;
                if (a < len && (s[a] == '"' || s[a] == '\'')) q = s[a++];
                b = a;
                while (b < len && s[b] != (q ? q : ']')) b++;
                if (strlen(v) != b - a || memcmp(v, s + a, b - a)) return FALSE;
                j = b;
                if (q) j++;
            }
            while (j < len && s[j] != ']') j++;
            i = j + 1;
        } else if (c == ':') {
            /* pseudo-classes: :first-child and friends we can answer; the rest match */
            ULONG j = ++i;
            while (j < len && s[j] != '#' && s[j] != '.' && s[j] != '[' && s[j] != ':') j++;
            if (j - i == 11 && !memcmp(s + i, "first-child", 11)) {
                for (WNODE *p = n->Prev; p; p = p->Prev) if (p->Type == N_ELEMENT) return FALSE;
            } else if (j - i == 10 && !memcmp(s + i, "last-child", 10)) {
                for (WNODE *p = n->Next; p; p = p->Next) if (p->Type == N_ELEMENT) return FALSE;
            } else if (j - i == 7 && !memcmp(s + i, "checked", 7)) {
                if (!n->Checked) return FALSE;
            }
            i = j;
        } else {
            ULONG j = i;
            while (j < len && s[j] != '#' && s[j] != '.' && s[j] != '[' && s[j] != ':') j++;
            if (strlen(n->Name) != j - i) return FALSE;
            for (ULONG k = 0; k < j - i; k++) if (tolower(s[i + k]) != n->Name[k]) return FALSE;
            i = j;
        }
    }
    return TRUE;
}

/* one complex selector, matched right to left */
static BOOLEAN MatchComplex(WNODE *n, PCSTR s, ULONG len)
{
    while (len && (s[len - 1] == ' ' || s[len - 1] == '>')) len--;
    while (len && s[0] == ' ') { s++; len--; }
    if (!len) return FALSE;
    LONG e = (LONG)len - 1;
    LONG b = e;
    while (b >= 0 && s[b] != ' ' && s[b] != '>') b--;
    if (!MatchCompound(n, s + b + 1, (ULONG)(e - b))) return FALSE;
    if (b < 0) return TRUE;
    /* the combinator */
    LONG k = b;
    BOOLEAN child = FALSE;
    while (k >= 0 && (s[k] == ' ' || s[k] == '>')) { if (s[k] == '>') child = TRUE; k--; }
    if (k < 0) return TRUE;
    if (child) return n->Parent && MatchComplex(n->Parent, s, (ULONG)(k + 1));
    for (WNODE *p = n->Parent; p; p = p->Parent) if (MatchComplex(p, s, (ULONG)(k + 1))) return TRUE;
    return FALSE;
}

static BOOLEAN Matches(WNODE *n, PCSTR sel)
{
    PCSTR p = sel;
    while (*p) {
        PCSTR s = p;
        int depth = 0;
        while (*p && (*p != ',' || depth)) { if (*p == '(' || *p == '[') depth++; else if (*p == ')' || *p == ']') depth--; p++; }
        if (MatchComplex(n, s, (ULONG)(p - s))) return TRUE;
        if (*p == ',') p++;
    }
    return FALSE;
}

typedef struct { WNODE **L; ULONG N, Cap; } NLIST;
static VOID NAdd(NLIST *l, WNODE *n)
{
    if (l->N == l->Cap) {
        ULONG cap = l->Cap ? l->Cap * 2 : 32;
        WNODE **x = ApexJsMalloc(cap * sizeof(WNODE *));
        if (!x) return;
        if (l->L) { memcpy(x, l->L, l->N * sizeof(WNODE *)); ApexJsFree(l->L); }
        l->L = x;
        l->Cap = cap;
    }
    l->L[l->N++] = n;
}

enum { FIND_SELECTOR, FIND_TAG, FIND_CLASS, FIND_NAME };
static VOID Find(WNODE *n, int How, PCSTR What, NLIST *Out, BOOLEAN One)
{
    for (WNODE *c = n->First; c; c = c->Next) {
        if (One && Out->N) return;
        if (c->Type != N_ELEMENT) continue;
        BOOLEAN m = FALSE;
        if (How == FIND_SELECTOR) m = Matches(c, What);
        else if (How == FIND_TAG) m = !strcmp(What, "*") || !_stricmp(c->Name, What);
        else if (How == FIND_CLASS) {
            m = TRUE;
            for (PCSTR p = What; *p && m;) {
                while (*p == ' ') p++;
                PCSTR s = p;
                while (*p && *p != ' ') p++;
                if (p > s && !HasClass(c, s, (ULONG)(p - s))) m = FALSE;
            }
        } else if (How == FIND_NAME) { PCSTR v = WebAttr(c, "name"); m = v && !strcmp(v, What); }
        if (m) NAdd(Out, c);
        Find(c, How, What, Out, One);
    }
}

static WNODE *ById(WNODE *n, PCSTR Id)
{
    for (WNODE *c = n->First; c; c = c->Next) {
        if (c->Type != N_ELEMENT) continue;
        if (c->Id && !strcmp(c->Id, Id)) return c;
        WNODE *x = ById(c, Id);
        if (x) return x;
    }
    return NULL;
}

/* ================================================================ wrapping nodes */
/* each WNODE gets one JS object (kept until the page goes), so properties a script puts on it stay */
static JSClassID NodeClass;

static JSValue Wrap(JSContext *ctx, WNODE *n)
{
    WEBJS *J = JsOf(ctx);
    if (!n) return JS_NULL;
    ULONG h = (ULONG)(((ULONG_PTR)n >> 4) * 2654435761u);
    if (J->WrapCap) {
        for (ULONG i = h & (J->WrapCap - 1);; i = (i + 1) & (J->WrapCap - 1)) {
            if (!J->Wraps[i].N) break;
            if (J->Wraps[i].N == n) return JS_DupValue(ctx, J->Wraps[i].V);
        }
    }
    /* grow at half full */
    if ((J->WrapCount + 1) * 2 > J->WrapCap) {
        ULONG cap = J->WrapCap ? J->WrapCap * 2 : 256;
        WRAP *w = ApexJsMalloc(cap * sizeof(WRAP));
        if (!w) return JS_ThrowOutOfMemory(ctx);
        memset(w, 0, cap * sizeof(WRAP));
        for (ULONG i = 0; i < J->WrapCap; i++) {
            if (!J->Wraps[i].N) continue;
            ULONG k = (ULONG)(((ULONG_PTR)J->Wraps[i].N >> 4) * 2654435761u) & (cap - 1);
            while (w[k].N) k = (k + 1) & (cap - 1);
            w[k] = J->Wraps[i];
        }
        if (J->Wraps) ApexJsFree(J->Wraps);
        J->Wraps = w;
        J->WrapCap = cap;
    }
    JSValue o = JS_NewObjectProtoClass(ctx, n->Type == N_TEXT ? J->TextProto : J->ElementProto, NodeClass);
    if (JS_IsException(o)) return o;
    JS_SetOpaque(o, n);
    ULONG i = h & (J->WrapCap - 1);
    while (J->Wraps[i].N) i = (i + 1) & (J->WrapCap - 1);
    J->Wraps[i].N = n;
    J->Wraps[i].V = JS_DupValue(ctx, o);
    J->WrapCount++;
    return o;
}

static WNODE *NodeOf(JSValueConst v) { return JS_GetOpaque(v, NodeClass); }

#define THIS_NODE(n) WNODE *n = NodeOf(this_val); if (!n) return JS_ThrowTypeError(ctx, "not a node")
#define ARG(i) ((i) < argc ? argv[i] : JS_UNDEFINED)

/* a JS value as a C string for the length of a call (freed by ArgsFree) */
typedef struct { const char *S[4]; int N; JSContext *Ctx; } STRS;
static PCSTR Str(STRS *s, JSValueConst v, size_t *Len)
{
    size_t len;
    const char *p = JS_ToCStringLen(s->Ctx, &len, v);
    if (!p) { JS_FreeValue(s->Ctx, JS_GetException(s->Ctx)); len = 0; }
    if (s->N < 4) s->S[s->N++] = p;
    else if (p) { JS_FreeCString(s->Ctx, p); p = ""; len = 0; }      /* never more than 4 at once */
    if (Len) *Len = len;
    return p ? p : "";
}
static VOID StrsFree(STRS *s) { for (int i = 0; i < s->N; i++) if (s->S[i]) JS_FreeCString(s->Ctx, s->S[i]); }

static JSValue List(JSContext *ctx, WNODE **L, ULONG N)
{
    JSValue a = JS_NewArray(ctx);
    for (ULONG i = 0; i < N; i++) JS_SetPropertyUint32(ctx, a, i, Wrap(ctx, L[i]));
    return a;
}

static JSValue FindList(JSContext *ctx, WNODE *Root, int How, PCSTR What, BOOLEAN One)
{
    NLIST l = { 0 };
    if (Root) Find(Root, How, What, &l, One);
    JSValue r = One ? Wrap(ctx, l.N ? l.L[0] : NULL) : List(ctx, l.L, l.N);
    if (l.L) ApexJsFree(l.L);
    return r;
}

static JSValue SbufValue(JSContext *ctx, SBUF *s)
{
    JSValue v = JS_NewStringLen(ctx, s->B ? s->B : "", s->N);
    if (s->B) ApexJsFree(s->B);
    return v;
}

static VOID Changed(JSContext *ctx) { JsOf(ctx)->Dirty = TRUE; }

static VOID Lower(PCHAR Out, ULONG Size, PCSTR In)
{
    strncpy(Out, In, Size - 1);
    Out[Size - 1] = 0;
    for (PCHAR p = Out; *p; p++) *p = (CHAR)tolower(*p);
}

/* ================================================================ element methods */
static JSValue E_getAttribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    CHAR name[64];
    Lower(name, sizeof(name), Str(&s, ARG(0), NULL));
    StrsFree(&s);
    PCSTR v = WebAttr(n, name);
    return v ? JS_NewString(ctx, v) : JS_NULL;
}
static JSValue E_setAttribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    CHAR name[64];
    Lower(name, sizeof(name), Str(&s, ARG(0), NULL));
    SetAttr(JsOf(ctx)->D, n, name, Str(&s, ARG(1), NULL));
    StrsFree(&s);
    if (!strcmp(name, "value") && n->Tag == TAG_INPUT) { n->Value = NULL; n->ValueLen = 0; }
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue E_removeAttribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    CHAR name[64];
    Lower(name, sizeof(name), Str(&s, ARG(0), NULL));
    StrsFree(&s);
    RemoveAttr(n, name);
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue E_hasAttribute(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    CHAR name[64];
    Lower(name, sizeof(name), Str(&s, ARG(0), NULL));
    StrsFree(&s);
    return JS_NewBool(ctx, WebAttr(n, name) != NULL);
}
static JSValue E_appendChild(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(p);
    WNODE *c = NodeOf(ARG(0));
    if (!c || Contains(c, p)) return JS_ThrowTypeError(ctx, "can't append that");
    Detach(c);
    WebAppend(p, c);
    Changed(ctx);
    return JS_DupValue(ctx, ARG(0));
}
static JSValue E_insertBefore(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(p);
    WNODE *c = NodeOf(ARG(0)), *ref = NodeOf(ARG(1));
    if (!c || Contains(c, p)) return JS_ThrowTypeError(ctx, "can't insert that");
    InsertBefore(p, c, ref);
    Changed(ctx);
    return JS_DupValue(ctx, ARG(0));
}
static JSValue E_removeChild(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(p);
    WNODE *c = NodeOf(ARG(0));
    if (!c || c->Parent != p) return JS_ThrowTypeError(ctx, "not a child");
    Detach(c);
    Changed(ctx);
    return JS_DupValue(ctx, ARG(0));
}
static JSValue E_replaceChild(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(p);
    WNODE *c = NodeOf(ARG(0)), *old = NodeOf(ARG(1));
    if (!c || !old || old->Parent != p) return JS_ThrowTypeError(ctx, "not a child");
    InsertBefore(p, c, old);
    Detach(old);
    Changed(ctx);
    return JS_DupValue(ctx, ARG(1));
}
static JSValue E_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    Detach(n);
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue E_cloneNode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    return Wrap(ctx, CopyNode(JsOf(ctx)->D, n, JS_ToBool(ctx, ARG(0))));
}
static JSValue E_contains(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    WNODE *o = NodeOf(ARG(0));
    return JS_NewBool(ctx, o && Contains(n, o));
}
/* getElementsBy... and querySelector...: magic = how * 2 + one */
static JSValue E_find(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    JSValue r = FindList(ctx, n, magic >> 1, Str(&s, ARG(0), NULL), magic & 1);
    StrsFree(&s);
    return r;
}
static JSValue E_matches(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    BOOLEAN m = Matches(n, Str(&s, ARG(0), NULL));
    StrsFree(&s);
    return JS_NewBool(ctx, m);
}

/* ================================================================ element properties */
static JSValue G_tagName(JSContext *ctx, JSValueConst this_val)
{
    THIS_NODE(n);
    if (n->Type == N_TEXT) return JS_NewString(ctx, "#text");
    CHAR up[48];
    ULONG i = 0;
    for (; n->Name[i] && i < 47; i++) up[i] = (CHAR)toupper(n->Name[i]);
    up[i] = 0;
    return JS_NewString(ctx, up);
}
static JSValue G_nodeType(JSContext *ctx, JSValueConst this_val) { THIS_NODE(n); return JS_NewInt32(ctx, n->Type == N_TEXT ? 3 : 1); }
enum { R_PARENT, R_FIRST, R_LAST, R_NEXT, R_PREV, R_FIRSTEL, R_LASTEL, R_NEXTEL, R_PREVEL };
static JSValue G_rel(JSContext *ctx, JSValueConst this_val, int magic)
{
    THIS_NODE(n);
    WNODE *c = NULL;
    switch (magic) {
    case R_PARENT: c = n->Parent; break;
    case R_FIRST: c = n->First; break;
    case R_LAST: c = n->Last; break;
    case R_NEXT: c = n->Next; break;
    case R_PREV: c = n->Prev; break;
    case R_FIRSTEL: c = n->First; while (c && c->Type != N_ELEMENT) c = c->Next; break;
    case R_LASTEL: c = n->Last; while (c && c->Type != N_ELEMENT) c = c->Prev; break;
    case R_NEXTEL: c = n->Next; while (c && c->Type != N_ELEMENT) c = c->Next; break;
    case R_PREVEL: c = n->Prev; while (c && c->Type != N_ELEMENT) c = c->Prev; break;
    }
    return Wrap(ctx, c);
}
static JSValue G_kids(JSContext *ctx, JSValueConst this_val, int magic)
{
    THIS_NODE(n);
    NLIST l = { 0 };
    for (WNODE *c = n->First; c; c = c->Next) if (magic || c->Type == N_ELEMENT) NAdd(&l, c);
    JSValue r = List(ctx, l.L, l.N);
    if (l.L) ApexJsFree(l.L);
    return r;
}
static JSValue G_html(JSContext *ctx, JSValueConst this_val, int magic)
{
    THIS_NODE(n);
    SBUF s = { 0 };
    Serialize(&s, n, magic != 0);
    return SbufValue(ctx, &s);
}
static JSValue S_innerHTML(JSContext *ctx, JSValueConst this_val, JSValueConst val)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    size_t len;
    PCSTR h = Str(&s, val, &len);
    ClearChildren(n);
    ParseInto(JsOf(ctx)->D, n, NULL, h, (ULONG)len);
    StrsFree(&s);
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue G_text(JSContext *ctx, JSValueConst this_val)
{
    THIS_NODE(n);
    if ((n->Tag == TAG_SCRIPT || n->Tag == TAG_STYLE) && n->Value) return JS_NewStringLen(ctx, n->Value, n->ValueLen);
    SBUF s = { 0 };
    TextOf(&s, n);
    return SbufValue(ctx, &s);
}
static JSValue S_text(JSContext *ctx, JSValueConst this_val, JSValueConst val)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    size_t len;
    PCSTR t = Str(&s, val, &len);
    WDOC *D = JsOf(ctx)->D;
    if (n->Type == N_TEXT) { n->Text = WebStrDup(&D->Arena, t, (ULONG)len); n->TextLen = (ULONG)len; }
    else {
        ClearChildren(n);
        WNODE *x = NewText(D, t, (ULONG)len);
        if (x) WebAppend(n, x);
        if (n->Tag == TAG_TEXTAREA) { n->Value = WebStrDup(&D->Arena, t, (ULONG)len); n->ValueLen = n->ValueCap = (ULONG)len; }
    }
    StrsFree(&s);
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue G_value(JSContext *ctx, JSValueConst this_val)
{
    THIS_NODE(n);
    if (n->Value) return JS_NewStringLen(ctx, n->Value, n->ValueLen);
    if (n->Tag == TAG_TEXTAREA) return G_text(ctx, this_val);
    if (n->Tag == TAG_SELECT) {
        WNODE *sel = NULL, *first = NULL;
        NLIST l = { 0 };
        Find(n, FIND_TAG, "option", &l, FALSE);
        for (ULONG i = 0; i < l.N; i++) { if (!first) first = l.L[i]; if (WebAttr(l.L[i], "selected")) sel = l.L[i]; }
        if (l.L) ApexJsFree(l.L);
        if (!sel) sel = first;
        if (!sel) return JS_NewString(ctx, "");
        PCSTR v = WebAttr(sel, "value");
        if (v) return JS_NewString(ctx, v);
        SBUF s = { 0 };
        TextOf(&s, sel);
        return SbufValue(ctx, &s);
    }
    PCSTR v = WebAttr(n, "value");
    return JS_NewString(ctx, v ? v : "");
}
static JSValue S_value(JSContext *ctx, JSValueConst this_val, JSValueConst val)
{
    THIS_NODE(n);
    STRS s = { .Ctx = ctx };
    size_t len;
    PCSTR v = Str(&s, val, &len);
    WDOC *D = JsOf(ctx)->D;
    if (n->Tag == TAG_SELECT) {
        NLIST l = { 0 };
        Find(n, FIND_TAG, "option", &l, FALSE);
        for (ULONG i = 0; i < l.N; i++) {
            PCSTR ov = WebAttr(l.L[i], "value");
            if (ov && !strcmp(ov, v)) SetAttr(D, l.L[i], "selected", "selected"); else RemoveAttr(l.L[i], "selected");
        }
        if (l.L) ApexJsFree(l.L);
    } else {
        ULONG cap = (ULONG)len + 64;
        n->Value = WebAlloc(&D->Arena, cap);
        if (n->Value) { memcpy(n->Value, v, len); n->ValueLen = (ULONG)len; n->ValueCap = cap; }
    }
    StrsFree(&s);
    Changed(ctx);
    return JS_UNDEFINED;
}
static JSValue G_checked(JSContext *ctx, JSValueConst this_val) { THIS_NODE(n); return JS_NewBool(ctx, n->Checked); }
static JSValue S_checked(JSContext *ctx, JSValueConst this_val, JSValueConst val) { THIS_NODE(n); n->Checked = (BOOLEAN)JS_ToBool(ctx, val); Changed(ctx); return JS_UNDEFINED; }

/* attributes reflected as properties: magic indexes this table ('?': a boolean attribute) */
static const PCSTR Reflect[][2] = {
    { "id", "id" }, { "className", "class" }, { "href", "href" }, { "src", "src" }, { "title", "title" }, { "name", "name" },
    { "type", "type" }, { "alt", "alt" }, { "placeholder", "placeholder" }, { "action", "action" }, { "method", "method" },
    { "target", "target" }, { "rel", "rel" }, { "lang", "lang" }, { "htmlFor", "for" }, { "width", "width" }, { "height", "height" },
    { "disabled", "?disabled" }, { "hidden", "?hidden" }, { "selected", "?selected" }, { "readOnly", "?readonly" },
    { "required", "?required" }, { "multiple", "?multiple" }, { "role", "role" }, { "dir", "dir" }, { "tabIndex", "tabindex" },
};
static JSValue G_reflect(JSContext *ctx, JSValueConst this_val, int magic)
{
    THIS_NODE(n);
    PCSTR a = Reflect[magic][1];
    BOOLEAN boolean = a[0] == '?';
    PCSTR v = WebAttr(n, boolean ? a + 1 : a);
    if (boolean) return JS_NewBool(ctx, v != NULL);
    if (v && (!strcmp(a, "href") || !strcmp(a, "src") || !strcmp(a, "action"))) {
        CHAR u[HTTP_URL_MAX];
        HttpResolveUrl(JsOf(ctx)->D->Url, v, u, sizeof(u));
        return JS_NewString(ctx, u);
    }
    return JS_NewString(ctx, v ? v : "");
}
static JSValue S_reflect(JSContext *ctx, JSValueConst this_val, JSValueConst val, int magic)
{
    THIS_NODE(n);
    PCSTR a = Reflect[magic][1];
    if (a[0] == '?') { if (JS_ToBool(ctx, val)) SetAttr(JsOf(ctx)->D, n, a + 1, a + 1); else RemoveAttr(n, a + 1); }
    else {
        STRS s = { .Ctx = ctx };
        SetAttr(JsOf(ctx)->D, n, a, Str(&s, val, NULL));
        StrsFree(&s);
    }
    Changed(ctx);
    return JS_UNDEFINED;
}

/* the style attribute, one property at a time (the JS side turns camelCase into css-names) */
static JSValue N_getStyle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WNODE *n = NodeOf(ARG(0));
    STRS s = { .Ctx = ctx };
    PCSTR prop = Str(&s, ARG(1), NULL);
    PCSTR st = n ? WebAttr(n, "style") : NULL;
    ULONG pl = (ULONG)strlen(prop);
    JSValue r = JS_UNDEFINED;
    while (st && *st) {
        while (*st == ' ' || *st == ';') st++;
        PCSTR k = st;
        while (*st && *st != ':' && *st != ';') st++;
        PCSTR ke = st;
        while (ke > k && ke[-1] == ' ') ke--;
        if (*st != ':') continue;
        st++;
        while (*st == ' ') st++;
        PCSTR v = st;
        while (*st && *st != ';') st++;
        PCSTR ve = st;
        while (ve > v && ve[-1] == ' ') ve--;
        if ((ULONG)(ke - k) == pl && !_strnicmp(k, prop, pl)) { r = JS_NewStringLen(ctx, v, (size_t)(ve - v)); break; }
    }
    StrsFree(&s);
    return JS_IsUndefined(r) ? JS_NewString(ctx, "") : r;
}
static JSValue N_setStyle(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WNODE *n = NodeOf(ARG(0));
    if (!n) return JS_UNDEFINED;
    STRS s0 = { .Ctx = ctx };
    PCSTR prop = Str(&s0, ARG(1), NULL);
    PCSTR val = Str(&s0, ARG(2), NULL);
    PCSTR st = WebAttr(n, "style");
    ULONG pl = (ULONG)strlen(prop);
    SBUF s = { 0 };
    while (st && *st) {
        while (*st == ' ' || *st == ';') st++;
        PCSTR k = st;
        while (*st && *st != ';') st++;
        if (st == k) break;
        PCSTR colon = k;
        while (colon < st && *colon != ':') colon++;
        PCSTR ke = colon;
        while (ke > k && ke[-1] == ' ') ke--;
        if ((ULONG)(ke - k) == pl && !_strnicmp(k, prop, pl)) continue;
        Put(&s, k, (ULONG)(st - k));
        PutS(&s, ";");
    }
    if (*val) { PutS(&s, prop); PutS(&s, ":"); PutS(&s, val); PutS(&s, ";"); }
    SetAttr(JsOf(ctx)->D, n, "style", s.B ? s.B : "");
    if (s.B) ApexJsFree(s.B);
    StrsFree(&s0);
    Changed(ctx);
    return JS_UNDEFINED;
}

/* ================================================================ document and window */
static JSValue D_getElementById(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    STRS s = { .Ctx = ctx };
    WNODE *n = ById(JsOf(ctx)->D->Root, Str(&s, ARG(0), NULL));
    StrsFree(&s);
    return Wrap(ctx, n);
}
static JSValue D_find(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic)
{
    STRS s = { .Ctx = ctx };
    JSValue r = FindList(ctx, JsOf(ctx)->D->Root, magic >> 1, Str(&s, ARG(0), NULL), magic & 1);
    StrsFree(&s);
    return r;
}
static JSValue D_createElement(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WDOC *D = JsOf(ctx)->D;
    STRS s = { .Ctx = ctx };
    CHAR name[48];
    Lower(name, sizeof(name), Str(&s, ARG(0), NULL));
    StrsFree(&s);
    return Wrap(ctx, WebNewElement(D, Dup(D, name)));
}
static JSValue D_createTextNode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    STRS s = { .Ctx = ctx };
    size_t len;
    PCSTR t = Str(&s, ARG(0), &len);
    JSValue r = Wrap(ctx, NewText(JsOf(ctx)->D, t, (ULONG)len));
    StrsFree(&s);
    return r;
}
static JSValue D_root(JSContext *ctx, JSValueConst this_val, int magic)
{
    WDOC *D = JsOf(ctx)->D;
    return Wrap(ctx, magic == 0 ? D->Root : magic == 1 ? D->Head : D->Body);
}
static JSValue D_getTitle(JSContext *ctx, JSValueConst this_val) { return JS_NewString(ctx, JsOf(ctx)->D->Title); }
static JSValue D_setTitle(JSContext *ctx, JSValueConst this_val, JSValueConst val)
{
    WDOC *D = JsOf(ctx)->D;
    STRS s = { .Ctx = ctx };
    strncpy(D->Title, Str(&s, val, NULL), sizeof(D->Title) - 1);
    StrsFree(&s);
    JsOf(ctx)->Dirty = TRUE;
    return JS_UNDEFINED;
}
static JSValue D_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic)
{
    WEBJS *J = JsOf(ctx);
    for (int i = 0; i < argc; i++) {
        STRS s = { .Ctx = ctx };
        size_t len;
        PCSTR t = Str(&s, argv[i], &len);
        SBUF b = { J->Write, J->WriteLen, J->WriteCap };
        Put(&b, t, (ULONG)len);
        J->Write = b.B; J->WriteLen = b.N; J->WriteCap = b.Cap;
        StrsFree(&s);
    }
    if (magic) {
        SBUF b = { J->Write, J->WriteLen, J->WriteCap };
        Put(&b, "\n", 1);
        J->Write = b.B; J->WriteLen = b.N; J->WriteCap = b.Cap;
    }
    return JS_UNDEFINED;
}
static JSValue D_getUrl(JSContext *ctx, JSValueConst this_val) { return JS_NewString(ctx, JsOf(ctx)->D->Url); }
static JSValue W_url(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) { return D_getUrl(ctx, this_val); }
static JSValue W_navigate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    STRS s = { .Ctx = ctx };
    HttpResolveUrl(J->D->Url, Str(&s, ARG(0), NULL), J->Navigate, sizeof(J->Navigate));
    StrsFree(&s);
    return JS_UNDEFINED;
}
static JSValue W_popup(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    STRS s = { .Ctx = ctx };
    HttpResolveUrl(J->D->Url, Str(&s, ARG(0), NULL), J->Popup, sizeof(J->Popup));
    StrsFree(&s);
    return JS_UNDEFINED;
}
static JSValue W_alert(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    STRS s = { .Ctx = ctx };
    strncpy(J->Alert, argc ? Str(&s, argv[0], NULL) : "", sizeof(J->Alert) - 1);
    StrsFree(&s);
    J->AlertPending = TRUE;
    DbgPrint("Web: alert: %s\n", J->Alert);
    return JS_UNDEFINED;
}
static JSValue W_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    CHAR line[400];
    ULONG k = 0;
    for (int i = 0; i < argc && k < sizeof(line) - 2; i++) {
        STRS s = { .Ctx = ctx };
        PCSTR t = Str(&s, argv[i], NULL);
        if (i) line[k++] = ' ';
        while (*t && k < sizeof(line) - 2) line[k++] = *t++;
        StrsFree(&s);
    }
    line[k] = 0;
    DbgPrint("Web: console: %s\n", line);
    return JS_UNDEFINED;
}
static VOID ReportValue(WEBJS *J, JSValueConst e, PCSTR What)
{
    JSContext *ctx = J->Ctx;
    J->Errors++;
    STRS s = { .Ctx = ctx };
    PCSTR msg = Str(&s, e, NULL);
    PCSTR stack = "";
    if (JS_IsError(ctx, e)) {
        JSValue st = JS_GetPropertyStr(ctx, e, "stack");
        if (!JS_IsUndefined(st)) stack = Str(&s, st, NULL);
        JS_FreeValue(ctx, st);
    }
    DbgPrint("Web: %s: %s\n%s", What, msg, stack);
    StrsFree(&s);
}
static JSValue W_err(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    ReportValue(JsOf(ctx), ARG(0), "script error");
    return JS_UNDEFINED;
}

/* timers: magic = 1 for setInterval */
static JSValue W_setTimer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic)
{
    WEBJS *J = JsOf(ctx);
    int32_t ms = 0;
    if (argc > 1) JS_ToInt32(ctx, &ms, argv[1]);
    if (ms < 0) ms = 0;
    int slot = -1;
    for (int i = 0; i < JS_TIMERS; i++) if (!J->Timers[i].Id) { slot = i; break; }
    if (slot < 0 || !argc) return JS_NewInt32(ctx, 0);
    ULONG id = ++J->NextTimer;
    JSTIMER *t = &J->Timers[slot];
    t->Id = id;
    t->Interval = magic ? MAX((ULONG)ms, 10u) : 0;
    t->Due = KeQueryTickCount() + (ULONG)ms;
    t->Fn = JS_DupValue(ctx, argv[0]);
    t->Args = JS_NewArray(ctx);
    for (int i = 2; i < argc; i++) JS_SetPropertyUint32(ctx, t->Args, (uint32_t)(i - 2), JS_DupValue(ctx, argv[i]));
    return JS_NewUint32(ctx, id);
}
static VOID TimerFree(WEBJS *J, JSTIMER *t)
{
    if (!t->Id) return;
    t->Id = 0;
    JS_FreeValue(J->Ctx, t->Fn);
    JS_FreeValue(J->Ctx, t->Args);
    t->Fn = t->Args = JS_UNDEFINED;
}
static JSValue W_clearTimer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    uint32_t id = 0;
    if (argc) JS_ToUint32(ctx, &id, argv[0]);
    for (int i = 0; i < JS_TIMERS; i++) if (id && J->Timers[i].Id == id && !J->Timers[i].Running) TimerFree(J, &J->Timers[i]);
        else if (id && J->Timers[i].Id == id) J->Timers[i].Cancelled = TRUE;
    return JS_UNDEFINED;
}
static JSValue W_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    return JS_NewFloat64(ctx, (double)(KeQueryTickCount() - J->Born));
}

/* ================================================================ the network, for scripts (Milestone 33) */
static VOID Enter(WEBJS *J);
static VOID Leave(WEBJS *J);
static VOID Report(WEBJS *J, PCSTR What);
static VOID NetRelease(JSNET *n)
{
    if (__sync_sub_and_fetch(&n->Refs, 1)) return;
    HttpFree(&n->R);
    if (n->Extra) ExFreePool(n->Extra);
    if (n->Body) ExFreePool(n->Body);
    ExFreePool(n);
}

static VOID NetThread(PVOID Ctx)
{
    JSNET *n = Ctx;
    static const UCHAR empty[1];
    n->St = HttpRequestEx(n->Url, n->Method, n->ContentType[0] ? n->ContentType : NULL, n->HasBody ? (n->Body ? (PVOID)n->Body : (PVOID)empty) : NULL,
                          n->BodyLen, n->Extra, &n->R, &n->Cancel);
    n->Done = TRUE;
    NetRelease(n);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* method, url, header lines, body (string, ArrayBuffer or undefined), content type -> a request, not started */
static JSNET *NetNew(JSContext *ctx, int argc, JSValueConst *argv)
{
    STRS s = { .Ctx = ctx };
    PCSTR method = Str(&s, ARG(0), NULL), url = Str(&s, ARG(1), NULL), lines = Str(&s, ARG(2), NULL), type = Str(&s, ARG(4), NULL);
    JSNET *n = ExAllocatePoolZero(NonPagedPool, sizeof(JSNET), 'tNsJ');
    if (!n || !url || !HttpParseUrl(url, &(HTTP_URL){ 0 })) { if (n) ExFreePool(n); StrsFree(&s); return NULL; }
    strncpy(n->Url, url, sizeof(n->Url) - 1);
    strncpy(n->Method, method && *method ? method : "GET", sizeof(n->Method) - 1);
    for (PCHAR c = n->Method; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    if (type) strncpy(n->ContentType, type, sizeof(n->ContentType) - 1);
    if (lines && *lines) {
        SIZE_T l = strlen(lines);
        n->Extra = ExAllocatePoolWithTag(NonPagedPool, l + 1, 'tNsJ');
        if (n->Extra) memcpy(n->Extra, lines, l + 1);
    }
    StrsFree(&s);
    JSValueConst b = ARG(3);
    if (!JS_IsUndefined(b) && !JS_IsNull(b)) {
        n->HasBody = TRUE;
        size_t len = 0;
        const UCHAR *p = NULL;
        const char *str = NULL;
        if (JS_IsArrayBuffer(b)) p = JS_GetArrayBuffer(ctx, &len, b);
        else { str = JS_ToCStringLen(ctx, &len, b); p = (const UCHAR *)str; }
        if (p && len && len < (32u << 20)) {
            n->Body = ExAllocatePoolWithTag(NonPagedPool, len, 'tNsJ');
            if (n->Body) { memcpy(n->Body, p, len); n->BodyLen = (ULONG)len; }
        }
        if (str) JS_FreeCString(ctx, str);
    }
    return n;
}

/* the answer, for __netDone: status, final address, raw headers, the body (an ArrayBuffer), an error or null */
static VOID NetArgs(JSContext *ctx, JSNET *n, JSValue *a)
{
    BOOLEAN ok = NT_SUCCESS(n->St) && n->R.Status;
    a[0] = JS_NewUint32(ctx, ok ? n->R.Status : 0);
    a[1] = JS_NewString(ctx, n->R.FinalUrl[0] ? n->R.FinalUrl : n->Url);
    a[2] = JS_NewString(ctx, n->R.Headers ? n->R.Headers : "");
    a[3] = ok ? JS_NewArrayBufferCopy(ctx, n->R.Body ? n->R.Body : (const uint8_t *)"", n->R.BodyLen) : JS_NULL;
    a[4] = ok ? JS_NULL : JS_NewString(ctx, n->R.Error[0] ? n->R.Error : "network error");
}

static JSValue W_netStart(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    int slot = -1;
    for (int i = 0; i < JS_NETS; i++) if (!J->Nets[i]) { slot = i; break; }
    if (slot < 0) return JS_NewInt32(ctx, 0);
    JSNET *n = NetNew(ctx, argc, argv);
    if (!n) return JS_NewInt32(ctx, 0);
    n->Id = ++J->NextNet;
    n->Refs = 2;                                        /* the page and the thread */
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, NetThread, n, 8, "WebFetch"))) { n->Refs = 1; NetRelease(n); return JS_NewInt32(ctx, 0); }
    J->Nets[slot] = n;
    return JS_NewUint32(ctx, n->Id);
}

static JSValue W_netCancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    uint32_t id = 0;
    if (argc) JS_ToUint32(ctx, &id, argv[0]);
    for (int i = 0; i < JS_NETS; i++)
        if (J->Nets[i] && J->Nets[i]->Id == id) { J->Nets[i]->Cancel = TRUE; NetRelease(J->Nets[i]); J->Nets[i] = NULL; }
    return JS_UNDEFINED;
}

/* XMLHttpRequest with async false: the page waits (the time limit doesn't count the wait) */
static JSValue W_netSync(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    JSNET *n = NetNew(ctx, argc, argv);
    JSValue r = JS_NewArray(ctx);
    if (!n) {
        JS_SetPropertyUint32(ctx, r, 0, JS_NewInt32(ctx, 0));
        JS_SetPropertyUint32(ctx, r, 4, JS_NewString(ctx, "bad address"));
        return r;
    }
    static const UCHAR empty[1];
    n->St = HttpRequestEx(n->Url, n->Method, n->ContentType[0] ? n->ContentType : NULL, n->HasBody ? (n->Body ? (PVOID)n->Body : (PVOID)empty) : NULL,
                          n->BodyLen, n->Extra, &n->R, NULL);
    J->Started = KeQueryTickCount();
    JSValue a[5];
    NetArgs(ctx, n, a);
    for (int i = 0; i < 5; i++) JS_SetPropertyUint32(ctx, r, (uint32_t)i, a[i]);
    n->Refs = 1;
    NetRelease(n);
    return r;
}

/* document.cookie, from and to the cookie jar the page's requests use */
static JSValue W_cookie(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    WEBJS *J = JsOf(ctx);
    HTTP_URL u;
    if (!HttpParseUrl(J->D->Url, &u)) return JS_NewString(ctx, "");
    if (argc && JS_IsString(argv[0])) {
        STRS s = { .Ctx = ctx };
        PCSTR v = Str(&s, argv[0], NULL);
        if (v) HttpCookieSet(u.Host, v);
        StrsFree(&s);
        return JS_UNDEFINED;
    }
    CHAR c[1200];
    HttpCookieGet(u.Host, c, sizeof(c));
    return JS_NewString(ctx, c);
}

/* UTF-8 bytes (an ArrayBuffer) to a string, the fast way */
static JSValue W_utf8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len = 0;
    uint8_t *p = argc && JS_IsArrayBuffer(argv[0]) ? JS_GetArrayBuffer(ctx, &len, argv[0]) : NULL;
    if (!p || !len) return JS_NewString(ctx, "");
    if (len >= 3 && p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF) { p += 3; len -= 3; }      /* a BOM */
    return JS_NewStringLen(ctx, (const char *)p, len);
}

/* finished requests: back to the page's script */
static BOOLEAN NetTick(WEBJS *J)
{
    BOOLEAN ran = FALSE;
    JSContext *ctx = J->Ctx;
    for (int i = 0; i < JS_NETS; i++) {
        JSNET *n = J->Nets[i];
        if (!n || !n->Done) continue;
        J->Nets[i] = NULL;
        Enter(J);
        JSValue g = JS_GetGlobalObject(ctx);
        JSValue f = JS_GetPropertyStr(ctx, g, "__netDone");
        JSValue a[6];
        a[0] = JS_NewUint32(ctx, n->Id);
        NetArgs(ctx, n, a + 1);
        JSValue r = JS_Call(ctx, f, g, 6, a);
        if (JS_IsException(r)) Report(J, "network callback error");
        JS_FreeValue(ctx, r);
        for (int k = 0; k < 6; k++) JS_FreeValue(ctx, a[k]);
        JS_FreeValue(ctx, f);
        JS_FreeValue(ctx, g);
        Leave(J);
        NetRelease(n);
        ran = TRUE;
    }
    return ran;
}

/* ================================================================ the JS side of the DOM */
static const char Bootstrap[] =
"(function(g){'use strict';"
"const E=g.__ElementProto,T=g.__TextProto,d=g.document;"
/* events */
"class Ev{constructor(t,o){this.type=String(t);this.bubbles=!!(o&&o.bubbles);this.cancelable=!o||o.cancelable!==false;this.defaultPrevented=false;"
" this.__stop=false;this.__now=false;this.timeStamp=performance.now();this.isTrusted=false;this.target=null;this.currentTarget=null;}"
" preventDefault(){if(this.cancelable)this.defaultPrevented=true;}stopPropagation(){this.__stop=true;}stopImmediatePropagation(){this.__stop=this.__now=true;}"
" composedPath(){const p=[];for(let n=this.target;n;n=n.parentNode)p.push(n);p.push(d,g);return p;}}"
"g.Event=Ev;"
"g.CustomEvent=class extends Ev{constructor(t,o){super(t,o);this.detail=o&&o.detail!==undefined?o.detail:null;}};"
"g.UIEvent=class extends Ev{};g.MouseEvent=class extends g.UIEvent{constructor(t,o){super(t,o);Object.assign(this,{clientX:0,clientY:0,button:0},o||{});}};"
"g.KeyboardEvent=class extends g.UIEvent{constructor(t,o){super(t,o);Object.assign(this,{key:'',code:''},o||{});}};"
"g.InputEvent=g.FocusEvent=g.PointerEvent=g.UIEvent;"
"const L=o=>{if(!Object.prototype.hasOwnProperty.call(o,'__l'))Object.defineProperty(o,'__l',{value:{},enumerable:false});return o.__l;};"
"function add(t,f,opt){if(typeof f!=='function'&&!(f&&f.handleEvent))return;const l=L(this);const a=(l[t]=l[t]||[]);"
" if(a.some(x=>x.f===f))return;a.push({f,once:!!(opt&&opt.once)});}"
"function rem(t,f){const l=L(this)[t];if(!l)return;const i=l.findIndex(x=>x.f===f);if(i>=0)l.splice(i,1);}"
"function fire(o,e){const l=o.__l&&o.__l[e.type];e.currentTarget=o;"
" if(l){for(const x of l.slice()){if(x.once)rem.call(o,e.type,x.f);try{if(typeof x.f==='function')x.f.call(o,e);else x.f.handleEvent(e);}catch(err){__err(err);}if(e.__now)return;}}"
" let h=o['on'+e.type];"
" if(typeof h!=='function'&&o.getAttribute){const a=o.getAttribute('on'+e.type);if(a){try{h=new Function('event',a);}catch(err){__err(err);}}}"
" if(typeof h==='function'){try{if(h.call(o,e)===false)e.preventDefault();}catch(err){__err(err);}}}"
"function dispatch(e){if(!e.target)e.target=this;const p=[];for(let n=this;n;n=n.parentNode)p.push(n);p.push(d,g);"
" for(const n of p){fire(n,e);if(e.__stop||!e.bubbles)break;}return !e.defaultPrevented;}"
"for(const o of [E,T]){o.addEventListener=add;o.removeEventListener=rem;o.dispatchEvent=dispatch;}"
"g.addEventListener=add;g.removeEventListener=rem;g.dispatchEvent=function(e){if(!e.target)e.target=g;fire(g,e);return !e.defaultPrevented;};"
"d.addEventListener=add;d.removeEventListener=rem;d.dispatchEvent=function(e){if(!e.target)e.target=d;fire(d,e);if(e.bubbles&&!e.__stop)fire(g,e);return !e.defaultPrevented;};"
"g.__fire=(n,t)=>{const e=new Ev(t,{bubbles:t!=='focus'&&t!=='blur'&&t!=='load'});e.isTrusted=true;e.target=n;return n.dispatchEvent(e);};"
"g.__fireDoc=t=>{const e=new Ev(t,{bubbles:true});e.isTrusted=true;d.dispatchEvent(e);};"
"g.__fireWin=t=>{const e=new Ev(t);e.isTrusted=true;e.target=g;fire(g,e);};"
"E.click=function(){g.__fire(this,'click');};E.focus=E.blur=function(){};E.scrollIntoView=E.scrollTo=E.scrollBy=function(){};"
"E.getBoundingClientRect=function(){return {left:0,top:0,right:0,bottom:0,width:0,height:0,x:0,y:0};};E.getClientRects=function(){return [];};"
"E.attachShadow=function(){return this;};E.animate=function(){return {finished:Promise.resolve(),cancel(){},play(){},pause(){}};};"
/* style: a proxy turning camelCase into css-names */
"const css=p=>p==='cssFloat'?'float':p.replace(/[A-Z]/g,c=>'-'+c.toLowerCase());"
"Object.defineProperty(E,'style',{get(){const n=this;return new Proxy({},{"
" get(t,p){if(p==='cssText')return n.getAttribute('style')||'';if(p==='setProperty')return (k,v)=>__setStyle(n,k,String(v));"
"  if(p==='getPropertyValue')return k=>__getStyle(n,k);if(p==='removeProperty')return k=>__setStyle(n,k,'');"
"  return typeof p==='string'?__getStyle(n,css(p)):undefined;},"
" set(t,p,v){if(p==='cssText')n.setAttribute('style',String(v));else if(typeof p==='string')__setStyle(n,css(p),v==null?'':String(v));return true;}});}});"
/* classList and dataset */
"Object.defineProperty(E,'classList',{get(){const n=this;const a=()=>(n.className||'').split(/\\s+/).filter(x=>x);"
" return {add(...c){const s=a();for(const x of c)if(!s.includes(x))s.push(x);n.className=s.join(' ');},"
" remove(...c){n.className=a().filter(x=>!c.includes(x)).join(' ');},contains:x=>a().includes(x),"
" toggle(x,f){const h=a().includes(x);if(f===undefined)f=!h;if(f&&!h)this.add(x);else if(!f&&h)this.remove(x);return f;},"
" replace(o,x){if(!a().includes(o))return false;this.remove(o);this.add(x);return true;},"
" item:i=>a()[i]??null,get length(){return a().length;},toString:()=>n.className,[Symbol.iterator](){return a()[Symbol.iterator]();},forEach(f){a().forEach(f);}};}});"
"Object.defineProperty(E,'dataset',{get(){const n=this;return new Proxy({},{get(t,p){if(typeof p!=='string')return undefined;const v=n.getAttribute('data-'+css(p));return v==null?undefined:v;},"
" set(t,p,v){n.setAttribute('data-'+css(p),v);return true;},deleteProperty(t,p){n.removeAttribute('data-'+css(p));return true;}});}});"
"E.insertAdjacentHTML=function(w,h){const t=d.createElement('div');t.innerHTML=h;for(const k of [...t.childNodes])this.insertAdjacentElement(w,k);};"
"E.insertAdjacentElement=function(w,k){w=String(w).toLowerCase();if(w==='beforeend')this.appendChild(k);else if(w==='afterbegin')this.insertBefore(k,this.firstChild);"
" else if(w==='beforebegin')this.parentNode&&this.parentNode.insertBefore(k,this);else if(w==='afterend')this.parentNode&&this.parentNode.insertBefore(k,this.nextSibling);return k;};"
"E.insertAdjacentText=function(w,t){this.insertAdjacentElement(w,d.createTextNode(t));};"
"const nodes=a=>a.map(x=>typeof x==='string'?d.createTextNode(x):x);"
"E.append=function(...a){for(const x of nodes(a))this.appendChild(x);};"
"E.prepend=function(...a){const f=this.firstChild;for(const x of nodes(a))this.insertBefore(x,f);};"
"E.before=T.before=function(...a){const p=this.parentNode;if(p)for(const x of nodes(a))p.insertBefore(x,this);};"
"E.after=T.after=function(...a){const p=this.parentNode,n=this.nextSibling;if(p)for(const x of nodes(a))p.insertBefore(x,n);};"
"E.replaceWith=T.replaceWith=function(...a){this.after(...a);this.remove();};"
"E.replaceChildren=function(...a){while(this.firstChild)this.firstChild.remove();this.append(...a);};"
"E.toggleAttribute=function(a,f){const h=this.hasAttribute(a);if(f===undefined)f=!h;if(f)this.setAttribute(a,'');else this.removeAttribute(a);return f;};"
"E.getAttributeNames=function(){return [];};"
"E.closest=function(s){for(let n=this;n&&n.matches;n=n.parentNode)if(n.matches(s))return n;return null;};"
"E.hasChildNodes=T.hasChildNodes=function(){return !!this.firstChild;};"
"E.offsetWidth=E.offsetHeight=E.clientWidth=E.clientHeight=E.scrollTop=E.scrollLeft=E.scrollWidth=E.scrollHeight=E.offsetTop=E.offsetLeft=0;"
"E.ELEMENT_NODE=T.ELEMENT_NODE=1;E.TEXT_NODE=T.TEXT_NODE=3;"
"Object.defineProperty(E,'isConnected',{get(){for(let n=this;n;n=n.parentNode)if(n===d.documentElement)return true;return false;}});"
"Object.defineProperty(E,'ownerDocument',{get(){return d;}});Object.defineProperty(T,'ownerDocument',{get(){return d;}});"
"Object.defineProperty(E,'localName',{get(){return this.tagName.toLowerCase();}});"
/* window things */
"g.window=g.self=g.top=g.parent=g.frames=g;"
"const U=()=>__url();"
"g.location={get href(){return U();},set href(u){__navigate(u);},assign:u=>__navigate(u),replace:u=>__navigate(u),reload:()=>__navigate(U()),"
" toString:()=>U(),get origin(){return new URL(U()).origin;},get host(){return new URL(U()).host;},get hostname(){return new URL(U()).hostname;},"
" get protocol(){return new URL(U()).protocol;},get port(){return new URL(U()).port;},get pathname(){return new URL(U()).pathname;},"
" get search(){return new URL(U()).search;},get hash(){return new URL(U()).hash;},set hash(h){}};"
"Object.defineProperty(d,'location',{get(){return g.location;},set(u){__navigate(u);}});"
"g.history={length:1,state:null,pushState(s){this.state=s;},replaceState(s){this.state=s;},back(){},forward(){},go(){}};"
"g.navigator={userAgent:'Mozilla/5.0 (Apex99; Apex Thundershock 3.1) QuickJS',appName:'Apex Thundershock',appVersion:'3.1',platform:'Apex99',vendor:'Apex99',"
" language:'en-US',languages:['en-US'],cookieEnabled:false,onLine:true,hardwareConcurrency:1,maxTouchPoints:0,webdriver:false,"
" clipboard:{writeText:()=>Promise.resolve(),readText:()=>Promise.resolve('')},sendBeacon:()=>true,serviceWorker:undefined};"
"g.screen={width:1024,height:768,availWidth:1024,availHeight:728,colorDepth:32,pixelDepth:32};"
"g.innerWidth=1000;g.innerHeight=650;g.outerWidth=1024;g.outerHeight=768;g.devicePixelRatio=1;g.scrollX=g.scrollY=g.pageXOffset=g.pageYOffset=0;"
"g.scrollTo=g.scroll=g.scrollBy=()=>{};g.focus=g.blur=()=>{};g.open=u=>{if(u)__popup(u);return null;};g.close=()=>{};g.print=()=>{};"
"g.confirm=m=>{alert(m);return true;};g.prompt=(m,v)=>v===undefined?null:v;"
"const lg=(...a)=>__log(...a.map(x=>{try{return typeof x==='object'&&x!==null&&!(x instanceof Error)?JSON.stringify(x):String(x);}catch(e){return String(x);}}));"
"g.console={log:lg,info:lg,warn:lg,error:lg,debug:lg,trace:lg,dir:lg,table:lg,assert:(c,...a)=>{if(!c)lg('Assertion failed:',...a);},"
" group(){},groupCollapsed(){},groupEnd(){},time(){},timeEnd(){},timeLog(){},count(){},countReset(){}};"
"g.performance={now:()=>__now(),timeOrigin:Date.now(),mark(){},measure(){},getEntriesByType:()=>[],getEntriesByName:()=>[]};"
"g.requestAnimationFrame=f=>setTimeout(()=>f(performance.now()),16);g.cancelAnimationFrame=clearTimeout;"
"g.requestIdleCallback=f=>setTimeout(()=>f({didTimeout:false,timeRemaining:()=>10}),1);g.cancelIdleCallback=clearTimeout;"
"g.queueMicrotask=f=>{Promise.resolve().then(f);};"
"g.getComputedStyle=n=>n.style;g.matchMedia=q=>({matches:/prefers-color-scheme:\\s*light|min-width:\\s*[0-9]{1,3}px|screen|all/.test(q)&&!/max-width:\\s*[0-6][0-9]{2}px/.test(q),"
" media:q,onchange:null,addListener(){},removeListener(){},addEventListener(){},removeEventListener(){}});"
"const stg=()=>{let st=new Map();return {getItem:k=>st.has(String(k))?st.get(String(k)):null,setItem:(k,v)=>{st.set(String(k),String(v));},"
" removeItem:k=>{st.delete(String(k));},clear:()=>{st=new Map();},key:i=>[...st.keys()][i]??null,get length(){return st.size;}};};"
"g.localStorage=stg();g.sessionStorage=stg();"
"d.cookie='';d.readyState='loading';d.referrer='';d.characterSet=d.charset='UTF-8';d.contentType='text/html';d.compatMode='CSS1Compat';"
"d.visibilityState='visible';d.hidden=false;d.defaultView=g;d.nodeType=9;d.ownerDocument=null;"
"d.createDocumentFragment=()=>d.createElement('div');d.createComment=()=>d.createTextNode('');"
"d.createElementNS=(ns,n)=>d.createElement(n);d.createEvent=()=>new Ev('');"
"d.hasFocus=()=>true;d.activeElement=null;d.scrollingElement=null;d.fonts={ready:Promise.resolve(),load:()=>Promise.resolve([]),check:()=>true};"
"Object.defineProperty(d,'currentScript',{get(){return g.__current||null;}});"
"Object.defineProperty(d,'forms',{get(){return d.getElementsByTagName('form');}});"
"Object.defineProperty(d,'images',{get(){return d.getElementsByTagName('img');}});"
"Object.defineProperty(d,'links',{get(){return d.querySelectorAll('a[href]');}});"
/* constructors, so instanceof works */
"g.Node=function Node(){};g.Node.prototype=E;Object.assign(g.Node,{ELEMENT_NODE:1,TEXT_NODE:3,COMMENT_NODE:8,DOCUMENT_NODE:9,DOCUMENT_FRAGMENT_NODE:11});"
"for(const k of ['Element','HTMLElement','HTMLDivElement','HTMLSpanElement','HTMLAnchorElement','HTMLImageElement','HTMLInputElement',"
" 'HTMLButtonElement','HTMLFormElement','HTMLScriptElement','HTMLTemplateElement','HTMLCanvasElement','HTMLVideoElement','SVGElement'])"
" g[k]=function(){throw new TypeError('Illegal constructor');},g[k].prototype=E;"
"g.Text=function(){};g.Text.prototype=T;g.Document=function(){};g.HTMLDocument=g.Document;"
"g.DocumentFragment=function(){};g.NodeList=g.HTMLCollection=Array;"
/* observers and other things modern pages look for */
"class Obs{constructor(cb){this.cb=cb;}observe(){}unobserve(){}disconnect(){}takeRecords(){return [];}}"
"g.MutationObserver=g.ResizeObserver=g.PerformanceObserver=class extends Obs{};"
"g.IntersectionObserver=class extends Obs{observe(n){const cb=this.cb;setTimeout(()=>cb([{target:n,isIntersecting:true,intersectionRatio:1,"
" boundingClientRect:n.getBoundingClientRect(),intersectionRect:n.getBoundingClientRect(),rootBounds:null,time:performance.now()}],this),0);}};"
"g.customElements={define(){},get(){return undefined;},whenDefined:()=>Promise.resolve()};"
"g.CSS={supports:()=>false,escape:s=>String(s).replace(/[^a-zA-Z0-9_-]/g,c=>'\\\\'+c)};"
"g.Image=function(w,h){const i=d.createElement('img');if(w)i.width=w;if(h)i.height=h;return i;};"
"g.BroadcastChannel=class{postMessage(){}close(){}addEventListener(){}};g.Worker=class{constructor(){throw new Error('Workers are not available');}};"
"g.crypto={getRandomValues(a){for(let i=0;i<a.length;i++)a[i]=Math.floor(Math.random()*256);return a;},"
" randomUUID(){return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g,c=>{const r=Math.random()*16|0;return (c==='x'?r:(r&3|8)).toString(16);});}};"
/* URL and URLSearchParams */
"class USP{constructor(i){this._p=[];if(i==null)return;if(typeof i==='object'){for(const [k,v] of (Symbol.iterator in i?i:Object.entries(i)))this.append(k,v);return;}"
" i=String(i);if(i[0]==='?')i=i.slice(1);for(const s of i.split('&')){if(!s)continue;const j=s.indexOf('='),de=x=>decodeURIComponent(x.replace(/\\+/g,' '));"
" this._p.push(j<0?[de(s),'']:[de(s.slice(0,j)),de(s.slice(j+1))]);}}"
" append(k,v){this._p.push([String(k),String(v)]);}delete(k){this._p=this._p.filter(x=>x[0]!==k);}get(k){const x=this._p.find(x=>x[0]===k);return x?x[1]:null;}"
" getAll(k){return this._p.filter(x=>x[0]===k).map(x=>x[1]);}has(k){return this._p.some(x=>x[0]===k);}set(k,v){this.delete(k);this.append(k,v);}"
" sort(){this._p.sort((a,b)=>a[0]<b[0]?-1:a[0]>b[0]?1:0);}forEach(f,t){for(const [k,v] of this._p)f.call(t,v,k,this);}"
" keys(){return this._p.map(x=>x[0])[Symbol.iterator]();}values(){return this._p.map(x=>x[1])[Symbol.iterator]();}entries(){return this._p.map(x=>[...x])[Symbol.iterator]();}"
" [Symbol.iterator](){return this.entries();}get size(){return this._p.length;}"
" toString(){const e=x=>encodeURIComponent(x).replace(/%20/g,'+');return this._p.map(x=>e(x[0])+'='+e(x[1])).join('&');}}"
"g.URLSearchParams=USP;"
"class Url{constructor(u,b){u=String(u).trim();if(b!==undefined&&!/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(u)){const h=u.indexOf('#'),f=h<0?'':u.slice(h);"
" u=__resolve(String(b instanceof Url?b.href:b),h<0?u:u.slice(0,h)).replace(/#.*$/,'')+f;}"
" const m=/^([a-zA-Z][a-zA-Z0-9+.-]*:)(?:\\/\\/(?:([^:@\\/]*)(?::([^@\\/]*))?@)?([^:\\/?#]*)(?::(\\d+))?)?([^?#]*)(\\?[^#]*)?(#.*)?$/.exec(u);"
" if(!m)throw new TypeError('Invalid URL: '+u);"
" this.protocol=m[1].toLowerCase();this.username=m[2]||'';this.password=m[3]||'';this.hostname=(m[4]||'').toLowerCase();this.port=m[5]||'';"
" this.pathname=m[6]||(m[4]!==undefined?'/':'');this.hash=m[8]&&m[8].length>1?m[8]:'';this.searchParams=new USP(m[7]||'');}"
" get search(){const s=this.searchParams.toString();return s?'?'+s:'';}set search(s){this.searchParams=new USP(s);}"
" get host(){return this.hostname+(this.port?':'+this.port:'');}get origin(){return this.protocol+'//'+this.host;}"
" get href(){return this.protocol+(this.hostname||this.protocol==='file:'?'//':'')+(this.username?this.username+(this.password?':'+this.password:'')+'@':'')"
"  +this.host+this.pathname+this.search+this.hash;}"
" set href(u){Object.assign(this,new Url(u));}toString(){return this.href;}toJSON(){return this.href;}"
" static canParse(u,b){try{new Url(u,b);return true;}catch(e){return false;}}static createObjectURL(){return 'blob:';}static revokeObjectURL(){}}"
"g.URL=Url;"
/* TextEncoder and TextDecoder (UTF-8) */
"g.TextEncoder=class{get encoding(){return 'utf-8';}encode(s){s=unescape(encodeURIComponent(String(s??'')));const a=new Uint8Array(s.length);for(let i=0;i<s.length;i++)a[i]=s.charCodeAt(i);return a;}};"
"g.TextDecoder=class{get encoding(){return 'utf-8';}decode(a){if(!a)return '';const b=a instanceof ArrayBuffer?new Uint8Array(a):new Uint8Array(a.buffer||a);let s='';"
" for(let i=0;i<b.length;i++)s+=String.fromCharCode(b[i]);try{return decodeURIComponent(escape(s));}catch(e){return s;}}};"
"g.atob=s=>{const c='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';s=String(s).replace(/[\\s=]/g,'');let o='',b=0,n=0;"
" for(const ch of s){const v=c.indexOf(ch);if(v<0)throw new Error('bad base64');b=b<<6|v;n+=6;if(n>=8){n-=8;o+=String.fromCharCode(b>>n&255);}}return o;};"
"g.btoa=s=>{const c='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';s=String(s);let o='';"
" for(let i=0;i<s.length;i+=3){const a=s.charCodeAt(i),b=s.charCodeAt(i+1),e=s.charCodeAt(i+2);if(a>255||b>255||e>255)throw new Error('not Latin-1');"
"  o+=c[a>>2]+c[(a&3)<<4|(isNaN(b)?0:b>>4)]+(isNaN(b)?'=':c[(b&15)<<2|(isNaN(e)?0:e>>6)])+(isNaN(e)?'=':c[e&63]);}return o;};"
"g.structuredClone=v=>v===undefined?v:JSON.parse(JSON.stringify(v));"
"})(globalThis);";

/* ================================================================ setting it up */
static const JSCFunctionListEntry ElementFuncs[] = {
    JS_CFUNC_DEF("getAttribute", 1, E_getAttribute),
    JS_CFUNC_DEF("setAttribute", 2, E_setAttribute),
    JS_CFUNC_DEF("removeAttribute", 1, E_removeAttribute),
    JS_CFUNC_DEF("hasAttribute", 1, E_hasAttribute),
    JS_CFUNC_DEF("appendChild", 1, E_appendChild),
    JS_CFUNC_DEF("insertBefore", 2, E_insertBefore),
    JS_CFUNC_DEF("removeChild", 1, E_removeChild),
    JS_CFUNC_DEF("replaceChild", 2, E_replaceChild),
    JS_CFUNC_DEF("remove", 0, E_remove),
    JS_CFUNC_DEF("cloneNode", 1, E_cloneNode),
    JS_CFUNC_DEF("contains", 1, E_contains),
    JS_CFUNC_MAGIC_DEF("getElementsByTagName", 1, E_find, FIND_TAG * 2),
    JS_CFUNC_MAGIC_DEF("getElementsByClassName", 1, E_find, FIND_CLASS * 2),
    JS_CFUNC_MAGIC_DEF("querySelector", 1, E_find, FIND_SELECTOR * 2 + 1),
    JS_CFUNC_MAGIC_DEF("querySelectorAll", 1, E_find, FIND_SELECTOR * 2),
    JS_CFUNC_DEF("matches", 1, E_matches),
    JS_CGETSET_DEF("tagName", G_tagName, NULL),
    JS_CGETSET_DEF("nodeName", G_tagName, NULL),
    JS_CGETSET_DEF("nodeType", G_nodeType, NULL),
    JS_CGETSET_MAGIC_DEF("parentNode", G_rel, NULL, R_PARENT),
    JS_CGETSET_MAGIC_DEF("parentElement", G_rel, NULL, R_PARENT),
    JS_CGETSET_MAGIC_DEF("firstChild", G_rel, NULL, R_FIRST),
    JS_CGETSET_MAGIC_DEF("lastChild", G_rel, NULL, R_LAST),
    JS_CGETSET_MAGIC_DEF("nextSibling", G_rel, NULL, R_NEXT),
    JS_CGETSET_MAGIC_DEF("previousSibling", G_rel, NULL, R_PREV),
    JS_CGETSET_MAGIC_DEF("firstElementChild", G_rel, NULL, R_FIRSTEL),
    JS_CGETSET_MAGIC_DEF("lastElementChild", G_rel, NULL, R_LASTEL),
    JS_CGETSET_MAGIC_DEF("nextElementSibling", G_rel, NULL, R_NEXTEL),
    JS_CGETSET_MAGIC_DEF("previousElementSibling", G_rel, NULL, R_PREVEL),
    JS_CGETSET_MAGIC_DEF("children", G_kids, NULL, 0),
    JS_CGETSET_MAGIC_DEF("childNodes", G_kids, NULL, 1),
    JS_CGETSET_MAGIC_DEF("innerHTML", G_html, S_innerHTML, 0),
    JS_CGETSET_MAGIC_DEF("outerHTML", G_html, NULL, 1),
    JS_CGETSET_DEF("textContent", G_text, S_text),
    JS_CGETSET_DEF("innerText", G_text, S_text),
    JS_CGETSET_DEF("value", G_value, S_value),
    JS_CGETSET_DEF("checked", G_checked, S_checked),
};
static const JSCFunctionListEntry ReflectFuncs[] = {
    JS_CGETSET_MAGIC_DEF("id", G_reflect, S_reflect, 0),
    JS_CGETSET_MAGIC_DEF("className", G_reflect, S_reflect, 1),
    JS_CGETSET_MAGIC_DEF("href", G_reflect, S_reflect, 2),
    JS_CGETSET_MAGIC_DEF("src", G_reflect, S_reflect, 3),
    JS_CGETSET_MAGIC_DEF("title", G_reflect, S_reflect, 4),
    JS_CGETSET_MAGIC_DEF("name", G_reflect, S_reflect, 5),
    JS_CGETSET_MAGIC_DEF("type", G_reflect, S_reflect, 6),
    JS_CGETSET_MAGIC_DEF("alt", G_reflect, S_reflect, 7),
    JS_CGETSET_MAGIC_DEF("placeholder", G_reflect, S_reflect, 8),
    JS_CGETSET_MAGIC_DEF("action", G_reflect, S_reflect, 9),
    JS_CGETSET_MAGIC_DEF("method", G_reflect, S_reflect, 10),
    JS_CGETSET_MAGIC_DEF("target", G_reflect, S_reflect, 11),
    JS_CGETSET_MAGIC_DEF("rel", G_reflect, S_reflect, 12),
    JS_CGETSET_MAGIC_DEF("lang", G_reflect, S_reflect, 13),
    JS_CGETSET_MAGIC_DEF("htmlFor", G_reflect, S_reflect, 14),
    JS_CGETSET_MAGIC_DEF("width", G_reflect, S_reflect, 15),
    JS_CGETSET_MAGIC_DEF("height", G_reflect, S_reflect, 16),
    JS_CGETSET_MAGIC_DEF("disabled", G_reflect, S_reflect, 17),
    JS_CGETSET_MAGIC_DEF("hidden", G_reflect, S_reflect, 18),
    JS_CGETSET_MAGIC_DEF("selected", G_reflect, S_reflect, 19),
    JS_CGETSET_MAGIC_DEF("readOnly", G_reflect, S_reflect, 20),
    JS_CGETSET_MAGIC_DEF("required", G_reflect, S_reflect, 21),
    JS_CGETSET_MAGIC_DEF("multiple", G_reflect, S_reflect, 22),
    JS_CGETSET_MAGIC_DEF("role", G_reflect, S_reflect, 23),
    JS_CGETSET_MAGIC_DEF("dir", G_reflect, S_reflect, 24),
    JS_CGETSET_MAGIC_DEF("tabIndex", G_reflect, S_reflect, 25),
};
static const JSCFunctionListEntry TextFuncs[] = {
    JS_CGETSET_DEF("nodeType", G_nodeType, NULL),
    JS_CGETSET_DEF("nodeName", G_tagName, NULL),
    JS_CGETSET_MAGIC_DEF("parentNode", G_rel, NULL, R_PARENT),
    JS_CGETSET_MAGIC_DEF("parentElement", G_rel, NULL, R_PARENT),
    JS_CGETSET_MAGIC_DEF("nextSibling", G_rel, NULL, R_NEXT),
    JS_CGETSET_MAGIC_DEF("previousSibling", G_rel, NULL, R_PREV),
    JS_CGETSET_MAGIC_DEF("nextElementSibling", G_rel, NULL, R_NEXTEL),
    JS_CGETSET_MAGIC_DEF("previousElementSibling", G_rel, NULL, R_PREVEL),
    JS_CGETSET_DEF("textContent", G_text, S_text),
    JS_CGETSET_DEF("nodeValue", G_text, S_text),
    JS_CGETSET_DEF("data", G_text, S_text),
    JS_CFUNC_DEF("remove", 0, E_remove),
    JS_CFUNC_DEF("cloneNode", 1, E_cloneNode),
};
static const JSCFunctionListEntry DocFuncs[] = {
    JS_CFUNC_DEF("getElementById", 1, D_getElementById),
    JS_CFUNC_MAGIC_DEF("getElementsByTagName", 1, D_find, FIND_TAG * 2),
    JS_CFUNC_MAGIC_DEF("getElementsByClassName", 1, D_find, FIND_CLASS * 2),
    JS_CFUNC_MAGIC_DEF("getElementsByName", 1, D_find, FIND_NAME * 2),
    JS_CFUNC_MAGIC_DEF("querySelector", 1, D_find, FIND_SELECTOR * 2 + 1),
    JS_CFUNC_MAGIC_DEF("querySelectorAll", 1, D_find, FIND_SELECTOR * 2),
    JS_CFUNC_DEF("createElement", 1, D_createElement),
    JS_CFUNC_DEF("createTextNode", 1, D_createTextNode),
    JS_CGETSET_MAGIC_DEF("documentElement", D_root, NULL, 0),
    JS_CGETSET_MAGIC_DEF("head", D_root, NULL, 1),
    JS_CGETSET_MAGIC_DEF("body", D_root, NULL, 2),
    JS_CGETSET_DEF("title", D_getTitle, D_setTitle),
    JS_CGETSET_DEF("URL", D_getUrl, NULL),
    JS_CGETSET_DEF("documentURI", D_getUrl, NULL),
    JS_CGETSET_DEF("baseURI", D_getUrl, NULL),
    JS_CFUNC_MAGIC_DEF("write", 1, D_write, 0),
    JS_CFUNC_MAGIC_DEF("writeln", 1, D_write, 1),
};
static JSValue W_resolve(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    STRS s = { .Ctx = ctx };
    CHAR u[HTTP_URL_MAX];
    HttpResolveUrl(Str(&s, ARG(0), NULL), Str(&s, ARG(1), NULL), u, sizeof(u));
    StrsFree(&s);
    return JS_NewString(ctx, u);
}
static const JSCFunctionListEntry GlobalFuncs[] = {
    JS_CFUNC_DEF("alert", 1, W_alert),
    JS_CFUNC_DEF("__log", 1, W_log),
    JS_CFUNC_DEF("__err", 1, W_err),
    JS_CFUNC_DEF("__navigate", 1, W_navigate),
    JS_CFUNC_DEF("__popup", 1, W_popup),
    JS_CFUNC_DEF("__url", 0, W_url),
    JS_CFUNC_DEF("__resolve", 2, W_resolve),
    JS_CFUNC_DEF("__now", 0, W_now),
    JS_CFUNC_DEF("__getStyle", 2, N_getStyle),
    JS_CFUNC_DEF("__setStyle", 3, N_setStyle),
    JS_CFUNC_MAGIC_DEF("setTimeout", 2, W_setTimer, 0),
    JS_CFUNC_MAGIC_DEF("setInterval", 2, W_setTimer, 1),
    JS_CFUNC_DEF("clearTimeout", 1, W_clearTimer),
    JS_CFUNC_DEF("clearInterval", 1, W_clearTimer),
    JS_CFUNC_DEF("__netStart", 5, W_netStart),
    JS_CFUNC_DEF("__netCancel", 1, W_netCancel),
    JS_CFUNC_DEF("__netSync", 5, W_netSync),
    JS_CFUNC_DEF("__utf8", 1, W_utf8),
    JS_CFUNC_DEF("__cookie", 1, W_cookie),
};

static VOID SetupGlobals(WEBJS *J)
{
    JSContext *ctx = J->Ctx;
    JSValue g = JS_GetGlobalObject(ctx);
    J->ElementProto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, J->ElementProto, ElementFuncs, ARRAYSIZE(ElementFuncs));
    JS_SetPropertyFunctionList(ctx, J->ElementProto, ReflectFuncs, ARRAYSIZE(ReflectFuncs));
    J->TextProto = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, J->TextProto, TextFuncs, ARRAYSIZE(TextFuncs));
    JS_SetPropertyStr(ctx, g, "__ElementProto", JS_DupValue(ctx, J->ElementProto));
    JS_SetPropertyStr(ctx, g, "__TextProto", JS_DupValue(ctx, J->TextProto));
    JSValue d = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, d, DocFuncs, ARRAYSIZE(DocFuncs));
    JS_SetPropertyStr(ctx, g, "document", d);
    JS_SetPropertyFunctionList(ctx, g, GlobalFuncs, ARRAYSIZE(GlobalFuncs));
    JS_FreeValue(ctx, g);
    JSValue r = JS_Eval(ctx, Bootstrap, sizeof(Bootstrap) - 1, "<apex>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) { JSValue e = JS_GetException(ctx); ReportValue(J, e, "script setup failed"); JS_FreeValue(ctx, e); }
    JS_FreeValue(ctx, r);
    r = JS_Eval(ctx, NetBootstrap, sizeof(NetBootstrap) - 1, "<apex-net>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) { JSValue e = JS_GetException(ctx); ReportValue(J, e, "network setup failed"); JS_FreeValue(ctx, e); }
    JS_FreeValue(ctx, r);
}

/* ================================================================ running things */
static int Interrupt(JSRuntime *rt, void *opaque)
{
    UNREFERENCED_PARAMETER(rt);
    WEBJS *J = opaque;
    if (J->Running && KeQueryTickCount() - J->Started > JS_TIMEOUT_MS) {
        if (!J->TimedOut) DbgPrint("Web: a script ran too long and was stopped\n");
        J->TimedOut = TRUE;
        return 1;
    }
    return 0;
}

static VOID Enter(WEBJS *J)
{
    J->Started = KeQueryTickCount();
    J->Running = TRUE;
    J->TimedOut = FALSE;
    JS_UpdateStackTop(J->Rt);                   /* the loader's thread, then the desktop's */
}

/* promise reactions and async functions: run what's queued */
static VOID Jobs(WEBJS *J)
{
    JSContext *c;
    for (int i = 0; i < 10000; i++) {
        int r = JS_ExecutePendingJob(J->Rt, &c);
        if (r <= 0) {
            if (r < 0) { JSValue e = JS_GetException(c); ReportValue(J, e, "promise job error"); JS_FreeValue(c, e); continue; }
            break;
        }
    }
}

static VOID Leave(WEBJS *J) { Jobs(J); J->Running = FALSE; }

static VOID Report(WEBJS *J, PCSTR What)
{
    JSValue e = JS_GetException(J->Ctx);
    ReportValue(J, e, What);
    JS_FreeValue(J->Ctx, e);
}

/* Code must have a NUL after Len bytes */
static VOID RunCode(WEBJS *J, PCSTR Code, ULONG Len, PCSTR Name, BOOLEAN Module)
{
    JSContext *ctx = J->Ctx;
    Enter(J);
    int flags = Module ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
    JSValue r = JS_Eval(ctx, Code, Len, Name, flags);
    if (JS_IsException(r)) Report(J, "script error");
    else if (Module && JS_IsObject(r)) {
        /* a module evaluates to a promise: its errors come out once the jobs run */
        Jobs(J);
        if (JS_PromiseState(ctx, r) == JS_PROMISE_REJECTED) {
            JSValue e = JS_PromiseResult(ctx, r);
            ReportValue(J, e, "module error");
            JS_FreeValue(ctx, e);
        }
    }
    JS_FreeValue(ctx, r);
    Leave(J);
}

/* import ... from 'x': resolved against the importing module, fetched like a <script src> */
static char *ModNormalize(JSContext *ctx, const char *Base, const char *Name, void *Opaque)
{
    UNREFERENCED_PARAMETER(Opaque);
    CHAR u[HTTP_URL_MAX];
    HttpResolveUrl(Base && *Base && strncmp(Base, "inline", 6) ? Base : JsOf(ctx)->D->Url, Name, u, sizeof(u));
    size_t n = strlen(u);
    char *o = js_malloc(ctx, n + 1);
    if (o) memcpy(o, u, n + 1);
    return o;
}
static JSModuleDef *ModLoad(JSContext *ctx, const char *Name, void *Opaque)
{
    WEBJS *J = Opaque;
    ULONG len = 0;
    PCHAR code = J->Fetch ? J->Fetch(J->FetchCtx, Name, &len) : NULL;
    if (!code) { JS_ThrowReferenceError(ctx, "couldn't load module %s", Name); return NULL; }
    JSValue f = JS_Eval(ctx, code, len, Name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    ApexJsFree(code);
    if (JS_IsException(f)) return NULL;
    JSModuleDef *m = JS_VALUE_GET_PTR(f);
    JS_FreeValue(ctx, f);
    return m;
}

static VOID NodeFinalizer(JSRuntime *rt, JSValue v) { UNREFERENCED_PARAMETER(rt); UNREFERENCED_PARAMETER(v); }

static WEBJS *JsNew(WDOC *D)
{
    WEBJS *J = ExAllocatePoolZero(NonPagedPool, sizeof(WEBJS), 'sJbW');
    if (!J) return NULL;
    J->D = D;
    J->Born = KeQueryTickCount();
    J->Rt = JS_NewRuntime();
    if (!J->Rt) { ExFreePool(J); return NULL; }
    JS_SetMemoryLimit(J->Rt, 96u << 20);
    JS_SetMaxStackSize(J->Rt, 160 * 1024);
    JS_SetGCThreshold(J->Rt, 4u << 20);
    if (!NodeClass) JS_NewClassID(&NodeClass);
    JSClassDef cd = { .class_name = "Node", .finalizer = NodeFinalizer };
    JS_NewClass(J->Rt, NodeClass, &cd);
    J->Ctx = JS_NewContext(J->Rt);
    if (!J->Ctx) { JS_FreeRuntime(J->Rt); ExFreePool(J); return NULL; }
    JS_SetContextOpaque(J->Ctx, J);
    JS_SetInterruptHandler(J->Rt, Interrupt, J);
    JS_SetModuleLoaderFunc(J->Rt, ModNormalize, ModLoad, J);
    for (int i = 0; i < JS_TIMERS; i++) J->Timers[i].Fn = J->Timers[i].Args = JS_UNDEFINED;
    Enter(J);
    SetupGlobals(J);
    Leave(J);
    D->Js = J;
    return J;
}

static BOOLEAN IsJsType(PCSTR t)
{
    if (!t || !*t) return TRUE;
    return !_stricmp(t, "text/javascript") || !_stricmp(t, "application/javascript") || !_stricmp(t, "module") ||
           !_stricmp(t, "text/ecmascript") || !_stricmp(t, "application/x-javascript") || !_stricmp(t, "application/ecmascript");
}

/* every <script> in document order (scripts may add more as they go), on the loader's thread */
VOID WebJsRunScripts(WDOC *D, PCHAR (*Fetch)(PVOID Ctx, PCSTR Url, PULONG Len), PVOID FetchCtx)
{
    NLIST l = { 0 };
    Find(D->Root, FIND_TAG, "script", &l, FALSE);
    if (!l.N) { if (l.L) ApexJsFree(l.L); return; }
    WEBJS *J = D->Js ? D->Js : JsNew(D);
    if (!J) { ApexJsFree(l.L); return; }
    J->Fetch = Fetch;
    J->FetchCtx = FetchCtx;
    ULONGLONG t0 = KeQueryTickCount();
    ULONG ran = 0;
    for (ULONG i = 0; i < l.N && i < 200; i++) {
        WNODE *s = l.L[i];
        PCSTR type = WebAttr(s, "type");
        if (!IsJsType(type)) continue;
        if (WebAttr(s, "nomodule")) continue;                 /* modern browsers skip these: so do we */
        BOOLEAN module = type && !_stricmp(type, "module");
        PCSTR src = WebAttr(s, "src");
        PCHAR code = NULL;
        ULONG len = 0;
        CHAR name[HTTP_URL_MAX];
        if (src && *src) {
            HttpResolveUrl(D->Url, src, name, sizeof(name));
            code = Fetch ? Fetch(FetchCtx, name, &len) : NULL;
            if (!code) { DbgPrint("Web: script %s couldn't be loaded\n", name); continue; }
        } else {
            SBUF b = { 0 };
            if (s->Value) Put(&b, s->Value, s->ValueLen); else TextOf(&b, s);
            code = b.B;
            len = b.N;
            strcpy(name, module ? "inline module" : "inline script");
            if (!code) continue;
        }
        J->WriteLen = 0;
        {
            JSValue g = JS_GetGlobalObject(J->Ctx);
            JS_SetPropertyStr(J->Ctx, g, "__current", Wrap(J->Ctx, s));
            JS_FreeValue(J->Ctx, g);
        }
        RunCode(J, code, len, name, module);
        ApexJsFree(code);
        ran++;
        /* document.write: what it wrote goes in after the script */
        if (J->WriteLen && s->Parent) {
            ParseInto(D, s->Parent, s->Next, J->Write, J->WriteLen);
            NLIST more = { 0 };
            Find(D->Root, FIND_TAG, "script", &more, FALSE);
            if (more.N > l.N) { ApexJsFree(l.L); l = more; } else if (more.L) ApexJsFree(more.L);
            J->WriteLen = 0;
        }
    }
    if (l.L) ApexJsFree(l.L);
    static const char done[] =
        "globalThis.__current=null;document.readyState='interactive';__fireDoc('readystatechange');__fireDoc('DOMContentLoaded');"
        "document.readyState='complete';__fireDoc('readystatechange');__fireWin('load');"
        "if(document.body&&document.body.getAttribute('onload'))try{new Function(document.body.getAttribute('onload'))();}catch(e){__err(e);}";
    Enter(J);
    JSValue r = JS_Eval(J->Ctx, done, sizeof(done) - 1, "<load>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) Report(J, "load handler error");
    JS_FreeValue(J->Ctx, r);
    Leave(J);
    J->Fetch = NULL;                                       /* the loader's thread is going */
    J->Dirty = FALSE;
    DbgPrint("Web: %u scripts ran in %u ms (%u errors)\n", ran, (ULONG)(KeQueryTickCount() - t0), J->Errors);
}

/* an event on an element (the browser's own clicks, typing and submits); FALSE: the page cancelled it */
BOOLEAN WebJsEvent(WDOC *D, WNODE *Target, PCSTR Type)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J || !Target) return TRUE;
    JSContext *ctx = J->Ctx;
    Enter(J);
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue f = JS_GetPropertyStr(ctx, g, "__fire");
    JSValue args[2] = { Wrap(ctx, Target), JS_NewString(ctx, Type) };
    JSValue r = JS_Call(ctx, f, g, 2, args);
    BOOLEAN go = TRUE;
    if (JS_IsException(r)) Report(J, "event handler error");
    else go = (BOOLEAN)JS_ToBool(ctx, r);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, f);
    JS_FreeValue(ctx, g);
    Leave(J);
    return go;
}

/* timers that are due; TRUE when something ran */
BOOLEAN WebJsTick(WDOC *D)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J) return FALSE;
    JSContext *ctx = J->Ctx;
    ULONGLONG now = KeQueryTickCount();
    BOOLEAN ran = NetTick(J);
    for (int i = 0; i < JS_TIMERS; i++) {
        JSTIMER *t = &J->Timers[i];
        if (!t->Id || now < t->Due) continue;
        if (t->Interval) t->Due = now + t->Interval;
        JSValue fn = JS_DupValue(ctx, t->Fn), args = JS_DupValue(ctx, t->Args);
        if (!t->Interval) TimerFree(J, t); else t->Running = TRUE;
        Enter(J);
        if (JS_IsFunction(ctx, fn)) {
            int64_t n = 0;
            JSValue lv = JS_GetPropertyStr(ctx, args, "length");
            JS_ToInt64(ctx, &n, lv);
            JS_FreeValue(ctx, lv);
            JSValue av[8];
            int na = (int)MIN(n, 8);
            for (int k = 0; k < na; k++) av[k] = JS_GetPropertyUint32(ctx, args, (uint32_t)k);
            JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, na, av);
            for (int k = 0; k < na; k++) JS_FreeValue(ctx, av[k]);
            if (JS_IsException(r)) Report(J, "timer error");
            JS_FreeValue(ctx, r);
        } else if (JS_IsString(fn)) {
            size_t n;
            const char *code = JS_ToCStringLen(ctx, &n, fn);
            if (code) {
                JSValue r = JS_Eval(ctx, code, n, "timer", JS_EVAL_TYPE_GLOBAL);
                if (JS_IsException(r)) Report(J, "timer error");
                JS_FreeValue(ctx, r);
                JS_FreeCString(ctx, code);
            }
        }
        Leave(J);
        JS_FreeValue(ctx, fn);
        JS_FreeValue(ctx, args);
        if (t->Running) { t->Running = FALSE; if (t->Cancelled) { t->Cancelled = FALSE; TimerFree(J, t); } }
        ran = TRUE;
    }
    return ran;
}

BOOLEAN WebJsTakeDirty(WDOC *D)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J || !J->Dirty) return FALSE;
    J->Dirty = FALSE;
    return TRUE;
}

BOOLEAN WebJsTakeNavigation(WDOC *D, PCHAR Url, ULONG Size)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J || !J->Navigate[0]) return FALSE;
    strncpy(Url, J->Navigate, Size - 1);
    Url[Size - 1] = 0;
    J->Navigate[0] = 0;
    return TRUE;
}

BOOLEAN WebJsTakePopup(WDOC *D, PCHAR Url, ULONG Size)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J || !J->Popup[0]) return FALSE;
    strncpy(Url, J->Popup, Size - 1);
    Url[Size - 1] = 0;
    J->Popup[0] = 0;
    return TRUE;
}

BOOLEAN WebJsTakeAlert(WDOC *D, PCHAR Text, ULONG Size)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J || !J->AlertPending) return FALSE;
    strncpy(Text, J->Alert, Size - 1);
    Text[Size - 1] = 0;
    J->AlertPending = FALSE;
    return TRUE;
}

BOOLEAN WebJsHasTimers(WDOC *D)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J) return FALSE;
    for (int i = 0; i < JS_TIMERS; i++) if (J->Timers[i].Id) return TRUE;
    for (int i = 0; i < JS_NETS; i++) if (J->Nets[i]) return TRUE;
    return FALSE;
}

VOID WebJsFree(WDOC *D)
{
    WEBJS *J = D ? D->Js : NULL;
    if (!J) return;
    JSContext *ctx = J->Ctx;
    for (int i = 0; i < JS_TIMERS; i++) TimerFree(J, &J->Timers[i]);
    for (int i = 0; i < JS_NETS; i++) if (J->Nets[i]) { J->Nets[i]->Cancel = TRUE; NetRelease(J->Nets[i]); J->Nets[i] = NULL; }
    for (ULONG i = 0; i < J->WrapCap; i++) if (J->Wraps[i].N) JS_FreeValue(ctx, J->Wraps[i].V);
    if (J->Wraps) ApexJsFree(J->Wraps);
    JS_FreeValue(ctx, J->ElementProto);
    JS_FreeValue(ctx, J->TextProto);
    JS_FreeContext(ctx);
    JS_FreeRuntime(J->Rt);
    if (J->Write) ApexJsFree(J->Write);
    ExFreePool(J);
    D->Js = NULL;
}
