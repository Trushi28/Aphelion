#pragma once
#include "akmenu.hpp"

namespace mach::oc {

struct WindowKeeper : Responder {
    Window* window;
    Str* nib;
    id document;
    bool loaded;
};
struct ViewKeeper : Responder {
    View* view;
    Str *title, *nib;
    id with;
    bool loaded, asking;
    Array* children;
    ViewKeeper* parent;
    Size wish;
};
MACH_KIND(NSWindowController, NSResponder, WindowKeeper)
MACH_KIND(NSViewController, NSResponder, ViewKeeper)

inline id editor_of(Window* w);
inline bool is_editor(id o);
inline bool focus_by_mouse(View* v);
inline void press_button(id b);
inline void quiet_text(id o);
inline void show_tip(Window* w, Event* e);

inline bool make_first(Window* w, id to) {
    if (w->first == to) return true;
    keep(w);
    retain(to);
    if (const id old = w->first) {
        if (!send<bool>(old, SEL_("resignFirstResponder"))) {
            release(to);
            release(w);
            return false;
        }
        if (is_a(old, NSView)) spoil(static_cast<View*>(old));
        w->first = nullptr;
    }
    if (to && to != w) {
        w->first = to;
        if (!send<bool>(to, SEL_("becomeFirstResponder"))) w->first = nullptr;
        else if (is_a(w->first, NSView)) spoil(static_cast<View*>(w->first));
    }
    later(to);
    later(w);
    return true;
}

inline void mouse_event(Window* w, Event* e) {
    static constexpr const char* DOWN[] = { "mouseDown:", "rightMouseDown:", "otherMouseDown:" };
    static constexpr const char* UP[] = { "mouseUp:", "rightMouseUp:", "otherMouseUp:" };
    static constexpr const char* DRAG[] = { "mouseDragged:", "rightMouseDragged:", "otherMouseDragged:" };
    const bool down = e->type == LEFT_DOWN || e->type == RIGHT_DOWN || e->type == OTHER_DOWN, up = e->type == LEFT_UP || e->type == RIGHT_UP || e->type == OTHER_UP;
    const u32 which = e->type == LEFT_DOWN || e->type == LEFT_UP || e->type == LEFT_DRAGGED ? 0 : e->type == RIGHT_DOWN || e->type == RIGHT_UP || e->type == RIGHT_DRAGGED ? 1 : 2;
    View*& held = which == 0 ? w->mouse_view : w->right_view;
    if (down) {
        View* v = static_cast<View*>(send(w->root, SEL_("hitTest:"), e->at));
        held = v;
        if (!v) return;
        if (which == 0 && !is_under(v, w->strip) && w->first != v) {
            if (focus_by_mouse(v) && send<bool>(v, SEL_("acceptsFirstResponder"))) (void)make_first(w, v);
            else if (w->first && is_editor(w->first) && !is_a(v, NSView)) (void)make_first(w, nullptr);
        }
        if (held) send<void>(held, name_of(DOWN[which]), e);
        return;
    }
    if (View* v = held) {
        if (up) held = nullptr;
        send<void>(v, name_of(up ? UP[which] : DRAG[which]), e);
    }
}

MACH_FILL(NSWindow) {
    c.gone([](Window* w) {
        if (g_app) {
            if (g_app->key == w) g_app->key = nullptr;
            if (g_app->main == w) g_app->main = nullptr;
        }
        close_pane(w);
        quiet_text(w->first);
        w->first = nullptr;
        if (w->root) {
            tell_window(w->root, nullptr);
            release(w->root);
        }
        release(w->title);
        release(w->name);
        release(w->back);
        release(w->editor);
        for (u64 i = 0; w->children && i < w->children->count; ++i) static_cast<Window*>(w->children->at[i])->host = nullptr;
        release(w->children);
    });
    c.at("contentRectForFrameRect:styleMask:", [](Class, SEL, Rect r, u64 style) -> Rect { return { r.x, r.y, r.w, r.h - title_high(style) }; });
    c.at("frameRectForContentRect:styleMask:", [](Class, SEL, Rect r, u64 style) -> Rect { return { r.x, r.y, r.w, r.h + title_high(style) }; });
    c.at("minFrameWidthWithTitle:styleMask:", [](Class, SEL, Str* t, u64) -> f64 { return label_width(t, menu_font()) + 80; });
    c.at("windowNumberAtPoint:belowWindowWithWindowNumber:", [](Class, SEL, Point, i64) -> i64 { return 0; });
    c.at("setAllowsAutomaticWindowTabbing:", [](Class, SEL, bool) {});
    c.on("initWithContentRect:styleMask:backing:defer:", [](Window* self, SEL, Rect r, u64 style, u64, bool) -> id {
        self = static_cast<Window*>(send_above(NSWindow, self, SEL_("init")));
        if (!self) return nullptr;
        (void)app();
        self->style = style;
        self->frame = { r.x, r.y, r.w, r.h + title_high(style) };
        self->released = self->opaque = self->movable = true;
        self->panel = is_a(self->isa, &NSPanel.plain);
        if (self->panel) self->released = false;
        self->number = ++g_window_number;
        self->title = keep(text(""));
        self->root = static_cast<View*>(send(send(RootView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, r.w, r.h }));
        self->root->window = self;
        self->root->next = self;
        View* inside = static_cast<View*>(send(send(NSView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, r.w, r.h }));
        send<void>(self, SEL_("setContentView:"), inside);
        release(inside);
        return self;
    });
    c.on("initWithContentRect:styleMask:backing:defer:screen:", [](id self, SEL, Rect r, u64 style, u64 backing, bool defer, id) -> id { return send(self, SEL_("initWithContentRect:styleMask:backing:defer:"), r, style, backing, defer); });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithContentRect:styleMask:backing:defer:"), Rect{ 0, 0, 480, 300 }, 15ull, 2ull, false); });
    c.at("windowWithContentViewController:", [](Class k, SEL, ViewKeeper* v) -> id {
        View* view = static_cast<View*>(send(v, SEL_("view")));
        Window* w = static_cast<Window*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithContentRect:styleMask:backing:defer:"), Rect{ 0, 0, view->frame.w, view->frame.h }, 15ull, 2ull, false)));
        send<void>(w, SEL_("setContentViewController:"), v);
        return w;
    });
    c.on("contentView", [](Window* self, SEL) -> id { return self->content; });
    c.on("setContentView:", [](Window* self, SEL, View* v) {
        if (v == self->content) return;
        const Rect r{ 0, 0, self->root->frame.w, self->root->frame.h - self->strip_high };
        if (self->content) send<void>(self->content, SEL_("removeFromSuperview"));
        self->content = v;
        if (!v) return;
        send<void>(v, SEL_("setFrame:"), r);
        add_view(self->root, v, 0);
        spoil_window(self);
    });
    c.on("contentViewController", [](Window* self, SEL) -> id { return is_a(self->controller, NSViewController) ? self->controller : nullptr; });
    c.on("setContentViewController:", [](Window* self, SEL, ViewKeeper* v) {
        static constinit u8 key = 0;
        tie(self, &key, v, 0x301);
        if (!v) return;
        View* view = static_cast<View*>(send(v, SEL_("view")));
        if (view && view->frame.w > 0 && view->frame.h > 0) send<void>(self, SEL_("setContentSize:"), Size{ view->frame.w, view->frame.h });
        send<void>(self, SEL_("setContentView:"), view);
        if (v->title) send<void>(self, SEL_("setTitle:"), v->title);
        v->next = self;
        if (view) view->next = v;
        if (answers(v, SEL_("viewWillAppear"))) send<void>(v, SEL_("viewWillAppear"));
        if (answers(v, SEL_("viewDidAppear"))) after(0, v, SEL_("viewDidAppear"), nullptr);
    });
    c.on("frame", [](Window* self, SEL) -> Rect { return self->frame; });
    c.on("contentRectForFrameRect:", [](Window* self, SEL, Rect r) -> Rect { return { r.x, r.y, r.w, r.h - title_high(self->style) }; });
    c.on("frameRectForContentRect:", [](Window* self, SEL, Rect r) -> Rect { return { r.x, r.y, r.w, r.h + title_high(self->style) }; });
    c.on("contentLayoutRect", [](Window* self, SEL) -> Rect { return { 0, 0, self->frame.w, self->frame.h - title_high(self->style) }; });
    c.on("setFrame:display:", [](Window* self, SEL, Rect r, bool) { set_frame(self, r); });
    c.on("setFrame:display:animate:", [](Window* self, SEL, Rect r, bool, bool) { set_frame(self, r); });
    c.on("setFrameOrigin:", [](Window* self, SEL, Point p) { set_frame(self, { p.x, p.y, self->frame.w, self->frame.h }); });
    c.on("setFrameTopLeftPoint:", [](Window* self, SEL, Point p) { set_frame(self, { p.x, p.y - self->frame.h, self->frame.w, self->frame.h }); });
    c.on("cascadeTopLeftFromPoint:", [](Window* self, SEL, Point p) -> Point {
        if (p.x != 0 || p.y != 0) set_frame(self, { p.x, p.y - self->frame.h, self->frame.w, self->frame.h });
        return { self->frame.x + 20, self->frame.y + self->frame.h - 20 };
    });
    c.on("setContentSize:", [](Window* self, SEL, Size s) {
        const f64 h = s.h + title_high(self->style);
        set_frame(self, { self->frame.x, self->frame.y + self->frame.h - h, s.w, h });
    });
    c.on("center", [](Window* self, SEL) {
        const Rect r = send<Rect>(send(NSScreen, SEL_("mainScreen")), SEL_("frame"));
        set_frame(self, { floor((r.w - self->frame.w) / 2), floor((r.h - self->frame.h) * 0.6), self->frame.w, self->frame.h });
    });
    c.on("title", [](Window* self, SEL) -> id { return self->title; });
    c.on("setTitle:", [](Window* self, SEL, id v) {
        assign(self->title, v);
        name_pane(self);
    });
    for (const char* n : { "subtitle", "representedURL" }) c.on(n, [](Window*, SEL) -> id { return nullptr; });
    c.on("identifier", [](Window* self, SEL) -> id { return self->name; });
    c.on("setIdentifier:", [](Window* self, SEL, id v) { assign(self->name, v); });
    c.on("delegate", [](Window* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](Window* self, SEL, id v) { self->delegate = v; });
    c.on("windowController", [](Window* self, SEL) -> id { return self->controller; });
    c.on("setWindowController:", [](Window* self, SEL, id v) { self->controller = v; });
    c.on("styleMask", [](Window* self, SEL) -> u64 { return self->style; });
    c.on("setStyleMask:", [](Window* self, SEL, u64 v) {
        self->frame.h += title_high(v) - title_high(self->style);
        self->style = v;
        say_limits(self);
    });
    c.on("minSize", [](Window* self, SEL) -> Size { return { self->least.w, self->least.h + title_high(self->style) }; });
    c.on("contentMinSize", [](Window* self, SEL) -> Size { return self->least; });
    c.on("maxSize", [](Window* self, SEL) -> Size { return self->most.w > 0 ? Size{ self->most.w, self->most.h + title_high(self->style) } : Size{ 3.4e38, 3.4e38 }; });
    c.on("contentMaxSize", [](Window* self, SEL) -> Size { return self->most.w > 0 ? self->most : Size{ 3.4e38, 3.4e38 }; });
    static constexpr auto bounds = [](Window* w, bool least_, Size s) {
        (least_ ? w->least : w->most) = s;
        say_limits(w);
    };
    c.on("setMinSize:", [](Window* self, SEL, Size s) { bounds(self, true, { s.w, most(s.h - title_high(self->style), 0.0) }); });
    c.on("setContentMinSize:", [](Window* self, SEL, Size s) { bounds(self, true, s); });
    c.on("setMaxSize:", [](Window* self, SEL, Size s) { bounds(self, false, { s.w, s.h - title_high(self->style) }); });
    c.on("setContentMaxSize:", [](Window* self, SEL, Size s) { bounds(self, false, s); });
    c.on("backgroundColor", [](Window* self, SEL) -> id { return self->back ? self->back : send(NSColor, SEL_("windowBackgroundColor")); });
    c.on("setBackgroundColor:", [](Window* self, SEL, id v) {
        assign(self->back, v);
        spoil_window(self);
    });
    c.on("isVisible", [](Window* self, SEL) { return self->shown; });
    c.on("isKeyWindow", [](Window* self, SEL) { return self->key; });
    c.on("isMainWindow", [](Window* self, SEL) { return self->main; });
    c.on("canBecomeKeyWindow", [](Window* self, SEL) { return (self->style & 9) != 0; });
    c.on("canBecomeMainWindow", [](Window* self, SEL) { return (self->style & 9) != 0 && !self->panel; });
    c.on("makeKeyAndOrderFront:", [](Window* self, SEL, id) { order_front(self, true); });
    c.on("makeKeyWindow", [](Window* self, SEL) { window_key(self, true); });
    c.on("makeMainWindow", [](Window*, SEL) {});
    c.on("orderFront:", [](Window* self, SEL, id) { order_front(self, false); });
    c.on("orderFrontRegardless", [](Window* self, SEL) { order_front(self, false); });
    for (const char* n : { "orderBack:", "miniaturize:", "deminiaturize:", "zoom:", "toggleFullScreen:", "performMiniaturize:", "performZoom:", "runToolbarCustomizationPalette:", "print:" }) c.on(n, [](Window*, SEL, id) {});
    c.on("orderOut:", [](Window* self, SEL, id) { order_out(self); });
    c.on("orderWindow:relativeTo:", [](Window* self, SEL, i64 how, i64) {
        if (how) order_front(self, false);
        else order_out(self);
    });
    c.on("close", [](Window* self, SEL) { close_window(self); });
    c.on("performClose:", [](Window* self, SEL, id) {
        const bool person = self->by_user;
        self->by_user = false;
        if (!(self->style & 2) && !person) return;
        if (self->sheet) return;
        const id who = answers(self->delegate, SEL_("windowShouldClose:")) ? self->delegate : answers(self, SEL_("windowShouldClose:")) ? static_cast<id>(self) : nullptr;
        if (who && !send<bool>(who, SEL_("windowShouldClose:"), self)) return;
        app()->closed_by_user = true;
        send<void>(self, SEL_("close"));
    });
    c.on("isReleasedWhenClosed", [](Window* self, SEL) { return self->released; });
    c.on("setReleasedWhenClosed:", [](Window* self, SEL, bool v) { self->released = v; });
    c.on("firstResponder", [](Window* self, SEL) -> id { return self->first ? self->first : self; });
    c.on("makeFirstResponder:", [](Window* self, SEL, id v) { return make_first(self, v); });
    c.on("initialFirstResponder", [](Window* self, SEL) -> id { return self->first_wish; });
    c.on("setInitialFirstResponder:", [](Window* self, SEL, id v) { self->first_wish = v; });
    c.on("acceptsFirstResponder", [](Window*, SEL) { return true; });
    c.on("selectNextKeyView:", [](Window* self, SEL, id) { move_focus(self, false); });
    c.on("selectPreviousKeyView:", [](Window* self, SEL, id) { move_focus(self, true); });
    c.on("selectKeyViewFollowingView:", [](Window* self, SEL, id) { move_focus(self, false); });
    c.on("selectKeyViewPrecedingView:", [](Window* self, SEL, id) { move_focus(self, true); });
    c.on("recalculateKeyViewLoop", [](Window*, SEL) {});
    c.on("fieldEditor:forObject:", [](Window* self, SEL, bool, id) -> id { return editor_of(self); });
    c.on("endEditingFor:", [](Window* self, SEL, id) { (void)make_first(self, nullptr); });
    c.on("defaultButtonCell", [](Window* self, SEL) -> id { return self->default_button; });
    c.on("setDefaultButtonCell:", [](Window* self, SEL, id v) { self->default_button = v; });
    c.on("sendEvent:", [](Window* self, SEL, Event* e) {
        keep(self);
        if (e->type != MOVED && e->type != KEY_UP) drop_tip();
        switch (e->type) {
            case KEY_DOWN: send<void>(self->first ? self->first : static_cast<id>(self), SEL_("keyDown:"), e); break;
            case KEY_UP: send<void>(self->first ? self->first : static_cast<id>(self), SEL_("keyUp:"), e); break;
            case FLAGS_CHANGED: send<void>(self->first ? self->first : static_cast<id>(self), SEL_("flagsChanged:"), e); break;
            case SCROLL:
            case MAGNIFY: {
                const id v = send(self->root, SEL_("hitTest:"), e->at);
                if (v) send<void>(v, e->type == SCROLL ? SEL_("scrollWheel:") : SEL_("magnifyWithEvent:"), e);
                break;
            }
            case MOVED: {
                follow_mouse(self, e, e->at.x < 0 && e->at.y < 0);
                show_tip(self, e);
                if (self->tells_moves && self->first && answers(self->first, SEL_("mouseMoved:"))) send<void>(self->first, SEL_("mouseMoved:"), e);
                break;
            }
            case LEFT_DRAGGED:
            case LEFT_UP:
            case LEFT_DOWN:
            case RIGHT_DOWN:
            case RIGHT_UP:
            case RIGHT_DRAGGED:
            case OTHER_DOWN:
            case OTHER_UP:
            case OTHER_DRAGGED: mouse_event(self, e); break;
            default: break;
        }
        release(self);
    });
    c.on("keyDown:", [](Window* self, SEL, Event* e) {
        if (send<bool>(self, SEL_("performKeyEquivalent:"), e)) return;
        const u32 u = length_of(e->letters) ? unit(e->letters, 0) : 0;
        if (u == 9 || u == 25) return move_focus(self, u == 25);
        if ((u == 13 || u == 3) && self->default_button) return press_button(self->default_button);
        if (u == 27 && self->panel) return send<void>(self, SEL_("cancelOperation:"), static_cast<id>(nullptr));
    });
    c.on("cancelOperation:", [](Window* self, SEL, id) {
        if (self->panel && self->style & 2) send<void>(self, SEL_("performClose:"), static_cast<id>(nullptr));
    });
    c.on("performKeyEquivalent:", [](Window* self, SEL name, Event* e) { return send<bool>(self->root, name, e); });
    for (const char* n : { "display", "displayIfNeeded" }) c.on(n, [](Window* self, SEL) { paint_window(self); });
    for (const char* n : { "setViewsNeedDisplay:" }) c.on(n, [](Window* self, SEL, bool v) {
        if (v) spoil_window(self);
    });
    c.on("viewsNeedDisplay", [](Window* self, SEL) { return !self->dirty.empty(); });
    c.on("invalidateCursorRectsForView:", [](Window*, SEL, View* v) {
        for (const CursorPlace& p : v->cursors) release(p.cursor);
        v->cursors.drop();
    });
    c.on("acceptsMouseMovedEvents", [](Window* self, SEL) { return self->tells_moves; });
    c.on("setAcceptsMouseMovedEvents:", [](Window* self, SEL, bool v) { self->tells_moves = v; });
    c.on("mouseLocationOutsideOfEventStream", [](Window* self, SEL) -> Point { return { app()->mouse.x - self->frame.x, app()->mouse.y - self->frame.y }; });
    c.on("nextEventMatchingMask:", [](Window*, SEL, u64 mask) -> id { return send(g_app, SEL_("nextEventMatchingMask:untilDate:inMode:dequeue:"), mask, send(NSDate, SEL_("distantFuture")), static_cast<id>(nullptr), true); });
    c.on("nextEventMatchingMask:untilDate:inMode:dequeue:", [](Window*, SEL name, u64 mask, id until, id mode, bool take) -> id { return send(g_app, name, mask, until, mode, take); });
    c.on("currentEvent", [](Window*, SEL) -> id { return g_app->now; });
    c.on("postEvent:atStart:", [](Window*, SEL, Event* e, bool front) { queue_event(e, front); });
    c.on("windowNumber", [](Window* self, SEL) -> i64 { return self->number; });
    c.on("level", [](Window* self, SEL) -> i64 { return self->level; });
    c.on("setLevel:", [](Window* self, SEL, i64 v) { self->level = v; });
    for (const char* n : { "screen", "deepestScreen" }) c.on(n, [](Window*, SEL) -> id { return send(NSScreen, SEL_("mainScreen")); });
    c.on("backingScaleFactor", [](Window* self, SEL) -> f64 { return scale_of(self); });
    static constexpr auto to_screen = [](Window* w, Point p) -> Point { return { p.x + w->frame.x, p.y + w->frame.y }; };
    static constexpr auto from_screen = [](Window* w, Point p) -> Point { return { p.x - w->frame.x, p.y - w->frame.y }; };
    for (const char* n : { "convertBaseToScreen:", "convertPointToScreen:" }) c.on(n, [](Window* self, SEL, Point p) -> Point { return to_screen(self, p); });
    for (const char* n : { "convertScreenToBase:", "convertPointFromScreen:" }) c.on(n, [](Window* self, SEL, Point p) -> Point { return from_screen(self, p); });
    c.on("convertRectToScreen:", [](Window* self, SEL, Rect r) -> Rect { return { r.x + self->frame.x, r.y + self->frame.y, r.w, r.h }; });
    c.on("convertRectFromScreen:", [](Window* self, SEL, Rect r) -> Rect { return { r.x - self->frame.x, r.y - self->frame.y, r.w, r.h }; });
    c.on("isDocumentEdited", [](Window* self, SEL) { return self->edited; });
    c.on("setDocumentEdited:", [](Window* self, SEL, bool v) { self->edited = v; });
    c.on("isOpaque", [](Window* self, SEL) { return self->opaque; });
    c.on("setOpaque:", [](Window* self, SEL, bool v) { self->opaque = v; });
    c.on("alphaValue", [](Window*, SEL) -> f64 { return 1; });
    c.on("graphicsContext", [](Window*, SEL) -> id { return now_drawing(); });
    for (const char* n : { "isMiniaturized", "isZoomed", "inLiveResize", "isExcludedFromWindowsMenu", "ignoresMouseEvents", "isMovableByWindowBackground", "hidesOnDeactivate", "isFloatingPanel", "worksWhenModal", "setFrameAutosaveName:", "setFrameUsingName:", "isOnActiveSpace", "titlebarAppearsTransparent" }) c.on(n, [](Window*, SEL) { return false; });
    c.on("occlusionState", [](Window* self, SEL) -> u64 { return self->shown ? 2 : 0; });
    c.on("undoManager", [](Window* self, SEL) -> id {
        if (answers(self->delegate, SEL_("windowWillReturnUndoManager:"))) return send(self->delegate, SEL_("windowWillReturnUndoManager:"), self);
        static constinit u8 key = 0;
        id m = tied(self, &key);
        if (!m) {
            m = autorelease(send(send(NSUndoManager, SEL_("alloc")), SEL_("init")));
            tie(self, &key, m, 0x301);
        }
        return m;
    });
    static constexpr auto begin = [](Window* w, Window* sheet, void* done) {
        if (w->sheet) return;
        w->sheet = keep(sheet);
        sheet->parent = w;
        sheet->sheet_done = block_copy(done);
        w->mouse_view = nullptr;
        order_front(sheet, true);
    };
    c.on("beginSheet:completionHandler:", [](Window* self, SEL, Window* sheet, void* done) { begin(self, sheet, done); });
    static constexpr auto end = [](Window* w, Window* sheet, i64 code) {
        if (w->sheet != sheet || !sheet) return;
        void* done = sheet->sheet_done;
        sheet->sheet_done = nullptr;
        sheet->parent = nullptr;
        w->sheet = nullptr;
        order_out(sheet);
        if (w->shown) window_key(w, true);
        if (done) {
            call_block<void>(done, code);
            block_release(done);
        }
        later(sheet);
    };
    c.on("endSheet:", [](Window* self, SEL, Window* sheet) { end(self, sheet, -1000); });
    c.on("endSheet:returnCode:", [](Window* self, SEL, Window* sheet, i64 code) { end(self, sheet, code); });
    c.on("attachedSheet", [](Window* self, SEL) -> id { return self->sheet; });
    c.on("sheetParent", [](Window* self, SEL) -> id { return self->parent; });
    c.on("isSheet", [](Window* self, SEL) { return self->parent != nullptr; });
    c.on("addChildWindow:ordered:", [](Window* self, SEL, Window* w, i64) {
        if (!self->children) self->children = new_list();
        put(self->children, w);
        w->host = self;
        order_front(w, false);
    });
    c.on("removeChildWindow:", [](Window* self, SEL, Window* w) {
        if (const u64 at = self->children ? place_of(self->children, w, true) : NOT_FOUND; at != NOT_FOUND) {
            w->host = nullptr;
            take_out(self->children, at);
        }
    });
    c.on("parentWindow", [](Window* self, SEL) -> id { return self->host; });
    c.on("miniwindowTitle", [](Window* self, SEL) -> id { return self->title; });
    c.on("setMiniwindowTitle:", [](Window*, SEL, id) {});
    c.on("childWindows", [](Window* self, SEL) -> id { return self->children; });
    c.on("standardWindowButton:", [](Window*, SEL, u64) -> id { return nullptr; });
    c.on("toolbar", [](Window*, SEL) -> id { return nullptr; });
    c.on("setSheet:", [](Window*, SEL, id) {});
    c.on("validateMenuItem:", [](Window* self, SEL, Item* i) {
        if (i->action == SEL_("performClose:")) return (self->style & 2) != 0;
        return i->action != SEL_("performMiniaturize:") && i->action != SEL_("performZoom:") && i->action != SEL_("toggleFullScreen:");
    });
}
MACH_FILL(NSPanel) {
    for (const char* n : { "setFloatingPanel:", "setBecomesKeyOnlyIfNeeded:", "setWorksWhenModal:" }) c.on(n, [](Window*, SEL, bool) {});
}

/// The program itself: takes events, hands them on, runs until somebody stops it.
inline f64 until_uptime(const Date* d) { return !d ? 0 : d->at > 1e14 ? FOREVER : uptime() + (d->at - now_date()); }
inline void tell_error(id wrong) {
    PoolGuard pool;
    write_log(text_of("*** An uncaught exception was raised: %s", bytes_of(static_cast<Str*>(send(wrong, SEL_("description"))))));
}
inline Event* next_event(App* a, u64 mask, f64 until, bool take, const bool* stop = nullptr) {
    for (bool last = false;;) {
        for (u64 i = 0; i < a->events.count; ++i) {
            Event* e = a->events[i];
            if (e->window && !e->window->shown && e->type != KEY_UP) {
                a->events.remove(i--);
                release(e);
                continue;
            }
            if (!(mask >> (e->type & 63) & 1)) continue;
            if (!take) return e;
            a->events.remove(i);
            autorelease(e);
            Event* seen = nullptr;
            if (const id wrong = guarded([&] { seen = watched(a, e); })) {
                tell_error(wrong);
                seen = e;
            }
            if (!seen) {
                i = ~0ull;
                continue;
            }
            assign(a->now, seen);
            return seen;
        }
        if ((stop && *stop) || (a->closed_by_user && a->running && !a->modal.count)) return nullptr;
        if (last) return nullptr;
        last = uptime() >= until;
        (void)run_slice(g_main_loop, last ? 0 : until);
    }
}
inline void finish_launching(App* a) {
    if (a->launched) return;
    app_note("NSApplicationWillFinishLaunchingNotification", "applicationWillFinishLaunching:");
    a->launched = true;
    app_note("NSApplicationDidFinishLaunchingNotification", "applicationDidFinishLaunching:");
    app_active(true);
}
inline void work(App* a, Event* e) {
    PoolGuard pool;
    keep(e);
    if (const id wrong = guarded([&] { send<void>(a, SEL_("sendEvent:"), e); })) tell_error(wrong);
    release(e);
}
inline i64 run_modal(Window* w) {
    App* a = app();
    a->modal.push({ w, 0, false });
    const u64 deep = a->modal.count;
    if (w) order_front(w, true);
    while (a->modal.count >= deep && !a->modal[deep - 1].done && (!w || w->shown)) {
        PoolGuard pool;
        if (Event* e = next_event(a, ~0ull, FOREVER, true, &a->modal[deep - 1].done)) work(a, e);
    }
    const i64 code = a->modal[deep - 1].done ? a->modal[deep - 1].code : -1001;
    while (a->modal.count >= deep) a->modal.remove(a->modal.count - 1);
    if (a->windows && a->windows->count && !a->key) {
        for (u64 i = 0; i < a->windows->count; ++i)
            if (Window* n = static_cast<Window*>(a->windows->at[i]); n != w && send<bool>(n, SEL_("canBecomeKeyWindow"))) {
                window_key(n, true);
                break;
            }
    }
    return code;
}
inline bool any_window(const App* a) {
    for (u64 i = 0; a->windows && i < a->windows->count; ++i)
        if (static_cast<Window*>(a->windows->at[i])->style & 1) return true;
    return false;
}

MACH_FILL(NSApplication) {
    c.at("sharedApplication", [](Class k, SEL) -> id {
        if (!g_app) {
            g_app = static_cast<App*>(make_object(k));
            g_app->windows = new_list();
            g_app = static_cast<App*>(send(g_app, SEL_("init")));
            g_before_wait = &paint_all;
        }
        return g_app;
    });
    c.on("delegate", [](App* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](App* self, SEL, id v) { self->delegate = v; });
    c.on("finishLaunching", [](App* self, SEL) { finish_launching(self); });
    c.on("run", [](App* self, SEL) {
        const bool outer = self->running;
        self->running = true;
        self->stopped = false;
        {
            PoolGuard pool;
            if (const id wrong = guarded([&] { finish_launching(self); })) tell_error(wrong);
        }
        while (!self->stopped) {
            PoolGuard pool;
            if (Event* e = next_event(self, ~0ull, FOREVER, true, &self->stopped)) work(self, e);
            if (!self->closed_by_user || self->events.count) continue;
            self->closed_by_user = false;
            if (any_window(self)) continue;
            const SEL ask = SEL_("applicationShouldTerminateAfterLastWindowClosed:");
            if (answers(self->delegate, ask)) (void)send<bool>(self->delegate, ask, self);
            if (!any_window(self)) send<void>(self, SEL_("terminate:"), self);
        }
        self->running = outer;
        self->stopped = false;
    });
    c.on("stop:", [](App* self, SEL, id) {
        if (self->modal.count) self->modal.last().done = true;
        else self->stopped = true;
        ring(g_main_loop);
    });
    c.on("isRunning", [](App* self, SEL) { return self->running; });
    c.on("terminate:", [](App* self, SEL, id) {
        if (self->leaving) return;
        if (answers(self->delegate, SEL_("applicationShouldTerminate:"))) {
            const u64 says = send<u64>(self->delegate, SEL_("applicationShouldTerminate:"), self);
            if (says == 0) return;
            if (says == 2) return;
        }
        self->leaving = true;
        app_note("NSApplicationWillTerminateNotification", "applicationWillTerminate:");
        exit(0);
    });
    c.on("replyToApplicationShouldTerminate:", [](App* self, SEL, bool yes) {
        if (!yes) return;
        self->leaving = true;
        app_note("NSApplicationWillTerminateNotification", "applicationWillTerminate:");
        exit(0);
    });
    c.on("nextEventMatchingMask:untilDate:inMode:dequeue:", [](App* self, SEL, u64 mask, Date* until, id, bool take) -> id {
        Event* e = next_event(self, mask, until_uptime(until), take);
        return e ? later(keep(e)) : nullptr;
    });
    c.on("discardEventsMatchingMask:beforeEvent:", [](App* self, SEL, u64 mask, Event* last) {
        for (u64 i = 0; i < self->events.count;) {
            Event* e = self->events[i];
            if (e == last) break;
            if (!(mask >> (e->type & 63) & 1)) {
                ++i;
                continue;
            }
            self->events.remove(i);
            release(e);
        }
    });
    c.on("postEvent:atStart:", [](App*, SEL, Event* e, bool front) {
        queue_event(e, front);
        ring(g_main_loop);
    });
    c.on("currentEvent", [](App* self, SEL) -> id { return self->now; });
    c.on("sendEvent:", [](App* self, SEL, Event* e) {
        Window* w = e->window;
        if (w && blocked(w) && e->type != FLAGS_CHANGED && e->type != KEY_UP) return;
        if (e->type == KEY_DOWN) {
            const u32 u = length_of(e->plain) ? unit(e->plain, 0) : 0;
            if (e->flags & (COMMAND | CONTROL) || u >= 0xF700) {
                if (w && send<bool>(w, SEL_("performKeyEquivalent:"), e)) return;
                if (e->flags & (COMMAND | CONTROL | FUNCTION) && menu_key(self->main_menu, e)) return;
            }
        }
        if (w) send<void>(w, SEL_("sendEvent:"), e);
    });
    c.on("sendAction:to:from:", [](App*, SEL, SEL name, id to, id from) { return send_action(name, to, from); });
    c.on("targetForAction:", [](App*, SEL, SEL name) -> id { return answers_action(name, nullptr, nullptr); });
    c.on("targetForAction:to:from:", [](App*, SEL, SEL name, id to, id from) -> id { return answers_action(name, to, from); });
    c.on("mainMenu", [](App* self, SEL) -> id { return self->main_menu; });
    c.on("setMainMenu:", [](App* self, SEL, id v) {
        assign(self->main_menu, v);
        menus_changed();
    });
    c.on("windowsMenu", [](App* self, SEL) -> id { return self->windows_menu; });
    c.on("setWindowsMenu:", [](App* self, SEL, id v) { assign(self->windows_menu, v); });
    c.on("helpMenu", [](App* self, SEL) -> id { return self->help_menu; });
    c.on("setHelpMenu:", [](App* self, SEL, id v) { assign(self->help_menu, v); });
    c.on("servicesMenu", [](App* self, SEL) -> id { return self->services_menu; });
    c.on("setServicesMenu:", [](App* self, SEL, id v) { assign(self->services_menu, v); });
    for (const char* n : { "setAppleMenu:", "registerServicesMenuSendTypes:returnTypes:", "setAppearance:", "updateWindows", "setPresentationOptions:", "setWindowsNeedUpdate:", "preventWindowOrdering", "activateIgnoringOtherApps:", "activate", "disableRelaunchOnLogin", "arrangeInFront:", "miniaturizeAll:", "changeWindowsItem:title:filename:", "addWindowsItem:title:filename:", "removeWindowsItem:", "registerForRemoteNotifications" }) c.on(n, [](App*, SEL) {});
    c.on("windows", [](App* self, SEL) -> id { return later(new_array(self->windows->at, self->windows->count)); });
    c.on("orderedWindows", [](App* self, SEL) -> id { return later(new_array(self->windows->at, self->windows->count)); });
    c.on("windowWithWindowNumber:", [](App* self, SEL, i64 n) -> id {
        for (u64 i = 0; i < self->windows->count; ++i)
            if (static_cast<Window*>(self->windows->at[i])->number == n) return self->windows->at[i];
        return nullptr;
    });
    c.on("keyWindow", [](App* self, SEL) -> id { return self->key; });
    c.on("mainWindow", [](App* self, SEL) -> id { return self->main; });
    c.on("isActive", [](App* self, SEL) { return self->active; });
    c.on("isHidden", [](App*, SEL) { return false; });
    c.on("deactivate", [](App*, SEL) { app_active(false); });
    for (const char* n : { "hide:", "unhide:", "hideOtherApplications:", "unhideAllApplications:", "orderFrontColorPanel:", "orderFrontCharacterPalette:", "showHelp:", "runPageLayout:" }) c.on(n, [](App*, SEL, id) {});
    c.on("activationPolicy", [](App* self, SEL) -> i64 { return self->policy; });
    c.on("setActivationPolicy:", [](App* self, SEL, i64 v) {
        self->policy = v;
        return true;
    });
    c.on("applicationIconImage", [](App* self, SEL) -> id { return self->icon; });
    c.on("setApplicationIconImage:", [](App* self, SEL, id v) { assign(self->icon, v); });
    c.on("requestUserAttention:", [](App* self, SEL, u64) -> i64 {
        if (self->main) desk::say(self->main->pane, desk::Word('W'));
        return 1;
    });
    c.on("cancelUserAttentionRequest:", [](App*, SEL, i64) {});
    c.on("dockTile", [](App*, SEL) -> id { return nullptr; });
    c.on("runModalForWindow:", [](App*, SEL, Window* w) -> i64 { return run_modal(w); });
    c.on("stopModalWithCode:", [](App* self, SEL, i64 code) {
        if (!self->modal.count) return;
        self->modal.last().code = code;
        self->modal.last().done = true;
        ring(g_main_loop);
    });
    c.on("stopModal", [](App* self, SEL) { send<void>(self, SEL_("stopModalWithCode:"), i64{ -1000 }); });
    c.on("abortModal", [](App* self, SEL) { send<void>(self, SEL_("stopModalWithCode:"), i64{ -1001 }); });
    c.on("modalWindow", [](App* self, SEL) -> id { return self->modal.count ? self->modal.last().window : nullptr; });
    c.on("beginSheet:modalForWindow:modalDelegate:didEndSelector:contextInfo:", [](App*, SEL, Window* sheet, Window* w, id, SEL, void*) { send<void>(w, SEL_("beginSheet:completionHandler:"), sheet, static_cast<void*>(nullptr)); });
    c.on("endSheet:", [](App*, SEL, Window* sheet) {
        if (sheet->parent) send<void>(sheet->parent, SEL_("endSheet:"), sheet);
    });
    c.on("endSheet:returnCode:", [](App*, SEL, Window* sheet, i64 code) {
        if (sheet->parent) send<void>(sheet->parent, SEL_("endSheet:returnCode:"), sheet, code);
    });
    c.on("effectiveAppearance", [](App*, SEL) -> id { return nullptr; });
    c.on("reportException:", [](App*, SEL, id wrong) { tell_error(wrong); });
    static constexpr auto about = [](id facts) { send<void>(kind_named("NSAlert")->plain.isa ? static_cast<id>(&kind_named("NSAlert")->plain) : nullptr, SEL_("aboutProgram:"), facts); };
    c.on("orderFrontStandardAboutPanel:", [](App*, SEL, id) { about(nullptr); });
    c.on("orderFrontStandardAboutPanelWithOptions:", [](App*, SEL, id facts) { about(facts); });
    c.on("undoManager", [](App*, SEL) -> id { return nullptr; });
    static constexpr auto undo_of = [](App* a) -> id {
        Window* w = a->key;
        return w ? send(w->first ? w->first : static_cast<id>(w), SEL_("undoManager")) : nullptr;
    };
    c.on("undo:", [](App* self, SEL, id) { send<void>(undo_of(self), SEL_("undo")); });
    c.on("redo:", [](App* self, SEL, id) { send<void>(undo_of(self), SEL_("redo")); });
    c.on("validateMenuItem:", [](App* self, SEL, Item* i) {
        if (i->action == SEL_("undo:")) return send<bool>(undo_of(self), SEL_("canUndo"));
        if (i->action == SEL_("redo:")) return send<bool>(undo_of(self), SEL_("canRedo"));
        for (const char* n : { "hide:", "unhide:", "hideOtherApplications:", "unhideAllApplications:", "orderFrontColorPanel:", "orderFrontCharacterPalette:", "showHelp:", "runPageLayout:", "arrangeInFront:" })
            if (strcmp(i->action, n) == 0) return false;
        return true;
    });
}

MACH_FILL(NSWindowController) {
    c.gone([](WindowKeeper* k) {
        if (k->window && k->window->controller == k) k->window->controller = nullptr;
        release(k->window);
        release(k->nib);
    });
    c.on("initWithWindow:", [](WindowKeeper* self, SEL, Window* w) -> id {
        self->window = keep(w);
        self->loaded = w != nullptr;
        if (w) {
            w->controller = self;
            w->released = false;
        }
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithWindow:"), static_cast<id>(nullptr)); });
    c.on("initWithWindowNibName:", [](WindowKeeper* self, SEL, id name) -> id {
        self = static_cast<WindowKeeper*>(send(self, SEL_("initWithWindow:"), static_cast<id>(nullptr)));
        if (self) self->nib = static_cast<Str*>(retain(name));
        return self;
    });
    c.on("windowNibName", [](WindowKeeper* self, SEL) -> id { return self->nib; });
    c.on("window", [](WindowKeeper* self, SEL) -> id {
        if (!self->loaded) {
            self->loaded = true;
            send<void>(self, SEL_("windowWillLoad"));
            send<void>(self, SEL_("loadWindow"));
            if (self->window) send<void>(self, SEL_("windowDidLoad"));
        }
        return self->window;
    });
    c.on("setWindow:", [](WindowKeeper* self, SEL, Window* w) {
        assign(self->window, w);
        self->loaded = true;
        if (!w) return;
        w->controller = self;
        w->released = false;
    });
    for (const char* n : { "windowWillLoad", "windowDidLoad" }) c.on(n, [](id, SEL) {});
    c.on("loadWindow", [](WindowKeeper* self, SEL) {
        if (self->nib) write_log(text_of("The window \"%s\" is described in a nib file, which cannot be read here.", bytes_of(self->nib)));
    });
    c.on("isWindowLoaded", [](WindowKeeper* self, SEL) { return self->loaded; });
    c.on("showWindow:", [](WindowKeeper* self, SEL, id from) {
        if (const id w = send(self, SEL_("window"))) send<void>(w, SEL_("makeKeyAndOrderFront:"), from);
    });
    c.on("close", [](WindowKeeper* self, SEL) { send<void>(self->window, SEL_("close")); });
    c.on("document", [](WindowKeeper* self, SEL) -> id { return self->document; });
    c.on("setDocument:", [](WindowKeeper* self, SEL, id v) { self->document = v; });
    c.on("contentViewController", [](WindowKeeper* self, SEL) -> id { return send(self->window, SEL_("contentViewController")); });
    c.on("setContentViewController:", [](WindowKeeper* self, SEL, id v) { send<void>(self->window, SEL_("setContentViewController:"), v); });
    for (const char* n : { "setShouldCascadeWindows:", "setWindowFrameAutosaveName:" }) c.on(n, [](id, SEL) {});
}

MACH_FILL(NSViewController) {
    c.gone([](ViewKeeper* k) {
        release(k->view);
        release(k->title);
        release(k->nib);
        release(k->with);
        release(k->children);
    });
    c.on("initWithNibName:bundle:", [](ViewKeeper* self, SEL, id name, id) -> id {
        self->nib = static_cast<Str*>(retain(name));
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithNibName:bundle:"), static_cast<id>(nullptr), static_cast<id>(nullptr)); });
    c.on("loadView", [](ViewKeeper* self, SEL) {
        if (self->nib) write_log(text_of("The view \"%s\" is described in a nib file, which cannot be read here.", bytes_of(self->nib)));
        id v = autorelease(send(send(NSView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, 480, 300 }));
        send<void>(self, SEL_("setView:"), v);
    });
    c.on("view", [](ViewKeeper* self, SEL) -> id {
        if (!self->view && !self->asking) {
            self->asking = true;
            send<void>(self, SEL_("loadView"));
            self->loaded = true;
            self->asking = false;
            send<void>(self, SEL_("viewDidLoad"));
        }
        return self->view;
    });
    c.on("setView:", [](ViewKeeper* self, SEL, id v) { assign(self->view, v); });
    c.on("isViewLoaded", [](ViewKeeper* self, SEL) { return self->view != nullptr; });
    for (const char* n : { "viewDidLoad", "viewWillAppear", "viewDidAppear", "viewWillDisappear", "viewDidDisappear", "viewWillLayout", "viewDidLayout", "updateViewConstraints" }) c.on(n, [](id, SEL) {});
    c.on("title", [](ViewKeeper* self, SEL) -> id { return self->title; });
    c.on("setTitle:", [](ViewKeeper* self, SEL, id v) { assign(self->title, v); });
    c.on("representedObject", [](ViewKeeper* self, SEL) -> id { return self->with; });
    c.on("setRepresentedObject:", [](ViewKeeper* self, SEL, id v) { assign(self->with, v); });
    c.on("preferredContentSize", [](ViewKeeper* self, SEL) -> Size { return self->wish; });
    c.on("setPreferredContentSize:", [](ViewKeeper* self, SEL, Size s) { self->wish = s; });
    c.on("childViewControllers", [](ViewKeeper* self, SEL) -> id { return self->children ? static_cast<id>(self->children) : later(new_array(nullptr, 0)); });
    c.on("addChildViewController:", [](ViewKeeper* self, SEL, ViewKeeper* v) {
        if (!self->children) self->children = new_list();
        put(self->children, v);
        v->parent = self;
    });
    c.on("parentViewController", [](ViewKeeper* self, SEL) -> id { return self->parent; });
}

}

namespace mach::oc::plain {

inline i32 NSApplicationMain(i32, const char**) {
    PoolGuard pool;
    const Dict* facts = static_cast<Dict*>(send(main_bundle(), SEL_("infoDictionary")));
    const id named = facts ? value_of(facts, "NSPrincipalClass") : nullptr;
    const Class k = is_text(named) ? class_named(bytes_of(static_cast<Str*>(named))) : nullptr;
    const id a = send(k && is_a(k, &NSApplication.plain) ? k : &NSApplication.plain, SEL_("sharedApplication"));
    for (const char* key : { "NSMainNibFile", "NSMainStoryboardFile" })
        if (const id nib = facts ? value_of(facts, key) : nullptr; is_text(nib)) write_log(text_of("The windows of this program are described in \"%s\", which cannot be read here.", bytes_of(static_cast<Str*>(nib))));
    send<void>(a, SEL_("run"));
    return 0;
}
inline bool NSApplicationLoad() {
    (void)app();
    return true;
}
inline void NSBeep() { (void)lx::call(lx::WRITE, 2, lx::at("\a"), 1); }

}
