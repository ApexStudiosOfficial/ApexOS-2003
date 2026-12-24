/*
 * k32sys.c - kernel32: memory, processes and threads, synchronization, time, the
 * environment, modules and resources, errors, versions.
 */
#include "w32.h"
#include "../appcompat.h"

/* ------------------------------------------------------------ heaps */
HANDLE WINAPI kernel32_GetProcessHeap(VOID) { PW32_PROCESS P = W32CurrentProcess(); return P ? P->ProcessHeap : NULL; }
HANDLE WINAPI kernel32_HeapCreate(DWORD Flags, SIZE_T Initial, SIZE_T Max) { return W32HeapCreate(W32CurrentProcess(), Flags, Initial, Max); }
BOOL WINAPI kernel32_HeapDestroy(HANDLE h) { return W32HeapDestroy(h); }
LPVOID WINAPI kernel32_HeapAlloc(HANDLE h, DWORD Flags, SIZE_T n) { return W32HeapAlloc(h, Flags, n); }
LPVOID WINAPI kernel32_HeapReAlloc(HANDLE h, DWORD Flags, LPVOID p, SIZE_T n) { return W32HeapReAlloc(h, Flags, p, n); }
BOOL WINAPI kernel32_HeapFree(HANDLE h, DWORD Flags, LPVOID p) { return W32HeapFree(h, Flags, p); }
SIZE_T WINAPI kernel32_HeapSize(HANDLE h, DWORD Flags, LPCVOID p) { return W32HeapSize(h, Flags, p); }
BOOL WINAPI kernel32_HeapValidate(HANDLE h, DWORD Flags, LPCVOID p) { UNREFERENCED_PARAMETER(Flags); return W32HeapValid(h, p); }
SIZE_T WINAPI kernel32_HeapCompact(HANDLE h, DWORD Flags) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(Flags); return 0x100000; }
BOOL WINAPI kernel32_HeapLock(HANDLE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI kernel32_HeapUnlock(HANDLE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI kernel32_HeapWalk(HANDLE h, PVOID e) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(e); W32SetLastError(ERROR_NO_MORE_ITEMS); return FALSE; }
BOOL WINAPI kernel32_HeapSetInformation(HANDLE h, int c, PVOID i, SIZE_T n) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(i); UNREFERENCED_PARAMETER(n); return TRUE; }
DWORD WINAPI kernel32_GetProcessHeaps(DWORD n, PHANDLE heaps)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (n && heaps && P) heaps[0] = P->ProcessHeap;
    return 1;
}
PVOID WINAPI ntdll_RtlAllocateHeap(HANDLE h, ULONG f, SIZE_T n) { return W32HeapAlloc(h, f, n); }
BOOL WINAPI ntdll_RtlFreeHeap(HANDLE h, ULONG f, PVOID p) { return W32HeapFree(h, f, p); }
PVOID WINAPI ntdll_RtlReAllocateHeap(HANDLE h, ULONG f, PVOID p, SIZE_T n) { return W32HeapReAlloc(h, f, p, n); }
SIZE_T WINAPI ntdll_RtlSizeHeap(HANDLE h, ULONG f, PVOID p) { return W32HeapSize(h, f, p); }

/* ------------------------------------------------------------ virtual memory */
typedef struct { PVOID BaseAddress, AllocationBase; DWORD AllocationProtect; SIZE_T RegionSize; DWORD State, Protect, Type; } MEMORY_BASIC_INFORMATION;

LPVOID WINAPI kernel32_VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect)
{
    if (!(Type & (MEM_RESERVE | MEM_COMMIT))) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    /* committing without reserving, at an address nobody has reserved: reserve it too */
    if ((Type & MEM_COMMIT) && !(Type & MEM_RESERVE)) {
        if (!Address) Type |= MEM_RESERVE;
        else {
            ULONG b, ab, sz, st, pr, ty;
            if (!W32VirtualQuery((ULONG)Address, &b, &ab, &sz, &st, &pr, &ty) || st == MEM_FREE) Type |= MEM_RESERVE;
        }
    }
    return W32VirtualAlloc(W32CurrentProcess(), (ULONG)Address, Size, Type & (MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN), Protect);
}
BOOL WINAPI kernel32_VirtualFree(LPVOID Address, SIZE_T Size, DWORD Type) { return W32VirtualFree(W32CurrentProcess(), (ULONG)Address, Size, Type); }
BOOL WINAPI kernel32_VirtualProtect(LPVOID Address, SIZE_T Size, DWORD New, PDWORD Old)
{
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(New);
    if (Old) *Old = PAGE_EXECUTE_READWRITE;
    if (!W32IsMapped((ULONG)Address, 1)) { W32SetLastError(ERROR_INVALID_ADDRESS); return FALSE; }
    return TRUE;
}
SIZE_T WINAPI kernel32_VirtualQuery(LPCVOID Address, MEMORY_BASIC_INFORMATION *Info, SIZE_T Len)
{
    if (Len < sizeof(MEMORY_BASIC_INFORMATION)) { W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    ULONG b, ab, sz, st, pr, ty;
    if ((ULONG)Address >= MM_USER_LIMIT) { W32SetLastError(ERROR_INVALID_PARAMETER); return 0; }
    W32VirtualQuery((ULONG)Address, &b, &ab, &sz, &st, &pr, &ty);
    Info->BaseAddress = (PVOID)b;
    Info->AllocationBase = (PVOID)ab;
    Info->AllocationProtect = PAGE_EXECUTE_READWRITE;
    Info->RegionSize = sz;
    Info->State = st;
    Info->Protect = pr;
    Info->Type = ty;
    return sizeof(MEMORY_BASIC_INFORMATION);
}
LPVOID WINAPI kernel32_VirtualAllocEx(HANDLE p, LPVOID a, SIZE_T s, DWORD t, DWORD pr) { UNREFERENCED_PARAMETER(p); return kernel32_VirtualAlloc(a, s, t, pr); }
BOOL WINAPI kernel32_VirtualFreeEx(HANDLE p, LPVOID a, SIZE_T s, DWORD t) { UNREFERENCED_PARAMETER(p); return kernel32_VirtualFree(a, s, t); }
BOOL WINAPI kernel32_VirtualProtectEx(HANDLE p, LPVOID a, SIZE_T s, DWORD n, PDWORD o) { UNREFERENCED_PARAMETER(p); return kernel32_VirtualProtect(a, s, n, o); }
SIZE_T WINAPI kernel32_VirtualQueryEx(HANDLE p, LPCVOID a, MEMORY_BASIC_INFORMATION *i, SIZE_T l) { UNREFERENCED_PARAMETER(p); return kernel32_VirtualQuery(a, i, l); }
BOOL WINAPI kernel32_VirtualLock(LPVOID a, SIZE_T s) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(s); return TRUE; }
BOOL WINAPI kernel32_VirtualUnlock(LPVOID a, SIZE_T s) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(s); return TRUE; }
BOOL WINAPI kernel32_FlushInstructionCache(HANDLE p, LPCVOID a, SIZE_T s) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(s); return TRUE; }
BOOL WINAPI kernel32_ReadProcessMemory(HANDLE p, LPCVOID a, LPVOID b, SIZE_T n, SIZE_T *got)
{
    UNREFERENCED_PARAMETER(p);
    if (!W32IsMapped((ULONG)a, n)) { W32SetLastError(ERROR_NOACCESS); return FALSE; }
    memcpy(b, a, n);
    if (got) *got = n;
    return TRUE;
}
BOOL WINAPI kernel32_WriteProcessMemory(HANDLE p, LPVOID a, LPCVOID b, SIZE_T n, SIZE_T *done)
{
    UNREFERENCED_PARAMETER(p);
    if (!W32IsMapped((ULONG)a, n)) { W32SetLastError(ERROR_NOACCESS); return FALSE; }
    memcpy(a, b, n);
    if (done) *done = n;
    return TRUE;
}

BOOL WINAPI kernel32_IsBadReadPtr(LPCVOID p, UINT_PTR n) { return n && !W32IsMapped((ULONG)p, n); }
BOOL WINAPI kernel32_IsBadWritePtr(LPVOID p, UINT_PTR n) { return n && !W32IsMapped((ULONG)p, n); }
BOOL WINAPI kernel32_IsBadHugeReadPtr(LPCVOID p, UINT_PTR n) { return n && !W32IsMapped((ULONG)p, n); }
BOOL WINAPI kernel32_IsBadHugeWritePtr(LPVOID p, UINT_PTR n) { return n && !W32IsMapped((ULONG)p, n); }
BOOL WINAPI kernel32_IsBadCodePtr(PVOID p) { return !W32IsMapped((ULONG)p, 1); }
BOOL WINAPI kernel32_IsBadStringPtrA(LPCSTR s, UINT_PTR max)
{
    for (UINT_PTR i = 0; i < max; i++) {
        if (((ULONG)(s + i) & 0xFFF) == 0 || i == 0) if (!W32IsMapped((ULONG)(s + i), 1)) return TRUE;
        if (!s[i]) return FALSE;
    }
    return FALSE;
}
BOOL WINAPI kernel32_IsBadStringPtrW(LPCWSTR s, UINT_PTR max)
{
    for (UINT_PTR i = 0; i < max; i++) {
        if (((ULONG)(s + i) & 0xFFE) == 0 || i == 0) if (!W32IsMapped((ULONG)(s + i), 2)) return TRUE;
        if (!s[i]) return FALSE;
    }
    return FALSE;
}

VOID WINAPI kernel32_RtlMoveMemory(PVOID d, const VOID *s, SIZE_T n) { memmove(d, s, n); }
VOID WINAPI kernel32_RtlZeroMemory(PVOID d, SIZE_T n) { memset(d, 0, n); }
VOID WINAPI kernel32_RtlFillMemory(PVOID d, SIZE_T n, BYTE c) { memset(d, c, n); }
VOID WINAPI ntdll_RtlMoveMemory(PVOID d, const VOID *s, SIZE_T n) { memmove(d, s, n); }
VOID WINAPI ntdll_RtlZeroMemory(PVOID d, SIZE_T n) { memset(d, 0, n); }
VOID WINAPI ntdll_RtlFillMemory(PVOID d, SIZE_T n, BYTE c) { memset(d, c, n); }

/* ------------------------------------------------------------ Global / Local (the old moveable memory) */
#define GMEM_FIXED          0x0000
#define GMEM_MOVEABLE       0x0002
#define GMEM_ZEROINIT       0x0040
#define GMEM_MODIFY         0x0080
#define GMEM_DISCARDABLE    0x0100
#define GMEM_DISCARDED      0x4000
#define GMEM_INVALID_HANDLE 0x8000
typedef struct { ULONG Magic; PVOID Ptr; ULONG Lock, Flags, Size; } MOVEABLE;
#define MOVE_MAGIC 0x4D454D47

static MOVEABLE *Moveable(HGLOBAL h)
{
    if (((ULONG)h & 7) != 4) return NULL;
    MOVEABLE *m = (MOVEABLE *)((ULONG)h - 4);
    if (!W32IsMapped((ULONG)m, sizeof(*m)) || m->Magic != MOVE_MAGIC) return NULL;
    return m;
}

