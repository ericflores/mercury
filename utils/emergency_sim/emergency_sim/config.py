"""Every tunable number of the model, in one place.

Each field marked PARAM in the task has its default here and is documented as
an assumption.  None of them is a measurement of the situation being modelled
(a disaster): they are inputs, and README.md lists them again with their
reasons.  Load overrides from JSON with ``Config.from_json``.
"""
from __future__ import annotations

import json
from dataclasses import asdict, dataclass, field, fields
from typing import List, Optional

HF_FAMILIES = ["VARA HF", "ARDOP", "PACTOR", "Robust Packet", "WINMOR"]

# --- how stale a client's gateway list is (access_mode "legacy") ------------------
# Derived ONLY from data/SOURCE-winlink-stations.md ("Comparacion con la
# referencia K3JSJ" and the historyHours paragraph).  The arithmetic:
#
#   fresh = a list refreshed within the last 48 h (historyHours = 48 is the
#     API maximum).  325 HF SSIDs are listed at historyHours = 48 against 314
#     at 6 h, so 325 - 314 = 11 of the 325 listed SSIDs are not live (more
#     than 6 h without a report): 11 / 325 = 3.4 % of the list is down.  (The
#     note itself says "9 SSIDs more"; 325 - 314 is 11.  The 11 is used, and
#     the discrepancy is reported in the findings.)
#   month = the K3JSJ list of 11 Nov 2026 (359 VARA HF SSIDs) against the 204
#     VARA HF SSIDs live on 4 Dec (23 days later): if every live SSID is in
#     the old list, 359 - 204 = 155 listed SSIDs are not live: 155 / 359 =
#     43.2 % of the list is down.
#   week = NOT in the data.  Linear interpolation of the down share between
#     fresh (age 2 d) and month (age 23 d) at age 7 d:
#     3.4 % + (43.2 % - 3.4 %) * (7 - 2) / (23 - 2) = 12.9 %.  (An exponential
#     interpolation gives 14.9 %.)  Flagged as an interpolation, not a measurement.
#   missing (live stations absent from the client's list) = 0 for all three:
#     the notes give no way to separate it from "down" (a list with 359
#     entries and 204 live is compatible with any number of new stations
#     missing from it).  A non-zero value is a hypothesis; set
#     `list_missing_fraction` to test one.
#
# What this does not support: the K3JSJ list is a REGISTRATION list (it counts
# stations that did not report in the last 6 h), not a snapshot of stations
# that were live on 11 Nov, so part of the 155 is stations that were never
# live in the 6 h window; the 359 / 204 figures are VARA HF only and are
# applied here to every HF family; the 48 h figure is one pair of calls on
# one day.  The result is an order of magnitude for "how much of an old list
# is dead", nothing finer.
_AGE_FRESH_D, _AGE_WEEK_D, _AGE_MONTH_D = 2.0, 7.0, 23.0
_DOWN_FRESH = (325 - 314) / 325
_DOWN_MONTH = (359 - 204) / 359
_DOWN_WEEK = _DOWN_FRESH + (_DOWN_MONTH - _DOWN_FRESH) * (_AGE_WEEK_D - _AGE_FRESH_D) / (_AGE_MONTH_D - _AGE_FRESH_D)
# list_age -> (fraction of the listed stations that are down, fraction of the
# live stations missing from the list)
LIST_AGES = {"fresh": (_DOWN_FRESH, 0.0), "week": (_DOWN_WEEK, 0.0), "month": (_DOWN_MONTH, 0.0)}

ACCESS_MODES = ("oracle", "legacy", "calling")


