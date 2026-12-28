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

/* The Joystick module's slot SWIs (USBJoystick 0.26, its doc.APIs section 5)
   give each pad's axes and buttons. A pad's axes are taken in HID usage
   order (X, Y, Z, Rx, Ry, Rz, ...) and its buttons in HID order, with the
   first hat or D-pad as the hat: the order SDL's macOS driver gives the same
   pads, so SDL's macOS mappings (riscos_pads_db.h) fit them. A pad with no
   mapping gets one from its axis types and DirectInput's usual button order.
   The pad then goes to SDL already in SDL's standard game controller layout,
   as a virtual joystick SDL maps automatically. */

#include <kernel.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SDL.h"
#include "riscos_pads.h"
#include "riscos_pads_db.h"

#define OS_SWINumberFromString 0x39
#define OS_ValidateAddress  0x3A

#define Joystick_Enumerate  0x43F44
#define Joystick_DeviceInfo 0x43F45
#define Joystick_AxisInfo   0x43F46
#define Joystick_AxisValues 0x43F47
#define Joystick_HatValues  0x43F48     /* USBJoystick 0.27 */
#define Joystick_Rumble     0x43F54     /* USBJoystick 0.27 */

#define Joystick_Cap_Rumble 1           /* Joystick_DeviceInfo's capabilities */

/* Joystick_AxisInfo's types: 1-4 are a hat's or D-pad's two digital axes up to
   USBJoystick 0.26; from 0.27 hats aren't axes but come from Joystick_HatValues */
#define Joystick_Axis_HatX  1
#define Joystick_Axis_HatY  2
#define Joystick_Axis_DPadX 3
#define Joystick_Axis_DPadY 4
#define Joystick_Axis_X     5
#define Joystick_Axis_Y     6
#define Joystick_Axis_Z     7
#define Joystick_Axis_RX    8
#define Joystick_Axis_RY    9
#define Joystick_Axis_RZ    10

/* The module's records (its h.Joystick); new fields only ever go at the end */
typedef struct
{
    Uint32 size;
    const char *manufacturer;
    const char *product;
    const char *serial;
    Uint32 vendor_id;
    Uint32 product_id;
    Uint32 num_axes;
    Uint32 num_buttons;
    Uint32 num_hats;
    Uint32 capabilities;
    Uint8 guid[16];             /* bytes 12 and 13: the device's version */
    Sint32 legacy_stick_number;
} pad_device_info;

typedef struct
{
    Uint32 hid_usage_page;
    Uint32 hid_usage;
    Uint32 type;
    const char *name;
    Sint32 min, mid, max;
    int is_digital;             /* up to 0.26 only: 0.27's records end before it */
} pad_axis_info;

/* Checked before anything in an answer is used, as another module can own these
   SWI numbers and answer differently (see pad_have_slot_swis) */
#define DEVICE_INFO_MIN ((int)offsetof(pad_device_info, legacy_stick_number))
#define AXIS_INFO_MIN   ((int)offsetof(pad_axis_info, is_digital))
#define RECORD_MAX      4096
#define TABLE_MAX       64      /* axes or hats */

/* Joystick_HatValues' directions: the same bits as SDL_HAT_* */
#define Joystick_Hat_Mask   15

#define MAX_SLOTS 32            /* Joystick_Enumerate's mask */
#define MAX_AXES  16
#define MAX_LINKS 40
#define NBUTTONS  (SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1)
#define NAXES     SDL_CONTROLLER_AXIS_MAX

/* One part of a mapping: an output (an SDL button, or an SDL axis or half
   of one) from an input (a button, a hat direction, or an axis or half of
   one, perhaps inverted) */
typedef struct
{
    char out_kind;              /* 'b' button, 'a' axis */
    Sint8 out_half;             /* 0 whole axis, +1 / -1 a half */
    Uint8 out_index;
    char in_kind;               /* 'b', 'h', 'a' */
    Sint8 in_half;              /* 0, +1 / -1 */
    Uint8 in_invert;
    Uint8 in_index;
    Uint8 in_hat_mask;
} pad_link;

