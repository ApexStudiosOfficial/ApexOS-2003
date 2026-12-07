/*
 * useracct.c - Control Panel > User Accounts: make accounts, give them
 * passwords and pictures, rename them, make them administrators or standard
 * users, and delete them. Like Windows, a standard user can only change
 * their own account; the rest needs an administrator.
 */
#include "shell.h"

SHWINDOW UserAccountsWindow;

enum { PG_LIST, PG_ACCOUNT, PG_NAME, PG_PASSWORD, PG_REMOVEPW, PG_PICTURE, PG_TYPE, PG_CREATE };
enum {
    UA_TILE = EL_FIRST, UA_LINK = 30, UA_CREATE = 50, UA_EDIT = 60, UA_PIC = 70, UA_RADIO = 100,
    UA_OK = 110, UA_CANCEL, UA_BACK,
};
enum { LK_NAME, LK_PASSWORD, LK_REMOVEPW, LK_PICTURE, LK_TYPE, LK_DELETE, LK_OTHER, LK_COUNT };

static ULONG Page;
static int Acc = -1;                    /* the account being changed */
static SH_EDIT Edits[3];
static int EditCount, EditFocus;
static ULONG PickPicture;
static BOOLEAN PickAdmin;

/* elevated (after a UAC Yes) or no accounts at all */
static BOOLEAN Elev(VOID) { return ShElevated(&UserAccountsWindow); }
static BOOLEAN Valid(int i) { return i >= 0 && (ULONG)i < ShAccountCount; }

/* ------------------------------------------------------------ layout */
static RECT TileRect(RECT c, int i) { return MakeRect(c.left + 24 + (i % 2) * 300, c.top + 96 + (i / 2) * 82, 288, 74); }
static RECT CreateRect(RECT c) { return MakeRect(c.left + 24, c.bottom - 44, 220, 22); }
static RECT EditRect(RECT c, int k) { return MakeRect(c.left + 40, c.top + 132 + k * 58, 300, 28); }
static RECT PicRect(RECT c, int k) { return MakeRect(c.left + 40 + (k % 5) * 74, c.top + 112 + (k / 5) * 74, 60, 60); }
static RECT RadioRect(RECT c, int k) { return MakeRect(c.left + 40, c.top + (Page == PG_CREATE ? 200 : 132) + k * 64, 520, 56); }
static RECT OkRect(RECT c) { return MakeRect(c.right - 290, c.bottom - 48, 160, 30); }
static RECT CancelRect(RECT c) { return MakeRect(c.right - 120, c.bottom - 48, 100, 30); }

static PCSTR LinkText(int k)
{
    switch (k) {
    case LK_NAME: return Acc == ShCurrentAccount ? "Change your name" : "Change the account name";
    case LK_PASSWORD: return ShAccountHasPassword(Acc) ? "Change the password" : "Create a password";
    case LK_REMOVEPW: return "Remove the password";
    case LK_PICTURE: return Acc == ShCurrentAccount ? "Change your picture" : "Change the picture";
    case LK_TYPE: return "Change the account type";
    case LK_DELETE: return "Delete the account";
    case LK_OTHER: return "Manage another account";
    }
    return "";
}

static BOOLEAN LinkShown(int k)
{
    if (k == LK_REMOVEPW) return ShAccountHasPassword(Acc);
    return TRUE;
}

static RECT LinkRect(RECT c, int k)
{
    int slot = 0;
    for (int i = 0; i < k; i++) if (LinkShown(i)) slot++;
    return MakeRect(c.left + 260, c.top + 92 + slot * 30, 340, 24);
}

/* things that can't be done at all (the last administrator, deleting yourself) */
static BOOLEAN LinkAllowed(int k)
{
    switch (k) {
    case LK_TYPE: return !(ShAccounts[Acc].Admin && ShAdminCount() == 1);
    case LK_DELETE: return Acc != ShCurrentAccount;
    }
    return TRUE;
}

/* things that need an administrator's OK: other people's accounts, types, deleting */
static BOOLEAN LinkNeedsAdmin(int k)
{
    if (k == LK_OTHER || Elev()) return FALSE;
    if (k == LK_TYPE || k == LK_DELETE) return TRUE;
    return Acc != ShCurrentAccount;
}

