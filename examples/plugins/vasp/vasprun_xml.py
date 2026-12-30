# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.vasprun"
# name = "VASP vasprun.xml"
# version = "1.0.0"
# api = 1
# ///
"""Reads band structures and densities of states of VASP (vasprun.xml).

After the band structure and DOS plugins for Veusz by Leran Lu.
"""

import math
import xml.etree.ElementTree as ET

import numpy as np

import feusz.plugin as fp


def number(text):
    try:
        return float(text)
    except ValueError:
        return math.nan  # (VASP writes *** if a number is too long)


def table(element, row):
    rows = [[number(x) for x in (e.text or "").split()] for e in element.findall(row)]
    if len({len(r) for r in rows}) > 1:
        raise fp.Error("The file is damaged: rows have different lengths")
    return np.array(rows)


def value(root, *paths):
    """The number at the first of `paths` that is there; None if there is none."""
    for path in paths:
        e = root.find(path)
        if e is not None and e.text and math.isfinite(v := number(e.text)):
            return v
    return None


def spins(element):
    """[(ending of names, set)] for the spins of a set."""
    sets = element.findall("set")
    return [("", sets[0])] if len(sets) == 1 else list(zip(("_up", "_down"), sets))


def path_length(root, points):
    """How far along the path each k-point is, and where its straight parts meet."""
    basis = None
    for structure in root.findall(".//structure"):
        cell = structure.find("./crystal/varray[@name='basis']")
        if cell is not None:
            basis = table(cell, "v")  # (the last one)
    if basis is None or basis.shape != (3, 3):
        raise fp.Error("The file has no structure, which the lengths in k-space need")
    k = points @ (2 * np.pi * np.linalg.inv(basis).T)
    steps = np.linalg.norm(np.diff(k, axis=0), axis=1)
    # a path of lines ("line-mode"): it may go on somewhere else, with no length between
    lines = root.find("./kpoints/generation[@param='listgenerated']/i[@name='divisions']")
    each = int(lines.text) if lines is not None and lines.text else 0
    if each > 1:
        steps[each - 1::each] = 0
        corners = [*range(0, len(points), each), len(points) - 1]
    else:
        # (a list of points: where the direction changes)
        d = np.diff(k, axis=0)
        turns = [i for i in range(1, len(d))
                 if np.linalg.norm(np.cross(d[i - 1], d[i])) > 1e-6 * steps[i - 1] * steps[i]
                 or steps[i] == 0]
        corners = [0, *turns, len(points) - 1]
    at = np.concatenate(([0], np.cumsum(steps)))
    return at, np.unique(at[corners].round(9))


