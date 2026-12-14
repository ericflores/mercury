import json
import math
import random

import pytest

from conftest import make_data, plain_config
from emergency_sim import sim
from emergency_sim.cli import main
from emergency_sim.config import Config
from emergency_sim.data import parse_hours
from emergency_sim.iso_map import SPANISH_TO_ISO3, map_names
from emergency_sim.scenario import Link, Scenario, connect_probability


# ---- hours_utc parser -------------------------------------------------------
def on(spec):
    return [h for h, v in enumerate(parse_hours(spec)) if v]


def test_hours_all_day():
    assert on("00-23") == list(range(24))


def test_hours_simple_range_is_inclusive():
    assert on("08-19") == list(range(8, 20))


def test_hours_wraparound():
    assert on("16-02") == [0, 1, 2] + list(range(16, 24))
    assert on("23-13") == list(range(0, 14)) + [23]


def test_hours_comma_lists():
    assert on("00-01,14-23") == [0, 1] + list(range(14, 24))
    assert on("22-23,00-07") == list(range(0, 8)) + [22, 23]


def test_hours_end_before_start_by_one_is_whole_day():
    assert on("09-08") == list(range(24))


def test_hours_single_hour_and_bad_input():
    assert on("05-05") == [5]
    for bad in ("", "25-03", "8", "aa-bb", "00-24", "00-01;03-04"):
        with pytest.raises(ValueError):
            parse_hours(bad)
    with pytest.raises(ValueError):
        parse_hours(None)


def test_every_hours_value_of_the_real_channel_list_parses(real_data):
    for spec in real_data.channels["hours_utc"].unique():
        assert any(parse_hours(spec))


# ---- country mapping ----------------------------------------------------------
def test_country_mapping_is_complete(real_data):
    _, missing = map_names(real_data.amateurs["pais"])
    assert missing == []
    assert real_data.unmapped_countries == []
    assert real_data.amateurs["iso3"].notna().all()
    assert len(real_data.amateurs) == 73


def test_country_mapping_values_are_sane():
    codes = list(SPANISH_TO_ISO3.values())
    assert len(codes) == len(set(codes)) == 73
    assert all(len(c) == 3 and c.isupper() for c in codes)
    _, missing = map_names(["Atlantida"])
    assert missing == ["Atlantida"]


