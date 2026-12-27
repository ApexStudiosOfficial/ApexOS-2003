/*
 * synctoy.c - SyncToy (in Apex PowerToys): keeps two folders the same - a folder and its copy on another
 * disk, say. Make a folder pair (a left folder, a right folder, and what to do), then Preview to see what
 * would change, and Run. What to do:
 *   Synchronize   both ways: new and changed files go across in both directions, and a file deleted on
 *                 one side is deleted on the other
 *   Echo          left to right: the right folder becomes a copy of the left, deletions too
 *   Contribute    left to right, but nothing is ever deleted on the right
 * SyncToy remembers what each pair held after its last run (in SYNCTOY.INI and a file for each pair in
 * your folder): that's how it tells a deleted file from a new one.
 * Copyright (C) 2003 ApexSoft.
 */
#include "pk.h"

enum { A_SYNC, A_ECHO, A_CONTRIB };
static PCSTR const ActName[3] = { "Synchronize", "Echo", "Contribute" };
static PCSTR const ActText[3] = { "New and changed files go both ways; deletions too.", "The right folder becomes a copy of the left, deletions too.", "New and changed files go from left to right; nothing is deleted." };
typedef struct { CHAR Name[40]; WCHAR Left[260], Right[260]; int Act; CHAR LastRun[40]; } PAIR;
#define MAX_PAIRS 12
static PAIR Pairs[MAX_PAIRS];
static int NPairs, SelPair = -1;
/* the files on each side */
typedef struct { CHAR Rel[200]; LARGE_INTEGER Time; LONGLONG Size; } FENT;
#define MAX_FILES 3000
static FENT *LeftF, *RightF;
static int NLeft, NRight;
static CHAR (*Snap)[200];
static int NSnap;
/* what will happen */
enum { OP_NEW_R, OP_NEW_L, OP_OVER_R, OP_OVER_L, OP_DEL_R, OP_DEL_L };
static PCSTR const OpName[6] = { "New (to right)", "New (to left)", "Overwrite right", "Overwrite left", "Delete on right", "Delete on left" };
typedef struct { int Op; CHAR Rel[200]; BOOLEAN Do; } OPN;
#define MAX_OPS 3000
static OPN *Ops;
static int NOps, Top, Done, Failed;
static BOOLEAN Previewed;
static WCHAR Ini[260];
static SHWINDOW Win, Ed;
static PAPXIMAGE Icon, Icon16;

/* ------------------------------------------------------------ settings */
static VOID SavePairs(VOID)
{
    CHAR o[MAX_PAIRS * 700]; ULONG n = 0;
    n += (ULONG)_snprintf(o, sizeof(o), "; SyncToy folder pairs: name|left|right|action|last run\r\n");
    for (int i = 0; i < NPairs; i++) { CHAR l[260], r[260]; PkW2A(l, sizeof(l), Pairs[i].Left); PkW2A(r, sizeof(r), Pairs[i].Right); n += (ULONG)_snprintf(o + n, sizeof(o) - n, "%s|%s|%s|%d|%s\r\n", Pairs[i].Name, l, r, Pairs[i].Act, Pairs[i].LastRun); }
    IoWriteWholeFile(Ini, o, n);
}
static VOID LoadPairs(VOID)
{
    PCHAR t = PkReadText(Ini, NULL);
    NPairs = 0;
    if (!t) return;
    for (PCHAR l = t; *l && NPairs < MAX_PAIRS; ) {
        PCHAR e = l; while (*e && *e != '\n') e++;
        BOOLEAN end = !*e; *e = 0;
        PCHAR r = strchr(l, '\r'); if (r) *r = 0;
        if (*l && *l != ';') {
            PCHAR f[5] = { 0 }; int nf = 0; PCHAR p = l;
            while (p && nf < 5) { f[nf++] = p; PCHAR b = strchr(p, '|'); if (b) { *b = 0; p = b + 1; } else p = NULL; }
            if (nf >= 4) { PAIR *q = &Pairs[NPairs++]; memset(q, 0, sizeof(*q)); strncpy(q->Name, f[0], 39); PkA2W(q->Left, 260, f[1]); PkA2W(q->Right, 260, f[2]); q->Act = CLAMP(f[3][0] - '0', 0, 2); if (nf == 5) strncpy(q->LastRun, f[4], 39); }
        }
        l = end ? e : e + 1;
    }
    ExFreePool(t);
}
static VOID SnapPath(int i, PWCHAR Out) { WCHAR n[40]; _snwprintf(n, 40, L"SYNCTOY%d.DAT", i); PkIniPath(Out, 260, n); }

