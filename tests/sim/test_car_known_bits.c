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
 *    held at that moment, and never one of another type;
 *  - on the MFSK floor (docs/KNOWN-BITS-FLOOR-FINDINGS.md), the same for
 *    every control frame of sessions held below DATAC16's reach, against the
 *    hypotheses laid out as the floor sends them (arq_kb_floor_layout): the
 *    CALL, ACCEPT and DISCONNECT padded by arq_fsm.c's send_frame, the POLL,
 *    REQ and STATUS behind the mark of carousel.c's put_ctl, every one of
 *    the 98 bytes; and no floor data frame matches any hypothesis.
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
#include "freedv_api.h"   /* FREEDV_MODE_DATAC16: ARQ_CONTROL_MODE */
#include "modem_mfsk.h"

#include <math.h>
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
    check_mask(&h, "ecffffffffff0000e000ffffffff", 80, ARQ_KB_CRC_PLAIN);
    TEST_ASSERT_TRUE(arq_kb_call(&h, "TESTB"));
    check_mask(&h, "ec80ffff00000000000000000000", 22, ARQ_KB_CRC_PLAIN);
    /* the same whether or not the CALL offered encryption: the answer bit is
     * a field of the parser's, never pinned */
    TEST_ASSERT_TRUE(arq_kb_accept(&h, 0x35, "TESTA", "TESTB"));
    check_mask(&h, "ecffffffffff0000e000ffffffff", 80, ARQ_KB_CRC_PLAIN);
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
        if (rnd() & 1) sid |= ARQ_CALL_CRYPTO_OFFER;        /* an encryption offer (arq_crypto.h) */
        int bw = bws[rnd() % 3];
        bool tx_mfsk = rnd() & 1;
        uint8_t f[ARQ_CONTROL_FRAME_SIZE + 2];
        arq_kb_hyp_t h;

        /* the ACCEPT the callee (peer) sends us, the caller */
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_CONTROL_FRAME_SIZE,
                              arq_protocol_build_accept(f, sizeof(f), sid, peer, me, bw, (int)(rnd() % 7),
                                                        rnd() & 1, (float)((int)(rnd() % 60) - 30),
                                                        (uint16_t)rnd(), tx_mfsk,
                                                        (sid & ARQ_CALL_CRYPTO_OFFER) && (rnd() & 1)));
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

/* The masks follow the parsers.  Every CALL, ACCEPT and DISCONNECT the
 * builders make, with every legal value of each field, (1) is taken by the
 * receiver's own checks and (2) matches the hypothesis; and (3) flipping any
 * one pinned bit must make the receiver drop the frame.  A pinned bit whose
 * flip the receiver still takes is a bit the parser reads as variable: the
 * mask knows more than the parser, and a build whose connect frame grows a
 * field there would lose every recovery of that frame with nothing to show
 * for it.  `loose` gathers those bits; for the CALL and the ACCEPT there
 * must be none.  The DISCONNECT's are listed: its flags, sequence, ack and
 * delay bytes, which the receiver does not read and this minor's builder
 * always sends as zero (arq_known_bits.c says why that holds). */
static bool accept_taken(const uint8_t *f, uint8_t sid, const char *me, const char *peer)
{
    arq_accept_t a;
    return arq_protocol_connect_compatible(f) &&
           arq_protocol_parse_accept(f, ARQ_CONTROL_FRAME_SIZE, &a) == 0 &&
           a.session_id == (sid & ARQ_CONNECT_SESSION_MASK) &&
           arq_protocol_connect_dst_matches(f, ARQ_CONTROL_FRAME_SIZE, me) &&
           a.called_crc == arq_protocol_callsign_crc16(peer);
}

static bool call_taken(const uint8_t *f, const char *me)
{
    uint8_t sid; char caller[CALLSIGN_MAX_SIZE]; int bw; bool txm;
    return arq_protocol_connect_version_ok(f, ARQ_CONTROL_FRAME_SIZE) &&
           !(f[ARQ_CONNECT_SESSION_IDX] & ARQ_CONNECT_ACCEPT_FLAG) &&
           arq_protocol_connect_compatible(f) &&
           arq_protocol_parse_call(f, ARQ_CONTROL_FRAME_SIZE, &sid, caller, &bw, &txm) == 0 &&
           arq_protocol_connect_dst_matches(f, ARQ_CONTROL_FRAME_SIZE, me);
}

