"""Everything about one disaster country that does not change between random
seeds: how many operators, which stations exist, which links have data and
how good they are, and the ranking of (station, band) pairs for each hour."""
from __future__ import annotations

import math
from bisect import bisect_right
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Tuple

import pandas as pd

from .config import Config
from .data import Data, parse_hours
from .rates import RateTable


@dataclass(frozen=True)
class Link:
    median_3k: float      # median SNR of the cell, shifted to Mercury: power offset and 2500 -> 3000 Hz
    std: float
    spots: int
    source: str           # "direct" (tx=C, rx=G) or "reverse" (tx=G, rx=C)
    reliability: float


def p_at_least(threshold: float, mu: float, sd: float) -> float:
    """P(Normal(mu, sd) >= threshold); a step when sd == 0."""
    if sd <= 0:
        return 1.0 if mu >= threshold else 0.0
    return 0.5 * math.erfc((threshold - mu) / (sd * math.sqrt(2.0)))


def connect_probability(link: Link, threshold: float, use_reliability: bool = False) -> float:
    p = p_at_least(threshold, link.median_3k, link.std)
    return p * link.reliability if use_reliability else p


@dataclass
class Tier:
    """Stations that share one (gateway country, band) link, so one score."""
    country: str
    band: str
    link: Link
    p_connect: float
    score: float
    stations: List[int]


@dataclass
class HourPlan:
    tiers: List[Tier]
    cum: List[int]            # cumulative end position of each tier in the ranking
    total: int
    empty_reason: str         # why `tiers` is empty, if it is
    # rule "weighted_all": one entry per station with path data (its best
    # tier), cumulative score as the weight
    w_station: List[int] = field(default_factory=list)
    w_tier: List[Tier] = field(default_factory=list)
    w_cum: List[float] = field(default_factory=list)


