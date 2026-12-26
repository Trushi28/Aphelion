#include "mac.h"

typedef unsigned socklen_t;
struct sockaddr_in { uint8_t len, family; uint16_t port; uint32_t ip; char zero[8]; };
struct addrinfo { int flags, family, type, protocol; socklen_t length; char* name; struct sockaddr_in* address; struct addrinfo* next; };
struct hostent { char* name; char** aliases; int family, length; char** list; };
struct servent { char* name; char** aliases; int port; char* protocol; };
struct msghdr { void* name; socklen_t name_bytes; struct iovec { void* base; size_t bytes; }* parts; int count; void* control; socklen_t control_bytes; int flags; };
enum { AF_UNIX = 1, AF_INET = 2, AF_INET6 = 30, STREAM = 1, DGRAM = 2, SOL_SOCKET = 0xFFFF, REUSEADDR = 4, NOSIGPIPE = 0x1022, RCVTIMEO = 0x1006, SOERROR = 0x1007, SNDBUF = 0x1001, LINGERS = 0x80, LINGERSEC = 0x1080, DONTWAIT = 0x80, PEEK = 2, WAITALL = 0x40, NONBLOCK = 4, SETFL = 4, GETFL = 3,
       ENOTSOCK = 38, ENOPROTOOPT = 42, EADDRINUSE = 48, ENOTCONN = 57, ECONNREFUSED = 61, EPIPE = 32, EINPROGRESS = 36, EVREAD = -1, EVADD = 1, EVDELETE = 2, EVEOF = 0x8000 };
int socket(int, int, int), socketpair(int, int, int, int*), bind(int, const void*, socklen_t), listen(int, int), accept(int, void*, socklen_t*), connect(int, const void*, socklen_t), shutdown(int, int);
int setsockopt(int, int, int, const void*, socklen_t), getsockopt(int, int, int, void*, socklen_t*), getsockname(int, void*, socklen_t*), getpeername(int, void*, socklen_t*);
ssize_t send(int, const void*, size_t, int), recv(int, void*, size_t, int), sendto(int, const void*, size_t, int, const void*, socklen_t), recvfrom(int, void*, size_t, int, void*, socklen_t*), sendmsg(int, const struct msghdr*, int), recvmsg(int, struct msghdr*, int);
int getaddrinfo(const char*, const char*, const struct addrinfo*, struct addrinfo**), getnameinfo(const void*, socklen_t, char*, socklen_t, char*, socklen_t, int);
void freeaddrinfo(struct addrinfo*);
const char *gai_strerror(int), *inet_ntop(int, const void*, char*, socklen_t);
struct hostent* gethostbyname(const char*);
struct servent* getservbyname(const char*, const char*);
int inet_pton(int, const char*, void*), inet_aton(const char*, void*), sendfile(int, int, off_t, off_t*, void*, int);
char* inet_ntoa(uint32_t);
extern int h_errno;
#define htons(v) __builtin_bswap16(v)
#define LOOPBACK 0x0100007Fu

static int failures, checks;
static void check(int good, const char* what) {
    ++checks;
    if (good) return;
    ++failures;
    printf("FAIL %s (errno %d)\n", what, errno);
}

static int reach(const char* host, const char* port) {
    struct addrinfo want = { .family = AF_INET, .type = STREAM }, *found = NULL;
    const int e = getaddrinfo(host, port, &want, &found);
    if (e) {
        printf("net: %s: %s\n", host, gai_strerror(e));
        exit(1);
    }
    int s = -1;
    for (struct addrinfo* a = found; a && s < 0; a = a->next) {
        s = socket(a->family, a->type, a->protocol);
        if (connect(s, a->address, a->length) == 0) break;
        const int why = errno;
        close(s);
        errno = why;
        s = -1;
    }
    freeaddrinfo(found);
    if (s < 0) {
        printf("net: %s: %s\n", host, strerror(errno));
        exit(1);
    }
    return s;
}

