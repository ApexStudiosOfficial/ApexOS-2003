/*
 * setup.c - Apex Office Setup (SETUP.EXE on the Apex Office disc).
 *
 * Copies the programs from the disc's OFFICE folder to C:\Program Files\Apex Office,
 * registers them with ApexOS (Start menu, Programs and Features, the file types they
 * open) and can put sample documents in Documents. Run again when Apex Office is
 * installed, it offers to repair or remove it.
 *
 * Apex Office comes in four editions, like Office 2010's: Personal, Professional, Web and
 * Complete. Each edition's disc says which it is in EDITION.INI ("Edition=Professional");
 * Setup asks for a product key of that edition and architecture first, and offers only the
 * programs the edition has. A disc without EDITION.INI (the one a build makes) takes any
 * edition's key and installs that edition. "Bundled=1" (ApexOS Ultimate's built-in copy)
 * needs no key. Keys: FNV-1a of "ApexOffice-21:<edition>:<architecture>:" (tools/mkkeys.py).
 */
#include "ofc.h"

static SHWINDOW Win;
#define PRODUCT   "Apex Office"
#if ERA_2000
#define VERSION   "9.0"                 /* each era's Apex Office numbers itself as its Office did */
#elif ERA_XP
#define VERSION   "10.0"
#elif ERA_2007
#define VERSION   "12.0"
#elif ERA_2010
#define VERSION   "14.0"
#elif ERA_2013
#define VERSION   "15.0"
#else
#define VERSION   "16.0"
#endif
#define PUBLISHER "Apex Studios"
static const WCHAR Target[] = L"C:\\Program Files\\Apex Office";

enum { PG_KEY, PG_WELCOME, PG_OPTIONS, PG_COPY, PG_DONE, PG_FAILED, PG_MAINT, PG_REMOVED };
static int Page;
static WCHAR Source[260];              /* the disc's OFFICE folder */
static PAPXIMAGE BigIcon;

/* what to install: the eleven programs, the fonts and the samples */
enum { C_WRITE, C_SHEETS, C_SHOW, C_PUBLISH, C_NOTEBOOK, C_BASE, C_MAIL, C_FORMS, C_FILLER, C_WORKSPACE, C_PAGES, C_FONTS, C_SAMPLES, C_COUNT };
#define PROGRAMS 11
static BOOLEAN Want[C_COUNT];

/* the editions, and which programs each has (the fonts and samples come with all of them) */
enum { OE_PERSONAL, OE_PROFESSIONAL, OE_WEB, OE_COMPLETE, OE_COUNT, OE_ANY = -1 };
static const PCSTR OeNames[OE_COUNT] = { "Personal", "Professional", "Web", "Complete" };
#define B(c) (1u << (c))
static const ULONG OeHas[OE_COUNT] = {
    B(C_WRITE) | B(C_SHEETS) | B(C_SHOW) | B(C_MAIL) | B(C_PAGES),
    B(C_WRITE) | B(C_SHEETS) | B(C_SHOW) | B(C_MAIL) | B(C_FORMS) | B(C_FILLER) | B(C_PUBLISH) | B(C_BASE) | B(C_NOTEBOOK),
    B(C_MAIL) | B(C_PAGES) | B(C_PUBLISH),
    0x7FF,                                                       /* all eleven */
};
static const PCSTR OeText[OE_COUNT] = {
    "Apex Write, Apex Sheets and Apex Show for documents, numbers and presentations, Apex Mail for e-mail and your "
    "calendar, and Apex Pages for web sites.",
    "Apex Write, Apex Sheets and Apex Show, Apex Mail, Apex Forms Designer and Filler for forms, Apex Publish for flyers "
    "and newsletters, Apex Base for databases and Apex Notebook for notes.",
    "Apex Mail for e-mail and your calendar, Apex Pages for web sites and Apex Publish for flyers and newsletters.",
    "Apex Write, Apex Sheets and Apex Show, Apex Publish, Apex Notebook, Apex Base, Apex Mail, Apex Forms Designer and "
    "Filler, Apex Pages, and Apex Workspace for synced shared folders.",
};
static int DiscEdition = OE_ANY;        /* EDITION.INI on the disc */
static BOOLEAN Bundled;                 /* ApexOS Ultimate's copy: no key */
static int Edition = OE_COMPLETE;       /* what's being installed */
static CHAR KeyRaw[26];                 /* the key typed so far, without dashes */
static int KeyEdition = OE_ANY;         /* the edition the typed key is for, when it fits this disc */
static BOOLEAN KeyWrong;                /* 25 characters, but not a key for this disc */
#ifdef __x86_64__
#define ARCH_NAME "x86-64"
#else
#define ARCH_NAME "x86"
#endif
static BOOLEAN Has(int c) { return (OeHas[Edition] >> c & 1) || c >= PROGRAMS; }
static const PCSTR CompName[C_COUNT] = { "Apex Write", "Apex Sheets", "Apex Show", "Apex Publish", "Apex Notebook", "Apex Base", "Apex Mail",
                                         "Apex Forms Designer", "Apex Forms Filler", "Apex Workspace", "Apex Pages", "Fonts", "Sample documents" };
