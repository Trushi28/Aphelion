#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <commdlg.h>
#include <stdio.h>

static UINT found;
static HWND finder;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == found) {
        const FINDREPLACEW *f = (const FINDREPLACEW *)b;
        printf("find %lx [%ls] with [%ls]\n", f->Flags & 0x7F, f->lpstrFindWhat, f->lpstrReplaceWith ? f->lpstrReplaceWith : L"");
        if (f->Flags & FR_DIALOGTERM) {
            finder = 0;
            PostQuitMessage(0);
        }
        return 0;
    }
    return DefWindowProcW(w, m, a, b);
}

static void told(const char *what, BOOL ok, const OPENFILENAMEW *o) {
    printf("%s %d error %lx [%ls] title [%ls] name at %d ending at %d kind %lu other %d\n", what, ok, CommDlgExtendedError(), ok ? o->lpstrFile : L"", ok ? o->lpstrFileTitle : L"", o->nFileOffset, o->nFileExtension, o->nFilterIndex, (o->Flags & OFN_EXTENSIONDIFFERENT) != 0);
}

static void find(HWND w, HWND (WINAPI *open)(LPFINDREPLACEW)) {
    WCHAR what[40] = L"start", with[40] = L"";
    FINDREPLACEW f = { sizeof(f) };
    MSG m;
    f.hwndOwner = w;
    f.Flags = FR_DOWN;
    f.lpstrFindWhat = what;
    f.wFindWhatLen = 40;
    f.lpstrReplaceWith = with;
    f.wReplaceWithLen = 40;
    finder = open(&f);
    printf("finder %d\n", IsWindow(finder));
    while (GetMessageW(&m, 0, 0, 0) > 0)
        if (!finder || !IsDialogMessageW(finder, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
}

int main(void) {
    static const WCHAR KINDS[] = L"Text files\0*.txt\0Pictures\0*.bmp;*.png\0Everything\0*.*\0";
    WNDCLASSW c = { 0 };
    OPENFILENAMEW o = { sizeof(o) };
    CHOOSEFONTW f = { sizeof(f) };
    CHOOSECOLORW k = { sizeof(k) };
    LOGFONTW font = { 0 };
    COLORREF own[16] = { 0 };
    WCHAR file[260] = L"", title[64], t[64];
    BOOL ok;
    HANDLE made;
    HWND w;
    setvbuf(stdout, 0, _IONBF, 0);
    found = RegisterWindowMessageW(FINDMSGSTRINGW);
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleW(0);
    c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    c.lpszClassName = L"boxes";
    RegisterClassW(&c);
    w = CreateWindowW(L"boxes", L"boxes", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 700, 500, 0, 0, c.hInstance, 0);
    CreateDirectoryW(L"C:\\boxes", 0);
    CreateDirectoryW(L"C:\\boxes\\inner", 0);
    SetCurrentDirectoryW(L"C:\\boxes");

    o.hwndOwner = w;
    o.lpstrFilter = KINDS;
    o.nFilterIndex = 1;
    o.lpstrFile = file;
    o.nMaxFile = 260;
    o.lpstrFileTitle = title;
    o.nMaxFileTitle = 64;
    o.lpstrDefExt = L"txt";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    ok = GetSaveFileNameW(&o);
    told("save", ok, &o);
    made = CreateFileW(file, GENERIC_WRITE, 0, 0, CREATE_NEW, 0, 0);
    printf("made %d\n", made != INVALID_HANDLE_VALUE);
    CloseHandle(made);
    file[0] = 0;
    told("again", GetSaveFileNameW(&o), &o);
    file[0] = 0;
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    told("open", GetOpenFileNameW(&o), &o);
    file[0] = 0;
    o.nFilterIndex = 1;
    o.lpstrInitialDir = L"C:\\boxes";
    SetCurrentDirectoryW(L"C:\\");
    told("into", GetOpenFileNameW(&o), &o);
    GetCurrentDirectoryW(64, t);
    printf("now in %ls\n", t);
    o.nMaxFile = 4;
    file[0] = 0;
    ok = GetSaveFileNameW(&o);
    printf("no room %d error %lx needs %u\n", ok, CommDlgExtendedError(), file[0]);
    printf("title %d", GetFileTitleW(L"C:\\boxes\\story.txt", title, 64));
    printf(" [%ls]", title);
    printf(" room for %d", GetFileTitleW(L"C:\\story.txt", 0, 0));
    printf(" none %d\n", GetFileTitleW(L"C:\\", title, 64));

    find(w, FindTextW);
    find(w, ReplaceTextW);

    f.hwndOwner = w;
    f.lpLogFont = &font;
    f.Flags = CF_SCREENFONTS | CF_EFFECTS | CF_INITTOLOGFONTSTRUCT;
    lstrcpyW(font.lfFaceName, L"Consolas");
    font.lfHeight = -16;
    font.lfItalic = 1;
    ok = ChooseFontW(&f);
    printf("font %d [%ls] high %ld weight %ld slanted %d points %d\n", ok, font.lfFaceName, font.lfHeight, font.lfWeight, font.lfItalic, f.iPointSize);
    k.hwndOwner = w;
    k.lpCustColors = own;
    k.rgbResult = RGB(255, 0, 0);
    k.Flags = CC_RGBINIT;
    ok = ChooseColorW(&k);
    printf("colour %d %06lx\n", ok, k.rgbResult);
    ok = ChooseColorW(&k);
    printf("colour %d %06lx\n", ok, k.rgbResult);
    DeleteFileW(L"C:\\boxes\\story.txt");
    SetCurrentDirectoryW(L"C:\\");
    RemoveDirectoryW(L"C:\\boxes\\inner");
    printf("cleared %d\n", RemoveDirectoryW(L"C:\\boxes"));
    DestroyWindow(w);
    printf("boxes done\n");
    return 6;
}
