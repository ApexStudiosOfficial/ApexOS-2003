/*
 * u32res.c - user32: resources (strings, bitmaps, icons, cursors, images), the clipboard,
 * system metrics, colours and parameters, and the drawing helpers built on GDI: DrawText,
 * DrawEdge, DrawFrameControl, DrawFocusRect, DrawIcon, DrawState, TabbedTextOut.
 */
#include "w32.h"

BOOL WINAPI gdi32_SetPixelV(HDC h, int x, int y, COLORREF c);
COLORREF WINAPI gdi32_GetTextColor(HDC h);
static WCHAR CharAtoW(UCHAR c) { CHAR a = (CHAR)c; WCHAR w = c; W32AtoW(&w, 1, &a, 1); return w; }
static UCHAR CharWtoA(WCHAR c) { CHAR a = '?'; W32WtoA(&a, 1, &c, 1); return (UCHAR)a; }

/* UTF-8 to UTF-16 */
static ULONG Utf8To16(PWCHAR Out, ULONG Max, PCSTR In, ULONG Len)
{
    ULONG k = 0;
    for (ULONG i = 0; i < Len && k + 2 < Max;) {
        UCHAR c = (UCHAR)In[i];
        ULONG cp, n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < Len) { cp = ((c & 0x1F) << 6) | (In[i + 1] & 0x3F); n = 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < Len) { cp = ((c & 0x0F) << 12) | ((In[i + 1] & 0x3F) << 6) | (In[i + 2] & 0x3F); n = 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < Len) { cp = ((c & 0x07) << 18) | ((In[i + 1] & 0x3F) << 12) | ((In[i + 2] & 0x3F) << 6) | (In[i + 3] & 0x3F); n = 4; }
        else { cp = '?'; n = 1; }
        if (cp >= 0x10000) { cp -= 0x10000; Out[k++] = (WCHAR)(0xD800 + (cp >> 10)); Out[k++] = (WCHAR)(0xDC00 + (cp & 0x3FF)); }
        else Out[k++] = (WCHAR)cp;
        i += n;
    }
    Out[k] = 0;
    return k;
}

/* ------------------------------------------------------------ system colours */
static COLORREF SysColors[31] = {
    0xC8C8C8, 0x984E00, 0xE35400, 0xDF967A, 0xFFFFFF, 0xFFFFFF, 0x000000, 0x000000, 0x000000, 0xFFFFFF,
    0xC8D0D4, 0xC8D0D4, 0x808080, 0xC56A31, 0xFFFFFF, 0xD8E9EC, 0x99A8AC, 0x99A8AC, 0x000000, 0xF8E4D8,
    0xFFFFFF, 0x646F71, 0xE2EFF1, 0x000000, 0xE1FFFF, 0xB5B5B5, 0xCC6600, 0xFF953D, 0xEBB99D, 0xC56A31,
    0xD8E9EC };
static HBRUSH SysBrushes[31];

COLORREF W32SysColor(int i) { return i >= 0 && i < 31 ? SysColors[i] : 0; }
DWORD WINAPI user32_GetSysColor(int i) { return W32SysColor(i); }
HBRUSH WINAPI user32_GetSysColorBrush(int i)
{
    if (i < 0 || i >= 31) return NULL;
    if (!SysBrushes[i]) {
        SysBrushes[i] = gdi32_CreateSolidBrush(SysColors[i]);
        PGDI_OBJ o = GdiObj(SysBrushes[i]);
        if (o) { o->Stock = TRUE; o->Pid = 0; }
    }
    return SysBrushes[i];
}
BOOL WINAPI user32_SetSysColors(int n, const INT *idx, const COLORREF *c)
{
    for (int k = 0; k < n; k++) if (idx[k] >= 0 && idx[k] < 31) {
        SysColors[idx[k]] = c[k];
        PGDI_OBJ o = SysBrushes[idx[k]] ? GdiObj(SysBrushes[idx[k]]) : NULL;
        if (o) o->Brush.Color = c[k];
    }
    return TRUE;
}

/* ------------------------------------------------------------ system metrics */
int W32GetSystemMetrics(int i)
{
    LONG W = Apxw.Width, H = Apxw.Height, work = H - TASKBAR_H;
    PW32_PROCESS P = W32CurrentProcess();
    if (P && (P->CompatFlags & 0x04)) { W = MIN(W, 640L); H = MIN(H, 480L); work = H - TASKBAR_H; }   /* Compatibility: 640 x 480 */
    switch (i) {
    case 0: return W;                       /* SM_CXSCREEN */
    case 1: return H;
    case 2: case 3: case 20: case 21: return 17;   /* scroll bars */
    case 4: return TITLE_H - FRAME;         /* SM_CYCAPTION */
    case 5: case 6: return 1;               /* SM_CXBORDER */
    case 7: case 8: return FRAME;           /* SM_CXDLGFRAME */
    case 9: case 10: return 17;             /* SM_CYVTHUMB, SM_CXHTHUMB */
    case 11: case 12: return 32;            /* SM_CXICON */
    case 13: case 14: return 32;            /* SM_CXCURSOR */
    case 15: return 20;                     /* SM_CYMENU */
    case 16: return W;                      /* SM_CXFULLSCREEN */
    case 17: return work - (TITLE_H - FRAME);
    case 19: return 1;                      /* SM_MOUSEPRESENT */
    case 28: return 112;                    /* SM_CXMIN */
    case 29: return TITLE_H + FRAME;
    case 30: case 31: return 25;            /* SM_CXSIZE */
    case 32: case 33: return FRAME;         /* SM_CXFRAME */
    case 34: return 120;                    /* SM_CXMINTRACK */
    case 35: return TITLE_H + FRAME + 20;
    case 36: case 37: return 4;             /* SM_CXDOUBLECLK */
    case 38: case 39: return 75;            /* SM_CXICONSPACING */
    case 43: return 3;                      /* SM_CMOUSEBUTTONS */
    case 45: case 46: return 2;             /* SM_CXEDGE */
    case 47: case 48: return 160;
    case 49: case 50: return 16;            /* SM_CXSMICON */
    case 51: return 18;                     /* SM_CYSMCAPTION */
    case 52: case 53: return 17;
    case 54: case 55: return 19;            /* SM_CXMENUSIZE */
    case 56: return 8;                      /* SM_ARRANGE */
    case 57: return 160;
    case 58: return 24;
    case 59: return W + 2 * FRAME;          /* SM_CXMAXTRACK */
    case 60: return H + TITLE_H + FRAME;
    case 61: return W + 2 * FRAME;          /* SM_CXMAXIMIZED */
    case 62: return work + TITLE_H + FRAME;
    case 63: return 1;                      /* SM_NETWORK */
    case 68: case 69: return 4;             /* SM_CXDRAG */
    case 71: case 72: return 13;            /* SM_CXMENUCHECK */
    case 75: return 1;                      /* SM_MOUSEWHEELPRESENT */
    case 76: case 77: return 0;
    case 78: return W;
    case 79: return H;
    case 80: return 1;                      /* SM_CMONITORS */
    case 81: return 1;
    case 83: case 84: return 1;
    case 86: return 0;
    case 87: return 0;
    }
    return 0;
}
int WINAPI user32_GetSystemMetrics(int i) { return W32GetSystemMetrics(i); }

typedef struct {
    UINT cbSize; int iBorderWidth, iScrollWidth, iScrollHeight, iCaptionWidth, iCaptionHeight; LOGFONTW lfCaptionFont;
    int iSmCaptionWidth, iSmCaptionHeight; LOGFONTW lfSmCaptionFont; int iMenuWidth, iMenuHeight;
    LOGFONTW lfMenuFont, lfStatusFont, lfMessageFont;
} NONCLIENTMETRICSW;
typedef struct {
    UINT cbSize; int iBorderWidth, iScrollWidth, iScrollHeight, iCaptionWidth, iCaptionHeight; LOGFONTA lfCaptionFont;
    int iSmCaptionWidth, iSmCaptionHeight; LOGFONTA lfSmCaptionFont; int iMenuWidth, iMenuHeight;
    LOGFONTA lfMenuFont, lfStatusFont, lfMessageFont;
} NONCLIENTMETRICSA;

static VOID UiFont(LOGFONTW *lf, BOOLEAN Bold)
{
    memset(lf, 0, sizeof(*lf));
    lf->lfHeight = -11;
    lf->lfWeight = Bold ? FW_BOLD : FW_NORMAL;
    lf->lfCharSet = 0;
    lf->lfQuality = 5;
    wcscpy(lf->lfFaceName, L"Tahoma");
}
static VOID LfWtoA(const LOGFONTW *w, LOGFONTA *a)
{
    memcpy(a, w, FIELD_OFFSET(LOGFONTA, lfFaceName));
    W32WtoA(a->lfFaceName, LF_FACESIZE, w->lfFaceName, -1);
}

static BOOL SpiI(UINT Action, UINT Param, PVOID p, BOOLEAN Unicode)
{
    switch (Action) {
    case 0x0030: /* SPI_GETWORKAREA */
        if (p) *(RECT *)p = (RECT){ 0, 0, Apxw.Width, Apxw.Height - TASKBAR_H };
        return TRUE;
    case 0x0029: { /* SPI_GETNONCLIENTMETRICS */
        if (!p) return FALSE;
        NONCLIENTMETRICSW m;
        memset(&m, 0, sizeof(m));
        m.cbSize = sizeof(m);
        m.iBorderWidth = 1; m.iScrollWidth = m.iScrollHeight = 17; m.iCaptionWidth = 25; m.iCaptionHeight = TITLE_H - FRAME;
        m.iSmCaptionWidth = 17; m.iSmCaptionHeight = 17; m.iMenuWidth = 19; m.iMenuHeight = 19;
        UiFont(&m.lfCaptionFont, TRUE); UiFont(&m.lfSmCaptionFont, TRUE); UiFont(&m.lfMenuFont, FALSE);
        UiFont(&m.lfStatusFont, FALSE); UiFont(&m.lfMessageFont, FALSE);
        if (Unicode) { UINT sz = *(UINT *)p; memcpy(p, &m, MIN(sz ? sz : sizeof(m), (UINT)sizeof(m))); }
        else {
            NONCLIENTMETRICSA a;
            memset(&a, 0, sizeof(a));
            UINT sz = *(UINT *)p;
            a.cbSize = sz ? sz : sizeof(a);
            a.iBorderWidth = m.iBorderWidth; a.iScrollWidth = m.iScrollWidth; a.iScrollHeight = m.iScrollHeight;
            a.iCaptionWidth = m.iCaptionWidth; a.iCaptionHeight = m.iCaptionHeight; a.iSmCaptionWidth = m.iSmCaptionWidth;
            a.iSmCaptionHeight = m.iSmCaptionHeight; a.iMenuWidth = m.iMenuWidth; a.iMenuHeight = m.iMenuHeight;
            LfWtoA(&m.lfCaptionFont, &a.lfCaptionFont); LfWtoA(&m.lfSmCaptionFont, &a.lfSmCaptionFont); LfWtoA(&m.lfMenuFont, &a.lfMenuFont);
            LfWtoA(&m.lfStatusFont, &a.lfStatusFont); LfWtoA(&m.lfMessageFont, &a.lfMessageFont);
            memcpy(p, &a, MIN(a.cbSize, (UINT)sizeof(a)));
        }
        return TRUE;
    }
    case 0x001F: /* SPI_GETICONTITLELOGFONT */
        if (!p) return FALSE;
        if (Unicode) UiFont((LOGFONTW *)p, FALSE);
        else { LOGFONTW w; UiFont(&w, FALSE); LfWtoA(&w, (LOGFONTA *)p); }
        return TRUE;
    case 0x0068: if (p) *(UINT *)p = 3; return TRUE;          /* SPI_GETWHEELSCROLLLINES */
    case 0x006C: if (p) *(UINT *)p = 3; return TRUE;          /* SPI_GETWHEELSCROLLCHARS */
    case 0x0016: if (p) *(UINT *)p = 1; return TRUE;          /* SPI_GETKEYBOARDDELAY */
    case 0x000A: if (p) *(UINT *)p = 31; return TRUE;         /* SPI_GETKEYBOARDSPEED */
    case 0x0001: if (p) *(BOOL *)p = TRUE; return TRUE;       /* SPI_GETBEEP */
    case 0x0010: if (p) *(BOOL *)p = FALSE; return TRUE;      /* SPI_GETSCREENSAVEACTIVE */
    case 0x004A: if (p) *(BOOL *)p = TRUE; return TRUE;       /* SPI_GETFONTSMOOTHING */
    case 0x200C: if (p) *(UINT *)p = 2; return TRUE;          /* SPI_GETFONTSMOOTHINGTYPE */
    case 0x0042: if (p) ((DWORD *)p)[1] = 0; return TRUE;     /* SPI_GETHIGHCONTRAST */
    case 0x001B: if (p) *(BOOL *)p = FALSE; return TRUE;      /* SPI_GETMENUDROPALIGNMENT */
    case 0x0026: if (p) *(BOOL *)p = TRUE; return TRUE;       /* SPI_GETDRAGFULLWINDOWS */
    case 0x1022: if (p) *(BOOL *)p = TRUE; return TRUE;       /* SPI_GETFLATMENU */
    case 0x1002: case 0x1004: case 0x1012: case 0x1018: case 0x100A: case 0x1006:   /* animations, gradient captions, hot tracking */
        if (p) *(BOOL *)p = TRUE;
        return TRUE;
    case 0x100C: if (p) *(BOOL *)p = FALSE; return TRUE;      /* SPI_GETKEYBOARDCUES */
    case 0x0048: if (p) ((DWORD *)p)[1] = 0; return TRUE;     /* SPI_GETANIMATION */
    case 0x0038: if (p) ((DWORD *)p)[1] = 0; return TRUE;     /* SPI_GETMINIMIZEDMETRICS */
    case 0x0003: if (p) { ((int *)p)[0] = 6; ((int *)p)[1] = 10; ((int *)p)[2] = 1; } return TRUE;   /* SPI_GETMOUSE */
    case 0x0070: if (p) *(int *)p = 10; return TRUE;          /* SPI_GETMOUSESPEED */
    case 0x000E: if (p) *(UINT *)p = 1; return TRUE;          /* SPI_GETSCREENSAVETIMEOUT (in seconds is fine) */
    case 0x2000: if (p) *(UINT *)p = 0; return TRUE;          /* SPI_GETFOREGROUNDLOCKTIMEOUT */
    case 0x0063: if (p) *(UINT *)p = 4; return TRUE;          /* SPI_GETDRAGHEIGHT etc. */
    }
    UNREFERENCED_PARAMETER(Param);
    /* setters and everything else: accepted */
    return TRUE;
}
BOOL WINAPI user32_SystemParametersInfoW(UINT a, UINT b, PVOID p, UINT w) { UNREFERENCED_PARAMETER(w); return SpiI(a, b, p, TRUE); }
BOOL WINAPI user32_SystemParametersInfoA(UINT a, UINT b, PVOID p, UINT w) { UNREFERENCED_PARAMETER(w); return SpiI(a, b, p, FALSE); }

