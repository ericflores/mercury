"""access_mode: "oracle" (the simulator as it was), "legacy" (a user of today) and
"calling" (proposal 40).  Hand-checkable scenarios first, then the properties the
comparison rests on (paired lists, determinism, nothing changes when it is off)."""
import json

import numpy as np
import pytest

from conftest import make_data, plain_config
from emergency_sim import access, sim
from emergency_sim.cli import main
from emergency_sim.config import LIST_AGES, Config
from emergency_sim.iso_map import CONTINENT, SPANISH_TO_ISO3
from emergency_sim.geo import COUNTRY_LATLON
from emergency_sim.scenario import Scenario

DRILL = dict(operators=200, messages_per_operator_day=1, window_hours=2, horizon_hours=6)


def scen(cfg, links, stations, active=4):
    return Scenario("AAA", make_data(links, stations, {"AAA": active}), cfg)


L1 = [("AAA", "BBB", "20m", 20.0, 0.0, 1000)]
S1 = [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN")]
L2 = [("AAA", "BBB", "20m", 20.0, 0.0, 1000), ("AAA", "CCC", "20m", 0.0, 0.0, 1000)]
S2 = [("S1", "BBB", "20m", "00-23", "VARA HF", "GREEN"), ("S2", "CCC", "20m", "00-23", "VARA HF", "GREEN")]
SESSION_20DB_1000B = 41.6 + 1000 / (1024 / 14.0)        # as test_model: the 20 dB row of the rate table


def calling_cfg(**kw):
    base = dict(access_mode="calling", p_gateways_hear=1.0, answer_jitter_seconds=0.0,
                p_clients_hear=0.0, list_down_fraction=0.0, list_missing_fraction=0.0)
    base.update(kw)
    return plain_config(**base)


def legacy_cfg(**kw):
    base = dict(access_mode="legacy", list_down_fraction=0.0, list_missing_fraction=0.0)
    base.update(kw)
    return plain_config(**base)


# ---- off by default, and then nothing changes -----------------------------------------------
def test_access_options_default_to_oracle_and_the_old_behaviour():
    c = Config()
    assert c.access_mode == "oracle" and c.region == "all" and c.list_age == "fresh"
    assert c.reach_probability is None and c.known_reach is False and c.max_messages_per_session is None
    assert (c.p_band_knowledge, c.p_hear_busy, c.knock_seconds, c.move_seconds, c.knock_timeout_seconds) \
        == (0.7, 0.3, 0.8, 5.0, 15.0)
    assert (c.answer_min_seconds, c.answer_max_seconds) == (0.3, 10.0)
    for bad in ({"access_mode": "psychic"}, {"list_age": "year"}, {"region": "planet"},
                {"p_band_knowledge": 1.5}, {"p_hear_busy": -0.1}, {"list_down_fraction": 1.0},
                {"answer_max_seconds": 0.1}, {"knock_seconds": 0}, {"max_messages_per_session": 0},
                {"reach_probability": 0.5}, {"origin_lat_lon": [1.0]}, {"p_gateways_hear": 2}):
        with pytest.raises(ValueError):
            Config.from_dict(bad)


def test_oracle_ignores_every_access_number_and_its_results_are_pinned(real_data):
    base = sim.run(Scenario("PRI", real_data, Config(**DRILL)), 14, 1)
    odd = Config(**DRILL, list_age="month", list_down_fraction=0.9, list_missing_fraction=0.5,
                 p_band_knowledge=0.0, distance_noise_sigma=9.0, p_hear_busy=1.0, region="continent",
                 knock_seconds=9.0, move_seconds=60.0, answer_max_seconds=99.0, p_gateways_hear=0.0,
                 max_messages_per_session=1, known_reach=True, busy_notice_seconds=50.0)
    assert sim.run(Scenario("PRI", real_data, odd), 14, 1) == base
    assert "access" not in base and "_message_delays" not in base
    assert tuple(base["failed_attempts_by_cause"]) == sim.CAUSES


def test_oracle_numbers_pinned_before_the_access_modes_existed(real_data):
    # (country, hour, seed, config) -> (delivered, dropped, unfinished, attempts), taken from the
    # code before access.py existed; with interference off and on
    drill = dict(messages_per_operator_day=1, window_hours=2, horizon_hours=6)
    cases = [
        (dict(operators=1000, **drill), (1000, 0, 0, 1969)),
        (dict(operators=5000, **drill), (4045, 955, 0, 50581)),
        (dict(operators=1000, interference=True, **drill), (837, 163, 0, 9523)),
        (dict(operators=5000, interference=True, **drill), (905, 4095, 0, 90822)),
    ]
    for (kw, want), seed in zip(cases, (1, 4, 2, 3)):
        r = sim.run(Scenario("PRI", real_data, Config(**kw)), 14, seed)
        assert (r["delivered"], r["dropped"], r["unfinished_at_end"], r["attempts"]) == want


def test_oracle_24_hour_pins_unchanged(real_data):
    r = sim.run(Scenario("JPN", real_data, Config()), 13, 1)
    assert (r["delivered"], r["dropped"], r["unfinished_at_end"], r["attempts"]) == (31906, 305, 289, 133836)
    r = sim.run(Scenario("ARE", real_data, Config()), 5, 3)
    assert (r["delivered"], r["dropped"], r["attempts"]) == (117, 31, 968)


# ---- the list ages come from the data notes ---------------------------------------------------
def test_list_age_fractions_are_the_arithmetic_of_the_data_notes():
    fresh, week, month = (LIST_AGES[k][0] for k in ("fresh", "week", "month"))
    assert fresh == pytest.approx((325 - 314) / 325)          # 325 SSIDs at 48 h, 314 at 6 h
    assert month == pytest.approx((359 - 204) / 359)          # K3JSJ 11 Nov 359 against 204 live on 4 Dec
    assert week == pytest.approx(fresh + (month - fresh) * (7 - 2) / (23 - 2))   # interpolation
    assert fresh < week < month
    assert round(100 * fresh, 1) == 3.4 and round(100 * week, 1) == 12.9 and round(100 * month, 1) == 43.2
    assert all(m == 0.0 for _, m in LIST_AGES.values())        # not derivable from the notes
    assert Config(list_age="month").list_fractions() == LIST_AGES["month"]
    assert Config(list_age="month", list_down_fraction=0.1, list_missing_fraction=0.2).list_fractions() == (0.1, 0.2)


def test_continent_and_position_tables_cover_every_country_of_the_data(real_data):
    want = set(SPANISH_TO_ISO3.values()) | set(real_data.channels["country_iso3"].unique())
    assert want <= set(CONTINENT) and want <= set(COUNTRY_LATLON)
    assert set(CONTINENT.values()) == {"NA", "SA", "EU", "AS", "AF", "OC"}


# ---- paired down and missing sets ---------------------------------------------------------------
def test_down_and_missing_sets_depend_on_the_seed_and_the_fractions_only():
    cfg = Config(list_age="month", list_missing_fraction=0.1)
    d1, m1 = access.draw_lists(300, cfg, 7)
    for mode in ("legacy", "calling", "oracle"):
        d2, m2 = access.draw_lists(300, cfg.replace(access_mode=mode, region="continent", p_hear_busy=0.9), 7)
        assert (d1 == d2).all() and (m1 == m2).all()
    assert int(d1.sum()) == round(LIST_AGES["month"][0] * 300) and int(m1.sum()) == 30
    assert not (d1 & m1).any()                                  # disjoint
    d3, _ = access.draw_lists(300, cfg, 8)
    assert (d1 != d3).any()


def test_legacy_and_calling_runs_of_one_seed_report_the_same_sets(real_data):
    kw = dict(operators=60, messages_per_operator_day=1, window_hours=1, horizon_hours=3,
              list_age="week", list_missing_fraction=0.1)
    a = sim.run(Scenario("PRI", real_data, Config(access_mode="legacy", **kw)), 14, 5)["access"]
    b = sim.run(Scenario("PRI", real_data, Config(access_mode="calling", **kw)), 14, 5)["access"]
    c = sim.run(Scenario("PRI", real_data, Config(access_mode="calling", region="continent", **kw)), 14, 5)["access"]
    assert a["list_digest"] == b["list_digest"] == c["list_digest"]
    assert a["stations_down"] == b["stations_down"] and a["stations_missing_from_list"] > 0
    d = sim.run(Scenario("PRI", real_data, Config(access_mode="legacy", **kw)), 14, 6)["access"]
    assert d["list_digest"] != a["list_digest"]


def test_the_three_modes_see_the_same_messages(real_data):
    kw = dict(operators=80, messages_per_operator_day=1, window_hours=1, horizon_hours=3)
    offs = [sim.run(Scenario("PRI", real_data, Config(access_mode=m, **kw)), 14, 3)["offered"]
            for m in ("oracle", "legacy", "calling")]
    assert offs[0] == offs[1] == offs[2] == 80


# ---- legacy ---------------------------------------------------------------------------------------
def test_legacy_with_one_station_and_a_perfect_list_is_the_oracle():
    arr = ([0], [100.0])
    o = sim.run(scen(plain_config(), L1, S1), 7, 3, arrivals=arr)
    g = sim.run(scen(legacy_cfg(), L1, S1), 7, 3, arrivals=arr)
    for k in ("delivered", "dropped", "unfinished_at_end", "attempts", "sessions_started",
              "delivered_by_gateway_country", "delivered_by_hour_since_start"):
        assert g[k] == o[k]
    assert g["_message_delays"] == [pytest.approx(30.0 + SESSION_20DB_1000B)]


def test_legacy_never_succeeds_with_a_down_station():
    cfg = legacy_cfg(list_down_fraction=0.999)               # the only station is down
    scn = scen(cfg, L1, S1)
    assert access.draw_lists(1, cfg, 1)[0].all()
    r = sim.run(scn, 0, 1, arrivals=([0], [100.0]))
    assert r["delivered"] == 0 and r["dropped"] == 1
    assert r["failed_attempts_by_cause"]["gateway_down"] == 20 and r["attempts"] == 20
    assert r["access"]["stations_down"] == 1
    # each failed call cost attempt_seconds of the operator's time
    assert r["access"]["wasted_client_seconds_by_cause"]["gateway_down"] == 20 * 30.0


def test_legacy_with_one_of_two_stations_down_serves_only_through_the_other():
    seen_down = 0
    for seed in range(1, 9):
        cfg = legacy_cfg(list_down_fraction=0.5)
        scn = scen(cfg, L2, S2, active=40)                   # 10 operators
        down, _ = access.draw_lists(2, cfg, seed)
        assert down.sum() == 1
        r = sim.run(scn, 0, seed, arrivals=(list(range(10)), [100.0 + i for i in range(10)]))
        up = "CCC" if down[0] else "BBB"
        assert set(r["delivered_by_gateway_country"]) <= {up}
        assert r["delivered"] > 0
        seen_down += r["failed_attempts_by_cause"]["gateway_down"]
    assert seen_down > 0                                     # the down one was called, in the blind


def test_stations_missing_from_the_list_serve_nobody_in_legacy_but_do_in_calling():
    arr = ([0], [100.0])
    kw = dict(list_missing_fraction=0.999)
    r = sim.run(scen(legacy_cfg(**kw), L1, S1), 0, 1, arrivals=arr)
    assert r["delivered"] == 0 and r["access"]["stations_missing_from_list"] == 1
    assert r["failed_attempts_by_cause"]["no_station_open"] == 20 and r["sessions_started"] == 0
    c = sim.run(scen(calling_cfg(**kw), L1, S1), 0, 1, arrivals=arr)
    assert c["delivered"] == 1 and c["delivered_by_gateway_country"] == {"BBB": 1}


def test_legacy_ranks_by_distance_not_by_link_quality():
    # the near station has the weak link, the far one the strong link
    links = [("AAA", "BBB", "20m", 5.0, 0.0, 1000), ("AAA", "CCC", "20m", 20.0, 0.0, 1000)]
    data = make_data(links, S2, {"AAA": 40})
    data.channels["lat"] = [1.0, 50.0]
    data.channels["lon"] = [1.0, 50.0]
    arr = (list(range(10)), [100.0 + 400 * i for i in range(10)])    # far apart: nobody is busy
    cfg = legacy_cfg(origin_lat_lon=[0.0, 0.0], distance_noise_sigma=0.0)
    r = sim.run(Scenario("AAA", data, cfg), 0, 1, arrivals=arr)
    assert r["delivered_by_gateway_country"] == {"BBB": 10}           # always the closest
    c = sim.run(Scenario("AAA", data, calling_cfg()), 0, 1, arrivals=arr)
    assert c["delivered_by_gateway_country"] == {"CCC": 10}           # the best heard answers first


def test_legacy_without_a_position_for_the_origin_is_an_error():
    data = make_data(L1, S1, {"ZZZ": 4})
    data.channels["lat"] = [10.0]
    data.channels["lon"] = [10.0]
    with pytest.raises(ValueError, match="origin_lat_lon"):
        sim.run(Scenario("ZZZ", data, legacy_cfg()), 0, 1)


def test_legacy_busy_gateway_is_noticed_only_with_probability_p_hear_busy():
    # two operators call one station at nearly the same time: the second finds it busy
    arr = ([0, 1], [100.0, 101.0])
    for p, noticed in ((1.0, 1), (0.0, 0)):
        cfg = legacy_cfg(p_hear_busy=p, max_attempts=1)
        r = sim.run(scen(cfg, L1, S1, active=8), 0, 1, arrivals=arr)
        assert r["failed_attempts_by_cause"]["busy"] == 1
        assert r["access"]["busy_noticed_not_called"] == noticed
        # a noticed busy gateway costs busy_notice_seconds (0), a call that was made costs attempt_seconds
        assert r["access"]["wasted_client_seconds_by_cause"]["busy"] == (0.0 if noticed else 30.0)


def test_legacy_station_without_path_data_is_called_and_not_heard():
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000)]
    stations = S1 + [("S9", "ZZZ", "20m", "00-23", "VARA HF", "GREEN")]       # no cell for ZZZ
    data = make_data(links, stations, {"AAA": 4})
    r = sim.run(Scenario("AAA", data, legacy_cfg()), 0, 1, arrivals=([0], [100.0]))
    # the first pick is at random between the two listed stations; over seeds the unheard one is called
    heard = sum(sim.run(Scenario("AAA", data, legacy_cfg()), 0, s, arrivals=([0], [100.0]))
                ["failed_attempts_by_cause"]["not_heard"] for s in range(1, 9))
    assert heard > 0 and r["delivered"] == 1
    # a client that knows which gateways it reaches never calls it
    kn = sim.run(Scenario("AAA", data, legacy_cfg(known_reach=True)), 0, 1, arrivals=([0], [100.0]))
    assert kn["failed_attempts_by_cause"]["not_heard"] == 0 and kn["attempts"] == 1


