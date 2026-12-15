/* RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). */
/* The SDL 2 side of the SDL3 shim: compiled with SDL 2's headers, so each SDL_x here is SDL 2's,
   in the shared libSDL2-2.0.so.0 from !MesaLibs. See s2bridge.h. */
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdlib.h>
#include <string.h>
#include "s2bridge.h"
#include "riscos_pads.h"

static char *dup_and_free(char *s)
{
  char *r = NULL;
  if (s) { r = strdup(s); SDL_free(s); }
  return r;
}

int s2_init(uint32_t flags) { return SDL_Init(flags); }
int s2_init_sub(uint32_t flags) { return SDL_InitSubSystem(flags); }
void s2_quit_sub(uint32_t flags)
{
  /* riscospads' virtual pads go before SDL's joysticks do */
  if (flags & (SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER)) RISCOS_Pads_Quit();
  SDL_QuitSubSystem(flags);
}
uint32_t s2_was_init(uint32_t flags) { return SDL_WasInit(flags); }
void s2_quit(void) { RISCOS_Pads_Quit(); SDL_Quit(); }
const char *s2_get_error(void) { return SDL_GetError(); }
void s2_set_error(const char *msg) { SDL_SetError("%s", msg); }
void s2_clear_error(void) { SDL_ClearError(); }
int s2_set_hint(const char *n, const char *v, int p) { return SDL_SetHintWithPriority(n, v, (SDL_HintPriority)p); }
const char *s2_get_hint(const char *n) { return SDL_GetHint(n); }
uint64_t s2_ticks_ms(void) { return SDL_GetTicks64(); }
uint64_t s2_perf_counter(void) { return SDL_GetPerformanceCounter(); }
uint64_t s2_perf_freq(void) { return SDL_GetPerformanceFrequency(); }
void s2_delay(uint32_t ms) { SDL_Delay(ms); }
int s2_system_ram_mb(void) { return SDL_GetSystemRAM(); }
const char *s2_current_video_driver(void) { return SDL_GetCurrentVideoDriver(); }
int s2_num_video_drivers(void) { return SDL_GetNumVideoDrivers(); }
const char *s2_video_driver(int i) { return SDL_GetVideoDriver(i); }
const char *s2_current_audio_driver(void) { return SDL_GetCurrentAudioDriver(); }
char *s2_base_path(void) { return dup_and_free(SDL_GetBasePath()); }
int s2_set_clipboard(const char *t) { return SDL_SetClipboardText(t); }
char *s2_get_clipboard(void) { return dup_and_free(SDL_GetClipboardText()); }

void *s2_create_window(const char *t, int x, int y, int w, int h, uint32_t f) { return SDL_CreateWindow(t, x, y, w, h, f); }
void s2_destroy_window(void *w) { SDL_DestroyWindow(w); }
uint32_t s2_window_id(void *w) { return SDL_GetWindowID(w); }
void *s2_window_from_id(uint32_t id) { return SDL_GetWindowFromID(id); }
uint32_t s2_window_flags(void *w) { return SDL_GetWindowFlags(w); }
void s2_show_window(void *w) { SDL_ShowWindow(w); }
void s2_hide_window(void *w) { SDL_HideWindow(w); }
void s2_raise_window(void *w) { SDL_RaiseWindow(w); }
void s2_minimize_window(void *w) { SDL_MinimizeWindow(w); }
void s2_maximize_window(void *w) { SDL_MaximizeWindow(w); }
void s2_restore_window(void *w) { SDL_RestoreWindow(w); }
void s2_set_window_size(void *w, int x, int y) { SDL_SetWindowSize(w, x, y); }
void s2_get_window_size(void *w, int *x, int *y) { SDL_GetWindowSize(w, x, y); }
void s2_get_drawable_size(void *w, int *x, int *y)
{
  SDL_GL_GetDrawableSize(w, x, y);
  if ((x && *x <= 0) || (y && *y <= 0)) SDL_GetWindowSize(w, x, y);
}
void s2_set_window_position(void *w, int x, int y) { SDL_SetWindowPosition(w, x, y); }
void s2_get_window_position(void *w, int *x, int *y) { SDL_GetWindowPosition(w, x, y); }
void s2_set_window_min_size(void *w, int x, int y) { SDL_SetWindowMinimumSize(w, x, y); }
void s2_set_window_bordered(void *w, int on) { SDL_SetWindowBordered(w, on ? SDL_TRUE : SDL_FALSE); }
int s2_get_window_borders(void *w, int *t, int *l, int *b, int *r) { return SDL_GetWindowBordersSize(w, t, l, b, r); }
int s2_set_window_fullscreen(void *w, uint32_t f) { return SDL_SetWindowFullscreen(w, f); }
int s2_set_window_display_mode(void *w, const s2_mode *m)
{
  SDL_DisplayMode dm;
  if (!m) return SDL_SetWindowDisplayMode(w, NULL);
  memset(&dm, 0, sizeof dm);
  dm.format = m->format; dm.w = m->w; dm.h = m->h; dm.refresh_rate = m->refresh;
  return SDL_SetWindowDisplayMode(w, &dm);
}
void s2_set_window_grab(void *w, int on) { SDL_SetWindowGrab(w, on ? SDL_TRUE : SDL_FALSE); }
int s2_get_window_grab(void *w) { return SDL_GetWindowGrab(w); }
int s2_window_display_index(void *w) { return SDL_GetWindowDisplayIndex(w); }
void s2_set_window_title(void *w, const char *t) { SDL_SetWindowTitle(w, t); }

