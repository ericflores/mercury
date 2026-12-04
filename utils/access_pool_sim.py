#!/usr/bin/env python3
"""access_pool_sim.py -- several gateways behind one calling frequency.

The access protocol of docs/improvements/40-coordinated-access.md as a
queueing model, next to utils/access_sim.py (one gateway, one frequency) and
with its session times.  Nothing here decodes a frame: reception is a rule
on levels, and the margins are assumptions (named below).

Clients knock on the calling frequency A, in one of --subs sub-channels.  A
gateway that is on A and hears a knock remembers it and, when it is free,
answers with a grant; the client answers with its CALL on A; both move to
the gateway's working frequency for the session; the gateway returns.

  pool   every gateway listens on the same A; a client is served by
         whichever free gateway it reaches answers first (the better it
         heard the knock, the sooner it answers).
  home   the same protocol, but each client uses one gateway only, on that
         gateway's own calling frequency: the one it hears best (--home
         best: a client that knows), or any it reaches (--home any: one
         that does not).  The difference from pool is what a shared
         calling frequency is worth.

For today's blind calls run utils/access_sim.py --mode blind with the
clients of one gateway: it has no notion of several.

What is modelled: knocks that collide (the stronger by KNOCK_OVER_DB is
heard), grants and CALLs that collide (the stronger by CAPTURE_DB decodes),
a gateway deaf while it transmits and absent while it serves, gateways that
do or do not hear each other's grants (--gg), a grant that lists the other
clients the gateway knows so that they stop knocking and that keeps its
sub-channel for the CALL that answers it, a gateway that leaves a client
it hears poorly to a better-placed one for a while (--defer), wasted trips,
the 9-minute identification of a client that keeps knocking.  Not modelled:
fading, a session that fails, stations of today on A, misread numbers.
"""
import argparse
import heapq
import random
import statistics
from access_sim import T_SEND, interp

MIX = [(20, .15), (10, .25), (5, .25), (0, .20), (-5, .15)]
KNOCK_FLOOR_DB = -12.0   # utils/pattern_probe wcurve, the 1 kHz pattern
KNOCK_OVER_DB = 3.0      # two knocks at once: the stronger by this is heard (assumed)
CAPTURE_DB = 6.0         # two coded frames at once (assumed)
GUARD = 0.7              # between a frame and its answer (arq_protocol.h's turn guard)
MOVE = 2.0               # retune and settle, each session (assumed)
WASTE = 8.0              # a client that moved and got no ACCEPT returns after this (assumed)
ID_EVERY = 540.0         # a knocking client identifies every 9 minutes


def ctl_s(snr):
    """A 14-byte control frame: the short one on a good path, else DATAC16."""
    return 1.86 if snr >= 3 else 3.74


class Node:
    pass


