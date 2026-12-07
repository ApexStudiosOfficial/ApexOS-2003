/*
 * themefile.c - custom themes and the .apxtheme file (Milestone 25).
 *
 *   Theme Creator (themecreator.c, ApexOS Ultimate) makes them; any edition but Server installs
 *   them by opening the file. An installed theme takes one of the slots after the built-in
 *   themes in ShThemes, so Personalize, the THEME command and everything that draws in the
 *   theme's colours treat it like the others; it sits on the tab of the family it's built on.
 *
 *   The file, little-endian:
 *     "APXTHEME"  USHORT version (1)  USHORT 0  ULONG flags (0)
 *     records:    USHORT type  USHORT 0  ULONG length  data (padded to 4)
 *     ULONG       CRC-32 of everything before it
 *   Records: NAME, DESCRIPTION, AUTHOR (UTF-8); BASE (family, dark); COLORS (glass, taskbar,
 *   accent: 3 x RGB); GLASS (intensity 0-100, transparency); STARTMENU (SMS_*); BACKGROUND
 *   (a solid colour when there's no picture); WALLPAPER (the picture itself, JPEG/PNG/BMP, so
 *   the file travels to other computers on its own).
 *
 *   Installed themes are kept in C:\ApexOS\Themes: the .apxtheme file and its picture.
 */
#include "shell.h"

#define TF_MAGIC "APXTHEME"
enum { TR_NAME = 1, TR_DESCRIPTION, TR_AUTHOR, TR_BASE, TR_COLORS, TR_GLASS, TR_STARTMENU, TR_BACKGROUND, TR_WALLPAPER };
#define THEMES_DIR L"C:\\ApexOS\\Themes"

typedef struct {
    BOOLEAN Used;
    CHAR Name[48], Description[96];
    WCHAR WallPath[160];
    PVOID WallData;              /* the picture, kept in memory (the live CD has no C:) */
    ULONG WallSize;
} CUSTOM_SLOT;
static CUSTOM_SLOT Slots[SH_THEME_COUNT - SH_BUILTIN_THEMES];

/* ------------------------------------------------------------ CRC-32 (IEEE) */
static ULONG Crc32(const UCHAR *p, ULONG n)
{
    ULONG c = 0xFFFFFFFF;
    for (ULONG i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320 & (0 - (c & 1)));
    }
    return ~c;
}

/* ------------------------------------------------------------ writing */
typedef struct { PUCHAR B; ULONG N, Cap; } OUTBUF;
static BOOLEAN Put(OUTBUF *o, const VOID *d, ULONG n)
{
    if (o->N + n > o->Cap) return FALSE;
    memcpy(o->B + o->N, d, n);
    o->N += n;
    return TRUE;
}
static BOOLEAN Rec(OUTBUF *o, USHORT Type, const VOID *d, ULONG n)
{
    USHORT h[2] = { Type, 0 };
    ULONG zero = 0;
    return Put(o, h, 4) && Put(o, &n, 4) && Put(o, d, n) && Put(o, &zero, (4 - (n & 3)) & 3);
}

NTSTATUS ShWriteThemeFile(PCWSTR Path, const SH_THEME_DEF *t)
{
    ULONG cap = 4096 + t->WallSize;
    OUTBUF o = { ExAllocatePoolWithTag(PagedPool, cap, 'mehT'), 0, cap };
    if (!o.B) return STATUS_INSUFFICIENT_RESOURCES;
    USHORT ver[2] = { 1, 0 };
    ULONG flags = 0;
    UCHAR base[2] = { t->Style, t->Dark }, glass[2] = { t->Intensity, t->Transparency };
    UCHAR colors[9];
    memcpy(colors, t->Tint, 3); memcpy(colors + 3, t->Taskbar, 3); memcpy(colors + 6, t->Accent, 3);
    BOOLEAN ok = Put(&o, TF_MAGIC, 8) && Put(&o, ver, 4) && Put(&o, &flags, 4) &&
                 Rec(&o, TR_NAME, t->Name, (ULONG)strlen(t->Name)) &&
                 Rec(&o, TR_DESCRIPTION, t->Description, (ULONG)strlen(t->Description)) &&
                 Rec(&o, TR_AUTHOR, t->Author, (ULONG)strlen(t->Author)) &&
                 Rec(&o, TR_BASE, base, 2) && Rec(&o, TR_COLORS, colors, 9) && Rec(&o, TR_GLASS, glass, 2) &&
                 Rec(&o, TR_STARTMENU, &t->MenuStyle, 1) && Rec(&o, TR_BACKGROUND, &t->Background, 4) &&
                 (!t->WallSize || Rec(&o, TR_WALLPAPER, t->WallData, t->WallSize));
    ULONG crc = Crc32(o.B, o.N);
    ok = ok && Put(&o, &crc, 4);
    NTSTATUS st = ok ? IoWriteWholeFile(Path, o.B, o.N) : STATUS_BUFFER_OVERFLOW;
    ExFreePool(o.B);
    DbgPrint("Themes: wrote \"%s\" to %S: %08x\n", t->Name, Path, st);
    return st;
}

