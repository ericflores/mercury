# Matriz de propagación HF con WSPR — país × país × hora UTC × banda

Matriz completa de propagación en HF construida **solo a partir de spots WSPR
medidos** (nada de VOACAP ni modelos). Cada celda es la mediana de SNR
observada entre dos países, para una banda y una hora UTC, agregando todo el
periodo 2008–2026.

## Archivos

| Archivo | Contenido |
|---|---|
| `wspr_country_matrix.parquet` | **Entregable principal**: 397,465 filas, 6.3 MB |
| `sample_20m.csv` | Muestra de 1,000 filas de 20 m (horas 0, 6, 12, 18 UTC) |
| `wspr_signatures_v2.parquet` | Fuente original IONIS (1.7 GB, 93,596,266 filas) — se conserva |
| `grid_lookup.parquet` | 31,658 grids Maidenhead → lat/lon (de IONIS) |
| `grid_to_country.parquet` | Mapeo grid → país ISO3 (10,504 grids → 167 países) |
| `01_grid_to_country.py` | Genera el mapeo grid → país |
| `02_aggregate.py` | Agregación por banda (reanudable, parciales en `partials/`) |
| `03_finalize.py` | Concatena parciales, valida y genera muestra + `validation.json` |
| `build_stats.json` | Estadísticas por banda de la agregación |
| `validation.json` | Todos los números de validación (cobertura, top 10, cordura) |
| `CHECKSUMS.sha256` | Checksums oficiales de SourceForge |

## Fuente y licencia

- **Fuente**: IONIS-AI Propagation Dataset Collection v1.0, conjunto
  `wspr-signatures` — <https://sourceforge.net/projects/ionis-ai/files/v1.0/propagation/wspr-signatures/>
- **Archivo**: `wspr_signatures_v2.parquet`, 93,596,266 filas (grid-pair × banda ×
  hora × mes, 2008–2026), 1,721,341,142 bytes.
- **Verificación**: SHA256
  `7b2cfc1545be8d8060b012b39e1180f7b90b6473388d93458865a434958b471a` —
  coincide con `CHECKSUMS.sha256` de SourceForge (`sha256sum -c`: OK) y el
  conteo de filas leído con Polars es exactamente **93,596,266**.
- **Licencia**: CC BY 4.0. Crédito: Greg Beam KI7MT / IONIS-AI
  (IONIS-AI Propagation Dataset Collection).

## Definición exacta de cada celda

- **Periodo**: 2008–2026, todos los meses colapsados en un solo valor por celda.
  El mes no es una dimensión de la matriz: al colapsar, cada fila mensual
  contribuye ponderada por su `spot_count`.
- **País**: ISO 3166 alpha-3, obtenido del **centroide del grid Maidenhead de
  4 caracteres** (lat/lon de `grid_lookup.parquet`, verificados contra la
  fórmula Maidenhead independiente para FN20, FK68 y JO31) mediante
  point-in-polygon contra Natural Earth 50 m (`ne_50m_admin_0_countries.geojson`,
  campo `ISO_A3`, respaldo `ADM0_A3`; nombre `NAME_EN`). Ejemplo verificado:
  FK68 → PRI (Puerto Rico).
- **Grids sobre océano excluidos y contados**: 21,154 de los 31,658 grids no
  caen en ningún país (océano, Antártida, etc.). En la fuente eso excluye
  **29,906,811 filas (31.95 %)** por tener TX y/o RX sin país; quedan
  63,689,455 filas mapeadas. De los 8,912,918,283 spots de la fuente, la
  matriz retiene 6,305,777,332 (el resto corresponde a filas excluidas).
- **Dimensiones**: país TX × país RX × hora UTC (0–23) × banda (10 bandas HF).
- **Mediana ponderada (exacta)**: para cada celda, la mediana de `median_snr`
  ponderada por `spot_count`, calculada por buckets sobre los valores
  distintos de `median_snr` (es un valor `Float32`, no entero): se ordenan los
  valores, se acumula el peso y se toma el menor valor con peso acumulado
  ≥ peso total / 2. **No** es una mediana de medianas sin ponderar.
- **`reliability` y `snr_std_db`**: medias ponderadas por `spot_count` de los
  campos de origen del mismo nombre.
- **`n_grid_pairs`**: nº de pares distintos de grids (TX, RX) que contribuyen
  a la celda.

## Esquema

