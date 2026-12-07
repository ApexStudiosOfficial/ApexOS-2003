/*
 * uac.c - User Account Control. Administrators run programs as standard
 * users until something needs more; then the screen dims and asks:
 *
 *   an administrator clicks Yes (consent),
 *   a standard user types an administrator's password (credentials).
 *
 * A window that was allowed runs "elevated": its title starts with
 * "Administrator:" and it may change protected places:
 *
 *   C:\ApexOS                 the system's own files and settings
 *   C:\Users\<someone else>   other people's files
 *
 * Without accounts (running from the disc) everything is allowed, as before.
 */
#include "shell.h"

BOOLEAN ShProfilesUnlocked;                 /* "Continue" into other people's folders, until sign-out */

/* ------------------------------------------------------------ protected places */
static BOOLEAN PrefixI(PCWSTR Path, PCWSTR Prefix, PCWSTR *Rest)
{
    SIZE_T n = wcslen(Prefix);
    for (SIZE_T i = 0; i < n; i++) {
        WCHAR a = Path[i], b = Prefix[i];
        if (!a) return FALSE;
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return FALSE;
    }
    if (Path[n] && Path[n] != '\\') return FALSE;
    *Rest = Path[n] ? Path + n + 1 : Path + n;
    return TRUE;
}

/* a folder under C:\Users that isn't yours (or Public) */
BOOLEAN ShPathPrivate(PCWSTR Path)
{
    if (ShCurrentAccount < 0 || !Path) return FALSE;
    PCWSTR rest;
    if (!PrefixI(Path, L"C:\\Users", &rest) || !rest[0]) return FALSE;
    WCHAR who[64];
    ULONG k = 0;
    while (rest[k] && rest[k] != '\\' && k < ARRAYSIZE(who) - 1) { who[k] = rest[k]; k++; }
    who[k] = 0;
    WCHAR mine[64];
    RtlAnsiToUnicode(mine, ARRAYSIZE(mine), ShUserFolder);
    return _wcsicmp(who, mine) && _wcsicmp(who, L"Public") && _wcsicmp(who, L"Default");
}

BOOLEAN ShPathProtected(PCWSTR Path)
{
    if (ShCurrentAccount < 0 || !Path) return FALSE;
    PCWSTR rest;
    if (PrefixI(Path, L"C:\\ApexOS", &rest)) return TRUE;
    if (FamilyPathProtected(Path)) return TRUE;          /* Family Controls: all of C: but your own folder */
    return ShPathPrivate(Path);
}

BOOLEAN ShElevated(PSHWINDOW w) { return ShCurrentAccount < 0 || (w && w->Elevated); }

/* may this window change Path? */
BOOLEAN ShMayWrite(PSHWINDOW w, PCWSTR Path) { return ShElevated(w) || !ShPathProtected(Path); }

PCSTR ShTitle(PSHWINDOW w)
{
    if (!w->Elevated) return w->Title;
    _snprintf(w->ElevTitle, sizeof(w->ElevTitle), "Administrator: %s", w->Title);
    return w->ElevTitle;
}

/* ------------------------------------------------------------ the prompt */
enum { UE_YES = 1, UE_NO, UE_PW, UE_DETAILS, UE_ADMIN = 10 };

static BOOLEAN Showing;
static CHAR Program[64];
static PAPXIMAGE ProgIcon;
static SH_UAC_CALLBACK Callback;
static PVOID CbContext;
static BOOLEAN Consent;              /* an administrator: just Yes / No */
static int Admins[SH_MAX_ACCOUNTS], AdminCount, Pick;
static SH_EDIT Pw;
static CHAR Error[80];
static int Hot;
static LONG SW, SH;

static RECT Dialog(VOID)
{
    LONG h = Consent ? 236 : 300 + 64;
    return MakeRect(SW / 2 - 240, SH / 2 - h / 2, 480, h);
}
static RECT YesRect(VOID) { RECT d = Dialog(); return MakeRect(d.right - 190, d.bottom - 44, 84, 28); }
static RECT NoRect(VOID) { RECT d = Dialog(); return MakeRect(d.right - 96, d.bottom - 44, 84, 28); }
static RECT AdminRect(int k) { RECT d = Dialog(); return MakeRect(d.left + 24 + k * 150, d.top + 198, 142, 60); }
static RECT PwRect(VOID) { RECT d = Dialog(); return MakeRect(d.left + 24, d.top + 270, 240, 28); }

