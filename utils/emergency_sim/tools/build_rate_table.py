#!/usr/bin/env python3
"""Build data/mercury_rate_table.json from the repository's own results.

Nothing here is invented: every row is read from a file under docs/ and cites
that file and its line numbers.  Run from the repository root:

    python utils/emergency_sim/tools/build_rate_table.py

The script asserts that the quoted rows of the audit's tables (which are
printed in docs/improvements/CONNECTION-AUDIT-AND-PLAN.md) agree with the raw
files they were computed from, so the JSON cannot drift from the sources.
"""
import json
import math
import re
import statistics
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
DOCS = ROOT / "docs"
AUDIT = DOCS / "improvements" / "CONNECTION-AUDIT-AND-PLAN.md"
RES = DOCS / "connection-audit-results" / "sessions"
OUT = Path(__file__).resolve().parents[1] / "data" / "mercury_rate_table.json"


def kv(line):
    return dict(re.findall(r"(\S+)=(\S+)", line))


def audit_line(n, expect):
    text = AUDIT.read_text(encoding="utf-8").splitlines()[n - 1]
    assert expect in text, f"{AUDIT.name}:{n} no longer reads {expect!r}: {text!r}"
    return text


def session_rows():
    """Medians over the ten seeds of winlink_bench, per fixed SNR (3 kHz)."""
    groups = defaultdict(lambda: defaultdict(list))
    lines = defaultdict(list)
    for i, line in enumerate((RES / "winlink.txt").read_text().splitlines(), 1):
        m = kv(line)
        if "chan" not in m:
            continue
        groups[m["chan"]][m["scen"]].append(float(m["total"]))
        lines[m["chan"]].append(i)
    # Rows of table 4.4 (audit lines 302-308); cliff:-10 is identical to
    # cliff:-8 in the raw file, so only -8 is kept.
    wanted = [(20, 302, "20 dB"), (15, 303, "15 dB"), (10, 304, "10 dB"),
              (5, 305, "5 dB"), (0, 306, "0 dB"), (-5, 307, "−5 dB"),
              (-8, 308, "−8 dB")]
    rows = []
    for snr, ln, label in wanted:
        g = groups[f"cliff:{snr}"]
        check = statistics.median(g["check"])
        send1k = statistics.median(g["send:1024"])
        recv5k = statistics.median(g["recv:5000"])
        text = audit_line(ln, f"| {label} |")
        cells = [c.strip() for c in text.strip("|").split("|")]
        assert abs(float(cells[3]) - check) < 0.051, (snr, cells, check)
        assert abs(float(cells[4]) - send1k) < 0.051, (snr, cells, send1k)
        assert abs(float(cells[5]) - recv5k) < 0.051, (snr, cells, recv5k)
        rl = lines[f"cliff:{snr}"]
        rows.append({
            "snr3k_db": snr,
            "check_total_s": round(check, 1),
            "send_1024_total_s": round(send1k, 1),
            "recv_5000_total_s": round(recv5k, 1),
            "cite": (f"docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:{ln} "
                     f"(section 4.4 table, row '{label}'); raw: "
                     f"docs/connection-audit-results/sessions/winlink.txt "
                     f"lines {rl[0]}-{rl[-1]}, chan=cliff:{snr}, median of "
                     f"10 seeds, total= field of scen=check, send:1024, "
                     f"recv:5000"),
        })
    return rows


def bulk_rows():
    """One-way 8 kB transfer on the 2300 Hz ladder, bytes a minute."""
    groups = defaultdict(list)
    lines = defaultdict(list)
    for i, line in enumerate((RES / "throughput-8k.txt").read_text().splitlines(), 1):
        m = kv(line)
        if m.get("bw") != "2300" or not m["chan"].startswith("cliff:"):
            continue
        groups[m["chan"]].append((int(m["done_ms"]), int(m["a2b"])))
        lines[m["chan"]].append(i)
    # Rows printed in the audit's table 4.5 (lines 380-391), 2300 Hz 8 kB
    # column, plus -7 and -12 which are only in the raw file.
    printed = {20: (381, 15460), 15: (382, 12840), 12: (383, 6530),
               10: (384, 5840), 7: (385, 3920), 5: (386, 3690),
               3: (387, 1390), 0: (388, 1320), -3: (389, 1250),
               -5: (390, 570), -10: (391, 280)}
    rows = []
    for snr in (20, 15, 12, 10, 7, 5, 3, 0, -3, -5, -7, -10, -12):
        g = groups[f"cliff:{snr}"]
        done = [d for d, n in g if d > 0]
        assert done, snr
        size = max(n for d, n in g)
        bpm = size / (statistics.median(done) / 60000.0)
        if snr in printed:
            ln, val = printed[snr]
            audit_line(ln, "|")
            cells = [c.strip() for c in
                     AUDIT.read_text(encoding="utf-8").splitlines()[ln - 1].strip("|").split("|")]
            assert int(cells[2].replace(",", "")) == val
            assert abs(bpm - val) <= 12, (snr, bpm, val)
            src = (f"docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:{ln} "
                   f"(section 4.5 table, '2300 Hz, 8 kB' column); ")
        else:
            src = ("not printed in the audit's table; computed here from "
                   "the raw file; ")
        rl = lines[f"cliff:{snr}"]
        rows.append({
            "snr3k_db": snr,
            "bytes_per_min": round(bpm),
            "finished_seeds": f"{len(done)}/{len(g)}",
            "cite": (src + f"raw: docs/connection-audit-results/sessions/"
                     f"throughput-8k.txt lines {rl[0]}-{rl[-1]} (bw=2300, "
                     f"chan=cliff:{snr}), 8192 bytes / median done_ms of "
                     f"the seeds that finished"),
        })
    return rows


