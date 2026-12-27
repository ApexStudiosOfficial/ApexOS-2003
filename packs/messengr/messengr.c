/*
 * messengr.c - Apex Messenger (its own floppy): instant messages the way 2003 had them. Sign in, set
 * your status (Online, Busy, Be Right Back, Away, On the Phone, Out to Lunch, Appear Offline) and a
 * personal message, and chat with your contacts in conversation windows: emoticons, nudges, "is typing
 * a message...", and a sound when a message comes in. Contacts sign in and out through the day, and
 * a balloon says so.
 *
 * ApexOS 2003 has no messenger service to connect to, so your contacts live in the program: each has
 * a name, a picture, a way of talking and things they like to talk about, and ApexBot answers
 * questions (the time and date, sums, jokes, facts). "Add a Contact" adds someone new, who talks back
 * in a friendly, general way. Conversations can be saved, and are kept in Apex Messenger History in
 * My Documents if you turn that on. Settings: MESSENGR.INI in your folder.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

enum { ST_ONLINE, ST_BUSY, ST_BRB, ST_AWAY, ST_PHONE, ST_LUNCH, ST_OFFLINE, ST_COUNT };
static PCSTR const StatusName[ST_COUNT] = { "Online", "Busy", "Be Right Back", "Away", "On the Phone", "Out to Lunch", "Appear Offline" };
static const ULONG StatusColor[ST_COUNT] = { RGB(40, 180, 40), RGB(220, 40, 40), RGB(230, 160, 20), RGB(230, 160, 20), RGB(220, 40, 40), RGB(230, 160, 20), RGB(150, 150, 150) };
typedef struct { CHAR Name[40], Email[48], Msg[60]; int Kind, Status; BOOLEAN Online; ULONG Color; int Topic; } CONTACT;
/* kinds: how they talk */
enum { K_FRIEND, K_GAMER, K_MUSIC, K_SPORTY, K_BOT, K_NEW };
#define MAX_CONTACTS 24
static CONTACT Ct[MAX_CONTACTS];
static int NCt;
static CHAR MyName[40] = "", MyEmail[48] = "", MyMsg[60] = "";
static int MyStatus = ST_ONLINE;
static BOOLEAN SignedIn, Signing, KeepHistory = TRUE, PlaySounds = TRUE;
static ULONGLONG SignStart;
static WCHAR Ini[260], ListPath[260], HistDir[260];
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16, Logo;
static PK_FIELD FName, FEmail;
static PK_FIELD *Focus;
static int Sel = -1;

/* ------------------------------------------------------------ conversations */
#define MAX_CONV 4
#define MAX_LINES 120
typedef struct {
    SHWINDOW W;
    int Who;                            /* the contact */
    CHAR Line[MAX_LINES][200];
    UCHAR Kind[MAX_LINES];              /* 0 a message from me, 1 from them, 2 a note */
    int N, Top;
    PK_FIELD In;
    ULONGLONG ReplyAt, TypingFrom, ShakeUntil;
    CHAR Reply[200];
    int Pending;                        /* replies waiting */
    BOOLEAN Used;
    RECT Home;
} CONV;
static CONV Cv[MAX_CONV];

static VOID Lower(PCHAR Out, PCSTR In, ULONG Size) { ULONG i = 0; for (; In[i] && i < Size - 1; i++) Out[i] = (In[i] >= 'A' && In[i] <= 'Z') ? (CHAR)(In[i] + 32) : In[i]; Out[i] = 0; }
static BOOLEAN Has(PCSTR Text, PCSTR Word) { return strstr(Text, Word) != NULL; }
static PCSTR Pick(PCSTR const *List, int N) { return List[PkRand((ULONG)N)]; }
#define PICK(a) Pick(a, ARRAYSIZE(a))

static VOID Log(CONV *c, int Kind, PCSTR Text)
{
    if (c->N == MAX_LINES) { memmove(c->Line, c->Line + 1, sizeof(c->Line[0]) * (MAX_LINES - 1)); memmove(c->Kind, c->Kind + 1, MAX_LINES - 1); c->N--; }
    strncpy(c->Line[c->N], Text, 199); c->Line[c->N][199] = 0;
    c->Kind[c->N] = (UCHAR)Kind;
    c->N++;
    c->Top = 0;
    if (KeepHistory && Kind != 2) {                 /* the history: a text file for each contact */
        WCHAR p[400]; CHAR line[300]; TIME_FIELDS t; PkNow(&t);
        PkMakeFolders(HistDir);
        _snwprintf(p, ARRAYSIZE(p), L"%s\\%S.txt", HistDir, Ct[c->Who].Name);
        _snprintf(line, sizeof(line), "[%u/%u/%u %u:%02u] %s: %s\r\n", t.Month, t.Day, t.Year, t.Hour, t.Minute, Kind == 0 ? MyName : Ct[c->Who].Name, Text);
        ULONG n = 0; PCHAR old = PkReadText(p, &n);
        PCHAR o = ExAllocatePoolWithTag(NonPagedPool, n + 320, 'gMpA');
        if (o) { if (old) memcpy(o, old, n); else n = 0; memcpy(o + n, line, strlen(line)); IoWriteWholeFile(p, o, n + (ULONG)strlen(line)); ExFreePool(o); }
        if (old) ExFreePool(old);
    }
}

