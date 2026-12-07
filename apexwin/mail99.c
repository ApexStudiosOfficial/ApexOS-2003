/*
 * mail99.c - Apex Mail, Apex99's mail program (until Apex Office's own takes over), in the style of
 * the e-mail programs of 1999: a menu bar, big toolbar buttons with their names under them (New Mail,
 * Reply, Reply All, Forward, Delete, Send/Recv, Addresses), the folders on the left (Inbox, Outbox,
 * Sent Items, Deleted Items, Drafts; the unread count in bold), the messages at the top right and the
 * one selected underneath, with its From, To and Subject in a grey band.
 *
 * The mail lives in the user's folder, one text file a message (C:\Users\<you>\Mail\<folder>\*.eml:
 * From:, To:, Subject:, Date: and X-Unread: lines, a blank line, the text). New Message writes one;
 * Send puts it in the Outbox, where it waits until a mail account is set up (Tools > Accounts);
 * Save puts it in Drafts. Delete moves a message to Deleted Items; deleting it there removes it.
 */
#include "shell.h"

SHWINDOW MailWindow, MailComposeWindow;

#define MENU_H   21
#define TOOL_H   48
#define FOLD_W   170
#define HDR_H    20
#define ROW_H    20
#define PREV_HH  60                       /* the preview's header band */
#define STAT_H   22
#define FACE     ShY2kFace                /* the theme's button face (Windows 2000: warm grey) */
#define SHADOW   RGB(128, 128, 128)
#define DARK     RGB(64, 64, 64)
#define MAX_MSG  128

enum { F_INBOX, F_OUTBOX, F_SENT, F_DELETED, F_DRAFTS, F_COUNT };
static const PCSTR FolderNames[F_COUNT] = { "Inbox", "Outbox", "Sent Items", "Deleted Items", "Drafts" };
static const PCWSTR FolderDirs[F_COUNT] = { L"Mail\\Inbox", L"Mail\\Outbox", L"Mail\\Sent Items", L"Mail\\Deleted Items", L"Mail\\Drafts" };

typedef struct {
    WCHAR File[64];
    CHAR From[96], To[160], Subject[128], Date[48];
    PCHAR Body;
    BOOLEAN Unread;
    LARGE_INTEGER Time;
} MSG;
static MSG *Msgs;
static ULONG MsgCount, Unread[F_COUNT];
static int Folder = F_INBOX, MsgSel = -1, MsgScroll;
static CHAR Status[128];

enum { ML_MENU = EL_FIRST, ML_NEW = 20, ML_REPLY, ML_REPLYALL, ML_FWD, ML_DELETE, ML_SENDRECV, ML_ADDR, ML_FOLDER = 40, ML_MSG = 60 };
enum { MC_NEW = 1, MC_REPLY, MC_REPLYALL, MC_FWD, MC_DELETE, MC_SENDRECV, MC_CLOSE, MC_MARKREAD, MC_MARKUNREAD, MC_ACCOUNTS, MC_ABOUT, MC_FOLDER = 20 };
static const PCSTR MbNames[6] = { "File", "Edit", "View", "Tools", "Message", "Help" };

/* ------------------------------------------------------------ the mail files */
static BOOLEAN FolderPath(int F, PWCHAR Out, ULONG Chars)
{
    WCHAR tmp[260];
    if (!ShGetUserFolder(L"Mail", tmp, ARRAYSIZE(tmp), TRUE)) return FALSE;
    return ShGetUserFolder(FolderDirs[F], Out, Chars, TRUE);
}

static VOID Header(PCSTR Text, PCSTR Name, PCHAR Out, ULONG Size)
{
    Out[0] = 0;
    SIZE_T nl = strlen(Name);
    for (PCSTR p = Text; *p && !(p[0] == '\n' && (p == Text || p[-1] == '\n')); ) {
        if (!_strnicmp(p, Name, nl) && p[nl] == ':') {
            p += nl + 1;
            while (*p == ' ') p++;
            ULONG n = 0;
            while (*p && *p != '\r' && *p != '\n' && n + 1 < Size) Out[n++] = *p++;
            Out[n] = 0;
            return;
        }
        while (*p && *p != '\n') p++;
        if (*p) p++;
        if (*p == '\r' || *p == '\n') break;
    }
}

static VOID FreeMsgs(VOID) { for (ULONG i = 0; i < MsgCount; i++) if (Msgs[i].Body) ExFreePool(Msgs[i].Body); MsgCount = 0; }

static NTSTATUS WriteMsg(int F, PCWSTR File, PCSTR From, PCSTR To, PCSTR Subject, PCSTR Date, BOOLEAN UnreadFlag, PCSTR Body)
{
    WCHAR dir[260], path[300];
    if (!FolderPath(F, dir, ARRAYSIZE(dir))) return STATUS_OBJECT_PATH_NOT_FOUND;
    ShJoinPath(path, ARRAYSIZE(path), dir, File);
    SIZE_T n = strlen(Body) + 600;
    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, n, 'liaM');
    if (!t) return STATUS_INSUFFICIENT_RESOURCES;
    int len = _snprintf(t, n, "From: %s\r\nTo: %s\r\nSubject: %s\r\nDate: %s\r\nX-Unread: %u\r\n\r\n%s", From, To, Subject, Date, UnreadFlag ? 1 : 0, Body);
    NTSTATUS st = IoWriteWholeFile(path, t, (ULONG)MAX(len, 0));
    ExFreePool(t);
    return st;
}

static VOID NewFileName(PWCHAR Out, ULONG Chars)
{
    static ULONG seq;
    LARGE_INTEGER now;
    KeQuerySystemTime(&now);
    _snwprintf(Out, Chars, L"M%08X%04X.eml", (ULONG)(now.QuadPart / 10000000), (seq++) & 0xFFFF);
}

static VOID NowText(PCHAR Out, ULONG Size) { LARGE_INTEGER now; KeQuerySystemTime(&now); ShFormatTime(Out, Size, now); }