/* ------------------------------------------------------------ reading */
/* fills Def; its WallData points into Data (keep Data while using it) */
static BOOLEAN ParseTheme(PUCHAR d, ULONG n, SH_THEME_DEF *t)
{
    memset(t, 0, sizeof(*t));
    if (n < 20 || memcmp(d, TF_MAGIC, 8) || *(PUSHORT)(d + 8) != 1) return FALSE;
    if (Crc32(d, n - 4) != *(PULONG)(d + n - 4)) return FALSE;
    t->Intensity = 50;
    t->Transparency = TRUE;
    BOOLEAN base = FALSE, colors = FALSE;
    for (ULONG p = 16; p + 8 <= n - 4;) {
        USHORT type = *(PUSHORT)(d + p);
        ULONG len = *(PULONG)(d + p + 4);
        PUCHAR v = d + p + 8;
        if (len > n - 4 - p - 8) return FALSE;
        switch (type) {
        case TR_NAME: memcpy(t->Name, v, MIN(len, sizeof(t->Name) - 1)); break;
        case TR_DESCRIPTION: memcpy(t->Description, v, MIN(len, sizeof(t->Description) - 1)); break;
        case TR_AUTHOR: memcpy(t->Author, v, MIN(len, sizeof(t->Author) - 1)); break;
        case TR_BASE: if (len >= 2 && v[0] < STYLE_COUNT) { t->Style = v[0]; t->Dark = v[1] != 0; base = TRUE; } break;
        case TR_COLORS: if (len >= 9) { memcpy(t->Tint, v, 3); memcpy(t->Taskbar, v + 3, 3); memcpy(t->Accent, v + 6, 3); colors = TRUE; } break;
        case TR_GLASS: if (len >= 2) { t->Intensity = MIN(v[0], 100); t->Transparency = v[1] != 0; } break;
        case TR_STARTMENU: if (len >= 1 && v[0] <= SMS_CLASSIC) t->MenuStyle = v[0]; break;
        case TR_BACKGROUND: if (len >= 4) t->Background = *(PULONG)v; break;
        case TR_WALLPAPER: t->WallData = v; t->WallSize = len; break;
        default: break;                                   /* a newer record: skipped */
        }
        p += 8 + ((len + 3) & ~3u);
    }
    return t->Name[0] && base && colors;
}

BOOLEAN ShReadThemeFile(PCWSTR Path, SH_THEME_DEF *Def, PVOID *Buffer)
{
    ULONG n;
    *Buffer = NULL;
    if (!NT_SUCCESS(IoReadWholeFile(Path, Buffer, &n))) return FALSE;
    if (ParseTheme(*Buffer, n, Def)) return TRUE;
    ExFreePool(*Buffer);
    *Buffer = NULL;
    return FALSE;
}

/* ------------------------------------------------------------ the slots */
static VOID SafeName(PCSTR Name, PWCHAR Out, ULONG Chars)
{
    ULONG n = 0;
    for (PCSTR p = Name; *p && n < Chars - 1 && n < 40; p++) Out[n++] = strchr("\\/:*?\"<>|", *p) || (UCHAR)*p < 32 || (UCHAR)*p > 126 ? '_' : (WCHAR)*p;
    Out[n] = 0;
}

static PCWSTR WallExt(PUCHAR d, ULONG n)
{
    if (n > 4 && d[0] == 0x89 && d[1] == 'P') return L".png";
    if (n > 2 && d[0] == 'B' && d[1] == 'M') return L".bmp";
    return L".jpg";
}

