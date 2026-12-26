/* RISC OS port, copyright David Sharp 2026
   GL call statistics (openQ4$GLStats set): counts and times the GL calls that can make Mesa wait
   for the GPU or start new GPU jobs (read-backs, screen copies, framebuffer switches, buffer and
   texture uploads, flush/finish, sync waits, draws), per presented frame, printed to stderr at
   exit. Core GL 1.1 functions are linked directly, so they're --wrap'ped (openq4/meson.build);
   extension functions reach the game through SDL_GL_GetProcAddress, where the SDL3 shim asks
   riscos_gl_hook for a counting stand-in. Off, each wrapped call costs one test. */
#define _GNU_SOURCE /* CLOCK_MONOTONIC under -std=c11 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <kernel.h>

extern int riscos_clock_gettime(clockid_t clk, struct timespec *ts);
static int on = -1;
static unsigned frames;
static uint64_t t_start;
static uint64_t now_us(void)
{
  struct timespec ts;
  riscos_clock_gettime(CLOCK_MONOTONIC, &ts);
  return (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
}
enum { S_ReadPixels, S_CopyTexSubImage2D, S_CopyTexImage2D, S_Finish, S_Flush, S_DrawElements,
       S_DrawArrays, S_DrawRangeElements, S_TexImage2D, S_TexSubImage2D, S_Clear, S_BindFramebuffer,
       S_BlitFramebuffer, S_BufferData, S_BufferSubData, S_MapBuffer, S_MapBufferRange,
       S_GetQueryObject, S_ClientWaitSync, S_FenceSync, S_Swap, S_COUNT };
static const char *const sname[S_COUNT] = { "glReadPixels", "glCopyTexSubImage2D", "glCopyTexImage2D",
  "glFinish", "glFlush", "glDrawElements", "glDrawArrays", "glDrawRangeElements", "glTexImage2D",
  "glTexSubImage2D", "glClear", "glBindFramebuffer", "glBlitFramebuffer", "glBufferData",
  "glBufferSubData", "glMapBuffer", "glMapBufferRange", "glGetQueryObject", "glClientWaitSync",
  "glFenceSync", "SwapWindow" };
static unsigned calls[S_COUNT];
static uint64_t usec[S_COUNT];
static unsigned wcalls[S_COUNT], wframes;  /* at the start of the 5 s window */
static uint64_t wusec[S_COUNT];
static int verbose;
static unsigned long filtered;                 /* redundant glActiveTexture calls skipped (below) */
/* Draws by render pass: the back end sets riscos_gl_pass as it enters each pass (draw_common.cpp,
   draw_arb2.cpp) and counts 3D views in riscos_gl_views (tr_render.cpp RB_DrawView). */
int riscos_gl_pass;
unsigned riscos_gl_views;
static unsigned pass_draws[32], wviews;  /* index: view kind << 3 | pass */
static const char *const pass_name[8] = { "other", "depth", "lights", "shader", "fog", "?", "?", "?" };
static const char *const kind_name[4] = { "main", "subview", "noentities", "outside" };
#define COUNT_PASS() do { if (on > 0) pass_draws[riscos_gl_pass & 31]++; } while (0)
void riscos_gl_stats_osbyte_report(unsigned wf);
static void allocs_report(unsigned wf);                        /* openQ4$GLStats 2: log each texture and buffer creation */

static void report(void)
{
  uint64_t total = now_us() - t_start;
  fprintf(stderr, "openQ4: GL stats over %u frames, %.1f s (per frame: calls, ms; total ms)\n",
          frames, total / 1e6);
  for (int i = 0; i < S_COUNT; i++)
    if (calls[i])
      fprintf(stderr, "  %-20s %8.1f %7.2f  %9.0f\n", sname[i], frames ? (double)calls[i] / frames : 0,
              frames ? usec[i] / 1000.0 / frames : 0, usec[i] / 1000.0);
}
static int enabled(void)
{
  if (on < 0) {
    const char *v = getenv("openQ4$GLStats");
    on = v != NULL;
    verbose = v && atoi(v) >= 2;
    if (on) { t_start = now_us(); atexit(report); }
  }
  return on;
}
static void tile_alloc_unset(void);
/* the time between frames, smoothed (ms; 1000 before the second frame): the menus show the
   desktop's pointer while it is long (in_riscosMenuPointer 2, sdl3_backend.cpp) */
static float frame_ms = 1000.0f;
unsigned riscos_frame_ms(void) { return (unsigned)frame_ms; }
/* every swap (sdl3shim), stats or not */
void riscos_disc_keepawake(void);
void riscos_gl_swapped(void)
{
  static unsigned swaps;
  riscos_disc_keepawake();
  static uint64_t last;
  uint64_t t = now_us();
  if (last) {
    float ms = (t - last) / 1000.0f;
    frame_ms = swaps <= 2 ? ms : frame_ms * 0.8f + ms * 0.2f;
  }
  last = t;
  if (swaps < 10 && ++swaps == 10)
    tile_alloc_unset();
}
/* GL calls that make Mesa's GL thread (V3DM$GLThread) finish all queued work before they answer:
   calls, time and the costliest caller per name, in the 5 s line (a sync's time is the wait). */
#define SYNC_MAX 24
static struct { const char *name; unsigned n; uint64_t us, worst; void *worstFrom; } syncs[SYNC_MAX];
static void sync_note(const char *name, uint64_t us, void *from)
{
  int i;
  for (i = 0; i < SYNC_MAX && syncs[i].name && syncs[i].name != name; i++)
    ;
  if (i == SYNC_MAX)
    return;
  syncs[i].name = name; syncs[i].n++; syncs[i].us += us;
  if (us > syncs[i].worst) { syncs[i].worst = us; syncs[i].worstFrom = from; }
}
static void syncs_report(unsigned wf)
{
  if (!wf || !syncs[0].name)
    return;
  fprintf(stderr, "\nopenQ4: queries per frame (calls/ms, worst from):");
  for (int i = 0; i < SYNC_MAX && syncs[i].name; i++)
    if (syncs[i].n)
      fprintf(stderr, " %s %.1f/%.2f %p", syncs[i].name, (double)syncs[i].n / wf, syncs[i].us / 1000.0 / wf, syncs[i].worstFrom);
  for (int i = 0; i < SYNC_MAX; i++) { syncs[i].n = 0; syncs[i].us = 0; syncs[i].worst = 0; }
}
#define SYNCED(nm, T, call) do { static const char k[] = nm; if (!enabled()) return call; uint64_t t0 = now_us(); T r_ = call; sync_note(k, now_us() - t0, __builtin_return_address(0)); return r_; } while (0)
#define SYNCEDV(nm, call) do { static const char k[] = nm; if (!enabled()) { call; return; } uint64_t t0 = now_us(); call; sync_note(k, now_us() - t0, __builtin_return_address(0)); } while (0)
unsigned __real_glGetError(void);
unsigned __wrap_glGetError(void) { SYNCED("GetError", unsigned, __real_glGetError()); }
void __real_glGetIntegerv(unsigned, int *);
void __wrap_glGetIntegerv(unsigned p, int *v) { SYNCEDV("GetIntegerv", __real_glGetIntegerv(p, v)); }
void __real_glGetFloatv(unsigned, float *);
void __wrap_glGetFloatv(unsigned p, float *v) { SYNCEDV("GetFloatv", __real_glGetFloatv(p, v)); }
void __real_glGetBooleanv(unsigned, unsigned char *);
void __wrap_glGetBooleanv(unsigned p, unsigned char *v) { SYNCEDV("GetBooleanv", __real_glGetBooleanv(p, v)); }
/* GL_SCISSOR_TEST as the game last set it (-1: unknown), so glIsEnabled needn't ask Mesa: with
   Mesa's GL thread each such query waited for all queued work (3.5 a frame, about 6 ms, from the
   back end's full-target clears and resolves saving the scissor). glPopAttrib can restore it,
   so after one it's asked once again. */
static int scissor_on = -1;
#define RISCOS_GL_SCISSOR_TEST 0x0C11
unsigned char __real_glIsEnabled(unsigned);
static unsigned char is_enabled(unsigned c)
{
  if (c == RISCOS_GL_SCISSOR_TEST) {
    if (scissor_on < 0)
      scissor_on = __real_glIsEnabled(c) ? 1 : 0;
    return (unsigned char)scissor_on;
  }
  return __real_glIsEnabled(c);
}
unsigned char __wrap_glIsEnabled(unsigned c) { SYNCED("IsEnabled", unsigned char, is_enabled(c)); }
void __real_glEnable(unsigned);
void __wrap_glEnable(unsigned c) { if (c == RISCOS_GL_SCISSOR_TEST) scissor_on = 1; __real_glEnable(c); }
void __real_glDisable(unsigned);
void __wrap_glDisable(unsigned c) { if (c == RISCOS_GL_SCISSOR_TEST) scissor_on = 0; __real_glDisable(c); }
void __real_glGetTexLevelParameteriv(unsigned, int, unsigned, int *);
void __wrap_glGetTexLevelParameteriv(unsigned a, int b, unsigned c, int *d) { SYNCEDV("GetTexLevelParameteriv", __real_glGetTexLevelParameteriv(a, b, c, d)); }
/* extension queries, through riscos_gl_hook */
static int (*r_GetUniformLocation)(unsigned, const char *);
static int h_GetUniformLocation(unsigned p, const char *n) { SYNCED("GetUniformLocation", int, r_GetUniformLocation(p, n)); }
static unsigned (*r_CheckFramebufferStatus)(unsigned);
static unsigned h_CheckFramebufferStatus(unsigned t) { SYNCED("CheckFramebufferStatus", unsigned, r_CheckFramebufferStatus(t)); }
static void (*r_GetProgramiv)(unsigned, unsigned, int *);
static void h_GetProgramiv(unsigned a, unsigned b, int *c) { SYNCEDV("GetProgramiv", r_GetProgramiv(a, b, c)); }
static void (*r_GetShaderiv)(unsigned, unsigned, int *);
static void h_GetShaderiv(unsigned a, unsigned b, int *c) { SYNCEDV("GetShaderiv", r_GetShaderiv(a, b, c)); }
static void (*r_GetObjectParameteriv)(unsigned, unsigned, int *);
static void h_GetObjectParameteriv(unsigned a, unsigned b, int *c) { SYNCEDV("GetObjectParameteriv", r_GetObjectParameteriv(a, b, c)); }
static void (*r_GetQueryiv)(unsigned, unsigned, int *);
static void h_GetQueryiv(unsigned a, unsigned b, int *c) { SYNCEDV("GetQueryiv", r_GetQueryiv(a, b, c)); }
static void (*r_GetBufferParameteriv)(unsigned, unsigned, int *);
static void h_GetBufferParameteriv(unsigned a, unsigned b, int *c) { SYNCEDV("GetBufferParameteriv", r_GetBufferParameteriv(a, b, c)); }
static unsigned char (*r_UnmapBuffer)(unsigned);
static unsigned char h_UnmapBuffer(unsigned t) { SYNCED("UnmapBuffer", unsigned char, r_UnmapBuffer(t)); }
static unsigned char (*r_IsProgram)(unsigned);
static unsigned char h_IsProgram(unsigned p) { SYNCED("IsProgram", unsigned char, r_IsProgram(p)); }
static void (*r_GetProgramivARB)(unsigned, unsigned, int *);
static void h_GetProgramivARB(unsigned a, unsigned b, int *c) { SYNCEDV("GetProgramivARB", r_GetProgramivARB(a, b, c)); }

void riscos_gl_stats_swap(uint64_t us)
{
  static uint64_t last;
  if (!enabled())
    return;
  frames++; calls[S_Swap]++; usec[S_Swap] += us;
  {
    /* the swap count in openQ4$Swaps, to compare with V3DRender's presents over the same time */
    char n[16];
    _kernel_swi_regs r;
    snprintf(n, sizeof n, "%u", frames);
    r.r[0] = (int)"openQ4$Swaps"; r.r[1] = (int)n; r.r[2] = strlen(n); r.r[3] = 0; r.r[4] = 0;
    _kernel_swi(0x24 /* OS_SetVarVal */, &r, &r);
  }
  uint64_t t = now_us();
  if (t - last >= 5000000u) {         /* a running count, to compare with V3DRender's presents */
    last = t;
    fprintf(stderr, "openQ4: %u swaps at %.1f s; last 5 s per frame (calls/ms):", frames, (t - t_start) / 1e6);
    unsigned wf = frames - wframes;
    for (int i = 0; i < S_COUNT; i++) {
      if (calls[i] != wcalls[i] && wf)
        fprintf(stderr, " %s %.1f/%.2f", sname[i] + (sname[i][0] == 'g' && sname[i][1] == 'l' ? 2 : 0),
                (double)(calls[i] - wcalls[i]) / wf, (usec[i] - wusec[i]) / 1000.0 / wf);
      wcalls[i] = calls[i]; wusec[i] = usec[i];
    }
    riscos_gl_stats_osbyte_report(wf);
    if (filtered && wf) { fprintf(stderr, " ActiveTexture-filtered %.1f", (double)filtered / wf); filtered = 0; }
    if (wf) {
      fprintf(stderr, "; views %.1f, draws by pass:", (double)(riscos_gl_views - wviews) / wf);
      for (int i = 0; i < 32; i++)
        if (pass_draws[i]) fprintf(stderr, " %s/%s %.1f", kind_name[i >> 3], pass_name[i & 7], (double)pass_draws[i] / wf);
    }
    memset(pass_draws, 0, sizeof pass_draws); wviews = riscos_gl_views;
    allocs_report(wf);
    syncs_report(wf);
    {
      /* openQ4$ProfFreezeFps n: stop openQ4$Profile's sampling once 5 s run at n fps or more (to
         profile a slow stretch that later speeds up, such as the main menu's first seconds) */
      extern void riscos_prof_freeze(void);
      const char *v = getenv("openQ4$ProfFreezeFps");
      if (v && *v && wf >= 5u * (unsigned)atoi(v)) riscos_prof_freeze();
    }
    wframes = frames;
    fputc('\n', stderr);
  }
}
int riscos_gl_stats_on(void) { return enabled(); }
/* static vertex-cache blocks (each a new VBO, so a new GPU buffer on a Pi), tallied by caller
   and printed with the 5 s line; openQ4$GLStats 2 also logs each one every 300th frame */
static struct { void *from; int index; unsigned n; unsigned long bytes; } allocs[32];
void riscos_gl_stats_alloc(int size, int index, void *from)
{
  if (!enabled())
    return;
  for (int i = 0; i < 32; i++)
    if (allocs[i].n == 0 || (allocs[i].from == from && allocs[i].index == index)) {
      allocs[i].from = from; allocs[i].index = index; allocs[i].n++; allocs[i].bytes += size;
      break;
    }
  if (verbose && frames % 300 == 0)
    fprintf(stderr, "openQ4: frame %u vertex cache alloc %d bytes%s from %p\n", frames, size, index ? " (index)" : "", from);
}
static void allocs_report(unsigned wf)
{
  if (!allocs[0].n || !wf)
    return;
  fprintf(stderr, "\nopenQ4: static vertex-cache blocks per frame by caller:");
  for (int i = 0; i < 32 && allocs[i].n; i++)
    fprintf(stderr, " %p%s %.1f/%.0fKB", allocs[i].from, allocs[i].index ? "(i)" : "",
            (double)allocs[i].n / wf, allocs[i].bytes / 1024.0 / wf);
  memset(allocs, 0, sizeof allocs);
}
/* openQ4$GLStats 2: every 300th frame, each framebuffer copy (idImage::CopyFramebuffer/Depthbuffer) */
void riscos_gl_stats_copy(const char *kind, const char *name, int x, int y, int w, int h, void *from)
{
  if (enabled() && verbose && frames % 300 == 0)
    fprintf(stderr, "openQ4: frame %u copy %s into %s %d,%d %dx%d from %p\n", frames, kind, name, x, y, w, h, from);
}

#define TIMED(k, call) do { if (!enabled()) { call; } else { uint64_t t0 = now_us(); call; usec[k] += now_us() - t0; calls[k]++; } } while (0)
#define TIMEDR(k, T, call) do { if (!enabled()) return call; uint64_t t0 = now_us(); T r = call; usec[k] += now_us() - t0; calls[k]++; return r; } while (0)

/* core GL, linked directly: --wrap */
void __real_glReadPixels(int, int, int, int, unsigned, unsigned, void *);
void __wrap_glReadPixels(int x, int y, int w, int h, unsigned f, unsigned t, void *p) { TIMED(S_ReadPixels, __real_glReadPixels(x, y, w, h, f, t, p)); }
void __real_glCopyTexSubImage2D(unsigned, int, int, int, int, int, int, int);
void __wrap_glCopyTexSubImage2D(unsigned a, int b, int c, int d, int e, int f, int g, int h)
{
  if (!enabled()) { __real_glCopyTexSubImage2D(a, b, c, d, e, f, g, h); return; }
  uint64_t t0 = now_us();
  __real_glCopyTexSubImage2D(a, b, c, d, e, f, g, h);
  uint64_t dt = now_us() - t0;
  usec[S_CopyTexSubImage2D] += dt; calls[S_CopyTexSubImage2D]++;
  if (verbose && (frames % 300 == 0 || dt > 5000))
    fprintf(stderr, "openQ4: frame %u CopyTexSubImage2D %dx%d %.2f ms from %p\n", frames, g, h, dt / 1000.0,
            __builtin_return_address(0));
}
void __real_glCopyTexImage2D(unsigned, int, unsigned, int, int, int, int, int);
void __wrap_glCopyTexImage2D(unsigned a, int b, unsigned c, int d, int e, int f, int g, int h) { TIMED(S_CopyTexImage2D, __real_glCopyTexImage2D(a, b, c, d, e, f, g, h)); }
void __real_glFinish(void);
void __wrap_glFinish(void) { TIMED(S_Finish, __real_glFinish()); }
void __real_glFlush(void);
void __wrap_glFlush(void) { TIMED(S_Flush, __real_glFlush()); }
void __real_glDrawElements(unsigned, int, unsigned, const void *);
extern int riscos_glarrays_on(void);
extern unsigned riscos_glarrays_check(void *caller, int count, unsigned type, const void *indices);
extern void riscos_glarrays_after(unsigned off);
extern void riscos_glarrays_pop(void);
extern void *riscos_glarrays_hook(const char *n, void *real);
void __wrap_glDrawElements(unsigned m, int c, unsigned t, const void *i)
{
  unsigned off = riscos_glarrays_on() ? riscos_glarrays_check(__builtin_return_address(0), c, t, i) : 0;
  COUNT_PASS(); TIMED(S_DrawElements, __real_glDrawElements(m, c, t, i));
  if (off) riscos_glarrays_after(off);
}
void __real_glDrawArrays(unsigned, int, int);
void __wrap_glDrawArrays(unsigned m, int f, int c)
{
  unsigned off = riscos_glarrays_on() ? riscos_glarrays_check(__builtin_return_address(0), f + c, 0, NULL) : 0;
  COUNT_PASS(); TIMED(S_DrawArrays, __real_glDrawArrays(m, f, c));
  if (off) riscos_glarrays_after(off);
}
void __real_glTexImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
void __wrap_glTexImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *p)
{
  if (!enabled()) { __real_glTexImage2D(a, b, c, d, e, f, g, h, p); return; }
  uint64_t t0 = now_us();
  __real_glTexImage2D(a, b, c, d, e, f, g, h, p);
  uint64_t dt = now_us() - t0;
  usec[S_TexImage2D] += dt; calls[S_TexImage2D]++;
  if (verbose)
    fprintf(stderr, "openQ4: frame %u TexImage2D %x lvl %d %dx%d fmt %x/%x/%x data %s %.2f ms from %p\n", frames,
            a, b, d, e, c, g, h, p ? "yes" : "no", dt / 1000.0, __builtin_return_address(0));
}
void __real_glTexSubImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
void __wrap_glTexSubImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *p) { TIMED(S_TexSubImage2D, __real_glTexSubImage2D(a, b, c, d, e, f, g, h, p)); }
void __real_glClear(unsigned);
void __wrap_glClear(unsigned m) { TIMED(S_Clear, __real_glClear(m)); }

