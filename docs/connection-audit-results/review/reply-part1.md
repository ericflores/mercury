### Epistemic Key
Throughout this review, claims are marked:
* **[FACT]** — Established physical law, mathematical identity, specification of a named standard (with confidence noted), or direct deduction from your stated system parameters.
* **[ESTIMATE]** — Engineering calculation from link budgets, queueing models, or turnaround arithmetic; typically accurate to $\pm 20\text{–}30\%$.
* **[GUESS]** — Hypothesis about unstated internals of your C codebase or field environment where telemetry was not provided.

---

## 0. Blunt Diagnosis: What Is Wrong With Mercury Today

Before listing mechanisms, you need an unvarnished statement of why operators are abandoning Mercury. You built a **point-to-point leased-line modem** and dropped it onto a **scanned, half-duplex, multi-access fading channel**:

1. **Your MAC layer treats shared HF spectrum as private wire.** **[FACT]** Seeding/scrambling entire frames per session so third parties cannot decode MAC state is catastrophic on half-duplex HF. Combined with an open-loop `180 s + U(0,30) s` hold-off timer and `13.5 s` / `27 s` blind `CALL` bricks, Mercury manufactures its own interference.
2. **Your turnaround budget is haemorrhaging time.** **[FACT]** Guards of `700 ms + 900 ms` plus a `1,000 ms` OFDM (`4,500 ms` MFSK) decode bound equal **2.6 s to 6.1 s of pure dead air per turn** before a single control symbol is even counted. Terrestrial HF propagation is `< 70 ms`; modern SSB PTT switching is `20–120 ms`. **[GUESS]** Your `1.0 s` and `4.5 s` "decode bounds" exist because the DSP runs batch post-burst FFT timing/frequency acquisition over multi-second audio buffers rather than streaming symbol-by-symbol sync.
3. **Your ARQ architecture fights its own Reed-Solomon erasure code.** **[FACT]** You have an MDS piece-erasure carousel (`24-byte` pieces, up to `96` per block = `2,304 bytes`), yet on Rungs 5 and 6 you wrap **49 pieces (`1,184 bytes`) inside a single CRC-gated LDPC codeword**. If a `30 ms` lightning static crash or short Rayleigh fade causes the monolithic LDPC block to miss by 5 bits, you throw away all 49 pieces AND discard the soft LLRs. You starved an erasure fountain by putting a giant fate-sharing box underneath it.
4. **Your 2300 Hz mode ladder has a narrowband waveform sitting in the middle of it.** **[FACT]** Rung 3 (`DATAC3`, `126 B` in `3.82 s` = `264 bps` at `-1 dB`) is a narrowband (~500 Hz) Codec2 mode **[FACT, high confidence: FreeDV/Codec2 specs]** leaving ~75% of a `2300 Hz` SSB passband empty right up to `+2.9 dB` SNR, followed by a `3.2x` rate cliff to `DATAC1` (`848 bps` at `+3 dB`). That is the exact cause of your `-3` to `+3 dB` throughput hole.
5. **Making the caller the sole timing master is backwards.** **[FACT]** Once connected, anchoring callee transmissions strictly to decoded caller bursts means that on an asymmetric link (weak caller, strong gateway), a lost caller control frame paralyses the gateway until the caller times out—and prevents the gateway from ever acting as a multi-user scheduler (P7).
6. **Your asymmetric bottleneck is self-inflicted.** **[FACT]** At `-8 dB` client / `+15 dB` gateway, `5 kB` takes `< 14 s` of forward QAM16C2 airtime, yet the session takes `372.4 s` because the `-8 dB` client sends `14-byte` control frames and `5-byte` B2F commands (`FS Y\r`, `FF\r`) inside **`98-byte, 13.5-second` MFSK floor frames** with `4.5 s` decode bounds (`~20 s` per ACK!).

---

## 1. Proposals for Problems P1 to P12

### P1 (Scan Capture) & P2 (Link Setup & Empty-Channel Timeout)

