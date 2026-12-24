/*
 * u32wnd.c - user32: windows. Handles, classes, creating and destroying, position and size,
 * the window tree, text and properties, showing, enabling, focus, activation and capture.
 *
 * A top-level window is an ApexOS shell window (a W32_TOPWIN from a pool): the shell draws
 * its frame and title, and its client area shows a surface the program draws on with GDI.
 * Child windows are parts of that surface. The program's threads never touch the shell's
 * state: they set Want/Need fields that the desktop thread applies (W32TopTick), and the
 * desktop hands input and changes back as messages queued to the window's thread.
 */
#include "w32.h"

#define WND_MAX 4096
static PW32_WND Wnds[WND_MAX];
static USHORT WndGens[WND_MAX];
static ULONG WndNext = 1;
static FAST_MUTEX WndLock;
static PW32_CLASS Classes;
static FAST_MUTEX ClassLock;
static ATOM NextAtom = 0xC000;

#define TOP_MAX 40
static W32_TOPWIN Tops[TOP_MAX];
static volatile HWND Foreground;            /* the active Windows program window, if the shell's active window is one */

BOOLEAN W32IsDesktopThread(VOID);
static VOID TopPaint(PSHWINDOW w, PSURFACE s, RECT c);
static VOID TopKey(PSHWINDOW w, PKEY_EVENT k);
static VOID TopWheel(PSHWINDOW w, LONG Delta);
static BOOLEAN TopQueryClose(PSHWINDOW w);
static VOID TopMenuCommand(PSHWINDOW w, int Cmd);
static int TopHit(PSHWINDOW w, LONG x, LONG y, RECT c);
static VOID TopClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl);

/* ------------------------------------------------------------ handles */
static HWND NewHandle(PW32_WND w)
{
    ExAcquireFastMutex(&WndLock);
    for (ULONG n = 0; n < WND_MAX - 1; n++) {
        ULONG i = WndNext + n;
        if (i >= WND_MAX) i = i - WND_MAX + 1;
        if (Wnds[i]) continue;
        WndGens[i] = (USHORT)(((WndGens[i] + 1) & 0x7FFF) ?: 1);
        Wnds[i] = w;
        WndNext = i + 1;
        ExReleaseFastMutex(&WndLock);
        return (HWND)(ULONG_PTR)(((ULONG)WndGens[i] << 16) | (i << 2));
    }
    ExReleaseFastMutex(&WndLock);
    return NULL;
}

PW32_WND W32WndNoErr(HWND h)
{
    ULONG v = (ULONG)(ULONG_PTR)h, i = (v & 0xFFFF) >> 2;
    if (!i || i >= WND_MAX || (v & 3)) return NULL;
    PW32_WND w = Wnds[i];
    if (!w || ((v >> 16) && (v >> 16) != WndGens[i])) return NULL;     /* a 16-bit handle (no generation) still finds it */
    return w;
}

PW32_WND W32Wnd(HWND h)
{
    PW32_WND w = W32WndNoErr(h);
    if (!w) W32SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return w;
}

static VOID FreeHandle(PW32_WND w)
{
    ULONG i = ((ULONG)(ULONG_PTR)w->Handle & 0xFFFF) >> 2;
    ExAcquireFastMutex(&WndLock);
    if (i < WND_MAX && Wnds[i] == w) Wnds[i] = NULL;
    ExReleaseFastMutex(&WndLock);
}

/* every window, for enumeration: a snapshot of handles (caller frees) */
static ULONG Snapshot(HWND **Out)
{
    ULONG n = 0;
    HWND *a = ExAllocatePoolWithTag(NonPagedPool, WND_MAX * sizeof(HWND), 'nW23');
    if (!a) { *Out = NULL; return 0; }
    for (ULONG i = 1; i < WND_MAX; i++) if (Wnds[i] && !Wnds[i]->Destroyed) a[n++] = Wnds[i]->Handle;
    *Out = a;
    return n;
}

/* ------------------------------------------------------------ classes */
static BOOLEAN NameIs(PW32_CLASS c, LPCWSTR Name)
{
    if ((ULONG_PTR)Name < 0x10000) return c->Atom == (ATOM)(ULONG_PTR)Name;
    return !_wcsicmp(c->Name, Name);
}

PW32_CLASS W32FindClass(LPCWSTR Name, HINSTANCE Inst)
{
    PW32_PROCESS P = W32CurrentProcess();
    ULONG pid = P ? P->Pid : 0;
    PW32_CLASS found = NULL;
    ExAcquireFastMutex(&ClassLock);
    /* the program's own (this instance, then any of its global ones), then the system's */
    for (PW32_CLASS c = Classes; c; c = c->Next)
        if (!c->System && c->Pid == pid && NameIs(c, Name) && (c->Global || !Inst || c->Instance == Inst)) { found = c; break; }
    if (!found)
        for (PW32_CLASS c = Classes; c; c = c->Next)
            if (!c->System && c->Pid == pid && NameIs(c, Name)) { found = c; break; }
    if (!found)
        for (PW32_CLASS c = Classes; c; c = c->Next)
            if (c->System && NameIs(c, Name)) { found = c; break; }
    ExReleaseFastMutex(&ClassLock);
    return found;
}

