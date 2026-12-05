"""The OPTIONAL interference hypothesis (Config.interference, off by default)."""
import json

import pytest

from conftest import make_data, plain_config
from emergency_sim import interference as itf
from emergency_sim import sim
from emergency_sim.cli import main
from emergency_sim.config import Config
from emergency_sim.scenario import Scenario

DRILL = dict(operators=200, messages_per_operator_day=1, window_hours=2, horizon_hours=6)


# ---- off by default, and then nothing changes ------------------------------------
def test_interference_is_off_by_default_with_documented_assumptions():
    c = Config()
    assert c.interference is False
    assert (c.channel_bandwidth_hz, c.p_detect_busy, c.capture_db, c.session_abort_seconds) == (2300.0, 0.5, 6.0, 120.0)
    assert c.sinr_floor_db is None
    for bad in ({"p_detect_busy": 1.5}, {"p_detect_busy": -0.1}, {"capture_db": -1},
                {"channel_bandwidth_hz": 0}, {"session_abort_seconds": 0}):
        with pytest.raises(ValueError):
            Config.from_dict(bad)


def test_off_ignores_every_interference_number_and_keeps_the_four_causes(real_data):
    base = sim.run(Scenario("PRI", real_data, Config(**DRILL)), 14, 1)
    odd = Config(**DRILL, p_detect_busy=1.0, capture_db=40.0, session_abort_seconds=5.0,
                 channel_bandwidth_hz=1e9, sinr_floor_db=30.0)      # interference stays False
    assert sim.run(Scenario("PRI", real_data, odd), 14, 1) == base
    assert tuple(base["failed_attempts_by_cause"]) == sim.CAUSES
    assert "interference" not in base
    # pinned before the hypothesis existed (PRI drill, N = 200, start 14 UTC, seed 1)
    assert (base["delivered"], base["dropped"], base["unfinished_at_end"], base["attempts"]) == (200, 0, 0, 308)


def test_off_default_numbers_of_the_24_hour_model_are_unchanged(real_data):
    r = sim.run(Scenario("JPN", real_data, Config()), 13, 1)
    assert (r["delivered"], r["attempts"]) == (31906, 133836)


# ---- frequency overlap -------------------------------------------------------------
def test_frequencies_overlap_when_centres_are_closer_than_the_bandwidth():
    f = 14_100_000.0
    assert itf.frequencies_overlap(f, f, 2300)
    assert itf.frequencies_overlap(f, f + 2299.9, 2300)
    assert itf.frequencies_overlap(f + 2299.9, f, 2300)
    assert not itf.frequencies_overlap(f, f + 2300, 2300)          # "closer than": equal is not
    assert not itf.frequencies_overlap(f, 7_100_000.0, 2300)


def test_overlap_pairs_counts_distinct_stations_only():
    st = {"A": ("USA", [14_100_000.0, 7_040_000.0]),
          "B": ("CAN", [14_101_500.0]),          # overlaps A's 14.1 MHz
          "C": ("USA", [14_100_000.0]),          # same exact frequency as A; 1500 Hz from B
          "D": ("DEU", [14_110_000.0]),          # alone
          "E": ("DEU", [7_040_000.0, 7_041_000.0])}   # shares 7.04 MHz with A; two own channels overlap
    r = itf.overlap_pairs(st, 2300)
    assert r["station_pairs_with_overlapping_frequencies"] == 4        # A-B, A-C, B-C, A-E
    assert r["of_which_same_exact_frequency"] == 2                     # A-C, A-E
    assert r["of_which_different_countries"] == 3                      # A-B, B-C, A-E
    assert r["stations_in_at_least_one_pair"] == 4
    assert itf.overlap_pairs(st, 1000)["station_pairs_with_overlapping_frequencies"] == 2   # A-C, A-E


def test_frequency_sharing_in_the_real_data(real_data):
    rep = itf.frequency_report(real_data, Config())
    r = rep["all_listed_stations"]
    assert r["stations"] == 313 and r["station_pairs_with_overlapping_frequencies"] == 16851
    assert r["of_which_same_exact_frequency"] == 2154