/* ------------------------------------------------------------ painting */
static VOID Header(PSURFACE s, RECT c, PCSTR Title, PCSTR Sub)
{
    GdiGradientRect(s, MakeRect(c.left, c.top, c.right - c.left, 70), RGB(255, 255, 255), RGB(236, 244, 252));
    GdiFillRect(s, MakeRect(c.left, c.top + 69, c.right - c.left, 1), RGB(214, 226, 240));
    GdiDrawImageScaled(s, ShIcons.Users, MakeRect(c.left + 18, c.top + 16, 38, 38), 255);
    FontDraw(s, Apxw.FontUiBold, c.left + 68, c.top + 32, Title, ShColors.Heading);
    if (Sub) FontDrawFit(s, Apxw.FontUi, c.left + 68, c.top + 52, Sub, RGB(96, 110, 126), c.right - c.left - 200);
}

static VOID AccountCard(PSURFACE s, LONG x, LONG y, int i, LONG Pic)
{
    GdiRoundRect(s, MakeRect(x - 3, y - 3, Pic + 6, Pic + 6), 4, RGB(255, 255, 255), RGB(236, 240, 246));
    GdiRoundFrame(s, MakeRect(x - 3, y - 3, Pic + 6, Pic + 6), 4, RGB(170, 180, 196));
    GdiDrawImageScaled(s, ShUserPicture(ShAccounts[i].Picture), MakeRect(x, y, Pic, Pic), 255);
    LONG tx = x + Pic + 14;
    FontDraw(s, Apxw.FontUiBold, tx, y + 16, ShAccounts[i].Name, RGB(20, 30, 45));
    FontDraw(s, Apxw.FontUi, tx, y + 34, ShAccounts[i].Admin ? "Administrator" : "Standard user", RGB(80, 92, 110));
    LONG ly = y + 52;
    if (ShAccountHasPassword(i)) { FontDraw(s, Apxw.FontUi, tx, ly, "Password protected", RGB(80, 92, 110)); ly += 18; }
    if (i == ShCurrentAccount) FontDraw(s, Apxw.FontSmall, tx, ly, "(you)", RGB(110, 120, 135));
}

