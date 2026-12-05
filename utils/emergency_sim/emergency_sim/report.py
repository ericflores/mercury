"""Text summaries and sweep statistics."""
from __future__ import annotations

from typing import Dict, List

import numpy as np

from .sim import CAUSES


def pct(values: List[float], q: float) -> float:
    return float(np.percentile(np.asarray(values, dtype=float), q))


def dist(values: List[float]) -> dict:
    return {"median": pct(values, 50), "p10": pct(values, 10), "p90": pct(values, 90),
            "mean": float(np.mean(values)), "min": float(min(values)), "max": float(max(values))}


def _top(d: Dict[str, float], n: int = 6, fmt="{}") -> str:
    items = list(d.items())[:n]
    return ", ".join(f"{k} {fmt.format(v)}" for k, v in items) or "none"


def run_text(r: dict, scn=None) -> str:
    L = []
    off = r["offered"]
    L.append(f"Disaster country {r['country']}, start {r['start_hour_utc']:02d}:00 UTC, seed {r['seed']}")
    L.append(f"  operators trying: {r['operators']}   messages offered: {off}")
    pc = (lambda x: f"{100.0 * x / off:.1f} %") if off else (lambda x: "n/a")
    L.append(f"  delivered {r['delivered']} ({pc(r['delivered'])}), dropped {r['dropped']} "
             f"({pc(r['dropped'])}), unfinished at 24 h {r['unfinished_at_end']} ({pc(r['unfinished_at_end'])})")
    L.append(f"  attempts {r['attempts']}, sessions started {r['sessions_started']}")
    sh = r["failed_attempt_share_by_cause"]
    L.append("  failed attempts by cause: " + ", ".join(f"{c} {100 * sh[c]:.1f} %" for c in CAUSES))
    dl = r["dropped_messages_by_last_cause"]
    L.append("  dropped (out of attempts), by cause of the last failure: "
             + ", ".join(f"{c} {dl[c]}" for c in CAUSES))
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


def sweep_summary(runs: List[dict]) -> dict:
    n = len(runs)
    deliv = [r["delivered"] for r in runs]
    off = [r["offered"] for r in runs]
    share = [(r["delivered"] / r["offered"]) if r["offered"] else 0.0 for r in runs]
    dropped = [r["dropped"] for r in runs]
    unf = [r["unfinished_at_end"] for r in runs]
    causes = {c: float(np.mean([r["failed_attempt_share_by_cause"][c] for r in runs])) for c in CAUSES}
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
    }
    return out


def sweep_text(title: str, s: dict) -> str:
    d, sh = s["delivered"], s["delivered_share_of_offered"]
    L = [title, f"  trials: {s['trials']}"]
    L.append(f"  delivered per run: median {d['median']:.0f}, 10th pct {d['p10']:.0f}, "
             f"90th pct {d['p90']:.0f} (min {d['min']:.0f}, max {d['max']:.0f})")
    L.append(f"  offered per run: median {s['offered']['median']:.0f} "
             f"(10th {s['offered']['p10']:.0f}, 90th {s['offered']['p90']:.0f})")
    L.append(f"  delivered share of offered: median {100 * sh['median']:.1f} %, "
             f"10th {100 * sh['p10']:.1f} %, 90th {100 * sh['p90']:.1f} %")
    L.append(f"  dropped per run: median {s['dropped']['median']:.0f}; unfinished at 24 h: "
             f"median {s['unfinished_at_end']['median']:.0f}; runs with 0 delivered: "
             f"{s['runs_with_zero_delivered']} of {s['trials']}")
    L.append("  mean share of failed attempts by cause: "
             + ", ".join(f"{c} {100 * v:.1f} %" for c, v in s["mean_failed_attempt_share_by_cause"].items()))
    L.append("  mean delivered per run by gateway country: "
             + _top(s["mean_delivered_per_run_by_gateway_country"], 6, "{:.0f}"))
    L.append("  mean delivered per run by band: "
             + _top(s["mean_delivered_per_run_by_band"], 6, "{:.0f}"))
    L.append(f"  mean gateway utilisation: {100 * s['mean_gateway_utilisation_overall']:.1f} %")
    return "\n".join(L)
