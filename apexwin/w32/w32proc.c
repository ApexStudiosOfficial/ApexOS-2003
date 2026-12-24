/*
 * w32proc.c - Windows programs: processes, threads, the image loader and exceptions.
 *
 * Loading: the .exe is mapped into the low 2 GB where it was linked to run (most Windows
 * programs can't move: their relocations were stripped), its DLLs next to it, and every
 * import is bound - to ApexOS's own kernel32/user32/gdi32/... (W32Exports, generated from
 * the functions in this folder), to a DLL that came with the program, or to a stub that
 * explains which function is missing. DLL entry points and the program's entry point run
 * on the program's main thread, on its own 1 MB stack.
 *
 * Threads: a Windows thread is a kernel thread whose %fs points at its TEB (exception
 * list, TLS slots, last error). It runs the program on a stack in the low 2 GB.
 *
 * Exceptions: a fault becomes an EXCEPTION_RECORD and CONTEXT, and the thread is sent to
 * W32ExceptionStub, which walks the program's handler chain (fs:[0]) like ntdll does. An
 * exception nobody handles ends the program with "has stopped working", not ApexOS.
 *
 * Ending: ExitProcess marks the process; its threads leave at their next wait or call into
 * the system, or at the next clock tick if they are running the program's own code.
 */
#include "w32.h"
#include "../appcompat.h"

/* the stubs and hooks below are entered from assembly with the 32-bit cdecl convention (x86-64 has just the one) */
#ifdef __x86_64__
#define W32_CDECL
#else
#define W32_CDECL __attribute__((cdecl))
#endif
#ifndef STATUS_VIRUS_INFECTED
#define STATUS_VIRUS_INFECTED ((NTSTATUS)0xC0000906)
#endif

LIST_ENTRY W32Processes;
FAST_MUTEX W32ListLock;
BOOLEAN W32Ready, W32Trace;
#ifdef APEX_WOW64
static ULONG W32NextPid = 0x8400;          /* 32-bit programs on 64-bit ApexOS: their own numbers */
#else
static ULONG W32NextPid = 0x400;
#endif
static KEVENT LoaderFree;                   /* the loader lock: recursive, any process */
static PKTHREAD LoaderOwner;
static LONG LoaderDepth;

extern BOOLEAN (*KiW32FaultHandler)(PKTRAP_FRAME Frame, ULONG Code, ULONG Address, BOOLEAN KernelCode);
extern VOID (*KiW32ClockHook)(PKTRAP_FRAME Frame);
VOID W32RunOnStack(PVOID Func, PVOID Arg, PVOID StackTop);
VOID W32ExceptionStub(VOID);
VOID W32KillStub(VOID);
VOID W32Continue(PCONTEXT Ctx) DECLSPEC_NORETURN;
VOID W32LeaveStack(ULONG_PTR NewStack, PVOID Func, ULONG_PTR Arg) DECLSPEC_NORETURN;
BOOL W32CallDllMain(PVOID Entry, PVOID Inst, ULONG Reason, PVOID Reserved);
DWORD W32CallHandler(PVOID Handler, PEXCEPTION_RECORD Rec, PVOID Frame, PCONTEXT Ctx, PVOID Dispatcher);

typedef struct { const char *Dll, *Name; void *Address; unsigned short Ordinal; } W32_EXPORT;
extern const W32_EXPORT W32Exports[];
extern const unsigned W32ExportCount;

/* ------------------------------------------------------------ PE */
#pragma pack(push, 1)
typedef struct { USHORT e_magic; USHORT pad[29]; LONG e_lfanew; } DOS_HDR;
typedef struct { USHORT Machine, NumberOfSections; ULONG TimeDateStamp, PointerToSymbolTable, NumberOfSymbols;
                 USHORT SizeOfOptionalHeader, Characteristics; } FILE_HDR;
typedef struct { ULONG VirtualAddress, Size; } DATA_DIR;
/* the optional header of this architecture's programs: PE32 (x86) or PE32+ (x86-64) */
#ifdef __x86_64__
typedef struct {
    USHORT Magic; UCHAR MajorLinker, MinorLinker; ULONG SizeOfCode, SizeOfInitializedData, SizeOfUninitializedData,
    AddressOfEntryPoint, BaseOfCode; ULONGLONG ImageBase; ULONG SectionAlignment, FileAlignment;
    USHORT MajorOs, MinorOs, MajorImage, MinorImage, MajorSubsystem, MinorSubsystem;
    ULONG Win32Version, SizeOfImage, SizeOfHeaders, CheckSum; USHORT Subsystem, DllCharacteristics;
    ULONGLONG SizeOfStackReserve, SizeOfStackCommit, SizeOfHeapReserve, SizeOfHeapCommit; ULONG LoaderFlags, NumberOfRvaAndSizes;
    DATA_DIR Dir[16];
} OPT_HDR;
#define PE_MAGIC        0x20B
#define PE_MACHINE      0x8664
#define PE_ORDINAL_FLAG 0x8000000000000000ull
#else
typedef struct {
    USHORT Magic; UCHAR MajorLinker, MinorLinker; ULONG SizeOfCode, SizeOfInitializedData, SizeOfUninitializedData,
    AddressOfEntryPoint, BaseOfCode, BaseOfData, ImageBase, SectionAlignment, FileAlignment;
    USHORT MajorOs, MinorOs, MajorImage, MinorImage, MajorSubsystem, MinorSubsystem;
    ULONG Win32Version, SizeOfImage, SizeOfHeaders, CheckSum; USHORT Subsystem, DllCharacteristics;
    ULONG SizeOfStackReserve, SizeOfStackCommit, SizeOfHeapReserve, SizeOfHeapCommit, LoaderFlags, NumberOfRvaAndSizes;
    DATA_DIR Dir[16];
} OPT_HDR;
#define PE_MAGIC        0x10B
#define PE_MACHINE      0x14C
#define PE_ORDINAL_FLAG 0x80000000u
#endif
typedef struct { CHAR Name[8]; ULONG VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData, PointerToRelocations,
                 PointerToLinenumbers; USHORT NumberOfRelocations, NumberOfLinenumbers; ULONG Characteristics; } SECTION_HDR;
typedef struct { ULONG OriginalFirstThunk, TimeDateStamp, ForwarderChain, Name, FirstThunk; } IMPORT_DESC;
typedef struct { ULONG Characteristics, TimeDateStamp; USHORT Major, Minor; ULONG Name, Base, NumberOfFunctions, NumberOfNames,
                 AddressOfFunctions, AddressOfNames, AddressOfNameOrdinals; } EXPORT_DIR;
typedef struct { ULONG_PTR StartAddressOfRawData, EndAddressOfRawData, AddressOfIndex, AddressOfCallBacks; ULONG SizeOfZeroFill,
                 Characteristics; } TLS_DIR;
typedef struct { ULONG Characteristics, TimeDateStamp; USHORT Major, Minor; USHORT NumberOfNamedEntries, NumberOfIdEntries; } RES_DIR;
typedef struct { ULONG Name, OffsetToData; } RES_ENTRY;
typedef struct { ULONG OffsetToData, Size, CodePage, Reserved; } RES_DATA;
#pragma pack(pop)
#define DIR_EXPORT   0
#define DIR_IMPORT   1
#define DIR_RESOURCE 2
#define DIR_EXCEPTION 3
#define DIR_RELOC    5
#define DIR_TLS      9
#define IMAGE_FILE_RELOCS_STRIPPED 0x0001
#define IMAGE_FILE_DLL             0x2000

#define DLL_PROCESS_DETACH 0
#define DLL_PROCESS_ATTACH 1
#define DLL_THREAD_ATTACH  2
#define DLL_THREAD_DETACH  3

/* ------------------------------------------------------------ small helpers */
PW32_THREAD W32CurrentThread(VOID) { return (PW32_THREAD)KeGetCurrentThread()->W32Thread; }
PW32_PROCESS W32CurrentProcess(VOID) { PW32_THREAD t = W32CurrentThread(); return t ? t->Process : NULL; }
VOID W32SetLastError(DWORD Error) { PW32_TEB teb = W32Teb(); if (teb) teb->LastErrorValue = Error; }
DWORD W32GetLastError(VOID) { PW32_TEB teb = W32Teb(); return teb ? teb->LastErrorValue : 0; }

DWORD W32ErrorFromStatus(NTSTATUS s)
{
    switch (s) {
    case STATUS_SUCCESS: return ERROR_SUCCESS;
    case STATUS_OBJECT_NAME_NOT_FOUND: case STATUS_NO_SUCH_FILE: return ERROR_FILE_NOT_FOUND;
    case STATUS_OBJECT_PATH_NOT_FOUND: case STATUS_NOT_A_DIRECTORY: return ERROR_PATH_NOT_FOUND;
    case STATUS_ACCESS_DENIED: case STATUS_CANNOT_DELETE: case STATUS_FILE_IS_A_DIRECTORY: return ERROR_ACCESS_DENIED;
    case STATUS_OBJECT_NAME_COLLISION: return ERROR_ALREADY_EXISTS;
    case STATUS_DISK_FULL: return ERROR_DISK_FULL;
    case STATUS_MEDIA_WRITE_PROTECTED: return ERROR_WRITE_PROTECT;
    case STATUS_NO_MEDIA_IN_DEVICE: case STATUS_DEVICE_NOT_READY: return ERROR_NOT_READY;
    case STATUS_INSUFFICIENT_RESOURCES: case STATUS_NO_MEMORY: return ERROR_NOT_ENOUGH_MEMORY;
    case STATUS_INVALID_HANDLE: return ERROR_INVALID_HANDLE;
    case STATUS_END_OF_FILE: return ERROR_HANDLE_EOF;
    case STATUS_DIRECTORY_NOT_EMPTY: return ERROR_DIR_NOT_EMPTY;
    case STATUS_OBJECT_NAME_INVALID: return ERROR_INVALID_NAME;
    case STATUS_NO_MORE_FILES: return ERROR_NO_MORE_FILES;
    case STATUS_INVALID_PARAMETER: return ERROR_INVALID_PARAMETER;
    case STATUS_NOT_SUPPORTED: case STATUS_NOT_IMPLEMENTED: return ERROR_NOT_SUPPORTED;
    case STATUS_TIMEOUT: return ERROR_TIMEOUT;
    }
    return ERROR_INVALID_FUNCTION;
}

static VOID LoaderLock(VOID)
{
    PKTHREAD me = KeGetCurrentThread();
    for (;;) {
        ULONG f = KiDisableInterrupts();
        if (!LoaderOwner || LoaderOwner == me) { LoaderOwner = me; LoaderDepth++; KiRestoreInterrupts(f); return; }
        KeClearEvent(&LoaderFree);
        KiRestoreInterrupts(f);
        KeWaitForSingleObject(&LoaderFree, Executive, KernelMode, FALSE, NULL);
    }
}

static VOID LoaderUnlock(VOID)
{
    ULONG f = KiDisableInterrupts();
    if (--LoaderDepth == 0) { LoaderOwner = NULL; KeSetEvent(&LoaderFree, 0, FALSE); }
    KiRestoreInterrupts(f);
}

/* ------------------------------------------------------------ handles */
PW32_OBJECT W32NewObject(W32_HTYPE Type)
{
    PW32_OBJECT o = ExAllocatePoolZero(NonPagedPool, sizeof(W32_OBJECT), 'bO23');
    if (!o) return NULL;
    o->Type = Type;
    o->Refs = 1;
    return o;
}

HANDLE W32NewHandle(PW32_OBJECT Obj) { return W32NewHandleIn(W32CurrentProcess(), Obj); }

