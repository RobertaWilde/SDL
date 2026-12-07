/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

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

#ifndef SDL_joystick_stablemap_h_
#define SDL_joystick_stablemap_h_

#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SDL_JoystickStableMap SDL_JoystickStableMap;

/* One device in a hotplug reconciliation snapshot. Strings are borrowed
 * for the duration of SDL_JoystickStableMapRecompute(). */
typedef struct SDL_JoystickStableDevice
{
    SDL_JoystickID instance_id;
    const char *port;
    SDL_GUID guid;
    bool has_guid;
    const char *discriminator;
    int preferred_logical_number;
} SDL_JoystickStableDevice;

/* A read-only view of a row in the physical-port/GUID/logical/config table.
 * String, GUID, and config pointers remain valid until the next recompute,
 * config update, or map destruction. */
typedef struct SDL_JoystickStableEntry
{
    SDL_JoystickID instance_id;
    int logical_number;
    bool active;
    bool has_guid;
    const char *port;
    const SDL_GUID *guid;
    const char *discriminator;
    const void *config;
    size_t config_size;
} SDL_JoystickStableEntry;

extern SDL_JoystickStableMap *SDL_CreateJoystickStableMap(void);
extern void SDL_DestroyJoystickStableMap(SDL_JoystickStableMap *map);

/* Reconcile the complete current device snapshot. Existing identities keep
 * their logical number and copied configuration. New identities are numbered
 * in deterministic key order within the same batch. */
extern bool SDL_JoystickStableMapRecompute(SDL_JoystickStableMap *map,
                                           const SDL_JoystickStableDevice *devices,
                                           int device_count);

/* Reconcile the published SDL_JoystickDevice linked list and cache the
 * assigned logical number in each device. */
struct SDL_JoystickDevice;
extern bool SDL_JoystickStableMapRecomputeJoystickDevices(SDL_JoystickStableMap *map,
                                                          struct SDL_JoystickDevice *devices);

extern int SDL_JoystickStableMapGetLogicalNumberForInstance(SDL_JoystickStableMap *map,
                                                           SDL_JoystickID instance_id);
extern int SDL_JoystickStableMapGetEntryCount(SDL_JoystickStableMap *map);
extern int SDL_JoystickStableMapGetActiveEntryCount(SDL_JoystickStableMap *map);
extern bool SDL_JoystickStableMapGetEntry(SDL_JoystickStableMap *map,
                                          int index,
                                          SDL_JoystickStableEntry *entry);

/* Store an opaque player configuration blob on a logical table row. The map
 * makes a private copy and carries it to the same identity on later
 * recomputations. */
extern bool SDL_JoystickStableMapSetConfig(SDL_JoystickStableMap *map,
                                           int logical_number,
                                           const void *config,
                                           size_t config_size);
extern bool SDL_JoystickStableMapGetConfig(SDL_JoystickStableMap *map,
                                           int logical_number,
                                           const void **config,
                                           size_t *config_size);

extern Uint64 SDL_JoystickStableMapGetLastRecomputeTimeNS(SDL_JoystickStableMap *map);
extern Uint64 SDL_JoystickStableMapGetLastRecomputeCostNS(SDL_JoystickStableMap *map);

#ifdef __cplusplus
}
#endif

#endif /* SDL_joystick_stablemap_h_ */
