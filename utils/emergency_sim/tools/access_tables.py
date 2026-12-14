"""Markdown tables of the access-mode runs (results/access/), for findings section 9.
Usage: python tools/access_tables.py results/access"""
import json
import sys
from pathlib import Path

R = Path(sys.argv[1] if len(sys.argv) > 1 else "results/access")
NS = (50, 200, 1000, 5000)
VARIANTS = [
    ("oracle", "oracle"),
    ("legacy_perfect", "legacy, perfect list"),
    ("legacy_fresh", "legacy, fresh list"),
    ("legacy_week", "legacy, week list"),
    ("legacy_month", "legacy, month list"),
    ("calling_all_fresh", "calling, all, fresh"),
    ("calling_all_month", "calling, all, month"),
    ("calling_cont_fresh", "calling, continent, fresh"),
    ("calling_cont_month", "calling, continent, month"),
]
CAUSES = ("gateway_down", "not_heard", "busy", "propagation", "channel_busy_heard", "collision",
          "no_answer", "interference")


def load(d, n, pat="sweep_PRI_200runs_h14_s1_ops{n}.json"):
    f = Path(d) / pat.format(n=n)
    return json.loads(f.read_text())["summary"] if f.exists() else None


def pc(x, nd=1):
    return f"{100 * x:.{nd}f} %"


def main_row(label, s):
    o = s["operator_outcomes"]
    w = o["first_message_delivered_within_hours_share"]
    a, t = o["attempts_to_first_delivery"], o["wait_hours_first_attempt_to_first_delivery"]
    d = s["delivered"]
    at = f"{a['median']:.0f} / {a['p90']:.0f}" if a else "-"
    wt = f"{60 * t['median']:.0f} / {60 * t['p90']:.0f}" if t else "-"
    return (f"| {label} | {pc(w['1'])} | {pc(w['6'])} | {pc(o['first_message_never_delivered_share'])} | {at} | {wt} | "
            f"{d['median']:,.0f} ({d['p10']:,.0f}-{d['p90']:,.0f}) | {pc(s['mean_gateway_utilisation_overall'])} |")


def cause_cells(s):
    sh = s["mean_failed_attempt_share_by_cause"]
    return " | ".join(pc(sh[c]) if c in sh and sh[c] > 0 else "-" for c in CAUSES)


def lost_cells(s):
    a = s.get("access_mean_per_run")
    if not a:
        return " | ".join("-" for _ in CAUSES)
    return " | ".join(f"{a.get('wasted_s_' + c, 0.0) / 3600:.1f}" if a.get("wasted_s_" + c, 0.0) > 0 else "-"
                      for c in CAUSES)


def tables_for(itf):
    out = []
    title = {"off": "interference off", "on": "interference on (p_detect_busy 0.5, capture 6 dB)"}[itf]
    out.append(f"\n### Per-operator outcome and delivery, {title}\n")
    for n in NS:
        rows = [(lab, load(R / itf / v, n)) for v, lab in VARIANTS]
        if not any(s for _, s in rows):
            continue
        out.append(f"\n**N = {n}** (200 runs a row, {200 * n:,} operators pooled)\n")
        out.append("| variant | within 1 h | within 6 h | never | attempts median / 90th | wait median / 90th (min) | "
                   "delivered per run, median (10th-90th) | mean gateway utilisation |")
        out.append("|---|---|---|---|---|---|---|---|")
        out += [main_row(lab, s) for lab, s in rows if s]
    out.append(f"\n### Why attempts failed, {title}\n")
    out.append("Left: mean share of the failed attempts of a run, by cause. Right: operator time lost to failed attempts "
               "(call, or knock plus waiting for an answer), hours per run, by cause. Blank = none.\n")
    for n in NS:
        rows = [(lab, load(R / itf / v, n)) for v, lab in VARIANTS]
        if not any(s for _, s in rows):
            continue
        out.append(f"\n**N = {n}**\n")
        out.append("| variant | " + " | ".join(c.replace("_", " ") for c in CAUSES) + " | | "
                   + " | ".join(c.replace("_", " ") + " h" for c in CAUSES) + " |")
        out.append("|---|" + "---|" * (2 * len(CAUSES) + 1))
        for lab, s in rows:
            if s:
                out.append(f"| {lab} | {cause_cells(s)} | | {lost_cells(s)} |")
    out.append(f"\n### The calling channel and wasted airtime, {title}\n")
    out.append("Mean per run. Occupancy = fraction of the 6 h with any knock, answer or CALL on a calling channel "
               "(the busiest channel / the mean over the channels used). Double grant = knocks answered by two or more "
               "gateways, of the knocks with any answer (pooled over runs). Wasted airtime = transmitted hours that carried "
               "no session (failed calls, failed knocks, answers the client did not take).\n")
    for n in NS:
        rows = [(lab, load(R / itf / v, n)) for v, lab in VARIANTS]
        if not any(s for _, s in rows):
            continue
        out.append(f"\n**N = {n}**\n")
        out.append("| variant | knocks or calls sent | channel occupancy, max / mean | double-grant share | answers per knock | "
                   "wasted airtime (h) | message delay median / 90th (s) |")
        out.append("|---|---|---|---|---|---|---|")
        for lab, s in rows:
            if not s:
                continue
            a = s.get("access_mean_per_run")
            d = s.get("message_delay_seconds")
            dl = f"{d['median']:.0f} / {d['p90']:.0f}" if d and d.get("messages") else "-"
            if a:
                calling = "calling_channel_occupancy_max" in a
                occ = f"{pc(a['calling_channel_occupancy_max'])} / {pc(a['calling_channel_occupancy_mean'])}" if calling else "-"
                dg = pc(a["double_grant_share_pooled"]) if calling else "-"
                apk = f"{a['answers_sent'] / a['knocks_with_at_least_one_answer']:.2f}" if calling and a.get("knocks_with_at_least_one_answer") else "-"
                out.append(f"| {lab} | {a['calls_or_knocks_sent']:,.0f} | {occ} | {dg} | {apk} | "
                           f"{a['wasted_airtime_seconds'] / 3600:.1f} | {dl} |")
            else:
                out.append(f"| {lab} | - | - | - | - | - | {dl} |")
    return out