* **Mechanism: Universal 500 Hz Indexed Strobe Call Train + Synchronous Soft-Combining (`CALL-STROBE`)**
  * **Origin:** **STANAG 4538 (3G ALE FLSU)** asynchronous burst call trains and **MIL-STD-188-141B** scanning call geometry **[FACT, high confidence]**, combined with **3GPP 5G NR CA-Polar** short-block coding **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    * Replace the heterogeneous `3.5 s / 13.5 s / 27 s` CALL sequence with a single universal **`0.75 s` `CALL-BURST`** occupying `450 Hz` (`1275–1725 Hz`, centered at `1500 Hz` so it passes both `500 Hz` and `2300/2750 Hz` filters unchanged).
    * **Waveform:** `18` OFDM subcarriers at $\Delta f = 25\text{ Hz}$ ($T_{\text{sym}} = 40\text{ ms} + 5\text{ ms}$ CP $= 45\text{ ms}$), `16` symbols (`0.72 s` + `30 ms` ramp): `4` Welch-Costas/pilot symbols + `12` QPSK data symbols = `432` coded bits.
    * **Payload (`88 info bits` + `12-bit CRC` = `100 bits`, rate $R \approx 0.23$ CA-Polar or tail-biting CC):** `Target_Hash` (16b), `Caller_ID` (38b base-38 callsign + 4b SSID), `Session_ID` (6b), `BW_Req` (2b), `Prio_EDT` (3b), `Strobe_Index` (4b countdown `15..0`), `Cap_Summary` (7b), `CRC-12` (12b).
    * **Timing Cycle:** Caller transmits `0.75 s` `CALL-BURST`, then listens `1.15 s` for an immediate `0.75 s` `ACCEPT-BURST`. Strobe period $P = 1.900\text{ s}$ (sample-clock locked).
    * **Geometric Capture Proof:** **[FACT]** For a scanner with dwell $W$ to capture at least one complete burst of length $d$ repeated with period $P$, the necessary and sufficient condition is $W \ge P + d$. Here $P + d = 1.90 + 0.75 = \mathbf{2.65\text{ s}}$. Even with RMS Trimode set to the standard **`3.0 s` dwell** (matching VARA/ARDOP/PACTOR), **100% geometric capture is guaranteed on the very first scan pass**.
    * **Turnaround Closure inside `1.15 s` Gap:** **[ESTIMATE]** Caller RX switch (`60 ms`) + Gateway decode (`15 ms`) + Gateway PTT-on (`120 ms`) + `0.75 s` `ACCEPT-BURST` + Caller decode (`15 ms`) = `0.96 s < 1.15 s` (`190 ms` margin). As soon as the gateway's Welch-Costas correlator hits threshold (`~250 ms` into the burst, working down to `-14 dB`), it emits `PENDING` to RMS Trimode to freeze the scanner.
    * **Low-SNR Soft Combining (No 27 s Bricks):** **[FACT]** At $\text{SNR}_{3\text{kHz}} = -8\text{ dB}$ ($C/N_0 = 26.8\text{ dB-Hz}$), `88 bits` in `0.75 s` ($117\text{ bps}$) yields $E_b/N_0 = +6.1\text{ dB}$, decoding in **1 burst**. Below `-8 dB`, a non-scanning (or `PENDING`-halted) gateway accumulates soft symbols across exact `1.900 s` lag multiples: 2 bursts (`3.8 s`) reach **`-11 dB`**; 4 bursts (`7.6 s`) reach **`-14 dB`**.
    * **Fast No-Answer Timeout:** Caller transmits at most `12` strobes (`22.8 s`, covering a 5-channel $\times\ 3.5\text{ s} = 17.5\text{ s}$ scan cycle plus margin) and aborts cleanly in **`23 s`** instead of `300 s`.
  * **Why It Fits HF/SSB:** `450 Hz` width resists multipath selective fading (`500 Hz` coherence BW covers `2 ms` delay spread); low-PAPR 18-tone CFR-clipped burst (`~4.5 dB` PAPR); fits `120 ms` relay rigs.
  * **Expected Gain:** **[ESTIMATE]** Scan dwell reduced from `15 s` to **`3.0 s`** (`5x` faster scan); non-scanning connect cut from `8.5 s` to **`1.7 s`** (`5x`); 4-channel scanning median connect **`~7 s` (`99% < 18 s`)**; dead-gateway timeout cut from `180–300 s` to **`23 s`**.
  * **Cost & Risks:** False `PENDING` pauses scanner for `2 s` if threshold set too low; mitigate with two-stage Welch-Costas CFAR detector (`P_fa < 10^-3` per `3 s` dwell).
  * **Wire Impact:** Transmitted change (behind feature flag; falls back to `1` legacy DATAC16 CALL if `12` strobes go unanswered when calling unknown gateways). Note: soft-combining repeated legacy DATAC16 CALLs is **RX-only** immediately.
  * **Simulation Test:** Run real-binary audio harness with 2, 4, and 6 scanned channels (`3.0 s` dwell, `0.5 s` deaf), random scan phase $U(0, T_{\text{scan}})$, across ITU-R F.1487 Moderate at `+10, 0, -6, -11 dB` (`200` seeds/point).