HGLOBAL WINAPI kernel32_GlobalAlloc(UINT Flags, SIZE_T Size)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    ULONG hf = (Flags & GMEM_ZEROINIT) ? HEAP_ZERO_MEMORY : 0;
    if (!(Flags & GMEM_MOVEABLE)) return W32HeapAlloc(P->ProcessHeap, hf, Size ? Size : 1);
    MOVEABLE *m = W32HeapAlloc(P->ProcessHeap, HEAP_ZERO_MEMORY, sizeof(MOVEABLE) + 4);
    if (!m) return NULL;
    m->Magic = MOVE_MAGIC;
    m->Flags = Flags;
    m->Size = Size;
    m->Ptr = W32HeapAlloc(P->ProcessHeap, hf, Size ? Size : 1);
    if (!m->Ptr) { W32HeapFree(P->ProcessHeap, 0, m); return NULL; }
    return (HGLOBAL)((ULONG)m + 4);
}
LPVOID WINAPI kernel32_GlobalLock(HGLOBAL h)
{
    MOVEABLE *m = Moveable(h);
    if (m) { m->Lock++; return m->Ptr; }
    return h;
}
BOOL WINAPI kernel32_GlobalUnlock(HGLOBAL h)
{
    MOVEABLE *m = Moveable(h);
    if (m && m->Lock) m->Lock--;
    W32SetLastError(0);
    return m ? m->Lock != 0 : FALSE;
}
HGLOBAL WINAPI kernel32_GlobalHandle(LPCVOID p)
{
    /* a moveable block's handle, found from its pointer: rare; a fixed block is its own handle */
    return (HGLOBAL)p;
}
SIZE_T WINAPI kernel32_GlobalSize(HGLOBAL h)
{
    PW32_PROCESS P = W32CurrentProcess();
    MOVEABLE *m = Moveable(h);
    if (m) return m->Size;
    ULONG s = P ? W32HeapSize(P->ProcessHeap, 0, h) : 0;
    return s == (ULONG)-1 ? 0 : s;
}
UINT WINAPI kernel32_GlobalFlags(HGLOBAL h) { MOVEABLE *m = Moveable(h); return m ? (m->Lock & 0xFF) : 0; }
HGLOBAL WINAPI kernel32_GlobalFree(HGLOBAL h)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!h || !P) return NULL;
    MOVEABLE *m = Moveable(h);
    if (m) {
        W32HeapFree(P->ProcessHeap, 0, m->Ptr);
        m->Magic = 0;
        W32HeapFree(P->ProcessHeap, 0, m);
        return NULL;
    }
    return W32HeapFree(P->ProcessHeap, 0, h) ? NULL : h;
}
HGLOBAL WINAPI kernel32_GlobalReAlloc(HGLOBAL h, SIZE_T Size, UINT Flags)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    ULONG hf = (Flags & GMEM_ZEROINIT) ? HEAP_ZERO_MEMORY : 0;
    MOVEABLE *m = Moveable(h);
    if (Flags & GMEM_MODIFY) return h;
    if (m) {
        PVOID n = W32HeapReAlloc(P->ProcessHeap, hf, m->Ptr, Size ? Size : 1);
        if (!n) return NULL;
        m->Ptr = n;
        m->Size = Size;
        return h;
    }
    if (!h) return kernel32_GlobalAlloc(Flags, Size);
    return W32HeapReAlloc(P->ProcessHeap, hf | ((Flags & GMEM_MOVEABLE) ? 0 : HEAP_REALLOC_IN_PLACE_ONLY), h, Size ? Size : 1) ?:
           ((Flags & GMEM_MOVEABLE) ? NULL : W32HeapReAlloc(P->ProcessHeap, hf, h, Size ? Size : 1));
}
SIZE_T WINAPI kernel32_GlobalCompact(DWORD n) { UNREFERENCED_PARAMETER(n); return 0x1000000; }
VOID WINAPI kernel32_GlobalFix(HGLOBAL h) { kernel32_GlobalLock(h); }
VOID WINAPI kernel32_GlobalUnfix(HGLOBAL h) { kernel32_GlobalUnlock(h); }
BOOL WINAPI kernel32_GlobalUnWire(HGLOBAL h) { return kernel32_GlobalUnlock(h); }
LPVOID WINAPI kernel32_GlobalWire(HGLOBAL h) { return kernel32_GlobalLock(h); }
HLOCAL WINAPI kernel32_LocalAlloc(UINT f, SIZE_T n) { return kernel32_GlobalAlloc(f, n); }
LPVOID WINAPI kernel32_LocalLock(HLOCAL h) { return kernel32_GlobalLock(h); }
BOOL WINAPI kernel32_LocalUnlock(HLOCAL h) { return kernel32_GlobalUnlock(h); }
HLOCAL WINAPI kernel32_LocalFree(HLOCAL h) { return kernel32_GlobalFree(h); }
HLOCAL WINAPI kernel32_LocalReAlloc(HLOCAL h, SIZE_T n, UINT f) { return kernel32_GlobalReAlloc(h, n, f); }
SIZE_T WINAPI kernel32_LocalSize(HLOCAL h) { return kernel32_GlobalSize(h); }
UINT WINAPI kernel32_LocalFlags(HLOCAL h) { return kernel32_GlobalFlags(h); }
HLOCAL WINAPI kernel32_LocalHandle(LPCVOID p) { return (HLOCAL)p; }
SIZE_T WINAPI kernel32_LocalCompact(UINT n) { UNREFERENCED_PARAMETER(n); return 0x1000000; }
SIZE_T WINAPI kernel32_LocalShrink(HLOCAL h, UINT n) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(n); return 0x10000; }

typedef struct { DWORD dwLength, dwMemoryLoad; SIZE_T dwTotalPhys, dwAvailPhys, dwTotalPageFile, dwAvailPageFile, dwTotalVirtual, dwAvailVirtual; } MEMORYSTATUS;
typedef struct { DWORD dwLength, dwMemoryLoad; DWORDLONG ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual; } MEMORYSTATUSEX;
VOID WINAPI kernel32_GlobalMemoryStatus(MEMORYSTATUS *m)
{
    ULONG total = MmStatistics.TotalPages * PAGE_SIZE, free = MmStatistics.FreePages * PAGE_SIZE;
    m->dwLength = sizeof(*m);
    m->dwMemoryLoad = total ? 100 - (ULONG)((ULONGLONG)free * 100 / total) : 50;
    m->dwTotalPhys = total; m->dwAvailPhys = free;
    m->dwTotalPageFile = total; m->dwAvailPageFile = free;
    m->dwTotalVirtual = 0x7FFE0000; m->dwAvailVirtual = 0x60000000;
}
BOOL WINAPI kernel32_GlobalMemoryStatusEx(MEMORYSTATUSEX *m)
{
    MEMORYSTATUS s;
    kernel32_GlobalMemoryStatus(&s);
    m->dwMemoryLoad = s.dwMemoryLoad;
    m->ullTotalPhys = s.dwTotalPhys; m->ullAvailPhys = s.dwAvailPhys;
    m->ullTotalPageFile = s.dwTotalPageFile; m->ullAvailPageFile = s.dwAvailPageFile;
    m->ullTotalVirtual = s.dwTotalVirtual; m->ullAvailVirtual = s.dwAvailVirtual; m->ullAvailExtendedVirtual = 0;
    return TRUE;
}

typedef struct {
    WORD wProcessorArchitecture, wReserved; DWORD dwPageSize; LPVOID lpMinimumApplicationAddress, lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask; DWORD dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity;
    WORD wProcessorLevel, wProcessorRevision;
} SYSTEM_INFO;
VOID WINAPI kernel32_GetSystemInfo(SYSTEM_INFO *si)
{
    memset(si, 0, sizeof(*si));
    si->dwPageSize = PAGE_SIZE;
    si->lpMinimumApplicationAddress = (PVOID)0x10000;
    si->lpMaximumApplicationAddress = (PVOID)0x7FFEFFFF;
    si->dwActiveProcessorMask = 1;
    si->dwNumberOfProcessors = 1;
#ifdef __x86_64__
    si->wProcessorArchitecture = 9;             /* PROCESSOR_ARCHITECTURE_AMD64 */
    si->dwProcessorType = 8664;
    si->lpMaximumApplicationAddress = (PVOID)0x7FFEFFFF;
#else
    si->dwProcessorType = 586;
#endif
    si->dwAllocationGranularity = 0x10000;
    si->wProcessorLevel = 6;
    si->wProcessorRevision = 0x0F0B;
}
VOID WINAPI kernel32_GetNativeSystemInfo(SYSTEM_INFO *si)
{
    kernel32_GetSystemInfo(si);
#ifdef APEX_WOW64
    si->wProcessorArchitecture = 9;             /* a 32-bit program on 64-bit ApexOS: the machine is AMD64 */
    si->dwProcessorType = 8664;
#endif
}
BOOL WINAPI kernel32_IsProcessorFeaturePresent(DWORD f)
{
    switch (f) {
    case 0: case 1: return FALSE;           /* FP errata */
    case 2: return TRUE;                    /* compare-exchange */
    case 3: return TRUE;                    /* MMX */
    case 6: return KeSseEnabled;            /* SSE */
    case 8: return TRUE;                    /* RDTSC */
    case 10: return KeSseEnabled;           /* SSE2 */
    case 12: return FALSE;                  /* NX */
    }
    return FALSE;
}
#ifdef APEX_WOW64
BOOL WINAPI kernel32_IsWow64Process(HANDLE h, PBOOL w) { UNREFERENCED_PARAMETER(h); if (w) *w = TRUE; return TRUE; }
#else
BOOL WINAPI kernel32_IsWow64Process(HANDLE h, PBOOL w) { UNREFERENCED_PARAMETER(h); if (w) *w = FALSE; return TRUE; }
#endif
SIZE_T WINAPI kernel32_GetLargePageMinimum(VOID) { return 0x400000; }

/* ------------------------------------------------------------ processes and threads */
#define CURRENT_PROCESS ((HANDLE)(LONG_PTR)-1)
#define CURRENT_THREAD  ((HANDLE)(LONG_PTR)-2)
HANDLE WINAPI kernel32_GetCurrentProcess(VOID) { return CURRENT_PROCESS; }
HANDLE WINAPI kernel32_GetCurrentThread(VOID) { return CURRENT_THREAD; }
DWORD WINAPI kernel32_GetCurrentProcessId(VOID) { PW32_PROCESS P = W32CurrentProcess(); return P ? P->Pid : 0; }
DWORD WINAPI kernel32_GetCurrentThreadId(VOID) { PW32_THREAD t = W32CurrentThread(); return t ? t->Tid : KeGetCurrentThread()->ThreadId; }
DWORD WINAPI kernel32_GetCurrentProcessorNumber(VOID) { return 0; }
VOID WINAPI kernel32_ExitProcess(UINT Code) { W32ExitProcess(Code); }
VOID WINAPI kernel32_ExitThread(DWORD Code) { W32ExitThread(Code); }
VOID WINAPI kernel32_FatalExit(int Code) { W32ExitProcess(Code); }
VOID WINAPI kernel32_FatalAppExitA(UINT a, LPCSTR m) { UNREFERENCED_PARAMETER(a); CHAR t[200]; _snprintf(t, sizeof(t), "it reported a fatal error: %s", m ? m : ""); W32Crash(t); }
VOID WINAPI kernel32_FatalAppExitW(UINT a, LPCWSTR m) { CHAR s[160]; W32WtoA(s, sizeof(s), m, -1); kernel32_FatalAppExitA(a, s); }

static PW32_THREAD ThreadFromHandle(HANDLE h, PW32_OBJECT *Obj)
{
    *Obj = NULL;
    if (h == CURRENT_THREAD) return W32CurrentThread();
    PW32_OBJECT o = W32Ref(h, W32H_THREAD);
    if (!o) return NULL;
    *Obj = o;
    return o->Thread.T;
}

static HANDLE ThreadHandle(PW32_THREAD t)
{
    PW32_OBJECT o = W32NewObject(W32H_THREAD);
    if (!o) return NULL;
    o->Thread.T = t;
    return W32NewHandle(o);
}

