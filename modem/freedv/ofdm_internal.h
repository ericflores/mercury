/*---------------------------------------------------------------------------*\

  FILE........: ofdm_internal.h
  AUTHORS.....: David Rowe & Steve Sampson
  DATE CREATED: June 2017

  OFDM Internal definitions.

\*---------------------------------------------------------------------------*/

/*
  Copyright (C) 2017 David Rowe

  All rights reserved.

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU Lesser General Public License version 2.1, as
  published by the Free Software Foundation.  This program is
  distributed in the hope that it will be useful, but WITHOUT ANY
  WARRANTY; without even the implied warranty of MERCHANTABILITY or
  FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public
  License for more details.

  You should have received a copy of the GNU Lesser General Public License
  along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

#ifndef OFDM_INTERNAL_H
#define OFDM_INTERNAL_H

#include <complex.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "codec2_ofdm.h"
#include "filter.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

#define TAU (2.0f * M_PI)
#define ROT45 (M_PI / 4.0f)
#define MAX_UW_BITS 192

#define cmplx(value) (cosf(value) + sinf(value) * I)
#define cmplxconj(value) (cosf(value) + sinf(value) * -I)

/* modem state machine states */
typedef enum { search, trial, synced } State;

typedef enum {
  unsync,   /* force sync state machine to lose sync, and search for new sync */
  autosync, /* falls out of sync automatically */
  manualsync /* fall out of sync only under operator control */
} Sync;

/* phase estimator bandwidth options */

typedef enum {
  low_bw, /* can only track a narrow freq offset, but accurate         */
  high_bw /* can track wider freq offset, but less accurate at low SNR */
} PhaseEstBandwidth;

/*
 * User-defined configuration for OFDM modem.  Used to set up
 * constants at init time, e.g. for different bit rate modems.
 */

struct OFDM_CONFIG {
  float tx_centre; /* TX Centre Audio Frequency */
  float rx_centre; /* RX Centre Audio Frequency */
  float fs;        /* Sample Frequency */
  float rs;        /* Symbol Rate */
  float ts;        /* symbol duration */
  float tcp;       /* Cyclic Prefix duration */
  float timing_mx_thresh;

  int nc;      /* Number of carriers */
  int ns;      /* Number of Symbol frames */
  int np;      /* number of modem frames per packet */
  int bps;     /* Bits per Symbol */
  int txtbits; /* number of auxiliary data bits */
  int nuwbits; /* number of unique word bits */
  int bad_uw_errors;
  int ftwindowwidth;
  int edge_pilots;
  char *state_machine; /* name of sync state machine used for this mode */
  char *codename;      /* name of LDPC code used with this mode */
  uint8_t tx_uw[MAX_UW_BITS]; /* user defined unique word */
  int amp_est_mode;
  int cell_est; /* channel estimate per data cell: 0 off, 1 or 2 (ofdm.c, cell_pilot_rows) */
  bool tx_bpf_en;      /* default tx (mod) hilbert clipper BPF enable */
  bool rx_bpf_en;      /* default rx (demod) input BPF enable */
  float *tx_bpf_proto; /* low pass prototype for complex BPF */
  int tx_bpf_proto_n;  /* number of taps in low pass prototype */
  bool foff_limiter;   /* tames freq offset updates in low SNR */
  float amp_scale;     /* used to scale Tx waveform to approx FREEDV_PEAK with
                          clipper off */
  float clip_gain1;    /* gain we apply to Tx signal before clipping to control
                          PAPR*/
  float clip_gain2;    /* gain we apply to Tx signal after clipping and BBF to
                          control peak level */
  bool clip_en;
  char mode[16]; /* OFDM mode in string form */
  char *data_mode;
  float fmin;
  float fmax;
  float EsNodB; /* EsNo est used for LDPC decoder */
};

/* Profile tracking (Mercury, docs/improvements/26): the heap state lives in
 * ofdm.c, allocated when the feature is switched on. */
