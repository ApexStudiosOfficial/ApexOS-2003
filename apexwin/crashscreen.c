/*
 * crashscreen.c - the stop screen in the theme's style, and the crash report afterwards (Milestone 27)
 *
 * When ApexOS stops (KeBugCheckEx), the kernel paints a plain screen of its own first, then calls
 * the painter here, which draws the screen of the current theme's family:
 *
 *   Fluent    black, a big sad face, a percentage while the crash record is saved
 *   Metro     the same on blue, the way the Windows 8 / 10 era looked
 *   Aero, Luna  white text on navy in a chunky console font, the Windows NT - 7 era's look
 *   Classic   the grey title bar on blue of the Windows 9x era
 *
 * The words are ApexOS's own. The painter runs with interrupts off and nothing else running, so
 * it draws only into surfaces it set up beforehand and hands them to the boot video driver.
 *
 * At the next start the crash record (kept on the disk in front of the first partition) is read:
 * the report goes to C:\ApexOS\Logs\CRASH-<date>-<time>.LOG with the end of the kernel log, an
 * Error goes to the System log, and once someone signs in a message offers to show the report.
 */
#include "shell.h"

static PSURFACE Full, Half;              /* the screen, and half its size for the console-font styles */
static PAPXFONT FaceFont;                /* 120px, holds ":(" */
static ULONG PaintStyle;

static VOID Centered(PSURFACE s, PAPXFONT f, LONG cx, LONG y, PCSTR t, ULONG c) { FontDraw(s, f, cx - FontMeasure(f, t) / 2, y, t, c); }

static VOID Blit(PSURFACE s)
{
    InbvBltBuffer(s->Bits, (ULONG)s->Width, (ULONG)s->Height, (ULONG)s->Stride);
    VidPanicUpdate();
}

/* Half drawn, then doubled into Full: the big square pixels of a text-mode screen */
static VOID BlitDoubled(VOID)
{
    for (LONG y = 0; y < Full->Height; y++) {
        PULONG d = Full->Bits + y * Full->Stride, sr = Half->Bits + MIN(y / 2, Half->Height - 1) * Half->Stride;
        for (LONG x = 0; x < Full->Width; x++) d[x] = sr[MIN(x / 2, Half->Width - 1)];
    }
    Blit(Full);
}

static VOID PaintModern(const KE_PANIC_INFO *i, BOOLEAN Blue)
{
    PSURFACE s = Full;
    LONG W = s->Width, H = s->Height;
    ULONG bg = Blue ? RGB(0, 103, 192) : RGB(0, 0, 0), fg = RGB(255, 255, 255), dim = Blue ? RGB(200, 222, 245) : RGB(170, 170, 170);
    s->Clip = MakeRect(0, 0, W, H);
    GdiFillRect(s, MakeRect(0, 0, W, H), bg);
    LONG x = W / 9, y = H / 5;
    if (FaceFont) FontDraw(s, FaceFont, x - 8, y + 90, ":(", fg);
    y += 170;
    FontDraw(s, Apxw.FontDisplay, x, y, "ApexOS 2003 hit a problem it couldn't get past,", fg);
    FontDraw(s, Apxw.FontDisplay, x, y + 44, "so it has to restart.", fg);
    y += 100;
    CHAR t[160];
    if (i->Percent < 100) _snprintf(t, sizeof(t), "Saving what happened: %u%%", i->Percent);
    else if (i->SecondsLeft == 0xFFFFFFFF) _snprintf(t, sizeof(t), "%s Turn the computer off and on to continue.", i->Saved ? "Saved." : "It couldn't be saved.");
    else _snprintf(t, sizeof(t), "%s Restarting in %u second%s.", i->Saved ? "Saved." : "It couldn't be saved.", i->SecondsLeft, i->SecondsLeft == 1 ? "" : "s");
    FontDraw(s, Apxw.FontDisplay, x, y, t, fg);
    y += 70;
    FontDraw(s, Apxw.FontUi, x, y, "After the restart, ApexOS 2003 shows you the crash report.", dim);
    _snprintf(t, sizeof(t), "What failed: %s", i->Name);
    FontDraw(s, Apxw.FontUi, x, y + 34, t, fg);
    _snprintf(t, sizeof(t), "Stop code: 0x%08X", i->Code);
    FontDraw(s, Apxw.FontUi, x, y + 56, t, dim);
    if (i->Culprit) {
        _snprintf(t, sizeof(t), "Where: %s", i->Culprit);
        FontDraw(s, Apxw.FontUi, x, y + 78, t, dim);
    }
    Blit(s);
}

