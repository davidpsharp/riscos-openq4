/* RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). */
/* The bridge between the SDL3 shim (shim.c, compiled with SDL 3's headers) and SDL 2
   (bridge.c, compiled with SDL 2's headers, its symbols renamed SDL2_*). Only plain C types
   cross it, so neither side sees the other's headers. Window, context, renderer, texture
   and surface pointers are SDL 2's, passed through as void *. */
#ifndef S2BRIDGE_H
#define S2BRIDGE_H
#include <stdint.h>
#include <stddef.h>

/* Neutral event: what shim.c turns into an SDL 3 event. */
enum {
  S2_EV_NONE = 0, S2_EV_QUIT, S2_EV_KEY, S2_EV_TEXT, S2_EV_EDIT, S2_EV_MOTION, S2_EV_BUTTON,
  S2_EV_WHEEL, S2_EV_WINDOW, S2_EV_LOWMEM, S2_EV_TERMINATING, S2_EV_DROPFILE,
  S2_EV_PAD_ADDED, S2_EV_PAD_REMOVED, S2_EV_PAD_BUTTON, S2_EV_PAD_AXIS  /* which: pad id; button: button or axis; data1: axis value */
};
/* S2_EV_WINDOW subtypes (SDL 2's SDL_WindowEventID values). */
enum {
  S2_WIN_SHOWN = 1, S2_WIN_HIDDEN, S2_WIN_EXPOSED, S2_WIN_MOVED, S2_WIN_RESIZED,
  S2_WIN_SIZE_CHANGED, S2_WIN_MINIMIZED, S2_WIN_MAXIMIZED, S2_WIN_RESTORED, S2_WIN_ENTER,
  S2_WIN_LEAVE, S2_WIN_FOCUS_GAINED, S2_WIN_FOCUS_LOST, S2_WIN_CLOSE, S2_WIN_TAKE_FOCUS,
  S2_WIN_HIT_TEST, S2_WIN_ICCPROF, S2_WIN_DISPLAY_CHANGED
};
typedef struct s2_event {
  int kind;
  uint32_t timestamp_ms;
  uint32_t window;      /* window ID */
  int sub;              /* window event subtype */
  int data1, data2;     /* window event data */
  uint32_t scancode, key; uint16_t mod; int down, repeat;
  uint32_t which, state; int button, clicks;
  float x, y, xrel, yrel;   /* mouse */
  float wx, wy; int ix, iy, flipped;  /* wheel */
  int edit_start, edit_length;
  char text[64];        /* text input / editing; drop file path is malloc'd in file */
  char *file;
} s2_event;

/* Game pads: SDL 2's game controllers, which are USBJoystick's pads through riscos/riscospads.
   A pad's id is its SDL 2 instance id + 1 (SDL 3's ids start at 1). SDL 2's button and axis
   numbers are SDL 3's for every button and axis SDL 2 has. */
int s2_pad_ids(uint32_t *ids, int max);       /* the game controllers; returns how many */
void *s2_pad_open(uint32_t id);               /* SDL_GameController *, or NULL */
void s2_pad_close(void *pad);
int s2_pad_attached(void *pad);
const char *s2_pad_name(void *pad);
const char *s2_pad_name_for_id(uint32_t id);
void s2_pad_guid_for_id(uint32_t id, uint8_t guid[16]);
const char *s2_pad_serial(void *pad);
int s2_pad_type(void *pad);                   /* SDL 2's SDL_GameControllerType */
int s2_pad_type_for_id(uint32_t id);
int s2_pad_axis(void *pad, int axis);
int s2_pad_button(void *pad, int button);

typedef struct s2_mode { uint32_t format; int w, h, refresh; } s2_mode;

/* Core */
int s2_init(uint32_t flags);            /* 0 = ok */
int s2_init_sub(uint32_t flags);
void s2_quit_sub(uint32_t flags);
uint32_t s2_was_init(uint32_t flags);
void s2_quit(void);
const char *s2_get_error(void);
void s2_set_error(const char *msg);
void s2_clear_error(void);
int s2_set_hint(const char *name, const char *value, int priority); /* 1 = set */
const char *s2_get_hint(const char *name);
uint64_t s2_ticks_ms(void);
uint64_t s2_perf_counter(void);
uint64_t s2_perf_freq(void);
void s2_delay(uint32_t ms);
int s2_system_ram_mb(void);
const char *s2_current_video_driver(void);
int s2_num_video_drivers(void);
const char *s2_video_driver(int i);
const char *s2_current_audio_driver(void);
char *s2_base_path(void);               /* malloc'd (copied from SDL 2's), or NULL */
int s2_set_clipboard(const char *text);
char *s2_get_clipboard(void);           /* malloc'd */

