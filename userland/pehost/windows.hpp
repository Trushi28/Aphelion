#pragma once
#include "pane.hpp"

namespace pehost::gui {

constexpr u8 WINDOW = 40, MENU = 41, KEYS = 42, DEFER = 43;

constexpr u32 WS_POPUP = 0x80000000u, WS_CHILD = 0x40000000, WS_MINIMIZE = 0x20000000, WS_VISIBLE = 0x10000000, WS_DISABLED = 0x08000000, WS_CLIPSIBLINGS = 0x04000000, WS_CLIPCHILDREN = 0x02000000, WS_MAXIMIZE = 0x01000000,
              WS_CAPTION = 0x00C00000, WS_BORDER = 0x00800000, WS_DLGFRAME = 0x00400000, WS_VSCROLL = 0x00200000, WS_HSCROLL = 0x00100000, WS_SYSMENU = 0x00080000, WS_THICKFRAME = 0x00040000, WS_GROUP = 0x00020000,
              WS_TABSTOP = 0x00010000;
constexpr u32 WS_EX_DLGMODALFRAME = 1, WS_EX_TOPMOST = 8, WS_EX_TRANSPARENT = 0x20, WS_EX_TOOLWINDOW = 0x80, WS_EX_WINDOWEDGE = 0x100, WS_EX_CLIENTEDGE = 0x200, WS_EX_RIGHT = 0x1000, WS_EX_CONTROLPARENT = 0x10000,
              WS_EX_STATICEDGE = 0x20000, WS_EX_NOACTIVATE = 0x08000000;
constexpr u32 CS_VREDRAW = 1, CS_HREDRAW = 2, CS_DBLCLKS = 8, CS_OWNDC = 0x20, CS_CLASSDC = 0x40, CS_PARENTDC = 0x80, CS_GLOBALCLASS = 0x4000;

constexpr u32 WM_NULL = 0, WM_CREATE = 1, WM_DESTROY = 2, WM_MOVE = 3, WM_SIZE = 5, WM_ACTIVATE = 6, WM_SETFOCUS = 7, WM_KILLFOCUS = 8, WM_ENABLE = 0xA, WM_SETREDRAW = 0xB, WM_SETTEXT = 0xC, WM_GETTEXT = 0xD, WM_GETTEXTLENGTH = 0xE,
              WM_PAINT = 0xF, WM_CLOSE = 0x10, WM_QUERYENDSESSION = 0x11, WM_QUIT = 0x12, WM_QUERYOPEN = 0x13, WM_ERASEBKGND = 0x14, WM_SHOWWINDOW = 0x18, WM_SETTINGCHANGE = 0x1A, WM_ACTIVATEAPP = 0x1C, WM_CANCELMODE = 0x1F,
              WM_SETCURSOR = 0x20, WM_MOUSEACTIVATE = 0x21, WM_GETMINMAXINFO = 0x24, WM_NEXTDLGCTL = 0x28, WM_DRAWITEM = 0x2B, WM_MEASUREITEM = 0x2C, WM_DELETEITEM = 0x2D, WM_VKEYTOITEM = 0x2E, WM_CHARTOITEM = 0x2F, WM_SETFONT = 0x30,
              WM_GETFONT = 0x31, WM_COMPAREITEM = 0x39, WM_WINDOWPOSCHANGING = 0x46, WM_WINDOWPOSCHANGED = 0x47, WM_NOTIFY = 0x4E, WM_HELP = 0x53, WM_NOTIFYFORMAT = 0x55, WM_CONTEXTMENU = 0x7B, WM_STYLECHANGING = 0x7C,
              WM_STYLECHANGED = 0x7D, WM_GETICON = 0x7F, WM_SETICON = 0x80, WM_NCCREATE = 0x81, WM_NCDESTROY = 0x82, WM_NCCALCSIZE = 0x83, WM_NCHITTEST = 0x84, WM_NCPAINT = 0x85, WM_NCACTIVATE = 0x86, WM_GETDLGCODE = 0x87,
              WM_NCMOUSEMOVE = 0xA0, WM_NCLBUTTONDOWN = 0xA1, WM_NCRBUTTONUP = 0xA5, WM_KEYDOWN = 0x100, WM_KEYUP = 0x101, WM_CHAR = 0x102, WM_DEADCHAR = 0x103, WM_SYSKEYDOWN = 0x104, WM_SYSKEYUP = 0x105, WM_SYSCHAR = 0x106,
              WM_INITDIALOG = 0x110, WM_COMMAND = 0x111, WM_SYSCOMMAND = 0x112, WM_TIMER = 0x113, WM_HSCROLL = 0x114, WM_VSCROLL = 0x115, WM_INITMENU = 0x116, WM_INITMENUPOPUP = 0x117, WM_SYSTIMER = 0x118, WM_MENUSELECT = 0x11F,
              WM_MENUCHAR = 0x120, WM_ENTERIDLE = 0x121, WM_UNINITMENUPOPUP = 0x125, WM_CHANGEUISTATE = 0x127, WM_UPDATEUISTATE = 0x128, WM_QUERYUISTATE = 0x129, WM_CTLCOLORMSGBOX = 0x132, WM_CTLCOLOREDIT = 0x133,
              WM_CTLCOLORLISTBOX = 0x134, WM_CTLCOLORBTN = 0x135, WM_CTLCOLORDLG = 0x136, WM_CTLCOLORSCROLLBAR = 0x137, WM_CTLCOLORSTATIC = 0x138, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202, WM_LBUTTONDBLCLK = 0x203,
              WM_RBUTTONDOWN = 0x204, WM_RBUTTONUP = 0x205, WM_MBUTTONDOWN = 0x207, WM_MOUSEWHEEL = 0x20A, WM_XBUTTONDOWN = 0x20B, WM_MOUSEHWHEEL = 0x20E, WM_PARENTNOTIFY = 0x210, WM_ENTERMENULOOP = 0x211, WM_EXITMENULOOP = 0x212,
              WM_CAPTURECHANGED = 0x215, WM_ENTERSIZEMOVE = 0x231, WM_EXITSIZEMOVE = 0x232, WM_MOUSEHOVER = 0x2A1, WM_MOUSELEAVE = 0x2A3, WM_DPICHANGED = 0x2E0, WM_CUT = 0x300, WM_COPY = 0x301, WM_PASTE = 0x302, WM_CLEAR = 0x303,
              WM_UNDO = 0x304, WM_PRINT = 0x317, WM_PRINTCLIENT = 0x318, WM_USER = 0x400, WM_LEAF_CLOSE = 0x3FF;
constexpr i32 HTTRANSPARENT = -1, HTNOWHERE = 0, HTCLIENT = 1, HTCAPTION = 2, HTMENU = 5, HTHSCROLL = 6, HTVSCROLL = 7, HTBORDER = 18;
constexpr u32 SWP_NOSIZE = 1, SWP_NOMOVE = 2, SWP_NOZORDER = 4, SWP_NOREDRAW = 8, SWP_NOACTIVATE = 0x10, SWP_FRAMECHANGED = 0x20, SWP_SHOWWINDOW = 0x40, SWP_HIDEWINDOW = 0x80, SWP_NOCOPYBITS = 0x100, SWP_NOOWNERZORDER = 0x200,
              SWP_NOSENDCHANGING = 0x400, SWP_NOCLIENTSIZE = 0x800, SWP_NOCLIENTMOVE = 0x1000, SWP_DEFERERASE = 0x2000;
constexpr u32 ERROR_NO_WINDOW = 1400, ERROR_NO_MENU = 1401, ERROR_NO_CLASS = 1411, ERROR_CLASS_EXISTS = 1410, ERROR_CLASS_USED = 1412;
constexpr i32 CW_USEDEFAULT = static_cast<i32>(0x80000000u);

using Proc = iptr(PEHOST_WINAPI*)(uptr, u32, uptr, iptr);

struct Msg {
    uptr window;
    u32 message;
    uptr w;
    iptr l;
    u32 time;
    Point at;
};
static_assert(sizeof(Msg) == (sizeof(void*) == 8 ? 48 : 28));

struct Class {
    u16 atom;
    u32 style;
    Proc proc;
    bool wide;
    bool ours;
    i32 class_extra, window_extra;
    uptr module, icon, small_icon, cursor, background;
    u16* menu;
    u16* name;
    u8* extra;
    u32 windows;
};

struct Bar {
    i32 low = 0, high = 100, page = 0, at = 0, track = 0;
    bool off_low = false, off_high = false;
    bool set = false;
};

struct Window;

struct Dirt {
    static constexpr u32 MOST = 10;
    Rect parts[MOST];
    u32 count;

