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
JPN sweep and by a test). `pytest`: 67 tests, under ten seconds.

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
11. **PRI** is not in the demand table: `--licences N` gives N x 0.20 active
    operators (x 0.25 trying), or `--operators N` sets the number of
    operators directly. The only PRI runs are the hypothetical drill of
    section 7; no licence count for PRI is in the data.
12. **Hours and countries in the random sweep:** uniform over the 73 countries
    of the demand table (not weighted) and over 24 start hours.

## 6. What rests on measurements and what on assumptions

| rests on a measurement | rests on an assumption |
|---|---|
| WSPR median SNR, spread and spot count per country pair, band and hour (2008-2026, all solar conditions mixed) | the +17 dB power offset (the matrix has no transmit power) and the same antenna and noise at the gateway as at the WSPR receivers |
| the Winlink gateway list, hours and status (one snapshot, 2026-12-04) | that every listed channel runs Mercury (most do not; hypothetical) |
| licence counts and the 15-25 % active estimate (some counts "approx") | `hf_capable_fraction` 0.25, 2 messages, 1500 bytes, uniform arrivals |
| Mercury's session costs and thresholds, as simulator output with the citations in section 4 | background load, the gateway choice rule (weighted over all stations, or top-3), attempt time, backoff, 20 attempts: no measurement; and section 3 shows the choice rule dominates |
| | steady channel (no fading) and no co-channel interference (unless the optional hypothesis of section 8 is switched on: uncalibrated), no ionospheric disturbance, no loss of power or equipment, no operator fatigue |

Nothing was measured on air or with real operators. The model also leaves
out: the disaster's effect on propagation or noise, local gateways that
survive (the disaster country's own gateways are removed, as specified),
antenna limits of portable stations, store-and-forward relays between
stations, and Winlink's own message limits (size, routing, internet access
of the gateways).

## 7. Per operator, and a hypothetical drill in Puerto Rico

**Why.** In a real drill the owner's own message did not get out and he does
not know why. A count of delivered messages cannot answer that: it hides who
was left out and what stopped them. Every run and sweep now reports the
outcome per operator (README, 5b): the share whose first message got out
within 1, 3, 6, 12 and 24 h of their first attempt, the share for whom it
never did, the median and 90th percentile of attempts and of waiting time for
those who succeeded, and, for operators with nothing delivered, how they
ended (out of attempts, still trying, session unfinished) and the cause of
their last failed attempt. New options: `--operators N`, `--window-hours W`,
`--messages-per-operator M`, `--duration-hours D`. All default to off; the
default results are unchanged (the 200-run JPN, GBR and ARE sweeps of both
rules were regenerated and are identical field by field apart from the new
keys; a test pins seed 1 of JPN and GBR).

**N is hypothetical.** Nobody has given the real number of participants of any
event. N = 50, 200, 1000 and 5000 are round inputs chosen to show how the
outcome changes with load; none of them is a count of a real drill or a
reconstruction of one. The tables describe this model under its stated
assumptions, not what happened to anyone's message and not a prediction.

**One correction made on the way.** The reported gateway utilisation divided
by 24 h of open time even for a shorter run; it now divides by the open time of
the simulated span. For 24 h runs nothing changes (checked above). The
`busiest_station_busy_share_of_24h` key likewise divides by the span.

### 7.1 What path data PRI has

PRI is a separate country in the WSPR matrix: 2,000 cells as transmitter and
1,535 as receiver, of which 833 and 565 have the 50 spots the model needs.
The Winlink snapshot lists 2 PRI stations (10 channels), which the model
removes as local gateways, leaving 311 stations in 39 gateway countries.

At 14:00-19:59 UTC (the six hours of the drill; start 14:00, 6 h):

* 310 of the 311 stations have an open channel in some of those hours, in all
  39 countries, but only **203 stations in 9 countries** have a usable matrix
  cell (direct or reverse) on an open band: USA 170, CAN 10, DEU 7, CHE 6,
  SWE 4, FRA 2, NOR 2, ITA 1, BRA 1.
* 48.3 % of the open channel-hours in those six hours have no cell in either
  direction (2,483 of 5,144): a data gap, not a measured absence of
  propagation. 916 of the usable channel-hours use the reverse cell. Over the
  whole day 279 stations have some path data.
* Bands with a cell, as stations: 40 m 150, 20 m 131, 30 m 75, 10 m 35,
  15 m 33, 17 m 29, 12 m 12. At each hour 191 to 201 stations are candidates
  and 15 to 21 (country, band) links, all with connect probability at least
  0.5 at the +17 dB assumption. The best links by score are CAN 17 m and 15 m,
  BRA 15 m and USA 15 m or 12 m, which are the few stations of those links
  that the top-3 rule ends up using (below).

So the PRI supply is, in effect, the USA's gateways (170 of 203) with a few in
Canada, Europe and Brazil; and what is missing from the matrix is not
available to the model.

### 7.2 The drill

PRI, start 14:00 UTC, one message of 1,500 bytes per operator, first
messages uniform over the first 2 h, 6 h simulated, 200 runs per cell (seeds
1 to 200), default config otherwise (power offset +17 dB, background load 0.3,
20 attempts, backoff 120 s). The pooled operators are 10,000 (N = 50),
40,000, 200,000 and 1,000,000 per cell. Files: `results/pri_drill/` (default
rule) and `results/pri_drill/top_k/`; regenerate with
`tools/run_pri_drill.sh`.

Shares are of all operators of all runs. With a 6 h span the 12 h and 24 h
columns equal the 6 h column and are left out. "Never" = first message not
delivered by the end of the 6 h (here all end as out of attempts; none was
still trying or in an unfinished session). Attempts include the successful one;
wait is from the first attempt to the end of the delivering session, in
minutes; both are over the operators who got a message out.

**Default rule (`weighted_all`)**

| N | within 1 h | within 3 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|---|
| 50 | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 12 | 50 (50-50) | 0.3 % |
| 200 | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 13 | 200 (200-200) | 1.1 % |
| 1000 | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 7 / 15 | 1,000 (1,000-1,000) | 5.5 % |
| 5000 | 80.2 % | 81.6 % | 81.6 % | 18.4 % | 7 / 17 | 20 / 46 | 4,078 (4,048-4,113) | 22.5 % |

**Pessimistic rule (`top_k` = 3)**

| N | within 1 h | within 3 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|---|
| 50 | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 5 / 13 | 50 (50-50) | 0.2 % |
| 200 | 96.9 % | 97.2 % | 97.2 % | 2.8 % | 4 / 12 | 11 / 33 | 195 (191-198) | 0.7 % |
| 1000 | 49.4 % | 50.6 % | 50.6 % | 49.4 % | 9 / 18 | 24 / 49 | 506 (493-521) | 1.8 % |
| 5000 | 11.4 % | 12.0 % | 12.0 % | 88.0 % | 11 / 19 | 27 / 53 | 598 (584-613) | 2.1 % |

Operators with nothing delivered, by the cause of their last failed attempt
(share of all operators; the four causes are no station open / no path data /
propagation / busy; in every case the end state is "out of attempts"):

| N | default rule | top_k = 3 |
|---|---|---|
| 50, 200, 1000 | 0 / 0 / 0 / 0 % | 50: 0; 200: 0 / 0 / 0.01 / 2.79 %; 1000: 0 / 0 / 0.01 / 49.36 % |
| 5000 | 0 / 0 / 0.08 / 18.33 % | 0 / 0 / 0.00 / 88.02 % |

Per-run spread of the share who never got out (10th-90th percentile over the
200 runs): default N = 5000 17.7-19.0 %; top_k N = 200 1.0-4.5 %, N = 1000
47.9-50.7 %, N = 5000 87.7-88.3 %.

What the tables say, for this model:

* **Under the stated assumptions the cause of a failed message is the
  gateways being busy, not the radio path.** In every cell where operators
  failed, 99.6 to 100 % of the failed attempts and all but a fraction of a
  percent of the last failures are "busy". No operator failed for no open
  station or no path data in these six hours (supply exists: section 7.1);
  propagation is under 0.1 % of the operators. This follows from the +17 dB
  assumption and from WSPR cells existing only when decoded (section 2), so it
  is not evidence that PRI paths are reliable.
