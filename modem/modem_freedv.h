/* FreeDV modem backend — codec2/FreeDV behind the modem_backend_t vtable.
 *
 * A thin 1:1 adapter over the freedv_api: the instance context is the
 * struct freedv *.  This is backend #1; behaviour is identical to the former
 * direct freedv_* calls in modem.c.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MERCURY_MODEM_FREEDV_H
#define MERCURY_MODEM_FREEDV_H

#include <stddef.h>
#include "modem_backend.h"

extern const modem_backend_t modem_backend_freedv;

/* The alternative channel estimate for instances opened from now on:
 * OFDM_CHANEST_* (codec2_ofdm.h), or -1 for the per-mode choice.  Overrides
 * MERCURY_CHANEST.  Off by default. */
void modem_freedv_set_chanest(int mode);

/* Every receiver-only improvement on at its recommended setting, for a
 * trial: 0 = off (default).  Overridden by MERCURY_RX_ALL when that is set.
 * A feature's own environment variable still decides for that feature.
 * modem_freedv_rx_all() is the resolved value (the audio modules in modem.c
 * follow it too). */
void modem_freedv_set_rx_all(int on);
int  modem_freedv_rx_all(void);

/* Cyclic-prefix recycling for instances opened from now on: the guard in
 * samples at the head of the prefix, 0 = off (default).  Overridden by
 * MERCURY_CP_RECYCLE when that is set. */
void modem_freedv_set_cp_recycle(int guard_samples);

/* Early termination of hopeless LDPC decodes (DATAC1 only) for instances
 * opened from now on: 0 = off (default), 1 = on.  Overridden by
 * MERCURY_RX_EARLY_STOP when that is set. */
void modem_freedv_set_early_stop(int on);

/* Flat-array LDPC decoder (docs/improvements/39-ldpc-speed.md): the same
 * decoded bits and iteration counts, less CPU.  on: 0 = off (default).
 * Overridden by MERCURY_LDPC_FAST when set. */
void modem_freedv_set_ldpc_fast(int on);

/* Folded OFDM burst-acquisition search for receiver instances opened through
 * this backend: same decisions up to floating-point rounding, less idle CPU.
 * 0 = off (default), 1 = on.  Overridden by MERCURY_ACQ_FOLD when set; not
 * part of MERCURY_RX_ALL. */
void modem_freedv_set_acq_fold(int on);
int  modem_freedv_acq_fold_setting(void);
void modem_freedv_acq_fold_counts_reset(void);
void modem_freedv_acq_fold_counts(int *active, int *declined, size_t *bytes);

/* Per-frame telemetry line in the timing log for instances opened from now
 * on: 0 = off (default), 1 = on.  Overridden by MERCURY_CHANSTATS when that
 * is set. */
void modem_freedv_set_chanstats(int on);

/* Decision-directed channel estimation for instances opened from now on:
 * 0 = off (default), 1 = on.  Overridden by MERCURY_DD when that is set. */
void modem_freedv_set_decision_directed(int on);

/* Noise-aware soft bits for instances opened from now on: 0 = off (default),
 * 1 = on.  Overridden by MERCURY_NOISE_WEIGHT when that is set. */
void modem_freedv_set_noise_weight(int on);

/* Window placement from the pilots' delay profile for instances opened from
 * now on: 0 = off (default), 1 = on.  Overridden by MERCURY_PROFILE_TRACK
 * when that is set. */
void modem_freedv_set_profile_track(int on);

/* Known bits on the control mode's instances opened from now on: 0 = off
 * (default), 1 = on.  Overridden by MERCURY_KNOWN_BITS when that is set;
 * modem_freedv_known_bits() is the resolved value, which the modem reads
 * once at start (init_modem). */
void modem_freedv_set_known_bits(int on);
int  modem_freedv_known_bits(void);

/* The decode chain (capped sum-product and OSD behind the CRC) on the
 * control mode's instances opened from now on: 0 = off (default), 1 = on.
 * Overridden by MERCURY_OSD when that is set; modem_freedv_osd() is the
 * resolved value, which the modem reads once at start (init_modem) and each
 * instance once at open. */
void modem_freedv_set_osd(int on);
int  modem_freedv_osd(void);

/* The decode chain's OSD gate (freedv_set_osd_gate) on the control mode's
 * instances opened from now on: 0 = off (default), 1 = on.  Overridden by
 * MERCURY_OSD_GATE when that is set.  Nothing without the chain. */
void modem_freedv_set_osd_gate(int on);
int  modem_freedv_osd_gate(void);

#endif /* MERCURY_MODEM_FREEDV_H */