static VOID CountUnread(VOID);
static VOID LoadFolder(VOID)
{
    FreeMsgs();
    if (!Msgs) Msgs = ExAllocatePoolZero(NonPagedPool, sizeof(MSG) * MAX_MSG, 'liaM');
    if (!Msgs) return;
    WCHAR dir[260];
    if (!FolderPath(Folder, dir, ARRAYSIZE(dir))) return;
    HANDLE h;
    if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) return;
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 8192, 'liaM');
    BOOLEAN restart = TRUE;
    ULONG got;
    while (buf && MsgCount < MAX_MSG && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 8192, FALSE, restart, &got))) {
        restart = FALSE;
        PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
        for (;;) {
            ULONG n = MIN(d->FileNameLength / 2, 63u);
            if (!(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n > 4 && MsgCount < MAX_MSG) {
                MSG *m = &Msgs[MsgCount];
                memset(m, 0, sizeof(*m));
                memcpy(m->File, d->FileName, n * 2);
                m->File[n] = 0;
                m->Time = d->LastWriteTime;
                WCHAR path[300];
                ShJoinPath(path, ARRAYSIZE(path), dir, m->File);
                PVOID data;
                ULONG size;
                if (NT_SUCCESS(IoReadWholeFile(path, &data, &size))) {
                    PCHAR t = ExAllocatePoolWithTag(NonPagedPool, size + 1, 'liaM');
                    if (t) {
                        memcpy(t, data, size);
                        t[size] = 0;
                        Header(t, "From", m->From, sizeof(m->From));
                        Header(t, "To", m->To, sizeof(m->To));
                        Header(t, "Subject", m->Subject, sizeof(m->Subject));
                        Header(t, "Date", m->Date, sizeof(m->Date));
                        CHAR u[8];
                        Header(t, "X-Unread", u, sizeof(u));
                        m->Unread = u[0] == '1';
                        PCHAR body = strstr(t, "\r\n\r\n");
                        body = body ? body + 4 : (body = strstr(t, "\n\n")) ? body + 2 : t + size;
                        SIZE_T bl = strlen(body);
                        m->Body = ExAllocatePoolWithTag(NonPagedPool, bl + 1, 'liaM');
                        if (m->Body) { memcpy(m->Body, body, bl + 1); MsgCount++; }
                        ExFreePool(t);
                    }
                    ExFreePool(data);
                }
            }
            if (!d->NextEntryOffset) break;
            d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
        }
    }
    if (buf) ExFreePool(buf);
    ZwClose(h);
    /* newest first */
    for (ULONG i = 1; i < MsgCount; i++)
        for (ULONG j = i; j > 0 && Msgs[j].Time.QuadPart > Msgs[j - 1].Time.QuadPart; j--) { MSG t = Msgs[j]; Msgs[j] = Msgs[j - 1]; Msgs[j - 1] = t; }
    if (MsgSel >= (int)MsgCount) MsgSel = (int)MsgCount - 1;
    CountUnread();
}

/* the bold counts beside the folders: Inbox's unread, Outbox's and Drafts' messages */
static VOID CountUnread(VOID)
{
    int keep = Folder;
    ULONG keepCount = MsgCount;
    (void)keepCount;
    for (int f = 0; f < F_COUNT; f++) {
        Unread[f] = 0;
        if (f == keep) { for (ULONG i = 0; i < MsgCount; i++) if (Msgs[i].Unread || f == F_OUTBOX || f == F_DRAFTS) Unread[f]++; continue; }
        WCHAR dir[260];
        if (!FolderPath(f, dir, ARRAYSIZE(dir))) continue;
        HANDLE h;
        if (!NT_SUCCESS(ZwOpenFile(&h, dir, FILE_DIRECTORY_FILE))) continue;
        PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 4096, 'liaM');
        BOOLEAN restart = TRUE;
        ULONG got;
        while (buf && NT_SUCCESS(ZwQueryDirectoryFile(h, buf, 4096, FALSE, restart, &got))) {
            restart = FALSE;
            PFILE_DIRECTORY_INFORMATION d = (PFILE_DIRECTORY_INFORMATION)buf;
            for (;;) {
                if (!(d->FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    if (f == F_OUTBOX || f == F_DRAFTS) Unread[f]++;
                    else if (f == F_INBOX) {
                        WCHAR path[300], name[64];
                        ULONG n = MIN(d->FileNameLength / 2, 63u);
                        memcpy(name, d->FileName, n * 2); name[n] = 0;
                        ShJoinPath(path, ARRAYSIZE(path), dir, name);
                        PVOID data; ULONG size;
                        if (NT_SUCCESS(IoReadWholeFile(path, &data, &size))) {
                            CHAR t[600];
                            ULONG k = MIN(size, (ULONG)sizeof(t) - 1);
                            memcpy(t, data, k); t[k] = 0;
                            CHAR u[8];
                            Header(t, "X-Unread", u, sizeof(u));
                            if (u[0] == '1') Unread[f]++;
                            ExFreePool(data);
                        }
                    }
                }
                if (!d->NextEntryOffset) break;
                d = (PFILE_DIRECTORY_INFORMATION)((PUCHAR)d + d->NextEntryOffset);
            }
        }
        if (buf) ExFreePool(buf);
        ZwClose(h);
    }
}

/* the first time: a welcome in the Inbox */
static VOID FirstRun(VOID)
{
    WCHAR dir[260], probe[300];
    if (!FolderPath(F_INBOX, dir, ARRAYSIZE(dir))) return;
    WCHAR root[260];
    if (!ShGetUserFolder(L"Mail", root, ARRAYSIZE(root), TRUE)) return;
    ShJoinPath(probe, ARRAYSIZE(probe), root, L"welcome.ok");
    PVOID d; ULONG n;
    if (NT_SUCCESS(IoReadWholeFile(probe, &d, &n))) { ExFreePool(d); return; }
    for (int f = 0; f < F_COUNT; f++) FolderPath(f, dir, ARRAYSIZE(dir));
    CHAR date[48];
    NowText(date, sizeof(date));
    WriteMsg(F_INBOX, L"M00000001.eml", "The Apex Mail Team", ShUserName[0] ? ShUserName : "You", "Welcome to Apex Mail", date, TRUE,
             "Welcome to Apex Mail, the mail program that comes with ApexOS 2003.\r\n\r\n"
             "Your messages are kept in the folders on the left: new mail arrives in the Inbox; what you send waits in the Outbox "
             "and is kept in Sent Items; Deleted Items holds what you delete until you delete it there too; Drafts keeps the "
             "messages you saved to finish later.\r\n\r\n"
             "To write a message, click New Mail. To answer this one, click Reply.\r\n\r\n"
             "To send and receive mail over the Internet, set up your mail account in Tools > Accounts.\r\n\r\n"
             "Enjoy ApexOS 2003!\r\nThe Apex Mail Team");
    IoWriteWholeFile(probe, "1", 1);
}

