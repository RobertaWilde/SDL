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

#define SDL_main_h_

#include "../src/dynapi/SDL_dynapi.h"
#ifdef SDL_DYNAMIC_API
#undef SDL_DYNAMIC_API
#endif
#define SDL_DYNAMIC_API 0

#ifdef HAVE_BUILD_CONFIG
#include "../src/SDL_internal.h"
#endif

#ifdef SDL_main_h_
#undef SDL_main_h_
#endif
#ifdef SDL_MAIN_NOIMPL
#undef SDL_MAIN_NOIMPL
#endif

#include <SDL3/SDL_main.h>

#include "../src/events/SDL_button_events_c.h"
#include "../src/events/SDL_button_events.c"

#define FRAME_RATE_COUNT 3
#define PRESS_COUNT 1000
#define HELD_REPORTS 5

static int failures;

#define CHECK(condition, message)                                     \
    do {                                                              \
        if (!(condition)) {                                           \
            SDL_Log("FAIL: %s (%s:%d)", message, __FILE__, __LINE__); \
            ++failures;                                               \
        }                                                             \
    } while (0)

static SDL_Event MakeGamepadButtonEvent(Uint32 which, Uint8 button, bool down, Uint64 timestamp)
{
    SDL_Event event;

    SDL_zerop(&event);
    event.type = down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    event.gbutton.timestamp = timestamp;
    event.gbutton.which = which;
    event.gbutton.button = button;
    event.gbutton.down = down;
    return event;
}

static int TestFrameRates(void)
{
    static const int frame_rates[FRAME_RATE_COUNT] = { 30, 60, 144 };
    int rate_index;

    for (rate_index = 0; rate_index < FRAME_RATE_COUNT; ++rate_index) {
        SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(64, SDL_MS_TO_NS(4));
        SDL_ButtonEventStats stats;
        Uint64 interval = (Uint64)SDL_NS_PER_SECOND / frame_rates[rate_index];
        Uint64 timestamp = 1;
        int press;
        int accepted_downs = 0;

        CHECK(filter != NULL, "create frame-rate filter");
        if (!filter) {
            return 1;
        }

        for (press = 0; press < PRESS_COUNT; ++press) {
            SDL_Event event;
            int held;

            event = MakeGamepadButtonEvent(7, SDL_GAMEPAD_BUTTON_SOUTH, true, timestamp);
            CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept physical press");
            ++accepted_downs;

            for (held = 1; held <= HELD_REPORTS; ++held) {
                event = MakeGamepadButtonEvent(7, SDL_GAMEPAD_BUTTON_SOUTH, true, timestamp + interval * held);
                CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_DUPLICATE, "suppress held duplicate");
            }

            event = MakeGamepadButtonEvent(7, SDL_GAMEPAD_BUTTON_SOUTH, false, timestamp + interval * (HELD_REPORTS + 1));
            CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept release");

            timestamp += interval * (HELD_REPORTS + 3);
        }

        SDL_GetButtonEventStats(filter, &stats);
        CHECK(accepted_downs == PRESS_COUNT, "one action per physical press");
        CHECK(stats.accepted == (Uint64)PRESS_COUNT * 2, "one down and one up per press");
        CHECK(stats.duplicates == (Uint64)PRESS_COUNT * HELD_REPORTS, "held reports are duplicates");
        CHECK(stats.bounced == 0, "frame-rate cadence is not mistaken for bounce");

        SDL_DestroyButtonEventFilter(filter);
    }

    return 0;
}

static int TestHoldAndBounce(void)
{
    SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(16, SDL_MS_TO_NS(4));
    SDL_ButtonEventStats stats;
    SDL_Event event;
    int i;

    CHECK(filter != NULL, "create hold filter");
    if (!filter) {
        return 1;
    }

    event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, true, 100);
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept hold down");
    for (i = 0; i < 10000; ++i) {
        event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, true, 101 + i);
        CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_DUPLICATE, "ignore held report");
    }

    event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, false, SDL_MS_TO_NS(100));
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept hold release");

    event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(101));
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_BOUNCED, "reject release bounce");
    event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, false, SDL_MS_TO_NS(102));
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_DUPLICATE, "ignore bounce release");

    event = MakeGamepadButtonEvent(11, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(110));
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept stable new press");

    SDL_GetButtonEventStats(filter, &stats);
    CHECK(stats.accepted == 3, "accepted down/up count");
    CHECK(stats.duplicates == 10001, "held and bounce duplicate count");
    CHECK(stats.bounced == 1, "bounce count");
    SDL_DestroyButtonEventFilter(filter);
    return 0;
}

