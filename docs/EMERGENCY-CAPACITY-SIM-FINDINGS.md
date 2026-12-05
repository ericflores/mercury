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
JPN sweep and by a test). `pytest`: 36 tests, a few seconds.

**Two gateway choice rules, shown side by side.** No data in this project
says how real operators choose a gateway; both are assumptions.

* **Default, `choice_rule = weighted_all`** (owner's decision): any station
  open this hour that has path data, drawn at random with weight proportional
  to its quality score (P(connect) x rate at the median SNR; a station with
  several open bands counts with its best band). Files in `results/`.
* **Pessimistic, `choice_rule = top_k`, `top_k = 3`** (the rule of the
  original task, the only rule of the first version of this tool): uniform
  among the best 3 (station, band) ranks, ties at random. Files in
  `results/top_k/`. The same seeds reproduce the first version's numbers
  exactly (JPN 6,456, GBR 1,786 median; a test pins seed 1 of both).

Other defaults throughout (README table): 25 % of the estimated active
operators try, 2 messages each of 1500 bytes, gateways GREEN or YELLOW of all
HF mode families (assumed to run Mercury), background load 0.3, power offset
+17 dB, 30 s attempts, 120 s mean backoff, 20 attempts.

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

## 2. Results at the default inputs, both rules

Messages delivered per run, median (10th-90th percentile) over the trials.
Same seeds and start hours for both rules.

| sweep | trials | offered per run | default rule (`weighted_all`): delivered | share | pessimistic (`top_k` = 3): delivered | share |
|---|---|---|---|---|---|---|
| GBR, random start hour | 200 | 8,600 | 8,548 (8,539-8,557) | 99.4 % | 1,786 (1,749-1,817) | 20.8 % |
| ARE, random start hour | 200 | 150 | 112 (105-119) | 74.7 % | 112 (105-118) | 74.7 % |
| JPN, random start hour | 200 | 32,500 | 31,833 (31,744-32,036) | 97.9 % | 6,456 (6,345-6,558) | 19.9 % |
| CYP, random start hour | 200 | 44 | 0 (0-0) | 0 % | 0 (0-0) | 0 % |
| random country and hour (seeds 1-200) | 200 | 376 (20-4,590) | 373 (12-4,548); 9 draws with 0 | 99.4 % (85.8-100) | 374 (12-2,125); 9 draws with 0 | 98.1 % (30.7-100) |

Shares are the median of delivered / offered per run (10th-90th in the
random row). The spread is the model's own random draws only.

* **The rule decides large demand, not small.** For GBR and JPN the answer
  moves from about a fifth (top-3) to nearly all (weighted over all stations
  with path data). For ARE and the small countries of the random sweep the
  two rules agree, because there the limit is data or a handful of stations
  (below).
* **Why the rest was not delivered, default rule.** Failed attempts, mean
  share by cause: GBR busy 90.6 %, propagation 9.4 %; JPN busy 97.9 %,
  propagation 2.1 %; no "no path data" and no "no station open" in either.
  So **busy still dominates under the new rule**, but the busy now comes
  from real load, not from one tier: gateway utilisation (our busy time over
  open time, background load not included) averages 13.0 % for GBR and 47.3 %
  for JPN, against 1.7 % and 3.9 % under top-3. JPN drops a median 325 of
  32,500 messages (out of 20 attempts) and has 342 unfinished at 24 h (GBR:
  0 and 52). Propagation matters only at low power (section 3).
* **Gateway concentration.** Weighting by score does not concentrate the
  clients on few stations. In JPN every one of the 293 stations with path
  data was used in each of 20 runs (top-3: a median of 198 of 293); in GBR
  304 of 304 (top-3: a median of 30). At
  one hour the 10 best-scoring stations hold only 6 % of the selection weight
  (JPN and GBR averaged over the 24 hours; effective number of stations,
  1/sum of squared shares, about 226 for JPN and 269 for GBR). What is
  concentrated is the country: the USA carried 70 % of JPN's delivered
  messages (22,434 of about 31,800 a run), Canada 2,025, Norway 1,431, New
  Zealand 1,071, Australia 1,015; bands 40 m 16,299, 30 m 6,286, 20 m 4,092,
  80 m 2,160. GBR: USA 4,949, Canada 593, Norway 493, Switzerland 336, Sweden
  332; 40 m 3,073, 20 m 2,947, 80 m 1,376. The USA has 184 of the 314 listed
  stations, so it holds most of the weight. The busiest single station in JPN
  is busy a median 65 % of the 24 hours (GBR 22 %; top-3: 63 % and 42 %),
  so a few stations still saturate even though the load is spread.
  (20-run medians from a separate check, seeds 1-20; not in the result
  files.)
* **ARE is limited by data, not by the rule.** 81.4 % of its failed attempts
  are "no path data" (default; 80.8 % top-3), 17.8 % busy, 0.8 %
  propagation; a quarter of the messages are dropped (median 36 of 150); the
  same 112 delivered under both rules. Gateway countries: Germany 56,
  Switzerland 22, Australia 15, USA 9, Russia 6 messages a run.
* **The random sweep** is dominated by small countries: the median country has
  a few hundred messages and delivers nearly all of them; 9 of 200 draws
  delivered 0 (SGP 5, LUX 4: no matrix data), and the 90th percentile of the
  offered count is 4,590. 67 distinct countries came up. The median and
  percentiles are over (country, hour) draws, not weighted by population, so
  they say nothing about "a typical disaster".
* **CYP** delivers 0 under both rules: no matrix row (data gap, see below).
* At +17 dB almost every matrix cell with data clears the connect threshold:
  the propagation term hardly bites at the default (2 to 9 % of failed
  attempts). That follows from the +17 dB assumption and from WSPR spots
  existing only when decoded (survivorship); it is not evidence that HF paths
  are reliable.

## 3. Sensitivity (JPN)

Medians (10th-90th percentile) of messages delivered of 32,500 offered, 100
runs a cell. Same seeds in every cell (paired start hours), so the two grids
differ only by the choice rule.

**Default rule, `weighted_all`** (in brackets: mean gateway utilisation):

| power offset \ background load | 0 | 0.3 | 0.6 |
|---|---|---|---|
| +7 dB | 25,107 (24,981-25,286) [52 %] | 23,622 (23,502-23,755) [48 %] | 20,862 (20,743-20,969) [42 %] |
| +17 dB | 32,111 (31,985-32,296) [48 %] | 31,832 (31,742-32,031) [47 %] | 30,579 (30,502-30,764) [45 %] |
| +27 dB | 32,400 (32,381-32,439) [23 %] | 32,366 (32,342-32,410) [23 %] | 32,226 (32,196-32,274) [23 %] |

**Pessimistic rule, `top_k` = 3:**

| power offset \ background load | 0 | 0.3 | 0.6 |
|---|---|---|---|
| +7 dB | 5,772 (5,642-5,860) | 5,686 (5,514-5,765) | 5,456 (5,164-5,535) |
| +17 dB | 6,528 (6,415-6,609) | 6,445 (6,342-6,543) | 6,272 (6,086-6,357) |
| +27 dB | 7,822 (7,717-7,928) | 7,738 (7,637-7,825) | 7,520 (7,358-7,605) |

Reading the default grid:

* **The choice rule moves the answer more than any physical input**: at the
  default cell, 31,832 against 6,445 for the same country, seeds and inputs.
  What a real operator does when the best gateway is busy (try the next, wait,
  give up) is not in any data of this project, and it decides whether the
  answer is "a fifth" or "nearly all" for a country like Japan.
* Under the default rule power and background load do matter, because the
  supply is no longer idle: +7 dB to +17 dB gains 35 % (23,622 to 31,832 at
  load 0.3) and +17 to +27 dB 1.7 %, where the count approaches the offered
  32,500 (at +27 dB nothing is dropped at load 0 and 0.3). At +7 dB propagation is 10-17 % of the
  failed attempts and sessions are slower (10,822 dropped at load 0.6); at
  +17 dB it is 1-3 %, at +27 dB under 0.1 %.
* Background load 0.6 against 0 costs 17 % at +7 dB, 5 % at +17 dB and 0.5 %
  at +27 dB. Under top-3 it costs 5 %, 4 % and 4 %.
* Under top-3, +10 dB moves the count by 13 % (+7 to +17) and 20 % (+17 to
  +27): the queue at the top tier sets the count and utilisation stays at 3-5 %.
* Long-transfer rates instead of the session's (`rate_model = bulk`,
  default rule, 100 runs): 32,292 (32,216-32,399), against 31,832: near the
  offered count either way.