struct OFDM_PT;

/* Pilot-row correlations of one burst (Mercury, docs/improvements/10), kept
 * when noise_weight or nv_stats is on and never in a profile replay.  The
 * pilots are h = rx_sym * conj(pilot), one value per carrier:
 *  - t1, t2: sums over carriers and frames of h_k * conj(h_{k+1}) and
 *    h_k * conj(h_{k+2}), the same carrier one and two modem frames apart
 *    (nt = frames summed, pt = the power of the h_k summed).  Noise is
 *    independent from row to row, so it does not bias either sum;
 *  - f1, f2: sums of h_i * conj(h_{i+1}) and h_i * conj(h_{i+2}) across
 *    adjacent carriers of a pilot row (nf = rows, pf = their power, vf = the
 *    squared second difference across carriers after removing the row's own
 *    phase slope, which the FFT window's place in the prefix puts there);
 *  - ev = the power of the equalised data symbols, summed.
 * ofdm_chan_acc_result() turns them into a Doppler spread, a delay spread
 * and a noise estimate. */
struct ofdm_chan_acc {
  complex float t1, t2, f1, f2;
  float pt, pf, vf, ev;
  int nt, nf, nvf, nev;
};
#define OFDM_PT_MAXTRK 8   /* tracked paths */
#define OFDM_PT_MAXPATHS 3 /* paths one frame's matching pursuit can report */

/* Metadata for one cached template spectrum (preamble or postamble) in the
 * folded acquisition path; checked on every search before reuse. */
struct ofdm_acq_cache {
  const void *src;
  int npsam;
  int nfft;
  uint64_t hash;
  bool valid;
};

struct OFDM {
  struct OFDM_CONFIG config;

  char mode[16]; /* mode in string form */
  /*
   * See 700D Part 4 Acquisition blog post and ofdm_dev.m routines
   * for how this was set
   */
  float timing_mx_thresh;

  int nc;
  int ns;  /* NS-1 = data symbols between pilots  */
  int bps; /* Bits per symbol */
  int m;   /* duration of each symbol in samples */
  int ncp; /* duration of CP in samples */
  int np;  /* number of modem frames per packet. In some modes we want */
  /* the total packet of data to span multiple modem frames, e.g. HF data */
  /* and/or when the FEC codeword is larger than the one */
  /* modem frame.  In other modes (e.g. 700D/2020) Np=1, ie the modem frame */
  /* is the same length as the packet/FEC frame. */
  int ftwindowwidth;
  int bitsperframe;  /* total bits in all data symbols in modem frame */
  int bitsperpacket; /* total bits in all data symbols in a packet */
  int rowsperframe;
  int samplespersymbol;
  int samplesperframe;
  int nrxbufhistory; /* extra storage at start of rxbuf to allow us to step back
                        in time */
  int nrxbufmin; /* min number of samples we need in rxbuf to process a modem
                    frame */
  int rxbufst;   /* start of rxbuf window used for demod of current rx frame */
  int pre, post; /* pre-amble and post-amble detections */
  int max_samplesperframe;
  int nuwframes;
  int nrxbuf;
  int ntxtbits; /* reserve bits/frame for aux text information */
  int nuwbits;  /* number of unique word bits used to achieve packet frame sync
                 */
  int bad_uw_errors; /* threshold for UW detection check */
  int uw_fails; /* number of times we exceeded bad_uw_errors and dropped sync */
  int edge_pilots;     /* insert pilots at 1 and Nc+2, to support low bandwidth
                          phase est */
  char *data_mode;     /* "", "streaming", "burst"  */
  int packetsperburst; /* for OFDM data modes, how many packets before we reset
                          state machine */
  int amp_est_mode;    /* amplitude estimtor algorithm */
  int cell_est;        /* channel estimate per data cell, not per carrier */
  int tx_bpf_proto_n;  /* number of taps in low pass prototype */
  float amp_scale;
  float clip_gain1;
  float clip_gain2;
  bool clip_en;

