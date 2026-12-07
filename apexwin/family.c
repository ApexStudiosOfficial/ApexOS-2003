/*
 * family.c - Family Controls, the part ApexOS itself keeps (Milestone 32). Apex Family Controls
 * (on the Apex Live disc) is where a parent sets them; this is what holds a controlled account
 * to them, like Windows Vista's Parental Controls:
 *
 *   time limits     hours a day (each day of the week its own), and the times of day allowed;
 *                   no sign-in outside them, warnings at 15, 5 and 1 minutes left, then the
 *                   Welcome screen (the programs stay open, so nothing is lost)
 *   game ratings    Everyone up to Adults Only, and whether unrated games may run
 *   movie ratings   G up to NC-17, the films' ratings set in Apex Family Controls
 *   programs        any program can be blocked by name
 *   installing      programs that install themselves on drive C: ask for an administrator's
 *                   password first, as does changing anything on C: outside your own folder
 *
 * A blocked game, film or program can still run when a parent types an administrator's
 * password (the "Ask a parent" button), like Windows' "Ask an administrator for permission".
 * Administrators are never controlled. Everything lives in C:\ApexOS (only administrators
 * may change it): family.ini (the rules), familyuse.ini (minutes used today), familylog.txt.
 */
#include "shell.h"

#define FAMILY_INI L"C:\\ApexOS\\family.ini"
#define USAGE_INI  L"C:\\ApexOS\\familyuse.ini"
#define LOG_TXT    L"C:\\ApexOS\\familylog.txt"

PCSTR const FamilyGameRatings[FAMILY_GAME_LEVELS] = { "Early Childhood", "Everyone", "Everyone 10+", "Teen", "Mature", "Adults Only" };
PCSTR const FamilyMovieRatings[FAMILY_MOVIE_LEVELS] = { "G", "PG", "PG-13", "R", "NC-17" };

/* games ApexOS knows, and their ratings (Apex Family Controls can change these) */
static const struct { PCSTR Name; UCHAR Rating; } KnownGames[] = {
    { "Solitaire", 1 }, { "Minesweeper", 1 }, { "3D Pinball", 1 }, { "FreeCell", 1 }, { "Hearts", 1 }, { "Reversi", 1 },
    { "War", 1 }, { "ClassiCube", 2 }, { "UZDoom", 4 }, { "Doom", 4 },
};

static FAMILY_RULES Rules[SH_MAX_ACCOUNTS];
static BOOLEAN Loaded;
static CHAR GameOverride[24][2][40];           /* name, rating */
static ULONG GameOverrides;
#define MAX_MOVIES 64
static struct { WCHAR Path[160]; UCHAR Rating; } Movies[MAX_MOVIES];
static ULONG MovieCount;
static int UseAccount = -1;
static ULONG UsedToday, UseDay;                /* minutes, and the day they're for (yyyymmdd) */

/* ------------------------------------------------------------ the file */
static int AccountByFolder(PCSTR Folder)
{
    for (ULONG i = 0; i < ShAccountCount; i++) if (!_stricmp(ShAccounts[i].Folder, Folder)) return (int)i;
    return -1;
}

static ULONG Num(PCSTR v) { ULONG n = 0; while (*v >= '0' && *v <= '9') n = n * 10 + (ULONG)(*v++ - '0'); return n; }

VOID FamilyDefaults(FAMILY_RULES *R)
{
    memset(R, 0, sizeof(*R));
    for (int d = 0; d < 7; d++) { R->DayMinutes[d] = 0; memset(R->Hours[d], '1', 24); R->Hours[d][24] = 0; }
    R->GameRating = FAMILY_GAME_LEVELS - 1;
    R->GameUnrated = TRUE;
    R->MovieRating = FAMILY_MOVIE_LEVELS - 1;
    R->MovieUnrated = TRUE;
    R->InstallAsk = TRUE;
}

