# Reply to pedromessetti's second review of upstream pull request 735

Posted by the owner by hand. Branch head after the fixes: 774bd5ed.

---

Thanks, Pedro. Your two must-fix items were already in 072d2a5 and a21d9cc. The branch merges cleanly with mercuryv2 at d9421a8, and `test_gw_beacon` is kept. The two small open points are now done too:

1. **PSK modem.** It is documented in the findings' scope note: psk3, psk6 and psk8 (`modem/psk/mpsk.c`, on H_IRA_2172_1080, H_IRA_4164_2072 and H_IRA_5520_2752) and FSK_LDPC still run the stock decoder. Wiring them to the switch, with attach after `ldpc_codes_setup()` and detach on free, will be its own small pull request (774bd5e).
2. **`ldpc_flat_new_variant()` fallback.** A kernel asked for by name now gives NULL when `ldpc_simd_create()` fails, as the header says. auto still falls back to the scalar loop (0827e18).

The full unit suite passes. The default stays off until the Raspberry Pi 4 measurements are in.
