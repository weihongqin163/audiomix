# Minimum Source Buffer Design

## Status

- Date: 2026-08-10
- State: approved in conversation; written review pending
- Scope: source eligibility for mixing

## 1. Purpose

Add a global minimum buffered-duration setting to `am_config_t`. A newly added
audio source must accumulate at least that much PCM before it can participate
in a mix. Once eligible, the source remains eligible while it has any queued
PCM, even if its remaining duration falls below the minimum. It returns to the
waiting state only when a successful mix exhausts its queue.

This is a start/restart prebuffer threshold. It is not a requirement that every
individual mix call have the configured amount of source PCM available.

## 2. Public Configuration

Append this field to `am_config_t`:

```c
typedef struct am_config {
  size_t struct_size;
  uint32_t sample_rate_hz;
  uint32_t channels;
  uint32_t max_buffer_duration_ms;
  uint32_t min_buffer_duration_ms;
} am_config_t;
```

Only the new structure is supported. `am_mixer_create` requires:

- `struct_size == sizeof(am_config_t)`;
- `min_buffer_duration_ms > 0`;
- `min_buffer_duration_ms` divisible by 10;
- `min_buffer_duration_ms <= max_buffer_duration_ms`.

Violations return `AM_STATUS_INVALID_ARGUMENT`. Existing sample-rate, channel,
and maximum-buffer validation remains unchanged. There is no legacy default or
compatibility behavior for a smaller or larger configuration structure.

Internally, the validated duration is stored as:

```text
min_buffer_blocks = min_buffer_duration_ms / 10
```

## 3. Per-Source State

Each `SourceState` gains a boolean eligibility flag, named `ready_for_mix` in
the implementation. A source starts with `ready_for_mix == false`.

The state transitions are:

```text
WAITING -- successful Push leaves queue >= minimum --> READY
READY   -- successful Mix exhausts queue ----------> WAITING
WAITING -- AddSource or partial Push --------------> WAITING
READY   -- Mix leaves any queued PCM --------------> READY
```

`RemoveSource` destroys both the queue and its eligibility state. Re-adding the
same ID creates a new waiting source.

The flag is read and written only while holding that source's existing mutex.
No new mutex or lock order is introduced.

## 4. Push Behavior

`PushFrame` keeps its existing validation, block splitting, bounded-queue, and
overflow behavior. After a successful queue write:

- a waiting source becomes ready when the retained queue size is greater than
  or equal to `min_buffer_blocks`;
- an already-ready source remains ready;
- an oversized push can both return `AM_STATUS_OK_DROPPED_OLD_DATA` and make a
  source ready, based on the amount of PCM retained after overflow handling.

An invalid push changes neither the queue nor `ready_for_mix`.

## 5. Mix Snapshot and Consumption

Mix request validation and transactional target-limiter allocation still
complete before source queues or eligibility state are changed.

After the registry and source locks establish the snapshot:

- only sources with `ready_for_mix == true` contribute to the exact total;
- a waiting source contributes nothing, is not used for target self
  subtraction, and retains all queued PCM;
- a ready source contributes every available requested block; missing blocks
  for the remainder of a longer Mix request are silence;
- only ready sources are consumed when the Mix commits;
- after consumption, a ready source whose queue is empty is reset to waiting;
  a ready source with any remaining PCM stays ready even below the threshold.

If every source is waiting, Mix returns `AM_STATUS_OK`, writes silence through
the normal per-target limiter path, and leaves every source queue unchanged.

For a target whose matching source is waiting, there is no self contribution
in the total and therefore nothing to subtract. The target output still
contains every other ready source.

An invalid Mix remains fully transactional: it does not consume PCM or alter
source eligibility. A competing Mix still returns `AM_STATUS_BUSY` without
changing outputs, queues, or eligibility.

## 6. Concurrency Semantics

The existing mixer-guard, registry, then stable source-lock order remains
unchanged. Push determines the post-write threshold transition under the
source mutex. Mix reads and updates eligibility while holding all snapshot
source locks.

A Push that completes before the snapshot can make its source ready for that
Mix. A Push that waits behind the snapshot affects only a later Mix. A Push
cannot expose a partially updated queue/eligibility pair.

If Mix exhausts a ready queue and resets it to waiting, a Push that subsequently
acquires the mutex starts a new accumulation cycle. It must restore the queue
to the configured minimum before the source participates again.

## 7. Behavioral Examples

With `min_buffer_duration_ms = 40`:

1. Push 30 ms: the source remains waiting.
2. Mix any duration: the source is silent and its 30 ms remains queued.
3. Push another 10 ms: the queue reaches 40 ms and the source becomes ready.
4. Mix 10 ms: the source contributes 10 ms and remains ready with 30 ms.
5. Further Mix calls continue using it below the 40 ms threshold.
6. When a Mix consumes the final queued block, the source returns to waiting.

If a ready source has 20 ms queued and the caller requests `Mix(40)`, it
contributes during the first 20 ms and contributes silence during the final
20 ms. The successful call exhausts the queue and returns the source to waiting.

## 8. API, Documentation, and Example Updates

Every in-repository C or C++ construction of `am_config_t` must explicitly set
`min_buffer_duration_ms` and the new `sizeof(am_config_t)`. This includes the
public-header check, ABI smoke test, installed consumer, and mix-minus example.

README documentation must describe the field as a per-source start/restart
prebuffer threshold and distinguish it from the maximum queue capacity.
No public status values or exported functions are added.

## 9. Test Coverage

Tests must cover:

- exact new `struct_size` acceptance and smaller/larger size rejection;
- zero, non-10-ms, and greater-than-maximum threshold rejection;
- equality at the threshold activating a source;
- below-threshold Mix returning silence without consumption;
- a later Push crossing the threshold and exposing all retained PCM in order;
- ready-state latching while the remaining queue is below the threshold;
- reset to waiting only after complete exhaustion;
- a long Mix producing available PCM followed by silence before reset;
- ready and waiting sources in the same multi-target mix-minus snapshot;
- overflow retaining newest PCM, preserving the dropped-data warning, and
  activating from the retained queue length;
- invalid Mix preserving both PCM and eligibility state;
- remove/re-add resetting eligibility;
- threshold-crossing Push races under the concurrency test and ThreadSanitizer;
- updated pure C ABI, installed-consumer, and example builds.

All existing limiter, transaction, output-overlap, symbol-export, installation,
and sanitizer checks remain required.

## 10. Non-Goals

- Per-source threshold configuration.
- Blocking Mix until a source reaches the threshold.
- Returning a special status when every source is waiting.
- Requiring a ready source to re-accumulate whenever it merely falls below the
  threshold.
- Changing queue overflow, limiter, mix-minus ordering, or output sizing.