int s2_num_displays(void) { return SDL_GetNumVideoDisplays(); }
const char *s2_display_name(int i) { return SDL_GetDisplayName(i); }
int s2_display_bounds(int i, int *x, int *y, int *w, int *h)
{
  SDL_Rect r; int e = SDL_GetDisplayBounds(i, &r);
  if (e == 0) { *x = r.x; *y = r.y; *w = r.w; *h = r.h; }
  return e;
}
int s2_display_usable_bounds(int i, int *x, int *y, int *w, int *h)
{
  SDL_Rect r; int e = SDL_GetDisplayUsableBounds(i, &r);
  if (e != 0) e = SDL_GetDisplayBounds(i, &r);
  if (e == 0) { *x = r.x; *y = r.y; *w = r.w; *h = r.h; }
  return e;
}
static void to_mode(const SDL_DisplayMode *d, s2_mode *o) { o->format = d->format; o->w = d->w; o->h = d->h; o->refresh = d->refresh_rate; }
int s2_num_display_modes(int i) { return SDL_GetNumDisplayModes(i); }
int s2_display_mode(int i, int m, s2_mode *o) { SDL_DisplayMode d; int e = SDL_GetDisplayMode(i, m, &d); if (!e) to_mode(&d, o); return e; }
int s2_desktop_mode(int i, s2_mode *o) { SDL_DisplayMode d; int e = SDL_GetDesktopDisplayMode(i, &d); if (!e) to_mode(&d, o); return e; }
int s2_current_mode(int i, s2_mode *o) { SDL_DisplayMode d; int e = SDL_GetCurrentDisplayMode(i, &d); if (!e) to_mode(&d, o); return e; }

int s2_gl_set_attribute(int a, int v) { return SDL_GL_SetAttribute((SDL_GLattr)a, v); }
int s2_gl_get_attribute(int a, int *v) { return SDL_GL_GetAttribute((SDL_GLattr)a, v); }
void s2_gl_reset_attributes(void) { SDL_GL_ResetAttributes(); }
void *s2_gl_create_context(void *w) { return SDL_GL_CreateContext(w); }
int s2_gl_make_current(void *w, void *c) { return SDL_GL_MakeCurrent(w, c); }
void s2_gl_delete_context(void *c) { SDL_GL_DeleteContext(c); }
void s2_gl_swap(void *w) { SDL_GL_SwapWindow(w); }
int s2_gl_set_swap_interval(int i) { return SDL_GL_SetSwapInterval(i); }
int s2_gl_get_swap_interval(void) { return SDL_GL_GetSwapInterval(); }
void *s2_gl_get_proc(const char *n) { return SDL_GL_GetProcAddress(n); }
void *s2_gl_current_window(void) { return SDL_GL_GetCurrentWindow(); }
void *s2_gl_current_context(void) { return SDL_GL_GetCurrentContext(); }

