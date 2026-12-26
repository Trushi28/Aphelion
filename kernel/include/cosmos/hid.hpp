#pragma once
#include <cosmos/types.hpp>

namespace hid {

constexpr u32 MOST_BYTES = 4096;
constexpr u32 MOST_CONTROLS = 112;
constexpr u32 MOST_REPORTS = 32;
constexpr u32 MOST_SPANS = 48;
constexpr u32 MOST_NESTING = 16;
constexpr u32 MOST_PUSHES = 4;
constexpr u32 MOST_FINGERS = 10;
constexpr u32 MOST_KEY_REPORTS = 3;
constexpr u32 MOST_MEDIA = 8;
constexpr u32 MOST_SETTINGS = 4;
constexpr u32 MOST_BUTTONS = 16;
constexpr u32 MOST_REPORT_BITS = 8 * 4096;
constexpr u32 FULL = 65535;
constexpr i32 NOTCH = 120;

constexpr u8 AS_TOUCHPAD = 3;

enum class Role : u8 { None, Keyboard, Mouse, Touchpad, Touchscreen, Pen, Media, Settings };
constexpr u32 ROLES = 8;

enum class What : u8 { KeyBits, KeyList, MediaBits, MediaList, Button, X, Y, Wheel, Pan, Tip, Sure, FingerId, FingerCount };

enum class Event : u8 { Key, Media, Button, Move, Place, Wheel, Finger, Fingers };

struct Change {
    Event event;
    Role role;
    u16 code;
    i32 a;
    i32 b;
};

constexpr u16 FINGER_SURE = 0x100;

struct Control {
    What what;
    Role role;
    u8 report;
    u8 finger;
    u8 bits;
    bool relative;
    u16 at;
    u16 count;
    u16 first;
    u16 span;
    i32 low;
    i32 high;
};

struct Setting {
    u8 report;
    u8 bits;
    u8 value;
    u16 at;
};

struct ReportSize {
    u8 id;
    u32 in;
    u32 out;
    u32 feature;
};

constexpr u8 BOOT_KEYBOARD[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x08, 0x81, 0x03, 0x95, 0x03, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x03, 0x91, 0x02, 0x95, 0x01, 0x75, 0x05,
    0x91, 0x03, 0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x05, 0x07, 0x19, 0x00, 0x2A, 0xFF, 0x00, 0x81, 0x00, 0xC0};
constexpr u8 BOOT_MOUSE[] = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03,
    0x75, 0x01, 0x81, 0x02, 0x95, 0x01, 0x75, 0x05, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08,
    0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0};

class Device {
public:
    bool learn(const u8* d, u32 length) {
        *this = Device{};
        if (!d || length > MOST_BYTES) return false;
        Reading r;
        for (u32 at = 0; at < length;) {
            const u8 head = d[at++];
            if (head == 0xFE) {
                if (at + 2 > length || d[at] + 2u > length - at) return fail();
                at += d[at] + 2u;
                continue;
            }
            const u32 size = (head & 3) == 3 ? 4 : head & 3;
            if (size > length - at) return fail();
            u32 value = 0;
            for (u32 i = 0; i < size; ++i) value |= static_cast<u32>(d[at + i]) << (8 * i);
            at += size;
            const u8 tag = head >> 4;
            const bool fine = ((head >> 2) & 3) == 0 ? on_main(r, tag, value) : ((head >> 2) & 3) == 1 ? on_global(r, tag, value, size)
                            : ((head >> 2) & 3) == 2 ? on_local(r, tag, value, size) : true;
            if (!fine) return fail();
        }
        for (u32 i = 0; i < control_count_; ++i) roles_ |= 1u << static_cast<u32>(controls_[i].role);
        if (has(Role::Touchpad)) drop(Role::Touchscreen);
        for (u32 i = 0; i < control_count_; ++i) {
            const Control& c = controls_[i];
            if (surface(c.role) && c.what == What::X && !pad_width_) pad_width_ = c.span;
            if (surface(c.role) && c.what == What::Y && !pad_height_) pad_height_ = c.span;
            if (c.what == What::X && !c.relative && c.role == Role::Mouse) tablet_ = true;
        }
        return roles_ != 0 || fail();
    }

    bool has(Role r) const { return roles_ >> static_cast<u32>(r) & 1; }
    bool is_tablet() const { return tablet_; }
    bool uses_ids() const { return ids_; }
    u32 control_count() const { return control_count_; }
    const Control& control(u32 i) const { return controls_[i]; }

