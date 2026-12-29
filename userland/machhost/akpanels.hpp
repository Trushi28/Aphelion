#pragma once
#include "aktables.hpp"

namespace mach::oc {

struct Alert : Object {
    Str *says, *more;
    Array* buttons;
    u64 kind;
    View* extra;
    Window* window;
    TextField *head, *body;
    bool quiet;
    Button* never;
};
struct FilePanel : Window {
    bool saves, folders, files_not, several, laid, makes_not, hides_kind_not;
    Str *folder, *wish, *prompt, *message;
    Array *types, *names, *chosen;
    List<bool> is_folder;
    Table* table;
    TextField *field, *where;
    Button *good, *bad;
};
struct Board : Object {
    Str* name;
    Dict* had;
    i64 changes;
};

MACH_KIND(NSAlert, NSObject, Alert)
MACH_KIND(NSSavePanel, NSPanel, FilePanel)
MACH_KIND(NSOpenPanel, NSSavePanel, FilePanel)
MACH_KIND(NSPasteboard, NSObject, Board)
MACH_KIND(NSWorkspace, NSObject, NsObject)
MACH_KIND(NSAppearance, NSObject, Place)
MACH_KIND(NSAnimationContext, NSObject, NsObject)
MACH_KIND(NSSound, NSObject, NsObject)
MACH_KIND(NSSearchField, NSTextField, TextField)

inline Str* own(const char* s) { return text(s); }
inline id fresh(Kind& k, const Rect& r) { return autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), r)); }

