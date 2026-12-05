"""Mercury's session cost against SNR, from data/mercury_rate_table.json.

Every row of that file cites the repository file and line it was read from.
This module only looks rows up; it adds no number of its own."""
from __future__ import annotations

import json
from bisect import bisect_right
from pathlib import Path
from typing import List, Optional

DEFAULT_TABLE = Path(__file__).resolve().parents[1] / "data" / "mercury_rate_table.json"


class RateTable:
    def __init__(self, raw: dict):
        self.raw = raw
        s = sorted(raw["session_rows"], key=lambda r: r["snr3k_db"])
        self._s_snr = [r["snr3k_db"] for r in s]
        self._s_over = [float(r["check_total_s"]) for r in s]
        # Marginal rate of the session: the 1024-byte send's extra seconds
        # over the empty session, in bytes a second.
        self._s_rate = [1024.0 / (r["send_1024_total_s"] - r["check_total_s"]) for r in s]
        b = sorted(raw["bulk_rows"], key=lambda r: r["snr3k_db"])
        self._b_snr = [r["snr3k_db"] for r in b]
        self._b_rate = [r["bytes_per_min"] / 60.0 for r in b]
        self.connect_threshold_db = float(raw["connect"]["threshold_snr3k_db"])
        self.snr3k_minus_snr2500_db = float(raw["snr_reference"]["snr3k_minus_snr2500_db"])

    @classmethod
    def load(cls, path: Optional[str] = None) -> "RateTable":
        with open(path or DEFAULT_TABLE, encoding="utf-8") as fh:
            return cls(json.load(fh))

    @staticmethod
    def _lookup(xs: List[float], ys: List[float], x: float, interp: str) -> float:
        if x <= xs[0]:
            return ys[0]
        if x >= xs[-1]:
            return ys[-1]
        i = bisect_right(xs, x) - 1
        if interp == "step_down":
            return ys[i]
        f = (x - xs[i]) / (xs[i + 1] - xs[i])
        return ys[i] + f * (ys[i + 1] - ys[i])

    def overhead_s(self, snr3k: float, interp: str = "step_down") -> float:
        """Seconds of an empty session (connect, banner, hang-up)."""
        return self._lookup(self._s_snr, self._s_over, snr3k, interp)

    def rate_Bps(self, snr3k: float, model: str = "session", interp: str = "step_down") -> float:
        if model == "bulk":
            return self._lookup(self._b_snr, self._b_rate, snr3k, interp)
        return self._lookup(self._s_snr, self._s_rate, snr3k, interp)

    def session_seconds(self, snr3k: float, nbytes: float, model: str = "session",
                        interp: str = "step_down") -> float:
        return self.overhead_s(snr3k, interp) + nbytes / self.rate_Bps(snr3k, model, interp)
