"""Unit tests for the host bridge. Run: python -m pytest tools/host -q"""
import io
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

import gateway_bridge as gb  # noqa: E402

# Exact line produced by the firmware unit test (tests/test_telemetry.c),
# so the C formatter and the Python parser are checked against each other.
FW_LINE = ('{"t_ms":1200,"vdda_mv":3301,"mcu_c":31.25,"diode_mv":612,'
           '"diode_c":-0.05,"aux_mv":1650,"i2c_t_c":23.10,"i2c_rh":45.20,'
           '"i2c_cnt":17,"spi_seq":42,"ax_mg":12,"ay_mg":-980,"az_mg":150}\r\n')


def line(t, seq):
    return FW_LINE.replace('"t_ms":1200', f'"t_ms":{t}').replace('"spi_seq":42', f'"spi_seq":{seq}')


def test_parses_firmware_line():
    s = gb.parse_line(FW_LINE)
    assert s["mcu_c"] == 31.25
    assert s["diode_c"] == -0.05
    assert s["ay_mg"] == -980


def test_null_fields_for_offline_sensor():
    s = gb.parse_line(FW_LINE.replace('"spi_seq":42', '"spi_seq":null'))
    assert s["spi_seq"] is None


def test_rejects_non_telemetry():
    assert gb.parse_line("[warn] i2c sensor OFFLINE") is None
    assert gb.parse_line('{"t_ms":1}') is None                 # missing keys
    assert gb.parse_line(FW_LINE[:40]) is None                 # cut-off line


def test_counts_spi_gaps_with_wraparound():
    lines = [line(100, 254), line(200, 255), line(300, 0), line(400, 3)]
    st = gb.bridge(lines, log=io.StringIO())
    assert st.samples == 4
    assert st.spi_gaps == 2  # 1 and 2 missing, 255 -> 0 is not a gap


def test_detects_mcu_reset():
    lines = [line(5000, 10), line(6000, 11), line(150, 0)]
    log = io.StringIO()
    st = gb.bridge(lines, log=log)
    assert st.time_reversals == 1
    assert st.spi_gaps == 0  # sequence restarts after a reset, not a loss
    assert "MCU reset" in log.getvalue()


def test_csv_and_publish():
    out = io.StringIO()
    sent = []
    lines = ["=== boot banner ===\r\n", FW_LINE, '{"broken\r\n']
    st = gb.bridge(lines, csv_out=out, publish=sent.append, log=io.StringIO())
    rows = out.getvalue().strip().splitlines()
    assert rows[0].split(",") == gb.FIELDS
    assert len(rows) == 2
    assert len(sent) == 1
    assert st.bad_lines == 1
