# Estaciones Winlink HF activas — listado con ciudad y país

Listado de todas las estaciones Winlink HF registradas como **activas**,
con ciudad y país, a partir del estado en vivo de la API oficial de Winlink.
Detalle adicional al proyecto de la matriz HF WSPR
(`../hf-propagation-matrix/`). **Nada inventado**: cada estación, frecuencia,
grid y reporte viene de la API; ciudad y país se derivan del grid como se
explica abajo.

## Captura (snapshot)

- **Fecha/hora de la captura: 2026-12-04 23:08:52 UTC** (archivo
  `gateway_status_raw.json`, 428.869 bytes, tal como lo devolvió la API).
- **Fuente principal:** API oficial Winlink (la misma que usa Pat),
  `https://api.winlink.org/gateway/status.json?mode=allhf&historyHours=6&serviceCodes=PUBLIC&key=1880278F11684B358F36845615BD039A`
  - La clave es la clave pública de Pat, documentada en
    `la5nta/pat` (`internal/cmsapi`): *"AccessKey issued December 2017 by
    the WDT for use with Pat"*, `RootURL https://api.winlink.org`,
    `PathGatewayStatus /gateway/status.json`, modos
    `[packet, pactor, robustpacket, allhf, anyall]`, `historyHours` máximo 48.
  - **Sin clave la API devuelve HTTP 400 vacío** (probado 2026-12-04): la
    clave es obligatoria.
- **Página oficial:** https://winlink.org/RMSChannels (leída 2026-12-04).
  Es JavaScript: el texto estático trae la leyenda pero no la tabla, por eso
  la fuente de datos es la API, no la página.

## Definición de "activa"

Una estación cuenta como activa si **aparece en el estado en vivo con
`mode=allhf`, `historyHours=6` y `serviceCodes=PUBLIC` en el momento de la
captura**. Esto coincide con la regla oficial de
https://winlink.org/RMSChannels:

> GREEN — gateway reporting normally · YELLOW — more than 2 hours since last
> report · RED — more than 4 hours since last report · *Gateways disappear
> from the display after 6 hours without a report.*

En este listado `status` se deriva de `hours_since_status` con esa misma
regla: GREEN ≤ 2 h, YELLOW 3–4 h, RED > 4 h. El `historyHours=6` es el corte:
con `historyHours=48` la misma API devuelve 325 SSIDs / 1.618 canales (9
SSIDs más, todos con > 6 h sin reportar); con `mode=anyall` y 6 h devuelve
2.046 SSIDs / 4.634 canales (incluye VHF/UHF Packet y VARA FM).

**Esto es un snapshot**: cambia en horas. Una estación que deja de reportar
desaparece a las 6 h; una que vuelve aparece de nuevo.

## Alcance

- **Solo HF (1,8–30 MHz).** Excluidos VHF/UHF Packet y VARA FM.
- **Solo `service_code = PUBLIC`.** La respuesta vino con el 100 % de los
  canales en PUBLIC (1.563/1.563); no hubo que excluir EMCOMM ni otros
  códigos.
- **Todos los modos HF que aparecieron:** VARA HF, ARDOP, PACTOR,
  Robust Packet y WINMOR (1 canal histórico, WX4PCA-10, 3.591 kHz).
- **8 canales fuera de HF excluidos** (detallados en `summary.json`):
  5 en ~50,3–50,7 MHz (6 m), 1 en 144,93 MHz (W7HEX-10, ARDOP 2000 FM),
  1 en 439,8 kHz (KW7IBE — 439.800 Hz, casi seguro un error de carga del
  sysop: no es una frecuencia HF válida). Por eso 2 SSIDs desaparecen del
  listado HF: **KW7IBE** (su único canal era 439,8 kHz) y **W7HEX-10**
  (su único canal era 144,93 MHz).

## Archivos

