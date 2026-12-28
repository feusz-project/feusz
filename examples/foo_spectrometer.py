# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.foo"
# name = "Foo spectrometer"
# version = "1.0.0"
# api = 1
# ///
"""An example of a Feusz plugin. Copy it and change it as you like; the manual
explains it under "Writing a plugin"."""

import numpy as np

import feusz.plugin as fp


@fp.reader("Foo spectrometer", extensions=[".foo"])
def read_foo(
    file: fp.File,
    channel: fp.Integer("Channel", min=1) = 1,
    dark: fp.Switch("Subtract the dark counts") = False,
):
    """Spectra of the Foo 3000."""
    with file.open() as f:
        if f.readline().strip() != "Foo 3000":
            raise fp.Error("This is not a file of the Foo 3000")
        # lines such as "temperature 295.3", up to an empty one
        header = {}
        for line in f:
            if not line.strip():
                break
            name, _, value = line.strip().partition(" ")
            header[name] = value
        # columns: the wavelength, then the counts of each channel
        rows = np.loadtxt(f, ndmin=2)

    if channel >= rows.shape[1]:
        raise fp.Error(f"The file has {rows.shape[1] - 1} channels, not {channel}")
    counts = rows[:, channel]
    errors = np.sqrt(counts)
    if dark:
        if "dark" in header:
            counts = counts - float(header["dark"])
        else:
            fp.warn("The file does not tell the dark counts: none were subtracted")

    return {
        "wavelength": rows[:, 0],
        "counts": fp.Dataset(counts, serr=errors),
        "temperature": fp.Value(float(header["temperature"]), error=0.1),
        "sample": fp.Value(header["sample"]),
    }