void s2_pump_events(void) { SDL_PumpEvents(); }

int s2_poll_event(s2_event *o)
{
  /* USBJoystick's pads come and go once each time the events are read (a frame), before the
     first: SDL's events for them follow */
  static int drained = 1;
  SDL_Event e;
  if (drained) { RISCOS_Pads_Poll(); drained = 0; }
  if (!SDL_PollEvent(&e)) { drained = 1; return 0; }
  memset(o, 0, sizeof *o);
  o->timestamp_ms = e.common.timestamp;
  switch (e.type) {
  case SDL_QUIT: o->kind = S2_EV_QUIT; break;
  case SDL_APP_TERMINATING: o->kind = S2_EV_TERMINATING; break;
  case SDL_APP_LOWMEMORY: o->kind = S2_EV_LOWMEM; break;
  case SDL_KEYDOWN: case SDL_KEYUP:
    o->kind = S2_EV_KEY; o->window = e.key.windowID;
    o->scancode = e.key.keysym.scancode; o->key = e.key.keysym.sym; o->mod = e.key.keysym.mod;
    o->down = e.key.state == SDL_PRESSED; o->repeat = e.key.repeat != 0;
    break;
  case SDL_TEXTINPUT:
    o->kind = S2_EV_TEXT; o->window = e.text.windowID;
    strncpy(o->text, e.text.text, sizeof o->text - 1);
    break;
  case SDL_TEXTEDITING:
    o->kind = S2_EV_EDIT; o->window = e.edit.windowID;
    strncpy(o->text, e.edit.text, sizeof o->text - 1);
    o->edit_start = e.edit.start; o->edit_length = e.edit.length;
    break;
  case SDL_MOUSEMOTION:
    o->kind = S2_EV_MOTION; o->window = e.motion.windowID; o->which = e.motion.which;
    o->state = e.motion.state; o->x = (float)e.motion.x; o->y = (float)e.motion.y;
    o->xrel = (float)e.motion.xrel; o->yrel = (float)e.motion.yrel;
    break;
  case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
    o->kind = S2_EV_BUTTON; o->window = e.button.windowID; o->which = e.button.which;
    o->button = e.button.button; o->down = e.button.state == SDL_PRESSED; o->clicks = e.button.clicks;
    o->x = (float)e.button.x; o->y = (float)e.button.y;
    break;
  case SDL_MOUSEWHEEL:
    o->kind = S2_EV_WHEEL; o->window = e.wheel.windowID; o->which = e.wheel.which;
    o->wx = e.wheel.preciseX; o->wy = e.wheel.preciseY; o->ix = e.wheel.x; o->iy = e.wheel.y;
    o->flipped = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED;
    o->x = (float)e.wheel.mouseX; o->y = (float)e.wheel.mouseY;
    break;
  case SDL_WINDOWEVENT:
    o->kind = S2_EV_WINDOW; o->window = e.window.windowID; o->sub = e.window.event;
    o->data1 = e.window.data1; o->data2 = e.window.data2;
    break;
  case SDL_DROPFILE:
    o->kind = S2_EV_DROPFILE; o->window = e.drop.windowID; o->file = dup_and_free(e.drop.file);
    break;
  case SDL_CONTROLLERDEVICEADDED:     /* which: a device index, not an instance id */
    o->kind = S2_EV_PAD_ADDED; o->which = (uint32_t)SDL_JoystickGetDeviceInstanceID(e.cdevice.which) + 1;
    break;
  case SDL_CONTROLLERDEVICEREMOVED:
    o->kind = S2_EV_PAD_REMOVED; o->which = (uint32_t)e.cdevice.which + 1;
    break;
  case SDL_CONTROLLERBUTTONDOWN: case SDL_CONTROLLERBUTTONUP:
    o->kind = S2_EV_PAD_BUTTON; o->which = (uint32_t)e.cbutton.which + 1;
    o->button = e.cbutton.button; o->down = e.cbutton.state == SDL_PRESSED;
    break;
  case SDL_CONTROLLERAXISMOTION:
    o->kind = S2_EV_PAD_AXIS; o->which = (uint32_t)e.caxis.which + 1;
    o->button = e.caxis.axis; o->data1 = e.caxis.value;
    break;
  default: o->kind = S2_EV_NONE; break;
  }
  return 1;
}

