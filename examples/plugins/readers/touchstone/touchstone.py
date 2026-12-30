# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.touchstone"
# name = "Touchstone import"
# version = "1.0.0"
# api = 1
# ///
"""Reads Touchstone files, the network parameters of RF parts (.s1p, .s2p, ..., .ts).

After Touchstone Import for Veusz by William W. Wallace. Versions 1 and 2 of the
format:

- "# GHz S MA R 50" tells the unit, the parameter, the form of the pairs of numbers
  and the reference resistance.
- For each frequency come the elements row by row, but S11 S21 S12 S22 if there are
  two ports. Version 2 can say otherwise ([Two-Port Data Order], [Matrix Format]).
- Version 1 has Z, Y, H and G divided by the reference resistance or its inverse.
- The noise parameters of an amplifier may follow, with five numbers in a line.
"""

import os
import re

import numpy as np

import feusz.plugin as fp

HERTZ = {"Hz": 1.0, "kHz": 1e3, "MHz": 1e6, "GHz": 1e9}
FORMS = {"dB and phase": "DB", "Magnitude and phase": "MA", "Real and imaginary part": "RI"}


def text_of(file):
    try:
        with file.open() as f:
            return f.read()
    except UnicodeDecodeError:
        with file.open("rb") as f:
            return f.read().decode("cp1252", "replace")


def floats(words, line):
    try:
        return [float(w) for w in words]
    except ValueError:
        raise fp.Error(f"Line {line} should have numbers only") from None


class Touchstone:
    def __init__(self, text, ports):
        self.ports = ports
        self.unit, self.parameter, self.form, self.reference = "GHz", "S", "MA", [50.0]
        self.version, self.order, self.matrix = 1, "21_12", "full"
        self.rows, self.noise, self.comments = [], [], []
        part = "network"
        option = False
        for number, raw in enumerate(text.splitlines(), 1):
            line, _, comment = (p.strip() for p in raw.partition("!"))
            if comment and not self.rows:
                self.comments.append(comment)
            if not line:
                continue
            if line.startswith("#"):
                # (only the first counts)
                if not option:
                    self.options(line[1:].split(), number)
                option = True
            elif line.startswith("["):
                name, _, value = line[1:].partition("]")
                part = self.keyword(name.strip().lower(), value.split(), number)
                if part == "end":
                    break
            elif part == "reference":
                self.reference += floats(line.split(), number)
            elif part == "noise":
                self.noise.append(floats(line.split(), number))
            elif part == "network":
                self.rows.append((number, floats(line.split(), number)))
        if not option:
            fp.warn("The file does not tell its units: they are taken as # GHz S MA R 50")
        if not self.rows:
            raise fp.Error("The file has no network parameters")

    def options(self, words, line):
        i = 0
        while i < len(words):
            word = words[i].upper()
            units = {u.upper(): u for u in HERTZ}
            if word in units:
                self.unit = units[word]
            elif word in ("S", "Y", "Z", "H", "G"):
                self.parameter = word
            elif word in ("DB", "MA", "RI"):
                self.form = word
            elif word == "R":
                self.reference = floats(words[i + 1:], line) or [50.0]
                break
            else:
                raise fp.Error(f"Line {line} has '{words[i]}', which is not known")
            i += 1

    def keyword(self, name, words, line):
        """Takes a line [name] of version 2; returns what follows it."""
        try:
            if name == "version":
                self.version = float(words[0])
            elif name == "number of ports":
                self.ports = int(words[0])
            elif name == "two-port data order":
                self.order = words[0]
            elif name == "matrix format":
                self.matrix = words[0].lower()
            elif name == "reference":
                self.reference = floats(words, line)
                return "reference"
            elif name == "network data":
                return "network"
            elif name == "noise data":
                return "noise"
            elif name == "end":
                return "end"
            elif name.startswith("mixed-mode"):
                raise fp.Error("Mixed-mode parameters cannot be read")
        except (IndexError, ValueError):
            raise fp.Error(f"Line {line}: [{name}] needs a value") from None
        return "other"

    def places(self):
        """The places in the matrix of the pairs of numbers, in their order."""
        n = self.ports
        if self.matrix == "lower":
            return [(r, c) for r in range(n) for c in range(r + 1)]
        if self.matrix == "upper":
            return [(r, c) for r in range(n) for c in range(r, n)]
        both = [(r, c) for r in range(n) for c in range(n)]
        if n == 2 and self.order != "12_21":
            both = [(c, r) for r, c in both]
        return both

    def numbers(self):
        """(frequencies, {(row, column): pairs}); takes the noise of version 1 out."""
        if self.ports is None:
            # (each frequency starts a line, which has then an odd number of them)
            starts = [i for i, (_, row) in enumerate(self.rows) if len(row) % 2]
            end = starts[1] if len(starts) > 1 else len(self.rows)
            pairs = (sum(len(row) for _, row in self.rows[:end]) - 1) / 2
            self.ports = round(pairs ** 0.5)
            if not self.ports or self.ports ** 2 != pairs:
                raise fp.Error("The number of ports is not known. Name the file .s2p, for example")
        places = self.places()
        size = 1 + 2 * len(places)
        records, now = [], []
        for i, (line, row) in enumerate(self.rows):
            if not now and records and row[0] <= records[-1][0]:
                if self.ports == 2 and self.version < 2 and len(row) == 5:
                    self.noise = [r for _, r in self.rows[i:]]
                    break
                raise fp.Error(f"Line {line}: the frequency does not increase")
            now += row
            if len(now) > size:
                raise fp.Error(f"Line {line}: {size} numbers are needed for each frequency with "
                               f"{self.ports} ports, not {len(now)}")
            if len(now) == size:
                records.append(now)
                now = []
        if now or not records:
            raise fp.Error("The file is cut off, or has another number of ports than its name")
        data = np.array(records)
        pairs = {place: data[:, 1 + 2 * i:3 + 2 * i] for i, place in enumerate(places)}
        for (r, c), values in list(pairs.items()):
            pairs.setdefault((c, r), values)
        return data[:, 0], dict(sorted(pairs.items()))

    def scale(self, r, c):
        """(what the numbers of an element are multiplied with, its unit)"""
        impedance, admittance = "\\Omega", "S"
        z = self.reference[r] if r < len(self.reference) else self.reference[0]
        unit, by = {"Z": (impedance, z), "Y": (admittance, 1 / z)}.get(self.parameter, (None, 1))
        if self.parameter in "HG" and r == c:
            unit, by = (impedance, z) if (self.parameter == "H") == (r == 0) else (admittance, 1 / z)
        return (by if self.version < 2 else 1), unit


