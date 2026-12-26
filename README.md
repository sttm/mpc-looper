# MPC Looper 0.7.18

MPC Looper 0.7.18 fixes repeated **PLAY START** presses during playback. Normal sequence wraps keep longer loops running.

After leaving Overdub, a gray **BUSY** indicator and an unlit pedal show that the current layer is still being completed. Global STOP pauses the pass. PLAY resumes it. Once **PLAYING** returns, Reverse, Half, Double and PLAY START are available again.

For manual installation use `mpc-looper-0.7.18-mpc.zip`. Preserve your existing **Content** folder when updating. Includes ARMv7 and AArch64 builds.


A four-loop stereo looper for live performance and production on MPC Standalone.
Record on the MPC beat/bar grid, build layers with overdub, and take each loop
into your arrangement as a separate WAV.

- **Grid-synced recording:** Off / Beat / Bar quantization; Free or 1, 2, 4, 8,
  16 and 32 bars, with 4 bars selected by default.
- **Tempo control:** Sync Tempo follows the MPC BPM; Warp preserves pitch.
- **Live performance:** four independent loops, REC/OVERDUB/PLAY operation,
  undo/redo, grouped launch/stop, PHASE/MEASURE launch and per-loop stop timing.
- **Production:** individual or all-loop separate stereo PCM24 WAV exports.
- **Bounded audio caches:** 17 MiB for four loops; audio sources stream from
  the plugin drive. Warp, UI and other allocations add memory.

Requires MPC OS 3.10.1+ and External Plugin Support.

MPC Looper 0.7.16 added **Undo Selected, Clear Selected and Stop Selected** to CONTROL. Map one set of momentary pads or MIDI buttons to the selected loop. Start Rec remains available for each loop.

**Q4** now selects OFF, SYNC (default) or SYNC + WARP independently for each bank. Status indicators use an Info: prefix in MIDI lists.

**Q-Link Follow** is optional and off by default. On Key 61, enable it in SETUP to follow bank changes on the visible LOOPS or SETUP page. It uses the onboard USB monitor and display responses. Ambiguous responses leave selection unchanged. With Follow enabled, diagnostic files in Content/QActive-*.log record up to 256 decisions per instance.

**Tested on MPC Key 61 (Gen1), MPC OS 3.11.** Includes ARMv7 and AArch64 builds. For manual installation use mpc-looper-0.7.18-mpc.zip. Keep your existing Content folder when updating.

## Install

Extract `mpc-looper-0.7.18-mpc.zip` at SD/USB root, keeping the complete folder:

`VST2 Plugins/sttm - VST - MPC Looper/`

Enable Preferences -> Enhancements (Beta) -> Enable Enhancements and External
Plugin Support, then restart MPC. Find External Plugins -> sttm -> MPC Looper
as an insert on an instrument/audio track or submix. Keep the drive connected.
When updating, close the project, preserve the ENTIRE existing Content folder (recording sources, exports and
sessions), replace the plugin files and restart to reload the skin.

## Four independent loops

All four columns are always available, including after recording and when loading
an old two-loop project. There is no 2/4 switch or mode-change engine rebuild.
The historical loop_mode parameter remains in the state schema for compatibility
but does not disable columns or affect recording.

Slots share this instance's stereo input. They are not four separate MPC input
tracks. Route different instruments to separate instances when needed. MPC
inserts AFTER an instance affect its summed loops; separate exported stems can
have separate effects on their later MPC audio tracks.

## Pedal controls

Each column has CLEAR, UNDO and a vertical volume fader. STOP (90 × 90 with a 16-pixel square icon) sits to the left of the larger REC/PLAY pedal. Their bottom edges align. Both remain accessible with the settings drawer open. Direction, Half and Double are inside the drawer.

The ring is red during capture, amber during overdub, green during playback,
dim during local stop and blue-grey during global pause. These are cached PNG
states, not runtime lighting effects. Static markings use Barlow Semi Condensed;
native value labels use the MPC-supported Titillium Web font.

Default REC ACTION is **REC > DUB** for each new slot:

1. Tap the large button on an empty slot to arm/start capture.
2. Tap again to end capture at the selected grid and enter overdub.
   Fixed-length capture enters overdub automatically (4 bars by default).
3. Further taps alternate PLAY / DUB without resetting the current phase.
4. On a locally stopped loop, the large button launches ordinary playback using PLAYBACK settings.

SETUP -> REC ACTION can instead choose REC > PLAY independently for each slot.
Saved projects retain their saved REC ACTION; the new default does not overwrite them.
The universal Record Selected parameter follows this same sequence.

STOP silences one loop; ALL PLAY / ALL STOP are local plugin controls. UNDO
restores the previous recording/completed overdub/clear and toggles redo.
CLEAR returns that loop to forward playback at 1×. Its Sync Tempo and Warp settings carry over to the next take. CLEAR removes the slot and remains undoable until a subsequent edit replaces
history. The old direct Overdub parameter is retained for existing host mappings.

Leaving DUB stops adding input immediately. The remaining unedited tail is
filled incrementally until that pass completes, avoiding a bulk audio-thread
copy. Wait for this completion before export/save or global pause. Starting
capture/dub on a different slot stops adding input to the previous target.

## Length: up to 32 bars

SETUP defaults to 4 bars and offers Free / 1 / 2 / 4 / 8 / 16 / 32 bars. Free lets the next tap define
the length, capped at 32 bars. The cap uses BPM and time signature at the actual
capture start. In 4/4, 32 bars are 64 seconds at 120 BPM or 128 seconds at 60 BPM.
Quantization Off / Beat / Bar is independent for each loop; default Bar.
Use the per-loop drawer or the selected-loop Quantize buttons on LOOPS.

Audio playback and recording use a background disk worker and fixed prefilled
RAM pools: **17 MiB for four loops**, independent of loop length.
These numbers cover audio caches and write queues, not total plugin memory.
Warp, metadata and MPC's decoded UI textures add memory. Project recall can briefly hold old and new engines. Empty loops skip audio
rendering and do not run spectral Warp processing.

Sources are stored on the plugin's SD/USB/SSD under Content/Sessions. Keep that
drive connected and writable. No source audio is placed in /tmp or the system
partition by the plugin. A 32-bar stereo float source at 120 BPM / 44.1 kHz is
about 21.5 MiB on disk; working versions, undo and saved history take extra space.
A slow or failing drive causes BUFFERING/fade or DISK ERROR rather than blocking
the audio callback. An incomplete overdub is discarded; keep ordinary backups.
The fixed write queue cannot hide an arbitrarily long storage stall.

See MEMORY-DESIGN.md for the actual memory layout and failure behavior. This
build is not yet certified for realtime playback or Warp on a physical MPC One.

## Global MPC transport

Global STOP pauses loop phases and recording clocks. PLAY resumes them. A
return to zero on a stopped-to-playing transition is now distinguished from
late stopped timestamp updates near the held position. With valid host cycle
metadata, an early running return to cycle start restarts phases, while a
natural cycle crossing does not. Recording time is monotonic and does not
reset when host PPQ wraps; launch/record deadlines use distance to the host grid.

VST2 does not identify the physical PLAY START key. A key press exactly at a
natural wrap or an unchanged zero position may be indistinguishable from a
normal transport update. Without cycle metadata, ambiguous running jumps are
kept non-destructive. Confirm the hardware signatures on MPC; GROUP -> RESTART
LOOPS provides an explicit fallback. It resets completed-loop phases without
enabling locally stopped loops or erasing an unfinished take. Tempo sync and
Warp behavior are retained. Changing tempo during an edit retains the existing
finish/abort policy documented below; it is not a transparent live edit stretch.

## Playback modes and stop timing

The PLAYBACK tab contains per-loop settings:

- **Loop Sync ON** (default): PHASE resumes at the current running loop phase
  immediately, without resetting it. The global **Sync Resume** default is PHASE.
  MEASURE instead queues phrase zero for the next MPC measure boundary.