static int TestTimestampAnomalies(void)
{
    SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(16, SDL_MS_TO_NS(4));
    SDL_ButtonEventStats stats;
    SDL_Event event;
    SDL_ButtonEventResult result;

    CHECK(filter != NULL, "create timestamp filter");
    if (!filter) {
        return 1;
    }

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, true, 1000);
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept original down");

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, false, 900);
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "arrival order wins over timestamp rollback");

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, true, 950);
    result = SDL_FilterButtonEvent(filter, &event);
    CHECK(result == SDL_BUTTON_EVENT_BOUNCED, "normalized rollback is classified as bounce");

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(10));
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept after monotonic recovery");

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, false, UINT64_MAX);
    CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_ACCEPTED, "accept max timestamp release");

    event = MakeGamepadButtonEvent(19, SDL_GAMEPAD_BUTTON_SOUTH, true, 0);
    CHECK(SDL_FilterButtonEvent(filter, &event) != SDL_BUTTON_EVENT_INVALID, "zero timestamp does not crash");

    SDL_GetButtonEventStats(filter, &stats);
    CHECK(stats.timestamp_rollbacks >= 1, "rollback counter");
    CHECK(stats.timestamp_anomalies >= 1, "anomaly counter");
    SDL_DestroyButtonEventFilter(filter);
    return 0;
}

static int TestLongSequence(void)
{
    SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(16, SDL_MS_TO_NS(4));
    SDL_ButtonEventStats stats;
    Uint64 timestamp = 1;
    int i;

    CHECK(filter != NULL, "create long-sequence filter");
    if (!filter) {
        return 1;
    }

    for (i = 0; i < 10000; ++i) {
        SDL_Event down = MakeGamepadButtonEvent(23, SDL_GAMEPAD_BUTTON_SOUTH, true, timestamp);
        SDL_Event up = MakeGamepadButtonEvent(23, SDL_GAMEPAD_BUTTON_SOUTH, false, timestamp + SDL_MS_TO_NS(5));

        CHECK(SDL_FilterButtonEvent(filter, &down) == SDL_BUTTON_EVENT_ACCEPTED, "accept sequence down");
        CHECK(SDL_FilterButtonEvent(filter, &up) == SDL_BUTTON_EVENT_ACCEPTED, "accept sequence up");
        timestamp += SDL_MS_TO_NS(10);
    }

    SDL_GetButtonEventStats(filter, &stats);
    CHECK(stats.accepted == 20000, "10000 presses produce 10000 down and 10000 up events");
    CHECK(stats.duplicates == 0, "no duplicate in 10000 presses");
    CHECK(stats.bounced == 0, "no bounce in 10000 presses");
    SDL_DestroyButtonEventFilter(filter);
    return 0;
}

static int TestFloodAndCapacity(void)
{
    SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(8, SDL_MS_TO_NS(4));
    SDL_ButtonEventStats stats;
    int i;

    CHECK(filter != NULL, "create flood filter");
    if (!filter) {
        return 1;
    }

    {
        SDL_Event first = MakeGamepadButtonEvent(31, SDL_GAMEPAD_BUTTON_SOUTH, true, 1);
        CHECK(SDL_FilterButtonEvent(filter, &first) == SDL_BUTTON_EVENT_ACCEPTED, "accept flood initial press");
    }
    for (i = 1; i < 100000; ++i) {
        SDL_Event event = MakeGamepadButtonEvent(31, SDL_GAMEPAD_BUTTON_SOUTH, true, 1);
        CHECK(SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_DUPLICATE, "flood duplicate is bounded");
    }

    for (i = 1; i <= 100000; ++i) {
        SDL_Event event = MakeGamepadButtonEvent((Uint32)i, (Uint8)(i & 31), true, 1);
        if (SDL_FilterButtonEvent(filter, &event) == SDL_BUTTON_EVENT_CAPACITY) {
            continue;
        }
    }

    SDL_GetButtonEventStats(filter, &stats);
    CHECK(stats.tracked_buttons <= stats.max_buttons, "hard tracked-button cap");
    CHECK(stats.capacity_drops > 0, "capacity drops are counted");
    SDL_DestroyButtonEventFilter(filter);
    return 0;
}

typedef struct ThreadData
{
    SDL_ButtonEventFilter *filter;
    Uint32 which;
    int presses;
    int failures;
} ThreadData;

static int SDLCALL ThreadPush(void *data)
{
    ThreadData *thread = (ThreadData *)data;
    Uint64 timestamp = 1;
    int i;

    for (i = 0; i < thread->presses; ++i) {
        SDL_Event down = MakeGamepadButtonEvent(thread->which, SDL_GAMEPAD_BUTTON_SOUTH, true, timestamp);
        SDL_Event up = MakeGamepadButtonEvent(thread->which, SDL_GAMEPAD_BUTTON_SOUTH, false, timestamp + SDL_MS_TO_NS(5));

        if (SDL_FilterButtonEvent(thread->filter, &down) != SDL_BUTTON_EVENT_ACCEPTED ||
            SDL_FilterButtonEvent(thread->filter, &up) != SDL_BUTTON_EVENT_ACCEPTED) {
            ++thread->failures;
        }
        timestamp += SDL_MS_TO_NS(10);
    }
    return thread->failures;
}

