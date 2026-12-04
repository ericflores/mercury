| channel | level | bursts | stock % | known bits % | kb+chain % | osd0 % | real failed | recovered kb % | chain % | osd0 % | failed packets (real+garbage) | CRC checks per failed packet: kb / chain / osd0 / full | ms per failed packet kb / chain / osd0 / full |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| awgn | -12.0 | 3000 | 37.0 | 42.3 | 46.6 | 42.6 | 316 | 50.6 | 88.9 | 53.5 | 391 | 0.4 / 3.0 / 4.3 / 4.6 | 10.0 / 4.8 / 6.2 / 6.6 |
| awgn | -13.0 | 3000 | 6.1 | 13.2 | 18.8 | 12.0 | 416 | 51.2 | 90.6 | 42.8 | 493 | 0.4 / 2.7 / 4.5 / 4.1 | 9.5 / 4.5 / 6.3 / 6.1 |
| ccir-poor | -13.3 | 3000 | 4.3 | 8.8 | 17.2 | 7.8 | 434 | 30.6 | 82.9 | 24.0 | 668 | 0.2 / 3.6 / 5.8 / 6.3 | 12.3 / 5.7 / 6.8 / 8.7 |
| ccir-poor | -11.2 | 3000 | 23.6 | 29.5 | 37.8 | 29.6 | 468 | 38.2 | 88.0 | 38.9 | 677 | 0.3 / 3.4 / 5.3 / 5.8 | 11.7 / 5.5 / 6.8 / 8.1 |

awgn ACCEPT: 20% point (dB SNR3k) stock -12.57, known bits -12.91, kb+chain -13.18, osd0 -12.79 -> chain over known bits 0.27 dB, over stock 0.61 dB
awgn CALL: 20% point (dB SNR3k) stock -12.62, known bits -12.72, kb+chain -12.89, osd0 -12.77 -> chain over known bits 0.17 dB, over stock 0.27 dB
awgn DISCONNECT: 20% point (dB SNR3k) stock -12.58, known bits -12.81, kb+chain -13.01, osd0 -12.79 -> chain over known bits 0.19 dB, over stock 0.42 dB
awgn POLL: 20% point (dB SNR3k) stock -12.48, known bits -12.69, kb+chain -12.89, osd0 -12.68 -> chain over known bits 0.21 dB, over stock 0.41 dB
awgn REQ: 20% point (dB SNR3k) stock -12.54, known bits -12.75, kb+chain -12.90, osd0 -12.72 -> chain over known bits 0.15 dB, over stock 0.36 dB
awgn STATUS: 20% point (dB SNR3k) stock -12.50, known bits -12.75, kb+chain -12.90, osd0 -12.68 -> chain over known bits 0.15 dB, over stock 0.40 dB
ccir-poor ACCEPT: 20% point (dB SNR3k) stock -11.69, known bits -12.28, kb+chain -13.36, osd0 -12.09 -> chain over known bits 1.08 dB, over stock 1.67 dB
ccir-poor CALL: 20% point (dB SNR3k) stock -11.75, known bits -12.02, kb+chain -12.54, osd0 -12.29 -> chain over known bits 0.52 dB, over stock 0.78 dB
ccir-poor DISCONNECT: 20% point (dB SNR3k) stock -11.64, known bits -12.20, kb+chain -12.83, osd0 -12.21 -> chain over known bits 0.62 dB, over stock 1.18 dB
ccir-poor POLL: 20% point (dB SNR3k) stock -11.46, known bits -12.00, kb+chain -12.97, osd0 -12.01 -> chain over known bits 0.96 dB, over stock 1.51 dB
ccir-poor REQ: 20% point (dB SNR3k) stock -11.50, known bits -12.27, kb+chain -13.20, osd0 -12.09 -> chain over known bits 0.93 dB, over stock 1.69 dB
ccir-poor STATUS: 20% point (dB SNR3k) stock -11.65, known bits -12.31, kb+chain -13.39, osd0 -12.14 -> chain over known bits 1.08 dB, over stock 1.74 dB
