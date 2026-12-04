# 35 — Several 500 Hz sessions at once in one passband (issue #35)

**Kind:** phases 0 to 2 receiver and station side, no wire change; phase 3
needs a turn rule (protocol). **Depends on:** 00-bench; 16 (its phase 0
measured the narrow rungs beside interferers); upstream's BW500 ladder
(1.9.25).
**Switch:** `[modem] centre_hz` (default 1500: nothing changes); the mixer
is a separate program.

## Goal

Let a gateway with one ordinary transceiver hear four or five callers at
the same time, each on its own 500 Hz slot of the 3 kHz the radio hands
over, as FT8 stations share a passband. In an emergency the channels
saturate; this multiplies what one frequency carries with no new hardware.
The idea came up with the fork's owner while looking for a way not to lose
calls on scanning gateways (proposal 36).

## Facts

- Since 1.9.25 a BW500 session has its own ladder: MFSK_N32, DATAC15,
  DATAC4, DATAC3, DATAN1, QAM16N1, QAM16N2
  (`docs/LADDER-1.9.26-FINDINGS.md` for the last three).
- **CPU.** One decoder: 0.053 s for a 4.16 s DATAN1 burst, 0.034 s for a
  2.24 s QAM16N2 one (`RX_BENCH_TIME=1 ./rx_bench DATAN1 20 3 3 1 awgn
  stock`; x86-64): 1.3 to 1.5 % of a core.
- **The centre is fixed.** OFDM modes take `tx_centre` and `rx_centre` from
  `ofdm_mode.c`; the MFSK geometries from the constant `MFSK_FC`
  (`modem/modem_mfsk.c`). `utils/rx_bench` already opens an OFDM mode
  elsewhere (`RX_BENCH_CENTRE`: the custom open with the two centres
  changed; carriers sit on the symbol-rate grid, so the centre lands on the
  nearest multiple).
- **One process, one session.** `static arq_session_t g_sess`
  (`datalink_arq/arq.c`), global timing and FSM callbacks
  (`arq_fsm.c`), one TNC callback table (`arq_tnc.c`), one host client
  slot (`data_interfaces/tcp_interfaces.c`).
- **A neighbour's level.** DATAN1 at +3 dB (its white-noise threshold is
  −2.2 dB) with a keyed signal 500 Hz wide centred 600 Hz away (2-FSK,
  200 baud, 200 Hz shift, unfiltered: harsher than a Mercury burst, which
  has a transmit filter), frames delivered of 40, stock / with the bench's
  band-pass in front of the decoder (`bp`):
  as strong as the burst 40 / 40; 10 dB stronger 0 / 24; 20 dB stronger
  0 / 0; 30 dB stronger 0 / 0.
  ```sh
  RX_BENCH_FSK_BAUD=200 RX_BENCH_FSK_SHIFT=200 \
    ./rx_bench DATAN1 40 3 3 1 awgn stock,bp 0 -99 0 0 2100 10
  ```
- **Half duplex.** While the radio transmits to one caller it hears none.
  Mercury's ARQ is receiver-driven (`docs/CAROUSEL-SPEC.md`): the station
  that receives decides when the sender sends.
- A sysop already runs two host instances on one radio and found that two
  programs cannot both key RTS on one COM port; DATA VOX works (upstream
  issue 554).

## Design

### Phase 0: bench

`rx_bench` gets a second Mercury burst as the interferer (another mode
instance at another centre, any level, its own data), in place of the FSK
stand-in. Measure, for DATAC3, DATAN1 and QAM16N2:

- two, three and five slots at 500, 550 and 600 Hz spacing, equal levels;
- one neighbour 5, 10, 15, 20 and 30 dB stronger, with the decoder as it
  is, with a channel filter per slot of 401 and 801 taps, and with the
  transmit filter each mode has;
- the same on CCIR Poor, where each slot fades on its own.

**Stop if** 15 dB of level difference cannot be had with a filter a
Raspberry Pi can run five times.

### Phase 1: a configurable slot

`[modem] centre_hz` (and `MERCURY_CENTRE_HZ`), applied to the BW500
ladder's modes when a session's bandwidth is 500: the OFDM centres through
the custom open the bench uses, the MFSK centre through a field in place of
the constant. Default 1500, where the modes are bit for bit what they are.
Nothing on the wire says which slot: both stations are told, as they are
told the dial frequency.

### Phase 2: several instances, one radio

A mixer process: reads the capture device once and feeds N Mercury
processes (the FIFO or socket audio the integration harness already uses);
sums their transmit audio, scales it to the peak, and owns the PTT (keyed
while any instance is keyed). Each instance is a stock Mercury on its slot
with its own TNC ports, so the host software sees N modems. Sessions
disturb each other whenever one transmits; measure how much before going
further.

### Phase 3: turns in step

The gateway's instances transmit together: polls and acknowledgements of
all sessions leave as one composite signal (the power shared: 6 dB less
each for four), and all callers answer in the window that follows. This
needs a common turn clock across the instances and a rule for sessions on
different rungs (bursts of different lengths). Design in `specs/` and the
simulator before any code.

## Tests

- Phase 1: with the default centre every mode is bit-identical; a round
  trip at 700, 1250, 1800 and 2350 Hz for every BW500 rung.
- Phase 2: two instances and the mixer in the integration harness, two
  transfers at once, compared with one after the other.
- Phase 3: the simulator's matrix with two to five sessions.

## Acceptance

- Phase 0 answers the level question with numbers.
- Phase 2: two simultaneous 2 KB transfers on white noise at +6 dB finish
  in less time than the two in sequence.

## Not in scope

More than one transmitter; slots narrower than 500 Hz; the gateway telling
callers to lower their power (wanted, a wire change, after phase 0 says
how much it is needed).
