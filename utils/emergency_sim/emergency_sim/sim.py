"""The 24-hour event simulation for one scenario, one seed."""
from __future__ import annotations

import heapq
import random
from typing import Dict, List, Optional, Sequence

import numpy as np

from .scenario import Scenario

CAUSES = ("no_station_open", "no_path_data", "propagation", "busy")


def draw_arrivals(scn: Scenario, start_hour: int, nprng: np.random.Generator):
    """(operator ids, arrival seconds), sorted by time.

    Each operator sends `messages_per_operator_day` messages (the fractional
    part is a Bernoulli draw per operator) at independent arrival times: a
    Poisson process over the horizon given its count, i.e. i.i.d. uniform,
    or drawn from the local-time profile when one is configured."""
    cfg = scn.cfg
    H = cfg.horizon_hours
    n = scn.n_operators
    base = int(cfg.messages_per_operator_day)
    frac = cfg.messages_per_operator_day - base
    counts = np.full(n, base, dtype=np.int64)
    if frac > 0:
        counts += (nprng.random(n) < frac)
    ops = np.repeat(np.arange(n), counts)
    m = len(ops)
    if cfg.arrival_profile_local is None:
        span = cfg.window_hours if cfg.window_hours is not None else H
        t = nprng.random(m) * span * 3600.0
    else:
        prof = np.asarray(cfg.arrival_profile_local, dtype=float)
        off = int(np.floor(cfg.utc_offset_hours))
        w = np.array([prof[(start_hour + off + i) % 24] for i in range(H)], dtype=float)
        hrs = nprng.choice(H, size=m, p=w / w.sum())
        t = (hrs + nprng.random(m)) * 3600.0
    order = np.argsort(t, kind="stable")
    return ops[order], t[order]


WITHIN_HOURS = (1, 3, 6, 12, 24)
END_STATES = ("out_of_attempts", "still_trying_at_end", "session_unfinished_at_end")
LAST_CAUSES = CAUSES + ("none",)


def _operator_outcomes(n_ops, first_arr, first_done, first_att, deliv_n, sess_unf,
                       pending, last_cause, last_causes=LAST_CAUSES):
    """What each operator experienced.  Time is counted from the operator's
    first attempt (= the arrival of its first message: an attempt starts at
    once) to the end of the session that delivered that message."""
    with_msg = [i for i in range(n_ops) if first_arr[i] >= 0]
    done = [i for i in with_msg if first_done[i] >= 0]
    wait = [first_done[i] - first_arr[i] for i in done]
    att = [first_att[i] for i in done]
    within = {str(h): sum(1 for w in wait if w <= h * 3600.0) for h in WITHIN_HOURS}
    none_ = [i for i in with_msg if deliv_n[i] == 0]
    by_state = {k: 0 for k in END_STATES}
    by_cause = {k: 0 for k in last_causes}
    cross = {k: {c: 0 for c in last_causes} for k in END_STATES}
    for i in none_:
        k = ("session_unfinished_at_end" if sess_unf[i]
             else "still_trying_at_end" if pending[i] > 0 else "out_of_attempts")
        c = last_cause[i] or "none"
        by_state[k] += 1
        by_cause[c] += 1
        cross[k][c] += 1
    out = {
        "operators_with_messages": len(with_msg),
        "first_message_delivered_within_hours": within,
        "first_message_delivered_ever": len(done),
        "first_message_never_delivered": len(with_msg) - len(done),
        "nothing_delivered": len(none_),
        "nothing_delivered_by_end_state": by_state,
        "nothing_delivered_by_last_failure_cause": by_cause,
        "nothing_delivered_by_end_state_and_last_cause": cross,
    }
    return out, {"attempts": att, "wait_seconds": wait}


