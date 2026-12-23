/* RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). */
/* SDL3 shim: the SDL 3 functions openQ4 calls, built on riscos-mesa's SDL 2 (its RISC OS
   desktop window, GL through EGL/OSMesa to RISC3D, and OpenAL's audio) through bridge.c.
   Windows, GL contexts, renderers, textures and surfaces are SDL 2's pointers. Display IDs
   are SDL 2 display indices + 1. Gamepads are SDL 2's game controllers (USB pads through
   riscos/riscospads); plain joysticks, sensors, processes, audio streams and Vulkan report
   "none"/fail. Memory the shim hands out is malloc'd, and SDL_free is free. */
#include <time.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <SDL3/SDL_openq4_native_fence.h>
#include <SDL3/SDL_openq4_text_provenance.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "s2bridge.h"

#define W2(w) ((void *)(w))

/* ---------------------------------------------------------------- memory, stdinc */
void SDL_free(void *p) { free(p); }
void *SDL_malloc(size_t n) { return malloc(n); }
void *SDL_calloc(size_t a, size_t b) { return calloc(a, b); }
void *SDL_realloc(void *p, size_t n) { return realloc(p, n); }
char *SDL_strdup(const char *s) { return s ? strdup(s) : NULL; }
size_t SDL_strlen(const char *s) { return strlen(s); }
float SDL_floorf(float x) { return floorf(x); }
size_t SDL_strlcpy(char *d, const char *s, size_t n)
{
  size_t l = strlen(s);
  if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; }
  return l;
}
int SDL_snprintf(char *b, size_t n, const char *f, ...) { va_list a; int r; va_start(a, f); r = vsnprintf(b, n, f, a); va_end(a); return r; }
int SDL_vsnprintf(char *b, size_t n, const char *f, va_list a) { return vsnprintf(b, n, f, a); }
int SDL_strcmp(const char *a, const char *b) { return strcmp(a, b); }
int SDL_strncmp(const char *a, const char *b, size_t n) { return strncmp(a, b, n); }
int SDL_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
int SDL_memcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
const char *SDL_getenv(const char *n) { return getenv(n); }

Uint32 SDL_StepUTF8(const char **pstr, size_t *pslen)
{
  const unsigned char *s = (const unsigned char *)*pstr;
  size_t left = pslen ? *pslen : 4;
  Uint32 c; int n, i;
  if (left == 0 || *s == 0) return 0;
  if (s[0] < 0x80) { c = s[0]; n = 1; }
  else if ((s[0] & 0xE0) == 0xC0) { c = s[0] & 0x1F; n = 2; }
  else if ((s[0] & 0xF0) == 0xE0) { c = s[0] & 0x0F; n = 3; }
  else if ((s[0] & 0xF8) == 0xF0) { c = s[0] & 0x07; n = 4; }
  else { c = 0xFFFD; n = 1; goto done; }
  if ((size_t)n > left) { c = 0xFFFD; n = 1; goto done; }
  for (i = 1; i < n; i++) {
    if ((s[i] & 0xC0) != 0x80) { c = 0xFFFD; n = i; goto done; }
    c = (c << 6) | (s[i] & 0x3F);
  }
done:
  *pstr += n;
  if (pslen) *pslen -= n;
  return c;
}

/* ---------------------------------------------------------------- errors, hints, init */
bool SDL_SetError(const char *fmt, ...)
{
  char b[512]; va_list a;
  va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
  s2_set_error(b);
  return false;
}
const char *SDL_GetError(void) { return s2_get_error(); }
bool SDL_ClearError(void) { s2_clear_error(); return true; }
bool SDL_OutOfMemory(void) { return SDL_SetError("Out of memory"); }

bool SDL_SetHintWithPriority(const char *n, const char *v, SDL_HintPriority p) { return s2_set_hint(n, v, (int)p) != 0; }
bool SDL_SetHint(const char *n, const char *v) { return s2_set_hint(n, v, 1) != 0; }
const char *SDL_GetHint(const char *n) { return s2_get_hint(n); }
bool SDL_GetHintBoolean(const char *n, bool d)
{
  const char *v = s2_get_hint(n);
  if (!v || !*v) return d;
  return !(*v == '0' || strcasecmp(v, "false") == 0);
}

static pthread_t main_thread;
__attribute__((constructor)) static void shim_record_main(void) { main_thread = pthread_self(); }
bool SDL_IsMainThread(void) { return pthread_equal(pthread_self(), main_thread) != 0; }

/* Joysticks and gamepads are SDL 2's (game pads through riscos/riscospads); haptic and sensor
   subsystems are reported as started but empty. SDL 3's init flags are SDL 2's values. */
#define S2_FLAGS (SDL_INIT_AUDIO | SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)
static SDL_InitFlags fake_init;
bool SDL_Init(SDL_InitFlags f) { return SDL_InitSubSystem(f); }
/* openQ4 is a Wimp task of its own during start-up (riscos_runtime.c) and hands that over
   before SDL's video starts its own (SDL's events start earlier, without one); weak, so other programs using the shim link without it */
extern void riscos_progress_wimp_end(void) __attribute__((weak));
bool SDL_InitSubSystem(SDL_InitFlags f)
{
  fake_init |= f & ~S2_FLAGS;
  if (f & S2_FLAGS) {
    if ((f & SDL_INIT_VIDEO) && riscos_progress_wimp_end) riscos_progress_wimp_end();
    if (s2_was_init(0) == 0) { if (s2_init(0) != 0) return false; }
    return s2_init_sub(f & S2_FLAGS) == 0;
  }
  return true;
}
void SDL_QuitSubSystem(SDL_InitFlags f) { fake_init &= ~f; if (f & S2_FLAGS) s2_quit_sub(f & S2_FLAGS); }
SDL_InitFlags SDL_WasInit(SDL_InitFlags f)
{
  SDL_InitFlags have = (s2_was_init(S2_FLAGS) & S2_FLAGS) | fake_init;
  return f ? (have & f) : have;
}
void SDL_Quit(void) { fake_init = 0; s2_quit(); }

bool SDL_SetAppMetadata(const char *name, const char *version, const char *id)
{
  (void)id;
  if (version && !s2_get_hint("SDL_RISCOS_APP_VERSION")) s2_set_hint("SDL_RISCOS_APP_VERSION", version, 0);
  if (name && !s2_get_hint("SDL_RISCOS_APP_PURPOSE")) s2_set_hint("SDL_RISCOS_APP_PURPOSE", name, 0);
  return true;
}

/* ---------------------------------------------------------------- time, system */
Uint64 SDL_GetTicks(void) { return s2_ticks_ms(); }
Uint64 SDL_GetTicksNS(void)
{
  static Uint64 base;
  Uint64 c = s2_perf_counter(), f = s2_perf_freq();
  if (!base) base = c;
  c -= base;
  return f ? (Uint64)((c / f) * 1000000000ull + ((c % f) * 1000000000ull) / f) : s2_ticks_ms() * 1000000ull;
}
void SDL_Delay(Uint32 ms) { s2_delay(ms); }
void SDL_DelayNS(Uint64 ns) { s2_delay((Uint32)((ns + 999999) / 1000000)); }
void SDL_DelayPrecise(Uint64 ns) { SDL_DelayNS(ns); }
Uint64 SDL_GetPerformanceCounter(void) { return s2_perf_counter(); }
Uint64 SDL_GetPerformanceFrequency(void) { return s2_perf_freq(); }

#ifdef __riscos__
#include <kernel.h>
#endif
int SDL_GetSystemRAM(void)
{
#ifdef __riscos__
  /* OS_ReadMemMapInfo: page size in R0, page count in R1. */
  _kernel_swi_regs r;
  if (!_kernel_swi(0x51, &r, &r) && r.r[0] > 0 && r.r[1] > 0)
    return (int)(((long long)r.r[0] * r.r[1]) >> 20);
#endif
  return s2_system_ram_mb();
}
int SDL_GetNumLogicalCPUCores(void) { return 1; }
int SDL_GetCPUCount(void) { return 1; }

SDL_Locale **SDL_GetPreferredLocales(int *count)
{
  /* One locale, English, in a single allocation as SDL 3 does. */
  SDL_Locale **a = calloc(1, 2 * sizeof(SDL_Locale *) + sizeof(SDL_Locale) + 4);
  SDL_Locale *l;
  char *s;
  if (!a) { if (count) *count = 0; return NULL; }
  l = (SDL_Locale *)(a + 2);
  s = (char *)(l + 1);
  strcpy(s, "en");
  l->language = s; l->country = NULL;
  a[0] = l; a[1] = NULL;
  if (count) *count = 1;
  return a;
}