HANDLE W32NewHandleIn(PW32_PROCESS P, PW32_OBJECT Obj)
{
    if (!P || !Obj) { if (Obj) W32DerefObject(Obj); W32SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    ExAcquireFastMutex(&P->Lock);
    for (ULONG i = 1; i < W32_MAX_HANDLES; i++)
        if (!P->Handles[i]) {
            P->Handles[i] = Obj;
            ExReleaseFastMutex(&P->Lock);
            return (HANDLE)(ULONG_PTR)(i * 4);
        }
    ExReleaseFastMutex(&P->Lock);
    W32DerefObject(Obj);
    W32SetLastError(ERROR_TOO_MANY_OPEN_FILES);
    return NULL;
}

static VOID FreeObject(PW32_OBJECT o)
{
    switch (o->Type) {
    case W32H_FILE: if (o->File.Zw) ZwClose(o->File.Zw); break;
    case W32H_FIND: if (o->Find.Zw) ZwClose(o->Find.Zw); if (o->Find.Buf) ExFreePool(o->Find.Buf); break;
    case W32H_TIMER: KeCancelTimer(&o->Timer.Timer); break;
    case W32H_MAPPING:
        if (o->Mapping.Data && !o->Mapping.File) { /* pagefile-backed: the views keep the memory */ }
        break;
    default: break;
    }
    ExFreePool(o);
}

VOID W32DerefObject(PW32_OBJECT o)
{
    if (o && InterlockedDecrement(&o->Refs) == 0) FreeObject(o);
}

PW32_OBJECT W32Ref(HANDLE h, W32_HTYPE Type)
{
    PW32_PROCESS P = W32CurrentProcess();
    ULONG i = (ULONG)(ULONG_PTR)h / 4;
    if (!P || ((ULONG_PTR)h & 3) || i == 0 || i >= W32_MAX_HANDLES) { W32SetLastError(ERROR_INVALID_HANDLE); return NULL; }
    ExAcquireFastMutex(&P->Lock);
    PW32_OBJECT o = P->Handles[i];
    if (o && (Type == W32H_FREE || o->Type == Type)) InterlockedIncrement(&o->Refs);
    else o = NULL;
    ExReleaseFastMutex(&P->Lock);
    if (!o) W32SetLastError(ERROR_INVALID_HANDLE);
    return o;
}

BOOL W32CloseHandle(HANDLE h)
{
    PW32_PROCESS P = W32CurrentProcess();
    ULONG i = (ULONG)(ULONG_PTR)h / 4;
    if (!P || ((ULONG_PTR)h & 3) || i == 0 || i >= W32_MAX_HANDLES) { W32SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    ExAcquireFastMutex(&P->Lock);
    PW32_OBJECT o = P->Handles[i];
    P->Handles[i] = NULL;
    ExReleaseFastMutex(&P->Lock);
    if (!o) { W32SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    W32DerefObject(o);
    return TRUE;
}

/* ------------------------------------------------------------ waiting */
static BOOLEAN MutexTryAcquire(PW32_OBJECT o)
{
    PKTHREAD me = KeGetCurrentThread();
    ULONG f = KiDisableInterrupts();
    BOOLEAN ok = FALSE;
    if (!o->Mutex.Owner || o->Mutex.Owner == me) {
        o->Mutex.Owner = me;
        o->Mutex.Count++;
        KeClearEvent(&o->Mutex.Free);
        ok = TRUE;
    }
    KiRestoreInterrupts(f);
    return ok;
}

static BOOLEAN ObjectSignalled(PW32_OBJECT o)
{
    switch (o->Type) {
    case W32H_EVENT: return KeReadStateEvent(&o->Event.Event) != 0;
    case W32H_SEMAPHORE: return o->Semaphore.Sem.Header.SignalState > 0;
    case W32H_THREAD: return o->Thread.T == NULL || o->Thread.T->Exited;
    case W32H_PROCESS: return o->Process.P == NULL || KeReadStateEvent(&o->Process.P->ExitedEvent) != 0;
    case W32H_TIMER: return o->Timer.Timer.Header.SignalState != 0;
    case W32H_MUTEX: return !o->Mutex.Owner || o->Mutex.Owner == KeGetCurrentThread();
    default: return TRUE;                   /* files and the like are always signalled */
    }
}

static PVOID DispatcherOf(PW32_OBJECT o, PW32_PROCESS P)
{
    switch (o->Type) {
    case W32H_EVENT: return &o->Event.Event;
    case W32H_SEMAPHORE: return &o->Semaphore.Sem;
    case W32H_MUTEX: return &o->Mutex.Free;
    case W32H_TIMER: return &o->Timer.Timer;
    case W32H_THREAD: return o->Thread.T ? (PVOID)&o->Thread.T->DoneEvent : NULL;
    case W32H_PROCESS: return o->Process.P ? (PVOID)&o->Process.P->ExitedEvent : NULL;
    default: UNREFERENCED_PARAMETER(P); return NULL;
    }
}

/* consume a signal the way Windows does: auto-reset events, semaphores, mutexes */
static VOID Consume(PW32_OBJECT o)
{
    if (o->Type == W32H_EVENT && !o->Event.Manual) KeClearEvent(&o->Event.Event);
    else if (o->Type == W32H_SEMAPHORE) {
        ULONG f = KiDisableInterrupts();
        if (o->Semaphore.Sem.Header.SignalState > 0) o->Semaphore.Sem.Header.SignalState--;
        KiRestoreInterrupts(f);
    } else if (o->Type == W32H_MUTEX) MutexTryAcquire(o);
}

/* WAIT_OBJECT_0 + n in Which (Count for the extra event), or STATUS_TIMEOUT */
NTSTATUS W32WaitObjects(ULONG Count, PW32_OBJECT *Objs, BOOLEAN All, ULONG Ms, BOOLEAN Alertable, PKEVENT Extra, PULONG Which)
{
    PW32_PROCESS P = W32CurrentProcess();
    ULONGLONG deadline = Ms == INFINITE ? ~0ULL : KeQueryTickCount() + Ms;
    UNREFERENCED_PARAMETER(Alertable);
    for (;;) {
        if (P && P->Exiting) W32CheckExit();
        ULONG f = KiDisableInterrupts();
        if (All && Count) {
            BOOLEAN every = TRUE;
            for (ULONG i = 0; i < Count; i++) if (!ObjectSignalled(Objs[i])) every = FALSE;
            if (every) {
                for (ULONG i = 0; i < Count; i++) Consume(Objs[i]);
                KiRestoreInterrupts(f);
                *Which = 0;
                return STATUS_SUCCESS;
            }
        } else {
            for (ULONG i = 0; i < Count; i++)
                if (ObjectSignalled(Objs[i])) {
                    Consume(Objs[i]);
                    KiRestoreInterrupts(f);
                    *Which = i;
                    return STATUS_SUCCESS;
                }
        }
        if (Extra && KeReadStateEvent(Extra)) { KiRestoreInterrupts(f); *Which = Count; return STATUS_SUCCESS; }
        KiRestoreInterrupts(f);
        ULONGLONG now = KeQueryTickCount();
        if (now >= deadline) { *Which = WAIT_TIMEOUT; return STATUS_TIMEOUT; }
        /* sleep until something might have changed */
        PVOID objs[8];
        PW32_OBJECT owner[8];
        ULONG n = 0;
        BOOLEAN poll = All || Count > 5;
        for (ULONG i = 0; i < Count && n < 5; i++) {
            PVOID d = DispatcherOf(Objs[i], P);
            if (d) { owner[n] = Objs[i]; objs[n++] = d; } else poll = TRUE;
        }
        if (Extra) { owner[n] = NULL; objs[n++] = Extra; }
        if (P) { owner[n] = NULL; objs[n++] = &P->ExitingEvent; }
        ULONGLONG left = deadline - now;
        if (poll) left = MIN(left, 15ULL);
        if (!n) { KeSleepMs((ULONG)MIN(left, 15ULL)); continue; }
        NTSTATUS ws;
        if (deadline == ~0ULL && !poll) {
            ws = KeWaitForMultipleObjects(n, objs, WaitAny, UserRequest, KernelMode, FALSE, NULL, NULL);
        } else {
            LARGE_INTEGER t;
            t.QuadPart = KE_MS_TO_RELATIVE(MIN(left, 0x7FFFFFFFULL));
            ws = KeWaitForMultipleObjects(n, objs, WaitAny, UserRequest, KernelMode, FALSE, &t, NULL);
        }
        /* the kernel's wait took a semaphore's count: give it back, and the check above takes it
           the Windows way (otherwise the signal is lost and the wait never ends) */
        if ((ULONG)ws < n && owner[ws]) {
            ULONG g = KiDisableInterrupts();
            if (owner[ws]->Type == W32H_SEMAPHORE) owner[ws]->Semaphore.Sem.Header.SignalState++;
            else if (owner[ws]->Type == W32H_EVENT && !owner[ws]->Event.Manual) owner[ws]->Event.Event.Header.SignalState = 1;
            else if (owner[ws]->Type == W32H_TIMER && !owner[ws]->Timer.Manual) owner[ws]->Timer.Timer.Header.SignalState = 1;
            KiRestoreInterrupts(g);
        }
    }
}

PW32_THREAD W32FindThreadById(DWORD Tid)
{
    PW32_THREAD found = NULL;
    ExAcquireFastMutex(&W32ListLock);
    for (PLIST_ENTRY e = W32Processes.Flink; e != &W32Processes && !found; e = e->Flink) {
        PW32_PROCESS P = CONTAINING_RECORD(e, W32_PROCESS, Link);
        for (PLIST_ENTRY f = P->Threads.Flink; f != &P->Threads; f = f->Flink) {
            PW32_THREAD t = CONTAINING_RECORD(f, W32_THREAD, Link);
            if (t->Tid == Tid && !t->Exited) { found = t; break; }
        }
    }
    ExReleaseFastMutex(&W32ListLock);
    return found;
}

BOOLEAN W32ProcessExiting(VOID)
{
    PW32_PROCESS P = W32CurrentProcess();
    return P && P->Exiting;
}

/* ------------------------------------------------------------ the built-in DLLs */
static const struct { PCSTR Alias, Dll; } DllAliases[] = {
    { "msvcrt20", "msvcrt" }, { "msvcrt40", "msvcrt" }, { "msvcr70", "msvcrt" }, { "msvcr71", "msvcrt" },
    { "msvcr80", "msvcrt" }, { "msvcr90", "msvcrt" }, { "msvcr100", "msvcrt" }, { "msvcr110", "msvcrt" },
    { "msvcr120", "msvcrt" }, { "crtdll", "msvcrt" }, { "ucrtbase", "msvcrt" }, { "kernelbase", "kernel32" },
    { "vcruntime140", "msvcrt" }, { "vcruntime140_1", "msvcrt" }, { "vcruntime140d", "msvcrt" }, { "vcruntime140_1d", "msvcrt" }, { "ucrtbased", "msvcrt" }, { "msvcr140", "msvcrt" },
    { "user", "user32" }, { "gdi", "gdi32" }, { "comctl32.ocx", "comctl32" }, { "winspool.drv", "winspool" },
    { "wsock32", "ws2_32" }, { "hhctrl.ocx", "hhctrl" }, { "msvfw32", "msvfw32" },
    { "xinput1_1", "xinput" }, { "xinput1_2", "xinput" }, { "xinput1_3", "xinput" }, { "xinput1_4", "xinput" }, { "xinput9_1_0", "xinput" },
};

static VOID DllKey(PCSTR In, PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    for (; *In && n + 1 < Size; In++) Out[n++] = (*In >= 'A' && *In <= 'Z') ? *In + 32 : *In;
    Out[n] = 0;
    PCHAR leaf = strrchr(Out, '\\');
    if (leaf) memmove(Out, leaf + 1, strlen(leaf + 1) + 1);
    for (ULONG i = 0; i < ARRAYSIZE(DllAliases); i++)
        if (!strcmp(Out, DllAliases[i].Alias)) { strcpy(Out, DllAliases[i].Dll); return; }
    n = (ULONG)strlen(Out);
    if (n > 4 && (!strcmp(Out + n - 4, ".dll") || !strcmp(Out + n - 4, ".drv") || !strcmp(Out + n - 4, ".exe"))) Out[n - 4] = 0;
    for (ULONG i = 0; i < ARRAYSIZE(DllAliases); i++)
        if (!strcmp(Out, DllAliases[i].Alias)) { strcpy(Out, DllAliases[i].Dll); return; }
    if (!strncmp(Out, "api-ms-win-crt-", 15)) strcpy(Out, "msvcrt");
    else if (!strncmp(Out, "api-ms-win-core-", 16)) strcpy(Out, "kernel32");
}

static LONG FindFirstOfDll(PCSTR Key)
{
    LONG lo = 0, hi = (LONG)W32ExportCount;
    while (lo < hi) {
        LONG mid = (lo + hi) / 2;
        if (strcmp(W32Exports[mid].Dll, Key) < 0) lo = mid + 1; else hi = mid;
    }
    return lo < (LONG)W32ExportCount && !strcmp(W32Exports[lo].Dll, Key) ? lo : -1;
}

BOOLEAN W32IsBuiltinDll(PCSTR Dll)
{
    CHAR key[64];
    DllKey(Dll, key, sizeof(key));
    if (FindFirstOfDll(key) >= 0) return TRUE;
    /* DLLs ApexOS knows by name even when nothing in them is used yet */
    static const PCSTR known[] = { "kernel32", "user32", "gdi32", "msvcrt", "comdlg32", "shell32", "advapi32", "winmm",
                                   "comctl32", "ole32", "oleaut32", "version", "msimg32", "imm32", "shlwapi", "ntdll" };
    for (ULONG i = 0; i < ARRAYSIZE(known); i++) if (!strcmp(key, known[i])) return TRUE;
    return FALSE;
}

static PVOID FindBuiltinExact(PCSTR Dll, PCSTR Name, ULONG Ordinal);
PVOID W32FindBuiltin(PCSTR Dll, PCSTR Name, ULONG Ordinal)
{
    PVOID a = FindBuiltinExact(Dll, Name, Ordinal);
    /* "Name@8" as some linkers leave stdcall imports: try the plain name */
    if (!a && Name && Name[0] != '?') {
        PCSTR at = strrchr(Name, '@');
        if (at && at > Name && at[1] >= '0' && at[1] <= '9' && at - Name < 64) {
            CHAR plain[64];
            memcpy(plain, Name, at - Name);
            plain[at - Name] = 0;
            a = FindBuiltinExact(Dll, plain, Ordinal);
        }
    }
    return a;
}
static PVOID FindBuiltinExact(PCSTR Dll, PCSTR Name, ULONG Ordinal)
{
    CHAR key[64];
    DllKey(Dll, key, sizeof(key));
    LONG first = FindFirstOfDll(key);
    if (first < 0) return NULL;
    if (!Name) {
        for (ULONG i = (ULONG)first; i < W32ExportCount && !strcmp(W32Exports[i].Dll, key); i++)
            if (W32Exports[i].Ordinal == Ordinal) return W32Exports[i].Address;
        return NULL;
    }
    LONG lo = first, hi = first;
    while ((ULONG)hi < W32ExportCount && !strcmp(W32Exports[hi].Dll, key)) hi++;
    while (lo < hi) {
        LONG mid = (lo + hi) / 2;
        int c = strcmp(W32Exports[mid].Name, Name);
        if (!c) return W32Exports[mid].Address;
        if (c < 0) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

/* a function the program imports that ApexOS doesn't have: a stub that says so when called */
typedef struct _W32_STUB {
    UCHAR Code[16];
    CHAR Dll[32], Name[64];
} W32_STUB;

VOID W32Unimplemented(PCSTR Dll, PCSTR Name)
{
    PW32_PROCESS P = W32CurrentProcess();
    DbgPrint("W32: %s called %s!%s, which Apex99 doesn't have\n", P ? P->Name : "?", Dll, Name);
    CHAR what[160];
    _snprintf(what, sizeof(what), "it used %s from %s, which Apex99 doesn't have yet", Name, Dll);
    W32Crash(what);
}

static VOID W32_CDECL __attribute__((used)) W32StubEntry(W32_STUB *s) { W32Unimplemented(s->Dll, s->Name); }

static PVOID MakeStub(PCSTR Dll, PCSTR Name, ULONG Ordinal)
{
    W32_STUB *s = ExAllocatePoolZero(NonPagedPool, sizeof(W32_STUB), 'bS23');
    if (!s) return NULL;
    strncpy(s->Dll, Dll, sizeof(s->Dll) - 1);
    if (Name) strncpy(s->Name, Name, sizeof(s->Name) - 1);
    else _snprintf(s->Name, sizeof(s->Name), "#%u", Ordinal);
    /* push s; call W32StubEntry; (never returns) */
    s->Code[0] = 0x68;
    *(PULONG)(s->Code + 1) = (ULONG)s;
    s->Code[5] = 0xE8;
    *(PLONG)(s->Code + 6) = (LONG)((ULONG)W32StubEntry - ((ULONG)s->Code + 10));
    s->Code[10] = 0xCC;
    return s->Code;
}

/* ------------------------------------------------------------ modules */
PW32_MODULE W32FindModule(PW32_PROCESS P, PVOID Base)
{
    if (!P) return NULL;
    for (ULONG i = 0; i < P->ModuleCount; i++) if (P->Modules[i]->Base == Base) return P->Modules[i];
    return NULL;
}

PW32_MODULE W32ModuleFromHandle(HMODULE h)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) return NULL;
    if (!h) return P->Exe;
    PW32_MODULE m = W32FindModule(P, h);
    if (m) return m;
    /* an address inside a module (some programs pass one) */
    for (ULONG i = 0; i < P->ModuleCount; i++) {
        PW32_MODULE x = P->Modules[i];
        if ((PUCHAR)h >= x->Base && (PUCHAR)h < x->Base + x->Size) return x;
    }
    return NULL;
}

PW32_MODULE W32FindModuleByName(PW32_PROCESS P, PCWSTR Name)
{
    if (!P || !Name) return NULL;
    CHAR a[MAX_PATH], key[64], mk[64];
    W32WtoA(a, sizeof(a), Name, -1);
    DllKey(a, key, sizeof(key));
    for (ULONG i = 0; i < P->ModuleCount; i++) {
        DllKey(P->Modules[i]->Name, mk, sizeof(mk));
        if (!strcmp(mk, key)) return P->Modules[i];
    }
    return NULL;
}

static PW32_MODULE AddBuiltinModule(PW32_PROCESS P, PCSTR Dll)
{
    CHAR key[64];
    DllKey(Dll, key, sizeof(key));
    for (ULONG i = 0; i < P->ModuleCount; i++) {
        CHAR mk[64];
        DllKey(P->Modules[i]->Name, mk, sizeof(mk));
        if (P->Modules[i]->Builtin && !strcmp(mk, key)) return P->Modules[i];
    }
    if (P->ModuleCount >= W32_MAX_MODULES) return NULL;
    PW32_MODULE m = ExAllocatePoolZero(NonPagedPool, sizeof(W32_MODULE), 'dM23');
    /* a module needs an address that looks like one: a page with an MZ/PE header */
    PUCHAR page = W32VirtualAlloc(P, 0, PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!m || !page) { if (m) ExFreePool(m); return NULL; }
    page[0] = 'M'; page[1] = 'Z';
    *(PULONG)(page + 0x3C) = 0x40;
    memcpy(page + 0x40, "PE\0\0", 4);
    FILE_HDR *fh = (FILE_HDR *)(page + 0x44);
    fh->Machine = PE_MACHINE;
    fh->SizeOfOptionalHeader = sizeof(OPT_HDR);
    fh->Characteristics = IMAGE_FILE_DLL | (sizeof(PVOID) == 8 ? 0x0022 : 0x0102);
    OPT_HDR *oh = (OPT_HDR *)(fh + 1);
    oh->Magic = PE_MAGIC;
    oh->ImageBase = (ULONG_PTR)page;
    oh->SizeOfImage = PAGE_SIZE;
    oh->Subsystem = 2;
    oh->MajorOs = 5; oh->MinorOs = 1;
    m->Base = page;
    m->Size = PAGE_SIZE;
    m->IsDll = m->Builtin = m->Initialized = TRUE;
    m->RefCount = 1;
    m->TlsIndex = ~0u;
    _snprintf(m->Name, sizeof(m->Name), "%s.dll", key);
    for (PCHAR c = m->Name; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    W32Swprintf(m->Path, MAX_PATH, L"C:\\ApexOS\\System32\\%S", m->Name);
    P->Modules[P->ModuleCount++] = m;
    return m;
}

static BOOLEAN InImage(ULONG Rva, ULONG Len, ULONG Size) { return Rva < Size && Len <= Size - Rva; }

PVOID W32GetProcAddress(PW32_MODULE M, LPCSTR Name)
{
    if (!M) return NULL;
    BOOLEAN byOrd = IS_INTRESOURCE(Name);
    if (M->Builtin) {
        PVOID a = W32FindBuiltin(M->Name, byOrd ? NULL : Name, (ULONG)(ULONG_PTR)Name);
        PW32_PROCESS P = W32CurrentProcess();
        return a && P ? W32ProcessData(P, a) : a;
    }
    if (!M->ExportRva || !InImage(M->ExportRva, sizeof(EXPORT_DIR), M->Size)) return NULL;
    EXPORT_DIR *ed = (EXPORT_DIR *)(M->Base + M->ExportRva);
    PULONG funcs = (PULONG)(M->Base + ed->AddressOfFunctions);
    ULONG idx = ~0u;
    if (byOrd) idx = (ULONG)(ULONG_PTR)Name - ed->Base;
    else {
        PULONG names = (PULONG)(M->Base + ed->AddressOfNames);
        PUSHORT ords = (PUSHORT)(M->Base + ed->AddressOfNameOrdinals);
        LONG lo = 0, hi = (LONG)ed->NumberOfNames;
        while (lo < hi) {
            LONG mid = (lo + hi) / 2;
            int c = strcmp((PCSTR)(M->Base + names[mid]), Name);
            if (!c) { idx = ords[mid]; break; }
            if (c < 0) lo = mid + 1; else hi = mid;
        }
        if (idx == ~0u)     /* not sorted after all? */
            for (ULONG i = 0; i < ed->NumberOfNames; i++)
                if (!strcmp((PCSTR)(M->Base + names[i]), Name)) { idx = ords[i]; break; }
    }
    if (idx >= ed->NumberOfFunctions || !funcs[idx]) return NULL;
    ULONG rva = funcs[idx];
    if (rva >= M->ExportRva && rva < M->ExportRva + M->ExportSize) {
        /* forwarded: "NTDLL.RtlAllocateHeap" */
        CHAR dll[64], fn[96];
        PCSTR fwd = (PCSTR)(M->Base + rva), dot = strchr(fwd, '.');
        if (!dot || dot - fwd >= (LONG)sizeof(dll) - 5) return NULL;
        memcpy(dll, fwd, dot - fwd);
        dll[dot - fwd] = 0;
        strncpy(fn, dot + 1, sizeof(fn) - 1);
        fn[sizeof(fn) - 1] = 0;
        PVOID b = W32FindBuiltin(dll, fn[0] == '#' ? NULL : fn, 0);
        if (b) return b;
        WCHAR wdll[80];
        W32Swprintf(wdll, 80, L"%S.dll", dll);
        NTSTATUS st;
        PW32_MODULE target = W32LoadLibrary(wdll, FALSE, &st);
        return target ? W32GetProcAddress(target, fn) : NULL;
    }
    return M->Base + rva;
}

/* resources: Type, then Name, then language */
static RES_ENTRY *ResFind(PUCHAR Root, RES_DIR *Dir, LPCWSTR Name, ULONG Size)
{
    RES_ENTRY *e = (RES_ENTRY *)(Dir + 1);
    ULONG named = Dir->NumberOfNamedEntries, total = named + Dir->NumberOfIdEntries;
    if ((PUCHAR)(e + total) > Root + Size) return NULL;
    if (IS_INTRESOURCE(Name)) {
        for (ULONG i = named; i < total; i++) if ((e[i].Name & 0xFFFF) == (ULONG)(ULONG_PTR)Name && !(e[i].Name & 0x80000000)) return &e[i];
        return NULL;
    }
    if (Name[0] == L'#') {        /* "#123" */
        ULONG v = 0;
        for (LPCWSTR p = Name + 1; *p >= L'0' && *p <= L'9'; p++) v = v * 10 + (*p - L'0');
        return ResFind(Root, Dir, (LPCWSTR)(ULONG_PTR)v, Size);
    }
    for (ULONG i = 0; i < named; i++) {
        if (!(e[i].Name & 0x80000000)) continue;
        ULONG off = e[i].Name & 0x7FFFFFFF;
        if (off + 2 > Size) continue;
        USHORT len = *(PUSHORT)(Root + off);
        PCWSTR s = (PCWSTR)(Root + off + 2);
        if (off + 2 + len * 2 > Size) continue;
        ULONG k = 0;
        for (; k < len && Name[k]; k++) if (W32Upper(s[k]) != W32Upper(Name[k])) break;
        if (k == len && !Name[k]) return &e[i];
    }
    return NULL;
}

PVOID W32ResourceFind(PW32_MODULE M, LPCWSTR Name, LPCWSTR Type, WORD Lang, PULONG Size)
{
    if (!M || !M->ResourceRva || M->Builtin) return NULL;
    PUCHAR root = M->Base + M->ResourceRva;
    ULONG size = M->ResourceSize;
    RES_ENTRY *t = ResFind(root, (RES_DIR *)root, Type, size);
    if (!t || !(t->OffsetToData & 0x80000000)) return NULL;
    RES_DIR *nd = (RES_DIR *)(root + (t->OffsetToData & 0x7FFFFFFF));
    RES_ENTRY *n = ResFind(root, nd, Name, size);
    if (!n || !(n->OffsetToData & 0x80000000)) return NULL;
    RES_DIR *ld = (RES_DIR *)(root + (n->OffsetToData & 0x7FFFFFFF));
    RES_ENTRY *le = (RES_ENTRY *)(ld + 1), *pick = NULL;
    ULONG total = ld->NumberOfNamedEntries + ld->NumberOfIdEntries;
    for (ULONG i = 0; i < total; i++) {
        if (!pick) pick = &le[i];
        if (Lang && (le[i].Name & 0xFFFF) == Lang) { pick = &le[i]; break; }
        if ((le[i].Name & 0x3FF) == 0x09 && !Lang) pick = &le[i];         /* English */
    }
    if (!pick || (pick->OffsetToData & 0x80000000)) return NULL;
    RES_DATA *d = (RES_DATA *)(root + pick->OffsetToData);
    if (!InImage(d->OffsetToData, d->Size, M->Size)) return NULL;
    if (Size) *Size = d->Size;
    return M->Base + d->OffsetToData;
}

/* a resource from a program file on disk, without loading it (GetFileVersionInfo, ExtractIcon):
   the sections holding the resource directory are laid out as they would be in memory */
PVOID W32FileResource(PCWSTR Path, LPCWSTR Name, LPCWSTR Type, PULONG Size)
{
    PVOID file;
    ULONG fsize;
    if (!NT_SUCCESS(IoReadWholeFile(Path, &file, &fsize))) return NULL;
    PUCHAR f = file, img = NULL, out = NULL;
    DOS_HDR *dos = file;
    if (fsize < sizeof(DOS_HDR) || dos->e_magic != 0x5A4D || dos->e_lfanew <= 0 || (ULONG)dos->e_lfanew + 4 + sizeof(FILE_HDR) + 96 > fsize ||
        memcmp(f + dos->e_lfanew, "PE\0\0", 4)) goto done;
    FILE_HDR *fh = (FILE_HDR *)(f + dos->e_lfanew + 4);
    OPT_HDR *oh = (OPT_HDR *)(fh + 1);
    if (oh->Magic != PE_MAGIC || oh->NumberOfRvaAndSizes <= DIR_RESOURCE || !oh->Dir[DIR_RESOURCE].Size) goto done;
    SECTION_HDR *sec = (SECTION_HDR *)((PUCHAR)oh + fh->SizeOfOptionalHeader);
    if ((PUCHAR)(sec + fh->NumberOfSections) > f + fsize) goto done;
    /* the span of sections that the resources live in */
    ULONG lo = ~0u, hi = 0;
    for (ULONG i = 0; i < fh->NumberOfSections; i++) {
        ULONG va = sec[i].VirtualAddress, vs = MAX(sec[i].VirtualSize, sec[i].SizeOfRawData);
        if (oh->Dir[DIR_RESOURCE].VirtualAddress >= va && oh->Dir[DIR_RESOURCE].VirtualAddress < va + vs) { lo = MIN(lo, va); hi = MAX(hi, va + vs); }
    }
    if (lo == ~0u || hi - lo > 64 * 1024 * 1024) goto done;
    img = ExAllocatePoolZero(NonPagedPool, hi - lo, 'seRW');
    if (!img) goto done;
    for (ULONG i = 0; i < fh->NumberOfSections; i++) {
        ULONG va = sec[i].VirtualAddress;
        if (va < lo || va >= hi) continue;
        ULONG n = MIN(sec[i].SizeOfRawData, hi - va);
        if (sec[i].PointerToRawData + n > fsize) n = sec[i].PointerToRawData < fsize ? fsize - sec[i].PointerToRawData : 0;
        memcpy(img + (va - lo), f + sec[i].PointerToRawData, n);
    }
    W32_MODULE m;
    memset(&m, 0, sizeof(m));
    m.Base = img - lo;                      /* RVAs index it directly */
    m.Size = hi;
    m.ResourceRva = oh->Dir[DIR_RESOURCE].VirtualAddress;
    m.ResourceSize = MIN(oh->Dir[DIR_RESOURCE].Size, hi - m.ResourceRva);
    WCHAR named[64];
    if ((ULONG_PTR)Name >= 0xFFFF0000u) {
        /* the Nth resource of the type (ExtractIcon's index) */
        ULONG want = (ULONG_PTR)Name & 0xFFFF;
        PUCHAR root = m.Base + m.ResourceRva;
        RES_ENTRY *t = ResFind(root, (RES_DIR *)root, Type, m.ResourceSize);
        Name = NULL;
        if (t && (t->OffsetToData & 0x80000000) && (t->OffsetToData & 0x7FFFFFFF) + sizeof(RES_DIR) <= m.ResourceSize) {
            RES_DIR *nd = (RES_DIR *)(root + (t->OffsetToData & 0x7FFFFFFF));
            RES_ENTRY *e = (RES_ENTRY *)(nd + 1);
            ULONG total = nd->NumberOfNamedEntries + nd->NumberOfIdEntries;
            if (want < total && (PUCHAR)(e + total) <= root + m.ResourceSize) {
                if (!(e[want].Name & 0x80000000)) Name = MAKEINTRESOURCEW(e[want].Name & 0xFFFF);
                else {
                    ULONG off = e[want].Name & 0x7FFFFFFF;
                    if (off + 2 <= m.ResourceSize) {
                        USHORT len = MIN(*(PUSHORT)(root + off), (USHORT)63);
                        if (off + 2 + len * 2 <= m.ResourceSize) { memcpy(named, root + off + 2, len * 2); named[len] = 0; Name = named; }
                    }
                }
            }
        }
        if (!Name) goto done;
    }
    ULONG rs;
    PUCHAR r = W32ResourceFind(&m, Name, Type, 0, &rs);
    if (r && r >= img && r + rs <= img + (hi - lo)) {
        out = W32Alloc(rs + 4);
        if (out) { memcpy(out, r, rs); if (Size) *Size = rs; }
    }
done:
    if (img) ExFreePool(img);
    ExFreePool(file);
    return out;
}

/* ------------------------------------------------------------ mapping an image */
static NTSTATUS BindImports(PW32_PROCESS P, PW32_MODULE M, PCHAR Error, ULONG ErrorSize);

static PW32_MODULE MapImage(PW32_PROCESS P, PCWSTR Path, PUCHAR File, ULONG Size, PCHAR Error, ULONG ErrorSize, PNTSTATUS Status)
{
#define FAIL(st, ...) do { _snprintf(Error, ErrorSize, __VA_ARGS__); *Status = st; goto fail; } while (0)
    PUCHAR img = NULL;
    ULONG imageSize = 0;
    PW32_MODULE m = NULL;
    DOS_HDR *dos = (DOS_HDR *)File;
    if (Size < sizeof(DOS_HDR) || dos->e_magic != 0x5A4D || dos->e_lfanew < 0 || (ULONG)dos->e_lfanew + 4 + sizeof(FILE_HDR) > Size ||
        memcmp(File + dos->e_lfanew, "PE\0\0", 4)) {
        if (Size >= 2 && dos->e_magic == 0x5A4D && dos->e_lfanew > 0 && (ULONG)dos->e_lfanew + 2 <= Size &&
            (!memcmp(File + dos->e_lfanew, "NE", 2) || !memcmp(File + dos->e_lfanew, "LE", 2)))
            FAIL(STATUS_INVALID_IMAGE_FORMAT, "This is a 16-bit program for Windows 3.1, which Apex99 can't run (it runs 32-bit Windows programs).");
        if (Size >= 2 && dos->e_magic == 0x5A4D)
            FAIL(STATUS_INVALID_IMAGE_FORMAT, "This is an MS-DOS program, which Apex99 can't run.");
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This isn't a program Apex99 can run.");
    }
    FILE_HDR *fh = (FILE_HDR *)(File + dos->e_lfanew + 4);
    OPT_HDR *oh = (OPT_HDR *)(fh + 1);
#ifdef __x86_64__
    if (fh->Machine == 0x14C || (fh->SizeOfOptionalHeader >= 2 && oh->Magic == 0x10B))
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This is a 32-bit program, and 32-bit programs run in their own part of 64-bit Apex99 (WoW), which couldn't start it.");
    if (fh->Machine != PE_MACHINE || (PUCHAR)oh + MIN(fh->SizeOfOptionalHeader, sizeof(OPT_HDR)) > File + Size || oh->Magic != PE_MAGIC)
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This program is for a different kind of computer (Apex99 runs x86 and x86-64 programs).");
#else
    if (fh->Machine == 0x8664 || (fh->SizeOfOptionalHeader >= 2 && oh->Magic == 0x20B))
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This is a 64-bit program. It needs the 64-bit (x86-64) edition of Apex99; this is the 32-bit (x86) edition.");
    if (fh->Machine != 0x14C || (PUCHAR)oh + MIN(fh->SizeOfOptionalHeader, sizeof(OPT_HDR)) > File + Size || oh->Magic != 0x10B)
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This program is for a different kind of computer (Apex99 runs 32-bit x86 programs).");
#endif
    if (oh->NumberOfRvaAndSizes > 14 && oh->Dir[14].Size)
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "This is a .NET program, which Apex99 can't run.");
    imageSize = ALIGN_UP(oh->SizeOfImage, PAGE_SIZE);
    if (imageSize < PAGE_SIZE || imageSize > (512u << 20) || oh->SizeOfHeaders > Size)
        FAIL(STATUS_INVALID_IMAGE_FORMAT, "The program file is damaged.");
    SECTION_HDR *sec = (SECTION_HDR *)((PUCHAR)oh + fh->SizeOfOptionalHeader);
    if ((PUCHAR)(sec + fh->NumberOfSections) > File + Size) FAIL(STATUS_INVALID_IMAGE_FORMAT, "The program file is damaged.");
    DATA_DIR rd = oh->NumberOfRvaAndSizes > DIR_RELOC ? oh->Dir[DIR_RELOC] : (DATA_DIR){ 0, 0 };
    /* an image without relocations can still move if it doesn't say they were stripped (it has none to apply) */
    BOOLEAN canMove = !(fh->Characteristics & IMAGE_FILE_RELOCS_STRIPPED) && (rd.Size || (oh->DllCharacteristics & 0x40));

    /* where it was linked to run, or anywhere when it can move */
    if (oh->ImageBase >= PAGE_SIZE * 16 && oh->ImageBase + imageSize <= MM_USER_LIMIT && !(oh->ImageBase & 0xFFF))
        img = W32VirtualAlloc(P, (ULONG)oh->ImageBase, imageSize, MEM_RESERVE | MEM_COMMIT | MEM_IMAGE, PAGE_EXECUTE_READWRITE);
    if (!img && canMove) img = W32VirtualAlloc(P, 0, imageSize, MEM_RESERVE | MEM_COMMIT | MEM_IMAGE, PAGE_EXECUTE_READWRITE);
    if (!img) {
        if (!canMove)
            FAIL(STATUS_CONFLICTING_ADDRESSES, oh->ImageBase + imageSize > MM_USER_LIMIT ?
                 "This program can only run at address %llx, which Apex99 doesn't give programs (it has no relocations)." :
                 "This program needs the memory at %llx, which another Windows program is using. Close the other Windows programs and try again.", (ULONGLONG)oh->ImageBase);
        FAIL(STATUS_INSUFFICIENT_RESOURCES, "There isn't enough memory to start the program.");
    }
    memcpy(img, File, MIN(oh->SizeOfHeaders, imageSize));
    for (USHORT i = 0; i < fh->NumberOfSections; i++) {
        ULONG vs = sec[i].VirtualSize ? sec[i].VirtualSize : sec[i].SizeOfRawData;
        ULONG n = MIN(sec[i].SizeOfRawData, vs);
        if (!InImage(sec[i].VirtualAddress, vs, imageSize)) FAIL(STATUS_INVALID_IMAGE_FORMAT, "The program file is damaged.");
        if (n && sec[i].PointerToRawData < Size) memcpy(img + sec[i].VirtualAddress, File + sec[i].PointerToRawData, MIN(n, Size - sec[i].PointerToRawData));
    }
    /* base relocations */
    LONG_PTR delta = (LONG_PTR)((ULONG_PTR)img - oh->ImageBase);
    if (delta && InImage(rd.VirtualAddress, rd.Size, imageSize)) {
        PUCHAR p = img + rd.VirtualAddress, end = p + rd.Size;
        while (p + 8 <= end) {
            ULONG page = *(PULONG)p, blk = *(PULONG)(p + 4);
            if (blk < 8 || p + blk > end) break;
            PUSHORT e = (PUSHORT)(p + 8);
            for (ULONG k = 0; k < (blk - 8) / 2; k++) {
                USHORT t = e[k] >> 12, off = e[k] & 0xFFF;
                if (!InImage(page + off, 4, imageSize)) continue;
                if (t == 3) *(PLONG)(img + page + off) += (LONG)delta;
                else if (t == 10 && InImage(page + off, 8, imageSize)) *(PLONGLONG)(img + page + off) += delta;
                else if (t == 2) *(PUSHORT)(img + page + off) += (USHORT)delta;
                else if (t == 1) *(PUSHORT)(img + page + off) += (USHORT)((ULONG)delta >> 16);
            }
            p += blk;
        }
    }
    m = ExAllocatePoolZero(NonPagedPool, sizeof(W32_MODULE), 'dM23');
    if (!m) FAIL(STATUS_INSUFFICIENT_RESOURCES, "There isn't enough memory to start the program.");
    m->Base = img;
    m->Size = imageSize;
    m->Entry = oh->AddressOfEntryPoint;
    m->IsDll = (fh->Characteristics & IMAGE_FILE_DLL) != 0;
    m->Fixed = !canMove;
    m->RefCount = 1;
    m->TlsIndex = ~0u;
    wcsncpy(m->Path, Path, MAX_PATH - 1);
    PCWSTR leaf = wcsrchr(Path, L'\\');
    W32WtoA(m->Name, sizeof(m->Name), leaf ? leaf + 1 : Path, -1);
    for (PCHAR c = m->Name; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
    OPT_HDR *ioh = (OPT_HDR *)(img + ((PUCHAR)oh - File));
    ioh->ImageBase = (ULONG_PTR)img;      /* like the Windows loader */
    if (oh->NumberOfRvaAndSizes > DIR_EXCEPTION) { m->PdataRva = oh->Dir[DIR_EXCEPTION].VirtualAddress; m->PdataSize = oh->Dir[DIR_EXCEPTION].Size; }
    if (m->PdataRva && !InImage(m->PdataRva, m->PdataSize, imageSize)) m->PdataRva = 0;
    if (oh->NumberOfRvaAndSizes > DIR_RESOURCE) { m->ResourceRva = oh->Dir[DIR_RESOURCE].VirtualAddress; m->ResourceSize = oh->Dir[DIR_RESOURCE].Size; }
    if (oh->NumberOfRvaAndSizes > DIR_EXPORT) { m->ExportRva = oh->Dir[DIR_EXPORT].VirtualAddress; m->ExportSize = oh->Dir[DIR_EXPORT].Size; }
    if (m->ResourceRva && !InImage(m->ResourceRva, m->ResourceSize, imageSize)) m->ResourceRva = 0;
    if (m->ExportRva && !InImage(m->ExportRva, m->ExportSize, imageSize)) m->ExportRva = 0;
    /* static TLS (__declspec(thread)) */
    if (oh->NumberOfRvaAndSizes > DIR_TLS && oh->Dir[DIR_TLS].Size && InImage(oh->Dir[DIR_TLS].VirtualAddress, sizeof(TLS_DIR), imageSize)) {
        TLS_DIR *td = (TLS_DIR *)(img + oh->Dir[DIR_TLS].VirtualAddress);
        m->TlsIndex = P->StaticTlsCount++;
        m->TlsStart = td->StartAddressOfRawData;
        m->TlsEnd = td->EndAddressOfRawData;
        m->TlsZero = td->SizeOfZeroFill;
        if (td->AddressOfIndex && W32IsMapped((ULONG)td->AddressOfIndex, 4)) *(PULONG)td->AddressOfIndex = m->TlsIndex;
        m->TlsCallbacks = td->AddressOfCallBacks ? (PULONG_PTR)td->AddressOfCallBacks : NULL;
    }
    if (P->ModuleCount >= W32_MAX_MODULES) FAIL(STATUS_INSUFFICIENT_RESOURCES, "The program loads too many DLLs.");
    P->Modules[P->ModuleCount++] = m;
    *Status = BindImports(P, m, Error, ErrorSize);
    if (!NT_SUCCESS(*Status)) {
        /* (the DLLs it brought in stay; this one leaves the list wherever it is now) */
        for (ULONG i = 0; i < P->ModuleCount; i++)
            if (P->Modules[i] == m) { memmove(&P->Modules[i], &P->Modules[i + 1], (P->ModuleCount - i - 1) * sizeof(PVOID)); P->ModuleCount--; break; }
        goto fail;
    }
    DbgPrint("W32: [%u] %S at %p (%u KB)%s\n", P->Pid, Path, img, imageSize / 1024, delta ? " (moved)" : "");
    return m;
fail:
    if (m) ExFreePool(m);
    if (img) W32VirtualFree(P, (ULONG)(ULONG_PTR)img, 0, MEM_RELEASE);
    return NULL;
#undef FAIL
}

static PCWSTR const SystemDirs[] = { L"\\SystemRoot\\System32", L"C:\\ApexOS\\System32", L"C:\\Windows\\System32", L"C:\\Windows" };

static BOOLEAN FindDllFile(PW32_PROCESS P, PCWSTR Name, PWCHAR Out)
{
    HANDLE h;
    if (wcschr(Name, L'\\') || wcschr(Name, L'/')) {
        if (!W32FullPath(P, Name, Out, MAX_PATH)) return FALSE;
        if (NT_SUCCESS(ZwOpenFile(&h, Out, FILE_NON_DIRECTORY_FILE))) { ZwClose(h); return TRUE; }
        return FALSE;
    }
    WCHAR dirs[3][MAX_PATH];
    ULONG nd = 0;
    wcsncpy(dirs[nd], P->ImagePath, MAX_PATH - 1);
    dirs[nd][MAX_PATH - 1] = 0;
    PWCHAR s = wcsrchr(dirs[nd], L'\\');
    if (s) { *s = 0; nd++; }
    wcsncpy(dirs[nd++], P->CurDir, MAX_PATH - 1);
    for (ULONG i = 0; i < nd + ARRAYSIZE(SystemDirs); i++) {
        PCWSTR d = i < nd ? dirs[i] : SystemDirs[i - nd];
        W32Swprintf(Out, MAX_PATH, L"%s\\%s", d, Name);
        Out[MAX_PATH - 1] = 0;
        if (NT_SUCCESS(ZwOpenFile(&h, Out, FILE_NON_DIRECTORY_FILE))) { ZwClose(h); return TRUE; }
        /* "name" without .dll */
        if (!wcschr(Name, L'.')) {
            W32Swprintf(Out, MAX_PATH, L"%s\\%s.dll", d, Name);
            if (NT_SUCCESS(ZwOpenFile(&h, Out, FILE_NON_DIRECTORY_FILE))) { ZwClose(h); return TRUE; }
        }
    }
    return FALSE;
}

static NTSTATUS LoadDllInto(PW32_PROCESS P, PCWSTR Name, PW32_MODULE *Out, PCHAR Error, ULONG ErrorSize)
{
    *Out = NULL;
    CHAR a[MAX_PATH];
    W32WtoA(a, sizeof(a), Name, -1);
    PW32_MODULE m = W32FindModuleByName(P, Name);
    if (m) { m->RefCount++; *Out = m; return STATUS_SUCCESS; }
    /* a DLL that came with the program wins over a built-in one, except for the system's own */
    WCHAR path[MAX_PATH];
    CHAR key[64];
    DllKey(a, key, sizeof(key));
    BOOLEAN system = !strcmp(key, "kernel32") || !strcmp(key, "user32") || !strcmp(key, "gdi32") || !strcmp(key, "ntdll") ||
                     !strcmp(key, "msvcrt") || !strcmp(key, "advapi32") || !strcmp(key, "comctl32") || !strcmp(key, "shell32") ||
                     !strcmp(key, "comdlg32") || !strcmp(key, "ole32") || !strcmp(key, "oleaut32") || !strcmp(key, "winmm");
    if (!system && FindDllFile(P, Name, path)) {
        PUCHAR file;
        ULONG size;
        NTSTATUS st = IoReadWholeFile(path, (PVOID *)&file, &size);
        if (!NT_SUCCESS(st)) { _snprintf(Error, ErrorSize, "%s couldn't be read.", a); return st; }
        m = MapImage(P, path, file, size, Error, ErrorSize, &st);
        ExFreePool(file);
        if (!m) return st;
        *Out = m;
        return STATUS_SUCCESS;
    }
    if (W32IsBuiltinDll(a)) {
        m = AddBuiltinModule(P, a);
        *Out = m;
        return m ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES;
    }
    _snprintf(Error, ErrorSize, "This program needs %s, which isn't on this computer. Copy it next to the program.", a);
    return STATUS_DLL_NOT_FOUND;
}

/* /W32TRACE: every call a program makes into ApexOS's DLLs goes to the debug log, with its first
   arguments and what it returned. The return address is swapped for W32TraceReturn's while the call
   runs, on a small per-thread stack (longjmp and exceptions can leave it unbalanced; tracing only). */
static ULONG TraceCount;
#define TRACE_DEPTH 64
typedef struct { ULONG Depth; ULONG Ret[TRACE_DEPTH]; PCSTR Name[TRACE_DEPTH]; } TRACESTACK;
static TRACESTACK *TraceOf(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t) return NULL;
    if (!t->TraceStack) t->TraceStack = ExAllocatePoolZero(NonPagedPool, sizeof(TRACESTACK), 'rT23');
    return t->TraceStack;
}
VOID W32TraceReturn(VOID);
VOID W32_CDECL __attribute__((used)) W32TraceEnter(PCSTR Name, PULONG Slot)
{
    TRACESTACK *ts = TraceOf();
    if (!ts || ts->Depth >= TRACE_DEPTH) return;
    ts->Ret[ts->Depth] = Slot[0];
    ts->Name[ts->Depth] = Name;
    ts->Depth++;
    if (TraceCount++ < 40000) {
        PW32_PROCESS P = W32CurrentProcess();
        DbgPrint("T%u %*s%s(%x, %x, %x, %x) from %08x\n", P ? P->Pid : 0, (int)MIN(ts->Depth - 1, 20u), "", Name, Slot[1], Slot[2], Slot[3], Slot[4], Slot[0]);
    }
    Slot[0] = (ULONG)W32TraceReturn;
}
VOID W32_CDECL __attribute__((used)) W32TraceLeave(ULONG Eax, PULONG Slot)
{
    TRACESTACK *ts = TraceOf();
    if (!ts || !ts->Depth) { Slot[0] = 0; return; }
    ts->Depth--;
    Slot[0] = ts->Ret[ts->Depth];
    if (TraceCount < 40000) {
        PW32_PROCESS P = W32CurrentProcess();
        DbgPrint("T%u %*s= %x  (%s)\n", P ? P->Pid : 0, (int)MIN(ts->Depth, 20u), "", Eax, ts->Name[ts->Depth]);
    }
}
#ifdef __x86_64__
VOID W32TraceReturn(VOID) { }       /* tracing is x86-only */
#else
__asm__(".globl W32TraceReturn\n"
        "W32TraceReturn:\n"
        "    pushl $0\n"                 /* the slot for the real return address */
        "    pushal\n"
        "    pushfl\n"
        "    leal 36(%esp), %ecx\n"
        "    pushl %ecx\n"
        "    pushl %eax\n"
        "    call W32TraceLeave\n"
        "    addl $8, %esp\n"
        "    popfl\n"
        "    popal\n"
        "    ret\n");
#endif
static PVOID TraceStub(PVOID Target, PCSTR Name)
{
    static PUCHAR pool;
    static ULONG left;
    if (left < 32) { pool = ExAllocatePoolZero(NonPagedPool, 65536, 'rT23'); left = pool ? 65536 : 0; }
    if (!pool) return Target;
    PCHAR n = ExAllocatePoolWithTag(NonPagedPool, strlen(Name) + 1, 'rT23');
    if (!n) return Target;
    strcpy(n, Name);
    PUCHAR c = pool;
    /* pushad; pushfd; lea eax,[esp+36]; push eax; push name; call W32TraceEnter; add esp,8; popfd; popad; jmp target */
    ULONG k = 0;
    c[k++] = 0x60; c[k++] = 0x9C;
    c[k++] = 0x8D; c[k++] = 0x44; c[k++] = 0x24; c[k++] = 36;
    c[k++] = 0x50;
    c[k++] = 0x68; *(PULONG)(c + k) = (ULONG)n; k += 4;
    c[k++] = 0xE8; *(PLONG)(c + k) = (LONG)((PUCHAR)W32TraceEnter - (c + k + 4)); k += 4;
    c[k++] = 0x83; c[k++] = 0xC4; c[k++] = 8;
    c[k++] = 0x9D; c[k++] = 0x61;
    c[k++] = 0xE9; *(PLONG)(c + k) = (LONG)((PUCHAR)Target - (c + k + 4)); k += 4;
    pool += 32;
    left -= 32;
    return c;
}

static NTSTATUS BindImports(PW32_PROCESS P, PW32_MODULE M, PCHAR Error, ULONG ErrorSize)
{
    PUCHAR img = M->Base;
    DOS_HDR *dos = (DOS_HDR *)img;
    OPT_HDR *oh = (OPT_HDR *)(img + dos->e_lfanew + 4 + sizeof(FILE_HDR));
    DATA_DIR id = oh->NumberOfRvaAndSizes > DIR_IMPORT ? oh->Dir[DIR_IMPORT] : (DATA_DIR){ 0, 0 };
    if (!id.Size || !InImage(id.VirtualAddress, sizeof(IMPORT_DESC), M->Size)) return STATUS_SUCCESS;
    ULONG missing = 0;
    for (IMPORT_DESC *d = (IMPORT_DESC *)(img + id.VirtualAddress);
         InImage((ULONG)((PUCHAR)d - img), sizeof(*d), M->Size) && (d->Name || d->FirstThunk); d++) {
        if (!d->Name || !InImage(d->Name, 1, M->Size)) continue;
        PCSTR dll = (PCSTR)(img + d->Name);
        WCHAR wdll[MAX_PATH];
        W32AtoW(wdll, MAX_PATH, dll, -1);
        PW32_MODULE dep;
        NTSTATUS st = LoadDllInto(P, wdll, &dep, Error, ErrorSize);
        if (!NT_SUCCESS(st)) return st;
        PULONG_PTR names = (PULONG_PTR)(img + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        PULONG_PTR iat = (PULONG_PTR)(img + d->FirstThunk);
        for (ULONG k = 0; InImage((ULONG)((PUCHAR)&names[k] - img), sizeof(ULONG_PTR), M->Size) && names[k]; k++) {
            PCSTR fn = NULL;
            ULONG ord = 0;
            if (names[k] & PE_ORDINAL_FLAG) ord = names[k] & 0xFFFF;
            else if (InImage(names[k] + 2, 1, M->Size)) fn = (PCSTR)(img + names[k] + 2);
            PVOID a = W32GetProcAddress(dep, fn ? fn : (LPCSTR)(ULONG_PTR)ord);
            /* data a built-in DLL exports (msvcrt's _iob, __argc...): each program has its own */
            if (a && dep->Builtin) {
                PVOID d = W32ProcessData(P, a);
                if (d == a && W32Trace && fn && sizeof(PVOID) == 4) a = TraceStub(a, fn);
                else a = d;
            }
            if (!a) {
                a = MakeStub(dep->Builtin ? dep->Name : dll, fn, ord);
                if (missing++ < 40) DbgPrint("W32: %s imports %s!%s (#%u), which is missing\n", M->Name, dll, fn ? fn : "", ord);
            }
            iat[k] = (ULONG_PTR)a;
        }
    }
    if (missing) DbgPrint("W32: %s: %u imported functions Apex99 doesn't have (stubs)\n", M->Name, missing);
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ static TLS for a thread */
static VOID SetupThreadTls(PW32_THREAD t)
{
    PW32_PROCESS P = t->Process;
    if (!P->StaticTlsCount) return;
    PVOID *arr = W32HeapAlloc(P->ProcessHeap, HEAP_ZERO_MEMORY, P->StaticTlsCount * sizeof(PVOID) + 16);
    if (!arr) return;
    for (ULONG i = 0; i < P->ModuleCount; i++) {
        PW32_MODULE m = P->Modules[i];
        if (m->TlsIndex == ~0u || m->TlsIndex >= P->StaticTlsCount) continue;
        ULONG len = m->TlsEnd > m->TlsStart ? m->TlsEnd - m->TlsStart : 0;
        PUCHAR blk = W32HeapAlloc(P->ProcessHeap, HEAP_ZERO_MEMORY, len + m->TlsZero + 16);
        if (blk && len && W32IsMapped(m->TlsStart, len)) memcpy(blk, (PVOID)m->TlsStart, len);
        arr[m->TlsIndex] = blk;
    }
    t->TlsBlock = arr;
    t->Teb->ThreadLocalStoragePointer = arr;
}

static VOID RunTlsCallbacks(PW32_MODULE m, ULONG Reason)
{
    if (!m->TlsCallbacks) return;
    for (ULONG i = 0; i < 16 && W32IsMapped((ULONG)(ULONG_PTR)&m->TlsCallbacks[i], sizeof(ULONG_PTR)) && m->TlsCallbacks[i]; i++)
        W32CallDllMain((PVOID)m->TlsCallbacks[i], m->Base, Reason, NULL);
}

static VOID NotifyDlls(PW32_PROCESS P, ULONG Reason)
{
    /* attach: in load order, dependencies first (they were loaded first); detach: the reverse */
    LoaderLock();
    ULONG n = P->ModuleCount;
    for (ULONG k = 0; k < n; k++) {
        ULONG i = (Reason == DLL_PROCESS_DETACH || Reason == DLL_THREAD_DETACH) ? n - 1 - k : k;
        PW32_MODULE m = P->Modules[i];
        if (m->Builtin || !m->IsDll || !m->Entry) continue;
        if (Reason == DLL_PROCESS_ATTACH && m->Initialized) continue;
        if (Reason != DLL_PROCESS_ATTACH && !m->Initialized) continue;
        if (Reason == DLL_PROCESS_ATTACH) m->Initialized = TRUE;
        RunTlsCallbacks(m, Reason);
        W32LOG("W32: %s DllMain(%u)\n", m->Name, Reason);
        BOOL ok = W32CallDllMain(m->Base + m->Entry, m->Base, Reason, Reason == DLL_PROCESS_ATTACH ? (PVOID)1 : NULL);
        if (!ok && Reason == DLL_PROCESS_ATTACH) DbgPrint("W32: %s refused to start (DllMain returned FALSE)\n", m->Name);
    }
    LoaderUnlock();
}

PW32_MODULE W32LoadLibrary(PCWSTR Name, BOOLEAN AsData, PNTSTATUS Status)
{
    PW32_PROCESS P = W32CurrentProcess();
    UNREFERENCED_PARAMETER(AsData);
    if (!P) { *Status = STATUS_INVALID_PARAMETER; return NULL; }
    CHAR err[300];
    PW32_MODULE m;
    LoaderLock();
    ULONG before = P->ModuleCount;
    *Status = LoadDllInto(P, Name, &m, err, sizeof(err));
    if (NT_SUCCESS(*Status) && P->ModuleCount != before) {
        /* new DLLs: their static TLS for this thread, then their entry points */
        PW32_THREAD t = W32CurrentThread();
        if (t && P->StaticTlsCount && t->TlsBlock) {
            PVOID *arr = W32HeapReAlloc(P->ProcessHeap, HEAP_ZERO_MEMORY, t->TlsBlock, P->StaticTlsCount * sizeof(PVOID) + 16);
            if (arr) { t->TlsBlock = arr; t->Teb->ThreadLocalStoragePointer = arr; }
        }
        NotifyDlls(P, DLL_PROCESS_ATTACH);
    }
    LoaderUnlock();
    if (!NT_SUCCESS(*Status)) DbgPrint("W32: LoadLibrary(%S): %s\n", Name, err);
    return NT_SUCCESS(*Status) ? m : NULL;
}

BOOL W32FreeLibrary(PW32_MODULE M)
{
    /* DLLs stay until the program ends (as long as anyone might call into them) */
    if (M && M->RefCount > 1) M->RefCount--;
    return M != NULL;
}

/* ------------------------------------------------------------ threads */
static VOID W32ThreadMain(PVOID Ctx);

PW32_THREAD W32CreateThread(PW32_PROCESS P, PVOID Start, PVOID Param, ULONG StackSize, BOOLEAN Suspended)
{
    if (P->Exiting) return NULL;
    PW32_THREAD t = ExAllocatePoolZero(NonPagedPool, sizeof(W32_THREAD), 'hT23');
    PW32_TEB teb = ExAllocatePoolZero(NonPagedPool, W32_TEB_SIZE, 'bT23');
    if (!t || !teb) { if (t) ExFreePool(t); if (teb) ExFreePool(teb); return NULL; }
    StackSize = ALIGN_UP(CLAMP(StackSize ? StackSize : 0x100000, 0x40000u, 0x1000000u), PAGE_SIZE);
    PUCHAR stack = W32VirtualAlloc(W32_SHARED, 0, StackSize, MEM_RESERVE | MEM_COMMIT | MEM_TOP_DOWN, PAGE_READWRITE);
    if (!stack) { ExFreePool(t); ExFreePool(teb); return NULL; }
    t->Process = P;
    t->Teb = teb;
    t->StackBase = (ULONG)stack;
    t->StackSize = StackSize;
    t->Start = Start;
    t->Param = Param;
    t->ExitCode = STILL_ACTIVE;
    t->Suspended = Suspended;
    KeInitializeEvent(&t->ResumeEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&t->DoneEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&t->QueueEvent, SynchronizationEvent, FALSE);
    teb->ExceptionList = EXCEPTION_CHAIN_END;
    teb->StackBase = stack + StackSize;
    teb->StackLimit = stack;
    teb->Self = teb;
    teb->UniqueProcess = P->Pid;
    teb->Peb = P->Peb;
    InitializeListHead(&teb->TlsLinks);
    ExAcquireFastMutex(&P->Lock);
    InsertTailList(&P->Threads, &t->Link);
    P->ThreadCount++;
    t->Main = P->ThreadCount == 1;
    ExReleaseFastMutex(&P->Lock);
    CHAR name[24];
    _snprintf(name, sizeof(name), "W32 %.14s", P->Name);
    PKTHREAD k;
    if (!NT_SUCCESS(PsCreateSystemThread(&k, W32ThreadMain, t, 8, name))) {
        ExAcquireFastMutex(&P->Lock);
        RemoveEntryList(&t->Link);
        P->ThreadCount--;
        ExReleaseFastMutex(&P->Lock);
        W32VirtualFree(W32_SHARED, (ULONG)stack, 0, MEM_RELEASE);
        ExFreePool(teb);
        ExFreePool(t);
        return NULL;
    }
    t->Thread = k;
    return t;
}

/* on the program's stack: the DLLs hear about the thread, then the thread runs */
static DWORD WINAPI W32ThreadBootstrap(PW32_THREAD t)
{
    PW32_PROCESS P = t->Process;
    if (t->Main) {
        NotifyDlls(P, DLL_PROCESS_ATTACH);
        if (P->Exe) RunTlsCallbacks(P->Exe, DLL_PROCESS_ATTACH);
        W32LOG("W32: [%u] starting %s at %p\n", P->Pid, P->Name, t->Start);
        return W32CallDllMain(t->Start, P->Peb, 0, 0);   /* the entry point takes no arguments that matter */
    }
    NotifyDlls(P, DLL_THREAD_ATTACH);
    if (P->Exe) RunTlsCallbacks(P->Exe, DLL_THREAD_ATTACH);
    return ((DWORD (WINAPI *)(PVOID))t->Start)(t->Param);
}

static VOID W32ThreadMain(PVOID Ctx)
{
    PW32_THREAD t = Ctx;
    PKTHREAD k = KeGetCurrentThread();
    MmAttachSpace(t->Process->Space);
    t->Thread = k;
    t->Tid = k->ThreadId;
    t->Teb->UniqueThread = t->Tid;
    k->W32Thread = t;
    KeSetThreadTeb(t->Teb);
    if (t->Suspended) KeWaitForSingleObject(&t->ResumeEvent, Executive, KernelMode, FALSE, NULL);
    t->Suspended = FALSE;
    SetupThreadTls(t);
    /* the FPU as Windows starts threads: 53-bit precision, exceptions masked */
    { USHORT cw = 0x27F; __asm__ volatile("fninit; fldcw %0" :: "m"(cw)); }
    W32RunOnStack((PVOID)W32ThreadBootstrap, t, (PVOID)(t->StackBase + t->StackSize - 16));
}

static VOID W32ThreadFinal(PW32_THREAD t);

VOID W32_CDECL __attribute__((used)) W32ThreadReturned(DWORD Code)
{
    PW32_THREAD t = W32CurrentThread();
    if (t && t->Main) W32ExitProcess(Code);   /* the main thread returning ends the program, like Windows */
    W32ExitThread(Code);
}

static ULONG KernelStackTop(VOID)
{
    PKTHREAD k = KeGetCurrentThread();
    return ((ULONG)k->StackBase + k->StackSize - 64) & ~15u;
}

VOID W32ExitThread(DWORD Code)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t) PsTerminateSystemThread(STATUS_SUCCESS);
    if (t->ExitCode == STILL_ACTIVE) t->ExitCode = Code;
    if (!t->Process->Exiting && !t->Exited) NotifyDlls(t->Process, DLL_THREAD_DETACH);
    W32LeaveStack(KernelStackTop(), (PVOID)W32ThreadFinal, (ULONG)t);
}

/* the process is gone: its memory, objects and windows */
static VOID W32ProcessFinal(PW32_PROCESS P)
{
    DbgPrint("W32: [%u] %s ended (exit code %d)\n", P->Pid, P->Name, (LONG)P->ExitCode);
    W32WaveStop(P->Pid);
    W32DestroyProcessWindows(P->Pid);
    W32FreeProcessMenus(P->Pid);
    GdiFreeProcessObjects(P->Pid);
    if (P->ConsoleWin) W32ConsoleClose(P);
    for (ULONG i = 1; i < W32_MAX_HANDLES; i++) if (P->Handles[i]) { W32DerefObject(P->Handles[i]); P->Handles[i] = NULL; }
    for (ULONG i = 0; i < P->ModuleCount; i++) ExFreePool(P->Modules[i]);
    P->ModuleCount = 0;
    W32FreeProcessMemory(P);
    {
        PMM_SPACE sp = P->Space;
        P->Space = NULL;
        MmAttachSpace(NULL);
        MmDeleteSpace(sp);
    }
    ExAcquireFastMutex(&W32ListLock);
    RemoveEntryList(&P->Link);
    ExReleaseFastMutex(&W32ListLock);
    W32RegistryFlush();
    KeSetEvent(&P->ExitedEvent, 0, FALSE);
    /* the W32_PROCESS stays: process handles held elsewhere still point at it */
}

static VOID W32_CDECL W32ThreadFinal(PW32_THREAD t)
{
    PW32_PROCESS P = t->Process;
    PKTHREAD k = KeGetCurrentThread();
    KeSetThreadTeb(NULL);
    k->W32Thread = NULL;
    /* timers and anything else the thread owned */
    ExAcquireFastMutex(&P->Lock);
    RemoveEntryList(&t->Link);
    BOOLEAN last = --P->ThreadCount == 0;
    ExReleaseFastMutex(&P->Lock);
    W32VirtualFree(W32_SHARED, t->StackBase, 0, MEM_RELEASE);
    t->Exited = TRUE;
    KeSetEvent(&t->DoneEvent, 0, FALSE);
    W32LOG("W32: [%u] thread %u ended (%d)\n", P->Pid, t->Tid, (LONG)t->ExitCode);
    if (last) {
        if (P->ExitCode == STILL_ACTIVE || !P->Exiting) P->ExitCode = t->ExitCode;
        P->Exiting = TRUE;
        W32ProcessFinal(P);
    }
    ExFreePool(t->Teb);
    t->Teb = NULL;
    /* the W32_THREAD stays allocated: thread handles may still look at Exited and ExitCode */
    PsTerminateSystemThread(STATUS_SUCCESS);
}

VOID W32CheckExit(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    if (t && t->Process->Exiting) W32ExitThread(t->Process->ExitCode);
}

VOID W32TerminateProcess(PW32_PROCESS P, DWORD Code)
{
    ExAcquireFastMutex(&P->Lock);
    if (!P->Exiting) { P->Exiting = TRUE; P->ExitCode = Code; }
    KeSetEvent(&P->ExitingEvent, 0, FALSE);
    /* wake every thread wherever it waits */
    for (PLIST_ENTRY e = P->Threads.Flink; e != &P->Threads; e = e->Flink) {
        PW32_THREAD t = CONTAINING_RECORD(e, W32_THREAD, Link);
        KeSetEvent(&t->ResumeEvent, 0, FALSE);
        KeSetEvent(&t->QueueEvent, 0, FALSE);
    }
    ExReleaseFastMutex(&P->Lock);
}

VOID W32ExitProcess(DWORD Code)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) PsTerminateSystemThread(STATUS_SUCCESS);
    if (!P->Exiting) {
        NotifyDlls(P, DLL_PROCESS_DETACH);
        W32TerminateProcess(P, Code);
    }
    W32ExitThread(Code);
}

/* the clock hook: a thread of an ending program, running the program's own code, leaves now */
#ifdef __x86_64__
static VOID W32ClockHook(PKTRAP_FRAME Tf)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t || !t->Process->Exiting || t->Exited) return;
    Tf->Rip = (ULONG_PTR)W32KillStub;
    Tf->EFlags &= ~0x400u;
}