  float tx_centre; /* TX Center frequency */
  float rx_centre; /* RX Center frequency */
  float fs;        /* Sample rate */
  float ts;        /* Symbol cycle time */
  float rs;        /* Symbol rate */
  float tcp;       /* Cyclic prefix duration */
  float tpacket;   /* time for one packet in ms */
  float inv_m;     /* 1/m */
  float tx_nlower; /* TX lowest carrier freq */
  float rx_nlower; /* RX lowest carrier freq */
  float doc;       /* division of radian circle */

  float fmin;
  float fmax;
  float freq_search_step;  /* coarse grid step, Hz */
  float freq_search_fine;  /* fine window half-width, Hz; 0 = derive from step */

  // Pointers

  struct quisk_cfFilter *tx_bpf;
  struct quisk_cfFilter *rx_bpf;

  complex float *pilot_samples;
  complex float *rxbuf;
  complex float *pilots;
  complex float **rx_sym;
  complex float *rx_np;
  complex float *tx_uw_syms;
  COMP *tx_preamble;
  COMP *tx_postamble;

  float *rx_amp;
  float *aphase_est_pilot_log;

  /* Alternative channel estimate (Mercury, docs/improvements/09): a second
   * phase/amplitude reference per carrier averaged over more pilots than the
   * stock two.  Only rx_np_alt/rx_amp_alt are written from it; sync, the
   * unique word, hard decisions and the SNR estimate keep the stock one.
   * chanest_alt 0 (default) computes nothing. */
  int chanest_alt;
  complex float *rx_np_alt;
  float *rx_amp_alt;
  complex float chanest_slope;

  /* Cyclic-prefix recycling (Mercury, docs/improvements/19): 0 = off, else the
   * guard in samples at the head of the prefix.  When on, every row the
   * demodulator transforms is transformed a second time from a copy of its
   * samples in which each prefix sample is averaged with its twin one symbol
   * length away (rx_sym_cp, same shape as rx_sym), and the alternative
   * estimate is run on those rows into rx_np_cp/rx_amp_cp with its own
   * phase-slope accumulator.  Nothing the stock or the chanest_alt paths use
   * is written from it. */
  int cp_recycle;
  complex float **rx_sym_cp;
  complex float *rx_np_cp;
  float *rx_amp_cp;
  complex float chanest_slope_cp;

  /* Noise profile (Mercury, docs/improvements/07), kept when noise_weight is
   * on.  Two measurements per carrier, in the units of rx_sym squared:
   *  - nv_carrier[1..nc]: every modem frame of a burst but the first adds the
   *    squared residual of this frame's pilot against the mean of its two
   *    neighbours in time, which cancels a slowly changing channel and leaves
   *    noise and interference; nv_n counts the frames added, and nv_frame
   *    holds the same summed over carriers, per modem frame;
   *  - nv_data[1..nc]: every data symbol adds its squared distance to the
   *    nearest constellation point; nv_dn counts the symbols per carrier.
   * The pilot residual is blind to an interferer whose phase advances by a
   * whole number of turns per modem frame (a carrier at a multiple of
   * 1/frame period, 9.09 Hz for the 6 ms-prefix modes); the data symbols see
   * it.  The data measurement reads low when decisions are wrong (near the
   * cliff); the pilots do not.  ofdm_noise_profile_get() takes the larger.
   * The packet receiver turns the profile into per-carrier weights for one
   * more decode attempt.  Nothing the other paths use is written from it. */
  int noise_weight;
  int nv_stats;      /* keep the profile for telemetry though the weights are off */
  float *nv_carrier; /* nc + 2 */
  float *nv_data;    /* nc + 2 */
  float *nv_frame;   /* np */
  int nv_n;
  int nv_dn;
  struct ofdm_chan_acc chan_acc;

