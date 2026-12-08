/*
 * prodkey.c - Apex99 product keys (and the editions underneath: Apex99 is one product, which the
 * code underneath, shared with ApexOS, calls Professional on x86).
 *
 * A key is 25 characters, XXXXX-XXXXX-XXXXX-XXXXX-XXXXX, from the 24 letters and
 * digits that can't be mistaken for each other (BCDFGHJKMPQRTVWXY2346789, the set
 * Windows uses). The first 20 are free; the third picks the edition (its index mod 3:
 * Home, Professional, Workstation); the last 5 are a check, FNV-1a (32-bit) of
 * "ApexOS-15:" and the first 20, mod 24^5, in base 24. tools/mkkeys.py makes keys.
 *
 * ApexOS Server keys have the same shape, with the salt "ApexOS-Server:" (any third
 * character): a client key isn't a server key and the other way round.
 *
 * It's a checksum, not cryptography: a key can be made by anyone who reads this file,
 * which is fine for a hobby system. Setup asks for one, like Windows Setup does.
 */
#include "shell.h"

static const CHAR KeyAlphabet[] = "BCDFGHJKMPQRTVWXY2346789";
const PCSTR ShEditionNames[ED_COUNT] = { "Home", "Professional", "Workstation", "Server", "Media Center", "Ultimate", "Starter",
                                         "Enterprise", "Business", "Embedded", "Student", "Educator" };
const PCSTR ShArchNames[2] = { "x86", "x86-64" };
BOOLEAN ShServerDisc;                         /* the ApexOS Server disc (its \\APEX\\SERVER.INI) */
#ifdef __x86_64__
int ShDiscEdition = ED_NONE, ShDiscArch = ARCH_X64;     /* the system's own architecture until a disc says */
#else
int ShDiscEdition = ED_NONE, ShDiscArch = ARCH_X86;
#endif
int  ShEdition = ED_NONE;
CHAR ShComponents[200];

static int AlphaIndex(CHAR c)
{
    if (c >= 'a' && c <= 'z') c -= 32;
    for (int i = 0; i < 24; i++) if (KeyAlphabet[i] == c) return i;
    return -1;
}

/* the 25 key characters from what was typed (dashes and spaces skipped), 0 if not 25 */
static ULONG KeyChars(PCSTR In, PCHAR Out)
{
    ULONG n = 0;
    for (PCSTR p = In; *p; p++) {
        if (*p == '-' || *p == ' ') continue;
        if (n >= 25) return 0;
        CHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        Out[n++] = c;
    }
    Out[n] = 0;
    return n;
}

static BOOLEAN KeySums(PCSTR k, PCSTR Salt)
{
    ULONG h = 0x811C9DC5;
    for (const CHAR *p = Salt; *p; p++) { h ^= (UCHAR)*p; h *= 0x01000193; }
    for (int i = 0; i < 20; i++) { h ^= (UCHAR)k[i]; h *= 0x01000193; }
    h %= 24u * 24 * 24 * 24 * 24;
    for (int i = 24; i >= 20; i--) {
        if (k[i] != KeyAlphabet[h % 24]) return FALSE;
        h /= 24;
    }
    return TRUE;
}

/* Milestone 20 keys belong to one edition and one architecture: the salt is
   "ApexOS-20:<edition>:<architecture>:" (tools/mkkeys.py). Older keys still identify the edition of
   a system installed with one, but Setup no longer takes them. */
int ShCheckProductKeyEx(PCSTR Key, int *Arch)
{
    /* ApexOS 2003 has one kind of key: the salt "ApexOS 2003:" (tools/mkkeys.py product "ApexOS 2003"). It is
       what ApexOS calls Professional (x86) underneath. */
    CHAR k[32];
    if (Arch) *Arch = ARCH_X86;
    if (!Key || KeyChars(Key, k) != 25) return ED_NONE;
    for (int i = 0; i < 25; i++) if (AlphaIndex(k[i]) < 0) return ED_NONE;
    if (KeySums(k, "ApexOS 2003:")) return ED_PROFESSIONAL;
    return ED_NONE;
}

