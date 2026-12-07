/*
 * wow64.c - 32-bit Windows programs on 64-bit ApexOS (WoW64).
 *
 * The Win32 subsystem is built twice: for x86-64 into the kernel (64-bit programs), and for x86
 * as W32WOW.DLL (\SystemRoot\SYSTEM32). 32-bit programs run with W32WOW.DLL in compatibility
 * mode: ring 0 like everything else, with a 32-bit code segment. Both kinds of code share the
 * low 4 GB, so pointers mean the same thing on both sides; what differs is the layout of the
 * structures the two sides share and the calling conventions.
 *
 * W32WOW.DLL imports what it needs from the kernel by name ("apexwow.dll"); each import is bound
 * to a small 32-bit stub that pushes the import's number and jumps far into 64-bit mode
 * (WowThunkEntry), where WowDispatch calls its converter (build64/gen/wowthunks.c, from
 * apexwin/wow64.spec, and the hand-written ones here). The other way, WowCall32 calls 32-bit
 * code: window callbacks, thread start routines, the fault hook.
 */
#ifdef __x86_64__
#include "w32/w32.h"
#include "wow/wowabi.h"

/* asm (apexwin/amd64/wow64.asm) */
ULONGLONG WowCall32(ULONG Fn, const ULONG *Args, ULONG Count);
VOID WowThunkEntry(VOID);
VOID WowReturn64(VOID);
ULONG WowReturnStub;                    /* the 32-bit code that jumps back into WowReturn64 */

_Static_assert(sizeof(KEVENT) == 24 && sizeof(KSEMAPHORE) == 32 && sizeof(KTIMER) == 64 && sizeof(FAST_MUTEX) == 48, "WoW64 layouts");
_Static_assert(__builtin_offsetof(KTIMER, Dpc) == 48 && __builtin_offsetof(FAST_MUTEX, Event) == 16, "WoW64 layouts");

static WOW_INFO *Wow;                   /* W32WOW.DLL, once loaded */
static PUCHAR WowImage, WowStubs;
static ULONG WowSize;
static FAST_MUTEX WowLoadLock;
static BOOLEAN WowLoadLockReady, WowFailed;
static LONG WowDisplayW, WowDisplayH;

#define P32(x)  ((ULONG)(ULONG_PTR)(x))
#define PTR(x)  ((PVOID)(ULONG_PTR)(x))

/* ------------------------------------------------------------ the 32 -> 64 dispatcher */
typedef struct { ULONGLONG Value, Pop; } WOW_RESULT;
static const WOW_IMPORT **WowFuncs;     /* stub number -> import */
static ULONG WowFuncCount;

WOW_RESULT WowDispatch(ULONG Index, PULONG Args)
{
    WOW_RESULT r = { 0, 0 };
    ULONG pop = 0;
    if (Index < WowFuncCount) r.Value = WowFuncs[Index]->Thunk(Args, &pop);
    r.Pop = pop;
    return r;
}

/* ------------------------------------------------------------ threads */
ULONG WowThreadShadow(PKTHREAD T)
{
    if (!T) return 0;
    WOW_KTHREAD *s = T->WowThread;
    if (!s) {
        s = ExAllocatePoolZero(NonPagedPool, sizeof(WOW_KTHREAD), 'tW46');
        if (!s) return 0;
        s->Real = P32(T);
        s->ThreadId = T->ThreadId;
        T->WowThread = s;
    }
    s->AddressSpace = P32(T->AddressSpace);
    s->StackBase = P32(T->StackBase);
    s->StackSize = T->StackSize;
    s->CycleTicks = T->CycleTicks;
    return P32(s);
}
PKTHREAD WowThreadReal(ULONG T32) { return T32 ? PTR(((WOW_KTHREAD *)PTR(T32))->Real) : NULL; }