/* ------------------------------------------------------------ monitors and display */
typedef struct { DWORD cbSize; RECT rcMonitor, rcWork; DWORD dwFlags; WCHAR szDevice[32]; } MONITORINFOEXW;
#define THE_MONITOR ((HANDLE)0x12340042)
HANDLE WINAPI user32_MonitorFromWindow(HWND h, DWORD f) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f); return THE_MONITOR; }
HANDLE WINAPI user32_MonitorFromPoint(POINT p, DWORD f) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(f); return THE_MONITOR; }
HANDLE WINAPI user32_MonitorFromRect(const RECT *r, DWORD f) { UNREFERENCED_PARAMETER(r); UNREFERENCED_PARAMETER(f); return THE_MONITOR; }
BOOL WINAPI user32_GetMonitorInfoW(HANDLE m, MONITORINFOEXW *mi)
{
    UNREFERENCED_PARAMETER(m);
    if (!mi) return FALSE;
    mi->rcMonitor = (RECT){ 0, 0, Apxw.Width, Apxw.Height };
    mi->rcWork = (RECT){ 0, 0, Apxw.Width, Apxw.Height - TASKBAR_H };
    mi->dwFlags = 1;                /* MONITORINFOF_PRIMARY */
    if (mi->cbSize >= sizeof(MONITORINFOEXW)) wcscpy(mi->szDevice, L"\\\\.\\DISPLAY1");
    return TRUE;
}
BOOL WINAPI user32_GetMonitorInfoA(HANDLE m, PVOID mi)
{
    MONITORINFOEXW w;
    w.cbSize = sizeof(w);
    user32_GetMonitorInfoW(m, &w);
    DWORD sz = *(DWORD *)mi;
    memcpy((PUCHAR)mi + 4, (PUCHAR)&w + 4, 36);
    if (sz >= 72) strcpy((PCHAR)mi + 40, "\\\\.\\DISPLAY1");
    return TRUE;
}
typedef BOOL (CALLBACK *MONITORENUMPROC)(HANDLE, HDC, LPRECT, LPARAM);
BOOL WINAPI user32_EnumDisplayMonitors(HDC dc, const RECT *clip, MONITORENUMPROC fn, LPARAM lp)
{
    UNREFERENCED_PARAMETER(clip);
    RECT r = { 0, 0, Apxw.Width, Apxw.Height };
    return fn ? fn(THE_MONITOR, dc, &r, lp) : FALSE;
}
/* DEVMODE: the parts programs read */
static VOID FillDevMode(PUCHAR dm, BOOLEAN Unicode)
{
    ULONG nameBytes = Unicode ? 64 : 32;
    PUCHAR p = dm + nameBytes;
    *(WORD *)(p + 0) = 0x0401;          /* dmSpecVersion */
    *(WORD *)(p + 4) = (WORD)(Unicode ? 220 : 156);   /* dmSize */
    *(DWORD *)(p + 8) = 0x001C0000 | 0x00400000;      /* fields: BITSPERPEL, PELSWIDTH, PELSHEIGHT, DISPLAYFREQUENCY */
    ULONG tail = Unicode ? 64 + 38 + 64 + 2 : 32 + 38 + 32 + 2;   /* to dmBitsPerPel */
    *(DWORD *)(dm + tail) = 32;
    *(DWORD *)(dm + tail + 4) = Apxw.Width;
    *(DWORD *)(dm + tail + 8) = Apxw.Height;
    *(DWORD *)(dm + tail + 16) = 60;
    if (Unicode) wcscpy((PWCHAR)dm, L"Apex99 Display"); else strcpy((PCHAR)dm, "Apex99 Display");
}
BOOL WINAPI user32_EnumDisplaySettingsW(LPCWSTR dev, DWORD mode, PVOID dm)
{
    UNREFERENCED_PARAMETER(dev);
    if (!dm || (mode != (DWORD)-1 && mode != (DWORD)-2 && mode > 0)) return FALSE;
    FillDevMode(dm, TRUE);
    return TRUE;
}
BOOL WINAPI user32_EnumDisplaySettingsA(LPCSTR dev, DWORD mode, PVOID dm)
{
    UNREFERENCED_PARAMETER(dev);
    if (!dm || (mode != (DWORD)-1 && mode != (DWORD)-2 && mode > 0)) return FALSE;
    FillDevMode(dm, FALSE);
    return TRUE;
}
BOOL WINAPI user32_EnumDisplaySettingsExW(LPCWSTR d, DWORD m, PVOID dm, DWORD f) { UNREFERENCED_PARAMETER(f); return user32_EnumDisplaySettingsW(d, m, dm); }
BOOL WINAPI user32_EnumDisplaySettingsExA(LPCSTR d, DWORD m, PVOID dm, DWORD f) { UNREFERENCED_PARAMETER(f); return user32_EnumDisplaySettingsA(d, m, dm); }
LONG WINAPI user32_ChangeDisplaySettingsW(PVOID dm, DWORD f) { UNREFERENCED_PARAMETER(dm); UNREFERENCED_PARAMETER(f); return 0; }
LONG WINAPI user32_ChangeDisplaySettingsA(PVOID dm, DWORD f) { UNREFERENCED_PARAMETER(dm); UNREFERENCED_PARAMETER(f); return 0; }
LONG WINAPI user32_ChangeDisplaySettingsExW(LPCWSTR n, PVOID dm, HWND h, DWORD f, PVOID l) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(dm); UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(l); return 0; }
LONG WINAPI user32_ChangeDisplaySettingsExA(LPCSTR n, PVOID dm, HWND h, DWORD f, PVOID l) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(dm); UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(l); return 0; }
BOOL WINAPI user32_EnumDisplayDevicesW(LPCWSTR d, DWORD i, PVOID dd, DWORD f)
{
    UNREFERENCED_PARAMETER(d); UNREFERENCED_PARAMETER(f);
    if (i || !dd) return FALSE;
    PUCHAR p = dd;
    memset(p + 4, 0, *(DWORD *)p - 4);
    wcscpy((PWCHAR)(p + 4), L"\\\\.\\DISPLAY1");
    wcscpy((PWCHAR)(p + 68), L"Apex99 Display Adapter");
    *(DWORD *)(p + 324) = 5;        /* ATTACHED_TO_DESKTOP | PRIMARY_DEVICE */
    return TRUE;
}
BOOL WINAPI user32_EnumDisplayDevicesA(LPCSTR d, DWORD i, PVOID dd, DWORD f)
{
    UNREFERENCED_PARAMETER(d); UNREFERENCED_PARAMETER(f);
    if (i || !dd) return FALSE;
    PUCHAR p = dd;
    memset(p + 4, 0, *(DWORD *)p - 4);
    strcpy((PCHAR)(p + 4), "\\\\.\\DISPLAY1");
    strcpy((PCHAR)(p + 36), "Apex99 Display Adapter");
    *(DWORD *)(p + 164) = 5;
    return TRUE;
}
BOOL WINAPI user32_SetProcessDPIAware(VOID) { return TRUE; }
BOOL WINAPI user32_IsProcessDPIAware(VOID) { return TRUE; }

/* ------------------------------------------------------------ strings */
int W32LoadString(HINSTANCE Inst, UINT Id, PWCHAR Out, int Max, LPCWSTR *Direct)
{
    PW32_MODULE m = W32ModuleFromHandle(Inst);
    ULONG size;
    const WCHAR *p = m ? W32ResourceFind(m, MAKEINTRESOURCEW((Id >> 4) + 1), MAKEINTRESOURCEW(6), 0, &size) : NULL;
    if (Out && Max > 0) Out[0] = 0;
    if (!p) return 0;
    for (UINT i = 0; i < (Id & 15); i++) p += 1 + *p;
    WORD len = *p++;
    if (Direct) { *Direct = p; return len; }
    if (!Out || Max <= 0) return 0;
    int n = MIN((int)len, Max - 1);
    memcpy(Out, p, n * sizeof(WCHAR));
    Out[n] = 0;
    return n;
}
int WINAPI user32_LoadStringW(HINSTANCE Inst, UINT Id, LPWSTR Out, int Max)
{
    if (Max == 0 && Out) { LPCWSTR d = NULL; int n = W32LoadString(Inst, Id, NULL, 0, &d); *(LPCWSTR *)Out = d; return n; }
    return W32LoadString(Inst, Id, Out, Max, NULL);
}
int WINAPI user32_LoadStringA(HINSTANCE Inst, UINT Id, LPSTR Out, int Max)
{
    if (!Out || Max <= 0) return 0;
    LPCWSTR d = NULL;
    int n = W32LoadString(Inst, Id, NULL, 0, &d);
    if (!d) { Out[0] = 0; return 0; }
    int k = W32WtoA(Out, Max, d, n);
    if (k >= Max) k = Max - 1;
    Out[k] = 0;
    return k;
}

/* ------------------------------------------------------------ icons and cursors */
#define ICON_MAGIC 0x4E4F4349        /* "ICON" */
typedef struct {
    ULONG Magic;
    BOOLEAN Cursor, Shared;
    LONG W, H, HotX, HotY;
    PULONG Argb;                    /* straight alpha */
    ULONG Pid;
} W32_ICON;

static W32_ICON *Ico(HICON h)
{
    if (!h || (ULONG_PTR)h < MM_USER_LIMIT || ((ULONG_PTR)h & 3)) return NULL;
    W32_ICON *i = (W32_ICON *)h;
    return i->Magic == ICON_MAGIC ? i : NULL;
}

static HICON NewIcon(LONG w, LONG h, BOOLEAN Cursor)
{
    if (w <= 0 || h <= 0 || w > 512 || h > 512) return NULL;
    W32_ICON *i = ExAllocatePoolZero(NonPagedPool, sizeof(W32_ICON) + w * h * 4, 'oI23');
    if (!i) return NULL;
    i->Magic = ICON_MAGIC;
    i->Cursor = Cursor;
    i->W = w;
    i->H = h;
    i->Argb = (PULONG)(i + 1);
    PW32_PROCESS P = W32CurrentProcess();
    i->Pid = P ? P->Pid : 0;
    return (HICON)i;
}

/* an icon or cursor resource: a DIB with the colour and the mask stacked, or a PNG */
static HICON IconFromData(const UCHAR *Data, ULONG Size, BOOLEAN Cursor, LONG cx, LONG cy)
{
    LONG hotX = 0, hotY = 0;
    if (Cursor && Size > 4) { hotX = *(const WORD *)Data; hotY = *(const WORD *)(Data + 2); Data += 4; Size -= 4; }
    if (Size >= 8 && !memcmp(Data, "\x89PNG", 4)) {
        ApxImageInfo img;
        if (!ShDecodePictureData((PVOID)Data, Size, &img)) return NULL;
        HICON h = NewIcon(img.Width, img.Height, Cursor);
        W32_ICON *i = Ico(h);
        if (i) memcpy(i->Argb, img.Pixels, img.Width * img.Height * 4);
        ShFreePicture(&img);
        if (i) { i->HotX = hotX; i->HotY = hotY; }
        return h;
    }
    const BITMAPINFOHEADER *bi = (const BITMAPINFOHEADER *)Data;
    if (Size < sizeof(BITMAPINFOHEADER) || bi->biSize < 40) return NULL;
    LONG w = bi->biWidth, h = ABS(bi->biHeight) / 2;
    WORD bpp = bi->biBitCount;
    ULONG ncol = bi->biClrUsed ? bi->biClrUsed : (bpp <= 8 ? 1u << bpp : 0);
    const RGBQUAD *pal = (const RGBQUAD *)(Data + bi->biSize);
    const UCHAR *xorBits = (const UCHAR *)(pal + ncol);
    LONG xs = ((w * bpp + 31) / 32) * 4, as = ((w + 31) / 32) * 4;
    const UCHAR *andBits = xorBits + xs * h;
    if ((ULONG)(andBits - Data) > Size) return NULL;
    BOOLEAN haveAnd = (ULONG)(andBits + as * h - Data) <= Size;
    HICON hi = NewIcon(w, h, Cursor);
    W32_ICON *ic = Ico(hi);
    if (!ic) return NULL;
    BOOLEAN anyAlpha = FALSE;
    for (LONG y = 0; y < h; y++) {
        const UCHAR *row = xorBits + (h - 1 - y) * xs;
        const UCHAR *mrow = andBits + (h - 1 - y) * as;
        for (LONG x = 0; x < w; x++) {
            ULONG c;
            switch (bpp) {
            case 1: { RGBQUAD q = pal[(row[x >> 3] >> (7 - (x & 7))) & 1]; c = RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); break; }
            case 4: { RGBQUAD q = pal[(row[x >> 1] >> ((x & 1) ? 0 : 4)) & 15]; c = RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); break; }
            case 8: { RGBQUAD q = pal[row[x]]; c = RGB(q.rgbRed, q.rgbGreen, q.rgbBlue); break; }
            case 24: c = RGB(row[x * 3 + 2], row[x * 3 + 1], row[x * 3]); break;
            case 32: c = ((const ULONG *)row)[x]; if (c >> 24) anyAlpha = TRUE; break;
            default: c = 0xFF000000u;
            }
            BOOLEAN masked = haveAnd && ((mrow[x >> 3] >> (7 - (x & 7))) & 1);
            if (bpp != 32) c = masked ? ((c & 0xFFFFFF) ? (c & 0xFFFFFF) | 0x01000000u : 0) : (c | 0xFF000000u);
            else if (!masked) c |= 0; else c &= 0x00FFFFFF;
            ic->Argb[y * w + x] = c;
        }
    }
    if (bpp == 32 && !anyAlpha)
        for (LONG y = 0; y < h; y++) {
            const UCHAR *mrow = andBits + (h - 1 - y) * as;
            for (LONG x = 0; x < w; x++) {
                BOOLEAN masked = haveAnd && ((mrow[x >> 3] >> (7 - (x & 7))) & 1);
                if (!masked) ic->Argb[y * w + x] |= 0xFF000000u;
            }
        }
    /* "XOR" pixels (masked but not black) invert in Windows; shown faintly here */
    for (LONG k = 0; k < w * h; k++) if ((ic->Argb[k] >> 24) == 1) ic->Argb[k] = (ic->Argb[k] & 0xFFFFFF) | 0x80000000u;
    ic->HotX = hotX;
    ic->HotY = hotY;
    UNREFERENCED_PARAMETER(cx); UNREFERENCED_PARAMETER(cy);
    return hi;
}

