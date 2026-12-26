#!/bin/sh
set -eu

DISK_KIND="${1:-nvme}"
CORES="${2:-1}"
ISO="${ISO:-build/aphelion-test.iso}"
LIMIT="${BOOT_TIMEOUT:-120}"
LOG_DIR="${LOG_DIR:-build/ci-logs}"
ACCEL="${ACCEL:-tcg}"
case "$ACCEL" in
    tcg) CPU="-cpu max" ;;
    kvm) CPU="-enable-kvm -cpu host,+invtsc" ;;
    *) echo "unknown ACCEL: $ACCEL (tcg or kvm)" >&2; exit 2 ;;
esac
HPET="${HPET:-on}"
case "$HPET" in
    on|off) ;;
    *) echo "unknown HPET: $HPET (on or off)" >&2; exit 2 ;;
esac
PASS="fresh"
NAME="$DISK_KIND-$CORES"
if [ "$ACCEL" != tcg ]; then NAME="$NAME-$ACCEL"; fi
if [ "$HPET" = off ]; then NAME="$NAME-nohpet"; fi
LOG=""
DIED_EARLY=0

mkdir -p "$LOG_DIR"
IMG="$(mktemp)"
FIMG="$(mktemp)"
trap 'rm -f "$IMG" "$FIMG"' EXIT

qemu-img create -f raw "$IMG" 64M >/dev/null

disk_args() {
    case "$DISK_KIND" in
        nvme)   echo "-drive file=$1,if=none,id=d0,format=raw -device nvme,drive=d0,serial=aphelion0" ;;
        ahci)   echo "-drive file=$1,if=none,id=d0,format=raw -device ide-hd,drive=d0,bus=ide.0" ;;
        virtio) echo "-drive file=$1,if=none,id=d0,format=raw -device virtio-blk-pci,drive=d0" ;;
        *) echo "unknown disk kind: $DISK_KIND" >&2; exit 2 ;;
    esac
}
DISK="$(disk_args "$IMG")"
SOUND="-audiodev none,id=a0 -device ich9-intel-hda -device hda-duplex,audiodev=a0"
case "$DISK_KIND" in
    ahci)   CARD=e1000e ;;
    virtio) CARD=e1000 ;;
    *)      CARD=virtio-net-pci ;;
esac
NET="-netdev user,id=n0 -device ${NIC:-$CARD},netdev=n0"
USB="-device qemu-xhci,id=usb -device usb-hub,bus=usb.0,port=1 -device usb-kbd,bus=usb.0,port=1.2"
if [ "$DISK_KIND" = ahci ]; then SOUND=""; fi
SCREEN="-vga std"
if [ "$DISK_KIND" = nvme ]; then SCREEN="-vga none -device VGA,edid=on,xres=1280,yres=800"; fi
if [ "$DISK_KIND" = virtio ]; then SCREEN="-vga none -device virtio-vga"; fi

fail() {
    echo "FAIL ($DISK_KIND, $CORES core(s), $ACCEL, $PASS boot): $1"
    if [ "$DIED_EARLY" = 1 ]; then
        echo "QEMU exited on its own before the self-tests finished (guest reset, triple fault or power-off)"
        if [ -s "$LOG.err" ]; then
            echo "QEMU printed this on stderr:"
            head -n 20 "$LOG.err"
        fi
        if [ ! -s "$LOG" ]; then
            echo "the serial log is empty, so the kernel never wrote anything"
        fi
    fi
    if [ -s "$LOG.qemu" ] && grep -q 'Triple fault' "$LOG.qemu"; then
        echo "QEMU reports a guest triple fault; CPU state at the reset:"
        grep -m1 -B 80 'Triple fault' "$LOG.qemu" | head -60
    fi
    if [ -s "$LOG.clean" ] && grep -q 'MISMATCH' "$LOG.clean"; then
        echo "Self-test mismatch details:"
        grep -n -C 1 'MISMATCH' "$LOG.clean" || true
    fi
    grep -v '^\[demo\]' "$LOG.clean" | tail -40
    exit 1
}

