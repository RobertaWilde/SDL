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
#include "SDL_button_events_c.h"

#define SDL_BUTTON_EVENT_MAX_TRACKED        1024
#define SDL_BUTTON_EVENT_BLOOM_BITS         8192
#define SDL_BUTTON_EVENT_BLOOM_WORDS        (SDL_BUTTON_EVENT_BLOOM_BITS / 64)

typedef enum SDL_ButtonEventFamily
{
    SDL_BUTTON_EVENT_FAMILY_JOYSTICK = 1,
    SDL_BUTTON_EVENT_FAMILY_GAMEPAD = 2
} SDL_ButtonEventFamily;

typedef struct SDL_ButtonEventState
{
    Uint32 which;
    Uint64 timestamp_shift;
    Uint64 last_timestamp;
    Uint64 last_raw_timestamp;
    Uint64 last_up_timestamp;
    Uint8 button;
    Uint8 family;
    bool used;
    bool stable_down;
} SDL_ButtonEventState;

struct SDL_ButtonEventFilter
{
    SDL_Mutex *lock;
    SDL_ButtonEventState *states;
    Uint64 bloom[SDL_BUTTON_EVENT_BLOOM_WORDS];
    int max_buttons;
    int table_size;
    int tracked_buttons;
    Uint64 debounce_ns;
    SDL_ButtonEventStats stats;
};

