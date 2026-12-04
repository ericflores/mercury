# Design review request: making an open-source HF data modem's connection experience world class

You are asked to act as a senior communications-systems architect with deep knowledge of HF radio (ALE 2G/3G/4G, STANAG 4538/5066, HFDL, PACTOR, VARA, ARDOP), cellular (RACH, HARQ, DRX/paging, access barring, priority and pre-emption), Wi-Fi/Bluetooth/LoRa MACs, satellite access (DAMA, CRDSA), deep-space and delay-tolerant networking, underwater acoustics, trunked radio, coding theory and queueing theory.

We want your independent proposals. Do not be polite about our current design: say what is wrong with it and with our framing. Mark clearly what you know as fact, what you estimate, and what you are guessing. Do not invent citations or numbers: when you quote a standard or a system, name it and say how confident you are.

## 1. The system

Mercury (Rhizomatica, GPL) is an HF data modem written in C. It runs on PCs and Raspberry Pi class boards, uses an SSB transceiver through a sound card (audio passband about 2.3 to 2.75 kHz, half duplex, transmit/receive switching of tens of milliseconds to more than 100 ms depending on the radio, transmitters limited in peak power), and presents the TCP command interface of a commercial modem (VARA) so that existing Winlink software (the gateway software RMS Trimode, and the clients Winlink Express and Pat) can use it unchanged. Winlink is radio e-mail: a client station calls a gateway station, exchanges mail with the B2F protocol, and disconnects.

Physical layer: OFDM modes vendored from codec2 (DATAC family, LDPC coded, pilot-aided coherent PSK/QAM), three-carrier differential PSK, and non-coherent MFSK with LDPC for the floor.

ARQ ("carousel"): per direction the RECEIVER chooses the mode and the number of frames of the next round ("send me up to N frames in mode M"). Data is cut into blocks of up to 96 pieces of 24 bytes, Reed-Solomon erasure coded: any K pieces rebuild a block, so a poll says how many pieces a block still needs, never which. A frame that fails its CRC is discarded (no soft combining across retransmissions today). The caller is the session's only timing master: it keys on its own timers; the callee keys only in slots anchored to the end of a keydown of the caller that it decoded. A keydown (round) is capped at 30 s of airtime and 16 frames. Control frames are 14 bytes: on DATAC16 (about 3.5 s on the air), or on a short three-carrier PSK frame (1.42 s) when the peer hears us at 3 dB or better, or on the MFSK floor. At the MFSK floor a round is answered with a short tone pattern (a Welch-Costas burst, bound to the session) meaning "keep going" or "block delivered". Per-turn dead time: guards of 700 ms and 900 ms, a decode bound of 1 s for OFDM and 4.5 s for MFSK, so a round on an OFDM rung costs about 6.4 s of overhead with a DATAC16 control frame and about 4 to 5 s with the short one.

Mode ladder of the 2300 Hz session bandwidth (payload bytes per frame, single-frame airtime, the SNR in 3 kHz at which the rung is allowed, which is its 90 % decode point on white noise plus about 1.5 dB):

| rung | mode | bytes | seconds | allowed from |
|---|---|---|---|---|
| floor | MFSK (1 kHz wide) | 98 | 13.5 | below -6.5 dB (works to about -13 dB) |
| 1 | MFSK 2 kHz | 98 | 6.95 | -6.5 dB |
| 2 | PSK3 (3 carriers DQPSK) | 133 | 4.30 | -3 dB |
| 3 | DATAC3 | 126 | 3.82 | -1 dB |
| 4 | DATAC1 | 510 | 4.81 | 3 dB |
| 5 | DATAC17 | 1184 | 5.90 | 5.5 dB |
| 6 | QAM16C2 | 1183 | 3.30 | 11.5 dB |

There are also a 500 Hz ladder (floor: MFSK on 32 tones, 27 s a frame) and a 2750 Hz ladder (top rung 1169 bytes in 2.85 s from 13.5 dB).

