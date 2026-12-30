# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "omnic.spa"
# name = "OMNIC SPA import"
# version = "2.0.0"
# api = 1
# ///
"""Reads the infrared and Raman spectra Thermo Scientific OMNIC saves (.spa).

SPA is the default file type of Thermo Scientific(TM) OMNIC Series Software(TM).
Its layout is not published. What is used here was found out by others, see
https://www.spectrochempy.fr/latest/devguide/file_formats/omnic/spa.html, and was
compared with a file. All numbers are little-endian:

    0    "Spectral Data File"
    30   the title, 256 bytes
    294  uint16: the number of sections
    296  uint32: a time, in seconds from 1899-12-31 UTC
    304  16 bytes for each section: uint16 kind, uint32 offset, uint32 size
"""

import datetime
import keyword
import os
import re
import struct
import zlib

import numpy as np

import feusz.plugin as fp

MAGIC = b"Spectral Data File"
ZERO_TIME = datetime.datetime(1899, 12, 31)

# kinds of sections
HEADER, VALUES, COMMENT, HISTORY = 2, 3, 4, 27
LIBRARY, SAMPLE_IFG, BACKGROUND_IFG, PARAMETERS, EXPERIMENT = 83, 102, 103, 106, 130

# codes of the header: the dataset's name, and the label of an axis for it
X_KINDS = {
    1: ("wavenumber", "Wavenumber (cm^{-1})"),
    2: ("point", "Data point"),
    3: ("wavelength", "Wavelength (nm)"),
    4: ("wavelength", "Wavelength (\u03bcm)"),
    32: ("raman_shift", "Raman shift (cm^{-1})"),
}
Y_KINDS = {
    11: ("reflectance", "Reflectance (%)"),
    12: ("log_1_R", "log(1/R)"),
    15: ("single_beam", "Single beam"),
    16: ("transmittance", "Transmittance (%)"),
    17: ("absorbance", "Absorbance"),
    20: ("kubelka_munk", "Kubelka-Munk"),
    21: ("reflectance", "Reflectance"),
    22: ("detector_signal", "Detector signal (V)"),
    23: ("transmittance", "Transmittance"),
    26: ("photoacoustic", "Photoacoustic"),
    31: ("raman_intensity", "Raman intensity"),
}


def told(label):
    """The quantity and unit in a label, for a dataset."""
    quantity, _, unit = label.partition(" (")
    return {"quantity": quantity, "unit": unit.removesuffix(")")}


class Spa:
    """The sections of a file."""

    def __init__(self, data):
        if not data.startswith(MAGIC):
            raise fp.Error("This is not an OMNIC SPA file")
        self.data = data
        self.places = {}
        count = self.number("H", 294)
        for i in range(count):
            kind, offset, size = struct.unpack_from("<HII", data, 304 + 16 * i)
            self.places.setdefault(kind, (offset, size))

    def __contains__(self, kind):
        return kind in self.places

    def number(self, form, offset):
        return struct.unpack_from("<" + form, self.data, offset)[0]

    def field(self, kind, form, offset):
        """A number of a section; None if it does not reach so far."""
        start, size = self.places.get(kind, (0, 0))
        if offset + 4 > size:
            return None
        return self.number(form, start + offset)

    def section(self, kind):
        start, size = self.places.get(kind, (0, 0))
        return self.data[start:start + size]

    def floats(self, kind, count=None):
        start, size = self.places[kind]
        if count is None:
            count = size // 4
        elif count * 4 > size:
            raise fp.Error(f"The file should have {count} points, but has {size // 4}")
        return np.frombuffer(self.data, "<f4", count, start)


def decoder(data, encoding):
    """What decodes the texts of a file, `data` being all of them: they are in
    the encoding of the computer that wrote it, which the file does not tell."""
    try:
        data.decode(encoding)
    except (UnicodeDecodeError, LookupError):
        encoding = "cp1252"
        try:
            # (Western texts can be valid here too, but have no kana)
            if re.search("[\u3041-\u30fa]", data.decode("cp932")):
                encoding = "cp932"
        except UnicodeDecodeError:
            pass
    return lambda text: text.split(b"\0")[0].decode(encoding, "replace").replace(
        "\r\n", "\n").strip()


def folder_name(text):
    """`text` as folders that expressions can name: letters from A to Z, digits
    and "_"."""
    parts = []
    for whole in text.split("/"):
        part = re.sub(r"\W", "_", whole.strip(), flags=re.ASCII).strip("_")
        if not whole.isascii():
            # (two names in Japanese must not become the same one)
            part = (part + "_" if part else "") + f"{zlib.crc32(whole.encode()):08x}"
        if not part:
            continue
        if not part.isidentifier() or keyword.iskeyword(part):
            part = "spectrum_" + part
        if part.endswith(("_data", "_serr", "_perr", "_nerr")):
            part += "_"  # (these end the names of a dataset's columns)
        if not whole.isascii():
            fp.warn(f"'{whole}' is named {part}, as expressions can only use the letters A to Z. "
                    "Give a Folder to have another name")
        parts.append(part)
    return "/".join(parts)


