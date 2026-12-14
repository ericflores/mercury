# Compiler and flags
include ../config.mk

# -MMD is stripped here on purpose, and there is no -include of .d files.
#
# Every rule below compiles and links in ONE step.  With several sources and a
# single -o, gcc writes a .d per source but names them all after the OUTPUT, so
# each overwrites the last: the surviving file says "test_foo: last_unit.c" and
# records no headers at all.  It buys nothing.
#
# It also actively broke the build.  Including such a .d makes its contents a
# prerequisite of the binary, and a bare $^ then handed a .h to the compiler as
# a source ("unknown type name 'uint8_t'" out of a perfectly good header).  It
# only bit on a REBUILD -- a clean checkout has no .d, so the first build
# succeeds and creates it and the second fails -- which is exactly why it got
# through CI.
#
# Real header tracking here would mean compiling to .o first; these binaries
# are cheap to rebuild, so they are simply rebuilt.  The $(filter) in each
# recipe stays as a guard in case a .d ever reappears.

CFLAGS = $(filter-out -MMD -MP,$(COMMON_CFLAGS)) -Wextra -I../common -I../modem -I../modem/mfsk -I.. -I../modem/freedv
LDFLAGS = -pthread

ifeq ($(OS),Windows_NT)
LDFLAGS += -lws2_32
endif

 OUT = broadcast_test broadcast_diag_tx broadcast_diag_rx watterson_test acquire_vs_decode rx_bench chanstats_bench rx_replay rx_prefilter acq_tuning_sweep qam16_papr_sweep rung_sweep resync_gap_probe burst_train_probe psk_sweep psk_file

# CPU-cost instruments.  Linux/macOS only: they time with
# clock_gettime(CLOCK_PROCESS_CPUTIME_ID), which mingw-w64 does not provide
# (undefined reference to clock_gettime at link).  They are development tools
# for profiling the RX path, so there is nothing to gain from porting them to
# the Windows build -- just exclude them and keep the cross-compile green.
ifneq ($(OS),Windows_NT)
OUT += resampler_bench rxcost_bench idle_cpu_probe modem_cpu_probe kb_bench ldpc_speed osd_real osd_speed

# bcast_file_tool talks to Mercury's broadcast port with BSD sockets
# (<arpa/inet.h>, <netinet/tcp.h>, unistd read/write), which mingw-w64 does not
# have -- Windows wants winsock2.  It is a development/diagnostic tool for
# driving a broadcast file transfer without the UI, so there is nothing to gain
# from porting it; the UI on Windows uses the same code in-process over CGo.
OUT += bcast_file_tool
endif

# Keys for the optional encryption: only where this build found libsodium
# (config.mk, ARQ_CRYPTO).
ifneq ($(findstring ARQ_HAVE_CRYPTO,$(CRYPTO_CFLAGS)),)
OUT += mercury_keygen
endif

# Default target
all: $(OUT)

# Rebuild the tools when their flags change (BUILD_CONFIG, see config.mk).  The
# recipes filter $^, so these never reach the compiler.
$(OUT): $(BUILD_CONFIG)

broadcast_test: broadcast_test.c ../datalink_broadcast/kiss.c
	$(CC) $(CFLAGS) -I../datalink_broadcast -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS)

broadcast_diag_tx: broadcast_diag_tx.c ../datalink_broadcast/kiss.c ../modem/framer.c
	$(CC) $(CFLAGS) -I../datalink_broadcast -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS)

broadcast_diag_rx: broadcast_diag_rx.c ../datalink_broadcast/kiss.c ../modem/framer.c
	$(CC) $(CFLAGS) -I../datalink_broadcast -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS)

watterson_test: watterson_test.c ../common/watterson.c ../common/mercury_prng.c
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

mercury_keygen: mercury_keygen.c
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) $(CRYPTO_LDFLAGS)

# Clean up build artifacts
clean:
	rm -f $(OUT) mercury_keygen $(addsuffix .exe, $(OUT)) *.d

# Run the program
run: broadcast_test
	./broadcast_test 127.0.0.1 8300