# ---- calling: a hand-checked exchange -------------------------------------------------------------
def test_calling_the_better_heard_gateway_answers_first_and_the_other_stands_down():
    for stations in (S2, S2[::-1]):                          # not an artefact of the list order
        scn = scen(calling_cfg(), L2, stations)
        r = sim.run(scn, 0, 1, arrivals=([0], [100.0]))
        # knock 100 to 100.8; the 20 dB gateway answers after 0.3 s (t = 101.1, 1.86 s long), the
        # 0 dB gateway after 0.3 + 9.7 * 20 / 32 = 6.36 s: it hears the first answer and stands down.
        # CALL 0.7 s later (1.86 s), then the 5 s move: the session starts at 110.52.
        start = 101.1 + 1.86 + 0.7 + 1.86 + 5.0
        assert start == pytest.approx(110.52)
        assert r["delivered"] == 1 and r["delivered_by_gateway_country"] == {"BBB": 1}
        assert r["attempts"] == 1 and r["sessions_started"] == 1
        a = r["access"]
        assert a["answers_sent"] == 1 and a["knocks_with_double_grant"] == 0 and a["knocks_answered"] == 1
        assert r["_message_delays"] == [pytest.approx(start + SESSION_20DB_1000B - 100.0)]
        # the gateway is committed from the start of its answer to the end of the session plus the way back
        assert r["gateway_utilisation_by_country"]["BBB"] == pytest.approx(
            (start + SESSION_20DB_1000B + 5.0 - 101.1) / 86400.0)
        assert "CCC" not in r["gateway_utilisation_by_country"] or r["gateway_utilisation_by_country"]["CCC"] == 0
        # the calling channel carries the knock, the answer and the CALL
        assert a["calling_channels_used"] == 1
        assert a["calling_channel_occupancy_max"] == pytest.approx((0.8 + 1.86 + 1.86) / 86400.0)


