/* knock_bench: the bench behind proposal 36, phase 1 (the knock and its reply).
 *
 * A knock is 20 MFSK symbols of 40 ms (32 tones): the 16-symbol HAIL pattern,
 * the gateway's 15-bit hash as three tones, the caller's ID as one tone.  The
 * gateway decides in two stages (hold on the pattern, then "is it for me" on
 * the hash and the ID).  The reply is a 16-symbol pattern on its OWN tone list
 * followed by the hash and the ID again.  This file measures all of it on the
 * project's own MFSK front end (carrier phasor, 63-tap low-pass, guard
 * removal, FFT, half-bin shifts: modem/modem_mfsk.c and modem/mfsk/mfsk_sync.c).
 * It replaces a scratch bench that was lost; docs/connection-audit-results/
 * knock/mfsk/ holds the raw outputs, the analysis (utils/knock_report.py) and
 * REPRODUCE.sh.
 *
 * The front end is the project's, re-implemented for speed (a real FFT plan,
 * the energies of the 55 bins that matter stored per position) and checked
 * against the project's detector in `check1` (mfsk_stream_det, best scores
 * equal on the same baseband) and `check2` (the stored 0.64 s curve).
 * modem_mfsk.c is #included, not linked, so that the carrier table, the low-
 * pass design and the synthesiser are the ones the modem runs.
 *
 * Commands (see main): check1, check2, replylist, crest, trap, stream, trains.
 * Output is text or, for `trains`, binary records that utils/knock_report.py
 * reads.
 *
 * Method rules (each cost the first bench a discarded run):
 *  - noise seeds are hashed (kb_hash), never linear: linear seeds gave
 *    shifted copies of the same noise;
 *  - thresholds are chosen on calibration noise/trains (role 1), figures are
 *    taken on others (role 2);
 *  - false holds count the up-crossings of a threshold by the score of the
 *    consecutive start positions: no hold-off after a detection, so nothing
 *    can swallow a true detection of a periodic knock;
 *  - the knock starts at a random sample; the front end's half-bin shifts
 *    cover +-2.5 bins;
 *  - ties on the best alignment (a saturated count) break on the energy of the
 *    expected tones (the project's own metric: sum of E_expected/E_total);
 *  - SNR is mean signal power over noise in 3 kHz (as pattern_probe and
 *    bench_common): sigma = sqrt(Ps / 10^(snr/10) * 4000/3000).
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
#include <time.h>

#include "../modem/modem_mfsk.c"
#include "watterson.h"
#include "freedv_api.h"

/* ====================================================================== */
/* random numbers: hashed seeds, splitmix64 stream                          */
/* ====================================================================== */
static inline uint64_t kb_mix(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
/* a seed from five integers: every one avalanches */
static uint64_t kb_hash(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e)
{
    uint64_t v[5] = { a, b, c, d, e }, x = 0x6B6E6F636B62656EULL;
    for (int i = 0; i < 5; i++) x = kb_mix(x + v[i] * 0xD1B54A32D192ED03ULL + 0x9E3779B97F4A7C15ULL);
    return x;
}
typedef struct { uint64_t s; double sp; int has; } kb_rng;
static void kb_seed(kb_rng *r, uint64_t seed) { r->s = seed; r->has = 0; r->sp = 0; }
static inline uint64_t kb_next(kb_rng *r)
{
    uint64_t z = (r->s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}
static inline double kb_u(kb_rng *r) { return ((kb_next(r) >> 11) + 0.5) * (1.0 / 9007199254740992.0); }
static inline double kb_g(kb_rng *r)
{
    if (r->has) { r->has = 0; return r->sp; }
    double u1 = kb_u(r), u2 = kb_u(r), m = sqrt(-2.0 * log(u1)), a = 2.0 * M_PI * u2;
    r->sp = m * sin(a); r->has = 1;
    return m * cos(a);
}
static inline int kb_int(kb_rng *r, int n) { return (int)(kb_next(r) % (uint64_t)n); }

/* ====================================================================== */
/* FFT                                                                      */
/* ====================================================================== */
typedef struct { int n; double complex *tw; int *brv; } kb_plan;
static kb_plan kb_plans[4];
static const kb_plan *kb_plan_get(int n)
{
    for (int i = 0; i < 4; i++) if (kb_plans[i].n == n) return &kb_plans[i];
    for (int i = 0; i < 4; i++) if (!kb_plans[i].n) {
        kb_plan *p = &kb_plans[i];
        p->n = n; p->tw = malloc((size_t)n / 2 * sizeof *p->tw); p->brv = malloc((size_t)n * sizeof(int));
        for (int k = 0; k < n / 2; k++) p->tw[k] = cexp(-2.0 * I * M_PI * k / n);
        int lg = 0; while ((1 << lg) < n) lg++;
        for (int j = 0; j < n; j++) { int r = 0; for (int b = 0; b < lg; b++) if (j & (1 << b)) r |= 1 << (lg - 1 - b); p->brv[j] = r; }
        return p;
    }
    fprintf(stderr, "too many fft sizes\n"); exit(2);
}
/* forward e^{-j}; inv: conjugate twiddles; neither normalises */
static void kb_fft(const kb_plan *p, double complex *x, int inv)
{
    int n = p->n;
    for (int j = 0; j < n; j++) { int r = p->brv[j]; if (r > j) { double complex t = x[j]; x[j] = x[r]; x[r] = t; } }
    for (int len = 2; len <= n; len <<= 1) {
        int half = len / 2, step = n / len;
        for (int i = 0; i < n; i += len)
            for (int j = 0; j < half; j++) {
                double complex w = p->tw[j * step];
                if (inv) w = conj(w);
                double complex u = x[i + j], v = x[i + j + half] * w;
                x[i + j] = u + v; x[i + j + half] = u - v;
            }
    }
}

/* ====================================================================== */
/* geometry: the project's, read from modem_mfsk.c                          */
/* ====================================================================== */
#define KB_NFFT  256
#define KB_NOFDM 320
#define KB_GI    64
#define KB_STEP  40
#define KB_SPS   8          /* steps per symbol */
#define KB_NSH   11         /* half-bin shifts -5..+5 (+-2.5 bins) */
#define KB_NSYM  20         /* knock length */
#define KB_PAT   16         /* pattern symbols */

static const pat_geom_t *KG;
static int KB_ODD[KB_NSH], KB_OFF[KB_NSH];
static double complex KB_ROT[KB_NOFDM];
static double complex KB_T[32][KB_NFFT];     /* IFFT of one tone, as mfsk_synth makes it */
static double KB_RISE[MFSK_XFADE];
static int KB_HAILX[KB_PAT], KB_ACKX[KB_PAT], KB_BRKX[KB_PAT], KB_REPLYX[KB_PAT];

/* The reply's tone list: found by `replylist` (8 base tones, expanded with the
 * same hop, 13, as every other pattern; the search and its worst cross-match
 * are in docs/connection-audit-results/knock/mfsk/replylist.txt). */
static const int KB_REPLY_LIST[8] = { 27, 17, 30, 11, 5, 24, 31, 4 };

static void kb_init(void)
{
    KG = pat_geom();
    if (KG->nofdm != KB_NOFDM || KG->m.M != 32 || KG->m.Nc != 50 || KG->o.Nfft != KB_NFFT || KG->o.Ngi != KB_GI) {
        fprintf(stderr, "unexpected geometry\n"); exit(2);
    }
    for (int si = 0; si < KB_NSH; si++) {
        int hb = si - 5, odd = hb & 1, s = (hb - odd) / 2;
        KB_ODD[si] = odd; KB_OFF[si] = 16 + s;
    }
    double ph = -M_PI / (double)KB_NFFT;
    double complex w = cos(ph) + I * sin(ph), r = 1.0;
    for (int n = 0; n < KB_NOFDM; n++, r *= w) KB_ROT[n] = r;
    for (int j = 0; j < MFSK_XFADE; j++) KB_RISE[j] = 0.5 * (1.0 - cos(M_PI * (j + 0.5) / MFSK_XFADE));
    double amp = sqrt((double)KG->m.Nc / KG->m.nStreams);
    for (int t = 0; t < 32; t++) {
        double complex bins[MFSK_NCAR] = {0}, pad[KB_NFFT];
        bins[KG->m.stream_offsets[0] + t] = amp;
        ofdm_zero_padder(&KG->o, bins, pad);
        ofdm_ifft(&KG->o, pad, KB_T[t]);
    }
    mfsk_pattern_expand(&KG->m, KG->m.hail_tones, KB_HAILX);
    mfsk_pattern_expand(&KG->m, KG->m.ack_tones, KB_ACKX);
    mfsk_pattern_expand(&KG->m, KG->m.break_tones, KB_BRKX);
    mfsk_pattern_expand(&KG->m, KB_REPLY_LIST, KB_REPLYX);
}

/* ====================================================================== */
/* synthesis: the modem's own (mfsk_synth), with a carrier offset option    */
/* ====================================================================== */
typedef struct { long n; double complex tail[MFSK_XFADE]; int have; } kb_syn;
static int kb_synth(kb_syn *st, const int *tones, int ns, double df, int last, double *out)
{
    int w = 0;
    for (int s = 0; s < ns; s++) {
        double complex cp[KB_NOFDM];
        const double complex *t = KB_T[tones[s]];
        for (int j = 0; j < KB_GI; j++) cp[j] = t[j + KB_NFFT - KB_GI];
        for (int j = 0; j < KB_NFFT; j++) cp[KB_GI + j] = t[j];
        for (int j = 0; j < MFSK_XFADE; j++) cp[j] = cp[j] * KB_RISE[j] + (st->have ? st->tail[j] : 0);
        int lastsym = last && s == ns - 1;
        if (lastsym) for (int j = 0; j < MFSK_XFADE; j++) cp[KB_NOFDM - MFSK_XFADE + j] *= KB_RISE[MFSK_XFADE - 1 - j];
        for (int j = 0; j < MFSK_XFADE; j++) st->tail[j] = t[j] * KB_RISE[MFSK_XFADE - 1 - j];
        st->have = !lastsym;
        for (int n = 0; n < KB_NOFDM; n++) {
            double complex p = df == 0.0 ? fc_phasor_g(0, st->n) : cexp(I * 2.0 * M_PI * (MFSK_FC + df) * (double)st->n / MFSK_FS);
            st->n++;
            out[w++] = MFSK_TXAMP * (creal(cp[n]) * creal(p) + cimag(cp[n]) * cimag(p));
        }
    }
    return w;
}
static int kb_tx_burst(const int *tones, int ns, double df, double *out)
{
    kb_syn st = { 0 };
    return kb_synth(&st, tones, ns, df, 1, out);
}
/* the 20 tones of a knock or reply: 16 pattern symbols (list expanded with
 * its hop), the hash as three actual tones (no hop), the ID as one */
static void kb_tones(const int *patx, const int *hash, int id, int *tones)
{
    for (int p = 0; p < KB_PAT; p++) tones[p] = patx[p];
    for (int p = 0; p < 3; p++) tones[KB_PAT + p] = hash[p];
    tones[KB_PAT + 3] = id;
}
static double kb_power(const double *x, int n) { double s = 0; for (int i = 0; i < n; i++) s += x[i] * x[i]; return s / n; }
static double kb_crest_db(const double *x, int n)
{
    double pk = 0; for (int i = 0; i < n; i++) if (fabs(x[i]) > pk) pk = fabs(x[i]);
    return 20.0 * log10(pk / sqrt(kb_power(x, n)));
}
/* noise sigma (per sample, 4 kHz wide) for a mean signal power and an SNR in 3 kHz */
static double kb_sigma(double ps, double snr3k) { return sqrt(ps / pow(10.0, snr3k / 10.0) * 4000.0 / 3000.0); }

/* ====================================================================== */
/* the front end                                                            */
/* ====================================================================== */
typedef struct {
    double En[2][64];                       /* |FFT|^2 of bins -32..31, plain and half-bin rotated */
    double iemax[KB_NSH], ietot[KB_NSH];    /* 1 / loudest tone, 1 / total of the 50 bins, per shift */
    signed char pk[KB_NSH];                 /* loudest tone, -1 if the block is silent */
} kb_pos;

typedef struct {
    double lpfr[MFSK_LPF_TAPS];
    double hre[128], him[128]; int hp;
    long n;
    double complex y[512]; long ny;
    long npos;
    kb_pos *ring; int rmask;
    mfsk_stream_det_t *tap;                 /* optional: the project's detector, fed the same baseband */
} kb_fe;

static void kb_fe_init(kb_fe *f, int ringsize)
{
    memset(f, 0, sizeof *f);
    for (int i = 0; i < MFSK_LPF_TAPS; i++) f->lpfr[i] = KG->lpf[MFSK_LPF_TAPS - 1 - i];
    f->ring = calloc((size_t)ringsize, sizeof(kb_pos)); f->rmask = ringsize - 1;
}
static void kb_fe_reset(kb_fe *f)
{
    memset(f->hre, 0, sizeof f->hre); memset(f->him, 0, sizeof f->him);
    f->hp = 0; f->n = 0; f->ny = 0; f->npos = 0;
    if (f->tap) mfsk_stream_det_reset(f->tap);
}
static void kb_fe_pos(kb_fe *f, long j)
{
    const kb_plan *pl = kb_plan_get(KB_NFFT);
    long s0 = j * KB_STEP;
    double complex a[KB_NFFT], b[KB_NFFT];
    for (int i = 0; i < KB_NFFT; i++) {
        double complex v = f->y[(s0 + KB_GI + i) & 511];
        a[i] = v; b[i] = v * KB_ROT[KB_GI + i];
    }
    kb_fft(pl, a, 0); kb_fft(pl, b, 0);
    kb_pos *P = &f->ring[j & f->rmask];
    const double sc = 1.0 / ((double)KB_NFFT * KB_NFFT);
    for (int h = 0; h < 2; h++) {
        const double complex *F = h ? b : a;
        for (int i = 0; i < 64; i++) {
            double complex v = F[(i - 32 + KB_NFFT) & (KB_NFFT - 1)];
            P->En[h][i] = (creal(v) * creal(v) + cimag(v) * cimag(v)) * sc;
        }
    }
    for (int si = 0; si < KB_NSH; si++) {
        const double *E = P->En[KB_ODD[si]];
        int off = KB_OFF[si];                         /* tone t is at index t + off */
        double et = 0.0, pe = -1.0; int pt = -1;
        for (int jj = 0; jj < 50; jj++) et += E[jj + off - 9 + 0];   /* bins j-25+s <-> index j+7+s = j + (off-9) */
        for (int t = 0; t < 32; t++) if (E[t + off] > pe) { pe = E[t + off]; pt = t; }
        P->pk[si] = (signed char)(pe > 0.0 ? pt : -1);
        P->iemax[si] = pe > 0.0 ? 1.0 / pe : 0.0;
        P->ietot[si] = et > 0.0 ? 1.0 / et : 0.0;
    }
}
static inline void kb_fe_push(kb_fe *f, double x)
{
    double complex ph = fc_phasor_g(0, f->n++);
    double re = 2.0 * x * creal(ph), im = 2.0 * x * cimag(ph);
    f->hp = (f->hp + 1) & 63;
    f->hre[f->hp] = f->hre[f->hp + 64] = re;
    f->him[f->hp] = f->him[f->hp + 64] = im;
    const double *hr = f->hre + f->hp + 64 - (MFSK_LPF_TAPS - 1), *hi = f->him + f->hp + 64 - (MFSK_LPF_TAPS - 1);
    double ar = 0.0, ai = 0.0;
    for (int i = 0; i < MFSK_LPF_TAPS; i++) { ar += f->lpfr[i] * hr[i]; ai += f->lpfr[i] * hi[i]; }
    double complex yv = ar + I * ai;
    f->y[f->ny & 511] = yv;
    if (f->tap) { mfsk_stream_event_t ev[4]; mfsk_stream_det_push(f->tap, &yv, 1, ev, 4); }
    f->ny++;
    while (f->npos * KB_STEP + KB_NOFDM <= f->ny) { kb_fe_pos(f, f->npos); f->npos++; }
}

typedef struct {
    int c12[KB_NSH], c16[KB_NSH], cF[KB_NSH];
    double z12[KB_NSH], z16[KB_NSH], zF[KB_NSH], m16[KB_NSH], mF[KB_NSH];
} kb_sc;
/* every shift's scores for the start at position k against expected tones ex[0..nsym) */
static void kb_score(const kb_fe *f, long k, const int *ex, int nsym, int want_m, kb_sc *o)
{
    int c[KB_NSH] = {0}; double z[KB_NSH] = {0}, m[KB_NSH] = {0};
    for (int p = 0; p < nsym; p++) {
        const kb_pos *P = &f->ring[(k + KB_SPS * p) & f->rmask];
        int t = ex[p];
        for (int si = 0; si < KB_NSH; si++) {
            double Et = P->En[KB_ODD[si]][t + KB_OFF[si]];
            c[si] += P->pk[si] == t;
            z[si] += Et * P->iemax[si];
            if (want_m) m[si] += Et * P->ietot[si];
        }
        if (p == 11) for (int si = 0; si < KB_NSH; si++) { o->c12[si] = c[si]; o->z12[si] = z[si]; }
        if (p == 15) for (int si = 0; si < KB_NSH; si++) { o->c16[si] = c[si]; o->z16[si] = z[si]; o->m16[si] = m[si]; }
    }
    for (int si = 0; si < KB_NSH; si++) { o->cF[si] = c[si]; o->zF[si] = z[si]; o->mF[si] = m[si]; }
}
static void kb_best4(const kb_sc *s, double v[4])
{
    int a = 0, b = 0; double c = 0, d = 0;
    for (int si = 0; si < KB_NSH; si++) {
        if (s->c12[si] > a) a = s->c12[si];
        if (s->c16[si] > b) b = s->c16[si];
        if (s->z12[si] > c) c = s->z12[si];
        if (s->z16[si] > d) d = s->z16[si];
    }
    v[0] = a; v[1] = b; v[2] = c; v[3] = d;
}
/* the best (count of the 16 pattern symbols, then metric) alignment and shift in starts [klo, khi] */
static void kb_align(const kb_fe *f, long klo, long khi, const int *ex, int *bk, int *bsi, int *bc)
{
    int best_c = -1; double best_m = -1; *bk = (int)klo; *bsi = 5; *bc = 0;
    if (klo < 0) klo = 0;
    long kmax = f->npos - 1 - (long)KB_SPS * (KB_NSYM - 1);
    if (khi > kmax) khi = kmax;
    for (long k = klo; k <= khi; k++) {
        kb_sc s; kb_score(f, k, ex, KB_PAT, 1, &s);
        for (int si = 0; si < KB_NSH; si++)
            if (s.c16[si] > best_c || (s.c16[si] == best_c && s.m16[si] > best_m)) {
                best_c = s.c16[si]; best_m = s.m16[si]; *bk = (int)k; *bsi = si; *bc = best_c;
            }
    }
}
static void kb_energies(const kb_fe *f, long k, int p, int si, void *dst)
{
    const kb_pos *P = &f->ring[(k + KB_SPS * p) & f->rmask];
    float tmp[32];
    for (int t = 0; t < 32; t++) tmp[t] = (float)P->En[KB_ODD[si]][t + KB_OFF[si]];
    memcpy(dst, tmp, sizeof tmp);
}

/* ====================================================================== */
/* the trial record                                                         */
/* ====================================================================== */
typedef struct __attribute__((packed)) {
    float hash[3][32];          /* energies of the 3 hash symbols at the found alignment and shift */
    float idp[32];              /* the ID symbol, at the shift found on the pattern */
    float ids[32];              /* the ID symbol, at the shift where it is loudest (first of the ties: whole-bin shifts tie exactly) */
    float ids0[32];             /* the same, a tie going to the shift nearest the nominal one */
    float z12, z16;             /* stage-1 maxima (true start +-1 symbol) */
    int8_t c12, c16;
    int8_t al_c16, al_off;      /* pattern count at the found alignment, and its offset from the true start (positions) */
    int8_t si_star, si_self, si_self0;
    int16_t lat[4];             /* first crossing of the thresholds of the job, samples after the true start (-32768: none) */
} kb_krec;
typedef struct __attribute__((packed)) {
    int16_t snr10, foff;
    uint8_t pop, nk, chan, list;
    uint8_t hash[3], idt;
    uint32_t trial, role;
    kb_krec k[3];
} kb_trec;

enum { CH_AWGN, CH_FLAT1, CH_FLAT01, CH_POOR, CH_GOOD };
static const char *kb_chan_names[] = { "awgn", "flat1", "flat0.1", "ccir-poor", "ccir-good" };

typedef struct {
    int list, pop, chan, nk;               /* list 0 knock (HAIL), 1 reply; pop 0 directed, 1 CQ */
    double snr, foff;
    uint32_t role;
    double thr[4];                         /* for lat[]: c12 c16 z12 z16 (<=0: not wanted) */
} kb_job;

typedef struct {
    kb_fe fe;
    double *x, *sig;
    double complex *A;
    int cap;
} kb_work;
#define KB_CAP 65536
static kb_work *kb_work_new(void)
{
    kb_work *w = calloc(1, sizeof *w);
    kb_fe_init(&w->fe, 2048);
    w->cap = KB_CAP;
    w->x = calloc(KB_CAP, sizeof(double)); w->sig = calloc(KB_CAP, sizeof(double));
    w->A = calloc(KB_CAP, sizeof(double complex));
    return w;
}

/* fade the real signal sig[0..n) through the project's Watterson model: analytic signal, fading, real part.
 * The fading is in the signal only; noise is added afterwards at the mean SNR (the model has unit mean power gain). */
static void kb_fade(kb_work *w, double *sig, int n, int chan, uint64_t seed)
{
    const kb_plan *pl = kb_plan_get(KB_CAP);
    double complex *A = w->A;
    for (int i = 0; i < KB_CAP; i++) A[i] = i < n ? sig[i] : 0.0;
    kb_fft(pl, A, 0);
    for (int k = 1; k < KB_CAP / 2; k++) A[k] *= 2.0;
    for (int k = KB_CAP / 2 + 1; k < KB_CAP; k++) A[k] = 0.0;
    kb_fft(pl, A, 1);
    COMP *c = malloc((size_t)n * sizeof *c);
    for (int i = 0; i < n; i++) { c[i].real = (float)(creal(A[i]) / KB_CAP); c[i].imag = (float)(cimag(A[i]) / KB_CAP); }
    watterson_t wt;
    watterson_init(&wt, 8000);
    float mind = 1.0f;
    switch (chan) {
    case CH_FLAT1:  watterson_add_path(&wt, 0.0f, 1.0f, 0.0f, 1.0f); mind = 1.0f; break;
    case CH_FLAT01: watterson_add_path(&wt, 0.0f, 0.1f, 0.0f, 1.0f); mind = 0.1f; break;
    case CH_POOR:   watterson_apply_preset(&wt, watterson_preset_find("ccir-poor")); mind = 1.0f; break;
    case CH_GOOD:   watterson_apply_preset(&wt, watterson_preset_find("ccir-good")); mind = 0.1f; break;
    default: break;
    }
    watterson_set_noise(&wt, -200.0f);
    watterson_seed(&wt, (unsigned)(seed ^ (seed >> 32)));
    int warm = (int)(fmin(fmax(5.0 / mind, 2.0), 20.0) * 8000.0);
    COMP *z = calloc((size_t)warm, sizeof *z);
    watterson_process(&wt, z, warm);
    free(z);
    watterson_process(&wt, c, n);
    for (int i = 0; i < n; i++) sig[i] = c[i].real;
    watterson_dispose(&wt);
    free(c);
}

/* one train: nk knocks of the same hash and ID, 1.4 to 1.7 s of gap between them */
static void kb_run_train(kb_work *W, const kb_job *J, uint32_t trial, kb_trec *R)
{
    kb_rng rg;
    int snr10 = (int)lrint(J->snr * 10.0), fo = (int)lrint(J->foff);
    kb_seed(&rg, kb_hash(J->role, (uint64_t)(J->list * 64 + J->pop * 8 + J->chan), (uint64_t)(snr10 + 4000), (uint64_t)(fo + 4000), trial));
    memset(R, 0, sizeof *R);
    R->snr10 = (int16_t)snr10; R->foff = (int16_t)fo; R->pop = (uint8_t)J->pop; R->nk = (uint8_t)J->nk;
    R->chan = (uint8_t)J->chan; R->list = (uint8_t)J->list; R->trial = trial; R->role = J->role;
    int hash[3] = {0, 0, 0};
    if (J->pop == 0) { do { for (int i = 0; i < 3; i++) hash[i] = kb_int(&rg, 32); } while (!hash[0] && !hash[1] && !hash[2]); }
    int idt = kb_int(&rg, 32);
    for (int i = 0; i < 3; i++) R->hash[i] = (uint8_t)hash[i];
    R->idt = (uint8_t)idt;

    const int *patx = J->list ? KB_REPLYX : KB_HAILX;
    int tones[KB_NSYM];
    kb_tones(patx, hash, idt, tones);
    double wave[KB_NSYM * KB_NOFDM];
    int nw = kb_tx_burst(tones, KB_NSYM, J->foff, wave);
    double ps = kb_power(wave, nw);

    int start[3], total;
    start[0] = 2560 + kb_int(&rg, 320);
    for (int j = 1; j < J->nk; j++) start[j] = start[j - 1] + nw + 11200 + kb_int(&rg, 2401);
    total = start[J->nk - 1] + nw + 3200;
    double *sig = W->sig, *x = W->x;
    memset(sig, 0, (size_t)total * sizeof(double));
    for (int j = 0; j < J->nk; j++) for (int i = 0; i < nw; i++) sig[start[j] + i] += wave[i];
    if (J->chan != CH_AWGN) kb_fade(W, sig, total, J->chan, kb_hash(J->role, 77, (uint64_t)(snr10 + 4000), (uint64_t)(fo + 4000), trial));
    double sigma = kb_sigma(ps, J->snr);
    for (int i = 0; i < total; i++) x[i] = sig[i] + sigma * kb_g(&rg);

    kb_fe *fe = &W->fe;
    kb_fe_reset(fe);
    for (int i = 0; i < total; i++) kb_fe_push(fe, x[i]);

    long prev_k = -1;
    for (int j = 0; j < J->nk; j++) {
        kb_krec *K = &R->k[j];
        long ks = (start[j] + 31) / KB_STEP;
        /* stage 1: the best scores near the true start */
        double best[4] = {0, 0, 0, 0};
        for (int v = 0; v < 4; v++) K->lat[v] = INT16_MIN;
        for (long k = ks - 8; k <= ks + 8; k++) {
            if (k < 0) continue;
            kb_sc s; kb_score(fe, k, patx, KB_PAT, 0, &s);
            double v4[4]; kb_best4(&s, v4);
            for (int v = 0; v < 4; v++) {
                if (v4[v] > best[v]) best[v] = v4[v];
                if (J->thr[v] > 0 && K->lat[v] == INT16_MIN && v4[v] >= J->thr[v]) {
                    int nsym = (v & 1) ? 16 : 12;
                    K->lat[v] = (int16_t)(k * KB_STEP + nsym * KB_NOFDM + 31 - start[j]);
                }
            }
        }
        K->c12 = (int8_t)best[0]; K->c16 = (int8_t)best[1]; K->z12 = (float)best[2]; K->z16 = (float)best[3];
        /* stage 2: alignment (first knock: true start +-40 ms; later: 2.2 to 2.5 s after the previous one, +-40 ms) */
        long klo, khi;
        if (j == 0 || prev_k < 0) { klo = ks - 8; khi = ks + 8; }
        else { klo = prev_k + 440 - 8; khi = prev_k + 500 + 8; }   /* 2.2 .. 2.5 s = 440 .. 500 positions */
        int bk, bsi, bc;
        kb_align(fe, klo, khi, patx, &bk, &bsi, &bc);
        prev_k = bk;
        K->al_c16 = (int8_t)bc; K->si_star = (int8_t)bsi;
        long off = bk - ks; if (off > 127) off = 127; if (off < -127) off = -127;
        K->al_off = (int8_t)off;
        for (int p = 0; p < 3; p++) kb_energies(fe, bk, KB_PAT + p, bsi, K->hash[p]);
        kb_energies(fe, bk, KB_PAT + 3, bsi, K->idp);
        int bs = 0; double bv = -1, smax[KB_NSH];
        for (int si = 0; si < KB_NSH; si++) {
            const kb_pos *P = &fe->ring[(bk + KB_SPS * (KB_PAT + 3)) & fe->rmask];
            smax[si] = 0;
            for (int t = 0; t < 32; t++) { double e = P->En[KB_ODD[si]][t + KB_OFF[si]]; if (e > smax[si]) smax[si] = e; }
            if (smax[si] > bv) { bv = smax[si]; bs = si; }
        }
        int bs0 = bs, bd = 99;
        for (int si = 0; si < KB_NSH; si++) if (smax[si] >= bv * (1.0 - 1e-9) && abs(si - 5) < bd) { bd = abs(si - 5); bs0 = si; }
        K->si_self = (int8_t)bs; K->si_self0 = (int8_t)bs0;
        kb_energies(fe, bk, KB_PAT + 3, bs, K->ids);
        kb_energies(fe, bk, KB_PAT + 3, bs0, K->ids0);
    }
}

/* ====================================================================== */
/* stream of audio: events (up-crossings) per threshold                      */
/* ====================================================================== */
#define KB_NL 3            /* lists: HAIL, REPLY, ACK */
#define KB_NV 4            /* variants: c12 c16 z12 z16 */
#define KB_NG 172          /* grid: counts 0..16, z in steps of 0.1 up to 17.1 */
typedef struct {
    uint64_t cnt[KB_NL][KB_NV][KB_NG];
    double mx[KB_NL][KB_NV], prev[KB_NL][KB_NV];
    long nstart;
    double hours;
} kb_grid;

static void kb_grid_update(kb_grid *g, int L, const double v[4])
{
    for (int V = 0; V < KB_NV; V++) {
        double s = v[V], pv = g->prev[L][V];
        if (s > g->mx[L][V]) g->mx[L][V] = s;
        int is, ip;
        if (V < 2) { is = (int)s; ip = (int)pv; }
        else { is = (int)floor(s * 10.0 + 1e-9); ip = (int)floor(pv * 10.0 + 1e-9); }
        for (int i = ip + 1; i <= is && i < KB_NG; i++) g->cnt[L][V][i]++;
        g->prev[L][V] = s;
    }
}
/* feed n samples; evaluate every start whose 16th symbol has just been computed */
static void kb_stream_feed(kb_fe *fe, kb_grid *g, const double *x, long n, const int *const lists[KB_NL])
{
    for (long i = 0; i < n; i++) {
        long before = fe->npos;
        kb_fe_push(fe, x[i]);
        if (fe->npos != before) {
            long k = fe->npos - 1 - KB_SPS * (KB_PAT - 1);
            if (k >= 0) {
                for (int L = 0; L < KB_NL; L++) {
                    kb_sc s; kb_score(fe, k, lists[L], KB_PAT, 0, &s);
                    double v[4]; kb_best4(&s, v);
                    kb_grid_update(g, L, v);
                }
                g->nstart++;
            }
        }
    }
}
static void kb_grid_print(FILE *o, const kb_grid *g, const char *src, double hours, uint64_t seed, double snr)
{
    static const char *vn[4] = { "c12", "c16", "z12", "z16" }, *ln[3] = { "hail", "reply", "ack" };
    fprintf(o, "# stream src=%s hours=%.4f seed=%llu snr=%g starts=%ld\n", src, hours, (unsigned long long)seed, snr, g->nstart);
    for (int L = 0; L < KB_NL; L++)
        for (int V = 0; V < KB_NV; V++) {
            fprintf(o, "max %s %s %.4f\n", ln[L], vn[V], g->mx[L][V]);
            int last = 0;
            for (int i = 0; i < KB_NG; i++) if (g->cnt[L][V][i]) last = i;
            for (int i = 1; i <= last; i++)
                fprintf(o, "grid %s %s %g %llu\n", ln[L], vn[V], V < 2 ? (double)i : i / 10.0, (unsigned long long)g->cnt[L][V][i]);
        }
}

/* ---- sample sources ---- */
typedef struct kb_src kb_src;
struct kb_src {
    int kind;                 /* see kb_src_open */
    kb_rng rg; double sigma;  /* background noise (0: none) */
    double amp, snr;
    /* continuous kinds */
    kb_syn syn; double fcar, fphase; long nleft;
    double fsk_f0, fsk_ph, fsk_sps, fsk_acc; int fsk_bit;
    /* burst kinds */
    double *cur; long ncur, pos, cap;
    int nav_cls;
    struct freedv *fdv; int fdv_pre, fdv_mod, fdv_post, fdv_bytes;
    void *mctx;
    double burst_power;
    long nbursts;
};
enum { SRC_NOISE, SRC_RNDMFSK, SRC_CARRIER, SRC_FSK, SRC_ACK, SRC_BREAK, SRC_NAV, SRC_HAIL16, SRC_KNOCK, SRC_REPLY, SRC_FREEDV, SRC_MFSK };

static const struct { const char *name; int mode; } kb_fdv_modes[] = {
    { "datac16", FREEDV_MODE_DATAC16 }, { "datac15", FREEDV_MODE_DATAC15 }, { "datac4", FREEDV_MODE_DATAC4 },
    { "datac3", FREEDV_MODE_DATAC3 }, { "datac1", FREEDV_MODE_DATAC1 }, { "datac17", FREEDV_MODE_DATAC17 },
    { "qam16c2", FREEDV_MODE_QAM16C2 },
};

/* make the next burst (and the gap after it) into s->cur */
static void kb_src_burst(kb_src *s)
{
    int16_t i16[40000];
    long n = 0;
    double *c = s->cur;
    switch (s->kind) {
    case SRC_ACK: n = mfsk_pattern_tx(i16, 0); break;
    case SRC_BREAK: n = mfsk_pattern_tx(i16, 1); break;
    case SRC_NAV: n = mfsk_nav_tx(i16, s->nav_cls); s->nav_cls = (s->nav_cls + 1) % MFSK_NAV_CLASSES; break;
    case SRC_HAIL16: { double w[KB_PAT * KB_NOFDM]; n = kb_tx_burst(KB_HAILX, KB_PAT, 0.0, w); for (long i = 0; i < n; i++) c[i] = w[i]; break; }
    case SRC_KNOCK: case SRC_REPLY: {
        int hash[3], tones[KB_NSYM]; double w[KB_NSYM * KB_NOFDM];
        for (int i = 0; i < 3; i++) hash[i] = kb_int(&s->rg, 32);
        kb_tones(s->kind == SRC_KNOCK ? KB_HAILX : KB_REPLYX, hash, kb_int(&s->rg, 32), tones);
        n = kb_tx_burst(tones, KB_NSYM, 0.0, w); for (long i = 0; i < n; i++) c[i] = w[i]; break; }
    case SRC_FREEDV: {
        uint8_t pl[2048]; for (int b = 0; b < s->fdv_bytes; b++) pl[b] = (uint8_t)(kb_next(&s->rg) >> 24);
        int16_t *y = i16; (void)y;
        short *buf = malloc(sizeof(short) * (size_t)(s->fdv_pre + s->fdv_mod + s->fdv_post + 16));
        long k = freedv_rawdatapreambletx(s->fdv, buf);
        freedv_rawdatatx(s->fdv, buf + k, pl); k += s->fdv_mod;
        k += freedv_rawdatapostambletx(s->fdv, buf + k);
        for (long i = 0; i < k; i++) c[i] = buf[i];
        free(buf); n = k; goto have_double; }
    case SRC_MFSK: {
        const modem_backend_t *be = &modem_backend_mfsk;
        int nb = be->bits_per_frame(s->mctx) / 8; uint8_t pl[512]; for (int b = 0; b < nb; b++) pl[b] = (uint8_t)(kb_next(&s->rg) >> 24);
        int16_t *buf = malloc(sizeof(int16_t) * 200000);
        long k = be->preamble_tx(s->mctx, buf);              /* a whole burst: preamble, payload, postamble */
        k += be->rawdata_tx(s->mctx, buf + k, pl);
        k += be->postamble_tx(s->mctx, buf + k);
        for (long i = 0; i < k; i++) c[i] = buf[i];
        free(buf); n = k; goto have_double; }
    default: break;
    }
    if (s->kind == SRC_ACK || s->kind == SRC_BREAK || s->kind == SRC_NAV) for (long i = 0; i < n; i++) c[i] = i16[i];
have_double:;
    long gap = 4000 + (long)kb_int(&s->rg, 4000);
    if (s->kind == SRC_FREEDV || s->kind == SRC_MFSK) gap = 800 + (long)kb_int(&s->rg, 1600);
    for (long i = 0; i < gap; i++) c[n + i] = 0.0;
    s->ncur = n + gap; s->pos = 0; s->nbursts++;
    if (s->burst_power == 0.0) s->burst_power = kb_power(c, (int)n);
}
static void kb_src_fill(kb_src *s, double *buf, long n)
{
    switch (s->kind) {
    case SRC_NOISE: for (long i = 0; i < n; i++) buf[i] = s->sigma * kb_g(&s->rg); return;
    case SRC_RNDMFSK:
        for (long i = 0; i < n;) {
            int tones[250]; double w[250 * KB_NOFDM];
            for (int j = 0; j < 250; j++) tones[j] = kb_int(&s->rg, 32);
            kb_synth(&s->syn, tones, 250, 0.0, 0, w);
            long m = 250L * KB_NOFDM; if (m > n - i) m = n - i;   /* (a block is dropped whole if it does not fit: fine for a random stream) */
            for (long j = 0; j < m; j++) buf[i + j] = w[j] + s->sigma * kb_g(&s->rg);
            i += m;
        }
        return;
    case SRC_CARRIER:
        for (long i = 0; i < n; i++) {
            if (s->nleft <= 0) { s->fcar = 600.0 + 1800.0 * kb_u(&s->rg); s->nleft = 30 * 8000; }
            s->nleft--; s->fphase += 2.0 * M_PI * s->fcar / 8000.0; if (s->fphase > 2.0 * M_PI) s->fphase -= 2.0 * M_PI;
            buf[i] = s->amp * sin(s->fphase) + s->sigma * kb_g(&s->rg);
        }
        return;
    case SRC_FSK:
        for (long i = 0; i < n; i++) {
            if (s->nleft <= 0) { s->fsk_f0 = 900.0 + 1300.0 * kb_u(&s->rg); s->nleft = 30 * 8000; }
            s->nleft--;
            s->fsk_acc += 1.0; if (s->fsk_acc >= s->fsk_sps) { s->fsk_acc -= s->fsk_sps; s->fsk_bit = (int)(kb_next(&s->rg) & 1); }
            double f = s->fsk_f0 + (s->fsk_bit ? 85.0 : -85.0);
            s->fsk_ph += 2.0 * M_PI * f / 8000.0; if (s->fsk_ph > 2.0 * M_PI) s->fsk_ph -= 2.0 * M_PI;
            buf[i] = s->amp * sin(s->fsk_ph) + s->sigma * kb_g(&s->rg);
        }
        return;
    default:
        for (long i = 0; i < n;) {
            if (s->pos >= s->ncur) kb_src_burst(s);
            long m = s->ncur - s->pos; if (m > n - i) m = n - i;
            for (long j = 0; j < m; j++) buf[i + j] = s->cur[s->pos + j] + (s->sigma > 0 ? s->sigma * kb_g(&s->rg) : 0.0);
            s->pos += m; i += m;
        }
    }
}
/* kinds by name; snr: the mean power of the signal (active part for bursts) over noise in 3 kHz, NAN for clean */
static int kb_src_open(kb_src *s, const char *name, double snr, uint64_t seed)
{
    memset(s, 0, sizeof *s);
    uint64_t nh = 1469598103934665603ULL; for (const char *q = name; *q; q++) nh = (nh ^ (uint64_t)(unsigned char)*q) * 1099511628211ULL;
    kb_seed(&s->rg, kb_hash(0x73747265616dULL, seed, nh, isnan(snr) ? 99999 : (uint64_t)(snr * 100 + 100000), 0));
    s->snr = snr;
    s->cap = 400000; s->cur = calloc((size_t)s->cap, sizeof(double));
    if (!strcmp(name, "noise")) { s->kind = SRC_NOISE; s->sigma = 1000.0; return 0; }
    double ps = 0;
    if (!strcmp(name, "rndmfsk")) { s->kind = SRC_RNDMFSK; ps = MFSK_TXAMP * MFSK_TXAMP * 0.5 * 50.0 / 1.0; }
    else if (!strcmp(name, "carrier")) s->kind = SRC_CARRIER;
    else if (!strcmp(name, "fsk4545")) { s->kind = SRC_FSK; s->fsk_sps = 8000.0 / 45.45; }
    else if (!strcmp(name, "ack")) s->kind = SRC_ACK;
    else if (!strcmp(name, "break")) s->kind = SRC_BREAK;
    else if (!strcmp(name, "nav")) s->kind = SRC_NAV;
    else if (!strcmp(name, "hail16")) s->kind = SRC_HAIL16;
    else if (!strcmp(name, "knock")) s->kind = SRC_KNOCK;
    else if (!strcmp(name, "reply")) s->kind = SRC_REPLY;
    else if (!strcmp(name, "mfsk")) {
        s->kind = SRC_MFSK; s->mctx = modem_backend_mfsk.open(MERCURY_MODE_MFSK);
        if (!s->mctx) return -1;
    } else {
        int found = 0;
        for (unsigned i = 0; i < sizeof kb_fdv_modes / sizeof kb_fdv_modes[0]; i++)
            if (!strcmp(name, kb_fdv_modes[i].name)) {
                s->kind = SRC_FREEDV; s->fdv = freedv_open(kb_fdv_modes[i].mode); found = 1;
                if (!s->fdv) return -1;
                s->fdv_pre = freedv_get_n_tx_preamble_modem_samples(s->fdv); s->fdv_mod = freedv_get_n_tx_modem_samples(s->fdv);
                s->fdv_post = freedv_get_n_tx_postamble_modem_samples(s->fdv); s->fdv_bytes = freedv_get_bits_per_modem_frame(s->fdv) / 8;
                if (s->fdv_pre + s->fdv_mod + s->fdv_post + 4000 > s->cap) { fprintf(stderr, "burst too long\n"); return -1; }
            }
        if (!found) return -1;
    }
    /* signal power: measured on a first burst for bursts, from the amplitude for the continuous kinds */
    if (s->kind >= SRC_ACK) {
        kb_src_burst(s); s->nbursts = 0; s->pos = s->ncur;   /* power taken; the next fill starts a fresh burst */
        ps = s->burst_power;
    }
    if (s->kind == SRC_CARRIER || s->kind == SRC_FSK) {
        /* amplitude from the SNR against a reference noise of sigma 1000 */
        ps = 0;
    }
    if (isnan(snr)) { s->sigma = 0.0; s->amp = 3000.0; return 0; }
    if (s->kind == SRC_CARRIER || s->kind == SRC_FSK) {
        s->sigma = 1000.0;
        double pn3k = s->sigma * s->sigma * 3000.0 / 4000.0;
        s->amp = sqrt(2.0 * pn3k * pow(10.0, snr / 10.0));
    } else {
        if (s->kind == SRC_RNDMFSK) {
            double w[250 * KB_NOFDM]; int tones[250]; kb_syn st = {0};
            for (int j = 0; j < 250; j++) tones[j] = kb_int(&s->rg, 32);
            kb_synth(&st, tones, 250, 0.0, 1, w); ps = kb_power(w, 250 * KB_NOFDM);
        }
        s->sigma = kb_sigma(ps, snr);
    }
    return 0;
}

/* ====================================================================== */
/* commands                                                                 */
/* ====================================================================== */
static double kb_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + 1e-9 * t.tv_nsec; }

/* int16 passband, as the probe makes it */
static int16_t kb_i16(double v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : lrint(v)); }

