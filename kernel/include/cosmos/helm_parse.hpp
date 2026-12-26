#pragma once
#include <cosmos/types.hpp>
#include <cosmos/utf8.hpp>

namespace helm {
namespace parse {

constexpr u32 MAX_WORDS = 96;
constexpr u32 MAX_STAGES = 16;
constexpr u32 MAX_PIPES = 8;
constexpr u32 POOL_BYTES = 6144;
constexpr u32 MAX_LINE_BYTES = 1024;

constexpr char MARK_STAR = 1;
constexpr char MARK_ANY = 2;
constexpr char MARK_VAR = 3;
constexpr char MARK_END = 4;

enum class Error : u8 {
    Ok,
    TooLong,
    TooMany,
    Unterminated,
    BadEscape,
    EmptyCommand,
    BadText,
    OpenBlock,
};

enum class Link : u8 { First, Seq, Then, Else };

struct Word {
    u32 off;
    u32 len;
    u32 stage;
    bool quoted;
    bool block;
};

struct Stage {
    u32 args;
};

struct Pipe {
    u32 first_stage;
    u32 stage_count;
    Link link;
};

struct Parsed {
    Word words[MAX_WORDS];
    u32 word_count;
    char pool[POOL_BYTES];
    u32 pool_len;
    Stage stages[MAX_STAGES];
    u32 stage_count;
    Pipe pipes[MAX_PIPES];
    u32 pipe_count;
    u32 error_at;

