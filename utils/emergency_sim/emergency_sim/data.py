"""Loading the three inputs, and the hours_utc parser."""
from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional, Tuple

import pandas as pd

from .iso_map import map_names

DATA_DIR = Path(__file__).resolve().parents[1] / "data"
_RANGE = re.compile(r"^(\d{1,2})-(\d{1,2})$")


def parse_hours(spec: str) -> Tuple[bool, ...]:
    """Winlink OperatingHours -> 24 booleans, one per UTC hour of day.

    "00-23" is every hour, so both ends of a range are inclusive: "08-19"
    is hours 8..19.  A range whose end is before its start wraps past
    midnight ("16-02" = 16..23 and 0..2).  Ranges are comma separated
    ("00-01,14-23").  "09-08" therefore covers all 24 hours.  A malformed
    spec raises ValueError (the caller decides what to do with it).
    """
    if spec is None or (isinstance(spec, float) and pd.isna(spec)):
        raise ValueError("empty hours_utc")
    hours = [False] * 24
    for part in str(spec).strip().split(","):
        m = _RANGE.match(part.strip())
        if not m:
            raise ValueError(f"bad hours_utc {spec!r}")
        a, b = int(m.group(1)), int(m.group(2))
        if a > 23 or b > 23:
            raise ValueError(f"bad hours_utc {spec!r}")
        h = a
        while True:
            hours[h] = True
            if h == b:
                break
            h = (h + 1) % 24
    return tuple(hours)


@dataclass
class Data:
    matrix: pd.DataFrame      # tx_country_iso3, rx_country_iso3, hour_utc, band, median_snr_db, snr_std_db, reliability, spot_count
    channels: pd.DataFrame    # winlink_hf_channels.csv
    amateurs: pd.DataFrame    # amateurs csv + iso3 + active columns
    unmapped_countries: List[str]

    @classmethod
    def load(cls, data_dir: Optional[Path] = None) -> "Data":
        d = Path(data_dir) if data_dir else DATA_DIR
        matrix = pd.read_parquet(
            d / "wspr_country_matrix.parquet",
            columns=["tx_country_iso3", "rx_country_iso3", "hour_utc", "band",
                     "median_snr_db", "snr_std_db", "reliability", "spot_count"])
        channels = pd.read_csv(d / "winlink_hf_channels.csv")
        amateurs = pd.read_csv(d / "amateurs_by_country_2026.csv", encoding="utf-8-sig")
        mapping, missing = map_names(amateurs["pais"])
        amateurs["iso3"] = amateurs["pais"].map(mapping)
        return cls(matrix, channels, amateurs, missing)

    def active_operators(self, iso3: str, cfg, licences: Optional[int] = None) -> Tuple[float, str]:
        """(estimated active operators, where the number came from)."""
        if licences is not None:
            return licences * cfg.active_fraction_of_licences, (
                f"--licences {licences} x {cfg.active_fraction_of_licences}")
        row = self.amateurs[self.amateurs["iso3"] == iso3]
        if row.empty:
            raise CountryDataError(
                f"country {iso3} is not in amateurs_by_country_2026.csv and no "
                f"--licences N was given: its number of operators is unknown")
        return float(row.iloc[0][cfg.active_column]), (
            f"amateurs_by_country_2026.csv column {cfg.active_column}")


class CountryDataError(ValueError):
    pass