ATOM W32RegisterClass(const WNDCLASSEXW *wc, BOOLEAN Unicode, BOOLEAN System)
{
    if (!wc || !wc->lpszClassName || !wc->lpfnWndProc) { W32SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    PW32_PROCESS P = W32CurrentProcess();
    ULONG pid = System ? 0 : P ? P->Pid : 0;
    ExAcquireFastMutex(&ClassLock);
    for (PW32_CLASS c = Classes; c; c = c->Next)
        if (c->System == System && c->Pid == pid && NameIs(c, wc->lpszClassName) && (System || c->Instance == wc->hInstance || (wc->style & CS_GLOBALCLASS))) {
            ExReleaseFastMutex(&ClassLock);
            W32SetLastError(ERROR_CLASS_ALREADY_EXISTS);
            return 0;
        }
    ExReleaseFastMutex(&ClassLock);
    PW32_CLASS c = ExAllocatePoolZero(NonPagedPool, sizeof(W32_CLASS) + MAX(wc->cbClsExtra, 0), 'lC23');
    if (!c) { W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return 0; }
    if ((ULONG_PTR)wc->lpszClassName < 0x10000) { c->Atom = (ATOM)(ULONG_PTR)wc->lpszClassName; W32Swprintf(c->Name, 64, L"#%u", c->Atom); }
    else { wcsncpy(c->Name, wc->lpszClassName, 63); c->Atom = NextAtom++; }
    c->Style = wc->style;
    c->Proc = wc->lpfnWndProc;
    c->Unicode = Unicode;
    c->System = System;
    c->Global = (wc->style & CS_GLOBALCLASS) != 0;
    c->ClsExtra = MAX(wc->cbClsExtra, 0);
    c->WndExtra = MAX(wc->cbWndExtra, 0);
    c->Instance = wc->hInstance;
    c->Icon = wc->hIcon;
    c->IconSm = wc->hIconSm;
    c->Cursor = wc->hCursor;
    c->Background = wc->hbrBackground;
    if ((ULONG_PTR)wc->lpszMenuName < 0x10000) c->MenuName = wc->lpszMenuName;
    else { wcsncpy(c->MenuNameBuf, wc->lpszMenuName, 63); c->MenuName = c->MenuNameBuf; }
    c->Pid = pid;
    c->Extra = (PUCHAR)(c + 1);
    ExAcquireFastMutex(&ClassLock);
    c->Next = Classes;
    Classes = c;
    ExReleaseFastMutex(&ClassLock);
    return c->Atom;
}

static VOID ClassAtoW(const WNDCLASSEXA *a, WNDCLASSEXW *w, PWCHAR Name, PWCHAR Menu)
{
    memcpy(w, a, sizeof(*w));
    if ((ULONG_PTR)a->lpszClassName >= 0x10000) { W32AtoW(Name, 64, a->lpszClassName, -1); w->lpszClassName = Name; }
    if ((ULONG_PTR)a->lpszMenuName >= 0x10000) { W32AtoW(Menu, 64, a->lpszMenuName, -1); w->lpszMenuName = Menu; }
}

ATOM WINAPI user32_RegisterClassExW(const WNDCLASSEXW *wc) { return W32RegisterClass(wc, TRUE, FALSE); }
ATOM WINAPI user32_RegisterClassExA(const WNDCLASSEXA *a)
{
    WNDCLASSEXW w;
    WCHAR n[64], m[64];
    if (!a) return 0;
    ClassAtoW(a, &w, n, m);
    return W32RegisterClass(&w, FALSE, FALSE);
}
ATOM WINAPI user32_RegisterClassW(const WNDCLASSW *c)
{
    if (!c) return 0;
    WNDCLASSEXW w = { sizeof(w), c->style, c->lpfnWndProc, c->cbClsExtra, c->cbWndExtra, c->hInstance, c->hIcon, c->hCursor,
                      c->hbrBackground, c->lpszMenuName, c->lpszClassName, NULL };
    return W32RegisterClass(&w, TRUE, FALSE);
}
ATOM WINAPI user32_RegisterClassA(const WNDCLASSA *c)
{
    if (!c) return 0;
    WNDCLASSEXA a = { sizeof(a), c->style, c->lpfnWndProc, c->cbClsExtra, c->cbWndExtra, c->hInstance, c->hIcon, c->hCursor,
                      c->hbrBackground, c->lpszMenuName, c->lpszClassName, NULL };
    return user32_RegisterClassExA(&a);
}

BOOL WINAPI user32_UnregisterClassW(LPCWSTR Name, HINSTANCE Inst)
{
    PW32_CLASS c = W32FindClass(Name, Inst);
    if (!c || c->System) { W32SetLastError(ERROR_CLASS_DOES_NOT_EXIST); return FALSE; }
    for (ULONG i = 1; i < WND_MAX; i++) if (Wnds[i] && Wnds[i]->Class == c && !Wnds[i]->Destroyed) { W32SetLastError(ERROR_CLASS_HAS_WINDOWS); return FALSE; }
    ExAcquireFastMutex(&ClassLock);
    for (PW32_CLASS *pp = &Classes; *pp; pp = &(*pp)->Next) if (*pp == c) { *pp = c->Next; break; }
    ExReleaseFastMutex(&ClassLock);
    /* windows already destroyed may still point at it: kept (a few bytes) */
    return TRUE;
}
BOOL WINAPI user32_UnregisterClassA(LPCSTR Name, HINSTANCE Inst)
{
    WCHAR n[64];
    if ((ULONG_PTR)Name < 0x10000) return user32_UnregisterClassW((LPCWSTR)Name, Inst);
    W32AtoW(n, 64, Name, -1);
    return user32_UnregisterClassW(n, Inst);
}

BOOL WINAPI user32_GetClassInfoExW(HINSTANCE Inst, LPCWSTR Name, WNDCLASSEXW *wc)
{
    PW32_CLASS c = W32FindClass(Name, Inst);
    if (!c) { W32SetLastError(ERROR_CLASS_DOES_NOT_EXIST); return FALSE; }
    wc->style = c->Style;
    wc->lpfnWndProc = c->Proc;
    wc->cbClsExtra = c->ClsExtra;
    wc->cbWndExtra = c->WndExtra;
    wc->hInstance = c->System ? Inst : c->Instance;
    wc->hIcon = c->Icon;
    wc->hCursor = c->Cursor;
    wc->hbrBackground = c->Background;
    wc->lpszMenuName = c->MenuName;
    wc->lpszClassName = Name;
    wc->hIconSm = c->IconSm;
    return c->Atom;
}
BOOL WINAPI user32_GetClassInfoExA(HINSTANCE Inst, LPCSTR Name, WNDCLASSEXA *wc)
{
    WCHAR n[64];
    LPCWSTR nw = (LPCWSTR)Name;
    if ((ULONG_PTR)Name >= 0x10000) { W32AtoW(n, 64, Name, -1); nw = n; }
    WNDCLASSEXW w;
    BOOL r = user32_GetClassInfoExW(Inst, nw, &w);
    if (!r) return FALSE;
    UINT size = wc->cbSize;
    memcpy(wc, &w, sizeof(*wc));
    wc->cbSize = size;
    wc->lpszClassName = Name;
    wc->lpszMenuName = (ULONG_PTR)w.lpszMenuName < 0x10000 ? (LPCSTR)w.lpszMenuName : NULL;
    return r;
}
BOOL WINAPI user32_GetClassInfoW(HINSTANCE Inst, LPCWSTR Name, WNDCLASSW *wc)
{
    WNDCLASSEXW w;
    if (!user32_GetClassInfoExW(Inst, Name, &w)) return FALSE;
    memcpy(wc, &w.style, sizeof(*wc));
    return TRUE;
}
BOOL WINAPI user32_GetClassInfoA(HINSTANCE Inst, LPCSTR Name, WNDCLASSA *wc)
{
    WNDCLASSEXA w;
    w.cbSize = sizeof(w);
    if (!user32_GetClassInfoExA(Inst, Name, &w)) return FALSE;
    memcpy(wc, &w.style, sizeof(*wc));
    return TRUE;
}

static ULONG_PTR ClassLong(PW32_CLASS c, int Index, BOOLEAN Set, ULONG_PTR v, BOOLEAN Unicode)
{
    ULONG_PTR old = 0;
#define SW(field, type) do { old = (ULONG_PTR)c->field; if (Set) c->field = (type)v; } while (0)
    switch (Index) {
    case GCL_WNDPROC: SW(Proc, WNDPROC); if (Set) c->Unicode = Unicode; break;
    case GCL_HBRBACKGROUND: SW(Background, HBRUSH); break;
    case GCL_HCURSOR: SW(Cursor, HCURSOR); break;
    case GCL_HICON: SW(Icon, HICON); break;
    case GCL_HICONSM: SW(IconSm, HICON); break;
    case GCL_HMODULE: SW(Instance, HINSTANCE); break;
    case GCL_STYLE: SW(Style, UINT); break;
    case GCL_CBWNDEXTRA: old = c->WndExtra; break;
    case GCL_CBCLSEXTRA: old = c->ClsExtra; break;
    case GCW_ATOM: old = c->Atom; break;
    case GCL_MENUNAME: old = (ULONG_PTR)c->MenuName; break;
    default:
        if (Index >= 0 && Index + 4 <= c->ClsExtra) {
            memcpy(&old, c->Extra + Index, 4);
            if (Set) memcpy(c->Extra + Index, &v, 4);
        } else W32SetLastError(ERROR_INVALID_INDEX);
    }
#undef SW
    return old;
}
DWORD WINAPI user32_GetClassLongW(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? (DWORD)ClassLong(w->Class, i, FALSE, 0, TRUE) : 0; }
DWORD WINAPI user32_GetClassLongA(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? (DWORD)ClassLong(w->Class, i, FALSE, 0, FALSE) : 0; }
DWORD WINAPI user32_SetClassLongW(HWND h, int i, LONG v) { PW32_WND w = W32Wnd(h); return w ? (DWORD)ClassLong(w->Class, i, TRUE, (ULONG_PTR)v, TRUE) : 0; }
#ifdef __x86_64__
ULONG_PTR WINAPI user32_GetClassLongPtrW(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? ClassLong(w->Class, i, FALSE, 0, TRUE) : 0; }
ULONG_PTR WINAPI user32_GetClassLongPtrA(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? ClassLong(w->Class, i, FALSE, 0, FALSE) : 0; }
ULONG_PTR WINAPI user32_SetClassLongPtrW(HWND h, int i, LONG_PTR v) { PW32_WND w = W32Wnd(h); return w ? ClassLong(w->Class, i, TRUE, (ULONG_PTR)v, TRUE) : 0; }
ULONG_PTR WINAPI user32_SetClassLongPtrA(HWND h, int i, LONG_PTR v) { PW32_WND w = W32Wnd(h); return w ? ClassLong(w->Class, i, TRUE, (ULONG_PTR)v, FALSE) : 0; }
#endif
DWORD WINAPI user32_SetClassLongA(HWND h, int i, LONG v) { PW32_WND w = W32Wnd(h); return w ? (DWORD)ClassLong(w->Class, i, TRUE, (ULONG_PTR)v, FALSE) : 0; }
WORD WINAPI user32_GetClassWord(HWND h, int i) { return (WORD)user32_GetClassLongW(h, i); }
WORD WINAPI user32_SetClassWord(HWND h, int i, WORD v)
{
    PW32_WND w = W32Wnd(h);
    if (!w || i < 0 || i + 2 > w->Class->ClsExtra) return 0;
    WORD old;
    memcpy(&old, w->Class->Extra + i, 2);
    memcpy(w->Class->Extra + i, &v, 2);
    return old;
}
int WINAPI user32_GetClassNameW(HWND h, LPWSTR Out, int Max)
{
    PW32_WND w = W32Wnd(h);
    if (!w || Max <= 0) return 0;
    wcsncpy(Out, w->Class->Name, Max - 1);
    Out[Max - 1] = 0;
    return (int)wcslen(Out);
}
int WINAPI user32_GetClassNameA(HWND h, LPSTR Out, int Max)
{
    WCHAR n[64];
    if (!user32_GetClassNameW(h, n, 64) || Max <= 0) return 0;
    W32WtoA(Out, Max, n, -1);
    return (int)strlen(Out);
}
UINT WINAPI user32_RealGetWindowClassW(HWND h, LPWSTR o, UINT n) { return user32_GetClassNameW(h, o, n); }
UINT WINAPI user32_RealGetWindowClassA(HWND h, LPSTR o, UINT n) { return user32_GetClassNameA(h, o, n); }

/* ------------------------------------------------------------ geometry */
LONG W32MenuBarHeight(PW32_WND w);

static BOOLEAN IsTop(PW32_WND w) { return !(w->Style & WS_CHILD) || !w->Parent; }

static BOOLEAN Frameless(PW32_WND w) { return w->NoFrame || ((w->Style & WS_CAPTION) != WS_CAPTION && !(w->ExStyle & WS_EX_DLGMODALFRAME)); }
/* a window's frame: the style's, unless the window does without */
static VOID FrameOf(PW32_WND w, RECT *In)
{
    if (w->NoFrame && !(w->Style & WS_CHILD)) { *In = (RECT){ 0, 0, 0, 0 }; return; }
    W32FrameMetrics(w->Style, w->ExStyle, FALSE, In);
}
LONG W32FrameMetrics(DWORD Style, DWORD ExStyle, BOOL Menu, RECT *In)
{
    *In = (RECT){ 0, 0, 0, 0 };
    if (!(Style & WS_CHILD)) {
        /* a top-level window with a caption gets the shell's frame; one without (a skinned
           player, a splash screen) draws all of itself */
        if ((Style & WS_CAPTION) != WS_CAPTION && !(ExStyle & WS_EX_DLGMODALFRAME)) {
            if (Menu) In->top += W32GetSystemMetrics(15);
            return In->top;
        }
        *In = (RECT){ FRAME, TITLE_H, FRAME, FRAME };
        if (Menu) In->top += W32GetSystemMetrics(15 /* SM_CYMENU */);
        return In->top;
    }
    LONG b = 0;
    if (Style & WS_THICKFRAME) b = 4;
    else if ((Style & WS_DLGFRAME) || (ExStyle & WS_EX_DLGMODALFRAME)) b = 3;
    else if (Style & WS_BORDER) b = 1;
    if (ExStyle & WS_EX_CLIENTEDGE) b += 2;
    if (ExStyle & WS_EX_STATICEDGE) b += 1;
    *In = (RECT){ b, b, b, b };
    if ((Style & WS_CAPTION) == WS_CAPTION) In->top += 18;
    return In->top;
}

BOOL WINAPI user32_AdjustWindowRectEx(LPRECT r, DWORD Style, BOOL Menu, DWORD ExStyle)
{
    if (!r) return FALSE;
    RECT in;
    W32FrameMetrics(Style, ExStyle, Menu, &in);
    r->left -= in.left; r->top -= in.top; r->right += in.right; r->bottom += in.bottom;
    return TRUE;
}
BOOL WINAPI user32_AdjustWindowRect(LPRECT r, DWORD Style, BOOL Menu) { return user32_AdjustWindowRectEx(r, Style, Menu, 0); }

/* the client rectangle from the window rectangle (parent coordinates) */
static RECT ClientFromWindow(PW32_WND w, RECT r)
{
    RECT in;
    FrameOf(w, &in);
    if (IsTop(w)) in.top += W32MenuBarHeight(w);
    RECT c = { r.left + in.left, r.top + in.top, r.right - in.right, r.bottom - in.bottom };
    /* scroll bars take from the client area */
    LONG sb = W32GetSystemMetrics(2 /* SM_CXVSCROLL */);
    if (w->Style & WS_VSCROLL) c.right -= sb;
    if (w->Style & WS_HSCROLL) c.bottom -= sb;
    if (c.right < c.left) c.right = c.left;
    if (c.bottom < c.top) c.bottom = c.top;
    return c;
}

PW32_WND W32TopOf(PW32_WND w)
{
    while (w && !IsTop(w)) w = w->Parent;
    return w;
}

/* the client area's top left in its top-level surface */
POINT W32ClientOrigin(PW32_WND w)
{
    if (!w) return (POINT){ 0, 0 };
    if (IsTop(w)) return (POINT){ 0, w->Top ? w->Top->MenuBarH : 0 };
    POINT p = W32ClientOrigin(w->Parent);
    p.x += w->Client.left;
    p.y += w->Client.top;
    return p;
}

/* the client area's top left on the screen */
POINT W32ScreenOrigin(PW32_WND w)
{
    POINT p = { 0, 0 };
    while (w) {
        p.x += w->Client.left;
        p.y += w->Client.top;
        if (IsTop(w)) break;
        w = w->Parent;
    }
    return p;
}

VOID W32ClientToScreen(PW32_WND w, LPPOINT p) { POINT o = W32ScreenOrigin(w); p->x += o.x; p->y += o.y; }
VOID W32ScreenToClient(PW32_WND w, LPPOINT p) { POINT o = W32ScreenOrigin(w); p->x -= o.x; p->y -= o.y; }

BOOLEAN W32IsVisible(PW32_WND w)
{
    for (; w; w = IsTop(w) ? NULL : w->Parent) {
        if (!(w->Style & WS_VISIBLE)) return FALSE;
        if (IsTop(w) && w->Top && w->Top->Win.Minimized) return FALSE;
    }
    return TRUE;
}

/* where a window DC draws: its surface, the visible part, and where (0,0) is */
VOID W32WindowDcTarget(PW32_WND w, BOOLEAN Client, PSURFACE *S, RECT *Clip, POINT *Off)
{
    *S = NULL;
    *Clip = (RECT){ 0, 0, 0, 0 };
    *Off = (POINT){ 0, 0 };
    if (!w || w->Destroyed) return;
    PW32_WND top = W32TopOf(w);
    if (!top || !top->Top || !top->Top->Surface) return;
    *S = top->Top->Surface;
    POINT co = W32ClientOrigin(w);
    RECT vis = { co.x, co.y, co.x + (w->Client.right - w->Client.left), co.y + (w->Client.bottom - w->Client.top) };
    if (Client) *Off = co;
    else {
        /* the window's own rectangle: children only (a top-level window's frame is the shell's) */
        Off->x = co.x - (w->Client.left - w->Rect.left);
        Off->y = co.y - (w->Client.top - w->Rect.top);
        if (w != top) vis = (RECT){ Off->x, Off->y, Off->x + (w->Rect.right - w->Rect.left), Off->y + (w->Rect.bottom - w->Rect.top) };
        else vis = (RECT){ 0, 0, (*S)->Width, (*S)->Height };
    }
    if (!W32IsVisible(w)) return;
    /* the parents' client areas cut it */
    for (PW32_WND p = w; p != top && p->Parent; p = p->Parent) {
        PW32_WND q = p->Parent;
        POINT o = W32ClientOrigin(q);
        RECT pc = { o.x, o.y, o.x + (q->Client.right - q->Client.left), o.y + (q->Client.bottom - q->Client.top) };
        if (!IntersectRect(&vis, &vis, &pc)) return;
    }
    RECT sb = { 0, top->Top->MenuBarH, (*S)->Width, (*S)->Height };
    if (w == top && !Client) sb.top = 0;
    if (!IntersectRect(&vis, &vis, &sb)) return;
    *Clip = vis;
}

/* ------------------------------------------------------------ the shell side of top-level windows */
static W32_TOPWIN *TopAlloc(VOID)
{
    for (int i = 0; i < TOP_MAX; i++) {
        W32_TOPWIN *t = &Tops[i];
        if (t->Wnd || t->Closing || t->Win.Open) continue;
        PSURFACE old = t->Surface;
        t->Surface = NULL;
        if (old) GdiFreeSurface(old);
        PAPXIMAGE img = t->IconImage;
        BOOLEAN reg = t->Registered;
        SHWINDOW keep = t->Win;
        memset(((PUCHAR)t) + sizeof(SHWINDOW), 0, sizeof(*t) - sizeof(SHWINDOW));
        t->Registered = reg;
        t->IconImage = img;
        memset(&t->Win, 0, sizeof(t->Win));
        if (reg) { t->Win.MinW = keep.MinW; t->Win.MinH = keep.MinH; }
        ExInitializeFastMutex(&t->SurfLock);
        return t;
    }
    return NULL;
}

static VOID RegisterTop(PVOID Ctx)
{
    W32_TOPWIN *t = Ctx;
    if (!t->Registered) { ShRegisterWindow(&t->Win); t->Registered = TRUE; }
}

/* the surface for the shell's client area of a top-level window */
static RECT ShellClientOf(PW32_WND w);
static VOID SizeSurface(PW32_WND w)
{
    W32_TOPWIN *t = w->Top;
    RECT sc = ShellClientOf(w);
    LONG cw = MAX(sc.right - sc.left, 1), ch = MAX(sc.bottom - sc.top, 1);
    if (ch < 1) ch = 1;
    if (t->Surface && t->Surface->Width == cw && t->Surface->Height == ch) return;
    PSURFACE n = GdiCreateSurface(cw, ch);
    if (!n) return;
    ULONG bg = 0xFFFFFFFFu;
    for (LONG y = 0; y < ch; y++) for (LONG x = 0; x < cw; x++) n->Bits[y * n->Stride + x] = bg;
    ExAcquireFastMutex(&t->SurfLock);
    PSURFACE old = t->Surface;
    if (old) {
        LONG mw = MIN(old->Width, cw), mh = MIN(old->Height, ch);
        for (LONG y = 0; y < mh; y++) memcpy(n->Bits + y * n->Stride, old->Bits + y * old->Stride, mw * 4);
    }
    t->Surface = n;
    ExReleaseFastMutex(&t->SurfLock);
    BOOLEAN grew = !old || cw > old->Width || ch > old->Height;
    if (old) GdiFreeSurface(old);
    /* what the old surface didn't have must be painted, whatever SWP_NOREDRAW said: we keep no other copy */
    if (grew && w->Created) W32InvalidateRect(w, NULL, TRUE);
}

/* the shell's client rectangle (screen) for a top-level window */
static RECT ShellClientOf(PW32_WND w)
{
    /* the window less the shell's frame: the menu bar, the client area and any scroll bars */
    RECT in;
    FrameOf(w, &in);
    return (RECT){ w->Rect.left + in.left, w->Rect.top + in.top, w->Rect.right - in.right, w->Rect.bottom - in.bottom };
}

VOID W32TopChanged(PW32_WND w)
{
    if (!w->Top) return;
    w->Top->WantClient = ShellClientOf(w);
    w->Top->NeedRect = TRUE;
    ShWakeDesktop();
}

VOID W32SurfaceDirty(PW32_WND Top, RECT r)
{
    W32_TOPWIN *t = Top ? Top->Top : NULL;
    if (!t || RectEmpty(&r)) return;
    ULONG f = KiDisableInterrupts();
    BOOLEAN was = t->Dirty;
    if (was) UnionRect(&t->DirtyRect, &r);
    else t->DirtyRect = r;
    t->Dirty = TRUE;
    KiRestoreInterrupts(f);
    if (!was) ShWakeDesktop();
}

/* GDI drew on a window DC */
VOID GdiDcChanged(PGDI_DC dc, RECT Dev)
{
    PW32_WND w = dc->Wnd;
    if (!w || w->Destroyed) return;
    PSURFACE s;
    RECT clip;
    POINT off;
    W32WindowDcTarget(w, dc->Client, &s, &clip, &off);
    RECT r = { Dev.left + off.x, Dev.top + off.y, Dev.right + off.x, Dev.bottom + off.y };
    W32SurfaceDirty(W32TopOf(w), r);
}

static VOID SetTitle(PW32_WND w)
{
    if (!w->Top) return;
    W32_TOPWIN *t = w->Top;
    /* UTF-8 for the shell */
    ULONG k = 0;
    for (ULONG i = 0; w->Text && i < w->TextLen && k + 4 < sizeof(t->TitleUtf8); i++) {
        WCHAR c = w->Text[i];
        if (c < 0x80) t->TitleUtf8[k++] = (CHAR)c;
        else if (c < 0x800) { t->TitleUtf8[k++] = (CHAR)(0xC0 | (c >> 6)); t->TitleUtf8[k++] = (CHAR)(0x80 | (c & 0x3F)); }
        else { t->TitleUtf8[k++] = (CHAR)(0xE0 | (c >> 12)); t->TitleUtf8[k++] = (CHAR)(0x80 | ((c >> 6) & 0x3F)); t->TitleUtf8[k++] = (CHAR)(0x80 | (c & 0x3F)); }
    }
    t->TitleUtf8[k] = 0;
    t->NeedTitle = TRUE;
    ShWakeDesktop();
}

static BOOLEAN MakeTop(PW32_WND w)
{
    W32_TOPWIN *t = TopAlloc();
    if (!t) return FALSE;
    t->Wnd = w;
    w->Top = t;
    SHWINDOW *s = &t->Win;
    s->Title = t->TitleUtf8;
    s->Paint = TopPaint;
    s->NoDarkFilter = TRUE;
    s->HitTest = TopHit;
    s->Click = TopClick;
    s->Key = TopKey;
    s->Wheel = TopWheel;
    s->QueryClose = TopQueryClose;
    s->MenuCommand = TopMenuCommand;
    s->WantKeyUp = TRUE;
    s->MinW = 120;
    s->MinH = 60;
    s->FixedSize = !(w->Style & WS_THICKFRAME);
    s->Frameless = Frameless(w);
    /* owned windows (dialogs) and tool windows get no taskbar button */
    s->Dialog = (w->Owner || (w->ExStyle & WS_EX_TOOLWINDOW)) && !(w->ExStyle & WS_EX_APPWINDOW);
    t->MenuBarH = w->Menu ? W32GetSystemMetrics(15) : 0;
    PW32_PROCESS P = W32CurrentProcess();
    s->Elevated = P && P->Elevated;
    t->Colors = P && (P->CompatFlags & 0x01) ? 8 : P && (P->CompatFlags & 0x02) ? 16 : 0;    /* Compatibility: reduced colour */
    if (!t->Registered) W32OnDesktop(RegisterTop, t);
    return TRUE;
}

/* the desktop thread: paint a top-level window's client area */
static VOID TopPaint(PSHWINDOW sw, PSURFACE s, RECT c)
{
    W32_TOPWIN *t = (W32_TOPWIN *)sw;
    ExAcquireFastMutex(&t->SurfLock);
    PSURFACE src = t->Surface;
    RECT r;
    if (!src || !IntersectRect(&r, &s->Clip, &c)) {
        if (!src) GdiFillRect(s, c, 0xFFFFFFFFu);
        ExReleaseFastMutex(&t->SurfLock);
        return;
    }
    for (LONG y = r.top; y < r.bottom; y++) {
        LONG sy = y - c.top;
        PULONG out = s->Bits + y * s->Stride;
        if (sy >= src->Height) { for (LONG x = r.left; x < r.right; x++) out[x] = 0xFFF0F0F0u; continue; }
        PULONG in = src->Bits + sy * src->Stride;
        LONG x0 = r.left - c.left, n = MIN(r.right - r.left, src->Width - x0);
        if (n > 0 && t->Colors == 8) for (LONG i = 0; i < n; i++) {        /* Compatibility: 256 colours - a 6x6x6 cube */
            ULONG p = in[x0 + i], cr = ((p >> 16 & 255) * 5 + 127) / 255 * 51, cg = ((p >> 8 & 255) * 5 + 127) / 255 * 51, cb = ((p & 255) * 5 + 127) / 255 * 51;
            out[r.left + i] = 0xFF000000u | cr << 16 | cg << 8 | cb;
        } else if (n > 0 && t->Colors == 16) for (LONG i = 0; i < n; i++) {   /* 16-bit: 5-6-5 */
            ULONG p = in[x0 + i], cr = p >> 16 & 0xF8, cg = p >> 8 & 0xFC, cb = p & 0xF8;
            out[r.left + i] = 0xFF000000u | (cr | cr >> 5) << 16 | (cg | cg >> 6) << 8 | (cb | cb >> 5);
        } else if (n > 0) for (LONG i = 0; i < n; i++) out[r.left + i] = in[x0 + i] | 0xFF000000u;
        for (LONG x = r.left + MAX(n, 0); x < r.right; x++) out[x] = 0xFFF0F0F0u;
    }
    ExReleaseFastMutex(&t->SurfLock);
}

static int TopHit(PSHWINDOW w, LONG x, LONG y, RECT c) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(c); return 1; }
static VOID TopClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl) { UNREFERENCED_PARAMETER(w); UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl); }

