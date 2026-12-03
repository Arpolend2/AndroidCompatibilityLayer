# Aurora microphone input

`AudioRecord` checks the Android `RECORD_AUDIO` permission before starting.
The host uses Qt Multimedia's default input device, with Aurora's `Audio` and
`Microphone` permissions. Generated standalone packages already include
`Microphone` when the Android permission is requested and allowed; the manager
declares it for its preview processes. Denied Android permissions never start
the input. If the device or Aurora permission is unavailable, the existing
`AudioRecord` silence fallback remains in effect.

The host selects a supported convertible PCM input format and converts it to
interleaved signed 16-bit samples at the requested mono/stereo rate. Rate
conversion currently uses nearest-sample replication or decimation, without
an anti-aliasing filter. The audio device runs on its own Qt thread and is
stopped when recording stops or the Android runtime ends. `MediaRecorder`
encoding and call-specific echo cancellation are not implemented by this bridge.

The diagnostic overlay receives fixed lifecycle events only, not captured
samples. Testing on a real device is required to verify hardware capture,
Aurora's permission enforcement, and audio quality. The Java permission check
requires rebuilding the framework DEX when the application is next built.
