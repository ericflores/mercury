import sys
from pathlib import Path

import pandas as pd
import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from emergency_sim.config import Config  # noqa: E402
from emergency_sim.data import Data  # noqa: E402


@pytest.fixture(scope="session")
def real_data():
    return Data.load()


def make_data(links, stations, active_by_country, unmapped=()):
    """Tiny synthetic inputs.

    links: [(tx, rx, band, median_snr, std, spots)] for all 24 hours
    stations: [(ssid, country, band, hours_utc, family, status[, frequency_hz])]
        (frequency_hz defaults to 14,100,000: only the interference hypothesis reads it)
    active_by_country: {iso3: active operators}
    """
    rows = []
    for tx, rx, band, med, std, spots in links:
        for h in range(24):
            rows.append(dict(tx_country_iso3=tx, rx_country_iso3=rx, hour_utc=h, band=band,
                             median_snr_db=med, snr_std_db=std, reliability=1.0, spot_count=spots))
    matrix = pd.DataFrame(rows, columns=["tx_country_iso3", "rx_country_iso3", "hour_utc", "band",
                                         "median_snr_db", "snr_std_db", "reliability", "spot_count"])
    channels = pd.DataFrame(
        [dict(ssid_callsign=r[0], country_iso3=r[1], band=r[2], hours_utc=r[3], mode_family=r[4],
              status=r[5], frequency_hz=float(r[6]) if len(r) > 6 else 14_100_000.0)
         for r in stations],
        columns=["ssid_callsign", "country_iso3", "band", "hours_utc", "mode_family", "status",
                 "frequency_hz"])
    amateurs = pd.DataFrame(
        [dict(pais=k, iso3=k, activos_est_punto_medio_20pct=v) for k, v in active_by_country.items()])
    return Data(matrix, channels, amateurs, list(unmapped))


def plain_config(**kw):
    """No power offset or 2500->3000 shift, so the matrix SNR is the SNR3k."""
    base = dict(power_offset_db=0.0, snr_2500_to_3000_db=0.0, background_load=0.0,
                messages_per_operator_day=1, message_bytes=1000, hf_capable_fraction=0.25,
                min_spots=50)
    base.update(kw)
    return Config.from_dict(base)