/* ---------------------------------------------------------------- atomics */
int SDL_GetAtomicInt(SDL_AtomicInt *a) { return __atomic_load_n(&a->value, __ATOMIC_SEQ_CST); }
int SDL_SetAtomicInt(SDL_AtomicInt *a, int v) { return __atomic_exchange_n(&a->value, v, __ATOMIC_SEQ_CST); }
int SDL_AddAtomicInt(SDL_AtomicInt *a, int v) { return __atomic_fetch_add(&a->value, v, __ATOMIC_SEQ_CST); }
bool SDL_CompareAndSwapAtomicInt(SDL_AtomicInt *a, int o, int n) { return __atomic_compare_exchange_n(&a->value, &o, n, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }

/* ---------------------------------------------------------------- properties */
typedef struct prop { char *name; SDL_PropertyType type; union { void *p; char *s; Sint64 n; float f; bool b; } v; struct prop *next; } prop;
typedef struct propset { SDL_PropertiesID id; prop *head; struct propset *next; } propset;
static propset *propsets;
static SDL_PropertiesID next_props = 1;
static pthread_mutex_t prop_lock = PTHREAD_MUTEX_INITIALIZER;

SDL_PropertiesID SDL_CreateProperties(void)
{
  propset *s = calloc(1, sizeof *s);
  if (!s) return 0;
  pthread_mutex_lock(&prop_lock);
  s->id = next_props++; s->next = propsets; propsets = s;
  pthread_mutex_unlock(&prop_lock);
  return s->id;
}
static propset *find_set(SDL_PropertiesID id) { propset *s; for (s = propsets; s; s = s->next) if (s->id == id) return s; return NULL; }
static prop *find_prop(SDL_PropertiesID id, const char *name, int make)
{
  propset *s = find_set(id); prop *p;
  if (!s || !name) return NULL;
  for (p = s->head; p; p = p->next) if (strcmp(p->name, name) == 0) return p;
  if (!make) return NULL;
  p = calloc(1, sizeof *p);
  if (!p) return NULL;
  p->name = strdup(name); p->next = s->head; s->head = p;
  return p;
}
static void clear_prop(prop *p) { if (p->type == SDL_PROPERTY_TYPE_STRING) free(p->v.s); p->type = SDL_PROPERTY_TYPE_INVALID; }
void SDL_DestroyProperties(SDL_PropertiesID id)
{
  propset **pp, *s; prop *p, *n;
  pthread_mutex_lock(&prop_lock);
  for (pp = &propsets; (s = *pp) != NULL; pp = &s->next) {
    if (s->id != id) continue;
    *pp = s->next;
    for (p = s->head; p; p = n) { n = p->next; clear_prop(p); free(p->name); free(p); }
    free(s);
    break;
  }
  pthread_mutex_unlock(&prop_lock);
}
#define SETPROP(T, field, val) do { prop *p; pthread_mutex_lock(&prop_lock); p = find_prop(id, name, 1); \
  if (p) { clear_prop(p); p->type = T; p->v.field = val; } pthread_mutex_unlock(&prop_lock); return p != NULL; } while (0)
bool SDL_SetPointerProperty(SDL_PropertiesID id, const char *name, void *v) { SETPROP(SDL_PROPERTY_TYPE_POINTER, p, v); }
bool SDL_SetStringProperty(SDL_PropertiesID id, const char *name, const char *v) { SETPROP(SDL_PROPERTY_TYPE_STRING, s, v ? strdup(v) : NULL); }
bool SDL_SetNumberProperty(SDL_PropertiesID id, const char *name, Sint64 v) { SETPROP(SDL_PROPERTY_TYPE_NUMBER, n, v); }
bool SDL_SetFloatProperty(SDL_PropertiesID id, const char *name, float v) { SETPROP(SDL_PROPERTY_TYPE_FLOAT, f, v); }
bool SDL_SetBooleanProperty(SDL_PropertiesID id, const char *name, bool v) { SETPROP(SDL_PROPERTY_TYPE_BOOLEAN, b, v); }
#define GETPROP(T, field, d) do { prop *p; void *r; (void)r; pthread_mutex_lock(&prop_lock); p = find_prop(id, name, 0); \
  if (p && p->type == T) { __typeof__(d) v = p->v.field; pthread_mutex_unlock(&prop_lock); return v; } \
  pthread_mutex_unlock(&prop_lock); return d; } while (0)
void *SDL_GetPointerProperty(SDL_PropertiesID id, const char *name, void *d) { GETPROP(SDL_PROPERTY_TYPE_POINTER, p, d); }
const char *SDL_GetStringProperty(SDL_PropertiesID id, const char *name, const char *d) { GETPROP(SDL_PROPERTY_TYPE_STRING, s, d); }
Sint64 SDL_GetNumberProperty(SDL_PropertiesID id, const char *name, Sint64 d) { GETPROP(SDL_PROPERTY_TYPE_NUMBER, n, d); }
float SDL_GetFloatProperty(SDL_PropertiesID id, const char *name, float d) { GETPROP(SDL_PROPERTY_TYPE_FLOAT, f, d); }
bool SDL_GetBooleanProperty(SDL_PropertiesID id, const char *name, bool d) { GETPROP(SDL_PROPERTY_TYPE_BOOLEAN, b, d); }

/* ---------------------------------------------------------------- windows */
/* Per-window state SDL 2 doesn't keep: properties and the fullscreen mode. */
typedef struct winfo { void *w; SDL_PropertiesID props; int has_mode; SDL_DisplayMode mode; struct winfo *next; } winfo;
static winfo *winfos;
static winfo *wi(SDL_Window *w, int make)
{
  winfo *i;
  for (i = winfos; i; i = i->next) if (i->w == (void *)w) return i;
  if (!make || !w) return NULL;
  i = calloc(1, sizeof *i);
  if (!i) return NULL;
  i->w = w; i->next = winfos; winfos = i;
  return i;
}

static Uint32 flags3to2(SDL_WindowFlags f)
{
  Uint32 o = 0;
  if (f & SDL_WINDOW_FULLSCREEN) o |= 0x1001;      /* SDL_WINDOW_FULLSCREEN_DESKTOP */
  if (f & SDL_WINDOW_OPENGL) o |= 0x2;
  o |= (f & SDL_WINDOW_HIDDEN) ? 0x8 : 0x4;        /* HIDDEN : SHOWN */
  if (f & SDL_WINDOW_BORDERLESS) o |= 0x10;
  if (f & SDL_WINDOW_RESIZABLE) o |= 0x20;
  if (f & SDL_WINDOW_MINIMIZED) o |= 0x40;
  if (f & SDL_WINDOW_MAXIMIZED) o |= 0x80;
  if (f & SDL_WINDOW_MOUSE_GRABBED) o |= 0x100;
  if (f & SDL_WINDOW_HIGH_PIXEL_DENSITY) o |= 0x2000;
  if (f & SDL_WINDOW_ALWAYS_ON_TOP) o |= 0x8000;
  return o;
}
static SDL_WindowFlags flags2to3(Uint32 f)
{
  SDL_WindowFlags o = 0;
  if (f & 0x1) o |= SDL_WINDOW_FULLSCREEN;
  if (f & 0x2) o |= SDL_WINDOW_OPENGL;
  if ((f & 0x8) || !(f & 0x4)) o |= SDL_WINDOW_HIDDEN;
  if (f & 0x10) o |= SDL_WINDOW_BORDERLESS;
  if (f & 0x20) o |= SDL_WINDOW_RESIZABLE;
  if (f & 0x40) o |= SDL_WINDOW_MINIMIZED;
  if (f & 0x80) o |= SDL_WINDOW_MAXIMIZED;
  if (f & 0x100) o |= SDL_WINDOW_MOUSE_GRABBED;
  if (f & 0x200) o |= SDL_WINDOW_INPUT_FOCUS;
  if (f & 0x400) o |= SDL_WINDOW_MOUSE_FOCUS;
  if (f & 0x4000) o |= SDL_WINDOW_MOUSE_CAPTURE;
  if (f & 0x8000) o |= SDL_WINDOW_ALWAYS_ON_TOP;
  return o;
}
/* SDL 3 window positions name a display ID; SDL 2's name a display index. */
static int pos3to2(int p)
{
  if ((p & 0xFFFF0000) == 0x1FFF0000 || (p & 0xFFFF0000) == 0x2FFF0000) {
    int id = p & 0xFFFF;
    return (p & 0xFFFF0000) | (id > 0 ? id - 1 : 0);
  }
  return p;
}