#define CREATE_SUSPENDED 0x4
HANDLE WINAPI kernel32_CreateThread(LPSECURITY_ATTRIBUTES sa, SIZE_T Stack, PVOID Start, LPVOID Param, DWORD Flags, LPDWORD Tid)
{
    UNREFERENCED_PARAMETER(sa);
    PW32_PROCESS P = W32CurrentProcess();
    if (!P || !Start) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    PW32_THREAD t = W32CreateThread(P, Start, Param, Stack, TRUE);
    if (!t) { W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    HANDLE h = ThreadHandle(t);
    /* the thread id: known once the kernel thread exists */
    if (Tid) *Tid = t->Thread ? t->Thread->ThreadId : 0;
    t->Tid = t->Thread ? t->Thread->ThreadId : 0;
    if (!(Flags & CREATE_SUSPENDED)) KeSetEvent(&t->ResumeEvent, 0, FALSE);
    return h;
}
HANDLE WINAPI kernel32_CreateRemoteThread(HANDLE p, LPSECURITY_ATTRIBUTES sa, SIZE_T st, PVOID s, LPVOID a, DWORD f, LPDWORD id)
{
    UNREFERENCED_PARAMETER(p);
    return kernel32_CreateThread(sa, st, s, a, f, id);
}
DWORD WINAPI kernel32_ResumeThread(HANDLE h)
{
    PW32_OBJECT o;
    PW32_THREAD t = ThreadFromHandle(h, &o);
    if (!t) return (DWORD)-1;
    DWORD was = KeReadStateEvent(&t->ResumeEvent) ? 0 : 1;
    KeSetEvent(&t->ResumeEvent, 0, FALSE);
    W32DerefObject(o);
    return was;
}
DWORD WINAPI kernel32_SuspendThread(HANDLE h) { UNREFERENCED_PARAMETER(h); return 0; }
BOOL WINAPI kernel32_TerminateThread(HANDLE h, DWORD Code)
{
    PW32_OBJECT o;
    PW32_THREAD t = ThreadFromHandle(h, &o);
    if (!t) return FALSE;
    if (t == W32CurrentThread()) W32ExitThread(Code);
    /* another thread: it can't be stopped from outside in ApexOS; it ends with the program */
    t->ExitCode = Code;
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_GetExitCodeThread(HANDLE h, LPDWORD Code)
{
    PW32_OBJECT o;
    PW32_THREAD t = ThreadFromHandle(h, &o);
    if (!t) return FALSE;
    *Code = t->Exited ? t->ExitCode : STILL_ACTIVE;
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_SetThreadPriority(HANDLE h, int Pri)
{
    PW32_OBJECT o;
    PW32_THREAD t = ThreadFromHandle(h, &o);
    if (!t) return FALSE;
    if (t->Thread) KeSetPriorityThread(t->Thread, CLAMP(8 + (Pri > 2 ? 4 : Pri < -2 ? -4 : Pri), 1, 15));
    if (o) W32DerefObject(o);
    return TRUE;
}
int WINAPI kernel32_GetThreadPriority(HANDLE h) { UNREFERENCED_PARAMETER(h); return 0; }
BOOL WINAPI kernel32_SetThreadPriorityBoost(HANDLE h, BOOL d) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(d); return TRUE; }
BOOL WINAPI kernel32_SetPriorityClass(HANDLE h, DWORD c) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(c); return TRUE; }
DWORD WINAPI kernel32_GetPriorityClass(HANDLE h) { UNREFERENCED_PARAMETER(h); return 0x20; }
DWORD_PTR WINAPI kernel32_SetThreadAffinityMask(HANDLE h, DWORD_PTR m) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); return 1; }
BOOL WINAPI kernel32_SetProcessAffinityMask(HANDLE h, DWORD_PTR m) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); return TRUE; }
BOOL WINAPI kernel32_GetProcessAffinityMask(HANDLE h, PDWORD_PTR p, PDWORD_PTR s) { UNREFERENCED_PARAMETER(h); if (p) *p = 1; if (s) *s = 1; return TRUE; }
DWORD WINAPI kernel32_SetThreadIdealProcessor(HANDLE h, DWORD n) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(n); return 0; }
DWORD WINAPI kernel32_GetThreadId(HANDLE h) { PW32_OBJECT o; PW32_THREAD t = ThreadFromHandle(h, &o); DWORD id = t ? t->Tid : 0; if (o) W32DerefObject(o); return id; }
BOOL WINAPI kernel32_GetProcessTimes(HANDLE h, LPFILETIME c, LPFILETIME e, LPFILETIME k, LPFILETIME u)
{
    UNREFERENCED_PARAMETER(h);
    memset(c, 0, sizeof(*c)); memset(e, 0, sizeof(*e)); memset(k, 0, sizeof(*k));
    ULONGLONG t = KeQueryTickCount() * 10000ULL;
    u->dwLowDateTime = (DWORD)t; u->dwHighDateTime = (DWORD)(t >> 32);
    return TRUE;
}
BOOL WINAPI kernel32_GetThreadTimes(HANDLE h, LPFILETIME c, LPFILETIME e, LPFILETIME k, LPFILETIME u)
{
    UNREFERENCED_PARAMETER(h);
    PKTHREAD kt = KeGetCurrentThread();
    memset(c, 0, sizeof(*c)); memset(e, 0, sizeof(*e)); memset(k, 0, sizeof(*k));
    ULONGLONG t = kt->CycleTicks * 10000ULL;
    u->dwLowDateTime = (DWORD)t; u->dwHighDateTime = (DWORD)(t >> 32);
    return TRUE;
}

VOID WINAPI kernel32_Sleep(DWORD Ms)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) { KeSleepMs(Ms); return; }
    if (!Ms) { KeYieldExecution(); W32CheckExit(); return; }
    ULONG which;
    W32WaitObjects(0, NULL, FALSE, Ms, FALSE, NULL, &which);
}
DWORD WINAPI kernel32_SleepEx(DWORD Ms, BOOL Alertable) { UNREFERENCED_PARAMETER(Alertable); kernel32_Sleep(Ms); return 0; }
BOOL WINAPI kernel32_SwitchToThread(VOID) { KeYieldExecution(); return TRUE; }