/// Tells something and asks for one of a few answers.
inline Button* alert_button(Alert* a, Str* title) {
    Button* b = static_cast<Button*>(fresh(NSButton, { 0, 0, 80, 32 }));
    assign(b->title, title);
    b->bezel = 1;
    const i64 n = static_cast<i64>(a->buttons->count);
    b->tag = 1000 + n;
    b->target = a;
    b->action = SEL_("answered:");
    if (n == 0) send<void>(b, SEL_("setKeyEquivalent:"), text("\r"));
    else if (same(title, "Cancel")) send<void>(b, SEL_("setKeyEquivalent:"), text("\x1B"));
    put(a->buttons, b);
    return b;
}
inline void build_alert(Alert* a) {
    if (!a->buttons->count) (void)alert_button(a, own("OK"));
    constexpr f64 WIDE = 420, SIDE = 20, ICON = 48;
    const f64 left = SIDE + ICON + 16, room = WIDE - left - SIDE;
    Font *strong = system_font(13, true), *plain = system_font(12);
    const f64 head = ceil(TextJob(a->says ? a->says : own("Alert"), facts_for(strong, Colour{}), room - 4).size().h);
    const f64 body = a->more && a->more->count ? ceil(TextJob(a->more, facts_for(plain, Colour{}), room - 4).size().h) : 0;
    const f64 extra = a->extra ? a->extra->frame.h + 12 : 0, never = a->never ? 26 : 0;
    const f64 words = most(head + (body > 0 ? body + 8 : 0), ICON), high = SIDE + words + extra + never + 16 + 32 + 14;
    Window* w = static_cast<Window*>(send(send(NSPanel, SEL_("alloc")), SEL_("initWithContentRect:styleMask:backing:defer:"), Rect{ 0, 0, WIDE, high }, u64{ 1 }, u64{ 2 }, false));
    release(a->window);
    a->window = w;
    send<void>(w, SEL_("setTitle:"), send(send(NSProcessInfo, SEL_("processInfo")), SEL_("processName")));
    View* v = w->content;
    const auto label = [&](Str* s, Font* f, f64 top, f64 h, u32 ink) {
        TextField* t = static_cast<TextField*>(fresh(NSTextField, { left, high - top - h, room, h }));
        send<void>(t, SEL_("setStringValue:"), s);
        t->bezel = t->draws_back = false;
        t->fixed = t->still = true;
        assign(t->font, f);
        assign(t->ink, paint(ink));
        add_view(v, t, ~0ull);
    };
    label(a->says ? a->says : own("Alert"), strong, SIDE, head, look::INK);
    if (body > 0) label(a->more, plain, SIDE + head + 8, body, look::QUIET);
    struct Sign {
        static bool draw(void* block, Rect r) {
            Context* g = now_drawing();
            const u64 kind = *reinterpret_cast<const u64*>(static_cast<const u8*>(block) + 32);
            const Colour c = draw::colour(kind == 2 ? 0xE5484D : kind == 1 ? look::ACCENT : 0xF5A524);
            fill_round(g, { r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, (r.w - 4) / 2, c);
            const f64 x = r.x + r.w / 2 - 2.5;
            const bool tells = kind == 1;
            fill_round(g, { x, r.y + r.h * (tells ? 0.24 : 0.42), 5, r.h * 0.34 }, 2.5, draw::colour(0xFFFFFF));
            fill_round(g, { x, tells ? r.y + r.h * 0.75 - 5 : r.y + r.h * 0.25, 5, 5 }, 2.5, draw::colour(0xFFFFFF));
            return true;
        }
    };
    ImageView* sign = static_cast<ImageView*>(fresh(NSImageView, { SIDE, high - SIDE - ICON, ICON, ICON }));
    Picture* p = new_picture({ ICON, ICON });
    {
        Pixels* px = new_pixels(static_cast<i32>(ICON * g_scale), static_cast<i32>(ICON * g_scale));
        Context* g = later(new_context({ px->at, px->w, px->h, px->w }, { g_scale, 0, 0, -g_scale, 0, static_cast<f64>(px->h) }, false, false));
        const Drawing d(g);
        u64 fake[5] = { 0, 0, 0, 0, a->kind };
        (void)Sign::draw(fake, { 0, 0, ICON, ICON });
        p->pixels = keep(px);
    }
    assign(sign->image, p);
    add_view(v, sign, ~0ull);
    if (a->extra) {
        send<void>(a->extra, SEL_("setFrameOrigin:"), Point{ left, high - SIDE - words - extra });
        add_view(v, a->extra, ~0ull);
        w->first_wish = a->extra;
    }
    if (a->never) {
        send<void>(a->never, SEL_("setFrame:"), Rect{ left, 14 + 32 + 10, room, 18 });
        add_view(v, a->never, ~0ull);
    }
    f64 x = WIDE - SIDE + 6;
    for (u64 i = 0; i < a->buttons->count; ++i) {
        Button* b = static_cast<Button*>(a->buttons->at[i]);
        const f64 wide = most(button_size(b).w, 80.0);
        x -= wide;
        send<void>(b, SEL_("setFrame:"), Rect{ x, 14, wide, 32 });
        add_view(v, b, ~0ull);
        x += 4;
    }
}
MACH_FILL(NSAlert) {
    c.gone([](Alert* a) {
        release(a->says);
        release(a->more);
        release(a->buttons);
        release(a->extra);
        release(a->window);
        release(a->never);
    });
    c.on("init", [](Alert* self, SEL) -> id {
        self->buttons = new_list();
        return self;
    });
    c.at("alertWithError:", [](Class, SEL, id e) -> id {
        Alert* a = static_cast<Alert*>(autorelease(send(send(NSAlert, SEL_("alloc")), SEL_("init"))));
        assign(a->says, send(e, SEL_("localizedDescription")));
        assign(a->more, send(e, SEL_("localizedRecoverySuggestion")));
        return a;
    });
    c.at("aboutProgram:", [](Class, SEL, Dict* facts) {
        Alert* a = static_cast<Alert*>(autorelease(send(send(NSAlert, SEL_("alloc")), SEL_("init"))));
        const Dict* info = static_cast<Dict*>(send(main_bundle(), SEL_("infoDictionary")));
        const auto fact = [&](const char* option, const char* key) -> Str* {
            const id v = facts ? value_of(facts, option) : nullptr;
            const id o = v ? v : info ? value_of(info, key) : nullptr;
            return is_a(o, NSAttributedString) ? static_cast<Styled*>(o)->text : is_text(o) ? static_cast<Str*>(o) : nullptr;
        };
        Str* name = fact("ApplicationName", "CFBundleName");
        assign(a->says, name ? static_cast<id>(name) : send(send(NSProcessInfo, SEL_("processInfo")), SEL_("processName")));
        Str* version = fact("ApplicationVersion", "CFBundleShortVersionString");
        Str* rights = fact("Copyright", "NSHumanReadableCopyright");
        Str* more = later(new_text(NSMutableString, 32));
        if (version) append(more, text_of("Version %s", bytes_of(version)));
        if (rights) append(more, text_of("%s%s", more->count ? "\n" : "", bytes_of(rights)));
        assign(a->more, more);
        a->kind = 1;
        (void)send<i64>(a, SEL_("runModal"));
    });
    c.on("messageText", [](Alert* self, SEL) -> id { return self->says; });
    c.on("setMessageText:", [](Alert* self, SEL, id v) { assign(self->says, v); });
    c.on("informativeText", [](Alert* self, SEL) -> id { return self->more; });
    c.on("setInformativeText:", [](Alert* self, SEL, id v) { assign(self->more, v); });
    c.on("alertStyle", [](Alert* self, SEL) -> u64 { return self->kind; });
    c.on("setAlertStyle:", [](Alert* self, SEL, u64 v) { self->kind = v; });
    c.on("addButtonWithTitle:", [](Alert* self, SEL, Str* t) -> id { return alert_button(self, t); });
    c.on("buttons", [](Alert* self, SEL) -> id { return self->buttons; });
    c.on("accessoryView", [](Alert* self, SEL) -> id { return self->extra; });
    c.on("setAccessoryView:", [](Alert* self, SEL, id v) { assign(self->extra, v); });
    c.on("window", [](Alert* self, SEL) -> id {
        if (!self->window) build_alert(self);
        return self->window;
    });
    c.on("layout", [](Alert*, SEL) {});
    c.on("setIcon:", [](Alert*, SEL, id) {});
    c.on("showsSuppressionButton", [](Alert* self, SEL) { return self->never != nullptr; });
    c.on("setShowsSuppressionButton:", [](Alert* self, SEL, bool v) {
        if (!v) return let_go(self->never);
        if (!self->never) assign(self->never, send(NSButton, SEL_("checkboxWithTitle:target:action:"), text("Do not show this message again"), static_cast<id>(nullptr), static_cast<SEL>(nullptr)));
    });
    c.on("suppressionButton", [](Alert* self, SEL) -> id { return self->never; });
    c.on("answered:", [](Alert* self, SEL, Button* b) {
        Window* w = self->window;
        if (w->parent) return send<void>(w->parent, SEL_("endSheet:returnCode:"), w, b->tag);
        send<void>(app(), SEL_("stopModalWithCode:"), b->tag);
    });
    c.on("runModal", [](Alert* self, SEL) -> i64 {
        keep(self);
        build_alert(self);
        const i64 code = run_modal(self->window);
        order_out(self->window);
        later(self);
        return code;
    });
    c.on("beginSheetModalForWindow:completionHandler:", [](Alert* self, SEL, Window* w, void* done) {
        build_alert(self);
        static constinit u8 key = 0;
        tie(self->window, &key, self, 0x301);
        send<void>(w, SEL_("beginSheet:completionHandler:"), self->window, done);
    });
}

/// Choosing files: one list of the folder one is in, and a line for the name.
inline bool fits_type(const FilePanel* p, const Str* name) {
    if (!p->types || !p->types->count || p->saves) return true;
    Str* last = static_cast<Str*>(send(const_cast<Str*>(name), SEL_("pathExtension")));
    for (u64 i = 0; i < p->types->count; ++i) {
        const id t = p->types->at[i];
        if (is_text(t) && compare(static_cast<Str*>(t), last, ANY_CASE) == 0) return true;
    }
    return false;
}
inline void read_folder(FilePanel* p) {
    clear(p->names);
    p->is_folder.drop();
    const id files = send(NSFileManager, SEL_("defaultManager"));
    Array* all = static_cast<Array*>(send(files, SEL_("contentsOfDirectoryAtPath:error:"), p->folder, static_cast<id*>(nullptr)));
    if (all) all = static_cast<Array*>(send(all, SEL_("sortedArrayUsingSelector:"), SEL_("localizedCaseInsensitiveCompare:")));
    for (i32 round = 0; round < 2; ++round)
        for (u64 i = 0; all && i < all->count; ++i) {
            Str* n = static_cast<Str*>(all->at[i]);
            if (!n->count || unit(n, 0) == '.') continue;
            signed char folder = 0;
            (void)send<bool>(files, SEL_("fileExistsAtPath:isDirectory:"), with_part(p->folder, n), &folder);
            if ((folder != 0) != (round == 0) || (!folder && (p->files_not || !fits_type(p, n)))) continue;
            put(p->names, n);
            p->is_folder.push(folder != 0);
        }
    if (p->where) send<void>(p->where, SEL_("setStringValue:"), p->folder);
    if (p->table) {
        p->table->chosen->parts.drop();
        rows_changed(p->table);
        if (p->table->above) send<void>(p->table->above, SEL_("scrollToPoint:"), Point{ 0, 0 });
    }
}
inline void good_state(FilePanel* p) {
    if (!p->good) return;
    const bool any = p->table->chosen->parts.count != 0;
    const bool on = p->saves ? field_text(p->field)->count != 0 : any || p->folders;
    send<void>(p->good, SEL_("setEnabled:"), on);
}
inline void build_files(FilePanel* p) {
    if (p->laid) return;
    p->laid = true;
    View* v = p->content;
    const f64 w = v->frame.w, h = v->frame.h, more = p->saves ? 34 : 0;
    const auto add = [&](View* u, u32 stretch_) {
        u->stretch = stretch_;
        add_view(v, u, ~0ull);
    };
    Button* up = static_cast<Button*>(fresh(NSButton, { 14, h - 40, 60, 32 }));
    assign(up->title, own("Up"));
    up->bezel = 1;
    up->target = p;
    up->action = SEL_("goUp:");
    add(up, 8);
    p->where = static_cast<TextField*>(send(NSTextField, SEL_("labelWithString:"), p->folder));
    p->where->breaks = 5;
    send<void>(p->where, SEL_("setFrame:"), Rect{ 80, h - 33, w - 100, 18 });
    add(p->where, 2 | 8);
    if (p->saves) {
        TextField* says = static_cast<TextField*>(send(NSTextField, SEL_("labelWithString:"), own("Save as:")));
        send<void>(says, SEL_("setFrame:"), Rect{ 20, h - 65, 60, 18 });
        add(says, 8);
        p->field = static_cast<TextField*>(fresh(NSTextField, { 82, h - 70, w - 102, 24 }));
        send<void>(p->field, SEL_("setStringValue:"), p->wish ? p->wish : own("Untitled"));
        p->field->delegate = p;
        add(p->field, 2 | 8);
        p->first_wish = p->field;
    }
    Scroll* s = static_cast<Scroll*>(fresh(NSScrollView, { 20, 56, w - 40, h - 104 - more }));
    s->edge = 1;
    p->table = static_cast<Table*>(fresh(NSTableView, { 0, 0, w - 40, 100 }));
    p->table->headless = true;
    p->table->many = p->several;
    p->table->high = 22;
    p->table->target = p;
    p->table->twice = SEL_("openRow:");
    Column* k = static_cast<Column*>(autorelease(send(send(NSTableColumn, SEL_("alloc")), SEL_("initWithIdentifier:"), own("name"))));
    k->wide = w - 60;
    send<void>(p->table, SEL_("addTableColumn:"), k);
    p->table->source = p;
    p->table->delegate = p;
    add(s, 2 | 16);
    send<void>(s, SEL_("setHasVerticalScroller:"), true);
    s->hides = true;
    send<void>(s, SEL_("setDocumentView:"), p->table);
    p->good = made_button(&NSButton.plain, p->prompt ? p->prompt : own(p->saves ? "Save" : "Open"), p, SEL_("ok:"), 7);
    p->bad = made_button(&NSButton.plain, own("Cancel"), p, SEL_("cancel:"), 7);
    send<void>(p->good, SEL_("setFrame:"), Rect{ w - 110, 12, 96, 32 });
    send<void>(p->bad, SEL_("setFrame:"), Rect{ w - 204, 12, 96, 32 });
    add(p->good, 1);
    add(p->bad, 1);
    send<void>(p->good, SEL_("setKeyEquivalent:"), text("\r"));
    send<void>(p->bad, SEL_("setKeyEquivalent:"), text("\x1B"));
    if (!p->saves) p->first_wish = p->table;
}
inline void finish_files(FilePanel* p, i64 code) {
    if (p->parent) send<void>(p->parent, SEL_("endSheet:returnCode:"), p, code);
    else if (g_app->modal.count && g_app->modal.last().window == p) send<void>(g_app, SEL_("stopModalWithCode:"), code);
    else order_out(p);
}
inline void ready_files(FilePanel* p) {
    /// On Aphelion the root is the constellation the program works in, and that is where people look for their things.
    if (!p->folder || !p->folder->count) assign(p->folder, text(desk::g_door.devices ? "/" : home_folder()));
    build_files(p);
    if (p->field && p->wish) send<void>(p->field, SEL_("setStringValue:"), p->wish);
    read_folder(p);
    clear(p->chosen);
    good_state(p);
}
MACH_FILL(NSSavePanel) {
    c.gone([](FilePanel* p) {
        release(p->folder);
        release(p->wish);
        release(p->prompt);
        release(p->message);
        release(p->types);
        release(p->names);
        release(p->chosen);
        p->is_folder.drop();
    });
    static constexpr auto made = [](Kind& k, bool saves) -> id {
        FilePanel* p = static_cast<FilePanel*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithContentRect:styleMask:backing:defer:"), Rect{ 0, 0, 520, 380 }, u64{ 11 }, u64{ 2 }, false)));
        p->saves = saves;
        p->least = { 400, 260 };
        p->names = new_list();
        p->chosen = new_list();
        send<void>(p, SEL_("setTitle:"), text(saves ? "Save" : "Open"));
        return p;
    };
    c.at("savePanel", [](Class, SEL) -> id { return made(NSSavePanel, true); });
    c.at("openPanel", [](Class, SEL) -> id { return made(NSOpenPanel, false); });
    c.on("numberOfRowsInTableView:", [](FilePanel* self, SEL, id) -> i64 { return static_cast<i64>(self->names->count); });
    c.on("tableView:objectValueForTableColumn:row:", [](FilePanel* self, SEL, id, id, i64 row) -> id { return text_of("%s%s", bytes_of(static_cast<Str*>(self->names->at[row])), self->is_folder[static_cast<u64>(row)] ? "/" : ""); });
    c.on("tableViewSelectionDidChange:", [](FilePanel* self, SEL, id) {
        const i64 row = last_chosen(self->table);
        if (self->saves && row >= 0 && !self->is_folder[static_cast<u64>(row)]) send<void>(self->field, SEL_("setStringValue:"), self->names->at[row]);
        good_state(self);
    });
    c.on("controlTextDidChange:", [](FilePanel* self, SEL, id) { good_state(self); });
    c.on("goUp:", [](FilePanel* self, SEL, id) {
        assign(self->folder, without_last(self->folder));
        read_folder(self);
        good_state(self);
    });
    c.on("openRow:", [](FilePanel* self, SEL, id) {
        const i64 row = self->table->clicked_row;
        if (row < 0) return;
        if (!self->is_folder[static_cast<u64>(row)]) return send<void>(self, SEL_("ok:"), static_cast<id>(nullptr));
        assign(self->folder, with_part(self->folder, static_cast<Str*>(self->names->at[row])));
        read_folder(self);
        good_state(self);
    });
    c.on("ok:", [](FilePanel* self, SEL, id) {
        clear(self->chosen);
        if (self->saves) {
            Str* name = later(cut(field_text(self->field), 0, field_text(self->field)->count));
            if (!name->count) return;
            if (self->types && self->types->count && is_text(self->types->at[0]) && !static_cast<Str*>(send(name, SEL_("pathExtension")))->count) name = text_of("%s.%s", bytes_of(name), bytes_of(static_cast<Str*>(self->types->at[0])));
            Str* path = with_part(self->folder, name);
            if (send<bool>(send(NSFileManager, SEL_("defaultManager")), SEL_("fileExistsAtPath:"), path)) {
                Alert* a = static_cast<Alert*>(autorelease(send(send(NSAlert, SEL_("alloc")), SEL_("init"))));
                assign(a->says, text_of("\"%s\" already exists. Do you want to replace it?", bytes_of(name)));
                assign(a->more, text("Replacing it will overwrite what it holds now."));
                (void)alert_button(a, own("Replace"));
                (void)alert_button(a, own("Cancel"));
                if (send<i64>(a, SEL_("runModal")) != 1000) return;
            }
            put(self->chosen, path);
        } else {
            for (const Range& r : self->table->chosen->parts)
                for (u64 i = r.at; i < r.at + r.count; ++i) put(self->chosen, with_part(self->folder, static_cast<Str*>(self->names->at[i])));
            if (self->chosen->count == 1 && self->is_folder[static_cast<u64>(first_chosen(self->table))] && !self->folders) {
                assign(self->folder, self->chosen->at[0]);
                clear(self->chosen);
                read_folder(self);
                good_state(self);
                return;
            }
            if (!self->chosen->count && self->folders) put(self->chosen, self->folder);
            if (!self->chosen->count) return;
        }
        finish_files(self, 1);
    });
    c.on("cancel:", [](FilePanel* self, SEL, id) { finish_files(self, 0); });
    c.on("performClose:", [](FilePanel* self, SEL, id) { finish_files(self, 0); });
    c.on("runModal", [](FilePanel* self, SEL) -> i64 {
        keep(self);
        ready_files(self);
        const i64 code = run_modal(self);
        order_out(self);
        later(self);
        return code == 1 ? 1 : 0;
    });
    c.on("beginWithCompletionHandler:", [](FilePanel* self, SEL, void* done) {
        const i64 code = send<i64>(self, SEL_("runModal"));
        call_block<void>(done, code);
    });
    c.on("beginSheetModalForWindow:completionHandler:", [](FilePanel* self, SEL, Window* w, void* done) {
        ready_files(self);
        send<void>(w, SEL_("beginSheet:completionHandler:"), self, done);
    });
    c.on("URL", [](FilePanel* self, SEL) -> id { return self->chosen->count ? file_url(static_cast<Str*>(self->chosen->at[0])) : nullptr; });
    c.on("URLs", [](FilePanel* self, SEL) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < self->chosen->count; ++i) put(a, file_url(static_cast<Str*>(self->chosen->at[i])));
        return a;
    });
    c.on("filename", [](FilePanel* self, SEL) -> id { return self->chosen->count ? self->chosen->at[0] : nullptr; });
    c.on("filenames", [](FilePanel* self, SEL) -> id { return self->chosen; });
    c.on("directoryURL", [](FilePanel* self, SEL) -> id { return self->folder ? file_url(self->folder, true) : nullptr; });
    c.on("setDirectoryURL:", [](FilePanel* self, SEL, id u) { assign(self->folder, path_of(u)); });
    c.on("setDirectory:", [](FilePanel* self, SEL, id p) { assign(self->folder, p); });
    c.on("nameFieldStringValue", [](FilePanel* self, SEL) -> id { return self->field ? field_text(self->field) : self->wish ? self->wish : text(""); });
    c.on("setNameFieldStringValue:", [](FilePanel* self, SEL, id v) { assign(self->wish, v); });
    c.on("setAllowedFileTypes:", [](FilePanel* self, SEL, id v) { assign(self->types, v); });
    c.on("allowedFileTypes", [](FilePanel* self, SEL) -> id { return self->types; });
    c.on("setPrompt:", [](FilePanel* self, SEL, id v) { assign(self->prompt, v); });
    c.on("setMessage:", [](FilePanel* self, SEL, id v) { assign(self->message, v); });
    for (const char* n : { "setCanCreateDirectories:", "setExtensionHidden:", "setCanSelectHiddenExtension:", "setAllowsOtherFileTypes:", "setTreatsFilePackagesAsDirectories:", "setShowsHiddenFiles:", "setShowsTagField:", "setAllowedContentTypes:", "setAccessoryView:", "setNameFieldLabel:", "setResolvesAliases:", "setAccessoryViewDisclosed:" }) c.on(n, [](FilePanel*, SEL, u64) {});
}
MACH_FILL(NSOpenPanel) {
    c.on("canChooseFiles", [](FilePanel* self, SEL) { return !self->files_not; });
    c.on("setCanChooseFiles:", [](FilePanel* self, SEL, bool v) { self->files_not = !v; });
    c.on("canChooseDirectories", [](FilePanel* self, SEL) { return self->folders; });
    c.on("setCanChooseDirectories:", [](FilePanel* self, SEL, bool v) { self->folders = v; });
    c.on("allowsMultipleSelection", [](FilePanel* self, SEL) { return self->several; });
    c.on("setAllowsMultipleSelection:", [](FilePanel* self, SEL, bool v) {
        self->several = v;
        if (self->table) self->table->many = v;
    });
}