---

### P3 (Dialogue Cost: 42 s Empty Winlink Check)

* **Mechanism 1: Streaming DSP Demodulator + Adaptive Turnaround Guards**
  * **Origin:** **PACTOR-3/4** (`200 ms` turnaround cycle) and **GSM/LTE Timing Advance** **[FACT, high confidence]**.
  * **Concrete Mechanics:** Eliminate batch post-burst FFT buffers. Track symbol timing and carrier phase incrementally per OFDM symbol so LDPC decoding begins within `5 ms` of the last symbol and finishes in `< 20 ms`. Shrink fixed guards from `700 + 900 + 1000 = 2,600 ms` to **`250 ms` TX-RX guard + `30 ms` decode budget = `280 ms` per transition**. Measure exact peer round-trip audio+PTT lag during `CALL-BURST`/`ACCEPT-BURST` (`Strobe_TX_End` to `Accept_RX_Start`); if a peer has a slow `300 ms` VOX/OS buffer, automatically pad only that session's guard.
  * **Wire Impact:** **RX-only** for streaming decode (`saves ~0.95 s` OFDM / `4.4 s` MFSK per turn immediately against unmodified peers!); **TX-negotiated** for tighter transmit guards (`CAP_FAST_TURN`).
* **Mechanism 2: Bidirectional Piggybacking + Token Handover + `SPRINT` Micro-Frames**
  * **Origin:** **IEEE 802.4 Token Bus**, **STANAG 5066**, and **VARA/PACTOR short-packet pacing** **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    * Add a `4-byte` MAC header on every data burst carrying `Ack_Block_Pieces` (8b), `Reverse_Grant_Rung` (4b), `Reverse_Max_Frames` (4b), `Token_Handover / EOR` (2b), `Session_Seq` (6b), `Header_CRC8` (8b).
    * When a station drains its current B2F send buffer (e.g., gateway sends `60 B` banner, or client sends `FF\r`), it sets `Token_Handover = 1` on that data burst. The peer immediately transmits its reverse data + piggybacked ACK in the next `280 ms` slot—**zero standalone poll frames to flip direction**.
    * Add **`SPRINT` frames** (`1/4` symbol count: **`0.85–1.10 s` airtime**, carrying `48` to `280 bytes` across rungs) used automatically whenever TX queue `< 250 bytes`, plus piggybacked **`FIN` / `FIN-ACK` (`0.75 s` each)** so `FQ\r` + disconnect completes in `1.8 s` instead of `12 s`.
  * **Expected Gain:** **[ESTIMATE]** Empty Winlink check at `20 dB` drops from `41.6 s` to **`6.5–8.0 s`** (`1.7 s` connect + `1.3 s` banner `SPRINT` + `1.3 s` `FF\r` `SPRINT` + `1.8 s` `FQ+FIN/ACK` + ~`0.8 s` Trimode TCP latency) — a **`5.5x` speedup**. `1 kB` send (`5` reversals) drops by `~28 s` across all SNRs.
  * **Cost & Risks:** B2F writes lines over TCP in small chunks (`;FW:`, proposal lines, `FF\r` separated by `10–50 ms`); add a **`40 ms` Nagle coalescing timer** on TCP port `8301` so multi-line B2F bursts pack into one `SPRINT` frame.
  * **Wire Impact:** Negotiated via `CAP_PIGGY_SPRINT` in `CALL`/`ACCEPT`.
  * **Simulation Test:** Run full B2F transcript (`check`, `1 kB`, `5 kB`) over virtual-audio real binaries with simulated `30 ms` and `200 ms` PTT relays; verify zero buffer underruns or token deadlocks.