| Columna | Tipo | Descripción |
|---|---|---|
| `tx_country_iso3` | String | País transmisor, ISO 3166 alpha-3 |
| `tx_country_name` | String | Nombre del país transmisor (inglés, Natural Earth) |
| `rx_country_iso3` | String | País receptor, ISO 3166 alpha-3 |
| `rx_country_name` | String | Nombre del país receptor |
| `hour_utc` | UInt8 | Hora UTC, 0–23 |
| `band` | String | Banda, ej. `"20m"` |
| `band_mhz` | Float64 | Frecuencia nominal de la banda (MHz) |
| `median_snr_db` | Float32 | Mediana ponderada de SNR (dB, ref. 2500 Hz) |
| `spot_count` | UInt32 | Nº total de spots WSPR en la celda |
| `n_grid_pairs` | UInt32 | Nº de pares de grids distintos en la celda |
| `reliability` | Float64 | Fiabilidad media ponderada (0–1) |
| `snr_std_db` | Float64 | Desviación estándar de SNR media ponderada (dB) |

Ordenado por `tx_country_iso3, rx_country_iso3, band, hour_utc`. Sin duplicados
en `(tx, rx, band, hour)` (verificado) y sin nulos (verificado).

## Cobertura

- **Filas finales**: 397,465. **Países TX**: 166. **Países RX**: 134.
  (El mapeo grid → país cubre 167 países; 166 aparecen como TX y 134 como RX.)
- **Rango de `median_snr_db`**: −33.0 a +35.5 dB. **`reliability`**: 0–1.
- **Par país-país más pesado**: USA → USA, 2,689,798,284 spots (43 % del total
  de la matriz), seguido de GBR → DEU (251,137,852) y USA → CAN (188,833,720).
  Ver `validation.json` → `top10_pairs` para la lista completa.

### Cobertura por banda

La columna "mediana" es la mediana (sin ponderar) de `median_snr_db` sobre las
celdas de esa banda — un resumen, no el valor de ninguna celda.

| Banda | MHz | Filas | Pares país | Países TX | Países RX | Spots | Mediana SNR (dB) |
|---|---:|---:|---:|---:|---:|---:|---:|
| 160m | 1.8 | 13,839 | 1,214 | 77 | 67 | 89,933,480 | −21.0 |
| 80m | 3.5 | 27,755 | 2,426 | 105 | 86 | 390,668,193 | −20.0 |
| 60m | 5.3 | 15,186 | 1,271 | 78 | 67 | 33,754,641 | −19.0 |
| 40m | 7.0 | 59,718 | 5,028 | 142 | 112 | 2,008,308,191 | −19.5 |
| 30m | 10.1 | 52,015 | 4,039 | 148 | 107 | 1,139,534,857 | −20.0 |
| 20m | 14.0 | 89,367 | 6,796 | 164 | 126 | 1,927,185,727 | −19.0 |
| 17m | 18.1 | 37,539 | 3,187 | 151 | 91 | 241,582,483 | −20.0 |
| 15m | 21.0 | 41,497 | 3,875 | 149 | 95 | 238,071,919 | −20.0 |
| 12m | 24.9 | 19,349 | 2,052 | 109 | 78 | 65,703,964 | −20.0 |
| 10m | 28.0 | 41,200 | 4,642 | 161 | 107 | 171,033,877 | −19.0 |
| **Total** | | **397,465** | | **166** | **134** | **6,305,777,332** | |

(La suma de spots por banda es la de la matriz final, no la de la fuente.
Detalle completo por banda en `validation.json` → `coverage_by_band`.)

### Exclusión por banda (filas fuente sin país en TX o RX)

| Banda | Filas fuente | Excluidas | % |
|---|---:|---:|---:|
| 160m | 1,690,727 | 447,350 | 26.5 % |
| 80m | 5,846,858 | 1,582,403 | 27.1 % |
| 60m | 906,896 | 379,300 | 41.8 % |
| 40m | 21,675,358 | 6,630,370 | 30.6 % |
| 30m | 15,968,317 | 4,876,178 | 30.5 % |
| 20m | 27,524,309 | 9,387,725 | 34.1 % |
| 17m | 6,317,035 | 2,041,444 | 32.3 % |
| 15m | 6,230,315 | 2,012,983 | 32.3 % |
| 12m | 2,113,115 | 682,573 | 32.3 % |
| 10m | 5,323,336 | 1,866,485 | 35.1 % |
| **Total** | **93,596,266** | **29,906,811** | **32.0 %** |