class Scenario:
    def __init__(self, country: str, data: Data, cfg: Config,
                 licences: Optional[int] = None, rates: Optional[RateTable] = None):
        self.country = country
        self.cfg = cfg
        self.rates = rates or RateTable.load(cfg.rate_table)
        self.threshold = (cfg.connect_threshold_db if cfg.connect_threshold_db is not None
                          else self.rates.connect_threshold_db)

        if cfg.operators is not None:
            self.active_operators = float(cfg.operators)
            self.demand_source = f"--operators {cfg.operators} (hypothetical; replaces the licence-based estimate)"
            self.n_operators = int(cfg.operators)
        else:
            active, src = data.active_operators(country, cfg, licences)
            self.active_operators = active
            self.demand_source = src
            self.n_operators = int(round(active * cfg.hf_capable_fraction))

        self._data = data       # the access modes read the gateway-to-gateway cells of the matrix
        self._build_stations(data)
        self._build_links(data)
        self._build_plans()
        self._diagnostics()

    @classmethod
    def synthetic(cls, cfg: Config, n_gateways: int, n_clients: int,
                  rates: Optional[RateTable] = None) -> "Scenario":
        """A hand-made scenario for calibration against `utils/access_pool_sim.py`:
        `n_clients` operators of country "CLI", `n_gateways` gateways, each in its
        own country "G<i>", on 20 m, open all day, on frequencies 10 kHz apart.
        Every gateway has a matrix cell (so it can be listed and heard); with
        `cfg.reach_probability` set the engine ignores the cell's level and uses a
        static per-(client, gateway) SNR instead (access modes only)."""
        import pandas as pd
        rows, chans = [], []
        for i in range(n_gateways):
            for h in range(24):
                rows.append(dict(tx_country_iso3="CLI", rx_country_iso3=f"G{i}", hour_utc=h,
                                 band="20m", median_snr_db=0.0, snr_std_db=0.0,
                                 reliability=1.0, spot_count=1000))
            chans.append(dict(ssid_callsign=f"GW{i}", country_iso3=f"G{i}", band="20m",
                              hours_utc="00-23", mode_family="VARA HF", status="GREEN",
                              frequency_hz=14_100_000.0 + 10_000.0 * i))
        matrix = pd.DataFrame(rows, columns=["tx_country_iso3", "rx_country_iso3", "hour_utc", "band",
                                             "median_snr_db", "snr_std_db", "reliability", "spot_count"])
        channels = pd.DataFrame(chans, columns=["ssid_callsign", "country_iso3", "band", "hours_utc",
                                                "mode_family", "status", "frequency_hz"])
        amateurs = pd.DataFrame([dict(pais="CLI", iso3="CLI", activos_est_punto_medio_20pct=n_clients)])
        data = Data(matrix, channels, amateurs, [])
        return cls("CLI", data, cfg.replace(operators=n_clients), rates=rates)

    # -- supply -----------------------------------------------------------
    def _build_stations(self, data: Data) -> None:
        ch = data.channels
        ch = ch[ch["status"].isin(self.cfg.station_status)
                & ch["mode_family"].isin(self.cfg.mode_families)
                & (ch["country_iso3"] != self.country)]
        self.channels_total_listed = int(len(data.channels))
        self.channels_after_filters = int(len(ch))
        self.st_ssid: List[str] = []
        self.st_country: List[str] = []
        # grid-centroid position of each station (NaN when the table has none); only
        # access_mode "legacy" reads it (the client ranks its list by distance)
        self.st_lat: List[float] = []
        self.st_lon: List[float] = []
        self.st_open: List[Dict[str, List[bool]]] = []   # band -> 24 booleans
        # band -> [(frequency_hz, 24 booleans)]; only the interference
        # hypothesis reads it (a channel without a frequency is left out)
        self.st_chan: List[Dict[str, List[Tuple[float, Tuple[bool, ...]]]]] = []
        has_freq = "frequency_hz" in ch.columns
        index: Dict[str, int] = {}
        for row in ch.itertuples(index=False):
            try:
                hrs = parse_hours(row.hours_utc)
            except ValueError:
                continue   # unparseable hours: the channel is not usable
            i = index.get(row.ssid_callsign)
            if i is None:
                i = len(self.st_ssid)
                index[row.ssid_callsign] = i
                self.st_ssid.append(row.ssid_callsign)
                self.st_country.append(row.country_iso3)
                self.st_open.append({})
                self.st_chan.append({})
                self.st_lat.append(float(getattr(row, "lat", float("nan"))))
                self.st_lon.append(float(getattr(row, "lon", float("nan"))))
            cur = self.st_open[i].setdefault(row.band, [False] * 24)
            for h in range(24):
                cur[h] = cur[h] or hrs[h]
            if has_freq and not pd.isna(row.frequency_hz):
                self.st_chan[i].setdefault(row.band, []).append((float(row.frequency_hz), hrs))
        self.n_stations = len(self.st_ssid)

    # -- link -------------------------------------------------------------
    def _build_links(self, data: Data) -> None:
        cfg, C = self.cfg, self.country
        m = data.matrix
        m = m[m["spot_count"] >= cfg.min_spots]
        shift = cfg.power_offset_db + cfg.snr_2500_to_3000_db
        links: Dict[Tuple[str, str, int], Link] = {}
        # reverse first, so that a direct cell overwrites it
        for src, sub in (("reverse", m[m["rx_country_iso3"] == C]),
                         ("direct", m[m["tx_country_iso3"] == C])):
            gcol = "tx_country_iso3" if src == "reverse" else "rx_country_iso3"
            for r in zip(sub[gcol], sub["band"], sub["hour_utc"], sub["median_snr_db"],
                         sub["snr_std_db"], sub["spot_count"], sub["reliability"]):
                links[(r[0], r[1], int(r[2]))] = Link(
                    float(r[3]) + shift, float(r[4]), int(r[5]), src, float(r[6]))
        self.links = links

    def link(self, g: str, band: str, hour: int) -> Optional[Link]:
        return self.links.get((g, band, hour))

    # -- ranking per hour -------------------------------------------------
    def _build_plans(self) -> None:
        cfg = self.cfg
        self.plans: List[HourPlan] = []
        for h in range(24):
            groups: Dict[Tuple[str, str], List[int]] = {}
            any_open = False
            for i in range(self.n_stations):
                for band, hrs in self.st_open[i].items():
                    if hrs[h]:
                        any_open = True
                        if self.link(self.st_country[i], band, h) is not None:
                            groups.setdefault((self.st_country[i], band), []).append(i)
            tiers: List[Tier] = []
            for (g, band), members in groups.items():
                lk = self.links[(g, band, h)]
                p = connect_probability(lk, self.threshold, cfg.use_reliability)
                score = p * self.rates.rate_Bps(lk.median_3k, cfg.rate_model, cfg.rate_interp)
                if score > 0:
                    tiers.append(Tier(g, band, lk, p, score, members))
            tiers.sort(key=lambda t: (-t.score, t.country, t.band))
            cum, tot = [], 0
            for t in tiers:
                tot += len(t.stations)
                cum.append(tot)
            if tiers:
                reason = ""
            elif not any_open:
                reason = "no_station_open"      # no gateway lists a channel open this hour
            elif not groups:
                reason = "no_path_data"         # channels open, but no matrix cell for any
            else:
                reason = "propagation"          # data exists, every link scores zero
            plan = HourPlan(tiers, cum, tot, reason)
            seen = set()
            wsum = 0.0
            for t in tiers:                  # best score first: a station keeps its best band
                for i in t.stations:
                    if i not in seen:
                        seen.add(i)
                        wsum += t.score
                        plan.w_station.append(i)
                        plan.w_tier.append(t)
                        plan.w_cum.append(wsum)
            self.plans.append(plan)

    def pick(self, hour: int, rng) -> Optional[Tuple[int, Tier]]:
        """Choose a gateway.  Rule "weighted_all": any station with path data,
        weight = quality score of its best band.  Rule "top_k": see below.

        Random choice among the best `top_k` (station, band) positions.

        Stations of one tier tie; the best k positions of a tied group are a
        random subset, so a draw is uniform over the tier that holds the
        drawn rank."""
        plan = self.plans[hour]
        if plan.total == 0:
            return None
        if self.cfg.choice_rule == "weighted_all":
            r = rng.random() * plan.w_cum[-1]
            j = min(bisect_right(plan.w_cum, r), len(plan.w_cum) - 1)
            return plan.w_station[j], plan.w_tier[j]
        if self.cfg.top_k_unit == "links":
            t = plan.tiers[rng.randrange(min(self.cfg.top_k, len(plan.tiers)))]
        else:
            k = min(self.cfg.top_k, plan.total)
            r = rng.randrange(k)
            t = plan.tiers[bisect_right(plan.cum, r)]
        return t.stations[rng.randrange(len(t.stations))], t

    # -- what the data takes away -----------------------------------------
    def _diagnostics(self) -> None:
        slots = no_band = no_data = reverse = 0
        st_hours_open = st_hours_data = 0
        stations_with_data = 0
        self.open_station_seconds: Dict[str, float] = {}
        for i in range(self.n_stations):
            g = self.st_country[i]
            had = False
            for h in range(24):
                open_h = data_h = False
                for band, hrs in self.st_open[i].items():
                    if not hrs[h]:
                        continue
                    open_h = True
                    slots += 1
                    lk = self.link(g, band, h)
                    if lk is None:
                        no_data += 1
                    else:
                        data_h = True
                        reverse += lk.source == "reverse"
                st_hours_open += open_h
                st_hours_data += data_h
                had = had or data_h
                if open_h:
                    self.open_station_seconds[g] = self.open_station_seconds.get(g, 0.0) + 3600.0
            stations_with_data += had
        self.supply = {
            "stations_considered": self.n_stations,
            "stations_with_any_path_data": stations_with_data,
            "channel_hours_open": slots,
            "channel_hours_without_path_data": no_data,
            "channel_hours_using_reverse_cell": reverse,
            "share_channel_hours_without_path_data": (no_data / slots) if slots else 0.0,
            "station_hours_open": st_hours_open,
            "station_hours_with_path_data": st_hours_data,
            "share_station_hours_without_path_data":
                ((st_hours_open - st_hours_data) / st_hours_open) if st_hours_open else 0.0,
            "channels_listed": self.channels_total_listed,
            "channels_after_status_family_country_filters": self.channels_after_filters,
        }

    def open_seconds_in_span(self, start_hour: int, hours: int) -> Dict[str, float]:
        """Open station-seconds per gateway country over the simulated span
        (`hours` from `start_hour` UTC).  For 24 h it is the full-day figure."""
        if hours == 24:
            return self.open_station_seconds
        out: Dict[str, float] = {}
        for i in range(self.n_stations):
            for k in range(hours):
                h = (start_hour + k) % 24
                if any(hrs[h] for hrs in self.st_open[i].values()):
                    g = self.st_country[i]
                    out[g] = out.get(g, 0.0) + 3600.0
        return out

    def usable_station_hours(self, p_min: float = 0.5) -> int:
        """Coverage index: station-hours of the day in which the station has
        at least one open band whose link connects with probability >= p_min."""
        n = 0
        for h in range(24):
            seen = set()
            for t in self.plans[h].tiers:
                if t.p_connect >= p_min:
                    seen.update(t.stations)
            n += len(seen)
        return n
