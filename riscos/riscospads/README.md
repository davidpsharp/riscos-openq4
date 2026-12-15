# riscospads: USB game pads for SDL 2 programs on RISC OS

Three files (zlib licence, like SDL), to copy into any SDL 2 port:

- `riscos_pads.c`: the add-on;
- `riscos_pads.h`: its two calls;
- `riscos_pads_db.h`: pad mappings, the macOS entries of SDL 2.32.10's controller database.

It turns each pad that Richard Walker's USBJoystick module (0.26) has into an SDL game
controller. It uses SDL's virtual joysticks (`SDL_JoystickAttachVirtualEx`), so it needs no
change to SDL. It works with riscos-mesa's shared `libSDL2-2.0.so.0` in !MesaLibs, and with the
devkit's static `libSDL2.a` (20.3.5-28 checked). Both have `SDL_JOYSTICK_VIRTUAL`. Only SDL's
public API is used.

## Using it

```c
#include "riscos_pads.h"

RISCOS_Pads_Poll();   /* once a frame, after SDL_Init(...JOYSTICK...), before reading events */
RISCOS_Pads_Quit();   /* before SDL_QuitSubSystem(SDL_INIT_JOYSTICK) or SDL_Quit */
```

- **Poll** adds and removes pads as they come and go. SDL then sends
  `SDL_CONTROLLERDEVICEADDED` and `REMOVED` as for any pad. It's one SWI a frame while the module
  is there, and a look for the module once a second while it isn't.
- **Reading the pads:** sticks and buttons are read when SDL updates its joysticks
  (`SDL_PumpEvents`, `SDL_GameControllerUpdate`).
- **What the game sees:** a game controller with the pad's own name and USB vendor and product,
  in SDL's standard layout. The game's own SDL pad code needs no changes.
- **When the joystick subsystem restarts:** if a game shuts SDL's joysticks down and starts them
  again without calling Quit, the next Poll adds the pads again.
- **Loading the module:** the program's !Run loads it, as Quake 3's does (USBJoystick from
  !System if there, else the app's own copy):

  ```
  RMEnsure USBJoystick 0.26 IfThere System:Modules.USBJoystick Then RMLoad System:Modules.USBJoystick
  RMEnsure USBJoystick 0.26 RMLoad <App$Dir>.USBJoystick
  ```

## How it maps a pad

- **Reading the pad:** USBJoystick gives each pad's axes and buttons. Axes are taken in HID usage
  order and buttons in HID order, and the first hat or D-pad becomes the hat. That's the order
  SDL's macOS driver gives the same pads.
- **Known pads:** SDL's macOS mappings fit, looked up by USB vendor, product and version.
- **Pads USBJoystick reports differently:** a few mappings in `riscos_pads.c`
  (`riscos_pads_fixes`) come first. The Google Stadia Controller's triggers come only as
  buttons 18 (right) and 19 (left), not as axes.
- **Seeing what a pad reports:** `*Set RISCOSPads$Debug 1` before starting the program. Each pad's
  axes (HID page, usage, type and range) and the mapping chosen then go to stderr, and so do the
  raw values as they change.
- **Other pads:** the mapping comes from the axis types and DirectInput's usual button order.
- **What SDL receives:** the result goes to SDL already in its layout: 15 buttons (A to D-pad
  right) and 6 axes, with triggers from -32768 (released) to 32767.
- **Not supported:** rumble. USBJoystick has it only as * commands.

## Tested

Quake 3 0.2.5 on RoMac, with its fake HID pad (`RUNWAY_HID_FAKE=1`): "Runway test pad" became a
game controller, and its A button and its stick drove the game. On a Pi 4 (Quake 3 0.2.7):
a Google Stadia Controller over USB worked apart from its triggers, which led to the fix above.
With the fix (0.2.8) its triggers work too, and David confirmed them on the Pi.
