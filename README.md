# openQ4 (Quake 4) for RISC OS

Quake 4, played with [openQ4](https://github.com/themuffinator/openQ4) (open-source engine and
game code for the retail game), ported to RISC OS 5. It draws with the GPU through RISC3D, on a Raspberry Pi 4 with V3DRender.
Ported by David Sharp using Claude AI.

Status: 0.1.39, a test release (openQ4 engine 0.15.0, upstream commit 5c4361a). It plays the single-player campaign at
40-60 frames a second on a Pi 4 (smaller, compressed textures, no shadows or post-process effects
there). "Speed up gunfights", on by default, drops weapon lights, spent shells, effect debris and room reverb:
big fights on a Pi 4 run at about 23 frames a second, about 25 zoomed through the machine gun's scope (`*Set openQ4$FastFights 0` for the full effects). The frame rate shows in game by default (`seta com_showFPS 0` in the console hides it). Deathmatch against openQ4's bots runs at about 20 on a Pi 4, and
other machines join it over the network.

Home page: https://davidsharp.com/riscos/quake4
Contact (questions, bug reports): https://davidsharp.com/contact/

## Screenshots
Air Defense Bunker on a Raspberry Pi 4, drawn by its GPU through RISC3D, in the game's 800 x 600
window (the frame rate is in the top right corner).

| | |
|---|---|
| ![A Strogg coming up a stairway](docs/screenshots/pi4-stairs.png) | ![A long corridor in the bunker](docs/screenshots/pi4-corridor.png) |
| ![A bunker door](docs/screenshots/pi4-door.png) | ![A bloodied bunker door](docs/screenshots/pi4-bloodied-door.png) |
| ![A firefight in a blood-spattered corridor](docs/screenshots/pi4-firefight.png) | ![A Strogg hit by machine-gun fire in a doorway](docs/screenshots/pi4-strogg-hit.png) |

## Playing
Install it from PackMan (David's source, `https://davidsharp.com/riscos/pkg`), which also installs
RISC3D, MesaLibs, SharedLibs, SharedUnixLibrary and ARMEABISupport. PackMan 0.9.8 or later is
needed to see MesaLibs; SharedLibs comes from riscos.info's source.

You need Quake 4's data from your own copy (Steam or GOG): put its `q4base` folder inside
`!openQ4`, or set `openQ4$Base` to the folder that holds `q4base`. Without it, `!openQ4` offers to
download id's free Quake 4 demo (`riscos/launcher`, from riscos-quake3's). See `!openQ4.!Help`.
Settings and saved games go in `!openQ4.home`, which updates leave alone.

## Building
Cross-built in Docker with GCCSDK (GCC 10) and clang 18. See `docs/PLAN.md`:

    docker build --platform linux/amd64 -t openq4-riscos-28 riscos/docker
    riscos/sdk.sh riscos/sdl3shim/build.sh
    riscos/sdk.sh riscos/configure.sh
    riscos/sdk.sh sh -c 'ninja -C build/meson'
    riscos/sdk.sh riscos/package.sh
    riscos/release.sh          # build/openQ4-riscos-<VERSION>.zip

It's a "mixed" program: UnixLib, libstdc++ and zlib are linked in, and Mesa (OpenGL, EGL and the
Pi's GPU driver), SDL 2 and OpenAL are loaded at run time from `!MesaLibs` through `!SharedLibs`,
so a newer `!MesaLibs` reaches openQ4 without a rebuild. openQ4 is written for SDL 3: the shim in
`riscos/sdl3shim` puts SDL 3's API on SDL 2 (its functions are renamed `SDL3_*`, so that `SDL_*`
stays SDL 2's). The image builds on riscos-doom3's `doom3-riscos-28`. Test on a Pi 4 with
`tools/q4pi` and `tools/q4pi-speeds`.

## Licence
openQ4 is GPL-3.0 with id Software's additional terms; see `LICENSE` (upstream's, also `openq4/LICENSE`) and
`openq4/LICENSES/`.
