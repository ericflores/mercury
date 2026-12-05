# Emergency capacity simulator: findings and limits

`utils/emergency_sim/` estimates how many messages the amateur operators of a
country hit by a disaster could pass in 24 hours through Winlink HF gateways in
other countries, if those links ran Mercury. This page records what it was
run on, what came out, how the result moves with its inputs, and which parts
rest on assumptions. How to run it and the model itself: the tool's
[README](../utils/emergency_sim/README.md). Raw output:
`utils/emergency_sim/results/`.

**None of the numbers below is a prediction.** The model is a queueing
model over (a) a country-pair WSPR propagation matrix, (b) a snapshot of
Winlink gateways that mostly do not run Mercury, (c) Mercury session costs
from the protocol simulator, and (d) a list of assumed inputs. The spread
between trials only reflects the model's own random draws; it says nothing
about how wrong the assumptions may be, and the spread between assumptions
(sections 3 and 4) is much larger.

## 1. What was run

Instrument: `python -m emergency_sim sweep`, seeds 1 to N, one run = one
24 h simulation. The start hour is drawn per run from the seed (uniform over
0-23 UTC). `tools/run_results.sh` regenerates every file; the output is
deterministic (the same with `--jobs 1` and `--jobs 4`, checked on a 12-run
sweep). `pytest`: 28 tests, about 1 s.

Defaults throughout (README table): 25 % of the estimated active operators
try, 2 messages each of 1500 bytes, gateways GREEN or YELLOW of all HF mode
families (assumed to run Mercury), background load 0.3, power offset +17 dB,
top-3 choice, 30 s attempts, 120 s mean backoff, 20 attempts.

### Which countries

`python -m emergency_sim coverage` ranks the 73 countries of the demand table
by **usable station-hours**: station-hours of the day in which a foreign
gateway has an open band whose link (matrix cell, direct or reverse, at least
50 spots) connects with probability at least 0.5. The disaster country's own
stations are removed, which is why the USA, with 184 of the 314 stations,
ranks 62nd of 73 (130 foreign stations).

| role | country | operators trying | stations with any path data / considered | open channel-hours with no matrix cell | usable station-hours |
|---|---|---|---|---|---|
| highest | Reino Unido (GBR) | 4,300 | 304 / 311 | 10.8 % | 7,027 |
| lowest with any data | Emiratos Arabes Unidos (ARE) | 75 | 50 / 313 | 99.1 % | 165 |
| middle rank, largest demand outside the USA (my choice) | Japon (JPN) | 16,250 | 293 / 312 | 31.4 % | 6,032 |
| no data at all | Chipre (CYP), Luxemburgo (LUX), Singapur (SGP) | 22, 20, 10 | 0 / 313 | 100 % | 0 |

CYP, LUX and SGP have no row in the WSPR matrix as transmitter or receiver
(0 links), so every run delivers 0: **that is a data gap, not a result about
those countries.** CYP was run once as a demonstration. The JPN choice is
mine, not a coverage extreme: it is the country in the table with the most
operators trying after the USA, and the sensitivity runs use it.

## 2. Results at the default inputs

| sweep | trials | offered per run | delivered per run: median (10th-90th percentile) | share of offered, median |
|---|---|---|---|---|
| GBR, random start hour | 200 | 8,600 | 1,786 (1,749-1,817) | 20.8 % |
| ARE, random start hour | 200 | 150 | 112 (105-118) | 74.7 % |
| JPN, random start hour | 200 | 32,500 | 6,456 (6,345-6,558) | 19.9 % |
| CYP, random start hour | 200 | 44 | 0 (0-0) | 0 % |
| random country and hour (seeds 1-200) | 200 | 376 (20-4,590) | 374 (12-2,125); min 0, max 2,916 | 98.1 % (30.7-100) |

* **Who carried it.** GBR: Switzerland 729, Norway 381, Sweden 170, Puerto
  Rico 127 messages per run on average; bands 20 m 818, 40 m 429, 60 m 381.
  JPN: the USA 5,071, Canada 457, Australia 209, Taiwan 195; 40 m carried
  5,132 of about 6,400. ARE: Germany 61, Switzerland 25, Australia 16.
