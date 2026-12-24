/*
 * w32.h - the Win32 subsystem: Windows programs (.exe files built for Windows) on ApexOS.
 *
 * A Windows program is loaded into the low 2 GB (4 KB pages, at the address it was linked
 * for), its imports are bound to ApexOS's own kernel32, user32, gdi32, msvcrt and friends
 * (the functions in this folder, named dll_Function), and it runs on its own threads, each
 * with a TEB that %fs points at. Its windows are shell windows whose client area it draws
 * with GDI into a surface of its own; input reaches it as Windows messages.
 *
 * Every exported function is named <dll>_<Name> (kernel32_CreateFileA); tools/mkw32.py
 * collects them into the export table the loader binds imports from. Functions a program
 * imports that don't exist are bound to a stub that explains, then ends the program.
 */
#ifndef _W32_H_
#define _W32_H_
#include "../shell.h"
#include <stdarg.h>

/* ------------------------------------------------------------ calling conventions
   x86: stdcall and cdecl. x86-64 (64-bit Windows programs): every function the program calls,
   and every callback it hands us, uses the Microsoft x64 convention, varargs included; long is
   32 bits (CLONG) and va_list is a plain pointer into the argument area. */
#ifdef __x86_64__
#define WINAPI      __attribute__((ms_abi))
#define CALLBACK    __attribute__((ms_abi))
#define WINAPIV     __attribute__((ms_abi))
#define CDECL       __attribute__((ms_abi))
#define __cdecl     __attribute__((ms_abi))
#define __stdcall   __attribute__((ms_abi))
#define CLONG       int
#undef va_list
#undef va_start
#undef va_end
#undef va_copy
#define va_list         __builtin_ms_va_list
#define va_start(a, b)  __builtin_ms_va_start(a, b)
#define va_end(a)       __builtin_ms_va_end(a)
#define va_copy(a, b)   __builtin_ms_va_copy(a, b)
#else
#define WINAPI      __attribute__((stdcall))
#define CALLBACK    __attribute__((stdcall))
#define WINAPIV     __attribute__((cdecl))
#define CDECL       __attribute__((cdecl))
#define CLONG       long
#endif

#define STATUS_CONFLICTING_ADDRESSES ((NTSTATUS)0xC0000018)
static inline int wcsncmp(PCWSTR a, PCWSTR b, SIZE_T n)
{
    for (; n; n--, a++, b++) { if (*a != *b) return *a < *b ? -1 : 1; if (!*a) return 0; }
    return 0;
}
#define InterlockedIncrement(p)  __sync_add_and_fetch((p), 1)
#define InterlockedDecrement(p)  __sync_sub_and_fetch((p), 1)

/* ------------------------------------------------------------ base types */
typedef int BOOL, *PBOOL, *LPBOOL;
typedef PVOID LPVOID;
typedef const void *LPCVOID;
typedef CHAR *LPSTR;
typedef const CHAR *LPCSTR;
typedef WCHAR *LPWSTR;
typedef const WCHAR *LPCWSTR;
typedef BYTE *LPBYTE;
typedef DWORD *LPDWORD, *PDWORD;
typedef WORD *LPWORD, *PWORD;
typedef LONG *LPLONG;
typedef INT *LPINT;
typedef UINT *PUINT, *LPUINT;
typedef ULONG_PTR WPARAM, DWORD_PTR, UINT_PTR;
typedef LONG_PTR LPARAM, LRESULT, INT_PTR;
typedef DWORD COLORREF;
typedef WORD ATOM;
typedef DWORD LCID;
typedef WORD LANGID;
typedef LONG HRESULT;
typedef float FLOAT;
typedef ULONGLONG DWORDLONG;
typedef int (WINAPI *FARPROC)(VOID);
typedef WCHAR *LPWCH;
typedef CHAR *LPCH;
typedef DWORD_PTR *PDWORD_PTR;
typedef union { struct { DWORD LowPart, HighPart; }; ULONGLONG QuadPart; } ULARGE_INTEGER;

typedef PVOID HWND, HDC, HGDIOBJ, HBITMAP, HBRUSH, HPEN, HFONT, HRGN, HPALETTE, HMENU, HICON, HCURSOR,
              HINSTANCE, HMODULE, HGLOBAL, HLOCAL, HACCEL, HKEY, HRSRC, HDWP, HHOOK, HMONITOR, HDROP,
              HWAVEOUT, HMMIO, HMIDIOUT, HENHMETAFILE, HMETAFILE, HIMAGELIST, HTREEITEM, HCOLORSPACE;
typedef HANDLE *LPHANDLE;
#define INVALID_HANDLE_VALUE ((HANDLE)(LONG_PTR)-1)

typedef struct { LONG x, y; } POINT, *PPOINT, *LPPOINT;
typedef struct { SHORT x, y; } POINTS;
typedef struct { LONG cx, cy; } SIZE, *PSIZE, *LPSIZE;
typedef RECT *LPRECT;
typedef const RECT *LPCRECT;

typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME, *LPFILETIME;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME, *LPSYSTEMTIME;
typedef struct { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; } SECURITY_ATTRIBUTES, *LPSECURITY_ATTRIBUTES;
typedef struct { ULONG_PTR Internal, InternalHigh; DWORD Offset, OffsetHigh; HANDLE hEvent; } OVERLAPPED, *LPOVERLAPPED;

#define MAKEWORD(a, b)      ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b)      ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define LOWORD(l)           ((WORD)((DWORD_PTR)(l) & 0xFFFF))
#define HIWORD(l)           ((WORD)((DWORD_PTR)(l) >> 16))
#define LOBYTE(w)           ((BYTE)((DWORD_PTR)(w) & 0xFF))
#define HIBYTE(w)           ((BYTE)((DWORD_PTR)(w) >> 8))
#define GET_X_LPARAM(lp)    ((int)(SHORT)LOWORD(lp))
#define GET_Y_LPARAM(lp)    ((int)(SHORT)HIWORD(lp))
#define MAKELPARAM(l, h)    ((LPARAM)MAKELONG(l, h))
#define MAKEWPARAM(l, h)    ((WPARAM)MAKELONG(l, h))
#define MAKELRESULT(l, h)   ((LRESULT)MAKELONG(l, h))
#define IS_INTRESOURCE(p)   (((ULONG_PTR)(p) >> 16) == 0)
#define MAKEINTRESOURCEA(i) ((LPSTR)(ULONG_PTR)(WORD)(i))
#define MAKEINTRESOURCEW(i) ((LPWSTR)(ULONG_PTR)(WORD)(i))
#define W32RGB(r, g, b)     ((COLORREF)(((BYTE)(r)) | ((WORD)((BYTE)(g)) << 8) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(c)        ((BYTE)(c))
#define GetGValue(c)        ((BYTE)((c) >> 8))
#define GetBValue(c)        ((BYTE)((c) >> 16))
#define MAX_PATH            260

/* errors (GetLastError) */
#define ERROR_SUCCESS               0
#define ERROR_INVALID_FUNCTION      1
#define ERROR_FILE_NOT_FOUND        2
#define ERROR_PATH_NOT_FOUND        3
#define ERROR_TOO_MANY_OPEN_FILES   4
#define ERROR_ACCESS_DENIED         5
#define ERROR_INVALID_HANDLE        6
#define ERROR_NOT_ENOUGH_MEMORY     8
#define ERROR_INVALID_DATA          13
#define ERROR_OUTOFMEMORY           14
#define ERROR_INVALID_DRIVE         15
#define ERROR_NO_MORE_FILES         18
#define ERROR_WRITE_PROTECT         19
#define ERROR_NOT_READY             21
#define ERROR_SHARING_VIOLATION     32
#define ERROR_HANDLE_EOF            38
#define ERROR_NOT_SUPPORTED         50
#define ERROR_FILE_EXISTS           80
#define ERROR_INVALID_PARAMETER     87
#define ERROR_BROKEN_PIPE           109
#define ERROR_DISK_FULL             112
#define ERROR_CALL_NOT_IMPLEMENTED  120
#define ERROR_INSUFFICIENT_BUFFER   122
#define ERROR_INVALID_NAME          123
#define ERROR_MOD_NOT_FOUND         126
#define ERROR_PROC_NOT_FOUND        127
#define ERROR_DIR_NOT_EMPTY         145
#define ERROR_ALREADY_EXISTS        183
#define ERROR_ENVVAR_NOT_FOUND      203
#define ERROR_MORE_DATA             234
#define ERROR_NO_MORE_ITEMS         259
#define ERROR_INVALID_ADDRESS       487
#define ERROR_ARITHMETIC_OVERFLOW   534
#define ERROR_IO_PENDING            997
#define ERROR_NOACCESS              998
#define ERROR_INVALID_WINDOW_HANDLE 1400
#define ERROR_INVALID_MENU_HANDLE   1401
#define ERROR_CLASS_ALREADY_EXISTS  1410
#define ERROR_CLASS_HAS_WINDOWS     1412
#define ERROR_INVALID_INDEX         1413
#define ERROR_CANNOT_FIND_WND_CLASS 1407
#define ERROR_TLW_WITH_WSCHILD      1406
#define ERROR_NOT_ENOUGH_QUOTA      1816
#define ERROR_CONTROL_ID_NOT_FOUND  1421
#define ERROR_INVALID_THREAD_ID     1444
#define ERROR_NO_SYSTEM_RESOURCES   1450
#define ERROR_CLASS_DOES_NOT_EXIST  1411
#define ERROR_RESOURCE_DATA_NOT_FOUND 1812
#define ERROR_RESOURCE_TYPE_NOT_FOUND 1813
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814
#define ERROR_TIMEOUT               1460
#define ERROR_CANCELLED             1223
#define ERROR_FILENAME_EXCED_RANGE  206

#define WAIT_OBJECT_0       0
#define WAIT_ABANDONED_0    0x80
#define WAIT_TIMEOUT        258
#define WAIT_IO_COMPLETION  0xC0
#define WAIT_FAILED         0xFFFFFFFF
#define INFINITE            0xFFFFFFFF
#define STILL_ACTIVE        259

/* ------------------------------------------------------------ exceptions */
#define EXCEPTION_MAXIMUM_PARAMETERS 15
typedef struct _EXCEPTION_RECORD {
    DWORD ExceptionCode, ExceptionFlags;
    struct _EXCEPTION_RECORD *ExceptionRecord;
    PVOID ExceptionAddress;
    DWORD NumberParameters;
    ULONG_PTR ExceptionInformation[EXCEPTION_MAXIMUM_PARAMETERS];
} EXCEPTION_RECORD, *PEXCEPTION_RECORD;

typedef struct {
    DWORD ControlWord, StatusWord, TagWord, ErrorOffset, ErrorSelector, DataOffset, DataSelector;
    BYTE RegisterArea[80];
    DWORD Cr0NpxState;
} FLOATING_SAVE_AREA;

