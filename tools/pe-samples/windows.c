#include <windows.h>
#include <commctrl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int listening, strokes, checks;
static HINSTANCE self;

static const struct { UINT m; const char *name; } names[] = {
    { WM_NCCREATE, "nccreate" }, { WM_CREATE, "create" }, { WM_NCCALCSIZE, "nccalcsize" }, { WM_GETMINMAXINFO, "minmax" }, { WM_SIZE, "size" }, { WM_MOVE, "move" }, { WM_SHOWWINDOW, "show" },
    { WM_WINDOWPOSCHANGING, "changing" }, { WM_WINDOWPOSCHANGED, "changed" }, { WM_ACTIVATEAPP, "activateapp" }, { WM_NCACTIVATE, "ncactivate" }, { WM_ACTIVATE, "activate" }, { WM_SETFOCUS, "setfocus" },
    { WM_KILLFOCUS, "killfocus" }, { WM_PAINT, "paint" }, { WM_ERASEBKGND, "erase" }, { WM_DESTROY, "destroy" }, { WM_NCDESTROY, "ncdestroy" }, { WM_PARENTNOTIFY, "parentnotify" }, { WM_ENABLE, "enable" },
    { WM_SETTEXT, "settext" }, { WM_GETTEXT, "gettext" }, { WM_CLOSE, "close" }, { WM_COMMAND, "command" }, { WM_NOTIFY, "notify" }, { WM_TIMER, "timer" }, { WM_KEYDOWN, "keydown" }, { WM_KEYUP, "keyup" }, { WM_CHAR, "char" },
    { WM_SYSKEYDOWN, "syskeydown" }, { WM_SYSCHAR, "syschar" }, { WM_CAPTURECHANGED, "capturechanged" }, { WM_STYLECHANGING, "stylechanging" }, { WM_STYLECHANGED, "stylechanged" }, { WM_HSCROLL, "hscroll" }, { WM_VSCROLL, "vscroll" },
    { WM_CANCELMODE, "cancelmode" }, { WM_DESTROYCLIPBOARD, "destroyclipboard" }, { WM_RENDERFORMAT, "renderformat" }, { WM_QUERYOPEN, "queryopen" }, { WM_SYSCOMMAND, "syscommand" }, { WM_INITMENU, "initmenu" }, { WM_USER, "user" },
    { WM_USER + 1, "user1" }, { WM_USER + 2, "user2" }, { WM_USER + 3, "user3" },
    { WM_DRAWITEM, "drawitem" }, { WM_MEASUREITEM, "measureitem" }, { WM_DELETEITEM, "deleteitem" }, { WM_COMPAREITEM, "compareitem" }, { WM_INITDIALOG, "initdialog" }, { WM_SETFONT, "setfont" }, { WM_GETDLGCODE, "getdlgcode" },
};

static const char *name_of(UINT m) {
    unsigned i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (names[i].m == m) return names[i].name;
    return 0;
}

static void part(const char *name) {
    printf("== %s\n", name);
    fflush(stdout);
    ++checks;
}

static void heard(HWND w, UINT m, WPARAM a, LPARAM b) {
    const char *name = name_of(m);
    char who = (char)(GetWindowLongPtrA(w, GWLP_ID) & 0x7F);
    if (!listening || !name || (!strokes && (m == WM_PAINT || m == WM_ERASEBKGND))) return;
    printf("  %c %s", GetWindowLongA(w, GWL_STYLE) & WS_CHILD ? who : 'W', name);
    switch (m) {
    case WM_SIZE: printf(" %d %d,%d", (int)a, LOWORD(b), HIWORD(b)); break;
    case WM_SHOWWINDOW: case WM_ENABLE: case WM_NCACTIVATE: case WM_ACTIVATE: case WM_ACTIVATEAPP: printf(" %d", LOWORD(a)); break;
    case WM_COMMAND: printf(" %d code %d%s", LOWORD(a), HIWORD(a), b ? " from a control" : ""); break;
    case WM_NCCALCSIZE: printf(" %d", (int)a); break;
    case WM_WINDOWPOSCHANGING: case WM_WINDOWPOSCHANGED: printf(" %x", ((WINDOWPOS *)b)->flags & 0xFFFF & ~0x1800); break;
    case WM_PARENTNOTIFY: printf(" %d", LOWORD(a)); break;
    case WM_KEYDOWN: case WM_KEYUP: case WM_CHAR: case WM_TIMER: case WM_USER: case WM_USER + 1: case WM_USER + 2: case WM_USER + 3: printf(" %d", (int)a); break;
    case WM_STYLECHANGING: case WM_STYLECHANGED: printf(" %d", (int)a); break;
    case WM_HSCROLL: case WM_VSCROLL: printf(" %d", LOWORD(a)); break;
    case WM_RENDERFORMAT: printf(" %d", (int)a); break;
    }
    printf("\n");
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    heard(w, m, a, b);
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT p;
        BeginPaint(w, &p);
        if (listening && strokes) printf("    part %ld %ld %ld %ld erase %d\n", p.rcPaint.left, p.rcPaint.top, p.rcPaint.right, p.rcPaint.bottom, p.fErase);
        EndPaint(w, &p);
        return 0; }
    case WM_USER + 2: return a * 2;
    case WM_USER + 3: return InSendMessage();
    case WM_RENDERFORMAT: {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, 8);
        strcpy(GlobalLock(g), "late");
        GlobalUnlock(g);
        SetClipboardData((UINT)a, g);
        return 0; }
    }
    return DefWindowProcA(w, m, a, b);
}

