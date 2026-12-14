#!/usr/bin/env python3
"""Host side of the sensor gateway: serial JSON lines -> CSV / MQTT.

The STM32 prints one JSON object per sample after `format json`. This script
reads those lines from the ST-LINK virtual COM port (or from a recorded log),
checks them, and forwards them:

    # live, print + save CSV
    python gateway_bridge.py --port /dev/ttyACM0 --csv log.csv

    # live, publish every sample to an MQTT broker (e.g. local mosquitto)
    python gateway_bridge.py --port COM5 --mqtt localhost --topic lab/gateway

    # offline: replay a captured console log (also what the tests use)
    python gateway_bridge.py --replay capture.txt

Non-JSON lines (boot banner, [warn] messages, command echoes) are passed
through to stderr so nothing the firmware says is lost.
"""
from __future__ import annotations

import argparse
import csv
import json
import sys
from dataclasses import dataclass, field
from typing import IO, Iterable, Iterator, Optional

# Keys in the order the firmware emits them (see firmware telemetry.c).
FIELDS = [
    "t_ms", "vdda_mv", "mcu_c", "diode_mv", "diode_c", "aux_mv",
    "i2c_t_c", "i2c_rh", "i2c_cnt", "spi_seq", "ax_mg", "ay_mg", "az_mg",
]


def parse_line(line: str) -> Optional[dict]:
    """Return the sample dict for a valid telemetry line, else None."""
    line = line.strip()
    if not line.startswith("{"):
        return None
    try:
        obj = json.loads(line)
    except json.JSONDecodeError:
        return None
    if not isinstance(obj, dict) or set(obj) != set(FIELDS):
        return None
    if not isinstance(obj["t_ms"], int):
        return None
    return obj


@dataclass
class LinkStats:
    """Counts what the firmware can't see: data lost between MCU and host."""
    samples: int = 0
    bad_lines: int = 0
    spi_gaps: int = 0
    time_reversals: int = 0      # t_ms went backwards -> the MCU rebooted
    _last_seq: Optional[int] = None
    _last_t: Optional[int] = None
    events: list = field(default_factory=list)

    def update(self, s: dict) -> None:
        self.samples += 1
        t = s["t_ms"]
        if self._last_t is not None and t < self._last_t:
            self.time_reversals += 1
            self.events.append(f"MCU reset detected (t_ms {self._last_t} -> {t})")
            self._last_seq = None
        self._last_t = t

        seq = s["spi_seq"]
        if seq is not None:
            if self._last_seq is not None:
                missed = (seq - self._last_seq - 1) % 256
                if missed:
                    self.spi_gaps += missed
                    self.events.append(f"SPI: {missed} frame(s) missed before seq {seq}")
            self._last_seq = seq

    def summary(self) -> str:
        return (f"samples={self.samples} bad_lines={self.bad_lines} "
                f"spi_missed={self.spi_gaps} resets={self.time_reversals}")


def read_lines(src: IO) -> Iterator[str]:
    for raw in src:
        if isinstance(raw, bytes):
            raw = raw.decode("ascii", errors="replace")
        yield raw


def bridge(lines: Iterable[str], csv_out: Optional[IO] = None, publish=None,
           log: IO = sys.stderr, stats: Optional[LinkStats] = None) -> LinkStats:
    """Core loop, independent of serial/MQTT so it can be unit-tested."""
    stats = stats or LinkStats()
    writer = None
    if csv_out is not None:
        writer = csv.DictWriter(csv_out, fieldnames=FIELDS)
        writer.writeheader()
    for line in lines:
        sample = parse_line(line)
        if sample is None:
            text = line.rstrip()
            if text.startswith("{"):
                stats.bad_lines += 1
                print(f"[bridge] corrupt line: {text!r}", file=log)
            elif text:
                print(f"[mcu] {text}", file=log)
            continue
        n_events = len(stats.events)
        stats.update(sample)
        for ev in stats.events[n_events:]:
            print(f"[bridge] {ev}", file=log)
        if writer:
            writer.writerow(sample)
            csv_out.flush()  # keep what was recorded even if the process is killed
        if publish:
            publish(json.dumps(sample))
    return stats


def make_mqtt_publisher(host: str, topic: str):
    try:
        import paho.mqtt.client as mqtt  # optional dependency
    except ImportError:
        sys.exit("paho-mqtt not installed: pip install -r requirements.txt")
    port = 1883
    if ":" in host:
        host, p = host.rsplit(":", 1)
        port = int(p)
    try:
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    except AttributeError:  # paho-mqtt < 2.0
        client = mqtt.Client()
    client.connect(host, port)
    client.loop_start()
    return lambda payload: client.publish(topic, payload, qos=0)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--port", help="serial port, e.g. /dev/ttyACM0 or COM5")
    src.add_argument("--replay", help="read a captured log file instead")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--csv", help="write samples to this CSV file")
    ap.add_argument("--mqtt", help="MQTT broker host[:port]")
    ap.add_argument("--topic", default="gateway/nucleo-f446re/telemetry")
    args = ap.parse_args(argv)

    publish = make_mqtt_publisher(args.mqtt, args.topic) if args.mqtt else None
    csv_out = open(args.csv, "w", newline="") if args.csv else None
    stats = LinkStats()
    try:
        if args.replay:
            with open(args.replay, "r", errors="replace") as f:
                bridge(read_lines(f), csv_out, publish, stats=stats)
        else:
            import serial  # pyserial
            with serial.Serial(args.port, args.baud, timeout=1) as ser:
                ser.write(b"format json\r\n")
                bridge(read_lines(iter(ser.readline, None)), csv_out, publish, stats=stats)
    except KeyboardInterrupt:
        pass
    finally:
        if csv_out:
            csv_out.close()
        print(f"[bridge] {stats.summary()}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
