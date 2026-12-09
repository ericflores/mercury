O ?= $(OSDM_TREE)
CFLAGS=-O2 -march=native -std=gnu11 -Wall -Wextra -I$(O)/utils -I$(O)/modem/freedv -I$(O)/common -I$(O)/modem -I$(O)
osdm_bench: osdm_bench.c
	gcc $(CFLAGS) -o $@ osdm_bench.c $(O)/utils/bench_common.c $(O)/utils/chanutil.c $(O)/common/watterson.c $(O)/common/mercury_prng.c $(O)/modem/freedv/libfreedvdata.a -lm -pthread