/* input for the window's thread */
static VOID PostRaw(W32_TOPWIN *t, UINT Msg, WPARAM wp, LPARAM lp, POINT pt)
{
    PW32_WND w = t->Wnd;
    if (!w || w->Destroyed || !w->Thread) return;
    MSG m = { w->Handle, Msg, wp, lp, (DWORD)KeQueryTickCount(), pt };
    W32PostThreadMessage(w->Thread, m.hwnd, m.message, m.wParam, m.lParam);
}

UINT W32VkFromScan(USHORT Scan, BOOLEAN E0, BOOLEAN NumLock);
static VOID TopKey(PSHWINDOW sw, PKEY_EVENT k)
{
    W32_TOPWIN *t = (W32_TOPWIN *)sw;
    /* wParam: the scan code and flags; lParam: modifiers */
    WPARAM wp = k->Code | (k->E0 ? 0x100 : 0) | (k->Up ? 0x200 : 0) | ((ULONG)(UCHAR)k->Ch << 16);
    LPARAM lp = (k->Shift ? 1 : 0) | (k->Ctrl ? 2 : 0) | (k->Alt ? 4 : 0);
    POINT pt = { 0, 0 };
    W32AsyncKey(W32VkFromScan(k->Code, k->E0, TRUE), !k->Up);
    PostRaw(t, WM_W32_SHELLKEY, wp, lp, pt);
}

static VOID TopWheel(PSHWINDOW sw, LONG Delta)
{
    W32_TOPWIN *t = (W32_TOPWIN *)sw;
    POINT pt = { 0, 0 };
    PostRaw(t, WM_W32_MOUSE, 0x400, (LPARAM)Delta, pt);
}

static BOOLEAN TopQueryClose(PSHWINDOW sw)
{
    W32_TOPWIN *t = (W32_TOPWIN *)sw;
    if (!t->Wnd || t->Closing) return TRUE;
    PW32_PROCESS P = W32FindProcess(t->Wnd->Pid);
    if (!P || P->Exiting) return TRUE;
    POINT pt = { 0, 0 };
    PostRaw(t, WM_W32_SHELLCLOSE, 0, 0, pt);
    return FALSE;
}

static VOID TopMenuCommand(PSHWINDOW sw, int Cmd)
{
    W32_TOPWIN *t = (W32_TOPWIN *)sw;
    t->MenuResult = Cmd;
    t->MenuWaiting = FALSE;
}

/* the shell's mouse hook (desktop thread): TRUE when a Windows program's window took the event */
static W32_TOPWIN *CaptureTop;              /* buttons went down in it: it gets the mouse until they're up */
static ULONG CaptureButtons;
static POINT LastMouse = { -1, -1 };
static W32_TOPWIN *LastMouseTop;

BOOLEAN W32ShellMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, BOOLEAN Free)
{
    if (!W32Ready) return FALSE;
    W32_TOPWIN *t = NULL;
    BOOLEAN inClient = FALSE;
    if (CaptureTop && (!CaptureTop->Wnd || !CaptureTop->Win.Open)) { CaptureTop = NULL; CaptureButtons = 0; }
    if (CaptureTop) t = CaptureTop;
    else {
        if (!Free) return FALSE;
        PSHWINDOW sw = ShWindowAtPoint(X, Y, &inClient);
        for (int i = 0; i < TOP_MAX && sw; i++) if (&Tops[i].Win == sw && Tops[i].Wnd && !Tops[i].Closing) t = &Tops[i];
        if (!t || !inClient) {
            if (LastMouseTop && LastMouseTop->Wnd) {
                /* left the window: one last move outside, so hover states end */
                POINT pt = { X, Y };
                PostRaw(LastMouseTop, WM_W32_MOUSE, 0, 0, pt);
                LastMouseTop = NULL;
            }
            return FALSE;
        }
        if (ShWindowBlocked(&t->Win)) return FALSE;
    }
    POINT pt = { X, Y };
    static const struct { USHORT Down, Up; } b[3] = {
        { MOUSE_LEFT_BUTTON_DOWN, MOUSE_LEFT_BUTTON_UP }, { MOUSE_RIGHT_BUTTON_DOWN, MOUSE_RIGHT_BUTTON_UP },
        { MOUSE_MIDDLE_BUTTON_DOWN, MOUSE_MIDDLE_BUTTON_UP } };
    if ((m->ButtonFlags & (MOUSE_LEFT_BUTTON_DOWN | MOUSE_RIGHT_BUTTON_DOWN | MOUSE_MIDDLE_BUTTON_DOWN)) && !CaptureTop) {
        if (!ShIsActive(&t->Win)) ShBringToFront(&t->Win);
        ShClosePopupMenu();
    }
    if (X != LastMouse.x || Y != LastMouse.y || LastMouseTop != t) {
        LastMouse = pt;
        LastMouseTop = t;
        PostRaw(t, WM_W32_MOUSE, 0, 0, pt);
    }
    for (int i = 0; i < 3; i++) {
        static const UINT vks[3] = { VK_LBUTTON, VK_RBUTTON, VK_MBUTTON };
        if (m->ButtonFlags & b[i].Down) W32AsyncKey(vks[i], TRUE);
        if (m->ButtonFlags & b[i].Up) W32AsyncKey(vks[i], FALSE);
        if (m->ButtonFlags & b[i].Down) {
            CaptureButtons |= 1u << i;
            CaptureTop = t;
            PostRaw(t, WM_W32_MOUSE, 0x10u << i, 0, pt);
        }
        if (m->ButtonFlags & b[i].Up) {
            CaptureButtons &= ~(1u << i);
            PostRaw(t, WM_W32_MOUSE, 0x100u << i, 0, pt);
        }
    }
    if (!CaptureButtons) CaptureTop = NULL;
    if (m->ButtonFlags & MOUSE_WHEEL) PostRaw(t, WM_W32_MOUSE, 0x400, (LPARAM)(SHORT)m->ButtonData, pt);
    return TRUE;
}

/* every pass of the desktop's loop: apply what programs asked for, report what the user did */
static VOID ShellRectFor(W32_TOPWIN *t, RECT c, RECT *Out)
{
    if (t->Wnd && Frameless(t->Wnd)) { *Out = c; return; }
    *Out = (RECT){ c.left - FRAME, c.top - TITLE_H, c.right + FRAME, c.bottom + FRAME };
}

