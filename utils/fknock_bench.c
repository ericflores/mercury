/* fknock_bench -- the "fast knock" measured on the real DATAC16 modem.
 *
 * The fast knock is a 0.352 s signal a caller sends to a scanning gateway:
 *
 *   [DATAC16 preamble, 1 modem frame]
 *   [2 modem frames: 48 coded bits = 24 QPSK symbols, pilot rows as usual]
 *   [1 trailing pilot row, the second frame's "next pilot"]
 *
 * The 24 information bits are a payload (8 bits) and a check (16 bits):
 * CRC-16 (freedv_gen_crc16) over { type, payload, hash_hi, hash_lo }, the
 * hash being the called gateway's 15-bit hash (0 = CQ).  The hash is not
 * sent.  Half A = payload bits 7..4 and check bits 15..8, half B = payload
 * bits 3..0 and check bits 7..0; each half is one extended Golay (24,12)
 * codeword = the 12 QPSK data symbols of one modem frame.
 *
 * Transmit: the real modem code.  The preamble is the raw-data preamble
 * call, the data frames come from ofdm_mod() on a copy of the OFDM state
 * with np = 2 (as ofdm_generate_preamble() does with np = 1), the trailing
 * pilot row from ofdm_txframe() with all-zero data symbols.  All three go
 * through the mode's own ofdm_hilbert_clipper(): same amp_scale, same
 * clipper drive, and ONE transmit band-pass whose state runs through the
 * three calls, as it runs from preamble to payload in a stock burst.  The
 * clipper has no memory, so per-call clipping is the same as one call.  The
 * filter is a 100-tap FIR (49.5 samples of delay): the frame that carries
 * the pilot row is followed by zeros, which flushes it, and the knock is
 * the filter's output delayed by 50 samples, so it is exactly 2816 samples
 * and the trailing pilot row is whole (a stock burst cuts the last 50
 * samples of its postamble instead, which costs it nothing).
 *
 * Receive: the real receiver (freedv_open(DATAC16), burst mode as Mercury
 * sets it, freedv_rawdatarx fed nin samples at a time).  The bench reads
 * the receiver's state after every call: a call made in `trial` with
 * sync_counter k demodulated modem frame k+1 after the preamble (verified
 * by the `sc1` self-check), and its symbols are in ofdm->rx_np / rx_amp /
 * rx_sym.  Nothing in the library is changed.
 *
 * "Primed" decode: the gateway knows its hash, so 2 x 256 codeword pairs are
 * possible (256 payloads x {own hash, CQ}).  Two decoders are measured:
 *   c  coherent: sum of Re(r conj(s)) over the 24 symbols the modem already
 *      phase-corrected from the pilots;
 *   n  block-noncoherent: per carrier and frame, |pilot_this + pilot_next +
 *      sum of the 4 data symbols derotated by the candidate|, summed over
 *      the 6 groups (the pilots and the candidate's data estimate the phase
 *      together).
 * Statistics, each in [0,1] by Cauchy-Schwarz: rho (the best candidate's
 * metric over the received energy), hmin (the smaller of the two halves'
 * own rho), mar (best minus runner-up, same normalisation).  A rule is
 * "kind:rho:hmin:mar": accept when the three are at or above the thresholds.
 *
 * SNR is mean signal power over noise power in 3 kHz (docs/improvements/
 * README.md); bursts are normalised to a peak of 4000 before the noise and
 * the clipped share is printed (docs/ACQ-TUNING-FINDINGS.md's two traps).
 * Every random stream is seeded through a hash of (run seed, stream, trial):
 * consecutive seeds of one generator gave shifted copies of the same noise
 * in an earlier bench of this project.
 *
 * usage: fknock_bench MODE ...   (run without arguments for the list)
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <complex.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench_common.h"
#include "chanutil.h"
#include "codec2_ofdm.h"
#include "common/watterson.h"
#include "freedv_api.h"
#include "freedv_api_internal.h"
#include "golay23.h"
#include "kiss_fft.h"
#include "modem_backend.h"
#include "modem_mfsk.h"
#include "mpsk.h"
#include "ofdm_internal.h"

#define FS 8000.0
#define HEADROOM_PEAK 4000.0
#define FK_TXDELAY 50   /* the transmit band-pass's delay, rounded up */
#define FK_RXDELAY 50   /* the receive band-pass's: where the receiver sees the preamble */
#define FK_TOL 40       /* samples: a lock this near the true start is on the knock */
#define FK_SPF 880
#define FK_SPS 176
#define FK_KNOCK_N (3 * FK_SPF + FK_SPS)
#define FK_REPLY3_N (4 * FK_SPF + FK_SPS)
#define FK_TYPE_KNOCK 0x4B
#define FK_TYPE_ACK 0x41
#define FK_MAXRULES 12
#define FK_HR 72 /* rho bins of 0.01 from 0.30 */
#define FK_HH 64 /* hmin bins of 0.02 from -0.28 */
#define FK_MAXRX 64

/* ------------------------------------------------------------------ RNG */

typedef struct {
  uint64_t s[4];
  int have;
  double spare;
} fk_rng;

static uint64_t splitmix64(uint64_t *x) {
  uint64_t z = (*x += 0x9E3779B97F4A7C15ULL);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}

/* A stream is named by (run seed, stream tag, index); the three are hashed,
 * never added, so neighbouring names share nothing. */
static void fk_seed(fk_rng *r, uint64_t seed, uint64_t stream, uint64_t idx) {
  uint64_t x = seed * 0xD6E8FEB86659FD93ULL + 0x1234567ULL;
  uint64_t h = splitmix64(&x);
  x = h ^ (stream * 0xA24BAED4963EE407ULL);
  h = splitmix64(&x);
  x = h ^ (idx * 0x9FB21C651E98DF25ULL);
  for (int i = 0; i < 4; i++) r->s[i] = splitmix64(&x);
  r->have = 0;
  r->spare = 0.0;
}

static inline uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

static uint64_t fk_next(fk_rng *r) { /* xoshiro256** */
  uint64_t *s = r->s;
  uint64_t res = rotl(s[1] * 5, 7) * 9, t = s[1] << 17;
  s[2] ^= s[0];
  s[3] ^= s[1];
  s[1] ^= s[2];
  s[0] ^= s[3];
  s[2] ^= t;
  s[3] = rotl(s[3], 45);
  return res;
}

static double fk_uni(fk_rng *r) { return (double)(fk_next(r) >> 11) * (1.0 / 9007199254740992.0); }

static int fk_int(fk_rng *r, int n) { return (int)(fk_uni(r) * n); }

static double fk_gauss(fk_rng *r) {
  if (r->have) {
    r->have = 0;
    return r->spare;
  }
  double u1 = fk_uni(r), u2 = fk_uni(r);
  if (u1 < 1e-300) u1 = 1e-300;
  double m = sqrt(-2.0 * log(u1));
  r->spare = m * sin(2.0 * M_PI * u2);
  r->have = 1;
  return m * cos(2.0 * M_PI * u2);
}

static short clamp16(double v, long *clipped) {
  if (v > 32767.0) {
    if (clipped) (*clipped)++;
    return 32767;
  }
  if (v < -32768.0) {
    if (clipped) (*clipped)++;
    return -32768;
  }
  return (short)lrint(v);
}

/* ------------------------------------------------------- intervals (95 %) */

static void wilson(long k, long n, double *lo, double *hi) {
  if (n <= 0) {
    *lo = 0;
    *hi = 1;
    return;
  }
  double z = 1.96, p = (double)k / n, d = 1 + z * z / n;
  double c = p + z * z / (2.0 * n), h = z * sqrt(p * (1 - p) / n + z * z / (4.0 * n * n));
  *lo = (c - h) / d;
  *hi = (c + h) / d;
  if (k == 0) *lo = 0;
  if (k == n) *hi = 1;
}

/* One-sided 95 % upper bound of a Poisson mean after k events (Wilson-Hilferty;
 * k = 0 gives 3.0). */
static double pois_up(long k) {
  double a = (double)k + 1.0;
  double t = 1.0 - 1.0 / (9.0 * a) + 1.645 / (3.0 * sqrt(a));
  return a * t * t * t;
}

static const char *pct(long k, long n, char *buf, size_t sz) {
  double lo, hi;
  wilson(k, n, &lo, &hi);
  snprintf(buf, sz, "%5ld/%-5ld %5.1f%% [%4.1f-%5.1f]", k, n, n ? 100.0 * k / n : 0.0, 100 * lo, 100 * hi);
  return buf;
}

/* ------------------------------------------------------------ Golay (24,12) */

static uint8_t g_sym[4096][12]; /* QPSK point of each symbol of each codeword */
static uint32_t g_cw[4096];

static void fk_tables(void) {
  golay23_init();
  for (int d = 0; d < 4096; d++) {
    uint32_t c = (uint32_t)golay23_encode(d);
    c = (c << 1) | (uint32_t)(__builtin_popcount(c) & 1); /* overall parity */
    g_cw[d] = c;
    for (int k = 0; k < 12; k++) {
      int b0 = (int)((c >> (23 - 2 * k)) & 1), b1 = (int)((c >> (22 - 2 * k)) & 1);
      g_sym[d][k] = (uint8_t)((b0 << 1) | b1); /* ofdm_mod: qpsk[(first << 1) | second] */
    }
  }
}

static void fk_cw_bits(int d, uint8_t *bits) {
  for (int i = 0; i < 24; i++) bits[i] = (uint8_t)((g_cw[d] >> (23 - i)) & 1);
}

/* ------------------------------------------------------------- the words */

typedef struct {
  uint16_t a, b;
  uint8_t payload, kind; /* kind 0: the receiver's own hash, 1: CQ */
} fk_cand;

static void fk_words(int type, int payload, int hash, int caller /* -1: none */, uint16_t *a, uint16_t *b) {
  unsigned char m[5] = {(unsigned char)type, (unsigned char)payload, (unsigned char)(hash >> 8),
                        (unsigned char)(hash & 0xff), (unsigned char)(caller < 0 ? 0 : caller)};
  unsigned chk = freedv_gen_crc16(m, caller < 0 ? 4 : 5);
  *a = (uint16_t)(((payload >> 4) << 8) | (chk >> 8));
  *b = (uint16_t)(((payload & 0xF) << 8) | (chk & 0xFF));
}

/* A gateway's 512 knock candidates. */
static int fk_knock_cands(int hash, fk_cand *c) {
  int n = 0;
  for (int k = 0; k < 2; k++)
    for (int p = 0; p < 256; p++) {
      fk_words(FK_TYPE_KNOCK, p, k ? 0 : hash, -1, &c[n].a, &c[n].b);
      c[n].payload = (uint8_t)p;
      c[n].kind = (uint8_t)k;
      n++;
    }
  return n;
}

/* A caller's 256 reply candidates. */
static int fk_ack_cands(int hash, int caller, fk_cand *c) {
  for (int p = 0; p < 256; p++) {
    fk_words(FK_TYPE_ACK, p, hash, caller, &c[p].a, &c[p].b);
    c[p].payload = (uint8_t)p;
    c[p].kind = 0;
  }
  return 256;
}

/* The reply to a CQ knock: 20 payload bits (hash 15, SNR 4, flag 1) and the
 * check over { type, payload (3 bytes), caller }, as three 12-bit words.
 * The split is this bench's choice (the design note leaves it open):
 * 7 + 5, 7 + 5, 6 + 6 bits of payload + check, most significant first. */
static void fk_reply3_words(uint32_t pay20, int caller, uint16_t w[3]) {
  unsigned char m[5] = {FK_TYPE_ACK, (unsigned char)(pay20 >> 16), (unsigned char)(pay20 >> 8),
                        (unsigned char)pay20, (unsigned char)caller};
  unsigned chk = freedv_gen_crc16(m, 5);
  w[0] = (uint16_t)((((pay20 >> 13) & 0x7F) << 5) | ((chk >> 11) & 0x1F));
  w[1] = (uint16_t)((((pay20 >> 6) & 0x7F) << 5) | ((chk >> 6) & 0x1F));
  w[2] = (uint16_t)(((pay20 & 0x3F) << 6) | (chk & 0x3F));
}

static int fk_reply3_check(const uint16_t w[3], int caller, uint32_t *pay20) {
  uint32_t p = ((uint32_t)(w[0] >> 5) << 13) | ((uint32_t)(w[1] >> 5) << 6) | (uint32_t)(w[2] >> 6);
  unsigned chk = ((unsigned)(w[0] & 0x1F) << 11) | ((unsigned)(w[1] & 0x1F) << 6) | (unsigned)(w[2] & 0x3F);
  unsigned char m[5] = {FK_TYPE_ACK, (unsigned char)(p >> 16), (unsigned char)(p >> 8), (unsigned char)p,
                        (unsigned char)caller};
  if (pay20) *pay20 = p;
  return freedv_gen_crc16(m, 5) == chk;
}

/* --------------------------------------------------------------- transmit */

/* Preamble, nfr modem frames of 24 bits each, trailing pilot row.  Returns
 * the sample count ((1 + nfr) * 880 + 176), at the modem's own level. */