int s2_push_quit(void) { SDL_Event e; memset(&e, 0, sizeof e); e.type = SDL_QUIT; return SDL_PushEvent(&e) == 1; }
uint32_t s2_mouse_state(int *x, int *y) { return SDL_GetMouseState(x, y); }
uint32_t s2_relative_mouse_state(int *x, int *y) { return SDL_GetRelativeMouseState(x, y); }
int s2_set_relative_mouse(int on) { return SDL_SetRelativeMouseMode(on ? SDL_TRUE : SDL_FALSE); }
int s2_get_relative_mouse(void) { return SDL_GetRelativeMouseMode(); }
void s2_warp_mouse(void *w, int x, int y) { SDL_WarpMouseInWindow(w, x, y); }
int s2_show_cursor(int on) { return SDL_ShowCursor(on ? SDL_ENABLE : SDL_DISABLE); }
uint16_t s2_mod_state(void) { return (uint16_t)SDL_GetModState(); }
uint32_t s2_key_from_scancode(uint32_t sc) { return (uint32_t)SDL_GetKeyFromScancode((SDL_Scancode)sc); }
void s2_start_text_input(void) { SDL_StartTextInput(); }
void s2_stop_text_input(void) { SDL_StopTextInput(); }
void s2_set_text_input_rect(int x, int y, int w, int h) { SDL_Rect r = { x, y, w, h }; SDL_SetTextInputRect(&r); }

void *s2_create_renderer(void *w, int sw) { return SDL_CreateRenderer(w, -1, sw ? SDL_RENDERER_SOFTWARE : 0); }
void s2_destroy_renderer(void *r) { SDL_DestroyRenderer(r); }
const char *s2_renderer_name(void *r) { SDL_RendererInfo i; return SDL_GetRendererInfo(r, &i) == 0 ? i.name : NULL; }
int s2_set_draw_color(void *r, int a, int b, int c, int d) { return SDL_SetRenderDrawColor(r, a, b, c, d); }
int s2_render_clear(void *r) { return SDL_RenderClear(r); }
void s2_render_present(void *r) { SDL_RenderPresent(r); }
int s2_render_rect(void *r, const float *q, int fill)
{
  SDL_FRect f;
  if (!q) return fill ? SDL_RenderFillRectF(r, NULL) : SDL_RenderDrawRectF(r, NULL);
  f.x = q[0]; f.y = q[1]; f.w = q[2]; f.h = q[3];
  return fill ? SDL_RenderFillRectF(r, &f) : SDL_RenderDrawRectF(r, &f);
}
int s2_render_copy(void *r, void *t, const float *s, const float *d)
{
  SDL_Rect sr; SDL_FRect dr;
  if (s) { sr.x = (int)s[0]; sr.y = (int)s[1]; sr.w = (int)s[2]; sr.h = (int)s[3]; }
  if (d) { dr.x = d[0]; dr.y = d[1]; dr.w = d[2]; dr.h = d[3]; }
  return SDL_RenderCopyF(r, t, s ? &sr : NULL, d ? &dr : NULL);
}
int s2_set_clip_rect(void *r, const int *q)
{
  SDL_Rect c;
  if (!q) return SDL_RenderSetClipRect(r, NULL);
  c.x = q[0]; c.y = q[1]; c.w = q[2]; c.h = q[3];
  return SDL_RenderSetClipRect(r, &c);
}
int s2_set_logical_size(void *r, int w, int h) { return SDL_RenderSetLogicalSize(r, w, h); }
void s2_window_to_logical(void *r, int wx, int wy, float *x, float *y) { SDL_RenderWindowToLogical(r, wx, wy, x, y); }
void *s2_load_bmp(const char *p) { return SDL_LoadBMP(p); }
void s2_free_surface(void *s) { SDL_FreeSurface(s); }
void *s2_texture_from_surface(void *r, void *s) { return SDL_CreateTextureFromSurface(r, s); }
void s2_destroy_texture(void *t) { SDL_DestroyTexture(t); }
int s2_texture_size(void *t, int *w, int *h) { return SDL_QueryTexture(t, NULL, NULL, w, h); }

