# MPC Looper 0.6.2 optimization validation

Local test build, 2026-11-27. Native/ARMv7 hard-float/AArch64 for MPC OS
3.10.1+ and External Plugin Support. UID SnYq, manufacturer sttm; all 94
parameter IDs/order/defaults retained from 0.6.1. Four bars, FADER MAX 0 dB,
PHASE, MULTI and immediate stop remain defaults. Orange Q-Link bounds retained.

Warp at unity playback ratio performs no spectral processing. Existing active
Warp drains its fade-out on return to unity. Look-ahead includes this transition.
Tests check zero/ceased spectral calls, finite bounded output and tempo behavior.
Disk tests assert one completion/status poll per explicit audio block and keep
allocation/I/O guards, cache eviction, injected delays and failures active.
Atomic ordering and cache epoch reclamation remain unchanged. Source ratio
and gain caches are invalidated by their actual inputs, including source BPM.

Graphics deduplication shares byte-identical PNGs; no pixels, frame counts,
widget geometry, UI notification frequency or hardware bank bounds change.
Package validation checks all rewritten image paths.

Reports: workspace build/looper-0.6.2-build.log, looper-0.6.2-sanitize.log and
looper-0.6.2-integrity.log. Desktop/Docker numbers are not MPC CPU/FPS results.
The final revision and Gen2 remain offline-only until user hardware testing.
Preserve the ENTIRE Content folder, including recording sources and backups.

## Completed offline checks

- Full native, ARMv7 and AArch64 build passed. Real VST host simulation:
  20 passed, 0 warnings, 0 failures, all 94 parameters restored.
- Core, tempo, pedal, memory, disk store/engine and plugin integration tests
  passed with ASan/UBSan and allocation/I/O guards.
- Additional native integration regression verifies actual output level after
  targets -12, 0, +6 and -24 dB, confirming gain cache invalidation.
- Disk tests assert exactly one status poll per explicit render block.
- Offline comparison with 0.6.1 verifies identical UI structure, Q-Link maps,
  bounds, frame counts and bytes of every referenced PNG after path rewriting.
- 119 identical files removed: total estimated decoded RGBA 40.74 -> 37.30 MiB.
  Actual host texture sharing/RSS requires device measurement.
- Audio caches remain 16 MiB. No user recordings are included in the package.

The separate audit benchmark demonstrates eliminated FFT work at original
tempo; Docker timing is not a guarantee of the whole plugin's CPU use on MPC.
