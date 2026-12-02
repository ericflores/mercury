/* tests/sim/test_car_known_bits.c -- what a station knows of the next control
 * frame before it decodes it (datalink_arq/arq_known_bits.c,
 * docs/improvements/38)
 *
 * What must hold:
 *  - each type's pinned bits are exactly those Part A of
 *    docs/OSD-KNOWN-BITS-FINDINGS.md classes as certain (the masks it
 *    lists, bit for bit);
 *  - a CALL, ACCEPT and DISCONNECT built by arq_protocol.c, whatever the
 *    fields the receiver cannot know, carry the pinned values;
 *  - the prediction for each connection state is the one documented, never
 *    more than ARQ_KB_MAX_HYP hypotheses;
 *  - with no sink (the switch off) nothing is published;
 *  - in whole sessions through the real FSM and carousel (connect, transfers
 *    each way, losses, hang-ups), every control frame a station decodes
 *    matches, on every pinned bit, the hypothesis of its own type the station
 *    held at that moment, and never one of another type.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "unity.h"
#include "sim_clock.h"
#include "sim_channel.h"
#include "sim_endpoint.h"
#include "sim_core.h"

#include "arq_fsm.h"
#include "arq_known_bits.h"
#include "arq_protocol.h"
#include "carousel.h"
#include "framer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern void init_model(void);

void setUp(void) {}
void tearDown(void) {}

static uint64_t rng_s = 88172645463325252ULL;
static uint32_t rnd(void)
{
    rng_s ^= rng_s << 13; rng_s ^= rng_s >> 7; rng_s ^= rng_s << 17;
    return (uint32_t)(rng_s >> 11);
}

static void hex14(const uint8_t *b, char *out)
{
    for (int i = 0; i < ARQ_KB_BYTES; i++) sprintf(out + 2 * i, "%02x", b[i]);
}

static bool matches(const arq_kb_hyp_t *h, const uint8_t *frame)
{
    for (int i = 0; i < ARQ_KB_BYTES; i++)
        if ((frame[i] & h->mask[i]) != h->value[i]) return false;
    return true;
}

/* Part A's masks (docs/osd-known-bits-results/RESULTS.md, "Field by field";
 * ACCEPT's is the one Part B pinned). */
static void check_mask(const arq_kb_hyp_t *h, const char *hex, int bits, int crc_class)
{
    char got[2 * ARQ_KB_BYTES + 1];
    hex14(h->mask, got);
    TEST_ASSERT_EQUAL_STRING(hex, got);
    TEST_ASSERT_EQUAL_INT(bits, arq_kb_bits(h));
    TEST_ASSERT_EQUAL_INT(crc_class, h->crc_class);
    for (int i = 0; i < ARQ_KB_BYTES; i++) TEST_ASSERT_EQUAL_HEX8(0, h->value[i] & ~h->mask[i]);
}

static void test_masks_are_part_a(void)
{
    arq_kb_hyp_t h;
    TEST_ASSERT_TRUE(arq_kb_accept(&h, 0x34, "TESTA", "TESTB"));
    check_mask(&h, "ecffffffffff0000f000ffffffff", 81, ARQ_KB_CRC_PLAIN);
    TEST_ASSERT_TRUE(arq_kb_call(&h, "TESTB"));
    check_mask(&h, "ec81ffff00000000000000000000", 23, ARQ_KB_CRC_PLAIN);
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_STATUS));
    check_mask(&h, "c0feffffffffffffffffff1cff00", 92, ARQ_KB_CRC_SEEDED);
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_REQ));
    check_mask(&h, "c000ffffffffffffffffff1cf000", 81, ARQ_KB_CRC_SEEDED);
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_POLL));
    check_mask(&h, "000000ffffffffffffffff000000", 64, ARQ_KB_CRC_SEEDED);
    TEST_ASSERT_TRUE(arq_kb_disconnect(&h, 0x34));
    check_mask(&h, "ffffffffffff00ff000000000000", 56, ARQ_KB_CRC_PLAIN);
    /* the values the fixed fields take */
    char v[2 * ARQ_KB_BYTES + 1];
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_STATUS));
    hex14(h.value, v);
    TEST_ASSERT_EQUAL_STRING("8000000000000000000000000000", v);
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_REQ));
    hex14(h.value, v);
    TEST_ASSERT_EQUAL_STRING("4000000000000000000000000000", v);
    TEST_ASSERT_TRUE(arq_kb_carousel(&h, ARQ_KB_POLL));
    hex14(h.value, v);
    TEST_ASSERT_EQUAL_STRING("000000ffffffffffffffff000000", v);
    TEST_ASSERT_TRUE(arq_kb_disconnect(&h, 0x34));
    hex14(h.value, v);
    TEST_ASSERT_EQUAL_STRING("0004003400000000000000000000", v);
    /* no callsign, no hypothesis */
    TEST_ASSERT_FALSE(arq_kb_call(&h, ""));
    TEST_ASSERT_FALSE(arq_kb_call(&h, NULL));
    TEST_ASSERT_FALSE(arq_kb_accept(&h, 2, "TESTA", ""));
    TEST_ASSERT_FALSE(arq_kb_carousel(&h, ARQ_KB_CALL));
}