# ---- a scenario whose answer is known by hand ----------------------------------
def tiny(cfg=None, active=4, links=None, stations=None):
    links = links if links is not None else [("AAA", "BBB", "20m", 20.0, 0.0, 1000)]
    stations = stations if stations is not None else [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN")]
    data = make_data(links, stations, {"AAA": active})
    cfg = cfg or plain_config()
    return Scenario("AAA", data, cfg)


def test_one_client_one_station_probability_one_fixed_rate():
    scn = tiny()
    assert scn.n_operators == 1
    res = sim.run(scn, start_hour=7, seed=3, arrivals=([0], [100.0]))
    # 20 dB row of the rate table: empty session 41.6 s, a 1024-byte send adds
    # 55.6 - 41.6 = 14.0 s, so 1000 bytes take 1000 / (1024 / 14.0) s.
    session = 41.6 + 1000 / (1024 / 14.0)
    assert res["offered"] == res["delivered"] == 1
    assert res["dropped"] == res["unfinished_at_end"] == 0
    assert res["attempts"] == 1 and res["sessions_started"] == 1
    assert res["delivered_by_gateway_country"] == {"BBB": 1}
    assert res["delivered_by_band"] == {"20m": 1}
    end = 100.0 + 30.0 + session
    assert res["delivered_by_hour_since_start"][int(end // 3600)] == 1
    assert res["gateway_utilisation_by_country"]["BBB"] == pytest.approx((30.0 + session) / 86400.0)


def test_message_arriving_during_a_session_waits_for_the_next_one():
    cfg = plain_config(messages_per_operator_day=2)
    scn = tiny(cfg)
    res = sim.run(scn, 0, 1, arrivals=([0, 0], [100.0, 110.0]))
    # the second message arrives at 110 s, after the attempt of the first (at
    # 100 s) took the queue: it is carried by a second session
    assert res["delivered"] == 2
    assert res["sessions_started"] == 2


def test_two_messages_queued_before_the_attempt_go_together():
    cfg = plain_config(messages_per_operator_day=2)
    scn = tiny(cfg)
    # arrive at the same instant: both queued when the attempt starts
    res = sim.run(scn, 0, 1, arrivals=([0, 0], [100.0, 100.0]))
    assert res["delivered"] == 2 and res["sessions_started"] == 1


def test_session_past_the_horizon_is_not_delivered():
    scn = tiny()
    res = sim.run(scn, 0, 1, arrivals=([0], [86399.0]))
    assert res["delivered"] == 0 and res["unfinished_at_end"] == 1


def test_link_below_connect_threshold_never_connects():
    scn = tiny(links=[("AAA", "BBB", "20m", -30.0, 0.0, 1000)])
    res = sim.run(scn, 0, 1, arrivals=([0], [10.0]))
    assert res["delivered"] == 0
    assert res["dropped"] == 1
    assert res["attempts"] == 20
    assert res["dropped_messages_by_last_cause"]["no_path_data"] == 0


# ---- zero supply / no path ------------------------------------------------------
def test_zero_gateways_gives_zero_delivered():
    scn = tiny(stations=[])
    assert scn.n_stations == 0
    res = sim.run(scn, 5, 1)
    assert res["delivered"] == 0 and res["offered"] == 1 and res["dropped"] == 1
    assert res["failed_attempts_by_cause"]["no_station_open"] == 20


def test_no_path_data_gives_zero_delivered():
    scn = tiny(links=[("XXX", "YYY", "20m", 10.0, 1.0, 1000)])
    res = sim.run(scn, 5, 1)
    assert res["delivered"] == 0
    assert res["failed_attempts_by_cause"]["no_path_data"] == 20
    assert scn.supply["share_channel_hours_without_path_data"] == 1.0


def test_low_spot_cell_is_ignored_and_reverse_cell_is_used():
    # direct cell has 10 spots (< 50): ignored; reverse cell is used, and flagged
    scn = tiny(links=[("AAA", "BBB", "20m", 20.0, 0.0, 10), ("BBB", "AAA", "20m", 20.0, 0.0, 500)])
    lk = scn.link("BBB", "20m", 3)
    assert lk is not None and lk.source == "reverse"
    assert scn.supply["channel_hours_using_reverse_cell"] == 24
    scn2 = tiny(links=[("AAA", "BBB", "20m", 20.0, 0.0, 10)])
    assert scn2.link("BBB", "20m", 3) is None


def test_station_status_and_family_filters():
    st = [("S1", "BBB", "20m", "00-23", "VARA HF", "RED"),
          ("S2", "BBB", "20m", "00-23", "PACTOR", "GREEN")]
    assert tiny(stations=st).n_stations == 1
    assert tiny(plain_config(mode_families=["VARA HF"]), stations=st).n_stations == 0


def test_one_session_at_a_time_per_station_across_channels():
    st = [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN"),
          ("S1", "BBB", "40m", "00-23", "VARA HF", "GREEN")]
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000), ("AAA", "BBB", "40m", 20.0, 0.0, 1000)]
    scn = tiny(stations=st, links=links)
    assert scn.n_stations == 1
    cfg = plain_config(max_attempts=1)
    scn = tiny(cfg, active=8, stations=st, links=links)
    assert scn.n_operators == 2
    res = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 101.0]))
    assert res["delivered"] == 1 and res["dropped"] == 1
    assert res["failed_attempts_by_cause"]["busy"] == 1