    const char* name() const {
        const bool keys = has(Role::Keyboard), points = has(Role::Mouse) && !has(Role::Touchpad);
        if (keys && points) return "keyboard and mouse";
        if (keys) return "keyboard";
        if (has(Role::Touchpad)) return "touchpad";
        if (has(Role::Touchscreen)) return "touch screen";
        if (has(Role::Pen)) return "pen";
        if (points) return tablet_ ? "pointer" : "mouse";
        return "media keys";
    }

    u32 longest_input() const {
        u32 most = 0;
        for (u32 i = 0; i < report_count_; ++i) if (reports_[i].in > most) most = reports_[i].in;
        return (most + 7) / 8 + ids_;
    }

    u32 setting_count() const {
        u32 n = 0;
        for (u32 i = 0; i < setting_count_; ++i) n += first_of(i);
        return n;
    }

    u32 setting(u32 index, u8* out, u32 room, u8* id) const {
        for (u32 i = 0; i < setting_count_; ++i) {
            if (!first_of(i) || index--) continue;
            const u8 report = settings_[i].report;
            const u32 bytes = bytes_of(report, 2);
            if (!bytes || bytes > room) return 0;
            for (u32 k = 0; k < bytes; ++k) out[k] = 0;
            if (ids_) out[0] = report;
            for (u32 k = i; k < setting_count_; ++k)
                if (settings_[k].report == report) put(out, settings_[k].at + 8u * ids_, settings_[k].bits, settings_[k].value);
            *id = report;
            return bytes;
        }
        return 0;
    }

    bool has_lights() const { return light_mask_ != 0; }

    u32 lights(u8 wanted, u8* out, u32 room, u8* id) const {
        const u32 bytes = bytes_of(light_report_, 1);
        if (!light_mask_ || !bytes || bytes > room) return 0;
        for (u32 k = 0; k < bytes; ++k) out[k] = 0;
        if (ids_) out[0] = light_report_;
        for (u32 i = 0; i < 3; ++i)
            if (light_mask_ >> i & 1) put(out, light_at_[i] + 8u * ids_, 1, wanted >> i & 1);
        *id = light_report_;
        return bytes;
    }

    template <class F>
    void feed(const u8* report, u32 length, F&& emit) {
        u8 id = 0;
        if (ids_) {
            if (!length) return;
            id = *report++;
            --length;
        }
        const u32 bits = length > MOST_REPORT_BITS / 8 ? MOST_REPORT_BITS : length * 8;
        feed_keys(id, report, bits, emit);
        feed_media(id, report, bits, emit);
        feed_pointer(id, report, bits, emit);
        feed_fingers(id, report, bits, emit);
    }

    template <class F>
    void let_go(F&& emit) {
        for (KeyReport& k : keys_) {
            u32 was[8];
            for (u32 w = 0; w < 8; ++w) { was[w] = held(w); k.down[w] = 0; }
            tell_keys(was, emit);
        }
        for (u16& m : media_) if (m) { emit(Change{Event::Media, Role::Media, m, 0, 0}); m = 0; }
        for (u32 role = 0; role < ROLES; ++role) set_buttons(static_cast<Role>(role), 0, emit);
        if (finger_count_) { finger_count_ = 0; tell_fingers(emit); }
        expected_ = got_ = 0;
    }

private:
    struct Span { u32 first, last; bool whole_first, whole_last; };
    struct Global {
        u16 page = 0;
        u32 low = 0, high = 0, real_low = 0, real_high = 0;
        u8 low_size = 0, high_size = 0, real_low_size = 0, real_high_size = 0;
        u32 unit = 0;
        i32 exponent = 0;
        u32 size = 0, count = 0;
        u8 report = 0;
    };
    struct Reading {
        Global now;
        Global kept[MOST_PUSHES];
        u32 pushes = 0;
        Span spans[MOST_SPANS];
        u32 span_count = 0;
        bool open_first = false, open_last = false;
        Span open{};
        u32 choice = 0;
        u32 usages[MOST_NESTING] = {};
        Role role = Role::None;
        u32 depth = 0;
        u32 role_depth = 0;
        u32 finger_depth = 0;
        u32 fingers = 0;
    };
    struct KeyReport { bool used = false; u8 report = 0; u32 down[8] = {}; };
    struct Finger { u16 id; bool sure; i32 x, y; };