# ---- capture ---------------------------------------------------------------------------
def test_capture_rule():
    assert itf.capture_succeeds(10.0, [], 6)
    assert not itf.capture_succeeds(10.0, [10.0], 6)                 # equal levels: both lost
    assert itf.capture_succeeds(20.0, [10.0], 6)                     # much stronger: captures
    assert not itf.capture_succeeds(15.0, [10.0], 6)                 # 5 dB is not enough
    assert not itf.capture_succeeds(20.0, [10.0, 10.0, 10.0], 10)    # three weak ones sum to 14.8 dB
    assert itf.capture_succeeds(20.0, [10.0, 10.0, 10.0], 3)
    assert itf.power_sum_db([10.0, 10.0]) == pytest.approx(13.0103, abs=1e-3)


# ---- scenarios with a known answer ------------------------------------------------------
def scn_for(links, stations, **cfg):
    data = make_data(links, stations, {"AAA": 8})
    return Scenario("AAA", data, plain_config(interference=True, p_detect_busy=0.0,
                                              max_attempts=1, **cfg))


S1 = ("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN")


def test_two_simultaneous_equal_level_callers_both_fail():
    scn = scn_for([("AAA", "BBB", "20m", 20.0, 0.0, 1000)], [S1])
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 100.0]))
    assert r["failed_attempts_by_cause"]["collision"] == 2
    assert r["delivered"] == 0 and r["dropped"] == 2
    assert r["interference"]["calls_failed_collision"] == 2
    assert r["dropped_messages_by_last_cause"]["collision"] == 2
    # one second apart they still overlap (a call lasts 30 s)
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 101.0]))
    assert r["failed_attempts_by_cause"]["collision"] == 2
    # 31 s apart they do not: the first call ended, the second finds the station busy
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 131.0]))
    assert r["failed_attempts_by_cause"]["collision"] == 0 and r["delivered"] == 1


def test_a_much_stronger_caller_captures_and_the_weak_one_fails():
    # levels at the gateway vary by 10 dB (one standard deviation) from call to call
    scn = scn_for([("AAA", "BBB", "20m", 10.0, 10.0, 1000)], [S1])
    outcomes = set()
    for seed in range(1, 41):
        r = sim.run(scn, 0, seed, arrivals=([0, 1], [100.0, 100.0]))
        outcomes.add((r["delivered"], r["failed_attempts_by_cause"]["collision"]))
        assert r["delivered"] + r["dropped"] == 2
    assert (1, 1) in outcomes        # one captured, the other collided
    assert (0, 2) in outcomes        # too close: both lost
    assert not any(d == 2 for d, _ in outcomes)


def test_a_continuous_equal_level_interferer_stops_a_session_and_it_aborts():
    # 100 kB at the -8 dB row takes about 9 h.  S1 is open in hour 0, S2 from hour 1,
    # so operator 0 (t = 100 s) uses S1 and operator 1 (t = 3700 s) uses S2, both on
    # 14.1 MHz.  Both at -7.5 dB: SINR = -7.5 - 10 log10(1 + 10^-0.75) = -8.2 dB, below
    # the floor (-8 dB), so while the other transmits neither progresses.
    links = [("AAA", "BBB", "20m", -7.5, 0.0, 1000)]
    st = [("S1", "BBB", "20m", "00-00", "VARA HF", "GREEN"),
          ("S2", "BBB", "20m", "01-23", "VARA HF", "GREEN")]
    scn = scn_for(links, st, message_bytes=100_000, sinr_floor_db=-8.0)
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 3700.0]))
    assert r["failed_attempts_by_cause"]["interference"] == 1       # operator 0, aborted at 3820 s
    assert r["interference"]["sessions_aborted"] == 1
    assert r["dropped_messages_by_last_cause"]["interference"] == 1
    assert r["delivered"] == 1 and r["dropped"] == 1               # operator 1 resumes when 0 leaves
    assert r["interference"]["sessions_with_interference"] == 2
    assert r["operator_outcomes"]["nothing_delivered_by_last_failure_cause"]["interference"] == 1
    # the same two operators with the stations on frequencies 3 kHz apart do not disturb each other
    far = [("S1", "BBB", "20m", "00-00", "VARA HF", "GREEN", 14_100_000),
           ("S2", "BBB", "20m", "01-23", "VARA HF", "GREEN", 14_103_000)]
    r = sim.run(scn_for(links, far, message_bytes=100_000, sinr_floor_db=-8.0), 0, 1,
                arrivals=([0, 1], [100.0, 3700.0]))
    assert r["interference"]["sessions_aborted"] == 0 and r["interference"]["sessions_with_interference"] == 0
    assert r["delivered"] == 2
    # 1.5 kHz apart (different gateways on neighbouring frequencies) they do
    near = [far[0], far[1][:6] + (14_101_500,)]
    r = sim.run(scn_for(links, near, message_bytes=100_000, sinr_floor_db=-8.0), 0, 1,
                arrivals=([0, 1], [100.0, 3700.0]))
    assert r["interference"]["sessions_aborted"] == 1