def test_calling_double_grant_when_gateways_do_not_hear_each_other():
    scn = scen(calling_cfg(p_gateways_hear=0.0), L2, S2)
    r = sim.run(scn, 0, 1, arrivals=([0], [100.0]))
    a = r["access"]
    # the weak gateway answers at 107.16 s, after the first answer ended (102.96) and the client took it
    assert a["answers_sent"] == 2 and a["knocks_with_double_grant"] == 1 and a["knocks_answered"] == 1
    assert a["double_grant_share_of_knocks_with_an_answer"] == 1.0
    assert r["delivered_by_gateway_country"] == {"BBB": 1}


def test_calling_two_answers_on_the_air_together_are_both_lost():
    links = [("AAA", "BBB", "20m", 20.0, 0.0, 1000), ("AAA", "CCC", "20m", 20.0, 0.0, 1000)]
    for hear in (0.0, 1.0):                    # they answer within the sense time, whatever they hear
        scn = scen(calling_cfg(p_gateways_hear=hear, max_attempts=1), links, S2)
        r = sim.run(scn, 0, 1, arrivals=([0], [100.0]))
        assert r["delivered"] == 0 and r["dropped"] == 1
        assert r["failed_attempts_by_cause"]["no_answer"] == 1
        assert r["access"]["answers_sent"] == 2 and r["access"]["answer_collisions_at_client"] == 1
        # the client waited knock_seconds + knock_timeout_seconds for nothing
        assert r["access"]["wasted_client_seconds_by_cause"]["no_answer"] == pytest.approx(0.8 + 15.0)