    static constexpr u32 usage(u32 page, u32 id) { return page << 16 | id; }
    static constexpr bool surface(Role r) { return r == Role::Touchpad || r == Role::Touchscreen; }

    bool fail() { *this = Device{}; return false; }

    static i32 as_signed(u32 v, u32 size) {
        if (size == 1) return static_cast<i8>(v);
        if (size == 2) return static_cast<i16>(v);
        return static_cast<i32>(v);
    }

    static void range(u32 low, u32 low_size, u32 high, u32 high_size, i32& from, i32& to) {
        from = as_signed(low, low_size);
        const i32 top = as_signed(high, high_size);
        to = from >= 0 && top < 0 ? (high > 0x7FFFFFFFu ? 0x7FFFFFFF : static_cast<i32>(high)) : top;
    }

    ReportSize* size_of(u8 id) {
        for (u32 i = 0; i < report_count_; ++i) if (reports_[i].id == id) return &reports_[i];
        if (report_count_ == MOST_REPORTS) return nullptr;
        reports_[report_count_] = ReportSize{id, 0, 0, 0};
        return &reports_[report_count_++];
    }

    u32 bytes_of(u8 id, u32 kind) const {
        for (u32 i = 0; i < report_count_; ++i)
            if (reports_[i].id == id) return ((kind == 1 ? reports_[i].out : reports_[i].feature) + 7) / 8 + ids_;
        return 0;
    }

    bool first_of(u32 i) const {
        for (u32 k = 0; k < i; ++k) if (settings_[k].report == settings_[i].report) return false;
        return true;
    }

    static Role role_of(u32 u) {
        switch (u) {
            case usage(0x01, 0x01): case usage(0x01, 0x02): return Role::Mouse;
            case usage(0x01, 0x06): case usage(0x01, 0x07): return Role::Keyboard;
            case usage(0x0C, 0x01): return Role::Media;
            case usage(0x0D, 0x01): case usage(0x0D, 0x02): return Role::Pen;
            case usage(0x0D, 0x04): return Role::Touchscreen;
            case usage(0x0D, 0x05): return Role::Touchpad;
            case usage(0x0D, 0x0E): return Role::Settings;
            default: return Role::None;
        }
    }

    bool on_global(Reading& r, u8 tag, u32 v, u32 size) {
        Global& g = r.now;
        switch (tag) {
            case 0: g.page = static_cast<u16>(v); break;
            case 1: g.low = v; g.low_size = static_cast<u8>(size); break;
            case 2: g.high = v; g.high_size = static_cast<u8>(size); break;
            case 3: g.real_low = v; g.real_low_size = static_cast<u8>(size); break;
            case 4: g.real_high = v; g.real_high_size = static_cast<u8>(size); break;
            case 5: g.exponent = (v & 0xF) < 8 ? static_cast<i32>(v & 0xF) : static_cast<i32>(v & 0xF) - 16; break;
            case 6: g.unit = v; break;
            case 7: g.size = v; break;
            case 8:
                if (!v || v > 255) return false;
                g.report = static_cast<u8>(v);
                ids_ = true;
                break;
            case 9: g.count = v; break;
            case 10:
                if (r.pushes == MOST_PUSHES) return false;
                r.kept[r.pushes++] = g;
                break;
            case 11:
                if (!r.pushes) return false;
                g = r.kept[--r.pushes];
                break;
            default: break;
        }
        return true;
    }

    static void add_span(Reading& r, Span s) {
        if (r.choice > 1) return;
        if (r.choice == 1) r.choice = 2;
        if (r.span_count < MOST_SPANS) r.spans[r.span_count++] = s;
    }

    bool on_local(Reading& r, u8 tag, u32 v, u32 size) {
        const bool whole = size == 4;
        switch (tag) {
            case 0: add_span(r, Span{v, v, whole, whole}); break;
            case 1: r.open.first = v; r.open.whole_first = whole; r.open_first = true; break;
            case 2: r.open.last = v; r.open.whole_last = whole; r.open_last = true; break;
            case 10: r.choice = v ? 1 : 0; break;
            default: break;
        }
        if (r.open_first && r.open_last) {
            add_span(r, r.open);
            r.open_first = r.open_last = false;
        }
        return true;
    }