    void add(const Rect& r) {
        if (r.empty()) return;
        for (u32 i = 0; i < count; ++i)
            if (parts[i].common(r) == r) return;
        for (u32 i = 0; i < count;) {
            if (!parts[i].grown(1, 1).common(r).empty()) {
                const Rect whole = parts[i].around(r);
                parts[i] = parts[--count];
                add(whole);
                return;
            }
            ++i;
        }
        if (count < MOST) {
            parts[count++] = r;
            return;
        }
        Rect all = r;
        for (const Rect& p : parts) all = all.around(p);
        count = 1;
        parts[0] = all;
    }
};

struct Top {
    Pane pane;
    Board board;
    u8* pixels;
    u64 bytes;
    bool mapped;
    Size size;
    Size asked;
    Dirt dirt;
    u64 shown_at;
    bool leaf;
    bool under;
    bool cramped;
};

struct Prop {
    u16* name;
    uptr atom;
    uptr value;
};

struct Window : Thing {
    Class* cls;
    Proc proc;
    bool wide;
    u32 style, ex;
    uptr menu;
    uptr module;
    Window *parent, *owner, *child, *next;
    Rect rect;
    Rect client;
    u16* text;
    uptr user;
    u8* extra;
    Region update;
    bool erase, frame, silent, dying, made, is_dialog, zoomed, unicode_dialog;
    i32 queue;
    Bar bars[2];
    Top* top;
    void* data;
    List<Prop> props;
    uptr icons[2];
    uptr own_dc;
    uptr font;
    uptr focus;
    Rect normal;
    i32 menu_high;
    i32 ui;
    u8 part[4];
    u32 parts;
};

inline Window* window_of(uptr h) { return thing<Window>(h, WINDOW); }

struct Timer {
    uptr window;
    uptr id;
    u32 period;
    u64 due;
    void* proc;
    bool system;
};

struct Call {
    uptr window;
    u32 message;
    uptr w;
    iptr l;
    bool wide;
    iptr result;
    i32 from;
    volatile u32 done;
    bool alone;
    void* callback;
    uptr data;
    Call* next;
};

struct Queue {
    bool used;
    bool quits;
    i32 quit_code;
    u64 thread;
    List<Msg> posted;
    List<Input> input;
    List<Timer> timers;
    Call* calls;
    Call* serving;
    u64 ears, mouth;
    volatile u32 poked;
    uptr focus, active, capture, pointer_in, cursor, menu_owner;
    i32 cursor_hides;
    Point pointer;
    u32 time;
    u8 keys[256];
    i32 wheel[2];
    uptr last_hit;
    struct {
        u32 vk, letter, held;
        u32 time;
    } struck;
    struct {
        uptr window;
        u32 flags;
        u32 hover;
        u64 since;
    } track;
    struct {
        uptr window;
        Rect at;
        i32 hides;
        bool on;
        u64 next;
    } caret;
    struct {
        uptr window;
        u32 message;
        u32 time;
        Point at;
    } last_click;
    iptr extra_info;
    u32 windows;
    u16 half;
};

constexpr u32 QUEUES = sync::MAX_SLOTS + 1;

struct Desk {
    Queue queues[QUEUES];
    List<Class*> classes;
    Window* first;
    u32 next_atom;
    bool ready;
    uptr foreground;
    u8 keys[256];
    i32 cascade;
    struct {
        u16* name;
        u32 number;
    } words[256];
    u32 word_count;
};
inline constinit Desk g_desk{};

inline i32 my_index() { return static_cast<i32>(&sync::current() - sync::g_sync.slots); }

inline Queue& my_queue() {
    Queue& q = g_desk.queues[my_index()];
    const u64 id = win32::GetCurrentThreadId();
    if (q.used && q.thread == id) return q;
    Hold hold;
    q.posted.drop();
    q.input.drop();
    q.timers.drop();
    const u64 ears = q.ears, mouth = q.mouth;
    __builtin_memset(static_cast<void*>(&q), 0, sizeof(q));
    q.ears = ears;
    q.mouth = mouth;
    q.used = true;
    q.thread = id;
    if (!q.ears && g_runtime->pipe_make) (void)g_runtime->pipe_make(64, &q.ears, &q.mouth);
    return q;
}

inline void poke(Queue& q) {
    if (sync::exchange(&q.poked, 1) == 0 && q.mouth) (void)g_runtime->pipe_write(q.mouth, "x", 1);
}

inline Queue* queue_of(const Window& w) { return &g_desk.queues[w.queue]; }

struct Frame {
    i32 left, top, right, bottom;
};

inline bool is_child(const Window& w) { return (w.style & (WS_CHILD | WS_POPUP)) == WS_CHILD; }
inline bool is_leafy(u32 style, u32 ex, bool owned) { return (style & WS_CAPTION) != WS_CAPTION && !(style & WS_THICKFRAME) && (owned || (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))) && (style & WS_POPUP); }

inline Frame outer_frame(u32 style, u32 ex, bool leaf) {
    if (leaf || (style & (WS_CHILD | WS_POPUP)) == WS_CHILD) return {};
    const bool caption = (style & WS_CAPTION) == WS_CAPTION, thick = (style & WS_THICKFRAME) != 0;
    const i32 n = thick ? px(8) : (style & WS_DLGFRAME) || (ex & WS_EX_DLGMODALFRAME) ? px(3) : style & WS_BORDER ? 1 : 0;
    return { n, n + (caption ? px(23) : 0), n, n };
}
inline Frame edge_frame(u32 style, u32 ex, bool leaf) {
    i32 n = 0, top = 0;
    if (leaf || (style & (WS_CHILD | WS_POPUP)) == WS_CHILD) {
        const bool caption = (style & WS_CAPTION) == WS_CAPTION;
        n = style & WS_THICKFRAME ? px(4) : (style & WS_CAPTION) == WS_DLGFRAME || (ex & WS_EX_DLGMODALFRAME) || caption ? px(3) : style & WS_BORDER ? 1 : 0;
        top = caption ? px(23) : 0;
    }
    if (ex & WS_EX_CLIENTEDGE) n += 2;
    else if (ex & WS_EX_STATICEDGE) n += 1;
    return { n, n + top, n, n };
}
inline Frame frame_of(const Window& w) { return outer_frame(w.style, w.ex, w.top && w.top->leaf); }
inline i32 bar_side() { return px(17); }

inline bool shown(const Window& w) {
    for (const Window* p = &w; p; p = is_child(*p) ? p->parent : nullptr)
        if (!(p->style & WS_VISIBLE)) return false;
    return true;
}
inline Window& top_of(Window& w) {
    Window* p = &w;
    while (is_child(*p) && p->parent) p = p->parent;
    return *p;
}
inline const Window& top_of(const Window& w) { return top_of(const_cast<Window&>(w)); }

inline Point window_origin(const Window& w) {
    if (!is_child(w) || !w.parent) {
        const Frame f = frame_of(w);
        return { -f.left, -f.top };
    }
    const Point p = window_origin(*w.parent);
    return { p.x + w.parent->client.left + w.rect.left, p.y + w.parent->client.top + w.rect.top };
}
inline Point client_origin(const Window& w) {
    const Point p = window_origin(w);
    return { p.x + w.client.left, p.y + w.client.top };
}
inline Point pane_origin(const Window& top) {
    const Frame f = frame_of(top);
    return { top.rect.left + f.left, top.rect.top + f.top };
}
inline Rect window_on_screen(const Window& w) {
    if (!is_child(w) || !w.parent) return w.rect;
    const Point o = window_origin(w), p = pane_origin(top_of(w));
    return { o.x + p.x, o.y + p.y, o.x + p.x + w.rect.w(), o.y + p.y + w.rect.h() };
}
inline Point client_on_screen(const Window& w) {
    const Point o = client_origin(w), p = pane_origin(top_of(w));
    return { o.x + p.x, o.y + p.y };
}
inline Rect client_rect(const Window& w) { return { 0, 0, w.client.w(), w.client.h() }; }

