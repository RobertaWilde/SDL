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

#ifndef SDL_button_events_c_h_
#define SDL_button_events_c_h_

#include "SDL_internal.h"

typedef enum SDL_ButtonEventResult
{
    SDL_BUTTON_EVENT_ACCEPTED,
    SDL_BUTTON_EVENT_DUPLICATE,
    SDL_BUTTON_EVENT_BOUNCED,
    SDL_BUTTON_EVENT_CAPACITY,
    SDL_BUTTON_EVENT_NOT_APPLICABLE,
    SDL_BUTTON_EVENT_INVALID
} SDL_ButtonEventResult;

typedef struct SDL_ButtonEventStats
{
    Uint64 accepted;
    Uint64 duplicates;
    Uint64 bounced;
    Uint64 capacity_drops;
    Uint64 invalid;
    Uint64 device_resets;
    Uint64 timestamp_rollbacks;
    Uint64 timestamp_anomalies;
    int tracked_buttons;
    int max_buttons;
} SDL_ButtonEventStats;

typedef struct SDL_ButtonEventFilter SDL_ButtonEventFilter;

extern SDL_ButtonEventFilter *SDL_CreateButtonEventFilter(int max_buttons, Uint64 debounce_ns);
extern void SDL_DestroyButtonEventFilter(SDL_ButtonEventFilter *filter);
extern void SDL_ResetButtonEventFilter(SDL_ButtonEventFilter *filter);
extern SDL_ButtonEventResult SDL_FilterButtonEvent(SDL_ButtonEventFilter *filter, const SDL_Event *event);
extern void SDL_GetButtonEventStats(SDL_ButtonEventFilter *filter, SDL_ButtonEventStats *stats);
extern const char *SDL_GetButtonEventResultName(SDL_ButtonEventResult result);
extern bool SDL_ButtonEventFilterRelevant(const SDL_Event *event);

#endif // SDL_button_events_c_h_