HICON WINAPI user32_CreateIconFromResourceEx(PBYTE Data, DWORD Size, BOOL Icon, DWORD Ver, int cx, int cy, UINT Flags)
{
    UNREFERENCED_PARAMETER(Ver); UNREFERENCED_PARAMETER(Flags);
    return IconFromData(Data, Size, !Icon, cx, cy);
}
HICON WINAPI user32_CreateIconFromResource(PBYTE Data, DWORD Size, BOOL Icon, DWORD Ver) { return user32_CreateIconFromResourceEx(Data, Size, Icon, Ver, 0, 0, 0); }

/* the best entry of an icon directory for a size */
typedef struct __attribute__((packed)) { BYTE w, h, colors, res; WORD planes, bpp; DWORD bytes; WORD id; } GRPICONENTRY;
typedef struct __attribute__((packed)) { WORD w, h, planes, bpp; DWORD bytes; WORD id; } GRPCURSORENTRY;
int WINAPI user32_LookupIconIdFromDirectoryEx(PBYTE Dir, BOOL Icon, int cx, int cy, UINT Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    WORD n = *(WORD *)(Dir + 4);
    if (!cx) cx = Icon ? 32 : 32;
    if (!cy) cy = cx;
    int best = -1;
    LONG bestScore = 0x7FFFFFFF;
    for (WORD i = 0; i < n; i++) {
        LONG w, h, bpp;
        WORD id;
        if (Icon) { GRPICONENTRY *e = (GRPICONENTRY *)(Dir + 6) + i; w = e->w ? e->w : 256; h = e->h ? e->h : 256; bpp = e->bpp; id = e->id; if (!bpp) bpp = e->colors == 2 ? 1 : e->colors == 16 ? 4 : 8; }
        else { GRPCURSORENTRY *e = (GRPCURSORENTRY *)(Dir + 6) + i; w = e->w; h = e->h / 2; bpp = e->bpp; id = e->id; }
        LONG score = ABS(w - cx) * 64 + ABS(h - cy) * 64 - bpp;
        if (score < bestScore) { bestScore = score; best = id; }
    }
    return best;
}
int WINAPI user32_LookupIconIdFromDirectory(PBYTE Dir, BOOL Icon) { return user32_LookupIconIdFromDirectoryEx(Dir, Icon, 0, 0, 0); }

/* the built-in icons: drawn */
static HICON StockIcon(UINT Id)
{
    static HICON Cache[8];
    UINT k = Id - 32512;
    if (k >= 8) k = 0;
    if (Cache[k]) return Cache[k];
    HICON h = NewIcon(32, 32, FALSE);
    W32_ICON *i = Ico(h);
    if (!i) return NULL;
    i->Pid = 0;
    i->Shared = TRUE;
    ULONG col = k == 1 ? 0xFFD03030u : k == 2 ? 0xFF2D6FD0u : k == 3 ? 0xFFF0C020u : k == 4 ? 0xFF2D6FD0u : 0xFF5080C0u;
    for (LONG y = 0; y < 32; y++)
        for (LONG x = 0; x < 32; x++) {
            LONG dx = x - 16, dy = y - 16;
            ULONG c = 0;
            if (k == 3) {
                /* a triangle */
                if (y >= 3 && y <= 29 && ABS(dx) * 2 <= (y - 3)) c = col;
            } else if (k == 0 || k == 5) {
                if (x >= 4 && x < 28 && y >= 6 && y < 26) c = (y < 10) ? 0xFF2D6FD0u : 0xFFF4F4F4u;
                if ((x == 4 || x == 27 || y == 6 || y == 25) && c) c = 0xFF3A5F90u;
            } else if (dx * dx + dy * dy <= 14 * 14) c = col;
            i->Argb[y * 32 + x] = c;
        }
    /* the symbol */
    const char *sym = k == 1 ? "X" : k == 2 ? "?" : k == 3 ? "!" : k == 4 ? "i" : NULL;
    if (sym) {
        SURFACE s = { 32, 32, 32, i->Argb, { 0, 0, 32, 32 } };
        PAPXFONT f = Apxw.FontUiBold ? Apxw.FontUiBold : Apxw.FontUi;
        LONG tw = FontMeasure(f, sym);
        FontDraw(&s, f, 16 - tw / 2, k == 3 ? 27 : 22, sym, k == 3 ? 0xFF000000u : 0xFFFFFFFFu);
    }
    Cache[k] = h;
    return h;
}

static HCURSOR StockCursor(UINT Id)
{
    static HCURSOR Cache[32];
    UINT k = (Id - 32512) % 32;
    if (Cache[k]) return Cache[k];
    HCURSOR h = NewIcon(32, 32, TRUE);
    W32_ICON *i = Ico(h);
    if (!i) return NULL;
    i->Pid = 0;
    i->Shared = TRUE;
    /* an arrow; the shape doesn't show anyway (the desktop draws its own pointer) */
    for (LONG y = 0; y < 16; y++) for (LONG x = 0; x <= y / 2; x++) i->Argb[y * 32 + x] = x == y / 2 || x == 0 ? 0xFF000000u : 0xFFFFFFFFu;
    Cache[k] = h;
    return h;
}

/* for comctl32's image lists */
PULONG W32IconPixels(HICON Icon, LONG *W, LONG *H)
{
    W32_ICON *i = Ico(Icon);
    if (!i) return NULL;
    *W = i->W;
    *H = i->H;
    return i->Argb;
}
HICON W32IconFromPixels(const ULONG *Argb, LONG W, LONG H)
{
    HICON h = NewIcon(W, H, FALSE);
    W32_ICON *i = Ico(h);
    if (!i) return NULL;
    /* premultiplied in, straight alpha kept */
    for (LONG k = 0; k < W * H; k++) {
        ULONG c = Argb[k], a = c >> 24;
        i->Argb[k] = a ? (a << 24) | (MIN(255u, ((c >> 16) & 255) * 255 / a) << 16) | (MIN(255u, ((c >> 8) & 255) * 255 / a) << 8) | MIN(255u, (c & 255) * 255 / a) : 0;
    }
    return h;
}

/* for shell32: 0 a program, 1 a document, 2 a folder */
HICON W32StockIcon(int Which)
{
    static HICON Cache[3];
    if (Which < 0 || Which > 2) Which = 0;
    if (Which == 0) return StockIcon(32512);
    if (Cache[Which]) return Cache[Which];
    HICON h = NewIcon(32, 32, FALSE);
    W32_ICON *i = Ico(h);
    if (!i) return NULL;
    i->Pid = 0;
    i->Shared = TRUE;
    for (LONG y = 0; y < 32; y++)
        for (LONG x = 0; x < 32; x++) {
            ULONG c = 0;
            if (Which == 1) {
                if (x >= 7 && x < 25 && y >= 3 && y < 29) c = (x == 7 || x == 24 || y == 3 || y == 28) ? 0xFF707880u : 0xFFFFFFFFu;
                if (c == 0xFFFFFFFFu && x > 10 && x < 22 && y > 8 && y < 25 && (y % 3) == 0) c = 0xFF9AA4B0u;
            } else {
                if (x >= 3 && x < 14 && y >= 6 && y < 10) c = 0xFFE0A830u;
                if (x >= 3 && x < 29 && y >= 9 && y < 27) c = (y == 9 || y == 26 || x == 3 || x == 28) ? 0xFFC08A20u : 0xFFF2C14Eu;
            }
            i->Argb[y * 32 + x] = c;
        }
    Cache[Which] = h;
    return h;
}

/* ExtractIcon: the Index-th icon group of a program file (negative: by resource id) */
HICON W32IconFromFile(LPCWSTR Path, int Index, BOOLEAN Small)
{
    ULONG size;
    LPCWSTR name = Index < 0 ? MAKEINTRESOURCEW(-Index) : (LPCWSTR)(ULONG_PTR)(0xFFFF0000u | (Index & 0xFFFF));
    PBYTE dir = W32FileResource(Path, name, MAKEINTRESOURCEW(14), &size);
    if (!dir) {
        /* a .ico file */
        PVOID data;
        ULONG fs;
        if (Index == 0 && NT_SUCCESS(IoReadWholeFile(Path, &data, &fs))) {
            HICON r = NULL;
            PUCHAR f = data;
            if (fs > 22 && *(PUSHORT)(f + 2) == 1) {
                ULONG bytes = *(PULONG)(f + 14), off = *(PULONG)(f + 18);
                if (off + bytes <= fs) r = IconFromData(f + off, bytes, FALSE, Small ? 16 : 32, Small ? 16 : 32);
            }
            ExFreePool(data);
            return r;
        }
        return NULL;
    }
    int id = user32_LookupIconIdFromDirectoryEx(dir, TRUE, Small ? 16 : 32, Small ? 16 : 32, 0);
    W32Free(dir);
    if (id < 0) return NULL;
    PBYTE data = W32FileResource(Path, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(3), &size);
    if (!data) return NULL;
    HICON h = IconFromData(data, size, FALSE, Small ? 16 : 32, Small ? 16 : 32);
    W32Free(data);
    return h;
}

HICON W32LoadIcon(HINSTANCE Inst, LPCWSTR Name, int cx, int cy, BOOLEAN Cursor)
{
    if (!Inst && (ULONG_PTR)Name < 0x10000) return Cursor ? StockCursor((UINT)(ULONG_PTR)Name) : StockIcon((UINT)(ULONG_PTR)Name);
    PW32_MODULE m = W32ModuleFromHandle(Inst);
    if (!m) return NULL;
    ULONG size;
    PBYTE dir = W32ResourceFind(m, Name, MAKEINTRESOURCEW(Cursor ? 12 : 14), 0, &size);
    if (!dir) {
        /* a program asking for a stock icon with its own instance */
        if ((ULONG_PTR)Name >= 32512 && (ULONG_PTR)Name < 32700) return Cursor ? StockCursor((UINT)(ULONG_PTR)Name) : StockIcon((UINT)(ULONG_PTR)Name);
        W32SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND);
        return NULL;
    }
    int id = user32_LookupIconIdFromDirectoryEx(dir, !Cursor, cx, cy, 0);
    if (id < 0) return NULL;
    PBYTE data = W32ResourceFind(m, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(Cursor ? 1 : 3), 0, &size);
    if (!data) return NULL;
    HICON h = IconFromData(data, size, Cursor, cx, cy);
    W32_ICON *i = Ico(h);
    if (i) i->Shared = TRUE;
    return h;
}
HICON WINAPI user32_LoadIconW(HINSTANCE Inst, LPCWSTR Name) { return W32LoadIcon(Inst, Name, 32, 32, FALSE); }
HICON WINAPI user32_LoadIconA(HINSTANCE Inst, LPCSTR Name)
{
    if ((ULONG_PTR)Name < 0x10000) return W32LoadIcon(Inst, (LPCWSTR)Name, 32, 32, FALSE);
    WCHAR w[128];
    W32AtoW(w, 128, Name, -1);
    return W32LoadIcon(Inst, w, 32, 32, FALSE);
}
HCURSOR WINAPI user32_LoadCursorW(HINSTANCE Inst, LPCWSTR Name) { return W32LoadIcon(Inst, Name, 32, 32, TRUE); }
HCURSOR WINAPI user32_LoadCursorA(HINSTANCE Inst, LPCSTR Name)
{
    if ((ULONG_PTR)Name < 0x10000) return W32LoadIcon(Inst, (LPCWSTR)Name, 32, 32, TRUE);
    WCHAR w[128];
    W32AtoW(w, 128, Name, -1);
    return W32LoadIcon(Inst, w, 32, 32, TRUE);
}
HCURSOR WINAPI user32_LoadCursorFromFileW(LPCWSTR f) { UNREFERENCED_PARAMETER(f); return StockCursor(32512); }
HCURSOR WINAPI user32_LoadCursorFromFileA(LPCSTR f) { UNREFERENCED_PARAMETER(f); return StockCursor(32512); }
BOOL WINAPI user32_DestroyIcon(HICON h)
{
    W32_ICON *i = Ico(h);
    if (!i) return FALSE;
    if (i->Shared) return TRUE;
    i->Magic = 0;
    ExFreePool(i);
    return TRUE;
}
BOOL WINAPI user32_DestroyCursor(HCURSOR h) { return user32_DestroyIcon(h); }
HICON WINAPI user32_CopyIcon(HICON h)
{
    W32_ICON *i = Ico(h);
    if (!i) return NULL;
    HICON c = NewIcon(i->W, i->H, i->Cursor);
    W32_ICON *o = Ico(c);
    if (!o) return NULL;
    memcpy(o->Argb, i->Argb, i->W * i->H * 4);
    o->HotX = i->HotX;
    o->HotY = i->HotY;
    return c;
}
HICON WINAPI user32_CreateIcon(HINSTANCE inst, int w, int h, BYTE planes, BYTE bpp, const BYTE *andBits, const BYTE *xorBits)
{
    UNREFERENCED_PARAMETER(inst); UNREFERENCED_PARAMETER(planes);
    HICON hi = NewIcon(w, h, FALSE);
    W32_ICON *i = Ico(hi);
    if (!i) return NULL;
    LONG as = ((w + 15) / 16) * 2, xs = ((w * bpp + 15) / 16) * 2;
    for (LONG y = 0; y < h; y++)
        for (LONG x = 0; x < w; x++) {
            BOOLEAN masked = andBits && ((andBits[y * as + (x >> 3)] >> (7 - (x & 7))) & 1);
            ULONG c = 0;
            if (bpp == 1) c = ((xorBits[y * xs + (x >> 3)] >> (7 - (x & 7))) & 1) ? 0xFFFFFF : 0;
            else if (bpp == 32) c = ((const ULONG *)(xorBits + y * xs))[x] & 0xFFFFFF;
            else if (bpp == 24) { const BYTE *p = xorBits + y * xs + x * 3; c = RGB(p[2], p[1], p[0]) & 0xFFFFFF; }
            i->Argb[y * w + x] = masked ? 0 : (c | 0xFF000000u);
        }
    return hi;
}
HCURSOR WINAPI user32_CreateCursor(HINSTANCE inst, int hx, int hy, int w, int h, const VOID *a, const VOID *x)
{
    HICON c = user32_CreateIcon(inst, w, h, 1, 1, a, x);
    W32_ICON *i = Ico(c);
    if (i) { i->Cursor = TRUE; i->HotX = hx; i->HotY = hy; }
    return c;
}