class Pool:
    def __init__(self, a, seed):
        self.a, self.rng = a, random.Random(seed)
        self.now, self.q, self.n = 0.0, [], 0
        rng = self.rng
        snrs = [s for s, w in MIX for _ in range(int(round(w * 100)))]
        self.G = [Node() for _ in range(a.gateways)]
        self.C = [Node() for _ in range(a.clients)]
        for i, g in enumerate(self.G):
            g.i, g.gw = i, True
            g.state, g.on_a_from, g.mem, g.token, g.granted = 'idle', 0.0, {}, 0, None
            g.timer = False
            g.busy_s = 0.0
        self.gg = [[False] * a.gateways for _ in self.G]
        for i in range(a.gateways):
            for j in range(i):
                self.gg[i][j] = self.gg[j][i] = rng.random() < a.gg
        for i, c in enumerate(self.C):
            c.i, c.gw = i, False
            c.snr = {}
            for g in self.G:
                if rng.random() < a.reach:
                    c.snr[g.i] = rng.choice(snrs)
            if not c.snr:
                c.snr[rng.randrange(a.gateways)] = rng.choice(snrs)
            if a.scheme == 'home':
                # the gateway it hears best, or (--home any) one it reaches, as a
                # client that does not know which is best today
                best = max(c.snr, key=lambda k: c.snr[k]) if a.home == 'best' else rng.choice(sorted(c.snr))
                c.snr = {best: c.snr[best]}
            c.home = max(c.snr, key=lambda k: c.snr[k])
            c.msgs, c.state, c.epoch, c.k, c.sub, c.last_id = [], 'idle', 0, 0, 0, 0.0
            c.quiet = {}
        self.cc = {}
        self.air = []          # on A: (t0, t1, node, kind, sub, freq)
        self.delivered = []    # (delay, prio, snr)
        self.t_air = 0.0
        self.knocks = self.grants = self.grants_lost = self.wasted = self.ids = 0
        self.dup, self.recent = 0, []
        self.why = dict(gone=0, talking=0, grant=0, other=0)
        for c in self.C:
            self.at(rng.expovariate(a.rate / 3600.0), self.arrive, c)

    # --- plumbing -----------------------------------------------------------
    def at(self, t, fn, *args):
        heapq.heappush(self.q, (t, self.n, fn, args))
        self.n += 1

    def run(self, until):
        while self.q and self.q[0][0] <= until:
            self.now, _, fn, args = heapq.heappop(self.q)
            fn(*args)
        self.now = until

    def freq(self, c):
        """Which calling frequency a client uses: one for all, or its gateway's."""
        return 0 if self.a.scheme == 'pool' else c.home

    def gfreq(self, g):
        return 0 if self.a.scheme == 'pool' else g.i

    def level(self, src, rcv):
        """Level of src at rcv in dB, or None when rcv does not hear src."""
        if src is rcv:
            return None
        if src.gw and rcv.gw:
            return 10.0 if self.gg[src.i][rcv.i] else None
        if src.gw != rcv.gw:
            c, g = (rcv, src) if src.gw else (src, rcv)
            return c.snr.get(g.i)
        key = (min(src.i, rcv.i), max(src.i, rcv.i))
        if key not in self.cc:
            self.cc[key] = random.Random(hash(key) ^ self.a.clients).random() < self.a.hear
        return 5.0 if self.cc[key] else None

    def tx(self, node, kind, dur, sub, f):
        t = (self.now, self.now + dur, node, kind, sub, f)
        self.air.append(t)
        self.t_air += dur
        if len(self.air) > 600:
            self.air = [x for x in self.air if x[1] > self.now - 60]
        return t

    def busy_until(self, node, sub, f):
        """Carrier sense: the end of what node hears now on this sub-channel
        (sub None: on any, as a gateway that is about to grant listens).  A
        transmission younger than --sense-s is not noticed yet."""
        end = 0.0
        for t0, t1, src, kind, s, ff in self.air:
            if t0 <= self.now - self.a.sense_s and self.now < t1 and ff == f and (sub is None or s == sub) \
                    and self.level(src, node) is not None:
                if sub is None and kind == 'knock':
                    continue
                end = max(end, t1)
        return end

    def receives(self, t, rcv, floor, margin):
        t0, t1, src, _, sub, f = t
        lv = self.level(src, rcv)
        if lv is None or lv < floor:
            return False
        if rcv.gw:
            if rcv.state == 'session' or rcv.on_a_from > t0 or self.gfreq(rcv) != f:
                return False
        elif rcv.state == 'session':
            return False
        for u0, u1, s2, _, sub2, f2 in self.air:
            if s2 is src or u1 <= t0 or u0 >= t1 or f2 != f:
                continue
            if s2 is rcv:
                return False              # half duplex
            if sub2 != sub:
                continue
            l2 = self.level(s2, rcv)
            if l2 is not None and lv - l2 < margin:
                return False
        return True

    # --- clients ------------------------------------------------------------
    def arrive(self, c):
        prio = self.rng.random() < self.a.prio
        c.msgs.append((self.now, prio))
        c.msgs.sort(key=lambda m: (not m[1], m[0]))
        self.at(self.now + self.rng.expovariate(self.a.rate / 3600.0), self.arrive, c)
        if c.state == 'idle':
            self.start_knocking(c, 0.1 + self.rng.random())

    def start_knocking(self, c, delay):
        c.state, c.k = 'knocking', 0
        c.epoch += 1
        c.last_id = self.now
        self.at(self.now + delay, self.knock, c, c.epoch)

    def knock(self, c, epoch):
        if c.epoch != epoch or c.state != 'knocking':
            return
        a = self.a
        sub = self.rng.randrange(a.subs)
        free = max(self.busy_until(c, sub, self.freq(c)), c.quiet.get(sub, 0.0))
        if free > self.now:
            self.at(free + 0.2 + 1.3 * self.rng.random(), self.knock, c, epoch)
            return
        if self.now - c.last_id >= ID_EVERY:         # the ten-minute rule
            c.last_id = self.now
            self.ids += 1
            t = self.tx(c, 'id', ctl_s(max(c.snr.values())), sub, self.freq(c))
            self.at(t[1] + 0.5, self.knock, c, epoch)
            return
        c.sub = sub
        self.knocks += 1
        t = self.tx(c, 'knock', a.knock_s, sub, self.freq(c))
        self.at(t[1], self.knock_end, c, epoch, t)

    def knock_end(self, c, epoch, t):
        for g in self.G:
            if g.i in c.snr and self.receives(t, g, KNOCK_FLOOR_DB, KNOCK_OVER_DB):
                e = g.mem.get(c.i)
                if e is None:
                    g.mem[c.i] = dict(c=c, t=self.now, prio=c.msgs[0][1], sub=c.sub, tries=0, seen=self.now, listed=False,
                                      ok=self.now + self.defer(c.snr[g.i], c.msgs[0][1]))
                else:
                    e['seen'], e['sub'], e['prio'] = self.now, c.sub, c.msgs[0][1]
                e = g.mem[c.i]
                # a gateway whose grant to this client went unanswered answers its
                # next knock after a longer random pause: another gateway that it
                # does not hear may be answering too
                self.consider(g, fresh=c.snr[g.i], extra=self.a.retry_pause * e['tries'] * self.rng.random()
                              if self.a.retry_pause > 0 and e['tries'] else 0.0)
        if c.epoch != epoch or c.state != 'knocking':
            return
        gap = self.rng.uniform(4.0, 8.0) * min(1.5 ** c.k, self.a.backoff_max / 6.0)
        # a client listens through the whole time an answer may take before it
        # knocks again: the longest answer delay, the pause, the slow grant
        if self.a.listen:
            gap = max(gap, self.a.answer_max + self.a.jitter + self.a.retry_pause * min(c.k, 2) + ctl_s(-12) + 0.5)
        c.k += 1
        self.at(self.now + gap, self.knock, c, epoch)

    # --- gateways -----------------------------------------------------------
    def defer(self, snr, prio):
        """A gateway that hears a client poorly leaves it a while to one that
        may hear it better: nothing from 10 dB up, --defer seconds at -5 dB.
        Priority traffic is not deferred."""
        if prio or self.a.scheme != 'pool':
            return 0.0
        return self.a.defer * min(1.0, max(0.0, (10.0 - snr) / 15.0))

    def consider(self, g, fresh=None, collect=0.0, extra=0.0):
        """A free gateway with requests arms one grant: priority, then the oldest."""
        if g.state != 'idle' or g.timer or not g.mem:
            return
        for k in [k for k, e in g.mem.items()
                  if self.now - e['seen'] > (self.a.wait_max + 60 if e['listed'] else self.a.forget)]:
            del g.mem[k]
        if not g.mem:
            return
        soon = min(e['ok'] for e in g.mem.values())
        # the better it heard the knock, the sooner it answers: --answer-min at
        # 20 dB, --answer-max at -12 dB, and a random pause on top so that two
        # gateways that heard it alike do not answer together
        a = self.a
        d = a.answer_min + (a.answer_max - a.answer_min) * (20.0 - (fresh if fresh is not None else 5.0)) / 32.0
        d = min(max(d, a.answer_min), a.answer_max)
        if a.jitter > 0:
            d += a.jitter * self.rng.random()
        d += extra
        g.timer = True
        g.token += 1
        self.at(max(self.now + max(collect, d), soon), self.grant, g, g.token)

    def grant(self, g, token):
        if g.token != token:
            return
        g.timer = False
        if g.state != 'idle' or not g.mem:
            return
        ready = [e for e in g.mem.values() if e['ok'] <= self.now and
                 (not self.a.fresh or e['seen'] >= g.on_a_from or e['listed'])]
        if not ready:
            if any(e['ok'] > self.now for e in g.mem.values()):
                self.consider(g)
            return
        if self.a.order == 'age':
            e = min(ready, key=lambda e: (not e['prio'], e['t']))
        else:
            # shortest session first, with a credit for the time waited: a gateway
            # serves the clients it hears well, and nobody waits for ever
            e = min(ready, key=lambda e: (not e['prio'],
                                          interp(T_SEND, e['c'].snr[g.i]) - self.a.age_credit * (self.now - e['t'])))
        c = e['c']
        free = self.busy_until(g, None, self.gfreq(g))
        if free > self.now:
            g.timer = True
            g.token += 1
            self.at(free + 0.1 + 0.4 * self.rng.random(), self.grant, g, g.token)
            return
        g.state, g.granted = 'granting', c
        self.grants += 1
        # a second gateway answering a client another has just answered
        if any(cc is c and gg is not g and self.now < t1 + GUARD for t1, gg, cc in self.recent):
            self.dup += 1
        self.recent = [x for x in self.recent if x[0] > self.now - 10] + \
            [(self.now + ctl_s(c.snr[g.i]), g, c)]
        t = self.tx(g, 'grant', ctl_s(c.snr[g.i]), e['sub'], self.gfreq(g))
        self.at(t[1], self.grant_end, g, c, t, g.token)

    def grant_end(self, g, c, t, token):
        for h in self.G:                       # a gateway that decodes the grant stands down
            if h is not g and c.i in h.mem and self.receives(t, h, -7.0, CAPTURE_DB):
                del h.mem[c.i]
        hold = self.now + GUARD + ctl_s(c.snr[g.i]) + 0.5
        for l in self.C:                       # a grant keeps its sub-channel for the CALL that answers it
            if l is not c and l.state == 'knocking' and self.receives(t, l, -7.0, CAPTURE_DB):
                l.quiet[t[4]] = hold
        if self.a.listing:
            for e in g.mem.values():           # the others it knows are told to wait
                l = e['c']
                if l is not c:
                    e['listed'] = True
                    e['seen'] = self.now
                if l is not c and l.state == 'knocking' and self.receives(t, l, -7.0, CAPTURE_DB):
                    l.state = 'waiting'
                    l.epoch += 1
                    self.at(self.now + self.a.wait_max, self.resume, l, l.epoch)
        if c.state in ('knocking', 'waiting') and c.msgs and self.receives(t, c, -7.0, CAPTURE_DB):
            c.state = 'called'
            c.epoch += 1
            self.at(self.now + GUARD, self.call, c, g)
        else:
            self.grants_lost += 1
            self.why[self.lost_why(t, c)] += 1
        self.at(self.now + GUARD + ctl_s(c.snr[g.i]) + 1.0, self.grant_timeout, g, c, token)

    def lost_why(self, t, c):
        """Why the client did not take a grant: it was no longer asking (served
        or called by another gateway), it was transmitting, another grant was
        on the air, or something else covered it."""
        if c.state not in ('knocking', 'waiting') or not c.msgs:
            return 'gone'
        over = [u for u in self.air if u[2] is not t[2] and u[1] > t[0] and u[0] < t[1] and u[5] == t[5]]
        if any(u[2] is c for u in over):
            return 'talking'
        if any(u[3] == 'grant' and self.level(u[2], c) is not None for u in over):
            return 'grant'
        return 'other'

    def resume(self, c, epoch):
        if c.epoch == epoch and c.state == 'waiting':
            self.start_knocking(c, self.rng.random())

    def call(self, c, g):
        c.last_id = self.now
        t = self.tx(c, 'call', ctl_s(c.snr[g.i]), c.sub, self.freq(c))
        self.at(t[1], self.call_end, c, g, t)

    def call_end(self, c, g, t):
        for h in self.G:                       # every gateway that hears the CALL knows who was chosen
            if h is not g and c.i in h.mem and self.receives(t, h, -7.0, CAPTURE_DB):
                del h.mem[c.i]
        if g.state == 'granting' and g.granted is c and self.receives(t, g, -7.0, CAPTURE_DB):
            g.state, c.state = 'session', 'session'
            g.mem.pop(c.i, None)
            dur = MOVE + interp(T_SEND, c.snr[g.i])
            g.busy_s += dur
            self.at(self.now + dur, self.session_end, g, c)
        else:
            self.wasted += 1
            c.state = 'moved'
            c.epoch += 1
            self.at(self.now + WASTE, self.back, c, c.epoch)

    def back(self, c, epoch):
        if c.epoch == epoch and c.state == 'moved':
            self.start_knocking(c, self.rng.random())

    def grant_timeout(self, g, c, token):
        if g.state != 'granting' or g.granted is not c or g.token != token:
            return
        g.state, g.granted = 'idle', None
        e = g.mem.get(c.i)
        if e:
            e['tries'] += 1
            e['t'] = self.now               # to the back of its class
            if e['tries'] >= 3:
                del g.mem[c.i]
            elif self.a.retry_pause > 0:
                e['seen'] = g.on_a_from - 1.0   # not granted again until it knocks again
        self.consider(g, fresh=c.snr[g.i] if self.a.listen else None)

    def session_end(self, g, c):
        t0, prio = c.msgs.pop(0)
        self.delivered.append((self.now - t0, prio, c.snr[g.i], c.snr[g.i] >= max(c.snr.values())))
        g.state, g.granted, g.on_a_from = 'idle', None, self.now + MOVE / 2
        c.state = 'idle'
        if c.msgs:
            self.start_knocking(c, MOVE / 2 + self.rng.random())
        self.consider(g, collect=self.a.collect + MOVE / 2)


