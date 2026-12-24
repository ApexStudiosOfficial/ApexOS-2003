/*
 * apxinit.c - ApexWin initialization, framebuffer presentation, boot splash
 */
#include "apxwin.h"
extern BOOLEAN ShSetupMode;
extern BOOLEAN ShSetup16;
extern ULONG ShColorDepth, ShDepthOverride;    /* (Apex99: depth.c) */
VOID ShBootPaletteFrom(PSURFACE S, const ULONG *Keep, ULONG NKeep);   /* depth.c: the boot screen's own 16 colours */
VOID ShBootPaletteOff(VOID);
#ifndef SH_PALETTED
#define SH_PALETTED(d) ((d) == 2 || (d) == 16 || (d) == 256)   /* 2, 16 or 256 colours (24 and 32 are bits) */
#endif
ULONG ShReduceColor(ULONG c, LONG X, LONG Y);
extern BOOLEAN ShNightLight;      /* actioncenter.c */

APXW_GLOBALS Apxw;
static volatile BOOLEAN DisplayTakenOver;     /* the display driver switched the screen to memory of its own */

extern VOID DesktopThread(PVOID Context);

/* ------------------------------------------------------------ presentation */

/* ------------------------------------------------------------ colour filters (Milestone 37)
   High contrast: lightness turned over with the hue kept (white pages go black, black text goes
   white, blue stays blue), then the contrast pushed hard, so text stands out on everything, the
   programs' own drawing included. The colour-blindness filters move what one kind of cone can't
   tell apart into colours it can (daltonizing). */
static UCHAR HcCurve[256];
static BOOLEAN HcReady;

static ULONG FilterPixel(ULONG c, ULONG f)
{
    LONG r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    switch (f) {
    case APXW_FILTER_HIGHCONTRAST: {
        if (!HcReady) {
            for (int i = 0; i < 256; i++) { int v = (i - 48) * 255 / (255 - 96); HcCurve[i] = (UCHAR)(v < 0 ? 0 : v > 255 ? 255 : v); }
            HcReady = TRUE;
        }
        LONG mx = MAX(r, MAX(g, b)), mn = MIN(r, MIN(g, b)), k = 255 - mx - mn;
        r = HcCurve[r + k]; g = HcCurve[g + k]; b = HcCurve[b + k];
        break;
    }
    case APXW_FILTER_INVERT: r = 255 - r; g = 255 - g; b = 255 - b; break;
    case APXW_FILTER_GRAY: r = g = b = (77 * r + 150 * g + 29 * b) >> 8; break;
    case APXW_FILTER_GRAYINVERT: r = g = b = 255 - ((77 * r + 150 * g + 29 * b) >> 8); break;
    case APXW_FILTER_DEUTERANOPIA: case APXW_FILTER_PROTANOPIA: case APXW_FILTER_TRITANOPIA: {
        /* what that eye sees (Machado-style matrices, x1000), and the difference shifted into the channels it can see */
        static const SHORT sim[3][9] = {
            { 367, 861, -228, 280, 673, 47, -12, 43, 969 },          /* deuteranopia */
            { 152, 1053, -205, 115, 786, 99, -4, -48, 1052 },        /* protanopia */
            { 1256, -77, -179, -78, 931, 148, 5, 691, 304 } };       /* tritanopia */
        const SHORT *m = sim[f - APXW_FILTER_DEUTERANOPIA];
        LONG sr = (m[0] * r + m[1] * g + m[2] * b) / 1000, sg = (m[3] * r + m[4] * g + m[5] * b) / 1000, sb = (m[6] * r + m[7] * g + m[8] * b) / 1000;
        LONG er = r - sr, eg = g - sg, eb = b - sb;
        if (f == APXW_FILTER_TRITANOPIA) { r += (er * 7 + eg * 7) / 10; g += eb * 7 / 10 / 2; }
        else { g += er * 7 / 10; b += er * 7 / 10 + eg * 7 / 10 / 2; }
        r = CLAMP(r, 0, 255); g = CLAMP(g, 0, 255); b = CLAMP(b, 0, 255);
        break;
    }
    }
    return ((ULONG)r << 16) | ((ULONG)g << 8) | (ULONG)b;
}

static inline ULONG ShadeColor(ULONG c, BOOLEAN night, ULONG filter)
{
    if (filter) c = FilterPixel(c, filter);
    if (night) c = (c & 0xFF0000) | ((((c >> 8) & 255) * 225 >> 8) << 8) | ((c & 255) * 150 >> 8);
    return c;
}

/* display scaling (Milestone 27) and Magnifier (Milestone 37): the desktop is drawn at Width x Height
   and enlarged to the screen as it's shown, F percent, from (OX, OY) - smoothly (bilinear) at in-between
   sizes, pixel for pixel at whole multiples */
static VOID PresentScaled(PSURFACE Src, RECT R, PUCHAR fb, ULONG pitch, BOOLEAN swap, ULONG F, LONG OX, LONG OY)
{
    LONG pw = (LONG)Apxw.Video.Width, ph = (LONG)Apxw.Video.Height;
    LONG x0 = MAX(0, (LONG)((R.left - OX) * (LONG)F / 100) - 1), y0 = MAX(0, (LONG)((R.top - OY) * (LONG)F / 100) - 1);
    LONG x1 = MIN(pw, (LONG)(((R.right - OX) * (LONG)F + 99) / 100) + 1), y1 = MIN(ph, (LONG)(((R.bottom - OY) * (LONG)F + 99) / 100) + 1);
    if (x0 >= x1 || y0 >= y1) return;
    LONG sw = Src->Width, sh = Src->Height;
    BOOLEAN night = ShNightLight, whole = F % 100 == 0;
    ULONG filter = Apxw.Filter;
    for (LONG y = y0; y < y1; y++) {
        PULONG dst = (PULONG)(fb + y * pitch);
        LONG fy = OY * 256 + (LONG)((ULONGLONG)y * 100 * 256 / F) - (whole ? 0 : 128);       /* 8.8 fixed point, pixel centres */
        if (fy < 0) fy = 0;
        LONG sy = MIN(fy >> 8, sh - 1), sy1 = MIN(sy + 1, sh - 1), ty = whole ? 0 : fy & 255;
        PULONG r0 = Src->Bits + sy * Src->Stride, r1 = Src->Bits + sy1 * Src->Stride;
        for (LONG x = x0; x < x1; x++) {
            LONG fx = OX * 256 + (LONG)((ULONGLONG)x * 100 * 256 / F) - (whole ? 0 : 128);
            if (fx < 0) fx = 0;
            LONG sx = MIN(fx >> 8, sw - 1), sx1 = MIN(sx + 1, sw - 1), tx = whole ? 0 : fx & 255;
            ULONG c;
            if (!tx && !ty) c = r0[sx];
            else {
                ULONG a = r0[sx], b = r0[sx1], cc = r1[sx], d = r1[sx1];
                ULONG wa = (256 - tx) * (256 - ty), wb = tx * (256 - ty), wc = (256 - tx) * ty, wd = tx * ty;
                ULONG rr = (((a >> 16) & 255) * wa + ((b >> 16) & 255) * wb + ((cc >> 16) & 255) * wc + ((d >> 16) & 255) * wd) >> 16;
                ULONG gg = (((a >> 8) & 255) * wa + ((b >> 8) & 255) * wb + ((cc >> 8) & 255) * wc + ((d >> 8) & 255) * wd) >> 16;
                ULONG bb = ((a & 255) * wa + (b & 255) * wb + (cc & 255) * wc + (d & 255) * wd) >> 16;
                c = (rr << 16) | (gg << 8) | bb;
            }
            if (night || filter) c = ShadeColor(c, night, filter);
            dst[x] = swap ? (c & 0xFF00FF00) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16) : c;
        }
    }
    VidUpdate(x0, y0, x1 - x0, y1 - y0);
}