@dataclass
class Config:
    # --- 1. demand -------------------------------------------------------
    # Share of the estimated active amateurs who can and do try HF data
    # (station, software, knowledge).  ASSUMPTION; no source in the repo.
    hf_capable_fraction: float = 0.25
    # Only used with --licences N: active operators = N * this.  It is the
    # 20 % column of amateurs_by_country_2026.csv (the mid-point estimate).
    active_fraction_of_licences: float = 0.20
    # Column of amateurs_by_country_2026.csv used as "active operators".
    active_column: str = "activos_est_punto_medio_20pct"
    # Messages each trying operator sends in the 24 h.  ASSUMPTION.
    messages_per_operator_day: float = 2.0
    # Size of one message after compression.  ASSUMPTION.
    message_bytes: int = 1500
    # Optional 24 values: relative arrival rate for each LOCAL hour of day
    # (index 0 = 00:00-01:00 local).  None = uniform over the 24 h.
    arrival_profile_local: Optional[List[float]] = None
    # UTC offset of the disaster country in hours; required with a profile
    # (there is no time-zone table in this tool, on purpose).
    utc_offset_hours: Optional[float] = None
    # Drill / burst mode (all default to "off": the behaviour above).
    # Number of operators taking part; replaces the licence-based estimate
    # (and hf_capable_fraction), so a country missing from the licence table
    # can be run.  HYPOTHETICAL: nobody has measured it for a real event.
    operators: Optional[int] = None
    # All first messages arrive uniformly within the first W hours.  None =
    # spread over the whole simulated span.  Not combined with a profile.
    window_hours: Optional[float] = None

    # --- 2. supply -------------------------------------------------------
    # Which Winlink HF mode families count as a Mercury server.  Default: all
    # of them, i.e. HYPOTHETICAL: every listed gateway channel runs Mercury.
    mode_families: List[str] = field(default_factory=lambda: list(HF_FAMILIES))
    station_status: List[str] = field(default_factory=lambda: ["GREEN", "YELLOW"])
    # Fraction of a gateway's time taken by its normal traffic.  Modelled as
    # an independent chance, at each attempt, that the station is already
    # busy (mean-field; no background session is simulated).  ASSUMPTION.
    background_load: float = 0.3

    # --- 3. link ---------------------------------------------------------
    # Matrix cells with fewer WSPR spots are ignored (noisy).
    min_spots: int = 50
    # Mercury station power relative to the WSPR transmitters of the matrix
    # (100 W vs a typical 2 W beacon = +17 dB).  The matrix carries no
    # transmit power: ASSUMPTION, and the biggest single lever of the model.
    power_offset_db: float = 17.0
    # Matrix SNR is referenced to 2500 Hz, the rate table to 3000 Hz.
    snr_2500_to_3000_db: float = -0.792
    # Lowest SNR3k at which a connection is made.  None = the value in
    # data/mercury_rate_table.json (MFSK 90 % point on AWGN, -11.1 dB).
    connect_threshold_db: Optional[float] = None
    # The matrix's `reliability` column is NOT a documented fraction of time
    # the path is open (README: why).  False = do not multiply by it.
    use_reliability: bool = False

    # --- 4. rate ---------------------------------------------------------
    # "session": overhead = empty session, marginal rate from the 1 kB send
    #            (audit 4.4).  "bulk": same overhead, rate of a long one-way
    #            transfer (audit 4.5), 3 to 5 times faster at high SNR.
    rate_model: str = "session"
    # "step_down": use the row at or below the SNR (conservative);
    # "linear": interpolate between rows.
    rate_interp: str = "step_down"
    rate_table: Optional[str] = None  # path; None = the packaged one

    # --- 5. event simulation --------------------------------------------
    # How a client picks a gateway.  NO DATA in this project says how real
    # operators choose; both rules are assumptions.
    # "weighted_all" (default): any station open this hour that has path data,
    #     drawn at random with weight proportional to its quality score
    #     (connect probability x rate at the median SNR; a station with
    #     several open bands counts with its best band).
    # "top_k": the pessimistic reading of the task, see `top_k` below.
    choice_rule: str = "weighted_all"
    # Rule "top_k": the client picks at random among the best `top_k` (station, band)
    # positions of its ranking.  "stations" is the literal reading: stations
    # that tie on score are interchangeable, so a tier of identical stations
    # holds all the top positions and all the load.  "links" counts distinct
    # (gateway country, band) links instead, which spreads clients over the
    # best k links.  Default is the literal reading.
    top_k: int = 3
    top_k_unit: str = "stations"
    attempt_seconds: float = 30.0
    backoff_mean_seconds: float = 120.0
    max_attempts: int = 20
    # Simulated span in hours (CLI: --duration-hours).
    horizon_hours: int = 24

    # --- 6. interference between callers (OPTIONAL HYPOTHESIS, OFF) ------
    # Calls on one frequency disturb each other and the sessions in progress,
    # which slows messages down.  NO DATA in this project calibrates any of
    # the numbers below: they are assumptions, there to see how large the
    # effect could be, not to predict it.  With `interference` false the
    # simulation is exactly the one without this section.
    interference: bool = False
    # Two transmissions overlap in frequency when their centres are closer
    # than this (Hz).  ASSUMPTION: about one HF data channel.
    channel_bandwidth_hz: float = 2300.0
    # Chance that a client that finds an overlapping frequency occupied hears
    # it (and backs off without transmitting).  ASSUMPTION; sensitivity 0, 0.5, 1.
    p_detect_busy: float = 0.5
    # A call overlapping other calls in time and frequency at its gateway is
    # decoded only if its level exceeds the power sum of the others by this
    # many dB (capture).  ASSUMPTION; sensitivity 3, 6, 10.
    capture_db: float = 6.0
    # A session with no progress for this long fails (its message goes back
    # to the queue).  ASSUMPTION.
    session_abort_seconds: float = 120.0
    # A session whose SINR (dB over noise) is below this makes no progress.
    # None = the connect threshold (the rate table is used down to it, as in
    # the model without interference); the lowest row of the table is -8 dB.
    sinr_floor_db: Optional[float] = None

    # --- 7. how a client reaches a gateway (access_mode; see README, "Access modes") ---
    # "oracle" (default) is the simulator exactly as it was: the client
    # implicitly knows path quality and every live gateway is usable.  It is
    # kept as the reference and the upper bound.  "legacy" is a Winlink user
    # of today (a copy of the gateway list that may be stale, no knowledge of
    # the real link or of who is busy).  "calling" is proposal 40 (one calling
    # frequency per band and region; hypothetical: every live gateway has it).
    access_mode: str = "oracle"

    # -- legacy and calling: stale lists --
    # "fresh" | "week" | "month": see LIST_AGES above for the derivation.
    list_age: str = "fresh"
    # Overrides of the two fractions of list_age (None = the table).  A value
    # of 0 for both is a perfect list.
    list_down_fraction: Optional[float] = None      # live stations removed from service, still in the list
    list_missing_fraction: Optional[float] = None   # live stations absent from the list

    # -- legacy: the choice without knowing the real link --
    # Chance that the client judges the band right: it picks a band that is
    # open for the path at this hour (a band with a station whose connect
    # probability is at least `band_open_p`); otherwise it picks a listed
    # band at random.  ASSUMPTION.
    p_band_knowledge: float = 0.7
    band_open_p: float = 0.5
    # On the chosen band the client takes the listed gateway with the smallest
    # distance x exp(sigma * N(0,1)): closer first, with noise.  sigma 0 is
    # strictly the closest; 0.5 lets a station at 1,000 km rank ahead of one
    # at 600 km about one time in five.  ASSUMPTION, never calibrated.
    distance_noise_sigma: float = 0.5
    # The distance is taken from this point (lat, lon) when set, else from a
    # table of country centroids (geo.py), else from the stations of the country.
    origin_lat_lon: Optional[List[float]] = None
    # Chance that the client notices that a gateway is busy before it calls
    # (used when `interference` is off; with it on the busy detection of the
    # hypothesis is used for transmissions on the air, and this number only for
    # the background load, which is not a transmission in the model).  ASSUMPTION.
    p_hear_busy: float = 0.3
    # Time lost by a client that notices a busy gateway and does not call.  0 =
    # noticing is free: the saving is the whole `attempt_seconds`.  ASSUMPTION,
    # favours legacy.
    busy_notice_seconds: float = 0.0

    # -- calling: proposal 40, first version --
    # "all": one calling frequency per band for every gateway of the run;
    # "continent": one per band per continent of the gateway's country
    # (iso_map.CONTINENT).  A client picks the continent at random, weighted by
    # the number of stations listed open on its band at that hour.
    region: str = "all"
    # Knock with its number: docs/improvements/40-coordinated-access.md, exchange step 1
    # ("the existing 20-symbol shape, 0.8 s").
    knock_seconds: float = 0.8
    # Delay before a gateway answers: 0.3 s at 20 dB rising linearly to
    # answer_max at -12 dB, plus a random pause of up to `answer_jitter`
    # (proposal 40, exchange step 2: "about 0.3 s at 20 dB to 20 s at -12 dB,
    # plus a random pause of up to 3 s"; the range 0.3 to 10 s with the 3 s
    # pause is the one modelled in docs/connection-audit-results/access/answer-results.txt).
    answer_min_seconds: float = 0.3
    answer_max_seconds: float = 10.0
    answer_jitter_seconds: float = 3.0
    # Time a gateway needs to notice that another has started to answer
    # (answer-results.txt: 0.3 s, assumed there).
    answer_sense_seconds: float = 0.3
    # Which gateways hear another gateway's answer (and then stand down).  None
    # (default): the WSPR matrix, as for every other link: gateway j hears
    # gateway i when the cell (country of i, country of j) on that band and hour
    # has a median SNR (same power offset) at or above the connect threshold, in
    # either direction; no cell, not heard (this makes double answers likelier).
    # A number: a fixed probability that two gateways hear each other, drawn once
    # per pair and run, as in utils/access_pool_sim.py (--gg, default 0.5; used for
    # the calibration, where there is no geography).
    p_gateways_hear: Optional[float] = None
    # Probability that a client hears a transmission on the calling frequency
    # and waits for it to end before it knocks (access_pool_sim.py --hear, 0.2).
    p_clients_hear: float = 0.2
    # Retune, both ends, after the CALL: the proposal gives no figure
    # (access_pool_sim.py assumes 2 s).  ASSUMPTION, 5 s.
    move_seconds: float = 5.0
    # A knock not answered by then is lost; the client backs off and knocks again.
    knock_timeout_seconds: float = 15.0
    # Mean back-off after a failed knock; None = backoff_mean_seconds (the
    # same as every other mode).  The proposal's client knocks again after a
    # few seconds, growing to about three minutes.
    knock_backoff_seconds: Optional[float] = None

    # -- legacy and calling, for calibration against utils/access_pool_sim.py --
    # A session carries at most this many queued messages (None = all of them,
    # as in every other mode; access_pool_sim.py sends one).
    max_messages_per_session: Optional[int] = None
    # Synthetic reach: each (client, gateway) pair is reachable with this
    # probability, fixed for the run, at an SNR drawn from `reach_snr_mix`
    # (static, no spread); a client reaches at least one gateway.  Needs
    # `Scenario.synthetic`.  None = the WSPR matrix.
    reach_probability: Optional[float] = None
    reach_snr_mix: List[List[float]] = field(default_factory=lambda: [
        [20.0, 0.15], [10.0, 0.25], [5.0, 0.25], [0.0, 0.20], [-5.0, 0.15]])
    # Legacy only: the client calls only gateways it can reach (a gateway with a
    # matrix cell, or reachable in the synthetic table).  It is the knowledge of a
    # user who has found out which gateways work for him, and a way to take the
    # data gap out of the legacy numbers (a listed gateway the matrix has no cell
    # for is otherwise called and "not heard").  Default off.
    known_reach: bool = False

    def list_fractions(self):
        """(fraction of the list that is down, fraction of live stations missing from it)."""
        d, m = LIST_AGES[self.list_age]
        if self.list_down_fraction is not None:
            d = self.list_down_fraction
        if self.list_missing_fraction is not None:
            m = self.list_missing_fraction
        return d, m

    def validate(self) -> "Config":
        if self.access_mode not in ACCESS_MODES:
            raise ValueError(f"access_mode must be one of {ACCESS_MODES}")
        if self.list_age not in LIST_AGES:
            raise ValueError(f"list_age must be one of {tuple(LIST_AGES)}")
        if self.region not in ("all", "continent"):
            raise ValueError("region must be 'all' or 'continent'")
        for name in ("list_down_fraction", "list_missing_fraction"):
            v = getattr(self, name)
            if v is not None and not 0 <= v < 1:
                raise ValueError(f"{name} must be in [0, 1)")
        for name in ("p_band_knowledge", "band_open_p", "p_hear_busy", "p_clients_hear"):
            if not 0 <= getattr(self, name) <= 1:
                raise ValueError(f"{name} must be in [0, 1]")
        if self.p_gateways_hear is not None and not 0 <= self.p_gateways_hear <= 1:
            raise ValueError("p_gateways_hear must be in [0, 1]")
        for name in ("distance_noise_sigma", "busy_notice_seconds", "answer_min_seconds",
                     "answer_jitter_seconds", "answer_sense_seconds", "move_seconds"):
            if getattr(self, name) < 0:
                raise ValueError(f"{name} must be >= 0")
        if self.knock_seconds <= 0 or self.knock_timeout_seconds <= 0:
            raise ValueError("knock_seconds and knock_timeout_seconds must be > 0")
        if self.answer_max_seconds < self.answer_min_seconds:
            raise ValueError("answer_max_seconds must be >= answer_min_seconds")
        if self.knock_backoff_seconds is not None and self.knock_backoff_seconds <= 0:
            raise ValueError("knock_backoff_seconds must be > 0")
        if self.max_messages_per_session is not None and self.max_messages_per_session < 1:
            raise ValueError("max_messages_per_session must be >= 1")
        if self.origin_lat_lon is not None and len(self.origin_lat_lon) != 2:
            raise ValueError("origin_lat_lon needs [lat, lon]")
        if self.reach_probability is not None:
            if not 0 <= self.reach_probability <= 1:
                raise ValueError("reach_probability must be in [0, 1]")
            if self.access_mode == "oracle":
                raise ValueError("reach_probability needs access_mode legacy or calling")
        if not 0 <= self.background_load < 1:
            raise ValueError("background_load must be in [0, 1)")
        if self.rate_model not in ("session", "bulk"):
            raise ValueError("rate_model must be 'session' or 'bulk'")
        if self.rate_interp not in ("step_down", "linear"):
            raise ValueError("rate_interp must be 'step_down' or 'linear'")
        if self.choice_rule not in ("weighted_all", "top_k"):
            raise ValueError("choice_rule must be 'weighted_all' or 'top_k'")
        if self.top_k_unit not in ("stations", "links"):
            raise ValueError("top_k_unit must be 'stations' or 'links'")
        if self.top_k < 1 or self.max_attempts < 1:
            raise ValueError("top_k and max_attempts must be >= 1")
        if self.arrival_profile_local is not None:
            if len(self.arrival_profile_local) != 24:
                raise ValueError("arrival_profile_local needs 24 values")
            if min(self.arrival_profile_local) < 0 or sum(self.arrival_profile_local) <= 0:
                raise ValueError("arrival_profile_local must be >= 0, not all 0")
            if self.utc_offset_hours is None:
                raise ValueError("arrival_profile_local needs utc_offset_hours")
        if self.horizon_hours < 1:
            raise ValueError("horizon_hours must be >= 1")
        if self.operators is not None and self.operators < 1:
            raise ValueError("operators must be >= 1")
        if self.window_hours is not None:
            if self.window_hours <= 0 or self.window_hours > self.horizon_hours:
                raise ValueError("window_hours must be in (0, horizon_hours]")
            if self.arrival_profile_local is not None:
                raise ValueError("window_hours and arrival_profile_local are exclusive")
        if not 0 <= self.p_detect_busy <= 1:
            raise ValueError("p_detect_busy must be in [0, 1]")
        if self.capture_db < 0:
            raise ValueError("capture_db must be >= 0")
        if self.channel_bandwidth_hz <= 0 or self.session_abort_seconds <= 0:
            raise ValueError("channel_bandwidth_hz and session_abort_seconds must be > 0")
        if self.messages_per_operator_day < 0:
            raise ValueError("messages per operator must be >= 0")
        return self

    def to_dict(self) -> dict:
        return asdict(self)

    @classmethod
    def from_dict(cls, d: dict) -> "Config":
        known = {f.name for f in fields(cls)}
        extra = set(d) - known
        if extra:
            raise ValueError(f"unknown config keys: {sorted(extra)}")
        return cls(**d).validate()

    @classmethod
    def from_json(cls, path: Optional[str]) -> "Config":
        if not path:
            return cls().validate()
        with open(path, encoding="utf-8") as fh:
            return cls.from_dict(json.load(fh))

    def replace(self, **kw) -> "Config":
        d = self.to_dict()
        d.update(kw)
        return Config.from_dict(d)
