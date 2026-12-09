
### AWGN, no known bits

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 77.9 / 29.3 / 3.7 | 0.0 / 0.0 / 0.0 | 6.90 | 10.17 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 84.9 / 43.5 / 5.2 | 79.9 / 43.4 / 5.2 | 1.71 | 1.77 | 0.97 | 0 | 1/11708 | 1, 2 | 0/264 |
| C10+OSD | 88.0 / 55.3 / 8.9 | 52.7 / 51.8 / 8.6 | 2.01 | 2.28 | 0.81 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 89.7 / 60.8 / 10.7 | 26.8 / 48.6 / 10.1 | 2.66 | 3.35 | 0.63 | 0 | 0/11708 | 1, 2 | 0/264 |
| C30+OSD | 90.3 / 60.3 / 11.3 | 19.6 / 39.0 / 9.5 | 3.29 | 4.39 | 0.56 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 90.3 / 61.0 / 11.3 | 15.0 / 35.0 / 8.9 | 4.51 | 6.47 | 0.51 | 0 | 0/11708 | 1, 2 | 0/264 |
| C100+OSD | 90.2 / 61.4 / 11.3 | 12.3 / 32.1 / 7.7 | 7.46 | 11.67 | 0.49 | 0 | 0/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 90.6 / 62.5 / 13.2 | 37.5 / 54.6 / 12.9 | 3.18 | 5.55 | 1.01 | 0 | 0/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 90.5 / 63.5 / 13.2 | 55.3 / 60.1 / 12.9 | 3.37 | 6.67 | 1.43 | 0 | 0/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 91.0 / 65.1 / 14.4 | 86.0 / 65.0 / 14.4 | 4.34 | 10.10 | 2.55 | 1 | 1/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 4.79 (9.44), 88 it | 8.70 (10.31), 98 it | 10.43 (10.61), 100 it |
| C5+OSD | 1.65 (1.74), 5 it | 1.77 (1.78), 5 it | 1.77 (1.77), 5 it |
| C10+OSD | 1.77 (2.24), 10 it | 2.24 (2.29), 10 it | 2.30 (2.30), 10 it |
| C20+OSD | 2.16 (3.30), 20 it | 3.13 (3.35), 20 it | 3.35 (3.36), 20 it |
| C30+OSD | 2.56 (4.32), 28 it | 3.95 (4.40), 30 it | 4.38 (4.41), 30 it |
| C50+OSD | 3.29 (6.31), 45 it | 5.60 (6.50), 49 it | 6.43 (6.51), 50 it |
| C100+OSD | 5.03 (11.40), 88 it | 9.53 (11.71), 98 it | 11.53 (11.77), 100 it |
| (15+OSD)x2 | 2.24 (5.46), 17 it | 3.84 (5.56), 21 it | 5.26 (5.57), 28 it |
| (10+OSD)x3 | 2.24 (6.57), 12 it | 4.06 (6.69), 18 it | 6.23 (6.69), 28 it |
| (5+OSD)x6 | 2.55 (9.96), 8 it | 5.30 (10.14), 16 it | 9.26 (10.13), 27 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 880, 'O1': 1139, 'O2': 69}; (10+OSD)x3 {'B1': 565, 'O1': 1390, 'O2': 114, 'O3': 29}; (5+OSD)x6 {'B1': 75, 'O1': 1690, 'O2': 212, 'O3': 80, 'O4': 40, 'O5': 16, 'O6': 13}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_none.tsv', 179, 4, '(5+OSD)x6', 'b', 1), ('sched_awgn_m12_none.tsv', 179, 4, 'C5+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): [('sched_awgn_m12_none.tsv', 969, 0, '(5+OSD)x6', 'b', 5)]

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 51 / 316; BP100 vs C10+OSD: 7 / 462; BP100 vs C30+OSD: 0 / 553; C30+OSD vs (10+OSD)x3: 0 / 45; C30+OSD vs (5+OSD)x6: 0 / 73; C30+OSD vs (15+OSD)x2: 0 / 35; C30+OSD vs C100+OSD: 27 / 38; C50+OSD vs C100+OSD: 17 / 19; (10+OSD)x3 vs C100+OSD: 58 / 24; BP100 vs C100+OSD: 0 / 564; (10+OSD)x3 vs (5+OSD)x6: 0 / 28; (5+OSD)x6 vs C100+OSD: 77 / 15