def test_calling_knock_collision_loses_both_knocks_at_equal_level():
    arr = ([0, 1], [100.0, 100.0])
    r = sim.run(scen(calling_cfg(max_attempts=1), L1, S1, active=8), 0, 1, arrivals=arr)
    assert r["delivered"] == 0 and r["dropped"] == 2
    assert r["failed_attempts_by_cause"]["collision"] == 2
    assert r["access"]["knocks_answered"] == 0


def test_calling_knock_collision_is_decided_by_capture():
    cfg = calling_cfg(max_attempts=1, reach_probability=1.0, capture_db=6.0)
    scn = scen(cfg, L1, S1, active=8)
    scn.pair_override = np.array([[20.0], [0.0]])             # operator 0 at 20 dB, operator 1 at 0 dB
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 100.0]))
    assert r["delivered"] == 1 and r["failed_attempts_by_cause"]["collision"] == 1
    scn.pair_override = np.array([[20.0], [16.0]])            # 4 dB apart: neither captures
    r = sim.run(scn, 0, 1, arrivals=([0, 1], [100.0, 100.0]))
    assert r["delivered"] == 0 and r["failed_attempts_by_cause"]["collision"] == 2


def test_calling_a_gateway_that_is_busy_does_not_answer_and_a_down_one_never_does():
    # two operators, one gateway: the second knock comes while the first's session runs
    arr = ([0, 1], [100.0, 140.0])
    r = sim.run(scen(calling_cfg(max_attempts=1), L1, S1, active=8), 0, 1, arrivals=arr)
    assert r["delivered"] == 1 and r["failed_attempts_by_cause"]["busy"] == 1
    d = sim.run(scen(calling_cfg(list_down_fraction=0.999, max_attempts=1), L1, S1), 0, 1, arrivals=([0], [100.0]))
    assert d["delivered"] == 0 and d["failed_attempts_by_cause"]["no_answer"] == 1


