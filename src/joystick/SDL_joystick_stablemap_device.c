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

#include "SDL_internal.h"
#include "SDL_joystick_stablemap.h"
#include "SDL_sysjoystick.h"

static bool SDL_JoystickStableGUIDIsZero(const SDL_GUID *guid)
{
    static const SDL_GUID zero_guid;

    return SDL_memcmp(guid, &zero_guid, sizeof(*guid)) == 0;
}

static const char *SDL_JoystickStableGetPhysicalPort(const SDL_JoystickDevice *device)
{
    if (device->port_id && device->port_id[0] != '\0') {
        return device->port_id;
    }
    if (device->container_id && device->container_id[0] != '\0') {
        return device->container_id;
    }
    return device->path;
}

bool SDL_JoystickStableMapRecomputeJoystickDevices(SDL_JoystickStableMap *map,
                                                   SDL_JoystickDevice *devices)
{
    SDL_JoystickDevice *device;
    SDL_JoystickStableDevice *snapshot = NULL;
    int device_count = 0;
    int snapshot_count = 0;
    bool result = false;

    if (!map) {
        return false;
    }

    for (device = devices; device; device = device->next) {
        if (device->published) {
            ++device_count;
        }
    }

    snapshot = (SDL_JoystickStableDevice *)SDL_calloc((size_t)device_count ? (size_t)device_count : 1,
                                                      sizeof(*snapshot));
    if (!snapshot) {
        SDL_OutOfMemory();
        return false;
    }

    for (device = devices; device; device = device->next) {
        if (!device->published) {
            continue;
        }

        SDL_JoystickStableDevice *entry = &snapshot[snapshot_count++];
        entry->instance_id = device->instance_id;
        entry->port = SDL_JoystickStableGetPhysicalPort(device);
        entry->guid = device->guid;
        entry->has_guid = !SDL_JoystickStableGUIDIsZero(&device->guid);
        entry->discriminator = NULL;
        entry->preferred_logical_number =
            device->steam_virtual_gamepad_slot >= 0 ? device->steam_virtual_gamepad_slot : device->player_index;
    }

    result = SDL_JoystickStableMapRecompute(map, snapshot, snapshot_count);
    if (result) {
        for (device = devices; device; device = device->next) {
            if (device->published) {
                device->stable_player_index =
                    SDL_JoystickStableMapGetLogicalNumberForInstance(map, device->instance_id);
            }
        }
    }

    SDL_free(snapshot);
    return result;
}
