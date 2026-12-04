/* mfsk_iter_bench -- the MFSK demodulator-decoder loop (modem/mfsk/mfsk_iter.c,
 * the switch MERCURY_MFSK_ITERATIVE) against the bench measurement it
 * implements (docs/MFSK-BICM-ID-FINDINGS.md) and end to end.
 *
 *   mfsk_iter_bench reads CHAN X TRIALS SEED OUT.tsv
 *       The bench's method (docs/bicm-id-results/tools/bicm_bench.c, same
 *       generator, same draws, so the same seeds give the same bursts and the
 *       same reads): a fresh stock receiver per trial, every payload read it
 *       makes handed to this tool through mfsk_be_set_read_hook and reported
 *       as failed, so the receiver makes every read a failing frame gets.
 *       Each schedule is applied to the reads in the receiver's order and
 *       stops at its first CRC pass:
 *         ms50k.R1         the stock decode (the receiver's own verdict)
 *         rlsp25k.R1..R3   the bench's loop in double precision (its demapper
 *                          mode 2 and decoder kernel 1, ported unchanged),
 *                          decoder messages kept between rounds
 *         rlsp25r.R1..R3   the same, messages restarted
 *         it25.R1..R3      the modem's loop (mfsk_iter_decode, float), the
 *                          Rayleigh metric
 *         st+it25.R3       what the modem does with the switch on: the stock
 *                          decode, then the loop, read by read
 *       TSV as bicm_bench's (docs/bicm-id-results/tools/summarize.py and
 *       crossings.py read it): a line per trial, per schedule
 *       status:CPU us:iterations:read:-1, status 0 failed, 1 the frame sent,
 *       2 a wrong frame through the CRC (iterations: decoder iterations for
 *       ms and rlsp, rounds for it25 and the phase-2 families).
 *       MITER_REF=0 leaves out the double-precision families.
 *       MITER_CTRL=n (default 1): on every n-th frame that reached the
 *       decoder, its best read with the symbols shuffled (the frame's energy
 *       statistics, no codeword) through every schedule, a "#C" line
 *       (bicm_bench's control, the same shuffles).
 *       MITER_PHASE2=1 adds the modem loop with other tone metrics (phase 2,
 *       metric_write): lm25 / lm50 the steady (Rician, K infinite) metric
 *       at 25 / 50 iterations; ad25 a Rician metric with K estimated per
 *       read from the strongest bins normalised by the local tone SNR, ag25
 *       the same with K from the read's global moments; and a "#K" line per
 *       trial with the two estimates (ad25's, ag25's).  MITER_PHASE2=2 adds
 *       sw25 and sg25, the steady or the Rayleigh metric by those two
 *       estimates (K > 1); MITER_PHASE2=3 runs lm25 and ag25 only.  Built
 *       with docs/mfsk-iterative-results/phase2_k_metric.diff applied (the
 *       K metric in the modem, not adopted), it adds ia25, ag25's metric
 *       as the modem computes it (float), and st+ia25.R3, the modem with
 *       the switch on and that metric; e2e's receiver with the loop on then
 *       uses that metric too.
 *
 *   mfsk_iter_bench e2e CHAN X TRIALS SEED OUT.tsv
 *       End to end, not force-failed: each burst to two fresh receivers fed
 *       the same samples in nin() chunks, as modem.c does, one with the loop
 *       off and one with it on.  Per trial: delivered (0 no, 1 the frame
 *       sent, 2 a wrong frame), reads made, loop runs, receiver thread CPU in
 *       total and in the longest rawdata_rx call, for each.
 *
 *   mfsk_iter_bench noise SECONDS SEED
 *       Noise alone (white, at the level of a -12 dB SNR3k burst): reads made,
 *       loop runs, CPU and false frames, loop off and on.
 *
 * CHAN is awgn (X = SNR3k dB) or a watterson preset (X = No dB/Hz; one
 * continuous fading process per run, the burst's SNR3k measured by the
 * model).  MITER_MODE=<mode> (default 100, the floor).  Thread CPU time:
 * relative within a run on a shared machine.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bench_common.h"
#include "chanutil.h"
#include "mfsk.h"
#include "mfsk_iter.h"
#include "mfsk_ldpc.h"
#include "modem_backend.h"
#include "modem_mfsk.h"

#define NN 1600
#define MAXCAP 40
#define FS 8000.0
#define PEAK 4000.0
#define MAXEDGE 17000
#define MAXVDEG 24
#define MAXNPAY 400
#define NCAR 50

static const modem_backend_t *be = &modem_backend_mfsk;
static int g_mode = MERCURY_MODE_MFSK;
static const mfsk_ldpc_code_t *C = &mfsk_ldpc_8_16;
static int K, FB, NPAY, MM, NBIT;
static int ilv[NN];
static mfsk_t gm;
static int stream_off;

static double now_cpu(void)
{
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

static double now_wall(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec;
}

/* ------------------------------------------------ the bench's loop, double
 * (bicm_bench.c build_graph, decode kernel 1, demod mode 2, unchanged but for
 * the names) */
static int ne, ec_[MAXEDGE], ev_[MAXEDGE], vdeg[NN], vedge[NN][MAXVDEG];
static int ncheck, cstart[NN + 1];

static void build_graph(void)
{
    ne = 0;
    memset(vdeg, 0, sizeof(vdeg));
    ncheck = C->P;
    for (int ch = 0; ch < C->P; ch++) {
        cstart[ch] = ne;
        for (int j = 0; j < C->cwidth; j++) {
            int v = C->C[ch * C->cwidth + j];
            if (v < 0) continue;
            int e = ne++;
            ec_[e] = ch;
            ev_[e] = v;
            if (vdeg[v] < MAXVDEG) vedge[v][vdeg[v]++] = e;
        }
    }
    cstart[C->P] = ne;
}

static double mvc[MAXEDGE], mcv[MAXEDGE];

