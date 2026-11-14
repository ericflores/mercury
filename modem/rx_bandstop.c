/* rx_bandstop -- band-stop for a narrow keyed foreign signal.  See
 * rx_bandstop.h.
 *
 * Detection, on the audio as captured (never on the cut output, where a
 * removed signal could not be seen to still be there):
 *
 *  - a Hann-windowed 1024-point spectrum every 64 ms, its power summed in 38
 *    bands of 62.5 Hz (8 bins; the carrier spacing of the wide modes) over
 *    312.5 to 2687.5 Hz;
 *  - detection: for each window of 4 adjacent bands the strongest band's
 *    power per spectrum, and of that its LOWER QUARTILE over the ring.  The
 *    peer's bursts leave gaps, and inside a gap only noise and other
 *    people's signals are there, so a window's quiet moments are what is in
 *    it when the peer is not.  Windows, not single bands: a keyed 2-FSK
 *    signal sits in one tone band or the other at any moment, so each band
 *    is on about half the time and its lower quartile is noise (measured: an
 *    FT8-like signal found after 10 s and in one band of two, an RTTY-like
 *    one as two stretches); a window spanning both tones is always on;
 *  - the reference is the LOWER QUARTILE of that statistic over the windows
 *    (the written design had the median).  A flat wide signal cannot make a
 *    stretch of itself: it lifts every band it covers together and the
 *    stretch it would make is wider than 8 bands, which is refused.  Frequency-
 *    selective fading of two paths gives peaks of at most about 6 dB over a
 *    flat signal, so a window 10 dB over the reference is out of its reach.
 *    The median was not robust to a wide signal that covers about half of the
 *    38 bands (the 16-band MFSK floor, with skirts): the reference then sat
 *    inside the signal, its bands flickered across the threshold from one
 *    evaluation to the next, and 2 of 8 seeds of a 2-minute back-to-back
 *    train engaged a 7-band stretch; with the lower quartile 0 of 16.  Narrow
 *    Mercury modes are not flat, so they are kept out another way: spectra
 *    that arrive while one is in sync are not counted at all (own_narrow);
 *  - localisation: inside the contiguous run of windows found, the bands one
 *    by one whose UPPER quartile stands 10 dB over the median band's upper
 *    quartile (a keyed band is on half the time or more), grown outwards for
 *    as long as bands stay on.  1 to 8 bands is a stretch; wider is refused
 *    (the cut would not pay, and the 13-band MFSK floor lit only its middle
 *    windows).  What is cut is the bands within 20 dB of the peak band;
 *  - a stretch engages after 6 consecutive evaluations (3 s of accepted
 *    audio, evaluated from 32 spectra on) as a candidate and is released
 *    after 20 (10 s) without it.  Never more than two engaged, never more
 *    than a third of 300 to 2700 Hz cut in all (margins included).
 *
 * Cut: a 401-tap Hamming-windowed sinc, delta minus band-pass, over the
 * stretch plus one band (62.5 Hz) each side, the same construction as the
 * bench's `bs` probe.  The detector's evaluations and the filter's switching
 * are separate on purpose: the filter changes only when the caller says no
 * burst is in progress (the payload decoder is not in sync), because
 * switching between filtered and unfiltered audio moves it by the group
 * delay.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "rx_bandstop.h"
#include "rx_notch.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RX_BS_ON_DB      10.0f   /* band over the reference to be a candidate  */
#define RX_BS_CUT_REL_DB 20.0f   /* cut only bands this close to the peak band */
#define RX_BS_REF_DIV    4       /* the reference is the lower quartile over the bands */
#define RX_BS_BAND_HZ    62.5
#define RX_BS_F0_HZ      312.5
#define RX_BS_BINS       8       /* bins per band                              */
#define RX_BS_BIN0       40      /* first bin of band 0: 312.5 Hz              */
#define RX_BS_WINDOW     4       /* bands a detection window spans: 250 Hz     */
#define RX_BS_MIN_WIDTH  1
#define RX_BS_MAX_WIDTH  8
#define RX_BS_ENGAGE     6       /* consecutive evaluations: 3 s               */
#define RX_BS_RELEASE    20      /* consecutive evaluations without: 10 s      */
#define RX_BS_FOLLOW     2       /* a stretch that moves this many bands is the same */
#define RX_BS_MIN_SPECTRA 32     /* accepted spectra before the first evaluation */
#define RX_BS_CUT_MAX_HZ 800.0   /* a third of 300 to 2700 Hz                  */
#define RX_BS_MARGIN_HZ  62.5

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define HALF (RX_BANDSTOP_TAPS / 2)

