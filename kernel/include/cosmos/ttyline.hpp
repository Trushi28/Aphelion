#pragma once
#include <cosmos/types.hpp>
#include <cosmos/utf8.hpp>

namespace ttyline {

struct Settings {
    bool canonical;
    bool signals;
    bool extended;
    bool echo;
    bool echo_erase;
    bool echo_kill;
    bool erase_on_kill;
    bool echo_newline;
    bool echo_control;
    bool keep_on_signal;
    bool cr_to_newline;
    bool newline_to_cr;
    bool ignore_cr;
    bool flow;
    bool drop_escapes;
    u8 interrupt;
    u8 quit;
    u8 suspend;
    u8 erase;
    u8 kill;
    u8 end;
    u8 end_too;
    u8 word_erase;
    u8 reprint;
    u8 literal;
};

constexpr Settings COOKED{ true, true, true, true, true, true, true, false, true, false, true, false, false, true, true, 3, 28, 0, 127, 21, 4, 26, 23, 18, 22 };

enum class Event : u8 { None, Interrupt, Quit, Suspend };

class Line {
public:
    static constexpr u32 ROOM = 4096;
    static constexpr u32 EDIT = 1024;

    bool readable() const { return used_ != 0; }
    u32 waiting() const {
        u32 n = 0;
        for (u32 i = 0; i < used_; ++i) n += at(i) & END_ONLY ? 0 : 1;
        return n;
    }

    void flush() {
        used_ = first_ = edit_ = 0;
        escape_ = 0;
        raw_begun_ = false;
    }

    void settings_changed(const Settings& was, const Settings& now) {
        if (was.canonical == now.canonical) return;
        u32 kept = 0;
        for (u32 i = 0; i < used_; ++i) {
            const u16 item = at(i);
            if (!(item & END_ONLY)) ready_[(first_ + kept++) % ROOM] = item & 0xFF;
        }
        used_ = kept;
        for (u32 i = 0; i < edit_; ++i) push(text_[i]);
        edit_ = 0;
        literal_ = false;
        raw_begun_ = !now.canonical && used_;
        if (now.canonical && used_) ready_[(first_ + used_ - 1) % ROOM] |= END;
    }

    u32 read(u8* out, u32 cap, bool canonical) {
        u32 n = 0;
        while (used_ && n < cap) {
            const u16 item = at(0);
            if (item & END_ONLY) {
                if (n) break;
                pop();
                if (canonical) return 0;
                continue;
            }
            out[n++] = static_cast<u8>(item);
            pop();
            if (canonical && (item & END)) break;
        }
        return n;
    }

    void wrote(const char* text, u32 n) {
        for (u32 i = 0; i < n; ++i) {
            const u8 c = static_cast<u8>(text[i]);
            if (c == '\n' || c == '\r') base_ = column_ = 0;
            else if (c == '\b') column_ -= column_ ? 1 : 0;
            else if (c == '\t') column_ = (column_ / 8 + 1) * 8;
            else if (c >= 0x20 && c != 0x7F && (c & 0xC0) != 0x80) ++column_;
        }
    }

    template <class Echo>
    Event feed(u8 c, const Settings& s, Echo&& out) {
        auto echo = [&](const char* text, u32 n) {
            wrote(text, n);
            out(text, n);
        };
        if (literal_) {
            literal_ = false;
            add(c, s, echo);
            return Event::None;
        }
        if (s.drop_escapes && dropped(c)) return Event::None;
        const bool turned = c == '\r' && !s.ignore_cr && s.cr_to_newline;
        if (c == '\r') {
            if (s.ignore_cr) return Event::None;
            if (s.cr_to_newline) c = '\n';
        } else if (c == '\n' && s.newline_to_cr) {
            c = '\r';
        }
        if (s.flow && (c == 0x11 || c == 0x13)) return Event::None;
        if (s.signals && c) {
            Event e = c == s.interrupt ? Event::Interrupt : c == s.quit ? Event::Quit : c == s.suspend ? Event::Suspend : Event::None;
            if (e != Event::None) {
                if (!s.keep_on_signal) flush();
                if (s.echo) show(c, s, echo);
                return e;
            }
        }
        if (!s.canonical) {
            if (s.echo && !turned) begin_raw();
            raw_begun_ = true;
            push(c);
            if (s.echo && turned) echo("\n", 1);
            else if (s.echo) show(c, s, echo);
            return Event::None;
        }
        if (c && (c == s.erase || c == s.kill || (s.extended && c == s.word_erase))) {
            rub_out(c == s.erase ? Rub::One : c == s.kill ? Rub::All : Rub::Word, s, echo);
            return Event::None;
        }
        if (c && s.extended && c == s.literal) {
            literal_ = true;
            if (s.echo && s.echo_control) echo("^\b", 2);
            return Event::None;
        }
        if (c && s.extended && s.echo && c == s.reprint) {
            show(c, s, echo);
            echo("\n", 1);
            for (u32 i = 0; i < edit_; ++i) show(text_[i], s, echo);
            return Event::None;
        }
        if (c == '\n') {
            if (s.echo || s.echo_newline) echo("\n", 1);
            commit(c);
            return Event::None;
        }
        if (c && (c == s.end || c == s.end_too)) {
            if (edit_) {
                const u8 last = text_[--edit_];
                commit(last);
            } else if (used_ < ROOM) {
                push_item(END_ONLY);
            }
            return Event::None;
        }
        add(c, s, echo);
        return Event::None;
    }

private:
    static constexpr u16 END = 0x100;
    static constexpr u16 END_ONLY = 0x200;
    enum class Rub { One, Word, All };