typedef struct
{
    int present;
    int attached;
    int rumbling;               /* the last Joystick_Rumble asked for a motor to run */
    Uint16 vendor, product, version;
    SDL_JoystickID instance_id;
    char name[128];
    /* the pad's own inputs */
    int naxes;
    int axis[MAX_AXES];         /* input axis -> the module's axis index */
    Sint32 min[MAX_AXES], max[MAX_AXES];
    Uint32 type[MAX_AXES];
    int hat_x, hat_y;           /* the module's axis indices, or -1 (USBJoystick 0.26) */
    int hat_swi;                /* the hat is Joystick_HatValues' first (0.27) */
    int nbuttons;
    /* its mapping to SDL's layout */
    int nlinks;
    pad_link link[MAX_LINKS];
    Uint32 button_mask, axis_mask;
} pad;

static pad pads[MAX_SLOTS];
static int generation = -1;     /* -1: no module; -2: read again */
static Uint32 next_look;        /* when to look for the module again */

/* 1 if there are len bytes of mapped memory at p, word aligned */
static int pad_readable(const void *p, int len)
{
    _kernel_swi_regs r;
    int carry = 1;

    if (!p || ((uintptr_t)p & 3) || (uintptr_t)p + len < (uintptr_t)p)
        return 0;
    memset(&r, 0, sizeof(r));
    r.r[0] = (intptr_t)p;
    r.r[1] = (intptr_t)p + len;
    return !_kernel_swi_c(OS_ValidateAddress, &r, &r, &carry) && !carry;
}

/* 1 if a module loaded calls &43F44 Joystick_Enumerate. Other Joystick modules
   share the SWI chunk: !HID's has Joystick_Calibrate there, and can answer with
   no error and nothing useful in the registers. With both loaded the name is
   found but the other may still get the calls, so the answers are checked too. */
static int pad_have_slot_swis(void)
{
    _kernel_swi_regs r;

    memset(&r, 0, sizeof(r));
    r.r[1] = (intptr_t)"Joystick_Enumerate";
    return !_kernel_swi(OS_SWINumberFromString, &r, &r) && r.r[0] == Joystick_Enumerate;
}

/* A slot SWI, with the registers it doesn't write 0 rather than whatever was on
   the stack */
static int pad_swi(int swi, int slot, _kernel_swi_regs *r)
{
    memset(r, 0, sizeof(*r));
    r->r[0] = slot;
    return !_kernel_swi(swi, r, r);
}

/* Joystick_AxisInfo: R1 the size of a record, R2 how many, R3 the first. 0 if the
   answer isn't that, or can't all be read. */
static int pad_axis_table(int slot, _kernel_swi_regs *r)
{
    return pad_swi(Joystick_AxisInfo, slot, r) &&
           r->r[1] >= AXIS_INFO_MIN && r->r[1] <= RECORD_MAX &&
           r->r[2] >= 0 && r->r[2] <= TABLE_MAX &&
           (r->r[2] == 0 || pad_readable((const void *)r->r[3], (int)(r->r[1] * r->r[2])));
}

/* The first hat's directions, or -1 if there is no hat */
static int pad_hat(int slot)
{
    _kernel_swi_regs r;

    if (!pad_swi(Joystick_HatValues, slot, &r) || r.r[2] <= 0 || r.r[2] > TABLE_MAX ||
        !pad_readable((const void *)r.r[3], (int)sizeof(Uint32)))
        return -1;
    return (int)(*(const Uint32 *)r.r[3] & Joystick_Hat_Mask);
}

static int pad_info(int slot, const pad_device_info **info)
{
    _kernel_swi_regs r;
    const pad_device_info *d;

    if (!pad_swi(Joystick_DeviceInfo, slot, &r))
        return 0;
    d = (const pad_device_info *)r.r[2];
    if (!pad_readable(d, DEVICE_INFO_MIN))
        return 0;   /* not USBJoystick's answer */
    *info = d;
    return 1;
}

static int pad_has_hat(const pad *p)
{
    return p->hat_swi || p->hat_x >= 0;
}

/* Reads a slot's axes: the analogue ones in HID usage order, and the first
   hat or D-pad (two digital axes up to USBJoystick 0.26; from 0.27 a hat read
   with Joystick_HatValues). */
