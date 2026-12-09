# Gamepad Button Event Coalescing

SDL filters gamepad and joystick button events before they enter the application
event queue. The filter is implemented in
`src/events/SDL_button_events.c` and is invoked from `SDL_PushEvent()`.

## Semantics

- A button is tracked by gamepad/joystick family, instance ID, and button index.
- The first down report starts one press. Repeated down reports while the button
  remains down are discarded.
- A release is accepted immediately, but another down report within 4 ms of that
  release is treated as switch bounce and discarded.
- Input arrival order determines the result. Event timestamps are normalized
  monotonic values used only to classify bounce behavior. A rollback or
  out-of-order timestamp is therefore observable in the statistics but does not
  stall future input.
- Device add, remove, and remap events clear all state for that instance ID.

## Bounds

- At most 1024 button states are tracked.
- New keys beyond the limit fail open: the event is still delivered, while the
  `capacity_drops` counter records that it was not coalesced.
- The SDL event queue retains its existing hard limit of 65535 queued events.

## Observability

`SDL_GetButtonEventStats()` returns accepted, duplicate, bounced, capacity,
invalid, device-reset, timestamp-rollback, and timestamp-anomaly counters.
`SDL_GetButtonEventResultName()` converts a filter result into a stable
human-readable decision name.