int ShCheckProductKey(PCSTR Key) { return ShCheckProductKeyEx(Key, NULL); }

/* which edition this disc is: \APEX\EDITION.INI ("Edition=Professional", "Arch=x86"), kept in
   C:\ApexOS after Setup */
VOID ShLoadDiscEdition(VOID)
{
    PCHAR d;
    ULONG len;
    if (NT_SUCCESS(IoReadWholeFile(L"\\SystemRoot\\EDITION.INI", (PVOID *)&d, &len))) {
        for (ULONG i = 0; i < len; i++) {
            if (i && d[i - 1] != '\n') continue;
            CHAR v[40];
            ULONG n = 0, j;
            if (!_strnicmp(d + i, "Edition=", 8)) j = i + 8;
            else if (!_strnicmp(d + i, "Arch=", 5)) j = i + 5;
            else continue;
            while (j < len && d[j] != '\r' && d[j] != '\n' && n + 1 < sizeof(v)) v[n++] = d[j++];
            v[n] = 0;
            if (d[i] == 'E' || d[i] == 'e') { for (int e = 0; e < ED_COUNT; e++) if (!_stricmp(v, ShEditionNames[e]) || (e == ED_MEDIACENTER && !_stricmp(v, "MediaCenter"))) ShDiscEdition = e; }
            else ShDiscArch = !_stricmp(v, "x86-64") || !_stricmp(v, "x64") ? ARCH_X64 : ARCH_X86;
        }
        ExFreePool(d);
    }
    HANDLE h;
    IO_STATUS_BLOCK io;
    if (NT_SUCCESS(ZwCreateFile(&h, L"\\SystemRoot\\SERVER.INI", FILE_OPEN, 0, 0, &io))) { ShDiscEdition = ED_SERVER; ZwClose(h); }
    ShServerDisc = ShDiscEdition == ED_SERVER;
}

/* what this installation is: its key's edition; running from a disc, the disc's (everything a
   client disc has, or Server); an ApexOS from before keys: Workstation (everything) */
int ShEffectiveEdition(VOID)
{
    if (ShEdition != ED_NONE) return ShEdition;
    if (ShDiscEdition != ED_NONE) return ShDiscEdition;
    return ShServerDisc ? ED_SERVER : ED_WORKSTATION;
}

BOOLEAN ShEditionHas(ULONG Feature)
{
    int e = ShEffectiveEdition();
    /* Enterprise and Business (Milestone 38) have everything in Professional and Workstation;
       Embedded is Starter's size or less: a till, a kiosk, a sign */
    BOOLEAN proWs = e == ED_ENTERPRISE || e == ED_BUSINESS;
    BOOLEAN school = e == ED_STUDENT || e == ED_EDUCATOR;          /* Milestone 39: Notepad, Thundershock and the essentials */
    switch (Feature) {
    case FEAT_DESKTOP_APPS: return e != ED_SERVER && e != ED_EMBEDDED && !school;   /* games, Paint, Photos, Media */
    case FEAT_BROWSER:      return e != ED_SERVER && e != ED_EMBEDDED;      /* Apex Thundershock */
    case FEAT_ADMIN_TOOLS:  return e != ED_HOME && e != ED_STARTER && e != ED_EMBEDDED && !school;   /* Professional and up (Media Center is XP's: Professional-based) */
    case FEAT_SYSADMIN:     return e == ED_WORKSTATION || e == ED_SERVER || proWs;   /* SysAdmin Console, Apex Server Connect */
    case FEAT_SERVER:       return e == ED_SERVER;                          /* Server Manager and its roles */
    case FEAT_MEDIACENTER:  return e == ED_MEDIACENTER || e == ED_ULTIMATE; /* Apex Media Center */
    case FEAT_ULTIMATE:     return e == ED_ULTIMATE;                        /* Apex Games and Live, Theme Creator, built in */
    case FEAT_OFFICE_BUILTIN: return e == ED_ULTIMATE || e == ED_BUSINESS;  /* Apex Office, set up with the system */
    case FEAT_FULL_DESKTOP: return e != ED_SERVER && e != ED_STARTER && e != ED_EMBEDDED && !school;   /* Starter (Milestone 30) keeps to the essentials */
    case FEAT_VIRTUAL_PC:   return e == ED_PROFESSIONAL || e == ED_WORKSTATION || e == ED_ULTIMATE || proWs;   /* Apex Internal PC */
    case FEAT_ENTERPRISE:   return e == ED_ENTERPRISE;
    case FEAT_LOCKED_LOOK:  return e == ED_ENTERPRISE || school;   /* the edition's background, always */
    case FEAT_EMBEDDED:     return e == ED_EMBEDDED;
    case FEAT_PLAIN_SCREENS: return e == ED_SERVER || e == ED_ENTERPRISE || e == ED_BUSINESS || e == ED_EMBEDDED || school;
    case FEAT_NOT_EMBEDDED: return e != ED_EMBEDDED && !school;
    case FEAT_SCHOOL:       return school;
    case FEAT_CLASSROOM:    return e == ED_EDUCATOR;
    case FEAT_STUDENT:      return e == ED_STUDENT;
    default: return TRUE;
    }
}