SDL_Window *SDL_CreateWindow(const char *title, int w, int h, SDL_WindowFlags flags)
{
  void *win = s2_create_window(title ? title : "", 0x1FFF0000, 0x1FFF0000, w, h, flags3to2(flags));
  return (SDL_Window *)win;
}
SDL_Window *SDL_CreateWindowWithProperties(SDL_PropertiesID p)
{
  const char *t = SDL_GetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "");
  int w = (int)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, 640);
  int h = (int)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, 480);
  int x = (int)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_UNDEFINED);
  int y = (int)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_UNDEFINED);
  SDL_WindowFlags f = (SDL_WindowFlags)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, 0);
  if (SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_OPENGL_BOOLEAN, false)) f |= SDL_WINDOW_OPENGL;
  if (SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_HIDDEN_BOOLEAN, false)) f |= SDL_WINDOW_HIDDEN;
  if (SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, false)) f |= SDL_WINDOW_RESIZABLE;
  if (SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, false)) f |= SDL_WINDOW_BORDERLESS;
  if (SDL_GetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, false)) f |= SDL_WINDOW_FULLSCREEN;
  return (SDL_Window *)s2_create_window(t, pos3to2(x), pos3to2(y), w, h, flags3to2(f));
}
void SDL_DestroyWindow(SDL_Window *w)
{
  winfo **pp, *i;
  for (pp = &winfos; (i = *pp) != NULL; pp = &i->next)
    if (i->w == (void *)w) { *pp = i->next; if (i->props) SDL_DestroyProperties(i->props); free(i); break; }
  s2_destroy_window(W2(w));
}
SDL_WindowID SDL_GetWindowID(SDL_Window *w) { return w ? s2_window_id(W2(w)) : 0; }
SDL_Window *SDL_GetWindowFromID(SDL_WindowID id) { return (SDL_Window *)s2_window_from_id(id); }
SDL_WindowFlags SDL_GetWindowFlags(SDL_Window *w)
{
  SDL_WindowFlags f = flags2to3(s2_window_flags(W2(w)));
  if (s2_get_relative_mouse()) f |= SDL_WINDOW_MOUSE_RELATIVE_MODE;
  return f;
}
SDL_PropertiesID SDL_GetWindowProperties(SDL_Window *w)
{
  winfo *i = wi(w, 1);
  if (!i) return 0;
  if (!i->props) i->props = SDL_CreateProperties();
  return i->props;
}
bool SDL_ShowWindow(SDL_Window *w) { s2_show_window(W2(w)); return true; }
bool SDL_HideWindow(SDL_Window *w) { s2_hide_window(W2(w)); return true; }
bool SDL_RaiseWindow(SDL_Window *w) { s2_raise_window(W2(w)); return true; }
bool SDL_MinimizeWindow(SDL_Window *w) { s2_minimize_window(W2(w)); return true; }
bool SDL_MaximizeWindow(SDL_Window *w) { s2_maximize_window(W2(w)); return true; }
bool SDL_RestoreWindow(SDL_Window *w) { s2_restore_window(W2(w)); return true; }
bool SDL_SetWindowTitle(SDL_Window *w, const char *t) { s2_set_window_title(W2(w), t); return true; }
bool SDL_SetWindowSize(SDL_Window *w, int x, int y) { s2_set_window_size(W2(w), x, y); return true; }
bool SDL_GetWindowSize(SDL_Window *w, int *x, int *y) { int a = 0, b = 0; s2_get_window_size(W2(w), &a, &b); if (x) *x = a; if (y) *y = b; return true; }
bool SDL_GetWindowSizeInPixels(SDL_Window *w, int *x, int *y) { int a = 0, b = 0; s2_get_drawable_size(W2(w), &a, &b); if (x) *x = a; if (y) *y = b; return true; }
bool SDL_SetWindowPosition(SDL_Window *w, int x, int y) { s2_set_window_position(W2(w), pos3to2(x), pos3to2(y)); return true; }
bool SDL_GetWindowPosition(SDL_Window *w, int *x, int *y) { int a = 0, b = 0; s2_get_window_position(W2(w), &a, &b); if (x) *x = a; if (y) *y = b; return true; }
bool SDL_SetWindowMinimumSize(SDL_Window *w, int x, int y) { s2_set_window_min_size(W2(w), x, y); return true; }
bool SDL_SetWindowBordered(SDL_Window *w, bool on) { s2_set_window_bordered(W2(w), on); return true; }
bool SDL_SetWindowAspectRatio(SDL_Window *w, float a, float b) { (void)w; (void)a; (void)b; return true; }
bool SDL_GetWindowBordersSize(SDL_Window *w, int *t, int *l, int *b, int *r)
{
  int a = 0, c = 0, d = 0, e = 0;
  bool ok = s2_get_window_borders(W2(w), &a, &c, &d, &e) == 0;
  if (t) *t = a; if (l) *l = c; if (b) *b = d; if (r) *r = e;
  return ok;
}
bool SDL_GetWindowSafeArea(SDL_Window *w, SDL_Rect *r)
{
  if (r) { r->x = r->y = 0; SDL_GetWindowSize(w, &r->w, &r->h); }
  return true;
}
float SDL_GetWindowDisplayScale(SDL_Window *w) { (void)w; return 1.0f; }
float SDL_GetWindowPixelDensity(SDL_Window *w) { (void)w; return 1.0f; }
bool SDL_SyncWindow(SDL_Window *w) { (void)w; s2_pump_events(); return true; }
bool SDL_SetWindowMouseGrab(SDL_Window *w, bool on) { s2_set_window_grab(W2(w), on); return true; }
bool SDL_GetWindowMouseGrab(SDL_Window *w) { return s2_get_window_grab(W2(w)) != 0; }
bool SDL_SetWindowKeyboardGrab(SDL_Window *w, bool on) { (void)w; (void)on; return true; }
SDL_DisplayID SDL_GetDisplayForWindow(SDL_Window *w) { int i = s2_window_display_index(W2(w)); return i < 0 ? 1 : (SDL_DisplayID)(i + 1); }

bool SDL_SetWindowFullscreenMode(SDL_Window *w, const SDL_DisplayMode *m)
{
  winfo *i = wi(w, 1);
  s2_mode sm;
  if (!i) return false;
  if (m) {
    i->has_mode = 1; i->mode = *m;
    sm.format = m->format; sm.w = m->w; sm.h = m->h; sm.refresh = (int)(m->refresh_rate + 0.5f);
    return s2_set_window_display_mode(W2(w), &sm) == 0;
  }
  i->has_mode = 0;
  return true;
}
const SDL_DisplayMode *SDL_GetWindowFullscreenMode(SDL_Window *w) { winfo *i = wi(w, 0); return i && i->has_mode ? &i->mode : NULL; }
bool SDL_SetWindowFullscreen(SDL_Window *w, bool on)
{
  winfo *i = wi(w, 0);
  Uint32 f = 0;
  if (on) f = (i && i->has_mode) ? 0x1 : 0x1001;  /* real mode : FULLSCREEN_DESKTOP */
  return s2_set_window_fullscreen(W2(w), f) == 0;
}

