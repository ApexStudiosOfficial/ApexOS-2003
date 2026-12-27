/*
 * installed.c - programs that come on their own discs (Apex Office...) and
 * are installed on drive C:, like Windows' Add/Remove Programs and App
 * Paths. C:\ApexOS\programs.ini lists each product, where it was put and
 * its programs; they join the built-in ones in the Start menu (in a folder
 * of their own), in Run, and as the programs that open their kinds of files.
 *
 * The programs themselves are Apex program files (.EXE), which the loader
 * (kernel/ldr) maps into memory and starts.
 */
#include "shell.h"
#include "appcompat.h"

#define PROGRAMS_INI L"C:\\ApexOS\\programs.ini"
#define MAX_RECS 32

typedef struct {
    CHAR Product[48], Name[48], Exe[32], File[64], Icon[64], Description[128], Extensions[64], Flags[32];
    WCHAR Path[260];
    PAPXIMAGE IconImage;
} IREC;

static IREC Recs[MAX_RECS];
static ULONG RecCount;
SH_PRODUCT ShProducts[SH_MAX_PRODUCTS];
ULONG ShProductCount;
CHAR ShProgramFolders[SH_MAX_FOLDERS][48];
ULONG ShProgramFolderCount;
static ULONG BuiltInCount;

static VOID Copy(PCHAR Dst, ULONG Size, PCSTR Src, ULONG Len)
{
    ULONG n = MIN(Len, Size - 1);
    memcpy(Dst, Src, n);
    Dst[n] = 0;
}

static VOID Parse(PCHAR Text)
{
    ShProductCount = 0;
    RecCount = 0;
    SH_PRODUCT *cur = NULL;
    for (PCHAR line = Text; line && *line;) {
        PCHAR next = strchr(line, '\n');
        if (next) *next++ = 0;
        ULONG n = (ULONG)strlen(line);
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
        if (line[0] == '[' && n > 9 && !_strnicmp(line + 1, "Product:", 8) && line[n - 1] == ']') {
            cur = ShProductCount < SH_MAX_PRODUCTS ? &ShProducts[ShProductCount++] : NULL;
            if (cur) { memset(cur, 0, sizeof(*cur)); Copy(cur->Name, sizeof(cur->Name), line + 9, n - 10); }
        } else if (cur) {
            PCHAR eq = strchr(line, '=');
            if (eq) {
                *eq = 0;
                PCSTR k = line, v = eq + 1;
                if (!_stricmp(k, "Publisher")) Copy(cur->Publisher, sizeof(cur->Publisher), v, (ULONG)strlen(v));
                else if (!_stricmp(k, "Version")) Copy(cur->Version, sizeof(cur->Version), v, (ULONG)strlen(v));
                else if (!_stricmp(k, "Installed")) Copy(cur->Installed, sizeof(cur->Installed), v, (ULONG)strlen(v));
                else if (!_stricmp(k, "Folder")) RtlAnsiToUnicode(cur->Folder, ARRAYSIZE(cur->Folder), v);
                else if (!_stricmp(k, "SizeKB")) { cur->SizeKB = 0; for (PCSTR d = v; *d >= '0' && *d <= '9'; d++) cur->SizeKB = cur->SizeKB * 10 + (ULONG)(*d - '0'); }
                else if (!_stricmp(k, "Program") && RecCount < MAX_RECS) {
                    /* Name|exe|FILE.EXE|ICON.AIM|description|.ext .ext|flags */
                    IREC *r = &Recs[RecCount];
                    memset(r, 0, sizeof(*r));
                    Copy(r->Product, sizeof(r->Product), cur->Name, (ULONG)strlen(cur->Name));
                    PCHAR f[7] = { 0 };
                    PCHAR p = (PCHAR)v;
                    for (int i = 0; i < 7 && p; i++) { f[i] = p; p = strchr(p, '|'); if (p) *p++ = 0; }
                    if (!f[0] || !f[1] || !f[2]) continue;
                    Copy(r->Name, sizeof(r->Name), f[0], (ULONG)strlen(f[0]));
                    Copy(r->Exe, sizeof(r->Exe), f[1], (ULONG)strlen(f[1]));
                    Copy(r->File, sizeof(r->File), f[2], (ULONG)strlen(f[2]));
                    if (f[3]) Copy(r->Icon, sizeof(r->Icon), f[3], (ULONG)strlen(f[3]));
                    if (f[4]) Copy(r->Description, sizeof(r->Description), f[4], (ULONG)strlen(f[4]));
                    if (f[5]) Copy(r->Extensions, sizeof(r->Extensions), f[5], (ULONG)strlen(f[5]));
                    if (f[6]) Copy(r->Flags, sizeof(r->Flags), f[6], (ULONG)strlen(f[6]));
                    WCHAR leaf[64];
                    RtlAnsiToUnicode(leaf, ARRAYSIZE(leaf), r->File);
                    ShJoinPath(r->Path, ARRAYSIZE(r->Path), cur->Folder, leaf);
                    RecCount++;
                }
            }
        }
        line = next;
    }
}

