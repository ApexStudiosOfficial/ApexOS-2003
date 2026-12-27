/*
 * powercal.c - Power Calculator (in Apex PowerToys): type a sum the way you'd write it, and see the
 * answer, with the sums before it kept above. Brackets, + - * / ^ and %, functions (sqrt, abs, sin, cos,
 * tan in degrees, round, int), pi and e, "ans" for the last answer, and variables of your own
 * ("rate = 4.5"). A sum with x in it can be drawn on the graph, from -10 to 10. Convert turns lengths,
 * weights, volumes and temperatures from one unit to another.
 * Numbers are kept to six decimal places, in whole-number arithmetic (no floating point here).
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

typedef LONGLONG FX;                    /* a number, in millionths */
#define ONE 1000000LL
static FX Mul(FX a, FX b)
{
    BOOLEAN neg = (a < 0) != (b < 0);
    ULONGLONG x = (ULONGLONG)(a < 0 ? -a : a), y = (ULONGLONG)(b < 0 ? -b : b);
    ULONGLONG r = (x / ONE) * y + (x % ONE) * (y / ONE) + (x % ONE) * (y % ONE) / ONE;
    return neg ? -(FX)r : (FX)r;
}
static BOOLEAN DivErr;
static FX Div(FX a, FX b)
{
    if (!b) { DivErr = TRUE; return 0; }
    BOOLEAN neg = (a < 0) != (b < 0);
    ULONGLONG x = (ULONGLONG)(a < 0 ? -a : a), y = (ULONGLONG)(b < 0 ? -b : b);
    ULONGLONG q = x / y, r = x % y, frac = 0;
    for (int i = 0; i < 6; i++) { r *= 10; frac = frac * 10 + r / y; r %= y; }
    ULONGLONG v = q * ONE + frac;
    return neg ? -(FX)v : (FX)v;
}
static FX Sqrt(FX a)
{
    if (a <= 0) { if (a < 0) DivErr = TRUE; return 0; }
    /* the integer square root of a * 10^6, in millionths */
    ULONGLONG n = (ULONGLONG)a * 1ULL, x = 0, bit = 1ULL << 62;
    /* a * ONE may overflow for big a: scale */
    int shift = 0;
    while (n > 9000000000000ULL) { n /= 100; shift++; }
    n *= ONE;
    while (bit > n) bit >>= 2;
    while (bit) { if (n >= x + bit) { n -= x + bit; x = (x >> 1) + bit; } else x >>= 1; bit >>= 2; }
    while (shift--) x *= 10;
    return (FX)x;
}
static const FX PI = 3141593, E = 2718282;
static FX Sin(FX deg)
{
    /* to radians in [-pi, pi], then a Taylor series */
    FX d = deg % (360 * ONE); if (d > 180 * ONE) d -= 360 * ONE; if (d < -180 * ONE) d += 360 * ONE;
    FX x = Div(Mul(d, PI), 180 * ONE), term = x, sum = x, x2 = Mul(x, x);
    for (int n = 1; n < 10; n++) { term = Div(Mul(-term, x2), (FX)((2 * n) * (2 * n + 1)) * ONE); sum += term; }
    return sum;
}
static FX Cos(FX deg) { return Sin(deg + 90 * ONE); }