finished() {
    if grep -q -e 'UNHANDLED INTERRUPT' -e 'FATAL' "$LOG"; then return 0; fi
    if [ "$PASS" = foreign ]; then
        grep -q 'Aphelion is up' "$LOG"
        return $?
    fi
    grep -q -e '\[selftest\] smp-fs:' "$LOG" || return 1
    grep -q -e '\[selftest\] smp-blockdev:' "$LOG" || return 1
    grep -q -e '\[selftest\] smp-mm:' "$LOG" || return 1
    grep -q -e '\[selftest\] clock ticks:' "$LOG" || return 1
    grep -q -e '\[selftest\] sched:' "$LOG" || return 1
    grep -q -e '\[selftest\] sound:' "$LOG" || return 1
    grep -q -e '\[selftest\] userland:' "$LOG" || return 1
    if [ "$CORES" -gt 1 ]; then
        grep -q -e 'stealing confirmed' -e 'no migration observed' "$LOG"
    else
        grep -q 'Aphelion is up' "$LOG"
    fi
}

boot() {
    PASS="$1"
    LOG="$LOG_DIR/$NAME-$PASS.log"
    : > "$LOG"
    started="$(date +%s)"
    qemu-system-x86_64 -M "q35,hpet=$HPET" $CPU -m 256M -smp "$CORES" \
        -cdrom "$ISO" $DISK $SOUND $USB $NET $SCREEN -serial "file:$LOG" -display none -no-reboot \
        -d int,cpu_reset,guest_errors -D "$LOG.qemu" >/dev/null 2>"$LOG.err" &
    qpid=$!
    waited=0
    while kill -0 "$qpid" 2>/dev/null && [ "$waited" -lt "$LIMIT" ]; do
        if finished; then break; fi
        sleep 1
        waited=$((waited + 1))
    done
    DIED_EARLY=0
    if ! kill -0 "$qpid" 2>/dev/null && ! finished; then DIED_EARLY=1; fi
    kill "$qpid" 2>/dev/null || true
    wait "$qpid" 2>/dev/null || true
    tr -d '\r' < "$LOG" > "$LOG.clean"
    ELAPSED=$(( $(date +%s) - started ))
    if [ "$PASS" = fresh ]; then : > "$LOG_DIR/$NAME.time"; fi
    echo "$PASS ${ELAPSED}s" >> "$LOG_DIR/$NAME.time"
    echo "boot time ($DISK_KIND, $CORES core(s), $PASS): ${ELAPSED}s"
}

