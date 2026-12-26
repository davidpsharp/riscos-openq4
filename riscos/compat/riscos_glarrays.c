/* RISC OS port, copyright David Sharp 2026.
   Stray client vertex arrays, kept out of draws on RISC3D (RoMac, RISC OS on Linux, RoWin).

   Doom 3's backend, and so openQ4's, leaves texture unit 0's coordinate array enabled as its
   default state (RB_StencilShadowPass re-enables it, for one), pointing at whatever mesh last
   set it (RB_T_FillDepthBuffer's). Passes that don't use it, such as the GLSL interactions (their
   coordinates come from attribute 8), draw with it still enabled: half of all draws in q4bench.
   Mesa reads only the arrays the program uses, so on a Pi that's harmless, but RISC3D's client
   library copies every enabled client array, up to the draw's last vertex, before each draw: it
   read another mesh's memory, and now and then past the top of the heap, a crash as a map loaded
   (about 1 in 9 runs on RoMac; found by rol-run, 0.1.43).

   So the array state is tracked here (the core calls that change it are --wrap'ped, the extension
   ones hooked through riscos_gl_hook), and on RISC3D, just before each draw, an enabled array in
   client memory that isn't within one idDrawVert of the draw's position array is disabled, and
   enabled again straight after. Whatever read it was getting another mesh's data.
   openQ4$GLArrayFix 0: not done. openQ4$GLArrayCheck 1 (anywhere): each such array is reported on
   stderr, with the engine's call site and where the array was set and enabled, 3 times for each
   place, and a count at exit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define GL_VERTEX_ARRAY 0x8074
#define GL_NORMAL_ARRAY 0x8075
#define GL_COLOR_ARRAY 0x8076
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_TEXTURE0 0x84C0
#define GL_RENDERER 0x1F01
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405

#define UNITS 8
#define ATTRIBS 16
enum { A_VERTEX, A_NORMAL, A_COLOR, A_TEX0, A_ATTRIB0 = A_TEX0 + UNITS, A_COUNT = A_ATTRIB0 + ATTRIBS };

struct arr { const char *ptr; int on, client, stride; void *setBy, *enabledBy; };
static struct arr a[A_COUNT];
static int tracking = -1, check, fix = -1;
static unsigned unit, arrayBuffer, elementBuffer;
static unsigned long draws, flagged;

/* Whether the array state is tracked: unless both are off. Decided once. */
int riscos_glarrays_on(void)
{
  if (tracking < 0) {
    const char *v = getenv("openQ4$GLArrayCheck");
    check = v && *v && strcmp(v, "0") != 0;
    v = getenv("openQ4$GLArrayFix");
    fix = (v && strcmp(v, "0") == 0) ? 0 : -1;   /* -1: on RISC3D, known at the first draw */
    tracking = check || fix != 0;
  }
  return tracking;
}

static const char *name(int i, char *buf)
{
  if (i == A_VERTEX) return "vertex";
  if (i == A_NORMAL) return "normal";
  if (i == A_COLOR) return "color";
  if (i < A_ATTRIB0) { sprintf(buf, "texcoord %d", i - A_TEX0); return buf; }
  sprintf(buf, "attrib %d", i - A_ATTRIB0);
  return buf;
}

static int slot(unsigned cap)
{
  switch (cap) {
  case GL_VERTEX_ARRAY: return A_VERTEX;
  case GL_NORMAL_ARRAY: return A_NORMAL;
  case GL_COLOR_ARRAY: return A_COLOR;
  case GL_TEXTURE_COORD_ARRAY: return unit < UNITS ? A_TEX0 + (int)unit : -1;
  }
  return -1;
}

static void set_ptr(int i, int stride, const void *p, void *by)
{
  if (i < 0 || i >= A_COUNT)
    return;
  a[i].ptr = p;
  a[i].stride = stride;
  a[i].client = arrayBuffer == 0;
  a[i].setBy = by;
}

/* places already reported: caller and array */
#define SEEN 64
static struct { void *caller; int arr; unsigned n; } seen[SEEN];
static int nseen;

static unsigned max_index(int count, unsigned type, const void *indices)
{
  unsigned m = 0;
  if (elementBuffer || !indices)
    return ~0u;
  for (int k = 0; k < count; k++) {
    unsigned v = type == GL_UNSIGNED_INT ? ((const uint32_t *)indices)[k]
               : type == GL_UNSIGNED_SHORT ? ((const uint16_t *)indices)[k] : ((const uint8_t *)indices)[k];
    if (v > m) m = v;
  }
  return m;
}

static void report(void)
{
  fprintf(stderr, "openQ4: GLArrayCheck: %lu draws, %lu with a stray client array%s\n", draws, flagged,
          fix > 0 ? " (kept out of them)" : "");
}