static void pad_read_axes(int slot, pad *p)
{
    _kernel_swi_regs r;
    const Uint8 *records;
    int size, count, i, j, hat_x = -1, hat_y = -1, dpad_x = -1, dpad_y = -1;
    Uint32 key[MAX_AXES];

    p->naxes = 0;
    p->hat_x = p->hat_y = -1;
    p->hat_swi = 0;
    if (!pad_axis_table(slot, &r))
        return;
    size = r.r[1];
    count = r.r[2];
    records = (const Uint8 *)r.r[3];

    for (i = 0; i < count; i++) {
        const pad_axis_info *a = (const pad_axis_info *)(records + i * size);
        Uint32 k;

        /* the type, not is_digital, which 0.27's shorter records don't have */
        if (a->type >= Joystick_Axis_HatX && a->type <= Joystick_Axis_DPadY) {
            if (a->type == Joystick_Axis_HatX && hat_x < 0) hat_x = i;
            else if (a->type == Joystick_Axis_HatY && hat_y < 0) hat_y = i;
            else if (a->type == Joystick_Axis_DPadX && dpad_x < 0) dpad_x = i;
            else if (a->type == Joystick_Axis_DPadY && dpad_y < 0) dpad_y = i;
            continue;
        }
        if (p->naxes == MAX_AXES || a->max <= a->min)
            continue;
        /* insertion sort by usage page and usage, keeping the module's order
           for equal ones */
        k = (a->hid_usage_page << 16) | (a->hid_usage & 0xFFFF);
        for (j = p->naxes; j > 0 && key[j - 1] > k; j--) {
            key[j] = key[j - 1];
            p->axis[j] = p->axis[j - 1];
            p->min[j] = p->min[j - 1];
            p->max[j] = p->max[j - 1];
            p->type[j] = p->type[j - 1];
        }
        key[j] = k;
        p->axis[j] = i;
        p->min[j] = a->min;
        p->max[j] = a->max;
        p->type[j] = a->type;
        p->naxes++;
    }
    if (hat_x >= 0 && hat_y >= 0) {
        p->hat_x = hat_x;
        p->hat_y = hat_y;
    } else if (dpad_x >= 0 && dpad_y >= 0) {
        p->hat_x = dpad_x;
        p->hat_y = dpad_y;
    } else {
        if (pad_hat(slot) >= 0)
            p->hat_swi = 1;
    }
}

static void pad_add_link(pad *p, char out_kind, int out_half, int out_index,
                         char in_kind, int in_half, int in_invert, int in_index, int hat_mask)
{
    pad_link *l;

    if (p->nlinks == MAX_LINKS)
        return;
    if (in_kind == 'b' && in_index >= p->nbuttons)
        return;
    if (in_kind == 'a' && in_index >= p->naxes)
        return;
    if (in_kind == 'h' && (in_index != 0 || !pad_has_hat(p)))
        return;
    l = &p->link[p->nlinks++];
    l->out_kind = out_kind;
    l->out_half = (Sint8)out_half;
    l->out_index = (Uint8)out_index;
    l->in_kind = in_kind;
    l->in_half = (Sint8)in_half;
    l->in_invert = (Uint8)in_invert;
    l->in_index = (Uint8)in_index;
    l->in_hat_mask = (Uint8)hat_mask;
    if (out_kind == 'b')
        p->button_mask |= 1u << out_index;
    else
        p->axis_mask |= 1u << out_index;
}

/* Reads an SDL mapping string's fields after the GUID and name
   ("a:b0,leftx:a0,dpup:h0.1,lefttrigger:+a2,..."). */
