# 38 — A decode chain for a failed frame (issue #38)

**Kind:** receiver only; no wire change. **Depends on:** 05 (known bits),
12 (OSD); the MFSK loop is new. **Switches:** one per stage, all default
off: `[audio] rx_known_bits` / `MERCURY_KNOWN_BITS`, `[audio] rx_osd` /
`MERCURY_OSD`, `[audio] rx_mfsk_iterative` / `MERCURY_MFSK_ITERATIVE`.

## Goal

Recover more of the frames whose first decode fails, with the CRC as the
only judge of whether a frame is right. Designed with the fork's owner:
known bits, then sum-product, then (MFSK only) a loop between demodulator
and decoder, then OSD.

## Facts

- `docs/OSD-KNOWN-BITS-FINDINGS.md` (measured 2026-12-02, DATAC16 control
  frames): DATAC16 is an effective (640,128) code whose 128 unused data bits
  are already pinned (`interldpc.c`, LDPC_PROT_2020). Of 112 payload bits a
  receiver knows 81 of an ACCEPT and 92 of a STATUS for certain; POLL has
  none certain, about 101 predicted right after the first. OSD-2 ordered by
  accumulated BP posteriors recovers 45-56 % of BP failures on AWGN near the
  cliff and 24-42 % on CCIR Poor; with known bits pinned 80-96 % and 57-96 %;
  ~1 ms. The CRC used as 16 parity equations let wrong decodes through; as
  the check none of 2,832 wrong OSD outputs passed. End to end 0.1-1 dB,
  because at the cliff most lost frames never reach the decoder.
- The MFSK floor: 32 tones (`MFSK_M`, `modem/modem_mfsk.c`), 5 bits a
  symbol per stream; soft bits from `mfsk_demod()` (`modem/mfsk/mfsk.c`);
  normalized min-sum, alpha 0.75, 50 iterations (`mfsk_ldpc_decode_ws`,
  `modem/mfsk/mfsk_ldpc.c`); HARQ Chase combining of repeated copies.
- Literature (abstracts and extracts only, see the LDPC research report of
  2026-12-02): iterative demodulation-decoding for noncoherent M-FSK gains
  0.66-0.86 dB (AWGN) and about 1 dB (Rayleigh) at M = 16 and 64 with a
  turbo code and the channel state known (Valenti and Cheng, IEEE JSAC
  2005); nothing found for 32-FSK with LDPC, estimated channel state or
  HF fading. It gives 0 dB on Gray QPSK and at most 0.1-0.2 dB on Gray
  16-QAM: not for the OFDM modes.

## Design

1. **Known bits.** Per frame type, a predictor of the bits the receiver
   knows from its own state (`docs/osd-known-bits-results/` lists them field
   by field). They are pinned with a large LLR. Only bits known for certain
   are pinned by default; predicted ones are a second hypothesis tried after
   the first fails, each hypothesis counted against the CRC's 2^-16.
2. **Sum-product**, as today (OFDM), or the MFSK min-sum.
3. **MFSK loop (BICM-ID).** If the CRC fails: the decoder's extrinsic
   output (its posterior minus the demodulator's input) becomes an a priori
   probability for each bit; `mfsk_demod` recomputes each symbol's bit LLRs
   over the 32 tones with those priors (and the pinned bits, which remove
   half the tones per known bit); the decoder runs again. One to three
   rounds; the CRC is checked after each and the loop stops on a pass.
4. **OSD order 1-2** after everything else failed, on the control codes and
   possibly the MFSK codes of K = 100-200: basis ordered by the BP
   posteriors accumulated over the iterations; the CRC is the acceptance
   check, never extra parity equations.

**Schedule (measured, `docs/osd-cap-results/RESULTS.md`).** Pin the known
bits from the first iteration (one BP run, not two), cap BP at 20-30
iterations with a CRC check at the cap, then one OSD-2: as many frames as
100 + OSD for less than half the CPU. A cap of 10 is enough when ACCEPT's
81 bits are pinned. Resuming BP between OSD attempts ((10 + OSD) × 3)
delivers 1-3 points more at the cliff but costs a hopeless frame more CPU
and more CRC checks; offer it as a setting, not the default.

**MFSK loop (measured, `docs/MFSK-BICM-ID-FINDINGS.md`).** The loop must
use an exact log-MAP demapper with priors and a sum-product decoder; around
today's max-log soft bits and min-sum it gives only 0.3-0.4 dB. Rayleigh
metric, 3 rounds of 15-25 iterations, messages restarted each round:
+0.90 dB on CCIR Poor, +0.88 dB on NVIS, +0.36 dB on AWGN; the Rician
metric gives AWGN +0.55 dB and loses on fading. **Built**
(`modem/mfsk/mfsk_iter.c`, `MERCURY_MFSK_ITERATIVE`,
`docs/MFSK-ITERATIVE-FINDINGS.md`): the Rayleigh loop in float reproduces
the bench frame for frame; end to end +0.15 / +0.77 / +0.65 dB at the 50 %
point of bursts sent. A metric that adapts (a Rician one with K estimated
per read) was measured and not adopted: +0.17 dB on AWGN among reached
frames, but 0.04-0.08 dB lost on fading. On the floor, known bits
come first: control frames are zero-padded to 98 bytes, so 709-753 of 784
payload bits are known, and every such frame that reached the decoder
decoded. OSD-2 at K = 800 adds 0-0.1 dB behind the loop: not on the floor.

## Tests

- Each switch off: bit-identical behaviour (the usual test).
- A wrong pin never delivers a wrong frame: the CRC fails and the next
  hypothesis or OSD runs.
- False accepts on real noise-only windows and wrong-session frames, enough
  trials to resolve 1e-4.
- MFSK loop: frames delivered and CPU per failed frame, 1 to 3 rounds, on
  AWGN, CCIR Poor and the NVIS preset, channel state estimated.

## Acceptance

- Control frames: OSD with known bits recovers at least half the BP failures
  at the cliff on CCIR Poor, with no false accept in the controls.
- MFSK loop: at least 0.5 dB at the floor's 50 % point on AWGN and CCIR
  Poor, or it is not kept.

## Not in scope

Making failed decodes cheaper: each round runs the decoder again, so a frame
that fails everything costs more than today. Decoder speed is separate work
(layered schedule, fixed point, stopping rules). The acquisition limit,
which the measurement showed dominates at the cliff, is proposals 03 and 21.

## Status

The OSD stage of the chain is built for DATAC16 control frames behind
`[audio] rx_osd` / `MERCURY_OSD=1` (off by default, read once at open per
instance): `modem/freedv/ldpc_bp_resume.{c,h}` (sum-product in instalments,
posteriors summed over the iterations, bit-identical to the stock decoder),
`modem/freedv/decode_chain.{c,h}` (pins, capped BP, OSD, the CRC passed in as
a function) and the call sites in `freedv_700.c`, `modem_freedv.c` and
`modem.c`. Measurements in `docs/OSD-CHAIN-FINDINGS.md`. The MFSK loop is
`docs/MFSK-ITERATIVE-FINDINGS.md`.