static int ref_decode(const float *llr, int keep, int max_iter, double *total, int *iters)
{
    double *m_vc = mvc, *m_cv = mcv;
    if (!keep) {
        for (int e = 0; e < ne; e++) { m_vc[e] = llr[ev_[e]]; m_cv[e] = 0.0; }
    } else {
        for (int v = 0; v < NN; v++) {
            double sum = llr[v];
            for (int i = 0; i < vdeg[v]; i++) sum += m_cv[vedge[v][i]];
            for (int i = 0; i < vdeg[v]; i++) {
                double t = sum - m_cv[vedge[v][i]];
                if (t > 1e3) t = 1e3; else if (t < -1e3) t = -1e3;
                m_vc[vedge[v][i]] = t;
            }
        }
    }
    int converged = 0, it;
    for (it = 0; it < max_iter && !converged; it++) {
        for (int ch = 0; ch < ncheck; ch++) {
            int e0 = cstart[ch], d = cstart[ch + 1] - e0;
            double t[32], fw[33], bw[33];
            for (int k = 0; k < d; k++) {
                double x = m_vc[e0 + k];
                if (x > 40) x = 40; else if (x < -40) x = -40;
                t[k] = tanh(0.5 * x);
            }
            fw[0] = 1.0;
            for (int k = 0; k < d; k++) fw[k + 1] = fw[k] * t[k];
            bw[d] = 1.0;
            for (int k = d - 1; k >= 0; k--) bw[k] = bw[k + 1] * t[k];
            for (int k = 0; k < d; k++) {
                double p = fw[k] * bw[k + 1];
                if (p > 1.0 - 1e-15) p = 1.0 - 1e-15; else if (p < -(1.0 - 1e-15)) p = -(1.0 - 1e-15);
                m_cv[e0 + k] = 2.0 * atanh(p);
            }
        }
        for (int v = 0; v < NN; v++) {
            double sum = llr[v];
            for (int i = 0; i < vdeg[v]; i++) sum += m_cv[vedge[v][i]];
            total[v] = sum;
            for (int i = 0; i < vdeg[v]; i++) {
                double t = sum - m_cv[vedge[v][i]];
                if (t > 1e3) t = 1e3; else if (t < -1e3) t = -1e3;
                m_vc[vedge[v][i]] = t;
            }
        }
        int bad = 0, ee = 0;
        while (ee < ne) {
            int ch = ec_[ee], par = 0;
            while (ee < ne && ec_[ee] == ch) {
                if (total[ev_[ee]] < 0) par ^= 1;
                ee++;
            }
            if (par) { bad = 1; break; }
        }
        if (!bad) converged = 1;
    }
    *iters = it;
    return converged;
}

static void ref_demod(const mfsk_cplx *rb, const float *La, float *out)
{
    static double E[MAXNPAY][32], N0[MAXNPAY], R[MAXNPAY], G[MAXNPAY];
    for (int s = 0; s < NPAY; s++) {
        double Er[32], sum = 0.0, emax = 0.0;
        int n = 0;
        for (int mm = 0; mm < MM; mm++) {
            mfsk_cplx v = rb[s * NCAR + stream_off + mm];
            double e = v.re * v.re + v.im * v.im;
            if (!isfinite(e)) { Er[mm] = 0.0; continue; }
            Er[mm] = e;
            sum += e; n++;
            if (e > emax) emax = e;
        }
        double nv = n > 1 ? (sum - emax) / (n - 1) : 1e-30;
        if (nv < 1e-30) nv = 1e-30;
        N0[s] = nv;
        int hop = (s * gm.tone_hop_step) % MM;
        for (int mm = 0; mm < MM; mm++) E[s][mm] = Er[(mm + hop) % MM];
        R[s] = emax / nv - 1.0;
    }
    for (int s = 0; s < NPAY; s++) {
        double a = 0.0;
        int n = 0;
        for (int q = s - 8; q <= s + 8; q++)
            if (q >= 0 && q < NPAY) { a += R[q]; n++; }
        a /= n;
        G[s] = a < 0.3 ? 0.3 : a;
    }
    for (int s = 0; s < NPAY; s++) {
        double mu[32], P[32];
        int lab[32];
        for (int mm = 0; mm < MM; mm++) {
            lab[mm] = mm ^ (mm >> 1);
            mu[mm] = E[s][mm] / N0[s] * G[s] / (1.0 + G[s]);
            P[mm] = 0.0;
            for (int k = 0; k < NBIT; k++) {
                int t = s * NBIT + k, b = (lab[mm] >> (NBIT - 1 - k)) & 1;
                if (La) P[mm] += b ? -0.5 * La[t] : 0.5 * La[t];
            }
        }
        for (int k = 0; k < NBIT; k++) {
            int t = s * NBIT + k;
            double m0 = -1e300, m1 = -1e300, l0[32], l1[32];
            int n0 = 0, n1 = 0;
            for (int mm = 0; mm < MM; mm++) {
                int b = (lab[mm] >> (NBIT - 1 - k)) & 1;
                double own = La ? (b ? -0.5 * La[t] : 0.5 * La[t]) : 0.0;
                double v = mu[mm] + P[mm] - own;
                if (b) { l1[n1++] = v; if (v > m1) m1 = v; }
                else { l0[n0++] = v; if (v > m0) m0 = v; }
            }
            double s0 = 0.0, s1 = 0.0;
            for (int i = 0; i < n0; i++) s0 += exp(l0[i] - m0);
            for (int i = 0; i < n1; i++) s1 += exp(l1[i] - m1);
            double L = (m0 + log(s0)) - (m1 + log(s1));
            if (!isfinite(L)) L = 0.0;
            if (L > 30) L = 30; else if (L < -30) L = -30;
            out[t] = (float)L;
        }
    }
}

/* ------------------------------------------------------------------- CRC */
static int crc_bits(const int *bits, uint8_t *bytes)
{
    for (int by = 0; by < FB; by++) {
        uint8_t v = 0;
        for (int b = 0; b < 8; b++) v = (uint8_t)((v << 1) | (bits[by * 8 + b] & 1));
        bytes[by] = v;
    }
    uint16_t c = freedv_gen_crc16(bytes, FB - 2);
    return c == (uint16_t)(bytes[FB - 2] << 8 | bytes[FB - 1]);
}

