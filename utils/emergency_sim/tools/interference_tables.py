"""Markdown tables of the interference runs (results/interference/), for the findings
document.  Usage: python tools/interference_tables.py results/interference"""
import json
import sys
from pathlib import Path

R = Path(sys.argv[1] if len(sys.argv) > 1 else "results/interference")
CAUSES = ("no_station_open", "no_path_data", "propagation", "busy",
          "channel_busy_heard", "collision", "interference")


def load(d, n):
    f = next(Path(d).glob(f"sweep_PRI_200runs_h14_s1_ops{n}.json"), None)
    return json.loads(f.read_text())["summary"] if f else None


def pc(x, nd=1):
    return f"{100 * x:.{nd}f} %"


def row_main(n, label, s):
    o = s["operator_outcomes"]
    w = o["first_message_delivered_within_hours_share"]
    a, t = o["attempts_to_first_delivery"], o["wait_hours_first_attempt_to_first_delivery"]
    d, m = s["delivered"], s["message_transfer"]
    at = f"{a['median']:.0f} / {a['p90']:.0f}" if a else "-"
    wt = f"{60 * t['median']:.0f} / {60 * t['p90']:.0f}" if t else "-"
    return (f"| {n} | {label} | {pc(w['1'])} | {pc(w['3'])} | {pc(w['6'])} | "
            f"{pc(o['first_message_never_delivered_share'])} | {at} | {wt} | "
            f"{d['median']:,.0f} ({d['p10']:,.0f}-{d['p90']:,.0f}) | {m['mean_rate_Bps']:.2f} | "
            f"{m['median_session_s']:.0f} ({m['p90_session_s']:.0f}) | "
            f"{pc(s['mean_gateway_utilisation_overall'])} |")


def cause_cells(s):
    sh = s["mean_failed_attempt_share_by_cause"]
    return " | ".join(pc(sh[c]) if c in sh else "-" for c in CAUSES[2:])


def last_cause_cells(s):
    lc = s["operator_outcomes"]["nothing_delivered_by_last_failure_cause"]
    return " | ".join(pc(lc[c]["share_of_all_operators"], 2) if c in lc else "-" for c in CAUSES[2:])


def main():
    ns = (50, 200, 1000, 5000)
    out = []
    out.append("**Per-operator outcome, message rate and session duration (hypothesis off vs on, p_detect_busy 0.5, capture 6 dB)**\n")
    out.append("| N | hypothesis | within 1 h | within 3 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | "
               "delivered per run, median (10th-90th) | mean rate (bytes/s) | session s, median (90th) | mean gateway utilisation |")
    out.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for n in ns:
        for label, d in (("off", R / "off"), ("on", R / "p0.5_c6")):
            s = load(d, n)
            if s:
                out.append(row_main(n, label, s))
    out.append("\n**Failed attempts by cause (mean share of the failed attempts of a run; propagation / busy / channel busy heard / collision / interference; "
               "no station open and no path data are 0 in every cell)**\n")
    out.append("| N | hypothesis | propagation | busy | channel busy heard | collision | interference |")
    out.append("|---|---|---|---|---|---|---|")
    for n in ns:
        for label, d in (("off", R / "off"), ("on", R / "p0.5_c6")):
            s = load(d, n)
            if s:
                out.append(f"| {n} | {label} | {cause_cells(s)} |")
    out.append("\n**Operators with nothing delivered, by cause of their last failed attempt (share of all operators)**\n")
    out.append("| N | hypothesis | propagation | busy | channel busy heard | collision | interference |")
    out.append("|---|---|---|---|---|---|---|")
    for n in ns:
        for label, d in (("off", R / "off"), ("on", R / "p0.5_c6")):
            s = load(d, n)
            if s:
                out.append(f"| {n} | {label} | {last_cause_cells(s)} |")
    out.append("\n**Hypothesis on, mean per run: calls, calls not made, collisions, sessions disturbed, sessions aborted**\n")
    out.append("| N | calls transmitted | not made (channel busy heard) | failed by collision | sessions started | sessions with interference | sessions aborted |")
    out.append("|---|---|---|---|---|---|---|")
    for n in ns:
        s = load(R / "p0.5_c6", n)
        if s:
            i = s["interference_mean_per_run"]
            ss = s["message_transfer"]["sessions"] / s["trials"]
            out.append(f"| {n} | {i['calls_transmitted']:,.0f} | {i['calls_not_made_channel_busy_heard']:,.0f} | "
                       f"{i['calls_failed_collision']:,.0f} | {ss:,.0f} delivered | {i['sessions_with_interference']:,.0f} | "
                       f"{i['sessions_aborted']:,.1f} |")
    for n in (1000, 5000):
        out.append(f"\n**Sensitivity, N = {n} (hypothesis on)**\n")
        out.append("| p_detect_busy | capture_db | within 6 h | never | delivered per run, median (10th-90th) | mean rate (bytes/s) | "
                   "session s, median (90th) | collision | channel busy heard | busy | interference | sessions aborted per run |")
        out.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
        for p in ("0", "0.5", "1"):
            for c in ("3", "6", "10"):
                s = load(R / f"p{p}_c{c}", n)
                if not s:
                    continue
                o = s["operator_outcomes"]
                d, m, sh = s["delivered"], s["message_transfer"], s["mean_failed_attempt_share_by_cause"]
                out.append(f"| {p} | {c} | {pc(o['first_message_delivered_within_hours_share']['6'])} | "
                           f"{pc(o['first_message_never_delivered_share'])} | "
                           f"{d['median']:,.0f} ({d['p10']:,.0f}-{d['p90']:,.0f}) | {m['mean_rate_Bps']:.2f} | "
                           f"{m['median_session_s']:.0f} ({m['p90_session_s']:.0f}) | {pc(sh['collision'])} | "
                           f"{pc(sh['channel_busy_heard'])} | {pc(sh['busy'])} | {pc(sh['interference'])} | "
                           f"{s['interference_mean_per_run']['sessions_aborted']:.1f} |")
    print("\n".join(out))


main()