/* check1: the front end's best score on the ACK pattern against the project's detector, trial by trial */
static int cmd_check1(int trials)
{
    kb_fe fe; kb_fe_init(&fe, 2048);
    mfsk_stream_det_t *det = mfsk_stream_det_new(&KG->m, &KG->o, KG->m.ack_pattern_len, KG->m.ack_pattern_nsymb);
    mfsk_stream_det_set_list(det, 0, KG->m.ack_tones, 1);
    fe.tap = det;
    int n = KB_PAT * KB_NOFDM, lead = 2400, total = lead + n + 2 * n;
    double wave[KB_PAT * KB_NOFDM];
    printf("# check1: best score of the ACK pattern (matched symbols of 16, any start, any shift):\n");
    printf("# front end here vs the project's mfsk_stream_det on the same baseband; and vs the window the RX loop runs\n");
    printf("# snr off  trials  equal_stream_det  equal_window_events  (window = the RX loop's window, compared with the event logic applied to the series here)\n");
    int allok = 1;
    for (int si = 0; si < 2; si++) for (int oi = 0; oi < 2; oi++) {
        double snr = si ? -15 : -13, df = oi ? 25.0 : 0.0;
        int eq = 0, eqw = 0, nw = 0, wlow = 0;
        kb_rng rg;
        for (int t = 0; t < trials; t++) {
            kb_seed(&rg, kb_hash(900, (uint64_t)(snr + 100), (uint64_t)df, 0, (uint64_t)t));
            kb_tx_burst(KB_ACKX, KB_PAT, df, wave);
            double ps = kb_power(wave, n), sigma = kb_sigma(ps, snr);
            int16_t *x = malloc(sizeof(int16_t) * (size_t)total);
            for (int i = 0; i < total; i++) x[i] = kb_i16(sigma * kb_g(&rg) + ((i >= lead && i < lead + n) ? wave[i - lead] : 0.0));
            kb_fe_reset(&fe); mfsk_stream_det_set_list(det, 0, KG->m.ack_tones, 1);
            for (int i = 0; i < total; i++) kb_fe_push(&fe, x[i]);
            int mine = 0, emu = 0, open = 0, ev_s = 0, thr = KG->m.ack_match_threshold; double ev_m = 0;
            long ev_pos = 0, hold = -1;
            for (long k = 0; k <= fe.npos - 1 - KB_SPS * (KB_PAT - 1); k++) {
                kb_sc s; kb_score(&fe, k, KB_ACKX, KB_PAT, 1, &s);
                int bc = -1; double bm = -1;
                for (int q = 0; q < KB_NSH; q++) {
                    if (s.c16[q] > mine) mine = s.c16[q];
                    if (s.c16[q] > bc || (s.c16[q] == bc && s.m16[q] > bm)) { bc = s.c16[q]; bm = s.m16[q]; }
                }
                /* the stream detector's event logic (mfsk_sync.c, stream_score), on this series */
                long pos = k * KB_STEP; int hit = bc >= thr && pos > hold;
                if (hit) { if (!open || bc > ev_s || (bc == ev_s && bm > ev_m)) { ev_s = bc; ev_m = bm; ev_pos = pos; } open = 1; }
                else if (open) { open = 0; hold = ev_pos + (long)KB_PAT * KB_NOFDM; if (ev_s > emu) emu = ev_s; }
            }
            if (open && ev_s > emu) emu = ev_s;
            int theirs; mfsk_stream_det_best(det, 0, &theirs, NULL);
            eq += mine == theirs;
            /* the window of the RX loop, 160-sample chunks */
            mfsk_pattern_window_t w = {0}; int best = 0;
            for (int i = 0; i + 160 <= total; i += 160) {
                mfsk_pattern_ev_t ev[16]; int ne = mfsk_pattern_window_events(&w, x + i, 160, ev, 16);
                for (int e = 0; e < ne; e++) if (ev[e].kind == MFSK_PAT_ACK && ev[e].score > best) best = ev[e].score;
            }
            mfsk_pattern_window_free(&w);
            nw++;
            eqw += best ? (best == emu) : (emu == 0);
            wlow += best && best < mine;
            if (best ? (best != emu) : (emu != 0)) printf("# window differs from the event logic emulated here: snr %g off %g trial %d: mine %d emulated %d window %d\n", snr, df, t, mine, emu, best);
            if (mine != theirs && allok < 6) printf("# MISMATCH snr %g off %g trial %d: mine %d stream_det %d\n", snr, df, t, mine, theirs);
            free(x);
        }
        printf("%4g %4g  %5d  %5d  %5d  (window below the best start score by the hold-off: %d)\n", snr, df, nw, eq, eqw, wlow);
        if (eq != trials || eqw != trials) allok = 0;
        fflush(stdout);
    }
    printf("# check1 %s\n", allok ? "PASSED" : "FAILED");
    return allok ? 0 : 1;
}