/* ------------------------------------------------------------ captures */
typedef struct {
    mfsk_cplx rb[MAXNPAY * NCAR];
    float llr[NN];
    int pass;
    float ber;
} cap_t;
static cap_t *caps;
static int ncap, ncap_over, g_force_fail;
static const int *g_cw; /* the codeword sent, for the e2e reads' BER */
static int g_reach_e2e, g_reads_e2e, g_stock_fail_e2e;

static int hook(void *user, const void *rb, int nsym, int nc, const float *llr, int n, int pass)
{
    (void)user;
    if (nsym != NPAY || nc != NCAR || n != NN) { fprintf(stderr, "hook geometry %d %d %d\n", nsym, nc, n); exit(1); }
    if (!g_force_fail) {
        /* e2e: only count, and classify the read */
        int e = 0;
        for (int i = 0; i < NN; i++) e += (llr[i] < 0) != g_cw[i];
        if ((float)e / NN < 0.35f) g_reach_e2e = 1;
        g_reads_e2e++;
        if (!pass) g_stock_fail_e2e++;
        return 0;
    }
    if (ncap >= MAXCAP) { ncap_over++; return 1; }
    cap_t *c = &caps[ncap++];
    memcpy(c->rb, rb, sizeof(mfsk_cplx) * (size_t)nsym * nc);
    memcpy(c->llr, llr, sizeof(float) * NN);
    c->pass = pass;
    return 1;
}

/* ----------------------------------------------------------- schedules */
typedef struct { int status; double cpu; long its; int cap; } out_t;
/* A family of schedules: R1..R3 of one loop, or the stock decode, or the
 * modem with the switch on (stock, then the Rayleigh loop, read by read). */
enum { F_STOCK, F_REF, F_IT, F_STIT };
/* the modem loop's metric: the modem's own (Rayleigh), or for phase 2 the
 * steady (Rician, K infinite) one, one with K estimated per read, or a switch
 * between the two by that estimate (mfsk_iter_bench.c, metric_*) */
enum { M_RAYLEIGH, M_STEADY, M_ADAPT, M_SWITCH, M_ADAPT_G, M_SWITCH_G, M_MODEM_K };
typedef struct { const char *name; int kind, keep, metric, iters, base; } fam_t;
#define MAXS 40
static fam_t fams[16];
static int nfam, ns;
static char snames[MAXS][24];

static void add_fam(const char *name, int kind, int keep, int metric, int iters)
{
    fam_t *f = &fams[nfam++];
    f->name = name; f->kind = kind; f->keep = keep; f->metric = metric; f->iters = iters; f->base = ns;
    if (kind == F_STOCK) snprintf(snames[ns++], 24, "%s", name);
    else if (kind == F_STIT) snprintf(snames[ns++], 24, "%s", name);
    else for (int R = 1; R <= 3; R++) snprintf(snames[ns++], 24, "%s.R%d", name, R);
}

static int g_phase2;

static void setup_schedules(void)
{
    const char *ref = getenv("MITER_REF");
    const char *p2 = getenv("MITER_PHASE2");
    g_phase2 = p2 && p2[0] >= '1' && p2[0] <= '3';
    nfam = ns = 0;
    add_fam("ms50k.R1", F_STOCK, 0, 0, 50);
    if (!ref || ref[0] != '0') {
        add_fam("rlsp25k", F_REF, 1, 0, 25);
        add_fam("rlsp25r", F_REF, 0, 0, 25);
    }
    add_fam("it25", F_IT, 0, M_RAYLEIGH, MFSK_ITER_ITERS);
    add_fam("st+it25.R3", F_STIT, 0, M_RAYLEIGH, MFSK_ITER_ITERS);
    if (g_phase2) {
        add_fam("lm25", F_IT, 0, M_STEADY, 25);
        if (p2[0] != '3') {   /* 3: only the steady and the global-K metric */
            add_fam("lm50", F_IT, 0, M_STEADY, 50);
            add_fam("ad25", F_IT, 0, M_ADAPT, 25);
        }
        add_fam("ag25", F_IT, 0, M_ADAPT_G, 25);
#ifdef MFSK_LOGMAP_RICIAN_K
        /* with docs/mfsk-iterative-results/phase2_k_metric.diff applied */
        add_fam("ia25", F_IT, 0, M_MODEM_K, 25);
        add_fam("st+ia25.R3", F_STIT, 0, M_MODEM_K, MFSK_ITER_ITERS);
#endif
        if (p2[0] == '2') {   /* the two-way switches, too (exploration) */
            add_fam("sw25", F_IT, 0, M_SWITCH, 25);
            add_fam("sg25", F_IT, 0, M_SWITCH_G, 25);
        }
    }
}

/* the bench's loop on one read: pass round (0 none), correct, cpu per round */
static int ref_family(const cap_t *c, int keep, int rneed, const uint8_t *truth, int *correct, double cpu[3],
                      int its[3])
{
    static float Ls[NN], Lc[NN], La_s[NN];
    static double total[NN];
    for (int r = 1; r <= rneed; r++) {
        double t0 = now_cpu();
        if (r == 1) ref_demod(c->rb, NULL, Ls);
        else {
            for (int t = 0; t < NN; t++) La_s[t] = (float)(total[ilv[t]] - (double)Lc[ilv[t]]);
            ref_demod(c->rb, La_s, Ls);
        }
        for (int t = 0; t < NN; t++) Lc[ilv[t]] = Ls[t];
        int it;
        ref_decode(Lc, r > 1 && keep, MFSK_ITER_ITERS, total, &it);
        int bits[MFSK_LDPC_MAXK];
        for (int j = 0; j < K; j++) bits[j] = total[j] < 0;
        uint8_t bytes[MFSK_LDPC_MAXK / 8 + 2];
        int pass = crc_bits(bits, bytes);
        cpu[r - 1] = now_cpu() - t0;
        its[r - 1] = it;
        if (pass) { *correct = !memcmp(bytes, truth, (size_t)FB); return r; }
    }
    return 0;
}