def brief(s):
    o = s["operator_outcomes"]
    w = o["first_message_delivered_within_hours_share"]
    t = o["wait_hours_first_attempt_to_first_delivery"]
    d = s["delivered"]
    wt = f"{60 * t['median']:.0f} / {60 * t['p90']:.0f}" if t else "-"
    sh = s["mean_failed_attempt_share_by_cause"]
    top = ", ".join(f"{c.replace('_', ' ')} {pc(sh[c], 0)}" for c in sorted(sh, key=lambda c: -sh[c])[:3] if sh[c] > 0)
    return (f"{pc(w['1'])} | {pc(w['6'])} | {pc(o['first_message_never_delivered_share'])} | {wt} | "
            f"{d['median']:,.0f} ({d['p10']:,.0f}-{d['p90']:,.0f}) | {top} |")


def sens_tables():
    S = R / "sens"
    out = []
    head = ("| cell | within 1 h | within 6 h | never | wait median / 90th (min) | delivered per run, median (10th-90th) | "
            "main failure causes |\n|---|---|---|---|---|---|---|")

    def block(title, rows):
        rows = [(lab, load(d, n)) for lab, d, n in rows]
        rows = [(lab, s) for lab, s in rows if s]
        if rows:
            out.append(f"\n**{title}**\n")
            out.append(head)
            out.extend(f"| {lab} | {brief(s)}" for lab, s in rows)

    out.append("\n### Sensitivity, N = 1000, 200 runs a cell\n")
    for itf in ("off", "on"):
        rows = [(f"p_band_knowledge {p}", S / itf / f"legacy_month_pbk{p}", 1000) for p in ("0.5",)]
        rows.append(("p_band_knowledge 0.7 (default)", S / itf / "legacy_month_base", 1000))
        rows.append(("p_band_knowledge 1.0", S / itf / "legacy_month_pbk1.0", 1000))
        rows += [("p_hear_busy 0", S / itf / "legacy_month_hear0", 1000),
                 ("p_hear_busy 0.3 (default)", S / itf / "legacy_month_base", 1000),
                 ("p_hear_busy 0.7", S / itf / "legacy_month_hear0.7", 1000)]
        block(f"legacy, month list, interference {itf}", rows)
    block("legacy, month list, interference off: distance noise", [
        ("sigma 0.25", S / "off" / "legacy_month_sigma0.25", 1000),
        ("sigma 0.5 (default)", S / "off" / "legacy_month_base", 1000),
        ("sigma 1.0", S / "off" / "legacy_month_sigma1.0", 1000)])
    block("legacy and calling, month list, a hypothetical share of live stations missing from the list (interference off)", [
        ("legacy, missing 0 (default)", S / "off" / "legacy_month_base", 1000),
        ("legacy, missing 0.1", S / "off" / "legacy_month_missing0.1", 1000),
        ("legacy, missing 0.2", S / "off" / "legacy_month_missing0.2", 1000),
        ("calling all, missing 0", R / "off" / "calling_all_month", 1000),
        ("calling all, missing 0.1", S / "off" / "calling_all_month_missing0.1", 1000),
        ("calling all, missing 0.2", S / "off" / "calling_all_month_missing0.2", 1000)])
    block("calling, region all, fresh list, interference off: the protocol's own numbers", [
        ("defaults (answer 0.3-10 s + 3 s, matrix hearing)", S / "off" / "calling_base", 1000),
        ("gateways hear each other with probability 0.5", S / "off" / "calling_gg05", 1000),
        ("answer 0.3-20 s + 6 s, timeout 30 s", S / "off" / "calling_answer20", 1000),
        ("answer 0.3-20 s + 20 s, timeout 45 s", S / "off" / "calling_answer40", 1000),
        ("knock back-off 20 s", S / "off" / "calling_backoff20", 1000),
        ("knock back-off 20 s, 100 attempts", S / "off" / "calling_backoff20_20", 1000),
        ("clients hear the channel never", S / "off" / "calling_hear0", 1000),
        ("clients hear the channel 0.5", S / "off" / "calling_hear5", 1000),
        ("move 2 s", S / "off" / "calling_move2", 1000),
        ("move 10 s", S / "off" / "calling_move10", 1000),
        ("band always judged right", S / "off" / "calling_pbk1", 1000),
        ("knock 1.6 s", S / "off" / "calling_knock16", 1000)])
    out.append("\n### What the legacy loss is made of (month list, interference off)\n")
    steps = [("d1", "legacy, month list"), ("d2", "+ a perfect list (nothing down)"),
             ("d3", "+ calls only gateways it reaches"), ("d4", "+ always judges the band right"),
             ("d5", "+ always hears a busy gateway")]
    for n in (1000, 5000):
        rows = [(f"{lab}", S / "decomp" / d, n) for d, lab in steps]
        rows.append(("oracle", R / "off" / "oracle", n))
        block(f"N = {n}", rows)
    return out


