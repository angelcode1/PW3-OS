"""Check real input_wait code with a synthetic clock, poll and idle callback."""
from pathlib import Path
import subprocess
import tempfile
import unittest

HERE = Path(__file__).parent.resolve()

HARNESS = r"""
#include <assert.h>
#include <poll.h>
#include <time.h>
#include <errno.h>
static long long now;
static int delays[8], count, interrupts;
static int fake_clock(clockid_t id, struct timespec *ts) {
    assert(id == CLOCK_MONOTONIC);
    ts->tv_sec = now / 1000;
    ts->tv_nsec = (now % 1000) * 1000000;
    return 0;
}
static int fake_poll(struct pollfd *fds, nfds_t n, int timeout) {
    assert(n == 2 && count < 8 && timeout >= 0);
    delays[count++] = timeout;
    if (interrupts) { --interrupts; now += 100; errno = EINTR; return -1; }
    now += timeout;
    return 0;
}
#define poll fake_poll
#define clock_gettime fake_clock
#include "eink.h"
static void wake(void) { evq_push((event){EV_POWER, 0, 0, 0, 0}); }
int main(void) {
    idle_hook = wake;
    assert(input_wait(-1).type == EV_POWER);
    assert(count == 1 && delays[0] == IDLE_SECS * 1000);
    count = 0; interrupts = 1;
    assert(input_wait(500).type == EV_NONE);
    assert(count == 2 && delays[0] == 500 && delays[1] == 400);
    count = 0;
    assert(input_wait(-1).type == EV_POWER);
    assert(count == 1 && delays[0] == IDLE_SECS * 1000 - 500);
    return 0;
}
"""


class IdleWaitTests(unittest.TestCase):
    def test_deadlines_and_interrupted_poll(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp, "idle.c")
            binary = Path(tmp, "idle")
            source.write_text(HARNESS)
            subprocess.run(["cc", "-O2", "-I", HERE/"games/ui", "-I",
                            HERE.parents[1]/"apps/pw3-bible/vendor", source,
                            "-lm", "-o", binary], check=True)
            subprocess.run([binary], check=True, timeout=3)
