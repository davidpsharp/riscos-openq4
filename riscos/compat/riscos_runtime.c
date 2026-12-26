/* RISC OS port, copyright David Sharp 2026 */
#define _GNU_SOURCE /* CLOCK_MONOTONIC under -std=c11 */
#include <stdio.h>
#include <dlfcn.h>
#include <stdlib.h>
/* UnixLib settings and a fine clock for openQ4 (after riscos-doom3's main.cpp/posix_main.cpp). */
#include <time.h>
#include <unixlib/local.h>
#include <kernel.h>
#include <swis.h>

/* The heap in a dynamic area of its own (up to 1 GB; !MesaLibs' DAClamp lifts RISC OS 5's
   128 MB limit), so the WimpSlot only holds the program; a 16 MB stack (idTech 4 uses alloca
   a lot, and openQ4 has 1 MB stack frames); file names left as they are (no "foo.c" to "c.foo" swapping). */
const char *const __dynamic_da_name = "openQ4 heap";
int __dynamic_da_max_size = 1024 * 1024 * 1024;
int __stack_size = 16 * 1024 * 1024;
int __riscosify_control = __RISCOSIFY_NO_SUFFIX;

/* UnixLib's clock_gettime counts in centiseconds. The HAL's counter 0 counts down from its
   period to 0 once a centisecond, so the monotonic centisecond count plus how far the counter
   has got gives microseconds. Where there's no counter (OS_Hardware fails), centiseconds.
   riscos_compat.h sends C++'s clock_gettime calls here. */
static unsigned int counterRate, counterPeriod;

/* How many monotonic reads the program makes (com_speeds prints it per frame), and what one costs
   (riscos_clock_cost_us times a run of them): each is three SWIs, dear under emulation. */
static unsigned int riscosClockCalls;
unsigned int riscos_clock_calls(void) { return riscosClockCalls; }

int riscos_clock_gettime(clockid_t clk, struct timespec *ts);
double riscos_clock_cost_us(void)
{
	struct timespec a, b, t;
	int i;
	riscos_clock_gettime(CLOCK_MONOTONIC, &a);
	for (i = 0; i < 20000; i++)
		riscos_clock_gettime(CLOCK_MONOTONIC, &t);
	riscos_clock_gettime(CLOCK_MONOTONIC, &b);
	return ((b.tv_sec - a.tv_sec) * 1e6 + (b.tv_nsec - a.tv_nsec) / 1e3) / 20000.0;
}

int riscos_clock_gettime(clockid_t clk, struct timespec *ts)
{
	unsigned int cs1, count;
	unsigned long long us;
	riscosClockCalls++;
	if (clk != CLOCK_MONOTONIC)
		return clock_gettime(clk, ts);
	if (!counterRate) {
		if (_swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 19, &counterRate) ||
		    _swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 20, &counterPeriod) ||
		    !counterRate || !counterPeriod) {
			counterRate = 1;
			counterPeriod = 0;
		}
	}
	/* One centisecond read and one counter read, no loop (riscos-quake3's clock, 2026-12-23):
	   a tick between the two gives a time up to a centisecond early, and the clamp below turns
	   that into a short pause rather than a step back. RoMac's counter can also restart before
	   the centisecond count goes up; the clamp covers that too. Each SWI is a trap on RISC OS
	   on Linux. */
	_swix(OS_ReadMonotonicTime, _OUT(0), &cs1);
	count = 0;
	if (counterPeriod)
		_swix(OS_Hardware, _IN(0)|_INR(8,9)|_OUT(0), 0, 0, 21, &count);
	us = (unsigned long long)cs1 * 10000;
	if (counterPeriod && count <= counterPeriod)
		us += (unsigned long long)(counterPeriod - count) * 1000000 / counterRate;
	{
		static unsigned long long last;
		if (us < last)
			us = last;
		last = us;
	}
	ts->tv_sec = (time_t)(us / 1000000);
	ts->tv_nsec = (long)(us % 1000000) * 1000;
	return 0;
}

/* UnixLib declares flock but has none. One program owns its files here, so a lock always
   succeeds (openQ4 uses it for its durable-file lease). */
int flock(int fd, int operation)
{
	(void)fd; (void)operation;
	return 0;
}

/* std::thread::hardware_concurrency(), linked in its place (-Wl,--wrap): RISC OS runs programs on
   one core, and UnixLib's answer started 32 job threads plus image and font workers, which
   corrupted memory at random. */
unsigned int __wrap__ZNSt6thread20hardware_concurrencyEv(void) { return 1; }

/* UnixLib's start-up asks ARMEABISupport for a main stack of 256 pages (1 MB) whatever
   __stack_size says, and openQ4 needs more: RB_TestGamma's 1 MB image, Mesa's v3d compiler on
   a Pi 4 (_mesa_reallocate_registers alone takes 135 KB) on top of the engine's deep calls.
   Overflowing it shows as "EMT trap", "Unixlib detected stack overflow" or a SIGSEGV inside
   ARMEABISupport. So main() runs the program on a stack of its own from the same SWI
   (ARMEABISupport_StackOp 0: R1 = pages, R2 = guard pages, R3 = name; out R2 = its top). */
#define RISCOS_MAIN_STACK_PAGES 4096 /* 16 MB, mapped as it's used */
/* A fault's RISC OS error (it names the address, "abort on data transfer at &..."), kept in
   the running thread's error buffer, printed before UnixLib's own report and backtrace (which
   can't walk clang's frames). */
#include <signal.h>
#include <string.h>
#include <unistd.h>
extern void *__pthread_running_thread;