VOID UacPaint(PSURFACE s, LONG W, LONG H)
{
    SW = W; SH = H;
    RECT d = Dialog();
    for (LONG i = 12; i >= 1; i--)
        GdiRoundRect(s, (RECT){ d.left - i, d.top - i + 4, d.right + i, d.bottom + i + 4 }, 6 + i, ARGB(8, 0, 0, 0), ARGB(10, 0, 0, 0));
    GdiFillRect(s, d, RGB(255, 255, 255));
    /* the coloured band: blue-grey for ApexOS's own programs, like Windows' verified publishers */
    RECT band = MakeRect(d.left, d.top, d.right - d.left, 64);
    GdiGradientRect(s, band, RGB(214, 228, 246), RGB(178, 202, 232));
    GdiFillRect(s, MakeRect(d.left, band.bottom, d.right - d.left, 1), RGB(140, 160, 190));
    GdiDrawImageScaled(s, ShIcons.Shield, MakeRect(d.left + 16, d.top + 14, 36, 36), 255);
    FontDraw(s, Apxw.FontUiBold, d.left + 64, d.top + 28, "Do you want to allow the following program to", RGB(20, 40, 80));
    FontDraw(s, Apxw.FontUiBold, d.left + 64, d.top + 47, "make changes to this computer?", RGB(20, 40, 80));
    LONG y = d.top + 84;
    if (ProgIcon) GdiDrawImageScaled(s, ProgIcon, MakeRect(d.left + 24, y, 32, 32), 255);
    FontDraw(s, Apxw.FontUi, d.left + 68, y + 12, "Program name:", RGB(90, 100, 115));
    FontDraw(s, Apxw.FontUiBold, d.left + 196, y + 12, Program, RGB(20, 30, 45));
    FontDraw(s, Apxw.FontUi, d.left + 68, y + 32, "Verified publisher:", RGB(90, 100, 115));
    FontDraw(s, Apxw.FontUiBold, d.left + 196, y + 32, "ApexOS 2003", RGB(20, 30, 45));
    FontDraw(s, Apxw.FontUi, d.left + 68, y + 52, "File origin:", RGB(90, 100, 115));
    FontDraw(s, Apxw.FontUi, d.left + 196, y + 52, "Hard drive on this computer", RGB(20, 30, 45));
    if (!Consent) {
        FontDraw(s, Apxw.FontUi, d.left + 24, d.top + 186, "To continue, type an administrator password, and then click Yes.", RGB(20, 30, 50));
        for (int k = 0; k < AdminCount && k < 3; k++) {
            RECT r = AdminRect(k);
            SH_ACCOUNT *a = &ShAccounts[Admins[k]];
            ShDrawSelection(s, r, Pick == k, Hot == UE_ADMIN + k);
            GdiDrawImageScaled(s, ShUserPicture(a->Picture), MakeRect(r.left + 6, r.top + 6, 48, 48), 255);
            FontDrawFit(s, Apxw.FontUiBold, r.left + 60, r.top + 26, a->Name, RGB(20, 30, 45), r.right - r.left - 64);
            FontDraw(s, Apxw.FontSmall, r.left + 60, r.top + 44, "Administrator", RGB(90, 100, 115));
        }
        RECT p = PwRect();
        ShEditPaint(s, p, &Pw, TRUE, TRUE);
        if (!Pw.Len) FontDraw(s, Apxw.FontUi, p.left + 8, p.top + 19, "Password", RGB(140, 144, 152));
        if (Error[0]) FontDraw(s, Apxw.FontUi, p.right + 12, p.top + 19, Error, RGB(200, 40, 30));
    }
    GdiFillRect(s, MakeRect(d.left, d.bottom - 56, d.right - d.left, 56), RGB(240, 242, 245));
    GdiFillRect(s, MakeRect(d.left, d.bottom - 56, d.right - d.left, 1), RGB(220, 224, 230));
    FontDraw(s, Apxw.FontSmall, d.left + 18, d.bottom - 25, "Allow this only if you trust the program.", RGB(90, 100, 115));
    ShDrawButton(s, YesRect(), "Yes", Hot == UE_YES, FALSE);
    ShDrawButton(s, NoRect(), "No", Hot == UE_NO, FALSE);
    GdiRoundFrame(s, InflateRectR(YesRect(), 2), 3, ShColors.SelBorder);       /* Enter means Yes */
    GdiRoundFrame(s, d, 0, RGB(110, 120, 140));
}

