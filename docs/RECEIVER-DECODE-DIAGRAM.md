<!-- The brief behind docs/RECEIVER-DECODE-DIAGRAM.svg: the facts the diagram draws, each checked against the code on 2026-12-03. The SVG was drawn by an external model from this brief, then reviewed and corrected by hand. Update both together. -->





# Mercury receiver: how a frame is decoded (the brief behind the diagram)

Mercury is an HF data modem. Audio from the radio (8 kHz, 16-bit) goes to
several decoders running side by side. Each decoder is bound to ONE mode,
chosen from the ARQ (session) state: the receiver never guesses the mode
from the audio. A frame that decodes goes to the ARQ. Optional receive
improvements are behind switches (ini key in [audio] / environment
variable); "OFF by default" means the stock behaviour is unchanged when the
switch is off.

## 1. Audio front end (rx_thread)

1. Capture audio. While this station transmits, nothing is decoded.
2. Optional cleaners on the captured audio, in this order: carrier notch
   (rx_notch), impulse blanker (rx_blanker), band-stop for narrow foreign
   signals (rx_bandstop; only into the payload decoder and only on the wide
   modes DATAC1, DATAC17, QAM16C2 and their W variants).
3. The same audio is copied to every decoder ("plane"):
   - CONTROL plane: always mode DATAC16 (ARQ_CONTROL_MODE). Its codec also
     decodes the SHORT CONTROL FRAME (PSKC) from the same audio.
   - PAYLOAD plane: one mode at a time, set from the ARQ state
     (peer_tx_mode: the mode the peer transmits on; DATAC15 when no session).
   - MFSK CALL LISTENERS (two, while listening for calls): the station's own
     MFSK floor (1 kHz MFSK, or 500 Hz MFSK_N32 at 500 Hz bandwidth) and the
     other floor.
   - MONITOR decoders (only when the host turns MONITOR on): one per mode,
     for display only, never to the ARQ.
   - A pattern detector (not a decoder): short tone patterns used as ACKs.
4. When the control plane decodes a frame, the payload plane drops its
   sync (except on MFSK/PSK modes) so it re-acquires cleanly.

## 2. How the mode is decided (the "rung ladder")

The receiving station chooses which rung (mode) the peer should send on,
from what it received: best measured goodput, excluding rungs that lost 4
frames in a row and rungs whose SNR threshold is more than 3 dB above the
smoothed SNR; it probes upward and falls back. It names the rung in its
POLL; both ends bind to it, and the payload plane follows (peer_tx_mode).

Ladders (level 0 = most robust):
- 2300 Hz: MFSK (floor) -> MFSK_W2 -> PSK3 -> DATAC3 -> DATAC1 -> DATAC17 -> QAM16C2
- 2750 Hz: same, with DATAC17W and QAM16C2W at the top
- 500 Hz:  MFSK_N32 (floor) -> DATAC15 -> DATAC4 -> DATAC3 -> DATAN1 -> QAM16N1 -> QAM16N2
SNR thresholds (examples): MFSK_W2 -6.5 dB, PSK3 -3, DATAC15 -7, DATAC4 -6,
DATAC3 -1, DATAC1 +3, DATAC17 +5.5, QAM16C2 +11.5; the floor has none.

The smoothed SNR (EMA of each decoded frame's SNR) also travels back to the
peer inside every control frame; the peer uses it for its own start rung
and to choose the control frame's mode (below).

## 3. Control plane: DATAC16 + the short control frame (PSKC, new)

- The control codec runs two demodulators on the same audio: FreeDV DATAC16
  and PSKC, the short control frame: 3 carriers (900/1500/2100 Hz),
  differential QPSK at 100 baud, no preamble, 133 symbols a carrier,
  LDPC rate 0.2, 14 bytes + CRC in 1.42 s.
- The SENDER picks: PSKC when the peer reports hearing it at >= 3 dB,
  otherwise DATAC16. The receiver needs no signalling: it decodes both.
- If PSKC decodes, DATAC16's sync is dropped (it may have locked onto the
  PSKC middle carrier). If both decode in one step, DATAC16's frame first,
  PSKC's on the next step.
- To a peer that cannot hear the control mode at all, control frames go on
  the MFSK floor instead (marked with a 0x07 byte).
- A failed PSKC frame gets no second decode. A failed DATAC16 frame goes to
  the KNOWN BITS and OSD stage (section 5).

## 4. Payload plane, OFDM modes (FreeDV DATAC*, QAM16*): attempts on a packet

1. Stock decode: soft bits (LLRs) -> LDPC sum-product (up to 100 iterations;
   50 for QAM16C2) -> CRC. LDPC decoder: stock, or the flat SIMD decoder
   (rx_ldpc_fast, same bits, less CPU); optional early stop (rx_early_stop).
2. Only if the CRC failed, in order, stopping at the first that passes:
   a. HARQ chase combining with earlier copies (ON by default; off on
      DATAC16 and in seeded carousel sessions)
   b. noise-weighted soft bits, when one carrier is much noisier (rx_noise_weight)
   c. alternative channel estimate (rx_chanest)
   d. cyclic-prefix recycling (rx_cp_recycle)
   e. profile replay (rx_profile_track)
   f. decision-directed re-estimate, up to 2 rounds (rx_decision_directed)
   Each needs >90 % parity checks satisfied and the CRC.
