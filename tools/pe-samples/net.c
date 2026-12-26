#include <winsock2.h>
#include <mswsock.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <ws2tcpip.h>

static int g_checks, g_failures;

static void check(int good, const char* what) {
    ++g_checks;
    if (good) return;
    ++g_failures;
    printf("net: wrong: %s (last error %d)\n", what, WSAGetLastError());
}

static int told(const char* what) {
    printf("net: %s: error %d\n", what, WSAGetLastError());
    return 1;
}

static struct sockaddr_in at(const char* ip, int port) {
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = inet_addr(ip);
    return a;
}

static SOCKET reach(const char* host, const char* port) {
    struct addrinfo want, *found = NULL;
    memset(&want, 0, sizeof want);
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_STREAM;
    const int e = getaddrinfo(host, port, &want, &found);
    if (e) {
        printf("net: %s: error %d\n", host, e);
        exit(1);
    }
    SOCKET s = INVALID_SOCKET;
    for (struct addrinfo* a = found; a && s == INVALID_SOCKET; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s != INVALID_SOCKET && connect(s, a->ai_addr, (int)a->ai_addrlen) != 0) {
            const int why = WSAGetLastError();
            closesocket(s);
            WSASetLastError(why);
            s = INVALID_SOCKET;
        }
    }
    freeaddrinfo(found);
    if (s == INVALID_SOCKET) exit(told(host));
    return s;
}

struct Head {
    char text[4096];
    int bytes, body, code;
    long length;
};

static int read_head(struct Head* h) {
    h->text[h->bytes] = 0;
    char* end = strstr(h->text, "\r\n\r\n");
    if (!end) return 0;
    h->body = (int)(end + 4 - h->text);
    h->length = -1;
    sscanf(h->text, "HTTP/%*s %d", &h->code);
    for (char* line = h->text; line < end; line = strstr(line, "\r\n") + 2)
        if (!_strnicmp(line, "content-length:", 15)) h->length = atol(line + 15);
    return 1;
}

static int finish(const struct Head* h, long had) {
    if (h->code != 200) printf("net: the answer was %d\n", h->code);
    else if (h->length >= 0 && had != h->length) printf("net: %ld bytes of %ld came\n", had, h->length);
    else printf("net: %ld bytes\n", had);
    return h->code != 200 || (h->length >= 0 && had != h->length);
}

static int get(const char* host, const char* port, const char* path, const char* to) {
    static char part[65536];
    struct Head h = { 0 };
    const SOCKET s = reach(host, port);
    const int n = snprintf(part, sizeof part, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    if (send(s, part, n, 0) != n) return told("send");
    while (!read_head(&h)) {
        const int got = recv(s, h.text + h.bytes, (int)sizeof h.text - 1 - h.bytes, 0);
        if (got <= 0) return told("the head");
        h.bytes += got;
    }
    FILE* out = fopen(to, "wb");
    if (!out) return printf("net: cannot write %s\n", to), 1;
    long had = h.bytes - h.body;
    fwrite(h.text + h.body, 1, (size_t)had, out);
    for (int got; (got = recv(s, part, sizeof part, 0)) != 0;) {
        if (got < 0) return told("receive");
        fwrite(part, 1, (size_t)got, out);
        had += got;
    }
    fclose(out);
    closesocket(s);
    return finish(&h, had);
}

static LPFN_CONNECTEX connect_ex;
static LPFN_ACCEPTEX accept_ex;
static LPFN_GETACCEPTEXSOCKADDRS accept_names;

static int extras(SOCKET s) {
    GUID a = WSAID_CONNECTEX, b = WSAID_ACCEPTEX, c = WSAID_GETACCEPTEXSOCKADDRS;
    DWORD n = 0;
    return !WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &a, sizeof a, &connect_ex, sizeof connect_ex, &n, NULL, NULL) &&
           !WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &b, sizeof b, &accept_ex, sizeof accept_ex, &n, NULL, NULL) &&
           !WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &c, sizeof c, &accept_names, sizeof accept_names, &n, NULL, NULL);
}

struct Pull {
    OVERLAPPED ov;
    SOCKET s;
    struct Head h;
    char part[16384];
    long had;
    unsigned sum;
    int stage, done;
};

static int ask_more(struct Pull* p) {
    WSABUF into = { sizeof p->part, p->part };
    DWORD flags = 0;
    memset(&p->ov, 0, sizeof p->ov);
    if (p->stage == 1) into.buf = p->h.text + p->h.bytes, into.len = (ULONG)sizeof p->h.text - 1 - p->h.bytes;
    return WSARecv(p->s, &into, 1, NULL, &flags, &p->ov, NULL) == 0 || WSAGetLastError() == WSA_IO_PENDING;
}

static void add(struct Pull* p, const char* b, long n) {
    for (long i = 0; i < n; ++i) p->sum = p->sum * 31 + (unsigned char)b[i];
    p->had += n;
}