static VOID Build(VOID)
{
    /* keep how much the installed programs were used, by name */
    struct { CHAR Exe[32]; ULONG Uses; } uses[MAX_RECS];
    ULONG nu = 0;
    if (!BuiltInCount) BuiltInCount = ShProgramCount;
    for (ULONG i = BuiltInCount; i < ShProgramCount && nu < MAX_RECS; i++) {
        strncpy(uses[nu].Exe, ShPrograms[i].Exe, sizeof(uses[nu].Exe) - 1);
        uses[nu].Exe[sizeof(uses[nu].Exe) - 1] = 0;
        uses[nu++].Uses = ShProgramUses[i];
    }
    ShProgramCount = BuiltInCount;
    ShProgramFolderCount = 0;
    for (ULONG i = 0; i < RecCount && ShProgramCount < SH_MAX_PROGRAMS; i++) {
        IREC *r = &Recs[i];
        /* its Start menu folder is named after the product; "games" ones join Solitaire in Games */
        BOOLEAN game = strstr(r->Flags, "games") != NULL;
        ULONG f = 0;
        while (!game && f < ShProgramFolderCount && _stricmp(ShProgramFolders[f], r->Product)) f++;
        if (!game && f == ShProgramFolderCount && f < SH_MAX_FOLDERS) { strcpy(ShProgramFolders[f], r->Product); ShProgramFolderCount++; }
        if (!r->IconImage && r->Icon[0]) {
            WCHAR leaf[64], p[260];
            RtlAnsiToUnicode(leaf, ARRAYSIZE(leaf), r->Icon);
            wcscpy(p, r->Path);
            PWCHAR s = wcsrchr(p, L'\\');
            ULONG fl = (ULONG)strlen(r->File), pl = (ULONG)wcslen(p);
            if (strchr(r->Icon, '\\') && pl > fl) { p[pl - fl] = 0; wcscat(p, leaf); r->IconImage = ShLoadImageFile(p); }   /* "SUB\\ICON.AIM": from the product's folder */
            else if (s) { s[1] = 0; wcscat(p, leaf); r->IconImage = ShLoadImageFile(p); }
            if (!r->IconImage && s) { wcscpy(p, r->Path); s = wcsrchr(p, L'\\'); PCSTR il = strrchr(r->Icon, '\\'); WCHAR l2[64]; RtlAnsiToUnicode(l2, ARRAYSIZE(l2), il ? il + 1 : r->Icon); s[1] = 0; wcscat(p, l2); r->IconImage = ShLoadImageFile(p); }
        }
        if (!r->IconImage) r->IconImage = ShIcons.Setup;
        SH_PROGRAM *p = &ShPrograms[ShProgramCount];
        memset(p, 0, sizeof(*p));
        p->Name = r->Name;
        p->Exe = r->Exe;
        p->Description = r->Description;
        p->Icon = &r->IconImage;
        p->Category = game ? PC_GAMES : PC_INSTALLED;
        p->Folder = (UCHAR)MIN(f, SH_MAX_FOLDERS - 1);
        p->Path = r->Path;
        p->Extensions = r->Extensions[0] ? r->Extensions : NULL;
        ShProgramUses[ShProgramCount] = 0;
        for (ULONG u = 0; u < nu; u++) if (!_stricmp(uses[u].Exe, r->Exe)) ShProgramUses[ShProgramCount] = uses[u].Uses;
        ShProgramCount++;
    }
    /* a product's icon: PRODUCT.AIM in its folder, or its first program's */
    static struct { WCHAR Folder[200]; PAPXIMAGE Icon; } own[SH_MAX_PRODUCTS];
    for (ULONG k = 0; k < ShProductCount; k++) {
        ShProducts[k].Icon = NULL;
        BOOLEAN known = FALSE;
        for (ULONG o = 0; o < SH_MAX_PRODUCTS && own[o].Folder[0]; o++)
            if (!_wcsicmp(own[o].Folder, ShProducts[k].Folder)) { ShProducts[k].Icon = own[o].Icon; known = TRUE; break; }
        if (!known) {
            WCHAR ip[260];
            ShJoinPath(ip, ARRAYSIZE(ip), ShProducts[k].Folder, L"PRODUCT.AIM");
            PAPXIMAGE ic = ShLoadImageFile(ip);
            for (ULONG o = 0; o < SH_MAX_PRODUCTS; o++)
                if (!own[o].Folder[0]) { wcsncpy(own[o].Folder, ShProducts[k].Folder, 199); own[o].Icon = ic; break; }
            ShProducts[k].Icon = ic;
        }
        if (ShProducts[k].Icon) continue;
        for (ULONG i = 0; i < RecCount; i++) if (!_stricmp(Recs[i].Product, ShProducts[k].Name)) { ShProducts[k].Icon = Recs[i].IconImage; break; }
    }
}

