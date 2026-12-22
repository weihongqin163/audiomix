# audiomix

`audiomix` is a shared C ABI library for bounded-queue, interleaved PCM
mix-minus output. It builds `libaudiomix.so` on Linux and
`libaudiomix.dylib` on macOS; no static library is produced.

## Build and Install

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake --install build --prefix /path/to/audiomix-prefix
```

For the ARM64 build targeting Kylin Advanced Server V10SP1, including
embedded GCC C++ runtimes, use the `build-linux-arm64/` output directory; see
[`docs/build-kylin-v10sp1-arm64.md`](docs/build-kylin-v10sp1-arm64.md).

An installed CMake consumer uses the exported `audiomix::audiomix` target:

```cmake
find_package(audiomix CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE audiomix::audiomix)
```

Configure and run the repository's installed-package consumer with:

```sh
cmake -S tests/install_consumer -B consumer-build \
  -DCMAKE_PREFIX_PATH=/path/to/audiomix-prefix
cmake --build consumer-build --parallel
./consumer-build/install_consumer
```

The complete C usage example is
[`examples/mix_minus_example.c`](examples/mix_minus_example.c). Build and run
that source directly from the project build:

```sh
cmake --build build --target mix_minus_example
./build/mix_minus_example
```

## Audio Contract

Each mixer has one fixed format. Supported sample rates are 8000, 16000,
32000, and 48000 Hz. Mono and stereo interleaved signed 16-bit PCM are
supported; the library does not resample or convert channels.

Input frames contain a positive multiple of 10 ms. Mix durations are also
positive multiples of 10 ms. The interleaved sample count for a duration is:

```text
(sample_rate_hz * duration_ms / 1000) * channels
```

Use `am_mixer_required_samples` to size every output buffer. For example,
`am_mixer_required_samples(mixer, 40, &required)` returns 640 samples at
16 kHz mono and 1280 samples at 16 kHz stereo. Every output descriptor passed
to `am_mixer_mix(..., 40, ...)` must provide exactly that many samples.

Each source queue holds `max_buffer_duration_ms / 10` blocks. When a valid
push exceeds that bound, the newest audio is retained and older queued data,
and if necessary the oldest part of the incoming batch, is discarded. The
push returns `AM_STATUS_OK_DROPPED_OLD_DATA`: the new input was accepted, so
callers must treat both that status and `AM_STATUS_OK` as success.

`min_buffer_duration_ms` is a mixer-wide start/restart prebuffer threshold
applied independently to each source. It must be positive, divisible by 10 ms,
and no greater than
`max_buffer_duration_ms`. `max_buffer_duration_ms` remains the per-source
queue capacity; it does not determine when a source starts contributing.

A new source retains pushed PCM but contributes nothing until its queue reaches
the minimum threshold. Waiting sources are silent and are not consumed. Once a
source is ready, it continues contributing even below the threshold until a
successful `am_mixer_mix` exhausts its queue; it must then accumulate the
minimum threshold again before contributing. A ready source with fewer blocks
than a requested mix contributes its available blocks, then silence. If every
source is waiting, `am_mixer_mix` still succeeds and outputs silence.

`am_config_t.struct_size` must equal `sizeof(am_config_t)` exactly. Smaller
and larger configuration layouts are unsupported.

For each sample, the mixer first computes an exact `int64_t` total, then
subtracts the target source contribution. Only that exact mix-minus value is
converted to float, limited, rounded, and clipped:

```text
correct: limiter((A + B + C + D) - A)
wrong:   limiter(A + B + C + D) - A
```

An unknown target ID that is not a registered input source has a zero self
contribution. Its output is therefore the full mix of all available sources.
Missing source blocks are silence. Every ready source in the mix snapshot is
consumed by a successful `am_mixer_mix`, even when it is not named as an output
target.

## Concurrency and Buffer Lifetime

`am_mixer_add_source`, `am_mixer_remove_source`, and `am_mixer_push_frame` may
run concurrently with the single mix thread. Multiple producers may also push
concurrently, including to the same source. Only one `am_mixer_mix` call may
execute at a time; a competing call returns `AM_STATUS_BUSY` immediately and
does not modify queues or output buffers. Add and remove operations that wait
behind a mix take effect after its current snapshot.

PCM input and output storage remains caller-owned. Input samples must remain
valid for the duration of `am_mixer_push_frame`; output descriptors, target ID
strings, and non-overlapping output buffers must remain valid until
`am_mixer_mix` returns. Stop every concurrent call before destroying the mixer.

## License and Adaptation Boundary

The queue, registry, C API, transaction handling, mix-minus engine, tests, and
example are original project code. The files under
`third_party/webrtc_limiter` are adapted from the WebRTC AGC2 limiter at the
revision and source paths recorded in [`NOTICE`](NOTICE). Those derived files
retain their upstream notices and are covered by
[`LICENSE.webrtc`](LICENSE.webrtc). WebRTC-specific runtime, logging, metrics,
Abseil, and `rtc_base` dependencies were removed. `LICENSE.webrtc` is not a
license grant for the repository's original project files.
