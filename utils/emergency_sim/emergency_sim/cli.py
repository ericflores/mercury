"""Command line: run, sweep, coverage."""
from __future__ import annotations

import argparse
import csv
import json
import multiprocessing as mp
import random
import sys
import time
from pathlib import Path
from typing import List, Optional

from . import sim
from .config import Config
from .data import CountryDataError, Data
from .interference import frequency_report, frequency_text
from .rates import RateTable
from .report import operator_summary, run_text, sweep_summary, sweep_text, transfer_stats
from .scenario import Scenario

# Shared with forked workers (set before the pool is created).
_G: dict = {}


def _scenario(iso3: str, licences: Optional[int]) -> Scenario:
    if _G.get("synthetic"):
        return Scenario.synthetic(_G["cfg"], _G["synthetic"], _G["cfg"].operators, _G["rates"])
    return Scenario(iso3, _G["data"], _G["cfg"], licences, _G["rates"])


def random_draw(seed: int, countries: List[str]):
    r = random.Random(f"draw-{seed}")
    return r.choice(countries), r.randrange(24)


def _one_fixed(args):
    seed, hour = args
    return sim.run(_G["scn"], hour, seed)


def _one_random(args):
    seed, = args
    iso3, hour = random_draw(seed, _G["pool"])
    scn = Scenario(iso3, _G["data"], _G["cfg"], None, _G["rates"])
    return sim.run(scn, hour, seed)


