/*
 * ApexOS 2003 - the OOBE ("out-of-box experience")
 *
 * The first time an installed ApexOS 2003 starts, before anyone has an account, it welcomes you the way XP's
 * did, but in the Kid's Toy look of the login screen: the sky over the hills, the shelf along the top and one
 * big toy box in the middle that the pages turn in. Everything happens on this one screen; no window opens.
 *
 *   Welcome -> your account (name, an optional password; the first picture, changed later in User Accounts)
 *   -> a check of the Internet connection -> Automatic Updates and a look for updates -> thank you
 *
 * Soft music of our own (MEDIA\OOBE.WAV, tools/oobemusic.py) loops until the OOBE closes; M turns it off.
 * After the thank-you page, Next shows the login screen with the new account on it.
 */
#include "shell.h"

enum { P_WELCOME, P_ACCOUNT, P_NETWORK, P_UPDATES, P_THANKS, P_COUNT };
enum { O_BACK = EL_FIRST, O_NEXT, O_NAME, O_PW, O_PW2, O_AUTO_ON, O_AUTO_OFF, O_MUSIC };
enum { F_NAME, F_PW, F_PW2 };

SHWINDOW OobeWindow;
static int Page, Focus;
static SH_EDIT NameEdit, PwEdit, Pw2Edit;
static CHAR Msg[160], Migrated[64];
static BOOLEAN CaretOn = TRUE, AutoOn = TRUE, Finishing;
static ULONGLONG LastBlink, LastFrame, FinishAt;
static volatile LONG NetState;              /* 0 not yet, 1 checking, 2 connected, 3 not connected */
static ULONGLONG NetStarted;
static PSURFACE Back;                       /* the sky, the hills and the shelf */

/* ------------------------------------------------------------ the music */
static PVOID Music;
static ULONG MusicSize;
static BOOLEAN MusicOn = TRUE, MusicPlaying;
static VOID MusicStart(VOID)
{
    if (!Apxw.WaveDevice || !MusicOn || ShGetMute()) return;
    if (!Music && !NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\MEDIA\\OOBE.WAV", &Music, &MusicSize))) { Music = NULL; return; }
    AUD_STREAM_START rq = { Music, MusicSize, 150, 0 };
    MusicPlaying = NT_SUCCESS(IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_STREAM_START, &rq, sizeof(rq), NULL, 0, NULL));
}
static VOID MusicStop(VOID)
{
    if (!Apxw.WaveDevice || !MusicPlaying) return;
    AUD_STREAM_CONTROL c = { AUD_STREAM_STOP, 0 };
    IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_STREAM_CONTROL, &c, sizeof(c), NULL, 0, NULL);
    MusicPlaying = FALSE;
}
/* round again when it reaches the end */
static VOID MusicLoop(VOID)
{
    if (!MusicPlaying) return;
    static AUD_STREAM_STATUS st;
    if (NT_SUCCESS(IoSyncDeviceControl(Apxw.WaveDevice, IOCTL_AUD_STREAM_QUERY, NULL, 0, &st, sizeof(st), NULL)) && !st.Active) {
        MusicPlaying = FALSE;
        MusicStart();
    }
}

/* ------------------------------------------------------------ the Internet check */
static VOID NetThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    BOOLEAN ok = XpInternetTest();
    while (ShTicks() - NetStarted < 2200) KeSleepMs(100);         /* long enough to see it look */
    NetState = ok ? 2 : 3;
    DbgPrint("OOBE: the Internet is %s\n", ok ? "there" : "not there");
    PsTerminateSystemThread(STATUS_SUCCESS);
}
static VOID NetCheck(VOID)
{
    if (NetState == 1) return;
    NetState = 1;
    NetStarted = ShTicks();
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, NetThread, NULL, 9, "WebOobeNet"))) NetState = 3;
}