VOID __attribute__((used)) W32Killed(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    W32ExitThread(t ? t->Process->ExitCode : 0);
}

/* ------------------------------------------------------------ exceptions (x86-64: w64seh.c dispatches) */
BOOLEAN W64DispatchException(PEXCEPTION_RECORD Rec, PCONTEXT Ctx);

static BOOLEAN W32FaultHandler(PKTRAP_FRAME Tf, ULONG Code, ULONG Address, BOOLEAN KernelCode)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t || t->Exited || KeGetCurrentIrql() > APC_LEVEL) return FALSE;
    if (t->DispatchDepth > 6) {
        DbgPrint("W32: [%u] thread %u: fault %08x at %llx while handling an exception\n", t->Process->Pid, t->Tid, Code, Tf->Rip);
        t->Process->Crashed = TRUE;
        W32TerminateProcess(t->Process, Code);
        Tf->Rip = (ULONG_PTR)W32KillStub;
        Tf->EFlags &= ~0x400u;
        return TRUE;
    }
    PEXCEPTION_RECORD r = &t->PendingRecord;
    memset(r, 0, sizeof(*r));
    r->ExceptionCode = Code;
    r->ExceptionAddress = (PVOID)Tf->Rip;
    if (Code == EXCEPTION_ACCESS_VIOLATION) {
        r->NumberParameters = 2;
        r->ExceptionInformation[0] = (Tf->Vector == 14 && (Tf->ErrorCode & 2)) ? 1 : 0;
        r->ExceptionInformation[1] = Tf->Vector == 14 ? __readcr2() : ~(ULONG_PTR)0;
    }
    PCONTEXT c = &t->PendingContext;
    memset(c, 0, sizeof(*c));
    c->ContextFlags = CONTEXT_FULL | CONTEXT_SEGMENTS;
    c->Rax = Tf->Rax; c->Rbx = Tf->Rbx; c->Rcx = Tf->Rcx; c->Rdx = Tf->Rdx;
    c->Rsi = Tf->Rsi; c->Rdi = Tf->Rdi; c->Rbp = Tf->Rbp; c->Rsp = Tf->Rsp;
    c->R8 = Tf->R8; c->R9 = Tf->R9; c->R10 = Tf->R10; c->R11 = Tf->R11;
    c->R12 = Tf->R12; c->R13 = Tf->R13; c->R14 = Tf->R14; c->R15 = Tf->R15;
    c->Rip = Tf->Rip; c->EFlags = (DWORD)Tf->EFlags; c->SegCs = 0x33; c->SegSs = c->SegDs = c->SegEs = 0x2B;
    /* the program's x87/SSE registers are still the live ones (the kernel doesn't use them) */
    __asm__ volatile("fxsave64 %0" : "=m"(c->FltSave));
    c->MxCsr = *(PULONG)(c->FltSave + 24);
    if (KernelCode) W32LOG("W32: [%u] fault %08x in Apex99 code at %llx (address %x)\n", t->Process->Pid, Code, Tf->Rip, Address);
    UNREFERENCED_PARAMETER(Address);
    Tf->Rip = (ULONG_PTR)W32ExceptionStub;
    Tf->EFlags &= ~0x400u;
    return TRUE;
}

