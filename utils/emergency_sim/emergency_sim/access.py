"""How a client finds a gateway: the two access modes next to the "oracle".

`Config.access_mode`:

* "oracle" (default): `sim.run` / `interference.run_interference` as they always
  were.  The client implicitly knows the path quality and every live gateway is
  usable.  Reference and upper bound.  This module is not touched.
* "legacy": a Winlink user of today.  The client works from ITS copy of the
  gateway list (`list_age`), ranks the listed gateways by what a user can know
  (a band it judges open, then distance), not by the true SNR, does not know who
  is busy unless it hears the gateway, and calls: a call to a gateway that is down
  or does not hear it costs `attempt_seconds`.
* "calling": proposal 40 (docs/improvements/40-coordinated-access.md), first
  version, hypothetical (every live gateway has the protocol): a calling frequency
  per band and region, a knock, answers timed by how well each gateway heard it,
  the first answer wins, both move to the gateway's working frequency.

Both new modes run on one engine (this file) with the interference hypothesis
optional, written after `interference.run_interference` (same sessions, same
call collisions, same busy detection) so that with `interference` on the sessions
on working frequencies interact exactly as in the oracle.  Knocks and answers live
on the calling frequency only and never enter that machinery.

Random streams (all derived from the seed, so a run does not depend on `--jobs`):
`random.Random(seed)` gateway choice, link draws, back-off; `np.random.default_rng(seed)`
the arrivals (the same as every other mode, so the operators' messages are the
same in the three modes); `Random("interference-<seed>")` as in the oracle;
`default_rng([seed, 17])` distance noise and knock levels; `default_rng([seed, 5])`
which gateways hear each other; `Random("lists-<seed>")` the down and missing
stations, which depends on nothing else, so the same seed gives the same sets in
every mode.
"""
from __future__ import annotations

import hashlib
import heapq
import math
import random
from collections import deque
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np

from . import sim
from .geo import COUNTRY_LATLON, haversine_km
from .interference import INTERF_CAUSES, capture_succeeds
from .iso_map import CONTINENT
from .scenario import connect_probability

LEGACY_CAUSES = sim.CAUSES + ("gateway_down", "not_heard")
CALLING_CAUSES = sim.CAUSES + ("not_heard", "collision", "no_answer")
GUARD = 0.7        # between a frame and its answer: utils/access_pool_sim.py GUARD (arq_protocol.h turn guard)
GRANT_SLACK = 1.0  # a gateway whose answer was not taken waits this long after it (access_pool_sim.py)
NO_LEVEL = -300.0  # level of a transmission that nobody can hear


def access_causes(cfg) -> Tuple[str, ...]:
    if cfg.access_mode == "legacy":
        return LEGACY_CAUSES + (INTERF_CAUSES if cfg.interference else ())
    return CALLING_CAUSES + (("interference",) if cfg.interference else ())


def ctl_seconds(snr: float) -> float:
    """A 14-byte control frame: the short one on a good path, else DATAC16
    (utils/access_pool_sim.py ctl_s)."""
    return 1.86 if snr >= 3 else 3.74


# ---- down and missing stations -------------------------------------------------------
def draw_lists(n_stations: int, cfg, seed: int) -> Tuple[np.ndarray, np.ndarray]:
    """(down, missing) boolean arrays over the stations of the scenario.

    `down`: live stations removed from service while they stay in the client's list
    (they never answer).  `missing`: live stations absent from the client's list (they
    serve nobody in legacy, they do serve in calling).  Disjoint.  Drawn from a stream
    that depends only on the seed and the fractions, so every access mode of a run with
    the same seed and list age gets the same sets."""
    fd, fm = cfg.list_fractions()
    r = random.Random(f"lists-{seed}")
    idx = list(range(n_stations))
    nd = int(round(fd * n_stations))
    down_idx = r.sample(idx, nd) if nd else []
    dset = set(down_idx)
    rest = [i for i in idx if i not in dset]
    nm = min(int(round(fm * n_stations)), len(rest))
    miss_idx = r.sample(rest, nm) if nm else []
    down = np.zeros(n_stations, dtype=bool)
    missing = np.zeros(n_stations, dtype=bool)
    down[down_idx] = True
    missing[miss_idx] = True
    return down, missing


def list_digest(down: np.ndarray, missing: np.ndarray) -> str:
    h = hashlib.sha1()
    h.update(np.flatnonzero(down).tobytes())
    h.update(b"|")
    h.update(np.flatnonzero(missing).tobytes())
    return h.hexdigest()[:12]