### AWGN, ACCEPT81 pinned from the start of BP

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 94.2 / 84.5 / 58.0 | 0.0 / 0.0 / 0.0 | 3.64 | 6.93 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 98.8 / 96.8 / 92.3 | 38.9 / 71.4 / 90.5 | 0.82 | 1.03 | 0.60 | 0 | 1/11708 | 1, 2 | 0/264 |
| C10+OSD | 99.1 / 97.7 / 94.5 | 11.4 / 35.3 / 70.9 | 1.05 | 1.53 | 0.29 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 98.9 / 97.6 / 94.2 | 5.8 / 18.3 / 48.5 | 1.46 | 2.44 | 0.17 | 0 | 1/11708 | 1, 2 | 0/264 |
| C30+OSD | 98.9 / 97.5 / 95.1 | 5.0 / 14.7 / 39.3 | 1.79 | 3.37 | 0.15 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 98.9 / 97.3 / 94.2 | 4.8 / 13.4 / 37.7 | 2.37 | 5.00 | 0.14 | 0 | 1/11708 | 1, 2 | 0/264 |
| C100+OSD | 99.1 / 97.2 / 93.9 | 5.0 / 12.7 / 35.9 | 3.71 | 8.70 | 0.14 | 0 | 1/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 99.0 / 97.8 / 95.4 | 7.0 / 22.7 / 55.8 | 1.32 | 3.77 | 0.22 | 0 | 1/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 99.1 / 97.8 / 96.0 | 11.4 / 35.4 / 72.4 | 1.10 | 4.24 | 0.33 | 0 | 1/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 99.1 / 97.8 / 96.0 | 39.1 / 72.5 / 94.2 | 0.90 | 5.47 | 0.70 | 0 | 2/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 2.95 (6.47), 86 it | 4.01 (6.74), 97 it | 5.58 (7.46), 100 it |
| C5+OSD | 0.72 (1.01), 5 it | 0.90 (1.04), 5 it | 1.00 (1.02), 5 it |
| C10+OSD | 0.93 (1.49), 10 it | 1.12 (1.55), 10 it | 1.34 (1.53), 10 it |
| C20+OSD | 1.23 (2.35), 19 it | 1.60 (2.49), 20 it | 1.99 (2.43), 20 it |
| C30+OSD | 1.49 (3.27), 27 it | 1.98 (3.43), 30 it | 2.56 (3.36), 30 it |
| C50+OSD | 1.93 (4.86), 44 it | 2.62 (4.96), 49 it | 3.56 (5.17), 50 it |
| C100+OSD | 2.99 (8.90), 86 it | 4.07 (8.20), 97 it | 5.79 (9.34), 100 it |
| (15+OSD)x2 | 1.13 (3.79), 15 it | 1.43 (3.71), 15 it | 1.80 (3.83), 16 it |
| (10+OSD)x3 | 0.94 (4.12), 10 it | 1.19 (4.32), 10 it | 1.49 (4.21), 11 it |
| (5+OSD)x6 | 0.76 (5.36), 5 it | 1.00 (5.53), 6 it | 1.24 (5.48), 6 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2335, 'O1': 532, 'O2': 6}; (10+OSD)x3 {'B1': 2077, 'O1': 793, 'O2': 3, 'O3': 3}; (5+OSD)x6 {'B1': 1181, 'O1': 1667, 'O2': 24, 'O4': 1, 'O5': 1, 'O6': 2}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(10+OSD)x3', 'o', 2), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(15+OSD)x2', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, '(5+OSD)x6', 'o', 3), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C100+OSD', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C20+OSD', 'o', 1), ('sched_awgn_m12_ACCEPT81.tsv', 1171, 2, 'C50+OSD', 'o', 1), ('sched_awgn_m13_ACCEPT81.tsv', 7, 2, '(5+OSD)x6', 'b', 1), ('sched_awgn_m13_ACCEPT81.tsv', 7, 2, 'C5+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 0 / 317; BP100 vs C10+OSD: 0 / 339; BP100 vs C30+OSD: 0 / 336; C30+OSD vs (10+OSD)x3: 0 / 9; C30+OSD vs (5+OSD)x6: 0 / 9; C30+OSD vs (15+OSD)x2: 0 / 6; C30+OSD vs C100+OSD: 8 / 4; C50+OSD vs C100+OSD: 3 / 4; (10+OSD)x3 vs C100+OSD: 17 / 4; BP100 vs C100+OSD: 0 / 332; (10+OSD)x3 vs (5+OSD)x6: 0 / 0; (5+OSD)x6 vs C100+OSD: 17 / 4

### AWGN, POLL37 pinned from the start of BP

SNR3k -12 / -13 / -14 dB; frames reaching the decoder 1492 / 1109 / 326. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 88.8 / 63.8 / 18.4 | 0.0 / 0.0 / 0.0 | 5.10 | 9.16 | 0.00 | 0 | 0/11708 | 0, 1 | 0/264 |
| C5+OSD | 94.1 / 81.1 / 38.3 | 74.5 / 79.3 / 38.0 | 1.27 | 1.37 | 0.89 | 0 | 0/11708 | 1, 2 | 0/264 |
| C10+OSD | 95.0 / 84.4 / 48.5 | 30.4 / 64.1 / 46.9 | 1.47 | 1.88 | 0.59 | 0 | 0/11708 | 1, 2 | 0/264 |
| C20+OSD | 95.4 / 85.7 / 52.5 | 11.6 / 38.7 / 46.0 | 1.98 | 2.90 | 0.39 | 0 | 1/11708 | 1, 2 | 0/264 |
| C30+OSD | 95.3 / 86.1 / 52.8 | 8.4 / 31.3 / 41.4 | 2.46 | 3.91 | 0.34 | 0 | 0/11708 | 1, 2 | 0/264 |
| C50+OSD | 95.5 / 86.4 / 52.5 | 7.0 / 25.3 / 36.2 | 3.31 | 5.92 | 0.30 | 0 | 1/11708 | 1, 2 | 0/264 |
| C100+OSD | 95.5 / 86.1 / 53.7 | 6.7 / 22.4 / 35.3 | 5.30 | 10.81 | 0.29 | 0 | 0/11708 | 1, 2 | 0/264 |
| (15+OSD)x2 | 95.6 / 86.4 / 54.9 | 16.6 / 48.7 / 51.2 | 2.04 | 4.68 | 0.58 | 0 | 1/11708 | 2, 4 | 0/264 |
| (10+OSD)x3 | 95.6 / 86.7 / 54.6 | 31.0 / 66.4 / 53.1 | 1.95 | 5.42 | 0.86 | 0 | 1/11708 | 3, 6 | 0/264 |
| (5+OSD)x6 | 95.7 / 87.1 / 56.7 | 76.1 / 85.3 / 56.4 | 2.12 | 7.73 | 1.57 | 0 | 1/11708 | 6, 12 | 0/264 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -12 dB | -13 dB | -14 dB |
|---|---|---|---|
| BP100 | 3.62 (8.24), 87 it | 5.95 (9.12), 97 it | 8.96 (9.80), 100 it |
| C5+OSD | 1.18 (1.37), 5 it | 1.35 (1.37), 5 it | 1.36 (1.37), 5 it |
| C10+OSD | 1.24 (1.87), 10 it | 1.68 (1.89), 10 it | 1.85 (1.86), 10 it |
| C20+OSD | 1.59 (2.91), 19 it | 2.27 (2.92), 20 it | 2.78 (2.87), 20 it |
| C30+OSD | 1.89 (3.90), 28 it | 2.86 (3.91), 30 it | 3.70 (3.91), 30 it |
| C50+OSD | 2.42 (5.90), 45 it | 3.88 (5.94), 49 it | 5.42 (5.90), 50 it |
| C100+OSD | 3.69 (10.81), 87 it | 6.22 (10.81), 97 it | 9.55 (10.81), 100 it |
| (15+OSD)x2 | 1.53 (4.61), 16 it | 2.31 (4.69), 17 it | 3.46 (4.70), 22 it |
| (10+OSD)x3 | 1.40 (5.37), 11 it | 2.21 (5.43), 13 it | 3.61 (5.44), 20 it |
| (5+OSD)x6 | 1.47 (7.67), 6 it | 2.30 (7.74), 9 it | 4.49 (7.75), 17 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 1609, 'O1': 929, 'O2': 25}; (10+OSD)x3 {'B1': 1194, 'O1': 1317, 'O2': 42, 'O3': 12}; (5+OSD)x6 {'B1': 314, 'O1': 2114, 'O2': 98, 'O3': 33, 'O4': 9, 'O5': 8, 'O6': 3}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_awgn_m12_POLL37.tsv', 137, 1, 'C50+OSD', 'b', 1), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(10+OSD)x3', 'o', 2), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(15+OSD)x2', 'o', 1), ('sched_awgn_m14_POLL37.tsv', 65, 2, '(5+OSD)x6', 'o', 3), ('sched_awgn_m14_POLL37.tsv', 65, 2, 'C20+OSD', 'o', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 11 / 347; BP100 vs C10+OSD: 1 / 420; BP100 vs C30+OSD: 0 / 457; C30+OSD vs (10+OSD)x3: 0 / 16; C30+OSD vs (5+OSD)x6: 0 / 30; C30+OSD vs (15+OSD)x2: 0 / 14; C30+OSD vs C100+OSD: 10 / 16; C50+OSD vs C100+OSD: 8 / 9; (10+OSD)x3 vs C100+OSD: 23 / 13; BP100 vs C100+OSD: 0 / 463; (10+OSD)x3 vs (5+OSD)x6: 0 / 14; (5+OSD)x6 vs C100+OSD: 35 / 11

