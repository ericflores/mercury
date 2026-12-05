# emergency_sim: how many messages could a stricken country pass abroad in 24 hours?

A Python model that estimates how many HF e-mail messages the amateur
operators of a country hit by a disaster could pass, in the next 24 hours,
through Winlink HF gateways in **other** countries, if those links ran the
Mercury modem. One run: a country and a start hour (UTC), 24 simulated hours,
a count of messages delivered.

**This is a queueing model over measured data and stated assumptions. It is
not a prediction.** Several inputs are assumptions with no measurement behind
them (listed below, with their defaults); results change a lot with some of
them (see `docs/EMERGENCY-CAPACITY-SIM-FINDINGS.md`). Mercury is not deployed
on the gateways the model uses: "every listed gateway channel runs Mercury" is
hypothetical.

## Run it

```sh
cd utils/emergency_sim
python3 -m venv .venv && .venv/bin/pip install pandas pyarrow numpy pytest
.venv/bin/python -m emergency_sim run   --country JPN --hour 14 --seed 1
.venv/bin/python -m emergency_sim run   --random --seed 7
.venv/bin/python -m emergency_sim sweep --country JPN --runs 200 --jobs 4
.venv/bin/python -m emergency_sim sweep --random --draws 200 --jobs 4
.venv/bin/python -m emergency_sim coverage          # gateway coverage of the 73 countries (CSV)
# drill / burst mode (hypothetical N; any country, also one missing from the licence table):
.venv/bin/python -m emergency_sim sweep --country PRI --operators 1000 --messages-per-operator 1 \
    --window-hours 2 --duration-hours 6 --hour 14 --runs 200 --jobs 4
.venv/bin/python -m pytest -q                       # a second or two
```

