#include <windows.h>
#include <stdio.h>
#include <string.h>

enum { NAME = 10, ADD, REMOVE, LIST, DONE, KIND, TEXT, SLIDE, STATUS, FILE_NEW = 100, FILE_ABOUT, FILE_EXIT, VIEW_LARGE = 110, VIEW_RED, VIEW_BLUE };

static HWND name, add, removed, list, done, kind, text, slide, status;
static HMENU view, bar;
static HFONT face;
static COLORREF ink = RGB(200, 30, 30);
static int count, large;

static HWND part(const char *cls, const char *words, DWORD style, HWND w, int id) {
    HWND c = CreateWindowExA(!strcmp(cls, "Edit") || !strcmp(cls, "ListBox") ? WS_EX_CLIENTEDGE : 0, cls, words, style | WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, w, (HMENU)(INT_PTR)id, GetModuleHandleA(0), 0);
    SendMessageA(c, WM_SETFONT, (WPARAM)face, FALSE);
    return c;
}

static void tell(const char *words) {
    char line[80];
    sprintf(line, "%s (%d in the list)", words, (int)SendMessageA(list, LB_GETCOUNT, 0, 0));
    SetWindowTextA(status, line);
    printf("status: %s\n", line);
}

static void arrange(int w, int h) {
    MoveWindow(name, 10, 10, w - 200, 24, TRUE);
    MoveWindow(add, w - 180, 9, 80, 26, TRUE);
    MoveWindow(removed, w - 90, 9, 80, 26, TRUE);
    MoveWindow(list, 10, 44, 150, h - 120, TRUE);
    MoveWindow(done, 170, 44, 120, 22, TRUE);
    MoveWindow(kind, 300, 43, w - 310, 200, TRUE);
    MoveWindow(text, 170, 74, w - 180, h - 150, TRUE);
    MoveWindow(slide, 10, h - 66, w - 20, 17, TRUE);
    MoveWindow(status, 10, h - 40, 260, 20, TRUE);
}

static void add_note(HWND w) {
    char words[64];
    int at;
    if (!GetWindowTextA(name, words, sizeof(words))) {
        MessageBoxA(w, "Give the note a name first.", "Notes", MB_OK | MB_ICONWARNING);
        SetFocus(name);
        return;
    }
    at = (int)SendMessageA(list, LB_ADDSTRING, 0, (LPARAM)words);
    SendMessageA(list, LB_SETCURSEL, at, 0);
    SetWindowTextA(name, "");
    SetFocus(name);
    ++count;
    tell("added");
}

