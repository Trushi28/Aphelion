#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int told(const char* what) {
    printf("net: %s: %s\n", what, strerror(errno));
    return 1;
}

static int reach(const char* host, const char* port) {
    struct addrinfo want = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM }, *found = NULL;
    const int e = getaddrinfo(host, port, &want, &found);
    if (e) {
        printf("net: %s: %s\n", host, gai_strerror(e));
        exit(1);
    }
    int s = -1;
    for (struct addrinfo* a = found; a && s < 0; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC, a->ai_protocol);
        if (s >= 0 && connect(s, a->ai_addr, a->ai_addrlen) != 0) {
            const int why = errno;
            close(s);
            errno = why;
            s = -1;
        }
    }
    freeaddrinfo(found);
    if (s < 0) exit(told(host));
    return s;
}

static int get(const char* host, const char* port, const char* path, const char* to) {
    const int s = reach(host, port);
    char line[4096];
    const int n = snprintf(line, sizeof line, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    if (send(s, line, n, MSG_NOSIGNAL) != n) return told("send");
    FILE* in = fdopen(s, "rb");
    long length = -1, had = 0;
    int code = 0;
    while (fgets(line, sizeof line, in) && line[0] != '\r') {
        sscanf(line, "HTTP/%*s %d", &code);
        if (!strncasecmp(line, "content-length:", 15)) length = atol(line + 15);
    }
    if (code != 200) {
        printf("net: the answer was %d\n", code);
        return 1;
    }
    FILE* out = fopen(to, "wb");
    static char block[60000];
    size_t got;
    while ((got = fread(block, 1, sizeof block, in)) > 0) {
        fwrite(block, 1, got, out);
        had += got;
    }
    if (ferror(in)) return told("read");
    fclose(in);
    if (fclose(out)) return told(to);
    printf("net: %ld of %ld bytes in %s\n", had, length, to);
    return had != length;
}

static int door_at(int port) {
    const int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), on = 1;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) };
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    if (bind(s, (void*)&a, sizeof a) || listen(s, 16)) exit(told("listen"));
    return s;
}

static void echo(int s) {
    static __thread char block[8192];
    ssize_t n;
    while ((n = read(s, block, sizeof block)) > 0)
        for (ssize_t at = 0, w; at < n; at += w)
            if ((w = write(s, block + at, n - at)) <= 0) return;
}

static int forked(int port, int visitors) {
    const int door = door_at(port);
    printf("net: forked echo at %d\n", port);
    fflush(stdout);
    for (int i = 0; i < visitors; ++i) {
        const int s = accept(door, NULL, NULL);
        if (s < 0) return told("accept");
        if (fork() == 0) {
            close(door);
            echo(s);
            _exit(0);
        }
        close(s);
    }
    int good = 0, status;
    while (wait(&status) > 0) good += status == 0;
    printf("net: %d visitors were served by children\n", good);
    return good != visitors;
}