/* the startup information */
typedef struct {
    DWORD cb; LPSTR lpReserved, lpDesktop, lpTitle; DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute,
    dwFlags; WORD wShowWindow, cbReserved2; LPBYTE lpReserved2; HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOA;
typedef struct {
    DWORD cb; LPWSTR lpReserved, lpDesktop, lpTitle; DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute,
    dwFlags; WORD wShowWindow, cbReserved2; LPBYTE lpReserved2; HANDLE hStdInput, hStdOutput, hStdError;
} STARTUPINFOW;
HANDLE WINAPI kernel32_GetStdHandle(DWORD n);
VOID WINAPI kernel32_GetStartupInfoA(STARTUPINFOA *si)
{
    memset(si, 0, sizeof(*si));
    si->cb = sizeof(*si);
    si->dwFlags = 0x101;                     /* STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES */
    si->wShowWindow = SW_SHOWNORMAL;
    si->hStdInput = kernel32_GetStdHandle((DWORD)-10);
    si->hStdOutput = kernel32_GetStdHandle((DWORD)-11);
    si->hStdError = kernel32_GetStdHandle((DWORD)-12);
}
VOID WINAPI kernel32_GetStartupInfoW(STARTUPINFOW *si) { kernel32_GetStartupInfoA((STARTUPINFOA *)si); }
LPSTR WINAPI kernel32_GetCommandLineA(VOID) { PW32_PROCESS P = W32CurrentProcess(); return P ? P->CmdLineA : ""; }
LPWSTR WINAPI kernel32_GetCommandLineW(VOID) { PW32_PROCESS P = W32CurrentProcess(); return P ? P->CmdLineW : L""; }

/* starting another program: through the shell, which knows Apex programs and Windows ones */
typedef struct { HANDLE hProcess, hThread; DWORD dwProcessId, dwThreadId; } PROCESS_INFORMATION;
typedef struct { WCHAR Path[MAX_PATH]; WCHAR Cmd[1024]; WCHAR Dir[MAX_PATH]; NTSTATUS Status; ULONG Pid; } START_REQ;
static VOID StartOnDesktop(PVOID Ctx)
{
    START_REQ *r = Ctx;
    if (W32IsWindowsProgram(r->Path)) r->Status = W32StartProcess(r->Path, r->Cmd, r->Dir[0] ? r->Dir : NULL, FALSE, &r->Pid, FALSE);
    else r->Status = ShRunProgramFile(r->Path, NULL, FALSE);
}

static BOOLEAN SearchExe(PW32_PROCESS P, PCWSTR Name, PWCHAR Out)
{
    WCHAR tryp[MAX_PATH];
    HANDLE h;
    PCWSTR exts[2] = { L"", L".exe" };
    for (int e = 0; e < 2; e++) {
        W32Swprintf(tryp, MAX_PATH, L"%s%s", Name, exts[e]);
        if (W32FullPath(P, tryp, Out, MAX_PATH) && NT_SUCCESS(ZwOpenFile(&h, Out, FILE_NON_DIRECTORY_FILE))) { ZwClose(h); return TRUE; }
        if (!wcschr(Name, L'\\')) {
            WCHAR dir[MAX_PATH];
            wcsncpy(dir, P->ImagePath, MAX_PATH - 1);
            PWCHAR s = wcsrchr(dir, L'\\');
            if (s) { *s = 0; W32Swprintf(Out, MAX_PATH, L"%s\\%s", dir, tryp); if (NT_SUCCESS(ZwOpenFile(&h, Out, FILE_NON_DIRECTORY_FILE))) { ZwClose(h); return TRUE; } }
        }
    }
    return FALSE;
}

BOOL WINAPI kernel32_CreateProcessW(LPCWSTR App, LPWSTR Cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL Inherit,
                                    DWORD Flags, LPVOID Env, LPCWSTR Dir, STARTUPINFOW *si, PROCESS_INFORMATION *pi)
{
    UNREFERENCED_PARAMETER(pa); UNREFERENCED_PARAMETER(ta); UNREFERENCED_PARAMETER(Inherit);
    UNREFERENCED_PARAMETER(Flags); UNREFERENCED_PARAMETER(Env); UNREFERENCED_PARAMETER(si);
    PW32_PROCESS P = W32CurrentProcess();
    START_REQ *r = W32Alloc(sizeof(START_REQ));
    if (!r || !P) { W32SetLastError(ERROR_NOT_ENOUGH_MEMORY); return FALSE; }
    WCHAR name[MAX_PATH];
    if (App) wcsncpy(name, App, MAX_PATH - 1), name[MAX_PATH - 1] = 0;
    else if (Cmd) {
        /* the first word of the command line, quotes and all */
        LPCWSTR c = Cmd;
        ULONG n = 0;
        while (*c == L' ') c++;
        if (*c == L'"') { c++; while (*c && *c != L'"' && n < MAX_PATH - 1) name[n++] = *c++; }
        else while (*c && *c != L' ' && n < MAX_PATH - 1) name[n++] = *c++;
        name[n] = 0;
    } else { W32Free(r); W32SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    if (!SearchExe(P, name, r->Path)) { W32Free(r); W32SetLastError(ERROR_FILE_NOT_FOUND); return FALSE; }
    if (Cmd) wcsncpy(r->Cmd, Cmd, 1023);
    if (Dir) W32FullPath(P, Dir, r->Dir, MAX_PATH);
    W32OnDesktop(StartOnDesktop, r);
    NTSTATUS st = r->Status;
    ULONG pid = r->Pid;
    W32Free(r);
    if (!NT_SUCCESS(st)) { W32SetLastError(W32ErrorFromStatus(st)); return FALSE; }
    if (pi) {
        memset(pi, 0, sizeof(*pi));
        PW32_PROCESS np = pid ? W32FindProcess(pid) : NULL;
        PW32_OBJECT o = W32NewObject(W32H_PROCESS);
        if (o) { o->Process.P = np; o->Process.Pid = pid; pi->hProcess = W32NewHandle(o); }
        PW32_OBJECT t = W32NewObject(W32H_THREAD);
        if (t) { t->Thread.T = NULL; pi->hThread = W32NewHandle(t); }
        pi->dwProcessId = pid;
        pi->dwThreadId = pid + 1;
    }
    return TRUE;
}
BOOL WINAPI kernel32_CreateProcessA(LPCSTR App, LPSTR Cmd, LPSECURITY_ATTRIBUTES pa, LPSECURITY_ATTRIBUTES ta, BOOL Inherit,
                                    DWORD Flags, LPVOID Env, LPCSTR Dir, STARTUPINFOA *si, PROCESS_INFORMATION *pi)
{
    PWCHAR a = W32DupAtoW(App), c = W32DupAtoW(Cmd), d = W32DupAtoW(Dir);
    BOOL r = kernel32_CreateProcessW(a, c, pa, ta, Inherit, Flags, Env, d, (STARTUPINFOW *)si, pi);
    W32Free(a); W32Free(c); W32Free(d);
    return r;
}
UINT WINAPI kernel32_WinExec(LPCSTR Cmd, UINT Show)
{
    UNREFERENCED_PARAMETER(Show);
    PROCESS_INFORMATION pi;
    PCHAR c = W32Alloc((ULONG)strlen(Cmd) + 1);
    if (!c) return 0;
    strcpy(c, Cmd);
    BOOL ok = kernel32_CreateProcessA(NULL, c, NULL, NULL, FALSE, 0, NULL, NULL, NULL, &pi);
    W32Free(c);
    return ok ? 33 : 2;
}
HANDLE WINAPI kernel32_OpenProcess(DWORD Access, BOOL Inherit, DWORD Pid)
{
    UNREFERENCED_PARAMETER(Access); UNREFERENCED_PARAMETER(Inherit);
    PW32_PROCESS p = W32FindProcess(Pid);
    if (!p) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    PW32_OBJECT o = W32NewObject(W32H_PROCESS);
    if (!o) return NULL;
    o->Process.P = p;
    o->Process.Pid = Pid;
    return W32NewHandle(o);
}
BOOL WINAPI kernel32_GetExitCodeProcess(HANDLE h, LPDWORD Code)
{
    if (h == CURRENT_PROCESS) { *Code = STILL_ACTIVE; return TRUE; }
    PW32_OBJECT o = W32Ref(h, W32H_PROCESS);
    if (!o) return FALSE;
    *Code = !o->Process.P ? 0 : KeReadStateEvent(&o->Process.P->ExitedEvent) ? o->Process.P->ExitCode : STILL_ACTIVE;
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_TerminateProcess(HANDLE h, UINT Code)
{
    if (h == CURRENT_PROCESS) W32ExitProcess(Code);
    PW32_OBJECT o = W32Ref(h, W32H_PROCESS);
    if (!o) return FALSE;
    if (o->Process.P && !KeReadStateEvent(&o->Process.P->ExitedEvent)) W32TerminateProcess(o->Process.P, Code);
    W32DerefObject(o);
    return TRUE;
}
DWORD WINAPI kernel32_GetProcessId(HANDLE h)
{
    if (h == CURRENT_PROCESS) return kernel32_GetCurrentProcessId();
    PW32_OBJECT o = W32Ref(h, W32H_PROCESS);
    DWORD id = o ? o->Process.Pid : 0;
    if (o) W32DerefObject(o);
    return id;
}
DWORD WINAPI kernel32_GetProcessVersion(DWORD Pid) { UNREFERENCED_PARAMETER(Pid); return 0x00050001; }
DWORD WINAPI kernel32_WaitForInputIdle(HANDLE h, DWORD ms) { UNREFERENCED_PARAMETER(h); kernel32_Sleep(MIN(ms, 300u)); return 0; }

/* ------------------------------------------------------------ TLS */
#define TLS_OUT_OF_INDEXES 0xFFFFFFFF
DWORD WINAPI kernel32_TlsAlloc(VOID)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return TLS_OUT_OF_INDEXES;
    ExAcquireFastMutex(&P->Lock);
    for (ULONG i = 0; i < W32_TLS_SLOTS + W32_TLS_EXPANSION; i++) {
        PULONG bm = i < W32_TLS_SLOTS ? P->TlsBitmap : P->TlsExpansionBitmap;
        ULONG k = i < W32_TLS_SLOTS ? i : i - W32_TLS_SLOTS;
        if (bm[k >> 5] & (1u << (k & 31))) continue;
        bm[k >> 5] |= 1u << (k & 31);
        ExReleaseFastMutex(&P->Lock);
        /* the slot starts empty in every thread */
        for (PLIST_ENTRY e = P->Threads.Flink; e != &P->Threads; e = e->Flink) {
            PW32_THREAD t = CONTAINING_RECORD(e, W32_THREAD, Link);
            if (!t->Teb) continue;
            if (i < W32_TLS_SLOTS) t->Teb->TlsSlots[i] = NULL;
            else if (t->Teb->TlsExpansionSlots) t->Teb->TlsExpansionSlots[k] = NULL;
        }
        return i;
    }
    ExReleaseFastMutex(&P->Lock);
    W32SetLastError(ERROR_NO_MORE_ITEMS);
    return TLS_OUT_OF_INDEXES;
}
BOOL WINAPI kernel32_TlsFree(DWORD i)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P || i >= W32_TLS_SLOTS + W32_TLS_EXPANSION) { W32SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    PULONG bm = i < W32_TLS_SLOTS ? P->TlsBitmap : P->TlsExpansionBitmap;
    ULONG k = i < W32_TLS_SLOTS ? i : i - W32_TLS_SLOTS;
    bm[k >> 5] &= ~(1u << (k & 31));
    return TRUE;
}
LPVOID WINAPI kernel32_TlsGetValue(DWORD i)
{
    PW32_TEB teb = W32Teb();
    if (!teb) return NULL;
    teb->LastErrorValue = 0;
    if (i < W32_TLS_SLOTS) return teb->TlsSlots[i];
    if (i < W32_TLS_SLOTS + W32_TLS_EXPANSION) return teb->TlsExpansionSlots ? teb->TlsExpansionSlots[i - W32_TLS_SLOTS] : NULL;
    teb->LastErrorValue = ERROR_INVALID_PARAMETER;
    return NULL;
}
BOOL WINAPI kernel32_TlsSetValue(DWORD i, LPVOID v)
{
    PW32_TEB teb = W32Teb();
    if (!teb) return FALSE;
    if (i < W32_TLS_SLOTS) { teb->TlsSlots[i] = v; return TRUE; }
    if (i < W32_TLS_SLOTS + W32_TLS_EXPANSION) {
        if (!teb->TlsExpansionSlots) teb->TlsExpansionSlots = W32Alloc(W32_TLS_EXPANSION * sizeof(PVOID));
        if (!teb->TlsExpansionSlots) return FALSE;
        teb->TlsExpansionSlots[i - W32_TLS_SLOTS] = v;
        return TRUE;
    }
    W32SetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}
DWORD WINAPI kernel32_FlsAlloc(PVOID Callback) { UNREFERENCED_PARAMETER(Callback); return kernel32_TlsAlloc(); }
BOOL WINAPI kernel32_FlsFree(DWORD i) { return kernel32_TlsFree(i); }
LPVOID WINAPI kernel32_FlsGetValue(DWORD i) { return kernel32_TlsGetValue(i); }
BOOL WINAPI kernel32_FlsSetValue(DWORD i, LPVOID v) { return kernel32_TlsSetValue(i, v); }

/* ------------------------------------------------------------ interlocked */
LONG WINAPI kernel32_InterlockedIncrement(LONG volatile *p) { return __sync_add_and_fetch(p, 1); }
LONG WINAPI kernel32_InterlockedDecrement(LONG volatile *p) { return __sync_sub_and_fetch(p, 1); }
LONG WINAPI kernel32_InterlockedExchange(LONG volatile *p, LONG v) { return __sync_lock_test_and_set(p, v); }
LONG WINAPI kernel32_InterlockedExchangeAdd(LONG volatile *p, LONG v) { return __sync_fetch_and_add(p, v); }
LONG WINAPI kernel32_InterlockedCompareExchange(LONG volatile *p, LONG x, LONG c) { return __sync_val_compare_and_swap(p, c, x); }
PVOID WINAPI kernel32_InterlockedCompareExchangePointer(PVOID volatile *p, PVOID x, PVOID c) { return __sync_val_compare_and_swap(p, c, x); }
PVOID WINAPI kernel32_InterlockedExchangePointer(PVOID volatile *p, PVOID v) { return __sync_lock_test_and_set(p, v); }

typedef struct _SLIST_ENTRY { struct _SLIST_ENTRY *Next; } SLIST_ENTRY;
typedef union { ULONGLONG Alignment; struct { SLIST_ENTRY Next; WORD Depth, Sequence; }; } SLIST_HEADER;
VOID WINAPI kernel32_InitializeSListHead(SLIST_HEADER *h) { memset(h, 0, sizeof(*h)); }
SLIST_ENTRY *WINAPI kernel32_InterlockedPushEntrySList(SLIST_HEADER *h, SLIST_ENTRY *e)
{
    ULONG f = KiDisableInterrupts();
    SLIST_ENTRY *old = h->Next.Next;
    e->Next = old;
    h->Next.Next = e;
    h->Depth++;
    h->Sequence++;
    KiRestoreInterrupts(f);
    return old;
}
SLIST_ENTRY *WINAPI kernel32_InterlockedPopEntrySList(SLIST_HEADER *h)
{
    ULONG f = KiDisableInterrupts();
    SLIST_ENTRY *e = h->Next.Next;
    if (e) { h->Next.Next = e->Next; h->Depth--; h->Sequence++; }
    KiRestoreInterrupts(f);
    return e;
}
SLIST_ENTRY *WINAPI kernel32_InterlockedFlushSList(SLIST_HEADER *h)
{
    ULONG f = KiDisableInterrupts();
    SLIST_ENTRY *e = h->Next.Next;
    h->Next.Next = NULL;
    h->Depth = 0;
    KiRestoreInterrupts(f);
    return e;
}
WORD WINAPI kernel32_QueryDepthSList(SLIST_HEADER *h) { return h->Depth; }

/* ------------------------------------------------------------ critical sections */
typedef struct {
    PVOID DebugInfo;
    LONG LockCount;
    LONG RecursionCount;
    HANDLE OwningThread;
    HANDLE LockSemaphore;
    ULONG_PTR SpinCount;
} CRITICAL_SECTION, *LPCRITICAL_SECTION;

static PKEVENT CsEvent(LPCRITICAL_SECTION cs)
{
    PKEVENT e = (PKEVENT)cs->LockSemaphore;
    if (e && (ULONG)e >= MM_KSEG0_BASE) return e;
    PKEVENT n = ExAllocatePoolZero(NonPagedPool, sizeof(KEVENT), 'sC23');
    if (!n) return NULL;
    KeInitializeEvent(n, SynchronizationEvent, FALSE);
    if (__sync_val_compare_and_swap((PVOID *)&cs->LockSemaphore, e, n) != e) { ExFreePool(n); return (PKEVENT)cs->LockSemaphore; }
    return n;
}

VOID WINAPI kernel32_InitializeCriticalSection(LPCRITICAL_SECTION cs)
{
    memset(cs, 0, sizeof(*cs));
    cs->LockCount = -1;
    CsEvent(cs);
}
BOOL WINAPI kernel32_InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION cs, DWORD n) { kernel32_InitializeCriticalSection(cs); cs->SpinCount = n; return TRUE; }
BOOL WINAPI kernel32_InitializeCriticalSectionEx(LPCRITICAL_SECTION cs, DWORD n, DWORD f) { UNREFERENCED_PARAMETER(f); return kernel32_InitializeCriticalSectionAndSpinCount(cs, n); }
DWORD WINAPI kernel32_SetCriticalSectionSpinCount(LPCRITICAL_SECTION cs, DWORD n) { DWORD o = cs->SpinCount; cs->SpinCount = n; return o; }
VOID WINAPI kernel32_DeleteCriticalSection(LPCRITICAL_SECTION cs)
{
    PKEVENT e = (PKEVENT)cs->LockSemaphore;
    if (e && (ULONG)e >= MM_KSEG0_BASE) ExFreePool(e);
    cs->LockSemaphore = NULL;
}
VOID WINAPI kernel32_EnterCriticalSection(LPCRITICAL_SECTION cs)
{
    HANDLE me = (HANDLE)(ULONG_PTR)KeGetCurrentThread()->ThreadId;
    if (__sync_add_and_fetch(&cs->LockCount, 1) == 0) { cs->OwningThread = me; cs->RecursionCount = 1; return; }
    if (cs->OwningThread == me) { cs->RecursionCount++; return; }
    PKEVENT e = CsEvent(cs);
    PW32_PROCESS P = W32CurrentProcess();
    for (;;) {
        PVOID objs[2] = { e, P ? (PVOID)&P->ExitingEvent : (PVOID)e };
        KeWaitForMultipleObjects(P ? 2 : 1, objs, WaitAny, UserRequest, KernelMode, FALSE, NULL, NULL);
        if (P && P->Exiting) {
            /* the program is ending: don't hang on a lock its other threads may never let go */
            __sync_sub_and_fetch(&cs->LockCount, 1);
            W32CheckExit();
        }
        if (!cs->OwningThread) break;
    }
    cs->OwningThread = me;
    cs->RecursionCount = 1;
}
BOOL WINAPI kernel32_TryEnterCriticalSection(LPCRITICAL_SECTION cs)
{
    HANDLE me = (HANDLE)(ULONG_PTR)KeGetCurrentThread()->ThreadId;
    if (__sync_val_compare_and_swap(&cs->LockCount, -1, 0) == -1) { cs->OwningThread = me; cs->RecursionCount = 1; return TRUE; }
    if (cs->OwningThread == me) { __sync_add_and_fetch(&cs->LockCount, 1); cs->RecursionCount++; return TRUE; }
    return FALSE;
}
VOID WINAPI kernel32_LeaveCriticalSection(LPCRITICAL_SECTION cs)
{
    if (--cs->RecursionCount > 0) { __sync_sub_and_fetch(&cs->LockCount, 1); return; }
    cs->OwningThread = NULL;
    if (__sync_sub_and_fetch(&cs->LockCount, 1) >= 0) {
        PKEVENT e = CsEvent(cs);
        if (e) KeSetEvent(e, 0, FALSE);
    }
}
VOID WINAPI ntdll_RtlEnterCriticalSection(LPCRITICAL_SECTION cs) { kernel32_EnterCriticalSection(cs); }
VOID WINAPI ntdll_RtlLeaveCriticalSection(LPCRITICAL_SECTION cs) { kernel32_LeaveCriticalSection(cs); }
VOID WINAPI ntdll_RtlInitializeCriticalSection(LPCRITICAL_SECTION cs) { kernel32_InitializeCriticalSection(cs); }
VOID WINAPI ntdll_RtlDeleteCriticalSection(LPCRITICAL_SECTION cs) { kernel32_DeleteCriticalSection(cs); }