### CCIR Poor, no known bits

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 83.0 / 59.4 / 26.7 | 0.0 / 0.0 / 0.0 | 4.98 | 10.09 | 0.00 | 0 | 2/13944 | 0, 1 | 0/706 |
| C5+OSD | 88.3 / 69.8 / 39.4 | 39.2 / 51.8 / 35.6 | 1.35 | 1.76 | 0.68 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 90.0 / 72.5 / 42.2 | 21.4 / 36.1 / 31.4 | 1.55 | 2.27 | 0.51 | 0 | 1/13944 | 1, 2 | 0/706 |
| C20+OSD | 90.2 / 72.8 / 44.2 | 11.8 / 22.4 / 25.6 | 2.00 | 3.30 | 0.40 | 0 | 0/13944 | 1, 2 | 0/706 |
| C30+OSD | 89.9 / 73.0 / 43.7 | 9.8 / 17.8 / 21.1 | 2.45 | 4.33 | 0.37 | 0 | 1/13944 | 1, 2 | 0/706 |
| C50+OSD | 90.1 / 73.2 / 44.2 | 8.0 / 15.4 / 18.9 | 3.30 | 6.41 | 0.35 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 90.2 / 73.3 / 44.0 | 7.1 / 14.0 / 17.3 | 5.38 | 11.53 | 0.34 | 0 | 2/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 90.5 / 74.1 / 44.3 | 14.4 / 27.6 / 28.8 | 2.41 | 5.49 | 0.67 | 0 | 1/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 90.7 / 74.8 / 44.9 | 22.1 / 38.5 / 34.1 | 2.56 | 6.63 | 0.97 | 0 | 2/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 90.9 / 75.5 / 45.6 | 41.8 / 57.5 / 41.8 | 3.27 | 10.05 | 1.83 | 0 | 2/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 3.32 (9.75), 58 it | 5.90 (10.24), 81 it | 8.42 (10.21), 93 it |
| C5+OSD | 1.13 (1.72), 5 it | 1.55 (1.77), 5 it | 1.71 (1.76), 5 it |
| C10+OSD | 1.25 (2.22), 10 it | 1.77 (2.29), 10 it | 2.12 (2.27), 10 it |
| C20+OSD | 1.52 (3.25), 16 it | 2.31 (3.32), 19 it | 2.95 (3.32), 20 it |
| C30+OSD | 1.79 (4.24), 21 it | 2.83 (4.35), 26 it | 3.78 (4.37), 29 it |
| C50+OSD | 2.30 (6.27), 32 it | 3.87 (6.48), 42 it | 5.36 (6.43), 47 it |
| C100+OSD | 3.51 (11.26), 58 it | 6.39 (11.67), 81 it | 9.28 (11.57), 93 it |
| (15+OSD)x2 | 1.65 (5.37), 14 it | 2.77 (5.53), 18 it | 4.09 (5.52), 23 it |
| (10+OSD)x3 | 1.66 (6.47), 11 it | 2.95 (6.70), 15 it | 4.59 (6.66), 21 it |
| (5+OSD)x6 | 1.92 (9.82), 7 it | 3.76 (10.17), 12 it | 6.40 (10.08), 19 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 1976, 'O1': 690, 'O2': 30}; (10+OSD)x3 {'B1': 1708, 'O1': 949, 'O2': 45, 'O3': 9}; (5+OSD)x6 {'B1': 1121, 'O1': 1460, 'O2': 95, 'O3': 24, 'O4': 18, 'O5': 6, 'O6': 1}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_ccir_n16_none.tsv', 161, 1, '(10+OSD)x3', 'o', 1), ('sched_ccir_n16_none.tsv', 161, 1, '(5+OSD)x6', 'o', 2), ('sched_ccir_n16_none.tsv', 161, 1, 'C10+OSD', 'o', 1), ('sched_ccir_n16_none.tsv', 504, 3, 'BP100', 'b', 1), ('sched_ccir_n16_none.tsv', 504, 3, 'C100+OSD', 'b', 1), ('sched_ccir_n16_none.tsv', 606, 4, '(10+OSD)x3', 'o', 3), ('sched_ccir_n16_none.tsv', 606, 4, '(15+OSD)x2', 'o', 2), ('sched_ccir_n16_none.tsv', 606, 4, '(5+OSD)x6', 'o', 5), ('sched_ccir_n16_none.tsv', 606, 4, 'C30+OSD', 'o', 1), ('sched_ccir_n20_none.tsv', 1398, 1, 'BP100', 'b', 1), ('sched_ccir_n20_none.tsv', 1398, 1, 'C100+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 6 / 286; BP100 vs C10+OSD: 0 / 356; BP100 vs C30+OSD: 0 / 370; C30+OSD vs (10+OSD)x3: 0 / 40; C30+OSD vs (5+OSD)x6: 0 / 54; C30+OSD vs (15+OSD)x2: 0 / 25; C30+OSD vs C100+OSD: 18 / 28; C50+OSD vs C100+OSD: 16 / 18; (10+OSD)x3 vs C100+OSD: 49 / 19; BP100 vs C100+OSD: 0 / 380; (10+OSD)x3 vs (5+OSD)x6: 0 / 14; (5+OSD)x6 vs C100+OSD: 58 / 14