# Drives the real freedv OFDM modems (not a model) to separate acquisition
# failures from decode failures.  chanutil puts it on the project's own
# Watterson channel so its numbers are comparable with other instruments'.
acquire_vs_decode: acquire_vs_decode.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# Several receiver variants on the same samples (docs/improvements/00-bench.md).
# Known bits on DATAC16 control frames (docs/improvements/38, docs/KNOWN-BITS-FINDINGS.md)
kb_bench: kb_bench.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c \
          ../datalink_arq/arq_known_bits.c ../datalink_arq/carousel.c ../datalink_arq/rs_erasure.c \
          ../datalink_arq/arq_protocol.c ../datalink_arq/arith.c ../modem/framer.c ../common/virtual_clock.c \
          ../common/hermes_log.c ../modem/modem_mfsk.c ../modem/mfsk/mfsk.c ../modem/mfsk/mfsk_ofdm.c \
          ../modem/mfsk/mfsk_sync.c ../modem/mfsk/mfsk_ldpc.c ../modem/mfsk/mfsk_iter.c ../modem/mfsk/mfsk_logmap.c \
          ../modem/mfsk/mfsk_ldpc_sp.c ../modem/mfsk/mfsk_ldpc_1_16.c \
          ../modem/mfsk/mfsk_ldpc_2_16.c ../modem/mfsk/mfsk_ldpc_3_16.c ../modem/mfsk/mfsk_ldpc_5_16.c \
          ../modem/mfsk/mfsk_ldpc_8_16.c ../modem/mfsk/mfsk_known_bits.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -Wno-sign-compare -I../datalink_arq -I../data_interfaces -I../audioio/ffaudio -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

rx_bench: rx_bench.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/rx_blanker.c ../modem/rx_notch.c ../modem/rx_bandstop.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# What the channel statistics read on known channels (docs/improvements/10).
chanstats_bench: chanstats_bench.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/chan_classify.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# The same comparison on a recording of what a station received
# (MERCURY_RX_DUMP): every variant decodes the same samples.
rx_replay: rx_replay.c bench_common.c ../modem/rx_blanker.c ../modem/rx_notch.c ../modem/rx_bandstop.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# The receive thread's carrier notch and impulse blanker applied to a raw
# file, for tools that decode from one (the MFSK floor with mfsk_burst_file).
rx_prefilter: rx_prefilter.c ../modem/rx_blanker.c ../modem/rx_notch.c
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# Sweeps the acquisition knobs (timing_mx_thresh, bad_uw_errors) around the
# ofdm_mode.c defaults and reports acq/del per SNR with a noise-only
# false-sync control per row.  The companion to the findings doc: below the
# fringe, acquisition is the floor, and this is where its tuning lives.
acq_tuning_sweep: acq_tuning_sweep.c bench_common.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# Sweeps a baseband frequency offset through the acquisition search and
# reports, per offset, the acquisition rate, the acceptance metric and the
# frequency estimate the search produced.  The offset question the
# threshold sweep left open.
offset_acq_sweep: offset_acq_sweep.c bench_common.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# Self-check for the analytic frequency shift: a pure tone, whose shifted
# form is known in closed form.  The offset study's instrument has to pass
# this before any offset number is believed.
shift_selftest: shift_selftest.c bench_common.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# QAM16C2 under the peak-limited-radio model: TX clip variants generated
# in-chain via freedv_set_tx_clip_config, compared at EQUAL PEAK with the
# stock (unclipped) waveform and DATAC17.  Measures PAPR, delivery,
# acquisition and the modem SNR estimate per variant.  Companion to the
# findings doc; see its header for the question.
qam16_papr_sweep: qam16_papr_sweep.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# A shipped mode, or a candidate rung in codec2's custom slot (carriers, modem
# frames per packet, LDPC code), as a peak-limited transmitter sends it:
# delivery and goodput against the S/N of a steady carrier at the same peak.
rung_sweep: rung_sweep.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# The PSK rungs (modem/psk): psk_sweep, delivery against S/N on the
# project's Watterson channel; psk_file, known frames to and from raw audio
# for on-air recordings.
psk_file: psk_file.c ../modem/psk/mpsk.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -I../modem/psk -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

