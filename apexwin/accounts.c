/*
 * accounts.c - user accounts, kept in C:\ApexOS\users.ini:
 *
 *   [User]
 *   Name=Alex
 *   Folder=Alex            (C:\Users\Alex: desktop, documents and settings.ini)
 *   Type=Administrator     (or Standard)
 *   Password=3f2a...       (a hash of the password, empty = none)
 *   Picture=3              (1..20)
 *
 * The first boot after Setup turns the name Setup asked for into an
 * administrator with no password, so it signs in by itself, like Windows.
 *
 * The password hash is FNV-1a, salted with the account's folder name. That stops a
 * glance at the file, not a determined attacker; there is no real security
 * boundary inside ApexOS yet (everything runs in kernel mode).
 */
#include "shell.h"

#define USERS_INI L"C:\\ApexOS\\users.ini"

SH_ACCOUNT ShAccounts[SH_MAX_ACCOUNTS];
ULONG ShAccountCount;
int ShCurrentAccount = -1;
CHAR ShUserFolder[64];

VOID ShHashPassword(PCSTR Name, PCSTR Password, PCHAR Out)
{
    ULONGLONG h = 0xcbf29ce484222325ULL;
    PCSTR parts[] = { "ApexOS 2003:", Name, ":", Password };
    for (ULONG p = 0; p < ARRAYSIZE(parts); p++)
        for (PCSTR c = parts[p]; *c; c++) {
            CHAR ch = *c;
            if (p == 1 && ch >= 'A' && ch <= 'Z') ch += 32;          /* the name part ignores case */
            h ^= (UCHAR)ch;
            h *= 0x100000001b3ULL;
        }
    for (int i = 15; i >= 0; i--) { Out[i] = "0123456789abcdef"[h & 15]; h >>= 4; }
    Out[16] = 0;
}

BOOLEAN ShAccountHasPassword(int i) { return i >= 0 && (ULONG)i < ShAccountCount && ShAccounts[i].Hash[0]; }

BOOLEAN ShCheckPassword(int i, PCSTR Password)
{
    if (i < 0 || (ULONG)i >= ShAccountCount) return FALSE;
    if (!ShAccounts[i].Hash[0]) return !Password || !Password[0];
    CHAR h[17];
    ShHashPassword(ShAccounts[i].Folder, Password ? Password : "", h);
    return !strcmp(h, ShAccounts[i].Hash);
}

VOID ShSetPassword(int i, PCSTR Password)
{
    if (i < 0 || (ULONG)i >= ShAccountCount) return;
    if (!Password || !Password[0]) ShAccounts[i].Hash[0] = 0;
    else ShHashPassword(ShAccounts[i].Folder, Password, ShAccounts[i].Hash);
}

int ShFindAccount(PCSTR Name)
{
    for (ULONG i = 0; i < ShAccountCount; i++) if (!_stricmp(ShAccounts[i].Name, Name)) return (int)i;
    return -1;
}

ULONG ShAdminCount(VOID)
{
    ULONG n = 0;
    for (ULONG i = 0; i < ShAccountCount; i++) if (ShAccounts[i].Admin) n++;
    return n;
}

BOOLEAN ShIsAdmin(VOID) { return ShCurrentAccount < 0 || ShAccounts[ShCurrentAccount].Admin; }

/* names: 1-20 characters, none of \ / : * ? " < > | [ ] = and not all spaces */
BOOLEAN ShValidAccountName(PCSTR Name, PCHAR Why, ULONG WhySize)
{
    SIZE_T n = strlen(Name);
    BOOLEAN text = FALSE;
    for (PCSTR c = Name; *c; c++) {
        if (strchr("\\/:*?\"<>|[]=", *c) || (UCHAR)*c < 32) {
            _snprintf(Why, WhySize, "A user name can't contain any of these characters:\n\\ / : * ? \" < > | [ ] =");
            return FALSE;
        }
        if (*c != ' ') text = TRUE;
    }
    if (!n || !text) { _snprintf(Why, WhySize, "Type a name for the account."); return FALSE; }
    if (n > 20) { _snprintf(Why, WhySize, "A user name can be at most 20 characters long."); return FALSE; }
    return TRUE;
}

/* ------------------------------------------------------------ the file */
NTSTATUS ShSaveAccounts(VOID)
{
    static CHAR text[SH_MAX_ACCOUNTS * 160 + 128];
    int n = _snprintf(text, sizeof(text), "; ApexOS 2003 user accounts. Change them in Control Panel > User Accounts.\r\n");
    for (ULONG i = 0; i < ShAccountCount; i++) {
        SH_ACCOUNT *a = &ShAccounts[i];
        n += _snprintf(text + n, sizeof(text) - n, "[User]\r\nName=%s\r\nFolder=%s\r\nType=%s\r\nPassword=%s\r\nPicture=%u\r\n",
                       a->Name, a->Folder, a->Admin ? "Administrator" : "Standard", a->Hash, a->Picture);
    }
    NTSTATUS st = IoWriteWholeFile(USERS_INI, text, (ULONG)n);
    if (!NT_SUCCESS(st)) DbgPrint("Accounts: can't save users.ini (%08x)\n", st);
    return st;
}

static VOID MakeFolderName(PCSTR Name, PCHAR Out, ULONG Size)
{
    CHAR base[40];
    ULONG k = 0;
    for (PCSTR c = Name; *c && k < sizeof(base) - 1; c++) base[k++] = *c;
    while (k && base[k - 1] == ' ') k--;
    base[k] = 0;
    if (!k) strcpy(base, "User");
    for (ULONG n = 1; n < 100; n++) {
        if (n == 1) _snprintf(Out, Size, "%s", base);
        else _snprintf(Out, Size, "%s.%u", base, n);
        BOOLEAN used = !_stricmp(Out, "Default") || !_stricmp(Out, "Public");
        for (ULONG i = 0; i < ShAccountCount; i++) if (!_stricmp(ShAccounts[i].Folder, Out)) used = TRUE;
        if (!used) return;
    }
}