def one(a, seed):
    s = Pool(a, seed)
    T = a.hours * 3600.0
    s.run(T)
    d = s.delivered
    med = lambda xs: statistics.median(xs) if xs else float('nan')
    q = lambda xs, p: sorted(xs)[min(len(xs) - 1, int(p * len(xs)))] if xs else float('nan')
    alld = [x[0] for x in d]
    nfreq = 1 if a.scheme == 'pool' else a.gateways
    return dict(delivered=len(d) / a.hours, left=sum(len(c.msgs) for c in s.C),
                med=med(alld), p90=q(alld, .9),
                prio=med([x[0] for x in d if x[1]]), prio90=q([x[0] for x in d if x[1]], .9),
                weak=med([x[0] for x in d if x[2] <= 0]), strong=med([x[0] for x in d if x[2] >= 10]),
                util=sum(g.busy_s for g in s.G) / (T * a.gateways),
                a_air=s.t_air / (T * nfreq * a.subs),
                knocks=s.knocks / max(1, len(d)), grants=s.grants / max(1, len(d)),
                lost=s.grants_lost / max(1, s.grants), wasted=s.wasted / max(1, len(d)), ids=s.ids / a.hours,
                dup=s.dup / max(1, s.grants), best=sum(1 for x in d if x[3]) / max(1, len(d)),
                path=statistics.fmean(x[2] for x in d) if d else float('nan'),
                **{'why_' + k: v / max(1, s.grants) for k, v in s.why.items()})


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--scheme', choices=['pool', 'home'], default='pool')
    p.add_argument('--home', choices=['best', 'any'], default='best', help='scheme home: the gateway a client uses')
    p.add_argument('--gateways', type=int, default=4)
    p.add_argument('--clients', type=int, default=64)
    p.add_argument('--rate', type=float, default=2.0, help='messages per client per hour')
    p.add_argument('--reach', type=float, default=0.6, help='probability a client reaches a gateway (at least one)')
    p.add_argument('--gg', type=float, default=0.5, help='probability two gateways hear each other')
    p.add_argument('--hear', type=float, default=0.2, help='probability two clients hear each other')
    p.add_argument('--prio', type=float, default=0.1, help='share of priority messages')
    p.add_argument('--subs', type=int, default=4, help='calling sub-channels in the passband')
    p.add_argument('--knock-s', type=float, default=1.6, help='a knock with its number (1.6: the 500 Hz pattern; 0.8: the 1 kHz one)')
    p.add_argument('--collect', type=float, default=3.0, help='seconds a returning gateway listens before it grants')
    p.add_argument('--backoff-max', type=float, default=60.0, help='longest gap between knocks, seconds (about)')
    p.add_argument('--wait-max', type=float, default=240.0, help='a client told to wait knocks again after this')
    p.add_argument('--forget', type=float, default=150.0, help='a gateway forgets a request it did not list and has not heard for this long')
    p.add_argument('--defer', type=float, default=0.0, help='pool: seconds a gateway leaves a client it hears at -5 dB to a better-placed one (0: none)')
    p.add_argument('--answer-min', type=float, default=0.3, help='seconds before a gateway answers a knock heard at 20 dB')
    p.add_argument('--answer-max', type=float, default=2.3, help='the same for a knock heard at -12 dB')
    p.add_argument('--jitter', type=float, default=0.0, help='a random pause of up to this many seconds added to the answer delay')
    p.add_argument('--sense-s', type=float, default=0.0, help='seconds a station needs to notice that a transmission has started')
    p.add_argument('--listen', action='store_true', help='a client listens through the whole answer window before it knocks again, and a gateway that repeats a grant times it by that client (off: the model as it was for pool-results.txt)')
    p.add_argument('--retry-pause', type=float, default=0.0, help='a gateway whose grant went unanswered waits for that client to knock again and adds a random pause of up to this many seconds per failed grant (0: it repeats the grant at once)')
    p.add_argument('--no-listing', dest='listing', action='store_false', help='grants do not list who else waits')
    p.add_argument('--order', choices=['age', 'short'], default='age', help='after priority: the oldest request, or the shortest session with a credit for waiting')
    p.add_argument('--age-credit', type=float, default=0.1, help='order short: seconds of session a second of waiting is worth')
    p.add_argument('--fresh', action='store_true', help='a returning gateway grants only requests heard since it returned (or that it told to wait)')
    p.add_argument('--hours', type=float, default=6.0)
    p.add_argument('--seeds', type=int, default=10)
    a = p.parse_args()
    rs = [one(a, 1000 + i) for i in range(a.seeds)]
    m = {k: statistics.fmean(r[k] for r in rs if r[k] == r[k]) if any(r[k] == r[k] for r in rs) else float('nan')
         for k in rs[0]}
    se = lambda k: statistics.stdev(r[k] for r in rs) / len(rs) ** 0.5 if len(rs) > 1 else float('nan')
    print(f"POOL scheme={a.scheme}{"-" + a.home if a.scheme == "home" else ""} gateways={a.gateways} clients={a.clients} rate={a.rate:g} "
          f"offered={a.clients * a.rate:g}/h reach={a.reach:g} gg={a.gg:g} hear={a.hear:g} prio={a.prio:g} "
          f"subs={a.subs} knock_s={a.knock_s:g} collect={a.collect:g} backoff_max={a.backoff_max:g} "
          f"wait_max={a.wait_max:g} listing={int(a.listing)} defer={a.defer:g} forget={a.forget:g} order={a.order} age_credit={a.age_credit:g} fresh={int(a.fresh)} "
          f"answer={a.answer_min:g}-{a.answer_max:g} jitter={a.jitter:g} sense={a.sense_s:g} listen={int(a.listen)} retry_pause={a.retry_pause:g} hours={a.hours:g} seeds={a.seeds} | "
          f"delivered={m['delivered']:.1f}/h left={m['left']:.0f} delay_med={m['med']:.0f}s p90={m['p90']:.0f}s "
          f"prio_med={m['prio']:.0f}s prio_p90={m['prio90']:.0f}s weak_med={m['weak']:.0f}s strong_med={m['strong']:.0f}s "
          f"gw_util={m['util']:.2f} a_airtime={m['a_air']:.3f} knocks_per_msg={m['knocks']:.1f} "
          f"grants_per_msg={m['grants']:.2f} grants_lost={m['lost']:.2f} wasted_per_msg={m['wasted']:.3f} ids_per_h={m['ids']:.1f} "
          f"double_grants={m['dup']:.3f} by_best_gw={m['best']:.2f} path_db={m['path']:.1f} "
          f"lost_gone={m['why_gone']:.3f} lost_talking={m['why_talking']:.3f} lost_grant={m['why_grant']:.3f} lost_other={m['why_other']:.3f} "
          f"se_delivered={se('delivered'):.1f} se_med={se('med'):.0f}s se_prio_p90={se('prio90'):.0f}s")


if __name__ == '__main__':
    main()