static const PCSTR CompText[C_COUNT] = {
    "Documents (.rtf)", "Spreadsheets (.asx, .csv)", "Presentations (.ashow)", "Flyers and newsletters (.apub)", "Notes and lists (.anb)",
    "Databases (.abase)", "E-mail, calendar, contacts", "Design forms (.aform)", "Fill in forms (.axml)", "Synced shared folders",
    "Web sites", "The Office font families", "A letter, a budget and a slide show",
};
static const SH_INSTALL_PROGRAM Programs[PROGRAMS] = {
    { "Apex Write", "write.exe", "WRITE.EXE", "WRITE.AIM", "Write letters, reports and other documents", ".rtf" },
    { "Apex Sheets", "sheets.exe", "SHEETS.EXE", "SHEETS.AIM", "Work with numbers, budgets and lists", ".asx .csv" },
    { "Apex Show", "show.exe", "SHOW.EXE", "SHOW.AIM", "Make presentations and show them", ".ashow" },
    { "Apex Publish", "publish.exe", "PUBLISH.EXE", "PUBLISH.AIM", "Make flyers, newsletters, cards and signs", ".apub" },
    { "Apex Notebook", "notebook.exe", "NOTEBOOK.EXE", "NOTEBOOK.AIM", "Keep notes, lists and ideas in notebooks", ".anb" },
    { "Apex Base", "base.exe", "BASE.EXE", "BASE.AIM", "Keep track of things in a database", ".abase" },
    { "Apex Mail", "mail.exe", "MAIL.EXE", "MAIL.AIM", "E-mail, calendar, contacts and tasks", "" },
    { "Apex Forms Designer", "forms.exe", "FORMS.EXE", "FORMS.AIM", "Design forms that collect information", "" },
    { "Apex Forms Filler", "filler.exe", "FILLER.EXE", "FILLER.AIM", "Fill in forms", ".aform .axml" },
    { "Apex Workspace", "workspace.exe", "WORKSPACE.EXE", "WORKSPACE.AIM", "Work on shared documents, synced and offline", "" },
    { "Apex Pages", "pages.exe", "PAGES.EXE", "PAGES.AIM", "Make web sites and publish them", "" },
};
static const PCWSTR Icons16[PROGRAMS] = { L"WRITE16.AIM", L"SHEETS16.AIM", L"SHOW16.AIM", L"PUBLIS16.AIM", L"NOTEBO16.AIM", L"BASE16.AIM",
                                          L"MAIL16.AIM", L"FORMS16.AIM", L"FILLER16.AIM", L"WORKSP16.AIM", L"PAGES16.AIM" };

/* the copying, a file per tick */
typedef struct { WCHAR From[260], To[260]; BOOLEAN Optional; } COPY_JOB;
#define MAX_JOBS 800                   /* the fonts are most of them */
static COPY_JOB Jobs[MAX_JOBS];
static ULONG JobCount, JobDone, TotalKB;
static CHAR Current[160], FailText[300];
static BOOLEAN OpenWhenDone = TRUE;
static BOOLEAN Auto;                   /* "/auto": ApexOS Ultimate's Setup installing it at First Boot, no questions */
static BOOLEAN AutoDesktop;            /* "/auto-desktop": and icons on the desktop (Setup asked) */
static ULONG Frame;

enum { EL_NEXT = 1, EL_BACK, EL_CANCEL, EL_CUSTOM, EL_CHECK = 10, EL_OPEN = 40, EL_REPAIR, EL_REMOVE };

static BOOLEAN Installed(VOID)
{
    for (ULONG i = 0; i < ShProductCount; i++) if (!_stricmp(ShProducts[i].Name, PRODUCT)) return TRUE;
    return FALSE;
}

/* ------------------------------------------------------------ product keys */
static const CHAR KeyAlphabet[] = "BCDFGHJKMPQRTVWXY2346789";

static BOOLEAN KeySums(PCSTR k, PCSTR Salt)
{
    ULONG h = 0x811C9DC5;
    for (PCSTR p = Salt; *p; p++) { h ^= (UCHAR)*p; h *= 0x01000193; }
    for (int i = 0; i < 20; i++) { h ^= (UCHAR)k[i]; h *= 0x01000193; }
    h %= 24u * 24 * 24 * 24 * 24;
    for (int i = 24; i >= 20; i--) {
        if (k[i] != KeyAlphabet[h % 24]) return FALSE;
        h /= 24;
    }
    return TRUE;
}

/* the edition a 25-character key is for: *OtherArch when it's the other architecture's */
static int KeyFor(PCSTR k, BOOLEAN *OtherArch)
{
    CHAR salt[64];
    *OtherArch = FALSE;
    for (int a = 0; a < 2; a++)
        for (int e = 0; e < OE_COUNT; e++) {
            _snprintf(salt, sizeof(salt), "ApexOffice-21:%s:%s:", OeNames[e], a ? (strcmp(ARCH_NAME, "x86") ? "x86" : "x86-64") : ARCH_NAME);
            if (KeySums(k, salt)) { *OtherArch = a != 0; return e; }
        }
    return OE_ANY;
}

static VOID KeyChanged(VOID)
{
    KeyEdition = OE_ANY;
    KeyWrong = FALSE;
    if (strlen(KeyRaw) != 25) return;
    BOOLEAN other;
    int e = KeyFor(KeyRaw, &other);
    if (e != OE_ANY && !other && (DiscEdition == OE_ANY || e == DiscEdition)) KeyEdition = e;
    else KeyWrong = TRUE;
}

static VOID KeyFormatted(PCHAR Out)
{
    ULONG n = 0;
    for (ULONG i = 0; KeyRaw[i]; i++) {
        if (i && i % 5 == 0) Out[n++] = '-';
        Out[n++] = KeyRaw[i];
    }
    Out[n] = 0;
}

/* "Edition=Professional" and "Bundled=1" from EDITION.INI on the disc, or in the installed folder */
static VOID ReadEditionFile(PCWSTR Folder, int *Ed, BOOLEAN *Bund)
{
    WCHAR f[260];
    ShJoinPath(f, ARRAYSIZE(f), Folder, L"EDITION.INI");
    PCHAR d;
    ULONG len;
    if (!NT_SUCCESS(IoReadWholeFile(f, (PVOID *)&d, &len))) return;
    for (ULONG i = 0; i < len; i++) {
        if (i && d[i - 1] != '\n') continue;
        if (!_strnicmp(d + i, "Edition=", 8)) {
            for (int e = 0; e < OE_COUNT; e++) {
                SIZE_T n = strlen(OeNames[e]);
                if (i + 8 + n <= len && !_strnicmp(d + i + 8, OeNames[e], n)) *Ed = e;
            }
        } else if (Bund && !_strnicmp(d + i, "Bundled=1", 9)) *Bund = TRUE;
    }
    ExFreePool(d);
}

