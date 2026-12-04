/* decode_chain -- what to try on a packet whose stock decode failed, for a
 * short LDPC code and a CRC that is the only judge (docs/OSD-CHAIN-
 * FINDINGS.md; proposal 38):
 *
 *   1. the bits the caller knows pinned at +-100, the magnitude the code's
 *      own unused data bits are pinned at;
 *   2. sum-product, capped (25 iterations by default: docs/osd-cap-results/
 *      RESULTS.md found 20-30 as good as 100 for less than half the CPU
 *      once an OSD follows), with the posteriors summed over the iterations;
 *   3. the hard decisions, if they are a codeword that holds every pin and
 *      pass the CRC, are taken;
 *   4. otherwise ordered-statistics decoding of order 2 on that sum, a list
 *      of up to 4 codewords; each in turn that holds every pin and passes
 *      the CRC is taken.
 *
 * The CRC is the only judge: no parity equation or distance is used to
 * accept (a CRC used as 16 more parity equations let wrong decodes through,
 * docs/OSD-KNOWN-BITS-FINDINGS.md), and a candidate that does not hold every
 * pin, or has an unused data bit not 1, is never offered to it.  Every call
 * of the CRC function is counted: each one is a 2^-16 chance for a wrong
 * frame, so the number of candidates and classes is bounded (a list of 4 and
 * the BP word, times the classes asked for).
 *
 * The CRC check is passed in as a function; this file knows nothing of
 * frames, seeds or the ARQ.  One chain is not thread safe.  Everything is
 * allocated in decode_chain_new(); running allocates nothing.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef DECODE_CHAIN_H
#define DECODE_CHAIN_H

#include <stdint.h>

struct LDPC;
typedef struct decode_chain decode_chain_t;

#define DCHAIN_MAX_LIST 4

typedef struct {
  int bp_iters;   /* the sum-product cap; <= 0: 25 */
  int osd_order;  /* 1 or 2; 0 (or anything else): 2 */
  int osd_list;   /* codewords kept, 1..DCHAIN_MAX_LIST; <= 0: DCHAIN_MAX_LIST */
  /* Skip the OSD when the capped sum-product left more than this many parity
   * checks unsatisfied (a word it made nothing of: a random word leaves about
   * half); <= 0: never skip, the chain as it was.  DCHAIN_OSD_GATE() is the
   * measured value. */
  int osd_max_unsat;
  /* The margin rule (docs/FALSE-ACCEPT-FINDINGS.md): > 0, only the OSD
   * list's first word is offered to the CRC, and only when the second word
   * is at least this much further from the input than the first, as a
   * fraction of the sum of the input's magnitudes.  On soft bits with no
   * frame in them the first two words are almost as far as each other, so
   * the rule keeps nearly all of them from the CRC; 0: the chain as it was
   * (every word of the list offered).  DCHAIN_OSD_MARGIN is the measured
   * value. */
  float osd_min_margin;
} decode_chain_cfg_t;

#define DCHAIN_OSD_MARGIN 0.008f

/* The OSD gate for a code of m parity checks: 135/256 of them, 270 of
 * DATAC16's 512 (a random word leaves about half).  Measured with
 * utils/kb_bench (KB_DUMP; docs/OSD-CHAIN-FINDINGS.md, "The OSD gate"): 250
 * lost 3 of 1,488 recoveries on the seeds it was chosen on and 13 of 1,331
 * on fresh ones; 270 lost 1 of each. */
#define DCHAIN_OSD_GATE(m) ((m) * 135 / 256)

/* A call's counts, or the sums over every call (decode_chain_totals). */
typedef struct {
  long calls;
  long bp_iters;      /* sum-product iterations run */
  long bp_codeword;   /* calls whose BP decisions were a codeword holding the pins */
  long osd_runs;
  long crc_checks;    /* calls of the CRC function */
  long hit_bp;        /* delivered from the BP decisions */
  long hit_osd;       /* delivered from the OSD list */
  long hit_rank[DCHAIN_MAX_LIST]; /* ...at each list position */
  long osd_gated;     /* OSD runs skipped by the gate (osd_max_unsat) */
  long osd_margin_refused; /* OSD lists the margin rule kept from the CRC */
  int bp_unsat;       /* a call's only: parity checks the capped BP left unsatisfied */
  /* a call's only: the OSD list as it came, best first -- how many words and
   * each one's soft distance from the input (the magnitudes of the soft bits
   * it contradicts).  For the benches: the chain itself accepts on the CRC
   * alone. */
  int osd_n;
  float osd_metric[DCHAIN_MAX_LIST];
} decode_chain_stats_t;

/* Is the frame in cw (the codeword in the decoder's layout, data bits first,
 * one bit a byte) of CRC class crc_class?  Nonzero: yes. */
typedef int (*decode_chain_crc_fn)(void *user, const uint8_t *cw, int crc_class);

/* A chain for ldpc (LDPC_PROT_2020 or LDPC_PROT_EQUAL; NULL for others and
 * on failure).  cfg may be NULL.  ldpc must outlive it. */
decode_chain_t *decode_chain_new(struct LDPC *ldpc, const decode_chain_cfg_t *cfg);
void            decode_chain_free(decode_chain_t *c);

/* Change a chain's gate (cfg.osd_max_unsat; <= 0: off). */
void decode_chain_set_osd_gate(decode_chain_t *c, int max_unsat);
/* Change a chain's margin rule (cfg.osd_min_margin; <= 0: off). */
void decode_chain_set_osd_margin(decode_chain_t *c, float min_margin);
/* The code's number of parity checks, for DCHAIN_OSD_GATE(). */
int  decode_chain_checks(const decode_chain_t *c);

/* Number of bytes decode_chain_run() writes to cw_out: the decoder's
 * CodeLength. */
int decode_chain_cw_bytes(const decode_chain_t *c);

/* Run the chain on a failed packet.
 *   llr        the channel soft bits, coded_bits_per_frame of them, positive
 *              meaning 0 (what freedv keeps of a failed packet);
 *   known/mask nbytes bytes, MSB first: the data bits the caller knows and
 *              which of them (NULL / nbytes 0: none known; the code's own
 *              unused bits are always pinned);
 *   classes    the CRC classes to ask the function for, in order, for every
 *              candidate (nclasses >= 1);
 * Returns the class that passed (> 0) with the frame in cw_out
 * (decode_chain_cw_bytes() bytes), or 0.  st, if not NULL, gets this call's
 * counts. */
int decode_chain_run(decode_chain_t *c, const float *llr, const uint8_t *known,
                     const uint8_t *mask, int nbytes, const int *classes,
                     int nclasses, decode_chain_crc_fn crc, void *user,
                     uint8_t *cw_out, decode_chain_stats_t *st);

/* The sums over every call since decode_chain_new(). */
void decode_chain_totals(const decode_chain_t *c, decode_chain_stats_t *st);

#endif