* `--country` is an ISO 3166 alpha-3 code. The operator count comes from
  `data/amateurs_by_country_2026.csv`. For a country that is not in that
  file (for example `PRI`), give `--licences N`; without it the command stops
  with an error that says so. (`--licences N` means `N x 0.20` active
  operators, the 20 % column's rule.) `--operators N` instead sets the number
  of operators taking part directly (no 0.20, no 0.25) and works for any
  country; see "Drill mode" below.
* `--hour` is the start hour UTC (0-23). Without it, `run` and `sweep` pick a
  seeded random hour (per run, in a sweep). `--random` draws the country (from
  the 73 of the demand table) and the hour from the seed.
* `--config file.json` overrides (for the pessimistic rule:
  `{"choice_rule": "top_k", "top_k": 3}`, see `results/configs/rule_top_k.json`) any field of `emergency_sim/config.py`
  (`Config`), which is the one place with every parameter and its default.
  `--out dir` writes `<name>.json` and `<name>.txt`.
* Seeds: a run uses `--seed`; a sweep of N runs uses seeds `seed .. seed+N-1`.
  The same seed gives the same result (tested).
* `python -m emergency_sim sweep` reports the median and the 10th and 90th
  percentiles over the runs; a "random" sweep is over (country, hour) draws.

* Drill mode (all four default to off, and with them off the results are
  exactly those of the 24 h model): `--operators N` operators take part
  (replaces the licence-based estimate; N is an input, not a measurement; not
  with `--random`), `--window-hours W` all first messages arrive uniformly
  within the first W hours (default: spread over the whole run),
  `--messages-per-operator M` (default 2, the `messages_per_operator_day`
  field), `--duration-hours D` simulated span (default 24, the
  `horizon_hours` field; the UTC start hour wraps, utilisation is over the
  simulated span). Not combined with an arrival profile.
  `tools/run_pri_drill.sh` is the Puerto Rico case of the findings document.
* Interference hypothesis (off by default; see "Interference hypothesis"
  below): `"interference": true` in the `--config` JSON.
  `python -m emergency_sim frequencies [--country PRI --operators N --hour 14]`
  counts the station pairs that share overlapping frequencies.
  `tools/run_interference.sh` regenerates the Puerto Rico comparison of
  findings section 8.

Run inside `utils/emergency_sim/` so that `emergency_sim` is importable.
`.venv/` is git-ignored.

## The model in one page

**1. Demand.** Operators who try = estimated active operators of the country
(the `activos_est_punto_medio_20pct` column, i.e. 20 % of licences) x
`hf_capable_fraction` (0.25). Each sends `messages_per_operator_day` (2)
messages of `message_bytes` (1500, compressed). Arrival times: a Poisson
process over the 24 h given the count, i.e. independent uniform times (or
drawn from an optional 24-value local-time profile, which needs
`utc_offset_hours`).

**2. Supply.** The disaster country's own gateways are removed. Every other
station (`ssid_callsign`) with status GREEN or YELLOW is one server: one
session at a time, whatever number of channels it lists. A channel is
reachable only in its `hours_utc` (both ends inclusive, wrap past midnight,
comma lists: `parse_hours` in `data.py`, tested); a station's hours on one
band are the union over its channels on that band. Which mode families count
is `mode_families` (default: all HF families, VARA HF, ARDOP, PACTOR, Robust
Packet, WINMOR): the model **assumes every listed channel had Mercury**.
`background_load` (0.3) is the share of a gateway's time taken by its normal
traffic, modelled as an independent 30 % chance, at each attempt, that the
station is already busy (mean field; no background session is simulated).

**3. Link** (disaster country C, gateway country G, band b, hour h). The cell
(tx=C, rx=G, b, h) of the WSPR matrix; if it is missing or has fewer than
`min_spots` (50) spots, the reverse cell (tx=G, rx=C), counted and flagged;
if both are missing the path does not exist in the model. **That is a data
gap, not physics**: an empty cell means no WSPR spot was measured. The run
output says how much supply this removes (`supply.share_channel_hours_without_path_data`
and `stations_with_any_path_data`). The session SNR is
`Normal(median_snr_db + power_offset_db, snr_std_db)`, shifted by -0.792 dB
from the matrix's 2500 Hz reference to the 3 kHz reference of Mercury's rate
table. `power_offset_db` is **+17 dB by default (a 100 W station against a
typical 2 W WSPR beacon). The matrix carries no transmit power, so this is an
assumption and the biggest single lever of the model.** A connection is made
if the drawn SNR is at least the connect threshold, so the per-attempt
probability is `P(SNR >= threshold)` from that normal; there is no fixed
probability anywhere.

*`reliability` is not used.* `SOURCE-wspr-matrix.md` calls it "fiabilidad media
ponderada (0-1)" and does not say what it measures; it is a mean of a field of
the original IONIS data. In the matrix it is strongly tied to SNR (correlation
0.85 with `median_snr_db`; the mean is 0.04 below -28 dB, 0.33 at -24 to -20 dB, 0.60 at
-20 to -16 dB, 0.85 at -12 to 0 dB), so it looks like a function of the
signal level, not a fraction of time the path is open. Multiplying by it would
count the SNR twice and with an unknown meaning. `use_reliability = true`
switches it on for a sensitivity run.

**4. Mercury's rate against SNR** is read from the repository, not invented:
`data/mercury_rate_table.json`, built by `tools/build_rate_table.py`, every row
citing its file and line. Connect threshold -11.1 dB SNR3k (the 1 kHz MFSK
floor, 90 % on AWGN, `docs/MODES.md`); session time = the empty session's
seconds at that SNR (connect, banner, hang-up: 41.6 s at 20 dB to 185 s at
-8 dB) + bytes / marginal rate (73 B/s at 20 dB down to 3 B/s at -8 dB, from the
audit's 1 kB send), step-down lookup between the rows. `rate_model = "bulk"`
uses the long-transfer rates (3-5 times faster at high SNR) instead. The rows
are protocol-simulator results on steady (non-fading) channels, not air
measurements. Gaps are listed in the JSON (`gaps`) and in the findings
document.

**5. Event simulation.** Event driven, 24 h from the start hour. A client
with queued messages picks a gateway by `choice_rule`. **No data in this
project says how real operators choose a gateway**; both rules are
assumptions, and results are shown for both.

* `weighted_all` (default): any station open this hour that has path data
  (a matrix cell, direct or reverse), drawn at random with weight proportional
  to its quality score = P(connect) at the median SNR x rate at the median SNR.
  A station with several open bands counts once, with its best band. A station
  without path data, or of the disaster country, is never picked.
* `top_k` (the pessimistic option, `top_k` = 3): the client ranks the
  (station, band) pairs open this hour by the same score and picks at random
  among the best `top_k`. Stations that tie (same gateway country and band
  share one link, hence one score) are interchangeable, so three ranks are
  often three stations of one link.

In both rules an attempt costs
`attempt_seconds` (30) whether or not it works. If the station is busy (a
session of ours, or background load) or the draw is below the threshold, the
client retries after an exponential backoff (mean 120 s), possibly on another
station, up to `max_attempts` (20), then every message it has queued is
dropped. On success the same SNR draw is the session SNR (kept across hour
boundaries); the session carries all the operator's queued messages and the
station is busy for `attempt_seconds` + session time from the call. A session
that ends after hour 24 does not count as delivered ("unfinished").
Messages arriving during a session wait for the next one.

**5b. Per operator.** Every run and sweep also reports what each operator
experienced, because the totals hide it. Time is counted from the operator's
first attempt (an attempt starts the moment its first message arrives) to the
end of the session that delivers that message (the session time is included).
Reported: the share of operators whose first message got out within 1, 3, 6,
12 and 24 h (a limit longer than the run equals "ever") and the share for whom
it never did (it was dropped, or still queued, or in a session that ended after
the span); for those who did, the median and 90th percentile of attempts
(failed ones plus the successful one) and of the wait; and the operators with
nothing delivered at all, split by end state (out of attempts, still trying at
the end, session unfinished at the end) and by the cause of their last failed
attempt (the four causes, or "none" if they never failed). In a sweep the
shares are pooled over all operators of all runs (the 10th-90th percentile of
the per-run share is in the JSON) and the median and 90th percentile are over
the pooled operators who got a message out. With one message per operator
"first message never delivered" and "nothing delivered" are the same set.

**6. Output.** Offered, delivered, dropped (out of attempts), unfinished at the
end; delivered per hour (since the start and by UTC hour), per gateway
country and band; gateway utilisation (our busy seconds over open seconds;
background load is not included); failed attempts by cause (`no_station_open`:
no gateway lists a channel open this hour; `no_path_data`: channels open but no
matrix cell; `propagation`: the SNR draw was below the threshold; `busy`), and
the cause of the last failure of the dropped messages.

## Interference hypothesis (optional, off by default, uncalibrated)

`"interference": true` makes calls on the same frequency disturb each other
and the sessions in progress, which slows messages down. **It is a
hypothesis. No data in this project calibrates it; every number below is an
assumption in `Config` (section 6), there to see how large the effect could
be, not to predict it.** With it off (the default) `sim.run` never touches
`emergency_sim/interference.py`, and every result is identical for the same
seed (tests pin it).

1. *Frequency.* A client calling a station transmits on the
   `frequency_hz` of the station's channel on the band it chose (open that
   hour; one picked at random by seed when several). Two transmissions
   overlap in frequency when their centres are closer than
   `channel_bandwidth_hz` (2300), so callers of different gateways that share
   or neighbour a frequency interact. Sessions and calls to a gateway are
   modelled as transmissions of the caller only; the gateway's own
   transmissions are not.
2. *Who is heard where.* An interferer matters at a gateway only if the matrix
   has a **direct** cell (tx = the disaster country, rx = the gateway's
   country) on the interferer's band and hour; its level there is drawn from
   that cell's normal, with the same power offset. No cell, no interference at
   that gateway: this **understates** it (reverse cells are not used for
   interference, and in the PRI case 40 to 48 % of open channel-hours have no cell at all).
   A transmission is always heard, at its own level, by the gateway it is
   addressed to.
3. *Busy detection.* Before calling, a client that finds an overlapping
   frequency occupied (any call or session on the air, no propagation check)
   hears it with probability `p_detect_busy` (0.5; sensitivity 0, 0.5, 1) and
   backs off without transmitting: a failed attempt with cause
   `channel_busy_heard`.
4. *Call collisions.* Calls (`attempt_seconds`, 30 s) that overlap in time and
   frequency at a gateway: a call is decoded only if its level exceeds the
   power sum of the others heard there by `capture_db` (6; sensitivity 3, 6,
   10); otherwise it fails with cause `collision`. A call that fails for any
   other reason (busy station, no propagation) still transmits and disturbs.
   Ongoing sessions do not enter this test (they do disturb other sessions,
   point 5), which understates it.
5. *Sessions in progress.* While interferers (calls, or other sessions) heard
   at the session's gateway overlap it, the session advances at
   1 / T(SINR), T the session time from the rate table at that SINR (the same
   lookup, `step_down`), SINR = own level minus the power sum of the
   interferers and the noise (all levels are dB over noise, so noise is 0 dB).
   With no interferer SINR is the level itself and the session lasts what it
   does without the hypothesis. Below `sinr_floor_db` (default: the connect
   threshold, -11.1 dB, the floor the model already uses; the table's lowest row
   is -8 dB) there is no progress; after `session_abort_seconds` (120)
   without progress the session fails, its message returns to the operator's
   queue and the attempt counts as failed with cause `interference`. Session
   ends are rescheduled each time the set of interferers changes.
6. *Outputs.* The failure causes `channel_busy_heard`, `collision` and
   `interference` appear wherever causes are reported (only when the
   hypothesis is on; with it off the four original causes are unchanged); an
   `interference` block per run (calls transmitted, calls not made,
   collisions, sessions disturbed, sessions aborted). Every run and sweep,
   with the hypothesis on or off, reports `message_transfer`: the mean message
   transfer rate (delivered bytes over the session time of the delivered
   sessions, pooled) and the median and 90th percentile session duration
   (from the end of the 30 s call to the end of the session; sessions that end
   after the horizon are not in it).

Known gaps, all of which make the hypothesis weaker than reality or unknown:
the gateway's transmissions, noise from other users, selective fading, a
second channel of a station in use, partial overlap of two transmissions (the
overlap test is all-or-nothing), the callers' differing power, and any data on
how often co-channel interference happens on Winlink gateways.

## Every assumption and its default

| parameter | default | basis |
|---|---|---|
| `hf_capable_fraction` | 0.25 | assumption, none in the repository |
| `active_column` | `activos_est_punto_medio_20pct` | the task's 20 % column; the CSV's own estimate, 15 % to 25 % of licences |
| `active_fraction_of_licences` | 0.20 | only for `--licences` |
| `messages_per_operator_day` | 2 | assumption |
| `message_bytes` | 1500 | assumption (compressed message) |
| `arrival_profile_local`, `utc_offset_hours` | none (uniform) | optional |
| `mode_families` | all HF families | hypothetical: every channel runs Mercury |
| `station_status` | GREEN, YELLOW | the task; RED = more than 4 h without a report |
| `background_load` | 0.3 | assumption; mean-field |
| `min_spots` | 50 | the task |
| `power_offset_db` | +17 | assumption (100 W vs 2 W) |
| `snr_2500_to_3000_db` | -0.792 | arithmetic: 10 log10(2500/3000) |
| `connect_threshold_db` | -11.1 (from the rate table) | `docs/MODES.md` MFSK 90 % AWGN |
| `use_reliability` | false | meaning undocumented, correlated with SNR |
| `rate_model`, `rate_interp` | `session`, `step_down` | conservative choices |
| `choice_rule` | `weighted_all` | owner's decision; no data on how operators choose. `top_k` is the pessimistic alternative |
| `top_k`, `top_k_unit` | 3, `stations` | only for `choice_rule = top_k`; the task's rule |
| `attempt_seconds` | 30 | the task |
| `backoff_mean_seconds` | 120 | the task |
| `max_attempts` | 20 | the task |
| `operators` | none (licence-based) | drill mode: hypothetical N, set by the user |
| `window_hours` | none (whole run) | drill mode: hypothetical |
| `horizon_hours` | 24 | `--duration-hours` |
| `interference` | false | HYPOTHESIS, off; the five below apply only when on |
| `channel_bandwidth_hz` | 2300 | assumption: about one HF data channel |
| `p_detect_busy` | 0.5 | assumption; sensitivity 0, 0.5, 1 |
| `capture_db` | 6 | assumption; sensitivity 3, 6, 10 |
| `session_abort_seconds` | 120 | assumption |
| `sinr_floor_db` | none (connect threshold, -11.1) | judgement call, see above |

## Access modes (optional, off by default, HYPOTHETICAL)

`access_mode` (`--access-mode`) chooses how a client finds a gateway:

| mode | what it models |
|---|---|
| `oracle` (default) | the simulator as it was: the client knows the live link to every gateway and who is busy. Reference and upper bound. Every result of sections 1 to 8 is unchanged (pinned by `tests/test_access.py`) |
| `legacy` | Winlink as a user lives it: his own gateway list, possibly stale (`list_age`); he judges the band (`p_band_knowledge`), then takes the closest listed gateway with noise (`distance_noise_sigma`), not the best link. He notices a busy gateway only by hearing it; otherwise he calls and loses `attempt_seconds`. Calls to a gateway that is down, or does not hear him, cost the same |
| `calling` | proposal 40, first version: one calling frequency per band per `region` (`all` or `continent`); idle gateways listen only there; the client knocks (`knock_seconds` 0.8 s), every idle gateway that hears it answers after a delay set by quality (0.3 to 10 s plus jitter), the first answer wins and the others stand down, then client and gateway move to the working frequency (`move_seconds`) and run the normal session. No answer in `knock_timeout_seconds`: back off, retry |

`list_age` (`fresh`, `week`, `month`) maps to the share of listed stations that
are down and the share of live stations missing from the list; the arithmetic is in
`config.py` (`LIST_AGES`) and in findings section 9. It applies to **both** modes
(a down station serves nobody), so compare the modes at equal `list_age`.
`legacy_perfect` in the runs (both fractions 0) isolates what the knowledge costs.
The same seed draws the same down and missing sets in every mode, and the same arrivals.

Calibration against `utils/access_pool_sim.py`: `--synthetic-gateways G --operators C --reach P`
builds a made-up scenario (G gateways, C clients, each reaches each gateway with
probability P). Runs: `sh tools/run_access.sh [calibration|main|sens|all]`
(`results/access/`, not tracked; tables by `tools/access_tables.py`).

Assumptions of the new modes (none measured): `p_band_knowledge` 0.7,
`band_open_p` 0.5, `distance_noise_sigma` 0.5, `p_hear_busy` 0.3,
`busy_notice_seconds` 0, `move_seconds` 5 (the proposal gives none; the audit
uses 2 s), `answer_jitter_seconds` 3, `answer_sense_seconds` 0.3,
`knock_timeout_seconds` 15, `p_clients_hear` 0.2 (calibration only),
`list_missing_fraction` 0 (not derivable from the data).

## Data sources and licences (from the SOURCE files in `data/`)

* `wspr_country_matrix.parquet`: built from the IONIS-AI Propagation Dataset
  Collection v1.0, set `wspr-signatures`
  (<https://sourceforge.net/projects/ionis-ai/files/v1.0/propagation/wspr-signatures/>),
  WSPR spots 2008-2026 collapsed to country x country x UTC hour x band
  (weighted medians). **Licence CC BY 4.0, credit Greg Beam KI7MT /
  IONIS-AI.** Limits (SOURCE-wspr-matrix.md): an empty cell is not "no path";
  USA to USA is 43 % of all spots; all solar cycles and seasons are mixed in
  one value; a large country is one point; the SNR is a weighted median of
  monthly medians, not a per-spot measurement; WSPR decodes exist only when
  the signal was decoded, so a cell describes the times the path was open
  (this makes the matrix optimistic about a path that is rarely open).
* `winlink_hf_channels.csv`, `winlink_hf_stations.csv`: a snapshot of the live
  Winlink gateway status (HF, PUBLIC service code only) taken
  2026-12-04 23:08:52 UTC from the Winlink API (`api.winlink.org`, the key
  published for Pat). 1,555 channels, 314 stations, 40 countries. Country is
  derived from the Maidenhead grid, not declared. It is a snapshot: stations
  come and go in hours. The listing is of PUBLIC channels only; the gateways
  that already run Mercury are listed under service code `MERCURY`
  (`docs/WINLINK.md`) and are not in it, so the model's supply is the
  VARA/ARDOP/PACTOR gateways, treated as if they ran Mercury.
* `amateurs_by_country_2026.csv`: 73 countries with licence counts and
  estimated active operators (15 %, 20 %, 25 % of licences). Spanish names;
  `emergency_sim/iso_map.py` maps them to ISO3 by a hand-written table (all 73
  map; a test guards it). Some licence counts are approximate (`nota_licencias`).
* `mercury_rate_table.json`: from this repository's `docs/`, see above.

## Layout

`emergency_sim/` the package (`config.py`, `data.py`, `iso_map.py`, `rates.py`,
`scenario.py`, `sim.py`, `report.py`, `cli.py`); `data/` the inputs and the rate
table; `tools/build_rate_table.py` (regenerates the table from `docs/` and
asserts that it agrees with the printed tables) and `tools/run_results.sh`
(regenerates `results/`) and `tools/run_pri_drill.sh` (`results/pri_drill/`) and
`tools/run_interference.sh` (`results/interference/`, tables by
`tools/interference_tables.py`); `emergency_sim/interference.py` (the
hypothesis); `emergency_sim/access.py` (legacy and calling), `geo.py`, `tools/run_access.sh`
(`results/access/`, tables by `tools/access_tables.py`); `tests/`; `results/` (default rule) and
`results/top_k/` (pessimistic rule).

Results, sensitivity and the list of judgement calls:
`docs/EMERGENCY-CAPACITY-SIM-FINDINGS.md`.