/* ---------------------------------------------------------------- displays */
#define MAXDISP 8
static SDL_DisplayMode desk_modes[MAXDISP], cur_modes[MAXDISP];
static int disp_index(SDL_DisplayID id) { int i = (int)id - 1; return (i >= 0 && i < s2_num_displays() && i < MAXDISP) ? i : -1; }
static void fill_mode(SDL_DisplayMode *d, SDL_DisplayID id, const s2_mode *m)
{
  memset(d, 0, sizeof *d);
  d->displayID = id; d->format = (SDL_PixelFormat)m->format; d->w = m->w; d->h = m->h;
  d->pixel_density = 1.0f; d->refresh_rate = (float)m->refresh;
  d->refresh_rate_numerator = m->refresh; d->refresh_rate_denominator = m->refresh ? 1 : 0;
}
SDL_DisplayID *SDL_GetDisplays(int *count)
{
  int n = s2_num_displays(), i;
  SDL_DisplayID *a;
  if (n < 0) n = 0;
  if (n > MAXDISP) n = MAXDISP;
  a = malloc((n + 1) * sizeof *a);
  if (!a) { if (count) *count = 0; return NULL; }
  for (i = 0; i < n; i++) a[i] = (SDL_DisplayID)(i + 1);
  a[n] = 0;
  if (count) *count = n;
  return a;
}
SDL_DisplayID SDL_GetPrimaryDisplay(void) { return s2_num_displays() > 0 ? 1 : 0; }
const char *SDL_GetDisplayName(SDL_DisplayID id) { int i = disp_index(id); const char *n; if (i < 0) return NULL; n = s2_display_name(i); return n ? n : "RISC OS"; }
bool SDL_GetDisplayBounds(SDL_DisplayID id, SDL_Rect *r) { int i = disp_index(id); return i >= 0 && s2_display_bounds(i, &r->x, &r->y, &r->w, &r->h) == 0; }
bool SDL_GetDisplayUsableBounds(SDL_DisplayID id, SDL_Rect *r) { int i = disp_index(id); return i >= 0 && s2_display_usable_bounds(i, &r->x, &r->y, &r->w, &r->h) == 0; }
float SDL_GetDisplayContentScale(SDL_DisplayID id) { (void)id; return 1.0f; }
SDL_DisplayOrientation SDL_GetNaturalDisplayOrientation(SDL_DisplayID id) { (void)id; return SDL_ORIENTATION_LANDSCAPE; }
SDL_DisplayOrientation SDL_GetCurrentDisplayOrientation(SDL_DisplayID id) { (void)id; return SDL_ORIENTATION_LANDSCAPE; }
const SDL_DisplayMode *SDL_GetDesktopDisplayMode(SDL_DisplayID id)
{
  int i = disp_index(id); s2_mode m;
  if (i < 0 || s2_desktop_mode(i, &m) != 0) { SDL_SetError("Invalid display"); return NULL; }
  fill_mode(&desk_modes[i], id, &m);
  return &desk_modes[i];
}
const SDL_DisplayMode *SDL_GetCurrentDisplayMode(SDL_DisplayID id)
{
  int i = disp_index(id); s2_mode m;
  if (i < 0 || s2_current_mode(i, &m) != 0) { SDL_SetError("Invalid display"); return NULL; }
  fill_mode(&cur_modes[i], id, &m);
  return &cur_modes[i];
}
SDL_DisplayMode **SDL_GetFullscreenDisplayModes(SDL_DisplayID id, int *count)
{
  int i = disp_index(id), n, k, got = 0;
  SDL_DisplayMode **a, *m;
  if (count) *count = 0;
  if (i < 0) { SDL_SetError("Invalid display"); return NULL; }
  n = s2_num_display_modes(i);
  if (n < 0) n = 0;
  a = malloc((n + 1) * sizeof *a + n * sizeof *m);
  if (!a) return NULL;
  m = (SDL_DisplayMode *)(a + n + 1);
  for (k = 0; k < n; k++) {
    s2_mode sm;
    if (s2_display_mode(i, k, &sm) != 0) continue;
    fill_mode(&m[got], id, &sm);
    a[got] = &m[got];
    got++;
  }
  a[got] = NULL;
  if (count) *count = got;
  return a;
}
bool SDL_GetClosestFullscreenDisplayMode(SDL_DisplayID id, int w, int h, float refresh, bool hd, SDL_DisplayMode *out)
{
  int n = 0, k, best = -1; long bestd = 0;
  SDL_DisplayMode **a = SDL_GetFullscreenDisplayModes(id, &n);
  (void)hd;
  if (!a || n == 0) { free(a); return SDL_SetError("No fullscreen modes"); }
  for (k = 0; k < n; k++) {
    long d = labs((long)a[k]->w - w) + labs((long)a[k]->h - h);
    if (refresh > 0) d = d * 1000 + (long)fabsf(a[k]->refresh_rate - refresh);
    if (best < 0 || d < bestd) { best = k; bestd = d; }
  }
  *out = *a[best];
  free(a);
  return true;
}

const char *SDL_GetCurrentVideoDriver(void) { return s2_current_video_driver(); }
int SDL_GetNumVideoDrivers(void) { return s2_num_video_drivers(); }
const char *SDL_GetVideoDriver(int i) { return s2_video_driver(i); }
const char *SDL_GetCurrentAudioDriver(void) { return s2_current_audio_driver(); }

/* ---------------------------------------------------------------- GL */
static int glattr3to2(SDL_GLAttr a)
{
  /* SDL 3 dropped SDL 2's SDL_GL_CONTEXT_EGL (19), so everything from CONTEXT_FLAGS on is one more. */
  if (a == SDL_GL_EGL_PLATFORM) return -1;
  return (int)a < (int)SDL_GL_CONTEXT_FLAGS ? (int)a : (int)a + 1;
}
bool SDL_GL_SetAttribute(SDL_GLAttr a, int v) { int b = glattr3to2(a); return b < 0 ? true : s2_gl_set_attribute(b, v) == 0; }
bool SDL_GL_GetAttribute(SDL_GLAttr a, int *v) { int b = glattr3to2(a); if (b < 0) { *v = 0; return true; } return s2_gl_get_attribute(b, v) == 0; }
void SDL_GL_ResetAttributes(void) { s2_gl_reset_attributes(); }
extern void riscos_check_renderer(void); /* riscos/compat/riscos_runtime.c */
extern void riscos_mwc_gl_begin(void), riscos_mwc_gl_end(void); /* riscos/compat/riscos_mwc.c */
SDL_GLContext SDL_GL_CreateContext(SDL_Window *w)
{
  SDL_GLContext c;
  riscos_mwc_gl_begin();
  c = (SDL_GLContext)s2_gl_create_context(W2(w));
  riscos_mwc_gl_end();
  if (c)
    riscos_check_renderer();
  return c;
}
bool SDL_GL_MakeCurrent(SDL_Window *w, SDL_GLContext c) { return s2_gl_make_current(W2(w), (void *)c) == 0; }
bool SDL_GL_DestroyContext(SDL_GLContext c) { s2_gl_delete_context((void *)c); return true; }
extern int riscos_gl_stats_on(void);
extern void riscos_gl_stats_swap(unsigned long long us);
extern void riscos_gl_swapped(void);
extern int riscos_clock_gettime(clockid_t clk, struct timespec *ts);
/* GL call statistics (riscos/compat/riscos_glstats.c, openQ4$GLStats): frames and swap time */
/* openQ4$EGLInterval set (!Run sets 0 on a Pi): EGL's swap interval, which SDL 2 sets to 1
   through the Pi's overlay. With 1, each eglSwapBuffers waited for the next vsync even at 25 fps
   (8 ms a frame on average). Applied every 64 swaps, as SDL sets it again on a new surface. */
extern void *eglGetCurrentDisplay(void);
extern unsigned eglSwapInterval(void *dpy, int interval);
static void egl_interval(void)
{
  static int want = -2;
  static unsigned n;
  if (want == -2) {
    const char *v = getenv("openQ4$EGLInterval");
    want = v && *v ? atoi(v) : -1;
  }
  if (want >= 0 && (n++ & 63) == 0)
    eglSwapInterval(eglGetCurrentDisplay(), want);
}
bool SDL_GL_SwapWindow(SDL_Window *w)
{
  riscos_gl_swapped();
  egl_interval();
  if (!riscos_gl_stats_on()) { s2_gl_swap(W2(w)); return true; }
  struct timespec a, b;
  riscos_clock_gettime(CLOCK_MONOTONIC, &a);
  s2_gl_swap(W2(w));
  riscos_clock_gettime(CLOCK_MONOTONIC, &b);
  riscos_gl_stats_swap((unsigned long long)(b.tv_sec - a.tv_sec) * 1000000u + (b.tv_nsec - a.tv_nsec) / 1000);
  return true;
}
bool SDL_GL_SetSwapInterval(int i) { return s2_gl_set_swap_interval(i) == 0; }
bool SDL_GL_GetSwapInterval(int *i) { if (i) *i = s2_gl_get_swap_interval(); return true; }
extern void *riscos_gl_hook(const char *name, void *real);
SDL_FunctionPointer SDL_GL_GetProcAddress(const char *n) { return (SDL_FunctionPointer)riscos_gl_hook(n, (void *)s2_gl_get_proc(n)); }
SDL_Window *SDL_GL_GetCurrentWindow(void) { return (SDL_Window *)s2_gl_current_window(); }
SDL_GLContext SDL_GL_GetCurrentContext(void) { return (SDL_GLContext)s2_gl_current_context(); }
bool SDL_GL_ExtensionSupported(const char *e)
{
  typedef const unsigned char *(*gs_t)(unsigned);
  gs_t gs = (gs_t)s2_gl_get_proc("glGetString");
  const char *x = gs ? (const char *)gs(0x1F03 /* GL_EXTENSIONS */) : NULL;
  size_t l = strlen(e);
  while (x && (x = strstr(x, e)) != NULL) { if (x[l] == ' ' || x[l] == 0) return true; x += l; }
  return false;
}