check_common() {
    grep -q 'Aphelion is up' "$LOG.clean" || fail "kernel did not finish booting"
    grep -q 'UNHANDLED INTERRUPT' "$LOG.clean" && fail "unhandled interrupt"
    grep -q 'FATAL' "$LOG.clean" && fail "fatal error"
    grep -q 'MISMATCH' "$LOG.clean" && fail "self-test mismatch"
    grep -q 'failed its checksum' "$LOG.clean" && fail "a bitmap or metadata sector failed its checksum on a clean boot"
    grep -q '\[stellar\] free-space bitmap:' "$LOG.clean" || fail "the free-space bitmap was not reported"
    grep -q '\[selftest\] hello.txt: ok' "$LOG.clean" || fail "hello.txt self-test did not pass"
    grep -q '\[selftest\] multi-request queueing: ok' "$LOG.clean" || fail "multi-request queueing self-test did not pass"
    grep -q '\[selftest\] flush: ok' "$LOG.clean" || fail "block-device flush self-test did not pass"
    grep -q '\[selftest\] bulk I/O: ok' "$LOG.clean" || fail "bulk I/O self-test did not pass"
    grep -q '\[selftest\] stellar api: ok' "$LOG.clean" || fail "filesystem API self-test did not pass"
    grep -q '\[selftest\] clock mtime: ok' "$LOG.clean" || fail "RTC-backed file mtime self-test did not pass"
    grep -q '\[selftest\] rename: ok' "$LOG.clean" || fail "rename self-test did not pass"
    grep -q '\[selftest\] extents: ok' "$LOG.clean" || fail "extent-table self-test did not pass"
    grep -q '\[selftest\] clock ticks: ok' "$LOG.clean" || fail "BSP tick counter self-test did not pass"
    grep -q 'stress: 14 stars created (create_ok=1), 0 mismatch(es)' "$LOG.clean" || fail "filesystem stress test failed"
    grep -q '\[smp-fs\] FAIL' "$LOG.clean" && fail "concurrent filesystem stress reported a failure"
    grep -q '\[selftest\] smp-fs: ok' "$LOG.clean" || fail "concurrent filesystem stress did not pass"
    grep -q '\[smp-blockdev\] FAIL' "$LOG.clean" && fail "concurrent block-device stress reported a failure"
    grep -q '\[selftest\] smp-blockdev: ok' "$LOG.clean" || fail "concurrent block-device stress did not pass"
    grep -q '\[selftest\] pmm: ok' "$LOG.clean" || fail "physical allocator self-test did not pass"
    grep -q '\[selftest\] console: ok' "$LOG.clean" || fail "Cornea console self-test did not pass"
    grep -q '\[selftest\] input: ok' "$LOG.clean" || fail "keyboard decoder and input queue self-test did not pass"
    grep -q '\[keyboard\] i8042: ready' "$LOG.clean" || fail "the PS/2 controller did not come up"
    grep -q '\[input\] keyboard interrupt-driven, serial interrupt-driven' "$LOG.clean" || fail "keyboard and serial input were not interrupt-driven"
    grep -q '\[selftest\] serial: ok' "$LOG.clean" && grep -q '^\[serial\] this line waited for its turn$' "$LOG.clean" || fail "a kernel line printed while other text went out was lost or cut"
    grep -q 'this line is only in the log' "$LOG.clean" && fail "a line meant for the log alone was printed"
    if [ -n "$SOUND" ]; then
        grep -q '\[selftest\] sound: ok' "$LOG.clean" || fail "sound self-test (pace, clearing, stopping) did not pass"
    else
        grep -q '\[selftest\] sound: skipped (no sound device found)' "$LOG.clean" || fail "a computer without a sound device was not reported as such"
    fi
    grep -q '\[usb\] ready: 1 keyboard(s)' "$LOG.clean" || fail "the USB keyboard behind a hub was not found"
    if [ "$DISK_KIND" = virtio ]; then grep -q '\[glass\] virtio graphics card, MSI-X' "$LOG.clean" || fail "the graphics card was not found"; fi
    grep -q '\[selftest\] glass: ok' "$LOG.clean" || fail "the self-test of the screen handle did not pass"
    grep -Eq '\[selftest\] network card: ok *$' "$LOG.clean" || fail "the network card's self-test did not pass"
    grep -q '\[selftest\] locks: ok' "$LOG.clean" || fail "a spinlock was taken with interrupts on"
    grep -q '\[selftest\] kheap: ok' "$LOG.clean" || fail "kernel heap self-test did not pass"
    grep -q '\[selftest\] timer: ok' "$LOG.clean" || fail "timer calibration self-test did not pass"
    grep -q '\[bootcfg\] mode=test storage=auto timer=auto$' "$LOG.clean" || fail "boot configuration was not parsed as expected"
    grep -q '\[smp-mm\] FAIL' "$LOG.clean" && fail "concurrent allocator stress reported a failure"
    grep -q '\[selftest\] smp-mm: ok' "$LOG.clean" || fail "concurrent allocator stress did not pass"
    grep -q '\[selftest\] nebula: ok' "$LOG.clean" || fail "Nebula namespace self-test did not pass"
    grep -q '\[selftest\] lens: ok' "$LOG.clean" || fail "Lens layer self-test (rights, escapes, stale lenses, pipes, timed await) did not pass"
    grep -q '\[selftest\] vmm: ok' "$LOG.clean" || fail "virtual memory self-test did not pass"
    grep -q '\[selftest\] stack guards: ok' "$LOG.clean" || fail "kernel stack guard self-test did not pass"
    grep -q '\[selftest\] userland: ok' "$LOG.clean" || fail "ring-3 self-test (syscall entry, faults, user copy, teardown) did not pass"
    if grep -q '\[fpu\] [0-9]* core' "$LOG.clean"; then
        grep -q '\[selftest\] fpu: ok' "$LOG.clean" || fail "FPU/SSE/AVX self-test did not pass"
        grep -q "\[fpu\] $CORES core(s) verified" "$LOG.clean" || fail "not every core enabled the FPU"
    fi
    grep -q '\[selftest\] percore: ok' "$LOG.clean" || fail "per-core NX/WP/PAT self-test did not pass"
    grep -q "\[percore\] $CORES core(s) verified" "$LOG.clean" || fail "not every core reported its NX/WP/PAT setup"
    grep -q '\[selftest\] per-core gdt: ok' "$LOG.clean" || fail "per-core GDT/TSS self-test did not pass"
    grep -q '\[selftest\] sched: ok' "$LOG.clean" || fail "scheduler self-test (sleep, wait queues, boost) did not pass"
    grep -q '\[selftest\] tss rsp0: ok' "$LOG.clean" || fail "per-core TSS kernel stack did not follow the running Satellite"
    grep -q '\[selftest\] timed wait: ok' "$LOG.clean" || fail "timed wait self-test did not pass"
    grep -q '\[selftest\] semaphore: ok' "$LOG.clean" || fail "semaphore self-test did not pass"
    grep -q '\[selftest\] sleeplock: ok' "$LOG.clean" || fail "sleep lock self-test did not pass"
    grep -q '\[selftest\] join: ok' "$LOG.clean" || fail "join and exit status self-test did not pass"
    grep -q '\[selftest\] sched introspection: ok' "$LOG.clean" || fail "scheduler introspection self-test did not pass"
    if [ "$CORES" -gt 1 ]; then
        grep -q '\[selftest\] wake latency: ok' "$LOG.clean" || fail "cross-core wake latency exceeded the limit (reschedule IPI path)"
    fi
    grep -q '\[selftest\] address space switch: ok' "$LOG.clean" || fail "address space was not switched with the Satellite"
    grep -q '\[selftest\] ist guards: ok' "$LOG.clean" || fail "IST stack guard pages were not set up"
    if grep -q '\[fpu\] [0-9]* core' "$LOG.clean"; then
        grep -q '\[selftest\] fpu state isolation: ok' "$LOG.clean" || fail "per-Satellite FPU state was not isolated"
    fi
    grep -q '\[selftest\] ist guards: ok' "$LOG.clean" || fail "IST stack guard self-test did not pass"
    grep -q '\[selftest\] sched: ok' "$LOG.clean" || fail "scheduler self-test did not pass"
    grep -q '\[selftest\] tss rsp0: ok' "$LOG.clean" || fail "per-core TSS rsp0 self-test did not pass"
    grep -q '\[selftest\] address space switch: ok' "$LOG.clean" || fail "address space switch self-test did not pass"
    if grep -q '\[fpu\] [0-9]* core' "$LOG.clean"; then
        grep -q '\[selftest\] fpu state isolation: ok' "$LOG.clean" || fail "per-Satellite FPU state isolation self-test did not pass"
    fi
    grep -q '\[selftest\] tlb shootdown: ok' "$LOG.clean" || fail "TLB shootdown self-test did not pass"
    grep -q "\[tlb\] $CORES core(s) take TLB shootdowns" "$LOG.clean" || fail "not every core joined the TLB shootdown set"
    grep -q "\[gdt\] $CORES core(s) verified" "$LOG.clean" || fail "not every core reported a private GDT and TSS"
    grep -q '\[universe\] reclaimed' "$LOG.clean" || fail "bootloader memory was never reclaimed"
    grep -q 'free lists consistent' "$LOG.clean" || fail "physical allocator free lists were inconsistent after reclaim"
    if [ "$CORES" -gt 1 ]; then
        grep -q 'stealing confirmed' "$LOG.clean" || fail "no cross-core work-stealing observed"
    fi
}