/* extensions, through SDL_GL_GetProcAddress */
typedef void (*fp)(void);
static void (*r_BindFramebuffer)(unsigned, unsigned);
static void h_BindFramebuffer(unsigned a, unsigned b)
{
  TIMED(S_BindFramebuffer, r_BindFramebuffer(a, b));
  if (on > 0 && verbose && frames % 300 == 0)
    fprintf(stderr, "openQ4: frame %u BindFramebuffer %x %u from %p\n", frames, a, b, __builtin_return_address(0));
}
static void (*r_BlitFramebuffer)(int, int, int, int, int, int, int, int, unsigned, unsigned);
static void h_BlitFramebuffer(int a, int b, int c, int d, int e, int f, int g, int h, unsigned m, unsigned fl) { TIMED(S_BlitFramebuffer, r_BlitFramebuffer(a, b, c, d, e, f, g, h, m, fl)); }
static void (*r_BufferData)(unsigned, intptr_t, const void *, unsigned);
static void h_BufferData(unsigned a, intptr_t s, const void *d, unsigned u)
{
  if (!enabled()) { r_BufferData(a, s, d, u); return; }
  uint64_t t0 = now_us();
  r_BufferData(a, s, d, u);
  uint64_t dt = now_us() - t0;
  usec[S_BufferData] += dt; calls[S_BufferData]++;
  if (verbose)
    fprintf(stderr, "openQ4: frame %u BufferData %x %ld bytes data %s usage %x %.2f ms from %p\n", frames, a,
            (long)s, d ? "yes" : "no", u, dt / 1000.0, __builtin_return_address(0));
}
static void (*r_BufferSubData)(unsigned, intptr_t, intptr_t, const void *);
static void h_BufferSubData(unsigned a, intptr_t o, intptr_t s, const void *d) { TIMED(S_BufferSubData, r_BufferSubData(a, o, s, d)); }
static void *(*r_MapBuffer)(unsigned, unsigned);
static void *h_MapBuffer(unsigned a, unsigned b) { TIMEDR(S_MapBuffer, void *, r_MapBuffer(a, b)); }
static void *(*r_MapBufferRange)(unsigned, intptr_t, intptr_t, unsigned);
static void *h_MapBufferRange(unsigned a, intptr_t o, intptr_t l, unsigned f) { TIMEDR(S_MapBufferRange, void *, r_MapBufferRange(a, o, l, f)); }
static void (*r_GetQueryObjectuiv)(unsigned, unsigned, unsigned *);
static void h_GetQueryObjectuiv(unsigned a, unsigned b, unsigned *c) { TIMED(S_GetQueryObject, r_GetQueryObjectuiv(a, b, c)); }
static void (*r_GetQueryObjectiv)(unsigned, unsigned, int *);
static void h_GetQueryObjectiv(unsigned a, unsigned b, int *c) { TIMED(S_GetQueryObject, r_GetQueryObjectiv(a, b, c)); }
static unsigned (*r_ClientWaitSync)(void *, unsigned, uint64_t);
static unsigned h_ClientWaitSync(void *s, unsigned f, uint64_t t) { TIMEDR(S_ClientWaitSync, unsigned, r_ClientWaitSync(s, f, t)); }
static void *(*r_FenceSync)(unsigned, unsigned);
static void *h_FenceSync(unsigned a, unsigned b) { TIMEDR(S_FenceSync, void *, r_FenceSync(a, b)); }
static void (*r_DrawRangeElements)(unsigned, unsigned, unsigned, int, unsigned, const void *);
static void h_DrawRangeElements(unsigned m, unsigned s, unsigned e, int c, unsigned t, const void *i) { COUNT_PASS(); TIMED(S_DrawRangeElements, r_DrawRangeElements(m, s, e, c, t, i)); }