/* ---------------------------------------------------------------- events */
typedef struct watch { SDL_EventFilter f; void *u; struct watch *next; } watch;
static watch *watches;
bool SDL_AddEventWatch(SDL_EventFilter f, void *u) { watch *w = malloc(sizeof *w); if (!w) return false; w->f = f; w->u = u; w->next = watches; watches = w; return true; }
void SDL_RemoveEventWatch(SDL_EventFilter f, void *u)
{
  watch **pp, *w;
  for (pp = &watches; (w = *pp) != NULL; pp = &w->next) if (w->f == f && w->u == u) { *pp = w->next; free(w); return; }
}

/* Events pushed by the program come back first. Text pointers stay valid for a while (a ring). */
#define QMAX 256
static SDL_Event queue[QMAX];
static int qhead, qcount;
static char textring[32][64];
static int textnext;
static char *ring_text(const char *s) { char *d = textring[textnext++ & 31]; strncpy(d, s, 63); d[63] = 0; return d; }
static char *dropped;  /* the last dropped file's path, freed at the next poll */

bool SDL_PushEvent(SDL_Event *e)
{
  if (qcount >= QMAX) return SDL_SetError("Event queue is full");
  queue[(qhead + qcount++) % QMAX] = *e;
  return true;
}
void SDL_PumpEvents(void) { s2_pump_events(); }

static Uint32 win_event_type(int sub)
{
  switch (sub) {
  case S2_WIN_SHOWN: return SDL_EVENT_WINDOW_SHOWN;
  case S2_WIN_HIDDEN: return SDL_EVENT_WINDOW_HIDDEN;
  case S2_WIN_EXPOSED: return SDL_EVENT_WINDOW_EXPOSED;
  case S2_WIN_MOVED: return SDL_EVENT_WINDOW_MOVED;
  case S2_WIN_RESIZED: return SDL_EVENT_WINDOW_RESIZED;
  case S2_WIN_SIZE_CHANGED: return SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;
  case S2_WIN_MINIMIZED: return SDL_EVENT_WINDOW_MINIMIZED;
  case S2_WIN_MAXIMIZED: return SDL_EVENT_WINDOW_MAXIMIZED;
  case S2_WIN_RESTORED: return SDL_EVENT_WINDOW_RESTORED;
  case S2_WIN_ENTER: return SDL_EVENT_WINDOW_MOUSE_ENTER;
  case S2_WIN_LEAVE: return SDL_EVENT_WINDOW_MOUSE_LEAVE;
  case S2_WIN_FOCUS_GAINED: return SDL_EVENT_WINDOW_FOCUS_GAINED;
  case S2_WIN_FOCUS_LOST: return SDL_EVENT_WINDOW_FOCUS_LOST;
  case S2_WIN_CLOSE: return SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  case S2_WIN_DISPLAY_CHANGED: return SDL_EVENT_WINDOW_DISPLAY_CHANGED;
  default: return 0;
  }
}

static int translate(const s2_event *s, SDL_Event *e)
{
  memset(e, 0, sizeof *e);
  e->common.timestamp = (Uint64)s->timestamp_ms * 1000000ull;
  switch (s->kind) {
  case S2_EV_QUIT: e->type = SDL_EVENT_QUIT; return 1;
  case S2_EV_TERMINATING: e->type = SDL_EVENT_TERMINATING; return 1;
  case S2_EV_LOWMEM: e->type = SDL_EVENT_LOW_MEMORY; return 1;
  case S2_EV_KEY:
    e->type = s->down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e->key.windowID = s->window; e->key.scancode = (SDL_Scancode)s->scancode;
    e->key.key = (SDL_Keycode)s->key; e->key.mod = (SDL_Keymod)s->mod;
    e->key.raw = (Uint16)s->scancode; e->key.down = s->down; e->key.repeat = s->repeat;
    return 1;
  case S2_EV_TEXT:
    e->type = SDL_EVENT_TEXT_INPUT; e->text.windowID = s->window; e->text.text = ring_text(s->text);
    return 1;
  case S2_EV_EDIT:
    e->type = SDL_EVENT_TEXT_EDITING; e->edit.windowID = s->window; e->edit.text = ring_text(s->text);
    e->edit.start = s->edit_start; e->edit.length = s->edit_length;
    return 1;
  case S2_EV_MOTION:
    e->type = SDL_EVENT_MOUSE_MOTION; e->motion.windowID = s->window; e->motion.which = s->which;
    e->motion.state = s->state; e->motion.x = s->x; e->motion.y = s->y;
    e->motion.xrel = s->xrel; e->motion.yrel = s->yrel;
    return 1;
  case S2_EV_BUTTON:
    e->type = s->down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e->button.windowID = s->window; e->button.which = s->which; e->button.button = (Uint8)s->button;
    e->button.down = s->down; e->button.clicks = (Uint8)s->clicks; e->button.x = s->x; e->button.y = s->y;
    return 1;
  case S2_EV_WHEEL:
    e->type = SDL_EVENT_MOUSE_WHEEL; e->wheel.windowID = s->window; e->wheel.which = s->which;
    e->wheel.x = s->wx; e->wheel.y = s->wy; e->wheel.integer_x = s->ix; e->wheel.integer_y = s->iy;
    e->wheel.direction = s->flipped ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
    e->wheel.mouse_x = s->x; e->wheel.mouse_y = s->y;
    return 1;
  case S2_EV_WINDOW:
    e->type = win_event_type(s->sub);
    if (!e->type) return 0;
    e->window.windowID = s->window; e->window.data1 = s->data1; e->window.data2 = s->data2;
    return 1;
  case S2_EV_DROPFILE:
    free(dropped); dropped = s->file;
    e->type = SDL_EVENT_DROP_FILE; e->drop.windowID = s->window; e->drop.data = dropped;
    return 1;
  case S2_EV_PAD_ADDED: case S2_EV_PAD_REMOVED:
    e->type = s->kind == S2_EV_PAD_ADDED ? SDL_EVENT_GAMEPAD_ADDED : SDL_EVENT_GAMEPAD_REMOVED;
    e->gdevice.which = s->which;
    return 1;
  case S2_EV_PAD_BUTTON:
    if (s->button < 0 || s->button > SDL_GAMEPAD_BUTTON_MISC1) return 0;
    e->type = s->down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    e->gbutton.which = s->which; e->gbutton.button = (Uint8)s->button; e->gbutton.down = s->down;
    return 1;
  case S2_EV_PAD_AXIS:
    if (s->button < 0 || s->button >= SDL_GAMEPAD_AXIS_COUNT) return 0;
    e->type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
    e->gaxis.which = s->which; e->gaxis.axis = (Uint8)s->button; e->gaxis.value = (Sint16)s->data1;
    return 1;
  default: return 0;
  }
}

bool SDL_PollEvent(SDL_Event *out)
{
  SDL_Event e;
  s2_event s;
  if (qcount > 0) {
    e = queue[qhead]; qhead = (qhead + 1) % QMAX; qcount--;
    if (out) *out = e; else SDL_PushEvent(&e);
    return true;
  }
  for (;;) {
    watch *w;
    if (!s2_poll_event(&s)) return false;
    if (!translate(&s, &e)) continue;
    for (w = watches; w; w = w->next) w->f(w->u, &e);
    if (out) *out = e; else SDL_PushEvent(&e);
    return true;
  }
}
bool SDL_WaitEvent(SDL_Event *e) { while (!SDL_PollEvent(e)) s2_delay(1); return true; }

/* ---------------------------------------------------------------- mouse, keyboard */
SDL_MouseButtonFlags SDL_GetMouseState(float *x, float *y) { int a = 0, b = 0; Uint32 s = s2_mouse_state(&a, &b); if (x) *x = (float)a; if (y) *y = (float)b; return s; }
SDL_MouseButtonFlags SDL_GetRelativeMouseState(float *x, float *y) { int a = 0, b = 0; Uint32 s = s2_relative_mouse_state(&a, &b); if (x) *x = (float)a; if (y) *y = (float)b; return s; }
bool SDL_SetWindowRelativeMouseMode(SDL_Window *w, bool on) { (void)w; return s2_set_relative_mouse(on) == 0; }
bool SDL_GetWindowRelativeMouseMode(SDL_Window *w) { (void)w; return s2_get_relative_mouse() != 0; }
void SDL_WarpMouseInWindow(SDL_Window *w, float x, float y) { s2_warp_mouse(W2(w), (int)x, (int)y); }
bool SDL_ShowCursor(void) { s2_show_cursor(1); return true; }
bool SDL_HideCursor(void) { s2_show_cursor(0); return true; }
SDL_Keymod SDL_GetModState(void) { return (SDL_Keymod)s2_mod_state(); }
SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode sc, SDL_Keymod mod, bool key_event)
{
  SDL_Keycode k = (SDL_Keycode)s2_key_from_scancode((Uint32)sc);
  (void)key_event;
  if ((mod & SDL_KMOD_SHIFT) && k >= 'a' && k <= 'z') k -= 32;
  return k;
}
bool SDL_StartTextInput(SDL_Window *w) { (void)w; s2_start_text_input(); return true; }
bool SDL_StopTextInput(SDL_Window *w) { (void)w; s2_stop_text_input(); return true; }
bool SDL_ClearComposition(SDL_Window *w) { (void)w; return true; }
bool SDL_SetTextInputArea(SDL_Window *w, const SDL_Rect *r, int cursor) { (void)w; (void)cursor; if (r) s2_set_text_input_rect(r->x, r->y, r->w, r->h); return true; }
bool SDL_HasScreenKeyboardSupport(void) { return false; }
bool SDL_SetClipboardText(const char *t) { return s2_set_clipboard(t ? t : "") == 0; }
char *SDL_GetClipboardText(void) { char *t = s2_get_clipboard(); return t ? t : strdup(""); }