/* put a theme in a slot (the same name replaces its old self); returns the theme's index */
static LONG Register(const SH_THEME_DEF *t)
{
    LONG k = -1;
    for (ULONG i = 0; i < ARRAYSIZE(Slots); i++) if (Slots[i].Used && !_stricmp(Slots[i].Name, t->Name)) k = (LONG)i;
    for (ULONG i = 0; i < ARRAYSIZE(Slots) && k < 0; i++) if (!Slots[i].Used) k = (LONG)i;
    if (k < 0) return -1;
    CUSTOM_SLOT *s = &Slots[k];
    if (s->WallData) ExFreePool(s->WallData);
    memset(s, 0, sizeof(*s));
    s->Used = TRUE;
    strncpy(s->Name, t->Name, sizeof(s->Name) - 1);
    strncpy(s->Description, t->Description[0] ? t->Description : "A custom theme", sizeof(s->Description) - 1);
    if (t->WallSize && (s->WallData = ExAllocatePoolWithTag(PagedPool, t->WallSize, 'mehT'))) {
        memcpy(s->WallData, t->WallData, t->WallSize);
        s->WallSize = t->WallSize;
    }
    ULONG idx = SH_BUILTIN_THEMES + (ULONG)k;
    APX_THEME *a = &ShThemes[idx];
    a->Name = s->Name;
    a->Description = s->Description;
    a->Wallpaper = s->WallSize ? s->WallPath : NULL;
    a->Thumbnail = NULL;
    memcpy(a->Tint, t->Tint, 3); memcpy(a->Taskbar, t->Taskbar, 3); memcpy(a->Accent, t->Accent, 3);
    a->Style = STYLE_CLASSIC;             /* (Apex99: a custom theme is Classic Y2K in its own colours) */
    a->Look = LOOK_Y2K;
    a->Dark = t->Dark;
    a->Background = t->Background ? t->Background | 0xFF000000 : 0;
    a->Intensity = t->Intensity;
    a->Transparency = t->Transparency;
    a->MenuStyle = t->MenuStyle;
    a->Custom = TRUE;
    WCHAR safe[48];
    SafeName(t->Name, safe, ARRAYSIZE(safe));
    _snwprintf(s->WallPath, ARRAYSIZE(s->WallPath), L"%s\\%s%s", THEMES_DIR, safe, s->WallSize ? WallExt(s->WallData, s->WallSize) : L"");
    ShThemesChanged();
    return (LONG)idx;
}

LONG ShInstallThemeDef(const SH_THEME_DEF *Def) { return Register(Def); }   /* for this session: Theme Creator's "Try It" */

/* the picture of a custom theme, from memory: a pool copy the caller frees */
BOOLEAN ShCustomThemePicture(ULONG Index, PVOID *Data, PULONG Size)
{
    if (Index < SH_BUILTIN_THEMES || Index >= SH_THEME_COUNT) return FALSE;
    CUSTOM_SLOT *s = &Slots[Index - SH_BUILTIN_THEMES];
    if (!s->Used || !s->WallSize) return FALSE;
    *Data = ExAllocatePoolWithTag(PagedPool, s->WallSize, 'mehT');
    if (!*Data) return FALSE;
    memcpy(*Data, s->WallData, s->WallSize);
    *Size = s->WallSize;
    return TRUE;
}

/* a small picture of it for Personalize */
PAPXIMAGE ShCustomThemeThumbnail(ULONG Index, LONG W, LONG H)
{
    PVOID d;
    ULONG n;
    PSURFACE pic = NULL;
    if (ShCustomThemePicture(Index, &d, &n)) { pic = ImgDecodeBitmapScaled(d, n, W, H); ExFreePool(d); }
    PAPXIMAGE img = ExAllocatePoolWithTag(PagedPool, sizeof(APXIMAGE) + (SIZE_T)W * H * 4, 'mehT');
    if (!img) { if (pic) GdiFreeSurface(pic); return NULL; }
    memset(img, 0, sizeof(*img));
    img->Width = W;
    img->Height = H;
    img->Bits = (PULONG)(img + 1);
    const APX_THEME *t = &ShThemes[Index];
    ULONG back = t->Background ? t->Background : RGB(t->Accent[0], t->Accent[1], t->Accent[2]);
    for (LONG y = 0; y < H; y++)
        for (LONG x = 0; x < W; x++) img->Bits[y * W + x] = pic ? (pic->Bits[y * pic->Stride + x] | 0xFF000000) : (back | 0xFF000000);
    if (pic) GdiFreeSurface(pic);
    return img;
}