static int get(const char* host, const char* port, const char* path, const char* to) {
    const int s = reach(host, port);
    static char block[60000];
    const int n = snprintf(block, sizeof block, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    if (send(s, block, n, 0) != n) return 1;
    long length = -1, had = 0, held = 0;
    char* body = NULL;
    while (!body) {
        const ssize_t got = recv(s, block + held, sizeof block - 1 - held, 0);
        if (got <= 0) return 1;
        held += got;
        block[held] = 0;
        body = strstr(block, "\r\n\r\n");
    }
    body += 4;
    char* where = strstr(block, "Content-Length: ");
    if (where) length = strtol(where + 16, NULL, 10);
    FILE* out = fopen(to, "w");
    had = held - (body - block);
    fwrite(body, 1, had, out);
    for (ssize_t got; (got = recv(s, block, sizeof block, 0)) > 0; had += got) fwrite(block, 1, got, out);
    close(s);
    if (fclose(out)) return 1;
    printf("net: %ld of %ld bytes in %s\n", had, length, to);
    return had != length;
}

static int door_at(int port, int* given) {
    const int s = socket(AF_INET, STREAM, 0), on = 1;
    struct sockaddr_in a = { sizeof a, AF_INET, htons(port), 0, {} };
    socklen_t n = sizeof a;
    if (setsockopt(s, SOL_SOCKET, REUSEADDR, &on, sizeof on) || bind(s, &a, sizeof a) || listen(s, 16) || getsockname(s, &a, &n)) {
        printf("net: no door: %s\n", strerror(errno));
        exit(1);
    }
    if (given) *given = htons(a.port);
    return s;
}

static int watched(int port, int visitors) {
    const int door = door_at(port, NULL), q = kqueue();
    fcntl(door, SETFL, NONBLOCK);
    struct kevent one = { door, EVREAD, EVADD, 0, 0, NULL }, ready[16];
    kevent(q, &one, 1, NULL, 0, NULL);
    printf("net: watched echo at %d\n", port);
    fflush(stdout);
    static char block[8192];
    int inherited = 0;
    for (int left = visitors; left;) {
        const int n = kevent(q, NULL, 0, ready, 16, NULL);
        for (int i = 0; i < n; ++i) {
            const int s = (int)ready[i].ident;
            if (s == door) {
                const int v = accept(door, NULL, NULL);
                if (v < 0) continue;
                inherited += (fcntl(v, GETFL) & NONBLOCK) != 0;
                fcntl(v, SETFL, 0);
                one = (struct kevent){ v, EVREAD, EVADD, 0, 0, NULL };
                kevent(q, &one, 1, NULL, 0, NULL);
                continue;
            }
            const ssize_t r = read(s, block, sizeof block);
            if (r > 0) {
                for (ssize_t at = 0, w; at < r; at += w)
                    if ((w = write(s, block + at, r - at)) <= 0) break;
                continue;
            }
            one = (struct kevent){ s, EVREAD, EVDELETE, 0, 0, NULL };
            kevent(q, &one, 1, NULL, 0, NULL);
            close(s);
            --left;
        }
    }
    printf("net: %d visitors were served by one loop, %d came unblocked\n", visitors, inherited);
    return inherited != visitors;
}

static int home(void) {
    int port = 0, on = 1, value = 0, fd[2];
    socklen_t n = sizeof value;
    char text[64];
    const int door = door_at(0, &port);
    struct sockaddr_in a = { sizeof a, AF_INET, htons(port), LOOPBACK, {} }, b = {};
    int s = socket(AF_INET, STREAM, 0);
    check(connect(s, &a, sizeof a) == 0, "a line to a door of its own");
    n = sizeof b;
    const int v = accept(door, &b, &n);
    check(v >= 0 && n == 16 && b.len == 16 && b.family == AF_INET && b.ip == LOOPBACK, "a visitor with an address of the macOS kind");
    struct sockaddr_in own = {};
    n = sizeof own;
    check(getsockname(s, &own, &n) == 0 && own.port == b.port && getpeername(s, &own, &n) == 0 && own.port == a.port, "both ends know their names");
    check(send(s, "hello", 5, 0) == 5 && recv(v, text, 64, PEEK) == 5 && recv(v, text, 5, WAITALL) == 5 && !memcmp(text, "hello", 5) && recv(v, text, 5, DONTWAIT) == -1 && errno == EAGAIN, "peeking, waiting for all and not waiting");
    struct iovec parts[2] = { { "ab", 2 }, { "cde", 3 } }, in[2] = { { text, 1 }, { text + 10, 10 } };
    struct msghdr m = { .parts = parts, .count = 2 }, r = { .name = &b, .name_bytes = 16, .parts = in, .count = 2 };
    check(sendmsg(v, &m, 0) == 5 && recvmsg(s, &r, 0) == 5 && text[0] == 'a' && !memcmp(text + 10, "bcde", 4) && r.name_bytes == 0, "messages in parts");
    n = sizeof value;
    check(setsockopt(s, 6, 1, &on, 4) == 0 && getsockopt(s, 6, 1, &value, &n) == 0 && value, "no delay");
    value = 65536;
    check(setsockopt(s, SOL_SOCKET, SNDBUF, &value, 4) == 0 && getsockopt(s, SOL_SOCKET, SNDBUF, &value, &n) == 0 && value == 65536, "the room for sending is what was asked for");
    value = 0;
    n = sizeof value;
    check(setsockopt(s, SOL_SOCKET, REUSEADDR, &on, 4) == 0 && getsockopt(s, SOL_SOCKET, REUSEADDR, &value, &n) == 0 && value == REUSEADDR, "a switch that is on reads as its own number");
    int linger[2] = { 1, 250 };
    n = sizeof linger;
    check(setsockopt(s, SOL_SOCKET, LINGERS, linger, 8) == 0 && getsockopt(s, SOL_SOCKET, LINGERSEC, linger, &n) == 0 && linger[1] == 3 && getsockopt(s, SOL_SOCKET, LINGERS, linger, &n) == 0 && linger[1] == 300, "patience in ticks and in seconds");
    linger[0] = 0;
    setsockopt(s, SOL_SOCKET, LINGERS, linger, 8);
    const int folder = open(".", 0);
    struct timeval limit = { 0, 30000 }, told = {};
    n = sizeof told;
    check(setsockopt(s, SOL_SOCKET, RCVTIMEO, &limit, sizeof limit) == 0 && getsockopt(s, SOL_SOCKET, RCVTIMEO, &told, &n) == 0 && told.tv_usec >= 30000 && told.tv_usec < 50000 && recv(s, text, 1, 0) == -1 && errno == EAGAIN, "a time limit");
    check(setsockopt(s, SOL_SOCKET, 0x7777, &on, 4) == -1 && errno == ENOPROTOOPT && setsockopt(folder, SOL_SOCKET, REUSEADDR, &on, 4) == -1 && errno == ENOTSOCK, "what is not there is refused by its macOS number");
    FILE* f = fopen("net-sample.tmp", "w");
    for (int i = 0; i < 5000; ++i) fprintf(f, "%05d\n", i);
    fclose(f);
    const int file = open("net-sample.tmp", 0);
    off_t length = 0;
    check(sendfile(file, s, 6, &length, NULL, 0) == 0 && length == 29994, "a file goes out");
    static char big[30000];
    check(recv(v, big, 29994, WAITALL) == 29994 && !memcmp(big, "00001\n", 6) && !memcmp(big + 29988, "04999\n", 6), "and arrives");
    close(file);
    close(folder);
    unlink("net-sample.tmp");
    check(shutdown(s, 1) == 0 && recv(v, text, 1, 0) == 0, "an end is heard");
    close(v);
    close(s);
    close(door);
    s = socket(AF_INET, STREAM, 0);
    check(connect(s, &a, sizeof a) == -1 && errno == ECONNREFUSED, "a closed door");
    close(s);
    s = socket(AF_INET, STREAM, 0);
    fcntl(s, SETFL, NONBLOCK);
    const int q = kqueue();
    check((connect(s, &a, sizeof a) == -1 && errno == EINPROGRESS) || errno == ECONNREFUSED, "a call that is not waited for");
    struct kevent one = { s, -2, EVADD, 0, 0, NULL }, ready = {};
    n = sizeof value;
    check(kevent(q, &one, 1, &ready, 1, NULL) == 1 && (ready.flags & EVEOF) && getsockopt(s, SOL_SOCKET, SOERROR, &value, &n) == 0 && value == ECONNREFUSED, "its failure has the macOS number");
    close(s);
    close(q);
    check(socketpair(AF_UNIX, STREAM, 0, fd) == 0 && setsockopt(fd[0], SOL_SOCKET, NOSIGPIPE, &on, 4) == 0 && close(fd[1]) == 0, "a pair");
    check(write(fd[0], "x", 1) == -1 && errno == EPIPE && send(fd[0], "x", 1, 0) == -1 && errno == EPIPE, "a socket that must not raise SIGPIPE");
    close(fd[0]);
    int letter = socket(AF_INET, DGRAM, 0), other = socket(AF_INET, DGRAM, 0);
    a.port = 0;
    n = sizeof a;
    check(bind(letter, &a, 16) == 0 && getsockname(letter, &a, &n) == 0 && sendto(other, "post", 4, 0, &a, 16) == 4 && recvfrom(letter, text, 64, 0, &b, &n) == 4 && b.ip == LOOPBACK && bind(other, &a, 16) == -1, "letters");
    close(letter);
    close(other);
    check(socket(AF_INET6, STREAM, 0) == -1 ? errno == EAFNOSUPPORT : 1, "the newer addresses are refused, or there");
    uint8_t ip[16];
    check(inet_pton(AF_INET, "1.2.3.4", ip) == 1 && ip[3] == 4 && inet_pton(AF_INET6, "fe80::1", ip) == 1 && !strcmp(inet_ntop(AF_INET6, ip, text, 64), "fe80::1") && inet_aton("0x7f.1", ip) && ip[3] == 1 && !strcmp(inet_ntoa(LOOPBACK), "127.0.0.1"), "addresses as text");
    struct addrinfo want = { .flags = 1 }, *list = NULL;
    check(getaddrinfo(NULL, "http", &want, &list) == 0 && list && list->address->port == htons(80) && list->address->ip == 0 && list->type == STREAM && !list->next, "an address to wait at");
    freeaddrinfo(list);
    list = NULL;
    want.flags = 2;
    check(getaddrinfo("127.1", "7", &want, &list) == 0 && list && list->type == DGRAM && list->next && list->next->type == STREAM && list->address->ip == LOOPBACK && !strcmp(list->name, "127.1"), "a number needs no name server");
    char port_text[16];
    check(getnameinfo(list->address, 16, text, 64, port_text, 16, 0) == 0 && !strcmp(text, "localhost") && !strcmp(port_text, "echo") && getnameinfo(list->address, 16, text, 4, NULL, 0, 2) == 14, "a name for an address");
    freeaddrinfo(list);
    want.flags = 4;
    check(getaddrinfo("localhost", NULL, &want, &list) == 8 && list == NULL, "only numbers when only numbers are wanted");
    struct hostent* h = gethostbyname("localhost");
    check(h && h->length == 4 && h->list[0][0] == 127 && !h->list[1] && getservbyname("https", "tcp")->port == htons(443) && !getservbyname("nothing", NULL), "the older questions");
    printf("net at home: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}

int main(int argc, char** argv) {
    const char* what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "get") && argc == 6) return get(argv[2], argv[3], argv[4], argv[5]);
    if (!strcmp(what, "watched") && argc == 4) return watched((int)strtol(argv[2], NULL, 10), (int)strtol(argv[3], NULL, 10));
    if (!strcmp(what, "home")) return home();
    puts("net: get HOST PORT PATH FILE | watched PORT N | home");
    return 2;
}
