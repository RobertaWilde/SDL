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

#include "SDL_joystick_stablemap.h"

typedef struct SDL_JoystickStableRow
{
    char *port;
    char *discriminator;
    SDL_GUID guid;
    bool has_guid;
    SDL_JoystickID instance_id;
    SDL_JoystickID last_instance_id;
    int logical_number;
    bool active;
    void *config;
    size_t config_size;
} SDL_JoystickStableRow;

struct SDL_JoystickStableMap
{
    SDL_JoystickStableRow *rows;
    int row_count;
    int row_capacity;
    Uint64 last_recompute_time_ns;
    Uint64 last_recompute_cost_ns;
};

static bool SDL_JoystickStableKeyEqual(const SDL_JoystickStableRow *row,
                                       const SDL_JoystickStableDevice *device)
{
    const char *row_port = row->port ? row->port : "";
    const char *device_port = device->port ? device->port : "";
    const char *row_discriminator = row->discriminator ? row->discriminator : "";
    const char *device_discriminator = device->discriminator ? device->discriminator : "";

    if (SDL_strcmp(row_port, device_port) != 0) {
        return false;
    }
    if (row->has_guid != device->has_guid) {
        return false;
    }
    if (device->has_guid && SDL_memcmp(&row->guid, &device->guid, sizeof(row->guid)) != 0) {
        return false;
    }
    return SDL_strcmp(row_discriminator, device_discriminator) == 0;
}

static int SDLCALL SDL_JoystickStableCompareNewDevices(void *userdata,
                                                       const void *a,
                                                       const void *b)
{
    const SDL_JoystickStableDevice *devices = (const SDL_JoystickStableDevice *)userdata;
    const int index_a = *(const int *)a;
    const int index_b = *(const int *)b;
    const SDL_JoystickStableDevice *a_device = &devices[index_a];
    const SDL_JoystickStableDevice *b_device = &devices[index_b];
    const char *a_port = a_device->port ? a_device->port : "";
    const char *b_port = b_device->port ? b_device->port : "";
    int result = SDL_strcmp(a_port, b_port);

    if (result != 0) {
        return result < 0 ? -1 : 1;
    }

    if (a_device->has_guid != b_device->has_guid) {
        return a_device->has_guid ? -1 : 1;
    }
    if (a_device->has_guid) {
        result = SDL_memcmp(&a_device->guid, &b_device->guid, sizeof(a_device->guid));
        if (result != 0) {
            return result < 0 ? -1 : 1;
        }
    }

    const char *a_discriminator = a_device->discriminator ? a_device->discriminator : "";
    const char *b_discriminator = b_device->discriminator ? b_device->discriminator : "";
    result = SDL_strcmp(a_discriminator, b_discriminator);
    if (result != 0) {
        return result < 0 ? -1 : 1;
    }

    if (a_device->instance_id < b_device->instance_id) {
        return -1;
    }
    if (a_device->instance_id > b_device->instance_id) {
        return 1;
    }
    return 0;
}

static bool SDL_JoystickStableMapEnsureCapacity(SDL_JoystickStableMap *map, int extra_rows)
{
    if (map->row_count + extra_rows <= map->row_capacity) {
        return true;
    }

    int new_capacity = map->row_capacity ? map->row_capacity * 2 : 16;
    while (new_capacity < map->row_count + extra_rows) {
        new_capacity *= 2;
    }

    SDL_JoystickStableRow *new_rows = (SDL_JoystickStableRow *)SDL_realloc(
        map->rows, (size_t)new_capacity * sizeof(*new_rows));
    if (!new_rows) {
        return false;
    }

    map->rows = new_rows;
    map->row_capacity = new_capacity;
    return true;
}

static bool SDL_JoystickStableLogicalNumberUsed(const SDL_JoystickStableMap *map,
                                               int logical_number,
                                               const SDL_JoystickStableRow *ignore_row)
{
    for (int i = 0; i < map->row_count; ++i) {
        const SDL_JoystickStableRow *row = &map->rows[i];
        if (row != ignore_row && row->logical_number == logical_number) {
            return true;
        }
    }
    return false;
}

static bool SDL_JoystickStableBatchPrefersNumber(const SDL_JoystickStableDevice *devices,
                                                 const int *new_indices,
                                                 int new_count,
                                                 int logical_number)
{
    for (int i = 0; i < new_count; ++i) {
        int device_index = new_indices[i];
        if (devices[device_index].preferred_logical_number == logical_number) {
            return true;
        }
    }
    return false;
}

