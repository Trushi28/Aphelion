#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PIECE 9600
#define PIECES 3
#define SMALL 480

static int failures;
static short noise[PIECE * PIECES * 2];
static short beat[SMALL * 2];
static unsigned char file[44 + PIECE * 4];
static volatile LONG opened, closed, finished;
static WAVEHDR *order[PIECES];

static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok   " : "FAIL ", what);
    failures += !ok;
}

static void fill(short *to, int count, unsigned dice) {
    for (int i = 0; i < count; i++) {
        dice = dice * 1664525u + 1013904223u;
        to[i] = (short)((int)(dice >> 16) % 20000 + 1) * (dice & 0x8000 ? 1 : -1);
    }
}

static void CALLBACK hear(HWAVEOUT out, UINT message, DWORD_PTR mine, DWORD_PTR header, DWORD_PTR rest) {
    if (mine != 1234) failures++;
    if (message == WOM_OPEN) InterlockedIncrement(&opened);
    if (message == WOM_CLOSE) InterlockedIncrement(&closed);
    if (message == WOM_DONE) {
        LONG n = InterlockedIncrement(&finished);
        if (n <= PIECES) order[n - 1] = (WAVEHDR *)header;
    }
}

static WAVEFORMATEX form(int channels, int rate, int bits) {
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, (WORD)channels, (DWORD)rate, (DWORD)(rate * channels * bits / 8), (WORD)(channels * bits / 8), (WORD)bits, 0 };
    return f;
}

static DWORD frames(HWAVEOUT out) {
    MMTIME t = { TIME_SAMPLES };
    return waveOutGetPosition(out, &t, sizeof t) == MMSYSERR_NOERROR && t.wType == TIME_SAMPLES ? t.u.sample : ~0u;
}

static int until(WAVEHDR *h, int milliseconds) {
    DWORD from = timeGetTime();
    while (!(*(volatile DWORD *)&h->dwFlags & WHDR_DONE))
        if (timeGetTime() - from > (DWORD)milliseconds) return 0;
        else Sleep(2);
    return 1;
}

static void whole(void) {
    WAVEFORMATEX f = form(2, 48000, 16);
    WAVEHDR h[PIECES] = { 0 };
    HWAVEOUT out = 0;
    int good = 1;
    check(waveOutOpen(&out, WAVE_MAPPER, &f, (DWORD_PTR)hear, 1234, CALLBACK_FUNCTION) == 0 && opened == 1, "a device opens and says so");
    for (int i = 0; i < PIECES; i++) {
        h[i].lpData = (char *)(noise + i * PIECE * 2);
        h[i].dwBufferLength = PIECE * 4;
        good &= waveOutPrepareHeader(out, &h[i], sizeof h[i]) == 0 && waveOutWrite(out, &h[i], sizeof h[i]) == 0;
    }
    check(good, "three pieces are queued");
    check(waveOutWrite(out, &h[2], sizeof h[2]) == WAVERR_STILLPLAYING && waveOutClose(out) == WAVERR_STILLPLAYING && waveOutUnprepareHeader(out, &h[2], sizeof h[2]) == WAVERR_STILLPLAYING, "what is playing cannot be queued twice or closed");
    check(until(&h[2], 20000) && finished == PIECES && order[0] == &h[0] && order[1] == &h[1] && order[2] == &h[2], "they finish in their order");
    check(frames(out) == PIECE * PIECES, "the position is the number of frames played");
    for (int i = 0; i < PIECES; i++) good &= waveOutUnprepareHeader(out, &h[i], sizeof h[i]) == 0 && !(h[i].dwFlags & WHDR_PREPARED);
    check(good && waveOutClose(out) == 0 && closed == 1 && waveOutClose(out) == MMSYSERR_INVALHANDLE, "it closes once");
}

static void again(void) {
    WAVEFORMATEX f = form(2, 48000, 16);
    WAVEHDR h = { 0 };
    HWAVEOUT out = 0;
    HANDLE rung = CreateEventA(0, FALSE, FALSE, 0);
    DWORD volume = 0;
    waveOutOpen(&out, 0, &f, (DWORD_PTR)rung, 0, CALLBACK_EVENT);
    check(WaitForSingleObject(rung, 5000) == WAIT_OBJECT_0, "an event tells of the opening");
    h.lpData = (char *)beat;
    h.dwBufferLength = sizeof beat;
    h.dwLoops = 20;
    check(waveOutWrite(out, &h, sizeof h) == WAVERR_UNPREPARED && waveOutPrepareHeader(out, &h, sizeof h) == 0, "a header has to be prepared");
    h.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
    waveOutWrite(out, &h, sizeof h);
    check(WaitForSingleObject(rung, 20000) == WAIT_OBJECT_0 && (h.dwFlags & WHDR_DONE) && frames(out) == SMALL * 20, "a loop plays twenty times, then its event comes");
    h.dwLoops = 0xFFFFFFFF;
    waveOutWrite(out, &h, sizeof h);
    Sleep(300);
    check(!(h.dwFlags & WHDR_DONE) && waveOutPause(out) == 0, "a loop without an end can be paused");
    Sleep(300);
    DWORD at = frames(out);
    Sleep(200);
    check(frames(out) == at && at > SMALL * 20, "and then stands still");
    waveOutRestart(out);
    Sleep(300);
    check(frames(out) > at, "and goes on");
    waveOutBreakLoop(out);
    check(until(&h, 20000) && (at = frames(out)) % SMALL == 0, "a loop can be broken, and plays its round to the end");
    MMTIME t = { TIME_MS }, b = { TIME_BYTES };
    check(waveOutGetPosition(out, &t, sizeof t) == 0 && t.u.ms == at / 48 && waveOutGetPosition(out, &b, sizeof b) == 0 && b.wType == TIME_BYTES && b.u.cb == at * 4, "the position can be had in milliseconds and in bytes");
    waveOutWrite(out, &h, sizeof h);
    Sleep(100);
    check(waveOutReset(out) == 0 && (h.dwFlags & WHDR_DONE) && frames(out) == 0, "a reset ends everything at once");
    check(waveOutSetVolume(out, 0x80008000) == 0 && waveOutGetVolume(out, &volume) == 0 && volume == 0x80008000 && waveOutSetVolume(out, 0xFFFFFFFF) == 0, "the volume is kept");
    check(waveOutClose(out) == 0, "it closes");
    CloseHandle(rung);
}