# ---- what does not change between seeds -------------------------------------------------
class AccessPlan:
    """Per scenario: which stations are open on which band at which hour, their link, the
    distance from the client, the bands a client may judge open."""

    def __init__(self, scn):
        cfg = scn.cfg
        self.n = n = scn.n_stations
        self.country = scn.st_country
        self.region = np.array(["ALL" if cfg.region == "all" else CONTINENT.get(c, "??")
                                for c in scn.st_country], dtype=object)
        lat = np.array(scn.st_lat, dtype=float)
        lon = np.array(scn.st_lon, dtype=float)
        self.dist = np.zeros(n)
        have = ~np.isnan(lat)
        if have.any():
            org = cfg.origin_lat_lon or COUNTRY_LATLON.get(scn.country)
            if org is None:
                if cfg.access_mode == "legacy":
                    raise ValueError(f"access_mode legacy ranks gateways by distance and has no "
                                     f"position for {scn.country}: set origin_lat_lon [lat, lon]")
            else:
                self.dist[have] = haversine_km(org[0], org[1], lat[have], lon[have])
        thr = scn.threshold
        bands = sorted({b for i in range(n) for b in scn.st_open[i]})
        self.bands = bands
        # (hour, band) -> arrays over the stations listed open then
        self.open: List[Dict[str, dict]] = []
        self.true_open_bands: List[List[str]] = []
        self.listed_bands: List[List[str]] = []
        for h in range(24):
            per_band, true_open, listed = {}, [], []
            for b in bands:
                ids = [i for i in range(n) if scn.st_open[i].get(b, [False] * 24)[h]]
                if not ids:
                    continue
                med = np.full(len(ids), np.nan)
                std = np.zeros(len(ids))
                rel = np.ones(len(ids))
                is_open = False
                for k, i in enumerate(ids):
                    lk = scn.link(scn.st_country[i], b, h)
                    if lk is not None:
                        med[k], std[k], rel[k] = lk.median_3k, lk.std, lk.reliability
                        if connect_probability(lk, thr, cfg.use_reliability) >= cfg.band_open_p:
                            is_open = True
                per_band[b] = dict(ids=np.array(ids, dtype=np.int64), med=med, std=std, rel=rel,
                                   reg=self.region[ids])
                listed.append(b)
                if is_open:
                    true_open.append(b)
            self.open.append(per_band)
            self.true_open_bands.append(true_open)
            self.listed_bands.append(listed)
        self._cand: Dict[tuple, dict] = {}
        self._rw: Dict[tuple, list] = {}
        self._gg: Dict[tuple, np.ndarray] = {}
        self._gg_cells = None
        self._scn = scn
        cs = sorted(set(scn.st_country))
        self._cidx = {c: k for k, c in enumerate(cs)}
        self._countries = cs
        self._ci = np.array([self._cidx[c] for c in scn.st_country], dtype=np.int64)

    def gateways_hear(self, h: int, band: str) -> np.ndarray:
        """n x n booleans: [i, j] is True when gateway j hears gateway i's transmission on
        `band` at hour `h`, from the matrix cell between their countries (either
        direction, same power offset as every link, median at or above the connect
        threshold).  No cell, not heard."""
        key = (h, band)
        m = self._gg.get(key)
        if m is None:
            scn = self._scn
            if self._gg_cells is None:
                mat = scn._data.matrix
                mat = mat[(mat["spot_count"] >= scn.cfg.min_spots)
                          & mat["tx_country_iso3"].isin(self._countries)
                          & mat["rx_country_iso3"].isin(self._countries)]
                shift = scn.cfg.power_offset_db + scn.cfg.snr_2500_to_3000_db
                cells = {}
                for tx, rx, hr, b, med in zip(mat["tx_country_iso3"], mat["rx_country_iso3"],
                                              mat["hour_utc"], mat["band"], mat["median_snr_db"]):
                    cells[(tx, rx, int(hr), b)] = float(med) + shift
                self._gg_cells = cells
            nc = len(self._countries)
            cm = np.zeros((nc, nc), dtype=bool)
            for a, ca in enumerate(self._countries):
                for b2, cb in enumerate(self._countries):
                    v = self._gg_cells.get((ca, cb, h, band))
                    w = self._gg_cells.get((cb, ca, h, band))
                    best = max([x for x in (v, w) if x is not None], default=None)
                    cm[a, b2] = best is not None and best >= scn.threshold
            m = cm[self._ci[:, None], self._ci[None, :]]
            np.fill_diagonal(m, False)
            self._gg[key] = m
        return m

    def candidates(self, h: int, region: str, band: str) -> dict:
        """Stations of `region` listening on `band` at hour `h`: `n_listen` of them in all,
        and the ones with a matrix cell (ids, median, std, reliability)."""
        key = (h, region, band)
        c = self._cand.get(key)
        if c is None:
            d = self.open[h].get(band)
            if d is None:
                c = dict(n_listen=0, ids=np.zeros(0, dtype=np.int64), med=np.zeros(0), std=np.zeros(0),
                         rel=np.zeros(0))
            else:
                m = (d["reg"] == region) if region != "ALL" else np.ones(len(d["ids"]), dtype=bool)
                has = m & ~np.isnan(d["med"])
                c = dict(n_listen=int(m.sum()), ids=d["ids"][has], med=d["med"][has], std=d["std"][has],
                         rel=d["rel"][has])
            self._cand[key] = c
        return c

    def region_weights(self, h: int, band: str) -> List[Tuple[str, int]]:
        """(region, number of stations listed open on `band` at hour `h`), regions sorted."""
        key = (h, band)
        w = self._rw.get(key)
        if w is None:
            d = self.open[h].get(band)
            cnt: Dict[str, int] = {}
            if d is not None:
                for r in d["reg"]:
                    cnt[r] = cnt.get(r, 0) + 1
            w = sorted(cnt.items())
            self._rw[key] = w
        return w