VOID FamilyLoad(VOID)
{
    for (int i = 0; i < SH_MAX_ACCOUNTS; i++) FamilyDefaults(&Rules[i]);
    GameOverrides = MovieCount = 0;
    Loaded = TRUE;
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(FAMILY_INI, &data, &size))) return;
    PCHAR p = data, end = p + size;
    FAMILY_RULES *r = NULL;
    int section = 0;                                  /* 1 an account, 2 [Games], 3 [Movies] */
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        CHAR b[320];
        ULONG n = MIN((ULONG)(p - line), 319u);
        memcpy(b, line, n);
        b[n] = 0;
        if (n && b[n - 1] == '\r') b[--n] = 0;
        p++;
        if (b[0] == '[') {
            PCHAR close = strchr(b, ']');
            if (close) *close = 0;
            section = 0;
            r = NULL;
            if (!_stricmp(b + 1, "Games")) section = 2;
            else if (!_stricmp(b + 1, "Movies")) section = 3;
            else if (!_strnicmp(b + 1, "Account:", 8)) {
                int a = AccountByFolder(b + 9);
                if (a >= 0) { r = &Rules[a]; section = 1; }
            }
            continue;
        }
        PCHAR eq = strchr(b, '=');
        if (!eq) continue;
        *eq = 0;
        PCSTR k = b, v = eq + 1;
        if (section == 2 && GameOverrides < ARRAYSIZE(GameOverride)) {
            strncpy(GameOverride[GameOverrides][0], k, 39);
            strncpy(GameOverride[GameOverrides][1], v, 39);
            GameOverrides++;
        } else if (section == 3 && MovieCount < MAX_MOVIES) {
            RtlAnsiToUnicode(Movies[MovieCount].Path, ARRAYSIZE(Movies[0].Path), k);
            Movies[MovieCount++].Rating = (UCHAR)MIN(Num(v), FAMILY_MOVIE_LEVELS - 1u);
        } else if (section == 1 && r) {
            if (!_stricmp(k, "On")) r->On = Num(v) != 0;
            else if (!_stricmp(k, "Minutes")) {           /* Sunday..Saturday, comma-separated; 0 = no limit */
                PCSTR q = v;
                for (int d = 0; d < 7 && *q; d++) { r->DayMinutes[d] = Num(q); while (*q && *q != ',') q++; if (*q) q++; }
            } else if (!_strnicmp(k, "Hours", 5) && k[5] >= '0' && k[5] <= '6' && strlen(v) >= 24) {
                memcpy(r->Hours[k[5] - '0'], v, 24);
                r->Hours[k[5] - '0'][24] = 0;
            }
            else if (!_stricmp(k, "Games")) r->GameRating = (UCHAR)MIN(Num(v), FAMILY_GAME_LEVELS - 1u);
            else if (!_stricmp(k, "UnratedGames")) r->GameUnrated = Num(v) != 0;
            else if (!_stricmp(k, "Movies")) r->MovieRating = (UCHAR)MIN(Num(v), FAMILY_MOVIE_LEVELS - 1u);
            else if (!_stricmp(k, "UnratedMovies")) r->MovieUnrated = Num(v) != 0;
            else if (!_stricmp(k, "InstallAsk")) r->InstallAsk = Num(v) != 0;
            else if (!_stricmp(k, "Blocked")) strncpy(r->Blocked, v, sizeof(r->Blocked) - 1);
        }
    }
    ExFreePool(data);
}

NTSTATUS FamilySave(VOID)
{
    static CHAR t[24 * 1024];
    int n = _snprintf(t, sizeof(t), "; Family Controls. Change them in Apex Family Controls (Apex Live).\r\n");
    for (ULONG i = 0; i < ShAccountCount; i++) {
        FAMILY_RULES *r = &Rules[i];
        n += _snprintf(t + n, sizeof(t) - n, "\r\n[Account:%s]\r\nOn=%u\r\nMinutes=%u,%u,%u,%u,%u,%u,%u\r\n", ShAccounts[i].Folder, r->On,
                       r->DayMinutes[0], r->DayMinutes[1], r->DayMinutes[2], r->DayMinutes[3], r->DayMinutes[4], r->DayMinutes[5], r->DayMinutes[6]);
        for (int d = 0; d < 7; d++) n += _snprintf(t + n, sizeof(t) - n, "Hours%d=%.24s\r\n", d, r->Hours[d]);
        n += _snprintf(t + n, sizeof(t) - n, "Games=%u\r\nUnratedGames=%u\r\nMovies=%u\r\nUnratedMovies=%u\r\nInstallAsk=%u\r\nBlocked=%s\r\n",
                       r->GameRating, r->GameUnrated, r->MovieRating, r->MovieUnrated, r->InstallAsk, r->Blocked);
    }
    n += _snprintf(t + n, sizeof(t) - n, "\r\n[Games]\r\n");
    for (ULONG i = 0; i < GameOverrides; i++) n += _snprintf(t + n, sizeof(t) - n, "%s=%s\r\n", GameOverride[i][0], GameOverride[i][1]);
    n += _snprintf(t + n, sizeof(t) - n, "\r\n[Movies]\r\n");
    for (ULONG i = 0; i < MovieCount; i++) n += _snprintf(t + n, sizeof(t) - n, "%S=%u\r\n", Movies[i].Path, Movies[i].Rating);
    return IoWriteWholeFile(FAMILY_INI, t, (ULONG)n);
}