/* Vista's slim locks and one-time initialization, which newer CRTs use */
typedef struct { PVOID Ptr; } SRWLOCK, INIT_ONCE, CONDITION_VARIABLE;
VOID WINAPI kernel32_InitializeSRWLock(SRWLOCK *l) { l->Ptr = NULL; }
static VOID SrwAcquire(SRWLOCK *l)
{
    while (__sync_val_compare_and_swap(&l->Ptr, NULL, (PVOID)1) != NULL) { KeYieldExecution(); W32CheckExit(); }
}
VOID WINAPI kernel32_AcquireSRWLockExclusive(SRWLOCK *l) { SrwAcquire(l); }
VOID WINAPI kernel32_ReleaseSRWLockExclusive(SRWLOCK *l) { l->Ptr = NULL; }
VOID WINAPI kernel32_AcquireSRWLockShared(SRWLOCK *l) { SrwAcquire(l); }
VOID WINAPI kernel32_ReleaseSRWLockShared(SRWLOCK *l) { l->Ptr = NULL; }
BOOL WINAPI kernel32_TryAcquireSRWLockExclusive(SRWLOCK *l) { return __sync_val_compare_and_swap(&l->Ptr, NULL, (PVOID)1) == NULL; }
VOID WINAPI kernel32_InitializeConditionVariable(CONDITION_VARIABLE *c) { c->Ptr = NULL; }
VOID WINAPI kernel32_WakeConditionVariable(CONDITION_VARIABLE *c) { __sync_add_and_fetch((LONG *)&c->Ptr, 1); }
VOID WINAPI kernel32_WakeAllConditionVariable(CONDITION_VARIABLE *c) { __sync_add_and_fetch((LONG *)&c->Ptr, 1); }
BOOL WINAPI kernel32_SleepConditionVariableCS(CONDITION_VARIABLE *c, LPCRITICAL_SECTION cs, DWORD ms)
{
    LONG seen = (LONG)(ULONG_PTR)c->Ptr;
    kernel32_LeaveCriticalSection(cs);
    ULONGLONG until = ms == INFINITE ? ~0ULL : KeQueryTickCount() + ms;
    BOOL woke = TRUE;
    while ((LONG)(ULONG_PTR)c->Ptr == seen) {
        if (KeQueryTickCount() >= until) { woke = FALSE; break; }
        kernel32_Sleep(1);
    }
    kernel32_EnterCriticalSection(cs);
    if (!woke) W32SetLastError(ERROR_TIMEOUT);
    return woke;
}
BOOL WINAPI kernel32_InitOnceExecuteOnce(INIT_ONCE *o, BOOL (WINAPI *Fn)(INIT_ONCE *, PVOID, PVOID *), PVOID p, PVOID *ctx)
{
    for (;;) {
        PVOID v = __sync_val_compare_and_swap(&o->Ptr, NULL, (PVOID)1);
        if (v == (PVOID)2) return TRUE;
        if (v == NULL) {
            BOOL ok = Fn(o, p, ctx);
            o->Ptr = ok ? (PVOID)2 : NULL;
            return ok;
        }
        kernel32_Sleep(1);
    }
}

/* ------------------------------------------------------------ events, mutexes, semaphores, timers */
static PW32_OBJECT FindNamed(W32_HTYPE Type, LPCWSTR Name)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P || !Name || !*Name) return NULL;
    PW32_OBJECT found = NULL;
    ExAcquireFastMutex(&P->Lock);
    for (ULONG i = 1; i < W32_MAX_HANDLES && !found; i++) {
        PW32_OBJECT o = P->Handles[i];
        if (o && o->Type == Type && !_wcsicmp(o->Name, Name)) { found = o; InterlockedIncrement(&o->Refs); }
    }
    ExReleaseFastMutex(&P->Lock);
    return found;
}

HANDLE WINAPI kernel32_CreateEventW(LPSECURITY_ATTRIBUTES sa, BOOL Manual, BOOL Initial, LPCWSTR Name)
{
    UNREFERENCED_PARAMETER(sa);
    PW32_OBJECT o = FindNamed(W32H_EVENT, Name);
    if (o) { W32SetLastError(ERROR_ALREADY_EXISTS); return W32NewHandle(o); }
    o = W32NewObject(W32H_EVENT);
    if (!o) return NULL;
    KeInitializeEvent(&o->Event.Event, Manual ? NotificationEvent : SynchronizationEvent, Initial ? TRUE : FALSE);
    o->Event.Manual = Manual ? TRUE : FALSE;
    if (Name) wcsncpy(o->Name, Name, 63);
    W32SetLastError(0);
    return W32NewHandle(o);
}
HANDLE WINAPI kernel32_CreateEventA(LPSECURITY_ATTRIBUTES sa, BOOL m, BOOL i, LPCSTR n)
{
    WCHAR w[64];
    if (n) W32AtoW(w, 64, n, -1);
    return kernel32_CreateEventW(sa, m, i, n ? w : NULL);
}
HANDLE WINAPI kernel32_CreateEventExW(LPSECURITY_ATTRIBUTES sa, LPCWSTR n, DWORD f, DWORD a) { UNREFERENCED_PARAMETER(a); return kernel32_CreateEventW(sa, f & 1, f & 2, n); }
HANDLE WINAPI kernel32_OpenEventW(DWORD a, BOOL i, LPCWSTR n) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(i); PW32_OBJECT o = FindNamed(W32H_EVENT, n); if (!o) { W32SetLastError(ERROR_FILE_NOT_FOUND); return NULL; } return W32NewHandle(o); }
HANDLE WINAPI kernel32_OpenEventA(DWORD a, BOOL i, LPCSTR n) { WCHAR w[64]; W32AtoW(w, 64, n, -1); return kernel32_OpenEventW(a, i, w); }
BOOL WINAPI kernel32_SetEvent(HANDLE h)
{
    PW32_OBJECT o = W32Ref(h, W32H_EVENT);
    if (!o) return FALSE;
    KeSetEvent(&o->Event.Event, 0, FALSE);
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_ResetEvent(HANDLE h)
{
    PW32_OBJECT o = W32Ref(h, W32H_EVENT);
    if (!o) return FALSE;
    KeClearEvent(&o->Event.Event);
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_PulseEvent(HANDLE h)
{
    PW32_OBJECT o = W32Ref(h, W32H_EVENT);
    if (!o) return FALSE;
    KeSetEvent(&o->Event.Event, 0, FALSE);
    KeYieldExecution();
    KeClearEvent(&o->Event.Event);
    W32DerefObject(o);
    return TRUE;
}

HANDLE WINAPI kernel32_CreateMutexW(LPSECURITY_ATTRIBUTES sa, BOOL Owned, LPCWSTR Name)
{
    UNREFERENCED_PARAMETER(sa);
    PW32_OBJECT o = FindNamed(W32H_MUTEX, Name);
    if (o) { W32SetLastError(ERROR_ALREADY_EXISTS); return W32NewHandle(o); }
    o = W32NewObject(W32H_MUTEX);
    if (!o) return NULL;
    KeInitializeEvent(&o->Mutex.Free, NotificationEvent, Owned ? FALSE : TRUE);
    if (Owned) { o->Mutex.Owner = KeGetCurrentThread(); o->Mutex.Count = 1; }
    if (Name) wcsncpy(o->Name, Name, 63);
    W32SetLastError(0);
    return W32NewHandle(o);
}
HANDLE WINAPI kernel32_CreateMutexA(LPSECURITY_ATTRIBUTES sa, BOOL o, LPCSTR n) { WCHAR w[64]; if (n) W32AtoW(w, 64, n, -1); return kernel32_CreateMutexW(sa, o, n ? w : NULL); }
HANDLE WINAPI kernel32_OpenMutexW(DWORD a, BOOL i, LPCWSTR n) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(i); PW32_OBJECT o = FindNamed(W32H_MUTEX, n); if (!o) { W32SetLastError(ERROR_FILE_NOT_FOUND); return NULL; } return W32NewHandle(o); }
HANDLE WINAPI kernel32_OpenMutexA(DWORD a, BOOL i, LPCSTR n) { WCHAR w[64]; W32AtoW(w, 64, n, -1); return kernel32_OpenMutexW(a, i, w); }
BOOL WINAPI kernel32_ReleaseMutex(HANDLE h)
{
    PW32_OBJECT o = W32Ref(h, W32H_MUTEX);
    if (!o) return FALSE;
    BOOL ok = FALSE;
    ULONG f = KiDisableInterrupts();
    if (o->Mutex.Owner == KeGetCurrentThread()) {
        ok = TRUE;
        if (--o->Mutex.Count <= 0) { o->Mutex.Count = 0; o->Mutex.Owner = NULL; KeSetEvent(&o->Mutex.Free, 0, FALSE); }
    }
    KiRestoreInterrupts(f);
    W32DerefObject(o);
    if (!ok) W32SetLastError(288);              /* ERROR_NOT_OWNER */
    return ok;
}

HANDLE WINAPI kernel32_CreateSemaphoreW(LPSECURITY_ATTRIBUTES sa, LONG Initial, LONG Max, LPCWSTR Name)
{
    UNREFERENCED_PARAMETER(sa);
    PW32_OBJECT o = FindNamed(W32H_SEMAPHORE, Name);
    if (o) { W32SetLastError(ERROR_ALREADY_EXISTS); return W32NewHandle(o); }
    o = W32NewObject(W32H_SEMAPHORE);
    if (!o) return NULL;
    KeInitializeSemaphore(&o->Semaphore.Sem, Initial, Max);
    o->Semaphore.Max = Max;
    if (Name) wcsncpy(o->Name, Name, 63);
    W32SetLastError(0);
    return W32NewHandle(o);
}
HANDLE WINAPI kernel32_CreateSemaphoreA(LPSECURITY_ATTRIBUTES sa, LONG i, LONG m, LPCSTR n) { WCHAR w[64]; if (n) W32AtoW(w, 64, n, -1); return kernel32_CreateSemaphoreW(sa, i, m, n ? w : NULL); }
HANDLE WINAPI kernel32_OpenSemaphoreW(DWORD a, BOOL i, LPCWSTR n) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(i); PW32_OBJECT o = FindNamed(W32H_SEMAPHORE, n); if (!o) { W32SetLastError(ERROR_FILE_NOT_FOUND); return NULL; } return W32NewHandle(o); }
BOOL WINAPI kernel32_ReleaseSemaphore(HANDLE h, LONG n, LPLONG prev)
{
    PW32_OBJECT o = W32Ref(h, W32H_SEMAPHORE);
    if (!o) return FALSE;
    LONG p = o->Semaphore.Sem.Header.SignalState;
    BOOL ok = p + n <= o->Semaphore.Max;
    if (ok) KeReleaseSemaphore(&o->Semaphore.Sem, 0, n, FALSE);
    if (prev) *prev = p;
    W32DerefObject(o);
    if (!ok) W32SetLastError(298);              /* ERROR_TOO_MANY_POSTS */
    return ok;
}

HANDLE WINAPI kernel32_CreateWaitableTimerW(LPSECURITY_ATTRIBUTES sa, BOOL Manual, LPCWSTR Name)
{
    UNREFERENCED_PARAMETER(sa);
    PW32_OBJECT o = W32NewObject(W32H_TIMER);
    if (!o) return NULL;
    KeInitializeTimerEx(&o->Timer.Timer, Manual ? 0 : 1);
    o->Timer.Manual = Manual ? TRUE : FALSE;
    if (Name) wcsncpy(o->Name, Name, 63);
    return W32NewHandle(o);
}
HANDLE WINAPI kernel32_CreateWaitableTimerA(LPSECURITY_ATTRIBUTES sa, BOOL m, LPCSTR n) { WCHAR w[64]; if (n) W32AtoW(w, 64, n, -1); return kernel32_CreateWaitableTimerW(sa, m, n ? w : NULL); }
BOOL WINAPI kernel32_SetWaitableTimer(HANDLE h, const LARGE_INTEGER *Due, LONG Period, PVOID Apc, LPVOID Arg, BOOL Resume)
{
    UNREFERENCED_PARAMETER(Apc); UNREFERENCED_PARAMETER(Arg); UNREFERENCED_PARAMETER(Resume);
    PW32_OBJECT o = W32Ref(h, W32H_TIMER);
    if (!o) return FALSE;
    LARGE_INTEGER d = *Due;
    if (d.QuadPart >= 0) d.QuadPart = KE_MS_TO_RELATIVE(1);   /* absolute times: soon */
    KeSetTimerEx(&o->Timer.Timer, d, Period, NULL);
    W32DerefObject(o);
    return TRUE;
}
BOOL WINAPI kernel32_CancelWaitableTimer(HANDLE h)
{
    PW32_OBJECT o = W32Ref(h, W32H_TIMER);
    if (!o) return FALSE;
    KeCancelTimer(&o->Timer.Timer);
    W32DerefObject(o);
    return TRUE;
}

