#pragma once
#include <cosmos/types.hpp>

#ifndef HELM_PROGRAMS
#define HELM_PROGRAMS "ram:/apps"
#endif

namespace input { struct Key; }
#include <cosmos/nebula.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/helm_parse.hpp>
#include <cosmos/utf8.hpp>

namespace helm {

namespace rows { struct Table; }
namespace undo { struct Journal; }
namespace words { struct Book; }

namespace palette {
constexpr u32 AMBER = 0xFFB347;
constexpr u32 EMBER = 0xFF7B3A;
constexpr u32 ICE = 0x8FD3FF;
constexpr u32 MINT = 0xC0FFC0;
constexpr u32 SAND = 0xE0D080;
constexpr u32 MIST = 0xB0B0C0;
constexpr u32 TEXT = 0xD9DEE8;
}

struct Facts {
    u32 suns;
    const char* storage;
    bool keyboard_ready;
    bool keyboard_irq;
    bool serial_present;
    bool serial_irq;
    bool usb_mode;
    bool disk_mounted;
    const char* disk_note;
};

void set_facts(const Facts& f);
const Facts& facts();
bool spawn();
struct Shell;
Shell* open_shell(bool only_one = true);
Shell* quiet_shell(u32 cols);
void talk(Shell& sh);

struct Sink {
    void (*fn)(void* ctx, const char* data, u32 n);
    void* ctx;
};

class Writer {
public:
    Writer(Sink sink, bool color, bool terminal) : sink_(sink), color_(color), terminal_(terminal) {}
    ~Writer() { flush(); }
    Writer(const Writer&) = delete;
    Writer& operator=(const Writer&) = delete;

    void flush() {
        if (n_ && sink_.fn) sink_.fn(sink_.ctx, buf_, n_);
        n_ = 0;
    }
    void put(char c) {
        if (n_ == sizeof(buf_)) flush();
        buf_[n_++] = c;
        ++total_;
    }
    void str(const char* s) { while (*s) put(*s++); }
    void bytes(const char* s, u64 len) { for (u64 i = 0; i < len; ++i) put(s[i]); }
    void cp(u32 c) {
        char e[4];
        u32 k = utf8::encode(c, e);
        for (u32 i = 0; i < k; ++i) put(e[i]);
    }
    void num(u64 v) {
        char t[24];
        u32 i = 0;
        if (!v) t[i++] = '0';
        while (v) { t[i++] = static_cast<char>('0' + v % 10); v /= 10; }
        while (i) put(t[--i]);
    }
    void pad_num(u64 v, u32 width) {
        u32 digits = 1;
        for (u64 x = v; x >= 10; x /= 10) ++digits;
        for (u32 i = digits; i < width; ++i) put(' ');
        num(v);
    }
    void hex(u64 v, u32 digits) {
        static const char* d = "0123456789abcdef";
        for (u32 i = digits; i-- > 0;) put(d[(v >> (i * 4)) & 15]);
    }
    void spaces(u32 n) { for (u32 i = 0; i < n; ++i) put(' '); }
    void repeat(const char* s, u32 count) { for (u32 i = 0; i < count; ++i) str(s); }
    void pad_to(const char* s, u32 cells) {
        str(s);
        u32 c = utf8::cells(s, static_cast<u32>(cstr::length(s)));
        if (c < cells) spaces(cells - c);
    }
    void rgb(u32 c) {
        if (!color_) return;
        str("\x1b[38;2;");
        num((c >> 16) & 255); put(';'); num((c >> 8) & 255); put(';'); num(c & 255); put('m');
    }
    void reset() { if (color_) str("\x1b[0m"); }
    bool color() const { return color_; }
    bool terminal() const { return terminal_; }
    u64 total() const { return total_; }

private:
    Sink sink_;
    bool color_;
    bool terminal_;
    u32 n_ = 0;
    u64 total_ = 0;
    char buf_[256];
};

constexpr u32 MAX_VARS = 24;
constexpr u32 VAR_NAME = 24;
constexpr u32 VAR_VALUE = 288;
constexpr u32 MAX_NESTING = 6;

struct Var {
    bool used;
    char name[VAR_NAME];
    char value[VAR_VALUE];
};

struct RowScope {
    const rows::Table* table;
    u32 row;
    const char* text;
};

struct Frame {
    const char (*names)[VAR_NAME];
    char** values;
    u32 count;
};

struct Outlet {
    Sink sink;
    bool color;
    bool terminal;
    rows::Table* rows;
};

struct Kept {
    rows::Table* rows;
    u8* text;
    u64 size;
    bool too_long;
};

void keep_key(const input::Key& k);
bool take_kept_key(input::Key& k);

struct Shell {
    lens::text::Cursor cursor;
    nebula::path::Path previous;
    bool has_previous;
    Var vars[MAX_VARS];
    int status;
    Sink terminal;
    bool color;
    u32 cols;
    bool (*interrupt_poll)(void* ctx);
    void* interrupt_ctx;
    u32 poll_count;
    bool aborted;
    u32 depth;
    bool quit;
    const Outlet* outlet;
    const RowScope* row;
    const Frame* frame;
    Kept kept;
    bool keep_nothing;
    bool alone;
    undo::Journal* journal;
    words::Book* book;
    u32 lesson;