void rx_bandstop_init(rx_bandstop_t *b, bool on, int fs)
{
    memset(b, 0, sizeof(*b));
    b->on = on;
    b->fs = fs > 0 ? fs : 8000;
    for (int i = 0; i < RX_BANDSTOP_NFFT; i++)
        b->win[i] = 0.5f - 0.5f * (float)cos(2.0 * M_PI * i / RX_BANDSTOP_NFFT);
}

static double band_lo_hz(int band) { return RX_BS_F0_HZ + RX_BS_BAND_HZ * band; }

/* ---- the merged ranges of the engaged stretches, margins included ---- */

static void target_from(const rx_bandstop_t *b, const rx_bandstop_track_t *extra, rx_bandstop_cfg_t *c, double *total)
{
    double f1[RX_BANDSTOP_TRACKS], f2[RX_BANDSTOP_TRACKS];
    int n = 0;
    for (int i = 0; i < RX_BANDSTOP_TRACKS; i++) {
        const rx_bandstop_track_t *t = &b->trk[i];
        if (!(t->used && t->engaged) && t != extra) continue;
        f1[n] = band_lo_hz(t->lo) - RX_BS_MARGIN_HZ;
        f2[n] = band_lo_hz(t->hi + 1) + RX_BS_MARGIN_HZ;
        n++;
    }
    /* sort by the low edge (n is tiny) */
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && f1[j] < f1[j - 1]; j--) {
            double t1 = f1[j], t2 = f2[j];
            f1[j] = f1[j - 1]; f2[j] = f2[j - 1];
            f1[j - 1] = t1; f2[j - 1] = t2;
        }
    memset(c, 0, sizeof(*c));
    double tot = 0.0;
    for (int i = 0; i < n; i++) {
        if (c->n > 0 && f1[i] <= c->f2[c->n - 1]) {      /* overlapping or adjacent: merge */
            if (f2[i] > c->f2[c->n - 1]) c->f2[c->n - 1] = f2[i];
        } else if (c->n < RX_BANDSTOP_MAX) {
            c->f1[c->n] = f1[i];
            c->f2[c->n] = f2[i];
            c->n++;
        } else {
            tot += 1e9;                                  /* more ranges than the filter holds */
        }
    }
    for (int i = 0; i < c->n; i++) tot += c->f2[i] - c->f1[i];
    if (total) *total = tot;
}

static bool cfg_equal(const rx_bandstop_cfg_t *a, const rx_bandstop_cfg_t *c)
{
    if (a->n != c->n) return false;
    for (int i = 0; i < a->n; i++)
        if (a->f1[i] != c->f1[i] || a->f2[i] != c->f2[i]) return false;
    return true;
}

/* ---- detector ---- */

static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* Sorted copy of the last n values; the lower and upper quartile. */
static void quartiles(const float *v, int n, float *lq, float *uq)
{
    float s[RX_BANDSTOP_RING];
    memcpy(s, v, sizeof(float) * (size_t)n);
    /* insertion sort: n <= 160 and the data is noisy, not adversarial */
    for (int i = 1; i < n; i++) {
        float x = s[i];
        int j = i;
        for (; j > 0 && s[j - 1] > x; j--) s[j] = s[j - 1];
        s[j] = x;
    }
    *lq = s[n / 4];
    *uq = s[(3 * n) / 4];
}

/* The reference level: a low percentile of the bands' statistic, RX_BS_REF_DIV
 * as in n / RX_BS_REF_DIV (2 is the median). */
static float reference_of(const float *v, int n)
{
    float s[RX_BANDSTOP_NBANDS];
    memcpy(s, v, sizeof(float) * (size_t)n);
    qsort(s, (size_t)n, sizeof(float), cmp_float);
    return s[n / RX_BS_REF_DIV];
}

static void track_remove(rx_bandstop_t *b, rx_bandstop_track_t *t)
{
    if (t->engaged) {
        b->released++;
        b->changed++;
    }
    memset(t, 0, sizeof(*t));
}