VOID ApxwPresent(PSURFACE Src, RECT R)
{
    RECT full = { 0, 0, Apxw.Width, Apxw.Height };
    if (!IntersectRect(&R, &R, &full)) return;
    /* a display driver that took over shows the screen from memory of its own (virtio-gpu: ordinary RAM,
       SVGA: its own mode). What the old screen showed isn't on the new one: show the whole picture again. */
    if (InbvFrameBuffer() != Apxw.Video.FrameBuffer && InbvScreenWidth() == (ULONG)Apxw.Width &&
        InbvScreenHeight() == (ULONG)Apxw.Height && Apxw.Video.BitsPerPixel == 32) {
        Apxw.Video.FrameBuffer = InbvFrameBuffer();
        Apxw.Video.Pitch = InbvScreenPitch();
        R = full;
        DisplayTakenOver = TRUE;
    }
    PUCHAR fb = Apxw.Video.FrameBuffer;
    ULONG pitch = Apxw.Video.Pitch;
    BOOLEAN swap = Apxw.Video.RedPosition == 0 && Apxw.Video.BluePosition == 16;
    if (APXW_MAG_DOCKED && Apxw.Video.BitsPerPixel == 32) {
        /* Apex99's Magnifier, as Windows 2000's: docked along the top, the screen below it as it is */
        LONG dock = APXW_MAG_H, z = (LONG)Apxw.Zoom;
        LONG vw = Apxw.Width * 100 / z, vh = (dock - 4) * 100 / z;
        RECT below = R, view = MakeRect(Apxw.ViewX, Apxw.ViewY, vw, vh), hit;
        if (below.top < dock) below.top = dock;
        Apxw.Zoom = 100;
        if (below.top < below.bottom) ApxwPresent(Src, below);
        Apxw.Zoom = (ULONG)z;
        if (R.top >= dock && !IntersectRect(&hit, &R, &view)) return;
        ULONG depth = ShDepthOverride ? ShDepthOverride : ShColorDepth;
        for (LONG y = 0; y < dock - 4; y++) {
            PULONG dst = (PULONG)(fb + y * pitch);
            LONG sy = MIN(Apxw.ViewY + y * 100 / z, (LONG)Src->Height - 1);
            PULONG src = Src->Bits + sy * Src->Stride;
            for (LONG x = 0; x < Apxw.Width; x++) {
                ULONG c = src[MIN(Apxw.ViewX + x * 100 / z, (LONG)Src->Width - 1)];
                if (SH_PALETTED(depth)) c = ShReduceColor(c, x, y);
                else if (ShNightLight || Apxw.Filter) c = ShadeColor(c, ShNightLight, Apxw.Filter);
                dst[x] = swap ? (c & 0xFF00FF00) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16) : c;
            }
        }
        static const ULONG edge[4] = { 0xFFD4D0C8, 0xFFFFFFFF, 0xFF808080, 0xFF404040 };      /* the dock's raised bottom edge */
        for (LONG k = 0; k < 4; k++) {
            PULONG dst = (PULONG)(fb + (dock - 4 + k) * pitch);
            for (LONG x = 0; x < Apxw.Width; x++) dst[x] = edge[k];
        }
        VidUpdate(0, 0, Apxw.Width, dock);
        return;
    }
    if ((Apxw.Scale > 100 || Apxw.Zoom > 100) && Apxw.Video.BitsPerPixel == 32) {
        ULONG z = Apxw.Zoom > 100 ? Apxw.Zoom : 100;
        PresentScaled(Src, R, fb, pitch, swap, Apxw.Scale * z / 100, z > 100 ? Apxw.ViewX : 0, z > 100 ? Apxw.ViewY : 0);
        return;
    }
    LONG w = R.right - R.left;
    if (Apxw.Video.BitsPerPixel == 32) {
        for (LONG y = R.top; y < R.bottom; y++) {
            PULONG dst = (PULONG)(fb + y * pitch) + R.left;
            PULONG src = Src->Bits + y * Src->Stride + R.left;
            if (SH_PALETTED(ShDepthOverride ? ShDepthOverride : ShColorDepth)) {   /* Apex99's 2, 16 and 256 colours (depth.c) */
                for (LONG x = 0; x < w; x++) {
                    ULONG c = ShReduceColor(src[x], R.left + x, y);
                    dst[x] = swap ? (c & 0xFF00FF00) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16) : c;
                }
            } else if (ShNightLight || Apxw.Filter) {        /* Night light (Milestone 27), colour filters (Milestone 37) */
                BOOLEAN night = ShNightLight;
                ULONG filter = Apxw.Filter;
                for (LONG x = 0; x < w; x++) {
                    ULONG c = ShadeColor(src[x], night, filter);
                    dst[x] = swap ? (c & 0xFF00FF00) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16) : c;
                }
            } else if (!swap) memcpy(dst, src, w * 4);
            else for (LONG x = 0; x < w; x++) {
                ULONG c = src[x];
                dst[x] = (c & 0xFF00FF00) | ((c >> 16) & 0xFF) | ((c & 0xFF) << 16);
            }
        }
    } else {                                    /* 24-bit */
        for (LONG y = R.top; y < R.bottom; y++) {
            PUCHAR dst = fb + y * pitch + R.left * 3;
            PULONG src = Src->Bits + y * Src->Stride + R.left;
            for (LONG x = 0; x < w; x++) {
                ULONG c = src[x];
                dst[0] = swap ? GetR(c) : GetB(c);
                dst[1] = GetG(c);
                dst[2] = swap ? GetB(c) : GetR(c);
                dst += 3;
            }
        }
    }
    VidUpdate(R.left, R.top, R.right - R.left, R.bottom - R.top);
}

/* A full-screen game's frame, scaled straight into the frame buffer: one pass over the screen
   instead of two (into the back buffer, then out of it), which is most of what full screen costs
   besides the game's own drawing. Only for 32-bit screens in the usual byte order; FALSE = the
   caller does it the ordinary way. */
BOOLEAN ApxwPresentScaled(const ULONG *Src, LONG SW, LONG SH)
{
    LONG W = (LONG)Apxw.Video.Width, H = (LONG)Apxw.Video.Height;      /* the screen's own size (display scaling) */
    if (!Src || SW <= 0 || SH <= 0 || Apxw.Video.BitsPerPixel != 32) return FALSE;
    if (InbvFrameBuffer() != Apxw.Video.FrameBuffer) return FALSE;     /* a driver is taking over: the ordinary way */
    if (Apxw.Video.RedPosition == 0 && Apxw.Video.BluePosition == 16) return FALSE;
    PUCHAR fb = Apxw.Video.FrameBuffer;
    ULONG pitch = Apxw.Video.Pitch;
    if (SW == W && SH == H) {
        for (LONG y = 0; y < H; y++) memcpy(fb + y * pitch, Src + y * SW, (SIZE_T)W * 4);
    } else if (SW * 2 == W && SH * 2 == H) {
        /* every pixel twice, every row twice: build a row in fast memory, write it out twice */
        static ULONG row[4096];
        if (W > 4096) return FALSE;
        for (LONG y = 0; y < SH; y++) {
            const ULONG *s = Src + y * SW;
            for (LONG x = 0; x < SW; x++) { ULONG c = s[x] | 0xFF000000u; row[x * 2] = c; row[x * 2 + 1] = c; }
            memcpy(fb + (y * 2) * pitch, row, (SIZE_T)W * 4);
            memcpy(fb + (y * 2 + 1) * pitch, row, (SIZE_T)W * 4);
        }
    } else {
        static LONG xs[4096];
        static ULONG row[4096];
        if (W > 4096) return FALSE;
        for (LONG x = 0; x < W; x++) xs[x] = x * SW / W;
        LONG lastSy = -1;
        for (LONG y = 0; y < H; y++) {
            LONG sy = y * SH / H;
            if (sy != lastSy) {                     /* a new source row: scale it once */
                const ULONG *s = Src + sy * SW;
                for (LONG x = 0; x < W; x++) row[x] = s[xs[x]] | 0xFF000000u;
                lastSy = sy;
            }
            memcpy(fb + y * pitch, row, (SIZE_T)W * 4);
        }
    }
    VidUpdate(0, 0, W, H);
    return TRUE;
}

VOID ApxwPlaySound(PVOID Wave, ULONG Size, ULONG Volume)
{
    if (!Apxw.WaveDevice || !Wave) return;
    AUD_PLAY_REQUEST rq = { Wave, Size, Volume };
    IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_PLAY_WAVE, &rq, sizeof(rq), NULL, 0, NULL);
}

/* ------------------------------------------------------------ display modes */
static PDEVICE_OBJECT VideoDevice(VOID)
{
    static PDEVICE_OBJECT dev;
    if (!dev) IoGetDeviceObjectPointer(L"\\Device\\Video0", &dev);
    return dev;
}

NTSTATUS ApxwQueryModes(VIDEO_MODE_LIST *Out)
{
    PDEVICE_OBJECT dev = VideoDevice();
    if (!dev) return STATUS_NO_SUCH_DEVICE;
    return IoSyncDeviceControl(dev, IOCTL_VIDEO_QUERY_MODES, NULL, 0, Out, sizeof(*Out), NULL);
}