/* ------------------------------------------------------------ layout */
static RECT BoxRect(RECT c)
{
    LONG w = MIN(640, c.right - c.left - 60), h = MIN(400, c.bottom - c.top - 150);
    return MakeRect(c.left + (c.right - c.left - w) / 2, c.top + 82 + (c.bottom - c.top - 82 - 40 - h) / 2, w, h);
}
static RECT BackRect(RECT c) { RECT b = BoxRect(c); return MakeRect(b.left + 26, b.bottom - 54, 112, 34); }
static RECT NextRect(RECT c) { RECT b = BoxRect(c); return MakeRect(b.right - 26 - 112, b.bottom - 54, 112, 34); }
static RECT FieldRect(RECT c, int i) { RECT b = BoxRect(c); return MakeRect(b.left + 40, b.top + 112 + i * 56, 260, 24); }
static RECT PicRect(RECT c) { RECT b = BoxRect(c); return MakeRect(b.right - 40 - 128, b.top + 96, 128, 128); }
static RECT RadioRect(RECT c, int i) { RECT b = BoxRect(c); return MakeRect(b.left + 40, b.top + 104 + i * 30, 360, 24); }
static RECT MusicRect(RECT c) { return MakeRect(c.right - 150, c.bottom - 34, 136, 24); }

static PCSTR const Titles[P_COUNT] = { "Welcome to ApexOS 2003", "Who will use this computer?", "Checking your connection",
                                       "Help protect your computer", "Thank you!" };

/* ------------------------------------------------------------ painting */
static VOID Bubble(PSURFACE s, RECT r, PCSTR Text, ULONG Color, BOOLEAN Enabled, BOOLEAN Hot)
{
    ShToyBubble(s, r, Enabled ? Color : RGB(180, 188, 200), Hot && Enabled);
    LONG tw = FontMeasure(Apxw.FontUiBold, Text);
    FontDraw(s, Apxw.FontUiBold, r.left + (r.right - r.left - tw) / 2, r.top + (r.bottom - r.top) / 2 + 5, Text,
             Enabled ? RGB(255, 255, 255) : RGB(235, 238, 242));
}

static LONG Para(PSURFACE s, LONG x, LONG y, LONG w, PCSTR Text, ULONG Color)
{
    /* the words wrapped to w; a blank line between paragraphs ("\n") */
    CHAR line[200];
    PCSTR p = Text;
    while (*p) {
        if (*p == '\n') { y += 12; p++; continue; }
        ULONG n = 0, fit = 0;
        while (p[n] && p[n] != '\n' && n < sizeof(line) - 1) {
            line[n] = p[n];
            n++;
            line[n] = 0;
            if (p[n] == ' ' || p[n] == '\n' || !p[n]) { if (FontMeasure(Apxw.FontUi, line) > w) break; fit = n; }
        }
        if (!fit) fit = n;
        memcpy(line, p, fit);
        line[fit] = 0;
        FontDraw(s, Apxw.FontUi, x, y, line, Color);
        y += 20;
        p += fit;
        while (*p == ' ') p++;
    }
    return y;
}

static VOID Tick16(PSURFACE s, RECT b)
{
    GdiFillRect(s, MakeRect(b.left + 5, b.top + 9, 3, 3), RGB(255, 255, 255));
    for (LONG k = 0; k < 7; k++) GdiFillRect(s, MakeRect(b.left + 7 + k, b.top + 11 - k, 2, 3), RGB(255, 255, 255));
}

