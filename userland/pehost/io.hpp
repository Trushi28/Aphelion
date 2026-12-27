#pragma once
#include "win32x.hpp"

namespace pehost {

namespace winsock {

constexpr u32 MAX_SOCKETS = 96;
inline void serve();
inline u32 gather(IoWait* list);
inline u32 busy();
inline void release(u32 index);
inline u32 cancel(u32 index, const void* only);
inline u32 error_of_status(u32 status);
inline bool attach(u32 index, i32 port, u64 key);
inline i32 transfer(u64 handle, u8* at, u32 length, u32* moved, void* overlapped, bool write);

}

constexpr u32 ERROR_HANDLE_EOF = 38;
constexpr u32 ERROR_PIPE_BUSY = 231;
constexpr u32 ERROR_PIPE_NOT_CONNECTED = 233;
constexpr u32 ERROR_PIPE_CONNECTED = 535;
constexpr u32 ERROR_PIPE_LISTENING = 536;
constexpr u32 ERROR_ABANDONED_WAIT_0 = 735;
constexpr u32 ERROR_OPERATION_ABORTED = 995;
constexpr u32 ERROR_IO_INCOMPLETE = 996;
constexpr u32 ERROR_IO_PENDING = 997;
constexpr u32 ERROR_NOACCESS = 998;
constexpr u32 ERROR_NOT_FOUND = 1168;

constexpr u32 STATUS_PENDING = 0x103;
constexpr u32 STATUS_ACCESS_VIOLATION_IO = 0xC0000005u;
constexpr u32 STATUS_END_OF_FILE = 0xC0000011u;
constexpr u32 STATUS_PIPE_DISCONNECTED = 0xC00000B0u;
constexpr u32 STATUS_CANCELLED = 0xC0000120u;
constexpr u32 STATUS_PIPE_BROKEN = 0xC000014Bu;

constexpr u32 PIPE_ACCESS_INBOUND = 1;
constexpr u32 PIPE_ACCESS_OUTBOUND = 2;
constexpr u32 FILE_FLAG_FIRST_PIPE_INSTANCE = 0x00080000u;
constexpr u32 FILE_FLAG_OVERLAPPED = 0x40000000u;
constexpr u32 PIPE_UNLIMITED_INSTANCES = 255;
constexpr u32 PIPE_MODES_REFUSED = 7;
constexpr u32 PIPE_MODES_KNOWN = 15;

struct Overlapped {
    volatile uptr internal;
    volatile uptr transferred;
    u32 offset;
    u32 offset_high;
    uptr event;
};

static_assert(sizeof(Overlapped) == (sizeof(void*) == 8 ? 32 : 20));

namespace io {

constexpr u32 MAX_PIPES = 128;
constexpr u32 MAX_PORTS = 16;
constexpr u32 MAX_CHILDREN = 48;
constexpr u32 MAX_WATCHED = 2 * MAX_PIPES + MAX_CHILDREN + winsock::MAX_SOCKETS;
constexpr u64 DEFAULT_PIPE_BYTES = 16384;
constexpr u64 LEAST_PIPE_BYTES = 4096;
constexpr u64 MOST_PIPE_BYTES = 65536;
constexpr u64 STACK_BYTES = 65536;
constexpr u32 PIPE_NAME_MAX = 256;
constexpr u64 CROWDED_WAIT_MS = 10;
constexpr i32 NONE = -1;

struct Node {
    Node* next;
    Overlapped* overlapped;
    u64 key;
    u8* at;
    u32 length;
    u32 done;
    u32 status;
    i32 event;
    bool packet;
};

struct Queue {
    Node* first;
    Node* last;