    bool poll() {
        if (aborted) return true;
        if (!interrupt_poll) return false;
        if ((++poll_count & 63) != 0) return false;
        if (interrupt_poll(interrupt_ctx)) aborted = true;
        return aborted;
    }
};

void init(Shell& sh, Sink terminal, bool color, u32 cols, const char* start_realm);
void shutdown(Shell& sh);

struct Named {
    const char* key;
    const char* value;
};

struct Io {
    Writer& out;
    Writer& err;
    const u8* in;
    u64 in_size;
    bool has_in;
    const rows::Table* in_rows;
    rows::Table* out_rows;
    const Named* named;
    u32 named_count;
};

using CommandFn = int (*)(Shell& sh, Io& io, u32 argc, char** argv);

constexpr u32 CMD_ROWS = 1u << 0;
constexpr u32 CMD_ANY = 1u << 1;
constexpr u32 CMD_LITERAL = 1u << 2;
constexpr u32 CMD_EXACT = 1u << 3;
constexpr u32 CMD_LITERAL_FIRST = 1u << 4;

struct Command {
    const char* name;
    const char* usage;
    const char* summary;
    CommandFn fn;
    const char* keys = "";
    u32 flags = 0;
    const char* was = nullptr;
    const char* example = nullptr;
};

struct Table {
    const char* title;
    const Command* commands;
    u32 count;
};

constexpr u32 MAX_TABLES = 16;
bool register_table(const Table* table);
const Command* find_command(const char* name);
using ProgramResolver = const Command* (*)(Shell& sh, const char* name);
void set_program_resolver(ProgramResolver resolver);
u32 table_count();
const Table* table_at(u32 index);

void register_builtin_commands();
void register_fs_commands();
void register_text_commands();
void register_row_commands();
void register_word_commands();
void register_calc_commands();
void register_undo_commands();
void register_tour_commands();
void register_show_commands();
void register_disk_commands();
void register_sys_commands();
void print_logo(Writer& w);
void end_of_keys(Shell& sh, Writer& w);
void print_splash(Writer& w);
void print_about(Writer& w, u32 cols);

int run_line(Shell& sh, const char* line);

struct Visit {
    int status;
    bool drew;
    char note[160];
};
Visit visit(Shell& sh, const char* folder, const char* program, u32 argc, char** argv, bool (*show)(const char* what));
int run_block(Shell& sh, Io& io, const char* body, bool pass_input, bool pass_rows);
const Command* resolve(Shell& sh, const char* name);
bool nearest_command(Shell& sh, const char* typed, char* out, u32 cap);

enum class Style : u8 { Plain, Command, Unknown, Option, Text, Value, Link, Brace, Comment };
void style_line(Shell& sh, const char* line, u32 length, Style* out);

namespace words {
const Command* find(Shell& sh, const char* name);
const char* name_at(Shell& sh, u32 index);
void load(Shell& sh);
void release(Shell& sh);
}

namespace undo {
constexpr const char* FOLDER = ".undo";
void next_group(Shell& sh);
bool take(Shell& sh, const char* path, bool tree, nebula::Status* st);
bool save_copy(Shell& sh, const char* path);
void cancel_copy(Shell& sh);
void created(Shell& sh, const char* path);
void moved(Shell& sh, const char* from, const char* to);
void match_times(Shell& sh, const char* from, const char* to);
void forget(Shell& sh, const char* realm);
void sweep(Shell& sh);
void begin_names(u64 from);
void release(Shell& sh);
}

namespace calc {
constexpr u32 ANSWER_BYTES = 96;
bool evaluate(const char* text, u64 now_ms, char* out, u32 cap, const char** why);
}

void tour_after(Shell& sh, Writer& w, const char* line);

const char* var_get(const Shell& sh, const char* name);
bool var_set(Shell& sh, const char* name, const char* value);
bool var_unset(Shell& sh, const char* name);
bool var_reserved(const char* name);

bool glob_match(const char* pattern, const char* name);
void mark_wildcards(const char* in, char* out, u32 cap);

struct Completion {
    u32 start;
    char insert[320];
    u32 count;
    char* names;
    u32 names_bytes;
    bool unique;
    bool is_command;
};

bool complete(Shell& sh, const char* line, u32 cursor, Completion* out);
void release(Completion& c);

enum class Flag : u8 { Absent, Yes, No, Bad };

const char* opt(const Io& io, const char* key);
Flag opt_flag(const Io& io, const char* key);
bool opt_yes(const Io& io, const char* key);
bool opt_u64(const Io& io, const char* key, u64* out);
bool opt_bool(Io& io, const char* key, bool* out);
bool opt_num(Io& io, const char* key, u64* out);

bool parse_u64(const char* s, u64* out);

using InputFn = void (*)(const char* name, const u8* data, u64 size, void* ctx);
int for_each_input(Shell& sh, Io& io, u32 argc, char** argv, u32 first, InputFn fn, void* ctx);

void write_safe(Writer& w, const u8* data, u64 size);
void print_status(Io& io, const char* what, const char* subject, nebula::Status st);
void print_error(Io& io, const char* message);
int code_of(nebula::Status st);

void format_time(u64 ms, char* out);
void print_size(Writer& w, u64 bytes);

}
