#!/usr/bin/env python3
"""Decode Minka-Aire (HT12E-style) frames out of Flipper RAW .sub recordings.

Frame: short HIGH sync, then 12 bits MSB first. Each bit is LOW then HIGH:
    0 = short LOW, long HIGH        1 = long LOW, short HIGH
followed by a long LOW gap (36 time units).

Usage: decode_sub.py [--timing] [--remote red|green] FILE.sub [FILE.sub ...]
"""
import argparse
import re
import statistics
from collections import defaultdict

RED = {
    0x3E: "lower light",
    0x36: "upper light",
    0x3D: "fan off",
    0x37: "fan low",
    0x2F: "fan medium",
    0x1F: "fan high",
    0x3B: "fan reverse",
    0x3F: "(released)",
}
GREEN = {
    0x6: "lower light",
    0xA: "upper light",
    0x5: "fan off",
    0xD: "fan low",
    0xB: "fan medium",
    0x7: "fan high",
    0xE: "fan reverse",
}
BITS = 12
SPLIT = 500  # us, boundary between a short and a long pulse
PULSE_MIN, PULSE_MAX = 150, 950
GAP_MIN = 5000


def load(path):
    """Return signed durations: positive = carrier on, negative = carrier off."""
    out = []
    with open(path, encoding="ascii") as f:
        for line in f:
            if line.startswith("RAW_Data:"):
                for v in map(int, re.findall(r"-?\d+", line)):
                    if out and (out[-1] > 0) == (v > 0):
                        out[-1] += v
                    else:
                        out.append(v)
    return out


def frames(raw):
    """Yield (time_us, key, durations, gap_us) for each cleanly received frame."""
    starts, t = [], 0
    for v in raw:
        starts.append(t)
        t += abs(v)
    need = 1 + 2 * BITS
    i = 0
    while i + need <= len(raw):
        w = raw[i : i + need]
        ok = w[0] > 0 and all(PULSE_MIN <= abs(v) <= PULSE_MAX for v in w) and w[0] < SPLIT
        if ok:
            key = 0
            for b in range(BITS):
                low, high = -w[1 + 2 * b], w[2 + 2 * b]
                if (low > SPLIT) == (high > SPLIT):
                    ok = False
                    break
                key = key << 1 | (low > SPLIT)
        after = -raw[i + need] if i + need < len(raw) else None
        if ok and (after is None or after > 1500):
            yield starts[i], key, w, after
            i += need
        else:
            i += 1


def describe(key, green):
    """The same key can mean different things to the two kinds of remote."""
    if green:
        address, button = ~(key >> 4) & 0xFF, GREEN.get(key & 0xF, "???")
    else:
        address, button = key >> 6, RED.get(key & 0x3F, "???")
    return f"{key:03X}  address {address:02X}  {button}"


def is_green(path):
    """Red remotes are at 303.875 MHz, or 304.1 MHz from the app, and green ones at 304.25 MHz."""
    with open(path, encoding="ascii") as f:
        return any(int(m[1]) > 304175000 for m in re.finditer(r"^Frequency: (\d+)", f.read(), re.M))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--timing", action="store_true", help="print pulse statistics")
    ap.add_argument("--remote", choices=["red", "green"], help="default: guess from the frequency")
    ap.add_argument("files", nargs="+")
    args = ap.parse_args()
    stats = defaultdict(list)
    for path in args.files:
        raw = load(path)
        green = args.remote == "green" if args.remote else is_green(path)
        fs = list(frames(raw))
        print(f"\n{path}: {sum(map(abs, raw)) / 1e6:.1f} s, {len(fs)} clean frames, "
              f"read as a {'green' if green else 'red'} remote")
        run, prev_t = None, None
        for t, key, w, gap in fs:
            stats["sync"].append(w[0])
            for b in range(BITS):
                low, high = -w[1 + 2 * b], w[2 + 2 * b]
                stats["long low" if low > SPLIT else "short low"].append(low)
                stats["long high" if high > SPLIT else "short high"].append(high)
            if gap and GAP_MIN < gap:
                stats["gap"].append(gap)
            if prev_t is not None and 15000 < t - prev_t < 35000:
                stats["period"].append(t - prev_t)
            if prev_t is None or t - prev_t > 300000:
                if run:
                    print(run)
                print(f"  --- burst at {t / 1e6:7.3f} s")
                run = None
            if run and run.key == key:
                run.n += 1
            else:
                if run:
                    print(run)
                run = Run(t, key, green)
            prev_t = t
        if run:
            print(run)
    if args.timing:
        print("\npulse         n     p5 median    p95 (us)")
        for name, vals in stats.items():
            vals.sort()
            p = lambda q: vals[int(q * (len(vals) - 1))]
            print(f"{name:10} {len(vals):5} {p(.05):6} {statistics.median(vals):6.0f} {p(.95):6}")


class Run:
    def __init__(self, t, key, green):
        self.t, self.key, self.green, self.n = t, key, green, 1

    def __str__(self):
        return f"      {self.t / 1e6:7.3f} s  x{self.n:<3} {describe(self.key, self.green)}"


if __name__ == "__main__":
    main()