static int HitTest(LONG x, LONG y)
{
    RECT r = YesRect(); if (PtInRect(&r, x, y)) return UE_YES;
    r = NoRect(); if (PtInRect(&r, x, y)) return UE_NO;
    if (!Consent) {
        for (int k = 0; k < AdminCount && k < 3; k++) { r = AdminRect(k); if (PtInRect(&r, x, y)) return UE_ADMIN + k; }
        r = PwRect(); if (PtInRect(&r, x, y)) return UE_PW;
    }
    return 0;
}

static VOID Redraw(VOID) { ShInvalidate(InflateRectR(Dialog(), 16)); }

static VOID Finish(BOOLEAN Allowed)
{
    Showing = FALSE;
    ShEditSet(&Pw, "", FALSE);
    ShUacShow(FALSE);
    DbgPrint("UAC: \"%s\" %s\n", Program, Allowed ? "allowed" : "not allowed");
    if (Callback) Callback(CbContext, Allowed);
}

static VOID Yes(VOID)
{
    if (!Consent) {
        if (!ShCheckPassword(Admins[Pick], Pw.Text)) {
            strcpy(Error, "The password is incorrect.");
            ShEditSet(&Pw, "", FALSE);
            ShPlaySound(SND_CRITICAL);
            Redraw();
            return;
        }
    }
    Finish(TRUE);
}

VOID UacMouse(LONG x, LONG y, BOOLEAN Down)
{
    int h = HitTest(x, y);
    if (h != Hot) { Hot = h; Redraw(); }
    if (!Down) return;
    if (h == UE_YES) Yes();
    else if (h == UE_NO) Finish(FALSE);
    else if (h >= UE_ADMIN) { Pick = h - UE_ADMIN; Error[0] = 0; Redraw(); }
    else if (h == UE_PW) { ShEditClick(&Pw, PwRect(), x); Redraw(); }
}

VOID UacKey(PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { Finish(FALSE); return; }
    if (k->Code == 0x1C) {
        Yes();
        return;
    }
    if (Consent && k->Ch == 'y') { Finish(TRUE); return; }
    if (Consent && k->Ch == 'n') { Finish(FALSE); return; }
    if (!Consent && ShEditKey(&Pw, k)) { Error[0] = 0; Redraw(); }
}

BOOLEAN ShUacShowing(VOID) { return Showing; }

/* ask before Program makes changes; Callback hears the answer */
VOID ShElevate(PCSTR Name, PAPXIMAGE Icon, SH_UAC_CALLBACK Cb, PVOID Context)
{
    if (ShCurrentAccount < 0) { if (Cb) Cb(Context, TRUE); return; }
    if (Showing) { if (Cb) Cb(Context, FALSE); return; }
    strncpy(Program, Name, sizeof(Program) - 1);
    Program[sizeof(Program) - 1] = 0;
    ProgIcon = Icon;
    Callback = Cb;
    CbContext = Context;
    Consent = ShIsAdmin();
    AdminCount = 0;
    for (ULONG i = 0; i < ShAccountCount; i++) if (ShAccounts[i].Admin) Admins[AdminCount++] = (int)i;
    Pick = 0;
    Error[0] = 0;
    ShEditSet(&Pw, "", FALSE);
    Pw.Password = TRUE;
    Hot = 0;
    Showing = TRUE;
    DbgPrint("UAC: asking for \"%s\" (%s)\n", Program, Consent ? "consent" : "credentials");
    ShUacShow(TRUE);
    ShPlaySound(SND_EXCLAIM);
}