/* ------------------------------------------------------------ layout */
static RECT MenuRect(RECT c, int i)
{
    LONG x = c.left + 3;
    for (int k = 0; k < i; k++) x += FontMeasure(Apxw.FontUi, MbNames[k]) + 14;
    return MakeRect(x, c.top + 1, FontMeasure(Apxw.FontUi, MbNames[i]) + 14, MENU_H - 2);
}
static const struct { int Id; PCSTR Label; } Tools[] = {
    { ML_NEW, "New Mail" }, { 0, NULL }, { ML_REPLY, "Reply" }, { ML_REPLYALL, "Reply All" }, { ML_FWD, "Forward" }, { 0, NULL },
    { ML_DELETE, "Delete" }, { 0, NULL }, { ML_SENDRECV, "Send/Recv" }, { 0, NULL }, { ML_ADDR, "Addresses" },
};
#define TBW 62
static RECT ToolRect(RECT c, int id)
{
    LONG x = c.left + 4;
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) {
        if (Tools[i].Id == id && id) return MakeRect(x, c.top + MENU_H + 2, TBW, TOOL_H - 4);
        x += Tools[i].Id ? TBW : 8;
    }
    return MakeRect(0, 0, 0, 0);
}
static LONG BodyTop(RECT c) { return c.top + MENU_H + TOOL_H + 24; }
static RECT FolderRect(RECT c) { return (RECT){ c.left + 2, BodyTop(c), c.left + FOLD_W, c.bottom - STAT_H - 2 }; }
static RECT ListRect(RECT c) { LONG t = BodyTop(c); return (RECT){ c.left + FOLD_W + 4, t, c.right - 2, t + (c.bottom - STAT_H - t) * 2 / 5 }; }
static RECT PrevRect(RECT c) { RECT l = ListRect(c); return (RECT){ l.left, l.bottom + 4, l.right, c.bottom - STAT_H - 2 }; }
static RECT FolderItem(RECT c, int f) { RECT r = FolderRect(c); return MakeRect(r.left + 4, r.top + 26 + f * 22, r.right - r.left - 8, 20); }

/* ------------------------------------------------------------ painting */
static VOID Edge(PSURFACE s, RECT r, ULONG Tl, ULONG Br)
{
    GdiFillRect(s, MakeRect(r.left, r.top, r.right - r.left, 1), Tl);
    GdiFillRect(s, MakeRect(r.left, r.top, 1, r.bottom - r.top), Tl);
    GdiFillRect(s, MakeRect(r.left, r.bottom - 1, r.right - r.left, 1), Br);
    GdiFillRect(s, MakeRect(r.right - 1, r.top, 1, r.bottom - r.top), Br);
}
static VOID Sunken(PSURFACE s, RECT r) { Edge(s, r, SHADOW, RGB(255, 255, 255)); Edge(s, InflateRectR(r, -1), DARK, FACE); }

/* an envelope, 20 x 14 at x, y; the toolbar's pictures add to it */
static VOID Envelope(PSURFACE s, LONG x, LONG y, BOOLEAN En)
{
    ULONG k = En ? RGB(0, 0, 0) : SHADOW;
    GdiFillRect(s, MakeRect(x, y, 20, 14), En ? RGB(255, 255, 255) : FACE);
    Edge(s, MakeRect(x, y, 20, 14), k, k);
    for (LONG i = 0; i < 10; i++) { GdiFillRect(s, MakeRect(x + i, y + i * 7 / 10, 1, 1), k); GdiFillRect(s, MakeRect(x + 19 - i, y + i * 7 / 10, 1, 1), k); }
}
static VOID ToolGlyph(PSURFACE s, int id, LONG x, LONG y, BOOLEAN En)
{
    ULONG g = En ? RGB(0, 128, 0) : SHADOW, r = En ? RGB(255, 0, 0) : SHADOW, b = En ? RGB(0, 0, 255) : SHADOW;
    switch (id) {
    case ML_NEW: Envelope(s, x, y + 6, En); for (LONG i = 0; i < 4; i++) { GdiFillRect(s, MakeRect(x + 16 - i, y + 1 + i, 2 * i + 1, 1), En ? RGB(255, 255, 0) : SHADOW); }
        break;
    case ML_REPLY: case ML_REPLYALL: case ML_FWD: {
        Envelope(s, x + 2, y + 6, En);
        BOOLEAN left = id != ML_FWD;
        for (LONG i = 0; i < 5; i++) GdiFillRect(s, MakeRect(left ? x + i : x + 19 - i, y + 4 - i, 1, 2 * i + 1), id == ML_FWD ? b : g);
        GdiFillRect(s, MakeRect(left ? x + 5 : x + 9, y + 2, 10, 3), id == ML_FWD ? b : g);
        if (id == ML_REPLYALL) for (LONG i = 0; i < 4; i++) GdiFillRect(s, MakeRect(x + 4 + i, y + 7 - i, 1, 2 * i + 1), g);
        break;
    }
    case ML_DELETE: for (LONG i = 0; i < 14; i++) { GdiFillRect(s, MakeRect(x + 3 + i, y + 3 + i, 3, 2), r); GdiFillRect(s, MakeRect(x + 16 - i, y + 3 + i, 3, 2), r); } break;
    case ML_SENDRECV: Envelope(s, x, y + 6, En); GdiFillRect(s, MakeRect(x + 4, y + 1, 12, 2), g); for (LONG i = 0; i < 3; i++) GdiFillRect(s, MakeRect(x + 15 + i, y - 1 + i, 1, 6 - 2 * i), g); break;
    case ML_ADDR:                                              /* a book with a person */
        GdiFillRect(s, MakeRect(x + 3, y + 1, 15, 19), En ? RGB(128, 0, 0) : SHADOW);
        GdiFillRect(s, MakeRect(x + 5, y + 3, 11, 15), En ? RGB(255, 255, 255) : FACE);
        if (En) { GdiRoundRect(s, MakeRect(x + 8, y + 5, 5, 5), 2, RGB(0, 0, 128), RGB(0, 0, 128)); GdiFillRect(s, MakeRect(x + 7, y + 11, 7, 5), RGB(0, 0, 128)); }
        break;
    }
}

