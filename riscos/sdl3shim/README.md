<!-- RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). -->
# SDL3 shim: SDL 3's API on riscos-mesa's SDL 2

openQ4 is written for SDL 3. On RISC OS, GL reaches RISC3D through riscos-mesa's SDL 2
(desktop window, EGL/OSMesa, plus riscos-doom3's patches in `riscos/sdl2`), and OpenAL plays
through SDL 2 as well. So rather than port SDL 3, this shim implements the ~240 SDL 3 calls
openQ4 makes on top of that SDL 2.

```sh
riscos/sdk.sh riscos/sdl2/build.sh          # SDL 2 -> build/riscos-sdl2/stage
riscos/sdk.sh riscos/sdl3shim/build.sh      # renames SDL 2, builds libSDL3.a -> build/riscos-sdl3shim/stage
riscos/sdk.sh riscos/sdl3shim/test/build.sh # optional: smoke test build/riscos-sdl3shim/hello
```

Meson finds it through `riscos/pkgconfig/sdl3.pc` and `openal.pc` (set in `riscos/cross-riscos.ini`).

- `rename-sdl2.sh`: SDL 2's 1186 global `SDL_*` symbols become `SDL2_*` (objcopy
  --redefine-syms) in `libSDL2r.a` and in OpenAL (`libopenalr.a`); also writes `sdl2_rename.h`.
- `shim.c`: the SDL 3 functions, compiled with SDL 3.4.18's headers (`include/SDL3`, plus
  openQ4's two private extension headers).
- `bridge.c`: the SDL 2 calls, compiled with SDL 2's headers and `sdl2_rename.h`. Only plain C
  types cross between them (`s2bridge.h`).

Real: init/hints/errors, windows (also from properties), fullscreen modes, displays and modes
(display ID = SDL 2 index + 1), GL attributes/contexts/swap, events (keys, text, mouse, wheel,
window, quit, drops; pushed events and event watches), relative mouse, cursor, clipboard,
ticks, atomics, properties, filesystem paths, system RAM (OS_ReadMemMapInfo), locales (en),
the SDL renderer subset posix_syscon's console and splash use.

Stubs ("none" or failure): joysticks, gamepads, sensors, virtual joysticks, processes and their
IO streams, SDL audio streams (voice chat, video capture monitor), Vulkan, Android, openQ4's
Windows-only extensions (`OQ4_Windows*`), `SDL_RenderDebugText`. One logical CPU.
