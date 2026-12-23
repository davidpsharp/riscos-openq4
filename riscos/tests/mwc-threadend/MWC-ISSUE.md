# Issue for adyoull/riscos-mwc: sent 2026-12-23 as https://github.com/adyoull/riscos-mwc/issues/1

**Title:** pthread_join can hang when threads run on worker cores (UnixLib fix in riscos-unixlib PR #N)

---

For reference: with MWC 1.18 and UnixLib 5.0.3.16 on a Pi 4, `pthread_join` on a core-0 thread that is ending at the same moment can hang for ever. It happened while other threads ran on worker cores. Nothing crashes and `*MWCInfo` shows no faults; the program just stops.

The cause is in UnixLib (`pthread/exit.c`), not MWC. MWC makes it much more likely, because re-taking UnixLib's hold can wait for another core. The details, a fix and a test program (`jointest`, Obey file `JoinEnd`) are in adyoull/riscos-unixlib#N.

In the test, 9 of 22 one-minute runs hung without the fix and 0 of 16 with it. In openQ4 (Quake 4) it showed up as about one hang in six level loads, when the game joined a short-lived image-loading thread.

Until a UnixLib with the fix is out, a program can avoid it by not joining short-lived threads while threads run on worker cores (openQ4 turned its image prefetch thread off).
