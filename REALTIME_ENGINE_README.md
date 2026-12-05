# ASH45 realtime engine foundation

This is a new isolated realtime-safe mixer foundation, not yet a full replacement for the current `Engine::render` graph.

## Guarantees in this module
- Audio `process()` uses fixed storage and does not lock, allocate, wait, or perform file/UI operations.
- Control changes are transferred through a fixed-capacity SPSC command queue.
- Gain, pan, mute, solo and master gain are applied with 12 ms smoothing to reduce clicks.
- Oversized blocks and invalid buffers are handled with silence.
- Queue overflow is counted with `droppedCommands()`.

## Integration requirements
1. The queue is SPSC: exactly one control producer and one audio consumer. If UI commands can originate on multiple threads, funnel them through one control thread or use a separately designed MPSC queue.
2. Call `prepare(sampleRate)` before starting audio.
3. Upstream clip/instrument renderers fill preallocated `TrackBuffer` buffers; call `process()` from the device callback.
4. Do not point `TrackBuffer` at UI-owned vectors or mutable clip storage. Audio data must be immutable/owned by the audio side for the duration of the block.
5. The current project still needs a graph/state handoff for clips, inserts, external plugins, automation and Sends. Do not remove the old engine until those paths are migrated and regression-tested.

## Tests
`tests_realtime_engine.cpp` is a dependency-free smoke test for queue, smoothing, mute/solo, pan and master gain. Build with a C++17 compiler.