static int is(const char *n, const char *base)
{
  size_t l = strlen(base);
  return strncmp(n, base, l) == 0 && (!n[l] || !strcmp(n + l, "ARB") || !strcmp(n + l, "EXT"));
}
/* Redundant active texture unit changes filtered out (openQ4$GLFilter 0: not). The renderer has two
   trackers (GL_SelectTexture and idGLStateCache) that don't see each other's changes, and on a Pi 4
   about 1,500 glActiveTexture calls a frame (three a draw, 1.7 us each in Mesa) mostly asked for the
   unit already active. Only glActiveTexture and glPopAttrib change it, so the last one asked for is
   remembered and forgotten at glPopAttrib (likewise the client unit and glPopClientAttrib), and when
   the entry points are looked up again (a new context). */
static int filter = -1;
static unsigned active_unit, client_unit;     /* 0: not known */
static void (*r_ActiveTexture)(unsigned);
static void h_ActiveTexture(unsigned u)
{
  if (u == active_unit) { filtered++; return; }
  active_unit = u;
  r_ActiveTexture(u);
}
static void (*r_ClientActiveTexture)(unsigned);
static void h_ClientActiveTexture(unsigned u)
{
  if (u == client_unit) { filtered++; return; }
  client_unit = u;
  r_ClientActiveTexture(u);
}
void __real_glPopAttrib(void);
void __wrap_glPopAttrib(void) { active_unit = 0; scissor_on = -1; __real_glPopAttrib(); }
void __real_glPopClientAttrib(void);
void __wrap_glPopClientAttrib(void) { client_unit = 0; if (riscos_glarrays_on()) riscos_glarrays_pop(); __real_glPopClientAttrib(); }
static int is(const char *n, const char *base);