---

### P4 (Steady-State Throughput, the -3 to +3 dB Hole, and PAPR)

* **Mechanism 1: Full-Bandwidth 2150 Hz Ladder Replacement + Iterative CFR**
  * **Origin:** **DVB-T2 / 3GPP Tone-Reservation Crest Factor Reduction (CFR)** and **STANAG 4538 / MIL-STD-188-110C** wideband coding **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    * Replace narrowband Rung 2 (`PSK3`) and Rung 3 (`DATAC3`, `264 bps`) in the `2300 Hz` ladder with **full-passband (`2150 Hz`, `48` subcarriers, $\Delta f = 44.8\text{ Hz}$, $T_u = 22.3\text{ ms}$, $T_{\text{cp}} = 4.5\text{ ms}$) LDPC-coded OFDM rungs**:
      * **Rung 2 (`-3.5 dB`):** BPSK $R = 1/2$ $\rightarrow$ **`430 bps`** (`215 B` in `4.0 s`, vs `247 bps` today).
      * **Rung 3 (`-0.5 dB`):** QPSK $R = 1/2$ $\rightarrow$ **`860 bps`** (`430 B` in `4.0 s`, vs `264 bps` today — **`3.25x` raw rate jump in the hole**).
      * **Rung 4 (`+2.5 dB`):** QPSK $R = 3/4$ $\rightarrow$ **`1,290 bps`** (`645 B` in `4.0 s`).
      * **Rung 5 (`+6.0 dB`):** 16-QAM $R = 1/2$ $\rightarrow$ **`1,720 bps`**.
      * **Rung 6 (`+10.0 dB`):** 16-QAM $R = 3/4$ $\rightarrow$ **`2,580 bps`**.
    * Apply **3-iteration clipping-and-filtering CFR** to cap TX PAPR at **`4.8 dB`** (down from `~10 dB` unclipped OFDM), preventing SSB ALC compression and yielding **`+3 to +4 dB` higher average radiated power** on `100 W` PEP rigs (**TX-transparent / no negotiation needed** if EVM stays `< -24 dB`!).
* **Mechanism 2: Single-Carrier Frequency-Domain Equalization (`SC-FDE`) Top Rungs (`+12` to `+20 dB`)**
  * **Origin:** **MIL-STD-188-110C Appendix D** wideband/3-kHz HF waveforms and **3GPP LTE Uplink SC-FDMA** **[FACT, high confidence]**.
  * **Concrete Mechanics:** Add Rung 7 (`+13.5 dB`, 16-QAM $R = 5/6$, **`3,150 bps`**) and Rung 8 (`+17.5 dB`, 32-QAM $R = 4/5$, **`3,800 bps`**) using **DFT-spread OFDM / SC-FDE** (`2000 Bd` single-carrier blocks with known UW pilot blocks every `32 ms`—reusing your exact FFT/IFFT engine!). SC-FDE has a **`3.2 dB` lower PAPR** than multi-carrier QAM and matches PACTOR-4 / VARA HF high-SNR physics on real PEP-limited SSB PAs.
  * **Expected Gain:** **[ESTIMATE]** Combined with Mechanism P3.1 (raising MAC round efficiency from `71%` to **`93%`**):
    * `0 to +3 dB`: `1,500` $\rightarrow$ **`4,800–6,800 B/min`** (**`3.2x–4.5x`**, eliminating the hole).
    * `10 dB`: `8,600` $\rightarrow$ **`15,500 B/min`** (`1.8x`).
    * `15–20 dB`: `15,300` $\rightarrow$ **`23,000–26,500 B/min`** (`1.6x`, matching VARA HF).
    * `-10 dB` (via P3.1 streaming MFSK decode removing `4.5 s` dead time): `280` $\rightarrow$ **`410 B/min`** (`+46%` RX-only!).
  * **Cost & Risks:** Soundcard/rig phase distortion at passband edges (`< 400 Hz`, `> 2500 Hz`) degrades SC-FDE MMSE equalizer unless channel estimation spans full block; restrict SC-FDE to `425–2425 Hz`.
  * **Wire Impact:** CFR is **unnegotiated TX improvement**; new rungs negotiated via `CAP_LADDER_V2`.
  * **Simulation Test:** Sweep `-12` to `+25 dB` on ITU-R F.1487 Good & Moderate *through a `100 W` PEP soft-limiter PA model*.