/* the modem's loop on one read */
typedef struct { const uint8_t *truth; int correct, checks; } chk_t;
static int it_check(void *user, const int *info)
{
    chk_t *k = (chk_t *)user;
    uint8_t bytes[MFSK_LDPC_MAXK / 8 + 2];
    k->checks++;
    int pass = crc_bits(info, bytes);
    if (pass) k->correct = !memcmp(bytes, k->truth, (size_t)FB);
    return pass;
}
static mfsk_iter_t *g_it, *g_itk;
static void metric_write(const mfsk_cplx *rb, int metric, float *mu);

static int it_loop(const cap_t *c, int metric, int iters, int rounds, chk_t *k)
{
    if (metric == M_RAYLEIGH)
        return mfsk_iter_decode(g_it, c->rb, NULL, rounds, iters, it_check, k, NULL);
    if (metric == M_MODEM_K)
        return g_itk ? mfsk_iter_decode(g_itk, c->rb, NULL, rounds, iters, it_check, k, NULL) : 0;
    mfsk_logmap_prepare(mfsk_iter_demapper(g_it), c->rb);
    metric_write(c->rb, metric, mfsk_logmap_metrics(mfsk_iter_demapper(g_it)));
    return mfsk_iter_run(g_it, NULL, rounds, iters, it_check, k, NULL);
}

/* Every schedule on the reads in order (lazily: a family runs on a read only
 * as many rounds as an undecided schedule of it still needs, as bicm_bench). */
static void eval_frame(cap_t *cs, int nc, const uint8_t *truth, out_t *out)
{
    for (int s = 0; s < ns; s++) { out[s].status = 0; out[s].cpu = 0; out[s].its = 0; out[s].cap = -1; }
    /* stock: the receiver's verdict, the frame it would deliver checked */
    double st_cpu[MAXCAP] = {0};
    int st_status[MAXCAP] = {0};
    for (int c = 0; c < nc; c++) {
        double t0 = now_cpu();
        int bits[MFSK_LDPC_MAXK];
        mfsk_ldpc_decode(C, cs[c].llr, bits, 50);
        uint8_t by[MFSK_LDPC_MAXK / 8 + 2];
        int pass = crc_bits(bits, by);
        st_cpu[c] = now_cpu() - t0;
        if (pass != cs[c].pass) { fprintf(stderr, "stock verdict mismatch\n"); exit(1); }
        st_status[c] = pass ? (memcmp(by, truth, (size_t)FB) ? 2 : 1) : 0;
    }
    for (int fi = 0; fi < nfam; fi++) {
        const fam_t *f = &fams[fi];
        if (f->kind == F_STOCK) {
            for (int c = 0; c < nc; c++) {
                out[f->base].cpu += st_cpu[c];
                if (st_status[c]) { out[f->base].status = st_status[c]; out[f->base].cap = c; break; }
            }
            continue;
        }
        for (int c = 0; c < nc; c++) {
            if (f->kind == F_STIT) {
                out_t *o = &out[f->base];
                o->cpu += st_cpu[c];
                if (st_status[c]) { o->status = st_status[c]; o->cap = c; break; }
                chk_t k = {truth, 0, 0};
                double t0 = now_cpu();
                int pr = it_loop(&cs[c], f->metric, f->iters, MFSK_ITER_ROUNDS, &k);
                o->cpu += now_cpu() - t0;
                o->its += pr ? pr : MFSK_ITER_ROUNDS;
                if (pr) { o->status = k.correct ? 1 : 2; o->cap = c; break; }
                continue;
            }
            int rneed = 0;
            for (int R = 1; R <= 3; R++) if (out[f->base + R - 1].cap < 0) rneed = R;
            if (!rneed) break;
            double cpu[3] = {0, 0, 0};
            int its[3] = {0, 0, 0}, correct = 0, pr;
            if (f->kind == F_REF) {
                pr = ref_family(&cs[c], f->keep, rneed, truth, &correct, cpu, its);
            } else {
                chk_t k = {truth, 0, 0};
                double t0 = now_cpu();
                pr = it_loop(&cs[c], f->metric, f->iters, rneed, &k);
                double t = now_cpu() - t0;
                int rounds = pr ? pr : rneed;
                /* one timer per call: its CPU shared evenly by the rounds run */
                for (int r = 0; r < rounds; r++) { cpu[r] = t / rounds; its[r] = 1; }
                correct = k.correct;
            }
            for (int R = 1; R <= 3; R++) {
                out_t *o = &out[f->base + R - 1];
                if (o->cap >= 0) continue;
                int upto = (pr && pr <= R) ? pr : R;
                for (int r = 0; r < upto; r++) { o->cpu += cpu[r]; o->its += its[r]; }
                if (pr && pr <= R) { o->status = correct ? 1 : 2; o->cap = c; }
            }
        }
    }
}

/* ------------------------------------------- phase 2: other tone metrics */

/* log I0(x), the bench's polynomial (Abramowitz and Stegun 9.8.1-2) */
static double log_i0(double x)
{
    if (x < 3.75) {
        double t = x / 3.75;
        t *= t;
        return log(1.0 + t * (3.5156229 + t * (3.0899424 + t * (1.2067492 + t * (0.2659732 + t * (0.0360768 + t * 0.0045813))))));
    }
    double t = 3.75 / x;
    return x - 0.5 * log(x) +
           log(0.39894228 + t * (0.01328592 + t * (0.00225319 + t * (-0.00157565 + t * (0.00916281 + t * (-0.02057706 + t * (0.02635537 + t * (-0.01647633 + t * 0.00392377))))))));
}

static double g_last_k; /* the last read's K estimate (adaptive metrics) */

