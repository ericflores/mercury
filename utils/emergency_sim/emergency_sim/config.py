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

    def validate(self) -> "Config":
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