    u16 at(u32 i) const { return ready_[(first_ + i) % ROOM]; }
    void pop() { first_ = (first_ + 1) % ROOM; --used_; }
    void push_item(u16 item) { if (used_ < ROOM) ready_[(first_ + used_++) % ROOM] = item; }
    void push(u8 c) { push_item(c); }
    void begin_raw() { if (!raw_begun_) base_ = column_; }

    void commit(u8 last) {
        if (used_ + edit_ + 1 <= ROOM) {
            for (u32 i = 0; i < edit_; ++i) push(text_[i]);
            push_item(static_cast<u16>(last | END));
        }
        edit_ = 0;
    }

    bool dropped(u8 c) {
        if (escape_ == 0) {
            if (c != 0x1B) return false;
            escape_ = 1;
            return true;
        }
        if (escape_ == 1) {
            escape_ = c == '[' || c == 'O' ? 2 : 0;
            return true;
        }
        if (c >= 0x40 && c <= 0x7E) escape_ = 0;
        return true;
    }

    template <class Echo>
    void show(u8 c, const Settings& s, Echo&& echo) {
        const bool control = (c < 0x20 && c != '\t') || c == 0x7F;
        const char pair[2] = { '^', static_cast<char>(c ^ 0x40) };
        if (control && s.echo_control) echo(pair, 2);
        else echo(reinterpret_cast<const char*>(&c), 1);
    }

    template <class Echo>
    void add(u8 c, const Settings& s, Echo&& echo) {
        if (s.canonical && !edit_ && s.echo) base_ = column_;
        if (!s.canonical && s.echo) begin_raw();
        raw_begun_ = !s.canonical;
        if (!s.canonical) push(c);
        else if (edit_ < EDIT) text_[edit_++] = c;
        else return;
        if (!s.echo) return;
        show(c, s, echo);
    }

    static bool in_word(u8 c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80; }

    u32 cells_from(u32 at, const Settings& s) const {
        const u8 c = text_[at];
        if (c < 0x20 || c == 0x7F) return s.echo_control ? 2 : 0;
        if (c < 0x80) return 1;
        return utf8::cells(reinterpret_cast<const char*>(text_ + at), edit_ - at);
    }

    template <class Echo>
    void rub_out(Rub how, const Settings& s, Echo&& echo) {
        if (!edit_) return;
        const bool visible = s.echo && (s.echo_erase || how == Rub::Word);
        if (how == Rub::All && !(visible && s.echo_kill && s.erase_on_kill)) {
            edit_ = 0;
            if (!s.echo) return;
            show(s.kill, s, echo);
            if (s.echo_kill) echo("\n", 1);
            return;
        }
        bool seen = false;
        while (edit_) {
            u32 at = edit_ - 1;
            while (at && (text_[at] & 0xC0) == 0x80) --at;
            if (how == Rub::Word) {
                if (in_word(text_[at])) seen = true;
                else if (seen) return;
            }
            const u8 gone = text_[at];
            const u32 cells = cells_from(at, s);
            edit_ = at;
            if (visible && gone == '\t') back_over_tab(s, echo);
            else if (visible) for (u32 i = 0; i < cells; ++i) echo("\b \b", 3);
            else if (s.echo) show(s.erase, s, echo);
            if (how == Rub::One) return;
        }
    }

    u32 column_of(u32 end, const Settings& s) const {
        u32 column = base_;
        for (u32 i = 0; i < end;) {
            const u8 c = text_[i];
            u32 next = i + 1;
            while (next < end && (text_[next] & 0xC0) == 0x80) ++next;
            if (c == '\t') column = (column / 8 + 1) * 8;
            else column += c < 0x20 || c == 0x7F ? (s.echo_control ? 2 : 0) : c < 0x80 ? 1 : utf8::cells(reinterpret_cast<const char*>(text_ + i), next - i);
            i = next;
        }
        return column;
    }

    template <class Echo>
    void back_over_tab(const Settings& s, Echo&& echo) {
        for (u32 n = 8 - column_of(edit_, s) % 8; n; --n) echo("\b", 1);
    }

    u16 ready_[ROOM] = {};
    u32 first_ = 0;
    u32 used_ = 0;
    u8 text_[EDIT] = {};
    u32 edit_ = 0;
    u32 base_ = 0;
    u32 column_ = 0;
    bool literal_ = false;
    bool raw_begun_ = false;
    u8 escape_ = 0;
};

inline u32 encode_key(u32 cp, u8 sym_final, u8 sym_number, bool shift, bool alt, bool ctrl, bool app_keys, u8* out) {
    u32 n = 0;
    if (sym_final || sym_number) {
        const u8 mods = static_cast<u8>(1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0));
        out[n++] = 0x1B;
        if (sym_final && !sym_number && mods == 1) {
            const bool function = sym_final >= 'P' && sym_final <= 'S';
            out[n++] = app_keys || function ? 'O' : '[';
            out[n++] = sym_final;
            return n;
        }
        out[n++] = '[';
        const u8 number = sym_number ? sym_number : 1;
        if (number >= 10) out[n++] = static_cast<u8>('0' + number / 10);
        out[n++] = static_cast<u8>('0' + number % 10);
        if (mods > 1) {
            out[n++] = ';';
            out[n++] = static_cast<u8>('0' + mods);
        }
        out[n++] = sym_final ? sym_final : '~';
        return n;
    }
    if (alt) out[n++] = 0x1B;
    if (ctrl && cp < 0x80) {
        out[n++] = cp == ' ' ? 0 : cp == '?' ? 0x7F : static_cast<u8>(cp & 0x1F);
        return n;
    }
    return n + utf8::encode(cp, reinterpret_cast<char*>(out + n));
}

}