inline void visible_part(Region& out, const Window& w, bool whole_window, bool without_children) {
    out.clear();
    if (!shown(w)) return;
    const Point wo = window_origin(w);
    Rect r = whole_window ? Rect{ wo.x, wo.y, wo.x + w.rect.w(), wo.y + w.rect.h() } : w.client.moved(wo.x, wo.y);
    for (const Window* p = &w; is_child(*p) && p->parent; p = p->parent) {
        const Point c = client_origin(*p->parent);
        r = r.common({ c.x, c.y, c.x + p->parent->client.w(), c.y + p->parent->client.h() });
    }
    (void)out.set(r);
    const auto cut_window = [&](const Window& s) {
        if (!(s.style & WS_VISIBLE) || (s.ex & WS_EX_TRANSPARENT)) return;
        const Point o = window_origin(s);
        (void)cut(out, { o.x, o.y, o.x + s.rect.w(), o.y + s.rect.h() });
    };
    for (const Window* p = &w; is_child(*p) && p->parent && !out.empty(); p = p->parent) {
        if (!(p->style & WS_CLIPSIBLINGS)) continue;
        for (const Window* s = p->parent->child; s && s != p; s = s->next) cut_window(*s);
    }
    if (without_children)
        for (const Window* c = w.child; c && !out.empty(); c = c->next) cut_window(*c);
}

inline void dirty(uptr surface, const Rect& r) {
    Window* w = window_of(surface);
    if (w && w->top) w->top->dirt.add(r.common({ 0, 0, w->top->size.w, w->top->size.h }));
}

inline Top* new_top(bool leaf) {
    Top* t = static_cast<Top*>(take(sizeof(Top)));
    if (!t) return nullptr;
    __builtin_memset(static_cast<void*>(t), 0, sizeof(Top));
    t->leaf = leaf;
    t->pane.leaf = leaf;
    t->pane.scale = 100;
    return t;
}

inline void aim_dc(Dc& d, Window& w, bool whole_window, bool without_children) {
    Window& top = top_of(w);
    const Point o = whole_window ? window_origin(w) : client_origin(w);
    d.origin = o;
    d.size = whole_window ? Size{ w.rect.w(), w.rect.h() } : Size{ w.client.w(), w.client.h() };
    d.window = w.self;
    d.surface = top.self;
    d.touched = &dirty;
    d.board = top.top ? top.top->board : Board{};
    if (top.top && top.top->pixels && !w.silent) visible_part(d.visible, w, whole_window, without_children);
    else d.visible.clear();
    d.stale = true;
}

constexpr u32 DC_WHOLE = 1, DC_CLIP_CHILDREN = 2;

inline void renew_dcs(const Window& top) {
    for (Thing* t : g_things.items) {
        if (!t || t->kind != WINDOW_DC) continue;
        Dc& d = *static_cast<Dc*>(t);
        if (d.surface != top.self) continue;
        if (Window* w = window_of(d.window)) aim_dc(d, *w, d.flags & DC_WHOLE, d.flags & DC_CLIP_CHILDREN);
    }
}

inline void board_size(Window& w) {
    Top& t = *w.top;
    const Frame f = frame_of(w);
    const Size now = { most(w.rect.w() - f.left - f.right, 1), most(w.rect.h() - f.top - f.bottom, 1) };
    if (t.pixels && t.size.w == now.w && t.size.h == now.h) return;
    bool mapped = false;
    const u64 bytes = static_cast<u64>(now.w) * static_cast<u64>(now.h) * 4;
    u8* p = now.w <= PANE_SIDE && now.h <= PANE_SIDE ? take_pixels(bytes, &mapped) : nullptr;
    if (!p) return;
    Board b{ p, now.w, now.h, now.w * 4ll, 32, true, 0, nullptr, {} };
    b.usual_masks();
    const u32 blank = theme(COLOR_WINDOW);
    for (i32 y = 0; y < now.h; ++y) {
        const i32 kept = t.pixels && y < t.size.h ? least(now.w, t.size.w) : 0;
        if (kept) __builtin_memcpy(b.row(y), t.board.row(y), static_cast<usize>(kept) * 4);
        for (i32 x = kept; x < now.w; ++x) b.line(y)[x] = blank;
    }
    give_pixels(t.pixels, t.bytes, t.mapped);
    t.pixels = p;
    t.bytes = bytes;
    t.mapped = mapped;
    t.board = b;
    t.size = now;
    t.dirt.count = 0;
    t.dirt.add({ 0, 0, now.w, now.h });
    renew_dcs(w);
}

inline i32 to_device(const Top& t, i32 v) { return g_screen.aware ? v : (v * t.pane.scale + 50) / 100; }
inline i32 from_device(const Top& t, i32 v) { return g_screen.aware ? v : (v * 100 + t.pane.scale / 2) / t.pane.scale; }

inline void show_caret(Top& t, const Rect& on_board, u32* sheet, Size size) {
    const auto x = [&](i32 v) { return static_cast<i32>(static_cast<i64>(v) * size.w / t.size.w); };
    const auto y = [&](i32 v) { return static_cast<i32>(static_cast<i64>(v) * size.h / t.size.h); };
    Rect r = { x(on_board.left), y(on_board.top), x(on_board.right), y(on_board.bottom) };
    if (r.right <= r.left) r.right = r.left + 1;
    r = r.common({ 0, 0, size.w, size.h });
    for (i32 v = r.top; v < r.bottom; ++v)
        for (i32 u = r.left; u < r.right; ++u) sheet[static_cast<i64>(v) * size.w + u] ^= 0xFFFFFF;
}

inline Rect caret_on_board(const Queue& q, const Window& w) {
    const Point o = client_origin(w);
    return q.caret.at.moved(o.x, o.y).common(client_rect(w).moved(o.x, o.y));
}

inline bool show(Window& w);

/// Cornea puts a window in front when its first picture comes, so the ones below it go first, painted or not.
inline void show_lower(const Window& w) {
    for (const Window* done = nullptr;;) {
        Window* o = w.next;
        if (o == done) return;
        while (o->next != done) o = o->next;
        if (o->queue == w.queue && o->top && !o->top->leaf && !o->top->shown_at && (o->style & WS_VISIBLE)) (void)show(*o);
        done = o;
    }
}

