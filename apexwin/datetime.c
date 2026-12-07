/*
 * datetime.c - Date and Time (Milestone 36): the time zone, daylight saving time and internet time.
 *
 * The computer's clock holds local time, as Windows keeps it (so a PC that also runs Windows agrees).
 * ApexOS remembers the time zone and whether the clock currently includes daylight saving time
 * (C:\ApexOS\TIME.INI), so it always knows the real (UTC) time: when daylight saving starts or
 * ends it moves the clock an hour, and internet time (SNTP, pool.ntp.org) sets it from UTC.
 */
#include "shell.h"
#include "../kernel/inc/net.h"

SHWINDOW DateTimeWindow;

/* ------------------------------------------------------------ the time zones */
enum { DST_NONE, DST_US, DST_EU, DST_AU, DST_NZ, DST_IL };
typedef struct { SHORT Bias; UCHAR Rule; UCHAR Region; PCSTR Name; } TZ;
enum { RG_UTC, RG_AMERICAS, RG_EUROPE, RG_ASIA, RG_PACIFIC };
static const TZ Zones[] = {
    {    0, DST_NONE, RG_UTC,      "(UTC) Coordinated Universal Time" },
    { -720, DST_NONE, RG_PACIFIC,  "(UTC-12:00) International Date Line West" },
    { -660, DST_NONE, RG_PACIFIC,  "(UTC-11:00) Samoa, Midway" },
    { -600, DST_NONE, RG_AMERICAS, "(UTC-10:00) Hawaii" },
    { -540, DST_US,   RG_AMERICAS, "(UTC-09:00) Alaska" },
    { -480, DST_US,   RG_AMERICAS, "(UTC-08:00) Pacific Time (US & Canada)" },
    { -420, DST_NONE, RG_AMERICAS, "(UTC-07:00) Arizona" },
    { -420, DST_US,   RG_AMERICAS, "(UTC-07:00) Mountain Time (US & Canada)" },
    { -360, DST_US,   RG_AMERICAS, "(UTC-06:00) Central Time (US & Canada)" },
    { -360, DST_NONE, RG_AMERICAS, "(UTC-06:00) Mexico City, Guadalajara" },
    { -360, DST_NONE, RG_AMERICAS, "(UTC-06:00) Saskatchewan, Central America" },
    { -300, DST_US,   RG_AMERICAS, "(UTC-05:00) Eastern Time (US & Canada)" },
    { -300, DST_NONE, RG_AMERICAS, "(UTC-05:00) Bogota, Lima, Quito" },
    { -240, DST_US,   RG_AMERICAS, "(UTC-04:00) Atlantic Time (Canada)" },
    { -240, DST_NONE, RG_AMERICAS, "(UTC-04:00) Caracas, La Paz, Puerto Rico" },
    { -210, DST_US,   RG_AMERICAS, "(UTC-03:30) Newfoundland" },
    { -180, DST_NONE, RG_AMERICAS, "(UTC-03:00) Brasilia, Sao Paulo" },
    { -180, DST_NONE, RG_AMERICAS, "(UTC-03:00) Buenos Aires, Montevideo" },
    {    0, DST_EU,   RG_EUROPE,   "(UTC+00:00) Dublin, Edinburgh, Lisbon, London" },
    {    0, DST_NONE, RG_EUROPE,   "(UTC+00:00) Reykjavik, Accra, Dakar" },
    {   60, DST_EU,   RG_EUROPE,   "(UTC+01:00) Amsterdam, Berlin, Rome, Stockholm, Vienna" },
    {   60, DST_EU,   RG_EUROPE,   "(UTC+01:00) Brussels, Copenhagen, Madrid, Paris" },
    {   60, DST_EU,   RG_EUROPE,   "(UTC+01:00) Belgrade, Budapest, Prague, Warsaw" },
    {   60, DST_NONE, RG_EUROPE,   "(UTC+01:00) Lagos, Algiers, Kinshasa" },
    {  120, DST_EU,   RG_EUROPE,   "(UTC+02:00) Athens, Bucharest, Helsinki, Kyiv" },
    {  120, DST_IL,   RG_EUROPE,   "(UTC+02:00) Jerusalem" },
    {  120, DST_NONE, RG_EUROPE,   "(UTC+02:00) Johannesburg, Harare, Tripoli" },
    {  180, DST_NONE, RG_EUROPE,   "(UTC+03:00) Moscow, St. Petersburg, Minsk" },
    {  180, DST_NONE, RG_EUROPE,   "(UTC+03:00) Istanbul" },
    {  180, DST_NONE, RG_ASIA,     "(UTC+03:00) Kuwait, Riyadh, Nairobi" },
    {  210, DST_NONE, RG_ASIA,     "(UTC+03:30) Tehran" },
    {  240, DST_NONE, RG_ASIA,     "(UTC+04:00) Abu Dhabi, Dubai, Muscat" },
    {  270, DST_NONE, RG_ASIA,     "(UTC+04:30) Kabul" },
    {  300, DST_NONE, RG_ASIA,     "(UTC+05:00) Islamabad, Karachi, Tashkent" },
    {  330, DST_NONE, RG_ASIA,     "(UTC+05:30) Chennai, Kolkata, Mumbai, New Delhi" },
    {  345, DST_NONE, RG_ASIA,     "(UTC+05:45) Kathmandu" },
    {  360, DST_NONE, RG_ASIA,     "(UTC+06:00) Dhaka, Almaty" },
    {  420, DST_NONE, RG_ASIA,     "(UTC+07:00) Bangkok, Hanoi, Jakarta" },
    {  480, DST_NONE, RG_ASIA,     "(UTC+08:00) Beijing, Hong Kong, Singapore, Taipei" },
    {  480, DST_NONE, RG_PACIFIC,  "(UTC+08:00) Perth" },
    {  540, DST_NONE, RG_ASIA,     "(UTC+09:00) Osaka, Sapporo, Tokyo, Seoul" },
    {  570, DST_AU,   RG_PACIFIC,  "(UTC+09:30) Adelaide" },
    {  570, DST_NONE, RG_PACIFIC,  "(UTC+09:30) Darwin" },
    {  600, DST_NONE, RG_PACIFIC,  "(UTC+10:00) Brisbane" },
    {  600, DST_AU,   RG_PACIFIC,  "(UTC+10:00) Canberra, Melbourne, Sydney" },
    {  600, DST_AU,   RG_PACIFIC,  "(UTC+10:00) Hobart" },
    {  600, DST_NONE, RG_PACIFIC,  "(UTC+10:00) Guam, Port Moresby" },
    {  720, DST_NZ,   RG_PACIFIC,  "(UTC+12:00) Auckland, Wellington" },
    {  720, DST_NONE, RG_PACIFIC,  "(UTC+12:00) Fiji" },
    {  780, DST_NONE, RG_PACIFIC,  "(UTC+13:00) Nuku'alofa" },
};
#define ZONE_COUNT ((int)ARRAYSIZE(Zones))
#define ZONE_DEFAULT 11                     /* Eastern Time, until Setup or Date and Time says otherwise */