static int ports(const char* host, const char* port, const char* path, int many) {
    struct addrinfo want = { 0 }, *found = NULL;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &want, &found)) return told("the name");
    static struct Pull pull[16];
    static char line[512];
    const int n = snprintf(line, sizeof line, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, host);
    const HANDLE door = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    int left = many;
    for (int i = 0; i < many; ++i) {
        struct Pull* p = &pull[i];
        struct sockaddr_in any = at("0.0.0.0", 0);
        p->s = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
        if (p->s == INVALID_SOCKET || !extras(p->s) || bind(p->s, (struct sockaddr*)&any, sizeof any)) return told("a socket");
        if (CreateIoCompletionPort((HANDLE)p->s, door, (ULONG_PTR)p, 0) != door) return told("the port");
        if (!connect_ex(p->s, found->ai_addr, (int)found->ai_addrlen, line, (DWORD)n, NULL, &p->ov) && WSAGetLastError() != WSA_IO_PENDING) return told("ConnectEx");
    }
    while (left) {
        OVERLAPPED_ENTRY list[8];
        ULONG got = 0;
        if (!GetQueuedCompletionStatusEx(door, list, 8, &got, 60000, FALSE)) return told("the wait");
        for (ULONG i = 0; i < got; ++i) {
            struct Pull* p = (struct Pull*)list[i].lpCompletionKey;
            const DWORD bytes = list[i].dwNumberOfBytesTransferred;
            DWORD moved = 0, flags = 0;
            if (!WSAGetOverlappedResult(p->s, &p->ov, &moved, FALSE, &flags) || moved != bytes) return told("a result");
            if (p->stage == 0) {
                if (bytes != (DWORD)n || setsockopt(p->s, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0)) return told("the request");
                p->stage = 1;
            } else if (bytes == 0) {
                closesocket(p->s);
                p->done = 1;
                --left;
                continue;
            } else if (p->stage == 1) {
                p->h.bytes += (int)bytes;
                if (read_head(&p->h)) {
                    p->stage = 2;
                    add(p, p->h.text + p->h.body, p->h.bytes - p->h.body);
                }
            } else {
                add(p, p->part, (long)bytes);
            }
            if (!ask_more(p)) return told("receive");
        }
    }
    freeaddrinfo(found);
    CloseHandle(door);
    int bad = 0;
    for (int i = 0; i < many; ++i) bad += pull[i].h.code != 200 || pull[i].had != pull[i].h.length || pull[i].sum != pull[0].sum;
    printf("net: %d downloads of %ld bytes, %d wrong\n", many, pull[0].had, bad);
    return bad;
}

static int letters(const char* host, const char* port, const char* text) {
    struct addrinfo want = { 0 }, *found = NULL;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, port, &want, &found)) return told("the name");
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    DWORD patience = 5000;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&patience, sizeof patience);
    if (sendto(s, text, (int)strlen(text), 0, found->ai_addr, (int)found->ai_addrlen) != (int)strlen(text)) return told("send");
    char back[1500];
    struct sockaddr_in from;
    int room = sizeof from;
    const int n = recvfrom(s, back, sizeof back, 0, (struct sockaddr*)&from, &room);
    if (n < 0) return told("receive");
    printf("net: %s said %.*s\n", inet_ntoa(from.sin_addr), n, back);
    closesocket(s);
    freeaddrinfo(found);
    return 0;
}

struct Guest {
    OVERLAPPED ov;
    SOCKET s;
    char names[2 * (sizeof(struct sockaddr_in) + 16)];
    char part[4096];
    WSABUF rest;
    enum { WAITING, HEARING, TELLING } stage;
};

static int invite(SOCKET door, struct Guest* g) {
    const DWORD room = sizeof(struct sockaddr_in) + 16;
    DWORD n = 0;
    memset(&g->ov, 0, sizeof g->ov);
    g->stage = WAITING;
    g->s = socket(AF_INET, SOCK_STREAM, 0);
    return accept_ex(door, g->s, g->names, 0, room, room, &n, &g->ov) || WSAGetLastError() == WSA_IO_PENDING;
}

static int hear(struct Guest* g) {
    DWORD flags = 0;
    memset(&g->ov, 0, sizeof g->ov);
    g->stage = HEARING;
    g->rest.buf = g->part;
    g->rest.len = sizeof g->part;
    return !WSARecv(g->s, &g->rest, 1, NULL, &flags, &g->ov, NULL) || WSAGetLastError() == WSA_IO_PENDING;
}