- **Loop Sync OFF**: ordinary playback launches immediately from phrase zero,
  independently of the recording Quantize setting. This is launch/phase sync;
  per-loop Sync Tempo/Warp remains a separate audio tempo-processing setting.
- **Play Mode MULTI** (default): loops can play together. **SINGLE** loops exclude
  only other SINGLE loops; MULTI loops remain audible. A queued MEASURE switch
  stops the previous SINGLE only when its replacement actually launches.
- **Stop Mode IMMEDIATE / BEAT / MEASURE**, independently per loop. IMMEDIATE
  is the default, with the existing short anti-click fade. BEAT targets the next
  quarter-note grid line; MEASURE targets the next host bar using its meter.
  Recording Quantize no longer determines ordinary stop timing.

Only one loop takes NEW live input at a time. Switching record/overdub to another
loop closes the previous input overdub and leaves it playing in MULTI. Finishing
its immutable tail can continue internally without adding new input. Returning
to that finishing overdub now closes the other live writer first, preventing
accidental two-loop input recording. SINGLE can additionally silence other
SINGLE playback as described above; this is separate from input ownership.

An unfinished immutable overdub must not be repositioned: a phrase-zero launch
(Loop Sync OFF / MEASURE) can report BUSY until its remaining tail is complete.
It stays stopped and retains its recorded layer; retry after BUSY clears. PHASE
can resume at its current position during closure. This is a disk-engine limit,
not a claim of exact RC-505mkII hardware behavior. Export/undo data stays intact.

The LOOPER wordmark uses the same original outlined geometric lettering family
as AIRLINK. The VST identity remains MPC Looper / sttm / SnYq.

## Grouped launch and stop

GROUP selects any mask of loops 1..4 (initially 1 and 2). Group Play uses one
shared deadline from LOOPS OFF/BEAT/BAR; MEASURE Sync Resume forces a bar when
selected synced loops require it. Free loops in a group use the same explicit
group boundary, then start from zero. Group Stop / All Stop use the latest stop
boundary required by the selected loop settings, so the group stops together.
Default IMMEDIATE stops all selected loops now, including while global transport
is paused. A pending musical boundary waits while the global clock is paused.

Independent touches use native Instant buttons. Real multi-finger dispatch
still depends on the MPC host. A group mask is the reliable single-touch option.
MULTI permits concurrent group playback; selecting several SINGLE loops does
not override their exclusivity (the first selected SINGLE takes priority).
RESTART LOOPS resets completed-loop phases separately. Pending playback shows
ARMED; active record/dub data is not silently discarded on a host sequence wrap.

## Sync Tempo and Warp

New instances start with Sync Tempo on for every loop and Warp off. Saved projects restore their own settings. Sync alone follows host BPM with bandlimited
varispeed, changing pitch with tempo. Warp enables Sync and preserves pitch with
linked-stereo Signalsmith Stretch. Warp Off leaves Sync On; Sync Off disables
both. Both are true tap-to-toggle controls.

Tempo/mode changes close a partial capture and cancel an unfinished overdub
pass, retaining the most recent completed pass. Finish editing before changing
BPM. Completed source samples are not rewritten by tempo changes; a committed
overdub produces a new source at the current tempo and remains undoable.

Warp has a short priming/crossfade transition at start/source change; PRIMING is
shown in SETUP. Dry monitoring has no added Warp latency. Transients, seams and
extreme ratios need listening tests; start around 0.75–1.5 times capture BPM and
one or two playing loops. No commercial DAW Warp equivalence is claimed. See TEMPO-DESIGN.md.

## Latency and recording alignment

The plugin reports zero added VST latency. Dry input monitoring is passed
through at the same sample position; Warp does not delay the dry monitor.
Known loop audio uses circular look-ahead and preroll for the stretcher.
This does not measure or cancel hardware input/output latency, upstream effect
latency, or monitoring delay. No automatic hardware round-trip calibration
or manual recording-offset control is currently implemented. Loop transient
alignment and external-input loopback measurements are 1.0 acceptance work.

## Key 61: Q-Link Follow (optional)

