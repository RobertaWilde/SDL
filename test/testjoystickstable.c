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

#include "../src/joystick/SDL_joystick_stablemap.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, message) do { \
    if (!(condition)) { \
        printf("FAIL: %s (%s:%d)\n", message, __FILE__, __LINE__); \
        ++failures; \
    } else { \
        printf("PASS: %s\n", message); \
    } \
} while (0)

static SDL_GUID MakeGUID(Uint8 seed)
{
    SDL_GUID guid;
    SDL_memset(&guid, 0, sizeof(guid));
    for (int i = 0; i < (int)sizeof(guid.data); ++i) {
        guid.data[i] = (Uint8)(seed * 31u + (Uint8)i * 7u + 1u);
    }
    return guid;
}

static SDL_JoystickStableDevice MakeDevice(SDL_JoystickID instance_id,
                                           const char *port,
                                           SDL_GUID guid,
                                           bool has_guid,
                                           const char *discriminator,
                                           int preferred_index)
{
    SDL_JoystickStableDevice device;
    SDL_zero(device);
    device.instance_id = instance_id;
    device.port = port;
    device.guid = guid;
    device.has_guid = has_guid;
    device.discriminator = discriminator;
    device.preferred_logical_number = preferred_index;
    return device;
}

static bool CheckConfig(SDL_JoystickStableMap *map, int logical_number,
                        const char *expected)
{
    const void *config = NULL;
    size_t config_size = 0;
    if (!SDL_JoystickStableMapGetConfig(map, logical_number, &config, &config_size)) {
        return false;
    }
    size_t expected_size = strlen(expected);
    return config_size == expected_size && SDL_memcmp(config, expected, expected_size) == 0;
}

static void TestSimultaneousPlug(void)
{
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_GUID guid_a = MakeGUID(1);
    SDL_GUID guid_b = MakeGUID(2);

    /* Deliberately supply B before A; batch numbering must be key-ordered. */
    SDL_JoystickStableDevice first_batch[] = {
        MakeDevice(201, "usb-port-2", guid_b, true, NULL, -1),
        MakeDevice(202, "usb-port-1", guid_a, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, first_batch, 2), "simultaneous two-device add recomputes");
    CHECK(SDL_JoystickStableMapGetActiveEntryCount(map) == 2, "simultaneous add has two active rows");

    int logical_a = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 202);
    int logical_b = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 201);
    CHECK(logical_a == 0, "first key-ordered device gets logical 0");
    CHECK(logical_b == 1, "second key-ordered device gets logical 1");
    CHECK(SDL_JoystickStableMapSetConfig(map, logical_a, "config-A", strlen("config-A")), "config A stored");
    CHECK(SDL_JoystickStableMapSetConfig(map, logical_b, "config-B", strlen("config-B")), "config B stored");

    /* Both devices are unplugged and replugged in one reconciliation batch.
     * Instance IDs change, but identity, logical numbers, and config do not. */
    SDL_JoystickStableDevice replug_batch[] = {
        MakeDevice(302, "usb-port-1", guid_a, true, NULL, -1),
        MakeDevice(301, "usb-port-2", guid_b, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, replug_batch, 2), "simultaneous replug recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 302) == logical_a,
          "device A keeps logical number after simultaneous replug");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 301) == logical_b,
          "device B keeps logical number after simultaneous replug");
    CHECK(CheckConfig(map, logical_a, "config-A"), "device A config migrates with identity");
    CHECK(CheckConfig(map, logical_b, "config-B"), "device B config migrates with identity");

    SDL_DestroyJoystickStableMap(map);
}