typedef struct { ULONG Start, Context; } WOW_START;
static VOID WowThreadStart(PVOID Ctx)
{
    WOW_START s = *(WOW_START *)Ctx;
    ExFreePool(Ctx);
    WowThreadShadow(KeGetCurrentThread());
    WowCall32(s.Start, &s.Context, 1);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

ULONGLONG WowC_PsCreateSystemThread(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    WOW_START *s = ExAllocatePoolWithTag(NonPagedPool, sizeof(WOW_START), 'sW46');
    if (!s) return (ULONG)STATUS_INSUFFICIENT_RESOURCES;
    s->Start = a[1];
    s->Context = a[2];
    PKTHREAD k = NULL;
    NTSTATUS st = PsCreateSystemThread(&k, WowThreadStart, s, (CHAR)a[3], PTR(a[4]));
    if (!NT_SUCCESS(st)) { ExFreePool(s); return (ULONG)st; }
    if (a[0]) *(PULONG)PTR(a[0]) = WowThreadShadow(k);
    return (ULONG)st;
}
ULONGLONG WowC_PsTerminateSystemThread(PULONG a, PULONG Pop) { UNREFERENCED_PARAMETER(Pop); PsTerminateSystemThread(a[0]); }
ULONGLONG WowC_KeSetThreadTeb(PULONG a, PULONG Pop) { UNREFERENCED_PARAMETER(Pop); KeSetThreadTeb(PTR(a[0])); return 0; }

ULONGLONG WowC_KeWaitForMultipleObjects(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PVOID objs[MAXIMUM_WAIT_OBJECTS];
    ULONG n = MIN(a[0], (ULONG)MAXIMUM_WAIT_OBJECTS);
    PULONG o = PTR(a[1]);
    for (ULONG i = 0; i < n; i++) objs[i] = PTR(o[i]);
    return (ULONG)KeWaitForMultipleObjects(n, objs, a[2], a[3], (KPROCESSOR_MODE)a[4], (BOOLEAN)a[5], PTR(a[6]), NULL);
}

ULONGLONG WowC_WowDebugString(PULONG a, PULONG Pop) { UNREFERENCED_PARAMETER(Pop); DbgPrint("%s", (PCSTR)PTR(a[0])); return 0; }

/* ------------------------------------------------------------ files, devices, the network */
ULONGLONG WowC_IoGetDeviceObjectPointer(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PDEVICE_OBJECT d = NULL;
    NTSTATUS st = IoGetDeviceObjectPointer(PTR(a[0]), &d);
    if (a[1]) *(PULONG)PTR(a[1]) = P32(d);
    return (ULONG)st;
}
ULONGLONG WowC_IoSyncDeviceControl(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PVOID in = PTR(a[2]);
    AUD_PLAY_REQUEST rq;
    if (a[1] == IOCTL_AUD_PLAY_WAVE && in) {
        /* { PVOID WaveFile; ULONG Size; ULONG Volume } */
        PULONG r = in;
        rq.WaveFile = PTR(r[0]); rq.WaveFileSize = r[1]; rq.Volume = r[2];
        in = &rq;
        a[3] = sizeof(rq);
    }
    ULONG_PTR info = 0;
    NTSTATUS st = IoSyncDeviceControl(PTR(a[0]), a[1], in, a[3], PTR(a[4]), a[5], &info);
    if (a[6]) *(PULONG)PTR(a[6]) = (ULONG)info;
    return (ULONG)st;
}
ULONGLONG WowC_ZwCreateFile(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    HANDLE h = NULL;
    IO_STATUS_BLOCK io;
    memset(&io, 0, sizeof(io));
    NTSTATUS st = ZwCreateFile(&h, PTR(a[1]), a[2], a[3], a[4], a[5] ? &io : NULL);
    if (a[0]) *(PULONG)PTR(a[0]) = P32(h);
    if (a[5]) { PULONG o = PTR(a[5]); o[0] = (ULONG)io.Status; o[1] = (ULONG)io.Information; }
    return (ULONG)st;
}
ULONGLONG WowC_ZwOpenFile(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    HANDLE h = NULL;
    NTSTATUS st = ZwOpenFile(&h, PTR(a[1]), a[2]);
    if (a[0]) *(PULONG)PTR(a[0]) = P32(h);
    return (ULONG)st;
}
/* the information structures only differ in their padding at the end: a little more room */
ULONGLONG WowC_ZwQueryInformationFile(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    ULONG n = ALIGN_UP(a[2], 8) + 8;
    PUCHAR b = ExAllocatePoolZero(NonPagedPool, n, 'iW46');
    if (!b) return (ULONG)STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ZwQueryInformationFile(PTR(a[0]), b, n, a[3]);
    memcpy(PTR(a[1]), b, a[2]);
    ExFreePool(b);
    return (ULONG)st;
}
ULONGLONG WowC_ZwQueryVolumeInformationFile(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    ULONG n = ALIGN_UP(a[2], 8) + 8;
    PUCHAR b = ExAllocatePoolZero(NonPagedPool, n, 'iW46');
    if (!b) return (ULONG)STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS st = ZwQueryVolumeInformationFile(PTR(a[0]), b, n, a[3]);
    memcpy(PTR(a[1]), b, a[2]);
    ExFreePool(b);
    return (ULONG)st;
}
ULONGLONG WowC_ZwSetInformationFile(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PUCHAR in = PTR(a[1]);
    ULONG n = ALIGN_UP(a[2], 8) + 16;
    PUCHAR b = ExAllocatePoolZero(NonPagedPool, n, 'iW46');
    if (!b) return (ULONG)STATUS_INSUFFICIENT_RESOURCES;
    if (a[3] == FileRenameInformation) {
        /* { BOOLEAN Replace; HANDLE Root; ULONG Length; WCHAR Name[] }: the handle is 8 bytes here */
        FILE_RENAME_INFORMATION *r = (FILE_RENAME_INFORMATION *)b;
        r->ReplaceIfExists = in[0];
        r->RootDirectory = PTR(*(PULONG)(in + 4));
        r->FileNameLength = *(PULONG)(in + 8);
        ULONG len = MIN(r->FileNameLength, n - (ULONG)__builtin_offsetof(FILE_RENAME_INFORMATION, FileName) - 2);
        memcpy(r->FileName, in + 12, len);
    } else memcpy(b, in, a[2]);
    NTSTATUS st = ZwSetInformationFile(PTR(a[0]), b, n, a[3]);
    ExFreePool(b);
    return (ULONG)st;
}
ULONGLONG WowC_NetTcpConnect(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PNET_SOCKET s = NULL;
    NTSTATUS st = NetTcpConnect(a[0], (USHORT)a[1], a[2], &s);
    if (a[3]) *(PULONG)PTR(a[3]) = P32(s);
    return (ULONG)st;
}

/* ------------------------------------------------------------ surfaces and pictures */
VOID WowSurfIn(PSURFACE S, ULONG S32)
{
    memset(S, 0, sizeof(*S));
    SURFACE32 *p = PTR(S32);
    if (!p) return;
    S->Width = p->Width; S->Height = p->Height; S->Stride = p->Stride;
    S->Bits = PTR(p->Bits);
    S->Clip = p->Clip;
}
VOID WowSurfOut(PSURFACE S, ULONG S32) { SURFACE32 *p = PTR(S32); if (p) p->Clip = S->Clip; }

PAPXIMAGE WowImageIn(PAPXIMAGE Out, ULONG I32)
{
    APXIMAGE32 *p = PTR(I32);
    if (!p) return NULL;
    Out->Width = p->Width; Out->Height = p->Height; Out->HotX = p->HotX; Out->HotY = p->HotY;
    Out->Bits = PTR(p->Bits);
    return Out;
}

/* the 32-bit surface, then the 64-bit one it describes */
typedef struct { SURFACE32 S; PSURFACE Real; } WOW_SURFACE;
ULONGLONG WowC_GdiCreateSurface(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    PSURFACE s = GdiCreateSurface((LONG)a[0], (LONG)a[1]);
    if (!s) return 0;
    WOW_SURFACE *w = ExAllocatePoolZero(NonPagedPool, sizeof(WOW_SURFACE), 'sW46');
    if (!w) { GdiFreeSurface(s); return 0; }
    w->S.Width = s->Width; w->S.Height = s->Height; w->S.Stride = s->Stride;
    w->S.Bits = P32(s->Bits);
    w->S.Clip = s->Clip;
    w->Real = s;
    return P32(w);
}
ULONGLONG WowC_GdiFreeSurface(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    WOW_SURFACE *w = PTR(a[0]);
    if (!w) return 0;
    GdiFreeSurface(w->Real);
    ExFreePool(w);
    return 0;
}

ULONGLONG WowC_ShDecodePictureData(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    ApxImageInfo i;
    memset(&i, 0, sizeof(i));
    BOOLEAN ok = ShDecodePictureData(PTR(a[0]), a[1], &i);
    APXIMAGEINFO32 *o = PTR(a[2]);
    if (o) { o->Width = i.Width; o->Height = i.Height; o->Frames = i.Frames; o->Pixels = P32(i.Pixels); o->Delays = P32(i.Delays); }
    return ok;
}
ULONGLONG WowC_ShFreePicture(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    APXIMAGEINFO32 *o = PTR(a[0]);
    if (!o) return 0;
    ApxImageInfo i = { o->Width, o->Height, o->Frames, PTR(o->Pixels), PTR(o->Delays) };
    ShFreePicture(&i);
    o->Pixels = o->Delays = 0;
    return 0;
}

/* ------------------------------------------------------------ windows */
/* A 32-bit program's shell window has a 64-bit copy the shell works with. Before 32-bit code
   runs (a callback) the shell's changes go to the 32-bit window; afterwards, and around every
   shell call the 32-bit side makes, the other way. */
#define WOWWIN_MAGIC 0x4E495757
typedef struct _WOWWIN {
    SHWINDOW W;
    ULONG Magic;
    ULONG W32;
    APXIMAGE Icon;
} WOWWIN;
static WOWWIN *Ww(PSHWINDOW w) { return CONTAINING_RECORD(w, WOWWIN, W); }

/* a window that isn't a 32-bit program's (a message box owned by one, say): a stand-in the
   32-bit side can hold, whose WowShadow has the real window with the low bit set */
#define FOREIGN 1u
static SHWINDOW32 *WowForeign[64];
static ULONG WowForeignNext;
static ULONG WowWin32Of(PSHWINDOW w)
{
    if (!w) return 0;
    for (ULONG i = 0; i < WowForeignNext && i < ARRAYSIZE(WowForeign); i++)
        if (WowForeign[i] && (WowForeign[i]->WowShadow & ~FOREIGN) == P32(w)) return P32(WowForeign[i]);
    /* is it one of ours? */
    WOWWIN *x = Ww(w);
    if (x->Magic == WOWWIN_MAGIC) return x->W32;
    SHWINDOW32 *f = ExAllocatePoolZero(NonPagedPool, sizeof(SHWINDOW32), 'fW46');
    if (!f) return 0;
    f->WowShadow = P32(w) | FOREIGN;
    ULONG slot = WowForeignNext++ % ARRAYSIZE(WowForeign);
    WowForeign[slot] = f;                       /* (the oldest is let go: it may still be referred to) */
    return P32(f);
}

static VOID WowPaint(PSHWINDOW w, PSURFACE s, RECT c);
static int WowHitTest(PSHWINDOW w, LONG x, LONG y, RECT c);
static VOID WowClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl);
static VOID WowDrag(PSHWINDOW w, int id, LONG x, LONG y, DRAG_PHASE Phase);
static VOID WowKey(PSHWINDOW w, PKEY_EVENT k);
static VOID WowWheel(PSHWINDOW w, LONG Delta);
static VOID WowTick(PSHWINDOW w);
static VOID WowOpened(PSHWINDOW w);
static VOID WowContextMenu(PSHWINDOW w, int id, LONG x, LONG y);
static VOID WowMenuCommand(PSHWINDOW w, int Command);
static BOOLEAN WowQueryClose(PSHWINDOW w);