    void push(Node* n) {
        n->next = nullptr;
        if (last) last->next = n;
        else first = n;
        last = n;
    }
    Node* pop() {
        Node* n = first;
        if (!n) return nullptr;
        first = n->next;
        if (!first) last = nullptr;
        n->next = nullptr;
        return n;
    }
};

struct Pipe {
    bool used;
    bool server;
    bool overlapped;
    bool connected;
    bool closing;
    u8 access;
    u32 users;
    i32 object;
    i32 port;
    u64 key;
    u64 reader;
    u64 writer;
    u64 offer_reader;
    u64 offer_writer;
    u64 capacity;
    u32 limit;
    char* name;
    Queue reads;
    Queue writes;
    Queue connects;
};

struct Port {
    bool used;
    Queue packets;
};

struct Child {
    bool used;
    bool running;
    bool killed;
    bool group;
    u32 objects;
    u32 code;
    u32 id;
    u64 handle;
};

struct State {
    bool started;
    u64 control_reader;
    u64 control_writer;
    u32 next_child;
    Pipe pipes[MAX_PIPES];
    Port ports[MAX_PORTS];
    Child children[MAX_CHILDREN];
    Teb teb;
};

inline State g_state;

inline void reset() {
    u8* raw = reinterpret_cast<u8*>(&g_state);
    for (usize i = 0; i < sizeof(g_state); ++i) raw[i] = 0;
}

inline bool pipes_available() { return g_runtime->pipe_make && g_runtime->pipe_read && g_runtime->pipe_write && g_runtime->handle_close && g_runtime->io_wait; }

inline u32 error_of_status(u32 status) {
    switch (status) {
        case 0: return 0;
        case STATUS_PENDING: return ERROR_IO_INCOMPLETE;
        case STATUS_END_OF_FILE: return ERROR_HANDLE_EOF;
        case STATUS_PIPE_BROKEN: return ERROR_BROKEN_PIPE;
        case STATUS_PIPE_DISCONNECTED: return ERROR_PIPE_NOT_CONNECTED;
        case STATUS_CANCELLED: return ERROR_OPERATION_ABORTED;
        default: return winsock::error_of_status(status);
    }
}

inline void kick() {
    u8 one = 1;
    if (g_state.started) g_runtime->pipe_write(g_state.control_writer, &one, 1);
}

inline void recount() {
    u32 n = 0;
    for (const Pipe& p : g_state.pipes) {
        if (p.used) n += (p.reads.first ? 1 : 0) + (p.writes.first ? 1 : 0);
    }
    for (const Child& c : g_state.children) n += c.used && c.running ? 1 : 0;
    n += winsock::busy();
    n += console::present() ? 1 : 0;
    sync::store(&sync::g_sync.outside, n);
}

inline Port* port_at(i32 object) {
    if (object == NONE) return nullptr;
    const sync::Object& o = objects::table().items[object];
    return o.kind == sync::OBJ_PORT ? &g_state.ports[o.count] : nullptr;
}

inline void settle(Node* n, i32 object, i32 port, u64 key, u32 bytes, u32 status) {
    if (n->overlapped) {
        memory::open_for_write(n->overlapped, sizeof(Overlapped));
        n->overlapped->transferred = bytes;
        __atomic_store_n(&n->overlapped->internal, static_cast<u64>(status), __ATOMIC_RELEASE);
    }
    if (n->event != NONE) {
        objects::table().items[n->event].signaled = true;
        objects::unref(n->event);
        n->event = NONE;
    }
    if (object != NONE) objects::table().items[object].signaled = true;
    Port* p = n->packet ? port_at(port) : nullptr;
    if (p) {
        n->key = key;
        n->done = bytes;
        n->status = status;
        p->packets.push(n);
    } else {
        g_world.heap.free(n);
    }
    objects::changed();
}

inline void settle(Node* n, const Pipe& p, u32 bytes, u32 status) { settle(n, p.object, p.port, p.key, bytes, status); }

inline Node* make_node(Overlapped* ov, i32 object, u32* error, u64 bytes = sizeof(Node)) {
    memory::open_for_write(ov, sizeof(Overlapped));
    i32 event = NONE;
    u64 wanted = ov->event & ~1ull;
    if (wanted) {
        sync::Object* e = objects::resolve(wanted, &event);
        if (!e || e->kind != sync::OBJ_EVENT) {
            *error = ERROR_INVALID_HANDLE;
            return nullptr;
        }
    }
    Node* n = static_cast<Node*>(g_world.heap.alloc(bytes));
    if (!n) {
        *error = ERROR_NOT_ENOUGH_MEMORY;
        return nullptr;
    }
    *n = Node{ nullptr, ov, 0, nullptr, 0, 0, 0, event, (ov->event & 1) == 0 };
    if (event != NONE) {
        ++objects::table().items[event].refs;
        objects::table().items[event].signaled = false;
    }
    if (object != NONE) objects::table().items[object].signaled = false;
    ov->transferred = 0;
    __atomic_store_n(&ov->internal, static_cast<u64>(STATUS_PENDING), __ATOMIC_RELEASE);
    return n;
}

inline void refuse(Node* n, u32 status) {
    settle(n, NONE, NONE, 0, 0, status);
}

inline void serve_reads(Pipe& p) {
    while (p.reads.first) {
        Node* n = p.reads.first;
        memory::open_for_write(n->at, n->length);
        i64 got = g_runtime->pipe_read(p.reader, n->at, n->length);
        if (got == IO_AGAIN) return;
        p.reads.pop();
        if (got > 0) settle(n, p, static_cast<u32>(got), 0);
        else settle(n, p, 0, got == 0 || got == IO_CLOSED ? STATUS_PIPE_BROKEN : STATUS_ACCESS_VIOLATION_IO);
    }
}

inline void serve_writes(Pipe& p) {
    while (p.writes.first) {
        Node* n = p.writes.first;
        while (n->done < n->length) {
            i64 put = g_runtime->pipe_write(p.writer, n->at + n->done, n->length - n->done);
            if (put == IO_AGAIN) return;
            if (put <= 0) {
                p.writes.pop();
                settle(n, p, n->done, put == IO_CLOSED || put == 0 ? STATUS_PIPE_BROKEN : STATUS_ACCESS_VIOLATION_IO);
                n = nullptr;
                break;
            }
            n->done += static_cast<u32>(put);
        }
        if (!n) continue;
        p.writes.pop();
        settle(n, p, n->length, 0);
    }
}

inline void forget_child(Child& c) {
    if (c.objects == 0 && !c.running) c = Child{};
}

inline void serve_children() {
    for (Child& c : g_state.children) {
        if (!c.used || !c.running) continue;
        i64 status = 0;
        i64 r = g_runtime->child_status(c.handle, &status);
        if (r == IO_AGAIN) continue;
        if (!c.killed) c.code = r == 0 ? static_cast<u32>(status) : STATUS_ACCESS_VIOLATION_IO;
        c.running = false;
        g_runtime->handle_close(c.handle);
        c.handle = 0;
        objects::changed();
        forget_child(c);
    }
}

inline u32 gather(IoWait* list) {
    u32 n = 0;
    for (const Pipe& p : g_state.pipes) {
        if (!p.used) continue;
        if (p.reads.first) list[n++] = IoWait{ p.reader, IO_READABLE | IO_HANGUP, 0 };
        if (p.writes.first) list[n++] = IoWait{ p.writer, IO_WRITABLE | IO_HANGUP, 0 };
    }
    for (const Child& c : g_state.children) {
        if (c.used && c.running) list[n++] = IoWait{ c.handle, IO_READABLE | IO_HANGUP, 0 };
    }
    return n + winsock::gather(list + n);
}

inline u32 serve(IoWait* list) {
    sync::Host guard;
    u8 drained[64];
    while (g_runtime->pipe_read(g_state.control_reader, drained, sizeof(drained)) == static_cast<i64>(sizeof(drained))) {}
    for (Pipe& p : g_state.pipes) {
        if (!p.used) continue;
        serve_reads(p);
        serve_writes(p);
    }
    serve_children();
    winsock::serve();
    recount();
    return gather(list);
}

inline void wait_for_any(const IoWait* list, u32 count, u64 most) {
    constexpr u32 ROOM = IO_WAIT_MAX - 1;
    IoWait batch[IO_WAIT_MAX];
    u32 rounds = count <= ROOM ? 1 : (count + ROOM - 1) / ROOM;
    for (u32 round = 0; round < rounds; ++round) {
        batch[0] = IoWait{ g_state.control_reader, IO_READABLE, 0 };
        u32 n = 1;
        for (u32 i = round * ROOM; i < count && n < IO_WAIT_MAX; ++i) batch[n++] = list[i];
        u64 patience = rounds == 1 ? sync::FOREVER : (round + 1 == rounds ? CROWDED_WAIT_MS : 0);
        if (most < patience) patience = most;
        if (g_runtime->io_wait(batch, n, patience) > 0) return;
    }
}

inline void watch(u64) {
    g_runtime->set_teb(&g_state.teb);
    IoWait list[MAX_WATCHED + 1];
    for (;;) {
        sync::store(&sync::g_sync.serving, 1);
        u32 count = serve(list);
        sync::store(&sync::g_sync.serving, 0);
        console::attend();
        u64 most = sync::FOREVER;
        if (console::watched(&list[count], &most)) ++count;
        wait_for_any(list, count, most);
    }
}

inline bool start() {
    if (g_state.started) return true;
    if (!pipes_available() || !sync::available() || !g_runtime->spawn || !g_runtime->set_teb) return false;
    if (g_runtime->pipe_make(LEAST_PIPE_BYTES, &g_state.control_reader, &g_state.control_writer) != 0) return false;
    u8* stack = memory::host_map(STACK_BYTES);
    bool ok = stack != nullptr;
    if (ok) {
        g_state.teb = Teb{};
        g_state.teb.self = reinterpret_cast<u64>(&g_state.teb);
        g_state.teb.host_slot = sync::IO_SLOT;
        g_state.teb.stack_limit = reinterpret_cast<u64>(stack);
        g_state.teb.stack_base = reinterpret_cast<u64>(stack + STACK_BYTES);
        g_state.teb.client_thread = ~0u;
        sync::enter_multi();
        ok = g_runtime->spawn(&watch, sync::IO_SLOT, stack + STACK_BYTES - 8);
        if (!ok) memory::host_unmap(stack, STACK_BYTES);
    }
    if (!ok) {
        g_runtime->handle_close(g_state.control_reader);
        g_runtime->handle_close(g_state.control_writer);
        return false;
    }
    g_state.started = true;
    return true;
}

inline void close_end(u64* end) {
    if (*end) g_runtime->handle_close(*end);
    *end = 0;
}

inline void cancel(Pipe& p, Queue& q, const Overlapped* only, u32 status, u32* cancelled) {
    Queue kept{};
    while (Node* n = q.pop()) {
        if (only && n->overlapped != only) {
            kept.push(n);
            continue;
        }
        settle(n, p, n->done, status);
        ++*cancelled;
    }
    q = kept;
}

inline u32 cancel_all(Pipe& p, const Overlapped* only, u32 status) {
    u32 n = 0;
    cancel(p, p.reads, only, status, &n);
    cancel(p, p.writes, only, status, &n);
    cancel(p, p.connects, only, status, &n);
    recount();
    if (n) kick();
    return n;
}

inline void shut(Pipe& p) {
    close_end(&p.reader);
    close_end(&p.writer);
    close_end(&p.offer_reader);
    close_end(&p.offer_writer);
    if (p.name) g_world.heap.free(p.name);
    p = Pipe{};
}

inline void leave_pipe(Pipe& p) {
    if (--p.users == 0 && p.closing) shut(p);
}

inline void release(u8 kind, u32 index) {
    if (kind == sync::OBJ_SCREEN) {
        console::drop_screen(index);
    } else if (kind == sync::OBJ_PIPE) {
        Pipe& p = g_state.pipes[index];
        cancel_all(p, nullptr, STATUS_CANCELLED);
        i32 port = p.port;
        p.port = NONE;
        p.object = NONE;
        p.closing = true;
        if (p.users == 0) shut(p);
        if (port != NONE) objects::unref(port);
    } else if (kind == sync::OBJ_SOCKET) {
        winsock::release(index);
    } else if (kind == sync::OBJ_PORT) {
        Port& p = g_state.ports[index];
        while (Node* n = p.packets.pop()) g_world.heap.free(n);
        p = Port{};
    } else if (kind == sync::OBJ_PROCESS || kind == sync::OBJ_CHILD_THREAD) {
        Child& c = g_state.children[index];
        if (c.objects) --c.objects;
        forget_child(c);
    }
}

inline bool ready(const sync::Object& o) {
    switch (o.kind) {
        case sync::OBJ_SOCKET:
        case sync::OBJ_PIPE: return o.signaled;
        case sync::OBJ_PORT: return g_state.ports[o.count].packets.first != nullptr;
        case sync::OBJ_PROCESS:
        case sync::OBJ_CHILD_THREAD: return !g_state.children[o.count].running;
        case sync::OBJ_FILE:
        case sync::OBJ_SCREEN:
        case sync::OBJ_NULL: return true;
        case sync::OBJ_STANDARD: return o.count == 0 && console::input_ready();
        default: return false;
    }
}

inline bool child_exit(u32 index, u32* code) {
    const Child& c = g_state.children[index];
    if (c.running) return false;
    *code = c.code;
    return true;
}

inline Pipe* pipe_of(u64 handle, i32* object = nullptr) {
    sync::Object* o = objects::resolve(handle, object);
    return o && o->kind == sync::OBJ_PIPE ? &g_state.pipes[o->count] : nullptr;
}

inline u64 new_handle(u8 kind, u32 index, bool inherit) {
    i32 object = objects::allocate(kind, nullptr);
    if (object < 0) return 0;
    objects::table().items[object].count = static_cast<i32>(index);
    u64 handle = objects::handle_for(object);
    if (!handle) {
        objects::table().items[object] = sync::Object{};
        return 0;
    }
    objects::table().inherit[objects::handle_slot(handle)] = inherit;
    return handle;
}

inline i32 socket_of(u64 handle, i32* object = nullptr) {
    sync::Object* o = objects::resolve(handle, object);
    return o && o->kind == sync::OBJ_SOCKET ? o->count : NONE;
}

inline Pipe* free_pipe() {
    for (Pipe& p : g_state.pipes)
        if (!p.used) return &p;
    return nullptr;
}

inline u64 publish(Pipe* p, bool inherit) {
    p->used = true;
    p->port = NONE;
    p->object = NONE;
    u64 handle = new_handle(sync::OBJ_PIPE, static_cast<u32>(p - g_state.pipes), inherit);
    if (handle) objects::resolve(handle, &p->object);
    return handle;
}

inline bool inherits(const void* security) {
    struct Attributes {
        u32 length;
        u64 descriptor;
        i32 inherit;
    };
    return security && static_cast<const Attributes*>(security)->inherit != 0;
}

inline u64 pipe_bytes(u64 wanted) {
    if (wanted == 0) return DEFAULT_PIPE_BYTES;
    return wanted < LEAST_PIPE_BYTES ? LEAST_PIPE_BYTES : wanted > MOST_PIPE_BYTES ? MOST_PIPE_BYTES : wanted;
}

inline bool make_offer(Pipe& p) {
    bool ok = true;
    if (p.access & PIPE_ACCESS_INBOUND) ok = g_runtime->pipe_make(p.capacity, &p.reader, &p.offer_writer) == 0;
    if (ok && (p.access & PIPE_ACCESS_OUTBOUND)) ok = g_runtime->pipe_make(p.capacity, &p.offer_reader, &p.writer) == 0;
    if (ok) return true;
    close_end(&p.reader);
    close_end(&p.writer);
    close_end(&p.offer_reader);
    close_end(&p.offer_writer);
    return false;
}

inline bool offered(const Pipe& p) { return p.offer_reader || p.offer_writer; }

inline const char* pipe_name(const char* path) {
    const char* prefix = "\\\\.\\pipe\\";
    u32 i = 0;
    for (; prefix[i]; ++i) {
        char c = path[i] == '/' ? '\\' : detail::fold(path[i]);
        if (c != prefix[i]) return nullptr;
    }
    return path + i;
}

inline bool null_name(const char* name) {
    const char* rest = name;
    if (rest[0] == '\\' && rest[1] == '\\' && (rest[2] == '.' || rest[2] == '?') && rest[3] == '\\') rest += 4;
    return detail::fold(rest[0]) == 'n' && detail::fold(rest[1]) == 'u' && detail::fold(rest[2]) == 'l' && (rest[3] == 0 || (rest[3] == ':' && rest[4] == 0));
}

inline bool wants_read(u32 access) { return (access & (fsys::ACCESS_GENERIC_READ | fsys::ACCESS_GENERIC_ALL | fsys::ACCESS_READ_DATA)) != 0; }

inline u64 connect_client(const char* name, u32 access, u32 flags, bool inherit) {
    if (name[0] == 0) {
        set_last_error(fsys::E_INVALID_NAME);
        return INVALID_HANDLE;
    }
    bool known = false;
    Pipe* server = nullptr;
    for (Pipe& p : g_state.pipes) {
        if (!p.used || !p.server || p.closing || !p.name || !detail::equal_folded(p.name, name)) continue;
        known = true;
        if (!p.connected && offered(p)) {
            server = &p;
            break;
        }
    }
    if (!server) {
        set_last_error(known ? ERROR_PIPE_BUSY : ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE;
    }
    bool reads = wants_read(access);
    bool writes = fsys::wants_write(access);
    if ((reads && !server->offer_reader) || (writes && !server->offer_writer)) {
        set_last_error(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE;
    }
    Pipe* p = free_pipe();
    if (!p) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE;
    }
    *p = Pipe{};
    p->overlapped = (flags & FILE_FLAG_OVERLAPPED) != 0;
    p->connected = true;
    u64 handle = publish(p, inherit);
    if (!handle) {
        *p = Pipe{};
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE;
    }
    if (reads) p->reader = server->offer_reader;
    else close_end(&server->offer_reader);
    if (writes) p->writer = server->offer_writer;
    else close_end(&server->offer_writer);
    server->offer_reader = server->offer_writer = 0;
    server->connected = true;
    while (Node* n = server->connects.pop()) settle(n, *server, 0, 0);
    objects::changed();
    set_last_error(0);
    return handle;
}

inline bool open_special(const char* name, u32 access, const void* security, u32 disposition, u32 flags, u64* handle) {
    if (null_name(name)) {
        *handle = new_handle(sync::OBJ_NULL, 0, inherits(security));
        if (!*handle) {
            *handle = INVALID_HANDLE;
            set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        }
        return true;
    }
    const char* pipe = pipe_name(name);
    if (!pipe) return false;
    if (disposition != fsys::OPEN_EXISTING && disposition != fsys::OPEN_ALWAYS) {
        set_last_error(ERROR_INVALID_PARAMETER);
        *handle = INVALID_HANDLE;
        return true;
    }
    *handle = connect_client(pipe, access, flags, inherits(security));
    return true;
}

inline i32 failed(u32 error) {
    set_last_error(error);
    return 0;
}

inline i32 report(Overlapped* ov) {
    u32 status = static_cast<u32>(__atomic_load_n(&ov->internal, __ATOMIC_ACQUIRE));
    if (status == 0) return 1;
    return failed(error_of_status(status));
}

inline i64 move_now(u64 end, u8* at, u32 length, bool write) { return write ? g_runtime->pipe_write(end, at, length) : g_runtime->pipe_read(end, at, length); }

inline i32 move_blocking(Pipe& p, u8* at, u32 length, u32* moved, bool write) {
    u64 end = 0;
    {
        sync::Host guard;
        end = write ? p.writer : p.reader;
        ++p.users;
    }
    u32 done = 0;
    u32 error = 0;
    for (;;) {
        i64 n = move_now(end, at + done, length - done, write);
        if (n == IO_AGAIN) {
            IoWait one{ end, (write ? IO_WRITABLE : IO_READABLE) | IO_HANGUP, 0 };
            if (g_runtime->io_wait(&one, 1, sync::FOREVER) >= 0) continue;
            error = ERROR_INVALID_HANDLE;
            break;
        }
        if (n <= 0) {
            error = n == 0 || n == IO_CLOSED ? ERROR_BROKEN_PIPE : ERROR_NOACCESS;
            break;
        }
        done += static_cast<u32>(n);
        if (!write || done == length) break;
    }
    {
        sync::Host guard;
        leave_pipe(p);
    }
    if (moved) *moved = done;
    return error ? failed(error) : 1;
}

inline i32 pipe_transfer(u64 handle, u8* at, u32 length, u32* moved, Overlapped* ov, bool write) {
    Pipe* p = nullptr;
    Node* n = nullptr;
    {
        sync::Host guard;
        i32 object = NONE;
        p = pipe_of(handle, &object);
        if (!p) return failed(ERROR_INVALID_HANDLE);
        if (!p->connected) return failed(offered(*p) ? ERROR_PIPE_LISTENING : ERROR_PIPE_NOT_CONNECTED);
        if (!(write ? p->writer : p->reader)) return failed(ERROR_ACCESS_DENIED);
        if (p->overlapped && !ov) return failed(ERROR_INVALID_PARAMETER);
        if (length && !at) return failed(ERROR_NOACCESS);
        if (ov) {
            if (p->overlapped && !start()) return failed(ERROR_NOT_ENOUGH_MEMORY);
            u32 error = 0;
            n = make_node(ov, object, &error);
            if (!n) return failed(error);
            n->at = at;
            n->length = length;
            if (length == 0) {
                settle(n, *p, 0, 0);
                return 1;
            }
        }
        if (ov && p->overlapped) {
            Queue& queue = write ? p->writes : p->reads;
            if (!queue.first) {
                i64 r = move_now(write ? p->writer : p->reader, at, length, write);
                if (r > 0 && (!write || r == static_cast<i64>(length))) {
                    settle(n, *p, static_cast<u32>(r), 0);
                    if (moved) *moved = static_cast<u32>(r);
                    return 1;
                }
                if (r > 0) {
                    n->done = static_cast<u32>(r);
                } else if (r != IO_AGAIN) {
                    refuse(n, r == 0 || r == IO_CLOSED ? STATUS_PIPE_BROKEN : STATUS_ACCESS_VIOLATION_IO);
                    return report(ov);
                }
            }
            queue.push(n);
            recount();
            kick();
            return failed(ERROR_IO_PENDING);
        }
    }
    if (length == 0) return 1;
    u32 done = 0;
    i32 result = move_blocking(*p, at, length, &done, write);
    if (moved) *moved = done;
    if (n) {
        sync::Host guard;
        u32 error = last_error();
        settle(n, NONE, NONE, 0, done, result ? 0 : error == ERROR_BROKEN_PIPE ? STATUS_PIPE_BROKEN : STATUS_ACCESS_VIOLATION_IO);
        set_last_error(error);
    }
    return result;
}

inline i32 file_transfer(OpenFile* f, u8* at, u32 length, u32* moved, Overlapped* ov, bool write) {
    u32 error = 0;
    Node* n = make_node(ov, NONE, &error);
    if (!n) return failed(error);
    u64 offset = static_cast<u64>(ov->offset_high) << 32 | ov->offset;
    i64 r = write ? win32::store_file(f, offset, at, length, &error) : win32::fetch_file(f, offset, at, length, &error);
    if (write && r >= 0 && r != static_cast<i64>(length)) error = fsys::E_DISK_FULL;
    if (error) {
        refuse(n, STATUS_ACCESS_VIOLATION_IO);
        return failed(error);
    }
    if (!write && r == 0 && length != 0) {
        refuse(n, STATUS_END_OF_FILE);
        return report(ov);
    }
    if (!f->overlapped) f->position = offset == FS_AT_END ? f->size : offset + static_cast<u64>(r);
    if (moved) *moved = static_cast<u32>(r);
    settle(n, NONE, f->port ? f->port - 1 : NONE, f->key, static_cast<u32>(r), 0);
    return 1;
}

inline u64 standard_handle(u32 stream) { return stream == 0 ? HANDLE_STDIN : stream == 1 ? HANDLE_STDOUT : HANDLE_STDERR; }

inline bool transfer(uptr* handle, void* buffer, u32 length, u32* moved, void* overlapped, bool write, i32* result) {
    Overlapped* ov = static_cast<Overlapped*>(overlapped);
    u8 kind = sync::OBJ_NONE;
    {
        sync::Host guard;
        if (objects::is_object_handle(*handle)) {
            sync::Object* o = objects::resolve(*handle);
            if (!o) return false;
            kind = o->kind;
            if (kind == sync::OBJ_STANDARD) {
                *handle = standard_handle(static_cast<u32>(o->count));
                return false;
            }
        }
        OpenFile* f = ov ? detail::file_of(*handle) : nullptr;
        if (f) {
            *result = file_transfer(f, static_cast<u8*>(buffer), length, moved, ov, write);
            return true;
        }
        if (kind == sync::OBJ_NULL) {
            u32 bytes = write ? length : 0;
            u32 error = 0;
            Node* n = ov ? make_node(ov, NONE, &error) : nullptr;
            if (ov && !n) {
                *result = failed(error);
            } else if (n && !write && length) {
                refuse(n, STATUS_END_OF_FILE);
                *result = report(ov);
            } else {
                if (n) settle(n, NONE, NONE, 0, bytes, 0);
                if (moved) *moved = bytes;
                *result = 1;
            }
            return true;
        }
    }
    if (kind == sync::OBJ_SOCKET) {
        *result = winsock::transfer(*handle, static_cast<u8*>(buffer), length, moved, ov, write);
        return true;
    }
    if (kind != sync::OBJ_PIPE) return false;
    *result = pipe_transfer(*handle, static_cast<u8*>(buffer), length, moved, ov, write);
    return true;
}

inline bool wait_change(u32 epoch, const sync::Deadline& deadline) {
    if (deadline.total == 0 || deadline.expired()) return false;
    return sync::block(&objects::table().epoch, epoch, deadline.remaining()) != 1;
}

inline sync::Deadline deadline_of(u32 milliseconds) { return sync::Deadline(milliseconds == INFINITE_WAIT ? sync::FOREVER : milliseconds); }

inline void copy_standard(u64 handle, bool write, StandardHandle* out) {
    *out = StandardHandle{ Standard::Null, 0 };
    if (handle == 0 || handle == INVALID_HANDLE) return;
    if (objects::is_object_handle(handle)) {
        sync::Object* o = objects::resolve(handle);
        if (!o) return;
        if (o->kind == sync::OBJ_STANDARD) handle = standard_handle(static_cast<u32>(o->count));
        if (o->kind == sync::OBJ_PIPE) {
            const Pipe& p = g_state.pipes[o->count];
            u64 end = write ? (p.writer ? p.writer : p.reader) : (p.reader ? p.reader : p.writer);
            u64 copy = 0;
            if (end && g_runtime->handle_copy(end, &copy) == 0) *out = StandardHandle{ Standard::Handle, copy };
            return;
        }
    }
    if (detail::is_std_handle(handle)) {
        const i32 stream = console::stream_of(handle);
        if (stream == 0) {
            *out = StandardHandle{ Standard::Terminal, 0, true };
            return;
        }
        *out = g_runtime->standard_copy(handle == HANDLE_STDIN ? 0 : handle == HANDLE_STDOUT ? 1 : 2);
        out->terminal = stream > 0 && out->kind == Standard::Handle;
        return;
    }
    OpenFile* f = detail::file_of(handle);
    u64 copy = 0;
    if (f && f->work && g_runtime->file_copy && g_runtime->file_copy(f->platform, &copy) == 0) {
        f->shared = true;
        *out = StandardHandle{ Standard::Handle, copy };
    }
}

}

namespace files {

inline void finish(u32 index) {
    OpenFile& f = g_extra.files[index];
    i32 port = f.port;
    if (f.work && mapping::keep_file(f.platform, f.delete_on_close ? g_extra.delete_paths[index] : nullptr)) {
    } else if (f.work) {
        if (g_runtime->fs_close) g_runtime->fs_close(f.platform);
        if (f.delete_on_close && g_runtime->fs_remove) g_runtime->fs_remove(g_extra.delete_paths[index], f.directory ? 1 : 0);
    } else if (g_runtime->file_close) {
        g_runtime->file_close(f.platform);
    }
    f = OpenFile{};
    g_extra.delete_paths[index][0] = 0;
    if (port) objects::unref(port - 1);
}

inline void drop(u32 index) {
    OpenFile& f = g_extra.files[index];
    if (f.copies) --f.copies;
    if (f.closed && f.copies == 0) finish(index);
}

inline void close(u32 index) {
    OpenFile& f = g_extra.files[index];
    f.closed = true;
    if (f.copies == 0) finish(index);
}

}

namespace win32 {

PEHOST_WINAPI inline i32 CreatePipe(uptr* read, uptr* write, const void* security, u32 bytes) {
    if (!read || !write) return io::failed(ERROR_INVALID_PARAMETER);
    if (!io::pipes_available()) return io::failed(ERROR_NOT_SUPPORTED);
    sync::Host guard;
    u64 reader = 0;
    u64 writer = 0;
    if (g_runtime->pipe_make(io::pipe_bytes(bytes), &reader, &writer) != 0) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
    u64 handles[2] = {};
    u64* ends[2] = { &reader, &writer };
    for (u32 i = 0; i < 2; ++i) {
        io::Pipe* p = io::free_pipe();
        if (!p) break;
        *p = io::Pipe{};
        p->connected = true;
        handles[i] = io::publish(p, io::inherits(security));
        if (!handles[i]) {
            *p = io::Pipe{};
            break;
        }
        (i == 0 ? p->reader : p->writer) = *ends[i];
        *ends[i] = 0;
    }
    if (!handles[0] || !handles[1]) {
        if (handles[0]) objects::close(handles[0]);
        io::close_end(&reader);
        io::close_end(&writer);
        return io::failed(ERROR_NOT_ENOUGH_MEMORY);
    }
    *read = handles[0];
    *write = handles[1];
    return 1;
}

PEHOST_WINAPI inline uptr CreateNamedPipeA(const char* path, u32 open_mode, u32 pipe_mode, u32 instances, u32 out_bytes, u32 in_bytes, u32, const void* security) {
    auto refuse = [](u32 error) {
        set_last_error(error);
        return INVALID_HANDLE;
    };
    if (!path) return refuse(ERROR_PATH_NOT_FOUND);
    if (!io::pipes_available()) return refuse(ERROR_NOT_SUPPORTED);
    const char* name = io::pipe_name(path);
    u32 length = name ? detail::text_length(name) : 0;
    if (length == 0 || length > io::PIPE_NAME_MAX) return refuse(fsys::E_INVALID_NAME);
    u32 access = open_mode & 3;
    if (access == 0 || instances == 0 || instances > PIPE_UNLIMITED_INSTANCES || (pipe_mode & ~PIPE_MODES_KNOWN)) return refuse(ERROR_INVALID_PARAMETER);
    if (pipe_mode & PIPE_MODES_REFUSED) return refuse(ERROR_NOT_SUPPORTED);
    sync::Host guard;
    u32 count = 0;
    for (const io::Pipe& p : io::g_state.pipes) {
        if (!p.used || !p.server || p.closing || !p.name || !detail::equal_folded(p.name, name)) continue;
        if ((open_mode & FILE_FLAG_FIRST_PIPE_INSTANCE) || p.access != access) return refuse(ERROR_ACCESS_DENIED);
        if (p.limit < instances) instances = p.limit;
        ++count;
    }
    if (count >= instances && instances != PIPE_UNLIMITED_INSTANCES) return refuse(ERROR_PIPE_BUSY);
    io::Pipe* p = io::free_pipe();
    if (!p) return refuse(ERROR_NOT_ENOUGH_MEMORY);
    *p = io::Pipe{};
    p->server = true;
    p->overlapped = (open_mode & FILE_FLAG_OVERLAPPED) != 0;
    p->access = static_cast<u8>(access);
    p->limit = instances;
    p->capacity = io::pipe_bytes(out_bytes > in_bytes ? out_bytes : in_bytes);
    p->name = static_cast<char*>(g_world.heap.alloc(length + 1ull));
    bool ok = p->name != nullptr;
    if (ok) detail::copy_text(p->name, length + 1, name);
    ok = ok && io::make_offer(*p);
    u64 handle = ok ? io::publish(p, io::inherits(security)) : 0;
    if (!handle) {
        io::shut(*p);
        return refuse(ERROR_NOT_ENOUGH_MEMORY);
    }
    set_last_error(count ? ERROR_ALREADY_EXISTS : 0);
    return handle;
}

PEHOST_WINAPI inline uptr CreateNamedPipeW(const u16* path, u32 open_mode, u32 pipe_mode, u32 instances, u32 out_bytes, u32 in_bytes, u32 timeout, const void* security) {
    HeapText narrow;
    u32 e = narrow.take(path, 2 * io::PIPE_NAME_MAX);
    if (e) {
        set_last_error(e);
        return INVALID_HANDLE;
    }
    return CreateNamedPipeA(narrow.text, open_mode, pipe_mode, instances, out_bytes, in_bytes, timeout, security);
}

PEHOST_WINAPI inline i32 ConnectNamedPipe(uptr handle, Overlapped* ov) {
    for (bool waited = false;; waited = true) {
        u32 epoch = sync::load(&objects::table().epoch);
        {
            sync::Host guard;
            i32 object = io::NONE;
            io::Pipe* p = io::pipe_of(handle, &object);
            if (!p) return io::failed(ERROR_INVALID_HANDLE);
            if (!p->server) return io::failed(ERROR_INVALID_FUNCTION);
            if (p->connected) return waited ? 1 : io::failed(ERROR_PIPE_CONNECTED);
            if (p->overlapped && !ov) return io::failed(ERROR_INVALID_PARAMETER);
            if (!io::offered(*p) && !io::make_offer(*p)) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
            if (p->overlapped) {
                u32 error = 0;
                io::Node* n = io::make_node(ov, object, &error);
                if (!n) return io::failed(error);
                p->connects.push(n);
                return io::failed(ERROR_IO_PENDING);
            }
        }
        io::wait_change(epoch, io::deadline_of(INFINITE_WAIT));
    }
}

PEHOST_WINAPI inline i32 DisconnectNamedPipe(uptr handle) {
    sync::Host guard;
    io::Pipe* p = io::pipe_of(handle);
    if (!p) return io::failed(ERROR_INVALID_HANDLE);
    if (!p->server) return io::failed(ERROR_INVALID_FUNCTION);
    if (p->users) return io::failed(ERROR_PIPE_BUSY);
    io::cancel_all(*p, nullptr, STATUS_PIPE_DISCONNECTED);
    io::close_end(&p->reader);
    io::close_end(&p->writer);
    io::close_end(&p->offer_reader);
    io::close_end(&p->offer_writer);
    p->connected = false;
    return 1;
}

PEHOST_WINAPI inline i32 GetOverlappedResult(uptr handle, Overlapped* ov, u32* moved, i32 wait) {
    if (!ov || !moved) return io::failed(ERROR_INVALID_PARAMETER);
    for (;;) {
        u32 epoch = sync::load(&objects::table().epoch);
        u32 status = static_cast<u32>(__atomic_load_n(&ov->internal, __ATOMIC_ACQUIRE));
        if (status != STATUS_PENDING) {
            *moved = static_cast<u32>(ov->transferred);
            return io::report(ov);
        }
        if (!wait) return io::failed(ERROR_IO_INCOMPLETE);
        {
            sync::Host guard;
            if (!io::pipe_of(handle) && io::socket_of(handle) == io::NONE) return io::failed(ERROR_INVALID_HANDLE);
        }
        io::wait_change(epoch, io::deadline_of(INFINITE_WAIT));
    }
}

PEHOST_WINAPI inline i32 CancelIoEx(uptr handle, const Overlapped* only) {
    sync::Host guard;
    if (const i32 socket = io::socket_of(handle); socket != io::NONE) return winsock::cancel(static_cast<u32>(socket), only) ? 1 : io::failed(ERROR_NOT_FOUND);
    io::Pipe* p = io::pipe_of(handle);
    if (!p) return io::failed(detail::file_of(handle) ? ERROR_NOT_FOUND : ERROR_INVALID_HANDLE);
    return io::cancel_all(*p, only, STATUS_CANCELLED) ? 1 : io::failed(ERROR_NOT_FOUND);
}

PEHOST_WINAPI inline i32 CancelIo(uptr handle) { return CancelIoEx(handle, nullptr) || last_error() == ERROR_NOT_FOUND ? 1 : 0; }

PEHOST_WINAPI inline uptr CreateIoCompletionPort(uptr file, uptr existing, uptr key, u32) {
    sync::Host guard;
    i32 port = io::NONE;
    if (existing) {
        sync::Object* o = objects::resolve(existing, &port);
        if (!o || o->kind != sync::OBJ_PORT) return io::failed(ERROR_INVALID_HANDLE);
    }
    if (file == INVALID_HANDLE) {
        if (existing) return io::failed(ERROR_INVALID_PARAMETER);
    } else {
        io::Pipe* p = io::pipe_of(file);
        OpenFile* f = p ? nullptr : detail::file_of(file);
        const i32 socket = io::socket_of(file);
        if (!p && !f && socket == io::NONE) return io::failed(ERROR_INVALID_HANDLE);
        if ((p && (!p->overlapped || p->port != io::NONE)) || (f && (!f->overlapped || f->port)) || (socket != io::NONE && !winsock::attach(static_cast<u32>(socket), io::NONE, 0))) return io::failed(ERROR_INVALID_PARAMETER);
    }
    u64 handle = existing;
    if (!existing) {
        u32 index = 0;
        while (index < io::MAX_PORTS && io::g_state.ports[index].used) ++index;
        if (index < io::MAX_PORTS) handle = io::new_handle(sync::OBJ_PORT, index, false);
        if (!handle) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
        io::g_state.ports[index].used = true;
        objects::resolve(handle, &port);
    }
    if (file != INVALID_HANDLE) {
        ++objects::table().items[port].refs;
        if (io::Pipe* p = io::pipe_of(file)) {
            p->port = port;
            p->key = key;
        } else if (const i32 socket = io::socket_of(file); socket != io::NONE) {
            winsock::attach(static_cast<u32>(socket), port, key);
        } else {
            OpenFile* f = detail::file_of(file);
            f->port = port + 1;
            f->key = key;
        }
    }
    return handle;
}

struct CompletionEntry {
    uptr key;
    Overlapped* overlapped;
    uptr internal;
    u32 bytes;
};

namespace ports {

inline i32 take(u64 handle, CompletionEntry* out, u32 room, u32* count, u32 milliseconds) {
    *count = 0;
    sync::Deadline deadline = io::deadline_of(milliseconds);
    for (bool waited = false;; waited = true) {
        u32 epoch = sync::load(&objects::table().epoch);
        {
            sync::Host guard;
            sync::Object* o = objects::resolve(handle);
            if (!o || o->kind != sync::OBJ_PORT) return io::failed(waited ? ERROR_ABANDONED_WAIT_0 : ERROR_INVALID_HANDLE);
            io::Port& p = io::g_state.ports[o->count];
            while (*count < room) {
                io::Node* n = p.packets.pop();
                if (!n) break;
                out[(*count)++] = CompletionEntry{ static_cast<uptr>(n->key), n->overlapped, n->status, n->done };
                g_world.heap.free(n);
            }
            if (*count) return 1;
        }
        if (!io::wait_change(epoch, deadline)) return io::failed(WAIT_TIMEOUT);
    }
}

}

PEHOST_WINAPI inline i32 GetQueuedCompletionStatus(uptr port, u32* bytes, uptr* key, Overlapped** overlapped, u32 milliseconds) {
    if (!bytes || !key || !overlapped) return io::failed(ERROR_INVALID_PARAMETER);
    *overlapped = nullptr;
    CompletionEntry entry{};
    u32 count = 0;
    if (!ports::take(port, &entry, 1, &count, milliseconds)) return 0;
    *bytes = entry.bytes;
    *key = entry.key;
    *overlapped = entry.overlapped;
    u32 status = static_cast<u32>(entry.internal);
    return status == 0 ? 1 : io::failed(io::error_of_status(status));
}

PEHOST_WINAPI inline i32 GetQueuedCompletionStatusEx(uptr port, CompletionEntry* entries, u32 room, u32* removed, u32 milliseconds, i32) {
    if (!entries || room == 0 || !removed) return io::failed(ERROR_INVALID_PARAMETER);
    return ports::take(port, entries, room, removed, milliseconds);
}

PEHOST_WINAPI inline i32 PostQueuedCompletionStatus(uptr port, u32 bytes, uptr key, Overlapped* overlapped) {
    sync::Host guard;
    i32 object = io::NONE;
    sync::Object* o = objects::resolve(port, &object);
    if (!o || o->kind != sync::OBJ_PORT) return io::failed(ERROR_INVALID_HANDLE);
    io::Node* n = static_cast<io::Node*>(g_world.heap.alloc(sizeof(io::Node)));
    if (!n) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
    *n = io::Node{ nullptr, overlapped, key, nullptr, 0, bytes, 0, io::NONE, true };
    io::g_state.ports[o->count].packets.push(n);
    objects::changed();
    return 1;
}

PEHOST_WINAPI inline i32 DuplicateHandle(uptr source_process, uptr source, uptr target_process, uptr* target, u32, i32 inherit, u32 options) {
    if (source_process != CURRENT_PROCESS || target_process != CURRENT_PROCESS) return io::failed(ERROR_INVALID_HANDLE);
    sync::Host guard;
    i32 index = io::NONE;
    bool pseudo = source == CURRENT_THREAD || detail::is_std_handle(source);
    OpenFile* file = nullptr;
    if (source == CURRENT_THREAD) {
        index = objects::current_thread_object();
        if (index < 0) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
    } else if (!detail::is_std_handle(source) && !objects::resolve(source, &index)) {
        file = detail::file_of(source);
        if (!file) return io::failed(source == CURRENT_PROCESS ? ERROR_NOT_SUPPORTED : ERROR_INVALID_HANDLE);
    }
    if (target) {
        u64 handle = 0;
        if (index != io::NONE) handle = objects::handle_for(index);
        else if (file) handle = io::new_handle(sync::OBJ_FILE, static_cast<u32>(file - g_extra.files), false);
        else handle = io::new_handle(sync::OBJ_STANDARD, source == HANDLE_STDIN ? 0 : source == HANDLE_STDOUT ? 1 : 2, false);
        if (handle == 0) return io::failed(ERROR_NOT_ENOUGH_MEMORY);
        if (file) ++file->copies;
        objects::table().inherit[objects::handle_slot(handle)] = inherit != 0;
        *target = handle;
    }
    if ((options & DUPLICATE_CLOSE_SOURCE) && !pseudo) CloseHandle(source);
    return 1;
}

namespace flags {

constexpr u32 INHERIT = 1;
constexpr u32 PROTECT = 2;

inline bool* inherit_of(u64 handle) {
    if (objects::is_object_handle(handle)) {
        u32 slot = objects::handle_slot(handle);
        return slot == sync::MAX_HANDLES ? nullptr : &objects::table().inherit[slot];
    }
    if (detail::is_std_handle(handle)) return &g_world.standard_inherit[handle == HANDLE_STDIN ? 0 : handle == HANDLE_STDOUT ? 1 : 2];
    OpenFile* f = detail::file_of(handle);
    return f ? &f->inherit : nullptr;
}

}

PEHOST_WINAPI inline i32 SetHandleInformation(uptr handle, u32 mask, u32 values) {
    sync::Host guard;
    bool* inherit = flags::inherit_of(handle);
    if (!inherit) return io::failed(ERROR_INVALID_HANDLE);
    if (mask & ~(flags::INHERIT | flags::PROTECT)) return io::failed(ERROR_INVALID_PARAMETER);
    if (mask & values & flags::PROTECT) return io::failed(ERROR_NOT_SUPPORTED);
    if (mask & flags::INHERIT) *inherit = (values & flags::INHERIT) != 0;
    return 1;
}

PEHOST_WINAPI inline i32 GetHandleInformation(uptr handle, u32* values) {
    sync::Host guard;
    bool* inherit = flags::inherit_of(handle);
    if (!inherit || !values) return io::failed(inherit ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
    *values = *inherit ? flags::INHERIT : 0;
    return 1;
}

}

}
