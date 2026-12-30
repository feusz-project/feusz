# SPDX-License-Identifier: GPL-3.0-or-later
"""examples/plugins: each with its file, and with files made here for what those do
not have."""

import json
import os
import re
import sqlite3
import tempfile
import unittest
import warnings
import zipfile

import numpy as np

import feusz

EXAMPLES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "examples",
                        "plugins")


class ExamplePlugins(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def example(self, *names):
        return os.path.join(EXAMPLES, *names)

    def made(self, name, data):
        path = os.path.join(self.dir, name)
        with open(path, "wb") as f:
            f.write(data if isinstance(data, bytes) else data.encode())
        return path

    def read(self, reader, file, **settings):
        """(document, what was told)"""
        doc = feusz.Document()
        with warnings.catch_warnings(record=True) as told:
            warnings.simplefilter("always")
            doc.ImportFilePlugin(reader, file, **settings)
        return doc, "\n".join(str(w.message) for w in told)

    def values(self, doc, name):
        return np.array(doc.GetData(name)[0])

    def units(self, doc, *names):
        """Their units, as they are saved."""
        path = os.path.join(self.dir, "units.fsz")
        doc.Save(path, with_data=True)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        out = []
        for name in names:
            found = re.search(r"'%s': \w+\((.*?)\),?\n" % name, text, re.DOTALL)
            unit = re.search(r"unit='(.*?)'", found[1])
            out.append(unit[1].replace("\\\\", "\\") if unit else None)
        return out

    def test_eclab(self):
        name = "example.eclab_mpt:read_eclab_mpt"
        self.assertEqual(feusz.load_plugin(self.example("readers", "biologic", "eclab_mpt.py")), [name])
        file = self.example("readers", "biologic", "ferricyanide_cv.mpt")
        doc, told = self.read(name, file)
        self.assertEqual(told, "")
        self.assertEqual(doc.GetDatasets(),
                         ["Ewe", "I", "cycle_number", "mode", "ox_red", "time"])
        for variable, value in (("scan_rate", 50), ("electrode_area", 0.0707), ("E1", 0.6),
                                ("technique", "Cyclic Voltammetry"),
                                ("started", "2026-01-15T14:22:10")):
            self.assertEqual(doc.GetVariable(variable), value)
        self.assertEqual(self.units(doc, "I", "ox_red", "scan_rate", "electrode_area"),
                         ["mA", None, "mV s^{-1}", "cm^{2}"])
        doc, _ = self.read(name, file, split_cycles=True, include_conditions=False)
        self.assertEqual(sorted(doc.GetParts("variable")), ["cycle_1/cycle", "cycle_2/cycle"])
        self.assertEqual(sum(len(self.values(doc, f"cycle_{i}/I")) for i in (1, 2)), 142)

        # impedances, commas in numbers, bytes that are not UTF-8, and rows cut off
        text = ("EC-Lab ASCII FILE\nNb header lines : 6\n\nPotentio Electrochemical Impedance\n"
                "Characteristic mass : 1,5 mg\n"
                "freq/Hz\tRe(Z)/Ohm\t-Im(Z)/Ohm\t<I>/mA\tI/µA\tQ charge/discharge/mA.h\t"
                "control/V/mA\t\n"
                "1,0e3\t10\t-2,5\t1\t2\t3\t4\t\n1\t2\n10\tXXX\t3\t1\t2\t3\t4\t\n")
        doc, told = self.read(name, self.made("z.mpt", text.encode("cp1252")))
        self.assertEqual(told.count("1 rows have too few values"), 1)
        self.assertEqual(sorted(doc.GetDatasets()),
                         ["I", "I_2", "Q_charge_discharge", "Re_Z", "control", "freq",
                          "minus_Im_Z"])
        self.assertEqual(self.units(doc, "Re_Z", "Q_charge_discharge", "control", "I_2"),
                         ["\\Omega", "mA h", None, "\u00b5A"])
        self.assertEqual(list(self.values(doc, "freq")), [1000, 10])
        np.testing.assert_array_equal(self.values(doc, "Re_Z"), [10, np.nan])
        self.assertEqual(self.values(doc, "minus_Im_Z")[0], -2.5)
        self.assertEqual(doc.GetVariable("characteristic_mass"), 1.5)
        with self.assertRaisesRegex(RuntimeError, "not a text file of EC-Lab"):
            self.read(name, self.made("no.mpt", "a\tb\n1\t2\n"))

    def test_json(self):
        name = "example.json:read_json"
        self.assertEqual(feusz.load_plugin(self.example("readers", "json", "json_import.py")), [name])
        doc, told = self.read(name, self.example("readers", "json", "experiment.json"))
        self.assertEqual(told, "")
        self.assertEqual(doc.GetDatasets(), ["samples/conc_uM", "samples/id",
                                             "samples/peak_abs", "spectrum/absorbance",
                                             "spectrum/wavelength"])
        self.assertEqual(doc.GetVariable("temperature"), 298.15)
        self.assertEqual(doc.GetVariable("measured"), "2026-01-15T14:22:10")
        self.assertEqual(doc.GetData("spectrum/absorbance")[1][0], 0.015)

        def made(data, **settings):
            return self.read(name, self.made("a.json", json.dumps(data)), **settings)

        # names that would be the same stay different ones
        doc, told = made({"\u6e29\u5ea6": 1, "\u5727\u529b": 2, "a b": [1], "a_b": [2]})
        self.assertEqual(len(doc.GetParts("variable")), 2)
        self.assertEqual(told.count("can only have the letters A to Z"), 2)
        self.assertEqual(doc.GetDatasets(), ["a_b", "a_b_2"])
        doc, told = made({"t (s)": [0, None], "r": [[1], [1, 2]], "n": float("inf"),
                          "x": {"values": [1, 2], "error": [1]}}, split_units=True)
        self.assertEqual(doc.GetDatasets(), ["t", "x"])
        self.assertIn("'r' was left out", told)
        self.assertIn("'n' was left out", told)
        self.assertIn("errors of 'x' do not fit", told)
        doc, _ = made({"a": [{"b": {"im": [[1, 2], [3, 4]]}}]}, root="a.0.b")
        self.assertEqual(doc.GetDatasets(), ["im"])
        with self.assertRaisesRegex(RuntimeError, "There is no 'q' of 'a.q'"):
            made({"a": {}}, root="a.q")
        with self.assertRaisesRegex(RuntimeError, "Line 1, column 2 is not JSON"):
            self.read(name, self.made("b.json", "{"))

    def test_sqlite(self):
        name, rowwise = "example.sqlite:read_sqlite", "example.sqlite:read_sqlite_rowwise"
        self.assertEqual(feusz.load_plugin(self.example("readers", "sqlite", "sqlite_import.py")),
                         [name, rowwise])
        file = self.example("readers", "sqlite", "measurements.sqlite")
        with open(file, "rb") as f:
            before = f.read()
        doc, told = self.read(name, file, conditions="conditions")
        self.assertIn("There are also: rowwise_series", told)
        self.assertEqual(doc.GetDatasets(), ["catalyst", "conversion_pct", "run_date",
                                             "selectivity_pct", "temperature_K"])
        self.assertEqual(doc.GetVariable("pressure"), 1)
        self.assertEqual(doc.GetVariable("started"), "2026-01-10T08:45:00")
        doc, _ = self.read(name, file, query="SELECT avg(temperature_K) AS t FROM catalysis")
        self.assertEqual(doc.GetDatasets(), ["t"])
        doc, _ = self.read(name, file, all_tables=True, conditions="conditions")
        self.assertIn("catalysis/catalyst", doc.GetDatasets())
        self.assertNotIn("conditions/name", doc.GetDatasets())
        doc, _ = self.read(rowwise, file)
        self.assertEqual(doc.GetDatasets(), ["absorbance", "wavelength_nm"])
        self.assertEqual(self.values(doc, "wavelength_nm")[-1], 650)
        for settings, problem in ((dict(query="DROP TABLE catalysis"), "begin with SELECT"),
                                  (dict(query="WITH a AS (SELECT 1) DELETE FROM catalysis"),
                                   "readonly"),
                                  (dict(table="no"), "There is no table 'no'"),
                                  (dict(conditions="catalysis"), "6 rows and 5 columns")):
            with self.assertRaisesRegex(RuntimeError, problem):
                self.read(name, file, **settings)
        with open(file, "rb") as f:
            self.assertEqual(f.read(), before)

        path = os.path.join(self.dir, "a #1%20.db")
        c = sqlite3.connect(path)
        c.execute('CREATE TABLE t ("T (K)", code, raw, "\u6e29\u5ea6")')
        c.execute("INSERT INTO t VALUES ('300', '007', x'00', 1), (NULL, '008', x'01', 2)")
        c.commit()
        c.close()
        doc, told = self.read(name, path, split_units=True)
        self.assertEqual(self.units(doc, "T"), ["K"])
        self.assertIn("'raw' was left out", told)
        self.assertEqual(sorted(doc.GetDatasets()), ["T", "code", "\u6e29\u5ea6"])
        np.testing.assert_array_equal(self.values(doc, "T"), [300, np.nan])
        with self.assertRaisesRegex(RuntimeError, "SQLite: "):
            self.read(name, self.made("no.db", "x" * 2000))

    def test_tektronix(self):
        name = "example.tektronix:read_tektronix_csv"
        self.assertEqual(feusz.load_plugin(self.example("readers", "tektronix", "tektronix_csv.py")),
                         [name])
        file = self.example("readers", "tektronix", "rc_step_response.csv")
        doc, _ = self.read(name, file)
        self.assertEqual(doc.GetDatasets(), ["ch1", "time"])
        self.assertEqual(doc.GetVariable("sample_interval"), 5e-5)
        self.assertEqual(doc.GetVariable("model"), "TDS2024C")
        doc, _ = self.read(name, file, zero_time=True, include_settings=False)
        self.assertEqual(self.values(doc, "time")[0], 0)
        self.assertEqual(doc.GetParts("variable"), [])
        # a unit for each channel, and a value that is missing in one
        text = ("Model,MDO3024\nHorizontal Units,s\nSample Interval,4e-09\n"
                "Vertical Units,V,A\nVertical Scale,0.5,0.01\nLabel,,\n,\n"
                "TIME,CH1,CH2\n0,1,2\n1,,3\n")
        doc, _ = self.read(name, self.made("m.csv", text))
        self.assertEqual(doc.GetDatasets(), ["ch1", "ch2", "time"])
        np.testing.assert_array_equal(self.values(doc, "ch1"), [1, np.nan])
        self.assertEqual(list(self.values(doc, "ch2")), [2, 3])
        self.assertEqual(self.units(doc, "ch1", "ch2", "vertical_scale_ch2"), ["V", "A", "A"])
        self.assertEqual(sorted(doc.GetParts("variable")),
                         ["model", "sample_interval", "vertical_scale_ch1",
                          "vertical_scale_ch2"])
        with self.assertRaisesRegex(RuntimeError, "not a CSV file of a Tektronix"):
            self.read(name, self.made("no.csv", "a,b\n1,2\n"))

    def test_procspec(self):
        name = "example.procspec:read_procspec"
        self.assertEqual(feusz.load_plugin(self.example("readers", "ocean_optics", "procspec.py")), [name])
        file = self.example("readers", "ocean_optics", "fluorescence.ProcSpec")
        doc, _ = self.read(name, file, compute_absorbance=True)
        self.assertEqual(doc.GetDatasets(), ["absorbance", "dark", "intensity", "reference",
                                             "transmittance", "wavelength"])
        self.assertEqual(doc.GetVariable("integration_time"), 25)
        self.assertEqual(doc.GetVariable("measured_utc"), "2026-01-15T14:22:10")
        signal, dark, reference = (self.values(doc, n) for n in
                                   ("intensity", "dark", "reference"))
        np.testing.assert_allclose(self.values(doc, "absorbance"),
                                   -np.log10((signal - dark) / (reference - dark)))

        # the dark spectrum before the signal, and characters that XML does not have
        def spectrum(name, *y, time=1000):
            pixels = "".join(f"<double>{v}</double>" for v in y)
            return (f"<{name}><integrationTime>{time}</integrationTime><pixelValues>{pixels}"
                    f"</pixelValues></{name}>")
        xml = ("<?xml version='1.0' encoding='UTF-8'?><s><a>\x01\u00b5</a>" +
               spectrum("darkSpectrum", 1, 1, time=500) + spectrum("referenceSpectrum", 9, 9) +
               spectrum("sourceSpectra", 5, 3) +
               "<channelWavelengths><double>400</double><double>500</double>"
               "</channelWavelengths></s>")
        path = os.path.join(self.dir, "a.ProcSpec")
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("ps_0.xml", xml.encode("latin-1"))
            z.writestr("OOISignatures.xml", "<x/>")
        doc, told = self.read(name, path, compute_absorbance=True)
        self.assertEqual(list(self.values(doc, "intensity")), [5, 3])
        self.assertEqual(list(self.values(doc, "transmittance")), [0.5, 0.25])
        self.assertIn("different integration times", told)
        with self.assertRaisesRegex(RuntimeError, "not a ProcSpec file"):
            self.read(name, self.made("no.ProcSpec", "x"))

    def test_touchstone(self):
        name = "example.touchstone:read_touchstone"
        self.assertEqual(feusz.load_plugin(self.example("readers", "touchstone", "touchstone.py")), [name])
        doc, told = self.read(name, self.example("readers", "touchstone", "bandpass_filter.s2p"),
                              freq_unit="MHz")
        self.assertEqual(told, "")
        self.assertEqual(self.values(doc, "freq")[0], 1800)
        self.assertEqual(self.values(doc, "S11_dB")[0], -0.179)
        self.assertEqual(self.values(doc, "S21_deg")[0], 167.76)
        self.assertEqual(doc.GetVariable("z0"), 50)

        def made(file, text, **settings):
            return self.read(name, self.made(file, text), output_format=settings.pop(
                "output_format", "Real and imaginary part"), **settings)

        def element(doc, n):
            return complex(self.values(doc, n + "_re")[0], self.values(doc, n + "_im")[0])

        # the order of two ports; the noise after them
        doc, told = made("a.s2p", "# MHz S RI R 50\n1 11 0 21 0 12 0 22 0\n2 1 1 2 2 3 3 4 4\n"
                         "1 0.5 0.6 90 0.2\n2 0.7 0.5 80 0.3\n")
        self.assertEqual(told, "")
        self.assertEqual([element(doc, n) for n in ("S11", "S21", "S12", "S22")],
                         [11, 21, 12, 22])
        self.assertEqual(list(self.values(doc, "noise/R_n")), [10, 15])
        self.assertEqual(len(self.values(doc, "freq")), 2)
        # three ports, over several lines
        doc, _ = made("a.s3p", "# GHz S RI R 50\n1 11 0 12 0 13 0\n21 0 22 0 23 0\n"
                      "31 0 32 0 33 0\n")
        self.assertEqual([element(doc, n) for n in ("S13", "S31", "S32")], [13, 31, 32])
        # version 2: another order, one triangle, impedances on lines of their own
        v2 = ("[Version] 2.0\n# GHz %s RI\n[Number of Ports] 2\n[Two-Port Data Order] 12_21\n"
              "[Number of Frequencies] 1\n[Reference]\n50\n75\n%s[Network Data]\n1 %s\n[End]\nx\n")
        doc, _ = made("a.ts", v2 % ("S", "", "11 0 12 0 21 0 22 0"))
        self.assertEqual([element(doc, n) for n in ("S21", "S12")], [21, 12])
        self.assertEqual((doc.GetVariable("z0_1"), doc.GetVariable("z0_2")), (50, 75))
        doc, _ = made("a.ts", v2 % ("Z", "[Matrix Format] Lower\n", "11 0 21 0 22 0"))
        self.assertEqual([element(doc, n) for n in ("Z11", "Z21", "Z12", "Z22")],
                         [11, 21, 21, 22])
        # version 1 has them divided by the resistance
        text = "# GHz %s RI R 50\n1 1 0 2 0 3 0 4 0\n"
        for kind, by in (("Z", (50, 50, 50, 50)), ("Y", (0.02, 0.02, 0.02, 0.02)),
                         ("H", (50, 1, 1, 0.02)), ("G", (0.02, 1, 1, 50))):
            doc, _ = made("a.s2p", text % kind)
            np.testing.assert_allclose(
                [element(doc, kind + n) for n in ("11", "21", "12", "22")],
                np.array([1, 2, 3, 4]) * by)
        # from one form to another, and the phase
        doc, _ = made("a.s1p", "# GHz S DB R 50\n1 -20 170\n2 -20 -170\n",
                      output_format="Magnitude and phase", unwrap_phase=True)
        np.testing.assert_allclose(self.values(doc, "S11_mag"), 0.1)
        np.testing.assert_allclose(self.values(doc, "S11_deg"), [170, 190])
        for text, problem in (("# GHz S RI R 50\n1 1 0 2 0\n", "cut off"),
                              ("# GHz S RI R 50\n1 a\n", "Line 2 should have numbers"),
                              ("# GHz S RI R 50\n", "no network parameters")):
            with self.assertRaisesRegex(RuntimeError, problem):
                made("b.s2p", text)

    def test_vasprun(self):
        name = "example.vasprun:read_vasprun"
        self.assertEqual(feusz.load_plugin(self.example("readers", "vasp", "vasprun_xml.py")), [name])
        file = self.example("readers", "vasp", "si_vasprun.xml")
        doc, told = self.read(name, file)
        self.assertEqual(told, "")
        self.assertEqual(doc.GetVariable("fermi_energy"), 5.62)
        self.assertEqual(doc.GetVariable("cutoff"), 400)
        self.assertEqual(doc.GetVariable("system"), "Si diamond")
        raw, _ = self.read(name, file, shift_fermi=False)
        bands = [self.values(raw, f"bands/band_{i}") for i in range(1, 6)]
        self.assertAlmostEqual(doc.GetVariable("band_gap"),
                               min(b.min() for b in bands[3:]) - max(b.max() for b in bands[:3]))
        np.testing.assert_allclose(self.values(doc, "bands/band_1"), bands[0] - 5.62)
        # from the centre of the zone to X: 2 pi/a
        corners = self.values(doc, "bands/corners")
        self.assertAlmostEqual(corners[1], 2 * np.pi / 5.431, 6)
        # the window is around the Fermi energy, however energies are counted
        near = [self.read(name, file, shift_fermi=s, energy_window=1)[0].GetDatasets()
                for s in (True, False)]
        self.assertEqual(near[0], near[1])
        self.assertLess(len(near[0]), len(doc.GetDatasets()))

        # two spins, and a path that goes on somewhere else
        k = ((0, 0, 0), (0.5, 0, 0), (0, 0.5, 0), (0, 0, 0))
        level = "".join(f"<set><r>{e} 1</r></set>" for e in (1, 2, 3, 4))
        text = ("<modeling><kpoints><generation param='listgenerated'><i name='divisions'>2</i>"
                "</generation><varray name='kpointlist'>" +
                "".join("<v>%g %g %g</v>" % p for p in k) + "</varray></kpoints><structure>"
                "<crystal><varray name='basis'><v>1 0 0</v><v>0 1 0</v><v>0 0 1</v></varray>"
                "</crystal></structure><calculation><dos><i name='efermi'>0</i><total><array>"
                "<set><set><r>0 1 2</r></set><set><r>0 3 4</r></set></set></array></total></dos>"
                f"<eigenvalues><array><set><set>{level}</set><set>{level}</set></set></array>"
                "</eigenvalues></calculation></modeling>")
        doc, _ = self.read(name, self.made("v.xml", text))
        np.testing.assert_allclose(self.values(doc, "bands/k"),
                                   [0, np.pi, np.pi, 2 * np.pi])
        self.assertIn("bands/band_1_down", doc.GetDatasets())
        self.assertEqual(self.values(doc, "dos/total_down")[0], 3)
        doc, _ = self.read(name, self.made("v.xml", text), mirror_down=True)
        self.assertEqual(self.values(doc, "dos/total_down")[0], -3)
        _, told = self.read(name, self.made("v.xml", text.replace(
            "listgenerated", "Monkhorst-Pack")))
        self.assertIn("a mesh, not a path", told)
        with self.assertRaisesRegex(RuntimeError, "not a vasprun.xml"):
            self.read(name, self.made("no.xml", "<a/>"))

    def test_operations(self):
        name = "example.db_average:db_linear_average"
        self.assertEqual(feusz.load_plugin(self.example("operations", "db_linear_average.py")), [name])
        doc = feusz.Document()
        nan = float("nan")
        doc.SetData("a", [0, 10, nan, nan], symerr=[0.1, 0.1, 0.1, 0.1])
        doc.SetData("b", [0, 0, 0, nan], symerr=[0.1, 0.1, 0.1, 0.1])
        doc.AddOperation("m", name, {"a": "a", "b": "b"})
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            np.testing.assert_allclose(doc.GetData("m/average_linear")[0], [1, 5.5, 1, nan])
        # (all five values, not the mean of means)
        self.assertAlmostEqual(doc.GetVariable("m/overall_db"), 10 * np.log10(14 / 5))
        np.testing.assert_allclose(doc.GetData("m/average_db")[1][:3:2],
                                   [0.1 / np.sqrt(2), 0.1])

        name = "example.categorical:categorical_to_numeric"
        self.assertEqual(
            feusz.load_plugin(self.example("operations", "categorical_to_numeric.py")), [name])
        doc.SetDataText("t", ["b", "a", "", "b "])
        doc.AddOperation("c", name, {"labels": "t", "order": "Alphabetical"})
        np.testing.assert_array_equal(doc.GetData("c/codes")[0], [2, 1, nan, 2])
        self.assertEqual(list(doc.GetData("c/categories")), ["a", "b"])
        self.assertEqual(list(doc.GetData("c/counts")[0]), [1, 2])
        self.assertEqual(doc.GetVariable("c/n_categories"), 2)

    def test_linked(self):
        """Read again from their files when the document is opened."""
        for folder, plugin, reader, file in (
                ("biologic", "eclab_mpt.py", "example.eclab_mpt:read_eclab_mpt",
                 "ferricyanide_cv.mpt"),
                ("touchstone", "touchstone.py", "example.touchstone:read_touchstone",
                 "bandpass_filter.s2p"),
                ("vasp", "vasprun_xml.py", "example.vasprun:read_vasprun", "si_vasprun.xml")):
            feusz.load_plugin(self.example("readers", folder, plugin))
            doc = feusz.Document()
            doc.ImportFilePlugin(reader, self.example("readers", folder, file), linked=True, prefix="run1/")
            path = os.path.join(self.dir, folder + ".fsz")
            doc.Save(path)
            with warnings.catch_warnings():
                warnings.simplefilter("error")
                again = feusz.Document(path, trusted=True)
            self.assertEqual(again.GetDatasets(), doc.GetDatasets())
            for name in doc.GetDatasets():
                np.testing.assert_array_equal(self.values(again, name), self.values(doc, name))
            self.assertTrue(doc.GetParts("variable"))
            for name in doc.GetParts("variable"):
                self.assertEqual(again.GetVariable(name), doc.GetVariable(name))


if __name__ == "__main__":
    unittest.main()