* **Why the rest was not delivered.** At the default inputs, in GBR and JPN
  **100 % of failed attempts were "busy"** and 0.0 % propagation; gateway
  utilisation averaged 1.7 % (GBR) and 3.9 % (JPN) of open time. Clients
  retry the same few top-ranked stations while hundreds idle (in the seed-1
  JPN run 198 of 312 stations were used at all, the busiest one for 63 % of
  the day). This is a
  consequence of the choice rule of the task (random among the best 3, and
  stations on one gateway country and band tie, so three ranks are three
  stations of one link): section 3.
* **ARE is limited by data, not by the choice rule.** 80.8 % of its failed
  attempts are "no path data" (the clients have nothing open with a matrix
  cell in that hour), 18.5 % busy, 0.6 % propagation; about a quarter of the
  messages were dropped (median 36 of 150).
* **The random sweep** is dominated by small countries: the median country has
  a few hundred messages and delivers 98 % of them; 9 of 200 draws delivered
  0 (SGP 5, LUX 4: no matrix data), and the 90th percentile of the offered
  count is 4,590. The median and percentiles are over (country, hour) draws,
  67 distinct countries came up. They are not weighted by population, so
  they say nothing about "a typical disaster".
* At +17 dB almost every matrix cell with data clears the connect threshold
  (usable station-hours with p >= 0.5 equal the station-hours with any data
  for GBR and JPN): the propagation term hardly bites at the default. That
  follows from the +17 dB assumption and from WSPR spots existing only when
  decoded (survivorship); it is not evidence that HF paths are reliable.

## 3. Sensitivity (JPN)

Medians (10th-90th percentile) of messages delivered of 32,500 offered. Same
seeds in every cell (paired start hours). Trial counts per cell: 100 for
top_k = 3, 60 for top_k = 1000.

**Choice rule as specified, top_k = 3** (100 runs a cell):

| power offset \ background load | 0 | 0.3 | 0.6 |
|---|---|---|---|
| +7 dB | 5,771 (5,641-5,859) | 5,686 (5,514-5,764) | 5,456 (5,164-5,535) |
| +17 dB | 6,528 (6,414-6,609) | 6,445 (6,341-6,543) | 6,271 (6,086-6,357) |
| +27 dB | 7,821 (7,717-7,928) | 7,738 (7,637-7,825) | 7,520 (7,357-7,605) |

**Every ranked station is a candidate, top_k = 1000** (60 runs a cell):

| power offset \ background load | 0 | 0.3 | 0.6 |
|---|---|---|---|
| +7 dB | 23,012 (22,912-23,109) | 21,121 (21,026-21,229) | 17,778 (17,694-17,903) |
| +17 dB | 31,722 (31,621-31,805) | 31,112 (31,044-31,183) | 29,046 (28,972-29,130) |
| +27 dB | 32,386 (32,352-32,403) | 32,347 (32,321-32,370) | 32,117 (32,079-32,147) |

**The choice rule moves the answer more than any physical input.** Same
country, defaults otherwise (100 runs): top_k = 3: 6,445; 10: 8,502; 30:
11,708; 1000: 31,102 delivered. Counting the best 3 distinct links instead of
3 stations (`top_k_unit = links`): 6,256. Long-transfer rates instead of the
session's (`rate_model = bulk`): 7,365. The explanation is queueing at the
top tier, not radio: at top_k = 3 gateway utilisation is 3.9 %, at top_k =
1000 it is 52.5 %. What a real operator does when the best gateway is busy
(try the next, wait, give up) is not in any data of this project; it decides
whether the answer is "a fifth" or "nearly all" for a country like Japan.

Other readings of the tables:

* With top_k = 3, +10 dB of power moves JPN by 13 % (+7 to +17) and 20 %
  (+17 to +27); background load 0 to 0.6 by 4 %. The count is set by the
  queue at the top tier.