/* ---------------------------------------------------------------- filesystem */
const char *SDL_GetBasePath(void)
{
  static char *base;
  if (!base) {
    base = s2_base_path();
    if (!base) {
      char b[1024];
      if (getcwd(b, sizeof b - 1)) { strcat(b, "/"); base = strdup(b); }
    }
  }
  return base;
}
bool SDL_GetPathInfo(const char *path, SDL_PathInfo *info)
{
  struct stat st;
  if (info) memset(info, 0, sizeof *info);
  if (stat(path, &st) != 0) return SDL_SetError("Can't stat '%s': %s", path, strerror(errno));
  if (info) {
    info->type = S_ISDIR(st.st_mode) ? SDL_PATHTYPE_DIRECTORY : S_ISREG(st.st_mode) ? SDL_PATHTYPE_FILE : SDL_PATHTYPE_OTHER;
    info->size = (Uint64)st.st_size;
    info->modify_time = (SDL_Time)st.st_mtime * 1000000000ll;
    info->access_time = (SDL_Time)st.st_atime * 1000000000ll;
    info->create_time = (SDL_Time)st.st_ctime * 1000000000ll;
  }
  return true;
}
bool SDL_RenamePath(const char *a, const char *b)
{
  if (rename(a, b) == 0) return true;
  /* RISC OS won't rename over an existing file. */
  if (errno == EEXIST || access(b, F_OK) == 0) { remove(b); if (rename(a, b) == 0) return true; }
  return SDL_SetError("Can't rename '%s' to '%s': %s", a, b, strerror(errno));
}
bool SDL_RemovePath(const char *p)
{
  if (remove(p) == 0 || rmdir(p) == 0) return true;
  if (errno == ENOENT) return true;
  return SDL_SetError("Can't remove '%s': %s", p, strerror(errno));
}

/* ---------------------------------------------------------------- IO streams (only for processes: none) */
size_t SDL_ReadIO(SDL_IOStream *s, void *p, size_t n) { (void)s; (void)p; (void)n; SDL_SetError("No IO streams"); return 0; }
size_t SDL_WriteIO(SDL_IOStream *s, const void *p, size_t n) { (void)s; (void)p; (void)n; SDL_SetError("No IO streams"); return 0; }
bool SDL_CloseIO(SDL_IOStream *s) { (void)s; return true; }
bool SDL_FlushIO(SDL_IOStream *s) { (void)s; return true; }
SDL_IOStatus SDL_GetIOStatus(SDL_IOStream *s) { (void)s; return SDL_IO_STATUS_ERROR; }

/* ---------------------------------------------------------------- processes (none on RISC OS) */
SDL_Process *SDL_CreateProcess(const char *const *args, bool pipe) { (void)args; (void)pipe; SDL_SetError("Processes aren't supported on RISC OS"); return NULL; }
SDL_Process *SDL_CreateProcessWithProperties(SDL_PropertiesID p) { (void)p; SDL_SetError("Processes aren't supported on RISC OS"); return NULL; }
SDL_IOStream *SDL_GetProcessInput(SDL_Process *p) { (void)p; return NULL; }
SDL_IOStream *SDL_GetProcessOutput(SDL_Process *p) { (void)p; return NULL; }
bool SDL_KillProcess(SDL_Process *p, bool f) { (void)p; (void)f; return false; }
bool SDL_WaitProcess(SDL_Process *p, bool b, int *c) { (void)p; (void)b; if (c) *c = -1; return false; }
void SDL_DestroyProcess(SDL_Process *p) { (void)p; }

/* ---------------------------------------------------------------- audio streams (OpenAL plays the game's sound) */
SDL_AudioStream *SDL_OpenAudioDeviceStream(SDL_AudioDeviceID d, const SDL_AudioSpec *s, SDL_AudioStreamCallback cb, void *u) { (void)d; (void)s; (void)cb; (void)u; SDL_SetError("SDL audio streams aren't available"); return NULL; }
void SDL_DestroyAudioStream(SDL_AudioStream *s) { (void)s; }
bool SDL_ClearAudioStream(SDL_AudioStream *s) { (void)s; return false; }
bool SDL_LockAudioStream(SDL_AudioStream *s) { (void)s; return false; }
bool SDL_UnlockAudioStream(SDL_AudioStream *s) { (void)s; return false; }
bool SDL_ResumeAudioStreamDevice(SDL_AudioStream *s) { (void)s; return false; }
bool SDL_PutAudioStreamData(SDL_AudioStream *s, const void *b, int l) { (void)s; (void)b; (void)l; return false; }
int SDL_GetAudioStreamData(SDL_AudioStream *s, void *b, int l) { (void)s; (void)b; (void)l; return -1; }
int SDL_GetAudioStreamAvailable(SDL_AudioStream *s) { (void)s; return 0; }
int SDL_GetAudioStreamQueued(SDL_AudioStream *s) { (void)s; return 0; }
bool SDL_SetAudioStreamPutCallback(SDL_AudioStream *s, SDL_AudioStreamCallback cb, void *u) { (void)s; (void)cb; (void)u; return false; }

/* ---------------------------------------------------------------- renderer, surfaces, textures */
SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, const char *name) { return (SDL_Renderer *)s2_create_renderer(W2(w), name && strcmp(name, "software") == 0); }
void SDL_DestroyRenderer(SDL_Renderer *r) { s2_destroy_renderer(r); }
const char *SDL_GetRendererName(SDL_Renderer *r) { return s2_renderer_name(r); }
bool SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 a, Uint8 b, Uint8 c, Uint8 d) { return s2_set_draw_color(r, a, b, c, d) == 0; }
bool SDL_RenderClear(SDL_Renderer *r) { return s2_render_clear(r) == 0; }
bool SDL_RenderPresent(SDL_Renderer *r) { s2_render_present(r); return true; }
bool SDL_RenderRect(SDL_Renderer *r, const SDL_FRect *q) { float f[4]; if (q) { f[0] = q->x; f[1] = q->y; f[2] = q->w; f[3] = q->h; } return s2_render_rect(r, q ? f : NULL, 0) == 0; }
bool SDL_RenderFillRect(SDL_Renderer *r, const SDL_FRect *q) { float f[4]; if (q) { f[0] = q->x; f[1] = q->y; f[2] = q->w; f[3] = q->h; } return s2_render_rect(r, q ? f : NULL, 1) == 0; }
bool SDL_RenderTexture(SDL_Renderer *r, SDL_Texture *t, const SDL_FRect *s, const SDL_FRect *d)
{
  float a[4], b[4];
  if (s) { a[0] = s->x; a[1] = s->y; a[2] = s->w; a[3] = s->h; }
  if (d) { b[0] = d->x; b[1] = d->y; b[2] = d->w; b[3] = d->h; }
  return s2_render_copy(r, t, s ? a : NULL, d ? b : NULL) == 0;
}
bool SDL_SetRenderClipRect(SDL_Renderer *r, const SDL_Rect *q) { int f[4]; if (q) { f[0] = q->x; f[1] = q->y; f[2] = q->w; f[3] = q->h; } return s2_set_clip_rect(r, q ? f : NULL) == 0; }
bool SDL_SetRenderLogicalPresentation(SDL_Renderer *r, int w, int h, SDL_RendererLogicalPresentation m) { return s2_set_logical_size(r, m == SDL_LOGICAL_PRESENTATION_DISABLED ? 0 : w, m == SDL_LOGICAL_PRESENTATION_DISABLED ? 0 : h) == 0; }
bool SDL_RenderCoordinatesFromWindow(SDL_Renderer *r, float wx, float wy, float *x, float *y) { float a = wx, b = wy; s2_window_to_logical(r, (int)wx, (int)wy, &a, &b); if (x) *x = a; if (y) *y = b; return true; }
bool SDL_RenderDebugText(SDL_Renderer *r, float x, float y, const char *s) { (void)r; (void)x; (void)y; (void)s; return true; }
SDL_Surface *SDL_LoadBMP(const char *f) { return (SDL_Surface *)s2_load_bmp(f); }
void SDL_DestroySurface(SDL_Surface *s) { s2_free_surface(s); }
SDL_Texture *SDL_CreateTextureFromSurface(SDL_Renderer *r, SDL_Surface *s) { return (SDL_Texture *)s2_texture_from_surface(r, s); }
void SDL_DestroyTexture(SDL_Texture *t) { s2_destroy_texture(t); }
bool SDL_GetTextureSize(SDL_Texture *t, float *w, float *h) { int a = 0, b = 0; bool ok = s2_texture_size(t, &a, &b) == 0; if (w) *w = (float)a; if (h) *h = (float)b; return ok; }