inline bool show(Window& w) {
    if (!w.top) return false;
    Top& t = *w.top;
    if (!t.pane.talk || !t.pane.ours || !t.pane.sheet || !t.dirt.count || !t.pixels) return false;
    if (!t.shown_at && !t.leaf) show_lower(w);
    const Size to = t.pane.size;
    const bool same = to.w == t.size.w && to.h == t.size.h;
    Rect areas[Dirt::MOST];
    u32 count = 0;
    for (u32 i = 0; i < t.dirt.count; ++i) {
        const Rect& d = t.dirt.parts[i];
        Rect r = d;
        if (!same)
            r = { static_cast<i32>(static_cast<i64>(d.left - 1) * to.w / t.size.w) - 1, static_cast<i32>(static_cast<i64>(d.top - 1) * to.h / t.size.h) - 1, static_cast<i32>(static_cast<i64>(d.right + 1) * to.w / t.size.w) + 1,
                  static_cast<i32>(static_cast<i64>(d.bottom + 1) * to.h / t.size.h) + 1 };
        r = r.common({ 0, 0, to.w, to.h });
        if (!r.empty()) areas[count++] = r;
    }
    t.dirt.count = 0;
    u32* sheet = reinterpret_cast<u32*>(t.pane.sheet);
    for (u32 i = 0; i < count; ++i) {
        const Rect& r = areas[i];
        for (i32 y = r.top; y < r.bottom; ++y) {
            u32* out = sheet + static_cast<i64>(y) * to.w;
            if (same) {
                const u32* in = t.board.line(y);
                for (i32 x = r.left; x < r.right; ++x) out[x] = in[x] | 0xFF000000u;
                continue;
            }
            const i64 fy = most(static_cast<i32>((2 * static_cast<i64>(y) + 1) * t.size.h * 128 / to.h) - 128, 0);
            const i32 y0 = least(static_cast<i32>(fy >> 8), t.size.h - 1), y1 = least(y0 + 1, t.size.h - 1);
            const u32 v = static_cast<u32>(fy & 255), *top = t.board.line(y0), *low = t.board.line(y1);
            for (i32 x = r.left; x < r.right; ++x) {
                const i64 fx = most(static_cast<i32>((2 * static_cast<i64>(x) + 1) * t.size.w * 128 / to.w) - 128, 0);
                const i32 x0 = least(static_cast<i32>(fx >> 8), t.size.w - 1), x1 = least(x0 + 1, t.size.w - 1);
                const u32 u = static_cast<u32>(fx & 255);
                const auto lerp = [](u32 a, u32 b, u32 k) {
                    const u32 e = ((a & 0xFF00FF) * (256 - k) + (b & 0xFF00FF) * k) >> 8 & 0xFF00FF, o = ((a >> 8 & 0xFF) * (256 - k) + (b >> 8 & 0xFF) * k) & 0xFF00;
                    return e | o;
                };
                out[x] = lerp(lerp(top[x0], top[x1], u), lerp(low[x0], low[x1], u), v) | 0xFF000000u;
            }
        }
    }
    const Queue& q = *queue_of(w);
    if (const Window* c = q.caret.on && !q.caret.hides ? window_of(q.caret.window) : nullptr; c && &top_of(*c) == &w && shown(*c)) {
        const Rect at = caret_on_board(q, *c);
        for (u32 i = 0; i < count; ++i) {
            const Rect part = { static_cast<i32>(static_cast<i64>(at.left) * to.w / t.size.w), static_cast<i32>(static_cast<i64>(at.top) * to.h / t.size.h), static_cast<i32>(static_cast<i64>(at.right) * to.w / t.size.w + 1),
                                static_cast<i32>(static_cast<i64>(at.bottom) * to.h / t.size.h) };
            if (areas[i].common(part).empty()) continue;
            show_caret(t, at, sheet, to);
            break;
        }
    }
    if (count) hand_over(t.pane, areas, count);
    t.shown_at = now_ms();
    return true;
}

inline void show_all(i32 queue) {
    Hold hold;
    for (Window* w = g_desk.first; w; w = w->next)
        if (w->queue == queue) (void)show(*w);
}

inline void touch_caret(Queue& q) {
    Window* w = window_of(q.caret.window);
    if (!w) return;
    Window& top = top_of(*w);
    if (top.top) top.top->dirt.add(caret_on_board(q, *w).grown(1, 1));
}

inline void invalidate(Window& w, const Region* where, bool erase, bool children, bool frame) {
    if (!shown(w) || w.silent) return;
    const Rect all = client_rect(w);
    if (where) {
        Brief<Region> part;
        (void)mix(part, *where, all, Mix::And);
        (void)mix(w.update, w.update, part, Mix::Or);
        if (part.empty() && !frame) erase = false;
    } else {
        (void)w.update.set(all);
    }
    w.erase |= erase;
    w.frame |= frame;
    if (!children) return;
    for (Window* c = w.child; c; c = c->next) {
        if (!(c->style & WS_VISIBLE)) continue;
        if (!where) {
            invalidate(*c, nullptr, erase, true, true);
            continue;
        }
        if (!where->meets(c->rect)) continue;
        Brief<Region> inner;
        (void)inner.copy(*where);
        inner.move(-c->rect.left - c->client.left, -c->rect.top - c->client.top);
        invalidate(*c, &inner, erase, true, true);
    }
}

inline void invalidate_rect(Window& w, const Rect* r, bool erase, bool children) {
    if (!r) {
        invalidate(w, nullptr, erase, children, false);
        return;
    }
    Brief<Region> part;
    (void)part.set(*r);
    invalidate(w, &part, erase, children, false);
}

inline void validate(Window& w, const Region* where, bool children) {
    if (where) (void)mix(w.update, w.update, *where, Mix::Less);
    else w.update.clear();
    if (w.update.empty()) w.erase = w.frame = false;
    if (!children) return;
    for (Window* c = w.child; c; c = c->next) {
        if (!where) {
            validate(*c, nullptr, true);
            continue;
        }
        Brief<Region> inner;
        (void)inner.copy(*where);
        inner.move(-c->rect.left - c->client.left, -c->rect.top - c->client.top);
        validate(*c, &inner, true);
    }
}

inline bool wants_paint(const Window& w) { return !w.update.empty() || w.frame; }

inline Window* next_to_paint(Window* from, i32 queue, bool siblings) {
    for (Window* w = from; w; w = siblings ? w->next : nullptr) {
        if (!(w->style & WS_VISIBLE) || w->dying) continue;
        if (w->queue == queue && wants_paint(*w)) return w;
        if (Window* c = next_to_paint(w->child, queue, true)) return c;
    }
    return nullptr;
}

inline void link_window(Window& w, Window* after, bool bottom) {
    Window** first = is_child(w) && w.parent ? &w.parent->child : &g_desk.first;
    Window** at = first;
    if (bottom)
        while (*at) at = &(*at)->next;
    else if (after)
        while (*at && at != &after->next) at = &(*at)->next;
    w.next = *at;
    *at = &w;
}
inline void unlink_window(Window& w) {
    for (Window** first : { &g_desk.first, w.parent ? &w.parent->child : &g_desk.first })
        for (Window** at = first; *at; at = &(*at)->next)
            if (*at == &w) {
                *at = w.next;
                w.next = nullptr;
                return;
            }
}

inline bool grows_in(const Window* root_, const Window* w) {
    for (; w; w = is_child(*w) ? w->parent : nullptr)
        if (w == root_) return true;
    return false;
}

inline Class* class_named(const u16* name, uptr module) {
    Class* other = nullptr;
    for (Class* c : g_desk.classes) {
        const bool same = is_number(name) ? c->atom == number_of(name) : same_folded(c->name, name);
        if (!same) continue;
        if (c->module == module || !module) return c;
        if (c->ours || (c->style & CS_GLOBALCLASS) || !other) other = c;
    }
    return other;
}

inline u16* copy_text(const u16* t) {
    if (!t) return nullptr;
    const u32 n = length_of(t);
    u16* to = static_cast<u16*>(take((n + 1) * 2ull));
    if (to) __builtin_memcpy(to, t, (n + 1) * 2);
    return to;
}

inline bool is_builtin(Proc p) {
    for (const Class* c : g_desk.classes)
        if (c->ours && c->proc == p) return true;
    return false;
}

enum class Text : u8 { None, In, Out, OutFree, Line, Length, Letter, Start };

inline Text text_in(const Window* w, u32 message) {
    const auto plain_items = [w](u32 owner, u32 strings) { return w && (w->style & owner) && !(w->style & strings); };
    switch (message) {
        case WM_SETTEXT: case 0xC2: case WM_SETTINGCHANGE: return Text::In;
        case 0x180: case 0x181: case 0x18C: case 0x18F: case 0x1A2: return plain_items(0x30, 0x40) ? Text::None : Text::In;
        case 0x143: case 0x14A: case 0x14C: case 0x14D: case 0x158: return plain_items(0x30, 0x200) ? Text::None : Text::In;
        case WM_GETTEXT: return Text::Out;
        case 0x189: return plain_items(0x30, 0x40) ? Text::None : Text::OutFree;
        case 0x148: return plain_items(0x30, 0x200) ? Text::None : Text::OutFree;
        case 0xC4: return Text::Line;
        case WM_GETTEXTLENGTH: return Text::Length;
        case 0x18A: return plain_items(0x30, 0x40) ? Text::None : Text::Length;
        case 0x149: return plain_items(0x30, 0x200) ? Text::None : Text::Length;
        case WM_CHAR: case WM_DEADCHAR: case WM_SYSCHAR: case 0xCC: case WM_CHARTOITEM: case WM_MENUCHAR: return Text::Letter;
        case WM_CREATE: case WM_NCCREATE: return Text::Start;
        default: return Text::None;
    }
}