static bool disconnect_taken(const uint8_t *f, uint8_t sid)
{
    arq_frame_hdr_t hdr;
    return arq_protocol_decode_hdr(f, ARQ_CONTROL_FRAME_SIZE, &hdr) == 0 &&
           hdr.packet_type == PACKET_TYPE_ARQ_CONTROL && hdr.subtype == ARQ_SUBTYPE_DISCONNECT &&
           hdr.session_id == sid;                  /* arq.c's frame handler, fsm's session check */
}

typedef bool (*taken_fn)(const uint8_t *f, const void *who);
typedef struct { uint8_t sid; const char *me, *peer; } who_t;
static bool t_accept(const uint8_t *f, const void *w) { const who_t *x = w; return accept_taken(f, x->sid, x->me, x->peer); }
static bool t_call(const uint8_t *f, const void *w) { const who_t *x = w; return call_taken(f, x->me); }
static bool t_disc(const uint8_t *f, const void *w) { const who_t *x = w; return disconnect_taken(f, x->sid); }

static long g_flip_frames;
static void flip_pinned(const arq_kb_hyp_t *h, const uint8_t *f, taken_fn taken, const who_t *w, uint8_t *loose)
{
    TEST_ASSERT_TRUE_MESSAGE(taken(f, w), "the receiver does not take a frame its own builder made");
    TEST_ASSERT_TRUE_MESSAGE(matches(h, f), "a built frame does not carry what is pinned");
    g_flip_frames++;
    for (int i = 0; i < ARQ_KB_BYTES; i++)
        for (int b = 0; b < 8; b++) {
            if (!(h->mask[i] >> b & 1)) continue;
            uint8_t g[ARQ_CONTROL_FRAME_SIZE];
            memcpy(g, f, sizeof(g));
            g[i] ^= (uint8_t)(1u << b);
            if (taken(g, w)) loose[i] |= (uint8_t)(1u << b);
        }
}