/* the settings (C:\ApexOS\TIME.INI) */
static int Zone = ZONE_DEFAULT;
static BOOLEAN AutoDst = TRUE, Internet = TRUE, RtcDst, Loaded;
static CHAR Server[64] = "pool.ntp.org";
static CHAR SyncStatus[96] = "Not synced yet";

/* ------------------------------------------------------------ date arithmetic: seconds since 1970 */
static LONGLONG DaysFromCivil(LONG y, ULONG m, ULONG d)
{
    y -= m <= 2;
    LONG era = (y >= 0 ? y : y - 399) / 400;
    ULONG yoe = (ULONG)(y - era * 400);
    ULONG doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    ULONG doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (LONGLONG)era * 146097 + (LONGLONG)doe - 719468;
}

static LONGLONG ToSecs(const TIME_FIELDS *t)
{
    return DaysFromCivil(t->Year, t->Month, t->Day) * 86400 + t->Hour * 3600 + t->Minute * 60 + t->Second;
}

static VOID FromSecs(LONGLONG s, TIME_FIELDS *t)
{
    LONGLONG z = s >= 0 ? s / 86400 : (s - 86399) / 86400;
    LONG rem = (LONG)(s - z * 86400);
    t->Weekday = (SHORT)((z + 4) % 7 < 0 ? (z + 4) % 7 + 7 : (z + 4) % 7);      /* 1970-01-01 was a Thursday */
    z += 719468;
    LONG era = (LONG)((z >= 0 ? z : z - 146096) / 146097);
    ULONG doe = (ULONG)(z - (LONGLONG)era * 146097);
    ULONG yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    LONG y = (LONG)yoe + era * 400;
    ULONG doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    ULONG mp = (5 * doy + 2) / 153;
    t->Day = (SHORT)(doy - (153 * mp + 2) / 5 + 1);
    t->Month = (SHORT)(mp < 10 ? mp + 3 : mp - 9);
    t->Year = (SHORT)(y + (t->Month <= 2));
    t->Hour = (SHORT)(rem / 3600);
    t->Minute = (SHORT)(rem / 60 % 60);
    t->Second = (SHORT)(rem % 60);
    t->Milliseconds = 0;
}