static int serve(int port, int visitors) {
    static struct Guest guest[4];
    const HANDLE queue = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    const SOCKET door = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = at("0.0.0.0", port);
    if (!extras(door) || bind(door, (struct sockaddr*)&a, sizeof a) || listen(door, SOMAXCONN)) return told("the door");
    CreateIoCompletionPort((HANDLE)door, queue, 1, 0);
    for (int i = 0; i < 4; ++i)
        if (!invite(door, &guest[i])) return told("AcceptEx");
    printf("net: echo at %d\n", port);
    int served = 0;
    long carried = 0;
    while (served < visitors) {
        DWORD n = 0;
        ULONG_PTR key = 0;
        OVERLAPPED* which = NULL;
        const BOOL good = GetQueuedCompletionStatus(queue, &n, &key, &which, INFINITE);
        struct Guest* g = (struct Guest*)which;
        if (!which) return told("the queue");
        if (g->stage == WAITING && good) {
            setsockopt(g->s, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (const char*)&door, sizeof door);
            CreateIoCompletionPort((HANDLE)g->s, queue, 2, 0);
            if (!hear(g)) return told("receive");
            continue;
        }
        if (good && g->stage == HEARING && n) {
            memset(&g->ov, 0, sizeof g->ov);
            g->stage = TELLING;
            g->rest.len = n;
            carried += n;
            if (WSASend(g->s, &g->rest, 1, NULL, 0, &g->ov, NULL) && WSAGetLastError() != WSA_IO_PENDING) return told("send");
            continue;
        }
        if (good && g->stage == TELLING) {
            if (!hear(g)) return told("receive");
            continue;
        }
        shutdown(g->s, SD_SEND);
        closesocket(g->s);
        ++served;
        if (!invite(door, g)) return told("AcceptEx");
    }
    printf("net: %d visitors were served, %ld bytes\n", served, carried);
    return 0;
}

static int port_of(SOCKET s) {
    struct sockaddr_in a;
    int room = sizeof a;
    return getsockname(s, (struct sockaddr*)&a, &room) ? -1 : ntohs(a.sin_port);
}

static SOCKET open_door(void) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = at("127.0.0.1", 0);
    check(s != INVALID_SOCKET && !bind(s, (struct sockaddr*)&a, sizeof a) && !listen(s, 5), "a door opens");
    return s;
}

static int pair(SOCKET* a, SOCKET* b) {
    const SOCKET door = open_door();
    struct sockaddr_in to = at("127.0.0.1", port_of(door)), from;
    int room = sizeof from;
    *a = socket(AF_INET, SOCK_STREAM, 0);
    const int good = !connect(*a, (struct sockaddr*)&to, sizeof to) && (*b = accept(door, (struct sockaddr*)&from, &room)) != INVALID_SOCKET;
    check(good, "two ends meet");
    check(good && room == sizeof from && ntohs(from.sin_port) == port_of(*a), "the visitor's address");
    closesocket(door);
    return good;
}

static int is(int result, int error) { return result == SOCKET_ERROR && WSAGetLastError() == error; }

static DWORD WINAPI echo(void* what) {
    const SOCKET s = (SOCKET)what;
    char part[1000];
    for (int n; (n = recv(s, part, sizeof part, 0)) > 0;)
        for (int at_ = 0, m; at_ < n; at_ += m)
            if ((m = send(s, part + at_, n - at_, 0)) <= 0) return 1;
    shutdown(s, SD_SEND);
    return 0;
}

static DWORD WINAPI pour(void* what) {
    static char part[7777];
    long left = 300000, sent = 0;
    while (left) {
        int n = left < (long)sizeof part ? (int)left : (int)sizeof part;
        for (int i = 0; i < n; ++i) part[i] = (char)((sent + i) * 7 % 251);
        n = send((SOCKET)what, part, n, 0);
        if (n <= 0) return 1;
        left -= n;
        sent += n;
    }
    return shutdown((SOCKET)what, SD_SEND);
}

static void lines(void) {
    SOCKET a, b;
    char part[4096];
    if (!pair(&a, &b)) return;
    check(send(a, "hello", 5, 0) == 5 && recv(b, part, 3, MSG_PEEK) == 3 && recv(b, part, sizeof part, 0) == 5 && !memcmp(part, "hello", 5), "words cross");
    const HANDLE other = CreateThread(NULL, 0, echo, (void*)b, 0, NULL), mine = CreateThread(NULL, 0, pour, (void*)a, 0, NULL);
    long got = 0, wrong = 0;
    for (int n; (n = recv(a, part, sizeof part, 0)) > 0; got += n)
        for (int i = 0; i < n; ++i) wrong += part[i] != (char)((got + i) * 7 % 251);
    check(got == 300000 && !wrong, "300000 bytes come back in order");
    WaitForSingleObject(other, INFINITE);
    WaitForSingleObject(mine, INFINITE);
    check(is(send(a, "x", 1, 0), WSAESHUTDOWN), "no words after goodbye");
    check(recv(a, part, 1, 0) == 0 && recv(a, part, 1, 0) == 0, "the end stays the end");
    closesocket(a);
    closesocket(b);

    if (!pair(&a, &b)) return;
    send(a, "abcdefgh", 8, 0);
    check(recv(b, part, 4, MSG_WAITALL) == 4 && recv(b, part + 4, 4, MSG_WAITALL) == 4 && !memcmp(part, "abcdefgh", 8), "all of it");
    WSABUF two[2] = { { 3, (char*)"one" }, { 4, (char*)" two" } }, back[2] = { { 2, part }, { 100, part + 2 } };
    DWORD n = 0, flags = 0;
    check(!WSASend(a, two, 2, &n, 0, NULL, NULL) && n == 7 && !WSARecv(b, back, 2, &n, &flags, NULL, NULL) && n == 7 && !memcmp(part, "one two", 7), "several parts");
    send(a, "12345", 5, 0);
    Sleep(50);
    u_long waiting = 0;
    check(!ioctlsocket(b, FIONREAD, &waiting) && waiting == 5, "how much waits");
    DWORD patience = 60;
    recv(b, part, 5, 0);
    setsockopt(b, SOL_SOCKET, SO_RCVTIMEO, (const char*)&patience, sizeof patience);
    check(is(recv(b, part, 1, 0), WSAETIMEDOUT), "patience ends");
    struct linger cut = { 1, 0 };
    setsockopt(a, SOL_SOCKET, SO_LINGER, (const char*)&cut, sizeof cut);
    patience = 0;
    setsockopt(b, SOL_SOCKET, SO_RCVTIMEO, (const char*)&patience, sizeof patience);
    closesocket(a);
    check(is(recv(b, part, 1, 0), WSAECONNRESET), "a cut line");
    closesocket(b);
    check(is(recv(b, part, 1, 0), WSAENOTSOCK), "a closed socket is no socket");
}