static int SDL_JoystickStableAllocateLogicalNumber(SDL_JoystickStableMap *map,
                                                   int preferred_logical_number,
                                                   const SDL_JoystickStableDevice *devices,
                                                   const int *new_indices,
                                                   int new_count)
{
    if (preferred_logical_number >= 0 &&
        !SDL_JoystickStableLogicalNumberUsed(map, preferred_logical_number, NULL)) {
        return preferred_logical_number;
    }

    int logical_number = 0;
    while (SDL_JoystickStableLogicalNumberUsed(map, logical_number, NULL) ||
           SDL_JoystickStableBatchPrefersNumber(devices, new_indices, new_count, logical_number)) {
        ++logical_number;
    }
    return logical_number;
}

static bool SDL_JoystickStableRowInitialize(SDL_JoystickStableRow *row,
                                            const SDL_JoystickStableDevice *device,
                                            int logical_number)
{
    SDL_zero(*row);
    row->logical_number = logical_number;
    row->instance_id = device->instance_id;
    row->last_instance_id = device->instance_id;
    row->guid = device->guid;
    row->has_guid = device->has_guid;
    row->active = true;

    row->port = SDL_strdup(device->port ? device->port : "");
    if (!row->port) {
        return false;
    }

    if (device->discriminator) {
        row->discriminator = SDL_strdup(device->discriminator);
        if (!row->discriminator) {
            SDL_free(row->port);
            row->port = NULL;
            return false;
        }
    }
    return true;
}

SDL_JoystickStableMap *SDL_CreateJoystickStableMap(void)
{
    SDL_JoystickStableMap *map = (SDL_JoystickStableMap *)SDL_calloc(1, sizeof(*map));
    if (!map) {
        return NULL;
    }
    return map;
}

void SDL_DestroyJoystickStableMap(SDL_JoystickStableMap *map)
{
    if (!map) {
        return;
    }

    for (int i = 0; i < map->row_count; ++i) {
        SDL_free(map->rows[i].port);
        SDL_free(map->rows[i].discriminator);
        SDL_free(map->rows[i].config);
    }
    SDL_free(map->rows);
    SDL_free(map);
}

bool SDL_JoystickStableMapRecompute(SDL_JoystickStableMap *map,
                                    const SDL_JoystickStableDevice *devices,
                                    int device_count)
{
    Uint64 start_time = SDL_GetTicksNS();
    bool result = false;
    bool *matched = NULL;
    int *new_indices = NULL;
    int new_count = 0;

    if (!map) {
        return false;
    }
    if (device_count < 0 || (device_count > 0 && !devices)) {
        SDL_InvalidParamError("map/devices");
        return false;
    }

    for (int i = 0; i < map->row_count; ++i) {
        map->rows[i].active = false;
        map->rows[i].instance_id = 0;
    }

    matched = (bool *)SDL_calloc((size_t)device_count ? (size_t)device_count : 1, sizeof(*matched));
    new_indices = (int *)SDL_malloc((size_t)device_count ? (size_t)device_count * sizeof(*new_indices) : 1);
    if (!matched || !new_indices) {
        SDL_OutOfMemory();
        goto done;
    }

    /* Match the complete snapshot against persistent identity rows. Prefer
     * the row that held this instance in the previous snapshot so duplicate
     * identities on consecutive snapshots do not swap their configurations. */
    for (int i = 0; i < device_count; ++i) {
        const SDL_JoystickStableDevice *device = &devices[i];
        for (int j = 0; j < map->row_count; ++j) {
            SDL_JoystickStableRow *row = &map->rows[j];
            if (!row->active &&
                row->last_instance_id == device->instance_id &&
                SDL_JoystickStableKeyEqual(row, device)) {
                row->active = true;
                row->instance_id = device->instance_id;
                row->last_instance_id = device->instance_id;
                matched[i] = true;
                break;
            }
        }

        if (!matched[i]) {
            for (int j = 0; j < map->row_count; ++j) {
                SDL_JoystickStableRow *row = &map->rows[j];
                if (!row->active && SDL_JoystickStableKeyEqual(row, device)) {
                    row->active = true;
                    row->instance_id = device->instance_id;
                    row->last_instance_id = device->instance_id;
                    matched[i] = true;
                    break;
                }
            }
        }

        if (!matched[i]) {
            new_indices[new_count++] = i;
        }
    }

    /* A batch can contain several simultaneously discovered devices. Sort
     * only the new identities so their logical numbers do not depend on
     * driver enumeration or event-list order. */
    if (new_count > 1) {
        SDL_qsort_r(new_indices, (size_t)new_count, sizeof(*new_indices),
                    SDL_JoystickStableCompareNewDevices, (void *)devices);
    }

    for (int i = 0; i < new_count; ++i) {
        const SDL_JoystickStableDevice *device = &devices[new_indices[i]];
        int logical_number = SDL_JoystickStableAllocateLogicalNumber(map,
                                                                       device->preferred_logical_number,
                                                                       devices,
                                                                       new_indices,
                                                                       new_count);
        if (!SDL_JoystickStableMapEnsureCapacity(map, 1)) {
            SDL_OutOfMemory();
            goto done;
        }

        SDL_JoystickStableRow *row = &map->rows[map->row_count];
        if (!SDL_JoystickStableRowInitialize(row, device, logical_number)) {
            SDL_OutOfMemory();
            goto done;
        }
        ++map->row_count;
    }

    result = true;

done:
    map->last_recompute_time_ns = SDL_GetTicksNS();
    map->last_recompute_cost_ns = map->last_recompute_time_ns - start_time;
    SDL_free(matched);
    SDL_free(new_indices);
    return result;
}