/* Tone metrics of a read under a Rician tone of mean SNR g and K-factor K
 * (the LOS power over the diffuse): the log-likelihood ratio of "this bin
 * carries the tone", e the bin's energy over N0, s2 = g K/(K+1) the LOS
 * power and v = 1 + g/(K+1) the diffuse power plus the noise:
 *     e (1 - 1/v) + log I0(2 sqrt(e s2) / v)
 * (constant terms dropped).  K = 0 is the Rayleigh metric e g/(1+g), K
 * infinite the steady one log I0(2 sqrt(g e)) (the bench's lm).  g as the
 * modem estimates it (mean over +-8 symbols of the strongest bin over N0,
 * less 1, floored at 0.3).
 *
 * K per read, by the method of moments on the strongest bin's energy over
 * N0, each symbol's normalised by its own 1 + g so that the slow change of
 * g the window follows does not count as fading: for a Rician tone the
 * energy has mean 1 + g and variance (1 + d)(1 + 2g - d), d = g/(K+1) the
 * diffuse power, so from the variance v (in units of (1 + g)^2, times the
 * read's mean (1 + g)^2) d = (1 + g) - sqrt((1 + g)^2 - v) - 1, clamped to
 * [0, g].  The strongest bin is not always the tone sent (in a fade it is a
 * noise peak): this cuts the low tail and reads a fading channel a little
 * steadier than it is. */
static void metric_write(const mfsk_cplx *rb, int metric, float *mu)
{
    static double E[MAXNPAY][32], R[MAXNPAY], G[MAXNPAY];
    for (int s = 0; s < NPAY; s++) {
        double Er[32], sum = 0.0, emax = 0.0;
        int n = 0;
        for (int mm = 0; mm < MM; mm++) {
            mfsk_cplx v = rb[s * NCAR + stream_off + mm];
            double e = v.re * v.re + v.im * v.im;
            if (!isfinite(e)) { Er[mm] = 0.0; continue; }
            Er[mm] = e; sum += e; n++;
            if (e > emax) emax = e;
        }
        double nv = n > 1 ? (sum - emax) / (n - 1) : 1e-30;
        if (nv < 1e-30) nv = 1e-30;
        int hop = (s * gm.tone_hop_step) % MM;
        for (int mm = 0; mm < MM; mm++) E[s][mm] = Er[(mm + hop) % MM] / nv;
        R[s] = emax / nv - 1.0;
    }
    double zs = 0.0, zz = 0.0, gs = 0.0, es = 0.0, ee = 0.0;
    for (int s = 0; s < NPAY; s++) {
        double a = 0.0;
        int n = 0;
        for (int q = s - MFSK_LOGMAP_GWIN; q <= s + MFSK_LOGMAP_GWIN; q++)
            if (q >= 0 && q < NPAY) { a += R[q]; n++; }
        a /= n;
        G[s] = a < MFSK_LOGMAP_GMIN ? MFSK_LOGMAP_GMIN : a;
        double z = (R[s] + 1.0) / (1.0 + G[s]);
        zs += z; zz += z * z; gs += G[s];
        es += R[s] + 1.0; ee += (R[s] + 1.0) * (R[s] + 1.0);
    }
    double gbar = gs / NPAY, mz = zs / NPAY, vz = zz / NPAY - mz * mz;
    if (metric == M_ADAPT_G || metric == M_SWITCH_G) {
        /* the global moments: the read's slow fading counts too */
        double me = es / NPAY, ve = ee / NPAY - me * me;
        gbar = me - 1.0 < MFSK_LOGMAP_GMIN ? MFSK_LOGMAP_GMIN : me - 1.0;
        mz = 1.0;
        vz = ve / (me * me);
        metric = metric == M_ADAPT_G ? M_ADAPT : M_SWITCH;
    }
    double kf = 1e9;
    if (metric == M_ADAPT || metric == M_SWITCH) {
        double m = 1.0 + gbar, v = vz * m * m, disc = m * m - v;
        double d = disc <= 0.0 ? gbar : m - sqrt(disc) - 1.0;
        if (d < 0.0) d = 0.0;
        if (d > gbar) d = gbar;
        kf = d > 1e-9 ? (gbar - d) / d : 1e9;
    }
    g_last_k = kf;
    if (metric == M_SWITCH) kf = kf > 1.0 ? 1e9 : 0.0;
    for (int s = 0; s < NPAY; s++) {
        double g = G[s], s2 = kf >= 1e9 ? g : g * kf / (kf + 1.0), v = kf >= 1e9 ? 1.0 : 1.0 + g / (kf + 1.0);
        for (int mm = 0; mm < MM; mm++) {
            double e = E[s][mm];
            mu[s * MM + mm] = (float)(e * (1.0 - 1.0 / v) + (s2 > 0.0 ? log_i0(2.0 * sqrt(e * s2) / v) : 0.0));
        }
    }
}

/* -------------------------------------------------------------- bursts */

static void setup(void)
{
    const char *m = getenv("MITER_MODE");
    if (m) g_mode = atoi(m);
    void *tx = be->open(g_mode);
    if (!tx) { fprintf(stderr, "mode %d does not open\n", g_mode); exit(2); }
    K = be->bits_per_frame(tx);
    FB = K / 8;
    be->close(tx);
    int M = g_mode == MERCURY_MODE_MFSK_N16 ? 16 : 32;
    mfsk_init(&gm, M, NCAR, 1);
    MM = M;
    NBIT = gm.nBits;
    NPAY = NN / NBIT;
    stream_off = gm.stream_offsets[0];
    mfsk_interleave_init(ilv, NN);
    build_graph();
    g_it = mfsk_iter_new(&gm, C, ilv, NN, NPAY);
    if (!g_it) { fprintf(stderr, "mfsk_iter_new failed\n"); exit(2); }
#ifdef MFSK_LOGMAP_RICIAN_K
    /* the patch makes the K metric the default: it25 stays Rayleigh */
    mfsk_logmap_set_metric(mfsk_iter_demapper(g_it), MFSK_LOGMAP_RAYLEIGH);
    g_itk = mfsk_iter_new(&gm, C, ilv, NN, NPAY);
    if (!g_itk) { fprintf(stderr, "mfsk_iter_new failed\n"); exit(2); }
    mfsk_logmap_set_metric(mfsk_iter_demapper(g_itk), MFSK_LOGMAP_RICIAN_K);
#endif
    setup_schedules();
}

