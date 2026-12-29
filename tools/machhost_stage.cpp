#include "pehost_stage.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern "C" const char* strrchr(const char*, int);

/// A desk for programs that bring their own process: real sockets and real shared memory on their side, the stage on ours.
namespace {

using stage::Kind;
using stage::Thing;

struct Wire {
    int fd;
    Thing end;
};
Wire g_wires[stage::MOST_LINES];
pid_t g_child = 0;
int g_status = -1;
int g_desk = -1;

u8* map(u64 bytes) {
    void* p = mmap(nullptr, static_cast<size_t>(bytes), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : static_cast<u8*>(p);
}
u8* load(const char* path, u64* bytes) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat s;
    if (fd < 0 || fstat(fd, &s) != 0) return nullptr;
    *bytes = static_cast<u64>(s.st_size);
    u8* at = map(*bytes + 1);
    for (u64 done = 0; at && done < *bytes;) {
        const ssize_t n = read(fd, at + done, static_cast<size_t>(*bytes - done));
        if (n <= 0) return nullptr;
        done += static_cast<u64>(n);
    }
    close(fd);
    return at;
}
bool save(const char* path, const u8* head, u64 head_bytes, const u8* body, u64 body_bytes) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    const bool fine = fwrite(head, 1, static_cast<size_t>(head_bytes), f) == head_bytes && fwrite(body, 1, static_cast<size_t>(body_bytes), f) == body_bytes;
    return fclose(f) == 0 && fine;
}
u64 now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<u64>(t.tv_sec) * 1000 + static_cast<u64>(t.tv_nsec) / 1000000;
}
void say(const char* text, u64 bytes) { (void)!write(1, text, static_cast<size_t>(bytes)); }
[[noreturn]] void stop(u32 code) {
    if (g_child > 0) kill(g_child, SIGKILL);
    exit(static_cast<int>(code));
}
constexpr stage::Door DOOR{ &map, [](u8* at, u64 bytes) { munmap(at, static_cast<size_t>(bytes)); }, &now, [] { usleep(1000); }, &load, &save, &say, &stop };

Thing object_from(int fd) {
    struct stat s;
    if (fstat(fd, &s) != 0 || s.st_size <= 0) return {};
    const u64 whole = (static_cast<u64>(s.st_size) + 4095) & ~4095ull;
    void* at = mmap(nullptr, static_cast<size_t>(whole), PROT_READ, MAP_SHARED, fd, 0);
    if (at == MAP_FAILED) return {};
    for (u32 i = 0; i < stage::MOST_OBJECTS; ++i)
        if (!stage::g.objects[i].holds) {
            stage::g.objects[i] = { static_cast<u8*>(at), whole, 1 };
            return { Kind::Object, 0, static_cast<u16>(i) };
        }
    return {};
}
int fd_from(Thing t) {
    const stage::Object& o = stage::g.objects[t.index];
    const int fd = memfd_create("given", MFD_CLOEXEC);
    for (u64 done = 0; fd >= 0 && done < o.bytes;) {
        const ssize_t n = write(fd, o.at + done, static_cast<size_t>(o.bytes - done));
        if (n <= 0) break;
        done += static_cast<u64>(n);
    }
    return fd;
}
/// A socket the program hands over becomes the far end of a line of the stage.
Thing line_from(int fd) {
    Thing a{}, b{};
    if (!stage::make_line(&a, &b)) return {};
    for (Wire& w : g_wires)
        if (w.end.kind == Kind::None) {
            w = { fd, a };
            return b;
        }
    return {};
}