#ifdef __x86_64__
typedef struct { ULONGLONG Low; LONGLONG High; } M128A;
/* the x64 CONTEXT (offsets matter: amd64/w32entry.asm and every unwinder read it) */
typedef struct __attribute__((aligned(16))) _CONTEXT {
    ULONGLONG P1Home, P2Home, P3Home, P4Home, P5Home, P6Home;   /* 000 */
    DWORD ContextFlags;                                         /* 030 */
    DWORD MxCsr;                                                /* 034 */
    WORD SegCs, SegDs, SegEs, SegFs, SegGs, SegSs;              /* 038 */
    DWORD EFlags;                                               /* 044 */
    ULONGLONG Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;                     /* 048 */
    ULONGLONG Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi;           /* 078 */
    ULONGLONG R8, R9, R10, R11, R12, R13, R14, R15;             /* 0B8 */
    ULONGLONG Rip;                                              /* 0F8 */
    union {
        BYTE FltSave[512];                                      /* 100: FXSAVE image */
        struct { M128A Header[2]; M128A Legacy[8]; M128A Xmm[16]; BYTE Pad[96]; };
    };
    M128A VectorRegister[26];                                   /* 300 */
    ULONGLONG VectorControl, DebugControl, LastBranchToRip, LastBranchFromRip, LastExceptionToRip, LastExceptionFromRip;
} CONTEXT, *PCONTEXT;
_Static_assert(__builtin_offsetof(CONTEXT, Rip) == 0xF8 && __builtin_offsetof(CONTEXT, Xmm) == 0x1A0 && sizeof(CONTEXT) == 0x4D0, "CONTEXT64");
#define CONTEXT_AMD64       0x00100000
#define CONTEXT_CONTROL     (CONTEXT_AMD64 | 1)
#define CONTEXT_INTEGER     (CONTEXT_AMD64 | 2)
#define CONTEXT_SEGMENTS    (CONTEXT_AMD64 | 4)
#define CONTEXT_FLOATING_POINT (CONTEXT_AMD64 | 8)
#define CONTEXT_FULL        (CONTEXT_CONTROL | CONTEXT_INTEGER | CONTEXT_FLOATING_POINT)
#define CTX_PC(c)           ((c)->Rip)
#define CTX_SP(c)           ((c)->Rsp)
#else
typedef struct _CONTEXT {
    DWORD ContextFlags;
    DWORD Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
    FLOATING_SAVE_AREA FloatSave;
    DWORD SegGs, SegFs, SegEs, SegDs;
    DWORD Edi, Esi, Ebx, Edx, Ecx, Eax;
    DWORD Ebp, Eip, SegCs, EFlags, Esp, SegSs;
    BYTE ExtendedRegisters[512];
} CONTEXT, *PCONTEXT;
#define CONTEXT_i386        0x00010000
#define CONTEXT_CONTROL     (CONTEXT_i386 | 1)
#define CONTEXT_INTEGER     (CONTEXT_i386 | 2)
#define CONTEXT_SEGMENTS    (CONTEXT_i386 | 4)
#define CONTEXT_FULL        (CONTEXT_CONTROL | CONTEXT_INTEGER | CONTEXT_SEGMENTS)
#define CTX_PC(c)           ((c)->Eip)
#define CTX_SP(c)           ((c)->Esp)
#endif

typedef struct { PEXCEPTION_RECORD ExceptionRecord; PCONTEXT ContextRecord; } EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;

typedef struct _EXCEPTION_REGISTRATION {
    struct _EXCEPTION_REGISTRATION *Next;
    DWORD (CDECL *Handler)(PEXCEPTION_RECORD, struct _EXCEPTION_REGISTRATION *, PCONTEXT, PVOID);
} EXCEPTION_REGISTRATION, *PEXCEPTION_REGISTRATION;
#define EXCEPTION_CHAIN_END         ((PEXCEPTION_REGISTRATION)-1)

#define ExceptionContinueExecution  0
#define ExceptionContinueSearch     1
#define ExceptionNestedException    2
#define ExceptionCollidedUnwind     3
#define EXCEPTION_NONCONTINUABLE    0x01
#define EXCEPTION_UNWINDING         0x02
#define EXCEPTION_EXIT_UNWIND       0x04
#define EXCEPTION_STACK_INVALID     0x08
#define EXCEPTION_NESTED_CALL       0x10
#define EXCEPTION_TARGET_UNWIND     0x20
#define EXCEPTION_COLLIDED_UNWIND   0x40
#define EXCEPTION_UNWIND            (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND | EXCEPTION_TARGET_UNWIND | EXCEPTION_COLLIDED_UNWIND)

#define EXCEPTION_EXECUTE_HANDLER       1
#define EXCEPTION_CONTINUE_SEARCH       0
#define EXCEPTION_CONTINUE_EXECUTION    (-1)

#define EXCEPTION_ACCESS_VIOLATION      0xC0000005
#define EXCEPTION_INT_DIVIDE_BY_ZERO    0xC0000094
#define EXCEPTION_INT_OVERFLOW          0xC0000095
#define EXCEPTION_ILLEGAL_INSTRUCTION   0xC000001D
#define EXCEPTION_PRIV_INSTRUCTION      0xC0000096
#define EXCEPTION_STACK_OVERFLOW        0xC00000FD
#define EXCEPTION_BREAKPOINT            0x80000003
#define EXCEPTION_SINGLE_STEP           0x80000004
#define EXCEPTION_FLT_DIVIDE_BY_ZERO    0xC000008E
#define EXCEPTION_FLT_INVALID_OPERATION 0xC0000090
#define EXCEPTION_FLT_OVERFLOW          0xC0000091
#define EXCEPTION_FLT_UNDERFLOW         0xC0000093
#define EXCEPTION_FLT_INEXACT_RESULT    0xC000008F
#define EXCEPTION_FLT_STACK_CHECK       0xC0000092
#define EXCEPTION_FLT_DENORMAL_OPERAND  0xC000008D
#define EXCEPTION_NONCONTINUABLE_EXCEPTION 0xC0000025
#define EXCEPTION_INVALID_DISPOSITION   0xC0000026
#define STATUS_UNWIND_CONSOLIDATE       0x80000029
#define EXCEPTION_MSVC_CPP              0xE06D7363
typedef LONG (WINAPI *LPTOP_LEVEL_EXCEPTION_FILTER)(PEXCEPTION_POINTERS);

/* ------------------------------------------------------------ the process and its threads */
#define W32_TEB_SIZE        0x2000
#define W32_TLS_SLOTS       64
#define W32_TLS_EXPANSION   1024
#define W32_MAX_HANDLES     1024
#define W32_MAX_MODULES     48

/* the TEB as programs see it (offsets matter: fs:[0], fs:[18h], fs:[2Ch], fs:[30h], fs:[34h], fs:[0E10h]) */
#ifdef __x86_64__
/* the 64-bit TEB (gs:[30h] Self, gs:[58h] TLS, gs:[60h] PEB, gs:[68h] last error, gs:[1480h] slots) */
typedef struct _W32_TEB {
    PVOID ExceptionList;                    /* 000 */
    PVOID StackBase;                        /* 008 */
    PVOID StackLimit;                       /* 010 */
    PVOID SubSystemTib;                     /* 018 */
    PVOID FiberData;                        /* 020 */
    PVOID ArbitraryUserPointer;             /* 028 */
    struct _W32_TEB *Self;                  /* 030 */
    PVOID EnvironmentPointer;               /* 038 */
    DWORD_PTR UniqueProcess;                /* 040 */
    DWORD_PTR UniqueThread;                 /* 048 */
    PVOID ActiveRpcHandle;                  /* 050 */
    PVOID *ThreadLocalStoragePointer;       /* 058 */
    struct _W32_PEB *Peb;                   /* 060 */
    DWORD LastErrorValue;                   /* 068 */
    BYTE Pad1[0x1480 - 0x6C];
    PVOID TlsSlots[W32_TLS_SLOTS];          /* 1480 */
    LIST_ENTRY TlsLinks;                    /* 1680 */
    BYTE Pad2[0x1780 - 0x1690];
    PVOID *TlsExpansionSlots;               /* 1780 */
} W32_TEB, *PW32_TEB;
_Static_assert(__builtin_offsetof(W32_TEB, TlsExpansionSlots) == 0x1780, "TEB64");

typedef struct _W32_PEB_LDR {
    ULONG Length;
    BOOLEAN Initialized;
    PVOID SsHandle;
    LIST_ENTRY InLoadOrder, InMemoryOrder, InInitializationOrder;
} W32_PEB_LDR;

typedef struct _W32_PEB {
    BYTE InheritedAddressSpace, ReadImageFileExecOptions, BeingDebugged, Spare;  /* 00 */
    BYTE Pad0[4];
    HANDLE Mutant;                          /* 08 */
    PVOID ImageBaseAddress;                 /* 10 */
    W32_PEB_LDR *Ldr;                       /* 18 */
    PVOID ProcessParameters;                /* 20 */
    PVOID SubSystemData;                    /* 28 */
    HANDLE ProcessHeap;                     /* 30 */
    BYTE Pad1[0xB8 - 0x38];
    DWORD NumberOfProcessors;               /* B8 */
    DWORD NtGlobalFlag;                     /* BC */
    BYTE Pad2[0x118 - 0xC0];
    DWORD OSMajorVersion;                   /* 118 */
    DWORD OSMinorVersion;                   /* 11C */
    WORD OSBuildNumber;                     /* 120 */
    WORD OSCSDVersion;                      /* 122 */
    DWORD OSPlatformId;                     /* 124 */
    BYTE Pad3[0x400 - 0x128];
    W32_PEB_LDR LdrData;                    /* ApexOS: where Ldr points */
} W32_PEB, *PW32_PEB;
_Static_assert(__builtin_offsetof(W32_PEB, OSPlatformId) == 0x124, "PEB64");
#else
typedef struct _W32_TEB {
    PEXCEPTION_REGISTRATION ExceptionList;  /* 00 */
    PVOID StackBase;                        /* 04 */
    PVOID StackLimit;                       /* 08 */
    PVOID SubSystemTib;                     /* 0C */
    PVOID FiberData;                        /* 10 */
    PVOID ArbitraryUserPointer;             /* 14 */
    struct _W32_TEB *Self;                  /* 18 */
    PVOID EnvironmentPointer;               /* 1C */
    DWORD UniqueProcess;                    /* 20 */
    DWORD UniqueThread;                     /* 24 */
    PVOID ActiveRpcHandle;                  /* 28 */
    PVOID *ThreadLocalStoragePointer;       /* 2C */
    struct _W32_PEB *Peb;                   /* 30 */
    DWORD LastErrorValue;                   /* 34 */
    BYTE Pad1[0xE10 - 0x38];
    PVOID TlsSlots[W32_TLS_SLOTS];          /* E10 */
    LIST_ENTRY TlsLinks;                    /* F10 */
    BYTE Pad2[0xF94 - 0xF18];
    PVOID *TlsExpansionSlots;               /* F94 */
} W32_TEB, *PW32_TEB;

typedef struct _W32_PEB_LDR {
    ULONG Length;
    BOOLEAN Initialized;
    PVOID SsHandle;
    LIST_ENTRY InLoadOrder, InMemoryOrder, InInitializationOrder;
} W32_PEB_LDR;

typedef struct _W32_PEB {
    BYTE InheritedAddressSpace, ReadImageFileExecOptions, BeingDebugged, Spare;  /* 00 */
    HANDLE Mutant;                          /* 04 */
    PVOID ImageBaseAddress;                 /* 08 */
    W32_PEB_LDR *Ldr;                       /* 0C */
    PVOID ProcessParameters;                /* 10 */
    PVOID SubSystemData;                    /* 14 */
    HANDLE ProcessHeap;                     /* 18 */
    BYTE Pad1[0x64 - 0x1C];
    DWORD NumberOfProcessors;               /* 64 */
    DWORD NtGlobalFlag;                     /* 68 */
    BYTE Pad2[0xA4 - 0x6C];
    DWORD OSMajorVersion;                   /* A4 */
    DWORD OSMinorVersion;                   /* A8 */
    WORD OSBuildNumber;                     /* AC */
    WORD OSCSDVersion;                      /* AE */
    DWORD OSPlatformId;                     /* B0 */
    BYTE Pad3[0x200 - 0xB4];
    W32_PEB_LDR LdrData;                    /* ApexOS: where Ldr points */
} W32_PEB, *PW32_PEB;
#endif

typedef struct _W32_MODULE {
    PUCHAR Base;
    ULONG Size;
    ULONG Entry;                            /* RVA, 0 = none */
    BOOLEAN IsDll, Fixed, Initialized, Builtin;
    LONG RefCount;
    WCHAR Path[MAX_PATH];
    CHAR Name[64];                          /* "CARDS.DLL" */
    ULONG ResourceRva, ResourceSize;
    ULONG ExportRva, ExportSize;
    ULONG TlsIndex;                         /* static TLS slot, or ~0 */
    ULONG TlsStart, TlsEnd, TlsZero;        /* the template (VAs), and how much to zero after it */
    PULONG_PTR TlsCallbacks;
    ULONG PdataRva, PdataSize;              /* x86-64: the function table (.pdata) the unwinder reads */
} W32_MODULE, *PW32_MODULE;

/* kernel objects behind HANDLEs */
typedef enum { W32H_FREE, W32H_FILE, W32H_FIND, W32H_EVENT, W32H_MUTEX, W32H_SEMAPHORE, W32H_THREAD,
               W32H_PROCESS, W32H_CONSOLE_IN, W32H_CONSOLE_OUT, W32H_MAPPING, W32H_TIMER, W32H_CHANGE } W32_HTYPE;

