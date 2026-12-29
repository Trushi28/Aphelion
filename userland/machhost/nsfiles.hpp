#pragma once
#include "nsworld.hpp"

namespace mach::oc {

struct Settings : Object {
    Dict* values;
    Dict* first;
    Str* path;
    bool changed;
};
struct Bundle : Object {
    Str* path;
    Str* inside;
    Dict* info;
    bool folder;
};
struct FileHandle : Object {
    i32 fd;
    bool closes;
};
struct Scanner : Object {
    Str* text;
    u64 at;
    CharacterSet* skips;
};
struct Undo : Object {
    Array* back;
    Array* forth;
    Array* group;
    Object* target;
    Str* name;
    i64 deep;
    bool undoing, redoing, off, waits;
};
struct Finder : Object {
    Array* paths;
    Str* root;
    u64 at;
};

MACH_KIND(NSPropertyListSerialization, NSObject, NsObject)
MACH_KIND(NSJSONSerialization, NSObject, NsObject)
MACH_KIND(NSUserDefaults, NSObject, Settings)
MACH_KIND(NSFileManager, NSObject, NsObject)
MACH_KIND(NSDirectoryEnumerator, NSEnumerator, Walker)
MACH_KIND(NSBundle, NSObject, Bundle)
MACH_KIND(NSProcessInfo, NSObject, NsObject)
MACH_KIND(NSFileHandle, NSObject, FileHandle)
MACH_KIND(NSScanner, NSObject, Scanner)
MACH_KIND(NSUndoManager, NSObject, Undo)

/// Property lists, as text between tags.
inline void write_tagged(Str* to, id o, u64 deep) {
    const auto tabs = [&](u64 n) {
        for (u64 i = 0; i < n; ++i) append(to, text("\t"));
    };
    const auto plain = [&](const Str* s) {
        for (u64 i = 0; i < s->count; ++i) {
            const u16 u = unit(s, i);
            if (u == '&') append(to, text("&amp;"));
            else if (u == '<') append(to, text("&lt;"));
            else if (u == '>') append(to, text("&gt;"));
            else splice(to, to->count, 0, &u, 1);
        }
    };
    tabs(deep);
    if (is_text(o)) {
        append(to, text("<string>"));
        plain(static_cast<Str*>(o));
        append(to, text("</string>\n"));
    } else if (is_a(o, NumberTrue)) append(to, text(static_cast<Number*>(o)->whole ? "<true/>\n" : "<false/>\n"));
    else if (is_a(o, NSNumber)) {
        const bool real = is_real(type_of(static_cast<Number*>(o)));
        append(to, text_of("<%s>%s</%s>\n", real ? "real" : "integer", bytes_of(number_text(static_cast<Number*>(o))), real ? "real" : "integer"));
    } else if (is_a(o, NSDate)) {
        Tm t{};
        date_parts(static_cast<Date*>(o)->at, false, &t);
        append(to, text_of("<date>%04d-%02d-%02dT%02d:%02d:%02dZ</date>\n", t.year + 1900, t.mon + 1, t.mday, t.hour, t.min, t.sec));
    } else if (is_a(o, NSData)) {
        static constexpr char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const Data* d = static_cast<Data*>(o);
        append(to, text("<data>"));
        for (u64 i = 0; i < d->count; i += 3) {
            const u32 v = d->at[i] << 16 | (i + 1 < d->count ? d->at[i + 1] << 8 : 0) | (i + 2 < d->count ? d->at[i + 2] : 0);
            const char four[5] = { LETTERS[v >> 18], LETTERS[v >> 12 & 63], i + 1 < d->count ? LETTERS[v >> 6 & 63] : '=', i + 2 < d->count ? LETTERS[v & 63] : '=', 0 };
            append(to, text(four));
        }
        append(to, text("</data>\n"));
    } else if (is_a(o, NSArray)) {
        const Array* a = static_cast<Array*>(o);
        append(to, text(a->count ? "<array>\n" : "<array/>\n"));
        for (u64 i = 0; i < a->count; ++i) write_tagged(to, a->at[i], deep + 1);
        if (!a->count) return;
        tabs(deep);
        append(to, text("</array>\n"));
    } else if (is_a(o, NSDictionary)) {
        Array* keys = keys_of(static_cast<Dict*>(o));
        append(to, text(keys->count ? "<dict>\n" : "<dict/>\n"));
        sort(keys->at, keys->count, [](id a, id b) { return is_text(a) && is_text(b) ? compare(static_cast<Str*>(a), static_cast<Str*>(b), 0) : 0; });
        for (u64 i = 0; i < keys->count; ++i) {
            tabs(deep + 1);
            append(to, text("<key>"));
            plain(reinterpret_cast<Str*>(description_of(keys->at[i])));
            append(to, text("</key>\n"));
            write_tagged(to, value_of(static_cast<Dict*>(o), keys->at[i]), deep + 1);
        }
        if (!keys->count) return;
        tabs(deep);
        append(to, text("</dict>\n"));
    } else raise("NSInvalidArgumentException", "Property list invalid: %s", class_name(o));
}
inline Str* tagged(id o) {
    Str* s = later(new_text(NSMutableString, 256));
    append(s, text("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\">\n"));
    write_tagged(s, o, 0);
    append(s, text("</plist>\n"));
    return s;
}

struct TagReader {
    const char* at;
    const char* end;
    u32 deep = 0;