typedef struct {
    int16_t *buf;
    int ntot;
    double snr;
    uint8_t frame[256];
    int info[MFSK_LDPC_MAXK], cw[NN];
} trial_t;

typedef struct {
    void *tx;
    int16_t *pre, *dat, *pst;
    bench_rng rng;
    chanutil_t *ch;
    double x;
} gen_t;

static int gen_open(gen_t *g, const char *chan_name, double x, unsigned long long seed)
{
    int chan = chanutil_preset_from_name(chan_name);
    if (chan < 0) { fprintf(stderr, "bad channel %s\n", chan_name); return -1; }
    g->tx = be->open(g_mode);
    int cap = be->n_tx_samples(g->tx) * 2 + 40000;
    g->pre = calloc((size_t)cap, 2); g->dat = calloc((size_t)cap, 2); g->pst = calloc((size_t)cap, 2);
    bench_rng_seed(&g->rng, seed);
    g->ch = chan != CHAN_AWGN ? chanutil_open(chan, (float)x, (unsigned)(1234u + seed)) : NULL;
    g->x = x;
    return 0;
}

static void gen_close(gen_t *g)
{
    if (g->ch) chanutil_close(g->ch);
    be->close(g->tx);
    free(g->pre); free(g->dat); free(g->pst);
}

/* One trial, exactly as bicm_bench run() draws it. */
static void gen_trial(gen_t *g, trial_t *t)
{
    memset(t->frame, 0, sizeof(t->frame));
    for (int i = 0; i < FB - 2; i++) t->frame[i] = (uint8_t)(bench_rng_uniform(&g->rng) * 256.0);
    uint16_t crc = freedv_gen_crc16(t->frame, FB - 2);
    t->frame[FB - 2] = (uint8_t)(crc >> 8);
    t->frame[FB - 1] = (uint8_t)crc;
    for (int j = 0; j < K; j++) t->info[j] = (t->frame[j >> 3] >> (7 - (j & 7))) & 1;
    mfsk_ldpc_encode(C, t->info, t->cw);
    int np = be->preamble_tx(g->tx, g->pre);
    int nd = be->rawdata_tx(g->tx, g->dat, t->frame);
    int ns = be->postamble_tx(g->tx, g->pst);
    int nb = np + nd + ns;
    int lead = (int)(0.5 * FS) + (int)(bench_rng_uniform(&g->rng) * 4 * 320);
    int ntot = lead + nb + (int)(2.0 * FS);
    double *burst = malloc(sizeof(double) * (size_t)nb);
    for (int i = 0; i < np; i++) burst[i] = g->pre[i];
    for (int i = 0; i < nd; i++) burst[np + i] = g->dat[i];
    for (int i = 0; i < ns; i++) burst[np + nd + i] = g->pst[i];
    double pk = 0, ps = 0;
    for (int i = 0; i < nb; i++) { if (fabs(burst[i]) > pk) pk = fabs(burst[i]); ps += burst[i] * burst[i]; }
    double gn = PEAK / pk;
    ps = ps / nb * gn * gn;
    t->buf = malloc(sizeof(int16_t) * (size_t)ntot);
    t->ntot = ntot;
    t->snr = g->x;
    if (g->ch) {
        for (int i = 0; i < ntot; i++) {
            int bi = i - lead;
            t->buf[i] = (bi >= 0 && bi < nb) ? (int16_t)lrint(burst[bi] * gn) : 0;
        }
        float m = 0;
        chanutil_run(g->ch, t->buf, ntot, &m);
        t->snr = m + 10.0 * log10((double)(ntot + 257) / (double)nb);
    } else {
        double sigma = sqrt(ps / (pow(10.0, g->x / 10.0) * (3000.0 / (FS / 2.0))));
        for (int i = 0; i < ntot; i++) {
            int bi = i - lead;
            double s = (bi >= 0 && bi < nb) ? burst[bi] * gn : 0.0;
            s += sigma * bench_rng_gauss(&g->rng);
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            t->buf[i] = (int16_t)lrint(s);
        }
    }
    free(burst);
}