/* the day of the month of the Nth Sunday (N = 5: the last) */
static ULONG Sunday(LONG Year, ULONG Month, ULONG N)
{
    static const UCHAR len[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    ULONG days = len[Month - 1] + (Month == 2 && Year % 4 == 0 && (Year % 100 || Year % 400 == 0));
    LONGLONG first = DaysFromCivil(Year, Month, 1);
    ULONG wd = (ULONG)((first + 4) % 7), d = 1 + (7 - wd) % 7;   /* the first Sunday */
    d += (N - 1) * 7;
    while (d > days) d -= 7;
    return d;
}

/* when daylight saving starts and ends in Year, as UTC seconds */
static BOOLEAN DstSpan(int Z, LONG Year, LONGLONG *Start, LONGLONG *End)
{
    LONGLONG b = Zones[Z].Bias * 60LL, h = 3600;
    switch (Zones[Z].Rule) {
    case DST_US: *Start = DaysFromCivil(Year, 3, Sunday(Year, 3, 2)) * 86400 + 2 * h - b;
                 *End = DaysFromCivil(Year, 11, Sunday(Year, 11, 1)) * 86400 + 2 * h - b - h; return TRUE;
    case DST_EU: *Start = DaysFromCivil(Year, 3, Sunday(Year, 3, 5)) * 86400 + 1 * h;
                 *End = DaysFromCivil(Year, 10, Sunday(Year, 10, 5)) * 86400 + 1 * h; return TRUE;
    case DST_AU: *Start = DaysFromCivil(Year, 10, Sunday(Year, 10, 1)) * 86400 + 2 * h - b;
                 *End = DaysFromCivil(Year, 4, Sunday(Year, 4, 1)) * 86400 + 3 * h - b - h; return TRUE;
    case DST_NZ: *Start = DaysFromCivil(Year, 9, Sunday(Year, 9, 5)) * 86400 + 2 * h - b;
                 *End = DaysFromCivil(Year, 4, Sunday(Year, 4, 1)) * 86400 + 3 * h - b - h; return TRUE;
    case DST_IL: *Start = (DaysFromCivil(Year, 3, Sunday(Year, 3, 5)) - 2) * 86400 + 2 * h - b;    /* the Friday before */
                 *End = DaysFromCivil(Year, 10, Sunday(Year, 10, 5)) * 86400 + 2 * h - b - h; return TRUE;
    }
    return FALSE;
}

static BOOLEAN IsDst(int Z, LONGLONG Utc)
{
    TIME_FIELDS t;
    FromSecs(Utc + Zones[Z].Bias * 60LL, &t);
    LONGLONG s, e;
    if (!DstSpan(Z, t.Year, &s, &e)) return FALSE;
    return s < e ? (Utc >= s && Utc < e) : (Utc >= s || Utc < e);     /* the south: it spans New Year */
}

static BOOLEAN WantDst(int Z, LONGLONG Utc) { return AutoDst && IsDst(Z, Utc); }

/* the real time, from the clock */
static LONGLONG UtcNow(VOID)
{
    TIME_FIELDS t;
    HalQueryRealTimeClock(&t);
    return ToSecs(&t) - Zones[Zone].Bias * 60LL - (RtcDst ? 3600 : 0);
}

/* set the clock to UTC seen from the time zone */
static VOID SetClockFromUtc(LONGLONG Utc)
{
    BOOLEAN dst = WantDst(Zone, Utc);
    TIME_FIELDS t;
    FromSecs(Utc + Zones[Zone].Bias * 60LL + (dst ? 3600 : 0), &t);
    if (HalSetRealTimeClock(&t)) RtcDst = dst;
}

/* ------------------------------------------------------------ TIME.INI */
static VOID Save(VOID)
{
    CHAR text[256];
    int n = _snprintf(text, sizeof(text), "[Time]\r\nZone=%s\r\nAutoDst=%u\r\nClockHasDst=%u\r\nInternetTime=%u\r\nServer=%s\r\n",
                      Zones[Zone].Name, AutoDst ? 1 : 0, RtcDst ? 1 : 0, Internet ? 1 : 0, Server);
    IoWriteWholeFile(L"C:\\ApexOS\\TIME.INI", text, (ULONG)n);
}

static VOID Load(VOID)
{
    Loaded = TRUE;
    PCHAR data;
    ULONG size;
    if (!NT_SUCCESS(IoReadWholeFile(L"C:\\ApexOS\\TIME.INI", (PVOID *)&data, &size))) {
        /* a new installation: the clock was set by hand in the time zone, without knowing about DST */
        RtcDst = WantDst(Zone, UtcNow());
        return;
    }
    CHAR line[128];
    ULONG i = 0;
    while (i < size) {
        ULONG n = 0;
        while (i < size && data[i] != '\n' && data[i] != '\r') { if (n + 1 < sizeof(line)) line[n++] = data[i]; i++; }
        while (i < size && (data[i] == '\n' || data[i] == '\r')) i++;
        line[n] = 0;
        PCHAR eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        PCSTR v = eq + 1;
        if (!_stricmp(line, "Zone")) { for (int z = 0; z < ZONE_COUNT; z++) if (!strcmp(Zones[z].Name, v)) Zone = z; }
        else if (!_stricmp(line, "AutoDst")) AutoDst = *v != '0';
        else if (!_stricmp(line, "ClockHasDst")) RtcDst = *v != '0';
        else if (!_stricmp(line, "InternetTime")) Internet = *v != '0';
        else if (!_stricmp(line, "Server") && *v) strncpy(Server, v, sizeof(Server) - 1);
    }
    ExFreePool(data);
}

/* Setup's choice (Milestone 36): the time zone for a new installation */
int DtZoneCount(VOID) { return ZONE_COUNT; }
PCSTR DtZoneName(int Z) { return Z >= 0 && Z < ZONE_COUNT ? Zones[Z].Name : ""; }
int DtCurrentZone(VOID) { if (!Loaded) Load(); return Zone; }
VOID DtSetZone(int Z)
{
    if (!Loaded) Load();
    if (Z < 0 || Z >= ZONE_COUNT || Z == Zone) return;
    LONGLONG utc = UtcNow();                  /* the real time stays; the clock shows the new zone's */
    Zone = Z;
    SetClockFromUtc(utc);
    Save();
    DbgPrint("Time: time zone %s\n", Zones[Z].Name);
}

/* ------------------------------------------------------------ internet time (SNTP) */
static KEVENT NtpReply;
static volatile ULONG NtpSeconds;
static volatile BOOLEAN NtpBusy;
static ULONGLONG LastSync, LastTry;
#define NTP_PORT_LOCAL 50123

static VOID NtpHandler(ULONG Source, USHORT SourcePort, PUCHAR Data, ULONG Length)
{
    UNREFERENCED_PARAMETER(Source);
    if (SourcePort != 123 || Length < 48 || (Data[0] & 7) != 4) return;           /* a server's answer */
    ULONG secs = ((ULONG)Data[40] << 24) | ((ULONG)Data[41] << 16) | ((ULONG)Data[42] << 8) | Data[43];
    if (!secs || Data[1] == 0) return;                                             /* stratum 0: a kiss of death */
    NtpSeconds = secs;
    KeSetEvent(&NtpReply, 0, FALSE);
}

static VOID NtpThread(PVOID Ctx)
{
    UNREFERENCED_PARAMETER(Ctx);
    ULONG addr = 0;
    NTSTATUS st = NetResolve(Server, &addr, 5000);
    if (!NT_SUCCESS(st)) {
        _snprintf(SyncStatus, sizeof(SyncStatus), "Couldn't find %s", Server);
        NtpBusy = FALSE;
        return;
    }
    KeInitializeEvent(&NtpReply, NotificationEvent, FALSE);
    NetUdpBind(NTP_PORT_LOCAL, NtpHandler);
    BOOLEAN got = FALSE;
    for (int tries = 0; tries < 3 && !got; tries++) {
        UCHAR pkt[48];
        memset(pkt, 0, sizeof(pkt));
        pkt[0] = (0 << 6) | (4 << 3) | 3;                     /* no leap warning, version 4, a client */
        KeClearEvent(&NtpReply);
        NetUdpSend(addr, NTP_PORT_LOCAL, 123, pkt, sizeof(pkt));
        LARGE_INTEGER t;
        t.QuadPart = KE_MS_TO_RELATIVE(3000);
        got = KeWaitForSingleObject(&NtpReply, Executive, KernelMode, FALSE, &t) != STATUS_TIMEOUT;
    }
    NetUdpBind(NTP_PORT_LOCAL, NULL);
    if (got) {
        LONGLONG utc = (LONGLONG)NtpSeconds - 2208988800LL;      /* 1900 to 1970 */
        if (NtpSeconds < 0x80000000u) utc += 0x100000000LL;      /* NTP's era 1 (from 2036) */
        LONGLONG before = UtcNow();
        SetClockFromUtc(utc);
        Save();
        LastSync = KeQueryTickCount();
        TIME_FIELDS t;
        HalQueryRealTimeClock(&t);
        _snprintf(SyncStatus, sizeof(SyncStatus), "Synced with %s at %u:%02u %s", Server, t.Hour % 12 ? t.Hour % 12 : 12, t.Minute,
                  t.Hour < 12 ? "AM" : "PM");
        DbgPrint("Time: internet time from %s: the clock was %lld s %s\n", Server, before > utc ? before - utc : utc - before,
                 before > utc ? "fast" : "slow");
    } else {
        _snprintf(SyncStatus, sizeof(SyncStatus), "%s didn't answer", Server);
        DbgPrint("Time: no answer from %s\n", Server);
    }
    if (DateTimeWindow.Open) ShInvalidateWindow(&DateTimeWindow);
    NtpBusy = FALSE;
}

static BOOLEAN SyncNow(VOID)
{
    NET_CONFIG c;
    NetQueryConfig(&c);
    if (!c.Configured) { strcpy(SyncStatus, "Not connected to a network"); return FALSE; }
    if (NtpBusy) return TRUE;
    NtpBusy = TRUE;
    LastTry = KeQueryTickCount();
    strcpy(SyncStatus, "Syncing...");
    if (!NT_SUCCESS(PsCreateSystemThread(NULL, NtpThread, NULL, 9, "Internet time"))) { NtpBusy = FALSE; return FALSE; }
    return TRUE;
}

/* every second, from the desktop: daylight saving's changes, and internet time now and then */
VOID DtTick(VOID)
{
    static ULONGLONG last;
    ULONGLONG now = KeQueryTickCount();
    if (last && now - last < 20000) return;
    last = now;
    if (!Loaded) Load();
    if (KeHasBootOption("/BOOTMEDIA=CD")) return;   /* the live disc leaves the computer's clock alone */
    LONGLONG utc = UtcNow();
    BOOLEAN want = WantDst(Zone, utc);
    if (want != RtcDst) {
        TIME_FIELDS t;
        FromSecs(utc + Zones[Zone].Bias * 60LL + (want ? 3600 : 0), &t);
        if (HalSetRealTimeClock(&t)) {
            RtcDst = want;
            Save();
            DbgPrint("Time: daylight saving time %s: the clock moved an hour %s\n", want ? "began" : "ended", want ? "forward" : "back");
            ShNotify(want ? "Daylight saving time began" : "Daylight saving time ended",
                     want ? "ApexOS 2003 moved the clock forward an hour." : "ApexOS 2003 moved the clock back an hour.");
        }
    }
    if (Internet && !NtpBusy && (!LastSync ? (!LastTry || now - LastTry > 600000) : now - LastSync > 12 * 3600000ull)) {
        NET_CONFIG c;
        NetQueryConfig(&c);
        if (c.Configured) SyncNow();
    }
}

/* ------------------------------------------------------------ the window */
enum { DT_ZONE = EL_FIRST, DT_DST, DT_INTERNET, DT_SYNC, DT_SPIN, DT_SET = DT_SPIN + 10, DT_CLOSE, CMD_ZONE = 1000 };
static BOOLEAN Editing;
static TIME_FIELDS Edit;

static RECT ZoneRect(RECT c) { return MakeRect(c.left + 24, c.top + 132, c.right - c.left - 48, 26); }
static RECT CheckRect(RECT c, int Id) { return MakeRect(c.left + 24, c.top + (Id == DT_DST ? 168 : 254), c.right - c.left - 48, 18); }
static RECT SyncRect(RECT c) { return MakeRect(c.right - 24 - 96, c.top + 280, 96, 26); }
static RECT SetRect_(RECT c) { return MakeRect(c.right - 24 - 96, c.top + 390, 96, 26); }
static RECT CloseRect(RECT c) { return MakeRect(c.right - 12 - 84, c.bottom - 38, 84, 26); }
/* the five fields: month, day, year, hour, minute; each has a down (even) and an up (odd) arrow */
static RECT FieldRect(RECT c, int F)
{
    static const LONG xs[] = { 0, 60, 112, 196, 248 }, ws[] = { 56, 48, 64, 48, 48 };
    return MakeRect(c.left + 24 + xs[F], c.top + 390, ws[F], 26);
}
static RECT SpinRect(RECT c, int F, int Up) { RECT f = FieldRect(c, F); return MakeRect(f.left, Up ? f.top - 18 : f.bottom + 2, f.right - f.left, 16); }

static PCSTR const MonthNames[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October",
                                    "November", "December" };
static PCSTR const DayNames[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

/* "Daylight saving time ends on Sunday, November 1, 2026 at 2:00 AM. The clock goes back an hour." */
static VOID NextChange(PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    if (Zones[Zone].Rule == DST_NONE) { _snprintf(Out, Size, "This time zone doesn't use daylight saving time."); return; }
    if (!AutoDst) { _snprintf(Out, Size, "The clock won't change for daylight saving time."); return; }
    LONGLONG utc = UtcNow(), best = 0;
    BOOLEAN starts = FALSE;
    TIME_FIELDS t;
    FromSecs(utc, &t);
    for (LONG y = t.Year - 1; y <= t.Year + 1; y++) {
        LONGLONG s, e;
        if (!DstSpan(Zone, y, &s, &e)) return;
        if (s > utc && (!best || s < best)) { best = s; starts = TRUE; }
        if (e > utc && (!best || e < best)) { best = e; starts = FALSE; }
    }
    FromSecs(best + Zones[Zone].Bias * 60LL + (starts ? 0 : 3600), &t);       /* the local time it happens at */
    _snprintf(Out, Size, "Daylight saving time %s on %s, %s %u, %u at %u:00 %s.", starts ? "begins" : "ends", DayNames[t.Weekday],
              MonthNames[t.Month - 1], t.Day, t.Year, t.Hour % 12 ? t.Hour % 12 : 12, t.Hour < 12 ? "AM" : "PM");
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(240, 240, 240));
    RECT p = { c.left + 10, c.top + 8, c.right - 10, c.bottom - 50 };
    GdiFillRect(s, p, RGB(255, 255, 255));
    GdiRoundFrame(s, p, 1, RGB(180, 184, 192));
    TIME_FIELDS t;
    HalQueryRealTimeClock(&t);
    CHAR line[160];
    if (ShIcons.Clock) GdiDrawImage(s, ShIcons.Clock, c.left + 24, c.top + 24, 255);
    _snprintf(line, sizeof(line), "%u:%02u:%02u %s", t.Hour % 12 ? t.Hour % 12 : 12, t.Minute, t.Second, t.Hour < 12 ? "AM" : "PM");
    FontDraw(s, Apxw.FontDisplay, c.left + 84, c.top + 56, line, RGB(20, 20, 20));
    _snprintf(line, sizeof(line), "%s, %s %u, %u", DayNames[t.Weekday % 7], MonthNames[(t.Month + 11) % 12], t.Day, t.Year);
    FontDraw(s, Apxw.FontUi, c.left + 86, c.top + 80, line, RGB(80, 86, 96));

    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 120, "Time zone", ShColors.Heading);
    ShDrawCombo(s, ZoneRect(c), Zones[Zone].Name, w->Hot == DT_ZONE, TRUE);
    RECT r = CheckRect(c, DT_DST);
    BOOLEAN hasDst = Zones[Zone].Rule != DST_NONE;
    ShDrawCheckbox(s, r.left, r.top + 1, hasDst && AutoDst, w->Hot == DT_DST);
    FontDraw(s, Apxw.FontUi, r.left + 22, r.top + 13, "Adjust the clock for daylight saving time automatically",
             hasDst ? RGB(20, 20, 20) : RGB(150, 150, 150));
    NextChange(line, sizeof(line));
    FontDrawFit(s, Apxw.FontSmall, r.left + 22, r.top + 34, line, RGB(96, 104, 116), c.right - c.left - 70);

    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 240, "Internet time", ShColors.Heading);
    r = CheckRect(c, DT_INTERNET);
    ShDrawCheckbox(s, r.left, r.top + 1, Internet, w->Hot == DT_INTERNET);
    _snprintf(line, sizeof(line), "Set the time automatically from %s", Server);
    FontDraw(s, Apxw.FontUi, r.left + 22, r.top + 13, line, RGB(20, 20, 20));
    FontDrawFit(s, Apxw.FontSmall, r.left + 22, r.top + 42, SyncStatus, RGB(96, 104, 116), c.right - c.left - 170);
    ShDrawButton(s, SyncRect(c), NtpBusy ? "Syncing..." : "Sync now", w->Hot == DT_SYNC, w->Pressed == DT_SYNC);

    FontDraw(s, Apxw.FontUiBold, c.left + 24, c.top + 336, "Change the date and time", ShColors.Heading);
    TIME_FIELDS e = Editing ? Edit : t;
    for (int f = 0; f < 5; f++) {
        RECT fr = FieldRect(c, f);
        GdiFillRect(s, fr, Editing ? RGB(255, 255, 255) : RGB(248, 248, 248));
        GdiRoundFrame(s, fr, 1, RGB(160, 166, 176));
        CHAR v[16];
        switch (f) {
        case 0: _snprintf(v, sizeof(v), "%.3s", MonthNames[(e.Month + 11) % 12]); break;
        case 1: _snprintf(v, sizeof(v), "%u", e.Day); break;
        case 2: _snprintf(v, sizeof(v), "%u", e.Year); break;
        case 3: _snprintf(v, sizeof(v), "%u %s", e.Hour % 12 ? e.Hour % 12 : 12, e.Hour < 12 ? "AM" : "PM"); break;
        default: _snprintf(v, sizeof(v), "%02u", e.Minute); break;
        }
        LONG tw = FontMeasure(Apxw.FontUi, v);
        FontDraw(s, Apxw.FontUi, fr.left + (fr.right - fr.left - tw) / 2, fr.top + 18, v, RGB(20, 20, 20));
        for (int up = 0; up < 2; up++) {
            RECT a = SpinRect(c, f, up);
            int id = DT_SPIN + f * 2 + up;
            GdiRoundRect(s, a, 2, w->Hot == id ? RGB(220, 232, 248) : RGB(236, 238, 242), RGB(176, 182, 192));
            LONG cx = (a.left + a.right) / 2, cy = (a.top + a.bottom) / 2;
            for (int k = 0; k < 4; k++) GdiFillRect(s, MakeRect(cx - k, up ? cy - 2 + k : cy + 1 - k, 2 * k + 1, 1), RGB(60, 66, 80));
        }
    }
    FontDraw(s, Apxw.FontUi, c.left + 24 + 186, c.top + 408, ":", RGB(20, 20, 20));
    ShDrawFlatButton(s, SetRect_(c), "Set", w->Hot == DT_SET, w->Pressed == DT_SET, Editing);
    if (Internet) FontDrawFit(s, Apxw.FontSmall, c.left + 24, c.top + 448, "Internet time will correct it at the next sync.",
                              RGB(96, 104, 116), c.right - c.left - 48);
    ShDrawButton(s, CloseRect(c), "Close", w->Hot == DT_CLOSE, w->Pressed == DT_CLOSE);
}