static BOOLEAN NextEnabled(VOID)
{
    if (Finishing) return FALSE;
    if (Page == P_NETWORK) return NetState >= 2;
    return TRUE;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    LONG W = c.right - c.left, H = c.bottom - c.top;
    if (!Back || Back->Width != W || Back->Height != H) {
        if (Back) GdiFreeSurface(Back);
        Back = GdiCreateSurface(W, H);
        if (Back) ShToyScene(Back, W, H, "Welcome");
    }
    if (Back) GdiBlit(s, c.left, c.top, Back);
    else GdiFillRect(s, c, RGB(58, 128, 228));

    RECT b = BoxRect(c);
    ShToyBox(s, b, Titles[Page]);
    /* which page of how many, in the lid */
    for (int i = 0; i < P_COUNT; i++) {
        RECT d = MakeRect(b.right - 26 - (P_COUNT - i) * 20, b.top + 18, 14, 14);
        ShToyBubble(s, d, i < Page ? ShToyColors[1] : i == Page ? ShToyColors[0] : RGB(150, 180, 230), FALSE);
    }
    LONG x = b.left + 40, y = b.top + 92, mw = b.right - b.left - 80;
    ULONG ink = RGB(40, 60, 90), soft = RGB(90, 110, 140);

    switch (Page) {
    case P_WELCOME: {
        PAPXIMAGE logo = Apxw.Logo ? Apxw.Logo : Apxw.Orb;
        if (logo) GdiDrawImageScaled(s, logo, MakeRect(x, y - 6, 96, 96), 255);
        Para(s, x + 120, y + 4, mw - 120,
             "Thanks for choosing ApexOS 2003! In the next few minutes we'll get your computer ready for you.\n"
             "We'll make an account of your own, check your Internet connection, and see that ApexOS 2003 is "
             "up to date.\n"
             "To go on, click Next or press Enter.", ink);
        break;
    }
    case P_ACCOUNT: {
        static PCSTR const labels[3] = { "Your name:", "Password (if you want one):", "Type the password again:" };
        PSH_EDIT eds[3] = { &NameEdit, &PwEdit, &Pw2Edit };
        for (int i = 0; i < 3; i++) {
            RECT f = FieldRect(c, i);
            FontDraw(s, i == 0 ? Apxw.FontUiBold : Apxw.FontUi, f.left, f.top - 8, labels[i], ink);
            GdiRoundRect(s, InflateRectR(f, 2), 6, RGB(255, 255, 255), RGB(255, 255, 255));
            GdiRoundFrame(s, InflateRectR(f, 2), 6, Focus == i ? RGB(255, 160, 40) : RGB(150, 176, 214));
            ShEditPaintBare(s, MakeRect(f.left + 4, f.top, f.right - f.left - 8, f.bottom - f.top), eds[i], Focus == i, CaretOn);
        }
        RECT pr = PicRect(c);
        GdiRoundRect(s, InflateRectR(pr, 6), 14, RGB(255, 255, 255), RGB(236, 244, 255));
        GdiRoundFrame(s, InflateRectR(pr, 6), 14, RGB(255, 196, 60));
        PAPXIMAGE pic = ShUserPicture(1);
        if (pic) GdiDrawImageScaled(s, pic, pr, 255);
        Para(s, pr.left - 4, pr.bottom + 26, pr.right - pr.left + 8, "Your picture. You can pick another later in User Accounts.", soft);
        LONG my = FieldRect(c, 2).bottom + 26;
        if (Msg[0]) Para(s, x, my, mw - 180, Msg, RGB(190, 40, 30));
        else if (Migrated[0]) Para(s, x, my, mw - 180, "Your documents from Apex97 will be waiting in My Documents.", soft);
        else Para(s, x, my, mw - 180, "You'll be an administrator of this computer, and can add accounts for others later.", soft);
        break;
    }
    case P_NETWORK:
        if (NetState <= 1) {
            Para(s, x, y + 4, mw, "Please wait while ApexOS 2003 checks whether this computer can reach the Internet...", ink);
            ShToyBalls(s, b.left + (b.right - b.left) / 2, y + 110);
        } else {
            BOOLEAN ok = NetState == 2;
            RECT bb = MakeRect(x, y, 28, 28);
            ShToyBubble(s, bb, ok ? ShToyColors[1] : ShToyColors[0], FALSE);
            if (ok) Tick16(s, MakeRect(bb.left + 4, bb.top + 4, 20, 20));
            else FontDraw(s, Apxw.FontUiBold, bb.left + 12, bb.top + 20, "!", RGB(255, 255, 255));
            FontDraw(s, Apxw.FontUiBold, x + 42, y + 19, ok ? "You're connected to the Internet." : "This computer isn't connected to the Internet.", ink);
            Para(s, x, y + 56, mw, ok ? "Good news: ApexOS 2003 can reach the Internet, so Apex Thundershock, e-mail and Apex Update "
                                         "are ready to go."
                                       : "That's all right: you can connect later. Plug in a network cable, or open Network "
                                         "Connections in Control Panel, whenever you're ready.", ink);
        }
        break;
    case P_UPDATES: {
        Para(s, x, y - 14, mw, "Automatic Updates downloads the latest fixes for ApexOS 2003 and puts them in for you.", ink);
        static PCSTR const opts[2] = { "Turn on Automatic Updates (recommended)", "Not right now" };
        for (int i = 0; i < 2; i++) {
            RECT r = RadioRect(c, i);
            BOOLEAN on = i == 0 ? AutoOn : !AutoOn;
            RECT d = MakeRect(r.left, r.top + 3, 18, 18);
            ShToyBubble(s, d, on ? ShToyColors[3] : RGB(220, 228, 238), w->Hot == O_AUTO_ON + i);
            if (on) GdiRoundRect(s, MakeRect(d.left + 6, d.top + 6, 6, 6), 3, RGB(255, 255, 255), RGB(255, 255, 255));
            FontDraw(s, i == 0 ? Apxw.FontUiBold : Apxw.FontUi, r.left + 28, r.top + 17, opts[i], ink);
        }
        LONG uy = RadioRect(c, 1).bottom + 30;
        LONG st = XpUpdateState();
        if (NetState != 2) Para(s, x, uy, mw, "Apex Update will look for updates once this computer is connected to the Internet.", soft);
        else if (st == 1) {
            FontDraw(s, Apxw.FontUi, x, uy + 4, "Looking for updates...", ink);
            ShToyBalls(s, x + 220, uy);
        } else if (st == 2) {
            RECT bb = MakeRect(x, uy - 12, 22, 22);
            ShToyBubble(s, bb, ShToyColors[1], FALSE);
            Tick16(s, MakeRect(bb.left + 1, bb.top + 1, 20, 20));
            FontDraw(s, Apxw.FontUiBold, x + 32, uy + 4, "ApexOS 2003 is up to date.", ink);
        } else if (st == 3) Para(s, x, uy, mw, "Apex Update couldn't reach its server just now. It will try again later.", soft);
        break;
    }
    case P_THANKS:
        ShToyBubble(s, MakeRect(x, y, 22, 22), ShToyColors[0], FALSE);
        ShToyBubble(s, MakeRect(x + 26, y + 10, 16, 16), ShToyColors[1], FALSE);
        ShToyBubble(s, MakeRect(x + 46, y - 2, 18, 18), ShToyColors[2], FALSE);
        CHAR t[200];
        _snprintf(t, sizeof(t), "That's it, %s! ApexOS 2003 is ready for you.", NameEdit.Text);
        FontDraw(s, Apxw.FontUiBold, x + 80, y + 18, t, ink);
        Para(s, x, y + 56, mw,
             "Thank you for choosing ApexOS 2003. We hope you have lots of fun with it.\n"
             "To start using your computer, click Finish. You'll see your account on the Welcome screen: click it to "
             "sign in.", ink);
        if (Finishing) ShToyBalls(s, b.left + (b.right - b.left) / 2, b.bottom - 90);
        break;
    }

    /* Back and Next */
    if (Page > P_WELCOME && !Finishing) Bubble(s, BackRect(c), "Back", RGB(120, 150, 200), TRUE, w->Hot == O_BACK);
    Bubble(s, NextRect(c), Page == P_THANKS ? "Finish" : "Next", ShToyColors[1], NextEnabled(), w->Hot == O_NEXT);

    /* the music: on or off (M) */
    RECT m = MusicRect(c);
    GdiRoundRect(s, m, 12, ARGB(110, 255, 255, 255), ARGB(70, 255, 255, 255));
    ShDrawSpeaker(s, m.left + 8, m.top + 4, RGB(255, 255, 255), !MusicOn, MusicOn ? 2 : 0);
    FontDraw(s, Apxw.FontUi, m.left + 32, m.top + 17, MusicOn ? "Music: on (M)" : "Music: off (M)", RGB(255, 255, 255));
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
#define HIT(rect, id) do { r = (rect); if (PtInRect(&r, x, y)) return (id); } while (0)
    if (Page > P_WELCOME && !Finishing) HIT(BackRect(c), O_BACK);
    HIT(NextRect(c), O_NEXT);
    HIT(MusicRect(c), O_MUSIC);
    if (Page == P_ACCOUNT) for (int i = 0; i < 3; i++) HIT(InflateRectR(FieldRect(c, i), 2), O_NAME + i);
    if (Page == P_UPDATES) for (int i = 0; i < 2; i++) HIT(RadioRect(c, i), O_AUTO_ON + i);
#undef HIT
    return 0;
}