static void test_masks_follow_the_parsers(void)
{
    static const int bws[] = { ARQ_BANDWIDTH_NARROW_HZ, ARQ_BANDWIDTH_FULL_HZ, ARQ_BANDWIDTH_TACTICAL_HZ };
    static const float snrs[] = { NAN, -30.0f, 0.0f, 29.0f };
    static const uint16_t nonces[] = { 0x0000, 0xFFFF, 0x5A5A, 0x0001, 0x8000 };
    static const char *calls[][2] = { { "TESTA", "TESTB" }, { "K1ABC-15", "PY2XYZ" }, { "AB1", "ZZ9ZZZ-1" } };
    uint8_t loose[ARQ_KB_BYTES], f[ARQ_CONTROL_FRAME_SIZE + 2];
    char got[2 * ARQ_KB_BYTES + 1];
    arq_kb_hyp_t h;
    init_model();
    TEST_ASSERT_EQUAL_INT(ARQ_KB_BYTES, ARQ_CONTROL_FRAME_SIZE);

    /* ACCEPT: every bandwidth, start rung, deaf bit, encryption answer (only
     * to an offer), TX-MFSK bit, session id, and a spread of SNR and nonce */
    memset(loose, 0, sizeof(loose));
    g_flip_frames = 0;
    for (int c = 0; c < 3; c++)
    for (int sid = 2; sid < 128; sid++)
    for (int bw = 0; bw < 3; bw++)
    for (int lv = 0; lv < 7; lv++)
    for (int v = 0; v < 8; v++) {          /* deaf, tx_mfsk, crypto */
        bool crypto = v & 4;
        if (crypto && !(sid & ARQ_CALL_CRYPTO_OFFER)) continue;
        who_t w = { (uint8_t)sid, calls[c][0], calls[c][1] };
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_CONTROL_FRAME_SIZE,
                              arq_protocol_build_accept(f, sizeof(f), w.sid, w.peer, w.me, bws[bw], lv, v & 1,
                                                        snrs[(sid + lv) % 4], nonces[(sid + bw + v) % 5],
                                                        (v & 2) != 0, crypto));
        TEST_ASSERT_TRUE(arq_kb_accept(&h, w.sid, w.me, w.peer));
        flip_pinned(&h, f, t_accept, &w, loose);
    }
    hex14(loose, got);
    printf("# ACCEPT: %ld frames, each pinned bit flipped; still taken: %s\n", g_flip_frames, got);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("0000000000000000000000000000", got,
                                     "arq_kb_accept pins a bit that arq_protocol_parse_accept reads as variable");

    /* CALL: every session id (its low bit the encryption offer), bandwidth
     * and TX-MFSK bit */
    memset(loose, 0, sizeof(loose));
    g_flip_frames = 0;
    for (int c = 0; c < 3; c++)
    for (int sid = 2; sid < 128; sid++)
    for (int bw = 0; bw < 3; bw++)
    for (int txm = 0; txm < 2; txm++) {
        who_t w = { (uint8_t)sid, calls[c][0], calls[c][1] };
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_CONTROL_FRAME_SIZE,
                              arq_protocol_build_call(f, sizeof(f), w.sid, w.peer, w.me, bws[bw], txm));
        TEST_ASSERT_TRUE(arq_kb_call(&h, w.me));
        flip_pinned(&h, f, t_call, &w, loose);
    }
    hex14(loose, got);
    printf("# CALL: %ld frames, each pinned bit flipped; still taken: %s\n", g_flip_frames, got);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("0000000000000000000000000000", got,
                                     "arq_kb_call pins a bit that arq_protocol_parse_call reads as variable");

    /* DISCONNECT: every session id and SNR byte.  The receiver reads the
     * type, the subtype and the session id; the flags, sequence, ack and
     * delay bytes are this minor's builder's zeros. */
    memset(loose, 0, sizeof(loose));
    g_flip_frames = 0;
    for (int sid = 0; sid < 256; sid++)
    for (int snr = 0; snr < 256; snr++) {
        who_t w = { (uint8_t)sid, NULL, NULL };
        memset(f, 0, sizeof(f));
        TEST_ASSERT_EQUAL_INT(ARQ_FRAME_HDR_SIZE, arq_protocol_build_disconnect(f, sizeof(f), w.sid, (uint8_t)snr));
        TEST_ASSERT_TRUE(arq_kb_disconnect(&h, w.sid));
        flip_pinned(&h, f, t_disc, &w, loose);
    }
    hex14(loose, got);
    printf("# DISCONNECT: %ld frames, each pinned bit flipped; still taken: %s\n", g_flip_frames, got);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("1f00ff00ffff00ff000000000000", got,
                                     "the DISCONNECT's builder-constant pins changed: see arq_known_bits.c");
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
    /* the same on the floor, against the floor layouts */
    int f_frames, f_data, f_data_matched;
    int f_checked[8], f_wrong[8], f_covered[8], f_uncovered[8];
    int f_other_type_matched;
    int f_bits_min[8], f_bits_max[8];  /* the bits the own-type layouts pinned */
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

/* A frame on the floor: what its type's hypothesis pins, laid out as the
 * floor sends it, is what the frame carries, every bit of the 98 bytes. */
static bool floor_matches(const arq_kb_hyp_t *h, const uint8_t *frame, size_t len, int *bits)
{
    uint8_t v[ARQ_KB_FLOOR_BYTES], m[ARQ_KB_FLOOR_BYTES];
    int n = arq_kb_floor_layout(h, ARQ_KB_FLOOR_BYTES, v, m);
    TEST_ASSERT_TRUE(n > 0);
    if (bits) *bits = n;
    TEST_ASSERT_EQUAL_INT(ARQ_KB_FLOOR_BYTES, (int)len);
    for (int i = 0; i < ARQ_KB_FLOOR_BYTES; i++)
        if ((frame[i] & m[i]) != v[i]) return false;
    return true;
}

