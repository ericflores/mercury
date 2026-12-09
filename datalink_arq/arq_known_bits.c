/* datalink_arq/arq_known_bits.c -- what a station knows of the next control
 * frame before it decodes it.  See arq_known_bits.h.
 *
 * Only the bits Part A of docs/OSD-KNOWN-BITS-FINDINGS.md classes as certain
 * for the receiver's state are pinned; that part checked 4,107 of them on
 * 143 frames of 14 sessions and found none wrong.  Bits that are only
 * usually right (a POLL's poll id, an ACCEPT's bandwidth token, the zero
 * padding of a DISCONNECT) are left out of this first version: each wrong
 * one costs the frame, and a second hypothesis to cover it costs another
 * 2^-16.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "arq_known_bits.h"

#include <string.h>

#include "arq.h"                  /* ARQ_BANDWIDTH_* */
#include "arq_fsm.h"
#include "arq_protocol.h"
#include "carousel.h"
#include "../modem/framer.h"

static void set_byte(arq_kb_hyp_t *h, int i, uint8_t value, uint8_t mask)
{
    h->value[i] = value & mask;
    h->mask[i] = mask;
}

static void set_crc16_le(arq_kb_hyp_t *h, int i, uint16_t crc)
{
    set_byte(h, i, (uint8_t)crc, 0xFF);
    set_byte(h, i + 1, (uint8_t)(crc >> 8), 0xFF);
}

/* Byte 0 of a CALL or an ACCEPT: type CALL2 and minor revision 3, which is
 * all a station of minor 3 takes (ARQ_CONNECT_MINOR_MIN) and the last value
 * the field holds.  The bandwidth token and the TX-MFSK-only bit are the
 * sender's: left out. */
static void connect_byte0(arq_kb_hyp_t *h)
{
    set_byte(h, 0, (uint8_t)(PACKET_TYPE_ARQ_CALL2 << PACKET_TYPE_SHIFT |
                             ARQ_CONNECT_MINOR << ARQ_CONNECT_EXT_MINOR_SHIFT),
             (uint8_t)(PACKET_TYPE_MASK << PACKET_TYPE_SHIFT | ARQ_CONNECT_EXT_MINOR_MASK));
}

/* A CALL for `called` (one of our callsigns), as a listener hears it:
 * byte 0 as above; byte 1's CALL flag (0); bytes 2-3 the CRC16 of the
 * callsign called.  The session id, with its low bit the encryption offer
 * (ARQ_CALL_CRYPTO_OFFER, set by a caller that holds our key whatever our
 * own [crypto] says), and the caller's callsign are the caller's.  22 bits. */
bool arq_kb_call(arq_kb_hyp_t *h, const char *called)
{
    memset(h, 0, sizeof(*h));
    if (!called || !called[0]) return false;
    h->type = ARQ_KB_CALL;
    h->crc_class = ARQ_KB_CRC_PLAIN;
    connect_byte0(h);
    set_byte(h, ARQ_CONNECT_SESSION_IDX, 0, ARQ_CONNECT_ACCEPT_FLAG);
    set_crc16_le(h, ARQ_CONNECT_PAYLOAD_IDX, arq_protocol_callsign_crc16(called));
    return true;
}

/* The ACCEPT of the session we are calling: byte 0 as above; byte 1, the
 * ACCEPT flag and our session id; bytes 2-3 the CRC16 of our callsign (the
 * one our CALL carried); 4-5 that of the station we called -- the caller
 * takes an ACCEPT only with all three (fsm_calling); byte 8's top three bits
 * and bytes 10-13 zero (arq_protocol_parse_accept drops the frame
 * otherwise).  The nonce, the start rung, the deaf bit, the encryption
 * answer and the SNR byte are the callee's: every bit that parser reads as
 * a field is left free, whatever this build's callee would put there (the
 * answer is zero to a session id that offered nothing, but the parser does
 * not say so, and a mask that knows more than the parser goes stale
 * unnoticed the day the frame gains a field).  80 bits. */