FAMILY_RULES *FamilyRules(int Account)
{
    if (!Loaded) FamilyLoad();
    return Account >= 0 && (ULONG)Account < ShAccountCount ? &Rules[Account] : NULL;
}

/* controlled: on, and not an administrator */
BOOLEAN FamilyControlled(int Account)
{
    FAMILY_RULES *r = FamilyRules(Account);
    return r && r->On && !ShAccounts[Account].Admin;
}
BOOLEAN FamilyActive(VOID) { return FamilyControlled(ShCurrentAccount); }

/* ------------------------------------------------------------ the log (Activity in Apex Family Controls) */
VOID FamilyLog(int Account, PCSTR What)
{
    if (Account < 0) return;
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) memset(&t, 0, sizeof(t));
    CHAR line[256];
    int n = _snprintf(line, sizeof(line), "%04u-%02u-%02u %02u:%02u\t%s\t%s\r\n", t.Year, t.Month, t.Day, t.Hour, t.Minute,
                      ShAccounts[Account].Name, What);
    PVOID old = NULL;
    ULONG size = 0;
    IoReadWholeFile(LOG_TXT, &old, &size);
    ULONG keep = size > 60000 ? 40000 : size;               /* the newest 40 KB when it gets long */
    PCHAR all = ExAllocatePoolWithTag(NonPagedPool, keep + n + 1, 'ymaF');
    if (all) {
        if (keep) memcpy(all, (PCHAR)old + size - keep, keep);
        memcpy(all + keep, line, (SIZE_T)n);
        IoWriteWholeFile(LOG_TXT, all, keep + (ULONG)n);
        ExFreePool(all);
    }
    if (old) ExFreePool(old);
}

/* ------------------------------------------------------------ time */
static ULONG Today(TIME_FIELDS *t) { return (ULONG)t->Year * 10000 + (ULONG)t->Month * 100 + (ULONG)t->Day; }

static VOID LoadUsage(int Account, TIME_FIELDS *t)
{
    UseAccount = Account;
    UseDay = Today(t);
    UsedToday = 0;
    PVOID data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(USAGE_INI, &data, &size))) return;
    CHAR key[64];
    _snprintf(key, sizeof(key), "%s=", ShAccounts[Account].Folder);
    PCHAR p = data, end = p + size;
    while (p < end) {
        PCHAR line = p;
        while (p < end && *p != '\n') p++;
        ULONG kl = (ULONG)strlen(key);
        if ((ULONG)(p - line) > kl && !_strnicmp(line, key, kl)) {
            ULONG day = Num(line + kl), used = 0;
            PCHAR c = line + kl;
            while (c < p && *c != ',') c++;
            if (c < p) used = Num(c + 1);
            if (day == UseDay) UsedToday = used;
        }
        p++;
    }
    ExFreePool(data);
}

static VOID SaveUsage(VOID)
{
    static CHAR t[1024];
    int n = 0;
    PVOID data;
    ULONG size;
    CHAR key[64];
    _snprintf(key, sizeof(key), "%s=", ShAccounts[UseAccount].Folder);
    if (NT_SUCCESS(IoReadWholeFile(USAGE_INI, &data, &size))) {     /* everyone else's lines stay */
        PCHAR p = data, end = p + size;
        while (p < end) {
            PCHAR line = p;
            while (p < end && *p != '\n') p++;
            ULONG len = (ULONG)(p - line);
            if (len > 1 && _strnicmp(line, key, strlen(key)) && n + len + 2 < sizeof(t)) { memcpy(t + n, line, len); n += len; if (t[n - 1] != '\r') t[n++] = '\r'; t[n++] = '\n'; }
            p++;
        }
        ExFreePool(data);
    }
    n += _snprintf(t + n, sizeof(t) - n, "%s%u,%u\r\n", key, UseDay, UsedToday);
    IoWriteWholeFile(USAGE_INI, t, (ULONG)n);
}

ULONG FamilyMinutesUsed(int Account)
{
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return 0;
    if (Account != UseAccount || UseDay != Today(&t)) LoadUsage(Account, &t);
    return UsedToday;
}