/* ICONINFO: built from the program's bitmaps */
HICON WINAPI user32_CreateIconIndirect(ICONINFO *ii)
{
    if (!ii) return NULL;
    PGDI_OBJ color = ii->hbmColor ? GdiObjType(ii->hbmColor, GO_BITMAP) : NULL, mask = GdiObjType(ii->hbmMask, GO_BITMAP);
    if (!mask && !color) return NULL;
    PSURFACE cs = color ? GdiBitmapToSurface(color) : NULL, ms = mask ? GdiBitmapToSurface(mask) : NULL;
    LONG w = cs ? cs->Width : ms->Width, h = cs ? cs->Height : ms->Height / 2;
    HICON hi = NewIcon(w, h, !ii->fIcon);
    W32_ICON *i = Ico(hi);
    if (i) {
        BOOLEAN anyAlpha = FALSE;
        if (cs && color->Bitmap.Bpp == 32 && color->Bitmap.DibSection)
            for (LONG k = 0; k < w * h && !anyAlpha; k++) if (cs->Bits[(k / w) * cs->Stride + k % w] >> 24 != 0xFF && cs->Bits[(k / w) * cs->Stride + k % w] >> 24) anyAlpha = TRUE;
        for (LONG y = 0; y < h; y++)
            for (LONG x = 0; x < w; x++) {
                BOOLEAN masked = ms && (ms->Bits[y * ms->Stride + x] & 0xFFFFFF) != 0;
                ULONG c;
                if (cs) {
                    c = cs->Bits[y * cs->Stride + x];
                    if (anyAlpha) { i->Argb[y * w + x] = c; continue; }
                    c &= 0xFFFFFF;
                } else c = (ms->Bits[(y + h) * ms->Stride + x] & 0xFFFFFF) ? 0xFFFFFF : 0;
                i->Argb[y * w + x] = masked ? (c ? (c | 0x80000000u) : 0) : (c | 0xFF000000u);
            }
        i->HotX = ii->fIcon ? w / 2 : (LONG)ii->xHotspot;
        i->HotY = ii->fIcon ? h / 2 : (LONG)ii->yHotspot;
    }
    if (cs) GdiFreeSurface(cs);
    if (ms) GdiFreeSurface(ms);
    return hi;
}
BOOL WINAPI user32_GetIconInfo(HICON h, ICONINFO *ii)
{
    W32_ICON *i = Ico(h);
    if (!i || !ii) return FALSE;
    ii->fIcon = !i->Cursor;
    ii->xHotspot = i->Cursor ? i->HotX : i->W / 2;
    ii->yHotspot = i->Cursor ? i->HotY : i->H / 2;
    /* a 32-bit colour bitmap with the alpha, and a mask */
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = i->W;
    bi.bmiHeader.biHeight = -i->H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    PVOID bits;
    ii->hbmColor = gdi32_CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (ii->hbmColor && bits) memcpy(bits, i->Argb, i->W * i->H * 4);
    ii->hbmMask = gdi32_CreateBitmap(i->W, i->H, 1, 1, NULL);
    PGDI_OBJ mo = GdiObjType(ii->hbmMask, GO_BITMAP);
    PSURFACE ms = mo ? mo->Bitmap.Surf : NULL;
    if (ms) for (LONG y = 0; y < i->H; y++) for (LONG x = 0; x < i->W; x++) ms->Bits[y * ms->Stride + x] = (i->Argb[y * i->W + x] >> 24) >= 128 ? 0xFF000000u : 0xFFFFFFFFu;
    return TRUE;
}

/* an icon onto a DC: alpha blended */
VOID W32DrawIcon(HDC hdc, int x, int y, HICON Icon, int cx, int cy)
{
    W32_ICON *i = Ico(Icon);
    if (!i) return;
    if (cx <= 0) cx = i->W;
    if (cy <= 0) cy = i->H;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = i->W;
    bi.bmiHeader.biHeight = -i->H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    PVOID bits;
    HBITMAP b = gdi32_CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!b) return;
    PULONG p = bits;
    for (LONG k = 0; k < i->W * i->H; k++) {
        ULONG c = i->Argb[k], a = c >> 24;
        p[k] = (a << 24) | ((GetR(c) * a / 255) << 16) | ((GetG(c) * a / 255) << 8) | (GetB(c) * a / 255);
    }
    HDC mem = gdi32_CreateCompatibleDC(hdc);
    HGDIOBJ old = gdi32_SelectObject(mem, b);
    typedef struct { BYTE BlendOp, BlendFlags, SourceConstantAlpha, AlphaFormat; } BLENDFUNCTION;
    BOOL WINAPI msimg32_AlphaBlend(HDC, int, int, int, int, HDC, int, int, int, int, BLENDFUNCTION);
    BLENDFUNCTION bf = { 0, 0, 255, 1 };
    msimg32_AlphaBlend(hdc, x, y, cx, cy, mem, 0, 0, i->W, i->H, bf);
    gdi32_SelectObject(mem, old);
    gdi32_DeleteDC(mem);
    gdi32_DeleteObject(b);
}
BOOL WINAPI user32_DrawIcon(HDC hdc, int x, int y, HICON h) { W32DrawIcon(hdc, x, y, h, 0, 0); return Ico(h) != NULL; }
BOOL WINAPI user32_DrawIconEx(HDC hdc, int x, int y, HICON h, int cx, int cy, UINT step, HBRUSH bg, UINT flags)
{
    UNREFERENCED_PARAMETER(step); UNREFERENCED_PARAMETER(flags);
    W32_ICON *i = Ico(h);
    if (!i) return FALSE;
    if (!cx) cx = i->W;
    if (!cy) cy = i->H;
    if (bg) { RECT r = { x, y, x + cx, y + cy }; user32_FillRect(hdc, &r, bg); }
    W32DrawIcon(hdc, x, y, h, cx, cy);
    return TRUE;
}

/* for the shell: the icon as an ApexOS image (premultiplied) */
PAPXIMAGE W32IconImage(HICON Icon, int Size)
{
    W32_ICON *i = Ico(Icon);
    if (!i) return NULL;
    PAPXIMAGE img = ExAllocatePoolZero(NonPagedPool, sizeof(APXIMAGE) + Size * Size * 4, 'mI23');
    if (!img) return NULL;
    img->Width = img->Height = Size;
    img->Bits = (PULONG)(img + 1);
    for (LONG y = 0; y < Size; y++)
        for (LONG x = 0; x < Size; x++) {
            ULONG c = i->Argb[(y * i->H / Size) * i->W + x * i->W / Size], a = c >> 24;
            img->Bits[y * Size + x] = (a << 24) | ((GetR(c) * a / 255) << 16) | ((GetG(c) * a / 255) << 8) | (GetB(c) * a / 255);
        }
    return img;
}

/* ------------------------------------------------------------ bitmaps and images */
HBITMAP W32LoadBitmap(HINSTANCE Inst, LPCWSTR Name)
{
    if (!Inst) {
        /* OBM_ system bitmaps: a small blank one */
        return gdi32_CreateBitmap(16, 16, 1, 1, NULL);
    }
    PW32_MODULE m = W32ModuleFromHandle(Inst);
    ULONG size;
    PVOID p = m ? W32ResourceFind(m, Name, MAKEINTRESOURCEW(2), 0, &size) : NULL;
    if (!p) { W32SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND); return NULL; }
    return GdiBitmapFromDib(p, NULL, DIB_RGB_COLORS);
}
HBITMAP WINAPI user32_LoadBitmapW(HINSTANCE Inst, LPCWSTR Name) { return W32LoadBitmap(Inst, Name); }
HBITMAP WINAPI user32_LoadBitmapA(HINSTANCE Inst, LPCSTR Name)
{
    if ((ULONG_PTR)Name < 0x10000) return W32LoadBitmap(Inst, (LPCWSTR)Name);
    WCHAR w[128];
    W32AtoW(w, 128, Name, -1);
    return W32LoadBitmap(Inst, w);
}

/* a whole file, read into the pool */
static PUCHAR ReadWhole(LPCWSTR Path, PULONG Size)
{
    WCHAR full[MAX_PATH];
    if (!W32FullPath(W32CurrentProcess(), Path, full, MAX_PATH)) return NULL;
    PVOID buf = NULL;
    if (!NT_SUCCESS(IoReadWholeFile(full, &buf, Size))) return NULL;
    return buf;
}