static PSHWINDOW ShadowOf(ULONG W32, BOOLEAN Sync);

/* 32 -> 64: everything */
static VOID WinTo64(WOWWIN *x)
{
    SHWINDOW32 *s = PTR(x->W32);
    SHWINDOW *w = &x->W;
    w->Title = PTR(s->Title);
    w->Icon = WowImageIn(&x->Icon, s->Icon);
    w->Rect = s->Rect;
    w->MinW = s->MinW; w->MinH = s->MinH;
    w->Open = s->Open; w->Minimized = s->Minimized; w->Maximized = s->Maximized; w->Snapped = s->Snapped;
    w->FixedSize = s->FixedSize; w->Dialog = s->Dialog; w->Frameless = s->Frameless;
    w->Owner = ShadowOf(s->Owner, FALSE);
    w->ModalChild = ShadowOf(s->ModalChild, FALSE);
    w->Restore = s->Restore;
    w->Hot = s->Hot; w->Pressed = s->Pressed;
    w->Paint = s->Paint ? WowPaint : NULL;
    w->NoDarkFilter = TRUE;
    w->HitTest = s->HitTest ? WowHitTest : NULL;
    w->Click = s->Click ? WowClick : NULL;
    w->Drag = s->Drag ? WowDrag : NULL;
    w->Key = s->Key ? WowKey : NULL;
    w->Wheel = s->Wheel ? WowWheel : NULL;
    w->Tick = s->Tick ? WowTick : NULL;
    w->Opened = s->Opened ? WowOpened : NULL;
    w->ContextMenu = s->ContextMenu ? WowContextMenu : NULL;
    w->MenuCommand = s->MenuCommand ? WowMenuCommand : NULL;
    w->QueryClose = s->QueryClose ? WowQueryClose : NULL;
    w->Elevated = s->Elevated; w->WantKeyUp = s->WantKeyUp;
    memcpy(w->ElevTitle, s->ElevTitle, sizeof(w->ElevTitle));
}

