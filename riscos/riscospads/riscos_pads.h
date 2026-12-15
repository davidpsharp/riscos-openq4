/*
  riscos_pads: USB game pads for SDL 2 programs on RISC OS, through Richard
  Walker's USBJoystick module and SDL's virtual joysticks.
  Copyright (C) 2026 David Sharp

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#ifndef RISCOS_PADS_H
#define RISCOS_PADS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Each pad USBJoystick has becomes an SDL game controller (a virtual
   joystick of type SDL_JOYSTICK_TYPE_GAMECONTROLLER, already in SDL's
   standard layout), with its own name and USB IDs. It works with any SDL 2
   from 2.24 that has virtual joysticks (SDL_JOYSTICK_VIRTUAL): riscos-mesa's
   shared libSDL2 in !MesaLibs, or its static libSDL2.a. Only SDL's public
   API is used.

   Call RISCOS_Pads_Poll once a frame, after SDL_Init(SDL_INIT_JOYSTICK or
   SDL_INIT_GAMECONTROLLER), before reading SDL's events: it adds and removes
   pads as they come and go (SDL_CONTROLLERDEVICEADDED / REMOVED follow, as
   for any other pad). Their sticks and buttons are read when SDL updates
   its joysticks. Without USBJoystick there are no pads, and it looks for the
   module once a second. RISCOS_Pads_Quit removes them (before SDL_Quit). */
void RISCOS_Pads_Poll(void);
void RISCOS_Pads_Quit(void);

#ifdef __cplusplus
}
#endif

#endif