static int fk_tx(struct freedv *tx, const uint8_t *bits, int nfr, short *out) {
  struct OFDM *o = tx->ofdm;
  int spf = o->samplesperframe, sps = o->samplespersymbol;
  int ntot = spf * (1 + nfr) + sps, n = 0;
  static float st[6 * FK_SPF];
  static COMP cb[4 * FK_SPF];
  if (nfr < 1 || nfr > 3 || spf != FK_SPF || sps != FK_SPS) return 0;

  int np = freedv_rawdatapreamblecomptx(tx, cb);
  for (int i = 0; i < np; i++) st[n++] = cb[i].real;

  struct OFDM c2;
  memcpy(&c2, o, sizeof c2);
  c2.np = nfr;
  c2.bitsperpacket = nfr * o->bitsperframe;
  int txb[72];
  for (int i = 0; i < nfr * 24; i++) txb[i] = bits[i];
  ofdm_mod(&c2, cb, txb);
  for (int i = 0; i < nfr * spf; i++) st[n++] = cb[i].real;

  /* a modem frame whose data symbols are zero: the pilot row, then silence,
   * which also empties the band-pass for the next knock */
  struct OFDM c1;
  memcpy(&c1, o, sizeof c1);
  c1.np = 1;
  c1.bitsperpacket = o->bitsperframe;
  complex float z[12];
  memset(z, 0, sizeof z);
  ofdm_txframe(&c1, (complex float *)cb, z);
  for (int i = 0; i < spf; i++) st[n++] = cb[i].real;

  for (int i = 0; i < ntot; i++) out[i] = clamp16(st[FK_TXDELAY + i], NULL);
  return ntot;
}

static int fk_knock_tx(struct freedv *tx, int type, int payload, int hash, int caller, short *out) {
  uint16_t a, b;
  uint8_t bits[48];
  fk_words(type, payload, hash, caller, &a, &b);
  fk_cw_bits(a, bits);
  fk_cw_bits(b, bits + 24);
  return fk_tx(tx, bits, 2, out);
}

/* A real DATAC16 burst with a random payload and its CRC. */
static int fk_datac16_burst(struct freedv *txd, fk_rng *r, short *out, unsigned char *payload) {
  int nbytes = freedv_get_bits_per_modem_frame(txd) / 8;
  for (int i = 0; i < nbytes - 2; i++) payload[i] = (unsigned char)fk_int(r, 256);
  unsigned short crc = freedv_gen_crc16(payload, nbytes - 2);
  payload[nbytes - 2] = (unsigned char)(crc >> 8);
  payload[nbytes - 1] = (unsigned char)(crc & 0xff);
  return bench_make_burst(txd, out, payload);
}

/* Peak-normalise to HEADROOM_PEAK; returns the mean power after it. */
static double fk_norm(short *x, int n, double peak_to) {
  double pk = 0, ps = 0;
  for (int i = 0; i < n; i++)
    if (fabs((double)x[i]) > pk) pk = fabs((double)x[i]);
  double g = pk > 0 ? peak_to / pk : 1.0;
  for (int i = 0; i < n; i++) {
    x[i] = (short)lrint(x[i] * g);
    ps += (double)x[i] * x[i];
  }
  return ps / n;
}

static double fk_sigma(double ps, double snr3k) { return sqrt(ps / (pow(10.0, snr3k / 10.0) * (3000.0 / (FS / 2.0)))); }

/* ---------------------------------------------------------------- receive */

typedef struct {
  long pos_lock;  /* samples consumed when the receiver went to trial */
  long est_start; /* where it put the preamble's first sample, as a stream index */
  int via_post;
  float timing_mx, foff;
  int nfr; /* frames captured so far */
  long pos_fr[3];
  complex float np[3][12], raw[3][12], pt[3][3], pn[3][3];
  float amp[3][12];
  int uw_pass;
} fk_lock;

typedef struct {
  struct freedv *f;
  struct OFDM *o;
  long pos;
  fk_lock cur;
  int in_lock;
  unsigned char out[64];
  int nbytes; /* of the last call */
} fk_rx;

enum { FK_EV_NONE = 0, FK_EV_LOCK = 1, FK_EV_FRAME = 2 };

static struct OFDM *g_o; /* defined with fk_uw_errors(), below */

static int fk_rx_open(fk_rx *R) {
  memset(R, 0, sizeof *R);
  R->f = freedv_open(FREEDV_MODE_DATAC16);
  if (!R->f) return -1;
  freedv_set_frames_per_burst(R->f, 1); /* burst mode, as modem.c's configure() */
  R->o = R->f->ofdm;
  g_o = R->o;
  return 0;
}

static void fk_rx_reset(fk_rx *R) {
  freedv_set_sync(R->f, FREEDV_SYNC_UNSYNC);
  R->pos = 0;
  R->in_lock = 0;
}

/* One call of the receiver with the nin samples it asked for.  Returns what
 * the call produced; *frame is the index (0..2) of the frame captured. */
static int fk_step(fk_rx *R, const short *chunk, int nin, int *frame) {
  struct OFDM *o = R->o;
  int st0 = (int)o->sync_state, sc0 = o->sync_counter, post0 = o->post;
  R->nbytes = (int)freedv_rawdatarx(R->f, R->out, (short *)chunk);
  R->pos += nin;
  if (st0 == (int)search && o->sync_state == trial) {
    fk_lock *L = &R->cur;
    memset(L, 0, sizeof *L);
    L->pos_lock = R->pos;
    L->via_post = o->post != post0;
    /* ofdm_sync_search_burst: the search window starts at rxbufst + m + ncp +
     * samplesperframe and ct_est is counted from there; rxbuf's last sample
     * is the last one fed.  A postamble lock has moved rxbufst: no estimate. */
    L->est_start = L->via_post ? -1000000 : R->pos - o->nrxbuf + o->rxbufst + o->m + o->ncp + o->samplesperframe + o->ct_est;
    L->timing_mx = o->timing_mx;
    L->foff = o->foff_est_hz;
    R->in_lock = 1;
    return FK_EV_LOCK;
  }
  if (st0 == (int)trial && R->in_lock && sc0 >= 0 && sc0 < 3) {
    fk_lock *L = &R->cur;
    for (int rr = 0; rr < 4; rr++)
      for (int i = 0; i < 3; i++) {
        L->np[sc0][rr * 3 + i] = o->rx_np[rr * 3 + i];
        L->amp[sc0][rr * 3 + i] = o->rx_amp[rr * 3 + i];
        L->raw[sc0][rr * 3 + i] = o->rx_sym[rr + 2][i + 1];
      }
    for (int i = 0; i < 3; i++) {
      L->pt[sc0][i] = o->rx_sym[1][i + 1] * conjf(o->pilots[i + 1]);
      L->pn[sc0][i] = o->rx_sym[o->ns + 1][i + 1] * conjf(o->pilots[i + 1]);
    }
    L->pos_fr[sc0] = R->pos;
    L->nfr = sc0 + 1;
    if (o->sync_state == synced) L->uw_pass = 1;
    if (o->sync_state != trial) R->in_lock = 0;
    if (frame) *frame = sc0;
    return FK_EV_FRAME;
  }
  if (o->sync_state == search) R->in_lock = 0;
  return FK_EV_NONE;
}

/* ----------------------------------------------------------------- decode */

typedef struct {
  float mA[4096], mB[4096], nA[4096], nB[4096];
  float eA, eB, fA, fB;
  int uwd; /* hard-decision errors against DATAC16's unique word on its 22 bits here */
} fk_met;

static struct OFDM *g_o; /* the receiver's OFDM state (every receiver here is DATAC16) */

/* A real DATAC16 frame carries 22 bits of its unique word in the two modem
 * frames a knock occupies, the same in every frame.  Their hard decisions
 * against the word: small for a DATAC16 frame, about 11 for a knock. */
static int fk_uw_errors(const fk_lock *L) {
  int d = 0;
  if (!g_o) return 99;
  for (int i = 0; i < g_o->nuwbits; i++) {
    int bi = g_o->uw_ind[i];
    if (bi >= 48) continue;
    complex float z = L->np[bi / 24][(bi % 24) / 2];
    float v[4] = {crealf(z), cimagf(z), -cimagf(z), -crealf(z)};
    int q = 0;
    for (int j = 1; j < 4; j++)
      if (v[j] > v[q]) q = j;
    int bit = (bi % 2) ? (q & 1) : (q >> 1);
    d += bit != g_o->tx_uw[i];
  }
  return d;
}

/* One half: the coherent and the block-noncoherent metric of each of the
 * 4096 codewords. */
static void fk_half(const fk_lock *L, int fr, float *m, float *nm, float *e, float *f) {
  float v[12][4];
  complex float w[12][4], pp[3];
  *e = 0;
  *f = 0;
  for (int k = 0; k < 12; k++) {
    complex float r = L->np[fr][k], x = L->raw[fr][k];
    v[k][0] = crealf(r);
    v[k][1] = cimagf(r);
    v[k][2] = -cimagf(r);
    v[k][3] = -crealf(r);
    w[k][0] = x;
    w[k][1] = x * (-I);
    w[k][2] = x * I;
    w[k][3] = -x;
    *e += crealf(r) * crealf(r) + cimagf(r) * cimagf(r);
    *f += crealf(x) * crealf(x) + cimagf(x) * cimagf(x);
  }
  for (int i = 0; i < 3; i++) {
    pp[i] = L->pt[fr][i] + L->pn[fr][i];
    *f += crealf(L->pt[fr][i]) * crealf(L->pt[fr][i]) + cimagf(L->pt[fr][i]) * cimagf(L->pt[fr][i]);
    *f += crealf(L->pn[fr][i]) * crealf(L->pn[fr][i]) + cimagf(L->pn[fr][i]) * cimagf(L->pn[fr][i]);
  }
  for (int d = 0; d < 4096; d++) {
    const uint8_t *s = g_sym[d];
    float a = 0;
    complex float z0 = pp[0], z1 = pp[1], z2 = pp[2];
    for (int rr = 0; rr < 4; rr++) {
      a += v[rr * 3][s[rr * 3]] + v[rr * 3 + 1][s[rr * 3 + 1]] + v[rr * 3 + 2][s[rr * 3 + 2]];
      z0 += w[rr * 3][s[rr * 3]];
      z1 += w[rr * 3 + 1][s[rr * 3 + 1]];
      z2 += w[rr * 3 + 2][s[rr * 3 + 2]];
    }
    m[d] = a;
    nm[d] = cabsf(z0) + cabsf(z1) + cabsf(z2);
  }
}

static void fk_metrics(const fk_lock *L, fk_met *M) {
  fk_half(L, 0, M->mA, M->nA, &M->eA, &M->fA);
  fk_half(L, 1, M->mB, M->nB, &M->eB, &M->fB);
  M->uwd = fk_uw_errors(L);
}

typedef struct {
  float rho, hmin, mar;
  int best;
} fk_stat;

/* The best of the receiver's candidates, for the coherent (st[0]) and the
 * noncoherent (st[1]) decoder. */
static void fk_eval(const fk_met *M, const fk_cand *c, int nc, fk_stat st[2]) {
  float b0 = -1e30f, s0 = -1e30f, b1 = -1e30f, s1 = -1e30f;
  int i0 = 0, i1 = 0;
  for (int i = 0; i < nc; i++) {
    float t = M->mA[c[i].a] + M->mB[c[i].b];
    if (t > b0) {
      s0 = b0;
      b0 = t;
      i0 = i;
    } else if (t > s0)
      s0 = t;
    t = M->nA[c[i].a] + M->nB[c[i].b];
    if (t > b1) {
      s1 = b1;
      b1 = t;
      i1 = i;
    } else if (t > s1)
      s1 = t;
  }
  float e = sqrtf(24.0f * (M->eA + M->eB)) + 1e-20f;
  float ha = M->mA[c[i0].a] / (sqrtf(12.0f * M->eA) + 1e-20f), hb = M->mB[c[i0].b] / (sqrtf(12.0f * M->eB) + 1e-20f);
  st[0].rho = b0 / e;
  st[0].hmin = ha < hb ? ha : hb;
  st[0].mar = (b0 - s0) / e;
  st[0].best = i0;
  e = 6.0f * sqrtf(M->fA + M->fB) + 1e-20f;
  ha = M->nA[c[i1].a] / (sqrtf(18.0f * M->fA) + 1e-20f);
  hb = M->nB[c[i1].b] / (sqrtf(18.0f * M->fB) + 1e-20f);
  st[1].rho = b1 / e;
  st[1].hmin = ha < hb ? ha : hb;
  st[1].mar = (b1 - s1) / e;
  st[1].best = i1;
}

typedef struct {
  int kind; /* 0 coherent, 1 noncoherent */
  float rho, hmin, mar;
  int veto; /* refuse when the unique word's errors are at or under this; -1: no test */
  char name[48];
} fk_rule;

static int g_nrules;
static fk_rule g_rules[FK_MAXRULES];

static void fk_parse_rules(const char *s) {
  char buf[512];
  snprintf(buf, sizeof buf, "%s", s);
  g_nrules = 0;
  for (char *t = strtok(buf, ";"); t && g_nrules < FK_MAXRULES; t = strtok(NULL, ";")) {
    fk_rule *r = &g_rules[g_nrules];
    char k = 'c';
    r->rho = r->hmin = r->mar = -1.0f;
    r->veto = -1;
    if (sscanf(t, "%c:%f:%f:%f:%d", &k, &r->rho, &r->hmin, &r->mar, &r->veto) < 2) continue;
    r->kind = k == 'n';
    if (r->veto >= 0)
      snprintf(r->name, sizeof r->name, "%c:%.3f:%.3f:%.3f:uw%d", r->kind ? 'n' : 'c', r->rho, r->hmin, r->mar, r->veto);
    else
      snprintf(r->name, sizeof r->name, "%c:%.3f:%.3f:%.3f", r->kind ? 'n' : 'c', r->rho, r->hmin, r->mar);
    g_nrules++;
  }
}

