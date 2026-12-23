# Draft issue for adyoull/riscos-unixlib (for David to review; not sent)

**Title:** pthread_join can hang forever when the thread it joins ends at the same moment (MWC: about 1 run in 2 of a stress test)

**UnixLib 5.0.3.16 (crossdev 1.18), MWC 1.18, Raspberry Pi 4.**

## What happens
A core-0 thread calls `pthread_join` on another core-0 thread just as that thread is ending.
The joiner blocks and is never woken. Nothing crashes and nothing is corrupted (`UnixLib$CtxCheck 1`
found nothing); the program just stops. In openQ4 (Quake 4) with Mesa's GL thread on an MWC
worker it showed up about once in six level loads, where the game joins a short-lived
image-prefetch thread.

## Repro
`threadend.c` (attached, ~200 lines; `arm-riscos-gnueabihf-gcc -O2 -static threadend.c -lpthread`):
- two threads on worker cores (`pthread_attr_setmwc_np`): a "feeder" that main hands batches to
  through a mutex and condition variable (like Mesa's GL thread), and a "sleeper" doing 4 ms
  `pthread_cond_timedwait`s and an `OS_ReadVarVal` (forwarded to core 0) each time;
- main, on core 0, repeatedly creates 4 short-lived core-0 threads (each posts 3 batches and
  ends) and joins them;
- a watchdog on a worker core reports where everyone is when nothing moves for 5 s.

`*RMLoad MWC`, then `threadend 60 4`:

| | runs | hung |
|---|---|---|
| no MWC | 1 (30 s) | 0 |
| MWC, 1 short-lived thread at a time | 7 | 0 |
| MWC, 4 at a time | 22 | 9 (after 3 to 47 s) |
| MWC, 4 at a time, with the fix below | 16 | 0 |

Every hang looks the same:
```
STALL 5s: posted 130017 done 130017; feeder waits for work, main running/blocked, churn 0:ended 1:ended 2:ended 3:ended
NUDGE: broadcast qwork and qdone
STALL 15s: ... (unchanged)
```
All four short-lived threads have reached the end of their start routine (so they're in
`pthread_exit`), the feeder is correctly idle, broadcasting every condition variable changes
nothing, and main isn't in any condition wait, so it is in `pthread_join`. `*MWCInfo`: workers
idle, 0 faulted.

## Cause (pthread/exit.c)
`pthread_exit` checks `thread->joined` with the hold taken, then lets go of it
(`__pthread_enable_ints (); __pthread_exit (); __pthread_disable_ints ();`) while the thread's
state is still `STATE_CLEANUP`, and sets `STATE_IDLE` only later. A `pthread_join` that runs in
that window sees a live thread (join.c, `default:`), sets `tojoin->joined` and blocks, and
nothing looks at `joined` again. Without MWC the window is a few instructions and only a
ticker switch could land in it; with MWC, taking the hold again can wait for another core, so
core 0 switches to the joiner there.

## Fix (exit-fix.diff, 17 lines)
Check `joined` again in the held section that sets `STATE_IDLE`: a join that comes after it
sees `STATE_IDLE` and returns at once; one that came before is woken here (as the first check
does: ret copied, joined cleared, made detached so the switcher frees the node).

Tested by linking a patched copy of pthread/exit.c into the test program (5.0.3.16 source, the
crossdev 1.18 library otherwise unchanged).

## Possibly related
openQ4's harness kills a game that stops printing; twice the killed game then reported
signal 11 with the PC in `__pthread_yield_return`, popping from an unmapped stack top. That may
just be the teardown of a hung program; we haven't seen a crash in the repro.
