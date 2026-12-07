/*
 * bootstyle.c - which boot screen and login screen ApexOS shows (Milestone 26).
 *
 *   Fluent        Bloom (the default, like the Fluent theme)       } Milestone 39: ApexOS's own
 *   Metro         Stripes                                           } designs (scenes.c), each
 *   Metro 2015    Panes                                             } only in the spirit of its
 *   Aero          Glasswater                                        } era of Windows
 *   Kid's Toy     our own toy box (Milestone 32)
 *   Classic       Pixel: the 9x era's bevels and fat pixels
 *   Classic Y2K, Classic 80s: boot screens that come with Apex Plus's themes
 *   (login only)  Match the theme: the default since Milestone 32
 *
 * logon.ini keeps "Match the theme" as LoginScreen=M (Milestone 32: an older file's 5 meant it,
 * before Classic took that number - those files have no ScreenVersion= line).
 *
 * Both are the computer's settings, kept with the Login Box choice in C:\ApexOS\logon.ini.
 * The boot screen shows before any disk can be read, so its choice also goes into the boot
 * files: the \APEX\EDITION.INI boot module Setup writes in front of drive C: gets a
 * "BootScreen=" line (Setup writes that module 256 bytes long now; an older one is grown in
 * the boot table, which has room for it).
 */
#include "shell.h"

/* Milestone 39: each family's screens are ApexOS's own designs (scenes.c), only in the spirit of an era */
PCSTR const ShScreenStyleNames[BOOT_STYLES] = {
    "Fluent", "Metro", "Metro 2015", "Aero", "Kid's Toy", "Classic", "Classic Y2K (Apex Plus)", "Classic 80s (Apex Plus)",
};

static const WCHAR LogonIni[] = L"C:\\ApexOS\\logon.ini";

/* the settings, read fresh each time (another account may have changed them) */
static VOID ReadIniEx(BOOLEAN *Box, ULONG *Boot, ULONG *Login, LOGON_BACK *Back)
{
    PCHAR d;
    ULONG n;
    *Box = FALSE; *Boot = SCREEN_FLUENT; *Login = SCREEN_MATCH;
    LOGON_BACK b;
    RtlZeroMemory(&b, sizeof(b));
    b.Kind = LBACK_DESIGN; b.Color = RGB(0, 90, 158); b.Blur = TRUE; b.Lock = TRUE;
    if (Back) *Back = b;
    if (!NT_SUCCESS(IoReadWholeFile(LogonIni, (PVOID *)&d, &n))) return;
    BOOLEAN v2 = FALSE;
    CHAR login = 'M';
    for (ULONG i = 0; i < n; i++) {
        if (i && d[i - 1] != '\n') continue;
        if (i + 9 <= n && !_strnicmp(d + i, "Style=Box", 9)) *Box = TRUE;
        if (i + 12 <= n && !_strnicmp(d + i, "BootScreen=", 11) && d[i + 11] >= '0' && d[i + 11] < '0' + BOOT_STYLES) *Boot = (ULONG)(d[i + 11] - '0');
        if (i + 13 <= n && !_strnicmp(d + i, "LoginScreen=", 12)) login = d[i + 12];
        if (i + 15 <= n && !_strnicmp(d + i, "ScreenVersion=", 14)) v2 = TRUE;
        /* Milestone 40: the background */
        if (i + 12 <= n && !_strnicmp(d + i, "Background=", 11)) {
            CHAR k = d[i + 11];
            b.Kind = k == 'P' || k == 'p' ? LBACK_PICTURE : k == 'C' || k == 'c' ? LBACK_COLOR : LBACK_DESIGN;
        }
        if (i + 16 <= n && !_strnicmp(d + i, "BackColor=", 10)) {
            ULONG v = 0;
            for (ULONG j = i + 10; j < i + 16; j++) {
                CHAR c = d[j];
                v = v * 16 + (ULONG)(c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0);
            }
            b.Color = RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
        }
        if (i + 10 <= n && !_strnicmp(d + i, "BackBlur=", 9)) b.Blur = d[i + 9] != '0';
        if (i + 10 <= n && !_strnicmp(d + i, "BackLock=", 9)) b.Lock = d[i + 9] != '0';
        if (i + 12 <= n && !_strnicmp(d + i, "BackPicture=", 12)) {
            ULONG j = i + 12, k = 0;
            while (j < n && d[j] != '\r' && d[j] != '\n' && k < ARRAYSIZE(b.Path) - 1) b.Path[k++] = (WCHAR)(UCHAR)d[j++];
            b.Path[k] = 0;
        }
    }
    if (login >= '0' && login < '0' + SCREEN_STYLES && (v2 || login < '5')) *Login = (ULONG)(login - '0');
    if (b.Kind == LBACK_PICTURE && !b.Path[0]) b.Kind = LBACK_DESIGN;
    if (Back) *Back = b;
    ExFreePool(d);
}
static VOID ReadIni(BOOLEAN *Box, ULONG *Boot, ULONG *Login) { ReadIniEx(Box, Boot, Login, NULL); }