    bool find(const char* what, const char** where) const {
        const u64 n = strlen(what);
        for (const char* p = at; p + n <= end; ++p)
            if (memcmp(p, what, n) == 0) {
                *where = p;
                return true;
            }
        return false;
    }
    bool tag(char* name, bool* closed) {
        for (;;) {
            while (at < end && *at != '<') ++at;
            if (at >= end) return false;
            if (end - at > 3 && memcmp(at, "<!--", 4) == 0) {
                const char* to;
                if (!find("-->", &to)) return false;
                at = to + 3;
                continue;
            }
            const char* to;
            if (!find(">", &to)) return false;
            const char* from = at + 1;
            at = to + 1;
            if (*from == '?' || *from == '!') continue;
            u64 n = 0;
            while (from < to && n < 15 && *from != ' ' && (*from != '/' || !n)) name[n++] = *from++;
            name[n] = 0;
            *closed = to[-1] == '/';
            return true;
        }
    }
    Str* words(const char* ends) {
        char mark[24];
        snprintf(mark, sizeof(mark), "</%s>", ends);
        const char* to;
        if (!find(mark, &to)) return nullptr;
        List<char> list{};
        for (; at < to; ++at) {
            static constexpr struct {
                const char* name;
                char is;
            } NAMES[] = { { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
            bool named = false;
            for (const auto& n : NAMES) {
                const u64 k = strlen(n.name);
                if (static_cast<u64>(to - at) < k || memcmp(at, n.name, k) != 0) continue;
                list.push(n.is);
                at += k - 1;
                named = true;
                break;
            }
            if (!named) list.push(*at);
        }
        at = to + strlen(mark);
        Str* s = later(read_utf8(list.at, list.count, false));
        list.drop();
        return s;
    }
    id value(const char* name, bool closed) {
        if (strcmp(name, "true") == 0) return truth(true);
        if (strcmp(name, "false") == 0) return truth(false);
        if (strcmp(name, "dict") == 0 || strcmp(name, "array") == 0) {
            const bool pairs = *name == 'd';
            Dict* d = pairs ? later(new_dict()) : nullptr;
            Array* a = pairs ? nullptr : later(new_list());
            if (closed) return pairs ? static_cast<id>(d) : a;
            if (++deep > 128) return nullptr;
            for (;;) {
                char next[16];
                bool shut;
                if (!tag(next, &shut)) return nullptr;
                if (*next == '/') break;
                Str* key = nullptr;
                if (pairs) {
                    if (strcmp(next, "key") != 0) return nullptr;
                    key = shut ? text("") : words("key");
                    if (!key || !tag(next, &shut)) return nullptr;
                }
                const id v = value(next, shut);
                if (!v) return nullptr;
                pairs ? put(d, key, v) : put(a, v);
            }
            --deep;
            return pairs ? static_cast<id>(d) : a;
        }
        char kept[16];
        strlcpy(kept, name, sizeof(kept));
        Str* s = closed ? text("") : words(kept);
        if (!s) return nullptr;
        if (strcmp(kept, "string") == 0) return s;
        if (strcmp(kept, "integer") == 0) return number(whole_in(s, -0x7FFFFFFFFFFFFFFFll - 1, 0x7FFFFFFFFFFFFFFFll));
        if (strcmp(kept, "real") == 0) return number(number_in(s));
        if (strcmp(kept, "date") == 0) {
            Tm t{};
            if (sscanf(bytes_of(s), "%d-%d-%dT%d:%d:%d", &t.year, &t.mon, &t.mday, &t.hour, &t.min, &t.sec) != 6) return nullptr;
            t.year -= 1900;
            --t.mon;
            return later(new_date(static_cast<f64>(timegm(&t) - 978307200)));
        }
        if (strcmp(kept, "data") == 0) {
            Data* d = later(new_data(nullptr, 0, NSMutableData, s->count));
            u32 v = 0, bits = 0;
            for (u64 i = 0; i < s->count; ++i) {
                const u32 u = unit(s, i);
                const i32 six = u >= 'A' && u <= 'Z' ? static_cast<i32>(u - 'A') : u >= 'a' && u <= 'z' ? static_cast<i32>(u - 'a' + 26) : u >= '0' && u <= '9' ? static_cast<i32>(u - '0' + 52) : u == '+' ? 62 : u == '/' ? 63 : -1;
                if (six < 0) continue;
                v = v << 6 | static_cast<u32>(six);
                bits += 6;
                if (bits < 8) continue;
                bits -= 8;
                d->at[d->count++] = static_cast<u8>(v >> bits);
            }
            return d;
        }
        return nullptr;
    }
};

/// The same lists in their packed form, as most `Info.plist` files of real programs have them.
struct PackedReader {
    const u8* at;
    u64 bytes;
    u64 table = 0, count = 0, top = 0;
    u32 way = 0, mark = 0;
    u32 deep = 0;
    u32 budget = 200000;

    u64 whole(u64 from, u32 n) const {
        u64 v = 0;
        for (u32 i = 0; i < n && from + i < bytes; ++i) v = v << 8 | at[from + i];
        return v;
    }
    id open() {
        if (bytes < 40 || memcmp(at, "bplist0", 7) != 0) return nullptr;
        const u64 t = bytes - 32;
        way = at[t + 6];
        mark = at[t + 7];
        count = whole(t + 8, 8);
        top = whole(t + 16, 8);
        table = whole(t + 24, 8);
        if (!way || way > 8 || !mark || mark > 8 || table >= t || count > (t - table) / way || top >= count) return nullptr;
        return value(top);
    }
    id value(u64 i) {
        if (i >= count || deep > 128 || !budget--) return nullptr;
        u64 p = whole(table + i * way, way);
        if (p >= table) return nullptr;
        const u8 kind = at[p] >> 4, low = at[p] & 15;
        ++p;
        u64 n = low;
        if (low == 15 && kind >= 4) {
            const u32 size = 1u << (at[p] & 15);
            if (at[p] >> 4 != 1 || size > 8) return nullptr;
            n = whole(p + 1, size);
            p += 1 + size;
        }
        const auto fits = [&](u64 each) { return p <= table && n <= (table - p) / each; };
        switch (kind) {
            case 0: return low == 8 || low == 9 ? truth(low == 9) : nullptr;
            case 1: return low <= 4 ? number(static_cast<i64>(low == 4 ? whole(p + 8, 8) : whole(p, 1u << low))) : nullptr;
            case 2: case 3: {
                const u64 raw = whole(p, low == 2 ? 4 : 8);
                f64 v;
                if (low == 2) {
                    f32 half;
                    const u32 bits = static_cast<u32>(raw);
                    memcpy(&half, &bits, 4);
                    v = static_cast<f64>(half);
                } else memcpy(&v, &raw, 8);
                return kind == 2 ? number(v) : later(new_date(v));
            }
            case 4: return fits(1) ? later(new_data(at + p, n)) : nullptr;
            case 5: return fits(1) ? later(decoded(at + p, n, LATIN)) : nullptr;
            case 6: return fits(2) ? later(decoded(at + p, n * 2, UTF16_BE)) : nullptr;
            case 10: case 13: {
                const bool pairs = kind == 13;
                if (!fits(pairs ? 2ull * mark : mark)) return nullptr;
                Dict* d = pairs ? later(new_dict()) : nullptr;
                Array* a = pairs ? nullptr : later(new_list());
                ++deep;
                for (u64 k = 0; k < n; ++k) {
                    const id v = value(whole(p + (pairs ? n + k : k) * mark, mark));
                    const id key = pairs ? value(whole(p + k * mark, mark)) : nullptr;
                    if (!v || (pairs && !key)) return nullptr;
                    pairs ? put(d, key, v) : put(a, v);
                }
                --deep;
                return pairs ? static_cast<id>(d) : a;
            }
            default: return nullptr;
        }
    }
};

inline id read_list(const u8* at, u64 bytes) {
    if (bytes >= 8 && memcmp(at, "bplist0", 7) == 0) return PackedReader{ at, bytes }.open();
    TagReader r{ reinterpret_cast<const char*>(at), reinterpret_cast<const char*>(at) + bytes };
    char name[16];
    bool closed;
    if (!r.tag(name, &closed)) return nullptr;
    if (strcmp(name, "plist") == 0 && !r.tag(name, &closed)) return nullptr;
    return *name == '/' ? nullptr : r.value(name, closed);
}
inline id list_file(const Str* path) {
    List<u8> bytes{};
    i32 e;
    if (!path || !read_whole(bytes_of(path), &bytes, &e)) return nullptr;
    const id o = read_list(bytes.at, bytes.count);
    bytes.drop();
    return o;
}
inline bool save_list(id o, const Str* path) {
    PoolGuard pool;
    const char* s = bytes_of(tagged(o));
    i32 e;
    return path && write_whole(bytes_of(path), s, strlen(s), true, &e);
}

inline void add_files_to_lists(Adder& c, bool pairs) {
    c.at(pairs ? "dictionaryWithContentsOfFile:" : "arrayWithContentsOfFile:", [](Class c, SEL, Str* path) -> id {
        const id o = list_file(path);
        return o && is_a(o->isa, c->super == &NSObject.plain ? c : c->super) ? o : nullptr;
    });
    c.at(pairs ? "dictionaryWithContentsOfURL:" : "arrayWithContentsOfURL:", [](Class c, SEL, id url) -> id {
        const id o = list_file(path_of(url));
        return o && is_a(o->isa, c->super == &NSObject.plain ? c : c->super) ? o : nullptr;
    });
    c.on("writeToFile:atomically:", [](id self, SEL, Str* path, bool) { return save_list(self, path); });
    c.on("writeToURL:atomically:", [](id self, SEL, id url, bool) { return save_list(self, path_of(url)); });
}
inline void add_list_files() {
    (void)info_of(&NSArray.plain);
    (void)info_of(&NSDictionary.plain);
    Adder a{ NSArray }, d{ NSDictionary };
    add_files_to_lists(a, false);
    add_files_to_lists(d, true);
}

MACH_FILL(NSPropertyListSerialization) {
    c.at("dataWithPropertyList:format:options:error:", [](Class, SEL, id o, u64, u64, id* error) -> id {
        if (error) *error = nullptr;
        return later(encoded(tagged(o), UTF8, 0, tagged(o)->count, true));
    });
    c.at("propertyListWithData:options:format:error:", [](Class, SEL, Data* d, u64, u64* format, id* error) -> id {
        const id o = d ? read_list(d->at, d->count) : nullptr;
        if (format) *format = d && d->count > 7 && memcmp(d->at, "bplist0", 7) == 0 ? 200 : 100;
        if (error) *error = o ? nullptr : error_with("NSCocoaErrorDomain", 3840, "The data couldn’t be read because it isn’t in the correct format.");
        return o;
    });
}

inline void write_json(Str* to, id o, bool pretty, bool sorted, u64 deep) {
    const auto line = [&](u64 n) {
        if (!pretty) return;
        append(to, text("\n"));
        for (u64 i = 0; i < n; ++i) append(to, text("  "));
    };
    if (is_text(o)) {
        const Str* s = static_cast<Str*>(o);
        append(to, text("\""));
        for (u64 i = 0; i < s->count; ++i) {
            const u16 u = unit(s, i);
            if (u == '"' || u == '\\' || u == '/') append(to, text("\\"));
            if (u == '\n') append(to, text("\\n"));
            else if (u == '\t') append(to, text("\\t"));
            else if (u == '\r') append(to, text("\\r"));
            else if (u < 32) append(to, text_of("\\u%04x", u));
            else splice(to, to->count, 0, &u, 1);
        }
        append(to, text("\""));
    } else if (is_a(o, NumberTrue)) append(to, text(static_cast<Number*>(o)->whole ? "true" : "false"));
    else if (is_a(o, NSNumber)) append(to, number_text(static_cast<Number*>(o)));
    else if (o == null_object()) append(to, text("null"));
    else if (is_a(o, NSArray)) {
        const Array* a = static_cast<Array*>(o);
        append(to, text("["));
        for (u64 i = 0; i < a->count; ++i) {
            if (i) append(to, text(","));
            line(deep + 1);
            write_json(to, a->at[i], pretty, sorted, deep + 1);
        }
        if (a->count) line(deep);
        append(to, text("]"));
    } else if (is_a(o, NSDictionary)) {
        Array* keys = keys_of(static_cast<Dict*>(o));
        if (sorted) sort(keys->at, keys->count, [](id a, id b) { return compare(static_cast<Str*>(a), static_cast<Str*>(b), 0); });
        append(to, text("{"));
        for (u64 i = 0; i < keys->count; ++i) {
            if (i) append(to, text(","));
            line(deep + 1);
            write_json(to, keys->at[i], pretty, sorted, deep + 1);
            append(to, text(pretty ? " : " : ":"));
            write_json(to, value_of(static_cast<Dict*>(o), keys->at[i]), pretty, sorted, deep + 1);
        }
        if (keys->count) line(deep);
        append(to, text("}"));
    } else raise("NSInvalidArgumentException", "Invalid type in JSON write (%s)", class_name(o));
}
struct JsonReader {
    const Str* s;
    u64 at = 0;
    u32 deep = 0;

    u32 now() {
        while (at < s->count && (unit(s, at) == ' ' || (unit(s, at) >= 9 && unit(s, at) <= 13))) ++at;
        return at < s->count ? unit(s, at) : 0;
    }
    bool word(const char* w) {
        const u64 n = strlen(w);
        if (at + n > s->count) return false;
        for (u64 i = 0; i < n; ++i)
            if (unit(s, at + i) != static_cast<u8>(w[i])) return false;
        at += n;
        return true;
    }
    Str* words() {
        Str* to = later(new_text(NSMutableString, 16));
        for (++at; at < s->count; ++at) {
            u16 u = unit(s, at);
            if (u == '"') {
                ++at;
                return to;
            }
            if (u < 32) return nullptr;
            if (u == '\\') {
                if (++at >= s->count) return nullptr;
                u = unit(s, at);
                if (u == 'n') u = '\n';
                else if (u == 't') u = '\t';
                else if (u == 'r') u = '\r';
                else if (u == 'b') u = 8;
                else if (u == 'f') u = 12;
                else if (u == 'u') {
                    u32 v = 0;
                    for (u32 i = 0; i < 4; ++i) {
                        if (++at >= s->count) return nullptr;
                        const u32 h = unit(s, at);
                        if (h >= '0' && h <= '9') v = v * 16 + h - '0';
                        else if ((h | 32) >= 'a' && (h | 32) <= 'f') v = v * 16 + (h | 32) - 'a' + 10;
                        else return nullptr;
                    }
                    u = static_cast<u16>(v);
                } else if (u != '"' && u != '\\' && u != '/') return nullptr;
            }
            splice(to, to->count, 0, &u, 1);
        }
        return nullptr;
    }
    id value() {
        const u32 u = now();
        if (deep > 512) return nullptr;
        if (u == '"') return words();
        if (u == 't') return word("true") ? truth(true) : nullptr;
        if (u == 'f') return word("false") ? truth(false) : nullptr;
        if (u == 'n') return word("null") ? null_object() : nullptr;
        if (u == '[' || u == '{') {
            const bool pairs = u == '{';
            const u32 end = pairs ? '}' : ']';
            Dict* d = pairs ? later(new_dict()) : nullptr;
            Array* a = pairs ? nullptr : later(new_list());
            ++at;
            ++deep;
            if (now() == end) ++at;
            else
                for (;;) {
                    Str* key = nullptr;
                    if (pairs) {
                        if (now() != '"' || !(key = words()) || now() != ':') return nullptr;
                        ++at;
                    }
                    const id v = value();
                    if (!v) return nullptr;
                    pairs ? put(d, key, v) : put(a, v);
                    const u32 next = now();
                    ++at;
                    if (next == end) break;
                    if (next != ',') return nullptr;
                }
            --deep;
            return pairs ? static_cast<id>(d) : a;
        }
        const u64 from = at;
        bool real = false;
        if (u == '-') ++at;
        if (at >= s->count || unit(s, at) < '0' || unit(s, at) > '9') return nullptr;
        for (; at < s->count; ++at) {
            const u32 c = unit(s, at);
            if (c == '.' || c == 'e' || c == 'E') real = true;
            else if (!((c >= '0' && c <= '9') || c == '+' || c == '-')) break;
        }
        Str* n = later(cut(s, from, at - from));
        if (real || n->count > 18) return number(number_in(n));
        return number(whole_in(n, -0x7FFFFFFFFFFFFFFFll - 1, 0x7FFFFFFFFFFFFFFFll));
    }
};
MACH_FILL(NSJSONSerialization) {
    c.at("JSONObjectWithData:options:error:", [](Class, SEL, Data* d, u64, id* error) -> id {
        Str* s = d ? later(read_utf8(d->at, d->count, true)) : nullptr;
        JsonReader r{ s };
        id o = s ? r.value() : nullptr;
        if (o && r.now()) o = nullptr;
        if (error) *error = o ? nullptr : error_with("NSCocoaErrorDomain", 3840, "The data couldn’t be read because it isn’t in the correct format.");
        return o;
    });
    c.at("dataWithJSONObject:options:error:", [](Class, SEL, id o, u64 how, id* error) -> id {
        if (error) *error = nullptr;
        Str* s = later(new_text(NSMutableString, 64));
        write_json(s, o, (how & 1) != 0, (how & 2) != 0, 0);
        return later(encoded(s, UTF8, 0, s->count, true));
    });
    c.at("isValidJSONObject:", [](Class, SEL, id o) { return is_a(o, NSArray) || is_a(o, NSDictionary); });
}

inline const char* home_folder() {
    const char* h = getenv("HOME");
    return h && *h == '/' ? h : "/";
}
inline bool make_folders(const Str* path, bool all) {
    char p[PATH_MAX];
    strlcpy(p, bytes_of(path), sizeof(p));
    for (char* s = p + 1; all && *s; ++s)
        if (*s == '/') {
            *s = 0;
            mkdir(p, 0755);
            *s = '/';
        }
    if (mkdir(p, 0755) == 0) return true;
    Stat st{};
    const i32 e = *error_place();
    if (all && stat(p, &st) == 0 && (st.mode & 0170000) == 0040000) return true;
    *error_place() = e;
    return false;
}

inline Bundle* main_bundle() {
    static constinit Bundle* one = nullptr;
    if (one) return one;
    one = make<Bundle>(NSBundle);
    const char* self_path = dyld::g_modules ? dyld::g_module[0]->path : "/";
    Str* folder = without_last(text(self_path));
    if (same(last_part(folder), "MacOS") && same(last_part(without_last(folder)), "Contents")) {
        one->folder = true;
        one->inside = keep(without_last(folder));
        one->path = keep(without_last(one->inside));
        const id info = list_file(with_part(one->inside, text("Info.plist")));
        if (is_a(info, NSDictionary)) one->info = keep(static_cast<Dict*>(info));
    } else one->path = keep(folder);
    if (!one->info) one->info = new_dict();
    return one;
}
inline Str* resource_path(Bundle* b) { return b->folder ? with_part(b->inside, text("Resources")) : b->path; }
inline Str* find_resource(Bundle* b, Str* name, Str* type, Str* folder) {
    if (type && type->count) {
        Str* s = later(cut(name, 0, name->count, NSMutableString));
        if (unit(type, 0) != '.') append(s, text("."));
        append(s, type);
        name = s;
    }
    Str* base = resource_path(b);
    if (folder && folder->count) base = with_part(base, folder);
    for (const char* place : { "", "Base.lproj", "en.lproj", "English.lproj" }) {
        Str* p = with_part(*place ? with_part(base, text(place)) : base, name);
        if (access(bytes_of(p), 0) == 0) return p;
    }
    return nullptr;
}
MACH_FILL(NSBundle) {
    c.gone([](Bundle* b) {
        release(b->path);
        release(b->inside);
        release(b->info);
    });
    c.at("mainBundle", [](Class, SEL) -> id { return main_bundle(); });
    c.at("bundleForClass:", [](Class, SEL, Class) -> id { return main_bundle(); });
    c.at("allBundles", [](Class, SEL) -> id {
        id one = main_bundle();
        return later(new_array(&one, 1));
    });
    c.at("bundleWithPath:", [](Class, SEL, Str* path) -> id {
        if (!path || access(bytes_of(path), 0) < 0) return nullptr;
        Bundle* b = later(make<Bundle>(NSBundle));
        b->path = keep(path);
        Str* inside = with_part(path, text("Contents"));
        b->folder = access(bytes_of(inside), 0) == 0;
        b->inside = keep(b->folder ? inside : path);
        const id info = list_file(with_part(b->inside, text("Info.plist")));
        b->info = is_a(info, NSDictionary) ? keep(static_cast<Dict*>(info)) : new_dict();
        return b;
    });
    c.at("bundleWithIdentifier:", [](Class, SEL, Str* name) -> id { return equal(value_of(main_bundle()->info, "CFBundleIdentifier"), name) ? main_bundle() : nullptr; });
    c.on("bundlePath", [](Bundle* self, SEL) -> id { return self->path; });
    c.on("bundleURL", [](Bundle* self, SEL) -> id { return file_url(self->path); });
    c.on("resourcePath", [](Bundle* self, SEL) -> id { return resource_path(self); });
    c.on("resourceURL", [](Bundle* self, SEL) -> id { return file_url(resource_path(self)); });
    c.on("executablePath", [](Bundle*, SEL) -> id { return text(dyld::g_module[0]->path); });
    c.on("executableURL", [](Bundle*, SEL) -> id { return file_url(text(dyld::g_module[0]->path)); });
    c.on("bundleIdentifier", [](Bundle* self, SEL) -> id { return value_of(self->info, "CFBundleIdentifier"); });
    c.on("infoDictionary", [](Bundle* self, SEL) -> id { return self->info; });
    c.on("localizedInfoDictionary", [](Bundle* self, SEL) -> id { return self->info; });
    c.on("objectForInfoDictionaryKey:", [](Bundle* self, SEL, Str* key) -> id { return value_of(self->info, key); });
    c.on("pathForResource:ofType:", [](Bundle* self, SEL, Str* name, Str* type) -> id { return find_resource(self, name, type, nullptr); });
    c.on("pathForResource:ofType:inDirectory:", [](Bundle* self, SEL, Str* name, Str* type, Str* folder) -> id { return find_resource(self, name, type, folder); });
    c.on("URLForResource:withExtension:", [](Bundle* self, SEL, Str* name, Str* type) -> id { return file_url(find_resource(self, name, type, nullptr)); });
    c.on("URLForResource:withExtension:subdirectory:", [](Bundle* self, SEL, Str* name, Str* type, Str* folder) -> id { return file_url(find_resource(self, name, type, folder)); });
    c.on("localizedStringForKey:value:table:", [](Bundle*, SEL, Str* key, Str* value, Str*) -> id { return value && value->count ? value : key ? key : text(""); });
    c.on("preferredLocalizations", [](Bundle*, SEL) -> id {
        id one = text("en");
        return later(new_array(&one, 1));
    });
    c.on("load", [](id, SEL) { return true; });
    c.on("isLoaded", [](id, SEL) { return true; });
}

inline Settings* settings() {
    static constinit Settings* one = nullptr;
    if (one) return one;
    one = make<Settings>(NSUserDefaults);
    id name = value_of(main_bundle()->info, "CFBundleIdentifier");
    Str* file = later(cut(is_text(name) ? static_cast<Str*>(name) : text(g_program_name), 0, length_of(is_text(name) ? static_cast<Str*>(name) : text(g_program_name)), NSMutableString));
    append(file, text(".plist"));
    one->path = keep(with_part(with_part(text(home_folder()), text("Library/Preferences")), file));
    const id had = list_file(one->path);
    one->values = is_a(had, NSDictionary) ? keep(static_cast<Dict*>(had)) : new_dict();
    one->first = new_dict();
    return one;
}
inline id setting(Settings* s, Str* key) {
    const id v = value_of(s->values, key);
    return v ? v : value_of(s->first, key);
}
inline void keep_settings(Settings* s) {
    if (!s->changed) return;
    make_folders(without_last(s->path), true);
    if (save_list(s->values, s->path)) s->changed = false;
}
inline void change_setting(Settings* s, Str* key, id value) {
    if (equal(value_of(s->values, key), value)) return;
    if (value) put(s->values, key, value);
    else take_out(s->values, key);
    s->changed = true;
    keep_settings(s);
    post_note("NSUserDefaultsDidChangeNotification", s);
}
MACH_FILL(NSUserDefaults) {
    c.at("standardUserDefaults", [](Class, SEL) -> id { return settings(); });
    c.at("resetStandardUserDefaults", [](Class, SEL) {});
    c.on("init", [](id self, SEL) -> id {
        release(self);
        return retain(settings());
    });
    c.on("initWithSuiteName:", [](id self, SEL, id) -> id {
        release(self);
        return retain(settings());
    });
    c.on("objectForKey:", [](Settings* self, SEL, Str* key) -> id { return setting(self, key); });
    c.on("valueForKey:", [](Settings* self, SEL, Str* key) -> id { return setting(self, key); });
    c.on("setObject:forKey:", [](Settings* self, SEL, id v, Str* key) { change_setting(self, key, v); });
    c.on("setValue:forKey:", [](Settings* self, SEL, id v, Str* key) { change_setting(self, key, v); });
    c.on("removeObjectForKey:", [](Settings* self, SEL, Str* key) { change_setting(self, key, nullptr); });
    c.on("stringForKey:", [](Settings* self, SEL, Str* key) -> id {
        const id v = setting(self, key);
        return is_text(v) ? v : is_a(v, NSNumber) ? number_text(static_cast<Number*>(v)) : nullptr;
    });
    static constexpr auto only = [](id v, Kind& k) -> id { return is_a(v, k) ? v : nullptr; };
    c.on("arrayForKey:", [](Settings* self, SEL, Str* key) -> id { return only(setting(self, key), NSArray); });
    c.on("stringArrayForKey:", [](Settings* self, SEL, Str* key) -> id { return only(setting(self, key), NSArray); });
    c.on("dictionaryForKey:", [](Settings* self, SEL, Str* key) -> id { return only(setting(self, key), NSDictionary); });
    c.on("dataForKey:", [](Settings* self, SEL, Str* key) -> id { return only(setting(self, key), NSData); });
    c.on("URLForKey:", [](Settings* self, SEL, Str* key) -> id {
        const id v = setting(self, key);
        return is_text(v) ? later(new_url(static_cast<Str*>(v))) : nullptr;
    });
    c.on("setURL:forKey:", [](Settings* self, SEL, Url* u, Str* key) { change_setting(self, key, u ? u->text : nullptr); });
    c.on("integerForKey:", [](Settings* self, SEL, Str* key) -> i64 { return send<i64>(setting(self, key), SEL_("integerValue")); });
    c.on("doubleForKey:", [](Settings* self, SEL, Str* key) -> f64 { return send<f64>(setting(self, key), SEL_("doubleValue")); });
    c.on("floatForKey:", [](Settings* self, SEL, Str* key) -> f32 { return static_cast<f32>(send<f64>(setting(self, key), SEL_("doubleValue"))); });
    c.on("boolForKey:", [](Settings* self, SEL, Str* key) { return send<bool>(setting(self, key), SEL_("boolValue")); });
    c.on("setInteger:forKey:", [](Settings* self, SEL, i64 v, Str* key) { change_setting(self, key, number(v)); });
    c.on("setDouble:forKey:", [](Settings* self, SEL, f64 v, Str* key) { change_setting(self, key, number(v)); });
    c.on("setFloat:forKey:", [](Settings* self, SEL, f32 v, Str* key) { change_setting(self, key, later(new_real('f', static_cast<f64>(v)))); });
    c.on("setBool:forKey:", [](Settings* self, SEL, bool v, Str* key) { change_setting(self, key, truth(v)); });
    c.on("registerDefaults:", [](Settings* self, SEL, Dict* d) { each(d, [&](id k, id v) { put(self->first, k, v); }); });
    c.on("dictionaryRepresentation", [](Settings* self, SEL) -> id {
        Dict* d = later(new_dict());
        each(self->first, [&](id k, id v) { put(d, k, v); });
        each(self->values, [&](id k, id v) { put(d, k, v); });
        return d;
    });
    c.on("synchronize", [](Settings* self, SEL) {
        keep_settings(self);
        return !self->changed;
    });
}

inline Array* folder_list(const Str* path, bool deep, const char* before, Array* to, u32 level) {
    Folder* d = opendir(bytes_of(path));
    if (!d) return nullptr;
    if (!to) to = later(new_list());
    while (const Dirent* e = readdir(d)) {
        if (strcmp(e->name, ".") == 0 || strcmp(e->name, "..") == 0) continue;
        Str* name = *before ? with_part(text(before), text(e->name)) : text(e->name);
        put(to, name);
        if (deep && e->type == 4 && level < 64) (void)folder_list(with_part(path, text(e->name)), true, bytes_of(name), to, level + 1);
    }
    closedir(d);
    return to;
}
inline bool copy_file(const Str* from, const Str* to, i32* error) {
    Stat st{};
    if (lstat(bytes_of(from), &st) < 0) {
        *error = *error_place();
        return false;
    }
    if (access(bytes_of(to), 0) == 0) {
        *error = EEXIST;
        return false;
    }
    if ((st.mode & 0170000) == 0040000) {
        if (mkdir(bytes_of(to), 0755) < 0) {
            *error = *error_place();
            return false;
        }
        const Array* all = folder_list(from, false, "", nullptr, 0);
        for (u64 i = 0; all && i < all->count; ++i)
            if (!copy_file(with_part(from, static_cast<Str*>(all->at[i])), with_part(to, static_cast<Str*>(all->at[i])), error)) return false;
        return true;
    }
    List<u8> bytes{};
    const bool good = read_whole(bytes_of(from), &bytes, error) && write_whole(bytes_of(to), bytes.at, bytes.count, false, error);
    bytes.drop();
    if (good) chmod(bytes_of(to), st.mode & 0777);
    return good;
}
inline bool remove_file(const Str* path) {
    Stat st{};
    if (lstat(bytes_of(path), &st) < 0) return false;
    if ((st.mode & 0170000) != 0040000) return unlink(bytes_of(path)) == 0;
    const Array* all = folder_list(path, false, "", nullptr, 0);
    for (u64 i = 0; all && i < all->count; ++i)
        if (!remove_file(with_part(path, static_cast<Str*>(all->at[i])))) return false;
    return rmdir(bytes_of(path)) == 0;
}
inline Dict* file_facts(const Str* path, id* error) {
    Stat st{};
    if (lstat(bytes_of(path), &st) < 0) {
        if (error) *error = file_error(*error_place(), path, false);
        return nullptr;
    }
    Dict* d = later(new_dict());
    const u32 kind = st.mode & 0170000;
    put(d, "NSFileSize", number(st.size));
    put(d, "NSFileType", text(kind == 0040000 ? "NSFileTypeDirectory" : kind == 0120000 ? "NSFileTypeSymbolicLink" : kind == 0100000 ? "NSFileTypeRegular" : "NSFileTypeUnknown"));
    put(d, "NSFilePosixPermissions", number(static_cast<i64>(st.mode & 07777)));
    put(d, "NSFileModificationDate", later(new_date(static_cast<f64>(st.mtime.sec - 978307200) + static_cast<f64>(st.mtime.nsec) / 1e9)));
    put(d, "NSFileCreationDate", later(new_date(static_cast<f64>(st.birthtime.sec - 978307200))));
    put(d, "NSFileSystemFileNumber", number(static_cast<i64>(st.ino)));
    return d;
}
/// The well-known folders by their number, below the home folder.
inline Str* known_folder(u64 which) {
    const char* name = nullptr;
    switch (which) {
        case 1: return text("/Applications");
        case 5: name = "Library"; break;
        case 9: name = "Documents"; break;
        case 12: name = "Desktop"; break;
        case 13: name = "Library/Caches"; break;
        case 14: name = "Library/Application Support"; break;
        case 15: name = "Downloads"; break;
        case 17: name = "Movies"; break;
        case 18: name = "Music"; break;
        case 19: name = "Pictures"; break;
        default: name = "Library"; break;
    }
    return with_part(text(home_folder()), text(name));
}
inline Str* temporary_folder() {
    const char* t = getenv("TMPDIR");
    return text(t && *t ? t : "/tmp/");
}
template <class Run>
bool file_work(Str* path, id* error, bool writes, Run run) {
    if (error) *error = nullptr;
    *error_place() = 0;
    if (path && run()) return true;
    if (error) *error = file_error(*error_place(), path, writes);
    return false;
}
MACH_FILL(NSFileManager) {
    c.at("defaultManager", [](Class, SEL) -> id {
        static constinit id one = nullptr;
        if (!one) one = make<NsObject>(NSFileManager);
        return one;
    });
    c.on("fileExistsAtPath:", [](id, SEL, Str* p) { return p && access(bytes_of(p), 0) == 0; });
    c.on("fileExistsAtPath:isDirectory:", [](id, SEL, Str* p, u8* folder) {
        Stat st{};
        if (!p || stat(bytes_of(p), &st) < 0) return false;
        if (folder) *folder = (st.mode & 0170000) == 0040000;
        return true;
    });
    c.on("isReadableFileAtPath:", [](id, SEL, Str* p) { return p && access(bytes_of(p), 4) == 0; });
    c.on("isWritableFileAtPath:", [](id, SEL, Str* p) { return p && access(bytes_of(p), 2) == 0; });
    c.on("isExecutableFileAtPath:", [](id, SEL, Str* p) { return p && access(bytes_of(p), 1) == 0; });
    c.on("isDeletableFileAtPath:", [](id, SEL, Str* p) { return p && access(bytes_of(without_last(p)), 2) == 0; });
    c.on("contentsOfDirectoryAtPath:error:", [](id, SEL, Str* p, id* error) -> id {
        Array* all = nullptr;
        file_work(p, error, false, [&] { return (all = folder_list(p, false, "", nullptr, 0)) != nullptr; });
        return all;
    });
    c.on("subpathsAtPath:", [](id, SEL, Str* p) -> id { return p ? folder_list(p, true, "", nullptr, 0) : nullptr; });
    c.on("contentsOfDirectoryAtURL:includingPropertiesForKeys:options:error:", [](id, SEL, id url, id, u64 how, id* error) -> id {
        Str* p = path_of(url);
        Array* all = nullptr;
        if (!file_work(p, error, false, [&] { return (all = folder_list(p, false, "", nullptr, 0)) != nullptr; })) return nullptr;
        Array* urls = later(new_list());
        for (u64 i = 0; i < all->count; ++i)
            if (!(how & 4) || unit(static_cast<Str*>(all->at[i]), 0) != '.') put(urls, file_url(with_part(p, static_cast<Str*>(all->at[i]))));
        return urls;
    });
    c.on("enumeratorAtPath:", [](id, SEL, Str* p) -> id {
        Array* all = p ? folder_list(p, true, "", nullptr, 0) : nullptr;
        return all ? new_walker(all, 1) : nullptr;
    });
    c.on("createDirectoryAtPath:withIntermediateDirectories:attributes:error:", [](id, SEL, Str* p, bool all, id, id* error) { return file_work(p, error, true, [&] { return make_folders(p, all); }); });
    c.on("createDirectoryAtURL:withIntermediateDirectories:attributes:error:", [](id, SEL, id url, bool all, id, id* error) {
        Str* p = path_of(url);
        return file_work(p, error, true, [&] { return make_folders(p, all); });
    });
    c.on("createFileAtPath:contents:attributes:", [](id, SEL, Str* p, Data* d, id) {
        i32 e;
        return p && write_whole(bytes_of(p), d ? d->at : nullptr, d ? d->count : 0, false, &e);
    });
    c.on("contentsAtPath:", [](id, SEL, Str* p) -> id { return send(NSData, SEL_("dataWithContentsOfFile:"), p); });
    c.on("contentsEqualAtPath:andPath:", [](id, SEL, Str* a, Str* b) {
        const id x = send(NSData, SEL_("dataWithContentsOfFile:"), a), y = send(NSData, SEL_("dataWithContentsOfFile:"), b);
        return x && y && equal(x, y);
    });
    c.on("removeItemAtPath:error:", [](id, SEL, Str* p, id* error) { return file_work(p, error, true, [&] { return remove_file(p); }); });
    c.on("removeItemAtURL:error:", [](id, SEL, id url, id* error) {
        Str* p = path_of(url);
        return file_work(p, error, true, [&] { return remove_file(p); });
    });
    static constexpr auto copy = [](Str* a, Str* b, id* error) {
        return file_work(b, error, true, [&] {
            i32 e = 0;
            const bool good = a && copy_file(a, b, &e);
            if (!good) *error_place() = e;
            return good;
        });
    };
    static constexpr auto move = [](Str* a, Str* b, id* error) {
        return file_work(b, error, true, [&] {
            if (access(bytes_of(b), 0) == 0) {
                *error_place() = EEXIST;
                return false;
            }
            return a && rename(bytes_of(a), bytes_of(b)) == 0;
        });
    };
    c.on("copyItemAtPath:toPath:error:", [](id, SEL, Str* a, Str* b, id* error) { return copy(a, b, error); });
    c.on("copyItemAtURL:toURL:error:", [](id, SEL, id a, id b, id* error) { return copy(path_of(a), path_of(b), error); });
    c.on("moveItemAtPath:toPath:error:", [](id, SEL, Str* a, Str* b, id* error) { return move(a, b, error); });
    c.on("moveItemAtURL:toURL:error:", [](id, SEL, id a, id b, id* error) { return move(path_of(a), path_of(b), error); });
    c.on("attributesOfItemAtPath:error:", [](id, SEL, Str* p, id* error) -> id {
        if (error) *error = nullptr;
        return p ? file_facts(p, error) : nullptr;
    });
    c.on("setAttributes:ofItemAtPath:error:", [](id, SEL, Dict* d, Str* p, id* error) {
        return file_work(p, error, true, [&] {
            const id mode = value_of(d, "NSFilePosixPermissions");
            return !mode || chmod(bytes_of(p), static_cast<u16>(send<i64>(mode, SEL_("longLongValue")))) == 0;
        });
    });
    c.on("currentDirectoryPath", [](id, SEL) -> id {
        char here[PATH_MAX];
        return text(getcwd(here, sizeof(here)) ? here : "/");
    });
    c.on("changeCurrentDirectoryPath:", [](id, SEL, Str* p) { return p && chdir(bytes_of(p)) == 0; });
    c.on("displayNameAtPath:", [](id, SEL, Str* p) -> id { return last_part(p); });
    c.on("fileSystemRepresentationWithPath:", [](id, SEL, Str* p) -> const char* { return bytes_of(p); });
    c.on("stringWithFileSystemRepresentation:length:", [](id, SEL, const char* s, u64 n) -> id { return later(read_utf8(s, n, false)); });
    c.on("homeDirectoryForCurrentUser", [](id, SEL) -> id { return file_url(text(home_folder())); });
    c.on("temporaryDirectory", [](id, SEL) -> id { return file_url(temporary_folder(), true); });
    c.on("URLsForDirectory:inDomains:", [](id, SEL, u64 which, u64) -> id {
        id one = file_url(known_folder(which));
        return later(new_array(&one, 1));
    });
    c.on("URLForDirectory:inDomain:appropriateForURL:create:error:", [](id, SEL, u64 which, u64, id, bool makes, id*) -> id {
        Str* p = known_folder(which);
        if (makes) make_folders(p, true);
        return file_url(p);
    });
}
MACH_FILL(NSDirectoryEnumerator) {}

struct Version {
    i64 major, minor, patch;
};
template <>
constexpr auto code_of<Version>() {
    return letters("{?=qqq}");
}
MACH_FILL(NSProcessInfo) {
    c.at("processInfo", [](Class, SEL) -> id {
        static constinit id one = nullptr;
        if (!one) one = make<NsObject>(NSProcessInfo);
        return one;
    });
    c.on("arguments", [](id, SEL) -> id {
        Array* a = later(new_list());
        for (i32 i = 0; i < dyld::g_start.argc; ++i) put(a, text(dyld::g_start.argv[i]));
        return a;
    });
    c.on("environment", [](id, SEL) -> id {
        Dict* d = later(new_dict());
        for (char** e = g_environ; e && *e; ++e)
            if (const char* is = strchr(*e, '=')) put(d, later(read_utf8(*e, static_cast<u64>(is - *e), false)), text(is + 1));
        return d;
    });
    c.on("processName", [](id, SEL) -> id { return text(g_program_name); });
    c.on("processIdentifier", [](id, SEL) -> i32 { return getpid(); });
    c.on("hostName", [](id, SEL) -> id {
        char b[256];
        return text(gethostname(b, sizeof(b)) == 0 ? b : "localhost");
    });
    c.on("userName", [](id, SEL) -> id { return text(getenv("USER") ? getenv("USER") : "user"); });
    c.on("fullUserName", [](id, SEL) -> id { return text(getenv("USER") ? getenv("USER") : "user"); });
    c.on("globallyUniqueString", [](id, SEL) -> id { return send(send(NSUUID, SEL_("UUID")), SEL_("UUIDString")); });
    c.on("operatingSystemVersion", [](id, SEL) -> Version { return { 13, 0, 0 }; });
    c.on("operatingSystemVersionString", [](id, SEL) -> id { return text("Version 13.0 (Aphelion)"); });
    c.on("isOperatingSystemAtLeastVersion:", [](id, SEL, Version v) { return v.major < 13 || (v.major == 13 && v.minor == 0 && v.patch == 0); });
    c.on("processorCount", [](id, SEL) -> u64 { return static_cast<u64>(sysconf(57)); });
    c.on("activeProcessorCount", [](id, SEL) -> u64 { return static_cast<u64>(sysconf(58)); });
    c.on("physicalMemory", [](id, SEL) -> u64 { return static_cast<u64>(sysconf(200)) * PAGE; });
    c.on("systemUptime", [](id, SEL) -> f64 { return uptime(); });
    c.on("isLowPowerModeEnabled", [](id, SEL) { return false; });
    c.on("thermalState", [](id, SEL) -> i64 { return 0; });
    c.on("beginActivityWithOptions:reason:", [](id self, SEL, u64, id) -> id { return self; });
    for (const char* n : { "endActivity:", "disableAutomaticTermination:", "enableAutomaticTermination:", "setProcessName:" }) c.on(n, [](id, SEL, id) {});
    for (const char* n : { "disableSuddenTermination", "enableSuddenTermination" }) c.on(n, [](id, SEL) {});
    c.on("setAutomaticTerminationSupportEnabled:", [](id, SEL, bool) {});
}

inline FileHandle* new_handle(i32 fd, bool closes) {
    FileHandle* h = later(make<FileHandle>(NSFileHandle));
    h->fd = fd;
    h->closes = closes;
    return h;
}
MACH_FILL(NSFileHandle) {
    c.gone([](FileHandle* h) {
        if (h->closes) close(h->fd);
    });
    c.at("fileHandleWithStandardInput", [](Class, SEL) -> id { return new_handle(0, false); });
    c.at("fileHandleWithStandardOutput", [](Class, SEL) -> id { return new_handle(1, false); });
    c.at("fileHandleWithStandardError", [](Class, SEL) -> id { return new_handle(2, false); });
    static constexpr auto opened_file = [](const Str* p, i32 how) -> id {
        const i32 fd = p ? open(bytes_of(p), how | O_CLOEXEC, 0) : -1;
        return fd < 0 ? nullptr : new_handle(fd, true);
    };
    c.at("fileHandleForReadingAtPath:", [](Class, SEL, Str* p) -> id { return opened_file(p, O_RDONLY); });
    c.at("fileHandleForWritingAtPath:", [](Class, SEL, Str* p) -> id { return opened_file(p, O_WRONLY); });
    c.at("fileHandleForUpdatingAtPath:", [](Class, SEL, Str* p) -> id { return opened_file(p, O_RDWR); });
    c.on("initWithFileDescriptor:", [](FileHandle* self, SEL, i32 fd) -> id {
        self->fd = fd;
        return self;
    });
    c.on("initWithFileDescriptor:closeOnDealloc:", [](FileHandle* self, SEL, i32 fd, bool closes) -> id {
        self->fd = fd;
        self->closes = closes;
        return self;
    });
    c.on("fileDescriptor", [](FileHandle* self, SEL) -> i32 { return self->fd; });
    static constexpr auto some = [](FileHandle* h, u64 n) -> id {
        Data* d = later(new_data(nullptr, 0, NSMutableData, 4096));
        while (d->count < n) {
            const u64 want = least<u64>(n - d->count, 65536);
            data_room(d, d->count + want);
            const i64 got = read(h->fd, d->at + d->count, want);
            if (got <= 0) break;
            d->count += static_cast<u64>(got);
        }
        return d;
    };
    c.on("readDataToEndOfFile", [](FileHandle* self, SEL) -> id { return some(self, ~0ull); });
    c.on("readDataOfLength:", [](FileHandle* self, SEL, u64 n) -> id { return some(self, n); });
    c.on("availableData", [](FileHandle* self, SEL) -> id {
        Data* d = later(new_data(nullptr, 0, NSMutableData, 65536));
        const i64 got = read(self->fd, d->at, 65536);
        d->count = got > 0 ? static_cast<u64>(got) : 0;
        return d;
    });
    c.on("writeData:", [](FileHandle* self, SEL, Data* d) {
        for (u64 at = 0; at < d->count;) {
            const i64 n = write(self->fd, d->at + at, d->count - at);
            if (n <= 0) raise("NSFileHandleOperationException", "*** -[NSFileHandle writeData:]: %s", strerror(*error_place()));
            at += static_cast<u64>(n);
        }
    });
    c.on("seekToFileOffset:", [](FileHandle* self, SEL, u64 at) { lseek(self->fd, static_cast<i64>(at), 0); });
    c.on("seekToEndOfFile", [](FileHandle* self, SEL) -> u64 { return static_cast<u64>(lseek(self->fd, 0, 2)); });
    c.on("offsetInFile", [](FileHandle* self, SEL) -> u64 { return static_cast<u64>(lseek(self->fd, 0, 1)); });
    c.on("truncateFileAtOffset:", [](FileHandle* self, SEL, u64 at) { ftruncate(self->fd, static_cast<i64>(at)); });
    c.on("synchronizeFile", [](FileHandle* self, SEL) { fsync(self->fd); });
    c.on("closeFile", [](FileHandle* self, SEL) {
        if (self->fd >= 0) close(self->fd);
        self->fd = -1;
        self->closes = false;
    });
}

MACH_FILL(NSScanner) {
    c.gone([](Scanner* s) {
        release(s->text);
        release(s->skips);
    });
    c.at("scannerWithString:", [](Class c, SEL, Str* s) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithString:"), s)); });
    c.at("localizedScannerWithString:", [](Class c, SEL, Str* s) -> id { return autorelease(send(send(c, SEL_("alloc")), SEL_("initWithString:"), s)); });
    c.on("initWithString:", [](Scanner* self, SEL, Str* s) -> id {
        self->text = keep(s);
        self->skips = keep(character_set("wn"));
        return self;
    });
    static constexpr auto skip = [](Scanner* s) {
        while (s->at < s->text->count && s->skips && s->skips->has(unit(s->text, s->at))) ++s->at;
    };
    c.on("string", [](Scanner* self, SEL) -> id { return self->text; });
    c.on("scanLocation", [](Scanner* self, SEL) -> u64 { return self->at; });
    c.on("setScanLocation:", [](Scanner* self, SEL, u64 at) { self->at = least(at, self->text->count); });
    c.on("setCharactersToBeSkipped:", [](Scanner* self, SEL, id s) { assign(self->skips, s); });
    c.on("isAtEnd", [](Scanner* self, SEL) {
        skip(self);
        return self->at >= self->text->count;
    });
    static constexpr auto whole = [](Scanner* s, i64* to, i64 low, i64 high) {
        skip(s);
        u64 i = s->at;
        if (i < s->text->count && (unit(s->text, i) == '-' || unit(s->text, i) == '+')) ++i;
        const u64 from = i;
        while (i < s->text->count && unit(s->text, i) >= '0' && unit(s->text, i) <= '9') ++i;
        if (i == from) return false;
        *to = whole_in(later(cut(s->text, s->at, i - s->at)), low, high);
        s->at = i;
        return true;
    };
    c.on("scanInt:", [](Scanner* self, SEL, i32* to) {
        i64 v;
        if (!whole(self, &v, -0x7FFFFFFFll - 1, 0x7FFFFFFF)) return false;
        if (to) *to = static_cast<i32>(v);
        return true;
    });
    for (const char* n : { "scanInteger:", "scanLongLong:" })
        c.on(n, [](Scanner* self, SEL, i64* to) {
            i64 v;
            if (!whole(self, &v, -0x7FFFFFFFFFFFFFFFll - 1, 0x7FFFFFFFFFFFFFFFll)) return false;
            if (to) *to = v;
            return true;
        });
    c.on("scanDouble:", [](Scanner* self, SEL, f64* to) {
        skip(self);
        const char* s = bytes_of(later(cut(self->text, self->at, least<u64>(self->text->count - self->at, 64))));
        char* end = nullptr;
        const f64 v = strtod(s, &end);
        if (end == s) return false;
        self->at += static_cast<u64>(end - s);
        if (to) *to = v;
        return true;
    });
    c.on("scanHexInt:", [](Scanner* self, SEL, u32* to) {
        skip(self);
        const char* s = bytes_of(later(cut(self->text, self->at, least<u64>(self->text->count - self->at, 32))));
        char* end = nullptr;
        const u64 v = strtoul(s, &end, 16);
        if (end == s) return false;
        self->at += static_cast<u64>(end - s);
        if (to) *to = v > 0xFFFFFFFF ? 0xFFFFFFFF : static_cast<u32>(v);
        return true;
    });
    c.on("scanString:intoString:", [](Scanner* self, SEL, Str* s, id* to) {
        skip(self);
        const Range r = search(self->text, s, ANCHORED, { self->at, self->text->count - self->at });
        if (r.at == NOT_FOUND) return false;
        self->at += r.count;
        if (to) *to = s;
        return true;
    });
    static constexpr auto run = [](Scanner* s, auto more, id* to) {
        skip(s);
        const u64 from = s->at;
        while (s->at < s->text->count && more(s->at)) ++s->at;
        if (s->at == from) return false;
        if (to) *to = later(cut(s->text, from, s->at - from));
        return true;
    };
    c.on("scanUpToString:intoString:", [](Scanner* self, SEL, Str* s, id* to) { return run(self, [&](u64 at) { return search(self->text, s, ANCHORED, { at, self->text->count - at }).at == NOT_FOUND; }, to); });
    c.on("scanCharactersFromSet:intoString:", [](Scanner* self, SEL, CharacterSet* set, id* to) { return run(self, [&](u64 at) { return set->has(unit(self->text, at)); }, to); });
    c.on("scanUpToCharactersFromSet:intoString:", [](Scanner* self, SEL, CharacterSet* set, id* to) { return run(self, [&](u64 at) { return !set->has(unit(self->text, at)); }, to); });
}

/// Undoing: every step is a list of calls, and steps made while undoing go to the other side.
inline void close_group(Undo* u) {
    if (!u->group || !u->group->count) return;
    Array* to = u->undoing ? u->forth : u->back;
    put(to, u->group);
    let_go(u->group);
    if (!u->undoing && !u->redoing) clear(u->forth);
}
inline void note_step(Undo* u, id call) {
    if (u->off) return;
    if (!u->group) u->group = new_list();
    put(u->group, call);
    if (!u->undoing && !u->redoing && !u->deep && !u->waits) {
        u->waits = true;
        post(g_main_loop, { 0, u, SEL_("endTurn:"), nullptr, nullptr, nullptr, nullptr, nullptr });
    }
}
inline void step_back(Undo* u, bool forth) {
    close_group(u);
    Array* from = forth ? u->forth : u->back;
    if (!from->count) return;
    Array* group = keep(static_cast<Array*>(from->at[from->count - 1]));
    take_out(from, from->count - 1);
    (forth ? u->redoing : u->undoing) = true;
    post_note(forth ? "NSUndoManagerWillRedoChangeNotification" : "NSUndoManagerWillUndoChangeNotification", u);
    for (u64 i = group->count; i-- > 0;) {
        const id o = group->at[i];
        if (is_a(o, NSInvocation)) send<void>(o, SEL_("invoke"));
        else {
            const Array* pair = static_cast<Array*>(o);
            call_block(static_cast<void*>(pair->at[1]), pair->at[0]);
        }
    }
    close_group(u);
    (forth ? u->redoing : u->undoing) = false;
    post_note(forth ? "NSUndoManagerDidRedoChangeNotification" : "NSUndoManagerDidUndoChangeNotification", u);
    release(group);
}
MACH_FILL(NSUndoManager) {
    c.gone([](Undo* u) {
        release(u->back);
        release(u->forth);
        release(u->group);
        release(u->name);
    });
    c.on("init", [](Undo* self, SEL) -> id {
        self->back = new_list();
        self->forth = new_list();
        return self;
    });
    c.on("endTurn:", [](Undo* self, SEL, id) {
        self->waits = false;
        if (!self->deep) close_group(self);
    });
    c.on("prepareWithInvocationTarget:", [](Undo* self, SEL, id target) -> id {
        self->target = target;
        return self;
    });
    c.on("methodSignatureForSelector:", [](Undo* self, SEL, SEL name) -> id { return self->target ? send(self->target, SEL_("methodSignatureForSelector:"), name) : nullptr; });
    c.on("forwardingTargetForSelector:", [](Undo*, SEL, SEL) -> id { return nullptr; });
    c.on("forwardInvocation:", [](Undo* self, SEL, id call) {
        send<void>(call, SEL_("setTarget:"), self->target);
        send<void>(call, SEL_("retainArguments"));
        note_step(self, call);
    });
    c.on("registerUndoWithTarget:selector:object:", [](Undo* self, SEL, id target, SEL name, id object) {
        Invocation* v = later(new_invocation(static_cast<Signature*>(signature_of("v@:@"))));
        send<void>(v, SEL_("setTarget:"), target);
        send<void>(v, SEL_("setSelector:"), name);
        send<void>(v, SEL_("setArgument:atIndex:"), static_cast<const void*>(&object), i64{ 2 });
        send<void>(v, SEL_("retainArguments"));
        note_step(self, v);
    });
    c.on("registerUndoWithTarget:handler:", [](Undo* self, SEL, id target, void* block) {
        id copy = static_cast<id>(block_copy(block));
        id pair[2] = { target, copy };
        note_step(self, later(new_array(pair, 2)));
        release(copy);
    });
    c.on("undo", [](Undo* self, SEL) { step_back(self, false); });
    c.on("redo", [](Undo* self, SEL) { step_back(self, true); });
    c.on("canUndo", [](Undo* self, SEL) { return self->back->count || (self->group && self->group->count); });
    c.on("canRedo", [](Undo* self, SEL) { return self->forth->count != 0; });
    c.on("isUndoing", [](Undo* self, SEL) { return self->undoing; });
    c.on("isRedoing", [](Undo* self, SEL) { return self->redoing; });
    c.on("beginUndoGrouping", [](Undo* self, SEL) {
        if (!self->deep++) close_group(self);
    });
    c.on("endUndoGrouping", [](Undo* self, SEL) {
        if (self->deep && !--self->deep) close_group(self);
    });
    c.on("disableUndoRegistration", [](Undo* self, SEL) { self->off = true; });
    c.on("enableUndoRegistration", [](Undo* self, SEL) { self->off = false; });
    c.on("isUndoRegistrationEnabled", [](Undo* self, SEL) { return !self->off; });
    c.on("removeAllActions", [](Undo* self, SEL) {
        clear(self->back);
        clear(self->forth);
        let_go(self->group);
    });
    c.on("removeAllActionsWithTarget:", [](Undo* self, SEL, id) {
        clear(self->back);
        clear(self->forth);
        let_go(self->group);
    });
    c.on("setActionName:", [](Undo* self, SEL, id s) { assign(self->name, s); });
    c.on("undoActionName", [](Undo* self, SEL) -> id { return self->name ? self->name : text(""); });
    c.on("redoActionName", [](Undo* self, SEL) -> id { return self->name ? self->name : text(""); });
    c.on("undoMenuItemTitle", [](Undo* self, SEL) -> id { return self->name ? text_of("Undo %s", bytes_of(self->name)) : text("Undo"); });
    c.on("redoMenuItemTitle", [](Undo* self, SEL) -> id { return self->name ? text_of("Redo %s", bytes_of(self->name)) : text("Redo"); });
    c.on("setLevelsOfUndo:", [](id, SEL, u64) {});
    c.on("setGroupsByEvent:", [](id, SEL, bool) {});
}

}