/* On a Pi 4, Mesa's binner memory (tile_alloc) capped at 512 KB, Mesa's own figure, rather than
   riscos-mesa's 4 MB: its size follows each frame's draw count, so in a busy view every frame asked for
   a new size, and so a new GPU buffer (10-28 ms each in V3DRender): 7-13 fps there, 15-19 with this.
   Mesa reads V3DM$TileAlloc once, at its first frame, so it's set before anything is drawn and removed
   after 10 frames, leaving other programs (0 A.D. needs the 4 MB) as they were. Set by hand, it's left. */
static int tile_alloc_set;
static void set_var(const char *name, const char *value)
{
  _kernel_swi_regs r;
  r.r[0] = (int)name; r.r[1] = (int)value; r.r[2] = value ? (int)strlen(value) : -1; r.r[3] = 0; r.r[4] = 0;
  _kernel_swi(0x24 /* OS_SetVarVal */, &r, &r);
}
static void tile_alloc_unset(void) { if (tile_alloc_set) { tile_alloc_set = 0; set_var("V3DM$TileAlloc", NULL); } }
static void tile_alloc_begin(void)
{
  static int done;
  const char *m = getenv("openQ4$Machine");
  if (done)
    return;
  done = 1;
  if (m && !strcmp(m, "pi") && !getenv("V3DM$TileAlloc")) {
    set_var("V3DM$TileAlloc", "512");
    tile_alloc_set = 1;
    atexit(tile_alloc_unset);
  }
}