static int floor_true_type(bool seeded, const uint8_t *b, size_t len)
{
    if (len < 1 + ARQ_KB_BYTES) return ARQ_KB_NONE;
    if (seeded) {
        if (b[0] != CAR_CTL_FLOOR_MARK) return ARQ_KB_NONE;     /* a data frame */
        int t = b[1] >> 6;
        return t == 1 ? ARQ_KB_REQ : t == 2 ? ARQ_KB_STATUS : ARQ_KB_POLL;
    }
    int pt = frame_header_packet_type(b[0]);
    if (pt == PACKET_TYPE_ARQ_CALL2) return (b[1] & ARQ_CONNECT_ACCEPT_FLAG) ? ARQ_KB_ACCEPT : ARQ_KB_CALL;
    if (pt == PACKET_TYPE_ARQ_CONTROL && b[ARQ_HDR_SUBTYPE_IDX] == ARQ_SUBTYPE_DISCONNECT) return ARQ_KB_DISCONNECT;
    return ARQ_KB_NONE;
}

static bool own_type(int ty, const arq_kb_in_t *in, arq_kb_hyp_t *h);

static void tap_floor(tap_t *t, const arq_kb_in_t *in, bool seeded, const uint8_t *b, size_t len)
{
    int ty = floor_true_type(seeded, b, len);
    t->f_frames++;
    arq_kb_set_t set;
    TEST_ASSERT_TRUE(arq_kb_predict(in, &set) <= ARQ_KB_MAX_HYP);
    if (ty == ARQ_KB_NONE) {
        /* a data frame: no hypothesis may take it for a control frame */
        t->f_data++;
        for (int i = 0; i < set.n; i++)
            if (floor_matches(&set.h[i], b, len, NULL)) t->f_data_matched++;
        return;
    }
    arq_kb_hyp_t own;
    if (own_type(ty, in, &own)) {
        TEST_ASSERT_EQUAL_INT(seeded ? ARQ_KB_CRC_SEEDED : ARQ_KB_CRC_PLAIN, own.crc_class);
        t->f_checked[ty]++;
        int bits = 0;
        if (!floor_matches(&own, b, len, &bits)) {
            printf("    FLOOR MISMATCH: %s frame at a station in state %d:", arq_kb_type_name(ty), in->state);
            for (size_t i = 0; i < len; i++) printf("%02x", b[i]);
            printf("\n");
            t->f_wrong[ty]++;
        }
        if (!t->f_bits_min[ty] || bits < t->f_bits_min[ty]) t->f_bits_min[ty] = bits;
        if (bits > t->f_bits_max[ty]) t->f_bits_max[ty] = bits;
    }
    bool covered = false;
    for (int i = 0; i < set.n; i++) {
        if (set.h[i].type == ty) covered = true;
        else if (floor_matches(&set.h[i], b, len, NULL)) t->f_other_type_matched++;
    }
    if (covered) t->f_covered[ty]++;
    else t->f_uncovered[ty]++;
}

static void tap(void *ctx, sim_endpoint_t *rx, int mode, bool seeded, const uint8_t *b, size_t len)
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
    if (!ARQ_MODE_IS_CONTROL(mode)) {   /* the short control frame carries the same 14 bytes */
        if (arq_kb_floor_mode(mode)) tap_floor(t, &in, seeded, b, len);
        return;                         /* the 2 kHz MFSK rung: data only */
    }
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
 * then `who` hangs up (0 A, 1 B).  snr_db (not NAN): the channel's SNR, the
 * mode-aware cliff model of the sim (below about -7.5 dB the control goes
 * on the floor).  Callsigns a and b. */
static void session_at(tap_t *t, uint64_t seed, double per, size_t a_len, size_t b_len, int who,
                       double snr_db, const char *a, const char *b)
{
    static uint8_t ab[16384], ba[16384];
    fill(ab, sizeof(ab), 13);
    fill(ba, sizeof(ba), 29);
    sim_channel_cfg_t chan = { .seed = seed, .per = per, .guard_ms = 100 };
    sim_t *s = sim_create(&chan, a, b);
    TEST_ASSERT_NOT_NULL(s);
    if (!isnan(snr_db)) sim_set_snr(s, snr_db);
    sim_set_half_duplex(s, true);
    sim_set_carrier_sense(s, true, 400);
    sim_set_rx_tap(s, tap, t);
    if (a_len) sim_endpoint_queue_tx(sim_a(s), ab, a_len);
    if (b_len) sim_endpoint_queue_tx(sim_b(s), ba, b_len);
    arq_event_t listen = { .id = ARQ_EV_APP_LISTEN };
    sim_inject(s, sim_b(s), &listen);
    arq_event_t conn = { .id = ARQ_EV_APP_CONNECT };
    snprintf(conn.remote_call, CALLSIGN_MAX_SIZE, "%s", b);
    sim_inject(s, sim_a(s), &conn);
    sim_run_until_idle(s, 1800000);
    arq_event_t disc = { .id = ARQ_EV_APP_DISCONNECT };
    sim_inject(s, who ? sim_b(s) : sim_a(s), &disc);
    sim_run_until_idle(s, 600000);
    sim_destroy(s);
}

