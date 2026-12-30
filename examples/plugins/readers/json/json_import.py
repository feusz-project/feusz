# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.json"
# name = "JSON import"
# version = "1.0.0"
# api = 1
# ///
"""Reads the numbers, texts and dates of JSON files (.json).

After LoadJSON for Veusz by Brunetto Ziosi. What becomes what:

- {"a": {"b": ...}}                  folders: a/b
- [1, 2, null], ["x", "y"]           datasets
- [[1, 2], [3, 4]]                   a 2D dataset; the first row is the lowest
- [{"t": 0, "y": 1}, {"t": 1, ...}]  a dataset for each key: t, y
- 298.15, "Pt"                       variables
- {"value": 298, "error": 1, "unit": "K"}                      a variable
- {"values": [...], "error": [...], "quantity": "Time", "unit": "s"}  a dataset
"""

import datetime
import json
import keyword
import math
import re
import zlib

import feusz.plugin as fp

_DATE = re.compile(r"\d{4}-\d\d-\d\d(?:[ T]\d\d:\d\d(?::\d\d(?:\.\d+)?)?)?")
_ERRORS = {"error": "serr", "serr": "serr", "perr": "perr", "nerr": "nerr"}


def plain_name(text, variable):
    """`text` as a name for expressions. Those of folders and variables can only
    have the letters A to Z."""
    text = text.strip()
    name = re.sub(r"\W+", "_", text).strip("_")
    if not name.isascii() and (variable or not name.isidentifier()):
        # (two names in Japanese must not become the same one)
        name = re.sub(r"\W+", "_", text, flags=re.ASCII).strip("_")
        name += ("_" if name else "") + f"{zlib.crc32(text.encode()):08x}"
        fp.warn(f"'{text}' is named with {name}, as names of folders and variables can only "
                "have the letters A to Z")
    if not name.isidentifier() or keyword.iskeyword(name):
        name = "item_" + name if name else "item"
    if name.endswith(("_data", "_serr", "_perr", "_nerr")):
        name += "_"  # (these end the names of a dataset's columns)
    return name


def is_number(v):
    return isinstance(v, (int, float)) and not isinstance(v, bool)


def number(v):
    try:
        return float("nan") if v is None else float(v)
    except OverflowError:
        return float("nan")


def text(v):
    # (as JSON writes them)
    return "" if v is None else v if isinstance(v, str) else json.dumps(v)