/* minutes left today (by both the daily allowance and the hours allowed), or -1 for no limit */
LONG FamilyMinutesLeft(int Account)
{
    FAMILY_RULES *r = FamilyRules(Account);
    if (!r || !FamilyControlled(Account)) return -1;
    TIME_FIELDS t;
    if (!HalQueryRealTimeClock(&t)) return -1;
    int d = t.Weekday % 7;
    if (r->Hours[d][t.Hour] != '1') return 0;
    LONG left = -1;
    if (r->DayMinutes[d]) left = (LONG)r->DayMinutes[d] - (LONG)FamilyMinutesUsed(Account);
    /* until the end of this run of allowed hours */
    int h = t.Hour;
    while (h < 24 && r->Hours[d][h] == '1') h++;
    if (h < 24) {
        LONG untilBlock = (h - t.Hour) * 60 - t.Minute;
        if (left < 0 || untilBlock < left) left = untilBlock;
    }
    return left < 0 ? -1 : left;
}

BOOLEAN FamilyMaySignIn(int Account, PCHAR Why, ULONG WhySize)
{
    if (!FamilyControlled(Account)) return TRUE;
    LONG left = FamilyMinutesLeft(Account);
    if (left != 0) return TRUE;
    FAMILY_RULES *r = FamilyRules(Account);
    TIME_FIELDS t;
    HalQueryRealTimeClock(&t);
    int d = t.Weekday % 7, h = t.Hour + 1;
    while (h < 24 && r->Hours[d][h] != '1') h++;
    if (r->Hours[d][t.Hour] != '1' && h < 24)
        _snprintf(Why, WhySize, "Family Controls: %s can use the computer again at %u %s.", ShAccounts[Account].Name,
                  h % 12 ? h % 12 : 12, h < 12 ? "AM" : "PM");
    else if (r->Hours[d][t.Hour] != '1')
        _snprintf(Why, WhySize, "Family Controls: %s can't use the computer any more today.", ShAccounts[Account].Name);
    else
        _snprintf(Why, WhySize, "Family Controls: %s's time on the computer is used up for today.", ShAccounts[Account].Name);
    FamilyLog(Account, "Sign-in refused (time limits)");
    return FALSE;
}

/* once a second from the shell's loop */
VOID FamilyTick(BOOLEAN AtLogon)
{
    static ULONGLONG lastMinute;
    static LONG warned = -1;
    static int warnedFor = -1;
    ULONGLONG now = KeQueryTickCount();
    if (AtLogon || ShCurrentAccount < 0 || !FamilyActive()) { lastMinute = now; return; }
    if (warnedFor != ShCurrentAccount) { warnedFor = ShCurrentAccount; warned = -1; }
    if (!lastMinute) lastMinute = now;
    if (now - lastMinute >= 60000) {
        lastMinute += 60000;
        FamilyMinutesUsed(ShCurrentAccount);               /* (re)loads for today */
        UsedToday++;
        SaveUsage();
    }
    LONG left = FamilyMinutesLeft(ShCurrentAccount);
    if (left < 0) return;
    static const LONG marks[] = { 15, 5, 1 };
    for (int i = 0; i < 3; i++)
        if (left <= marks[i] && left > 0 && (warned < 0 || warned > marks[i])) {
            warned = marks[i];
            CHAR m[160];
            _snprintf(m, sizeof(m), "%ld minute%s left on the computer today. Save your work: when the time is up, ApexOS 2003 goes back to the Welcome screen.",
                      left, left == 1 ? "" : "s");
            ShNotify("Family Controls", m);
            ShPlaySound(SND_EXCLAIM);
        }
    if (left == 0) {
        warned = -1;
        FamilyLog(ShCurrentAccount, "Time up: back to the Welcome screen");
        ShPowerCommand(SM_CMD_SWITCH);
    }
}

/* ------------------------------------------------------------ games, films and programs */
static int GameRatingOf(PCSTR Name)
{
    for (ULONG i = 0; i < GameOverrides; i++) if (!_stricmp(GameOverride[i][0], Name)) return (int)Num(GameOverride[i][1]);
    for (ULONG i = 0; i < ARRAYSIZE(KnownGames); i++) if (!_stricmp(KnownGames[i].Name, Name)) return KnownGames[i].Rating;
    return -1;                                              /* unrated */
}
int FamilyGameRating(PCSTR Name) { if (!Loaded) FamilyLoad(); return GameRatingOf(Name); }
VOID FamilySetGameRating(PCSTR Name, int Rating)
{
    if (!Loaded) FamilyLoad();
    ULONG i = 0;
    while (i < GameOverrides && _stricmp(GameOverride[i][0], Name)) i++;
    if (i == GameOverrides) { if (i == ARRAYSIZE(GameOverride)) return; strncpy(GameOverride[i][0], Name, 39); GameOverrides++; }
    _snprintf(GameOverride[i][1], 40, "%d", Rating);
}