typedef struct _W32_OBJECT {
    W32_HTYPE Type;
    LONG Refs;
    WCHAR Name[64];                         /* named events/mutexes/semaphores/mappings */
    union {
        struct { HANDLE Zw; WCHAR Path[MAX_PATH]; BOOLEAN Append, Dir, DeleteOnClose; ULONG Access; LONGLONG Pos; } File;
        struct { HANDLE Zw; WCHAR Pattern[MAX_PATH]; WCHAR Dir[MAX_PATH]; PUCHAR Buf; ULONG Len, Pos; BOOLEAN Done; } Find;
        struct { KEVENT Event; BOOLEAN Manual; } Event;
        struct { KEVENT Free; PKTHREAD Owner; LONG Count; } Mutex;
        struct { KSEMAPHORE Sem; LONG Max; } Semaphore;
        struct { struct _W32_THREAD *T; } Thread;
        struct { struct _W32_PROCESS *P; ULONG Pid; } Process;
        struct { PUCHAR Data; ULONG Size; HANDLE File; BOOLEAN Dirty; WCHAR Path[MAX_PATH]; } Mapping;
        struct { KTIMER Timer; BOOLEAN Manual; } Timer;
        struct { PVOID Con; } Console;
    };
} W32_OBJECT, *PW32_OBJECT;

typedef struct _W32_THREAD W32_THREAD, *PW32_THREAD;
typedef struct _W32_PROCESS W32_PROCESS, *PW32_PROCESS;

/* a thread's messages */
typedef struct _MSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; DWORD time; POINT pt; } MSG, *PMSG, *LPMSG;
#define W32_QUEUE 512
typedef struct _W32_SENT {
    struct _W32_SENT *Next;
    MSG Msg;
    LRESULT Result;
    BOOLEAN Done, Unicode;
    KEVENT DoneEvent;
} W32_SENT;
typedef struct _W32_TIMER {
    HWND Hwnd;
    UINT_PTR Id;
    UINT Elapse;
    ULONGLONG Due;
    PVOID Proc;                             /* TIMERPROC */
    BOOLEAN Used;
} W32_TIMER;

struct _W32_THREAD {
    LIST_ENTRY Link;                        /* the process's threads */
    PW32_PROCESS Process;
    PKTHREAD Thread;
    PW32_TEB Teb;
    ULONG StackBase, StackSize;             /* in the low 2 GB */
    ULONG Tid;
    PVOID Start, Param;                     /* LPTHREAD_START_ROUTINE */
    DWORD ExitCode;
    BOOLEAN Main, Exited, Suspended;
    KEVENT ResumeEvent;
    KEVENT DoneEvent;                       /* the thread has ended */
    /* messages */
    KEVENT QueueEvent;                      /* something arrived */
    MSG Posted[W32_QUEUE];
    ULONG PHead, PTail;
    W32_SENT *Sent;                         /* sent to this thread, waiting */
    BOOLEAN QuitPosted;
    int QuitCode;
    BOOLEAN PaintPending, TimerPending;
    W32_TIMER Timers[32];
    LONG InSendMessage;
    DWORD LastMessageTime;
    POINT LastMessagePos;
    /* exceptions */
    EXCEPTION_RECORD PendingRecord;
    CONTEXT PendingContext;
    BOOLEAN InDispatch;
    ULONG DispatchDepth;
    /* hooks / misc */
    PVOID TlsBlock;                         /* static TLS (.tls) array */
    BOOLEAN CrtStarted;
    /* windows */
    HWND Focus, Active, Capture;
    BOOLEAN CaptureNc;                      /* a modal loop (scroll bar, menu) has the mouse */
    ULONG WindowCount;
    PVOID ModalLoop;                        /* the innermost modal loop's state */
    PVOID CxxObject, CxxThrowInfo;          /* the C++ exception being handled (for throw;) */
    LONG CxxUncaught;
    PVOID CxxCatchFrame[16];             /* catch blocks running: their frame and the parent's esp */
    ULONG CxxCatchEsp[16];
    ULONG CxxCatchDepth;
    PVOID Cxx64;                            /* x86-64: the catch blocks running (w64seh.c) */
    PVOID W64Ctx;                           /* x86-64: the exception being dispatched: where it happened */
    USHORT ComInit;                      /* CoInitialize count */
    UCHAR ComMode;
    int SubclassIndex;                   /* comctl32: where DefSubclassProc goes on */
    PVOID TraceStack;                    /* /W32TRACE */
    PVOID CrtThread;                        /* msvcrt's per-thread state (errno, strtok...) */
};

struct _W32_PROCESS {
    LIST_ENTRY Link;
    ULONG Pid;
    WCHAR ImagePath[MAX_PATH];
    CHAR Name[64];                          /* "winmine" */
    PW32_PEB Peb;
    W32_MODULE *Modules[W32_MAX_MODULES];
    ULONG ModuleCount;
    PW32_MODULE Exe;
    HANDLE ProcessHeap;
    LIST_ENTRY Heaps;
    LIST_ENTRY Threads;
    LONG ThreadCount;
    FAST_MUTEX Lock;
    PW32_OBJECT Handles[W32_MAX_HANDLES];
    /* the command line and the environment */
    PCHAR CmdLineA;
    PWCHAR CmdLineW;
    PWCHAR EnvW;                            /* NAME=VALUE\0...\0 */
    ULONG EnvChars;
    PCHAR EnvA;
    WCHAR CurDir[MAX_PATH];
    /* TLS */
    ULONG TlsBitmap[W32_TLS_SLOTS / 32];
    ULONG TlsExpansionBitmap[W32_TLS_EXPANSION / 32];
    ULONG StaticTlsCount;
    /* exiting */
    BOOLEAN Exiting, Crashed, Console, Unicode;
    DWORD ExitCode;
    KEVENT ExitedEvent;                     /* all threads gone */
    KEVENT ExitingEvent;                    /* ExitProcess was called: waits end */
    LPTOP_LEVEL_EXCEPTION_FILTER UnhandledFilter;
    UINT ErrorMode;
    ULONG WindowCount;
    PSHWINDOW ConsoleWin;
    PVOID ConsoleData;
    HANDLE StdIn, StdOut, StdErr;
    WCHAR Title[128];
    PVOID CtrlHandlers[8];
    PVOID AtExit[64];                       /* msvcrt atexit */
    ULONG AtExitCount;
    PVOID CrtData;                          /* msvcrt's per-process state */
    PMM_SPACE Space;                        /* its own low 2 GB */
    CHAR ExeNameA[MAX_PATH];                /* the program's path, for _pgmptr */
    BOOLEAN Elevated;
    ULONG StartTick;
    UCHAR CompatMode, CompatFlags;          /* Properties > Compatibility (appcompat.h) */
};

/* w32proc.c */
extern LIST_ENTRY W32Processes;
extern FAST_MUTEX W32ListLock;
PW32_THREAD W32CurrentThread(VOID);
PW32_PROCESS W32CurrentProcess(VOID);
static inline PW32_TEB W32Teb(VOID) { PW32_THREAD t = W32CurrentThread(); return t ? t->Teb : NULL; }
VOID     W32SetLastError(DWORD Error);
DWORD    W32GetLastError(VOID);
DWORD    W32ErrorFromStatus(NTSTATUS Status);
BOOLEAN  W32IsWindowsProgram(PCWSTR Path);
NTSTATUS W32StartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);
VOID     W32ExitProcess(DWORD Code) DECLSPEC_NORETURN;
VOID     W32ExitThread(DWORD Code) DECLSPEC_NORETURN;
VOID     W32TerminateProcess(PW32_PROCESS P, DWORD Code);
PW32_PROCESS W32FindProcess(ULONG Pid);
PW32_THREAD W32CreateThread(PW32_PROCESS P, PVOID Start, PVOID Param, ULONG StackSize, BOOLEAN Suspended);
HANDLE   W32NewHandle(PW32_OBJECT Obj);
HANDLE   W32NewHandleIn(PW32_PROCESS P, PW32_OBJECT Obj);
PW32_OBJECT W32NewObject(W32_HTYPE Type);
PW32_OBJECT W32Ref(HANDLE h, W32_HTYPE Type);   /* NULL + ERROR_INVALID_HANDLE when not that type */
VOID     W32DerefObject(PW32_OBJECT o);
BOOL     W32CloseHandle(HANDLE h);
NTSTATUS W32WaitObjects(ULONG Count, PW32_OBJECT *Objs, BOOLEAN All, ULONG Ms, BOOLEAN Alertable, PKEVENT Extra, PULONG Which);
BOOLEAN  W32ProcessExiting(VOID);
VOID     W32CheckExit(VOID);                  /* a thread of an exiting process ends here */
PW32_MODULE W32FindModule(PW32_PROCESS P, PVOID Base);
PW32_MODULE W32FindModuleByName(PW32_PROCESS P, PCWSTR Name);
PW32_MODULE W32LoadLibrary(PCWSTR Name, BOOLEAN AsData, PNTSTATUS Status);
BOOL     W32FreeLibrary(PW32_MODULE M);
PVOID    W32GetProcAddress(PW32_MODULE M, LPCSTR Name);
PVOID    W32FindBuiltin(PCSTR Dll, PCSTR Name, ULONG Ordinal);
PVOID    W32ProcessData(PW32_PROCESS P, PVOID Address);   /* msvcrt: a data export's copy for this program */
BOOLEAN  W32IsBuiltinDll(PCSTR Dll);
VOID     W32RaiseException(DWORD Code, DWORD Flags, DWORD Count, const ULONG_PTR *Args);
VOID     W32Crash(PCSTR What);                 /* ends the process with "has stopped working" */
PVOID    W32ResourceFind(PW32_MODULE M, LPCWSTR Name, LPCWSTR Type, WORD Lang, PULONG Size);
PVOID    W32FileResource(PCWSTR Path, LPCWSTR Name, LPCWSTR Type, PULONG Size);   /* W32Alloc'd copy */
PW32_MODULE W32ModuleFromHandle(HMODULE h);   /* NULL = the exe */
VOID     W32Unimplemented(PCSTR Dll, PCSTR Name);

/* w32mem.c: the low 2 GB, and heaps */
#define MEM_COMMIT      0x1000
#define MEM_RESERVE     0x2000
#define MEM_DECOMMIT    0x4000
#define MEM_RELEASE     0x8000
#define MEM_FREE        0x10000
#define MEM_PRIVATE     0x20000
#define MEM_IMAGE       0x1000000
#define MEM_TOP_DOWN    0x100000
#define PAGE_NOACCESS   0x01
#define PAGE_READONLY   0x02
#define PAGE_READWRITE  0x04
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_READ 0x20
PVOID    W32VirtualAlloc(PW32_PROCESS P, ULONG Address, ULONG Size, ULONG Type, ULONG Protect);
BOOL     W32VirtualFree(PW32_PROCESS P, ULONG Address, ULONG Size, ULONG Type);
BOOLEAN  W32VirtualQuery(ULONG Address, PULONG Base, PULONG AllocBase, PULONG Size, PULONG State, PULONG Protect, PULONG Type);
VOID     W32FreeProcessMemory(PW32_PROCESS P);
BOOLEAN  W32IsMapped(ULONG Address, ULONG Size);
HANDLE   W32HeapCreate(PW32_PROCESS P, ULONG Flags, ULONG Initial, ULONG Max);
BOOL     W32HeapDestroy(HANDLE Heap);
PVOID    W32HeapAlloc(HANDLE Heap, ULONG Flags, ULONG Size);
PVOID    W32HeapReAlloc(HANDLE Heap, ULONG Flags, PVOID Ptr, ULONG Size);
BOOL     W32HeapFree(HANDLE Heap, ULONG Flags, PVOID Ptr);
ULONG    W32HeapSize(HANDLE Heap, ULONG Flags, LPCVOID Ptr);
BOOLEAN  W32HeapValid(HANDLE Heap, LPCVOID Ptr);
#define W32_SHARED ((PW32_PROCESS)1)          /* W32VirtualAlloc: the shared top of the low 2 GB (stacks) */
PVOID    W32Alloc(ULONG Size);                 /* the process heap, zeroed */
PWCHAR   W32DupPoolW(LPCWSTR In);          /* a copy in the kernel pool */
VOID     W32Free(PVOID Ptr);
#define HEAP_NO_SERIALIZE           0x01
#define HEAP_GENERATE_EXCEPTIONS    0x04
#define HEAP_ZERO_MEMORY            0x08
#define HEAP_REALLOC_IN_PLACE_ONLY  0x10