static VOID GoTo(int P)
{
    Page = P;
    Msg[0] = 0;
    if (P == P_ACCOUNT) Focus = F_NAME;
    if (P == P_NETWORK && NetState == 0) NetCheck();
    if (P == P_UPDATES && NetState == 2 && XpUpdateState() == 0) XpStartUpdateScan();
    ShInvalidateWindow(&OobeWindow);
}

/* "Sam Smith" -> "SAMSMITH-PC" */
static VOID ComputerName(PCHAR Out, ULONG Size)
{
    ULONG n = 0;
    for (PCSTR p = NameEdit.Text; *p && n < 11 && n + 4 < Size; p++) {
        CHAR ch = *p;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')) Out[n++] = ch;
    }
    if (!n) { strncpy(Out, "APEX2003", Size - 4); n = (ULONG)strlen(Out); }
    strcpy(Out + n, "-PC");
}

static BOOLEAN AccountOk(VOID)
{
    CHAR why[160];
    Msg[0] = 0;
    /* trim the name's spaces at the ends */
    while (NameEdit.Len && NameEdit.Text[NameEdit.Len - 1] == ' ') NameEdit.Text[--NameEdit.Len] = 0;
    ULONG lead = 0;
    while (NameEdit.Text[lead] == ' ') lead++;
    if (lead) { CHAR t[260]; strcpy(t, NameEdit.Text + lead); ShEditSet(&NameEdit, t, FALSE); }
    if (!NameEdit.Len) { strcpy(Msg, "Type your name, so ApexOS 2003 knows what to call you."); Focus = F_NAME; return FALSE; }
    if (!ShValidAccountName(NameEdit.Text, why, sizeof(why))) { strncpy(Msg, why, sizeof(Msg) - 1); Focus = F_NAME; return FALSE; }
    if (strcmp(PwEdit.Text, Pw2Edit.Text)) { strcpy(Msg, "The two passwords aren't the same. Type the same password in both boxes."); Focus = F_PW2; return FALSE; }
    return TRUE;
}