static void drain(void) {
    MSG m;
    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

static HWND plain(DWORD style, HWND parent, int id, int x, int y, int w, int h) {
    return CreateWindowExA(0, "plain", "Name", style, x, y, w, h, parent, (HMENU)(INT_PTR)id, self, 0);
}

static HWND own(const char *cls, const char *text, DWORD style, HWND parent, int id, int w, int h) {
    return CreateWindowExA(0, cls, text, style | WS_CHILD | WS_VISIBLE, 0, 0, w, h, parent, (HMENU)(INT_PTR)id, self, 0);
}

static void classes(void) {
    WNDCLASSEXA c, got;
    char text[64];
    ATOM a;
    HWND w;
    part("classes");
    memset(&c, 0, sizeof(c));
    c.cbSize = sizeof(c);
    c.lpfnWndProc = proc;
    c.hInstance = self;
    c.lpszClassName = "plain";
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.cbWndExtra = 16;
    c.cbClsExtra = 8;
    a = RegisterClassExA(&c);
    printf("registered %d", a >= 0xC000);
    SetLastError(0);
    printf(" twice %d", RegisterClassExA(&c));
    printf(" error %lu\n", GetLastError());
    memset(&got, 0, sizeof(got));
    got.cbSize = sizeof(got);
    printf("found %d", GetClassInfoExA(self, "PLAIN", &got) != 0);
    printf(" extra %d %d proc %d brush %d\n", got.cbWndExtra, got.cbClsExtra, got.lpfnWndProc == proc, (int)(INT_PTR)got.hbrBackground);
    SetLastError(0);
    printf("missing %d", GetClassInfoExA(self, "nobody", &got));
    printf(" error %lu\n", GetLastError());
    printf("own %d %d %d\n", GetClassInfoExA(0, "Button", &got) != 0, GetClassInfoExA(0, "EDIT", &got) != 0, GetClassInfoExA(0, "ComboBox", &got) != 0);
    w = CreateWindowExA(0, (LPCSTR)(UINT_PTR)a, 0, WS_POPUP, 0, 0, 10, 10, 0, 0, self, 0);
    printf("by number %d name %d", w != 0, GetClassNameA(w, text, sizeof(text)));
    printf(" %s cut %d", text, GetClassNameA(w, text, 4));
    printf(" %s atom %d\n", text, GetClassLongA(w, GCW_ATOM) == a);
    printf("extra %ld", SetWindowLongA(w, 0, 77));
    printf(" %ld %ld", GetWindowLongA(w, 0), SetWindowLongA(w, 12, 5));
    SetLastError(0);
    printf(" beyond %ld", SetWindowLongA(w, 16, 5));
    printf(" error %lu", GetLastError());
    printf(" class %lu", SetClassLongA(w, 4, 9));
    printf(" %lu\n", GetClassLongA(w, 4));
    SetLastError(0);
    printf("in use %d", UnregisterClassA("plain", self));
    printf(" error %lu\n", GetLastError());
    DestroyWindow(w);
    SetLastError(0);
    printf("gone %d error %lu\n", IsWindow(w), GetLastError());
    SetLastError(0);
    printf("unknown class %d", CreateWindowExA(0, "nobody", 0, 0, 0, 0, 1, 1, 0, 0, self, 0) != 0);
    printf(" error %lu\n", GetLastError());
}

static void birth(void) {
    HWND w, c, d;
    RECT r;
    char text[32];
    part("a hidden window");
    listening = 1;
    w = plain(WS_POPUP, 0, 0, 10, 20, 200, 100);
    part("shown");
    ShowWindow(w, SW_SHOW);
    drain();
    part("a child");
    c = plain(WS_CHILD | WS_VISIBLE, w, 'a', 10, 10, 50, 40);
    drain();
    part("another child, over it");
    d = plain(WS_CHILD | WS_VISIBLE, w, 'b', 30, 10, 50, 40);
    drain();
    part("moved");
    SetWindowPos(c, 0, 20, 20, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    drain();
    part("moved and bigger");
    MoveWindow(d, 60, 60, 60, 30, TRUE);
    drain();
    part("same place");
    MoveWindow(d, 60, 60, 60, 30, TRUE);
    drain();
    part("focus");
    SetFocus(c);
    SetFocus(d);
    printf("focus %d\n", GetFocus() == d);
    part("disabled");
    EnableWindow(d, FALSE);
    printf("focus %d enabled %d\n", GetFocus() == 0, IsWindowEnabled(d));
    EnableWindow(d, TRUE);
    part("named");
    SetWindowTextA(c, "Another");
    printf("name %d", GetWindowTextA(c, text, sizeof(text)));
    printf(" %s long %d", text, GetWindowTextLengthA(c));
    printf(" cut %d", GetWindowTextA(c, text, 4));
    printf(" %s\n", text);
    part("hidden");
    ShowWindow(c, SW_HIDE);
    drain();
    printf("visible %d %d\n", IsWindowVisible(c), IsWindowVisible(d));
    part("style");
    SetWindowLongA(d, GWL_STYLE, GetWindowLongA(d, GWL_STYLE) | WS_BORDER);
    SetWindowPos(d, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    GetClientRect(d, &r);
    printf("inside %ld %ld\n", r.right, r.bottom);
    drain();
    part("child destroyed");
    DestroyWindow(c);
    drain();
    part("hidden window");
    ShowWindow(w, SW_HIDE);
    drain();
    part("closed");
    SendMessageA(w, WM_CLOSE, 0, 0);
    drain();
    listening = 0;
    printf("left %d %d\n", IsWindow(w), IsWindow(d));
}

static void order(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 200, 100), k[4], x;
    char text[8];
    int i;
    POINT p = { 15, 15 };
    RECT r;
    part("order of windows");
    for (i = 0; i < 4; ++i) k[i] = plain(WS_CHILD | WS_VISIBLE, w, 'a' + i, 10 * i, 10 * i, 30, 30);
#define ROW(what) do { printf("%s:", what); for (x = GetWindow(w, GW_CHILD); x; x = GetWindow(x, GW_HWNDNEXT)) printf(" %c", (char)GetDlgCtrlID(x)); printf("\n"); } while (0)
    ROW("born");
    SetWindowPos(k[2], HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ROW("c on top");
    SetWindowPos(k[2], k[3], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ROW("c after d");
    BringWindowToTop(k[1]);
    ROW("b brought up");
    SetWindowPos(k[1], HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    ROW("b at the bottom");
    x = ChildWindowFromPoint(w, p);
    printf("at 15 15 %c", x ? (char)GetDlgCtrlID(x) : '-');
    p.x = 199;
    p.y = 99;
    printf(" at 199 99 %d", ChildWindowFromPoint(w, p) == w);
    p.x = 200;
    printf(" beyond %d\n", ChildWindowFromPoint(w, p) == 0);
    printf("first %d last %d owner %d parent %d item %d none %d\n", GetWindow(k[0], GW_HWNDFIRST) == GetWindow(w, GW_CHILD), GetWindow(k[0], GW_HWNDLAST) == k[1], GetWindow(w, GW_OWNER) == 0, GetParent(k[0]) == w,
           GetDlgItem(w, 'c') == k[2], GetDlgItem(w, 'z') == 0);
    printf("child %d %d of itself %d\n", IsChild(w, k[0]), IsChild(k[0], w), IsChild(w, w));
    printf("found %d", FindWindowExA(w, 0, "plain", 0) == GetWindow(w, GW_CHILD));
    printf(" next %d nothing %d\n", FindWindowExA(w, GetWindow(w, GW_CHILD), "plain", 0) == GetWindow(GetWindow(w, GW_CHILD), GW_HWNDNEXT), FindWindowExA(w, 0, "plain", "zzz") == 0);
    p.x = 5;
    p.y = 5;
    MapWindowPoints(k[2], w, &p, 1);
    printf("mapped %ld %ld", p.x, p.y);
    GetWindowRect(k[3], &r);
    MapWindowPoints(0, w, (POINT *)&r, 2);
    printf(" rect %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    printf("moved to %d", SetParent(k[0], k[3]) == w);
    printf(" parent %d", GetParent(k[0]) == k[3]);
    printf(" root %d up %d\n", GetAncestor(k[0], GA_ROOT) == w, GetAncestor(k[0], GA_PARENT) == k[3]);
    ROW("a went away");
    SetPropA(w, "thing", (HANDLE)5);
    printf("prop %d other %d", (int)(INT_PTR)GetPropA(w, "Thing"), (int)(INT_PTR)GetPropA(w, "none"));
    printf(" removed %d", (int)(INT_PTR)RemovePropA(w, "thing"));
    printf(" then %d\n", (int)(INT_PTR)GetPropA(w, "thing"));
    printf("id %d", (int)SetWindowLongPtrA(k[3], GWLP_ID, 'q'));
    printf(" %c data %d", (char)GetDlgCtrlID(k[3]), (int)SetWindowLongPtrA(k[3], GWLP_USERDATA, 44));
    printf(" %d", (int)GetWindowLongPtrA(k[3], GWLP_USERDATA));
    printf(" style %lx %lx", GetWindowLongA(k[3], GWL_STYLE), GetWindowLongA(w, GWL_STYLE));
    printf(" class %d\n", GetClassNameA(w, text, 8));
    DestroyWindow(w);
#undef ROW
}

static void painting(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 200, 100), c;
    RECT r, s;
    HRGN g = CreateRectRgn(0, 0, 0, 0);
    HDC d;
    part("painting");
    strokes = 1;
    drain();
    printf("nothing to do %d", GetUpdateRect(w, &r, FALSE));
    printf(" %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    SetRect(&s, 10, 10, 30, 30);
    InvalidateRect(w, &s, TRUE);
    SetRect(&s, 40, 5, 60, 20);
    InvalidateRect(w, &s, FALSE);
    printf("something %d", GetUpdateRect(w, &r, FALSE));
    printf(" %ld %ld %ld %ld region %d\n", r.left, r.top, r.right, r.bottom, GetUpdateRgn(w, g, FALSE));
    SetRect(&s, 0, 0, 200, 15);
    ValidateRect(w, &s);
    GetUpdateRect(w, &r, FALSE);
    printf("less %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    listening = 1;
    UpdateWindow(w);
    printf("again\n");
    UpdateWindow(w);
    listening = 0;
    c = plain(WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, w, 'a', 20, 20, 50, 40);
    drain();
    listening = 1;
    InvalidateRect(w, 0, TRUE);
    printf("whole window\n");
    drain();
    printf("with children\n");
    RedrawWindow(w, 0, 0, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    printf("only told\n");
    RedrawWindow(w, 0, 0, RDW_INVALIDATE | RDW_NOCHILDREN);
    printf("taken back\n");
    ValidateRect(w, 0);
    drain();
    listening = 0;
    d = GetDC(w);
    GetClipBox(d, &r);
    printf("dc %ld %ld %ld %ld", r.left, r.top, r.right, r.bottom);
    printf(" window %d\n", WindowFromDC(d) == w);
    ReleaseDC(w, d);
    d = GetDC(c);
    PatBlt(d, 0, 0, 100, 100, BLACKNESS);
    printf("in the child %06lx outside %08lx\n", GetPixel(d, 5, 5), GetPixel(d, 55, 5));
    ReleaseDC(c, d);
    d = GetDC(w);
    printf("over the child %06lx\n", GetPixel(d, 25, 25));
    ReleaseDC(w, d);
    printf("scrolled %d", ScrollWindowEx(w, 0, -10, 0, 0, 0, &r, SW_INVALIDATE) != ERROR);
    printf(" %ld %ld %ld %ld", r.left, r.top, r.right, r.bottom);
    printf(" to paint %d", GetUpdateRect(w, &r, FALSE));
    printf(" %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    DeleteObject(g);
    DestroyWindow(w);
}

static int fired;
static void CALLBACK tick(HWND w, UINT m, UINT_PTR id, DWORD at) {
    (void)w;
    (void)at;
    printf("tick %d %d\n", m == WM_TIMER, id != 0);
    ++fired;
}

static HWND shared;
static DWORD WINAPI other(void *arg) {
    MSG m;
    DWORD_PTR r = 0;
    (void)arg;
    printf("answer %d", (int)SendMessageA(shared, WM_USER + 2, 21, 0));
    printf(" asked from outside %d", (int)SendMessageA(shared, WM_USER + 3, 0, 0));
    printf(" in time %d", SendMessageTimeoutA(shared, WM_USER + 2, 4, 0, SMTO_NORMAL, 2000, &r) != 0);
    printf(" %d\n", (int)r);
    PostMessageA(shared, WM_USER, 99, 0);
    while (GetMessageA(&m, 0, 0, 0) > 0) printf("thread heard %u %d window %d\n", m.message - WM_USER, (int)m.wParam, m.hwnd != 0);
    printf("thread quits with %d\n", (int)m.wParam);
    return 5;
}

static void messages(void) {
    HWND w = plain(WS_POPUP, 0, 0, 0, 0, 50, 50);
    MSG m;
    DWORD id, code = 0;
    HANDLE t;
    int i;
    part("messages");
    drain();
    PostMessageA(w, WM_USER, 1, 0);
    PostMessageA(w, WM_USER + 1, 2, 0);
    PostMessageA(w, WM_USER, 3, 0);
    printf("only one kind %d", PeekMessageA(&m, 0, WM_USER + 1, WM_USER + 1, PM_REMOVE));
    printf(" %d", (int)m.wParam);
    printf(" looked at %d", PeekMessageA(&m, w, 0, 0, PM_NOREMOVE));
    printf(" %d", (int)m.wParam);
    GetMessageA(&m, 0, 0, 0);
    printf(" got %d", (int)m.wParam);
    GetMessageA(&m, 0, 0, 0);
    printf(" got %d empty %d\n", (int)m.wParam, PeekMessageA(&m, 0, 0, 0, PM_REMOVE) == 0);
    PostQuitMessage(6);
    PostMessageA(w, WM_USER, 7, 0);
    printf("posted first %d", GetMessageA(&m, 0, 0, 0));
    printf(" %d", (int)m.wParam);
    printf(" then quit %d", GetMessageA(&m, 0, 0, 0));
    printf(" %d %d\n", (int)m.wParam, m.message == WM_QUIT);
    PostThreadMessageA(GetCurrentThreadId(), WM_USER + 1, 8, 0);
    GetMessageA(&m, 0, 0, 0);
    printf("to the thread %d %d\n", (int)m.wParam, m.hwnd == 0);
    printf("own answer %d inside %d outside %d\n", (int)SendMessageA(w, WM_USER + 2, 4, 0), (int)SendMessageA(w, WM_USER + 3, 0, 0), InSendMessage());
    SetLastError(0);
    printf("nobody %d", PostMessageA((HWND)0x1234, WM_USER, 0, 0));
    printf(" error %lu\n", GetLastError());
    printf("named %d same %d other %d\n", RegisterWindowMessageA("aphelion one") >= 0xC000, RegisterWindowMessageA("aphelion one") == RegisterWindowMessageA("Aphelion One"), RegisterWindowMessageA("aphelion one") != RegisterWindowMessageA("aphelion two"));
    printf("timer %d", (int)SetTimer(w, 3, 20, 0));
    GetMessageA(&m, 0, 0, 0);
    printf(" message %d id %d", m.message == WM_TIMER, (int)m.wParam);
    printf(" stopped %d again %d\n", KillTimer(w, 3), KillTimer(w, 3));
    i = (int)SetTimer(0, 0, 10, tick);
    while (!fired) {
        GetMessageA(&m, 0, 0, 0);
        DispatchMessageA(&m);
    }
    printf("named timer %d stopped %d\n", i != 0, KillTimer(0, i));
    shared = w;
    fflush(stdout);
    t = CreateThread(0, 0, other, 0, 0, &id);
    for (;;) {
        GetMessageA(&m, 0, 0, 0);
        if (m.message == WM_USER && m.wParam == 99) break;
        DispatchMessageA(&m);
    }
    PostThreadMessageA(id, WM_USER, 11, 0);
    PostThreadMessageA(id, WM_USER + 1, 12, 0);
    PostThreadMessageA(id, WM_QUIT, 13, 0);
    WaitForSingleObject(t, 5000);
    GetExitCodeThread(t, &code);
    CloseHandle(t);
    printf("thread ended with %lu\n", code);
    printf("waited %d", MsgWaitForMultipleObjects(0, 0, FALSE, 10, QS_ALLINPUT) == WAIT_TIMEOUT);
    PostMessageA(w, WM_USER, 0, 0);
    printf(" woken %lu", MsgWaitForMultipleObjects(0, 0, FALSE, 1000, QS_ALLINPUT));
    printf(" status %d\n", (GetQueueStatus(QS_ALLINPUT) & QS_POSTMESSAGE) != 0);
    drain();
    PostMessageA(w, WM_USER, 0, 0);
    DestroyWindow(w);
    printf("died with its window %d\n", PeekMessageA(&m, 0, WM_USER, WM_USER, PM_REMOVE) == 0);
}

static void keys(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 50, 50);
    ACCEL a[3] = { { FVIRTKEY, 'S', 301 }, { FVIRTKEY | FCONTROL, 'S', 302 }, { 0, 'x', 303 } }, got[3];
    HACCEL h;
    MSG m;
    part("keys");
    SetFocus(w);
    drain();
    listening = 1;
    PostMessageA(w, WM_KEYDOWN, 'A', 0x1E0001);
    PostMessageA(w, WM_KEYDOWN, VK_LEFT, 0x14B0001);
    PostMessageA(w, WM_KEYDOWN, VK_RETURN, 0x1C0001);
    PostMessageA(w, WM_KEYUP, 'A', 0xC01E0001);
    drain();
    h = CreateAcceleratorTableA(a, 3);
    printf("table %d of %d copy %d\n", h != 0, CopyAcceleratorTableA(h, 0, 0), CopyAcceleratorTableA(h, got, 2));
    memset(&m, 0, sizeof(m));
    m.hwnd = w;
    m.message = WM_KEYDOWN;
    m.wParam = 'S';
    printf("taken %d\n", TranslateAcceleratorA(w, h, &m));
    m.message = WM_CHAR;
    m.wParam = 'x';
    printf("taken %d\n", TranslateAcceleratorA(w, h, &m));
    m.wParam = 'y';
    printf("taken %d\n", TranslateAcceleratorA(w, h, &m));
    listening = 0;
    printf("gone %d\n", DestroyAcceleratorTable(h));
    DestroyWindow(w);
}

static void buttons(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 200, 200), b, c, t, r[4];
    int i;
    part("buttons");
    b = own("Button", "&Push", BS_PUSHBUTTON, w, 'p', 60, 20);
    c = own("Button", "Check", BS_AUTOCHECKBOX, w, 'c', 60, 20);
    t = own("Button", "Three", BS_AUTO3STATE, w, 't', 60, 20);
    for (i = 0; i < 4; ++i) r[i] = own("Button", "Radio", BS_AUTORADIOBUTTON | (i == 0 || i == 3 ? WS_GROUP : 0), w, '1' + i, 60, 20);
    drain();
    printf("codes %x %x %x\n", (int)SendMessageA(b, WM_GETDLGCODE, 0, 0), (int)SendMessageA(c, WM_GETDLGCODE, 0, 0), (int)SendMessageA(r[0], WM_GETDLGCODE, 0, 0));
    listening = 1;
    SendMessageA(b, BM_CLICK, 0, 0);
    listening = 0;
    SendMessageA(c, BM_CLICK, 0, 0);
    printf("check %d", (int)SendMessageA(c, BM_GETCHECK, 0, 0));
    SendMessageA(c, BM_CLICK, 0, 0);
    printf(" %d three", (int)SendMessageA(c, BM_GETCHECK, 0, 0));
    for (i = 0; i < 4; ++i) {
        SendMessageA(t, BM_CLICK, 0, 0);
        printf(" %d", (int)SendMessageA(t, BM_GETCHECK, 0, 0));
    }
    printf("\nradio");
    SendMessageA(r[1], BM_CLICK, 0, 0);
    SendMessageA(r[3], BM_CLICK, 0, 0);
    for (i = 0; i < 4; ++i) printf(" %d", (int)SendMessageA(r[i], BM_GETCHECK, 0, 0));
    SendMessageA(r[2], BM_CLICK, 0, 0);
    printf(" then");
    for (i = 0; i < 4; ++i) printf(" %d", (int)SendMessageA(r[i], BM_GETCHECK, 0, 0));
    CheckRadioButton(w, '1', '3', '1');
    printf(" set");
    for (i = 0; i < 4; ++i) printf(" %d", (int)IsDlgButtonChecked(w, '1' + i));
    CheckDlgButton(w, 'c', BST_CHECKED);
    printf(" box %d state %x\n", (int)IsDlgButtonChecked(w, 'c'), (int)SendMessageA(c, BM_GETSTATE, 0, 0) & 0xF7);
    listening = 1;
    printf("mouse\n");
    SendMessageA(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    printf("pressed %x captured %d\n", (int)SendMessageA(b, BM_GETSTATE, 0, 0) & 15, GetCapture() == b);
    SendMessageA(b, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(500, 5));
    printf("outside %x\n", (int)SendMessageA(b, BM_GETSTATE, 0, 0) & 15);
    SendMessageA(b, WM_LBUTTONUP, 0, MAKELPARAM(500, 5));
    printf("let go outside\n");
    SendMessageA(b, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(5, 5));
    SendMessageA(b, WM_LBUTTONUP, 0, MAKELPARAM(5, 5));
    printf("space\n");
    SendMessageA(b, WM_KEYDOWN, VK_SPACE, 0x390001);
    SendMessageA(b, WM_KEYUP, VK_SPACE, 0xC0390001);
    listening = 0;
    DestroyWindow(w);
}

static void show_edit(HWND e, const char *what) {
    char text[200];
    DWORD a = 0, b = 0;
    unsigned i;
    GetWindowTextA(e, text, sizeof(text));
    for (i = 0; text[i]; ++i)
        if (text[i] == '\r') text[i] = '<';
        else if (text[i] == '\n') text[i] = '/';
    SendMessageA(e, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    printf("%s: [%s] %lu-%lu\n", what, text, a, b);
}

static void edits(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 300, 200), e, m;
    char text[64];
    const char *c;
    int i;
    part("one line of text");
    e = own("Edit", "hello world", ES_AUTOHSCROLL, w, 'e', 200, 20);
    SetFocus(e);
    show_edit(e, "born");
    listening = 1;
    SetWindowTextA(e, "abc def");
    listening = 0;
    show_edit(e, "set");
    SendMessageA(e, EM_SETSEL, 4, 7);
    show_edit(e, "selected");
    listening = 1;
    SendMessageA(e, EM_REPLACESEL, TRUE, (LPARAM)"X");
    listening = 0;
    show_edit(e, "replaced");
    printf("undo %d", (int)SendMessageA(e, EM_CANUNDO, 0, 0));
    printf(" %d\n", (int)SendMessageA(e, EM_UNDO, 0, 0));
    show_edit(e, "undone");
    SendMessageA(e, EM_SETSEL, 0, -1);
    show_edit(e, "all");
    for (c = "new"; *c; ++c) SendMessageA(e, WM_CHAR, *c, 1);
    show_edit(e, "typed");
    SendMessageA(e, WM_CHAR, '\b', 1);
    show_edit(e, "back");
    SendMessageA(e, WM_KEYDOWN, VK_HOME, 0x1470001);
    show_edit(e, "home");
    SendMessageA(e, WM_KEYDOWN, VK_DELETE, 0x1530001);
    show_edit(e, "delete");
    SendMessageA(e, WM_KEYDOWN, VK_RIGHT, 0x14D0001);
    show_edit(e, "right");
    SendMessageA(e, WM_CHAR, '\r', 1);
    show_edit(e, "enter");
    SendMessageA(e, EM_LIMITTEXT, 3, 0);
    listening = 1;
    for (c = "12345"; *c; ++c) SendMessageA(e, WM_CHAR, *c, 1);
    listening = 0;
    show_edit(e, "limited");
    printf("limit %d changed %d", (int)SendMessageA(e, EM_GETLIMITTEXT, 0, 0), (int)SendMessageA(e, EM_GETMODIFY, 0, 0));
    SendMessageA(e, EM_SETMODIFY, 0, 0);
    printf(" %d code %x\n", (int)SendMessageA(e, EM_GETMODIFY, 0, 0), (int)SendMessageA(e, WM_GETDLGCODE, 0, 0));
    SendMessageA(e, EM_LIMITTEXT, 0, 0);
    SendMessageA(e, EM_SETREADONLY, 1, 0);
    SendMessageA(e, WM_CHAR, 'z', 1);
    show_edit(e, "read only");
    SendMessageA(e, EM_SETREADONLY, 0, 0);
    SetWindowTextA(e, "cut me out");
    SendMessageA(e, EM_SETSEL, 4, 7);
    SendMessageA(e, WM_CUT, 0, 0);
    show_edit(e, "cut");
    SendMessageA(e, EM_SETSEL, 0, 0);
    SendMessageA(e, WM_PASTE, 0, 0);
    SendMessageA(e, WM_PASTE, 0, 0);
    show_edit(e, "pasted twice");
    SendMessageA(e, EM_SETSEL, 3, 1);
    show_edit(e, "backwards");
    SendMessageA(e, EM_SETSEL, 2, 500);
    show_edit(e, "too far");
    SendMessageA(e, EM_SETSEL, -1, 0);
    show_edit(e, "none");
    DestroyWindow(e);
    e = own("Edit", "", ES_NUMBER | ES_UPPERCASE, w, 'n', 200, 20);
    SetFocus(e);
    for (c = "1a2-3"; *c; ++c) SendMessageA(e, WM_CHAR, *c, 1);
    show_edit(e, "numbers");
    DestroyWindow(e);
    e = own("Edit", "", ES_PASSWORD, w, 's', 200, 20);
    SetWindowTextA(e, "secret");
    printf("sign %d", (int)SendMessageA(e, EM_GETPASSWORDCHAR, 0, 0) != 0);
    printf(" text %d\n", GetWindowTextA(e, text, sizeof(text)));
    DestroyWindow(e);
    part("many lines");
    m = own("Edit", "one\r\ntwo two\r\n\r\nfour", ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_WANTRETURN, w, 'm', 200, 100);
    SetFocus(m);
    show_edit(m, "born");
    printf("lines %d", (int)SendMessageA(m, EM_GETLINECOUNT, 0, 0));
    for (i = 0; i < 5; ++i) printf(" %d", (int)SendMessageA(m, EM_LINEINDEX, i, 0));
    printf(" lengths %d %d %d", (int)SendMessageA(m, EM_LINELENGTH, 0, 0), (int)SendMessageA(m, EM_LINELENGTH, 6, 0), (int)SendMessageA(m, EM_LINELENGTH, 14, 0));
    printf(" from %d %d %d\n", (int)SendMessageA(m, EM_LINEFROMCHAR, 0, 0), (int)SendMessageA(m, EM_LINEFROMCHAR, 5, 0), (int)SendMessageA(m, EM_LINEFROMCHAR, 17, 0));
    *(WORD *)text = sizeof(text);
    i = (int)SendMessageA(m, EM_GETLINE, 1, (LPARAM)text);
    text[i] = 0;
    printf("line %d %s\n", i, text);
    SendMessageA(m, EM_SETSEL, 7, 7);
    SendMessageA(m, WM_KEYDOWN, VK_DOWN, 0x1500001);
    show_edit(m, "down");
    SendMessageA(m, EM_SETSEL, 14, 14);
    SendMessageA(m, WM_KEYDOWN, VK_DOWN, 0x1500001);
    show_edit(m, "down again");
    SendMessageA(m, WM_KEYDOWN, VK_END, 0x14F0001);
    show_edit(m, "end");
    SendMessageA(m, WM_CHAR, '\r', 1);
    SendMessageA(m, WM_CHAR, 'f', 1);
    show_edit(m, "enter");
    SendMessageA(m, WM_KEYDOWN, VK_UP, 0x1480001);
    SendMessageA(m, WM_KEYDOWN, VK_UP, 0x1480001);
    show_edit(m, "up");
    SendMessageA(m, WM_CHAR, '\b', 1);
    show_edit(m, "back over an end");
    printf("lines %d code %x\n", (int)SendMessageA(m, EM_GETLINECOUNT, 0, 0), (int)SendMessageA(m, WM_GETDLGCODE, 0, 0));
    DestroyWindow(w);
}

static void show_list(HWND l, const char *what) {
    char text[64];
    int i, n = (int)SendMessageA(l, LB_GETCOUNT, 0, 0);
    printf("%s:", what);
    for (i = 0; i < n; ++i) {
        SendMessageA(l, LB_GETTEXT, i, (LPARAM)text);
        printf(" %s%s", text, SendMessageA(l, LB_GETSEL, i, 0) > 0 ? "*" : "");
    }
    printf(" (at %d)\n", (int)SendMessageA(l, LB_GETCURSEL, 0, 0));
}

static void lists(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 300, 200), l, m, c;
    char text[64];
    int picked[8], i;
    part("lists");
    l = own("ListBox", "", LBS_NOTIFY | LBS_SORT, w, 'l', 100, 60);
    printf("at %d", (int)SendMessageA(l, LB_ADDSTRING, 0, (LPARAM)"pear"));
    printf(" %d", (int)SendMessageA(l, LB_ADDSTRING, 0, (LPARAM)"apple"));
    printf(" %d", (int)SendMessageA(l, LB_ADDSTRING, 0, (LPARAM)"Orange"));
    printf(" %d", (int)SendMessageA(l, LB_INSERTSTRING, 0, (LPARAM)"zoo"));
    printf(" end %d\n", (int)SendMessageA(l, LB_INSERTSTRING, -1, (LPARAM)"mango"));
    show_list(l, "sorted");
    listening = 1;
    printf("chosen %d\n", (int)SendMessageA(l, LB_SETCURSEL, 2, 0));
    printf("found %d", (int)SendMessageA(l, LB_FINDSTRING, -1, (LPARAM)"or"));
    printf(" whole %d", (int)SendMessageA(l, LB_FINDSTRINGEXACT, -1, (LPARAM)"or"));
    printf(" select %d wrong %d\n", (int)SendMessageA(l, LB_SELECTSTRING, -1, (LPARAM)"pe"), (int)SendMessageA(l, LB_SETCURSEL, 9, 0));
    show_list(l, "after a wrong one");
    SendMessageA(l, LB_SETCURSEL, 1, 0);
    SetFocus(l);
    printf("keys\n");
    SendMessageA(l, WM_KEYDOWN, VK_DOWN, 0x1500001);
    SendMessageA(l, WM_KEYDOWN, VK_END, 0x14F0001);
    listening = 0;
    show_list(l, "after keys");
    SendMessageA(l, LB_SETITEMDATA, 1, 55);
    printf("data %d", (int)SendMessageA(l, LB_GETITEMDATA, 1, 0));
    printf(" long %d deleted %d", (int)SendMessageA(l, LB_GETTEXTLEN, 1, 0), (int)SendMessageA(l, LB_DELETESTRING, 0, 0));
    printf(" data %d wrong %d", (int)SendMessageA(l, LB_GETITEMDATA, 0, 0), (int)SendMessageA(l, LB_DELETESTRING, 50, 0));
    SendMessageA(l, LB_RESETCONTENT, 0, 0);
    printf(" empty %d\n", (int)SendMessageA(l, LB_GETCOUNT, 0, 0));
    m = own("ListBox", "", LBS_NOTIFY | LBS_EXTENDEDSEL, w, 'm', 100, 100);
    for (i = 0; i < 6; ++i) {
        sprintf(text, "n%d", i);
        SendMessageA(m, LB_ADDSTRING, 0, (LPARAM)text);
    }
    SendMessageA(m, LB_SETSEL, TRUE, 1);
    SendMessageA(m, LB_SETSEL, TRUE, 4);
    SendMessageA(m, LB_SELITEMRANGE, TRUE, MAKELPARAM(2, 3));
    SendMessageA(m, LB_SETSEL, FALSE, 3);
    show_list(m, "many");
    printf("count %d", (int)SendMessageA(m, LB_GETSELCOUNT, 0, 0));
    i = (int)SendMessageA(m, LB_GETSELITEMS, 8, (LPARAM)picked);
    printf(" items %d: %d %d %d\n", i, picked[0], picked[1], picked[2]);
    SendMessageA(m, LB_SETSEL, FALSE, -1);
    show_list(m, "none");
    part("combo boxes");
    c = own("ComboBox", "", CBS_DROPDOWNLIST | WS_VSCROLL, w, 'k', 120, 200);
    for (i = 0; i < 4; ++i) {
        sprintf(text, "item %d", i);
        SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)text);
    }
    printf("count %d at %d", (int)SendMessageA(c, CB_GETCOUNT, 0, 0), (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    listening = 1;
    printf(" set %d\n", (int)SendMessageA(c, CB_SETCURSEL, 2, 0));
    GetWindowTextA(c, text, sizeof(text));
    printf("text %s\n", text);
    SetFocus(c);
    SendMessageA(c, WM_KEYDOWN, VK_DOWN, 0x1500001);
    listening = 0;
    printf("at %d", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    printf(" find %d", (int)SendMessageA(c, CB_FINDSTRINGEXACT, -1, (LPARAM)"ITEM 1"));
    printf(" select %d", (int)SendMessageA(c, CB_SELECTSTRING, -1, (LPARAM)"item 0"));
    printf(" delete %d", (int)SendMessageA(c, CB_DELETESTRING, 0, 0));
    printf(" at %d", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    printf(" open %d", (int)SendMessageA(c, CB_GETDROPPEDSTATE, 0, 0));
    SendMessageA(c, CB_SHOWDROPDOWN, TRUE, 0);
    printf(" %d", (int)SendMessageA(c, CB_GETDROPPEDSTATE, 0, 0));
    SendMessageA(c, CB_SHOWDROPDOWN, FALSE, 0);
    printf(" %d\n", (int)SendMessageA(c, CB_GETDROPPEDSTATE, 0, 0));
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"one more");
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"and more");
    SendMessageA(c, CB_SETCURSEL, 0, 0);
    listening = 1;
    printf("drop\n");
    SendMessageA(c, CB_SHOWDROPDOWN, TRUE, 0);
    printf("down\n");
    SendMessageA(c, WM_KEYDOWN, VK_DOWN, 0x1500001);
    printf("down\n");
    SendMessageA(c, WM_KEYDOWN, VK_DOWN, 0x1500001);
    printf("enter\n");
    SendMessageA(c, WM_KEYDOWN, VK_RETURN, 0x1C0001);
    printf("at %d, drop\n", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    SendMessageA(c, CB_SHOWDROPDOWN, TRUE, 0);
    printf("up\n");
    SendMessageA(c, WM_KEYDOWN, VK_UP, 0x1480001);
    printf("escape\n");
    SendMessageA(c, WM_KEYDOWN, VK_ESCAPE, 0x10001);
    printf("at %d, drop\n", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    SendMessageA(c, CB_SHOWDROPDOWN, TRUE, 0);
    SendMessageA(c, WM_KEYDOWN, VK_UP, 0x1480001);
    printf("closed\n");
    SendMessageA(c, CB_SHOWDROPDOWN, FALSE, 0);
    listening = 0;
    printf("at %d\n", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    DestroyWindow(c);
    c = own("ComboBox", "", CBS_DROPDOWN, w, 'j', 120, 200);
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"first");
    SendMessageA(c, CB_ADDSTRING, 0, (LPARAM)"second");
    listening = 1;
    SetWindowTextA(c, "own words");
    listening = 0;
    printf("at %d", (int)SendMessageA(c, CB_GETCURSEL, 0, 0));
    SendMessageA(c, CB_SETCURSEL, 1, 0);
    GetWindowTextA(c, text, sizeof(text));
    printf(" text %s edit %d\n", text, FindWindowExA(c, 0, "Edit", 0) != 0);
    DestroyWindow(w);
}

static void bars(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE | WS_VSCROLL, 0, 0, 0, 0, 200, 200), b;
    SCROLLINFO s;
    int a, z;
    RECT r;
    part("scroll bars");
    memset(&s, 0, sizeof(s));
    s.cbSize = sizeof(s);
    s.fMask = SIF_ALL;
    s.nMax = 99;
    s.nPage = 10;
    s.nPos = 200;
    printf("set %d", SetScrollInfo(w, SB_VERT, &s, TRUE));
    printf(" at %d", GetScrollPos(w, SB_VERT));
    printf(" was %d", SetScrollPos(w, SB_VERT, 40, TRUE));
    GetScrollRange(w, SB_VERT, &a, &z);
    printf(" range %d %d", a, z);
    memset(&s, 0, sizeof(s));
    s.cbSize = sizeof(s);
    s.fMask = SIF_ALL;
    printf(" got %d", GetScrollInfo(w, SB_VERT, &s));
    printf(" %d %d %u %d\n", s.nMin, s.nMax, s.nPage, s.nPos);
    GetClientRect(w, &r);
    printf("room %ld", r.right);
    s.fMask = SIF_RANGE | SIF_PAGE;
    s.nMax = 5;
    s.nPage = 10;
    SetScrollInfo(w, SB_VERT, &s, TRUE);
    GetClientRect(w, &r);
    printf(" without a bar %ld", r.right);
    ShowScrollBar(w, SB_HORZ, TRUE);
    GetClientRect(w, &r);
    printf(" with the other %ld %d\n", r.right, r.bottom < 200);
    b = own("ScrollBar", "", SBS_HORZ, w, 'h', 100, 16);
    SetScrollRange(b, SB_CTL, 0, 10, TRUE);
    printf("control %d", SetScrollPos(b, SB_CTL, 4, TRUE));
    printf(" %d\n", (int)SendMessageA(b, SBM_GETPOS, 0, 0));
    DestroyWindow(w);
}

static void menus(void) {
    HMENU bar = CreateMenu(), file = CreatePopupMenu(), more = CreatePopupMenu();
    HWND w;
    char text[32];
    MENUITEMINFOA i;
    part("menus");
    AppendMenuA(file, MF_STRING, 101, "&Open\tCtrl+O");
    AppendMenuA(file, MF_STRING | MF_GRAYED, 102, "&Save");
    AppendMenuA(file, MF_SEPARATOR, 0, 0);
    AppendMenuA(file, MF_STRING | MF_CHECKED, 103, "E&xit");
    AppendMenuA(more, MF_STRING, 201, "Deep");
    AppendMenuA(file, MF_POPUP, (UINT_PTR)more, "More");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File");
    AppendMenuA(bar, MF_STRING, 104, "Go");
    printf("items %d %d ids", GetMenuItemCount(bar), GetMenuItemCount(file));
    printf(" %d %d %d %u\n", GetMenuItemID(file, 0), GetMenuItemID(file, 2), GetMenuItemID(bar, 1), GetMenuItemID(bar, 0));
    printf("states %x %x %x %x %x none %x\n", GetMenuState(file, 101, 0), GetMenuState(file, 102, 0), GetMenuState(file, 103, 0), GetMenuState(file, 2, MF_BYPOSITION), GetMenuState(bar, 0, MF_BYPOSITION), GetMenuState(file, 999, 0));
    printf("text %d", GetMenuStringA(file, 101, text, sizeof(text), 0));
    printf(" %s deep %d", text, GetMenuStringA(bar, 201, text, sizeof(text), 0));
    printf(" %s\n", text);
    printf("checked %lx", CheckMenuItem(file, 101, MF_CHECKED));
    printf(" %lx %lx", CheckMenuItem(file, 101, MF_UNCHECKED), CheckMenuItem(file, 999, MF_CHECKED));
    printf(" enabled %x", EnableMenuItem(file, 102, MF_ENABLED));
    printf(" %x\n", GetMenuState(file, 102, 0));
    CheckMenuRadioItem(file, 101, 103, 102, 0);
    printf("radio %x %x %x\n", GetMenuState(file, 101, 0), GetMenuState(file, 102, 0), GetMenuState(file, 103, 0));
    memset(&i, 0, sizeof(i));
    i.cbSize = sizeof(i);
    i.fMask = MIIM_ID | MIIM_STATE | MIIM_SUBMENU | MIIM_FTYPE | MIIM_STRING;
    i.dwTypeData = text;
    i.cch = sizeof(text);
    printf("info %d", GetMenuItemInfoA(file, 1, TRUE, &i));
    printf(" id %u state %x type %x sub %d long %u %s\n", i.wID, i.fState, i.fType, i.hSubMenu != 0, i.cch, text);
    printf("inserted %d", InsertMenuA(file, 102, MF_BYCOMMAND, 105, "Between"));
    printf(" at %d", GetMenuItemID(file, 1));
    printf(" changed %d", ModifyMenuA(file, 105, 0, 106, "Changed"));
    printf(" %d removed %d", GetMenuItemID(file, 1), DeleteMenu(file, 106, 0));
    printf(" count %d sub %d none %d\n", GetMenuItemCount(file), GetSubMenu(file, 4) == more, GetSubMenu(file, 0) == 0);
    w = plain(WS_POPUP, 0, 0, 0, 0, 100, 100);
    printf("set %d", SetMenu(w, bar));
    printf(" got %d menu %d no menu %d\n", GetMenu(w) == bar, IsMenu(bar), IsMenu((HMENU)w));
    DestroyWindow(w);
    printf("gone with the window %d %d\n", IsMenu(bar), IsMenu(more));
}

#pragma pack(push, 1)
struct item { DLGITEMTEMPLATE t; WORD cls[2]; WCHAR text[8]; WORD extra; };
static struct { DLGTEMPLATE t; WORD menu, cls; WCHAR title[5]; struct item i[6]; } plan;
#pragma pack(pop)

static void fill_plan(void) {
    static const struct { WORD id, cls; DWORD style; const WCHAR *text; } all[6] = {
        { 11, 0x82, SS_LEFT, L"label  " }, { 12, 0x81, WS_TABSTOP | WS_BORDER, L"42     " }, { 13, 0x80, WS_TABSTOP | BS_AUTOCHECKBOX, L"check  " },
        { IDOK, 0x80, WS_TABSTOP | BS_DEFPUSHBUTTON, L"OK     " }, { IDCANCEL, 0x80, WS_TABSTOP | BS_PUSHBUTTON, L"Cancel " }, { 14, 0x80, WS_TABSTOP | WS_DISABLED, L"dead   " } };
    int i;
    memset(&plan, 0, sizeof(plan));
    plan.t.style = WS_POPUP | WS_CAPTION | DS_MODALFRAME;
    plan.t.cdit = 6;
    plan.t.cx = 120;
    plan.t.cy = 80;
    memcpy(plan.title, L"Talk", 10);
    for (i = 0; i < 6; ++i) {
        plan.i[i].t.style = all[i].style | WS_CHILD | WS_VISIBLE;
        plan.i[i].t.x = 5;
        plan.i[i].t.y = (short)(5 + 12 * i);
        plan.i[i].t.cx = 60;
        plan.i[i].t.cy = 10;
        plan.i[i].t.id = all[i].id;
        plan.i[i].cls[0] = 0xFFFF;
        plan.i[i].cls[1] = all[i].cls;
        memcpy(plan.i[i].text, all[i].text, 16);
    }
}

static INT_PTR CALLBACK talk(HWND w, UINT m, WPARAM a, LPARAM b) {
    switch (m) {
    case WM_INITDIALOG: {
        BOOL fine = FALSE;
        HWND f = GetFocus();
        printf("told %d focus first %d", (int)b, (HWND)a == GetDlgItem(w, 12));
        printf(" nobody has it %d", f == 0 || !IsChild(w, f));
        printf(" number %u", GetDlgItemInt(w, 12, &fine, TRUE));
        printf(" %d", fine);
        SetDlgItemInt(w, 12, (UINT)-7, TRUE);
        printf(" %d\n", (int)GetDlgItemInt(w, 12, &fine, TRUE));
        SetTimer(w, 1, 10, 0);
        return TRUE; }
    case WM_TIMER:
        KillTimer(w, 1);
        printf("focus %d default %lx selected %lx\n", GetFocus() == GetDlgItem(w, 12), (long)SendMessageA(w, DM_GETDEFID, 0, 0), (long)SendDlgItemMessageA(w, 12, EM_GETSEL, 0, 0));
        printf("tab %d back %d", GetDlgCtrlID(GetNextDlgTabItem(w, GetDlgItem(w, 12), FALSE)), GetDlgCtrlID(GetNextDlgTabItem(w, GetDlgItem(w, 12), TRUE)));
        printf(" past the dead one %d\n", GetDlgCtrlID(GetNextDlgTabItem(w, GetDlgItem(w, IDCANCEL), FALSE)));
        PostMessageA(GetFocus(), WM_KEYDOWN, VK_TAB, 0xF0001);
        PostMessageA(GetDlgItem(w, 13), WM_KEYDOWN, VK_SPACE, 0x390001);
        PostMessageA(GetDlgItem(w, 13), WM_KEYUP, VK_SPACE, 0xC0390001);
        PostMessageA(w, WM_USER, 0, 0);
        return TRUE;
    case WM_USER:
        printf("focus %d checked %d\n", GetDlgCtrlID(GetFocus()), IsDlgButtonChecked(w, 13));
        if (a) EndDialog(w, 77);
        else PostMessageA(GetDlgItem(w, 13), WM_KEYDOWN, VK_RETURN, 0x1C0001);
        return TRUE;
    case WM_COMMAND:
        printf("command %d %d\n", LOWORD(a), HIWORD(a));
        if (LOWORD(a) == IDOK) PostMessageA(w, WM_KEYDOWN, VK_ESCAPE, 0x10001);
        if (LOWORD(a) == IDCANCEL) PostMessageA(w, WM_USER, 1, 0);
        return TRUE;
    }
    return FALSE;
}

static void dialogs(void) {
    HWND w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 200, 100);
    HWND d;
    char text[16];
    part("dialogs");
    fill_plan();
    printf("ended with %d", (int)DialogBoxIndirectParamA(self, &plan.t, w, talk, 5));
    printf(" owner enabled %d\n", IsWindowEnabled(w));
    d = CreateDialogIndirectParamA(self, &plan.t, w, 0, 0);
    printf("without words %d title %d", d != 0, GetWindowTextA(d, text, sizeof(text)));
    printf(" %s owner %d item %d", text, GetWindow(d, GW_OWNER) == w, GetDlgItemTextA(d, 11, text, sizeof(text)));
    printf(" [%s] class %d", text, GetClassNameA(d, text, sizeof(text)));
    printf(" %s\n", text);
    DestroyWindow(w);
    printf("gone with its owner %d\n", !IsWindow(d));
}

static LRESULT CALLBACK watch(int code, WPARAM a, LPARAM b) {
    char kind[16] = "";
    if (code == HCBT_CREATEWND || code == HCBT_DESTROYWND || code == HCBT_ACTIVATE) GetClassNameA((HWND)a, kind, sizeof(kind));
    if (code != HCBT_SETFOCUS && strcmp(kind, "plain")) return 0;
    if (code == HCBT_CREATEWND) printf("  hook create\n");
    if (code == HCBT_DESTROYWND) printf("  hook destroy\n");
    if (code == HCBT_ACTIVATE) printf("  hook activate\n");
    if (code == HCBT_SETFOCUS) printf("  hook focus\n");
    return CallNextHookEx(0, code, a, b);
}

static LRESULT CALLBACK instead(HWND w, UINT m, WPARAM a, LPARAM b) {
    WNDPROC old = (WNDPROC)GetPropA(w, "old");
    if (m == WM_SETTEXT) return CallWindowProcA(old, w, m, a, (LPARAM)"changed on the way");
    return CallWindowProcA(old, w, m, a, b);
}

static int woken[3];
static LRESULT CALLBACK sleeper(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_ACTIVATE) ++woken[LOWORD(a) != 0 ? GetWindowLongPtrA(w, GWLP_USERDATA) : 0];
    return DefWindowProcA(w, m, a, b);
}

static void pair(BOOL painted, DWORD busy) {
    WNDCLASSA c = { 0 };
    HWND first, second;
    DWORD until;
    c.lpfnWndProc = sleeper;
    c.hInstance = self;
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszClassName = "sleeper";
    RegisterClassA(&c);
    part(busy ? "pair, then busy" : painted ? "pair, the first one painted" : "pair");
    woken[0] = woken[1] = woken[2] = 0;
    first = CreateWindowA("sleeper", "first", WS_OVERLAPPEDWINDOW, 0, 0, 200, 150, 0, 0, self, 0);
    second = CreateWindowA("sleeper", "second", WS_OVERLAPPEDWINDOW, 50, 50, 200, 150, 0, 0, self, 0);
    SetWindowLongPtrA(first, GWLP_USERDATA, 1);
    SetWindowLongPtrA(second, GWLP_USERDATA, 2);
    ShowWindow(first, SW_SHOW);
    if (painted) UpdateWindow(first);
    ShowWindow(second, SW_SHOW);
    if (busy) UpdateWindow(second);
    Sleep(busy);
    for (until = GetTickCount() + 150; GetTickCount() < until; Sleep(5)) drain();
    printf("in front %d focus %d first woken %d second woken %d asleep %d\n", GetActiveWindow() == second, GetFocus() == second, woken[1], woken[2], woken[0]);
    DestroyWindow(second);
    DestroyWindow(first);
    drain();
}

static void deeper(void) {
    HWND w, e;
    HHOOK h;
    char text[32];
    WCHAR wide[32];
    part("hooks and other people's windows");
    h = SetWindowsHookExA(WH_CBT, watch, 0, GetCurrentThreadId());
    w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 100, 100);
    DestroyWindow(w);
    printf("unhooked %d again %d\n", UnhookWindowsHookEx(h), UnhookWindowsHookEx(h));
    w = plain(WS_POPUP | WS_VISIBLE, 0, 0, 0, 0, 100, 100);
    e = own("Edit", "", 0, w, 'e', 50, 20);
    SetPropA(e, "old", (HANDLE)GetWindowLongPtrA(e, GWLP_WNDPROC));
    SetWindowLongPtrA(e, GWLP_WNDPROC, (LONG_PTR)instead);
    SetWindowTextA(e, "said");
    GetWindowTextA(e, text, sizeof(text));
    printf("text %s\n", text);
    SetWindowTextW(e, L"\x20AC \x4F60");
    printf("wide %d", GetWindowTextW(e, wide, 32));
    printf(" kinds %d %d\n", IsWindowUnicode(e), IsWindowUnicode(w));
    SetWindowTextW(w, L"wide name");
    GetWindowTextA(w, text, sizeof(text));
    printf("name %s\n", text);
    part("clipboard");
    listening = 1;
    printf("open %d", OpenClipboard(w));
    printf(" empty %d", EmptyClipboard());
    SetClipboardData(CF_TEXT, 0);
    printf(" closed %d owner %d\n", CloseClipboard(), GetClipboardOwner() == w);
    printf("there %d wide %d picture %d\n", IsClipboardFormatAvailable(CF_TEXT), IsClipboardFormatAvailable(CF_UNICODETEXT), IsClipboardFormatAvailable(CF_BITMAP));
    OpenClipboard(0);
    printf("late %s\n", (char *)GlobalLock(GetClipboardData(CF_TEXT)));
    printf("name of a kind %d same %d\n", RegisterClipboardFormatA("aphelion") >= 0xC000, RegisterClipboardFormatA("aphelion") == RegisterClipboardFormatA("Aphelion"));
    EmptyClipboard();
    CloseClipboard();
    listening = 0;
    DestroyWindow(w);
}

int main(void) {
    self = GetModuleHandleA(0);
    classes();
    birth();
    order();
    painting();
    messages();
    keys();
    buttons();
    edits();
    lists();
    bars();
    menus();
    dialogs();
    deeper();
    pair(FALSE, 0);
    pair(TRUE, 0);
    pair(TRUE, 60);
    printf("windows done parts=%d\n", checks);
    fflush(stdout);
    return 4;
}
