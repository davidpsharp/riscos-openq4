<!-- RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). -->
# SDL3 shim: SDL 3's API on riscos-mesa's SDL 2

openQ4 is written for SDL 3. On RISC OS, GL reaches RISC3D through riscos-mesa's SDL 2
(desktop window, EGL/OSMesa), shared from `!MesaLibs` since 0.1.12, and OpenAL (also shared)
plays through SDL 2 as well. So rather than port SDL 3, this shim implements the ~240 SDL 3 calls
openQ4 makes on top of that SDL 2.

```sh
riscos/sdk.sh riscos/sdl3shim/build.sh      # builds libSDL3.a and sdl3_rename.h -> build/riscos-sdl3shim/stage
riscos/sdk.sh riscos/sdl3shim/test/build.sh # optional: smoke test build/riscos-sdl3shim/hello
```

Meson finds it through `riscos/pkgconfig/sdl3.pc` and `openal.pc` (set in `riscos/cross-riscos.ini`).

- SDL 2 and SDL 3 share function names, so the shim's SDL 3 functions (about 255) are renamed
  `SDL3_*`: `build.sh` lists what `shim.c` defines and writes `sdl3_rename.h`, which `sdl3.pc`
  force-includes into everything that uses SDL 3. The `SDL_*` names left are SDL 2's, called by
  `bridge.c` and OpenAL in the shared libraries. `riscos/package.sh` fails if the game imports
  any SDL 2 function that `bridge.c` doesn't call (an SDL 3 call that missed the renaming).
- `shim.c`: the SDL 3 functions, compiled with SDL 3.4.18's headers (`include/SDL3`, plus
  openQ4's two private extension headers).
- `bridge.c`: the SDL 2 calls, compiled with riscos-mesa's SDL 2 headers from the devkit. Only
  plain C types cross between them (`s2bridge.h`).
- `rename-sdl2.sh`: the old static scheme (SDL 2 renamed `SDL2_*`), no longer used.
- After changing `sdl3.pc` or `openal.pc`, `meson configure --clearcache build/meson` before
  configuring again: Meson caches pkg-config results.

Real: init/hints/errors, windows (also from properties), fullscreen modes, displays and modes
(display ID = SDL 2 index + 1), GL attributes/contexts/swap, events (keys, text, mouse, wheel,
window, quit, drops; pushed events and event watches), relative mouse, cursor, clipboard,
ticks, atomics, properties, filesystem paths, system RAM (OS_ReadMemMapInfo), locales (en),
the SDL renderer subset posix_syscon's console and splash use.

Stubs ("none" or failure): joysticks, gamepads, sensors, virtual joysticks, processes and their
IO streams, SDL audio streams (voice chat, video capture monitor), Vulkan, Android, openQ4's
Windows-only extensions (`OQ4_Windows*`), `SDL_RenderDebugText`. One logical CPU.