#define LR_LOADFROMFILE 0x10
#define LR_DEFAULTSIZE 0x40
#define LR_CREATEDIBSECTION 0x2000
#define LR_SHARED 0x8000
HANDLE WINAPI user32_LoadImageW(HINSTANCE Inst, LPCWSTR Name, UINT Type, int cx, int cy, UINT Flags)
{
    if (!(Flags & LR_LOADFROMFILE)) {
        if (Type == 0) {
            HBITMAP b = W32LoadBitmap(Inst, Name);
            if (b && (Flags & LR_CREATEDIBSECTION)) { PGDI_OBJ o = GdiObj(b); if (o && o->Bitmap.Bpp == 1) o->Bitmap.Bpp = 32; }
            return b;
        }
        if (!cx && (Flags & LR_DEFAULTSIZE)) cx = cy = 32;
        if (!cx) cx = cy = (Type == 1 && (ULONG_PTR)Name >= 0x10000) ? 32 : 32;
        return W32LoadIcon(Inst, Name, cx, cy, Type == 2);
    }
    ULONG size = 0;
    PUCHAR data = ReadWhole(Name, &size);
    if (!data) { W32SetLastError(ERROR_FILE_NOT_FOUND); return NULL; }
    HANDLE r = NULL;
    if (Type == 0) {
        if (size > 14 && data[0] == 'B' && data[1] == 'M') r = GdiBitmapFromDib((BITMAPINFO *)(data + 14), data + *(DWORD *)(data + 10), DIB_RGB_COLORS);
        else {
            ApxImageInfo img;
            if (ShDecodePictureData(data, size, &img)) {
                BITMAPINFO bi;
                memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = img.Width;
                bi.bmiHeader.biHeight = -img.Height;
                bi.bmiHeader.biPlanes = 1;
                bi.bmiHeader.biBitCount = 32;
                r = GdiBitmapFromDib(&bi, img.Pixels, DIB_RGB_COLORS);
                ShFreePicture(&img);
            }
        }
    } else if (size > 6) {
        /* .ico / .cur: a directory, then the images */
        WORD n = *(WORD *)(data + 4);
        int best = -1;
        LONG bestScore = 0x7FFFFFFF;
        if (!cx) cx = cy = 32;
        for (WORD i = 0; i < n && 6 + (i + 1) * 16 <= (int)size; i++) {
            PUCHAR e = data + 6 + i * 16;
            LONG w = e[0] ? e[0] : 256, h = e[1] ? e[1] : 256, bpp = *(WORD *)(e + 6);
            LONG score = ABS(w - cx) * 64 + ABS(h - cy) * 64 - (Type == 2 ? 0 : bpp);
            if (score < bestScore) { bestScore = score; best = i; }
        }
        if (best >= 0) {
            PUCHAR e = data + 6 + best * 16;
            DWORD bytes = *(DWORD *)(e + 8), off = *(DWORD *)(e + 12);
            if (off + bytes <= size) {
                if (Type == 2) {
                    /* the cursor file keeps the hot spot in the directory */
                    PUCHAR tmp = ExAllocatePoolWithTag(NonPagedPool, bytes + 4, 'fI23');
                    if (tmp) {
                        *(WORD *)tmp = *(WORD *)(e + 4);
                        *(WORD *)(tmp + 2) = *(WORD *)(e + 6);
                        memcpy(tmp + 4, data + off, bytes);
                        r = IconFromData(tmp, bytes + 4, TRUE, cx, cy);
                        ExFreePool(tmp);
                    }
                } else r = IconFromData(data + off, bytes, FALSE, cx, cy);
            }
        }
    }
    ExFreePool(data);
    return r;
}
HANDLE WINAPI user32_LoadImageA(HINSTANCE Inst, LPCSTR Name, UINT Type, int cx, int cy, UINT Flags)
{
    if ((ULONG_PTR)Name < 0x10000) return user32_LoadImageW(Inst, (LPCWSTR)Name, Type, cx, cy, Flags);
    WCHAR w[MAX_PATH];
    W32AtoW(w, MAX_PATH, Name, -1);
    return user32_LoadImageW(Inst, w, Type, cx, cy, Flags);
}
HANDLE WINAPI user32_CopyImage(HANDLE h, UINT Type, int cx, int cy, UINT Flags)
{
    UNREFERENCED_PARAMETER(Flags);
    if (Type == 0) {
        BITMAP bm;
        if (!gdi32_GetObjectW(h, sizeof(bm), &bm)) return NULL;
        if (!cx) cx = bm.bmWidth;
        if (!cy) cy = bm.bmHeight;
        HDC a = gdi32_CreateCompatibleDC(NULL), b = gdi32_CreateCompatibleDC(NULL);
        HBITMAP nb = bm.bmBitsPixel == 1 ? gdi32_CreateBitmap(cx, cy, 1, 1, NULL) : gdi32_CreateBitmap(cx, cy, 1, 32, NULL);
        HGDIOBJ oa = gdi32_SelectObject(a, h), ob = gdi32_SelectObject(b, nb);
        gdi32_StretchBlt(b, 0, 0, cx, cy, a, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
        gdi32_SelectObject(a, oa);
        gdi32_SelectObject(b, ob);
        gdi32_DeleteDC(a);
        gdi32_DeleteDC(b);
        return nb;
    }
    return user32_CopyIcon(h);
}
/* Windows' built-in bitmaps for checkboxes and the like are not provided */

/* ------------------------------------------------------------ the clipboard */
typedef struct { UINT Format; PVOID Data; ULONG Size; } CLIPITEM;
static CLIPITEM Clip[16];
static ULONG ClipCount;
static HWND ClipOwner, ClipOpenBy;
static BOOLEAN ClipOpen;
static ULONG ClipSeq = 1;
static ULONG ShellSeen;             /* the shell's text when we last looked */
static struct { WCHAR Name[64]; UINT Id; } ClipFormats[32];
static ULONG ClipFormatCount;

static VOID ClipClear(VOID)
{
    for (ULONG i = 0; i < ClipCount; i++) if (Clip[i].Data) ExFreePool(Clip[i].Data);
    ClipCount = 0;
}

/* the desktop's text may have changed since: take it as CF_UNICODETEXT */
static VOID ClipFromShell(VOID)
{
    ULONG len;
    PCSTR t = ShGetClipboardText(&len);
    ULONG sig = t ? (ULONG)(ULONG_PTR)t ^ len : 0;
    if (sig == ShellSeen) return;
    ShellSeen = sig;
    ClipClear();
    if (!t) return;
    PWCHAR w = ExAllocatePoolWithTag(NonPagedPool, (len + 1) * sizeof(WCHAR) * 2, 'pC23');
    if (!w) return;
    ULONG k = Utf8To16(w, len * 2 + 1, t, len);
    /* Windows text uses CR LF */
    PWCHAR crlf = ExAllocatePoolWithTag(NonPagedPool, (k * 2 + 1) * sizeof(WCHAR), 'pC23');
    ULONG n = 0;
    for (ULONG i = 0; crlf && i < k; i++) { if (w[i] == L'\n' && (i == 0 || w[i - 1] != L'\r')) crlf[n++] = L'\r'; crlf[n++] = w[i]; }
    ExFreePool(w);
    if (!crlf) return;
    crlf[n] = 0;
    Clip[0] = (CLIPITEM){ 13 /* CF_UNICODETEXT */, crlf, (n + 1) * sizeof(WCHAR) };
    ClipCount = 1;
}

BOOL WINAPI user32_OpenClipboard(HWND h)
{
    if (ClipOpen) { W32SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    ClipOpen = TRUE;
    ClipOpenBy = h;
    ClipFromShell();
    return TRUE;
}
BOOL WINAPI user32_CloseClipboard(VOID) { ClipOpen = FALSE; return TRUE; }
BOOL WINAPI user32_EmptyClipboard(VOID)
{
    ClipClear();
    ClipOwner = ClipOpenBy;
    ClipSeq++;
    return TRUE;
}
HANDLE WINAPI user32_SetClipboardData(UINT Fmt, HANDLE Data)
{
    LPVOID WINAPI kernel32_GlobalLock(HGLOBAL);
    BOOL WINAPI kernel32_GlobalUnlock(HGLOBAL);
    SIZE_T WINAPI kernel32_GlobalSize(HGLOBAL);
    if (!Data) return NULL;
    PVOID copy = NULL;
    ULONG size = 0;
    if (Fmt == 2 /* CF_BITMAP */ || Fmt == 9 /* CF_PALETTE */) {
        /* a bitmap handle: kept as a DIB */
        BITMAP bm;
        if (gdi32_GetObjectW(Data, sizeof(bm), &bm)) {
            BITMAPINFO bi;
            memset(&bi, 0, sizeof(bi));
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = bm.bmWidth;
            bi.bmiHeader.biHeight = bm.bmHeight;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            size = sizeof(BITMAPINFOHEADER) + bm.bmWidth * bm.bmHeight * 4;
            copy = ExAllocatePoolWithTag(NonPagedPool, size, 'pC23');
            if (copy) {
                memcpy(copy, &bi.bmiHeader, sizeof(BITMAPINFOHEADER));
                gdi32_GetDIBits(NULL, Data, 0, bm.bmHeight, (PUCHAR)copy + sizeof(BITMAPINFOHEADER), (BITMAPINFO *)copy, DIB_RGB_COLORS);
            }
            Fmt = 8;                /* CF_DIB */
        }
    } else {
        size = (ULONG)kernel32_GlobalSize(Data);
        PVOID p = kernel32_GlobalLock(Data);
        if (p && size) {
            copy = ExAllocatePoolWithTag(NonPagedPool, size, 'pC23');
            if (copy) memcpy(copy, p, size);
        }
        kernel32_GlobalUnlock(Data);
    }
    if (!copy) return NULL;
    for (ULONG i = 0; i < ClipCount; i++) if (Clip[i].Format == Fmt) { ExFreePool(Clip[i].Data); Clip[i] = Clip[--ClipCount]; break; }
    if (ClipCount < 16) Clip[ClipCount++] = (CLIPITEM){ Fmt, copy, size };
    else ExFreePool(copy);
    /* text goes to the desktop too */
    if (Fmt == 13 || Fmt == 1 || Fmt == 7) {
        PWCHAR w = NULL;
        ULONG wl;
        if (Fmt == 13) { w = copy; wl = (ULONG)wcslen(w); }
        else { w = ExAllocatePoolWithTag(NonPagedPool, (size + 1) * sizeof(WCHAR), 'pC23'); if (w) wl = W32AtoW(w, size + 1, copy, -1); }
        if (w) {
            PCHAR u = ExAllocatePoolWithTag(NonPagedPool, wl * 3 + 4, 'pC23');
            if (u) {
                ULONG n = 0;
                CHAR tmp[8];
                for (ULONG i = 0; i < wl && w[i]; i++) {
                    if (w[i] == L'\r') continue;
                    ULONG k = ShUtf16ToUtf8(tmp, sizeof(tmp), &w[i], 1);
                    memcpy(u + n, tmp, k);
                    n += k;
                }
                ShSetClipboardText(u, n);
                ULONG len;
                PCSTR t = ShGetClipboardText(&len);
                ShellSeen = t ? (ULONG)(ULONG_PTR)t ^ len : 0;
                ExFreePool(u);
            }
            if (Fmt != 13) ExFreePool(w);
        }
    }
    ClipSeq++;
    return Data;
}
static CLIPITEM *ClipFind(UINT f) { for (ULONG i = 0; i < ClipCount; i++) if (Clip[i].Format == f) return &Clip[i]; return NULL; }
HANDLE WINAPI user32_GetClipboardData(UINT Fmt)
{
    HGLOBAL WINAPI kernel32_GlobalAlloc(UINT, SIZE_T);
    LPVOID WINAPI kernel32_GlobalLock(HGLOBAL);
    BOOL WINAPI kernel32_GlobalUnlock(HGLOBAL);
    ClipFromShell();
    CLIPITEM *c = ClipFind(Fmt);
    PVOID conv = NULL;
    ULONG convSize = 0;
    /* the text formats from one another */
    if (!c && (Fmt == 1 || Fmt == 7)) {
        CLIPITEM *u = ClipFind(13);
        if (u) {
            convSize = u->Size;
            conv = ExAllocatePoolWithTag(NonPagedPool, convSize + 1, 'pC23');
            if (conv) W32WtoA(conv, convSize, u->Data, -1);
        }
    } else if (!c && Fmt == 13) {
        CLIPITEM *a = ClipFind(1);
        if (a) {
            convSize = a->Size * 2 + 2;
            conv = ExAllocatePoolWithTag(NonPagedPool, convSize, 'pC23');
            if (conv) W32AtoW(conv, a->Size + 1, a->Data, -1);
        }
    } else if (Fmt == 2 /* CF_BITMAP */) {
        CLIPITEM *d = ClipFind(8);
        if (!d) return NULL;
        return GdiBitmapFromDib(d->Data, NULL, DIB_RGB_COLORS);
    }
    PVOID src = c ? c->Data : conv;
    ULONG size = c ? c->Size : convSize;
    if (!src) return NULL;
    HGLOBAL g = kernel32_GlobalAlloc(0x0042, size);
    PVOID p = g ? kernel32_GlobalLock(g) : NULL;
    if (p) memcpy(p, src, size);
    if (g) kernel32_GlobalUnlock(g);
    if (conv) ExFreePool(conv);
    return g;
}
BOOL WINAPI user32_IsClipboardFormatAvailable(UINT Fmt)
{
    ClipFromShell();
    if (ClipFind(Fmt)) return TRUE;
    if (Fmt == 1 || Fmt == 7 || Fmt == 13) return ClipFind(1) || ClipFind(7) || ClipFind(13);
    if (Fmt == 2) return ClipFind(8) != NULL;
    return FALSE;
}
int WINAPI user32_CountClipboardFormats(VOID) { ClipFromShell(); return (int)ClipCount; }
UINT WINAPI user32_EnumClipboardFormats(UINT Fmt)
{
    ClipFromShell();
    if (!Fmt) return ClipCount ? Clip[0].Format : 0;
    for (ULONG i = 0; i + 1 < ClipCount; i++) if (Clip[i].Format == Fmt) return Clip[i + 1].Format;
    return 0;
}
int WINAPI user32_GetPriorityClipboardFormat(UINT *list, int n)
{
    for (int i = 0; i < n; i++) if (user32_IsClipboardFormatAvailable(list[i])) return list[i];
    return ClipCount ? -1 : 0;
}
HWND WINAPI user32_GetClipboardOwner(VOID) { return ClipOwner; }
HWND WINAPI user32_GetOpenClipboardWindow(VOID) { return ClipOpen ? ClipOpenBy : NULL; }
HWND WINAPI user32_SetClipboardViewer(HWND h) { UNREFERENCED_PARAMETER(h); return NULL; }
BOOL WINAPI user32_ChangeClipboardChain(HWND a, HWND b) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); return TRUE; }
HWND WINAPI user32_GetClipboardViewer(VOID) { return NULL; }
DWORD WINAPI user32_GetClipboardSequenceNumber(VOID) { return ClipSeq; }
BOOL WINAPI user32_AddClipboardFormatListener(HWND h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI user32_RemoveClipboardFormatListener(HWND h) { UNREFERENCED_PARAMETER(h); return TRUE; }
UINT WINAPI user32_RegisterClipboardFormatW(LPCWSTR Name)
{
    for (ULONG i = 0; i < ClipFormatCount; i++) if (!_wcsicmp(ClipFormats[i].Name, Name)) return ClipFormats[i].Id;
    if (ClipFormatCount >= 32) return 0;
    wcsncpy(ClipFormats[ClipFormatCount].Name, Name, 63);
    ClipFormats[ClipFormatCount].Id = 0xC200 + ClipFormatCount;
    return ClipFormats[ClipFormatCount++].Id;
}
UINT WINAPI user32_RegisterClipboardFormatA(LPCSTR Name) { WCHAR w[64]; W32AtoW(w, 64, Name, -1); return user32_RegisterClipboardFormatW(w); }
int WINAPI user32_GetClipboardFormatNameW(UINT f, LPWSTR out, int n)
{
    for (ULONG i = 0; i < ClipFormatCount; i++) if (ClipFormats[i].Id == f) { wcsncpy(out, ClipFormats[i].Name, n - 1); out[n - 1] = 0; return (int)wcslen(out); }
    return 0;
}
int WINAPI user32_GetClipboardFormatNameA(UINT f, LPSTR out, int n)
{
    WCHAR w[64];
    if (!user32_GetClipboardFormatNameW(f, w, 64)) return 0;
    W32WtoA(out, n, w, -1);
    return (int)strlen(out);
}

/* ------------------------------------------------------------ drawing helpers */
static VOID Line(HDC dc, int x0, int y0, int x1, int y1, COLORREF c)
{
    HBRUSH b = gdi32_CreateSolidBrush(c);
    RECT r = { MIN(x0, x1), MIN(y0, y1), MAX(x0, x1) + (x0 == x1 ? 1 : 0), MAX(y0, y1) + (y0 == y1 ? 1 : 0) };
    user32_FillRect(dc, &r, b);
    gdi32_DeleteObject(b);
}

VOID W32DrawFrameEdge(HDC dc, RECT r, UINT Edge, UINT Flags)
{
    COLORREF hi = W32SysColor(20), light = W32SysColor(22), shadow = W32SysColor(16), dark = W32SysColor(21);
    if (Flags & BF_MONO) { hi = light = shadow = dark = W32SysColor(6); }
    else if (Flags & BF_FLAT) { hi = light = shadow = dark = W32SysColor(16); }
    /* outer, then inner */
    for (int pass = 0; pass < 2; pass++) {
        UINT raised = pass == 0 ? (Edge & BDR_RAISEDOUTER) : (Edge & BDR_RAISEDINNER);
        UINT sunken = pass == 0 ? (Edge & BDR_SUNKENOUTER) : (Edge & BDR_SUNKENINNER);
        if (!raised && !sunken) continue;
        COLORREF tl, br;
        if (pass == 0) { tl = raised ? light : shadow; br = raised ? dark : hi; if (raised) tl = (Edge & BDR_RAISEDINNER) ? light : hi; }
        else { tl = raised ? hi : dark; br = raised ? shadow : light; }
        if (Flags & BF_SOFT) { /* the same, near enough */ }
        if (Flags & BF_TOP) Line(dc, r.left, r.top, r.right - 1, r.top, tl);
        if (Flags & BF_LEFT) Line(dc, r.left, r.top, r.left, r.bottom - 1, tl);
        if (Flags & BF_BOTTOM) Line(dc, r.left, r.bottom - 1, r.right - 1, r.bottom - 1, br);
        if (Flags & BF_RIGHT) Line(dc, r.right - 1, r.top, r.right - 1, r.bottom - 1, br);
        if (Flags & BF_LEFT) r.left++;
        if (Flags & BF_TOP) r.top++;
        if (Flags & BF_RIGHT) r.right--;
        if (Flags & BF_BOTTOM) r.bottom--;
    }
    if (Flags & BF_MIDDLE) { HBRUSH WINAPI user32_GetSysColorBrush(int); user32_FillRect(dc, &r, user32_GetSysColorBrush(15)); }
}
BOOL WINAPI user32_DrawEdge(HDC dc, LPRECT r, UINT Edge, UINT Flags)
{
    if (!r) return FALSE;
    W32DrawFrameEdge(dc, *r, Edge, Flags);
    if (Flags & BF_ADJUST) {
        int n = ((Edge & (BDR_RAISEDOUTER | BDR_SUNKENOUTER)) ? 1 : 0) + ((Edge & (BDR_RAISEDINNER | BDR_SUNKENINNER)) ? 1 : 0);
        if (Flags & BF_LEFT) r->left += n;
        if (Flags & BF_TOP) r->top += n;
        if (Flags & BF_RIGHT) r->right -= n;
        if (Flags & BF_BOTTOM) r->bottom -= n;
    }
    return TRUE;
}

BOOL WINAPI user32_DrawFocusRect(HDC dc, const RECT *r)
{
    if (!r) return FALSE;
    /* a dotted line, inverted */
    static HBRUSH Dots;
    if (!Dots) {
        static const WORD bits[8] = { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 };
        HBITMAP b = gdi32_CreateBitmap(8, 8, 1, 1, bits);
        HBRUSH WINAPI gdi32_CreatePatternBrush(HBITMAP);
        Dots = gdi32_CreatePatternBrush(b);
        gdi32_DeleteObject(b);
        PGDI_OBJ o = GdiObj(Dots);
        if (o) { o->Stock = TRUE; o->Pid = 0; }
    }
    COLORREF ot = gdi32_SetTextColor(dc, 0), ob = gdi32_SetBkColor(dc, 0xFFFFFF);
    HGDIOBJ old = gdi32_SelectObject(dc, Dots);
    LONG w = r->right - r->left, h = r->bottom - r->top;
    gdi32_PatBlt(dc, r->left, r->top, w, 1, 0x5A0049);
    gdi32_PatBlt(dc, r->left, r->bottom - 1, w, 1, 0x5A0049);
    gdi32_PatBlt(dc, r->left, r->top + 1, 1, h - 2, 0x5A0049);
    gdi32_PatBlt(dc, r->right - 1, r->top + 1, 1, h - 2, 0x5A0049);
    gdi32_SelectObject(dc, old);
    gdi32_SetTextColor(dc, ot);
    gdi32_SetBkColor(dc, ob);
    return TRUE;
}

/* a check mark, a dot, an arrow: for buttons, menus and scroll bars */
static VOID Glyph(HDC dc, RECT r, int Kind, COLORREF c)
{
    LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    switch (Kind) {
    case 0: /* check */
        for (int i = 0; i < 3; i++) { Line(dc, cx - 4, cy - 1 + i, cx - 2, cy + 1 + i, c); Line(dc, cx - 2, cy + 1 + i, cx + 3, cy - 4 + i, c); }
        { int x0 = cx - 4, y0 = cy - 1; for (int s = 0; s < 3; s++) for (int t = 0; t < 3; t++) gdi32_SetPixelV(dc, x0 + s, y0 + s + t, c); }
        { int x0 = cx - 2, y0 = cy + 1; for (int s = 0; s < 6; s++) for (int t = 0; t < 3; t++) gdi32_SetPixelV(dc, x0 + s, y0 - s + t, c); }
        break;
    case 1: /* dot */
        for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) if (x * x + y * y <= 5) gdi32_SetPixelV(dc, cx + x, cy + y, c);
        break;
    case 2: case 3: case 4: case 5: { /* arrows: up, down, left, right */
        int n = MAX(2, (MIN(r.right - r.left, r.bottom - r.top) - 4) / 3);
        for (int i = 0; i < n; i++) {
            switch (Kind) {
            case 2: Line(dc, cx - i, cy - n / 2 + i, cx + i, cy - n / 2 + i, c); break;
            case 3: Line(dc, cx - i, cy + n / 2 - i, cx + i, cy + n / 2 - i, c); break;
            case 4: Line(dc, cx - n / 2 + i, cy - i, cx - n / 2 + i, cy + i, c); break;
            case 5: Line(dc, cx + n / 2 - i, cy - i, cx + n / 2 - i, cy + i, c); break;
            }
        }
        break;
    }
    }
}