static void log_stray(void *caller, int i, const struct arr *pos, const char *why, int count, unsigned type,
                      const void *indices)
{
  int s;
  char b1[16], b2[16];
  const struct arr *t = &a[i];
  for (s = 0; s < nseen; s++)
    if (seen[s].caller == caller && seen[s].arr == i)
      break;
  if (s == nseen && nseen < SEEN) {
    seen[nseen].caller = caller;
    seen[nseen].arr = i;
    seen[nseen].n = 0;
    nseen++;
  }
  if (s < SEEN && seen[s].n++ < 3)
    fprintf(stderr, "openQ4: GLArrayCheck: draw from &%08X (%d %s, last index %d): %s at &%08X stride %d "
            "(set from &%08X, enabled from &%08X), %s; %s at &%08X%s\n", (unsigned)(uintptr_t)caller, count,
            type ? "indices" : "vertices", type ? (int)max_index(count, type, indices) : count - 1, name(i, b1),
            (unsigned)(uintptr_t)t->ptr, t->stride, (unsigned)(uintptr_t)t->setBy,
            (unsigned)(uintptr_t)t->enabledBy, why, pos ? name((int)(pos - a), b2) : "-",
            pos ? (unsigned)(uintptr_t)pos->ptr : 0u, pos && !pos->client ? " (buffer offset)" : "");
}

void __real_glEnableClientState(unsigned);
void __real_glDisableClientState(unsigned);
static void (*r_ClientActiveTexture)(unsigned);
static void (*r_EnableVertexAttribArray)(unsigned);
static void (*r_DisableVertexAttribArray)(unsigned);

/* turns array i on or off in GL only (the tracked state stays as the program left it) */
static void gl_set(int i, int enable)
{
  if (i >= A_ATTRIB0) {
    void (*f)(unsigned) = enable ? r_EnableVertexAttribArray : r_DisableVertexAttribArray;
    if (f) f((unsigned)(i - A_ATTRIB0));
    return;
  }
  if (i >= A_TEX0) {
    if (!r_ClientActiveTexture)
      return;
    r_ClientActiveTexture(GL_TEXTURE0 + (unsigned)(i - A_TEX0));
  }
  if (enable)
    __real_glEnableClientState(i == A_NORMAL ? GL_NORMAL_ARRAY : i == A_COLOR ? GL_COLOR_ARRAY
                               : i == A_VERTEX ? GL_VERTEX_ARRAY : GL_TEXTURE_COORD_ARRAY);
  else
    __real_glDisableClientState(i == A_NORMAL ? GL_NORMAL_ARRAY : i == A_COLOR ? GL_COLOR_ARRAY
                                : i == A_VERTEX ? GL_VERTEX_ARRAY : GL_TEXTURE_COORD_ARRAY);
  if (i >= A_TEX0)
    r_ClientActiveTexture(GL_TEXTURE0 + unit);
}

/* Called before each draw: count indices (or vertices), type 0 for glDrawArrays. Returns the
   arrays it turned off, for riscos_glarrays_after. */
unsigned riscos_glarrays_check(void *caller, int count, unsigned type, const void *indices)
{
  static int registered;
  const struct arr *pos;
  unsigned off = 0;
  int bad = 0;
  if (fix < 0) {
    /* RISC3D's renderer string says so: "Apple M3 Pro (RISC3D, Linux GPU)" */
    extern const unsigned char *glGetString(unsigned);
    const char *r = (const char *)glGetString(GL_RENDERER);
    fix = r && strstr(r, "RISC3D") ? 1 : 0;
  }
  if (!check && !fix)
    return 0;
  if (check && !registered++)
    atexit(report);
  draws++;
  pos = a[A_VERTEX].on ? &a[A_VERTEX] : a[A_ATTRIB0].on ? &a[A_ATTRIB0] : NULL;
  for (int i = 0; i < A_COUNT; i++) {
    const struct arr *t = &a[i];
    const char *why;
    if (!t->on || !t->client || !t->ptr || t == pos)
      continue;
    if (!pos)
      why = "no position array";
    else if (!pos->client)
      why = "positions in a buffer, this in client memory";
    else if (t->ptr < pos->ptr - 64 || t->ptr >= pos->ptr + 64)
      why = "not beside the positions";
    else
      continue;
    bad = 1;
    if (check)
      log_stray(caller, i, pos, why, count, type, indices);
    if (fix > 0 && pos) {
      gl_set(i, 0);
      off |= 1u << i;
    }
  }
  flagged += bad;
  return off;
}

void riscos_glarrays_after(unsigned off)
{
  for (int i = 0; off; i++, off >>= 1)
    if (off & 1)
      gl_set(i, 1);
}

