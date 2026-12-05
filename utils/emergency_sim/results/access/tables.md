
### Per-operator outcome and delivery, interference off


**N = 50** (200 runs a row, 10,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 12 | 50 (50-50) | 0.3 % |
| legacy, perfect list | 99.9 % | 99.9 % | 0.1 % | 2 / 7 | 9 / 21 | 50 (50-50) | 0.2 % |
| legacy, fresh list | 99.9 % | 100.0 % | 0.0 % | 2 / 7 | 9 / 22 | 50 (50-50) | 0.2 % |
| legacy, week list | 99.8 % | 99.9 % | 0.1 % | 3 / 8 | 10 / 25 | 50 (50-50) | 0.3 % |
| legacy, month list | 96.5 % | 97.0 % | 3.0 % | 4 / 12 | 14 / 34 | 49 (46-50) | 0.2 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 2 / 7 | 50 (50-50) | 0.1 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 7 | 50 (50-50) | 0.1 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 4 / 11 | 50 (50-50) | 0.1 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 10 | 50 (50-50) | 0.1 % |

**N = 200** (200 runs a row, 40,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 13 | 200 (200-200) | 1.1 % |
| legacy, perfect list | 99.6 % | 99.7 % | 0.3 % | 3 / 9 | 12 / 26 | 199 (198-200) | 1.0 % |
| legacy, fresh list | 99.4 % | 99.5 % | 0.5 % | 3 / 9 | 12 / 27 | 199 (198-200) | 1.0 % |
| legacy, week list | 98.6 % | 98.9 % | 1.1 % | 4 / 10 | 12 / 30 | 198 (195-200) | 1.0 % |
| legacy, month list | 90.3 % | 91.1 % | 8.9 % | 5 / 15 | 17 / 40 | 183 (170-194) | 0.9 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 2 / 7 | 200 (200-200) | 0.4 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 7 | 200 (200-200) | 0.5 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 10 | 200 (200-200) | 0.5 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 10 | 200 (200-200) | 0.5 % |

**N = 1000** (200 runs a row, 200,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 7 / 15 | 1,000 (1,000-1,000) | 5.5 % |
| legacy, perfect list | 86.0 % | 87.0 % | 13.0 % | 6 / 16 | 19 / 43 | 870 (859-884) | 4.7 % |
| legacy, fresh list | 84.4 % | 85.5 % | 14.5 % | 6 / 16 | 19 / 44 | 855 (838-873) | 4.6 % |
| legacy, week list | 79.4 % | 80.6 % | 19.4 % | 7 / 17 | 20 / 45 | 808 (777-835) | 4.3 % |
| legacy, month list | 58.7 % | 60.1 % | 39.9 % | 8 / 18 | 24 / 49 | 602 (537-662) | 3.2 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 8 | 1,000 (1,000-1,000) | 2.5 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 4 / 9 | 1,000 (1,000-1,000) | 3.0 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 11 | 1,000 (1,000-1,000) | 2.6 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 4 / 12 | 1,000 (1,000-1,000) | 3.1 % |

**N = 5000** (200 runs a row, 1,000,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 80.2 % | 81.6 % | 18.4 % | 7 / 17 | 20 / 46 | 4,078 (4,048-4,113) | 22.5 % |
| legacy, perfect list | 38.6 % | 39.9 % | 60.1 % | 9 / 18 | 26 / 51 | 1,996 (1,961-2,025) | 11.3 % |
| legacy, fresh list | 37.3 % | 38.6 % | 61.4 % | 9 / 18 | 26 / 51 | 1,932 (1,885-1,977) | 10.9 % |
| legacy, week list | 33.9 % | 35.1 % | 64.9 % | 10 / 18 | 27 / 52 | 1,763 (1,683-1,822) | 10.0 % |
| legacy, month list | 22.6 % | 23.6 % | 76.4 % | 10 / 19 | 28 / 53 | 1,179 (1,072-1,292) | 6.7 % |
| calling, all, fresh | 88.7 % | 89.2 % | 10.8 % | 5 / 15 | 15 / 39 | 4,457 (4,403-4,515) | 22.8 % |
| calling, all, month | 57.1 % | 58.0 % | 42.0 % | 8 / 18 | 22 / 47 | 2,899 (2,773-3,019) | 15.3 % |
| calling, continent, fresh | 86.9 % | 87.4 % | 12.6 % | 5 / 15 | 15 / 40 | 4,372 (4,303-4,431) | 22.5 % |
| calling, continent, month | 54.5 % | 55.4 % | 44.6 % | 8 / 18 | 22 / 48 | 2,767 (2,652-2,900) | 15.2 % |

### Why attempts failed, interference off

Left: mean share of the failed attempts of a run, by cause. Right: operator time lost to failed attempts (call, or knock plus waiting for an answer), hours per run, by cause. Blank = none.


**N = 50**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 92.1 % | 7.9 % | - | - | - | - | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 73.2 % | 25.3 % | 1.5 % | - | - | - | - | | - | 0.7 | 0.2 | 0.0 | - | - | - | - |
| legacy, fresh list | 5.3 % | 69.1 % | 24.1 % | 1.5 % | - | - | - | - | | 0.1 | 0.7 | 0.2 | 0.0 | - | - | - | - |
| legacy, week list | 18.5 % | 58.6 % | 21.6 % | 1.2 % | - | - | - | - | | 0.2 | 0.7 | 0.2 | 0.0 | - | - | - | - |
| legacy, month list | 53.5 % | 32.5 % | 13.2 % | 0.7 % | - | - | - | - | | 1.1 | 0.7 | 0.2 | 0.0 | - | - | - | - |
| calling, all, fresh | - | 32.6 % | - | - | - | - | 67.4 % | - | | - | 0.0 | - | - | - | - | 0.1 | - |
| calling, all, month | - | 35.4 % | 0.1 % | - | - | - | 64.5 % | - | | - | 0.0 | 0.0 | - | - | - | 0.1 | - |
| calling, continent, fresh | - | 58.1 % | 1.2 % | - | - | - | 40.6 % | - | | - | 0.1 | 0.0 | - | - | - | 0.1 | - |
| calling, continent, month | - | 60.8 % | 1.6 % | - | - | - | 37.7 % | - | | - | 0.1 | 0.0 | - | - | - | 0.1 | - |

**N = 200**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 93.3 % | 6.7 % | - | - | - | - | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 66.4 % | 32.5 % | 1.2 % | - | - | - | - | | - | 3.4 | 1.2 | 0.1 | - | - | - | - |
| legacy, fresh list | 4.8 % | 62.8 % | 31.2 % | 1.1 % | - | - | - | - | | 0.3 | 3.4 | 1.2 | 0.1 | - | - | - | - |
| legacy, week list | 16.8 % | 54.2 % | 28.0 % | 1.0 % | - | - | - | - | | 1.1 | 3.5 | 1.3 | 0.1 | - | - | - | - |
| legacy, month list | 50.5 % | 30.8 % | 18.2 % | 0.5 % | - | - | - | - | | 6.0 | 3.6 | 1.5 | 0.1 | - | - | - | - |
| calling, all, fresh | - | 33.3 % | 0.1 % | - | - | - | 66.7 % | - | | - | 0.2 | 0.0 | - | - | - | 0.4 | - |
| calling, all, month | - | 35.3 % | 1.0 % | - | - | 0.0 % | 63.6 % | - | | - | 0.2 | 0.0 | - | - | 0.0 | 0.3 | - |
| calling, continent, fresh | - | 59.4 % | 1.6 % | - | - | 0.0 % | 39.0 % | - | | - | 0.5 | 0.0 | - | - | 0.0 | 0.3 | - |
| calling, continent, month | - | 61.1 % | 2.5 % | - | - | 0.0 % | 36.4 % | - | | - | 0.5 | 0.0 | - | - | 0.0 | 0.3 | - |

**N = 1000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 96.2 % | 3.8 % | - | - | - | - | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 54.5 % | 45.0 % | 0.4 % | - | - | - | - | | - | 37.3 | 21.6 | 0.3 | - | - | - | - |
| legacy, fresh list | 4.0 % | 52.3 % | 43.3 % | 0.4 % | - | - | - | - | | 2.9 | 37.3 | 21.6 | 0.3 | - | - | - | - |
| legacy, week list | 14.5 % | 46.3 % | 38.8 % | 0.4 % | - | - | - | - | | 11.6 | 36.7 | 21.5 | 0.3 | - | - | - | - |
| legacy, month list | 46.8 % | 28.0 % | 25.0 % | 0.2 % | - | - | - | - | | 50.2 | 29.9 | 18.5 | 0.2 | - | - | - | - |
| calling, all, fresh | - | 35.2 % | 2.9 % | - | - | 0.0 % | 61.9 % | - | | - | 0.9 | 0.1 | - | - | 0.0 | 1.5 | - |
| calling, all, month | - | 35.5 % | 16.8 % | - | - | 0.2 % | 47.5 % | - | | - | 0.9 | 0.4 | - | - | 0.0 | 1.1 | - |
| calling, continent, fresh | - | 60.4 % | 5.3 % | - | - | 0.1 % | 34.2 % | - | | - | 2.6 | 0.2 | - | - | 0.0 | 1.5 | - |
| calling, continent, month | - | 59.3 % | 13.9 % | - | - | 0.2 % | 26.6 % | - | | - | 2.6 | 0.6 | - | - | 0.0 | 1.2 | - |

**N = 5000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 99.6 % | 0.4 % | - | - | - | - | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 50.4 % | 49.5 % | 0.1 % | - | - | - | - | | - | 325.4 | 224.0 | 0.8 | - | - | - | - |
| legacy, fresh list | 3.7 % | 48.5 % | 47.7 % | 0.1 % | - | - | - | - | | 24.4 | 316.1 | 217.8 | 0.8 | - | - | - | - |
| legacy, week list | 13.7 % | 43.4 % | 42.8 % | 0.1 % | - | - | - | - | | 91.8 | 290.7 | 201.0 | 0.7 | - | - | - | - |
| legacy, month list | 45.3 % | 27.1 % | 27.6 % | 0.1 % | - | - | - | - | | 329.3 | 196.6 | 139.9 | 0.5 | - | - | - | - |
| calling, all, fresh | - | 14.4 % | 76.9 % | - | - | 8.0 % | 0.7 % | - | | - | 22.5 | 120.0 | - | - | 12.5 | 1.1 | - |
| calling, all, month | - | 13.5 % | 64.4 % | - | - | 22.0 % | 0.1 % | - | | - | 38.4 | 183.6 | - | - | 62.7 | 0.4 | - |
| calling, continent, fresh | - | 34.6 % | 60.6 % | - | - | 4.1 % | 0.8 % | - | | - | 57.6 | 100.9 | - | - | 6.8 | 1.4 | - |
| calling, continent, month | - | 32.3 % | 55.3 % | - | - | 11.4 % | 1.0 % | - | | - | 94.7 | 161.9 | - | - | 33.5 | 2.8 | - |

### The calling channel and wasted airtime, interference off

Mean per run. Occupancy = fraction of the 6 h with any knock, answer or CALL on a calling channel (the busiest channel / the mean over the channels used). Double grant = knocks answered by two or more gateways, of the knocks with any answer (pooled over runs). Wasted airtime = transmitted hours that carried no session (failed calls, failed knocks, answers the client did not take).


**N = 50**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 151 | - | - | - | 0.8 | 538 / 1273 |
| legacy, fresh list | 157 | - | - | - | 0.9 | 555 / 1307 |
| legacy, week list | 179 | - | - | - | 1.1 | 627 / 1474 |
| legacy, month list | 290 | - | - | - | 2.0 | 816 / 2065 |
| calling, all, fresh | 82 | 0.4 % / 0.2 % | 45.3 % | 1.46 | 0.0 | 144 / 445 |
| calling, all, month | 78 | 0.4 % / 0.2 % | 37.8 % | 1.38 | 0.0 | 157 / 435 |
| calling, continent, fresh | 101 | 0.3 % / 0.1 % | 44.4 % | 1.44 | 0.0 | 233 / 635 |
| calling, continent, month | 96 | 0.3 % / 0.1 % | 35.2 % | 1.35 | 0.0 | 250 / 614 |

**N = 200**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 753 | - | - | - | 4.6 | 691 / 1558 |
| legacy, fresh list | 794 | - | - | - | 5.0 | 709 / 1611 |
| legacy, week list | 915 | - | - | - | 6.0 | 716 / 1799 |
| legacy, month list | 1,518 | - | - | - | 11.1 | 997 / 2428 |
| calling, all, fresh | 321 | 1.3 % / 0.6 % | 42.4 % | 1.43 | 0.0 | 144 / 443 |
| calling, all, month | 307 | 1.3 % / 0.6 % | 36.2 % | 1.36 | 0.0 | 167 / 440 |
| calling, continent, fresh | 398 | 1.1 % / 0.2 % | 41.2 % | 1.42 | 0.0 | 234 / 627 |
| calling, continent, month | 387 | 1.2 % / 0.2 % | 34.7 % | 1.35 | 0.0 | 251 / 626 |

**N = 1000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 7,981 | - | - | - | 59.3 | 1111 / 2589 |
| legacy, fresh list | 8,308 | - | - | - | 62.1 | 1138 / 2624 |
| legacy, week list | 9,225 | - | - | - | 70.2 | 1211 / 2709 |
| legacy, month list | 12,457 | - | - | - | 98.8 | 1413 / 2927 |
| calling, all, fresh | 1,556 | 5.7 % / 2.7 % | 36.4 % | 1.37 | 0.1 | 177 / 452 |
| calling, all, month | 1,548 | 6.0 % / 2.8 % | 27.7 % | 1.29 | 0.1 | 252 / 516 |
| calling, continent, fresh | 1,968 | 5.1 % / 0.8 % | 35.2 % | 1.36 | 0.2 | 251 / 639 |
| calling, continent, month | 2,003 | 5.5 % / 0.8 % | 26.7 % | 1.28 | 0.2 | 260 / 703 |

**N = 5000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 68,019 | - | - | - | 550.2 | 1563 / 3068 |
| legacy, fresh list | 69,019 | - | - | - | 559.1 | 1564 / 3076 |
| legacy, week list | 71,868 | - | - | - | 584.3 | 1591 / 3097 |
| legacy, month list | 81,136 | - | - | - | 666.3 | 1658 / 3165 |
| calling, all, fresh | 40,032 | 33.3 % / 16.8 % | 6.2 % | 1.07 | 7.9 | 877 / 2337 |
| calling, all, month | 67,866 | 33.8 % / 19.7 % | 3.0 % | 1.03 | 14.4 | 1295 / 2829 |
| calling, continent, fresh | 42,347 | 31.6 % / 5.0 % | 7.1 % | 1.08 | 8.5 | 921 / 2393 |
| calling, continent, month | 69,507 | 31.0 % / 6.0 % | 3.3 % | 1.04 | 14.8 | 1330 / 2853 |

### Per-operator outcome and delivery, interference on (p_detect_busy 0.5, capture 6 dB)


**N = 50** (200 runs a row, 10,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 6 / 14 | 50 (50-50) | 0.3 % |
| legacy, perfect list | 99.8 % | 99.9 % | 0.1 % | 3 / 8 | 10 / 24 | 50 (50-50) | 0.3 % |
| legacy, fresh list | 99.7 % | 99.8 % | 0.2 % | 3 / 8 | 11 / 25 | 50 (49-50) | 0.3 % |
| legacy, week list | 99.4 % | 99.6 % | 0.4 % | 3 / 9 | 11 / 27 | 50 (49-50) | 0.3 % |
| legacy, month list | 94.5 % | 95.1 % | 4.9 % | 5 / 13 | 15 / 37 | 48 (44-50) | 0.2 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 2 / 7 | 50 (50-50) | 0.1 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 7 | 50 (50-50) | 0.1 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 4 / 11 | 50 (50-50) | 0.1 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 10 | 50 (50-50) | 0.1 % |

**N = 200** (200 runs a row, 40,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 8 / 19 | 200 (200-200) | 1.2 % |
| legacy, perfect list | 96.2 % | 96.9 % | 3.1 % | 4 / 13 | 14 / 37 | 194 (190-197) | 1.1 % |
| legacy, fresh list | 95.6 % | 96.4 % | 3.6 % | 5 / 13 | 15 / 38 | 193 (189-196) | 1.0 % |
| legacy, week list | 93.4 % | 94.2 % | 5.8 % | 5 / 14 | 16 / 40 | 189 (183-194) | 1.0 % |
| legacy, month list | 78.4 % | 79.8 % | 20.2 % | 7 / 17 | 20 / 46 | 161 (144-175) | 0.9 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 3 / 8 | 200 (200-200) | 0.5 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 4 / 8 | 200 (200-200) | 0.5 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 4 / 11 | 200 (200-200) | 0.5 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 1 / 4 | 4 / 11 | 200 (200-200) | 0.6 % |

**N = 1000** (200 runs a row, 200,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 80.0 % | 81.8 % | 18.2 % | 6 / 16 | 20 / 47 | 817 (801-837) | 5.3 % |
| legacy, perfect list | 52.6 % | 54.4 % | 45.6 % | 9 / 18 | 25 / 51 | 544 (526-562) | 3.3 % |
| legacy, fresh list | 51.2 % | 52.9 % | 47.1 % | 9 / 18 | 25 / 51 | 529 (510-551) | 3.2 % |
| legacy, week list | 46.8 % | 48.6 % | 51.4 % | 9 / 18 | 26 / 52 | 490 (447-516) | 2.9 % |
| legacy, month list | 32.5 % | 33.9 % | 66.1 % | 10 / 18 | 27 / 53 | 341 (293-383) | 2.0 % |
| calling, all, fresh | 100.0 % | 100.0 % | 0.0 % | 1 / 3 | 5 / 12 | 1,000 (1,000-1,000) | 4.0 % |
| calling, all, month | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 6 / 16 | 1,000 (1,000-1,000) | 5.2 % |
| calling, continent, fresh | 100.0 % | 100.0 % | 0.0 % | 2 / 4 | 5 / 15 | 1,000 (1,000-1,000) | 4.2 % |
| calling, continent, month | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 7 / 19 | 1,000 (1,000-1,000) | 5.3 % |

**N = 5000** (200 runs a row, 1,000,000 operators pooled)

| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | delivered per run, median (10th-90th) | mean gateway utilisation |
|---|---|---|---|---|---|---|---|
| oracle | 17.0 % | 18.5 % | 81.5 % | 10 / 19 | 30 / 58 | 926 (905-945) | 7.0 % |
| legacy, perfect list | 16.3 % | 17.5 % | 82.5 % | 10 / 19 | 30 / 56 | 874 (853-897) | 6.1 % |
| legacy, fresh list | 15.8 % | 16.9 % | 83.1 % | 10 / 19 | 30 / 56 | 845 (813-874) | 5.9 % |
| legacy, week list | 14.3 % | 15.3 % | 84.7 % | 10 / 19 | 30 / 56 | 766 (723-806) | 5.3 % |
| legacy, month list | 9.4 % | 10.1 % | 89.9 % | 10 / 19 | 30 / 57 | 503 (445-568) | 3.5 % |
| calling, all, fresh | 61.0 % | 62.5 % | 37.5 % | 8 / 18 | 23 / 50 | 3,128 (3,080-3,172) | 25.4 % |
| calling, all, month | 40.9 % | 42.3 % | 57.7 % | 9 / 18 | 25 / 52 | 2,114 (2,026-2,196) | 15.9 % |
| calling, continent, fresh | 58.3 % | 59.9 % | 40.1 % | 8 / 18 | 24 / 50 | 2,996 (2,948-3,040) | 25.1 % |
| calling, continent, month | 38.9 % | 40.2 % | 59.8 % | 9 / 18 | 26 / 52 | 2,010 (1,926-2,095) | 15.7 % |

### Why attempts failed, interference on (p_detect_busy 0.5, capture 6 dB)

Left: mean share of the failed attempts of a run, by cause. Right: operator time lost to failed attempts (call, or knock plus waiting for an answer), hours per run, by cause. Blank = none.


**N = 50**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 68.2 % | 5.7 % | 21.1 % | 2.4 % | - | 2.6 % | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 67.7 % | 21.4 % | 1.3 % | 8.0 % | 0.8 % | - | 0.7 % | | - | 0.7 | 0.2 | 0.0 | 0.1 | 0.0 | - | 0.1 |
| legacy, fresh list | 4.5 % | 64.0 % | 20.7 % | 1.4 % | 8.1 % | 0.7 % | - | 0.6 % | | 0.1 | 0.7 | 0.2 | 0.0 | 0.1 | 0.0 | - | 0.1 |
| legacy, week list | 16.6 % | 55.2 % | 17.9 % | 1.1 % | 7.9 % | 0.8 % | - | 0.5 % | | 0.2 | 0.7 | 0.2 | 0.0 | 0.1 | 0.0 | - | 0.1 |
| legacy, month list | 49.4 % | 30.8 % | 11.1 % | 0.7 % | 7.2 % | 0.7 % | - | 0.2 % | | 1.2 | 0.7 | 0.2 | 0.0 | 0.2 | 0.0 | - | 0.1 |
| calling, all, fresh | - | 32.6 % | - | - | - | - | 67.4 % | 0.1 % | | - | 0.0 | - | - | - | - | 0.1 | 0.0 |
| calling, all, month | - | 35.1 % | 0.1 % | - | - | - | 64.6 % | 0.2 % | | - | 0.0 | 0.0 | - | - | - | 0.1 | 0.0 |
| calling, continent, fresh | - | 57.9 % | 1.2 % | - | - | - | 40.8 % | 0.0 % | | - | 0.1 | 0.0 | - | - | - | 0.1 | 0.0 |
| calling, continent, month | - | 60.9 % | 1.5 % | - | - | - | 37.4 % | 0.1 % | | - | 0.1 | 0.0 | - | - | - | 0.1 | 0.0 |

**N = 200**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 40.2 % | 3.0 % | 44.9 % | 7.4 % | - | 4.6 % | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 52.9 % | 20.2 % | 0.8 % | 22.0 % | 3.0 % | - | 1.1 % | | - | 4.6 | 1.5 | 0.1 | 1.9 | 0.3 | - | 1.0 |
| legacy, fresh list | 3.6 % | 50.6 % | 19.3 % | 0.8 % | 21.9 % | 2.9 % | - | 1.1 % | | 0.3 | 4.6 | 1.5 | 0.1 | 2.0 | 0.3 | - | 1.1 |
| legacy, week list | 12.6 % | 44.1 % | 17.5 % | 0.7 % | 21.5 % | 2.8 % | - | 0.8 % | | 1.3 | 4.6 | 1.5 | 0.1 | 2.2 | 0.3 | - | 0.9 |
| legacy, month list | 39.4 % | 25.6 % | 11.3 % | 0.4 % | 20.8 % | 2.1 % | - | 0.3 % | | 6.4 | 4.1 | 1.6 | 0.1 | 3.3 | 0.3 | - | 0.6 |
| calling, all, fresh | - | 32.9 % | 0.1 % | - | - | 0.0 % | 66.7 % | 0.4 % | | - | 0.2 | 0.0 | - | - | 0.0 | 0.4 | 0.0 |
| calling, all, month | - | 35.1 % | 1.1 % | - | - | 0.0 % | 62.4 % | 1.3 % | | - | 0.2 | 0.0 | - | - | 0.0 | 0.3 | 0.1 |
| calling, continent, fresh | - | 58.6 % | 1.6 % | - | - | 0.0 % | 39.6 % | 0.3 % | | - | 0.5 | 0.0 | - | - | 0.0 | 0.3 | 0.0 |
| calling, continent, month | - | 60.3 % | 2.6 % | - | - | 0.0 % | 36.0 % | 1.0 % | | - | 0.5 | 0.0 | - | - | 0.0 | 0.3 | 0.1 |

**N = 1000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 24.4 % | 1.2 % | 50.4 % | 23.3 % | - | 0.7 % | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 33.8 % | 18.0 % | 0.4 % | 40.6 % | 6.9 % | - | 0.2 % | | - | 38.3 | 18.7 | 0.5 | 46.0 | 7.9 | - | 3.0 |
| legacy, fresh list | 2.3 % | 32.5 % | 17.4 % | 0.4 % | 40.5 % | 6.7 % | - | 0.2 % | | 2.7 | 37.4 | 18.4 | 0.5 | 46.7 | 7.7 | - | 2.8 |
| legacy, week list | 8.5 % | 28.9 % | 15.6 % | 0.4 % | 40.4 % | 6.1 % | - | 0.2 % | | 10.3 | 34.6 | 17.1 | 0.4 | 48.4 | 7.3 | - | 2.4 |
| legacy, month list | 28.1 % | 17.8 % | 10.1 % | 0.2 % | 39.7 % | 4.0 % | - | 0.1 % | | 38.1 | 24.0 | 12.5 | 0.3 | 53.8 | 5.4 | - | 1.2 |
| calling, all, fresh | - | 30.6 % | 6.8 % | - | - | 0.1 % | 49.9 % | 12.7 % | | - | 0.9 | 0.2 | - | - | 0.0 | 1.5 | 6.0 |
| calling, all, month | - | 24.8 % | 32.6 % | - | - | 0.2 % | 25.5 % | 16.9 % | | - | 1.1 | 1.5 | - | - | 0.0 | 1.1 | 11.6 |
| calling, continent, fresh | - | 55.0 % | 8.0 % | - | - | 0.1 % | 28.5 % | 8.4 % | | - | 2.9 | 0.4 | - | - | 0.0 | 1.5 | 6.7 |
| calling, continent, month | - | 47.9 % | 24.9 % | - | - | 0.2 % | 16.5 % | 10.6 % | | - | 3.5 | 1.8 | - | - | 0.0 | 1.2 | 11.7 |

**N = 5000**

| variant | gateway down | not heard | busy | propagation | channel busy heard | collision | no answer | interference | | gateway down h | not heard h | busy h | propagation h | channel busy heard h | collision h | no answer h | interference h |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| oracle | - | - | 20.3 % | 0.9 % | 50.0 % | 28.8 % | - | 0.0 % | | - | - | - | - | - | - | - | - |
| legacy, perfect list | - | 26.1 % | 17.5 % | 0.3 % | 48.6 % | 7.5 % | - | 0.0 % | | - | 197.0 | 123.2 | 2.3 | 367.1 | 56.6 | - | 1.3 |
| legacy, fresh list | 1.9 % | 25.1 % | 16.8 % | 0.3 % | 48.6 % | 7.2 % | - | 0.0 % | | 14.5 | 190.5 | 119.3 | 2.2 | 368.3 | 54.6 | - | 1.2 |
| legacy, week list | 7.0 % | 22.5 % | 15.1 % | 0.3 % | 48.5 % | 6.5 % | - | 0.0 % | | 53.9 | 172.5 | 108.0 | 2.0 | 371.2 | 49.9 | - | 1.0 |
| legacy, month list | 23.4 % | 14.1 % | 9.8 % | 0.2 % | 48.3 % | 4.2 % | - | 0.0 % | | 184.9 | 111.5 | 72.1 | 1.3 | 380.6 | 33.0 | - | 0.5 |
| calling, all, fresh | - | 13.6 % | 68.9 % | - | - | 14.8 % | 0.4 % | 2.3 % | | - | 36.8 | 186.0 | - | - | 39.9 | 1.0 | 78.0 |
| calling, all, month | - | 13.3 % | 60.6 % | - | - | 25.2 % | 0.1 % | 0.8 % | | - | 44.2 | 201.4 | - | - | 83.8 | 0.3 | 38.3 |
| calling, continent, fresh | - | 32.7 % | 57.3 % | - | - | 7.3 % | 0.4 % | 2.4 % | | - | 91.2 | 159.8 | - | - | 20.3 | 1.2 | 81.7 |
| calling, continent, month | - | 31.9 % | 53.2 % | - | - | 13.0 % | 0.9 % | 0.9 % | | - | 107.9 | 179.9 | - | - | 44.1 | 3.1 | 40.1 |

### The calling channel and wasted airtime, interference on (p_detect_busy 0.5, capture 6 dB)

Mean per run. Occupancy = fraction of the 6 h with any knock, answer or CALL on a calling channel (the busiest channel / the mean over the channels used). Double grant = knocks answered by two or more gateways, of the knocks with any answer (pooled over runs). Wasted airtime = transmitted hours that carried no session (failed calls, failed knocks, answers the client did not take).


**N = 50**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 164 | - | - | - | 0.9 | 608 / 1417 |
| legacy, fresh list | 172 | - | - | - | 1.0 | 634 / 1480 |
| legacy, week list | 190 | - | - | - | 1.2 | 686 / 1603 |
| legacy, month list | 305 | - | - | - | 2.1 | 881 / 2214 |
| calling, all, fresh | 82 | 0.4 % / 0.2 % | 44.8 % | 1.45 | 0.0 | 147 / 445 |
| calling, all, month | 78 | 0.4 % / 0.2 % | 38.0 % | 1.38 | 0.0 | 173 / 439 |
| calling, continent, fresh | 102 | 0.3 % / 0.1 % | 44.6 % | 1.44 | 0.0 | 239 / 638 |
| calling, continent, month | 96 | 0.3 % / 0.1 % | 35.0 % | 1.35 | 0.0 | 250 / 614 |

**N = 200**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 977 | - | - | - | 6.4 | 858 / 2194 |
| legacy, fresh list | 1,019 | - | - | - | 6.8 | 888 / 2262 |
| legacy, week list | 1,140 | - | - | - | 7.8 | 955 / 2395 |
| legacy, month list | 1,664 | - | - | - | 12.5 | 1226 / 2774 |
| calling, all, fresh | 322 | 1.3 % / 0.6 % | 42.8 % | 1.43 | 0.0 | 181 / 463 |
| calling, all, month | 308 | 1.3 % / 0.6 % | 35.6 % | 1.36 | 0.0 | 214 / 466 |
| calling, continent, fresh | 398 | 1.1 % / 0.2 % | 41.7 % | 1.42 | 0.0 | 250 / 645 |
| calling, continent, month | 391 | 1.2 % / 0.2 % | 34.6 % | 1.35 | 0.0 | 255 / 653 |

**N = 1000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 8,411 | - | - | - | 65.3 | 1496 / 3070 |
| legacy, fresh list | 8,548 | - | - | - | 66.6 | 1517 / 3075 |
| legacy, week list | 8,879 | - | - | - | 69.7 | 1539 / 3097 |
| legacy, month list | 9,985 | - | - | - | 80.3 | 1631 / 3179 |
| calling, all, fresh | 1,696 | 6.3 % / 3.0 % | 33.8 % | 1.35 | 0.2 | 293 / 710 |
| calling, all, month | 2,028 | 7.8 % / 3.5 % | 23.4 % | 1.25 | 0.2 | 357 / 944 |
| calling, continent, fresh | 2,186 | 5.7 % / 0.8 % | 32.8 % | 1.34 | 0.3 | 324 / 874 |
| calling, continent, month | 2,656 | 7.2 % / 1.0 % | 22.5 % | 1.24 | 0.3 | 444 / 1136 |

**N = 5000**

| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | wasted airtime (h) | message delay median / 90th (s) |
|---|---|---|---|---|---|---|
| oracle | - | - | - | - | - | - |
| legacy, perfect list | 46,387 | - | - | - | 379.2 | 1790 / 3370 |
| legacy, fresh list | 46,581 | - | - | - | 381.1 | 1796 / 3373 |
| legacy, week list | 47,118 | - | - | - | 386.2 | 1799 / 3374 |
| legacy, month list | 48,847 | - | - | - | 402.8 | 1821 / 3411 |
| calling, all, fresh | 64,630 | 37.3 % / 20.7 % | 5.1 % | 1.06 | 13.4 | 1380 / 2983 |
| calling, all, month | 77,885 | 35.2 % / 21.1 % | 3.1 % | 1.03 | 16.7 | 1509 / 3106 |
| calling, continent, fresh | 66,549 | 35.3 % / 6.4 % | 5.4 % | 1.06 | 13.8 | 1419 / 3005 |
| calling, continent, month | 79,022 | 32.2 % / 6.5 % | 3.2 % | 1.04 | 17.0 | 1535 / 3111 |

### Sensitivity, N = 1000, 200 runs a cell


**legacy, month list, interference off**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| p_band_knowledge 0.5 | 56.7 % | 58.1 % | 41.9 % | 24 / 49 | 581 (525-643) | gateway down 47 %, not heard 30 %, busy 23 % |
| p_band_knowledge 0.7 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_band_knowledge 1.0 | 61.0 % | 62.4 % | 37.6 % | 23 / 49 | 627 (560-684) | gateway down 47 %, busy 29 %, not heard 24 % |
| p_hear_busy 0 | 58.4 % | 60.0 % | 40.0 % | 24 / 50 | 599 (539-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_hear_busy 0.3 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| p_hear_busy 0.7 | 58.7 % | 59.9 % | 40.1 % | 23 / 48 | 599 (538-666) | gateway down 47 %, not heard 28 %, busy 25 % |

**legacy, month list, interference on**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| p_band_knowledge 0.5 | 31.7 % | 33.1 % | 66.9 % | 27 / 53 | 328 (285-380) | channel busy heard 39 %, gateway down 28 %, not heard 19 % |
| p_band_knowledge 0.7 (default) | 32.5 % | 33.9 % | 66.1 % | 27 / 53 | 341 (293-383) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_band_knowledge 1.0 | 33.4 % | 34.9 % | 65.1 % | 27 / 53 | 347 (302-400) | channel busy heard 42 %, gateway down 27 %, not heard 14 % |
| p_hear_busy 0 | 32.2 % | 33.6 % | 66.4 % | 27 / 53 | 334 (287-384) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_hear_busy 0.3 (default) | 32.5 % | 33.9 % | 66.1 % | 27 / 53 | 341 (293-383) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |
| p_hear_busy 0.7 | 32.6 % | 34.1 % | 65.9 % | 27 / 53 | 337 (297-388) | channel busy heard 40 %, gateway down 28 %, not heard 18 % |

**legacy, month list, interference off: distance noise**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| sigma 0.25 | 33.5 % | 34.5 % | 65.5 % | 26 / 51 | 347 (275-416) | gateway down 46 %, not heard 36 %, busy 18 % |
| sigma 0.5 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| sigma 1.0 | 80.9 % | 82.1 % | 17.9 % | 20 / 45 | 820 (779-863) | gateway down 48 %, busy 32 %, not heard 20 % |

**legacy and calling, month list, a hypothetical share of live stations missing from the list (interference off)**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, missing 0 (default) | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| legacy, missing 0.1 | 52.5 % | 53.9 % | 46.1 % | 25 / 49 | 534 (468-612) | gateway down 51 %, not heard 25 %, busy 23 % |
| legacy, missing 0.2 | 45.5 % | 46.8 % | 53.2 % | 25 / 50 | 464 (397-545) | gateway down 57 %, not heard 21 %, busy 21 % |
| calling all, missing 0 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |
| calling all, missing 0.1 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |
| calling all, missing 0.2 | 100.0 % | 100.0 % | 0.0 % | 4 / 9 | 1,000 (1,000-1,000) | no answer 47 %, not heard 35 %, busy 17 % |

**calling, region all, fresh list, interference off: the protocol's own numbers**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| defaults (answer 0.3-10 s + 3 s, matrix hearing) | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| gateways hear each other with probability 0.5 | 100.0 % | 100.0 % | 0.0 % | 5 / 16 | 1,000 (999-1,000) | no answer 73 %, not heard 20 %, busy 7 % |
| answer 0.3-20 s + 6 s, timeout 30 s | 100.0 % | 100.0 % | 0.0 % | 3 / 7 | 1,000 (1,000-1,000) | not heard 50 %, no answer 44 %, busy 6 % |
| answer 0.3-20 s + 20 s, timeout 45 s | 100.0 % | 100.0 % | 0.0 % | 4 / 8 | 1,000 (1,000-1,000) | not heard 58 %, no answer 32 %, busy 11 % |
| knock back-off 20 s | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| knock back-off 20 s, 100 attempts | 100.0 % | 100.0 % | 0.0 % | 2 / 5 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| clients hear the channel never | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| clients hear the channel 0.5 | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 61 %, not heard 36 %, busy 2 % |
| move 2 s | 100.0 % | 100.0 % | 0.0 % | 3 / 7 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| move 10 s | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 62 %, not heard 35 %, busy 3 % |
| band always judged right | 100.0 % | 100.0 % | 0.0 % | 2 / 6 | 1,000 (1,000-1,000) | no answer 96 %, busy 4 %, collision 0 % |
| knock 1.6 s | 100.0 % | 100.0 % | 0.0 % | 3 / 8 | 1,000 (1,000-1,000) | no answer 61 %, not heard 35 %, busy 3 % |

### What the legacy loss is made of (month list, interference off)


**N = 1000**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, month list | 58.7 % | 60.1 % | 39.9 % | 24 / 49 | 602 (537-662) | gateway down 47 %, not heard 28 %, busy 25 % |
| + a perfect list (nothing down) | 86.0 % | 87.0 % | 13.0 % | 19 / 43 | 870 (859-884) | not heard 55 %, busy 45 %, propagation 0 % |
| + calls only gateways it reaches | 97.0 % | 97.4 % | 2.6 % | 14 / 34 | 974 (967-979) | busy 85 %, no station open 14 %, propagation 1 % |
| + always judges the band right | 98.0 % | 98.3 % | 1.7 % | 13 / 32 | 983 (977-988) | busy 99 %, propagation 1 % |
| + always hears a busy gateway | 98.0 % | 98.1 % | 1.9 % | 12 / 29 | 982 (975-987) | busy 99 %, propagation 1 % |
| oracle | 100.0 % | 100.0 % | 0.0 % | 7 / 15 | 1,000 (1,000-1,000) | busy 96 %, propagation 4 % |

**N = 5000**

| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | main failure causes |
|---|---|---|---|---|---|---|
| legacy, month list | 22.6 % | 23.6 % | 76.4 % | 28 / 53 | 1,179 (1,072-1,292) | gateway down 45 %, busy 28 %, not heard 27 % |
| + a perfect list (nothing down) | 38.6 % | 39.9 % | 60.1 % | 26 / 51 | 1,996 (1,961-2,025) | not heard 50 %, busy 50 %, propagation 0 % |
| + calls only gateways it reaches | 47.5 % | 48.8 % | 51.2 % | 25 / 50 | 2,437 (2,411-2,475) | busy 88 %, no station open 12 %, propagation 0 % |
| + always judges the band right | 48.8 % | 50.0 % | 50.0 % | 25 / 50 | 2,501 (2,472-2,536) | busy 100 %, propagation 0 % |
| + always hears a busy gateway | 48.5 % | 48.9 % | 51.1 % | 22 / 44 | 2,446 (2,416-2,477) | busy 100 %, propagation 0 % |
| oracle | 80.2 % | 81.6 % | 18.4 % | 20 / 46 | 4,078 (4,048-4,113) | busy 100 %, propagation 0 % |

### Calibration against utils/access_pool_sim.py and utils/access_sim.py

4 gateways, 64 clients, 2 messages an hour each for 6 h, each client reaches each gateway with probability 0.6, one message a session, 1 kB messages, no background load; 200 runs a row. Messages delivered per hour (mean of the runs) and the median wait of delivered messages (arrival to delivery).

| row | delivered per hour | message wait median / 90th (s) | operators with a first message never out |
|---|---|---|---|
| legacy, clients do not know which gateways they reach | 93.6 | 798 / 2186 | 13.1 % |
| legacy, clients call only gateways they reach | 99.7 | 777 / 2130 | 7.7 % |
| legacy blind, interference hypothesis on | 87.3 | 854 / 2280 | 16.3 % |
| legacy known, interference hypothesis on | 94.6 | 806 / 2242 | 10.3 % |
| calling, task defaults (20 attempts, back-off 120 s) | 99.6 | 770 / 2455 | 3.9 % |
| calling, 1000 attempts | 100.9 | 1192 / 4991 | 0.0 % |
| calling, 1000 attempts, knock back-off 10 s | 109.8 | 805 / 3508 | 0.0 % |
| calling, as above, answer 0.3-2.3 s, no pause, no sensing time | 112.6 | 711 / 3136 | 0.0 % |

Reference (the models of proposal 40; 10 seeds of 6 h, `pool-results.txt`): today's blind calls (`access_sim.py --mode blind`, 16 clients on a gateway, times 4) 53 messages an hour, median wait 720 s; calling 97 to 115 an hour (clients that know their best gateway 115, a shared calling frequency 110, clients that pick any gateway they reach 97), median 379 to 843 s. `answer-results.txt` (40 seeds): shared calling frequency with the answer rule of the proposal (0.3 to 10 s, pause up to 3 s) 114 an hour, median 283 s.