---

### P5 (Asymmetric Links: Strong Forward, Weak Return)

* **Mechanism: Orthogonal `PUCCH-HF` Micro-Feedback Burst + `24 B` Floor Command + Larger RS Super-Blocks**
  * **Origin:** **3GPP LTE/NR PUCCH Format 0/1** low-rate control feedback **[FACT, high confidence]** and **STANAG 4538** robust ARQ ACK bursts **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    1. **`PUCCH-HF` Feedback Burst (`1.25 s`, `28 bits`):** Generalize your existing session-seeded Welch-Costas floor burst into a **`28-bit` CA-Polar / Hadamard-coded `450 Hz` feedback burst** (`1.25 s` airtime, `< 10 ms` FHT/Polar decode, working down to **`-13 dB` SNR**): `Block_ID` (2b), `Pieces_Needed` (8b: `0..255`), `Req_Rung` (4b), `Token/Flow` (2b), `Piggy_Byte_Flag + 1 ASCII code` (4b — encodes common B2F tokens like `FF\r`, `FS Y\r`, `FQ\r` as 4-bit macros!), `CRC-8` (8b).
    2. **`24-Byte` Floor Micro-Data Burst (`3.4 s`):** Quarter-length MFSK floor frame for arbitrary short client lines (`;FW:...`, `;PR:...`) at `-10 dB` instead of `98-byte, 13.5 s` frames.
    3. **Scale RS Piece Size with Rung (`24 B` at Rungs 0–3; `96 B` at Rungs 4–8, up to `192` pieces = `18.4 kB`/block):** Ensures a `5 kB` email fits in **1 RS block** (`5` frames of QAM16C2 = `16.5 s`) needing **1** feedback turn instead of 3 block completions.
  * **Expected Gain:** **[ESTIMATE]** Receive `5 kB` on `-8 dB` client / `+15 dB` gateway drops from **`372.4 s` to `~36–45 s`** (**`8.5x` faster**); empty check drops from `178.8 s` to **`~18 s`** (`10x` faster).
  * **Cost & Risks:** Macro-encoding B2F `FS Y\r` / `FF\r` inspects data stream bytes—keep macro flag strictly optional/lossless (if exact byte string matches, set code; else use `3.4 s` micro-frame).
  * **Wire Impact:** Negotiated (`CAP_PUCCH_HF`).
  * **Simulation Test:** Asymmetric matrix: Client `-12, -8, -4 dB` $\times$ Gateway `+5, +15 dB`, measuring `check`, `send 1 kB`, `recv 5 kB`, `recv 32 kB`.

---

### P6 (Rayleigh & Multipath Fading)

* **Mechanism 1: Outer-Loop Link Adaptation (`OLLA`) + Variance Margin (RX-Only!)**
  * **Origin:** **3GPP LTE/NR OLLA** **[FACT, high confidence]**.
  * **Concrete Mechanics:** Since Mercury's *receiver* selects the peer's transmit rung, estimate intra-burst pilot SNR variance $\hat{\sigma}_{\text{SNR}}^2$ and Doppler $\hat{f}_d$. Replace static `AWGN_90% + 1.5 dB` thresholds with dynamic threshold $T_m = T_{m,\text{AWGN}} + 1.5 + \min(5.0,\ 1.2\,\hat{\sigma}_{\text{SNR}}) + \Delta_{\text{OLLA}}$, stepping $\Delta_{\text{OLLA}}$ down by `0.25 dB` on clean frames and up by `1.5 dB` on CRC failures to maximize expected goodput $R_m(1 - p_e)$.
  * **Wire Impact:** **100% RX-only**—works immediately against unmodified peers!