VOID W32TopTick(VOID)
{
    for (int i = 0; i < TOP_MAX; i++) {
        W32_TOPWIN *t = &Tops[i];
        if (!t->Registered) continue;
        SHWINDOW *s = &t->Win;
        if (t->Closing) {
            if (t->IsFull) { ShSetFullScreen(s, FALSE); t->IsFull = FALSE; }
            if (s->Open) ShCloseWindow(s);
            t->Closing = FALSE;
            continue;
        }
        PW32_WND w = t->Wnd;
        if (!w) continue;
        if (t->NeedTitle) { t->NeedTitle = FALSE; ShInvalidateWindow(s); ShInvalidateTaskbar(); }
        if (t->NeedIcon) { t->NeedIcon = FALSE; s->Icon = t->IconImage; ShInvalidateWindow(s); ShInvalidateTaskbar(); }
        if (t->NeedRect) {
            t->NeedRect = FALSE;
            RECT nr;
            ShellRectFor(t, t->WantClient, &nr);
            RECT scr = { 0, 0, Apxw.Width, Apxw.Height };
            BOOLEAN full = !(w->Style & WS_CAPTION) && t->WantClient.left <= 0 && t->WantClient.top <= 0 &&
                           t->WantClient.right >= scr.right && t->WantClient.bottom >= scr.bottom;
            if (full != t->IsFull) { ShSetFullScreen(s, full); t->IsFull = full; }
            if (memcmp(&nr, &s->Rect, sizeof(RECT))) {
                ShInvalidateWindow(s);
                s->Rect = nr;
                if (s->Maximized && !t->WantMax) s->Maximized = FALSE;
                ShInvalidateWindow(s);
            }
            t->ShellClient = ShClientRect(s);
        }
        if (t->WantOpen && !s->Open) {
            ShOpenWindow(s);
            t->ShellClient = ShClientRect(s);
            t->SeenMin = FALSE;
        } else if (!t->WantOpen && s->Open) ShCloseWindow(s);
        if (t->WantFront && s->Open) { t->WantFront = FALSE; if (!s->Minimized) ShBringToFront(s); }
        if (!s->Open) continue;
        if (t->WantMin != s->Minimized && t->WantMin != t->SeenMin) {
            s->Minimized = t->WantMin;
            ShInvalidate((RECT){ 0, 0, Apxw.Width, Apxw.Height });
            ShInvalidateTaskbar();
        }
        /* dirty parts of the surface */
        if (t->Dirty) {
            ULONG f = KiDisableInterrupts();
            RECT d = t->DirtyRect;
            t->Dirty = FALSE;
            KiRestoreInterrupts(f);
            RECT c = ShClientRect(s);
            RECT r = { c.left + d.left, c.top + d.top, c.left + d.right, c.top + d.bottom };
            if (IntersectRect(&r, &r, &c)) ShInvalidate(r);
        }
        /* what the user changed */
        RECT c = ShClientRect(s);
        POINT none = { 0, 0 };
        if (memcmp(&c, &t->ShellClient, sizeof(RECT)) || s->Maximized != t->SeenMax || s->Minimized != t->SeenMin) {
            t->ShellClient = c;
            t->SeenMax = s->Maximized;
            BOOLEAN minChanged = s->Minimized != t->SeenMin;
            t->SeenMin = s->Minimized;
            if (minChanged) t->WantMin = s->Minimized;
            PostRaw(t, WM_W32_SHELLSIZED, (s->Minimized ? 1 : 0) | (s->Maximized ? 2 : 0), 0, none);
        }
        BOOLEAN act = ShIsActive(s) && !s->Minimized;
        if (act != t->SeenActive) {
            t->SeenActive = act;
            if (act) Foreground = w->Handle;
            else if (Foreground == w->Handle) Foreground = NULL;
            PostRaw(t, WM_W32_ACTIVATE, act, 0, none);
        }
        /* a disabled owner: its open owned window is modal */
        PW32_WND own = w->Owner ? W32TopOf(w->Owner) : NULL;
        if (own && own->Top && own->Top->Registered) {
            BOOLEAN modal = !(own->Style & WS_VISIBLE) ? FALSE : (own->Style & WS_DISABLED) && (w->Style & WS_VISIBLE);
            s->Owner = &own->Top->Win;
            if (modal) own->Top->Win.ModalChild = s;
            else if (own->Top->Win.ModalChild == s) own->Top->Win.ModalChild = NULL;
        }
    }
}