inline Str* kind_of_text(id type) { return is_text(type) && (same(static_cast<Str*>(type), "public.utf8-plain-text") || same(static_cast<Str*>(type), "NSStringPboardType")) ? static_cast<Str*>(type) : nullptr; }
MACH_FILL(NSPasteboard) {
    c.gone([](Board* b) {
        release(b->name);
        release(b->had);
    });
    static constexpr auto named = [](Str* name) -> id {
        static constinit Dict* all = nullptr;
        if (!all) all = new_dict();
        if (const id had = value_of(all, name)) return had;
        Board* b = later(make<Board>(NSPasteboard));
        b->name = keep(name);
        b->had = new_dict();
        put(all, name, b);
        return b;
    };
    c.at("generalPasteboard", [](Class, SEL) -> id { return named(text("general")); });
    c.at("pasteboardWithName:", [](Class, SEL, Str* name) -> id { return named(name); });
    c.at("pasteboardWithUniqueName", [](Class, SEL) -> id { return named(static_cast<Str*>(send(send(NSProcessInfo, SEL_("processInfo")), SEL_("globallyUniqueString")))); });
    static constexpr auto shared = [](const Board* b) { return same(b->name, "general"); };
    c.on("name", [](Board* self, SEL) -> id { return self->name; });
    c.on("changeCount", [](Board* self, SEL) -> i64 {
        if (shared(self)) (void)clip_get();
        return shared(self) ? g_kept_changes + self->changes : self->changes;
    });
    c.on("clearContents", [](Board* self, SEL) -> i64 {
        clear(self->had);
        return ++self->changes;
    });
    c.on("declareTypes:owner:", [](Board* self, SEL, id, id) -> i64 {
        clear(self->had);
        return ++self->changes;
    });
    c.on("addTypes:owner:", [](Board* self, SEL, id, id) -> i64 { return self->changes; });
    c.on("setString:forType:", [](Board* self, SEL, Str* s, Str* type) {
        put(self->had, type, s);
        if (shared(self) && kind_of_text(type)) clip_put(s);
        return true;
    });
    c.on("setData:forType:", [](Board* self, SEL, Data* d, Str* type) {
        put(self->had, type, d);
        if (shared(self) && kind_of_text(type)) clip_put(later(decoded(d->at, d->count, UTF8)));
        return true;
    });
    c.on("setPropertyList:forType:", [](Board* self, SEL, id v, Str* type) {
        put(self->had, type, v);
        return true;
    });
    static constexpr auto words = [](Board* b, id type) -> Str* {
        if (shared(b) && kind_of_text(type)) return clip_get();
        const id v = value_of(b->had, type);
        return is_text(v) ? static_cast<Str*>(v) : is_a(v, NSData) ? later(decoded(static_cast<Data*>(v)->at, static_cast<Data*>(v)->count, UTF8)) : nullptr;
    };
    c.on("stringForType:", [](Board* self, SEL, id type) -> id { return words(self, type); });
    c.on("dataForType:", [](Board* self, SEL, id type) -> id {
        const id v = value_of(self->had, type);
        if (is_a(v, NSData)) return v;
        Str* s = words(self, type);
        return s ? later(encoded(s, UTF8, 0, s->count, true)) : nullptr;
    });
    c.on("propertyListForType:", [](Board* self, SEL, id type) -> id { return value_of(self->had, type); });
    static constexpr auto types = [](Board* b) -> Array* {
        Array* a = later(new_list());
        each(b->had, [&](id k, id) { put(a, k); });
        if (shared(b) && clip_get() && place_of(a, text("public.utf8-plain-text")) == NOT_FOUND) put(a, text("public.utf8-plain-text"));
        return a;
    };
    c.on("types", [](Board* self, SEL) -> id { return types(self); });
    c.on("availableTypeFromArray:", [](Board* self, SEL, Array* want) -> id {
        const Array* have = types(self);
        for (u64 i = 0; i < want->count; ++i)
            if (place_of(have, want->at[i]) != NOT_FOUND || (kind_of_text(want->at[i]) && place_of(have, text("public.utf8-plain-text")) != NOT_FOUND)) return want->at[i];
        return nullptr;
    });
    c.on("writeObjects:", [](Board* self, SEL, Array* all) {
        for (u64 i = 0; i < all->count; ++i) {
            const id o = all->at[i];
            Str* s = is_text(o) ? static_cast<Str*>(o) : is_a(o, NSAttributedString) ? static_cast<Styled*>(o)->text : is_a(o, NSURL) ? static_cast<Str*>(send(o, SEL_("absoluteString"))) : nullptr;
            if (!s) return false;
            (void)send<bool>(self, SEL_("setString:forType:"), s, text("public.utf8-plain-text"));
            break;
        }
        return true;
    });
    c.on("readObjectsForClasses:options:", [](Board* self, SEL, Array* kinds, id) -> id {
        Array* a = later(new_list());
        Str* s = words(self, text("public.utf8-plain-text"));
        for (u64 i = 0; s && i < kinds->count && !a->count; ++i)
            if (kinds->at[i] == reinterpret_cast<id>(&NSString.plain)) put(a, s);
        return a;
    });
    c.on("canReadObjectForClasses:options:", [](Board* self, SEL, Array* kinds, id) {
        for (u64 i = 0; i < kinds->count; ++i)
            if (kinds->at[i] == reinterpret_cast<id>(&NSString.plain) && words(self, text("public.utf8-plain-text"))) return true;
        return false;
    });
}