* With top_k = 1000, power matters at +7 dB (propagation is 13-24 % of the
  failed attempts and sessions are slower) and stops mattering by +27 dB,
  where the count approaches the offered 32,500; background load 0.6 (against 0)
  costs 23 % at +7 dB, 8 % at +17 dB and 1 % at +27 dB.
* None of this tested the demand side: `hf_capable_fraction`, the messages per
  operator and the message size scale the load linearly and were not varied.

## 4. Mercury's rate against SNR: what the repository has

`utils/emergency_sim/data/mercury_rate_table.json`, built by
`tools/build_rate_table.py` from the repository's own results; every row
cites file and line, and the script checks the rows against the tables printed
in the audit. All values are **protocol-simulator output** (the ARQ code in
virtual time, a frame delivered or lost against a decode point per mode; the
DSP does not run and fading is not modelled in the rows used), see
`docs/connection-audit-results/README.md`, "Limits".

SNR axis: SNR in 3 kHz (`docs/CHANNEL-MODEL.md:59-60`). The WSPR matrix is
referenced to 2500 Hz, so the model subtracts 0.79 dB (arithmetic).

| item | value | source |
|---|---|---|
| connect threshold | -11.1 dB SNR3k | `docs/MODES.md:116-117` (1 kHz MFSK, 90 % on AWGN, 100 trials a point) |
| other readings of "works" | control frame about -12 dB white noise; MFSK500 90 % at -14.1 dB AWGN, -10.4 moderate fading | `docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:467-468`; `docs/MODES.md` MFSK500 row |
| connect time on a good link | 8.5 s (CALL 3.74 s, ACCEPT 3.74 s); 67.5 s at the simulator's -8 dB | audit lines 276-278, 302-308 |
| empty session (check), total s, at 20 / 15 / 10 / 5 / 0 / -5 / -8 dB | 41.6 / 46.8 / 45.1 / 43.1 / 64.5 / 71.0 / 185.3 | audit lines 302-308 (10 seeds); `connection-audit-results/sessions/winlink.txt` |
| session sending 1 kB, total s, same SNRs | 55.6 / 71.9 / 76.0 / 101.2 / 180.5 / 217.2 / 522.5 | same rows |
| marginal rate (1024 B / (send - check)), B/s, same SNRs | 73 / 41 / 33 / 17.6 / 8.8 / 7.0 / 3.0 | derived here from the two rows above |
| long one-way transfer (8 kB, 2300 Hz ladder), bytes/min at 20, 15, 12, 10, 7, 5, 3, 0, -3, -5, -7, -10, -12 dB | 15,461; 12,843; 6,525; 5,836; 3,918; 3,693; 1,390; 1,317; 1,250; 572; 572; 279 (6 of 10 seeds finished); 288 (9 of 10) | audit lines 381-391; raw `throughput-8k.txt`; the -7 and -12 rows are computed from the raw file |

Session time in the model = the empty session at the drawn SNR + queued bytes
/ marginal rate (step-down lookup). This is a construction of mine from two
measured rows, not a measured quantity.

**Gaps (rows left out, not filled from general knowledge):**

* nothing below -12 dB SNR3k; between the simulator's -8 dB session row and
  the -11.1 dB connect threshold the -8 row is reused (the simulator's
  cliff:-10 equals its cliff:-8);
* no fading rows are used (the audit has flat-Rayleigh rows, but the matrix
  has no fade rate); real sessions on fading HF are slower;
* no measurement of a session carrying several 1500-byte messages: only
  empty, 1 kB sent and 5 kB received;
* no on-air session measurement against SNR was found; every row is the
  simulator;
* no SNR-dependent data for the 2750 Hz and 500 Hz ladders' sessions (only
  8 kB throughput columns); the 2300 Hz ladder is used throughout;
* nothing for VARA, ARDOP or PACTOR sessions: the model has Mercury on every
  listed channel.

## 5. Judgement calls the data forced