struct Creation {
    void* parameter;
    uptr module, menu, parent;
    i32 h, w, y, x;
    u32 style;
    const void* name;
    const void* cls;
    u32 ex;
};

template <typename Next>
iptr as_wide(Window* w, uptr h, u32 message, uptr wp, iptr lp, Next&& next) {
    switch (lp || message == WM_CHAR || message == WM_GETTEXTLENGTH || message == 0x18A || message == 0x149 ? text_in(w, message) : Text::None) {
        case Text::In: {
            const Wide text(reinterpret_cast<const char*>(lp));
            return next(h, message, wp, reinterpret_cast<iptr>(text.at));
        }
        case Text::Out: {
            const u32 room = static_cast<u32>(wp < 0x100000 ? wp : 0x100000);
            u16* text = static_cast<u16*>(take((room + 1) * 2ull));
            if (!text || !room) return 0;
            text[0] = 0;
            (void)next(h, message, room, reinterpret_cast<iptr>(text));
            const u32 n = to_bytes(text, length_of(text), reinterpret_cast<char*>(lp), room);
            give(text);
            return static_cast<iptr>(n);
        }
        case Text::OutFree: {
            const u32 ask = message == 0x189 ? 0x18A : 0x149;
            const iptr n = next(h, ask, wp, 0);
            u16* text = n >= 0 ? static_cast<u16*>(take(static_cast<u64>(n + 1) * 2)) : nullptr;
            if (!text) return -1;
            const iptr got = next(h, message, wp, reinterpret_cast<iptr>(text));
            const u32 bytes = got >= 0 ? to_bytes(text, static_cast<u32>(got), reinterpret_cast<char*>(lp), 0x7FFFFFFF) : 0;
            give(text);
            return got < 0 ? got : static_cast<iptr>(bytes);
        }
        case Text::Line: {
            char* out = reinterpret_cast<char*>(lp);
            u16 room = 0;
            __builtin_memcpy(&room, out, 2);
            u16* text = static_cast<u16*>(take(room * 2ull + 4));
            if (!text) return 0;
            text[0] = room;
            const iptr n = next(h, message, wp, reinterpret_cast<iptr>(text));
            char* bytes = static_cast<char*>(take(room + 1ull));
            const u32 k = bytes && n > 0 ? to_bytes(text, static_cast<u32>(n), bytes, room + 1u) : 0;
            __builtin_memcpy(out, bytes, k);
            if (k < room) out[k] = 0;
            give(bytes);
            give(text);
            return static_cast<iptr>(k);
        }
        case Text::Length: {
            const iptr n = next(h, message, wp, lp);
            const u32 fetch = message == WM_GETTEXTLENGTH ? WM_GETTEXT : message == 0x18A ? 0x189 : 0x148;
            u16* text = n > 0 ? static_cast<u16*>(take(static_cast<u64>(n + 1) * 2)) : nullptr;
            if (!text) return n;
            text[0] = 0;
            (void)next(h, fetch, message == WM_GETTEXTLENGTH ? static_cast<uptr>(n + 1) : wp, reinterpret_cast<iptr>(text));
            iptr bytes = 0;
            for (u32 i = 0, k = 0; i < static_cast<u32>(n) && text[i]; i += k) {
                const u32 c = letter_at(text, static_cast<u32>(n), i, &k);
                bytes += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
            }
            give(text);
            return bytes;
        }
        case Text::Letter: {
            if (!w || (wp & 0xFF) < 0x80) return next(h, message, wp & 0xFFFF, lp);
            u8 all[4];
            u32 n = 0;
            {
                Hold hold;
                if (w->parts >= 4 || (wp & 0xC0) == 0xC0) w->parts = 0;
                w->part[w->parts++] = static_cast<u8>(wp);
                n = w->parts;
                __builtin_memcpy(all, w->part, 4);
                const u32 whole_ = all[0] >= 0xF0 ? 4 : all[0] >= 0xE0 ? 3 : 2;
                if (n < whole_) return 0;
                w->parts = 0;
            }
            u16 units[2];
            const i64 got = codec::utf8_to_utf16(all, n, units, 2, false);
            iptr r = 0;
            for (i64 i = 0; i < got; ++i) r = next(h, message, units[i], lp);
            return r;
        }
        default: return next(h, message, wp, lp);
    }
}

template <typename Next>
iptr as_narrow(Window* w, uptr h, u32 message, uptr wp, iptr lp, Next&& next) {
    switch (lp || message == WM_CHAR || message == WM_GETTEXTLENGTH ? text_in(w, message) : Text::None) {
        case Text::In: {
            const u16* text = reinterpret_cast<const u16*>(lp);
            const u32 n = length_of(text);
            char* bytes = static_cast<char*>(take(n * 3ull + 1));
            if (!bytes) return 0;
            (void)to_bytes(text, n, bytes, n * 3 + 1);
            const iptr r = next(h, message, wp, reinterpret_cast<iptr>(bytes));
            give(bytes);
            return r;
        }
        case Text::Out: {
            const u32 room = static_cast<u32>(wp < 0x100000 ? wp : 0x100000);
            char* bytes = static_cast<char*>(take(room * 3ull + 1));
            if (!bytes || !room) return 0;
            bytes[0] = 0;
            (void)next(h, message, room * 3, reinterpret_cast<iptr>(bytes));
            const Wide text(bytes);
            (void)win32::lstrcpynW(reinterpret_cast<u16*>(lp), text, static_cast<i32>(room));
            give(bytes);
            return static_cast<iptr>(length_of(reinterpret_cast<u16*>(lp)));
        }
        case Text::Letter: {
            const u16 unit = static_cast<u16>(wp);
            if (unit < 0x80) return next(h, message, wp, lp);
            u16 pair[2] = { unit, 0 };
            u32 units = 1;
            Queue& q = my_queue();
            if (unit >= 0xD800 && unit < 0xDC00) {
                q.half = unit;
                return 0;
            }
            if (unit >= 0xDC00 && unit < 0xE000) {
                pair[0] = q.half;
                pair[1] = unit;
                units = 2;
            }
            u8 bytes[4];
            const i64 n = codec::utf16_to_utf8(pair, units, bytes, 4, false);
            iptr r = 0;
            for (i64 i = 0; i < n; ++i) r = next(h, message, bytes[i], lp);
            return r;
        }
        case Text::Start: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            Creation other = c;
            char* parts[2] = {};
            const void* from[2] = { c.name, c.cls };
            for (u32 i = 0; i < 2; ++i) {
                if (is_number(from[i])) continue;
                const u16* text = static_cast<const u16*>(from[i]);
                const u32 n = length_of(text);
                parts[i] = static_cast<char*>(take(n * 3ull + 1));
                if (parts[i]) (void)to_bytes(text, n, parts[i], n * 3 + 1);
            }
            if (parts[0]) other.name = parts[0];
            if (parts[1]) other.cls = parts[1];
            const iptr r = next(h, message, wp, reinterpret_cast<iptr>(&other));
            const_cast<Creation&>(c).parameter = other.parameter;
            give(parts[0]);
            give(parts[1]);
            return r;
        }
        default: return next(h, message, wp, lp);
    }
}

inline void no_lock_held() {
#ifdef PEHOST_STRICT
    if (g_draw_lock.depth && (!sync::g_sync.multi || g_draw_lock.owner == sync::self_key())) detail::stop("a window procedure is called with the drawing lock held", 0xC0000420u);
#endif
}

inline iptr call_proc(Proc proc, bool proc_wide, Window* w, uptr h, u32 message, uptr wp, iptr lp, bool wide) {
    no_lock_held();
    const auto next = [proc](uptr a, u32 b, uptr c, iptr d) { return proc(a, b, c, d); };
    if (proc_wide == wide || (message >= WM_USER && message < 0x8000)) return next(h, message, wp, lp);
    return wide ? as_narrow(w, h, message, wp, lp, next) : as_wide(w, h, message, wp, lp, next);
}