/* ------------------------------------------------------------ how contacts talk */
static VOID BotAnswer(PCSTR q, PCHAR Out, ULONG Size)
{
    TIME_FIELDS t; PkNow(&t);
    static PCSTR const months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
    static PCSTR const days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    if (Has(q, "time")) { _snprintf(Out, Size, "It's %u:%02u %s.", t.Hour % 12 ? t.Hour % 12 : 12, t.Minute, t.Hour < 12 ? "AM" : "PM"); return; }
    if (Has(q, "date") || Has(q, "day is it") || Has(q, "today")) { _snprintf(Out, Size, "Today is %s, %s %u, %u.", days[t.Weekday % 7], months[(t.Month + 11) % 12], t.Day, t.Year); return; }
    /* a sum: two numbers and + - * x / */
    for (PCSTR p = q; *p; p++) if (*p >= '0' && *p <= '9') {
        LONG a = 0, b = 0; PCSTR r = p;
        while (*r >= '0' && *r <= '9') a = a * 10 + (*r++ - '0');
        while (*r == ' ') r++;
        CHAR op = *r;
        if (op != '+' && op != '-' && op != '*' && op != 'x' && op != '/') break;
        r++; while (*r == ' ') r++;
        if (!(*r >= '0' && *r <= '9')) break;
        while (*r >= '0' && *r <= '9') b = b * 10 + (*r++ - '0');
        if (op == '/' && !b) { _snprintf(Out, Size, "Nobody can divide by zero, not even me."); return; }
        LONG v = op == '+' ? a + b : op == '-' ? a - b : op == '/' ? a / b : a * b;
        if (op == '/' && a % b) _snprintf(Out, Size, "%ld %c %ld = %ld remainder %ld.", a, op, b, v, a % b);
        else _snprintf(Out, Size, "%ld %c %ld = %ld.", a, op, b, v);
        return;
    }
    static PCSTR const jokes[] = { "Why did the computer go to the doctor? It had a virus! :D", "Why was the keyboard so tired? It had two shifts.",
        "What do you call a computer that sings? A Dell. Wait, no, an Apex! ;)", "Why don't programmers like nature? Too many bugs.",
        "I'd tell you a UDP joke, but you might not get it.", "How does a computer get drunk? It takes screenshots." };
    static PCSTR const facts[] = { "Did you know? Honey never goes bad: jars thousands of years old have been found still good to eat.",
        "Did you know? Octopuses have three hearts.", "Did you know? A day on Venus is longer than its year.",
        "Did you know? The first computer mouse was made of wood.", "Did you know? Bananas are berries, but strawberries aren't.",
        "Did you know? There are more possible games of chess than atoms in the known universe." };
    if (Has(q, "joke") || Has(q, "funny")) { strncpy(Out, PICK(jokes), Size - 1); return; }
    if (Has(q, "fact") || Has(q, "know") || Has(q, "trivia")) { strncpy(Out, PICK(facts), Size - 1); return; }
    if (Has(q, "weather")) { strncpy(Out, "I can't see outside from in here, but I hear it's lovely. Try Apex Thundershock for a forecast.", Size - 1); return; }
    if (Has(q, "who are you") || Has(q, "what are you") || Has(q, "help")) { strncpy(Out, "I'm ApexBot! Ask me the time or the date, a sum like 12 * 7, a joke, or a fact.", Size - 1); return; }
    if (Has(q, "hi") || Has(q, "hello") || Has(q, "hey")) { strncpy(Out, "Hello! I'm ApexBot. Type \"help\" to see what I can do. :)", Size - 1); return; }
    if (Has(q, "thank")) { strncpy(Out, "You're welcome! (Y)", Size - 1); return; }
    if (Has(q, "bye")) { strncpy(Out, "Bye for now! Come back any time.", Size - 1); return; }
    strncpy(Out, "Hmm, I don't know that one. Try asking me the time, the date, a sum, a joke or a fact.", Size - 1);
}
static VOID Answer(int Who, PCSTR Said, PCHAR Out, ULONG Size)
{
    CHAR q[200]; Lower(q, Said, sizeof(q));
    CONTACT *c = &Ct[Who];
    Out[0] = 0;
    if (c->Kind == K_BOT) { BotAnswer(q, Out, Size); return; }
    static PCSTR const hi[] = { "hey!! :D", "hiya :)", "hey what's up?", "oh hi! how are you?", "heyyy" };
    static PCSTR const fine[] = { "i'm good thanks! you?", "pretty good :) just chilling", "not bad, kinda bored lol", "great! had a good day :D" };
    static PCSTR const bye[] = { "ok bye! ttyl :)", "cya later!", "bye bye! :)", "talk to you tomorrow!" };
    static PCSTR const lol[] = { "lol", "haha :D", "lmao", "hehe ;)" };
    static PCSTR const what[] = { "wait what? lol", "huh? :P", "?? lol" };
    static PCSTR const gamer[] = { "have you played the new racing game yet? it's so good", "i got a new high score in pinball last night :D", "wanna play checkers on game zone later?", "i'm stuck on the last level, it's impossible :(" };
    static PCSTR const music[] = { "i've had the same song stuck in my head all day lol", "have you heard the new album? it's amazing", "i'm making a mix cd for the car :)", "going to a concert this weekend!!" };
    static PCSTR const sporty[] = { "did you see the game last night?? :O", "just got back from soccer practice, so tired", "we won our match today!! (Y)", "going for a run later, wanna come?" };
    static PCSTR const friend_[] = { "so what are you up to?", "omg guess what happened at school today", "i'm so bored lol", "did you finish the homework?", "my mom says hi :)" };
    static PCSTR const fresh[] = { "nice to meet you! :)", "cool! tell me more", "haha yeah", "that's interesting", "oh really? :O", "same here" };
    static PCSTR const busy[] = { "sorry, kinda busy right now, talk later?", "brb in a sec" };
    if (c->Status == ST_BUSY || c->Status == ST_PHONE) { if (PkRand(2)) strncpy(Out, PICK(busy), Size - 1); return; }
    if (Has(q, "bye") || Has(q, "gtg") || Has(q, "got to go") || Has(q, "ttyl")) { strncpy(Out, PICK(bye), Size - 1); return; }
    if (Has(q, "how are you") || Has(q, "how r u") || Has(q, "sup") || Has(q, "how's it going")) { strncpy(Out, PICK(fine), Size - 1); return; }
    if (q[0] == 'h' && (Has(q, "hi") || Has(q, "hey") || Has(q, "hello"))) { strncpy(Out, PICK(hi), Size - 1); return; }
    if (Has(q, "lol") || Has(q, "haha") || Has(q, ":d")) { strncpy(Out, PICK(lol), Size - 1); return; }
    if (Has(q, "?") && PkRand(3) == 0) { strncpy(Out, PICK(what), Size - 1); return; }
    if (Has(q, "game") || Has(q, "play")) { strncpy(Out, PICK(gamer), Size - 1); return; }
    if (Has(q, "music") || Has(q, "song") || Has(q, "cd")) { strncpy(Out, PICK(music), Size - 1); return; }
    if (Has(q, "soccer") || Has(q, "football") || Has(q, "sport") || Has(q, "run")) { strncpy(Out, PICK(sporty), Size - 1); return; }
    switch (c->Kind) {
    case K_GAMER: strncpy(Out, PkRand(2) ? PICK(gamer) : PICK(fresh), Size - 1); break;
    case K_MUSIC: strncpy(Out, PkRand(2) ? PICK(music) : PICK(fresh), Size - 1); break;
    case K_SPORTY: strncpy(Out, PkRand(2) ? PICK(sporty) : PICK(fresh), Size - 1); break;
    case K_FRIEND: strncpy(Out, PkRand(2) ? PICK(friend_) : PICK(fresh), Size - 1); break;
    default: strncpy(Out, PICK(fresh), Size - 1); break;
    }
}