/* Diagnostics: a data abort environment handler in front of UnixLib's (and ARMEABISupport's) that
   records each abort's pc, address (FAR), status (DFSR) and mode, then passes it on. UnixLib reports
   only the interrupted user registers, which for an abort in a module or a callback is wherever
   the program happened to be. */
volatile unsigned riscos_abort_log[1 + 8 * 4];
extern void riscos_abort_handler(void);
extern unsigned riscos_abort_prev;
__asm__(
  "  .text\n"
  "  .arm\n"
  "  .align 2\n"
  "  .global riscos_abort_handler\n"
  "riscos_abort_handler:\n"
  "  sub sp, sp, #12\n"
  "  stmia sp, {r0, r1, r2}\n"
  "  ldr r0, 2f\n"
  "  ldr r1, [r0]\n"
  "  and r2, r1, #7\n"
  "  add r1, r1, #1\n"
  "  str r1, [r0], #4\n"
  "  add r0, r0, r2, lsl #4\n"
  "  sub r1, lr, #8\n"
  "  str r1, [r0]\n"
  "  mrc p15, 0, r1, c6, c0, 0\n"
  "  str r1, [r0, #4]\n"
  "  mrc p15, 0, r1, c5, c0, 0\n"
  "  str r1, [r0, #8]\n"
  "  mrs r1, spsr\n"
  "  str r1, [r0, #12]\n"
  "  ldmia sp, {r0, r1, r2}\n"
  "  add sp, sp, #12\n"
  "  ldr pc, riscos_abort_prev\n"
  "  .global riscos_abort_prev\n"
  "riscos_abort_prev: .word 0\n"
  "2: .word riscos_abort_log\n");

static void riscos_hook_aborts(void)
{
  register int r0 __asm__("r0") = 3; /* the data abort handler */
  register unsigned r1 __asm__("r1") = 0;
  register int r2 __asm__("r2") = 0;
  register int r3 __asm__("r3") = 0;
  __asm__ volatile("swi 0x20040" /* XOS_ChangeEnvironment: read */
                   : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3) : : "r14", "cc", "memory");
  if (!r1)
    return;
  riscos_abort_prev = r1;
  {
    register int a0 __asm__("r0") = 3;
    register unsigned a1 __asm__("r1") = (unsigned)riscos_abort_handler;
    register int a2 __asm__("r2") = r2;
    register int a3 __asm__("r3") = r3;
    __asm__ volatile("swi 0x20040" : "+r"(a0), "+r"(a1), "+r"(a2), "+r"(a3) : : "r14", "cc", "memory");
  }
}

static void riscos_print_aborts(void)
{
  char line[160];
  unsigned count = riscos_abort_log[0];
  int n = snprintf(line, sizeof line, "openQ4: %u data aborts seen; the last:\n", count);
  write(2, line, n);
  for (unsigned k = count > 8 ? count - 8 : 0; k < count; k++) {
    const volatile unsigned *e = &riscos_abort_log[1 + (k & 7) * 4];
    n = snprintf(line, sizeof line, "  pc &%08X address &%08X status &%03X mode &%02X\n",
                 e[0], e[1], e[2] & 0x40F, e[3] & 0x1F);
    write(2, line, n);
  }
}

/* RISC OS 5 runs with alignment faults on (SCTLR.A); RoMac's CPU emulation doesn't raise them.
   openQ4 has unaligned loads (idRenderModelStatic::ConvertASEToModelSurfaces on Air Defense's
   first models), which died on a Pi 4 as SIGSEGV. Clear the A bit while openQ4 runs (unaligned
   LDR/STR/LDRH then work in hardware) and put it back at exit and on a fatal signal, as
   riscos-half-life does. *Set openQ4$StrictAlign 1 leaves it on. */
static int riscos_align_cleared;
static void riscos_restore_align(void)
{
  if (riscos_align_cleared) {
    register int r0 __asm__("r0") = 0;
    register unsigned r1 __asm__("r1") = 2;    /* EOR: set A again */
    register unsigned r2 __asm__("r2") = ~0u;  /* AND: keep the rest */
    __asm__ volatile("swi 0x2006B" /* XOS_MMUControl */ : "+r"(r0), "+r"(r1), "+r"(r2) : : "r14", "cc", "memory");
    riscos_align_cleared = 0;
  }
}
static void riscos_clear_align(void)
{
  const char *strict = getenv("openQ4$StrictAlign");
  if (strict && *strict == '1')
    return;
  register int r0 __asm__("r0") = 0;
  register unsigned r1 __asm__("r1") = 0;
  register unsigned r2 __asm__("r2") = ~2u;  /* new = (old AND NOT A) EOR 0 */
  __asm__ volatile("swi 0x2006B" /* XOS_MMUControl */ : "+r"(r0), "+r"(r1), "+r"(r2) : : "r14", "cc", "memory");
  if (r1 & 2) {          /* r1 = the old value: A was on */
    riscos_align_cleared = 1;
    atexit(riscos_restore_align);
  }
}