VOID W32Unhandled(PEXCEPTION_RECORD Rec, PCONTEXT Ctx)
{
    PW32_PROCESS P = W32CurrentProcess();
    DbgPrint("W32: [%u] unhandled exception %08x at %p (rip %llx rsp %llx rbp %llx rax %llx rcx %llx rdx %llx)%s\n",
             P->Pid, Rec->ExceptionCode, Rec->ExceptionAddress, Ctx->Rip, Ctx->Rsp, Ctx->Rbp, Ctx->Rax, Ctx->Rcx, Ctx->Rdx,
             P->UnhandledFilter ? " (the program's filter decides)" : "");
    if (P->UnhandledFilter) {
        EXCEPTION_POINTERS ep = { Rec, Ctx };
        LPTOP_LEVEL_EXCEPTION_FILTER f = P->UnhandledFilter;
        LONG r = f(&ep);
        if (r == EXCEPTION_CONTINUE_EXECUTION) W32Continue(Ctx);
        if (r == EXCEPTION_EXECUTE_HANDLER) { P->Crashed = TRUE; W32ExitProcess(Rec->ExceptionCode); }
    }
    PCSTR what = Rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "an access violation" :
                 Rec->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO ? "a division by zero" :
                 Rec->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION ? "an illegal instruction" :
                 Rec->ExceptionCode == EXCEPTION_STACK_OVERFLOW ? "a stack overflow" :
                 Rec->ExceptionCode == EXCEPTION_MSVC_CPP ? "a C++ exception nobody caught" :
                 Rec->ExceptionCode == EXCEPTION_PRIV_INSTRUCTION ? "a privileged instruction" : "an exception";
    CHAR m[200];
    PW32_MODULE mod = NULL;
    for (ULONG i = 0; i < P->ModuleCount; i++)
        if ((PUCHAR)Rec->ExceptionAddress >= P->Modules[i]->Base && (PUCHAR)Rec->ExceptionAddress < P->Modules[i]->Base + P->Modules[i]->Size)
            mod = P->Modules[i];
    if (mod)
        _snprintf(m, sizeof(m), "%s (%08x) in %s at offset %x", what, Rec->ExceptionCode, mod->Name,
                  (ULONG)((PUCHAR)Rec->ExceptionAddress - mod->Base));
    else
        _snprintf(m, sizeof(m), "%s (%08x) at %p", what, Rec->ExceptionCode, Rec->ExceptionAddress);
    if (Rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && Rec->NumberParameters >= 2)
        DbgPrint("W32: [%u] %s: %s %llx\n", P->Pid, P->Name, m, (ULONGLONG)Rec->ExceptionInformation[1]);
    W32Crash(m);
}