/* the thread side: what the desktop reported */
VOID W32ShellSized(PW32_WND w, WPARAM Flags)
{
    W32_TOPWIN *t = w->Top;
    if (!t) return;
    RECT c = t->Win.Open ? ShClientRect(&t->Win) : t->ShellClient;
    BOOLEAN min = (Flags & 1) != 0, max = (Flags & 2) != 0;
    DWORD old = w->Style;
    w->Style = (w->Style & ~(WS_MINIMIZE | WS_MAXIMIZE)) | (min ? WS_MINIMIZE : 0) | (max ? WS_MAXIMIZE : 0);
    if (min) {
        if (!(old & WS_MINIMIZE)) {
            W32SendMessage(w, WM_SIZE, SIZE_MINIMIZED, 0, TRUE);
        }
        return;
    }
    RECT client = { c.left, c.top + t->MenuBarH, c.right, c.bottom };
    RECT in;
    FrameOf(w, &in);
    RECT nr = { client.left - in.left, client.top - in.top + (in.top >= TITLE_H ? 0 : 0) - 0, client.right + in.right, client.bottom + in.bottom };
    nr.top = client.top - t->MenuBarH - (Frameless(w) ? 0 : TITLE_H);
    BOOLEAN restored = (old & WS_MINIMIZE) != 0;
    W32SetPos(w, NULL, nr.left, nr.top, nr.right - nr.left, nr.bottom - nr.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (restored) W32InvalidateRect(w, NULL, TRUE);
}

/* the thread's top-level windows */
PW32_WND W32ThreadTop(PW32_THREAD t, ULONG Index)
{
    for (int i = 0; i < TOP_MAX; i++) {
        PW32_WND w = Tops[i].Wnd;
        if (w && w->Thread == t && !w->Destroyed && Index-- == 0) return w;
    }
    return NULL;
}

/* ------------------------------------------------------------ creating windows */
static VOID LinkChild(PW32_WND parent, PW32_WND w, PW32_WND after)
{
    /* after: NULL = at the end (the bottom); (PW32_WND)1 = at the front */
    w->Parent = parent;
    if (!parent) return;
    if (after == (PW32_WND)1) { w->Next = parent->FirstChild; parent->FirstChild = w; return; }
    PW32_WND *pp = &parent->FirstChild;
    if (after) {
        for (PW32_WND c = parent->FirstChild; c; c = c->Next) if (c == after) { pp = &c->Next; break; }
        w->Next = *pp;
        *pp = w;
        return;
    }
    while (*pp) pp = &(*pp)->Next;
    w->Next = NULL;
    *pp = w;
}

static VOID UnlinkChild(PW32_WND w)
{
    PW32_WND parent = w->Parent;
    if (!parent) return;
    for (PW32_WND *pp = &parent->FirstChild; *pp; pp = &(*pp)->Next) if (*pp == w) { *pp = w->Next; break; }
    w->Next = NULL;
}

static LONG DefaultPos = 0;

HWND W32CreateWindow(DWORD ExStyle, LPCWSTR ClassName, LPCWSTR Title, DWORD Style, int x, int y, int cx, int cy,
                     HWND hParent, HMENU Menu, HINSTANCE Inst, LPVOID Param, BOOLEAN Unicode)
{
    PW32_THREAD th = W32CurrentThread();
    PW32_PROCESS P = W32CurrentProcess();
    if (!th || !P) return NULL;
    PW32_CLASS cls = W32FindClass(ClassName, Inst);
    if (!cls) {
        W32LOG("W32: CreateWindow: no class %ws\n", (ULONG_PTR)ClassName < 0x10000 ? L"(atom)" : ClassName);
        W32SetLastError(ERROR_CANNOT_FIND_WND_CLASS);
        return NULL;
    }
    PW32_WND parent = NULL, owner = NULL;
    if (hParent == HWND_MESSAGE || hParent == W32_DESKTOP_HWND) hParent = NULL;   /* the desktop: a top-level window */
    if (hParent) {
        parent = W32Wnd(hParent);
        if (!parent) return NULL;
    }
    if (Style & WS_CHILD) {
        if (!parent) { W32SetLastError(ERROR_TLW_WITH_WSCHILD); return NULL; }
    } else if (parent) {
        owner = W32TopOf(parent);
        parent = NULL;
    }
    PW32_WND w = ExAllocatePoolZero(NonPagedPool, sizeof(W32_WND) + cls->WndExtra, 'dW23');
    if (!w) { W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    w->Handle = NewHandle(w);
    if (!w->Handle) { ExFreePool(w); W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    w->Pid = P->Pid;
    w->Thread = th;
    w->Class = cls;
    w->Proc = cls->Proc;
    w->Unicode = cls->Unicode;
    w->Instance = Inst;
    w->Extra = (PUCHAR)(w + 1);
    w->ExtraSize = cls->WndExtra;
    w->Owner = owner;
    w->Enabled = !(Style & WS_DISABLED);
    w->Scroll[0].nMax = w->Scroll[1].nMax = 100;
    w->Scroll[0].cbSize = w->Scroll[1].cbSize = sizeof(SCROLLINFO);
    /* top-level windows always have a caption in ApexOS; overlapped ones a sizing frame too */
    if (!(Style & WS_CHILD)) {
        if (!(Style & WS_POPUP)) Style |= WS_CAPTION | WS_CLIPSIBLINGS;
        if (ExStyle & WS_EX_DLGMODALFRAME) Style |= WS_CAPTION;
    }
    w->Style = Style & ~WS_VISIBLE;
    w->ExStyle = ExStyle;
    if (Style & WS_CHILD) w->Id = (UINT_PTR)Menu;
    else {
        if (!Menu && cls->MenuName) {
            HMENU WINAPI user32_LoadMenuW(HINSTANCE, LPCWSTR);
            Menu = user32_LoadMenuW(Inst ? Inst : cls->Instance, cls->MenuName);
        }
        w->Menu = Menu;
    }
    th->WindowCount++;
    P->WindowCount++;
    LinkChild(parent, w, NULL);
    /* the position: CW_USEDEFAULT cascades over the work area */
    RECT work = { 0, 0, Apxw.Width, Apxw.Height - TASKBAR_H };
    if (!(Style & WS_CHILD)) {
        if (x == CW_USEDEFAULT || x == (int)0x80000000) {
            LONG step = 32 * (DefaultPos++ % 8);
            x = work.left + 60 + step;
            y = work.top + 40 + step;
        }
        if (cx == CW_USEDEFAULT || cx == (int)0x80000000) {
            cx = (work.right - work.left) * 3 / 5;
            cy = (work.bottom - work.top) * 3 / 5;
        }
    } else {
        if (x == CW_USEDEFAULT) x = y = 0;
        if (cx == CW_USEDEFAULT) cx = cy = 0;
    }
    w->Rect = (RECT){ x, y, x + MAX(cx, 0), y + MAX(cy, 0) };
    w->Client = ClientFromWindow(w, w->Rect);
    if (!(Style & WS_CHILD)) {
        if (!MakeTop(w)) {
            UnlinkChild(w);
            FreeHandle(w);
            ExFreePool(w);
            W32SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return NULL;
        }
        w->Client = ClientFromWindow(w, w->Rect);
        SizeSurface(w);
        W32TopChanged(w);
        if (w->Top->MenuBarH) W32DrawMenuBar(w);
    }
    if (w->Class->Icon) w->Icon = w->Class->Icon;
    if (w->Top && (w->Class->IconSm || w->Class->Icon)) W32SetTopIcon(w, w->Class->IconSm ? w->Class->IconSm : w->Class->Icon);
    HWND h = w->Handle;
    /* the creation messages, in the program's character set */
    CREATESTRUCTW cs = { Param, Inst, (Style & WS_CHILD) ? (HMENU)w->Id : w->Menu, hParent, cy, cx, y, x, (LONG)Style, Title, ClassName, ExStyle };
    if (!(Style & WS_CHILD)) {
        MINMAXINFO mmi = { { 0, 0 }, { work.right, work.bottom }, { 0, 0 }, { 120, 60 }, { Apxw.Width + 2 * FRAME, Apxw.Height + TITLE_H + FRAME } };
        W32SendMessage(w, WM_GETMINMAXINFO, 0, (LPARAM)&mmi, TRUE);
    }
    if (!W32SendMessage(w, WM_NCCREATE, 0, (LPARAM)&cs, TRUE)) {
        W32LOG("W32: WM_NCCREATE refused for %ws\n", cls->Name);
        if (W32WndNoErr(h)) W32DestroyWindow(w);
        W32SetLastError(ERROR_CANNOT_FIND_WND_CLASS);
        return NULL;
    }
    if (!W32WndNoErr(h)) return NULL;
    {
        NCCALCSIZE_PARAMS nc;
        memset(&nc, 0, sizeof(nc));
        nc.rgrc[0] = w->Rect;
        W32SendMessage(w, WM_NCCALCSIZE, FALSE, (LPARAM)&nc.rgrc[0], TRUE);
        /* a top-level window that keeps all of itself as client area draws its own frame */
        RECT in;
        W32FrameMetrics(w->Style, w->ExStyle, FALSE, &in);
        if (IsTop(w) && in.top && nc.rgrc[0].top == w->Rect.top && nc.rgrc[0].left == w->Rect.left) {
            w->NoFrame = TRUE;
            if (w->Top) w->Top->Win.Frameless = TRUE;
            W32SetWindowRect(w, w->Rect, FALSE);
        }
    }
    if (W32SendMessage(w, WM_CREATE, 0, (LPARAM)&cs, TRUE) == -1) {
        W32LOG("W32: WM_CREATE failed for %ws\n", cls->Name);
        if (W32WndNoErr(h)) W32DestroyWindow(w);
        return NULL;
    }
    if (!W32WndNoErr(h)) return NULL;
    w->Created = TRUE;
    LONG cw = w->Client.right - w->Client.left, ch = w->Client.bottom - w->Client.top;
    W32SendMessage(w, WM_SIZE, SIZE_RESTORED, MAKELPARAM(cw, ch), TRUE);
    W32SendMessage(w, WM_MOVE, 0, MAKELPARAM(w->Client.left, w->Client.top), TRUE);
    if (!W32WndNoErr(h)) return NULL;
    if ((Style & WS_CHILD) && parent && !(ExStyle & WS_EX_NOPARENTNOTIFY))
        W32SendMessage(parent, WM_PARENTNOTIFY, MAKEWPARAM(WM_CREATE, w->Id), (LPARAM)h, TRUE);
    if (!W32WndNoErr(h)) return NULL;
    if (Style & WS_VISIBLE) {
        if (Style & WS_MAXIMIZE) W32ShowWindow(w, SW_SHOWMAXIMIZED);
        else if (Style & WS_MINIMIZE) W32ShowWindow(w, SW_SHOWMINIMIZED);
        else W32ShowWindow(w, SW_SHOW);
    }
    W32LOG("W32: created %p (%ws) \"%ws\" %d,%d %dx%d style %08X\n", h, cls->Name, (ULONG_PTR)Title >= 0x10000 && Title ? Title : L"", x, y, cx, cy, Style);
    return h;
}

HWND WINAPI user32_CreateWindowExW(DWORD Ex, LPCWSTR Class, LPCWSTR Title, DWORD Style, int x, int y, int cx, int cy,
                                   HWND Parent, HMENU Menu, HINSTANCE Inst, LPVOID Param)
{
    return W32CreateWindow(Ex, Class, Title, Style, x, y, cx, cy, Parent, Menu, Inst, Param, TRUE);
}

HWND WINAPI user32_CreateWindowExA(DWORD Ex, LPCSTR Class, LPCSTR Title, DWORD Style, int x, int y, int cx, int cy,
                                   HWND Parent, HMENU Menu, HINSTANCE Inst, LPVOID Param)
{
    WCHAR cls[64];
    LPCWSTR c = (LPCWSTR)Class;
    if ((ULONG_PTR)Class >= 0x10000) { W32AtoW(cls, 64, Class, -1); c = cls; }
    PWCHAR t = NULL;
    if (Title) t = W32DupAtoW(Title);
    /* the class decides the character set its window procedure gets; A creation of a W class is fine */
    HWND h = W32CreateWindow(Ex, c, t, Style, x, y, cx, cy, Parent, Menu, Inst, Param, FALSE);
    if (t) W32Free(t);
    return h;
}

/* ------------------------------------------------------------ destroying */
static VOID SendDestroy(PW32_WND w)
{
    W32SendMessage(w, WM_DESTROY, 0, 0, TRUE);
    for (PW32_WND c = w->FirstChild; c; c = c->Next) if (!c->Destroyed) SendDestroy(c);
}

VOID W32KillWindowTimers(PW32_WND w);
VOID W32ForgetWindow(PW32_WND w);          /* u32msg.c: queued messages, capture, focus */

static VOID FreeWindow(PW32_WND w)
{
    while (w->FirstChild) {
        PW32_WND c = w->FirstChild;
        FreeWindow(c);
    }
    if (!w->Destroyed) {
        w->Destroyed = TRUE;
        W32SendMessage(w, WM_NCDESTROY, 0, 0, TRUE);
    }
    UnlinkChild(w);
    W32KillWindowTimers(w);
    W32ForgetWindow(w);
    if (w->Top) {
        W32_TOPWIN *t = w->Top;
        if (Foreground == w->Handle) Foreground = NULL;
        t->WantOpen = FALSE;
        t->Closing = TRUE;
        t->Wnd = NULL;
        w->Top = NULL;
        ShWakeDesktop();
    }
    if (w->Text) { ExFreePool(w->Text); w->Text = NULL; }
    if (w->Thread) w->Thread->WindowCount--;
    PW32_PROCESS P = W32FindProcess(w->Pid);
    if (P) P->WindowCount--;
    FreeHandle(w);
    /* the memory stays until the process ends: stale pointers on stacks above us stay harmless */
    w->Next = NULL;
    w->Parent = NULL;
}

BOOL W32DestroyWindow(PW32_WND w)
{
    if (!w || w->Destroying) return FALSE;
    w->Destroying = TRUE;
    HWND h = w->Handle;
    W32TrayWindowGone(h);
    /* owned windows go first */
    if (IsTop(w)) {
        HWND *all;
        ULONG n = Snapshot(&all);
        for (ULONG i = 0; i < n; i++) {
            PW32_WND o = W32WndNoErr(all[i]);
            if (o && o->Owner == w && !o->Destroying) W32DestroyWindow(o);
        }
        if (all) ExFreePool(all);
    }
    if ((w->Style & WS_CHILD) && w->Parent && !(w->ExStyle & WS_EX_NOPARENTNOTIFY) && !w->Parent->Destroying)
        W32SendMessage(w->Parent, WM_PARENTNOTIFY, MAKEWPARAM(WM_DESTROY, w->Id), (LPARAM)h, TRUE);
    BOOLEAN wasVisible = W32IsVisible(w);
    PW32_WND parent = w->Parent;
    RECT r = w->Rect;
    /* hide it first, so the parent shows again where it was */
    if (IsTop(w)) {
        PW32_THREAD th = w->Thread;
        if (th && th->Active == h) {
            W32Activate(w, FALSE);
            th->Active = NULL;
            /* the owner comes forward */
            if (w->Owner && !w->Owner->Destroying && W32IsVisible(w->Owner)) {
                W32Activate(w->Owner, TRUE);
                if (w->Owner->Top) { w->Owner->Top->WantFront = TRUE; ShWakeDesktop(); }
            }
        }
    }
    SendDestroy(w);
    FreeWindow(w);
    if (wasVisible && parent && !parent->Destroyed) {
        RECT pc = r;
        W32InvalidateRect(parent, &pc, TRUE);
    }
    return TRUE;
}

BOOL WINAPI user32_DestroyWindow(HWND h)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    if (w->Thread != W32CurrentThread()) { W32SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return W32DestroyWindow(w);
}

/* the process ended: its windows go without messages */
VOID W32DestroyProcessWindows(ULONG Pid)
{
    for (ULONG i = 1; i < WND_MAX; i++) {
        PW32_WND w = Wnds[i];
        if (!w || w->Pid != Pid) continue;
        if (w->Top) {
            W32_TOPWIN *t = w->Top;
            if (Foreground == w->Handle) Foreground = NULL;
            t->WantOpen = FALSE;
            t->Closing = TRUE;
            t->Wnd = NULL;
            w->Top = NULL;
        }
        w->Destroyed = TRUE;
        if (w->Text) { ExFreePool(w->Text); w->Text = NULL; }
        Wnds[i] = NULL;
        ExFreePool(w);
    }
    ShWakeDesktop();
    /* its classes */
    ExAcquireFastMutex(&ClassLock);
    for (PW32_CLASS *pp = &Classes; *pp;) {
        if (!(*pp)->System && (*pp)->Pid == Pid) { PW32_CLASS c = *pp; *pp = c->Next; ExFreePool(c); }
        else pp = &(*pp)->Next;
    }
    ExReleaseFastMutex(&ClassLock);
}

/* ------------------------------------------------------------ position and size */
VOID W32SetWindowRect(PW32_WND w, RECT r, BOOLEAN Repaint)
{
    RECT oldR = w->Rect, oldC = w->Client;
    w->Rect = r;
    w->Client = ClientFromWindow(w, r);
    if (w->Top) {
        w->Top->MenuBarH = w->Menu ? W32GetSystemMetrics(15) : 0;
        w->Client = ClientFromWindow(w, r);
        SizeSurface(w);
        W32TopChanged(w);
        if (w->Top->MenuBarH) W32DrawMenuBar(w);
    }
    BOOLEAN moved = oldC.left != w->Client.left || oldC.top != w->Client.top;
    BOOLEAN sized = (oldC.right - oldC.left) != (w->Client.right - w->Client.left) || (oldC.bottom - oldC.top) != (w->Client.bottom - w->Client.top);
    if (Repaint && (moved || sized || memcmp(&oldR, &r, sizeof(RECT)))) {
        if (w->Parent && !IsTop(w)) {
            W32InvalidateRect(w->Parent, &oldR, TRUE);
            W32InvalidateRect(w->Parent, &w->Rect, TRUE);
        }
        if (sized && (w->Class->Style & (CS_HREDRAW | CS_VREDRAW))) W32InvalidateRect(w, NULL, TRUE);
        else if (sized || w->Top) W32InvalidateRect(w, NULL, TRUE);
        else if (moved) W32InvalidateRect(w, NULL, TRUE);
    }
}

BOOL W32SetPos(PW32_WND w, HWND After, int x, int y, int cx, int cy, UINT Flags)
{
    WINDOWPOS wp = { w->Handle, After, x, y, cx, cy, Flags };
    if (Flags & SWP_NOMOVE) { wp.x = w->Rect.left; wp.y = w->Rect.top; }
    if (Flags & SWP_NOSIZE) { wp.cx = w->Rect.right - w->Rect.left; wp.cy = w->Rect.bottom - w->Rect.top; }
    if (!(Flags & (SWP_NOMOVE | SWP_NOSIZE)) || (Flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE))
        W32SendMessage(w, WM_WINDOWPOSCHANGING, 0, (LPARAM)&wp, TRUE);
    if (!W32WndNoErr(wp.hwnd)) return FALSE;
    if (wp.cx < 0) wp.cx = 0;
    if (wp.cy < 0) wp.cy = 0;
    RECT oldC = w->Client, oldR = w->Rect;
    RECT nr = { wp.x, wp.y, wp.x + wp.cx, wp.y + wp.cy };
    /* like Windows: what didn't change is reported as not asked for (no WM_MOVE or WM_SIZE for it) */
    if (nr.left == oldR.left && nr.top == oldR.top) Flags |= SWP_NOMOVE;
    if (nr.right - nr.left == oldR.right - oldR.left && nr.bottom - nr.top == oldR.bottom - oldR.top) Flags |= SWP_NOSIZE;
    if ((Flags & (SWP_NOMOVE | SWP_NOSIZE)) != (SWP_NOMOVE | SWP_NOSIZE) || (Flags & SWP_FRAMECHANGED))
        W32SetWindowRect(w, nr, !(Flags & SWP_NOREDRAW));
    /* the z-order among siblings */
    if (!(Flags & SWP_NOZORDER) && w->Parent && !IsTop(w)) {
        PW32_WND p = w->Parent;
        UnlinkChild(w);
        if (After == HWND_BOTTOM) LinkChild(p, w, NULL);
        else if (After == HWND_TOP || After == HWND_TOPMOST || After == HWND_NOTOPMOST) LinkChild(p, w, (PW32_WND)1);
        else { PW32_WND a = W32WndNoErr(After); LinkChild(p, w, a && a->Parent == p ? a : (PW32_WND)1); }
        W32InvalidateRect(w, NULL, TRUE);
    } else if (!(Flags & SWP_NOZORDER) && w->Top && !(Flags & SWP_NOACTIVATE) && (After == HWND_TOP || After == HWND_TOPMOST)) {
        w->Top->WantFront = TRUE;
        ShWakeDesktop();
    }
    if (Flags & SWP_SHOWWINDOW) W32ShowWindow(w, (Flags & SWP_NOACTIVATE) ? SW_SHOWNA : SW_SHOW);
    if (Flags & SWP_HIDEWINDOW) W32ShowWindow(w, SW_HIDE);
    if (Flags & SWP_FRAMECHANGED) W32NcPaint(w);
    wp.flags = Flags;
    W32SendMessage(w, WM_WINDOWPOSCHANGED, 0, (LPARAM)&wp, TRUE);
    UNREFERENCED_PARAMETER(oldC);
    return TRUE;
}

BOOL WINAPI user32_SetWindowPos(HWND h, HWND After, int x, int y, int cx, int cy, UINT Flags)
{
    PW32_WND w = W32Wnd(h);
    return w ? W32SetPos(w, After, x, y, cx, cy, Flags) : FALSE;
}
BOOL WINAPI user32_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL Repaint)
{
    PW32_WND w = W32Wnd(h);
    return w ? W32SetPos(w, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE | (Repaint ? 0 : SWP_NOREDRAW)) : FALSE;
}
/* DeferWindowPos: done straight away */
HANDLE WINAPI user32_BeginDeferWindowPos(int n) { UNREFERENCED_PARAMETER(n); return (HANDLE)0x5A5A; }
HANDLE WINAPI user32_DeferWindowPos(HANDLE d, HWND h, HWND a, int x, int y, int cx, int cy, UINT f) { user32_SetWindowPos(h, a, x, y, cx, cy, f); return d; }
BOOL WINAPI user32_EndDeferWindowPos(HANDLE d) { UNREFERENCED_PARAMETER(d); return TRUE; }

BOOL WINAPI user32_GetWindowRect(HWND h, LPRECT r)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !r) return FALSE;
    *r = w->Rect;
    if (!IsTop(w) && w->Parent) {
        POINT o = W32ScreenOrigin(w->Parent);
        r->left += o.x; r->right += o.x; r->top += o.y; r->bottom += o.y;
    }
    return TRUE;
}
BOOL WINAPI user32_GetClientRect(HWND h, LPRECT r)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !r) return FALSE;
    *r = (RECT){ 0, 0, w->Client.right - w->Client.left, w->Client.bottom - w->Client.top };
    return TRUE;
}
BOOL WINAPI user32_ClientToScreen(HWND h, LPPOINT p) { PW32_WND w = W32Wnd(h); if (!w || !p) return FALSE; W32ClientToScreen(w, p); return TRUE; }
BOOL WINAPI user32_ScreenToClient(HWND h, LPPOINT p) { PW32_WND w = W32Wnd(h); if (!w || !p) return FALSE; W32ScreenToClient(w, p); return TRUE; }
int WINAPI user32_MapWindowPoints(HWND From, HWND To, LPPOINT p, UINT n)
{
    POINT a = { 0, 0 }, b = { 0, 0 };
    PW32_WND f = From ? W32WndNoErr(From) : NULL, t = To ? W32WndNoErr(To) : NULL;
    if (f) a = W32ScreenOrigin(f);
    if (t) b = W32ScreenOrigin(t);
    LONG dx = a.x - b.x, dy = a.y - b.y;
    for (UINT i = 0; i < n; i++) { p[i].x += dx; p[i].y += dy; }
    return MAKELONG((SHORT)dx, (SHORT)dy);
}