### CCIR Poor, ACCEPT81 pinned from the start of BP

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 93.4 / 85.9 / 65.8 | 0.0 / 0.0 / 0.0 | 2.96 | 7.03 | 0.00 | 0 | 0/13944 | 0, 1 | 0/706 |
| C5+OSD | 98.7 / 97.1 / 95.8 | 22.3 / 48.1 / 75.1 | 0.71 | 1.00 | 0.41 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 98.8 / 98.0 / 96.4 | 10.2 / 23.9 / 52.5 | 0.92 | 1.46 | 0.24 | 0 | 0/13944 | 1, 2 | 0/706 |
| C20+OSD | 98.9 / 98.0 / 96.4 | 6.3 / 15.8 / 37.6 | 1.24 | 2.35 | 0.17 | 0 | 1/13944 | 1, 2 | 0/706 |
| C30+OSD | 98.8 / 97.7 / 96.8 | 5.7 / 13.1 / 33.6 | 1.50 | 3.22 | 0.15 | 0 | 0/13944 | 1, 2 | 0/706 |
| C50+OSD | 98.7 / 97.6 / 96.8 | 5.4 / 12.2 / 32.1 | 1.96 | 4.88 | 0.14 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 98.7 / 97.6 / 96.8 | 5.2 / 11.7 / 31.1 | 3.03 | 8.81 | 0.14 | 0 | 0/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 98.9 / 98.2 / 97.0 | 7.4 / 19.1 / 42.8 | 1.14 | 3.77 | 0.21 | 0 | 0/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 99.0 / 98.1 / 97.3 | 10.4 / 24.0 / 53.4 | 0.97 | 4.14 | 0.27 | 0 | 1/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 99.0 / 98.3 / 97.4 | 22.6 / 49.2 / 76.8 | 0.78 | 5.38 | 0.50 | 0 | 1/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 2.14 (6.54), 56 it | 3.41 (7.28), 79 it | 4.66 (7.17), 92 it |
| C5+OSD | 0.61 (0.98), 5 it | 0.77 (1.00), 5 it | 0.91 (1.00), 5 it |
| C10+OSD | 0.78 (1.42), 9 it | 0.99 (1.47), 10 it | 1.20 (1.48), 10 it |
| C20+OSD | 0.99 (2.31), 15 it | 1.38 (2.40), 18 it | 1.73 (2.35), 19 it |
| C30+OSD | 1.17 (3.12), 20 it | 1.69 (3.32), 25 it | 2.20 (3.22), 28 it |
| C50+OSD | 1.46 (4.70), 30 it | 2.23 (5.01), 41 it | 3.01 (4.95), 47 it |
| C100+OSD | 2.18 (8.35), 56 it | 3.48 (9.22), 79 it | 4.82 (8.94), 92 it |
| (15+OSD)x2 | 0.94 (3.80), 12 it | 1.25 (3.79), 14 it | 1.56 (3.73), 15 it |
| (10+OSD)x3 | 0.82 (4.13), 9 it | 1.06 (4.20), 10 it | 1.29 (4.09), 11 it |
| (5+OSD)x6 | 0.65 (5.32), 5 it | 0.86 (5.50), 5 it | 1.04 (5.33), 6 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2827, 'O1': 596, 'O2': 6}; (10+OSD)x3 {'B1': 2657, 'O1': 764, 'O2': 8, 'O3': 2}; (5+OSD)x6 {'B1': 2040, 'O1': 1367, 'O2': 20, 'O3': 5, 'O4': 1, 'O6': 1}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): [('sched_ccir_n20_ACCEPT81.tsv', 104, 1, '(10+OSD)x3', 'b', 2), ('sched_ccir_n20_ACCEPT81.tsv', 104, 1, '(5+OSD)x6', 'b', 4), ('sched_ccir_n20_ACCEPT81.tsv', 104, 1, 'C20+OSD', 'b', 1)]

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 0 / 403; BP100 vs C10+OSD: 0 / 417; BP100 vs C30+OSD: 0 / 418; C30+OSD vs (10+OSD)x3: 0 / 9; C30+OSD vs (5+OSD)x6: 0 / 12; C30+OSD vs (15+OSD)x2: 0 / 7; C30+OSD vs C100+OSD: 9 / 5; C50+OSD vs C100+OSD: 3 / 2; (10+OSD)x3 vs C100+OSD: 15 / 2; BP100 vs C100+OSD: 0 / 414; (10+OSD)x3 vs (5+OSD)x6: 0 / 3; (5+OSD)x6 vs C100+OSD: 18 / 2