static VOID Radio(PSURFACE s, RECT r, BOOLEAN On, BOOLEAN Hot, PCSTR Title, PCSTR Text)
{
    if (Hot) ShDrawSelection(s, r, FALSE, TRUE);
    RECT o = MakeRect(r.left + 8, r.top + 8, 14, 14);
    GdiRoundRect(s, o, 7, RGB(255, 255, 255), RGB(232, 236, 242));
    GdiRoundFrame(s, o, 7, Hot ? ShColors.SelBorder : RGB(120, 128, 140));
    if (On) GdiRoundRect(s, MakeRect(o.left + 4, o.top + 4, 6, 6), 3, ShColors.Accent, ShColors.Accent);
    FontDraw(s, Apxw.FontUiBold, r.left + 32, r.top + 20, Title, RGB(20, 30, 45));
    FontDrawFit(s, Apxw.FontSmall, r.left + 32, r.top + 40, Text, RGB(90, 100, 115), r.right - r.left - 40);
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(250, 251, 253));
    if (Page != PG_LIST && !Valid(Acc) && Page != PG_CREATE) Page = PG_LIST;
    CHAR t[96];
    switch (Page) {
    case PG_LIST:
        Header(s, c, "Choose the account you would like to change",
               Elev() ? "Click an account to change its name, password, picture or type." :
                        "You can change your own account. Items with a shield need an administrator's permission.");
        for (ULONG i = 0; i < ShAccountCount; i++) {
            RECT r = TileRect(c, (int)i);
            ShDrawSelection(s, r, FALSE, w->Hot == UA_TILE + (int)i);
            AccountCard(s, r.left + 10, r.top + 11, (int)i, 52);
        }
        if (!ShAccountCount) FontDraw(s, Apxw.FontUi, c.left + 24, c.top + 112,
                                      "ApexOS 2003 isn't installed on this computer, so there are no accounts yet.", RGB(80, 92, 110));
        if (ShAccountCount && ShAccountCount < SH_MAX_ACCOUNTS) {
            RECT r = CreateRect(c);
            if (!Elev()) { GdiDrawImageScaled(s, ShIcons.Shield16, MakeRect(r.left, r.top + 4, 16, 16), 255); r.left += 22; }
            FontDraw(s, Apxw.FontUi, r.left, r.top + 16, "Create a new account", w->Hot == UA_CREATE ? RGB(50, 130, 230) : RGB(20, 80, 170));
            if (w->Hot == UA_CREATE) GdiFillRect(s, MakeRect(r.left, r.top + 18, FontMeasure(Apxw.FontUi, "Create a new account"), 1), RGB(50, 130, 230));
        }
        return;
    case PG_ACCOUNT:
        _snprintf(t, sizeof(t), Acc == ShCurrentAccount ? "Make changes to your user account" : "Change %s's account", ShAccounts[Acc].Name);
        Header(s, c, t, NULL);
        AccountCard(s, c.left + 28, c.top + 96, Acc, 96);
        for (int k = 0; k < LK_COUNT; k++) {
            if (!LinkShown(k)) continue;
            RECT r = LinkRect(c, k);
            BOOLEAN ok = LinkAllowed(k), hot = ok && w->Hot == UA_LINK + k;
            ULONG col = !ok ? RGB(150, 156, 166) : hot ? RGB(50, 130, 230) : RGB(20, 80, 170);
            LONG x = r.left;
            if (LinkNeedsAdmin(k)) GdiDrawImageScaled(s, ShIcons.Shield16, MakeRect(x, r.top + 4, 16, 16), ok ? 255 : 120);
            x += 22;
            FontDraw(s, Apxw.FontUi, x, r.top + 17, LinkText(k), col);
            if (hot) GdiFillRect(s, MakeRect(x, r.top + 19, FontMeasure(Apxw.FontUi, LinkText(k)), 1), col);
        }
        if (!Elev()) FontDrawFit(s, Apxw.FontSmall, c.left + 260, c.top + 92 + LK_COUNT * 30 + 10,
                                 "Items with a shield ask for an administrator's permission first.", RGB(110, 120, 135), c.right - c.left - 280);
        return;
    case PG_NAME:
        _snprintf(t, sizeof(t), "Type a new name for %s's account", ShAccounts[Acc].Name);
        Header(s, c, t, "This name will appear on the Welcome screen and on the Start menu.");
        FontDraw(s, Apxw.FontUi, c.left + 40, c.top + 122, "New account name:", RGB(30, 40, 55));
        break;
    case PG_PASSWORD: case PG_REMOVEPW: {
        BOOLEAN has = ShAccountHasPassword(Acc), mine = Acc == ShCurrentAccount;
        if (Page == PG_REMOVEPW) _snprintf(t, sizeof(t), mine ? "Remove your password" : "Remove %s's password", ShAccounts[Acc].Name);
        else _snprintf(t, sizeof(t), has ? (mine ? "Change your password" : "Change %s's password") : (mine ? "Create a password for your account" : "Create a password for %s's account"), ShAccounts[Acc].Name);
        Header(s, c, t, Page == PG_REMOVEPW ? "Anyone will be able to sign in to this account without typing anything."
                                            : "Passwords are case sensitive. If you forget it, an administrator can reset it.");
        static const PCSTR labels[3] = { "Current password:", "New password:", "Confirm new password:" };
        int first = (mine && has) ? 0 : 1;
        for (int k = 0; k < EditCount; k++)
            FontDraw(s, Apxw.FontUi, c.left + 40, EditRect(c, k).top - 10, Page == PG_REMOVEPW ? labels[0] : labels[first + k], RGB(30, 40, 55));
        break;
    }
    case PG_PICTURE:
        _snprintf(t, sizeof(t), Acc == ShCurrentAccount ? "Choose a new picture for your account" : "Choose a new picture for %s's account", ShAccounts[Acc].Name);
        Header(s, c, t, "The picture shows on the Welcome screen and on the Start menu.");
        for (int k = 0; k < SH_USER_PICTURES; k++) {
            RECT r = PicRect(c, k);
            BOOLEAN sel = PickPicture == (ULONG)k + 1, hot = w->Hot == UA_PIC + k;
            if (sel || hot) GdiRoundRect(s, InflateRectR(r, 5), 5, sel ? ShColors.SelTop : ShColors.HotTop, sel ? ShColors.SelBottom : ShColors.HotBottom);
            if (sel || hot) GdiRoundFrame(s, InflateRectR(r, 5), 5, sel ? ShColors.SelBorder : ShColors.HotBorder);
            GdiDrawImageScaled(s, ShUserPicture((ULONG)k + 1), r, 255);
        }
        AccountCard(s, c.left + 440, c.top + 120, Acc, 64);
        GdiDrawImageScaled(s, ShUserPicture(PickPicture), MakeRect(c.left + 440, c.top + 120, 64, 64), 255);
        break;
    case PG_TYPE: case PG_CREATE:
        if (Page == PG_TYPE) {
            _snprintf(t, sizeof(t), "Choose a new account type for %s", ShAccounts[Acc].Name);
            Header(s, c, t, NULL);
        } else {
            Header(s, c, "Name the account and choose an account type", "The name appears on the Welcome screen and on the Start menu.");
            FontDraw(s, Apxw.FontUi, c.left + 40, c.top + 122, "New account name:", RGB(30, 40, 55));
        }
        Radio(s, RadioRect(c, 0), !PickAdmin, w->Hot == UA_RADIO, "Standard user",
              "Can use most programs and change their own settings, but not other people's or the system's.");
        Radio(s, RadioRect(c, 1), PickAdmin, w->Hot == UA_RADIO + 1, "Administrator",
              "Has complete control of the computer: can change any setting and manage every account.");
        break;
    }
    /* the form pages: edit boxes, OK and Cancel */
    for (int k = 0; k < EditCount; k++) ShEditPaint(s, EditRect(c, k), &Edits[k], EditFocus == k, TRUE);
    static const PCSTR ok[] = { "", "", "Change Name", "", "Remove Password", "Change Picture", "Change Account Type", "Create Account" };
    PCSTR okText = ok[Page];
    if (Page == PG_PASSWORD) okText = ShAccountHasPassword(Acc) ? "Change Password" : "Create Password";
    ShDrawButton(s, OkRect(c), okText, w->Hot == UA_OK, w->Pressed == UA_OK);
    ShDrawButton(s, CancelRect(c), "Cancel", w->Hot == UA_CANCEL, w->Pressed == UA_CANCEL);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    switch (Page) {
    case PG_LIST:
        for (ULONG i = 0; i < ShAccountCount; i++) { r = TileRect(c, (int)i); if (PtInRect(&r, x, y)) return UA_TILE + (int)i; }
        r = CreateRect(c);
        r.right += 22;
        if (ShAccountCount && ShAccountCount < SH_MAX_ACCOUNTS && PtInRect(&r, x, y)) return UA_CREATE;
        return 0;
    case PG_ACCOUNT:
        for (int k = 0; k < LK_COUNT; k++) {
            if (!LinkShown(k)) continue;
            r = LinkRect(c, k);
            r.right = r.left + 24 + FontMeasure(Apxw.FontUi, LinkText(k));
            if (PtInRect(&r, x, y)) return UA_LINK + k;
        }
        return 0;
    }
    for (int k = 0; k < EditCount; k++) { r = EditRect(c, k); if (PtInRect(&r, x, y)) return UA_EDIT + k; }
    if (Page == PG_PICTURE) for (int k = 0; k < SH_USER_PICTURES; k++) { r = PicRect(c, k); if (PtInRect(&r, x, y)) return UA_PIC + k; }
    if (Page == PG_TYPE || Page == PG_CREATE) for (int k = 0; k < 2; k++) { r = RadioRect(c, k); if (PtInRect(&r, x, y)) return UA_RADIO + k; }
    r = OkRect(c); if (PtInRect(&r, x, y)) return UA_OK;
    r = CancelRect(c); if (PtInRect(&r, x, y)) return UA_CANCEL;
    return 0;
}