@fp.reader("OMNIC SPA", extensions=[".spa"])
def read_spa(
    file: fp.File,
    folder: fp.Text("Folder") = "{file}",
    conditions: fp.Switch("Measurement conditions") = True,
    history: fp.Switch("Processing history and experiment") = False,
    interferograms: fp.Switch("Interferograms") = False,
):
    """Read a spectrum of Thermo Scientific OMNIC, with its title, time and
    conditions as variables. In the name of the folder, {file} is the name of the
    file and {title} the title of the spectrum. The history can have names of
    people and folders."""
    with file.open("rb") as f:
        data = f.read()
    try:
        spa = Spa(data)
        return _read(spa, file, folder, conditions, history, interferograms)
    except (struct.error, ValueError):
        raise fp.Error("The file is damaged or cut off") from None


def _read(spa, file, folder, conditions, history, interferograms):
    if HEADER not in spa or VALUES not in spa:
        raise fp.Error("The file has no spectrum")

    # the spectrum
    points = spa.field(HEADER, "I", 4)
    x_code, y_code = spa.field(HEADER, "B", 8), spa.field(HEADER, "B", 12)
    first, last = spa.field(HEADER, "f", 16), spa.field(HEADER, "f", 20)
    x_name, x_label = X_KINDS.get(x_code, ("x", "x"))
    y_name, y_label = Y_KINDS.get(y_code, ("intensity", "Intensity"))
    if x_code not in X_KINDS or y_code not in Y_KINDS:
        fp.warn(f"The units of this file are not known (codes {x_code} and {y_code})")
    out = {
        x_name: fp.Dataset(np.linspace(first, last, points, dtype=np.float64), **told(x_label)),
        y_name: fp.Dataset(spa.floats(VALUES, points), **told(y_label)),
        "x_label": fp.Value(x_label),
        "y_label": fp.Value(y_label),
    }

    # its texts
    raw_title = spa.data[30:286].split(b"\0")[0]
    raw_history, raw_comment = spa.section(HISTORY), spa.section(COMMENT)
    text = decoder(raw_title + b"\n" + raw_history + b"\n" + raw_comment, file.encoding)
    title, past = text(raw_title), text(raw_history)
    if title:
        out["title"] = fp.Value(title)
    if comment := text(raw_comment):
        out["comment"] = fp.Value(comment)

    # its time, which is no date in files from libraries
    seconds = spa.number("I", 296)
    if seconds and LIBRARY not in spa:
        time = ZERO_TIME + datetime.timedelta(seconds=seconds)
        out["saved_utc"] = fp.Value(time)
        # (only the texts tell the time zone, if at all)
        if zone := re.search(r"\((?:GMT|UTC)([+-])(\d\d):(\d\d)\)", title + "\n" + past):
            sign = -1 if zone[1] == "-" else 1
            out["saved_local"] = fp.Value(time + sign * datetime.timedelta(
                hours=int(zone[2]), minutes=int(zone[3])))

    if conditions:
        def add(name, value):
            # (0 where it is not known)
            if value:
                out["conditions/" + name] = fp.Value(value)

        add("sample_scans", spa.field(HEADER, "I", 36))
        add("background_scans", spa.field(HEADER, "I", 52))
        add("collection_time_s", (spa.field(HEADER, "I", 68) or 0) / 100)
        add("laser_wavenumber", spa.field(HEADER, "f", 80))
        add("aperture", spa.field(HEADER, "f", 92))
        if x_code == 32:
            add("excitation_wavenumber", spa.field(HEADER, "f", 96))
        add("high_pass_filter", spa.field(PARAMETERS, "f", 20))
        add("low_pass_filter", spa.field(PARAMETERS, "f", 24))
        add("gain", spa.field(PARAMETERS, "f", 44))
        add("mirror_velocity", spa.field(PARAMETERS, "f", 48))
        # (told in the history only, in the language of OMNIC)
        if found := re.search(r"(?:Resolution|分解能)\s*:\s*(\d+(?:\.\d+)?)", past):
            add("resolution", float(found[1]))

    if history:
        if past:
            out["history"] = fp.Value(past)
        experiment = spa.section(EXPERIMENT)
        # (the layout of other kinds of this section is not known)
        if experiment[:1] == b"\x79" and len(experiment) >= 413:
            for name, start, end in (("title", 90, 154), ("description", 154, 413),
                                     ("file", 10, 90)):
                if words := text(experiment[start:end]):
                    out["experiment/" + name] = fp.Value(words)

    if interferograms:
        found = [(name, spa.floats(kind)) for name, kind in
                 (("sample", SAMPLE_IFG), ("background", BACKGROUND_IFG)) if kind in spa]
        if not found:
            fp.warn("The file has no interferograms")
        peak = spa.field(HEADER, "I", 32)
        laser, spacing = spa.field(HEADER, "f", 80), spa.field(HEADER, "f", 84)
        for name, signal in found:
            out[f"interferogram/{name}"] = signal
            # the optical path difference, from the peak of the sample's
            if laser and spacing:
                out[f"interferogram/{name}_path_cm"] = (
                    (np.arange(len(signal)) - float(peak)) * spacing / (2 * laser))

    stem = os.path.splitext(os.path.basename(file.path))[0]
    where = folder_name(folder.replace("{file}", stem.replace("/", "_"))
                        .replace("{title}", title.replace("/", "_")))
    return {(where + "/" if where else "") + name: value for name, value in out.items()}