Connect: the CALL is a 14-byte frame (caller callsign arithmetic-coded, CRC16 of the called callsign, a 7-bit session id, a 2-bit bandwidth token, a 2-bit protocol minor revision that is now at its last value). The first two CALLs go on DATAC16 (about 3.5 s each, about 7 s apart); then the caller alternates the MFSK floor (13.5 s), DATAC16 and the 500 Hz MFSK (27 s), with longer waits, for up to 300 s. The ACCEPT is another 14-byte frame carrying the start rung and the SNR measured on the CALL. The gateway's modem tells its host "PENDING" as soon as a decoder locks onto a frame (about one second into it), which is what a scanning host stops on. Two stations of different protocol minors do not connect: the newer one ignores the older one's frames, so the user sees silence. There is no capability negotiation: both ends must map rung numbers to the same modes.

A third station cannot decode the frames of a session in progress (they are seeded per session). A caller that hears the connect exchange of two other stations holds its own CALLs for 180 s plus a random 0 to 30 s (an open-loop guess of how long the session lasts).

Project rules: every new feature has a switch and is off by default; receiver-only features must work against an unmodified peer; any change of what is transmitted must be negotiated; nothing is claimed without a measurement on the project's simulators (a protocol simulator in virtual time, Watterson channel simulators, and real binaries joined by simulated audio).

## 2. Evidence

**A gateway operator's public evaluation (November 2026).** He ran Mercury behind RMS Trimode, disguised as VARA HF, next to ARDOP on the same frequencies. Findings: Mercury "requires a long connection period", so he set the scan dwell to 15 s, against 3 s for VARA HF, ARDOP and PACTOR. "If all is well on the first attempt, it will connect in under 6 seconds"; otherwise the delay between retries grows and "it can be around 3 minutes" before the caller stops. The software was "subject to restarts". Releases a few weeks apart were not compatible with each other. Throughput, before a recent speed improvement, "appear[ed] to compare equal to ARDOP". He considered switching to another modem.

**Other operators (project issue tracker).** RMS Trimode listens 4 s per frequency and is deaf for 0.5 s while it retunes; with more than two frequencies in the scan list connecting to Mercury was called "a true roulette". "This whole pattern leads to several minutes long decisions, just for a simple email check." ARDOP answers a call in under 2 s. On the air, a third station that had heard two others connect then transmitted 13.5 s and 27 s CALLs over their session for three minutes.

