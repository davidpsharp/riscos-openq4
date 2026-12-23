# PR for adyoull/riscos-unixlib: sent 2026-12-23 as https://github.com/adyoull/riscos-unixlib/pull/7

Branch: `fix-pthread-join-race` (local clone ~/code/ext/riscos-unixlib-pr, one commit on v5.0.3.16)

**Title:** pthread_exit: wake a joiner that came while the thread was ending (pthread_join could hang with MWC)

---

Hi Andy. Thanks for MWC: openQ4 (Quake 4) on a Pi 4 went from about 23 to 32 fps in a fight with Mesa's GL thread and the sound mixer on worker cores. While doing that I hit a hang in `pthread_join`. I've isolated it in a test program, and this PR has a small fix and the test.

## What happens
A core-0 thread calls `pthread_join` on another core-0 thread just as that thread is ending. The joiner blocks and is never woken. Nothing crashes, and `UnixLib$CtxCheck 1` finds nothing wrong; the program just stops. In openQ4 it happened about once in six level loads, where the game joins a short-lived image-loading thread.

## Cause (`pthread/exit.c`)
`pthread_exit` checks `thread->joined` with the hold taken, and then lets it go (`__pthread_enable_ints (); __pthread_exit (); __pthread_disable_ints ();`) while the thread's state is still `STATE_CLEANUP`. It sets `STATE_IDLE` only later. A `pthread_join` that runs in that gap sees a live thread (`join.c`, `default:`), sets `tojoin->joined` and blocks, and nothing looks at `joined` again.

Without MWC the gap is a few instructions, and only a ticker switch could land in it. With MWC, taking the hold again can wait for another core, so core 0 switches to the joiner there.

## Fix
Check `joined` again in the held section that sets `STATE_IDLE`, and wake the joiner the same way as the first check does (copy `ret`, clear `joined`, make the thread detached so the switcher frees it). A join that comes after this sees `STATE_IDLE` and returns at once. It's inside the same `__ARM_EABI__` condition as the first check.

## Test: `tests/riscos/jointest.c` (Obey file `JoinEnd`)
- a feeder thread on a worker core that the other threads hand batches to through a mutex and condition variable (like Mesa's GL thread);
- a sleeper on a worker core doing 4 ms `pthread_cond_timedwait`s and an `OS_ReadVarVal` each time (like a sound thread);
- main, on core 0, repeatedly makes 4 short-lived core-0 threads (each posts 3 batches and ends) and joins them;
- a watchdog on a worker core prints FAIL, and where each thread is, after 10 s with no progress.

When it hangs, every short-lived thread has reached the end of its start routine, the feeder is idle waiting for work, and main is in `pthread_join`. Broadcasting every condition variable doesn't free it (an earlier version tried), so it isn't a lost condition-variable wake-up.

Pi 4, MWC 1.18, 60 s runs, 4 threads at a time:

| | runs | hung |
|---|---|---|
| 5.0.3.16, no MWC | 1 | 0 |
| 5.0.3.16, MWC, 1 thread at a time | 7 | 0 |
| 5.0.3.16, MWC, 4 at a time | 22 | 9 (after 3 to 47 s) |
| with this fix, MWC, 4 at a time | 16 | 0 |
| `jointest` as in this PR, 5.0.3.16 | 6 | 3 |
| `jointest` as in this PR, with the fix | 6 | 0 |

A failing run looks like this:
```
jointest: 60 s, 4 short-lived thread(s) at once; feeder, sleeper and watchdog on worker cores
No progress for 10 s: posted 144134, done 144134; feeder waits on a condition; main running or blocked (so in pthread_join if it isn't waiting); thread 0 ended; thread 1 ended; thread 2 ended; thread 3 ended;
FAIL: pthread_join hung
```

I tested the fix by linking the patched `exit.c` into the test program, with the crossdev 1.18 library otherwise unchanged. I haven't run your regression sets, and I've left the P number, MODIFICATIONS and CHANGELOG to you.

## Possibly related
openQ4's test harness kills a game that stops printing. Twice the killed game then reported signal 11 with the PC in `__pthread_yield_return`, popping from a stack top that was no longer mapped. That may just be how a hung program comes apart when it's killed; I haven't seen a crash in the test program.

There's a pointer to this in an issue on riscos-mwc, since it shows up with MWC.

David