/* ------------------------------------------------------------ comparing */
typedef struct { FENT *List; int *N; ULONG Base; } WALK;
static BOOLEAN WalkCb(PVOID Ctx, PCWSTR Path, PCWSTR Leaf, PFILE_DIRECTORY_INFORMATION d)
{
    WALK *wk = Ctx;
    if (Leaf[0] == L'.') return TRUE;
    if (d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) { PkListDir(Path, WalkCb, wk); return *wk->N < MAX_FILES; }
    if (*wk->N >= MAX_FILES) return FALSE;
    FENT *f = &wk->List[(*wk->N)++];
    PkW2A(f->Rel, sizeof(f->Rel), Path + wk->Base);
    f->Time = d->LastWriteTime; f->Size = d->EndOfFile.QuadPart;
    return TRUE;
}
static VOID List(PCWSTR Dir, FENT *L, int *N)
{
    *N = 0;
    WALK wk = { L, N, (ULONG)wcslen(Dir) + 1 };
    PkListDir(Dir, WalkCb, &wk);
}
static FENT *Find(FENT *L, int N, PCSTR Rel) { for (int i = 0; i < N; i++) if (!_stricmp(L[i].Rel, Rel)) return &L[i]; return NULL; }
static BOOLEAN InSnap(PCSTR Rel) { for (int i = 0; i < NSnap; i++) if (!_stricmp(Snap[i], Rel)) return TRUE; return FALSE; }
static VOID AddOp(int Op, PCSTR Rel) { if (NOps < MAX_OPS) { Ops[NOps].Op = Op; strncpy(Ops[NOps].Rel, Rel, 199); Ops[NOps].Do = TRUE; NOps++; } }
static BOOLEAN Newer(LARGE_INTEGER a, LARGE_INTEGER b) { return a.QuadPart > b.QuadPart + 20000000LL; }     /* 2 s: FAT's times are coarse */
static VOID Preview(VOID)
{
    if (SelPair < 0) return;
    PAIR *p = &Pairs[SelPair];
    List(p->Left, LeftF, &NLeft); List(p->Right, RightF, &NRight);
    /* the last run's list */
    WCHAR sp[260]; SnapPath(SelPair, sp);
    NSnap = 0;
    PCHAR t = PkReadText(sp, NULL);
    if (t) { for (PCHAR l = t; *l && NSnap < MAX_FILES; ) { PCHAR e = l; while (*e && *e != '\n') e++; BOOLEAN end = !*e; *e = 0; PCHAR r = strchr(l, '\r'); if (r) *r = 0; if (*l) strncpy(Snap[NSnap++], l, 199); l = end ? e : e + 1; } ExFreePool(t); }
    NOps = 0; Top = 0;
    for (int i = 0; i < NLeft; i++) {
        FENT *L = &LeftF[i], *R = Find(RightF, NRight, L->Rel);
        if (!R) { if (p->Act != A_CONTRIB && p->Act == A_SYNC && InSnap(L->Rel)) AddOp(OP_DEL_L, L->Rel); else AddOp(OP_NEW_R, L->Rel); }
        else if (Newer(L->Time, R->Time) || (p->Act != A_SYNC && L->Size != R->Size)) AddOp(OP_OVER_R, L->Rel);
        else if (p->Act == A_SYNC && Newer(R->Time, L->Time)) AddOp(OP_OVER_L, L->Rel);
    }
    for (int i = 0; i < NRight; i++) {
        FENT *R = &RightF[i];
        if (Find(LeftF, NLeft, R->Rel)) continue;
        if (p->Act == A_ECHO) AddOp(OP_DEL_R, R->Rel);
        else if (p->Act == A_SYNC) { if (InSnap(R->Rel)) AddOp(OP_DEL_R, R->Rel); else AddOp(OP_NEW_L, R->Rel); }
    }
    Previewed = TRUE;
}
static BOOLEAN CopyFile(PCWSTR From, PCWSTR To)
{
    PVOID d; ULONG n;
    if (!NT_SUCCESS(IoReadWholeFile(From, &d, &n))) return FALSE;
    WCHAR dir[300]; wcsncpy(dir, To, 299); PWCHAR s = wcsrchr(dir, L'\\'); if (s) { *s = 0; PkMakeFolders(dir); }
    NTSTATUS st = IoWriteWholeFile(To, d, n);
    ExFreePool(d);
    return NT_SUCCESS(st);
}
static VOID Run(VOID)
{
    if (SelPair < 0) return;
    if (!Previewed) Preview();
    PAIR *p = &Pairs[SelPair];
    Done = Failed = 0;
    for (int i = 0; i < NOps; i++) {
        if (!Ops[i].Do) continue;
        WCHAR rel[200], l[480], r[480];
        PkA2W(rel, 200, Ops[i].Rel);
        _snwprintf(l, ARRAYSIZE(l), L"%s\\%s", p->Left, rel); _snwprintf(r, ARRAYSIZE(r), L"%s\\%s", p->Right, rel);
        BOOLEAN ok;
        switch (Ops[i].Op) {
        case OP_NEW_R: case OP_OVER_R: ok = CopyFile(l, r); break;
        case OP_NEW_L: case OP_OVER_L: ok = CopyFile(r, l); break;
        case OP_DEL_R: ok = NT_SUCCESS(ZwDeleteFile(r)); break;
        default: ok = NT_SUCCESS(ZwDeleteFile(l)); break;
        }
        if (ok) Done++; else Failed++;
    }
    /* remember what's there now */
    List(p->Left, LeftF, &NLeft);
    ULONG cap = (ULONG)NLeft * 202 + 16, n = 0;
    PCHAR o = ExAllocatePoolWithTag(NonPagedPool, cap, 'yTpA');
    if (o) { for (int i = 0; i < NLeft; i++) n += (ULONG)_snprintf(o + n, cap - n, "%s\r\n", LeftF[i].Rel); WCHAR sp[260]; SnapPath(SelPair, sp); IoWriteWholeFile(sp, o, n); ExFreePool(o); }
    TIME_FIELDS t; PkNow(&t);
    _snprintf(p->LastRun, sizeof(p->LastRun), "%u/%u/%u %u:%02u", t.Month, t.Day, t.Year, t.Hour, t.Minute);
    SavePairs();
    ShFilesChanged();
    NOps = 0; Previewed = FALSE;
    CHAR m[160];
    _snprintf(m, sizeof(m), Failed ? "%d changes were made; %d couldn't be (a file may be open, or a disk full or read-only)." : Done ? "Done: %d changes were made." : "The two folders were already the same.", Done, Failed);
    PkInfo(&Win, "SyncToy", m);
}