static int watched(int port, int visitors) {
    const int door = door_at(port), e = epoll_create1(EPOLL_CLOEXEC);
    fcntl(door, F_SETFL, O_NONBLOCK);
    struct epoll_event one = { .events = EPOLLIN, .data.fd = door }, ready[16];
    epoll_ctl(e, EPOLL_CTL_ADD, door, &one);
    printf("net: watched echo at %d\n", port);
    fflush(stdout);
    static struct { char bytes[8192]; int n, at, over; } of[256];
    for (int left = visitors; left;) {
        const int n = epoll_wait(e, ready, 16, 60000);
        if (n <= 0) return told("epoll_wait");
        for (int i = 0; i < n; ++i) {
            const int s = ready[i].data.fd;
            if (s == door) {
                const int v = accept4(door, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (v < 0) continue;
                memset(&of[v], 0, sizeof of[v]);
                one = (struct epoll_event){ .events = EPOLLIN | EPOLLOUT | EPOLLET, .data.fd = v };
                epoll_ctl(e, EPOLL_CTL_ADD, v, &one);
                continue;
            }
            for (;;) {
                if (of[s].at < of[s].n) {
                    const ssize_t w = write(s, of[s].bytes + of[s].at, of[s].n - of[s].at);
                    if (w < 0) break;
                    of[s].at += w;
                    continue;
                }
                const ssize_t r = read(s, of[s].bytes, sizeof of[s].bytes);
                if (r < 0) break;
                if (r == 0) {
                    close(s);
                    --left;
                    break;
                }
                of[s].n = r;
                of[s].at = 0;
            }
        }
    }
    printf("net: %d visitors were served by one loop\n", visitors);
    return 0;
}

static void* half(void* port) {
    const int s = reach("127.0.0.1", port);
    static __thread unsigned char block[5000];
    long sum = 0;
    for (int i = 0; i < 200; ++i) {
        memset(block, i, sizeof block);
        if (write(s, block, sizeof block) != sizeof block) return NULL;
        size_t had = 0;
        while (had < sizeof block) {
            const ssize_t n = read(s, block + had, sizeof block - had);
            if (n <= 0) return NULL;
            had += n;
        }
        for (size_t k = 0; k < sizeof block; ++k) sum += block[k] == i;
    }
    shutdown(s, SHUT_WR);
    const ssize_t end = read(s, block, 1);
    close(s);
    return (void*)(sum + end);
}

static int home(void) {
    const int door = door_at(4100);
    pthread_t caller[4];
    void* sum;
    long whole = 0;
    if (fork() == 0) {
        pthread_t server[4];
        for (int i = 0; i < 4; ++i) pthread_create(&server[i], NULL, (void* (*)(void*))(void*)echo, (void*)(long)accept(door, NULL, NULL));
        for (int i = 0; i < 4; ++i) pthread_join(server[i], NULL);
        _exit(0);
    }
    close(door);
    for (int i = 0; i < 4; ++i) pthread_create(&caller[i], NULL, half, "4100");
    for (int i = 0; i < 4; ++i) {
        pthread_join(caller[i], &sum);
        whole += (long)sum;
    }
    int status = -1;
    wait(&status);
    printf("net: %ld bytes went round between two processes, %d\n", whole, status);
    return whole != 4000000 || status;
}

static int letters(const char* host, int port) {
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(port) }, from;
    inet_pton(AF_INET, host, &to.sin_addr);
    const struct timeval limit = { .tv_sec = 2 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    char text[1500], back[1500];
    int good = 0;
    for (int i = 0; i < 50; ++i) {
        const int n = snprintf(text, sizeof text, "letter %d", i) + i * 28;
        memset(text + strlen(text) + 1, i, sizeof text - strlen(text) - 1);
        for (int tries = 0; tries < 3; ++tries) {
            if (sendto(s, text, n, 0, (void*)&to, sizeof to) != n) return told("sendto");
            socklen_t bytes = sizeof from;
            const ssize_t r = recvfrom(s, back, sizeof back, 0, (void*)&from, &bytes);
            if (r != n || memcmp(text, back, n) || from.sin_port != to.sin_port) continue;
            ++good;
            break;
        }
    }
    printf("net: %d letters came back\n", good);
    return good != 50;
}

static int trouble(void) {
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(9) };
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
    int e = connect(s, (void*)&a, sizeof a) ? errno : 0;
    struct pollfd p = { .fd = s, .events = POLLOUT };
    poll(&p, 1, 5000);
    socklen_t n = sizeof e;
    getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &n);
    printf("net: a closed port: %s\n", strerror(e));
    int pair[2];
    socketpair(AF_UNIX, SOCK_STREAM, 0, pair);
    signal(SIGPIPE, SIG_IGN);
    close(pair[1]);
    printf("net: a partner that left: %s\n", write(pair[0], "x", 1) < 0 ? strerror(errno) : "nothing");
    s = socket(AF_INET6, SOCK_STREAM, 0);
    printf("net: the newer addresses: %s\n", s < 0 ? strerror(errno) : "there");
    return 0;
}

int main(int argc, char** argv) {
    const char* what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "get") && argc == 6) return get(argv[2], argv[3], argv[4], argv[5]);
    if (!strcmp(what, "forked") && argc == 4) return forked(atoi(argv[2]), atoi(argv[3]));
    if (!strcmp(what, "watched") && argc == 4) return watched(atoi(argv[2]), atoi(argv[3]));
    if (!strcmp(what, "letters") && argc == 4) return letters(argv[2], atoi(argv[3]));
    if (!strcmp(what, "home")) return home();
    if (!strcmp(what, "trouble")) return trouble();
    puts("net: get HOST PORT PATH FILE | forked PORT N | watched PORT N | letters IP PORT | home | trouble");
    return 2;
}
