#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static int failures;

static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        printf("FAIL %s (error %lu)\n", what, GetLastError());
        fflush(stdout);
    }
}

static unsigned sum_of(const char *p, unsigned n, unsigned sum) {
    while (n--) sum = sum * 31 + (unsigned char)*p++;
    return sum;
}

static void put(HANDLE to, const char *text) {
    DWORD wrote;
    WriteFile(to, text, (DWORD)strlen(text), &wrote, NULL);
}

static char self[64] = "procs.exe";

static BOOL start(const char *line, HANDLE in, HANDLE out, HANDLE err, PROCESS_INFORMATION *pi) {
    static char text[32768];
    STARTUPINFOA si;
    snprintf(text, sizeof(text), "%s %s", self, line);
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = err;
    return CreateProcessA(NULL, text, NULL, NULL, TRUE, 0, NULL, NULL, &si, pi);
}

static DWORD finish(PROCESS_INFORMATION *pi) {
    DWORD code = 0xDEAD, thread_code = 0xBEEF;
    if (WaitForSingleObject(pi->hProcess, INFINITE) != WAIT_OBJECT_0) return 0xBAD;
    GetExitCodeProcess(pi->hProcess, &code);
    GetExitCodeThread(pi->hThread, &thread_code);
    CloseHandle(pi->hThread);
    CloseHandle(pi->hProcess);
    return code == thread_code ? code : 0xBAD1;
}

static unsigned read_all(HANDLE from, char *to, unsigned room) {
    unsigned total = 0;
    DWORD got;
    while (total < room && ReadFile(from, to + total, room - total, &got, NULL) && got) total += got;
    return total;
}

static DWORD capture(const char *line, char *text, unsigned room) {
    HANDLE r, w;
    PROCESS_INFORMATION pi;
    unsigned n;
    text[0] = 0;
    if (!CreatePipe(&r, &w, NULL, 0)) return 0xBAD2;
    if (!start(line, NULL, w, w, &pi)) {
        CloseHandle(r);
        CloseHandle(w);
        return 0xBAD3;
    }
    CloseHandle(w);
    n = read_all(r, text, room - 1);
    text[n] = 0;
    CloseHandle(r);
    return finish(&pi);
}

static int child(int argc, char **argv) {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), err = GetStdHandle(STD_ERROR_HANDLE), in = GetStdHandle(STD_INPUT_HANDLE);
    static char block[5000];
    DWORD got, wrote;
    const char *what = argv[1];
    if (!strcmp(what, "exit")) return (int)strtoul(argv[2], NULL, 0);
    if (!strcmp(what, "start")) {
        STARTUPINFOA start = { sizeof start };
        PROCESS_INFORMATION made;
        DWORD code = 97;
        char line[256] = "";
        for (int i = 2; i < argc && strlen(line) + strlen(argv[i]) + 2 < sizeof line; i++) strcat(strcat(line, argv[i]), i + 1 < argc ? " " : "");
        if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &start, &made)) {
            printf("%d bits could not start %s: %lu\n", (int)sizeof(void *) * 8, line, GetLastError());
            return 98;
        }
        WaitForSingleObject(made.hProcess, INFINITE);
        GetExitCodeProcess(made.hProcess, &code);
        printf("%d bits saw %s end with %lu\n", (int)sizeof(void *) * 8, argv[2], code);
        return (int)code + 1;
    }
    if (!strcmp(what, "say")) {
        put(out, "to output\n");
        put(err, "to errors\n");
        return 3;
    }
    if (!strcmp(what, "echo")) {
        while (ReadFile(in, block, sizeof(block), &got, NULL) && got) {
            if (!WriteFile(out, block, got, &wrote, NULL) || wrote != got) return 90;
        }
        return 4;
    }
    if (!strcmp(what, "flood")) {
        unsigned left = strtoul(argv[2], NULL, 0), at = 0;
        while (left) {
            unsigned n = left < sizeof(block) ? left : sizeof(block), i;
            for (i = 0; i < n; i++) block[i] = (char)('a' + (at + i) % 23);
            if (!WriteFile(out, block, n, &wrote, NULL) || wrote != n) return 91;
            at += n;
            left -= n;
        }
        return 5;
    }
    if (!strcmp(what, "env")) {
        const char *v = getenv(argv[2]);
        put(out, v ? v : "<unset>");
        return 6;
    }
    if (!strcmp(what, "args")) {
        const char *line = GetCommandLineA();
        printf("%d %u %u", argc, (unsigned)strlen(line), sum_of(line, (unsigned)strlen(line), 0));
        return 7;
    }
    if (!strcmp(what, "where")) {
        GetCurrentDirectoryA(sizeof(block), block);
        put(out, block);
        return 8;
    }
    if (!strcmp(what, "tree")) {
        PROCESS_INFORMATION pi;
        put(out, "parent ");
        if (!start("exit 40", NULL, out, err, &pi)) return 92;
        return (int)finish(&pi) + 1;
    }
    if (!strcmp(what, "sleep")) {
        Sleep(60000);
        return 93;
    }
    if (!strcmp(what, "types")) {
        printf("%lu %lu %lu", GetFileType(in), GetFileType(out), GetFileType(err));
        return 9;
    }
    return 99;
}