    static void settle_usages(Reading& r) {
        for (u32 i = 0; i < r.span_count; ++i) {
            Span& s = r.spans[i];
            if (!s.whole_first) s.first = usage(s.whole_last ? s.last >> 16 : r.now.page, s.first & 0xFFFF);
            if (!s.whole_last) s.last = usage(s.first >> 16, s.last & 0xFFFF);
            if (s.last < s.first || s.first >> 16 != s.last >> 16) s.last = s.first;
        }
    }

    bool on_main(Reading& r, u8 tag, u32 v) {
        settle_usages(r);
        bool fine = true;
        if (tag == 10) fine = open_part(r, v);
        else if (tag == 12) fine = close_part(r);
        else if (tag == 8 || tag == 9 || tag == 11) fine = take(r, tag, v);
        r.span_count = 0;
        r.open_first = r.open_last = false;
        r.choice = 0;
        return fine;
    }

    static bool open_part(Reading& r, u32 type) {
        if (r.depth == MOST_NESTING) return false;
        const u32 u = r.span_count ? r.spans[0].first : 0;
        r.usages[r.depth++] = u;
        if ((type & 0xFF) == 1) {
            const Role role = role_of(u);
            if (role != Role::None || r.role == Role::None) { r.role = role; r.role_depth = r.depth; r.fingers = 0; }
        }
        if (u == usage(0x0D, 0x22) && surface(r.role) && !r.finger_depth) { r.finger_depth = r.depth; ++r.fingers; }
        return true;
    }

    static bool close_part(Reading& r) {
        if (!r.depth) return false;
        if (r.finger_depth == r.depth) r.finger_depth = 0;
        if (r.role_depth == r.depth) { r.role = Role::None; r.role_depth = 0; }
        --r.depth;
        return true;
    }

    static u32 usage_at(const Reading& r, u32 index) {
        for (u32 i = 0; i < r.span_count; ++i) {
            const u32 n = r.spans[i].last - r.spans[i].first + 1;
            if (index < n) return r.spans[i].first + index;
            index -= n;
        }
        return 0;
    }

    static u16 hundredths_of_mm(const Global& g, i32 logical) {
        i32 from = 0, to = 0;
        range(g.real_low, g.real_low_size, g.real_high, g.real_high_size, from, to);
        i64 v = static_cast<i64>(to) - from;
        if (v <= 0) v = logical;
        const u32 kind = g.unit & 0xFF;
        if (kind != 0x11 && kind != 0x13) return 0;
        i32 power = g.exponent;
        v *= kind == 0x11 ? 1000 : 2540;
        for (; power < 0; ++power) v /= 10;
        for (; power > 0 && v < FULL; --power) v *= 10;
        return v <= 0 || v > FULL ? 0 : static_cast<u16>(v);
    }

    void add(const Control& c) { if (control_count_ < MOST_CONTROLS) controls_[control_count_++] = c; }

    bool take(Reading& r, u8 tag, u32 flags) {
        const Global& g = r.now;
        ReportSize* size = size_of(g.report);
        if (!size) return true;
        u32& total = tag == 8 ? size->in : tag == 9 ? size->out : size->feature;
        const u32 at = total;
        const u64 more = static_cast<u64>(g.size) * g.count;
        if (at + more > MOST_REPORT_BITS) return false;
        total += static_cast<u32>(more);
        const bool filler = flags & 1, one_each = flags & 2;
        if (filler || !g.size || g.size > 32 || !g.count || !r.span_count) return true;
        if (tag == 9) take_lights(r, at);
        else if (tag == 11) take_settings(r, at);
        else if (one_each) take_each(r, at, flags & 4);
        else take_list(r, at);
        return true;
    }

    void take_lights(const Reading& r, u32 at) {
        if (r.now.size != 1) return;
        for (u32 i = 0; i < r.now.count && i < 64; ++i) {
            const u32 u = usage_at(r, i);
            if (u < usage(0x08, 1) || u > usage(0x08, 3) || (light_mask_ && light_report_ != r.now.report)) continue;
            const u32 bit = (u & 0xFFFF) - 1;
            if (light_mask_ >> bit & 1) continue;
            light_mask_ |= static_cast<u8>(1u << bit);
            light_report_ = r.now.report;
            light_at_[bit] = static_cast<u16>(at + i);
        }
    }