  /* Window placement from the pilots' delay profile (Mercury,
   * docs/improvements/26): 0 = off.  When on, the samples shifted into rxbuf
   * are counted and the state the demodulator starts a burst from is saved,
   * so that a burst whose decode attempts all failed can be demodulated a
   * second time (ofdm_profile_replay()) by a chain whose FFT window and frame
   * grid follow the paths found in the pilot rows instead of the stock
   * correlator.  The live demodulator is not changed by any of it.  The
   * fields below the switch are the tracker's state: live in the replay's
   * scratch copy of this struct, idle in the instance itself. */
  int profile_track;
  struct OFDM_PT *pt;
  int64_t rx_count;      /* samples shifted into rxbuf so far */
  int pt_replay;         /* this struct is a replay's scratch copy */
  int pt_first, pt_last; /* in a replay: the loop's answer to "first/last frame" */
  int pt_stock_timing;   /* test only: a replay with the stock timing tracker */
  int pt_w;              /* the placed window, same coordinates as sample_point */
  int pt_hold;           /* frames since a path was last seen */
  int pt_ntrk;
  float pt_trk[OFDM_PT_MAXTRK];  /* tracked path lags, relative to the window */
  float pt_trkw[OFDM_PT_MAXTRK]; /* their weights */
  int pt_trka[OFDM_PT_MAXTRK];   /* frames since each was seen */
  int pt_npaths;                 /* last detection: paths found... */
  int pt_lag[OFDM_PT_MAXPATHS];  /* ...and their lags */
  int pt_delta;                  /* last placement: shift chosen */

  uint8_t tx_uw[MAX_UW_BITS];
  int *uw_ind;
  int *uw_ind_sym;

  // State enums
  State sync_state;
  State last_sync_state;

  // Sync enums
  Sync sync_mode;

  // Phase enums
  PhaseEstBandwidth phase_est_bandwidth;

  int phase_est_bandwidth_mode;

  // Complex
  complex float foff_metric;

  // Float
  float foff_est_gain;
  bool foff_limiter;
  float foff_est_hz;
  float timing_mx;
  float coarse_foff_est_hz;
  float timing_norm;
  float mean_amp;
  float *tx_bpf_proto;

  // Integer
  int clock_offset_counter;
  int verbose;
  int sample_point;
  int timing_est;
  int timing_valid;
  int ct_est;
  int nin;
  int uw_errors;
  int sync_counter;
  int frame_count;  /* general purpose counter of modem frames */
  int packet_count; /* data mode: number of packets received so far */
  int modem_frame;  /* increments for every modem frame in packet */

  // Boolean
  bool sync_start;
  bool sync_end;
  bool timing_en;
  bool foff_est_en;
  bool phase_est_en;
  bool tx_bpf_en;
  bool rx_bpf_en;
  bool dpsk_en;
  bool postambledetectoren; /* allows us to optionally disable the postamble
                               detector */

  char *codename;
  float EsNodB; /* EsNo est used for LDPC decoder */
  char *state_machine;

  /* --- FFT-accelerated burst acquisition search (Mercury) ---
   * The coarse timing/frequency search is a cross-correlation of the receive
   * window against the frequency-shifted preamble, and doing it by brute force
   * dominated idle RX CPU (measured 90 % of it).  Done by FFT instead; these
   * are allocated lazily on first use and sized to acq_nfft.  NULL/0 means the
   * brute-force path is in use, which is always a valid fallback.  The folded
   * coarse pass (ofdm_set_acq_fold_enable) shares acq_fwd and the slots a and
   * A of acq_buf; it does not allocate them itself, the first search does,
   * exactly when the stock path would. */
  void *acq_fwd;              /* kiss_fft_cfg, forward (shared by fold)   */
  void *acq_inv;              /* kiss_fft_cfg, inverse                    */
  int   acq_nfft;             /* transform length, 0 = not initialised    */
  void *acq_buf;              /* one block: a, A, b, B, C, c (6 * nfft); fold uses a, A */
  bool  acq_fft_en;           /* false forces brute force (and no fold)   */