# ---- connect probability is monotone in power ----------------------------------
def test_connect_probability_monotone_in_power_offset():
    data = make_data([("AAA", "BBB", "20m", -22.0, 4.0, 1000)],
                     [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN")], {"AAA": 4})
    ps = []
    for off in (0, 5, 10, 15, 17, 20, 25, 30):
        scn = Scenario("AAA", data, Config.from_dict({"power_offset_db": off}))
        lk = scn.link("BBB", "20m", 0)
        ps.append(connect_probability(lk, scn.threshold))
    assert all(a <= b for a, b in zip(ps, ps[1:]))
    assert ps[0] < 0.2 and ps[-1] > 0.99
    # std 0 is a step
    assert connect_probability(Link(0.0, 0.0, 1, "direct", 1.0), -11.1) == 1.0
    assert connect_probability(Link(-20.0, 0.0, 1, "direct", 1.0), -11.1) == 0.0
    assert connect_probability(Link(-11.1, 3.0, 1, "direct", 1.0), -11.1) == pytest.approx(0.5)


def test_delivered_count_does_not_fall_with_more_power(real_data):
    cfg = Config.from_dict({"hf_capable_fraction": 0.05})
    out = []
    for off in (7.0, 27.0):
        scn = Scenario("CUB", real_data, cfg.replace(power_offset_db=off))
        out.append(sum(sim.run(scn, 14, s)["delivered"] for s in range(1, 6)))
    assert out[0] <= out[1]


# ---- own gateways are never used ------------------------------------------------
def test_disaster_country_gateways_are_never_used(real_data):
    for iso3 in ("USA", "JPN"):
        n_own = int((real_data.channels["country_iso3"] == iso3).sum())
        assert n_own > 0
        cfg = Config.from_dict({"hf_capable_fraction": 0.02})
        scn = Scenario(iso3, real_data, cfg)
        assert iso3 not in scn.st_country
        res = sim.run(scn, 14, 1)
        assert iso3 not in res["delivered_by_gateway_country"]
        assert iso3 not in res["gateway_utilisation_by_country"]


def test_synthetic_own_gateway_is_excluded():
    st = [("OWN", "AAA", "20m", "00-23", "VARA HF", "GREEN")]
    scn = tiny(stations=st, links=[("AAA", "AAA", "20m", 30.0, 0.0, 9999)])
    assert scn.n_stations == 0
    assert sim.run(scn, 0, 1)["delivered"] == 0


# ---- determinism ----------------------------------------------------------------
def test_same_seed_same_result(real_data):
    cfg = Config.from_dict({"hf_capable_fraction": 0.05})
    scn = Scenario("DEU", real_data, cfg)
    a = sim.run(scn, 9, 42)
    b = sim.run(scn, 9, 42)
    c = sim.run(Scenario("DEU", real_data, cfg), 9, 42)
    assert a == b == c
    assert sim.run(scn, 9, 43) != a


# ---- CLI --------------------------------------------------------------------------
def test_cli_errors_clearly_without_licences(capsys):
    rc = main(["run", "--country", "PRI", "--hour", "3"])
    assert rc == 2
    assert "--licences" in capsys.readouterr().err


def test_cli_run_with_licences_and_out_dir(tmp_path, capsys):
    cfgfile = tmp_path / "c.json"
    cfgfile.write_text(json.dumps({"hf_capable_fraction": 0.1}))
    rc = main(["run", "--country", "PRI", "--licences", "1000", "--hour", "14", "--seed", "1",
               "--config", str(cfgfile), "--out", str(tmp_path / "o")])
    assert rc == 0
    files = sorted(p.name for p in (tmp_path / "o").iterdir())
    assert files == ["run_PRI_h14_s1.json", "run_PRI_h14_s1.txt"]
    res = json.loads((tmp_path / "o" / files[0]).read_text())
    assert res["operators"] == 20          # 1000 * 0.2 * 0.1
    assert res["offered"] == 40
    assert res["delivered"] + res["dropped"] + res["unfinished_at_end"] == 40


def test_config_rejects_unknown_key():
    with pytest.raises(ValueError):
        Config.from_dict({"nonsense": 1})
    with pytest.raises(ValueError):
        Config.from_dict({"arrival_profile_local": [1.0] * 24})   # no utc offset


def test_arrival_profile_concentrates_arrivals():
    cfg = plain_config(messages_per_operator_day=1, arrival_profile_local=[0.0] * 23 + [1.0],
                       utc_offset_hours=0)
    scn = tiny(cfg, active=400)
    import numpy as np
    ops, t = sim.draw_arrivals(scn, 0, np.random.default_rng(1))
    assert len(t) == 100 and (t >= 23 * 3600).all() and (t < 86400).all()


# ---- gateway choice rule ----------------------------------------------------------
def test_default_choice_rule_is_weighted_all():
    assert Config().choice_rule == "weighted_all"
    assert Config().top_k == 3
    with pytest.raises(ValueError):
        Config.from_dict({"choice_rule": "nearest"})


def test_hand_computed_scenario_passes_under_both_rules():
    for rule in ("weighted_all", "top_k"):
        scn = tiny(plain_config(choice_rule=rule))
        res = sim.run(scn, start_hour=7, seed=3, arrivals=([0], [100.0]))
        assert res["delivered"] == 1 and res["attempts"] == 1


def test_weighted_choice_follows_the_score_and_skips_stations_without_path():
    # BBB: strong link (high score); CCC: weak but connecting; DDD: no matrix
    # cell at all (has a channel, no path); AAA: the disaster country itself.
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000), ("AAA", "CCC", "20m", -5.0, 0.0, 1000)]
    st = [("B1", "BBB", "20m", "00-23", "VARA HF", "GREEN"),
          ("C1", "CCC", "20m", "00-23", "VARA HF", "GREEN"),
          ("D1", "DDD", "20m", "00-23", "VARA HF", "GREEN"),
          ("A1", "AAA", "20m", "00-23", "VARA HF", "GREEN")]
    scn = tiny(plain_config(), links=links, stations=st)
    plan = scn.plans[5]
    assert sorted(scn.st_ssid[i] for i in plan.w_station) == ["B1", "C1"]
    sb = next(t.score for t in plan.tiers if t.country == "BBB")
    sc = next(t.score for t in plan.tiers if t.country == "CCC")
    assert sb > sc > 0
    rng = random.Random(11)
    n = 20000
    cnt = {"B1": 0, "C1": 0}
    for _ in range(n):
        i, tier = scn.pick(5, rng)
        cnt[scn.st_ssid[i]] += 1       # would KeyError on D1 or A1
        assert tier.country == scn.st_country[i]
    assert cnt["B1"] / n == pytest.approx(sb / (sb + sc), abs=0.01)