static void manners(void) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = at("127.0.0.1", 9), a;
    int room = sizeof a, value = 0, bytes = sizeof value;
    char c;
    check(is(recv(s, &c, 1, 0), WSAENOTCONN), "nobody to hear");
    check(is(send(s, "x", 1, 0), WSAENOTCONN), "nobody to tell");
    check(is(getpeername(s, (struct sockaddr*)&a, &room), WSAENOTCONN), "nobody there");
    check(is(getsockname(s, (struct sockaddr*)&a, &room), WSAEINVAL), "no name yet");
    check(is(listen(s, 1), WSAEINVAL), "a door needs an address");
    check(is(connect(s, (struct sockaddr*)&to, sizeof to), WSAECONNREFUSED), "a closed door refuses");
    check(is(connect(s, (struct sockaddr*)&to, 4), WSAEFAULT), "a short address");
    check(!getsockopt(s, SOL_SOCKET, SO_TYPE, (char*)&value, &bytes) && value == SOCK_STREAM && bytes == 4, "its kind");
    value = 1;
    check(!setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&value, sizeof value) && !getsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&value, &bytes) && value == 1, "no delay");
    check(is(setsockopt(s, SOL_SOCKET, 0x7777, (const char*)&value, sizeof value), WSAENOPROTOOPT), "an unknown setting");
    closesocket(s);
    check(socket(AF_INET, 77, 0) == INVALID_SOCKET && WSAGetLastError() == WSAESOCKTNOSUPPORT, "an unknown kind");
    check(socket(77, SOCK_STREAM, 0) == INVALID_SOCKET && WSAGetLastError() == WSAEAFNOSUPPORT, "an unknown family");
    const SOCKET door = open_door(), rival = socket(AF_INET, SOCK_STREAM, 0);
    a = at("127.0.0.1", port_of(door));
    check(is(bind(rival, (struct sockaddr*)&a, sizeof a), WSAEADDRINUSE), "a taken address");
    a = at("127.0.0.1", 0);
    check(is(bind(door, (struct sockaddr*)&a, sizeof a), WSAEINVAL), "one address each");
    u_long on = 1;
    check(!ioctlsocket(door, FIONBIO, &on) && accept(door, NULL, NULL) == INVALID_SOCKET && WSAGetLastError() == WSAEWOULDBLOCK, "no visitor yet");
    bytes = sizeof value;
    check(!getsockopt(door, SOL_SOCKET, SO_ACCEPTCONN, (char*)&value, &bytes) && value, "it is a door");
    closesocket(rival);
    closesocket(door);
}