static NTSTATUS WriteIniEx(BOOLEAN Box, ULONG Boot, ULONG Login, const LOGON_BACK *Back)
{
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
    CHAR path[260];
    ULONG k = 0;
    for (; Back->Path[k] && k < sizeof(path) - 1; k++) path[k] = Back->Path[k] < 128 ? (CHAR)Back->Path[k] : '_';
    path[k] = 0;
    CHAR t[640];
    ULONG n = (ULONG)_snprintf(t, sizeof(t),
                               "; how ApexOS 2003 starts and asks you to log on (Personalize, and Control Panel's Login Screen)\r\n"
                               "[Logon]\r\nStyle=%s\r\nBootScreen=%u\r\nLoginScreen=%c\r\nScreenVersion=2\r\n"
                               "; the Fluent, Metro and Metro 2015 login screens' background: Design, Picture or Color\r\n"
                               "Background=%s\r\nBackColor=%02X%02X%02X\r\nBackBlur=%u\r\nBackLock=%u\r\nBackPicture=%s\r\n",
                               Box ? "Box" : "Welcome", Boot, Login >= SCREEN_STYLES ? 'M' : (CHAR)('0' + Login),
                               Back->Kind == LBACK_PICTURE ? "Picture" : Back->Kind == LBACK_COLOR ? "Color" : "Design",
                               GetR(Back->Color), GetG(Back->Color), GetB(Back->Color), Back->Blur ? 1 : 0, Back->Lock ? 1 : 0, path);
    return IoWriteWholeFile(LogonIni, t, n);
}
/* the boot and login choices change: the background stays as it is */
static NTSTATUS WriteIni(BOOLEAN Box, ULONG Boot, ULONG Login)
{
    BOOLEAN b; ULONG x, y;
    LOGON_BACK back;
    ReadIniEx(&b, &x, &y, &back);
    return WriteIniEx(Box, Boot, Login, &back);
}

VOID ShGetLogonBack(LOGON_BACK *Back) { BOOLEAN b; ULONG x, y; ReadIniEx(&b, &x, &y, Back); }
NTSTATUS ShSetLogonBack(const LOGON_BACK *Back)
{
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) return STATUS_NOT_SUPPORTED;
    BOOLEAN b; ULONG x, y;
    ReadIni(&b, &x, &y);
    return WriteIniEx(b, x, y, Back);
}
BOOLEAN ShLogonBackApplies(ULONG Style) { return Style == SCREEN_FLUENT || Style == SCREEN_METRO8 || Style == SCREEN_METRO10; }