/* ---------------------------------------------------------------- reads */
static int run_reads(const char *chan_name, double x, int trials, unsigned long long seed, const char *out_path)
{
    const char *ec = getenv("MITER_CTRL");
    int ctrl_every = ec ? atoi(ec) : 1;
    gen_t g;
    if (gen_open(&g, chan_name, x, seed)) return 1;
    bench_rng rng2;
    bench_rng_seed(&rng2, seed * 7919ULL + 17ULL);
    caps = malloc(sizeof(cap_t) * MAXCAP);
    FILE *fo = fopen(out_path, "w");
    if (!fo) { perror(out_path); return 1; }
    fprintf(fo, "#trial\tsnr\tncap\tnreach\tfirst_reach\tbest_ber\tmodem_ok");
    for (int s = 0; s < ns; s++) fprintf(fo, "\t%s", snames[s]);
    fprintf(fo, "\n");
    long n_noacq = 0, n_reach = 0, n_ctrl = 0, ok[MAXS] = {0}, fa_ctrl[MAXS] = {0}, diff_it = 0, diff_ref = 0;
    double cpu_fail[MAXS] = {0};
    int i_rlk3 = -1, i_rlr3 = -1, i_it3 = -1;
    for (int s = 0; s < ns; s++) {
        if (!strcmp(snames[s], "rlsp25k.R3")) i_rlk3 = s;
        if (!strcmp(snames[s], "rlsp25r.R3")) i_rlr3 = s;
        if (!strcmp(snames[s], "it25.R3")) i_it3 = s;
    }
    long n_fail_all = 0;
    static out_t out[MAXS], outc[MAXS];
    trial_t t;
    for (int tr = 0; tr < trials; tr++) {
        gen_trial(&g, &t);
        void *rx = be->open(g_mode);
        mfsk_be_set_iterative(rx, 0);
        mfsk_be_set_read_hook(rx, hook, NULL);
        g_force_fail = 1;
        ncap = 0; ncap_over = 0;
        int nin = be->nin(rx);
        uint8_t ob[256];
        for (int off = 0; off + nin <= t.ntot; off += nin) be->rawdata_rx(rx, ob, t.buf + off);
        be->close(rx);
        free(t.buf);
        int nreach = 0, first_reach = -1, modem_ok = 0;
        float best_ber = 1.0f;
        for (int c = 0; c < ncap; c++) {
            int e = 0;
            for (int i = 0; i < NN; i++) e += (caps[c].llr[i] < 0) != t.cw[i];
            caps[c].ber = (float)e / NN;
            if (caps[c].ber < best_ber) best_ber = caps[c].ber;
            if (caps[c].ber < 0.35f) { nreach++; if (first_reach < 0) first_reach = c; }
        }
        if (!ncap) {
            n_noacq++;
            fprintf(fo, "%d\t%.3f\t0\t0\t-1\t1\t0", tr, t.snr);
            for (int s = 0; s < ns; s++) fprintf(fo, "\t-");
            fprintf(fo, "\n");
            fflush(fo);
            continue;
        }
        eval_frame(caps, ncap, t.frame, out);
        modem_ok = out[0].status;
        if (nreach) {
            n_reach++;
            int any = 0;
            for (int s = 0; s < ns; s++) { if (out[s].status == 1) { ok[s]++; any = 1; } }
            if (!any) { n_fail_all++; for (int s = 0; s < ns; s++) cpu_fail[s] += out[s].cpu; }
            if (i_rlr3 >= 0 && (out[i_it3].status == 1) != (out[i_rlr3].status == 1)) diff_it++;
            if (i_rlr3 >= 0 && (out[i_rlk3].status == 1) != (out[i_rlr3].status == 1)) diff_ref++;
        }
        fprintf(fo, "%d\t%.3f\t%d\t%d\t%d\t%.4f\t%d", tr, t.snr, ncap, nreach, first_reach, best_ber, modem_ok);
        for (int s = 0; s < ns; s++) fprintf(fo, "\t%d:%.0f:%ld:%d:-1", out[s].status, out[s].cpu * 1e6, out[s].its, out[s].cap);

        fprintf(fo, "\n");
        if (g_phase2) {
            /* the K the adaptive metrics find on the burst's first read of it */
            static float mu[MAXNPAY * 32];
            const mfsk_cplx *rb = caps[first_reach >= 0 ? first_reach : 0].rb;
            metric_write(rb, M_ADAPT, mu);
            double kl = g_last_k;
            metric_write(rb, M_ADAPT_G, mu);
            fprintf(fo, "#K\t%d\t%.4g\t%.4g\n", tr, kl, g_last_k);
        }
        if (nreach && ctrl_every > 0 && n_reach % ctrl_every == 0) {
            int bc = 0;
            for (int c = 1; c < ncap; c++) if (caps[c].ber < caps[bc].ber) bc = c;
            static cap_t cc;
            int perm[MAXNPAY];
            for (int s = 0; s < NPAY; s++) perm[s] = s;
            for (int s = NPAY - 1; s > 0; s--) {
                int j = (int)(bench_rng_uniform(&rng2) * (s + 1));
                int tmp = perm[s]; perm[s] = perm[j]; perm[j] = tmp;
            }
            for (int s = 0; s < NPAY; s++) memcpy(&cc.rb[s * NCAR], &caps[bc].rb[perm[s] * NCAR], sizeof(mfsk_cplx) * NCAR);
            mfsk_demod(&gm, cc.rb, NN, cc.llr);
            {
                float tmp[NN];
                for (int i = 0; i < NN; i++) tmp[ilv[i]] = cc.llr[i];
                memcpy(cc.llr, tmp, sizeof(tmp));
            }
            int bits[MFSK_LDPC_MAXK];
            mfsk_ldpc_decode(C, cc.llr, bits, 50);
            uint8_t by[MFSK_LDPC_MAXK / 8 + 2];
            cc.pass = crc_bits(bits, by);
            eval_frame(&cc, 1, t.frame, outc);
            n_ctrl++;
            for (int s = 0; s < ns; s++) if (outc[s].status == 1 || outc[s].status == 2) fa_ctrl[s]++;
            fprintf(fo, "#C\t%d", tr);
            for (int s = 0; s < ns; s++) fprintf(fo, "\t%d", outc[s].status);
            fprintf(fo, "\n");
        }
        fflush(fo);
    }
    fclose(fo);
    printf("chan %s x %.2f seed %llu mode %d trials %d | no reads %ld, reached %ld, controls %ld, reads over cap %d; "
           "it25.R3 vs rlsp25r.R3 differ on %ld reached frames, rlsp25k.R3 vs rlsp25r.R3 on %ld\n",
           chan_name, x, seed, g_mode, trials, n_noacq, n_reach, n_ctrl, ncap_over, diff_it, diff_ref);
    for (int s = 0; s < ns; s++)
        printf("  %-12s ok %4ld/%ld (%.1f%%)  ctrl passes %ld/%ld  cpu on frames failing all %.2f ms\n", snames[s], ok[s],
               n_reach, n_reach ? 100.0 * ok[s] / n_reach : 0.0, fa_ctrl[s], n_ctrl,
               n_fail_all ? 1e3 * cpu_fail[s] / n_fail_all : 0.0);
    gen_close(&g);
    free(caps);
    return 0;
}

/* ----------------------------------------------------------------- e2e */
typedef struct { int ok, reads, loops, path, reach; double cpu, maxcall, maxwall; } rx_res_t;