def _map(fn, jobs: List, n_jobs: int):
    if n_jobs <= 1:
        return [fn(j) for j in jobs]
    with mp.get_context("fork").Pool(n_jobs) as pool:
        return pool.map(fn, jobs, chunksize=max(1, len(jobs) // (n_jobs * 4)))


def _write(out: Optional[str], name: str, payload: dict, text: str) -> None:
    print(text)
    if not out:
        return
    d = Path(out)
    d.mkdir(parents=True, exist_ok=True)
    (d / f"{name}.json").write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    (d / f"{name}.txt").write_text(text + "\n", encoding="utf-8")


def cmd_run(a) -> int:
    cfg = _G["cfg"]
    if a.random:
        pool = [c for c in _G["data"].amateurs["iso3"].dropna()]
        iso3, hour = random_draw(a.seed, pool)
        licences = None
    else:
        if not a.country:
            print("run: give --country ISO3 or --random", file=sys.stderr)
            return 2
        iso3, licences = a.country.upper(), a.licences
        hour = a.hour if a.hour is not None else random.Random(f"hour-{a.seed}").randrange(24)
    scn = _scenario(iso3, licences)
    res = sim.run(scn, hour, a.seed)
    res["operator_outcomes_summary"] = operator_summary([res])
    res["message_transfer"] = transfer_stats(res["_sessions"])
    del res["_per_operator"], res["_sessions"]
    res.pop("_message_delays", None)
    res["demand_source"] = scn.demand_source
    res["supply"] = scn.supply
    res["config"] = cfg.to_dict()
    name = f"run_{iso3}_h{hour:02d}_s{a.seed}"
    _write(a.out, name, res, run_text(res, scn))
    return 0


def cmd_sweep(a) -> int:
    cfg = _G["cfg"]
    t0 = time.time()
    if a.random:
        pool = sorted(set(_G["data"].amateurs["iso3"].dropna()))
        _G["pool"] = pool
        jobs = [(a.seed + i,) for i in range(a.draws)]
        runs = _map(_one_random, jobs, a.jobs)
        label = f"random country and start hour, {a.draws} draws (seeds {a.seed}..{a.seed + a.draws - 1})"
        name = f"sweep_random_{a.draws}draws_s{a.seed}"
        per_country = {}
        for r in runs:
            per_country.setdefault(r["country"], []).append(r["delivered"])
        extra = {"draws_by_country": {c: len(v) for c, v in sorted(per_country.items())}}
    else:
        if not a.country and not a.synthetic_gateways:
            print("sweep: give --country ISO3 or --random", file=sys.stderr)
            return 2
        iso3 = a.country.upper() if a.country else "SYN"
        scn = _scenario(iso3, a.licences)
        _G["scn"] = scn
        jobs = [(a.seed + i, a.hour if a.hour is not None
                 else random.Random(f"hour-{a.seed + i}").randrange(24)) for i in range(a.runs)]
        runs = _map(_one_fixed, jobs, a.jobs)
        hour_txt = (f"start hour {a.hour:02d}:00 UTC" if a.hour is not None
                    else "start hour random per run")
        label = f"{iso3}, {a.runs} runs, {hour_txt} (seeds {a.seed}..{a.seed + a.runs - 1})"
        name = f"sweep_{iso3}_{a.runs}runs" + (f"_h{a.hour:02d}" if a.hour is not None else "") + f"_s{a.seed}"
        extra = {"demand_source": scn.demand_source, "operators": scn.n_operators,
                 "supply": scn.supply}
    if cfg.operators is not None:
        name += f"_ops{cfg.operators}"
    if a.tag:
        name += "_" + a.tag
    summ = sweep_summary(runs)
    payload = {"label": label, "summary": summ, "config": cfg.to_dict(), **extra,
               "runs": [{k: r[k] for k in ("country", "start_hour_utc", "seed", "offered",
                                           "delivered", "dropped", "unfinished_at_end")}
                        for r in runs],
               "seconds": round(time.time() - t0, 1)}
    text = sweep_text(f"Sweep: {label}", summ, cfg.horizon_hours)
    if "supply" in extra:
        s = extra["supply"]
        text += (f"\n  supply: {s['stations_considered']} stations, {s['stations_with_any_path_data']} with "
                 f"any path data; {100 * s['share_channel_hours_without_path_data']:.1f} % of open "
                 f"channel-hours have no matrix cell in either direction")
    _write(a.out, name, payload, text)
    return 0


def cmd_frequencies(a) -> int:
    """How many station pairs share overlapping frequencies (input of the
    interference hypothesis; the hypothesis itself is not run)."""
    cfg = _G["cfg"]
    scn = None
    hour = a.hour if a.hour is not None else 0
    if a.country:
        scn = _scenario(a.country.upper(), a.licences)
    rep = frequency_report(_G["data"], cfg, scn, hour, cfg.horizon_hours)
    name = "frequency_overlap" + (f"_{a.country.upper()}_h{hour:02d}" if scn else "")
    _write(a.out, name, rep, frequency_text(rep))
    return 0


def cmd_coverage(a) -> int:
    data = _G["data"]
    rows = []
    for iso3, name, act in zip(data.amateurs["iso3"], data.amateurs["pais"],
                               data.amateurs[_G["cfg"].active_column]):
        scn = _scenario(iso3, None)
        s = scn.supply
        rows.append({
            "iso3": iso3, "country_es": name, "operators_trying": scn.n_operators,
            "stations_considered": s["stations_considered"],
            "stations_with_any_path_data": s["stations_with_any_path_data"],
            "share_channel_hours_without_path_data": round(s["share_channel_hours_without_path_data"], 4),
            "usable_station_hours": scn.usable_station_hours(),
            "links_with_data": len(scn.links),
        })
    rows.sort(key=lambda r: -r["usable_station_hours"])
    if a.out:
        Path(a.out).mkdir(parents=True, exist_ok=True)
        fh = open(Path(a.out) / "coverage.csv", "w", newline="", encoding="utf-8")
    else:
        fh = sys.stdout
    w = csv.DictWriter(fh, fieldnames=list(rows[0]))
    w.writeheader()
    w.writerows(rows)
    if a.out:
        fh.close()
        print(f"wrote {Path(a.out) / 'coverage.csv'} ({len(rows)} countries)")
    return 0


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="emergency_sim", description=__doc__)
    sub = p.add_subparsers(dest="cmd", required=True)

    def common(sp):
        sp.add_argument("--config", help="JSON file overriding Config defaults")
        sp.add_argument("--out", help="directory for JSON and text output")
        sp.add_argument("--seed", type=int, default=1)
        sp.add_argument("--country", help="disaster country, ISO 3166 alpha-3 (PRI, JPN, ...)")
        sp.add_argument("--licences", type=int,
                        help="licence count for a country that is not in the amateurs CSV")
        sp.add_argument("--hour", type=int, help="start hour UTC, 0-23 (default: random)")
        sp.add_argument("--random", action="store_true", help="random country and hour")
        sp.add_argument("--data-dir", help="directory with the three data files")
        sp.add_argument("--operators", type=int,
                        help="drill mode: number of operators taking part; replaces the "
                             "licence-based estimate (HYPOTHETICAL), so any country can be run")
        sp.add_argument("--window-hours", type=float,
                        help="all first messages arrive uniformly within the first W hours "
                             "(default: spread over the whole run)")
        sp.add_argument("--messages-per-operator", type=float,
                        help="messages each operator sends (default: config, 2)")
        sp.add_argument("--duration-hours", type=int,
                        help="simulated span in hours (default 24)")
        sp.add_argument("--access-mode", choices=["oracle", "legacy", "calling"],
                        help="how a client finds a gateway (default: config, oracle)")
        sp.add_argument("--list-age", choices=["fresh", "week", "month"],
                        help="how old the client's gateway list is (legacy; down stations in every access mode)")
        sp.add_argument("--region", choices=["all", "continent"],
                        help="calling: one calling frequency per band for all gateways, or per continent")
        sp.add_argument("--synthetic-gateways", type=int,
                        help="calibration: a made-up scenario of this many gateways and --operators clients "
                             "(country SYN); see --reach")
        sp.add_argument("--reach", type=float,
                        help="calibration (with --synthetic-gateways): probability that a client reaches a gateway")

    r = sub.add_parser("run", help="one simulation")
    common(r)
    r.set_defaults(fn=cmd_run)
    s = sub.add_parser("sweep", help="Monte Carlo: many seeds / draws")
    common(s)
    s.add_argument("--runs", type=int, default=200, help="seeds for one country")
    s.add_argument("--draws", type=int, default=200, help="draws with --random")
    s.add_argument("--jobs", type=int, default=1, help="worker processes")
    s.add_argument("--tag", help="suffix for the output file names")
    s.set_defaults(fn=cmd_sweep)
    f = sub.add_parser("frequencies", help="station pairs that share overlapping frequencies")
    common(f)
    f.set_defaults(fn=cmd_frequencies)
    c = sub.add_parser("coverage", help="gateway coverage of every country in the demand table")
    common(c)
    c.set_defaults(fn=cmd_coverage)
    return p


def main(argv: Optional[List[str]] = None) -> int:
    a = build_parser().parse_args(argv)
    if a.hour is not None and not 0 <= a.hour <= 23:
        print("--hour must be 0-23", file=sys.stderr)
        return 2
    try:
        cfg = Config.from_json(a.config)
        over = {k: v for k, v in (("operators", a.operators), ("window_hours", a.window_hours),
                                  ("messages_per_operator_day", a.messages_per_operator),
                                  ("horizon_hours", a.duration_hours),
                                  ("access_mode", a.access_mode), ("list_age", a.list_age),
                                  ("region", a.region), ("reach_probability", a.reach)) if v is not None}
        if over:
            if a.operators is not None and getattr(a, "random", False):
                print("error: --operators cannot be combined with --random", file=sys.stderr)
                return 2
            cfg = cfg.replace(**over)
        _G["cfg"] = cfg
        _G["synthetic"] = a.synthetic_gateways
        if a.synthetic_gateways and cfg.operators is None:
            print("error: --synthetic-gateways needs --operators N (the clients)", file=sys.stderr)
            return 2
        _G["rates"] = RateTable.load(cfg.rate_table)
        _G["data"] = Data.load(a.data_dir)
        return a.fn(a)
    except CountryDataError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    except (ValueError, FileNotFoundError) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