static VOID PaintConsole(const KE_PANIC_INFO *i)
{
    PSURFACE s = Half;
    LONG W = s->Width, H = s->Height;
    PAPXFONT f = Apxw.FontMono;
    ULONG fg = RGB(255, 255, 255);
    s->Clip = MakeRect(0, 0, W, H);
    GdiFillRect(s, MakeRect(0, 0, W, H), RGB(0, 0, 170));
    LONG x = 6, y = 14, lh = 15;
    CHAR t[160];
    static const PCSTR intro[] = {
        "ApexOS 2003 stopped to keep your files and the computer safe.",
        "",
    };
    for (ULONG k = 0; k < ARRAYSIZE(intro); k++, y += lh) FontDraw(s, f, x, y, intro[k], fg);
    FontDraw(s, f, x, y, i->Name, fg); y += 2 * lh;
    static const PCSTR advice[] = {
        "If this is the first time you've seen this screen, restart the",
        "computer. If you see it again, think about what changed lately:",
        "new hardware, a new driver or a new program. Taking it out again",
        "is the first thing to try.",
        "",
        "If it keeps happening, start ApexOS 2003 with F8 and choose Safe Mode,",
        "then open Event Viewer and the report in C:\\ApexOS\\Logs.",
        "",
        "Technical information:",
        "",
    };
    for (ULONG k = 0; k < ARRAYSIZE(advice); k++, y += lh) FontDraw(s, f, x, y, advice[k], fg);
    _snprintf(t, sizeof(t), "*** STOP: 0x%08X (0x%X,0x%X,0x%X,0x%X)", i->Code,
              (ULONG)i->Parameters[0], (ULONG)i->Parameters[1], (ULONG)i->Parameters[2], (ULONG)i->Parameters[3]);
    FontDraw(s, f, x, y, t, fg); y += 3 * lh;
    if (i->Percent < 100) _snprintf(t, sizeof(t), "Saving the crash record ... %3u", i->Percent);
    else _snprintf(t, sizeof(t), "Crash record %s.", i->Saved ? "saved" : "could not be saved");
    FontDraw(s, f, x, y, t, fg); y += lh;
    if (i->Percent >= 100) {
        if (i->SecondsLeft == 0xFFFFFFFF) strcpy(t, "Restart the computer to continue.");
        else _snprintf(t, sizeof(t), "Restarting in %u ...", i->SecondsLeft);
        FontDraw(s, f, x, y, t, fg);
    }
    BlitDoubled();
}

