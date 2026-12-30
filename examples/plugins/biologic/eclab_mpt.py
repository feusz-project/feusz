# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.eclab_mpt"
# name = "Bio-Logic EC-Lab (.mpt)"
# version = "1.0.0"
# api = 1
# ///
"""Reads the text files Bio-Logic EC-Lab exports (.mpt).

After Veusz-ImportEC-LAB by Arthur Langlard. A file has "Nb header lines : N", lines
of settings, the names of the columns ("Ewe/V", "<I>/mA") in line N, and the
columns with tabs between. The settings of the technique have 20 characters each:
the name, then a value for each sequence.
"""

import datetime
import keyword
import re

import numpy as np

import feusz.plugin as fp

# columns by their names in the file: the dataset's name and quantity
COLUMNS = {
    "Ewe": ("Ewe", "Potential"),
    "Ece": ("Ece", "Counter electrode potential"),
    "I": ("I", "Current"),
    "time": ("time", "Time"),
    "dQ": ("dQ", "Charge"),
    "dq": ("dQ", "Charge"),
    "(Q-Qo)": ("Q", "Charge"),
    "freq": ("freq", "Frequency"),
    "Re(Z)": ("Re_Z", "Re(Z)"),
    "-Im(Z)": ("minus_Im_Z", "-Im(Z)"),
    "Im(Z)": ("Im_Z", "Im(Z)"),
    "|Z|": ("Z_abs", "|Z|"),
    "Phase(Z)": ("Phase_Z", "Phase(Z)"),
    "cycle number": ("cycle_number", "Cycle"),
}

# (a "/" also stands in names: "ox/red", "Q charge/discharge/mA.h")
_PART = r"(?:[pnuµμmkMG]?(?:Ohm|Hz|V|A|W|C|F|S|g|s|h|J)|cm|min|deg|°C|%)(?:-?\d|²|³)?"
_UNIT = rf"{_PART}(?:\.{_PART})*"
_COLUMN = re.compile(rf"(.+?)/({_UNIT}(?:/{_UNIT})?)")
_NUMBER = r"[+-]?\d+(?:[.,]\d+)?(?:[eE][+-]?\d+)?"

# lines "name : value" of the header, and the variables made of them
TEXTS = {
    "Electrode material": "electrode_material",
    "Electrolyte": "electrolyte",
    "Reference electrode": "reference_electrode",
    "Comments": "comments",
}
NUMBERS = {
    "Electrode surface area": "electrode_area",
    "Characteristic mass": "characteristic_mass",
}


def text_of(file):
    """EC-Lab writes the encoding of Windows, whose "µ" and "²" are not UTF-8."""
    try:
        with file.open() as f:
            return f.read()
    except UnicodeDecodeError:
        with file.open("rb") as f:
            return f.read().decode("cp1252", "replace")


def number(text):
    try:
        return float(text.strip().replace(",", "."))
    except ValueError:
        return float("nan")


def unit_label(unit):
    """"mA.h/cm²" as a label: "mA h cm^{-2}"."""
    out = []
    for i, side in enumerate(unit.replace("²", "2").replace("³", "3").split("/")):
        for part in side.split("."):
            name, power = re.fullmatch(r"(.*?)(-?\d)?", part).groups()
            power = int(power or 1) * (-1 if i else 1)
            name = {"Ohm": "\\Omega", "deg": "°"}.get(name, name.replace("Ohm", "\\Omega"))
            out.append(name if power == 1 else f"{name}^{{{power}}}")
    return " ".join(out)


def plain_name(text):
    name = re.sub(r"\W+", "_", text, flags=re.ASCII).strip("_") or "column"
    if not name.isidentifier() or keyword.iskeyword(name):
        name = "column_" + name
    if name.endswith(("_data", "_serr", "_perr", "_nerr")):
        name += "_"  # (these end the names of a dataset's columns)
    return name


def column(title):
    """(name, quantity, unit) of a column."""
    found = _COLUMN.fullmatch(title)
    what, unit = found.groups() if found else (title, None)
    if what == "control" and "/" in (unit or ""):
        unit = None  # ("control/V/mA": either)
    # (<I> is the mean of I)
    what = what.replace("<", "").replace(">", "").strip()
    name, quantity = COLUMNS.get(what) or (plain_name(what), what.replace("_", " "))
    return name, quantity, unit and unit_label(unit)