**Our measurements (protocol simulator: real ARQ code, frames judged against each mode's decode point, modem DSP not run; medians of 10 seeds).** Time of a whole Winlink session, from the CONNECT to both stations idle again, in seconds. "check" = nothing to exchange (banner, client hello, quit: 2 changes of direction); "send 1 kB" has 5 changes of direction, "receive 5 kB" has 6:

| channel (SNR in 3 kHz) | check | send 1 kB | receive 5 kB |
|---|---|---|---|
| 20 dB, no fading | 41.6 | 55.6 | 76.7 |
| 10 dB | 45.1 | 76.0 | 118.2 |
| 5 dB | 43.1 | 101.2 | 140.7 |
| 0 dB | 64.5 | 180.5 | 341.1 |
| -5 dB | 71.0 | 217.2 | 602.1 |
| -8 dB | 185.3 | 522.5 | 1361.5 |
| flat Rayleigh, mean 10 dB, 0.1 Hz | 55.0 | 111.0 | 196.4 |
| flat Rayleigh, mean 0 dB, 1 Hz | 64.5 | 231.2 | 522.8 |
| client heard at -8 dB, gateway heard at +15 dB | 178.8 | 549.6 | 372.4 |
| symmetric 15 dB, for comparison | 46.8 | 71.9 | 83.0 |

On the perfect link the connect takes 8.5 s, the gateway's 60-byte banner arrives at 15.1 s, and the hang-up takes 12 s. In the asymmetric case (a low-power client and a strong gateway) receiving 5 kB over the +15 dB direction takes 4.5 times longer than on a symmetric 15 dB link: the weak return path carries the acknowledgements.

Steady-state throughput, 64 kB one way including the turns, bytes per minute, no fading: 15,300 at 15 dB and above; 8,600 at 10 dB; 4,400 at 5 dB; 1,500 at 0 to 3 dB; 1,350 at -3 dB; 600 at -5 dB; about 280 at -10 dB. For scale, a 2020 Winlink study on a hardware channel simulator (multipath "good" channel, so harder than ours) charts approximately: VARA HF 2300: 25,000 at 20 dB, 21,500 at 15, 11,500 at 10, 5,000 at 5, 2,800 at 0, 1,500 at -5; PACTOR 4: 30,500, 28,000, 22,000, 13,500, 5,000, 1,800; PACTOR 3: 13,000, 11,700, 10,000, 7,000, 3,500, 1,700; ARDOP 2000: 4,000, 3,300, 2,300, 1,500, 1,000, 500 (values read off a chart).

A scanning gateway on real binaries (first trials, white noise at +5 dB, calls spread over the scan cycle): with a 4 s dwell and two channels, 7 of 8 calls connected within 30 s (median 7.8 s) and one not within 200 s; with four channels, 4 of 6 within 30 s, the rest took up to 67 s.

**Emergency congestion (reported by the project owner, an emergency-communications operator).** During a major emergency the band fills up: many clients call the few reachable gateways at once, on few frequencies, and it becomes almost impossible to pass a message; VARA HF fails there too. Stations cannot all hear each other (skip zones: hidden terminals are the norm), each gateway serves one session at a time, sessions last minutes, callers retry blindly, and the strongest caller wins. A solution here could make this modem the preferred transport for emergency communications.

## 3. The problems

- P1. Capture: a gateway that scans (4 s per frequency, 0.5 s deaf) misses calls; operators must stretch the dwell to 15 s, which slows the gateway for every mode it serves.
- P2. Link setup: 8.5 s at best, minutes when the first calls are missed; a caller learns that nobody is there only after about 3 minutes.
- P3. Dialogue cost: the application protocol (B2F) is chatty, and every change of direction costs seconds (control frame, guards, decode bound). An empty mail check takes 42 s on a perfect link.
- P4. Throughput: about half of VARA's and a third to a half of PACTOR 4's across the range, with a hole between -3 and +3 dB (1,500 bytes/min) and a slow region below -5 dB.
- P5. Asymmetric links (low-power client, strong gateway; or different local noise): each direction picks its own mode, but the strong direction is throttled by the weak return path.
- P6. Fading: failed frames are thrown away; no HARQ soft combining, no incremental redundancy; the simulator's flat Rayleigh results fall steeply.
- P7. Congestion under emergency load: no queue, no priority, no fairness, blind retries, hidden terminals, sessions opaque to third stations.
- P8. Operational reliability: restarts in the field; the Windows build (where most gateways run) is compiled in CI but never executed there.
- P9. Version compatibility: wire-breaking releases weeks apart; a 2-bit version field at its last value; no capability negotiation; a mismatch looks like silence.
- P10. Discovery: a client does not know which gateway and frequency is reachable now, or whether the gateway is busy, before it transmits.
- P11. Ecosystem: the modem runs disguised as another product; gateways are listed as that product; no official listing.
- P12. Measurement: no shared yardstick with the systems it is compared against.

## 4. What we ask for

1. For each problem P1 to P12: the mechanisms you would use, and which existing system or field each comes from. For each mechanism: how it works here in concrete terms (frame lengths, timings, bits), why it fits HF and half-duplex SSB radios, the gain you expect and the reasoning behind the number, the cost and the risks, whether it changes what is transmitted (needs negotiation) or only the receiver, and how to measure it in simulation before building it.
2. P7 in depth. Design a multiple-access scheme for one gateway and many callers with hidden terminals on a narrow half-duplex HF channel: how callers request service without colliding, how the gateway queues, orders and polls them, priority and pre-emption for emergency traffic, fairness for weak stations, what a waiting station hears and does, how much capacity it should give over blind retries (with the arithmetic), and how it degrades when some stations do not implement it. Consider very short emergency messages carried in the signalling exchange itself, broadcast for one-to-many traffic, and serving several narrow sessions side by side in one passband.
3. An integrated architecture: how the pieces reinforce each other, which share machinery, and the order to build them in, with the first three steps justified by expected gain per effort.
4. What NOT to do: ideas that look attractive and that you expect to fail on HF, and why.
5. Flaws in our framing or measurements, and the measurements you would demand before believing any claim.

Be concrete and quantitative. Length: as long as it needs to be, up to about 6,000 words.