bool arq_kb_accept(arq_kb_hyp_t *h, uint8_t session_id, const char *caller, const char *called)
{
    memset(h, 0, sizeof(*h));
    if (!caller || !caller[0] || !called || !called[0]) return false;
    h->type = ARQ_KB_ACCEPT;
    h->crc_class = ARQ_KB_CRC_PLAIN;
    connect_byte0(h);
    set_byte(h, ARQ_CONNECT_SESSION_IDX,
             (uint8_t)(ARQ_CONNECT_ACCEPT_FLAG | (session_id & ARQ_CONNECT_SESSION_MASK)), 0xFF);
    set_crc16_le(h, ARQ_CONNECT_PAYLOAD_IDX, arq_protocol_callsign_crc16(caller));
    set_crc16_le(h, ARQ_ACCEPT_CALLED_CRC_IDX, arq_protocol_callsign_crc16(called));
    set_byte(h, ARQ_ACCEPT_LEVEL_IDX, 0,
             (uint8_t)~(ARQ_ACCEPT_LEVEL_MASK | ARQ_ACCEPT_CTL_DEAF_BIT | ARQ_ACCEPT_CRYPTO_BIT));
    for (int i = ARQ_ACCEPT_SNR_IDX + 1; i < ARQ_CONTROL_FRAME_SIZE; i++) set_byte(h, i, 0, 0xFF);
    return true;
}

/* The masks of the CALL and the ACCEPT pin only what the parsers enforce
 * (tests/sim/test_car_known_bits.c, test_masks_follow_the_parsers, flips
 * every pinned bit of every frame the builders make and requires the
 * receiver to drop the frame).  The session's own frames are different: the
 * receiver reads a DISCONNECT's type, subtype and session id and nothing
 * else, and the carousel's frames are pinned from its encoder
 * (car_ctl_known), so their other pins say what a sender of THIS minor
 * builds.  That is sound only while a session's peer is of this minor, which
 * the connect guarantees today: a station connects to no other. */
_Static_assert(ARQ_CONNECT_MINOR_MIN == ARQ_CONNECT_MINOR,
               "a session's peer may now be of another minor: pin a DISCONNECT's and the carousel "
               "frames' builder-constant bits only for a peer of ARQ_CONNECT_MINOR (arq_kb_predict)");

/* The session's DISCONNECT (arq_protocol_build_disconnect): framer byte 0,
 * subtype 4, flags 0, the session id, sequence and ack 0, delay 0.  The SNR
 * byte is the peer's; bytes 8-13 are padding (zero from this build, but
 * nothing checks them).  56 bits, of which the receiver enforces the type,
 * the subtype and the session id; the rest is what this minor builds (see
 * above). */
bool arq_kb_disconnect(arq_kb_hyp_t *h, uint8_t session_id)
{
    memset(h, 0, sizeof(*h));
    h->type = ARQ_KB_DISCONNECT;
    h->crc_class = ARQ_KB_CRC_PLAIN;
    set_byte(h, 0, (uint8_t)(PACKET_TYPE_ARQ_CONTROL << PACKET_TYPE_SHIFT), 0xFF);
    set_byte(h, ARQ_HDR_SUBTYPE_IDX, ARQ_SUBTYPE_DISCONNECT, 0xFF);
    set_byte(h, ARQ_HDR_FLAGS_IDX, 0, 0xFF);
    set_byte(h, ARQ_HDR_SESSION_IDX, session_id, 0xFF);
    set_byte(h, ARQ_HDR_SEQ_IDX, 0, 0xFF);
    set_byte(h, ARQ_HDR_ACK_IDX, 0, 0xFF);
    set_byte(h, ARQ_HDR_DELAY_IDX, 0, 0xFF);
    return true;
}

/* The carousel's own control frames, laid out by its encode_ctl. */
bool arq_kb_carousel(arq_kb_hyp_t *h, int type)
{
    memset(h, 0, sizeof(*h));
    int kind = type == ARQ_KB_STATUS ? CAR_KNOWN_STATUS
             : type == ARQ_KB_REQ    ? CAR_KNOWN_REQ
             : type == ARQ_KB_POLL   ? CAR_KNOWN_POLL_UNSEEN : 0;
    if (!kind || !car_ctl_known(kind, h->value, h->mask)) return false;
    h->type = (uint8_t)type;
    h->crc_class = ARQ_KB_CRC_SEEDED;
    return true;
}

static void add(arq_kb_set_t *out, bool ok, const arq_kb_hyp_t *h)
{
    if (ok && out->n < ARQ_KB_MAX_HYP) out->h[out->n++] = *h;
}