| Archivo | Contenido |
|---|---|
| `winlink_hf_stations.csv` | **Principal:** 1.555 filas, una por canal (estación + frecuencia + modo) |
| `winlink_hf_stations.parquet` | Mismo contenido en Parquet |
| `winlink_hf_stations_by_callsign.csv` | 314 filas, una por SSID, con modos/bandas/frecuencias agregadas |
| `winlink_hf_stations_by_callsign.parquet` | Mismo contenido en Parquet |
| `gateway_status_raw.json` | Respuesta cruda de la API, sin tocar |
| `summary.json` | Todos los conteos para verificación |
| `build.py` | Script reproducible (Python, venv en `.venv`: pandas/pyarrow/shapely) |
| `ne_10m_populated_places.geojson` | Natural Earth 10m, lugares poblados (fuente de ciudad) |

## Columnas — por canal (`winlink_hf_stations.*`)

- `callsign` — indicativo base (sin SSID). `ssid_callsign` — indicativo con
  SSID tal como lo da Winlink (ej. `KB2PCN-5`, `NP3WP`).
- **`grid_square` — grid Maidenhead TAL COMO LO DA WINLINK (columna oficial,
  no derivada). Los 1.555 canales HF traen grid de 6 caracteres (305 grids
  distintos, 228 de 4 caracteres).** `grid_4` — primeros 4 caracteres.
  `lat`, `lon` — lat/lon del **centroide de ese grid** (fórmula Maidenhead
  estándar para 6 caracteres). `gateway_lat`, `gateway_lon` — posición
  reportada por el propio gateway en la API (verificación: la distancia
  centroide ↔ posición del gateway tiene mediana 1,46 km y máximo 6,19 km;
  0 casos > 20 km, coherente con una subcuadrícula de 6 caracteres).
  Si un registro viniera sin grid, `grid_square`/`lat`/`lon` quedarían en
  blanco y se marcaría como unknown — **en esta captura no ocurrió ningún
  caso** (0 filas sin grid).
- `city` — lugar poblado más cercano al centroide del grid (Natural Earth
  10m, 7.342 lugares). **Aproximada**: es el lugar poblado más cercano, no
  la ciudad declarada por el sysop (Winlink no publica ciudad).
  `city_distance_km` — distancia del centroide a esa ciudad (mediana
  18,6 km, media 24,6 km, máx. 141 km). `city_population` — población
  (POP_MAX) de ese lugar según Natural Earth. `state_province` — ADM1 del
  lugar poblado (puede quedar en blanco, ej. Mayagüez, PRI).
  `city_note` — "nearest populated place … to grid centroid — approximate".
- `country_iso3`, `country_name` — país derivado del centroide del grid por
  punto-en-polígono contra Natural Earth 50m `admin_0_countries` (el mismo
  archivo usado en la matriz WSPR). `country_source` indica el método:
  `grid centroid` (1.480 filas), `gateway position (fallback — grid
  centroid in water)` (20 filas) o `nearest populated place (fallback …)`
  (55 filas). Los fallbacks solo ocurren en grids costeros o de archipiélago
  cuyo centroide cae en el mar según la costa gruesa de NE 50m (ej. JO99JL
  Estocolmo, FM03WV, CN87OD Puget Sound); en esos casos se usa la posición
  del propio gateway (también dato oficial Winlink) y, si también cae en
  agua, el país del lugar poblado más cercano (3,9–53,6 km). Ninguna fila
  quedó sin país.
- **`frequency_hz` — frecuencia TAL COMO LA DA WINLINK, en Hz.
  `frequency_khz` — la misma en kHz. `band` — banda derivada de la
  frecuencia (160m, 80m, 60m, 40m, 30m, 20m, 17m, 15m, 12m, 10m).**
  La API no trae banda: la banda se deriva de la frecuencia con los bordes
  de banda de aficionado, y se verificó que coincide (488 frecuencias
  distintas; solo 1 fuera de banda de aficionado, ver abajo).
- **¿Centro o dial?** La API trae UN solo campo `Frequency`, sin dial.
  Según la documentación y la práctica de Winlink, **la frecuencia listada
  en HF es la frecuencia central (center)** — Winlink Express muestra
  "CENTER FREQUENCY and DIAL FREQUENCY" y "Winlink software uses center
  frequencies. Your radio dial shows the suppressed carrier frequency
  (USB). For VARA HF 2300 Hz mode, subtract approximately 1.5 kHz from the
  center frequency to get the dial frequency." Por eso:
  `frequency_type` = `"center (as reported by Winlink)"` y
  `frequency_dial_usb_khz_est` = centro − 1,5 kHz, **estimación derivada,
  no valor de Winlink** (asume tono central de 1.500 Hz en USB, válido para
  VARA/ARDOP/WINMOR; con control CAT Winlink Express lo hace solo).