static void remove_note(HWND w) {
    char words[64], ask[100];
    int at = (int)SendMessageA(list, LB_GETCURSEL, 0, 0);
    if (at < 0) return;
    SendMessageA(list, LB_GETTEXT, at, (LPARAM)words);
    sprintf(ask, "Remove \"%s\"?", words);
    at = MessageBoxA(w, ask, "Notes", MB_YESNO | MB_ICONQUESTION);
    printf("answer %s\n", at == IDYES ? "yes" : at == IDNO ? "no" : "?");
    if (at == IDYES) {
        SendMessageA(list, LB_DELETESTRING, SendMessageA(list, LB_GETCURSEL, 0, 0), 0);
        tell("removed");
    }
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    switch (m) {
    case WM_CREATE:
        face = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, "Segoe UI");
        name = part("Edit", "", WS_TABSTOP | ES_AUTOHSCROLL, w, NAME);
        add = part("Button", "&Add", WS_TABSTOP | BS_DEFPUSHBUTTON, w, ADD);
        removed = part("Button", "&Remove", WS_TABSTOP, w, REMOVE);
        list = part("ListBox", "", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, w, LIST);
        done = part("Button", "&Done", WS_TABSTOP | BS_AUTOCHECKBOX, w, DONE);
        kind = part("ComboBox", "", WS_TABSTOP | CBS_DROPDOWNLIST, w, KIND);
        text = part("Edit", "", WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, w, TEXT);
        slide = part("ScrollBar", "", SBS_HORZ, w, SLIDE);
        status = part("Static", "ready", 0, w, STATUS);
        SendMessageA(kind, CB_ADDSTRING, 0, (LPARAM)"Home");
        SendMessageA(kind, CB_ADDSTRING, 0, (LPARAM)"Work");
        SendMessageA(kind, CB_ADDSTRING, 0, (LPARAM)"Garden");
        SendMessageA(kind, CB_SETCURSEL, 0, 0);
        SetScrollRange(slide, SB_CTL, 0, 100, TRUE);
        SetFocus(name);
        return 0;
    case WM_SIZE:
        arrange(LOWORD(b), HIWORD(b));
        printf("size %d by %d\n", LOWORD(b), HIWORD(b));
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT p;
        RECT r;
        HBRUSH red;
        HDC d = BeginPaint(w, &p);
        GetClientRect(w, &r);
        red = CreateSolidBrush(ink);
        SetRect(&r, r.right - 60, r.bottom - 42, r.right - 10, r.bottom - 18);
        FillRect(d, &r, red);
        DeleteObject(red);
        EndPaint(w, &p);
        return 0; }
    case WM_HSCROLL: {
        int at = GetScrollPos(slide, SB_CTL);
        switch (LOWORD(a)) {
        case SB_LINELEFT: --at; break;
        case SB_LINERIGHT: ++at; break;
        case SB_PAGELEFT: at -= 10; break;
        case SB_PAGERIGHT: at += 10; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: at = HIWORD(a); break;
        case SB_ENDSCROLL: printf("slide %d\n", at); return 0;
        }
        SetScrollPos(slide, SB_CTL, at, TRUE);
        return 0; }
    case WM_INITMENUPOPUP:
        CheckMenuItem(view, VIEW_LARGE, large ? MF_CHECKED : MF_UNCHECKED);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(a)) {
        case ADD: case IDOK: add_note(w); return 0;
        case REMOVE: remove_note(w); return 0;
        case LIST: if (HIWORD(a) == LBN_SELCHANGE) printf("chose %d\n", (int)SendMessageA(list, LB_GETCURSEL, 0, 0)); return 0;
        case DONE: printf("done %d\n", IsDlgButtonChecked(w, DONE)); return 0;
        case KIND: if (HIWORD(a) == CBN_SELCHANGE) printf("kind %d\n", (int)SendMessageA(kind, CB_GETCURSEL, 0, 0)); return 0;
        case FILE_NEW: SendMessageA(list, LB_RESETCONTENT, 0, 0); tell("new"); return 0;
        case FILE_ABOUT: MessageBoxA(w, "Notes, a small program\nwith a window.", "About Notes", MB_OK | MB_ICONINFORMATION); return 0;
        case FILE_EXIT: SendMessageA(w, WM_CLOSE, 0, 0); return 0;
        case VIEW_LARGE: large = !large; printf("large %d\n", large); return 0;
        case VIEW_RED: ink = RGB(200, 30, 30); InvalidateRect(w, 0, TRUE); printf("red\n"); return 0;
        case VIEW_BLUE: ink = RGB(30, 60, 200); InvalidateRect(w, 0, TRUE); printf("blue\n"); return 0;
        }
        return 0;
    case WM_CONTEXTMENU: {
        const int got = TrackPopupMenu(view, TPM_RETURNCMD | TPM_RIGHTBUTTON, (short)LOWORD(b), (short)HIWORD(b), 0, w, 0);
        printf("popup %d\n", got);
        return 0; }
    case WM_CLOSE: {
        char words[200], *c;
        GetWindowTextA(text, words, sizeof(words));
        for (c = words; *c; ++c)
            if (*c == '\r' || *c == '\n') *c = '/';
        printf("closing with [%s]\n", words);
        DestroyWindow(w);
        return 0; }
    case WM_DESTROY: PostQuitMessage(count); return 0;
    }
    return DefWindowProcA(w, m, a, b);
}

int main(void) {
    WNDCLASSA c;
    MSG m;
    HWND w;
    HMENU file = CreatePopupMenu();
    ACCEL keys[] = { { FVIRTKEY | FCONTROL, 'N', FILE_NEW }, { FVIRTKEY, VK_F1, FILE_ABOUT } };
    HACCEL table = CreateAcceleratorTableA(keys, 2);
    setvbuf(stdout, 0, _IONBF, 0);
    memset(&c, 0, sizeof(c));
    c.style = CS_HREDRAW | CS_VREDRAW;
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleA(0);
    c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    c.hCursor = LoadCursorA(0, IDC_ARROW);
    c.lpszClassName = "notes";
    RegisterClassA(&c);
    bar = CreateMenu();
    view = CreatePopupMenu();
    AppendMenuA(file, MF_STRING, FILE_NEW, "&New\tCtrl+N");
    AppendMenuA(file, MF_STRING, FILE_ABOUT, "&About\tF1");
    AppendMenuA(file, MF_SEPARATOR, 0, 0);
    AppendMenuA(file, MF_STRING, FILE_EXIT, "E&xit");
    {
        HMENU colour = CreatePopupMenu();
        AppendMenuA(colour, MF_STRING, VIEW_RED, "&Red");
        AppendMenuA(colour, MF_STRING, VIEW_BLUE, "&Blue");
        AppendMenuA(view, MF_STRING, VIEW_LARGE, "&Large");
        AppendMenuA(view, MF_POPUP, (UINT_PTR)colour, "&Colour");
    }
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)view, "&View");
    w = CreateWindowA("notes", "Notes", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 100, 100, 520, 420, 0, bar, c.hInstance, 0);
    ShowWindow(w, SW_SHOWDEFAULT);
    UpdateWindow(w);
    while (GetMessageA(&m, 0, 0, 0) > 0) {
        if (TranslateAcceleratorA(w, table, &m) || IsDialogMessageA(w, &m)) continue;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    printf("notes done %d\n", (int)m.wParam);
    return (int)m.wParam;
}