static fk_met g_M; /* the metrics of the lock being judged */

static int fk_accept(const fk_rule *r, const fk_stat st[2]) {
  const fk_stat *s = &st[r->kind];
  if (r->veto >= 0 && g_M.uwd <= r->veto) return 0;
  return s->rho >= r->rho && s->hmin >= r->hmin && s->mar >= r->mar;
}

/* Blind soft decision of one Golay block (frame fr of the lock): the best
 * of the 4096 words by the coherent metric. */
static int fk_blind_block(const fk_lock *L, int fr) {
  static float m[4096], nm[4096];
  float e, f;
  fk_half(L, fr, m, nm, &e, &f);
  int best = 0;
  for (int d = 1; d < 4096; d++)
    if (m[d] > m[best]) best = d;
  return best;
}

/* --------------------------------------------------- SNR from one knock */

/* Three estimates of SNR3k from a lock's two frames, given the decided
 * candidate:
 *  [0] the modem's own estimator (ofdm_esno_est_calc + ofdm_snr_from_esno)
 *      on the 24 symbols;
 *  [1] data-aided, coherent: amplitude = mean of Re(r conj(s)), noise = the
 *      residual; Es/N0 to SNR3k by nc * rs / 3000 (the energy the FFT
 *      collects, no cyclic-prefix term);
 *  [2] data-aided moments with the pilots: per carrier and frame the 6 known
 *      symbols add to z, E|z|^2 = 36 S + 6 N and the mean power is S + N. */
static void fk_snr_est(struct OFDM *o, const fk_lock *L, const fk_cand *c, float est[3]) {
  complex float all[24];
  memcpy(all, L->np[0], sizeof L->np[0]);
  memcpy(all + 12, L->np[1], sizeof L->np[1]);
  est[0] = ofdm_snr_from_esno(o, ofdm_esno_est_calc(all, 24));
  static const float complex q[4] = {1.0f, I, -I, -1.0f};
  double conv = 10.0 * log10((double)o->nc * o->rs / 3000.0);
  double a = 0, tot = 0;
  for (int k = 0; k < 24; k++) {
    int d = k < 12 ? c->a : c->b;
    a += creal(all[k] * conjf(q[g_sym[d][k % 12]]));
    tot += creal(all[k]) * creal(all[k]) + cimag(all[k]) * cimag(all[k]);
  }
  a /= 24.0;
  double nv = (tot - 24.0 * a * a) / 23.0;
  est[1] = (float)(10.0 * log10((a * a + 1e-30) / (nv > 1e-30 ? nv : 1e-30)) + conv);
  double z2 = 0, t = 0;
  for (int fr = 0; fr < 2; fr++) {
    int d = fr ? c->b : c->a;
    for (int i = 0; i < 3; i++) {
      complex float z = L->pt[fr][i] + L->pn[fr][i];
      t += creal(L->pt[fr][i] * conjf(L->pt[fr][i])) + creal(L->pn[fr][i] * conjf(L->pn[fr][i]));
      for (int rr = 0; rr < 4; rr++) {
        complex float x = L->raw[fr][rr * 3 + i];
        z += x * conjf(q[g_sym[d][rr * 3 + i]]);
        t += creal(x * conjf(x));
      }
      z2 += creal(z * conjf(z));
    }
  }
  z2 /= 6.0; /* groups */
  t /= 36.0; /* symbols */
  double S = (z2 - 6.0 * t) / 30.0, N = t - S;
  if (S < 1e-30) S = 1e-30;
  if (N < 1e-30) N = 1e-30;
  est[2] = (float)(10.0 * log10(S / N) + conv);
}

/* ------------------------------------------------------------- utilities */

static struct freedv *g_txk, *g_txd; /* knocks (always flushed); stock bursts */

/* FKNOCK_DMIN=d in the environment: the caller's rule "send only words at
 * least d errors from DATAC16's unique word on the 22 of its bits that fall
 * in a knock".  A payload whose word is nearer is drawn again.  Unset (the
 * default) nothing is redrawn and every run is as before.  Why: a receiver
 * of today takes a knock near the word for a frame (legacy1: 6.4 % of
 * random knocks) and is lost for 3 s; and the unique-word veto of the
 * acceptance rule refuses such a knock. */
static int g_dmin;
static int fk_uw_dist22(struct OFDM *o, int a, int b);
static void fk_words(int type, int payload, int hash, int caller, uint16_t *a, uint16_t *b);
static int fk_far(fk_rng *r, int type, int payload, int hash, int caller) {
  if (g_dmin <= 0 || !g_txk) return payload;
  for (int tries = 0; tries < 100000; tries++) {
    uint16_t a, b;
    fk_words(type, payload, hash, caller, &a, &b);
    if (fk_uw_dist22(g_txk->ofdm, a, b) >= g_dmin) break;
    payload = fk_int(r, 256);
  }
  return payload;
}

static void fk_open_tx(void) {
  g_txk = freedv_open(FREEDV_MODE_DATAC16);
  g_txd = freedv_open(FREEDV_MODE_DATAC16);
  if (!g_txk || !g_txd) {
    fprintf(stderr, "freedv_open failed\n");
    exit(1);
  }
  freedv_set_frames_per_burst(g_txk, 1);
  freedv_set_frames_per_burst(g_txd, 1);
}

/* Feed buf[0..n) from the receiver's present state.  on_frame is called
 * after each captured frame; a non-zero return stops the feed. */
typedef int (*fk_frame_cb)(void *ctx, fk_rx *R, int frame);
typedef void (*fk_call_cb)(void *ctx, fk_rx *R, int ev);

static void fk_feed(fk_rx *R, const short *buf, long n, fk_frame_cb on_frame, fk_call_cb on_call, void *ctx) {
  long p = 0;
  for (;;) {
    int nin = freedv_nin(R->f), frame = -1;
    if (p + nin > n) break;
    int ev = fk_step(R, buf + p, nin, &frame);
    p += nin;
    if (on_call) on_call(ctx, R, ev);
    if (ev == FK_EV_FRAME && on_frame && on_frame(ctx, R, frame)) break;
  }
}

static int parse_list(const char *s, double *v, int max) {
  char buf[256];
  int n = 0;
  snprintf(buf, sizeof buf, "%s", s);
  for (char *t = strtok(buf, ","); t && n < max; t = strtok(NULL, ",")) v[n++] = atof(t);
  return n;
}

/* Analytic signal of x[0..n) by FFT (zero padded), for the envelope peak and
 * the fading path. */
static void fk_analytic(const float *x, int n, complex float *out) {
  static kiss_fft_cfg fwd, inv;
  static int cn;
  static kiss_fft_cpx *a, *b;
  int nfft = 1024;
  while (nfft < n + 1024) nfft <<= 1;
  if (cn != nfft) {
    free(fwd);
    free(inv);
    free(a);
    free(b);
    fwd = kiss_fft_alloc(nfft, 0, NULL, NULL);
    inv = kiss_fft_alloc(nfft, 1, NULL, NULL);
    a = malloc(sizeof *a * (size_t)nfft);
    b = malloc(sizeof *b * (size_t)nfft);
    cn = nfft;
  }
  memset(a, 0, sizeof *a * (size_t)nfft);
  for (int i = 0; i < n; i++) a[512 + i].r = x[i];
  kiss_fft(fwd, a, b);
  for (int k = 1; k < nfft / 2; k++) {
    b[k].r *= 2.0f;
    b[k].i *= 2.0f;
  }
  memset(&b[nfft / 2 + 1], 0, sizeof *b * (size_t)(nfft / 2 - 1));
  kiss_fft(inv, b, a);
  for (int i = 0; i < n; i++) out[i] = (a[512 + i].r + I * a[512 + i].i) / (float)nfft;
}

/* ------------------------------------------------------------ self-check 1 */

typedef struct {
  long true_start;
  int got; /* a lock on the knock gave two frames */
  fk_lock L;
  int nlocks;
  long last_err; /* of the last lock that was not on the knock */
  int last_post;
  float last_mx, last_foff;
} sc1_ctx;

static int sc1_frame(void *vc, fk_rx *R, int frame) {
  sc1_ctx *c = vc;
  if (frame != 1) return 0;
  c->nlocks++;
  if (!R->cur.via_post && labs(R->cur.est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL) {
    c->got = 1;
    c->L = R->cur;
    return 1;
  }
  c->last_err = R->cur.est_start - c->true_start;
  c->last_post = R->cur.via_post;
  c->last_mx = R->cur.timing_mx;
  c->last_foff = R->cur.foff;
  return 0;
}

/* All 48 bits back in N of N knocks, without noise and at a high SNR, at 0,
 * +25 and -50 Hz, the knock starting at a random sample. */
static int selfcheck1(int N, double snr_hi) {
  fk_rx R;
  fk_rng r;
  static short k[FK_KNOCK_N], buf[16000];
  static fk_met M;
  fk_cand cand[512];
  int fail = 0;
  if (fk_rx_open(&R)) return 1;
  /* the code itself: weights 0, 8, 12, 16, 24 only */
  {
    long w[25] = {0};
    for (int d = 0; d < 4096; d++) w[__builtin_popcount(g_cw[d])]++;
    printf("# Golay (24,12) weight distribution: w0=%ld w8=%ld w12=%ld w16=%ld w24=%ld (expect 1 759 2576 759 1)\n", w[0],
           w[8], w[12], w[16], w[24]);
    if (w[0] != 1 || w[8] != 759 || w[12] != 2576 || w[16] != 759 || w[24] != 1) fail = 1;
  }
  printf("# self-check 1: %d knocks per row; start = random sample; 'bits' = all 48 hard decisions right;\n", N);
  printf("#   'primed' = best of 512 is the knock sent (both decoders); err = est_start - true_start (samples);\n");
  printf("#   delay = audio consumed after the knock's last sample when frame 2's symbols are out (samples)\n");
  printf("# noise     offset(applied)  locked   bits  primed_c primed_n  err[min,max]  delay[min,mean,max]  rho_c[min]\n");
  for (int noisy = 0; noisy < 2; noisy++) {
    static const double offs[3] = {0.0, 25.0, -50.0};
    for (int oi = 0; oi < 3; oi++) {
      int locked = 0, bitsok = 0, pc = 0, pn = 0, busy = 0;
      long emin = 1 << 20, emax = -(1 << 20), dmin = 1 << 20, dmax = 0;
      double dsum = 0, rmin = 2;
      for (int t = 0; t < N; t++) {
        fk_seed(&r, 7001, (uint64_t)(noisy * 10 + oi), (uint64_t)t);
        int payload = fk_int(&r, 256), hash = 1 + fk_int(&r, 32767), cq = t & 1;
        int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payload, cq ? 0 : hash, -1, k);
        double ps = fk_norm(k, n, HEADROOM_PEAK);
        bench_freq_shift_real(k, n, offs[oi], FS);
        double sigma = noisy ? fk_sigma(ps, snr_hi) : 0.0;
        int lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
        for (int i = 0; i < total; i++) {
          double v = (i >= lead && i < lead + n) ? k[i - lead] : 0.0;
          buf[i] = clamp16(v + sigma * fk_gauss(&r), NULL);
        }
        sc1_ctx c = {.true_start = lead};
        fk_rx_reset(&R);
        fk_feed(&R, buf, total, sc1_frame, NULL, &c);
        if (!c.got) {
          printf("# no lock on the knock: row %s %+.0f Hz, trial %d, start %d, other locks %d (the last: err %ld, postamble detector %d, "
                 "timing_mx %.3f, foff %+.1f)\n",
                 noisy ? "+30 dB" : "none", offs[oi], t, lead, c.nlocks, c.last_err, c.last_post, (double)c.last_mx, (double)c.last_foff);
          /* a trial that began on the noise before the knock: the receiver
           * was not listening when the preamble came.  Not the knock's
           * fault, and counted apart. */
          if (noisy && c.nlocks > 0 && c.last_err < -FK_TOL) busy++;
          continue;
        }
        locked++;
        long err = c.L.est_start - lead, dly = c.L.pos_fr[1] - (lead + n);
        if (err < emin) emin = err;
        if (err > emax) emax = err;
        if (dly < dmin) dmin = dly;
        if (dly > dmax) dmax = dly;
        dsum += dly;
        /* hard decisions against the bits sent */
        uint16_t a, b;
        fk_words(FK_TYPE_KNOCK, payload, cq ? 0 : hash, -1, &a, &b);
        int ok = 1;
        for (int fr = 0; fr < 2; fr++)
          for (int s = 0; s < 12; s++) {
            complex float z = c.L.np[fr][s];
            float v[4] = {crealf(z), cimagf(z), -cimagf(z), -crealf(z)};
            int q = 0;
            for (int j = 1; j < 4; j++)
              if (v[j] > v[q]) q = j;
            if (q != g_sym[fr ? b : a][s]) ok = 0;
          }
        bitsok += ok;
        fk_knock_cands(hash, cand);
        fk_stat st[2];
        fk_metrics(&c.L, &M);
        fk_eval(&M, cand, 512, st);
        if (cand[st[0].best].payload == payload && cand[st[0].best].kind == cq) pc++;
        if (cand[st[1].best].payload == payload && cand[st[1].best].kind == cq) pn++;
        if (st[0].rho < rmin) rmin = st[0].rho;
      }
      printf("%-9s %+6.1f (%+7.3f)  %4d/%d %4d/%d %4d/%d %4d/%d   [%ld,%ld]      [%ld,%.0f,%ld]      %.3f\n",
             noisy ? "+30 dB" : "none", offs[oi], bench_freq_shift_applied_hz(FK_KNOCK_N, offs[oi], FS), locked, N, bitsok,
             N, pc, N, pn, N, emin, emax, dmin, locked ? dsum / locked : 0.0, dmax, rmin);
      fflush(stdout);
      if (busy) printf("#   %d knock(s) arrived while the receiver was in a trial it had begun on the noise before\n", busy);
      if (locked + busy != N || bitsok != locked || pc != locked || pn != locked) fail = 1;
    }
  }
  printf("# self-check 1: %s\n", fail ? "FAILED" : "passed");
  return fail;
}