/* strings: A <-> W (the ANSI code page is Windows-1252) */
ULONG    W32AtoW(PWCHAR Out, ULONG OutChars, LPCSTR In, LONG InLen);    /* InLen -1 = to the NUL; returns chars written incl. NUL */
ULONG    W32WtoA(PCHAR Out, ULONG OutSize, LPCWSTR In, LONG InLen);
PWCHAR   W32DupAtoW(LPCSTR In);                /* W32Alloc'd, NULL for NULL; ints (resource ids) pass through */
PCHAR    W32DupWtoA(LPCWSTR In);
PWCHAR   W32DupW(LPCWSTR In);
#define W32_ISATOM(p) IS_INTRESOURCE(p)
VOID     W32Utf8FromW(PCHAR Out, ULONG Size, LPCWSTR In);
WCHAR    W32Upper(WCHAR c);
WCHAR    W32Lower(WCHAR c);
BOOLEAN  W32FullPath(PW32_PROCESS P, LPCWSTR In, PWCHAR Out, ULONG Chars);   /* relative to the current folder */
VOID     W32FileTimeFromNt(LARGE_INTEGER t, LPFILETIME Out);   /* NT times here are local, like FAT */
LONGLONG W32NtFromFileTime(const FILETIME *t);

/* the shell's thread: windows and dialogs live there */
typedef VOID (*W32_DESKTOP_FN)(PVOID Ctx);
VOID     W32OnDesktop(W32_DESKTOP_FN Fn, PVOID Ctx);       /* run on the desktop thread and wait */
VOID     W32OnDesktopAsync(W32_DESKTOP_FN Fn, PVOID Ctx); /* queue it and go on (Ctx must stay valid) */
BOOLEAN  W32IsDesktopThread(VOID);
VOID     W32DesktopTick(VOID);
VOID     W32Initialize(VOID);