Turn Q-Link Follow ON in SETUP in each instance.
On the Key 61, a shared background worker reads bank button and indicator
messages from the onboard USB monitor. No USB packets are saved. Each
bank change triggers a label refresh; only one unambiguous LOOPS/SETUP
display response should select a loop. The host may not distinguish
visible and hidden parameters.
Content/QActive-*.log contains up to 256 selection decisions per instance.

## Q-Link and host MIDI Learn

LOOPS/SETUP and Program mode supply four native Q-Link banks, one per loop:

- Q1: output level.
- Q2: next recording length.
- Q3: Rec Action, REC > DUB or REC > PLAY.
- Q4: Tempo Mode for this loop: OFF, SYNC (default), SYNC + WARP.
  Editing Sync Tempo and Warp on screen also updates Q4.

Q-Link Follow defaults to OFF. Parameters prefixed Info: are indicators,
not controls. Some MIDI Learn lists show them even though automation is
disabled. Audio Cache reports memory in MiB, not a configurable pool size.
Start Rec remains available for external MIDI and pads.

In Project → Pad Grid, use Momentary and assign the plug-in parameter L1 Start Rec, L2 Start Rec, L3 Start Rec or L4 Start Rec to each pad. Pad release leaves recording armed or running.

Moving level/length or touching the heading also selects the universal target.

CONTROL exposes Selected Loop, Record Selected, Selected Level, Next Loop, Undo Selected, Clear Selected and Stop Selected.
Map momentary buttons to the selected actions in MPC MIDI Learn or Pad Grid. Each press targets the loop selected at that instant. Undo Selected toggles undo/redo, Stop Selected follows that loop's stop timing, and Clear Selected clears only that loop.
Use MPC's MIDI Learn to map a momentary CC button (127 press / 0 release) and a
fader to these parameters. The effect itself receives no direct MIDI. Absolute
faders may jump on selection changes; no custom pickup mode is provided.

The physical bank button changes the native bank/highlight; its press alone has
no documented VST callback into Selected Loop. The green heading identifies the
universal recording target. Use that heading, Next Loop or a level/length edit
to set the target. Verify host hardware mapping on MPC.

## Export, Arrangement and project recall

Finish REC/DUB first. FILES exports one slot or all non-empty slots as separate
stereo PCM24 WAVs. Original preserves the forward source and capture timing.
Current Playback (default) renders speed/direction and current Sync/Warp settings;
Half/Double/Reverse apply even with Sync Off. Each file is one cycle, with local
loop downbeat and its own duration/BPM, not a full recording of the live
performance. WAV export no longer bakes fades into the first/last 3 ms, preserving
source attacks and endpoints. Playback anti-click fades remain.
Post-plugin MPC effects are not included. PCM24 clips outside -1..1.

Files are under Content/Exports/<export-folder>/ in the plugin folder. Browse
there on MPC, load the WAV and place it on an Audio Track in Arrangement, then
repeat/chop/move and add MPC effects. Automatic Arrangement insertion is not
implemented. Very large rendered files beyond standard RIFF size are refused.

**Project storage changed in 0.4.0:** MPC project/preset chunks store parameters
and small relative references to completed audio files, not embedded audio.
Save after finished edits and Disk READY. A save during DUB uses the last
completed version. Undo history is not saved. Do not delete Content/Sessions:
your MPC project needs those source files even after a reboot.

COLLECT SESSION copies completed sources into
Content/Sessions/<instance-id>/Collected/<collection-id>/ and writes
SessionDisk.loop4 beside them as a plugin backup. After collecting, save the MPC
project again to update its references. To move or back up the project, copy the
MPC project **and the complete plugin Content/Sessions folder**, preserving
relative paths. Collect does not make an MPC project self-contained or insert
samples into MPC's project folder. Copying only the project file loses access
to these external recordings.

LOAD BACKUP prefers SessionDisk.loop4 and can still read the old Session.loop4.
Old embedded project/backup audio migrates to files outside the audio callback.
The old backup file is retained for rollback; 0.3.1 cannot read new disk manifests.
Duplicated live instances retain independent backup identities. Sources used
by saved states are retained; there is no automatic saved-history cleanup.