static VOID PaintClassic(const KE_PANIC_INFO *i)
{
    PSURFACE s = Half;
    LONG W = s->Width, H = s->Height;
    PAPXFONT f = Apxw.FontMono;
    ULONG fg = RGB(255, 255, 255), bg = RGB(0, 0, 170);
    s->Clip = MakeRect(0, 0, W, H);
    GdiFillRect(s, MakeRect(0, 0, W, H), bg);
    LONG cx = W / 2, y = H / 2 - 110, lh = 15, x = MAX(4, cx - FontMeasure(f, "M") * 56 / 2);
    LONG tw = FontMeasure(f, " ApexOS 2003 ");
    GdiFillRect(s, MakeRect(cx - tw / 2, y - 12, tw, 16), RGB(170, 170, 170));
    Centered(s, f, cx, y, " ApexOS 2003 ", bg);
    y += 2 * lh;
    CHAR t[160];
    _snprintf(t, sizeof(t), "A fatal error %02X has stopped ApexOS 2003:", i->Code & 0xFF);
    FontDraw(s, f, x, y, t, fg); y += lh;
    FontDraw(s, f, x, y, i->Name, fg); y += 2 * lh;
    FontDraw(s, f, x, y, "*  The program or driver that failed can't continue.", fg); y += lh;
    FontDraw(s, f, x, y, "*  Anything you hadn't saved is lost.", fg); y += 2 * lh;
    _snprintf(t, sizeof(t), "   Details: %08X %08X %08X %08X", (ULONG)i->Parameters[0], (ULONG)i->Parameters[1],
              (ULONG)i->Parameters[2], (ULONG)i->Parameters[3]);
    FontDraw(s, f, x, y, t, fg); y += lh;
    if (i->Culprit) { _snprintf(t, sizeof(t), "   In:      %s", i->Culprit); FontDraw(s, f, x, y, t, fg); }
    y += lh;
    if (i->Percent < 100) _snprintf(t, sizeof(t), "Saving the crash record: %u%%", i->Percent);
    else if (i->SecondsLeft == 0xFFFFFFFF) strcpy(t, "Turn the computer off and on to continue _");
    else _snprintf(t, sizeof(t), "ApexOS 2003 will restart in %u second%s _", i->SecondsLeft, i->SecondsLeft == 1 ? "" : "s");
    Centered(s, f, cx, y + lh, t, fg);
    BlitDoubled();
}

static VOID Painter(const KE_PANIC_INFO *Info)
{
    if (!Full || !Half || Full->Width != (LONG)InbvScreenWidth() || Full->Height != (LONG)InbvScreenHeight()) return;
    switch (PaintStyle) {
    case STYLE_FLUENT:  PaintModern(Info, FALSE); break;
    case STYLE_METRO:   PaintModern(Info, TRUE); break;
    case STYLE_CLASSIC: PaintClassic(Info); break;
    default:            PaintConsole(Info); break;
    }
}

/* the theme changed (or the screen size): the next stop is drawn in the new family's style */
VOID ShCrashScreenUpdate(VOID)
{
    PaintStyle = ShStyle;
    LONG w = (LONG)InbvScreenWidth(), h = (LONG)InbvScreenHeight();
    if (!w || !h) return;
    if (!Full || Full->Width != w || Full->Height != h) {
        KePanicPainter = NULL;
        if (Full) GdiFreeSurface(Full);
        if (Half) GdiFreeSurface(Half);
        Full = GdiCreateSurface(w, h);
        Half = GdiCreateSurface(w / 2, h / 2);
    }
    if (!FaceFont) FaceFont = FontLoadFile(L"\\SystemRoot\\FONTS\\APXCLOCK.FNT");
    if (Full && Half) KePanicPainter = Painter;
}

/* ------------------------------------------------------------ the report, at the next start */
static CHAR ReportPath[64];

/* the stack the stop saw, named when this is still the kernel that stopped (Milestone 35) */
static PCSTR StackText(const CRASH_RECORD *r)
{
    static CHAR t[1100];
    ULONG n = 0, count = MIN(r->FrameCount, (ULONG)CRASH_FRAMES);
    if (!count) return "";
    BOOLEAN same = r->KernelStamp && r->KernelStamp == KeKernelStamp();
    n += _snprintf(t + n, sizeof(t) - n, "\r\nThe stack, innermost first%s:\r\n",
                   same ? "" : " (ApexOS 2003 has been updated since, so only the addresses)");
    for (ULONG k = 0; k < count && n + 80 < sizeof(t); k++) {
        CHAR sym[72];
        if (same) KeLookupReturnAddress((ULONG_PTR)r->Frames[k], sym, sizeof(sym)); else sym[0] = 0;
        n += _snprintf(t + n, sizeof(t) - n, "  %2u  %016llX  %s\r\n", k, r->Frames[k], sym[0] && sym[0] != '0' ? sym : "");
    }
    return t;
}
static WCHAR ReportPathW[64];
static CHAR ReportName[48];