## Comprobaciones de cordura (valores reales)

Las tres rutas esperadas tienen datos en las 24 horas. Detalle hora a hora en
`validation.json` → `sanity`.

- **PRI → USA, 20 m**: 24/24 horas, 194,586 spots en total. SNR mediana entre
  −14.0 y −18.0 dB; mejor (menos negativa) de 00–06 UTC (−14.0/−15.0 dB,
  9,813–11,315 spots/hora) y peor a las 17–18 UTC (−18.0 dB, ~5,000 spots/hora).
  Pico de tráfico a la 01 UTC: 11,315 spots, −15.0 dB, 159 pares de grids.
- **ESP → ARG, 20 m**: 24/24 horas, 8,094 spots en total. SNR mayormente entre
  −20 y −24 dB; el tráfico se concentra a las 19–21 UTC (639 / 2,051 / 1,647
  spots; −24.0 / −22.0 / −22.0 dB). La celda de las 11 UTC marca −8.0 dB con
  solo 39 spots y 2 pares de grids: ejemplo de celda pequeña ruidosa, no una
  ventana de propagación.
- **JPN → USA, 15 m**: 24/24 horas, 116,588 spots en total. SNR entre −22.0 y
  −25.0 dB; tráfico fuerte de 00–03 UTC (11,120–13,936 spots/hora) y de
  21–23 UTC (10,523–12,224 spots/hora), mínimo al mediodía UTC (12 UTC:
  229 spots, −25.0 dB). Patrón coherente con el camino trans-Pacífico.

## Limitaciones (leer antes de usar)

1. **Celda vacía ≠ propagación cero.** Solo significa que no hay spots WSPR
   medidos entre esos países a esa hora/banda en 2008–2026 (p. ej., sin
   estaciones activas en uno de los extremos). No usar como prueba de que un
   camino no existe.
2. **Sesgo por densidad de estaciones.** El 43 % de los spots de la matriz son
   USA → USA. Los países con muchas estaciones WSPR dominan; los pares con
   pocos spots (decenas) son ruidosos — ver el ejemplo ESP → ARG 11 UTC.
3. **Mezcla de ciclo solar 2008–2026.** La matriz colapsa casi dos ciclos
   solares completos (mínimos y máximos) y los 12 meses en un solo valor por
   celda. No distingue condiciones de máximo/mínimo solar ni de estación.
4. **Países grandes colapsados a un solo valor.** Toda la extensión de un país
   (p. ej., USA, Rusia, Brasil) se trata como un punto; la propagación real
   varía mucho dentro de él. `n_grid_pairs` indica cuántos pares de grids
   sostienen cada celda.
5. **Solo WSPR medido.** Son decodificaciones reales de WSPR (potencias bajas,
   antenas reales, SNR en 2500 Hz de ancho de banda; valores típicos alrededor
   de −20 dB). No hay ningún modelo de propagación (VOACAP u otro) en estos
   números, y no deben compararse directamente con predicciones de modelos.
6. **Asignación por centroide.** Un grid cuyo centroide cae en el mar queda
   excluido aunque parte del grid sea tierra, y viceversa; los grids
   fronterizos pueden asignarse al país vecino. Efecto pequeño frente al
   32 % excluido, que es casi todo océano real.
7. **SNR es mediana de medianas mensuales ponderada**, no una medición directa
   por spot; `snr_std_db` resume la dispersión de origen.

## Notas de construcción

- Agregación con Polars 2.2.0 en streaming, por banda (10 bandas), en
  `02_aggregate.py`. Tardó ~35 s en total; sin problemas de memoria.
- Dos correcciones de compatibilidad con Polars 2.x aplicadas a
  `02_aggregate.py` el 2026-12-04 (el script se escribió contra Polars 1.x):
  `.collect(streaming=True)` → `.collect(engine="streaming")`, y el join de
  `LazyFrame` exige un `LazyFrame` en ambos lados (`grid_map_lazy`).
- Nota sobre totales de spots: la suma global de `spot_count` de la fuente
  desborda `UInt32` (el total real es 8,912,918,283; una suma en `UInt32`
  envuelve a 322,983,691). Todos los totales de este README se calcularon
  sumando por banda o con cast a `UInt64`.
- Entorno: `.venv/` (Polars 2.2.0, PyArrow 26.0.1, Shapely 2.2.0). Ejecutar
  siempre con `~/workspace/hf-propagation-matrix/.venv/bin/python`.
