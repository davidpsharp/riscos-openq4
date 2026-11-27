# openQ4 for RISC OS

Quake 4, played with [openQ4](https://github.com/themuffinator/openQ4) (open-source engine and
game code for the retail game), ported to RISC OS 5. It draws with the GPU through RISC3D: on
RoMac, RISC OS on Linux, or a Raspberry Pi 4 with V3DRender. Ported by David Sharp.

Development build: not yet playable.

Home page: https://davidsharp.com/riscos/openq4
Contact (questions, bug reports): https://davidsharp.com/contact/

## Playing
You need Quake 4's data from your own copy (Steam or GOG): put its `q4base` folder inside
`!openQ4`, or set `openQ4$Base` to the folder that holds `q4base`. See `!openQ4.!Help`.

## Building
Cross-built in Docker with GCCSDK (GCC 10) and clang 18. See `docs/PLAN.md`:

    docker build --platform linux/amd64 -t openq4-riscos riscos/docker
    riscos/sdk.sh riscos/sdl2/build.sh
    riscos/sdk.sh riscos/sdl3shim/build.sh
    riscos/sdk.sh riscos/configure.sh
    riscos/sdk.sh sh -c 'ninja -C build/meson'
    riscos/sdk.sh riscos/package.sh

## Licence
openQ4 is GPL-3.0 with id Software's additional terms; see `openq4/LICENSE` and
`openq4/LICENSES/`.