BOOL WINAPI user32_DrawFrameControl(HDC dc, LPRECT rp, UINT Type, UINT State)
{
    if (!rp) return FALSE;
    RECT r = *rp;
    HBRUSH WINAPI user32_GetSysColorBrush(int);
    BOOLEAN pushed = (State & 0x200) != 0, checked = (State & 0x400) != 0, inactive = (State & 0x100) != 0, flat = (State & 0x4000) != 0;
    COLORREF fg = inactive ? W32SysColor(17) : W32SysColor(18);
    switch (Type) {
    case 4: /* DFC_BUTTON */
        switch (State & 0x1F) {
        case 0x10: /* DFCS_BUTTONPUSH */
            user32_FillRect(dc, &r, user32_GetSysColorBrush(15));
            W32DrawFrameEdge(dc, r, (pushed || checked) ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | (flat ? BF_FLAT : 0));
            return TRUE;
        case 0: case 1: case 2: case 3: { /* checkboxes */
            LONG s = MIN(r.right - r.left, r.bottom - r.top);
            RECT b = { r.left, r.top, r.left + s, r.top + s };
            user32_FillRect(dc, &b, user32_GetSysColorBrush(pushed || inactive ? 15 : 5));
            W32DrawFrameEdge(dc, b, EDGE_SUNKEN, BF_RECT | (flat ? BF_FLAT : 0));
            if (checked) Glyph(dc, b, 0, fg);
            return TRUE;
        }
        case 4: case 8: case 0x0C: { /* radio buttons */
            LONG s = MIN(r.right - r.left, r.bottom - r.top);
            RECT b = { r.left, r.top, r.left + s, r.top + s };
            HBRUSH bg = user32_GetSysColorBrush(pushed || inactive ? 15 : 5);
            HPEN pen = gdi32_CreatePen(PS_SOLID, 1, W32SysColor(16));
            HGDIOBJ op = gdi32_SelectObject(dc, pen), ob = gdi32_SelectObject(dc, bg);
            BOOL WINAPI gdi32_Ellipse(HDC, int, int, int, int);
            gdi32_Ellipse(dc, b.left, b.top, b.right, b.bottom);
            gdi32_SelectObject(dc, op);
            gdi32_SelectObject(dc, ob);
            gdi32_DeleteObject(pen);
            if (checked) Glyph(dc, b, 1, fg);
            return TRUE;
        }
        }
        return TRUE;
    case 3: /* DFC_SCROLL */
        user32_FillRect(dc, &r, user32_GetSysColorBrush(15));
        W32DrawFrameEdge(dc, r, pushed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT | (pushed || flat ? BF_FLAT : 0));
        switch (State & 0x1F) {
        case 0: Glyph(dc, r, 2, fg); break;
        case 1: case 5: Glyph(dc, r, 3, fg); break;
        case 2: Glyph(dc, r, 4, fg); break;
        case 3: Glyph(dc, r, 5, fg); break;
        }
        return TRUE;
    case 2: /* DFC_MENU */
        switch (State & 0x1F) {
        case 0: Glyph(dc, r, 5, fg); break;   /* arrow */
        case 1: Glyph(dc, r, 0, fg); break;   /* check */
        case 2: Glyph(dc, r, 1, fg); break;   /* bullet */
        }
        return TRUE;
    case 1: { /* DFC_CAPTION */
        user32_FillRect(dc, &r, user32_GetSysColorBrush(15));
        W32DrawFrameEdge(dc, r, pushed ? EDGE_SUNKEN : EDGE_RAISED, BF_RECT);
        LONG cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
        switch (State & 0x1F) {
        case 0: for (int i = -3; i <= 3; i++) { gdi32_SetPixelV(dc, cx + i, cy + i, fg); gdi32_SetPixelV(dc, cx + i, cy - i, fg); } break;
        case 1: Line(dc, cx - 4, cy + 3, cx + 3, cy + 3, fg); break;
        case 2: { RECT b = { cx - 4, cy - 4, cx + 4, cy + 4 }; HBRUSH x = gdi32_CreateSolidBrush(fg); user32_FrameRect(dc, &b, x); gdi32_DeleteObject(x); break; }
        default: break;
        }
        return TRUE;
    }
    }
    return FALSE;
}

/* ------------------------------------------------------------ text */
static LONG LineWidth(HDC dc, LPCWSTR s, int n, BOOLEAN Tabs, int TabW)
{
    if (!Tabs) {
        SIZE sz = { 0, 0 };
        /* without the & markers */
        gdi32_GetTextExtentPoint32W(dc, s, n, &sz);
        return sz.cx;
    }
    LONG x = 0;
    int start = 0;
    for (int i = 0; i <= n; i++)
        if (i == n || s[i] == L'\t') {
            SIZE sz = { 0, 0 };
            if (i > start) gdi32_GetTextExtentPoint32W(dc, s + start, i - start, &sz);
            x += sz.cx;
            if (i < n) x = (x / TabW + 1) * TabW;
            start = i + 1;
        }
    return x;
}

/* one line: prefixes removed (positions of underlined letters kept) */
static int StripPrefix(LPCWSTR s, int n, PWCHAR Out, int *Under, BOOLEAN NoPrefix)
{
    int k = 0;
    *Under = -1;
    for (int i = 0; i < n; i++) {
        if (!NoPrefix && s[i] == L'&') {
            if (i + 1 < n && s[i + 1] == L'&') { Out[k++] = L'&'; i++; continue; }
            if (i + 1 < n) *Under = k;
            continue;
        }
        Out[k++] = s[i];
    }
    Out[k] = 0;
    return k;
}

static VOID DrawLine(HDC dc, int x, int y, LPCWSTR s, int n, BOOLEAN Tabs, int TabW, int Under, BOOLEAN HidePrefix)
{
    if (!Tabs) gdi32_ExtTextOutW(dc, x, y, 0, NULL, s, n, NULL);
    else {
        LONG cx = 0;
        int start = 0;
        for (int i = 0; i <= n; i++)
            if (i == n || s[i] == L'\t') {
                if (i > start) gdi32_ExtTextOutW(dc, x + cx, y, 0, NULL, s + start, i - start, NULL);
                SIZE sz = { 0, 0 };
                if (i > start) gdi32_GetTextExtentPoint32W(dc, s + start, i - start, &sz);
                cx += sz.cx;
                if (i < n) cx = (cx / TabW + 1) * TabW;
                start = i + 1;
            }
    }
    if (Under >= 0 && !HidePrefix) {
        SIZE a = { 0, 0 }, b = { 0, 0 };
        if (Under > 0) gdi32_GetTextExtentPoint32W(dc, s, Under, &a);
        gdi32_GetTextExtentPoint32W(dc, s + Under, 1, &b);
        TEXTMETRICW tm;
        gdi32_GetTextMetricsW(dc, &tm);
        Line(dc, x + a.cx, y + tm.tmAscent + 1, x + a.cx + b.cx - 1, y + tm.tmAscent + 1, gdi32_GetTextColor(dc));
    }
}

