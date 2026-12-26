#include <errno.h>
#include <fcntl.h>
#include <linux/soundcard.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define FRAMES 48000

static int failures;
static short noise[FRAMES * 2];

static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok   " : "FAIL ", what);
    fflush(stdout);
    failures += !ok;
}

static void fill(short *to, int count, unsigned dice) {
    for (int i = 0; i < count; i++) {
        dice = dice * 1664525u + 1013904223u;
        to[i] = (short)((int)(dice >> 16) % 20000 + 1) * (dice & 0x8000 ? 1 : -1);
    }
}

static int set(int fd, unsigned long what, int value) { return ioctl(fd, what, &value) < 0 ? -errno : value; }

static int prepared(int flags) {
    int fd = open("/dev/dsp", flags);
    if (fd < 0) return fd;
    set(fd, SNDCTL_DSP_SETFMT, AFMT_S16_LE);
    set(fd, SNDCTL_DSP_CHANNELS, 2);
    set(fd, SNDCTL_DSP_SPEED, 48000);
    return fd;
}

static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

static int put(int fd, const void *data, size_t bytes, size_t step) {
    const char *from = data;
    while (bytes) {
        ssize_t n = write(fd, from, bytes < step ? bytes : step);
        if (n <= 0) return 0;
        from += n;
        bytes -= n;
    }
    return 1;
}

int main(void) {
    struct stat st;
    int fd = open("/dev/dsp", O_WRONLY);
    if (fd < 0) {
        check(errno == ENODEV, "without a speaker the device cannot be opened");
        printf("dsp without a speaker failures=%d\n", failures);
        return 3;
    }
    check(stat("/dev/dsp", &st) == 0 && S_ISCHR(st.st_mode) && st.st_rdev == 0xE03, "the device looks like one");
    check(set(fd, SOUND_PCM_READ_RATE, 0) == 8000 && set(fd, SOUND_PCM_READ_CHANNELS, 0) == 1 && set(fd, SOUND_PCM_READ_BITS, 0) == 8, "it starts as the oldest programs expect");
    check(set(fd, SNDCTL_DSP_SETFMT, AFMT_S16_LE) == AFMT_S16_LE && set(fd, SNDCTL_DSP_SETFMT, AFMT_MU_LAW) == AFMT_S16_LE && set(fd, SNDCTL_DSP_STEREO, 1) == 1 && set(fd, SNDCTL_DSP_SPEED, 1000000) == 192000 && set(fd, SNDCTL_DSP_SPEED, 48000) == 48000 && set(fd, SNDCTL_DSP_CHANNELS, 0) == 2, "a form can be asked for, and the nearest one is given");
    check(set(fd, SNDCTL_DSP_GETFMTS, 0) == (AFMT_U8 | AFMT_S16_LE) && ioctl(fd, 0x5099, 0) < 0 && errno == EINVAL && ioctl(fd, SNDCTL_DSP_SPEED, (void *)8) < 0 && errno == EFAULT, "unknown wishes and bad addresses are refused");
    check(lseek(fd, 0, SEEK_CUR) < 0 && errno == ESPIPE && !isatty(fd), "it is a stream and no terminal");
    fill(noise, FRAMES * 2, 11);
    double from = now();
    check(put(fd, noise, sizeof noise, 4093), "odd pieces are taken");
    int late = set(fd, SNDCTL_DSP_GETODELAY, 0);
    check(now() - from > 0.6 && late > 0 && late <= 49152, "writing waits for the music");
    check(ioctl(fd, SNDCTL_DSP_SYNC, 0) == 0 && now() - from > 0.98 && set(fd, SNDCTL_DSP_GETODELAY, 0) == 0, "all of it can be waited for");
    count_info c;
    check(ioctl(fd, SNDCTL_DSP_GETOPTR, &c) == 0 && c.bytes == sizeof noise && c.blocks > 0, "the bytes played are counted");
    check(close(fd) == 0, "it closes");

    fd = prepared(O_WRONLY | O_NONBLOCK);
    check(set(fd, SNDCTL_DSP_SETFRAGMENT, 4 << 16 | 11) == (4 << 16 | 11) && set(fd, SNDCTL_DSP_GETBLKSIZE, 0) == 2048, "a short queue can be asked for");
    audio_buf_info room;
    check(ioctl(fd, SNDCTL_DSP_GETOSPACE, &room) == 0 && room.fragments == 4 && room.fragstotal == 4 && room.fragsize == 2048 && room.bytes == 8192, "its room is told");
    memset(noise, 0, sizeof noise);
    int went = write(fd, noise, 20000);
    check(went >= 8192 && went < 20000, "a full queue takes no more");
    struct pollfd p = { fd, POLLOUT, 0 };
    int full = 1, refused = 0;
    for (int i = 0; i < 1000 && (full || !refused); i++) {
        while (write(fd, noise, 20000) > 0) {}
        refused |= errno == EAGAIN;
        full &= poll(&p, 1, 0);
    }
    from = now();
    check(full == 0 && refused && poll(&p, 1, 5000) == 1 && p.revents == POLLOUT && write(fd, noise, 4) == 4, "poll tells when there is room again");
    ioctl(fd, SNDCTL_DSP_RESET, 0);
    check(set(fd, SNDCTL_DSP_GETODELAY, 0) == 0, "a reset empties it");
    close(fd);

    fd = prepared(O_WRONLY);
    fill(noise, 9600 * 2, 22);
    fflush(stdout);
    pid_t child = fork();
    if (child == 0) {
        _exit(!put(fd, noise, 9600 * 4, 1 << 20));
    }
    int status = -1;
    waitpid(child, &status, 0);
    check(status == 0, "a child plays on the device it was given, to the end");
    fill(noise, 9600 * 2, 33);
    check(put(fd, noise, 9600 * 4, 1 << 20), "and the parent after it");
    printf("dsp done failures=%d\n", failures);
    return 0;
}