VOID ShLoadInstalledPrograms(VOID)
{
    PVOID data;
    ULONG size;
    for (ULONG i = 0; i < RecCount; i++) if (Recs[i].IconImage && Recs[i].IconImage != ShIcons.Setup) { /* kept: Start menu may still show it */ }
    RecCount = 0;
    ShProductCount = 0;
    if (!KeHasBootOption("/NODISK") && NT_SUCCESS(IoReadWholeFile(PROGRAMS_INI, &data, &size))) {
        PCHAR t = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'tsnI');
        if (t) {
            memcpy(t, data, size);
            t[size] = 0;
            Parse(t);
            ExFreePool(t);
        }
        ExFreePool(data);
    }
    Build();
    if (RecCount) DbgPrint("Shell: %u installed programs in %u products\n", RecCount, ShProductCount);
}

/* Apex Plus (Milestone 28): what its Setup added to this ApexOS, in PLUS.INI in its folder
   ("Parts=Themes,Games,ThemeCreator,MediaCenter"); uninstalling it takes the folder, and them */
static ULONG PlusParts;
static BOOLEAN PlusKnown;
ULONG ShPlusParts(VOID)
{
    if (PlusKnown) return PlusParts;
    PlusKnown = TRUE;
    PlusParts = 0;
    PVOID d;
    ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(SH_PLUS_FOLDER L"\\PLUS.INI", &d, &n))) return 0;
    static const struct { PCSTR Name; ULONG Bit; } parts[] = {
        { "ThemeCreator", PLUS_THEMECREATOR }, { "MediaCenter", PLUS_MEDIACENTER }, { "Themes", PLUS_THEMES }, { "Games", PLUS_GAMES },
    };
    PCHAR t = d;
    for (ULONG i = 0; i < n; i++) {
        if (i && t[i - 1] != '\n' && t[i - 1] != ',' && t[i - 1] != '=') continue;
        for (ULONG k = 0; k < ARRAYSIZE(parts); k++) {
            ULONG l = (ULONG)strlen(parts[k].Name);
            if (i + l <= n && !_strnicmp(t + i, parts[k].Name, l) && (i + l == n || t[i + l] == ',' || t[i + l] == '\r' || t[i + l] == '\n'))
                PlusParts |= parts[k].Bit;
        }
    }
    ExFreePool(d);
    return PlusParts;
}
BOOLEAN ShPlusHas(ULONG Part) { return (ShPlusParts() & Part) != 0; }

static BOOLEAN LiveKnown;
static ULONG LiveParts;
BOOLEAN ShLiveHas(ULONG Part)
{
    if (!LiveKnown) {
        LiveKnown = TRUE;
        LiveParts = 0;
        PVOID d;
        ULONG n;
        if (NT_SUCCESS(IoReadWholeFile(SH_LIVE_FOLDER L"\\LIVE.INI", &d, &n))) {
            static const struct { PCSTR Name; ULONG Bit; } parts[] = { { "Toolbar", LIVE_TOOLBAR }, { "FamilyControls", LIVE_FAMILY }, { "Chat", LIVE_CHAT } };
            PCHAR t = d;
            for (ULONG i = 0; i < n; i++) {
                if (i && t[i - 1] != '\n' && t[i - 1] != ',' && t[i - 1] != '=') continue;
                for (ULONG k = 0; k < ARRAYSIZE(parts); k++) {
                    ULONG l = (ULONG)strlen(parts[k].Name);
                    if (i + l <= n && !_strnicmp(t + i, parts[k].Name, l) && (i + l == n || t[i + l] == ',' || t[i + l] == '\r' || t[i + l] == '\n'))
                        LiveParts |= parts[k].Bit;
                }
            }
            ExFreePool(d);
        }
    }
    return (LiveParts & Part) != 0;
}

VOID ShInstalledChanged(VOID)
{
    PlusKnown = FALSE;
    LiveKnown = FALSE;
    /* Apex Plus gone (or its themes): off its theme, onto the edition's usual one */
    if (!ShThemeAllowed(ShSettings.Theme)) ShApplyThemeEx(ShFirstAllowedTheme(ShEffectiveEdition()));
    ShThemesChanged();
    ShLoadInstalledPrograms();
    ShInvalidateStartMenu();
    ShInvalidateWindow(&AppWizWindow);
    ShProgramsChanged();
}

