# Estaciones activas en WSPR — listado por indicativo y grid locator

Lista de radioaficionados (y balizas) activos en modos digitales WSPR / FST4W,
con su grid locator Maidenhead, país y ciudad aproximada. WSPR se usa aquí
como **proxy** de actividad en modos digitales: no es una lista de estaciones
de QSO (FT8/FT4/JS8 no están incluidos) y los datos crudos contienen ruido
considerable — véase «Calidad de los datos» abajo antes de usar la lista.

## Ventana y snapshot

| | |
|---|---|
| Ventana de actividad | **2026-11-04 23:18:00 UTC → 2026-12-04 23:18:00 UTC** (30 días) |
| Snapshot (hora de la consulta) | **2026-12-04 23:20:47 UTC** |
| Definición de «activo» | Un indicativo transmitió (TX) o reportó (RX) **al menos 1 spot WSPR** en la ventana de 30 días. Un mismo indicativo puede estar en ambas listas. |

## Fuente y licencia

- **Fuente:** [wspr.live](https://wspr.live/) — base ClickHouse pública con
  todos los spots de wsprnet.org. Interfaz HTTP SQL sin autenticación, solo
  lectura: `https://db1.wspr.live/` (también `http://db1.wspr.live:80/`).
  Tabla `wspr.rx`. Los spots originales son de
  [wsprnet.org](https://www.wsprnet.org/) (comunidad WSPR, K1JT).
- **Licencia de los datos:** los spots de wsprnet.org son de acceso público;
  este listado derivado se publica sin restricción adicional. La licencia
  formal de wspr.live no se declara en su web; úsese con atribución a
  wspr.live / wsprnet.org.
- **Escala de la base en el snapshot:** 13.201.942.834 filas en total;
  `max(time)` = 2026-12-04 23:18:00 UTC. En la ventana: **223.299.498 spots**
  (conteo exacto por banda/modo; el agregado por indicativo/grid dio
  223.291.667 por spots que llegaron entre consultas, diferencia <0,01 %).

## Consultas exactas (agregadas, GROUP BY — no se descargaron spots individuales)

TX (`query_tx.sql`):

```sql
SELECT tx_sign, tx_loc, any(tx_lat) AS lat, any(tx_lon) AS lon,
  count() AS spot_count, min(time) AS first_seen_utc, max(time) AS last_seen_utc,
  groupUniqArray(band) AS bands_arr, groupUniqArray(code) AS codes_arr
FROM wspr.rx
WHERE time >= '2026-11-04 23:18:00' AND time <= '2026-12-04 23:18:00'
GROUP BY tx_sign, tx_loc
FORMAT CSVWithNames
```

RX (`query_rx.sql`): idéntica, con `rx_sign, rx_loc, any(rx_lat), any(rx_lon)`.

Esquema real de `wspr.rx` verificado con `DESCRIBE TABLE` (véase
`schema.txt`): `id UInt64, time DateTime, band Int16, rx_sign, rx_lat,
rx_lon, rx_loc, tx_sign, tx_lat, tx_lon, tx_loc, distance UInt16, azimuth,
rx_azimuth, frequency UInt64, power Int8, snr Int8, drift Int8, version,
code Int8`. **No hay columna de modo explícita**: `code` es el indicador de
modo (véase «Modos» abajo). `band` es el primer dígito de la frecuencia
(−1 LF, 0 MF, 1 = 160 m, … según la documentación de wspr.live); los
valores anómalos se mapearon aparte (véase `build.py`).

## Archivos

| Archivo | Contenido |
|---|---|
| `wspr_active_tx.csv` (35 MB) / `.parquet` (4,6 MB) | **142.008 filas** — una por indicativo+grid TX. 115.314 indicativos distintos, 38.306 grids distintos, 223.291.667 spots. |
| `wspr_active_tx_credible.csv` (3,5 MB) / `.parquet` (0,6 MB) | **14.126 filas** — subconjunto creíble de TX (véase abajo). 5.660 indicativos distintos. **Este es el archivo recomendado para uso práctico.** |
| `wspr_active_rx.csv` (1,8 MB) / `.parquet` (0,35 MB) | **7.152 filas** — una por indicativo+grid RX. 5.974 indicativos distintos, 5.371 grids distintos. |
| `summary.json` | Todos los conteos de este README en formato máquina. |
| `build.py` | Script de enriquecimiento (país/ciudad, band labels, flags, credible) y generación de `summary.json`. |
| `query_tx.sql`, `query_rx.sql` | Consultas agregadas exactas. |
| `raw_tx_30d.csv` (13 MB), `raw_rx_30d.csv` (0,7 MB) | Agregados crudos tal como los devolvió wspr.live (antes del enriquecimiento). |
| `band_spots_30d.tsv`, `code_spots_30d.tsv` | Conteos verdaderos por banda y por código de modo (consultas GROUP BY dedicadas). |
| `schema.txt` | Esquema de `wspr.rx`. |

Columnas (TX y RX, salvo indicación): `callsign`, `callsign_flag`
(`non-standard` si el indicativo no tiene forma de indicativo ITU de
aficionado — véase abajo — o vacío), `grid_square` (verbatim, 4 o 6
caracteres según lo reportado), `grid_4`, `lat`, `lon` (centroide del grid),
`country_iso3`, `country_name`, `country_source` (`polygon` =
point-in-polygon Natural Earth 50 m; `nearest-place<=150km` = fallback al
país del lugar poblado más cercano; vacío si no se pudo determinar),
`city` (lugar poblado más cercano, Natural Earth 10 m), `state_province`,
`city_distance_km`, `city_population`, `city_note`, `bands` (lista `;`),
`modes` (lista `;`), `spot_count`, `first_seen_utc`, `last_seen_utc`,
`n_grids_distintos` (nº de grids distintos en que apareció el indicativo
en 30 días; la fila principal es la de más spots).

## Cómo se derivaron país y ciudad

Reutilizado de los proyectos hermanos (matriz HF WSPR y listado Winlink HF):

- **País:** centroide del grid Maidenhead → point-in-polygon sobre
  Natural Earth 50 m (ISO 3166 alpha-3). Grids sobre océano o sin país:
  país en blanco (`unknown`), **sin adivinar por prefijo**. Fallback: si el
  lugar poblado más cercano está a ≤150 km, se toma su país y se marca
  `country_source = nearest-place<=150km`.
- **Ciudad:** lugar poblado más cercano al centroide (Natural Earth 10 m,
  distancia haversine). Es **aproximada**: el grid de 4 caracteres cubre
  ~100×200 km y la mediana de `city_distance_km` en TX es 382,6 km
  (media 643,3 km; máx. 3.801,6 km; 88.133 filas a >200 km del lugar
  poblado más cercano) porque la mayoría de los grids TX caen sobre océano
  o zonas polares. Para grids en tierra habitada la ciudad suele ser
  razonable; para grids oceánicos es solo «la ciudad más cercana» y no
  debe leerse como ubicación real.

Si un indicativo aparece en varios grids en 30 días, hay **una fila por
indicativo+grid** (no se colapsan), con el grid principal (más spots)
primero y `n_grids_distintos`. Un indicativo con muchos grids es típicamente
una **baliza móvil** (globo pico) o un portable.

## Conteos

### Transmisores (TX)

- Indicativos distintos: **115.314**; filas indicativo+grid: 142.008.
- Spots totales: 223.291.667.
- Por banda (spots verdaderos / TX distintos): **40 m 70.012.798 / 22.371**;
  20 m 57.768.086 / 54.472; 30 m 29.899.788 / 9.883; 80 m 20.864.826 /
  7.451; 15 m 11.553.505 / 7.747; 17 m 11.415.498 / 10.421; 630 m
  5.327.391 / 1.450; 10 m 5.457.017 / 7.138; 160 m 3.671.751 / 2.031;
  60 m 3.424.333 / 1.729; 12 m 3.195.182 / 4.141; 2200 m 209.477 / 928;
  6 m 217.106 / 578; 2 m 124.939 / 1.688; 13,56 MHz ISM 106.329 / 614;
  40,68 MHz ISM 43.543 / 17; 23 cm 4.940 / 47. (Bandas fuera de aficionado
  y valores anómalos — 9,7 MHz, 27 MHz CB, 4 m, 70 cm, 13 cm — se
  conservaron y se etiquetaron como tales; son pocas filas.)
- Por modo (spots verdaderos / TX distintos): **WSPR-2 216.540.433 /
  113.426**; FST4W-120 6.641.195 / 1.191; WSPR-15 37.147 / 306;
  FST4W-300 35.838 / 800; FST4W-1800 880 / 125; desconocido (code −1)
  44.005 / 742. Código de modo verificado contra las definiciones de
  WSPRdaemon y la documentación de wspr.live: 1 = WSPR-2, 2 = WSPR-15,
  3 = FST4W-120, 4 = FST4W-300, 6 = FST4W-900, 8 = FST4W-1800, −1 =
  desconocido. La semántica de `code` cambió a lo largo del tiempo; el
  mapeo usado coincide con los datos observados (code 1 = 97 % de los spots).

### Receptores (RX)

- Indicativos distintos: **5.974**; filas: 7.152.
- Indicativos en ambas listas (TX y RX): **3.197**.
- Top países RX: USA 2.173, DEU 665, GBR 585, AUS 315, NLD 228, FRA 195,
  CAN 194, ITA 180, ESP 116, RUS 108.

### Top países — lista creíble (recomendada)

Sobre `wspr_active_tx_credible.csv` (5.660 indicativos): **USA 1.988**,
GBR 624, DEU 510, AUS 234, NLD 203, CAN 189, FRA 154, ITA 147, RUS 111,
ESP 98.

Sobre la lista TX completa (115.314, sin filtrar — **no usar como ranking
real**, véase «Calidad»): ATA (Antártida) 9.931, USA 6.311, RUS 4.356,
CAN 4.198, GRL 1.869, BRA 1.710, CHN 1.419, AUS 1.316, GBR 1.162,
DEU 912. La Antártida en primer lugar es un artefacto del ruido descrito
abajo, no estaciones reales.

## Calidad de los datos — léase antes de usar la lista

El número crudo (115.314 TX) **no** es el número de radioaficionados
activos. La inmensa mayoría del ruido viene de tres fuentes:

1. **Tramas de telemetría de globos pico (56.466 indicativos, 69.223
   filas, solo 2,9 M de spots, 1,3 % del total).** Los trackers de globos
   usan a propósito indicativos «inválidos» para colar telemetría
   (altitud, voltaje, temperatura, caracteres extra del grid) en los
   campos de indicativo/grid/potencia de WSPR: un paquete estándar con el
   indicativo real del operador seguido de un paquete «0» o «Q» con los
   datos codificados. Ningún indicativo asignado por la UIT empieza por
   `0` o `Q`, y el bloque `1AA–1ZZ` tampoco está asignado (salvo `1A`,
   Soberana Orden de Malta). WSPRnet ofrece incluso una casilla «Exclude
   Special Callsigns» para excluir los que empiezan por Q y 0, «típicamente
   usados para telemetría de globos». Por eso `callsign_flag =
   non-standard` marca los que empiezan por `0`, por `Q`, o por `1`
   seguido de letra distinta de A/S/B (se permite `1A`, `1S` y `1B` por
   uso real). Ejemplos: `000AAA`, `018LKI`, `0D8JBD`, `107ADJ`
   (44.540 spots — un globo real, no un operador), `QF6TEY`. El grid de
   estas tramas **no es una ubicación**: es carga codificada, por eso
   aparecen «estaciones» en la Antártida (9.931 indicativos «ATA») o en
   medio del océano. Los globos también transmiten bajo su indicativo
   real de aficionado (p. ej. `AG6NS` en 437 grids distintos en 30 días),
   así que incluso el subconjunto creíble contiene globos.
2. **Decodificaciones falsas.** WSPR tiene una tasa conocida de falsos
   positivos (~0,1 % de los spots, según análisis de la comunidad sobre
   octubre de 2021). Un falso decode produce un indicativo y un grid
   aleatorios; por azar, muchos pasan el filtro de formato. Por eso el
   formato válido **no** prueba una estación real. Señales de falso
   decode: 1 solo spot (73.639 filas TX, el 52 %), grid oceánico/polar,
   país desconocido (65.456 indicativos, 57 %).
3. **Estaciones reales de baja actividad.** Un indicativo real que
   transmitió 1–2 veces en 30 días es indistinguible de un falso decode
   en estos datos.

**Subconjunto creíble** (`wspr_active_tx_credible.csv`): formato estándar
**y** `spot_count >= 10` → 5.660 indicativos / 14.126 filas. Es el orden
de magnitud correcto para la red WSPR real (unos pocos miles de
transmisores activos al mes; en 24 h había 6.050 TX distintos, de los
cuales 2.392 no estándar). Umbrales alternativos en la lista completa:
≥10 spots = 30.186 indicativos; ≥100 spots = 4.892 indicativos. Las
estaciones de alto volumen (≥1.000 spots por fila) son estándar en un
99,4 % (2.856 de 2.872 indicativos), lo que confirma que el filtro
separa bien lo real de lo espurio.

## Comprobaciones manuales

- **USA — W8GPS, grid EM79, Richmond (USA).** 3.008.220 spots, bandas de
  2200 m a 10 m, modos FST4W-120/300 + WSPR-2. ✓
- **USA — WW0WWV, grid DN70MQ, Fort Collins (USA).** 8.135.173 spots
  (baliza WWV). ✓ (Dos filas extra de 1 spot en DN71 y DK63 son falsos
  decodes del mismo indicativo.)
- **USA — K1JT, grid FN20, Trenton (USA).** 40 m, 2 spots. ✓
- **Europa — DL2NL, grid JO31, Essen (DEU).** 40 m/30 m, WSPR-2, 42.196
  spots. Como RX: DL2NL/1, JO31, Essen, 42.196 spots. ✓
- **Europa — receptores DEU:** DK6UG JN49CM Mannheim 1.278.738 spots,
  DL4ZBE, DK8FT, DJ6DK, DL0PF. ✓
- **Puerto Rico / Caribe.** No hay TX creíble en el grid FK68 (San Juan)
  en 30 días: la única fila FK68 es `OI9UUW`, 1 spot, 2026-11-13
  (casi seguro falso decode). La única TX creíble de Puerto Rico es
  **NP4E, grid FK78AJ (este de PR), 700 spots, última vez 2026-11-21
  16:14 UTC** — su centroide cae en aguas de PR al este de la isla, así
  que la ciudad listada (San Juan) es un artefacto de «lugar más
  cercano». Tampoco hay RX en FK68 en 30 días; receptores en PR:
  **WP3NN FK67MX (Mayagüez, 2.015 spots)** y NP4E FK78AJ (301 spots).
  En FK77/FK78 (Islas Vírgenes) hay 37 filas TX, 34 de ellas
  no estándar (el cluster sistemático `1D3HIT`, `1K3OXY`, `1O2QWJ`…,
  tramas de telemetría / falsos decodes de un receptor de la zona).

## Limitaciones del proxy (resumen)

- Solo WSPR y FST4W (baliza): **no** FT8/FT4/JS8/Packet ni QSO. Un
  indicativo activo en FT8 pero no en WSPR no aparece aquí, y viceversa.
- Incluye globos pico y balizas automáticas (p. ej. WWV), no solo
  operadores con estación.
- Spots falsos/duplicados posibles en el crudo de wspr.live; el filtro
  creíble mitiga pero no elimina el problema.
- Grid de 4 caracteres es impreciso (~100×200 km); la ciudad es solo el
  lugar poblado más cercano y a menudo está a cientos de km.
- Un indicativo puede tener varios grids (móvil/portable/globo): se lista
  una fila por grid, principal primero.
- Activo en 30 días no significa estación de QSO disponible ni estación
  atendida por un operador.
- La ventana colapsa 30 días: no distingue una estación que transmitió
  un día de una que transmitió todos los días (véase `first_seen_utc` /
  `last_seen_utc` y `spot_count` para juzgarlo).

## Reproducción

1. Consultar `query_tx.sql` y `query_rx.sql` contra
   `https://db1.wspr.live/` (GET con parámetro `query`, o POST).
2. Ejecutar `build.py` con el venv de `~/workspace/winlink-hf-stations/.venv`
   (pandas, shapely, pyarrow). Reutiliza
   `~/workspace/hf-propagation-matrix/ne_50m_admin_0_countries.geojson` y
   `~/workspace/winlink-hf-stations/ne_10m_populated_places.geojson`
   (si no están, descargar Natural Earth 50 m admin_0_countries y 10 m
   populated_places de https://www.naturalearthdata.com/).
3. `build.py` regenera los CSV/Parquet, el subconjunto creíble y
   `summary.json`, y valida: 0 duplicados en (callsign, grid), 0 grids
   vacíos, 0 no estándar dentro del archivo creíble.

## Proyectos relacionados

- Matriz HF de propagación WSPR (país TX × país RX × hora UTC × banda):
  `~/workspace/hf-propagation-matrix/`
- Listado de estaciones Winlink HF activas:
  `~/workspace/winlink-hf-stations/`

## Referencias

- wspr.live — https://wspr.live/ (base ClickHouse pública, tabla `wspr.rx`)
- WSPRnet — https://www.wsprnet.org/
- WSPRdaemon, definiciones de campos (código de modo) —
  https://www.wsprdaemon.org/fields
- «Tracking Balloons with WSPR» (telemetría con indicativos 0/Q) —
  http://protofusion.org/wordpress/2017/09/tracking-balloons-with-wspr/
- QRP Labs, vuelo S-11 (decodificación `0x4xxx…` de telemetría) —
  https://www.qrp-labs.com/ultimate3/ve3kcl-balloons/ve3kcl-s11.html
- Discusión WSJT-X sobre indicativos 1AA–1ZZ / 0AA–0ZZ / QAA–QZZ no
  asignados — https://WSJTX.groups.io/g/main/messages?expanded=1&msgnum=14760