def test_calling_no_gateway_hears_the_knock():
    r = sim.run(scen(calling_cfg(max_attempts=2), [("AAA", "BBB", "20m", -40.0, 0.0, 1000)], S1), 0, 1,
                arrivals=([0], [100.0]))
    assert r["delivered"] == 0 and r["failed_attempts_by_cause"]["not_heard"] == 2


def test_calling_regions_split_the_calling_frequency_by_continent():
    links = [("AAA", "USA", "20m", 20.0, 0.0, 1000), ("AAA", "DEU", "20m", 10.0, 0.0, 1000)]
    stations = [("S1", "USA", "20m", "00-23", "VARA HF", "GREEN"), ("S2", "DEU", "20m", "00-23", "VARA HF", "GREEN")]
    arr = (list(range(20)), [100.0 + 300 * i for i in range(20)])
    one = sim.run(scen(calling_cfg(region="all"), links, stations, active=80), 0, 1, arrivals=arr)
    two = sim.run(scen(calling_cfg(region="continent"), links, stations, active=80), 0, 1, arrivals=arr)
    assert one["access"]["calling_channels_used"] == 1
    assert two["access"]["calling_channels_used"] == 2
    assert one["delivered"] == two["delivered"] == 20


# ---- the pieces together -----------------------------------------------------------------------
def test_both_modes_conserve_messages_and_are_deterministic(real_data):
    kw = dict(operators=150, messages_per_operator_day=1, window_hours=1, horizon_hours=3, list_age="month")
    for mode in ("legacy", "calling"):
        for itf in (False, True):
            cfg = Config(access_mode=mode, interference=itf, **kw)
            a = sim.run(Scenario("PRI", real_data, cfg), 14, 9)
            b = sim.run(Scenario("PRI", real_data, cfg), 14, 9)
            assert a == b
            assert a["delivered"] + a["dropped"] + a["unfinished_at_end"] == a["offered"] == 150
            assert a["delivered"] > 0
            assert ("interference" in a) == itf
            assert set(a["failed_attempts_by_cause"]) == set(access.access_causes(cfg))