/* ------------------------------------------------------------ actions */
static VOID Go(ULONG P)
{
    Page = P;
    EditCount = 0;
    EditFocus = 0;
    for (int k = 0; k < 3; k++) { ShEditSet(&Edits[k], "", FALSE); Edits[k].Password = FALSE; }
    switch (P) {
    case PG_NAME: EditCount = 1; ShEditSet(&Edits[0], ShAccounts[Acc].Name, TRUE); break;
    case PG_CREATE: EditCount = 1; PickAdmin = FALSE; break;
    case PG_PASSWORD:
        EditCount = (Acc == ShCurrentAccount && ShAccountHasPassword(Acc)) ? 3 : 2;
        for (int k = 0; k < EditCount; k++) Edits[k].Password = TRUE;
        break;
    case PG_REMOVEPW:
        if (Acc == ShCurrentAccount) { EditCount = 1; Edits[0].Password = TRUE; }
        break;
    case PG_PICTURE: PickPicture = ShAccounts[Acc].Picture; break;
    case PG_TYPE: PickAdmin = ShAccounts[Acc].Admin; break;
    }
    UserAccountsWindow.Hot = 0;
    ShInvalidateWindow(&UserAccountsWindow);
}

static VOID Error(PCSTR Text) { ShErrorBox(&UserAccountsWindow, "User Accounts", Text); }