static void riscos_prof_start(void);
static void riscos_prof_stop(void);
static void riscos_disc_keepawake_close(void);
static void riscos_fault(int sig)
{
  riscos_prof_stop();
  riscos_disc_keepawake_close();
  riscos_restore_align();
  riscos_print_aborts();
  const char *t = (const char *)__pthread_running_thread;
  if (t) {
    /* The registers at the fault: the running thread's saved context (__PTHREAD_CONTEXT_OFFSET 4
       points at r0-r15 and the PSR), as UnixLib's backtrace uses them */
    const unsigned *d = *(const unsigned *const *)(t + 4);
    char line[400];
    int n = snprintf(line, sizeof line, "openQ4: signal %d, heap top &%X; registers at the fault:",
                     sig, (unsigned)sbrk(0));
    if (d)
      for (int i = 0; i < 17 && n < (int)sizeof line - 20; i++)
        n += snprintf(line + n, sizeof line - n, "%s%s%d=%08X", i % 4 ? " " : "\n  ",
                      i == 16 ? "psr" : "r", i == 16 ? 0 : i, d[i]);
    line[n++] = '\n';
    write(2, line, n);
  }
  if (t) {
    char line[320];
    int n = 0;
    const char *msg = t + 0x14;   /* __PTHREAD_ERRBUF_OFFSET: errnum, then the message */
    n += snprintf(line, sizeof line, "RISC OS error &%X: ", *(const unsigned *)(t + 0x10));
    for (int i = 0; i < 250 && msg[i] >= 32 && n < (int)sizeof line - 2; i++)
      line[n++] = msg[i];
    line[n++] = '\n';
    write(2, line, n);
  }
  signal(sig, SIG_DFL);
  raise(sig);
}

void riscos_progress_poll(void);
void riscos_progress_stage(int pct, int next, const char *text);
int riscos_call_on_big_stack(int (*fn)(int, const char **), int argc, const char **argv)
{
  riscos_hook_aborts();
  riscos_clear_align();
  riscos_prof_start();
  signal(SIGSEGV, riscos_fault);
  signal(SIGBUS, riscos_fault);
  signal(SIGILL, riscos_fault);
  signal(SIGEMT, riscos_fault);
  signal(SIGABRT, riscos_fault);
  signal(SIGFPE, riscos_fault);
  register int r0 __asm__("r0") = 0;
  register int r1 __asm__("r1") = RISCOS_MAIN_STACK_PAGES;
  register int r2 __asm__("r2") = 1;
  register const char *r3 __asm__("r3") = "openQ4 main stack";
  __asm__ volatile("swi 0x79D02" /* XARMEABISupport_StackOp */
                   : "+r"(r0), "+r"(r1), "+r"(r2) : "r"(r3) : "r14", "cc", "memory");
  const unsigned stack_top = (unsigned)r2;  /* before any call reuses r2 */
  if (stack_top == 0) {
    fprintf(stderr, "openQ4: no %d KB stack from ARMEABISupport; staying on UnixLib's 1 MB\n",
            RISCOS_MAIN_STACK_PAGES * 4);
    return fn(argc, argv);
  }
  /* Map it all now. On a Pi 4 ARMEABISupport's on-demand mapping later failed mid-game (SIGSEGV
     on a stack access, inside OS_SpriteOp or at a function entry) while it works on RoMac. The
     bottom page is the guard. */
  /* Each page is a data abort that ARMEABISupport maps: about 5 s on a Pi 4, so the Loading
     window's bar moves through it (8% -> 28%) and the desktop is polled every 256 pages. */
  for (unsigned page = 1; page < RISCOS_MAIN_STACK_PAGES - 1; page++) {
    *(volatile unsigned *)(stack_top - page * 4096) = 0;
    if ((page & 255) == 0) {
      int pct = 8 + (int)(20u * page / RISCOS_MAIN_STACK_PAGES);
      riscos_progress_stage(pct, pct + 2, "Preparing memory");
      riscos_progress_poll();
    }
  }
  fprintf(stderr, "openQ4: main stack %d KB, top &%X, mapped; alignment faults %s\n",
          RISCOS_MAIN_STACK_PAGES * 4, stack_top, riscos_align_cleared ? "off while running" : "as they were");
  {
    register int (*f)(int, const char **) __asm__("r4") = fn;
    register int a __asm__("r5") = argc;
    register const char **v __asm__("r6") = argv;
    register int top __asm__("r7") = (int)stack_top;
    register int result __asm__("r0");
    __asm__ volatile(
      "mov r8, sp\n\t"
      "mov sp, r7\n\t"
      "push {r8, r9}\n\t"          /* the old sp, keeping 8-byte alignment */
      "mov r0, r5\n\t"
      "mov r1, r6\n\t"
      "blx r4\n\t"
      "pop {r8, r9}\n\t"
      "mov sp, r8"
      : "=r"(result)
      : "r"(f), "r"(a), "r"(v), "r"(top)
      : "r1", "r2", "r3", "r8", "r9", "r12", "r14", "cc", "memory");
    return result;
  }
}

/* glGetString(GL_EXTENSIONS) through a filter (linked with --wrap=glGetString). The list is logged
   once; openQ4$GLHide names more to leave out (space separated). */
typedef unsigned int GLenum_;
/* RoMac's list (Apple GL 2.1 through RISC3D), where openQ4 draws correctly. Only these are shown
   unless openQ4$GLExt is "all": with Mesa V3D's full list (232) on a Pi 4 every texture drew
   white (some newer path openQ4 takes when it sees them; not yet narrowed down). */
