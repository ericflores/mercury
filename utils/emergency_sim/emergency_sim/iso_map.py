"""Hand-written mapping from the Spanish country names of
data/amateurs_by_country_2026.csv to ISO 3166 alpha-3, the key of the WSPR
matrix and of the Winlink channel list.  No name-matching library, no
guessing: a name that is not in this table is reported, not mapped."""
from __future__ import annotations

SPANISH_TO_ISO3 = {
    "Estados Unidos": "USA", "Japón": "JPN", "China": "CHN",
    "Reino Unido": "GBR", "Canadá": "CAN", "Brasil": "BRA",
    "Alemania": "DEU", "Tailandia": "THA", "Indonesia": "IDN",
    "Italia": "ITA", "Rusia": "RUS", "Turquía": "TUR", "España": "ESP",
    "Taiwán": "TWN", "Corea del Sur": "KOR", "India": "IND",
    "Polonia": "POL", "Francia": "FRA", "Australia": "AUS",
    "Argentina": "ARG", "Suecia": "SWE", "Países Bajos": "NLD",
    "Chile": "CHL", "Malasia": "MYS", "Ucrania": "UKR", "Dinamarca": "DNK",
    "Sudáfrica": "ZAF", "Nueva Zelanda": "NZL", "Noruega": "NOR",
    "República Checa": "CZE", "Austria": "AUT", "Portugal": "PRT",
    "Bélgica": "BEL", "Suiza": "CHE", "Rumania": "ROU", "Grecia": "GRC",
    "Colombia": "COL", "Finlandia": "FIN", "Serbia": "SRB",
    "Irlanda": "IRL", "Hungría": "HUN", "Cuba": "CUB", "Croacia": "HRV",
    "Eslovenia": "SVN", "México": "MEX", "Israel": "ISR",
    "Eslovaquia": "SVK", "Venezuela": "VEN", "Bulgaria": "BGR",
    "Emiratos Árabes Unidos": "ARE", "Uruguay": "URY", "Lituania": "LTU",
    "Costa Rica": "CRI", "Ecuador": "ECU", "Perú": "PER", "Estonia": "EST",
    "Panamá": "PAN", "Arabia Saudita": "SAU", "Argelia": "DZA",
    "Chipre": "CYP", "Luxemburgo": "LUX", "Marruecos": "MAR",
    "Kuwait": "KWT", "Montenegro": "MNE", "Islandia": "ISL",
    "Moldavia": "MDA", "Paraguay": "PRY", "Singapur": "SGP", "Omán": "OMN",
    "Bolivia": "BOL", "Belice": "BLZ", "Letonia": "LVA", "Egipto": "EGY",
}


def map_names(names):
    """Return (mapping name -> iso3, list of names that have no entry)."""
    ok, missing = {}, []
    for n in names:
        key = str(n).strip()
        if key in SPANISH_TO_ISO3:
            ok[n] = SPANISH_TO_ISO3[key]
        else:
            missing.append(n)
    return ok, missing


# ---- continents (access_mode "calling", region "continent") -----------------------
# Explicit ISO3 -> continent for every country of the demand table (73) and of the
# Winlink gateway list (40), 83 codes in all.  A judgement call, not a data field:
# Central America and the Caribbean are "NA"; the Middle East, Turkey, Cyprus,
# Russia (the one listed Russian station is at 78 E) and the Caucasus side of
# Eurasia are "AS"; "EU" is Europe west of the Urals.  A test checks that every
# country in the data is here.
CONTINENT = {
    # North America, Central America, Caribbean
    "USA": "NA", "CAN": "NA", "MEX": "NA", "CUB": "NA", "CRI": "NA", "PAN": "NA", "BLZ": "NA",
    "GTM": "NA", "HND": "NA", "NIC": "NA", "BRB": "NA", "GRD": "NA", "TTO": "NA", "PRI": "NA",
    # South America
    "BRA": "SA", "ARG": "SA", "CHL": "SA", "COL": "SA", "VEN": "SA", "URY": "SA", "ECU": "SA",
    "PER": "SA", "PRY": "SA", "BOL": "SA",
    # Europe
    "GBR": "EU", "DEU": "EU", "ITA": "EU", "ESP": "EU", "POL": "EU", "FRA": "EU", "SWE": "EU",
    "NLD": "EU", "UKR": "EU", "DNK": "EU", "NOR": "EU", "CZE": "EU", "AUT": "EU", "PRT": "EU",
    "BEL": "EU", "CHE": "EU", "ROU": "EU", "GRC": "EU", "FIN": "EU", "SRB": "EU", "IRL": "EU",
    "HUN": "EU", "HRV": "EU", "SVN": "EU", "SVK": "EU", "BGR": "EU", "LTU": "EU", "EST": "EU",
    "LUX": "EU", "MNE": "EU", "ISL": "EU", "MDA": "EU", "LVA": "EU", "BIH": "EU",
    # Asia (with the Middle East, Turkey, Cyprus and Russia)
    "JPN": "AS", "CHN": "AS", "THA": "AS", "IDN": "AS", "RUS": "AS", "TUR": "AS", "TWN": "AS",
    "KOR": "AS", "IND": "AS", "MYS": "AS", "ISR": "AS", "ARE": "AS", "SAU": "AS", "CYP": "AS",
    "KWT": "AS", "SGP": "AS", "OMN": "AS", "PHL": "AS",
    # Africa
    "ZAF": "AF", "DZA": "AF", "MAR": "AF", "EGY": "AF", "NAM": "AF",
    # Oceania
    "AUS": "OC", "NZL": "OC",
}
