#!/usr/bin/env python3
"""access_sim.py -- many callers, one gateway, one frequency: how much traffic
gets through with today's calls, and with access the gateway coordinates.

A queueing model, not the modem: nothing here decodes a frame.  Its inputs
are session times measured with tests/sim/winlink_bench (a whole Winlink
session against the SNR, docs/improvements/CONNECTION-AUDIT-AND-PLAN.md)
and the call schedule of datalink_arq/arq_protocol.h.  What it answers is the
size of the prize and which parameters it hangs on, before anything is built.

Stations hear the gateway always and each other with probability --hear
(skip zone: most do not).  Messages arrive at each station as a Poisson
process; one message, one session.

  blind   today.  A station calls on the schedule a caller keeps (two CALLs
          of 3.74 s, then 13.5 s, 27 s, 27 s ... for 300 s), listens before
          it keys, and holds 180 s + 0..30 s when it heard the gateway accept
          somebody else.  A station that cannot hear the session's client
          sees a free channel while that client transmits, and its CALL then
          costs the session a round when it is not 10 dB weaker than the
          client.  Two CALLs on an idle gateway: the stronger by 6 dB wins,
          else both are lost.
  queue   only the gateway changes; the callers are today's.  The gateway
          remembers the CALLs it decodes while it is busy and, when it is
          free, answers them in turn with an ACCEPT, without waiting for a
          new CALL: a caller of today takes an ACCEPT of its call at any
          time while it calls (arq_fsm.c, fsm_calling), and holds its CALLs
          each time it hears the gateway accept somebody.
  coord   the gateway coordinates.  A station knocks (a 0.64 s tone pattern
          in one of --subbands parts of the passband; the pattern says
          routine or priority).  Between sessions the gateway sends a notice
          every station can read (who is queued, who is next) and opens a
          window of knock slots.  The pattern detector follows the strongest
          tone, so of the knocks in one slot and sub-band only the strongest
          is heard, and only when 3 dB over the next.  Queued stations keep
          silent until called.  Priority traffic is called first.
          --flash F: that share of the messages are short (one frame) and
          are carried in the exchange itself, with no session.
          --legacy L: that share of the stations call as today; the
          gateway queues the ones it decodes, as in queue.

Output: one line per run, and the mean over the seeds.
"""
import argparse
import heapq
import math
import random
import statistics

# A whole "send 1 kB" session and an empty check, seconds, against the SNR in
# 3 kHz (tests/sim/winlink_bench, BW2300, medians of 10 seeds).
T_SEND = [(-8, 522.5), (-5, 217.2), (0, 180.5), (5, 101.2), (10, 76.0), (15, 71.9), (20, 55.6)]
T_CHECK = [(-8, 185.3), (-5, 71.0), (0, 64.5), (5, 43.1), (10, 45.1), (15, 46.8), (20, 41.6)]
# CALLs of one calling run: start-to-start gaps and airtimes (arq_protocol.h;
# five CALLs in 200 s seen with the real binary, tests/integration TestScanBench).
CALL_GAP = [11.6, 33.0, 50.0, 65.0, 65.0, 37.0]
CALL_DUR = [3.74, 3.74, 13.5, 27.0, 27.0, 3.74, 13.5]
CALL_MAX_S = 300.0
RIVAL_HOLD, RIVAL_SPREAD, RIVAL_MAX = 180.0, 30.0, 600.0
T_CTL = 3.74            # a 14-byte frame every station can read (DATAC16)
T_KNOCK, SLOT = 0.64, 1.0
CAPTURE_DB = 6.0        # two frames at once: the stronger by this much decodes
HURT_DB = 10.0          # a transmission this much weaker does not hurt a frame
KNOCK_FLOOR_DB = -12.0  # utils/pattern_probe wcurve: 99 % at -12 dB
KNOCK_OVER_DB = 3.0     # two knocks in one slot and sub-band: the stronger by this is heard (not measured)


def interp(table, x):
    if x <= table[0][0]:
        return table[0][1]
    for (x0, y0), (x1, y1) in zip(table, table[1:]):
        if x <= x1:
            return y0 + (y1 - y0) * (x - x0) / (x1 - x0)
    return table[-1][1]


