# riscos-openq4: RISC OS project

Shared RISC OS knowledge is in `~/code/riscos-kb` (read, not imported, to keep context small):
read `INDEX.md` first; `app-conventions.md` before designing any app; `testing.md` before running
on RISC OS machines/emulators (tool: Rorth, see `~/code/RORTH/docs/using-rorth.md`); and check
`reuse-catalogue.md` and `projects.md` for prior art before writing something new. The `riscos`
skill does the same. Add anything reusable you learn as a new file in `~/code/riscos-kb/lessons/`.

## This project
Port openQ4 (Quake 4, themuffinator/openQ4, GPL-3) to RISC OS 5 through Andy Youll's RISC3D,
modelled on `~/code/riscos-doom3` (copy its build, SDL2, launcher and RoMac tools). Target RoMac
first, then native Pi 4 (profile there). Afterwards port themuffinator/openPR06 in a new project.
Plan and milestones: `docs/PLAN.md`. Upstream source in `openq4/` (changes marked `__riscos__`,
listed in `openq4/SOURCE-riscos`); full clone with content packs in git-ignored `openq4-upstream/`.
Build image: `docker build --platform linux/amd64 -t openq4-riscos-26 riscos/docker`; run steps with
`riscos/sdk.sh <cmd>`; test on RoMac with `tools/q4run`. Status: plays on RoMac (2026-11-28) and on a Pi 4's GPU at ~12-19 fps (2026-11-29, `tools/q4pi`, `tools/q4pi-speeds`); 0.1.1 (2026-11-30) is a mixed program: Mesa from !MesaLibs 20.3.5-26 via !SharedLibs, image openq4-riscos-26; 0.1.3 (2026-12-12): saves fixed, Pi frames shown 6 -> ~15-22 (SDL2 patch 10, r_skipPostProcess on the Pi; measure with `tools/q4pi-sweep`/`tools/q4pi-presents`, see docs/PLAN.md); 0.1.4 (2026-12-12): busy views on a Pi 15-19 fps (were 8-13; whole turn ~24), V3DM$TileAlloc 512 set by the game (riscos-mesa tile_alloc, reported to Andy Youll; test Mesa changes in riscos/mesa-tests, built with tools/mesa-docker); 2026-12-13: NEON skinning on a Pi only (Simd_RiscOSNeon.cpp, the one -mfpu=neon file), EGL swap interval 0 and ETC2 textures on a Pi: pan 24 -> ~35 fps, level load 126 -> 83 s; release with `riscos/release.sh`, PackMan staging via website-davidsharp-com `packman/publish.py --staging openQ4`. 0.1.9 (2026-12-14): faces no longer split down the mirror line (bump X copied to alpha where GL 2.1 has no swizzle), no terminal console (it ate key presses). 0.1.10 (2026-12-14): SDL overlay from riscos-mesa 040172a (Andy's current, devkit and image openq4-riscos-28, needs !MesaLibs 20.3.5-28; patches 01-08 retired, 09 and 10 kept), but its game still linked the old SDL: the SDL3 shim keeps its own renamed copy, rebuilt by riscos/sdl3shim/build.sh (riscos/sdl2/build.sh now runs it). 0.1.11 (2026-12-14) has the new SDL: RoMac pan 24.8 -> 38.3 fps (EGL had been at interval 1), Pi every frame shown (28.9 -> 37.7 a second). 0.1.12 (2026-12-15): SDL 2 and OpenAL shared from !MesaLibs too (the SDL3 shim's functions renamed SDL3_*, riscos/sdl3shim/README.md); riscos/sdl2 no longer linked (patch 10 retired: never acted). 0.1.13 (2026-12-15): USB pads (riscos/riscospads from riscos-quake3, USBJoystick in the app) through the shim's SDL 3 gamepad calls; in_riscosMenuPointer 2: the desktop pointer while the menus draw slowly, the game's once quick. 0.1.14 (2026-12-15): no levelshot precaching on the menu's idle frames (it held the title at ~12 fps for 8 s on a Pi). Tuning next (docs/PLAN.md).

## Releasing
After each new release zip, publish it to the home PackMan source on pi5-octagon without asking David (his instruction, 2026-12-13): `python3 ~/code/website-davidsharp-com/packman/publish-octagon.py openQ4 build/openQ4-riscos-<ver>.zip` (source http://192.168.1.250:8090/pkg), then tell him the package name and Version. davidsharp.com sources, website commits and deploys still need his go-ahead.