/* ------------------------------------------------------------ waiting */
static PW32_OBJECT WaitObjectOf(HANDLE h)
{
    if (h == CURRENT_PROCESS || h == CURRENT_THREAD) { W32SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    return W32Ref(h, W32H_FREE);
}

DWORD WINAPI kernel32_WaitForMultipleObjectsEx(DWORD Count, const HANDLE *Handles, BOOL All, DWORD Ms, BOOL Alertable)
{
    if (!Count || Count > 64) { W32SetLastError(ERROR_INVALID_PARAMETER); return WAIT_FAILED; }
    PW32_OBJECT objs[64];
    for (DWORD i = 0; i < Count; i++) {
        objs[i] = WaitObjectOf(Handles[i]);
        if (!objs[i]) { while (i--) W32DerefObject(objs[i]); return WAIT_FAILED; }
    }
    ULONG which;
    NTSTATUS st = W32WaitObjects(Count, objs, All ? TRUE : FALSE, Ms, Alertable ? TRUE : FALSE, NULL, &which);
    for (DWORD i = 0; i < Count; i++) W32DerefObject(objs[i]);
    return st == STATUS_TIMEOUT ? WAIT_TIMEOUT : WAIT_OBJECT_0 + which;
}
DWORD WINAPI kernel32_WaitForMultipleObjects(DWORD n, const HANDLE *h, BOOL all, DWORD ms) { return kernel32_WaitForMultipleObjectsEx(n, h, all, ms, FALSE); }
DWORD WINAPI kernel32_WaitForSingleObjectEx(HANDLE h, DWORD ms, BOOL a) { return kernel32_WaitForMultipleObjectsEx(1, &h, FALSE, ms, a); }
DWORD WINAPI kernel32_WaitForSingleObject(HANDLE h, DWORD ms) { return kernel32_WaitForMultipleObjectsEx(1, &h, FALSE, ms, FALSE); }
DWORD WINAPI kernel32_SignalObjectAndWait(HANDLE s, HANDLE w, DWORD ms, BOOL a)
{
    PW32_OBJECT o = W32Ref(s, W32H_FREE);
    if (!o) return WAIT_FAILED;
    if (o->Type == W32H_EVENT) kernel32_SetEvent(s);
    else if (o->Type == W32H_MUTEX) kernel32_ReleaseMutex(s);
    else if (o->Type == W32H_SEMAPHORE) kernel32_ReleaseSemaphore(s, 1, NULL);
    W32DerefObject(o);
    return kernel32_WaitForSingleObjectEx(w, ms, a);
}

BOOL WINAPI kernel32_CloseHandle(HANDLE h)
{
    if (h == CURRENT_PROCESS || h == CURRENT_THREAD) return TRUE;
    if (!h || h == INVALID_HANDLE_VALUE) { W32SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    return W32CloseHandle(h);
}
BOOL WINAPI kernel32_DuplicateHandle(HANDLE sp, HANDLE src, HANDLE tp, LPHANDLE out, DWORD a, BOOL i, DWORD opt)
{
    UNREFERENCED_PARAMETER(sp); UNREFERENCED_PARAMETER(tp); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(i);
    if (src == CURRENT_THREAD) {
        PW32_THREAD t = W32CurrentThread();
        *out = t ? ThreadHandle(t) : NULL;
        return *out != NULL;
    }
    if (src == CURRENT_PROCESS) {
        PW32_OBJECT o = W32NewObject(W32H_PROCESS);
        if (!o) return FALSE;
        o->Process.P = W32CurrentProcess();
        o->Process.Pid = o->Process.P ? o->Process.P->Pid : 0;
        *out = W32NewHandle(o);
        return *out != NULL;
    }
    PW32_OBJECT o = W32Ref(src, W32H_FREE);
    if (!o) return FALSE;
    *out = W32NewHandle(o);
    if (opt & 1) W32CloseHandle(src);           /* DUPLICATE_CLOSE_SOURCE */
    return *out != NULL;
}
BOOL WINAPI kernel32_GetHandleInformation(HANDLE h, LPDWORD f) { UNREFERENCED_PARAMETER(h); if (f) *f = 0; return TRUE; }
BOOL WINAPI kernel32_SetHandleInformation(HANDLE h, DWORD m, DWORD f) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(f); return TRUE; }
UINT WINAPI kernel32_SetHandleCount(UINT n) { return n; }

/* ------------------------------------------------------------ time */
DWORD WINAPI kernel32_GetTickCount(VOID) { return (DWORD)KeQueryTickCount(); }
ULONGLONG WINAPI kernel32_GetTickCount64(VOID) { return KeQueryTickCount(); }
BOOL WINAPI kernel32_QueryPerformanceCounter(LARGE_INTEGER *c) { c->QuadPart = (LONGLONG)(KeQueryInterruptTimeNs() / 100); return TRUE; }
BOOL WINAPI kernel32_QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 10000000; return TRUE; }

static VOID NowFields(TIME_FIELDS *tf)
{
    static TIME_FIELDS base;
    static ULONGLONG baseTick;
    ULONGLONG now = KeQueryTickCount();
    if (!baseTick || now - baseTick > 1000) {
        HalQueryRealTimeClock(&base);
        baseTick = now;
        base.Milliseconds = 0;
    }
    LARGE_INTEGER t;
    RtlTimeFieldsToTime(&base, &t);
    t.QuadPart += (LONGLONG)(now - baseTick) * 10000;
    RtlTimeToTimeFields(&t, tf);
}

static VOID FieldsToSystemTime(const TIME_FIELDS *tf, LPSYSTEMTIME st)
{
    st->wYear = tf->Year; st->wMonth = tf->Month; st->wDay = tf->Day; st->wHour = tf->Hour;
    st->wMinute = tf->Minute; st->wSecond = tf->Second; st->wMilliseconds = tf->Milliseconds; st->wDayOfWeek = tf->Weekday;
}

VOID WINAPI kernel32_GetLocalTime(LPSYSTEMTIME st) { TIME_FIELDS tf; NowFields(&tf); FieldsToSystemTime(&tf, st); }
VOID WINAPI kernel32_GetSystemTime(LPSYSTEMTIME st) { kernel32_GetLocalTime(st); }
VOID WINAPI kernel32_GetSystemTimeAsFileTime(LPFILETIME ft)
{
    TIME_FIELDS tf;
    NowFields(&tf);
    LARGE_INTEGER t;
    RtlTimeFieldsToTime(&tf, &t);
    W32FileTimeFromNt(t, ft);
}
VOID WINAPI kernel32_GetSystemTimePreciseAsFileTime(LPFILETIME ft) { kernel32_GetSystemTimeAsFileTime(ft); }
BOOL WINAPI kernel32_SetLocalTime(const SYSTEMTIME *st) { UNREFERENCED_PARAMETER(st); W32SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
BOOL WINAPI kernel32_SetSystemTime(const SYSTEMTIME *st) { UNREFERENCED_PARAMETER(st); W32SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
BOOL WINAPI kernel32_FileTimeToSystemTime(const FILETIME *ft, LPSYSTEMTIME st)
{
    LARGE_INTEGER t;
    t.QuadPart = W32NtFromFileTime(ft);
    if (t.QuadPart < 0) { W32SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    TIME_FIELDS tf;
    RtlTimeToTimeFields(&t, &tf);
    FieldsToSystemTime(&tf, st);
    return TRUE;
}
BOOL WINAPI kernel32_SystemTimeToFileTime(const SYSTEMTIME *st, LPFILETIME ft)
{
    TIME_FIELDS tf = { (SHORT)st->wYear, (SHORT)st->wMonth, (SHORT)st->wDay, (SHORT)st->wHour, (SHORT)st->wMinute,
                       (SHORT)st->wSecond, (SHORT)st->wMilliseconds, 0 };
    LARGE_INTEGER t;
    if (!RtlTimeFieldsToTime(&tf, &t)) { W32SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    W32FileTimeFromNt(t, ft);
    return TRUE;
}
BOOL WINAPI kernel32_FileTimeToLocalFileTime(const FILETIME *a, LPFILETIME b) { *b = *a; return TRUE; }
BOOL WINAPI kernel32_LocalFileTimeToFileTime(const FILETIME *a, LPFILETIME b) { *b = *a; return TRUE; }
LONG WINAPI kernel32_CompareFileTime(const FILETIME *a, const FILETIME *b)
{
    LONGLONG x = W32NtFromFileTime(a), y = W32NtFromFileTime(b);
    return x < y ? -1 : x > y ? 1 : 0;
}
BOOL WINAPI kernel32_FileTimeToDosDateTime(const FILETIME *ft, LPWORD d, LPWORD t)
{
    SYSTEMTIME st;
    if (!kernel32_FileTimeToSystemTime(ft, &st)) return FALSE;
    *d = (WORD)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
    *t = (WORD)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2));
    return TRUE;
}
BOOL WINAPI kernel32_DosDateTimeToFileTime(WORD d, WORD t, LPFILETIME ft)
{
    SYSTEMTIME st = { (WORD)((d >> 9) + 1980), (WORD)((d >> 5) & 15), 0, (WORD)(d & 31), (WORD)(t >> 11), (WORD)((t >> 5) & 63), (WORD)((t & 31) * 2), 0 };
    return kernel32_SystemTimeToFileTime(&st, ft);
}
typedef struct { LONG Bias; WCHAR StandardName[32]; SYSTEMTIME StandardDate; LONG StandardBias; WCHAR DaylightName[32]; SYSTEMTIME DaylightDate; LONG DaylightBias; } TIME_ZONE_INFORMATION;
DWORD WINAPI kernel32_GetTimeZoneInformation(TIME_ZONE_INFORMATION *tz)
{
    memset(tz, 0, sizeof(*tz));
    wcscpy(tz->StandardName, L"Local Time");
    wcscpy(tz->DaylightName, L"Local Time");
    return 0;                                   /* TIME_ZONE_ID_UNKNOWN */
}
BOOL WINAPI kernel32_SystemTimeToTzSpecificLocalTime(TIME_ZONE_INFORMATION *tz, const SYSTEMTIME *u, LPSYSTEMTIME l) { UNREFERENCED_PARAMETER(tz); *l = *u; return TRUE; }
BOOL WINAPI kernel32_TzSpecificLocalTimeToSystemTime(TIME_ZONE_INFORMATION *tz, const SYSTEMTIME *l, LPSYSTEMTIME u) { UNREFERENCED_PARAMETER(tz); *u = *l; return TRUE; }
BOOL WINAPI kernel32_GetSystemTimeAdjustment(PDWORD a, PDWORD i, PBOOL d) { *a = 156250; *i = 156250; *d = TRUE; return TRUE; }

/* ------------------------------------------------------------ the environment */
static PWCHAR EnvFind(PW32_PROCESS P, LPCWSTR Name, ULONG *Len)
{
    ULONG nl = (ULONG)wcslen(Name);
    for (PWCHAR e = P->EnvW; e && *e; e += wcslen(e) + 1) {
        PWCHAR eq = wcschr(e + (*e == L'=' ? 1 : 0), L'=');
        if (!eq) continue;
        if ((ULONG)(eq - e) == nl && !_wcsnicmp(e, Name, nl)) { if (Len) *Len = (ULONG)wcslen(e); return e; }
    }
    return NULL;
}

DWORD WINAPI kernel32_GetEnvironmentVariableW(LPCWSTR Name, LPWSTR Buf, DWORD Size)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P || !Name) return 0;
    PWCHAR e = EnvFind(P, Name, NULL);
    if (!e) { W32SetLastError(ERROR_ENVVAR_NOT_FOUND); return 0; }
    PWCHAR v = wcschr(e + (*e == L'=' ? 1 : 0), L'=') + 1;
    DWORD n = (DWORD)wcslen(v);
    if (!Buf || Size <= n) return n + 1;
    wcscpy(Buf, v);
    return n;
}
DWORD WINAPI kernel32_GetEnvironmentVariableA(LPCSTR Name, LPSTR Buf, DWORD Size)
{
    WCHAR n[128], v[1024];
    W32AtoW(n, 128, Name, -1);
    DWORD r = kernel32_GetEnvironmentVariableW(n, v, 1024);
    if (!r || r >= 1024) return r;
    if (!Buf || Size <= r) return r + 1;
    W32WtoA(Buf, Size, v, -1);
    return r;
}
BOOL WINAPI kernel32_SetEnvironmentVariableW(LPCWSTR Name, LPCWSTR Value)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P || !Name) return FALSE;
    ExAcquireFastMutex(&P->Lock);
    ULONG len;
    PWCHAR e = EnvFind(P, Name, &len);
    ULONG cur = P->EnvChars;
    PWCHAR n = W32HeapAlloc(P->ProcessHeap, 0, (cur + wcslen(Name) + (Value ? wcslen(Value) : 0) + 4) * 2);
    if (!n) { ExReleaseFastMutex(&P->Lock); return FALSE; }
    ULONG o = 0;
    for (PWCHAR x = P->EnvW; x && *x; x += wcslen(x) + 1) {
        if (x == e) continue;
        wcscpy(n + o, x);
        o += (ULONG)wcslen(x) + 1;
    }
    if (Value) { o += W32Swprintf(n + o, 2048, L"%s=%s", Name, Value) + 1; }
    n[o++] = 0;
    W32HeapFree(P->ProcessHeap, 0, P->EnvW);
    P->EnvW = n;
    P->EnvChars = o;
    ExReleaseFastMutex(&P->Lock);
    return TRUE;
}
BOOL WINAPI kernel32_SetEnvironmentVariableA(LPCSTR Name, LPCSTR Value)
{
    WCHAR n[128], v[1024];
    W32AtoW(n, 128, Name, -1);
    if (Value) W32AtoW(v, 1024, Value, -1);
    return kernel32_SetEnvironmentVariableW(n, Value ? v : NULL);
}
LPWCH WINAPI kernel32_GetEnvironmentStringsW(VOID)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    PWCHAR c = W32Alloc(P->EnvChars * 2 + 4);
    if (c) memcpy(c, P->EnvW, P->EnvChars * 2);
    return c;
}
LPCH WINAPI kernel32_GetEnvironmentStrings(VOID)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    PCHAR c = W32Alloc(P->EnvChars + 2);
    if (c) W32WtoA(c, P->EnvChars + 2, P->EnvW, P->EnvChars);
    return c;
}
LPCH WINAPI kernel32_GetEnvironmentStringsA(VOID) { return kernel32_GetEnvironmentStrings(); }
BOOL WINAPI kernel32_FreeEnvironmentStringsW(LPWCH p) { W32Free(p); return TRUE; }
BOOL WINAPI kernel32_FreeEnvironmentStringsA(LPCH p) { W32Free(p); return TRUE; }
DWORD WINAPI kernel32_ExpandEnvironmentStringsW(LPCWSTR Src, LPWSTR Dst, DWORD Size)
{
    WCHAR out[2048];
    ULONG o = 0;
    for (LPCWSTR s = Src; s && *s && o < ARRAYSIZE(out) - 1;) {
        if (*s == L'%') {
            LPCWSTR e = wcschr(s + 1, L'%');
            if (e && e > s + 1) {
                WCHAR name[128], val[1024];
                ULONG n = MIN((ULONG)(e - s - 1), 127u);
                memcpy(name, s + 1, n * 2);
                name[n] = 0;
                DWORD r = kernel32_GetEnvironmentVariableW(name, val, 1024);
                if (r && r < 1024) {
                    for (PWCHAR v = val; *v && o < ARRAYSIZE(out) - 1; v++) out[o++] = *v;
                    s = e + 1;
                    continue;
                }
            }
        }
        out[o++] = *s++;
    }
    out[o++] = 0;
    if (Dst && Size >= o) memcpy(Dst, out, o * 2);
    return o;
}
DWORD WINAPI kernel32_ExpandEnvironmentStringsA(LPCSTR Src, LPSTR Dst, DWORD Size)
{
    WCHAR s[1024], d[2048];
    W32AtoW(s, 1024, Src, -1);
    DWORD n = kernel32_ExpandEnvironmentStringsW(s, d, 2048);
    if (Dst && Size >= n) W32WtoA(Dst, Size, d, -1);
    return n;
}

