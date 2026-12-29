#pragma once
#include "akcontrols.hpp"

namespace mach::oc {

struct Column : Object {
    id name;
    Str* title;
    f64 wide, least, most_;
    bool fixed, hidden;
    View* table;
    id rule;
};
struct Table;
struct Prop {
    i64 row;
    u64 column;
    View* view;
};
struct Header : View {
    Table* table;
    i64 held;
    f64 from, was;
};
struct Table : Control {
    Array* columns;
    id source, delegate;
    SEL twice;
    f64 high;
    Size gap;
    Indexes* chosen;
    i64 anchor, clicked_row, clicked_column, rows;
    bool many, empty_not, striped, keeps, by_views, asked, headless;
    i64 grid, look;
    Header* head;
    Color* back;
    List<Prop> views;
};

MACH_KIND(NSTableColumn, NSObject, Column)
MACH_KIND(NSTableHeaderView, NSView, Header)
MACH_KIND(NSTableView, NSControl, Table)
MACH_KIND(NSTableCellView, NSView, View)
MACH_KIND(NSTableRowView, NSView, View)

inline Column* column_at(const Table* t, u64 i) { return i < t->columns->count ? static_cast<Column*>(t->columns->at[i]) : nullptr; }
inline f64 row_step(const Table* t) { return t->high + t->gap.h; }
inline f64 columns_wide(const Table* t) {
    f64 w = 0;
    for (u64 i = 0; i < t->columns->count; ++i)
        if (!column_at(t, i)->hidden) w += column_at(t, i)->wide + t->gap.w;
    return w;
}
inline f64 column_left(const Table* t, u64 want) {
    f64 x = 0;
    for (u64 i = 0; i < want; ++i)
        if (!column_at(t, i)->hidden) x += column_at(t, i)->wide + t->gap.w;
    return x;
}
inline i64 rows_of(Table* t) {
    if (!t->asked) {
        t->asked = true;
        const SEL name = SEL_("numberOfRowsInTableView:");
        t->rows = answers(t->source, name) ? send<i64>(t->source, name, t) : 0;
        if (t->rows < 0) t->rows = 0;
    }
    return t->rows;
}
inline void drop_views(Table* t) {
    for (const Prop& p : t->views) {
        if (p.view) send<void>(p.view, SEL_("removeFromSuperview"));
        release(p.view);
    }
    t->views.drop();
}
inline void fit_table(Table* t) {
    const View* clip = is_a(t->above, NSClipView) ? t->above : nullptr;
    const f64 h = row_step(t) * static_cast<f64>(rows_of(t));
    const Size s{ most(columns_wide(t), clip ? clip->bounds.w : 0.0), most(h, clip ? clip->bounds.h : 0.0) };
    if (!clip && !t->frame.w) return;
    if (clip ? s.w != t->frame.w || s.h != t->frame.h : h > t->frame.h) send<void>(t, SEL_("setFrameSize:"), clip ? s : Size{ t->frame.w, h });
}
/// The last column takes what the others leave.
inline void stretch_last(Table* t) {
    const View* clip = is_a(t->above, NSClipView) ? t->above : nullptr;
    if (!clip) return;
    for (u64 i = t->columns->count; i-- > 0;) {
        Column* c = column_at(t, i);
        if (c->hidden || c->fixed) continue;
        const f64 over = clip->bounds.w - columns_wide(t);
        c->wide = most(least(c->wide + over, c->most_), c->least);
        break;
    }
    fit_table(t);
    spoil(t);
    if (t->head) spoil(t->head);
}
inline void rows_changed(Table* t) {
    t->asked = false;
    drop_views(t);
    fit_table(t);
    const i64 n = rows_of(t);
    while (t->chosen->parts.count) {
        const Range& last = t->chosen->parts.last();
        if (static_cast<i64>(last.at + last.count) <= n) break;
        cut_range(t->chosen, { static_cast<u64>(n), last.at + last.count - static_cast<u64>(n) });
    }
    spoil(t);
}
inline i64 first_chosen(const Table* t) { return t->chosen->parts.count ? static_cast<i64>(t->chosen->parts[0].at) : -1; }
inline i64 last_chosen(const Table* t) {
    const auto& r = t->chosen->parts;
    return r.count ? static_cast<i64>(r[r.count - 1].at + r[r.count - 1].count) - 1 : -1;
}
inline void chosen_changed(Table* t) {
    spoil(t);
    drop_views(t);
    Note* n = later(new_note(text("NSTableViewSelectionDidChangeNotification"), t, nullptr));
    if (answers(t->delegate, SEL_("tableViewSelectionDidChange:"))) send<void>(t->delegate, SEL_("tableViewSelectionDidChange:"), n);
    post_note(center(), n);
}
inline bool may_choose(Table* t, i64 row) { return !answers(t->delegate, SEL_("tableView:shouldSelectRow:")) || send<bool>(t->delegate, SEL_("tableView:shouldSelectRow:"), t, row); }
inline void choose_rows(Table* t, Range r, bool more) {
    Indexes* was = later(static_cast<Indexes*>(send(t->chosen, SEL_("mutableCopy"))));
    if (!more) t->chosen->parts.drop();
    for (u64 i = r.at; i < r.at + r.count && i < static_cast<u64>(rows_of(t)); ++i)
        if (r.count == 1 ? may_choose(t, static_cast<i64>(i)) : true) add_range(t->chosen, { i, 1 });
    if (!send<bool>(was, SEL_("isEqual:"), t->chosen)) chosen_changed(t);
}
inline void show_row(Table* t, i64 row) { (void)send<bool>(t, SEL_("scrollRectToVisible:"), Rect{ t->window ? send<Rect>(t, SEL_("visibleRect")).x : 0, row_step(t) * static_cast<f64>(row), 1, row_step(t) }); }
inline id value_at(Table* t, u64 column, i64 row) {
    const SEL name = SEL_("tableView:objectValueForTableColumn:row:");
    return answers(t->source, name) ? send(t->source, name, t, column_at(t, column), row) : nullptr;
}
inline Rect cell_box(const Table* t, u64 column, i64 row) { return { column_left(t, column) + t->gap.w / 2, row_step(t) * static_cast<f64>(row) + t->gap.h / 2, column_at(t, column)->wide, t->high }; }
/// Views for the rows one can see; those that went out of sight are let go.
inline void place_views(Table* t, const Rect& seen) {
    const SEL name = SEL_("tableView:viewForTableColumn:row:");
    if (!t->by_views) return;
    const i64 first = static_cast<i64>(floor(seen.y / row_step(t))), last = least(static_cast<i64>(floor((seen.y + seen.h) / row_step(t))), rows_of(t) - 1);
    for (u64 i = 0; i < t->views.count;) {
        const Prop p = t->views[i];
        if (p.row >= first && p.row <= last) {
            ++i;
            continue;
        }
        t->views.remove(i);
        if (p.view) send<void>(p.view, SEL_("removeFromSuperview"));
        release(p.view);
    }
    for (i64 row = most<i64>(first, 0); row <= last; ++row)
        for (u64 k = 0; k < t->columns->count; ++k) {
            if (column_at(t, k)->hidden) continue;
            bool there = false;
            for (const Prop& p : t->views) there = there || (p.row == row && p.column == k);
            if (there) continue;
            View* v = static_cast<View*>(send(t->delegate, name, t, column_at(t, k), row));
            t->views.push({ row, k, keep(v) });
            if (!v) continue;
            const id value = value_at(t, k, row);
            if (value && answers(v, SEL_("setObjectValue:"))) send<void>(v, SEL_("setObjectValue:"), value);
            Rect box = cell_box(t, k, row);
            if (is_a(v, NSTextField) && !static_cast<TextField*>(v)->bezel) {
                const f64 h = least(field_size(static_cast<TextField*>(v), 1e9).h, box.h);
                box = { box.x, box.y + floor((box.h - h) / 2), box.w, h };
            }
            send<void>(v, SEL_("setFrame:"), box);
            add_view(t, v, ~0ull);
        }
}

MACH_FILL(NSTableColumn) {
    c.gone([](Column* o) {
        release(o->name);
        release(o->title);
        release(o->rule);
    });
    c.on("initWithIdentifier:", [](Column* self, SEL, id v) -> id {
        self->name = retain(v);
        self->title = keep(text(""));
        self->wide = 100;
        self->least = 10;
        self->most_ = 1e7;
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithIdentifier:"), text("")); });
    c.on("identifier", [](Column* self, SEL) -> id { return self->name; });
    c.on("setIdentifier:", [](Column* self, SEL, id v) { assign(self->name, v); });
    c.on("title", [](Column* self, SEL) -> id { return self->title; });
    c.on("setTitle:", [](Column* self, SEL, id v) { assign(self->title, v); });
    c.on("headerCell", [](id self, SEL) -> id { return self; });
    c.on("dataCell", [](id self, SEL) -> id { return self; });
    c.on("setStringValue:", [](Column* self, SEL, id v) { assign(self->title, v); });
    c.on("stringValue", [](Column* self, SEL) -> id { return self->title; });
    c.on("width", [](Column* self, SEL) -> f64 { return self->wide; });
    c.on("setWidth:", [](Column* self, SEL, f64 v) {
        self->wide = clamp(v, self->least, self->most_);
        if (self->table) spoil(self->table);
    });
    c.on("minWidth", [](Column* self, SEL) -> f64 { return self->least; });
    c.on("setMinWidth:", [](Column* self, SEL, f64 v) {
        self->least = v;
        self->wide = most(self->wide, v);
    });
    c.on("maxWidth", [](Column* self, SEL) -> f64 { return self->most_; });
    c.on("setMaxWidth:", [](Column* self, SEL, f64 v) {
        self->most_ = v;
        self->wide = least(self->wide, v);
    });
    c.on("isHidden", [](Column* self, SEL) { return self->hidden; });
    c.on("setHidden:", [](Column* self, SEL, bool v) { self->hidden = v; });
    c.on("tableView", [](Column* self, SEL) -> id { return self->table; });
    c.on("sortDescriptorPrototype", [](Column* self, SEL) -> id { return self->rule; });
    c.on("setSortDescriptorPrototype:", [](Column* self, SEL, id v) { assign(self->rule, v); });
    for (const char* n : { "setEditable:", "setResizingMask:", "setAlignment:", "setDataCell:", "setFont:" }) c.on(n, [](Column*, SEL, u64) {});
}

MACH_FILL(NSTableHeaderView) {
    c.on("isFlipped", [](Header*, SEL) { return true; });
    c.on("tableView", [](Header* self, SEL) -> id { return self->table; });
    c.on("drawRect:", [](Header* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect& b = self->bounds;
        fill_box(g, b, draw::colour(look::FACE));
        fill_box(g, { b.x, b.h - 1, b.w, 1 }, draw::colour(look::LINE));
        const Table* t = self->table;
        for (u64 i = 0; t && i < t->columns->count; ++i) {
            const Column* k = column_at(t, i);
            if (k->hidden) continue;
            const f64 x = column_left(t, i);
            draw_label(k->title, { x + 5, 0, k->wide - 6, b.h - 1 }, system_font(11), draw::colour(look::QUIET));
            fill_box(g, { x + k->wide + t->gap.w - 1, 5, 1, b.h - 11 }, draw::colour(look::LINE));
        }
    });
    static constexpr auto edge = [](Header* h, f64 x) -> i64 {
        for (u64 i = 0; h->table && i < h->table->columns->count; ++i) {
            const Column* k = column_at(h->table, i);
            if (!k->hidden && fabs(x - column_left(h->table, i) - k->wide - h->table->gap.w) <= 4) return static_cast<i64>(i);
        }
        return -1;
    };
    c.on("mouseDown:", [](Header* self, SEL, Event* e) {
        const Point p = point_in(self, e);
        self->held = edge(self, p.x);
        self->from = p.x;
        if (self->held >= 0) {
            self->was = column_at(self->table, static_cast<u64>(self->held))->wide;
            return;
        }
        Table* t = self->table;
        for (u64 i = 0; i < t->columns->count; ++i) {
            const f64 x = column_left(t, i);
            Column* k = column_at(t, i);
            if (k->hidden || p.x < x || p.x >= x + k->wide + t->gap.w) continue;
            if (answers(t->delegate, SEL_("tableView:didClickTableColumn:"))) send<void>(t->delegate, SEL_("tableView:didClickTableColumn:"), t, k);
        }
    });
    c.on("mouseDragged:", [](Header* self, SEL, Event* e) {
        if (self->held < 0) return;
        Column* k = column_at(self->table, static_cast<u64>(self->held));
        k->wide = clamp(self->was + point_in(self, e).x - self->from, most(k->least, 16.0), k->most_);
        drop_views(self->table);
        fit_table(self->table);
        spoil(self->table);
        spoil(self);
    });
    c.on("mouseUp:", [](Header* self, SEL, Event*) { self->held = -1; });
}

MACH_FILL(NSTableView) {
    c.gone([](Table* t) {
        for (u64 i = 0; i < t->columns->count; ++i) column_at(t, i)->table = nullptr;
        release(t->columns);
        release(t->chosen);
        if (t->head) t->head->table = nullptr;
        release(t->head);
        release(t->back);
        for (const Prop& p : t->views) release(p.view);
        t->views.drop();
    });
    c.on("initWithFrame:", [](Table* self, SEL, Rect r) -> id {
        self = static_cast<Table*>(send_above(NSTableView, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->columns = new_list();
        self->chosen = make<Indexes>(NSMutableIndexSet);
        self->high = 20;
        self->gap = { 3, 2 };
        self->anchor = self->clicked_row = self->clicked_column = -1;
        self->head = static_cast<Header*>(send(send(NSTableHeaderView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, r.w, 24 }));
        self->head->table = self;
        self->head->held = -1;
        return self;
    });
    c.on("isFlipped", [](Table*, SEL) { return true; });
    c.on("acceptsFirstResponder", [](Table* self, SEL) { return !self->off; });
    c.on("addTableColumn:", [](Table* self, SEL, Column* k) {
        put(self->columns, k);
        k->table = self;
        rows_changed(self);
    });
    c.on("removeTableColumn:", [](Table* self, SEL, Column* k) {
        const u64 at = place_of(self->columns, k, true);
        if (at == NOT_FOUND) return;
        k->table = nullptr;
        take_out(self->columns, at);
        rows_changed(self);
    });
    c.on("moveColumn:toColumn:", [](Table* self, SEL, i64 from, i64 to) {
        Column* k = static_cast<Column*>(keep(item(self->columns, static_cast<u64>(from))));
        (void)item(self->columns, static_cast<u64>(to));
        take_out(self->columns, static_cast<u64>(from));
        put(self->columns, static_cast<u64>(to), k);
        release(k);
        rows_changed(self);
    });
    c.on("tableColumns", [](Table* self, SEL) -> id { return later(new_array(self->columns->at, self->columns->count)); });
    c.on("numberOfColumns", [](Table* self, SEL) -> i64 { return static_cast<i64>(self->columns->count); });
    c.on("tableColumnWithIdentifier:", [](Table* self, SEL, id name) -> id {
        for (u64 i = 0; i < self->columns->count; ++i)
            if (equal(column_at(self, i)->name, name)) return column_at(self, i);
        return nullptr;
    });
    c.on("columnWithIdentifier:", [](Table* self, SEL, id name) -> i64 {
        for (u64 i = 0; i < self->columns->count; ++i)
            if (equal(column_at(self, i)->name, name)) return static_cast<i64>(i);
        return -1;
    });
    c.on("dataSource", [](Table* self, SEL) -> id { return self->source; });
    c.on("setDataSource:", [](Table* self, SEL, id v) {
        self->source = v;
        rows_changed(self);
    });
    c.on("delegate", [](Table* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](Table* self, SEL, id v) {
        self->delegate = v;
        self->by_views = answers(v, SEL_("tableView:viewForTableColumn:row:"));
        rows_changed(self);
    });
    for (const char* n : { "reloadData", "noteNumberOfRowsChanged" }) c.on(n, [](Table* self, SEL) { rows_changed(self); });
    c.on("reloadDataForRowIndexes:columnIndexes:", [](Table* self, SEL, id, id) { rows_changed(self); });
    for (const char* n : { "insertRowsAtIndexes:withAnimation:", "removeRowsAtIndexes:withAnimation:" }) c.on(n, [](Table* self, SEL, id, u64) { rows_changed(self); });
    for (const char* n : { "beginUpdates", "endUpdates" }) c.on(n, [](Table*, SEL) {});
    c.on("numberOfRows", [](Table* self, SEL) -> i64 { return rows_of(self); });
    c.on("rowHeight", [](Table* self, SEL) -> f64 { return self->high; });
    c.on("setRowHeight:", [](Table* self, SEL, f64 v) {
        self->high = v;
        rows_changed(self);
    });
    c.on("intercellSpacing", [](Table* self, SEL) -> Size { return self->gap; });
    c.on("setIntercellSpacing:", [](Table* self, SEL, Size v) {
        self->gap = v;
        rows_changed(self);
    });
    c.on("headerView", [](Table* self, SEL) -> id { return self->headless ? nullptr : self->head; });
    c.on("setHeaderView:", [](Table* self, SEL, id v) {
        self->headless = !v;
        for (View* u = self->above; u; u = u->above)
            if (is_a(u, NSScrollView)) {
                Scroll* s = static_cast<Scroll*>(u);
                if (!v && s->head) {
                    send<void>(s->head, SEL_("removeFromSuperview"));
                    s->head = nullptr;
                }
                tile(s);
                break;
            }
    });
    c.on("noteScrollSize", [](Table* self, SEL) { stretch_last(self); });
    for (const char* n : { "sizeLastColumnToFit", "sizeToFit" }) c.on(n, [](Table* self, SEL) { stretch_last(self); });
    c.on("resizeWithOldSuperviewSize:", [](Table* self, SEL, Size) {
        drop_views(self);
        stretch_last(self);
    });
    c.on("selectedRow", [](Table* self, SEL) -> i64 { return self->anchor >= 0 && has_index(self->chosen, static_cast<u64>(self->anchor)) ? self->anchor : last_chosen(self); });
    c.on("selectedRowIndexes", [](Table* self, SEL) -> id { return autorelease(send(self->chosen, SEL_("copy"))); });
    c.on("numberOfSelectedRows", [](Table* self, SEL) -> i64 {
        u64 n = 0;
        for (const Range& r : self->chosen->parts) n += r.count;
        return static_cast<i64>(n);
    });
    c.on("isRowSelected:", [](Table* self, SEL, i64 row) { return row >= 0 && has_index(self->chosen, static_cast<u64>(row)); });
    c.on("selectRowIndexes:byExtendingSelection:", [](Table* self, SEL, Indexes* rows, bool more) {
        Indexes* was = later(static_cast<Indexes*>(send(self->chosen, SEL_("mutableCopy"))));
        if (!more) self->chosen->parts.drop();
        for (const Range& r : rows->parts)
            if (static_cast<i64>(r.at) < rows_of(self)) add_range(self->chosen, { r.at, least(r.count, static_cast<u64>(rows_of(self)) - r.at) });
        self->anchor = last_chosen(self);
        if (!send<bool>(was, SEL_("isEqual:"), self->chosen)) chosen_changed(self);
    });
    c.on("deselectRow:", [](Table* self, SEL, i64 row) {
        if (row < 0 || !has_index(self->chosen, static_cast<u64>(row))) return;
        cut_range(self->chosen, { static_cast<u64>(row), 1 });
        chosen_changed(self);
    });
    c.on("deselectAll:", [](Table* self, SEL, id) {
        if (!self->chosen->parts.count) return;
        self->chosen->parts.drop();
        chosen_changed(self);
    });
    c.on("selectAll:", [](Table* self, SEL, id) {
        if (self->many && rows_of(self)) choose_rows(self, { 0, static_cast<u64>(rows_of(self)) }, false);
    });
    c.on("clickedRow", [](Table* self, SEL) -> i64 { return self->clicked_row; });
    c.on("clickedColumn", [](Table* self, SEL) -> i64 { return self->clicked_column; });
    c.on("doubleAction", [](Table* self, SEL) -> SEL { return self->twice; });
    c.on("setDoubleAction:", [](Table* self, SEL, SEL v) { self->twice = v; });
    c.on("allowsMultipleSelection", [](Table* self, SEL) { return self->many; });
    c.on("setAllowsMultipleSelection:", [](Table* self, SEL, bool v) { self->many = v; });
    c.on("allowsEmptySelection", [](Table* self, SEL) { return !self->empty_not; });
    c.on("setAllowsEmptySelection:", [](Table* self, SEL, bool v) { self->empty_not = !v; });
    c.on("usesAlternatingRowBackgroundColors", [](Table* self, SEL) { return self->striped; });
    c.on("setUsesAlternatingRowBackgroundColors:", [](Table* self, SEL, bool v) {
        self->striped = v;
        spoil(self);
    });
    c.on("setGridStyleMask:", [](Table* self, SEL, u64 v) {
        self->grid = static_cast<i64>(v);
        spoil(self);
    });
    c.on("setBackgroundColor:", [](Table* self, SEL, id v) {
        assign(self->back, v);
        spoil(self);
    });
    c.on("rowAtPoint:", [](Table* self, SEL, Point p) -> i64 {
        const i64 row = static_cast<i64>(floor(p.y / row_step(self)));
        return p.y >= 0 && row < rows_of(self) ? row : -1;
    });
    c.on("columnAtPoint:", [](Table* self, SEL, Point p) -> i64 {
        for (u64 i = 0; i < self->columns->count; ++i)
            if (!column_at(self, i)->hidden && p.x >= column_left(self, i) && p.x < column_left(self, i) + column_at(self, i)->wide + self->gap.w) return static_cast<i64>(i);
        return -1;
    });
    c.on("rectOfRow:", [](Table* self, SEL, i64 row) -> Rect { return row >= 0 && row < rows_of(self) ? Rect{ 0, row_step(self) * static_cast<f64>(row), self->bounds.w, row_step(self) } : Rect{}; });
    c.on("rectOfColumn:", [](Table* self, SEL, i64 i) -> Rect { return column_at(self, static_cast<u64>(i)) ? Rect{ column_left(self, static_cast<u64>(i)), 0, column_at(self, static_cast<u64>(i))->hidden ? 0 : column_at(self, static_cast<u64>(i))->wide + self->gap.w, self->bounds.h } : Rect{}; });
    c.on("frameOfCellAtColumn:row:", [](Table* self, SEL, i64 i, i64 row) -> Rect { return column_at(self, static_cast<u64>(i)) ? cell_box(self, static_cast<u64>(i), row) : Rect{}; });
    c.on("rowsInRect:", [](Table* self, SEL, Rect r) -> Range {
        const i64 a = most<i64>(static_cast<i64>(floor(r.y / row_step(self))), 0), b = least(static_cast<i64>(ceil((r.y + r.h) / row_step(self))), rows_of(self));
        return { static_cast<u64>(a), static_cast<u64>(most<i64>(b - a, 0)) };
    });
    c.on("scrollRowToVisible:", [](Table* self, SEL, i64 row) { show_row(self, row); });
    c.on("viewAtColumn:row:makeIfNecessary:", [](Table* self, SEL, i64 column, i64 row, bool) -> id {
        for (const Prop& p : self->views)
            if (p.row == row && static_cast<i64>(p.column) == column) return p.view;
        return nullptr;
    });
    c.on("rowForView:", [](Table* self, SEL, View* v) -> i64 {
        for (; v && v->above != self; v = v->above) {}
        for (const Prop& p : self->views)
            if (p.view == v && v) return p.row;
        return -1;
    });
    c.on("makeViewWithIdentifier:owner:", [](Table*, SEL, id, id) -> id { return nullptr; });
    c.on("viewWillDraw", [](Table* self, SEL) { place_views(self, send<Rect>(self, SEL_("visibleRect"))); });
    c.on("drawRect:", [](Table* self, SEL, Rect need) {
        Context* g = now_drawing();
        fill_box(g, need, self->back ? self->back->c : draw::colour(look::PAPER));
        const f64 step = row_step(self);
        const i64 first = most<i64>(static_cast<i64>(floor(need.y / step)), 0), n = rows_of(self), last = static_cast<i64>(floor((need.y + need.h) / step));
        const bool front = self->window && self->window->key && self->window->first == self;
        for (i64 row = first; row <= last; ++row) {
            const Rect r{ 0, step * static_cast<f64>(row), self->bounds.w, step };
            const bool on = row < n && has_index(self->chosen, static_cast<u64>(row));
            if (on) fill_box(g, r, draw::colour(front ? look::ACCENT : look::SOFT));
            else if (self->striped && row % 2) fill_box(g, r, draw::colour(look::STRIPE));
            if (self->grid & 2 && row < n) fill_box(g, { 0, r.y + step - 1, r.w, 1 }, draw::colour(look::SOFT));
            if (row >= n || self->by_views) continue;
            for (u64 k = 0; k < self->columns->count; ++k) {
                if (column_at(self, k)->hidden) continue;
                const id v = value_at(self, k, row);
                Rect box = cell_box(self, k, row);
                if (!v) continue;
                if (is_a(v, NSImage)) {
                    Picture* p = static_cast<Picture*>(v);
                    draw_picture(g, p, { box.x + 2, box.y + (box.h - p->size.h) / 2, p->size.w, p->size.h }, {}, 1, draw::Blend::Normal, true);
                    continue;
                }
                const Str* s = is_a(v, NSAttributedString) ? static_cast<Styled*>(v)->text : is_text(v) ? static_cast<Str*>(v) : static_cast<Str*>(send(v, SEL_("description")));
                draw_label(s, { box.x + 2, box.y, box.w - 4, box.h }, font_of(self), draw::colour(on && front ? 0xFFFFFF : look::INK), is_a(v, NSNumber) ? 1 : 0);
            }
        }
        for (u64 k = 0; self->grid & 1 && k < self->columns->count; ++k) fill_box(g, { column_left(self, k + 1) - 1, need.y, 1, need.h }, draw::colour(look::SOFT));
    });
    c.on("mouseDown:", [](Table* self, SEL, Event* e) {
        if (self->off) return;
        const Point p = point_in(self, e);
        if (self->window && self->window->first != self) (void)make_first(self->window, self);
        const i64 row = send<i64>(self, SEL_("rowAtPoint:"), p);
        self->clicked_row = row;
        self->clicked_column = send<i64>(self, SEL_("columnAtPoint:"), p);
        if (row < 0) {
            if (!self->empty_not) send<void>(self, SEL_("deselectAll:"), static_cast<id>(nullptr));
        } else if (self->many && e->flags & COMMAND) {
            if (has_index(self->chosen, static_cast<u64>(row))) send<void>(self, SEL_("deselectRow:"), row);
            else choose_rows(self, { static_cast<u64>(row), 1 }, true);
            self->anchor = row;
        } else if (self->many && e->flags & SHIFT && self->anchor >= 0) {
            const u64 a = static_cast<u64>(least(self->anchor, row)), b = static_cast<u64>(most(self->anchor, row));
            choose_rows(self, { a, b - a + 1 }, false);
        } else {
            self->anchor = row;
            choose_rows(self, { static_cast<u64>(row), 1 }, false);
        }
        if (e->clicks == 2 && self->twice && row >= 0) (void)send<bool>(self, SEL_("sendAction:to:"), self->twice, self->target);
        else if (self->action) (void)control_act(self);
    });
    c.on("rightMouseDown:", [](Table* self, SEL name, Event* e) {
        self->clicked_row = send<i64>(self, SEL_("rowAtPoint:"), point_in(self, e));
        send_above<void>(NSTableView, self, name, e);
    });
    static constexpr auto step_row = [](Table* t, i64 way, bool more) {
        const i64 n = rows_of(t);
        if (!n) return;
        i64 row = more ? (way > 0 ? last_chosen(t) : first_chosen(t)) : way > 0 ? last_chosen(t) : first_chosen(t);
        row = row < 0 ? (way > 0 ? 0 : n - 1) : clamp(static_cast<f64>(row + way), 0, static_cast<f64>(n - 1));
        if (!more) t->anchor = row;
        choose_rows(t, { static_cast<u64>(row), 1 }, more && t->many);
        show_row(t, row);
    };
    c.on("keyDown:", [](Table* self, SEL name, Event* e) {
        const u32 u = length_of(e->letters) ? unit(e->letters, 0) : 0;
        const i64 page = most<i64>(static_cast<i64>(send<Rect>(self, SEL_("visibleRect")).h / row_step(self)) - 1, 1), all = rows_of(self);
        const bool more = e->flags & SHIFT;
        if (u == 0xF700) return step_row(self, -1, more);
        if (u == 0xF701) return step_row(self, 1, more);
        if (u == 0xF72C) return step_row(self, -page, more);
        if (u == 0xF72D) return step_row(self, page, more);
        if (u == 0xF729) return step_row(self, -all, more);
        if (u == 0xF72B) return step_row(self, all, more);
        if (u == 13 && self->twice && last_chosen(self) >= 0) {
            self->clicked_row = last_chosen(self);
            (void)send<bool>(self, SEL_("sendAction:to:"), self->twice, self->target);
            return;
        }
        send_above<void>(NSTableView, self, name, e);
    });
    c.on("performKeyEquivalent:", [](Table* self, SEL name, Event* e) {
        const u32 u = length_of(e->plain) ? unit(e->plain, 0) : 0;
        if (self->window && self->window->first == self && !(e->flags & (COMMAND | OPTION)) && (u == 0xF700 || u == 0xF701 || u == 0xF729 || (u >= 0xF72B && u <= 0xF72D))) {
            send<void>(self, SEL_("keyDown:"), e);
            return true;
        }
        return send_above<bool>(NSTableView, self, name, e);
    });
    c.on("sortDescriptors", [](Table*, SEL) -> id { return later(new_array(nullptr, 0)); });
    for (const char* n : { "setSelectionHighlightStyle:", "setColumnAutoresizingStyle:", "setAllowsColumnReordering:", "setAllowsColumnResizing:", "setAllowsColumnSelection:", "setAllowsTypeSelect:", "setStyle:", "setRowSizeStyle:", "setAutosaveName:", "setAutosaveTableColumns:", "setSortDescriptors:", "setGridColor:", "setCornerView:", "setFloatsGroupRows:", "registerForDraggedTypes:", "setVerticalMotionCanBeginDrag:", "setUsesAutomaticRowHeights:", "setDraggingSourceOperationMask:forLocal:" }) c.on(n, [](Table*, SEL, u64) {});
}
MACH_FILL(NSTableCellView) {
    static constinit u8 words = 0, picture = 0, value = 0;
    static constexpr auto field = [](View* v) { return tied(v, &words); };
    c.on("textField", [](View* self, SEL) -> id { return field(self); });
    c.on("setTextField:", [](View* self, SEL, id v) { tie(self, &words, v, 0); });
    c.on("imageView", [](View* self, SEL) -> id { return tied(self, &picture); });
    c.on("setImageView:", [](View* self, SEL, id v) { tie(self, &picture, v, 0); });
    c.on("objectValue", [](View* self, SEL) -> id { return tied(self, &value); });
    c.on("setObjectValue:", [](View* self, SEL, id v) {
        tie(self, &value, v, 0x301);
        if (is_text(v) && field(self)) send<void>(field(self), SEL_("setStringValue:"), v);
    });
}
MACH_FILL(NSTableRowView) {}

}