BOOL WINAPI user32_GetWindowPlacement(HWND h, WINDOWPLACEMENT *wp)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !wp) return FALSE;
    wp->length = sizeof(*wp);
    wp->flags = 0;
    wp->showCmd = (w->Style & WS_MINIMIZE) ? SW_SHOWMINIMIZED : (w->Style & WS_MAXIMIZE) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    wp->ptMinPosition = (POINT){ -1, -1 };
    wp->ptMaxPosition = (POINT){ -1, -1 };
    wp->rcNormalPosition = w->Rect;
    if (w->Top && (w->Style & WS_MAXIMIZE)) {
        RECT r = w->Top->Win.Restore;
        if (!RectEmpty(&r)) wp->rcNormalPosition = r;
    }
    /* the work area's coordinates: the taskbar is at the bottom, so the same */
    return TRUE;
}
BOOL WINAPI user32_SetWindowPlacement(HWND h, const WINDOWPLACEMENT *wp)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !wp) return FALSE;
    RECT r = wp->rcNormalPosition;
    /* keep it on the screen */
    if (r.right - r.left > 40 && r.bottom - r.top > 30 && r.left < Apxw.Width - 40 && r.top < Apxw.Height - 40 && r.right > 40 && r.bottom > 20)
        W32SetPos(w, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    if (w->Style & WS_VISIBLE || wp->showCmd != SW_HIDE) W32ShowWindow(w, wp->showCmd);
    return TRUE;
}

/* ------------------------------------------------------------ the tree */
PW32_WND W32ChildFromPoint(PW32_WND w, POINT p, BOOLEAN SkipDisabled)
{
    for (PW32_WND c = w->FirstChild; c; c = c->Next) {
        if (!(c->Style & WS_VISIBLE) || c->Destroyed) continue;
        if (!PtInRect(&c->Rect, p.x, p.y)) continue;
        if (SkipDisabled && (c->Style & WS_DISABLED)) return NULL;
        /* group boxes are see-through for the mouse */
        if (!_wcsicmp(c->Class->Name, L"Button") && (c->Style & 0xF) == 7 /* BS_GROUPBOX */) continue;
        return c;
    }
    return NULL;
}

/* the deepest window under a screen point, inside a top-level window */
PW32_WND W32WindowAt(PW32_WND top, POINT screen, BOOLEAN SkipDisabled)
{
    PW32_WND w = top;
    for (;;) {
        POINT p = screen;
        W32ScreenToClient(w, &p);
        PW32_WND c = W32ChildFromPoint(w, p, SkipDisabled);
        if (!c) return w;
        w = c;
    }
}

HWND WINAPI user32_WindowFromPoint(POINT p)
{
    BOOLEAN in;
    PSHWINDOW sw = W32IsDesktopThread() ? ShWindowAtPoint(p.x, p.y, &in) : NULL;
    for (int i = 0; i < TOP_MAX; i++)
        if (Tops[i].Wnd && ((sw && &Tops[i].Win == sw) || (!sw && Tops[i].Win.Open && PtInRect(&Tops[i].Wnd->Rect, p.x, p.y)))) {
            PW32_WND w = W32WindowAt(Tops[i].Wnd, p, TRUE);
            return w ? w->Handle : NULL;
        }
    return NULL;
}
HWND WINAPI user32_ChildWindowFromPointEx(HWND h, POINT p, UINT Flags)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    RECT cr = { 0, 0, w->Client.right - w->Client.left, w->Client.bottom - w->Client.top };
    if (!PtInRect(&cr, p.x, p.y)) return NULL;
    for (PW32_WND c = w->FirstChild; c; c = c->Next) {
        if (c->Destroyed || !PtInRect(&c->Rect, p.x, p.y)) continue;
        if ((Flags & 1) && !(c->Style & WS_VISIBLE)) continue;     /* CWP_SKIPINVISIBLE */
        if ((Flags & 2) && (c->Style & WS_DISABLED)) continue;     /* CWP_SKIPDISABLED */
        return c->Handle;
    }
    return h;
}
HWND WINAPI user32_ChildWindowFromPoint(HWND h, POINT p) { return user32_ChildWindowFromPointEx(h, p, 0); }
HWND WINAPI user32_RealChildWindowFromPoint(HWND h, POINT p) { return user32_ChildWindowFromPointEx(h, p, 1); }

HWND WINAPI user32_GetParent(HWND h)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    if ((w->Style & WS_CHILD) && w->Parent) return w->Parent->Handle;
    return w->Owner ? w->Owner->Handle : NULL;
}
HWND WINAPI user32_GetAncestor(HWND h, UINT Flags)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    if (Flags == 1) return w->Parent && !IsTop(w) ? w->Parent->Handle : NULL;   /* GA_PARENT */
    PW32_WND t = W32TopOf(w);
    if (Flags == 3) while (t && t->Owner) t = W32TopOf(t->Owner);              /* GA_ROOTOWNER */
    return t ? t->Handle : NULL;
}
HWND WINAPI user32_SetParent(HWND h, HWND np)
{
    PW32_WND w = W32Wnd(h), p = np ? W32Wnd(np) : NULL;
    if (!w) return NULL;
    HWND old = w->Parent && !IsTop(w) ? w->Parent->Handle : NULL;
    if (!p || IsTop(w)) return old;                 /* making windows top level (or the reverse): not supported */
    RECT r = w->Rect;
    UnlinkChild(w);
    LinkChild(p, w, (PW32_WND)1);
    W32SetWindowRect(w, r, TRUE);
    return old;
}
BOOL WINAPI user32_IsChild(HWND hp, HWND h)
{
    PW32_WND p = W32WndNoErr(hp), w = W32WndNoErr(h);
    if (!p || !w) return FALSE;
    for (w = (w->Style & WS_CHILD) ? w->Parent : NULL; w; w = (w->Style & WS_CHILD) ? w->Parent : NULL) if (w == p) return TRUE;
    return FALSE;
}

/* top-level windows of every program, front first (by the shell's activity, roughly) */
static ULONG TopList(HWND *Out, ULONG Max)
{
    ULONG n = 0;
    if (Foreground && W32WndNoErr(Foreground)) Out[n++] = Foreground;
    for (ULONG i = WND_MAX - 1; i >= 1 && n < Max; i--) {
        PW32_WND w = Wnds[i];
        if (w && !w->Destroyed && IsTop(w) && w->Handle != Foreground) Out[n++] = w->Handle;
    }
    return n;
}

HWND WINAPI user32_GetWindow(HWND h, UINT Cmd)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    switch (Cmd) {
    case GW_CHILD: return w->FirstChild ? w->FirstChild->Handle : NULL;
    case GW_OWNER: return w->Owner ? w->Owner->Handle : NULL;
    case GW_HWNDNEXT: return w->Next && !IsTop(w) ? w->Next->Handle : NULL;
    case GW_HWNDPREV:
        if (IsTop(w) || !w->Parent) return NULL;
        for (PW32_WND c = w->Parent->FirstChild; c; c = c->Next) if (c->Next == w) return c->Handle;
        return NULL;
    case GW_HWNDFIRST:
        if (IsTop(w) || !w->Parent) return h;
        return w->Parent->FirstChild ? w->Parent->FirstChild->Handle : NULL;
    case GW_HWNDLAST:
        if (IsTop(w) || !w->Parent) return h;
        { PW32_WND c = w->Parent->FirstChild; while (c && c->Next) c = c->Next; return c ? c->Handle : NULL; }
    }
    return NULL;
}
HWND WINAPI user32_GetTopWindow(HWND h)
{
    if (!h) { HWND a[1]; return TopList(a, 1) ? a[0] : NULL; }
    PW32_WND w = W32Wnd(h);
    return w && w->FirstChild ? w->FirstChild->Handle : NULL;
}
HWND WINAPI user32_GetNextWindow(HWND h, UINT c) { return user32_GetWindow(h, c); }
HWND WINAPI user32_GetDesktopWindow(VOID) { return W32_DESKTOP_HWND; }
HWND WINAPI user32_GetShellWindow(VOID) { return NULL; }
HWND WINAPI user32_GetLastActivePopup(HWND h)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    PW32_THREAD t = w->Thread;
    PW32_WND a = t && t->Active ? W32WndNoErr(t->Active) : NULL;
    if (a && a->Owner == w) return a->Handle;
    return h;
}

typedef BOOL (CALLBACK *WNDENUMPROC)(HWND, LPARAM);
BOOL WINAPI user32_EnumWindows(WNDENUMPROC Fn, LPARAM lp)
{
    HWND *a = ExAllocatePoolWithTag(NonPagedPool, WND_MAX * sizeof(HWND), 'nW23');
    if (!a) return FALSE;
    ULONG n = TopList(a, WND_MAX);
    for (ULONG i = 0; i < n; i++) if (W32WndNoErr(a[i]) && !Fn(a[i], lp)) break;
    ExFreePool(a);
    return TRUE;
}
static VOID CollectChildren(PW32_WND w, HWND *a, ULONG *n, ULONG max)
{
    for (PW32_WND c = w->FirstChild; c && *n < max; c = c->Next) {
        a[(*n)++] = c->Handle;
        CollectChildren(c, a, n, max);
    }
}
BOOL WINAPI user32_EnumChildWindows(HWND h, WNDENUMPROC Fn, LPARAM lp)
{
    if (!h) return user32_EnumWindows(Fn, lp);
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    HWND *a = ExAllocatePoolWithTag(NonPagedPool, WND_MAX * sizeof(HWND), 'nW23');
    if (!a) return FALSE;
    ULONG n = 0;
    CollectChildren(w, a, &n, WND_MAX);
    for (ULONG i = 0; i < n; i++) if (W32WndNoErr(a[i]) && !Fn(a[i], lp)) break;
    ExFreePool(a);
    return TRUE;
}
BOOL WINAPI user32_EnumThreadWindows(DWORD Tid, WNDENUMPROC Fn, LPARAM lp)
{
    HWND *a = ExAllocatePoolWithTag(NonPagedPool, WND_MAX * sizeof(HWND), 'nW23');
    if (!a) return FALSE;
    ULONG n = TopList(a, WND_MAX), k = 0;
    for (ULONG i = 0; i < n; i++) { PW32_WND w = W32WndNoErr(a[i]); if (w && w->Thread && w->Thread->Tid == Tid) a[k++] = a[i]; }
    for (ULONG i = 0; i < k; i++) if (W32WndNoErr(a[i]) && !Fn(a[i], lp)) break;
    ExFreePool(a);
    return TRUE;
}
BOOL WINAPI user32_EnumDesktopWindows(HANDLE d, WNDENUMPROC Fn, LPARAM lp) { UNREFERENCED_PARAMETER(d); return user32_EnumWindows(Fn, lp); }

HWND WINAPI user32_FindWindowExW(HWND Parent, HWND After, LPCWSTR Class, LPCWSTR Title)
{
    HWND *a = ExAllocatePoolWithTag(NonPagedPool, WND_MAX * sizeof(HWND), 'nW23');
    if (!a) return NULL;
    ULONG n = 0;
    if (Parent && Parent != user32_GetDesktopWindow()) {
        PW32_WND p = W32Wnd(Parent);
        if (p) for (PW32_WND c = p->FirstChild; c && n < WND_MAX; c = c->Next) a[n++] = c->Handle;
    } else n = TopList(a, WND_MAX);
    BOOLEAN started = After == NULL;
    HWND found = NULL;
    for (ULONG i = 0; i < n && !found; i++) {
        if (!started) { if (a[i] == After) started = TRUE; continue; }
        PW32_WND w = W32WndNoErr(a[i]);
        if (!w) continue;
        if (Class && !NameIs(w->Class, Class)) continue;
        if (Title && _wcsicmp(Title, w->Text ? w->Text : L"")) continue;
        found = a[i];
    }
    ExFreePool(a);
    return found;
}
HWND WINAPI user32_FindWindowExA(HWND Parent, HWND After, LPCSTR Class, LPCSTR Title)
{
    WCHAR c[64], t[256];
    LPCWSTR cw = (LPCWSTR)Class;
    if (Class && (ULONG_PTR)Class >= 0x10000) { W32AtoW(c, 64, Class, -1); cw = c; }
    if (Title) W32AtoW(t, 256, Title, -1);
    return user32_FindWindowExW(Parent, After, cw, Title ? t : NULL);
}
HWND WINAPI user32_FindWindowW(LPCWSTR Class, LPCWSTR Title) { return user32_FindWindowExW(NULL, NULL, Class, Title); }
HWND WINAPI user32_FindWindowA(LPCSTR Class, LPCSTR Title) { return user32_FindWindowExA(NULL, NULL, Class, Title); }