### CCIR Poor, POLL37 pinned from the start of BP

SNR3k -9.2 / -11.3 / -13.2 dB; frames reaching the decoder 1893 / 930 / 663. Delivered and by-OSD in % of those frames, per point. CPU, OSD runs and CRC checks: per frame, all three points pooled. Controls: sign-randomised LLRs, pooled; garbage: wrong-place captures, pooled.

| schedule | delivered % | by OSD % | CPU ms/frame mean | CPU ms, frames failing all | OSD runs/frame | wrong frames passing CRC (real) | control: false acc./trials | control: OSD runs, CRC checks per trial | garbage: false acc./captures |
|---|---|---|---|---|---|---|---|---|---|
| BP100 | 89.2 / 72.4 / 42.7 | 0.0 / 0.0 / 0.0 | 4.03 | 9.27 | 0.00 | 0 | 0/13944 | 0, 1 | 0/706 |
| C5+OSD | 94.5 / 85.8 / 62.4 | 34.0 / 57.6 / 55.8 | 1.00 | 1.36 | 0.58 | 0 | 0/13944 | 1, 2 | 0/706 |
| C10+OSD | 94.5 / 86.8 / 65.8 | 16.1 / 34.2 / 44.5 | 1.21 | 1.87 | 0.39 | 0 | 0/13944 | 1, 2 | 0/706 |
| C20+OSD | 94.8 / 87.2 / 68.0 | 8.9 / 22.9 / 33.5 | 1.60 | 2.86 | 0.30 | 0 | 0/13944 | 1, 2 | 0/706 |
| C30+OSD | 94.9 / 87.0 / 68.5 | 7.5 / 19.2 / 30.3 | 1.96 | 3.86 | 0.27 | 0 | 0/13944 | 1, 2 | 0/706 |
| C50+OSD | 95.0 / 87.6 / 68.6 | 6.4 / 17.1 / 27.5 | 2.63 | 5.85 | 0.25 | 0 | 0/13944 | 1, 2 | 0/706 |
| C100+OSD | 95.0 / 87.4 / 68.6 | 5.9 / 15.1 / 25.9 | 4.21 | 10.79 | 0.24 | 0 | 0/13944 | 1, 2 | 0/706 |
| (15+OSD)x2 | 95.1 / 87.4 / 69.7 | 10.9 / 26.6 / 40.1 | 1.71 | 4.66 | 0.45 | 0 | 0/13944 | 2, 4 | 0/706 |
| (10+OSD)x3 | 95.2 / 87.8 / 70.6 | 16.9 / 35.3 / 49.3 | 1.65 | 5.43 | 0.64 | 0 | 0/13944 | 3, 6 | 0/706 |
| (5+OSD)x6 | 95.4 / 88.3 / 70.9 | 34.9 / 60.1 / 64.3 | 1.77 | 7.74 | 1.19 | 0 | 0/13944 | 6, 12 | 0/706 |