3. CRC classes: "seeded" (the session's CRC seed: frames of this session
   only) or "plain".

## 5. Known bits and the OSD decode chain (failed DATAC16 control frames)

Hypotheses ("known bits"): the ARQ predicts, from its state, the control
frames it may receive next, at most 2:
- CALLING -> the ACCEPT; LISTENING -> a CALL to my callsign;
- ACCEPTING -> a repeat of the CALL, the carousel POLL;
- CONNECTED -> STATUS or POLL or REQ, then DISCONNECT;
- DISCONNECTING -> DISCONNECT.
Each hypothesis is a mask of the bits certain from the state (CALL ~23 bits,
DISCONNECT 56, ACCEPT ~81 of 128 data bits) and the CRC class it must have.

On a failed DATAC16 packet (soft bits kept):
1. For each hypothesis, most likely first: decode again with its bits
   PINNED (LLR +-100).
   - Without OSD: stock LDPC 100 iterations; accept only if converged,
     every pin held, and CRC of the hypothesis's class.
   - With the decode chain (rx_osd): pins -> sum-product capped at 25
     iterations (posteriors summed over the iterations) -> if the BP word is
     a codeword holding the pins and the CRC passes: done. Else OSD
     (ordered-statistics decoding, order 2, list of 4 candidates) on the
     summed posteriors; each candidate that holds every pin goes to the CRC;
     the CRC is the only judge.
   - OSD GATE (new, rx_osd_gate): skip the OSD when BP left more than 270 of
     the 512 parity checks unsatisfied (a word BP made nothing of).
2. If no hypothesis recovered it and rx_osd is on: one more chain with
   NOTHING known (the frame may be one nobody predicted), trying the seeded
   then the plain CRC class.
So at most 3 OSD runs per failed packet. Switches: rx_known_bits, rx_osd,
rx_osd_gate, all OFF by default.

## 6. MFSK modes (the floor): BICM-ID loop with priors

Modes: MFSK (32 tones at 31.25 Hz, ~1 kHz, 13.5 s burst; floor at 2300/2750
Hz), MFSK_N32 (32 tones at 15.625 Hz, 500 Hz, 26 s; floor at 500 Hz),
MFSK_W2 (32 tones at 62.5 Hz, 2 kHz, 6.6 s; rung 1). All: rate-1/2 LDPC,
N=1600, a 100-byte frame (98 + CRC).

Acquisition: preamble correlation over frequency offsets (about +-94 Hz),
postamble as a second anchor; payload read at the last frame's clock ratio,
else a +-2 % ratio search; a burst with a gap is read in two parts (split).

On each read, in order, stopping at the first that passes the CRC:
1. Demodulate tone energies -> soft bits (max-log) -> stock LDPC min-sum
   (50 iterations) -> CRC (the CRC decides).
2. BICM-ID loop (rx_mfsk_iterative): up to 3 rounds of
   [exact log-MAP demapper (Rayleigh fading metric) using PRIORS = the
   decoder's extrinsic information on the other bits of each symbol]
   -> [sum-product, 25 iterations] -> CRC after each round. The decoder's
   output feeds back to the demapper as the next round's prior (FEEDBACK LOOP).
3. Known bits on the floor (rx_known_bits): each hypothesis laid out as the
   floor sends it (98 bytes, padding zero: 695-776 of 784 bits known)
   pinned in the decoder input; stock LDPC; accept if converged, pins held,
   CRC of its class.
4. Hypotheses through the loop (new, rx_mfsk_kb_loop): each hypothesis's
   bits as priors of +-500 in the loop's demapper (this removes the tones
   that disagree with them) and in the decoder; 3 rounds; same acceptance
   rule. Bench: +2.7 % frames over step 3, no wrong frame.
5. MFSK HARQ (payload plane, unseeded): average soft bits of up to 4 copies
   within 90 s and decode again.

## 7. After a frame decodes

- Seeded CRC (this session's frame) -> the carousel (ARQ) with its SNR and
  age. Plain CRC -> parsed: CALL, CQ, ARQ control/data, broadcast, station.
- The frame's SNR updates the smoothed SNR -> rung choice (section 2) and
  the SNR reported to the peer (which picks PSKC vs DATAC16 and its start
  rung). Monitor frames go to the display only.

## Switches summary (all OFF by default unless noted)

rx_notch, rx_blanker, rx_bandstop, rx_chanest, rx_cp_recycle,
rx_profile_track, rx_noise_weight, rx_decision_directed, rx_early_stop,
rx_ldpc_fast, rx_mfsk_iterative (all of these in the trial switch
rx_improvements / MERCURY_RX_ALL); rx_known_bits, rx_osd, rx_osd_gate,
rx_mfsk_kb_loop (not in it); HARQ is ON by default (MERCURY_HARQ=0 turns it off).