psk_sweep: psk_sweep.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/psk/mpsk.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -I../modem/psk -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# Does the payload decoder hear a data burst that follows a control burst, and
# where may the control-plane resync (g_payload_resync_req) land?
resync_gap_probe: resync_gap_probe.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# Does one payload decoder hear N same-mode bursts sent back to back in one
# keydown (the carousel ARQ's round), and how much gap do they need?
burst_train_probe: burst_train_probe.c chanutil.c ../common/watterson.c ../common/mercury_prng.c
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# Perf instruments for issue #162 (idle CPU on a 48 kHz Pi 4).
resampler_bench: resampler_bench.c ../audioio/resampler.c
	$(CC) $(CFLAGS) -I../audioio -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

rxcost_bench: rxcost_bench.c
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

# LDPC decoder CPU per code, failing and converging (proposal 39's baseline)
# Regenerates modem/freedv/ldpc_phi0_lut.c from phi0.c (not part of the build):
#   make -C utils gen_phi0_lut && utils/gen_phi0_lut > modem/freedv/ldpc_phi0_lut.c
gen_phi0_lut: gen_phi0_lut.c ../modem/freedv/phi0.c
	$(CC) $(CFLAGS) -I../modem/freedv -o $@ $^

ldpc_speed: ldpc_speed.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# ldpc_osd: the scalar path against the SIMD one (NEON, AVX2, AVX-512), same inputs
osd_speed: osd_speed.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# OSD on DATAC16's code after a failed BP (modem/freedv/ldpc_osd.c)
osd_real: osd_real.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# Idle-listen CPU per acquisition threshold (PR #455 merge condition): noise
# in, CPU seconds / false syncs / decode attempts out, per audio second so a
# Pi 4 and a desktop make directly comparable tables.
idle_cpu_probe: idle_cpu_probe.c bench_common.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

modem_cpu_probe: modem_cpu_probe.c bench_common.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -o $@ $(filter %.c %.a %.o,$^) ../modem/freedv/libfreedvdata.a $(LDFLAGS) -lm

.PHONY: all clean run

# MFSK waveform sweeps (pure DSP; no modem vtable, no ARQ)
MFSK_DSP_SRC = ../modem/mfsk/mfsk.c ../modem/mfsk/mfsk_ofdm.c ../modem/mfsk/mfsk_sync.c \
               ../modem/mfsk/mfsk_ldpc.c ../modem/mfsk/mfsk_iter.c ../modem/mfsk/mfsk_logmap.c ../modem/mfsk/mfsk_ldpc_sp.c \
               ../modem/mfsk/mfsk_ldpc_1_16.c ../modem/mfsk/mfsk_ldpc_2_16.c \
               ../modem/mfsk/mfsk_ldpc_3_16.c ../modem/mfsk/mfsk_ldpc_5_16.c ../modem/mfsk/mfsk_ldpc_8_16.c

# Both link libfreedvdata.a: they exercise the MFSK waveform against the
# FreeDV LDPC codes, so they need encode(), run_ldpc_decoder() and
# ldpc_codes_list() -- which live in codec2.c, mpdecode_core.c and
# ldpc_codes.c respectively.  Without the archive these compile and then fail
# at link, which is how they sat broken.
shortframe_sweep: shortframe_sweep.c ../modem/mfsk/mfsk.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) -lm

# Also needs chanutil (and the Watterson channel it drives), the same set
# acquire_vs_decode links -- it sweeps the hail suffix over a faded channel.
hail_suffix_sweep: hail_suffix_sweep.c ../modem/mfsk/mfsk.c ../modem/mfsk/mfsk_ofdm.c ../modem/mfsk/mfsk_sync.c \
                   chanutil.c ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# The pattern detector's curves, false alarms and CPU (the NAV header's basis).