/* Windows (flags are SDL 2's) */
void *s2_create_window(const char *title, int x, int y, int w, int h, uint32_t flags);
void s2_destroy_window(void *w);
uint32_t s2_window_id(void *w);
void *s2_window_from_id(uint32_t id);
uint32_t s2_window_flags(void *w);
void s2_show_window(void *w);
void s2_hide_window(void *w);
void s2_raise_window(void *w);
void s2_minimize_window(void *w);
void s2_maximize_window(void *w);
void s2_restore_window(void *w);
void s2_set_window_size(void *w, int x, int y);
void s2_get_window_size(void *w, int *x, int *y);
void s2_get_drawable_size(void *w, int *x, int *y);
void s2_set_window_position(void *w, int x, int y);
void s2_get_window_position(void *w, int *x, int *y);
void s2_set_window_min_size(void *w, int x, int y);
void s2_set_window_bordered(void *w, int on);
int s2_get_window_borders(void *w, int *t, int *l, int *b, int *r);
int s2_set_window_fullscreen(void *w, uint32_t flags2);
int s2_set_window_display_mode(void *w, const s2_mode *m); /* m NULL = default */
void s2_set_window_grab(void *w, int on);
int s2_get_window_grab(void *w);
int s2_window_display_index(void *w);
void s2_set_window_title(void *w, const char *t);

/* Displays (index based) */
int s2_num_displays(void);
const char *s2_display_name(int i);
int s2_display_bounds(int i, int *x, int *y, int *w, int *h);
int s2_display_usable_bounds(int i, int *x, int *y, int *w, int *h);
int s2_num_display_modes(int i);
int s2_display_mode(int i, int m, s2_mode *out);
int s2_desktop_mode(int i, s2_mode *out);
int s2_current_mode(int i, s2_mode *out);

/* GL (attr numbers are SDL 2's) */
int s2_gl_set_attribute(int attr, int value);
int s2_gl_get_attribute(int attr, int *value);
void s2_gl_reset_attributes(void);
void *s2_gl_create_context(void *w);
int s2_gl_make_current(void *w, void *ctx);
void s2_gl_delete_context(void *ctx);
void s2_gl_swap(void *w);
int s2_gl_set_swap_interval(int i);
int s2_gl_get_swap_interval(void);
void *s2_gl_get_proc(const char *name);
void *s2_gl_current_window(void);
void *s2_gl_current_context(void);

/* Events, mouse, keyboard */
void s2_pump_events(void);
int s2_poll_event(s2_event *ev);        /* 1 = got one (possibly S2_EV_NONE: skip it) */
int s2_push_quit(void);
uint32_t s2_mouse_state(int *x, int *y);
uint32_t s2_relative_mouse_state(int *x, int *y);
int s2_set_relative_mouse(int on);
int s2_get_relative_mouse(void);
void s2_warp_mouse(void *w, int x, int y);
int s2_show_cursor(int on);
uint16_t s2_mod_state(void);
uint32_t s2_key_from_scancode(uint32_t sc);
void s2_start_text_input(void);
void s2_stop_text_input(void);
void s2_set_text_input_rect(int x, int y, int w, int h);

/* Renderer (posix_syscon's console and splash windows) */
void *s2_create_renderer(void *w, int software);
void s2_destroy_renderer(void *r);
const char *s2_renderer_name(void *r);
int s2_set_draw_color(void *r, int cr, int cg, int cb, int ca);
int s2_render_clear(void *r);
void s2_render_present(void *r);
int s2_render_rect(void *r, const float *xywh, int fill);
int s2_render_copy(void *r, void *tex, const float *src, const float *dst);
int s2_set_clip_rect(void *r, const int *xywh);
int s2_set_logical_size(void *r, int w, int h);
void s2_window_to_logical(void *r, int wx, int wy, float *x, float *y);
void *s2_load_bmp(const char *path);
void s2_free_surface(void *s);
void *s2_texture_from_surface(void *r, void *s);
void s2_destroy_texture(void *t);
int s2_texture_size(void *t, int *w, int *h);
#endif