MACH_FILL(NSWorkspace) {
    c.at("sharedWorkspace", [](Class, SEL) -> id {
        static constinit id one = nullptr;
        if (!one) one = make_object(&NSWorkspace.plain);
        return one;
    });
    c.on("notificationCenter", [](id, SEL) -> id { return center(); });
    for (const char* n : { "openURL:", "openFile:", "launchApplication:" }) c.on(n, [](id, SEL, id) { return false; });
    c.on("selectFile:inFileViewerRootedAtPath:", [](id, SEL, id, id) { return false; });
    c.on("activateFileViewerSelectingURLs:", [](id, SEL, id) {});
    for (const char* n : { "iconForFile:", "iconForFileType:", "URLForApplicationWithBundleIdentifier:" }) c.on(n, [](id, SEL, id) -> id { return nullptr; });
    c.on("runningApplications", [](id, SEL) -> id { return later(new_array(nullptr, 0)); });
    for (const char* n : { "accessibilityDisplayShouldReduceMotion", "accessibilityDisplayShouldIncreaseContrast", "accessibilityDisplayShouldReduceTransparency" }) c.on(n, [](id, SEL) { return false; });
}
MACH_FILL(NSAppearance) {
    c.gone([](Place* p) { release(p->name); });
    c.at("appearanceNamed:", [](Class, SEL, Str* n) -> id { return place(NSAppearance, bytes_of(n)); });
    c.at("currentAppearance", [](Class, SEL) -> id { return place(NSAppearance, "NSAppearanceNameAqua"); });
    c.at("currentDrawingAppearance", [](Class, SEL) -> id { return place(NSAppearance, "NSAppearanceNameAqua"); });
    c.on("name", [](Place* self, SEL) -> id { return self->name; });
    c.on("bestMatchFromAppearancesWithNames:", [](Place*, SEL, Array* a) -> id { return place_of(a, text("NSAppearanceNameAqua")) != NOT_FOUND ? static_cast<id>(text("NSAppearanceNameAqua")) : a->count ? a->at[0] : nullptr; });
}
MACH_FILL(NSAnimationContext) {
    static constexpr auto now = []() -> id {
        static constinit id one = nullptr;
        if (!one) one = make_object(&NSAnimationContext.plain);
        return one;
    };
    c.at("currentContext", [](Class, SEL) -> id { return now(); });
    for (const char* n : { "beginGrouping", "endGrouping" }) c.at(n, [](Class, SEL) {});
    c.at("runAnimationGroup:completionHandler:", [](Class, SEL, void* block, void* done) {
        call_block<void>(block, now());
        if (done) call_block<void>(done);
    });
    c.at("runAnimationGroup:", [](Class, SEL, void* block) { call_block<void>(block, now()); });
    c.on("setDuration:", [](id, SEL, f64) {});
    for (const char* n : { "setAllowsImplicitAnimation:", "setTimingFunction:", "setCompletionHandler:" }) c.on(n, [](id, SEL, u64) {});
}
MACH_FILL(NSSound) {
    for (const char* n : { "soundNamed:" }) c.at(n, [](Class, SEL, id) -> id { return nullptr; });
    c.on("play", [](id, SEL) { return false; });
}
MACH_FILL(NSSearchField) {
    c.on("setSendsWholeSearchString:", [](TextField* self, SEL, bool v) { self->once = v; });
    c.on("setSendsSearchStringImmediately:", [](TextField*, SEL, bool) {});
}

