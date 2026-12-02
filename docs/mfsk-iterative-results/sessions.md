# Floor sessions with the loop on in one station only

`tools/run_sessions.sh OUT 0 "1 2" 300`, 2026-12-02, the final build (4353279f): `TestMercuryARQTransfer`, 300 random bytes A to B, the sock transport (paced), the Watterson channel, the forward path CCIR Poor at `MERCURY_CH_NO_FWD=0`, the reverse clean (`-30`). One station runs with `MERCURY_MFSK_ITERATIVE=1` through a wrapper, the other without; each seed both ways. Not paired (pitfall 19 of the handbook): the connect lands differently from run to run.

| seed, loop on in | result | session (s) | connected after | frames B decoded, by mode | `rx decode path 7` lines |
|---|---|---|---|---|---|
| 1, B | ok | 393.04 | 130.7 s | 6 (MFSK500) | 0 |
| 1, A | ok | 338.02 | 130.7 s | 5 (MFSK500) | 0 |
| 2, B | ok | 156.33 | 66.6 s | 6 (MFSK) | 1 |
| 2, A | ok | 133.67 | 19.9 s | 1 (DATAC16), 5 (MFSK) | 0 |

The one path-7 line (seed 2, the loop on in B, the 1 kHz floor):

    2026-12-02 11:23:09.236 [+110.150s] [TMG] [modem-rx] rx decode path 7 (mode 100, 100 bytes)

B's MFSK frames in that session (its own SNR estimate):

    Decoded frame mode=100 (MFSK) bytes=100 snr=-9.52 age=0 ms
    Decoded frame mode=100 (MFSK) bytes=100 snr=-9.53 age=0 ms
    Decoded frame mode=100 (MFSK) bytes=100 snr=-9.03 age=0 ms
    Decoded frame mode=100 (MFSK) bytes=100 snr=-9.61 age=0 ms
    Decoded frame mode=100 (MFSK) bytes=100 snr=-7.87 age=0 ms
    Decoded frame mode=100 (MFSK) bytes=100 snr=-8.87 age=0 ms
