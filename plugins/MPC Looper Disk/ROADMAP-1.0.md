# MPC Looper 1.0 acceptance plan

Current public version: 0.6.1. Local playback/accuracy test build: 0.7.0. The version
number alone does not certify stability or hardware coverage.

## Existing foundation

- Four independent loops; beat/bar quantized or free capture, up to 32 bars.
- Host tempo sync/Warp, launch/stop modes, group transport and overdub/undo.
- Separate stereo WAV stems, disk-backed audio and bounded cache pools.
- 0.6.1 recording/overdub/project save/reload confirmed on Key 61 / OS 3.10.1.
- 0.6.2 optimizations passed native/ARM builds, regression tests and sanitizers
  offline; that does not extend 0.6.1's hardware confirmation to 0.6.2.

## Required before a 1.0 release

1. Measure internal capture timing, physical loopback offsets and Warp transient
   alignment. Add recording-offset calibration only if the measured routes need
   it. See LATENCY.md. Preserve attacks at loop seams.
2. Verify global Stop/Play/Play Start, natural sequence wraps and long loops on
   MPC. Document host cases VST2 cannot distinguish and retain explicit Restart.
3. Set and test a predictable policy for BPM/mode changes during REC/OVERDUB.
   Currently they can finish a partial capture and discard an unfinished overdub
   pass while preserving the last completed version.
4. Verify persistence after restart, multiple instances, undo, exports and a
   collected session copied to another drive. Keep all referenced audio.
5. Stress-test four loops, recording plus playback/export, UI open/closed, slow
   media, and 30-60 minute sessions. Measure peak block time, RAM trend, read
   misses and errors on Key 61; obtain separate Gen2 and 2 GB device results.
6. Complete final UI/install documentation and publish an exact-version device
   record. Preserve plugin UID, parameter IDs/order and existing projects.

## 0.7.0 feature ready for device testing

Per-loop native menu: Normal, Half, Double, Reverse, Reverse Half, Reverse Double.
Changes are blocked during armed/active REC/OVERDUB and write completion;
recording requires Normal. Original export retains the forward source, while
Current Playback renders playback mode and Sync/Warp. New offline tests cover
all modes, recording boundaries, edit locks, reverse disk reads and WAV endpoints.
WAV export preserves attacks without baking playback seam fades into the file.
Touch/menu behavior, musical transitions and hardware capture timing still need
MPC tests. New effects do not substitute for persistence and stress checks.