static VOID Finish(VOID)
{
    CHAR pc[24];
    ComputerName(pc, sizeof(pc));
    NTSTATUS st = SetupCreateFirstAccount(NameEdit.Text, PwEdit.Text, pc);
    if (!NT_SUCCESS(st)) {
        _snprintf(Msg, sizeof(Msg), "Your account couldn't be saved on drive C: (status %08X).", st);
        Finishing = FALSE;
        Page = P_ACCOUNT;
        ShDing();
        ShInvalidateWindow(&OobeWindow);
        return;
    }
    XpSetAutoUpdates(AutoOn);
    MusicStop();
    if (Music) { ExFreePool(Music); Music = NULL; }
    ShSetFullScreen(&OobeWindow, FALSE);
    ShCloseWindow(&OobeWindow);
    if (Back) { GdiFreeSurface(Back); Back = NULL; }
    DbgPrint("OOBE: finished for \"%s\" (Automatic Updates %s)\n", NameEdit.Text, AutoOn ? "on" : "off");
    ShFirstBootDone(PwEdit.Len > 0);
}

static VOID Next(VOID)
{
    if (!NextEnabled()) { ShDing(); return; }
    switch (Page) {
    case P_WELCOME: GoTo(P_ACCOUNT); break;
    case P_ACCOUNT:
        if (AccountOk()) GoTo(P_NETWORK);
        else { ShDing(); ShInvalidateWindow(&OobeWindow); }
        break;
    case P_NETWORK: GoTo(P_UPDATES); break;
    case P_UPDATES: GoTo(P_THANKS); break;
    case P_THANKS:
        Finishing = TRUE;                          /* (a moment of "please wait" while the account is made) */
        FinishAt = ShTicks();
        ShInvalidateWindow(&OobeWindow);
        break;
    }
}

static VOID Back_(VOID)
{
    if (Page > P_WELCOME && !Finishing) GoTo(Page == P_UPDATES ? P_NETWORK : Page - 1);
}