/* check2: P(detect ACK) with the threshold of the modem (8 of 16) at random start, against the stored curve */
static int cmd_check2(int trials, int wtrials)
{
    kb_fe fe; kb_fe_init(&fe, 2048);
    int n = KB_PAT * KB_NOFDM, lead = 2400, total = lead + n + 2 * n;
    double wave[KB_PAT * KB_NOFDM];
    printf("# check2: P(ACK detected, any start in the trial, 8 of 16) through the front end here (%d trials; first %d also through the project's window)\n", trials, wtrials);
    printf("# snr off  mine_hits mine_n  window_hits window_n  mine_hits_on_same_trials\n");
    for (int snr = -18; snr <= -8; snr++) for (int oi = 0; oi < 2; oi++) {
        double df = oi ? 25.0 : 0.0;
        int hits = 0, wh = 0, wn = 0, hits_same = 0;
        kb_rng rg;
        kb_tx_burst(KB_ACKX, KB_PAT, df, wave);
        double ps = kb_power(wave, n), sigma = kb_sigma(ps, snr);
        int16_t *x = malloc(sizeof(int16_t) * (size_t)total);
        for (int t = 0; t < trials; t++) {
            kb_seed(&rg, kb_hash(901, (uint64_t)(snr + 100), (uint64_t)df, 0, (uint64_t)t));
            for (int i = 0; i < total; i++) x[i] = kb_i16(sigma * kb_g(&rg) + ((i >= lead && i < lead + n) ? wave[i - lead] : 0.0));
            kb_fe_reset(&fe);
            for (int i = 0; i < total; i++) kb_fe_push(&fe, x[i]);
            int mine = 0;
            for (long k = 0; k <= fe.npos - 1 - KB_SPS * (KB_PAT - 1); k++) {
                kb_sc s; kb_score(&fe, k, KB_ACKX, KB_PAT, 0, &s);
                for (int q = 0; q < KB_NSH; q++) if (s.c16[q] > mine) mine = s.c16[q];
            }
            int h = mine >= KG->m.ack_match_threshold;
            hits += h;
            if (t < wtrials) {
                mfsk_pattern_window_t w = {0}; int got = 0;
                for (int i = 0; i + 160 <= total; i += 160) { int isb; if (mfsk_pattern_window_push(&w, x + i, 160, &isb) && !isb) got = 1; }
                mfsk_pattern_window_free(&w);
                wh += got; wn++; hits_same += h;
            }
        }
        free(x);
        printf("%4d %4g  %5d %5d  %5d %5d  %5d\n", snr, df, hits, trials, wh, wn, hits_same);
        fflush(stdout);
    }
    return 0;
}