/* ------------------------------------------------------------ versions */
typedef struct { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; CHAR szCSDVersion[128];
                 WORD wServicePackMajor, wServicePackMinor, wSuiteMask; BYTE wProductType, wReserved; } OSVERSIONINFOEXA;
typedef struct { DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId; WCHAR szCSDVersion[128];
                 WORD wServicePackMajor, wServicePackMinor, wSuiteMask; BYTE wProductType, wReserved; } OSVERSIONINFOEXW;
/* 32-bit ApexOS tells programs it is Windows XP SP3: what most programs that run there were made
   for. 64-bit programs are told Windows 11 (10.0, build 22631): what today's programs check for. */
#ifdef __x86_64__
#define VER_MAJOR 10
#define VER_MINOR 0
#define VER_BUILD 22631
#define VER_SP    0
#define VER_CSDA  ""
#define VER_CSDW  L""
#else
#define VER_MAJOR 5
#define VER_MINOR 1
#define VER_BUILD 2600
#define VER_SP    3
#define VER_CSDA  "Service Pack 3"
#define VER_CSDW  L"Service Pack 3"
#endif
/* Properties > Compatibility: a program in a mode is told that release's version (appcompat.h) */
static VOID Ver(DWORD *Major, DWORD *Minor, DWORD *Build, DWORD *Sp, DWORD *Platform)
{
    PW32_PROCESS P = W32CurrentProcess();
    UCHAR m = P ? P->CompatMode : 0;
    if (m && m < COMPAT_MAX) { *Major = CompatVersions[m].Major; *Minor = CompatVersions[m].Minor; *Build = CompatVersions[m].Build; *Sp = CompatVersions[m].Sp; *Platform = CompatVersions[m].Platform; return; }
    *Major = VER_MAJOR; *Minor = VER_MINOR; *Build = VER_BUILD; *Sp = VER_SP; *Platform = 2;
}
static VOID SpText(DWORD Sp, PCHAR Out)
{
    if (!Sp) { Out[0] = 0; return; }
    strcpy(Out, "Service Pack ");
    Out[13] = (CHAR)('0' + Sp % 10);
    Out[14] = 0;
}
DWORD WINAPI kernel32_GetVersion(VOID)
{
    DWORD ma, mi, bu, sp, pl;
    Ver(&ma, &mi, &bu, &sp, &pl);
    return (pl == 1 ? 0x80000000u : ((DWORD)bu << 16)) | (mi << 8) | ma;
}
BOOL WINAPI kernel32_GetVersionExA(OSVERSIONINFOEXA *v)
{
    DWORD sz = v->dwOSVersionInfoSize;
    if (sz != 148 && sz != sizeof(OSVERSIONINFOEXA)) { W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    memset((PUCHAR)v + 4, 0, sz - 4);
    DWORD sp;
    Ver(&v->dwMajorVersion, &v->dwMinorVersion, &v->dwBuildNumber, &sp, &v->dwPlatformId);
    SpText(sp, v->szCSDVersion);
    if (sz == sizeof(OSVERSIONINFOEXA)) { v->wServicePackMajor = (WORD)sp; v->wSuiteMask = 0x100; v->wProductType = 1; }
    return TRUE;
}
BOOL WINAPI kernel32_GetVersionExW(OSVERSIONINFOEXW *v)
{
    DWORD sz = v->dwOSVersionInfoSize;
    if (sz != 276 && sz != sizeof(OSVERSIONINFOEXW)) { W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    memset((PUCHAR)v + 4, 0, sz - 4);
    DWORD sp;
    Ver(&v->dwMajorVersion, &v->dwMinorVersion, &v->dwBuildNumber, &sp, &v->dwPlatformId);
    CHAR t[20];
    SpText(sp, t);
    for (int i = 0; i < 20; i++) { v->szCSDVersion[i] = (WCHAR)(UCHAR)t[i]; if (!t[i]) break; }
    if (sz == sizeof(OSVERSIONINFOEXW)) { v->wServicePackMajor = (WORD)sp; v->wSuiteMask = 0x100; v->wProductType = 1; }
    return TRUE;
}
BOOL WINAPI kernel32_VerifyVersionInfoW(OSVERSIONINFOEXW *v, DWORD Mask, DWORDLONG Cond)
{
    UNREFERENCED_PARAMETER(Cond);
    /* "at least" comparisons: major, then minor, then service pack, then build */
    LONGLONG want[4] = { (Mask & 2) ? (LONGLONG)v->dwMajorVersion : -1, (Mask & 1) ? (LONGLONG)v->dwMinorVersion : -1,
                         (Mask & 0x20) ? (LONGLONG)v->wServicePackMajor : -1, (Mask & 4) ? (LONGLONG)v->dwBuildNumber : -1 };
    DWORD ma, mi, bu, sp, pl;
    Ver(&ma, &mi, &bu, &sp, &pl);
    const LONGLONG have[4] = { ma, mi, sp, bu };
    for (int i = 0; i < 4; i++) {
        if (want[i] < 0) continue;
        if (want[i] > have[i]) { W32SetLastError(1150); return FALSE; }
        if (want[i] < have[i]) return TRUE;
    }
    return TRUE;
}
BOOL WINAPI kernel32_VerifyVersionInfoA(OSVERSIONINFOEXA *v, DWORD m, DWORDLONG c) { return kernel32_VerifyVersionInfoW((OSVERSIONINFOEXW *)v, m, c); }
ULONGLONG WINAPI kernel32_VerSetConditionMask(ULONGLONG m, DWORD t, BYTE c) { UNREFERENCED_PARAMETER(t); UNREFERENCED_PARAMETER(c); return m; }
LONG WINAPI ntdll_RtlGetVersion(OSVERSIONINFOEXW *v) { DWORD sp; Ver(&v->dwMajorVersion, &v->dwMinorVersion, &v->dwBuildNumber, &sp, &v->dwPlatformId); return 0; }

/* ------------------------------------------------------------ modules */
HMODULE WINAPI kernel32_GetModuleHandleW(LPCWSTR Name)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    if (!Name) return P->Exe ? (HMODULE)P->Exe->Base : NULL;
    PW32_MODULE m = W32FindModuleByName(P, Name);
    if (!m) {
        /* a built-in DLL the program didn't import but asks about */
        CHAR a[MAX_PATH];
        W32WtoA(a, sizeof(a), Name, -1);
        if (W32IsBuiltinDll(a)) {
            NTSTATUS st;
            m = W32LoadLibrary(Name, FALSE, &st);
        }
    }
    if (!m) { W32SetLastError(ERROR_MOD_NOT_FOUND); return NULL; }
    return (HMODULE)m->Base;
}
HMODULE WINAPI kernel32_GetModuleHandleA(LPCSTR Name)
{
    if (!Name) return kernel32_GetModuleHandleW(NULL);
    WCHAR w[MAX_PATH];
    W32AtoW(w, MAX_PATH, Name, -1);
    return kernel32_GetModuleHandleW(w);
}
BOOL WINAPI kernel32_GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Out)
{
    if (Flags & 4) {                           /* GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS */
        PW32_MODULE m = W32ModuleFromHandle((HMODULE)Name);
        *Out = m ? (HMODULE)m->Base : NULL;
    } else *Out = kernel32_GetModuleHandleW(Name);
    return *Out != NULL;
}
BOOL WINAPI kernel32_GetModuleHandleExA(DWORD Flags, LPCSTR Name, HMODULE *Out)
{
    if ((Flags & 4) || !Name) return kernel32_GetModuleHandleExW(Flags, (LPCWSTR)Name, Out);
    WCHAR w[MAX_PATH];
    W32AtoW(w, MAX_PATH, Name, -1);
    return kernel32_GetModuleHandleExW(Flags, w, Out);
}
DWORD WINAPI kernel32_GetModuleFileNameW(HMODULE h, LPWSTR Buf, DWORD Size)
{
    PW32_MODULE m = W32ModuleFromHandle(h);
    if (!m || !Size) { W32SetLastError(ERROR_MOD_NOT_FOUND); return 0; }
    DWORD n = (DWORD)wcslen(m->Path);
    if (n >= Size) { memcpy(Buf, m->Path, (Size - 1) * 2); Buf[Size - 1] = 0; W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return Size; }
    wcscpy(Buf, m->Path);
    return n;
}
DWORD WINAPI kernel32_GetModuleFileNameA(HMODULE h, LPSTR Buf, DWORD Size)
{
    WCHAR w[MAX_PATH];
    DWORD n = kernel32_GetModuleFileNameW(h, w, MAX_PATH);
    if (!n || !Size) return 0;
    if (n >= Size) { W32WtoA(Buf, Size, w, -1); W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return Size; }
    W32WtoA(Buf, Size, w, -1);
    return n;
}
HMODULE WINAPI kernel32_LoadLibraryExW(LPCWSTR Name, HANDLE f, DWORD Flags)
{
    UNREFERENCED_PARAMETER(f);
    if (!Name) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    NTSTATUS st;
    PW32_MODULE m = W32LoadLibrary(Name, (Flags & 2) != 0, &st);
    if (!m) { W32SetLastError(st == STATUS_DLL_NOT_FOUND ? ERROR_MOD_NOT_FOUND : W32ErrorFromStatus(st)); return NULL; }
    return (HMODULE)m->Base;
}
HMODULE WINAPI kernel32_LoadLibraryExA(LPCSTR Name, HANDLE f, DWORD Flags)
{
    if (!Name) { W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    WCHAR w[MAX_PATH];
    W32AtoW(w, MAX_PATH, Name, -1);
    return kernel32_LoadLibraryExW(w, f, Flags);
}
HMODULE WINAPI kernel32_LoadLibraryW(LPCWSTR Name) { return kernel32_LoadLibraryExW(Name, NULL, 0); }
HMODULE WINAPI kernel32_LoadLibraryA(LPCSTR Name) { return kernel32_LoadLibraryExA(Name, NULL, 0); }
BOOL WINAPI kernel32_FreeLibrary(HMODULE h) { return W32FreeLibrary(W32ModuleFromHandle(h)); }
VOID WINAPI kernel32_FreeLibraryAndExitThread(HMODULE h, DWORD c) { kernel32_FreeLibrary(h); W32ExitThread(c); }
FARPROC WINAPI kernel32_GetProcAddress(HMODULE h, LPCSTR Name)
{
    PW32_MODULE m = W32ModuleFromHandle(h);
    if (!m) { W32SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    PVOID p = W32GetProcAddress(m, Name);
    if (!p) {
        W32LOG("W32: GetProcAddress(%s, %s): not there\n", m->Name, IS_INTRESOURCE(Name) ? "#" : Name);
        W32SetLastError(ERROR_PROC_NOT_FOUND);
    }
    return (FARPROC)p;
}
BOOL WINAPI kernel32_DisableThreadLibraryCalls(HMODULE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI kernel32_SetDllDirectoryW(LPCWSTR d) { UNREFERENCED_PARAMETER(d); return TRUE; }
BOOL WINAPI kernel32_SetDllDirectoryA(LPCSTR d) { UNREFERENCED_PARAMETER(d); return TRUE; }

/* ------------------------------------------------------------ resources */
typedef struct { PW32_MODULE Module; PVOID Data; ULONG Size; } RESINFO;

HRSRC WINAPI kernel32_FindResourceExW(HMODULE h, LPCWSTR Type, LPCWSTR Name, WORD Lang)
{
    PW32_MODULE m = W32ModuleFromHandle(h);
    ULONG size;
    PVOID d = W32ResourceFind(m, Name, Type, Lang, &size);
    if (!d) { W32SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND); return NULL; }
    RESINFO *r = W32Alloc(sizeof(RESINFO));
    if (!r) return NULL;
    r->Module = m;
    r->Data = d;
    r->Size = size;
    return r;
}
HRSRC WINAPI kernel32_FindResourceW(HMODULE h, LPCWSTR Name, LPCWSTR Type) { return kernel32_FindResourceExW(h, Type, Name, 0); }
HRSRC WINAPI kernel32_FindResourceExA(HMODULE h, LPCSTR Type, LPCSTR Name, WORD Lang)
{
    PWCHAR t = W32DupAtoW(Type), n = W32DupAtoW(Name);
    HRSRC r = kernel32_FindResourceExW(h, t, n, Lang);
    if (!IS_INTRESOURCE(t)) W32Free(t);
    if (!IS_INTRESOURCE(n)) W32Free(n);
    return r;
}
HRSRC WINAPI kernel32_FindResourceA(HMODULE h, LPCSTR Name, LPCSTR Type) { return kernel32_FindResourceExA(h, Type, Name, 0); }
HGLOBAL WINAPI kernel32_LoadResource(HMODULE h, HRSRC r) { UNREFERENCED_PARAMETER(h); return r ? ((RESINFO *)r)->Data : NULL; }
LPVOID WINAPI kernel32_LockResource(HGLOBAL h) { return h; }
DWORD WINAPI kernel32_SizeofResource(HMODULE h, HRSRC r) { UNREFERENCED_PARAMETER(h); return r ? ((RESINFO *)r)->Size : 0; }
BOOL WINAPI kernel32_FreeResource(HGLOBAL h) { UNREFERENCED_PARAMETER(h); return FALSE; }
BOOL WINAPI kernel32_EnumResourceNamesW(HMODULE h, LPCWSTR Type, PVOID Fn, LONG_PTR p) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(Type); UNREFERENCED_PARAMETER(Fn); UNREFERENCED_PARAMETER(p); return TRUE; }
BOOL WINAPI kernel32_EnumResourceNamesA(HMODULE h, LPCSTR Type, PVOID Fn, LONG_PTR p) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(Type); UNREFERENCED_PARAMETER(Fn); UNREFERENCED_PARAMETER(p); return TRUE; }

