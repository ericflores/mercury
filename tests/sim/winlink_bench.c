/* A Winlink session's time over the two-FSM sim: what a user waits for.
 *
 *   winlink_bench <seed> <channel> <scenario>
 *   channel  := as conn_bench: cliff:<snr_db> | asym:<fwd_db>:<ret_db> |
 *               fade:<snr_db>[:<doppler_hz>] | nvis
 *   scenario := check | send:<bytes> | recv:<bytes>
 *
 * conn_bench times the connect and the hang-up around one exchange.  A
 * Winlink session is a dialogue (the B2F forwarding protocol): short lines
 * each way before and after the message, and every line is a change of
 * direction that costs a control frame and its guards.  This bench plays the
 * dialogue, each side answering the moment it has its peer's lines (no think
 * time: the host's is on top), and prints where the time went.
 *
 * A is the client and calls; B is the gateway, and speaks first.  The lines
 * and their sizes (representative; the formats are B2F's):
 *
 *   gateway  [WL2K-5.0-B2FWIHJM$]  ;PQ: 12345678  CMS via GWCALL >      60
 *   client   ;FW: CALL  [RMS Express-1.7.20.0-B2FHM$]  ;PR: 87654321
 *            ; GWCALL DE CALL (GRID)                                    79
 *            + FF (nothing to send)                                    + 3
 *            + FC EM <id> <size> <csize> 0  F> <sum>  (one proposal)   + 39
 *   FS Y (take it) 5;  FF (nothing more) 3;  FQ (quit) 3
 *   a message of n compressed bytes goes as n + 26 + n/125 (block headers)
 *
 *   check        gateway banner; client hello+FF; gateway FQ
 *   send:<n>     banner; hello+proposal; FS; the message; FF; FQ
 *   recv:<n>     banner; hello+FF; proposal; FS; the message; FF; FQ
 *
 * The station that gets the last line hangs up.  Prints, in seconds of
 * virtual time from the CONNECT:
 *   connect=  the client connected (-1: not within the limit)
 *   banner=   the gateway's banner delivered to the client
 *   done=     the last line delivered
 *   total=    both ends idle again: the gateway can take the next caller
 *   turns=    changes of direction in the dialogue
 *
 * SIM_TRACE=1 prints every transmission on stderr, one line a frame
 * ("TRACE A 9.480-11.340 mode=111 len=14 keydown"): where the session's
 * seconds went.  docs/connection-audit-results/README.md has an awk split
 * into control, data and silence.
 *
 * The channel is the sim's: frames are judged against each mode's decode
 * point, the modem itself is not run (tests/sim/README.md).
 */
#include "sim_clock.h"
#include "sim_channel.h"
#include "sim_endpoint.h"
#include "sim_core.h"
#include "arq_fsm.h"
#include "carousel.h"
#include "arq_protocol.h"
#include "freedv_api.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* As conn_bench: measured NVIS (pathsim --midlat-dist-nvis --snr 10). */
static const sim_mode_per_t NVIS[] = {
    { FREEDV_MODE_DATAC15, 0.20 }, { FREEDV_MODE_DATAC16, 0.20 },
    { FREEDV_MODE_DATAC13, 0.30 }, { FREEDV_MODE_DATAC14, 0.30 },
    { FREEDV_MODE_DATAC4,  0.45 }, { FREEDV_MODE_DATAC3,  0.67 },
    { FREEDV_MODE_DATAC1,  0.89 }, { FREEDV_MODE_DATAC17, 0.93 },
    { FREEDV_MODE_QAM16C2, 0.95 },
};

#define LIMIT_MS (30 * 60 * 1000ULL)
#define MAX_MSG  48000

static arq_conn_state_t st(sim_endpoint_t *ep) { return sim_endpoint_session(ep)->conn_state; }
static bool idle(sim_endpoint_t *ep)
{
    return st(ep) == ARQ_CONN_DISCONNECTED || st(ep) == ARQ_CONN_LISTENING;
}