def conditions(lines):
    """What the header tells of the measurement, as variables."""
    out, settings = {}, {}
    for line in lines:
        name, colon, value = line.partition(" : ")
        name, value = name.strip(), value.strip()
        if colon:
            if not value:
                continue
            if name in TEXTS:
                out[TEXTS[name]] = fp.Value(value)
            elif name in NUMBERS:
                if m := re.match(rf"({_NUMBER})\s*(\S*)", value):
                    out[NUMBERS[name]] = fp.Value(
                        number(m[1]), unit=unit_label(m[2]) if re.fullmatch(_UNIT, m[2]) else m[2])
            elif name == "Acquisition started on":
                # (EC-Lab has the month first)
                for form in ("%m/%d/%Y %H:%M:%S", "%m/%d/%Y %H:%M:%S.%f"):
                    try:
                        out["started"] = fp.Value(datetime.datetime.strptime(value, form))
                        break
                    except ValueError:
                        pass
                else:
                    out["started"] = fp.Value(value)
        elif name and "technique" not in out and "ASCII FILE" not in name and \
                not name.startswith("Nb header"):
            out["technique"] = fp.Value(name)
        elif len(line) > 20 and line[0] != " ":
            settings[line[:20].strip()] = line[20:].split()
    for name, values in settings.items():
        # (one that differs between the sequences is no single value)
        if len(set(values)) != 1 or not re.fullmatch(_NUMBER, values[0]):
            continue
        if name == "dE/dt":
            unit = settings.get("dE/dt unit", [""])[0]
            out["scan_rate"] = fp.Value(
                number(values[0]), unit=unit_label(unit) if "/" in unit else unit)
        elif m := re.fullmatch(rf"(.+?) \(({_UNIT})\)", name):
            out[plain_name(m[1])] = fp.Value(number(values[0]), unit=unit_label(m[2]))
    return out


@fp.reader("Bio-Logic EC-Lab (.mpt)", extensions=[".mpt"])
def read_eclab_mpt(
    file: fp.File,
    split_cycles: fp.Switch("A folder for each cycle") = False,
    include_conditions: fp.Switch("Measurement conditions") = True,
):
    """Read a text file of Bio-Logic EC-Lab, with the units of its columns. The scan
    rate, the electrode, the time and other settings become variables. With a folder
    for each cycle, cycle_1/I and so on, an operation can be done in all of them."""
    lines = text_of(file).splitlines()
    count = next((int(m[1]) for line in lines[:10]
                  if (m := re.match(r"\s*Nb header lines\s*:\s*(\d+)", line))), None)
    if count is None:
        raise fp.Error("This is not a text file of EC-Lab: it has no \"Nb header lines\"")
    if not 1 <= count < len(lines):
        raise fp.Error("The file has no data")

    titles = lines[count - 1].rstrip("\t ").split("\t")
    columns, used = [], set()
    for title in titles:
        name, quantity, unit = column(title.strip() or "column")
        first, n = name, 2
        while name in used:
            name, n = f"{first}_{n}", n + 1
        used.add(name)
        columns.append((name, quantity, unit))

    rows, cut = [], 0
    for line in lines[count:]:
        if not line.strip():
            continue
        cells = line.split("\t")
        if len(cells) < len(titles):
            cut += 1
            continue
        rows.append([number(c) for c in cells[:len(titles)]])
    if cut:
        fp.warn(f"{cut} rows have too few values and were left out")
    if not rows:
        raise fp.Error("The file has no data")
    data = np.array(rows)

    out = {}
    names = [c[0] for c in columns]
    if split_cycles and "cycle_number" not in names:
        fp.warn("The file has no column \"cycle number\": its cycles are not separated")
        split_cycles = False
    if split_cycles:
        at = names.index("cycle_number")
        for cycle in np.unique(data[:, at][np.isfinite(data[:, at])]):
            folder = f"cycle_{int(round(cycle))}/"
            out[folder + "cycle"] = fp.Value(cycle)
            for i, (name, quantity, unit) in enumerate(columns):
                if i != at:
                    out[folder + name] = fp.Dataset(data[data[:, at] == cycle, i],
                                                    quantity=quantity, unit=unit)
    else:
        for i, (name, quantity, unit) in enumerate(columns):
            out[name] = fp.Dataset(data[:, i], quantity=quantity, unit=unit)
    if include_conditions:
        for name, value in conditions(lines[:count - 1]).items():
            out[name + "_set" if name in out else name] = value
    return out