- `mode` — código numérico de Winlink. `mode_name` — `SupportedModes` tal
  como lo da la API (ej. `VARA`, `ARDOP 2000`, `Pactor 3,4`).
  `mode_family` — familia derivada del código (ver tabla abajo).
- `hours_utc` — `OperatingHours` de la API (ej. `00-23`; hay horarios
  parciales como `16-02` o `00-01,14-23`). `service_code`, `comments`
  (comentario del sysop, ej. `ITU sponsered gateway` en 8P6BWS).
- `last_reported_utc`, `hours_since_status`, `status` (GREEN/YELLOW/RED),
  `snapshot_utc`, `source`.

### Códigos de modo (K3JSJ / Winlink)

| Código | Familia | Nombre en la API |
|---|---|---|
| 50, 53, 54 | VARA HF | VARA |
| 51, 52 | VARA FM | — (no aparecen en HF) |
| 40–44 | ARDOP | ARDOP 500 / 1000 / 2000 (44 = ARDOP 2000 FM, VHF) |
| 11–20 | PACTOR | Pactor 1 / 2 / 3 / 4 y combinaciones |
| 30 | Robust Packet | Robust Packet |
| 0–5 | Packet | — (VHF/UHF, no en este listado) |
| 21, 22 | WINMOR | WINMOR 1600 |

### Por estación (`winlink_hf_stations_by_callsign.*`)

Una fila por SSID, con `grid_square` (todos los grids de esa estación
separados por `;`, el más frecuente primero), `lat`/`lon` del grid
principal, `city`/`country_*` del grid principal, `n_channels`,
`modes`, `mode_names`, **`frequencies`** (ej.
`"3588.5 kHz PACTOR; 7102.3 kHz PACTOR; 10147.5 kHz PACTOR; 14110.0 kHz
PACTOR; 18108.6 kHz PACTOR"` — frecuencia con modo asociado),
`frequencies_hz`, `bands`, `hours_utc`, `service_code`,
`last_reported_utc`, `status`, `snapshot_utc`, `source`. Ni el grid ni la
frecuencia se eliminan en ninguna vista.

## Conteos

- **Canales HF: 1.555** · **SSIDs con canal HF: 314** · **indicativos base
  únicos: 305** · **países: 40** · **grids 6 caracteres: 305**.
- **Por modo (canales):** VARA HF **548** (204 SSIDs) · PACTOR 553 ·
  ARDOP 440 · Robust Packet 13 · WINMOR 1.
  Por código: VARA 50: 548 · ARDOP 2000 (43): 341 · Pactor 3,4 (19): 170 ·
  Pactor 2,3,4 (18): 127 · ARDOP 500 (41): 97 · Pactor 2 (14): 86 ·
  Pactor 2,3 (15): 78 · Pactor 3 (16): 50 · Pactor 1,2,3,4 (17): 36 ·
  Robust Packet (30): 13 · Pactor 1,2,3 (13): 5 · ARDOP 1000 (42): 2 ·
  Pactor 1,2 (12): 1 · WINMOR 1600 (22): 1.
- **Por banda (canales):** 40m 467 · 80m 351 · 20m 279 · 30m 194 · 15m 79 ·
  17m 66 · 10m 65 · 60m 27 · 12m 22 · 160m 4 · 27,035 MHz (fuera de banda
  de aficionado) 1.
- **Por país (canales, top 10):** USA 848 · NOR 146 · NZL 82 · CAN 74 ·
  CHE 55 · AUS 34 · SWE 33 · DEU 32 · MEX 31 · AUT 25. Resto: ITA 22 ·
  FRA 15 · SVN 15 · NAM 15 · ZAF 13 · BRA 11 · BRB 10 · **PRI 10** ·
  RUS 10 · CRI 8 · CHN 7 · HND 6 · NIC 5 · TWN 4 · PRT 4 · GBR 4 ·
  GRD 4 · ARG 4 · POL 4 · GTM 4 · TTO 4 · PAN 3 · JPN 3 · PHL 2 · ESP 2 ·
  ROU 2 · ISR 1 · CHL 1 · BIH 1 · CZE 1.