Per point, CPU ms/frame mean (failing all) and mean BP iterations:

| schedule | -9.2 dB | -11.3 dB | -13.2 dB |
|---|---|---|---|
| BP100 | 2.68 (8.80), 57 it | 4.68 (9.22), 80 it | 6.97 (9.56), 92 it |
| C5+OSD | 0.83 (1.33), 5 it | 1.13 (1.37), 5 it | 1.30 (1.37), 5 it |
| C10+OSD | 0.98 (1.82), 9 it | 1.34 (1.87), 10 it | 1.66 (1.89), 10 it |
| C20+OSD | 1.23 (2.79), 15 it | 1.81 (2.88), 18 it | 2.36 (2.89), 20 it |
| C30+OSD | 1.45 (3.77), 21 it | 2.25 (3.88), 26 it | 3.03 (3.90), 29 it |
| C50+OSD | 1.84 (5.67), 31 it | 3.03 (5.88), 41 it | 4.32 (5.92), 47 it |
| C100+OSD | 2.77 (10.41), 57 it | 4.88 (10.84), 80 it | 7.41 (10.94), 92 it |
| (15+OSD)x2 | 1.24 (4.53), 13 it | 1.89 (4.66), 16 it | 2.79 (4.72), 20 it |
| (10+OSD)x3 | 1.17 (5.28), 10 it | 1.81 (5.50), 12 it | 2.82 (5.47), 16 it |
| (5+OSD)x6 | 1.14 (7.53), 6 it | 1.93 (7.81), 8 it | 3.37 (7.81), 13 it |