/* crest factors */
static void cmd_crest(void)
{
    double w[KB_NSYM * KB_NOFDM]; int tones[KB_NSYM], hash[3] = {3, 17, 25};
    kb_tones(KB_HAILX, hash, 11, tones); int n = kb_tx_burst(tones, KB_NSYM, 0.0, w);
    printf("knock (HAIL16 + hash 3,17,25 + ID 11)  %.2f dB  rms %.1f peak %.1f\n", kb_crest_db(w, n), sqrt(kb_power(w, n)), sqrt(kb_power(w, n)) * pow(10, kb_crest_db(w, n) / 20));
    kb_tones(KB_REPLYX, hash, 11, tones); n = kb_tx_burst(tones, KB_NSYM, 0.0, w);
    printf("reply (REPLY16 + hash + ID)             %.2f dB  rms %.1f\n", kb_crest_db(w, n), sqrt(kb_power(w, n)));
    kb_tones(KB_HAILX, hash, 11, tones); n = kb_tx_burst(tones, KB_NSYM, 40.0, w);
    printf("knock at +40 Hz                          %.2f dB\n", kb_crest_db(w, n));
    n = kb_tx_burst(KB_ACKX, KB_PAT, 0.0, w);
    printf("ACK pattern (16 symbols, 0.64 s)         %.2f dB  rms %.1f\n", kb_crest_db(w, n), sqrt(kb_power(w, n)));
    n = kb_tx_burst(KB_BRKX, KB_PAT, 0.0, w);
    printf("BREAK pattern                            %.2f dB\n", kb_crest_db(w, n));
    n = kb_tx_burst(KB_HAILX, KB_PAT, 0.0, w);
    printf("HAIL pattern (16 symbols)                %.2f dB\n", kb_crest_db(w, n));
    int16_t i16[20000]; double d[20000];
    n = mfsk_nav_tx(i16, 0); for (int i = 0; i < n; i++) d[i] = i16[i];
    printf("NAV class 0                              %.2f dB\n", kb_crest_db(d, n));
    for (unsigned i = 0; i < sizeof kb_fdv_modes / sizeof kb_fdv_modes[0]; i++) {
        struct freedv *f = freedv_open(kb_fdv_modes[i].mode); if (!f) continue;
        int npre = freedv_get_n_tx_preamble_modem_samples(f), nmod = freedv_get_n_tx_modem_samples(f), npost = freedv_get_n_tx_postamble_modem_samples(f);
        int nb = freedv_get_bits_per_modem_frame(f) / 8; uint8_t *pl = malloc((size_t)nb);
        kb_rng rg; kb_seed(&rg, 5); for (int b = 0; b < nb; b++) pl[b] = (uint8_t)(kb_next(&rg) >> 24);
        short *buf = malloc(sizeof(short) * (size_t)(npre + nmod + npost + 16)); double *dd = malloc(sizeof(double) * (size_t)(npre + nmod + npost + 16));
        long k = freedv_rawdatapreambletx(f, buf); freedv_rawdatatx(f, buf + k, pl); k += nmod; k += freedv_rawdatapostambletx(f, buf + k);
        for (long j = 0; j < k; j++) dd[j] = buf[j];
        printf("%-8s frame (preamble, payload, postamble)  %.2f dB\n", kb_fdv_modes[i].name, kb_crest_db(dd, (int)k));
        free(pl); free(buf); free(dd); freedv_close(f);
    }
}