VOID __attribute__((used)) W32DispatchFault(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    EXCEPTION_RECORD rec = t->PendingRecord;
    CONTEXT ctx = t->PendingContext;
    {
        static ULONG logged, lastPid;
        if (t->Process->Pid != lastPid) { lastPid = t->Process->Pid; logged = 0; }
        if (logged++ < 8) {
            PW32_PROCESS P = t->Process;
            PCSTR mod = "?";
            ULONG off = 0;
            for (ULONG i = 0; i < P->ModuleCount; i++)
                if ((PUCHAR)rec.ExceptionAddress >= P->Modules[i]->Base && (PUCHAR)rec.ExceptionAddress < P->Modules[i]->Base + P->Modules[i]->Size) {
                    mod = P->Modules[i]->Name; off = (ULONG)((PUCHAR)rec.ExceptionAddress - P->Modules[i]->Base);
                }
            DbgPrint("W32: [%u] exception %08x at %p (%s+%x), address %llx, rax %llx rcx %llx rdx %llx rsp %llx\n", P->Pid, rec.ExceptionCode,
                     rec.ExceptionAddress, mod, off, rec.NumberParameters >= 2 ? (ULONGLONG)rec.ExceptionInformation[1] : 0ull,
                     ctx.Rax, ctx.Rcx, ctx.Rdx, ctx.Rsp);
        }
    }
    if (W64DispatchException(&rec, &ctx)) W32Continue(&ctx);
    W32Unhandled(&rec, &ctx);
}
#else
static VOID W32ClockHook(PKTRAP_FRAME Tf)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t || !t->Process->Exiting || t->Exited) return;
    Tf->Eip = (ULONG)W32KillStub;
    Tf->EFlags &= ~0x400u;
}