def test_sweep_jobs_1_equals_jobs_n_for_the_access_modes(tmp_path):
    cfgs = {"legacy": {"access_mode": "legacy", "list_age": "month", "interference": True},
            "calling": {"access_mode": "calling", "region": "continent", "list_age": "week",
                        "interference": True}}
    for name, c in cfgs.items():
        f = tmp_path / f"{name}.json"
        f.write_text(json.dumps(c))
        outs = []
        for j in (1, 3):
            d = tmp_path / f"{name}{j}"
            assert main(["sweep", "--country", "PRI", "--operators", "120", "--messages-per-operator", "1",
                         "--window-hours", "1", "--duration-hours", "3", "--hour", "14", "--runs", "6",
                         "--jobs", str(j), "--config", str(f), "--out", str(d)]) == 0
            data = json.loads(next(d.glob("*.json")).read_text())
            data.pop("seconds")
            outs.append(data)
        assert outs[0] == outs[1]
        assert "access_mean_per_run" in outs[0]["summary"] and "message_delay_seconds" in outs[0]["summary"]


# ---- synthetic scenario (calibration against utils/access_pool_sim.py) --------------------------------------
def test_synthetic_scenario_with_forced_reach():
    cfg = Config(access_mode="calling", reach_probability=0.6, background_load=0.0, max_messages_per_session=1,
                 messages_per_operator_day=6, horizon_hours=3, p_gateways_hear=0.5, message_bytes=1024,
                 list_down_fraction=0.0, list_missing_fraction=0.0)
    scn = Scenario.synthetic(cfg, 4, 16)
    assert scn.n_stations == 4 and scn.n_operators == 16
    pm = access._draw_reach(cfg, 16, 4, 1)
    assert (~np.isnan(pm)).any(axis=1).all()                  # everybody reaches at least one gateway
    assert 0.45 < np.mean(~np.isnan(pm)) < 0.85
    assert np.array_equal(pm, access._draw_reach(cfg, 16, 4, 1), equal_nan=True)
    r = sim.run(scn, 0, 1)
    assert r["offered"] == 96 and r["delivered"] > 40
    assert r["delivered"] + r["dropped"] + r["unfinished_at_end"] == 96
    # one message a session
    assert r["delivered"] <= r["sessions_started"] <= r["delivered"] + r["unfinished_at_end"]
    leg = sim.run(Scenario.synthetic(cfg.replace(access_mode="legacy", known_reach=True), 4, 16), 0, 1)
    assert leg["delivered"] > 40 and leg["failed_attempts_by_cause"]["not_heard"] == 0


def test_first_attempt_and_first_gateway_counts_add_up(real_data):
    # every operator's first message has one first-attempt outcome; each first message
    # delivered in legacy came either from the gateway first called or from another one
    for seed in (1, 2):
        cfg = legacy_cfg(list_down_fraction=0.5)
        r = sim.run(scen(cfg, L2, S2, active=40), 0, seed,
                    arrivals=(list(range(10)), [100.0 + i for i in range(10)]))
        a = r["access"]
        assert sum(a["first_message_first_attempt"].values()) == 10
        got = (a["first_message_delivered_by_first_called_gateway"]
               + a["first_message_delivered_by_another_gateway"])
        assert got == r["delivered"]                         # one message each here
        # a first call to the down station can only end in a delivery elsewhere
        if a["first_message_first_attempt"].get("gateway_down", 0):
            assert a["first_message_delivered_by_another_gateway"] > 0
    kw = dict(operators=60, messages_per_operator_day=1, window_hours=1, horizon_hours=3)
    c = sim.run(Scenario("PRI", real_data, Config(access_mode="calling", **kw)), 14, 5)["access"]
    assert "first_message_delivered_by_another_gateway" not in c
    assert sum(c["first_message_first_attempt"].values()) > 0