def run(scn: Scenario, start_hour: int, seed: int,
        arrivals: Optional[Sequence] = None) -> dict:
    """Simulate `horizon_hours` from `start_hour`:00 UTC.

    `arrivals` (tests only) is a pair (operator ids, seconds), sorted."""
    if scn.cfg.access_mode != "oracle":
        from .access import run_access
        return run_access(scn, start_hour, seed, arrivals)
    if scn.cfg.interference:
        from .interference import run_interference
        return run_interference(scn, start_hour, seed, arrivals)
    cfg = scn.cfg
    rates = scn.rates
    rng = random.Random(seed)
    nprng = np.random.default_rng(seed)
    horizon = cfg.horizon_hours * 3600.0
    n_ops = scn.n_operators
    thr = scn.threshold
    if arrivals is None:
        a_ops, a_t = draw_arrivals(scn, start_hour, nprng)
    else:
        a_ops, a_t = arrivals
    a_ops = [int(x) for x in a_ops]
    a_t = [float(x) for x in a_t]
    offered = len(a_ops)

    pending = [0] * n_ops
    state = [0] * n_ops          # 0 idle, 1 trying, 2 in a session
    attempts = [0] * n_ops
    busy_until = [0.0] * scn.n_stations
    busy_sec = [0.0] * scn.n_stations
    # per-operator bookkeeping (no random draws: results are unchanged)
    first_arr = [-1.0] * n_ops        # arrival of the operator's first message
    first_q = [False] * n_ops         # first message still queued, not yet in a session
    first_done = [-1.0] * n_ops       # end of the session that delivered it
    first_att = [0] * n_ops           # attempts it took (failed + the successful one)
    deliv_n = [0] * n_ops             # messages of the operator delivered
    sess_unf = [False] * n_ops        # a session of the operator ends after the horizon
    last_cause: list = [None] * n_ops  # cause of the operator's last failed attempt

    fail = {c: 0 for c in CAUSES}
    dropped_last = {c: 0 for c in CAUSES}
    attempts_total = 0
    sess_log: list = []          # (bytes, seconds) of each delivered session
    delivered = dropped = unfinished_sessions = 0
    by_hour = [0] * cfg.horizon_hours
    by_country: Dict[str, int] = {}
    by_band: Dict[str, int] = {}
    sessions = 0
    heap: list = []
    seq = 0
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

        if kind == 2:                       # a message arrives
            pending[op] += 1
            if first_arr[op] < 0:
                first_arr[op] = t
                first_q[op] = True
            if state[op] == 0:
                state[op] = 1
                attempts[op] = 0
                seq += 1
                heapq.heappush(heap, (t, seq, 0, op, None))
            continue

        if kind == 1:                       # a session ends (delivery)
            n, s, band, was_first, att, T = payload
            sess_log.append((n * cfg.message_bytes, T))
            deliv_n[op] += n
            if was_first:
                first_done[op] = t
                first_att[op] = att
            delivered += n
            by_hour[min(int(t // 3600), cfg.horizon_hours - 1)] += n
            g = scn.st_country[s]
            by_country[g] = by_country.get(g, 0) + n
            by_band[band] = by_band.get(band, 0) + n
            if pending[op] > 0:
                state[op] = 1
                attempts[op] = 0
                seq += 1
                heapq.heappush(heap, (t, seq, 0, op, None))
            else:
                state[op] = 0
            continue

        # kind == 0: an attempt starts at t
        attempts_total += 1
        n = pending[op]
        hour = (start_hour + int(t // 3600)) % 24
        cause = None
        picked = scn.pick(hour, rng)
        if picked is None:
            cause = scn.plans[hour].empty_reason
        else:
            s, tier = picked
            if busy_until[s] > t or rng.random() < cfg.background_load:
                cause = "busy"
            else:
                lk = tier.link
                snr = rng.gauss(lk.median_3k, lk.std) if lk.std > 0 else lk.median_3k
                if snr < thr or (cfg.use_reliability and rng.random() > lk.reliability):
                    cause = "propagation"
        if cause is None:
            T = rates.session_seconds(snr, n * cfg.message_bytes, cfg.rate_model, cfg.rate_interp)
            end = t + cfg.attempt_seconds + T
            busy_until[s] = end
            busy_sec[s] += min(end, horizon) - t
            pending[op] -= n
            state[op] = 2
            sessions += 1
            was_first = first_q[op]
            first_q[op] = False
            if end <= horizon:
                seq += 1
                heapq.heappush(heap, (end, seq, 1, op, (n, s, tier.band, was_first, attempts[op] + 1, T)))
            else:
                unfinished_sessions += n
                sess_unf[op] = True
            continue

        fail[cause] += 1
        last_cause[op] = cause
        attempts[op] += 1
        if attempts[op] >= cfg.max_attempts:
            first_q[op] = False
            dropped += pending[op]
            dropped_last[cause] += pending[op]
            pending[op] = 0
            state[op] = 0
        else:
            nxt = t + cfg.attempt_seconds + rng.expovariate(1.0 / cfg.backoff_mean_seconds)
            if nxt < horizon:
                seq += 1
                heapq.heappush(heap, (nxt, seq, 0, op, None))
            # else: the message is still queued when the 24 h end

    return _result(scn, start_hour, seed, offered, pending, delivered, dropped, unfinished_sessions,
                   by_hour, by_country, by_band, attempts_total, sessions, fail, dropped_last,
                   busy_sec, first_arr, first_done, first_att, deliv_n, sess_unf, last_cause,
                   sess_log, CAUSES)


def _result(scn, start_hour, seed, offered, pending, delivered, dropped, unfinished_sessions,
            by_hour, by_country, by_band, attempts_total, sessions, fail, dropped_last,
            busy_sec, first_arr, first_done, first_att, deliv_n, sess_unf, last_cause,
            sess_log, causes, extra=None) -> dict:
    """Assemble the result dict (shared by the model with and without the
    interference hypothesis)."""
    cfg = scn.cfg
    n_ops = scn.n_operators
    horizon = cfg.horizon_hours * 3600.0
    unfinished_queue = sum(pending)
    unfinished = unfinished_queue + unfinished_sessions
    assert delivered + dropped + unfinished == offered, (delivered, dropped, unfinished, offered)

    busy_by_country: Dict[str, float] = {}
    for i, b in enumerate(busy_sec):
        g = scn.st_country[i]
        busy_by_country[g] = busy_by_country.get(g, 0.0) + b
    open_sec = scn.open_seconds_in_span(start_hour, cfg.horizon_hours)
    util_country = {g: busy_by_country.get(g, 0.0) / sec
                    for g, sec in open_sec.items() if sec > 0}
    tot_open = sum(open_sec.values())
    failed_attempts = sum(fail.values())
    outcomes, per_op = _operator_outcomes(
        n_ops, first_arr, first_done, first_att, deliv_n, sess_unf, pending, last_cause,
        tuple(causes) + ("none",))
    res = {
        "operator_outcomes": outcomes,
        "_per_operator": per_op,      # raw lists for pooling in sweeps; not written to JSON
        "country": scn.country,
        "start_hour_utc": start_hour,
        "seed": seed,
        "operators": n_ops,
        "offered": offered,
        "delivered": delivered,
        "dropped": dropped,
        "unfinished_at_end": unfinished,
        "delivered_by_hour_since_start": by_hour,
        "delivered_by_hour_utc": {str((start_hour + i) % 24): v for i, v in enumerate(by_hour)},
        "delivered_by_gateway_country": dict(sorted(by_country.items(), key=lambda kv: -kv[1])),
        "delivered_by_band": dict(sorted(by_band.items(), key=lambda kv: -kv[1])),
        "attempts": attempts_total,
        "sessions_started": sessions,
        "failed_attempts_by_cause": fail,
        "failed_attempt_share_by_cause": {c: (fail[c] / failed_attempts if failed_attempts else 0.0)
                                          for c in causes},
        "dropped_messages_by_last_cause": dropped_last,
        "dropped_share_out_of_attempts": (dropped / offered) if offered else 0.0,
        "gateway_utilisation_by_country": dict(sorted(util_country.items(), key=lambda kv: -kv[1])),
        "gateway_utilisation_overall": (sum(busy_sec) / tot_open) if tot_open else 0.0,
        "busiest_station_busy_share_of_24h": (max(busy_sec) / horizon) if busy_sec else 0.0,
        "stations_used": sum(1 for b in busy_sec if b > 0),
        "_sessions": sess_log,         # raw (bytes, seconds) pairs; not written to JSON
    }
    if extra:
        res.update(extra)
    return res
