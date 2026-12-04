# 33 — A shadow decoder for A/B on the air (issue #33)

**Kind:** receiver side, a test instrument; no wire change.
**Depends on:** 00-bench (`utils/rx_replay` is its offline form).
**Switch:** `MERCURY_SHADOW=<switches>` / `[audio] rx_shadow`, default off.

## Goal

Say, on a real link, what a receiver change is worth: run the stock
receiver and the changed one on **exactly the same audio at the same time**,
let only the stock one drive the session, and log frame by frame what the
changed one would have added or lost.

## Why

Two sessions never see the same channel (handbook, pitfall 19), and on the
air nothing can be repeated. The controlled comparison is the same samples
through both receivers. The programme has it for recordings
(`MERCURY_RX_DUMP`, `utils/rx_replay`); this is the same comparison live,
for trials that last hours and where nobody wants to carry recordings
around. The idea is the fork owner's.

## Facts

- `rx_thread()` (`modem/modem.c`) reads the capture buffer and hands every
  chunk to several workers, each with its own ring and thread
  (`rx_worker_t`): the control plane, the payload plane, the call listeners
  and, in monitor mode, one decoder per mode. A monitor worker already
  "never feeds link metrics" and sends frames to the host instead of the
  ARQ (`monitor` flag).
- Audio pre-processing (notch, blanker, band-stop) runs in `rx_thread()`
  before the tee; the band-stop already gives one plane a different copy of
  the audio than the others (`pay_audio`).
- The receiver switches are read when an instance is opened
  (`fdv_open` and the `*_setting()` functions in `modem/modem_freedv.c`),
  from process-wide values and environment variables. Two instances of one
  mode with different switch sets are not possible today.
- The payload plane's mode changes between rounds (`rx_decoder_bind_mode`);
  the session's CRC seed is applied to instances
  (`modem_apply_crc_seed`).
- The timing log names the attempt that delivered a frame
  (`rx decode path N`).
- Upstream 1.9.25 added a PSK rung (`modem/modem_psk.c`) and a 2 kHz MFSK
  rung; none of this fork's receiver switches acts on them, so a shadow has
  nothing to add there.

## Design

1. **Per-instance switch sets.** `fdv_open()` takes the set from a
   thread-local or an argument instead of the process-wide values, so the
   pool can hold, for each OFDM mode, a second instance opened with the set
   named by `MERCURY_SHADOW` (`all`, or a `+`-joined list of the bench's
   tokens: `t4f3+cp4+pt+nw`).
2. **The shadow worker.** One more `rx_worker_t`, bound to the payload
   plane's mode whenever that changes, with the same CRC seed, fed the same
   chunks. Where the shadow's set includes a switch that works on the audio,
   it gets its own filtered copy and the live planes get the unfiltered
   one. It is a monitor-kind worker: nothing it decodes reaches the ARQ,
   the metrics or the host.
3. **The comparison.** Both workers report each delivered frame (mode, a
   hash of the bytes, the sample count at which the burst ended). A frame
   reported by both within one burst length is `both`; otherwise `shadow
   only` or `live only`. One timing-log line per frame that is not `both`,
   one counter line a minute and at the end of the session:
   `shadow: mode=DATAC1 both=41 shadow_only=6 live_only=0`.
4. **Reading it.** `utils/onair_ab.py` adds up the lines of a log.

## What it does not say

A frame only the shadow decoded would have changed what the peer sent
next. The log counts frames, exactly; how the session would have gone
still takes sessions, compared in numbers.

## Tests

- Unit: with the switch off no second instance is opened and no worker
  started; with it on, the live plane's decoded bytes and timing are those
  of a run without it (same recording through both builds).
- Integration: a session over the disturbed NVIS preset with
  `MERCURY_SHADOW=all` and `MERCURY_TEST_RX_DUMP=1`; the shadow's counts
  equal what `rx_replay stock,<set>` reports on the receiving station's
  recording.
- CPU per rung with the shadow on (`utils/modem_cpu_probe`).

## Acceptance

- The counts match `rx_replay` on the same audio, frame for frame.
- With the switch off, nothing changes; with it on, the session's outcome
  and timing are those of the stock receiver.

## Not in scope

Letting the shadow's frames into the session (that is turning the switches
on); the PSK and MFSK rungs.