/* ---------------------------------------------------------------- GUIDs */
void SDL_GUIDToString(SDL_GUID g, char *s, int n)
{
  static const char hex[] = "0123456789abcdef";
  int i;
  if (!s || n <= 0) return;
  for (i = 0; i < 16 && (i * 2 + 2) < n; i++) { s[i * 2] = hex[g.data[i] >> 4]; s[i * 2 + 1] = hex[g.data[i] & 15]; }
  s[i * 2] = 0;
}

/* ---------------------------------------------------------------- game pads: SDL 2's game controllers
   USBJoystick's pads, made SDL 2 game controllers by riscos/riscospads (in bridge.c). Every one is
   a gamepad; there are no plain joysticks. An SDL_Gamepad is ours, and doubles as its
   SDL_Joystick. No sensors, touchpads, rumble or lights. */
struct SDL_Gamepad { void *pad; SDL_JoystickID id; };
#define PAD_OF(j) ((struct SDL_Gamepad *)(j))
static SDL_JoystickID *pad_ids(int *count)
{
  uint32_t ids[16];
  int i, n = s2_pad_ids(ids, 16);
  SDL_JoystickID *a = calloc(n + 1, sizeof *a);
  if (a) for (i = 0; i < n; i++) a[i] = ids[i];
  if (count) *count = a ? n : 0;
  return a;
}
static SDL_GamepadType pad_type3(int t2)
{
  switch (t2) {   /* SDL 2's SDL_GameControllerType */
  case 1: return SDL_GAMEPAD_TYPE_XBOX360;
  case 2: return SDL_GAMEPAD_TYPE_XBOXONE;
  case 3: return SDL_GAMEPAD_TYPE_PS3;
  case 4: return SDL_GAMEPAD_TYPE_PS4;
  case 5: return SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO;
  case 7: return SDL_GAMEPAD_TYPE_PS5;
  case 11: return SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT;
  case 12: return SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT;
  case 13: return SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR;
  default: return SDL_GAMEPAD_TYPE_STANDARD;
  }
}
SDL_JoystickID *SDL_GetJoysticks(int *count) { return pad_ids(count); }
SDL_JoystickID *SDL_GetGamepads(int *count) { return pad_ids(count); }
bool SDL_IsGamepad(SDL_JoystickID id) { return s2_pad_name_for_id(id) != NULL; }
SDL_Joystick *SDL_OpenJoystick(SDL_JoystickID id) { (void)id; SDL_SetError("Only game pads here"); return NULL; }
SDL_Gamepad *SDL_OpenGamepad(SDL_JoystickID id)
{
  struct SDL_Gamepad *g;
  void *pad = s2_pad_open(id);
  if (!pad) { SDL_SetError("%s", s2_get_error()); return NULL; }
  g = calloc(1, sizeof *g);
  if (!g) { s2_pad_close(pad); SDL_OutOfMemory(); return NULL; }
  g->pad = pad; g->id = id;
  return g;
}
void SDL_CloseJoystick(SDL_Joystick *j) { SDL_CloseGamepad((SDL_Gamepad *)j); }
void SDL_CloseGamepad(SDL_Gamepad *g) { if (g) { s2_pad_close(g->pad); free(g); } }
bool SDL_JoystickConnected(SDL_Joystick *j) { return j && s2_pad_attached(PAD_OF(j)->pad); }
bool SDL_GamepadConnected(SDL_Gamepad *g) { return g && s2_pad_attached(g->pad); }
SDL_Joystick *SDL_GetGamepadJoystick(SDL_Gamepad *g) { return (SDL_Joystick *)g; }
SDL_PropertiesID SDL_GetGamepadProperties(SDL_Gamepad *g) { (void)g; return 0; }
const char *SDL_GetJoystickName(SDL_Joystick *j) { return j ? s2_pad_name(PAD_OF(j)->pad) : NULL; }
const char *SDL_GetJoystickNameForID(SDL_JoystickID id) { return s2_pad_name_for_id(id); }
const char *SDL_GetJoystickPath(SDL_Joystick *j) { (void)j; return NULL; }
const char *SDL_GetJoystickPathForID(SDL_JoystickID id) { (void)id; return NULL; }
const char *SDL_GetJoystickSerial(SDL_Joystick *j) { return j ? s2_pad_serial(PAD_OF(j)->pad) : NULL; }
SDL_GUID SDL_GetJoystickGUIDForID(SDL_JoystickID id) { SDL_GUID g; s2_pad_guid_for_id(id, g.data); return g; }
SDL_GUID SDL_GetJoystickGUID(SDL_Joystick *j) { SDL_GUID g; if (j) return SDL_GetJoystickGUIDForID(PAD_OF(j)->id); memset(&g, 0, sizeof g); return g; }
SDL_JoystickType SDL_GetJoystickType(SDL_Joystick *j) { return j ? SDL_JOYSTICK_TYPE_GAMEPAD : SDL_JOYSTICK_TYPE_UNKNOWN; }
SDL_JoystickType SDL_GetJoystickTypeForID(SDL_JoystickID id) { return SDL_IsGamepad(id) ? SDL_JOYSTICK_TYPE_GAMEPAD : SDL_JOYSTICK_TYPE_UNKNOWN; }
SDL_PowerState SDL_GetJoystickPowerInfo(SDL_Joystick *j, int *p) { (void)j; if (p) *p = -1; return SDL_POWERSTATE_UNKNOWN; }
int SDL_GetNumJoystickAxes(SDL_Joystick *j) { return j ? SDL_GAMEPAD_AXIS_COUNT : 0; }
int SDL_GetNumJoystickButtons(SDL_Joystick *j) { return j ? 15 : 0; }
int SDL_GetNumJoystickHats(SDL_Joystick *j) { (void)j; return 0; }
Sint16 SDL_GetJoystickAxis(SDL_Joystick *j, int a) { return j ? (Sint16)s2_pad_axis(PAD_OF(j)->pad, a) : 0; }
bool SDL_RumbleJoystick(SDL_Joystick *j, Uint16 a, Uint16 b, Uint32 c) { (void)j; (void)a; (void)b; (void)c; return false; }
void SDL_SetJoystickEventsEnabled(bool e) { (void)e; }
void SDL_SetGamepadEventsEnabled(bool e) { (void)e; }
SDL_JoystickID SDL_AttachVirtualJoystick(const SDL_VirtualJoystickDesc *d) { (void)d; SDL_SetError("No virtual joysticks"); return 0; }
bool SDL_DetachVirtualJoystick(SDL_JoystickID id) { (void)id; return false; }
bool SDL_SetJoystickVirtualAxis(SDL_Joystick *j, int a, Sint16 v) { (void)j; (void)a; (void)v; return false; }
bool SDL_SetJoystickVirtualButton(SDL_Joystick *j, int b, bool d) { (void)j; (void)b; (void)d; return false; }
bool SDL_SetJoystickVirtualHat(SDL_Joystick *j, int h, Uint8 v) { (void)j; (void)h; (void)v; return false; }
bool SDL_SetJoystickVirtualTouchpad(SDL_Joystick *j, int t, int f, bool d, float x, float y, float p) { (void)j; (void)t; (void)f; (void)d; (void)x; (void)y; (void)p; return false; }
bool SDL_SendJoystickVirtualSensorData(SDL_Joystick *j, SDL_SensorType t, Uint64 ts, const float *d, int n) { (void)j; (void)t; (void)ts; (void)d; (void)n; return false; }
const char *SDL_GetGamepadName(SDL_Gamepad *g) { return g ? s2_pad_name(g->pad) : NULL; }
const char *SDL_GetGamepadNameForID(SDL_JoystickID id) { return s2_pad_name_for_id(id); }
const char *SDL_GetGamepadPath(SDL_Gamepad *g) { (void)g; return NULL; }
const char *SDL_GetGamepadPathForID(SDL_JoystickID id) { (void)id; return NULL; }
const char *SDL_GetGamepadSerial(SDL_Gamepad *g) { return g ? s2_pad_serial(g->pad) : NULL; }
Uint64 SDL_GetGamepadSteamHandle(SDL_Gamepad *g) { (void)g; return 0; }
SDL_GamepadType SDL_GetGamepadType(SDL_Gamepad *g) { return g ? pad_type3(s2_pad_type(g->pad)) : SDL_GAMEPAD_TYPE_UNKNOWN; }
SDL_GamepadType SDL_GetGamepadTypeForID(SDL_JoystickID id) { return SDL_IsGamepad(id) ? pad_type3(s2_pad_type_for_id(id)) : SDL_GAMEPAD_TYPE_UNKNOWN; }
SDL_GamepadType SDL_GetRealGamepadType(SDL_Gamepad *g) { return SDL_GetGamepadType(g); }
SDL_GamepadType SDL_GetRealGamepadTypeForID(SDL_JoystickID id) { return SDL_GetGamepadTypeForID(id); }
const char *SDL_GetGamepadStringForType(SDL_GamepadType t)
{
  static const char *const names[] = { NULL, "standard", "xbox360", "xboxone", "ps3", "ps4", "ps5",
    "switchpro", "joyconleft", "joyconright", "joyconpair", "gamecube", "steam" };
  return t >= 0 && t < (int)(sizeof names / sizeof names[0]) ? names[t] : NULL;
}
SDL_PowerState SDL_GetGamepadPowerInfo(SDL_Gamepad *g, int *p) { (void)g; if (p) *p = -1; return SDL_POWERSTATE_UNKNOWN; }
Sint16 SDL_GetGamepadAxis(SDL_Gamepad *g, SDL_GamepadAxis a)
{
  return g && a >= 0 && a < SDL_GAMEPAD_AXIS_COUNT ? (Sint16)s2_pad_axis(g->pad, a) : 0;
}
bool SDL_GetGamepadButton(SDL_Gamepad *g, SDL_GamepadButton b)
{
  return g && b >= 0 && b <= SDL_GAMEPAD_BUTTON_MISC1 && s2_pad_button(g->pad, b);
}
/* the face buttons' names, as SDL 3 gives them for each kind of pad */
SDL_GamepadButtonLabel SDL_GetGamepadButtonLabel(SDL_Gamepad *g, SDL_GamepadButton b)
{
  static const SDL_GamepadButtonLabel
    xbox[4] = { SDL_GAMEPAD_BUTTON_LABEL_A, SDL_GAMEPAD_BUTTON_LABEL_B, SDL_GAMEPAD_BUTTON_LABEL_X, SDL_GAMEPAD_BUTTON_LABEL_Y },
    ps[4] = { SDL_GAMEPAD_BUTTON_LABEL_CROSS, SDL_GAMEPAD_BUTTON_LABEL_CIRCLE, SDL_GAMEPAD_BUTTON_LABEL_SQUARE, SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE },
    nintendo[4] = { SDL_GAMEPAD_BUTTON_LABEL_B, SDL_GAMEPAD_BUTTON_LABEL_A, SDL_GAMEPAD_BUTTON_LABEL_Y, SDL_GAMEPAD_BUTTON_LABEL_X };
  SDL_GamepadType t;
  if (!g || b < SDL_GAMEPAD_BUTTON_SOUTH || b > SDL_GAMEPAD_BUTTON_NORTH) return SDL_GAMEPAD_BUTTON_LABEL_UNKNOWN;
  t = SDL_GetGamepadType(g);
  if (t == SDL_GAMEPAD_TYPE_PS3 || t == SDL_GAMEPAD_TYPE_PS4 || t == SDL_GAMEPAD_TYPE_PS5) return ps[b];
  if (t >= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO && t <= SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR) return nintendo[b];
  return xbox[b];
}
int SDL_GetNumGamepadTouchpads(SDL_Gamepad *g) { (void)g; return 0; }
int SDL_GetNumGamepadTouchpadFingers(SDL_Gamepad *g, int t) { (void)g; (void)t; return 0; }
bool SDL_GamepadHasSensor(SDL_Gamepad *g, SDL_SensorType t) { (void)g; (void)t; return false; }
bool SDL_GamepadSensorEnabled(SDL_Gamepad *g, SDL_SensorType t) { (void)g; (void)t; return false; }
bool SDL_SetGamepadSensorEnabled(SDL_Gamepad *g, SDL_SensorType t, bool e) { (void)g; (void)t; (void)e; return false; }
float SDL_GetGamepadSensorDataRate(SDL_Gamepad *g, SDL_SensorType t) { (void)g; (void)t; return 0.0f; }
bool SDL_SetGamepadPlayerIndex(SDL_Gamepad *g, int i) { (void)g; (void)i; return false; }
bool SDL_SetGamepadLED(SDL_Gamepad *g, Uint8 r, Uint8 gr, Uint8 b) { (void)g; (void)r; (void)gr; (void)b; return false; }
bool SDL_RumbleGamepad(SDL_Gamepad *g, Uint16 a, Uint16 b, Uint32 c) { (void)g; (void)a; (void)b; (void)c; return false; }
bool SDL_RumbleGamepadTriggers(SDL_Gamepad *g, Uint16 a, Uint16 b, Uint32 c) { (void)g; (void)a; (void)b; (void)c; return false; }
bool SDL_SendGamepadEffect(SDL_Gamepad *g, const void *d, int n) { (void)g; (void)d; (void)n; return false; }