  /* Folded-spectrum burst acquisition search (off by default), owned solely by
   * this instance.  ofdm_set_acq_fold_enable allocates only the fold's own
   * inverse transform (acq_fold_inv) and buffer (acq_fold_buf); the stock
   * transforms are allocated by the first search, and the fold is resized on
   * search if grid parameters later change. */
  bool  acq_fold_en;
  unsigned long acq_fold_used;
  unsigned long acq_fold_declined;
  int   acq_fold_fail_alloc_after;
  int   acq_fold_coarse_t[2];
  float acq_fold_coarse_f[2];
  float acq_fold_coarse_mx[2];
  void *acq_fold_inv;         /* kiss_fft_cfg, inverse of length nfft/tstep */
  void *acq_fold_buf;         /* B_pre, B_post, C_fold, c_dec               */
  int   acq_fold_nfft;
  int   acq_fold_tstep;
  size_t acq_fold_inv_bytes;
  size_t acq_fold_buf_bytes;
  struct ofdm_acq_cache acq_cache_pre;
  struct ofdm_acq_cache acq_cache_post;
};

/* Prototypes */

complex float qpsk_mod(int *);
complex float qam16_mod(int *);
void qpsk_demod(complex float, int *);
void qam16_demod(complex float, int *, float);
void ofdm_txframe(struct OFDM *, complex float *, complex float[]);
void ofdm_assemble_psk_modem_packet(struct OFDM *, uint8_t[], uint8_t[],
                                    uint8_t[]);
void ofdm_assemble_psk_modem_packet_symbols(struct OFDM *, complex float[],
                                            COMP[], uint8_t[]);
void ofdm_disassemble_psk_modem_packet(struct OFDM *, complex float rx_syms[],
                                       float rx_amps[], COMP[], float[],
                                       short[]);
void ofdm_disassemble_psk_modem_packet_with_text_amps(struct OFDM *,
                                                      complex float rx_syms[],
                                                      float rx_amps[], COMP[],
                                                      float[], short[], int *);
void ofdm_extract_uw(struct OFDM *ofdm, complex float rx_syms[],
                     float rx_amps[], uint8_t rx_uw[]);
void ofdm_rand(uint16_t[], int);
void ofdm_rand_seed(uint16_t r[], int n, uint64_t seed);
void ofdm_generate_payload_data_bits(uint8_t data_bits[], int n);
void ofdm_generate_preamble(struct OFDM *ofdm, COMP *tx_preamble, int seed);
int ofdm_get_phase_est_bandwidth_mode(struct OFDM *);
void ofdm_set_phase_est_bandwidth_mode(struct OFDM *, int);
void ofdm_clip(complex float tx[], float clip_thresh, int n);
void ofdm_hilbert_clipper(struct OFDM *ofdm, complex float *tx, size_t n);
float ofdm_esno_est_calc(complex float *rx_sym, int nsym);
float ofdm_esno_est_dd(int bps, complex float *rx_sym, float *rx_amp, int nsym);
float ofdm_snr_from_esno(struct OFDM *ofdm, float EsNodB);
void ofdm_get_demod_stats(struct OFDM *ofdm, struct MODEM_STATS *stats,
                          complex float *rx_syms, int Nsymsperpacket);

/* Profile tracking (docs/improvements/26-window-placement.md).
 *
 * ofdm_profile_paths(): matching pursuit on pilot rows seen through one FFT
 * window.  H holds nrows rows of nc values, H[r*nc + i] = row_r[i+1] *
 * conj(pilot[i+1]) (the carrier's value with the known symbol removed).  A
 * path whose useful part starts -L samples after the window start (L negative:
 * the window starts inside that path's prefix) rotates carrier i by
 * exp(+j*2*pi*(i+1)*L/m).  Fills lag[] (-m/2 .. m/2-1, circular) and pw[]
 * (energy explained per carrier) for up to OFDM_PT_MAXPATHS paths, strongest
 * first, and ratio with the rows' energy over what the paths leave.  Returns
 * the number of paths.  Needs the feature switched on (the lag table is
 * allocated with it).
 *
 * ofdm_profile_place(): feeds one frame's paths to the tracks (ofdm->pt_*),
 * chooses the shift of the window that leaves the least of another symbol
 * inside it, applies it to ofdm->pt_w and to the tracks' lags and returns it.
 * `first` starts the tracks afresh (a burst's first frame). */
