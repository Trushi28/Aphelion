#pragma once
#include "words.hpp"

namespace pehost::gui {

constexpr u32 OFN_ASK_OVER = 2, OFN_KEEP_FOLDER = 8, OFN_MANY = 0x200, OFN_OTHER_ENDING = 0x400, OFN_PATH_EXISTS = 0x800, OFN_FILE_EXISTS = 0x1000, OFN_ASK_NEW = 0x2000, OFN_NO_CHECK = 0x100;
constexpr u32 BOX_NO_ROOM = 0x3003, BOX_NO_PRINTER = 0x1008, MOST_PATH = 520;
constexpr u32 ID_LIST = 1120, ID_NAME = 1148, ID_KIND = 1136, ID_UP = 1121, ID_PLACE = 1088;

template <class Letter>
struct FileFacts {
    u32 size;
    uptr owner, module;
    const Letter* kinds;
    Letter* own_kind;
    u32 own_room, kind;
    Letter* file;
    u32 file_room;
    Letter* title;
    u32 title_room;
    const Letter *folder, *caption;
    u32 flags;
    u16 name_at, ending_at;
    const Letter* ending;
    iptr data;
    void* hook;
    const Letter* form;
};

struct FileBox {
    const u16 *kinds, *ending, *caption;
    u32 kind, flags;
    bool saves;
    u16 folder[MOST_PATH], result[MOST_PATH];
    u16 pattern[260];
    uptr list, name, kind_box, place, up;
};
inline u32 g_box_error;

inline uptr box_part(uptr h, const char16_t* cls, const u16* text, u32 style, u32 ex, const Rect& r, u32 id, uptr font) {
    const uptr c = make_window(ex, lit(cls), text, style | WS_CHILD | WS_VISIBLE, r.left, r.top, r.w(), r.h(), h, id, 0, nullptr);
    (void)deliver(c, WM_SETFONT, font, 0);
    return c;
}
inline uptr box_font(uptr h) {
    Hold hold;
    const DialogData* d = dialog_data(h);
    const uptr font = d && d->font ? d->font : g_kit.stock[17];
    if (Window* w = window_of(h)) w->font = font;
    return font;
}
inline void box_size(uptr h, i32 w, i32 high) {
    Rect r = { 0, 0, w, high };
    (void)win32::AdjustWindowRectEx(&r, style_bits(h), 0, WS_EX_DLGMODALFRAME);
    Rect over = { 0, 0, g_screen.w, g_screen.h };
    if (const uptr owner = win32::GetWindow(h, 4)) (void)win32::GetWindowRect(owner, &over);
    (void)win32::SetWindowPos(h, 0, over.left + (over.w() - r.w()) / 2, over.top + (over.h() - r.h()) / 2, r.w(), r.h(), SWP_NOZORDER | SWP_NOACTIVATE);
}
inline void box_starts(uptr h, uptr focus, u32 usual) {
    {
        Hold hold;
        if (DialogData* d = dialog_data(h)) {
            d->focus = focus;
            d->usual = usual;
        }
    }
    (void)win32::SetFocus(focus);
    (void)deliver(focus, 0xB1, 0, -1);
}

inline bool fits(const u16* name, const u16* pattern, u32 n) {
    u32 i = 0, k = 0, star = ~0u, from = 0;
    while (name[i]) {
        if (k < n && (pattern[k] == '?' || (pattern[k] != '*' && low_letter(pattern[k]) == low_letter(name[i])))) ++i, ++k;
        else if (k < n && pattern[k] == '*') star = k++, from = i;
        else if (star != ~0u) k = star + 1, i = ++from;
        else return false;
    }
    while (k < n && pattern[k] == '*') ++k;
    return k == n;
}
inline bool fits_any(const u16* name, const u16* patterns) {
    if (!*patterns) return true;
    for (u32 at = 0; patterns[at];) {
        while (patterns[at] == ';' || patterns[at] == ' ') ++at;
        u32 n = 0;
        while (patterns[at + n] && patterns[at + n] != ';') ++n;
        const bool all = n == 3 && patterns[at] == '*' && patterns[at + 1] == '.' && patterns[at + 2] == '*';
        if (n && (all || fits(name, patterns + at, n))) return true;
        at += n;
    }
    return false;
}

inline const u16* kind_at(const u16* kinds, u32 index, bool pattern) {
    const u16* p = kinds;
    for (u32 i = 1; p && *p; ++i) {
        const u16* second = p + length_of(p) + 1;
        if (i == index) return pattern ? second : p;
        p = second + length_of(second) + 1;
    }
    return nullptr;
}

inline void show_folder(FileBox& b) {
    struct Row {
        u16* text;
        bool folder;
    };
    List<Row> rows{};
    u16 mask[MOST_PATH + 4], facts[296];
    (void)win32::lstrcpynW(mask, b.folder, MOST_PATH);
    (void)win32::PathAddBackslashW(mask);
    (void)win32::lstrcatW(mask, lit(u"*"));
    const u16* found = facts + 22;
    const uptr search = win32::FindFirstFileW(mask, reinterpret_cast<u8*>(facts));
    for (bool more = search != static_cast<uptr>(-1); more; more = win32::FindNextFileW(search, reinterpret_cast<u8*>(facts))) {
        const bool folder = facts[0] & 0x10;
        if ((found[0] == '.' && (!found[1] || (found[1] == '.' && !found[2]))) || (!folder && !fits_any(found, b.pattern))) continue;
        Hold hold;
        Row r{ static_cast<u16*>(take((length_of(found) + 2ull) * 2)), folder };
        if (!r.text) break;
        (void)win32::lstrcpyW(r.text, found);
        if (folder) (void)win32::lstrcatW(r.text, lit(u"\\"));
        u32 at = 0;
        while (at < rows.count && (rows[at].folder != folder ? rows[at].folder : words::compare(rows[at].text, r.text, ~0ull, true) <= 0)) ++at;
        if (!rows.insert(at, r)) give(r.text);
    }
    if (search != static_cast<uptr>(-1)) (void)win32::FindClose(search);
    (void)deliver(b.list, WM_SETREDRAW, 0, 0);
    (void)deliver(b.list, 0x184, 0, 0);
    for (Row& r : rows) {
        (void)deliver(b.list, 0x180, 0, reinterpret_cast<iptr>(r.text));
        Hold hold;
        give(r.text);
    }
    (void)deliver(b.list, WM_SETREDRAW, 1, 0);
    (void)win32::InvalidateRect(b.list, nullptr, 1);
    u16 line[MOST_PATH + 4] = { 'C', ':', 0 };
    (void)win32::lstrcatW(line, b.folder[1] == ':' ? b.folder + 2 : b.folder);
    (void)win32::SetWindowTextW(b.place, line);
    (void)win32::EnableWindow(b.up, length_of(b.folder[1] == ':' ? b.folder + 2 : b.folder) > 1);
    Hold hold;
    rows.drop();
}

inline bool go_to(FileBox& b, const u16* where) {
    u16 path[MOST_PATH];
    if (!win32::PathCombineW(path, b.folder, where) || !win32::PathIsDirectoryW(path)) return false;
    u32 n = length_of(path);
    while (n > 1 && words::slash(path[n - 1]) && path[n - 2] != ':') path[--n] = 0;
    (void)win32::lstrcpynW(b.folder, path, MOST_PATH);
    show_folder(b);
    return true;
}

inline i32 box_asks(uptr h, const FileBox& b, const u16* path, const char16_t* words, u32 type) {
    u16 line[MOST_PATH + 80];
    (void)win32::wsprintfW(line, lit(words), win32::PathFindFileNameW(path));
    return win32::MessageBoxW(h, line, b.caption, type);
}

inline void accept_name(uptr h, FileBox& b, const u16* text) {
    u16 path[MOST_PATH];
    if (!*text) return;
    if (win32::StrChrW(text, '*') || win32::StrChrW(text, '?')) {
        (void)win32::lstrcpynW(b.pattern, text, 260);
        show_folder(b);
        return;
    }
    if (go_to(b, text)) {
        (void)win32::SetWindowTextW(b.name, lit(u""));
        return;
    }
    if (!win32::PathCombineW(path, b.folder, text) || length_of(path) >= 258) return;
    if (b.ending && !*win32::PathFindExtensionW(path) && length_of(path) + length_of(b.ending) + 2 < 260 && (b.saves || !win32::PathFileExistsW(path))) {
        (void)win32::lstrcatW(path, lit(u"."));
        (void)win32::lstrcatW(path, b.ending);
        if (!b.saves && !win32::PathFileExistsW(path)) (void)win32::PathCombineW(path, b.folder, text);
    }
    const bool there = win32::PathFileExistsW(path);
    if (there && b.saves && b.flags & OFN_ASK_OVER && box_asks(h, b, path, u"%s is there already.\nReplace it?", 0x34) != 6) return;
    if (!there && !b.saves && b.flags & OFN_FILE_EXISTS) return (void)box_asks(h, b, path, u"%s was not found.\nCheck the name and try again.", 0x30);
    if (!there && !b.saves && b.flags & OFN_ASK_NEW && box_asks(h, b, path, u"%s is not there.\nMake it?", 0x24) != 6) return;
    if (!there && b.flags & (OFN_PATH_EXISTS | OFN_FILE_EXISTS)) {
        u16 folder[MOST_PATH];
        (void)win32::lstrcpynW(folder, path, MOST_PATH);
        (void)win32::PathRemoveFileSpecW(folder);
        if (*folder && !win32::PathIsDirectoryW(folder)) return (void)box_asks(h, b, folder, u"There is no folder %s.", 0x30);
    }
    if (path[0] == '\\' && path[1] != '\\') (void)win32::lstrcpyW(b.result, lit(u"C:"));
    else b.result[0] = 0;
    (void)win32::lstrcatW(b.result, path);
    (void)win32::EndDialog(h, 1);
}

PEHOST_WINAPI inline iptr file_proc(uptr h, u32 message, uptr wp, iptr lp) {
    FileBox* b = reinterpret_cast<FileBox*>(message == WM_INITDIALOG ? lp : win32::GetWindowLongPtrW(h, DWLP_USER));
    if (!b) return 0;
    if (message == WM_INITDIALOG) {
        (void)write_long(h, DWLP_USER, lp, sizeof(iptr), true);
        const uptr font = box_font(h);
        const i32 w = px(540), high = px(400), pad = px(14), row = px(26), word = px(70), button = px(92), right = w - pad;
        box_size(h, w, high);
        b->up = box_part(h, u"BUTTON", lit(u"&Up"), WS_TABSTOP, 0, { pad, pad, pad + px(56), pad + row }, ID_UP, font);
        b->place = box_part(h, u"STATIC", nullptr, 0x80 | 0x4000 | 0x200, 0, { pad + px(68), pad, right, pad + row }, ID_PLACE, font);
        b->list = box_part(h, u"LISTBOX", nullptr, WS_TABSTOP | WS_VSCROLL | 1 | 0x100, 0x200, { pad, pad + row + px(8), right, high - pad - 2 * row - px(18) }, ID_LIST, font);
        const i32 first = high - pad - 2 * row - px(8), second = high - pad - row;
        (void)box_part(h, u"STATIC", lit(u"&Name:"), 0x200, 0, { pad, first, pad + word, first + row }, 0xFFFF, font);
        b->name = box_part(h, u"EDIT", b->result, WS_TABSTOP | 0x80, 0x200, { pad + word, first, right - button - px(12), first + row }, ID_NAME, font);
        (void)box_part(h, u"STATIC", lit(u"&Kind:"), 0x200, 0, { pad, second, pad + word, second + row }, 0xFFFF, font);
        b->kind_box = box_part(h, u"COMBOBOX", nullptr, WS_TABSTOP | WS_VSCROLL | 3, 0, { pad + word, second, right - button - px(12), second + px(200) }, ID_KIND, font);
        (void)box_part(h, u"BUTTON", lit(b->saves ? u"&Save" : u"&Open"), WS_TABSTOP | 1, 0, { right - button, first, right, first + row }, IDOK, font);
        (void)box_part(h, u"BUTTON", lit(u"Cancel"), WS_TABSTOP, 0, { right - button, second, right, second + row }, IDCANCEL, font);
        for (u32 i = 1; const u16* t = kind_at(b->kinds, i, false); ++i) (void)deliver(b->kind_box, 0x143, 0, reinterpret_cast<iptr>(t));
        if (deliver(b->kind_box, 0x146, 0, 0) == 0) (void)deliver(b->kind_box, 0x143, 0, reinterpret_cast<iptr>(u"All files"));
        (void)deliver(b->kind_box, 0x14E, b->kind ? b->kind - 1 : 0, 0);
        (void)win32::SetWindowTextW(h, b->caption);
        show_folder(*b);
        box_starts(h, b->name, IDOK);
        return 0;
    }
    if (message != WM_COMMAND) return 0;
    const u32 id = static_cast<u32>(wp & 0xFFFF), code = static_cast<u32>(wp >> 16 & 0xFFFF);
    u16 text[MOST_PATH] = {};
    const auto chosen = [&] {
        const iptr at = deliver(b->list, 0x188, 0, 0);
        const iptr n = at < 0 ? -1 : deliver(b->list, 0x18A, static_cast<uptr>(at), 0);
        if (n > 0 && n < static_cast<iptr>(MOST_PATH)) (void)deliver(b->list, 0x189, static_cast<uptr>(at), reinterpret_cast<iptr>(text));
        const u32 k = length_of(text);
        return k && words::slash(text[k - 1]);
    };
    switch (id) {
        case ID_UP: (void)go_to(*b, lit(u"..")); break;
        case ID_LIST:
            if (code == 1 && !chosen() && *text) (void)win32::SetWindowTextW(b->name, text);
            if (code == 2) {
                (void)chosen();
                accept_name(h, *b, text);
            }
            break;
        case ID_KIND:
            if (code == 1) {
                b->kind = static_cast<u32>(deliver(b->kind_box, 0x147, 0, 0)) + 1;
                const u16* p = kind_at(b->kinds, b->kind, true);
                (void)win32::lstrcpynW(b->pattern, p ? p : lit(u""), 260);
                show_folder(*b);
            }
            break;
        case IDOK:
            if (win32::GetFocus() != b->list || !chosen()) (void)win32::GetWindowTextW(b->name, text, MOST_PATH);
            accept_name(h, *b, text);
            break;
        case IDCANCEL: (void)win32::EndDialog(h, 0); break;
        default: return 0;
    }
    return 1;
}

inline i32 ask_file(FileFacts<u16>& f, bool saves) {
    g_box_error = 0;
    if (f.size < 76 || !f.file) return g_box_error = 1, 0;
    FileBox* b = static_cast<FileBox*>(take(sizeof(FileBox)));
    if (!b) return g_box_error = 2, 0;
    __builtin_memset(static_cast<void*>(b), 0, sizeof(*b));
    b->kinds = f.kinds;
    b->ending = f.ending;
    b->caption = f.caption && *f.caption ? f.caption : lit(saves ? u"Save as" : u"Open");
    b->kind = f.kind ? f.kind : 1;
    b->flags = f.flags;
    b->saves = saves;
    if (const u16* p = kind_at(f.kinds, b->kind, true)) (void)win32::lstrcpynW(b->pattern, p, 260);
    u16 given[MOST_PATH] = {};
    if (f.file_room) (void)win32::lstrcpynW(given, f.file, static_cast<i32>(least(static_cast<i32>(f.file_room), static_cast<i32>(MOST_PATH))));
    const u16* name = win32::PathFindFileNameW(given);
    (void)win32::lstrcpynW(b->result, name, MOST_PATH);
    if (name != given) {
        given[name - given] = 0;
        (void)win32::PathCombineW(b->folder, given, nullptr);
    }
    if (!win32::PathIsDirectoryW(b->folder) && f.folder && *f.folder) (void)win32::GetFullPathNameW(f.folder, MOST_PATH, b->folder, nullptr);
    if (!win32::PathIsDirectoryW(b->folder)) (void)win32::GetCurrentDirectoryW(MOST_PATH, b->folder);
    const bool ok = run_dialog(0, EMPTY_DIALOG, sizeof(EMPTY_DIALOG), f.owner, file_proc, reinterpret_cast<iptr>(b), true) == 1;
    i32 r = 0;
    if (ok) {
        const u32 n = length_of(b->result);
        const u16 *at = win32::PathFindFileNameW(b->result), *dot = win32::PathFindExtensionW(b->result);
        if (n + 1 + ((f.flags & OFN_MANY) != 0) > f.file_room) {
            g_box_error = BOX_NO_ROOM;
            if (f.file_room) f.file[0] = static_cast<u16>(n + 1);
        } else {
            (void)win32::lstrcpyW(f.file, b->result);
            if (f.flags & OFN_MANY) f.file[n + 1] = 0;
            if (f.title && f.title_room) (void)win32::lstrcpynW(f.title, at, static_cast<i32>(f.title_room));
            f.name_at = static_cast<u16>(at - b->result);
            f.ending_at = *dot ? static_cast<u16>(dot + 1 - b->result) : static_cast<u16>(n);
            f.kind = b->kind;
            f.flags &= ~OFN_OTHER_ENDING;
            if (f.ending && *dot && words::compare(dot + 1, f.ending, ~0ull, true)) f.flags |= OFN_OTHER_ENDING;
            if (!(f.flags & OFN_KEEP_FOLDER)) (void)win32::SetCurrentDirectoryW(b->folder);
            r = 1;
        }
    }
    give(b);
    return r;
}

inline u16* wide_pairs(const char* t) {
    if (!t) return nullptr;
    u32 n = 0;
    while (t[n] || t[n + 1]) ++n;
    const Wide w(t, static_cast<i32>(n));
    u16* to = static_cast<u16*>(take((w.count + 2ull) * 2));
    if (!to) return nullptr;
    if (w.count) __builtin_memcpy(to, w.at, w.count * 2ull);
    to[w.count] = to[w.count + 1] = 0;
    return to;
}
inline i32 ask_file(FileFacts<char>& f, bool saves) {
    g_box_error = 0;
    if (f.size < 76 || !f.file) return g_box_error = 1, 0;
    const Wide folder(f.folder), caption(f.caption), ending(f.ending), before(f.file_room ? f.file : "");
    u16* kinds = wide_pairs(f.kinds);
    u16 file[MOST_PATH] = {}, title[260] = {};
    (void)win32::lstrcpynW(file, before, MOST_PATH);
    FileFacts<u16> w{ f.size, f.owner, f.module, kinds, nullptr, 0, f.kind, file, MOST_PATH, title, 260, folder, caption, f.flags, 0, 0, ending, 0, nullptr, nullptr };
    i32 r = ask_file(w, saves);
    if (r) {
        char bytes[MOST_PATH * 3];
        const u32 n = to_bytes(file, length_of(file), bytes, sizeof(bytes));
        if (n + 1 + ((f.flags & OFN_MANY) != 0) > f.file_room) {
            g_box_error = BOX_NO_ROOM;
            r = 0;
        } else {
            __builtin_memcpy(f.file, bytes, n + 1);
            if (f.flags & OFN_MANY) f.file[n + 1] = 0;
            if (f.title && f.title_room) (void)to_bytes(title, length_of(title), f.title, f.title_room);
            f.name_at = static_cast<u16>(to_bytes(file, w.name_at, bytes, sizeof(bytes)));
            f.ending_at = static_cast<u16>(to_bytes(file, w.ending_at, bytes, sizeof(bytes)));
            f.kind = w.kind;
            f.flags = w.flags;
        }
    }
    give(kinds);
    return r;
}

template <class Letter>
struct FindFacts {
    u32 size;
    uptr owner, module;
    u32 flags;
    Letter *what, *with;
    u16 what_room, with_room;
    iptr data;
    void* hook;
    const Letter* form;
};
constexpr u32 FR_DOWN = 1, FR_WHOLE = 2, FR_CASE = 4, FR_NEXT = 8, FR_REPLACE = 0x10, FR_ALL = 0x20, FR_ENDS = 0x40, FR_NO_WAY = 0x400, FR_NO_CASE = 0x800, FR_NO_WHOLE = 0x1000, FR_HIDE_WAY = 0x4000, FR_HIDE_CASE = 0x8000, FR_HIDE_WHOLE = 0x10000;
constexpr u32 ID_WHAT = 1152, ID_WITH = 1153, ID_WHOLE = 1040, ID_CASE = 1041, ID_UPWARD = 1056, ID_DOWNWARD = 1057, ID_REPLACE = 1024, ID_ALL = 1025;

struct FindBox {
    void* facts;
    bool narrow, replaces;
};

template <class Letter>
void find_says(uptr h, FindFacts<Letter>& f, u32 what) {
    f.flags &= ~(FR_NEXT | FR_REPLACE | FR_ALL | FR_ENDS);
    f.flags |= what;
    if (what != FR_ENDS) {
        const auto read = [&](u32 id, Letter* to, u32 room) {
            u16 line[512];
            if (!to || !room) return;
            const u32 n = static_cast<u32>(win32::GetDlgItemTextW(h, static_cast<i32>(id), line, 512));
            if constexpr (sizeof(Letter) == 1) (void)to_bytes(line, n, to, room);
            else (void)win32::lstrcpynW(to, line, static_cast<i32>(room));
        };
        read(ID_WHAT, f.what, f.what_room);
        read(ID_WITH, f.with, f.with_room);
        const auto flag = [&](u32 id, u32 bit) {
            if (win32::GetDlgItem(h, static_cast<i32>(id))) f.flags = win32::IsDlgButtonChecked(h, static_cast<i32>(id)) ? f.flags | bit : f.flags & ~bit;
        };
        flag(ID_CASE, FR_CASE);
        flag(ID_WHOLE, FR_WHOLE);
        flag(ID_DOWNWARD, FR_DOWN);
    }
    (void)deliver(f.owner, win32::RegisterWindowMessageW(lit(u"commdlg_FindReplace")), 0, reinterpret_cast<iptr>(&f));
}

PEHOST_WINAPI inline iptr find_proc(uptr h, u32 message, uptr wp, iptr lp) {
    FindBox* b = reinterpret_cast<FindBox*>(message == WM_INITDIALOG ? lp : win32::GetWindowLongPtrW(h, DWLP_USER));
    if (!b) return 0;
    const auto say = [&](u32 what) {
        if (b->narrow) find_says(h, *static_cast<FindFacts<char>*>(b->facts), what);
        else find_says(h, *static_cast<FindFacts<u16>*>(b->facts), what);
    };
    if (message == WM_INITDIALOG) {
        (void)write_long(h, DWLP_USER, lp, sizeof(iptr), true);
        const uptr font = box_font(h);
        const u32 flags = b->narrow ? static_cast<FindFacts<char>*>(b->facts)->flags : static_cast<FindFacts<u16>*>(b->facts)->flags;
        const i32 w = px(440), pad = px(14), row = px(26), gap = px(8), word = px(76), button = px(96), right = w - pad, field = right - button - px(12);
        const i32 high = pad * 2 + row * (b->replaces ? 4 : 3) + gap * (b->replaces ? 3 : 2);
        box_size(h, w, high);
        const auto line = [&](i32 n) { return pad + n * (row + gap); };
        const auto field_of = [&](i32 n, const char16_t* label, u32 id, bool with) {
            Wide wide(b->narrow ? (with ? static_cast<FindFacts<char>*>(b->facts)->with : static_cast<FindFacts<char>*>(b->facts)->what) : nullptr);
            const u16* text = b->narrow ? wide.at : with ? static_cast<FindFacts<u16>*>(b->facts)->with : static_cast<FindFacts<u16>*>(b->facts)->what;
            (void)box_part(h, u"STATIC", lit(label), 0x200, 0, { pad, line(n), pad + word, line(n) + row }, 0xFFFF, font);
            return box_part(h, u"EDIT", text, WS_TABSTOP | 0x80, 0x200, { pad + word, line(n), field, line(n) + row }, id, font);
        };
        const uptr first = field_of(0, u"Fi&nd:", ID_WHAT, false);
        if (b->replaces) (void)field_of(1, u"Re&place:", ID_WITH, true);
        i32 n = 0;
        (void)box_part(h, u"BUTTON", lit(u"&Find next"), WS_TABSTOP | 1, 0, { right - button, line(n), right, line(n) + row }, IDOK, font);
        if (b->replaces) {
            ++n;
            (void)box_part(h, u"BUTTON", lit(u"&Replace"), WS_TABSTOP, 0, { right - button, line(n), right, line(n) + row }, ID_REPLACE, font);
            ++n;
            (void)box_part(h, u"BUTTON", lit(u"Replace &all"), WS_TABSTOP, 0, { right - button, line(n), right, line(n) + row }, ID_ALL, font);
        }
        ++n;
        (void)box_part(h, u"BUTTON", lit(u"Cancel"), WS_TABSTOP, 0, { right - button, line(n), right, line(n) + row }, IDCANCEL, font);
        const i32 low = high - pad - row;
        i32 at = low;
        if (!(flags & FR_HIDE_CASE)) (void)box_part(h, u"BUTTON", lit(u"Match &case"), WS_TABSTOP | 3 | (flags & FR_NO_CASE ? WS_DISABLED : 0), 0, { pad, at, pad + px(130), at + row }, ID_CASE, font);
        at -= row;
        if (!(flags & FR_HIDE_WHOLE)) (void)box_part(h, u"BUTTON", lit(u"&Whole words"), WS_TABSTOP | 3 | (flags & FR_NO_WHOLE ? WS_DISABLED : 0), 0, { pad, at, pad + px(130), at + row }, ID_WHOLE, font);
        if (!(flags & FR_HIDE_WAY) && !b->replaces) {
            (void)box_part(h, u"BUTTON", lit(u"&Up"), WS_TABSTOP | WS_GROUP | 9 | (flags & FR_NO_WAY ? WS_DISABLED : 0), 0, { pad + px(150), low, pad + px(204), low + row }, ID_UPWARD, font);
            (void)box_part(h, u"BUTTON", lit(u"&Down"), 9 | (flags & FR_NO_WAY ? WS_DISABLED : 0), 0, { pad + px(210), low, pad + px(290), low + row }, ID_DOWNWARD, font);
            (void)win32::CheckRadioButton(h, ID_UPWARD, ID_DOWNWARD, flags & FR_DOWN ? ID_DOWNWARD : ID_UPWARD);
        }
        (void)win32::CheckDlgButton(h, ID_CASE, (flags & FR_CASE) != 0);
        (void)win32::CheckDlgButton(h, ID_WHOLE, (flags & FR_WHOLE) != 0);
        (void)win32::SetWindowTextW(h, lit(b->replaces ? u"Replace" : u"Find"));
        box_starts(h, first, IDOK);
        return 0;
    }
    if (message == WM_NCDESTROY) {
        (void)write_long(h, DWLP_USER, 0, sizeof(iptr), true);
        give(b);
        return 0;
    }
    if (message != WM_COMMAND) return 0;
    switch (wp & 0xFFFF) {
        case IDOK: say(FR_NEXT); return 1;
        case ID_REPLACE: say(FR_REPLACE); return 1;
        case ID_ALL: say(FR_ALL); return 1;
        case IDCANCEL:
            say(FR_ENDS);
            (void)win32::DestroyWindow(h);
            return 1;
        default: return 0;
    }
}
template <class Letter>
uptr open_find(FindFacts<Letter>* f, bool replaces) {
    g_box_error = 0;
    if (!f || !f->owner || !f->what) return g_box_error = 1, 0;
    FindBox* b = static_cast<FindBox*>(take(sizeof(FindBox)));
    if (!b) return g_box_error = 2, 0;
    *b = { f, sizeof(Letter) == 1, replaces };
    const uptr h = make_dialog(0, EMPTY_DIALOG, sizeof(EMPTY_DIALOG), f->owner, find_proc, reinterpret_cast<iptr>(b), true, false);
    if (h) (void)win32::ShowWindow(h, 5);
    return h;
}

struct FontFactsBox {
    u32 size;
    uptr owner, dc;
    LogFont* font;
    i32 points;
    u32 flags, ink;
    iptr data;
    void* hook;
    const u16* form;
    uptr module;
    u16* style;
    u16 type, pad;
    i32 least_, most_;
};
constexpr u32 ID_FACE = 1137, ID_SIZE = 1138, ID_BOLD = 1042, ID_SLANT = 1043, ID_UNDER = 1044, ID_SAMPLE = 1092;

inline void show_sample(uptr h, FontFactsBox& f, bool keep) {
    u16 line[32] = {};
    const iptr at = deliver(win32::GetDlgItem(h, ID_FACE), 0x188, 0, 0);
    if (at >= 0) (void)deliver(win32::GetDlgItem(h, ID_FACE), 0x189, static_cast<uptr>(at), reinterpret_cast<iptr>(line));
    const i32 points = within(static_cast<i32>(win32::GetDlgItemInt(h, ID_SIZE, nullptr, 0)), 4, 144);
    LogFont font = plain_font(-scaled(points, dots_per_inch(), 72), win32::IsDlgButtonChecked(h, ID_BOLD) ? 700 : 400, 0, "");
    font.italic = static_cast<u8>(win32::IsDlgButtonChecked(h, ID_SLANT));
    font.underline = static_cast<u8>(win32::IsDlgButtonChecked(h, ID_UNDER));
    (void)win32::lstrcpynW(font.name, line, 32);
    if (keep) {
        *f.font = font;
        f.points = points * 10;
        return;
    }
    const uptr fresh = win32::CreateFontIndirectW(&font), sample = win32::GetDlgItem(h, ID_SAMPLE);
    const uptr old = static_cast<uptr>(deliver(sample, WM_GETFONT, 0, 0));
    (void)deliver(sample, WM_SETFONT, fresh, 1);
    if (win32::GetPropW(h, lit(u"sample"))) (void)win32::DeleteObject(old);
    (void)win32::SetPropW(h, lit(u"sample"), fresh);
}

PEHOST_WINAPI inline i32 add_face(const win32::FontFactsW* f, const win32::NewMetricsW*, u32, iptr list) { return (void)deliver(static_cast<uptr>(list), 0x180, 0, reinterpret_cast<iptr>(f->log.name)), 1; }

PEHOST_WINAPI inline iptr font_proc(uptr h, u32 message, uptr wp, iptr lp) {
    FontFactsBox* f = reinterpret_cast<FontFactsBox*>(message == WM_INITDIALOG ? lp : win32::GetWindowLongPtrW(h, DWLP_USER));
    if (!f) return 0;
    if (message == WM_INITDIALOG) {
        (void)write_long(h, DWLP_USER, lp, sizeof(iptr), true);
        const uptr font = box_font(h);
        const i32 w = px(420), high = px(330), pad = px(14), row = px(26), right = w - pad, button = px(92), low = high - pad - row;
        box_size(h, w, high);
        const uptr faces = box_part(h, u"LISTBOX", nullptr, WS_TABSTOP | WS_VSCROLL | 1 | 2 | 0x100, 0x200, { pad, pad, pad + px(200), pad + px(150) }, ID_FACE, font);
        const i32 side = pad + px(216);
        (void)box_part(h, u"STATIC", lit(u"&Size:"), 0x200, 0, { side, pad, side + px(50), pad + row }, 0xFFFF, font);
        const uptr size = box_part(h, u"COMBOBOX", nullptr, WS_TABSTOP | WS_VSCROLL | 2, 0, { side + px(50), pad, right, pad + px(220) }, ID_SIZE, font);
        (void)box_part(h, u"BUTTON", lit(u"&Bold"), WS_TABSTOP | 3, 0, { side, pad + px(40), right, pad + px(66) }, ID_BOLD, font);
        (void)box_part(h, u"BUTTON", lit(u"&Italic"), WS_TABSTOP | 3, 0, { side, pad + px(68), right, pad + px(94) }, ID_SLANT, font);
        if (f->flags & 0x100) (void)box_part(h, u"BUTTON", lit(u"&Underlined"), WS_TABSTOP | 3, 0, { side, pad + px(96), right, pad + px(122) }, ID_UNDER, font);
        (void)box_part(h, u"STATIC", lit(u"Aa Bb Yy Zz 123"), 1 | 0x200 | WS_BORDER, 0, { pad, pad + px(162), right, low - px(12) }, ID_SAMPLE, font);
        (void)box_part(h, u"BUTTON", lit(u"OK"), WS_TABSTOP | 1, 0, { right - 2 * button - px(8), low, right - button - px(8), low + row }, IDOK, font);
        (void)box_part(h, u"BUTTON", lit(u"Cancel"), WS_TABSTOP, 0, { right - button, low, right, low + row }, IDCANCEL, font);
        const uptr dc = win32::GetDC(h);
        LogFont all{};
        (void)win32::EnumFontFamiliesExW(dc, &all, reinterpret_cast<void*>(&add_face), static_cast<iptr>(faces), 0);
        (void)win32::ReleaseDC(h, dc);
        for (const u32 v : { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72 }) {
            u16 t[8];
            (void)win32::wsprintfW(t, lit(u"%u"), v);
            (void)deliver(size, 0x143, 0, reinterpret_cast<iptr>(t));
        }
        const bool given = (f->flags & 0x40) && f->font;
        const i32 high_ = given ? (f->font->height < 0 ? -f->font->height : f->font->height) : 0;
        (void)win32::SetDlgItemInt(h, ID_SIZE, high_ ? static_cast<u32>(scaled(high_, 72, dots_per_inch())) : 10, 0);
        if (deliver(faces, 0x18C, static_cast<uptr>(-1), reinterpret_cast<iptr>(given ? f->font->name : lit(u"Segoe UI"))) < 0) (void)deliver(faces, 0x186, 0, 0);
        (void)win32::CheckDlgButton(h, ID_BOLD, given && f->font->weight > 550);
        (void)win32::CheckDlgButton(h, ID_SLANT, given && f->font->italic);
        if (f->flags & 0x100) (void)win32::CheckDlgButton(h, ID_UNDER, given && f->font->underline);
        (void)win32::SetWindowTextW(h, lit(u"Font"));
        show_sample(h, *f, false);
        box_starts(h, faces, IDOK);
        return 0;
    }
    if (message != WM_COMMAND) return 0;
    const u32 id = static_cast<u32>(wp & 0xFFFF), code = static_cast<u32>(wp >> 16 & 0xFFFF);
    switch (id) {
        case IDOK: show_sample(h, *f, true); (void)win32::EndDialog(h, 1); return 1;
        case IDCANCEL: (void)win32::EndDialog(h, 0); return 1;
        case ID_SIZE:
            if (code == 1) {
                u16 t[8] = {};
                const uptr size = win32::GetDlgItem(h, ID_SIZE);
                (void)deliver(size, 0x148, static_cast<uptr>(deliver(size, 0x147, 0, 0)), reinterpret_cast<iptr>(t));
                (void)win32::SetWindowTextW(size, t);
            }
            if (code == 1 || code == 5) show_sample(h, *f, false);
            return 1;
        case ID_FACE: case ID_BOLD: case ID_SLANT: case ID_UNDER: show_sample(h, *f, false); return 1;
        default: return 0;
    }
}

struct ColourFacts {
    u32 size;
    uptr owner, module;
    u32 chosen;
    u32* own;
    u32 flags;
    iptr data;
    void* hook;
    const void* form;
};
constexpr u32 BASIC_COLOURS[48] = {
    0x8080FF, 0x80FFFF, 0x80FF80, 0x80FF00, 0xFFFF80, 0xFF8000, 0xC080FF, 0xFF80FF, 0x0000FF, 0x00FFFF, 0x00FF80, 0x40FF00, 0xFFFF00, 0xC08000, 0xC08080, 0xFF00FF,
    0x404080, 0x4080FF, 0x00FF00, 0x808000, 0x804000, 0xFF8080, 0x400080, 0x8000FF, 0x000080, 0x0080FF, 0x008000, 0x408000, 0xFF0000, 0xA00000, 0x800080, 0xFF0080,
    0x000040, 0x004080, 0x004000, 0x404000, 0x800000, 0x400000, 0x400040, 0x800040, 0x000000, 0x008080, 0x408080, 0x808080, 0x808040, 0xC0C0C0, 0x400040, 0xFFFFFF,
};
inline Rect colour_place(u32 i) {
    const i32 x = px(16) + static_cast<i32>(i % 8) * px(36), y = px(16) + static_cast<i32>(i / 8) * px(30) + (i >= 48 ? px(10) : 0);
    return { x, y, x + px(30), y + px(24) };
}
PEHOST_WINAPI inline iptr colour_proc(uptr h, u32 message, uptr wp, iptr lp) {
    ColourFacts* f = reinterpret_cast<ColourFacts*>(message == WM_INITDIALOG ? lp : win32::GetWindowLongPtrW(h, DWLP_USER));
    if (!f) return 0;
    const u32 count = f->own ? 64 : 48;
    const auto colour = [&](u32 i) { return i < 48 ? BASIC_COLOURS[i] : f->own[i - 48] & 0xFFFFFF; };
    switch (message) {
        case WM_INITDIALOG: {
            (void)write_long(h, DWLP_USER, lp, sizeof(iptr), true);
            const uptr font = box_font(h);
            const i32 w = px(312), low = colour_place(count - 1).bottom + px(14), row = px(26), button = px(92);
            if (!(f->flags & 1)) f->chosen = 0;
            box_size(h, w, low + row + px(14));
            const uptr ok = box_part(h, u"BUTTON", lit(u"OK"), WS_TABSTOP | 1, 0, { w - px(24) - 2 * button, low, w - px(24) - button, low + row }, IDOK, font);
            (void)box_part(h, u"BUTTON", lit(u"Cancel"), WS_TABSTOP, 0, { w - px(16) - button, low, w - px(16), low + row }, IDCANCEL, font);
            (void)win32::SetWindowTextW(h, lit(u"Colour"));
            box_starts(h, ok, IDOK);
            return 0;
        }
        case WM_PAINT: {
            PaintFacts p;
            const uptr dc = win32::BeginPaint(h, &p);
            for (u32 i = 0; i < count; ++i) {
                Rect r = colour_place(i);
                const uptr brush = win32::CreateSolidBrush(colour(i)), edge = win32::CreateSolidBrush(colour(i) == f->chosen ? 0xF06030 : 0xB0A8A0);
                const Rect out = r.grown(colour(i) == f->chosen ? px(3) : px(1), colour(i) == f->chosen ? px(3) : px(1));
                (void)win32::FillRect(dc, &out, edge);
                (void)win32::FillRect(dc, &r, brush);
                (void)win32::DeleteObject(brush);
                (void)win32::DeleteObject(edge);
            }
            (void)win32::EndPaint(h, &p);
            return 1;
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            for (u32 i = 0; i < count; ++i)
                if (colour_place(i).holds(low_of(lp), high_of(lp))) {
                    f->chosen = colour(i);
                    (void)win32::InvalidateRect(h, nullptr, 1);
                    if (message == WM_LBUTTONDBLCLK) (void)win32::EndDialog(h, 1);
                }
            return 1;
        case WM_COMMAND:
            if ((wp & 0xFFFF) != IDOK && (wp & 0xFFFF) != IDCANCEL) return 0;
            (void)win32::EndDialog(h, (wp & 0xFFFF) == IDOK);
            return 1;
        default: return 0;
    }
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(i32) GetOpenFileNameW(gui::FileFacts<u16>* f) { return f ? gui::ask_file(*f, false) : 0; }
W32(i32) GetOpenFileNameA(gui::FileFacts<char>* f) { return f ? gui::ask_file(*f, false) : 0; }
W32(i32) GetSaveFileNameW(gui::FileFacts<u16>* f) { return f ? gui::ask_file(*f, true) : 0; }
W32(i32) GetSaveFileNameA(gui::FileFacts<char>* f) { return f ? gui::ask_file(*f, true) : 0; }
W32(i16) GetFileTitleW(const u16* path, u16* out, u16 room) {
    const u16* name = path ? PathFindFileNameW(path) : nullptr;
    const u32 n = gui::length_of(name) + 1;
    if (n < 2 || words::slash(name[n - 2]) || name[n - 2] == ':' || StrChrW(name, '*')) return -1;
    if (!out || room < n) return static_cast<i16>(n);
    (void)lstrcpyW(out, name);
    return 0;
}
W32(uptr) FindTextW(gui::FindFacts<u16>* f) { return gui::open_find(f, false); }
W32(uptr) FindTextA(gui::FindFacts<char>* f) { return gui::open_find(f, false); }
W32(uptr) ReplaceTextW(gui::FindFacts<u16>* f) { return gui::open_find(f, true); }
W32(uptr) ReplaceTextA(gui::FindFacts<char>* f) { return gui::open_find(f, true); }
W32(i32) ChooseFontW(gui::FontFactsBox* f) {
    gui::g_box_error = 0;
    if (!f || !f->font) return gui::g_box_error = 1, 0;
    return gui::run_dialog(0, gui::EMPTY_DIALOG, sizeof(gui::EMPTY_DIALOG), f->owner, gui::font_proc, reinterpret_cast<iptr>(f), true) == 1;
}
W32(i32) ChooseColorW(gui::ColourFacts* f) {
    gui::g_box_error = 0;
    if (!f) return gui::g_box_error = 1, 0;
    const u32 before = f->chosen;
    const bool ok = gui::run_dialog(0, gui::EMPTY_DIALOG, sizeof(gui::EMPTY_DIALOG), f->owner, gui::colour_proc, reinterpret_cast<iptr>(f), true) == 1;
    if (!ok) f->chosen = before;
    return ok;
}
W32(i32) ChooseColorA(gui::ColourFacts* f) { return ChooseColorW(f); }
W32(i32) PrintDlgW(void*) { return gui::g_box_error = gui::BOX_NO_PRINTER, 0; }
W32(i32) PageSetupDlgW(void*) { return gui::g_box_error = gui::BOX_NO_PRINTER, 0; }
W32(u32) CommDlgExtendedError() { return gui::g_box_error; }

W32(i32) StartDocW(uptr, const void*) { return static_cast<i32>(gui::fail(ERROR_NOT_SUPPORTED)) - 1; }
W32(i32) StartPage(uptr) { return -1; }
W32(i32) EndPage(uptr) { return -1; }
W32(i32) EndDoc(uptr) { return -1; }
W32(i32) AbortDoc(uptr) { return -1; }
W32(i32) SetAbortProc(uptr, void*) { return 1; }

#undef W32

}