def calibration_table():
    C = R / "calibration"
    if not C.exists():
        return []
    out = ["\n### Calibration against utils/access_pool_sim.py and utils/access_sim.py\n",
           "4 gateways, 64 clients, 2 messages an hour each for 6 h, each client reaches each gateway with probability 0.6, "
           "one message a session, 1 kB messages, no background load; 200 runs a row. Messages delivered per hour (mean of the "
           "runs) and the median wait of delivered messages (arrival to delivery).\n",
           "| row | delivered per hour | message wait median / 90th (s) | operators with a first message never out |",
           "|---|---|---|---|"]
    rows = [("cal_legacy_blind", "legacy, clients do not know which gateways they reach"),
            ("cal_legacy_known", "legacy, clients call only gateways they reach"),
            ("cal_legacy_blind_itf", "legacy blind, interference hypothesis on"),
            ("cal_legacy_known_itf", "legacy known, interference hypothesis on"),
            ("cal_calling", "calling, task defaults (20 attempts, back-off 120 s)"),
            ("cal_calling_noquit", "calling, 1000 attempts"),
            ("cal_calling_fastknock", "calling, 1000 attempts, knock back-off 10 s"),
            ("cal_calling_poolanswer", "calling, as above, answer 0.3-2.3 s, no pause, no sensing time")]
    for v, lab in rows:
        f = next((C / v).glob("*.json"), None) if (C / v).exists() else None
        if not f:
            continue
        s = json.loads(f.read_text())["summary"]
        d = s["message_delay_seconds"]
        out.append(f"| {lab} | {s['delivered']['mean'] / 6:.1f} | {d['median']:.0f} / {d['p90']:.0f} | "
                   f"{pc(s['operator_outcomes']['first_message_never_delivered_share'])} |")
    out.append("\nReference (the models of proposal 40; 10 seeds of 6 h, `pool-results.txt`): today's blind calls (`access_sim.py "
               "--mode blind`, 16 clients on a gateway, times 4) 53 messages an hour, median wait 720 s; calling 97 to 115 an hour "
               "(clients that know their best gateway 115, a shared calling frequency 110, clients that pick any gateway they reach "
               "97), median 379 to 843 s. `answer-results.txt` (40 seeds): shared calling frequency with the answer rule of the proposal "
               "(0.3 to 10 s, pause up to 3 s) 114 an hour, median 283 s.")
    return out


def main():
    out = []
    for itf in ("off", "on"):
        if (R / itf).exists():
            out += tables_for(itf)
    out += sens_tables()
    out += calibration_table()
    print("\n".join(out))


main()