/* ------------------------------------------------------------ the folder pair dialog */
static PAIR EdP;
static int EdIndex;
static PK_FIELD EName;
enum { ED_LEFT = 20, ED_RIGHT, ED_ACT = 30, ED_NAME = 40, ED_OK, ED_CANCEL };
static VOID EdPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    LONG x = c.left + 14, y = c.top + 12;
    PkLabel(s, x, y + 4, "Name:"); EName.R = MakeRect(x + 90, y, 260, 22); PkField(s, &EName, TRUE);
    CHAR l[260], r[260]; PkW2A(l, sizeof(l), EdP.Left); PkW2A(r, sizeof(r), EdP.Right);
    PkLabel(s, x, y + 40, "Left folder:"); Cl99Sunken(s, MakeRect(x + 90, y + 36, 260, 22), PK_WHITE); FontDrawFit(s, Apxw.FontUi, x + 94, y + 52, l[0] ? l : "(choose one)", PK_BLACK, 252);
    PkButton(w, s, MakeRect(x + 356, y + 35, 80, 24), ED_LEFT, "Browse...", FALSE, TRUE);
    PkLabel(s, x, y + 76, "Right folder:"); Cl99Sunken(s, MakeRect(x + 90, y + 72, 260, 22), PK_WHITE); FontDrawFit(s, Apxw.FontUi, x + 94, y + 88, r[0] ? r : "(choose one)", PK_BLACK, 252);
    PkButton(w, s, MakeRect(x + 356, y + 71, 80, 24), ED_RIGHT, "Browse...", FALSE, TRUE);
    PkLabel(s, x, y + 116, "What to do:");
    for (int i = 0; i < 3; i++) { PkRadio(s, x + 90, y + 116 + i * 36, ActName[i], EdP.Act == i, TRUE); Cl99TextDim(s, x + 110, y + 146 + i * 36, ActText[i]); }
    PkButton(w, s, MakeRect(c.right - 180, c.bottom - 36, 80, 24), ED_OK, "OK", TRUE, EdP.Left[0] && EdP.Right[0]);
    PkButton(w, s, MakeRect(c.right - 92, c.bottom - 36, 80, 24), ED_CANCEL, "Cancel", FALSE, TRUE);
}
static int EdHit(PSHWINDOW w, LONG x0, LONG y0, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    LONG x = c.left + 14, y = c.top + 12; RECT r;
    if (PtInRect(&EName.R, x0, y0)) return ED_NAME;
    r = MakeRect(x + 356, y + 35, 80, 24); if (PtInRect(&r, x0, y0)) return ED_LEFT;
    r = MakeRect(x + 356, y + 71, 80, 24); if (PtInRect(&r, x0, y0)) return ED_RIGHT;
    for (int i = 0; i < 3; i++) { r = PkRadio(NULL, x + 90, y + 116 + i * 36, ActName[i], 0, 1); if (PtInRect(&r, x0, y0)) return ED_ACT + i; }
    r = MakeRect(c.right - 180, c.bottom - 36, 80, 24); if (PtInRect(&r, x0, y0)) return ED_OK;
    r = MakeRect(c.right - 92, c.bottom - 36, 80, 24); if (PtInRect(&r, x0, y0)) return ED_CANCEL;
    return 0;
}
static VOID GotLeft(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { wcsncpy(EdP.Left, Path, 259); ShInvalidateWindow(&Ed); } }
static VOID GotRight(PVOID Ctx, PCWSTR Path) { UNREFERENCED_PARAMETER(Ctx); if (Path) { wcsncpy(EdP.Right, Path, 259); ShInvalidateWindow(&Ed); } }
static VOID EdClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    WCHAR d[260]; ShGetUserFolder(L"Documents", d, ARRAYSIZE(d), TRUE);
    if (id == ED_NAME) PkFieldClick(&EName, x);
    if (id == ED_LEFT) ShFolderDialog(w, "Left Folder", EdP.Left[0] ? EdP.Left : d, "The folder to keep in step.", GotLeft, NULL);
    if (id == ED_RIGHT) ShFolderDialog(w, "Right Folder", EdP.Right[0] ? EdP.Right : d, "The other folder (on another disk, perhaps).", GotRight, NULL);
    if (id >= ED_ACT && id < ED_ACT + 3) EdP.Act = id - ED_ACT;
    if (id == ED_CANCEL) { ShCloseWindow(w); return; }
    if (id == ED_OK && EdP.Left[0] && EdP.Right[0]) {
        if (!_wcsicmp(EdP.Left, EdP.Right)) { PkInfo(w, "SyncToy", "Choose two different folders."); return; }
        strncpy(EdP.Name, EName.E.Text[0] ? EName.E.Text : "Folder Pair", 39);
        if (EdIndex < 0 && NPairs < MAX_PAIRS) { Pairs[NPairs] = EdP; SelPair = NPairs++; }
        else if (EdIndex >= 0) Pairs[EdIndex] = EdP;
        SavePairs(); Previewed = FALSE; NOps = 0;
        ShCloseWindow(w); ShInvalidateWindow(&Win);
        return;
    }
    ShInvalidateWindow(w);
}
static VOID EdKey(PSHWINDOW w, PKEY_EVENT k) { if (k->Up) return; if (k->Code == 0x01) { ShCloseWindow(w); return; } if (PkFieldKey(&EName, k)) ShInvalidateWindow(w); }
static VOID EditPair(int i)
{
    EdIndex = i;
    if (i >= 0) EdP = Pairs[i]; else { memset(&EdP, 0, sizeof(EdP)); _snprintf(EdP.Name, sizeof(EdP.Name), "Folder Pair %d", NPairs + 1); }
    ShEditSet(&EName.E, EdP.Name, FALSE);
    static BOOLEAN reg;
    Ed.Paint = EdPaint; Ed.HitTest = EdHit; Ed.Click = EdClick; Ed.Key = EdKey; Ed.Icon = Icon16;
    if (!reg) { ShRegisterWindow(&Ed); reg = TRUE; }
    PkDialog(&Ed, &Win, i < 0 ? "Create a Folder Pair" : "Change the Folder Pair", 460, 290);
}