int ShCreateAccount(PCSTR Name, BOOLEAN Admin)
{
    if (ShAccountCount >= SH_MAX_ACCOUNTS || ShFindAccount(Name) >= 0) return -1;
    SH_ACCOUNT *a = &ShAccounts[ShAccountCount];
    memset(a, 0, sizeof(*a));
    strncpy(a->Name, Name, sizeof(a->Name) - 1);
    MakeFolderName(Name, a->Folder, sizeof(a->Folder));
    a->Admin = Admin;
    a->Picture = (ShAccountCount * 7) % SH_USER_PICTURES + 1;
    return (int)ShAccountCount++;
}

VOID ShDeleteAccount(int i)
{
    if (i < 0 || (ULONG)i >= ShAccountCount) return;
    for (ULONG k = (ULONG)i; k + 1 < ShAccountCount; k++) ShAccounts[k] = ShAccounts[k + 1];
    ShAccountCount--;
    if (ShCurrentAccount == i) ShCurrentAccount = -1;
    else if (ShCurrentAccount > i) ShCurrentAccount--;
}

/* name changes keep the folder (like Windows, C:\Users\<old name> stays) */
BOOLEAN ShRenameAccount(int i, PCSTR Name)
{
    if (i < 0 || (ULONG)i >= ShAccountCount) return FALSE;
    int other = ShFindAccount(Name);
    if (other >= 0 && other != i) return FALSE;
    strncpy(ShAccounts[i].Name, Name, sizeof(ShAccounts[i].Name) - 1);
    ShAccounts[i].Name[sizeof(ShAccounts[i].Name) - 1] = 0;
    if (i == ShCurrentAccount) strcpy(ShUserName, ShAccounts[i].Name);
    return TRUE;
}

VOID ShSelectAccount(int i)
{
    if (i < 0 || (ULONG)i >= ShAccountCount) return;
    ShCurrentAccount = i;
    strcpy(ShUserName, ShAccounts[i].Name);
    strcpy(ShUserFolder, ShAccounts[i].Folder);
    ShUserPictureIndex = ShAccounts[i].Picture;
}

/* reads users.ini; on the first boot after Setup, makes the account Setup asked for */
VOID ShLoadAccounts(VOID)
{
    ShAccountCount = 0;
    ShCurrentAccount = -1;
    PVOID data;
    ULONG size;
    if (NT_SUCCESS(IoReadWholeFile(USERS_INI, &data, &size))) {
        PCHAR p = data, end = p + size;
        SH_ACCOUNT *a = NULL;
        while (p < end) {
            PCHAR line = p;
            while (p < end && *p != '\n') p++;
            CHAR b[96];
            ULONG n = MIN((ULONG)(p - line), 95u);
            memcpy(b, line, n);
            b[n] = 0;
            if (n && b[n - 1] == '\r') b[n - 1] = 0;
            p++;
            if (!_stricmp(b, "[User]")) {
                a = ShAccountCount < SH_MAX_ACCOUNTS ? &ShAccounts[ShAccountCount++] : NULL;
                if (a) { memset(a, 0, sizeof(*a)); a->Picture = 1; }
                continue;
            }
            PCHAR eq = strchr(b, '=');
            if (!a || !eq) continue;
            *eq = 0;
            PCSTR v = eq + 1;
            if (!_stricmp(b, "Name")) strncpy(a->Name, v, sizeof(a->Name) - 1);
            else if (!_stricmp(b, "Folder")) strncpy(a->Folder, v, sizeof(a->Folder) - 1);
            else if (!_stricmp(b, "Type")) a->Admin = !_stricmp(v, "Administrator");
            else if (!_stricmp(b, "Password")) { if (strlen(v) == 16) strcpy(a->Hash, v); }
            else if (!_stricmp(b, "Picture")) { ULONG pv = 0; for (PCSTR q = v; *q >= '0' && *q <= '9'; q++) pv = pv * 10 + (ULONG)(*q - '0'); if (pv >= 1 && pv <= SH_USER_PICTURES) a->Picture = pv; }
        }
        ExFreePool(data);
        /* drop broken entries */
        for (ULONG i = 0; i < ShAccountCount;) {
            if (!ShAccounts[i].Name[0]) { ShDeleteAccount((int)i); continue; }
            if (!ShAccounts[i].Folder[0]) strcpy(ShAccounts[i].Folder, ShAccounts[i].Name);
            i++;
        }
        if (ShAccountCount && !ShAdminCount()) ShAccounts[0].Admin = TRUE;      /* never lock everyone out */
        DbgPrint("Accounts: %u in users.ini\n", ShAccountCount);
        return;
    }
    if (!ShUserName[0]) return;                           /* not installed: no accounts, like the disc */
    int i = ShCreateAccount(ShUserName, TRUE);
    if (i < 0) return;
    strncpy(ShAccounts[i].Folder, ShUserName, sizeof(ShAccounts[i].Folder) - 1);   /* where Setup put the desktop */
    for (PCHAR c = ShAccounts[i].Folder; *c; c++) if (strchr("\\/:*?\"<>|", *c)) *c = '_';
    ShAccounts[i].Picture = 1;
    ShSaveAccounts();
    DbgPrint("Accounts: made administrator \"%s\" from setup.ini\n", ShUserName);
}

/* who signs in without the Welcome screen: the only account, when it has no password */
int ShAutoLogonAccount(VOID)
{
    if (ShAccountCount == 1 && !ShAccounts[0].Hash[0]) return 0;
    return -1;
}