def test_a_strong_equal_level_interferer_slows_a_session_but_does_not_stop_it():
    # both at +20 dB: SINR = 20 - 10 log10(1 + 100) = -0.04 dB, above the floor, so the
    # session runs at the 0 dB rate (a few times slower than at 20 dB)
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000)]
    st = [("S1", "BBB", "20m", "00-00", "VARA HF", "GREEN"),
          ("S2", "BBB", "20m", "01-23", "VARA HF", "GREEN")]
    scn = scn_for(links, st, message_bytes=300_000)
    alone = sim.run(scn, 0, 1, arrivals=([0], [100.0]))
    both = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 3700.0]))
    d_alone = alone["_sessions"][0][1]
    assert both["interference"]["sessions_aborted"] == 0 and both["delivered"] == 2
    assert min(d for _, d in both["_sessions"]) >= d_alone - 1e-6
    assert max(d for _, d in both["_sessions"]) > 1.5 * d_alone


def test_no_matrix_cell_from_the_caller_country_means_no_interference_there():
    # S1 (BBB) is reached through the reverse cell only (BBB -> AAA), so it does not hear
    # AAA's callers; S2 (CCC) has a direct cell, so it hears operator 0's session at S1.
    # Only operator 1 (at S2) is disturbed: its session aborts, operator 0 delivers.
    links = [("BBB", "AAA", "20m", -7.5, 0.0, 1000), ("AAA", "CCC", "20m", -7.5, 0.0, 1000)]
    st = [("S1", "BBB", "20m", "00-00", "VARA HF", "GREEN"),
          ("S2", "CCC", "20m", "01-23", "VARA HF", "GREEN")]
    scn = scn_for(links, st, message_bytes=100_000, sinr_floor_db=-8.0)
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 3700.0]))
    assert r["interference"]["sessions_aborted"] == 1
    assert r["delivered_by_gateway_country"] == {"BBB": 1}
    # the other way round: S1 has the direct cell, S2 only the reverse one: now operator 0
    # hears operator 1's call at S1 and is the one that aborts
    links = [("AAA", "BBB", "20m", -7.5, 0.0, 1000), ("CCC", "AAA", "20m", -7.5, 0.0, 1000)]
    scn = scn_for(links, st, message_bytes=100_000, sinr_floor_db=-8.0)
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 3700.0]))
    assert r["interference"]["sessions_aborted"] == 1
    assert r["delivered_by_gateway_country"] == {"CCC": 1}