ssize_t take(int from, u8 (&b)[stage::MOST_BYTES], int* given) {
    iovec part{ b, sizeof(b) };
    alignas(cmsghdr) char extra[CMSG_SPACE(sizeof(int))];
    msghdr m{};
    m.msg_iov = &part;
    m.msg_iovlen = 1;
    m.msg_control = extra;
    m.msg_controllen = sizeof(extra);
    *given = -1;
    const ssize_t n = recvmsg(from, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (const cmsghdr* c = n > 0 ? CMSG_FIRSTHDR(&m) : nullptr; c && c->cmsg_type == SCM_RIGHTS) memcpy(given, CMSG_DATA(c), sizeof(int));
    return n;
}
bool give(int to, const u8* b, u64 n, int given) {
    iovec part{ const_cast<u8*>(b), static_cast<size_t>(n) };
    alignas(cmsghdr) char extra[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &part;
    m.msg_iovlen = 1;
    if (given >= 0) {
        m.msg_control = extra;
        m.msg_controllen = sizeof(extra);
        cmsghdr* c = CMSG_FIRSTHDR(&m);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &given, sizeof(int));
    }
    return sendmsg(to, &m, MSG_NOSIGNAL | MSG_DONTWAIT) >= 0;
}

void drop(Wire& w) {
    close(w.fd);
    const Thing end = w.end;
    w = Wire{ -1, {} };
    stage::release(end);
}
Thing enclosed(int fd, bool is_line) {
    if (fd < 0) return {};
    if (is_line) return line_from(fd);
    const Thing t = object_from(fd);
    close(fd);
    return t;
}
/// Carries every word that waits, both ways.
bool carry() {
    bool any = false;
    u8 b[stage::MOST_BYTES];
    int fd = -1;
    for (ssize_t n; g_desk >= 0 && (n = take(g_desk, b, &fd)) > 0;) {
        stage::on_desk(b, static_cast<u32>(n), enclosed(fd, true));
        any = true;
    }
    for (u32 i = 0; i < stage::MOST_LINES; ++i) {
        Wire& w = g_wires[i];
        while (w.end.kind == Kind::End) {
            const ssize_t n = take(w.fd, b, &fd);
            if (n < 0) break;
            any = true;
            if (n == 0) {
                drop(w);
                break;
            }
            const Thing given = enclosed(fd, b[0] == 'J');
            if (stage::push(w.end, b, static_cast<u64>(n), given) != 0) stage::release(given);
            stage::tend();
        }
    }
    stage::tend();
    for (Wire& w : g_wires) {
        if (w.end.kind != Kind::End) continue;
        stage::Line& l = stage::g.lines[w.end.index];
        const u32 s = w.end.side;
        while (l.count[s]) {
            const stage::Note& note = l.notes[s][l.first[s]];
            const int out = note.given.kind == Kind::Object ? fd_from(note.given) : -1;
            const bool sent = give(w.fd, note.b, note.bytes, out);
            if (out >= 0) close(out);
            if (!sent && errno == EAGAIN) break;
            stage::release(note.given);
            l.first[s] = (l.first[s] + 1) % stage::DEPTH;
            --l.count[s];
            any = true;
        }
        if (!l.count[s] && !l.open[s ^ 1]) drop(w);
    }
    if (any) stage::g.traffic = now();
    return any;
}

/// True when no thread of the program is at work.
bool rests() {
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/task", g_child);
    DIR* d = opendir(path);
    if (!d) return true;
    bool quiet = true;
    while (const dirent* e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        char stat[96], text[256];
        snprintf(stat, sizeof(stat), "/proc/%d/task/%.20s/stat", g_child, e->d_name);
        const int fd = open(stat, O_RDONLY | O_CLOEXEC);
        const ssize_t n = fd < 0 ? 0 : read(fd, text, sizeof(text) - 1);
        if (fd >= 0) close(fd);
        text[n > 0 ? n : 0] = 0;
        const char* after = strrchr(text, ')');
        if (after && after[1] == ' ' && after[2] != 'S' && after[2] != 'Z') quiet = false;
    }
    closedir(d);
    return quiet;
}

int g_stop[2];
void on_child(int) { (void)!write(g_stop[1], "x", 1); }

}

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: machhost_stage SCRIPT LETTERS PROGRAM [ARGS]\n");
        return 2;
    }
    pehost::Runtime none{};
    if (!stage::open(none, DOOR, argv[1], argv[2])) {
        fprintf(stderr, "machhost_stage: cannot read the script or the letters\n");
        return 2;
    }
    for (Wire& w : g_wires) w.fd = -1;
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends) != 0 || pipe2(g_stop, O_CLOEXEC | O_NONBLOCK) != 0) return 2;
    g_desk = ends[0];
    signal(SIGCHLD, &on_child);
    g_child = fork();
    if (g_child == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        const int fd = fcntl(ends[1], F_DUPFD, 100);
        char number[16];
        snprintf(number, sizeof(number), "%d", fd);
        setenv("APHELION_PANES", number, 1);
        execv(argv[3], argv + 3);
        _exit(127);
    }
    close(ends[1]);
    u32 quiet = 0;
    for (;;) {
        pollfd list[stage::MOST_LINES + 2];
        nfds_t n = 0;
        list[n++] = { g_stop[0], POLLIN, 0 };
        list[n++] = { g_desk, POLLIN, 0 };
        for (const Wire& w : g_wires)
            if (w.end.kind == Kind::End) list[n++] = { w.fd, POLLIN, 0 };
        poll(list, n, 2);
        const bool busy = carry();
        int status = 0;
        if (waitpid(g_child, &status, WNOHANG) == g_child) {
            while (carry()) {}
            g_status = status;
            break;
        }
        quiet = busy || !rests() ? 0 : quiet + 1;
        if (quiet >= 2) stage::beat();
    }
    const u32 failures = stage::finish();
    if (WIFSIGNALED(g_status)) {
        printf("stage: the program was ended by signal %d\n", WTERMSIG(g_status));
        return 128 + WTERMSIG(g_status);
    }
    return failures ? 1 : WEXITSTATUS(g_status);
}