static Uint64 SDL_ButtonEventHash(Uint32 which, Uint8 family, Uint8 button)
{
    Uint64 h = ((Uint64)which << 16) ^ ((Uint64)button << 8) ^ family;

    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

static void SDL_SetButtonEventBloom(SDL_ButtonEventFilter *filter, Uint64 h)
{
    int bit1 = (int)(h & (SDL_BUTTON_EVENT_BLOOM_BITS - 1));
    int bit2 = (int)((h >> 32) & (SDL_BUTTON_EVENT_BLOOM_BITS - 1));

    filter->bloom[bit1 / 64] |= (Uint64)1 << (bit1 % 64);
    filter->bloom[bit2 / 64] |= (Uint64)1 << (bit2 % 64);
}

static bool SDL_TestButtonEventBloom(SDL_ButtonEventFilter *filter, Uint64 h)
{
    int bit1 = (int)(h & (SDL_BUTTON_EVENT_BLOOM_BITS - 1));
    int bit2 = (int)((h >> 32) & (SDL_BUTTON_EVENT_BLOOM_BITS - 1));
    const Uint64 bit1_mask = (Uint64)1 << (bit1 % 64);
    const Uint64 bit2_mask = (Uint64)1 << (bit2 % 64);

    return (filter->bloom[bit1 / 64] & bit1_mask) != 0 &&
           (filter->bloom[bit2 / 64] & bit2_mask) != 0;
}

static SDL_ButtonEventState *SDL_FindButtonEventState(SDL_ButtonEventFilter *filter, Uint32 which, Uint8 family, Uint8 button, Uint64 h, SDL_ButtonEventResult *result)
{
    int probe;
    int index = (int)(h & (filter->table_size - 1));

    if (!filter->states) {
        filter->states = (SDL_ButtonEventState *)SDL_calloc((size_t)filter->table_size, sizeof(*filter->states));
        if (!filter->states) {
            *result = SDL_BUTTON_EVENT_CAPACITY;
            return NULL;
        }
    }

    if (filter->tracked_buttons >= filter->max_buttons && !SDL_TestButtonEventBloom(filter, h)) {
        *result = SDL_BUTTON_EVENT_CAPACITY;
        return NULL;
    }

    for (probe = 0; probe < filter->table_size; ++probe) {
        SDL_ButtonEventState *state = &filter->states[(index + probe) & (filter->table_size - 1)];

        if (!state->used) {
            if (filter->tracked_buttons >= filter->max_buttons) {
                *result = SDL_BUTTON_EVENT_CAPACITY;
                return NULL;
            }

            SDL_zerop(state);
            state->which = which;
            state->family = family;
            state->button = button;
            state->used = true;
            ++filter->tracked_buttons;
            SDL_SetButtonEventBloom(filter, h);
            *result = SDL_BUTTON_EVENT_ACCEPTED;
            return state;
        }

        if (state->which == which && state->family == family && state->button == button) {
            *result = SDL_BUTTON_EVENT_ACCEPTED;
            return state;
        }
    }

    *result = SDL_BUTTON_EVENT_CAPACITY;
    return NULL;
}

static Uint64 SDL_NormalizeButtonTimestamp(SDL_ButtonEventFilter *filter, SDL_ButtonEventState *state, Uint64 timestamp)
{
    Uint64 effective;

    if (timestamp == 0) {
        timestamp = 1;
    }
    if (state->last_raw_timestamp != 0 && timestamp < state->last_raw_timestamp) {
        ++filter->stats.timestamp_rollbacks;
    }
    if (timestamp > state->last_raw_timestamp) {
        state->last_raw_timestamp = timestamp;
    }

    if (state->timestamp_shift > UINT64_MAX - timestamp) {
        state->timestamp_shift = 0;
        state->last_timestamp = 0;
        state->last_up_timestamp = 0;
        ++filter->stats.timestamp_anomalies;
    }

    effective = timestamp + state->timestamp_shift;
    if (effective < state->last_timestamp) {
        Uint64 adjustment = state->last_timestamp - effective;

        ++filter->stats.timestamp_anomalies;
        if (adjustment == UINT64_MAX || state->timestamp_shift > UINT64_MAX - adjustment - 1) {
            state->timestamp_shift = 0;
            state->last_timestamp = 0;
            state->last_up_timestamp = 0;
            effective = timestamp;
        } else {
            state->timestamp_shift += adjustment + 1;
            effective = state->last_timestamp + 1;
        }
    }

    state->last_timestamp = effective;
    return effective;
}

static void SDL_ResetButtonEventDevice(SDL_ButtonEventFilter *filter, Uint32 which)
{
    int i;

    if (which == 0 || !filter->states) {
        return;
    }

    for (i = 0; i < filter->table_size; ++i) {
        SDL_ButtonEventState *state = &filter->states[i];
        if (state->used && state->which == which) {
            SDL_zerop(state);
            --filter->tracked_buttons;
        }
    }
    ++filter->stats.device_resets;
}

SDL_ButtonEventFilter *SDL_CreateButtonEventFilter(int max_buttons, Uint64 debounce_ns)
{
    SDL_ButtonEventFilter *filter;
    int table_size = 16;

    if (max_buttons <= 0) {
        max_buttons = SDL_BUTTON_EVENT_MAX_TRACKED;
    } else if (max_buttons > SDL_BUTTON_EVENT_MAX_TRACKED) {
        max_buttons = SDL_BUTTON_EVENT_MAX_TRACKED;
    }

    while (table_size < max_buttons * 2) {
        table_size <<= 1;
    }

    filter = (SDL_ButtonEventFilter *)SDL_calloc(1, sizeof(*filter));
    if (!filter) {
        return NULL;
    }

    filter->lock = SDL_CreateMutex();
    if (!filter->lock) {
        SDL_free(filter);
        return NULL;
    }

    filter->max_buttons = max_buttons;
    filter->table_size = table_size;
    filter->debounce_ns = debounce_ns;
    filter->stats.max_buttons = max_buttons;
    return filter;
}

void SDL_DestroyButtonEventFilter(SDL_ButtonEventFilter *filter)
{
    if (!filter) {
        return;
    }

    SDL_DestroyMutex(filter->lock);
    SDL_free(filter->states);
    SDL_free(filter);
}

void SDL_ResetButtonEventFilter(SDL_ButtonEventFilter *filter)
{
    if (!filter) {
        return;
    }

    SDL_LockMutex(filter->lock);
    if (filter->states) {
        SDL_zerop(filter->states);
    }
    SDL_zerop(filter->bloom);
    filter->tracked_buttons = 0;
    SDL_zerop(&filter->stats);
    filter->stats.max_buttons = filter->max_buttons;
    SDL_UnlockMutex(filter->lock);
}

SDL_ButtonEventResult SDL_FilterButtonEvent(SDL_ButtonEventFilter *filter, const SDL_Event *event)
{
    SDL_ButtonEventResult result;
    SDL_ButtonEventState *state;
    Uint32 which;
    Uint8 button;
    Uint8 family;
    bool down;
    Uint64 timestamp;
    Uint64 h;

    if (!filter || !event) {
        return SDL_BUTTON_EVENT_INVALID;
    }

    switch (event->type) {
    case SDL_EVENT_JOYSTICK_ADDED:
    case SDL_EVENT_JOYSTICK_REMOVED:
        SDL_LockMutex(filter->lock);
        SDL_ResetButtonEventDevice(filter, event->jdevice.which);
        SDL_UnlockMutex(filter->lock);
        return SDL_BUTTON_EVENT_NOT_APPLICABLE;

    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_GAMEPAD_REMAPPED:
        SDL_LockMutex(filter->lock);
        SDL_ResetButtonEventDevice(filter, event->gdevice.which);
        SDL_UnlockMutex(filter->lock);
        return SDL_BUTTON_EVENT_NOT_APPLICABLE;

    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
        which = event->jbutton.which;
        button = event->jbutton.button;
        family = SDL_BUTTON_EVENT_FAMILY_JOYSTICK;
        down = (event->type == SDL_EVENT_JOYSTICK_BUTTON_DOWN);
        timestamp = event->jbutton.timestamp;
        break;

    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        which = event->gbutton.which;
        button = event->gbutton.button;
        family = SDL_BUTTON_EVENT_FAMILY_GAMEPAD;
        down = (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        timestamp = event->gbutton.timestamp;
        if (button >= SDL_GAMEPAD_BUTTON_COUNT) {
            SDL_LockMutex(filter->lock);
            ++filter->stats.invalid;
            SDL_UnlockMutex(filter->lock);
            return SDL_BUTTON_EVENT_INVALID;
        }
        break;

    default:
        return SDL_BUTTON_EVENT_NOT_APPLICABLE;
    }

    h = SDL_ButtonEventHash(which, family, button);

    SDL_LockMutex(filter->lock);
    state = SDL_FindButtonEventState(filter, which, family, button, h, &result);
    if (!state) {
        if (result == SDL_BUTTON_EVENT_CAPACITY) {
            ++filter->stats.capacity_drops;
        }
        SDL_UnlockMutex(filter->lock);
        return result;
    }

    timestamp = SDL_NormalizeButtonTimestamp(filter, state, timestamp);

    if (down == state->stable_down) {
        ++filter->stats.duplicates;
        SDL_UnlockMutex(filter->lock);
        return SDL_BUTTON_EVENT_DUPLICATE;
    }

    if (down) {
        if (state->last_up_timestamp != 0 &&
            timestamp >= state->last_up_timestamp &&
            timestamp - state->last_up_timestamp < filter->debounce_ns) {
            ++filter->stats.bounced;
            SDL_UnlockMutex(filter->lock);
            return SDL_BUTTON_EVENT_BOUNCED;
        }
        state->stable_down = true;
    } else {
        state->stable_down = false;
        state->last_up_timestamp = timestamp;
    }

    ++filter->stats.accepted;
    SDL_UnlockMutex(filter->lock);
    return SDL_BUTTON_EVENT_ACCEPTED;
}

void SDL_GetButtonEventStats(SDL_ButtonEventFilter *filter, SDL_ButtonEventStats *stats)
{
    if (!stats) {
        return;
    }

    SDL_zerop(stats);
    if (!filter) {
        return;
    }

    SDL_LockMutex(filter->lock);
    *stats = filter->stats;
    stats->tracked_buttons = filter->tracked_buttons;
    stats->max_buttons = filter->max_buttons;
    SDL_UnlockMutex(filter->lock);
}

const char *SDL_GetButtonEventResultName(SDL_ButtonEventResult result)
{
    switch (result) {
    case SDL_BUTTON_EVENT_ACCEPTED:
        return "accepted";
    case SDL_BUTTON_EVENT_DUPLICATE:
        return "duplicate";
    case SDL_BUTTON_EVENT_BOUNCED:
        return "bounced";
    case SDL_BUTTON_EVENT_CAPACITY:
        return "capacity";
    case SDL_BUTTON_EVENT_NOT_APPLICABLE:
        return "not-applicable";
    case SDL_BUTTON_EVENT_INVALID:
        return "invalid";
    default:
        return "unknown";
    }
}

bool SDL_ButtonEventFilterRelevant(const SDL_Event *event)
{
    if (!event) {
        return false;
    }

    switch (event->type) {
    case SDL_EVENT_JOYSTICK_ADDED:
    case SDL_EVENT_JOYSTICK_REMOVED:
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP:
    case SDL_EVENT_GAMEPAD_ADDED:
    case SDL_EVENT_GAMEPAD_REMOVED:
    case SDL_EVENT_GAMEPAD_REMAPPED:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return true;
    default:
        return false;
    }
}