static NTSTATUS Save(VOID)
{
    ULONG cap = 4096 + RecCount * 512;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, cap, 'tsnI');
    if (!t) return STATUS_INSUFFICIENT_RESOURCES;
    ULONG n = (ULONG)_snprintf(t, cap, "; Programs installed on this computer. Uninstall them from Control Panel, Programs and Features.\r\n");
    for (ULONG k = 0; k < ShProductCount && n < cap; k++) {
        SH_PRODUCT *p = &ShProducts[k];
        CHAR folder[200];
        ShUtf16ToUtf8(folder, sizeof(folder), p->Folder, (ULONG)wcslen(p->Folder));
        n += (ULONG)_snprintf(t + n, cap - n, "\r\n[Product:%s]\r\nPublisher=%s\r\nVersion=%s\r\nFolder=%s\r\nSizeKB=%u\r\nInstalled=%s\r\n",
                              p->Name, p->Publisher, p->Version, folder, p->SizeKB, p->Installed);
        for (ULONG i = 0; i < RecCount && n < cap; i++) {
            IREC *r = &Recs[i];
            if (_stricmp(r->Product, p->Name)) continue;
            n += (ULONG)_snprintf(t + n, cap - n, "Program=%s|%s|%s|%s|%s|%s|%s\r\n", r->Name, r->Exe, r->File, r->Icon, r->Description, r->Extensions, r->Flags);
        }
    }
    NTSTATUS st = IoWriteWholeFile(PROGRAMS_INI, t, MIN(n, cap));
    ExFreePool(t);
    return st;
}

/* the Milestone 13 call: programs without Flags */
/* Milestone 38: the next ShInstallProduct(Ex) leaves the desktop alone; Setup asks afterwards */
static BOOLEAN NoDesktop;
VOID ShInstallOptions(ULONG Flags) { NoDesktop = (Flags & SH_INSTALL_NO_DESKTOP) != 0; }

/* this account's Shortcuts.ini: Product has had its chance at desktop shortcuts */
static VOID MarkShortcutsSeen(PCSTR Product)
{
    WCHAR prof[260], list[300];
    if (!ShGetUserFolder(NULL, prof, ARRAYSIZE(prof), FALSE)) return;
    ShJoinPath(list, ARRAYSIZE(list), prof, L"Shortcuts.ini");
    PCHAR old = NULL;
    ULONG oldLen = 0, pl = (ULONG)strlen(Product);
    IoReadWholeFile(list, (PVOID *)&old, &oldLen);
    for (ULONG i = 0; old && i + pl <= oldLen; i++)
        if ((i == 0 || old[i - 1] == '\n') && !_strnicmp(old + i, Product, pl) && (i + pl == oldLen || old[i + pl] == '\r' || old[i + pl] == '\n')) {
            ExFreePool(old);
            return;
        }
    PCHAR all = ExAllocatePoolWithTag(NonPagedPool, oldLen + pl + 3, 'tsnI');
    if (all) {
        if (old) memcpy(all, old, oldLen);
        memcpy(all + oldLen, Product, pl);
        memcpy(all + oldLen + pl, "\r\n", 2);
        IoWriteWholeFile(list, all, oldLen + pl + 2);
        ExFreePool(all);
    }
    if (old) ExFreePool(old);
}

/* icons on the desktop for an installed product's programs (games too; not services that start by themselves) */
ULONG ShProductDesktopShortcuts(PCSTR Product)
{
    WCHAR desk[260];
    ULONG made = 0;
    if (!ShGetDesktopPath(desk, ARRAYSIZE(desk), TRUE)) return 0;
    for (ULONG i = 0; i < RecCount; i++)
        if (!_stricmp(Recs[i].Product, Product) && !strstr(Recs[i].Flags, "startup") && !strstr(Recs[i].Flags, "setup") && NT_SUCCESS(ShCreateShortcut(desk, Recs[i].Name, Recs[i].Exe))) made++;
    if (made) ShFilesChanged();
    return made;
}

/* "Put icons on the desktop?" at the end of a Setup (Milestone 38) */
typedef struct { CHAR Products[8][48]; ULONG Count; } ASK_ICONS;
static VOID IconsAnswer(PVOID Ctx, int Button)
{
    ASK_ICONS *a = Ctx;
    if (Button == 0) for (ULONG i = 0; i < a->Count; i++) ShProductDesktopShortcuts(a->Products[i]);
    ExFreePool(a);
}
VOID ShAskDesktopIcons(PSHWINDOW Owner, PCSTR Title, const PCSTR *Products, ULONG Count)
{
    ASK_ICONS *a = ExAllocatePoolZero(NonPagedPool, sizeof(ASK_ICONS), 'tsnI');
    if (!a || !Count) { if (a) ExFreePool(a); return; }
    for (ULONG i = 0; i < Count && i < 8; i++) { strncpy(a->Products[i], Products[i], 47); a->Count++; }
    CHAR m[200];
    _snprintf(m, sizeof(m), "Would you like icons for %s on the desktop?\n\nThey're on the Start menu either way.", Title);
    static PCSTR const b[] = { "Yes", "No" };
    ShMessageBox(Owner, Owner && Owner->Title ? Owner->Title : "Setup", m, MB_ICON_QUESTION, b, 2, 0, 1, IconsAnswer, a);
}

