# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.procspec"
# name = "Ocean Optics ProcSpec (.ProcSpec)"
# version = "1.0.0"
# api = 1
# ///
"""Reads the spectra Ocean Optics SpectraSuite saves (.ProcSpec).

After the ProcSpec reader for Veusz by Martinus Werts. A file is a ZIP archive with
the spectrum as XML (ps_0.xml). The names of its elements are not published; they
are those the package lightr for R reads.
"""

import datetime
import re
import xml.etree.ElementTree as ET
import zipfile

import numpy as np

import feusz.plugin as fp

STORED = {"darkSpectrum": "dark", "referenceSpectrum": "reference"}


def tag(element):
    return element.tag.rpartition("}")[2]


def find(root, name, skip=()):
    """The first element `name`, not looking into those named in `skip`."""
    if tag(root) == name:
        return root
    for child in root:
        if tag(child) not in skip:
            found = find(child, name, skip)
            if found is not None:
                return found
    return None


def values(root, name, skip=()):
    """The numbers in the first element `name`; None if there are none."""
    element = find(root, name, skip)
    if element is None:
        return None
    try:
        out = [float(e.text) for e in element.iter() if e.text and e.text.strip()]
    except ValueError:
        raise fp.Error(f"The file is damaged: <{name}> has something else than numbers") from None
    return np.array(out) if out else None


def single(root, name, skip=()):
    element = find(root, name, skip)
    return (element.text or "").strip() if element is not None else ""


def spectrum(data):
    """The datasets and variables of one spectrum; None if it is none."""
    # (SpectraSuite writes characters that are not allowed in XML)
    text = re.sub(r"[^\t\n\r\x20-\x7e]", "", data.decode("ascii", "ignore"))
    try:
        root = ET.fromstring(re.sub(r"^\s*<\?xml.*?\?>", "", text))
    except ET.ParseError as e:
        raise fp.Error(f"The file is damaged: {e}") from None

    # the dark and reference spectra have elements of the same names, which may come first
    x = values(root, "channelWavelengths", STORED)
    signal = values(root, "pixelValues", STORED)
    if x is None or signal is None:
        return None
    out = {
        "wavelength": fp.Dataset(x, quantity="Wavelength", unit="nm"),
        "intensity": fp.Dataset(signal, quantity="Intensity", unit="counts"),
    }
    times = {"intensity": single(root, "integrationTime", STORED)}
    for name, short in STORED.items():
        element = find(root, name)
        if element is None:
            continue
        y = values(element, "pixelValues")
        if y is not None:
            out[short] = fp.Dataset(y, quantity=f"{short.capitalize()} intensity", unit="counts")
            times[short] = single(element, "integrationTime")
    # what the program showed: a transmittance, for example, but which it is is not told
    if (y := values(root, "processedPixels")) is not None:
        out["processed"] = fp.Dataset(y, quantity="Processed")
    for name, y in out.items():
        if len(y.data) != len(x):
            raise fp.Error(f"The file is damaged: {len(x)} wavelengths, but {len(y.data)} values "
                           f"of {name}")

    variables = {}
    for name, short, scale, unit in (("integrationTime", "integration_time", 1e-3, "ms"),
                                     ("scansToAverage", "scans", 1, None),
                                     ("boxcarWidth", "boxcar_width", 1, None)):
        if re.fullmatch(r"\d+(\.\d+)?", text := single(root, name, STORED)):
            variables[short] = fp.Value(float(text) * scale, unit=unit)
    if text := single(root, "spectrometerClass"):
        variables["spectrometer"] = fp.Value(text.rpartition(".")[2])
    if text := single(root, "spectrometerSerialNumber"):
        variables["serial_number"] = fp.Value(text)
    if re.fullmatch(r"\d+", text := single(root, "milliTime", STORED)):
        variables["measured_utc"] = fp.Value(
            datetime.datetime(1970, 1, 1) + datetime.timedelta(milliseconds=int(text)))
    return out, variables, times


def absorbance(data, times):
    """The transmittance and absorbance, from the counts."""
    if "reference" not in data:
        fp.warn("The file has no reference spectrum: there is no absorbance")
        return {}
    if "dark" not in data:
        fp.warn("The file has no dark spectrum: the absorbance is calculated without it")
    if len({t for t in times.values() if t}) > 1:
        fp.warn("The spectra have different integration times: the absorbance is not right")
    dark = data["dark"].data if "dark" in data else 0
    signal, reference = data["intensity"].data - dark, data["reference"].data - dark
    with np.errstate(divide="ignore", invalid="ignore"):
        t = np.where(reference > 0, signal / reference, np.nan)
        a = np.where(t > 0, -np.log10(t), np.nan)
    return {"transmittance": fp.Dataset(t, quantity="Transmittance"),
            "absorbance": fp.Dataset(a, quantity="Absorbance")}


@fp.reader("Ocean Optics ProcSpec", extensions=[".procspec"])
def read_procspec(
    file: fp.File,
    stored: fp.Switch("Dark, reference and processed spectra") = True,
    compute_absorbance: fp.Switch("Calculate transmittance and absorbance") = False,
    conditions: fp.Switch("Measurement conditions") = True,
):
    """Read a spectrum of Ocean Optics SpectraSuite. The integration time, the scans,
    the spectrometer and the time become variables."""
    try:
        with zipfile.ZipFile(file.path) as z:
            names = sorted(n for n in z.namelist()
                           if n.lower().endswith(".xml") and "ooisignatures" not in n.lower())
            found = [s for n in names if (s := spectrum(z.read(n)))]
    except zipfile.BadZipFile:
        raise fp.Error("This is not a ProcSpec file") from None
    if not found:
        raise fp.Error("The file has no spectrum")

    out = {}
    for i, (data, variables, times) in enumerate(found, 1):
        folder = f"spectrum_{i}/" if len(found) > 1 else ""
        more = absorbance(data, times) if compute_absorbance else {}
        if not stored:
            data = {n: data[n] for n in ("wavelength", "intensity")}
        for name, value in {**data, **more, **(variables if conditions else {})}.items():
            out[folder + name] = value
    return out