static void random_call(char *out)
{
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    int n = 3 + (int)(rnd() % 5);
    for (int i = 0; i < n; i++) out[i] = A[rnd() % 36];
    out[n] = 0;
    if (rnd() % 3 == 0) snprintf(out + n, 4, "-%u", rnd() % 16);
}

/* The frames arq_protocol.c builds, every field the receiver cannot know
 * drawn at random, carry the pinned values. */
static void test_values_match_the_builders(void)
{
    static const int bws[] = { ARQ_BANDWIDTH_NARROW_HZ, ARQ_BANDWIDTH_FULL_HZ, ARQ_BANDWIDTH_TACTICAL_HZ };
    init_model();
    for (int t = 0; t < 1000; t++) {
        char me[16], peer[16];
        random_call(me);
        random_call(peer);
        uint8_t sid = (uint8_t)((rnd() % 63 + 1) << 1);     /* as fsm_disconnected draws it */
        int bw = bws[rnd() % 3];
        bool tx_mfsk = rnd() & 1;
        uint8_t f[ARQ_CONTROL_FRAME_SIZE + 2];
        arq_kb_hyp_t h;

        /* the ACCEPT the callee (peer) sends us, the caller */
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_CONTROL_FRAME_SIZE,
                              arq_protocol_build_accept(f, sizeof(f), sid, peer, me, bw, (int)(rnd() % 7),
                                                        rnd() & 1, (float)((int)(rnd() % 60) - 30),
                                                        (uint16_t)rnd(), tx_mfsk));
        TEST_ASSERT_TRUE(arq_kb_accept(&h, sid, me, peer));
        TEST_ASSERT_TRUE_MESSAGE(matches(&h, f), "an ACCEPT does not carry what the caller pins");
        arq_accept_t acc;
        TEST_ASSERT_EQUAL_INT(0, arq_protocol_parse_accept(f, ARQ_CONTROL_FRAME_SIZE, &acc));

        /* the CALL a listener hears, for its callsign */
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_CONTROL_FRAME_SIZE,
                              arq_protocol_build_call(f, sizeof(f), sid, peer, me, bw, tx_mfsk));
        TEST_ASSERT_TRUE(arq_kb_call(&h, me));
        TEST_ASSERT_TRUE_MESSAGE(matches(&h, f), "a CALL does not carry what the listener pins");
        /* ...and not one for another callsign */
        char other[24];
        snprintf(other, sizeof(other), "%sX", me);
        TEST_ASSERT_TRUE(arq_kb_call(&h, other));
        TEST_ASSERT_FALSE(matches(&h, f));

        /* the session's DISCONNECT, padded on the air as send_frame pads it */
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_FRAME_HDR_SIZE,
                              arq_protocol_build_disconnect(f, sizeof(f), sid, (uint8_t)rnd()));
        TEST_ASSERT_TRUE(arq_kb_disconnect(&h, sid));
        TEST_ASSERT_TRUE(matches(&h, f));
        TEST_ASSERT_TRUE(arq_kb_disconnect(&h, (uint8_t)(sid ^ 0x02)));
        TEST_ASSERT_FALSE(matches(&h, f));
    }
}