/* the reply's tone list.  mfsk_session_patterns draws random lists and keeps the first that agrees with every
 * reference in at most 3 of 16 symbols (at any alignment and any shift up to 4 bins); against the 17 references
 * here (ACK, BREAK, HAIL, preamble, postamble, 12 NAV classes) that takes about one draw in two million, so the
 * search is a local search from random starts (replace one tone by another, keep what lowers the excess), run
 * until `keep` feasible lists are found; the kept list has the smallest worst cross-match, then the smallest sum. */
typedef struct { int ref[24][16]; int nref; const char *name[24]; char nb[MFSK_NAV_CLASSES][8]; } kb_refs;
static void kb_refs_build(kb_refs *R)
{
    const mfsk_t *m = &KG->m; R->nref = 0;
    mfsk_pattern_expand(m, m->ack_tones, R->ref[R->nref]); R->name[R->nref++] = "ACK";
    mfsk_pattern_expand(m, m->break_tones, R->ref[R->nref]); R->name[R->nref++] = "BREAK";
    mfsk_pattern_expand(m, m->hail_tones, R->ref[R->nref]); R->name[R->nref++] = "HAIL";
    for (int i = 0; i < 16; i++) { R->ref[R->nref][i] = m->preamble_tones[i % m->preamble_nSymb]; R->ref[R->nref + 1][i] = m->postamble_tones[i % m->postamble_nSymb]; }
    R->name[R->nref++] = "PREAMBLE"; R->name[R->nref++] = "POSTAMBLE";
    for (int k = 0; k < MFSK_NAV_CLASSES; k++) { mfsk_pattern_expand(m, mfsk_nav_tones[k], R->ref[R->nref]); snprintf(R->nb[k], 8, "NAV%d", k); R->name[R->nref++] = R->nb[k]; }
}
static int kb_cost(const kb_refs *R, const int *cand, int xmax, int *worst, int *sum, int *self)
{
    int cx[16], cost = 0; mfsk_pattern_expand(&KG->m, cand, cx);
    *self = mfsk_seq_xmatch(32, cx, 16, cx, 16, 4, true);
    if (*self > xmax) cost += *self - xmax;
    *worst = 0; *sum = 0;
    for (int r = 0; r < R->nref; r++) {
        int c = mfsk_seq_xmatch(32, cx, 16, R->ref[r], 16, 4, false);
        if (c > *worst) *worst = c;
        *sum += c;
        if (c > xmax) cost += c - xmax;
    }
    return cost;
}
static void cmd_replylist(int xmax, long restarts, int keep)
{
    kb_refs R; kb_refs_build(&R);
    kb_rng rg; kb_seed(&rg, kb_hash(0x7265706c79ULL, (uint64_t)xmax, 0, 0, 0));
    int found = 0, bw = 99, bs = 99, bself = 99, best[8] = {0}; long steps_total = 0, r;
    for (r = 0; r < restarts && found < keep; r++) {
        int cand[8], pool[32], w, sm, sf;
        for (int i = 0; i < 32; i++) pool[i] = i;
        for (int i = 0; i < 8; i++) { int j = i + kb_int(&rg, 32 - i); int x = pool[i]; pool[i] = pool[j]; pool[j] = x; cand[i] = pool[i]; }
        int cost = kb_cost(&R, cand, xmax, &w, &sm, &sf);
        for (int step = 0; step < 300 && cost > 0; step++) {
            int bi = -1, bt = -1, bcost = cost; steps_total++;
            for (int i = 0; i < 8; i++) for (int t = 0; t < 32; t++) {
                int dup = 0; for (int q = 0; q < 8; q++) if (cand[q] == t) dup = 1;
                if (dup) continue;
                int old = cand[i]; cand[i] = t;
                int c2 = kb_cost(&R, cand, xmax, &w, &sm, &sf);
                cand[i] = old;
                if (c2 < bcost || (c2 == bcost && bi >= 0 && kb_int(&rg, 4) == 0)) { bcost = c2; bi = i; bt = t; }
            }
            if (bi < 0) { /* a plateau: random kick */ cand[kb_int(&rg, 8)] = kb_int(&rg, 32); int d = 0; for (int a = 0; a < 8; a++) for (int b = a + 1; b < 8; b++) d |= cand[a] == cand[b]; if (d) break; cost = kb_cost(&R, cand, xmax, &w, &sm, &sf); continue; }
            cand[bi] = bt; cost = bcost;
        }
        if (cost == 0) {
            kb_cost(&R, cand, xmax, &w, &sm, &sf); found++;
            if (w < bw || (w == bw && sm < bs) || (w == bw && sm == bs && sf < bself)) { bw = w; bs = sm; bself = sf; memcpy(best, cand, sizeof best); }
        }
    }
    printf("# reply list search: 8 distinct tones, expanded with hop %d; at most %d of 16 symbols in common (any alignment, any shift\n", KG->m.tone_hop_step, xmax);
    printf("# up to 4 bins, as mfsk_seq_xmatch counts) with ACK, BREAK, HAIL, preamble, postamble and the 12 NAV classes, and with itself off\n");
    printf("# zero shift.  Local search from random starts: %ld starts, %ld steps, %d feasible lists; the best (smallest worst, then sum) kept\n", r, steps_total, found);
    if (!found) { printf("# none found\n"); return; }
    int cx[16]; mfsk_pattern_expand(&KG->m, best, cx);
    printf("list "); for (int i = 0; i < 8; i++) printf("%d%s", best[i], i < 7 ? "," : "\n");
    printf("expanded "); for (int i = 0; i < 16; i++) printf("%d%s", cx[i], i < 15 ? "," : "\n");
    printf("self_off_zero_shift %d\n", mfsk_seq_xmatch(32, cx, 16, cx, 16, 4, true));
    for (int q = 0; q < R.nref; q++) printf("xmatch_vs %-10s %d\n", R.name[q], mfsk_seq_xmatch(32, cx, 16, R.ref[q], 16, 4, false));
    printf("worst_cross %d\n", bw);
}