static void choosing(void) {
    SOCKET a, b;
    char part[64];
    if (!pair(&a, &b)) return;
    fd_set in, out;
    struct timeval none = { 0, 0 }, some = { 0, 40000 }, long_ = { 10, 0 };
    FD_ZERO(&in);
    FD_ZERO(&out);
    FD_SET(a, &in);
    FD_SET(b, &in);
    FD_SET(a, &out);
    check(select(0, &in, &out, NULL, &none) == 1 && !FD_ISSET(a, &in) && !FD_ISSET(b, &in) && FD_ISSET(a, &out), "only writing is possible");
    FD_ZERO(&in);
    FD_SET(b, &in);
    check(select(0, &in, NULL, NULL, &some) == 0 && in.fd_count == 0, "nothing in time");
    send(a, "x", 1, 0);
    FD_ZERO(&in);
    FD_SET(a, &in);
    FD_SET(b, &in);
    check(select(0, &in, NULL, NULL, &long_) == 1 && FD_ISSET(b, &in), "the right one");
    check(is(select(0, NULL, NULL, NULL, &none), WSAEINVAL), "nothing to choose from");
    WSAPOLLFD list[3] = { { a, POLLOUT, 0 }, { b, POLLIN, 0 }, { a, POLLIN, 0 } };
    check(WSAPoll(list, 3, 1000) == 2 && list[0].revents == POLLOUT && list[1].revents == POLLRDNORM && !list[2].revents, "a poll");
    recv(b, part, 1, 0);
    list[0].events = POLLIN;
    check(WSAPoll(list, 2, 30) == 0, "a quiet poll");
    closesocket(a);
    check(WSAPoll(list + 1, 1, 1000) == 1 && (list[1].revents & POLLHUP) && recv(b, part, 1, 0) == 0, "a poll sees the end");
    closesocket(b);

    u_long on = 1;
    int value = 0, bytes = sizeof value;
    const SOCKET door = open_door(), s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = at("127.0.0.1", port_of(door));
    ioctlsocket(s, FIONBIO, &on);
    check(is(connect(s, (struct sockaddr*)&to, sizeof to), WSAEWOULDBLOCK), "a call takes time");
    FD_ZERO(&out);
    FD_SET(s, &out);
    check(select(0, NULL, &out, NULL, &long_) == 1, "the call is answered");
    check(is(connect(s, (struct sockaddr*)&to, sizeof to), WSAEISCONN), "already there");
    closesocket(s);
    closesocket(door);
    const SOCKET lost = socket(AF_INET, SOCK_STREAM, 0);
    ioctlsocket(lost, FIONBIO, &on);
    to = at("127.0.0.1", 9);
    connect(lost, (struct sockaddr*)&to, sizeof to);
    fd_set odd;
    FD_ZERO(&out);
    FD_SET(lost, &out);
    FD_ZERO(&odd);
    FD_SET(lost, &odd);
    check(select(0, NULL, &out, &odd, &long_) == 1 && FD_ISSET(lost, &odd) && !FD_ISSET(lost, &out), "a refusal is odd");
    check(!getsockopt(lost, SOL_SOCKET, SO_ERROR, (char*)&value, &bytes) && value == WSAECONNREFUSED, "and has a reason");
    closesocket(lost);
}

static void events(void) {
    SOCKET a, b;
    char part[64];
    WSANETWORKEVENTS what;
    if (!pair(&a, &b)) return;
    const WSAEVENT e = WSACreateEvent();
    check(!WSAEventSelect(b, e, FD_READ | FD_WRITE | FD_CLOSE), "events are chosen");
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(b, e, &what) && what.lNetworkEvents == FD_WRITE && !what.iErrorCode[FD_WRITE_BIT], "it can be written at once");
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 30, FALSE) == WSA_WAIT_TIMEOUT, "and only once");
    send(a, "ab", 2, 0);
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(b, e, &what) && what.lNetworkEvents == FD_READ, "words arrive");
    recv(b, part, 1, 0);
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(b, e, &what) && what.lNetworkEvents == FD_READ, "the rest is told again");
    recv(b, part, 10, 0);
    check(is(recv(b, part, 1, 0), WSAEWOULDBLOCK), "events stop waiting");
    u_long off = 0;
    check(is(ioctlsocket(b, FIONBIO, &off), WSAEINVAL), "and keep it so");
    send(a, "bye", 3, 0);
    closesocket(a);
    Sleep(50);
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(b, e, &what) && what.lNetworkEvents == FD_READ, "the last words come before the end");
    recv(b, part, 10, 0);
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(b, e, &what) && what.lNetworkEvents == FD_CLOSE && !what.iErrorCode[FD_CLOSE_BIT], "the end is told");
    closesocket(b);
    const SOCKET door = open_door(), s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = at("127.0.0.1", port_of(door));
    const WSAEVENT f = WSACreateEvent();
    WSAEventSelect(door, e, FD_ACCEPT);
    WSAEventSelect(s, f, FD_CONNECT);
    connect(s, (struct sockaddr*)&to, sizeof to);
    check(WSAWaitForMultipleEvents(1, &f, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(s, f, &what) && what.lNetworkEvents == FD_CONNECT && !what.iErrorCode[FD_CONNECT_BIT], "the call is told");
    check(WSAWaitForMultipleEvents(1, &e, FALSE, 5000, FALSE) == WSA_WAIT_EVENT_0 && !WSAEnumNetworkEvents(door, e, &what) && what.lNetworkEvents == FD_ACCEPT, "the visitor is told");
    const SOCKET in = accept(door, NULL, NULL);
    check(in != INVALID_SOCKET, "and let in");
    closesocket(in);
    closesocket(s);
    closesocket(door);
    WSACloseEvent(e);
    WSACloseEvent(f);
}

