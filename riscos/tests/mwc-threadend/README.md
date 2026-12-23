# mwc-threadend: a UnixLib pthread_join hang with MWC (test, not shipped)

RISC OS port, copyright David Sharp 2026.

- `threadend.c`: the repro (see its header). Build in the crossdev 1.18 image:
  `Q4_IMAGE=openq4-riscos-mwc riscos/sdk.sh sh -c 'cd riscos/tests/mwc-threadend && arm-riscos-gnueabihf-gcc -O2 -static -std=gnu11 threadend.c -o threadend.elf -lpthread'`
- `loop.sh`: runs it N times on a Pi through Rorth (under a lease), MWC and UnixLib$CtxCheck on,
  saving *MWCInfo for each failure.
- `exit-fix.diff`: the fix to UnixLib 5.0.3.16's pthread/exit.c. To test it without rebuilding
  UnixLib, compile the patched exit.c (with UnixLib's include and incl-local directories,
  `-D_GNU_SOURCE -D__GNU_LIBRARY__`) and link it in front of the library.
- `ISSUE.md`: the draft report for Andy Youll's riscos-unixlib, for David to review.

Results (Pi 4, MWC 1.18, `threadend 60 4`): 9 of 22 runs hung without the fix, 0 of 16 with it.
