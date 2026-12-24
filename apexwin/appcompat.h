/*
 * appcompat.h - the Compatibility tab's settings (Properties > Compatibility), shared by the shell, the
 * Win32 subsystem and its WoW64 build (each reads the file itself).
 *
 *   C:\ApexOS\appcompat.ini, a program a line:   <path>|<mode>|<flags>
 *   mode   0 none, 1 Apex97, 2 Apex99, 3 ApexOS 2003, 4 ApexOS 2008, 5 ApexOS 2011, 6 ApexOS 2012,
 *          7 ApexOS Touch, 8 ApexOS 15, 9 Apex26; 10 Windows 95, 11 98, 12 2000, 13 XP, 14 Vista, 15 7, 16 8, 17 8.1,
 *          18 10, 19 11 - the same numbers in every release, so the file carries over
 *   flags  COMPAT_256 / COMPAT_16BIT reduced colour, COMPAT_640 640 x 480, COMPAT_ADMIN run as administrator
 *
 * A program in a mode is told that release's version (GetVersionEx and the rest); 640 x 480 makes the screen it
 * sees that size; reduced colour makes it see an 8- or 16-bit screen and draws its windows in those colours.
 */
#ifndef APPCOMPAT_H
#define APPCOMPAT_H

#define COMPAT_INI      L"C:\\ApexOS\\appcompat.ini"
#define COMPAT_256      0x01
#define COMPAT_16BIT    0x02
#define COMPAT_640      0x04
#define COMPAT_ADMIN    0x08
#define COMPAT_MODES_HERE 2               /* the Apex modes this release offers: 1..2 */
#define COMPAT_WIN_FIRST  10              /* the Windows modes start here ... */
#define COMPAT_WIN_HERE   4              /* ... and how many Windows modes, from Windows 95 */
#define COMPAT_MAX        20

static PCSTR const CompatModeNames[COMPAT_MAX] __attribute__((unused)) = { "", "Apex97", "Apex99", "ApexOS 2003", "ApexOS 2008", "ApexOS 2011", "ApexOS 2012",
                                                   "ApexOS Touch", "ApexOS 15", "Apex26",
                                                   "Windows 95", "Windows 98", "Windows 2000", "Windows XP (Service Pack 3)", "Windows Vista (Service Pack 2)",
                                                   "Windows 7", "Windows 8", "Windows 8.1", "Windows 10", "Windows 11" };
/* what each mode tells a Windows program: major, minor, build, service pack, platform (1: the 9x family) */
static const struct { USHORT Major, Minor, Build, Sp, Platform; } CompatVersions[COMPAT_MAX] __attribute__((unused)) = {
    { 0, 0, 0, 0, 2 }, { 4, 0, 950, 0, 1 }, { 5, 0, 2195, 4, 2 }, { 5, 1, 2600, 3, 2 }, { 6, 0, 6002, 2, 2 },
    { 6, 1, 7601, 1, 2 }, { 6, 2, 9200, 0, 2 }, { 6, 3, 9600, 0, 2 }, { 10, 0, 19045, 0, 2 }, { 10, 0, 22631, 0, 2 },
    { 4, 0, 950, 0, 1 }, { 4, 10, 2222, 0, 1 }, { 5, 0, 2195, 4, 2 }, { 5, 1, 2600, 3, 2 }, { 6, 0, 6002, 2, 2 },
    { 6, 1, 7601, 1, 2 }, { 6, 2, 9200, 0, 2 }, { 6, 3, 9600, 0, 2 }, { 10, 0, 19045, 0, 2 }, { 10, 0, 22631, 0, 2 },
};
/* the modes this release's list offers, in order */
static inline int CompatListed(UCHAR *Out)
{
    int n = 0;
    for (int m = 1; m <= COMPAT_MODES_HERE; m++) Out[n++] = (UCHAR)m;
    for (int m = 0; m < COMPAT_WIN_HERE; m++) Out[n++] = (UCHAR)(COMPAT_WIN_FIRST + m);
    return n;
}

static inline BOOLEAN CompatSameW(PCWSTR a, PCSTR b, ULONG n)
{
    for (ULONG i = 0; i < n; i++) {
        WCHAR x = a[i], y = (WCHAR)(UCHAR)b[i];
        if (x >= 'a' && x <= 'z') x -= 32;
        if (y >= 'a' && y <= 'z') y -= 32;
        if (x != y || !x) return FALSE;
    }
    return a[n] == 0;
}

/* the settings for this program (FALSE: none) */
static inline BOOLEAN CompatLookup(PCWSTR Path, UCHAR *Mode, UCHAR *Flags)
{
    PCHAR d;
    ULONG n;
    *Mode = *Flags = 0;
    if (!Path || !NT_SUCCESS(IoReadWholeFile(COMPAT_INI, (PVOID *)&d, &n))) return FALSE;
    BOOLEAN found = FALSE;
    for (ULONG i = 0; i < n && !found;) {
        ULONG j = i;
        while (j < n && d[j] != '\n') j++;
        ULONG bar = i;
        while (bar < j && d[bar] != '|') bar++;
        if (bar < j && CompatSameW(Path, d + i, bar - i)) {
            ULONG m = 0, f = 0, k = bar + 1;
            while (k < j && d[k] >= '0' && d[k] <= '9') m = m * 10 + (ULONG)(d[k++] - '0');
            if (k < j && d[k] == '|') k++;
            while (k < j && d[k] >= '0' && d[k] <= '9') f = f * 10 + (ULONG)(d[k++] - '0');
            *Mode = (UCHAR)(m < COMPAT_MAX ? m : 0);
            *Flags = (UCHAR)f;
            found = TRUE;
        }
        i = j + 1;
    }
    ExFreePool(d);
    return found;
}
#endif