static HANDLE feed_to;
static unsigned feed_sum;
#define FEED 200000

static DWORD WINAPI feeder(void *unused) {
    static char block[7001];
    unsigned left = FEED, at = 0;
    DWORD wrote;
    (void)unused;
    while (left) {
        unsigned n = left < sizeof(block) ? left : sizeof(block), i;
        for (i = 0; i < n; i++) block[i] = (char)((at + i) * 7 + (at + i) / 256);
        if (!WriteFile(feed_to, block, n, &wrote, NULL) || wrote != n) return 1;
        feed_sum = sum_of(block, n, feed_sum);
        at += n;
        left -= n;
    }
    CloseHandle(feed_to);
    return 0;
}

static void simple_children(void) {
    static char text[320000];
    char here[300];
    PROCESS_INFORMATION pi;
    HANDLE r, w, r2, w2, nul, t;
    DWORD code, got, wrote;
    unsigned n, i, same;

    code = capture("say", text, sizeof(text));
    check(code == 3 && !strcmp(text, "to output\nto errors\n"), "a child writes to one pipe through both handles and its exit code arrives");
    check(capture("exit 0", text, sizeof(text)) == 0 && capture("exit 0xC0000005", text, sizeof(text)) == 0xC0000005u && capture("exit 259", text, sizeof(text)) == 259, "exit codes are kept in full");
    code = capture("flood 300000", text, sizeof(text));
    n = (unsigned)strlen(text);
    for (i = 0, same = 1; i < n; i++) same = same && text[i] == (char)('a' + i % 23);
    check(code == 5 && n == 300000 && same, "three hundred thousand bytes arrive in order through a small pipe");
    check(capture("tree", text, sizeof(text)) == 41 && !strcmp(text, "parent "), "a child starts a child of its own");

    check(CreatePipe(&r, &w, NULL, 0) && CreatePipe(&r2, &w2, NULL, 0) && start("echo", r, w2, NULL, &pi), "an echoing child starts");
    CloseHandle(r);
    CloseHandle(w2);
    feed_to = w;
    t = CreateThread(NULL, 0, feeder, NULL, 0, NULL);
    n = read_all(r2, text, sizeof(text));
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    check(n == FEED && sum_of(text, n, 0) == feed_sum, "what is written to a child's input comes back unchanged");
    check(!ReadFile(r2, text, 1, &got, NULL) && GetLastError() == ERROR_BROKEN_PIPE && got == 0, "a pipe whose writers are gone reads as broken");
    CloseHandle(r2);
    check(finish(&pi) == 4, "the echoing child ends when its input closes");

    check(CreatePipe(&r, &w, NULL, 0), "another pipe");
    CloseHandle(r);
    check(!WriteFile(w, "x", 1, &wrote, NULL) && GetLastError() == ERROR_BROKEN_PIPE, "writing with no reader left fails");
    CloseHandle(w);

    nul = CreateFileA("NUL", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(nul != INVALID_HANDLE_VALUE && GetFileType(nul) == FILE_TYPE_CHAR && WriteFile(nul, "gone", 4, &wrote, NULL) && wrote == 4 && ReadFile(nul, text, 4, &got, NULL) && got == 0, "the null device swallows writes and reads as empty");
    check(start("echo", nul, nul, nul, &pi) && finish(&pi) == 4, "a child runs with the null device for all three streams");
    CloseHandle(nul);
    check(CreatePipe(&r, &w, NULL, 0) && start("types", NULL, w, INVALID_HANDLE_VALUE, &pi), "a child without input or errors");
    CloseHandle(w);
    text[read_all(r, text, 100)] = 0;
    CloseHandle(r);
    check(finish(&pi) == 9 && !strcmp(text, "2 3 2"), "a missing standard handle is the null device");

    check(start("sleep", NULL, NULL, NULL, &pi) && GetExitCodeProcess(pi.hProcess, &code) && code == STILL_ACTIVE && WaitForSingleObject(pi.hProcess, 20) == WAIT_TIMEOUT && GetProcessId(pi.hProcess) == pi.dwProcessId && pi.dwProcessId != pi.dwThreadId,
          "a running child is still active and not signalled");
    check(TerminateProcess(pi.hProcess, 77), "it can be ended");
    check(finish(&pi) == 77, "with the exit code it was given");

    SetEnvironmentVariableA("PROCS_COLOR", "green=1");
    check(capture("env PROCS_COLOR", text, sizeof(text)) == 6 && !strcmp(text, "green=1"), "a child gets the environment of its parent");
    SetEnvironmentVariableA("PROCS_COLOR", NULL);
    check(capture("env PROCS_COLOR", text, sizeof(text)) == 6 && !strcmp(text, "<unset>"), "a removed variable is gone in the child");
    GetCurrentDirectoryA(sizeof(here), here);
    check(capture("where", text, sizeof(text)) == 8 && !strcmp(text, here), "a child starts in the directory of its parent");
}

static void start_details(void) {
    static char line[32768], text[400], want[80];
    STARTUPINFOA si;
    STARTUPINFOW wsi;
    PROCESS_INFORMATION pi;
    HANDLE r, w, f;
    DWORD wrote, code, got;
    unsigned i;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);

    strcpy(line, self);
    strcat(line, " args ");
    for (i = (unsigned)strlen(line); i < 32700; i++) line[i] = i % 9 == 0 ? ' ' : 'q';
    line[i] = 0;
    CreatePipe(&r, &w, NULL, 0);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = w;
    check(CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi), "a command line of 32,700 characters is accepted");
    CloseHandle(w);
    text[read_all(r, text, sizeof(text) - 1)] = 0;
    CloseHandle(r);
    snprintf(want, sizeof(want), " %u %u", (unsigned)strlen(line), sum_of(line, (unsigned)strlen(line), 0));
    check(finish(&pi) == 7 && strstr(text, want) != NULL && atoi(text) > 3000, "and arrives character for character");

    CreatePipe(&r, &w, NULL, 0);
    si.hStdOutput = w;
    snprintf(line, sizeof(line), "%s env ONLY", self);
    check(CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, "=C:=skipped\0ONLY=this one\0", NULL, &si, &pi), "a child with its own environment starts");
    CloseHandle(w);
    text[read_all(r, text, sizeof(text) - 1)] = 0;
    CloseHandle(r);
    check(finish(&pi) == 6 && !strcmp(text, "this one"), "and sees the variable it was given");

    CreatePipe(&r, &w, NULL, 0);
    memset(&wsi, 0, sizeof(wsi));
    wsi.cb = sizeof(wsi);
    wsi.dwFlags = STARTF_USESTDHANDLES;
    wsi.hStdOutput = w;
    {
        WCHAR wide[80];
        MultiByteToWideChar(CP_UTF8, 0, self, -1, wide, 40);
        wcscat(wide, L" env ONLY");
        check(CreateProcessW(NULL, wide, NULL, NULL, TRUE, CREATE_UNICODE_ENVIRONMENT, L"ONLY=\x20ac\0", NULL, &wsi, &pi), "the wide form starts a child");
    }
    CloseHandle(w);
    text[read_all(r, text, sizeof(text) - 1)] = 0;
    CloseHandle(r);
    check(finish(&pi) == 6 && !strcmp(text, "\xE2\x82\xAC"), "with a wide environment");

    CreateDirectoryA("procs-dir", NULL);
    CreatePipe(&r, &w, NULL, 0);
    si.hStdOutput = w;
    snprintf(line, sizeof(line), "\"%s\" where", self);
    check(CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, "procs-dir", &si, &pi), "a quoted program name and a working directory");
    CloseHandle(w);
    text[read_all(r, text, sizeof(text) - 1)] = 0;
    CloseHandle(r);
    check(finish(&pi) == 8 && strlen(text) > 9 && !strcmp(text + strlen(text) - 9, "procs-dir"), "the child starts in the directory it was given");
    check(!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, "nowhere", &si, &pi) && GetLastError() == ERROR_DIRECTORY, "a working directory that does not exist is refused");
    RemoveDirectoryA("procs-dir");

    f = CreateFileA("procs-out.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    check(f != INVALID_HANDLE_VALUE && WriteFile(f, "first ", 6, &wrote, NULL) && start("say", NULL, f, f, &pi) && finish(&pi) == 3 && WriteFile(f, "last", 4, &wrote, NULL), "a file is the output of a child");
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    check(ReadFile(f, text, sizeof(text), &got, NULL) && got == 30 && !memcmp(text, "first to output\nto errors\nlast", 30), "and both write one after the other");
    check(!CreateProcessA("procs-out.txt", NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) && GetLastError() == ERROR_BAD_EXE_FORMAT, "a file that is not a program is refused");
    CloseHandle(f);
    DeleteFileA("procs-out.txt");
    strcpy(line, "no-such-program.exe -x");
    check(!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) && GetLastError() == ERROR_FILE_NOT_FOUND, "a missing program is not found");
    snprintf(line, sizeof(line), "%s exit 1", self);
    check(!CreateProcessA(NULL, line, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi) && GetLastError() == ERROR_NOT_SUPPORTED, "a suspended start is refused, not ignored");
    si.dwFlags = 0;
    check(CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi) && WaitForSingleObject(pi.hThread, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &code) && code == 1, "the thread handle of a child is signalled too");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