def test_certain_busy_detection_on_one_frequency_gives_no_collisions():
    data = make_data([("AAA", "BBB", "20m", 20.0, 3.0, 1000)],
                     [S1, ("S2", "BBB", "20m", "00-23", "VARA HF", "GREEN", 14_101_000)], {"AAA": 160})
    import random
    rnd = random.Random(5)
    ts = sorted(rnd.uniform(0, 900) for _ in range(40))
    arr = (list(range(40)), ts)
    cfg = dict(interference=True, max_attempts=20, background_load=0.0)
    sure = sim.run(Scenario("AAA", data, plain_config(p_detect_busy=1.0, **cfg)), 0, 2, arrivals=arr)
    i = sure["interference"]
    assert i["calls_failed_collision"] == 0 and i["sessions_with_interference"] == 0
    assert i["sessions_aborted"] == 0
    assert sure["failed_attempts_by_cause"]["collision"] == 0
    assert sure["failed_attempts_by_cause"]["interference"] == 0
    assert sure["failed_attempts_by_cause"]["channel_busy_heard"] > 0
    assert sure["delivered"] + sure["dropped"] + sure["unfinished_at_end"] == 40
    deaf = sim.run(Scenario("AAA", data, plain_config(p_detect_busy=0.0, **cfg)), 0, 2, arrivals=arr)
    assert deaf["interference"]["calls_failed_collision"] > 0
    assert deaf["failed_attempts_by_cause"]["channel_busy_heard"] == 0
    # (one station on one frequency: every transmission overlaps every other)


def test_attempts_and_messages_are_conserved_with_the_hypothesis_on(real_data):
    cfg = Config(**{**DRILL, "operators": 400}, interference=True)
    r = sim.run(Scenario("PRI", real_data, cfg), 14, 3)
    assert r["delivered"] + r["dropped"] + r["unfinished_at_end"] == r["offered"]
    # every attempt ends as a failure when it starts, a collision, or a session; an aborted
    # session was an attempt that became a session, and then also failed with "interference"
    f = r["failed_attempts_by_cause"]
    assert r["attempts"] == sum(f.values()) - f["interference"] + r["sessions_started"]
    assert set(r["failed_attempts_by_cause"]) == set(itf.ALL_CAUSES)
    assert r["delivered"] == r["operator_outcomes"]["first_message_delivered_ever"]


# ---- determinism ---------------------------------------------------------------------------
def test_same_seed_same_result_with_the_hypothesis_on(real_data):
    cfg = Config(**DRILL, interference=True)
    a = sim.run(Scenario("PRI", real_data, cfg), 14, 7)
    b = sim.run(Scenario("PRI", real_data, cfg), 14, 7)
    assert a == b
    assert a != sim.run(Scenario("PRI", real_data, cfg), 14, 8)
    assert a["interference"]["calls_transmitted"] > 0


def test_pinned_interference_run(real_data):
    r = sim.run(Scenario("PRI", real_data, Config(**DRILL, interference=True)), 14, 1)
    assert (r["delivered"], r["dropped"], r["attempts"]) == (200, 0, 484)
    assert r["interference"] == {"calls_transmitted": 354, "calls_not_made_channel_busy_heard": 130,
                                 "calls_failed_collision": 17, "sessions_with_interference": 98,
                                 "sessions_aborted": 13}


def test_sweep_jobs_1_equals_jobs_n_with_the_hypothesis_on(tmp_path):
    conf = tmp_path / "on.json"
    conf.write_text(json.dumps({"interference": True}))
    outs = []
    for j in (1, 3):
        d = tmp_path / f"j{j}"
        assert main(["sweep", "--country", "PRI", "--operators", "300", "--window-hours", "2",
                     "--duration-hours", "6", "--messages-per-operator", "1", "--hour", "14",
                     "--runs", "6", "--jobs", str(j), "--config", str(conf), "--out", str(d)]) == 0
        data = json.loads(next(d.glob("*.json")).read_text())
        data.pop("seconds")
        outs.append(data)
    assert outs[0] == outs[1]
    assert "message_transfer" in outs[0]["summary"] and "interference_mean_per_run" in outs[0]["summary"]
    assert "collision" in outs[0]["summary"]["mean_failed_attempt_share_by_cause"]


def test_frequencies_command_runs(tmp_path, capsys):
    assert main(["frequencies", "--country", "PRI", "--hour", "14", "--duration-hours", "6",
                 "--operators", "10", "--out", str(tmp_path)]) == 0
    assert "station pairs" in capsys.readouterr().out