static void pad_parse_mapping(pad *p, const char *fields)
{
    char key[32], value[32];

    while (*fields) {
        const char *colon = strchr(fields, ':'), *comma;
        const char *k, *v;
        int out_half = 0, in_half = 0, in_invert = 0, n;
        size_t klen, vlen;

        if (!colon)
            break;
        comma = strchr(colon, ',');
        if (!comma)
            comma = colon + strlen(colon);
        klen = (size_t)(colon - fields);
        vlen = (size_t)(comma - colon - 1);
        if (klen < sizeof(key) && vlen < sizeof(value)) {
            memcpy(key, fields, klen);
            key[klen] = '\0';
            memcpy(value, colon + 1, vlen);
            value[vlen] = '\0';
            k = key;
            v = value;
            if (*k == '+' || *k == '-')
                out_half = *k++ == '+' ? 1 : -1;
            if (*v == '+' || *v == '-')
                in_half = *v++ == '+' ? 1 : -1;
            if (vlen > 0 && value[vlen - 1] == '~') {
                in_invert = 1;
                value[vlen - 1] = '\0';
            }
            if (strcmp(k, "platform") != 0 && strcmp(k, "hint") != 0) {
                SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(k);
                SDL_GameControllerAxis a = SDL_GameControllerGetAxisFromString(k);
                char out_kind = 0;
                int out_index = 0;

                if (b != SDL_CONTROLLER_BUTTON_INVALID && b < NBUTTONS) {
                    out_kind = 'b';
                    out_index = b;
                } else if (a != SDL_CONTROLLER_AXIS_INVALID) {
                    out_kind = 'a';
                    out_index = a;
                }
                if (out_kind && v[0] == 'b' && sscanf(v + 1, "%d", &n) == 1) {
                    pad_add_link(p, out_kind, out_half, out_index, 'b', 0, 0, n, 0);
                } else if (out_kind && v[0] == 'a' && sscanf(v + 1, "%d", &n) == 1) {
                    pad_add_link(p, out_kind, out_half, out_index, 'a', in_half, in_invert, n, 0);
                } else if (out_kind && v[0] == 'h') {
                    int hat, mask;
                    if (sscanf(v + 1, "%d.%d", &hat, &mask) == 2)
                        pad_add_link(p, out_kind, out_half, out_index, 'h', 0, 0, hat, mask);
                }
            }
        }
        fields = *comma ? comma + 1 : comma;
    }
}

/* RISCOSPads$Debug set: what each pad reports, the mapping chosen, and
   its raw axis values as they change, to stderr */
static int pad_debug(void)
{
    static int debug = -1;
    if (debug < 0) {
        const char *v = getenv("RISCOSPads$Debug");
        debug = v && *v;
    }
    return debug;
}

/* Pads that USBJoystick reports differently from SDL's macOS driver, as
   mappings in SDL's form (vendor and product; any version). Checked first.
   - Google Stadia Controller: USBJoystick 0.26 gives its analogue triggers
     (Simulation page Accelerator and Brake) only as buttons 18 (right) and
     19 (left), not as axes 4 and 5. */
static const char *const riscos_pads_fixes[] = {
    "03000000d11800000094000000000000,Google Stadia Controller,a:b0,b:b1,back:b6,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,guide:b8,leftshoulder:b4,leftstick:b9,lefttrigger:b19,leftx:a0,lefty:a1,rightshoulder:b5,rightstick:b10,righttrigger:b18,rightx:a2,righty:a3,start:b7,x:b2,y:b3,",
    NULL
};

/* USBJoystick reads Xbox 360 and Xbox One pads itself (they aren't HID),
   always in one layout: buttons A, B, X, Y, LB, RB, Back, Start, the stick
   clicks, then Guide (360 only); the D-pad as a hat; signed 16-bit sticks
   with up positive; triggers on Z and Rz from 0. SDL's macOS mappings for
   these pads expect the macOS driver's different layout (the D-pad as
   buttons 11-14, Y down positive), so these pads get this mapping instead.
   The axes are in usage order: X, Y, Z, Rx, Ry, Rz. */
static const char pad_xbox_fields[] =
    "a:b0,b:b1,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,back:b6,start:b7,"
    "leftstick:b8,rightstick:b9,guide:b10,dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,"
    "leftx:a0,lefty:a1~,lefttrigger:a2,rightx:a3,righty:a4~,righttrigger:a5,";

static int pad_xbox_layout(const pad *p)
{
    static const Uint32 types[6] = { Joystick_Axis_X, Joystick_Axis_Y, Joystick_Axis_Z,
                                     Joystick_Axis_RX, Joystick_Axis_RY, Joystick_Axis_RZ };
    int i;

    if (p->naxes != 6 || p->nbuttons < 10 || !pad_has_hat(p))
        return 0;
    for (i = 0; i < 6; i++)
        if (p->type[i] != types[i])
            return 0;
    return p->min[0] == -32768 && p->max[0] == 32767 && p->min[2] == 0 && p->min[5] == 0;
}

/* SDL's mapping for the pad, by USB IDs (and version if one matches); the
   name it gives goes in name. */