static BOOLEAN ToolEnabled(int id)
{
    BOOLEAN sel = MsgSel >= 0 && (ULONG)MsgSel < MsgCount;
    if (id == ML_REPLY || id == ML_REPLYALL || id == ML_FWD || id == ML_DELETE) return sel;
    return TRUE;
}

static VOID Paint(PSHWINDOW w, PSURFACE s, RECT c)
{
    if (!Msgs) { FirstRun(); LoadFolder(); }
    GdiFillRect(s, c, FACE);
    for (int i = 0; i < 6; i++) {
        RECT m = MenuRect(c, i);
        if (w->Pressed == ML_MENU + i) Edge(s, m, SHADOW, RGB(255, 255, 255));
        else if (w->Hot == ML_MENU + i) Edge(s, m, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, m.left + 7, m.top + 14, MbNames[i], RGB(0, 0, 0));
        GdiFillRect(s, MakeRect(m.left + 7, m.top + 16, FontMeasure(Apxw.FontUi, (CHAR[]){ MbNames[i][0], 0 }), 1), RGB(0, 0, 0));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H - 1, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H, c.right - c.left, 1), RGB(255, 255, 255));
    LONG x = c.left + 4;
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) {
        int id = Tools[i].Id;
        if (!id) { GdiFillRect(s, MakeRect(x + 3, c.top + MENU_H + 6, 1, TOOL_H - 12), SHADOW); GdiFillRect(s, MakeRect(x + 4, c.top + MENU_H + 6, 1, TOOL_H - 12), RGB(255, 255, 255)); x += 8; continue; }
        x += TBW;
        RECT r = ToolRect(c, id);
        BOOLEAN en = ToolEnabled(id), down = en && w->Pressed == id;
        if (down) Edge(s, r, SHADOW, RGB(255, 255, 255)); else if (en && w->Hot == id) Edge(s, r, RGB(255, 255, 255), SHADOW);
        ToolGlyph(s, id, (r.left + r.right) / 2 - 10 + down, r.top + 3 + down, en);
        LONG tw = FontMeasure(Apxw.FontUi, Tools[i].Label), tx = (r.left + r.right) / 2 - tw / 2 + down;
        if (!en) FontDraw(s, Apxw.FontUi, tx + 1, r.bottom - 5, Tools[i].Label, RGB(255, 255, 255));
        FontDraw(s, Apxw.FontUi, tx, r.bottom - 6 + down, Tools[i].Label, en ? RGB(0, 0, 0) : SHADOW);
    }
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TOOL_H - 2, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + MENU_H + TOOL_H - 1, c.right - c.left, 1), RGB(255, 255, 255));
    /* the folder's name in a dark band, as the programs of the time had it */
    RECT band = MakeRect(c.left + 2, c.top + MENU_H + TOOL_H + 1, c.right - c.left - 4, 21);
    GdiFillRect(s, band, SHADOW);
    FontDraw(s, Apxw.FontUiBold, band.left + 8, band.top + 15, FolderNames[Folder], RGB(255, 255, 255));
    /* the folders */
    RECT fr = FolderRect(c);
    GdiFillRect(s, fr, RGB(255, 255, 255));
    Sunken(s, fr);
    FontDraw(s, Apxw.FontUi, fr.left + 6, fr.top + 16, "Folders", RGB(0, 0, 0));
    GdiFillRect(s, MakeRect(fr.left + 2, fr.top + 21, fr.right - fr.left - 4, 1), SHADOW);
    for (int f = 0; f < F_COUNT; f++) {
        RECT r = FolderItem(c, f);
        if (ShIcons.Folder16) GdiDrawImage(s, ShIcons.Folder16, r.left + 12, r.top + 2, 255);
        CHAR t[48];
        if (Unread[f]) _snprintf(t, sizeof(t), "%s (%u)", FolderNames[f], Unread[f]); else strcpy(t, FolderNames[f]);
        PAPXFONT font = Unread[f] ? Apxw.FontUiBold : Apxw.FontUi;
        LONG tw = FontMeasure(font, t);
        if (f == Folder) GdiFillRect(s, MakeRect(r.left + 31, r.top + 1, tw + 4, 18), ShY2kHot);
        FontDraw(s, font, r.left + 33, r.top + 14, t, f == Folder ? RGB(255, 255, 255) : RGB(0, 0, 0));
    }
    /* the messages: From, Subject, Received */
    RECT lr = ListRect(c);
    GdiFillRect(s, lr, RGB(255, 255, 255));
    Sunken(s, lr);
    LONG xf = lr.left + 2, xs = lr.left + 2 + (lr.right - lr.left) * 30 / 100, xd = lr.right - 150;
    LONG cuts[4] = { xf, xs, xd, lr.right - 2 };
    static const PCSTR heads[3] = { "From", "Subject", "Received" };
    for (int k = 0; k < 3; k++) {
        RECT h = MakeRect(cuts[k], lr.top + 2, cuts[k + 1] - cuts[k], HDR_H);
        GdiFillRect(s, h, FACE);
        Edge(s, h, RGB(255, 255, 255), SHADOW);
        FontDraw(s, Apxw.FontUi, h.left + 6, h.top + 14, Folder == F_OUTBOX || Folder == F_SENT || Folder == F_DRAFTS ? (k == 0 ? "To" : k == 2 ? "Sent" : heads[k]) : heads[k], RGB(0, 0, 0));
    }
    RECT clip = s->Clip, lc;
    IntersectRect(&lc, &clip, &(RECT){ lr.left + 2, lr.top + 2 + HDR_H, lr.right - 2, lr.bottom - 2 });
    GdiSetClip(s, &lc);
    for (ULONG i = (ULONG)MsgScroll; i < MsgCount; i++) {
        LONG y = lr.top + 2 + HDR_H + ((LONG)i - MsgScroll) * ROW_H;
        if (y > lr.bottom) break;
        MSG *m = &Msgs[i];
        BOOLEAN sel = (int)i == MsgSel;
        if (sel) GdiFillRect(s, MakeRect(lr.left + 2, y, lr.right - lr.left - 4, ROW_H), ShY2kHot);
        ULONG ink = sel ? RGB(255, 255, 255) : RGB(0, 0, 0);
        PAPXFONT font = m->Unread ? Apxw.FontUiBold : Apxw.FontUi;
        /* the little envelope: closed (unread) or open */
        Edge(s, MakeRect(xf + 4, y + 5, 14, 10), ink, ink);
        if (m->Unread) for (LONG k = 0; k < 7; k++) { GdiFillRect(s, MakeRect(xf + 4 + k, y + 5 + k / 2, 1, 1), ink); GdiFillRect(s, MakeRect(xf + 17 - k, y + 5 + k / 2, 1, 1), ink); }
        else { GdiFillRect(s, MakeRect(xf + 4, y + 3, 14, 1), ink); }
        FontDrawFit(s, font, xf + 24, y + 14, Folder == F_OUTBOX || Folder == F_SENT || Folder == F_DRAFTS ? m->To : m->From, ink, xs - xf - 30);
        FontDrawFit(s, font, xs + 6, y + 14, m->Subject[0] ? m->Subject : "(no subject)", ink, xd - xs - 12);
        FontDrawFit(s, font, xd + 6, y + 14, m->Date, ink, lr.right - xd - 12);
    }
    if (!MsgCount) FontDraw(s, Apxw.FontUi, lr.left + 30, lr.top + HDR_H + 24, "There are no items in this view.", SHADOW);
    GdiSetClip(s, &clip);
    /* the preview: a grey band with From, To and Subject, then the text */
    RECT pr = PrevRect(c);
    GdiFillRect(s, pr, RGB(255, 255, 255));
    Sunken(s, pr);
    if (MsgSel >= 0 && (ULONG)MsgSel < MsgCount) {
        MSG *m = &Msgs[MsgSel];
        RECT hb = MakeRect(pr.left + 2, pr.top + 2, pr.right - pr.left - 4, PREV_HH);
        GdiFillRect(s, hb, FACE);
        GdiFillRect(s, MakeRect(hb.left, hb.bottom - 1, hb.right - hb.left, 1), SHADOW);
        FontDraw(s, Apxw.FontUiBold, hb.left + 8, hb.top + 16, "From:", RGB(0, 0, 0));
        FontDrawFit(s, Apxw.FontUi, hb.left + 64, hb.top + 16, m->From, RGB(0, 0, 0), hb.right - hb.left - 72);
        FontDraw(s, Apxw.FontUiBold, hb.left + 8, hb.top + 34, "To:", RGB(0, 0, 0));
        FontDrawFit(s, Apxw.FontUi, hb.left + 64, hb.top + 34, m->To, RGB(0, 0, 0), hb.right - hb.left - 72);
        FontDraw(s, Apxw.FontUiBold, hb.left + 8, hb.top + 52, "Subject:", RGB(0, 0, 0));
        FontDrawFit(s, Apxw.FontUi, hb.left + 64, hb.top + 52, m->Subject, RGB(0, 0, 0), hb.right - hb.left - 72);
        RECT pc;
        IntersectRect(&pc, &clip, &(RECT){ pr.left + 2, hb.bottom, pr.right - 2, pr.bottom - 2 });
        GdiSetClip(s, &pc);
        /* the text, line by line (blank lines kept) */
        LONG y = hb.bottom + 18;
        CHAR line[512];
        for (PCSTR p = m->Body; *p && y < pr.bottom + 20; ) {
            ULONG n = 0;
            while (p[n] && p[n] != '\n' && n + 1 < sizeof(line)) { line[n] = p[n]; n++; }
            line[n] = 0;
            if (n && line[n - 1] == '\r') line[n - 1] = 0;
            y = line[0] ? ShDrawWrapped(s, Apxw.FontUi, pr.left + 10, y, pr.right - pr.left - 24, line, RGB(0, 0, 0), 40) : y + 16;
            p += n;
            if (*p == '\n') p++;
        }
        GdiSetClip(s, &clip);
    }
    /* the status bar */
    RECT sb = MakeRect(c.left, c.bottom - STAT_H, c.right - c.left, STAT_H);
    RECT p1 = MakeRect(sb.left + 2, sb.top + 3, sb.right - sb.left - 162, STAT_H - 5), p2 = MakeRect(p1.right + 2, p1.top, 156, p1.bottom - p1.top);
    Edge(s, p1, SHADOW, RGB(255, 255, 255)); Edge(s, p2, SHADOW, RGB(255, 255, 255));
    CHAR t[96];
    if (Status[0]) strcpy(t, Status);
    else _snprintf(t, sizeof(t), "%u message(s), %u unread", MsgCount, Folder == F_INBOX ? Unread[F_INBOX] : 0);
    FontDrawFit(s, Apxw.FontUi, p1.left + 5, p1.top + 13, t, RGB(0, 0, 0), p1.right - p1.left - 10);
    FontDraw(s, Apxw.FontUi, p2.left + 5, p2.top + 13, "Working Offline", RGB(0, 0, 0));
}