static void run_rx(const trial_t *t, int on, rx_res_t *r)
{
    void *rx = be->open(g_mode);
    mfsk_be_set_iterative(rx, on);
    mfsk_be_set_read_hook(rx, hook, NULL);
    g_force_fail = 0;
    g_cw = t->cw;
    g_reach_e2e = g_reads_e2e = g_stock_fail_e2e = 0;
    memset(r, 0, sizeof(*r));
    int nin = be->nin(rx);
    uint8_t ob[256];
    for (int off = 0; off + nin <= t->ntot; off += nin) {
        double w0 = now_wall(), c0 = now_cpu();
        int n = be->rawdata_rx(rx, ob, t->buf + off);
        double c = now_cpu() - c0, w = now_wall() - w0;
        r->cpu += c;
        if (c > r->maxcall) r->maxcall = c;
        if (w > r->maxwall) r->maxwall = w;
        if (n > 0 && !r->ok) {
            r->ok = memcmp(ob, t->frame, (size_t)FB) ? 2 : 1;
            r->path = mfsk_be_rx_decode_path(rx);
        }
    }
    r->reads = g_reads_e2e;
    r->loops = on ? g_stock_fail_e2e : 0;
    r->reach = g_reach_e2e;
    be->close(rx);
}

static int run_e2e(const char *chan_name, double x, int trials, unsigned long long seed, const char *out_path)
{
    gen_t g;
    if (gen_open(&g, chan_name, x, seed)) return 1;
    FILE *fo = fopen(out_path, "w");
    if (!fo) { perror(out_path); return 1; }
    fprintf(fo, "#trial\tsnr\treach\toff_ok\ton_ok\ton_path\toff_reads\ton_reads\ton_loops\toff_cpu_us\ton_cpu_us\t"
                "off_maxcall_us\ton_maxcall_us\ton_maxwall_us\n");
    long d0 = 0, d1 = 0, gained = 0, lost = 0, wrong = 0, reach = 0;
    double c0 = 0, c1 = 0, worst = 0;
    trial_t t;
    for (int tr = 0; tr < trials; tr++) {
        gen_trial(&g, &t);
        rx_res_t a, b;
        run_rx(&t, 0, &a);
        run_rx(&t, 1, &b);
        free(t.buf);
        d0 += a.ok == 1; d1 += b.ok == 1;
        gained += a.ok != 1 && b.ok == 1;
        lost += a.ok == 1 && b.ok != 1;
        wrong += (a.ok == 2) + (b.ok == 2);
        reach += a.reach;
        c0 += a.cpu; c1 += b.cpu;
        if (b.maxcall > worst) worst = b.maxcall;
        fprintf(fo, "%d\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\n", tr, t.snr, a.reach, a.ok, b.ok,
                b.path, a.reads, b.reads, b.loops, a.cpu * 1e6, b.cpu * 1e6, a.maxcall * 1e6, b.maxcall * 1e6,
                b.maxwall * 1e6);
        fflush(fo);
    }
    fclose(fo);
    printf("e2e chan %s x %.2f seed %llu mode %d trials %d: reached %ld, delivered off %ld on %ld (gained %ld lost %ld), "
           "wrong frames %ld; receiver CPU per trial off %.1f ms on %.1f ms, longest call on %.1f ms\n",
           chan_name, x, seed, g_mode, trials, reach, d0, d1, gained, lost, wrong, 1e3 * c0 / trials, 1e3 * c1 / trials,
           1e3 * worst);
    gen_close(&g);
    return 0;
}

/* --------------------------------------------------------------- noise */
static int run_noise(double seconds, unsigned long long seed)
{
    bench_rng rng;
    bench_rng_seed(&rng, seed);
    /* the level a -12 dB SNR3k floor burst at peak 4000 meets */
    gen_t g;
    if (gen_open(&g, "awgn", -12.0, seed)) return 1;
    trial_t t;
    gen_trial(&g, &t);
    free(t.buf);
    long n = (long)(seconds * FS);
    double sigma = 0;
    {
        /* sigma from a burst's power, as gen_trial computes it */
        int np = be->preamble_tx(g.tx, g.pre), nd = be->rawdata_tx(g.tx, g.dat, t.frame), ns = be->postamble_tx(g.tx, g.pst);
        double pk = 0, ps = 0;
        for (int i = 0; i < np + nd + ns; i++) {
            double v = i < np ? g.pre[i] : i < np + nd ? g.dat[i - np] : g.pst[i - np - nd];
            if (fabs(v) > pk) pk = fabs(v);
            ps += v * v;
        }
        double gn = PEAK / pk;
        ps = ps / (np + nd + ns) * gn * gn;
        sigma = sqrt(ps / (pow(10.0, -12.0 / 10.0) * (3000.0 / (FS / 2.0))));
    }
    int16_t *buf = malloc(sizeof(int16_t) * (size_t)n);
    for (long i = 0; i < n; i++) {
        double s = sigma * bench_rng_gauss(&rng);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        buf[i] = (int16_t)lrint(s);
    }
    static int zero_cw[NN];
    t.ntot = (int)n;
    t.buf = buf;
    memset(t.frame, 0xA5, sizeof(t.frame));
    memcpy(t.cw, zero_cw, sizeof(zero_cw));
    for (int on = 0; on <= 1; on++) {
        rx_res_t r;
        run_rx(&t, on, &r);
        printf("noise %.0f s seed %llu mode %d loop %s: reads %d, loop runs %d, frames %d, receiver CPU %.3f s "
               "(%.2f %% of real time), longest call %.1f ms\n",
               seconds, seed, g_mode, on ? "on" : "off", r.reads, r.loops, r.ok, r.cpu, 100.0 * r.cpu / seconds,
               1e3 * r.maxcall);
    }
    free(buf);
    gen_close(&g);
    return 0;
}

int main(int argc, char **argv)
{
    setup();
    if (argc == 7 && !strcmp(argv[1], "reads"))
        return run_reads(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), argv[6]);
    if (argc == 7 && !strcmp(argv[1], "e2e"))
        return run_e2e(argv[2], atof(argv[3]), atoi(argv[4]), strtoull(argv[5], NULL, 10), argv[6]);
    if (argc == 4 && !strcmp(argv[1], "noise"))
        return run_noise(atof(argv[2]), strtoull(argv[3], NULL, 10));
    fprintf(stderr, "usage: %s reads|e2e CHAN X TRIALS SEED OUT.tsv | noise SECONDS SEED\n", argv[0]);
    return 2;
}