* The first version also tabulated top_k = 10, 30 and 1000 (8,502, 11,708 and
  31,102 delivered at the default cell, 100 runs; 1000 = every ranked station
  a candidate, uniform) and `top_k_unit = links` (6,256). Those files are no
  longer regenerated (`top_k_unit` and `top_k` remain options); they showed
  the same thing as the default rule now does: what limits the count is how
  many stations the clients spread over.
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
8. **Choice rule.** Default `weighted_all`: every station open this hour
   with path data is a candidate, weight = P(connect) x rate at the median SNR
   of its best open band (a station is never counted twice); a station with
   score 0 has weight 0. This is the owner's decision, not a finding: nothing
   in the data says how operators choose, and it ignores that clients do not
   see each other's load or the true state of a gateway, and that real
   operators favour gateways they know. The pessimistic option `top_k`
   (stations of one gateway country and band share a link and therefore a
   score; "best 3" is taken literally over (station, band) ranks with ties
   broken at random) is shown beside it throughout; see sections 2 and 3.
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
| Mercury's session costs and thresholds, as simulator output with the citations in section 4 | background load, the gateway choice rule (weighted over all stations, or top-3), attempt time, backoff, 20 attempts: no measurement; and section 3 shows the choice rule dominates |
| | steady channel (no fading) and no co-channel interference, no ionospheric disturbance, no loss of power or equipment, no operator fatigue |

Nothing was measured on air or with real operators. The model also leaves
out: the disaster's effect on propagation or noise, local gateways that
survive (the disaster country's own gateways are removed, as specified),
antenna limits of portable stations, store-and-forward relays between
stations, and Winlink's own message limits (size, routing, internet access
of the gateways).