def converted(pairs, form, to, by, unwrap):
    """The two columns of a pair in the form `to`, multiplied with `by`."""
    a, b = pairs.T
    if form == to:
        a, b = (a * by, b * by) if form == "RI" else \
            (a + 20 * np.log10(by), b) if form == "DB" else (a * by, b)
    else:
        z = (a + 1j * b if form == "RI" else
             (a if form == "MA" else 10 ** (a / 20)) * np.exp(1j * np.deg2rad(b))) * by
        if to == "RI":
            return z.real, z.imag
        a, b = np.abs(z), np.angle(z, deg=True) if form == "RI" else b
        if to == "DB":
            with np.errstate(divide="ignore"):
                a = np.where(a > 0, 20 * np.log10(a), np.nan)
    if unwrap and to != "RI":
        b = np.unwrap(b, period=360)
    return a, b


@fp.reader("Touchstone", extensions=[*(f".s{n}p" for n in range(1, 17)), ".snp", ".ts"])
def read_touchstone(
    file: fp.File,
    output_format: fp.Choice("Values", [*FORMS, "As in the file"]) = "dB and phase",
    freq_unit: fp.Choice("Unit of the frequency", ["As in the file", *HERTZ]) = "As in the file",
    unwrap_phase: fp.Switch("Phase without jumps") = False,
):
    """Read the S, Y, Z, H or G parameters of a Touchstone file as datasets such as
    S21_dB and S21_deg. The reference impedance, the number of ports and the comments
    become variables, noise parameters the folder noise."""
    found = re.search(r"\.[a-z](\d+)p$", os.path.basename(file.path), re.IGNORECASE)
    t = Touchstone(text_of(file), int(found[1]) if found else None)
    frequency, elements = t.numbers()
    unit = t.unit if freq_unit == "As in the file" else freq_unit
    to = FORMS.get(output_format, t.form)
    frequencies = {"quantity": "Frequency", "unit": unit}

    out = {"freq": fp.Dataset(frequency * HERTZ[t.unit] / HERTZ[unit], **frequencies)}
    for (r, c), pairs in elements.items():
        by, of = t.scale(r, c)
        a, b = converted(pairs, t.form, to, by, unwrap_phase)
        between = "_" if t.ports > 9 else ""
        name = f"{t.parameter}{between}{r + 1}{between}{c + 1}"
        label = f"{t.parameter}_{{{r + 1}{',' if between else ''}{c + 1}}}"
        for ending, values, quantity, u in {
            "DB": (("dB", a, f"|{label}|", "dB" + (f" {of}" if of else "")),
                   ("deg", b, f"Phase of {label}", "°")),
            "MA": (("mag", a, f"|{label}|", of), ("deg", b, f"Phase of {label}", "°")),
            "RI": (("re", a, f"Re({label})", of), ("im", b, f"Im({label})", of)),
        }[to]:
            out[f"{name}_{ending}"] = fp.Dataset(values, quantity=quantity, unit=u)

    if t.noise:
        if any(len(row) != 5 for row in t.noise):
            fp.warn("The noise parameters were left out: they need five numbers in a line")
        else:
            f, fmin, gamma, angle, rn = np.array(t.noise).T
            by = 1 if t.version >= 2 else t.reference[0]
            out |= {
                "noise/freq": fp.Dataset(f * HERTZ[t.unit] / HERTZ[unit], **frequencies),
                "noise/F_min": fp.Dataset(fmin, quantity="Minimum noise figure", unit="dB"),
                "noise/gamma_opt": fp.Dataset(gamma, quantity="|\\Gamma_{opt}|"),
                "noise/gamma_opt_deg": fp.Dataset(angle, quantity="Phase of \\Gamma_{opt}",
                                                  unit="°"),
                "noise/R_n": fp.Dataset(rn * by, quantity="Noise resistance", unit="\\Omega"),
            }

    if len(set(t.reference)) == 1:
        out["z0"] = fp.Value(t.reference[0], unit="\\Omega")
    else:
        for i, z in enumerate(t.reference, 1):
            out[f"z0_{i}"] = fp.Value(z, unit="\\Omega")
    out["ports"] = fp.Value(t.ports)
    out["parameter"] = fp.Value(t.parameter)
    if t.comments:
        out["comments"] = fp.Value("\n".join(t.comments))
    return out