* **Mechanism 2: Frequency-Interleaved Subframe Segmentation (`CBG`) + LLR Chase Memory**
  * **Origin:** **3GPP 5G NR Code Block Group (CBG) HARQ**, **PACTOR Memory ARQ**, and **STANAG 5066** erasure framing **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    * Slice every Rung 4–8 frame into **`0.75 s` time-localized, full-bandwidth frequency-interleaved LDPC subframes** (`6` RS pieces = `144 B` or `576 B` each, with independent `CRC-16`), and allow the transmitter to include **`10–20%` proactive RS parity subframes** in Round 1 when $\hat{\sigma}_{\text{SNR}} > 2\text{ dB}$. In a `1 Hz` Rayleigh channel (`~0.4 s` deep fade every second), fades erase only isolated `0.75 s` subframes while **`70–80%` of subframes in the same burst decode cleanly** and feed your RS decoder!
    * For deterministic retransmissions (Rung 0–2, `SPRINT`, `CONTROL`, or when piece index wraps), retain soft LLR buffers indexed by `(block_id, piece_id)` and perform **Chase Maximal-Ratio LLR Combining** ($\Lambda_{\text{sum}} = \Lambda^{(1)} + \Lambda^{(2)}$, **`+3.0 dB` gain** on retry).
  * **Expected Gain:** **[ESTIMATE]** OLLA alone cuts Rayleigh `0 dB / 1 Hz` `5 kB` time by `~20–25%` (`RX-only`). Adding Subframe-RS + Chase HARQ cuts `10 dB / 0.1 Hz` `5 kB` from `196.4 s` to **`~95 s`** and `0 dB / 1 Hz` from `522.8 s` to **`~175 s`** (`3x` faster).
  * **Cost & Risks:** LLR buffer RAM: `96 pieces * 24 B * 8 bits * 2 code_rate_inv * 1 byte_int8 = 36.8 kB` per session—trivial even on a Raspberry Pi Zero.
  * **Wire Impact:** OLLA + Chase on repeated control/call frames = **RX-only**; Subframe CBG = negotiated (`CAP_CBG_RS`).
  * **Simulation Test:** ITU-R F.1487 Good, Moderate, and Poor (`2 ms` multipath, `1 Hz` Doppler) with full audio DSP active.

---

### P7 (Emergency Congestion — Summary; Full Design in Section 2)

* **Mechanism:** **Gateway-Mastered `LIGHTHOUSE` DAMA-HF**: Public unscrambled `48-bit` slot/NAV header on every gateway burst + `8-subband` FDMA-Slotted RACH with 2-layer SIC + Priority Pre-emption with RS Checkpoint/Hibernate + Early Data Transmission (`EDT`) short-grams.
  * **Origin:** **HFDL (ARINC 635)**, **DVB-RCS2 CRDSA**, **IEEE 802.11 NAV**, **3GPP ACB / eMLPP / NB-IoT EDT** **[FACT, high confidence]**.
  * **Expected Gain:** **[ESTIMATE]** Increases congested gateway throughput from `0–4` captured sessions/hour (with weak stations starved) to **`~130` full B2F `1 kB` sessions/hour** or **`~500` emergency short-grams/hour** with weak-station fairness.
  * **Wire Impact:** Public `LIGHTHOUSE` trailer/header + DAMA modes negotiated (`CAP_DAMA`), while legacy stations benefit via VARA `BUSY ON` and non-interfering `LIGHTHOUSE` sync.

---

### P8 (Operational Reliability & Windows Stability)

* **Mechanism: Process-Isolated TCP Watchdog + Zero-Malloc DSP + Windows Audio-Loopback Sanitizer CI**
  * **Origin:** **Avionics DO-178C** static memory partitioning and **Telecom Supervisor/Worker fault isolation** **[FACT, high confidence]**.
  * **Concrete Mechanics:**
    1. **Root-Cause Fixes:** **[GUESS]** Field restarts on Windows stem from three classic HF bugs: (a) RF-on-USB during keydown invalidating the Windows