/* ------------------------------------------------------------ input */
static int HitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 6; i++) { r = MenuRect(c, i); if (PtInRect(&r, x, y)) return ML_MENU + i; }
    for (ULONG i = 0; i < ARRAYSIZE(Tools); i++) if (Tools[i].Id) { r = ToolRect(c, Tools[i].Id); if (PtInRect(&r, x, y)) return ToolEnabled(Tools[i].Id) ? Tools[i].Id : 0; }
    for (int f = 0; f < F_COUNT; f++) { r = FolderItem(c, f); if (PtInRect(&r, x, y)) return ML_FOLDER + f; }
    RECT lr = ListRect(c);
    if (PtInRect(&lr, x, y) && y > lr.top + 2 + HDR_H) {
        LONG i = MsgScroll + (y - lr.top - 2 - HDR_H) / ROW_H;
        if (i >= 0 && (ULONG)i < MsgCount) return ML_MSG + (int)i;
    }
    return 0;
}

static VOID ComposeOpen(PCSTR To, PCSTR Subject, PCSTR Body);

static VOID MarkRead(int i, BOOLEAN Read)
{
    if (i < 0 || (ULONG)i >= MsgCount || Msgs[i].Unread == !Read) return;
    MSG *m = &Msgs[i];
    m->Unread = !Read;
    WriteMsg(Folder, m->File, m->From, m->To, m->Subject, m->Date, m->Unread, m->Body);
    CountUnread();
}