def access_plan(scn) -> AccessPlan:
    p = getattr(scn, "_access_plan", None)
    if p is None:
        p = scn._access_plan = AccessPlan(scn)
    return p


class _Tx:
    """A transmission on a working frequency: a call (legacy) or a session."""
    __slots__ = ("id", "op", "kind", "s", "band", "hour", "freq", "start", "end", "own",
                 "levels", "ok", "n", "call_start", "nbytes", "was_first", "att", "prog",
                 "last_t", "rate", "stall", "ver", "disturbed", "arrs", "ret")


class _Knock:
    __slots__ = ("op", "start", "end", "hour", "reg", "band", "key", "ids", "lv", "full")


def run_access(scn, start_hour: int, seed: int, arrivals: Optional[Sequence] = None) -> dict:
    """The event simulation of access_mode "legacy" or "calling".  Same inputs and
    result as `sim.run`, plus the `access` block and the new failure causes."""
    cfg = scn.cfg
    mode = cfg.access_mode
    legacy = mode == "legacy"
    itf = cfg.interference
    rates = scn.rates
    plan = access_plan(scn)
    rng = random.Random(seed)
    irng = random.Random(f"interference-{seed}")
    nrng = np.random.default_rng([seed, 17])
    nprng = np.random.default_rng(seed)
    horizon = cfg.horizon_hours * 3600.0
    n_ops = scn.n_operators
    n_st = scn.n_stations
    thr = scn.threshold
    floor = cfg.sinr_floor_db if cfg.sinr_floor_db is not None else thr
    bw = cfg.channel_bandwidth_hz
    att_s = cfg.attempt_seconds
    msg_bytes = cfg.message_bytes
    cap_msgs = cfg.max_messages_per_session
    causes = access_causes(cfg)
    ret_s = cfg.move_seconds if not legacy else 0.0     # the gateway's way back to the calling frequency
    backoff_mean = (cfg.knock_backoff_seconds if (not legacy and cfg.knock_backoff_seconds)
                    else cfg.backoff_mean_seconds)

    if arrivals is None:
        a_ops, a_t = sim.draw_arrivals(scn, start_hour, nprng)
    else:
        a_ops, a_t = arrivals
    a_ops = [int(x) for x in a_ops]
    a_t = [float(x) for x in a_t]
    offered = len(a_ops)

    down, missing = draw_lists(n_st, cfg, seed)
    listed = ~missing
    digest = list_digest(down, missing)

    # a synthetic reach table (calibration): PM[op, s] = static SNR or NaN
    PM = None
    if cfg.reach_probability is not None:
        PM = getattr(scn, "pair_override", None)
        if PM is None:
            PM = _draw_reach(cfg, n_ops, n_st, seed)

    G = None
    if not legacy and cfg.p_gateways_hear is not None:
        g_rng = np.random.default_rng([seed, 5])
        m = g_rng.random((n_st, n_st)) < cfg.p_gateways_hear
        G = np.triu(m, 1)
        G = G | G.T

    pending = [0] * n_ops
    state = [0] * n_ops          # 0 idle, 1 trying (a call or an exchange may be on the air), 2 in a session
    attempts = [0] * n_ops
    arr_q = [deque() for _ in range(n_ops)]
    committed = np.zeros(n_st)              # a gateway is spoken for until this time
    insess = np.zeros(n_st, dtype=bool)
    sess_at: list = [None] * n_st
    busy_sec = [0.0] * n_st
    first_arr = [-1.0] * n_ops
    first_q = [False] * n_ops
    first_done = [-1.0] * n_ops
    first_att = [0] * n_ops
    deliv_n = [0] * n_ops
    sess_unf = [False] * n_ops
    last_cause: list = [None] * n_ops
    # the operator's first message: cause of its first failed attempt and (legacy) the gateway
    # it called first, to tell whether it got out where it first called or after moving on
    first_try_cause: list = [None] * n_ops
    first_try_ok = [False] * n_ops
    first_station = [-1] * n_ops
    jump = dict(same=0, other=0)

    fail = {c: 0 for c in causes}
    dropped_last = {c: 0 for c in causes}
    wasted = {c: 0.0 for c in causes}       # operator seconds lost to failed attempts, by cause
    st = dict(attempts=0, delivered=0, dropped=0, unfinished_sessions=0, sessions=0,
              calls=0, backed_off=0, collisions=0, disturbed=0, aborted=0, seq=0, txid=0,
              knocks=0, knocks_deferred=0, knocks_answered=0, knocks_double=0, knocks_with_answers=0, answers=0,
              answer_collisions=0, air_wasted=0.0, busy_noticed=0, busy_called=0, no_link_calls=0)
    sess_log: list = []
    msg_delays: list = []
    by_hour = [0] * cfg.horizon_hours
    by_country: Dict[str, int] = {}
    by_band: Dict[str, int] = {}
    heap: list = []
    # calling channels: key (region, band) -> transmissions on air or about to be
    chan_air: Dict[tuple, list] = {}
    chan_all: Dict[tuple, list] = {}
    chan_knocks: Dict[tuple, list] = {}
    # interference machinery (working frequencies)
    active: Dict[int, Dict[int, _Tx]] = {}
    recent: deque = deque()

    def push(t, kind, op, payload):
        st["seq"] += 1
        heapq.heappush(heap, (t, st["seq"], kind, op, payload))

    # ---- the set of transmissions on working frequencies (interference) ------------------
    def add_active(x):
        active.setdefault(int(x.freq // bw), {})[x.id] = x

    def del_active(x):
        del active[int(x.freq // bw)][x.id]

    def near(freq):
        b = int(freq // bw)
        out = []
        for k in (b - 1, b, b + 1):
            d = active.get(k)
            if d:
                out.extend(x for x in d.values() if abs(x.freq - freq) < bw)
        return out

    def level_at(x, s):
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

    def update(sess, t):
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
        for y in near(x.freq):
            if y.kind == "sess" and y is not x and level_at(x, y.s) is not None:
                update(y, t)

    def close_session(sess, t):
        del_active(sess)
        sess_at[sess.s] = None
        insess[sess.s] = False
        committed[sess.s] = t + sess.ret
        busy_sec[sess.s] += min(t + sess.ret, horizon) - sess.call_start
        st["disturbed"] += sess.disturbed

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

    # ---- links ---------------------------------------------------------------------
    def link_of(op, s, band, hour):
        """(median SNR3k, std, reliability) of the link of operator `op` to station `s`, or None."""
        if PM is not None:
            v = PM[op, s]
            return None if math.isnan(v) else (float(v), 0.0, 1.0)
        lk = scn.links.get((scn.st_country[s], band, hour))
        return None if lk is None else (lk.median_3k, lk.std, lk.reliability)

    def channel_freq(s, band, hour):
        chans = [f for f, hrs in scn.st_chan[s].get(band, ()) if hrs[hour]]
        if not chans:
            chans = [f for f, _ in scn.st_chan[s].get(band, ())]
        if not chans:
            raise ValueError(f"station {scn.st_ssid[s]} has no frequency_hz on {band}: "
                             f"the interference hypothesis needs it")
        return chans[0] if len(chans) == 1 else irng.choice(chans)

    # ---- attempts --------------------------------------------------------------------
    def fail_attempt(op, t_now, extra, cause, lost):
        if first_q[op] and first_try_cause[op] is None and not first_try_ok[op]:
            first_try_cause[op] = cause
        fail[cause] += 1
        wasted[cause] += lost
        last_cause[op] = cause
        attempts[op] += 1
        if attempts[op] >= cfg.max_attempts:
            first_q[op] = False
            st["dropped"] += pending[op]
            dropped_last[cause] += pending[op]
            pending[op] = 0
            arr_q[op].clear()
            state[op] = 0
        else:
            nxt = t_now + extra + rng.expovariate(1.0 / backoff_mean)
            if nxt < horizon:
                push(nxt, 0, op, None)

    def begin_session(op, s, band, hour, freq, own, t, call_start, n=None):
        """The session starts at t (the call, or the exchange and the move, is over)."""
        if n is None:
            n = pending[op] if cap_msgs is None else min(pending[op], cap_msgs)
        arrs = [arr_q[op].popleft() for _ in range(n)]
        pending[op] -= n
        was_first = first_q[op]
        first_q[op] = False
        state[op] = 2
        st["sessions"] += 1
        att = attempts[op] + 1
        nbytes = n * msg_bytes
        if not itf:
            T = rates.session_seconds(own, nbytes, cfg.rate_model, cfg.rate_interp)
            end = t + T
            committed[s] = end + ret_s
            busy_sec[s] += min(end + ret_s, horizon) - call_start
            if end <= horizon:
                push(end, 1, op, (n, s, band, was_first, att, T, arrs))
            else:
                st["unfinished_sessions"] += n
                sess_unf[op] = True
            return
        sess = _Tx()
        st["txid"] += 1
        sess.id, sess.op, sess.kind, sess.s = st["txid"], op, "sess", s
        sess.band, sess.hour, sess.freq = band, hour, freq
        sess.start, sess.end, sess.own, sess.levels, sess.ok = t, None, own, {}, True
        sess.n, sess.call_start, sess.nbytes = n, call_start, nbytes
        sess.was_first, sess.att, sess.arrs, sess.ret = was_first, att, arrs, ret_s
        sess.prog, sess.last_t, sess.rate, sess.stall, sess.ver, sess.disturbed = 0.0, t, 0.0, None, 0, False
        sess_at[s] = sess
        insess[s] = True
        add_active(sess)
        update(sess, t)
        if not legacy:
            refresh(sess, t)

    def deliver(op, s, band, n, was_first, att, T, arrs, t):
        sess_log.append((n * msg_bytes, T))
        deliv_n[op] += n
        if was_first:
            if legacy and first_station[op] >= 0:
                jump["same" if s == first_station[op] else "other"] += 1
            if first_try_cause[op] is None:
                first_try_ok[op] = True
            first_done[op] = t
            first_att[op] = att
        st["delivered"] += n
        msg_delays.extend(t - a for a in arrs)
        by_hour[min(int(t // 3600), cfg.horizon_hours - 1)] += n
        g = scn.st_country[s]
        by_country[g] = by_country.get(g, 0) + n
        by_band[band] = by_band.get(band, 0) + n
        if pending[op] > 0:
            state[op] = 1
            attempts[op] = 0
            push(t, 0, op, None)
        else:
            state[op] = 0

    # ---- legacy: the client's choice --------------------------------------------------
    listed_cache: Dict[tuple, np.ndarray] = {}

    def listed_open(h, band):
        k = (h, band)
        a = listed_cache.get(k)
        if a is None:
            d = plan.open[h].get(band)
            a = np.zeros(0, dtype=np.int64) if d is None else d["ids"][listed[d["ids"]]]
            listed_cache[k] = a
        return a

    listed_bands_cache: Dict[int, List[str]] = {}

    def listed_bands(h):
        v = listed_bands_cache.get(h)
        if v is None:
            v = [b for b in plan.listed_bands[h] if len(listed_open(h, b))]
            listed_bands_cache[h] = v
        return v

    def legacy_pick(op, h):
        """(station, band) the client calls: a band it judges open, then the listed
        station closest to it (with noise), not the best link."""
        lb = listed_bands(h)
        if not lb:
            return None
        truly = plan.true_open_bands[h]
        if truly and rng.random() < cfg.p_band_knowledge:
            band = truly[rng.randrange(len(truly))]
        else:
            band = lb[rng.randrange(len(lb))]
        ids = listed_open(h, band)
        if cfg.known_reach and len(ids):
            if PM is not None:
                ids = ids[~np.isnan(PM[op, ids])]
            else:
                d = plan.open[h][band]
                ids = ids[np.isin(ids, d["ids"][~np.isnan(d["med"])])]
        if len(ids) == 0:
            return None
        if len(ids) == 1:
            return int(ids[0]), band
        d = (plan.dist[ids] + 100.0) * np.exp(cfg.distance_noise_sigma * nrng.standard_normal(len(ids)))
        return int(ids[int(np.argmin(d))]), band

    # ---- calling: the knock -----------------------------------------------------------
    def pick_channel(h):
        lb = plan.listed_bands[h]
        if not lb:
            return None
        truly = plan.true_open_bands[h]
        if truly and rng.random() < cfg.p_band_knowledge:
            band = truly[rng.randrange(len(truly))]
        else:
            band = lb[rng.randrange(len(lb))]
        if cfg.region == "all":
            return ("ALL", band)
        w = plan.region_weights(h, band)
        tot = sum(c for _, c in w)
        r = rng.random() * tot
        acc = 0
        for reg, c in w:
            acc += c
            if r < acc:
                return (reg, band)
        return (w[-1][0], band)

    def on_air(key, t):
        """End of the latest transmission on the calling channel on the air at t, or 0."""
        lst = chan_air.get(key)
        if not lst:
            return 0.0
        lst[:] = [x for x in lst if x[1] > t - 1.0]
        e = 0.0
        for a, b in lst:
            if a <= t < b and b > e:
                e = b
        return e

    def air_add(key, a, b):
        chan_air.setdefault(key, []).append((a, b))
        chan_all.setdefault(key, []).append((a, b))

    def start_knock(op, t, h, key):
        reg, band = key
        K = _Knock()
        K.op, K.start, K.end, K.hour, K.reg, K.band, K.key = op, t, t + cfg.knock_seconds, h, reg, band, key
        c = plan.candidates(h, reg, band)
        ids = c["ids"]
        if len(ids) == 0:
            K.ids, K.lv, K.full = ids, np.zeros(0), None
        else:
            if PM is not None:
                lv = PM[op, ids].astype(float)
            else:
                lv = c["med"] + c["std"] * nrng.standard_normal(len(ids))
            K.ids, K.lv = ids, lv
            full = np.full(n_st, np.nan)
            full[ids] = lv
            K.full = full
        air_add(key, K.start, K.end)
        kl = chan_knocks.setdefault(key, [])
        kl[:] = [x for x in kl if x.end > t - 30.0]
        kl.append(K)
        st["knocks"] += 1
        push(K.end, 6, op, K)

    def resolve_knock(K, t):
        """The knock has been sent.  Decide who hears it, who answers, whom the client takes."""
        op, key, h, band = K.op, K.key, K.hour, K.band
        c = plan.candidates(h, K.reg, band)
        timeout_at = t + cfg.knock_timeout_seconds
        lost = cfg.knock_seconds + cfg.knock_timeout_seconds

        def fail_knock(cause):
            push(timeout_at, 8, op, (cause, lost))

        if c["n_listen"] == 0:
            return fail_knock("no_station_open")
        if len(K.ids) == 0:
            return fail_knock("not_heard")
        ids, lv = K.ids, K.lv
        k = len(ids)
        with np.errstate(invalid="ignore", divide="ignore"):
            hears = lv >= thr
            if cfg.use_reliability:
                hears &= nrng.random(k) <= c["rel"]
            ipow = np.zeros(k)
            for X in chan_knocks.get(key, ()):
                if X is not K and X.start < K.end and X.end > K.start and X.full is not None:
                    lx = X.full[ids]
                    ipow += np.where(np.isnan(lx), 0.0, 10.0 ** (lx / 10.0))
            ok_cap = (ipow == 0) | (lv - 10.0 * np.log10(np.where(ipow > 0, ipow, 1.0)) > cfg.capture_db)
        bg = nrng.random(k) < cfg.background_load
        away = insess[ids] | (committed[ids] > t) | bg
        pre = hears & ~down[ids]
        alive = pre & ~away
        answerable = alive & ok_cap
        if not answerable.any():
            if not hears.any():
                return fail_knock("not_heard")
            if (pre & ok_cap).any():
                return fail_knock("busy")            # decoded, but every gateway that did is away
            if (pre & ~ok_cap).any():
                return fail_knock("collision")       # no gateway decoded it: another knock covered it
            return fail_knock("no_answer")           # only gateways that are down heard it
        ia = np.flatnonzero(answerable)
        lvA = lv[ia]
        idsA = ids[ia]
        delay = (cfg.answer_min_seconds + (cfg.answer_max_seconds - cfg.answer_min_seconds)
                 * np.clip((20.0 - lvA) / 32.0, 0.0, 1.0)
                 + cfg.answer_jitter_seconds * nrng.random(len(ia)))
        tA = t + delay
        first = int(np.argmin(tA))
        t1 = float(tA[first])
        if t1 > timeout_at:
            return fail_knock("no_answer")           # the first answer would come after the client gave up
        g1 = int(idsA[first])
        hear_g1 = (G if G is not None else plan.gateways_hear(h, band))[g1, idsA]
        stand = (tA > t1 + cfg.answer_sense_seconds) & hear_g1
        late = tA > timeout_at
        answers = ~stand & ~late
        answers[first] = True
        # a gateway that stands down is free again once it has heard the first answer begin
        for gi in idsA[stand | (late & ~answers)]:
            committed[gi] = max(committed[gi], t1 + cfg.answer_sense_seconds)
        ja = np.flatnonzero(answers)
        s_i = tA[ja]
        l_i = lvA[ja]
        c_i = np.where(l_i >= 3, 1.86, 3.74)
        e_i = s_i + c_i
        m = len(ja)
        for j in range(m):
            air_add(key, float(s_i[j]), float(e_i[j]))
        st["answers"] += m
        st["knocks_with_answers"] += 1
        if m >= 2:
            st["knocks_double"] += 1
        # which answer does the client decode?  The first that is not covered by another
        # answer on the air at the same time (capture), in order of start.
        order = np.argsort(s_i, kind="stable")
        pw = 10.0 ** (l_i / 10.0)
        chosen = -1
        for j in order:
            ov = (s_i < e_i[j]) & (s_i[j] < e_i)
            ov[j] = False
            ip = float(pw[ov].sum())
            if ip == 0 or l_i[j] - 10.0 * math.log10(ip) > cfg.capture_db:
                chosen = int(j)
                break
        for j in range(m):
            gj = int(idsA[ja[j]])
            committed[gj] = max(committed[gj], float(e_i[j]) + GUARD + float(c_i[j]) + GRANT_SLACK)
        if chosen < 0:
            st["answer_collisions"] += 1
            return fail_knock("no_answer")           # every answer was covered by another
        st["air_wasted"] += float(c_i.sum() - c_i[chosen])        # answers the client did not take
        gj = int(idsA[ja[chosen]])
        own = float(l_i[chosen])
        call_s = ctl_seconds(own)
        call_at = float(e_i[chosen]) + GUARD
        air_add(key, call_at, call_at + call_s)
        ts = call_at + call_s + cfg.move_seconds
        committed[gj] = ts + 1.0
        st["knocks_answered"] += 1
        push(ts, 7, op, (gj, band, h, own, float(s_i[chosen])))

    # ---- the loop ---------------------------------------------------------------------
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
            arr_q[op].append(t)
            if first_arr[op] < 0:
                first_arr[op] = t
                first_q[op] = True
            if state[op] == 0:
                state[op] = 1
                attempts[op] = 0
                push(t, 0, op, None)
            continue

        if kind == 1:                       # a session ends (no interference)
            n, s, band, was_first, att, T, arrs = payload
            deliver(op, s, band, n, was_first, att, T, arrs, t)
            continue

        if kind == 4 or kind == 5:          # a session ends / is aborted (interference)
            sess, ver = payload
            if ver != sess.ver or sess_at[sess.s] is not sess:
                continue
            close_session(sess, t)
            if kind == 4:
                deliver(op, sess.s, sess.band, sess.n, sess.was_first, sess.att, t - sess.start,
                        sess.arrs, t)
            else:
                st["aborted"] += 1
                pending[op] += sess.n
                arr_q[op].extendleft(reversed(sess.arrs))
                if sess.was_first:
                    first_q[op] = True
                state[op] = 1
                fail_attempt(op, t, 0.0, "interference", t - sess.start)
            refresh(sess, t)
            continue

        if kind == 3:                       # a call ends (legacy with interference)
            c = payload
            del_active(c)
            recent.append(c)
            while recent and recent[0].end <= t - att_s:
                recent.popleft()
            if not c.ok:
                refresh(c, t)
                continue
            if call_collides(c):
                st["collisions"] += 1
                st["air_wasted"] += att_s
                fail_attempt(op, t, 0.0, "collision", att_s)
                refresh(c, t)
            elif sess_at[c.s] is not None:
                st["air_wasted"] += att_s
                fail_attempt(op, t, 0.0, "busy", att_s)
                refresh(c, t)
            else:
                begin_session(op, c.s, c.band, c.hour, c.freq, c.own, t, c.start, n=c.n)
            continue

        if kind == 6:                       # a knock ends
            resolve_knock(payload, t)
            continue

        if kind == 7:                       # the exchange and the move are over: the session starts
            g, band, h, own, t_ans = payload
            freq = channel_freq(g, band, h) if itf else None
            begin_session(op, g, band, h, freq, own, t, t_ans)
            continue

        if kind == 8:                       # a knock got no answer
            cause, lost = payload
            if cause != "no_station_open":
                st["air_wasted"] += cfg.knock_seconds
            fail_attempt(op, t, 0.0, cause, lost)
            continue

        # kind == 0: an attempt starts at t
        hour = (start_hour + int(t // 3600)) % 24
        if not legacy:
            key = pick_channel(hour)
            if key is None:
                st["attempts"] += 1
                fail_attempt(op, t, att_s, "no_station_open", att_s)
                continue
            e = on_air(key, t)
            if e > t and rng.random() < cfg.p_clients_hear:
                st["knocks_deferred"] += 1           # it hears the channel in use and waits
                push(e + 0.2 + 1.3 * rng.random(), 0, op, None)
                continue
            st["attempts"] += 1
            start_knock(op, t, hour, key)
            continue

        st["attempts"] += 1
        n = pending[op]
        picked = legacy_pick(op, hour)
        if picked is None:
            fail_attempt(op, t, att_s, "no_station_open", att_s)
            continue
        s, band = picked
        if first_q[op] and first_station[op] < 0:
            first_station[op] = s
        freq = None
        if itf:
            freq = channel_freq(s, band, hour)
            if near(freq) and (cfg.p_detect_busy >= 1.0
                               or (cfg.p_detect_busy > 0 and irng.random() < cfg.p_detect_busy)):
                st["backed_off"] += 1
                fail_attempt(op, t, att_s, "channel_busy_heard", att_s)
                continue
        cause = None
        own = NO_LEVEL
        if down[s]:
            cause = "gateway_down"               # listed, called, never answers
        else:
            lk = link_of(op, s, band, hour)
            if lk is None:
                cause = "not_heard"              # no matrix cell: the model has no path there
                st["no_link_calls"] += 1
            else:
                bg = rng.random() < cfg.background_load
                ours = (sess_at[s] is not None) if itf else (committed[s] > t)
                if ours or bg:
                    # a busy gateway is noticed only if the client hears it: with the
                    # hypothesis on, our own sessions through its busy detection (above);
                    # the background load is not a transmission, so p_hear_busy
                    if (not (itf and ours)) and rng.random() < cfg.p_hear_busy:
                        st["busy_noticed"] += 1
                        fail_attempt(op, t, cfg.busy_notice_seconds, "busy", cfg.busy_notice_seconds)
                        continue
                    st["busy_called"] += 1
                    cause = "busy"
                else:
                    own = rng.gauss(lk[0], lk[1]) if lk[1] > 0 else lk[0]
                    if own < thr or (cfg.use_reliability and rng.random() > lk[2]):
                        cause = "propagation"
        if itf:
            c = _Tx()
            st["txid"] += 1
            c.id, c.op, c.kind, c.s, c.band, c.hour, c.freq = st["txid"], op, "call", s, band, hour, freq
            c.start, c.end, c.own, c.levels, c.ok, c.n = t, t + att_s, own, {}, cause is None, n
            st["calls"] += 1
            add_active(c)
            push(c.end, 3, op, c)
            refresh(c, t)
            if cause is not None:
                st["air_wasted"] += att_s
                fail_attempt(op, t, att_s, cause, att_s)
        else:
            st["calls"] += 1
            if cause is not None:
                st["air_wasted"] += att_s
                fail_attempt(op, t, att_s, cause, att_s)
            else:
                begin_session(op, s, band, hour, None, own, t + att_s, t, n=n)

    for sess in [x for x in sess_at if x is not None]:     # still in progress at the end
        st["unfinished_sessions"] += sess.n
        sess_unf[sess.op] = True
        busy_sec[sess.s] += horizon - sess.call_start
        st["disturbed"] += sess.disturbed

    ax = {
        "mode": mode,
        "list_age": cfg.list_age,
        "list_fractions_down_missing": list(cfg.list_fractions()),
        "stations_down": int(down.sum()),
        "stations_missing_from_list": int(missing.sum()),
        "stations_total": n_st,
        "list_digest": digest,
        "wasted_client_seconds_by_cause": {c: round(v, 3) for c, v in wasted.items()},
        "calls_or_knocks_sent": st["calls"] if legacy else st["knocks"],
        # transmitted time that carried no session: failed calls (legacy), failed knocks and
        # answers the client did not take (calling); noticed-busy and unheard-channel attempts transmit nothing
        "wasted_airtime_seconds": round(st["air_wasted"], 3),
    }
    if legacy:
        ax.update({
            "busy_noticed_not_called": st["busy_noticed"],
            "busy_called_anyway": st["busy_called"],
            "calls_to_stations_without_path_data": st["no_link_calls"],
        })
    else:
        occ = {}
        for key, iv in chan_all.items():
            iv = sorted(iv)
            tot, cur_a, cur_b = 0.0, None, None
            for a, b in iv:
                a, b = min(a, horizon), min(b, horizon)
                if cur_b is None or a > cur_b:
                    if cur_b is not None:
                        tot += cur_b - cur_a
                    cur_a, cur_b = a, b
                else:
                    cur_b = max(cur_b, b)
            if cur_b is not None:
                tot += cur_b - cur_a
            occ[key] = tot / horizon
        ax.update({
            "knocks_deferred_channel_heard_busy": st["knocks_deferred"],
            "knocks_answered": st["knocks_answered"],
            "knocks_with_at_least_one_answer": st["knocks_with_answers"],
            "answers_sent": st["answers"],
            "knocks_with_double_grant": st["knocks_double"],
            "double_grant_share_of_knocks_with_an_answer":
                (st["knocks_double"] / st["knocks_with_answers"]) if st["knocks_with_answers"] else 0.0,
            "answer_collisions_at_client": st["answer_collisions"],
            "calling_channels_used": len(occ),
            "calling_channel_occupancy_max": max(occ.values()) if occ else 0.0,
            "calling_channel_occupancy_mean": (sum(occ.values()) / len(occ)) if occ else 0.0,
        })
    fc: Dict[str, int] = {}
    for op in range(n_ops):
        if first_arr[op] >= 0:
            k = first_try_cause[op] or ("ok" if first_try_ok[op] else "not_tried")
            fc[k] = fc.get(k, 0) + 1
    ax["first_message_first_attempt"] = fc
    if legacy:
        ax["first_message_delivered_by_first_called_gateway"] = jump["same"]
        ax["first_message_delivered_by_another_gateway"] = jump["other"]
    extra = {"access": ax, "_message_delays": msg_delays}
    if itf:
        extra["interference"] = {
            "calls_transmitted": st["calls"],
            "calls_not_made_channel_busy_heard": st["backed_off"],
            "calls_failed_collision": st["collisions"],
            "sessions_with_interference": st["disturbed"],
            "sessions_aborted": st["aborted"],
        }
    return sim._result(scn, start_hour, seed, offered, pending, st["delivered"], st["dropped"],
                       st["unfinished_sessions"], by_hour, by_country, by_band, st["attempts"],
                       st["sessions"], fail, dropped_last, busy_sec, first_arr, first_done,
                       first_att, deliv_n, sess_unf, last_cause, sess_log, causes, extra)


def _draw_reach(cfg, n_ops: int, n_st: int, seed: int) -> np.ndarray:
    """Synthetic reach (calibration against access_pool_sim.py): each (client, gateway)
    pair is reachable with `reach_probability`, at an SNR from `reach_snr_mix`, fixed for
    the run; a client that reaches nobody reaches one gateway chosen at random."""
    r = random.Random(f"reach-{seed}")
    snrs = [float(s) for s, w in cfg.reach_snr_mix for _ in range(int(round(w * 100)))]
    pm = np.full((n_ops, n_st), np.nan)
    for op in range(n_ops):
        any_ = False
        for s in range(n_st):
            if r.random() < cfg.reach_probability:
                pm[op, s] = r.choice(snrs)
                any_ = True
        if not any_:
            pm[op, r.randrange(n_st)] = r.choice(snrs)
    return pm