DWORD WINAPI user32_GetWindowThreadProcessId(HWND h, LPDWORD Pid)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return 0;
    if (Pid) *Pid = w->Pid;
    return w->Thread ? w->Thread->Tid : 0;
}
BOOL WINAPI user32_IsWindow(HWND h) { PW32_WND w = W32WndNoErr(h); return w && !w->Destroyed; }
BOOL WINAPI user32_IsWindowVisible(HWND h) { PW32_WND w = W32WndNoErr(h); return w && W32IsVisible(w); }
BOOL WINAPI user32_IsWindowEnabled(HWND h) { PW32_WND w = W32WndNoErr(h); return w && !(w->Style & WS_DISABLED); }
BOOL WINAPI user32_IsIconic(HWND h) { PW32_WND w = W32WndNoErr(h); return w && (w->Style & WS_MINIMIZE); }
BOOL WINAPI user32_IsZoomed(HWND h) { PW32_WND w = W32WndNoErr(h); return w && (w->Style & WS_MAXIMIZE); }
BOOL WINAPI user32_IsWindowUnicode(HWND h) { PW32_WND w = W32WndNoErr(h); return w && w->Unicode; }
UINT WINAPI user32_GetWindowModuleFileNameW(HWND h, LPWSTR o, UINT n)
{
    DWORD WINAPI kernel32_GetModuleFileNameW(HMODULE, LPWSTR, DWORD);
    PW32_WND w = W32Wnd(h);
    return w ? kernel32_GetModuleFileNameW(w->Instance, o, n) : 0;
}
UINT WINAPI user32_GetWindowModuleFileNameA(HWND h, LPSTR o, UINT n)
{
    DWORD WINAPI kernel32_GetModuleFileNameA(HMODULE, LPSTR, DWORD);
    PW32_WND w = W32Wnd(h);
    return w ? kernel32_GetModuleFileNameA(w->Instance, o, n) : 0;
}

/* ------------------------------------------------------------ window longs */
static ULONG WndLongSize = sizeof(LONG);       /* the extra bytes Get/SetWindowLong(Ptr) touch (set per call) */
static LONG_PTR WndLong(PW32_WND w, int Index, BOOLEAN Set, LONG_PTR v, BOOLEAN Unicode)
{
    LONG_PTR old = 0;
    switch (Index) {
    case GWL_WNDPROC:
        old = (LONG_PTR)w->Proc;
        if (Set) { w->Proc = (WNDPROC)v; w->Unicode = Unicode || (ULONG_PTR)v >= MM_USER_LIMIT; }
        break;
    case GWL_HINSTANCE: old = (LONG_PTR)w->Instance; if (Set) w->Instance = (HINSTANCE)v; break;
    case GWL_HWNDPARENT:
        old = (LONG_PTR)((w->Style & WS_CHILD) && w->Parent ? w->Parent->Handle : w->Owner ? w->Owner->Handle : NULL);
        if (Set && !(w->Style & WS_CHILD)) { PW32_WND o = W32WndNoErr((HWND)v); w->Owner = o ? W32TopOf(o) : NULL; }
        break;
    case GWL_ID: old = (LONG_PTR)((w->Style & WS_CHILD) ? w->Id : (UINT_PTR)w->Menu); if (Set && (w->Style & WS_CHILD)) w->Id = (UINT_PTR)v; break;
    case GWL_USERDATA: old = w->UserData; if (Set) w->UserData = v; break;
    case GWL_STYLE: {
        old = w->Style;
        if (Set) {
            struct { DWORD Old, New; } ss = { w->Style, (DWORD)v };
            W32SendMessage(w, WM_STYLECHANGING, GWL_STYLE, (LPARAM)&ss, TRUE);
            DWORD keep = w->Style & (WS_VISIBLE | WS_CHILD);
            w->Style = (ss.New & ~(WS_VISIBLE | WS_CHILD)) | keep;
            if ((ss.New & WS_VISIBLE) != (keep & WS_VISIBLE)) {
                if (ss.New & WS_VISIBLE) w->Style |= WS_VISIBLE; else w->Style &= ~WS_VISIBLE;
                if (w->Parent && !IsTop(w)) W32InvalidateRect(w->Parent, &w->Rect, TRUE);
            }
            w->Enabled = !(w->Style & WS_DISABLED);
            if ((ss.Old ^ w->Style) & (WS_VSCROLL | WS_HSCROLL)) W32SetWindowRect(w, w->Rect, TRUE);
            if (w->Top) {
                w->Top->Win.FixedSize = !(w->Style & WS_THICKFRAME);
                if (w->Top->Win.Frameless != Frameless(w)) {
                    w->Top->Win.Frameless = Frameless(w);
                    W32SetWindowRect(w, w->Rect, TRUE);
                }
            }
            W32SendMessage(w, WM_STYLECHANGED, GWL_STYLE, (LPARAM)&ss, TRUE);
        }
        break;
    }
    case GWL_EXSTYLE: {
        old = w->ExStyle;
        if (Set) {
            struct { DWORD Old, New; } ss = { w->ExStyle, (DWORD)v };
            W32SendMessage(w, WM_STYLECHANGING, GWL_EXSTYLE, (LPARAM)&ss, TRUE);
            w->ExStyle = ss.New;
            W32SendMessage(w, WM_STYLECHANGED, GWL_EXSTYLE, (LPARAM)&ss, TRUE);
        }
        break;
    }
    default:
        if (Index >= 0 && (ULONG)Index + WndLongSize <= w->ExtraSize) {
            memcpy(&old, w->Extra + Index, WndLongSize);
            if (Set) memcpy(w->Extra + Index, &v, WndLongSize);
        } else {
            W32SetLastError(ERROR_INVALID_INDEX);
            return 0;
        }
    }
    return old;
}
LONG WINAPI user32_GetWindowLongW(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? (LONG)WndLong(w, i, FALSE, 0, TRUE) : 0; }
LONG WINAPI user32_GetWindowLongA(HWND h, int i) { PW32_WND w = W32Wnd(h); return w ? (LONG)WndLong(w, i, FALSE, 0, FALSE) : 0; }
LONG WINAPI user32_SetWindowLongW(HWND h, int i, LONG v) { PW32_WND w = W32Wnd(h); if (!w) return 0; W32SetLastError(0); return (LONG)WndLong(w, i, TRUE, v, TRUE); }
LONG WINAPI user32_SetWindowLongA(HWND h, int i, LONG v) { PW32_WND w = W32Wnd(h); if (!w) return 0; W32SetLastError(0); return (LONG)WndLong(w, i, TRUE, v, FALSE); }
#ifdef __x86_64__
/* 64-bit programs: the pointer-sized ones (on x86 they are the same functions, by macro) */
static LONG_PTR WndLongPtr(HWND h, int i, BOOLEAN Set, LONG_PTR v, BOOLEAN Unicode)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return 0;
    if (Set) W32SetLastError(0);
    WndLongSize = sizeof(LONG_PTR);
    LONG_PTR r = WndLong(w, i, Set, v, Unicode);
    WndLongSize = sizeof(LONG);
    return r;
}
LONG_PTR WINAPI user32_GetWindowLongPtrW(HWND h, int i) { return WndLongPtr(h, i, FALSE, 0, TRUE); }
LONG_PTR WINAPI user32_GetWindowLongPtrA(HWND h, int i) { return WndLongPtr(h, i, FALSE, 0, FALSE); }
LONG_PTR WINAPI user32_SetWindowLongPtrW(HWND h, int i, LONG_PTR v) { return WndLongPtr(h, i, TRUE, v, TRUE); }
LONG_PTR WINAPI user32_SetWindowLongPtrA(HWND h, int i, LONG_PTR v) { return WndLongPtr(h, i, TRUE, v, FALSE); }
#endif
WORD WINAPI user32_GetWindowWord(HWND h, int i)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return 0;
    if (i >= 0 && (ULONG)i + 2 <= w->ExtraSize) { WORD v; memcpy(&v, w->Extra + i, 2); return v; }
    return (WORD)WndLong(w, i, FALSE, 0, TRUE);
}
WORD WINAPI user32_SetWindowWord(HWND h, int i, WORD v)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return 0;
    if (i >= 0 && (ULONG)i + 2 <= w->ExtraSize) { WORD o; memcpy(&o, w->Extra + i, 2); memcpy(w->Extra + i, &v, 2); return o; }
    return (WORD)WndLong(w, i, TRUE, v, TRUE);
}

/* ------------------------------------------------------------ text */
VOID W32SetText(PW32_WND w, LPCWSTR Text)
{
    ULONG n = Text && (ULONG_PTR)Text >= 0x10000 ? (ULONG)wcslen(Text) : 0;
    PWCHAR t = ExAllocatePoolWithTag(NonPagedPool, (n + 1) * sizeof(WCHAR), 'tW23');
    if (!t) return;
    if (n) memcpy(t, Text, n * sizeof(WCHAR));
    t[n] = 0;
    if (w->Text) ExFreePool(w->Text);
    w->Text = t;
    w->TextLen = n;
    if (w->Top) SetTitle(w);
}

BOOL WINAPI user32_SetWindowTextW(HWND h, LPCWSTR s) { PW32_WND w = W32Wnd(h); return w ? (BOOL)W32SendMessage(w, WM_SETTEXT, 0, (LPARAM)s, TRUE) : FALSE; }
BOOL WINAPI user32_SetWindowTextA(HWND h, LPCSTR s) { PW32_WND w = W32Wnd(h); return w ? (BOOL)W32SendMessage(w, WM_SETTEXT, 0, (LPARAM)s, FALSE) : FALSE; }
int WINAPI user32_GetWindowTextW(HWND h, LPWSTR s, int n)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !s || n <= 0) return 0;
    s[0] = 0;
    return (int)W32SendMessage(w, WM_GETTEXT, n, (LPARAM)s, TRUE);
}
int WINAPI user32_GetWindowTextA(HWND h, LPSTR s, int n)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !s || n <= 0) return 0;
    s[0] = 0;
    return (int)W32SendMessage(w, WM_GETTEXT, n, (LPARAM)s, FALSE);
}
int WINAPI user32_GetWindowTextLengthW(HWND h) { PW32_WND w = W32Wnd(h); return w ? (int)W32SendMessage(w, WM_GETTEXTLENGTH, 0, 0, TRUE) : 0; }
int WINAPI user32_GetWindowTextLengthA(HWND h) { PW32_WND w = W32Wnd(h); return w ? (int)W32SendMessage(w, WM_GETTEXTLENGTH, 0, 0, FALSE) : 0; }
int WINAPI user32_InternalGetWindowText(HWND h, LPWSTR s, int n)
{
    PW32_WND w = W32Wnd(h);
    if (!w || n <= 0) return 0;
    wcsncpy(s, w->Text ? w->Text : L"", n - 1);
    s[n - 1] = 0;
    return (int)wcslen(s);
}

/* ------------------------------------------------------------ properties */
static BOOLEAN PropIs(LPCWSTR a, LPCWSTR b)
{
    if ((ULONG_PTR)a < 0x10000 || (ULONG_PTR)b < 0x10000) return a == b;
    return !_wcsicmp(a, b);
}
BOOL WINAPI user32_SetPropW(HWND h, LPCWSTR Name, HANDLE Data)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    int freeSlot = -1;
    for (int i = 0; i < 8; i++) {
        if (w->Props[i].Name && PropIs(w->Props[i].Name, Name)) { w->Props[i].Data = Data; return TRUE; }
        if (!w->Props[i].Name && freeSlot < 0) freeSlot = i;
    }
    if (freeSlot < 0) return FALSE;
    w->Props[freeSlot].Name = (ULONG_PTR)Name < 0x10000 ? Name : W32DupW(Name);
    w->Props[freeSlot].Data = Data;
    return TRUE;
}
HANDLE WINAPI user32_GetPropW(HWND h, LPCWSTR Name)
{
    PW32_WND w = W32WndNoErr(h);
    if (!w) return NULL;
    for (int i = 0; i < 8; i++) if (w->Props[i].Name && PropIs(w->Props[i].Name, Name)) return w->Props[i].Data;
    return NULL;
}
HANDLE WINAPI user32_RemovePropW(HWND h, LPCWSTR Name)
{
    PW32_WND w = W32WndNoErr(h);
    if (!w) return NULL;
    for (int i = 0; i < 8; i++)
        if (w->Props[i].Name && PropIs(w->Props[i].Name, Name)) {
            HANDLE d = w->Props[i].Data;
            if ((ULONG_PTR)w->Props[i].Name >= 0x10000) W32Free((PVOID)w->Props[i].Name);
            w->Props[i].Name = NULL;
            return d;
        }
    return NULL;
}
static LPCWSTR PropA(LPCSTR n, PWCHAR buf) { if ((ULONG_PTR)n < 0x10000) return (LPCWSTR)n; W32AtoW(buf, 128, n, -1); return buf; }
BOOL WINAPI user32_SetPropA(HWND h, LPCSTR n, HANDLE d) { WCHAR b[128]; return user32_SetPropW(h, PropA(n, b), d); }
HANDLE WINAPI user32_GetPropA(HWND h, LPCSTR n) { WCHAR b[128]; return user32_GetPropW(h, PropA(n, b)); }
HANDLE WINAPI user32_RemovePropA(HWND h, LPCSTR n) { WCHAR b[128]; return user32_RemovePropW(h, PropA(n, b)); }