/* ------------------------------------------------------------ drawing helpers */
static LONG Wrapped(PSURFACE s, PAPXFONT f, LONG x, LONG y, LONG MaxW, PCSTR Text, ULONG Color)
{
    CHAR line[256];
    PCSTR p = Text;
    while (*p) {
        ULONG n = 0, lastSpace = 0;
        PCSTR lastP = NULL;
        while (*p && *p != '\n' && n < sizeof(line) - 1) {
            line[n++] = *p;
            line[n] = 0;
            if (*p == ' ') { lastSpace = n - 1; lastP = p; }
            if (FontMeasure(f, line) > MaxW && lastP) { n = lastSpace; line[n] = 0; p = lastP; break; }
            p++;
        }
        line[n] = 0;
        FontDraw(s, f, x, y, line, Color);
        y += f->LineHeight + 2;
        if (*p == ' ' || *p == '\n') p++;
    }
    return y;
}

static VOID ProgressBar(PSURFACE s, RECT r, ULONG Value, ULONG Max)
{
    GdiRoundRect(s, r, 3, RGB(230, 230, 230), RGB(248, 248, 248));
    GdiRoundFrame(s, r, 3, RGB(170, 175, 182));
    LONG w = (LONG)((r.right - r.left - 2) * Value / MAX(Max, 1u));
    if (w > 0) {
        RECT f = MakeRect(r.left + 1, r.top + 1, w, r.bottom - r.top - 2);
        GdiRoundRect(s, f, 2, RGB(232, 120, 70), RGB(196, 75, 35));
        GdiRoundRect(s, MakeRect(f.left, f.top, w, (f.bottom - f.top) / 2), 2, ARGB(110, 255, 255, 255), ARGB(30, 255, 255, 255));
    }
}

/* ------------------------------------------------------------ layout */
static RECT Content(RECT c) { return (RECT){ c.left + 32, c.top + 92, c.right - 32, c.bottom - 60 }; }
static RECT NextRect(RECT c) { return MakeRect(c.right - 124, c.bottom - 44, 108, 30); }
static RECT BackRect(RECT c) { return MakeRect(c.right - 240, c.bottom - 44, 108, 30); }
static RECT CheckRect(RECT c, int i) { RECT r = Content(c); LONG cw = (r.right - r.left) / 2; return MakeRect(r.left + (i % 2) * cw, r.top + 36 + (i / 2) * 38, cw - 6, 36); }
static RECT CustomRect(RECT c) { return MakeRect(c.right - 356, c.bottom - 44, 108, 30); }
static RECT OpenRect(RECT c) { RECT r = Content(c); return MakeRect(r.left, r.top + 120, 260, 24); }
static RECT RepairRect(RECT c) { RECT r = Content(c); return MakeRect(r.left, r.top + 60, r.right - r.left, 56); }
static RECT RemoveRect(RECT c) { RECT r = Content(c); return MakeRect(r.left, r.top + 126, r.right - r.left, 56); }

static RECT KeyRect(RECT c) { RECT r = Content(c); return MakeRect(r.left, r.top + 104, 330, 34); }

static ULONG NeedKB(VOID)
{
    static const ULONG kb[C_COUNT] = { 200, 210, 200, 190, 190, 230, 280, 190, 190, 190, 230, 26000, 8 };
    ULONG n = 30;
    for (int i = 0; i < C_COUNT; i++) if (Want[i] && Has(i)) n += kb[i];
    return n;
}

static BOOLEAN AnyProgram(VOID) { for (int i = 0; i < PROGRAMS; i++) if (Want[i] && Has(i)) return TRUE; return FALSE; }

/* the options page lists the edition's programs, then the fonts and samples */
static int ShownCount(VOID) { int n = 0; for (int i = 0; i < C_COUNT; i++) if (Has(i)) n++; return n; }
static int Shown(int Slot) { for (int i = 0; i < C_COUNT; i++) if (Has(i) && !Slot--) return i; return -1; }

