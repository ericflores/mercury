"""Text summaries and sweep statistics."""
from __future__ import annotations

from typing import Dict, List

import numpy as np

from .sim import CAUSES, END_STATES, LAST_CAUSES, WITHIN_HOURS


def pct(values: List[float], q: float) -> float:
    return float(np.percentile(np.asarray(values, dtype=float), q))


def dist(values: List[float]) -> dict:
    return {"median": pct(values, 50), "p10": pct(values, 10), "p90": pct(values, 90),
            "mean": float(np.mean(values)), "min": float(min(values)), "max": float(max(values))}


def _top(d: Dict[str, float], n: int = 6, fmt="{}") -> str:
    items = list(d.items())[:n]
    return ", ".join(f"{k} {fmt.format(v)}" for k, v in items) or "none"


def operator_summary(runs: List[dict]) -> dict:
    """Per-operator outcomes pooled over the runs (one run works too).  Shares
    are of the operators that had at least one message; the median and 90th
    percentile are over the operators whose first message got out, pooled over
    all runs.  `run_spread` is the 10th-90th percentile of the per-run share."""
    oc = [r["operator_outcomes"] for r in runs]
    tot = sum(o["operators_with_messages"] for o in oc)

    def share(k):
        return sum(k(o) for o in oc) / tot if tot else 0.0

    def spread(k):
        v = [k(o) / o["operators_with_messages"] for o in oc if o["operators_with_messages"]]
        return [pct(v, 10), pct(v, 90)] if len(v) > 1 else None

    last_causes = tuple(oc[0]["nothing_delivered_by_last_failure_cause"]) if oc else LAST_CAUSES
    att = [a for r in runs for a in r["_per_operator"]["attempts"]]
    wt = [w / 3600.0 for r in runs for w in r["_per_operator"]["wait_seconds"]]
    nd = share(lambda o: o["nothing_delivered"])

    def sub(name, keys):
        out = {}
        for k in keys:
            c = sum(o[name][k] for o in oc)
            out[k] = {"operators": c, "share_of_nothing_delivered":
                      (c / sum(o["nothing_delivered"] for o in oc)) if sum(o["nothing_delivered"] for o in oc) else 0.0,
                      "share_of_all_operators": c / tot if tot else 0.0}
        return out

    return {
        "trials": len(runs),
        "operators_with_messages_total": tot,
        "first_message_delivered_within_hours_share": {
            str(h): share(lambda o, h=h: o["first_message_delivered_within_hours"][str(h)])
            for h in WITHIN_HOURS},
        "first_message_delivered_within_hours_run_spread": {
            str(h): spread(lambda o, h=h: o["first_message_delivered_within_hours"][str(h)])
            for h in WITHIN_HOURS},
        "first_message_delivered_ever_share": share(lambda o: o["first_message_delivered_ever"]),
        "first_message_never_delivered_share": share(lambda o: o["first_message_never_delivered"]),
        "operators_delivered_first_message": len(att),
        "attempts_to_first_delivery": {"median": pct(att, 50), "p90": pct(att, 90)} if att else None,
        "wait_hours_first_attempt_to_first_delivery": {"median": pct(wt, 50), "p90": pct(wt, 90)} if wt else None,
        "nothing_delivered_share": nd,
        "nothing_delivered_by_end_state": sub("nothing_delivered_by_end_state", END_STATES),
        "nothing_delivered_by_last_failure_cause": sub("nothing_delivered_by_last_failure_cause", last_causes),
    }


def operator_text(o: dict, duration_hours: int = 24) -> str:
    L = ["  per operator (time from the operator's first attempt to the end of the session that "
         "delivers its first message):"]
    w = o["first_message_delivered_within_hours_share"]
    L.append("    first message out within " + ", ".join(
        f"{h} h {100 * w[str(h)]:.1f} %" for h in WITHIN_HOURS)
        + f"; ever {100 * o['first_message_delivered_ever_share']:.1f} %; never "
        f"{100 * o['first_message_never_delivered_share']:.1f} %"
        + (f" (windows longer than the {duration_hours} h run equal 'ever')"
           if duration_hours < max(WITHIN_HOURS) else ""))
    a, t = o["attempts_to_first_delivery"], o["wait_hours_first_attempt_to_first_delivery"]
    if a:
        L.append(f"    of the {o['operators_delivered_first_message']} operators who got one out: attempts "
                 f"median {a['median']:.0f}, 90th pct {a['p90']:.0f}; wait median {t['median']:.2f} h, "
                 f"90th pct {t['p90']:.2f} h")
    else:
        L.append("    no operator got a first message out")
    L.append(f"    nothing delivered: {100 * o['nothing_delivered_share']:.1f} % of operators")
    if o["nothing_delivered_share"] > 0:
        L.append("      by end state: " + ", ".join(
            f"{k} {100 * v['share_of_nothing_delivered']:.1f} %"
            for k, v in o["nothing_delivered_by_end_state"].items()))
        L.append("      by cause of the last failed attempt: " + ", ".join(
            f"{k} {100 * v['share_of_nothing_delivered']:.1f} %"
            for k, v in o["nothing_delivered_by_last_failure_cause"].items()))
    return "\n".join(L)