/* ------------------------------------------------------------ showing */
VOID W32ShowWindow(PW32_WND w, int Cmd)
{
    BOOLEAN was = (w->Style & WS_VISIBLE) != 0;
    BOOLEAN show = Cmd != SW_HIDE;
    if (show != was) W32SendMessage(w, WM_SHOWWINDOW, show, 0, TRUE);
    if (!W32WndNoErr(w->Handle)) return;
    if (show) w->Style |= WS_VISIBLE; else w->Style &= ~WS_VISIBLE;
    if (w->Top) {
        W32_TOPWIN *t = w->Top;
        t->WantOpen = show;
        switch (Cmd) {
        case SW_SHOWMINIMIZED: case SW_MINIMIZE: case SW_SHOWMINNOACTIVE:
            t->WantMin = TRUE;
            w->Style |= WS_MINIMIZE;
            break;
        case SW_SHOWMAXIMIZED: {
            t->WantMin = FALSE;
            w->Style = (w->Style & ~WS_MINIMIZE) | WS_MAXIMIZE;
            /* maximized: the whole work area */
            RECT work = { 0, 0, Apxw.Width, Apxw.Height - TASKBAR_H };
            RECT in;
            FrameOf(w, &in);
            t->Win.Restore = t->Win.Rect;
            W32SetWindowRect(w, (RECT){ work.left, work.top, work.right, work.bottom }, TRUE);
            t->WantMax = TRUE;
            t->Win.Maximized = TRUE;
            LONG cw = w->Client.right - w->Client.left, ch = w->Client.bottom - w->Client.top;
            W32SendMessage(w, WM_SIZE, SIZE_MAXIMIZED, MAKELPARAM(cw, ch), TRUE);
            break;
        }
        case SW_RESTORE: case SW_SHOWNORMAL: case SW_SHOWDEFAULT:
            if (w->Style & WS_MINIMIZE) { w->Style &= ~WS_MINIMIZE; t->WantMin = FALSE; }
            if (Cmd == SW_RESTORE && (w->Style & WS_MAXIMIZE) && !RectEmpty(&t->Win.Restore)) {
                w->Style &= ~WS_MAXIMIZE;
                t->Win.Maximized = FALSE;
                t->WantMax = FALSE;
                W32SetWindowRect(w, t->Win.Restore, TRUE);
            }
            break;
        default: break;
        }
        ShWakeDesktop();
        if (show && Cmd != SW_SHOWNA && Cmd != SW_SHOWNOACTIVATE && Cmd != SW_SHOWMINNOACTIVE && Cmd != SW_MINIMIZE && !(w->Style & WS_MINIMIZE)) {
            t->WantFront = TRUE;
            W32Activate(w, TRUE);
        }
        if (!show && w->Thread && w->Thread->Active == w->Handle) {
            W32Activate(w, FALSE);
            if (w->Owner && W32IsVisible(w->Owner)) { W32Activate(w->Owner, TRUE); if (w->Owner->Top) w->Owner->Top->WantFront = TRUE; }
        }
        if (show && !was) W32InvalidateRect(w, NULL, TRUE);
    } else if (w->Parent) {
        if (show != was) {
            W32InvalidateRect(w->Parent, &w->Rect, TRUE);
            if (show) W32InvalidateRect(w, NULL, TRUE);
        }
        if (!show) {
            PW32_THREAD th = w->Thread;
            PW32_WND f = th && th->Focus ? W32WndNoErr(th->Focus) : NULL;
            for (PW32_WND p = f; p; p = IsTop(p) ? NULL : p->Parent) if (p == w) { W32SetFocus(w->Parent); break; }
        }
    }
    if (show != was && w->Created) {
        WINDOWPOS wp = { w->Handle, NULL, w->Rect.left, w->Rect.top, w->Rect.right - w->Rect.left, w->Rect.bottom - w->Rect.top,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW) };
        W32SendMessage(w, WM_WINDOWPOSCHANGED, 0, (LPARAM)&wp, TRUE);
    }
}

BOOL WINAPI user32_ShowWindow(HWND h, int Cmd)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    BOOL was = (w->Style & WS_VISIBLE) != 0;
    /* the first ShowWindow of the main window uses the way the program was started */
    W32ShowWindow(w, Cmd == SW_SHOWDEFAULT ? SW_SHOWNORMAL : Cmd);
    return was;
}
BOOL WINAPI user32_ShowWindowAsync(HWND h, int Cmd) { return user32_ShowWindow(h, Cmd); }
BOOL WINAPI user32_ShowOwnedPopups(HWND h, BOOL Show) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(Show); return TRUE; }
BOOL WINAPI user32_OpenIcon(HWND h) { return user32_ShowWindow(h, SW_RESTORE); }
BOOL WINAPI user32_CloseWindow(HWND h) { return user32_ShowWindow(h, SW_MINIMIZE); }
BOOL WINAPI user32_FlashWindow(HWND h, BOOL b) { UNREFERENCED_PARAMETER(h); return b; }
BOOL WINAPI user32_FlashWindowEx(PVOID f) { UNREFERENCED_PARAMETER(f); return TRUE; }
BOOL WINAPI user32_AnimateWindow(HWND h, DWORD t, DWORD f) { UNREFERENCED_PARAMETER(t); return user32_ShowWindow(h, (f & 0x10000) ? SW_HIDE : SW_SHOW) || TRUE; }
BOOL WINAPI user32_LockWindowUpdate(HWND h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI user32_BringWindowToTop(HWND h)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    if (IsTop(w)) { if (w->Top) { w->Top->WantFront = TRUE; ShWakeDesktop(); } W32Activate(w, TRUE); }
    else W32SetPos(w, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    return TRUE;
}
BOOL WINAPI user32_SetForegroundWindow(HWND h) { return user32_BringWindowToTop(h); }
HWND WINAPI user32_GetForegroundWindow(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    if (Foreground && W32WndNoErr(Foreground)) return Foreground;
    return t ? t->Active : NULL;
}
BOOL WINAPI user32_AllowSetForegroundWindow(DWORD p) { UNREFERENCED_PARAMETER(p); return TRUE; }
BOOL WINAPI user32_LockSetForegroundWindow(UINT c) { UNREFERENCED_PARAMETER(c); return TRUE; }
VOID WINAPI user32_SwitchToThisWindow(HWND h, BOOL a) { UNREFERENCED_PARAMETER(a); user32_BringWindowToTop(h); }

/* ------------------------------------------------------------ enabling */
BOOL WINAPI user32_EnableWindow(HWND h, BOOL Enable)
{
    PW32_WND w = W32Wnd(h);
    if (!w) return FALSE;
    BOOL wasDisabled = (w->Style & WS_DISABLED) != 0;
    if (Enable == wasDisabled) {
        if (Enable) w->Style &= ~WS_DISABLED; else w->Style |= WS_DISABLED;
        w->Enabled = Enable != 0;
        if (!Enable) {
            PW32_THREAD th = w->Thread;
            if (th && th->Focus == h) W32SetFocus(NULL);
            if (th && th->Capture == h) W32SetCapture(NULL);
        }
        W32SendMessage(w, WM_ENABLE, Enable, 0, TRUE);
        W32InvalidateRect(w, NULL, TRUE);
        ShWakeDesktop();
    }
    return wasDisabled;
}

/* ------------------------------------------------------------ focus and activation */
PW32_WND W32GetFocus(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    return t && t->Focus ? W32WndNoErr(t->Focus) : NULL;
}
PW32_WND W32GetActive(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    return t && t->Active ? W32WndNoErr(t->Active) : NULL;
}

VOID W32SetFocus(PW32_WND w)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t) return;
    if (w && w->Thread != t) t = w->Thread;
    HWND old = t->Focus;
    if (w && old == w->Handle) return;
    if (!w && !old) return;
    /* a window in another top-level window activates that first */
    if (w) {
        PW32_WND top = W32TopOf(w);
        if (top && t->Active != top->Handle) W32Activate(top, TRUE);
        if (t->Focus == w->Handle) return;
        old = t->Focus;
    }
    t->Focus = w ? w->Handle : NULL;
    PW32_WND o = old ? W32WndNoErr(old) : NULL;
    if (o) W32SendMessage(o, WM_KILLFOCUS, (WPARAM)(w ? w->Handle : NULL), 0, TRUE);
    if (w && W32WndNoErr(w->Handle) && t->Focus == w->Handle) W32SendMessage(w, WM_SETFOCUS, (WPARAM)old, 0, TRUE);
}

HWND WINAPI user32_SetFocus(HWND h)
{
    PW32_THREAD t = W32CurrentThread();
    HWND old = t ? t->Focus : NULL;
    if (!h) { W32SetFocus(NULL); return old; }
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    if (w->Style & WS_DISABLED) return NULL;
    W32SetFocus(w);
    return old;
}
HWND WINAPI user32_GetFocus(VOID) { PW32_WND w = W32GetFocus(); return w ? w->Handle : NULL; }

VOID W32Activate(PW32_WND Top, BOOLEAN On)
{
    if (!Top) return;
    PW32_THREAD t = Top->Thread;
    if (!t) return;
    HWND h = Top->Handle;
    if (On) {
        if (t->Active == h) return;
        HWND prev = t->Active;
        PW32_WND p = prev ? W32WndNoErr(prev) : NULL;
        t->Active = h;
        if (p) {
            W32SendMessage(p, WM_NCACTIVATE, FALSE, 0, TRUE);
            W32SendMessage(p, WM_ACTIVATE, WA_INACTIVE, (LPARAM)h, TRUE);
        } else W32SendMessage(Top, WM_ACTIVATEAPP, TRUE, 0, TRUE);
        if (!W32WndNoErr(h)) return;
        W32SendMessage(Top, WM_NCACTIVATE, TRUE, 0, TRUE);
        W32SendMessage(Top, WM_ACTIVATE, WA_ACTIVE, (LPARAM)prev, TRUE);
        if (Top->Top) { Top->Top->WantFront = TRUE; ShWakeDesktop(); }
    } else {
        if (t->Active != h) return;
        W32SendMessage(Top, WM_NCACTIVATE, FALSE, 0, TRUE);
        W32SendMessage(Top, WM_ACTIVATE, WA_INACTIVE, 0, TRUE);
        if (t->Active == h) t->Active = NULL;
        /* the focus goes with it */
        PW32_WND f = t->Focus ? W32WndNoErr(t->Focus) : NULL;
        if (f && W32TopOf(f) == Top) {
            t->Focus = NULL;
            W32SendMessage(f, WM_KILLFOCUS, 0, 0, TRUE);
        }
        if (W32WndNoErr(h)) W32SendMessage(Top, WM_ACTIVATEAPP, FALSE, 0, TRUE);
    }
}

HWND WINAPI user32_SetActiveWindow(HWND h)
{
    PW32_THREAD t = W32CurrentThread();
    HWND old = t ? t->Active : NULL;
    PW32_WND w = W32Wnd(h);
    if (!w) return NULL;
    W32Activate(W32TopOf(w), TRUE);
    return old;
}
HWND WINAPI user32_GetActiveWindow(VOID) { PW32_WND w = W32GetActive(); return w ? w->Handle : NULL; }

/* the shell activated or deactivated a top-level window (on its thread) */
VOID W32ShellActivate(PW32_WND w, BOOLEAN On)
{
    if (On) {
        W32Activate(w, TRUE);
        PW32_THREAD t = w->Thread;
        /* the focus comes back to the window if nothing in it has it */
        PW32_WND f = t && t->Focus ? W32WndNoErr(t->Focus) : NULL;
        if (!f || W32TopOf(f) != w) {
            if (w->Dialog && w->FocusChild && W32WndNoErr(w->FocusChild)) W32SetFocus(W32WndNoErr(w->FocusChild));
            else if (!f) W32SetFocus(w);
        }
    } else W32Activate(w, FALSE);
}

/* ------------------------------------------------------------ capture */
VOID W32SetCapture(PW32_WND w)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t) return;
    HWND old = t->Capture;
    t->Capture = w ? w->Handle : NULL;
    if (old && old != t->Capture) {
        PW32_WND o = W32WndNoErr(old);
        if (o) W32SendMessage(o, WM_CAPTURECHANGED, 0, (LPARAM)t->Capture, TRUE);
    }
}
PW32_WND W32GetCaptureWnd(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    return t && t->Capture ? W32WndNoErr(t->Capture) : NULL;
}
HWND WINAPI user32_SetCapture(HWND h)
{
    PW32_THREAD t = W32CurrentThread();
    HWND old = t ? t->Capture : NULL;
    W32SetCapture(W32WndNoErr(h));
    return old;
}
BOOL WINAPI user32_ReleaseCapture(VOID) { W32SetCapture(NULL); return TRUE; }
HWND WINAPI user32_GetCapture(VOID) { PW32_WND w = W32GetCaptureWnd(); return w ? w->Handle : NULL; }

/* ------------------------------------------------------------ menus on windows */
HMENU WINAPI user32_GetMenu(HWND h) { PW32_WND w = W32Wnd(h); return w && IsTop(w) ? w->Menu : NULL; }
BOOL WINAPI user32_SetMenu(HWND h, HMENU m)
{
    PW32_WND w = W32Wnd(h);
    if (!w || !IsTop(w)) return FALSE;
    w->Menu = m;
    /* the client area keeps its place on the screen; the window grows by the menu bar */
    W32SetWindowRect(w, w->Rect, TRUE);
    W32DrawMenuBar(w);
    return TRUE;
}

/* ------------------------------------------------------------ icons for the shell */
VOID W32SetTopIcon(PW32_WND w, HICON Icon)
{
    if (!w->Top || !Icon) return;
    PAPXIMAGE img = W32IconImage(Icon, 16);
    if (!img) return;
    w->Top->IconImage = img;
    w->Top->NeedIcon = TRUE;
    ShWakeDesktop();
}

VOID W32WndInitialize(VOID)
{
    ExInitializeFastMutex(&WndLock);
    ExInitializeFastMutex(&ClassLock);
}
