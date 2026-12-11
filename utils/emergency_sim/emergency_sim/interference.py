"""OPTIONAL HYPOTHESIS (Config.interference, off by default): calls on the same
frequency disturb each other and the sessions in progress, which slows messages
down.

NOTHING in this project calibrates it: the numbers in Config section 6
(channel_bandwidth_hz, p_detect_busy, capture_db, session_abort_seconds,
sinr_floor_db) are assumptions.  With the switch off `sim.run` never reaches
this module, so every other result is unchanged.

What is modelled (see README, "Interference hypothesis"):

* A client calling a station transmits on the frequency of one of the
  station's channels on the chosen band (open this hour; at random if several).
  Two transmissions overlap in frequency when their centres are closer than
  `channel_bandwidth_hz`, so callers of different gateways interact too.
* An interferer is heard at a gateway only if the WSPR matrix has a direct cell
  (transmitter = the disaster country, receiver = the gateway's country) on the
  band and hour of the interferer; its level there is drawn from that cell's
  normal, with the same power offset as the signals.  No cell, no interference
  at that gateway (this understates it).  A transmission is always heard, at
  its own level, by the gateway it is addressed to.
* Before calling, a client hears an occupied overlapping frequency with
  probability `p_detect_busy` and backs off without transmitting.
* Calls that overlap in time and frequency at a gateway: a call is decoded only
  if its level exceeds the power sum of the others by `capture_db`.
* A session in progress runs at the rate for SINR = its level minus the power
  sum of the interferers heard at its gateway and the noise (0 dB: every level
  is in dB over noise).  Below `sinr_floor_db` there is no progress; after
  `session_abort_seconds` without progress the session fails and its message
  goes back to the operator's queue.
"""
from __future__ import annotations

import heapq
import math
import random
from collections import deque
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np

from . import sim

INTERF_CAUSES = ("channel_busy_heard", "collision", "interference")
ALL_CAUSES = sim.CAUSES + INTERF_CAUSES


def frequencies_overlap(f1: float, f2: float, bandwidth_hz: float) -> bool:
    """Two transmissions overlap in frequency when their centres are closer
    than the channel bandwidth."""
    return abs(f1 - f2) < bandwidth_hz


def power_sum_db(levels_db: Sequence[float]) -> float:
    """Power sum of levels in dB (-inf for none)."""
    if not levels_db:
        return float("-inf")
    return 10.0 * math.log10(sum(10.0 ** (v / 10.0) for v in levels_db))


def capture_succeeds(own_db: float, others_db: Sequence[float], capture_db: float) -> bool:
    """A call overlapping others is decoded only if it is stronger than the
    power sum of the others by more than `capture_db`."""
    if not others_db:
        return True
    return own_db - power_sum_db(others_db) > capture_db


class _Tx:
    """A transmission: a call (attempt_seconds long) or a session."""
    __slots__ = ("id", "op", "kind", "s", "band", "hour", "freq", "start", "end", "own",
                 "levels", "ok", "n", "call_start", "nbytes", "was_first", "att", "prog",
                 "last_t", "rate", "stall", "ver", "disturbed")