/* Themes: Home, Professional, Media Center and Ultimate have them all; Workstation has Fluent
   (Light and Dark) and Classic; Server has Classic only; Starter has Fluent Light and Dark, and
   neither Apex Plus's themes nor custom ones. Enterprise (Milestone 38) has Fluent and Classic only,
   Embedded Classic only; Business has them all, like Professional. Plus themes need Apex Plus. */
BOOLEAN ShThemeAllowedFor(int Edition, ULONG Theme)
{
    /* ApexOS 2003: Kid's Toy (Blue, Olive Green, Silver), Classic Y2K, its Desktop Themes and custom themes */
    UNREFERENCED_PARAMETER(Edition);
    return Theme < SH_THEME_COUNT && ShThemes[Theme].Name && (ShThemes[Theme].Style == STYLE_CLASSIC || ShThemes[Theme].Style == STYLE_LUNA);
}

BOOLEAN ShThemeAllowed(ULONG Theme)
{
    if (ShEdition == ED_NONE && ShDiscEdition == ED_NONE)        /* the Full disc, or from before keys: all */
        return Theme < SH_THEME_COUNT && ShThemes[Theme].Name && (!ShThemes[Theme].Plus || ShPlusHas(PLUS_THEMES));
    return ShThemeAllowedFor(ShEffectiveEdition(), Theme);
}

ULONG ShFirstAllowedTheme(int Edition)
{
    if (ShThemeAllowedFor(Edition, SH_DEFAULT_THEME)) return SH_DEFAULT_THEME;
    for (ULONG i = 0; i < SH_THEME_COUNT; i++) if (ShThemeAllowedFor(Edition, i)) return i;
    return SH_DEFAULT_THEME;
}

PCSTR ShEditionName(VOID)
{
    static CHAR b[40];
    _snprintf(b, sizeof(b), "ApexOS 2003");
    return b;
}

VOID ShFormatProductKey(PCSTR In, PCHAR Out)
{
    ULONG n = 0;
    for (PCSTR p = In; *p && n < 29; p++) {
        if (*p == '-' || *p == ' ') continue;
        if (n == 5 || n == 11 || n == 17 || n == 23) Out[n++] = '-';
        CHAR c = *p;
        if (c >= 'a' && c <= 'z') c -= 32;
        Out[n++] = c;
    }
    Out[n] = 0;
}

/* Components= lists what Setup installed; a system from before Milestone 15 has everything */
BOOLEAN ShComponentInstalled(PCSTR Name)
{
    if (!ShComponents[0]) return TRUE;
    SIZE_T n = strlen(Name);
    for (PCSTR p = ShComponents; *p;) {
        PCSTR e = strchr(p, ',');
        SIZE_T l = e ? (SIZE_T)(e - p) : strlen(p);
        if (l == n && !_strnicmp(p, Name, n)) return TRUE;
        if (!e) break;
        p = e + 1;
    }
    return FALSE;
}