static VOID Reply(int Kind)
{
    if (MsgSel < 0 || (ULONG)MsgSel >= MsgCount) return;
    MSG *m = &Msgs[MsgSel];
    CHAR subj[160], to[200];
    PCHAR body = ExAllocatePoolWithTag(NonPagedPool, strlen(m->Body) + 600, 'liaM');
    if (!body) return;
    _snprintf(subj, sizeof(subj), "%s%s", Kind == ML_FWD ? "Fw: " : "Re: ", m->Subject);
    if (Kind == ML_REPLY) strcpy(to, m->From);
    else if (Kind == ML_REPLYALL) _snprintf(to, sizeof(to), "%s; %s", m->From, m->To);
    else to[0] = 0;
    _snprintf(body, strlen(m->Body) + 600, "\r\n\r\n----- Original Message -----\r\nFrom: %s\r\nTo: %s\r\nSent: %s\r\nSubject: %s\r\n\r\n%s", m->From, m->To, m->Date, m->Subject, m->Body);
    ComposeOpen(to, subj, body);
    ExFreePool(body);
}

static VOID DeleteSel(VOID)
{
    if (MsgSel < 0 || (ULONG)MsgSel >= MsgCount) return;
    MSG *m = &Msgs[MsgSel];
    WCHAR dir[260], path[300];
    if (!FolderPath(Folder, dir, ARRAYSIZE(dir))) return;
    ShJoinPath(path, ARRAYSIZE(path), dir, m->File);
    if (Folder != F_DELETED) WriteMsg(F_DELETED, m->File, m->From, m->To, m->Subject, m->Date, FALSE, m->Body);
    ZwDeleteFile(path);
    LoadFolder();
}

static VOID SendRecv(PSHWINDOW w)
{
    static PCSTR const ok[] = { "OK" };
    WCHAR dir[260];
    FolderPath(F_OUTBOX, dir, ARRAYSIZE(dir));
    ShMessageBox(w, "Apex Mail", "Apex Mail could not send or receive mail because no mail account is set up.\n\n"
                 "Messages you send wait in the Outbox. To set up an account, click Tools, and then click Accounts.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
    strcpy(Status, "No mail account: working offline.");
}

static VOID Command(PSHWINDOW w, int Cmd)
{
    static PCSTR const ok[] = { "OK" };
    if (Cmd >= MC_FOLDER && Cmd < MC_FOLDER + F_COUNT) { Folder = Cmd - MC_FOLDER; MsgSel = -1; MsgScroll = 0; LoadFolder(); ShInvalidateWindow(w); return; }
    switch (Cmd) {
    case MC_NEW: ComposeOpen("", "", ""); return;
    case MC_REPLY: Reply(ML_REPLY); return;
    case MC_REPLYALL: Reply(ML_REPLYALL); return;
    case MC_FWD: Reply(ML_FWD); return;
    case MC_DELETE: DeleteSel(); break;
    case MC_SENDRECV: SendRecv(w); break;
    case MC_CLOSE: ShRequestClose(w); return;
    case MC_MARKREAD: MarkRead(MsgSel, TRUE); break;
    case MC_MARKUNREAD: MarkRead(MsgSel, FALSE); break;
    case MC_ACCOUNTS:
        ShMessageBox(w, "Internet Accounts", "Apex Mail keeps your messages on this computer for now. Internet mail accounts (POP3 and SMTP) "
                     "come with the next version of Apex Office.", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL);
        return;
    case MC_ABOUT: ShMessageBox(w, "About Apex Mail", "Apex Mail\nfor ApexOS 2003\n\nCopyright (C) 1999 ApexSoft", MB_ICON_INFO, ok, 1, 0, 0, NULL, NULL); return;
    }
    ShInvalidateWindow(w);
}

static VOID Click(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(x); UNREFERENCED_PARAMETER(y);
    Status[0] = 0;
    RECT c = ShClientRect(w);
    if (id >= ML_MENU && id < ML_MENU + 6) {
        static SH_MENU_ITEM m[10], fold[F_COUNT];
        ULONG n = 0;
        BOOLEAN sel = MsgSel >= 0 && (ULONG)MsgSel < MsgCount;
        for (int f = 0; f < F_COUNT; f++) fold[f] = (SH_MENU_ITEM){ FolderNames[f], MC_FOLDER + f, FALSE, Folder == f, .Radio = TRUE };
        switch (id - ML_MENU) {
        case 0: m[n++] = (SH_MENU_ITEM){ "New Mail Message\tCtrl+N", MC_NEW }; m[n++] = (SH_MENU_ITEM){ NULL, 0 }; m[n++] = (SH_MENU_ITEM){ "Exit", MC_CLOSE }; break;
        case 1:
            m[n++] = (SH_MENU_ITEM){ "Delete\tDel", MC_DELETE, !sel };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Mark as Read", MC_MARKREAD, !sel };
            m[n++] = (SH_MENU_ITEM){ "Mark as Unread", MC_MARKUNREAD, !sel };
            break;
        case 2: m[n++] = (SH_MENU_ITEM){ "Go to Folder", 0, .Sub = fold, .SubCount = F_COUNT }; break;
        case 3: m[n++] = (SH_MENU_ITEM){ "Send and Receive", MC_SENDRECV }; m[n++] = (SH_MENU_ITEM){ NULL, 0 }; m[n++] = (SH_MENU_ITEM){ "Accounts...", MC_ACCOUNTS }; break;
        case 4:
            m[n++] = (SH_MENU_ITEM){ "New Message", MC_NEW };
            m[n++] = (SH_MENU_ITEM){ NULL, 0 };
            m[n++] = (SH_MENU_ITEM){ "Reply to Sender\tCtrl+R", MC_REPLY, !sel };
            m[n++] = (SH_MENU_ITEM){ "Reply to All", MC_REPLYALL, !sel };
            m[n++] = (SH_MENU_ITEM){ "Forward\tCtrl+F", MC_FWD, !sel };
            break;
        default: m[n++] = (SH_MENU_ITEM){ "About Apex Mail", MC_ABOUT }; break;
        }
        RECT r = MenuRect(c, id - ML_MENU);
        ShShowPopupMenu(w, m, n, r.left, r.bottom + 1);
        return;
    }
    switch (id) {
    case ML_NEW: Command(w, MC_NEW); return;
    case ML_REPLY: Command(w, MC_REPLY); return;
    case ML_REPLYALL: Command(w, MC_REPLYALL); return;
    case ML_FWD: Command(w, MC_FWD); return;
    case ML_DELETE: Command(w, MC_DELETE); return;
    case ML_SENDRECV: Command(w, MC_SENDRECV); return;
    case ML_ADDR: strcpy(Status, "The Address Book is empty."); break;
    default:
        if (id >= ML_FOLDER && id < ML_FOLDER + F_COUNT) { Command(w, MC_FOLDER + id - ML_FOLDER); return; }
        if (id >= ML_MSG && id < ML_MSG + MAX_MSG) {
            MsgSel = id - ML_MSG;
            MarkRead(MsgSel, TRUE);
            if (Dbl && Folder == F_DRAFTS) { MSG *m = &Msgs[MsgSel]; ComposeOpen(m->To, m->Subject, m->Body); return; }
        }
    }
    ShInvalidateWindow(w);
}

static VOID Key(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Ctrl && k->Code == 0x31) { Command(w, MC_NEW); return; }        /* Ctrl+N */
    if (k->Ctrl && k->Code == 0x13) { Command(w, MC_REPLY); return; }      /* Ctrl+R */
    if (k->Ctrl && k->Code == 0x21) { Command(w, MC_FWD); return; }        /* Ctrl+F */
    if (k->E0 && k->Code == 0x53) { Command(w, MC_DELETE); return; }
    if (k->E0 && (k->Code == 0x48 || k->Code == 0x50) && MsgCount) {
        MsgSel = CLAMP(MsgSel + (k->Code == 0x50 ? 1 : -1), 0, (int)MsgCount - 1);
        MarkRead(MsgSel, TRUE);
        ShInvalidateWindow(w);
    }
}