boot fresh
check_common
grep -q '\[stellar\] formatted:' "$LOG.clean" || fail "blank disk was not formatted"
grep -Eq 'snapshot\(\) cost [0-6] write\(s\) \+ 0 read\(s\)' "$LOG.clean" || fail "snapshot is not O(1)"
grep -q '\[selftest\] COW and tree snapshots: ok' "$LOG.clean" || fail "snapshot self-test did not pass"

boot persisted
check_common
grep -q '\[stellar\] mounted:' "$LOG.clean" || fail "existing filesystem was not mounted"
grep -q '\[stellar\] formatted:' "$LOG.clean" && fail "existing filesystem was reformatted"
grep -q 'snapshot self-tests skipped' "$LOG.clean" || fail "mounted-disk path was not taken"

head -c 67108864 /dev/urandom > "$FIMG"
BEFORE="$(cksum < "$FIMG")"
DISK="$(disk_args "$FIMG")"
boot foreign
grep -q 'Aphelion is up' "$LOG.clean" || fail "kernel did not finish booting on a foreign disk"
grep -q 'UNHANDLED INTERRUPT' "$LOG.clean" && fail "unhandled interrupt on a foreign disk"
grep -q 'FATAL' "$LOG.clean" && fail "fatal error on a foreign disk"
grep -q '<-- wrong' "$LOG.clean" && fail "a self-test case reported a wrong result on a foreign disk"
grep -q 'refusing to format' "$LOG.clean" || fail "kernel did not refuse to format a foreign disk"
grep -q '\[stellar\] formatted:' "$LOG.clean" && fail "kernel formatted a foreign disk"
grep -q 'block-device stress skipped' "$LOG.clean" || fail "disk-tail stress ran without a mounted volume"
[ "$(cksum < "$FIMG")" = "$BEFORE" ] || fail "the foreign disk was modified"

echo "ok: $DISK_KIND, $CORES core(s), $ACCEL, fresh, persisted and foreign-disk boot"