NTSTATUS ShInstallProduct(PCSTR Product, PCSTR Publisher, PCSTR Version, PCWSTR Folder, ULONG SizeKB,
                          const SH_INSTALL_PROGRAM *Programs, ULONG Count)
{
    SH_INSTALL_PROGRAM_EX ex[MAX_RECS];
    if (Count > MAX_RECS) Count = MAX_RECS;
    for (ULONG i = 0; i < Count; i++) {
        memcpy(&ex[i], &Programs[i], sizeof(SH_INSTALL_PROGRAM));
        ex[i].Flags = NULL;
    }
    /* the Milestone 17 Guest Additions disc passed the 7-field layout here (one program, with Flags) */
    if (Count == 1 && !_stricmp(Product, "Apex Guest Additions")) ex[0].Flags = ((const SH_INSTALL_PROGRAM_EX *)Programs)->Flags;
    return ShInstallProductEx(Product, Publisher, Version, Folder, SizeKB, ex, Count);
}

NTSTATUS ShInstallProductEx(PCSTR Product, PCSTR Publisher, PCSTR Version, PCWSTR Folder, ULONG SizeKB,
                            const SH_INSTALL_PROGRAM_EX *Programs, ULONG Count)
{
    if (!Product || !Folder || (Count && !Programs)) return STATUS_INVALID_PARAMETER;
    {                                       /* System Restore (Milestone 27): a point from before it */
        CHAR d[80];
        _snprintf(d, sizeof(d), "Installed %s", Product);
        ShCreateRestorePoint(d, "Install");
    }
    /* replace an older install of the same product */
    ULONG k = 0;
    while (k < ShProductCount && _stricmp(ShProducts[k].Name, Product)) k++;
    if (k == ShProductCount) {
        if (ShProductCount >= SH_MAX_PRODUCTS) return STATUS_INSUFFICIENT_RESOURCES;
        ShProductCount++;
    }
    SH_PRODUCT *p = &ShProducts[k];
    memset(p, 0, sizeof(*p));
    Copy(p->Name, sizeof(p->Name), Product, (ULONG)strlen(Product));
    Copy(p->Publisher, sizeof(p->Publisher), Publisher ? Publisher : "", Publisher ? (ULONG)strlen(Publisher) : 0);
    Copy(p->Version, sizeof(p->Version), Version ? Version : "", Version ? (ULONG)strlen(Version) : 0);
    wcsncpy(p->Folder, Folder, ARRAYSIZE(p->Folder) - 1);
    p->SizeKB = SizeKB;
    TIME_FIELDS tf;
    if (HalQueryRealTimeClock(&tf)) _snprintf(p->Installed, sizeof(p->Installed), "%u/%u/%u", tf.Month, tf.Day, tf.Year);
    /* its programs */
    ULONG o = 0;
    for (ULONG i = 0; i < RecCount; i++) if (_stricmp(Recs[i].Product, Product)) Recs[o++] = Recs[i];
    RecCount = o;
    for (ULONG i = 0; i < Count && RecCount < MAX_RECS; i++) {
        IREC *r = &Recs[RecCount++];
        memset(r, 0, sizeof(*r));
        const SH_INSTALL_PROGRAM_EX *g = &Programs[i];
        if (!g->Name || !g->Exe || !g->File) { RecCount--; continue; }
        Copy(r->Product, sizeof(r->Product), Product, (ULONG)strlen(Product));
        Copy(r->Name, sizeof(r->Name), g->Name, (ULONG)strlen(g->Name));
        Copy(r->Exe, sizeof(r->Exe), g->Exe, (ULONG)strlen(g->Exe));
        Copy(r->File, sizeof(r->File), g->File, (ULONG)strlen(g->File));
        if (g->Icon) Copy(r->Icon, sizeof(r->Icon), g->Icon, (ULONG)strlen(g->Icon));
        if (g->Description) Copy(r->Description, sizeof(r->Description), g->Description, (ULONG)strlen(g->Description));
        if (g->Extensions) Copy(r->Extensions, sizeof(r->Extensions), g->Extensions, (ULONG)strlen(g->Extensions));
        if (g->Flags) Copy(r->Flags, sizeof(r->Flags), g->Flags, (ULONG)strlen(g->Flags));
    }
    NTSTATUS st = Save();
    ShInstalledChanged();
    /* a shortcut on the desktop for each program, like Windows installers make (not for services);
       Setups since Milestone 38 ask first (ShInstallOptions, ShAskDesktopIcons) */
    WCHAR desk[260];
    if (NT_SUCCESS(st) && NoDesktop) {
        NoDesktop = FALSE;
        MarkShortcutsSeen(Product);                 /* nor made later, when another account first logs on here */
    } else if (NT_SUCCESS(st) && ShGetDesktopPath(desk, ARRAYSIZE(desk), TRUE)) {
        for (ULONG i = 0; i < Count; i++)
            if (Programs[i].Name && Programs[i].Exe && (!Programs[i].Flags || (!strstr(Programs[i].Flags, "startup") && !strstr(Programs[i].Flags, "games") && !strstr(Programs[i].Flags, "setup"))))
                ShCreateShortcut(desk, Programs[i].Name, Programs[i].Exe);
        ShMakeMissingShortcuts();           /* and remember this product has had them */
        ShFilesChanged();
    }
    DbgPrint("Shell: installed %s (%u programs): %x\n", Product, Count, st);
    return st;
}