/* ApexOS Server always asks with the Login Box, like Windows Server, and has its own boot screen */
BOOLEAN ShLogonBoxStyle(VOID)
{
    return TRUE;                        /* (Apex99: always the Log On box) */
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) return TRUE;
    BOOLEAN b; ULONG x, y; ReadIni(&b, &x, &y); return b;
}
ULONG ShBootScreenStyle(VOID) { BOOLEAN b; ULONG x, y; ReadIni(&b, &x, &y); return x; }
ULONG ShLoginScreenChoice(VOID) { BOOLEAN b; ULONG x, y; ReadIni(&b, &x, &y); return y; }
/* "Match the theme": the look of the theme last used on this computer */
ULONG ShLoginScreenStyle(VOID)
{
    ULONG y = ShLoginScreenChoice();
    if (y != SCREEN_MATCH) return y;
    switch (ShStyle) {
    case STYLE_FLUENT: return SCREEN_FLUENT;
    case STYLE_METRO: return ShLook == LOOK_METRO10 ? SCREEN_METRO10 : SCREEN_METRO8;
    case STYLE_LUNA: return SCREEN_XP;
    case STYLE_CLASSIC: return SCREEN_CLASSIC;
    default: return SCREEN_AERO;
    }
}

NTSTATUS ShSetLogonBoxStyle(BOOLEAN Box) { BOOLEAN b; ULONG x, y; ReadIni(&b, &x, &y); return WriteIni(Box, x, y); }
NTSTATUS ShSetLoginScreenStyle(ULONG Style) { if (ShEditionHas(FEAT_PLAIN_SCREENS)) return STATUS_NOT_SUPPORTED; BOOLEAN b; ULONG x, y; ReadIni(&b, &x, &y); return WriteIni(b, x, MIN(Style, (ULONG)SCREEN_MATCH)); }

/* ------------------------------------------------------------ the boot files */
#define LDR_LBA         1           /* as Setup lays them out (setup.c) */
#define LDR_MAX_SECTORS 62
#define EDITION_BYTES   256

/* the EDITION.INI boot module's lines: Edition= kept; BootScreen= and (Milestone 35) Resolution= set
   when given (Style -1: kept; Res NULL: kept, "": removed) */