static const char riscos_romac_extensions[] =
  /* Not RoMac's, added for the Pi: unsynchronized buffer maps for the vertex upload ring, instead
     of glBufferSubData into a buffer that queued draws still use (a GPU job flush, often a wait). */
  "GL_ARB_map_buffer_range "
  "GL_APPLE_aux_depth_stencil GL_APPLE_client_storage GL_APPLE_float_pixels GL_APPLE_rgb_422 "
  "GL_APPLE_row_bytes GL_APPLE_specular_vector GL_APPLE_transform_hint GL_APPLE_ycbcr_422 "
  "GL_ARB_depth_buffer_float GL_ARB_depth_clamp GL_ARB_depth_texture GL_ARB_draw_buffers "
  "GL_ARB_draw_elements_base_vertex GL_ARB_draw_instanced GL_ARB_fragment_program "
  "GL_ARB_fragment_program_shadow GL_ARB_fragment_shader GL_ARB_framebuffer_object "
  "GL_ARB_framebuffer_sRGB GL_ARB_half_float_pixel GL_ARB_half_float_vertex "
  "GL_ARB_multisample GL_ARB_multitexture GL_ARB_occlusion_query GL_ARB_pixel_buffer_object "
  "GL_ARB_point_parameters GL_ARB_point_sprite GL_ARB_provoking_vertex "
  "GL_ARB_seamless_cube_map GL_ARB_shader_objects GL_ARB_shader_texture_lod "
  "GL_ARB_shading_language_100 GL_ARB_shadow GL_ARB_shadow_ambient GL_ARB_sync "
  "GL_ARB_texture_border_clamp GL_ARB_texture_compression GL_ARB_texture_compression_rgtc "
  "GL_ARB_texture_cube_map GL_ARB_texture_env_add GL_ARB_texture_env_combine "
  "GL_ARB_texture_env_crossbar GL_ARB_texture_env_dot3 GL_ARB_texture_float "
  "GL_ARB_texture_mirrored_repeat GL_ARB_texture_non_power_of_two GL_ARB_texture_rectangle "
  "GL_ARB_texture_rg GL_ARB_transpose_matrix GL_ARB_vertex_array_bgra "
  "GL_ARB_vertex_buffer_object GL_ARB_vertex_program GL_ARB_vertex_shader GL_ARB_window_pos "
  "GL_ATI_separate_stencil GL_ATI_texture_env_combine3 GL_ATI_texture_float GL_EXT_abgr "
  "GL_EXT_bgra GL_EXT_blend_color GL_EXT_blend_equation_separate GL_EXT_blend_func_separate "
  "GL_EXT_blend_minmax GL_EXT_blend_subtract GL_EXT_clip_volume_hint GL_EXT_draw_buffers2 "
  "GL_EXT_draw_range_elements GL_EXT_fog_coord GL_EXT_framebuffer_blit "
  "GL_EXT_framebuffer_multisample GL_EXT_framebuffer_multisample_blit_scaled "
  "GL_EXT_framebuffer_object GL_EXT_framebuffer_sRGB GL_EXT_geometry_shader4 "
  "GL_EXT_gpu_program_parameters GL_EXT_multi_draw_arrays GL_EXT_packed_depth_stencil "
  "GL_EXT_packed_float GL_EXT_provoking_vertex GL_EXT_rescale_normal GL_EXT_secondary_color "
  "GL_EXT_separate_specular_color GL_EXT_shadow_funcs GL_EXT_stencil_two_side "
  "GL_EXT_stencil_wrap GL_EXT_texture_array GL_EXT_texture_compression_s3tc "
  "GL_EXT_texture_env_add GL_EXT_texture_filter_anisotropic GL_EXT_texture_lod_bias "
  "GL_EXT_texture_shared_exponent GL_EXT_texture_sRGB GL_EXT_texture_sRGB_decode "
  "GL_EXT_vertex_array_bgra GL_IBM_rasterpos_clip GL_NV_blend_square "
  "GL_NV_conditional_render GL_NV_depth_clamp GL_NV_fog_distance "
  "GL_NV_fragment_program_option GL_NV_fragment_program2 GL_NV_light_max_exponent "
  "GL_NV_texgen_reflection GL_NV_vertex_program2_option GL_NV_vertex_program3 "
  "GL_OES_EGL_image GL_SGI_color_matrix GL_SGIS_generate_mipmap GL_SGIS_texture_edge_clamp "
  "GL_SGIS_texture_lod ";
static int riscos_listed(const char *list, const char *p, size_t n)
{
  while (*list) {
    while (*list == ' ') list++;
    const char *e = list;
    while (*e && *e != ' ') e++;
    if ((size_t)(e - list) == n && strncmp(list, p, n) == 0)
      return 1;
    list = e;
  }
  return 0;
}
extern const unsigned char *__real_glGetString(GLenum_ name);
/* No silent software rendering (David's standard for RISC3D ports): if Mesa's renderer is a
   software one (RISC3D loaded but no GPU behind it), say so once in a Wimp error box with
   Continue and Quit (openQ4$TestNoGPU forces it, to test). openQ4$NoGPUWarn set skips it (scripted runs, or software by choice).
   Without RISC3D at all, !Run already stops with an error. Called by the SDL3 shim once the
   GL context exists (openQ4 calls GL through pointers, so a --wrap alone wouldn't see it). */
