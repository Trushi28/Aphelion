#pragma once
#include "akdraw.hpp"

namespace mach::oc {

using draw::Colour;
using draw::Matrix;

template <>
constexpr auto code_of<Matrix>() {
    return letters("{CGAffineTransform=dddddd}");
}

struct Color : Object {
    Colour c;
    Str* name;
};
struct Font : Object {
    Str* name;
    f64 size;
    draw::Face face;
    bool slanted;
};
struct Pixels : Object {
    u32* at;
    i32 w, h;
};
struct Shade : Object {
    draw::List<draw::Stop> stops;
};
struct Way : Object {
    draw::Path path;
    draw::Pen pen;
    bool even_odd;
};
struct Paragraph : Object {
    i64 align;
    i64 breaks;
    f64 spacing, after, before, head, tail, first, least_line, most_line, multiple;
};
struct Transform : Object {
    Matrix m;
};
struct Shadow : Object {
    Size away;
    f64 blur;
    Color* color;
};
struct Plate {
    Matrix m;
    draw::Clip clip;
    Colour fill{ 0, 0, 0, 1 }, line{ 0, 0, 0, 1 };
    draw::Pen pen;
    f64 alpha = 1;
    draw::Blend blend = draw::Blend::Normal;
    bool sharp = false;
    Font* font = nullptr;
};
struct Context : Object {
    draw::Board board;
    bool owns, flipped;
    Matrix base;
    draw::List<Plate> stack;
    Plate now;
    draw::Path path;
    Matrix words;
    Point pen;
    Object* cg;
};
struct Picture : Object {
    Size size;
    Pixels* pixels;
    void* block;
    Str* name;
    bool templated, block_flips;
    Context* focus;
    Color* tint;
};

MACH_KIND(NSColor, NSObject, Color)
MACH_KIND(NSFont, NSObject, Font)
MACH_KIND_AS(CGImageKind, "CGImage", &NSObject, sizeof(Pixels))
MACH_KIND_AS(CGPathKind, "CGPath", &NSObject, sizeof(Way))
MACH_KIND_AS(CGSpaceKind, "CGColorSpace", &NSObject, sizeof(Place))
MACH_KIND(NSGradient, NSObject, Shade)
MACH_KIND(NSBezierPath, NSObject, Way)
MACH_KIND(NSParagraphStyle, NSObject, Paragraph)
MACH_KIND(NSMutableParagraphStyle, NSParagraphStyle, Paragraph)
MACH_KIND(NSAffineTransform, NSObject, Transform)
MACH_KIND(NSShadow, NSObject, Shadow)
MACH_KIND(NSGraphicsContext, NSObject, Context)
MACH_KIND(NSImage, NSObject, Picture)
MACH_KIND(NSColorSpace, NSObject, Place)

/// The colours of the desk, so that programs of every kind look alike.
namespace look {
constexpr u32 LINE = 0xC3C8D4, SOFT = 0xE3E7F0, PRESSED = 0xD5DBE9, HOT = 0xE9EDF7, FAINT = 0xA6ADBD, ACCENT = 0x3B73E8, DEEP = 0x2F61CC, PALE = 0xDCE7FC, FACE = 0xF3F5FA, PAPER = 0xFFFFFF, INK = 0x1B2130, QUIET = 0x6B7386, STRIPE = 0xF6F8FC;
}
struct NamedColor {
    const char* name;
    u32 rgb;
    f32 alpha;
};
inline constexpr NamedColor NAMED_COLORS[] = {
    { "blackColor", 0x000000, 1 }, { "whiteColor", 0xFFFFFF, 1 }, { "clearColor", 0x000000, 0 }, { "darkGrayColor", 0x555555, 1 }, { "lightGrayColor", 0xAAAAAA, 1 }, { "grayColor", 0x808080, 1 },
    { "redColor", 0xFF0000, 1 }, { "greenColor", 0x00FF00, 1 }, { "blueColor", 0x0000FF, 1 }, { "cyanColor", 0x00FFFF, 1 }, { "yellowColor", 0xFFFF00, 1 }, { "magentaColor", 0xFF00FF, 1 }, { "orangeColor", 0xFF8000, 1 }, { "purpleColor", 0x800080, 1 }, { "brownColor", 0x996633, 1 },
    { "systemRedColor", 0xE5484D, 1 }, { "systemGreenColor", 0x30A46C, 1 }, { "systemBlueColor", look::ACCENT, 1 }, { "systemOrangeColor", 0xF5902A, 1 }, { "systemYellowColor", 0xF2C014, 1 }, { "systemBrownColor", 0xA2845E, 1 }, { "systemPinkColor", 0xE93D82, 1 }, { "systemPurpleColor", 0x8E4EC6, 1 }, { "systemGrayColor", 0x8E8E93, 1 }, { "systemTealColor", 0x12A5B8, 1 }, { "systemIndigoColor", 0x5B5BD6, 1 }, { "systemMintColor", 0x2EC4A6, 1 }, { "systemCyanColor", 0x25B0E0, 1 },
    { "labelColor", look::INK, 1 }, { "secondaryLabelColor", look::QUIET, 1 }, { "tertiaryLabelColor", look::FAINT, 1 }, { "quaternaryLabelColor", look::LINE, 1 }, { "placeholderTextColor", look::FAINT, 1 }, { "linkColor", look::DEEP, 1 },
    { "textColor", look::INK, 1 }, { "textBackgroundColor", look::PAPER, 1 }, { "selectedTextColor", look::INK, 1 }, { "selectedTextBackgroundColor", 0xBCD2FA, 1 }, { "unemphasizedSelectedTextBackgroundColor", look::SOFT, 1 },
    { "controlColor", look::PAPER, 1 }, { "controlBackgroundColor", look::PAPER, 1 }, { "controlTextColor", look::INK, 1 }, { "disabledControlTextColor", look::FAINT, 1 }, { "controlAccentColor", look::ACCENT, 1 }, { "selectedControlColor", look::PALE, 1 }, { "selectedControlTextColor", look::INK, 1 }, { "alternateSelectedControlTextColor", 0xFFFFFF, 1 }, { "alternateSelectedControlColor", look::ACCENT, 1 }, { "selectedContentBackgroundColor", look::ACCENT, 1 }, { "unemphasizedSelectedContentBackgroundColor", look::SOFT, 1 }, { "controlShadowColor", look::LINE, 1 }, { "controlHighlightColor", look::HOT, 1 }, { "controlLightHighlightColor", look::PAPER, 1 }, { "controlDarkShadowColor", look::FAINT, 1 },
    { "windowBackgroundColor", look::FACE, 1 }, { "underPageBackgroundColor", look::SOFT, 1 }, { "windowFrameColor", look::LINE, 1 }, { "windowFrameTextColor", look::INK, 1 }, { "separatorColor", look::LINE, 1 }, { "gridColor", look::SOFT, 1 }, { "headerTextColor", look::INK, 1 }, { "headerColor", look::FACE, 1 }, { "keyboardFocusIndicatorColor", look::ACCENT, 1 }, { "highlightColor", look::PAPER, 1 }, { "shadowColor", 0x000000, 1 }, { "selectedMenuItemTextColor", 0xFFFFFF, 1 }, { "scrubberTexturedBackgroundColor", look::SOFT, 1 }, { "findHighlightColor", 0xFFE680, 1 },
};

inline Color* new_color(Colour c) {
    Color* o = later(make<Color>(NSColor));
    o->c = c;
    return o;
}
inline Color* paint(u32 rgb, f32 a = 1) { return new_color(draw::colour(rgb, a)); }
inline Colour from_hue(f64 h, f64 s, f64 v, f64 a) {
    h = (h - floor(h)) * 6;
    const i32 i = static_cast<i32>(h);
    const f64 f = h - i, p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    const f64 r[6] = { v, q, p, p, t, v }, g[6] = { t, v, v, q, p, p }, b[6] = { p, p, t, v, v, q };
    return { static_cast<f32>(r[i % 6]), static_cast<f32>(g[i % 6]), static_cast<f32>(b[i % 6]), static_cast<f32>(a) };
}
inline void to_hue(const Colour& c, f64* h, f64* s, f64* v) {
    const f64 r = static_cast<f64>(c.r), g = static_cast<f64>(c.g), b = static_cast<f64>(c.b), high = most(r, most(g, b)), low = least(r, least(g, b)), d = high - low;
    *v = high;
    *s = high > 0 ? d / high : 0;
    f64 k = d == 0 ? 0 : high == r ? (g - b) / d : high == g ? 2 + (b - r) / d : 4 + (r - g) / d;
    if (k < 0) k += 6;
    *h = k / 6;
}

inline Context*& now_place() {
    Thread* t = self();
    return reinterpret_cast<Context*&>(t->canvas);
}
inline Context* now_drawing() { return now_place(); }
/// The contexts that were current when somebody asked to come back to them.
inline List<Context*>& left_contexts() {
    Thread* t = self();
    if (!t->canvases) t->canvases = calloc(1, sizeof(List<Context*>));
    if (!t->canvases) List<u8>::refuse_memory();
    return *static_cast<List<Context*>*>(t->canvases);
}

template <u32 I = 0>
void add_colors(Adder& c) {
    if constexpr (I < sizeof(NAMED_COLORS) / sizeof(NAMED_COLORS[0])) {
        c.at(NAMED_COLORS[I].name, [](Class, SEL) -> id {
            static constinit Color* one = nullptr;
            if (!one) {
                one = make<Color>(NSColor);
                one->c = draw::colour(NAMED_COLORS[I].rgb, NAMED_COLORS[I].alpha);
                one->name = keep(text(NAMED_COLORS[I].name));
            }
            return one;
        });
        add_colors<I + 1>(c);
    }
}
MACH_FILL(NSColor) {
    add_colors(c);
    c.gone([](Color* o) { release(o->name); });
    static constexpr auto rgba = [](Class, SEL, f64 r, f64 g, f64 b, f64 a) -> id { return new_color({ static_cast<f32>(r), static_cast<f32>(g), static_cast<f32>(b), static_cast<f32>(a) }); };
    for (const char* n : { "colorWithRed:green:blue:alpha:", "colorWithCalibratedRed:green:blue:alpha:", "colorWithDeviceRed:green:blue:alpha:", "colorWithSRGBRed:green:blue:alpha:", "colorWithDisplayP3Red:green:blue:alpha:" }) c.at(n, rgba);
    static constexpr auto gray = [](Class, SEL, f64 w, f64 a) -> id { return new_color({ static_cast<f32>(w), static_cast<f32>(w), static_cast<f32>(w), static_cast<f32>(a) }); };
    for (const char* n : { "colorWithWhite:alpha:", "colorWithCalibratedWhite:alpha:", "colorWithDeviceWhite:alpha:", "colorWithGenericGamma22White:alpha:" }) c.at(n, gray);
    static constexpr auto hue = [](Class, SEL, f64 h, f64 s, f64 v, f64 a) -> id { return new_color(from_hue(h >= 1 ? 0 : h, s, v, a)); };
    for (const char* n : { "colorWithHue:saturation:brightness:alpha:", "colorWithCalibratedHue:saturation:brightness:alpha:", "colorWithDeviceHue:saturation:brightness:alpha:" }) c.at(n, hue);
    c.at("colorWithCGColor:", [](Class, SEL, id o) -> id { return o; });
    c.at("colorWithName:dynamicProvider:", [](Class, SEL, id, void* block) -> id { return call_block<id>(block, static_cast<id>(nullptr)); });
    c.at("colorNamed:", [](Class, SEL, id) -> id { return nullptr; });
    c.on("CGColor", [](id self, SEL) -> id { return self; });
    for (const char* n : { "colorUsingColorSpaceName:", "colorUsingColorSpace:" }) c.on(n, [](id self, SEL, id) -> id { return self; });
    c.on("colorSpace", [](id, SEL) -> id { return send(NSColorSpace, SEL_("sRGBColorSpace")); });
    c.on("colorUsingType:", [](id self, SEL, i64) -> id { return self; });
    c.on("set", [](Color* self, SEL) {
        if (Context* g = now_drawing()) g->now.fill = g->now.line = self->c;
    });
    c.on("setFill", [](Color* self, SEL) {
        if (Context* g = now_drawing()) g->now.fill = self->c;
    });
    c.on("setStroke", [](Color* self, SEL) {
        if (Context* g = now_drawing()) g->now.line = self->c;
    });
    c.on("redComponent", [](Color* self, SEL) -> f64 { return static_cast<f64>(self->c.r); });
    c.on("greenComponent", [](Color* self, SEL) -> f64 { return static_cast<f64>(self->c.g); });
    c.on("blueComponent", [](Color* self, SEL) -> f64 { return static_cast<f64>(self->c.b); });
    c.on("alphaComponent", [](Color* self, SEL) -> f64 { return static_cast<f64>(self->c.a); });
    c.on("whiteComponent", [](Color* self, SEL) -> f64 { return static_cast<f64>(self->c.r * 0.299f + self->c.g * 0.587f + self->c.b * 0.114f); });
    c.on("hueComponent", [](Color* self, SEL) -> f64 {
        f64 h, s, v;
        to_hue(self->c, &h, &s, &v);
        return h;
    });
    c.on("saturationComponent", [](Color* self, SEL) -> f64 {
        f64 h, s, v;
        to_hue(self->c, &h, &s, &v);
        return s;
    });
    c.on("brightnessComponent", [](Color* self, SEL) -> f64 {
        f64 h, s, v;
        to_hue(self->c, &h, &s, &v);
        return v;
    });
    c.on("getRed:green:blue:alpha:", [](Color* self, SEL, f64* r, f64* g, f64* b, f64* a) {
        if (r) *r = static_cast<f64>(self->c.r);
        if (g) *g = static_cast<f64>(self->c.g);
        if (b) *b = static_cast<f64>(self->c.b);
        if (a) *a = static_cast<f64>(self->c.a);
    });
    c.on("getHue:saturation:brightness:alpha:", [](Color* self, SEL, f64* h, f64* s, f64* v, f64* a) {
        f64 x, y, z;
        to_hue(self->c, &x, &y, &z);
        if (h) *h = x;
        if (s) *s = y;
        if (v) *v = z;
        if (a) *a = static_cast<f64>(self->c.a);
    });
    c.on("colorWithAlphaComponent:", [](Color* self, SEL, f64 a) -> id {
        Colour o = self->c;
        o.a = static_cast<f32>(a);
        return new_color(o);
    });
    c.on("blendedColorWithFraction:ofColor:", [](Color* self, SEL, f64 k, Color* o) -> id {
        const f32 f = static_cast<f32>(k);
        const auto mix = [f](f32 a, f32 b) { return a + (b - a) * f; };
        return new_color({ mix(self->c.r, o->c.r), mix(self->c.g, o->c.g), mix(self->c.b, o->c.b), mix(self->c.a, o->c.a) });
    });
    static constexpr auto toward = [](const Colour& a, f32 to, f64 level) -> id {
        const f32 f = static_cast<f32>(level);
        return new_color({ a.r + (to - a.r) * f, a.g + (to - a.g) * f, a.b + (to - a.b) * f, a.a });
    };
    c.on("highlightWithLevel:", [](Color* self, SEL, f64 v) -> id { return toward(self->c, 1, v); });
    c.on("shadowWithLevel:", [](Color* self, SEL, f64 v) -> id { return toward(self->c, 0, v); });
    c.on("isEqual:", [](Color* self, SEL, id o) { return is_a(o, NSColor) && static_cast<Color*>(o)->c == self->c; });
    c.on("hash", [](Color* self, SEL) -> u64 { return self->c.ink(); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
    c.on("description", [](Color* self, SEL) -> id { return text_of("sRGB IEC61966-2.1 colorspace %g %g %g %g", static_cast<f64>(self->c.r), static_cast<f64>(self->c.g), static_cast<f64>(self->c.b), static_cast<f64>(self->c.a)); });
}
MACH_FILL(NSColorSpace) {
    c.gone([](Place* p) { release(p->name); });
    for (const char* n : { "sRGBColorSpace", "deviceRGBColorSpace", "genericRGBColorSpace", "deviceGrayColorSpace", "genericGrayColorSpace", "genericGamma22GrayColorSpace", "displayP3ColorSpace", "extendedSRGBColorSpace" }) c.at(n, [](Class, SEL) -> id { return place(NSColorSpace, "sRGB"); });
    c.on("localizedName", [](Place* self, SEL) -> id { return self->name; });
}
MACH_FILL(CGSpaceKind) {
    c.gone([](Place* p) { release(p->name); });
}

/// Letters come from the desk with the first window or the first question about their size.
inline constinit void (*g_fetch_letters)() = nullptr;
inline constinit f64 g_scale = 1;
inline void need_letters() {
    if (!draw::g_letters.open && g_fetch_letters) g_fetch_letters();
}

inline draw::Style style_of(const Font* f, f64 scale) { return { f->face, f->slanted, static_cast<u16>(draw::within(static_cast<i32>(f->size * scale + 0.5), 1, 2000)) }; }
inline f64 advance_of(const Font* f, u32 letter) {
    need_letters();
    const draw::Style s = style_of(f, g_scale);
    return draw::advance_of(s, draw::glyph_of(f->face, letter)) / g_scale;
}
struct Heights {
    f64 up, down, x, capital;
};
inline Heights heights_of(const Font* f) {
    need_letters();
    const draw::Sheet& s = draw::g_letters.sets[static_cast<u32>(f->face)];
    if (!draw::g_letters.open) return { f->size * 0.95, f->size * 0.25, f->size * 0.5, f->size * 0.7 };
    const f64 k = f->size / static_cast<f64>(s.units);
    const auto whole = [](f64 v) { return ceil(v * g_scale - 0.01) / g_scale; };
    return { whole(static_cast<f64>(s.up) * k), whole(static_cast<f64>(s.down) * k), static_cast<f64>(s.x_height) * k, static_cast<f64>(s.capital) * k };
}
inline bool holds_word(const Str* s, const char* word) { return search(s, text(word), ANY_CASE, { 0, s->count }).at != NOT_FOUND; }
inline Font* new_font(Str* name, f64 size, bool strong, bool mono, bool slanted) {
    Font* f = later(make<Font>(NSFont));
    f->name = keep(name);
    f->size = size > 0 ? size : 13;
    f->face = mono ? (strong ? draw::Face::MonoStrong : draw::Face::Mono) : strong ? draw::Face::Strong : draw::Face::Plain;
    f->slanted = slanted;
    return f;
}
inline Font* system_font(f64 size, bool strong = false) { return new_font(text(strong ? ".AppleSystemUIFontBold" : ".AppleSystemUIFont"), size, strong, false, false); }
inline Font* font_named(Str* name, f64 size) {
    const bool mono = holds_word(name, "mono") || holds_word(name, "menlo") || holds_word(name, "monaco") || holds_word(name, "courier") || holds_word(name, "consol");
    return new_font(name, size, holds_word(name, "bold") || holds_word(name, "heavy") || holds_word(name, "black"), mono, holds_word(name, "italic") || holds_word(name, "oblique"));
}
inline bool is_strong(const Font* f) { return f->face == draw::Face::Strong || f->face == draw::Face::MonoStrong; }
inline bool is_even(const Font* f) { return f->face >= draw::Face::Mono; }
MACH_FILL(NSFont) {
    c.gone([](Font* f) { release(f->name); });
    for (const char* n : { "systemFontOfSize:", "labelFontOfSize:", "messageFontOfSize:", "menuFontOfSize:", "menuBarFontOfSize:", "controlContentFontOfSize:", "toolTipsFontOfSize:", "userFontOfSize:", "paletteFontOfSize:" }) c.at(n, [](Class, SEL, f64 size) -> id { return system_font(size); });
    for (const char* n : { "boldSystemFontOfSize:", "titleBarFontOfSize:" }) c.at(n, [](Class, SEL, f64 size) -> id { return system_font(size, true); });
    c.at("systemFontOfSize:weight:", [](Class, SEL, f64 size, f64 weight) -> id { return system_font(size, weight >= 0.25); });
    for (const char* n : { "monospacedSystemFontOfSize:weight:", "monospacedDigitSystemFontOfSize:weight:" }) c.at(n, [](Class, SEL, f64 size, f64 weight) -> id { return new_font(text("Menlo-Regular"), size, weight >= 0.25, true, false); });
    c.at("userFixedPitchFontOfSize:", [](Class, SEL, f64 size) -> id { return new_font(text("Menlo-Regular"), size > 0 ? size : 12, false, true, false); });
    c.at("fontWithName:size:", [](Class, SEL, Str* name, f64 size) -> id { return name && name->count ? font_named(name, size) : nullptr; });
    c.at("systemFontSize", [](Class, SEL) -> f64 { return 13; });
    c.at("smallSystemFontSize", [](Class, SEL) -> f64 { return 11; });
    c.at("labelFontSize", [](Class, SEL) -> f64 { return 10; });
    c.at("systemFontSizeForControlSize:", [](Class, SEL, u64 v) -> f64 { return v == 1 ? 11 : v == 2 ? 9 : 13; });
    c.on("pointSize", [](Font* self, SEL) -> f64 { return self->size; });
    c.on("fontName", [](Font* self, SEL) -> id { return self->name; });
    c.on("displayName", [](Font* self, SEL) -> id { return self->name; });
    c.on("familyName", [](Font* self, SEL) -> id { return text(is_even(self) ? "Menlo" : ".AppleSystemUIFont"); });
    c.on("ascender", [](Font* self, SEL) -> f64 { return heights_of(self).up; });
    c.on("descender", [](Font* self, SEL) -> f64 { return -heights_of(self).down; });
    c.on("leading", [](Font*, SEL) -> f64 { return 0; });
    c.on("xHeight", [](Font* self, SEL) -> f64 { return heights_of(self).x; });
    c.on("capHeight", [](Font* self, SEL) -> f64 { return heights_of(self).capital; });
    c.on("maximumAdvancement", [](Font* self, SEL) -> Size { return { advance_of(self, 'W'), 0 }; });
    c.on("boundingRectForFont", [](Font* self, SEL) -> Rect { return { 0, -heights_of(self).down, advance_of(self, 'W'), heights_of(self).up + heights_of(self).down }; });
    c.on("isFixedPitch", [](Font* self, SEL) { return is_even(self); });
    c.on("fontWithSize:", [](Font* self, SEL, f64 size) -> id { return new_font(self->name, size, is_strong(self), is_even(self), self->slanted); });
    c.on("set", [](Font* self, SEL) {
        if (Context* g = now_drawing()) assign(g->now.font, self);
    });
    c.on("isEqual:", [](Font* self, SEL, id other) {
        if (!is_a(other, NSFont)) return false;
        const Font* o = static_cast<Font*>(other);
        return o->size == self->size && o->face == self->face && o->slanted == self->slanted;
    });
    c.on("hash", [](Font* self, SEL) -> u64 { return static_cast<u64>(self->size * 16) * 8 + static_cast<u64>(self->face) * 2 + self->slanted; });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}

/// Contexts: a board, a matrix, a clip and what is to be drawn next.
inline Context* new_context(draw::Board b, const Matrix& base, bool flipped, bool owns) {
    Context* g = make<Context>(NSGraphicsContext);
    g->now = Plate{};
    g->words = Matrix{};
    g->board = b;
    g->owns = owns;
    g->flipped = flipped;
    g->base = g->now.m = base;
    g->now.clip.box = { 0, 0, b.w, b.h };
    return g;
}
inline void save(Context* g) {
    g->now.clip.hold();
    retain(g->now.font);
    g->stack.push(g->now);
}
inline void restore(Context* g) {
    if (!g->stack.count) return;
    g->now.clip.drop();
    release(g->now.font);
    g->now = g->stack.last();
    --g->stack.count;
}
struct Saved {
    Context* g;
    u64 depth;
    explicit Saved(Context* c) : g(c), depth(c->stack.count) { save(g); }
    ~Saved() {
        while (g->stack.count > depth) restore(g);
    }
    Saved(const Saved&) = delete;
    Saved& operator=(const Saved&) = delete;
};
/// Makes a context the one to draw in for a while.
struct Drawing {
    Context* was;
    explicit Drawing(Context* g) : was(now_drawing()) { now_place() = g; }
    ~Drawing() { now_place() = was; }
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;
};

inline void fill_mask(Context* g, const draw::Mask& m, const Colour& c) {
    const u32 v = c.ink(g->now.alpha);
    draw::lay(g->board, g->now.clip, m, g->now.blend, [v](i32, i32) { return v; });
}
inline void fill_trail(Context* g, const draw::Trail& t, bool even_odd, const Colour& c) {
    draw::Mask m;
    if (!draw::cover_of(t, g->now.clip.box, even_odd, &m)) return;
    fill_mask(g, m, c);
    free(m.cover);
}
inline void fill_path(Context* g, const draw::Path& p, const Matrix& m, bool even_odd, const Colour& c) {
    draw::Brief<draw::Trail> t;
    t.follow(p, m);
    fill_trail(g, t, even_odd, c);
}
inline void stroke_path(Context* g, const draw::Path& p, const Matrix& m, const draw::Pen& pen, f64 scale, const Colour& c) {
    draw::Brief<draw::Trail> t, line;
    t.follow(p, m);
    draw::stroke(t, pen, scale, line);
    fill_trail(g, line, false, c);
}
inline void clip_path(Context* g, const draw::Path& p, const Matrix& m, bool even_odd) {
    draw::Brief<draw::Trail> t;
    t.follow(p, m);
    draw::Mask mask;
    if (draw::cover_of(t, g->now.clip.box, even_odd, &mask)) return g->now.clip.meet(mask);
    g->now.clip.drop();
    g->now.clip.box = {};
}
/// A box whose edges fall on whole pixels.
inline bool even_box(const Matrix& m, const Rect& r, draw::Area* out) {
    if (!m.straight()) return false;
    const Rect d = m.on(r);
    const f64 l = floor(d.x + 0.5), t = floor(d.y + 0.5), e = floor(d.x + d.w + 0.5), b = floor(d.y + d.h + 0.5);
    if (fabs(l - d.x) > 0.004 || fabs(t - d.y) > 0.004 || fabs(e - d.x - d.w) > 0.004 || fabs(b - d.y - d.h) > 0.004) return false;
    *out = draw::area_of({ l, t, e - l, b - t });
    return true;
}
inline void clip_box(Context* g, const Rect& r) {
    draw::Area a;
    if (even_box(g->now.m, r, &a)) {
        g->now.clip.box = g->now.clip.box.common(a);
        return;
    }
    draw::Brief<draw::Path> p;
    p.box(r);
    clip_path(g, p, g->now.m, false);
}
inline void fill_box(Context* g, const Rect& r, const Colour& c) {
    draw::Area a;
    if (even_box(g->now.m, r, &a)) return fill_mask(g, { a.l, a.t, a.w(), a.h(), nullptr }, c);
    draw::Brief<draw::Path> p;
    p.box(r);
    fill_path(g, p, g->now.m, false, c);
}
inline void fill_round(Context* g, const Rect& r, f64 radius, const Colour& c) {
    draw::Brief<draw::Path> p;
    p.round_box(r, radius, radius);
    fill_path(g, p, g->now.m, false, c);
}
/// The edge of a round box, drawn inside it.
inline void ring_round(Context* g, const Rect& r, f64 radius, f64 wide, const Colour& c) {
    draw::Brief<draw::Path> p;
    p.round_box(r, radius, radius);
    p.round_box({ r.x + wide, r.y + wide, r.w - 2 * wide, r.h - 2 * wide }, most(radius - wide, 0.0), most(radius - wide, 0.0));
    fill_path(g, p, g->now.m, true, c);
}
inline Rect clip_bounds(const Context* g) {
    const draw::Area& a = g->now.clip.box;
    return g->now.m.back().on(Rect{ static_cast<f64>(a.l), static_cast<f64>(a.t), static_cast<f64>(a.w()), static_cast<f64>(a.h()) });
}

inline Pixels* new_pixels(i32 w, i32 h) {
    Pixels* p = later(make<Pixels>(CGImageKind));
    p->w = w > 0 ? w : 1;
    p->h = h > 0 ? h : 1;
    p->at = static_cast<u32*>(calloc(static_cast<u64>(p->w) * static_cast<u64>(p->h), 4));
    return p;
}
MACH_FILL(CGImageKind) {
    c.gone([](Pixels* p) { free(p->at); });
}
/// Draws the part `from`, in pixels from the top, into `to`. The picture stands upright where up is up.
inline void draw_pixels(Context* g, const Pixels* p, Rect from, const Rect& to, f64 alpha, bool upside) {
    if (!p || !p->at || from.w <= 0 || from.h <= 0 || to.w == 0 || to.h == 0) return;
    const f64 kx = to.w / from.w, ky = to.h / from.h;
    const Matrix place = upside ? Matrix{ kx, 0, 0, ky, to.x - from.x * kx, to.y - from.y * ky } : Matrix{ kx, 0, 0, -ky, to.x - from.x * kx, to.y + to.h + from.y * ky };
    const Matrix all = place.then(g->now.m);
    if (all.room() == 0) return;
    const draw::Picture ink{ p->at, p->w, p->h, all.back(), g->now.sharp, static_cast<u32>(least(most(alpha * g->now.alpha, 0.0), 1.0) * 255 + 0.5) };
    draw::Area a;
    if (even_box(g->now.m, to, &a)) return draw::lay(g->board, g->now.clip, { a.l, a.t, a.w(), a.h(), nullptr }, g->now.blend, ink);
    draw::Brief<draw::Path> path;
    path.box(to);
    draw::Brief<draw::Trail> t;
    t.follow(path, g->now.m);
    draw::Mask m;
    if (!draw::cover_of(t, g->now.clip.box, false, &m)) return;
    draw::lay(g->board, g->now.clip, m, g->now.blend, ink);
    free(m.cover);
}
inline void fill_shade(Context* g, const Shade* s, Point a, Point b, u32 beyond) {
    const Matrix back = g->now.m.back();
    const f64 dx = b.x - a.x, dy = b.y - a.y, n = dx * dx + dy * dy;
    if (n == 0) return;
    const draw::Area& r = g->now.clip.box;
    draw::lay(g->board, g->now.clip, { r.l, r.t, r.w(), r.h(), nullptr }, g->now.blend, [&](i32 x, i32 y) -> u32 {
        const Point p = back.on(Point{ x + 0.5, y + 0.5 });
        const f64 k = ((p.x - a.x) * dx + (p.y - a.y) * dy) / n;
        if ((k < 0 && !(beyond & 1)) || (k > 1 && !(beyond & 2))) return 0;
        return draw::between(s->stops, k).ink(g->now.alpha);
    });
}
inline void fill_rings(Context* g, const Shade* s, Point a, f64 ra, Point b, f64 rb, u32 beyond) {
    const Matrix back = g->now.m.back();
    const f64 cx = b.x - a.x, cy = b.y - a.y, cr = rb - ra, qa = cx * cx + cy * cy - cr * cr;
    const draw::Area& r = g->now.clip.box;
    draw::lay(g->board, g->now.clip, { r.l, r.t, r.w(), r.h(), nullptr }, g->now.blend, [&](i32 x, i32 y) -> u32 {
        const Point p = back.on(Point{ x + 0.5, y + 0.5 });
        const f64 px = p.x - a.x, py = p.y - a.y, qb = px * cx + py * cy + ra * cr, qc = px * px + py * py - ra * ra;
        f64 k[2];
        u32 many = 0;
        if (fabs(qa) < 1e-9) {
            if (qb == 0) return 0;
            k[many++] = qc / (2 * qb);
        } else {
            const f64 d = qb * qb - qa * qc;
            if (d < 0) return 0;
            const f64 w = sqrt(d), m = (qb + w) / qa, l = (qb - w) / qa;
            k[many++] = most(m, l);
            k[many++] = least(m, l);
        }
        for (u32 i = 0; i < many; ++i) {
            if (ra + k[i] * cr < 0 || (k[i] < 0 && !(beyond & 1)) || (k[i] > 1 && !(beyond & 2))) continue;
            return draw::between(s->stops, k[i]).ink(g->now.alpha);
        }
        return 0;
    });
}

/// One row of letters from a point on their base line. Gives back how far it went.
inline f64 draw_letters(Context* g, const Font* f, const u16* s, u64 n, Point at, const Colour& c) {
    need_letters();
    const Matrix& m = g->now.m;
    const f64 scale = m.scale();
    const bool simple = m.straight() && m.a > 0 && fabs(fabs(m.d) - m.a) < 1e-6 && f->size * scale < 400 && (m.d > 0) == g->flipped;
    const draw::Style s_ = style_of(f, simple ? scale : g_scale);
    f64 x = at.x;
    for (u64 i = 0; i < n;) {
        u32 letter = s[i];
        u64 used = 1;
        if (letter >= 0xD800 && letter < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) {
            letter = 0x10000 + ((letter - 0xD800) << 10) + (s[i + 1] - 0xDC00u);
            used = 2;
        }
        i += used;
        if (letter < 32) continue;
        const u32 glyph = draw::glyph_of(f->face, letter);
        if (simple) {
            const Point p = m.on(Point{ x, at.y });
            if (const draw::Mask* k = letter == ' ' || letter == 0xA0 ? nullptr : draw::g_prints.find(s_, glyph); k && k->cover) {
                draw::Mask here = *k;
                here.x += static_cast<i32>(floor(p.x + 0.5));
                here.y += static_cast<i32>(floor(p.y + 0.5));
                fill_mask(g, here, c);
            }
        } else {
            draw::Brief<draw::Outline> path;
            draw::sheet_of(f->face, glyph).outline(glyph & ~draw::BORROWED, static_cast<f32>(f->size), f->slanted ? 0.2f : 0, path);
            draw::Brief<draw::Trail> t;
            u32 from = 0;
            for (const u32 end : path.ends) {
                for (u32 k = from; k < end; ++k) t.to(m.on(Point{ x + static_cast<f64>(path.points[k].x), at.y + static_cast<f64>(path.points[k].y) * (g->flipped ? 1 : -1) }));
                t.end(true);
                from = end;
            }
            fill_trail(g, t, false, c);
        }
        x += draw::advance_of(s_, glyph) / (simple ? scale : g_scale);
    }
    return x - at.x;
}

MACH_FILL(NSGraphicsContext) {
    c.gone([](Context* g) {
        while (g->stack.count) restore(g);
        g->now.clip.drop();
        release(g->now.font);
        g->stack.drop();
        g->path.drop();
        if (g->owns) free(g->board.at);
        if (now_drawing() == g) now_place() = nullptr;
    });
    c.at("currentContext", [](Class, SEL) -> id { return now_drawing(); });
    c.at("setCurrentContext:", [](Class, SEL, Context* g) { now_place() = g ? later(keep(g)) : nullptr; });
    c.at("saveGraphicsState", [](Class, SEL) {
        Context* g = now_drawing();
        if (g) save(keep(g));
        left_contexts().push(g);
    });
    c.at("restoreGraphicsState", [](Class, SEL) {
        List<Context*>& left = left_contexts();
        if (!left.count) return;
        Context* g = left.last();
        left.remove(left.count - 1);
        now_place() = g;
        if (!g) return;
        restore(g);
        later(g);
    });
    c.at("graphicsContextWithCGContext:flipped:", [](Class, SEL, Context* g, bool flipped) -> id {
        g->flipped = flipped;
        return g;
    });
    c.at("graphicsContextWithGraphicsPort:flipped:", [](Class, SEL, Context* g, bool flipped) -> id {
        g->flipped = flipped;
        return g;
    });
    c.at("currentContextDrawingToScreen", [](Class, SEL) { return true; });
    for (const char* n : { "CGContext", "graphicsPort" }) c.on(n, [](id self, SEL) -> id { return self; });
    c.on("saveGraphicsState", [](Context* self, SEL) { save(self); });
    c.on("restoreGraphicsState", [](Context* self, SEL) { restore(self); });
    c.on("isFlipped", [](Context* self, SEL) { return self->flipped; });
    c.on("isDrawingToScreen", [](Context*, SEL) { return true; });
    c.on("flushGraphics", [](Context*, SEL) {});
    c.on("setShouldAntialias:", [](Context*, SEL, bool) {});
    c.on("shouldAntialias", [](Context*, SEL) { return true; });
    c.on("setImageInterpolation:", [](Context* self, SEL, u64 v) { self->now.sharp = v == 1; });
    c.on("imageInterpolation", [](Context* self, SEL) -> u64 { return self->now.sharp ? 1 : 0; });
    c.on("setCompositingOperation:", [](Context*, SEL, u64) {});
}

/// The numbers of the ways to compose, turned into blends.
inline draw::Blend blend_of(u64 op) {
    using enum draw::Blend;
    static constexpr draw::Blend OPS[] = { Clear, Copy, Normal, SourceIn, SourceOut, SourceAtop, UnderDest, DestIn, DestOut, DestAtop, Xor, PlusDarker, Normal, PlusLighter, Multiply, Screen, Overlay, Darken, Lighten, Dodge, Burn, SoftLight, HardLight, Difference, Exclusion };
    return op < sizeof(OPS) ? OPS[op] : Normal;
}

MACH_FILL(NSAffineTransform) {
    c.at("alloc", [](Class k, SEL) -> id {
        Transform* t = static_cast<Transform*>(make_object(k));
        t->m = Matrix{};
        return t;
    });
    c.at("new", [](Class k, SEL) -> id { return send(send(k, SEL_("alloc")), SEL_("init")); });
    c.at("transform", [](Class k, SEL) -> id { return autorelease(send(send(k, SEL_("alloc")), SEL_("init"))); });
    c.on("translateXBy:yBy:", [](Transform* self, SEL, f64 x, f64 y) { self->m = Matrix{ 1, 0, 0, 1, x, y }.then(self->m); });
    c.on("scaleBy:", [](Transform* self, SEL, f64 k) { self->m = Matrix{ k, 0, 0, k, 0, 0 }.then(self->m); });
    c.on("scaleXBy:yBy:", [](Transform* self, SEL, f64 x, f64 y) { self->m = Matrix{ x, 0, 0, y, 0, 0 }.then(self->m); });
    static constexpr auto turn = [](Transform* t, f64 a) { t->m = Matrix{ cos(a), sin(a), -sin(a), cos(a), 0, 0 }.then(t->m); };
    c.on("rotateByDegrees:", [](Transform* self, SEL, f64 a) { turn(self, a * 0.017453292519943295); });
    c.on("rotateByRadians:", [](Transform* self, SEL, f64 a) { turn(self, a); });
    c.on("appendTransform:", [](Transform* self, SEL, Transform* o) { self->m = self->m.then(o->m); });
    c.on("prependTransform:", [](Transform* self, SEL, Transform* o) { self->m = o->m.then(self->m); });
    c.on("invert", [](Transform* self, SEL) { self->m = self->m.back(); });
    c.on("concat", [](Transform* self, SEL) {
        if (Context* g = now_drawing()) g->now.m = self->m.then(g->now.m);
    });
    c.on("set", [](Transform* self, SEL) {
        if (Context* g = now_drawing()) g->now.m = self->m.then(g->base);
    });
    c.on("transformPoint:", [](Transform* self, SEL, Point p) -> Point { return self->m.on(p); });
    c.on("transformSize:", [](Transform* self, SEL, Size s) -> Size {
        const Point p = self->m.turned({ s.w, s.h });
        return { p.x, p.y };
    });
    c.on("transformStruct", [](Transform* self, SEL) -> Matrix { return self->m; });
    c.on("setTransformStruct:", [](Transform* self, SEL, Matrix m) { self->m = m; });
    c.on("transformBezierPath:", [](Transform* self, SEL, id path) -> id {
        id made = autorelease(send(path, SEL_("copy")));
        send<void>(made, SEL_("transformUsingAffineTransform:"), self);
        return made;
    });
    c.on("copyWithZone:", [](Transform* self, SEL, void*) -> id {
        Transform* t = make<Transform>(NSAffineTransform);
        t->m = self->m;
        return t;
    });
}

inline constinit draw::Pen g_pen{};
inline Way* new_way(Kind& k = NSBezierPath) {
    Way* w = make<Way>(k);
    w->pen = g_pen;
    return w;
}
MACH_FILL(CGPathKind) {
    c.gone([](Way* w) { w->path.drop(); });
}
MACH_FILL(NSBezierPath) {
    c.gone([](Way* w) { w->path.drop(); });
    c.on("init", [](Way* self, SEL) -> id {
        self->pen = g_pen;
        return self;
    });
    c.at("bezierPath", [](Class, SEL) -> id { return later(new_way()); });
    c.at("bezierPathWithRect:", [](Class, SEL, Rect r) -> id {
        Way* w = later(new_way());
        w->path.box(r);
        return w;
    });
    c.at("bezierPathWithOvalInRect:", [](Class, SEL, Rect r) -> id {
        Way* w = later(new_way());
        w->path.oval(r);
        return w;
    });
    c.at("bezierPathWithRoundedRect:xRadius:yRadius:", [](Class, SEL, Rect r, f64 x, f64 y) -> id {
        Way* w = later(new_way());
        w->path.round_box(r, x, y);
        return w;
    });
    c.at("fillRect:", [](Class, SEL, Rect r) {
        if (Context* g = now_drawing()) fill_box(g, r, g->now.fill);
    });
    static constexpr auto line = [](const draw::Path& p) {
        if (Context* g = now_drawing()) stroke_path(g, p, g->now.m, g_pen, g->now.m.scale(), g->now.line);
    };
    c.at("strokeRect:", [](Class, SEL, Rect r) {
        draw::Brief<draw::Path> p;
        p.box(r);
        line(p);
    });
    c.at("strokeLineFromPoint:toPoint:", [](Class, SEL, Point a, Point b) {
        draw::Brief<draw::Path> p;
        p.start(a);
        p.line(b);
        line(p);
    });
    c.at("clipRect:", [](Class, SEL, Rect r) {
        if (Context* g = now_drawing()) clip_box(g, r);
    });
    c.at("setDefaultLineWidth:", [](Class, SEL, f64 v) { g_pen.width = v; });
    c.at("defaultLineWidth", [](Class, SEL) -> f64 { return g_pen.width; });
    c.on("moveToPoint:", [](Way* self, SEL, Point p) { self->path.start(p); });
    static constexpr auto begun = [](Way* w) {
        Point p{};
        if (!w->path.here(&p)) raise("NSGenericException", "No current point for line");
        return p;
    };
    c.on("lineToPoint:", [](Way* self, SEL, Point p) {
        (void)begun(self);
        self->path.line(p);
    });
    c.on("curveToPoint:controlPoint1:controlPoint2:", [](Way* self, SEL, Point p, Point a, Point b) {
        (void)begun(self);
        self->path.curve(a, b, p);
    });
    c.on("curveToPoint:controlPoint:", [](Way* self, SEL, Point p, Point a) {
        (void)begun(self);
        self->path.bend(a, p);
    });
    static constexpr auto from_here = [](Way* w, Point p) {
        Point h{};
        (void)w->path.here(&h);
        return Point{ h.x + p.x, h.y + p.y };
    };
    c.on("relativeMoveToPoint:", [](Way* self, SEL, Point p) { self->path.start(from_here(self, p)); });
    c.on("relativeLineToPoint:", [](Way* self, SEL, Point p) { self->path.line(from_here(self, p)); });
    c.on("relativeCurveToPoint:controlPoint1:controlPoint2:", [](Way* self, SEL, Point p, Point a, Point b) { self->path.curve(from_here(self, a), from_here(self, b), from_here(self, p)); });
    c.on("closePath", [](Way* self, SEL) { self->path.close(); });
    c.on("removeAllPoints", [](Way* self, SEL) { self->path.clear(); });
    c.on("appendBezierPathWithRect:", [](Way* self, SEL, Rect r) { self->path.box(r); });
    c.on("appendBezierPathWithOvalInRect:", [](Way* self, SEL, Rect r) { self->path.oval(r); });
    c.on("appendBezierPathWithRoundedRect:xRadius:yRadius:", [](Way* self, SEL, Rect r, f64 x, f64 y) { self->path.round_box(r, x, y); });
    c.on("appendBezierPathWithPoints:count:", [](Way* self, SEL, const Point* p, i64 n) {
        for (i64 i = 0; i < n; ++i) self->path.line(p[i]);
    });
    c.on("appendBezierPath:", [](Way* self, SEL, Way* o) { self->path.add(o->path, Matrix{}); });
    static constexpr auto arc = [](Way* w, Point at, f64 r, f64 from, f64 to, bool clockwise) {
        if (!clockwise)
            while (to < from) to += 360;
        else
            while (to > from) to -= 360;
        w->path.arc(at, r, r, from * 0.017453292519943295, to * 0.017453292519943295, true);
    };
    c.on("appendBezierPathWithArcWithCenter:radius:startAngle:endAngle:clockwise:", [](Way* self, SEL, Point at, f64 r, f64 from, f64 to, bool clockwise) { arc(self, at, r, from, to, clockwise); });
    c.on("appendBezierPathWithArcWithCenter:radius:startAngle:endAngle:", [](Way* self, SEL, Point at, f64 r, f64 from, f64 to) { arc(self, at, r, from, to, false); });
    c.on("transformUsingAffineTransform:", [](Way* self, SEL, Transform* t) {
        for (draw::Step& s : self->path.steps)
            for (Point& p : s.p) p = t->m.on(p);
    });
    c.on("fill", [](Way* self, SEL) {
        if (Context* g = now_drawing()) fill_path(g, self->path, g->now.m, self->even_odd, g->now.fill);
    });
    c.on("stroke", [](Way* self, SEL) {
        if (Context* g = now_drawing()) stroke_path(g, self->path, g->now.m, self->pen, g->now.m.scale(), g->now.line);
    });
    c.on("addClip", [](Way* self, SEL) {
        if (Context* g = now_drawing()) clip_path(g, self->path, g->now.m, self->even_odd);
    });
    c.on("setClip", [](Way* self, SEL) {
        if (Context* g = now_drawing()) clip_path(g, self->path, g->now.m, self->even_odd);
    });
    c.on("lineWidth", [](Way* self, SEL) -> f64 { return self->pen.width; });
    c.on("setLineWidth:", [](Way* self, SEL, f64 v) { self->pen.width = v; });
    c.on("miterLimit", [](Way* self, SEL) -> f64 { return self->pen.miter; });
    c.on("flatness", [](Way*, SEL) -> f64 { return 0.6; });
    c.on("bezierPathByReversingPath", [](Way* self, SEL) -> id {
        Way* w = static_cast<Way*>(send(self, SEL_("copy")));
        w->path.clear();
        const auto& from = self->path.steps;
        for (u32 end = from.count; end;) {
            u32 first = end - 1;
            while (first && from[first].go != draw::Go::Start) --first;
            const bool closed = from[end - 1].go == draw::Go::Close;
            const u32 last = end - 1 - closed;
            w->path.start(draw::Path::end_of(from[last]));
            for (u32 i = last; i > first; --i) {
                const draw::Step& s = from[i];
                const Point to = draw::Path::end_of(from[i - 1]);
                if (s.go == draw::Go::Curve) w->path.curve(s.p[1], s.p[0], to);
                else if (s.go == draw::Go::Bend) w->path.bend(s.p[0], to);
                else w->path.line(to);
            }
            if (closed) w->path.close();
            end = first;
        }
        return autorelease(w);
    });
    c.on("setMiterLimit:", [](Way* self, SEL, f64 v) { self->pen.miter = v; });
    c.on("setFlatness:", [](Way*, SEL, f64) {});
    c.on("lineCapStyle", [](Way* self, SEL) -> u64 { return static_cast<u64>(self->pen.cap); });
    c.on("setLineCapStyle:", [](Way* self, SEL, u64 v) { self->pen.cap = static_cast<draw::Cap>(least<u64>(v, 2)); });
    c.on("lineJoinStyle", [](Way* self, SEL) -> u64 { return static_cast<u64>(self->pen.join); });
    c.on("setLineJoinStyle:", [](Way* self, SEL, u64 v) { self->pen.join = static_cast<draw::Join>(least<u64>(v, 2)); });
    c.on("windingRule", [](Way* self, SEL) -> u64 { return self->even_odd; });
    c.on("setWindingRule:", [](Way* self, SEL, u64 v) { self->even_odd = v == 1; });
    c.on("setLineDash:count:phase:", [](Way* self, SEL, const f64* at, i64 n, f64 phase) {
        self->pen.dashes = static_cast<u32>(least<i64>(n, draw::MOST_DASHES));
        for (u32 i = 0; i < self->pen.dashes; ++i) self->pen.dash[i] = at[i];
        self->pen.phase = phase;
    });
    c.on("isEmpty", [](Way* self, SEL) { return self->path.steps.count == 0; });
    c.on("elementCount", [](Way* self, SEL) -> i64 { return self->path.steps.count; });
    c.on("elementAtIndex:associatedPoints:", [](Way* self, SEL, i64 i, Point* to) -> u64 {
        const draw::Step& s = self->path.steps[static_cast<u32>(i)];
        if (s.go == draw::Go::Close) return 3;
        const u32 n = s.go == draw::Go::Curve ? 3 : s.go == draw::Go::Bend ? 2 : 1;
        for (u32 k = 0; to && k < n; ++k) to[k] = s.p[k];
        return s.go == draw::Go::Start ? 0 : s.go == draw::Go::Line ? 1 : s.go == draw::Go::Curve ? 2 : 4;
    });
    c.on("currentPoint", [](Way* self, SEL) -> Point {
        Point p{};
        if (!self->path.here(&p)) raise("NSGenericException", "No current point for line");
        return p;
    });
    c.on("bounds", [](Way* self, SEL) -> Rect {
        Rect r;
        (void)self->path.bounds(&r, false);
        return r;
    });
    c.on("controlPointBounds", [](Way* self, SEL) -> Rect {
        Rect r;
        (void)self->path.bounds(&r, true);
        return r;
    });
    c.on("containsPoint:", [](Way* self, SEL, Point p) {
        draw::Brief<draw::Trail> t;
        t.follow(self->path, Matrix{ 16, 0, 0, 16, 8 - p.x * 16, 8 - p.y * 16 });
        draw::Mask m;
        if (!draw::cover_of(t, { 0, 0, 16, 16 }, self->even_odd, &m)) return false;
        const bool in = m.x <= 7 && m.y <= 7 && m.x + m.w > 7 && m.y + m.h > 7 && m.cover[(7 - m.y) * m.w + 7 - m.x] > 127;
        free(m.cover);
        return in;
    });
    c.on("copyWithZone:", [](Way* self, SEL, void*) -> id {
        Way* w = new_way();
        w->path.steps.copy(self->path.steps);
        w->pen = self->pen;
        w->even_odd = self->even_odd;
        return w;
    });
    c.on("CGPath", [](Way* self, SEL) -> id {
        Way* w = later(new_way(CGPathKind));
        w->path.steps.copy(self->path.steps);
        return w;
    });
}

MACH_FILL(NSShadow) {
    c.gone([](Shadow* s) { release(s->color); });
    c.on("setShadowOffset:", [](Shadow* self, SEL, Size s) { self->away = s; });
    c.on("setShadowBlurRadius:", [](Shadow* self, SEL, f64 v) { self->blur = v; });
    c.on("setShadowColor:", [](Shadow* self, SEL, id v) { assign(self->color, v); });
    c.on("set", [](Shadow*, SEL) {});
}

MACH_FILL(NSGradient) {
    c.gone([](Shade* s) { s->stops.drop(); });
    static constexpr auto fill = [](Shade* s, const Array* colors, const f64* at) {
        for (u64 i = 0; i < colors->count; ++i) s->stops.push({ static_cast<f32>(at ? at[i] : colors->count > 1 ? static_cast<f64>(i) / static_cast<f64>(colors->count - 1) : 0), static_cast<Color*>(colors->at[i])->c });
    };
    c.on("initWithStartingColor:endingColor:", [](Shade* self, SEL, Color* a, Color* b) -> id {
        self->stops.push({ 0, a->c });
        self->stops.push({ 1, b->c });
        return self;
    });
    c.on("initWithColors:", [](Shade* self, SEL, Array* all) -> id {
        fill(self, all, nullptr);
        return self;
    });
    c.on("initWithColors:atLocations:colorSpace:", [](Shade* self, SEL, Array* all, const f64* at, id) -> id {
        fill(self, all, at);
        return self;
    });
    static constexpr auto across = [](Shade* s, Rect r, f64 angle) {
        Context* g = now_drawing();
        if (!g || r.w <= 0 || r.h <= 0) return;
        const f64 a = angle * 0.017453292519943295, x = cos(a), y = sin(a), half = (fabs(x) * r.w + fabs(y) * r.h) / 2;
        const Point m{ r.x + r.w / 2, r.y + r.h / 2 };
        fill_shade(g, s, { m.x - x * half, m.y - y * half }, { m.x + x * half, m.y + y * half }, 3);
    };
    c.on("drawInRect:angle:", [](Shade* self, SEL, Rect r, f64 angle) {
        Context* g = now_drawing();
        if (!g) return;
        const Saved kept(g);
        clip_box(g, r);
        across(self, r, angle);
    });
    c.on("drawInBezierPath:angle:", [](Shade* self, SEL, Way* w, f64 angle) {
        Context* g = now_drawing();
        if (!g) return;
        const Saved kept(g);
        clip_path(g, w->path, g->now.m, w->even_odd);
        Rect r;
        if (w->path.bounds(&r, false)) across(self, r, angle);
    });
    c.on("drawFromPoint:toPoint:options:", [](Shade* self, SEL, Point a, Point b, u64 how) {
        if (Context* g = now_drawing()) fill_shade(g, self, a, b, static_cast<u32>(how));
    });
    c.on("drawFromCenter:radius:toCenter:radius:options:", [](Shade* self, SEL, Point a, f64 ra, Point b, f64 rb, u64 how) {
        if (Context* g = now_drawing()) fill_rings(g, self, a, ra, b, rb, static_cast<u32>(how));
    });
    c.on("interpolatedColorAtLocation:", [](Shade* self, SEL, f64 at) -> id { return new_color(draw::between(self->stops, at)); });
}

inline void same_habits(Paragraph* to, const Paragraph* from) {
    const Class kind = to->isa;
    *to = *from;
    to->isa = kind;
}
MACH_FILL(NSParagraphStyle) {
    c.at("defaultParagraphStyle", [](Class, SEL) -> id {
        Paragraph* p = later(make<Paragraph>(NSParagraphStyle));
        p->align = 4;
        return p;
    });
    c.on("init", [](Paragraph* self, SEL) -> id {
        self->align = 4;
        return self;
    });
    c.on("copyWithZone:", [](Paragraph* self, SEL, void*) -> id {
        Paragraph* p = make<Paragraph>(NSParagraphStyle);
        same_habits(p, self);
        return p;
    });
    c.on("mutableCopyWithZone:", [](Paragraph* self, SEL, void*) -> id {
        Paragraph* p = make<Paragraph>(NSMutableParagraphStyle);
        same_habits(p, self);
        return p;
    });
    c.on("alignment", [](Paragraph* self, SEL) -> i64 { return self->align; });
    c.on("lineBreakMode", [](Paragraph* self, SEL) -> i64 { return self->breaks; });
    c.on("lineSpacing", [](Paragraph* self, SEL) -> f64 { return self->spacing; });
    c.on("paragraphSpacing", [](Paragraph* self, SEL) -> f64 { return self->after; });
    c.on("headIndent", [](Paragraph* self, SEL) -> f64 { return self->head; });
    c.on("firstLineHeadIndent", [](Paragraph* self, SEL) -> f64 { return self->first; });
}
MACH_FILL(NSMutableParagraphStyle) {
    c.on("setAlignment:", [](Paragraph* self, SEL, i64 v) { self->align = v; });
    c.on("setLineBreakMode:", [](Paragraph* self, SEL, i64 v) { self->breaks = v; });
    c.on("setLineSpacing:", [](Paragraph* self, SEL, f64 v) { self->spacing = v; });
    c.on("setParagraphSpacing:", [](Paragraph* self, SEL, f64 v) { self->after = v; });
    c.on("setParagraphSpacingBefore:", [](Paragraph* self, SEL, f64 v) { self->before = v; });
    c.on("setHeadIndent:", [](Paragraph* self, SEL, f64 v) { self->head = v; });
    c.on("setTailIndent:", [](Paragraph* self, SEL, f64 v) { self->tail = v; });
    c.on("setFirstLineHeadIndent:", [](Paragraph* self, SEL, f64 v) { self->first = v; });
    c.on("setMinimumLineHeight:", [](Paragraph* self, SEL, f64 v) { self->least_line = v; });
    c.on("setMaximumLineHeight:", [](Paragraph* self, SEL, f64 v) { self->most_line = v; });
    c.on("setLineHeightMultiple:", [](Paragraph* self, SEL, f64 v) { self->multiple = v; });
    c.on("setTabStops:", [](Paragraph*, SEL, id) {});
    c.on("setParagraphStyle:", [](Paragraph* self, SEL, Paragraph* o) { same_habits(self, o); });
}

/// How one stretch of text looks.
struct TextLook {
    Font* font;
    Colour ink;
    const Color* back;
    bool under, through;
    const Paragraph* paragraph;
    f64 kern, raise;
};
inline TextLook look_of(const Dict* d) {
    TextLook l{ nullptr, draw::colour(0), nullptr, false, false, nullptr, 0, 0 };
    if (d) {
        each(d, [&](id k, id v) {
            if (!is_text(k)) return;
            const Str* n = static_cast<Str*>(k);
            if (same(n, "NSFont") && is_a(v, NSFont)) l.font = static_cast<Font*>(v);
            else if (same(n, "NSColor") && is_a(v, NSColor)) l.ink = static_cast<Color*>(v)->c;
            else if (same(n, "NSBackgroundColor") && is_a(v, NSColor)) l.back = static_cast<Color*>(v);
            else if (same(n, "NSUnderline")) l.under = send<i64>(v, SEL_("integerValue")) != 0;
            else if (same(n, "NSStrikethrough")) l.through = send<i64>(v, SEL_("integerValue")) != 0;
            else if (same(n, "NSKern")) l.kern = send<f64>(v, SEL_("doubleValue"));
            else if (same(n, "NSBaselineOffset")) l.raise = send<f64>(v, SEL_("doubleValue"));
            else if (same(n, "NSParagraphStyle") && is_a(v, NSParagraphStyle)) l.paragraph = static_cast<Paragraph*>(v);
        });
    }
    if (!l.font) l.font = new_font(text("Helvetica"), 12, false, false, false);
    return l;
}

struct TextLine {
    u64 at, count, shown;
    f64 x, y, w, up, down;
    bool cut;
};
struct TextRun {
    u64 at, count;
    TextLook look;
    Heights tall;
};
/// Text broken into lines. Every stretch keeps how it looks, every line where it lies.
struct Layout {
    List<TextRun> runs;
    List<TextLine> lines;
    draw::List<f32> wide;
    f64 w = 0, h = 0;

    void drop() {
        runs.drop();
        lines.drop();
        wide.drop();
        w = h = 0;
    }
    const TextRun& run_at(u64 i) const {
        u64 low = 0, high = runs.count;
        while (low + 1 < high) {
            const u64 middle = (low + high) / 2;
            if (runs[middle].at <= i) low = middle;
            else high = middle;
        }
        return runs[low];
    }
    static bool ends_line(u32 u) { return u == '\n' || u == '\r' || u == 0x2028 || u == 0x2029; }

    void set(const Str* s, const List<Run>& styles, f64 room, const Dict* usual, i64 forced_break = -1) {
        drop();
        u64 at = 0;
        for (const Run& r : styles) {
            runs.push({ at, r.count, look_of(r.facts && r.facts->count ? r.facts : usual), {} });
            at += r.count;
        }
        if (!runs.count) runs.push({ 0, 0, look_of(usual), {} });
        for (TextRun& r : runs) r.tall = heights_of(r.look.font);
        wide.reserve(static_cast<u32>(s->count + 1));
        for (const TextRun& r : runs)
            for (u64 i = r.at; i < r.at + r.count;) {
                u64 used = 1;
                const u32 letter = letter_at(s, i, &used);
                f64 v = letter < 32 || ends_line(letter) ? 0 : advance_of(r.look.font, letter) + r.look.kern;
                for (u64 k = 0; k < used; ++k) {
                    wide.push(static_cast<f32>(v));
                    v = 0;
                }
                i += used;
            }
        f64 y = 0;
        for (u64 from = 0;;) {
            const Paragraph* p = runs.count ? run_at(from < s->count ? from : s->count ? s->count - 1 : 0).look.paragraph : nullptr;
            const i64 how = forced_break >= 0 ? forced_break : p ? p->breaks : 0;
            const bool first = from == 0 || ends_line(unit(s, from - 1));
            const f64 lead = p ? (first ? p->first : p->head) : 0, tail = p && p->tail > 0 ? p->tail : room + (p ? p->tail : 0), most_wide = tail - lead;
            f64 x = 0, at_break = 0, up = 0, down = 0;
            u64 i = from, last_break = from;
            bool ended = false;
            const TextRun* r = nullptr;
            for (; i < s->count; ++i) {
                if (!r || i >= r->at + r->count) {
                    r = &run_at(i);
                    up = most(up, r->tall.up + most(r->look.raise, 0.0));
                    down = most(down, r->tall.down + most(-r->look.raise, 0.0));
                }
                const u32 u = unit(s, i);
                if (ends_line(u)) {
                    ended = true;
                    break;
                }
                if (u == '\t') wide[static_cast<u32>(i)] = static_cast<f32>(28 * (floor(x / 28 + 1e-6) + 1) - x);
                const f64 v = static_cast<f64>(wide[static_cast<u32>(i)]);
                if (how <= 1 && x + v > most_wide + 0.001 && u != ' ' && u != '\t' && i > from) break;
                x += v;
                if (u == ' ' || u == '\t' || u == '-') {
                    last_break = i + 1;
                    at_break = x;
                }
            }
            TextLine l{ from, 0, 0, 0, y, 0, up, down, false };
            if (ended) {
                l.shown = i - from;
                l.count = l.shown + (unit(s, i) == '\r' && i + 1 < s->count && unit(s, i + 1) == '\n' ? 2 : 1);
                l.w = x;
            } else if (i == s->count) {
                l.shown = l.count = i - from;
                l.w = x;
            } else {
                const bool word = how == 0 && last_break > from;
                l.count = l.shown = (word ? last_break : i) - from;
                l.w = word ? at_break : x;
                while (word && l.shown && unit(s, from + l.shown - 1) == ' ') l.w -= static_cast<f64>(wide[static_cast<u32>(from + --l.shown)]);
            }
            if (!r) {
                const TextRun& near = run_at(s->count ? s->count - 1 : 0);
                l.up = near.tall.up;
                l.down = near.tall.down;
            }
            if (how >= 3 && l.w > most_wide + 0.001) {
                l.cut = true;
                l.w = most_wide;
            }
            if (p) {
                const f64 tall = l.up + l.down, want = most(tall * (p->multiple > 0 ? p->multiple : 1), p->least_line), held = p->most_line > 0 ? least(want, p->most_line) : want;
                l.up += held - tall;
                if (first && from) {
                    y += p->before;
                    l.y = y;
                }
            }
            l.x = lead;
            const i64 align = p ? p->align : 4;
            if (room < 1e6 && (align == 1 || align == 2)) l.x += most(most_wide - l.w, 0.0) * (align == 1 ? 1 : 0.5);
            lines.push(l);
            w = most(w, l.x + l.w);
            y += l.up + l.down + (p ? p->spacing + (ended ? p->after : 0) : 0);
            from += l.count;
            if (from >= s->count && !ended) break;
            if (from >= s->count) {
                const TextRun& near = run_at(s->count - 1);
                lines.push({ from, 0, 0, p ? p->first : 0, y, 0, near.tall.up, near.tall.down, false });
                y += near.tall.up + near.tall.down;
                break;
            }
        }
        h = y;
    }
    f64 left_of(const TextLine& l, u64 i) const {
        f64 x = l.x;
        for (u64 k = l.at; k < i && k < l.at + l.count; ++k) x += static_cast<f64>(wide[static_cast<u32>(k)]);
        return x;
    }
    u64 line_of(u64 i) const {
        u64 low = 0, high = lines.count;
        while (low + 1 < high) {
            const u64 middle = (low + high) / 2;
            if (lines[middle].at <= i) low = middle;
            else high = middle;
        }
        return low;
    }
    u64 index_at(Point p) const {
        if (!lines.count) return 0;
        u64 n = 0;
        while (n + 1 < lines.count && p.y >= lines[n + 1].y) ++n;
        const TextLine& l = lines[n];
        f64 x = l.x;
        for (u64 k = l.at; k < l.at + l.shown; ++k) {
            const f64 v = static_cast<f64>(wide[static_cast<u32>(k)]);
            if (p.x < x + v / 2) return k;
            x += v;
        }
        return l.at + l.shown;
    }
    /// Draws with the top left corner at a point. Goes down the page whichever way the context counts.
    void draw(Context* g, const Str* s, Point at, f64 y_from, f64 y_to, const Colour* ink = nullptr) const {
        const f64 way = g->flipped ? 1 : -1;
        for (const TextLine& l : lines) {
            if (l.y + l.up + l.down < y_from) continue;
            if (l.y > y_to) break;
            f64 x = l.x;
            f64 room = l.cut ? l.w - advance_of(run_at(l.at).look.font, 0x2026) : 1e18;
            const f64 base = l.y + l.up;
            for (u64 i = l.at; i < l.at + l.shown;) {
                const TextRun& r = run_at(i);
                const u64 stop = least(r.at + r.count, l.at + l.shown);
                u16 part[256];
                u64 n = 0;
                f64 long_ = 0;
                bool tab = false;
                while (i < stop && n < 256 && !tab) {
                    const f64 v = static_cast<f64>(wide[static_cast<u32>(i)]);
                    if (v > room) break;
                    tab = unit(s, i) == '\t';
                    if (!tab) part[n++] = unit(s, i);
                    long_ += v;
                    room -= v;
                    ++i;
                    if (r.look.kern != 0) break;
                }
                const f64 y = base - r.look.raise;
                const auto bar = [&](f64 from, f64 tall, const Colour& c) { fill_box(g, { at.x + x, at.y + way * from + (g->flipped ? 0 : -tall), long_, tall }, c); };
                const Colour c = ink ? *ink : r.look.ink;
                if (r.look.back) bar(l.y, l.up + l.down, r.look.back->c);
                if (n) (void)draw_letters(g, r.look.font, part, n, { at.x + x, at.y + way * y }, c);
                const f64 thick = most(1 / g_scale, floor(r.look.font->size / 14 * g_scale) / g_scale);
                if (r.look.under) bar(y + thick, thick, c);
                if (r.look.through) bar(y - r.tall.x / 2, thick, c);
                x += long_;
                if (!n && !tab) {
                    const u16 dots = 0x2026;
                    (void)draw_letters(g, r.look.font, &dots, 1, { at.x + x, at.y + way * y }, c);
                    break;
                }
            }
        }
    }
};
struct TextJob {
    Layout l;
    const Str* s;
    TextJob(const Styled* t, f64 room, i64 how = -1) : s(t->text) { l.set(t->text, t->runs, room, nullptr, how); }
    TextJob(const Str* t, const Dict* facts, f64 room, i64 how = -1) : s(t) {
        List<Run> one{};
        if (t->count) one.push({ t->count, const_cast<Dict*>(facts) });
        l.set(t, one, room, facts, how);
        one.drop();
    }
    ~TextJob() { l.drop(); }
    TextJob(const TextJob&) = delete;
    TextJob& operator=(const TextJob&) = delete;
    Size size() const { return { ceil(l.w * g_scale) / g_scale, l.h }; }
    void at(Point p) const {
        Context* g = now_drawing();
        if (g) l.draw(g, s, { p.x, g->flipped ? p.y : p.y + l.h }, 0, 1e18);
    }
    void in(Rect r) const {
        Context* g = now_drawing();
        if (!g) return;
        const Saved kept(g);
        clip_box(g, r);
        l.draw(g, s, { r.x, g->flipped ? r.y : r.y + r.h }, 0, r.h);
    }
};
inline Dict* facts_for(Font* f, const Colour& c, i64 align = 4, i64 breaks = 0) {
    Dict* d = later(new_dict());
    put(d, "NSFont", f);
    put(d, "NSColor", new_color(c));
    if (align != 4 || breaks) {
        Paragraph* p = later(make<Paragraph>(NSMutableParagraphStyle));
        p->align = align;
        p->breaks = breaks;
        put(d, "NSParagraphStyle", p);
    }
    return d;
}
/// One line of text in a box, in the middle from top to bottom.
inline void draw_label(const Str* s, const Rect& r, Font* f, const Colour& c, i64 align = 0, i64 breaks = 4) {
    Context* g = now_drawing();
    if (!s || !g) return;
    const TextJob t(s, facts_for(f, c, align, breaks), r.w);
    const Saved kept(g);
    clip_box(g, r);
    const f64 top = floor((r.h - t.l.h) / 2 * g_scale) / g_scale;
    t.l.draw(g, s, { r.x, g->flipped ? r.y + top : r.y + r.h - top }, 0, 1e18);
}
inline f64 label_width(const Str* s, Font* f) { return s ? TextJob(s, facts_for(f, Colour{}), 1e9).size().w : 0; }

inline void add_text_drawing() {
    (void)info_of(&NSString.plain);
    (void)info_of(&NSAttributedString.plain);
    Adder s{ NSString }, a{ NSAttributedString };
    s.on("sizeWithAttributes:", [](Str* self, SEL, Dict* d) -> Size { return TextJob(self, d, 1e9).size(); });
    s.on("drawAtPoint:withAttributes:", [](Str* self, SEL, Point p, Dict* d) { TextJob(self, d, 1e9).at(p); });
    s.on("drawInRect:withAttributes:", [](Str* self, SEL, Rect r, Dict* d) { TextJob(self, d, r.w).in(r); });
    s.on("drawWithRect:options:attributes:", [](Str* self, SEL, Rect r, u64, Dict* d) { TextJob(self, d, r.w).in(r); });
    s.on("drawWithRect:options:attributes:context:", [](Str* self, SEL, Rect r, u64, Dict* d, id) { TextJob(self, d, r.w).in(r); });
    static constexpr auto bounds = [](const TextJob& t) -> Rect {
        const Size z = t.size();
        return { 0, 0, z.w, z.h };
    };
    s.on("boundingRectWithSize:options:attributes:", [](Str* self, SEL, Size z, u64, Dict* d) -> Rect { return bounds(TextJob(self, d, z.w > 0 ? z.w : 1e9)); });
    s.on("boundingRectWithSize:options:attributes:context:", [](Str* self, SEL, Size z, u64, Dict* d, id) -> Rect { return bounds(TextJob(self, d, z.w > 0 ? z.w : 1e9)); });
    a.on("size", [](Styled* self, SEL) -> Size { return TextJob(self, 1e9).size(); });
    a.on("drawAtPoint:", [](Styled* self, SEL, Point p) { TextJob(self, 1e9).at(p); });
    a.on("drawInRect:", [](Styled* self, SEL, Rect r) { TextJob(self, r.w).in(r); });
    a.on("drawWithRect:options:", [](Styled* self, SEL, Rect r, u64) { TextJob(self, r.w).in(r); });
    a.on("boundingRectWithSize:options:", [](Styled* self, SEL, Size z, u64) -> Rect { return bounds(TextJob(self, z.w > 0 ? z.w : 1e9)); });
    a.on("boundingRectWithSize:options:context:", [](Styled* self, SEL, Size z, u64, id) -> Rect { return bounds(TextJob(self, z.w > 0 ? z.w : 1e9)); });
}

}