* **There is a sharp load threshold, and it depends on the choice rule.** With
  weighted choice over all stations with path data nobody is left out up to
  1,000 operators in 2 h and 18 % are left out at 5,000. With the top-3 rule
  (which here means only a few stations: CAN, BRA, and a few USA ones, because
  stations of one country and band tie) half are left out at 1,000 and 88 % at
  5,000. As in section 3, the rule is an assumption no data in this project
  settles.
* **The operators who fail do not fail early.** They exhaust 20 attempts
  (about 50 minutes of retrying) while the gateways they pick are in a session
  with someone else. The operators who succeed at N = 5000 default need a
  median of 7 attempts, 90th percentile 17 of 20, so many of those who get
  through are close to giving up: a bit more load or one less attempt moves
  them across. A client that cannot see a gateway's state, picks one at
  random and retries blindly is the model's assumption, not a measurement of
  how operators behave.
* **Utilisation is low while operators fail.** Mean utilisation over all open
  station-hours is 22.5 % (default) and 2.1 % (top-3) at N = 5000. The
  averages hide that the load is a burst: the first messages arrive in 2 h, and
  the 6 h average counts hours with nothing to do and stations with no path
  data.
* None of this is the real drill. N is hypothetical, the model has no
  operator who sends nothing because the station was down, who had no
  software, who had a bad antenna, or who typed the wrong gateway; any of
  those is a reason a real message does not get out that this model cannot
  show. It can show only that, even with every one of those removed, a burst of
  this size can lock operators out through congestion alone, if the
  assumptions hold.

## 8. A hypothesis: calls on the same frequency disturb each other

**This is a hypothesis with no data behind it.** Nothing in this project
measures how often Winlink callers or sessions collide on HF, how a client
hears an occupied frequency, or how much a co-channel signal slows a session.
Every number below the switch is an assumption written in `Config` section 6
(`interference`, off by default; `channel_bandwidth_hz`, `p_detect_busy`,
`capture_db`, `session_abort_seconds`, `sinr_floor_db`). The tables show how
large the effect would be **if** the assumptions held, and which assumption it
rests on. They are not predictions, N is hypothetical, and no real event is
reproduced. With the switch off every result of sections 2 to 7 is unchanged
for the same seed (a test pins the PRI drill and the JPN 24 h numbers; the 200
run PRI cells of section 7.2 were regenerated and equal the earlier files
field by field apart from the new keys).

**Why.** The owner's point is that interference lowers the speed of messages.
Sections 2 to 7 give every caller a clean channel: the only way another
operator matters is by keeping a gateway busy. The model of the hypothesis
(README, "Interference hypothesis"; code in `emergency_sim/interference.py`):
a call is a transmission on the frequency of the chosen gateway channel; two
transmissions closer than 2,300 Hz overlap, also those aimed at different
gateways; a gateway hears an interferer only through a direct matrix cell
(country of the callers to its country, on the band and hour), drawn from that
cell's normal at the same +17 dB offset; before calling a client hears an
occupied frequency with probability `p_detect_busy` and backs off; overlapping
calls survive only by `capture_db` over the power sum of the others; a session
in progress runs at the rate of its SINR while interferers overlap it, makes
no progress below the floor, and fails after 120 s without progress, its
message back in the queue. New failure causes: `channel_busy_heard`,
`collision`, `interference`.

### 8.1 How many stations share frequencies (data)

`python -m emergency_sim frequencies --country PRI --operators 1000 --hour 14
--duration-hours 6` (centres closer than 2,300 Hz; a pair is two different
stations with at least one such pair of channels):

| set | stations | channels | station pairs that overlap | same exact frequency | in different countries | stations in at least one pair |
|---|---|---|---|---|---|---|
| all listed (GREEN or YELLOW, HF families, every country) | 313 | 1,547 | 16,851 of 48,828 (34.5 %) | 2,154 | 6,664 | 308 |
| usable for the PRI drill (path data in 14:00-19:59 UTC) | 203 | 1,024 | 11,103 of 20,503 (54.2 %) | 1,541 | 1,532 | 201 |

So frequency overlap is the rule, not the exception: Winlink gateways are
packed into a few narrow sub-band segments and a 2,300 Hz window reaches most
of them. This is a property of the channel list and of the bandwidth
assumption; the bandwidth was not varied (see limits).

### 8.2 The drill, hypothesis off versus on

Same drill as section 7.2: PRI, start 14:00 UTC, one 1,500-byte message per
operator, first messages uniform in the first 2 h, 6 h simulated, default
choice rule (`weighted_all`), top_k not used. **200 runs per cell** (seeds 1
to 200), so 10,000, 40,000, 200,000 and 1,000,000 operators pooled per cell.
On = `p_detect_busy` 0.5, `capture_db` 6 (the defaults). Regenerate:
`sh tools/run_interference.sh` (about 32 minutes at 4 jobs; output
`results/interference/`, tables `results/interference/tables.md`). Output is
the same for `--jobs 1` and `--jobs N` (a test).

Definitions as in 7.2. "Mean rate" = delivered bytes over the session time of
the delivered sessions, pooled over the 200 runs; "session s" = median (90th
percentile) session duration from the end of the 30 s call to the end of the
session. Sessions that end after the 6 h are not in either.