/* 64 -> 32: what the shell changes */
static VOID WinTo32(WOWWIN *x)
{
    SHWINDOW32 *s = PTR(x->W32);
    SHWINDOW *w = &x->W;
    s->Rect = w->Rect;
    s->Open = w->Open; s->Minimized = w->Minimized; s->Maximized = w->Maximized; s->Snapped = w->Snapped;
    s->Restore = w->Restore;
    s->Hot = w->Hot; s->Pressed = w->Pressed;
    s->ModalChild = WowWin32Of(w->ModalChild);
}

static PSHWINDOW ShadowOf(ULONG W32, BOOLEAN Sync)
{
    SHWINDOW32 *s = PTR(W32);
    if (!s) return NULL;
    if (s->WowShadow & FOREIGN) return PTR(s->WowShadow & ~FOREIGN);
    WOWWIN *x = PTR(s->WowShadow);
    if (!x || x->Magic != WOWWIN_MAGIC || x->W32 != W32) {
        x = ExAllocatePoolZero(NonPagedPool, sizeof(WOWWIN), 'wW46');
        if (!x) return NULL;
        x->Magic = WOWWIN_MAGIC;
        x->W32 = W32;
        s->WowShadow = P32(x);
        Sync = TRUE;
    }
    if (Sync) WinTo64(x);
    return &x->W;
}

PSHWINDOW WowWin64(ULONG W32) { return ShadowOf(W32, TRUE); }
VOID WowWinBack(ULONG W32)
{
    SHWINDOW32 *s = PTR(W32);
    if (!s || (s->WowShadow & FOREIGN) || !s->WowShadow) return;
    WOWWIN *x = PTR(s->WowShadow);
    if (x->Magic == WOWWIN_MAGIC) WinTo32(x);
}

static ULONG CallWin(WOWWIN *x, ULONG Fn, ULONG *Args, ULONG Count)
{
    WinTo32(x);
    ULONG r = (ULONG)WowCall32(Fn, Args, Count);
    WinTo64(x);
    return r;
}
#define S32(x) ((SHWINDOW32 *)PTR((x)->W32))

static VOID WowPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    WOWWIN *x = Ww(w);
    SURFACE32 t = { s->Width, s->Height, s->Stride, P32(s->Bits), s->Clip };
    ULONG a[6] = { x->W32, P32(&t), c.left, c.top, c.right, c.bottom };
    CallWin(x, S32(x)->Paint, a, 6);
    s->Clip = t.Clip;
}
static int WowHitTest(PSHWINDOW w, LONG X, LONG Y, RECT c)
{
    WOWWIN *x = Ww(w);
    ULONG a[7] = { x->W32, X, Y, c.left, c.top, c.right, c.bottom };
    return (int)CallWin(x, S32(x)->HitTest, a, 7);
}
static VOID WowClick(PSHWINDOW w, int id, LONG X, LONG Y, BOOLEAN Dbl)
{
    WOWWIN *x = Ww(w);
    ULONG a[5] = { x->W32, id, X, Y, Dbl };
    CallWin(x, S32(x)->Click, a, 5);
}
static VOID WowDrag(PSHWINDOW w, int id, LONG X, LONG Y, DRAG_PHASE Phase)
{
    WOWWIN *x = Ww(w);
    ULONG a[5] = { x->W32, id, X, Y, Phase };
    CallWin(x, S32(x)->Drag, a, 5);
}
static VOID WowKey(PSHWINDOW w, PKEY_EVENT k)
{
    WOWWIN *x = Ww(w);
    KEY_EVENT copy = *k;
    ULONG a[2] = { x->W32, P32(&copy) };
    CallWin(x, S32(x)->Key, a, 2);
}
static VOID WowWheel(PSHWINDOW w, LONG Delta) { WOWWIN *x = Ww(w); ULONG a[2] = { x->W32, Delta }; CallWin(x, S32(x)->Wheel, a, 2); }
static VOID WowTick(PSHWINDOW w) { WOWWIN *x = Ww(w); ULONG a[1] = { x->W32 }; CallWin(x, S32(x)->Tick, a, 1); }
static VOID WowOpened(PSHWINDOW w) { WOWWIN *x = Ww(w); ULONG a[1] = { x->W32 }; CallWin(x, S32(x)->Opened, a, 1); }
static VOID WowContextMenu(PSHWINDOW w, int id, LONG X, LONG Y)
{
    WOWWIN *x = Ww(w);
    ULONG a[4] = { x->W32, id, X, Y };
    CallWin(x, S32(x)->ContextMenu, a, 4);
}
static VOID WowMenuCommand(PSHWINDOW w, int Command) { WOWWIN *x = Ww(w); ULONG a[2] = { x->W32, Command }; CallWin(x, S32(x)->MenuCommand, a, 2); }
static BOOLEAN WowQueryClose(PSHWINDOW w) { WOWWIN *x = Ww(w); ULONG a[1] = { x->W32 }; return (BOOLEAN)CallWin(x, S32(x)->QueryClose, a, 1); }