inline iptr call_window(uptr h, u32 message, uptr wp, iptr lp, bool wide = true) {
    Proc proc = nullptr;
    bool proc_wide = true;
    Window* w = nullptr;
    {
        Hold hold;
        w = window_of(h);
        if (!w || !w->proc) return 0;
        proc = w->proc;
        proc_wide = w->wide;
    }
    return call_proc(proc, proc_wide, w, h, message, wp, lp, wide);
}

inline void serve_calls(Queue& q) {
    for (;;) {
        Call* c = nullptr;
        {
            Hold hold;
            c = q.calls;
            if (!c) return;
            q.calls = c->next;
        }
        Call* before = q.serving;
        q.serving = c;
        const iptr r = call_window(c->window, c->message, c->w, c->l, c->wide);
        q.serving = before;
        if (c->alone) {
            if (c->callback) reinterpret_cast<void(PEHOST_WINAPI*)(uptr, u32, uptr, iptr)>(c->callback)(c->window, c->message, c->data, r);
            Hold hold;
            give(c);
            continue;
        }
        if (!sync::load(&c->done)) {
            c->result = r;
            Queue& from = g_desk.queues[c->from];
            sync::store(&c->done, 1);
            poke(from);
        }
    }
}

struct Listen {
    u64 handles[IO_WAIT_MAX];
    u32 count = 0;
};

inline void hear_all(Queue& q, i32 index) {
    if (sync::exchange(&q.poked, 0) && q.ears) {
        u8 b[64];
        while (g_runtime->pipe_read(q.ears, b, sizeof(b)) == static_cast<i64>(sizeof(b))) {}
    }
    for (Window* w = g_desk.first; w;) {
        Window* const next = w->next;
        if (w->queue == index && w->top && w->top->pane.talk) {
            u32 turns = 0;
            while (hear_pane(w->top->pane, [&](const Input& e) {
                const u32 n = q.input.count;
                if (e.did == Did::Move && n && q.input[n - 1].did == Did::Move && q.input[n - 1].window == e.window) q.input[n - 1] = e;
                else (void)q.input.push(e);
            }) && ++turns < 256) {}
        }
        w = next;
    }
}

inline void wait_for_more(Queue& q, i32 index, u64 ms) {
    Listen all;
    IoWait e[IO_WAIT_MAX];
    {
        Hold hold;
        if (q.ears) e[all.count++] = { q.ears, IO_READABLE, 0 };
        for (const Window* w = g_desk.first; w && all.count < IO_WAIT_MAX; w = w->next)
            if (w->queue == index && w->top && w->top->pane.talk) e[all.count++] = { w->top->pane.talk, IO_READABLE | IO_HANGUP, 0 };
    }
    if (all.count) (void)g_runtime->io_wait(e, all.count, ms);
    else g_runtime->sleep_ms(ms > 1000 ? 1000 : static_cast<u32>(ms));
}

inline iptr deliver(uptr h, u32 message, uptr wp, iptr lp, bool wide = true, u32 timeout = 0, bool* late = nullptr, uptr alone = 0, void* callback = nullptr) {
    i32 to = -1;
    const i32 mine = my_index();
    Queue& q = my_queue();
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) {
            set_last_error(ERROR_NO_WINDOW);
            return 0;
        }
        to = w->queue;
    }
    if (to == mine) {
        const iptr r = call_window(h, message, wp, lp, wide);
        if (callback) reinterpret_cast<void(PEHOST_WINAPI*)(uptr, u32, uptr, iptr)>(callback)(h, message, alone, r);
        return r;
    }
    Call* c = nullptr;
    {
        Hold hold;
        c = static_cast<Call*>(take(sizeof(Call)));
        if (!c) return 0;
        *c = Call{ h, message, wp, lp, wide, 0, mine, 0, alone != 0 || callback, callback, alone, nullptr };
        Call** last = &g_desk.queues[to].calls;
        while (*last) last = &(*last)->next;
        *last = c;
    }
    poke(g_desk.queues[to]);
    if (alone || callback) return 1;
    const u64 end = timeout ? now_ms() + timeout : ~0ull;
    while (!sync::load(&c->done)) {
        serve_calls(q);
        if (sync::load(&c->done)) break;
        if (now_ms() >= end) {
            Hold hold;
            c->alone = true;
            if (late) *late = true;
            return 0;
        }
        if (sync::exchange(&q.poked, 0)) {
            u8 b[64];
            (void)g_runtime->pipe_read(q.ears, b, sizeof(b));
            continue;
        }
        IoWait e{ q.ears, IO_READABLE, 0 };
        (void)g_runtime->io_wait(&e, 1, timeout ? end - now_ms() : 1000);
    }
    const iptr r = c->result;
    Hold hold;
    give(c);
    return r;
}

inline bool post(Queue& q, const Msg& m) {
    {
        Hold hold;
        if (q.posted.count >= 10000 || !q.posted.push(m)) return false;
    }
    poke(q);
    return true;
}
inline bool post_to(uptr h, u32 message, uptr wp, iptr lp) {
    Queue* q = nullptr;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) {
            set_last_error(ERROR_NO_WINDOW);
            return false;
        }
        q = queue_of(*w);
    }
    return post(*q, { h, message, wp, lp, static_cast<u32>(now_ms()), q->pointer });
}

inline iptr pair_of(i32 low, i32 high) { return static_cast<iptr>(static_cast<i32>(static_cast<u32>(low & 0xFFFF) | static_cast<u32>(high) << 16)); }
inline i32 low_of(iptr v) { return static_cast<i16>(v & 0xFFFF); }
inline i32 high_of(iptr v) { return static_cast<i16>(static_cast<u32>(v) >> 16 & 0xFFFF); }

struct CalcSize {
    Rect rects[3];
    void* place;
};

inline Rect default_client(const Window& w, Rect r) {
    const Frame f = frame_of(w), e = edge_frame(w.style, w.ex, w.top && w.top->leaf);
    r = { r.left + f.left, r.top + f.top + w.menu_high, r.right - f.right, r.bottom - f.bottom };
    r = { r.left + e.left, r.top + e.top, r.right - e.right, r.bottom - e.bottom };
    if ((w.style & WS_VSCROLL) && r.w() >= bar_side()) r.right -= bar_side();
    if ((w.style & WS_HSCROLL) && r.h() >= bar_side()) r.bottom -= bar_side();
    r.right = most(r.right, r.left);
    r.bottom = most(r.bottom, r.top);
    return r;
}

inline i32 menu_height(const Window& w, i32 width);

inline void find_client(uptr h, bool changed) {
    CalcSize c{};
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return;
        const Frame f = frame_of(*w);
        w->menu_high = !is_child(*w) && w->menu ? menu_height(*w, w->rect.w() - f.left - f.right) : 0;
        c.rects[0] = w->rect;
        c.rects[1] = w->rect;
        c.rects[2] = w->client.moved(w->rect.left, w->rect.top);
    }
    (void)call_window(h, WM_NCCALCSIZE, changed, reinterpret_cast<iptr>(&c));
    Hold hold;
    Window* w = window_of(h);
    if (!w) return;
    Rect r = c.rects[0].moved(-w->rect.left, -w->rect.top);
    r.right = most(r.right, r.left);
    r.bottom = most(r.bottom, r.top);
    w->client = r;
}

struct Place {
    uptr window, after;
    i32 x, y, w, h;
    u32 flags;
};

struct MinMax {
    Point reserved, most_size, most_at, least_track, most_track;
};

inline MinMax limits_of(uptr h) {
    MinMax m{};
    u32 style = 0;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return m;
        const Frame f = frame_of(*w);
        style = w->style;
        m.most_size = { g_screen.w + 2 * f.left, g_screen.h + 2 * f.left };
        m.most_at = { -f.left, -f.left };
        m.least_track = (style & WS_CAPTION) == WS_CAPTION ? Point{ px(136), px(39) } : Point{ 0, 0 };
        m.most_track = { g_screen.w + px(16), g_screen.h + px(16) };
    }
    if (style & (WS_THICKFRAME | WS_CAPTION)) (void)call_window(h, WM_GETMINMAXINFO, 0, reinterpret_cast<iptr>(&m));
    return m;
}