static const char *pad_find_mapping(const pad *p, char *name, size_t name_size)
{
    char want[33];
    const char *best = NULL;
    int i, best_fixed = 0;

    /* SDL's GUID for a USB HID device on macOS: bus, CRC (0), vendor,
       product and version, 16 bits each and little endian, with gaps */
    snprintf(want, sizeof(want), "03000000%02x%02x0000%02x%02x0000%02x%02x0000",
             p->vendor & 0xFF, p->vendor >> 8, p->product & 0xFF, p->product >> 8,
             p->version & 0xFF, p->version >> 8);
    for (i = 0; riscos_pads_fixes[i]; i++) {
        if (strncmp(riscos_pads_fixes[i], want, 24) == 0) {
            best = riscos_pads_fixes[i];
            best_fixed = 1;
            break;
        }
    }
    for (i = 0; !best_fixed && riscos_pads_mappings[i]; i++) {
        const char *m = riscos_pads_mappings[i];
        if (strncmp(m, want, 32) == 0) {
            best = m;
            break;
        }
        if (!best && strncmp(m, want, 24) == 0)
            best = m;           /* the same pad, another version */
    }
    if (best) {
        const char *n = best + 33, *end = strchr(n, ',');
        size_t len = end ? (size_t)(end - n) : 0;
        if (len >= name_size)
            len = name_size - 1;
        memcpy(name, n, len);
        name[len] = '\0';
        return end ? end + 1 : NULL;
    }
    return NULL;
}

/* For a pad SDL doesn't know: the sticks from the axis types, and the
   buttons in DirectInput's usual order (1-4 the face buttons, then L1, R1,
   L2, R2, Select, Start, L3, R3). */
static void pad_generic_mapping(pad *p)
{
    int i, x = -1, y = -1, z = -1, rx = -1, ry = -1, rz = -1;
    static const int buttons[] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
        SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
        SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, -1, -1, SDL_CONTROLLER_BUTTON_BACK,
        SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK,
        SDL_CONTROLLER_BUTTON_RIGHTSTICK
    };

    for (i = 0; i < p->naxes; i++) {
        int *which = p->type[i] == Joystick_Axis_X ? &x : p->type[i] == Joystick_Axis_Y ? &y :
                     p->type[i] == Joystick_Axis_Z ? &z : p->type[i] == Joystick_Axis_RX ? &rx :
                     p->type[i] == Joystick_Axis_RY ? &ry : p->type[i] == Joystick_Axis_RZ ? &rz : NULL;
        if (which && *which < 0)
            *which = i;
    }
    for (i = 0; i < (int)SDL_arraysize(buttons); i++)
        if (buttons[i] >= 0)
            pad_add_link(p, 'b', 0, buttons[i], 'b', 0, 0, i, 0);
    if (x >= 0) pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_LEFTX, 'a', 0, 0, x, 0);
    if (y >= 0) pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_LEFTY, 'a', 0, 0, y, 0);
    if (z >= 0 && rz >= 0 && (rx < 0 || ry < 0)) {
        /* the right stick on Z and Rz, as most DirectInput pads have it */
        pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_RIGHTX, 'a', 0, 0, z, 0);
        pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_RIGHTY, 'a', 0, 0, rz, 0);
        pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 'b', 0, 0, 6, 0);
        pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 'b', 0, 0, 7, 0);
    } else {
        if (rx >= 0) pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_RIGHTX, 'a', 0, 0, rx, 0);
        if (ry >= 0) pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_RIGHTY, 'a', 0, 0, ry, 0);
        if (z >= 0 && rz >= 0) {
            pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 'a', 0, 0, z, 0);
            pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 'a', 0, 0, rz, 0);
        } else {
            pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERLEFT, 'b', 0, 0, 6, 0);
            pad_add_link(p, 'a', 0, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 'b', 0, 0, 7, 0);
        }
    }
    pad_add_link(p, 'b', 0, SDL_CONTROLLER_BUTTON_DPAD_UP, 'h', 0, 0, 0, SDL_HAT_UP);
    pad_add_link(p, 'b', 0, SDL_CONTROLLER_BUTTON_DPAD_DOWN, 'h', 0, 0, 0, SDL_HAT_DOWN);
    pad_add_link(p, 'b', 0, SDL_CONTROLLER_BUTTON_DPAD_LEFT, 'h', 0, 0, 0, SDL_HAT_LEFT);
    pad_add_link(p, 'b', 0, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 'h', 0, 0, 0, SDL_HAT_RIGHT);
}

/* Called by SDL as it updates its joysticks: reads the pad and gives SDL
   its sticks and buttons in SDL's layout. */