NTSTATUS ShDeleteTree(PCWSTR Path)
{
    HANDLE h;
    NTSTATUS st = ZwOpenFile(&h, Path, 0);
    if (!NT_SUCCESS(st)) return st;
    FILE_STANDARD_INFORMATION si;
    ZwQueryInformationFile(h, &si, sizeof(si), FileStandardInformation);
    if (si.Directory) {
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'tsnI');
        PWCHAR child = ExAllocatePoolWithTag(NonPagedPool, 260 * 2, 'tsnI');
        ULONG got;
        while (buf && child && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, TRUE, TRUE, &got))) {
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            WCHAR name[128];
            ULONG n = MIN(d->FileNameLength / 2, 127u);
            memcpy(name, d->FileName, n * 2);
            name[n] = 0;
            ShJoinPath(child, 260, Path, name);
            st = ShDeleteTree(child);
            if (!NT_SUCCESS(st)) break;
        }
        if (buf) ExFreePool(buf);
        if (child) ExFreePool(child);
        if (!NT_SUCCESS(st)) { ZwClose(h); return st; }
    }
    FILE_DISPOSITION_INFORMATION del = { TRUE };
    st = ZwSetInformationFile(h, &del, sizeof(del), FileDispositionInformation);
    ZwClose(h);
    return st;
}

NTSTATUS ShUninstallProduct(PCSTR Product)
{
    ULONG k = 0;
    while (k < ShProductCount && _stricmp(ShProducts[k].Name, Product)) k++;
    if (k == ShProductCount) return STATUS_NOT_FOUND;
    WCHAR folder[200];
    wcscpy(folder, ShProducts[k].Folder);
    /* close its windows? they belong to the loaded program, which stays in memory until restart */
    NTSTATUS st = folder[0] ? ShDeleteTree(folder) : STATUS_SUCCESS;
    if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) st = STATUS_SUCCESS;
    /* its desktop shortcuts go with it */
    WCHAR desk[260];
    if (ShGetDesktopPath(desk, ARRAYSIZE(desk), FALSE))
        for (ULONG i = 0; i < RecCount; i++) if (!_stricmp(Recs[i].Product, Product)) ShDeleteShortcutsTo(desk, Recs[i].Exe);
    for (ULONG i = k; i + 1 < ShProductCount; i++) ShProducts[i] = ShProducts[i + 1];
    ShProductCount--;
    ULONG o = 0;
    for (ULONG i = 0; i < RecCount; i++) if (_stricmp(Recs[i].Product, Product)) Recs[o++] = Recs[i];
    RecCount = o;
    NTSTATUS s2 = Save();
    ShInstalledChanged();
    ShFilesChanged();
    DbgPrint("Shell: uninstalled %s: %x %x\n", Product, st, s2);
    return NT_SUCCESS(st) ? s2 : st;
}

BOOLEAN ShProductInstalled(PCSTR Product)
{
    for (ULONG i = 0; i < ShProductCount; i++) if (!_stricmp(ShProducts[i].Name, Product)) return TRUE;
    return FALSE;
}

/* programs installed to start with ApexOS, like services (Apex Guest Additions): each is started
   once, told so by the document "/startup", and decides for itself whether there's work to do */
VOID ShRunStartupPrograms(VOID)
{
    for (ULONG i = 0; i < RecCount; i++) {
        if (!strstr(Recs[i].Flags, "startup")) continue;
        DbgPrint("Shell: starting %s (%s)\n", Recs[i].Name, Recs[i].Product);
        ShRunProgramFile(Recs[i].Path, L"/startup", FALSE);
    }
}