def test_weighted_station_with_two_bands_uses_its_best_band_once():
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000), ("AAA", "BBB", "40m", -5.0, 0.0, 1000)]
    st = [("B1", "BBB", "20m", "00-23", "VARA HF", "GREEN"),
          ("B1", "BBB", "40m", "00-23", "ARDOP", "GREEN")]
    scn = tiny(plain_config(), links=links, stations=st)
    plan = scn.plans[0]
    assert len(plan.w_station) == 1 and plan.w_tier[0].band == "20m"


def test_weighted_never_uses_disaster_country_or_pathless_stations_real_data(real_data):
    cfg = Config.from_dict({"hf_capable_fraction": 0.02})
    scn = Scenario("JPN", real_data, cfg)
    rng = random.Random(5)
    for h in range(24):
        plan = scn.plans[h]
        for i, t in zip(plan.w_station, plan.w_tier):
            assert scn.st_country[i] != "JPN"
            assert i in t.stations and scn.link(scn.st_country[i], t.band, h) is not None
        for _ in range(200):
            p = scn.pick(h, rng)
            if p is None:
                assert not plan.w_station
                continue
            i, t = p
            assert scn.st_country[i] != "JPN"
            assert scn.link(scn.st_country[i], t.band, h) is not None


def test_top_k_rule_reproduces_the_previous_default_numbers(real_data):
    # numbers saved by the earlier version of this tool, whose only rule was
    # top_k = 3 (results/sweep_*_200runs_s1.json, seed 1, start hour 13 UTC)
    for iso3, expect in (("JPN", 6467), ("GBR", 1733)):
        cfg = Config.from_dict({"choice_rule": "top_k"})
        scn = Scenario(iso3, real_data, cfg)
        assert sim.run(scn, 13, 1)["delivered"] == expect


def test_weighted_all_is_deterministic_and_differs_from_top_k(real_data):
    cfg = Config.from_dict({"hf_capable_fraction": 0.05})
    a = sim.run(Scenario("DEU", real_data, cfg), 9, 42)
    b = sim.run(Scenario("DEU", real_data, cfg), 9, 42)
    assert a == b
    k = sim.run(Scenario("DEU", real_data, cfg.replace(choice_rule="top_k")), 9, 42)
    assert k["delivered"] != a["delivered"] or k["stations_used"] != a["stations_used"]


def test_sweep_jobs_1_equals_jobs_n(tmp_path):
    outs = []
    for j in (1, 3):
        d = tmp_path / f"j{j}"
        assert main(["sweep", "--country", "ARE", "--runs", "6", "--jobs", str(j),
                     "--out", str(d)]) == 0
        f = next(d.glob("*.json"))
        data = json.loads(f.read_text())
        data.pop("seconds")
        outs.append(data)
    assert outs[0] == outs[1]