pattern_probe: pattern_probe.c ../modem/modem_mfsk.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# The bench behind proposal 36 phase 1 (the knock and its reply): modem_mfsk.c is
# #included, so the carrier table, the low-pass and the synthesiser are the modem's own.
# Built on demand: `make -C utils knock_bench`.  Analysis: knock_report.py.
knock_bench: knock_bench.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O3 -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# The MFSK receiver as a listening station runs it: decodes against SNR, and
# idle CPU on noise.  A cheaper receiver must keep the first.
mfsk_rx_probe: mfsk_rx_probe.c ../modem/modem_mfsk.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# The MFSK demodulator-decoder loop (MERCURY_MFSK_ITERATIVE) against the bench
# measurement it implements, end to end, and on noise
# (docs/MFSK-ITERATIVE-FINDINGS.md).  Built on demand:
# `make -C utils mfsk_iter_bench`.
mfsk_iter_bench: mfsk_iter_bench.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c \
                 ../modem/modem_mfsk.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# One MFSK burst through a channel tool by file (utils/mfsk_channel_sweep.sh).
mfsk_burst_file: mfsk_burst_file.c ../modem/modem_mfsk.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -I../modem -I../modem/mfsk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

mfsk_puncture_sweep: mfsk_puncture_sweep.c ../modem/mfsk/mfsk_ldpc.c ../modem/mfsk/mfsk_ldpc_8_16.c
	$(CC) $(CFLAGS) -I../modem -I../modem/mfsk -o $@ $(filter %.c %.a %.o,$^) -lm

# How much of a codeword does a frame need at each noise level, and what would
# sending the redundancy in instalments save?  The codes and the decoder of the
# OFDM modes, nothing else of the modem (docs/improvements/TRANSMIT-SIDE-RESEARCH.md).
# Built on demand, like mfsk_puncture_sweep: `make -C utils ldpc_ir_sweep`.
ldpc_ir_sweep: ldpc_ir_sweep.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# How far below the noise can a constant-envelope, very-large-alphabet
# waveform go on the HF channel: M-FSK against chirps (with a noncoherent
# RAKE), the modem's LDPC codes, the project's Watterson model
# (docs/improvements/BELOW-NOISE-RESEARCH.md).  Built on demand.
deep_floor_sim: deep_floor_sim.c ../common/watterson.c ../common/mercury_prng.c ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm
# The fast knock (a DATAC16 preamble and two Golay-coded modem frames) on the
# real modem: lock, primed decode, false accepts, fading, what an unmodified
# receiver does with it (docs/connection-audit-results/knock/fast/).  Built
# on demand: `make -C utils fknock_bench`.
fknock_bench: fknock_bench.c bench_common.c chanutil.c ../common/watterson.c ../common/mercury_prng.c \
              ../modem/modem_mfsk.c ../modem/mfsk/mfsk_known_bits.c $(MFSK_DSP_SRC) ../modem/psk/mpsk.c \
              ../modem/freedv/libfreedvdata.a
	$(CC) $(CFLAGS) -O2 -I../modem -I../modem/mfsk -I../modem/psk -I../modem/freedv -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) -lm

# Broadcast a file to Mercury, or receive one, over the broadcast TCP/KISS port.
BCAST_RQ_SRC = $(wildcard ../datalink_broadcast/raptorq/lib/*.c) \
               $(wildcard ../datalink_broadcast/raptorq/deps/obl/*.c)
bcast_file_tool: bcast_file_tool.c ../datalink_broadcast/bcast_file.c \
                 ../datalink_broadcast/bcast_aead.c $(BCAST_RQ_SRC)
	$(CC) $(CFLAGS) -I../datalink_broadcast -I../datalink_broadcast/raptorq/include \
	      -I../datalink_broadcast/raptorq/deps -o $@ $(filter %.c %.a %.o,$^) $(LDFLAGS) \
	      $(CRYPTO_LDFLAGS) -lm

# Pull in the header dependencies generated by -MMD (see config.mk).  Each tool
# is compiled+linked in one step, so -MMD writes a .d named after the binary;
# include only those (paths are relative to this directory).