static VOID ToggleMusic(VOID)
{
    MusicOn = !MusicOn;
    if (MusicOn) MusicStart(); else MusicStop();
    ShInvalidateWindow(&OobeWindow);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    switch (id) {
    case O_BACK: Back_(); break;
    case O_NEXT: Next(); break;
    case O_MUSIC: ToggleMusic(); break;
    case O_NAME: case O_PW: case O_PW2: {
        PSH_EDIT eds[3] = { &NameEdit, &PwEdit, &Pw2Edit };
        Focus = id - O_NAME;
        ShEditClick(eds[Focus], FieldRect(c, Focus), x);
        break;
    }
    case O_AUTO_ON: AutoOn = TRUE; break;
    case O_AUTO_OFF: AutoOn = FALSE; break;
    }
    UNREFERENCED_PARAMETER(y);
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x1C) { Next(); return; }                               /* Enter */
    if (k->Code == 0x01 && !k->E0) { Back_(); return; }                    /* Esc: back a page */
    if (Page == P_ACCOUNT) {
        if (k->Code == 0x0F) { Focus = (Focus + (k->Shift ? 2 : 1)) % 3; ShInvalidateWindow(w); return; }   /* Tab */
        PSH_EDIT eds[3] = { &NameEdit, &PwEdit, &Pw2Edit };
        if (ShEditKey(eds[Focus], k)) { CaretOn = TRUE; LastBlink = ShTicks(); Msg[0] = 0; ShInvalidateWindow(w); }
        return;
    }
    if (k->Code == 0x32) { ToggleMusic(); return; }                        /* M */
    if (Page == P_UPDATES && k->E0 && (k->Code == 0x48 || k->Code == 0x50)) { AutoOn = k->Code == 0x48; ShInvalidateWindow(w); }
}

static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = ShTicks();
    MusicLoop();
    if (Finishing && now - FinishAt > 800) { Finish(); return; }
    BOOLEAN moving = (Page == P_NETWORK && NetState <= 1) || (Page == P_UPDATES && XpUpdateState() == 1) || Finishing;
    static LONG shownNet = -1, shownUpd = -1;
    if (moving && now - LastFrame >= 50) { LastFrame = now; ShInvalidateWindow(w); }
    if (shownNet != NetState || shownUpd != XpUpdateState()) {
        shownNet = NetState;
        shownUpd = XpUpdateState();
        if (Page == P_UPDATES && NetState == 2 && shownUpd == 0) XpStartUpdateScan();
        ShInvalidateWindow(w);
    }
    if (Page == P_ACCOUNT && now - LastBlink >= ShCaretBlink) { LastBlink = now; CaretOn = !CaretOn; ShInvalidateWindow(w); }
}

static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return FALSE; }   /* it closes itself */

VOID OobeBegin(VOID)
{
    SHWINDOW *t = &OobeWindow;
    t->Title = "Welcome to ApexOS 2003";
    t->Rect = MakeRect(0, 0, Apxw.Width, Apxw.Height);
    t->Frameless = TRUE;
    t->FixedSize = TRUE;
    t->Dialog = TRUE;
    t->Quiet = TRUE;
    t->Paint = Paint;
    t->HitTest = HitTest;
    t->Click = Click;
    t->Key = Key;
    t->Tick = Tick;
    t->QueryClose = QueryClose;
    ShRegisterWindow(t);
    ShEditSet(&NameEdit, "", FALSE);
    ShEditSet(&PwEdit, "", FALSE);
    ShEditSet(&Pw2Edit, "", FALSE);
    PwEdit.Password = Pw2Edit.Password = TRUE;
    if (SetupMigratedUser(Migrated, sizeof(Migrated)) && Migrated[0]) ShEditSet(&NameEdit, Migrated, FALSE);
    Page = P_WELCOME;
    NetState = 0;
    Finishing = FALSE;
    ShOpenWindow(t);
    ShSetFullScreen(t, TRUE);
    ShBringToFront(t);
    MusicStart();
    DbgPrint("OOBE: welcome (music %s)\n", MusicPlaying ? "playing" : "off");
}