void riscos_check_renderer(void)
{
  static int checked;
  if (checked)
    return;
  checked = 1;
  const char *r = (const char *)__real_glGetString(0x1F01 /* GL_RENDERER */);
  if (!r || getenv("openQ4$NoGPUWarn"))
    return;
  if (!getenv("openQ4$TestNoGPU") && !strstr(r, "llvmpipe") && !strstr(r, "OffScreen") && !strstr(r, "softpipe") && !strstr(r, "swrast") &&
      !strstr(r, "Software") && !strstr(r, "software"))
    return;
  fprintf(stderr, "openQ4: software renderer (%s): asking whether to go on\n", r);
  static struct { int errnum; char text[252]; } err;
  snprintf(err.text, sizeof err.text,
           "No 3D acceleration was found: RISC3D is not working (OpenGL is '%.40s'). "
           "openQ4 can draw in software, but far too slowly to play. "
           "Install RISC3D (from PackMan) before use.", r);
  register int r0 __asm__("r0") = (int)&err;
  register int r1 __asm__("r1") = (1 << 8) | (2 << 9); /* new style, warning */
  register const char *r2 __asm__("r2") = "openQ4";
  register const char *r3 __asm__("r3") = "!openq4";
  register int r4 __asm__("r4") = 1;
  register const char *r5 __asm__("r5") = "Continue,Quit";
  __asm__ volatile("swi 0x600DF" /* XWimp_ReportError */
                   : "+r"(r0), "+r"(r1) : "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "r14", "cc", "memory");
  if (r1 == 4)
    exit(0);
}

/* A fatal error goes to stdout, which a player doesn't see: show it in a Wimp error box too
   (called from Sys_Error). Missing game data gets its own plain message; anything else shows its
   first paragraph. openQ4$NoErrorBox set skips the box (scripted test runs). */
void riscos_fatal_box(const char *text)
{
  if (!text || getenv("openQ4$NoErrorBox"))
    return;
  static struct { int errnum; char text[252]; } err;
  if (strstr(text, "media pk4 files are missing") || strstr(text, "must be installed in"))
    snprintf(err.text, sizeof err.text,
             "Quake 4's game data wasn't found. Copy the q4base folder from your own copy of "
             "Quake 4 (Steam or GOG) into !openQ4, or set openQ4$Base to the folder that holds "
             "it. See !Help.");
  else {
    const char *end = strstr(text, "\n\n");
    int n = end ? (int)(end - text) : (int)strlen(text);
    while (n > 0 && (text[n - 1] == '\n' || text[n - 1] == ' '))
      n--;
    const char *more = " (More in !openQ4.stdout.)";
    int room = (int)sizeof err.text - 1 - (int)strlen(more);
    if (n > room)
      n = room;
    snprintf(err.text, sizeof err.text, "%.*s%s", n, text, more);
  }
  for (char *c = err.text; *c; c++)
    if (*c == '\n' || *c == '\t')
      *c = ' ';
  register int r0 __asm__("r0") = (int)&err;
  register int r1 __asm__("r1") = (1 << 8) | (3 << 9); /* new style, error */
  register const char *r2 __asm__("r2") = "openQ4";
  register const char *r3 __asm__("r3") = "!openq4";
  register int r4 __asm__("r4") = 1;
  register const char *r5 __asm__("r5") = "Quit";
  __asm__ volatile("swi 0x600DF" /* XWimp_ReportError */
                   : "+r"(r0), "+r"(r1) : "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "r14", "cc", "memory");
}

const unsigned char *__wrap_glGetString(GLenum_ name)
{
  static char *filtered;
  const unsigned char *s = __real_glGetString(name);
  if (name != 0x1F03 /* GL_EXTENSIONS */ || !s)
    return s;
  if (!filtered) {
    /* UnixLib's getenv frees the last $-variable's value on the next call: copy the first */
    const char *hide_env = getenv("openQ4$GLHide");
    char *hide = hide_env ? strdup(hide_env) : NULL;
    const char *mode = getenv("openQ4$GLExt");
    const int only_romac = !(mode && strcmp(mode, "all") == 0);
    size_t len = strlen((const char *)s);
    fprintf(stderr, "openQ4: GL_EXTENSIONS %s\n", s);
    filtered = malloc(len + 1);
    if (!filtered) {
      free(hide);
      return s;
    }
    char *out = filtered;
    const char *p = (const char *)s;
    while (*p) {
      while (*p == ' ') p++;
      const char *e = p;
      while (*e && *e != ' ') e++;
      if (e > p) {
        int hidden = hide && riscos_listed(hide, p, e - p);
        if (only_romac && !riscos_listed(riscos_romac_extensions, p, e - p))
          hidden = 1;
        if (!hidden) {
          if (out != filtered) *out++ = ' ';
          memcpy(out, p, e - p);
          out += e - p;
        }
      }
      p = e;
    }
    *out = 0;
    if (hide || only_romac)
      fprintf(stderr, "openQ4: GL_EXTENSIONS shown %s\n", filtered);
    free(hide);
  }
  return (const unsigned char *)filtered;
}

/* Diagnostics: with openQ4$BigAllocs set, log allocations of 4 MB or more with their caller
   (linked with --wrap=malloc,calloc,realloc). */
extern void *__real_malloc(size_t);
extern void *__real_calloc(size_t, size_t);
extern void *__real_realloc(void *, size_t);
static int riscos_big_allocs = -1;
static void riscos_log_alloc(const char *what, size_t size, void *caller)
{
  if (riscos_big_allocs < 0)
    riscos_big_allocs = getenv("openQ4$BigAllocs") != NULL;
  if (riscos_big_allocs) {
    char line[96];
    int n = snprintf(line, sizeof line, "openQ4: %s %u KB from &%X\n", what, (unsigned)(size >> 10),
                     (unsigned)caller);
    write(2, line, n);
  }
}
void *__wrap_malloc(size_t size)
{
  if (size >= (4u << 20)) riscos_log_alloc("malloc", size, __builtin_return_address(0));
  return __real_malloc(size);
}
void *__wrap_calloc(size_t n, size_t size)
{
  if (n * size >= (4u << 20)) riscos_log_alloc("calloc", n * size, __builtin_return_address(0));
  return __real_calloc(n, size);
}
void *__wrap_realloc(void *p, size_t size)
{
  if (size >= (4u << 20)) riscos_log_alloc("realloc", size, __builtin_return_address(0));
  return __real_realloc(p, size);
}
extern void *__real__Znwj(size_t);
extern void *__real__Znaj(size_t);
void *__wrap__Znwj(size_t size)
{
  if (size >= (4u << 20)) riscos_log_alloc("new", size, __builtin_return_address(0));
  return __real__Znwj(size);
}
void *__wrap__Znaj(size_t size)
{
  if (size >= (4u << 20)) riscos_log_alloc("new[]", size, __builtin_return_address(0));
  return __real__Znaj(size);
}

/* Read buffers. UnixLib 5.0.3.13 and later (its P34) gives file streams 64 KB buffers and fills
   the whole buffer on a small fread. openQ4 reads its paks in 4 KB blocks at scattered places,
   seeking before each, so every block read 64 KB from the SD card: loading the bigfight save
   on a Pi 4 took 112 s against 85 s with 4 KB buffers (98 s in 0.1.41). Streams opened for
   reading only get BUFSIZ (4 KB) buffers again; written files keep the larger ones. Set
   UnixLib$StdioBuf to choose a size yourself, or openQ4$ReadBuf 0 to leave UnixLib's. */
extern FILE *__real_fopen(const char *, const char *);
extern FILE *__real_fopen64(const char *, const char *);
static int riscos_readbuf_size(void)
{
  static int size = -1;
  if (size < 0) {
    const char *off = getenv("openQ4$ReadBuf");
    const char *own = getenv("UnixLib$StdioBuf");
    size = (off && off[0] == '0') || (own && *own) ? 0 : BUFSIZ;
  }
  return size;
}
static FILE *riscos_readbuf(FILE *f, const char *mode)
{
  /* _IONBF first: UnixLib's setvbuf(_IOFBF) mallocs a new buffer without freeing the old one,
     so without it each open leaked 64 KB and a Pi ran out of heap on the 4th map (0.1.42). */
  if (f && mode && mode[0] == 'r' && !strchr(mode, '+') && riscos_readbuf_size() > 0) {
    setvbuf(f, NULL, _IONBF, 0);
    setvbuf(f, NULL, _IOFBF, (size_t)riscos_readbuf_size());
  }
  return f;
}
FILE *__wrap_fopen(const char *name, const char *mode)
{
  return riscos_readbuf(__real_fopen(name, mode), mode);
}
FILE *__wrap_fopen64(const char *name, const char *mode)
{
  return riscos_readbuf(__real_fopen64(name, mode), mode);
}

/* Profiling (after riscos-flycast's rocheck.cpp): with openQ4$Profile set to a file name, sample
   the interrupted PC and R12 at each of UnixLib's scheduler callbacks (about 30 a second) into a
   ring of the last 2048 samples (about 68 s), written at exit as little-endian (R12, PC) word pairs (R12 names the SWI
   when PC is in UnixLib's swi_call). The stub
   goes in front of UnixLib's CallBack handler and passes on to it. */
#define RISCOS_PROF_PAIRS 2048
struct riscos_prof_block { unsigned old_handler, old_r12, buffer, ring, count, mask; };
static struct riscos_prof_block riscos_prof;
static unsigned riscos_prof_ring[RISCOS_PROF_PAIRS * 2];
static const char *riscos_prof_path;
extern void riscos_prof_stub(void);
__asm__(
  "  .text\n"
  "  .arm\n"
  "  .align 2\n"
  "  .global riscos_prof_stub\n"
  "riscos_prof_stub:\n"
  "  ldr r0, [r12, #8]\n"     /* the register buffer */
  "  ldr r1, [r0, #60]\n"     /* its PC */
  "  ldr r0, [r0, #48]\n"     /* and R12 (in UnixLib's swi_call, the SWI number) */
  "  ldr r2, [r12, #16]\n"
  "  ldr r3, [r12, #20]\n"
  "  and r3, r2, r3\n"
  "  add r2, r2, #1\n"
  "  str r2, [r12, #16]\n"
  "  ldr r2, [r12, #12]\n"
  "  add r3, r2, r3, lsl #3\n"
  "  stmia r3, {r0, r1}\n"
  "  ldr r0, [r12, #0]\n"
  "  ldr r12, [r12, #4]\n"
  "  bx r0\n");

static void riscos_change_callback(unsigned handler, unsigned r12, unsigned buffer,
                                   unsigned *old_handler, unsigned *old_r12, unsigned *old_buffer)
{
  register unsigned r0 __asm__("r0") = 7;
  register unsigned r1 __asm__("r1") = handler;
  register unsigned r2 __asm__("r2") = r12;
  register unsigned r3 __asm__("r3") = buffer;
  __asm__ volatile("swi 0x20040" : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3) : : "r14", "cc", "memory");
  if (old_handler) *old_handler = r1;
  if (old_r12) *old_r12 = r2;
  if (old_buffer) *old_buffer = r3;
}

static int riscos_prof_frozen;
/* Stop sampling but keep the samples for exit (called when benchmarkViewSweep ends, so the ring
   holds the pan, not the shutdown after it) */
void riscos_prof_freeze(void)
{
  if (!riscos_prof_path || riscos_prof_frozen)
    return;
  riscos_change_callback(riscos_prof.old_handler, riscos_prof.old_r12, riscos_prof.buffer, 0, 0, 0);
  riscos_prof_frozen = 1;
}

/* Starts the ring again (the main menu is up), so it holds what follows rather than the load. */
void riscos_prof_restart(void)
{
  if (riscos_prof_path && !riscos_prof_frozen)
    riscos_prof.count = 0;
}

static void riscos_prof_stop(void)
{
  if (!riscos_prof_path)
    return;
  riscos_prof_freeze();
  unsigned count = riscos_prof.count, n = count < RISCOS_PROF_PAIRS ? count : RISCOS_PROF_PAIRS;
  FILE *f = fopen(riscos_prof_path, "wb");
  if (!f) {
    fprintf(stderr, "openQ4: can't write the profile to %s\n", riscos_prof_path);
    riscos_prof_path = NULL;
    return;
  }
  {
    for (unsigned k = count - n; k != count; k++)
      fwrite(&riscos_prof_ring[(k & (RISCOS_PROF_PAIRS - 1)) * 2], 8, 1, f);
    fclose(f);
  }
  /* Samples outside the program (Mesa and the other shared libraries of a mixed program): name
     each one's library, offset and nearest exported symbol, in <file>x (one line per sample). */
  {
    extern char __executable_start[], etext[];
    size_t len = strlen(riscos_prof_path);
    char *xpath = malloc(len + 2);
    FILE *x = xpath ? (memcpy(xpath, riscos_prof_path, len), xpath[len] = 'x', xpath[len + 1] = 0,
                       fopen(xpath, "w")) : NULL;
    if (x) {
      for (unsigned k = count - n; k != count; k++) {
        unsigned pc = riscos_prof_ring[(k & (RISCOS_PROF_PAIRS - 1)) * 2 + 1];
        Dl_info info;
        if (pc >= (unsigned)__executable_start && pc < (unsigned)etext)
          continue;
        if (dladdr((void *)pc, &info) && info.dli_fname)
          fprintf(x, "%08X %s +%X %s +%X\n", pc, info.dli_fname, pc - (unsigned)info.dli_fbase,
                  info.dli_sname ? info.dli_sname : "?",
                  info.dli_saddr ? pc - (unsigned)info.dli_saddr : 0);
        else
          fprintf(x, "%08X ?\n", pc);
      }
      fclose(x);
    }
    free(xpath);
  }
  fprintf(stderr, "openQ4: %u profile samples (of %u) written to %s\n", n, count, riscos_prof_path);
  riscos_prof_path = NULL;
}

static void riscos_prof_start(void)
{
  const char *path = getenv("openQ4$Profile");
  if (!path || !*path)
    return;
  /* Read the handler with all zeros, then install ours with UnixLib's buffer */
  riscos_change_callback(0, 0, 0, &riscos_prof.old_handler, &riscos_prof.old_r12, &riscos_prof.buffer);
  riscos_prof.ring = (unsigned)riscos_prof_ring;
  riscos_prof.count = 0;
  riscos_prof.mask = RISCOS_PROF_PAIRS - 1;
  riscos_change_callback((unsigned)riscos_prof_stub, (unsigned)&riscos_prof, riscos_prof.buffer, 0, 0, 0);
  riscos_prof_path = strdup(path);
  atexit(riscos_prof_stop);
  fprintf(stderr, "openQ4: profiling into %s\n", riscos_prof_path);
}

/* Start-up progress for !openQ4's Loading window (a BASIC task run by !Run, which starts the game):
   openQ4$Progress is "<percent> <next percent> <stage>", or "100 100 done" as SDL's video starts
   (the game's window, with its own loading screen, opens then). The stages are console lines; the
   percentages follow a Pi 4's timings: the program's own load, before main, about 1.5 s (the
   desktop is frozen then), the main stack's mapping about 5 s (polled), the file system from 30%. */
static int riscos_progress_done;

static void riscos_progress_set(int pct, int next, const char *text)
{
  char v[96];
  _kernel_swi_regs r;
  snprintf(v, sizeof v, "%d %d %s", pct, next, text);
  r.r[0] = (int)"openQ4$Progress"; r.r[1] = (int)v; r.r[2] = strlen(v); r.r[3] = 0; r.r[4] = 0;
  _kernel_swi(0x24 /* OS_SetVarVal */, &r, &r);
}

/* Until SDL starts (the sound system, just before the window), openQ4 is a Wimp task of its own,
   polling at most every 0.1 s from the console and the start-up hook, so the desktop and the
   Loading window keep running: before, the desktop froze for the whole start-up. */
static int riscos_progress_task, riscos_progress_task_over, riscos_progress_last;
static int riscos_progress_block[64];

void riscos_progress_wimp_end(void)
{
  _kernel_swi_regs r;
  if (riscos_progress_task) {
    r.r[0] = riscos_progress_task; r.r[1] = 0x4B534154;
    _kernel_swi(0x400DD /* Wimp_CloseDown */, &r, &r);
    riscos_progress_task = 0;
  }
  riscos_progress_task_over = 1;
  /* the game's window opens next, with its own loading screen: the Loading window closes */
  if (!riscos_progress_done) {
    riscos_progress_set(100, 100, "done");
    riscos_progress_done = 1;
  }
}

void riscos_progress_poll(void)
{
  _kernel_swi_regs r;
  if (riscos_progress_task_over || riscos_progress_done)
    return;
  _kernel_swi(0x42 /* OS_ReadMonotonicTime */, &r, &r);
  if (riscos_progress_task && r.r[0] - riscos_progress_last < 10)
    return;
  riscos_progress_last = r.r[0];
  if (!riscos_progress_task) {
    static const int messages[] = { 0 };   /* only Message_Quit, which always comes */
    const char *v = getenv("openQ4$Progress");
    if (!v || !*v) {                       /* not started by !Run: leave the desktop alone */
      riscos_progress_task_over = 1;
      return;
    }
    r.r[0] = 310; r.r[1] = 0x4B534154; r.r[2] = (int)"openQ4"; r.r[3] = (int)messages;
    if (_kernel_swi(0x400C0 /* Wimp_Initialise */, &r, &r) != NULL) {
      riscos_progress_task_over = 1;       /* in a TaskWindow, say */
      return;
    }
    riscos_progress_task = r.r[1];
  }
  r.r[0] = 0x1FFE;                          /* nulls and messages only: control comes straight back */
  r.r[1] = (int)riscos_progress_block;
  if (_kernel_swi(0x400C7 /* Wimp_Poll */, &r, &r) != NULL)
    return;
  if ((r.r[0] == 17 || r.r[0] == 18) && riscos_progress_block[4] == 0) {   /* Message_Quit */
    riscos_progress_wimp_end();
    exit(0);
  }
}

void riscos_progress_stage(int pct, int next, const char *text)
{
  if (!riscos_progress_done)
    riscos_progress_set(pct, next, text);
}

void riscos_progress_line(const char *line)
{
  riscos_progress_poll();
  static const struct { const char *match; int pct, next; const char *text; } stages[] = {
    { "Initializing File System",  30, 68, "Opening Quake 4's data" },
    { "file system initialized",   68, 96, "Reading definitions" },
    { "Initializing Sound System", 96, 99, "Starting sound" },
  };
  if (riscos_progress_done || !line || (line[0] != '-' && line[0] != 'f'))
    return;
  for (unsigned i = 0; i < sizeof stages / sizeof stages[0]; i++)
    if (strstr(line, stages[i].match)) {
      riscos_progress_set(stages[i].pct, stages[i].next, stages[i].text);
      return;
    }
}

__attribute__((constructor)) static void riscos_progress_start(void)
{
  const char *v = getenv("openQ4$Progress");   /* set by !Run, which started the Loading window */
  if (v && *v)
    riscos_progress_set(8, 10, "Starting openQ4");
  else
    riscos_progress_done = 1;
}


/* SD cards (or SDFS) on a Pi doze after about a second without a read: the next read then takes
   80-100 ms, 345 ms seen. During play that landed on the main thread at every streamed sound's
   start (voices, music, effects over ~6 s), every voice or lip-sync file loaded on demand, and so
   on, so the intro and fights stuttered. Called every frame: every 0.5 s it reads 512 bytes at a
   random place in a retail pak (missing FileCore's cache), which keeps the card awake for well under
   a millisecond. openQ4$DiscAwake 0: not. */
static int riscos_keepawake_handle = -1;
static void riscos_disc_keepawake_close(void)
{
  /* RISC OS leaves a file a program opened with OS_Find open after it quits */
  _kernel_swi_regs r;
  if (riscos_keepawake_handle > 0) {
    r.r[0] = 0; r.r[1] = riscos_keepawake_handle;
    _kernel_swi(0x0D /* OS_Find 0: close */, &r, &r);
  }
  riscos_keepawake_handle = 0;
}
void riscos_disc_keepawake(void)
{
  static int last, extent;
#define handle riscos_keepawake_handle
  static unsigned seed = 0x9E3779B9u;
  static char buf[512];
  _kernel_swi_regs r;
  if (handle == 0)
    return;
  _kernel_swi(0x42 /* OS_ReadMonotonicTime */, &r, &r);
  if (handle > 0 && r.r[0] - last < 50)
    return;
  last = r.r[0];
  if (handle < 0) {
    const char *v = getenv("openQ4$DiscAwake");
    handle = 0;
    if (v && *v == '0')
      return;
    r.r[0] = 0x4F;  /* open to read, no path variable, errors if missing or a directory */
    r.r[1] = (int)"<openQ4$Base>.q4base.pak001/pk4";
    if (_kernel_swi(0x0D /* OS_Find */, &r, &r) != NULL || r.r[0] == 0)
      return;
    handle = r.r[0];
    atexit(riscos_disc_keepawake_close);
    r.r[0] = 2; r.r[1] = handle;
    if (_kernel_swi(0x09 /* OS_Args 2: extent */, &r, &r) != NULL || r.r[2] < 4096) {
      r.r[0] = 0; r.r[1] = handle; _kernel_swi(0x0D, &r, &r);
      handle = 0;
      return;
    }
    extent = r.r[2];
  }
  seed = seed * 1103515245u + 12345u;
  r.r[0] = 3; r.r[1] = handle; r.r[2] = (int)buf; r.r[3] = sizeof buf;
  r.r[4] = (int)((seed >> 4) % (unsigned)(extent - sizeof buf)) & ~511;
  _kernel_swi(0x0C /* OS_GBPB 3: read at a given place */, &r, &r);
#undef handle
}

/* malloc's threshold for UnixLib's own mmap area (5.0.3.13 and later: blocks of 64 KB or more
   come from it). Kept at 64 MB, so blocks below that stay in the heap as under 5.0.3.12: the
   mmap area cost ~2 fps of RoMac's ~47 in q4bench, and nothing measurable on a Pi 4.
   openQ4$MMapThreshold <KB> sets it instead (64: UnixLib's own). */
#include <malloc.h>
__attribute__((constructor)) static void riscos_mmap_threshold(void)
{
  const char *v = getenv("openQ4$MMapThreshold");
  int kb = (v && *v) ? atoi(v) : 65536;
  if (kb > 0)
    mallopt(M_MMAP_THRESHOLD, kb * 1024);
}