VOID W32_CDECL __attribute__((used)) W32Killed(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    W32ExitThread(t ? t->Process->ExitCode : 0);
}

/* ------------------------------------------------------------ exceptions */
static BOOLEAN W32FaultHandler(PKTRAP_FRAME Tf, ULONG Code, ULONG Address, BOOLEAN KernelCode)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t || t->Exited || KeGetCurrentIrql() > APC_LEVEL) return FALSE;
    if (t->DispatchDepth > 6) {
        /* faulting while handling faults: just end it */
        DbgPrint("W32: [%u] thread %u: fault %08x at %08x while handling an exception\n", t->Process->Pid, t->Tid, Code, Tf->Eip);
        t->Process->Crashed = TRUE;
        W32TerminateProcess(t->Process, Code);
        Tf->Eip = (ULONG)W32KillStub;
        Tf->EFlags &= ~0x400u;
        return TRUE;
    }
    PEXCEPTION_RECORD r = &t->PendingRecord;
    memset(r, 0, sizeof(*r));
    r->ExceptionCode = Code;
    r->ExceptionAddress = (PVOID)Tf->Eip;
    if (Code == EXCEPTION_ACCESS_VIOLATION) {
        r->NumberParameters = 2;
        r->ExceptionInformation[0] = (Tf->Vector == 14 && (Tf->ErrorCode & 2)) ? 1 : 0;
        r->ExceptionInformation[1] = Tf->Vector == 14 ? Address : 0xFFFFFFFF;
    }
    PCONTEXT c = &t->PendingContext;
    memset(c, 0, sizeof(*c));
    c->ContextFlags = CONTEXT_FULL;
    c->Eax = Tf->Eax; c->Ebx = Tf->Ebx; c->Ecx = Tf->Ecx; c->Edx = Tf->Edx;
    c->Esi = Tf->Esi; c->Edi = Tf->Edi; c->Ebp = Tf->Ebp;
    c->Eip = Tf->Eip; c->EFlags = Tf->EFlags; c->SegCs = Tf->SegCs;
#ifdef APEX_WOW64
    c->Esp = Tf->HardwareEsp;               /* WoW64: the kernel put the real ESP there */
#else
    c->Esp = (ULONG)&Tf->HardwareEsp;
#endif
    c->SegDs = c->SegEs = c->SegSs = 0x10; c->SegFs = Tf->Fs; c->SegGs = Tf->Gs;
    if (KernelCode) W32LOG("W32: [%u] fault %08x in Apex99 code at %08x (address %08x)\n", t->Process->Pid, Code, Tf->Eip, Address);
    Tf->Eip = (ULONG)W32ExceptionStub;
    Tf->EFlags &= ~0x400u;
    return TRUE;
}

static BOOLEAN W32DispatchException(PEXCEPTION_RECORD Rec, PCONTEXT Ctx)
{
    PW32_THREAD t = W32CurrentThread();
    PW32_TEB teb = t->Teb;
    PEXCEPTION_REGISTRATION f = teb->ExceptionList;
    t->DispatchDepth++;
    while (f && f != EXCEPTION_CHAIN_END) {
        ULONG fa = (ULONG)f;
        if (fa < (ULONG)teb->StackLimit || fa + 8 > (ULONG)teb->StackBase || (fa & 3) || !W32IsMapped(fa, 8)) {
            Rec->ExceptionFlags |= EXCEPTION_STACK_INVALID;
            break;
        }
        PVOID dc = NULL;
        DWORD r = W32CallHandler((PVOID)f->Handler, Rec, f, Ctx, &dc);
        if (r == ExceptionContinueExecution) {
            if (Rec->ExceptionFlags & EXCEPTION_NONCONTINUABLE) break;
            t->DispatchDepth--;
            return TRUE;
        }
        if (r == ExceptionNestedException) Rec->ExceptionFlags |= EXCEPTION_NESTED_CALL;
        else if (r != ExceptionContinueSearch) break;
        f = f->Next;
    }
    t->DispatchDepth--;
    return FALSE;
}