static VOID Changed(VOID)
{
    ShAccountsChanged();
    ShInvalidateWindow(&UserAccountsWindow);
}

static VOID DeleteAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0 || !Valid(Acc) || Acc == ShCurrentAccount) return;
    DbgPrint("Accounts: deleted \"%s\"\n", ShAccounts[Acc].Name);
    ShDeleteAccount(Acc);
    Acc = -1;
    Changed();
    Go(PG_LIST);
}

static VOID Commit(VOID)
{
    CHAR why[160];
    switch (Page) {
    case PG_NAME: {
        PCSTR n = Edits[0].Text;
        if (!ShValidAccountName(n, why, sizeof(why))) { Error(why); return; }
        int other = ShFindAccount(n);
        if (other >= 0 && other != Acc) { Error("There is already an account with that name. Type a different name."); return; }
        ShRenameAccount(Acc, n);
        Changed();
        Go(PG_ACCOUNT);
        return;
    }
    case PG_PASSWORD: {
        int k = 0;
        if (EditCount == 3) {
            if (!ShCheckPassword(Acc, Edits[0].Text)) { Error("The current password is not correct. Type it again."); return; }
            k = 1;
        }
        if (!Edits[k].Len) { Error("Type a new password. To have no password, use \"Remove the password\" instead."); return; }
        if (strcmp(Edits[k].Text, Edits[k + 1].Text)) { Error("The passwords you typed don't match. Type the new password in both boxes."); return; }
        ShSetPassword(Acc, Edits[k].Text);
        Changed();
        Go(PG_ACCOUNT);
        return;
    }
    case PG_REMOVEPW:
        if (EditCount == 1 && !ShCheckPassword(Acc, Edits[0].Text)) { Error("The current password is not correct. Type it again."); return; }
        ShSetPassword(Acc, "");
        Changed();
        Go(PG_ACCOUNT);
        return;
    case PG_PICTURE:
        ShAccounts[Acc].Picture = PickPicture;
        Changed();
        Go(PG_ACCOUNT);
        return;
    case PG_TYPE:
        if (!PickAdmin && ShAccounts[Acc].Admin && ShAdminCount() == 1) { Error("There must be at least one administrator on the computer."); return; }
        ShAccounts[Acc].Admin = PickAdmin;
        Changed();
        Go(PG_ACCOUNT);
        return;
    case PG_CREATE: {
        PCSTR n = Edits[0].Text;
        if (!ShValidAccountName(n, why, sizeof(why))) { Error(why); return; }
        if (ShFindAccount(n) >= 0) { Error("There is already an account with that name. Type a different name."); return; }
        int i = ShCreateAccount(n, PickAdmin);
        if (i < 0) { Error("ApexOS 2003 can't have more than 8 accounts."); return; }
        DbgPrint("Accounts: created \"%s\" (%s)\n", n, PickAdmin ? "administrator" : "standard user");
        Changed();
        Acc = i;
        Go(PG_ACCOUNT);
        return;
    }
    }
}

static VOID LinkClicked(int k);
static int PendLink;