/* ------------------------------------------------------------ errors */
DWORD WINAPI kernel32_GetLastError(VOID) { return W32GetLastError(); }
VOID WINAPI kernel32_SetLastError(DWORD e) { W32SetLastError(e); }
VOID WINAPI kernel32_SetLastErrorEx(DWORD e, DWORD t) { UNREFERENCED_PARAMETER(t); W32SetLastError(e); }
VOID WINAPI ntdll_RtlSetLastWin32Error(DWORD e) { W32SetLastError(e); }
UINT WINAPI kernel32_SetErrorMode(UINT m) { PW32_PROCESS P = W32CurrentProcess(); UINT o = P ? P->ErrorMode : 0; if (P) P->ErrorMode = m; return o; }
UINT WINAPI kernel32_GetErrorMode(VOID) { PW32_PROCESS P = W32CurrentProcess(); return P ? P->ErrorMode : 0; }
LPTOP_LEVEL_EXCEPTION_FILTER WINAPI kernel32_SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER f)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    LPTOP_LEVEL_EXCEPTION_FILTER o = P->UnhandledFilter;
    P->UnhandledFilter = f;
    return o;
}
LONG WINAPI kernel32_UnhandledExceptionFilter(PEXCEPTION_POINTERS ep)
{
    UNREFERENCED_PARAMETER(ep);
    return EXCEPTION_EXECUTE_HANDLER;
}
#ifndef __x86_64__
VOID WINAPI kernel32_RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Args) { W32RaiseException(Code, Flags, Count, Args); }
#endif
BOOL WINAPI kernel32_IsDebuggerPresent(VOID) { return FALSE; }
BOOL WINAPI kernel32_CheckRemoteDebuggerPresent(HANDLE h, PBOOL p) { UNREFERENCED_PARAMETER(h); *p = FALSE; return TRUE; }
VOID WINAPI kernel32_DebugBreak(VOID) { DbgPrint("W32: DebugBreak\n"); }
VOID WINAPI kernel32_OutputDebugStringA(LPCSTR s) { if (s) DbgPrint("W32 debug: %s%s", s, s[0] && s[strlen(s) - 1] == '\n' ? "" : "\n"); }
VOID WINAPI kernel32_OutputDebugStringW(LPCWSTR s) { CHAR a[512]; W32WtoA(a, sizeof(a), s, -1); kernel32_OutputDebugStringA(a); }

/* the encoded pointers newer CRTs keep (XP SP2 and later) */
PVOID WINAPI kernel32_EncodePointer(PVOID p) { return (PVOID)((ULONG)p ^ 0x5A17C0DE); }
PVOID WINAPI kernel32_DecodePointer(PVOID p) { return (PVOID)((ULONG)p ^ 0x5A17C0DE); }
PVOID WINAPI kernel32_EncodeSystemPointer(PVOID p) { return kernel32_EncodePointer(p); }
PVOID WINAPI kernel32_DecodeSystemPointer(PVOID p) { return kernel32_DecodePointer(p); }
PVOID WINAPI ntdll_RtlEncodePointer(PVOID p) { return kernel32_EncodePointer(p); }
PVOID WINAPI ntdll_RtlDecodePointer(PVOID p) { return kernel32_DecodePointer(p); }

/* activation contexts (manifests): there's one kind of everything here */
HANDLE WINAPI kernel32_CreateActCtxW(PVOID a) { UNREFERENCED_PARAMETER(a); return INVALID_HANDLE_VALUE; }
HANDLE WINAPI kernel32_CreateActCtxA(PVOID a) { UNREFERENCED_PARAMETER(a); return INVALID_HANDLE_VALUE; }
BOOL WINAPI kernel32_ActivateActCtx(HANDLE h, ULONG_PTR *c) { UNREFERENCED_PARAMETER(h); if (c) *c = 1; return TRUE; }
BOOL WINAPI kernel32_DeactivateActCtx(DWORD f, ULONG_PTR c) { UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(c); return TRUE; }
VOID WINAPI kernel32_ReleaseActCtx(HANDLE h) { UNREFERENCED_PARAMETER(h); }
BOOL WINAPI kernel32_GetCurrentActCtx(HANDLE *h) { *h = NULL; return TRUE; }

/* ------------------------------------------------------------ the machine */
BOOL WINAPI kernel32_GetComputerNameW(LPWSTR Buf, LPDWORD Size)
{
    extern CHAR ShComputerName[64];
    WCHAR n[64];
    W32AtoW(n, 64, ShComputerName[0] ? ShComputerName : "APEXOS-PC", -1);
    for (PWCHAR c = n; *c; c++) *c = W32Upper(*c);
    DWORD len = (DWORD)wcslen(n);
    if (*Size <= len) { *Size = len + 1; W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    wcscpy(Buf, n);
    *Size = len;
    return TRUE;
}
BOOL WINAPI kernel32_GetComputerNameA(LPSTR Buf, LPDWORD Size)
{
    WCHAR w[64];
    DWORD n = 64;
    if (!kernel32_GetComputerNameW(w, &n)) return FALSE;
    if (*Size <= n) { *Size = n + 1; W32SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    W32WtoA(Buf, *Size, w, -1);
    *Size = n;
    return TRUE;
}
BOOL WINAPI kernel32_GetComputerNameExW(int t, LPWSTR b, LPDWORD s) { UNREFERENCED_PARAMETER(t); return kernel32_GetComputerNameW(b, s); }
BOOL WINAPI kernel32_GetComputerNameExA(int t, LPSTR b, LPDWORD s) { UNREFERENCED_PARAMETER(t); return kernel32_GetComputerNameA(b, s); }
static UINT DirOut(LPCWSTR d, LPWSTR Buf, UINT Size)
{
    UINT n = (UINT)wcslen(d);
    if (!Buf || Size <= n) return n + 1;
    wcscpy(Buf, d);
    return n;
}
static UINT DirOutA(LPCWSTR d, LPSTR Buf, UINT Size)
{
    UINT n = (UINT)wcslen(d);
    if (!Buf || Size <= n) return n + 1;
    W32WtoA(Buf, Size, d, -1);
    return n;
}
UINT WINAPI kernel32_GetWindowsDirectoryW(LPWSTR b, UINT s) { return DirOut(L"C:\\ApexOS", b, s); }
UINT WINAPI kernel32_GetWindowsDirectoryA(LPSTR b, UINT s) { return DirOutA(L"C:\\ApexOS", b, s); }
UINT WINAPI kernel32_GetSystemWindowsDirectoryW(LPWSTR b, UINT s) { return DirOut(L"C:\\ApexOS", b, s); }
UINT WINAPI kernel32_GetSystemWindowsDirectoryA(LPSTR b, UINT s) { return DirOutA(L"C:\\ApexOS", b, s); }
UINT WINAPI kernel32_GetSystemDirectoryW(LPWSTR b, UINT s) { return DirOut(L"C:\\ApexOS\\System32", b, s); }
UINT WINAPI kernel32_GetSystemDirectoryA(LPSTR b, UINT s) { return DirOutA(L"C:\\ApexOS\\System32", b, s); }
UINT WINAPI kernel32_GetSystemWow64DirectoryW(LPWSTR b, UINT s) { UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(s); W32SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return 0; }
UINT WINAPI kernel32_GetSystemWow64DirectoryA(LPSTR b, UINT s) { UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(s); W32SetLastError(ERROR_CALL_NOT_IMPLEMENTED); return 0; }
BOOL WINAPI kernel32_Wow64DisableWow64FsRedirection(PVOID *o) { if (o) *o = NULL; return TRUE; }
BOOL WINAPI kernel32_Wow64RevertWow64FsRedirection(PVOID o) { UNREFERENCED_PARAMETER(o); return TRUE; }
int WINAPI kernel32_MulDiv(int a, int b, int c)
{
    if (!c) return -1;
    LONGLONG r = (LONGLONG)a * b;
    /* rounded, like Windows */
    if ((r < 0) != (c < 0)) r -= c / 2; else r += c / 2;
    r /= c;
    return r > 0x7FFFFFFF || r < -0x7FFFFFFFLL - 1 ? -1 : (int)r;
}
typedef struct { BYTE ACLineStatus, BatteryFlag, BatteryLifePercent, Reserved1; DWORD BatteryLifeTime, BatteryFullLifeTime; } SYSTEM_POWER_STATUS;
BOOL WINAPI kernel32_GetSystemPowerStatus(SYSTEM_POWER_STATUS *s) { s->ACLineStatus = 1; s->BatteryFlag = 128; s->BatteryLifePercent = 255; s->BatteryLifeTime = s->BatteryFullLifeTime = (DWORD)-1; return TRUE; }
DWORD WINAPI kernel32_SetThreadExecutionState(DWORD f) { return f; }
LANGID WINAPI kernel32_GetSystemDefaultLangID(VOID) { return 0x0409; }
LANGID WINAPI kernel32_GetUserDefaultLangID(VOID) { return 0x0409; }
LCID WINAPI kernel32_GetSystemDefaultLCID(VOID) { return 0x0409; }
LCID WINAPI kernel32_GetUserDefaultLCID(VOID) { return 0x0409; }
LANGID WINAPI kernel32_GetUserDefaultUILanguage(VOID) { return 0x0409; }
LANGID WINAPI kernel32_GetSystemDefaultUILanguage(VOID) { return 0x0409; }
LCID WINAPI kernel32_GetThreadLocale(VOID) { return 0x0409; }
BOOL WINAPI kernel32_SetThreadLocale(LCID l) { UNREFERENCED_PARAMETER(l); return TRUE; }
LANGID WINAPI kernel32_SetThreadUILanguage(LANGID l) { UNREFERENCED_PARAMETER(l); return 0x0409; }
LANGID WINAPI kernel32_GetThreadUILanguage(VOID) { return 0x0409; }
LCID WINAPI kernel32_ConvertDefaultLocale(LCID l) { return l ? l : 0x0409; }
BOOL WINAPI kernel32_IsValidLocale(LCID l, DWORD f) { UNREFERENCED_PARAMETER(f); return (l & 0x3FF) == 0x09 || l == 0x0400 || l == 0x0800 || l == 0; }
int WINAPI kernel32_GetUserGeoID(DWORD c) { UNREFERENCED_PARAMETER(c); return 244; }
