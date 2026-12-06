#!/usr/bin/env python3
"""Plot the CSV written by gateway_bridge.py from the host simulation.

    python plot_sim.py sim.csv out.png
"""
import csv
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402


def col(rows, key):
    return [float(r[key]) if r[key] not in ("", "None") else None for r in rows]


def main(src, dst):
    with open(src, newline="") as f:
        rows = list(csv.DictReader(f))
    t = [int(r["t_ms"]) / 1000 for r in rows]

    fig, ax = plt.subplots(3, 1, figsize=(10, 7), sharex=True)
    ax[0].plot(t, col(rows, "i2c_t_c"), label="I2C temperature [°C]")
    ax[0].set_ylabel("°C")
    ax[0].axvspan(60, 66, color="tab:red", alpha=0.15, label="I2C unplugged (injected)")
    ax[0].legend(loc="upper right", fontsize=8)

    for k in ("ax_mg", "ay_mg", "az_mg"):
        ax[1].plot(t, col(rows, k), label=k)
    ax[1].set_ylabel("milli-g")
    ax[1].axvspan(30, 35, color="tab:orange", alpha=0.15, label="SPI mode mismatch (injected)")
    ax[1].legend(loc="upper right", fontsize=8)

    i2c_ok = [1 if v is not None else 0 for v in col(rows, "i2c_t_c")]
    spi_ok = [1 if v is not None else 0 for v in col(rows, "spi_seq")]
    ax[2].step(t, [v + 1.5 for v in i2c_ok], where="post", label="I2C valid")
    ax[2].step(t, spi_ok, where="post", label="SPI valid")
    ax[2].set_yticks([0, 1, 1.5, 2.5])
    ax[2].set_yticklabels(["no", "yes", "no", "yes"])
    ax[2].set_xlabel("time [s]")
    ax[2].legend(loc="upper right", fontsize=8)

    fig.suptitle("Host simulation: firmware codec + health + telemetry modules "
                 "(simulated sensor data, not a hardware capture)", fontsize=10)
    fig.tight_layout()
    fig.savefig(dst, dpi=110)


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