    const char* text(const Word& w) const { return pool + w.off; }
};

inline const char* describe(Error e) {
    switch (e) {
        case Error::Ok: return "ok";
        case Error::TooLong: return "line or word is too long";
        case Error::TooMany: return "too many words, stages or commands on one line";
        case Error::Unterminated: return "unterminated quote";
        case Error::BadEscape: return "bad escape sequence";
        case Error::EmptyCommand: return "missing command";
        case Error::BadText: return "line contains a control character or invalid UTF-8";
        case Error::OpenBlock: return "a { block has no matching }";
    }
    return "error";
}

namespace detail {

inline bool is_space(char c) { return c == ' ' || c == '\t'; }
inline bool is_meta(char c) { return c == ';' || c == '|'; }
inline bool is_name_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
inline bool ends_word(char c) { return !c || is_space(c) || is_meta(c); }
inline bool block_opens(const char* s, u32 i) { return s[i] == '{' && (!s[i + 1] || is_space(s[i + 1])); }
inline bool block_closes(const char* s, u32 i) { return s[i] == '}' && (ends_word(s[i + 1]) || s[i + 1] == '}'); }

inline u32 skip_quoted(const char* s, u32 i) {
    const char quote = s[i++];
    while (s[i] && s[i] != quote) i += quote == '"' && s[i] == '\\' && s[i + 1] ? 2 : 1;
    return s[i] ? i + 1 : i;
}

inline u32 block_end(const char* s, u32 i) {
    u32 depth = 0;
    bool start = true;
    while (s[i]) {
        char c = s[i];
        if (start && c == '#') return 0;
        if (start && block_opens(s, i)) { ++depth; ++i; continue; }
        if (start && block_closes(s, i)) {
            ++i;
            if (--depth == 0) return i;
            continue;
        }
        start = is_space(c) || is_meta(c);
        if (c == '\'' || c == '"') i = skip_quoted(s, i);
        else i += c == '\\' && s[i + 1] ? 2 : 1;
    }
    return 0;
}

inline int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

inline bool valid_utf8(const char* s, u32 n) {
    u32 i = 0;
    while (i < n) {
        u8 b = static_cast<u8>(s[i]);
        u32 need = 0, cp = 0, min = 0;
        if (b < 0x80) { ++i; continue; }
        if (b >= 0xC2 && b <= 0xDF) { need = 1; cp = b & 0x1F; min = 0x80; }
        else if (b >= 0xE0 && b <= 0xEF) { need = 2; cp = b & 0x0F; min = 0x800; }
        else if (b >= 0xF0 && b <= 0xF4) { need = 3; cp = b & 0x07; min = 0x10000; }
        else return false;
        for (u32 k = 1; k <= need; ++k) {
            if (i + k >= n) return false;
            u8 c = static_cast<u8>(s[i + k]);
            if ((c & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (c & 0x3F);
        }
        if (cp < min || !utf8::valid_scalar(cp)) return false;
        i += need + 1;
    }
    return true;
}

struct Builder {
    Parsed& p;
    const char* line;
    u32 i;
    Error err;

    bool fail(Error e) { if (err == Error::Ok) { err = e; p.error_at = i; } return false; }

    bool put(char c) {
        if (p.pool_len + 1 >= POOL_BYTES) return fail(Error::TooLong);
        p.pool[p.pool_len++] = c;
        return true;
    }

    bool put_cp(u32 cp) {
        char e[4];
        u32 n = utf8::encode(cp, e);
        for (u32 k = 0; k < n; ++k)
            if (!put(e[k])) return false;
        return true;
    }

    bool variable_ahead() const {
        if (line[i] != '@') return false;
        char n = line[i + 1];
        if (!is_name_char(n) && n != '{') return false;
        return i == 0 || !is_name_char(line[i - 1]);
    }

    bool variable() {
        ++i;
        char c = line[i];
        if (c == '{') {
            u32 j = i + 1;
            u32 n = 0;
            while (is_name_char(line[j]) || (line[j] == '.' && n)) { ++j; ++n; }
            if (line[j] != '}' || n == 0) return fail(Error::BadEscape);
            if (!put(MARK_VAR)) return false;
            for (u32 k = i + 1; k < j; ++k)
                if (!put(line[k])) return false;
            i = j + 1;
            return put(MARK_END);
        }
        if (!put(MARK_VAR)) return false;
        while (is_name_char(line[i])) {
            if (!put(line[i])) return false;
            ++i;
        }
        return put(MARK_END);
    }

    bool double_quoted() {
        ++i;
        for (;;) {
            char c = line[i];
            if (!c) return fail(Error::Unterminated);
            if (c == '"') { ++i; return true; }
            if (variable_ahead()) { if (!variable()) return false; continue; }
            if (c != '\\') { if (!put(c)) return false; ++i; continue; }
            char n = line[i + 1];
            if (!n) return fail(Error::Unterminated);
            i += 2;
            switch (n) {
                case '"': case '\\': case '@': if (!put(n)) return false; break;
                case 'n': if (!put('\n')) return false; break;
                case 't': if (!put('\t')) return false; break;
                case 'e': if (!put('\x1b')) return false; break;
                case 'u': {
                    if (line[i] != '{') return fail(Error::BadEscape);
                    u32 j = i + 1, digits = 0, cp = 0;
                    while (hex_value(line[j]) >= 0) {
                        cp = (cp << 4) | static_cast<u32>(hex_value(line[j]));
                        ++j;
                        if (++digits > 6) return fail(Error::BadEscape);
                    }
                    if (line[j] != '}' || digits == 0 || !utf8::valid_scalar(cp) || cp < 0x20 || (cp >= 0x7F && cp < 0xA0))
                        return fail(Error::BadEscape);
                    i = j + 1;
                    if (!put_cp(cp)) return false;
                    break;
                }
                default:
                    if (!put('\\') || !put(n)) return false;
                    break;
            }
        }
    }

    bool word(u32 stage) {
        if (p.word_count >= MAX_WORDS) return fail(Error::TooMany);
        Word& w = p.words[p.word_count];
        w.off = p.pool_len;
        w.stage = stage;
        w.quoted = false;
        w.block = false;
        if (block_opens(line, i)) {
            u32 end = block_end(line, i);
            if (!end) return fail(Error::OpenBlock);
            u32 from = i + 1, to = end - 1;
            while (from < to && is_space(line[from])) ++from;
            while (to > from && is_space(line[to - 1])) --to;
            for (u32 k = from; k < to; ++k)
                if (!put(line[k])) return false;
            w.quoted = true;
            w.block = true;
            i = end;
            return finish(w);
        }
        for (;;) {
            char c = line[i];
            if (!c || is_space(c) || is_meta(c)) break;
            if (c == '\'') {
                w.quoted = true;
                ++i;
                while (line[i] && line[i] != '\'') {
                    if (!put(line[i])) return false;
                    ++i;
                }
                if (!line[i]) return fail(Error::Unterminated);
                ++i;
            } else if (c == '"') {
                w.quoted = true;
                if (!double_quoted()) return false;
            } else if (c == '\\') {
                w.quoted = true;
                if (!line[i + 1]) return fail(Error::Unterminated);
                if (!put(line[i + 1])) return false;
                i += 2;
            } else if (variable_ahead()) {
                if (!variable()) return false;
            } else if (c == '*') {
                if (!put(MARK_STAR)) return false;
                ++i;
            } else if (c == '?') {
                if (!put(MARK_ANY)) return false;
                ++i;
            } else {
                if (!put(c)) return false;
                ++i;
            }
        }
        return finish(w);
    }

    bool finish(Word& w) {
        if (p.pool_len + 1 >= POOL_BYTES) return fail(Error::TooLong);
        w.len = p.pool_len - w.off;
        p.pool[p.pool_len++] = 0;
        ++p.word_count;
        return true;
    }
};

}

inline u32 code_length(const char* line) {
    u32 i = 0;
    bool start = true;
    while (line[i]) {
        char c = line[i];
        if (start && c == '#') return i;
        start = detail::is_space(c) || detail::is_meta(c);
        if (c == '\'' || c == '"') i = detail::skip_quoted(line, i);
        else i += c == '\\' && line[i + 1] ? 2 : 1;
    }
    return i;
}

inline Error parse(const char* line, Parsed& out) {
    out.word_count = 0;
    out.pool_len = 0;
    out.stage_count = 0;
    out.pipe_count = 0;
    out.error_at = 0;

    u32 len = 0;
    while (line[len]) {
        if (len >= MAX_LINE_BYTES) return Error::TooLong;
        u8 b = static_cast<u8>(line[len]);
        if ((b < 0x20 && b != '\t') || b == 0x7F) return Error::BadText;
        ++len;
    }
    if (!detail::valid_utf8(line, len)) return Error::BadText;

    detail::Builder b{out, line, 0, Error::Ok};
    Link next_link = Link::First;
    u32 stage = 0;
    bool stage_open = true;
    u32 pipe_first_stage = 0;
    out.stages[0] = Stage{0};
    out.stage_count = 1;

    auto close_pipe = [&](Link following) -> bool {
        if (out.stages[stage].args == 0) {
            b.fail(Error::EmptyCommand);
            return false;
        }
        if (out.pipe_count >= MAX_PIPES) {
            b.fail(Error::TooMany);
            return false;
        }
        out.pipes[out.pipe_count++] = Pipe{pipe_first_stage, stage + 1 - pipe_first_stage, next_link};
        next_link = following;
        stage_open = false;
        return true;
    };

    auto open_stage = [&]() -> bool {
        if (out.stage_count >= MAX_STAGES) {
            b.fail(Error::TooMany);
            return false;
        }
        stage = out.stage_count;
        out.stages[out.stage_count++] = Stage{0};
        stage_open = true;
        return true;
    };

    for (;;) {
        while (detail::is_space(line[b.i])) ++b.i;
        char c = line[b.i];
        if (!c) break;
        if (c == '#') break;
        Link following = Link::First;
        u32 width = 0;
        if (c == ';') { following = Link::Seq; width = 1; }
        else if ((c == '=' || c == '!') && line[b.i + 1] == '>' && (!line[b.i + 2] || detail::is_space(line[b.i + 2]))) {
            following = c == '=' ? Link::Then : Link::Else;
            width = 2;
        }
        if (width) {
            if (!close_pipe(following)) return b.err;
            pipe_first_stage = out.stage_count;
            b.i += width;
            if (!open_stage()) return b.err;
            continue;
        }
        if (c == '|') {
            if (out.stages[stage].args == 0) { b.fail(Error::EmptyCommand); return b.err; }
            ++b.i;
            if (!open_stage()) return b.err;
            continue;
        }
        if (!b.word(stage)) return b.err;
        ++out.stages[stage].args;
    }
    if (stage_open) {
        Stage& st = out.stages[stage];
        if (st.args > 0) {
            if (!close_pipe(Link::First)) return b.err;
        } else if (stage > pipe_first_stage || next_link == Link::Then || next_link == Link::Else) {
            b.fail(Error::EmptyCommand);
            return b.err;
        }
    }
    return Error::Ok;
}

}
}