/* ------------------------------------------------------------ self-check 2 */

typedef struct {
  double p, pk, pkenv;
  double cs, ce; /* sums of each instance's own crest factor, dB */
  int n;
  double out[6]; /* share of the energy outside +-B Hz of fc */
} lvl_acc;

static const double g_bands[6] = {100, 125, 150, 200, 300, 500};

static void lvl_add(lvl_acc *a, const short *x, int n, double fc) {
  static float xf[1 << 15];
  static complex float an[1 << 15];
  static kiss_fft_cfg cfg;
  static kiss_fft_cpx fi[1 << 15], fo[1 << 15];
  const int nfft = 1 << 15;
  if (n > nfft - 2048) return;
  double p = 0, pk = 0, pe = 0;
  for (int i = 0; i < n; i++) {
    xf[i] = x[i];
    p += (double)x[i] * x[i];
    if (fabs((double)x[i]) > pk) pk = fabs((double)x[i]);
  }
  fk_analytic(xf, n, an);
  for (int i = 0; i < n; i++)
    if (cabsf(an[i]) > pe) pe = cabsf(an[i]);
  a->p += p / n;
  a->cs += 20 * log10(pk / sqrt(p / n));
  a->ce += 20 * log10(pe / sqrt(p / n));
  if (pk > a->pk) a->pk = pk;
  if (pe > a->pkenv) a->pkenv = pe;
  if (!cfg) cfg = kiss_fft_alloc(nfft, 0, NULL, NULL);
  memset(fi, 0, sizeof fi);
  for (int i = 0; i < n; i++) fi[i].r = x[i];
  kiss_fft(cfg, fi, fo);
  double tot = 0, in[6] = {0};
  for (int k = 0; k <= nfft / 2; k++) {
    double e = (double)fo[k].r * fo[k].r + (double)fo[k].i * fo[k].i, f = k * FS / nfft;
    tot += e;
    for (int b = 0; b < 6; b++)
      if (fabs(f - fc) <= g_bands[b]) in[b] += e;
  }
  for (int b = 0; b < 6; b++) a->out[b] += 1.0 - in[b] / tot;
  a->n++;
}

static void lvl_print(const char *name, const lvl_acc *a) {
  double p = a->p / a->n;
  printf("%-22s %5d %9.0f %7.0f %7.0f %7.2f %7.2f  ", name, a->n, sqrt(p), a->pk, a->pkenv, a->cs / a->n, a->ce / a->n);
  for (int b = 0; b < 6; b++) printf(" %6.1f", 10 * log10(a->out[b] / a->n + 1e-12));
  printf("\n");
}

static int selfcheck2(void) {
  fk_rng r;
  static short x[40000];
  unsigned char payload[64];
  lvl_acc ak = {0}, ad = {0}, adf = {0}, ar = {0}, am = {0}, ab = {0}, ap = {0};
  struct OFDM *o = g_txd->ofdm;
  double fc = 0;
  for (int c = 0; c < o->nc + 2; c++) fc += (o->rx_nlower + c) * o->doc;
  fc = (o->fs / (2.0 * M_PI)) * fc / (o->nc + 2);
  fk_seed(&r, 7002, 0, 0);
  for (int t = 0; t < 200; t++) {
    int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, fk_int(&r, 256), fk_int(&r, 32768), -1, x);
    lvl_add(&ak, x, n, fc);
    uint8_t bits[72];
    for (int i = 0; i < 3; i++) fk_cw_bits(fk_int(&r, 4096), bits + 24 * i);
    n = fk_tx(g_txk, bits, 3, x);
    lvl_add(&ar, x, n, fc);
  }
  for (int t = 0; t < 50; t++) {
    int n = fk_datac16_burst(g_txd, &r, x, payload);
    lvl_add(&ad, x, n, fc);
    /* the payload alone (28 modem frames), without preamble and postamble */
    lvl_add(&adf, x + FK_SPF, n - 2 * FK_SPF, fc);
  }
  {
    int16_t *pat = calloc((size_t)mfsk_pattern_max_tx_samples(), sizeof *pat);
    int n = mfsk_pattern_tx(pat, 0);
    lvl_add(&am, pat, n, 1500.0);
    n = mfsk_pattern_tx(pat, 1);
    lvl_add(&ab, pat, n, 1500.0);
    free(pat);
    mpsk_t *m = mpsk_open(mpsk_level_index("pskc"));
    if (m) {
      uint8_t fr[64] = {0};
      static int16_t ps[40000];
      for (int i = 0; i < mpsk_frame_bytes(m); i++) fr[i] = (uint8_t)fk_int(&r, 256);
      if (mpsk_tx_samples(m) <= 30000) {
        n = mpsk_modulate(m, fr, ps, 16384.0);
        lvl_add(&ap, ps, n, 1500.0);
      }
      mpsk_close(m);
    }
  }
  printf("# self-check 2: levels and spectrum at the modem's own output scale; DATAC16 centre %.1f Hz\n", fc);
  printf("# crest = peak over rms, the mean of each instance's own: 'smp' from the samples (the bench's peak), 'env' from\n");
  printf("#   the analytic envelope (PEP; a longer signal has more samples to peak in); peak/envpk = the largest seen\n");
  printf("# out(B) = share of the energy outside fc +- B Hz, dB (whole burst, edges included)\n");
  printf("# signal                  n       rms    peak  envpk  crest_smp crest_env  out100 out125 out150 out200 out300 out500\n");
  lvl_print("fast knock (0.352 s)", &ak);
  lvl_print("3-frame reply (0.462 s)", &ar);
  lvl_print("DATAC16 burst (3.3 s)", &ad);
  lvl_print("DATAC16 payload only", &adf);
  lvl_print("MFSK pattern ACK", &am);
  lvl_print("MFSK pattern BREAK", &ab);
  if (ap.n) lvl_print("PSKC frame", &ap);
  double pk_k = ak.p / ak.n, pk_d = ad.p / ad.n;
  double ck = ak.cs / ak.n, cd = ad.cs / ad.n, cm = am.cs / am.n;
  double cke = ak.ce / ak.n, cde = ad.ce / ad.n, cme = am.ce / am.n;
  printf("# knock mean power against the DATAC16 burst's: %+.2f dB; peak %+.2f dB; crest %+.2f dB (smp), %+.2f dB (env)\n",
         10 * log10(pk_k / pk_d), 20 * log10(ak.pk / ad.pk), ck - cd, cke - cde);
  printf("# equal-peak axis: SNR at equal peak = SNR(mean power) + shift.  Reference = the DATAC16 burst:\n");
  printf("#   knock curves shift %+.2f dB (smp) / %+.2f dB (env); MFSK pattern %+.2f / %+.2f dB\n", ck - cd, cke - cde,
         cm - cd, cme - cde);
  printf("#   (a positive shift means the waveform needs that many dB more peak power for the same mean-power SNR)\n");
  int ok = fabs(ck - cd) <= 0.5 || fabs(cke - cde) <= 0.5;
  printf("# self-check 2: crest within 0.5 dB of the DATAC16 burst: %s\n", ok ? "yes" : "NO (see the report)");
  return 0;
}

/* ------------------------------------------------------------ self-check 3 */

/* Real DATAC16 frames through this bench's channel code, counted as
 * utils/acq_tuning_sweep counts them (burst at sample 0 after an unsync,
 * a tail of one burst length of noise, "acquired" = FREEDV_RX_SYNC seen,
 * which the modem sets in trial as well as in synced). */
static int selfcheck3(int N, int lead_max) {
  fk_rx R;
  fk_rng r;
  static short b[40000], buf[80000];
  unsigned char payload[64];
  if (fk_rx_open(&R)) return 1;
  int nbytes = freedv_get_bits_per_modem_frame(g_txd) / 8;
  printf("# self-check 3: real DATAC16 frames, AWGN, %d a point, timing_mx_thresh %.2f, lead 0..%d samples\n", N,
         (double)freedv_get_timing_mx_thresh(R.f), lead_max);
  printf("# stored (docs/ACQ-TUNING-FINDINGS.md, thresh 0.40, 100 a point): acquired 32 51 79 98 100, delivered 9 34 67 91 95\n");
  printf("# acquired = FREEDV_RX_SYNC seen (trial counts, preamble or postamble); pre = a trial on the preamble itself\n");
  printf("# snr3k  acquired                        delivered                       synced  pre_trial                       post_only  clip\n");
  for (int snr = -13; snr <= -9; snr++) {
    long acq = 0, del = 0, syn = 0, pre = 0, postonly = 0, clipped = 0, tot = 0;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, 7003, (uint64_t)(snr + 100), (uint64_t)t);
      int n = fk_datac16_burst(g_txd, &r, b, payload);
      double ps = fk_norm(b, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
      int lead = lead_max > 0 ? fk_int(&r, lead_max + 1) : 0, total = lead + 2 * n + 2000;
      for (int i = 0; i < total; i++) {
        double v = (i >= lead && i < lead + n) ? b[i - lead] : 0.0;
        buf[i] = clamp16(v + sigma * fk_gauss(&r), (i >= lead && i < lead + n) ? &clipped : NULL);
      }
      tot += n;
      fk_rx_reset(&R);
      int saw = 0, got = 0, sy = 0, pr = 0, po = 0;
      long p = 0;
      while (p < lead + 2 * n) {
        int nin = freedv_nin(R.f);
        int ev = fk_step(&R, buf + p, nin, NULL);
        p += nin;
        if (freedv_get_rx_status(R.f) & FREEDV_RX_SYNC) saw = 1;
        if (R.o->sync_state == synced) sy = 1;
        if (ev == FK_EV_LOCK) {
          if (R.cur.via_post)
            po = 1;
          else if (labs(R.cur.est_start - (lead + FK_TXDELAY + FK_RXDELAY)) <= FK_TOL)
            pr = 1; /* a stock burst carries its transmit filter's delay too */
        }
        if (R.nbytes > 0 && !(freedv_get_rx_status(R.f) & FREEDV_RX_BIT_ERRORS) && !memcmp(R.out, payload, (size_t)nbytes))
          got = 1;
      }
      acq += saw;
      del += got;
      syn += sy;
      pre += pr;
      postonly += (po && !pr);
    }
    char s1[64], s2[64], s3[64];
    printf("%5d   %s  %s  %5ld   %s  %5ld    %.3f%%\n", snr, pct(acq, N, s1, sizeof s1), pct(del, N, s2, sizeof s2), syn,
           pct(pre, N, s3, sizeof s3), postonly, 100.0 * clipped / tot);
    fflush(stdout);
  }
  return 0;
}

/* ------------------------------------------------ A, F, G: a knock in AWGN */

typedef struct {
  long true_start;
  const fk_cand *cand;
  int ncand, want; /* index of the candidate sent */
  int locked;      /* a lock on the knock itself */
  int have2;       /* ... that produced two frames */
  int best_ok[2];  /* best candidate is the one sent, any statistic (per decoder) */
  int right[FK_MAXRULES], wrongp[FK_MAXRULES], wrongk[FK_MAXRULES];
  long delay;
  float est[3];
  int have_est;
  fk_stat st[2];
  FILE *dump;
  const char *tag;
  double snr, foff;
  long idx;
  struct OFDM *o;
} kn_ctx;