# ---- drill / burst mode and per-operator outcomes ----------------------------------
def test_existing_default_numbers_are_unchanged(real_data):
    # pinned before the drill options and the per-operator tracking existed
    # (default config, start hour 13 UTC, seed 1)
    r = sim.run(Scenario("JPN", real_data, Config()), 13, 1)
    assert (r["delivered"], r["dropped"], r["unfinished_at_end"], r["attempts"]) == (31906, 305, 289, 133836)
    assert sim.run(Scenario("GBR", real_data, Config()), 13, 1)["delivered"] == 8557


def test_new_options_default_to_off():
    c = Config()
    assert c.operators is None and c.window_hours is None and c.horizon_hours == 24
    for bad in ({"operators": 0}, {"window_hours": 0}, {"window_hours": 25},
                {"window_hours": 1, "arrival_profile_local": [1.0] * 24, "utc_offset_hours": 0}):
        with pytest.raises(ValueError):
            Config.from_dict(bad)


def test_operators_override_replaces_licence_estimate_and_ignores_the_table():
    scn = tiny(plain_config(operators=37), active=4)
    assert scn.n_operators == 37 and "--operators 37" in scn.demand_source
    # a country absent from the demand table works with --operators
    data = make_data([("AAA", "BBB", "20m", 20.0, 0.0, 1000)],
                     [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN")], {})
    assert Scenario("PRI", data, plain_config(operators=5)).n_operators == 5


def test_window_hours_limits_arrivals_and_leaves_default_stream_alone():
    import numpy as np
    scn = tiny(plain_config(messages_per_operator_day=2, operators=300, window_hours=2), active=4)
    ops, t = sim.draw_arrivals(scn, 0, np.random.default_rng(1))
    assert len(t) == 600 and t.min() >= 0 and t.max() < 2 * 3600
    assert set(ops) == set(range(300))
    base = tiny(plain_config(messages_per_operator_day=2, operators=300), active=4)
    _, t0 = sim.draw_arrivals(base, 0, np.random.default_rng(1))
    assert t0.max() > 2 * 3600          # without a window they spread over 24 h


def test_duration_and_messages_per_operator_via_cli(tmp_path):
    out = tmp_path / "o"
    assert main(["run", "--country", "PRI", "--operators", "40", "--messages-per-operator", "3",
                 "--window-hours", "1", "--duration-hours", "4", "--hour", "14", "--seed", "2",
                 "--out", str(out)]) == 0
    res = json.loads(next(out.glob("*.json")).read_text())
    assert res["operators"] == 40 and res["offered"] == 120
    assert len(res["delivered_by_hour_since_start"]) == 4
    assert res["config"]["window_hours"] == 1 and res["config"]["horizon_hours"] == 4
    assert "_per_operator" not in res
    assert "per operator" in next(out.glob("*.txt")).read_text()


def test_cli_operators_with_random_is_an_error(capsys):
    assert main(["run", "--random", "--operators", "10"]) == 2
    assert "--operators" in capsys.readouterr().err


def test_operator_outcome_delivered_hand_computed():
    scn = tiny(plain_config(), active=8)          # two operators; one link, 20 dB, never fails
    r = sim.run(scn, 7, 3, arrivals=([0, 1], [100.0, 5000.0]))
    o = r["operator_outcomes"]
    assert o["operators_with_messages"] == 2 and o["first_message_delivered_ever"] == 2
    assert o["nothing_delivered"] == 0
    assert r["_per_operator"]["attempts"] == [1, 1]
    T = scn.rates.session_seconds(20.0, 1000, "session", "step_down")
    assert r["_per_operator"]["wait_seconds"][0] == pytest.approx(30.0 + T)
    assert o["first_message_delivered_within_hours"]["1"] == 2


def test_operator_outcome_out_of_attempts_names_the_last_cause():
    # the only gateway is open 00-01 UTC; the operator starts at 07:00
    st = [("S1", "BBB", "20m", "00-01", "VARA HF", "GREEN")]
    scn = tiny(plain_config(), stations=st)
    r = sim.run(scn, 7, 3, arrivals=([0], [10.0]))
    o = r["operator_outcomes"]
    assert o["nothing_delivered"] == 1 and o["first_message_never_delivered"] == 1
    assert o["nothing_delivered_by_end_state"]["out_of_attempts"] == 1
    assert o["nothing_delivered_by_last_failure_cause"]["no_station_open"] == 1
    assert r["dropped"] == 1


def test_operator_outcome_still_trying_and_unfinished_session():
    st = [("S1", "BBB", "20m", "00-01", "VARA HF", "GREEN")]
    scn = tiny(plain_config(max_attempts=10 ** 6, horizon_hours=1), stations=st)
    o = sim.run(scn, 7, 3, arrivals=([0], [10.0]))["operator_outcomes"]
    assert o["nothing_delivered_by_end_state"]["still_trying_at_end"] == 1
    # a session that cannot end inside a 1 minute horizon
    scn2 = tiny(plain_config(horizon_hours=1))
    r2 = sim.run(scn2, 7, 3, arrivals=([0], [3590.0]))
    assert r2["operator_outcomes"]["nothing_delivered_by_end_state"]["session_unfinished_at_end"] == 1
    assert r2["operator_outcomes"]["nothing_delivered_by_last_failure_cause"]["none"] == 1


def test_operator_outcome_first_message_dropped_but_later_one_delivered_counts_as_never():
    # station closed at 07, opens at 08; operator drops its first message after
    # 20 attempts (about 50 min) and a second message arrives at 08:30
    st = [("S1", "BBB", "20m", "08-23", "VARA HF", "GREEN")]
    scn = tiny(plain_config(messages_per_operator_day=2), stations=st)
    r = sim.run(scn, 7, 3, arrivals=([0, 0], [10.0, 3600.0 * 1.5]))
    o = r["operator_outcomes"]
    assert o["first_message_never_delivered"] == 1
    assert o["nothing_delivered"] == 0 and r["delivered"] == 1 and r["dropped"] == 1


def test_operator_counts_are_consistent_in_a_real_run(real_data):
    cfg = Config.from_dict({"operators": 300, "window_hours": 2, "horizon_hours": 6,
                            "messages_per_operator_day": 1})
    r = sim.run(Scenario("PRI", real_data, cfg), 14, 5)
    o = r["operator_outcomes"]
    w = o["first_message_delivered_within_hours"]
    assert o["operators_with_messages"] == 300
    assert w["1"] <= w["3"] <= w["6"] == w["12"] == w["24"] <= o["first_message_delivered_ever"]
    assert o["first_message_delivered_ever"] + o["first_message_never_delivered"] == 300
    assert o["nothing_delivered"] == o["first_message_never_delivered"]    # one message each
    assert sum(o["nothing_delivered_by_end_state"].values()) == o["nothing_delivered"]
    assert sum(o["nothing_delivered_by_last_failure_cause"].values()) == o["nothing_delivered"]
    assert r["delivered"] == o["first_message_delivered_ever"]


def test_drill_sweep_jobs_1_equals_jobs_n(tmp_path):
    outs = []
    for j in (1, 3):
        d = tmp_path / f"j{j}"
        assert main(["sweep", "--country", "PRI", "--operators", "60", "--window-hours", "2",
                     "--duration-hours", "6", "--messages-per-operator", "1", "--hour", "14",
                     "--runs", "6", "--jobs", str(j), "--out", str(d)]) == 0
        data = json.loads(next(d.glob("*.json")).read_text())
        data.pop("seconds")
        outs.append(data)
    assert outs[0] == outs[1]
    assert outs[0]["summary"]["operator_outcomes"]["operators_with_messages_total"] == 360


def test_utilisation_uses_the_simulated_span_not_24_hours():
    # one always-open station; one operator whose session of T s runs in a 2 h span
    scn = tiny(plain_config(horizon_hours=2))
    r = sim.run(scn, 7, 3, arrivals=([0], [100.0]))
    T = scn.rates.session_seconds(20.0, 1000, "session", "step_down")
    assert r["gateway_utilisation_overall"] == pytest.approx((30.0 + T) / 7200.0)
    assert r["busiest_station_busy_share_of_24h"] == pytest.approx((30.0 + T) / 7200.0)
