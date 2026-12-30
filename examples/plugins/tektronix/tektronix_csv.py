# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.tektronix"
# name = "Tektronix oscilloscope CSV"
# version = "1.0.0"
# api = 1
# ///
"""Reads the CSV files of Tektronix oscilloscopes.

After the Tektronix CSV plugin for Veusz by Andrew M. C. Dawes. There are two kinds:

- TDS, TBS, DPO: one channel. A setting, its value and its unit are in the first
  three columns, beside the time and the voltage in the next two.
- MDO, MSO: the settings are above the table, whose header is "TIME,CH1,CH2,...". A
  setting has a value for each channel, or one for all.
"""

import csv
import io
import math
import re

import numpy as np

import feusz.plugin as fp

QUANTITIES = {"s": "Time", "Hz": "Frequency", "V": "Voltage", "A": "Current", "W": "Power",
              "dB": "Level"}
# settings that the datasets have already, or that tell nothing
UNITS = ("horizontal units", "vertical units")
LEFT_OUT = (*UNITS, "source", "label", "point format", "waveform type")


def text_of(file):
    try:
        with file.open() as f:
            return f.read()
    except UnicodeDecodeError:
        with file.open("rb") as f:
            return f.read().decode("cp1252", "replace")


def number(text):
    try:
        return float(text)
    except ValueError:
        return math.nan


def plain_name(text):
    name = re.sub(r"\W+", "_", text.strip().lower(), flags=re.ASCII).strip("_")
    return name if name.isidentifier() else "channel_" + name


def told(unit, other):
    """The quantity and unit for a dataset. The oscilloscope has "?" if it does not
    know."""
    unit = unit.strip().strip("?")
    for name in ("s", "Hz", "V", "A", "W", "dB"):
        if unit.lower() == name.lower():
            unit = name
    base = unit
    if unit[:1] in tuple("pnuµmkMG") and unit[1:] in QUANTITIES:
        base, unit = unit[1:], unit.replace("u", "µ")
    return {"quantity": QUANTITIES.get(base, other), "unit": unit or None}


def setting(value, unit=None):
    v = number(value)
    if math.isfinite(v):
        return fp.Value(v, unit=unit)
    return fp.Value(value)


def beside(rows):
    """The files with the settings beside the values: the datasets and variables."""
    settings = {}
    points = []
    for row in rows:
        if len(row) < 5:
            continue
        if row[0].strip():
            settings[row[0].strip().lower()] = (row[1].strip(), row[2].strip())
        if row[3].strip():
            points.append((number(row[3]), number(row[4])))
    if not points or not {"record length", "sample interval"} & set(settings):
        return None
    time, signal = np.array(points).T
    unit = {name: settings.get(name, ("", ""))[0] for name in UNITS}
    channel = plain_name(settings.get("source", ("", ""))[0] or "ch1")
    data = {
        "time": fp.Dataset(time, **told(unit["horizontal units"] or "s", "Time")),
        channel: fp.Dataset(signal, **told(unit["vertical units"], "Signal")),
    }
    found = {}
    for name, (value, of) in settings.items():
        if name in LEFT_OUT or not value:
            continue
        if name.startswith(("vertical", "horizontal")):
            of = of or unit[name.split()[0] + " units"]
        of = "" if of.lower() in ("points", "samples") else of
        found[plain_name(name)] = setting(value, told(of, "")["unit"])
    return data, found


def above(rows):
    """The files with the settings above the table."""
    start = next((i for i, row in enumerate(rows)
                  if len(row) > 1 and row[0].strip().upper() == "TIME"), None)
    if start is None:
        return None
    header = [c.strip() for c in rows[start]]
    while header and not header[-1]:
        header.pop()
    table = [[number(c) for c in row[:len(header)]] for row in rows[start + 1:]
             if len(row) >= len(header) and row[0].strip()]
    if len(header) < 2 or not table:
        return None
    columns = np.array(table).T
    settings = {row[0].strip().lower(): [c.strip() for c in row[1:len(header)]]
                for row in rows[:start] if row and row[0].strip()}

    def of(name, channel):
        """A setting of a channel (0 for the first)."""
        values = settings.get(name, [])
        value = values[channel] if channel < len(values) else ""
        return value or next(iter(values), "")

    data = {"time": fp.Dataset(columns[0], **told(of("horizontal units", 0) or "s", "Time"))}
    names = []
    for i, title in enumerate(header[1:]):
        name = first = plain_name(title or f"ch{i + 1}")
        n = 2
        while name in data:
            name, n = f"{first}_{n}", n + 1
        names.append(name)
        data[name] = fp.Dataset(columns[i + 1], **told(of("vertical units", i), "Signal"))
    found = {}
    for name, values in settings.items():
        if name in LEFT_OUT or not any(values):
            continue
        kind = name.split()[0] + " units"
        each = [i for i, v in enumerate(values) if v]
        for i in each:
            unit = told(of(kind, i), "")["unit"] if kind in UNITS else None
            # (one value is for all channels)
            key = plain_name(name) + (f"_{names[i]}" if len(each) > 1 else "")
            found[key] = setting(values[i], unit)
    return data, found


# (no `extensions`: every other CSV file that is dropped would come here as well)
@fp.reader("Tektronix oscilloscope CSV")
def read_tektronix_csv(
    file: fp.File,
    include_settings: fp.Switch("Settings of the oscilloscope") = True,
    zero_time: fp.Switch("Count the time from the first point") = False,
):
    """Read the waveforms a Tektronix oscilloscope saved as CSV, with their units. The
    settings of the oscilloscope become variables. Choose this reader in the Plugins
    tab: CSV files that are dropped go to the CSV tab."""
    rows = list(csv.reader(io.StringIO(text_of(file))))
    found = beside(rows) or above(rows)
    if found is None:
        raise fp.Error("This is not a CSV file of a Tektronix oscilloscope")
    data, settings = found
    if zero_time:
        time = data["time"]
        time.data = time.data - time.data[0]
    return {**settings, **data} if include_settings else data