ULONGLONG WowC_ShWindowAtPoint(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    BOOLEAN in = FALSE;
    PSHWINDOW w = ShWindowAtPoint((LONG)a[0], (LONG)a[1], &in);
    if (a[2]) *(PBOOLEAN)PTR(a[2]) = in;
    return WowWin32Of(w);
}

/* popup menus: the items, with their submenus, copied (kept until the next menu) */
static SH_MENU_ITEM *WowMenuCopy;
static SH_MENU_ITEM *CopyMenu(const SH_MENU_ITEM32 *In, ULONG Count, SH_MENU_ITEM **Pool, ULONG *Left)
{
    if (Count > *Left) return NULL;
    SH_MENU_ITEM *o = *Pool;
    *Pool += Count;
    *Left -= Count;
    for (ULONG i = 0; i < Count; i++) {
        o[i].Text = PTR(In[i].Text);
        o[i].Command = In[i].Command;
        o[i].Disabled = In[i].Disabled;
        o[i].Checked = In[i].Checked;
        o[i].Radio = In[i].Radio;
        o[i].Bold = In[i].Bold;
        o[i].SubCount = In[i].SubCount;
        o[i].Sub = In[i].Sub ? CopyMenu(PTR(In[i].Sub), In[i].SubCount, Pool, Left) : NULL;
        if (!o[i].Sub) o[i].SubCount = 0;
    }
    return o;
}
ULONGLONG WowC_ShShowPopupMenu(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    if (WowMenuCopy) ExFreePool(WowMenuCopy);
    ULONG left = 512;
    WowMenuCopy = ExAllocatePoolZero(NonPagedPool, left * sizeof(SH_MENU_ITEM), 'mW46');
    if (!WowMenuCopy) return 0;
    SH_MENU_ITEM *pool = WowMenuCopy;
    SH_MENU_ITEM *items = CopyMenu(PTR(a[1]), a[2], &pool, &left);
    PSHWINDOW owner = WowWin64(a[0]);
    ShShowPopupMenu(owner, items, items ? a[2] : 0, (LONG)a[3], (LONG)a[4]);
    WowWinBack(a[0]);
    return 0;
}

/* dialogs that answer later: their callbacks go back to 32-bit code */
typedef struct { ULONG Fn, Ctx; } WOW_CB;
static WOW_CB *NewCb(ULONG Fn, ULONG Ctx)
{
    WOW_CB *c = ExAllocatePoolWithTag(NonPagedPool, sizeof(WOW_CB), 'cW46');
    if (c) { c->Fn = Fn; c->Ctx = Ctx; }
    return c;
}
static VOID MsgBoxDone(PVOID Ctx, int Button)
{
    WOW_CB *c = Ctx;
    ULONG a[2] = { c->Ctx, Button };
    if (c->Fn) WowCall32(c->Fn, a, 2);
    ExFreePool(c);
}
ULONGLONG WowC_ShMessageBox(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    /* (Owner, Title, Text, Icon, Buttons, Count, Default, Cancel, Callback, Context) */
    PCSTR buttons[8];
    int n = MIN((int)a[5], 8);
    PULONG b = PTR(a[4]);
    for (int i = 0; i < n; i++) buttons[i] = b ? PTR(b[i]) : NULL;
    WOW_CB *c = NewCb(a[8], a[9]);
    PSHWINDOW owner = WowWin64(a[0]);
    ShMessageBox(owner, PTR(a[1]), PTR(a[2]), a[3], b ? buttons : NULL, n, (int)a[6], (int)a[7], c ? MsgBoxDone : NULL, c);
    WowWinBack(a[0]);
    return 0;
}
static VOID FileDlgDone(PVOID Ctx, PCWSTR Path)
{
    WOW_CB *c = Ctx;
    PWCHAR copy = NULL;
    if (Path) {
        /* the path may be in the dialog's own memory: a copy 32-bit code can reach */
        SIZE_T n = (wcslen(Path) + 1) * sizeof(WCHAR);
        copy = ExAllocatePoolWithTag(NonPagedPool, n, 'pW46');
        if (copy) memcpy(copy, Path, n);
    }
    ULONG a[2] = { c->Ctx, P32(copy) };
    if (c->Fn) WowCall32(c->Fn, a, 2);
    if (copy) ExFreePool(copy);
    ExFreePool(c);
}
ULONGLONG WowC_ShFileDialogEx(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    /* (Owner, Save, Title, Folder, Name, DefaultExt, Hint, Callback, Context) */
    WOW_CB *c = NewCb(a[7], a[8]);
    PSHWINDOW owner = WowWin64(a[0]);
    ShFileDialogEx(owner, (BOOLEAN)a[1], PTR(a[2]), PTR(a[3]), PTR(a[4]), PTR(a[5]), PTR(a[6]), c ? FileDlgDone : NULL, c);
    WowWinBack(a[0]);
    return 0;
}
static VOID InputDone(PVOID Ctx, PCSTR Text, BOOLEAN Checked)
{
    WOW_CB *c = Ctx;
    PCHAR copy = NULL;
    if (Text) { SIZE_T n = strlen(Text) + 1; copy = ExAllocatePoolWithTag(NonPagedPool, n, 'pW46'); if (copy) memcpy(copy, Text, n); }
    ULONG a[3] = { c->Ctx, P32(copy), Checked };
    if (c->Fn) WowCall32(c->Fn, a, 3);
    if (copy) ExFreePool(copy);
    ExFreePool(c);
}
static VOID PrintDlgDone(PVOID Ctx, LONG Printer)
{
    WOW_CB *c = Ctx;
    ULONG a[2] = { c->Ctx, (ULONG)Printer };
    if (c->Fn) WowCall32(c->Fn, a, 2);
    ExFreePool(c);
}
ULONGLONG WowC_ShPrintDialog(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    /* (Owner, Title, Callback, Context) - Milestone 38 */
    WOW_CB *c = NewCb(a[2], a[3]);
    PSHWINDOW owner = WowWin64(a[0]);
    ShPrintDialog(owner, PTR(a[1]), c ? PrintDlgDone : NULL, c);
    WowWinBack(a[0]);
    return 0;
}
ULONGLONG WowC_ShInputBox(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    /* (Owner, Title, Prompt, Initial, OkText, CheckText, Checked, Callback, Context) */
    WOW_CB *c = NewCb(a[7], a[8]);
    PSHWINDOW owner = WowWin64(a[0]);
    ShInputBox(owner, PTR(a[1]), PTR(a[2]), PTR(a[3]), PTR(a[4]), PTR(a[5]), (BOOLEAN)a[6], c ? InputDone : NULL, c);
    WowWinBack(a[0]);
    return 0;
}