/* ---------------------------------------------------------------- Android, Vulkan: not here */
bool SDL_SendAndroidMessage(Uint32 c, int p) { (void)c; (void)p; return false; }
char const *const *SDL_Vulkan_GetInstanceExtensions(Uint32 *count) { if (count) *count = 0; SDL_SetError("No Vulkan"); return NULL; }
bool SDL_Vulkan_CreateSurface(SDL_Window *w, VkInstance i, const struct VkAllocationCallbacks *a, VkSurfaceKHR *s) { (void)w; (void)i; (void)a; (void)s; return SDL_SetError("No Vulkan"); }
bool SDL_Vulkan_LoadLibrary(const char *p) { (void)p; return SDL_SetError("No Vulkan"); }
void SDL_Vulkan_UnloadLibrary(void) { }

/* ---------------------------------------------------------------- openQ4's private Windows SDL extensions: absent */
int OQ4_WindowsNativeFencePoll(SDL_Event *e, OQ4_NativeQueueRecord *r) { (void)e; (void)r; return 0; }
bool OQ4_WindowsNativeFenceRegisterHooks(const OQ4_NativeCollectionHooks *h) { (void)h; return false; }
bool OQ4_WindowsNativeFenceMarkActivity(const OQ4_NativeCollectionContext *c) { (void)c; return false; }
bool OQ4_WindowsNativeFenceRunLifecycle(OQ4_NativeCollectionWork w, void *u) { (void)w; (void)u; return false; }
bool OQ4_WindowsNativeFenceEnable(bool e) { (void)e; return false; }
bool OQ4_WindowsNativeFenceRetire(void) { return false; }
bool OQ4_WindowsNativeFenceHealthy(void) { return false; }
Uint64 OQ4_WindowsNativeFenceQueueGeneration(void) { return 0; }
Uint32 OQ4_WindowsNativeFenceEventType(void) { return 0; }
bool OQ4_WindowsNativeFencePending(OQ4_NativeFence *o) { (void)o; return false; }
bool OQ4_WindowsNativeFenceCopy(const SDL_Event *m, OQ4_NativeFence *o) { (void)m; (void)o; return false; }
bool OQ4_WindowsNativeFenceAck(Uint64 d, Uint64 s) { (void)d; (void)s; return false; }
bool OQ4_WindowsTextEnable(bool e) { (void)e; return false; }
bool OQ4_WindowsTextReset(void) { return false; }
Uint32 OQ4_WindowsTextEventType(void) { return 0; }
bool OQ4_WindowsTextHealthy(void) { return false; }
bool OQ4_WindowsTextCopy(const SDL_Event *m, OQ4_TextRecord *r, char *t, size_t n) { (void)m; (void)r; (void)t; (void)n; return false; }
bool OQ4_WindowsTextRelease(const SDL_Event *m) { (void)m; return false; }
Uint32 OQ4_WindowsTextAssociation(const SDL_Event *e) { (void)e; return 0; }