void *riscos_gl_hook(const char *n, void *real)
{
  tile_alloc_begin();
  if (filter < 0) {
    const char *v = getenv("openQ4$GLFilter");
    filter = !(v && v[0] == '0');
  }
  active_unit = client_unit = 0;
  {
    /* the vertex array trackers first (riscos_glarrays.c); the client unit's and glDrawRangeElements'
       stand-ins go on to the filter and the statistics */
    void *ar = riscos_glarrays_hook(n, real);
    if (ar != real) {
      if (!is(n, "glClientActiveTexture") && !is(n, "glDrawRangeElements"))
        return ar;
      real = ar;
    }
  }
  if (real && n && filter) {
    if (is(n, "glActiveTexture")) { r_ActiveTexture = (void (*)(unsigned))real; return (void *)h_ActiveTexture; }
    if (is(n, "glClientActiveTexture")) { r_ClientActiveTexture = (void (*)(unsigned))real; return (void *)h_ClientActiveTexture; }
  }
  if (!real || !n || !enabled())
    return real;
#define H(base, var, hook) if (is(n, base)) { var = (void *)real; return (void *)hook; }
  H("glBindFramebuffer", r_BindFramebuffer, h_BindFramebuffer)
  H("glBlitFramebuffer", r_BlitFramebuffer, h_BlitFramebuffer)
  H("glBufferData", r_BufferData, h_BufferData)
  H("glBufferSubData", r_BufferSubData, h_BufferSubData)
  H("glMapBuffer", r_MapBuffer, h_MapBuffer)
  H("glMapBufferRange", r_MapBufferRange, h_MapBufferRange)
  H("glGetQueryObjectuiv", r_GetQueryObjectuiv, h_GetQueryObjectuiv)
  H("glGetQueryObjectiv", r_GetQueryObjectiv, h_GetQueryObjectiv)
  H("glClientWaitSync", r_ClientWaitSync, h_ClientWaitSync)
  H("glFenceSync", r_FenceSync, h_FenceSync)
  H("glDrawRangeElements", r_DrawRangeElements, h_DrawRangeElements)
#undef H
#define HS(base, var, hook) if (is(n, base)) { var = (void *)real; return (void *)hook; }
  HS("glGetUniformLocation", *(void **)&r_GetUniformLocation, h_GetUniformLocation)
  HS("glCheckFramebufferStatus", *(void **)&r_CheckFramebufferStatus, h_CheckFramebufferStatus)
  HS("glGetProgramiv", *(void **)&r_GetProgramiv, h_GetProgramiv)
  HS("glGetShaderiv", *(void **)&r_GetShaderiv, h_GetShaderiv)
  HS("glGetObjectParameteriv", *(void **)&r_GetObjectParameteriv, h_GetObjectParameteriv)
  HS("glGetQueryiv", *(void **)&r_GetQueryiv, h_GetQueryiv)
  HS("glGetBufferParameteriv", *(void **)&r_GetBufferParameteriv, h_GetBufferParameteriv)
  HS("glUnmapBuffer", *(void **)&r_UnmapBuffer, h_UnmapBuffer)
  HS("glIsProgram", *(void **)&r_IsProgram, h_IsProgram)
  HS("glGetProgramivARB", *(void **)&r_GetProgramivARB, h_GetProgramivARB)
#undef HS
  return real;
}

/* _kernel_osbyte, --wrap'ped (SDL's keyboard scan): calls and time per reason code, printed with
   the 5 s window when openQ4$GLStats is set. */
int __real__kernel_osbyte(int, int, int);
static unsigned ob_calls[256];
static uint64_t ob_usec[256];
int __wrap__kernel_osbyte(int op, int x, int y)
{
  if (on <= 0) return __real__kernel_osbyte(op, x, y);
  uint64_t t0 = now_us();
  int r = __real__kernel_osbyte(op, x, y);
  ob_usec[op & 255] += now_us() - t0; ob_calls[op & 255]++;
  return r;
}
void riscos_gl_stats_osbyte_report(unsigned wf)
{
  for (int i = 0; i < 256; i++)
    if (ob_calls[i] && wf)
      fprintf(stderr, " OSByte%d %.1f/%.2f", i, (double)ob_calls[i] / wf, ob_usec[i] / 1000.0 / wf);
  memset(ob_calls, 0, sizeof ob_calls); memset(ob_usec, 0, sizeof ob_usec);
}