static void evaluate(rx_bandstop_t *b)
{
    int n = b->wcount < RX_BANDSTOP_RING ? b->wcount : RX_BANDSTOP_RING;
    const int nw = RX_BANDSTOP_NBANDS - RX_BS_WINDOW + 1;
    float lq[RX_BANDSTOP_NBANDS], uq[RX_BANDSTOP_NBANDS], wl[RX_BANDSTOP_NBANDS], dummy;
    float v[RX_BANDSTOP_RING];

    /* Detection: windows of RX_BS_WINDOW bands, each spectrum's power in a
     * window being its strongest band.  A keyed 2-FSK signal sits in one tone
     * band or the other at any moment, so its bands taken one by one are on
     * only about half the time and their lower quartile is noise (measured:
     * an FT8-like signal on 1200 Hz was found after 10 s and in one of its two
     * bands, an RTTY-like one as two separate stretches); a window that spans
     * both tones is on all the time.  The reference is the median over the
     * windows of the same statistic, so a flat signal cancels as it did. */
    for (int w = 0; w < nw; w++) {
        for (int i = 0; i < n; i++) {
            float m = 0.0f;
            for (int j = 0; j < RX_BS_WINDOW; j++)
                if (b->pw[w + j][i] > m) m = b->pw[w + j][i];
            v[i] = m;
        }
        quartiles(v, n, &wl[w], &dummy);
    }
    float ref = reference_of(wl, nw);
    float thr = ref * powf(10.0f, RX_BS_ON_DB / 10.0f);

    /* Localisation: inside what was found, the bands that are on for half the
     * time or more (their upper quartile over the same reference as above,
     * taken on the bands one by one).  A steady carrier is then one band, not
     * the four windows it lit. */
    for (int k = 0; k < RX_BANDSTOP_NBANDS; k++) quartiles(b->pw[k], n, &lq[k], &uq[k]);
    float refu = reference_of(uq, RX_BANDSTOP_NBANDS);
    float thru = refu * powf(10.0f, RX_BS_ON_DB / 10.0f);

    int clo[RX_BANDSTOP_NBANDS], chi[RX_BANDSTOP_NBANDS], nc = 0;
    for (int w = 0; w < nw;) {
        if (!(ref > 0.0f && wl[w] > thr)) { w++; continue; }
        int e = w;
        while (e + 1 < nw && ref > 0.0f && wl[e + 1] > thr) e++;
        int lo = -1, hi = -1;
        for (int k = w; k <= e + RX_BS_WINDOW - 1; k++)
            if (uq[k] > thru) { if (lo < 0) lo = k; hi = k; }
        /* ...and out from there for as long as the bands stay on: a signal
         * wider than the limit is not a narrow one whose middle was found
         * (the MFSK floor, 13 bands, lit only its 7 middle windows once) */
        if (lo >= 0) {
            /* a band that dips between two that are on is bridged: the floor's
             * extent flickered between 15 bands and 7 from one evaluation to
             * the next, and 5 of the 7-band ones in a row engaged it */
            for (;;) {
                if (lo > 0 && uq[lo - 1] > thru) lo--;
                else if (lo > 1 && uq[lo - 2] > thru) lo -= 2;
                else break;
            }
            for (;;) {
                if (hi < RX_BANDSTOP_NBANDS - 1 && uq[hi + 1] > thru) hi++;
                else if (hi < RX_BANDSTOP_NBANDS - 2 && uq[hi + 2] > thru) hi += 2;
                else break;
            }
        }
        if (lo >= 0 && hi - lo + 1 >= RX_BS_MIN_WIDTH && hi - lo + 1 <= RX_BS_MAX_WIDTH) {
            /* What is cut is narrower than what was found when the signal is
             * strong: only the bands within RX_BS_CUT_REL_DB of its peak band.
             * The skirts of a keyed signal 20 dB over the burst reach 8 bands at
             * the 10 dB threshold, and a 625 Hz cut costs more than the skirt
             * does (DATAC1 at +5 dB, RTTY-like 20 dB over the burst: 1500 Hz,
             * cut at 10 dB 2 of 20 delivered, within 15 dB 18, 20 dB 18, 25 dB
             * 16, 30 dB 2) */
            float pk = 0.0f;
            for (int k = lo; k <= hi; k++) if (uq[k] > pk) pk = uq[k];
            float tl = pk * powf(10.0f, -RX_BS_CUT_REL_DB / 10.0f);
            if (tl < thru) tl = thru;
            while (uq[lo] <= tl) lo++;
            while (uq[hi] <= tl) hi--;
            clo[nc] = lo;
            chi[nc] = hi;
            nc++;
        }
        w = e + 1;
    }

    for (int i = 0; i < RX_BANDSTOP_TRACKS; i++) b->trk[i].seen = false;

    for (int c = 0; c < nc; c++) {
        rx_bandstop_track_t *m = NULL;
        for (int pass = 0; pass < 2 && !m; pass++)      /* an engaged stretch first */
            for (int i = 0; i < RX_BANDSTOP_TRACKS; i++) {
                rx_bandstop_track_t *t = &b->trk[i];
                if (!t->used || t->seen || t->engaged != (pass == 0)) continue;
                if (clo[c] <= t->hi + RX_BS_FOLLOW && chi[c] >= t->lo - RX_BS_FOLLOW) { m = t; break; }
            }
        if (!m) {
            for (int i = 0; i < RX_BANDSTOP_TRACKS; i++)
                if (!b->trk[i].used) { m = &b->trk[i]; break; }
            if (!m) continue;
            memset(m, 0, sizeof(*m));
            m->used = true;
            m->lo = clo[c];
            m->hi = chi[c];
        }
        m->seen = true;
        if (!m->engaged) {
            m->lo = clo[c];
            m->hi = chi[c];
            m->run++;
            continue;
        }
        /* Engaged: it follows the candidate.  A wider stretch is taken at
         * once; a narrower or moved one only when the same candidate has been
         * there for as long as an engage takes, so an edge band that flickers
         * around the threshold does not redesign the filter every 0.5 s. */
        m->miss = 0;
        if (clo[c] == m->lo && chi[c] == m->hi) { m->prun = 0; continue; }
        bool apply = false;
        if (clo[c] <= m->lo && chi[c] >= m->hi) {
            apply = true;
        } else if (m->prun > 0 && m->plo == clo[c] && m->phi == chi[c]) {
            if (++m->prun >= RX_BS_ENGAGE) apply = true;
        } else {
            m->plo = clo[c];
            m->phi = chi[c];
            m->prun = 1;
        }
        if (apply) {
            int olo = m->lo, ohi = m->hi;
            rx_bandstop_cfg_t cfg;
            double tot;
            m->lo = clo[c];
            m->hi = chi[c];
            target_from(b, NULL, &cfg, &tot);
            if (tot > RX_BS_CUT_MAX_HZ) {               /* the cut budget holds: keep the old edges */
                m->lo = olo;
                m->hi = ohi;
            } else {
                m->prun = 0;
                b->changed++;
            }
        }
    }

    for (int i = 0; i < RX_BANDSTOP_TRACKS; i++) {
        rx_bandstop_track_t *t = &b->trk[i];
        if (!t->used || t->seen) continue;
        if (t->engaged) {
            if (++t->miss >= RX_BS_RELEASE) track_remove(b, t);
        } else {
            memset(t, 0, sizeof(*t));                   /* "consecutive": start again */
        }
    }

    /* engage the pending ones that have been there long enough */
    for (int i = 0; i < RX_BANDSTOP_TRACKS; i++) {
        rx_bandstop_track_t *t = &b->trk[i];
        if (!t->used || t->engaged || t->run < RX_BS_ENGAGE) continue;
        int ne = 0;
        for (int q = 0; q < RX_BANDSTOP_TRACKS; q++) ne += b->trk[q].used && b->trk[q].engaged;
        if (ne >= RX_BANDSTOP_MAX) break;
        rx_bandstop_cfg_t cfg;
        double tot;
        target_from(b, t, &cfg, &tot);
        if (tot > RX_BS_CUT_MAX_HZ) continue;           /* stays pending; tried again */
        t->engaged = true;
        t->miss = 0;
        t->prun = 0;
        b->engaged++;
        b->changed++;
    }
}