/* a 32-bit program starts a 64-bit one */
NTSTATUS W32StartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);
ULONGLONG WowC_WowStartNative(PULONG a, PULONG Pop)
{
    UNREFERENCED_PARAMETER(Pop);
    ULONG pid = 0;
    NTSTATUS st = W32StartProcess(PTR(a[0]), PTR(a[1]), PTR(a[2]), (BOOLEAN)a[3], &pid, (BOOLEAN)a[5]);
    if (a[4]) *(PULONG)PTR(a[4]) = pid;
    return (ULONG)st;
}

/* ------------------------------------------------------------ loading W32WOW.DLL */
#pragma pack(push, 1)
typedef struct { USHORT e_magic; USHORT pad[29]; LONG e_lfanew; } DOS_HDR;
typedef struct { USHORT Machine, NumberOfSections; ULONG TimeDateStamp, PointerToSymbolTable, NumberOfSymbols;
                 USHORT SizeOfOptionalHeader, Characteristics; } FILE_HDR;
typedef struct { ULONG VirtualAddress, Size; } DATA_DIR;
typedef struct {
    USHORT Magic; UCHAR MajorLinker, MinorLinker; ULONG SizeOfCode, SizeOfInitializedData, SizeOfUninitializedData,
    AddressOfEntryPoint, BaseOfCode, BaseOfData, ImageBase, SectionAlignment, FileAlignment;
    USHORT MajorOs, MinorOs, MajorImage, MinorImage, MajorSubsystem, MinorSubsystem;
    ULONG Win32Version, SizeOfImage, SizeOfHeaders, CheckSum; USHORT Subsystem, DllCharacteristics;
    ULONG SizeOfStackReserve, SizeOfStackCommit, SizeOfHeapReserve, SizeOfHeapCommit, LoaderFlags, NumberOfRvaAndSizes;
    DATA_DIR Dir[16];
} OPT_HDR32;
typedef struct { CHAR Name[8]; ULONG VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData, PointerToRelocations,
                 PointerToLinenumbers; USHORT NumberOfRelocations, NumberOfLinenumbers; ULONG Characteristics; } SECTION_HDR;
typedef struct { ULONG OriginalFirstThunk, TimeDateStamp, ForwarderChain, Name, FirstThunk; } IMPORT_DESC;
#pragma pack(pop)

static BOOLEAN InImage(ULONG Rva, ULONG Len, ULONG Size) { return Rva < Size && Len <= Size - Rva; }

static const WOW_IMPORT *FindImport(PCSTR Name)
{
    for (ULONG i = 0; i < WowImportCount; i++) if (!strcmp(WowImports[i].Name, Name)) return &WowImports[i];
    return NULL;
}