/* A: the standard detector (count over the hail pattern and its 4 suffix symbols).  Three ways of looking for it:
 *   full  every start within +-1 symbol of the truth (17 starts, 5 ms apart) and all 11 half-bin shifts (what the modem's detector does);
 *   al2   starts within +-2 positions (+-10 ms) of the truth, all 11 shifts;
 *   al2s1 the same starts and the nominal shift only (no frequency search: what utils/hail_suffix_sweep does). */
static void cmd_trap(int trials)
{
    kb_fe fe; kb_fe_init(&fe, 2048);
    const char *target = "N0CALL";
    mfsk_t mt = KG->m; mfsk_set_hail_target(&mt, target, 6);
    int ex20[20];
    for (int p = 0; p < 20; p++) ex20[p] = (mt.hail_detect_tones[p] + p * mt.tone_hop_step) % mt.M;
    printf("# trap: count of matched symbols of 20 against the target's hail list (hail_detect_tones), target %s suffix %d %d %d %d; thresholds 12 16 18 of 20.\n",
           target, mt.hail_suffix[0], mt.hail_suffix[1], mt.hail_suffix[2], mt.hail_suffix[3]);
    printf("# search: full = starts within +-1 symbol of the truth x 11 half-bin shifts; al2 = +-2 starts x 11 shifts; al2s1 = +-2 starts x nominal shift only\n");
    printf("# kind: right suffix / wrong suffix (random callsign) / none (16 symbols only).   cfg kind snr off trials ge12 ge16 ge18\n");
    static const int thr[3] = {12, 16, 18};
    for (int kind = 0; kind < 3; kind++) for (int oi = 0; oi < 2; oi++) for (int snr = -14; snr <= -6; snr++) {
        double df = oi ? 25.0 : 0.0; int ge[3][3] = {{0}};
        for (int t = 0; t < trials; t++) {
            kb_rng rg; kb_seed(&rg, kb_hash(950, (uint64_t)(kind * 8 + oi), (uint64_t)(snr + 100), 0, (uint64_t)t));
            int tx[20]; memcpy(tx, ex20, sizeof tx);
            if (kind == 1) {
                mfsk_t mw = KG->m; char cs[8];
                do { for (int i = 0; i < 6; i++) cs[i] = (char)('A' + kb_int(&rg, 26)); mfsk_set_hail_target(&mw, cs, 6); }
                while (!memcmp(mw.hail_suffix, mt.hail_suffix, sizeof mt.hail_suffix));
                for (int p = 16; p < 20; p++) tx[p] = (mw.hail_detect_tones[p] + p * mw.tone_hop_step) % mw.M;
            }
            int ns = kind == 2 ? 16 : 20;
            double wave[20 * KB_NOFDM]; int nw = kb_tx_burst(tx, ns, df, wave);
            double ps = kb_power(wave, nw);      /* mean power over the symbols sent */
            double sigma = kb_sigma(ps, snr);
            int total = 2560 + 7 * 320 + 20 * KB_NOFDM + 3200, s0 = 2560 + kb_int(&rg, 320);
            double *x = malloc(sizeof(double) * (size_t)total);
            for (int i = 0; i < total; i++) x[i] = sigma * kb_g(&rg) + ((i >= s0 && i < s0 + nw) ? wave[i - s0] : 0.0);
            kb_fe_reset(&fe); for (int i = 0; i < total; i++) kb_fe_push(&fe, x[i]);
            free(x);
            long ks = (s0 + 31) / KB_STEP; int best[3] = {0, 0, 0};
            for (long k = ks - 8; k <= ks + 8; k++) {
                kb_sc s; kb_score(&fe, k, ex20, 20, 0, &s);
                for (int q = 0; q < KB_NSH; q++) {
                    if (s.cF[q] > best[0]) best[0] = s.cF[q];
                    if (labs(k - ks) <= 2) { if (s.cF[q] > best[1]) best[1] = s.cF[q]; if (q == 5 && s.cF[q] > best[2]) best[2] = s.cF[q]; }
                }
            }
            for (int c = 0; c < 3; c++) for (int i = 0; i < 3; i++) ge[c][i] += best[c] >= thr[i];
        }
        static const char *cfg[3] = { "full", "al2", "al2s1" };
        for (int c = 0; c < 3; c++)
            printf("%s %s %d %g %d %d %d %d\n", cfg[c], kind == 0 ? "right" : kind == 1 ? "wrong" : "none", snr, df, trials, ge[c][0], ge[c][1], ge[c][2]);
        fflush(stdout);
    }
}