static void SDLCALL pad_update(void *userdata)
{
    pad *p = (pad *)userdata;
    SDL_Joystick *joystick = SDL_JoystickFromInstanceID(p->instance_id);
    _kernel_swi_regs r;
    const Sint32 *values;
    Uint32 buttons;
    Sint16 in[MAX_AXES];
    Sint32 out[NAXES];
    Uint8 pressed[NBUTTONS];
    Uint8 hat = SDL_HAT_CENTERED;
    int i, n, count, slot = (int)(p - pads);

    if (!joystick || !p->present)
        return;
    if (!pad_swi(Joystick_AxisValues, slot, &r))
        return;     /* gone: RISCOS_Pads_Poll sees that */
    count = r.r[2];
    if (count < 0 || count > TABLE_MAX ||
        (count > 0 && !pad_readable((const void *)r.r[3], count * (int)sizeof(Sint32))))
        return;     /* another module's answer */
    values = (const Sint32 *)r.r[3];
    buttons = (Uint32)r.r[4];
    if (pad_debug()) {
        static Sint32 last[MAX_SLOTS][MAX_AXES];
        static Uint32 last_buttons[MAX_SLOTS];
        int changed = buttons != last_buttons[slot];
        for (i = 0; i < count && i < MAX_AXES; i++)
            if (values[i] - last[slot][i] > 8 || last[slot][i] - values[i] > 8)
                changed = 1;
        if (changed) {
            fprintf(stderr, "riscospads: slot %d buttons %08x axes", slot, (unsigned)buttons);
            for (i = 0; i < count && i < MAX_AXES; i++) {
                fprintf(stderr, " %d", (int)values[i]);
                last[slot][i] = values[i];
            }
            fprintf(stderr, "\n");
            last_buttons[slot] = buttons;
        }
    }

    for (i = 0; i < p->naxes; i++) {
        Sint64 v = 0;
        if (p->axis[i] < count) {
            v = values[p->axis[i]];
            v = (v - p->min[i]) * 65535 / (p->max[i] - p->min[i]) - 32768;
        }
        in[i] = (Sint16)SDL_clamp(v, -32768, 32767);
    }
    if (p->hat_x >= 0 && p->hat_x < count && p->hat_y < count) {
        Sint32 x = values[p->hat_x], y = values[p->hat_y];
        if (x < 0) hat |= SDL_HAT_LEFT; else if (x > 0) hat |= SDL_HAT_RIGHT;
        if (y < 0) hat |= SDL_HAT_UP; else if (y > 0) hat |= SDL_HAT_DOWN;
    } else if (p->hat_swi) {
        int h = pad_hat(slot);
        if (h > 0)
            hat = (Uint8)h;
        if (pad_debug() && hat) fprintf(stderr, "riscospads: slot %d hat %x\n", slot, (unsigned)hat);
    }

    for (i = 0; i < NAXES; i++)
        out[i] = (i == SDL_CONTROLLER_AXIS_TRIGGERLEFT || i == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) ? -32768 : 0;
    memset(pressed, 0, sizeof(pressed));

    for (i = 0; i < p->nlinks; i++) {
        const pad_link *l = &p->link[i];
        Sint32 v;               /* the input as an axis, -32768 to 32767 */
        int on;                 /* the input as a button */

        if (l->in_kind == 'b') {
            on = (buttons >> l->in_index) & 1;
            v = on ? 32767 : -32768;
        } else if (l->in_kind == 'h') {
            on = (hat & l->in_hat_mask) != 0;
            v = on ? 32767 : -32768;
        } else {
            v = in[l->in_index];
            if (l->in_half > 0)
                v = v > 0 ? v * 2 - 32768 : -32768;     /* 0..max as the whole range */
            else if (l->in_half < 0)
                v = v < 0 ? -v * 2 - 32769 : -32768;
            if (l->in_invert)
                v = -v - 1;
            on = l->in_half ? v > 0 : v > 16384;
        }
        if (l->out_kind == 'b') {
            if (on)
                pressed[l->out_index] = 1;
        } else if (l->out_half > 0) {
            if (on || l->in_kind == 'a')
                out[l->out_index] = l->in_kind == 'a' ? (v + 32768) / 2 : 32767;
        } else if (l->out_half < 0) {
            if (on || l->in_kind == 'a')
                out[l->out_index] = l->in_kind == 'a' ? -((v + 32768) / 2) - 1 : -32768;
        } else if (l->in_kind == 'a' ||
                   l->out_index == SDL_CONTROLLER_AXIS_TRIGGERLEFT ||
                   l->out_index == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
            out[l->out_index] = v;
        } else if (on) {
            out[l->out_index] = 32767;
        }
    }

    /* SDL numbers a virtual pad's axes and buttons by counting only those
       in its masks (its mapping for a pad without Guide, say, has Start as
       button 5, not 6), so count them the same way */
    for (i = 0, n = 0; i < NAXES; i++)
        if (p->axis_mask & (1u << i))
            SDL_JoystickSetVirtualAxis(joystick, n++, (Sint16)SDL_clamp(out[i], -32768, 32767));
    for (i = 0, n = 0; i < NBUTTONS; i++)
        if (p->button_mask & (1u << i))
            SDL_JoystickSetVirtualButton(joystick, n++, pressed[i] ? SDL_PRESSED : SDL_RELEASED);
}