static BOOLEAN WowLoad(VOID)
{
    PUCHAR file = NULL;
    ULONG size = 0;
    if (!NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\SYSTEM32\\W32WOW.DLL", (PVOID *)&file, &size))) {
        DbgPrint("WoW64: \\SystemRoot\\SYSTEM32\\W32WOW.DLL couldn't be read\n");
        return FALSE;
    }
#define LFAIL(m) do { DbgPrint("WoW64: W32WOW.DLL: %s\n", m); ExFreePool(file); return FALSE; } while (0)
    DOS_HDR *dos = (DOS_HDR *)file;
    if (size < 0x200 || dos->e_magic != 0x5A4D || memcmp(file + dos->e_lfanew, "PE\0\0", 4)) LFAIL("not a PE file");
    FILE_HDR *fh = (FILE_HDR *)(file + dos->e_lfanew + 4);
    OPT_HDR32 *oh = (OPT_HDR32 *)(fh + 1);
    if (fh->Machine != 0x14C || oh->Magic != 0x10B) LFAIL("not an x86 image");
    ULONG imageSize = ALIGN_UP(oh->SizeOfImage, PAGE_SIZE);
    PUCHAR raw = MiAllocatePages(BYTES_TO_PAGES(imageSize));
    if (!raw) LFAIL("no memory");
    memset(raw, 0, imageSize);
    memcpy(raw, file, MIN(oh->SizeOfHeaders, imageSize));
    SECTION_HDR *sec = (SECTION_HDR *)((PUCHAR)oh + fh->SizeOfOptionalHeader);
    for (USHORT i = 0; i < fh->NumberOfSections; i++) {
        ULONG vs = sec[i].VirtualSize ? sec[i].VirtualSize : sec[i].SizeOfRawData;
        ULONG n = MIN(sec[i].SizeOfRawData, vs);
        if (!InImage(sec[i].VirtualAddress, vs, imageSize)) LFAIL("damaged");
        if (n && sec[i].PointerToRawData + n <= size) memcpy(raw + sec[i].VirtualAddress, file + sec[i].PointerToRawData, n);
    }
    /* it runs where the pool put it */
    LONG delta = (LONG)(P32(raw) - oh->ImageBase);
    DATA_DIR rd = oh->Dir[5];
    if (delta && InImage(rd.VirtualAddress, rd.Size, imageSize)) {
        PUCHAR p = raw + rd.VirtualAddress, end = p + rd.Size;
        while (p + 8 <= end) {
            ULONG page = *(PULONG)p, blk = *(PULONG)(p + 4);
            if (blk < 8 || p + blk > end) break;
            PUSHORT e = (PUSHORT)(p + 8);
            for (ULONG k = 0; k < (blk - 8) / 2; k++) {
                USHORT t = e[k] >> 12, off = e[k] & 0xFFF;
                if (t == 3 && InImage(page + off, 4, imageSize)) *(PLONG)(raw + page + off) += delta;
            }
            p += blk;
        }
    }
    /* imports: every function gets a stub, every variable its kernel address */
    WowFuncs = ExAllocatePoolZero(NonPagedPool, WowImportCount * sizeof(PVOID), 'fW46');
    WowStubs = MiAllocatePages(BYTES_TO_PAGES(WowImportCount * 16 + 64));
    if (!WowFuncs || !WowStubs) LFAIL("no memory");
    /* the way back from 32-bit code that WowCall32 called: jmp far 08:WowReturn64 */
    PUCHAR back = WowStubs;
    back[0] = 0xEA; *(PULONG)(back + 1) = P32(WowReturn64); *(PUSHORT)(back + 5) = 0x08;
    WowReturnStub = P32(back);
    PUCHAR next = WowStubs + 16;
    DATA_DIR id = oh->Dir[1];
    for (IMPORT_DESC *d = (IMPORT_DESC *)(raw + id.VirtualAddress); id.Size && d->Name; d++) {
        PULONG names = (PULONG)(raw + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        PULONG iat = (PULONG)(raw + d->FirstThunk);
        for (ULONG k = 0; names[k]; k++) {
            PCSTR fn = (PCSTR)(raw + names[k] + 2);
            const WOW_IMPORT *imp = (names[k] & 0x80000000u) ? NULL : FindImport(fn);
            if (!imp) { DbgPrint("WoW64: W32WOW.DLL imports %s, which the kernel doesn't have\n", fn); LFAIL("missing import"); }
            if (imp->Data) { iat[k] = P32(imp->Data); continue; }
            /* push imm32 n; jmp far 08:WowThunkEntry */
            ULONG n = WowFuncCount++;
            WowFuncs[n] = imp;
            next[0] = 0x68; *(PULONG)(next + 1) = n;
            next[5] = 0xEA; *(PULONG)(next + 6) = P32(WowThunkEntry); *(PUSHORT)(next + 10) = 0x08;
            iat[k] = P32(next);
            next += 16;
        }
    }
    ExFreePool(file);
#undef LFAIL
    WowImage = raw;
    WowSize = imageSize;
    ULONG args[2] = { P32(raw), imageSize };
    Wow = PTR((ULONG)WowCall32(P32(raw) + oh->AddressOfEntryPoint, args, 2));
    if (!Wow || Wow->Magic != WOW_MAGIC) { Wow = NULL; DbgPrint("WoW64: W32WOW.DLL didn't start\n"); return FALSE; }
    DbgPrint("WoW64: W32WOW.DLL at %p (%u KB), %u functions from the kernel\n", raw, imageSize / 1024, WowFuncCount);
    return TRUE;
}

static VOID WowSyncDisplay(VOID)
{
    if (!Wow || (WowDisplayW == Apxw.Width && WowDisplayH == Apxw.Height)) return;
    WowDisplayW = Apxw.Width;
    WowDisplayH = Apxw.Height;
    ULONG a[5] = { Apxw.Width, Apxw.Height, P32(Apxw.FontUi), P32(Apxw.FontMono), P32(Apxw.FontUiBold) };
    WowCall32(Wow->SetDisplay, a, 5);
}

static BOOLEAN WowFaultHandler(PKTRAP_FRAME Tf, ULONG Code, ULONG Address);
static VOID WowClockHook(PKTRAP_FRAME Tf);
extern BOOLEAN (*KiWowFaultHandler)(PKTRAP_FRAME Frame, ULONG Code, ULONG Address);
extern VOID (*KiWowClockHook)(PKTRAP_FRAME Frame);

static BOOLEAN WowEnsure(VOID)
{
    if (Wow) return TRUE;
    KiWowFaultHandler = WowFaultHandler;
    KiWowClockHook = WowClockHook;
    if (WowFailed) return FALSE;
    if (!WowLoadLockReady) { ExInitializeFastMutex(&WowLoadLock); WowLoadLockReady = TRUE; }
    ExAcquireFastMutex(&WowLoadLock);
    if (!Wow && !WowFailed && !WowLoad()) WowFailed = TRUE;
    ExReleaseFastMutex(&WowLoadLock);
    WowSyncDisplay();
    return Wow != NULL;
}

/* ------------------------------------------------------------ what the rest of the kernel calls */
NTSTATUS WowStartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors)
{
    if (!WowEnsure()) {
        if (ShowErrors) ShErrorBox(NULL, "Program Error", "This is a 32-bit program, and the part of 64-bit ApexOS 2003 that runs them "
                                   "(W32WOW.DLL) couldn't be started.");
        return STATUS_NOT_SUPPORTED;
    }
    ULONG pid = 0;
    ULONG a[6] = { P32(Path), P32(CommandLine), P32(Directory), Elevated, P32(&pid), ShowErrors };
    NTSTATUS st = (NTSTATUS)WowCall32(Wow->StartProcess, a, 6);
    if (Pid) *Pid = pid;
    return st;
}