typedef struct { int from; size_t n; } step_t; /* from: 0 the client (A), 1 the gateway (B) */

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: %s <seed> <channel> check|send:<bytes>|recv:<bytes>\n", argv[0]); return 1; }
    uint64_t seed = (uint64_t)atoll(argv[1]);
    const char *ch = argv[2], *scen = argv[3];

    enum { BANNER = 60, HELLO = 79, FF = 3, FQ = 3, FS = 5, PROPOSAL = 39 };
    step_t sc[8];
    int ns = 0;
    size_t n = 0;
    if (!strncmp(scen, "send:", 5) || !strncmp(scen, "recv:", 5)) {
        n = (size_t)atol(scen + 5);
        if (n < 1 || n > MAX_MSG) { fprintf(stderr, "message of 1..%d bytes\n", MAX_MSG); return 1; }
        n += 26 + n / 125;
    }
    sc[ns++] = (step_t){ 1, BANNER };
    if (!strcmp(scen, "check")) {
        sc[ns++] = (step_t){ 0, HELLO + FF };
        sc[ns++] = (step_t){ 1, FQ };
    } else if (!strncmp(scen, "send:", 5)) {
        sc[ns++] = (step_t){ 0, HELLO + PROPOSAL };
        sc[ns++] = (step_t){ 1, FS };
        sc[ns++] = (step_t){ 0, n };
        sc[ns++] = (step_t){ 1, FF };
        sc[ns++] = (step_t){ 0, FQ };
    } else if (!strncmp(scen, "recv:", 5)) {
        sc[ns++] = (step_t){ 0, HELLO + FF };
        sc[ns++] = (step_t){ 1, PROPOSAL };
        sc[ns++] = (step_t){ 0, FS };
        sc[ns++] = (step_t){ 1, n };
        sc[ns++] = (step_t){ 0, FF };
        sc[ns++] = (step_t){ 1, FQ };
    } else {
        fprintf(stderr, "unknown scenario %s\n", scen); return 1;
    }

    sim_channel_cfg_t cfg = { .seed = seed, .per = 0.0, .guard_ms = 150 };
    sim_t *s = sim_create(&cfg, "A0AAA", "B0BBB");
    if (!s) return 1;
    if (!strncmp(ch, "cliff:", 6)) {
        sim_set_rx_snr(s, (float)atof(ch + 6));
        sim_set_snr(s, atof(ch + 6));
    } else if (!strncmp(ch, "asym:", 5)) {
        double f = 0, r = 0;
        if (sscanf(ch + 5, "%lf:%lf", &f, &r) != 2) { fprintf(stderr, "asym:<fwd>:<ret>\n"); return 1; }
        sim_set_snr_asym(s, f, r);
    } else if (!strncmp(ch, "fade:", 5)) {
        double m = 0, d = 0.5;
        sscanf(ch + 5, "%lf:%lf", &m, &d);
        sim_set_rx_snr(s, (float)m);
        sim_set_fading(s, m, d);
    } else if (!strcmp(ch, "nvis")) {
        sim_set_mode_per(s, NVIS, (int)(sizeof(NVIS) / sizeof(NVIS[0])), 10.0f);
    } else {
        fprintf(stderr, "unknown channel %s\n", ch); return 1;
    }
    /* As conn_bench: SIM_HD=1 half duplex, SIM_CS=<ms> carrier sense. */
    if (getenv("SIM_HD") && atoi(getenv("SIM_HD")))
        sim_set_half_duplex(s, true);
    if (getenv("SIM_CS"))
        sim_set_carrier_sense(s, true, (uint32_t)atoi(getenv("SIM_CS")));
    if (getenv("CALL_MFSK500")) arq_protocol_set_call_mfsk500(atoi(getenv("CALL_MFSK500")) != 0);

    arq_event_t listen = { .id = ARQ_EV_APP_LISTEN };
    sim_inject(s, sim_b(s), &listen);
    arq_event_t conn = { .id = ARQ_EV_APP_CONNECT };
    snprintf(conn.remote_call, CALLSIGN_MAX_SIZE, "%s", "B0BBB");
    uint64_t t0 = sim_clock_now();
    sim_inject(s, sim_a(s), &conn);

    static uint8_t data[MAX_MSG + 1024], rx[2 * MAX_MSG + 4096];
    for (size_t i = 0; i < sizeof(data); i++) data[i] = (uint8_t)(i * 7 + 1);
    arq_event_t ready = { .id = ARQ_EV_APP_DATA_READY };
    sim_endpoint_t *ep[2] = { sim_a(s), sim_b(s) };
    size_t need[2] = { 0, 0 };  /* what each end must have been delivered so far */
    uint64_t ta = 0, tbanner = 0, tdone = 0;
    bool ok = true;

    /* The gateway speaks the moment it is connected, as an RMS does. */
    while (sim_clock_now() - t0 < LIMIT_MS && st(sim_b(s)) != ARQ_CONN_CONNECTED) {
        if (sim_run_until_idle(s, 100) == 0) break;
        if (!ta && st(sim_a(s)) == ARQ_CONN_CONNECTED) ta = sim_clock_now();
    }
    ok = st(sim_b(s)) == ARQ_CONN_CONNECTED;
    for (int i = 0; ok && i < ns; i++) {
        sim_endpoint_t *from = ep[sc[i].from], *to = ep[!sc[i].from];
        sim_endpoint_queue_tx(from, data, sc[i].n);
        sim_inject(s, from, &ready);
        need[!sc[i].from] += sc[i].n;
        while (sim_clock_now() - t0 < LIMIT_MS && sim_endpoint_delivered(to, rx, sizeof(rx)) < need[!sc[i].from]) {
            if (sim_run_until_idle(s, 100) == 0) break;
            if (!ta && st(sim_a(s)) == ARQ_CONN_CONNECTED) ta = sim_clock_now();
        }
        ok = sim_endpoint_delivered(to, rx, sizeof(rx)) >= need[!sc[i].from];
        if (ok && i == 0) tbanner = sim_clock_now();
        if (ok && i == ns - 1) tdone = sim_clock_now();
    }
    if (!ta && st(sim_a(s)) == ARQ_CONN_CONNECTED) ta = sim_clock_now();

    uint64_t tidle = 0;
    if (ok) {
        /* The station that got the last line hangs up. */
        arq_event_t disc = { .id = ARQ_EV_APP_DISCONNECT };
        sim_inject(s, ep[!sc[ns - 1].from], &disc);
        while (sim_clock_now() - t0 < LIMIT_MS && !tidle) {
            bool moved = sim_run_until_idle(s, 100) != 0;
            if (idle(sim_a(s)) && idle(sim_b(s))) tidle = sim_clock_now();
            if (!moved) break;
        }
    }
#define S(t) ((t) ? ((t) - t0) / 1000.0 : -1.0)
    printf("seed=%llu chan=%s scen=%s connect=%.1f banner=%.1f done=%.1f total=%.1f turns=%d coll=%d\n",
           (unsigned long long)seed, ch, scen, S(ta), S(tbanner), S(tdone), S(tidle), ns - 1, sim_collisions(s));
    sim_destroy(s);
    return 0;
}