static void spectrum(rx_bandstop_t *b)
{
    float re[RX_BANDSTOP_NFFT], im[RX_BANDSTOP_NFFT];
    int start = (int)(b->nsamp % RX_BANDSTOP_NFFT);     /* the oldest sample of the ring */
    for (int i = 0; i < RX_BANDSTOP_NFFT; i++) {
        re[i] = b->frame[(start + i) % RX_BANDSTOP_NFFT] * b->win[i];
        im[i] = 0.0f;
    }
    rx_notch_fft(re, im, RX_BANDSTOP_NFFT);
    for (int k = 0; k < RX_BANDSTOP_NBANDS; k++) {
        float p = 0.0f;
        for (int j = 0; j < RX_BS_BINS; j++) {
            int q = RX_BS_BIN0 + k * RX_BS_BINS + j;
            p += re[q] * re[q] + im[q] * im[q];
        }
        b->pw[k][b->wpos] = p;
    }
    b->wpos = (b->wpos + 1) % RX_BANDSTOP_RING;
    if (b->wcount < RX_BANDSTOP_RING) b->wcount++;
    b->accepted++;
    if (++b->since_eval >= RX_BANDSTOP_EVAL) {
        b->since_eval = 0;
        if (b->wcount >= RX_BS_MIN_SPECTRA) evaluate(b);
    }
}