VOID WowDesktopTick(VOID)
{
    if (!Wow) return;
    WowSyncDisplay();
    WowCall32(Wow->DesktopTick, NULL, 0);
}

BOOLEAN WowShellMouse(PMOUSE_INPUT_DATA m, LONG X, LONG Y, BOOLEAN Free)
{
    if (!Wow || !*(PBOOLEAN)PTR(Wow->Ready)) return FALSE;
    MOUSE_INPUT_DATA copy = *m;
    ULONG a[4] = { P32(&copy), X, Y, Free };
    return (BOOLEAN)WowCall32(Wow->ShellMouse, a, 4);
}

int WowTrayCount(VOID) { return Wow ? (int)(ULONG)WowCall32(Wow->TrayCount, NULL, 0) : 0; }
VOID WowTrayDraw(PSURFACE s, int n, RECT r)
{
    if (!Wow) return;
    SURFACE32 t = { s->Width, s->Height, s->Stride, P32(s->Bits), s->Clip };
    ULONG a[6] = { P32(&t), n, r.left, r.top, r.right, r.bottom };
    WowCall32(Wow->TrayDraw, a, 6);
    s->Clip = t.Clip;
}
VOID WowTrayMouse(int n, UINT Msg) { if (Wow) { ULONG a[2] = { n, Msg }; WowCall32(Wow->TrayMouse, a, 2); } }

/* faults in 32-bit code (kernel/ke/interrupt.c): the x86 Win32 subsystem's handler, on an x86 trap frame */
static BOOLEAN WowFaultHandler(PKTRAP_FRAME Tf, ULONG Code, ULONG Address)
{
    if (!Wow || Tf->SegCs != WOW_CS32 || KeGetCurrentThread()->PxThread) return FALSE;   /* not a POSIX program's */
    KTRAP_FRAME32 f;
    f.Gs = (ULONG)Tf->Gs; f.Fs = (ULONG)Tf->Fs; f.Es = (ULONG)Tf->Es; f.Ds = (ULONG)Tf->Ds;
    f.Edi = (ULONG)Tf->Rdi; f.Esi = (ULONG)Tf->Rsi; f.Ebp = (ULONG)Tf->Rbp; f.TempEsp = 0;
    f.Ebx = (ULONG)Tf->Rbx; f.Edx = (ULONG)Tf->Rdx; f.Ecx = (ULONG)Tf->Rcx; f.Eax = (ULONG)Tf->Rax;
    f.Vector = (ULONG)Tf->Vector; f.ErrorCode = (ULONG)Tf->ErrorCode;
    f.Eip = (ULONG)Tf->Rip; f.SegCs = 0x08; f.EFlags = (ULONG)Tf->EFlags;
    f.HardwareEsp = (ULONG)Tf->Rsp; f.HardwareSegSs = 0x10;
    BOOLEAN kernelCode = f.Eip >= P32(WowImage) && f.Eip < P32(WowImage) + WowSize;
    ULONG a[4] = { P32(&f), Code, Address, kernelCode };
    BOOLEAN r = (BOOLEAN)WowCall32(Wow->Fault, a, 4);
    if (r) {
        Tf->Rip = f.Eip;
        Tf->EFlags = f.EFlags;
        Tf->Rsp = f.HardwareEsp;
        Tf->Rax = f.Eax; Tf->Rcx = f.Ecx; Tf->Rdx = f.Edx; Tf->Rbx = f.Ebx;
        Tf->Rsi = f.Esi; Tf->Rdi = f.Edi; Tf->Rbp = f.Ebp;
    }
    return r;
}
static VOID WowClockHook(PKTRAP_FRAME Tf)
{
    if (!Wow || Tf->SegCs != WOW_CS32 || KeGetCurrentThread()->PxThread) return;
    KTRAP_FRAME32 f;
    memset(&f, 0, sizeof(f));
    f.Eip = (ULONG)Tf->Rip; f.EFlags = (ULONG)Tf->EFlags; f.HardwareEsp = (ULONG)Tf->Rsp; f.SegCs = 0x08;
    ULONG a[1] = { P32(&f) };
    WowCall32(Wow->Clock, a, 1);
    Tf->Rip = f.Eip;
    Tf->EFlags = f.EFlags;
}

#endif