int W32DrawTextW(HDC dc, LPCWSTR s, int n, LPRECT r, UINT Fmt, PVOID Params)
{
    UNREFERENCED_PARAMETER(Params);
    if (!s || !r) return 0;
    if (n < 0) n = (int)wcslen(s);
    TEXTMETRICW tm;
    gdi32_GetTextMetricsW(dc, &tm);
    LONG lh = tm.tmHeight + ((Fmt & DT_EXTERNALLEADING) ? tm.tmExternalLeading : 0);
    BOOLEAN tabs = (Fmt & DT_EXPANDTABS) != 0;
    int tabW = tm.tmAveCharWidth * ((Fmt & DT_TABSTOP) ? ((Fmt >> 8) & 0xFF) : 8);
    if (tabW <= 0) tabW = tm.tmAveCharWidth * 8;
    BOOLEAN calc = (Fmt & DT_CALCRECT) != 0, single = (Fmt & DT_SINGLELINE) != 0, wrap = (Fmt & DT_WORDBREAK) && !single;
    LONG width = r->right - r->left;
    PWCHAR line = ExAllocatePoolWithTag(NonPagedPool, (n + 8) * sizeof(WCHAR), 'tD23');
    if (!line) return 0;
    /* break into lines */
    typedef struct { int Start, Len; } LN;
    LN *lines = ExAllocatePoolWithTag(NonPagedPool, (n + 2) * sizeof(LN), 'tD23');
    if (!lines) { ExFreePool(line); return 0; }
    int count = 0;
    for (int i = 0; i <= n;) {
        int end = i;
        while (end < n && (single || (s[end] != L'\n' && s[end] != L'\r'))) end++;
        /* the line [i, end): wrap it */
        int ls = i;
        while (TRUE) {
            int le = end;
            if (wrap && ls < end) {
                int under;
                int k = StripPrefix(s + ls, end - ls, line, &under, (Fmt & DT_NOPREFIX) != 0);
                if (LineWidth(dc, line, k, tabs, tabW) > width) {
                    /* the longest run of whole words that fits */
                    int best = -1;
                    for (int j = ls + 1; j <= end; j++) {
                        if (j < end && s[j] != L' ' && s[j - 1] != L' ' && s[j - 1] != L'-') continue;
                        k = StripPrefix(s + ls, j - ls, line, &under, (Fmt & DT_NOPREFIX) != 0);
                        while (k && line[k - 1] == L' ') k--;
                        if (LineWidth(dc, line, k, tabs, tabW) <= width) best = j; else break;
                    }
                    if (best < 0) {
                        /* one word wider than the box: break it (DT_EDITCONTROL) or let it stick out */
                        if (Fmt & DT_EDITCONTROL) {
                            int j = ls + 1;
                            while (j < end) { k = StripPrefix(s + ls, j + 1 - ls, line, &under, TRUE); if (LineWidth(dc, line, k, tabs, tabW) > width) break; j++; }
                            best = j;
                        } else {
                            best = ls + 1;
                            while (best < end && s[best] != L' ') best++;
                        }
                    }
                    le = best;
                }
            }
            lines[count++] = (LN){ ls, le - ls };
            if (le >= end) break;
            ls = le;
            while (ls < end && s[ls] == L' ') ls++;
            if (ls >= end) break;
        }
        if (end >= n) break;
        i = end;
        if (s[i] == L'\r' && i + 1 < n && s[i + 1] == L'\n') i += 2; else i++;
        if (i >= n) { lines[count++] = (LN){ n, 0 }; break; }
    }
    LONG total = count * lh, maxW = 0;
    LONG y = r->top;
    if (single && (Fmt & DT_VCENTER)) y = r->top + ((r->bottom - r->top) - lh) / 2;
    else if (single && (Fmt & DT_BOTTOM)) y = r->bottom - lh;
    int saved = 0;
    if (!calc && !(Fmt & DT_NOCLIP)) { saved = gdi32_SaveDC(dc); gdi32_IntersectClipRect(dc, r->left, r->top, r->right, r->bottom); }
    for (int li = 0; li < count; li++) {
        int under;
        int k = StripPrefix(s + lines[li].Start, lines[li].Len, line, &under, (Fmt & DT_NOPREFIX) != 0);
        if (wrap) while (k && line[k - 1] == L' ') k--;
        LONG w = LineWidth(dc, line, k, tabs, tabW);
        /* ellipsis */
        if ((Fmt & (DT_END_ELLIPSIS | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS)) && w > width && k > 0) {
            while (k > 0) {
                line[k] = 0;
                WCHAR tmp[512];
                int m = MIN(k, 500);
                memcpy(tmp, line, m * sizeof(WCHAR));
                wcscpy(tmp + m, L"...");
                if (LineWidth(dc, tmp, m + 3, tabs, tabW) <= width || m == 0) { memcpy(line, tmp, (m + 4) * sizeof(WCHAR)); k = m + 3; break; }
                k--;
            }
            w = LineWidth(dc, line, k, tabs, tabW);
            if (Fmt & 0x40000 /* DT_MODIFYSTRING */) {}
        }
        maxW = MAX(maxW, w);
        if (!calc) {
            LONG x = r->left;
            if (Fmt & DT_CENTER) x = r->left + (width - w) / 2;
            else if (Fmt & DT_RIGHT) x = r->right - w;
            DrawLine(dc, x, y, line, k, tabs, tabW, under, (Fmt & DT_HIDEPREFIX) != 0);
        }
        y += lh;
    }
    if (saved) gdi32_RestoreDC(dc, saved);
    if (calc) {
        r->right = r->left + (wrap ? MAX(maxW, 0) : maxW);
        if (wrap && maxW > width) r->right = r->left + maxW;
        r->bottom = r->top + total;
    }
    ExFreePool(lines);
    ExFreePool(line);
    return total ? total : lh;
}
int WINAPI user32_DrawTextW(HDC dc, LPCWSTR s, int n, LPRECT r, UINT f) { return W32DrawTextW(dc, s, n, r, f, NULL); }
int WINAPI user32_DrawTextExW(HDC dc, LPWSTR s, int n, LPRECT r, UINT f, PVOID p) { return W32DrawTextW(dc, s, n, r, f, p); }
int WINAPI user32_DrawTextA(HDC dc, LPCSTR s, int n, LPRECT r, UINT f)
{
    if (!s) return 0;
    if (n < 0) n = (int)strlen(s);
    PWCHAR w = ExAllocatePoolWithTag(NonPagedPool, (n + 1) * sizeof(WCHAR), 'tD23');
    if (!w) return 0;
    int k = W32AtoW(w, n + 1, s, n);
    w[k] = 0;
    int r2 = W32DrawTextW(dc, w, k, r, f, NULL);
    ExFreePool(w);
    return r2;
}
int WINAPI user32_DrawTextExA(HDC dc, LPSTR s, int n, LPRECT r, UINT f, PVOID p) { UNREFERENCED_PARAMETER(p); return user32_DrawTextA(dc, s, n, r, f); }

LONG WINAPI user32_TabbedTextOutW(HDC dc, int x, int y, LPCWSTR s, int n, int nt, const INT *tabs, int org)
{
    if (n < 0) n = (int)wcslen(s);
    TEXTMETRICW tm;
    gdi32_GetTextMetricsW(dc, &tm);
    LONG cx = 0;
    int start = 0, ti = 0;
    for (int i = 0; i <= n; i++)
        if (i == n || s[i] == L'\t') {
            SIZE sz = { 0, 0 };
            if (i > start) { gdi32_ExtTextOutW(dc, x + cx, y, 0, NULL, s + start, i - start, NULL); gdi32_GetTextExtentPoint32W(dc, s + start, i - start, &sz); }
            cx += sz.cx;
            if (i < n) {
                LONG step = nt > 0 && tabs ? tabs[MIN(ti, nt - 1)] : tm.tmAveCharWidth * 8;
                if (nt > 1 && tabs && ti < nt) { cx = MAX(cx + 1, tabs[ti] - (x - org)); ti++; }
                else cx = step > 0 ? ((cx + x - org) / step + 1) * step - (x - org) : cx;
            }
            start = i + 1;
        }
    return MAKELONG(cx, tm.tmHeight);
}
LONG WINAPI user32_TabbedTextOutA(HDC dc, int x, int y, LPCSTR s, int n, int nt, const INT *tabs, int org)
{
    if (n < 0) n = (int)strlen(s);
    PWCHAR w = ExAllocatePoolWithTag(NonPagedPool, (n + 1) * sizeof(WCHAR), 'tD23');
    if (!w) return 0;
    int k = W32AtoW(w, n + 1, s, n);
    LONG r = user32_TabbedTextOutW(dc, x, y, w, k, nt, tabs, org);
    ExFreePool(w);
    return r;
}
DWORD WINAPI user32_GetTabbedTextExtentW(HDC dc, LPCWSTR s, int n, int nt, const INT *tabs)
{
    if (n < 0) n = (int)wcslen(s);
    TEXTMETRICW tm;
    gdi32_GetTextMetricsW(dc, &tm);
    LONG cx = 0;
    int start = 0, ti = 0;
    for (int i = 0; i <= n; i++)
        if (i == n || s[i] == L'\t') {
            SIZE sz = { 0, 0 };
            if (i > start) gdi32_GetTextExtentPoint32W(dc, s + start, i - start, &sz);
            cx += sz.cx;
            if (i < n) {
                if (nt > 1 && tabs && ti < nt) cx = MAX(cx + 1, tabs[ti++]);
                else { LONG step = nt == 1 && tabs ? tabs[0] : tm.tmAveCharWidth * 8; cx = step > 0 ? (cx / step + 1) * step : cx; }
            }
            start = i + 1;
        }
    return MAKELONG(cx, tm.tmHeight);
}
DWORD WINAPI user32_GetTabbedTextExtentA(HDC dc, LPCSTR s, int n, int nt, const INT *tabs)
{
    if (n < 0) n = (int)strlen(s);
    PWCHAR w = ExAllocatePoolWithTag(NonPagedPool, (n + 1) * sizeof(WCHAR), 'tD23');
    if (!w) return 0;
    int k = W32AtoW(w, n + 1, s, n);
    DWORD r = user32_GetTabbedTextExtentW(dc, w, k, nt, tabs);
    ExFreePool(w);
    return r;
}

/* DrawState / GrayString: grayed text and pictures */
typedef BOOL (CALLBACK *DRAWSTATEPROC)(HDC, LPARAM, WPARAM, int, int);
BOOL WINAPI user32_DrawStateW(HDC dc, HBRUSH br, DRAWSTATEPROC fn, LPARAM lp, WPARAM wp, int x, int y, int cx, int cy, UINT Flags)
{
    UNREFERENCED_PARAMETER(br);
    UINT kind = Flags & 0xF;
    BOOLEAN disabled = (Flags & 0x20) != 0;      /* DSS_DISABLED */
    switch (kind) {
    case 1: case 2: { /* DST_TEXT, DST_PREFIXTEXT */
        LPCWSTR s = (LPCWSTR)lp;
        int n = wp ? (int)wp : (int)wcslen(s);
        RECT r = { x, y, x + (cx ? cx : 4000), y + (cy ? cy : 4000) };
        UINT f = kind == 1 ? DT_NOPREFIX : 0;
        int bk = gdi32_SetBkMode(dc, TRANSPARENT);
        if (disabled) {
            COLORREF old = gdi32_SetTextColor(dc, W32SysColor(20));
            RECT r2 = { r.left + 1, r.top + 1, r.right + 1, r.bottom + 1 };
            W32DrawTextW(dc, s, n, &r2, f, NULL);
            gdi32_SetTextColor(dc, W32SysColor(16));
            W32DrawTextW(dc, s, n, &r, f, NULL);
            gdi32_SetTextColor(dc, old);
        } else W32DrawTextW(dc, s, n, &r, f, NULL);
        gdi32_SetBkMode(dc, bk);
        return TRUE;
    }
    case 3: /* DST_ICON */
        W32DrawIcon(dc, x, y, (HICON)lp, cx, cy);
        return TRUE;
    case 4: { /* DST_BITMAP */
        HDC mem = gdi32_CreateCompatibleDC(dc);
        HGDIOBJ old = gdi32_SelectObject(mem, (HBITMAP)lp);
        BITMAP bm;
        gdi32_GetObjectW((HBITMAP)lp, sizeof(bm), &bm);
        gdi32_BitBlt(dc, x, y, cx ? cx : bm.bmWidth, cy ? cy : bm.bmHeight, mem, 0, 0, SRCCOPY);
        gdi32_SelectObject(mem, old);
        gdi32_DeleteDC(mem);
        return TRUE;
    }
    case 0: /* DST_COMPLEX */
        return fn ? fn(dc, lp, wp, cx, cy) : FALSE;
    }
    return FALSE;
}
BOOL WINAPI user32_DrawStateA(HDC dc, HBRUSH br, DRAWSTATEPROC fn, LPARAM lp, WPARAM wp, int x, int y, int cx, int cy, UINT Flags)
{
    UINT kind = Flags & 0xF;
    if ((kind == 1 || kind == 2) && lp) {
        PWCHAR w = W32DupAtoW((LPCSTR)lp);
        BOOL r = user32_DrawStateW(dc, br, fn, (LPARAM)w, wp, x, y, cx, cy, Flags);
        W32Free(w);
        return r;
    }
    return user32_DrawStateW(dc, br, fn, lp, wp, x, y, cx, cy, Flags);
}
BOOL WINAPI user32_GrayStringW(HDC dc, HBRUSH br, PVOID fn, LPARAM lp, int n, int x, int y, int cx, int cy)
{
    UNREFERENCED_PARAMETER(br);
    if (fn) return ((BOOL (CALLBACK *)(HDC, LPARAM, int))fn)(dc, lp, n);
    COLORREF old = gdi32_SetTextColor(dc, W32SysColor(17));
    gdi32_ExtTextOutW(dc, x, y, 0, NULL, (LPCWSTR)lp, n ? n : (int)wcslen((LPCWSTR)lp), NULL);
    gdi32_SetTextColor(dc, old);
    UNREFERENCED_PARAMETER(cx); UNREFERENCED_PARAMETER(cy);
    return TRUE;
}
BOOL WINAPI user32_GrayStringA(HDC dc, HBRUSH br, PVOID fn, LPARAM lp, int n, int x, int y, int cx, int cy)
{
    if (fn) return ((BOOL (CALLBACK *)(HDC, LPARAM, int))fn)(dc, lp, n);
    PWCHAR w = W32DupAtoW((LPCSTR)lp);
    BOOL r = user32_GrayStringW(dc, br, NULL, (LPARAM)w, w ? (int)wcslen(w) : 0, x, y, cx, cy);
    W32Free(w);
    return r;
}
BOOL WINAPI user32_DrawCaption(HWND h, HDC dc, const RECT *r, UINT f)
{
    UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f);
    HBRUSH b = gdi32_CreateSolidBrush(W32SysColor(2));
    user32_FillRect(dc, r, b);
    gdi32_DeleteObject(b);
    return TRUE;
}
BOOL WINAPI user32_DrawAnimatedRects(HWND h, int a, const RECT *f, const RECT *t) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(t); return TRUE; }
int WINAPI user32_GetWindowRgn(HWND h, HRGN r) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(r); return 0; }
int WINAPI user32_SetWindowRgn(HWND h, HRGN r, BOOL redraw) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(redraw); if (r) gdi32_DeleteObject(r); return 1; }
BOOL WINAPI user32_SetLayeredWindowAttributes(HWND h, COLORREF c, BYTE a, DWORD f) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(f); return TRUE; }
BOOL WINAPI user32_UpdateLayeredWindow(HWND h, HDC d, POINT *p, SIZE *s, HDC sd, POINT *sp, COLORREF k, PVOID b, DWORD f) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(d); UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(s); UNREFERENCED_PARAMETER(sd); UNREFERENCED_PARAMETER(sp); UNREFERENCED_PARAMETER(k); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(f); return TRUE; }