NTSTATUS ApxwSetMode(ULONG Width, ULONG Height)
{
    PDEVICE_OBJECT dev = VideoDevice();
    if (!dev) return STATUS_NO_SUCH_DEVICE;
    ULONG sc = Apxw.Scale ? Apxw.Scale : 100, lw = Width * 100 / sc, lh = Height * 100 / sc;
    PSURFACE back = GdiCreateSurface(lw, lh), scratch = GdiCreateSurface(lw, lh);
    if (!back || !scratch) {
        if (back) GdiFreeSurface(back);
        if (scratch) GdiFreeSurface(scratch);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    VIDEO_MODE m = { (USHORT)Width, (USHORT)Height };
    ExAcquireFastMutex(&Apxw.ScreenLock);
    NTSTATUS st = IoSyncDeviceControl(dev, IOCTL_VIDEO_SET_MODE, &m, sizeof(m), NULL, 0, NULL);
    if (NT_SUCCESS(st)) {
        VIDEO_FRAMEBUFFER_INFO vi;
        if (NT_SUCCESS(IoSyncDeviceControl(dev, IOCTL_VIDEO_QUERY_FRAMEBUFFER, NULL, 0, &vi, sizeof(vi), NULL))) {
            Apxw.Video.FrameBuffer = vi.FrameBuffer;
            Apxw.Video.Width = vi.Width;
            Apxw.Video.Height = vi.Height;
            Apxw.Video.Pitch = vi.Pitch;
        }
        GdiFreeSurface(Apxw.Back);
        GdiFreeSurface(Apxw.Scratch);
        Apxw.Back = back;
        Apxw.Scratch = scratch;
        Apxw.Width = (LONG)lw;
        Apxw.Height = (LONG)lh;
    }
    ExReleaseFastMutex(&Apxw.ScreenLock);
    if (!NT_SUCCESS(st)) { GdiFreeSurface(back); GdiFreeSurface(scratch); }
    return st;
}

NTSTATUS ApxwSetScale(ULONG Percent)
{
    if (Percent < 100 || Percent > 300 || Percent % 25) return STATUS_INVALID_PARAMETER;      /* 100% to 300%, in 25% steps */
    if (Percent != 100 && Apxw.Video.BitsPerPixel != 32) return STATUS_NOT_SUPPORTED;
    ULONG lw = Apxw.Video.Width * 100 / Percent, lh = Apxw.Video.Height * 100 / Percent;
    if (Percent != 100 && (lw < 800 || lh < 600)) return STATUS_NOT_SUPPORTED;   /* like Windows: only scales that leave a usable desktop */
    PSURFACE back = GdiCreateSurface(lw, lh), scratch = GdiCreateSurface(lw, lh);
    if (!back || !scratch) {
        if (back) GdiFreeSurface(back);
        if (scratch) GdiFreeSurface(scratch);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    ExAcquireFastMutex(&Apxw.ScreenLock);
    GdiFreeSurface(Apxw.Back);
    GdiFreeSurface(Apxw.Scratch);
    Apxw.Back = back;
    Apxw.Scratch = scratch;
    Apxw.Scale = Percent;
    Apxw.Width = (LONG)lw;
    Apxw.Height = (LONG)lh;
    ExReleaseFastMutex(&Apxw.ScreenLock);
    DbgPrint("Display: scaling %u%%: the desktop is %ux%u on a %ux%u screen\n", Percent, lw, lh, Apxw.Video.Width, Apxw.Video.Height);
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ init */
NTSTATUS ApxwInitialize(VOID)
{
    BOOT_FRAMEBUFFER *fb = &KeLoaderBlock->Framebuffer;
    if (!fb->PhysicalBase || !InbvIsAvailable() || (fb->BitsPerPixel != 32 && fb->BitsPerPixel != 24))
        return STATUS_NO_SUCH_DEVICE;
    Apxw.Video.FrameBuffer = InbvFrameBuffer();
    Apxw.Video.PhysicalAddress = fb->PhysicalBase;
    Apxw.Video.Width = fb->Width;
    Apxw.Video.Height = fb->Height;
    Apxw.Video.Pitch = fb->Pitch;
    Apxw.Video.BitsPerPixel = fb->BitsPerPixel;
    Apxw.Video.RedPosition = fb->RedPosition;
    Apxw.Video.GreenPosition = fb->GreenPosition;
    Apxw.Video.BluePosition = fb->BluePosition;
    strcpy(Apxw.Video.AdapterName, "VESA compatible display adapter");
    Apxw.Width = fb->Width;
    Apxw.Height = fb->Height;
    Apxw.Scale = 100;
    Apxw.Zoom = 100;

    Apxw.Back = GdiCreateSurface(Apxw.Width, Apxw.Height);
    Apxw.Scratch = GdiCreateSurface(Apxw.Width, Apxw.Height);
    if (!Apxw.Back || !Apxw.Scratch) return STATUS_INSUFFICIENT_RESOURCES;

    Apxw.FontUi = FontLoad("\\APEX\\FONTS\\APXUI.FNT");
    Apxw.FontUiBold = FontLoad("\\APEX\\FONTS\\APXUIB.FNT");
    Apxw.FontDisplay = FontLoad("\\APEX\\FONTS\\APXDISP.FNT");
    Apxw.FontSmall = FontLoad("\\APEX\\FONTS\\APXSMALL.FNT");
    Apxw.FontMono = FontLoad("\\APEX\\FONTS\\APXMONO.FNT");
    Apxw.Cursor = ImgLoad("\\APEX\\CURSORS\\ARROW.AIM");
    Apxw.Orb = ImgLoad("\\APEX\\SYSTEM32\\ORB.AIM");
    Apxw.OrbHot = ImgLoad("\\APEX\\SYSTEM32\\ORBHOT.AIM");
    Apxw.OrbBig = ImgLoad("\\APEX\\SYSTEM32\\ORBBIG.AIM");
    Apxw.Logo = ImgLoad("\\APEX\\SYSTEM32\\LOGO.AIM");
    Apxw.LogoBlack = ImgLoad("\\APEX\\SYSTEM32\\LOGOBLK.AIM");            /* the plain mark (boot screens); older installs: none */
    Apxw.StartupWave = KeFindBootModule("\\APEX\\MEDIA\\STARTUP.WAV", &Apxw.StartupWaveSize);
    Apxw.ClickWave = KeFindBootModule("\\APEX\\MEDIA\\CLICK.WAV", &Apxw.ClickWaveSize);
    if (!Apxw.FontUi || !Apxw.FontUiBold || !Apxw.FontDisplay || !Apxw.FontSmall || !Apxw.Cursor)
        return STATUS_NOT_FOUND;
    ExInitializeFastMutex(&Apxw.ScreenLock);
    DbgPrint("ApexWin: %dx%d, fonts and images loaded\n", Apxw.Width, Apxw.Height);
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------ splash */
static volatile BOOLEAN SplashRunning;
static KEVENT SplashStopped;
static CHAR SplashText[96] = "Starting ApexOS 2003";
static volatile ULONG SplashTextSerial;
static ULONGLONG SplashStartTick;
VOID ShRestoreAtStart(VOID (*Status)(PCSTR));    /* restore.c */
VOID ShCrashReportAtStart(VOID);                 /* crashscreen.c */
static CHAR SplashNote[96];                 /* a line under the boot animation: System Restore, the disk check */

/* System Restore's progress at start-up (restore.c) */
static VOID RestoreStatus(PCSTR Text) { strncpy(SplashNote, Text ? Text : "", sizeof(SplashNote) - 1); }

/* ------------------------------------------------------------ the disk check at start-up (Milestone 38)
   C: that wasn't marked clean (the computer was turned off, or ApexOS stopped), or CHKDSK /F
   scheduled for the next start: checked and repaired before the desktop, like Windows's autochk,
   with the progress under the boot animation and the results in C:\ApexOS\Logs\CHKDSK.LOG. */
static KEVENT CheckDone;
static volatile ULONG CheckPermille;
static IO_CHECK_RESULT CheckResult;
static NTSTATUS CheckStatus;

static VOID CheckThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    CheckStatus = IoCheckVolume('C', &CheckResult);
    KeSetEvent(&CheckDone, 0, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID StartupDiskCheck(VOID)
{
    PVOID flag;
    ULONG size;
    BOOLEAN scheduled = NT_SUCCESS(IoReadWholeFile(IO_CHKDSK_FLAG, &flag, &size));
    if (scheduled) ExFreePool(flag);
    BOOLEAN dirty = IoVolumeWasDirty('C');
    if (!scheduled && !dirty) return;
    DbgPrint("Boot: checking C: (%s)\n", dirty ? "it wasn't shut down properly" : "CHKDSK /F asked for it");
    KeInitializeEvent(&CheckDone, NotificationEvent, FALSE);
    CheckPermille = 0;
    memset(&CheckResult, 0, sizeof(CheckResult));
    CheckResult.Fix = TRUE;
    CheckResult.Permille = &CheckPermille;
    strcpy(SplashNote, "Scanning and repairing drive (C:): 0% complete");
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, CheckThread, NULL, 12, "Chkdsk"))) { SplashNote[0] = 0; return; }
    LARGE_INTEGER step = { .QuadPart = KE_MS_TO_RELATIVE(200) };
    do _snprintf(SplashNote, sizeof(SplashNote), "Scanning and repairing drive (C:): %u%% complete", MIN(CheckPermille, 990u) / 10);
    while (KeWaitForSingleObject(&CheckDone, Executive, KernelMode, FALSE, &step) != STATUS_SUCCESS);
    strcpy(SplashNote, "Scanning and repairing drive (C:): 100% complete");
    KeSleepMs(1200);
    SplashNote[0] = 0;
    if (scheduled) ZwDeleteFile(IO_CHKDSK_FLAG);

    IO_CHECK_RESULT *r = &CheckResult;
    ULONG problems = r->BadEntries + r->CrossLinked + r->BadSizes + r->LostChains + (r->FatsDiffer ? 1 : 0);
    TIME_FIELDS tf;
    memset(&tf, 0, sizeof(tf));
    HalQueryRealTimeClock(&tf);
    PCHAR log = ExAllocatePoolWithTag(PagedPool, 2048, 'kdhC');
    if (log) {
        ULONG n = (ULONG)_snprintf(log, 2048,
            "Checking file system on C: (%04u-%02u-%02u %02u:%02u)\r\nWhy: %s\r\n\r\n%u files and %u folders checked.\r\n"
            "  Directory entries that pointed at nothing:  %u\r\n"
            "  Clusters claimed by two files (cross-links): %u\r\n"
            "  File sizes that didn't match their data:    %u\r\n"
            "  Lost chains freed:                          %u (%u KB)\r\n"
            "  FAT copies that didn't agree:               %s\r\n\r\n%s\r\n%u KB total disk space, %u KB available.\r\n%s%s",
            tf.Year, tf.Month, tf.Day, tf.Hour, tf.Minute,
            dirty ? "C: wasn't shut down properly (the computer was turned off, or ApexOS 2003 stopped)" : "CHKDSK /F was scheduled",
            r->Files, r->Folders, r->BadEntries, r->CrossLinked, r->BadSizes, r->LostChains, r->LostKb,
            r->FatsDiffer ? "repaired" : "no",
            problems ? "ApexOS 2003 found problems and fixed them." : "ApexOS 2003 has scanned the file system and found no problems.",
            r->TotalKb, r->FreeKb, NT_SUCCESS(CheckStatus) ? "" : "\r\n", NT_SUCCESS(CheckStatus) ? "" : "The check couldn't finish.");
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS\\Logs", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        IoWriteWholeFile(L"C:\\ApexOS\\Logs\\CHKDSK.LOG", log, n);
        ExFreePool(log);
    }
    DbgPrint("Boot: disk check done (%08x): %u problem(s) %s\n", CheckStatus, problems, problems ? "fixed" : "");
}

/*
 * The Kid's Toy boot screen of an installed ApexOS, like Windows XP's: black, the ApexOS logo with the
 * edition's name, and under it a framed bar where three blocks glide across, again and again,
 * in the edition's colour. Setup wrote the edition into the boot files (\APEX\EDITION.INI, a
 * boot module: the disk isn't readable yet when this starts).
 */
static ULONG EditionColor(PCSTR Name)
{
    if (!Name) return RGB(48, 110, 230);                        /* no edition: Windows XP's blue */
    if (!_stricmp(Name, "Home")) return RGB(70, 190, 60);
    if (!_stricmp(Name, "Professional")) return RGB(110, 185, 255);
    if (!_stricmp(Name, "Workstation")) return RGB(30, 70, 190);
    if (!_stricmp(Name, "Media Center")) return RGB(0, 160, 160);
    if (!_stricmp(Name, "Server")) return RGB(150, 150, 150);
    if (!_stricmp(Name, "Ultimate")) return RGB(235, 180, 40);
    if (!_stricmp(Name, "Starter")) return RGB(168, 172, 178);         /* Milestone 30; grey since 38 */
    if (!_stricmp(Name, "Enterprise")) return RGB(128, 60, 200);       /* Milestone 38 */
    if (!_stricmp(Name, "Business")) return RGB(72, 74, 82);
    if (!_stricmp(Name, "Embedded")) return RGB(205, 36, 44);
    if (!_stricmp(Name, "Student")) return RGB(250, 250, 252);         /* Milestone 39 */
    if (!_stricmp(Name, "Educator")) return RGB(14, 14, 16);
    return RGB(48, 110, 230);
}

/* a "Key=" line of \APEX\EDITION.INI (Setup's boot module; Personalize rewrites its BootScreen= line) */
static PCSTR BootIni(PCSTR Key, PCHAR Buf, ULONG Size)
{
    ULONG n, kl = (ULONG)strlen(Key);
    PCHAR d = KeFindBootModule("\\APEX\\EDITION.INI", &n);
    if (!d) return NULL;
    for (ULONG i = 0; i + kl < n; i++) {
        if ((i && d[i - 1] != '\n') || _strnicmp(d + i, Key, kl)) continue;
        ULONG k = 0;
        for (ULONG j = i + kl; j < n && d[j] != '\r' && d[j] != '\n' && k + 1 < Size; j++) Buf[k++] = d[j];
        while (k && Buf[k - 1] == ' ') k--;
        Buf[k] = 0;
        return k ? Buf : NULL;
    }
    return NULL;
}
static PCSTR BootEdition(PCHAR Buf, ULONG Size) { return BootIni("Edition=", Buf, Size); }

/* which boot screen: Fluent unless the boot files say otherwise (the order of SCREEN_* in shell.h) */
enum { BS_FLUENT, BS_METRO8, BS_METRO10, BS_AERO, BS_XP, BS_CLASSIC, BS_Y2K, BS_80S };   /* the last two: Apex Plus */
static ULONG BootScreen(VOID)
{
    CHAR b[8];
    PCSTR v = BootIni("BootScreen=", b, sizeof(b));
    return v && v[0] >= '0' && v[0] <= '7' ? (ULONG)(v[0] - '0') : BS_FLUENT;
}

static ULONG Shade(ULONG c, int Pct)                            /* lighter (+) or darker (-) */
{
    LONG r = GetR(c), g = GetG(c), b = GetB(c);
    if (Pct >= 0) { r += (255 - r) * Pct / 100; g += (255 - g) * Pct / 100; b += (255 - b) * Pct / 100; }
    else { r = r * (100 + Pct) / 100; g = g * (100 + Pct) / 100; b = b * (100 + Pct) / 100; }
    return RGB(r, g, b);
}

/*
 * Kid's Toy (redrawn in Milestone 32): XP's calm black screen and its little "working" strip, in
 * ApexOS's own toy-box way - a night-blue glow behind the logo, the edition on an orange tag,
 * and three toy balls (orange, green, blue) rolling and hopping along a rounded track.
 */

static BOOLEAN SplashFlat;                       /* 16 colours: solid colours only */
static VOID ToyBall(PSURFACE s, LONG x, LONG y, LONG d, ULONG Color)
{
    if (SplashFlat) {                           /* a solid ball with a small light spot */
        GdiRoundRect(s, MakeRect(x, y, d, d), d / 2, Color, Color);
        GdiRoundRect(s, MakeRect(x + d / 4, y + 2, d / 3, d / 4), d / 8, RGB(255, 255, 255), RGB(255, 255, 255));
        return;
    }
    GdiRoundRect(s, MakeRect(x + 1, y + 2, d, d), d / 2, ARGB(90, 0, 0, 0), ARGB(40, 0, 0, 0));
    GdiRoundRect(s, MakeRect(x, y, d, d), d / 2, Shade(Color, 35), Shade(Color, -25));
    GdiRoundRect(s, MakeRect(x + d / 4, y + 2, d / 2, d / 3), d / 4, ARGB(150, 255, 255, 255), ARGB(30, 255, 255, 255));
}

static VOID XpSplash(VOID)
{
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height;
    RECT full = { 0, 0, W, H };
    CHAR edBuf[40];
    PCSTR edition = BootEdition(edBuf, sizeof(edBuf));

    BOOLEAN flat = (ShDepthOverride ? ShDepthOverride : ShColorDepth) <= 16;   /* 16 colours: flat colours, nothing to dither */
    SplashFlat = flat;
    GdiFillRect(s, full, RGB(0, 0, 0));
    if (!flat) GdiSoftGlow(s, W / 2, H / 2 - 30, MIN(W, H) / 2, ARGB(70, 20, 50, 130));
    /* the logo and the name; the edition on a tag above the name's end */
    PCSTR name = "ApexOS 2003";
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    LONG orb = 80, nw = FontMeasure(Apxw.FontDisplay, name);
    LONG ew = edition ? FontMeasure(Apxw.FontUiBold, edition) + 22 : 0;
    LONG lw = orb + 16 + nw + (edition ? 10 + ew : 0), lx = W / 2 - lw / 2, ly = H / 2 - 78;
    if (mark) GdiDrawImageScaled(s, mark, MakeRect(lx, ly, orb, orb), 255);
    if (flat) FontDraw(s, Apxw.FontDisplay, lx + orb + 16, ly + 52, name, RGB(255, 255, 255));
    else FontDrawGlow(s, Apxw.FontDisplay, lx + orb + 16, ly + 52, name, RGB(255, 255, 255), ARGB(120, 40, 90, 200));
    if (edition) {
        RECT tag = MakeRect(lx + orb + 16 + nw + 10, ly + 22, ew, 22);
        ULONG ec = EditionColor(edition);                       /* each edition its colour, as XP had */
        if (flat) GdiRoundRect(s, tag, 11, ec, ec);
        else GdiRoundRect(s, tag, 11, Shade(ec, 25), Shade(ec, -20));
        FontDraw(s, Apxw.FontUiBold, tag.left + 11, tag.top + 16, edition, RGB(255, 255, 255));
    }
    /* the track */
    LONG tw = 168, th = 26;
    RECT track = MakeRect(W / 2 - tw / 2, H / 2 + 44, tw, th);
    RECT inner = MakeRect(track.left + 4, track.top + 4, tw - 8, th - 8);
    GdiRoundRect(s, track, th / 2, flat ? RGB(20, 23, 34) : RGB(30, 34, 48), flat ? RGB(20, 23, 34) : RGB(10, 12, 20));
    GdiRoundFrame(s, track, th / 2, RGB(120, 130, 160));
    /* along the bottom: who made it, and the little mark */
    PCSTR copy = "Copyright (C) The ApexOS 2003 Project";
    FontDraw(s, Apxw.FontSmall, 28, H - 26, copy, RGB(120, 124, 136));
    if (Apxw.Logo) GdiDrawImageScaled(s, Apxw.Logo, MakeRect(W - 116, H - 44, 24, 24), 255);    /* the 2003 mark (not the orb) */
    FontDraw(s, Apxw.FontUiBold, W - 88, H - 26, "ApexOS 2003", RGB(150, 154, 168));

    /* the balls in the logo's colours (gold, green, blue) */
    static const ULONG balls[3] = { RGB(0xF9, 0xB8, 0x1E), RGB(0x3D, 0xB0, 0x4A), RGB(0x1E, 0x88, 0xE5) };
    LONG d = inner.bottom - inner.top - 2, gap = 6, run = 3 * (d + gap), span = (inner.right - inner.left) + run;
    /* in 16 colours, the screen's own 16 (as XP's boot screen had): picked from the picture with the balls in it */
    {
        GdiSetClip(s, &inner);
        for (LONG i = 0; i < 3; i++) ToyBall(s, inner.left + 20 + i * (d + gap), inner.top + 1, d, balls[i]);
        static const ULONG keep[4] = { RGB(0x1E, 0x88, 0xE5), RGB(0x3D, 0xB0, 0x4A), RGB(0xF9, 0xB8, 0x1E), RGB(0xEF, 0x45, 0x3A) };
        ShBootPaletteFrom(s, keep, 4);
        GdiSetClip(s, NULL);
        GdiRoundRect(s, track, th / 2, flat ? RGB(20, 23, 34) : RGB(30, 34, 48), flat ? RGB(20, 23, 34) : RGB(10, 12, 20));
        GdiRoundFrame(s, track, th / 2, RGB(120, 130, 160));
    }
    GdiSetClip(s, NULL);
    ApxwPresent(s, full);

    ULONG frame = 0;
    while (SplashRunning) {
        if (DisplayTakenOver || (frame && frame % 15 == 0)) {   /* the whole screen again (see the Setup screen) */
            DisplayTakenOver = FALSE;
            GdiSetClip(s, NULL);
            ApxwPresent(s, full);
        }
        RECT area = track;
        GdiSetClip(s, &area);
        GdiRoundRect(s, track, th / 2, flat ? RGB(20, 23, 34) : RGB(30, 34, 48), flat ? RGB(20, 23, 34) : RGB(10, 12, 20));
        GdiRoundFrame(s, track, th / 2, RGB(120, 130, 160));
        GdiSetClip(s, &inner);
        LONG x0 = inner.left - run + (LONG)((frame * 6 + (ULONG)run + 20) % (ULONG)span);   /* in view from the first frame */
        for (LONG i = 0; i < 3; i++) {
            LONG bx = x0 + i * (d + gap);
            LONG hop = (LONG)(((frame * 3 + (ULONG)i * 40) / 2) % 64);   /* a little hop as they roll */
            LONG up = hop < 32 ? hop * (32 - hop) / 128 : 0;
            ToyBall(s, bx, inner.top + 1 - up, d, balls[i]);
        }
        GdiSetClip(s, NULL);
        ApxwPresent(s, area);
        if (SplashNote[0]) {
            RECT note = MakeRect(0, track.bottom + 40, W, 30);
            GdiFillRect(s, note, RGB(0, 0, 0));
            CHAR t[96];
            strcpy(t, SplashNote);
            LONG nw2 = FontMeasure(Apxw.FontUi, t);
            FontDraw(s, Apxw.FontUi, W / 2 - nw2 / 2, note.top + 18, t, RGB(220, 220, 220));
            ApxwPresent(s, note);
        }
        frame++;
        KeSleepMs(33);
    }
}

PAPXFONT WebFont(UCHAR Family, BOOLEAN Bold, BOOLEAN Italic, LONG Size);   /* weblayout.c: the big type */

/* the big type lives on the disk (\SystemRoot\FONTS\HTML), which may not be there yet when the
   splash starts: it's tried again each time, and the words wait for it (a few seconds at most) */
static PAPXFONT BigFont(LONG Px, BOOLEAN Bold)
{
    WCHAR path[48];
    _snwprintf(path, ARRAYSIZE(path), L"\\SystemRoot\\FONTS\\HTML\\S%c%ld.FNT", Bold ? L'B' : L'R', Px);
    return FontLoadFile(path);
}

/*
 * The boot screens of Milestone 39 (scenes.c has the looks), each ApexOS's own:
 *   Aero        the mark in a glass sphere over Glasswater, its name, a comet gliding along a capsule
 *   Fluent      the mark inside a rounded square that a light keeps tracing, over the Bloom
 *   Metro       on the flat striped colour: the mark and the name on the left, squares lighting in turn
 *   Metro 2015  the mark among the panes of light, a beam running along a line under it
 *   Classic     the pixel mark and name on the dithered slate, the striped band and a status strip
 *   Classic Y2K (Apex Plus) a navy banner with a chrome swoosh, a grey band with a filling bar
 *   Classic 80s (Apex Plus) four colours on black: big pixel letters, LOADING and a block cursor
 * Each draws everything it shows in Draw(); the loop copies the kept background over the part that
 * moves and draws again there.
 */
static PCSTR SplashEdition;

static VOID NoteLine(PSURFACE s, LONG W, LONG Y, ULONG Color)
{
    if (!SplashNote[0]) return;
    CHAR t[96];
    strcpy(t, SplashNote);
    FontDraw(s, Apxw.FontUi, W / 2 - FontMeasure(Apxw.FontUi, t) / 2, Y, t, Color);
}

/* draws the screen as it is Ms into the start; returns the band that moves (drawn every frame) */
static RECT SceneSplashDraw(PSURFACE s, ULONG Style, ULONG Ms)
{
    LONG W = Apxw.Width, H = Apxw.Height, cx = W / 2;
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    ULONG in = MIN(Ms * 255 / 700, 255u);                          /* fading in */
    CHAR full[64];
    _snprintf(full, sizeof(full), "ApexOS 2003%s%s", SplashEdition ? " " : "", SplashEdition ? SplashEdition : "");
    switch (Style) {
    case BS_AERO: {
        SceneDrawBack(s, SCENE_AERO, W, H, 0);
        LONG cy = H / 2 - 80, r = 62;
        ULONG pulse = (ULONG)((GdiSin((LONG)(Ms % 3000) * 1024 / 3000) + 4096) * 255 / 8192);
        SceneAeroSphere(s, cx, cy, r, mark, in, pulse);
        LONG nw = FontMeasure(Apxw.FontDisplay, "ApexOS 2003");
        FontDrawGlow(s, Apxw.FontDisplay, cx - nw / 2, cy + r + 52, "ApexOS 2003", ARGB(in, 240, 250, 255), ARGB(in / 2, 30, 160, 220));
        if (SplashEdition) {
            LONG ew = FontMeasure(Apxw.FontUi, SplashEdition);
            FontDraw(s, Apxw.FontUi, cx - ew / 2, cy + r + 76, SplashEdition, ARGB(in, 150, 220, 235));
        }
        RECT track = MakeRect(cx - 130, cy + r + 104, 260, 10);
        if (Ms > 500) SceneAeroComet(s, track, Ms - 500);
        NoteLine(s, W, track.bottom + 40, RGB(190, 225, 240));
        return MakeRect(0, cy - 2 * r - 40, W, track.bottom + 60 - (cy - 2 * r - 40));
    }
    case BS_FLUENT: {
        SceneDrawBack(s, SCENE_FLUENT, W, H, 0);
        LONG cy = H / 2 - 40, logo = 84;
        if (mark) GdiDrawImageScaled(s, mark, MakeRect(cx - logo / 2, cy - logo / 2, logo, logo), in);
        if (Ms > 400) SceneFluentTracer(s, cx, cy, 156, Ms - 400, RGB(255, 255, 255), TRUE);
        LONG fw = FontMeasure(Apxw.FontUi, full);
        FontDraw(s, Apxw.FontUi, cx - fw / 2, H - 46, full, RGB(200, 204, 216));
        NoteLine(s, W, cy + 130, RGB(230, 232, 240));
        return MakeRect(cx - 100, cy - 100, 200, 250);
    }
    case BS_METRO8: {
        SceneDrawBack(s, SCENE_METRO, W, H, RGB(0, 104, 128));
        LONG x = W * 12 / 100, cy = H / 2 - 30, logo = 76;
        if (mark) GdiDrawImageScaled(s, mark, MakeRect(x, cy - logo / 2, logo, logo), in);
        FontDraw(s, Apxw.FontDisplay, x + logo + 22, cy + 4, "ApexOS 2003", ARGB(in, 255, 255, 255));
        if (SplashEdition) FontDraw(s, Apxw.FontUi, x + logo + 24, cy + 28, SplashEdition, ARGB(in, 200, 235, 240));
        GdiFillRect(s, MakeRect(x, cy + logo / 2 + 22, 3, 40), ARGB(in, 255, 255, 255));            /* an edge to start from */
        if (Ms > 600) SceneMetroMarquee(s, x + 64, cy + logo / 2 + 42, Ms - 600, RGB(255, 255, 255));
        NoteLine(s, W, H - 60, RGB(230, 245, 248));
        return MakeRect(x - 10, cy + logo / 2 + 14, 160, 60);
    }
    default: {                                                      /* Metro 2015 */
        SceneDrawBack(s, SCENE_METRO10, W, H, 0);
        LONG cy = H / 2 - 70, logo = 92;
        GdiSoftGlow(s, cx, cy, logo + 30, ARGB(in / 3, 90, 170, 255));
        if (mark) GdiDrawImageScaled(s, mark, MakeRect(cx - logo / 2, cy - logo / 2, logo, logo), in);
        if (Ms > 500) SceneMetro10Beam(s, cx, cy + logo / 2 + 70, 240, Ms - 500);
        FontDraw(s, Apxw.FontUiBold, 36, H - 34, full, RGB(170, 200, 235));
        NoteLine(s, W, cy + logo / 2 + 120, RGB(210, 225, 245));
        return MakeRect(0, cy + logo / 2 + 50, W, 90);
    }
    }
}

static VOID SceneSplash(ULONG Style)
{
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height;
    RECT full = { 0, 0, W, H };
    ULONGLONG start = KeQueryTickCount();
    ULONG frame = 0;
    while (SplashRunning) {
        ULONG ms = (ULONG)(KeQueryTickCount() - start);
        BOOLEAN whole = frame == 0 || DisplayTakenOver || frame % 45 == 0 || ms < 800;
        DisplayTakenOver = FALSE;
        GdiSetClip(s, NULL);
        RECT band = SceneSplashDraw(s, Style, ms);
        ApxwPresent(s, whole ? full : band);
        frame++;
        KeSleepMs(30);
    }
}

/* Classic: the pixel mark and name on the dithered slate, the striped band, a grey status strip */
static VOID ClassicSplash(VOID)
{
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height, cx = W / 2;
    RECT full = { 0, 0, W, H };
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    GdiSetClip(s, NULL);
    SceneDrawBack(s, SCENE_CLASSIC, W, H, 0);
    LONG cells = 32, blk = H >= 700 ? 5 : 4, ls = cells * blk, ly = H / 2 - ls / 2 - 90;
    ScenePixelImage(s, mark, cx - ls / 2, ly, cells, blk);
    PAPXFONT f = Apxw.FontUiBold;
    LONG sc = 4, nw = ScenePixelWidth(f, "ApexOS 2003", sc);
    ScenePixelText(s, f, cx - nw / 2, ly + ls + 18, "ApexOS 2003", sc, RGB(255, 255, 255), RGB(16, 32, 56));
    if (SplashEdition) {
        LONG ew = ScenePixelWidth(f, SplashEdition, 2);
        ScenePixelText(s, f, cx - ew / 2, ly + ls + 18 + f->LineHeight * sc + 6, SplashEdition, 2, RGB(250, 210, 80), RGB(16, 32, 56));
    }
    RECT stripe = MakeRect(0, H - 58, W, 12), strip = MakeRect(0, H - 46, W, 46);
    GdiFillRect(s, strip, RGB(192, 192, 192));
    SceneBevel(s, strip, TRUE);
    RECT well = MakeRect(10, strip.top + 10, W / 2, 26);
    GdiFillRect(s, well, RGB(192, 192, 192));
    SceneBevel(s, well, FALSE);
    RECT bar = MakeRect(W - 10 - 220, strip.top + 10, 220, 26);
    GdiSetClip(s, NULL);
    ApxwPresent(s, full);
    ULONGLONG start = KeQueryTickCount();
    ULONG frame = 0;
    while (SplashRunning) {
        ULONG ms = (ULONG)(KeQueryTickCount() - start);
        if (DisplayTakenOver || (frame && frame % 45 == 0)) { DisplayTakenOver = FALSE; GdiSetClip(s, NULL); ApxwPresent(s, full); }
        SceneClassicStripe(s, stripe, ms);
        GdiFillRect(s, InflateRectR(well, -2), RGB(192, 192, 192));
        CHAR t[96];
        strcpy(t, SplashNote[0] ? SplashNote : "Starting ApexOS 2003...");
        FontDraw(s, Apxw.FontUi, well.left + 8, well.top + 18, t, RGB(0, 0, 0));
        SceneClassicBlocks(s, bar, ms, RGB(16, 40, 120));
        ApxwPresent(s, MakeRect(0, stripe.top, W, H - stripe.top));
        frame++;
        KeSleepMs(30);
    }
}

/* Classic Y2K (Apex Plus): a navy banner with a chrome swoosh, the name in white; a grey band below
   with "Starting ApexOS..." and a sunken bar that fills with blocks */
static VOID Y2kSplash(VOID)
{
    /* Apex99's boot screen is always in 16 colours (the VGA's own, drawn solid: no gradients, no glows) */
    ShDepthOverride = 16;
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height, cx = W / 2;
    RECT full = { 0, 0, W, H };
    LONG bh = H * 60 / 100;
    GdiSetClip(s, NULL);
    GdiFillRect(s, MakeRect(0, 0, W, bh), RGB(0, 0, 128));
    /* the swoosh: thin curves sweeping up across the banner, in the VGA's blues and white */
    static const ULONG swoosh[5] = { RGB(0, 0, 255), RGB(0, 128, 128), RGB(255, 255, 255), RGB(0, 128, 128), RGB(0, 0, 255) };
    for (int k = 0; k < 5; k++)
        for (LONG x = 0; x < W; x += 2) {
            LONG y = bh - bh / 5 - k * 7 - (LONG)((LONGLONG)bh * 45 / 100 * GdiSin((LONG)(x * 400 / MAX(W, 1)) + 60) / 4096) + k * k;
            GdiFillRect(s, MakeRect(x, y, 2, 1), swoosh[k]);
        }
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    PAPXFONT big = BigFont(H >= 700 ? 48 : 40, TRUE);
    if (!big) big = Apxw.FontDisplay;
    LONG nw = FontMeasure(big, "ApexOS 2003"), lw = 84 + 20 + nw, lx = cx - lw / 2, ly = bh / 2 - 56;
    if (mark) GdiDrawImageScaled(s, mark, MakeRect(lx, ly, 84, 84), 255);
    FontDraw(s, Apxw.FontUi, lx + 106, ly + 6, "ApexSoft", RGB(192, 192, 192));
    FontDraw(s, big, lx + 104, ly + 66, "ApexOS 2003", RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(0, bh, W, 2), RGB(255, 255, 255));
    GdiFillRect(s, MakeRect(0, bh + 2, W, 3), RGB(0, 128, 128));
    GdiFillRect(s, MakeRect(0, bh + 5, W, H - bh - 5), RGB(192, 192, 192));
    PCSTR start = "Starting ApexOS 2003...";
    LONG pw = W * 30 / 100, sw = FontMeasure(Apxw.FontUi, start), gx = cx - (sw + 14 + pw) / 2, gy = bh + (H - bh) / 2 - 20;
    FontDraw(s, Apxw.FontUi, gx, gy + 15, start, RGB(0, 0, 0));
    RECT bar = MakeRect(gx + sw + 14, gy, pw, 20);
    FontDraw(s, Apxw.FontSmall, cx - FontMeasure(Apxw.FontSmall, "Copyright (C) 1983-2003 ApexSoft") / 2, H - 22, "Copyright (C) 1983-2003 ApexSoft", RGB(128, 128, 128));
    ApxwPresent(s, full);
    ULONG frame = 0;
    while (SplashRunning) {
        if (DisplayTakenOver || (frame && frame % 45 == 0)) { DisplayTakenOver = FALSE; GdiSetClip(s, NULL); ApxwPresent(s, full); }
        GdiFillRect(s, bar, RGB(255, 255, 255));
        SceneBevel(s, bar, FALSE);
        RECT in = InflateRectR(bar, -3);
        LONG blk = 8, gap = 2, slots = (in.right - in.left) / (blk + gap), filled = (LONG)(frame / 4) % (slots + 6);
        for (LONG k = 0; k < MIN(filled, slots); k++) GdiFillRect(s, MakeRect(in.left + k * (blk + gap), in.top, blk, in.bottom - in.top), RGB(0, 0, 128));
        ApxwPresent(s, bar);
        if (SplashNote[0]) {
            RECT note = MakeRect(0, bar.bottom + 10, W, 24);
            GdiFillRect(s, note, RGB(192, 192, 192));
            NoteLine(s, W, note.top + 17, RGB(0, 0, 0));
            ApxwPresent(s, note);
        }
        frame++;
        KeSleepMs(33);
    }
    if (!ShSetupMode || !ShSetup16) ShDepthOverride = 0;     /* the desktop in its own depth (the disc's Setup keeps 16: shell.c) */
}

/* Classic 80s (Apex Plus): black, cyan, magenta and white - big pixel letters, a ruled band above and
   below, LOADING with dots and a blinking block cursor */
static VOID EightiesSplash(VOID)
{
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height, cx = W / 2;
    RECT full = { 0, 0, W, H };
    static const ULONG cga[3] = { RGB(85, 255, 255), RGB(255, 85, 255), RGB(255, 255, 255) };
    GdiSetClip(s, NULL);
    GdiFillRect(s, full, RGB(0, 0, 0));
    for (int k = 0; k < 6; k++) {
        GdiFillRect(s, MakeRect(0, 48 + k * 6, W, 3), cga[k % 3]);
        GdiFillRect(s, MakeRect(0, H - 84 + k * 6, W, 3), cga[(k + 1) % 3]);
    }
    PAPXFONT f = Apxw.FontUiBold;
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    LONG cells = 20, blk = 6, ls = cells * blk, ly = H / 2 - 190;
    ScenePixelImage(s, mark, cx - ls / 2, ly, cells, blk);
    LONG sc = H >= 700 ? 6 : 5, nw = ScenePixelWidth(f, "ApexOS 2003", sc);
    ScenePixelText(s, f, cx - nw / 2, ly + ls + 16, "ApexOS 2003", sc, cga[0], cga[1]);
    LONG ty = ly + ls + 16 + f->LineHeight * sc + 10;
    if (SplashEdition) { LONG ew = ScenePixelWidth(f, SplashEdition, 2); ScenePixelText(s, f, cx - ew / 2, ty, SplashEdition, 2, cga[2], 0); }
    PCSTR copy = "(C) The ApexOS 2003 Project";
    ScenePixelText(s, f, cx - ScenePixelWidth(f, copy, 2) / 2, H - 140, copy, 2, cga[2], 0);
    LONG lw = ScenePixelWidth(f, "LOADING....", 3);
    RECT line = MakeRect(cx - lw / 2, ty + 56, lw + 40, f->LineHeight * 3 + 12);
    ApxwPresent(s, full);
    ULONGLONG start = KeQueryTickCount();
    ULONG frame = 0;
    while (SplashRunning) {
        ULONG ms = (ULONG)(KeQueryTickCount() - start);
        if (DisplayTakenOver || (frame && frame % 45 == 0)) { DisplayTakenOver = FALSE; GdiSetClip(s, NULL); ApxwPresent(s, full); }
        GdiFillRect(s, line, RGB(0, 0, 0));
        CHAR t[16];
        ULONG dots = (ms / 400) % 5;
        strcpy(t, "LOADING");
        for (ULONG k = 0; k < dots; k++) strcat(t, ".");
        ScenePixelText(s, f, line.left, line.top, t, 3, cga[2], 0);
        if ((ms / 500) & 1) GdiFillRect(s, MakeRect(line.left + ScenePixelWidth(f, t, 3), line.top + 8, 18, f->LineHeight * 3 - 10), cga[0]);
        ApxwPresent(s, line);
        if (SplashNote[0]) {
            RECT note = MakeRect(0, line.bottom + 14, W, 26);
            GdiFillRect(s, note, RGB(0, 0, 0));
            NoteLine(s, W, note.top + 18, cga[0]);
            ApxwPresent(s, note);
        }
        frame++;
        KeSleepMs(40);
    }
}

/*
 * ApexOS Server's own boot screen, plain like a server's: dark grey, the logo with "ApexOS" and
 * "Server", a thin bar with a block going back and forth, and what's being started under it.
 * Enterprise, Business and Embedded (Milestone 38) have the same plain screen with their own
 * name, the block in their colour.
 */
static VOID ServerSplash(PCSTR Edition, ULONG Block)
{
    PSURFACE s = Apxw.Back;
    LONG W = Apxw.Width, H = Apxw.Height, cx = W / 2;
    RECT full = { 0, 0, W, H };
    PAPXIMAGE mark = Apxw.Logo ? Apxw.Logo : Apxw.OrbBig;
    LONG nw = FontMeasure(Apxw.FontDisplay, "ApexOS 2003"), sw = FontMeasure(Apxw.FontDisplay, Edition);
    LONG lw = 64 + 16 + nw + 12 + sw, lx = cx - lw / 2, ly = H / 2 - 80;
    RECT bar = MakeRect(cx - 150, H / 2 + 20, 300, 8);
    RECT stage = MakeRect(0, bar.top - 4, W, 60);
    GdiSetClip(s, NULL);
    GdiGradientRect(s, full, RGB(28, 30, 34), RGB(12, 13, 15));
    if (mark) GdiDrawImageScaled(s, mark, MakeRect(lx, ly, 64, 64), 255);
    FontDraw(s, Apxw.FontDisplay, lx + 80, ly + 44, "ApexOS 2003", RGB(240, 240, 240));
    FontDraw(s, Apxw.FontDisplay, lx + 80 + nw + 12, ly + 44, Edition, RGB(150, 156, 166));
    GdiFillRect(s, MakeRect(lx, ly + 78, lw, 1), RGB(70, 74, 80));
    ApxwPresent(s, full);
    ULONGLONG start = KeQueryTickCount();
    ULONG frame = 0;
    while (SplashRunning) {
        ULONG ms = (ULONG)(KeQueryTickCount() - start);
        if (DisplayTakenOver || (frame && frame % 15 == 0)) {
            DisplayTakenOver = FALSE;
            GdiSetClip(s, NULL);
            ApxwPresent(s, full);
        }
        GdiSetClip(s, &stage);
        GdiGradientRect(s, full, RGB(28, 30, 34), RGB(12, 13, 15));
        GdiFillRect(s, bar, RGB(40, 43, 48));
        GdiRoundFrame(s, InflateRectR(bar, 1), 0, RGB(84, 88, 96));
        LONG span = bar.right - bar.left - 60, p = (LONG)(ms / 4 % (ULONG)(2 * span));
        if (p > span) p = 2 * span - p;
        GdiFillRect(s, MakeRect(bar.left + p, bar.top, 60, bar.bottom - bar.top), Block);
        CHAR t[96];
        strcpy(t, SplashText);
        LONG tw = FontMeasure(Apxw.FontUi, t);
        FontDraw(s, Apxw.FontUi, cx - tw / 2, bar.bottom + 30, t, RGB(170, 176, 186));
        GdiSetClip(s, NULL);
        ApxwPresent(s, stage);
        frame++;
        KeSleepMs(30);
    }
}

static volatile LONG PreviewStyle = -1;          /* Personalize's Preview of a boot screen (Milestone 39) */
static VOID SplashThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    DbgPrint("Boot: boot screen Kid's Toy\n");
    SplashEdition = NULL;                   /* (one product, no edition under the name) */
    XpSplash();                             /* ApexOS 2003's one boot screen: Kid's Toy, like XP's */
    ShBootPaletteOff();                     /* (16 colours are the VGA's again) */
    if (!ShSetupMode || !ShSetup16) ShDepthOverride = 0;     /* the desktop in its own depth (the boot screen was in 16 colours) */
    KeSetEvent(&SplashStopped, 0, FALSE);
    (void)BootScreen; (void)Y2kSplash; (void)ClassicSplash; (void)EightiesSplash; (void)ServerSplash; (void)SceneSplash; (void)PreviewStyle;
}

/*
 * The Setup boot screen (starting from the disc), like Windows Vista's "Windows is loading
 * files...": a calm dark-blue screen with the orb in the corner, the ApexOS Setup name, a
 * progress bar that fills while the drivers start, a light that sweeps along it, and the
 * driver being started under it. The installed system keeps the spark animation above.
 */
static VOID SetupSplashBackground(PSURFACE S, RECT Clip)
{
    LONG W = Apxw.Width, H = Apxw.Height;
    GdiSetClip(S, &Clip);
    GdiGradientRect(S, MakeRect(0, 0, W, H), RGB(4, 26, 58), RGB(1, 8, 22));
    GdiSoftGlow(S, W / 2, H / 2 - 40, W / 3, ARGB(70, 30, 110, 190));
    /* two soft light ribbons across the bottom, like the Setup background */
    for (LONG x = 0; x < W; x += 2) {
        LONG y1 = H - 150 + 40 * GdiSin(x * 1024 / W) / 4096, y2 = H - 110 + 30 * GdiSin(x * 1024 / W + 300) / 4096;
        GdiFillRect(S, MakeRect(x, y1, 2, 2), ARGB(70, 120, 200, 255));
        GdiFillRect(S, MakeRect(x, y2, 2, 2), ARGB(45, 140, 230, 255));
    }
}

/* Apex99 Setup has no boot screen: the screen stays black (16 colours) until Setup's own screen appears */
static VOID SetupSplashThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ShDepthOverride = 16;
    PSURFACE s = Apxw.Back;
    RECT full = { 0, 0, Apxw.Width, Apxw.Height };
    GdiSetClip(s, NULL);
    GdiFillRect(s, full, RGB(0, 0, 0));
    ApxwPresent(s, full);
    while (SplashRunning) {
        if (DisplayTakenOver) { DisplayTakenOver = FALSE; GdiSetClip(s, NULL); GdiFillRect(s, full, RGB(0, 0, 0)); ApxwPresent(s, full); }
        KeSleepMs(50);
    }
    KeSetEvent(&SplashStopped, 0, FALSE);
    (void)SetupSplashBackground;
}

