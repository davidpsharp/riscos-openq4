# UnixLib pthread_exit with the join fix

`pthread_exit.c` is UnixLib 5.0.3.16's `libunixlib/pthread/exit.c` (adyoull/riscos-unixlib,
tag v5.0.3.16) with the fix from adyoull/riscos-unixlib#7: a `pthread_join` that came while the
thread was ending was never woken, and hung for ever. With threads on MWC's worker cores it hit
about one level load in six (riscos/tests/mwc-threadend).

`incl-local/` holds the UnixLib internal headers it needs, copied from the same tag. They describe
5.0.3.16's private structures, so this must only be linked with 5.0.3.16: openq4/meson.build builds
it only with a UnixLib that has MWC (crossdev 1.18). Remove it once a UnixLib release has the fix.
The files keep UnixLib's own copyright and licence.