int arq_kb_predict(const arq_kb_in_t *in, arq_kb_set_t *out)
{
    arq_kb_hyp_t h;
    memset(out, 0, sizeof(*out));
    if (!in) return 0;
    switch (in->state) {
    case ARQ_CONN_CALLING:
        add(out, arq_kb_accept(&h, in->session_id, in->my_call, in->remote_call), &h);
        break;
    case ARQ_CONN_LISTENING:
        add(out, arq_kb_call(&h, in->my_call), &h);
        add(out, arq_kb_call(&h, in->secondary), &h);
        break;
    case ARQ_CONN_ACCEPTING:
        /* The caller repeats its CALL until it hears our ACCEPT; once it
         * has, its first keydown may be a poll on the control mode, and we
         * have opened no block yet. */
        add(out, arq_kb_call(&h, in->dialed_call && in->dialed_call[0] ? in->dialed_call : in->my_call), &h);
        if (in->seeded) add(out, arq_kb_carousel(&h, ARQ_KB_POLL), &h);
        break;
    case ARQ_CONN_CONNECTED:
        /* On the control mode the callee answers the caller's polls with a
         * STATUS when it has nothing to send; the caller sends the callee
         * polls -- of which a callee with no block of its own knows the
         * needs -- and a REQ when its round went unanswered. */
        if (in->car_active && in->seeded) {
            if (in->master) add(out, arq_kb_carousel(&h, ARQ_KB_STATUS), &h);
            else if (!in->opened_block) add(out, arq_kb_carousel(&h, ARQ_KB_POLL), &h);
            else add(out, arq_kb_carousel(&h, ARQ_KB_REQ), &h);
        }
        add(out, arq_kb_disconnect(&h, in->session_id), &h);
        break;
    case ARQ_CONN_DISCONNECTING:
        add(out, arq_kb_disconnect(&h, in->session_id), &h);
        break;
    default:
        break;
    }
    return out->n;
}

bool arq_kb_publish(const arq_kb_in_t *in, arq_kb_set_t *last, void (*sink)(const arq_kb_set_t *set))
{
    if (!sink || !last)
        return false;
    arq_kb_set_t set;
    arq_kb_predict(in, &set);
    if (memcmp(&set, last, sizeof(set)) == 0)
        return false;
    *last = set;
    sink(&set);
    return true;
}

int arq_kb_floor_layout(const arq_kb_hyp_t *h, int nbytes, uint8_t *value, uint8_t *mask)
{
    if (!h || !value || !mask || nbytes < 1 + ARQ_KB_BYTES)
        return 0;
    int at = 0, len = ARQ_KB_BYTES;
    switch (h->type) {
    case ARQ_KB_CALL:
    case ARQ_KB_ACCEPT:
        break;
    case ARQ_KB_DISCONNECT:
        len = ARQ_FRAME_HDR_SIZE;           /* send_frame zero-fills the rest */
        break;
    case ARQ_KB_STATUS:
    case ARQ_KB_REQ:
    case ARQ_KB_POLL:
        at = 1;                             /* put_ctl: the mark, then the frame */
        break;
    default:
        return 0;
    }
    memset(value, 0, (size_t)nbytes);
    memset(mask, 0xFF, (size_t)nbytes);     /* the padding: zero, pinned */
    if (at)
        value[0] = CAR_CTL_FLOOR_MARK;
    for (int i = 0; i < len; i++) {
        value[at + i] = h->value[i] & h->mask[i];
        mask[at + i] = h->mask[i];
    }
    int n = 0;
    for (int i = 0; i < nbytes; i++) n += __builtin_popcount(mask[i]);
    return n;
}

bool arq_kb_floor_mode(int mode)
{
    return mode == arq_floor_mode(ARQ_BANDWIDTH_NARROW_HZ) || mode == arq_floor_mode(ARQ_BANDWIDTH_FULL_HZ);
}

int arq_kb_bits(const arq_kb_hyp_t *h)
{
    int n = 0;
    for (int i = 0; i < ARQ_KB_BYTES; i++) n += __builtin_popcount(h->mask[i]);
    return n;
}

const char *arq_kb_type_name(int type)
{
    switch (type) {
    case ARQ_KB_CALL:       return "CALL";
    case ARQ_KB_ACCEPT:     return "ACCEPT";
    case ARQ_KB_STATUS:     return "STATUS";
    case ARQ_KB_REQ:        return "REQ";
    case ARQ_KB_POLL:       return "POLL";
    case ARQ_KB_DISCONNECT: return "DISCONNECT";
    default:                return "?";
    }
}
