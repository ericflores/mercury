# What another open station suite does (Nexus), and what to borrow

Read 2026-12-14 from the public repository (GPL-3.0, commit `460efb3`) by a
reviewer; three points re-checked in the code (the 6-minute transmit
watchdog, the 0.005 MHz dial tolerance, the "reasoned, not measured"
comment on a silence threshold). The rest is the reviewer's reading.
Nothing here is built or measured in Mercury. Its documentation is stale in
places (it says v0.2.0, the changelog is at 1.24.x): where they differ, the
code is reported.

## To borrow (noted only; no proposal written)

1. **A ladder of "why nothing decodes"**, in the user interface and on the
   control port. Nexus's is in its APRS and SSTV views, ordered from the
   most actionable: the radio cannot cover the frequency; monitor off;
   dial more than 0.005 MHz from the channel the operator chose (judged
   against the operator's channel, CAT speaks first); no audio arriving
   for 5 s; something decoded (latched); frames seen but CRC failed in the
   last 60 s; silent (peak under -60 dBFS: "normally the squelch is
   closed"); listening (hiss expected about -30 to -25 dBFS). Rules worth
   keeping: "nothing arriving" (a broken path) is kept apart from
   "arriving but silent" (a wrong level), because the fixes are opposite;
   a "starting" state so that arming raises no alarm; a "transmitting"
   state outranks input judgement. Its silence threshold is, in its own
   words, reasoned and not measured: ours would need levels from real
   radios.
2. **Tell the operator why a call got no answer** (audit, section 4.3:
   today 200 s of silence for a station on another revision, a busy one, an
   absent gateway and a gateway that scans). Small once item 1 exists.
3. **One transmit watchdog with a stop hold** released only when the
   operator re-arms, and a start that commands nothing on the radio until
   the operator acts. Mercury has `max_keydown_s` (off by default); the
   hold and the read-only start were not found.
4. **Classify against a stored anchor and fall back to the safe case when
   ambiguous** (Nexus accepts a retransmission only with a stored failed
   frame within +-10 Hz and 30 s, and a winner 1.10 over the runner-up):
   the stance of the knock's unique-word veto.
5. **Label every figure as simulation or on-air, and publish corrections**
   (Nexus moved its 50 % point from -11 to -13.5 dB and said so).

## Not to borrow, and why

- **Its incremental redundancy.** The mother code is a parity extension of
  LDPC(174,91); the retransmissions cannot be decoded alone; the receiver
  keeps raw complex samples (about 21 KB a slot), not LLRs. Its gains
  (+1.3 dB AWGN, +3.2 dB at 1 Hz fading, 3 transmissions) are against one
  shot, not against repeating and combining; the comparison it gives is
  design analysis, with no code or test. A retransmission is identified
  by frequency and time only, with no message id: unsafe on a gateway's
  shared channel. Mercury's carousel already sends new redundancy each
  round; a proposal would first need that comparison (and our own result
  for combined repeated CALLs was 0 to 0.3 dB).
- **UTC clock.** Nexus needs it (a few tenths of a second is fatal); Mercury
  is asynchronous, which is why it works behind scanning hosts.
- **Licence lockout**: US classes only, the default class locks nothing.
- **Its channel model**: AWGN in Rust; the fading model leaves the chirp
  unfaded, which flatters its quoted 3.7 dB penalty. Its headline -15 dB
  is the known-timing path, a best case.
- Tempo moves one 77-bit message per 4 s slot: nothing for long transfers,
  scanning gateways or many callers.
- The logbook, maps, awards and panadapter are another product.