int SDL_JoystickStableMapGetLogicalNumberForInstance(SDL_JoystickStableMap *map,
                                                     SDL_JoystickID instance_id)
{
    if (!map || instance_id == 0) {
        return -1;
    }

    for (int i = 0; i < map->row_count; ++i) {
        const SDL_JoystickStableRow *row = &map->rows[i];
        if (row->active && row->instance_id == instance_id) {
            return row->logical_number;
        }
    }
    return -1;
}

int SDL_JoystickStableMapGetEntryCount(SDL_JoystickStableMap *map)
{
    return map ? map->row_count : 0;
}

int SDL_JoystickStableMapGetActiveEntryCount(SDL_JoystickStableMap *map)
{
    int count = 0;
    if (map) {
        for (int i = 0; i < map->row_count; ++i) {
            if (map->rows[i].active) {
                ++count;
            }
        }
    }
    return count;
}

bool SDL_JoystickStableMapGetEntry(SDL_JoystickStableMap *map,
                                   int index,
                                   SDL_JoystickStableEntry *entry)
{
    if (!map || index < 0 || index >= map->row_count || !entry) {
        return false;
    }

    const SDL_JoystickStableRow *row = &map->rows[index];
    SDL_zero(*entry);
    entry->instance_id = row->instance_id;
    entry->logical_number = row->logical_number;
    entry->active = row->active;
    entry->has_guid = row->has_guid;
    entry->port = row->port;
    entry->guid = &row->guid;
    entry->discriminator = row->discriminator;
    entry->config = row->config;
    entry->config_size = row->config_size;
    return true;
}

bool SDL_JoystickStableMapSetConfig(SDL_JoystickStableMap *map,
                                    int logical_number,
                                    const void *config,
                                    size_t config_size)
{
    if (!map || logical_number < 0 || (config_size > 0 && !config)) {
        SDL_InvalidParamError("map/logical_number/config");
        return false;
    }

    for (int i = 0; i < map->row_count; ++i) {
        SDL_JoystickStableRow *row = &map->rows[i];
        if (row->logical_number != logical_number) {
            continue;
        }

        void *new_config = NULL;
        if (config_size > 0) {
            new_config = SDL_malloc(config_size);
            if (!new_config) {
                SDL_OutOfMemory();
                return false;
            }
            SDL_memcpy(new_config, config, config_size);
        }

        SDL_free(row->config);
        row->config = new_config;
        row->config_size = config_size;
        return true;
    }

    return SDL_SetError("Unknown stable joystick logical number %d", logical_number);
}

bool SDL_JoystickStableMapGetConfig(SDL_JoystickStableMap *map,
                                    int logical_number,
                                    const void **config,
                                    size_t *config_size)
{
    if (!map || logical_number < 0) {
        return false;
    }

    for (int i = 0; i < map->row_count; ++i) {
        const SDL_JoystickStableRow *row = &map->rows[i];
        if (row->logical_number != logical_number) {
            continue;
        }
        if (config) {
            *config = row->config;
        }
        if (config_size) {
            *config_size = row->config_size;
        }
        return true;
    }
    return false;
}

Uint64 SDL_JoystickStableMapGetLastRecomputeTimeNS(SDL_JoystickStableMap *map)
{
    return map ? map->last_recompute_time_ns : 0;
}

Uint64 SDL_JoystickStableMapGetLastRecomputeCostNS(SDL_JoystickStableMap *map)
{
    return map ? map->last_recompute_cost_ns : 0;
}