/* ------------------------------------------------------------ painting */
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, RGB(255, 255, 255));
    RECT head = { c.left, c.top, c.right, c.top + 72 };
    /* the banner, in its era's manner */
    ULONG title = RGB(150, 52, 22), sub = RGB(150, 90, 70);
    if (ERA_CLASSIC) { GdiGradientRect(s, head, ERA_XP ? RGB(60, 110, 200) : RGB(0, 0, 128), ERA_XP ? RGB(140, 180, 240) : RGB(16, 132, 208)); title = RGB(255, 255, 255); sub = RGB(220, 230, 250); }
    else if (ERA_2007) { GdiGradientRect(s, head, RGB(255, 236, 200), RGB(250, 180, 90)); title = RGB(120, 50, 0); sub = RGB(130, 80, 30); }
    else if (ERA_2013 || ERA_2016) { GdiFillRect(s, head, RGB(210, 71, 38)); title = RGB(255, 255, 255); sub = RGB(250, 220, 210); }
    else if (ERA_365) { GdiFillRect(s, head, RGB(243, 243, 243)); title = RGB(32, 32, 32); sub = RGB(96, 96, 96); }
    else GdiGradientRect(s, head, RGB(250, 226, 210), RGB(240, 196, 170));
    GdiFillRect(s, MakeRect(c.left, head.bottom, c.right - c.left, 1), ERA_365 ? RGB(224, 224, 224) : ERA_CLASSIC ? RGB(0, 0, 0) : RGB(220, 160, 130));
    if (BigIcon) GdiDrawImage(s, BigIcon, c.left + 20, c.top + 12, 255);
    FontDraw(s, Apxw.FontDisplay, c.left + 82, c.top + 46, OFC_PRODUCT " Setup", title);
    if (Page != PG_KEY || DiscEdition != OE_ANY) {
        CHAR ed[48];
        _snprintf(ed, sizeof(ed), "%s edition", OeNames[Page == PG_KEY ? DiscEdition : Edition]);
        FontDraw(s, Apxw.FontSmall, c.left + 84, c.top + 64, ed, sub);
    }
    FontDraw(s, Apxw.FontSmall, c.right - 20 - FontMeasure(Apxw.FontSmall, "Version " VERSION), c.top + 64, "Version " VERSION, sub);

    RECT r = Content(c);
    LONG mw = r.right - r.left;
    ULONG ink = RGB(50, 60, 74), head2 = RGB(20, 30, 44);
    switch (Page) {
    case PG_KEY: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Enter your product key", head2);
        CHAR b[300];
        _snprintf(b, sizeof(b), "Type the 25-character product key that came with Apex Office%s%s (" ARCH_NAME "). You'll find it on the "
                  "label inside the box, or in docs\\ProductKeys.txt. The dashes are added for you.",
                  DiscEdition == OE_ANY ? "" : " ", DiscEdition == OE_ANY ? "" : OeNames[DiscEdition]);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, b, ink);
        RECT k = KeyRect(c);
        GdiFillRect(s, k, RGB(255, 255, 255));
        GdiRoundFrame(s, k, 2, ShIsActive(w) ? RGB(230, 120, 70) : RGB(171, 173, 179));
        CHAR f[32];
        KeyFormatted(f);
        LONG x = k.left + 10 + FontDraw(s, Apxw.FontMono, k.left + 10, k.top + 23, f, RGB(20, 30, 44));
        if ((Frame / 15) % 2 == 0 && ShIsActive(w) && strlen(KeyRaw) < 25) GdiFillRect(s, MakeRect(x + 1, k.top + 8, 1, 18), RGB(0, 0, 0));
        if (KeyEdition != OE_ANY) {
            LONG cx = k.right + 14, cy = k.top + 17;
            GdiFillRect(s, MakeRect(cx, cy, 3, 6), RGB(30, 150, 60));
            for (int i = 0; i < 9; i++) GdiFillRect(s, MakeRect(cx + 2 + i, cy + 4 - i, 3, 3), RGB(30, 150, 60));
            _snprintf(b, sizeof(b), OFC_PRODUCT " %s", OeNames[KeyEdition]);
            FontDraw(s, Apxw.FontUiBold, k.right + 34, k.top + 22, b, RGB(30, 120, 50));
            _snprintf(b, sizeof(b), "%s: %s", OeNames[KeyEdition], OeText[KeyEdition]);
            Wrapped(s, Apxw.FontUi, r.left, k.bottom + 26, mw, b, ink);
        } else if (KeyWrong) {
            BOOLEAN other;
            int e = KeyFor(KeyRaw, &other);
            if (e != OE_ANY && other)
                _snprintf(b, sizeof(b), "This is a key for the %s version of Apex Office %s. This is the " ARCH_NAME " Setup: "
                          "use the other Setup on the disc, or a key for " ARCH_NAME ".", strcmp(ARCH_NAME, "x86") ? "x86" : "x86-64", OeNames[e]);
            else if (e != OE_ANY)
                _snprintf(b, sizeof(b), "This is a key for Apex Office %s, and this is the Apex Office %s disc. "
                          "Use the %s disc, or a key for %s.", OeNames[e], OeNames[DiscEdition], OeNames[e], OeNames[DiscEdition]);
            else
                _snprintf(b, sizeof(b), "This product key isn't correct. Check that you typed it the way it's printed, "
                          "and that it's an Apex Office key, not an ApexOS one.");
            Wrapped(s, Apxw.FontUi, r.left, k.bottom + 26, mw, b, RGB(170, 60, 20));
        }
        break;
    }
    case PG_WELCOME: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Welcome", head2);
        CHAR b[600];
        _snprintf(b, sizeof(b), "Setup installs " OFC_PRODUCT " %s on this computer: %s The Office fonts come with it.\n\n"
                  "Click Install Now to install all of it, or Customize to pick. The programs go in C:\\Program Files\\Apex Office "
                  "and appear on the Start menu under All Programs > Apex Office.", OeNames[Edition], OeText[Edition]);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, b, ink);
        if (!ShIsAdmin())
            Wrapped(s, Apxw.FontSmall, r.left, r.bottom - 22, mw,
                    "Installing programs needs an administrator. Apex99 will ask for permission.", RGB(130, 100, 40));
        break;
    }
    case PG_OPTIONS: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Installation Options: what would you like to install?", head2);
        for (int slot = 0; slot < ShownCount(); slot++) {
            int i = Shown(slot);
            RECT k = CheckRect(c, slot);
            BOOLEAN hot = w->Hot == EL_CHECK + i;
            if (hot) GdiRoundRect(s, k, 4, RGB(253, 240, 232), RGB(253, 240, 232));
            ShDrawCheckbox(s, k.left + 6, k.top + 4, Want[i], hot);
            FontDraw(s, Apxw.FontUiBold, k.left + 28, k.top + 15, CompName[i], head2);
            FontDraw(s, Apxw.FontSmall, k.left + 28, k.top + 31, CompText[i], RGB(100, 110, 122));
        }
        CHAR b[160], sz[32];
        ShFormatSize(sz, sizeof(sz), (ULONGLONG)NeedKB() * 1024);
        _snprintf(b, sizeof(b), "Installs to C:\\Program Files\\Apex Office  \xC2\xB7  needs %s", sz);
        FontDrawFit(s, Apxw.FontSmall, r.left, r.bottom - 6, b, RGB(110, 120, 132), mw);
        break;
    }
    case PG_COPY: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Installing " OFC_PRODUCT "...", head2);
        ProgressBar(s, MakeRect(r.left, r.top + 60, mw, 18), JobDone, JobCount + 1);
        FontDrawFit(s, Apxw.FontSmall, r.left, r.top + 100, Current, RGB(110, 120, 132), mw);
        break;
    }
    case PG_DONE: {
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, OFC_PRODUCT " is installed", head2);
        LONG y = Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw,
                "Find the programs on the Start menu under All Programs > Apex Office, or double-click "
                "a document to open it in the right one.", ink);
        UNREFERENCED_PARAMETER(y);
        if (Want[C_WRITE] && Has(C_WRITE) && Want[C_SAMPLES]) {
            RECT o = OpenRect(c);
            ShDrawCheckbox(s, o.left, o.top + 2, OpenWhenDone, w->Hot == EL_OPEN);
            FontDraw(s, Apxw.FontUi, o.left + 24, o.top + 16, "Open the welcome letter", ink);
        }
        break;
    }
    case PG_FAILED:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Apex Office couldn't be installed", RGB(170, 40, 30));
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, FailText, ink);
        break;
    case PG_MAINT: {
        CHAR t0[64];
        _snprintf(t0, sizeof(t0), OFC_PRODUCT " %s is already installed", OeNames[Edition]);
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, t0, head2);
        FontDraw(s, Apxw.FontUi, r.left, r.top + 40, "What would you like to do?", ink);
        static PCSTR const t[2] = { "Repair", "Remove" };
        static PCSTR const d[2] = { "Copy the programs again and fix their Start menu entries. Your documents are kept.",
                                    "Remove Apex Office from this computer. Your documents are kept." };
        for (int i = 0; i < 2; i++) {
            RECT k = i ? RemoveRect(c) : RepairRect(c);
            BOOLEAN hot = w->Hot == EL_REPAIR + i;
            GdiRoundRect(s, k, 5, hot ? RGB(253, 240, 232) : RGB(248, 248, 250), hot ? RGB(253, 240, 232) : RGB(248, 248, 250));
            GdiRoundFrame(s, k, 5, hot ? RGB(230, 150, 110) : RGB(214, 216, 222));
            FontDraw(s, Apxw.FontUiBold, k.left + 14, k.top + 22, t[i], RGB(150, 52, 22));
            FontDrawFit(s, Apxw.FontSmall, k.left + 14, k.top + 42, d[i], RGB(90, 100, 112), k.right - k.left - 28);
        }
        break;
    }
    case PG_REMOVED:
        FontDraw(s, Apxw.FontUiBold, r.left, r.top + 10, "Apex Office has been removed", head2);
        Wrapped(s, Apxw.FontUi, r.left, r.top + 40, mw, "The programs and their Start menu entries are gone. "
                "Documents you made with them are still in your folders.", ink);
        break;
    }

    RECT foot = { c.left, c.bottom - 56, c.right, c.bottom };
    GdiFillRect(s, foot, RGB(240, 240, 240));
    GdiFillRect(s, MakeRect(foot.left, foot.top, foot.right - foot.left, 1), RGB(223, 223, 223));
    switch (Page) {
    case PG_KEY:
        ShDrawButton(s, BackRect(c), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
        if (KeyEdition != OE_ANY) ShDrawButton(s, NextRect(c), "Continue", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        else ShDrawFlatButton(s, NextRect(c), "Continue", FALSE, FALSE, FALSE);
        break;
    case PG_WELCOME:
        ShDrawButton(s, CustomRect(c), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
        ShDrawButton(s, BackRect(c), "Customize", w->Hot == EL_CUSTOM, w->Pressed == EL_CUSTOM);
        ShDrawButton(s, NextRect(c), "Install Now", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        break;
    case PG_OPTIONS:
        ShDrawButton(s, BackRect(c), "Back", w->Hot == EL_BACK, w->Pressed == EL_BACK);
        if (AnyProgram()) ShDrawButton(s, NextRect(c), "Install", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        else ShDrawFlatButton(s, NextRect(c), "Install", FALSE, FALSE, FALSE);
        break;
    case PG_COPY: break;
    case PG_MAINT:
        ShDrawButton(s, NextRect(c), "Cancel", w->Hot == EL_CANCEL, w->Pressed == EL_CANCEL);
        break;
    default:
        ShDrawButton(s, NextRect(c), Page == PG_DONE ? "Finish" : "Close", w->Hot == EL_NEXT, w->Pressed == EL_NEXT);
        break;
    }
}

/* ------------------------------------------------------------ installing */
static VOID AddJob(PCWSTR FromDir, PCWSTR FromName, PCWSTR ToDir, PCWSTR ToName, BOOLEAN Optional)
{
    if (JobCount >= MAX_JOBS) return;
    COPY_JOB *j = &Jobs[JobCount++];
    ShJoinPath(j->From, ARRAYSIZE(j->From), FromDir, FromName);
    ShJoinPath(j->To, ARRAYSIZE(j->To), ToDir, ToName);
    j->Optional = Optional;
}

static VOID MakeFolders(PCWSTR Path)
{
    WCHAR p[260];
    wcsncpy(p, Path, 259);
    p[259] = 0;
    for (PWCHAR c = p + 3;; c++) {
        BOOLEAN end = !*c;
        if (*c != '\\' && !end) continue;
        WCHAR save = *c;
        *c = 0;
        HANDLE h;
        if (NT_SUCCESS(ZwCreateFile(&h, p, FILE_OPEN_IF, FILE_DIRECTORY_FILE, 0, NULL))) ZwClose(h);
        *c = save;
        if (end) break;
    }
}

static VOID Fail(PCSTR What, NTSTATUS St)
{
    CHAR why[96];
    ShStatusText(St, why, sizeof(why));
    _snprintf(FailText, sizeof(FailText), "%s\n\n%s\n\nNothing was added to the Start menu. You can run Setup again.", What, why);
    Page = PG_FAILED;
    ShInvalidateWindow(&Win);
}

static PCWSTR FontFrom, FontTo;
static VOID EachFont(PVOID Ctx, PCWSTR Name, BOOLEAN Folder, ULONGLONG Size, LONGLONG Written)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Size); UNREFERENCED_PARAMETER(Written);
    if (!Folder) AddJob(FontFrom, Name, FontTo, Name, TRUE);
}
static VOID MakeFolders(PCWSTR Path);
static VOID StartCopy(VOID)
{
    if (IoQueryDriveKind('C') != DRIVE_KIND_FIXED) {
        Fail("Apex Office installs on drive C:, and this computer doesn't have one. Install ApexOS on the hard disk first.",
             STATUS_OBJECT_PATH_NOT_FOUND);
        return;
    }
    JobCount = JobDone = TotalKB = 0;
    for (int i = 0; i < PROGRAMS; i++) {
        if (!Want[i] || !Has(i)) continue;
        WCHAR f[32], ic[32];
        RtlAnsiToUnicode(f, ARRAYSIZE(f), Programs[i].File);
        RtlAnsiToUnicode(ic, ARRAYSIZE(ic), Programs[i].Icon);
        AddJob(Source, f, Target, f, FALSE);
        AddJob(Source, ic, Target, ic, TRUE);
        AddJob(Source, Icons16[i], Target, Icons16[i], TRUE);
    }
    AddJob(Source, L"OFFICE.AIM", Target, L"PRODUCT.AIM", TRUE);
    /* the icons in each era's style (Milestone 29): ICONS\<set> on the disc and in the program's folder */
    static const PCWSTR sets[] = { L"CLASSIC", L"LUNA", L"AERO", L"M8", L"M10" };
    for (int k = 0; k < (int)ARRAYSIZE(sets); k++) {
        WCHAR from[260], to[260], rel[32];
        _snwprintf(rel, ARRAYSIZE(rel), L"ICONS\\%s", sets[k]);
        ShJoinPath(from, ARRAYSIZE(from), Source, rel);
        ShJoinPath(to, ARRAYSIZE(to), Target, rel);
        MakeFolders(to);
        for (int i = 0; i < PROGRAMS; i++) {
            if (!Want[i] || !Has(i)) continue;
            WCHAR ic[32];
            RtlAnsiToUnicode(ic, ARRAYSIZE(ic), Programs[i].Icon);
            AddJob(from, ic, to, ic, TRUE);
            AddJob(from, Icons16[i], to, Icons16[i], TRUE);
        }
    }
    if (Want[C_FONTS]) {
        /* the disc's FONTS folder (beside OFFICE), to Program Files\Apex Office\FONTS, where the programs look */
        WCHAR from[260], to[260];
        wcscpy(from, Source);
        PWCHAR sl = wcsrchr(from, '\\');
        if (sl) *sl = 0;
        ShJoinPath(from, ARRAYSIZE(from), from, L"FONTS");
        ShJoinPath(to, ARRAYSIZE(to), Target, L"FONTS");
        MakeFolders(to);
        WCHAR lic[260], licTo[260];
        ShJoinPath(lic, ARRAYSIZE(lic), from, L"LICENSES");
        ShJoinPath(licTo, ARRAYSIZE(licTo), to, L"LICENSES");
        MakeFolders(licTo);
        FontFrom = from; FontTo = to;
        OfcListFolder(from, EachFont, NULL);
        FontFrom = lic; FontTo = licTo;
        OfcListFolder(lic, EachFont, NULL);
    }
    if (Want[C_SAMPLES]) {
        WCHAR docs[260], samples[260];
        ShJoinPath(samples, ARRAYSIZE(samples), Source, L"SAMPLES");
        if (OfcDocumentsFolder(docs, ARRAYSIZE(docs))) {
            if (Want[C_WRITE] && Has(C_WRITE)) AddJob(samples, L"WELCOME.RTF", docs, L"Welcome to Apex Office.rtf", TRUE);
            if (Want[C_SHEETS] && Has(C_SHEETS)) AddJob(samples, L"BUDGET.CSV", docs, L"Household Budget.csv", TRUE);
            if (Want[C_SHOW] && Has(C_SHOW)) AddJob(samples, L"TOUR.ASH", docs, L"Apex Office Tour.ashow", TRUE);
        }
    }
    MakeFolders(Target);
    Page = PG_COPY;
    strcpy(Current, "Getting ready...");
    ShInvalidateWindow(&Win);
}

static VOID Register(VOID)
{
    SH_INSTALL_PROGRAM list[PROGRAMS];
    ULONG n = 0;
    for (int i = 0; i < PROGRAMS; i++) if (Want[i] && Has(i)) list[n++] = Programs[i];
    ShInstallOptions(SH_INSTALL_NO_DESKTOP);                  /* asked at the end, or by ApexOS Setup (Milestone 38) */
    NTSTATUS st = ShInstallProduct(PRODUCT, PUBLISHER, VERSION, Target, MAX(TotalKB, 1u), list, n);
    if (!NT_SUCCESS(st)) { Fail("Apex Office couldn't be added to the Start menu.", st); return; }
    /* which edition this is (Setup's maintenance page and Help > About read it) */
    {
        WCHAR f[260];
        CHAR t[160], k[32];
        KeyFormatted(k);
        ShJoinPath(f, ARRAYSIZE(f), Target, L"EDITION.INI");
        ULONG len = (ULONG)_snprintf(t, sizeof(t), "Edition=%s\r\nArch=" ARCH_NAME "\r\n%s%s%s", OeNames[Edition],
                                     KeyRaw[0] ? "ProductKey=" : "", KeyRaw[0] ? k : "", KeyRaw[0] ? "\r\n" : "Bundled=1\r\n");
        IoWriteWholeFile(f, t, len);
    }
    ShFilesChanged();
    DbgPrint("Office Setup: installed %u programs, %u KB\n", n, TotalKB);
    Page = PG_DONE;
    ShInvalidateWindow(&Win);
    if (Auto) { if (AutoDesktop) ShProductDesktopShortcuts(PRODUCT); Auto = AutoDesktop = FALSE; ShCloseWindow(&Win); }
    else { static PCSTR const p[] = { PRODUCT }; ShAskDesktopIcons(&Win, "Apex Office", p, 1); }
}

static VOID CopyNext(VOID)
{
    if (JobDone >= JobCount) { Register(); return; }
    COPY_JOB *j = &Jobs[JobDone];
    PCWSTR leaf = wcsrchr(j->To, L'\\');
    CHAR n[96];
    ShUtf16ToUtf8(n, sizeof(n), leaf ? leaf + 1 : j->To, (ULONG)wcslen(leaf ? leaf + 1 : j->To));
    _snprintf(Current, sizeof(Current), "Copying %s (%lu of %lu)", n, JobDone + 1, JobCount);
    PVOID data;
    ULONG size;
    NTSTATUS st = IoReadWholeFile(j->From, &data, &size);
    if (NT_SUCCESS(st)) {
        st = IoWriteWholeFile(j->To, data, size);
        ExFreePool(data);
        TotalKB += (size + 1023) / 1024;
    }
    if (!NT_SUCCESS(st) && !j->Optional) {
        CHAR m[200];
        _snprintf(m, sizeof(m), "%s couldn't be copied.", n);
        Fail(m, st);
        return;
    }
    JobDone++;
    ShInvalidateWindow(&Win);
}

static VOID ElevatedFor(PVOID Ctx, BOOLEAN Allowed)
{
    int what = (int)(ULONG_PTR)Ctx;
    if (!Allowed) return;
    if (what == EL_REMOVE) {
        NTSTATUS st = ShUninstallProduct(PRODUCT);
        if (!NT_SUCCESS(st)) { Fail("Apex Office couldn't be removed completely.", st); return; }
        ShFilesChanged();
        Page = PG_REMOVED;
        ShInvalidateWindow(&Win);
    } else StartCopy();
}

static VOID AsAdmin(int What)
{
    if (ShIsAdmin()) ElevatedFor((PVOID)(ULONG_PTR)What, TRUE);
    else ShElevate(OFC_PRODUCT " Setup", BigIcon ? BigIcon : ShIcons.Setup, ElevatedFor, (PVOID)(ULONG_PTR)What);
}

static VOID RemoveAnswer(PVOID Ctx, int Button)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (Button == 0) AsAdmin(EL_REMOVE);
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT n = NextRect(c), b = BackRect(c);
    if (Page == PG_COPY) return 0;
    if (Page == PG_KEY) {
        if (PtInRect(&b, x, y)) return EL_CANCEL;
        return PtInRect(&n, x, y) && KeyEdition != OE_ANY ? EL_NEXT : 0;
    }
    if (PtInRect(&n, x, y)) return Page == PG_MAINT ? EL_CANCEL : EL_NEXT;
    RECT cu = CustomRect(c);
    if (PtInRect(&cu, x, y) && Page == PG_WELCOME) return EL_CANCEL;
    if (PtInRect(&b, x, y) && Page == PG_WELCOME) return EL_CUSTOM;
    if (PtInRect(&b, x, y) && Page == PG_OPTIONS) return EL_BACK;
    if (Page == PG_OPTIONS) for (int slot = 0; slot < ShownCount(); slot++) { RECT k = CheckRect(c, slot); if (PtInRect(&k, x, y)) return EL_CHECK + Shown(slot); }
    if (Page == PG_DONE && Want[C_WRITE] && Has(C_WRITE) && Want[C_SAMPLES]) { RECT o = OpenRect(c); if (PtInRect(&o, x, y)) return EL_OPEN; }
    if (Page == PG_MAINT) {
        RECT a = RepairRect(c), d = RemoveRect(c);
        if (PtInRect(&a, x, y)) return EL_REPAIR;
        if (PtInRect(&d, x, y)) return EL_REMOVE;
    }
    return 0;
}

static VOID Finish(VOID)
{
    BOOLEAN open = Page == PG_DONE && OpenWhenDone && Want[C_WRITE] && Has(C_WRITE) && Want[C_SAMPLES];
    ShCloseWindow(&Win);
    if (open) {
        WCHAR docs[260], f[300], exe[300];
        if (OfcDocumentsFolder(docs, ARRAYSIZE(docs))) {
            ShJoinPath(f, ARRAYSIZE(f), docs, L"Welcome to Apex Office.rtf");
            ShJoinPath(exe, ARRAYSIZE(exe), Target, L"WRITE.EXE");
            ShRunProgramFile(exe, f, FALSE);
        }
    }
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= EL_CHECK && id < EL_CHECK + C_COUNT) { Want[id - EL_CHECK] = !Want[id - EL_CHECK]; ShInvalidateWindow(w); return; }
    switch (id) {
    case EL_CANCEL: ShCloseWindow(w); return;
    case EL_BACK: Page = PG_WELCOME; break;
    case EL_CUSTOM: Page = PG_OPTIONS; break;
    case EL_OPEN: OpenWhenDone = !OpenWhenDone; break;
    case EL_REPAIR: Page = PG_OPTIONS; break;
    case EL_REMOVE: {
        static PCSTR const b[2] = { "Remove", "Cancel" };
        ShMessageBox(w, OFC_PRODUCT " Setup", "Remove Apex Office from this computer?\n\nThe programs and the Office fonts "
                     "are removed. Documents, notebooks, mail and web sites you made with them are kept.", MB_ICON_QUESTION, b, 2, 1, 1, RemoveAnswer, NULL);
        return;
    }
    case EL_NEXT:
        if (Page == PG_KEY) { if (KeyEdition != OE_ANY) { Edition = KeyEdition; Page = PG_WELCOME; } }
        else if (Page == PG_WELCOME) { for (int i = 0; i < C_COUNT; i++) Want[i] = TRUE; AsAdmin(EL_NEXT); }
        else if (Page == PG_OPTIONS) { if (AnyProgram()) AsAdmin(EL_NEXT); }
        else Finish();
        break;
    }
    ShInvalidateWindow(w);
}