static int types(const arq_kb_set_t *s, int i) { return i < s->n ? s->h[i].type : ARQ_KB_NONE; }

static void test_predict_by_state(void)
{
    arq_kb_set_t s;
    arq_kb_in_t in = { .session_id = 0x34, .my_call = "TESTA", .remote_call = "TESTB" };

    in.state = ARQ_CONN_DISCONNECTED;
    TEST_ASSERT_EQUAL_INT(0, arq_kb_predict(&in, &s));

    in.state = ARQ_CONN_CALLING;
    TEST_ASSERT_EQUAL_INT(1, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_ACCEPT, types(&s, 0));

    in.state = ARQ_CONN_LISTENING;
    TEST_ASSERT_EQUAL_INT(1, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_CALL, types(&s, 0));
    in.secondary = "TESTA-7";
    TEST_ASSERT_EQUAL_INT(2, arq_kb_predict(&in, &s));
    arq_kb_hyp_t h;
    arq_kb_call(&h, "TESTA-7");
    TEST_ASSERT_EQUAL_MEMORY(&h, &s.h[1], sizeof(h));
    in.secondary = NULL;

    in.state = ARQ_CONN_ACCEPTING;
    in.dialed_call = "TESTA-1";
    TEST_ASSERT_EQUAL_INT(1, arq_kb_predict(&in, &s));      /* no seed yet: no poll */
    arq_kb_call(&h, "TESTA-1");
    TEST_ASSERT_EQUAL_MEMORY(&h, &s.h[0], sizeof(h));
    in.seeded = true;
    TEST_ASSERT_EQUAL_INT(2, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_POLL, types(&s, 1));
    in.dialed_call = "";
    arq_kb_predict(&in, &s);
    arq_kb_call(&h, "TESTA");
    TEST_ASSERT_EQUAL_MEMORY(&h, &s.h[0], sizeof(h));

    in.state = ARQ_CONN_CONNECTED;
    in.car_active = true;
    in.master = true;
    TEST_ASSERT_EQUAL_INT(2, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_STATUS, types(&s, 0));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_DISCONNECT, types(&s, 1));
    in.master = false;
    arq_kb_predict(&in, &s);
    TEST_ASSERT_EQUAL_INT(ARQ_KB_POLL, types(&s, 0));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_DISCONNECT, types(&s, 1));
    in.opened_block = true;
    arq_kb_predict(&in, &s);
    TEST_ASSERT_EQUAL_INT(ARQ_KB_REQ, types(&s, 0));
    in.seeded = false;
    TEST_ASSERT_EQUAL_INT(1, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_DISCONNECT, types(&s, 0));

    in.state = ARQ_CONN_DISCONNECTING;
    TEST_ASSERT_EQUAL_INT(1, arq_kb_predict(&in, &s));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_DISCONNECT, types(&s, 0));
    arq_kb_disconnect(&h, 0x34);
    TEST_ASSERT_EQUAL_MEMORY(&h, &s.h[0], sizeof(h));
}

static int sunk;
static arq_kb_set_t sunk_set;
static void sink(const arq_kb_set_t *set) { sunk++; sunk_set = *set; }

static void test_publish_only_when_asked(void)
{
    arq_kb_in_t in = { .state = ARQ_CONN_CALLING, .session_id = 6, .my_call = "TESTA", .remote_call = "TESTB" };
    arq_kb_set_t last;
    memset(&last, 0x5A, sizeof(last));
    arq_kb_set_t before = last;
    sunk = 0;
    TEST_ASSERT_FALSE(arq_kb_publish(&in, &last, NULL));
    TEST_ASSERT_EQUAL_MEMORY(&before, &last, sizeof(last));     /* off: not even computed */
    memset(&last, 0, sizeof(last));
    TEST_ASSERT_TRUE(arq_kb_publish(&in, &last, sink));
    TEST_ASSERT_EQUAL_INT(1, sunk);
    TEST_ASSERT_EQUAL_INT(ARQ_KB_ACCEPT, sunk_set.h[0].type);
    TEST_ASSERT_FALSE(arq_kb_publish(&in, &last, sink));        /* unchanged: not again */
    TEST_ASSERT_EQUAL_INT(1, sunk);
    in.state = ARQ_CONN_DISCONNECTED;
    TEST_ASSERT_TRUE(arq_kb_publish(&in, &last, sink));         /* ...and the empty set too */
    TEST_ASSERT_EQUAL_INT(2, sunk);
    TEST_ASSERT_EQUAL_INT(0, sunk_set.n);
}