static int kn_frame(void *vc, fk_rx *R, int frame) {
  kn_ctx *c = vc;
  if (frame != 1) return 0;
  fk_lock *L = &R->cur;
  int on = !L->via_post && labs(L->est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL;
  fk_stat st[2];
  fk_metrics(L, &g_M);
  fk_eval(&g_M, c->cand, c->ncand, st);
  for (int i = 0; i < g_nrules; i++) {
    if (!fk_accept(&g_rules[i], st)) continue;
    int b = st[g_rules[i].kind].best;
    if (b == c->want)
      c->right[i] = 1;
    else if (c->cand[b].payload != c->cand[c->want].payload)
      c->wrongp[i] = 1;
    else
      c->wrongk[i] = 1;
  }
  if (on) {
    c->locked = c->have2 = 1;
    c->best_ok[0] = st[0].best == c->want;
    c->best_ok[1] = st[1].best == c->want;
    c->delay = L->pos_fr[1];
    c->st[0] = st[0];
    c->st[1] = st[1];
    fk_snr_est(c->o, L, &c->cand[c->want], c->est);
    c->have_est = 1;
  }
  if (c->dump)
    fprintf(c->dump, "%s,%.1f,%.0f,%ld,%d,%d,%.3f,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%.4f,%d\n", c->tag, c->snr, c->foff, c->idx, on,
            L->via_post, (double)L->timing_mx, (double)st[0].rho, (double)st[0].hmin, (double)st[0].mar,
            st[0].best == c->want, (double)st[1].rho, (double)st[1].hmin, (double)st[1].mar, st[1].best == c->want);
  return on;
}

static void kn_call(void *vc, fk_rx *R, int ev) {
  kn_ctx *c = vc;
  if (ev == FK_EV_LOCK && !R->cur.via_post && labs(R->cur.est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL) c->locked = 1;
}

/* kind: 0 directed knock, 1 CQ knock, 2 the reply (caller's 256 candidates) */
static int run_awgn(uint64_t seed, int N, double lo, double hi, double step, const char *offs_s, int kind, const char *dumpname) {
  fk_rx R;
  fk_rng r;
  static short k[FK_KNOCK_N], buf[16000];
  static fk_cand cand[512];
  double offs[8];
  int noff = parse_list(offs_s, offs, 8);
  static const char *kn[3] = {"directed", "cq", "ack"};
  FILE *dump = dumpname ? fopen(dumpname, "w") : NULL;
  if (fk_rx_open(&R)) return 1;
  if (dump) fprintf(dump, "tag,snr,foff,trial,on_knock,post,timing_mx,c_rho,c_hmin,c_mar,c_ok,n_rho,n_hmin,n_mar,n_ok\n");
  printf("# awgn: %s, seed %llu, %d knocks a point, candidates %d\n", kn[kind], (unsigned long long)seed, N, kind == 2 ? 256 : 512);
  printf("# lock = the receiver went to trial on the knock's preamble (within %d samples); dec|lock = best candidate is the\n", FK_TOL);
  printf("#   one sent (no threshold), per decoder; per rule: right (accepted, payload and kind right) / wrong payload / wrong kind\n");
  printf("# rules:");
  for (int i = 0; i < g_nrules; i++) printf(" [%d] %s", i, g_rules[i].name);
  printf("\n# snr3k  foff   lock    best_c  best_n |");
  for (int i = 0; i < g_nrules; i++) printf(" r%d:right wrongP wrongK |", i);
  printf(" delay_ms(mean,max)  snr_est bias/sd: modem  coh  mom   clip%%\n");
  for (double snr = lo; snr <= hi + 1e-6; snr += step) {
    for (int oi = 0; oi < noff; oi++) {
      long lock = 0, b0 = 0, b1 = 0, right[FK_MAXRULES] = {0}, wp[FK_MAXRULES] = {0}, wk[FK_MAXRULES] = {0};
      long clipped = 0, tot = 0, dmax = 0, nest = 0;
      double dsum = 0, es[3] = {0}, es2[3] = {0};
      for (int t = 0; t < N; t++) {
        fk_seed(&r, seed, (uint64_t)(1000 + kind * 100000 + (int)lrint((snr + 100) * 10) * 10 + oi), (uint64_t)t);
        int payload = fk_int(&r, 256), hash = 1 + fk_int(&r, 32767), caller = fk_int(&r, 128), n, ncand, want;
        payload = fk_far(&r, kind == 2 ? FK_TYPE_ACK : FK_TYPE_KNOCK, payload, kind == 1 ? 0 : hash, kind == 2 ? caller : -1);
        if (kind == 2) {
          n = fk_knock_tx(g_txk, FK_TYPE_ACK, payload, hash, caller, k);
          ncand = fk_ack_cands(hash, caller, cand);
          want = payload;
        } else {
          n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payload, kind ? 0 : hash, -1, k);
          ncand = fk_knock_cands(hash, cand);
          want = kind * 256 + payload;
        }
        double ps = fk_norm(k, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
        bench_freq_shift_real(k, n, offs[oi], FS);
        int lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
        for (int i = 0; i < total; i++) {
          int in = i >= lead && i < lead + n;
          buf[i] = clamp16((in ? k[i - lead] : 0.0) + sigma * fk_gauss(&r), in ? &clipped : NULL);
        }
        tot += n;
        kn_ctx c;
        memset(&c, 0, sizeof c);
        c.true_start = lead;
        c.cand = cand;
        c.ncand = ncand;
        c.want = want;
        c.dump = dump;
        c.tag = kn[kind];
        c.snr = snr;
        c.foff = offs[oi];
        c.idx = t;
        c.o = R.o;
        fk_rx_reset(&R);
        fk_feed(&R, buf, total, kn_frame, kn_call, &c);
        lock += c.locked;
        b0 += c.best_ok[0];
        b1 += c.best_ok[1];
        for (int i = 0; i < g_nrules; i++) {
          right[i] += c.right[i];
          wp[i] += c.wrongp[i];
          wk[i] += c.wrongk[i];
        }
        if (c.have2) {
          long d = c.delay - (lead + n);
          dsum += d;
          if (d > dmax) dmax = d;
        }
        if (c.have_est && c.best_ok[0]) {
          nest++;
          for (int e = 0; e < 3; e++) {
            es[e] += c.est[e] - snr;
            es2[e] += (c.est[e] - snr) * (c.est[e] - snr);
          }
        }
      }
      printf("%6.1f %+5.0f  %5ld  %5ld  %5ld |", snr, offs[oi], lock, b0, b1);
      for (int i = 0; i < g_nrules; i++) printf("    %5ld %5ld %5ld |", right[i], wp[i], wk[i]);
      printf("  %5.1f %5.1f   ", lock ? dsum / lock / 8.0 : 0.0, dmax / 8.0);
      for (int e = 0; e < 3; e++) {
        double m = nest ? es[e] / nest : 0, sd = nest > 1 ? sqrt(fabs(es2[e] / nest - m * m)) : 0;
        printf(" %+5.2f/%4.2f", m, sd);
      }
      printf("  %.3f\n", 100.0 * clipped / tot);
      fflush(stdout);
    }
  }
  if (dump) fclose(dump);
  return 0;
}

/* ----------------------------------- false accepts: shared by C1..C4 runs */

static int fk_uw_dist22(struct OFDM *o, int a, int b);

typedef struct {
  int nrx;
  int hash[FK_MAXRX];
  fk_cand cand[FK_MAXRX][512];
  long events;                      /* locks that gave two frames */
  long acc[FK_MAXRULES];            /* accepts over events x receivers */
  long acc_rx[FK_MAXRULES][FK_MAXRX];
  long acc_ev[FK_MAXRULES];         /* events with an accept at any receiver */
  FILE *dump;
  const char *tag;
  float floor_c, floor_n;
  int pre_only;  /* leave out locks of the postamble detector (see run_noise) */
  long skipped;
  /* every decision's (rho, hmin), per decoder: the ROC of any rule on the
   * two is read from this (utils/fknock_roc.py) */
  unsigned h2[2][FK_HR][FK_HH];
  char histname[512];
} fa_ctx;

static void fa_hist(fa_ctx *a, const fk_stat st[2]) {
  for (int k = 0; k < 2; k++) {
    int rb = (int)floor((st[k].rho - 0.30) * 100.0 + 1e-4), hb = (int)floor((st[k].hmin + 0.28) * 50.0 + 1e-4);
    if (rb < 0) rb = 0;
    if (rb >= FK_HR) rb = FK_HR - 1;
    if (hb < 0) hb = 0;
    if (hb >= FK_HH) hb = FK_HH - 1;
    a->h2[k][rb][hb]++;
  }
}

static void fa_init(fa_ctx *a, uint64_t seed, int nrx, const char *tag, const char *dumpname) {
  fk_rng r;
  memset(a, 0, sizeof *a);
  a->nrx = nrx;
  a->tag = tag;
  a->floor_c = 0.50f;
  a->floor_n = 0.62f;
  fk_seed(&r, seed, 424242, 0);
  for (int i = 0; i < nrx; i++) {
    a->hash[i] = 1 + fk_int(&r, 32767);
    fk_knock_cands(a->hash[i], a->cand[i]);
  }
  if (dumpname) {
    a->dump = fopen(dumpname, "w");
    if (a->dump) fprintf(a->dump, "tag,event,post,timing_mx,c_rho,c_hmin,c_mar,n_rho,n_hmin,n_mar\n");
    snprintf(a->histname, sizeof a->histname, "%s.hist", dumpname);
  }
}

/* A lock's two frames against every receiver of the set.  skip_hash: a
 * receiver with this hash is left out (it would be right to accept). */
static void fa_event(fa_ctx *a, const fk_lock *L, int skip_hash) {
  fk_stat st[2];
  int any[FK_MAXRULES] = {0};
  if (a->pre_only && L->via_post) {
    a->skipped++;
    return;
  }
  fk_metrics(L, &g_M);
  for (int x = 0; x < a->nrx; x++) {
    if (a->hash[x] == skip_hash) continue;
    fk_eval(&g_M, a->cand[x], 512, st);
    fa_hist(a, st);
    for (int i = 0; i < g_nrules; i++)
      if (fk_accept(&g_rules[i], st)) {
        a->acc[i]++;
        a->acc_rx[i][x]++;
        any[i] = 1;
      }
    if (x == 0 && a->dump && (st[0].rho >= a->floor_c || st[1].rho >= a->floor_n))
      fprintf(a->dump, "%s,%ld,%d,%.3f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", a->tag, a->events, L->via_post, (double)L->timing_mx,
              (double)st[0].rho, (double)st[0].hmin, (double)st[0].mar, (double)st[1].rho, (double)st[1].hmin, (double)st[1].mar);
  }
  for (int i = 0; i < g_nrules; i++) a->acc_ev[i] += any[i];
  a->events++;
}

static void fa_print(const fa_ctx *a, const char *what, double per /* hours, or 0 */) {
  long pairs = a->events * a->nrx;
  if (a->dump) fprintf(a->dump, "#events,%ld\n", a->events); /* the rows are those over the floors only */
  if (a->histname[0]) {
    FILE *h = fopen(a->histname, "w");
    if (h) {
      fprintf(h, "# %s: decisions %ld; decoder (c/n), rho bin (0.30 + 0.01 i, the first holds all below), "
                 "hmin bin (-0.28 + 0.02 j), count\n", what, pairs);
      for (int k = 0; k < 2; k++)
        for (int i = 0; i < FK_HR; i++)
          for (int j = 0; j < FK_HH; j++)
            if (a->h2[k][i][j]) fprintf(h, "%c,%d,%d,%u\n", k ? 'n' : 'c', i, j, a->h2[k][i][j]);
      fclose(h);
    }
  }
  printf("# %s: %ld lock events with two frames x %d receiver hashes = %ld decisions\n", what, a->events, a->nrx, pairs);
  for (int i = 0; i < g_nrules; i++) {
    long mx = 0;
    for (int x = 0; x < a->nrx; x++)
      if (a->acc_rx[i][x] > mx) mx = a->acc_rx[i][x];
    double up = pois_up(a->acc[i]);
    printf("  rule %d %-24s accepts %6ld  per decision %.2e (95%% upper %.2e)  worst receiver %ld/%ld  events with any accept %ld",
           i, g_rules[i].name, a->acc[i], pairs ? (double)a->acc[i] / pairs : 0, pairs ? up / pairs : 0, mx, a->events, a->acc_ev[i]);
    if (per > 0) printf("  per receiver-hour %.4f (95%% upper %.4f)", a->acc[i] / (per * a->nrx), up / (per * a->nrx));
    printf("\n");
  }
  fflush(stdout);
}

/* C1: noise only.  thresh < 0: the stock threshold (the receiver as it is:
 * trial locks an hour are today's false holds); else freedv's threshold is
 * lowered with its public setter so that noise locks often (calibration of
 * the statistic's null distribution). */
static int run_noise(uint64_t seed, double hours, double thresh, int nrx, const char *dumpname) {
  fk_rx R;
  fk_rng r;
  static fa_ctx a;
  if (fk_rx_open(&R)) return 1;
  if (thresh >= 0) freedv_set_timing_mx_thresh(R.f, (float)thresh);
  fa_init(&a, seed, nrx, "noise", dumpname);
  /* With the threshold lowered the receiver locks at nearly every search.  A
   * lock of its postamble detector steps back a packet in its buffer, which a
   * trial that failed a moment before has just zeroed: those "frames" are
   * silence, not noise, and would thin the null distribution.  Calibration
   * takes the preamble detector's locks only. */
  a.pre_only = thresh >= 0;
  fk_seed(&r, seed, 31337, 0);
  long total = (long)(hours * 3600.0 * FS), locks = 0, post = 0, uw = 0, blind_pass = 0, blind_n = 0, sync_samples = 0;
  short chunk[4096];
  long nlock_hist[11] = {0};
  printf("# noise only: seed %llu, %.2f h of audio, timing_mx_thresh %.2f%s, sigma 3000\n", (unsigned long long)seed, hours,
         (double)freedv_get_timing_mx_thresh(R.f), thresh >= 0 ? " (LOWERED: calibration, not the receiver's rate)" : " (stock)");
  fk_rx_reset(&R);
  while (R.pos < total) {
    int nin = freedv_nin(R.f), frame = -1;
    for (int i = 0; i < nin; i++) chunk[i] = clamp16(3000.0 * fk_gauss(&r), NULL);
    int ev = fk_step(&R, chunk, nin, &frame);
    if (R.o->sync_state != search) sync_samples += nin;
    if (ev == FK_EV_LOCK) {
      locks++;
      post += R.cur.via_post;
      int b = (int)(R.cur.timing_mx * 10.0f);
      nlock_hist[b > 10 ? 10 : b]++;
    }
    if (ev == FK_EV_FRAME && frame == 1) fa_event(&a, &R.cur, -1);
    if (ev == FK_EV_FRAME && frame == 2 && !(a.pre_only && R.cur.via_post)) {
      uint16_t w[3];
      for (int f = 0; f < 3; f++) w[f] = (uint16_t)fk_blind_block(&R.cur, f);
      blind_n++;
      blind_pass += fk_reply3_check(w, 77, NULL);
      uw += R.cur.uw_pass;
    }
  }
  double h = (double)R.pos / FS / 3600.0;
  printf("# trial locks %ld in %.3f h = %.2f an hour (95%% upper %.2f); by the postamble detector %ld; unique word passed %ld\n",
         locks, h, locks / h, pois_up(locks) / h, post, uw);
  printf("# share of the time with sync reported (trial or synced): %.4f%%\n", 100.0 * sync_samples / (double)R.pos);
  if (a.pre_only) printf("# calibration: %ld locks of the postamble detector left out (they read a zeroed buffer)\n", a.skipped);
  fa_print(&a, "noise", h);
  printf("# blind 3-frame reply check on the same locks: %ld passed of %ld (2^-16 = 1.5e-5 expected each)\n", blind_pass, blind_n);
  if (a.dump) fclose(a.dump);
  return 0;
}

typedef struct {
  fa_ctx *a;
  long true_start;
  int on_lock, any2, skip;
} fa_trial;

static int fa_frame(void *vc, fk_rx *R, int frame) {
  fa_trial *c = vc;
  if (frame != 1) return 0;
  fa_event(c->a, &R->cur, c->skip);
  c->any2 = 1;
  if (!R->cur.via_post && labs(R->cur.est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL) {
    c->on_lock = 1;
    return 1;
  }
  return 0;
}

/* C2: foreign DATAC16 frames, cut to the preamble and three modem frames. */
static int run_foreign(uint64_t seed, int N, double snr, int nrx, const char *dumpname) {
  fk_rx R;
  fk_rng r;
  static fa_ctx a;
  static short b[40000], buf[16000];
  unsigned char payload[64];
  if (fk_rx_open(&R)) return 1;
  fa_init(&a, seed, nrx, "datac16", dumpname);
  long onlock = 0, clipped = 0, tot = 0;
  for (int t = 0; t < N; t++) {
    fk_seed(&r, seed, 555000 + (uint64_t)lrint((snr + 100) * 10), (uint64_t)t);
    int nfull = fk_datac16_burst(g_txd, &r, b, payload), n = 4 * FK_SPF;
    double ps = fk_norm(b, nfull, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
    int lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
    for (int i = 0; i < total; i++) {
      int in = i >= lead && i < lead + n;
      buf[i] = clamp16((in ? b[i - lead] : 0.0) + sigma * fk_gauss(&r), in ? &clipped : NULL);
    }
    tot += n;
    fa_trial c = {.a = &a, .true_start = lead + FK_TXDELAY, .skip = -1}; /* a stock burst: its filter's delay */
    fk_rx_reset(&R);
    fk_feed(&R, buf, total, fa_frame, NULL, &c);
    onlock += c.on_lock;
  }
  char s[64];
  printf("# foreign DATAC16 frames (preamble + 3 modem frames of a real burst, random payload + CRC): seed %llu, SNR %+.1f dB, clip %.3f%%\n",
         (unsigned long long)seed, snr, 100.0 * clipped / tot);
  printf("# locked on the preamble with two frames read: %s\n", pct(onlock, N, s, sizeof s));
  fa_print(&a, "foreign DATAC16", 0);
  /* A DATAC16 frame's first two modem frames carry 22 bits of its unique
   * word, the same in every frame.  A gateway whose candidates lie near that
   * pattern accepts more of them: per receiver hash, the smallest distance
   * of its 512 candidates to the pattern on those 22 bits, and its accepts. */
  printf("# per receiver hash: hash, min errors of a candidate against the unique word's 22 bits, accepts per rule (of %ld events)\n", a.events);
  for (int x = 0; x < a.nrx; x++) {
    int dmin = 99;
    for (int i = 0; i < 512; i++) {
      int d = fk_uw_dist22(R.o, a.cand[x][i].a, a.cand[x][i].b);
      if (d < dmin) dmin = d;
    }
    printf("#  %5d  d22min %2d ", a.hash[x], dmin);
    for (int i = 0; i < g_nrules; i++) printf(" %5ld", a.acc_rx[i][x]);
    printf("\n");
  }
  if (a.dump) fclose(a.dump);
  return 0;
}

/* C3: knocks for other gateways.  mode 0: every receiver hash random (drawn
 * per knock); mode 1: the 15 hashes one bit from the knock's. */
static int run_other(uint64_t seed, int N, double snr, int mode, int nrx, const char *dumpname) {
  fk_rx R;
  fk_rng r;
  static fa_ctx a;
  static short k[FK_KNOCK_N], buf[16000];
  if (fk_rx_open(&R)) return 1;
  if (mode == 1) nrx = 15;
  fa_init(&a, seed, nrx, mode ? "otherbit" : "other", dumpname);
  long onlock = 0;
  for (int t = 0; t < N; t++) {
    fk_seed(&r, seed, 666000 + (uint64_t)mode * 5000 + (uint64_t)lrint((snr + 100) * 10), (uint64_t)t);
    int payload = fk_int(&r, 256), hash = 1 + fk_int(&r, 32767);
    for (int x = 0; x < nrx; x++) {
      int h;
      if (mode == 1)
        h = hash ^ (1 << x);
      else
        do h = 1 + fk_int(&r, 32767);
        while (h == hash);
      if (h == 0) h = hash; /* skipped below */
      a.hash[x] = h;
      fk_knock_cands(h, a.cand[x]);
    }
    int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payload, hash, -1, k);
    double ps = fk_norm(k, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
    int lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
    for (int i = 0; i < total; i++) buf[i] = clamp16(((i >= lead && i < lead + n) ? k[i - lead] : 0.0) + sigma * fk_gauss(&r), NULL);
    fa_trial c = {.a = &a, .true_start = lead, .skip = hash};
    fk_rx_reset(&R);
    fk_feed(&R, buf, total, fa_frame, NULL, &c);
    onlock += c.on_lock;
  }
  char s[64];
  printf("# knocks for another gateway (%s): seed %llu, SNR %+.1f dB; locked with two frames: %s\n",
         mode ? "the receiver's hash is one bit from the knock's" : "random receiver hashes, new for every knock",
         (unsigned long long)seed, snr, pct(onlock, N, s, sizeof s));
  fa_print(&a, mode ? "other gateway, 1 bit" : "other gateway, random", 0);
  if (a.dump) fclose(a.dump);
  return 0;
}

/* C4: Mercury's other signals in front of a primed receiver. */
static int run_signals(uint64_t seed, int N, double snr, int nrx) {
  fk_rx R;
  fk_rng r;
  enum { SIGMAX = 400000 };
  static short buf[SIGMAX + 16000];
  static int16_t sig[SIGMAX];
  if (fk_rx_open(&R)) return 1;
  static const char *names[5] = {"PSKC frame", "MFSK pattern ACK", "MFSK pattern BREAK", "MFSK HAIL tone list", "MFSK frame"};
  mpsk_t *mp = mpsk_open(mpsk_level_index("pskc"));
  const modem_backend_t *be = &modem_backend_mfsk;
  void *mctx = be->open(MERCURY_MODE_MFSK);
  mfsk_t mh;
  mfsk_init(&mh, 32, 50, 1);
  printf("# other Mercury signals, each %d times at SNR %+.1f dB (mean power over the signal), seed %llu\n", N, snr,
         (unsigned long long)seed);
  printf("# samples a signal: PSKC %d, MFSK pattern %d, MFSK frame %d\n", mp ? mpsk_tx_samples(mp) : 0, mfsk_pattern_max_tx_samples(),
         mctx ? be->n_tx_samples(mctx) : 0);
  for (int s = 0; s < 5; s++) {
    static fa_ctx a;
    fa_init(&a, seed, nrx, names[s], NULL);
    long locks = 0, trials_locked = 0, uw = 0;
    double secs = 0;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, seed, 777000 + (uint64_t)s * 1000 + (uint64_t)lrint((snr + 100) * 10), (uint64_t)t);
      int n = 0;
      uint8_t fr[256];
      for (int i = 0; i < 256; i++) fr[i] = (uint8_t)fk_int(&r, 256);
      if (s == 0 && mp && mpsk_tx_samples(mp) <= SIGMAX)
        n = mpsk_modulate(mp, fr, sig, 16384.0);
      else if (s == 1)
        n = mfsk_pattern_tx(sig, 0);
      else if (s == 2)
        n = mfsk_pattern_tx(sig, 1);
      else if (s == 3) {
        mfsk_pattern_set_lists(mh.hail_tones, NULL);
        n = mfsk_pattern_tx(sig, 0);
        mfsk_pattern_set_lists(NULL, NULL);
      } else if (s == 4 && mctx && be->n_tx_samples(mctx) <= SIGMAX)
        n = be->rawdata_tx(mctx, sig, fr);
      if (n <= 0) continue;
      double ps = fk_norm(sig, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
      int lead = 1760 + fk_int(&r, 880), total = lead + n + 4400, had = 0;
      if (total > SIGMAX + 16000) continue;
      for (int i = 0; i < total; i++) buf[i] = clamp16(((i >= lead && i < lead + n) ? sig[i - lead] : 0.0) + sigma * fk_gauss(&r), NULL);
      secs += total / FS;
      fk_rx_reset(&R);
      long p = 0;
      for (;;) {
        int nin = freedv_nin(R.f), frame = -1;
        if (p + nin > total) break;
        int ev = fk_step(&R, buf + p, nin, &frame);
        p += nin;
        if (ev == FK_EV_LOCK) {
          locks++;
          had = 1;
        }
        if (ev == FK_EV_FRAME && frame == 1) fa_event(&a, &R.cur, -1);
        if (ev == FK_EV_FRAME && frame == 2) uw += R.cur.uw_pass;
      }
      trials_locked += had;
    }
    printf("# %s: %.0f s of audio, trial locks %ld (in %ld of %d signals), unique word passed %ld\n", names[s], secs, locks,
           trials_locked, N, uw);
    fa_print(&a, names[s], 0);
  }
  if (mp) mpsk_close(mp);
  return 0;
}

/* ------------------------------------------------------------- D: fading */

/* The signal through the project's Watterson model, no noise from the model
 * (the bench adds its own, set from the unfaded mean power, so "mean SNR"
 * is the SNR a static path of the channel's mean gain would give).  The
 * signal is made analytic by FFT, faded, and its real part taken, as
 * utils/chanutil.c does with a Hilbert FIR.  The model is seeded BEFORE the
 * paths are added, so the taps' filter history comes from the seed too and
 * the fade is in its steady state at the first sample.  compat: chanutil's
 * order instead (paths, then the seed, then its warm-up), for the check
 * against chanutil_run(). */
static int fk_fade(const char *chan, unsigned seed, int compat, const float *x, int n, float *y) {
  watterson_t w;
  static complex float an[1 << 17];
  static COMP cx[1 << 17];
  if (n > (1 << 17) - 2048) return -1;
  if (watterson_init(&w, 8000) != 0) return -1;
  if (!compat) watterson_seed(&w, seed);
  int rc = 0;
  float mind = 1e9f;
  if (!strncmp(chan, "flat", 4)) {
    float d = (float)atof(chan + 4);
    rc = watterson_add_path(&w, 0.0f, d, 0.0f, 1.0f) < 0 ? -1 : 0;
    mind = d;
  } else {
    const watterson_preset_t *p = watterson_preset_find(chan);
    rc = p ? watterson_apply_preset(&w, p) : -1;
    if (p)
      for (int i = 0; i < p->npaths; i++)
        if (p->path[i].doppler_hz > 0 && p->path[i].doppler_hz < mind) mind = p->path[i].doppler_hz;
  }
  if (rc) {
    watterson_dispose(&w);
    return -1;
  }
  watterson_set_noise(&w, -200.0f);
  if (compat) {
    watterson_seed(&w, seed);
    double ws = 5.0 / mind;
    if (ws < 2.0) ws = 2.0;
    if (ws > 20.0) ws = 20.0;
    int wn = (int)(ws * 8000);
    COMP *z = calloc((size_t)wn, sizeof *z);
    watterson_process(&w, z, wn);
    free(z);
  }
  fk_analytic(x, n, an);
  for (int i = 0; i < n; i++) {
    cx[i].real = crealf(an[i]);
    cx[i].imag = cimagf(an[i]);
  }
  watterson_process(&w, cx, n);
  for (int i = 0; i < n; i++) y[i] = cx[i].real;
  watterson_dispose(&w);
  return 0;
}

static int run_fadecheck(void) {
  fk_rng r;
  static short k[FK_KNOCK_N];
  static float x[40000], y[40000];
  int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, 0x5A, 1234, -1, k);
  double ps = fk_norm(k, n, HEADROOM_PEAK);
  printf("# fade path checks\n");
  /* 1: against chanutil_run on ccir-poor, the same seed and order */
  {
    static int16_t pb[FK_KNOCK_N];
    for (int i = 0; i < n; i++) {
      pb[i] = k[i];
      x[i] = k[i];
    }
    chanutil_t *c = chanutil_open(chanutil_preset_from_name("ccir-poor"), -200.0f, 4321u);
    float m;
    chanutil_run(c, pb, n, &m);
    chanutil_close(c);
    fk_fade("ccir-poor", 4321u, 1, x, n, y);
    double d = 0, e = 0;
    for (int i = 200; i < n - 200; i++) {
      d += (y[i] - pb[i]) * (y[i] - pb[i]);
      e += (double)pb[i] * pb[i];
    }
    printf("#  this bench's path against utils/chanutil.c (ccir-poor, seed 4321, chanutil's order): difference %.1f dB under the signal\n",
           10 * log10(d / e + 1e-30));
  }
  /* 2: mean power gain and the fade's distribution, per channel */
  static const char *ch[4] = {"flat1.0", "flat0.1", "ccir-poor", "ccir-good"};
  for (int c = 0; c < 4; c++) {
    double g = 0, below = 0;
    int N = 2000;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, 7005, (uint64_t)c, (uint64_t)t);
      for (int i = 0; i < n; i++) x[i] = k[i];
      fk_fade(ch[c], (unsigned)(fk_next(&r) >> 33), 0, x, n, y);
      double p = 0;
      for (int i = 0; i < n; i++) p += (double)y[i] * y[i];
      p /= n;
      g += p / ps;
      if (p / ps < 0.1) below++;
    }
    printf("#  %-10s mean power gain over %d knocks %+.2f dB; knocks more than 10 dB under the mean: %.1f%% (one Rayleigh path: 9.5%%)\n",
           ch[c], N, 10 * log10(g / N), 100.0 * below / N);
    fflush(stdout);
  }
  return 0;
}