/* ---- game pads (s2bridge.h) ---- */
static int pad_index(uint32_t id)
{
  int i, n = SDL_NumJoysticks();
  for (i = 0; i < n; i++)
    if ((uint32_t)SDL_JoystickGetDeviceInstanceID(i) + 1 == id) return i;
  return -1;
}
int s2_pad_ids(uint32_t *ids, int max)
{
  int i, n = SDL_NumJoysticks(), k = 0;
  for (i = 0; i < n && k < max; i++)
    if (SDL_IsGameController(i)) ids[k++] = (uint32_t)SDL_JoystickGetDeviceInstanceID(i) + 1;
  return k;
}
void *s2_pad_open(uint32_t id)
{
  int i = pad_index(id);
  if (i < 0 || !SDL_IsGameController(i)) { SDL_SetError("No game pad %u", (unsigned)id); return NULL; }
  return SDL_GameControllerOpen(i);
}
void s2_pad_close(void *pad) { SDL_GameControllerClose(pad); }
int s2_pad_attached(void *pad) { return SDL_GameControllerGetAttached(pad); }
const char *s2_pad_name(void *pad) { return SDL_GameControllerName(pad); }
const char *s2_pad_name_for_id(uint32_t id) { int i = pad_index(id); return i < 0 ? NULL : SDL_GameControllerNameForIndex(i); }
void s2_pad_guid_for_id(uint32_t id, uint8_t guid[16])
{
  int i = pad_index(id);
  memset(guid, 0, 16);
  if (i >= 0) { SDL_JoystickGUID g = SDL_JoystickGetDeviceGUID(i); memcpy(guid, g.data, 16); }
}
const char *s2_pad_serial(void *pad) { return SDL_GameControllerGetSerial(pad); }
/* riscospads' pads are virtual joysticks, which SDL 2 types as SDL_CONTROLLER_TYPE_VIRTUAL; their
   USB vendor and product say what they are (for the game's button names) */
static int pad_type(int type, int vendor, int product)
{
  if (type != SDL_CONTROLLER_TYPE_VIRTUAL) return type;
  switch (vendor) {
  case 0x054c: return product == 0x0268 ? SDL_CONTROLLER_TYPE_PS3 :
                      product == 0x0ce6 || product == 0x0df2 ? SDL_CONTROLLER_TYPE_PS5 : SDL_CONTROLLER_TYPE_PS4;
  case 0x057e: return SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO;
  case 0x045e: return product == 0x028e || product == 0x028f || product == 0x02a1 || product == 0x0719 ?
                      SDL_CONTROLLER_TYPE_XBOX360 : SDL_CONTROLLER_TYPE_XBOXONE;
  default: return SDL_CONTROLLER_TYPE_UNKNOWN;
  }
}
int s2_pad_type(void *pad)
{
  return pad_type(SDL_GameControllerGetType(pad), SDL_GameControllerGetVendor(pad), SDL_GameControllerGetProduct(pad));
}
int s2_pad_type_for_id(uint32_t id)
{
  int i = pad_index(id);
  if (i < 0) return SDL_CONTROLLER_TYPE_UNKNOWN;
  return pad_type(SDL_GameControllerTypeForIndex(i), SDL_JoystickGetDeviceVendor(i), SDL_JoystickGetDeviceProduct(i));
}
int s2_pad_axis(void *pad, int axis) { return SDL_GameControllerGetAxis(pad, (SDL_GameControllerAxis)axis); }
int s2_pad_button(void *pad, int button) { return SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)button); }