void rx_bandstop_analyse(rx_bandstop_t *b, const int16_t *x, int n, bool own_narrow)
{
    if (!b->on) return;
    for (int i = 0; i < n; i++) {
        b->frame[b->nsamp % RX_BANDSTOP_NFFT] = (float)x[i];
        b->nsamp++;
        if (own_narrow) b->narrow_until = b->nsamp;
        if (++b->fill >= RX_BANDSTOP_HOP && b->nsamp >= RX_BANDSTOP_NFFT) {
            b->fill = 0;
            /* a spectrum that holds a sample from a narrow Mercury signal
             * is not statistics about the channel */
            if (b->nsamp - b->narrow_until < RX_BANDSTOP_NFFT && b->narrow_until > 0)
                b->rejected++;
            else
                spectrum(b);
        }
    }
}

int rx_bandstop_active(const rx_bandstop_t *b, float *lo_hz, float *hi_hz, int max)
{
    int idx[RX_BANDSTOP_TRACKS], n = 0;
    for (int i = 0; i < RX_BANDSTOP_TRACKS; i++)
        if (b->trk[i].used && b->trk[i].engaged) idx[n++] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && b->trk[idx[j]].lo < b->trk[idx[j - 1]].lo; j--) {
            int t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t;
        }
    for (int i = 0; i < n && i < max; i++) {
        if (lo_hz) lo_hz[i] = (float)band_lo_hz(b->trk[idx[i]].lo);
        if (hi_hz) hi_hz[i] = (float)band_lo_hz(b->trk[idx[i]].hi + 1);
    }
    return n;
}

/* ---- filter ---- */

/* delta minus the band-passes of the ranges, windowed as bench's bandpass() */
static void design(rx_bandstop_t *b, const rx_bandstop_cfg_t *c)
{
    for (int j = 0; j <= HALF; j++) {
        int k = HALF + j;                 /* tap index; the taps are symmetric about HALF */
        double w = 0.54 - 0.46 * cos(2.0 * M_PI * k / (RX_BANDSTOP_TAPS - 1));
        double bp = 0.0;
        for (int r = 0; r < c->n; r++) {
            double f1 = c->f1[r] / b->fs, f2 = c->f2[r] / b->fs;
            bp += j == 0 ? 2.0 * (f2 - f1)
                         : (sin(2.0 * M_PI * f2 * j) - sin(2.0 * M_PI * f1 * j)) / (M_PI * j);
        }
        b->hh[j] = (float)((j == 0 ? 1.0 : 0.0) - w * bp);
    }
}

static int16_t clip16(double v)
{
    if (v > 32767.0) v = 32767.0;
    if (v < -32768.0) v = -32768.0;
    return (int16_t)lrint(v);
}

void rx_bandstop_filter(rx_bandstop_t *b, const int16_t *in, int16_t *out, int n, bool may_switch)
{
    if (!b->on) {
        if (out != in) memmove(out, in, sizeof(int16_t) * (size_t)n);
        return;
    }
    if (may_switch) {
        rx_bandstop_cfg_t want;
        target_from(b, NULL, &want, NULL);
        if (!cfg_equal(&want, &b->applied)) {
            /* No priming needed: the ring below always holds the last 512
             * input samples, filtered or not, which is what the FIR reads. */
            b->applied = want;
            if (want.n) design(b, &want);
        }
    }
    const uint32_t mask = (uint32_t)(sizeof(b->hist) / sizeof(b->hist[0])) - 1u;
    for (int i = 0; i < n; i++) {
        int16_t x = in[i];
        b->hist[b->hn & mask] = x;
        b->hn++;
        if (b->applied.n == 0) {
            out[i] = x;
            continue;
        }
        /* y[n] = sum h[k] x[n-k], k = 0..400, with h symmetric about 200:
         * pair the samples 200 - j and 200 + j back */
        uint32_t c = b->hn - 1u - (uint32_t)HALF;       /* the sample 200 back */
        double acc = (double)b->hh[0] * b->hist[c & mask];
        for (int j = 1; j <= HALF; j++)
            acc += (double)b->hh[j] * ((double)b->hist[(c + (uint32_t)j) & mask] +
                                       (double)b->hist[(c - (uint32_t)j) & mask]);
        out[i] = clip16(acc);
    }
}