typedef struct {
  long true_start;
  const fk_cand *cand;
  int want, locked;
  int right[FK_MAXRULES], wrong[FK_MAXRULES];
} fd_ctx;

static int fd_frame(void *vc, fk_rx *R, int frame) {
  fd_ctx *c = vc;
  if (frame != 1) return 0;
  fk_stat st[2];
  fk_metrics(&R->cur, &g_M);
  fk_eval(&g_M, c->cand, 512, st);
  for (int i = 0; i < g_nrules; i++)
    if (fk_accept(&g_rules[i], st)) {
      if (st[g_rules[i].kind].best == c->want)
        c->right[i] = 1;
      else
        c->wrong[i] = 1;
    }
  /* a fade moves the estimate by up to the delay spread: a wider window */
  if (!R->cur.via_post && labs(R->cur.est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL + 24) {
    c->locked = 1;
    return 1;
  }
  return 0;
}

/* Trains of three knocks, 2.0 s from start to start, one fade process
 * running through the train. */
static int run_fade(uint64_t seed, const char *chan, int N, const char *snrs_s) {
  fk_rx R;
  fk_rng r;
  static short k[FK_KNOCK_N], buf[16000];
  static float x[40000], y[40000];
  static fk_cand cand[512];
  double snrs[12];
  int ns = parse_list(snrs_s, snrs, 12);
  if (fk_rx_open(&R)) return 1;
  printf("# fading: %s, seed %llu, %d trains a cell; a train = 3 knocks (same contents), 2.0 s start to start\n", chan,
         (unsigned long long)seed, N);
  printf("# mean SNR = unfaded knock mean power over noise in 3 kHz; the model's mean power gain is 0 dB (fadecheck)\n");
  printf("# per rule: knock = right decodes of the 3N knocks; t1/t2/t3 = trains with a right decode among the first 1/2/3 knocks\n");
  printf("# rules:");
  for (int i = 0; i < g_nrules; i++) printf(" [%d] %s", i, g_rules[i].name);
  printf("\n# snr   locks/3N  |");
  for (int i = 0; i < g_nrules; i++) printf(" r%d: knock  t1    t2    t3   wrong |", i);
  printf(" faded/unfaded power dB\n");
  for (int si = 0; si < ns; si++) {
    long lock = 0, kn[FK_MAXRULES] = {0}, t1[FK_MAXRULES] = {0}, t2[FK_MAXRULES] = {0}, t3[FK_MAXRULES] = {0},
         wr[FK_MAXRULES] = {0};
    double gsum = 0;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, seed, 888000 + (uint64_t)lrint((snrs[si] + 100) * 10), (uint64_t)t);
      int payload = fk_int(&r, 256), hash = 1 + fk_int(&r, 32767), cq = fk_int(&r, 2);
      payload = fk_far(&r, FK_TYPE_KNOCK, payload, cq ? 0 : hash, -1);
      int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payload, cq ? 0 : hash, -1, k);
      double ps = fk_norm(k, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snrs[si]);
      fk_knock_cands(hash, cand);
      int lead0 = 400 + fk_int(&r, 880), tn = lead0 + 2 * 16000 + n + 400;
      memset(x, 0, sizeof(float) * (size_t)tn);
      for (int j = 0; j < 3; j++)
        for (int i = 0; i < n; i++) x[lead0 + j * 16000 + i] = k[i];
      if (fk_fade(chan, (unsigned)(fk_next(&r) >> 33), 0, x, tn, y)) {
        fprintf(stderr, "unknown channel %s\n", chan);
        return 1;
      }
      double pf = 0;
      for (int j = 0; j < 3; j++)
        for (int i = 0; i < n; i++) pf += (double)y[lead0 + j * 16000 + i] * y[lead0 + j * 16000 + i];
      gsum += pf / (3.0 * n) / ps;
      int got[FK_MAXRULES] = {0};
      for (int j = 0; j < 3; j++) {
        /* the receiver hears the window around knock j, noise everywhere */
        int ks = lead0 + j * 16000, lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
        for (int i = 0; i < total; i++) {
          int src = ks - lead + i;
          double v = (src >= 0 && src < tn) ? y[src] : 0.0;
          buf[i] = clamp16(v + sigma * fk_gauss(&r), NULL);
        }
        fd_ctx c;
        memset(&c, 0, sizeof c);
        c.true_start = lead;
        c.cand = cand;
        c.want = cq * 256 + payload;
        fk_rx_reset(&R);
        fk_feed(&R, buf, total, fd_frame, NULL, &c);
        lock += c.locked;
        for (int i = 0; i < g_nrules; i++) {
          kn[i] += c.right[i];
          wr[i] += c.wrong[i];
          if (c.right[i]) got[i] = 1;
          if (j == 0) t1[i] += got[i];
          if (j == 1) t2[i] += got[i];
          if (j == 2) t3[i] += got[i];
        }
      }
    }
    printf("%+5.1f  %5ld/%-5d |", snrs[si], lock, 3 * N);
    for (int i = 0; i < g_nrules; i++) printf("    %5ld %5ld %5ld %5ld %5ld |", kn[i], t1[i], t2[i], t3[i], wr[i]);
    printf("  %+.2f\n", 10 * log10(gsum / N));
    fflush(stdout);
  }
  return 0;
}