- **Por estado:** GREEN 1.391 canales / 280 SSIDs · YELLOW 156 / 33 ·
  RED 8 / 1 (KE8LVA, 6 h sin reportar, 8 canales).
- **Puerto Rico:** NP3WP (FK68LB, Mayagüez, PACTOR 3,4 en 80/40/30/20/17m)
  y NP3VI (FK78GD, PACTOR 3,4 en 80/40/30/20/17m), 5 canales cada uno,
  GREEN, último reporte 2026-12-04 21:31 UTC.

## Comparación con la referencia K3JSJ (11 nov 2026)

Referencia de las listas públicas de canales (todos los modos, incl.
VHF/UHF): 1.588 callsigns únicos, 2.115 SSIDs, 359 SSIDs VARA HF /
352 callsigns VARA HF, 4.724 entradas de canal. Este listado es **solo HF
y solo estado en vivo a 6 h**, por eso es menor: 305 callsigns base /
314 SSIDs, 204 SSIDs VARA HF, 1.555 canales HF. La diferencia es
esperable: la referencia cuenta también VHF/UHF Packet y VARA FM
(`mode=anyall` a 6 h da 2.046 SSIDs / 4.634 canales, del mismo orden que
los 2.115 SSIDs de la referencia) y cuenta estaciones registradas aunque
no hayan reportado en las últimas 6 h. El VARA HF pasó de 359 SSIDs
(11 nov) a 204 SSIDs en vivo a 6 h (4 dic): parte es rotación real y
parte es el corte de 6 h (con 48 h de historial el total HF solo sube a
325 SSIDs, así que el grueso de la diferencia con la referencia es
VHF/UHF + estaciones sin reporte reciente).

## Validación (relectura independiente de los CSV finales)

- 0 duplicados exactos de (`ssid_callsign`, `frequency_hz`, `mode`).
- 0 frecuencias fuera de HF (1,8–30 MHz); rango 1.842.800–28.316.500 Hz.
- Grid coherente con país: FK68 → PRI, FN20 → USA; 3 estaciones
  comprobadas a mano contra la API: NP3WP (PRI, FK68LB, Mayagüez),
  8P6BWS (BRB, GK03ED, Bridgetown, 10 canales) y J36GWL (GRD, FK92DA,
  Saint George's, 4 canales) — las 3 presentes con ciudad y país correctos.
- 1 canal en 27,035 MHz (DE1HYD, JN58KJ, Augsburgo, VARA HF): dentro de HF
  pero fuera de las bandas de aficionado (banda CB); se conserva con la
  banda etiquetada como tal, no se oculta.

## Limitaciones

- **Ciudad aproximada**: es el lugar poblado más cercano al centroide del
  grid (mediana 18,6 km), no la ciudad declarada por el sysop. En zonas
  rurales el lugar más cercano puede estar a 141 km. Sirve para ubicar la
  estación en un mapa, no como dirección.
- **País derivado, no declarado**: del grid (con los fallbacks
  documentados en `country_source`). No se usó el prefijo del indicativo
  para adivinar el país.
- **Snapshot**: los números valen para 2026-12-04 23:08 UTC. En horas
  habrá estaciones que entran y salen.
- **Solo PUBLIC**: estaciones EMCOMM o con códigos privados no aparecen.
- **GatewayListing no usable con la clave de Pat**: `GatewayListing`
  (JSON y XML) devuelve HTTP 400 `InvalidAccessKey for this operation`,
  y la versión HTML devuelve 400 también. No se usó como fuente; el
  listado de canales de Winlink Express (`RMS Channels.dat`) tampoco trae
  ciudad/país (solo grid), por eso se usó el estado en vivo + grid.
- **Frecuencia de dial estimada**: `frequency_dial_usb_khz_est` es centro
  − 1,5 kHz; Winlink Express calcula el dial por modo. No usarla como
  valor oficial.