class Reader:
    def __init__(self, dates, units, variables):
        self.dates, self.units, self.variables = dates, units, variables
        self.out = {}

    def add(self, folder, key, value):
        """Adds `value` under a name made of `key`."""
        quantity = unit = None
        if self.units and (m := re.fullmatch(r"(.*\S)\s*[(\[]([^()\[\]]+)[)\]]", key.strip())):
            key, unit = m[1], m[2]
            quantity = key
        single = not isinstance(value, (list, dict)) or (
            isinstance(value, dict) and "value" in value)
        name = first = folder + plain_name(key, single or isinstance(value, dict) or
                                           self.is_records(value))
        n = 2
        while name in self.out or any(k.startswith(name + "/") for k in self.out):
            name, n = f"{first}_{n}", n + 1
        if isinstance(value, dict):
            self.object(value, name, quantity, unit)
        elif isinstance(value, list):
            self.list(value, name, quantity, unit)
        else:
            self.variable(value, name, unit)

    @staticmethod
    def is_records(value):
        return isinstance(value, list) and bool(value) and all(
            isinstance(v, dict) for v in value)

    def object(self, value, name, quantity=None, unit=None):
        folder = name + "/" if name else ""
        about = {"quantity", "unit"} | set(_ERRORS)
        if isinstance(value.get("values"), list) and set(value) <= about | {
                "values", "xrange", "yrange"}:
            found = self.dataset(value["values"], name or "values", value,
                                 value.get("quantity", quantity), value.get("unit", unit))
            if found is not None:
                self.out[name or "values"] = found
                return
        if "value" in value and set(value) <= about | {"value"} and \
                not isinstance(value["value"], (list, dict)):
            self.variable(value["value"], name or "value", value.get("unit", unit),
                          value.get("error", value.get("serr")))
            return
        for key, v in value.items():
            self.add(folder, key, v)

    def list(self, value, name, quantity=None, unit=None):
        if self.is_records(value):
            keys = dict.fromkeys(k for record in value for k in record)
            for key in keys:
                self.add(name + "/" if name else "", key, [r.get(key) for r in value])
            return
        found = self.dataset(value, name, {}, quantity, unit)
        if found is not None:
            self.out[name or "values"] = found
        elif value:
            fp.warn(f"'{name}' was left out: its values are of different kinds or lengths")

    def dataset(self, values, name, about, quantity, unit):
        """The dataset of a list; None if it is not one."""
        there = [v for v in values if v is not None]
        described = {"quantity": quantity, "unit": unit}
        if values and all(map(is_number, there)):
            errors = {}
            for key, kind in _ERRORS.items():
                if key not in about:
                    continue
                e = about[key]
                if isinstance(e, list) and len(e) == len(values) and all(
                        v is None or is_number(v) for v in e):
                    errors[kind] = list(map(number, e))
                elif is_number(e):
                    errors[kind] = [number(e)] * len(values)
                else:
                    fp.warn(f"The errors of '{name}' do not fit its values and were left out")
            return fp.Dataset(list(map(number, values)), **errors, **described)
        if there and all(isinstance(v, list) for v in values):
            if len({len(v) for v in values}) != 1 or not values[0] or not all(
                    v is None or is_number(v) for row in values for v in row):
                return None
            return fp.Dataset2D([list(map(number, row)) for row in values],
                                xrange=about.get("xrange"), yrange=about.get("yrange"),
                                **described)
        if not there or any(isinstance(v, (list, dict)) for v in there):
            return None
        if self.dates and all(isinstance(v, str) for v in there):
            dates = [None if v is None else self.date(v) for v in values]
            if dates.count(None) == values.count(None):
                return fp.DateDataset(dates, quantity=quantity)
        return fp.TextDataset(map(text, values), quantity=quantity)

    def date(self, value):
        if self.dates and _DATE.fullmatch(value.strip()):
            try:
                return datetime.datetime.fromisoformat(value.strip())
            except ValueError:
                pass
        return None

    def variable(self, value, name, unit=None, error=None):
        if not self.variables or value is None:
            return
        if is_number(value):
            if not math.isfinite(number(value)):
                fp.warn(f"'{name}' was left out: it is not a finite number")
                return
            if error is not None and not (is_number(error) and math.isfinite(number(error))):
                fp.warn(f"The error of '{name}' is not a number and was left out")
                error = None
            self.out[name] = fp.Value(value, error, unit=unit)
        else:
            value = text(value)
            self.out[name] = fp.Value(self.date(value) or value)


@fp.reader("JSON data", extensions=[".json"])
def read_json(
    file: fp.File,
    root: fp.Text("Only this part, such as results.spectra") = "",
    variables: fp.Switch("Single values as variables") = True,
    parse_dates: fp.Switch("Texts such as 2026-01-15 as dates") = True,
    split_units: fp.Switch("Take units from names such as \"Time (s)\"") = False,
):
    """Read lists as datasets, single values as variables and objects as folders. A
    list of objects with the same keys is a table: each key becomes a dataset.
    {"value": 298, "error": 1, "unit": "K"} is one variable, and {"values": [...],
    "error": [...], "quantity": "Time", "unit": "s"} one dataset."""
    try:
        with file.open() as f:
            data = json.load(f)
    except json.JSONDecodeError as e:
        raise fp.Error(f"Line {e.lineno}, column {e.colno} is not JSON: {e.msg}") from None

    for part in filter(None, root.strip().split(".")):
        try:
            data = data[int(part)] if isinstance(data, list) else data[part]
        except (KeyError, IndexError, ValueError, TypeError):
            raise fp.Error(f"There is no '{part}' of '{root}' in the file") from None

    reader = Reader(parse_dates, split_units, variables)
    if isinstance(data, dict):
        reader.object(data, "")
    elif isinstance(data, list):
        reader.list(data, "")
    else:
        reader.variable(data, "value")
    return reader.out
