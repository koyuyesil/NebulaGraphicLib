"""Convert NASA/NAIF Artemis II as-flown SPK kernels to a renderer-ready path CSV.

Requires spiceypy (pip install spiceypy). The game itself does not depend on SPICE.
Run from the game folder (example/AyGorevi).
"""

import argparse
import csv
from pathlib import Path

import spiceypy as spice


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--step", type=float, default=30.0, help="uniform sample spacing in seconds")
    args = parser.parse_args()

    root = Path("Assets/Ephemerides/ArtemisII")
    lsk = root / "naif0012.tls"
    main_spk = root / "art002_rec_260402_260410_jsc_bet_revf.bsp"
    gapfill_spk = root / "art002_rec_260402_260410_jsc_bet_revf_gapfill.bsp"
    output = root / "artemis-ii-as-flown.csv"
    for path in (lsk, main_spk, gapfill_spk):
        if not path.is_file():
            raise SystemExit(f"Missing kernel: {path}")

    spice.furnsh(str(lsk))
    spice.furnsh(str(main_spk))
    spice.furnsh(str(gapfill_spk))

    target = -24  # Artemis II Orion, confirmed by the NAIF SPK object inventory.
    coverage = []
    for kernel in (main_spk, gapfill_spk):
        window = spice.spkcov(str(kernel), target)
        coverage.extend(spice.wnfetd(window, i) for i in range(spice.wncard(window)))
    coverage.sort()

    intervals = []
    for start, stop in coverage:
        if intervals and start <= intervals[-1][1] + 1e-6:
            intervals[-1] = (intervals[-1][0], max(intervals[-1][1], stop))
        else:
            intervals.append((start, stop))
    if not intervals:
        raise SystemExit("No Artemis II spacecraft coverage found")

    epoch = intervals[0][0]
    with output.open("w", newline="", encoding="ascii") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("segment", "seconds", "x_m", "y_m", "z_m"))
        for segment, (start, stop) in enumerate(intervals):
            times = []
            t = start
            while t < stop:
                times.append(t)
                t += args.step
            if not times or stop - times[-1] > 1e-6:
                times.append(stop)
            for et in times:
                state, _ = spice.spkezr(str(target), et, "J2000", "NONE", "EARTH")
                writer.writerow((segment, f"{et - epoch:.6f}", *(f"{value * 1000.0:.6f}" for value in state[:3])))

    print(f"UTC epoch: {spice.et2utc(epoch, 'ISOC', 3)}")
    print(f"UTC stop:  {spice.et2utc(intervals[-1][1], 'ISOC', 3)}")
    print(f"SPK intervals: {len(intervals)}; CSV rows: {sum(1 for _ in output.open(encoding='ascii')) - 1}")
    print(f"Wrote {output}")
    spice.kclear()


if __name__ == "__main__":
    main()