static int cmd_stream(const char *src, double hours, uint64_t seed, double snr, const char *outp)
{
    kb_src *s = malloc(sizeof *s);
    if (kb_src_open(s, src, snr, seed)) { fprintf(stderr, "cannot open source %s\n", src); return 1; }
    kb_fe fe; kb_fe_init(&fe, 256); kb_fe_reset(&fe);
    kb_grid *g = calloc(1, sizeof *g);
    const int *lists[KB_NL] = { KB_HAILX, KB_REPLYX, KB_ACKX };
    long total = (long)(hours * 3600.0 * 8000.0), done = 0;
    double *buf = malloc(sizeof(double) * 160000);
    double t0 = kb_now();
    while (done < total) {
        long n = total - done > 160000 ? 160000 : total - done;
        kb_src_fill(s, buf, n);
        kb_stream_feed(&fe, g, buf, n, lists);
        done += n;
    }
    FILE *o = outp && strcmp(outp, "-") ? fopen(outp, "w") : stdout;
    kb_grid_print(o, g, src, hours, seed, snr);
    fprintf(o, "# bursts %ld, cpu/wall %.1f s\n", s->nbursts, kb_now() - t0);
    if (o != stdout) fclose(o);
    return 0;
}

static int parse_list(const char *s, double *v, int max)
{
    int n = 0; char b[256]; snprintf(b, sizeof b, "%s", s);
    for (char *t = strtok(b, ","); t && n < max; t = strtok(NULL, ",")) v[n++] = atof(t);
    return n;
}