static NTSTATUS WriteBootModuleEx(LONG Style, PCSTR Res)
{
    PDEVICE_OBJECT dev;
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(L"\\Device\\Harddisk0\\Partition0", &dev))) return STATUS_NO_SUCH_DEVICE;
    ULONG ldrBytes = LDR_MAX_SECTORS * 512;
    PUCHAR ldr = ExAllocatePoolWithTag(NonPagedPool, ldrBytes, 'tooB'), sec = ExAllocatePoolWithTag(NonPagedPool, 512, 'tooB');
    NTSTATUS st = STATUS_NOT_FOUND;
    if (!ldr || !sec) { st = STATUS_INSUFFICIENT_RESOURCES; goto out; }
    st = IoReadWriteDevice(dev, FALSE, (ULONGLONG)LDR_LBA * 512, ldr, ldrBytes);
    if (!NT_SUCCESS(st)) goto out;
    st = STATUS_NOT_FOUND;
    /* the boot table: 'APXBOOTTABLE', entries of 48 bytes from +24: LBA, size, name */
    PUCHAR tbl = NULL;
    for (ULONG i = 0; i + 24 < ldrBytes; i++) if (!memcmp(ldr + i, "APXBOOTTABLE", 12)) { tbl = ldr + i; break; }
    if (!tbl) goto out;
    ULONG count = *(PULONG)(tbl + 12);
    PUCHAR e = NULL;
    for (ULONG i = 0; i < count && (ULONG)(tbl - ldr) + 24 + (i + 1) * 48 <= ldrBytes; i++)
        if (!_stricmp((PCHAR)tbl + 24 + i * 48 + 8, "\\APEX\\EDITION.INI")) e = tbl + 24 + i * 48;
    if (!e) goto out;                                  /* not an ApexOS boot manager on disk 0 (the live disc, say) */
    ULONG lba = *(PULONG)e, size = *(PULONG)(e + 4);
    st = IoReadWriteDevice(dev, FALSE, (ULONGLONG)lba * 512, sec, 512);
    if (!NT_SUCCESS(st)) goto out;
    /* keep its Edition= line (and whichever of BootScreen= and Resolution= isn't being set) */
    CHAR edition[48] = "", screen[8] = "", res[16] = "";
    static const PCSTR keys[3] = { "Edition=", "BootScreen=", "Resolution=" };
    PCHAR vals[3] = { edition, screen, res };
    ULONG caps[3] = { sizeof(edition), sizeof(screen), sizeof(res) };
    for (ULONG i = 0; i + 8 < MIN(size, 512u); i++) {
        if (i && sec[i - 1] != '\n') continue;
        for (int kk = 0; kk < 3; kk++) {
            ULONG kl = (ULONG)strlen(keys[kk]);
            if (_strnicmp((PCHAR)sec + i, keys[kk], kl)) continue;
            ULONG k = 0;
            for (ULONG j = i + kl; j < MIN(size, 512u) && sec[j] != '\r' && sec[j] != '\n' && sec[j] != ' ' && k + 1 < caps[kk]; j++) vals[kk][k++] = (CHAR)sec[j];
            vals[kk][k] = 0;
        }
    }
    if (Style >= 0) _snprintf(screen, sizeof(screen), "%d", (int)Style);
    if (!screen[0]) strcpy(screen, "0");
    if (Res) { strncpy(res, Res, sizeof(res) - 1); res[sizeof(res) - 1] = 0; }
    memset(sec, ' ', 512);
    ULONG n = (ULONG)_snprintf((PCHAR)sec, 512, "Edition=%s\r\nBootScreen=%s\r\n%s%s%s", edition, screen,
                               res[0] ? "Resolution=" : "", res, res[0] ? "\r\n" : "");
    sec[n] = ' ';
    sec[EDITION_BYTES - 2] = '\r'; sec[EDITION_BYTES - 1] = '\n';
    st = IoReadWriteDevice(dev, TRUE, (ULONGLONG)lba * 512, sec, 512);
    if (NT_SUCCESS(st) && size != EDITION_BYTES) {     /* an older one: make its entry the new size */
        *(PULONG)(e + 4) = EDITION_BYTES;
        ULONG off = (ULONG)(e - ldr) & ~511u;
        st = IoReadWriteDevice(dev, TRUE, (ULONGLONG)LDR_LBA * 512 + off, ldr + off, 512);
    }
    CcPurgeDevice(dev);
    DbgPrint("Boot: boot screen %s, resolution %s written to the boot files (EDITION.INI at sector %u): %08x\n", screen, res[0] ? res : "automatic", lba, st);
out:
    if (ldr) ExFreePool(ldr);
    if (sec) ExFreePool(sec);
    ObDereferenceObject(dev);
    return st;
}

/* STATUS_NOT_FOUND: saved, but this computer doesn't start from an installed ApexOS on disk 0 */
NTSTATUS ShSetBootScreenStyle(ULONG Style)
{
    if (ShEditionHas(FEAT_PLAIN_SCREENS)) return STATUS_NOT_SUPPORTED;
    BOOLEAN b;
    ULONG x, y;
    Style = MIN(Style, BOOT_STYLES - 1u);
    if (Style >= SCREEN_STYLES && !ShPlusHas(PLUS_THEMES)) return STATUS_NOT_SUPPORTED;   /* Apex Plus's */
    ReadIni(&b, &x, &y);
    NTSTATUS st = WriteIni(b, Style, y);
    if (!NT_SUCCESS(st)) return st;
    return WriteBootModuleEx((LONG)Style, NULL);
}

/* Milestone 35: the resolution the boot managers start in (a real PC switches only at start-up);
   0 x 0: automatic again (the monitor's own) */
NTSTATUS ShSetBootResolution(ULONG Width, ULONG Height)
{
    CHAR r[16] = "";
    if (Width && Height) _snprintf(r, sizeof(r), "%ux%u", Width, Height);
    return WriteBootModuleEx(-1, r);
}
