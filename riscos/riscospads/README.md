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
- **SDL's numbering of a virtual pad's inputs:** SDL counts only the buttons and axes in the
  masks given to `SDL_JoystickAttachVirtualEx`. A pad without Guide, say, has Start as button 5,
  not 6, so the add-on numbers them the same way. Before 22 Dec 2026 it used SDL's button numbers,
  which shifted every button after a missing one: on a pad with the generic mapping (no Guide),
  the D-pad's up gave down, LB gave RB and Start gave the left stick.
- **Read pads through SDL's game controller API** (`SDL_GameControllerGetButton`, `...GetAxis`),
  as Quake 3 does. A program that reads raw joystick numbers (`SDL_JoystickGetButton`) and
  expects SDL's standard order gets the wrong buttons: on a pad without Guide, raw Start is 5,
  not 6 (the mapping string shows it: `start:b5`). Mupen64Plus's input-sdl did that and was
  changed to use the game controller API (riscos-n64, 22 Dec 2026).
- **Testing on a Mac:** `test/hosttest.c` runs the add-on against the Mac's SDL 2 with a fake
  USBJoystick (a USB Xbox One pad as RoWin presents it) and prints the SDL button each input
  gives. How to build it is at the top of the file. `V27=1` fakes USBJoystick 0.27's layout.
- **Xbox pads that USBJoystick reads itself** (27 Dec 2026): wired Xbox 360 pads (and Xbox One
  pads, in a USBJoystick that supports them) aren't HID, and the module gives them all one
  layout: A, B, X, Y, LB, RB, Back, Start, the stick clicks, Guide; the D-pad as a hat; signed
  16-bit sticks with up positive; triggers on Z and Rz from 0. SDL's macOS mappings for these
  pads expect the macOS driver's layout instead (D-pad as buttons 11-14, Y down positive), which
  left the sticks upside down and the D-pad dead. The add-on recognises the module's layout (six
  axes X, Y, Z, Rx, Ry, Rz, signed sticks, triggers from 0, a hat, 10 or more buttons) and maps
  it itself. `test/hosttest.c` with `V27=1 XBONE=1` fakes an Xbox One S pad.
- **USBJoystick 0.27 changed its records** (27 Dec 2026): axis records lost their last field
  (`is_digital`), and a hat or D-pad is no longer two axes but read with `Joystick_HatValues`
  (SWI &43F48, a direction mask per hat in SDL's `SDL_HAT_*` bits). Before this add-on knew
  that, 0.27 left a pad with at most one working axis and no D-pad, whichever copy of the module
  loaded (a program whose `!Run` asks for 0.26 still gets 0.27 when it's in `!System`). The add-on
  now tells hat axes by their type (1 to 4, 0.26 only) and reads hats either way.
- **Rumble:** `SDL_GameControllerRumble` / `SDL_JoystickRumble` work on pads whose driver in
  USBJoystick 0.27 or later can rumble (it reports `Joystick_Cap_Rumble`: wired and wireless Xbox
  360 pads, PS3 and PS4 pads, the PlayStation USB adaptor). The add-on passes SDL's strengths to
  `Joystick_Rumble` with no duration; SDL stops the motors when the rumble ends, and the module
  stops them after 5 seconds if nothing does. On other pads, or an older module,
  `SDL_GameControllerHasRumble` is false.

## Tested

Quake 3 0.2.5 on RoMac, with its fake HID pad (`RUNWAY_HID_FAKE=1`): "Runway test pad" became a
game controller, and its A button and its stick drove the game. On a Pi 4 (Quake 3 0.2.7):
a Google Stadia Controller over USB worked apart from its triggers, which led to the fix above.
With the fix (0.2.8) its triggers work too, and David confirmed them on the Pi.