/* ---- whole sessions ---- */

typedef struct {
    int frames;
    int checked[8], wrong[8];          /* the frame against its own type's hypothesis */
    int covered[8], uncovered[8];      /* ...which the prediction held, or not */
    int other_type_matched;            /* a held hypothesis of another type matched */
} tap_t;

static int true_type(bool seeded, const uint8_t *b, size_t len)
{
    if (len < ARQ_KB_BYTES) return ARQ_KB_NONE;
    if (seeded) {
        int t = b[0] >> 6;
        return t == 1 ? ARQ_KB_REQ : t == 2 ? ARQ_KB_STATUS : ARQ_KB_POLL;
    }
    int pt = frame_header_packet_type(b[0]);
    if (pt == PACKET_TYPE_ARQ_CALL2) return (b[1] & ARQ_CONNECT_ACCEPT_FLAG) ? ARQ_KB_ACCEPT : ARQ_KB_CALL;
    if (pt == PACKET_TYPE_ARQ_CONTROL && b[ARQ_HDR_SUBTYPE_IDX] == ARQ_SUBTYPE_DISCONNECT) return ARQ_KB_DISCONNECT;
    return ARQ_KB_NONE;
}

/* The hypothesis of type ty as the receiver in this state would form it,
 * held or not: what that type fixes is certain whatever the prediction
 * chose.  false where the state cannot form it (a poll to an end that has
 * opened a block, an ACCEPT to an end that is not calling). */
static bool own_type(int ty, const arq_kb_in_t *in, arq_kb_hyp_t *h)
{
    switch (ty) {
    case ARQ_KB_CALL:       return arq_kb_call(h, in->my_call);
    case ARQ_KB_ACCEPT:     return in->state == ARQ_CONN_CALLING &&
                                   arq_kb_accept(h, in->session_id, in->my_call, in->remote_call);
    case ARQ_KB_STATUS:
    case ARQ_KB_REQ:        return arq_kb_carousel(h, ty);
    case ARQ_KB_POLL:       return !in->opened_block && arq_kb_carousel(h, ty);
    case ARQ_KB_DISCONNECT: return arq_kb_disconnect(h, in->session_id);
    default:                return false;
    }
}

static void tap(void *ctx, sim_endpoint_t *rx, bool seeded, const uint8_t *b, size_t len)
{
    tap_t *t = ctx;
    arq_session_t *ss = sim_endpoint_session(rx);
    arq_kb_in_t in = {
        .state        = (int)ss->conn_state,
        .session_id   = ss->session_id,
        .seeded       = ss->crc_seed != 0,
        .car_active   = ss->car_active,
        .master       = ss->car && car_is_master(ss->car),
        .opened_block = ss->car && car_opened_block(ss->car),
        .my_call      = sim_endpoint_call(rx),
        .remote_call  = ss->remote_call,
        .dialed_call  = ss->local_call,
        .secondary    = NULL,
    };
    int ty = true_type(seeded, b, len);
    t->frames++;
    arq_kb_hyp_t own;
    if (own_type(ty, &in, &own)) {
        TEST_ASSERT_EQUAL_INT(seeded ? ARQ_KB_CRC_SEEDED : ARQ_KB_CRC_PLAIN, own.crc_class);
        t->checked[ty]++;
        if (!matches(&own, b)) {
            char hx[2 * ARQ_KB_BYTES + 1];
            hex14(b, hx);
            printf("    MISMATCH: %s frame %s at a station in state %d\n", arq_kb_type_name(ty), hx, in.state);
            t->wrong[ty]++;
        }
    }
    arq_kb_set_t set;
    TEST_ASSERT_TRUE(arq_kb_predict(&in, &set) <= ARQ_KB_MAX_HYP);
    bool covered = false;
    for (int i = 0; i < set.n; i++) {
        if (set.h[i].type == ty) {
            covered = true;
            TEST_ASSERT_EQUAL_MEMORY(&own, &set.h[i], sizeof(own));
        } else if (matches(&set.h[i], b)) {
            t->other_type_matched++;
        }
    }
    if (covered) t->covered[ty]++;
    else t->uncovered[ty]++;
}

