# Test changes to riscos-mesa (for Andy Youll)

`tile-alloc-round-and-bo-names.diff`, against riscos-mesa 20.3.5-28 (c0d4e4e), `git apply` in a
riscos-mesa checkout. Tested on a Pi 4 (plato, 4 GB; RISC3D 0.39, V3DRender 0.60), 12 Dec 2026:

- **tile_alloc to a power of two** (in riscos-mesa's patch, `v3d_choose_tile_alloc_size`;
  `V3DM$TileRound 0` turns it off). The size follows each frame's draw count, so in a busy view each
  frame asked for a new size, and so a new BO (CREATE_BO 10-28 ms each for 1-4 MB). Quake 4's 40 s
  turn (`tools/q4pi-sweep`): 22.1 -> 24.0 fps; its busy stretch 7.6-12.9 -> 15-18.5 fps, worst frames
  ~220 -> ~80 ms. `V3DM$TileAlloc 512` with the released library gives the same (24.1 fps), and is
  what openQ4 uses for now (riscos/compat/riscos_glstats.c).
- **New BOs by name in `V3DM$Stats`** (`drm_riscos_note_new_bo`, libdrm/drm_riscos.c): one more
  line every 5 s, e.g. `V3DM$Stats: new buffers by name: tile_alloc 1048 KB x1; texture 348 KB x64; ...`.

How it was built (riscos-kb lesson 2026-12-12-v3d-tile-alloc-new-bo-every-frame): in a Docker volume
(`tools/mesa-docker '<commands>'`, riscos-mesa cloned into the volume), `RO_PIC=1 build/build-zlib.sh`, `RO_PIC=1 build/build-v3d.sh`, then
libMesaGPU.so.1 linked as build-shared.sh's `make_so` does.