Disk status/cache counters are visible in FILES. mlock is attempted only for
these cache pools; PREFILLED indicates unavailable locking and is not a failure.
The plugin does not change system memory-lock limits, thread priorities or
firmware. This architecture does not by itself prove low overall CPU usage.

## Build and verification

Source: https://github.com/sttm/mpc-looper

With Docker Desktop running, from the repository root:

```
./plugins/'MPC Looper Disk'/build.sh
./plugins/'MPC Looper Disk'/build.sh sanitize
```

Uses the shared vendored SDK, fonts and header-only Signalsmith dependencies.
Outputs are plugins/MPC Looper Disk/build/sttm - VST - MPC Looper/ and
plugins/MPC Looper Disk/dist/. All required source, SDK, fonts and textures are
vendored. The build does not publish releases automatically.

Core/tempo/pedal/memory/integration tests and the real VST ABI simulator run
before packaging. See [Validation](<plugins/MPC Looper Disk/VALIDATION.md>). First-party code is MIT; dependency/font notices are in
THIRD_PARTY.md. Physical texture originals and prompts are under
assets/physical-v1/; only sized UI sprites are installed.

## Fader maximum (0.6.2)

SETUP FADER MAX selects 0 dB (default) or +6 dB as the top of each fader.
The whole fader travel follows this range. Raising the limit preserves current
gains; lowering it clamps gains above 0 dB. It is not a master output boost.
The four native bank level controls use appended UI parameters 90..93; legacy
level and Selected Level MIDI mappings remain available and obey the ceiling.
CONTROL Q2 retains the legacy Selected Level range, so its last portion is
clamped at unity with the 0 dB ceiling. The on-screen fader spans the full range.
Original 89 parameter IDs/order are preserved; five parameters are appended.
On a fresh instance, older projects without a saved ceiling use the 0 dB maximum.

## Downloads

Published releases: https://github.com/sttm/mpc-looper/releases

Version 0.7.18 is supplied as `mpc-looper-0.7.18-mpc.zip`, containing
both ARM architectures inside the VST2 Plugins layout. Preserve the full Content folder during updates.

## 0.6.2 performance changes

Warp bypasses spectral processing at capture tempo and drains an active renderer
through its existing fade-out when returning to that tempo. Disk look-ahead
follows effective Warp demand, including active transitions.

Asynchronous disk completion/error checks and source publication run once per
audio block; capture, overdub and transport deadlines remain sample-accurate.
The per-frame convenience API retains automatic checks. Atomic memory ordering
and cache epoch protection are unchanged. Source tempo ratios and output gain
coefficients are cached until their inputs change. Unchanged UI telemetry is
not rewritten. The change-filtered host notification worker stays at 20 Hz.

Identical PNGs share one image path, preserving pixels, animation frames,
layout and orange Q-Link bounds. That version kept a 16 MiB audio cache;
0.7.3 increases it to 17 MiB to support continuous overdub version rotation.

## 0.7.2 playback menu and accuracy

Each loop has three direct buttons. The arrow toggles forward/reverse without
changing speed. Minus selects Half, plus selects Double; pressing the already
active speed button returns to 1x. Speed changes preserve direction. Half/Double multiply the playback
rate by 0.5/2; Sync also follows host BPM. With Sync and Warp enabled, pitch is
preserved; otherwise playback speed changes pitch. Reverse changes direction.
Changes use a short crossfade. The stored recording is not modified.

The playback buttons are disabled during armed capture, REC, armed overdub, OVERDUB and
completion of the last overdub write. Core checks also reject automation in
those states. Return to Normal before recording or overdubbing; SET NORMAL
indicates a blocked edit request. A stopped non-empty loop can still start
playing with its chosen playback mode.

All original 94 parameter IDs/order are retained. Playback modes 94..97 and
read-only edit locks 98..101 are appended. Old session backups default these
modes to Normal. New modes are saved with the project/session. Native value-overlay
serialization preserves the SDK's intentional duplicate version keys.