/* ------------------------------------------------------------ GDI */
typedef struct { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct {
    DWORD biSize; LONG biWidth, biHeight; WORD biPlanes, biBitCount; DWORD biCompression, biSizeImage;
    LONG biXPelsPerMeter, biYPelsPerMeter; DWORD biClrUsed, biClrImportant;
} BITMAPINFOHEADER, *LPBITMAPINFOHEADER;
typedef struct { DWORD bcSize; WORD bcWidth, bcHeight, bcPlanes, bcBitCount; } BITMAPCOREHEADER;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[1]; } BITMAPINFO, *LPBITMAPINFO;
typedef struct __attribute__((packed)) { WORD bfType; DWORD bfSize; WORD bfReserved1, bfReserved2; DWORD bfOffBits; } BITMAPFILEHEADER;
typedef struct { LONG bmType, bmWidth, bmHeight, bmWidthBytes; WORD bmPlanes, bmBitsPixel; LPVOID bmBits; } BITMAP, *LPBITMAP;
typedef struct { BITMAP dsBm; BITMAPINFOHEADER dsBmih; DWORD dsBitfields[3]; HANDLE dshSection; DWORD dsOffset; } DIBSECTION;
typedef struct { UINT lbStyle; COLORREF lbColor; ULONG_PTR lbHatch; } LOGBRUSH;
typedef struct { UINT lopnStyle; POINT lopnWidth; COLORREF lopnColor; } LOGPEN;
typedef struct { DWORD elpPenStyle, elpWidth; UINT elpBrushStyle; COLORREF elpColor; ULONG_PTR elpHatch; DWORD elpNumEntries; DWORD elpStyleEntry[1]; } EXTLOGPEN;
typedef struct { BYTE peRed, peGreen, peBlue, peFlags; } PALETTEENTRY;
typedef struct { WORD palVersion, palNumEntries; PALETTEENTRY palPalEntry[1]; } LOGPALETTE;
#define LF_FACESIZE 32
typedef struct {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    CHAR lfFaceName[LF_FACESIZE];
} LOGFONTA;
typedef struct {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    WCHAR lfFaceName[LF_FACESIZE];
} LOGFONTW;
typedef struct {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight, tmOverhang,
         tmDigitizedAspectX, tmDigitizedAspectY;
    BYTE tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar, tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICA;
typedef struct {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight, tmOverhang,
         tmDigitizedAspectX, tmDigitizedAspectY;
    WCHAR tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
    BYTE tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
} TEXTMETRICW;
typedef struct { int abcA; UINT abcB; int abcC; } ABC;

typedef enum { GO_FREE, GO_PEN, GO_BRUSH, GO_FONT, GO_BITMAP, GO_REGION, GO_PALETTE, GO_DC, GO_EXTPEN } GDI_TYPE;

typedef struct _GDI_BITMAP {
    LONG Width, Height;
    WORD Bpp;                               /* 1, 4, 8, 16, 24 or 32: as the program sees it */
    LONG Stride;                            /* bytes per row of Bits */
    PUCHAR Bits;                            /* bottom-up unless TopDown */
    BOOLEAN TopDown, DibSection, OwnBits;
    RGBQUAD Colors[256];                    /* 1/4/8 bpp */
    ULONG ColorCount;
    DWORD Masks[3];                         /* 16/32 bpp BI_BITFIELDS */
    HDC SelectedInto;
    PSURFACE Surf;                          /* the 32-bit pixels ApexOS draws on */
} GDI_BITMAP;

typedef struct _GDI_FONT {
    LOGFONTW Log;
    PAPXFONT Font;                          /* the ApexOS font that draws it */
    LONG Height, Ascent, Descent, AvgWidth, MaxWidth;
    BOOLEAN Underline, StrikeOut, Bold;
} GDI_FONT;

typedef struct _GDI_REGION { RECT Bounds; ULONG Count; RECT *Rects; } GDI_REGION;

typedef struct _GDI_OBJ {
    GDI_TYPE Type;
    BOOLEAN Stock;
    WORD Gen;
    LONG SelectCount;
    BOOLEAN DeletePending;
    ULONG Pid;
    union {
        struct { UINT Style; LONG Width; COLORREF Color; } Pen;
        struct { UINT Style; COLORREF Color; ULONG Hatch; struct _GDI_OBJ *Pattern; } Brush;
        GDI_FONT Font;
        GDI_BITMAP Bitmap;
        GDI_REGION Rgn;
        struct { ULONG Count; PALETTEENTRY Entries[256]; } Pal;
        struct _GDI_DC *Dc;
    };
} GDI_OBJ, *PGDI_OBJ;

typedef struct _GDI_DC {
    HDC Handle;
    struct _W32_WND *Wnd;                   /* window DCs */
    BOOLEAN Memory, Client, Paint, Screen, Info;
    PGDI_OBJ Bitmap;                        /* memory DCs: the selected bitmap */
    PSURFACE Surface;                       /* window DCs: the top-level window's surface */
    POINT Origin;                           /* window DCs: the window's offset in that surface */
    RECT ClipBase;                          /* in surface coordinates: the window's visible area */
    PGDI_OBJ ClipRgn;                       /* SelectClipRgn, in device coordinates */
    PGDI_OBJ Pen, Brush, Font, Palette, DefBitmap;
    COLORREF TextColor, BkColor;
    int BkMode, Rop2, StretchMode, MapMode, PolyFill, TextAlign;
    POINT Cur;                              /* MoveToEx */
    POINT ViewportOrg, WindowOrg, BrushOrg;
    SIZE ViewportExt, WindowExt;
    LONG CharExtra;
    struct _GDI_DC *Saved;                  /* SaveDC */
    int SaveLevel;
    ULONG Tid;
    BOOLEAN InPath;                         /* BeginPath: drawing is recorded (and dropped) */
    ULONG Printer;                          /* printer DCs (w32print.c): the printer + 1, its job, a page begun */
    ULONG PrintJob;
    BOOLEAN PageStarted;
    PGDI_OBJ VisRgn;                        /* window DCs: what may be drawn on (device coordinates), owned by the DC */
    int ArcDir;
} GDI_DC, *PGDI_DC;

PGDI_OBJ GdiObj(HGDIOBJ h);
PGDI_OBJ GdiObjType(HGDIOBJ h, GDI_TYPE Type);
HGDIOBJ  GdiNewObj(GDI_TYPE Type, PGDI_OBJ *Out);
HGDIOBJ  GdiHandleOf(PGDI_OBJ o);
PGDI_DC  GdiDc(HDC h);
HDC      GdiCreateWindowDc(struct _W32_WND *Wnd, BOOLEAN Client, BOOLEAN Paint);
VOID     GdiReleaseWindowDc(HDC h);
VOID     GdiSetVisRgn(PGDI_DC dc, HRGN Rgn);                              /* takes the region (NULL = none) */
VOID     GdiDcTarget(PGDI_DC dc, PSURFACE *S, RECT *Clip, POINT *Off);   /* where drawing goes */
VOID     GdiDcChanged(PGDI_DC dc, RECT DevRect);                         /* tell the window what was drawn */
ULONG    GdiColor(PGDI_DC dc, COLORREF c);                               /* to 0xAARRGGBB */
COLORREF GdiColorRef(ULONG Argb);
PAPXFONT GdiPickFont(LPCWSTR Face, LONG Height, BOOLEAN Bold, BOOLEAN Italic, LONG *ActualHeight);
LONG     GdiTextWidthW(PGDI_DC dc, LPCWSTR s, int n);
VOID     GdiTextOutW(PGDI_DC dc, int x, int y, LPCWSTR s, int n, const RECT *clip, BOOL Opaque, const RECT *Fill);
VOID     GdiFillRectBrush(PGDI_DC dc, RECT r, PGDI_OBJ brush);           /* r in logical coordinates */
PGDI_OBJ GdiGetStock(int Index);
HFONT    GdiDefaultGuiFont(VOID);
VOID     GdiFreeProcessObjects(ULONG Pid);
PSURFACE GdiBitmapToSurface(PGDI_OBJ bmp);                               /* a 32-bit copy (caller frees) */
HBITMAP  GdiBitmapFromDib(const BITMAPINFO *bi, const VOID *Bits, UINT Usage);
VOID     GdiInitialize(VOID);
#define GDI_ERROR 0xFFFFFFFFu
#ifndef ABS
#define ABS(x) ((x) < 0 ? -(x) : (x))
#endif
/* gdi32 exports other parts of the subsystem call */
BOOL     WINAPI gdi32_DeleteObject(HGDIOBJ h);
HGDIOBJ  WINAPI gdi32_SelectObject(HDC hdc, HGDIOBJ h);
HGDIOBJ  WINAPI gdi32_GetStockObject(int Index);
HDC      WINAPI gdi32_CreateCompatibleDC(HDC hdc);
BOOL     WINAPI gdi32_DeleteDC(HDC h);
HBITMAP  WINAPI gdi32_CreateCompatibleBitmap(HDC hdc, int w, int h);
HBITMAP  WINAPI gdi32_CreateBitmap(int w, int h, UINT planes, UINT bpp, const VOID *bits);
HBRUSH   WINAPI gdi32_CreateSolidBrush(COLORREF c);
HPEN     WINAPI gdi32_CreatePen(int Style, int Width, COLORREF Color);
HRGN     WINAPI gdi32_CreateRectRgn(int l, int t, int r, int b);
int      WINAPI gdi32_CombineRgn(HRGN d, HRGN a, HRGN b, int Mode);
int      WINAPI gdi32_OffsetRgn(HRGN h, int x, int y);
int      WINAPI gdi32_GetRgnBox(HRGN h, LPRECT r);
int      WINAPI gdi32_SelectClipRgn(HDC h, HRGN r);
int      WINAPI gdi32_IntersectClipRect(HDC h, int l, int t, int r, int b);
int      WINAPI gdi32_ExcludeClipRect(HDC h, int l, int t, int r, int b);
BOOL     WINAPI gdi32_BitBlt(HDC hd, int x, int y, int w, int h, HDC hs, int sx, int sy, DWORD Rop);
BOOL     WINAPI gdi32_StretchBlt(HDC hd, int x, int y, int w, int h, HDC hs, int sx, int sy, int sw, int sh, DWORD Rop);
BOOL     WINAPI gdi32_PatBlt(HDC h, int x, int y, int w, int hh, DWORD Rop);
COLORREF WINAPI gdi32_SetTextColor(HDC h, COLORREF c);
COLORREF WINAPI gdi32_SetBkColor(HDC h, COLORREF c);
int      WINAPI gdi32_SetBkMode(HDC h, int m);
BOOL     WINAPI gdi32_MoveToEx(HDC h, int x, int y, LPPOINT old);
BOOL     WINAPI gdi32_LineTo(HDC h, int x, int y);
BOOL     WINAPI gdi32_Rectangle(HDC h, int l, int t, int r, int b);
BOOL     WINAPI gdi32_ExtTextOutW(HDC h, int x, int y, UINT Options, const RECT *r, LPCWSTR s, UINT n, const INT *Dx);
BOOL     WINAPI gdi32_GetTextExtentPoint32W(HDC h, LPCWSTR s, int n, LPSIZE sz);
BOOL     WINAPI gdi32_GetTextMetricsW(HDC h, TEXTMETRICW *tm);
int      WINAPI gdi32_GetObjectW(HGDIOBJ h, int n, LPVOID out);
int      WINAPI gdi32_SaveDC(HDC h);
BOOL     WINAPI gdi32_RestoreDC(HDC h, int Level);
BOOL     WINAPI gdi32_SetViewportOrgEx(HDC h, int x, int y, LPPOINT p);
int      WINAPI gdi32_GetDIBits(HDC hdc, HBITMAP hb, UINT Start, UINT Lines, LPVOID Bits, BITMAPINFO *bi, UINT Usage);
HBITMAP  WINAPI gdi32_CreateDIBSection(HDC hdc, const BITMAPINFO *bi, UINT Usage, PVOID *BitsOut, HANDLE Section, DWORD Offset);
int      WINAPI user32_FillRect(HDC h, const RECT *r, HBRUSH b);
int      WINAPI user32_FrameRect(HDC h, const RECT *r, HBRUSH b);
BOOL     WINAPI user32_InvertRect(HDC h, const RECT *r);
COLORREF W32SysColor(int Index);

/* ------------------------------------------------------------ USER */
typedef LRESULT (CALLBACK *WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef INT_PTR (CALLBACK *DLGPROC)(HWND, UINT, WPARAM, LPARAM);
typedef VOID (CALLBACK *TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);

typedef struct {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCSTR lpszMenuName; LPCSTR lpszClassName;
} WNDCLASSA;
typedef struct {
    UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCWSTR lpszMenuName; LPCWSTR lpszClassName;
} WNDCLASSW;
typedef struct {
    UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCSTR lpszMenuName; LPCSTR lpszClassName; HICON hIconSm;
} WNDCLASSEXA;
typedef struct {
    UINT cbSize, style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor;
    HBRUSH hbrBackground; LPCWSTR lpszMenuName; LPCWSTR lpszClassName; HICON hIconSm;
} WNDCLASSEXW;
typedef struct {
    LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style;
    LPCSTR lpszName; LPCSTR lpszClass; DWORD dwExStyle;
} CREATESTRUCTA;
typedef struct {
    LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style;
    LPCWSTR lpszName; LPCWSTR lpszClass; DWORD dwExStyle;
} CREATESTRUCTW;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate; BYTE rgbReserved[32]; } PAINTSTRUCT, *LPPAINTSTRUCT;
typedef struct { HWND hwnd, hwndInsertAfter; int x, y, cx, cy; UINT flags; } WINDOWPOS;
typedef struct { POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize; } MINMAXINFO;
typedef struct { RECT rgrc[3]; WINDOWPOS *lppos; } NCCALCSIZE_PARAMS;
typedef struct { UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition; } WINDOWPLACEMENT;
typedef struct { UINT CtlType, CtlID, itemID, itemAction, itemState; HWND hwndItem; HDC hDC; RECT rcItem; ULONG_PTR itemData; } DRAWITEMSTRUCT;
typedef struct { UINT CtlType, CtlID, itemID, itemWidth, itemHeight; ULONG_PTR itemData; } MEASUREITEMSTRUCT;
typedef struct { HWND hwndFrom; UINT_PTR idFrom; UINT code; } NMHDR;
typedef struct { UINT cbSize, fMask; int nMin, nMax; UINT nPage; int nPos, nTrackPos; } SCROLLINFO, *LPSCROLLINFO;
typedef struct { BOOL fIcon; DWORD xHotspot, yHotspot; HBITMAP hbmMask, hbmColor; } ICONINFO;

/* a window */
typedef struct _W32_CLASS {
    struct _W32_CLASS *Next;
    WCHAR Name[64];
    ATOM Atom;
    UINT Style;
    WNDPROC Proc;
    BOOLEAN Unicode, System, Global;
    int ClsExtra, WndExtra;
    HINSTANCE Instance;
    HICON Icon, IconSm;
    HCURSOR Cursor;
    HBRUSH Background;
    LPCWSTR MenuName;                       /* string or int */
    WCHAR MenuNameBuf[64];
    ULONG Pid;
    PUCHAR Extra;
} W32_CLASS, *PW32_CLASS;

typedef struct _W32_TOPWIN W32_TOPWIN;

typedef struct _W32_WND {
    HWND Handle;
    ULONG Pid;
    PW32_THREAD Thread;
    PW32_CLASS Class;
    WNDPROC Proc;
    BOOLEAN Unicode;                        /* the window procedure wants W messages */
    DWORD Style, ExStyle;
    UINT_PTR Id;                            /* child: control id; top level: menu */
    HMENU Menu;
    HINSTANCE Instance;
    struct _W32_WND *Parent, *Owner, *FirstChild, *Next;   /* children: front to back */
    RECT Rect;                              /* the whole window, in its parent's client coordinates (top level: screen) */
    RECT Client;                            /* the client area, in the same coordinates */
    WCHAR *Text;
    ULONG TextLen;
    LONG_PTR UserData;
    PUCHAR Extra;
    ULONG ExtraSize;
    W32_TOPWIN *Top;                        /* top-level windows: the shell window and surface */
    RECT Update;                            /* invalid part of the client area (client coordinates) */
    BOOLEAN UpdateErase, InPaint, Destroying, Destroyed, Created, Visible, Enabled, ChildIdSet;
    BOOLEAN Dialog;                         /* a dialog box (dialog manager) */
    HWND FocusChild;                        /* dialogs: the control with the focus */
    struct { LPCWSTR Name; HANDLE Data; } Props[8];
    /* scroll bars (WS_HSCROLL/WS_VSCROLL) */
    SCROLLINFO Scroll[2];
    /* controls keep their state here */
    PVOID CtlData;
    HFONT Font;                             /* WM_SETFONT */
    HICON Icon, IconSm;
    LONG_PTR DlgResult, DlgMsgResult;
    PVOID DlgProc;
    BOOLEAN DlgEnded, DlgUnicode, DlgModal;
    LONG_PTR DlgUser;
    HWND DlgDefId;
    LONG ShowCmd;
    HDC OwnDc;                              /* CS_OWNDC / CS_CLASSDC */
    BOOLEAN NoFrame;                        /* its WM_NCCALCSIZE takes the whole window (skinned programs) */
    BOOLEAN NoRedraw;                       /* WM_SETREDRAW FALSE */
} W32_WND, *PW32_WND;

/* a top-level window: a shell window whose client area shows Surface.
   The desktop thread owns Win; the program's thread asks for changes through the Want/Need
   fields, which the desktop applies on its next pass (W32TopTick). */
struct _W32_TOPWIN {
    SHWINDOW Win;                           /* first: the shell hands it back */
    PW32_WND Wnd;                           /* NULL = a free slot */
    PSURFACE Surface;                       /* the shell's client area: the menu bar, then the window's client area */
    FAST_MUTEX SurfLock;                    /* Surface being replaced or shown */
    BOOLEAN Registered, Closing, Framed;
    volatile BOOLEAN Dirty;
    RECT DirtyRect;                         /* surface coordinates */
    CHAR TitleUtf8[160];
    LONG MenuBarH;
    /* asked for by the program */
    volatile BOOLEAN WantOpen, WantMin, WantMax, WantFront, WantFull, NeedRect, NeedTitle, NeedIcon;
    RECT WantClient;                        /* screen: the shell's client area to show */
    /* seen by the desktop */
    RECT ShellClient;                       /* the shell client area last reported to the program */
    BOOLEAN SeenActive, SeenMin, SeenMax, IsFull;
    /* the menu shown by TrackPopupMenu */
    volatile int MenuResult;
    volatile BOOLEAN MenuWaiting, MenuShown;
    SH_MENU_ITEM *MenuItems;
    ULONG MenuCount;
    /* double clicks */
    ULONGLONG LastClick[3];
    POINT LastClickPt[3];
    HWND LastClickWnd[3];
    PAPXIMAGE IconImage;
    HWND Overlay;                           /* a combo box's open list: other windows don't draw over it */
    UCHAR Colors;                           /* Compatibility: 0 full colour, 8 or 16 bits */
};

/* user32 exports other parts call */
typedef struct { DWORD cbSize, dwFlags; HWND hwndTrack; DWORD dwHoverTime; } TRACKMOUSEEVENT;
BOOL     WINAPI user32_TrackMouseEvent(TRACKMOUSEEVENT *t);
BOOL     WINAPI user32_GetWindowRect(HWND h, LPRECT r);
HDC      WINAPI user32_GetWindowDC(HWND h);
BOOL     WINAPI user32_GetCursorPos(LPPOINT p);
BOOL     WINAPI user32_AdjustWindowRectEx(LPRECT r, DWORD Style, BOOL Menu, DWORD ExStyle);
BOOL     WINAPI user32_EnableWindow(HWND h, BOOL Enable);
LRESULT  WINAPI user32_SendMessageW(HWND h, UINT Msg, WPARAM wp, LPARAM lp);
BOOL     WINAPI user32_PostMessageW(HWND h, UINT Msg, WPARAM wp, LPARAM lp);
HDC      WINAPI user32_GetDC(HWND h);
int      WINAPI user32_ReleaseDC(HWND h, HDC dc);
HDC      WINAPI user32_BeginPaint(HWND h, LPPAINTSTRUCT ps);
BOOL     WINAPI user32_EndPaint(HWND h, const PAINTSTRUCT *ps);
BOOL     WINAPI user32_InvalidateRect(HWND h, const RECT *r, BOOL Erase);
HBRUSH   WINAPI user32_GetSysColorBrush(int i);
BOOL     WINAPI user32_DrawEdge(HDC dc, LPRECT r, UINT Edge, UINT Flags);
BOOL     WINAPI user32_DrawFocusRect(HDC dc, const RECT *r);
BOOL     WINAPI user32_DrawFrameControl(HDC dc, LPRECT rp, UINT Type, UINT State);
UINT_PTR WINAPI user32_SetTimer(HWND h, UINT_PTR Id, UINT Ms, TIMERPROC Proc);
BOOL     WINAPI user32_KillTimer(HWND h, UINT_PTR Id);
BOOL     WINAPI user32_CreateCaret(HWND h, HBITMAP b, int w, int hh);
BOOL     WINAPI user32_DestroyCaret(VOID);
BOOL     WINAPI user32_ShowCaret(HWND h);
BOOL     WINAPI user32_HideCaret(HWND h);
BOOL     WINAPI user32_SetCaretPos(int x, int y);
SHORT    WINAPI user32_GetKeyState(int vk);
BOOL     WINAPI user32_OpenClipboard(HWND h);
BOOL     WINAPI user32_CloseClipboard(VOID);
BOOL     WINAPI user32_EmptyClipboard(VOID);
HANDLE   WINAPI user32_SetClipboardData(UINT Fmt, HANDLE Data);
HANDLE   WINAPI user32_GetClipboardData(UINT Fmt);
BOOL     WINAPI user32_MessageBeep(UINT Type);

/* window handles */
PW32_WND W32Wnd(HWND h);                   /* NULL (and an error) for a stale handle */
PW32_WND W32WndNoErr(HWND h);
#define HWND_DESKTOP    ((HWND)0)
#define HWND_TOP        ((HWND)0)
#define HWND_BOTTOM     ((HWND)1)
#define HWND_TOPMOST    ((HWND)-1)
#define HWND_NOTOPMOST  ((HWND)-2)
#define HWND_MESSAGE    ((HWND)-3)
#define HWND_BROADCAST  ((HWND)0xFFFF)
LRESULT  W32SendMessage(PW32_WND w, UINT Msg, WPARAM wp, LPARAM lp, BOOLEAN Unicode);
BOOL     W32PostMessage(PW32_WND w, HWND h, UINT Msg, WPARAM wp, LPARAM lp);
BOOL     W32PostThreadMessage(PW32_THREAD t, HWND h, UINT Msg, WPARAM wp, LPARAM lp);
LRESULT  W32CallProc(WNDPROC Proc, BOOLEAN ProcUnicode, HWND h, UINT Msg, WPARAM wp, LPARAM lp, BOOLEAN ArgsUnicode);
LRESULT  W32DefWindowProc(PW32_WND w, UINT Msg, WPARAM wp, LPARAM lp, BOOLEAN Unicode);
BOOL     W32GetMessage(LPMSG m, HWND h, UINT Min, UINT Max, UINT Remove, BOOLEAN Wait, BOOLEAN Unicode);
VOID     W32InvalidateRect(PW32_WND w, const RECT *r, BOOL Erase);   /* client coordinates; NULL = all */
VOID     W32ValidateRect(PW32_WND w, const RECT *r);
VOID     W32UpdateWindow(PW32_WND w);
VOID     W32SurfaceDirty(PW32_WND Top, RECT r);    /* surface coordinates */
PW32_WND W32TopOf(PW32_WND w);
POINT    W32ClientOrigin(PW32_WND w);              /* the client area's top left, in its top-level surface */
POINT    W32ScreenOrigin(PW32_WND w);              /* the client area's top left on the screen */
VOID     W32ScreenToClient(PW32_WND w, LPPOINT p);
VOID     W32ClientToScreen(PW32_WND w, LPPOINT p);
PW32_WND W32ChildFromPoint(PW32_WND w, POINT p, BOOLEAN SkipDisabled);   /* p in w's client coordinates */
VOID     W32SetWindowRect(PW32_WND w, RECT r, BOOLEAN Repaint);         /* parent coordinates */
BOOLEAN  W32IsVisible(PW32_WND w);                 /* it and every parent */
HWND     W32CreateWindow(DWORD ExStyle, LPCWSTR Class, LPCWSTR Title, DWORD Style, int x, int y, int cx, int cy,
                         HWND Parent, HMENU Menu, HINSTANCE Inst, LPVOID Param, BOOLEAN Unicode);
BOOL     W32DestroyWindow(PW32_WND w);
VOID     W32DestroyProcessWindows(ULONG Pid);
VOID     W32SetText(PW32_WND w, LPCWSTR Text);
PW32_CLASS W32FindClass(LPCWSTR Name, HINSTANCE Inst);
ATOM     W32RegisterClass(const WNDCLASSEXW *wc, BOOLEAN Unicode, BOOLEAN System);
VOID     W32RegisterSystemClasses(VOID);
VOID     W32SetFocus(PW32_WND w);
PW32_WND W32GetFocus(VOID);
PW32_WND W32GetActive(VOID);
VOID     W32Activate(PW32_WND Top, BOOLEAN On);
LONG     W32FrameMetrics(DWORD Style, DWORD ExStyle, BOOL Menu, RECT *Insets);   /* outer = client + insets */
VOID     W32ShowWindow(PW32_WND w, int Cmd);
VOID     W32DrawMenuBar(PW32_WND Top);
VOID     W32MenuBarClick(PW32_WND Top, LONG x, LONG y);
LONG     W32MenuBarHeight(PW32_WND w);
VOID     W32MenuKey(PW32_WND Top, WCHAR Ch);         /* Alt+letter */
int      W32TrackPopupMenu(HMENU Menu, UINT Flags, int x, int y, PW32_WND Owner, BOOLEAN ReturnCmd);
BOOL     W32TranslateAccelerator(PW32_WND w, HACCEL Accel, LPMSG m, BOOLEAN Unicode);
VOID     W32FreeProcessMenus(ULONG Pid);
INT_PTR  W32DialogBox(HINSTANCE Inst, const VOID *Template, HWND Parent, DLGPROC Proc, LPARAM Param, BOOLEAN Unicode, BOOLEAN Modal, HWND *Created);
BOOL     W32IsDialogMessage(PW32_WND Dlg, LPMSG m);
LRESULT  W32DefDlgProc(PW32_WND w, UINT Msg, WPARAM wp, LPARAM lp, BOOLEAN Unicode);
int      W32MessageBox(HWND Owner, LPCWSTR Text, LPCWSTR Caption, UINT Type);
HICON    W32LoadIcon(HINSTANCE Inst, LPCWSTR Name, int cx, int cy, BOOLEAN Cursor);
HBITMAP  W32LoadBitmap(HINSTANCE Inst, LPCWSTR Name);
VOID     W32DrawIcon(HDC hdc, int x, int y, HICON Icon, int cx, int cy);
PAPXIMAGE W32IconImage(HICON Icon, int Size);      /* for the taskbar and the title bar */
int      W32LoadString(HINSTANCE Inst, UINT Id, PWCHAR Out, int Max, LPCWSTR *Direct);
int      W32GetSystemMetrics(int Index);
UINT     W32VkFromScan(USHORT Scan, BOOLEAN E0, BOOLEAN NumLock);
WCHAR    W32CharFromKey(PKEY_EVENT k);
extern BYTE W32KeyState[256];
VOID     W32SetCapture(PW32_WND w);
PW32_WND W32GetCaptureWnd(VOID);
LRESULT  W32DispatchInput(PW32_THREAD t, LPMSG m);
VOID     W32SetCursorShape(HCURSOR c);
VOID     W32DrawFrameEdge(HDC hdc, RECT r, UINT Edge, UINT Flags);
int      W32DrawTextW(HDC hdc, LPCWSTR s, int n, LPRECT r, UINT Format, PVOID Params);
VOID     W32SendNotify(PW32_WND Ctl, UINT Code);        /* WM_COMMAND to the parent */
PW32_WND W32DlgItem(PW32_WND Dlg, int Id);
HFONT    W32WndFont(PW32_WND w);
VOID     W32ScrollBarPaint(PW32_WND w, HDC hdc);
BOOLEAN  W32ScrollBarMouse(PW32_WND w, UINT Msg, POINT p);   /* p: window coordinates */
VOID     W32ScrollBarRect(PW32_WND w, int Bar, RECT *Out);
VOID     W32NcPaint(PW32_WND w);
VOID     W32TopFromShell(PW32_WND w);                       /* the shell moved or resized it */
VOID     W32SetTopIcon(PW32_WND w, HICON Icon);
BOOL     W32SetPos(PW32_WND w, HWND After, int x, int y, int cx, int cy, UINT Flags);
PW32_WND W32ThreadTop(PW32_THREAD t, ULONG Index);         /* the thread's top-level windows, one by one */
VOID     W32AsyncKey(UINT vk, BOOLEAN Down);
PW32_THREAD W32FindThreadById(DWORD Tid);
BOOLEAN  W32IsDesktopThread(VOID);
VOID     W32ConsoleInitialize(VOID);
BOOLEAN  W32ConsoleWrite(PW32_PROCESS P, LPCWSTR s, ULONG n);
BOOLEAN  W32ConsoleRead(PW32_PROCESS P, PWCHAR Out, ULONG Max, PULONG Got, BOOLEAN Line);
VOID     W32ConsoleOpen(PW32_PROCESS P);
VOID     W32ConsoleClose(PW32_PROCESS P);
extern ULONG W32Clicks;

/* window messages */
#define WM_NULL             0x0000
#define WM_CREATE           0x0001
#define WM_DESTROY          0x0002
#define WM_MOVE             0x0003
#define WM_SIZE             0x0005
#define WM_ACTIVATE         0x0006
#define WM_SETFOCUS         0x0007
#define WM_KILLFOCUS        0x0008
#define WM_ENABLE           0x000A
#define WM_SETREDRAW        0x000B
#define WM_SETTEXT          0x000C
#define WM_GETTEXT          0x000D
#define WM_GETTEXTLENGTH    0x000E
#define WM_PAINT            0x000F
#define WM_CLOSE            0x0010
#define WM_QUERYENDSESSION  0x0011
#define WM_QUIT             0x0012
#define WM_ERASEBKGND       0x0014
#define WM_SYSCOLORCHANGE   0x0015
#define WM_ENDSESSION       0x0016
#define WM_SHOWWINDOW       0x0018
#define WM_SETTINGCHANGE    0x001A
#define WM_ACTIVATEAPP      0x001C
#define WM_CANCELMODE       0x001F
#define WM_SETCURSOR        0x0020
#define WM_MOUSEACTIVATE    0x0021
#define WM_CHILDACTIVATE    0x0022
#define WM_GETMINMAXINFO    0x0024
#define WM_ICONERASEBKGND   0x0027
#define WM_NEXTDLGCTL       0x0028
#define WM_DRAWITEM         0x002B
#define WM_MEASUREITEM      0x002C
#define WM_DELETEITEM       0x002D
#define WM_VKEYTOITEM       0x002E
#define WM_CHARTOITEM       0x002F
#define WM_SETFONT          0x0030
#define WM_GETFONT          0x0031
#define WM_QUERYDRAGICON    0x0037
#define WM_COMPAREITEM      0x0039
#define WM_WINDOWPOSCHANGING 0x0046
#define WM_WINDOWPOSCHANGED 0x0047
#define WM_NOTIFY           0x004E
#define WM_HELP             0x0053
#define WM_NOTIFYFORMAT     0x0055
#define WM_CONTEXTMENU      0x007B
#define WM_STYLECHANGING    0x007C
#define WM_STYLECHANGED     0x007D
#define WM_GETICON          0x007F
#define WM_SETICON          0x0080
#define WM_NCCREATE         0x0081
#define WM_NCDESTROY        0x0082
#define WM_NCCALCSIZE       0x0083
#define WM_NCHITTEST        0x0084
#define WM_NCPAINT          0x0085
#define WM_NCACTIVATE       0x0086
#define WM_GETDLGCODE       0x0087
#define WM_NCMOUSEMOVE      0x00A0
#define WM_NCLBUTTONDOWN    0x00A1
#define WM_NCLBUTTONUP      0x00A2
#define WM_NCLBUTTONDBLCLK  0x00A3
#define WM_NCRBUTTONDOWN    0x00A4
#define WM_NCRBUTTONUP      0x00A5
#define WM_KEYFIRST         0x0100
#define WM_KEYDOWN          0x0100
#define WM_KEYUP            0x0101
#define WM_CHAR             0x0102
#define WM_DEADCHAR         0x0103
#define WM_SYSKEYDOWN       0x0104
#define WM_SYSKEYUP         0x0105
#define WM_SYSCHAR          0x0106
#define WM_KEYLAST          0x0109
#define WM_INITDIALOG       0x0110
#define WM_COMMAND          0x0111
#define WM_SYSCOMMAND       0x0112
#define WM_TIMER            0x0113
#define WM_HSCROLL          0x0114
#define WM_VSCROLL          0x0115
#define WM_INITMENU         0x0116
#define WM_INITMENUPOPUP    0x0117
#define WM_MENUSELECT       0x011F
#define WM_MENUCHAR         0x0120
#define WM_ENTERIDLE        0x0121
#define WM_UNINITMENUPOPUP  0x0125
#define WM_CHANGEUISTATE    0x0127
#define WM_UPDATEUISTATE    0x0128
#define WM_QUERYUISTATE     0x0129
#define WM_CTLCOLORMSGBOX   0x0132
#define WM_CTLCOLOREDIT     0x0133
#define WM_CTLCOLORLISTBOX  0x0134
#define WM_CTLCOLORBTN      0x0135
#define WM_CTLCOLORDLG      0x0136
#define WM_CTLCOLORSCROLLBAR 0x0137
#define WM_CTLCOLORSTATIC   0x0138
#define WM_MOUSEFIRST       0x0200
#define WM_MOUSEMOVE        0x0200
#define WM_LBUTTONDOWN      0x0201
#define WM_LBUTTONUP        0x0202
#define WM_LBUTTONDBLCLK    0x0203
#define WM_RBUTTONDOWN      0x0204
#define WM_RBUTTONUP        0x0205
#define WM_RBUTTONDBLCLK    0x0206
#define WM_MBUTTONDOWN      0x0207
#define WM_MBUTTONUP        0x0208
#define WM_MBUTTONDBLCLK    0x0209
#define WM_MOUSEWHEEL       0x020A
#define WM_MOUSELAST        0x020A
#define WM_PARENTNOTIFY     0x0210
#define WM_ENTERMENULOOP    0x0211
#define WM_EXITMENULOOP     0x0212
#define WM_SIZING           0x0214
#define WM_CAPTURECHANGED   0x0215
#define WM_MOVING           0x0216
#define WM_MDICREATE        0x0220
#define WM_ENTERSIZEMOVE    0x0231
#define WM_EXITSIZEMOVE     0x0232
#define WM_DROPFILES        0x0233
#define WM_IME_SETCONTEXT   0x0281
#define WM_IME_NOTIFY       0x0282
#define WM_MOUSEHOVER       0x02A1
#define WM_MOUSELEAVE       0x02A3
#define WM_CUT              0x0300
#define WM_COPY             0x0301
#define WM_PASTE            0x0302
#define WM_CLEAR            0x0303
#define WM_UNDO             0x0304
#define WM_PALETTEISCHANGING 0x0310
#define WM_PALETTECHANGED   0x0311
#define WM_QUERYNEWPALETTE  0x030F
#define WM_HOTKEY           0x0312
#define WM_PRINT            0x0317
#define WM_PRINTCLIENT      0x0318
#define WM_THEMECHANGED     0x031A
#define WM_USER             0x0400
#define WM_APP              0x8000
/* ApexOS-internal (never reach a program's procedure) */
#define WM_W32_MENUCOMMAND  0x7F01           /* a menu item was picked (wParam = id) */
#define WM_W32_SHELLCLOSE   0x7F02
#define WM_W32_WAKE         0x7F03
#define WM_W32_MENUBAR      0x7F04           /* open menu bar item wParam */
#define WM_W32_SHELLSIZED   0x7F05
#define WM_W32_SHELLKEY     0x7F06
#define WM_W32_ACTIVATE     0x7F07
#define WM_W32_MOUSE        0x7F08           /* raw mouse input: wParam 0 move, 0x10<<b down, 0x100<<b up, 0x400 wheel */

/* window styles */
#define WS_OVERLAPPED       0x00000000L
#define WS_POPUP            0x80000000L
#define WS_CHILD            0x40000000L
#define WS_MINIMIZE         0x20000000L
#define WS_VISIBLE          0x10000000L
#define WS_DISABLED         0x08000000L
#define WS_CLIPSIBLINGS     0x04000000L
#define WS_CLIPCHILDREN     0x02000000L
#define WS_MAXIMIZE         0x01000000L
#define WS_CAPTION          0x00C00000L
#define WS_BORDER           0x00800000L
#define WS_DLGFRAME         0x00400000L
#define WS_VSCROLL          0x00200000L
#define WS_HSCROLL          0x00100000L
#define WS_SYSMENU          0x00080000L
#define WS_THICKFRAME       0x00040000L
#define WS_GROUP            0x00020000L
#define WS_TABSTOP          0x00010000L
#define WS_MINIMIZEBOX      0x00020000L
#define WS_MAXIMIZEBOX      0x00010000L
#define WS_OVERLAPPEDWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_POPUPWINDOW      (WS_POPUP | WS_BORDER | WS_SYSMENU)
#define WS_EX_DLGMODALFRAME 0x00000001L
#define WS_EX_NOPARENTNOTIFY 0x00000004L
#define WS_EX_TOPMOST       0x00000008L
#define WS_EX_ACCEPTFILES   0x00000010L
#define WS_EX_TRANSPARENT   0x00000020L
#define WS_EX_TOOLWINDOW    0x00000080L
#define WS_EX_WINDOWEDGE    0x00000100L
#define WS_EX_CLIENTEDGE    0x00000200L
#define WS_EX_CONTEXTHELP   0x00000400L
#define WS_EX_STATICEDGE    0x00020000L
#define WS_EX_APPWINDOW     0x00040000L
#define WS_EX_CONTROLPARENT 0x00010000L
#define CW_USEDEFAULT       ((int)0x80000000)

#define CS_VREDRAW          0x0001
#define CS_HREDRAW          0x0002
#define CS_DBLCLKS          0x0008
#define CS_OWNDC            0x0020
#define CS_CLASSDC          0x0040
#define CS_PARENTDC         0x0080
#define CS_NOCLOSE          0x0200
#define CS_SAVEBITS         0x0800
#define CS_GLOBALCLASS      0x4000

#define GWL_WNDPROC         (-4)
#define GWL_HINSTANCE       (-6)
#define GWL_HWNDPARENT      (-8)
#define GWL_STYLE           (-16)
#define GWL_EXSTYLE         (-20)
#define GWL_USERDATA        (-21)
#define GWL_ID              (-12)
#define DWL_MSGRESULT       0
#define DWL_DLGPROC         4
#define DWL_USER            8
#define GCL_MENUNAME        (-8)
#define GCL_HBRBACKGROUND   (-10)
#define GCL_HCURSOR         (-12)
#define GCL_HICON           (-14)
#define GCL_HMODULE         (-16)
#define GCL_CBWNDEXTRA      (-18)
#define GCL_CBCLSEXTRA      (-20)
#define GCL_WNDPROC         (-24)
#define GCL_STYLE           (-26)
#define GCW_ATOM            (-32)
#define GCL_HICONSM         (-34)

#define SW_HIDE             0
#define SW_SHOWNORMAL       1
#define SW_SHOWMINIMIZED    2
#define SW_SHOWMAXIMIZED    3
#define SW_MAXIMIZE         3
#define SW_SHOWNOACTIVATE   4
#define SW_SHOW             5
#define SW_MINIMIZE         6
#define SW_SHOWMINNOACTIVE  7
#define SW_SHOWNA           8
#define SW_RESTORE          9
#define SW_SHOWDEFAULT      10

#define SWP_NOSIZE          0x0001
#define SWP_NOMOVE          0x0002
#define SWP_NOZORDER        0x0004
#define SWP_NOREDRAW        0x0008
#define SWP_NOACTIVATE      0x0010
#define SWP_FRAMECHANGED    0x0020
#define SWP_SHOWWINDOW      0x0040
#define SWP_HIDEWINDOW      0x0080

#define GW_HWNDFIRST        0
#define GW_HWNDLAST         1
#define GW_HWNDNEXT         2
#define GW_HWNDPREV         3
#define GW_OWNER            4
#define GW_CHILD            5

#define MK_LBUTTON          0x0001
#define MK_RBUTTON          0x0002
#define MK_SHIFT            0x0004
#define MK_CONTROL          0x0008
#define MK_MBUTTON          0x0010

#define HTERROR             (-2)
#define HTTRANSPARENT       (-1)
#define HTNOWHERE           0
#define HTCLIENT            1
#define HTCAPTION           2
#define HTSYSMENU           3
#define HTMENU              5
#define HTHSCROLL           6
#define HTVSCROLL           7

#define PM_NOREMOVE         0
#define PM_REMOVE           1
#define PM_NOYIELD          2

#define SC_SIZE             0xF000
#define SC_MOVE             0xF010
#define SC_MINIMIZE         0xF020
#define SC_MAXIMIZE         0xF030
#define SC_CLOSE            0xF060
#define SC_KEYMENU          0xF100
#define SC_RESTORE          0xF120

#define WA_INACTIVE         0
#define WA_ACTIVE           1
#define WA_CLICKACTIVE      2
#define MA_ACTIVATE         1
#define SIZE_RESTORED       0
#define SIZE_MINIMIZED      1
#define SIZE_MAXIMIZED      2

/* dialog codes */
#define DLGC_WANTARROWS     0x0001
#define DLGC_WANTTAB        0x0002
#define DLGC_WANTALLKEYS    0x0004
#define DLGC_WANTMESSAGE    0x0004
#define DLGC_HASSETSEL      0x0008
#define DLGC_DEFPUSHBUTTON  0x0010
#define DLGC_UNDEFPUSHBUTTON 0x0020
#define DLGC_RADIOBUTTON    0x0040
#define DLGC_WANTCHARS      0x0080
#define DLGC_STATIC         0x0100
#define DLGC_BUTTON         0x2000
#define DM_GETDEFID         (WM_USER + 0)
#define DM_SETDEFID         (WM_USER + 1)
#define DS_SETFONT          0x40
#define DS_MODALFRAME       0x80
#define DS_CENTER           0x0800
#define DS_CONTROL          0x0400
#define DS_ABSALIGN         0x01
#define DS_3DLOOK           0x0004
#define DS_SHELLFONT        (DS_SETFONT | 0x0008)
#define IDOK                1
#define IDCANCEL            2
#define IDABORT             3
#define IDRETRY             4
#define IDIGNORE            5
#define IDYES               6
#define IDNO                7
#define IDCLOSE             8
#define IDHELP              9

/* virtual keys */
#define VK_LBUTTON  0x01
#define VK_RBUTTON  0x02
#define VK_CANCEL   0x03
#define VK_MBUTTON  0x04
#define VK_BACK     0x08
#define VK_TAB      0x09
#define VK_CLEAR    0x0C
#define VK_RETURN   0x0D
#define VK_SHIFT    0x10
#define VK_CONTROL  0x11
#define VK_MENU     0x12
#define VK_PAUSE    0x13
#define VK_CAPITAL  0x14
#define VK_ESCAPE   0x1B
#define VK_SPACE    0x20
#define VK_PRIOR    0x21
#define VK_NEXT     0x22
#define VK_END      0x23
#define VK_HOME     0x24
#define VK_LEFT     0x25
#define VK_UP       0x26
#define VK_RIGHT    0x27
#define VK_DOWN     0x28
#define VK_SNAPSHOT 0x2C
#define VK_INSERT   0x2D
#define VK_DELETE   0x2E
#define VK_HELP     0x2F
#define VK_LWIN     0x5B
#define VK_RWIN     0x5C
#define VK_APPS     0x5D
#define VK_NUMPAD0  0x60
#define VK_MULTIPLY 0x6A
#define VK_ADD      0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL  0x6E
#define VK_DIVIDE   0x6F
#define VK_F1       0x70
#define VK_F12      0x7B
#define VK_NUMLOCK  0x90
#define VK_SCROLL   0x91
#define VK_LSHIFT   0xA0
#define VK_RSHIFT   0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU    0xA4
#define VK_RMENU    0xA5
#define VK_OEM_1    0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2    0xBF
#define VK_OEM_3    0xC0
#define VK_OEM_4    0xDB
#define VK_OEM_5    0xDC
#define VK_OEM_6    0xDD
#define VK_OEM_7    0xDE

/* menus */
#define MF_INSERT           0x0000
#define MF_CHANGE           0x0080
#define MF_APPEND           0x0100
#define MF_DELETE           0x0200
#define MF_REMOVE           0x1000
#define MF_BYCOMMAND        0x0000
#define MF_BYPOSITION       0x0400
#define MF_SEPARATOR        0x0800
#define MF_ENABLED          0x0000
#define MF_GRAYED           0x0001
#define MF_DISABLED         0x0002
#define MF_UNCHECKED        0x0000
#define MF_CHECKED          0x0008
#define MF_STRING           0x0000
#define MF_BITMAP           0x0004
#define MF_OWNERDRAW        0x0100
#define MF_POPUP            0x0010
#define MF_MENUBARBREAK     0x0020
#define MF_MENUBREAK        0x0040
#define MF_HILITE           0x0080
#define MF_DEFAULT          0x1000
#define MF_RIGHTJUSTIFY     0x4000
#define MF_END              0x0080
#define MFT_RADIOCHECK      0x0200
#define MIIM_STATE          0x0001
#define MIIM_ID             0x0002
#define MIIM_SUBMENU        0x0004
#define MIIM_CHECKMARKS     0x0008
#define MIIM_TYPE           0x0010
#define MIIM_DATA           0x0020
#define MIIM_STRING         0x0040
#define MIIM_BITMAP         0x0080
#define MIIM_FTYPE          0x0100
#define TPM_RETURNCMD       0x0100
#define TPM_NONOTIFY        0x0080

/* system colours */
#define COLOR_SCROLLBAR     0
#define COLOR_BACKGROUND    1
#define COLOR_ACTIVECAPTION 2
#define COLOR_INACTIVECAPTION 3
#define COLOR_MENU          4
#define COLOR_WINDOW        5
#define COLOR_WINDOWFRAME   6
#define COLOR_MENUTEXT      7
#define COLOR_WINDOWTEXT    8
#define COLOR_CAPTIONTEXT   9
#define COLOR_ACTIVEBORDER  10
#define COLOR_INACTIVEBORDER 11
#define COLOR_APPWORKSPACE  12
#define COLOR_HIGHLIGHT     13
#define COLOR_HIGHLIGHTTEXT 14
#define COLOR_BTNFACE       15
#define COLOR_BTNSHADOW     16
#define COLOR_GRAYTEXT      17
#define COLOR_BTNTEXT       18
#define COLOR_INACTIVECAPTIONTEXT 19
#define COLOR_BTNHIGHLIGHT  20
#define COLOR_3DDKSHADOW    21
#define COLOR_3DLIGHT       22
#define COLOR_INFOTEXT      23
#define COLOR_INFOBK        24
#define COLOR_HOTLIGHT      26
#define COLOR_GRADIENTACTIVECAPTION 27
#define COLOR_GRADIENTINACTIVECAPTION 28
#define COLOR_MENUHILIGHT   29
#define COLOR_MENUBAR       30

/* GDI */
#define BI_RGB          0
#define BI_RLE8         1
#define BI_RLE4         2
#define BI_BITFIELDS    3
#define DIB_RGB_COLORS  0
#define DIB_PAL_COLORS  1
#define SRCCOPY         0x00CC0020
#define SRCPAINT        0x00EE0086
#define SRCAND          0x008800C6
#define SRCINVERT       0x00660046
#define SRCERASE        0x00440328
#define NOTSRCCOPY      0x00330008
#define NOTSRCERASE     0x001100A6
#define MERGECOPY       0x00C000CA
#define MERGEPAINT      0x00BB0226
#define PATCOPY         0x00F00021
#define PATPAINT        0x00FB0A09
#define PATINVERT       0x005A0049
#define DSTINVERT       0x00550009
#define BLACKNESS       0x00000042
#define WHITENESS       0x00FF0062
#define TRANSPARENT     1
#define OPAQUE          2
#define R2_BLACK        1
#define R2_NOTMERGEPEN  2
#define R2_MASKNOTPEN   3
#define R2_NOTCOPYPEN   4
#define R2_MASKPENNOT   5
#define R2_NOT          6
#define R2_XORPEN       7
#define R2_NOTMASKPEN   8
#define R2_MASKPEN      9
#define R2_NOTXORPEN    10
#define R2_NOP          11
#define R2_MERGENOTPEN  12
#define R2_COPYPEN      13
#define R2_MERGEPENNOT  14
#define R2_MERGEPEN     15
#define R2_WHITE        16
#define PS_SOLID        0
#define PS_DASH         1
#define PS_DOT          2
#define PS_DASHDOT      3
#define PS_DASHDOTDOT   4
#define PS_NULL         5
#define PS_INSIDEFRAME  6
#define BS_SOLID        0
#define BS_NULL         1
#define BS_HOLLOW       1
#define BS_HATCHED      2
#define BS_PATTERN      3
#define BS_DIBPATTERN   5
#define BS_DIBPATTERNPT 6
#define WHITE_BRUSH     0
#define LTGRAY_BRUSH    1
#define GRAY_BRUSH      2
#define DKGRAY_BRUSH    3
#define BLACK_BRUSH     4
#define NULL_BRUSH      5
#define HOLLOW_BRUSH    5
#define WHITE_PEN       6
#define BLACK_PEN       7
#define NULL_PEN        8
#define OEM_FIXED_FONT  10
#define ANSI_FIXED_FONT 11
#define ANSI_VAR_FONT   12
#define SYSTEM_FONT     13
#define DEVICE_DEFAULT_FONT 14
#define DEFAULT_PALETTE 15
#define SYSTEM_FIXED_FONT 16
#define DEFAULT_GUI_FONT 17
#define DC_BRUSH        18
#define DC_PEN          19
#define STOCK_LAST      19
#define OBJ_PEN         1
#define OBJ_BRUSH       2
#define OBJ_DC          3
#define OBJ_PAL         5
#define OBJ_FONT        6
#define OBJ_BITMAP      7
#define OBJ_REGION      8
#define OBJ_MEMDC       10
#define OBJ_EXTPEN      11
#define TA_LEFT         0
#define TA_RIGHT        2
#define TA_CENTER       6
#define TA_TOP          0
#define TA_BOTTOM       8
#define TA_BASELINE     24
#define TA_UPDATECP     1
#define ETO_OPAQUE      0x0002
#define ETO_CLIPPED     0x0004
#define ETO_GLYPH_INDEX 0x0010
#define RGN_AND         1
#define RGN_OR          2
#define RGN_XOR         3
#define RGN_DIFF        4
#define RGN_COPY        5
#define NULLREGION      1
#define SIMPLEREGION    2
#define COMPLEXREGION   3
#define RGN_ERROR       0
#define MM_TEXT         1
#define MM_ANISOTROPIC  8
#define MM_ISOTROPIC    7
#define ALTERNATE       1
#define WINDING         2
#define FW_NORMAL       400
#define FW_BOLD         700
#define HORZRES         8
#define VERTRES         10
#define BITSPIXEL       12
#define PLANES          14
#define NUMCOLORS       24
#define LOGPIXELSX      88
#define LOGPIXELSY      90
#define RASTERCAPS      38
#define SIZEPALETTE     104
#define NUMRESERVED     106
#define TECHNOLOGY      2
#define HORZSIZE        4
#define VERTSIZE        6
#define CLR_INVALID     0xFFFFFFFF

/* DrawText */
#define DT_TOP          0x0000
#define DT_LEFT         0x0000
#define DT_CENTER       0x0001
#define DT_RIGHT        0x0002
#define DT_VCENTER      0x0004
#define DT_BOTTOM       0x0008
#define DT_WORDBREAK    0x0010
#define DT_SINGLELINE   0x0020
#define DT_EXPANDTABS   0x0040
#define DT_TABSTOP      0x0080
#define DT_NOCLIP       0x0100
#define DT_EXTERNALLEADING 0x0200
#define DT_CALCRECT     0x0400
#define DT_NOPREFIX     0x0800
#define DT_INTERNAL     0x1000
#define DT_EDITCONTROL  0x2000
#define DT_PATH_ELLIPSIS 0x4000
#define DT_END_ELLIPSIS 0x8000
#define DT_HIDEPREFIX   0x00100000
#define DT_WORD_ELLIPSIS 0x00040000

/* DrawEdge */
#define BDR_RAISEDOUTER 0x0001
#define BDR_SUNKENOUTER 0x0002
#define BDR_RAISEDINNER 0x0004
#define BDR_SUNKENINNER 0x0008
#define EDGE_RAISED     (BDR_RAISEDOUTER | BDR_RAISEDINNER)
#define EDGE_SUNKEN     (BDR_SUNKENOUTER | BDR_SUNKENINNER)
#define EDGE_ETCHED     (BDR_SUNKENOUTER | BDR_RAISEDINNER)
#define EDGE_BUMP       (BDR_RAISEDOUTER | BDR_SUNKENINNER)
#define BF_LEFT         0x0001
#define BF_TOP          0x0002
#define BF_RIGHT        0x0004
#define BF_BOTTOM       0x0008
#define BF_RECT         0x000F
#define BF_MIDDLE       0x0800
#define BF_SOFT         0x1000
#define BF_ADJUST       0x2000
#define BF_FLAT         0x4000
#define BF_MONO         0x8000

/* message boxes */
#define MB_OK               0x0000
#define MB_OKCANCEL         0x0001
#define MB_ABORTRETRYIGNORE 0x0002
#define MB_YESNOCANCEL      0x0003
#define MB_YESNO            0x0004
#define MB_RETRYCANCEL      0x0005
#define MB_CANCELTRYCONTINUE 0x0006
#define MB_ICONHAND         0x0010
#define MB_ICONQUESTION     0x0020
#define MB_ICONEXCLAMATION  0x0030
#define MB_ICONASTERISK     0x0040
#define MB_DEFBUTTON2       0x0100
#define MB_DEFBUTTON3       0x0200
#define MB_TYPEMASK         0x000F
#define MB_ICONMASK         0x00F0
#define MB_DEFMASK          0x0F00

/* ------------------------------------------------------------ CRT and the rest */
VOID     CrtProcessExit(PW32_PROCESS P);
int      W32FormatV(PWCHAR OutW, PCHAR OutA, ULONG Max, BOOLEAN WideFmt, const VOID *Fmt, va_list ap, BOOLEAN WinApi);
int      W32FormatToSink(VOID (*Sink)(PVOID Ctx, WCHAR c), PVOID Ctx, BOOLEAN WideFmt, const VOID *Fmt, va_list ap);
int WINAPIV W32Swprintf(PWCHAR Out, ULONG Max, LPCWSTR Fmt, ...);     /* %s wide, %S narrow */
int WINAPIV W32Sprintf(PCHAR Out, ULONG Max, LPCSTR Fmt, ...);        /* %s narrow, %S wide */
double   W32StrToD(const VOID *s, BOOLEAN Wide, ULONG *Used);
int      W32ScanV(const VOID *Input, BOOLEAN WideInput, BOOLEAN WideFmt, const VOID *Fmt, va_list ap);
int      W32ScanFromSource(WCHAR (*Get)(PVOID), VOID (*Unget)(PVOID, WCHAR), PVOID Ctx, BOOLEAN WideFmt, const VOID *Fmt, va_list ap);
LONG     W32RegQueryDword(PCWSTR Key, PCWSTR Value, LONG Default);
VOID     W32RegistryFlush(VOID);
VOID     W32RegistryTick(VOID);
VOID     W32RegisterCommonControls(VOID);
VOID     W32TrayWindowGone(HWND h);
PAPXIMAGE W32IconImage(HICON Icon, int Size);
BOOLEAN  W32RegReadString(HKEY Root, LPCWSTR Sub, LPCWSTR Name, PWCHAR Out, ULONG Chars);
VOID     W32WaveStop(ULONG Pid);
VOID     W32PlayWaveFile(PCWSTR Path, BOOLEAN Async, BOOLEAN Loop);
VOID     W32PlayWaveData(PVOID Data, ULONG Size, BOOLEAN Async, BOOLEAN Loop, BOOLEAN Copy);
BOOLEAN  W32ShowFileDialog(HWND Owner, BOOLEAN Save, PWCHAR Path, ULONG Chars, LPCWSTR Title, LPCWSTR InitialDir,
                           LPCWSTR DefExt, LPCWSTR Filter);
extern BOOLEAN W32Ready;

/* debugging: W32TRACE in the boot options logs every Windows API call it can */
extern BOOLEAN W32Trace;
#define W32_DESKTOP_HWND ((HWND)(ULONG_PTR)0x80000010u)   /* no real window handle has a generation of 0x8000 */
#define W32LOG(...) do { if (W32Trace) DbgPrint(__VA_ARGS__); } while (0)

/* Apex Security's real-time protection: TRUE = don't run it (Threat says why) */
extern BOOLEAN (*W32ScanHook)(PCWSTR Path, const UCHAR *Data, ULONG Size, PCHAR Threat, ULONG ThreatSize);

#endif