inline void say_limits(uptr h, bool asks) {
    const MinMax m = asks ? limits_of(h) : MinMax{};
    Hold hold;
    Window* w = window_of(h);
    if (!w || !w->top || w->top->leaf || (!asks && w->style & WS_THICKFRAME)) return;
    Pane& p = w->top->pane;
    const Frame f = frame_of(*w);
    if (w->style & WS_THICKFRAME) {
        p.least_ = { to_device(*w->top, m.least_track.x - f.left - f.right), to_device(*w->top, m.least_track.y - f.top - f.bottom) };
        const bool any_w = m.most_track.x >= g_screen.w, any_h = m.most_track.y >= g_screen.h;
        p.most_ = { any_w ? 0 : to_device(*w->top, m.most_track.x - f.left - f.right), any_h ? 0 : to_device(*w->top, m.most_track.y - f.top - f.bottom) };
    } else {
        p.least_ = p.most_ = { to_device(*w->top, w->top->size.w), to_device(*w->top, w->top->size.h) };
    }
    say_habits(p);
}

inline void open_top(uptr h) {
    Hold hold;
    Window* w = window_of(h);
    if (!w || !w->top) return;
    board_size(*w);
    Top& t = *w->top;
    if (t.pane.talk || !has_panes()) return;
    take_look();
    t.pane.window = h;
    if (!t.leaf) t.pane.scale = g_screen.scale;
    t.asked = t.size;
    if (t.leaf) {
        Window* to = w->owner ? &top_of(*w->owner) : nullptr;
        if (!to || !to->top || !to->top->pane.talk) {
            const Window* front = window_of(my_queue().active);
            to = front && front->top && front->top->pane.talk ? const_cast<Window*>(front) : nullptr;
        }
        for (Window* o = g_desk.first; !to && o; o = o->next)
            if (o != w && o->queue == w->queue && o->top && o->top->pane.talk && !o->top->leaf) to = o;
        if (!to) return;
        t.pane.scale = to->top->pane.scale;
        t.pane.to = &to->top->pane;
        const Point o = pane_origin(*to);
        const i32 x = to_device(*to->top, w->rect.left - o.x), y = to_device(*to->top, w->rect.top - o.y);
        if (t.pane.from.empty()) t.pane.from = { x, y, x, y };
    }
    t.pane.wanted = { least(most(to_device(t, t.size.w), 1), PANE_SIDE), least(most(to_device(t, t.size.h), 1), PANE_SIDE) };
    if (w->text) {
        char title[MOST_TITLE * 3 + 4];
        const u32 n = length_of(w->text);
        (void)to_bytes(w->text, n > MOST_TITLE ? MOST_TITLE : n, title, sizeof(title));
        name_pane(t.pane, title);
    }
    if (!open_pane(t.pane)) return;
    if (t.leaf) {
        const Window* to = nullptr;
        for (const Window* o = g_desk.first; o; o = o->next)
            if (o->top && &o->top->pane == t.pane.to) to = o;
        if (to) {
            const Point o = pane_origin(*to);
            const i32 x = o.x + from_device(*to->top, t.pane.place.x), y = o.y + from_device(*to->top, t.pane.place.y);
            w->rect = { x, y, x + w->rect.w(), y + w->rect.h() };
        }
    }
    t.pane.to = nullptr;
    t.dirt.add({ 0, 0, t.size.w, t.size.h });
    if (t.pane.size.w != t.pane.wanted.w || t.pane.size.h != t.pane.wanted.h) {
        Input e{};
        e.did = Did::Size;
        e.window = h;
        e.at = { t.pane.size.w, t.pane.size.h };
        (void)queue_of(*w)->input.push(e);
    }
}

inline void close_top(Window& w) {
    if (!w.top) return;
    close_pane(w.top->pane);
    w.top->pane.from = {};
}

inline void resize_top(Window& w) {
    board_size(w);
    Top& t = *w.top;
    if (!t.pane.talk) return;
    const Size wanted = { least(most(to_device(t, t.size.w), 1), PANE_SIDE), least(most(to_device(t, t.size.h), 1), PANE_SIDE) };
    const bool same = from_device(t, t.pane.size.w) == t.size.w && from_device(t, t.pane.size.h) == t.size.h;
    if (same || (t.pane.size.w == wanted.w && t.pane.size.h == wanted.h)) return;
    if (t.leaf) {
        const Point o = pane_origin(w);
        (void)o;
        close_top(w);
        return;
    }
    t.pane.wanted = wanted;
    (void)give_sheet(t.pane, wanted);
    t.dirt.add({ 0, 0, t.size.w, t.size.h });
}

inline void activate(Queue& q, uptr h, u32 how, bool told = false);
inline void lose_window(Queue& q, uptr h);

inline iptr run_hooks(i32 kind, uptr after, i32 code, uptr w, iptr l);
inline bool hooked(i32 kind);
inline void erase_now(uptr h);

struct ActivateFacts {
    i32 by_mouse;
    uptr active;
};

inline Rect client_place(const Window& w) { return w.client.moved(w.rect.left, w.rect.top); }