/* ------------------------------------------------------------ the parser */
#define MAX_VARS 16
static CHAR VarName[MAX_VARS][16];
static FX VarVal[MAX_VARS];
static int NVars;
static FX Ans, XValue;
static BOOLEAN UseX, SawX;
static PCSTR P;
static BOOLEAN Err;
static CHAR ErrText[80];
static VOID Space(VOID) { while (*P == ' ') P++; }
static FX Expr(VOID);
static FX Power(FX b, FX e)
{
    if (e % ONE == 0) {
        LONGLONG n = e / ONE; BOOLEAN inv = n < 0; if (inv) n = -n;
        FX r = ONE;
        while (n-- > 0 && !Err) { r = Mul(r, b); if (r > 9000000000000000LL || r < -9000000000000000LL) { Err = TRUE; strcpy(ErrText, "That number is too big."); } }
        return inv ? Div(ONE, r) : r;
    }
    if (e == ONE / 2) return Sqrt(b);
    Err = TRUE; strcpy(ErrText, "Powers must be whole numbers (or 0.5)."); return 0;
}
static FX Primary(VOID)
{
    Space();
    if (*P == '(') { P++; FX v = Expr(); Space(); if (*P == ')') P++; else { Err = TRUE; strcpy(ErrText, "A bracket is missing."); } return v; }
    if (*P == '-') { P++; return -Primary(); }
    if (*P == '+') { P++; return Primary(); }
    if ((*P >= '0' && *P <= '9') || *P == '.') {
        FX v = 0, frac = 0; int fd = 0;
        while (*P >= '0' && *P <= '9') { v = v * 10 + (*P - '0'); P++; if (v > 9000000000000LL) { Err = TRUE; strcpy(ErrText, "That number is too big."); } }
        if (*P == '.') { P++; while (*P >= '0' && *P <= '9') { if (fd < 6) { frac = frac * 10 + (*P - '0'); fd++; } P++; } }
        while (fd++ < 6) frac *= 10;
        return v * ONE + frac;
    }
    if ((*P >= 'a' && *P <= 'z') || (*P >= 'A' && *P <= 'Z')) {
        CHAR w[16]; int n = 0;
        while (((*P >= 'a' && *P <= 'z') || (*P >= 'A' && *P <= 'Z') || (*P >= '0' && *P <= '9') || *P == '_') && n < 15) { w[n++] = (*P >= 'A' && *P <= 'Z') ? (CHAR)(*P + 32) : *P; P++; }
        w[n] = 0;
        Space();
        static PCSTR const fn[] = { "sqrt", "abs", "sin", "cos", "tan", "round", "int" };
        for (int k = 0; k < (int)ARRAYSIZE(fn); k++) if (!strcmp(w, fn[k])) {
            FX a = Primary();
            switch (k) {
            case 0: return Sqrt(a);
            case 1: return a < 0 ? -a : a;
            case 2: return Sin(a);
            case 3: return Cos(a);
            case 4: { FX c = Cos(a); if (c > -10 && c < 10) { Err = TRUE; strcpy(ErrText, "tan isn't defined there."); return 0; } return Div(Sin(a), c); }
            case 5: return ((a + (a < 0 ? -ONE / 2 : ONE / 2)) / ONE) * ONE;
            default: return (a / ONE) * ONE;
            }
        }
        if (!strcmp(w, "pi")) return PI;
        if (!strcmp(w, "e")) return E;
        if (!strcmp(w, "ans")) return Ans;
        if (!strcmp(w, "x") && UseX) { SawX = TRUE; return XValue; }
        for (int k = 0; k < NVars; k++) if (!strcmp(w, VarName[k])) return VarVal[k];
        if (!strcmp(w, "x")) { SawX = TRUE; return 0; }
        Err = TRUE; _snprintf(ErrText, sizeof(ErrText), "\"%s\" isn't a number, a function or a variable.", w);
        return 0;
    }
    Err = TRUE; strcpy(ErrText, *P ? "That sum isn't written in a way I can follow." : "The sum stops too soon.");
    return 0;
}
static FX Factor(VOID)
{
    FX v = Primary();
    Space();
    if (*P == '^') { P++; FX e = Factor(); return Power(v, e); }
    if (*P == '%') { P++; return Div(v, 100 * ONE); }
    return v;
}
static FX Term(VOID)
{
    FX v = Factor();
    for (;;) {
        Space();
        if (*P == '*') { P++; v = Mul(v, Factor()); }
        else if (*P == '/') { P++; v = Div(v, Factor()); }
        else if (*P == '(' || ((*P >= 'a' && *P <= 'z') && strncmp(P, "x", 1) != 0) ) { v = Mul(v, Factor()); }   /* 2pi, 3(4+1) */
        else return v;
    }
}
static FX Expr(VOID)
{
    FX v = Term();
    for (;;) { Space(); if (*P == '+') { P++; v += Term(); } else if (*P == '-') { P++; v -= Term(); } else return v; }
}
static BOOLEAN Evaluate(PCSTR Text, FX *Out, PCHAR AssignedTo)
{
    Err = DivErr = FALSE; ErrText[0] = 0; SawX = FALSE;
    if (AssignedTo) AssignedTo[0] = 0;
    PCSTR eq = strchr(Text, '=');
    P = Text;
    if (eq && AssignedTo) {                 /* a variable: name = sum */
        CHAR n[16]; int k = 0;
        for (PCSTR q = Text; q < eq && k < 15; q++) if (*q != ' ') n[k++] = (*q >= 'A' && *q <= 'Z') ? (CHAR)(*q + 32) : *q;
        n[k] = 0;
        if (!k || !(n[0] >= 'a' && n[0] <= 'z') || !strcmp(n, "x") || !strcmp(n, "pi") || !strcmp(n, "e") || !strcmp(n, "ans")) { Err = TRUE; strcpy(ErrText, "A variable's name starts with a letter (and can't be x, pi, e or ans)."); return FALSE; }
        strcpy(AssignedTo, n);
        P = eq + 1;
    }
    FX v = Expr();
    Space();
    if (!Err && *P) { Err = TRUE; strcpy(ErrText, "There's something after the end of the sum."); }
    if (DivErr && !Err) { Err = TRUE; strcpy(ErrText, "You can't divide by zero (or take the root of a negative number)."); }
    *Out = v;
    return !Err;
}
static VOID Show(FX v, PCHAR Out, ULONG Size)
{
    BOOLEAN neg = v < 0; ULONGLONG a = (ULONGLONG)(neg ? -v : v);
    ULONGLONG ip = a / ONE, fp = a % ONE;
    CHAR f[8]; _snprintf(f, sizeof(f), "%06u", (ULONG)fp);
    int n = 6; while (n && f[n - 1] == '0') f[--n] = 0;
    /* thousands separators */
    CHAR digits[32], grouped[48]; _snprintf(digits, sizeof(digits), "%I64u", ip);
    int L = (int)strlen(digits), k = 0;
    for (int i = 0; i < L; i++) { grouped[k++] = digits[i]; if ((L - i - 1) % 3 == 0 && i != L - 1) grouped[k++] = ','; }
    grouped[k] = 0;
    _snprintf(Out, Size, "%s%s%s%s", neg ? "-" : "", grouped, n ? "." : "", n ? f : "");
}

