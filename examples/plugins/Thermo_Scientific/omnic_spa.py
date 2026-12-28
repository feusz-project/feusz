# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "omnic.spa"
# name = "OMNIC SPA import"
# version = "1.0.0"
# api = 1
# ///
"""Reads spectra saved by Thermo Scientific OMNIC (.spa)."""

import struct

import numpy as np

import feusz.plugin as fp

MAGIC = b"Spectral Data File"
AUTO = "{auto}"
# kinds of the sections a file has
HEADER, INTENSITIES = 2, 3


def sections(data):
    """{kind: (offset, size)}, from the table near the start of the file."""
    count, = struct.unpack_from("<H", data, 294)
    found = {}
    for i in range(count):
        kind, offset, size = struct.unpack_from("<HII", data, 304 + 16 * i)
        found.setdefault(kind, (offset, size))
    return found


def text(data, encoding):
    """The text up to its zero byte. The file does not tell its encoding."""
    data = data.split(b"\0")[0]
    for name in (encoding, "cp932"):
        try:
            return data.decode(name).strip()
        except (UnicodeDecodeError, LookupError):
            pass
    return data.decode("latin-1").strip()


@fp.reader("OMNIC SPA", extensions=[".spa"])
def read_spa(
    file: fp.File,
    x_name: fp.Text("X-axis name") = "wavenumber",
    y_name: fp.Text("Y-axis name") = AUTO,
):
    """Read a spectrum from a Thermo Scientific OMNIC SPA file. The name
    {auto} is the title of the spectrum."""
    with file.open("rb") as f:
        data = f.read()
    if not data.startswith(MAGIC):
        raise fp.Error("This is not an OMNIC SPA file")
    try:
        found = sections(data)
        if HEADER not in found or INTENSITIES not in found:
            raise fp.Error("The file has no spectrum")
        header = found[HEADER][0]
        points, = struct.unpack_from("<I", data, header + 4)
        first, last = struct.unpack_from("<ff", data, header + 16)
        offset, size = found[INTENSITIES]
        if points * 4 > size:
            raise fp.Error(f"The file should have {points} points, but has {size // 4}")
        y = np.frombuffer(data, "<f4", points, offset)
    except (struct.error, ValueError):
        raise fp.Error("The file is damaged or cut off") from None

    if y_name == AUTO:
        # (a "/" would make a folder)
        y_name = text(data[30:285], file.encoding).replace("/", "_") or "intensity"
    if x_name == y_name:
        raise fp.Error("The X-axis and the Y-axis need different names")
    return {x_name: np.linspace(first, last, points), y_name: y}