inline bool place_window(uptr h, uptr after, i32 x, i32 y, i32 cx, i32 cy, u32 flags, bool from_outside = false) {
    Place p{ h, after, x, y, cx, cy, flags };
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) {
            set_last_error(ERROR_NO_WINDOW);
            return false;
        }
        if (flags & SWP_NOMOVE) {
            p.x = w->rect.left;
            p.y = w->rect.top;
        }
        if (flags & SWP_NOSIZE) {
            p.w = w->rect.w();
            p.h = w->rect.h();
        }
        p.w = within(p.w, 0, MOST_SIDE);
        p.h = within(p.h, 0, MOST_SIDE);
        if (w->style & WS_VISIBLE) p.flags &= ~SWP_SHOWWINDOW;
        else p.flags &= ~SWP_HIDEWINDOW;
    }
    if (!(flags & SWP_NOSENDCHANGING)) {
        (void)call_window(h, WM_WINDOWPOSCHANGING, 0, reinterpret_cast<iptr>(&p));
        if (!(flags & SWP_NOSIZE) && !from_outside) {
            Hold hold;
            const Window* w = window_of(h);
            const u32 style = w ? w->style : 0;
            if (style & WS_THICKFRAME && !(style & WS_CHILD)) p.w = most(p.w, 1);
        }
    }
    bool sized = false, moved = false, was_shown = false, now_shown = false, hides = false;
    Rect old{};
    Rect old_client{}, old_place{};
    bool top = false;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return false;
        top = !is_child(*w);
        old = w->rect;
        old_client = w->client;
        old_place = client_place(*w);
        was_shown = (w->style & WS_VISIBLE) != 0;
        if (!(p.flags & SWP_NOMOVE)) w->rect = w->rect.moved(p.x - w->rect.left, p.y - w->rect.top);
        if (!(p.flags & SWP_NOSIZE)) {
            w->rect.right = w->rect.left + most(p.w, 0);
            w->rect.bottom = w->rect.top + most(p.h, 0);
        }
        sized = old.w() != w->rect.w() || old.h() != w->rect.h();
        moved = old.left != w->rect.left || old.top != w->rect.top;
        if (!sized) p.flags |= SWP_NOSIZE;
        if (!moved) p.flags |= SWP_NOMOVE;
        hides = (p.flags & SWP_HIDEWINDOW) != 0;
        if (hides) p.flags |= SWP_NOZORDER;
        if (w->parent && !top && was_shown && (sized || moved || hides) && !(p.flags & SWP_NOREDRAW)) {
            Rect gone = old;
            invalidate_rect(*w->parent, &gone, true, true);
        }
        if (!(p.flags & SWP_NOZORDER) && !hides && p.after != h) {
            Window* follow = p.after > 1 && p.after != static_cast<uptr>(-1) && p.after != static_cast<uptr>(-2) ? window_of(p.after) : nullptr;
            const Window* const next = w->next;
            const bool first = (w->parent ? w->parent->child : g_desk.first) == w;
            if (p.after == 1 ? !next : follow ? follow->next == w : first) p.flags |= SWP_NOZORDER;
            unlink_window(*w);
            link_window(*w, follow, p.after == 1);
            if (p.after == static_cast<uptr>(-1)) w->ex |= WS_EX_TOPMOST;
            if (p.after == static_cast<uptr>(-2)) w->ex &= ~WS_EX_TOPMOST;
            if (!top && was_shown && !(p.flags & SWP_NOREDRAW)) invalidate(*w, nullptr, true, true, true);
        }
    }
    if (sized || (p.flags & SWP_FRAMECHANGED)) find_client(h, true);
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return false;
        if (p.flags & SWP_SHOWWINDOW) w->style |= WS_VISIBLE;
        if (hides) w->style &= ~WS_VISIBLE;
        now_shown = (w->style & WS_VISIBLE) != 0;
        if (top && w->top) {
            if (hides) {
                close_top(*w);
            } else if (now_shown) {
                if (sized || !w->top->pixels) resize_top(*w);
                if (w->top->leaf && moved && w->top->pane.talk) close_top(*w);
            }
        }
        if (now_shown && !(p.flags & SWP_NOREDRAW)) {
            const bool fresh = !was_shown, frame = (p.flags & SWP_FRAMECHANGED) || sized;
            const Size a = { old_client.w(), old_client.h() }, b = { w->client.w(), w->client.h() };
            const bool redraw = fresh || (p.flags & SWP_NOCOPYBITS) || (!top && moved) || old_client.left != w->client.left || old_client.top != w->client.top || ((w->cls->style & CS_HREDRAW) && a.w != b.w) ||
                                ((w->cls->style & CS_VREDRAW) && a.h != b.h) || (sized && !top);
            if (redraw) {
                invalidate(*w, nullptr, true, true, true);
            } else if (sized || frame) {
                Brief<Region> more;
                (void)more.set(client_rect(*w));
                (void)cut(more, { 0, 0, a.w, a.h });
                invalidate(*w, &more, true, true, true);
            }
        }
        if (sized || moved || hides || !was_shown) renew_dcs(top_of(*w));
        if (!now_shown) {
            w->update.clear();
            w->erase = w->frame = false;
        }
        p.x = w->rect.left;
        p.y = w->rect.top;
        p.w = w->rect.w();
        p.h = w->rect.h();
        const Rect place = client_place(*w);
        if (place.left == old_place.left && place.top == old_place.top) p.flags |= SWP_NOCLIENTMOVE;
        if (place.w() == old_place.w() && place.h() == old_place.h()) p.flags |= SWP_NOCLIENTSIZE;
    }
    if (top && now_shown) open_top(h);
    if (top && now_shown && !from_outside && (sized || p.flags & SWP_SHOWWINDOW)) say_limits(h, sized);
    if (now_shown && top && !(p.flags & SWP_NOACTIVATE)) {
        bool may = false;
        {
            Hold hold;
            const Window* w = window_of(h);
            may = w && !(w->ex & WS_EX_NOACTIVATE) && w->queue == my_index() && !(w->top && w->top->leaf && !was_shown && (w->ex & WS_EX_TOOLWINDOW));
        }
        if (may && ((p.flags & SWP_SHOWWINDOW) || !(p.flags & SWP_NOZORDER))) activate(my_queue(), h, 1);
    }
    if (now_shown && !(p.flags & (SWP_NOREDRAW | SWP_DEFERERASE))) erase_now(h);
    constexpr u32 SAME = SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOCLIENTMOVE | SWP_NOCLIENTSIZE;
    if ((p.flags & (SAME | SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED)) != SAME) (void)call_window(h, WM_WINDOWPOSCHANGED, 0, reinterpret_cast<iptr>(&p));
    if (hides) lose_window(my_queue(), h);
    return true;
}

inline bool enabled(const Window& w) {
    for (const Window* p = &w; p; p = is_child(*p) ? p->parent : nullptr)
        if (p->style & WS_DISABLED) return false;
    return true;
}

inline void set_focus(Queue& q, uptr h) {
    const uptr old = q.focus;
    if (old == h) return;
    if (h && hooked(5) && run_hooks(5, 0, 9, h, static_cast<iptr>(old))) return;
    q.focus = h;
    if (old) (void)deliver(old, WM_KILLFOCUS, h, 0);
    if (q.focus == h && h) (void)deliver(h, WM_SETFOCUS, old, 0);
}

/// The desk lets a window of ours come forward only when the one in front gives its place away, by a number both know.
/// News of two windows come in any order, so both may seem to be in front for a while.
inline void lift(uptr h) {
    u32 word[2] = {};
    if (ucrt::rand_s(&word[0]) != 0 || ucrt::rand_s(&word[1]) != 0) return;
    Hold hold;
    Window* to = window_of(h);
    if (!to || !to->top || to->top->leaf || !to->top->pane.talk || !to->top->shown_at) return;
    for (Window* o = g_desk.first; o; o = o->next) {
        if (o == to || !o->top || o->top->leaf || !o->top->pane.talk || !o->top->pane.front) continue;
        say(o->top->pane, Word('U').word(word[0]).word(word[1]));
        say(to->top->pane, Word('V').word(word[0]).word(word[1]));
        return;
    }
}

/// What the desk told us is not asked of it again: old news would come true by that.
inline void activate(Queue& q, uptr h, u32 how, bool told) {
    const uptr old = q.active;
    if (old == h) return;
    if (h) {
        Hold hold;
        const Window* w = window_of(h);
        if (!w || is_child(*w)) return;
    }
    if (h && hooked(5)) {
        const ActivateFacts f{ how == 2, old };
        if (run_hooks(5, 0, 5, h, reinterpret_cast<iptr>(&f))) return;
    }
    if (old) {
        (void)deliver(old, WM_NCACTIVATE, 0, 0);
        (void)deliver(old, WM_ACTIVATE, 0, static_cast<iptr>(h));
        if (!h) (void)deliver(old, WM_ACTIVATEAPP, 0, 0);
    }
    q.active = h;
    g_desk.foreground = h;
    if (!h) {
        set_focus(q, 0);
        return;
    }
    {
        Hold hold;
        if (Window* w = window_of(h)) {
            unlink_window(*w);
            link_window(*w, nullptr, false);
        }
    }
    if (!old) (void)deliver(h, WM_ACTIVATEAPP, 1, 0);
    (void)deliver(h, WM_NCACTIVATE, 1, 0);
    (void)deliver(h, WM_ACTIVATE, how, static_cast<iptr>(old));
    Window* w = nullptr;
    bool keep_ = false;
    {
        Hold hold;
        w = window_of(h);
        const Window* f = window_of(q.focus);
        keep_ = !w || (f && &top_of(*f) == w);
    }
    if (!keep_ && q.active == h) set_focus(q, h);
    if (q.active == h && !told) lift(h);
}

inline void lose_window(Queue& q, uptr h) {
    const auto inside = [&](uptr which) {
        Hold hold;
        const Window *w = window_of(h), *f = window_of(which);
        return w && f && grows_in(w, f);
    };
    if (inside(q.capture)) {
        const uptr c = q.capture;
        q.capture = 0;
        (void)deliver(c, WM_CAPTURECHANGED, 0, 0);
    }
    if (q.active == h) {
        uptr next = 0;
        {
            Hold hold;
            const Window* w = window_of(h);
            const Window* o = w && w->owner ? &top_of(*w->owner) : nullptr;
            if (o && (o->style & WS_VISIBLE) && !(o->style & WS_DISABLED)) next = o->self;
            for (const Window* c = g_desk.first; !next && c; c = c->next)
                if (c != w && c->queue == my_index() && (c->style & WS_VISIBLE) && !(c->style & WS_DISABLED) && !(c->top && c->top->leaf) && !(c->ex & WS_EX_NOACTIVATE)) next = c->self;
        }
        activate(q, next, 1);
    } else if (inside(q.focus)) {
        uptr next = 0;
        {
            Hold hold;
            const Window* w = window_of(h);
            next = w && is_child(*w) && w->parent ? w->parent->self : 0;
        }
        set_focus(q, next);
    }
}

}