    void take_settings(const Reading& r, u32 at) {
        if (r.role != Role::Settings && r.role != Role::Touchpad) return;
        for (u32 i = 0; i < r.now.count && i < 64; ++i) {
            const u32 u = usage_at(r, i);
            const u8 value = u == usage(0x0D, 0x52) ? AS_TOUCHPAD : u == usage(0x0D, 0x57) || u == usage(0x0D, 0x58) ? 1 : 0;
            if (!value || setting_count_ == MOST_SETTINGS) continue;
            settings_[setting_count_++] = Setting{r.now.report, static_cast<u8>(r.now.size), value, static_cast<u16>(at + i * r.now.size)};
        }
    }

    void take_list(const Reading& r, u32 at) {
        const Global& g = r.now;
        const u32 page = r.spans[0].first >> 16;
        if (page != 0x07 && page != 0x0C) return;
        Control c{};
        c.what = page == 0x07 ? What::KeyList : What::MediaList;
        c.role = page == 0x07 ? Role::Keyboard : Role::Media;
        c.report = g.report;
        c.bits = static_cast<u8>(g.size);
        c.at = static_cast<u16>(at);
        c.count = static_cast<u16>(g.count);
        range(g.low, g.low_size, g.high, g.high_size, c.low, c.high);
        c.first = static_cast<u16>(r.spans[0].first);
        if (r.span_count == 1 && r.spans[0].last != r.spans[0].first) {
            const i64 reach = static_cast<i64>(c.low) + (r.spans[0].last - r.spans[0].first);
            if (c.high > reach) c.high = static_cast<i32>(reach);
            add(c);
            return;
        }
        i32 value = c.low;
        for (u32 i = 0; i < r.span_count && value <= c.high; ++i) {
            const i64 last = static_cast<i64>(value) + (r.spans[i].last - r.spans[i].first);
            Control one = c;
            one.first = static_cast<u16>(r.spans[i].first);
            one.low = value;
            if (last < c.high) one.high = static_cast<i32>(last);
            add(one);
            if (last >= c.high) break;
            value = static_cast<i32>(last + 1);
        }
    }

    void take_each(const Reading& r, u32 at, bool relative) {
        const Global& g = r.now;
        for (u32 i = 0; i < g.count;) {
            const u32 u = usage_at(r, i);
            const u32 page = u >> 16;
            u32 run = 1;
            if (g.size == 1 && (page == 0x07 || page == 0x0C))
                while (i + run < g.count && usage_at(r, i + run) == u + run) ++run;
            Control c{};
            c.role = r.role;
            c.report = g.report;
            c.finger = static_cast<u8>(r.finger_depth ? (r.fingers > 255 ? 255 : r.fingers) : 0);
            c.bits = static_cast<u8>(g.size);
            c.relative = relative;
            c.at = static_cast<u16>(at + i * g.size);
            c.count = static_cast<u16>(run);
            c.first = static_cast<u16>(u);
            range(g.low, g.low_size, g.high, g.high_size, c.low, c.high);
            if (known(c, u, g)) add(c);
            i += run;
            if (i >= 4096 / g.size) break;
        }
    }

    static bool known(Control& c, u32 u, const Global& g) {
        const u32 page = u >> 16;
        if (page == 0x07) {
            c.what = What::KeyBits;
            c.role = Role::Keyboard;
            return c.bits == 1 && !c.relative;
        }
        if (page == 0x0C && u != usage(0x0C, 0x238)) {
            c.what = What::MediaBits;
            c.role = Role::Media;
            return c.bits == 1 && c.first != 0;
        }
        if (c.role == Role::None || c.role == Role::Keyboard || c.role == Role::Media || c.role == Role::Settings) return false;
        if (page == 0x09) {
            c.what = What::Button;
            return c.bits == 1 && c.first >= 1 && c.first <= MOST_BUTTONS;
        }
        const bool touches = surface(c.role);
        switch (u) {
            case usage(0x01, 0x30): c.what = What::X; break;
            case usage(0x01, 0x31): c.what = What::Y; break;
            case usage(0x01, 0x38): c.what = What::Wheel; return c.role == Role::Mouse && c.relative;
            case usage(0x0C, 0x238): c.what = What::Pan; return c.role == Role::Mouse && c.relative;
            case usage(0x0D, 0x42): c.what = What::Tip; return c.bits == 1 && (!touches || c.finger);
            case usage(0x0D, 0x44): c.what = What::Button; c.first = 2; return c.bits == 1 && c.role == Role::Pen;
            case usage(0x0D, 0x47): c.what = What::Sure; return c.bits == 1 && touches && c.finger;
            case usage(0x0D, 0x51): c.what = What::FingerId; return touches && c.finger;
            case usage(0x0D, 0x54): c.what = What::FingerCount; return touches && !c.finger;
            default: return false;
        }
        if (touches && !c.finger) return false;
        if (c.relative) return c.role == Role::Mouse;
        if (c.high <= c.low) return false;
        c.span = hundredths_of_mm(g, c.high - static_cast<i64>(c.low) > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<i32>(static_cast<i64>(c.high) - c.low));
        return true;
    }

