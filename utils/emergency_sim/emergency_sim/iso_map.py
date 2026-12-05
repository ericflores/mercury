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
