/* RISC OS port, copyright David Sharp 2026. GPL-3.0 (see openq4/LICENSE). */
/* Smoke test for the SDL3 shim: a GL window cleared to a colour that changes each second,
   events printed, Escape or close to quit. Also opens OpenAL to check the two link together.
   Build: riscos/sdk.sh riscos/sdl3shim/test/build.sh */
#include <SDL3/SDL.h>
#include <AL/alc.h>
#include <stdio.h>

typedef void (*clearcolor_t)(float, float, float, float);
typedef void (*clear_t)(unsigned);

int main(int argc, char **argv)
{
  SDL_Window *w; SDL_GLContext c; clearcolor_t cc; clear_t cl;
  int frames = 0, quit = 0, n = 0;
  SDL_DisplayID *d;
  ALCdevice *al;
  (void)argc; (void)argv;
  SDL_SetAppMetadata("SDL3 shim test", "0.1", "sdl3shim.test");
  if (!SDL_Init(SDL_INIT_VIDEO)) { printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
  d = SDL_GetDisplays(&n);
  if (n > 0) { const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(d[0]); if (m) printf("display %u: %dx%d\n", d[0], m->w, m->h); }
  SDL_free(d);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  w = SDL_CreateWindow("SDL3 shim", 640, 480, SDL_WINDOW_OPENGL);
  if (!w) { printf("SDL_CreateWindow: %s\n", SDL_GetError()); return 1; }
  c = SDL_GL_CreateContext(w);
  if (!c) { printf("SDL_GL_CreateContext: %s\n", SDL_GetError()); return 1; }
  cc = (clearcolor_t)SDL_GL_GetProcAddress("glClearColor");
  cl = (clear_t)SDL_GL_GetProcAddress("glClear");
  al = alcOpenDevice(NULL);
  printf("OpenAL device: %s\n", al ? alcGetString(al, ALC_DEVICE_SPECIFIER) : "none");
  while (!quit && frames < 3000) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) quit = 1;
      else if (e.type == SDL_EVENT_KEY_DOWN) { printf("key %d sc %d mod %x\n", e.key.key, e.key.scancode, e.key.mod); if (e.key.key == SDLK_ESCAPE) quit = 1; }
      else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) printf("button %d at %.0f,%.0f\n", e.button.button, e.button.x, e.button.y);
    }
    { float t = (float)((SDL_GetTicks() / 1000) % 3); cc(t == 0, t == 1, t == 2, 1); }
    cl(0x4000 /* GL_COLOR_BUFFER_BIT */);
    SDL_GL_SwapWindow(w);
    frames++;
  }
  printf("%d frames in %llu ms\n", frames, (unsigned long long)SDL_GetTicks());
  if (al) alcCloseDevice(al);
  SDL_GL_DestroyContext(c);
  SDL_DestroyWindow(w);
  SDL_Quit();
  return 0;
}