@fp.reader("VASP vasprun.xml", extensions=[".xml"])
def read_vasprun(
    file: fp.File,
    shift_fermi: fp.Switch("Energies from the Fermi energy") = True,
    import_dos: fp.Switch("Density of states") = True,
    import_bands: fp.Switch("Band structure") = True,
    energy_window: fp.Number("Only bands this near to the Fermi energy (eV, 0: all)", min=0) = 0,
    mirror_down: fp.Switch("Density of spin down as negative values") = False,
    conditions: fp.Switch("Conditions and results of the calculation") = True,
):
    """Read the total density of states and the bands of a vasprun.xml. The Fermi
    energy, the band gap among the k-points of the file, the total energy, the cutoff
    and others become variables. bands/corners has where the path turns, for lines
    in the plot."""
    try:
        root = ET.parse(file.path).getroot()
    except ET.ParseError as e:
        raise fp.Error(f"The file is damaged, or VASP did not finish: {e}") from None
    if root.tag != "modeling":
        raise fp.Error("This is not a vasprun.xml of VASP")
    # (the last step, if the atoms moved)
    steps = root.findall("calculation")
    if not steps:
        raise fp.Error("The file has no calculation")
    last = steps[-1]

    fermi = value(last, "./dos/i[@name='efermi']", ".//i[@name='efermi']")
    if fermi is None and (shift_fermi or energy_window):
        fp.warn("The file has no Fermi energy: energies are as in the file")
        shift_fermi, energy_window = False, 0
    zero = fermi if shift_fermi else 0
    energy = {"quantity": "E - E_F" if shift_fermi else "Energy", "unit": "eV"}
    out = {}

    states = last.find("./dos/total/array/set")
    if import_dos and states is not None:
        for ending, one in spins(states):
            rows = table(one, "r")
            if rows.ndim != 2 or rows.shape[1] < 3:
                raise fp.Error("The file is damaged: its density of states has no three columns")
            sign = -1 if mirror_down and ending == "_down" else 1
            out["dos/energy"] = fp.Dataset(rows[:, 0] - zero, **energy)
            out["dos/total" + ending] = fp.Dataset(sign * rows[:, 1], quantity="DOS",
                                                   unit="states eV^{-1}")
            out["dos/integrated" + ending] = fp.Dataset(sign * rows[:, 2],
                                                        quantity="Integrated DOS", unit="states")

    levels = last.find("./eigenvalues/array/set")
    points = root.find("./kpoints/varray[@name='kpointlist']")
    mesh = root.find("./kpoints/generation")
    if import_bands and levels is not None and points is not None:
        if mesh is not None and mesh.get("param") != "listgenerated":
            fp.warn("The k-points are a mesh, not a path: there are no bands to draw")
        else:
            at, corners = path_length(root, table(points, "v"))
            out["bands/k"] = fp.Dataset(at, quantity="Wave vector", unit="\\AA^{-1}")
            out["bands/corners"] = fp.Dataset(corners, quantity="Wave vector", unit="\\AA^{-1}")
            kept = 0
            for ending, one in spins(levels):
                bands = np.array([table(k, "r")[:, 0] for k in one.findall("set")]).T
                if bands.ndim != 2 or bands.shape[1] != len(at):
                    raise fp.Error("The file is damaged: bands and k-points do not fit")
                for i, band in enumerate(bands, 1):
                    if energy_window and (np.nanmin(band) > fermi + energy_window or
                                          np.nanmax(band) < fermi - energy_window):
                        continue
                    out[f"bands/band_{i}{ending}"] = fp.Dataset(band - zero, **energy)
                    kept += 1
            if not kept:
                fp.warn("No band is so near to the Fermi energy")
    if not out:
        fp.warn("The file has neither a density of states nor bands of those chosen")

    if fermi is not None:
        out["fermi_energy"] = fp.Value(fermi, unit="eV")
    if conditions:
        out |= about(root, last, levels)
    return out


def about(root, last, levels):
    """What was calculated, as variables."""
    out = {}
    for name, unit, found in (
        ("total_energy", "eV", value(last, "./energy/i[@name='e_0_energy']")),
        ("volume", "\\AA^3", value(root, "./structure[@name='finalpos']/crystal/i[@name='volume']")),
        ("cutoff", "eV", value(root, "./incar/i[@name='ENCUT']",
                               "./parameters//i[@name='ENMAX']")),
        ("atoms", None, value(root, "./atominfo/atoms")),
    ):
        if found is not None:
            out[name] = fp.Value(found, unit=unit)
    for name, path in (("system", "./parameters//i[@name='SYSTEM']"),
                       ("vasp_version", "./generator/i[@name='version']")):
        if text := (root.findtext(path) or "").strip():
            out[name] = fp.Value(text)

    # the gap between the highest level with electrons and the lowest without
    if levels is not None:
        rows = [table(k, "r") for _, one in spins(levels) for k in one.findall("set")]
        rows = np.concatenate([r for r in rows if r.ndim == 2 and r.shape[1] > 1] or
                              [np.empty((0, 2))])
        full, empty = rows[rows[:, 1] > 0.5, 0], rows[rows[:, 1] <= 0.5, 0]
        if len(full) and len(empty):
            out["band_gap"] = fp.Value(max(0.0, empty.min() - full.max()), unit="eV")
    return out