/* SDL's device index for the pad, or -1 */
static int pad_device_index(const pad *p)
{
    int i, n = SDL_NumJoysticks();
    for (i = 0; i < n; i++)
        if (SDL_JoystickGetDeviceInstanceID(i) == p->instance_id)
            return i;
    return -1;
}

/* Stops the pad's motors if a rumble is running: when a pad goes or the
   game quits, SDL may never send its 0, 0 (a rumble cut short), and some
   pads (Xbox One) keep the last strengths for minutes if no stop comes */
static void pad_quiet(pad *p)
{
    _kernel_swi_regs r;

    if (!p->rumbling)
        return;
    p->rumbling = 0;
    r.r[0] = (int)(p - pads);
    r.r[1] = r.r[2] = r.r[3] = r.r[4] = r.r[5] = 0;
    _kernel_swi(Joystick_Rumble, &r, &r);   /* the slot may already be gone */
}

static void pad_remove(pad *p)
{
    pad_quiet(p);
    if (p->attached) {
        int index = pad_device_index(p);
        if (index >= 0)
            SDL_JoystickDetachVirtual(index);
    }
    memset(p, 0, sizeof(*p));
}

/* SDL_JoystickRumble / SDL_GameControllerRumble: SDL times the rumble and
   sends 0, 0 when it's over, so the module's own duration is 0 ("until told
   otherwise", which it still stops after Joystick_Rumble_MaxDuration, 5 s) */
static int SDLCALL pad_rumble(void *userdata, Uint16 low, Uint16 high)
{
    pad *p = (pad *)userdata;
    _kernel_swi_regs r;

    r.r[0] = (int)(p - pads);
    r.r[1] = low;
    r.r[2] = high;
    r.r[3] = 0;
    r.r[4] = 0;
    r.r[5] = 0;
    if (pad_debug())
        fprintf(stderr, "riscospads: slot %d rumble %u %u\n", r.r[0], (unsigned)low, (unsigned)high);
    if (_kernel_swi(Joystick_Rumble, &r, &r))
        return SDL_Unsupported();
    p->rumbling = low || high;
    return 0;
}