Offline tests cover 27 exact capture/grid/WAV scenarios, all six playback modes
with Warp off/on, edit locks, reverse disk prefetch, original versus processed
exports and saved state. A 120 BPM one-bar click WAV is supplied separately
for checking actual MPC routing and capture alignment. Physical input latency
still requires a hardware loopback measurement; no guessed offset is applied.

This local test build has not been published or device-verified.

## 0.7.2 direct playback controls

The FX popup is replaced by three round buttons with arrow, minus and plus
icons. Reverse preserves Half/Double and speed changes preserve direction.
Active speed is highlighted; the reverse arrow points left. During edits,
dim artwork replaces clickable controls; core edit locks remain unchanged.
All buttons write the existing six-state parameter directly, so no additional
parameters, proxy state, DSP work or continuously animated graphics are added.
Native choice labels from 0.7.1 are retained. Packaging checks all 72 button
transitions, direction/speed independence, edit-lock visibility and geometry.

## 0.7.3 continuous overdub and defaults

Continuous disk overdub uses four bounded version windows instead of three, so
Undo, the previous published/audible source, the current pass and the next write
do not exhaust the version pool at a callback boundary. Four-loop audio caches
are now 17 MiB (+1 MiB); this excludes Warp, graphics and host allocations.
Disk stalls or an export pinning an older version can still exhaust finite resources;
BUSY remains a protective state rather than permission to overwrite live data.

The plugin remains an audio effect. The documented MPC SDK delivers MIDI only
to instruments, not effects, and provides no virtual MIDI-port registration API.
Direct routing of an MPC MIDI track/pads into this effect is not implemented.

## 0.7.4 per-loop settings drawers

Tap `...` beside a loop heading to unfold its settings face, then tap it again
to return to recording controls. Each drawer has Direction, Half/Double,
Sync Tempo, Warp and OFF/BEAT/BAR Quantize. STOP and REC/PLAY remain available below the drawer. Other loop columns can be opened or closed independently. No timed fold animation
is used: the SDK switches cached images and native controls only.

Sync and Warp are independent for each loop. Warp enables that loop's Sync;
switching Sync off disables only that loop's Warp. Mode edits end an unfinished
edit only on the affected loop. A global BPM change retains the existing edit
completion behavior. Current Playback WAV export uses each loop's own modes.

The LOOPS footer offers Quantize for the selected loop. Export All WAV is now
accessible only in FILES. GROUP launch keeps a shared deadline, using the
coarsest quantization among its members (or MEASURE resume when selected).

The original 102 parameter IDs/order are unchanged. New per-loop Sync parameters
102..105, Warp 106..109 and Quantize 110..113 are appended. Legacy global
controls remain available for saved automation; writing one applies its setting
to all loops. Old projects inherit their previous global modes; new projects
restore the individual settings after the legacy parameters.


## 0.7.5 layout adjustment

STOP moves left without changing its size or square icon. Direction/Half/Double
move lower inside the drawer; the mode label sits above them. Processing and
parameter identity/order are unchanged from 0.7.4.

## 0.7.6 drawer and transport

Each drawer uses a dedicated MPC parameter handle. STOP and REC/PLAY stay
visible with the drawer open or closed. Clear, Undo and the gain fader share
space with the settings area. The host can restore drawer positions with the project.

## 0.7.8 automatic Warp cache

Playing loops whose Warp ratio differs from one can render a temporary disk
cycle at low priority, one job at a time per instance. Setup shows FROZEN
for the selected loop while it is playing from this cache. Source audio,
Undo and exported files still use the original version. Changing BPM, speed
or direction invalidates the cache and requests a new cycle. Live Warp
continues while a replacement is prepared. The audio thread switches at the
current phase with a short transition once the cache has enough data.

A cache uses 1.75 MiB of fixed audio pages and at most 256 MiB of temporary
disk space per rendered version. The cache file is unlinked after rendering
and its descriptor is released off the audio thread. The renderer also uses
fixed scratch space. During replacement, old and new caches can coexist
briefly. Failed or oversized renders fall back to live Warp. The normal
recording disk cache is 17 MiB, excluding graphics, DSP and host memory.
