/* Host test: riscospads against the host SDL 2, with a fake USBJoystick
   giving a USB Xbox One pad as RoWin presents it (no SDL mapping, so the
   generic one). Prints the SDL buttons each input gives.
     cd riscos/riscospads/test
     cc -I . -I .. $(sdl2-config --cflags) hosttest.c $(sdl2-config --libs) -o hosttest
     SDL_VIDEODRIVER=dummy ./hosttest
   V27=1 fakes USBJoystick 0.27: shorter axis records (no is_digital), and
   the hat not as two axes but from Joystick_HatValues. XBONE=1 (with V27)
   fakes an Xbox One S pad as USBJoystick reads it itself (not HID).
   OTHER=1 fakes another Joystick module (!HID's), which hasn't these SWIs' names
   and answers them with no error and only R0 written; OTHER=2 the same with
   USBJoystick loaded too, so the names are there. OTHER=3 gives addresses that
   aren't mapped. All must print "no controller" and not crash. */
#include "riscos_pads.c"
/* Fake USBJoystick: rol-run's Xbox One pad as RoWin gives it (generic mapping) */
static pad_device_info dev;
static pad_axis_info ax[8];
static Sint32 vals[8];
static Uint32 btns, hatmask;
static int v27, other;
#define REC27 offsetof(pad_axis_info, is_digital)   /* 0.27: the record ends before is_digital */
static Uint8 rec27[8 * sizeof(pad_axis_info)];
static int rumbles, rumble_low, rumble_high, rumble_ms;
_kernel_oserror *_kernel_swi(int swi, _kernel_swi_regs *in, _kernel_swi_regs *out) {
  static _kernel_oserror none;
  if (swi == OS_SWINumberFromString) {
    if (other == 1 || strcmp((const char *)in->r[1], "Joystick_Enumerate")) return &none;
    out->r[0] = Joystick_Enumerate; return 0;
  }
  if (other) {
    out->r[0] = 0x209d5408;
    if (other == 3) out->r[1] = out->r[2] = out->r[3] = 0x34613660;
    return 0;
  }
  switch (swi) {
  case Joystick_Enumerate: out->r[0]=1; out->r[1]=1; return 0;
  case Joystick_DeviceInfo: out->r[2]=(intptr_t)&dev; return 0;
  case Joystick_AxisInfo:
    if (v27) { out->r[1]=REC27; out->r[2]=6; out->r[3]=(intptr_t)rec27; return 0; }
    out->r[1]=sizeof(pad_axis_info); out->r[2]=8; out->r[3]=(intptr_t)ax; return 0;
  case Joystick_AxisValues: out->r[2]=v27 ? 6 : 8; out->r[3]=(intptr_t)vals; out->r[4]=btns; return 0;
  case Joystick_HatValues: if (!v27) break; out->r[1]=4; out->r[2]=1; out->r[3]=(intptr_t)&hatmask; return 0;
  case Joystick_Rumble: rumbles++; rumble_low=in->r[1]; rumble_high=in->r[2]; rumble_ms=in->r[3]; return 0;
  }
  static _kernel_oserror e; return &e;
}
/* OS_ValidateAddress: only the fake module's own records are mapped */
_kernel_oserror *_kernel_swi_c(int swi, _kernel_swi_regs *in, _kernel_swi_regs *out, int *carry) {
  static const struct { const void *p; size_t n; } ok[] = {
    { &dev, sizeof(dev) }, { ax, sizeof(ax) }, { rec27, sizeof(rec27) }, { vals, sizeof(vals) }, { &hatmask, sizeof(hatmask) } };
  size_t i;
  (void)swi; (void)out;
  *carry = 1;
  for (i = 0; i < sizeof(ok) / sizeof(ok[0]); i++)
    if (in->r[0] >= (intptr_t)ok[i].p && in->r[1] <= (intptr_t)ok[i].p + (intptr_t)ok[i].n) *carry = 0;
  return 0;
}
static const char *bn[]={"A","B","X","Y","BACK","GUIDE","START","LSTICK","RSTICK","LB","RB","UP","DOWN","LEFT","RIGHT"};
static void show(const char *what, SDL_GameController *gc) {
  int i; SDL_GameControllerUpdate();
  printf("%-10s ->", what);
  for (i=0;i<15;i++) if (SDL_GameControllerGetButton(gc,i)) printf(" %s", bn[i]);
  printf("\n");
}
int main(void) {
  int i; static const Uint32 types[6]={5,6,7,8,9,10};
  dev.vendor_id=0x045e; dev.product_id=0x02ff; dev.num_axes=8; dev.num_buttons=12; dev.num_hats=1; dev.product="Controller (Xbox One For Windows)";
  dev.capabilities=getenv("NORUMBLE") ? 0 : Joystick_Cap_Rumble;   /* NORUMBLE=1: a pad that can't */
  for(i=0;i<6;i++){ax[i].hid_usage_page=1;ax[i].hid_usage=0x30+i;ax[i].type=types[i];ax[i].min=0;ax[i].mid=128;ax[i].max=255;vals[i]=128;}
  vals[2]=vals[5]=0;
  for(i=6;i<8;i++){ax[i].hid_usage_page=1;ax[i].hid_usage=0x39;ax[i].type=i-5;ax[i].min=-1;ax[i].max=1;ax[i].is_digital=1;}
  v27 = getenv("V27") != NULL;
  other = getenv("OTHER") ? atoi(getenv("OTHER")) : 0;
  if (getenv("XBONE")) {   /* the module's order: Z, Rz, X, Y, Rx, Ry */
    static const Uint32 t[6]={7,10,5,6,8,9}; static const Uint32 u[6]={0x32,0x35,0x30,0x31,0x33,0x34};
    dev.vendor_id=0x045e; dev.product_id=0x02ea; dev.num_axes=6; dev.num_buttons=10; dev.product="Controller";
    for(i=0;i<6;i++){ax[i].hid_usage_page=1;ax[i].hid_usage=u[i];ax[i].type=t[i];
      if(i<2){ax[i].min=0;ax[i].mid=512;ax[i].max=1023;vals[i]=0;} else {ax[i].min=-32768;ax[i].mid=0;ax[i].max=32767;vals[i]=0;}}
  }
  for(i=0;i<6;i++) memcpy(rec27 + i*REC27, &ax[i], REC27);
  SDL_Init(SDL_INIT_GAMECONTROLLER);
  RISCOS_Pads_Poll();
  SDL_GameController *gc=0;
  for(i=0;i<SDL_NumJoysticks();i++) if(SDL_JoystickIsVirtual(i)) gc=SDL_GameControllerOpen(i);
  if(!gc){printf("no controller\n");return 1;}
  printf("mapping: %s\n", SDL_GameControllerMapping(gc));
  if (v27) {
    hatmask=1; show("hat up",gc); hatmask=4; show("hat down",gc);
    hatmask=8; show("hat left",gc); hatmask=2; show("hat right",gc); hatmask=0;
  } else {
    vals[7]=-1; show("hat up",gc); vals[7]=1; show("hat down",gc); vals[7]=0;
    vals[6]=-1; show("hat left",gc); vals[6]=1; show("hat right",gc); vals[6]=0;
  }
  { static const char *an[]={"LX","LY","RX","RY","LT","RT"}; int a, xb=getenv("XBONE")!=NULL;
    for (a=0;a<6;a++) { int k; vals[a]=xb ? (a<2 ? 1023 : 32767) : 255; SDL_GameControllerUpdate(); printf("axis %d full ->", a);
      for (k=0;k<6;k++) { int v=SDL_GameControllerGetAxis(gc,k); if (v>16000||v<-16000) printf(" %s %d", an[k], v); }
      printf("\n"); vals[a]=xb ? 0 : ((a==2||a==5)?0:128); } }
  static const char *pn[]={"A","B","X","Y","LB","RB","LT","RT","Back","Start","LS","RS"};
  static const char *xn[]={"A","B","X","Y","LB","RB","Back","Start","LS","RS"};   /* the module's Xbox layout */
  if (getenv("XBONE")) { for(i=0;i<10;i++){btns=1u<<i; show(xn[i],gc);} }
  else { for(i=0;i<12;i++){btns=1u<<i; show(pn[i],gc);} }
  btns=0;
  /* rumble: SDL passes it on, then stops it when the time is up. With
     Homebrew's "SDL 2.32.7x" (sdl2-compat on SDL 3) the call returns -1 and
     no stop follows, as sdl2-compat takes the callback's 0 (success in SDL 2)
     as failure; SDL 2.32.10 itself (as on RISC OS) returns 0 and sends 0, 0
     after the 100 ms. What matters here is the module's call. */
  printf("has rumble: %s\n", SDL_GameControllerHasRumble(gc) ? "yes" : "no");
  printf("rumble 30000 10000 for 100 ms: %d,", SDL_GameControllerRumble(gc, 30000, 10000, 100));
  printf(" module got %d call(s): %d %d %d ms\n", rumbles, rumble_low, rumble_high, rumble_ms);
  SDL_Delay(150); SDL_GameControllerUpdate();
  printf("after 150 ms: %d call(s), last %d %d\n", rumbles, rumble_low, rumble_high);
  /* a rumble still running when the game quits must be stopped */
  SDL_GameControllerRumble(gc, 40000, 40000, 10000);
  RISCOS_Pads_Quit();
  printf("quit mid-rumble: %d call(s), last %d %d (want 0 0)\n", rumbles, rumble_low, rumble_high);
  return 0;
}