static void pad_add(int slot, const pad_device_info *info, Uint16 version)
{
    pad *p = &pads[slot];
    SDL_VirtualJoystickDesc desc;
    const char *fields;
    int index;

    memset(p, 0, sizeof(*p));
    p->present = 1;
    p->vendor = (Uint16)info->vendor_id;
    p->product = (Uint16)info->product_id;
    p->version = version;
    p->nbuttons = info->num_buttons < 32 ? (int)info->num_buttons : 32;
    pad_read_axes(slot, p);

    fields = pad_find_mapping(p, p->name, sizeof(p->name));
    if (pad_xbox_layout(p)) {
        if (!fields)
            snprintf(p->name, sizeof(p->name), "%s",
                     info->product && *info->product ? info->product : "Xbox controller");
        fields = pad_xbox_fields;
    }
    if (pad_debug()) {
        _kernel_swi_regs r;
        int i;
        fprintf(stderr, "riscospads: slot %d: %s, USB %04x:%04x version %04x, %d buttons, %d axes\n",
                slot, info->product ? info->product : "?", p->vendor, p->product, p->version,
                (int)info->num_buttons, (int)info->num_axes);
        fprintf(stderr, "riscospads: mapping: %s\n", fields ? fields : "none (generic)");
        if (pad_axis_table(slot, &r)) {
            for (i = 0; i < r.r[2]; i++) {
                const pad_axis_info *a = (const pad_axis_info *)((const Uint8 *)r.r[3] + i * r.r[1]);
                fprintf(stderr, "riscospads:   module axis %d: page %x usage %x type %u %s min %d mid %d max %d%s\n",
                        i, (unsigned)a->hid_usage_page, (unsigned)a->hid_usage, (unsigned)a->type,
                        a->name ? a->name : "", (int)a->min, (int)a->mid, (int)a->max,
                        r.r[1] >= (int)sizeof(pad_axis_info) && a->is_digital ? " digital" : "");
            }
        }
        for (i = 0; i < p->naxes; i++)
            fprintf(stderr, "riscospads:   a%d = module axis %d\n", i, p->axis[i]);
        if (p->hat_swi)
            fprintf(stderr, "riscospads:   hat = Joystick_HatValues' first\n");
        else
            fprintf(stderr, "riscospads:   hat = module axes %d, %d\n", p->hat_x, p->hat_y);
    }
    if (fields) {
        pad_parse_mapping(p, fields);
    } else {
        const char *product = info->product && *info->product ? info->product : "USB game pad";
        snprintf(p->name, sizeof(p->name), "%s", product);
        if (p->naxes < 2 || p->nbuttons < 4)
            return;     /* not much of a game pad: present, but not given to SDL */
        pad_generic_mapping(p);
    }

    SDL_zero(desc);
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = NAXES;
    desc.nbuttons = NBUTTONS;
    desc.vendor_id = p->vendor;
    desc.product_id = p->product;
    desc.button_mask = p->button_mask;
    desc.axis_mask = p->axis_mask;
    desc.name = p->name;
    desc.userdata = p;
    desc.Update = pad_update;
    if (info->capabilities & Joystick_Cap_Rumble)
        desc.Rumble = pad_rumble;
    index = SDL_JoystickAttachVirtualEx(&desc);
    if (index >= 0) {
        p->instance_id = SDL_JoystickGetDeviceInstanceID(index);
        p->attached = 1;
    }
}

void RISCOS_Pads_Poll(void)
{
    _kernel_swi_regs r;
    Uint32 mask;
    int slot;

    if (!SDL_WasInit(SDL_INIT_JOYSTICK))
        return;
    /* SDL's joysticks were shut down and started again (without
       RISCOS_Pads_Quit): its virtual ones went with them, so add them again */
    for (slot = 0; slot < MAX_SLOTS; slot++) {
        if (pads[slot].attached && pad_device_index(&pads[slot]) < 0) {
            memset(&pads[slot], 0, sizeof(pads[slot]));
            generation = -2;
        }
    }
    if (generation == -1 && !SDL_TICKS_PASSED(SDL_GetTicks(), next_look))
        return;
    if (!pad_have_slot_swis() || !pad_swi(Joystick_Enumerate, 0, &r)) {
        /* no Joystick module, or one without the slot SWIs */
        for (slot = 0; slot < MAX_SLOTS; slot++)
            if (pads[slot].present)
                pad_remove(&pads[slot]);
        generation = -1;
        next_look = SDL_GetTicks() + 1000;
        return;
    }
    if (r.r[1] == generation)
        return;
    generation = r.r[1];
    mask = (Uint32)r.r[0];

    for (slot = 0; slot < MAX_SLOTS; slot++) {
        pad *p = &pads[slot];
        const pad_device_info *info = NULL;
        Uint16 version;

        if (!(mask & (1u << slot)) || !pad_info(slot, &info)) {
            if (p->present)
                pad_remove(p);
            continue;
        }
        version = (Uint16)(info->guid[12] | (info->guid[13] << 8));
        if (p->present) {
            if (p->vendor == info->vendor_id && p->product == info->product_id && p->version == version)
                continue;   /* the same pad as before */
            pad_remove(p);  /* another one in its slot */
        }
        pad_add(slot, info, version);
    }
}

void RISCOS_Pads_Quit(void)
{
    int slot;

    for (slot = 0; slot < MAX_SLOTS; slot++)
        pad_quiet(&pads[slot]);
    if (SDL_WasInit(SDL_INIT_JOYSTICK))
        for (slot = 0; slot < MAX_SLOTS; slot++)
            if (pads[slot].present)
                pad_remove(&pads[slot]);
    memset(pads, 0, sizeof(pads));
    generation = -1;
    next_look = 0;
}