/* F8 "Show boot messages": the messages are the boot screen; this only answers "stopped" */
static VOID BootLogSplashThread(PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    while (SplashRunning) KeSleepMs(50);
    KeSetEvent(&SplashStopped, 0, FALSE);
}

VOID ApxwStartSplash(VOID)
{
    SplashRunning = TRUE;
    SplashStartTick = KeQueryTickCount();
    KeInitializeEvent(&SplashStopped, NotificationEvent, FALSE);
    BOOLEAN setup = KeHasBootOption("/BOOTMEDIA=CD");          /* the disc starts into Setup */
    if (setup) strcpy(SplashText, "Starting ApexOS 2003 Setup");
    PsCreateSystemThread(NULL, KeHasBootOption("/BOOTLOG") ? BootLogSplashThread : setup ? SetupSplashThread : SplashThread,
                         NULL, 13, "Splash");
}

/* a boot screen shown for Ms milliseconds on the running desktop (the caller draws the desktop again) */
VOID ApxwPreviewSplash(ULONG Style, ULONG Ms)
{
    if (Style > BS_80S) return;
    PreviewStyle = (LONG)Style;
    SplashNote[0] = 0;
    SplashRunning = TRUE;
    KeInitializeEvent(&SplashStopped, NotificationEvent, FALSE);
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, SplashThread, NULL, 13, "Splash preview"))) { SplashRunning = FALSE; PreviewStyle = -1; return; }
    KeSleepMs(Ms);
    SplashRunning = FALSE;
    KeWaitForSingleObject(&SplashStopped, Executive, KernelMode, FALSE, NULL);
    PreviewStyle = -1;
}