    void drop(Role role) {
        u32 n = 0;
        for (u32 i = 0; i < control_count_; ++i) if (controls_[i].role != role) controls_[n++] = controls_[i];
        control_count_ = n;
        roles_ &= ~(1u << static_cast<u32>(role));
    }

    static u32 raw(const u8* d, u32 at, u32 bits) {
        u64 v = 0;
        const u32 first = at / 8, last = (at + bits - 1) / 8;
        for (u32 i = first; i <= last; ++i) v |= static_cast<u64>(d[i]) << (8 * (i - first));
        return static_cast<u32>(v >> (at % 8) & ((1ull << bits) - 1));
    }

    static void put(u8* out, u32 at, u32 bits, u32 value) {
        for (u32 i = 0; i < bits; ++i)
            if (i < 32 && value >> i & 1) out[(at + i) / 8] = static_cast<u8>(out[(at + i) / 8] | 1u << ((at + i) % 8));
    }

    static bool fits(const Control& c, u32 index, u32 bits) { return c.at + (index + 1) * c.bits <= bits; }

    static i32 value_of(const Control& c, const u8* d) {
        const u32 v = raw(d, c.at, c.bits);
        if (c.low < 0 && c.bits < 32 && v >> (c.bits - 1) & 1) return static_cast<i32>(v | ~0u << c.bits);
        return c.low >= 0 && v > 0x7FFFFFFFu ? 0x7FFFFFFF : static_cast<i32>(v);
    }

    static i32 scaled(const Control& c, const u8* d, u32 full) {
        i64 v = value_of(c, d);
        v = v < c.low ? c.low : v > c.high ? c.high : v;
        return static_cast<i32>((v - c.low) * full / (static_cast<i64>(c.high) - c.low));
    }

    bool speaks(u8 id, What a, What b) const {
        for (u32 i = 0; i < control_count_; ++i)
            if (controls_[i].report == id && (controls_[i].what == a || controls_[i].what == b)) return true;
        return false;
    }

    u32 held(u32 word) const {
        u32 v = 0;
        for (const KeyReport& k : keys_) v |= k.down[word];
        return v;
    }

    template <class F>
    void tell_keys(const u32 (&was)[8], F& emit) const {
        for (u32 pass = 0; pass < 2; ++pass)
            for (u32 part = 0; part < 8; ++part) {
                const u32 w = pass ? (part + 7) % 8 : part;
                const u32 now = held(w), moved = pass ? now & ~was[w] : was[w] & ~now;
                for (u32 bit = 0; moved >> bit; ++bit) {
                    if (moved >> bit & 1) emit(Change{Event::Key, Role::Keyboard, static_cast<u16>(w * 32 + bit), static_cast<i32>(pass), 0});
                    if (bit == 31) break;
                }
            }
    }

    template <class F>
    void feed_keys(u8 id, const u8* d, u32 bits, F& emit) {
        if (!speaks(id, What::KeyBits, What::KeyList)) return;
        KeyReport* mine = nullptr;
        for (KeyReport& k : keys_) if (k.used && k.report == id) mine = &k;
        for (KeyReport& k : keys_) if (!mine && !k.used) { k.used = true; k.report = id; mine = &k; }
        if (!mine) return;
        u32 now[8] = {};
        const auto press = [&now](u32 key) { if (key > 3 && key < 256) now[key / 32] |= 1u << (key % 32); };
        for (u32 i = 0; i < control_count_; ++i) {
            const Control& c = controls_[i];
            if (c.report != id || (c.what != What::KeyBits && c.what != What::KeyList)) continue;
            for (u32 k = 0; k < c.count && fits(c, k, bits); ++k) {
                const u32 v = raw(d, c.at + k * c.bits, c.bits);
                if (c.what == What::KeyBits) { if (v) press(c.first + k); continue; }
                if (static_cast<i64>(v) < c.low || static_cast<i64>(v) > c.high) continue;
                const u32 key = c.first + (v - static_cast<u32>(c.low));
                if (key >= 1 && key <= 3) return;
                press(key);
            }
        }
        u32 was[8];
        for (u32 w = 0; w < 8; ++w) was[w] = held(w);
        for (u32 w = 0; w < 8; ++w) mine->down[w] = now[w];
        tell_keys(was, emit);
    }