const SH_PROGRAM *ShProgramForFile(PCWSTR Name)
{
    PCWSTR dot = wcsrchr(Name, L'.');
    if (!dot || !dot[1]) return NULL;
    CHAR ext[16];
    ShUtf16ToUtf8(ext, sizeof(ext), dot, (ULONG)wcslen(dot));
    ULONG el = (ULONG)strlen(ext);
    for (ULONG i = BuiltInCount; i < ShProgramCount; i++) {
        PCSTR e = ShPrograms[i].Extensions;
        while (e && *e) {
            while (*e == ' ') e++;
            PCSTR s = e;
            while (*e && *e != ' ') e++;
            if ((ULONG)(e - s) == el && !_strnicmp(s, ext, el)) return &ShPrograms[i];
        }
    }
    return NULL;
}

BOOLEAN W32IsWindowsProgram(PCWSTR Path);
#ifdef __x86_64__
int __attribute__((ms_abi)) W32Swprintf(PWCHAR Out, ULONG Max, PCWSTR Fmt, ...);
#else
int W32Swprintf(PWCHAR Out, ULONG Max, PCWSTR Fmt, ...);
#endif
NTSTATUS W32StartProcess(PCWSTR Path, PCWSTR CommandLine, PCWSTR Directory, BOOLEAN Elevated, PULONG Pid, BOOLEAN ShowErrors);

static NTSTATUS RunWin32(PCWSTR Path, PCWSTR Args, BOOLEAN QuoteArgs, BOOLEAN Elevated)
{
    static WCHAR cmd[260 * 2 + 8], dir[260];
    if (Args && *Args) W32Swprintf(cmd, ARRAYSIZE(cmd), QuoteArgs ? L"\"%s\" \"%s\"" : L"\"%s\" %s", Path, Args);
    else W32Swprintf(cmd, ARRAYSIZE(cmd), L"\"%s\"", Path);
    cmd[ARRAYSIZE(cmd) - 1] = 0;
    wcsncpy(dir, Path, 259);
    dir[259] = 0;
    PWCHAR sl = wcsrchr(dir, L'\\');
    if (sl) { if (sl == dir + 2) sl[1] = 0; else *sl = 0; }
    return W32StartProcess(Path, cmd, dir, Elevated, NULL, TRUE);
}

/* a program with a command line typed for it (the Run box): Windows programs get it as it was typed */
/* Family Controls: an installer started by a controlled account waits for a parent's password,
   then runs as administrator */
static struct { WCHAR Path[260], Args[260], Doc[260]; BOOLEAN HasArgs; } Pending;
static VOID RunPending(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (W32IsWindowsProgram(Pending.Path)) RunWin32(Pending.Path, Pending.HasArgs ? Pending.Args : Pending.Doc, !Pending.HasArgs, TRUE);
    else ShRunProgramFile(Pending.Path, Pending.Doc, TRUE);
}
static BOOLEAN FamilyHold(PCWSTR Path, PCWSTR Args, PCWSTR Document)
{
    CHAR leaf[96];
    PCWSTR l = ShLeafName(Path);
    ShUtf16ToUtf8(leaf, sizeof(leaf), l, (ULONG)wcslen(l));
    PCHAR dot = strrchr(leaf, '.');
    if (dot) *dot = 0;
    wcsncpy(Pending.Path, Path, 259);
    Pending.Path[259] = 0;
    Pending.HasArgs = Args != NULL;
    Pending.Args[0] = Pending.Doc[0] = 0;
    if (Args) wcsncpy(Pending.Args, Args, 259);
    if (Document) wcsncpy(Pending.Doc, Document, 259);
    Pending.Args[259] = Pending.Doc[259] = 0;
    if (!FamilyMayRun(leaf, FALSE, RunPending, NULL)) return TRUE;           /* blocked by name */
    return !FamilyInstallCheck(Path, RunPending, NULL);                      /* asks for a password */
}

NTSTATUS ShRunProgramArgs(PCWSTR Path, PCWSTR Args, PCWSTR Document)
{
    if (FamilyActive() && FamilyHold(Path, Args, Document)) return STATUS_PENDING;
    if (W32IsWindowsProgram(Path)) return RunWin32(Path, Args, FALSE, FALSE);
    return ShRunProgramFile(Path, Document, FALSE);
}

/* Properties > Compatibility: "Run this program as an administrator" asks first */
typedef struct { WCHAR Path[260], Doc[260]; } COMPAT_RUN;
static VOID CompatElevated(PVOID Ctx, BOOLEAN Allowed)
{
    COMPAT_RUN *r = Ctx;
    if (Allowed) ShRunProgramFile(r->Path, r->Doc[0] ? r->Doc : NULL, TRUE);
    ExFreePool(r);
}