/* ------------------------------------------------------------ the window */
#define MAX_HIST 60
static CHAR HistQ[MAX_HIST][80], HistA[MAX_HIST][60];
static int NHist, HTop;
static PK_FIELD In;
static SHWINDOW Win;
static PAPXIMAGE Icon, Icon16;
static CHAR GraphOf[80];
static BOOLEAN ShowHex;
enum { EL_IN = 20, EL_GO, EL_GRAPH, EL_CONVERT, EL_CLEAR, EL_HEX, EL_HIST, EL_KEY = 40 };
static RECT HistR(RECT c) { return MakeRect(c.left + 10, c.top + 10, (c.right - c.left) / 2 - 15, c.bottom - c.top - 128); }
static RECT GraphR(RECT c) { return MakeRect(c.left + (c.right - c.left) / 2 + 5, c.top + 10, (c.right - c.left) / 2 - 15, c.bottom - c.top - 128); }
static RECT InR(RECT c) { return MakeRect(c.left + 10, c.bottom - 110, c.right - c.left - 110, 24); }
static PCSTR const KeyText[] = { "sqrt(", "^", "(", ")", "pi", "ans", "sin(", "cos(", "tan(", "%", "x", "=" };
static RECT KeyR(RECT c, int i) { return MakeRect(c.left + 10 + (i % 6) * 62, c.bottom - 78 + (i / 6) * 30, 58, 26); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    RECT h = HistR(c), keep = s->Clip, cl;
    Cl99Sunken(s, h, PK_WHITE);
    RECT in = InflateRectR(h, -4);
    IntersectRect(&cl, &in, &keep);
    GdiSetClip(s, &cl);
    LONG y = in.bottom - 40;
    for (int i = NHist - 1 - HTop; i >= 0 && y > in.top - 40; i--, y -= 40) {
        FontDrawFit(s, Apxw.FontUi, in.left + 4, y + 14, HistQ[i], RGB(60, 60, 60), in.right - in.left - 8);
        LONG tw = FontMeasure(Apxw.FontUiBold, HistA[i]), room = in.right - in.left - 10;
        if (tw <= room) FontDraw(s, Apxw.FontUiBold, in.right - 6 - tw, y + 32, HistA[i], HistA[i][0] == '!' ? RGB(190, 30, 30) : RGB(0, 40, 140));
        else FontDrawFit(s, Apxw.FontUi, in.left + 4, y + 32, HistA[i], HistA[i][0] == '!' ? RGB(190, 30, 30) : RGB(0, 40, 140), room);   /* a long message: as much as fits */
        GdiFillRect(s, MakeRect(in.left, y + 38, in.right - in.left, 1), RGB(225, 225, 225));
    }
    if (!NHist) PkWrap(s, Apxw.FontUi, in.left + 6, in.top + 6, in.right - in.left - 12, "Type a sum below and press Enter: 12 * (3 + 4), sqrt(2), 15% of 80 is 15% * 80, rate = 4.5 ...", PK_SHADOW);
    GdiSetClip(s, &keep);
    /* the graph */
    RECT g = GraphR(c);
    Cl99Sunken(s, g, PK_WHITE);
    RECT gi = InflateRectR(g, -4);
    LONG gw = gi.right - gi.left, gh = gi.bottom - gi.top, cx = gi.left + gw / 2, cy = gi.top + gh / 2;
    for (int k = -10; k <= 10; k++) { LONG gx = cx + k * gw / 20, gy = cy + k * gh / 20; GdiFillRect(s, MakeRect(gx, gi.top, 1, gh), RGB(236, 240, 246)); GdiFillRect(s, MakeRect(gi.left, gy, gw, 1), RGB(236, 240, 246)); }
    GdiFillRect(s, MakeRect(cx, gi.top, 1, gh), RGB(140, 140, 160));
    GdiFillRect(s, MakeRect(gi.left, cy, gw, 1), RGB(140, 140, 160));
    if (GraphOf[0]) {
        IntersectRect(&cl, &gi, &keep); GdiSetClip(s, &cl);
        LONG lastY = 0; BOOLEAN have = FALSE;
        UseX = TRUE;
        for (LONG px = 0; px < gw; px += 2) {
            XValue = (FX)(px - gw / 2) * 20 * ONE / gw;
            FX v; CHAR dummy[16];
            UNREFERENCED_PARAMETER(dummy);
            if (!Evaluate(GraphOf, &v, NULL)) { have = FALSE; continue; }
            LONGLONG py = cy - (LONGLONG)v * gh / (20 * ONE);
            if (py < -2000) py = -2000;
            if (py > 4000) py = 4000;
            if (have) GdiLine(s, gi.left + px - 2, lastY, gi.left + px, (LONG)py, RGB(200, 30, 60));
            lastY = (LONG)py; have = TRUE;
        }
        UseX = FALSE;
        GdiSetClip(s, &keep);
        CHAR t[100]; _snprintf(t, sizeof(t), "y = %s", GraphOf);
        FontDrawFit(s, Apxw.FontUiBold, gi.left + 6, gi.top + 16, t, RGB(200, 30, 60), gw - 12);
    } else PkWrap(s, Apxw.FontUi, gi.left + 8, gi.top + 8, gw - 16, "Graph: type a sum with x in it (like x^2 / 4 - 3) and click Graph.", PK_SHADOW);
    In.R = InR(c);
    PkField(s, &In, ShIsActive(w));
    PkButton(w, s, MakeRect(c.right - 94, c.bottom - 110, 84, 24), EL_GO, "=", TRUE, In.E.Len > 0);
    for (int i = 0; i < 12; i++) PkButton(w, s, KeyR(c, i), EL_KEY + i, KeyText[i], FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 94, c.bottom - 78, 84, 26), EL_GRAPH, "Graph", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 94, c.bottom - 48, 84, 26), EL_CONVERT, "Convert...", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.left + 384, c.bottom - 78, 84, 26), EL_CLEAR, "Clear", FALSE, NHist > 0);
    PkCheck(s, c.left + 384, c.bottom - 44, "Hex", ShowHex, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    if (PtInRect(&In.R, x, y)) return EL_IN;
    r = MakeRect(c.right - 94, c.bottom - 110, 84, 24); if (PtInRect(&r, x, y)) return EL_GO;
    for (int i = 0; i < 12; i++) { r = KeyR(c, i); if (PtInRect(&r, x, y)) return EL_KEY + i; }
    r = MakeRect(c.right - 94, c.bottom - 78, 84, 26); if (PtInRect(&r, x, y)) return EL_GRAPH;
    r = MakeRect(c.right - 94, c.bottom - 48, 84, 26); if (PtInRect(&r, x, y)) return EL_CONVERT;
    r = MakeRect(c.left + 384, c.bottom - 78, 84, 26); if (PtInRect(&r, x, y)) return EL_CLEAR;
    r = PkCheck(NULL, c.left + 384, c.bottom - 44, "Hex", 0, 1); if (PtInRect(&r, x, y)) return EL_HEX;
    r = HistR(c); if (PtInRect(&r, x, y)) return EL_HIST;
    return 0;
}
static VOID AddHist(PCSTR Q, PCSTR A)
{
    if (NHist == MAX_HIST) { memmove(HistQ, HistQ + 1, sizeof(HistQ[0]) * (MAX_HIST - 1)); memmove(HistA, HistA + 1, sizeof(HistA[0]) * (MAX_HIST - 1)); NHist--; }
    strncpy(HistQ[NHist], Q, 79); strncpy(HistA[NHist], A, 59); NHist++; HTop = 0;
}
static VOID Calc(VOID)
{
    if (!In.E.Len) return;
    CHAR q[80]; strncpy(q, In.E.Text, 79); q[79] = 0;
    FX v; CHAR var[16], a[60];
    if (Evaluate(q, &v, var)) {
        if (SawX && !var[0]) { strcpy(GraphOf, q); AddHist(q, "(drawn on the graph)"); ShEditSet(&In.E, "", FALSE); return; }
        Show(v, a, sizeof(a));
        if (ShowHex && v % ONE == 0) { CHAR hx[40]; LONGLONG iv = v / ONE; _snprintf(hx, sizeof(hx), " (0x%I64X)", iv); strncat(a, hx, sizeof(a) - strlen(a) - 1); }
        if (var[0]) {
            int k = 0; while (k < NVars && strcmp(VarName[k], var)) k++;
            if (k == NVars && NVars < MAX_VARS) NVars++;
            if (k < NVars) { strcpy(VarName[k], var); VarVal[k] = v; }
            CHAR t[80]; _snprintf(t, sizeof(t), "%s = %s", var, a); strncpy(a, t, sizeof(a) - 1);
        }
        Ans = v;
        AddHist(q, a);
        ShEditSet(&In.E, "", FALSE);
    } else { CHAR e[60]; _snprintf(e, sizeof(e), "! %s", ErrText); AddHist(q, e); }
}
/* the converter */
typedef struct { PCSTR Name; FX Factor; } UNIT;      /* to the base unit, in millionths */
static const UNIT Lengths[] = { { "millimetres", 1000 }, { "centimetres", 10000 }, { "metres", ONE }, { "kilometres", 1000 * ONE }, { "inches", 25400 }, { "feet", 304800 }, { "yards", 914400 }, { "miles", 1609344000LL } };
static const UNIT Weights[] = { { "grams", 1000 }, { "kilograms", ONE }, { "ounces", 28350 }, { "pounds", 453592 }, { "stones", 6350293 }, { "tonnes", 1000 * ONE } };
static const UNIT Volumes[] = { { "millilitres", 1000 }, { "litres", ONE }, { "teaspoons", 4929 }, { "cups (US)", 236588 }, { "pints (US)", 473176 }, { "gallons (US)", 3785412 }, { "pints (UK)", 568261 }, { "gallons (UK)", 4546090 } };
static SHWINDOW Cv;
static int CKind, CFrom, CTo = 1;
static PK_FIELD CIn;
static PCSTR const KindName[4] = { "Length", "Weight", "Volume", "Temperature" };
static PCSTR const Temps[3] = { "Celsius", "Fahrenheit", "Kelvin" };
static int UnitCount(int k) { return k == 0 ? ARRAYSIZE(Lengths) : k == 1 ? ARRAYSIZE(Weights) : k == 2 ? ARRAYSIZE(Volumes) : 3; }
static PCSTR UnitName(int k, int i) { return k == 0 ? Lengths[i].Name : k == 1 ? Weights[i].Name : k == 2 ? Volumes[i].Name : Temps[i]; }
static BOOLEAN Convert(FX v, FX *Out)
{
    if (CKind == 3) {
        FX c = CFrom == 0 ? v : CFrom == 1 ? Div(Mul(v - 32 * ONE, 5 * ONE), 9 * ONE) : v - 273150000;
        *Out = CTo == 0 ? c : CTo == 1 ? Div(Mul(c, 9 * ONE), 5 * ONE) + 32 * ONE : c + 273150000;
        return TRUE;
    }
    const UNIT *u = CKind == 0 ? Lengths : CKind == 1 ? Weights : Volumes;
    *Out = Div(Mul(v, u[CFrom].Factor), u[CTo].Factor);
    return TRUE;
}
enum { CV_KIND = 20, CV_FROM = 30, CV_TO = 50, CV_IN = 70, CV_USE, CV_CLOSE };
static VOID CvPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    for (int i = 0; i < 4; i++) PkRadio(s, c.left + 14 + i * 100, c.top + 12, KindName[i], CKind == i, TRUE);
    PkLabel(s, c.left + 14, c.top + 44, "Value:");
    CIn.R = MakeRect(c.left + 70, c.top + 40, 140, 22); PkField(s, &CIn, TRUE);
    int n = UnitCount(CKind);
    FontDraw(s, Apxw.FontUiBold, c.left + 14, c.top + 86, "From", PK_BLACK);
    FontDraw(s, Apxw.FontUiBold, c.left + 220, c.top + 86, "To", PK_BLACK);
    for (int i = 0; i < n; i++) { PkRadio(s, c.left + 14, c.top + 96 + i * 20, UnitName(CKind, i), CFrom == i, TRUE); PkRadio(s, c.left + 220, c.top + 96 + i * 20, UnitName(CKind, i), CTo == i, TRUE); }
    FX v, r; CHAR a[60] = "";
    if (Evaluate(CIn.E.Text[0] ? CIn.E.Text : "0", &v, NULL) && Convert(v, &r)) { CHAR x[40], y[40]; Show(v, x, sizeof(x)); Show(r, y, sizeof(y)); _snprintf(a, sizeof(a), "%s %s = %s %s", x, UnitName(CKind, CFrom), y, UnitName(CKind, CTo)); }
    FontDrawFit(s, Apxw.FontUiBold, c.left + 14, c.bottom - 54, a, RGB(0, 40, 140), c.right - c.left - 28);
    PkButton(w, s, MakeRect(c.right - 210, c.bottom - 34, 110, 24), CV_USE, "Put in Calculator", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 34, 80, 24), CV_CLOSE, "Close", TRUE, TRUE);
}
static int CvHit(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 4; i++) { r = PkRadio(NULL, c.left + 14 + i * 100, c.top + 12, KindName[i], 0, 1); if (PtInRect(&r, x, y)) return CV_KIND + i; }
    int n = UnitCount(CKind);
    for (int i = 0; i < n; i++) { r = PkRadio(NULL, c.left + 14, c.top + 96 + i * 20, UnitName(CKind, i), 0, 1); if (PtInRect(&r, x, y)) return CV_FROM + i; r = PkRadio(NULL, c.left + 220, c.top + 96 + i * 20, UnitName(CKind, i), 0, 1); if (PtInRect(&r, x, y)) return CV_TO + i; }
    if (PtInRect(&CIn.R, x, y)) return CV_IN;
    r = MakeRect(c.right - 210, c.bottom - 34, 110, 24); if (PtInRect(&r, x, y)) return CV_USE;
    r = MakeRect(c.right - 92, c.bottom - 34, 80, 24); if (PtInRect(&r, x, y)) return CV_CLOSE;
    return 0;
}
static VOID CvClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id >= CV_KIND && id < CV_KIND + 4) { CKind = id - CV_KIND; CFrom = 0; CTo = 1; }
    if (id >= CV_FROM && id < CV_FROM + 12) CFrom = id - CV_FROM;
    if (id >= CV_TO && id < CV_TO + 12) CTo = id - CV_TO;
    if (id == CV_IN) PkFieldClick(&CIn, x);
    if (id == CV_USE) { FX v, r; if (Evaluate(CIn.E.Text[0] ? CIn.E.Text : "0", &v, NULL) && Convert(v, &r)) { CHAR t[60]; Show(r, t, sizeof(t)); for (PCHAR p = t, q = t;; p++) { if (*p != ',') *q++ = *p; if (!*p) break; } ShEditSet(&In.E, t, FALSE); } ShCloseWindow(w); ShInvalidateWindow(&Win); return; }
    if (id == CV_CLOSE) { ShCloseWindow(w); return; }
    ShInvalidateWindow(w);
}
static VOID CvKey(PSHWINDOW w, PKEY_EVENT k) { if (k->Up) return; if (k->Code == 0x01) { ShCloseWindow(w); return; } if (PkFieldKey(&CIn, k)) ShInvalidateWindow(w); }
static VOID Converter(VOID)
{
    static BOOLEAN reg;
    Cv.Paint = CvPaint; Cv.HitTest = CvHit; Cv.Click = CvClick; Cv.Key = CvKey; Cv.Icon = Icon16;
    if (!reg) { ShRegisterWindow(&Cv); reg = TRUE; ShEditSet(&CIn.E, "1", FALSE); }
    PkDialog(&Cv, &Win, "Convert", 440, 330);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    if (id == EL_IN) PkFieldClick(&In, x);
    if (id == EL_GO) Calc();
    if (id >= EL_KEY && id < EL_KEY + 12) { CHAR t[100]; _snprintf(t, sizeof(t), "%s%s", In.E.Text, KeyText[id - EL_KEY]); ShEditSet(&In.E, t, FALSE); }
    if (id == EL_GRAPH) { if (In.E.Len) { strncpy(GraphOf, In.E.Text, 79); FX v; UseX = TRUE; XValue = ONE; BOOLEAN ok = Evaluate(GraphOf, &v, NULL); UseX = FALSE; if (!ok) { CHAR e[100]; _snprintf(e, sizeof(e), "! %s", ErrText); AddHist(GraphOf, e); GraphOf[0] = 0; } } }
    if (id == EL_CONVERT) Converter();
    if (id == EL_CLEAR) { NHist = 0; GraphOf[0] = 0; }
    if (id == EL_HEX) ShowHex = !ShowHex;
    if (id == EL_HIST) {                    /* click a sum to use it again */
        RECT h = HistR(ShClientRect(w)), in = InflateRectR(h, -4);
        int i = NHist - 1 - HTop - (int)((in.bottom - 40 - y + 40) / 40) + 0;
        LONG yy = in.bottom - 40; i = NHist - 1 - HTop; while (i >= 0 && y < yy) { yy -= 40; i--; }
        if (i >= 0 && i < NHist) ShEditSet(&In.E, HistQ[i], FALSE);
    }
    ShInvalidateWindow(w);
}
static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Up) return;
    if (k->Ch == '\n') { Calc(); ShInvalidateWindow(w); return; }
    if (k->Code == 0x01) { ShEditSet(&In.E, "", FALSE); ShInvalidateWindow(w); return; }
    if (k->E0 && k->Code == 0x48 && NHist) { ShEditSet(&In.E, HistQ[NHist - 1], FALSE); ShInvalidateWindow(w); return; }
    if (PkFieldKey(&In, k)) ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { HTop = CLAMP(HTop + d, 0, MAX(0, NHist - 1)); ShInvalidateWindow(w); }
static VOID Tick(PSHWINDOW w) { static ULONG b; if (ShIsActive(w) && (ULONG)KeQueryTickCount() / 530 != b) { b = (ULONG)KeQueryTickCount() / 530; ShInvalidateWindow(w); } }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        Icon = PkIcon(Args, L"POWERCAL.AIM"); Icon16 = PkIcon(Args, L"POWERC16.AIM");
        Win.Title = "Power Calculator"; Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 620) / 2, wa.top + (wa.bottom - wa.top - 460) / 2, 620, 460);
        Win.MinW = 600; Win.MinH = 400;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Key = Key; Win.Wheel = Wheel; Win.Tick = Tick;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