def flash_frame_s(snr):
    """One frame that carries a short message, by what the ladder allows."""
    return 3.82 if snr >= -1 else 6.95 if snr >= -6.5 else 13.5


class Station:
    def __init__(self, i, snr, legacy):
        self.i, self.snr, self.legacy = i, snr, legacy
        self.msgs = []          # (arrival time, priority, short)
        self.state = 'idle'     # idle, calling, backoff, session, knocked, queued
        self.call_t0 = self.hold_until = 0.0
        self.k = 0
        self.epoch = 0          # cancels events of an abandoned run


class Sim:
    def __init__(self, a, seed):
        self.a, self.rng = a, random.Random(seed)
        self.now, self.q, self.n = 0.0, [], 0
        mix = [(20, .15), (10, .25), (5, .25), (0, .20), (-5, .15)]
        snrs = [s for s, w in mix for _ in range(int(round(w * 100)))]
        self.st = [Station(i, self.rng.choice(snrs), a.mode != 'coord' or self.rng.random() < a.legacy)
                   for i in range(a.stations)]
        n = a.stations
        self.hear = [[False] * n for _ in range(n)]
        for i in range(n):
            for j in range(i):
                self.hear[i][j] = self.hear[j][i] = self.rng.random() < a.hear
        self.air = []           # (t0, t1, who): who -1 the gateway, else a station
        # the gateway
        self.g = 'idle'         # idle, session, cycle
        self.sess = None        # dict: s, t0, end, nominal, cycle, token
        self.queue = []         # entries: dict(prio, t, members=[stations], flash)
        self.knocks = []        # (t, station, sig, slot or None, heard under, gateway deaf)
        self.window = None
        self.last_heard = 0     # knocks the last window brought: sizes the next
        self.heard_calls = []   # queue: CALLs decoded while busy, (station, its calling run)
        # counters
        self.delivered = []     # (delay, prio, snr, short)
        self.t_useful = self.t_lost = self.t_over = 0.0
        self.calls = self.knock_n = self.collisions = self.failed_sessions = 0
        for s in self.st:
            self.at(self.rng.expovariate(a.rate / 3600.0), self.arrive, s)

    # --- plumbing ---------------------------------------------------------
    def at(self, t, fn, *args):
        heapq.heappush(self.q, (t, self.n, fn, args))
        self.n += 1

    def run(self, until):
        while self.q and self.q[0][0] <= until:
            self.now, _, fn, args = heapq.heappop(self.q)
            fn(*args)
        self.now = until

    def on_air(self, t0, t1, who):
        self.air.append((t0, t1, who))
        if len(self.air) > 400:
            self.air = [x for x in self.air if x[1] > self.now - 60]

    def g_keyed(self, t):
        """Is the gateway transmitting at t (a control frame, or its part of a session)?"""
        for t0, t1, who in self.air:
            if who == -1 and t0 <= t < t1:
                return t1
        s = self.sess
        if s and s['t0'] <= t < s['end']:
            ph = (t - s['t0']) % s['cycle']
            if ph >= s['cycle'] * 0.69:               # the gateway's keydown ends each cycle
                return t - ph + s['cycle'] * 0.94
        return 0.0

    def sess_meets(self, t0, t1):
        """Does [t0, t1] meet the session client's keydowns, the gateway's?"""
        s = self.sess
        if not s or t1 <= s['t0'] or t0 >= s['end']:
            return False, False
        c, cl, gw = s['cycle'], False, False
        k = int((max(t0, s['t0']) - s['t0']) // c)
        while s['t0'] + k * c < min(t1, s['end']):
            b = s['t0'] + k * c
            cl = cl or (t0 < b + 0.62 * c and t1 > b)
            gw = gw or (t0 < b + 0.94 * c and t1 > b + 0.69 * c)
            k += 1
        return cl, gw

    def busy_until(self, st, t):
        """Until when station st hears somebody (0: the channel sounds free)."""
        b = self.g_keyed(t)
        for t0, t1, who in self.air:
            if who >= 0 and who != st.i and t0 <= t < t1 and self.hear[st.i][who]:
                b = max(b, t1)
        s = self.sess
        if s and s['t0'] <= t < s['end'] and s['s'] is not st and self.hear[st.i][s['s'].i]:
            b = max(b, s['end'])                       # it hears both sides of the session
        return b if b > t else 0.0

    # --- traffic ----------------------------------------------------------
    def arrive(self, st):
        a = self.a
        msg = (self.now, self.rng.random() < a.prio, self.rng.random() < a.flash)
        st.msgs.append(msg)
        st.msgs.sort(key=lambda m: (not m[1], m[0]))   # a station offers its priority traffic first
        self.at(self.now + self.rng.expovariate(a.rate / 3600.0), self.arrive, st)
        if st.state == 'idle':
            self.begin(st)
        elif st.state == 'queued' and msg[1]:
            # queued for routine traffic and now holding priority traffic: it
            # leaves its place and knocks again with a priority pattern
            for e in self.queue:
                if st in e['members'] and not e['prio']:
                    e['members'].remove(st)
                    st.state = 'knocked'

    def begin(self, st):
        if not st.msgs:
            st.state = 'idle'
            return
        st.epoch += 1
        if st.legacy:
            st.state, st.call_t0, st.k = 'calling', self.now, 0
            self.attempt(st, st.epoch)
        else:
            st.state = 'knocked'
            self.knock_free(st, st.epoch)

    def done(self, st, ok):
        s = self.sess
        self.sess, self.g = None, 'idle'
        if ok:
            t, prio, short = st.msgs.pop(0)
            self.delivered.append((self.now - t, prio, st.snr, short))
            self.t_useful += s['nominal']
            self.t_lost += (s['end'] - s['t0']) - s['nominal'] - s.get('renewed', 0.0)
        else:
            self.failed_sessions += 1
            self.t_lost += self.now - s['t0']
        st.state = 'idle'
        if ok:
            self.at(self.now + self.rng.uniform(5, 20), self.begin_if_idle, st)
        else:
            st.state = 'backoff'
            self.at(self.now + self.rng.uniform(30, 120), self.begin_if_backoff, st)
        if self.a.mode == 'coord':
            self.cycle()
        elif self.a.mode == 'queue':
            self.accept_next()

    def holds(self, t, but):
        """The gateway's ACCEPT at t: today's callers that hear it hold their CALLs."""
        for o in self.st:
            if o is not but and o.legacy and o.state == 'calling' and not self.busy_tx(o, t):
                o.hold_until = min(t + RIVAL_HOLD + self.rng.uniform(0, RIVAL_SPREAD), o.call_t0 + RIVAL_MAX)

    def accept_next(self):
        """queue: answer the oldest CALL decoded while busy whose caller still calls."""
        while self.heard_calls and self.g == 'idle':
            st, epoch = self.heard_calls.pop(0)
            if st.epoch != epoch or st.state != 'calling' or self.now - st.call_t0 > CALL_MAX_S - 10:
                continue
            t = self.now + 0.7
            self.on_air(t, t + T_CTL, -1)
            self.holds(t, st)
            self.start_session(st, t)
            return True
        return False

    def begin_if_idle(self, st):
        if st.state == 'idle':
            self.begin(st)

    def begin_if_backoff(self, st):
        if st.state == 'backoff':
            self.begin(st)

    # --- a session --------------------------------------------------------
    def start_session(self, st, t0):
        msg = st.msgs[0]
        table = T_SEND
        nominal = interp(table, st.snr)
        if msg[2]:      # a short message still needs a session today: between a check and 1 kB
            nominal = interp(T_CHECK, st.snr) + 0.3 * (nominal - interp(T_CHECK, st.snr))
        st.state, self.g = 'session', 'session'
        st.epoch += 1
        self.sess = dict(s=st, t0=t0, end=t0 + nominal, nominal=nominal,
                         cycle=16.0 if st.snr >= 3 else 30.0, token=0)
        self.at(self.sess['end'], self.session_end, self.sess, 0)
        if self.a.mode != 'blind' and self.a.renew > 0:
            self.at(t0 + self.a.renew, self.renew, self.sess)

    def renew(self, s):
        """In a long session the gateway repeats its ACCEPT: today's callers that
        wait for it hold their CALLs another 180 s (arq_protocol.h, the rival hold)."""
        if self.sess is not s or s['end'] - self.now < 20:
            return
        self.holds(self.now, s['s'])
        s['end'] += T_CTL
        s['token'] += 1
        self.t_over += T_CTL
        s['renewed'] = s.get('renewed', 0.0) + T_CTL
        self.at(s['end'], self.session_end, s, s['token'])
        self.at(self.now + self.a.renew, self.renew, s)

    def session_end(self, s, token):
        if self.sess is s and s['token'] == token:
            self.done(s['s'], True)

    def hurt_session(self, st, t0, t1, p=1.0):
        """A transmission of st's, [t0, t1], met a session: does it cost rounds?"""
        s = self.sess
        if not s or t1 <= s['t0'] or t0 >= s['end'] or self.hear[st.i][s['s'].i]:
            return
        if st.snr < s['s'].snr - HURT_DB or self.rng.random() >= p:
            return
        c = s['cycle']
        over = min(t1, s['end']) - max(t0, s['t0'])
        cost = math.ceil(over / 4.0) * 4.0             # the frames it covered are sent again
        if self.rng.random() < 0.3:
            cost += c                                  # ...and now and then the round's control frame
        self.collisions += 1
        s['end'] += cost
        s['token'] += 1
        if s['end'] - s['t0'] > 2 * s['nominal']:      # the session breaks
            self.at(self.now, self.session_break, s)
        else:
            self.at(s['end'], self.session_end, s, s['token'])

    def session_break(self, s):
        if self.sess is s:
            self.done(s['s'], False)

    # --- today's caller ---------------------------------------------------
    def attempt(self, st, epoch):
        if st.epoch != epoch or st.state != 'calling':
            return
        if self.now - st.call_t0 > CALL_MAX_S:
            st.state = 'backoff'
            self.at(self.now + self.rng.uniform(60, 300), self.begin_if_backoff, st)
            return
        if st.hold_until > self.now:
            self.at(st.hold_until, self.attempt, st, epoch)
            return
        b = self.busy_until(st, self.now)
        if b:
            self.at(b + 0.5 + self.rng.uniform(0, 2.0), self.attempt, st, epoch)
            return
        dur = CALL_DUR[st.k % len(CALL_DUR)]
        tx = (self.now, self.now + dur, st.i)
        self.on_air(*tx)
        self.calls += 1
        self.at(tx[1], self.call_done, st, epoch, tx)

    def call_done(self, st, epoch, tx):
        t0, t1, _ = tx
        heard = self.g != 'session' and not (self.sess and self.sess['t0'] < t1) and not self.g_tx_overlap(t0, t1)
        if heard:
            for u0, u1, who in self.air:
                if who >= 0 and who != st.i and u0 < t1 and u1 > t0 and self.st[who].snr > st.snr - CAPTURE_DB:
                    heard = False
                    self.collisions += 1
                    break
        if heard and st.epoch == epoch and st.state == 'calling' and self.a.mode == 'coord' and self.g == 'cycle':
            # between two sessions of a coordinating gateway: queued, not answered at once
            self.queue.append(dict(prio=False, t=t0, members=[st], known=True, call=epoch))
            self.queue.sort(key=lambda e: (not e['prio'], e['t']))
            heard = False
        elif heard and st.epoch == epoch and st.state == 'calling':
            self.on_air(t1 + 0.7, t1 + 0.7 + T_CTL, -1)   # the ACCEPT
            self.holds(t1 + 0.7, st)                   # the others hear it and hold
            self.start_session(st, st.call_t0 if st.k == 0 else t0)
            return
        elif self.a.mode != 'blind' and st.epoch == epoch and st.state == 'calling' and self.sess:
            # busy: the CALL is decoded if the gateway was not transmitting and
            # the CALL was clear of the client's keydowns, or stronger than them
            cl, gw = self.sess_meets(t0, t1)
            if not gw and not self.g_tx_overlap(t0, t1) and (not cl or st.snr >= self.sess['s'].snr + CAPTURE_DB):
                if self.a.mode == 'queue':
                    if not any(x[0] is st for x in self.heard_calls):
                        self.heard_calls.append((st, epoch))
                elif not any(st in e['members'] for e in self.queue):
                    self.queue.append(dict(prio=False, t=t0, members=[st], known=True, call=epoch))
        self.hurt_session(st, t0, t1)
        if st.epoch != epoch or st.state != 'calling':
            return
        gap = CALL_GAP[min(st.k, len(CALL_GAP) - 1)]
        st.k += 1
        self.at(max(self.now + 2.0, t0 + gap), self.attempt, st, epoch)

    def g_tx_overlap(self, t0, t1):
        return any(who == -1 and u0 < t1 and u1 > t0 for u0, u1, who in self.air)

    def busy_tx(self, st, t):
        return any(who == st.i and u0 <= t < u1 for u0, u1, who in self.air)

    # --- coordinated access -----------------------------------------------
    @staticmethod
    def under_ok(snr, under):
        """Is a knock at snr the strongest tone under a session frame at `under`?
        A frame of many carriers has each 10 dB or so under its total; the
        floor's MFSK has all its power in one tone.  (Arithmetic, not measured.)"""
        if under is None:
            return True
        return snr >= under - 10 if under >= 3 else snr >= under - 5 if under >= -3 else snr >= under + 3

    def knock_free(self, st, epoch):
        """No notice heard: knock when the channel sounds free, then wait for a notice."""
        if st.epoch != epoch or st.state != 'knocked':
            return
        if self.window and self.window['t0'] - 0.2 <= self.now < self.window['t1']:
            return                                     # a window is open: knock_in_window has it
        b = self.busy_until(st, self.now)
        if b:
            self.at(b + 0.3 + self.rng.uniform(0, 1.0), self.knock_free, st, epoch)
            return
        self.knock(st, None)
        if self.g == 'idle':
            self.at(self.now + T_KNOCK + 1.0, self.cycle_if_idle)

    def knock(self, st, slot):
        self.on_air(self.now, self.now + T_KNOCK, st.i)
        s = self.sess
        under = None                                   # the session's client was keying: heard under it
        if s and s['t0'] <= self.now < s['end'] and (self.now - s['t0']) % s['cycle'] < s['cycle'] * 0.62:
            under = s['s'].snr
        deaf = bool(self.g_keyed(self.now))            # the gateway was transmitting
        self.knocks.append((self.now, st, self.rng.randrange(self.a.subbands), slot, under, deaf))
        self.knock_n += 1
        # a 0.64 s tone pattern over a session's frame: seldom costs it (not measured)
        self.hurt_session(st, self.now, self.now + T_KNOCK, p=self.a.knock_hurt)

    def cycle_if_idle(self):
        if self.g == 'idle':
            self.cycle()

    def take_knocks(self):
        """The knocks the gateway heard since the last look become queue entries."""
        groups = {}
        for t, st, band, slot, under, deaf in self.knocks:
            if st.state != 'knocked' or not st.msgs or any(st in e['members'] for e in self.queue):
                continue
            if deaf:
                continue                               # the gateway was transmitting
            key = (slot if slot is not None else round(t, 0), band)
            groups.setdefault(key, []).append((t, st, under))
        heard = 0
        for key, m in sorted(groups.items(), key=lambda kv: min(x[0] for x in kv[1])):
            m.sort(key=lambda x: -x[1].snr)
            top = m[0][1]
            if top.snr < KNOCK_FLOOR_DB or not self.under_ok(top.snr, m[0][2]):
                continue
            if len(m) > 1 and top.snr < m[1][1].snr + KNOCK_OVER_DB:
                self.collisions += 1                   # two alike: neither is the peak for long enough
                continue
            heard += 1
            # the others in that slot believe the notice is theirs too: the call sorts it out
            self.queue.append(dict(prio=top.msgs[0][1], t=m[0][0], members=[x[1] for x in m], known=False))
        self.knocks = []
        self.queue.sort(key=lambda e: (not e['prio'], e['t']))
        return heard

    def cycle(self):
        """Between sessions: notice, window, then the head of the queue."""
        if self.g == 'session':
            return
        self.g = 'cycle'
        self.last_heard += self.take_knocks()
        t = self.now + 0.7
        self.on_air(t, t + T_CTL, -1)                  # the notice: the queue, who is next
        self.t_over += T_CTL + 0.7
        self.announce()
        barred = len(self.queue) >= self.a.qmax        # a full queue: priority knocks only
        slots = self.a.slots if self.a.slots else (1 if barred else 2 if self.last_heard < 2 else
                                                   4 if self.last_heard < 4 else 6)
        self.last_heard = 0
        w0 = t + T_CTL + 0.5
        self.window = dict(t0=w0, t1=w0 + slots * SLOT, slots=slots)
        self.t_over += slots * SLOT + 0.5
        for s in self.st:
            if s.legacy or s.state != 'knocked' or not s.msgs:
                continue
            if barred and not s.msgs[0][1]:
                continue
            slot = self.rng.randrange(slots)
            self.at(w0 + slot * SLOT, self.knock_in_window, s, s.epoch, slot)
        self.at(w0 + slots * SLOT, self.window_end)

    def announce(self):
        """A notice names the queue: its stations now know they are in it."""
        for e in self.queue:
            e['known'] = True
            for s in e['members']:
                if s.state == 'knocked':
                    s.state = 'queued'

    def knock_in_window(self, st, epoch, slot):
        if st.epoch == epoch and st.state == 'knocked' and self.window:
            self.knock(st, slot)

    def window_end(self):
        if self.g != 'cycle' or self.window is None:
            return                                     # a caller of today's kind got in
        self.window = None
        self.last_heard += self.take_knocks()
        t = self.now
        # a second notice when the station to call next is one the window just
        # brought (an empty queue, or priority traffic); the others learn at
        # the next notice
        if self.queue and not self.queue[0]['known']:
            self.on_air(t + 0.3, t + 0.3 + T_CTL, -1)
            self.t_over += T_CTL + 0.3
            t += 0.3 + T_CTL
            self.announce()
        if not self.queue:
            self.g = 'idle'
            for s in self.st:                          # heard no window answer: start over
                if not s.legacy and s.state == 'knocked':
                    self.at(self.now + self.rng.uniform(1, 5), self.knock_free, s, s.epoch)
            return
        self.at(t + 0.7, self.serve)

    def serve(self):
        if self.g != 'cycle' or not self.queue:
            return
        e = self.queue.pop(0)
        if 'call' in e:                                # a caller of today's kind: its ACCEPT, late
            st = e['members'][0]
            if st.epoch != e['call'] or st.state != 'calling' or self.now - st.call_t0 > CALL_MAX_S - 10:
                return self.serve() if self.queue else self.cycle()
            self.on_air(self.now, self.now + T_CTL, -1)
            self.holds(self.now, st)
            self.start_session(st, self.now)
            return
        m = [s for s in e['members'] if s.state == 'queued' and s.msgs]
        if not m:                                      # called, and nobody answers
            self.t_lost += T_CTL + 4.5
            self.at(self.now + T_CTL + 4.5, self.cycle)
            return
        m.sort(key=lambda s: -s.snr)
        if len(m) > 1 and m[0].snr < m[1].snr + CAPTURE_DB:
            for s in m:                                # two answered the same call: both lost
                s.state = 'knocked'
            self.t_lost += T_CTL + 4.5
            self.at(self.now + T_CTL + 4.5, self.cycle)
            return
        for s in m[1:]:
            s.state = 'knocked'
        st = m[0]
        if st.msgs[0][2]:                              # a short message: one frame, acknowledged in the next notice
            d = flash_frame_s(st.snr) + 1.5
            self.on_air(self.now, self.now + d - 1.5, st.i)
            ok = self.rng.random() >= 0.1
            if ok:
                t, prio, short = st.msgs.pop(0)
                self.delivered.append((self.now + d - t, prio, st.snr, short))
                self.t_useful += d
            else:
                self.t_lost += d
            st.state = 'idle'
            st.epoch += 1
            self.at(self.now + d + 0.1, self.begin_if_idle, st)
            self.at(self.now + d, self.cycle)
            return
        self.calls += 1
        self.holds(self.now + T_CTL + 0.7, st)          # its CALL, then the ACCEPT the others hear
        self.start_session(st, self.now)

    # --- results ----------------------------------------------------------
    def report(self, hours):
        d = self.delivered
        dl = sorted(x[0] for x in d)
        pr = sorted(x[0] for x in d if x[1])
        weak = [x[0] for x in d if x[2] <= 0]
        strong = [x[0] for x in d if x[2] >= 10]
        left = sum(len(s.msgs) for s in self.st)
        q = lambda v, p: v[min(len(v) - 1, int(p * len(v)))] if v else float('nan')
        med = lambda v: statistics.median(v) if v else float('nan')
        T = hours * 3600.0
        return dict(per_h=len(d) / hours, left=left, med=med(dl), p90=q(dl, .9),
                    prio_med=med(pr), prio_p90=q(pr, .9), weak=med(weak), strong=med(strong),
                    useful=self.t_useful / T, lost=self.t_lost / T, over=self.t_over / T,
                    tx_per_msg=(self.calls + self.knock_n) / max(1, len(d)),
                    coll=self.collisions, broke=self.failed_sessions)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--mode', choices=['blind', 'queue', 'coord'], default='blind')
    p.add_argument('--stations', type=int, default=16)
    p.add_argument('--rate', type=float, default=2.0, help='messages per station per hour')
    p.add_argument('--hear', type=float, default=0.2, help='probability two stations hear each other')
    p.add_argument('--prio', type=float, default=0.1, help='share of priority messages')
    p.add_argument('--flash', type=float, default=0.0, help='share of short messages (one frame)')
    p.add_argument('--legacy', type=float, default=0.0, help='coord: share of stations that call as today')
    p.add_argument('--subbands', type=int, default=2, help='coord: parts of the passband a knock may use')
    p.add_argument('--slots', type=int, default=0, help='coord: knock slots a window (0: by the load)')
    p.add_argument('--renew', type=float, default=0.0,
                   help='queue, coord: the gateway repeats its ACCEPT this often in a session, seconds (0: never)')
    p.add_argument('--qmax', type=int, default=8, help='coord: queue length from which only priority traffic may knock')
    p.add_argument('--knock-hurt', type=float, default=0.15,
                   help='chance a knock over a frame costs the session a round (not measured)')
    p.add_argument('--hours', type=float, default=6.0)
    p.add_argument('--seeds', type=int, default=5)
    a = p.parse_args()
    rows = []
    for seed in range(1, a.seeds + 1):
        s = Sim(a, seed)
        s.run(a.hours * 3600.0)
        rows.append(s.report(a.hours))
    keys = list(rows[0])
    mean = {k: statistics.mean(r[k] for r in rows if not math.isnan(r[k])) if any(not math.isnan(r[k]) for r in rows)
            else float('nan') for k in keys}
    tag = (f"mode={a.mode} stations={a.stations} rate={a.rate:g} offered={a.stations * a.rate:g}/h hear={a.hear:g} "
           f"prio={a.prio:g} flash={a.flash:g} legacy={a.legacy:g} renew={a.renew:g} subbands={a.subbands} "
           f"slots={a.slots} qmax={a.qmax} knock_hurt={a.knock_hurt:g} hours={a.hours:g} seeds={a.seeds}")
    print(f"ACCESS {tag} | delivered={mean['per_h']:.1f}/h left={mean['left']:.0f} delay_med={mean['med']:.0f}s "
          f"p90={mean['p90']:.0f}s prio_med={mean['prio_med']:.0f}s prio_p90={mean['prio_p90']:.0f}s "
          f"weak_med={mean['weak']:.0f}s strong_med={mean['strong']:.0f}s airtime useful={mean['useful']:.2f} "
          f"lost={mean['lost']:.2f} overhead={mean['over']:.2f} idle={max(0.0, 1 - mean['useful'] - mean['lost'] - mean['over']):.2f} tx_per_msg={mean['tx_per_msg']:.1f} "
          f"collisions={mean['coll']:.0f} broken={mean['broke']:.0f}")


if __name__ == '__main__':
    main()