static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = ZoneRect(c);
    if (PtInRect(&r, x, y)) return DT_ZONE;
    for (int id = DT_DST; id <= DT_INTERNET; id++) {
        r = CheckRect(c, id);
        r.right = r.left + 380;
        if (PtInRect(&r, x, y)) return id;
    }
    r = SyncRect(c); if (PtInRect(&r, x, y)) return DT_SYNC;
    for (int f = 0; f < 5; f++)
        for (int up = 0; up < 2; up++) { r = SpinRect(c, f, up); if (PtInRect(&r, x, y)) return DT_SPIN + f * 2 + up; }
    r = SetRect_(c); if (PtInRect(&r, x, y)) return DT_SET;
    r = CloseRect(c); if (PtInRect(&r, x, y)) return DT_CLOSE;
    return 0;
}

static VOID Spin(int F, int Up)
{
    static const UCHAR len[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (!Editing) { HalQueryRealTimeClock(&Edit); Editing = TRUE; }
    int d = Up ? 1 : -1;
    switch (F) {
    case 0: Edit.Month = (SHORT)((Edit.Month - 1 + 12 + d) % 12 + 1); break;
    case 1: Edit.Day += d; break;
    case 2: Edit.Year = (SHORT)CLAMP(Edit.Year + d, 1980, 2199); break;
    case 3: Edit.Hour = (SHORT)((Edit.Hour + 24 + d) % 24); break;
    default: Edit.Minute = (SHORT)((Edit.Minute + 60 + d) % 60); break;
    }
    int days = len[Edit.Month - 1] + (Edit.Month == 2 && Edit.Year % 4 == 0 && (Edit.Year % 100 || Edit.Year % 400 == 0));
    if (Edit.Day < 1) Edit.Day = (SHORT)days;
    if (Edit.Day > days) Edit.Day = F == 1 ? 1 : (SHORT)days;
    Edit.Second = 0;
}

static VOID MenuCmd(PSHWINDOW w, int Cmd)
{
    if (Cmd >= CMD_ZONE && Cmd < CMD_ZONE + ZONE_COUNT) DtSetZone(Cmd - CMD_ZONE);
    ShInvalidateWindow(w);
    InvalidateTaskbarClock();
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    if (id == DT_ZONE) {
        /* by region, each a submenu */
        static SH_MENU_ITEM regions[5], items[5][ZONE_COUNT];
        static PCSTR const names[] = { "Coordinated Universal Time", "The Americas", "Europe and Africa", "Asia", "Australia and the Pacific" };
        ULONG count[5] = { 0 };
        for (int z = 0; z < ZONE_COUNT; z++) {
            int g = Zones[z].Region;
            items[g][count[g]++] = (SH_MENU_ITEM){ Zones[z].Name, CMD_ZONE + z, FALSE, z == Zone, .Radio = TRUE };
        }
        for (int g = 0; g < 5; g++) {
            BOOLEAN here = Zones[Zone].Region == g;
            if (g == RG_UTC) regions[g] = items[g][0];
            else regions[g] = (SH_MENU_ITEM){ names[g], 0, FALSE, here, items[g], count[g], .Radio = TRUE };
        }
        RECT r = ZoneRect(c);
        ShShowPopupMenu(w, regions, 5, r.left, r.bottom + 1);
        return;
    }
    if (id == DT_DST && Zones[Zone].Rule != DST_NONE) {
        LONGLONG utc = UtcNow();
        AutoDst = !AutoDst;
        SetClockFromUtc(utc);
        Save();
        InvalidateTaskbarClock();
    } else if (id == DT_INTERNET) {
        Internet = !Internet;
        Save();
        if (Internet) SyncNow();
    } else if (id == DT_SYNC) SyncNow();
    else if (id >= DT_SPIN && id < DT_SPIN + 10) Spin((id - DT_SPIN) / 2, (id - DT_SPIN) & 1);
    else if (id == DT_SET && Editing) {
        LONGLONG local = ToSecs(&Edit);
        /* what was typed is local time: whether it's in daylight saving depends on the date */
        LONGLONG utc = local - Zones[Zone].Bias * 60LL;
        if (WantDst(Zone, utc - 3600)) utc -= 3600;
        SetClockFromUtc(utc);
        Save();
        Editing = FALSE;
        DbgPrint("Time: set by hand to %u-%02u-%02u %02u:%02u\n", Edit.Year, Edit.Month, Edit.Day, Edit.Hour, Edit.Minute);
        InvalidateTaskbarClock();
    } else if (id == DT_CLOSE) { ShCloseWindow(w); return; }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x01 && !k->E0) { if (Editing) { Editing = FALSE; ShInvalidateWindow(w); } else ShCloseWindow(w); }
    else if (k->Code == 0x1C) Click(w, Editing ? DT_SET : DT_CLOSE, 0, 0, FALSE);
}

static VOID Tick(PSHWINDOW w)
{
    static SHORT lastSecond = 99;
    TIME_FIELDS t;
    HalQueryRealTimeClock(&t);
    if (t.Second != lastSecond) { lastSecond = t.Second; ShInvalidateWindow(w); }
}

static VOID Opened(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    if (!Loaded) Load();
    Editing = FALSE;
}

VOID DateTimeInitialize(VOID)
{
    SHWINDOW *w = &DateTimeWindow;
    w->Title = "Date and Time";
    w->Icon = ShIcons.Clock16 ? ShIcons.Clock16 : ShIcons.Taskbar16;
    w->Rect = MakeRect(300, 70, 470 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->FixedSize = TRUE;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Tick = Tick;
    w->MenuCommand = MenuCmd;
    w->Opened = Opened;
}