static int cmd_trains(int argc, char **argv)
{
    const char *out = argv[0];
    kb_job J = { 0 }; J.nk = 3; J.role = 1;
    double snrs[64], offs[16]; int nsnr = 0, noff = 1; offs[0] = 0;
    int ntr = 100, part = 0, nparts = 1;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i], *e = strchr(a, '='); if (!e) { fprintf(stderr, "bad arg %s\n", a); return 2; }
        *e++ = 0;
        if (!strcmp(a, "list")) J.list = !strcmp(e, "reply");
        else if (!strcmp(a, "pop")) J.pop = !strcmp(e, "cq");
        else if (!strcmp(a, "chan")) { J.chan = -1; for (int c = 0; c < 5; c++) if (!strcmp(e, kb_chan_names[c])) J.chan = c; if (J.chan < 0) { fprintf(stderr, "bad chan\n"); return 2; } }
        else if (!strcmp(a, "snr")) { double lo, hi, st; if (sscanf(e, "%lf:%lf:%lf", &lo, &hi, &st) == 3) { for (double v = lo; v <= hi + 1e-9; v += st) snrs[nsnr++] = v; } else nsnr = parse_list(e, snrs, 64); }
        else if (!strcmp(a, "foff")) noff = parse_list(e, offs, 16);
        else if (!strcmp(a, "n")) ntr = atoi(e);
        else if (!strcmp(a, "role")) J.role = (uint32_t)atoi(e);
        else if (!strcmp(a, "nk")) J.nk = atoi(e);
        else if (!strcmp(a, "part")) sscanf(e, "%d/%d", &part, &nparts);
        else if (!strcmp(a, "thr")) { double v[4]; if (parse_list(e, v, 4) == 4) for (int q = 0; q < 4; q++) J.thr[q] = v[q]; }
        else { fprintf(stderr, "unknown %s\n", a); return 2; }
    }
    if (J.nk < 1 || J.nk > 3) { fprintf(stderr, "nk 1..3\n"); return 2; }
    FILE *o = fopen(out, "wb");
    if (!o) { perror(out); return 1; }
    char hdr[64] = {0}; snprintf(hdr, sizeof hdr, "KNOCKREC1 %zu %zu\n", sizeof(kb_trec), sizeof(kb_krec));
    fwrite(hdr, 1, 64, o);
    kb_work *W = kb_work_new();
    double t0 = kb_now(); long done = 0; int cell = 0;
    for (int si = 0; si < nsnr; si++) for (int fi = 0; fi < noff; fi++, cell++) {
        if (cell % nparts != part) continue;
        J.snr = snrs[si]; J.foff = offs[fi];
        for (int t = 0; t < ntr; t++) { kb_trec R; kb_run_train(W, &J, (uint32_t)t, &R); fwrite(&R, sizeof R, 1, o); done++; }
        fprintf(stderr, "cell snr %g foff %g done (%ld trains, %.0f s)\n", J.snr, J.foff, done, kb_now() - t0);
    }
    fclose(o);
    return 0;
}

static void usage(void)
{
    fprintf(stderr,
        "usage: knock_bench check1 [trials] | check2 [trials [window_trials]] | replylist [xmax [tries [keep]]] | crest |\n"
        "       trap [trials] | stream SRC HOURS SEED SNR|clean OUT | trains OUT key=value ...\n"
        "  sources: noise rndmfsk carrier fsk4545 ack break nav hail16 knock reply mfsk datac16 datac15 datac4 datac3 datac1 datac17 qam16c2\n"
        "  trains keys: list=knock|reply pop=dir|cq chan=awgn|flat1|flat0.1|ccir-poor|ccir-good snr=lo:hi:step foff=a,b,c n=N role=1|2|3 nk=1..3 part=i/n thr=c12,c16,z12,z16\n");
}

int main(int argc, char **argv)
{
    if (argc < 2) { usage(); return 2; }
    kb_init();
    const char *c = argv[1];
    if (!strcmp(c, "check1")) return cmd_check1(argc > 2 ? atoi(argv[2]) : 100);
    if (!strcmp(c, "check2")) return cmd_check2(argc > 2 ? atoi(argv[2]) : 2000, argc > 3 ? atoi(argv[3]) : 200);
    if (!strcmp(c, "replylist")) { cmd_replylist(argc > 2 ? atoi(argv[2]) : 3, argc > 3 ? atol(argv[3]) : 4000, argc > 4 ? atoi(argv[4]) : 100); return 0; }
    if (!strcmp(c, "crest")) { cmd_crest(); return 0; }
    if (!strcmp(c, "trap")) { cmd_trap(argc > 2 ? atoi(argv[2]) : 500); return 0; }
    if (!strcmp(c, "stream") && argc >= 7) {
        double snr = !strcmp(argv[5], "clean") ? NAN : atof(argv[5]);
        return cmd_stream(argv[2], atof(argv[3]), strtoull(argv[4], NULL, 0), snr, argv[6]);
    }
    if (!strcmp(c, "trains") && argc >= 3) return cmd_trains(argc - 2, argv + 2);
    usage();
    return 2;
}