VOID ApxwSplashStatus(PCSTR Text)
{
    strncpy(SplashText, Text, sizeof(SplashText) - 1);
    SplashTextSerial++;
    DbgPrint("Boot: %s\n", Text);
    KeSleepMs(140);                             /* let the user read it */
}

VOID ApxwStartDesktop(VOID)
{
    ApxwSplashStatus(KeHasBootOption("/BOOTMEDIA=CD") ? "Starting Setup..." : "Preparing your desktop...");

    PDEVICE_OBJECT dev;
    if (NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Video0", &dev))) {
        VIDEO_FRAMEBUFFER_INFO vi;
        if (NT_SUCCESS(IoSyncDeviceControl(dev, IOCTL_VIDEO_QUERY_FRAMEBUFFER, NULL, 0, &vi, sizeof(vi), NULL))) {
            strcpy(Apxw.Video.AdapterName, vi.AdapterName);
            /* the driver may show the screen from memory of its own (virtio-gpu draws from RAM, not the VBE aperture) */
            if (vi.FrameBuffer && vi.Width == (ULONG)Apxw.Width && vi.Height == (ULONG)Apxw.Height && vi.BitsPerPixel == Apxw.Video.BitsPerPixel) {
                Apxw.Video.FrameBuffer = vi.FrameBuffer;
                Apxw.Video.Pitch = vi.Pitch;
                Apxw.Video.RedPosition = vi.RedPosition;
                Apxw.Video.GreenPosition = vi.GreenPosition;
                Apxw.Video.BluePosition = vi.BluePosition;
            }
        }
    }
    if (NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Wave0", &dev)))
        Apxw.WaveDevice = dev;

    /* an installed system keeps the large files in C:\ApexOS rather than in the boot area */
    PVOID data;
    ULONG size;
    if (!Apxw.StartupWave && NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\MEDIA\\STARTUP.WAV", &data, &size))) {
        Apxw.StartupWave = data;
        Apxw.StartupWaveSize = size;
    }
    if (!Apxw.ClickWave && NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\MEDIA\\CLICK.WAV", &data, &size))) {
        Apxw.ClickWave = data;
        Apxw.ClickWaveSize = size;
    }
    Apxw.Wallpaper = ImgLoadBitmapScaled("\\APEX\\WEB\\AURORA.BMP", Apxw.Width, Apxw.Height);
    if (!Apxw.Wallpaper && NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\WEB\\AURORA.BMP", &data, &size))) {
        Apxw.Wallpaper = ImgDecodeBitmapScaled(data, size, Apxw.Width, Apxw.Height);
        ExFreePool(data);
    }
    if (!Apxw.Wallpaper) {
        Apxw.Wallpaper = GdiCreateSurface(Apxw.Width, Apxw.Height);
        GdiGradientRect(Apxw.Wallpaper, MakeRect(0, 0, Apxw.Width, Apxw.Height), RGB(8, 50, 110), RGB(40, 170, 220));
    }
    Apxw.WallBlur = GdiCreateSurface(Apxw.Width, Apxw.Height);
    GdiBoxBlur(Apxw.WallBlur, Apxw.Wallpaper, 10, 3);

    if (!KeHasBootOption("/BOOTMEDIA=CD")) {
        StartupDiskCheck();
        ShRestoreAtStart(RestoreStatus);       /* System Restore asked to put a restore point back (Milestone 27) */
        ShCrashReportAtStart();                /* the last stop's crash record */
    }

    ULONGLONG elapsed = KeQueryTickCount() - SplashStartTick;
    if (elapsed < 3400 && !KeHasBootOption("/BOOTMEDIA=CD")) KeSleepMs((ULONG)(3400 - elapsed));   /* let the boot screen show (Setup has none) */
    { extern BOOLEAN KdBootLogOn; KdBootLogOn = FALSE; }         /* the desktop takes the screen */
    SplashRunning = FALSE;
    KeWaitForSingleObject(&SplashStopped, Executive, KernelMode, FALSE, NULL);
    if (!KeHasBootOption("/BOOTMEDIA=CD")) {
        /* like Windows XP: the boot screen cuts to black for a moment, and the Welcome screen
           fades in from the black (the desktop thread fades from Scratch, a copy of this) */
        GdiSetClip(Apxw.Back, NULL);
        GdiFillRect(Apxw.Back, MakeRect(0, 0, Apxw.Width, Apxw.Height), RGB(0, 0, 0));
        ApxwPresent(Apxw.Back, MakeRect(0, 0, Apxw.Width, Apxw.Height));
        KeSleepMs(700);
    }

    GdiCopySurface(Apxw.Scratch, Apxw.Back, MakeRect(0, 0, Apxw.Width, Apxw.Height));
    PsCreateSystemThread(NULL, DesktopThread, NULL, 15, "Desktop");
}