VOID ShCrashReportAtStart(VOID)
{
    static CRASH_RECORD rec;
    if (!NT_SUCCESS(IoReadCrashRecord(&rec))) return;
    rec.Name[sizeof(rec.Name) - 1] = 0;
    rec.Thread[sizeof(rec.Thread) - 1] = 0;
    rec.Detail[sizeof(rec.Detail) - 1] = 0;
    ULONG logLen = MIN(rec.LogLength, (ULONG)sizeof(rec.Log));
    _snprintf(ReportPath, sizeof(ReportPath), "C:\\ApexOS\\Logs\\CRASH-%04u%02u%02u-%02u%02u%02u.LOG",
              rec.Year, rec.Month, rec.Day, rec.Hour, rec.Minute, rec.Second);
    for (ULONG k = 0; k < sizeof(ReportPath); k++) ReportPathW[k] = (WCHAR)(UCHAR)ReportPath[k];
    strncpy(ReportName, rec.Name, sizeof(ReportName) - 1);

    ULONG cap = 3200 + logLen;
    PCHAR b = ExAllocatePoolWithTag(NonPagedPool, cap, 'hsrC');
    if (b) {
        ULONG n = (ULONG)_snprintf(b, 3200,
            "ApexOS 2003 crash report\r\n"
            "===================\r\n\r\n"
            "When:        %04u-%02u-%02u %02u:%02u:%02u (%u minutes after it started)\r\n"
            "What failed: %s\r\n"
            "Stop code:   0x%08X (0x%llX, 0x%llX, 0x%llX, 0x%llX)\r\n"
            "Running:     the thread \"%s\", IRQL %u, %u-bit\r\n"
            "%s%s%s"
            "%s"
            "\r\nThe last lines of the kernel log before it stopped:\r\n"
            "-----------------------------------------------------\r\n",
            rec.Year, rec.Month, rec.Day, rec.Hour, rec.Minute, rec.Second, (ULONG)(rec.UptimeMs / 60000),
            rec.Name, rec.Code, rec.Parameters[0], rec.Parameters[1], rec.Parameters[2], rec.Parameters[3],
            rec.Thread, rec.Irql, rec.Bits,
            rec.Detail[0] ? "Details:     " : "", rec.Detail, rec.Detail[0] ? "\r\n" : "", StackText(&rec));
        n = MIN(n, 3199u);
        for (ULONG k = 0; k < logLen; k++) {                      /* the log has bare \n */
            CHAR c = rec.Log[k];
            if (!c) continue;
            if (c == '\n' && n + 2 < cap) b[n++] = '\r';
            if (n + 1 < cap) b[n++] = c;
        }
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS\\Logs", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        NTSTATUS st = IoWriteWholeFile(ReportPathW, b, n);
        DbgPrint("Crash: the last stop (%s, 0x%08X) reported in %s: %08x\n", rec.Name, rec.Code, ReportPath, st);
        if (!NT_SUCCESS(st)) ReportPath[0] = 0;
        ExFreePool(b);
    }
    CHAR ev[200];
    _snprintf(ev, sizeof(ev), "ApexOS 2003 restarted after a stop: %s (0x%08X) on %04u-%02u-%02u at %02u:%02u. Report: %s",
              rec.Name, rec.Code, rec.Year, rec.Month, rec.Day, rec.Hour, rec.Minute, ReportPath[0] ? ReportPath : "not saved");
    KdLogEvent(KD_EVENT_ERROR, "BugCheck", ev);
    IoClearCrashRecord();
    if (!ReportPath[0]) ReportName[0] = 0;
}

static VOID NoticeDone(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) ShOpenPath(NULL, ReportPathW);
}

/* once someone has signed in: say so, once */
VOID ShCrashNoticeAfterLogon(VOID)
{
    if (!ReportName[0]) return;
    static CHAR text[256];
    _snprintf(text, sizeof(text), "ApexOS 2003 restarted after a problem stopped it (%s).\n\n"
              "The crash report is saved in C:\\ApexOS\\Logs, and Event Viewer has it too.", ReportName);
    ReportName[0] = 0;
    static const PCSTR buttons[] = { "View report", "Close" };
    ShMessageBox(NULL, "ApexOS 2003 recovered from a problem", text, MB_ICON_WARNING, buttons, 2, 0, 1, NoticeDone, NULL);
}