def main():
    # 90 % point of the 1 kHz MFSK on AWGN, MODES.md footnote 5.
    modes = (DOCS / "MODES.md").read_text(encoding="utf-8").splitlines()
    ln = next(i for i, t in enumerate(modes, 1)
              if "the 1 kHz MFSK reaches 90 % at" in t)
    assert "−11.1 dB on AWGN" in modes[ln]
    table = {
        "_about": ("Mercury's session cost against SNR, read from the "
                   "repository. Every row cites its source. The numbers "
                   "come from the protocol simulator (the ARQ code in "
                   "virtual time, a frame delivered or lost against a "
                   "decode point per mode), not from air or from the "
                   "modem's DSP: see docs/connection-audit-results/README.md "
                   "'Limits'. Built by tools/build_rate_table.py."),
        "snr_reference": {
            "table_axis": "SNR referenced to a 3 kHz bandwidth (SNR3k)",
            "cite": "docs/CHANNEL-MODEL.md:59-60 (definition of SNR3k); "
                    "docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:379 "
                    "(column header 'SNR in 3 kHz')",
            "matrix_axis": "WSPR matrix SNR is referenced to 2500 Hz "
                           "(data/SOURCE-wspr-matrix.md, schema table)",
            "snr3k_minus_snr2500_db": round(-10 * math.log10(3000 / 2500), 3),
            "conversion_note": ("Arithmetic, not a measurement: the same "
                                "signal power over a 3000 Hz noise "
                                "bandwidth has 10*log10(3000/2500) dB more "
                                "noise than over 2500 Hz."),
        },
        "connect": {
            "threshold_snr3k_db": -11.1,
            "cite": (f"docs/MODES.md:{ln}-{ln + 1} (footnote 5): 'the 1 kHz "
                     "MFSK reaches 90 % at -11.1 dB on AWGN' "
                     "(utils/mfsk_channel_sweep.sh, 100 trials a point). The "
                     "MFSK is the floor rung and the CALL's last fallback."),
            "other_readings": [
                "docs/MODES.md MFSK500 row: 90 % at -14.1 dB AWGN, -10.4 "
                "moderate fading (the 500 Hz floor; the deep-floor CALL).",
                "docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:467-468: the "
                "real control frame (DATAC16) reaches about -12 dB on white "
                "noise; the simulator's decode point for it is -7 dB.",
                "docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:308: at the "
                "simulator's -8 dB level the connect takes 67.5 s instead "
                "of 8.5 s (two DATAC16 CALLs lost, then the MFSK CALL).",
            ],
        },
        "fixed_session_cost": {
            "connect_s_on_good_link": 8.5,
            "cite": "docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:276-278 "
                    "(section 4.3): CALL 3.74 s, ACCEPT starts 0.85 s later "
                    "and lasts 3.74 s, connected at 8.5 s; section 4.4 "
                    "(lines 302-308) column 'connect'.",
            "empty_session_s_good_link": 41.6,
            "empty_session_cite": "docs/improvements/CONNECTION-AUDIT-AND-PLAN.md:302 "
                                  "and the 11-transmission trace at lines "
                                  "316-331: CALL, ACCEPT, banner, client "
                                  "lines, acknowledgements, DISCONNECT, "
                                  "with nothing to send ('check'), 20 dB.",
        },
        "session_rows": session_rows(),
        "bulk_rows": bulk_rows(),
        "gaps": [
            "Nothing below -12 dB SNR3k: no row. The model stops at the "
            "connect threshold (-11.1 dB), so no session is drawn below it.",
            "The winlink_bench session rows stop at the simulator's '-8 dB' "
            "level (cliff:-10 is identical to it in the raw file); between "
            "-8 and the connect threshold the -8 row is reused.",
            "Fading is not used: the audit also gives flat-Rayleigh rows "
            "(lines 309-312) but the WSPR matrix has no fade rate, so the "
            "steady (cliff) rows are used. Measured sessions on fading are "
            "slower (audit 4.4, 4.5).",
            "No measurement of a session that carries several messages: "
            "the cost of a second 1500-byte message is taken as "
            "bytes / marginal rate, with the marginal rate = 1024 B / "
            "(send:1024 total - check total).",
            "No row for any mode other than Mercury (VARA, ARDOP, PACTOR "
            "sessions on the listed channels are not modelled; the model "
            "assumes the channel runs Mercury).",
            "The 2750 Hz and 500 Hz ladders have throughput columns "
            "(audit lines 379-391) but no session rows; the 2300 Hz ladder "
            "is used throughout.",
            "No on-air measurement of a whole Winlink session against SNR "
            "was found in docs/; all rows are simulator output.",
        ],
    }
    OUT.write_text(json.dumps(table, indent=2, ensure_ascii=False) + "\n",
                   encoding="utf-8")
    print("wrote", OUT)


if __name__ == "__main__":
    sys.exit(main())