VOID W32Unhandled(PEXCEPTION_RECORD Rec, PCONTEXT Ctx)
{
    PW32_PROCESS P = W32CurrentProcess();
    DbgPrint("W32: [%u] unhandled exception %08x at %p (eip %08x esp %08x ebp %08x eax %08x ecx %08x edx %08x esi %08x edi %08x)%s\n",
             P->Pid, Rec->ExceptionCode, Rec->ExceptionAddress, Ctx->Eip, Ctx->Esp, Ctx->Ebp, Ctx->Eax, Ctx->Ecx, Ctx->Edx, Ctx->Esi, Ctx->Edi,
             P->UnhandledFilter ? " (the program's filter decides)" : "");
    if (Rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && Rec->NumberParameters >= 2)
        DbgPrint("W32: [%u] it %s address %08x\n", P->Pid, Rec->ExceptionInformation[0] ? "wrote" : "read", Rec->ExceptionInformation[1]);
    for (ULONG i = 0; i < P->ModuleCount; i++)
        if ((PUCHAR)Rec->ExceptionAddress >= P->Modules[i]->Base && (PUCHAR)Rec->ExceptionAddress < P->Modules[i]->Base + P->Modules[i]->Size)
            DbgPrint("W32: [%u] in %s at offset %x\n", P->Pid, P->Modules[i]->Name, (ULONG)Rec->ExceptionAddress - (ULONG)P->Modules[i]->Base);
    if (P->UnhandledFilter) {
        EXCEPTION_POINTERS ep = { Rec, Ctx };
        LPTOP_LEVEL_EXCEPTION_FILTER f = P->UnhandledFilter;
        LONG r = f(&ep);
        if (r == EXCEPTION_CONTINUE_EXECUTION) W32Continue(Ctx);
        if (r == EXCEPTION_EXECUTE_HANDLER) { P->Crashed = TRUE; W32ExitProcess(Rec->ExceptionCode); }
    }
    PCSTR what = Rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "an access violation" :
                 Rec->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO ? "a division by zero" :
                 Rec->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION ? "an illegal instruction" :
                 Rec->ExceptionCode == EXCEPTION_STACK_OVERFLOW ? "a stack overflow" :
                 Rec->ExceptionCode == EXCEPTION_MSVC_CPP ? "a C++ exception nobody caught" :
                 Rec->ExceptionCode == EXCEPTION_PRIV_INSTRUCTION ? "a privileged instruction" : "an exception";
    CHAR m[200];
    PW32_MODULE mod = NULL;
    for (ULONG i = 0; i < P->ModuleCount; i++)
        if ((PUCHAR)Rec->ExceptionAddress >= P->Modules[i]->Base && (PUCHAR)Rec->ExceptionAddress < P->Modules[i]->Base + P->Modules[i]->Size)
            mod = P->Modules[i];
    if (mod)
        _snprintf(m, sizeof(m), "%s (%08x) in %s at offset %x", what, Rec->ExceptionCode, mod->Name,
                  (ULONG)Rec->ExceptionAddress - (ULONG)mod->Base);
    else
        _snprintf(m, sizeof(m), "%s (%08x) at %08x", what, Rec->ExceptionCode, (ULONG)Rec->ExceptionAddress);
    if (Rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && Rec->NumberParameters >= 2)
        DbgPrint("W32: [%u] %s: %s %08x (eip %08x esp %08x ebp %08x eax %08x ecx %08x edx %08x)\n", P->Pid, P->Name, m,
                 Rec->ExceptionInformation[1], Ctx->Eip, Ctx->Esp, Ctx->Ebp, Ctx->Eax, Ctx->Ecx, Ctx->Edx);
    W32Crash(m);
}

VOID W32_CDECL __attribute__((used)) W32DispatchFault(VOID)
{
    PW32_THREAD t = W32CurrentThread();
    EXCEPTION_RECORD rec = t->PendingRecord;
    CONTEXT ctx = t->PendingContext;
    {
        /* first-chance faults go in the log (the first several of each program) */
        static ULONG logged, lastPid;
        if (t->Process->Pid != lastPid) { lastPid = t->Process->Pid; logged = 0; }
        if (logged++ < 8) {
            PW32_PROCESS P = t->Process;
            PCSTR mod = "?";
            ULONG off = 0;
            for (ULONG i = 0; i < P->ModuleCount; i++)
                if ((PUCHAR)rec.ExceptionAddress >= P->Modules[i]->Base && (PUCHAR)rec.ExceptionAddress < P->Modules[i]->Base + P->Modules[i]->Size) {
                    mod = P->Modules[i]->Name; off = (ULONG)rec.ExceptionAddress - (ULONG)P->Modules[i]->Base;
                }
            DbgPrint("W32: [%u] exception %08x at %p (%s+%x), address %08x, eax %08x ecx %08x edx %08x esi %08x edi %08x esp %08x\n", P->Pid, rec.ExceptionCode,
                     rec.ExceptionAddress, mod, off, rec.NumberParameters >= 2 ? rec.ExceptionInformation[1] : 0, ctx.Eax, ctx.Ecx, ctx.Edx, ctx.Esi, ctx.Edi, ctx.Esp);
            /* who called: the return addresses found on the stack */
            PULONG sp = (PULONG)ctx.Esp;
            ULONG shown = 0;
            for (ULONG k = 0; k < 2048 && shown < 24 && W32IsMapped((ULONG)(sp + k), 4); k++) {
                ULONG v = sp[k];
                for (ULONG i = 0; i < P->ModuleCount; i++)
                    if ((PUCHAR)v > P->Modules[i]->Base + 0x1000 && (PUCHAR)v < P->Modules[i]->Base + P->Modules[i]->Size) {
                        DbgPrint("W32:    [esp+%x] %s+%x\n", k * 4, P->Modules[i]->Name, v - (ULONG)P->Modules[i]->Base);
                        shown++;
                        break;
                    }
            }
        }
    }
    if (W32DispatchException(&rec, &ctx)) W32Continue(&ctx);
    W32Unhandled(&rec, &ctx);
}

VOID W32RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Args)
{
    PW32_THREAD t = W32CurrentThread();
    if (!t) return;
    EXCEPTION_RECORD rec;
    memset(&rec, 0, sizeof(rec));
    rec.ExceptionCode = Code;
    rec.ExceptionFlags = Flags & EXCEPTION_NONCONTINUABLE;
    rec.ExceptionAddress = __builtin_return_address(0);
    rec.NumberParameters = MIN(Count, (DWORD)EXCEPTION_MAXIMUM_PARAMETERS);
    for (ULONG i = 0; i < rec.NumberParameters && Args; i++) rec.ExceptionInformation[i] = Args[i];
    CONTEXT ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_FULL;
    ULONG *fp = __builtin_frame_address(0);
    ctx.Ebp = fp[0];
    ctx.Eip = fp[1];
    ctx.Esp = (ULONG)(fp + 2);
#ifndef __x86_64__
    __asm__ volatile("mov %%ebx, %0; mov %%esi, %1; mov %%edi, %2" : "=m"(ctx.Ebx), "=m"(ctx.Esi), "=m"(ctx.Edi));
#endif
    ctx.EFlags = __readeflags();
    ctx.SegCs = 0x08;
    if (W32DispatchException(&rec, &ctx)) return;
    W32Unhandled(&rec, &ctx);
}

/* RtlUnwind: run the handlers between the top of the chain and TargetFrame, unwinding */
VOID WINAPI ntdll_RtlUnwind(PEXCEPTION_REGISTRATION TargetFrame, PVOID TargetIp, PEXCEPTION_RECORD Rec, PVOID ReturnValue)
{
    PW32_THREAD t = W32CurrentThread();
    UNREFERENCED_PARAMETER(TargetIp);
    UNREFERENCED_PARAMETER(ReturnValue);
    if (!t) return;
    PW32_TEB teb = t->Teb;
    EXCEPTION_RECORD local;
    if (!Rec) {
        memset(&local, 0, sizeof(local));
        local.ExceptionCode = 0xC0000027;          /* STATUS_UNWIND */
        local.ExceptionAddress = __builtin_return_address(0);
        Rec = &local;
    }
    Rec->ExceptionFlags |= EXCEPTION_UNWINDING;
    if (!TargetFrame) Rec->ExceptionFlags |= EXCEPTION_EXIT_UNWIND;
    CONTEXT ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.ContextFlags = CONTEXT_FULL;
    ULONG *fp = __builtin_frame_address(0);
    ctx.Ebp = fp[0];
    ctx.Eip = fp[1];
    ctx.Esp = (ULONG)(fp + 6);
    PEXCEPTION_REGISTRATION f = teb->ExceptionList;
    while (f && f != EXCEPTION_CHAIN_END && f != TargetFrame) {
        ULONG fa = (ULONG)f;
        if (fa < (ULONG)teb->StackLimit || fa + 8 > (ULONG)teb->StackBase || (fa & 3)) break;
        if (TargetFrame && (ULONG)TargetFrame < fa) break;     /* the target isn't on the chain */
        PVOID dc = NULL;
        DWORD r = W32CallHandler((PVOID)f->Handler, Rec, f, &ctx, &dc);
        if (r == ExceptionCollidedUnwind && dc) f = dc;
        teb->ExceptionList = f->Next;
        f = f->Next;
    }
    /* whoever unwinds is about to leave the dispatcher behind (an __except block, a catch) */
    t->DispatchDepth = 0;
}
VOID WINAPI kernel32_RtlUnwind(PEXCEPTION_REGISTRATION TargetFrame, PVOID TargetIp, PEXCEPTION_RECORD Rec, PVOID ReturnValue)
{
    ntdll_RtlUnwind(TargetFrame, TargetIp, Rec, ReturnValue);
}

#endif

static VOID CrashBoxDone(PVOID Ctx, int Button) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Button); }

typedef struct { CHAR Title[80]; CHAR Text[400]; } CRASH_BOX;
static VOID ShowCrashBox(PVOID Ctx)
{
    CRASH_BOX *b = Ctx;
    static PCSTR const ok[] = { "Close the program" };
    ShMessageBox(NULL, b->Title, b->Text, MB_ICON_ERROR, ok, 1, 0, 0, CrashBoxDone, NULL);
    ExFreePool(b);
}

VOID W32Crash(PCSTR What)
{
    PW32_PROCESS P = W32CurrentProcess();
    if (!P) PsTerminateSystemThread(STATUS_SUCCESS);
    BOOLEAN first = FALSE;
    ExAcquireFastMutex(&P->Lock);
    if (!P->Crashed && !P->Exiting) first = P->Crashed = TRUE;
    ExReleaseFastMutex(&P->Lock);
    if (first) {
        DbgPrint("W32: [%u] %s has stopped working: %s\n", P->Pid, P->Name, What);
        CRASH_BOX *b = ExAllocatePoolZero(NonPagedPool, sizeof(CRASH_BOX), 'xB23');
        if (b) {
            _snprintf(b->Title, sizeof(b->Title), "%s", P->Name);
            _snprintf(b->Text, sizeof(b->Text), "%s has stopped working.\n\nA problem caused the program to stop: %s. "
                      "Anything it hadn't saved is lost.", P->Name, What);
            W32OnDesktopAsync(ShowCrashBox, b);
        }
        W32TerminateProcess(P, 0xC0000005);
    }
    W32ExitThread(0xC0000005);
}

/* ------------------------------------------------------------ starting a program */
BOOLEAN W32IsWindowsProgram(PCWSTR Path)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, Path, FILE_NON_DIRECTORY_FILE))) return FALSE;
    UCHAR hdr[1024];
    ULONG got = 0;
    LARGE_INTEGER off;
    off.QuadPart = 0;
    ZwReadFile(h, hdr, sizeof(hdr), &off, &got);
    BOOLEAN win = FALSE;
    DOS_HDR *dos = (DOS_HDR *)hdr;
    if (got >= sizeof(DOS_HDR) && dos->e_magic == 0x5A4D) {
        if (dos->e_lfanew > 0 && (ULONG)dos->e_lfanew + 4 + sizeof(FILE_HDR) + sizeof(OPT_HDR) <= got &&
            !memcmp(hdr + dos->e_lfanew, "PE\0\0", 4)) {
            OPT_HDR *oh = (OPT_HDR *)(hdr + dos->e_lfanew + 4 + sizeof(FILE_HDR));
            /* Apex programs import only apexos.dll and are DLL-style images; Windows programs import the usual DLLs.
               Either architecture's layout is read, so an Apex program for the other one goes to the
               Apex loader, which says which version is needed (not to WoW64) */
            PUCHAR ob = (PUCHAR)oh;
            BOOLEAN pe64 = oh->Magic == 0x20B;
            ULONG nDirs = *(PULONG)(ob + (pe64 ? 108 : 92));
            PULONG imp = (PULONG)(ob + (pe64 ? 112 : 96) + DIR_IMPORT * 8);
            if ((oh->Magic == 0x10B || pe64) && nDirs > DIR_IMPORT && imp[1]) {
                ULONG rva = imp[0];
                SECTION_HDR *sec = (SECTION_HDR *)((PUCHAR)oh + ((FILE_HDR *)(hdr + dos->e_lfanew + 4))->SizeOfOptionalHeader);
                USHORT ns = ((FILE_HDR *)(hdr + dos->e_lfanew + 4))->NumberOfSections;
                for (USHORT i = 0; i < ns && (PUCHAR)(sec + i + 1) <= hdr + got; i++) {
                    if (rva < sec[i].VirtualAddress || rva >= sec[i].VirtualAddress + MAX(sec[i].VirtualSize, sec[i].SizeOfRawData)) continue;
                    IMPORT_DESC d;
                    ULONG fo = sec[i].PointerToRawData + (rva - sec[i].VirtualAddress);
                    off.QuadPart = fo;
                    if (NT_SUCCESS(ZwReadFile(h, &d, sizeof(d), &off, &got)) && got == sizeof(d) && d.Name) {
                        CHAR name[32] = { 0 };
                        off.QuadPart = sec[i].PointerToRawData + (d.Name - sec[i].VirtualAddress);
                        ZwReadFile(h, name, sizeof(name) - 1, &off, &got);
                        win = _stricmp(name, "apexos.dll") != 0;
                    }
                    break;
                }
            } else win = TRUE;     /* the other architecture: MapImage explains */
        } else win = TRUE;         /* DOS or 16-bit: MapImage explains */
    }
    ZwClose(h);
    return win;
}

