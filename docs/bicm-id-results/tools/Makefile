# Builds bicm_bench against the scratch worktree (BICM_TREE), whose
# modem/modem_mfsk.c carries the scratch hook (../scratch_instrumentation.diff).
BICM_TREE ?= ../tree
T = $(BICM_TREE)
CFLAGS = -Wall -Wextra -O2 -std=gnu11 -pthread -D_GNU_SOURCE -I$(T) -I$(T)/common -I$(T)/modem -I$(T)/modem/mfsk -I$(T)/modem/freedv -I$(T)/utils
SRC = bicm_bench.c $(T)/modem/modem_mfsk.c $(T)/modem/mfsk/mfsk.c $(T)/modem/mfsk/mfsk_ofdm.c $(T)/modem/mfsk/mfsk_sync.c \
      $(T)/modem/mfsk/mfsk_ldpc.c $(T)/modem/mfsk/mfsk_ldpc_1_16.c $(T)/modem/mfsk/mfsk_ldpc_2_16.c \
      $(T)/modem/mfsk/mfsk_ldpc_3_16.c $(T)/modem/mfsk/mfsk_ldpc_5_16.c $(T)/modem/mfsk/mfsk_ldpc_8_16.c \
      $(T)/utils/bench_common.c $(T)/utils/chanutil.c $(T)/common/watterson.c $(T)/common/mercury_prng.c
bicm_bench: $(SRC)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(T)/modem/freedv/libfreedvdata.a -lm
