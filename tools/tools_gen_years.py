#!/usr/bin/env python3
"""Build the offline prayer-time tables the firmware reads.

Same layout as prayer.cpp: 366 days x 6 uint16 little-endian, minutes past
local midnight, 0xFFFF for unknown. Index is a 0-based, leap-aware day of year.
Run this on the Mac so the device works before it has ever seen WiFi.
"""

import json
import pathlib
import re
import struct
import sys
import urllib.request

CONFIG = pathlib.Path(__file__).resolve().parent.parent / "azan" / "config.h"


def config(name):
    """One #define from config.h, so the tables and the firmware never disagree."""
    m = re.search(
        rf'^#define\s+{name}\s+"?([^"\s]+)"?', CONFIG.read_text(), re.MULTILINE
    )
    if not m:
        sys.exit(f"{CONFIG}: no #define {name}")
    return m.group(1)


LAT, LON, METHOD, SCHOOL, TZ_NAME = (
    config(k) for k in ("LAT", "LON", "METHOD", "SCHOOL", "TZ_NAME")
)
# Chronological, matching N_SLOTS / S_* in prayer.h.
KEYS = ["Fajr", "Sunrise", "Dhuhr", "Asr", "Maghrib", "Isha"]
UNKNOWN = 0xFFFF


def leap(y):
    return (y % 4 == 0 and y % 100 != 0) or y % 400 == 0


def yday(y, m, d):
    cum = [0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334]
    n = cum[m - 1] + d - 1
    return n + 1 if m > 2 and leap(y) else n


def build(year, out):
    table = [UNKNOWN] * (366 * len(KEYS))
    for m in range(1, 13):
        url = (
            f"https://api.aladhan.com/v1/calendar/{year}/{m}"
            f"?latitude={LAT}&longitude={LON}&method={METHOD}&school={SCHOOL}"
            f"&timezonestring={TZ_NAME}"
        )
        days = json.load(urllib.request.urlopen(url, timeout=30))["data"]
        tz = days[0]["meta"]["timezone"]
        if tz != TZ_NAME:
            sys.exit(f"Aladhan answered in {tz}, expected {TZ_NAME}")
        for entry in days:
            g = entry["date"]["gregorian"]["date"]  # DD-MM-YYYY
            dd, mm, yy = (int(x) for x in g.split("-"))
            base = yday(yy, mm, dd) * len(KEYS)
            for i, k in enumerate(KEYS):
                hh, mi = entry["timings"][k].split(" ")[0].split(":")
                table[base + i] = int(hh) * 60 + int(mi)
        print(f"  {year}-{m:02d}: {len(days)} days")
    with open(out, "wb") as f:
        f.write(struct.pack(f"<{len(table)}H", *table))
    known = sum(1 for v in table if v != UNKNOWN) // len(KEYS)
    print(f"{out}: {known} days")


if __name__ == "__main__":
    for y in (int(a) for a in sys.argv[1:]):
        build(y, f"azan/data/p{y}.bin")