static VOID Wheel(PSHWINDOW w, LONG Delta)
{
    MsgScroll = CLAMP(MsgScroll - Delta / 40, 0, MAX(0, (LONG)MsgCount - 3));
    ShInvalidateWindow(w);
}

static VOID Opened(PSHWINDOW w) { UNREFERENCED_PARAMETER(w); FirstRun(); LoadFolder(); }

/* ------------------------------------------------------------ New Message */
enum { CP_SEND = EL_FIRST, CP_SAVE, CP_CANCEL, CP_TO, CP_SUBJ, CP_BODY };
static SH_EDIT CpTo, CpSubj;
static CHAR CpBody[8192];
static ULONG CpLen;
static int CpFocus = CP_TO;

static RECT CpBtn(RECT c, int i) { return MakeRect(c.left + 6 + i * 70, c.top + 4, 64, 44); }
static RECT CpField(RECT c, int i) { return MakeRect(c.left + 80, c.top + 58 + i * 28, c.right - c.left - 88, 22); }
static RECT CpBodyRect(RECT c) { return (RECT){ c.left + 4, c.top + 118, c.right - 4, c.bottom - 4 }; }

static VOID CpPaint(PSHWINDOW w, PSURFACE s, RECT c)
{
    GdiFillRect(s, c, FACE);
    static const PCSTR names[3] = { "Send", "Save", "Cancel" };
    for (int i = 0; i < 3; i++) {
        RECT r = CpBtn(c, i);
        if (w->Pressed == CP_SEND + i) Edge(s, r, SHADOW, RGB(255, 255, 255)); else if (w->Hot == CP_SEND + i) Edge(s, r, RGB(255, 255, 255), SHADOW);
        if (i == 0) ToolGlyph(s, ML_SENDRECV, r.left + 22, r.top + 4, TRUE);
        else if (i == 1) { GdiFillRect(s, MakeRect(r.left + 23, r.top + 5, 18, 18), RGB(0, 0, 128)); GdiFillRect(s, MakeRect(r.left + 27, r.top + 5, 10, 7), RGB(255, 255, 255)); }
        else for (LONG k = 0; k < 14; k++) { GdiFillRect(s, MakeRect(r.left + 25 + k, r.top + 6 + k, 2, 2), RGB(255, 0, 0)); GdiFillRect(s, MakeRect(r.left + 38 - k, r.top + 6 + k, 2, 2), RGB(255, 0, 0)); }
        FontDraw(s, Apxw.FontUi, (r.left + r.right) / 2 - FontMeasure(Apxw.FontUi, names[i]) / 2, r.bottom - 6, names[i], RGB(0, 0, 0));
    }
    GdiFillRect(s, MakeRect(c.left, c.top + 51, c.right - c.left, 1), SHADOW);
    GdiFillRect(s, MakeRect(c.left, c.top + 52, c.right - c.left, 1), RGB(255, 255, 255));
    FontDraw(s, Apxw.FontUi, c.left + 12, CpField(c, 0).top + 15, "To:", RGB(0, 0, 0));
    FontDraw(s, Apxw.FontUi, c.left + 12, CpField(c, 1).top + 15, "Subject:", RGB(0, 0, 0));
    ShEditPaint(s, CpField(c, 0), &CpTo, ShIsActive(w) && CpFocus == CP_TO, TRUE);
    ShEditPaint(s, CpField(c, 1), &CpSubj, ShIsActive(w) && CpFocus == CP_SUBJ, TRUE);
    RECT b = CpBodyRect(c);
    GdiFillRect(s, b, RGB(255, 255, 255));
    Sunken(s, b);
    RECT clip = s->Clip, bc;
    RECT bi = InflateRectR(b, -2);
    IntersectRect(&bc, &clip, &bi);
    GdiSetClip(s, &bc);
    /* the text, wrapped; the caret at the end */
    LONG y = b.top + 18, x = b.left + 8;
    CHAR line[512];
    PCSTR p = CpBody;
    for (;;) {
        ULONG n = 0;
        while (p[n] && p[n] != '\n' && n + 1 < sizeof(line)) { line[n] = p[n]; n++; }
        line[n] = 0;
        if (n && line[n - 1] == '\r') line[--n] = 0;
        LONG ny = n ? ShDrawWrapped(s, Apxw.FontUi, x, y, b.right - b.left - 20, line, RGB(0, 0, 0), 60) : y + 16;
        p += n;
        if (*p == '\r') p++;
        if (*p != '\n') {                                   /* the last line: the caret after it */
            if (ShIsActive(w) && CpFocus == CP_BODY) {
                LONG lastW = n ? FontMeasure(Apxw.FontUi, line) % MAX(1, b.right - b.left - 20) : 0;
                GdiFillRect(s, MakeRect(x + lastW + 1, (n ? ny - 16 : y) - 12, 1, 15), RGB(0, 0, 0));
            }
            break;
        }
        p++;
        y = ny;
    }
    GdiSetClip(s, &clip);
}