static VOID KeyTyped(CHAR ch)
{
    SIZE_T n = strlen(KeyRaw);
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch == '-' || ch == ' ') return;
    if (n < 25 && ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) { KeyRaw[n] = ch; KeyRaw[n + 1] = 0; }
    else ShDing();
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (Page == PG_KEY) {
        if (k->Code == 0x01) { ShCloseWindow(w); return; }
        if (k->Ch == '\n') { Click(w, EL_NEXT, 0, 0, FALSE); return; }
        if (k->Ch == '\b' || k->Code == 0x0E) { SIZE_T n = strlen(KeyRaw); if (n) KeyRaw[n - 1] = 0; }
        else if (k->Ctrl && (k->Code == 0x2F || k->Ch == 'v' || k->Ch == 'V' || k->Ch == 0x16)) {
            ULONG len;
            PCSTR t = ShGetClipboardText(&len);
            for (ULONG i = 0; t && i < len; i++) if (t[i] != '\r' && t[i] != '\n' && t[i] != '\t') KeyTyped(t[i]);
        } else if (k->Ch) KeyTyped(k->Ch);
        else return;
        KeyChanged();
        ShInvalidateWindow(w);
        return;
    }
    if (k->Alt && k->Code == 0x2E && Page == PG_WELCOME) Click(w, EL_CUSTOM, 0, 0, FALSE);          /* Alt+C: Customize */
    else if (k->Alt && k->Code == 0x30 && Page == PG_OPTIONS) Click(w, EL_BACK, 0, 0, FALSE);       /* Alt+B: Back */
    else if (k->Ch == '\n' && Page != PG_COPY && Page != PG_MAINT) Click(w, EL_NEXT, 0, 0, FALSE);
    else if (k->Code == 0x01 && Page != PG_COPY) ShCloseWindow(w);
}

