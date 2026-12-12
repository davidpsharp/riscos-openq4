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
    on = getenv("openQ4$GLStats") != NULL;
    if (on) { t_start = now_us(); atexit(report); }
  }
  return on;
}
void riscos_gl_stats_swap(uint64_t us)
{
  static uint64_t last;
  if (!enabled())
    return;
  frames++; calls[S_Swap]++; usec[S_Swap] += us;
  uint64_t t = now_us();
  if (t - last >= 5000000u) {         /* a running count, to compare with V3DRender's presents */
    last = t;
    fprintf(stderr, "openQ4: %u swaps at %.1f s\n", frames, (t - t_start) / 1e6);
  }
}
int riscos_gl_stats_on(void) { return enabled(); }

#define TIMED(k, call) do { if (!enabled()) { call; } else { uint64_t t0 = now_us(); call; usec[k] += now_us() - t0; calls[k]++; } } while (0)
#define TIMEDR(k, T, call) do { if (!enabled()) return call; uint64_t t0 = now_us(); T r = call; usec[k] += now_us() - t0; calls[k]++; return r; } while (0)

/* core GL, linked directly: --wrap */
void __real_glReadPixels(int, int, int, int, unsigned, unsigned, void *);
void __wrap_glReadPixels(int x, int y, int w, int h, unsigned f, unsigned t, void *p) { TIMED(S_ReadPixels, __real_glReadPixels(x, y, w, h, f, t, p)); }
void __real_glCopyTexSubImage2D(unsigned, int, int, int, int, int, int, int);
void __wrap_glCopyTexSubImage2D(unsigned a, int b, int c, int d, int e, int f, int g, int h) { TIMED(S_CopyTexSubImage2D, __real_glCopyTexSubImage2D(a, b, c, d, e, f, g, h)); }
void __real_glCopyTexImage2D(unsigned, int, unsigned, int, int, int, int, int);
void __wrap_glCopyTexImage2D(unsigned a, int b, unsigned c, int d, int e, int f, int g, int h) { TIMED(S_CopyTexImage2D, __real_glCopyTexImage2D(a, b, c, d, e, f, g, h)); }
void __real_glFinish(void);
void __wrap_glFinish(void) { TIMED(S_Finish, __real_glFinish()); }
void __real_glFlush(void);
void __wrap_glFlush(void) { TIMED(S_Flush, __real_glFlush()); }
void __real_glDrawElements(unsigned, int, unsigned, const void *);
void __wrap_glDrawElements(unsigned m, int c, unsigned t, const void *i) { TIMED(S_DrawElements, __real_glDrawElements(m, c, t, i)); }
void __real_glDrawArrays(unsigned, int, int);
void __wrap_glDrawArrays(unsigned m, int f, int c) { TIMED(S_DrawArrays, __real_glDrawArrays(m, f, c)); }
void __real_glTexImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
void __wrap_glTexImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *p) { TIMED(S_TexImage2D, __real_glTexImage2D(a, b, c, d, e, f, g, h, p)); }
void __real_glTexSubImage2D(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
void __wrap_glTexSubImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *p) { TIMED(S_TexSubImage2D, __real_glTexSubImage2D(a, b, c, d, e, f, g, h, p)); }
void __real_glClear(unsigned);
void __wrap_glClear(unsigned m) { TIMED(S_Clear, __real_glClear(m)); }

/* extensions, through SDL_GL_GetProcAddress */
typedef void (*fp)(void);
static void (*r_BindFramebuffer)(unsigned, unsigned);
static void h_BindFramebuffer(unsigned a, unsigned b) { TIMED(S_BindFramebuffer, r_BindFramebuffer(a, b)); }
static void (*r_BlitFramebuffer)(int, int, int, int, int, int, int, int, unsigned, unsigned);
static void h_BlitFramebuffer(int a, int b, int c, int d, int e, int f, int g, int h, unsigned m, unsigned fl) { TIMED(S_BlitFramebuffer, r_BlitFramebuffer(a, b, c, d, e, f, g, h, m, fl)); }
static void (*r_BufferData)(unsigned, intptr_t, const void *, unsigned);
static void h_BufferData(unsigned a, intptr_t s, const void *d, unsigned u) { TIMED(S_BufferData, r_BufferData(a, s, d, u)); }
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
static void h_DrawRangeElements(unsigned m, unsigned s, unsigned e, int c, unsigned t, const void *i) { TIMED(S_DrawRangeElements, r_DrawRangeElements(m, s, e, c, t, i)); }

static int is(const char *n, const char *base)
{
  size_t l = strlen(base);
  return strncmp(n, base, l) == 0 && (!n[l] || !strcmp(n + l, "ARB") || !strcmp(n + l, "EXT"));
}
void *riscos_gl_hook(const char *n, void *real)
{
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
  return real;
}