static void queues(void) {
    static char names[256], part[64], other[64];
    const HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    const SOCKET door = open_door(), in = socket(AF_INET, SOCK_STREAM, 0), s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in any = at("0.0.0.0", 0), to = at("127.0.0.1", port_of(door));
    OVERLAPPED visit = { 0 }, call = { 0 }, hear = { 0 }, tell = { 0 }, *which = NULL;
    DWORD n = 0, flags = 0;
    ULONG_PTR key = 0;
    const int room = sizeof(struct sockaddr_in) + 16;
    check(extras(s), "the extra functions");
    CreateIoCompletionPort((HANDLE)door, port, 1, 0);
    CreateIoCompletionPort((HANDLE)s, port, 2, 0);
    check(!accept_ex(door, in, names, 0, room, room, &n, &visit) && WSAGetLastError() == WSA_IO_PENDING, "a visitor is awaited");
    check(!connect_ex(s, (struct sockaddr*)&to, sizeof to, NULL, 0, NULL, &call) && WSAGetLastError() == WSAEINVAL, "ConnectEx wants an address");
    bind(s, (struct sockaddr*)&any, sizeof any);
    check(connect_ex(s, (struct sockaddr*)&to, sizeof to, (void*)"first", 5, NULL, &call) || WSAGetLastError() == WSA_IO_PENDING, "a call with words");
    int seen = 0;
    for (int i = 0; i < 2; ++i) {
        const BOOL good = GetQueuedCompletionStatus(port, &n, &key, &which, 5000);
        seen |= good && key == 1 && which == &visit && n == 0 ? 1 : 0;
        seen |= good && key == 2 && which == &call && n == 5 ? 2 : 0;
    }
    check(seen == 3, "both are told");
    check(!setsockopt(in, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (const char*)&door, sizeof door) && !setsockopt(s, SOL_SOCKET, SO_UPDATE_CONNECT_CONTEXT, NULL, 0), "both settle in");
    struct sockaddr *near_, *far_;
    int near_n = 0, far_n = 0;
    accept_names(names, 0, room, room, &near_, &near_n, &far_, &far_n);
    check(((struct sockaddr_in*)near_)->sin_port == to.sin_port && ntohs(((struct sockaddr_in*)far_)->sin_port) == port_of(s), "who met whom");
    check(recv(in, part, sizeof part, 0) == 5 && !memcmp(part, "first", 5), "the first words");
    WSABUF into = { sizeof other, other }, from = { 6, (char*)"second" };
    check(WSARecv(s, &into, 1, NULL, &flags, &hear, NULL) == SOCKET_ERROR && WSAGetLastError() == WSA_IO_PENDING, "hearing waits");
    check(!WSAGetOverlappedResult(s, &hear, &n, FALSE, &flags) && WSAGetLastError() == WSA_IO_INCOMPLETE, "still waiting");
    CreateIoCompletionPort((HANDLE)in, port, 3, 0);
    check(WSASend(in, &from, 1, &n, 0, &tell, NULL) == 0 || WSAGetLastError() == WSA_IO_PENDING, "telling");
    seen = 0;
    for (int i = 0; i < 2; ++i) {
        const BOOL good = GetQueuedCompletionStatus(port, &n, &key, &which, 5000);
        seen |= good && key == 3 && which == &tell && n == 6 ? 1 : 0;
        seen |= good && key == 2 && which == &hear && n == 6 && !memcmp(other, "second", 6) ? 2 : 0;
    }
    check(seen == 3, "told and heard");
    memset(&hear, 0, sizeof hear);
    into.len = 0;
    WSARecv(s, &into, 1, NULL, &flags, &hear, NULL);
    check(!GetQueuedCompletionStatus(port, &n, &key, &which, 30) && !which, "an empty wish waits for words");
    send(in, "z", 1, 0);
    check(GetQueuedCompletionStatus(port, &n, &key, &which, 5000) && which == &hear && n == 0 && recv(s, part, 5, 0) == 1, "and is told of them");
    memset(&hear, 0, sizeof hear);
    into.len = sizeof other;
    WSARecv(s, &into, 1, NULL, &flags, &hear, NULL);
    check(CancelIoEx((HANDLE)s, &hear), "a wish is taken back");
    check(!GetQueuedCompletionStatus(port, &n, &key, &which, 5000) && which == &hear && GetLastError() == ERROR_OPERATION_ABORTED, "and says so");
    memset(&hear, 0, sizeof hear);
    WSARecv(s, &into, 1, NULL, &flags, &hear, NULL);
    closesocket(in);
    check(GetQueuedCompletionStatus(port, &n, &key, &which, 5000) && which == &hear && n == 0, "the end arrives in the queue");
    closesocket(s);
    closesocket(door);
    CloseHandle(port);
}

static DWORD WINAPI shut_later(void* what) {
    Sleep(60);
    return closesocket((SOCKET)what);
}

