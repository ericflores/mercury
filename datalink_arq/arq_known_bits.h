/* datalink_arq/arq_known_bits.h -- what a station knows of the next control
 * frame before it decodes it (docs/improvements/38, first stage; 05 phase 3)
 *
 * A DATAC16 control frame that fails its decode can be decoded again with the
 * payload bits the receiver already knows pinned: in an ACCEPT a caller knows
 * 81 of 112 (its own session id and callsign, the CRC of the station it
 * called, the zero bytes), in a STATUS 92.  A BP run with those pinned
 * recovers half to three quarters of the frames BP failed near DATAC16's
 * cliff (docs/OSD-KNOWN-BITS-FINDINGS.md, Part B).
 *
 * The ARQ side predicts, from its own state only, the frame types it may be
 * sent next and, for each, the bits that type fixes (a hypothesis); the modem
 * tries them on a control packet that failed, and a frame recovered that way
 * goes up the same path as any other.  Only bits that are certain once the
 * type is assumed are pinned (Part A of the findings classes each field):
 * a wrong guess only fails the CRC, but every hypothesis tried is another
 * 2^-16 chance for a wrong frame to pass it, so there are at most
 * ARQ_KB_MAX_HYP per failed frame.
 *
 * Copyright (C) 2026 Rhizomatica
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef ARQ_KNOWN_BITS_H
#define ARQ_KNOWN_BITS_H

#include <stdbool.h>
#include <stdint.h>

#define ARQ_KB_MAX_HYP 2
#define ARQ_KB_BYTES   14          /* a DATAC16 frame's payload (ARQ_CONTROL_FRAME_SIZE) */

/* The frame type a hypothesis assumes. */
enum {
    ARQ_KB_NONE = 0,
    ARQ_KB_CALL,          /* a CALL for one of our callsigns: 23 bits          */
    ARQ_KB_ACCEPT,        /* the ACCEPT of the session we are calling: 81 bits */
    ARQ_KB_STATUS,        /* the peer has nothing to send: 92 bits             */
    ARQ_KB_REQ,           /* the caller's ask after a round of its went unanswered: 81 */
    ARQ_KB_POLL,          /* a poll to an end that has opened no block: 64 bits */
    ARQ_KB_DISCONNECT,    /* the session's DISCONNECT: 56 bits                 */
};

/* The CRC a hypothesis's frame carries: plain, or the session's seed. */
enum { ARQ_KB_CRC_PLAIN = 1, ARQ_KB_CRC_SEEDED = 2 };

typedef struct {
    uint8_t type;                  /* ARQ_KB_* */
    uint8_t crc_class;             /* ARQ_KB_CRC_* */
    uint8_t value[ARQ_KB_BYTES];   /* the bits, where mask is set (0 elsewhere) */
    uint8_t mask[ARQ_KB_BYTES];    /* MSB first, as the frame's bytes */
} arq_kb_hyp_t;

/* What the ARQ publishes to the modem's control decoder: the hypotheses to
 * try, most likely first.  n == 0: none. */
typedef struct {
    int          n;
    arq_kb_hyp_t h[ARQ_KB_MAX_HYP];
} arq_kb_set_t;

/* The station's state the prediction rests on, as plain values (the FSM's
 * session and the carousel fill it; the tests build it by hand). */
typedef struct {
    int         state;             /* arq_conn_state_t */
    uint8_t     session_id;
    bool        seeded;            /* the session's CRC seed is set */
    bool        car_active;        /* CONNECTED: the carousel runs the session */
    bool        master;            /* ...and this end is its caller */
    bool        opened_block;      /* ...and has opened a block of its own */
    const char *my_call;           /* our primary callsign: what our CALL carried */
    const char *remote_call;       /* CALLING: the station called */
    const char *dialed_call;       /* ACCEPTING: the callsign of ours the caller dialed */
    const char *secondary;         /* LISTENING: a second callsign of ours, or NULL */
} arq_kb_in_t;

/* The hypotheses for this state (out->n of them, at most ARQ_KB_MAX_HYP):
 *   CALLING        the ACCEPT;
 *   LISTENING      a CALL for the primary callsign, and for a secondary;
 *   ACCEPTING      a repeat of the CALL, and the caller's first poll (we
 *                  have opened no block);
 *   CONNECTED      the caller: the callee's STATUS; the callee: a poll while
 *                  it has opened no block, else the caller's REQ -- and either
 *                  end the session's DISCONNECT;
 *   DISCONNECTING  the DISCONNECT.
 * Returns out->n. */
int  arq_kb_predict(const arq_kb_in_t *in, arq_kb_set_t *out);

/* Publish the prediction for this state to sink when it differs from
 * *last, which then holds it.  sink NULL (the switch off): nothing is
 * computed or published, and *last is left as it was.  Returns whether it
 * published. */
bool arq_kb_publish(const arq_kb_in_t *in, arq_kb_set_t *last, void (*sink)(const arq_kb_set_t *set));

/* One hypothesis of each type (for the predictor, the tests and the bench).
 * false when the type cannot be formed (no callsign). */
bool arq_kb_call(arq_kb_hyp_t *h, const char *called);
bool arq_kb_accept(arq_kb_hyp_t *h, uint8_t session_id, const char *caller, const char *called);
bool arq_kb_carousel(arq_kb_hyp_t *h, int type);      /* STATUS, REQ or POLL */
bool arq_kb_disconnect(arq_kb_hyp_t *h, uint8_t session_id);

/* The number of bits a hypothesis pins. */
int  arq_kb_bits(const arq_kb_hyp_t *h);

/* ---- the MFSK floor (docs/KNOWN-BITS-FLOOR-FINDINGS.md) ----
 *
 * Below DATAC16's reach control frames go on the MFSK floor, whose every
 * frame is one codeword of the same N = 1600, K = 800 code: 98 payload bytes
 * and the CRC16.  A control frame fills it with zeros, so a receiver that
 * assumes a type knows nearly all of it:
 *   CALL, ACCEPT, DISCONNECT (arq_fsm.c send_frame): the frame as on
 *     DATAC16, then zeros from the end of what its builder wrote (14 bytes;
 *     the DISCONNECT 8) to the end of the floor's frame;
 *   STATUS, REQ, POLL (carousel.c put_ctl, to a control-deaf peer):
 *     CAR_CTL_FLOOR_MARK, the frame as on DATAC16, then zeros.
 * Every byte of that padding is pinned to 0: nothing on the receiving side
 * checks it, but both builders zero-fill the frame first, and a peer that
 * put something there would only lose the recovery (the pins would not
 * hold), never get a wrong frame through.  The DISCONNECT's bytes 8-13,
 * which the DATAC16 hypothesis leaves free for that reason, are part of
 * the same padding here.
 *
 * Lays h out as a floor frame of nbytes payload bytes (value, mask: nbytes
 * each, MSB first).  Returns the number of bits pinned, 0 if h has no
 * floor layout or nbytes cannot hold it. */
#define ARQ_KB_FLOOR_BYTES 98      /* the floor's payload (arq_protocol.c's table) */
int  arq_kb_floor_layout(const arq_kb_hyp_t *h, int nbytes, uint8_t *value, uint8_t *mask);
/* The modes a floor control frame goes on: the floors of both bandwidths
 * (arq_floor_mode), never the 2 kHz MFSK rung above them. */
bool arq_kb_floor_mode(int mode);
const char *arq_kb_type_name(int type);

#endif