int ofdm_profile_paths(struct OFDM *ofdm, const complex float *H, int nrows,
                       int *lag, float *pw, float *ratio);
int ofdm_profile_place(struct OFDM *ofdm, int npaths, const int *lag,
                       const float *pw, int first);
void ofdm_profile_reset(struct OFDM *ofdm, int window);
/* Demodulate the packet whose decode attempts have all just failed a second
 * time, window and frame grid following the tracked paths, from the same
 * samples.  Fills np*rowsperframe*nc symbols and amplitudes from the
 * four-pilot-row estimate and returns the chain's own mean amplitude.
 * Returns 0 when the first frame has left the buffer, the feature is off, or
 * the packet is not the burst's first. */
int ofdm_profile_replay(struct OFDM *ofdm, complex float *syms, float *amps,
                        float *mean_amp);
/* Test only: replay with the stock timing tracker instead of the new one. */
void ofdm_profile_test_stock_timing(struct OFDM *ofdm, int on);
/* Frames the last replay erased because their rows were past the buffer. */
int ofdm_profile_nerased(struct OFDM *ofdm);

/* The estimators behind dopp, dly, evm and evm_excess
 * (docs/improvements/10-channel-telemetry.md).  Pure functions of the
 * accumulators, so a test can feed them synthetic pilots.  `h0` is the pilot
 * row of the frame, `h1` the next frame's and `h2` the one after it or NULL
 * where there is none (the burst's last frame: its row still counts across
 * carriers, but not in the time sums); all indexed 1..nc and already times
 * the conjugate of the transmitted pilot. */
void ofdm_chan_acc_reset(struct ofdm_chan_acc *a);
void ofdm_chan_acc_add_frame(struct ofdm_chan_acc *a, int nc,
                             const complex float *h0, const complex float *h1,
                             const complex float *h2);
struct ofdm_chan_est {
  float dopp_hz;   /* Doppler spread (2 sigma of a Gaussian spectrum) */
  float dly_ms;    /* separation of two equal paths with this decorrelation */
  float noise_f;   /* per-pilot noise variance from second differences
                      across carriers, after removing each row's phase slope */
  float pilot_pwr; /* mean power of a pilot, noise included */
  int ok_time, ok_freq;
};
/* T = spacing of pilot rows in s, df = carrier spacing in Hz.  Fills what the
 * sums allow (ok_time, ok_freq say which); returns 0 when neither. */
int ofdm_chan_acc_result(const struct ofdm_chan_acc *a, int nc, float row_dt,
                         float df, struct ofdm_chan_est *out);

/* Heap bytes held by this instance for the folded path that stock code would
 * not allocate: the fold's inverse transform and fold buffer, allocated by
 * ofdm_set_acq_fold_enable; it does not include acq_fwd/acq_inv/acq_buf, which
 * stock allocates lazily on the first search and which the folded search then
 * shares; so this is exactly what turning the switch on adds. */
size_t ofdm_acq_fold_bytes(const struct OFDM *ofdm);
/* Test seam: 0 = never fail; n > 0 = fail the n-th allocation in fold setup.
 * n counts the allocations of the folded path in the order made: 1-2 in the
 * setter (fold transform, fold buffer), then 1-3 in the first search after a
 * successful setter (acq_fwd, acq_inv, acq_buf). */
void ofdm_acq_fold_test_fail_alloc(struct OFDM *ofdm, int n);

#ifdef __cplusplus
}
#endif

#endif