static int TestConcurrent(void)
{
    SDL_ButtonEventFilter *filter = SDL_CreateButtonEventFilter(64, SDL_MS_TO_NS(4));
    SDL_ButtonEventStats stats;
    ThreadData threads[4];
    int i;

    CHECK(filter != NULL, "create concurrent filter");
    if (!filter) {
        return 1;
    }

    SDL_zerop(threads);
    for (i = 0; i < SDL_arraysize(threads); ++i) {
        threads[i].filter = filter;
        threads[i].which = (Uint32)(100 + i);
        threads[i].presses = 2500;
    }

    {
        SDL_Thread *sdl_threads[SDL_arraysize(threads)] = { NULL, NULL, NULL, NULL };
        for (i = 0; i < SDL_arraysize(threads); ++i) {
            sdl_threads[i] = SDL_CreateThread(ThreadPush, "button-filter", &threads[i]);
            CHECK(sdl_threads[i] != NULL, "create concurrent thread");
        }
        for (i = 0; i < SDL_arraysize(threads); ++i) {
            int status = 0;
            if (sdl_threads[i]) {
                SDL_WaitThread(sdl_threads[i], &status);
                CHECK(status == 0, "concurrent thread accepted every press");
            }
        }
    }

    SDL_GetButtonEventStats(filter, &stats);
    CHECK(stats.accepted == 20000, "4 threads x 2500 presses produce 20000 accepted events");
    CHECK(stats.duplicates == 0, "no duplicate across concurrent delivery");
    CHECK(stats.bounced == 0, "no bounce across concurrent delivery");
    SDL_DestroyButtonEventFilter(filter);
    return 0;
}

static double RunEventPath(bool gamepad, Uint32 which, int loops)
{
    SDL_Event event;
    SDL_Event polled;
    Uint64 start;
    Uint64 end;
    int i;

    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    start = SDL_GetTicksNS();
    for (i = 0; i < loops; ++i) {
        SDL_zerop(&event);
        if (gamepad) {
            const bool down = ((i & 1) == 0);
            event = MakeGamepadButtonEvent(which, SDL_GAMEPAD_BUTTON_SOUTH, down, SDL_MS_TO_NS(1) + (Uint64)i * SDL_MS_TO_NS(5));
        } else {
            event.type = SDL_EVENT_USER;
            event.user.code = i;
        }
        CHECK(SDL_PushEvent(&event), "push benchmark event");
        while (SDL_PollEvent(&polled)) {
        }
    }
    end = SDL_GetTicksNS();
    return (double)(end - start) / loops;
}

static int TestPerformance(void)
{
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
    SDL_Log("event path benchmark skipped under sanitizer");
    return 0;
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
    SDL_Log("event path benchmark skipped under sanitizer");
    return 0;
#endif
#endif

    double baseline = 1e30;
    double filtered = 1e30;
    int round;

    CHECK(SDL_Init(SDL_INIT_EVENTS), "initialize events for benchmark");
    for (round = 0; round < 5; ++round) {
        double current = RunEventPath(false, 0, 100000);
        if (current < baseline) {
            baseline = current;
        }
        current = RunEventPath(true, (Uint32)(300 + round), 100000);
        if (current < filtered) {
            filtered = current;
        }
    }
    SDL_Log("event path benchmark: baseline %.1f ns/event, filtered %.1f ns/event, ratio %.3f", baseline, filtered, filtered / baseline);
    CHECK(filtered <= baseline * 1.05, "filtered path stays within 1.05x of the existing event path");
    SDL_Quit();
    return 0;
}

static int TestEventLayerIntegration(void)
{
    SDL_Event event;
    SDL_Event polled;

    CHECK(SDL_Init(SDL_INIT_EVENTS), "initialize events");
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

    event = MakeGamepadButtonEvent(200, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(10));
    CHECK(SDL_PushEvent(&event), "push accepted gamepad down");
    {
        int i;
        for (i = 0; i < 100000; ++i) {
            event = MakeGamepadButtonEvent(200, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(11));
            CHECK(SDL_PushEvent(&event), "push duplicate gamepad down");
        }
    }
    CHECK(SDL_PollEvent(&polled) && polled.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN, "poll accepted gamepad down");
    CHECK(!SDL_PollEvent(&polled), "duplicate gamepad downs did not grow the queue");

    event = MakeGamepadButtonEvent(200, SDL_GAMEPAD_BUTTON_SOUTH, false, SDL_MS_TO_NS(12));
    CHECK(SDL_PushEvent(&event), "push gamepad up");
    CHECK(SDL_PollEvent(&polled) && polled.type == SDL_EVENT_GAMEPAD_BUTTON_UP, "poll gamepad up");

    event = MakeGamepadButtonEvent(200, SDL_GAMEPAD_BUTTON_SOUTH, true, SDL_MS_TO_NS(13));
    CHECK(SDL_PushEvent(&event), "push bounced gamepad down");
    CHECK(!SDL_PollEvent(&polled), "bounced gamepad down was not queued");

    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Quit();
    return 0;
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    TestFrameRates();
    TestHoldAndBounce();
    TestTimestampAnomalies();
    TestLongSequence();
    TestFloodAndCapacity();
    TestConcurrent();
    TestPerformance();
    TestEventLayerIntegration();

    if (failures) {
        SDL_Log("%d button coalescer test(s) failed", failures);
        return 1;
    }

    SDL_Log("button coalescer tests passed");
    return 0;
}