/* --------------------------------------- E: what an unmodified receiver does */

/* The unique word of a knock: bit errors, of the 22 unique-word bits that
 * fall in the knock's two frames, against the receiver's word (the other 10
 * are in a third frame that is not sent). */
static int fk_uw_dist22(struct OFDM *o, int a, int b) {
  uint8_t bits[72];
  int d = 0;
  fk_cw_bits(a, bits);
  fk_cw_bits(b, bits + 24);
  for (int i = 0; i < o->nuwbits; i++)
    if (o->uw_ind[i] < 48) d += bits[o->uw_ind[i]] != o->tx_uw[i];
  return d;
}

/* E1, E2: a knock into a receiver nobody resets: its state against time,
 * how often the unique word passes, how long it reports sync. */
static int run_legacy1(uint64_t seed, int N, double snr) {
  fk_rx R;
  fk_rng r;
  static short k[FK_KNOCK_N], buf[60000];
  if (fk_rx_open(&R)) return 1;
  enum { NB = 80, BIN = 440 }; /* 55 ms bins from 0.44 s before the knock's end */
  static long in_trial[NB], in_sync[NB], seen[NB];
  int bstate[NB];
  long locked = 0, uw = 0, dsum_no = 0, n_no = 0, dsum_uw = 0, n_uw = 0, dmax_no = 0, dmax_uw = 0, d22hist[23] = {0},
       uw_by_d[23] = {0}, lock_by_d[23] = {0};
  int nuw22 = 0;
  for (int i = 0; i < R.o->nuwbits; i++) nuw22 += R.o->uw_ind[i] < 48;
  for (int t = 0; t < N; t++) {
    fk_seed(&r, seed, 999000 + (uint64_t)lrint((snr + 100) * 10), (uint64_t)t);
    int payload = fk_int(&r, 256), hash = fk_int(&r, 2) ? 0 : 1 + fk_int(&r, 32767);
    payload = fk_far(&r, FK_TYPE_KNOCK, payload, hash, -1);
    uint16_t a, b;
    fk_words(FK_TYPE_KNOCK, payload, hash, -1, &a, &b);
    int d22 = fk_uw_dist22(R.o, a, b);
    d22hist[d22]++;
    int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payload, hash, -1, k);
    double ps = fk_norm(k, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
    int lead = 2640 + fk_int(&r, 880), total = lead + n + 34000;
    for (int i = 0; i < total; i++) buf[i] = clamp16(((i >= lead && i < lead + n) ? k[i - lead] : 0.0) + sigma * fk_gauss(&r), NULL);
    fk_rx_reset(&R);
    long p = 0, end = lead + n, t_lock = -1, t_back = -1;
    int onk = 0, passed = 0, nbd = 0;
    for (;;) {
      int nin = freedv_nin(R.f);
      if (p + nin > total) break;
      /* the receiver stays in its present state until the audio up to
       * p + nin is in: the bins centred before that take it */
      while (nbd < NB && end + (nbd - 8) * BIN + BIN / 2 < p + nin) bstate[nbd++] = (int)R.o->sync_state;
      int ev = fk_step(&R, buf + p, nin, NULL);
      p += nin;
      if (ev == FK_EV_LOCK && !onk && !R.cur.via_post && labs(R.cur.est_start - (lead + FK_RXDELAY)) <= FK_TOL) {
        onk = 1;
        t_lock = p;
      }
      if (onk && R.o->sync_state == synced) passed = 1;
      if (onk && t_back < 0 && R.o->sync_state == search && p > t_lock) t_back = p;
      if (onk && t_back >= 0 && p > end + 4400) break;
      if (!onk && p > end + 8800) break;
    }
    /* the trial ended with the receiver searching and nothing more to come */
    while (nbd < NB) bstate[nbd++] = (int)search;
    for (int bi = 0; bi < NB; bi++) {
      seen[bi]++;
      in_trial[bi] += bstate[bi] == (int)trial;
      in_sync[bi] += bstate[bi] == (int)synced;
    }
    if (onk) {
      locked++;
      lock_by_d[d22]++;
      long d = (t_back >= 0 ? t_back : total) - end;
      if (passed) {
        uw++;
        uw_by_d[d22]++;
        dsum_uw += d;
        n_uw++;
        if (d > dmax_uw) dmax_uw = d;
      } else {
        dsum_no += d;
        n_no++;
        if (d > dmax_no) dmax_no = d;
      }
    }
  }
  char s1[64], s2[64];
  printf("# unmodified receiver, a knock in noise at %+.1f dB, seed %llu, %d knocks (random payload, half CQ, random hash)\n", snr,
         (unsigned long long)seed, N);
  printf("# went to trial on the knock: %s;  unique word passed (trial -> synced) among those: %s\n", pct(locked, N, s1, sizeof s1),
         pct(uw, locked, s2, sizeof s2));
  printf("# sync reported until, after the knock's last sample: no pass: mean %.0f ms, max %.0f ms (%ld);  pass: mean %.0f ms, max %.0f ms (%ld)\n",
         n_no ? dsum_no / (double)n_no / 8.0 : 0, dmax_no / 8.0, n_no, n_uw ? dsum_uw / (double)n_uw / 8.0 : 0, dmax_uw / 8.0, n_uw);
  printf("# %d of the 32 unique-word bits fall in the knock's two frames.  Errors there (d), knocks, and how many passed:\n#  d:", nuw22);
  for (int d = 0; d <= 22; d++)
    if (d22hist[d]) printf(" %d:%ld/%ld/%ld", d, d22hist[d], lock_by_d[d], uw_by_d[d]);
  printf("   (d:knocks/locked/passed)\n");
  printf("# state against time (55 ms bins; t = bin start after the knock's last sample, ms; share of trials in trial / synced)\n");
  for (int bi = 0; bi < NB; bi++)
    if (seen[bi] && (in_trial[bi] || in_sync[bi] || bi < 14))
      printf("  %+6.0f  trial %5.1f%%  synced %5.1f%%\n", (bi - 8) * BIN / 8.0, 100.0 * in_trial[bi] / seen[bi], 100.0 * in_sync[bi] / seen[bi]);
  fflush(stdout);
  return 0;
}

/* E3: a real DATAC16 frame whose preamble starts d seconds after a knock's
 * end, against the same frame and noise with no knock (paired). */