static void session(tap_t *t, uint64_t seed, double per, size_t a_len, size_t b_len, int who)
{
    session_at(t, seed, per, a_len, b_len, who, NAN, "A0AAA", "B0BBB");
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

/* The floor layouts, as arq_kb_floor_layout lays the hypotheses out: the
 * bits pinned, the mark, the padding. */
static void test_floor_layouts(void)
{
    arq_kb_hyp_t h;
    uint8_t v[ARQ_KB_FLOOR_BYTES], m[ARQ_KB_FLOOR_BYTES];
    struct { int ty; int bits; } want[] = {
        { ARQ_KB_CALL, 22 + 84 * 8 }, { ARQ_KB_ACCEPT, 80 + 84 * 8 }, { ARQ_KB_DISCONNECT, 56 + 90 * 8 },
        { ARQ_KB_STATUS, 8 + 92 + 83 * 8 }, { ARQ_KB_REQ, 8 + 81 + 83 * 8 }, { ARQ_KB_POLL, 8 + 64 + 83 * 8 },
    };
    for (size_t k = 0; k < sizeof(want) / sizeof(want[0]); k++) {
        int ty = want[k].ty;
        bool ok = ty == ARQ_KB_CALL ? arq_kb_call(&h, "TESTB")
                : ty == ARQ_KB_ACCEPT ? arq_kb_accept(&h, 0x34, "TESTA", "TESTB")
                : ty == ARQ_KB_DISCONNECT ? arq_kb_disconnect(&h, 0x34) : arq_kb_carousel(&h, ty);
        TEST_ASSERT_TRUE(ok);
        int n = arq_kb_floor_layout(&h, ARQ_KB_FLOOR_BYTES, v, m);
        TEST_ASSERT_EQUAL_INT_MESSAGE(want[k].bits, n, arq_kb_type_name(ty));
        int at = (ty == ARQ_KB_STATUS || ty == ARQ_KB_REQ || ty == ARQ_KB_POLL) ? 1 : 0;
        int len = ty == ARQ_KB_DISCONNECT ? ARQ_FRAME_HDR_SIZE : ARQ_KB_BYTES;
        if (at) {
            TEST_ASSERT_EQUAL_HEX8(0xFF, m[0]);
            TEST_ASSERT_EQUAL_HEX8(CAR_CTL_FLOOR_MARK, v[0]);
        }
        for (int i = 0; i < len; i++) {
            TEST_ASSERT_EQUAL_HEX8(h.mask[i], m[at + i]);
            TEST_ASSERT_EQUAL_HEX8(h.value[i], v[at + i]);
        }
        for (int i = at + len; i < ARQ_KB_FLOOR_BYTES; i++) {
            TEST_ASSERT_EQUAL_HEX8(0xFF, m[i]);
            TEST_ASSERT_EQUAL_HEX8(0, v[i]);
        }
    }
    /* no type, or a frame too short for one: no layout */
    memset(&h, 0, sizeof(h));
    TEST_ASSERT_EQUAL_INT(0, arq_kb_floor_layout(&h, ARQ_KB_FLOOR_BYTES, v, m));
    arq_kb_call(&h, "TESTB");
    TEST_ASSERT_EQUAL_INT(0, arq_kb_floor_layout(&h, ARQ_KB_BYTES, v, m));
    /* the floors, and not the 2 kHz rung above them */
    TEST_ASSERT_TRUE(arq_kb_floor_mode(MERCURY_MODE_MFSK));
    TEST_ASSERT_TRUE(arq_kb_floor_mode(MERCURY_MODE_MFSK_N32));
    TEST_ASSERT_FALSE(arq_kb_floor_mode(MERCURY_MODE_MFSK_W2));
    TEST_ASSERT_FALSE(arq_kb_floor_mode(ARQ_CONTROL_MODE));
    TEST_ASSERT_EQUAL_INT(ARQ_KB_FLOOR_BYTES, arq_protocol_mode_timing(MERCURY_MODE_MFSK)->payload_bytes);
    TEST_ASSERT_EQUAL_INT(ARQ_KB_FLOOR_BYTES, arq_protocol_mode_timing(MERCURY_MODE_MFSK_N32)->payload_bytes);
}

/* Sessions held below DATAC16's reach (the sim's cliffs: DATAC16 -7 dB, the
 * 1 kHz floor -13): the CALLs escalate to MFSK, the ACCEPT answers there,
 * and the carousel puts its control on the floor to a control-deaf peer.
 * Every control frame there carries its type's floor layout. */
static void test_floor_sessions_every_control_frame(void)
{
    static const int T[] = { ARQ_KB_CALL, ARQ_KB_ACCEPT, ARQ_KB_POLL, ARQ_KB_STATUS, ARQ_KB_REQ, ARQ_KB_DISCONNECT };
    static const char *calls[][2] = { { "A0AAA", "B0BBB" }, { "EA4ABC", "LU1ABC-10" }, { "K7EK", "KG9NI-7" },
                                      { "DL1ABCD-15", "N3MEL" } };
    tap_t t;
    memset(&t, 0, sizeof(t));
    for (uint64_t seed = 1; seed <= 4; seed++) {
        const char *a = calls[seed - 1][0], *b = calls[seed - 1][1];
        session_at(&t, 500 + seed, 0.0, 1024, 0, 0, -10.0, a, b);
        session_at(&t, 600 + seed, 0.15, 1024, 0, 1, -11.0, a, b);
        session_at(&t, 700 + seed, 0.10, 512, 512, (int)(seed & 1), -10.5, a, b);
        session_at(&t, 800 + seed, 0.0, 0, 1024, 0, -12.0, a, b);
        session_at(&t, 900 + seed, 0.30, 2048, 0, 0, -10.0, a, b);
    }
    printf("    %d floor frames (%d data); control frames per type: checked against the floor layout of its own\n"
           "    type / wrong; held by the prediction / not held; bits pinned:\n", t.f_frames, t.f_data);
    for (int i = 0; i < 6; i++)
        printf("      %-10s %4d / %d;  %4d / %d;  %d-%d\n", arq_kb_type_name(T[i]), t.f_checked[T[i]], t.f_wrong[T[i]],
               t.f_covered[T[i]], t.f_uncovered[T[i]], t.f_bits_min[T[i]], t.f_bits_max[T[i]]);
    printf("      a held hypothesis of another type matched: %d; a data frame matched: %d\n",
           t.f_other_type_matched, t.f_data_matched);
    for (int i = 0; i < 8; i++) TEST_ASSERT_EQUAL_INT(0, t.f_wrong[i]);
    TEST_ASSERT_EQUAL_INT(0, t.f_other_type_matched);
    TEST_ASSERT_EQUAL_INT(0, t.f_data_matched);
    TEST_ASSERT_TRUE(t.f_data > 0);
    /* Every type but the REQ: at the floor a round is answered by a pattern,
     * and these sessions sent no REQ there.  put_ctl wraps every carousel
     * type alike, and the REQ's own 14 bytes are checked on DATAC16 above. */
    for (int i = 0; i < 6; i++)
        TEST_ASSERT_TRUE_MESSAGE(t.f_checked[T[i]] > 0 || T[i] == ARQ_KB_REQ, arq_kb_type_name(T[i]));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_masks_are_part_a);
    RUN_TEST(test_values_match_the_builders);
    RUN_TEST(test_masks_follow_the_parsers);
    RUN_TEST(test_predict_by_state);
    RUN_TEST(test_publish_only_when_asked);
    RUN_TEST(test_sessions_every_control_frame);
    RUN_TEST(test_floor_layouts);
    RUN_TEST(test_floor_sessions_every_control_frame);
    return UNITY_END();
}