def run_text(r: dict, scn=None) -> str:
    L = []
    off = r["offered"]
    L.append(f"Disaster country {r['country']}, start {r['start_hour_utc']:02d}:00 UTC, seed {r['seed']}")
    L.append(f"  operators trying: {r['operators']}   messages offered: {off}")
    pc = (lambda x: f"{100.0 * x / off:.1f} %") if off else (lambda x: "n/a")
    H = len(r["delivered_by_hour_since_start"])
    L.append(f"  delivered {r['delivered']} ({pc(r['delivered'])}), dropped {r['dropped']} "
             f"({pc(r['dropped'])}), unfinished at {H} h {r['unfinished_at_end']} ({pc(r['unfinished_at_end'])})")
    L.append(f"  attempts {r['attempts']}, sessions started {r['sessions_started']}")
    sh = r["failed_attempt_share_by_cause"]
    L.append("  failed attempts by cause: " + ", ".join(f"{c} {100 * sh[c]:.1f} %" for c in sh))
    dl = r["dropped_messages_by_last_cause"]
    L.append("  dropped (out of attempts), by cause of the last failure: "
             + ", ".join(f"{c} {dl[c]}" for c in dl))
    if r.get("message_transfer"):
        L.append("  " + transfer_text(r["message_transfer"]))
    if r.get("interference"):
        i = r["interference"]
        L.append("  interference HYPOTHESIS (uncalibrated): " + ", ".join(f"{k} {v}" for k, v in i.items()))
    if "operator_outcomes_summary" in r:
        L.append(operator_text(r["operator_outcomes_summary"], len(r["delivered_by_hour_since_start"])))
    L.append("  delivered by hour since start: " + " ".join(str(v) for v in r["delivered_by_hour_since_start"]))
    L.append("  gateway countries: " + _top(r["delivered_by_gateway_country"]))
    L.append("  bands: " + _top(r["delivered_by_band"]))
    L.append("  gateway utilisation (emergency busy time / open time): overall "
             f"{100 * r['gateway_utilisation_overall']:.1f} %; "
             + _top(r["gateway_utilisation_by_country"], 5, "{:.1%}"))
    if scn is not None:
        s = scn.supply
        L.append(f"  supply: {s['stations_considered']} stations, "
                 f"{s['stations_with_any_path_data']} with any path data; "
                 f"{100 * s['share_channel_hours_without_path_data']:.1f} % of open channel-hours "
                 f"have no matrix cell in either direction (data gap), "
                 f"{s['channel_hours_using_reverse_cell']} use the reverse cell")
    return "\n".join(L)


def transfer_stats(sessions: List) -> dict:
    """Of the delivered sessions, (bytes, seconds of session time) each: the
    pooled rate (all bytes over all session seconds) and the session duration
    (from the end of the call to the end of the session, the call's 30 s not
    included).  Sessions that end after the horizon are not in it."""
    if not sessions:
        return {"sessions": 0}
    b = np.array([x[0] for x in sessions], dtype=float)
    d = np.array([x[1] for x in sessions], dtype=float)
    return {"sessions": len(sessions), "mean_rate_Bps": float(b.sum() / d.sum()),
            "median_session_s": float(np.median(d)), "p90_session_s": float(np.percentile(d, 90))}


def transfer_text(m: dict) -> str:
    if not m.get("sessions"):
        return "message transfer: no session delivered"
    return (f"message transfer ({m['sessions']} delivered sessions): mean rate {m['mean_rate_Bps']:.2f} bytes/s "
            f"over session time, session duration median {m['median_session_s']:.0f} s, "
            f"90th pct {m['p90_session_s']:.0f} s")


def sweep_summary(runs: List[dict]) -> dict:
    n = len(runs)
    deliv = [r["delivered"] for r in runs]
    off = [r["offered"] for r in runs]
    share = [(r["delivered"] / r["offered"]) if r["offered"] else 0.0 for r in runs]
    dropped = [r["dropped"] for r in runs]
    unf = [r["unfinished_at_end"] for r in runs]
    causes = {c: float(np.mean([r["failed_attempt_share_by_cause"][c] for r in runs]))
              for c in runs[0]["failed_attempt_share_by_cause"]}
    gw: Dict[str, float] = {}
    bands: Dict[str, float] = {}
    for r in runs:
        for k, v in r["delivered_by_gateway_country"].items():
            gw[k] = gw.get(k, 0.0) + v / n
        for k, v in r["delivered_by_band"].items():
            bands[k] = bands.get(k, 0.0) + v / n
    out = {
        "trials": n,
        "delivered": dist(deliv),
        "offered": dist(off),
        "delivered_share_of_offered": dist(share),
        "dropped": dist(dropped),
        "unfinished_at_end": dist(unf),
        "runs_with_zero_delivered": int(sum(1 for d in deliv if d == 0)),
        "mean_failed_attempt_share_by_cause": causes,
        "mean_delivered_per_run_by_gateway_country": dict(sorted(gw.items(), key=lambda kv: -kv[1])),
        "mean_delivered_per_run_by_band": dict(sorted(bands.items(), key=lambda kv: -kv[1])),
        "mean_gateway_utilisation_overall": float(np.mean([r["gateway_utilisation_overall"] for r in runs])),
        "message_transfer": transfer_stats([x for r in runs for x in r["_sessions"]]),
        "operator_outcomes": operator_summary(runs),
    }
    if "interference" in runs[0]:
        tot = {k: sum(r["interference"][k] for r in runs) for k in runs[0]["interference"]}
        out["interference_mean_per_run"] = {k: v / n for k, v in tot.items()}
    if "access" in runs[0]:
        out["access_mean_per_run"] = access_means(runs)
        md = [d for r in runs for d in r["_message_delays"]]
        out["message_delay_seconds"] = ({"messages": len(md), "median": pct(md, 50), "p90": pct(md, 90),
                                         "mean": float(np.mean(md))} if md else {"messages": 0})
    return out