static VOID Tick(PSHWINDOW w)
{
    Frame++;
    if (Page == PG_COPY) { CopyNext(); ShWantFrames(); }
    else if (Page == PG_KEY && Frame % 15 == 0) ShInvalidateWindow(w);     /* the caret blinks */
}

static BOOLEAN QueryClose(PSHWINDOW w)
{
    UNREFERENCED_PARAMETER(w);
    return Page != PG_COPY;
}

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    /* the programs are in OFFICE next to SETUP.EXE */
    #ifdef __x86_64__
    ShJoinPath(Source, ARRAYSIZE(Source), Args->Folder, L"OFFICE64");   /* Setup-x86-64.exe's programs */
#else
    ShJoinPath(Source, ARRAYSIZE(Source), Args->Folder, L"OFFICE");
#endif
    if (Args->FirstRun) {
        WCHAR ip[260];
        ShJoinPath(ip, ARRAYSIZE(ip), Args->Folder, L"SETUP.AIM");
        BigIcon = ShLoadImageFile(ip);
        ShJoinPath(ip, ARRAYSIZE(ip), Args->Folder, L"SETUP16.AIM");
        PAPXIMAGE small = ShLoadImageFile(ip);
        Win.Title = OFC_PRODUCT " Setup";
        Win.Icon = small ? small : ShIcons.Setup;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 640) / 2, wa.top + (wa.bottom - wa.top - 500) / 2, 640, 500);
        Win.FixedSize = TRUE;
        Win.Paint = Paint;
        Win.HitTest = HitTest;
        Win.Click = Click;
        Win.Key = Key;
        Win.Tick = Tick;
        Win.QueryClose = QueryClose;
        ShRegisterWindow(&Win);
    }
    DiscEdition = OE_ANY;
    Bundled = FALSE;
    ReadEditionFile(Args->Folder, &DiscEdition, &Bundled);
    if (!Win.Open) {
        BOOLEAN installed = Installed();
        KeyRaw[0] = 0;
        KeyChanged();
        Edition = DiscEdition == OE_ANY ? OE_COMPLETE : DiscEdition;
        if (installed) ReadEditionFile(Target, &Edition, NULL);         /* repair or remove what's there */
        Page = installed ? PG_MAINT : Bundled ? PG_WELCOME : PG_KEY;
        for (int i = 0; i < C_COUNT; i++) Want[i] = TRUE;
        OpenWhenDone = TRUE;
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    if (Args->Document && !_wcsnicmp(Args->Document, L"/auto", 5) && (Page == PG_WELCOME || (Page == PG_KEY && Bundled))) {
        Auto = TRUE;
        AutoDesktop = !_wcsicmp(Args->Document, L"/auto-desktop");
        OpenWhenDone = FALSE;
        StartCopy();
    }
    return STATUS_SUCCESS;
}