1. **`reliability` not used.** The SOURCE file defines it only as a weighted
   mean "reliability (0-1)" of a field of the source data. It is strongly
   correlated with SNR in the matrix (r = 0.85; mean 0.04 below -28 dB, 0.33
   from -24 to -20 dB, 0.60 from -20 to -16 dB, 0.85 from -12 to 0 dB), so it
   reads as a function of signal level. It is not documented as the fraction
   of time the path is open, so multiplying would count the SNR twice.
   `use_reliability = true` exists for a test.
2. **Missing and thin cells.** A cell below 50 spots is treated as missing,
   so a thin direct cell falls back to a reverse cell; the reverse cell is
   used for 639 open channel-hours of 20,618 for JPN, 328 of 20,594 for GBR.
   A path with neither cell has no link in the model.
3. **Data gap versus physics.** Share of the supply that the missing matrix
   data removes (channel-hours open with no cell in either direction): GBR
   10.8 %, JPN 31.4 %, ARE 99.1 %, CYP/LUX/SGP 100 %. 3 of the 73 countries
   (CYP, LUX, SGP) have no matrix data at all.
4. **`hours_utc` semantics.** Both ends inclusive (because "00-23" is the
   all-day value), wraparound when the end precedes the start, so "09-08"
   is 24 hours. A station's hours on a band are the union of its channels;
   a station serves one session at a time across all its bands. One channel
   in 27 MHz (not an amateur band, no matrix column) never has a link.
5. **Reference bandwidth.** 2500 Hz in the matrix against 3 kHz in the rate
   table: -0.79 dB applied.
6. **The same SNR draw decides the connect and the session rate** (so the
   session SNR is the draw truncated at the threshold), and a session keeps
   its drawn SNR across hour boundaries, as specified. No fading inside a
   session.
7. **Background load** is an independent chance of 0.3 that the chosen
   station is busy at each attempt, not a simulated stream of sessions.
8. **Ties and top-k.** Stations of one gateway country and band share a link
   and therefore a score. "Best 3" is taken literally over (station, band)
   ranks with ties broken at random; see section 3 for what this costs.
9. **Demand.** Operators = round(active x 0.25). Each operator's messages
   are independent uniform arrivals (Poisson given the count); an operator
   with queued messages sends them all in one session; messages that arrive
   during a session wait for the next. After 20 failed attempts the
   operator's whole queue is dropped. A message arriving while the operator
   is idle starts a new campaign with a fresh attempt count.
10. **End of the day.** A session that ends after hour 24 is "unfinished",
    not delivered; so are messages still queued. Offered = delivered +
    dropped + unfinished (asserted in every run).
11. **PRI** is not in the demand table: `--licences N` is required, and gives
    N x 0.20 active operators. No PRI run is in the results because no licence
    count is available in the data.
12. **Hours and countries in the random sweep:** uniform over the 73 countries
    of the demand table (not weighted) and over 24 start hours.

## 6. What rests on measurements and what on assumptions

| rests on a measurement | rests on an assumption |
|---|---|
| WSPR median SNR, spread and spot count per country pair, band and hour (2008-2026, all solar conditions mixed) | the +17 dB power offset (the matrix has no transmit power) and the same antenna and noise at the gateway as at the WSPR receivers |
| the Winlink gateway list, hours and status (one snapshot, 2026-12-04) | that every listed channel runs Mercury (most do not; hypothetical) |
| licence counts and the 15-25 % active estimate (some counts "approx") | `hf_capable_fraction` 0.25, 2 messages, 1500 bytes, uniform arrivals |
| Mercury's session costs and thresholds, as simulator output with the citations in section 4 | background load, the top-3 rule, attempt time, backoff, 20 attempts: set by the task, no measurement; and section 3 shows the top-3 rule dominates |
| | steady channel (no fading) and no co-channel interference, no ionospheric disturbance, no loss of power or equipment, no operator fatigue |

Nothing was measured on air or with real operators. The model also leaves
out: the disaster's effect on propagation or noise, local gateways that
survive (the disaster country's own gateways are removed, as specified),
antenna limits of portable stations, store-and-forward relays between
stations, and Winlink's own message limits (size, routing, internet access
of the gateways).