static void post(void) {
    const SOCKET a = socket(AF_INET, SOCK_DGRAM, 0), b = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in any = at("127.0.0.1", 0), from;
    int room = sizeof from;
    char part[64];
    bind(a, (struct sockaddr*)&any, sizeof any);
    bind(b, (struct sockaddr*)&any, sizeof any);
    struct sockaddr_in to = at("127.0.0.1", port_of(b));
    check(is(send(a, "x", 1, 0), WSAENOTCONN), "a letter needs an address");
    check(sendto(a, "one", 3, 0, (struct sockaddr*)&to, sizeof to) == 3 && sendto(a, "", 0, 0, (struct sockaddr*)&to, sizeof to) == 0 && sendto(a, "long letter", 11, 0, (struct sockaddr*)&to, sizeof to) == 11, "letters go out");
    check(recvfrom(b, part, sizeof part, 0, (struct sockaddr*)&from, &room) == 3 && ntohs(from.sin_port) == port_of(a), "a letter and its sender");
    check(recv(b, part, sizeof part, 0) == 0, "an empty letter");
    check(is(recv(b, part, 4, 0), WSAEMSGSIZE) && !memcmp(part, "long", 4), "a letter too long is cut");
    u_long on = 1;
    ioctlsocket(b, FIONBIO, &on);
    check(is(recv(b, part, 4, 0), WSAEWOULDBLOCK), "and gone");
    sendto(a, "peek", 4, 0, (struct sockaddr*)&to, sizeof to);
    fd_set first;
    struct timeval wait = { 5, 0 };
    FD_ZERO(&first);
    FD_SET(b, &first);
    check(select(0, &first, NULL, NULL, &wait) == 1 && recv(b, part, sizeof part, MSG_PEEK) == 4 && recv(b, part, sizeof part, 0) == 4 && !memcmp(part, "peek", 4), "a look takes nothing away");
    const struct sockaddr_in all = at("255.255.255.255", 9);
    const SOCKET c = socket(AF_INET, SOCK_DGRAM, 0);
    check(is(sendto(c, "x", 1, 0, (const struct sockaddr*)&all, sizeof all), WSAEACCES), "a letter to everyone needs a wish for it");
    closesocket(c);
    const SOCKET gone = socket(AF_INET, SOCK_DGRAM, 0);
    bind(gone, (struct sockaddr*)&any, sizeof any);
    const struct sockaddr_in nobody = at("127.0.0.1", port_of(gone));
    closesocket(gone);
    sendto(b, "x", 1, 0, (const struct sockaddr*)&nobody, sizeof nobody);
    FD_ZERO(&first);
    FD_SET(b, &first);
    check(select(0, &first, NULL, NULL, &wait) == 1 && is(recv(b, part, sizeof part, 0), WSAECONNRESET), "nobody at that door");
    check(is(recv(b, part, sizeof part, 0), WSAEWOULDBLOCK), "which is said once");
    check(!connect(a, (struct sockaddr*)&to, sizeof to) && send(a, "two", 3, 0) == 3, "an address for all letters");
    fd_set in;
    struct timeval long_ = { 5, 0 };
    FD_ZERO(&in);
    FD_SET(b, &in);
    check(select(0, &in, NULL, NULL, &long_) == 1 && recv(b, part, sizeof part, 0) == 3, "a letter wakes the reader");
    HANDLE t = CreateThread(NULL, 0, shut_later, (void*)a, 0, NULL);
    const int n = recv(a, part, 1, 0), why = WSAGetLastError();
    check(n < 0 && (why == WSAEINTR || why == WSAECONNABORTED || why == WSAENOTSOCK), "closing ends a wait");
    WaitForSingleObject(t, INFINITE);
    closesocket(b);
}