static void TestDuplicateGUID(void)
{
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_GUID duplicate_guid = MakeGUID(7);

    SDL_JoystickStableDevice devices[] = {
        MakeDevice(401, "hub-port-B", duplicate_guid, true, NULL, -1),
        MakeDevice(402, "hub-port-A", duplicate_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, devices, 2), "duplicate GUID batch recomputes");

    int logical_a = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 402);
    int logical_b = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 401);
    CHECK(logical_a == 0 && logical_b == 1, "equal GUIDs on different ports get distinct logical numbers");
    CHECK(SDL_JoystickStableMapSetConfig(map, logical_a, "same-guid-port-a", strlen("same-guid-port-a")),
          "duplicate GUID port A config stored");
    CHECK(SDL_JoystickStableMapSetConfig(map, logical_b, "same-guid-port-b", strlen("same-guid-port-b")),
          "duplicate GUID port B config stored");

    SDL_JoystickStableDevice replug[] = {
        MakeDevice(502, "hub-port-A", duplicate_guid, true, NULL, -1),
        MakeDevice(501, "hub-port-B", duplicate_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, replug, 2), "duplicate GUID replug recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 502) == logical_a,
          "duplicate GUID on port A remains distinct and stable");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 501) == logical_b,
          "duplicate GUID on port B remains distinct and stable");
    CHECK(CheckConfig(map, logical_a, "same-guid-port-a"), "duplicate GUID port A config isolated");
    CHECK(CheckConfig(map, logical_b, "same-guid-port-b"), "duplicate GUID port B config isolated");

    SDL_DestroyJoystickStableMap(map);

    /* Two identical keys cannot be told apart by port/GUID alone. Consecutive
     * snapshots still keep the surviving instance on its previous row. */
    SDL_JoystickStableMap *duplicate_key_map = SDL_CreateJoystickStableMap();
    SDL_JoystickStableDevice duplicate_key_devices[] = {
        MakeDevice(451, "shared-port-and-guid", duplicate_guid, true, NULL, -1),
        MakeDevice(452, "shared-port-and-guid", duplicate_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(duplicate_key_map, duplicate_key_devices, 2),
          "duplicate key batch recomputes");
    int first = SDL_JoystickStableMapGetLogicalNumberForInstance(duplicate_key_map, 451);
    int second = SDL_JoystickStableMapGetLogicalNumberForInstance(duplicate_key_map, 452);
    CHECK(first == 0 && second == 1, "duplicate keys get distinct logical numbers");
    CHECK(SDL_JoystickStableMapSetConfig(duplicate_key_map, first, "duplicate-first",
                                          strlen("duplicate-first")), "duplicate-key first config stored");
    CHECK(SDL_JoystickStableMapSetConfig(duplicate_key_map, second, "duplicate-second",
                                          strlen("duplicate-second")), "duplicate-key second config stored");

    SDL_JoystickStableDevice only_second[] = {
        MakeDevice(452, "shared-port-and-guid", duplicate_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(duplicate_key_map, only_second, 1),
          "duplicate key partial removal recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(duplicate_key_map, 452) == second,
          "surviving duplicate instance keeps its own logical number");
    CHECK(CheckConfig(duplicate_key_map, second, "duplicate-second"),
          "surviving duplicate instance keeps its own config");
    SDL_DestroyJoystickStableMap(duplicate_key_map);
}

static void TestPortReuse(void)
{
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_GUID original_guid = MakeGUID(11);
    SDL_GUID replacement_guid = MakeGUID(12);

    SDL_JoystickStableDevice original[] = {
        MakeDevice(601, "reused-physical-port", original_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, original, 1), "original device on reusable port recomputes");
    int original_logical = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 601);
    CHECK(original_logical == 0, "original port/GUID row gets logical 0");
    CHECK(SDL_JoystickStableMapSetConfig(map, original_logical, "original-player-config",
                                          strlen("original-player-config")), "original config stored");

    /* A different controller is plugged into the same physical port. */
    SDL_JoystickStableDevice replacement[] = {
        MakeDevice(602, "reused-physical-port", replacement_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, replacement, 1), "port reuse recomputes");
    int replacement_logical = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 602);
    CHECK(replacement_logical != original_logical, "port reuse with new GUID gets a new logical row");
    CHECK(SDL_JoystickStableMapGetActiveEntryCount(map) == 1, "only replacement is active after port reuse");
    CHECK(CheckConfig(map, original_logical, "original-player-config"),
          "original config remains attached to retired port/GUID row");
    {
        const void *config = (const void *)0x1;
        size_t size = 999;
        CHECK(SDL_JoystickStableMapGetConfig(map, replacement_logical, &config, &size) &&
              config == NULL && size == 0, "replacement row does not inherit old player config");
    }

    /* The original controller returns to the same port and GUID. */
    SDL_JoystickStableDevice returning[] = {
        MakeDevice(603, "reused-physical-port", original_guid, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, returning, 1), "original returns to reused port");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 603) == original_logical,
          "returning original recovers its original logical number");
    CHECK(CheckConfig(map, original_logical, "original-player-config"),
          "returning original recovers its configuration");

    SDL_DestroyJoystickStableMap(map);
}