/// A few words next to the pointer after it rested for a while.
inline constinit desk::Pane* g_tip = nullptr;
inline constinit View* g_tip_view = nullptr;
inline void drop_tip() {
    if (!g_tip) return;
    desk::close_pane(*g_tip);
    free(g_tip);
    g_tip = nullptr;
}
inline void show_tip(Window* w, Event* e) {
    View* v = e->at.x < 0 && e->at.y < 0 ? nullptr : static_cast<View*>(hit(w->root, e->at));
    while (v && !(v->tip && v->tip->count)) v = v->above;
    if (v == g_tip_view) return;
    drop_tip();
    g_tip_view = v;
    if (!v) return;
    const f64 s = scale_of(w), wide = ceil(label_width(v->tip, system_font(11))) + 14, high = 20;
    desk::Pane* p = static_cast<desk::Pane*>(calloc(1, sizeof(desk::Pane)));
    p->leaf = true;
    p->to = &w->pane;
    p->from = draw::area_of(to_pixels(w).on(to_base(v).on(v->bounds)));
    p->want_w = static_cast<i32>(wide * s);
    p->want_h = static_cast<i32>(high * s);
    if (!desk::open_pane(*p)) return free(p);
    Context* g = later(new_context({ p->sheet, p->w, p->h, p->w }, { s, 0, 0, s, 0, 0 }, true, false));
    const Drawing d(g);
    const Rect all{ 0, 0, p->w / s, p->h / s };
    fill_box(g, all, draw::colour(look::PAPER));
    ring_round(g, all, 0, 1, draw::colour(look::LINE));
    draw_label(v->tip, { 7, 0, all.w - 12, all.h }, system_font(11), draw::colour(look::INK));
    desk::hand_over(*p, { 0, 0, p->w, p->h });
    g_tip = p;
}

/// A looks-only setting that is not here is told about once and passed over, so that a program goes on without it.
inline bool forgives(id o, SEL name) {
    if (strncmp(name, "set", 3) != 0 || name[3] < 'A' || name[3] > 'Z') return false;
    const char* end = strchr(name, ':');
    if (!end || end[1]) return false;
    bool ours = false;
    for (Kind* k : { &NSResponder, &NSMenu, &NSMenuItem, &NSTableColumn, &NSTabViewItem, &NSAlert, &NSImage, &NSGraphicsContext, &CALayer }) ours = ours || is_a(o, *k);
    if (!ours) return false;
    static constinit List<SEL> told{};
    for (const SEL s : told)
        if (s == name) return true;
    told.push(name);
    write_log(text_of("-[%s %s] is not here and was passed over", info_of(o->isa)->name, name));
    return true;
}

namespace plain {

inline constexpr f64 g_version = 2299, g_no_size = -1;
inline constexpr f64 g_weights[] = { -0.8, -0.6, -0.4, 0, 0.23, 0.3, 0.4, 0.56, 0.62 };

}

}