Deliveries by round (B = BP's decisions pass the CRC, O = OSD's candidate does; summed over the three points): (15+OSD)x2 {'B1': 2356, 'O1': 697, 'O2': 23}; (10+OSD)x3 {'B1': 2114, 'O1': 918, 'O2': 43, 'O3': 13}; (5+OSD)x6 {'B1': 1451, 'O1': 1549, 'O2': 55, 'O3': 23, 'O4': 10, 'O5': 3, 'O6': 5}

Control false accepts (file, frame, control#, schedule, b = BP's decisions / o = OSD's candidate, round): []

Real-frame false accepts (file, frame, class 0 frame / 1 garbage capture, schedule, b/o, round): []

Paired, frames delivered by one schedule and not the other (three points pooled): BP100 vs C5+OSD: 4 / 360; BP100 vs C10+OSD: 2 / 390; BP100 vs C30+OSD: 0 / 415; C30+OSD vs (10+OSD)x3: 0 / 29; C30+OSD vs (5+OSD)x6: 0 / 37; C30+OSD vs (15+OSD)x2: 0 / 17; C30+OSD vs C100+OSD: 11 / 19; C50+OSD vs C100+OSD: 10 / 9; (10+OSD)x3 vs C100+OSD: 32 / 11; BP100 vs C100+OSD: 0 / 423; (10+OSD)x3 vs (5+OSD)x6: 0 / 8; (5+OSD)x6 vs C100+OSD: 37 / 8

### Cross-checks and the previous chain

| point | frames | BP100 ok | BP100 fail | C100+OSD: OSD recovers (% of BP fails) | prev chain POLL37: BP, then BP with pins, then OSD (% of BP fails) | same, ACCEPT81 | pins from start, C100+OSD POLL37 (% of BP fails) | same, ACCEPT81 | frames unpinned BP decodes but pinned BP100 does not (POLL37, ACCEPT81) |
|---|---|---|---|---|---|---|---|---|---|
| AWGN -12 | 1492 | 1163 | 329 | 55.6 | 79.6 | 96.0 | 79.6 (net) | 96.0 (net) | 3, 1 |
| AWGN -13 | 1109 | 325 | 784 | 45.4 | 80.4 | 96.0 | 80.4 (net) | 96.0 (net) | 2, 0 |
| AWGN -14 | 326 | 12 | 314 | 8.0 | 51.9 | 93.6 | 51.9 (net) | 93.6 (net) | 0, 0 |
| CCIR Poor -9.2 | 1893 | 1572 | 321 | 42.1 | 70.7 | 92.2 | 70.7 (net) | 92.2 (net) | 2, 1 |
| CCIR Poor -11.3 | 930 | 552 | 378 | 34.4 | 69.0 | 94.2 | 69.0 (net) | 94.2 (net) | 1, 0 |
| CCIR Poor -13.2 | 663 | 177 | 486 | 23.7 | 57.2 | 95.7 | 57.2 (net) | 95.7 (net) | 2, 0 |

### False-accept exposure, all conditions pooled

Sign-randomised controls (4 per frame) and garbage captures. Expected = CRC checks x 2^-16. A false accept seen at one BP checkpoint is counted by every schedule that checks there.

| schedule | control trials | CRC checks (BP + OSD) | expected false accepts | observed (by BP's decisions / by OSD) | garbage captures | garbage CRC checks | garbage false accepts | real frames: wrong frames passing CRC |
|---|---|---|---|---|---|---|---|---|
| BP100 | 76956 | 76956 | 1.2 | 2 / 0 | 2910 | 2910 | 0 | 0 |
| C5+OSD | 76956 | 153910 | 2.3 | 2 / 0 | 2910 | 5820 | 0 | 0 |
| C10+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C20+OSD | 76956 | 153911 | 2.3 | 1 / 2 | 2910 | 5820 | 0 | 0 |
| C30+OSD | 76956 | 153912 | 2.3 | 0 / 1 | 2910 | 5820 | 0 | 0 |
| C50+OSD | 76956 | 153911 | 2.3 | 1 / 1 | 2910 | 5820 | 0 | 0 |
| C100+OSD | 76956 | 153910 | 2.3 | 2 / 1 | 2910 | 5820 | 0 | 0 |
| (15+OSD)x2 | 76956 | 307820 | 4.7 | 0 / 3 | 2910 | 11456 | 0 | 0 |
| (10+OSD)x3 | 76956 | 461725 | 7.0 | 1 / 4 | 2910 | 17104 | 0 | 0 |
| (5+OSD)x6 | 76956 | 923423 | 14.1 | 3 / 4 | 2910 | 33952 | 0 | 1 |

Distinct control trials with a false accept in any schedule: 10 of 76956.