static void TestMissingGUID(void)
{
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_GUID zero_guid;
    SDL_memset(&zero_guid, 0, sizeof(zero_guid));

    SDL_JoystickStableDevice no_guid[] = {
        MakeDevice(701, "port-without-guid", zero_guid, false, "stable-driver-serial-1", -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, no_guid, 1), "device without GUID recomputes");
    int logical = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 701);
    CHECK(logical == 0, "device without GUID gets a logical number");
    CHECK(SDL_JoystickStableMapSetConfig(map, logical, "no-guid-config", strlen("no-guid-config")),
          "no-GUID config stored");

    SDL_JoystickStableDevice replug[] = {
        MakeDevice(702, "port-without-guid", zero_guid, false, "stable-driver-serial-1", -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, replug, 1), "no-GUID replug recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 702) == logical,
          "no-GUID device keeps logical number via port/fallback identity");
    CHECK(CheckConfig(map, logical, "no-guid-config"), "no-GUID config migrates");

    /* A different no-GUID device reuses the port but has a distinct stable
     * driver discriminator; it must not overwrite the first configuration. */
    SDL_JoystickStableDevice different_no_guid[] = {
        MakeDevice(703, "port-without-guid", zero_guid, false, "stable-driver-serial-2", -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, different_no_guid, 1), "distinct no-GUID device recomputes");
    int other_logical = SDL_JoystickStableMapGetLogicalNumberForInstance(map, 703);
    CHECK(other_logical != logical, "distinct no-GUID fallback identities get separate rows");
    CHECK(CheckConfig(map, logical, "no-guid-config"), "first no-GUID config remains isolated");

    SDL_DestroyJoystickStableMap(map);

    /* With no discriminator, the physical port itself is the fallback key. */
    SDL_JoystickStableMap *port_only = SDL_CreateJoystickStableMap();
    SDL_JoystickStableDevice port_device[] = {
        MakeDevice(801, "bare-physical-port", zero_guid, false, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(port_only, port_device, 1), "port-only no-GUID recomputes");
    int port_logical = SDL_JoystickStableMapGetLogicalNumberForInstance(port_only, 801);
    CHECK(SDL_JoystickStableMapSetConfig(port_only, port_logical, "port-only", strlen("port-only")),
          "port-only config stored");
    SDL_JoystickStableDevice port_replug[] = {
        MakeDevice(802, "bare-physical-port", zero_guid, false, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(port_only, port_replug, 1), "port-only replug recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(port_only, 802) == port_logical,
          "port-only fallback identity is stable");
    CHECK(CheckConfig(port_only, port_logical, "port-only"), "port-only config migrates");
    SDL_DestroyJoystickStableMap(port_only);
}

static void TestTableShapeAndPerformance64(void)
{
    enum { DEVICE_COUNT = 64, ITERATIONS = 100 };
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_JoystickStableDevice devices[DEVICE_COUNT];
    char ports[DEVICE_COUNT][32];
    SDL_GUID guids[DEVICE_COUNT];

    for (int i = 0; i < DEVICE_COUNT; ++i) {
        SDL_snprintf(ports[i], sizeof(ports[i]), "physical-port-%02d", i);
        guids[i] = MakeGUID((Uint8)(i + 1));
        devices[i] = MakeDevice((SDL_JoystickID)(1000 + i), ports[i], guids[i], true, NULL, -1);
    }

    Uint64 fresh_start = SDL_GetTicksNS();
    CHECK(SDL_JoystickStableMapRecompute(map, devices, DEVICE_COUNT), "initial 64-device recompute");
    Uint64 fresh_cost = SDL_GetTicksNS() - fresh_start;
    CHECK(fresh_cost < 5000000ULL, "fresh 64-device renumber is under 5 ms");

    CHECK(SDL_JoystickStableMapGetActiveEntryCount(map) == DEVICE_COUNT, "table has 64 active rows");
    int seen_logical[DEVICE_COUNT];
    for (int i = 0; i < DEVICE_COUNT; ++i) {
        SDL_JoystickStableEntry entry;
        CHECK(SDL_JoystickStableMapGetEntry(map, i, &entry), "table row is readable");
        CHECK(entry.active && entry.port && SDL_strncmp(entry.port, "physical-port-", 14) == 0,
              "row contains physical port");
        CHECK(entry.has_guid && entry.guid && SDL_memcmp(entry.guid, &guids[i], sizeof(guids[i])) == 0,
              "row contains GUID");
        seen_logical[i] = entry.logical_number;
        for (int j = 0; j < i; ++j) {
            CHECK(seen_logical[i] != seen_logical[j], "logical numbers are unique");
        }
    }

    Uint64 worst_cost = 0;
    Uint64 total_cost = 0;
    for (int iteration = 0; iteration < ITERATIONS; ++iteration) {
        Uint64 start = SDL_GetTicksNS();
        bool ok = SDL_JoystickStableMapRecompute(map, devices, DEVICE_COUNT);
        Uint64 cost = SDL_GetTicksNS() - start;
        CHECK(ok, "repeated 64-device recompute succeeds");
        if (cost > worst_cost) {
            worst_cost = cost;
        }
        total_cost += cost;
    }

    printf("64-device recompute: fresh=%.3f ms average=%.6f ms worst=%.6f ms limit=5.000 ms\n",
           (double)fresh_cost / 1000000.0,
           (double)total_cost / (double)ITERATIONS / 1000000.0,
           (double)worst_cost / 1000000.0);
    CHECK(worst_cost < 5000000ULL, "worst repeated 64-device renumber is under 5 ms");
    CHECK(SDL_JoystickStableMapGetLastRecomputeCostNS(map) <= worst_cost,
          "recompute timing is recorded");

    SDL_DestroyJoystickStableMap(map);
}

static void TestPreferredLogicalSlots(void)
{
    SDL_JoystickStableMap *map = SDL_CreateJoystickStableMap();
    SDL_GUID guid_xinput = MakeGUID(20);
    SDL_GUID guid_usb_a = MakeGUID(21);
    SDL_GUID guid_usb_b = MakeGUID(22);

    /* Key order processes the USB devices before the XInput-style device, but
     * the batch reservation must keep logical slot 0 for its preferred index. */
    SDL_JoystickStableDevice devices[] = {
        MakeDevice(901, "port-xinput", guid_xinput, true, NULL, 0),
        MakeDevice(902, "port-usb-a", guid_usb_a, true, NULL, -1),
        MakeDevice(903, "port-usb-b", guid_usb_b, true, NULL, -1),
    };
    CHECK(SDL_JoystickStableMapRecompute(map, devices, 3), "preferred-slot batch recomputes");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 901) == 0,
          "driver preferred slot is retained");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 902) == 1,
          "automatic device uses first non-preferred slot");
    CHECK(SDL_JoystickStableMapGetLogicalNumberForInstance(map, 903) == 2,
          "second automatic device uses next non-preferred slot");
    SDL_DestroyJoystickStableMap(map);

    SDL_JoystickStableMap *duplicate_map = SDL_CreateJoystickStableMap();
    SDL_GUID guid_one = MakeGUID(23);
    SDL_GUID guid_two = MakeGUID(24);
    SDL_JoystickStableDevice duplicate_preferred[] = {
        MakeDevice(911, "preferred-port-a", guid_one, true, NULL, 0),
        MakeDevice(912, "preferred-port-b", guid_two, true, NULL, 0),
    };
    CHECK(SDL_JoystickStableMapRecompute(duplicate_map, duplicate_preferred, 2),
          "duplicate preferred batch recomputes");
    int first = SDL_JoystickStableMapGetLogicalNumberForInstance(duplicate_map, 911);
    int second = SDL_JoystickStableMapGetLogicalNumberForInstance(duplicate_map, 912);
    CHECK(first == 0 && second == 1, "conflicting preferred slots get distinct logical numbers");
    SDL_DestroyJoystickStableMap(duplicate_map);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    TestSimultaneousPlug();
    TestDuplicateGUID();
    TestPortReuse();
    TestMissingGUID();
    TestPreferredLogicalSlots();
    TestTableShapeAndPerformance64();

    if (failures != 0) {
        printf("testjoystickstable: %d check(s) failed\n", failures);
        return 1;
    }
    printf("testjoystickstable: all checks passed\n");
    return 0;
}