static void fill(uint8_t *b, size_t n, int k)
{
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)((i * (size_t)k + 7) & 0xFF);
}

/* One session: A calls B; A sends a_len bytes, B b_len; per frame loss per;
 * then `who` hangs up (0 A, 1 B). */
static void session(tap_t *t, uint64_t seed, double per, size_t a_len, size_t b_len, int who)
{
    static uint8_t ab[16384], ba[16384];
    fill(ab, sizeof(ab), 13);
    fill(ba, sizeof(ba), 29);
    sim_channel_cfg_t chan = { .seed = seed, .per = per, .guard_ms = 100 };
    sim_t *s = sim_create(&chan, "A0AAA", "B0BBB");
    TEST_ASSERT_NOT_NULL(s);
    sim_set_half_duplex(s, true);
    sim_set_carrier_sense(s, true, 400);
    sim_set_rx_tap(s, tap, t);
    if (a_len) sim_endpoint_queue_tx(sim_a(s), ab, a_len);
    if (b_len) sim_endpoint_queue_tx(sim_b(s), ba, b_len);
    arq_event_t listen = { .id = ARQ_EV_APP_LISTEN };
    sim_inject(s, sim_b(s), &listen);
    arq_event_t conn = { .id = ARQ_EV_APP_CONNECT };
    snprintf(conn.remote_call, CALLSIGN_MAX_SIZE, "%s", "B0BBB");
    sim_inject(s, sim_a(s), &conn);
    sim_run_until_idle(s, 1800000);
    arq_event_t disc = { .id = ARQ_EV_APP_DISCONNECT };
    sim_inject(s, who ? sim_b(s) : sim_a(s), &disc);
    sim_run_until_idle(s, 600000);
    sim_destroy(s);
}

static void test_sessions_every_control_frame(void)
{
    static const int T[] = { ARQ_KB_CALL, ARQ_KB_ACCEPT, ARQ_KB_POLL, ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_DISCONNECT };
    tap_t t;
    memset(&t, 0, sizeof(t));
    for (uint64_t seed = 1; seed <= 6; seed++) {
        session(&t, seed, 0.0, 4096, 0, 0);
        session(&t, 100 + seed, 0.25, 4096, 0, 1);
        session(&t, 200 + seed, 0.10, 2048, 2048, (int)(seed & 1));
        session(&t, 300 + seed, 0.20, 0, 4096, 0);
    }
    printf("    %d control frames decoded; per type: checked against its own type / wrong; "
           "held by the prediction / not held:\n", t.frames);
    for (int i = 0; i < 6; i++)
        printf("      %-10s %4d / %d;  %4d / %d\n", arq_kb_type_name(T[i]), t.checked[T[i]], t.wrong[T[i]],
               t.covered[T[i]], t.uncovered[T[i]]);
    printf("      a held hypothesis of another type matched: %d\n", t.other_type_matched);
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_INT(0, t.wrong[i]);
    TEST_ASSERT_EQUAL_INT(0, t.other_type_matched);
    /* every type was met and checked, and every one the prediction holds */
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_TRUE_MESSAGE(t.checked[T[i]] > 0, arq_kb_type_name(T[i]));
        TEST_ASSERT_TRUE_MESSAGE(t.covered[T[i]] > 0 || T[i] == ARQ_KB_REQ, arq_kb_type_name(T[i]));
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_masks_are_part_a);
    RUN_TEST(test_values_match_the_builders);
    RUN_TEST(test_predict_by_state);
    RUN_TEST(test_publish_only_when_asked);
    RUN_TEST(test_sessions_every_control_frame);
    return UNITY_END();
}