/* at logon: what's in C:\ApexOS\Themes */
VOID ShLoadCustomThemes(VOID)
{
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, THEMES_DIR, FILE_DIRECTORY_FILE))) return;
    static UCHAR buf[4096];
    BOOLEAN first = TRUE;
    for (;;) {
        ULONG got = 0;
        NTSTATUS st = ZwQueryDirectoryFile(h, buf, sizeof(buf), FALSE, first, &got);
        first = FALSE;
        if (!NT_SUCCESS(st) || !got) break;
        for (PFILE_DIRECTORY_INFORMATION e = (PVOID)buf;; e = (PVOID)((PUCHAR)e + e->NextEntryOffset)) {
            ULONG nl = e->FileNameLength / 2;
            if (nl > 9 && nl < 120 && !_wcsnicmp(e->FileName + nl - 9, L".apxtheme", 9)) {
                WCHAR path[200];
                wcscpy(path, THEMES_DIR L"\\");
                SIZE_T pl = wcslen(path);
                memcpy(path + pl, e->FileName, nl * 2);
                path[pl + nl] = 0;
                SH_THEME_DEF t;
                PVOID data;
                if (ShReadThemeFile(path, &t, &data)) {
                    Register(&t);
                    ExFreePool(data);
                    DbgPrint("Themes: \"%s\" from %S\n", t.Name, path);
                }
            }
            if (!e->NextEntryOffset) break;
        }
    }
    ZwClose(h);
}

/* open a .apxtheme: install it (copy it to C:\ApexOS\Themes with its picture) and use it */
static WCHAR Pending[260];
static VOID InstallAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button != 0) return;
    SH_THEME_DEF t;
    PVOID data;
    if (!ShReadThemeFile(Pending, &t, &data)) return;
    {                                       /* System Restore (Milestone 27) */
        CHAR d[80];
        _snprintf(d, sizeof(d), "Installed the theme %s", t.Name);
        ShCreateRestorePoint(d, "Theme");
    }
    LONG idx = Register(&t);
    if (idx < 0) {
        ShErrorBox(NULL, "Theme", "There's no room for another theme. Delete one from C:\\ApexOS\\Themes first.");
        ExFreePool(data);
        return;
    }
    /* keep it: the file and its picture on C: (the live CD keeps it until restart) */
    HANDLE h;
    if (NT_SUCCESS(ZwCreateFile(&h, L"C:\\ApexOS", FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) {
        ZwClose(h);
        if (NT_SUCCESS(ZwCreateFile(&h, THEMES_DIR, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) {
            ZwClose(h);
            WCHAR safe[48], dst[200];
            SafeName(t.Name, safe, ARRAYSIZE(safe));
            _snwprintf(dst, ARRAYSIZE(dst), L"%s\\%s.apxtheme", THEMES_DIR, safe);
            if (_wcsicmp(dst, Pending)) ShWriteThemeFile(dst, &t);
        }
    }
    ExFreePool(data);
    ShApplyThemeEx((ULONG)idx);
    DbgPrint("Themes: installed \"%s\" as theme %d\n", t.Name, idx);
}

VOID ShOpenThemeFile(PSHWINDOW Owner, PCWSTR Path)
{
    static PCSTR const ok[] = { "OK" };
    int ed = ShEffectiveEdition();
    if (ed == ED_SERVER || ed == ED_ENTERPRISE || ed == ED_EMBEDDED || ed == ED_STUDENT || ed == ED_EDUCATOR) {   /* their themes are set (Milestones 38, 39) */
        CHAR t[160];
        _snprintf(t, sizeof(t), "%s uses %s only: custom themes can't be installed on it.", ShEditionName(),
                  ed == ED_ENTERPRISE ? "the Fluent and Classic themes" : ed == ED_STUDENT || ed == ED_EDUCATOR ? "Fluent Dark and Light" : "the Classic theme");
        ShMessageBox(Owner, "Theme", t, MB_ICON_WARNING, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    SH_THEME_DEF t;
    PVOID data;
    if (!ShReadThemeFile(Path, &t, &data)) {
        ShMessageBox(Owner, "Theme", "This isn't an ApexOS 2003 theme file, or it's damaged.", MB_ICON_ERROR, ok, 1, 0, 0, NULL, NULL);
        return;
    }
    wcsncpy(Pending, Path, ARRAYSIZE(Pending) - 1);
    CHAR m[400];
    _snprintf(m, sizeof(m), "Install and use the theme \"%s\"?\n\n%s%sBased on: %s%s\nMade by: %s",
              t.Name, t.Description, t.Description[0] ? "\n\n" : "", ShStyleNames[t.Style], t.Dark ? " (dark)" : "",
              t.Author[0] ? t.Author : "unknown");
    ExFreePool(data);
    static PCSTR const yn[] = { "Install", "Cancel" };
    ShMessageBox(Owner, "Install Theme", m, MB_ICON_QUESTION, yn, 2, 0, 1, InstallAnswer, NULL);
}

BOOLEAN ShIsThemeFileName(PCWSTR Path)
{
    SIZE_T n = wcslen(Path);
    return n > 9 && !_wcsicmp(Path + n - 9, L".apxtheme");
}
