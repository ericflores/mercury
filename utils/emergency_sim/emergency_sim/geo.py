"""Where the countries are: only for access_mode "legacy", whose client ranks
the gateways of its list by distance.  Approximate country centroids (degrees,
rounded), written by hand for the countries of the demand table, the Winlink
gateway list and PRI; the stations themselves carry the grid-centroid
latitude and longitude of the Winlink listing.  An origin that is not in this
table must be given as `Config.origin_lat_lon`."""
from __future__ import annotations

import math

COUNTRY_LATLON = {
    "USA": (39.8, -98.6), "JPN": (36.2, 138.3), "CHN": (35.9, 104.2), "GBR": (54.0, -2.0),
    "CAN": (56.1, -106.3), "BRA": (-14.2, -51.9), "DEU": (51.2, 10.4), "THA": (15.9, 101.0),
    "IDN": (-0.8, 113.9), "ITA": (41.9, 12.6), "RUS": (61.5, 105.3), "TUR": (39.0, 35.2),
    "ESP": (40.5, -3.7), "TWN": (23.7, 121.0), "KOR": (35.9, 127.8), "IND": (20.6, 79.0),
    "POL": (51.9, 19.1), "FRA": (46.2, 2.2), "AUS": (-25.3, 133.8), "ARG": (-38.4, -63.6),
    "SWE": (60.1, 18.6), "NLD": (52.1, 5.3), "CHL": (-35.7, -71.5), "MYS": (4.2, 102.0),
    "UKR": (48.4, 31.2), "DNK": (56.3, 9.5), "ZAF": (-30.6, 22.9), "NZL": (-40.9, 174.9),
    "NOR": (60.5, 8.5), "CZE": (49.8, 15.5), "AUT": (47.5, 14.6), "PRT": (39.4, -8.2),
    "BEL": (50.5, 4.5), "CHE": (46.8, 8.2), "ROU": (45.9, 25.0), "GRC": (39.1, 21.8),
    "COL": (4.6, -74.3), "FIN": (61.9, 25.7), "SRB": (44.0, 21.0), "IRL": (53.4, -8.2),
    "HUN": (47.2, 19.5), "CUB": (21.5, -77.8), "HRV": (45.1, 15.2), "SVN": (46.2, 15.0),
    "MEX": (23.6, -102.6), "ISR": (31.0, 34.9), "SVK": (48.7, 19.7), "VEN": (6.4, -66.6),
    "BGR": (42.7, 25.5), "ARE": (23.4, 53.8), "URY": (-32.5, -55.8), "LTU": (55.2, 23.9),
    "CRI": (9.7, -83.8), "ECU": (-1.8, -78.2), "PER": (-9.2, -75.0), "EST": (58.6, 25.0),
    "PAN": (8.5, -80.8), "SAU": (23.9, 45.1), "DZA": (28.0, 1.7), "CYP": (35.1, 33.4),
    "LUX": (49.8, 6.1), "MAR": (31.8, -7.1), "KWT": (29.3, 47.5), "MNE": (42.7, 19.4),
    "ISL": (65.0, -19.0), "MDA": (47.4, 28.4), "PRY": (-23.4, -58.4), "SGP": (1.4, 103.8),
    "OMN": (21.5, 55.9), "BOL": (-16.3, -63.6), "BLZ": (17.2, -88.5), "LVA": (56.9, 24.6),
    "EGY": (26.8, 30.8),
    # in the Winlink list or the drill, not in the demand table
    "PRI": (18.2, -66.5), "BIH": (43.9, 17.7), "BRB": (13.2, -59.5), "GRD": (12.1, -61.7),
    "GTM": (15.8, -90.2), "HND": (15.2, -86.2), "NAM": (-23.0, 18.5), "NIC": (12.9, -85.2),
    "PHL": (12.9, 121.8), "TTO": (10.7, -61.2),
}


def haversine_km(lat1, lon1, lat2, lon2):
    """Great-circle distance in km (works on numpy arrays as well as floats)."""
    import numpy as np
    p1, p2 = np.radians(lat1), np.radians(lat2)
    dphi, dl = p2 - p1, np.radians(lon2) - np.radians(lon1)
    a = np.sin(dphi / 2.0) ** 2 + np.cos(p1) * np.cos(p2) * np.sin(dl / 2.0) ** 2
    return 2.0 * 6371.0 * np.arcsin(np.sqrt(np.minimum(1.0, a)))