    template <class F>
    void feed_media(u8 id, const u8* d, u32 bits, F& emit) {
        if (!speaks(id, What::MediaBits, What::MediaList)) return;
        u16 now[MOST_MEDIA] = {};
        u32 n = 0;
        for (u32 i = 0; i < control_count_; ++i) {
            const Control& c = controls_[i];
            if (c.report != id || (c.what != What::MediaBits && c.what != What::MediaList)) continue;
            for (u32 k = 0; k < c.count && fits(c, k, bits) && n < MOST_MEDIA; ++k) {
                const u32 v = raw(d, c.at + k * c.bits, c.bits);
                u32 key = 0;
                if (c.what == What::MediaBits) key = v ? c.first + k : 0;
                else if (static_cast<i64>(v) >= c.low && static_cast<i64>(v) <= c.high) key = c.first + (v - static_cast<u32>(c.low));
                if (key && key <= 0xFFFF && !in(now, static_cast<u16>(key))) now[n++] = static_cast<u16>(key);
            }
        }
        for (u16 m : media_) if (m && !in(now, m)) emit(Change{Event::Media, Role::Media, m, 0, 0});
        for (u16 m : now) if (m && !in(media_, m)) emit(Change{Event::Media, Role::Media, m, 1, 0});
        for (u32 i = 0; i < MOST_MEDIA; ++i) media_[i] = now[i];
    }

    static bool in(const u16 (&list)[MOST_MEDIA], u16 v) {
        for (u16 x : list) if (x == v) return true;
        return false;
    }

    template <class F>
    void set_buttons(Role role, u16 now, F& emit) {
        u16& was = buttons_[static_cast<u32>(role)];
        for (u32 i = 0; i < MOST_BUTTONS; ++i)
            if ((was ^ now) >> i & 1) emit(Change{Event::Button, role, static_cast<u16>(i + 1), now >> i & 1, 0});
        was = now;
    }

    template <class F>
    void feed_pointer(u8 id, const u8* d, u32 bits, F& emit) {
        constexpr Role POINTERS[] = {Role::Mouse, Role::Pen};
        for (const Role role : POINTERS) {
            if (!has(role)) continue;
            i32 dx = 0, dy = 0, wheel = 0, pan = 0, x = 0, y = 0;
            u32 placed = 0;
            u16 mask = 0, now = 0;
            for (u32 i = 0; i < control_count_; ++i) {
                const Control& c = controls_[i];
                if (c.report != id || c.role != role || !fits(c, 0, bits)) continue;
                switch (c.what) {
                    case What::X: if (c.relative) dx = value_of(c, d); else { x = scaled(c, d, FULL); placed |= 1; } break;
                    case What::Y: if (c.relative) dy = value_of(c, d); else { y = scaled(c, d, FULL); placed |= 2; } break;
                    case What::Wheel: wheel = value_of(c, d); break;
                    case What::Pan: pan = value_of(c, d); break;
                    case What::Tip: mask |= 1; now |= raw(d, c.at, 1) ? 1 : 0; break;
                    case What::Button: {
                        const u16 bit = static_cast<u16>(1u << (c.first - 1));
                        mask |= bit;
                        if (raw(d, c.at, 1)) now |= bit;
                        break;
                    }
                    default: break;
                }
            }
            if (dx || dy) emit(Change{Event::Move, role, 0, dx, dy});
            if (placed == 3 && (x != at_x_ || y != at_y_)) {
                at_x_ = x;
                at_y_ = y;
                emit(Change{Event::Place, role, 0, x, y});
            }
            if (mask) set_buttons(role, static_cast<u16>((buttons_[static_cast<u32>(role)] & ~mask) | now), emit);
            if (wheel || pan) emit(Change{Event::Wheel, role, 0, notches(wheel), notches(pan)});
        }
    }

    static i32 notches(i32 v) { return (v > 1000 ? 1000 : v < -1000 ? -1000 : v) * NOTCH; }

    Role touch_role() const { return has(Role::Touchpad) ? Role::Touchpad : Role::Touchscreen; }

