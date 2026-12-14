# SDL 2.32 for the RISC OS port

openQ4 links SDL 2.32.10 with riscos-mesa's RISC OS drivers, built here from
source so the port can carry fixes riscos-mesa doesn't have yet (the same
arrangement as the DevilutionX port, whose build and first two patches these
are):

```sh
riscos/sdk.sh riscos/sdl2/build.sh   # build/riscos-sdl2/stage
```

`riscos/cmake/SDL2` then uses `build/riscos-sdl2/stage` instead of the devkit's
`libSDL2.a` (configure the game's build directory again after building SDL the
first time).

- `overlay/` is riscos-mesa's RISC OS overlay, unchanged: `overlay/SOURCE` says
  which commit. Update it by copying it again from riscos-mesa
  (`tools/sdl-overlay-export.sh`), never by editing it.
- `patches/` are changes on top, to be offered to riscos-mesa:
  - `09-info-window-website-link.patch` (riscos-quake3's, rewritten for Andy Youll's Info window
    in riscos-mesa 040172a): a last Info row, Website, from the hint `SDL_RISCOS_APP_WEBSITE`
    (the full https URL; shown without the scheme). A click opens it. openQ4 sets the hint in
    `src/sys/sdl3/sdl3_backend.cpp`.
  - `10-interval-0-never-holds-frames.patch` (this port's): with the program's swap interval 0,
    SwapWindow never holds a frame for the event loop to show (through an overlay a held frame
    was replaced by the next swap before it was shown: on a Pi 4 about two in three frames were
    lost). Andy's cac7fcd fixed this for a window that isn't on an overlay; this covers the rest.
- `retired/` holds patches 01-08 and the old 09, which riscos-mesa has taken in its own way
  (sprite mode word, icon bar Info and Help, app dir as program name, RoMac absolute pointer,
  mode change, relative mouse in screen pixels, first reading, centre on a pixel). Kept for
  reference only; build.sh doesn't apply them.

To change a patch: build once, edit the file in
`build/riscos-sdl2/SDL-release-2.32.10`, and make the patch again with `diff -u`
against the file as the overlay and the earlier patches leave it (paths
`a/src/...` and `b/src/...`).

Copied from ~/code/riscos-quake3/riscos/sdl2 (its working tree on branch risc3d, 22 Nov 2026,
including 04-romac-absolute-pointer.patch) for dhewm3, then from riscos-doom3 (26 Nov 2026) for openQ4. Keep them in step. openQ4 uses it through the SDL3 shim (riscos/sdl3shim).
14 Dec 2026: overlay moved to riscos-mesa 040172a (devkit 20.3.5-28; was 2df5c85, 22 Nov, from
before cac7fcd, which forced EGL's interval 1 in a desktop window and held back frames),
following riscos-quake3 0.2.4. Pi 4 pan unchanged: 36.3 fps, 28.9 shown a second.
