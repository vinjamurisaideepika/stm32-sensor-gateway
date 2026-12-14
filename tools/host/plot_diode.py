#!/usr/bin/env python3
"""Plot a board recording of the 2N2222 diode thermometer.

Reads the CSV written by gateway_bridge.py and draws the diode voltage and
the MCU temperature over time. A shaded band marks when I held the
transistor between my fingers (timed by hand, so the edges are approximate).

    python plot_diode.py diode-warming.csv out.png --held 30 90
"""
import argparse
import csv

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402


def load(path):
    with open(path, newline="") as f:
        rows = [r for r in csv.DictReader(f) if r["diode_mv"] not in ("", "None")]
    t0 = int(rows[0]["t_ms"])
    t = [(int(r["t_ms"]) - t0) / 1000 for r in rows]
    diode = [int(r["diode_mv"]) for r in rows]
    mcu = [float(r["mcu_c"]) for r in rows]
    return t, diode, mcu


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("csv")
    ap.add_argument("png")
    ap.add_argument("--held", nargs=2, type=float, metavar=("START_S", "END_S"),
                    help="seconds from the start when the transistor was held")
    args = ap.parse_args(argv)

    t, diode, mcu = load(args.csv)

    fig, ax = plt.subplots(2, 1, figsize=(10, 6), sharex=True,
                           gridspec_kw={"height_ratios": [2, 1]})
    ax[0].plot(t, diode, ".-", lw=1, ms=3, color="tab:blue")
    ax[0].set_ylabel("2N2222 B-E voltage [mV]")
    ax[0].set_title("lower voltage = warmer (about -2 mV/°C)", fontsize=9, loc="left")
    ax[1].plot(t, mcu, ".-", lw=1, ms=3, color="tab:gray")
    ax[1].set_ylabel("MCU sensor [°C]")
    mid = sum(mcu) / len(mcu)
    ax[1].set_ylim(mid - 1.5, mid + 1.5)  # steps of ~0.33 °C are one ADC count
    ax[1].set_xlabel("time since start of recording [s]")
    if args.held:
        ax[0].axvspan(*args.held, color="tab:red", alpha=0.12,
                      label="held between fingers (timed by hand)")
        ax[1].axvspan(*args.held, color="tab:red", alpha=0.12)
        ax[0].legend(loc="best", fontsize=8)
    for a in ax:
        a.grid(alpha=0.3)

    fig.suptitle("NUCLEO-F446RE board recording: 2N2222 as a diode thermometer on PA0, "
                 f"{len(t)} samples at 1 Hz", fontsize=10)
    fig.tight_layout()
    fig.savefig(args.png, dpi=110)


if __name__ == "__main__":
    main()