/* ------------------------------------------------------------ rectangles */
BOOL WINAPI user32_SetRect(LPRECT r, int l, int t, int rr, int b) { if (!r) return FALSE; *r = (RECT){ l, t, rr, b }; return TRUE; }
BOOL WINAPI user32_SetRectEmpty(LPRECT r) { if (!r) return FALSE; *r = (RECT){ 0, 0, 0, 0 }; return TRUE; }
BOOL WINAPI user32_CopyRect(LPRECT d, const RECT *s) { if (!d || !s) return FALSE; *d = *s; return TRUE; }
BOOL WINAPI user32_InflateRect(LPRECT r, int x, int y) { if (!r) return FALSE; r->left -= x; r->right += x; r->top -= y; r->bottom += y; return TRUE; }
BOOL WINAPI user32_OffsetRect(LPRECT r, int x, int y) { if (!r) return FALSE; r->left += x; r->right += x; r->top += y; r->bottom += y; return TRUE; }
BOOL WINAPI user32_IsRectEmpty(const RECT *r) { return !r || r->right <= r->left || r->bottom <= r->top; }
BOOL WINAPI user32_EqualRect(const RECT *a, const RECT *b) { return a && b && !memcmp(a, b, sizeof(RECT)); }
BOOL WINAPI user32_PtInRect(const RECT *r, POINT p) { return r && PtInRect(r, p.x, p.y); }
BOOL WINAPI user32_IntersectRect(LPRECT d, const RECT *a, const RECT *b)
{
    if (!d || !a || !b) return FALSE;
    if (!IntersectRect(d, a, b)) { *d = (RECT){ 0, 0, 0, 0 }; return FALSE; }
    return TRUE;
}
BOOL WINAPI user32_UnionRect(LPRECT d, const RECT *a, const RECT *b)
{
    if (!d || !a || !b) return FALSE;
    BOOLEAN ea = RectEmpty(a), eb = RectEmpty(b);
    if (ea && eb) { *d = (RECT){ 0, 0, 0, 0 }; return FALSE; }
    if (ea) { *d = *b; return TRUE; }
    if (eb) { *d = *a; return TRUE; }
    *d = (RECT){ MIN(a->left, b->left), MIN(a->top, b->top), MAX(a->right, b->right), MAX(a->bottom, b->bottom) };
    return TRUE;
}
BOOL WINAPI user32_SubtractRect(LPRECT d, const RECT *a, const RECT *b)
{
    if (!d || !a || !b) return FALSE;
    *d = *a;
    RECT x;
    if (!IntersectRect(&x, a, b)) return !RectEmpty(d);
    if (x.top == a->top && x.bottom == a->bottom) {
        if (x.left == a->left) d->left = x.right;
        else if (x.right == a->right) d->right = x.left;
    } else if (x.left == a->left && x.right == a->right) {
        if (x.top == a->top) d->top = x.bottom;
        else if (x.bottom == a->bottom) d->bottom = x.top;
    }
    if (RectEmpty(d)) { *d = (RECT){ 0, 0, 0, 0 }; return FALSE; }
    return TRUE;
}

/* ------------------------------------------------------------ sounds */
static VOID PlayOnDesktop(PVOID Ctx) { ShPlaySound((SH_SOUND)(ULONG_PTR)Ctx); }
BOOL WINAPI user32_MessageBeep(UINT Type)
{
    SH_SOUND s = SND_DING;
    switch (Type & 0xF0) {
    case 0x10: s = SND_CRITICAL; break;
    case 0x20: s = SND_QUESTION; break;
    case 0x30: s = SND_EXCLAIM; break;
    case 0x40: s = SND_ASTERISK; break;
    }
    W32OnDesktopAsync(PlayOnDesktop, (PVOID)(ULONG_PTR)s);
    return TRUE;
}

/* ------------------------------------------------------------ wsprintf and character functions */
int WINAPIV user32_wsprintfW(LPWSTR Out, LPCWSTR Fmt, ...)
{
    va_list ap;
    va_start(ap, Fmt);
    int r = W32FormatV(Out, NULL, 1024, TRUE, Fmt, ap, TRUE);
    va_end(ap);
    return r;
}
int WINAPIV user32_wsprintfA(LPSTR Out, LPCSTR Fmt, ...)
{
    va_list ap;
    va_start(ap, Fmt);
    int r = W32FormatV(NULL, Out, 1024, FALSE, Fmt, ap, TRUE);
    va_end(ap);
    return r;
}
int WINAPI user32_wvsprintfW(LPWSTR Out, LPCWSTR Fmt, va_list ap) { return W32FormatV(Out, NULL, 1024, TRUE, Fmt, ap, TRUE); }
int WINAPI user32_wvsprintfA(LPSTR Out, LPCSTR Fmt, va_list ap) { return W32FormatV(NULL, Out, 1024, FALSE, Fmt, ap, TRUE); }

LPWSTR WINAPI user32_CharUpperW(LPWSTR s)
{
    if ((ULONG_PTR)s < 0x10000) return (LPWSTR)(ULONG_PTR)W32Upper((WCHAR)(ULONG_PTR)s);
    for (PWCHAR p = s; *p; p++) *p = W32Upper(*p);
    return s;
}
LPWSTR WINAPI user32_CharLowerW(LPWSTR s)
{
    if ((ULONG_PTR)s < 0x10000) return (LPWSTR)(ULONG_PTR)W32Lower((WCHAR)(ULONG_PTR)s);
    for (PWCHAR p = s; *p; p++) *p = W32Lower(*p);
    return s;
}
static CHAR UpA(CHAR c) { WCHAR w = CharAtoW((UCHAR)c); return (CHAR)CharWtoA(W32Upper(w)); }
static CHAR LowA(CHAR c) { WCHAR w = CharAtoW((UCHAR)c); return (CHAR)CharWtoA(W32Lower(w)); }
LPSTR WINAPI user32_CharUpperA(LPSTR s)
{
    if ((ULONG_PTR)s < 0x10000) return (LPSTR)(ULONG_PTR)(UCHAR)UpA((CHAR)(ULONG_PTR)s);
    for (PCHAR p = s; *p; p++) *p = UpA(*p);
    return s;
}
LPSTR WINAPI user32_CharLowerA(LPSTR s)
{
    if ((ULONG_PTR)s < 0x10000) return (LPSTR)(ULONG_PTR)(UCHAR)LowA((CHAR)(ULONG_PTR)s);
    for (PCHAR p = s; *p; p++) *p = LowA(*p);
    return s;
}
DWORD WINAPI user32_CharUpperBuffW(LPWSTR s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = W32Upper(s[i]); return n; }
DWORD WINAPI user32_CharLowerBuffW(LPWSTR s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = W32Lower(s[i]); return n; }
DWORD WINAPI user32_CharUpperBuffA(LPSTR s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = UpA(s[i]); return n; }
DWORD WINAPI user32_CharLowerBuffA(LPSTR s, DWORD n) { for (DWORD i = 0; i < n; i++) s[i] = LowA(s[i]); return n; }
LPWSTR WINAPI user32_CharNextW(LPCWSTR s) { return (LPWSTR)(*s ? s + 1 : s); }
LPSTR WINAPI user32_CharNextA(LPCSTR s) { return (LPSTR)(*s ? s + 1 : s); }
LPSTR WINAPI user32_CharNextExA(WORD cp, LPCSTR s, DWORD f) { UNREFERENCED_PARAMETER(cp); UNREFERENCED_PARAMETER(f); return (LPSTR)(*s ? s + 1 : s); }
LPWSTR WINAPI user32_CharPrevW(LPCWSTR start, LPCWSTR s) { return (LPWSTR)(s > start ? s - 1 : start); }
LPSTR WINAPI user32_CharPrevA(LPCSTR start, LPCSTR s) { return (LPSTR)(s > start ? s - 1 : start); }
LPSTR WINAPI user32_CharPrevExA(WORD cp, LPCSTR start, LPCSTR s, DWORD f) { UNREFERENCED_PARAMETER(cp); UNREFERENCED_PARAMETER(f); return (LPSTR)(s > start ? s - 1 : start); }
static BOOLEAN IsAlphaW(WCHAR c) { return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7); }
BOOL WINAPI user32_IsCharAlphaW(WCHAR c) { return IsAlphaW(c); }
BOOL WINAPI user32_IsCharAlphaNumericW(WCHAR c) { return IsAlphaW(c) || (c >= L'0' && c <= L'9'); }
BOOL WINAPI user32_IsCharUpperW(WCHAR c) { return IsAlphaW(c) && W32Lower(c) != c; }
BOOL WINAPI user32_IsCharLowerW(WCHAR c) { return IsAlphaW(c) && W32Upper(c) != c; }
BOOL WINAPI user32_IsCharAlphaA(CHAR c) { return IsAlphaW(CharAtoW((UCHAR)c)); }
BOOL WINAPI user32_IsCharAlphaNumericA(CHAR c) { WCHAR w = CharAtoW((UCHAR)c); return IsAlphaW(w) || (w >= L'0' && w <= L'9'); }
BOOL WINAPI user32_IsCharUpperA(CHAR c) { return user32_IsCharUpperW(CharAtoW((UCHAR)c)); }
BOOL WINAPI user32_IsCharLowerA(CHAR c) { return user32_IsCharLowerW(CharAtoW((UCHAR)c)); }
/* the OEM code page is taken as the ANSI one */
BOOL WINAPI user32_CharToOemA(LPCSTR s, LPSTR d) { if (s != d) strcpy(d, s); return TRUE; }
BOOL WINAPI user32_OemToCharA(LPCSTR s, LPSTR d) { if (s != d) strcpy(d, s); return TRUE; }
BOOL WINAPI user32_CharToOemBuffA(LPCSTR s, LPSTR d, DWORD n) { if (s != d) memmove(d, s, n); return TRUE; }
BOOL WINAPI user32_OemToCharBuffA(LPCSTR s, LPSTR d, DWORD n) { if (s != d) memmove(d, s, n); return TRUE; }
BOOL WINAPI user32_CharToOemW(LPCWSTR s, LPSTR d) { W32WtoA(d, 0x7FFFFFFF, s, -1); return TRUE; }
BOOL WINAPI user32_OemToCharW(LPCSTR s, LPWSTR d) { W32AtoW(d, 0x7FFFFFFF, s, -1); return TRUE; }
BOOL WINAPI user32_CharToOemBuffW(LPCWSTR s, LPSTR d, DWORD n) { W32WtoA(d, n, s, n); return TRUE; }
BOOL WINAPI user32_OemToCharBuffW(LPCSTR s, LPWSTR d, DWORD n) { W32AtoW(d, n, s, n); return TRUE; }

/* ------------------------------------------------------------ odds and ends */
BOOL WINAPI user32_ExitWindowsEx(UINT f, DWORD r) { UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(r); W32SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
BOOL WINAPI user32_WinHelpW(HWND h, LPCWSTR f, UINT c, ULONG_PTR d) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(d); return TRUE; }
BOOL WINAPI user32_WinHelpA(HWND h, LPCSTR f, UINT c, ULONG_PTR d) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(c); UNREFERENCED_PARAMETER(d); return TRUE; }
HANDLE WINAPI user32_GetProcessWindowStation(VOID) { return (HANDLE)0x5754; }
HANDLE WINAPI user32_GetThreadDesktop(DWORD t) { UNREFERENCED_PARAMETER(t); return (HANDLE)0x4454; }
HANDLE WINAPI user32_OpenInputDesktop(DWORD f, BOOL i, DWORD a) { UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(i); UNREFERENCED_PARAMETER(a); return (HANDLE)0x4454; }
HANDLE WINAPI user32_OpenDesktopW(LPCWSTR n, DWORD f, BOOL i, DWORD a) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(i); UNREFERENCED_PARAMETER(a); return (HANDLE)0x4454; }
HANDLE WINAPI user32_OpenDesktopA(LPCSTR n, DWORD f, BOOL i, DWORD a) { UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(f); UNREFERENCED_PARAMETER(i); UNREFERENCED_PARAMETER(a); return (HANDLE)0x4454; }
BOOL WINAPI user32_CloseDesktop(HANDLE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI user32_SwitchDesktop(HANDLE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI user32_SetThreadDesktop(HANDLE h) { UNREFERENCED_PARAMETER(h); return TRUE; }
BOOL WINAPI user32_GetUserObjectInformationW(HANDLE h, int i, PVOID p, DWORD n, LPDWORD need)
{
    UNREFERENCED_PARAMETER(h);
    if (i == 1 && p && n >= 12) { ((DWORD *)p)[0] = 0; ((DWORD *)p)[1] = 0; ((DWORD *)p)[2] = 1; if (need) *need = 12; return TRUE; }   /* UOI_FLAGS: WSF_VISIBLE */
    if (i == 2 && p && n >= 16) { wcscpy(p, L"WinSta0"); if (need) *need = 16; return TRUE; }
    if (need) *need = 16;
    return FALSE;
}
BOOL WINAPI user32_GetUserObjectInformationA(HANDLE h, int i, PVOID p, DWORD n, LPDWORD need)
{
    if (i == 2 && p && n >= 8) { strcpy(p, "WinSta0"); if (need) *need = 8; return TRUE; }
    return user32_GetUserObjectInformationW(h, i, p, n, need);
}
BOOL WINAPI user32_AttachThreadInput(DWORD a, DWORD b, BOOL f) { UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(f); return TRUE; }
BOOL WINAPI user32_IsHungAppWindow(HWND h) { UNREFERENCED_PARAMETER(h); return FALSE; }
BOOL WINAPI user32_GetGUIThreadInfo(DWORD t, PVOID gi)
{
    UNREFERENCED_PARAMETER(t);
    if (!gi) return FALSE;
    PW32_THREAD th = W32CurrentThread();
    memset((PUCHAR)gi + 4, 0, 44);
    if (th) { ((HWND *)gi)[2] = th->Active; ((HWND *)gi)[3] = th->Focus; ((HWND *)gi)[4] = th->Capture; }
    return TRUE;
}
BOOL WINAPI user32_RegisterHotKey(HWND h, int id, UINT m, UINT vk) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(id); UNREFERENCED_PARAMETER(m); UNREFERENCED_PARAMETER(vk); return TRUE; }
BOOL WINAPI user32_UnregisterHotKey(HWND h, int id) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(id); return TRUE; }
DWORD WINAPI user32_GetSysColorBrush_dummy(VOID) { return 0; }
BOOL WINAPI user32_IsGUIThread(BOOL c) { UNREFERENCED_PARAMETER(c); return TRUE; }
DWORD WINAPI user32_GetGuiResources(HANDLE p, DWORD f) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(f); return 0; }
BOOL WINAPI user32_LockWorkStation(VOID) { return FALSE; }
BOOL WINAPI user32_SetUserObjectInformationW(HANDLE h, int i, PVOID p, DWORD n) { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(i); UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(n); return TRUE; }
UINT WINAPI user32_GetDpiForWindow(HWND h) { UNREFERENCED_PARAMETER(h); return 96; }
UINT WINAPI user32_GetDpiForSystem(VOID) { return 96; }
BOOL WINAPI user32_SetProcessDpiAwarenessContext(HANDLE c) { UNREFERENCED_PARAMETER(c); return TRUE; }