static VOID BuildEnvironment(PW32_PROCESS P)
{
    extern CHAR ShUserName[64], ShComputerName[64];
    WCHAR user[64], comp[64];
    W32AtoW(user, 64, ShUserName[0] ? ShUserName : "User", -1);
    W32AtoW(comp, 64, ShComputerName[0] ? ShComputerName : "APEXOS-PC", -1);
    WCHAR buf[2048];
    ULONG n = 0;
#define ENV(...) do { n += W32Swprintf(buf + n, ARRAYSIZE(buf) - n - 2, __VA_ARGS__) + 1; } while (0)
    ENV(L"ALLUSERSPROFILE=C:\\Users\\Public");
    ENV(L"APPDATA=C:\\Users\\%s\\AppData", user);
    ENV(L"CommonProgramFiles=C:\\Program Files\\Common Files");
    ENV(L"COMPUTERNAME=%s", comp);
    ENV(L"ComSpec=C:\\ApexOS\\System32\\cmd.exe");
    ENV(L"HOMEDRIVE=C:");
    ENV(L"HOMEPATH=\\Users\\%s", user);
    ENV(L"NUMBER_OF_PROCESSORS=1");
    ENV(L"OS=Windows_NT");
    ENV(L"Path=C:\\ApexOS\\System32;C:\\ApexOS");
    ENV(L"PATHEXT=.COM;.EXE;.BAT;.CMD");
#ifdef __x86_64__
    ENV(L"PROCESSOR_ARCHITECTURE=AMD64");
#else
    ENV(L"PROCESSOR_ARCHITECTURE=x86");
#endif
    ENV(L"ProgramFiles=C:\\Program Files");
    ENV(L"SystemDrive=C:");
    ENV(L"SystemRoot=C:\\ApexOS");
    ENV(L"TEMP=C:\\ApexOS\\Temp");
    ENV(L"TMP=C:\\ApexOS\\Temp");
    ENV(L"USERNAME=%s", user);
    ENV(L"USERPROFILE=C:\\Users\\%s", user);
    ENV(L"windir=C:\\ApexOS");
    ENV(L"APEXOS=%u", APEX_MILESTONE);
#undef ENV
    buf[n++] = 0;
    P->EnvChars = n;
    P->EnvW = W32HeapAlloc(P->ProcessHeap, 0, n * 2);
    if (P->EnvW) memcpy(P->EnvW, buf, n * 2);
}

NTSTATUS WowStartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);
NTSTATUS WowStartNative(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);
static NTSTATUS StartProcessIn(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);
NTSTATUS W32StartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors)
{
    /* msttsl.exe (the Microsoft Text-to-Speech Engine 4.0, Sam, Mike and Mary): ApexOS installs the
       voices itself, with SAMHOST.EXE (apexwin/samhost), rather than running its Windows Setup */
    {
        PCWSTR leaf = wcsrchr(Path, L'\\');
        leaf = leaf ? leaf + 1 : Path;
        if (!_wcsicmp(leaf, L"msttsl.exe") && wcslen(Path) < 200) {
            static WCHAR cmd[260];
            static const WCHAR host[] = L"C:\\ApexOS\\SYSTEM32\\SAMHOST.EXE";
            ULONG n = 0;
            for (PCWSTR q = L"\"C:\\ApexOS\\SYSTEM32\\SAMHOST.EXE\" /install \""; *q; q++) cmd[n++] = *q;
            for (PCWSTR q = Path; *q; q++) cmd[n++] = *q;
            cmd[n++] = L'"';
            cmd[n] = 0;
            HANDLE h;
            if (NT_SUCCESS(ZwOpenFile(&h, host, 0))) { ZwClose(h); return W32StartProcess(host, cmd, NULL, Elevated, Pid, ShowErrors); }
        }
    }
    /* the new program's memory is a space of its own, so the caller's strings come along in the pool */
    if (!W32Ready) W32Initialize();
    PWCHAR path = W32DupPoolW(Path), cl = CommandLine ? W32DupPoolW(CommandLine) : NULL, dir = Directory ? W32DupPoolW(Directory) : NULL;
    ULONG pid = 0;
    NTSTATUS st = path ? StartProcessIn(path, cl, dir, Elevated, &pid, ShowErrors) : STATUS_INSUFFICIENT_RESOURCES;
    if (Pid) *Pid = pid;
    if (path) ExFreePool(path);
    if (cl) ExFreePool(cl);
    if (dir) ExFreePool(dir);
    return st;
}
static NTSTATUS StartProcessIn(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors)
{
    PMM_SPACE oldSpace = NULL;
    BOOLEAN attached = FALSE;
    PUCHAR file;
    ULONG size;
    CHAR err[300] = "";
    NTSTATUS st = IoReadWholeFile(Path, (PVOID *)&file, &size);
    if (!NT_SUCCESS(st)) { _snprintf(err, sizeof(err), "The program file can't be read."); goto fail0; }
#if defined(__x86_64__) || defined(APEX_WOW64)
    /* the other architecture's programs: on 64-bit ApexOS, 32-bit ones run under WoW64
       (apexwin/wow64.c), and a 32-bit program can start a 64-bit one */
    if (size > 0x40 && *(PUSHORT)file == 0x5A4D && *(PULONG)(file + 0x3C) < size - 6) {
        USHORT machine = *(PUSHORT)(file + *(PULONG)(file + 0x3C) + 4);
#ifdef __x86_64__
        if (machine == 0x14C) { ExFreePool(file); return WowStartProcess(Path, CommandLine, Directory, Elevated, Pid, ShowErrors); }
#else
        if (machine == 0x8664) { ExFreePool(file); return WowStartNative(Path, CommandLine, Directory, Elevated, Pid, ShowErrors); }
#endif
    }
#endif
    /* real-time protection looks at the program before it runs */
    if (W32ScanHook) {
        CHAR threat[64] = "";
        if (W32ScanHook(Path, file, size, threat, sizeof(threat))) {
            ExFreePool(file);
            st = STATUS_VIRUS_INFECTED;
            _snprintf(err, sizeof(err), "Apex Security blocked this program because it contains %s. It has been moved to quarantine.", threat);
            goto fail0;
        }
    }

    PW32_PROCESS P = ExAllocatePoolZero(NonPagedPool, sizeof(W32_PROCESS), 'rP23');
    if (!P) { ExFreePool(file); st = STATUS_INSUFFICIENT_RESOURCES; strcpy(err, "There isn't enough memory to start the program."); goto fail0; }
    P->Space = MmCreateSpace();
    if (!P->Space) { ExFreePool(P); ExFreePool(file); st = STATUS_INSUFFICIENT_RESOURCES; strcpy(err, "There isn't enough memory to start the program."); goto fail0; }
    oldSpace = MmAttachSpace(P->Space);
    attached = TRUE;
    ExInitializeFastMutex(&P->Lock);
    InitializeListHead(&P->Threads);
    InitializeListHead(&P->Heaps);
    KeInitializeEvent(&P->ExitedEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&P->ExitingEvent, NotificationEvent, FALSE);
    P->ExitCode = STILL_ACTIVE;
    P->Elevated = Elevated;
    P->StartTick = (ULONG)KeQueryTickCount();
    wcsncpy(P->ImagePath, Path, MAX_PATH - 1);
    if (CompatLookup(Path, &P->CompatMode, &P->CompatFlags))      /* Properties > Compatibility */
        DbgPrint("W32: %S runs in compatibility mode %u (%s), flags %x\n", Path, P->CompatMode, CompatModeNames[P->CompatMode], P->CompatFlags);
    PCWSTR leaf = wcsrchr(Path, L'\\');
    W32WtoA(P->Name, sizeof(P->Name), leaf ? leaf + 1 : Path, -1);
    PCHAR dot = strrchr(P->Name, '.');
    if (dot && !_stricmp(dot, ".exe")) *dot = 0;
    ExAcquireFastMutex(&W32ListLock);
    P->Pid = W32NextPid += 4;
    InsertTailList(&W32Processes, &P->Link);
    ExReleaseFastMutex(&W32ListLock);

    /* the folder it starts in */
    if (Directory && *Directory) wcsncpy(P->CurDir, Directory, MAX_PATH - 1);
    else {
        wcsncpy(P->CurDir, Path, MAX_PATH - 1);
        PWCHAR s = wcsrchr(P->CurDir, L'\\');
        if (s) { if (s == P->CurDir + 2) s[1] = 0; else *s = 0; }
    }
    /* the PEB (in the low 2 GB: some programs read it) and the process heap */
    P->Peb = W32VirtualAlloc(P, 0, PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    P->ProcessHeap = W32HeapCreate(P, 0, 0, 0);
    if (!P->Peb || !P->ProcessHeap) { st = STATUS_INSUFFICIENT_RESOURCES; strcpy(err, "There isn't enough memory to start the program."); goto fail; }
    P->Peb->ProcessHeap = P->ProcessHeap;
#ifdef __x86_64__
    P->Peb->OSMajorVersion = 10;
    P->Peb->OSMinorVersion = 0;
    P->Peb->OSBuildNumber = 22631;
#else
    P->Peb->OSMajorVersion = 5;
    P->Peb->OSMinorVersion = 1;
    P->Peb->OSBuildNumber = 2600;
#endif
    P->Peb->OSPlatformId = 2;
    P->Peb->NumberOfProcessors = 1;
    P->Peb->Ldr = &P->Peb->LdrData;
    P->Peb->LdrData.Length = sizeof(W32_PEB_LDR);
    P->Peb->LdrData.Initialized = TRUE;
    InitializeListHead(&P->Peb->LdrData.InLoadOrder);
    InitializeListHead(&P->Peb->LdrData.InMemoryOrder);
    InitializeListHead(&P->Peb->LdrData.InInitializationOrder);

    /* the command line: "C:\path\prog.exe" args */
    {
        WCHAR cl[1024];
        if (CommandLine && *CommandLine) wcsncpy(cl, CommandLine, ARRAYSIZE(cl) - 1), cl[ARRAYSIZE(cl) - 1] = 0;
        else W32Swprintf(cl, ARRAYSIZE(cl), wcschr(Path, L' ') ? L"\"%s\"" : L"%s", Path);
        ULONG n = (ULONG)wcslen(cl) + 1;
        P->CmdLineW = W32HeapAlloc(P->ProcessHeap, 0, n * 2);
        P->CmdLineA = W32HeapAlloc(P->ProcessHeap, 0, n * 2);
        if (P->CmdLineW) memcpy(P->CmdLineW, cl, n * 2);
        if (P->CmdLineA) W32WtoA(P->CmdLineA, n * 2, cl, -1);
    }
    BuildEnvironment(P);

    LoaderLock();
    PW32_MODULE exe = MapImage(P, Path, file, size, err, sizeof(err), &st);
    LoaderUnlock();
    ExFreePool(file);
    file = NULL;
    if (!exe) goto fail;
    if (exe->IsDll) { st = STATUS_INVALID_IMAGE_FORMAT; strcpy(err, "This is a DLL, not a program: it can't be started on its own."); goto fail; }
    P->Exe = exe;
    P->Peb->ImageBaseAddress = exe->Base;
    {
        DOS_HDR *dos = (DOS_HDR *)exe->Base;
        OPT_HDR *oh = (OPT_HDR *)(exe->Base + dos->e_lfanew + 4 + sizeof(FILE_HDR));
        P->Console = oh->Subsystem == 3;
        if (!exe->Entry) { st = STATUS_INVALID_IMAGE_FORMAT; strcpy(err, "This program has no starting point."); goto fail; }
        PW32_THREAD t = W32CreateThread(P, exe->Base + exe->Entry, NULL, oh->SizeOfStackReserve, TRUE);
        if (!t) { st = STATUS_INSUFFICIENT_RESOURCES; strcpy(err, "There isn't enough memory to start the program."); goto fail; }
        if (P->Console) W32ConsoleOpen(P);
        DbgPrint("W32: [%u] starting %S (%s, %u modules)\n", P->Pid, Path, P->Console ? "console" : "windows", P->ModuleCount);
        if (Pid) *Pid = P->Pid;
        KeSetEvent(&t->ResumeEvent, 0, FALSE);
    }
    MmAttachSpace(oldSpace);
    return STATUS_SUCCESS;

fail:
    if (file) ExFreePool(file);
    DbgPrint("W32: can't start %S: %s\n", Path, err);
    P->Exiting = TRUE;
    for (ULONG i = 0; i < P->ModuleCount; i++) ExFreePool(P->Modules[i]);
    P->ModuleCount = 0;
    W32FreeProcessMemory(P);
    MmAttachSpace(oldSpace);
    attached = FALSE;
    MmDeleteSpace(P->Space);
    P->Space = NULL;
    ExAcquireFastMutex(&W32ListLock);
    RemoveEntryList(&P->Link);
    ExReleaseFastMutex(&W32ListLock);
    KeSetEvent(&P->ExitedEvent, 0, FALSE);
fail0:
    if (attached) MmAttachSpace(oldSpace);
    if (ShowErrors) {
        CHAR m[480], n[160];
        W32Utf8FromW(n, sizeof(n), wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path);
        _snprintf(m, sizeof(m), "%s\n\n%s", n, err[0] ? err : "The program couldn't be started.");
        ShErrorBox(NULL, "Program Error", m);
    }
    return st;
}

#ifndef STATUS_VIRUS_INFECTED
#define STATUS_VIRUS_INFECTED ((NTSTATUS)0xC0000906)
#endif
BOOLEAN (*W32ScanHook)(PCWSTR Path, const UCHAR *Data, ULONG Size, PCHAR Threat, ULONG ThreatSize);

PW32_PROCESS W32FindProcess(ULONG Pid)
{
    PW32_PROCESS found = NULL;
    ExAcquireFastMutex(&W32ListLock);
    for (PLIST_ENTRY e = W32Processes.Flink; e != &W32Processes; e = e->Flink) {
        PW32_PROCESS p = CONTAINING_RECORD(e, W32_PROCESS, Link);
        if (p->Pid == Pid) found = p;
    }
    ExReleaseFastMutex(&W32ListLock);
    return found;
}

VOID W32Initialize(VOID)
{
    if (W32Ready) return;
    InitializeListHead(&W32Processes);
    ExInitializeFastMutex(&W32ListLock);
    KeInitializeEvent(&LoaderFree, NotificationEvent, TRUE);
    W32Trace = KeHasBootOption("/W32TRACE");
    {
        /* or a file named W32TRACE in the root of C: (for testing) */
        HANDLE h;
        if (NT_SUCCESS(ZwOpenFile(&h, L"C:\\W32TRACE", 0))) { ZwClose(h); W32Trace = TRUE; }
        else if (NT_SUCCESS(ZwOpenFile(&h, L"\\Device\\CdRom0\\TESTS\\W32TRACE", 0))) { ZwClose(h); W32Trace = TRUE; }
    }
    KiW32FaultHandler = W32FaultHandler;
    KiW32ClockHook = W32ClockHook;
    GdiInitialize();
    W32RegisterSystemClasses();
    W32ConsoleInitialize();
    W32Ready = TRUE;
    DbgPrint("W32: ready, %u functions in %s\n", W32ExportCount, "kernel32, user32, gdi32, msvcrt and others");
}