/* ------------------------------------------------------------ the main window */
enum { EL_PAIR = 20, EL_NEW = 40, EL_CHANGE, EL_DELETE, EL_PREVIEW, EL_RUN, EL_OPS, EL_ALL };
#define SIDE_W 170
static RECT OpsR(RECT c) { return MakeRect(c.left + SIDE_W + 16, c.top + 96, c.right - c.left - SIDE_W - 26, c.bottom - c.top - 140); }
static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    PkFace(s, c);
    RECT side = MakeRect(c.left, c.top, SIDE_W, c.bottom - c.top);
    GdiGradientRect(s, side, RGB(120, 160, 230), RGB(60, 100, 200));
    if (Icon) GdiDrawImageScaled(s, Icon, MakeRect(side.left + 10, side.top + 10, 40, 40), 255);
    FontDraw(s, Apxw.FontUiBold, side.left + 56, side.top + 34, "SyncToy", PK_WHITE);
    FontDraw(s, Apxw.FontSmall, side.left + 12, side.top + 70, "FOLDER PAIRS", RGB(220, 230, 255));
    for (int i = 0; i < NPairs; i++) {
        RECT r = MakeRect(side.left + 8, side.top + 78 + i * 24, SIDE_W - 16, 22);
        if (i == SelPair) GdiRoundRect(s, r, 4, PK_WHITE, RGB(230, 238, 255));
        FontDrawFit(s, Apxw.FontUi, r.left + 6, r.top + 15, Pairs[i].Name, i == SelPair ? RGB(20, 40, 120) : PK_WHITE, r.right - r.left - 10);
    }
    PkButton(w, s, MakeRect(side.left + 8, side.bottom - 96, SIDE_W - 16, 24), EL_NEW, "Create New Folder Pair", FALSE, NPairs < MAX_PAIRS);
    PkButton(w, s, MakeRect(side.left + 8, side.bottom - 66, SIDE_W - 16, 24), EL_CHANGE, "Change Folder Pair", FALSE, SelPair >= 0);
    PkButton(w, s, MakeRect(side.left + 8, side.bottom - 36, SIDE_W - 16, 24), EL_DELETE, "Delete Folder Pair", FALSE, SelPair >= 0);
    LONG x = c.left + SIDE_W + 16;
    if (SelPair < 0) {
        PkWrap(s, Apxw.FontUi, x, c.top + 20, c.right - x - 16, NPairs ? "Choose a folder pair on the left." :
               "SyncToy keeps two folders the same: a folder and its copy on another disk, say.\n\nTo begin, click Create New Folder Pair: choose a left folder, a right folder, and what to do. "
               "Then click Preview to see what will change, and Run.", PK_BLACK);
        return;
    }
    PAIR *p = &Pairs[SelPair];
    CHAR l[260], r[260], t[300];
    PkW2A(l, sizeof(l), p->Left); PkW2A(r, sizeof(r), p->Right);
    FontDraw(s, Apxw.FontUiBold, x, c.top + 20, p->Name, PK_BLACK);
    _snprintf(t, sizeof(t), "Left: %s", l); FontDrawFit(s, Apxw.FontUi, x, c.top + 38, t, PK_BLACK, c.right - x - 16);
    _snprintf(t, sizeof(t), "Right: %s", r); FontDrawFit(s, Apxw.FontUi, x, c.top + 54, t, PK_BLACK, c.right - x - 16);
    _snprintf(t, sizeof(t), "%s - %s   Last run: %s", ActName[p->Act], ActText[p->Act], p->LastRun[0] ? p->LastRun : "never");
    FontDrawFit(s, Apxw.FontSmall, x, c.top + 72, t, RGB(80, 80, 80), c.right - x - 16);
    RECT o = OpsR(c), keep = s->Clip, cl, in = InflateRectR(o, -2);
    Cl99Sunken(s, o, PK_WHITE);
    IntersectRect(&cl, &in, &keep); GdiSetClip(s, &cl);
    RECT h = MakeRect(in.left, in.top, in.right - in.left, 20);
    Cl99Raised(s, h); GdiFillRect(s, InflateRectR(h, -2), PK_FACE);
    FontDraw(s, Apxw.FontUi, h.left + 26, h.top + 14, "Operation", PK_BLACK); FontDraw(s, Apxw.FontUi, h.left + 150, h.top + 14, "File", PK_BLACK);
    for (int i = Top; i < NOps; i++) {
        LONG y = in.top + 22 + (i - Top) * 18; if (y > in.bottom) break;
        PkCheck(s, in.left + 4, y + 1, "", Ops[i].Do, TRUE);
        ULONG col = Ops[i].Op >= OP_DEL_R ? RGB(190, 30, 30) : Ops[i].Op >= OP_OVER_R ? RGB(0, 70, 170) : RGB(0, 120, 40);
        FontDraw(s, Apxw.FontUi, in.left + 26, y + 13, OpName[Ops[i].Op], col);
        FontDrawFit(s, Apxw.FontUi, in.left + 150, y + 13, Ops[i].Rel, PK_BLACK, in.right - in.left - 156);
    }
    if (!NOps) PkWrap(s, Apxw.FontUi, in.left + 8, in.top + 30, in.right - in.left - 16, Previewed ? "Nothing to do: the two folders are the same." : "Click Preview to see what will change (nothing changes until you click Run).", PK_SHADOW);
    GdiSetClip(s, &keep);
    CHAR st[60]; _snprintf(st, sizeof(st), Previewed ? "%d changes to make" : "", NOps);
    FontDraw(s, Apxw.FontUi, x, c.bottom - 18, st, PK_BLACK);
    PkButton(w, s, MakeRect(c.right - 186, c.bottom - 34, 84, 26), EL_PREVIEW, "Preview", FALSE, TRUE);
    PkButton(w, s, MakeRect(c.right - 96, c.bottom - 34, 84, 26), EL_RUN, "Run", TRUE, TRUE);
}
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < NPairs; i++) { r = MakeRect(c.left + 8, c.top + 78 + i * 24, SIDE_W - 16, 22); if (PtInRect(&r, x, y)) return EL_PAIR + i; }
    r = MakeRect(c.left + 8, c.bottom - 96, SIDE_W - 16, 24); if (PtInRect(&r, x, y)) return EL_NEW;
    r = MakeRect(c.left + 8, c.bottom - 66, SIDE_W - 16, 24); if (PtInRect(&r, x, y)) return EL_CHANGE;
    r = MakeRect(c.left + 8, c.bottom - 36, SIDE_W - 16, 24); if (PtInRect(&r, x, y)) return EL_DELETE;
    if (SelPair < 0) return 0;
    r = MakeRect(c.right - 186, c.bottom - 34, 84, 26); if (PtInRect(&r, x, y)) return EL_PREVIEW;
    r = MakeRect(c.right - 96, c.bottom - 34, 84, 26); if (PtInRect(&r, x, y)) return EL_RUN;
    r = OpsR(c); if (PtInRect(&r, x, y)) return EL_OPS;
    return 0;
}
static VOID DelAnswer(PVOID Ctx, int B)
{
    UNREFERENCED_PARAMETER(Ctx);
    if (B || SelPair < 0) return;
    memmove(&Pairs[SelPair], &Pairs[SelPair + 1], (NPairs - SelPair - 1) * sizeof(PAIR)); NPairs--; SelPair = -1; NOps = 0; Previewed = FALSE;
    SavePairs(); ShInvalidateWindow(&Win);
}
static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(Dbl);
    static PCSTR const yn[] = { "Yes", "No" };
    if (id >= EL_PAIR && id < EL_PAIR + NPairs) { if (SelPair != id - EL_PAIR) { SelPair = id - EL_PAIR; NOps = 0; Previewed = FALSE; } }
    else if (id == EL_NEW) EditPair(-1);
    else if (id == EL_CHANGE) EditPair(SelPair);
    else if (id == EL_DELETE) PkAsk(w, "SyncToy", "Delete this folder pair? (The folders and their files stay as they are.)", yn, 2, DelAnswer, NULL);
    else if (id == EL_PREVIEW) Preview();
    else if (id == EL_RUN) Run();
    else if (id == EL_OPS) { RECT o = OpsR(ShClientRect(w)); int i = Top + (int)(y - o.top - 24) / 18; if (y > o.top + 22 && i >= 0 && i < NOps) Ops[i].Do = !Ops[i].Do; }
    ShInvalidateWindow(w);
}
static VOID Wheel(PSHWINDOW w, LONG d) { Top = CLAMP(Top - d * 3, 0, MAX(0, NOps - 10)); ShInvalidateWindow(w); }
static VOID Key(PSHWINDOW w, PKEY_EVENT k) { if (!k->Up && k->Code == 0x3F) { Preview(); ShInvalidateWindow(w); } }