def access_means(runs: List[dict]) -> dict:
    """Mean over the runs of every number of the `access` block (access modes only);
    the wasted client seconds by cause are flattened as wasted_s_<cause>, any other
    dict as <name>:<key>."""
    n = len(runs)
    acc: Dict[str, float] = {}
    for r in runs:
        for k, v in r["access"].items():
            if isinstance(v, dict):
                pre = "wasted_s_" if k == "wasted_client_seconds_by_cause" else f"{k}:"
                for c, x in v.items():
                    acc[f"{pre}{c}"] = acc.get(f"{pre}{c}", 0.0) + x
            elif isinstance(v, (int, float)) and not isinstance(v, bool):
                acc[k] = acc.get(k, 0.0) + v
    out = {k: v / n for k, v in acc.items()}
    ans = sum(r["access"].get("knocks_answered", 0) for r in runs)
    dbl = sum(r["access"].get("knocks_with_double_grant", 0) for r in runs)
    if "knocks_answered" in runs[0]["access"]:
        out["double_grant_share_pooled"] = (dbl / ans) if ans else 0.0
    out["modes"] = runs[0]["access"]["mode"]
    return out


def sweep_text(title: str, s: dict, duration_hours: int = 24) -> str:
    d, sh = s["delivered"], s["delivered_share_of_offered"]
    L = [title, f"  trials: {s['trials']}"]
    L.append(f"  delivered per run: median {d['median']:.0f}, 10th pct {d['p10']:.0f}, "
             f"90th pct {d['p90']:.0f} (min {d['min']:.0f}, max {d['max']:.0f})")
    L.append(f"  offered per run: median {s['offered']['median']:.0f} "
             f"(10th {s['offered']['p10']:.0f}, 90th {s['offered']['p90']:.0f})")
    L.append(f"  delivered share of offered: median {100 * sh['median']:.1f} %, "
             f"10th {100 * sh['p10']:.1f} %, 90th {100 * sh['p90']:.1f} %")
    L.append(f"  dropped per run: median {s['dropped']['median']:.0f}; unfinished at {duration_hours} h: "
             f"median {s['unfinished_at_end']['median']:.0f}; runs with 0 delivered: "
             f"{s['runs_with_zero_delivered']} of {s['trials']}")
    L.append("  mean share of failed attempts by cause: "
             + ", ".join(f"{c} {100 * v:.1f} %" for c, v in s["mean_failed_attempt_share_by_cause"].items()))
    L.append("  mean delivered per run by gateway country: "
             + _top(s["mean_delivered_per_run_by_gateway_country"], 6, "{:.0f}"))
    L.append("  mean delivered per run by band: "
             + _top(s["mean_delivered_per_run_by_band"], 6, "{:.0f}"))
    L.append(f"  mean gateway utilisation: {100 * s['mean_gateway_utilisation_overall']:.1f} %")
    L.append("  " + transfer_text(s["message_transfer"]))
    if "interference_mean_per_run" in s:
        L.append("  interference HYPOTHESIS (uncalibrated), mean per run: "
                 + ", ".join(f"{k} {v:.1f}" for k, v in s["interference_mean_per_run"].items()))
    if "access_mean_per_run" in s:
        a = s["access_mean_per_run"]
        L.append("  access mode " + str(a.get("modes", "")) + ", mean per run: "
                 + ", ".join(f"{k} {v:.2f}" for k, v in a.items()
                             if not k.startswith("wasted_s_") and k != "modes"))
        L.append("  operator seconds lost to failed attempts, mean per run, by cause: "
                 + ", ".join(f"{k[9:]} {v:.0f}" for k, v in a.items() if k.startswith("wasted_s_") and v))
        d = s["message_delay_seconds"]
        if d.get("messages"):
            L.append(f"  message delay (arrival to delivery, {d['messages']} delivered messages): "
                     f"median {d['median']:.0f} s, 90th pct {d['p90']:.0f} s")
    L.append(operator_text(s["operator_outcomes"], duration_hours))
    return "\n".join(L)