#define JOBS 6

struct job {
    HANDLE pipe, process;
    OVERLAPPED ov;
    char buffer[4096];
    char text[9000];
    unsigned length;
    int reading;
};

static void many_children(void) {
    static struct job jobs[JOBS];
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    unsigned i, open = 0, k, good;
    check(port != NULL, "a completion port");
    for (i = 0; i < JOBS; i++) {
        struct job *j = &jobs[i];
        char name[80], line[80];
        HANDLE client, passed;
        PROCESS_INFORMATION pi;
        STARTUPINFOA si;
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        snprintf(name, sizeof(name), "\\\\.\\pipe\\procs_pid%lu_sp%u", GetCurrentProcessId(), i);
        j->pipe = CreateNamedPipeA(name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, PIPE_UNLIMITED_INSTANCES, 0, 0, INFINITE, NULL);
        check(j->pipe != INVALID_HANDLE_VALUE && CreateIoCompletionPort(j->pipe, port, (ULONG_PTR)j, 0) == port, "a named pipe joins the port");
        check(!ConnectNamedPipe(j->pipe, &j->ov) && GetLastError() == ERROR_IO_PENDING, "waiting for a client is pending");
        client = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        check(client != INVALID_HANDLE_VALUE && DuplicateHandle(GetCurrentProcess(), client, GetCurrentProcess(), &passed, 0, TRUE, DUPLICATE_SAME_ACCESS), "the client end is opened and duplicated");
        CloseHandle(client);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = passed;
        si.hStdError = passed;
        snprintf(line, sizeof(line), "%s flood %u", self, 1000 + i * 1500);
        check(CreateProcessA(NULL, line, NULL, NULL, TRUE, CREATE_NEW_PROCESS_GROUP, NULL, NULL, &si, &pi), "a child per pipe");
        CloseHandle(passed);
        CloseHandle(pi.hThread);
        j->process = pi.hProcess;
        open++;
    }
    while (open) {
        DWORD bytes;
        ULONG_PTR key;
        OVERLAPPED *ov;
        struct job *j;
        if (!GetQueuedCompletionStatus(port, &bytes, &key, &ov, INFINITE) && GetLastError() != ERROR_BROKEN_PIPE) {
            check(0, "a completion");
            break;
        }
        j = (struct job *)key;
        if (!GetOverlappedResult(j->pipe, &j->ov, &bytes, TRUE)) {
            check(GetLastError() == ERROR_BROKEN_PIPE, "a request ends only because the child closed its output");
            CloseHandle(j->pipe);
            open--;
            continue;
        }
        if (j->reading && j->length + bytes <= sizeof(j->text)) {
            memcpy(j->text + j->length, j->buffer, bytes);
            j->length += bytes;
        }
        j->reading = 1;
        memset(&j->ov, 0, sizeof(j->ov));
        if (!ReadFile(j->pipe, j->buffer, sizeof(j->buffer), &bytes, &j->ov) && GetLastError() != ERROR_IO_PENDING) {
            check(GetLastError() == ERROR_BROKEN_PIPE, "a read that fails at once fails because the pipe is broken");
            CloseHandle(j->pipe);
            open--;
        }
    }
    for (i = 0; i < JOBS; i++) {
        struct job *j = &jobs[i];
        DWORD code = 0;
        check(WaitForSingleObject(j->process, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(j->process, &code) && code == 5, "each child ends well");
        CloseHandle(j->process);
        for (k = 0, good = 1; k < j->length; k++) good = good && j->text[k] == (char)('a' + k % 23);
        check(j->length == 1000 + i * 1500 && good, "and its own output arrived whole");
    }
    CloseHandle(port);
}

static HANDLE shared_port;

static DWORD WINAPI port_worker(void *count) {
    DWORD bytes;
    ULONG_PTR key;
    OVERLAPPED *ov;
    while (GetQueuedCompletionStatus(shared_port, &bytes, &key, &ov, INFINITE)) {
        if (key == 0) return 0;
        InterlockedExchangeAdd((LONG *)count, (LONG)bytes);
    }
    return GetLastError();
}

static void requests(void) {
    HANDLE server, client, other, event, port, f, copy, threads[3];
    OVERLAPPED ov, ov2;
    DWORD got, wrote, bytes;
    ULONG_PTR key;
    OVERLAPPED *done;
    char text[64];
    LONG total = 0;
    int i;
    const char *name = "\\\\.\\PIPE\\procs-talk";

    memset(&ov, 0, sizeof(ov));
    memset(&ov2, 0, sizeof(ov2));
    event = CreateEventA(NULL, TRUE, FALSE, NULL);
    server = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE, 1, 4096, 4096, 0, NULL);
    check(server != INVALID_HANDLE_VALUE, "a pipe for both directions");
    check(CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE, 1, 0, 0, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY, "no more instances than allowed");
    check(CreateFileA("\\\\.\\pipe\\nobody", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "a pipe nobody made is not found");
    client = CreateFileA("\\\\.\\pipe\\Procs-Talk", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(client != INVALID_HANDLE_VALUE, "a client connects by a name in any case");
    other = CreateFileA(name, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(other == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY, "a second client finds the pipe busy");
    ov.hEvent = event;
    check(!ConnectNamedPipe(server, &ov) && GetLastError() == ERROR_PIPE_CONNECTED, "the server learns that a client is there already");

    memset(&ov, 0, sizeof(ov));
    ov.hEvent = event;
    check(!ReadFile(server, text, sizeof(text), NULL, &ov) && GetLastError() == ERROR_IO_PENDING && WaitForSingleObject(event, 0) == WAIT_TIMEOUT && !HasOverlappedIoCompleted(&ov), "a read with nothing there is pending");
    check(!GetOverlappedResult(server, &ov, &got, FALSE) && GetLastError() == ERROR_IO_INCOMPLETE, "and incomplete");
    check(WriteFile(client, "ping", 4, &wrote, NULL) && wrote == 4 && WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0 && GetOverlappedResult(server, &ov, &got, FALSE) && got == 4 && !memcmp(text, "ping", 4), "it completes and signals its event when data comes");
    memset(&ov2, 0, sizeof(ov2));
    check((WriteFile(server, "pong!", 5, NULL, &ov2) || GetLastError() == ERROR_IO_PENDING) && GetOverlappedResult(server, &ov2, &wrote, TRUE) && wrote == 5 && ReadFile(client, text, sizeof(text), &got, NULL) && got == 5 && !memcmp(text, "pong!", 5), "the other direction works");

    memset(&ov, 0, sizeof(ov));
    ov.hEvent = event;
    check(!ReadFile(server, text, sizeof(text), NULL, &ov) && GetLastError() == ERROR_IO_PENDING && CancelIo(server) && !GetOverlappedResult(server, &ov, &got, TRUE) && GetLastError() == ERROR_OPERATION_ABORTED, "a pending read can be cancelled");
    CloseHandle(client);
    memset(&ov, 0, sizeof(ov));
    check(!ReadFile(server, text, sizeof(text), NULL, &ov) && (GetLastError() == ERROR_BROKEN_PIPE || (GetLastError() == ERROR_IO_PENDING && !GetOverlappedResult(server, &ov, &got, TRUE) && GetLastError() == ERROR_BROKEN_PIPE)), "a client that leaves breaks the pipe");
    check(DisconnectNamedPipe(server), "the server disconnects it");
    memset(&ov, 0, sizeof(ov));
    ov.hEvent = event;
    check(!ConnectNamedPipe(server, &ov) && GetLastError() == ERROR_IO_PENDING, "and waits for the next");
    client = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    check(client != INVALID_HANDLE_VALUE && WaitForSingleObject(event, INFINITE) == WAIT_OBJECT_0 && GetOverlappedResult(server, &ov, &got, TRUE), "which arrives");
    CloseHandle(client);
    CloseHandle(server);

    port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
    check(!GetQueuedCompletionStatus(port, &bytes, &key, &done, 0) && GetLastError() == WAIT_TIMEOUT && done == NULL && !GetQueuedCompletionStatus(port, &bytes, &key, &done, 15) && GetLastError() == WAIT_TIMEOUT, "an empty port times out");
    check(PostQueuedCompletionStatus(port, 11, 1, &ov) && PostQueuedCompletionStatus(port, 22, 2, NULL) && GetQueuedCompletionStatus(port, &bytes, &key, &done, 0) && bytes == 11 && key == 1 && done == &ov && GetQueuedCompletionStatus(port, &bytes, &key, &done, 0) && bytes == 22 && key == 2 && done == NULL,
          "posted packets come out in order");
    shared_port = port;
    for (i = 0; i < 3; i++) threads[i] = CreateThread(NULL, 0, port_worker, &total, 0, NULL);
    for (i = 1; i <= 300; i++) PostQueuedCompletionStatus(port, i, 5, NULL);
    for (i = 0; i < 3; i++) PostQueuedCompletionStatus(port, 0, 0, NULL);
    check(WaitForMultipleObjects(3, threads, TRUE, INFINITE) == WAIT_OBJECT_0 && total == 45150, "three threads share the packets of a port");
    for (i = 0; i < 3; i++) CloseHandle(threads[i]);

    f = CreateFileA("procs-data.txt", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED, NULL);
    check(f != INVALID_HANDLE_VALUE && CreateIoCompletionPort(f, port, 9, 0) == port, "a file joins the port");
    memset(&ov, 0, sizeof(ov));
    check((WriteFile(f, "0123456789", 10, NULL, &ov) || GetLastError() == ERROR_IO_PENDING) && GetQueuedCompletionStatus(port, &bytes, &key, &done, INFINITE) && bytes == 10 && key == 9 && done == &ov, "a file write completes through the port");
    ov.Offset = 6;
    check((ReadFile(f, text, 8, NULL, &ov) || GetLastError() == ERROR_IO_PENDING) && GetQueuedCompletionStatus(port, &bytes, &key, &done, INFINITE) && bytes == 4 && !memcmp(text, "6789", 4), "a file read starts at its offset");
    check(DuplicateHandle(GetCurrentProcess(), f, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS) && CloseHandle(f) && !GetFileSize(copy, NULL) == 0 && GetFileSize(copy, NULL) == 10 && CloseHandle(copy) && !CloseHandle(copy), "a duplicated file handle outlives the first");
    DeleteFileA("procs-data.txt");
    CloseHandle(port);
    CloseHandle(event);
}

int main(int argc, char **argv) {
    if (argc > 1) return child(argc, argv);
    simple_children();
    start_details();
    many_children();
    requests();
    printf("procs done failures=%d\n", failures);
    return failures ? 1 : 21;
}