static void naming(void) {
    struct addrinfo want = { 0 }, *found = NULL;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_STREAM;
    check(!getaddrinfo("127.0.0.1", "80", &want, &found) && found && !found->ai_next && ntohs(((struct sockaddr_in*)found->ai_addr)->sin_port) == 80 && found->ai_protocol == 0 && found->ai_socktype == SOCK_STREAM, "a plain address");
    freeaddrinfo(found);
    want.ai_flags = AI_NUMERICHOST;
    check(getaddrinfo("nowhere", "80", &want, &found) == WSAHOST_NOT_FOUND, "no digits");
    want.ai_flags = 0;
    want.ai_family = 77;
    check(getaddrinfo("127.0.0.1", "80", &want, &found) == WSAEAFNOSUPPORT, "a strange family");
    ADDRINFOW wide = { 0 }, *more = NULL;
    wide.ai_family = AF_INET;
    wide.ai_socktype = SOCK_STREAM;
    check(!GetAddrInfoW(L"localhost", L"http", &wide, &more) && ntohs(((struct sockaddr_in*)more->ai_addr)->sin_port) == 80 && ((struct sockaddr_in*)more->ai_addr)->sin_addr.s_addr == htonl(INADDR_LOOPBACK), "wide names");
    FreeAddrInfoW(more);
    const struct hostent* h = gethostbyname("localhost");
    check(h && h->h_addrtype == AF_INET && h->h_length == 4 && *(u_long*)h->h_addr == htonl(INADDR_LOOPBACK), "the old way");
    char text[64];
    WCHAR broad[64];
    struct in_addr four;
    struct in6_addr six;
    DWORD room = 64;
    struct sockaddr_in a = at("10.1.2.3", 8080);
    check(inet_pton(AF_INET, "10.1.2.3", &four) == 1 && four.s_addr == a.sin_addr.s_addr && inet_pton(AF_INET, "10.1.2", &four) == 0, "reading addresses");
    check(inet_ntop(AF_INET, &four, text, sizeof text) && !strcmp(inet_ntoa(a.sin_addr), "10.1.2.3"), "showing addresses");
    check(inet_pton(AF_INET6, "fe80::1:2", &six) == 1 && InetNtopW(AF_INET6, &six, broad, 64) && !wcscmp(broad, L"fe80::1:2"), "long addresses");
    check(!WSAAddressToStringA((struct sockaddr*)&a, sizeof a, NULL, text, &room) && !strcmp(text, "10.1.2.3:8080") && room == 14, "address and port");
    int bytes = sizeof a;
    strcpy(text, "1.2.3.4:5");
    check(!WSAStringToAddressA(text, AF_INET, NULL, (struct sockaddr*)&a, &bytes) && a.sin_port == htons(5) && a.sin_addr.s_addr == inet_addr("1.2.3.4"), "and back");
    check(!getnameinfo((struct sockaddr*)&a, sizeof a, text, sizeof text, NULL, 0, NI_NUMERICHOST) && !strcmp(text, "1.2.3.4"), "a name in digits");
    const struct servent* s = getservbyname("http", "tcp");
    check(s && s->s_port == htons(80), "a service");
    const struct protoent* p = getprotobyname("tcp");
    check(p && p->p_proto == 6, "a protocol");
    static char about[4096];
    DWORD size = 1;
    int only[] = { IPPROTO_TCP, 0 };
    check(is(WSAEnumProtocolsA(only, (WSAPROTOCOL_INFOA*)about, &size), WSAENOBUFS) && size, "how much room");
    size = sizeof about;
    check(WSAEnumProtocolsA(only, (WSAPROTOCOL_INFOA*)about, &size) >= 1 && ((WSAPROTOCOL_INFOA*)about)->iSocketType == SOCK_STREAM, "what it can speak");
    check(!gethostname(text, sizeof text) && text[0], "its own name");
}

static int home(void) {
    lines();
    manners();
    choosing();
    events();
    queues();
    post();
    naming();
    printf("net: home %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}

static int named(const char* host) {
    struct addrinfo want = { 0 }, *found = NULL;
    want.ai_family = AF_INET;
    want.ai_socktype = SOCK_STREAM;
    const int e = getaddrinfo(host, NULL, &want, &found);
    if (e) return printf("net: %s: error %d\n", host, e), 1;
    for (struct addrinfo* a = found; a; a = a->ai_next) printf("net: %s is %s\n", host, inet_ntoa(((struct sockaddr_in*)a->ai_addr)->sin_addr));
    freeaddrinfo(found);
    return 0;
}

static int trouble(const char* host, const char* port) {
    const SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to = at(host, atoi(port));
    const int good = connect(s, (struct sockaddr*)&to, sizeof to) == 0;
    printf("net: %s %s: %d\n", host, port, good ? 0 : WSAGetLastError());
    closesocket(s);
    return 0;
}

int main(int argc, char** argv) {
    WSADATA about;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) return printf("net get HOST PORT PATH FILE | ports HOST PORT PATH HOW-MANY | letters HOST PORT WORDS | name HOST | trouble IP PORT | serve PORT VISITORS | home\n"), 2;
    if (!strcmp(argv[1], "home")) check(socket(AF_INET, SOCK_STREAM, 0) == INVALID_SOCKET && WSAGetLastError() == WSANOTINITIALISED, "sockets want a start");
    if (WSAStartup(MAKEWORD(2, 2), &about) || about.wVersion != MAKEWORD(2, 2)) return printf("net: Windows sockets did not start\n"), 1;
    int r = 2;
    if (argc == 6 && !strcmp(argv[1], "get")) r = get(argv[2], argv[3], argv[4], argv[5]);
    else if (argc == 6 && !strcmp(argv[1], "ports")) r = ports(argv[2], argv[3], argv[4], atoi(argv[5]) < 16 ? atoi(argv[5]) : 16);
    else if (argc == 5 && !strcmp(argv[1], "letters")) r = letters(argv[2], argv[3], argv[4]);
    else if (argc == 4 && !strcmp(argv[1], "serve")) r = serve(atoi(argv[2]), atoi(argv[3]));
    else if (argc == 3 && !strcmp(argv[1], "name")) r = named(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "trouble")) r = trouble(argv[2], argv[3]);
    else if (argc == 2) r = home();
    WSACleanup();
    return r;
}