    template <class F>
    void tell_fingers(F& emit) const {
        const Role role = touch_role();
        for (u32 i = 0; i < finger_count_; ++i)
            emit(Change{Event::Finger, role, static_cast<u16>((fingers_[i].id & 0xFF) | (fingers_[i].sure ? FINGER_SURE : 0)), fingers_[i].x, fingers_[i].y});
        emit(Change{Event::Fingers, role, static_cast<u16>(finger_count_), width(), height()});
    }

    i32 width() const { return pad_width_ && pad_height_ ? pad_width_ : 10000; }
    i32 height() const { return pad_width_ && pad_height_ ? pad_height_ : 6000; }

    template <class F>
    void feed_fingers(u8 id, const u8* d, u32 bits, F& emit) {
        if (!has(Role::Touchpad) && !has(Role::Touchscreen)) return;
        const Role role = touch_role();
        u16 mask = 0, now = 0;
        bool any = false, counted = false;
        u32 count = 0, slots = 0;
        for (u32 i = 0; i < control_count_; ++i) {
            const Control& c = controls_[i];
            if (c.report != id || c.role != role || !fits(c, 0, bits)) continue;
            if (c.what == What::Button && !c.finger) {
                const u16 bit = static_cast<u16>(1u << (c.first - 1));
                mask |= bit;
                if (raw(d, c.at, 1)) now |= bit;
            } else if (c.what == What::FingerCount) {
                counted = true;
                count = raw(d, c.at, c.bits);
            } else if (c.what == What::Tip) {
                any = true;
                if (c.finger > slots) slots = c.finger;
            }
        }
        if (mask) set_buttons(role, static_cast<u16>((buttons_[static_cast<u32>(role)] & ~mask) | now), emit);
        if (!any) return;
        if (count > MOST_FINGERS) count = MOST_FINGERS;
        const bool goes_on = counted && !count && got_ < expected_;
        if (!goes_on) {
            finger_count_ = 0;
            got_ = 0;
            expected_ = counted ? count : slots;
        }
        for (u32 slot = 1; slot <= slots && got_ < expected_; ++slot) {
            Finger f{static_cast<u16>(slot), true, 0, 0};
            u32 seen = 0;
            for (u32 i = 0; i < control_count_; ++i) {
                const Control& c = controls_[i];
                if (c.report != id || c.role != role || c.finger != slot || !fits(c, 0, bits)) continue;
                switch (c.what) {
                    case What::Tip: if (raw(d, c.at, 1)) seen |= 1; break;
                    case What::Sure: f.sure = raw(d, c.at, 1); break;
                    case What::FingerId: f.id = static_cast<u16>(raw(d, c.at, c.bits) & 0xFF); break;
                    case What::X: f.x = scaled(c, d, role == Role::Touchpad ? static_cast<u32>(width()) : FULL); seen |= 2; break;
                    case What::Y: f.y = scaled(c, d, role == Role::Touchpad ? static_cast<u32>(height()) : FULL); seen |= 4; break;
                    default: break;
                }
            }
            ++got_;
            if (seen == 7) keep_finger(f);
        }
        if (got_ < expected_) return;
        expected_ = got_ = 0;
        if (!finger_count_ && !told_) return;
        told_ = finger_count_;
        tell_fingers(emit);
    }

    void keep_finger(const Finger& f) {
        for (u32 i = 0; i < finger_count_; ++i) if (fingers_[i].id == f.id) { fingers_[i] = f; return; }
        if (finger_count_ < MOST_FINGERS) fingers_[finger_count_++] = f;
    }

    Control controls_[MOST_CONTROLS] = {};
    ReportSize reports_[MOST_REPORTS] = {};
    Setting settings_[MOST_SETTINGS] = {};
    u32 control_count_ = 0;
    u32 report_count_ = 0;
    u32 setting_count_ = 0;
    u32 roles_ = 0;
    bool ids_ = false;
    bool tablet_ = false;
    u8 light_mask_ = 0;
    u8 light_report_ = 0;
    u16 light_at_[3] = {};
    u16 pad_width_ = 0;
    u16 pad_height_ = 0;

    KeyReport keys_[MOST_KEY_REPORTS] = {};
    u16 media_[MOST_MEDIA] = {};
    u16 buttons_[ROLES] = {};
    i32 at_x_ = -1;
    i32 at_y_ = -1;
    Finger fingers_[MOST_FINGERS] = {};
    u32 finger_count_ = 0;
    u32 told_ = 0;
    u32 expected_ = 0;
    u32 got_ = 0;
};

}