def run_interference(scn, start_hour: int, seed: int, arrivals: Optional[Sequence] = None) -> dict:
    """The event simulation with the interference hypothesis.  Same inputs and
    result as `sim.run`, plus the new failure causes and an `interference` block."""
    cfg = scn.cfg
    rates = scn.rates
    rng = random.Random(seed)                       # as sim.run: gateway pick, link draw, back-off
    irng = random.Random(f"interference-{seed}")    # channel pick, busy detection, interferer levels
    nprng = np.random.default_rng(seed)
    horizon = cfg.horizon_hours * 3600.0
    n_ops = scn.n_operators
    thr = scn.threshold
    floor = cfg.sinr_floor_db if cfg.sinr_floor_db is not None else thr
    bw = cfg.channel_bandwidth_hz
    att_s = cfg.attempt_seconds
    if arrivals is None:
        a_ops, a_t = sim.draw_arrivals(scn, start_hour, nprng)
    else:
        a_ops, a_t = arrivals
    a_ops = [int(x) for x in a_ops]
    a_t = [float(x) for x in a_t]
    offered = len(a_ops)

    pending = [0] * n_ops
    state = [0] * n_ops          # 0 idle, 1 trying (also while a call is on the air), 2 in a session
    attempts = [0] * n_ops
    sess_at: list = [None] * scn.n_stations    # the session in progress at a station
    busy_sec = [0.0] * scn.n_stations
    first_arr = [-1.0] * n_ops
    first_q = [False] * n_ops
    first_done = [-1.0] * n_ops
    first_att = [0] * n_ops
    deliv_n = [0] * n_ops
    sess_unf = [False] * n_ops
    last_cause: list = [None] * n_ops

    fail = {c: 0 for c in ALL_CAUSES}
    dropped_last = {c: 0 for c in ALL_CAUSES}
    st = dict(attempts=0, delivered=0, dropped=0, unfinished_sessions=0, sessions=0,
              calls=0, backed_off=0, collisions=0, disturbed=0, aborted=0, seq=0, txid=0)
    sess_log: list = []
    by_hour = [0] * cfg.horizon_hours
    by_country: Dict[str, int] = {}
    by_band: Dict[str, int] = {}
    heap: list = []
    active: Dict[int, Dict[int, _Tx]] = {}       # frequency bucket -> {id: transmission}
    recent: deque = deque()                       # calls that ended, in order of their end

    def push(t, kind, op, payload):
        st["seq"] += 1
        heapq.heappush(heap, (t, st["seq"], kind, op, payload))

    # ---- the set of transmissions on the air -------------------------------
    def add_active(x):
        active.setdefault(int(x.freq // bw), {})[x.id] = x

    def del_active(x):
        del active[int(x.freq // bw)][x.id]

    def near(freq):
        """Transmissions on the air whose frequency overlaps `freq`."""
        b = int(freq // bw)
        out = []
        for k in (b - 1, b, b + 1):
            d = active.get(k)
            if d:
                out.extend(x for x in d.values() if abs(x.freq - freq) < bw)
        return out

    def level_at(x, s):
        """Level (dB over noise) of transmission x at gateway station s, or
        None when s does not hear it."""
        if s == x.s:
            return x.own
        lv = x.levels
        if s in lv:
            return lv[s]
        lk = scn.links.get((scn.st_country[s], x.band, x.hour))
        if lk is None or lk.source != "direct":
            v = None
        else:
            v = irng.gauss(lk.median_3k, lk.std) if lk.std > 0 else lk.median_3k
        lv[s] = v
        return v

    # ---- sessions ----------------------------------------------------------
    def update(sess, t):
        """Advance a session to t and set its rate for the interferers now on
        the air; (re)schedule its end, or its abort when it makes no progress."""
        if sess.rate > 0:
            sess.prog += sess.rate * (t - sess.last_t)
        sess.last_t = t
        ipow = 0.0
        for x in near(sess.freq):
            if x is sess:
                continue
            lv = level_at(x, sess.s)
            if lv is not None:
                ipow += 10.0 ** (lv / 10.0)
        if ipow > 0:
            sess.disturbed = True
        sinr = sess.own - 10.0 * math.log10(1.0 + ipow)
        sess.ver += 1
        if sinr < floor:
            sess.rate = 0.0
            if sess.stall is None:
                sess.stall = t
            push(sess.stall + cfg.session_abort_seconds, 5, sess.op, (sess, sess.ver))
        else:
            sess.rate = 1.0 / rates.session_seconds(sinr, sess.nbytes, cfg.rate_model, cfg.rate_interp)
            sess.stall = None
            push(t + max(0.0, 1.0 - sess.prog) / sess.rate, 4, sess.op, (sess, sess.ver))

    def refresh(x, t):
        """x appeared or disappeared: re-rate every session that hears it."""
        for y in near(x.freq):
            if y.kind == "sess" and y is not x and level_at(x, y.s) is not None:
                update(y, t)

    def close_session(sess, t):
        del_active(sess)
        sess_at[sess.s] = None
        busy_sec[sess.s] += min(t, horizon) - sess.call_start
        st["disturbed"] += sess.disturbed

    # ---- attempts ----------------------------------------------------------
    def fail_attempt(op, t_now, extra, cause):
        fail[cause] += 1
        last_cause[op] = cause
        attempts[op] += 1
        if attempts[op] >= cfg.max_attempts:
            first_q[op] = False
            st["dropped"] += pending[op]
            dropped_last[cause] += pending[op]
            pending[op] = 0
            state[op] = 0
        else:
            nxt = t_now + extra + rng.expovariate(1.0 / cfg.backoff_mean_seconds)
            if nxt < horizon:
                push(nxt, 0, op, None)

    def call_collides(c):
        others = []
        for x in near(c.freq):
            if x.kind == "call" and x is not c and x.start < c.end:
                lv = level_at(x, c.s)
                if lv is not None:
                    others.append(lv)
        for x in recent:
            if x is not c and x.end > c.start and abs(x.freq - c.freq) < bw:
                lv = level_at(x, c.s)
                if lv is not None:
                    others.append(lv)
        return not capture_succeeds(c.own, others, cfg.capture_db)

    ai = 0
    na = offered
    while True:
        next_arrival = a_t[ai] if ai < na else None
        if heap and (next_arrival is None or heap[0][0] < next_arrival):
            t, _, kind, op, payload = heapq.heappop(heap)
        elif next_arrival is not None:
            t, kind, op, payload = next_arrival, 2, a_ops[ai], None
            ai += 1
        else:
            break
        if t > horizon:
            break

        if kind == 2:                       # a message arrives
            pending[op] += 1
            if first_arr[op] < 0:
                first_arr[op] = t
                first_q[op] = True
            if state[op] == 0:
                state[op] = 1
                attempts[op] = 0
                push(t, 0, op, None)
            continue

        if kind == 4 or kind == 5:          # a session ends / is aborted (stale events are skipped)
            sess, ver = payload
            if ver != sess.ver or sess_at[sess.s] is not sess:
                continue
            close_session(sess, t)
            if kind == 4:
                n = sess.n
                sess_log.append((sess.nbytes, t - sess.start))
                deliv_n[op] += n
                if sess.was_first:
                    first_done[op] = t
                    first_att[op] = sess.att
                st["delivered"] += n
                by_hour[min(int(t // 3600), cfg.horizon_hours - 1)] += n
                g = scn.st_country[sess.s]
                by_country[g] = by_country.get(g, 0) + n
                by_band[sess.band] = by_band.get(sess.band, 0) + n
                if pending[op] > 0:
                    state[op] = 1
                    attempts[op] = 0
                    push(t, 0, op, None)
                else:
                    state[op] = 0
            else:                           # no progress for session_abort_seconds
                st["aborted"] += 1
                pending[op] += sess.n
                if sess.was_first:
                    first_q[op] = True
                state[op] = 1
                fail_attempt(op, t, 0.0, "interference")
            refresh(sess, t)
            continue

        if kind == 3:                       # a call ends
            c = payload
            del_active(c)
            recent.append(c)
            while recent and recent[0].end <= t - att_s:
                recent.popleft()
            if not c.ok:                    # it failed when it started; it only disturbed others
                refresh(c, t)
                continue
            if call_collides(c):
                st["collisions"] += 1
                fail_attempt(op, t, 0.0, "collision")
                refresh(c, t)
            elif sess_at[c.s] is not None:  # cannot happen with capture_db >= 0; kept as a guard
                fail_attempt(op, t, 0.0, "busy")
                refresh(c, t)
            else:                           # the session starts; same level as the call, nobody else changes
                sess = _Tx()
                st["txid"] += 1
                sess.id, sess.op, sess.kind, sess.s = st["txid"], op, "sess", c.s
                sess.band, sess.hour, sess.freq = c.band, c.hour, c.freq
                sess.start, sess.end, sess.own, sess.levels, sess.ok = t, None, c.own, c.levels, True
                sess.n, sess.call_start = c.n, c.start
                sess.nbytes = c.n * cfg.message_bytes
                sess.was_first = first_q[op]
                sess.att = attempts[op] + 1
                sess.prog, sess.last_t, sess.rate, sess.stall, sess.ver, sess.disturbed = 0.0, t, 0.0, None, 0, False
                first_q[op] = False
                pending[op] -= c.n
                state[op] = 2
                st["sessions"] += 1
                sess_at[c.s] = sess
                add_active(sess)
                update(sess, t)
            continue

        # kind == 0: an attempt starts at t
        st["attempts"] += 1
        n = pending[op]
        hour = (start_hour + int(t // 3600)) % 24
        picked = scn.pick(hour, rng)
        if picked is None:
            fail_attempt(op, t, att_s, scn.plans[hour].empty_reason)
            continue
        s, tier = picked
        chans = [f for f, hrs in scn.st_chan[s].get(tier.band, ()) if hrs[hour]]
        if not chans:
            chans = [f for f, _ in scn.st_chan[s].get(tier.band, ())]
        if not chans:
            raise ValueError(f"station {scn.st_ssid[s]} has no frequency_hz on {tier.band}: "
                             f"the interference hypothesis needs it")
        freq = chans[0] if len(chans) == 1 else irng.choice(chans)
        if near(freq) and (cfg.p_detect_busy >= 1.0
                           or (cfg.p_detect_busy > 0 and irng.random() < cfg.p_detect_busy)):
            st["backed_off"] += 1
            fail_attempt(op, t, att_s, "channel_busy_heard")
            continue
        lk = tier.link
        snr = rng.gauss(lk.median_3k, lk.std) if lk.std > 0 else lk.median_3k
        cause = None
        if sess_at[s] is not None or rng.random() < cfg.background_load:
            cause = "busy"
        elif snr < thr or (cfg.use_reliability and rng.random() > lk.reliability):
            cause = "propagation"
        c = _Tx()
        st["txid"] += 1
        c.id, c.op, c.kind, c.s, c.band, c.hour, c.freq = st["txid"], op, "call", s, tier.band, hour, freq
        c.start, c.end, c.own, c.levels, c.ok, c.n = t, t + att_s, snr, {}, cause is None, n
        st["calls"] += 1
        add_active(c)
        push(c.end, 3, op, c)
        refresh(c, t)                       # the call disturbs the sessions that hear it
        if cause is not None:
            fail_attempt(op, t, att_s, cause)
        # else: the outcome (collision or session) is decided when the call ends

    for sess in [x for x in sess_at if x is not None]:     # still in progress at the end
        st["unfinished_sessions"] += sess.n
        sess_unf[sess.op] = True
        busy_sec[sess.s] += horizon - sess.call_start
        st["disturbed"] += sess.disturbed

    extra = {"interference": {
        "calls_transmitted": st["calls"],
        "calls_not_made_channel_busy_heard": st["backed_off"],
        "calls_failed_collision": st["collisions"],
        "sessions_with_interference": st["disturbed"],
        "sessions_aborted": st["aborted"],
    }}
    return sim._result(scn, start_hour, seed, offered, pending, st["delivered"], st["dropped"],
                       st["unfinished_sessions"], by_hour, by_country, by_band, st["attempts"],
                       st["sessions"], fail, dropped_last, busy_sec, first_arr, first_done,
                       first_att, deliv_n, sess_unf, last_cause, sess_log, ALL_CAUSES, extra)


# ---- how many stations share frequencies in the data ---------------------------
def overlap_pairs(stations: Dict[str, Tuple[str, List[float]]], bandwidth_hz: float) -> dict:
    """Pairs of distinct stations with at least one pair of channels whose
    centres are closer than `bandwidth_hz`.  `stations`: ssid -> (country,
    [frequency_hz])."""
    chans = sorted((f, k) for k, (_, fs) in stations.items() for f in fs)
    pairs: Dict[Tuple[str, str], bool] = {}     # pair -> some channels have the same frequency
    for i, (fi, ki) in enumerate(chans):
        j = i + 1
        while j < len(chans) and chans[j][0] - fi < bandwidth_hz:
            fj, kj = chans[j]
            if kj != ki:
                key = (ki, kj) if ki < kj else (kj, ki)
                pairs[key] = pairs.get(key, False) or fj == fi
            j += 1
    inv = {x for p in pairs for x in p}
    return {
        "bandwidth_hz": bandwidth_hz,
        "stations": len(stations),
        "channels": len(chans),
        "station_pairs_with_overlapping_frequencies": len(pairs),
        "of_which_same_exact_frequency": sum(1 for v in pairs.values() if v),
        "of_which_different_countries": sum(1 for a, b in pairs if stations[a][0] != stations[b][0]),
        "stations_in_at_least_one_pair": len(inv),
    }


def frequency_report(data, cfg, scn=None, start_hour: int = 0, hours: int = 24) -> dict:
    """Station pairs that share overlapping frequencies: all listed stations
    after the status and mode-family filters, and (with `scn`) the stations of
    the scenario that have path data in the simulated span."""
    ch = data.channels
    ch = ch[ch["status"].isin(cfg.station_status) & ch["mode_family"].isin(cfg.mode_families)]
    st: Dict[str, Tuple[str, List[float]]] = {}
    for r in ch.itertuples(index=False):
        st.setdefault(r.ssid_callsign, (r.country_iso3, []))[1].append(float(r.frequency_hz))
    out = {"all_listed_stations": overlap_pairs(st, cfg.channel_bandwidth_hz)}
    if scn is not None:
        used = set()
        for k in range(hours):
            used.update(scn.plans[(start_hour + k) % 24].w_station)
        sub = {scn.st_ssid[i]: (scn.st_country[i],
                                [f for fs in scn.st_chan[i].values() for f, _ in fs])
               for i in sorted(used)}
        out["scenario_stations_with_path_data"] = overlap_pairs(sub, cfg.channel_bandwidth_hz)
        out["scenario_stations_with_path_data"]["country"] = scn.country
    return out


def frequency_text(rep: dict) -> str:
    L = []
    for k, label in (("all_listed_stations", "all listed stations (status and family filters, every country)"),
                     ("scenario_stations_with_path_data", "stations the scenario can use (path data in the span)")):
        if k not in rep:
            continue
        r = rep[k]
        L.append(f"{label}: {r['stations']} stations, {r['channels']} channels; centres closer than "
                 f"{r['bandwidth_hz']:.0f} Hz: {r['station_pairs_with_overlapping_frequencies']} station pairs "
                 f"({r['of_which_same_exact_frequency']} on the same frequency, "
                 f"{r['of_which_different_countries']} in different countries), "
                 f"{r['stations_in_at_least_one_pair']} stations in at least one pair")
    return "\n".join(L)