int FamilyMovieRating(PCWSTR Path)
{
    if (!Loaded) FamilyLoad();
    for (ULONG i = 0; i < MovieCount; i++) if (!_wcsicmp(Movies[i].Path, Path)) return Movies[i].Rating;
    return -1;
}
VOID FamilySetMovieRating(PCWSTR Path, int Rating)
{
    if (!Loaded) FamilyLoad();
    ULONG i = 0;
    while (i < MovieCount && _wcsicmp(Movies[i].Path, Path)) i++;
    if (Rating < 0) { if (i < MovieCount) { Movies[i] = Movies[--MovieCount]; } return; }
    if (i == MovieCount) { if (i == MAX_MOVIES) return; wcsncpy(Movies[i].Path, Path, ARRAYSIZE(Movies[0].Path) - 1); MovieCount++; }
    Movies[i].Rating = (UCHAR)Rating;
}

static BOOLEAN InList(PCSTR List, PCSTR Name)
{
    SIZE_T n = strlen(Name);
    for (PCSTR p = List; *p; ) {
        PCSTR e = p;
        while (*e && *e != ',') e++;
        if ((SIZE_T)(e - p) == n && !_strnicmp(p, Name, n)) return TRUE;
        p = *e ? e + 1 : e;
    }
    return FALSE;
}

/* "Ask a parent": an administrator's password lets this one through */
typedef struct { VOID (*Run)(PVOID); PVOID Ctx; CHAR What[96]; int Account; } ASK;
static ASK Asking;
static VOID AskAnswer(PVOID Ctx, BOOLEAN Allowed)
{
    ASK *a = Ctx;
    CHAR m[160];
    _snprintf(m, sizeof(m), "%s: a parent %s", a->What, Allowed ? "allowed it" : "didn't allow it");
    FamilyLog(a->Account, m);
    if (Allowed && a->Run) a->Run(a->Ctx);
}
static VOID BlockedAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 1) ShElevate(Asking.What, NULL, AskAnswer, &Asking);
}
static VOID Blocked(PCSTR What, PCSTR Why, VOID (*Run)(PVOID), PVOID Ctx)
{
    Asking.Run = Run;
    Asking.Ctx = Ctx;
    Asking.Account = ShCurrentAccount;
    strncpy(Asking.What, What, sizeof(Asking.What) - 1);
    CHAR m[320], l[160];
    _snprintf(m, sizeof(m), "Family Controls blocked %s.\n\n%s\n\nA parent can allow it this time with an administrator's password.", What, Why);
    _snprintf(l, sizeof(l), "%s: blocked (%s)", What, Why);
    FamilyLog(ShCurrentAccount, l);
    static PCSTR const buttons[] = { "OK", "Ask a parent" };
    ShMessageBox(NULL, "Family Controls", m, MB_ICON_WARNING, buttons, 2, 0, 0, BlockedAnswer, NULL);
}

/* may this program start? FALSE: a message is up (and Run(Ctx) happens if a parent allows it) */
BOOLEAN FamilyMayRun(PCSTR Name, BOOLEAN Game, VOID (*Run)(PVOID), PVOID Ctx)
{
    if (!FamilyActive() || !Name) return TRUE;
    FAMILY_RULES *r = FamilyRules(ShCurrentAccount);
    if (r->Blocked[0] && InList(r->Blocked, Name)) { Blocked(Name, "It's on the list of programs a parent has blocked.", Run, Ctx); return FALSE; }
    if (!Game) return TRUE;
    int rating = GameRatingOf(Name);
    CHAR why[160];
    if (rating < 0 && !r->GameUnrated) { Blocked(Name, "It has no rating, and games without one aren't allowed.", Run, Ctx); return FALSE; }
    if (rating > r->GameRating) {
        _snprintf(why, sizeof(why), "It's rated %s; games up to %s are allowed.", FamilyGameRatings[rating], FamilyGameRatings[r->GameRating]);
        Blocked(Name, why, Run, Ctx);
        return FALSE;
    }
    if (rating >= 0 || Game) { CHAR l[96]; _snprintf(l, sizeof(l), "Played %s", Name); FamilyLog(ShCurrentAccount, l); }
    return TRUE;
}