/* User Account Control said yes: the window is elevated until it closes */
static VOID ElevAnswer(PVOID Ctx, BOOLEAN Allowed)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (!Allowed) return;
    UserAccountsWindow.Elevated = ShCurrentAccount >= 0;
    ShInvalidateWindow(&UserAccountsWindow);
    ShInvalidateTaskbar();
    if (PendLink < 0) Go(PG_CREATE);
    else LinkClicked(PendLink);
}

static VOID LinkClicked(int k)
{
    if (!LinkAllowed(k)) {
        ShDing();
        return;
    }
    if (LinkNeedsAdmin(k)) {
        PendLink = k;
        ShElevate("User Accounts", ShIcons.Users, ElevAnswer, NULL);
        return;
    }
    switch (k) {
    case LK_NAME: Go(PG_NAME); break;
    case LK_PASSWORD: Go(PG_PASSWORD); break;
    case LK_REMOVEPW: Go(PG_REMOVEPW); break;
    case LK_PICTURE: Go(PG_PICTURE); break;
    case LK_TYPE: Go(PG_TYPE); break;
    case LK_OTHER: Go(PG_LIST); break;
    case LK_DELETE: {
        CHAR m[300];
        _snprintf(m, sizeof(m), "Are you sure you want to delete %s's account?\n\nTheir files stay in C:\\Users\\%s.",
                  ShAccounts[Acc].Name, ShAccounts[Acc].Folder);
        static PCSTR const b[] = { "Delete Account", "Cancel" };
        ShMessageBox(&UserAccountsWindow, "Delete Account", m, MB_ICON_WARNING, b, 2, 1, 1, DeleteAnswer, NULL);
        break;
    }
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (id >= UA_TILE && id < UA_TILE + SH_MAX_ACCOUNTS) { Acc = id - UA_TILE; Go(PG_ACCOUNT); return; }
    if (id == UA_CREATE) {
        if (Elev()) Go(PG_CREATE);
        else { PendLink = -1; ShElevate("User Accounts", ShIcons.Users, ElevAnswer, NULL); }
        return;
    }
    if (id >= UA_LINK && id < UA_LINK + LK_COUNT) { LinkClicked(id - UA_LINK); return; }
    if (id >= UA_EDIT && id < UA_EDIT + 3) { EditFocus = id - UA_EDIT; ShEditClick(&Edits[EditFocus], EditRect(c, EditFocus), x); }
    else if (id >= UA_PIC && id < UA_PIC + SH_USER_PICTURES) PickPicture = (ULONG)(id - UA_PIC) + 1;
    else if (id == UA_RADIO || id == UA_RADIO + 1) PickAdmin = id == UA_RADIO + 1;
    else if (id == UA_OK) { Commit(); return; }
    else if (id == UA_CANCEL) { Go(Page == PG_CREATE ? PG_LIST : PG_ACCOUNT); return; }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) {
        if (Page == PG_LIST) ShCloseWindow(w);
        else Go(Page == PG_ACCOUNT || Page == PG_CREATE ? PG_LIST : PG_ACCOUNT);
        return;
    }
    if (Page == PG_LIST || Page == PG_ACCOUNT) return;
    if (k->Code == 0x1C) { Commit(); return; }
    if (k->Code == 0x0F && EditCount) { EditFocus = (EditFocus + (k->Shift ? EditCount - 1 : 1)) % EditCount; ShInvalidateWindow(w); return; }
    if (EditCount && ShEditKey(&Edits[EditFocus], k)) ShInvalidateWindow(w);
}

static BOOLEAN Explicit;

/* like Windows 7, it opens on your own account */
static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (Explicit) { Explicit = FALSE; return; }
    if (Valid(ShCurrentAccount)) { Acc = ShCurrentAccount; Go(PG_ACCOUNT); }
    else Go(PG_LIST);
}

VOID UserAccountsOpen(int Account)
{
    if (Valid(Account)) { Acc = Account; Go(PG_ACCOUNT); }
    else Go(PG_LIST);
    Explicit = !UserAccountsWindow.Open;
    ShOpenWindow(&UserAccountsWindow);
}

VOID UserAccountsInitialize(VOID)
{
    SHWINDOW *w = &UserAccountsWindow;
    w->Title = "User Accounts";
    w->Icon = ShIcons.Users16;
    w->Rect = MakeRect(190, 80, 640 + 2 * FRAME, 470 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Opened = Opened;
}