static void refusals(void) {
    WAVEFORMATEX f = form(2, 48000, 16), bad = form(2, 48000, 12), odd = form(2, 48000, 16);
    HWAVEOUT out = 0;
    WAVEOUTCAPSA c;
    char text[MAXERRORLENGTH];
    odd.nBlockAlign = 3;
    check(waveOutOpen(0, 0, &f, 0, 0, WAVE_FORMAT_QUERY) == 0 && waveOutOpen(0, 0, &bad, 0, 0, WAVE_FORMAT_QUERY) == WAVERR_BADFORMAT && waveOutOpen(&out, 0, &odd, 0, 0, 0) == WAVERR_BADFORMAT, "a format can be asked about");
    check(waveOutOpen(&out, 7, &f, 0, 0, 0) == MMSYSERR_BADDEVICEID && waveOutOpen(&out, 0, 0, 0, 0, 0) == MMSYSERR_INVALPARAM && waveOutReset((HWAVEOUT)1234) == MMSYSERR_INVALHANDLE, "strange devices and handles are refused");
    check(waveOutGetDevCapsA(0, &c, sizeof c) == 0 && !strcmp(c.szPname, "Chorus") && c.wChannels == 2 && (c.dwFormats & WAVE_FORMAT_4S16), "the device has a name and its formats");
    check(waveOutGetErrorTextA(WAVERR_BADFORMAT, text, sizeof text) == 0 && strlen(text) > 10 && waveOutGetErrorTextA(999, text, sizeof text) == MMSYSERR_BADERRNUM, "errors have texts");
}

static void put(int at, unsigned value, int bytes) {
    while (bytes--) {
        file[at++] = (unsigned char)value;
        value >>= 8;
    }
}

static void files(void) {
    HANDLE f;
    DWORD n;
    memcpy(file, "RIFF\0\0\0\0WAVEfmt \20\0\0\0", 20);
    put(4, sizeof file - 8, 4);
    put(20, 1, 2);
    put(22, 2, 2);
    put(24, 48000, 4);
    put(28, 48000 * 4, 4);
    put(32, 4, 2);
    put(34, 16, 2);
    memcpy(file + 36, "data", 4);
    put(40, PIECE * 4, 4);
    fill((short *)(file + 44), PIECE * 2, 77);
    f = CreateFileA("song.tmp", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    WriteFile(f, file, sizeof file, &n, 0);
    CloseHandle(f);
    n = timeGetTime();
    check(PlaySoundA("song.tmp", 0, SND_FILENAME) && timeGetTime() - n >= 150, "a file is played to its end");
    DeleteFileA("song.tmp");
    check(!PlaySoundA("song.tmp", 0, SND_FILENAME | SND_NODEFAULT), "a missing file is not");
    n = timeGetTime();
    check(PlaySoundW((const wchar_t *)file, 0, SND_MEMORY | SND_ASYNC | SND_LOOP) && timeGetTime() - n < 150, "sound from memory starts and returns");
    check(!PlaySoundA((const char *)file, 0, SND_MEMORY | SND_ASYNC | SND_NOSTOP), "it can be told not to interrupt");
    Sleep(400);
    check(PlaySoundA(0, 0, 0), "and is stopped");
    n = timeGetTime();
    check(Beep(1000, 200) && timeGetTime() - n >= 200, "the bell takes its time");
}

int main(void) {
    fill(noise, PIECE * PIECES * 2, 1);
    fill(beat, SMALL * 2, 5);
    if (waveOutGetNumDevs() == 0) {
        WAVEFORMATEX f = form(2, 48000, 16);
        HWAVEOUT out;
        check(waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, 0) == MMSYSERR_BADDEVICEID && !PlaySoundA((const char *)noise, 0, SND_MEMORY), "without a speaker nothing opens");
        printf("song without a speaker failures=%d\n", failures);
        return 3;
    }
    whole();
    again();
    refusals();
    files();
    printf("song done failures=%d\n", failures);
    return 0;
}
