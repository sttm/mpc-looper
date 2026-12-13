# MPC Looper 0.7.2 local validation

Local test build, 2026-11-27. Native/ARMv7 hard-float/AArch64 for MPC OS
3.10.1+ and External Plugin Support. UID SnYq, manufacturer sttm. Original
94 parameter IDs/order retained; eight playback/edit-lock parameters appended
(102 total). Four bars, FADER MAX 0 dB, Normal playback, PHASE, MULTI and
immediate stop remain defaults. Orange Q-Link bounds retained.

## Completed offline checks

- Full native, ARMv7 and AArch64 build passed with warnings treated as errors.
- Real VST host simulation: 19 passed, 1 warning, 0 failures; all 102 parameters
  restored. The warning is a byte-different re-saved state chunk (same 2197-byte
  size), expected with asynchronous/non-parameter state. Integration tests also
  check actual audio export and saved playback-mode restoration.
- Core, tempo, pedal, memory, disk store/engine, plugin integration and new
  FX/accuracy tests passed with ASan/UBSan and audio allocation/I/O guards.
- New accuracy tests verify 27 exact capture/grid/WAV scenarios across 8/44.1/48
  kHz, Off/Beat/Bar quantization and several meters. WAV endpoints are retained
  within PCM24 quantization tolerance; export no longer bakes 3 ms seam fades.
- All six playback modes pass frequency/duration tests with Warp off/on.
- Changes during armed capture, REC, DUB and write completion are rejected.
  A stopped loop can play with FX; entering REC/DUB requires Normal.
- Long reverse playback exceeds the resident cache, exercises backward prefetch
  and reports zero cache misses in the paced offline test. Disk cache stays
  16 MiB. This is not an SD-card performance certification.
- Integration tests cover Original versus Current Playback export (including
  Reverse Half with Sync Off), saved mode recall and actual level changes.
- Native value-overlay serialization retains SDK duplicate version keys.
  Three round FX buttons surround REC/PLAY; STOP remains centered above it.
- SDK package validator passes with 0 errors and 0 warnings.

## Retained optimization checks

Warp bypasses spectral processing at unity ratio and drains active transitions;
disk look-ahead follows actual Warp demand. Asynchronous completion/error checks
run once per explicit audio block; capture/DUB deadlines remain sample accurate.
Ratio and gain coefficients are cached until inputs change. Unchanged telemetry
is not rewritten. Atomic memory ordering/cache reclamation are unchanged.

Byte-identical PNGs share image paths. The previous 0.6.2 comparison removed
119 duplicate files, reducing estimated decoded RGBA from 40.74 to 37.30 MiB;
0.7.0 adds menu art and another state. Actual host texture sharing/RSS needs
measurement. Audio cache pools remain 16 MiB, excluding Warp/UI/other allocations.

Reports: workspace build/looper-0.7.0-build.log, looper-0.7.0-tests.log,
looper-0.7.0-sanitize.log, looper-0.7.0-package.log and
looper-0.7.0-integrity.log. Docker timings are not MPC CPU/FPS measurements.

## Device checks pending

Only 0.6.1 recording, overdub and project save/reload have been confirmed on
MPC Key 61 / OS 3.10.1. This 0.7.0 build and Gen2/2 GB devices are not yet
hardware-verified. Test menu touch input, FX transitions, edit locks, transport,
original/processed exports, capture clicks and long sessions on MPC.
No automatic physical recording-latency calibration is implemented.
Preserve the ENTIRE Content folder, including sources, exports and sessions.

## 0.7.1 UI correction

0.7.0 hardware testing revealed an empty native FX menu: replacementStrings
was empty despite valid DSP choice parameters. The skin now includes all
discrete labels from the plugin schema. Packaging rejects missing/mismatched
labels. 0.7.0 DSP/ASan results above remain the baseline; no DSP logic changed.
The corrected native menu still needs a device retest.

## 0.7.2 direct buttons

FX MenuOverlay removed. Three 60px round controls per loop operate on the same
six-state parameter; no new parameters or DSP logic. Offline UI checks cover
72 button transitions, independent speed/direction, toggle-to-1x, locked
image-only states and non-overlapping transport touch bounds. Native UI draws
shared cached sprites; no animation timer is added. Hardware touch/feedback
still needs verification.

## 0.7.3 regression scope

The previous three-version disk engine reproduced BUSY in the new continuous
four-bar overdub regression. The fix adds a fourth version window (17 MiB
for four loops). The regression runs eight consecutive passes, returns to
playback and checks that Undo restores the original capture. Previous 16 MiB
measurements above refer to earlier versions, not the current pool.

REC ACTION defaults to REC > PLAY; existing parameter IDs, choice order and
saved values remain unchanged. Hardware testing of this build is pending.

## 0.7.4 regression scope

Independent Sync/Warp playback rates, mode-edit isolation during another loop's
overdub, per-loop OFF/BEAT/BAR capture deadlines, parameter round trips and
pre-0.7.4 state migration are covered. UI checks validate local drawer handles,
front/settings visibility, FX transitions and export placement. The plugin has
114 parameters; the original 102 IDs/order and the 17 MiB cache budget remain.
Native MPC drawer interaction remains a hardware check.