| N | hypothesis | within 1 h | within 3 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean rate (bytes/s) | session s, median (90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 50 | off | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 12 | 50 (50-50) | 4.48 | 285 (679) | 0.3 % |
| 50 | on | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 6 / 14 | 50 (50-50) | 4.54 | 285 (679) | 0.3 % |
| 200 | off | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 13 | 200 (200-200) | 4.48 | 285 (679) | 1.1 % |
| 200 | on | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 8 / 19 | 200 (200-200) | 4.48 | 285 (679) | 1.2 % |
| 1000 | off | 100.0 % | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 7 / 15 | 1,000 (1,000-1,000) | 4.47 | 285 (679) | 5.5 % |
| 1000 | on | 80.0 % | 81.8 % | 81.8 % | 18.2 % | 6 / 16 | 20 / 47 | 817 (801-837) | 3.97 | 285 (679) | 5.3 % |
| 5000 | off | 80.2 % | 81.6 % | 81.6 % | 18.4 % | 7 / 17 | 20 / 46 | 4,078 (4,048-4,113) | 4.43 | 285 (679) | 22.5 % |
| 5000 | on | 17.0 % | 18.5 % | 18.5 % | 81.5 % | 10 / 19 | 30 / 58 | 926 (905-945) | 3.23 | 363 (709) | 7.0 % |

Failed attempts by cause (mean share of the failed attempts of a run; propagation / busy / channel busy heard / collision / interference; no station open and no path data are 0 in every cell):

| N | hypothesis | propagation | busy | channel busy heard | collision | interference |
|---|---|---|---|---|---|---|
| 50 | off | 7.9 % | 92.1 % | - | - | - |
| 50 | on | 5.7 % | 68.2 % | 21.1 % | 2.4 % | 2.6 % |
| 200 | off | 6.7 % | 93.3 % | - | - | - |
| 200 | on | 3.0 % | 40.2 % | 44.9 % | 7.4 % | 4.6 % |
| 1000 | off | 3.8 % | 96.2 % | - | - | - |
| 1000 | on | 1.2 % | 24.4 % | 50.4 % | 23.3 % | 0.7 % |
| 5000 | off | 0.4 % | 99.6 % | - | - | - |
| 5000 | on | 0.9 % | 20.3 % | 50.0 % | 28.8 % | 0.0 % |

Operators with nothing delivered, by the cause of their last failed attempt
(share of all operators; all end as out of attempts):

| N | hypothesis | propagation | busy | channel busy heard | collision | interference |
|---|---|---|---|---|---|---|
| 50 | off | 0.00 % | 0.00 % | - | - | - |
| 50 | on | 0.00 % | 0.00 % | 0.00 % | 0.00 % | 0.00 % |
| 200 | off | 0.00 % | 0.00 % | - | - | - |
| 200 | on | 0.00 % | 0.00 % | 0.00 % | 0.00 % | 0.00 % |
| 1000 | off | 0.00 % | 0.00 % | - | - | - |
| 1000 | on | 0.20 % | 4.45 % | 9.13 % | 4.29 % | 0.12 % |
| 5000 | off | 0.08 % | 18.33 % | - | - | - |
| 5000 | on | 0.76 % | 16.35 % | 40.73 % | 23.62 % | 0.04 % |

What the hypothesis does, mean per run:

| N | calls transmitted | not made (channel busy heard) | failed by collision | sessions started | sessions with interference | sessions aborted |
|---|---|---|---|---|---|---|
| 50 | 77 | 7 | 1 | 50 delivered | 8 | 0.9 |
| 200 | 360 | 130 | 22 | 200 delivered | 97 | 13.4 |
| 1000 | 5,330 | 4,588 | 2,117 | 818 delivered | 662 | 63.3 |
| 5000 | 45,860 | 44,909 | 25,844 | 925 delivered | 871 | 17.7 |

### 8.3 Sensitivity at N = 1000 and N = 5000

One cell per pair of `p_detect_busy` and `capture_db`, 200 runs each. The
failure-cause columns are shares of failed attempts. With `p_detect_busy` 1
nobody transmits into an occupied frequency, so `capture_db` has no effect
(the three rows are identical, as they should be).

| p_detect_busy | capture_db | within 6 h | never | delivered per run, median (10th-90th) | mean rate (bytes/s) | session s, median (90th) | collision | channel busy heard | busy | interference | sessions aborted per run |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | 3 | 88.6 % | 11.4 % | 887 (868-904) | 3.86 | 285 (679) | 49.2 % | 0.0 % | 47.9 % | 0.7 % | 52.1 |
| 0 | 6 | 80.8 % | 19.2 % | 809 (790-826) | 3.68 | 303 (679) | 52.6 % | 0.0 % | 44.8 % | 0.4 % | 40.0 |
| 0 | 10 | 74.2 % | 25.8 % | 741 (722-763) | 3.47 | 318 (679) | 54.4 % | 0.0 % | 43.1 % | 0.3 % | 33.8 |
| 0.5 | 3 | 87.1 % | 12.9 % | 871 (853-886) | 4.06 | 285 (679) | 20.9 % | 51.4 % | 25.5 % | 1.0 % | 77.3 |
| 0.5 | 6 | 81.8 % | 18.2 % | 817 (801-837) | 3.97 | 285 (679) | 23.3 % | 50.4 % | 24.4 % | 0.7 % | 63.3 |
| 0.5 | 10 | 76.4 % | 23.6 % | 764 (745-783) | 3.81 | 285 (679) | 24.9 % | 49.8 % | 23.6 % | 0.5 % | 54.0 |
| 1 | 3 | 69.6 % | 30.4 % | 695 (683-711) | 4.64 | 285 (679) | 0.0 % | 96.9 % | 2.9 % | 0.0 % | 0.0 |
| 1 | 6 | 69.6 % | 30.4 % | 695 (683-711) | 4.64 | 285 (679) | 0.0 % | 96.9 % | 2.9 % | 0.0 % | 0.0 |
| 1 | 10 | 69.6 % | 30.4 % | 695 (683-711) | 4.64 | 285 (679) | 0.0 % | 96.9 % | 2.9 % | 0.0 % | 0.0 |

| p_detect_busy | capture_db | within 6 h | never | delivered per run, median (10th-90th) | mean rate (bytes/s) | session s, median (90th) | collision | channel busy heard | busy | interference | sessions aborted per run |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | 3 | 18.8 % | 81.2 % | 941 (919-962) | 3.27 | 351 (710) | 59.2 % | 0.0 % | 39.0 % | 0.0 % | 14.9 |
| 0 | 6 | 15.7 % | 84.3 % | 787 (769-805) | 3.02 | 462 (739) | 60.6 % | 0.0 % | 37.5 % | 0.0 % | 14.3 |
| 0 | 10 | 13.8 % | 86.2 % | 690 (672-706) | 2.79 | 679 (768) | 61.3 % | 0.0 % | 36.7 % | 0.0 % | 13.9 |
| 0.5 | 3 | 21.2 % | 78.8 % | 1,060 (1,037-1,083) | 3.44 | 320 (709) | 28.0 % | 50.1 % | 21.0 % | 0.0 % | 20.4 |
| 0.5 | 6 | 18.5 % | 81.5 % | 926 (905-945) | 3.23 | 363 (709) | 28.8 % | 50.0 % | 20.3 % | 0.0 % | 17.7 |
| 0.5 | 10 | 16.6 % | 83.4 % | 832 (814-848) | 3.04 | 518 (717) | 29.3 % | 49.9 % | 19.9 % | 0.0 % | 16.4 |
| 1 | 3 | 19.5 % | 80.5 % | 977 (959-995) | 4.56 | 285 (679) | 0.0 % | 99.4 % | 0.5 % | 0.0 % | 0.0 |
| 1 | 6 | 19.5 % | 80.5 % | 977 (959-995) | 4.56 | 285 (679) | 0.0 % | 99.4 % | 0.5 % | 0.0 % | 0.0 |
| 1 | 10 | 19.5 % | 80.5 % | 977 (959-995) | 4.56 | 285 (679) | 0.0 % | 99.4 % | 0.5 % | 0.0 % | 0.0 |

### 8.4 What the tables say, for this model

* **With the hypothesis on, what dominates is calls not made or lost, not slow
  sessions.** From N = 1000 up, half of the failed attempts are "channel busy
  heard" and a quarter are collisions; the gateway being busy ("busy"), which
  was 96 to 100 % of failures without it, falls to 20 to 24 %. At N = 5000, 56
  % of the calls that are transmitted collide (25,844 of 45,860 per run) and
  only about 925 of 5,000 messages get out (81.5 % never delivered in 6 h,
  against 18.4 % without the hypothesis). This is consistent with the 54 % overlap
  of the stations in 8.1 (under a 2,300 Hz window most calls find an occupied
  frequency, so the supply behaves like a few shared channels rather than
  203 gateways), but the bandwidth was not varied, so the link is not tested.
* **Messages are slower, but less than they are fewer.** The mean transfer
  rate falls from 4.47 to 3.97 bytes/s at N = 1000 (-11 %) and from 4.43 to
  3.23 at N = 5000 (-27 %); at N = 50 and 200 it does not move (4.48 to 4.54
  and 4.48; the small differences are which gateways were used). The median
  session duration is 285 s in every cell except N = 5000 (363 s, 90th
  percentile 709 s against 679 s): most sessions are never overlapped,
  because a session lasts about 5 minutes and the callers who would disturb
  it mostly hear the frequency busy or collide with each other first. Where
  the effect shows is in the tail and in the aborted sessions: 13 of 200
  sessions per run at N = 200, 63 per run at N = 1000, 18 per run at N =
  5000. An aborted session returns its message to the queue; its cause is the last
  failure of 0.04 to 0.12 % of all operators (N = 1000, 5000) and 0.0 to 4.6 %
  of failed attempts, so it is not what keeps operators from getting out.
* **Listening more does not help here.** With `p_detect_busy` 1 collisions
  and aborts go to zero and the mean rate is 4.64 and 4.56 bytes/s at N =
  1000 and 5000 (the undisturbed rate), but 97 to 99 % of the failed attempts are
  "channel busy heard", and at N = 1000 only 69.6 % of operators get out
  in 6 h (695 messages per run) against 81.8 % at 0.5 and 80.8 % at 0 (with
  `capture_db` 6). At N = 5000 `p_detect_busy` 1, 0.5 and 0 give 19.5, 18.5 and 15.7 %. With 20
  attempts and a mean wait of 2 minutes, an operator who defers cannot wait
  out a shared channel.
* **A stricter capture margin costs both speed and delivery.** `capture_db`
  3 to 10 at `p_detect_busy` 0.5: delivered 871 to 764 per run at N = 1000
  and 1,060 to 832 at N = 5000; mean rate 4.06 to 3.81 and 3.44 to 3.04
  bytes/s; median session 285 to 285 s and 320 to 518 s. Presumably a larger
  margin fails more calls, the failed callers retry, and every retry is
  another transmission that can disturb a session; this was not isolated, and
  it would be an indirect effect of the assumption, not a property of the
  sessions.
* **The mean rate is not a measurement of speed on a link.** It is pooled over
  the sessions that finished, a different mix of gateways in each cell, and
  excludes sessions that ended after the 6 h. The off/on difference at
  N = 50 and 200 is that mix, not interference.

### 8.5 Judgement calls

1. **Floor of the rate table.** The instruction was "below the lowest row, no
   progress". The table's lowest row is -8 dB, but the model without
   interference lets a link connect down to -11.1 dB and uses the -8 dB row
   there. Using -8 dB as the floor would stop sessions that run alone, and
   would make a tiny interferer stop a session that is fine without it.
   `sinr_floor_db` therefore defaults to the connect threshold (-11.1 dB);
   it can be set to -8. Consequence: an equal-level interferer at a strong
   level (SINR about 0 dB) slows a session by a large factor but does not
   stop it; it stops it only when the signal is within about 1 dB of the
   floor. The tests state both cases.
2. **Interference needs a direct cell.** The own link of a caller may use the
   reverse cell (as everywhere in the model); as an interferer at another
   gateway only a direct cell (callers' country to the gateway's) counts, as
   specified. No cell, no interference; this understates it, as 40 to 48 % of
   open channel-hours have no cell in the PRI case (7.1).
3. **Busy detection** looks at any call or session on an overlapping
   frequency, wherever it is, without a propagation check: the client is
   assumed to hear it at probability `p_detect_busy` regardless. A client that
   hears the frequency busy never reaches the gateway; one that does not hear
   it calls, and its call disturbs the others even if its gateway is busy or
   out of reach.
4. **Calls are tested against calls only** (as specified); a session in
   progress does not stop another call from being decoded. Sessions do
   disturb other sessions and calls disturb sessions. A call is judged at the
   gateway it is addressed to, against every overlapping call that gateway
   hears, including calls addressed elsewhere.
5. **Levels** are drawn once per transmission and gateway, and the session
   that follows a call keeps its levels; the own level is the draw already
   used by the model (so, with no interferer, a session lasts what it does
   without the hypothesis). Interference levels and busy detection use a
   second random stream per seed, so they do not change the gateway picks.
6. **Message transfer metrics** count delivered sessions only (a session that
   ended after the horizon or was aborted is not in them), over session time
   without the 30 s call. They are now in every sweep summary, also with the
   hypothesis off (a new key; no existing value changed).
7. **Frequencies.** A station's channel on the chosen band is taken from the
   channels open that hour (any on the band when none lists the hour); a
   station keeps one session at a time whatever its channels.

### 8.6 Limits

The gateway's own transmissions, other users and noise, fading, partial
overlap (the overlap test is all-or-nothing), different caller powers and a
second channel in use at one station are not modelled. The 2,300 Hz bandwidth,
the 0.5 detection probability, the 6 dB capture, the 120 s abort and the
floor are assumptions; **only `p_detect_busy` and `capture_db` were varied**.
The bandwidth, which sets the 54 % overlap that drives most of the result,
was not, and a narrower one would move the result toward section 7. No result
of this section should be quoted without the sentence that the hypothesis is
uncalibrated.


## 9. Two ways to find a gateway: today's lists and a calling frequency

**Everything in this section is hypothetical.** N (the number of operators) is
not a count of any real event; no real event is reproduced; every listed
gateway is assumed to run Mercury and, for the calling mode, the proposed
protocol; the new behaviour of the clients and of the calling protocol is
modelled from assumptions written in `Config` (section "access modes") and not
calibrated against any on-air measurement. The outputs are not predictions and
the absolute numbers should not be quoted. What the section can support is the
comparison of the three modes under the same arrivals, the same list and the
same links, and the reasons behind the differences.

### 9.1 What was added

`access_mode` (default `oracle`, the simulator as it was; with it the results of
sections 1 to 8 are unchanged: the cells `oracle` below equal
`results/pri_drill/` (N = 50, 200, 1000, 5000) and `results/interference/p0.5_c6/`
(N = 1000, 5000) field by field, apart from the `message_transfer` key that the
code gained between those files and this run; `tests/test_access.py` pins the
PRI drill with interference off and on and the JPN and ARE 24 h runs).

* **`legacy`**: Winlink as a user lives it. The client has a list (`list_age`),
  judges the band open with probability `p_band_knowledge` (0.7; otherwise a
  random listed band), then calls the listed gateway with the smallest
  distance x exp(0.5 N(0,1)) (the distance is to the country centroid, a table
  of country centroids in `geo.py`), not the best link. He notices a busy gateway
  only by hearing the transmission (the interference hypothesis if on, else with
  probability `p_hear_busy` 0.3); otherwise he calls and loses `attempt_seconds`
  (30 s). A call to a gateway that is down, or that does not hear him, also costs 30 s.
* **`calling`** (proposal 40, first version): one calling frequency per band per
  region (`all`, or `continent` by an explicit ISO3 to continent table);
  idle gateways listen only there, busy ones are away; the client knocks (0.8 s,
  the hail of `docs/improvements/40-coordinated-access.md`) on a band he judges open (the same `p_band_knowledge`
  rule); every idle gateway that hears the knock answers after a delay set by the
  level it heard (0.3 to 10 s by SNR, as in `answer-results.txt`, plus a jitter of up to
  3 s, which I took from the "pause up to 3 s" of that file, and 0.3 s to sense an earlier answer), the first answer wins and the others stand down
  if they hear it; the client and the gateway then move to the gateway's working
  frequency (`move_seconds` 5 s: **an assumption**, the proposal gives none, the
  audit used 2 s) and run the normal session. Knocks that overlap at a
  gateway are lost unless one is `capture_db` (6 dB) above the sum of the
  others. No answer within 15 s: back off and retry, same back-off and
  attempt limit as the other modes (120 s mean, 20 attempts). Down gateways
  never answer; stations missing from the list do.
* With `interference` on, sessions on working frequencies interact exactly as in
  section 8; the knocks and the answers live on the calling frequency only,
  and the occupancy of that channel is reported.
* The arrivals, the down set and the missing set come from separate random
  streams of the seed, so the three modes see the same messages and the same
  down stations (tests: same offered messages and same sets across modes).

### 9.2 The list: what the data notes do and do not support

The data notes give two pairs of counts. From them, in `config.py` (`LIST_AGES`):

* fresh (a list refreshed within 48 h): 325 HF SSIDs at `historyHours = 48`
  against 314 at 6 h: 325 - 314 = 11 listed SSIDs not live, 11 / 325 =
  **3.4 %** down. (The note says "9 more"; 325 - 314 is 11; the 11 is used.)
* month (the K3JSJ list of 11 Nov, 359 VARA HF SSIDs, against 204 live on
  4 Dec): 359 - 204 = 155 not live, 155 / 359 = **43.2 %** down.
* week: not in the data. Linear interpolation between 2 days (3.4 %) and 23 days
  (43.2 %) at 7 days: **12.9 %** (exponential: 14.9 %). An interpolation, not a
  measurement.
* missing from the list: **0** in all three. The notes cannot separate
  new stations from the down ones; any other value is a hypothesis
  (`list_missing_fraction`; 10 % and 20 % are in 9.6).

What this does **not** support. The K3JSJ list is a registration list: it
counts stations that did not report in the last 6 h, not a snapshot of stations
that were live on 11 Nov, so part of the 155 may never have been live in a
6 h window and 43 % is probably too high for "stations that were up on 11 Nov".
The two pairs are VARA HF only and are applied to every HF family. The 48 h
figure is one pair of calls on one day. The result is an order of magnitude
for how much of an old list is dead and nothing finer.

**The down stations are removed from service in both legacy and calling**
(a station that is down serves nobody under any protocol), so supply shrinks
with `list_age` in both. Compare the modes at the same `list_age`. In
`legacy` the client also keeps calling them; in `calling` they simply never
answer. `legacy, perfect list` (nothing down, nothing missing) isolates what
the loss of knowledge costs once the stale list is taken out.

### 9.3 Calibration check

4 gateways, 64 clients, 2 messages an hour each for 6 h, each client reaches each gateway with probability 0.6, one message a session, 1 kB messages, no background load; 200 runs a row. Messages delivered per hour (mean of the runs) and the median wait of delivered messages (arrival to delivery).

| row | delivered per hour | message wait median / 90th (s) | operators with a first message never out |
|---|---|---|---|
| legacy, clients do not know which gateways they reach | 93.6 | 798 / 2186 | 13.1 % |
| legacy, clients call only gateways they reach | 99.7 | 777 / 2130 | 7.7 % |
| legacy blind, interference hypothesis on | 87.3 | 854 / 2280 | 16.3 % |
| legacy known, interference hypothesis on | 94.6 | 806 / 2242 | 10.3 % |
| calling, task defaults (20 attempts, back-off 120 s) | 99.6 | 770 / 2455 | 3.9 % |
| calling, 1000 attempts | 100.9 | 1192 / 4991 | 0.0 % |
| calling, 1000 attempts, knock back-off 10 s | 109.8 | 805 / 3508 | 0.0 % |
| calling, as above, answer 0.3-2.3 s, no pause, no sensing time | 112.6 | 711 / 3136 | 0.0 % |

Reference (the models of proposal 40; 10 seeds of 6 h, `pool-results.txt`): today's blind calls (`access_sim.py --mode blind`, 16 clients on a gateway, times 4) 53 messages an hour, median wait 720 s; calling 97 to 115 an hour (clients that know their best gateway 115, a shared calling frequency 110, clients that pick any gateway they reach 97), median 379 to 843 s. `answer-results.txt` (40 seeds): shared calling frequency with the answer rule of the proposal (0.3 to 10 s, pause up to 3 s) 114 an hour, median 283 s.

**Reading.** Calling reproduces the proposal's own figure: at the task's defaults
99.6 messages an hour, inside 97-115; with the pool simulator's timings
(no quitting, 10 s knock back-off, short answer window) 109.8 and 112.6.
The median wait (770 to 805 s) is inside the 379 to 843 s of `pool-results.txt`
and longer than the 283 s of `answer-results.txt`; the task fixes a 120 s
back-off for a knock that failed, which is longer than the retry of those
simulators (the rows with 1,000 attempts and a 10 s back-off show how much
that matters: 1,192 s with the 120 s back-off, 805 s with 10 s). Not tuned.

**Legacy does not reproduce the 53 messages an hour of `access_sim.py --mode
blind`: 93.6 here, +76 %, outside the 30 % band.** The median wait agrees
(798 s against 720 s), so the queue is similar and the throughput is not.
The cause is a difference in what is modelled, not a parameter: `access_sim.py`
blind has hidden-terminal call collisions, callers that damage a session
in progress, 55 % of the airtime lost and 300 s of persistent calling. This
simulator has none of those unless the interference hypothesis is on, and even
then its collisions are fewer (87.3 an hour). So the legacy mode here is the
**optimistic** reading of today's Winlink; the gap to calling in the
runs below would be larger if the hidden-terminal losses of `access_sim.py`
were modelled. Not adjusted.

### 9.4 The drill: PRI, 14:00 UTC, one message each, window 2 h, 6 h, 200 runs a cell

Same drill as section 7 (the `oracle` row is the section 7 / 8 cell). Every row
is 200 runs (seeds 1 to 200): at N = 1000 that is 200,000 operators, at N = 5000
a million. Per-operator columns are over all operators of all runs. N = 50 and
200 and all the cause and occupancy tables for the four N are in
`utils/emergency_sim/results/access/tables.md` (regenerated by
`tools/run_access.sh`; not committed). "Wait" is from the operator's first
attempt to the end of the session that delivers his first message.

#### Interference off

**N = 1000** (200 runs a row, 200,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 7 / 15 | 1,000 (1,000-1,000) | 5.5 % |
| legacy, perfect list | 86.0 % | 87.0 % | 13.0 % | 6 / 16 | 19 / 43 | 870 (859-884) | 4.7 % |
| legacy, fresh list | 84.4 % | 85.5 % | 14.5 % | 6 / 16 | 19 / 44 | 855 (838-873) | 4.6 % |
| legacy, week list | 79.4 % | 80.6 % | 19.4 % | 7 / 17 | 20 / 45 | 808 (777-835) | 4.3 % |
| legacy, month list | 58.7 % | 60.1 % | 39.9 % | 8 / 18 | 24 / 49 | 602 (537-662) | 3.2 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 8 | 1,000 (1,000-1,000) | 2.5 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 4 / 9 | 1,000 (1,000-1,000) | 3.0 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 11 | 1,000 (1,000-1,000) | 2.6 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 4 / 12 | 1,000 (1,000-1,000) | 3.1 % |

**N = 5000** (200 runs a row, 1,000,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 80.2 % | 81.6 % | 18.4 % | 7 / 17 | 20 / 46 | 4,078 (4,048-4,113) | 22.5 % |
| legacy, perfect list | 38.6 % | 39.9 % | 60.1 % | 9 / 18 | 26 / 51 | 1,996 (1,961-2,025) | 11.3 % |
| legacy, fresh list | 37.3 % | 38.6 % | 61.4 % | 9 / 18 | 26 / 51 | 1,932 (1,885-1,977) | 10.9 % |
| legacy, week list | 33.9 % | 35.1 % | 64.9 % | 10 / 18 | 27 / 52 | 1,763 (1,683-1,822) | 10.0 % |
| legacy, month list | 22.6 % | 23.6 % | 76.4 % | 10 / 19 | 28 / 53 | 1,179 (1,072-1,292) | 6.7 % |
| calling, all, fresh | 88.7 % | 89.2 % | 10.8 % | 5 / 15 | 15 / 39 | 4,457 (4,403-4,515) | 22.8 % |
| calling, all, month | 57.1 % | 58.0 % | 42.0 % | 8 / 18 | 22 / 47 | 2,899 (2,773-3,019) | 15.3 % |
| calling, continent, fresh | 86.9 % | 87.4 % | 12.6 % | 5 / 15 | 15 / 40 | 4,372 (4,303-4,431) | 22.5 % |
| calling, continent, month | 54.5 % | 55.4 % | 44.6 % | 8 / 18 | 22 / 48 | 2,767 (2,652-2,900) | 15.2 % |

At N = 50 and N = 200 every row except `legacy, month list` reaches at least
98.9 % of operators within 6 h (legacy month: 97.0 % and 91.1 %), and calling
has a median wait of 2 to 3 min against 9 to 12 min for legacy fresh and 5 min
for oracle.

#### Interference on (p_detect_busy 0.5, capture 6 dB, the section 8 defaults)

**N = 1000** (200 runs a row, 200,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 80.0 % | 81.8 % | 18.2 % | 6 / 16 | 20 / 47 | 817 (801-837) | 5.3 % |
| legacy, perfect list | 52.6 % | 54.4 % | 45.6 % | 9 / 18 | 25 / 51 | 544 (526-562) | 3.3 % |
| legacy, fresh list | 51.2 % | 52.9 % | 47.1 % | 9 / 18 | 25 / 51 | 529 (510-551) | 3.2 % |
| legacy, week list | 46.8 % | 48.6 % | 51.4 % | 9 / 18 | 26 / 52 | 490 (447-516) | 2.9 % |
| legacy, month list | 32.5 % | 33.9 % | 66.1 % | 10 / 18 | 27 / 53 | 341 (293-383) | 2.0 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 12 | 1,000 (1,000-1,000) | 4.0 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 6 / 16 | 1,000 (1,000-1,000) | 5.2 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 5 / 15 | 1,000 (1,000-1,000) | 4.2 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 7 / 19 | 1,000 (1,000-1,000) | 5.3 % |

**N = 5000** (200 runs a row, 1,000,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 17.0 % | 18.5 % | 81.5 % | 10 / 19 | 30 / 58 | 926 (905-945) | 7.0 % |
| legacy, perfect list | 16.3 % | 17.5 % | 82.5 % | 10 / 19 | 30 / 56 | 874 (853-897) | 6.1 % |
| legacy, fresh list | 15.8 % | 16.9 % | 83.1 % | 10 / 19 | 30 / 56 | 845 (813-874) | 5.9 % |
| legacy, week list | 14.3 % | 15.3 % | 84.7 % | 10 / 19 | 30 / 56 | 766 (723-806) | 5.3 % |
| legacy, month list | 9.4 % | 10.1 % | 89.9 % | 10 / 19 | 30 / 57 | 503 (445-568) | 3.5 % |
| calling, all, fresh | 61.0 % | 62.5 % | 37.5 % | 8 / 18 | 23 / 50 | 3,128 (3,080-3,172) | 25.4 % |
| calling, all, month | 40.9 % | 42.3 % | 57.7 % | 9 / 18 | 25 / 52 | 2,114 (2,026-2,196) | 15.9 % |
| calling, continent, fresh | 58.3 % | 59.9 % | 40.1 % | 8 / 18 | 24 / 50 | 2,996 (2,948-3,040) | 25.1 % |
| calling, continent, month | 38.9 % | 40.2 % | 59.8 % | 9 / 18 | 26 / 52 | 2,010 (1,926-2,095) | 15.7 % |

**Hypothesis on top of a hypothesis.** The interference model is uncalibrated
(section 8), and the calling mode lifts the knocks and answers off the
working frequencies, so the large gap here (calling 100 % at N = 1000 where
oracle and legacy are at 34 % to 82 %) is mostly the interference hypothesis plus
the assumption that every gateway runs the protocol.

### 9.5 Where the time goes

Mean share of the failed attempts of a run by cause (the operator time lost to
each cause, hours per run, is in `tables.md`).

Interference off:

**N = 1000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference |
|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 96.2 % | 3.8 % | - | - | - | - |
| legacy, perfect list | - | 54.5 % | 45.0 % | 0.4 % | - | - | - | - |
| legacy, fresh list | 4.0 % | 52.3 % | 43.3 % | 0.4 % | - | - | - | - |
| legacy, week list | 14.5 % | 46.3 % | 38.8 % | 0.4 % | - | - | - | - |
| legacy, month list | 46.8 % | 28.0 % | 25.0 % | 0.2 % | - | - | - | - |
| calling, all, fresh | - | 35.2 % | 2.9 % | - | - | 0.0 % | 61.9 % | - |
| calling, all, month | - | 35.5 % | 16.8 % | - | - | 0.2 % | 47.5 % | - |
| calling, continent, fresh | - | 60.4 % | 5.3 % | - | - | 0.1 % | 34.2 % | - |
| calling, continent, month | - | 59.3 % | 13.9 % | - | - | 0.2 % | 26.6 % | - |

**N = 5000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference |
|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 99.6 % | 0.4 % | - | - | - | - |
| legacy, perfect list | - | 50.4 % | 49.5 % | 0.1 % | - | - | - | - |
| legacy, fresh list | 3.7 % | 48.5 % | 47.7 % | 0.1 % | - | - | - | - |
| legacy, week list | 13.7 % | 43.4 % | 42.8 % | 0.1 % | - | - | - | - |
| legacy, month list | 45.3 % | 27.1 % | 27.6 % | 0.1 % | - | - | - | - |
| calling, all, fresh | - | 14.4 % | 76.9 % | - | - | 8.0 % | 0.7 % | - |
| calling, all, month | - | 13.5 % | 64.4 % | - | - | 22.0 % | 0.1 % | - |
| calling, continent, fresh | - | 34.6 % | 60.6 % | - | - | 4.1 % | 0.8 % | - |
| calling, continent, month | - | 32.3 % | 55.3 % | - | - | 11.4 % | 1.0 % | - |

Interference on:

**N = 1000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference |
|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 24.4 % | 1.2 % | 50.4 % | 23.3 % | - | 0.7 % |
| legacy, perfect list | - | 33.8 % | 18.0 % | 0.4 % | 40.6 % | 6.9 % | - | 0.2 % |
| legacy, fresh list | 2.3 % | 32.5 % | 17.4 % | 0.4 % | 40.5 % | 6.7 % | - | 0.2 % |
| legacy, week list | 8.5 % | 28.9 % | 15.6 % | 0.4 % | 40.4 % | 6.1 % | - | 0.2 % |
| legacy, month list | 28.1 % | 17.8 % | 10.1 % | 0.2 % | 39.7 % | 4.0 % | - | 0.1 % |
| calling, all, fresh | - | 30.6 % | 6.8 % | - | - | 0.1 % | 49.9 % | 12.7 % |
| calling, all, month | - | 24.8 % | 32.6 % | - | - | 0.2 % | 25.5 % | 16.9 % |
| calling, continent, fresh | - | 55.0 % | 8.0 % | - | - | 0.1 % | 28.5 % | 8.4 % |
| calling, continent, month | - | 47.9 % | 24.9 % | - | - | 0.2 % | 16.5 % | 10.6 % |

Calling channel and wasted airtime (mean per run, interference off):

**N = 1000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 7,981 | - | - | - | 59.3 | 1111 / 2589 |
| legacy, fresh list | 8,308 | - | - | - | 62.1 | 1138 / 2624 |
| legacy, week list | 9,225 | - | - | - | 70.2 | 1211 / 2709 |
| legacy, month list | 12,457 | - | - | - | 98.8 | 1413 / 2927 |
| calling, all, fresh | 1,556 | 5.7 % / 2.7 % | 36.4 % | 1.37 | 0.1 | 177 / 452 |
| calling, all, month | 1,548 | 6.0 % / 2.8 % | 27.7 % | 1.29 | 0.1 | 252 / 516 |
| calling, continent, fresh | 1,968 | 5.1 % / 0.8 % | 35.2 % | 1.36 | 0.2 | 251 / 639 |
| calling, continent, month | 2,003 | 5.5 % / 0.8 % | 26.7 % | 1.28 | 0.2 | 260 / 703 |

**N = 5000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 68,019 | - | - | - | 550.2 | 1563 / 3068 |
| legacy, fresh list | 69,019 | - | - | - | 559.1 | 1564 / 3076 |
| legacy, week list | 71,868 | - | - | - | 584.3 | 1591 / 3097 |
| legacy, month list | 81,136 | - | - | - | 666.3 | 1658 / 3165 |
| calling, all, fresh | 40,032 | 33.3 % / 16.8 % | 6.2 % | 1.07 | 7.9 | 877 / 2337 |
| calling, all, month | 67,866 | 33.8 % / 19.7 % | 3.0 % | 1.03 | 14.4 | 1295 / 2829 |
| calling, continent, fresh | 42,347 | 31.6 % / 5.0 % | 7.1 % | 1.08 | 8.5 | 921 / 2393 |
| calling, continent, month | 69,507 | 31.0 % / 6.0 % | 3.3 % | 1.04 | 14.8 | 1330 / 2853 |

Interference on:

**N = 5000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 46,387 | - | - | - | 379.2 | 1790 / 3370 |
| legacy, fresh list | 46,581 | - | - | - | 381.1 | 1796 / 3373 |
| legacy, week list | 47,118 | - | - | - | 386.2 | 1799 / 3374 |
| legacy, month list | 48,847 | - | - | - | 402.8 | 1821 / 3411 |
| calling, all, fresh | 64,630 | 37.3 % / 20.7 % | 5.1 % | 1.06 | 13.4 | 1380 / 2983 |
| calling, all, month | 77,885 | 35.2 % / 21.1 % | 3.1 % | 1.03 | 16.7 | 1509 / 3106 |
| calling, continent, fresh | 66,549 | 35.3 % / 6.4 % | 5.4 % | 1.06 | 13.8 | 1419 / 3005 |
| calling, continent, month | 79,022 | 32.2 % / 6.5 % | 3.2 % | 1.04 | 17.0 | 1535 / 3111 |

"Oracle" has no entry in the occupancy table (no knocks). Its "busy" failures
are the attempts to a gateway already in a session, which in `oracle` the client
cannot see (interference off).

**Occupancy.** The busiest calling channel is on the air 5.7 % of the 6 h at
N = 1000 and 33 % at N = 5000 (region `all`, fresh list), and the mean
over the channels used 2.7 % and 17 %. The `continent` split lowers the mean
(0.8 % and 5 %) but not the busiest channel (the US channels stay the same),
so it does not help where the load is.
**Double grant.** 36.4 % of the knocks that were answered at N = 1000 (fresh,
`all`) were answered by two or more gateways, 6.2 % at N = 5000 (probably
because fewer idle gateways are in earshot when most are busy; not isolated). At low load, the answers
that overlap at the client are the main cause of "no answer" in calling: in a
one-off run (N = 1000, 20 runs, knock timeout 60 s, instead of 15 s) the share
of "no answer" among failed knocks stays 61.9 %, so it is not the timeout:
350 of 1,350 answered knocks per run ended with every answer covered by another.
Each costs the client the wait for the answer and one back-off.

**Wasted airtime** (transmitted time that carried no session, per run, fresh
list, interference off): legacy 62.1 h at N = 1000 and 559 h at N = 5000,
calling 0.1 h and 7.9 h.

### 9.6 Sensitivity and decomposition

**legacy, month list, interference off**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| p_band_knowledge 0.5 | 56.7 % | 58.1 % | 41.9 % | 24 / 49 | 581 (525-643) | gateway down 47 %, not heard 30 %, busy 23 % |
| p_band_knowledge 0.7 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_band_knowledge 1.0 | 61.0 % | 62.4 % | 37.6 % | 23 / 49 | 627 (560-684) | gateway down 47 %, busy 29 %, not heard 24 % |
| p_hear_busy 0 | 58.4 % | 60.0 % | 40.0 % | 24 / 50 | 599 (539-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_hear_busy 0.3 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_hear_busy 0.7 | 58.7 % | 59.9 % | 40.1 % | 23 / 48 | 599 (538-666) | gateway down 47 %, not heard 28 %, busy 25 % |

**legacy, month list, interference on**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| p_band_knowledge 0.5 | 31.7 % | 33.1 % | 66.9 % | 27 / 53 | 328 (285-380) | channel busy heard 39 %, gateway down 28 %, not heard 19 % |
| p_band_knowledge 0.7 (default) | 32.5 % | 33.9 % | 66.1 % | 27 / 53 | 341 (293-383) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_band_knowledge 1.0 | 33.4 % | 34.9 % | 65.1 % | 27 / 53 | 347 (302-400) | channel busy heard 42 %, gateway down 27 %, not heard 14 % |
| p_hear_busy 0 | 32.2 % | 33.6 % | 66.4 % | 27 / 53 | 334 (287-384) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_hear_busy 0.3 (default) | 32.5 % | 33.9 % | 66.1 % | 27 / 53 | 341 (293-383) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_hear_busy 0.7 | 32.6 % | 34.1 % | 65.9 % | 27 / 53 | 337 (297-388) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |

**legacy, month list, interference off: distance noise**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| sigma 0.25 | 33.5 % | 34.5 % | 65.5 % | 26 / 51 | 347 (275-416) | gateway down 46 %, not heard 36 %, busy 18 % |
| sigma 0.5 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| sigma 1.0 | 80.9 % | 82.1 % | 17.9 % | 20 / 45 | 820 (779-863) | gateway down 48 %, busy 32 %, not heard 20 % |

**legacy and calling, month list, a hypothetical share of live stations missing from the list (interference off)**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, missing 0 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| legacy, missing 0.1 | 52.5 % | 53.9 % | 46.1 % | 25 / 49 | 534 (468-612) | gateway down 51 %, not heard 25 %, busy 23 % |
| legacy, missing 0.2 | 45.5 % | 46.8 % | 53.2 % | 25 / 50 | 464 (397-545) | gateway down 57 %, not heard 21 %, busy 21 % |
| calling all, missing 0 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |
| calling all, missing 0.1 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |
| calling all, missing 0.2 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |

**calling, region all, fresh list, interference off: the protocol's own numbers**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| defaults (answer 0.3-10 s + 3 s, matrix hearing) | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| gateways hear each other with probability 0.5 | 100.0 % | 100.0 % | 0.0 % | 5 / 16 | 1,000 (999-1,000) | no answer 73 %, not heard 20 %, busy 7 % |
| answer 0.3-20 s + 6 s, timeout 30 s | 100.0 % | 100.0 % | 0.0 % | 3 / 7 | 1,000 (1,000-1,000) | not heard 50 %, no answer 44 %, busy 6 % |
| answer 0.3-20 s + 20 s, timeout 45 s | 100.0 % | 100.0 % | 0.0 % | 4 / 8 | 1,000 (1,000-1,000) | not heard 58 %, no answer 32 %, busy 11 % |
| knock back-off 20 s | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| knock back-off 20 s, 100 attempts | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| clients hear the channel never | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| clients hear the channel 0.5 | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 61 %, not heard 36 %, busy 2 % |
| move 2 s | 100.0 % | 100.0 % | 0.0 % | 3 / 7 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| move 10 s | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| band always judged right | 100.0 % | 100.0 % | 0.0 % | 2 / 6 | 1,000 (1,000-1,000) | no answer 96 %, busy 4 %, collision 0 % |
| knock 1.6 s | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 61 %, not heard 35 %, busy 3 % |

#### What the legacy loss is made of (month list, interference off)

N = 1000:

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, month list | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| + a perfect list (nothing down) | 86.0 % | 87.0 % | 13.0 % | 19 / 43 | 870 (859-884) | not heard 55 %, busy 45 %, propagation 0 % |
| + calls only gateways it reaches | 97.0 % | 97.4 % | 2.6 % | 14 / 34 | 974 (967-979) | busy 85 %, no station open 14 %, propagation 1 % |
| + always judges the band right | 98.0 % | 98.3 % | 1.7 % | 13 / 32 | 983 (977-988) | busy 99 %, propagation 1 % |
| + always hears a busy gateway | 98.0 % | 98.1 % | 1.9 % | 12 / 29 | 982 (975-987) | busy 99 %, propagation 1 % |
| oracle | 100.0 % | 100.0 % | 0.0 % | 7 / 15 | 1,000 (1,000-1,000) | busy 96 %, propagation 4 % |

N = 5000:

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, month list | 22.6 % | 23.6 % | 76.4 % | 28 / 53 | 1,179 (1,072-1,292) | gateway down 45 %, busy 28 %, not heard 27 % |
| + a perfect list (nothing down) | 38.6 % | 39.9 % | 60.1 % | 26 / 51 | 1,996 (1,961-2,025) | not heard 50 %, busy 50 %, propagation 0 % |
| + calls only gateways it reaches | 47.5 % | 48.8 % | 51.2 % | 25 / 50 | 2,437 (2,411-2,475) | busy 88 %, no station open 12 %, propagation 0 % |
| + always judges the band right | 48.8 % | 50.0 % | 50.0 % | 25 / 50 | 2,501 (2,472-2,536) | busy 100 %, propagation 0 % |
| + always hears a busy gateway | 48.5 % | 48.9 % | 51.1 % | 22 / 44 | 2,446 (2,416-2,477) | busy 100 %, propagation 0 % |
| oracle | 80.2 % | 81.6 % | 18.4 % | 20 / 46 | 4,078 (4,048-4,113) | busy 100 %, propagation 0 % |

### 9.7 What decides the difference between legacy and calling

Read from the runs above; each item says which assumption it rests on.

1. **The stale list is the largest single item at N = 1000, and it applies to
   both modes.** A month-old list (43 % of the entries down) takes legacy from
   87.0 % of operators served within 6 h (perfect list) to 60.1 % at N = 1000.
   Calling keeps 100 % there (the live supply is still enough) but loses
   capacity at N = 5000: 58.0 % with the month list against 89.2 % fresh. What
   calling changes is that it never spends 30 s on a dead station: operator time
   lost to down stations is 50 h a run at N = 1000 for legacy month and none
   for calling. Rests on the 43.2 %, which is probably too high (9.2).
2. **Calling picks an idle gateway that answered quickly, which means a well-heard
   one; legacy picks the nearest listed one.** At N = 1000 (fresh list,
   interference off) calling's sessions are shorter (median 128 s, 90th
   percentile 234 s) than legacy's and oracle's (both median 285 s, 90th
   679 s), because the first answer comes from a good link. At N = 5000 the
   median is 285 s in all three: the good gateways are busy and the clients
   take what answers. There the gain is from not calling busy or dead
   gateways: calling delivers 4,457 messages a run against 1,932 for legacy
   and 4,078 for oracle.
3. **Oracle is not an upper bound on throughput in this model.** It uses the
   section 2 choice rule (`weighted_all`: any gateway with a usable link,
   weighted), and it cannot tell that a gateway is busy, so it too loses
   30 s calls (96 % to 100 % of its failed attempts are "busy" with
   interference off). Calling beats it at saturation (4,457 against 4,078),
   probably because a knock is only answered by an idle gateway, so no 30 s is
   spent on a busy one; I did not isolate this. A better oracle rule (the
   `top_k` alternative, or a best-link rule) was not run.
4. **Calls to stations with no matrix cell are a data artefact that inflates
   legacy's loss.** All the "not heard" calls of legacy (28 % to 55 % of its
   failed attempts at N = 1000) are calls to stations with no path data in
   either direction (4,480 of 8,308 calls a run, fresh list, N = 1000: 54 %).
   The model cannot say whether such a station is reachable; it treats it as
   not hearing the client, and a legacy client does call it, since he does
   not know. Giving the client the knowledge of which stations he reaches
   (`known_reach`, step 3 of the decomposition) raises legacy from 87.0 % to 97.4 % at
   N = 1000. Those 10 points are an upper bound of what this artefact explains;
   they are in the same direction in the calibration (93.6 to 99.7).
5. **What is left after perfect knowledge is the choice rule, not the
   knowledge.** With a perfect list, known reach, the band always judged right
   and every busy gateway heard (the last row of the decomposition), legacy
   serves 98 % at N = 1000 but 49 % at N = 5000, against 82 % for oracle and
   89 % for calling. The difference is the distance ranking: everybody calls
   the nearest gateways, which saturate, and the client has no way to see
   that another is free. The 0.5 of the distance noise is a guess, and the
   result depends strongly on it (9.6): at N = 1000 legacy month goes from 34.5 %
   (sigma 0.25) to 60.1 % (0.5) to 82.1 % (1.0). So how much of the gap is
   "legacy" and how much is "operators call the same gateways" cannot be
   separated with this data.
6. **Busy detection and band judgement matter little here.**
   `p_hear_busy` 0, 0.3 and 0.7 change the share served within 6 h by under
   0.5 points (interference off and on); `p_band_knowledge` 0.5 to 1.0
   changes it by about 4 points (58.1 % to 62.4 %, interference off). A client that notices a busy gateway saves the
   30 s but retries by the same rule.
7. **The calling channel does not saturate at these N but gets busy.**
   33 % occupancy of the busiest channel at N = 5000 is the number to watch;
   knocks lost to collision at a gateway are 4 % to 22 % of the failed
   attempts at N = 5000 (and 0.0 % to 0.2 % at N = 1000), so the cost of a
   single calling frequency per band shows up between N = 1000 and 5000.
   With `interference` on the knocks of a client on a calling channel are not
   disturbed by working sessions (by construction), which is the main reason
   for calling's large advantage there.
8. **Protocol numbers move little.** Answer window 10 s or 20 s, knock
   back-off 20 s, `p_clients_hear`, `move_seconds` 2 to 10 s and a 1.6 s
   knock do not change the share served (100 % in all) and move the median
   wait by at most 1 min; gateway-to-gateway hearing of 0.5 instead of the
   matrix raises the median wait from 3 to 5 min (90th percentile 8 to 16 min)
   through more answers overlapping at the client.

### 9.8 Judgement calls and which numbers are assumptions

| item | value | status |
|---|---|---|
| fresh / month down share | 3.4 % / 43.2 % | arithmetic on the data notes; registration list, VARA only (9.2) |
| week down share | 12.9 % | interpolation, not in the data |
| missing from the list | 0 | not derivable; 10 % and 20 % tested: no effect on calling (it serves from every live station), legacy within 6 h 60.1 %, 53.9 %, 46.8 % |
| `p_band_knowledge`, `band_open_p` | 0.7, 0.5 | assumption; 0.5 and 1.0 tested |
| `distance_noise_sigma` | 0.5 | assumption, never calibrated, **large effect** (9.6) |
| distance to the gateway | country centroids (`geo.py`) | assumption |
| `p_hear_busy`, `busy_notice_seconds` | 0.3, 0 | assumption; noticing is free, which favours legacy |
| stations without a matrix cell | not heard | a data gap treated as physics, inflates legacy (9.7 item 4) |
| `knock_seconds` | 0.8 | proposal 40 |
| answer delay | 0.3 to 10 s by SNR (+ jitter up to 3 s, sense 0.3 s) | the range of `answer-results.txt`; the slope with SNR, the jitter reading and the sensing time are mine |
| `move_seconds` | 5 | **assumption**, the proposal gives none (audit 2 s) |
| `knock_timeout_seconds` | 15 | task |
| knock back-off, attempts | 120 s mean, 20 | same as the other modes (task) |
| regions | `all` / `continent` | a continent table in `iso_map.py`; a client picks a region weighted by its listed stations |
| answers | reciprocal links, matrix level of the same cell | assumption |
| gateway half duplex on the calling channel | not modelled | a gateway answering cannot hear another knock; not modelled |
| capture | per session and per knock, `capture_db` 6 | assumption |
| `p_gateways_hear` | matrix; 0.5 only in calibration | gateway-to-gateway links from the same matrix |
| every gateway runs Mercury and the protocol | yes | hypothesis of the whole simulator |

### 9.9 What this section does not show

It does not show that proposal 40 delivers what the rows say: calling's
numbers rest on the answer rule being implemented as modelled, on gateways that
all run it, and on 5 s to move, and none of this has been measured on air. It
does not show how bad today's blind calling is: the one calibration that can
check it (`access_sim.py`) disagrees by 76 %, in the direction of making legacy
look better than that simulator says. It does not separate the knowledge of a
legacy client from the habit of calling the nearest gateway (9.7 item 5). And
N is not a number of anybody.

### 9.10 A random draw: Czech Republic, 15:00 UTC, and the first try

Drawn with `run --random --seed 636842`. Fresh list (3.4 % of stations down), region `all`,
100 runs a cell (seeds 1..100), defaults otherwise. "Licences" is the licence-based demand of
sections 1 to 4 (268 operators, 2 messages each, 24 h); the drills put N operators on the air
with one message each in the first 2 h and stop at 6 h. N is hypothetical.

| demand | interference | first message out, legacy | first message out, calling | delivered per run (median), legacy / calling | wait median, legacy / calling | attempts median, legacy / calling | wasted airtime per run, legacy / calling |
|---|---|---|---|---|---|---|---|
| licences (268) | off | 99.6 % | 100 % | 530 / 534 | 12 / 4 min | 3 / 1 | 11.5 h / 0.3 h |
| licences (268) | on | 99.5 % | 100 % | 529 / 535 | 12 / 4 min | 3 / 1 | 11.5 h / 0.3 h |
| N = 1,000 | off | 71.7 % | 100 % | 720 / 1,000 | 21 / 4 min | 7 / 1 | 78 h / 1.4 h |
| N = 1,000 | on | 51.5 % | 100 % | 516 / 1,000 | 24 / 4 min | 9 / 1 | 64 h / 1.4 h |
| N = 5,000 | off | 23.0 % | 97.5 % | 1,150 / 4,875 | 27 / 13 min | 10 / 4 | 617 h / 6.6 h |
| N = 5,000 | on | 11.6 % | 78.3 % | 585 / 3,918 | 27 / 20 min | 10 / 7 | 386 h / 11.3 h |

Waits are from the operator's first attempt to the end of the session that delivers, for those
served. The first attempt of each operator's first message (counts added in commit 06bace14),
legacy, share of operators:

| demand | interference | got out at once | not heard (path or no data) | load (busy, collision, channel heard busy) | gateway down |
|---|---|---|---|---|---|
| licences | off | 26.6 % | 48.7 % | 20.5 % | 4.2 % |
| N = 1,000 | off | 7.2 % | 43.9 % | 45.0 % | 3.9 % |
| N = 1,000 | on | 4.5 % | 26.5 % | 66.6 % | 2.4 % |
| N = 5,000 | off | 1.8 % | 43.3 % | 50.9 % | 4.0 % |
| N = 5,000 | on | 0.9 % | 23.2 % | 73.7 % | 2.1 % |

Of the legacy first messages that got out, 71 % (licences), 88 % (N = 1,000) and 91 %
(N = 5,000) did so through a gateway other than the first one called. With calling, the first
knock got the message out for 71 % (licences) and 67 % (N = 1,000) of the operators.

Caveats. About half of all legacy calls in this draw (959 of 1,908 per run with the licence
demand) went to stations with no matrix cell towards the Czech Republic; the model counts them
as not heard, so "not heard" mixes propagation with a gap in the data and overstates the
propagation share. Legacy rests on `distance_noise_sigma`, `p_band_knowledge` and
`p_hear_busy`, all assumed (9.6). The interference rows rest on the uncalibrated hypothesis of
section 8, and calling assumes every gateway runs the protocol. Central Europe has many
gateways within reach (312 listed, 295 with any path data), which is why calling serves 97.5 %
at N = 5,000 here against 89.2 % in the Puerto Rico drill.