NTSTATUS ShRunProgramFile(PCWSTR Path, PCWSTR Document, BOOLEAN Elevated)
{
    if (!Elevated) {
        UCHAR mode, flags;
        COMPAT_RUN *r;
        if (CompatLookup(Path, &mode, &flags) && (flags & COMPAT_ADMIN) && (r = ExAllocatePoolZero(NonPagedPool, sizeof(*r), 'pmoC')) != NULL) {
            wcsncpy(r->Path, Path, 259);
            if (Document) wcsncpy(r->Doc, Document, 259);
            CHAR n[128];
            PCWSTR leaf = ShLeafName(Path);
            ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
            ShElevate(n, ShIcons.Setup, CompatElevated, r);
            return STATUS_PENDING;
        }
    }
    if (!Elevated && FamilyActive() && FamilyHold(Path, NULL, Document)) return STATUS_PENDING;
    /* a program made for Windows runs in the Win32 subsystem (apexwin/w32) */
    if (W32IsWindowsProgram(Path)) return RunWin32(Path, Document, TRUE, Elevated);
    PVOID base;
    PAPEX_PROGRAM_ENTRY entry;
    BOOLEAN first;
    CHAR err[200];
    NTSTATUS st = LdrLoadProgram(Path, &base, &entry, &first, err, sizeof(err));
    if (!NT_SUCCESS(st)) {
        CHAR m[480], n[200];
        PCWSTR leaf = ShLeafName(Path);
        ShUtf16ToUtf8(n, sizeof(n), leaf, (ULONG)wcslen(leaf));
        _snprintf(m, sizeof(m), "%s\n\n%s", n, err[0] ? err : "The program couldn't be started.");
        ShErrorBox(NULL, "Program Error", m);
        DbgPrint("Shell: can't start %S: %x %s\n", Path, st, err);
        return st;
    }
    WCHAR folder[260];
    wcsncpy(folder, Path, 259);
    folder[259] = 0;
    PWCHAR s = wcsrchr(folder, L'\\');
    if (s) *s = 0;
    APEX_PROGRAM_ARGS a;
    memset(&a, 0, sizeof(a));
    a.Size = sizeof(a);
    a.Version = APEX_PROGRAM_VERSION;
    a.ImagePath = Path;
    a.Folder = folder;
    a.Document = Document && *Document ? Document : NULL;
    a.ImageBase = base;
    a.FirstRun = first;
    a.Elevated = Elevated;
    st = entry(&a);
    if (!NT_SUCCESS(st)) DbgPrint("Shell: %S returned %x\n", Path, st);
    return st;
}

/* shortcuts for programs installed before this account first saw the desktop (or before
   ApexOS made shortcuts): each product once per account, so a shortcut someone deleted stays
   deleted. C:\Users\<you>\Shortcuts.ini remembers which products have had theirs. */
VOID ShMakeMissingShortcuts(VOID)
{
    WCHAR prof[260], list[300], desk[260];
    if (!RecCount || !ShGetUserFolder(NULL, prof, ARRAYSIZE(prof), FALSE) || !ShGetDesktopPath(desk, ARRAYSIZE(desk), TRUE)) return;
    ShJoinPath(list, ARRAYSIZE(list), prof, L"Shortcuts.ini");
    PCHAR old = NULL;
    ULONG oldLen = 0;
    IoReadWholeFile(list, (PVOID *)&old, &oldLen);
    CHAR add[1024];
    ULONG n = 0;
    BOOLEAN made = FALSE;
    for (ULONG k = 0; k < ShProductCount; k++) {
        PCSTR prod = ShProducts[k].Name;
        BOOLEAN seen = FALSE;
        ULONG pl = (ULONG)strlen(prod);
        for (ULONG i = 0; old && i + pl <= oldLen && !seen; i++)
            if ((i == 0 || old[i - 1] == '\n') && !_strnicmp(old + i, prod, pl) && (i + pl == oldLen || old[i + pl] == '\r' || old[i + pl] == '\n')) seen = TRUE;
        if (seen) continue;
        for (ULONG i = 0; i < RecCount; i++) {
            if (_stricmp(Recs[i].Product, prod) || strstr(Recs[i].Flags, "startup") || strstr(Recs[i].Flags, "games") || strstr(Recs[i].Flags, "setup")) continue;
            if (NT_SUCCESS(ShCreateShortcut(desk, Recs[i].Name, Recs[i].Exe))) made = TRUE;
        }
        if (n + pl + 3 < sizeof(add)) n += (ULONG)_snprintf(add + n, sizeof(add) - n, "%s\r\n", prod);
    }
    if (n) {
        PCHAR all = ExAllocatePoolWithTag(NonPagedPool, oldLen + n + 1, 'tsnI');
        if (all) {
            if (old) memcpy(all, old, oldLen);
            memcpy(all + oldLen, add, n);
            IoWriteWholeFile(list, all, oldLen + n);
            ExFreePool(all);
        }
    }
    if (old) ExFreePool(old);
    if (made) DbgPrint("Shell: desktop shortcuts made for installed programs\n");
}