static int CpHitTest(PSHWINDOW w, LONG x, LONG y, RECT c)
{
    UNREFERENCED_PARAMETER(w);
    RECT r;
    for (int i = 0; i < 3; i++) { r = CpBtn(c, i); if (PtInRect(&r, x, y)) return CP_SEND + i; }
    r = CpField(c, 0); if (PtInRect(&r, x, y)) return CP_TO;
    r = CpField(c, 1); if (PtInRect(&r, x, y)) return CP_SUBJ;
    r = CpBodyRect(c); if (PtInRect(&r, x, y)) return CP_BODY;
    return 0;
}

static VOID CpStore(int F)
{
    WCHAR file[64];
    NewFileName(file, ARRAYSIZE(file));
    CHAR date[48], from[96];
    NowText(date, sizeof(date));
    _snprintf(from, sizeof(from), "%s", ShUserName[0] ? ShUserName : "Me");
    WriteMsg(F, file, from, CpTo.Text, CpSubj.Text, date, FALSE, CpBody);
    if (MailWindow.Open) { LoadFolder(); ShInvalidateWindow(&MailWindow); }
}

static VOID CpClick(PSHWINDOW w, int id, LONG x, LONG y, BOOLEAN Dbl)
{
    UNREFERENCED_PARAMETER(y); UNREFERENCED_PARAMETER(Dbl);
    RECT c = ShClientRect(w);
    static PCSTR const ok[] = { "OK" };
    switch (id) {
    case CP_SEND:
        if (!CpTo.Text[0]) { ShMessageBox(w, "Apex Mail", "There must be at least one name in the To box.", MB_ICON_WARNING, ok, 1, 0, 0, NULL, NULL); return; }
        CpStore(F_OUTBOX);
        strcpy(Status, "The message is in the Outbox. It is sent when a mail account is set up.");
        ShCloseWindow(w);
        return;
    case CP_SAVE: CpStore(F_DRAFTS); strcpy(Status, "The message was saved in Drafts."); ShCloseWindow(w); return;
    case CP_CANCEL: ShCloseWindow(w); return;
    case CP_TO: CpFocus = CP_TO; ShEditClick(&CpTo, CpField(c, 0), x); break;
    case CP_SUBJ: CpFocus = CP_SUBJ; ShEditClick(&CpSubj, CpField(c, 1), x); break;
    case CP_BODY: CpFocus = CP_BODY; break;
    }
    ShInvalidateWindow(w);
}

static VOID CpKey(PSHWINDOW w, PKEY_EVENT k)
{
    if (k->Code == 0x0F && !k->E0) { CpFocus = CpFocus == CP_TO ? CP_SUBJ : CpFocus == CP_SUBJ ? CP_BODY : CP_TO; ShInvalidateWindow(w); return; }   /* Tab */
    if (CpFocus == CP_TO) ShEditKey(&CpTo, k);
    else if (CpFocus == CP_SUBJ) { if (k->Code == 0x1C) CpFocus = CP_BODY; else ShEditKey(&CpSubj, k); }
    else {
        if (k->Ch == '\b') { if (CpLen) { CpLen--; if (CpLen && CpBody[CpLen] == '\n' && CpBody[CpLen - 1] == '\r') CpLen--; CpBody[CpLen] = 0; } }
        else if (k->Code == 0x1C && CpLen + 2 < sizeof(CpBody)) { CpBody[CpLen++] = '\r'; CpBody[CpLen++] = '\n'; CpBody[CpLen] = 0; }
        else if (k->Ch >= 32 && k->Ch < 127 && CpLen + 1 < sizeof(CpBody)) { CpBody[CpLen++] = k->Ch; CpBody[CpLen] = 0; }
    }
    ShInvalidateWindow(w);
}

static CHAR CpTitle[160];
static VOID ComposeOpen(PCSTR To, PCSTR Subject, PCSTR Body)
{
    ShEditSet(&CpTo, To, FALSE);
    ShEditSet(&CpSubj, Subject, FALSE);
    strncpy(CpBody, Body, sizeof(CpBody) - 1);
    CpBody[sizeof(CpBody) - 1] = 0;
    CpLen = (ULONG)strlen(CpBody);
    CpFocus = To[0] ? CP_BODY : CP_TO;
    _snprintf(CpTitle, sizeof(CpTitle), "%s", Subject[0] ? Subject : "New Message");
    MailComposeWindow.Title = CpTitle;
    ShOpenWindow(&MailComposeWindow);
    ShBringToFront(&MailComposeWindow);
    ShInvalidateWindow(&MailComposeWindow);
}

VOID MailInitialize(VOID)
{
    SHWINDOW *w = &MailWindow;
    w->Title = "Inbox - Apex Mail";
    w->Icon = ShIcons.Mail16;
    w->Rect = MakeRect(110, 50, 760 + 2 * FRAME, 520 + TITLE_H + FRAME);
    w->MinW = 600;
    w->MinH = 400;
    w->Paint = Paint;
    w->HitTest = HitTest;
    w->Click = Click;
    w->Key = Key;
    w->Wheel = Wheel;
    w->MenuCommand = Command;
    w->Opened = Opened;
    ShRegisterWindow(w);
    w = &MailComposeWindow;
    w->Title = "New Message";
    w->Icon = ShIcons.Mail16;
    w->Rect = MakeRect(160, 90, 600 + 2 * FRAME, 420 + TITLE_H + FRAME);
    w->MinW = 420;
    w->MinH = 300;
    w->Paint = CpPaint;
    w->HitTest = CpHitTest;
    w->Click = CpClick;
    w->Key = CpKey;
    ShRegisterWindow(w);
}