/* client state, from the wrapped core functions */
void __real_glVertexPointer(int, unsigned, int, const void *);
void __real_glNormalPointer(unsigned, int, const void *);
void __real_glColorPointer(int, unsigned, int, const void *);
void __real_glTexCoordPointer(int, unsigned, int, const void *);
void __wrap_glEnableClientState(unsigned c)
{
  if (riscos_glarrays_on()) { int i = slot(c); if (i >= 0) { a[i].on = 1; a[i].enabledBy = __builtin_return_address(0); } }
  __real_glEnableClientState(c);
}
void __wrap_glDisableClientState(unsigned c)
{
  if (riscos_glarrays_on()) { int i = slot(c); if (i >= 0) a[i].on = 0; }
  __real_glDisableClientState(c);
}
void __wrap_glVertexPointer(int s, unsigned t, int st, const void *p)
{
  if (riscos_glarrays_on()) set_ptr(A_VERTEX, st, p, __builtin_return_address(0));
  __real_glVertexPointer(s, t, st, p);
}
void __wrap_glNormalPointer(unsigned t, int st, const void *p)
{
  if (riscos_glarrays_on()) set_ptr(A_NORMAL, st, p, __builtin_return_address(0));
  __real_glNormalPointer(t, st, p);
}
void __wrap_glColorPointer(int s, unsigned t, int st, const void *p)
{
  if (riscos_glarrays_on()) set_ptr(A_COLOR, st, p, __builtin_return_address(0));
  __real_glColorPointer(s, t, st, p);
}
void __wrap_glTexCoordPointer(int s, unsigned t, int st, const void *p)
{
  if (riscos_glarrays_on()) set_ptr(unit < UNITS ? A_TEX0 + (int)unit : -1, st, p, __builtin_return_address(0));
  __real_glTexCoordPointer(s, t, st, p);
}
/* glPopClientAttrib (wrapped in riscos_glstats.c) restores what isn't known here: forget it all,
   so nothing is touched until the program sets it again */
void riscos_glarrays_pop(void)
{
  memset(a, 0, sizeof a);
  unit = 0;
}

/* extension functions, through riscos_gl_hook */
static void h_ClientActiveTexture(unsigned u) { unit = u - GL_TEXTURE0; r_ClientActiveTexture(u); }
static void (*r_BindBuffer)(unsigned, unsigned);
static void h_BindBuffer(unsigned t, unsigned b)
{
  if (t == GL_ARRAY_BUFFER) arrayBuffer = b;
  else if (t == GL_ELEMENT_ARRAY_BUFFER) elementBuffer = b;
  r_BindBuffer(t, b);
}
static void (*r_VertexAttribPointer)(unsigned, int, unsigned, unsigned char, int, const void *);
static void h_VertexAttribPointer(unsigned i, int s, unsigned t, unsigned char n, int st, const void *p)
{
  if (i < ATTRIBS) set_ptr(A_ATTRIB0 + (int)i, st, p, __builtin_return_address(0));
  r_VertexAttribPointer(i, s, t, n, st, p);
}
static void h_EnableVertexAttribArray(unsigned i)
{
  if (i < ATTRIBS) { a[A_ATTRIB0 + i].on = 1; a[A_ATTRIB0 + i].enabledBy = __builtin_return_address(0); }
  r_EnableVertexAttribArray(i);
}
static void h_DisableVertexAttribArray(unsigned i) { if (i < ATTRIBS) a[A_ATTRIB0 + i].on = 0; r_DisableVertexAttribArray(i); }
static void (*r_DrawRangeElements)(unsigned, unsigned, unsigned, int, unsigned, const void *);
static void h_DrawRangeElements(unsigned m, unsigned lo, unsigned hi, int c, unsigned t, const void *i)
{
  unsigned off = riscos_glarrays_check(__builtin_return_address(0), c, t, i);
  r_DrawRangeElements(m, lo, hi, c, t, i);
  riscos_glarrays_after(off);
}

static int is(const char *n, const char *base)
{
  size_t l = strlen(base);
  return strncmp(n, base, l) == 0 && (!n[l] || !strcmp(n + l, "ARB") || !strcmp(n + l, "EXT"));
}

/* riscos_gl_hook asks first: returns a stand-in for the functions tracked here, else real.
   Entry points looked up again mean a new context: its state starts afresh. */
void *riscos_glarrays_hook(const char *n, void *real)
{
  if (!real || !n || !riscos_glarrays_on())
    return real;
  if (is(n, "glClientActiveTexture")) {
    memset(a, 0, sizeof a);
    unit = arrayBuffer = elementBuffer = 0;
  }
#define H(base, var, hook) if (is(n, base)) { *(void **)&var = real; return (void *)hook; }
  H("glClientActiveTexture", r_ClientActiveTexture, h_ClientActiveTexture)
  H("glBindBuffer", r_BindBuffer, h_BindBuffer)
  H("glVertexAttribPointer", r_VertexAttribPointer, h_VertexAttribPointer)
  H("glEnableVertexAttribArray", r_EnableVertexAttribArray, h_EnableVertexAttribArray)
  H("glDisableVertexAttribArray", r_DisableVertexAttribArray, h_DisableVertexAttribArray)
  H("glDrawRangeElements", r_DrawRangeElements, h_DrawRangeElements)
#undef H
  return real;
}