BOOLEAN FamilyMayWatch(PCWSTR Path, VOID (*Run)(PVOID), PVOID Ctx)
{
    if (!FamilyActive() || !Path) return TRUE;
    FAMILY_RULES *r = FamilyRules(ShCurrentAccount);
    int rating = FamilyMovieRating(Path);
    CHAR name[96], why[160];
    PCWSTR leaf = ShLeafName(Path);
    ShUtf16ToUtf8(name, sizeof(name), leaf, (ULONG)wcslen(leaf));
    if (rating < 0 && !r->MovieUnrated) { Blocked(name, "It has no rating, and films without one aren't allowed.", Run, Ctx); return FALSE; }
    if (rating > r->MovieRating) {
        _snprintf(why, sizeof(why), "It's rated %s; films up to %s are allowed.", FamilyMovieRatings[rating], FamilyMovieRatings[r->MovieRating]);
        Blocked(name, why, Run, Ctx);
        return FALSE;
    }
    CHAR l[128];
    _snprintf(l, sizeof(l), "Watched %s", name);
    FamilyLog(ShCurrentAccount, l);
    return TRUE;
}

/* ------------------------------------------------------------ installing */
static BOOLEAN Contains(PCWSTR S, PCWSTR W)
{
    SIZE_T n = wcslen(W);
    for (; *S; S++) { SIZE_T i = 0; while (i < n && S[i] == W[i]) i++; if (i == n) return TRUE; }
    return FALSE;
}

/* a program that installs something: Setup programs, installers (like Windows' installer detection) */
BOOLEAN FamilyIsInstaller(PCWSTR Path)
{
    PCWSTR leaf = ShLeafName(Path);
    WCHAR l[64];
    ULONG i = 0;
    for (; leaf[i] && i < 63; i++) l[i] = leaf[i] >= 'A' && leaf[i] <= 'Z' ? leaf[i] + 32 : leaf[i];
    l[i] = 0;
    if (Contains(l, L".msi")) return TRUE;
    static PCWSTR const words[] = { L"setup", L"install", L"instal", L"update", L"patch", L"upgrade" };
    for (ULONG k = 0; k < ARRAYSIZE(words); k++) if (Contains(l, words[k])) return TRUE;
    return FALSE;
}

/* for a controlled account: drive C: outside your own folder (and Public) is an administrator's */
BOOLEAN FamilyPathProtected(PCWSTR Path)
{
    if (!Path || !FamilyActive() || !FamilyRules(ShCurrentAccount)->InstallAsk) return FALSE;
    if ((Path[0] != 'C' && Path[0] != 'c') || Path[1] != ':') return FALSE;
    WCHAR mine[100], pub[] = L"C:\\Users\\Public", who[64];
    RtlAnsiToUnicode(who, ARRAYSIZE(who), ShUserFolder);
    wcscpy(mine, L"C:\\Users\\");
    wcscat(mine, who);
    SIZE_T m = wcslen(mine), p = wcslen(pub);
    if (!_wcsnicmp(Path, mine, m) && (!Path[m] || Path[m] == '\\')) return FALSE;
    if (!_wcsnicmp(Path, pub, p) && (!Path[p] || Path[p] == '\\')) return FALSE;
    return Path[2] == '\\' && Path[3];
}

/* starting an installer as a controlled account: an administrator's password first */
BOOLEAN FamilyInstallCheck(PCWSTR Path, VOID (*Run)(PVOID), PVOID Ctx)
{
    if (!FamilyActive() || !FamilyRules(ShCurrentAccount)->InstallAsk || !FamilyIsInstaller(Path)) return TRUE;
    Asking.Run = Run;
    Asking.Ctx = Ctx;
    Asking.Account = ShCurrentAccount;
    PCWSTR leaf = ShLeafName(Path);
    ShUtf16ToUtf8(Asking.What, sizeof(Asking.What), leaf, (ULONG)wcslen(leaf));
    CHAR l[160];
    _snprintf(l, sizeof(l), "%s wants to install a program: asked for a parent's password", Asking.What);
    FamilyLog(ShCurrentAccount, l);
    ShElevate(Asking.What, NULL, AskAnswer, &Asking);
    return FALSE;
}