/* ------------------------------------------------------------ the contact list */
static VOID DefaultContacts(VOID)
{
    static const struct { PCSTR N, E, M; int K; ULONG C; } d[] = {
        { "Jess", "jess_xo@apexmail.net", "summer can't come soon enough!!", K_FRIEND, RGB(230, 90, 150) },
        { "Marcus", "marcus.rocks@apexmail.net", "new high score!!! (Y)", K_GAMER, RGB(60, 120, 220) },
        { "DJ Tasha", "tasha.beats@apexmail.net", "listening to: my mix cd", K_MUSIC, RGB(150, 80, 200) },
        { "Kev", "kev_striker10@apexmail.net", "GO TEAM", K_SPORTY, RGB(40, 160, 70) },
        { "Grandma Rose", "rose.bakes@apexmail.net", "baking cookies", K_FRIEND, RGB(220, 140, 60) },
        { "ApexBot", "apexbot@apexmail.net", "Ask me anything!", K_BOT, RGB(0, 150, 200) },
    };
    NCt = 0;
    for (int i = 0; i < (int)ARRAYSIZE(d); i++) {
        CONTACT *c = &Ct[NCt++];
        memset(c, 0, sizeof(*c));
        strcpy(c->Name, d[i].N); strcpy(c->Email, d[i].E); strcpy(c->Msg, d[i].M); c->Kind = d[i].K; c->Color = d[i].C;
    }
}
static VOID SaveContacts(VOID)
{
    CHAR o[MAX_CONTACTS * 200]; ULONG n = 0;
    n += (ULONG)_snprintf(o, sizeof(o), "; Apex Messenger contacts: name|e-mail|personal message|kind|colour\r\n");
    for (int i = 0; i < NCt; i++) n += (ULONG)_snprintf(o + n, sizeof(o) - n, "%s|%s|%s|%d|%u\r\n", Ct[i].Name, Ct[i].Email, Ct[i].Msg, Ct[i].Kind, Ct[i].Color);
    IoWriteWholeFile(ListPath, o, n);
}
static VOID LoadContacts(VOID)
{
    PCHAR t = PkReadText(ListPath, NULL);
    if (!t) { DefaultContacts(); SaveContacts(); return; }
    NCt = 0;
    for (PCHAR l = t; *l && NCt < MAX_CONTACTS; ) {
        PCHAR e = l; while (*e && *e != '\n') e++;
        BOOLEAN end = !*e; *e = 0;
        PCHAR r = strchr(l, '\r'); if (r) *r = 0;
        if (*l && *l != ';') {
            PCHAR f[5] = { 0 }; int nf = 0; PCHAR p = l;
            while (p && nf < 5) { f[nf++] = p; PCHAR b = strchr(p, '|'); if (b) { *b = 0; p = b + 1; } else p = NULL; }
            if (nf == 5) {
                CONTACT *c = &Ct[NCt++]; memset(c, 0, sizeof(*c));
                strncpy(c->Name, f[0], 39); strncpy(c->Email, f[1], 47); strncpy(c->Msg, f[2], 59);
                c->Kind = f[3][0] - '0'; c->Color = 0; for (PCSTR q = f[4]; *q >= '0' && *q <= '9'; q++) c->Color = c->Color * 10 + (ULONG)(*q - '0');
            }
        }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
}
static VOID SignInContacts(VOID)
{
    for (int i = 0; i < NCt; i++) {
        Ct[i].Online = Ct[i].Kind == K_BOT || PkRand(3) != 0;
        Ct[i].Status = Ct[i].Kind == K_BOT ? ST_ONLINE : PkRand(4) == 0 ? (int)(1 + PkRand(5)) : ST_ONLINE;
    }
}

/* the little pictures */
static VOID Buddy(PSURFACE s, LONG x, LONG y, LONG sz, ULONG Color)     /* the two-person mark, in a status colour */
{
    LONG r = sz / 5;
    GdiRoundRect(s, MakeRect(x + sz / 2 - r, y, r * 2, r * 2), r, Color | 0xFF000000, Color | 0xFF000000);
    GdiRoundRect(s, MakeRect(x + sz / 2 - r * 3 / 2, y + r * 2, r * 3, sz - r * 2 - 1), r, Color | 0xFF000000, RGB(GetR(Color) * 2 / 3, GetG(Color) * 2 / 3, GetB(Color) * 2 / 3));
}
static VOID Picture(PSURFACE s, RECT r, ULONG Color, PCSTR Name)        /* a display picture: a coloured tile with an initial */
{
    GdiRoundRect(s, r, 6, RGB(MIN(255, GetR(Color) + 60), MIN(255, GetG(Color) + 60), MIN(255, GetB(Color) + 60)), Color | 0xFF000000);
    GdiRoundFrame(s, r, 6, RGB(120, 140, 170));
    CHAR one[2] = { Name[0] ? (Name[0] >= 'a' && Name[0] <= 'z' ? (CHAR)(Name[0] - 32) : Name[0]) : '?', 0 };
    PkCentered(s, Apxw.FontDisplay, r, one, PK_WHITE);
}
/* an emoticon at x,y (16 px) */
static VOID Smiley(PSURFACE s, LONG x, LONG y, CHAR k)
{
    if (k == 'Y') { GdiRoundRect(s, MakeRect(x + 3, y + 6, 8, 9), 2, RGB(250, 210, 120), RGB(220, 160, 80)); GdiRoundRect(s, MakeRect(x + 5, y + 1, 4, 7), 2, RGB(250, 210, 120), RGB(220, 160, 80)); return; }
    if (k == 'H') { GdiRoundRect(s, MakeRect(x + 1, y + 2, 7, 7), 3, RGB(240, 40, 60), RGB(200, 0, 30)); GdiRoundRect(s, MakeRect(x + 7, y + 2, 7, 7), 3, RGB(240, 40, 60), RGB(200, 0, 30));
                 for (int i = 0; i < 6; i++) GdiFillRect(s, MakeRect(x + 2 + i, y + 6 + i, 12 - 2 * i, 1), RGB(220, 20, 50));
                 return; }
    GdiRoundRect(s, MakeRect(x, y, 15, 15), 7, RGB(255, 236, 80), RGB(240, 180, 0));
    GdiRoundFrame(s, MakeRect(x, y, 15, 15), 7, RGB(180, 120, 0));
    GdiFillRect(s, MakeRect(x + 4, y + 4, 2, 3), PK_BLACK);
    if (k == ';') GdiFillRect(s, MakeRect(x + 9, y + 5, 3, 1), PK_BLACK); else GdiFillRect(s, MakeRect(x + 9, y + 4, 2, 3), PK_BLACK);
    switch (k) {
    case ')': case ';': for (int i = 0; i < 7; i++) GdiFillRect(s, MakeRect(x + 4 + i, y + 10 + (i == 0 || i == 6 ? -1 : 0), 1, 1), PK_BLACK); break;
    case '(': for (int i = 0; i < 7; i++) GdiFillRect(s, MakeRect(x + 4 + i, y + 11 - (i == 0 || i == 6 ? 0 : 1), 1, 1), PK_BLACK); break;
    case 'D': GdiFillRect(s, MakeRect(x + 4, y + 9, 7, 3), PK_BLACK); GdiFillRect(s, MakeRect(x + 5, y + 10, 5, 1), RGB(220, 40, 40)); break;
    case 'P': GdiFillRect(s, MakeRect(x + 4, y + 10, 7, 1), PK_BLACK); GdiFillRect(s, MakeRect(x + 7, y + 11, 3, 3), RGB(230, 70, 90)); break;
    case 'O': GdiRoundRect(s, MakeRect(x + 6, y + 9, 4, 4), 2, PK_BLACK, PK_BLACK); break;
    }
}
/* text with emoticons: draws as it goes, wrapping; returns the y below */
static LONG Rich(PSURFACE s, LONG x, LONG y, LONG Width, PCSTR Text, ULONG Color, BOOLEAN Draw)
{
    LONG cx = x;
    CHAR word[64];
    for (PCSTR p = Text; *p; ) {
        if (*p == ' ') { cx += 4; p++; continue; }
        CHAR em = 0; int el = 0;
        if (p[0] == ':' || p[0] == ';') { CHAR n = p[1] == '-' ? p[2] : p[1]; int adv = p[1] == '-' ? 3 : 2;
            if (n == ')' ) em = p[0] == ';' ? ';' : ')'; else if (n == '(') em = '('; else if (n == 'D' || n == 'd') em = 'D'; else if (n == 'P' || n == 'p') em = 'P'; else if (n == 'O' || n == 'o') em = 'O';
            if (em) el = adv; }
        if (!em && p[0] == '(' && (p[1] == 'Y' || p[1] == 'y') && p[2] == ')') { em = 'Y'; el = 3; }
        if (!em && p[0] == '<' && p[1] == '3') { em = 'H'; el = 2; }
        if (em) { if (cx + 16 > x + Width) { cx = x; y += 18; } if (Draw) Smiley(s, cx, y + 1, em); cx += 17; p += el; continue; }
        int n = 0; while (p[n] && p[n] != ' ' && n < 62) { if ((p[n] == ':' || p[n] == ';') && n) break; word[n] = p[n]; n++; }
        if (!n) { word[0] = *p; n = 1; }
        word[n] = 0;
        LONG w = FontMeasure(Apxw.FontUi, word);
        if (cx + w > x + Width && cx > x) { cx = x; y += 18; }
        if (Draw) FontDraw(s, Apxw.FontUi, cx, y + 13, word, Color);
        cx += w; p += n;
    }
    return y + 18;
}

/* ------------------------------------------------------------ a conversation window */
enum { CE_SEND = 20, CE_NUDGE, CE_IN, CE_SAVE, CE_EMO };
static CONV *ConvOf(PSHWINDOW w) { for (int i = 0; i < MAX_CONV; i++) if (&Cv[i].W == w) return &Cv[i]; return NULL; }
static RECT InR(RECT c) { return MakeRect(c.left + 10, c.bottom - 74, c.right - c.left - 110, 50); }
static RECT LogR(RECT c) { return MakeRect(c.left + 10, c.top + 44, c.right - c.left - 110, c.bottom - c.top - 156); }
static VOID CPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    CONV *v = ConvOf(w);
    if (!v) return;
    CONTACT *ct = &Ct[v->Who];
    GdiGradientRect(s, c, RGB(222, 234, 252), RGB(196, 214, 244));
    CHAR h[120]; _snprintf(h, sizeof(h), "To: %s <%s>", ct->Name, ct->Email);
    FontDrawFit(s, Apxw.FontUiBold, c.left + 12, c.top + 18, h, RGB(20, 40, 100), c.right - c.left - 130);
    if (ct->Msg[0]) FontDrawFit(s, Apxw.FontUi, c.left + 12, c.top + 34, ct->Msg, RGB(90, 100, 130), c.right - c.left - 130);
    RECT l = LogR(c), keep = s->Clip, cl;
    GdiRoundRect(s, l, 4, PK_WHITE, PK_WHITE);
    GdiRoundFrame(s, l, 4, RGB(130, 160, 210));
    RECT in = InflateRectR(l, -6);
    IntersectRect(&cl, &in, &keep);
    GdiSetClip(s, &cl);
    /* lay out from the bottom: measure, then draw */
    LONG y = in.bottom;
    for (int i = v->N - 1 - v->Top; i >= 0 && y > in.top; i--) {
        CHAR who[60];
        if (v->Kind[i] == 2) { LONG hh = Rich(s, 0, 0, in.right - in.left, v->Line[i], 0, FALSE); y -= hh; Rich(s, in.left, y, in.right - in.left, v->Line[i], RGB(120, 120, 120), TRUE); continue; }
        _snprintf(who, sizeof(who), "%s says:", v->Kind[i] == 0 ? MyName : ct->Name);
        LONG hh = Rich(s, 0, 0, in.right - in.left - 12, v->Line[i], 0, FALSE);
        y -= hh + 18 + 4;
        FontDraw(s, Apxw.FontUi, in.left, y + 13, who, RGB(110, 110, 110));
        Rich(s, in.left + 12, y + 18, in.right - in.left - 12, v->Line[i], v->Kind[i] == 0 ? PK_BLACK : RGB(10, 40, 150), TRUE);
    }
    GdiSetClip(s, &keep);
    /* the typing line */
    if (v->Pending && KeQueryTickCount() >= v->TypingFrom) { CHAR t[80]; _snprintf(t, sizeof(t), "%s is typing a message...", ct->Name); FontDraw(s, Apxw.FontUi, l.left, l.bottom + 16, t, RGB(80, 90, 120)); }
    else if (!ct->Online) FontDraw(s, Apxw.FontUi, l.left, l.bottom + 16, "This contact is offline: your messages will be read when they sign in.", RGB(150, 60, 60));
    v->In.R = InR(c);
    GdiRoundRect(s, InflateRectR(v->In.R, 2), 4, PK_WHITE, PK_WHITE);
    PkField(s, &v->In, ShIsActive(w));
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 74, 80, 50), CE_SEND, "Send", TRUE, v->In.E.Len > 0);
    PkButton(w, s, MakeRect(c.left + 10, c.bottom - 22, 60, 20), CE_NUDGE, "Nudge", FALSE, ct->Online);
    PkButton(w, s, MakeRect(c.left + 76, c.bottom - 22, 124, 20), CE_SAVE, "Save Conversation", FALSE, v->N > 0);
    static const CHAR emo[] = ")D;P(OYH";
    for (int i = 0; i < 8; i++) { RECT e = MakeRect(c.left + 208 + i * 20, c.bottom - 22, 19, 20); if (w->Hot == CE_EMO + i) GdiFillRect(s, e, RGB(255, 240, 190)); Smiley(s, e.left + 2, e.top + 2, emo[i]); }
    Picture(s, MakeRect(c.right - 92, c.top + 44, 80, 80), ct->Color, ct->Name);
    Picture(s, MakeRect(c.right - 92, c.bottom - 168, 80, 80), RGB(90, 120, 200), MyName);
}
static int CHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r = MakeRect(c.right - 92, c.bottom - 74, 80, 50); if (PtInRect(&r, x, y)) return CE_SEND;
    r = MakeRect(c.left + 10, c.bottom - 22, 60, 20); if (PtInRect(&r, x, y)) return CE_NUDGE;
    r = MakeRect(c.left + 76, c.bottom - 22, 124, 20); if (PtInRect(&r, x, y)) return CE_SAVE;
    for (int i = 0; i < 8; i++) { r = MakeRect(c.left + 208 + i * 20, c.bottom - 22, 19, 20); if (PtInRect(&r, x, y)) return CE_EMO + i; }
    r = InR(c); if (PtInRect(&r, x, y)) return CE_IN;
    return 0;
}
static VOID Shake(CONV *v) { v->Home = v->W.Rect; v->ShakeUntil = KeQueryTickCount() + 600; }
static VOID Send(CONV *v)
{
    if (!v->In.E.Len) return;
    CHAR t[200]; strncpy(t, v->In.E.Text, 199); t[199] = 0;
    Log(v, 0, t);
    ShEditSet(&v->In.E, "", FALSE);
    CONTACT *ct = &Ct[v->Who];
    if (!ct->Online) return;
    if (ct->Status != ST_ONLINE && ct->Status != ST_BUSY && ct->Status != ST_PHONE && PkRand(2)) return;   /* away: maybe not */
    Answer(v->Who, t, v->Reply, sizeof(v->Reply));
    if (!v->Reply[0]) return;
    ULONGLONG now = KeQueryTickCount();
    v->TypingFrom = now + 700 + PkRand(900);
    v->ReplyAt = v->TypingFrom + 400 + (ULONG)strlen(v->Reply) * 55;
    v->Pending = 1;
}
static VOID Saved(PVOID Ctx, PCWSTR Path)
{
    CONV *v = Ctx;
    if (!Path) return;
    CHAR o[MAX_LINES * 260]; ULONG n = 0;
    for (int i = 0; i < v->N; i++) n += (ULONG)_snprintf(o + n, sizeof(o) - n, v->Kind[i] == 2 ? "%s%s\r\n" : "%s says:\r\n  %s\r\n", v->Kind[i] == 2 ? "" : v->Kind[i] == 0 ? MyName : Ct[v->Who].Name, v->Line[i]);
    if (!NT_SUCCESS(IoWriteWholeFile(Path, o, n))) PkError(&v->W, "Save Conversation", "The conversation couldn't be saved there.");
}
static VOID CClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    CONV *v = ConvOf(w);
    if (!v) return;
    static const PCSTR emo[] = { ":)", ":D", ";)", ":P", ":(", ":O", "(Y)", "<3" };
    if (id == CE_SEND) Send(v);
    if (id == CE_IN) PkFieldClick(&v->In, x);
    if (id >= CE_EMO && id < CE_EMO + 8) { CHAR t[220]; _snprintf(t, sizeof(t), "%s%s%s", v->In.E.Text, v->In.E.Len ? " " : "", emo[id - CE_EMO]); ShEditSet(&v->In.E, t, FALSE); }
    if (id == CE_NUDGE) {
        CHAR t[100]; _snprintf(t, sizeof(t), "You have just sent a nudge.");
        Log(v, 2, t); Shake(v); if (PlaySounds) ShPlaySound(SND_EXCLAIM);
        if (Ct[v->Who].Kind != K_BOT) { strcpy(v->Reply, PkRand(2) ? "hey!! stop nudging me lol" : "ok ok i'm here :P"); v->TypingFrom = KeQueryTickCount() + 900; v->ReplyAt = v->TypingFrom + 1500; v->Pending = 1; }
    }
    if (id == CE_SAVE) { WCHAR d[260], n[80]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE); _snwprintf(n, ARRAYSIZE(n), L"Conversation with %S.txt", Ct[v->Who].Name); ShFileDialogEx(w, TRUE, "Save Conversation", d, n, L".txt", NULL, Saved, v); }
    ShInvalidateWindow(w);
}
static VOID CKey(PSHWINDOW w, PKEY_EVENT k)
{
    CONV *v = ConvOf(w);
    if (!v || k->Up) return;
    if (k->Ch == '\n' && !k->Shift) { Send(v); ShInvalidateWindow(w); return; }
    if (k->Code == 0x01) { ShRequestClose(w); return; }
    if (PkFieldKey(&v->In, k)) ShInvalidateWindow(w);
}
static VOID CWheel(PSHWINDOW w, LONG d) { CONV *v = ConvOf(w); if (!v) return; v->Top = CLAMP(v->Top + d, 0, MAX(0, v->N - 1)); ShInvalidateWindow(w); }
static VOID CTick(PSHWINDOW w)
{
    CONV *v = ConvOf(w);
    if (!v) return;
    ULONGLONG now = KeQueryTickCount();
    if (v->ShakeUntil) {
        if (now >= v->ShakeUntil) { v->W.Rect = v->Home; v->ShakeUntil = 0; ShInvalidate(MakeRect(0, 0, 4000, 4000)); }
        else { LONG dx = (LONG)(now / 30 % 4) * 4 - 6, dy = (LONG)(now / 40 % 3) * 4 - 4; ShInvalidateWindow(w); v->W.Rect = MakeRect(v->Home.left + dx, v->Home.top + dy, v->Home.right - v->Home.left, v->Home.bottom - v->Home.top); ShInvalidateWindow(w); }
    }
    if (v->Pending && now >= v->ReplyAt) {
        v->Pending = 0;
        Log(v, 1, v->Reply);
        if (PlaySounds) ShPlaySound(SND_NOTIFY);
        if (!ShIsActive(w)) { CHAR t[120]; _snprintf(t, sizeof(t), "%s says:", Ct[v->Who].Name); ShNotify(t, v->Reply); }
        ShInvalidateWindow(w);
    }
    static ULONG b; if ((ULONG)now / 500 != b) { b = (ULONG)now / 500; ShInvalidateWindow(w); }
}
static BOOLEAN CClose(PSHWINDOW w) { CONV *v = ConvOf(w); if (v) v->Used = FALSE; return TRUE; }
static CONV *OpenConv(int Who, BOOLEAN Front)
{
    for (int i = 0; i < MAX_CONV; i++) if (Cv[i].Used && Cv[i].Who == Who) { if (Front) { ShOpenWindow(&Cv[i].W); ShBringToFront(&Cv[i].W); } return &Cv[i]; }
    int k = -1;
    for (int i = 0; i < MAX_CONV; i++) if (!Cv[i].Used) { k = i; break; }
    if (k < 0) { PkInfo(&Win, "Apex Messenger", "Close a conversation first: Apex Messenger can have four open at once."); return NULL; }
    CONV *v = &Cv[k];
    static BOOLEAN reg[MAX_CONV];
    PSHWINDOW keepW = &v->W;
    memset(v, 0, sizeof(*v));
    v->Used = TRUE; v->Who = Who;
    static CHAR titles[MAX_CONV][80];
    _snprintf(titles[k], 80, "%s - Conversation", Ct[Who].Name);
    keepW->Title = titles[k]; keepW->Icon = Icon16;
    keepW->Paint = CPaint; keepW->HitTest = CHit; keepW->Click = CClick; keepW->Key = CKey; keepW->Wheel = CWheel; keepW->Tick = CTick; keepW->QueryClose = CClose;
    keepW->MinW = 460; keepW->MinH = 380;
    RECT wa = ShWorkArea();
    keepW->Rect = MakeRect(wa.left + 160 + k * 30, wa.top + 40 + k * 30, 520, 440);
    if (!reg[k]) { ShRegisterWindow(keepW); reg[k] = TRUE; }
    ShOpenWindow(keepW);
    if (Front) ShBringToFront(keepW);
    return v;
}