static int run_legacy3(uint64_t seed, int N, double snr, const char *delays_s) {
  fk_rx R;
  fk_rng r;
  static short k[FK_KNOCK_N], b[40000], buf[2][80000];
  unsigned char payload[64];
  double delays[8];
  int nd = parse_list(delays_s, delays, 8);
  if (fk_rx_open(&R)) return 1;
  int nbytes = freedv_get_bits_per_modem_frame(g_txd) / 8;
  printf("# unmodified receiver: a real DATAC16 frame after a knock, both at one peak, noise set from the frame: %+.1f dB, seed %llu, %d a point\n",
         snr, (unsigned long long)seed, N);
  printf("# paired: the same frame and noise without the knock.  acq = synced from a trial begun after the frame's start\n");
  printf("# delay_s  no knock: acq  delivered | after a knock: acq  delivered | lost to the knock  gained  knock's UW passed\n");
  for (int di = 0; di < nd; di++) {
    long acq[2] = {0}, del[2] = {0}, lost = 0, gained = 0, uwp = 0;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, seed, 111000 + (uint64_t)lrint((snr + 100) * 10) * 100 + (uint64_t)di, (uint64_t)t);
      int payloadk = fk_int(&r, 256), hash = fk_int(&r, 2) ? 0 : 1 + fk_int(&r, 32767);
      payloadk = fk_far(&r, FK_TYPE_KNOCK, payloadk, hash, -1);
      int n = fk_knock_tx(g_txk, FK_TYPE_KNOCK, payloadk, hash, -1, k);
      fk_norm(k, n, HEADROOM_PEAK);
      int nb = fk_datac16_burst(g_txd, &r, b, payload);
      double ps = fk_norm(b, nb, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
      int lead = 2640 + fk_int(&r, 880), gap = (int)lrint(delays[di] * FS), bstart = lead + n + gap, total = bstart + nb + 8000;
      for (int i = 0; i < total; i++) {
        double nz = sigma * fk_gauss(&r), sb = (i >= bstart && i < bstart + nb) ? b[i - bstart] : 0.0;
        buf[0][i] = clamp16(sb + nz, NULL);
        buf[1][i] = clamp16(sb + nz + ((i >= lead && i < lead + n) ? k[i - lead] : 0.0), NULL);
      }
      int got[2] = {0};
      for (int v = 0; v < 2; v++) {
        fk_rx_reset(&R);
        long p = 0, t_trial = -1;
        int a = 0, kuw = 0;
        for (;;) {
          int nin = freedv_nin(R.f);
          if (p + nin > total) break;
          int ev = fk_step(&R, buf[v] + p, nin, NULL);
          p += nin;
          if (ev == FK_EV_LOCK) t_trial = R.cur.via_post ? bstart + 1 : R.cur.est_start;
          if (R.o->sync_state == synced) {
            if (t_trial >= bstart - 200)
              a = 1;
            else
              kuw = 1;
          }
          if (R.nbytes > 0 && !(freedv_get_rx_status(R.f) & FREEDV_RX_BIT_ERRORS) && !memcmp(R.out, payload, (size_t)nbytes))
            got[v] = 1;
        }
        acq[v] += a;
        del[v] += got[v];
        if (v == 1) uwp += kuw;
      }
      lost += got[0] && !got[1];
      gained += !got[0] && got[1];
    }
    printf("  %4.2f     %4ld/%d  %4ld/%d      |  %4ld/%d  %4ld/%d           |  %4ld   %4ld   %4ld\n", delays[di], acq[0], N, del[0], N, acq[1],
           N, del[1], N, lost, gained, uwp);
    fflush(stdout);
  }
  return 0;
}

/* ----------------------------------- G: the 3-frame reply, decoded blind */

typedef struct {
  long true_start;
  int caller, locked, right, wrong;
  uint32_t pay;
} b3_ctx;

static int b3_frame(void *vc, fk_rx *R, int frame) {
  b3_ctx *c = vc;
  if (frame != 2) return 0;
  uint16_t w[3];
  uint32_t p;
  for (int f = 0; f < 3; f++) w[f] = (uint16_t)fk_blind_block(&R->cur, f);
  if (fk_reply3_check(w, c->caller, &p)) {
    if (p == c->pay)
      c->right = 1;
    else
      c->wrong = 1;
  }
  if (!R->cur.via_post && labs(R->cur.est_start - (c->true_start + FK_RXDELAY)) <= FK_TOL) {
    c->locked = 1;
    return 1;
  }
  return 0;
}

static int run_blind(uint64_t seed, int N, double lo, double hi, double step) {
  fk_rx R;
  fk_rng r;
  static short k[FK_REPLY3_N], buf[16000];
  if (fk_rx_open(&R)) return 1;
  printf("# 3-frame reply to a CQ knock (0.462 s), decoded blind: each Golay block by soft decision over its 4096 words, then the\n");
  printf("# 16-bit check with the caller's ID.  seed %llu, %d a point.  The receiver's unique-word test coincides with frame 3.\n",
         (unsigned long long)seed, N);
  printf("# snr3k  lock                             right                            wrong accepted\n");
  for (double snr = lo; snr <= hi + 1e-6; snr += step) {
    long lock = 0, right = 0, wrong = 0;
    for (int t = 0; t < N; t++) {
      fk_seed(&r, seed, 222000 + (uint64_t)lrint((snr + 100) * 10), (uint64_t)t);
      uint32_t pay = (uint32_t)fk_int(&r, 1 << 20);
      int caller = fk_int(&r, 128);
      uint16_t w[3];
      uint8_t bits[72];
      fk_reply3_words(pay, caller, w);
      for (int f = 0; f < 3; f++) fk_cw_bits(w[f], bits + 24 * f);
      int n = fk_tx(g_txk, bits, 3, k);
      double ps = fk_norm(k, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
      int lead = 1760 + fk_int(&r, 880), total = lead + n + 2640;
      for (int i = 0; i < total; i++) buf[i] = clamp16(((i >= lead && i < lead + n) ? k[i - lead] : 0.0) + sigma * fk_gauss(&r), NULL);
      b3_ctx c = {.true_start = lead, .caller = caller, .pay = pay};
      fk_rx_reset(&R);
      fk_feed(&R, buf, total, b3_frame, NULL, &c);
      /* a lock that did not reach frame 3 still counts as a lock */
      lock += c.locked;
      right += c.right;
      wrong += c.wrong;
    }
    char s1[64], s2[64];
    printf("%6.1f  %s  %s  %ld\n", snr, pct(lock, N, s1, sizeof s1), pct(right, N, s2, sizeof s2), wrong);
    fflush(stdout);
  }
  return 0;
}

/* One trial, call by call: what the receiver's state machine does with a
 * knock or with a real DATAC16 burst. */
static int run_trace(uint64_t seed, double snr, int what, int lead_fixed) {
  fk_rx R;
  fk_rng r;
  static short b[40000], buf[80000];
  unsigned char payload[64];
  static const char *sn[3] = {"search", "trial", "synced"};
  if (fk_rx_open(&R)) return 1;
  fk_seed(&r, seed, 5150, (uint64_t)what);
  int n = what ? fk_datac16_burst(g_txd, &r, b, payload) : fk_knock_tx(g_txk, FK_TYPE_KNOCK, fk_int(&r, 256), 1 + fk_int(&r, 32767), -1, b);
  double ps = fk_norm(b, n, HEADROOM_PEAK), sigma = fk_sigma(ps, snr);
  int lead = lead_fixed >= 0 ? lead_fixed : 1760 + fk_int(&r, 880), total = lead + n + (what ? n : 8800);
  for (int i = 0; i < total; i++) buf[i] = clamp16(((i >= lead && i < lead + n) ? b[i - lead] : 0.0) + sigma * fk_gauss(&r), NULL);
  printf("# trace: %s at %+.1f dB, starts at sample %d, ends at %d (the receiver sees it %d samples later)\n",
         what ? "DATAC16 burst" : "knock", snr, lead, lead + n, FK_RXDELAY);
  printf("# pos_after  nin  state_before -> after  sync_counter  timing_mx  ct_est  foff   pre post uw_errors  est_start  bytes\n");
  fk_rx_reset(&R);
  long p = 0;
  for (;;) {
    int nin = freedv_nin(R.f);
    if (p + nin > total) break;
    int st0 = (int)R.o->sync_state;
    int ev = fk_step(&R, buf + p, nin, NULL);
    p += nin;
    printf("%8ld %5d  %-6s -> %-6s  %2d   %.3f  %5d  %+6.1f  %3d %3d  %2d  %8ld  %d\n", p, nin, sn[st0], sn[(int)R.o->sync_state],
           R.o->sync_counter, (double)R.o->timing_mx, R.o->ct_est, (double)R.o->foff_est_hz, R.o->pre, R.o->post, R.o->uw_errors,
           ev == FK_EV_LOCK ? R.cur.est_start : -1L, R.nbytes);
  }
  return 0;
}

/* -------------------------------------------------------------------- main */

static void usage(void) {
  fprintf(stderr,
          "usage: fknock_bench MODE ...\n"
          "  sc1 [N]                          self-check 1: loopback, 3 offsets, random start\n"
          "  sc2                              self-check 2: levels, crest factors, spectrum\n"
          "  sc3 [N] [lead_max]               self-check 3: DATAC16 acquisition table\n"
          "  fadecheck                        the fading path against chanutil, mean gains\n"
          "  awgn SEED N lo hi step OFFS KIND RULES [dump.csv]   KIND: dir | cq | ack\n"
          "  noise SEED HOURS THRESH NRX RULES [dump.csv]        THRESH < 0: stock\n"
          "  foreign SEED N SNR NRX RULES [dump.csv]             cut DATAC16 frames\n"
          "  other SEED N SNR rand|bit NRX RULES [dump.csv]      knocks for other gateways\n"
          "  signals SEED N SNR NRX RULES                        PSKC, MFSK patterns and frames\n"
          "  fade SEED CHAN N SNRS RULES      CHAN: flat1.0 flat0.1 ccir-poor ccir-good ...\n"
          "  legacy1 SEED N SNR               an unmodified receiver and a knock\n"
          "  legacy3 SEED N SNR DELAYS        a DATAC16 frame after a knock, paired\n"
          "  blind SEED N lo hi step          the 3-frame reply decoded blind\n"
          "  trace SEED SNR knock|datac16 [lead]   one trial, call by call\n"
          "  RULES: \"c:rho:hmin:mar[:uw];n:...\" (c coherent, n noncoherent; uw: refuse a lock whose\n"
          "         hard decisions are within uw errors of DATAC16's unique word)\n");
}

int main(int argc, char **argv) {
  if (argc < 2) {
    usage();
    return 1;
  }
  const char *m = argv[1];
  if (getenv("FKNOCK_DMIN")) g_dmin = atoi(getenv("FKNOCK_DMIN"));
  fk_tables();
  fk_open_tx();
  if (g_dmin > 0) printf("# FKNOCK_DMIN=%d: only knock words at least that far from the unique word's 22 bits\n", g_dmin);
  fk_parse_rules("c:0:-1:-1");
  if (!strcmp(m, "sc1")) return selfcheck1(argc > 2 ? atoi(argv[2]) : 1000, 30.0);
  if (!strcmp(m, "sc2")) return selfcheck2();
  if (!strcmp(m, "sc3")) return selfcheck3(argc > 2 ? atoi(argv[2]) : 100, argc > 3 ? atoi(argv[3]) : 0);
  if (!strcmp(m, "fadecheck")) return run_fadecheck();
  if (!strcmp(m, "awgn") && argc >= 10) {
    fk_parse_rules(argv[9]);
    int kind = !strcmp(argv[8], "cq") ? 1 : !strcmp(argv[8], "ack") ? 2 : 0;
    return run_awgn(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), atof(argv[5]), atof(argv[6]), argv[7], kind,
                    argc > 10 ? argv[10] : NULL);
  }
  if (!strcmp(m, "noise") && argc >= 7) {
    fk_parse_rules(argv[6]);
    return run_noise(strtoull(argv[2], NULL, 0), atof(argv[3]), atof(argv[4]), atoi(argv[5]), argc > 7 ? argv[7] : NULL);
  }
  if (!strcmp(m, "foreign") && argc >= 7) {
    fk_parse_rules(argv[6]);
    return run_foreign(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), atoi(argv[5]), argc > 7 ? argv[7] : NULL);
  }
  if (!strcmp(m, "other") && argc >= 8) {
    fk_parse_rules(argv[7]);
    return run_other(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), !strcmp(argv[5], "bit"), atoi(argv[6]),
                     argc > 8 ? argv[8] : NULL);
  }
  if (!strcmp(m, "signals") && argc >= 7) {
    fk_parse_rules(argv[6]);
    return run_signals(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), atoi(argv[5]));
  }
  if (!strcmp(m, "fade") && argc >= 7) {
    fk_parse_rules(argv[6]);
    return run_fade(strtoull(argv[2], NULL, 0), argv[3], atoi(argv[4]), argv[5]);
  }
  if (!strcmp(m, "legacy1") && argc >= 5) return run_legacy1(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]));
  if (!strcmp(m, "legacy3") && argc >= 6) return run_legacy3(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), argv[5]);
  if (!strcmp(m, "blind") && argc >= 7)
    return run_blind(strtoull(argv[2], NULL, 0), atoi(argv[3]), atof(argv[4]), atof(argv[5]), atof(argv[6]));
  if (!strcmp(m, "trace") && argc >= 5)
    return run_trace(strtoull(argv[2], NULL, 0), atof(argv[3]), !strcmp(argv[4], "datac16"), argc > 5 ? atoi(argv[5]) : -1);
  usage();
  return 1;
}