NTSTATUS ProgramMain(PAPEX_PROGRAM_ARGS Args)
{
    if (Args->FirstRun) {
        LeftF = ExAllocatePoolZero(NonPagedPool, sizeof(FENT) * MAX_FILES, 'yTpA');
        RightF = ExAllocatePoolZero(NonPagedPool, sizeof(FENT) * MAX_FILES, 'yTpA');
        Snap = ExAllocatePoolZero(NonPagedPool, sizeof(*Snap) * MAX_FILES, 'yTpA');
        Ops = ExAllocatePoolZero(NonPagedPool, sizeof(OPN) * MAX_OPS, 'yTpA');
        if (!LeftF || !RightF || !Snap || !Ops) return STATUS_NO_MEMORY;
        Icon = PkIcon(Args, L"SYNCTOY.AIM"); Icon16 = PkIcon(Args, L"SYNCTO16.AIM");
        PkIniPath(Ini, ARRAYSIZE(Ini), L"SYNCTOY.INI");
        LoadPairs();
        if (NPairs) SelPair = 0;
        Win.Title = "SyncToy"; Win.Icon = Icon16;
        RECT wa = ShWorkArea();
        Win.Rect = MakeRect(wa.left + (wa.right - wa.left - 680) / 2, wa.top + (wa.bottom - wa.top - 460) / 2, 680, 460);
        Win.MinW = 600; Win.MinH = 400;
        Win.Paint = Paint; Win.HitTest = HitTest; Win.Click = Click; Win.Wheel = Wheel; Win.Key = Key;
        ShRegisterWindow(&Win);
    }
    ShOpenWindow(&Win);
    ShBringToFront(&Win);
    return STATUS_SUCCESS;
}