/* ------------------------------------------------------------ the main window */
static PCSTR const Menus[] = { "File", "Contacts", "Actions", "Tools", "Help" };
enum { M_SIGNOUT = 1, M_CLOSE, M_EXIT, M_ADD, M_DELETE, M_SEND, M_SENDNUDGE, M_STATUS0 = 20, M_HISTORY = 40, M_SOUNDS, M_MSG, M_NAME, M_OPENHIST, M_HELP, M_ABOUT };
enum { EL_SIGNIN = 20, EL_NAME, EL_EMAIL, EL_STATUS, EL_LIST, EL_ADD, EL_MSGBOX };
#define ROWH 22
static RECT ListR(RECT c) { return MakeRect(c.left + 6, c.top + PK_MENU_H + 84, c.right - c.left - 12, c.bottom - c.top - PK_MENU_H - 84 - 40); }
static int Rows(int *Map)               /* the list's rows: headings (-1 online, -2 offline) and contacts */
{
    int n = 0;
    Map[n++] = -1;
    for (int i = 0; i < NCt; i++) if (Ct[i].Online) Map[n++] = i;
    Map[n++] = -2;
    for (int i = 0; i < NCt; i++) if (!Ct[i].Online) Map[n++] = i;
    return n;
}
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiGradientRect(s, c, RGB(236, 242, 252), RGB(206, 222, 248));
    PkPaintMenu(w, s, c, Menus, 5);
    if (!SignedIn) {
        LONG cx = (c.left + c.right) / 2;
        if (Logo) GdiDrawImageScaled(s, Logo, MakeRect(cx - 48, c.top + PK_MENU_H + 30, 96, 96), 255);
        FontDraw(s, Apxw.FontDisplay, cx - FontMeasure(Apxw.FontDisplay, "Apex Messenger") / 2, c.top + PK_MENU_H + 154, "Apex Messenger", RGB(20, 50, 130));
        if (Signing) {
            ULONG t = (ULONG)(KeQueryTickCount() - SignStart);
            for (int i = 0; i < 2; i++) Buddy(s, cx - 34 + i * 40 + (LONG)(GdiSin((LONG)((t / 3 + i * 512) & 1023)) * 10 / 4096), c.top + PK_MENU_H + 200, 28, i ? RGB(40, 160, 220) : RGB(40, 180, 40));
            FontDraw(s, Apxw.FontUi, cx - FontMeasure(Apxw.FontUi, "Signing in...") / 2, c.top + PK_MENU_H + 260, "Signing in...", RGB(40, 60, 120));
        } else {
            LONG x = c.left + 30, y = c.top + PK_MENU_H + 180;
            PkLabel(s, x, y, "Your name (what your contacts see):");
            FName.R = MakeRect(x, y + 18, c.right - c.left - 60, 22); PkField(s, &FName, Focus == &FName);
            PkLabel(s, x, y + 50, "E-mail address:");
            FEmail.R = MakeRect(x, y + 68, c.right - c.left - 60, 22); PkField(s, &FEmail, Focus == &FEmail);
            PkLabel(s, x, y + 100, "Status:");
            Cl99Combo(s, MakeRect(x + 60, y + 96, 150, 22), StatusName[MyStatus], TRUE);
            PkButton(w, s, MakeRect(cx - 50, y + 140, 100, 28), EL_SIGNIN, "Sign In", TRUE, TRUE);
            PkWrap(s, Apxw.FontSmall, x, y + 190, c.right - c.left - 60, "Apex Messenger works without the Internet: your contacts are in the program, ready to chat.", RGB(80, 90, 120));
        }
        return;
    }
    /* signed in: you, then the list */
    RECT me = MakeRect(c.left + 6, c.top + PK_MENU_H + 6, c.right - c.left - 12, 72);
    GdiRoundRect(s, me, 6, PK_WHITE, RGB(230, 238, 252));
    GdiRoundFrame(s, me, 6, RGB(150, 175, 220));
    Picture(s, MakeRect(me.left + 6, me.top + 6, 60, 60), RGB(90, 120, 200), MyName);
    FontDrawFit(s, Apxw.FontUiBold, me.left + 76, me.top + 20, MyName, RGB(20, 40, 100), me.right - me.left - 90);
    CHAR st[60]; _snprintf(st, sizeof(st), "(%s)  v", StatusName[MyStatus]);
    FontDraw(s, Apxw.FontUi, me.left + 76, me.top + 38, st, w->Hot == EL_STATUS ? RGB(0, 80, 200) : RGB(60, 70, 100));
    FontDrawFit(s, Apxw.FontUi, me.left + 76, me.top + 58, MyMsg[0] ? MyMsg : "<Type a personal message>", MyMsg[0] ? RGB(60, 70, 100) : RGB(150, 150, 160), me.right - me.left - 90);
    RECT l = ListR(c), keep = s->Clip, cl;
    GdiRoundRect(s, l, 4, PK_WHITE, PK_WHITE);
    GdiRoundFrame(s, l, 4, RGB(150, 175, 220));
    RECT in = InflateRectR(l, -3);
    IntersectRect(&cl, &in, &keep);
    GdiSetClip(s, &cl);
    int map[MAX_CONTACTS + 2], n = Rows(map), on = 0;
    for (int i = 0; i < NCt; i++) on += Ct[i].Online;
    for (int r = 0; r < n; r++) {
        LONG y = in.top + 4 + r * ROWH;
        if (map[r] < 0) {
            CHAR hd[40]; _snprintf(hd, sizeof(hd), map[r] == -1 ? "Online (%d)" : "Not Online (%d)", map[r] == -1 ? on : NCt - on);
            FontDraw(s, Apxw.FontUiBold, in.left + 8, y + 15, hd, RGB(40, 70, 140));
            continue;
        }
        CONTACT *ct = &Ct[map[r]];
        if (map[r] == Sel) GdiRoundRect(s, MakeRect(in.left + 4, y, in.right - in.left - 8, ROWH), 3, RGB(200, 220, 250), RGB(180, 205, 245));
        Buddy(s, in.left + 18, y + 3, 16, ct->Online ? StatusColor[ct->Status] : RGB(170, 170, 170));
        CHAR t[140];
        if (ct->Online && ct->Status != ST_ONLINE) _snprintf(t, sizeof(t), "%s (%s)", ct->Name, StatusName[ct->Status]);
        else _snprintf(t, sizeof(t), "%s", ct->Name);
        FontDraw(s, Apxw.FontUi, in.left + 40, y + 15, t, ct->Online ? PK_BLACK : RGB(130, 130, 130));
        LONG tw = FontMeasure(Apxw.FontUi, t);
        if (ct->Online && ct->Msg[0]) { CHAR m[70]; _snprintf(m, sizeof(m), " - %s", ct->Msg); FontDrawFit(s, Apxw.FontUi, in.left + 40 + tw, y + 15, m, RGB(120, 130, 150), in.right - in.left - 50 - tw); }
    }
    GdiSetClip(s, &keep);
    PkButton(w, s, MakeRect(c.left + 6, c.bottom - 32, 120, 24), EL_ADD, "Add a Contact", FALSE, NCt < MAX_CONTACTS);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    int m = PkHitMenu(c, Menus, 5, x, y);
    if (m) return m;
    RECT r;
    if (!SignedIn) {
        if (Signing) return 0;
        LONG cx = (c.left + c.right) / 2, x0 = c.left + 30, y0 = c.top + PK_MENU_H + 180;
        if (PtInRect(&FName.R, x, y)) return EL_NAME;
        if (PtInRect(&FEmail.R, x, y)) return EL_EMAIL;
        r = MakeRect(x0 + 60, y0 + 96, 150, 22); if (PtInRect(&r, x, y)) return EL_STATUS;
        r = MakeRect(cx - 50, y0 + 140, 100, 28); if (PtInRect(&r, x, y)) return EL_SIGNIN;
        return 0;
    }
    RECT me = MakeRect(c.left + 82, c.top + PK_MENU_H + 28, 200, 18); if (PtInRect(&me, x, y)) return EL_STATUS;
    me = MakeRect(c.left + 82, c.top + PK_MENU_H + 48, c.right - c.left - 100, 18); if (PtInRect(&me, x, y)) return EL_MSGBOX;
    r = ListR(c); if (PtInRect(&r, x, y)) return EL_LIST;
    r = MakeRect(c.left + 6, c.bottom - 32, 120, 24); if (PtInRect(&r, x, y)) return EL_ADD;
    return 0;
}
static VOID SignIn(VOID)
{
    if (!FName.E.Text[0]) { PkInfo(&Win, "Apex Messenger", "Type your name: it's what your contacts will see."); return; }
    strncpy(MyName, FName.E.Text, 39); strncpy(MyEmail, FEmail.E.Text, 47);
    PkIniSet(Ini, "Name", MyName); PkIniSet(Ini, "Email", MyEmail); PkIniSetInt(Ini, "Status", MyStatus);
    Signing = TRUE; SignStart = KeQueryTickCount();
}
static VOID SignOut(VOID)
{
    for (int i = 0; i < MAX_CONV; i++) if (Cv[i].Used) { ShCloseWindow(&Cv[i].W); Cv[i].Used = FALSE; }
    SignedIn = FALSE; Signing = FALSE;
    ShEditSet(&FName.E, MyName, FALSE); ShEditSet(&FEmail.E, MyEmail, FALSE);
}
static VOID Added(PVOID Ctx, PCSTR Text, BOOLEAN Ck)
{
    UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Ck);
    if (!Text || !Text[0] || NCt >= MAX_CONTACTS) return;
    CONTACT *c = &Ct[NCt++]; memset(c, 0, sizeof(*c));
    PCSTR at = strchr(Text, '@');
    if (at) { strncpy(c->Email, Text, 47); ULONG n = (ULONG)MIN((SIZE_T)(at - Text), (SIZE_T)39); memcpy(c->Name, Text, n); c->Name[n] = 0; }
    else { strncpy(c->Name, Text, 39); _snprintf(c->Email, 48, "%s@apexmail.net", Text); for (PCHAR p = c->Email; *p; p++) if (*p == ' ') *p = '.'; }
    if (c->Name[0] >= 'a' && c->Name[0] <= 'z') c->Name[0] -= 32;
    c->Kind = K_NEW; c->Color = RGB(60 + PkRand(160), 60 + PkRand(160), 60 + PkRand(160));
    c->Online = TRUE; c->Status = ST_ONLINE;
    SaveContacts();
    CHAR m[120]; _snprintf(m, sizeof(m), "%s was added to your contact list.", c->Name);
    PkInfo(&Win, "Add a Contact", m);
    ShInvalidateWindow(&Win);
}
static VOID MsgSet(PVOID Ctx, PCSTR Text, BOOLEAN Ck) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Ck); if (!Text) return; strncpy(MyMsg, Text, 59); PkIniSet(Ini, "Message", MyMsg); ShInvalidateWindow(&Win); }
static VOID NameSet(PVOID Ctx, PCSTR Text, BOOLEAN Ck) { UNREFERENCED_PARAMETER(Ctx); UNREFERENCED_PARAMETER(Ck); if (!Text || !Text[0]) return; strncpy(MyName, Text, 39); PkIniSet(Ini, "Name", MyName); ShInvalidateWindow(&Win); }
static VOID DeleteAnswer(PVOID Ctx, int B)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (B != 0 || Sel < 0) return;
    for (int i = 0; i < MAX_CONV; i++) if (Cv[i].Used && Cv[i].Who == Sel) { ShCloseWindow(&Cv[i].W); Cv[i].Used = FALSE; }
    for (int i = 0; i < MAX_CONV; i++) if (Cv[i].Used && Cv[i].Who > Sel) Cv[i].Who--;
    memmove(&Ct[Sel], &Ct[Sel + 1], (NCt - Sel - 1) * sizeof(CONTACT)); NCt--; Sel = -1;
    SaveContacts(); ShInvalidateWindow(&Win);
}
static VOID StatusMenu(PSHWINDOW w, LONG x, LONG y)
{
    static SH_MENU_ITEM m[ST_COUNT];
    for (int i = 0; i < ST_COUNT; i++) m[i] = (SH_MENU_ITEM){ StatusName[i], M_STATUS0 + i, FALSE, MyStatus == i, .Radio = TRUE };
    ShShowPopupMenu(w, m, ST_COUNT, x, y);
}
static VOID Command(PSHWINDOW w, int Cmd)
{
    static PCSTR const yn[] = { "Yes", "No" };
    if (Cmd >= M_STATUS0 && Cmd < M_STATUS0 + ST_COUNT) { MyStatus = Cmd - M_STATUS0; PkIniSetInt(Ini, "Status", MyStatus); ShInvalidateWindow(w); return; }
    switch (Cmd) {
    case M_SIGNOUT: SignOut(); break;
    case M_CLOSE: ShCloseWindow(w); return;
    case M_EXIT: SignOut(); ShCloseWindow(w); return;
    case M_ADD: ShInputBox(w, "Add a Contact", "Type the contact's e-mail address (or name):", "", "OK", NULL, FALSE, Added, NULL); break;
    case M_DELETE: if (Sel >= 0) { static CHAR m[120]; _snprintf(m, sizeof(m), "Delete %s from your contact list?", Ct[Sel].Name); ShMessageBox(w, "Apex Messenger", m, MB_ICON_QUESTION, yn, 2, 0, 1, DeleteAnswer, NULL); } break;
    case M_SEND: if (Sel >= 0) OpenConv(Sel, TRUE); break;
    case M_SENDNUDGE: if (Sel >= 0) { CONV *v = OpenConv(Sel, TRUE); if (v) CClick(&v->W, CE_NUDGE, 0, 0, FALSE); } break;
    case M_HISTORY: KeepHistory = !KeepHistory; PkIniSetInt(Ini, "History", KeepHistory); break;
    case M_SOUNDS: PlaySounds = !PlaySounds; PkIniSetInt(Ini, "Sounds", PlaySounds); break;
    case M_MSG: ShInputBox(w, "Personal Message", "Your personal message (your contacts see it beside your name):", MyMsg, "OK", NULL, FALSE, MsgSet, NULL); break;
    case M_NAME: ShInputBox(w, "Change Display Name", "Your name:", MyName, "OK", NULL, FALSE, NameSet, NULL); break;
    case M_OPENHIST: PkMakeFolders(HistDir); ShOpenPath(w, HistDir); break;
    case M_HELP: PkInfo(w, "Apex Messenger Help",
        "Double-click a contact to start a conversation. Type, then press Enter or click Send.\n\nEmoticons: type :) :D ;) :P :( :O (Y) or <3, or click one under the message box. "
        "Nudge shakes the conversation window to get your contact's attention.\n\nClick your status (under your name) to change it, and your personal message to write one.\n\n"
        "ApexBot answers questions: the time, the date, sums like 12 * 7, jokes and facts.\n\nTools, Keep Conversation History saves each conversation in Apex Messenger History in My Documents."); break;
    case M_ABOUT: PkAbout(w, "Apex Messenger", "4.0", "Instant messages, with the contacts that live in the program."); break;
    }
    ShInvalidateWindow(w);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    RECT c = ShClientRect(w);
    if (id >= PK_MENU && id < PK_MENU + 5) {
        SH_MENU_ITEM m[12]; ULONG n = 0;
        static SH_MENU_ITEM stm[ST_COUNT];
        for (int i = 0; i < ST_COUNT; i++) stm[i] = (SH_MENU_ITEM){ StatusName[i], M_STATUS0 + i, FALSE, MyStatus == i, .Radio = TRUE };
        switch (id - PK_MENU) {
        case 0: m[n++] = (SH_MENU_ITEM){ "Sign Out", M_SIGNOUT, !SignedIn }; m[n++] = (SH_MENU_ITEM){ "My Status", 0, !SignedIn, FALSE, stm, ST_COUNT };
                m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "Open Conversation History", M_OPENHIST }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Close", M_CLOSE }; m[n++] = (SH_MENU_ITEM){ "Exit", M_EXIT }; break;
        case 1: m[n++] = (SH_MENU_ITEM){ "Add a Contact...", M_ADD, !SignedIn || NCt >= MAX_CONTACTS }; m[n++] = (SH_MENU_ITEM){ "Delete Contact", M_DELETE, !SignedIn || Sel < 0 }; break;
        case 2: m[n++] = (SH_MENU_ITEM){ "Send an Instant Message", M_SEND, !SignedIn || Sel < 0 }; m[n++] = (SH_MENU_ITEM){ "Send a Nudge", M_SENDNUDGE, !SignedIn || Sel < 0 }; break;
        case 3: m[n++] = (SH_MENU_ITEM){ "Change Display Name...", M_NAME, !SignedIn }; m[n++] = (SH_MENU_ITEM){ "Personal Message...", M_MSG, !SignedIn }; m[n++] = (SH_MENU_ITEM){ NULL };
                m[n++] = (SH_MENU_ITEM){ "Keep Conversation History", M_HISTORY, FALSE, KeepHistory }; m[n++] = (SH_MENU_ITEM){ "Sounds", M_SOUNDS, FALSE, PlaySounds }; break;
        default: m[n++] = (SH_MENU_ITEM){ "Help Topics", M_HELP }; m[n++] = (SH_MENU_ITEM){ NULL }; m[n++] = (SH_MENU_ITEM){ "About Apex Messenger", M_ABOUT }; break;
        }
        PkOpenMenu(w, Menus, id - PK_MENU, m, n);
        return;
    }
    switch (id) {
    case EL_NAME: Focus = &FName; PkFieldClick(&FName, x); break;
    case EL_EMAIL: Focus = &FEmail; PkFieldClick(&FEmail, x); break;
    case EL_STATUS: StatusMenu(w, x, y + 10); return;
    case EL_SIGNIN: SignIn(); break;
    case EL_ADD: Command(w, M_ADD); return;
    case EL_MSGBOX: Command(w, M_MSG); return;
    case EL_LIST: {
        RECT l = ListR(c);
        int map[MAX_CONTACTS + 2], n = Rows(map), r = (int)(y - l.top - 7) / ROWH;
        Sel = r >= 0 && r < n && map[r] >= 0 ? map[r] : -1;
        if (Dbl && Sel >= 0) OpenConv(Sel, TRUE);
        break;
    }
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (!SignedIn && !Signing) {
        if (k->Ch == '\n') { SignIn(); ShInvalidateWindow(w); return; }
        if (k->Code == 0x0F) { Focus = Focus == &FName ? &FEmail : &FName; ShInvalidateWindow(w); return; }
        if (Focus && PkFieldKey(Focus, k)) ShInvalidateWindow(w);
        return;
    }
    if (k->Ch == '\n' && Sel >= 0) OpenConv(Sel, TRUE);
    if (k->Code == 0x53 && k->E0) Command(w, M_DELETE);
}
static VOID Tick(PSHWINDOW w)
{
    ULONGLONG now = KeQueryTickCount();
    if (Signing) {
        if (now - SignStart > 2200) {
            Signing = FALSE; SignedIn = TRUE;
            SignInContacts();
            if (PlaySounds) ShPlaySound(SND_LOGON);
        }
        ShInvalidateWindow(w);
        return;
    }
    if (!SignedIn) { static ULONG b; if ((ULONG)now / 530 != b) { b = (ULONG)now / 530; ShInvalidateWindow(w); } return; }
    /* life: contacts come and go, change status, and sometimes say hello */
    static ULONGLONG next;
    if (!next) next = now + 25000;
    if (now >= next && NCt) {
        next = now + 20000 + PkRand(40000);
        int i = (int)PkRand((ULONG)NCt);
        CONTACT *c = &Ct[i];
        if (c->Kind == K_BOT) return;
        ULONG r = PkRand(10);
        if (!c->Online && r < 6) {
            c->Online = TRUE; c->Status = ST_ONLINE;
            CHAR t[80]; _snprintf(t, sizeof(t), "%s has just signed in.", c->Name);
            if (MyStatus != ST_BUSY && MyStatus != ST_OFFLINE) { ShNotify("Apex Messenger", t); if (PlaySounds) ShPlaySound(SND_DING); }
        } else if (c->Online && r < 2) c->Online = FALSE;
        else if (c->Online && r < 5) c->Status = PkRand(3) ? ST_ONLINE : (int)(1 + PkRand(5));
        else if (c->Online && c->Status == ST_ONLINE && MyStatus == ST_ONLINE && r < 7) {
            static PCSTR const opener[] = { "hey are you there?", "hiii :)", "omg guess what", "you around?", "hey! what are you up to?" };
            CONV *v = OpenConv(i, FALSE);
            if (v && !v->Pending) { strcpy(v->Reply, opener[PkRand(ARRAYSIZE(opener))]); v->TypingFrom = now + 300; v->ReplyAt = now + 2500; v->Pending = 1; }
        }
        ShInvalidateWindow(w);
    }
}
static BOOLEAN QueryClose(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); return TRUE; }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"MESSENGR.AIM"); Icon16 = PkIcon(Args, L"MESSEN16.AIM"); Logo = PkIcon(Args, L"MSGLOGO.AIM");
        if (!Logo) Logo = Icon;
        PkSeed(0);
        PkIniPath(Ini, ARRAYSIZE(Ini), L"MESSENGR.INI");
        PkIniPath(ListPath, ARRAYSIZE(ListPath), L"MESSENGR.LST");
        WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE);
        _snwprintf(HistDir, ARRAYSIZE(HistDir), L"%s\\Apex Messenger History", d);
        PkIniGet(Ini, "Name", MyName, sizeof(MyName)); PkIniGet(Ini, "Email", MyEmail, sizeof(MyEmail)); PkIniGet(Ini, "Message", MyMsg, sizeof(MyMsg));
        MyStatus = CLAMP(PkIniInt(Ini, "Status", 0), 0, ST_COUNT - 1);
        KeepHistory = PkIniInt(Ini, "History", 1); PlaySounds = PkIniInt(Ini, "Sounds", 1);
        LoadContacts();
        ShEditSet(&FName.E, MyName, FALSE); ShEditSet(&FEmail.E, MyEmail, FALSE);
        Focus = &FName;
        Win.Title = "Apex Messenger"; Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.right - 320, wa.top + 20, 300, MIN(520L, wa.bottom - wa.top - 40));
        Win.MinW = 260; Win.MinH = 420;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Tick = Tick; Win.QueryClose = QueryClose; Win.MenuCommand = Command;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
