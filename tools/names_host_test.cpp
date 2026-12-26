#include "../userland/include/names.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <arpa/nameser.h>
#include <cstdio>
#include <cstring>
#include <random>
#include <resolv.h>
#include <string>
#include <vector>

static std::mt19937 dice(20261225);
static u32 below(u32 n) { return static_cast<u32>(dice() % n); }
static int checks = 0, failed = 0;

static void expect(bool good, const char* what) {
    ++checks;
    if (!good) ++failed;
    printf("%-100s %s\n", what, good ? "ok" : "FAIL");
}

using Bytes = std::vector<u8>;

static std::string any_name(bool wild) {
    static const char* const letters = "abcXYZ019-_";
    std::string s;
    const u32 labels = 1 + below(wild ? 9 : 4);
    for (u32 i = 0; i < labels; ++i) {
        if (i) s += '.';
        const u32 n = wild && below(20) == 0 ? 62 + below(4) : wild && below(30) == 0 ? 0 : 1 + below(wild ? 40 : 8);
        for (u32 k = 0; k < n; ++k) s += letters[below(11)];
    }
    if (below(6) == 0) s += '.';
    return s;
}

static std::string without_dot(std::string s) {
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

static void numbers_test() {
    u32 wrong[5] = {};
    static const char* const parts[] = { "0", "1", "255", "256", "00", "010", "0x7f", "0xg", ".", "..", ":", "::", "a", "ffff", "10000", " ", "-", "1.2.3.4", "127.0.0.1", "65536", "4294967295", "4294967296", "fe80", "x", "08", "%", "\t", "0xffffffff" };
    for (u32 i = 0; i < 400000; ++i) {
        std::string s;
        for (u32 n = below(9); n; --n) {
            s += parts[below(28)];
            if (below(2)) s += below(2) ? "." : ":";
        }
        u8 a[16] = {}, b[16] = {};
        bool x = names::dotted(s.c_str(), a), y = inet_pton(AF_INET, s.c_str(), b) == 1;
        wrong[0] += x != y || (x && memcmp(a, b, 4));
        x = names::number(s.c_str(), a);
        in_addr in{};
        y = inet_aton(s.c_str(), &in);
        wrong[1] += x != y || (x && memcmp(a, &in, 4));
        x = names::long_number(s.c_str(), a);
        y = inet_pton(AF_INET6, s.c_str(), b) == 1;
        if (x != y || (x && memcmp(a, b, 16))) {
            if (!wrong[2]++) printf("    \"%s\": %d here, %d there\n", s.c_str(), x, y);
        }
        for (u32 k = 0; k < 16; ++k) a[k] = below(3) ? 0 : static_cast<u8>(dice());
        if (below(4) == 0) a[10] = a[11] = 0xFF;
        char ours[64], theirs[64];
        names::show(a, ours);
        inet_ntop(AF_INET, a, theirs, sizeof(theirs));
        wrong[3] += strcmp(ours, theirs) != 0;
        const u32 n = names::show_long(a, ours);
        inet_ntop(AF_INET6, a, theirs, sizeof(theirs));
        if ((strcmp(ours, theirs) || n != strlen(ours)) && !wrong[4]++) printf("    %s here, %s there\n", ours, theirs);
    }
    expect(!wrong[0], "400,000 strict addresses are read as the C library reads them");
    expect(!wrong[1], "400,000 loose ones too");
    expect(!wrong[2], "400,000 of the newer kind too");
    expect(!wrong[3] && !wrong[4], "and 400,000 of each are written alike");
}

static void question_test() {
    u32 wrong = 0, made = 0;
    for (u32 i = 0; i < 200000; ++i) {
        const std::string s = any_name(true);
        u8 ours[names::MOST_QUESTION], theirs[512];
        const u32 n = names::question(s.c_str(), static_cast<u16>(i), ours);
        const int m = s == "." || s.empty() ? -1 : res_mkquery(ns_o_query, s.c_str(), ns_c_in, ns_t_a, nullptr, 0, nullptr, theirs, sizeof(theirs));
        if (m > 0) theirs[0] = static_cast<u8>(i >> 8), theirs[1] = static_cast<u8>(i), theirs[2] = 1, theirs[3] = 0;
        made += n != 0;
        if ((n != 0) != (m > 0) || (n && (n != static_cast<u32>(m) || memcmp(ours, theirs, n)))) {
            if (!wrong++) printf("    \"%s\": %u bytes here, %d there\n", s.c_str(), n, m);
        }
    }
    expect(!wrong && made > 100000, "200,000 questions are written as the C library writes them, or refused as it refuses them");
}

struct Writer {
    Bytes b;
    std::vector<std::pair<std::string, u32>> known;

    void word(u32 v) {
        b.push_back(static_cast<u8>(v >> 8));
        b.push_back(static_cast<u8>(v));
    }
    void name(std::string s) {
        s = without_dot(s);
        while (!s.empty()) {
            if (below(4))
                for (const auto& [text, at] : known)
                    if (text == s && at < 0x4000) return word(0xC000 | at);
            known.push_back({ s, static_cast<u32>(b.size()) });
            const size_t dot = s.find('.');
            const std::string one = s.substr(0, dot);
            b.push_back(static_cast<u8>(one.size()));
            for (char c : one) b.push_back(static_cast<u8>(below(5) ? c : toupper(c)));
            s = dot == std::string::npos ? "" : s.substr(dot + 1);
        }
        b.push_back(0);
    }
};

static Bytes reply(const std::string& asked, u16 id, u32 code, const std::vector<std::string>& chain, u32 addresses, bool shuffled, u32 flags) {
    Writer w;
    w.word(id);
    w.b.push_back(static_cast<u8>(0x81 | flags));
    w.b.push_back(static_cast<u8>(0x80 | code));
    w.word(1);
    const u32 noise = below(3);
    w.word(static_cast<u32>(chain.size()) - 1 + addresses + noise);
    w.word(0);
    w.word(0);
    w.name(asked);
    w.word(1);
    w.word(1);
    struct Record { u32 kind, which; };
    std::vector<Record> all;
    for (u32 i = 0; i + 1 < chain.size(); ++i) all.push_back({ 5, i });
    for (u32 i = 0; i < addresses; ++i) all.push_back({ 1, i });
    for (u32 i = 0; i < noise; ++i) all.insert(all.begin() + below(static_cast<u32>(all.size()) + 1), { 16, i });
    if (shuffled) std::shuffle(all.begin(), all.end(), dice);
    for (const Record& r : all) {
        w.name(r.kind == 1 ? chain.back() : chain[r.kind == 5 ? r.which : 0]);
        w.word(r.kind);
        w.word(1);
        w.word(0);
        w.word(300);
        const size_t at = w.b.size();
        w.word(0);
        if (r.kind == 5) w.name(chain[r.which + 1]);
        else if (r.kind == 1) for (u8 v : { 10, 0, 0, static_cast<int>(r.which) }) w.b.push_back(v);
        else for (u32 i = below(40); i; --i) w.b.push_back(static_cast<u8>(dice()));
        const u32 n = static_cast<u32>(w.b.size() - at - 2);
        w.b[at] = static_cast<u8>(n >> 8);
        w.b[at + 1] = static_cast<u8>(n);
    }
    return w.b;
}

static void answer_test() {
    u32 wrong = 0, crooked = 0;
    for (u32 i = 0; i < 100000; ++i) {
        std::string first = without_dot(any_name(false));
        std::vector<std::string> chain{ first };
        for (u32 k = below(5); k; --k) chain.push_back("n" + std::to_string(chain.size()) + "." + without_dot(any_name(false)));
        const u32 addresses = below(5), code = addresses ? 0 : below(3) ? 0 : 3;
        const Bytes b = reply(first, static_cast<u16>(i), code, chain, addresses, below(2), 0);
        u8 asked[names::MOST_QUESTION];
        const u32 n = names::question(first.c_str(), static_cast<u16>(i), asked);
        names::Answer a;
        std::vector<u8> tight(b);
        names::read(tight.data(), static_cast<u32>(tight.size()), asked, n, &a);
        std::vector<bool> seen(8);
        for (u32 k = 0; k < a.count && a.count <= 8; ++k) seen[a.ip[k][3]] = a.ip[k][0] == 10;
        u32 whole = 0;
        for (bool s : seen) whole += s;
        const names::Say want = addresses ? names::Say::Found : code ? names::Say::NoSuchName : names::Say::NoAddress;
        if (a.say != want || a.count != addresses || whole != addresses || !names::same(a.name, chain.back().c_str())) {
            if (!wrong++) printf("    %u: said %u, %u of %u, %s for %s\n", i, static_cast<u32>(a.say), a.count, addresses, a.name, chain.back().c_str());
        }
        for (u32 k = 0; k < 20; ++k) {
            Bytes bad(b);
            const u32 how = below(4);
            if (how == 0) bad.resize(below(static_cast<u32>(bad.size()) + 1));
            else for (u32 j = 1 + below(how == 1 ? 1 : 6); j; --j) bad[how == 3 ? below(12) : below(static_cast<u32>(bad.size()))] = below(3) ? static_cast<u8>(dice()) : 0xC0;
            bad.shrink_to_fit();
            names::read(bad.data(), static_cast<u32>(bad.size()), asked, n, &a);
            crooked += a.count > names::MOST_FOUND || (a.count != 0) != (a.say == names::Say::Found) || strnlen(a.name, sizeof(a.name)) == sizeof(a.name);
        }
    }
    expect(!wrong, "100,000 answers with aliases, noise and any order give the right addresses");
    expect(!crooked, "2,000,000 broken ones are read without leaving their bounds");
    u8 asked[names::MOST_QUESTION];
    names::Answer a;
    const u32 n = names::question("a.b", 7, asked);
    const std::vector<std::string> one{ "a.b" }, circle{ "a.b", "c.d", "a.b", "c.d" };
    auto say = [&](const Bytes& b) {
        names::read(b.data(), static_cast<u32>(b.size()), asked, n, &a);
        return a.say;
    };
    expect(say(reply("a.b", 8, 0, one, 1, false, 0)) == names::Say::NotMine && say(reply("a.c", 7, 0, { "a.c" }, 1, false, 0)) == names::Say::NotMine, "an answer to another question is not taken");
    expect(say(reply("a.b", 7, 2, one, 0, false, 0)) == names::Say::TryAgain && say(reply("a.b", 7, 5, one, 0, false, 0)) == names::Say::TryAgain && say(reply("a.b", 7, 4, one, 0, false, 0)) == names::Say::Nonsense, "a server in trouble is told from a name that is not there");
    expect(say(reply("a.b", 7, 0, circle, 0, false, 0)) == names::Say::NoAddress, "aliases that go in a circle come to an end");
    expect(say(reply("a.b", 7, 0, one, 0, false, 2)) == names::Say::TryAgain && say(reply("a.b", 7, 0, one, 2, false, 2)) == names::Say::Found, "a shortened answer is used for what it holds");
    expect(say(reply("a.b", 7, 0, one, 60, false, 0)) == names::Say::Found && a.count == names::MOST_FOUND, "more addresses than there is room for are cut");
}

static void service_test() {
    u32 port = 0;
    expect(names::service_named("HTTP", true, false)->port == 80 && !names::service_named("http", false, true) && !names::service_named("htt", true, true) && !strcmp(names::service_at(53, false, true)->name, "domain") && !names::service_at(81, true, true), "services are found by name and by port");
    expect(names::port_number("65535", &port) && port == 65535 && !names::port_number("65536", &port) && !names::port_number("", &port) && !names::port_number("8o", &port) && !names::port_number("-1", &port), "ports are read strictly");
}

int main() {
    numbers_test();
    question_test();
    answer_test();
    service_test();
    printf("names: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
