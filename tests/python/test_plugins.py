# SPDX-License-Identifier: GPL-3.0-or-later
"""The user's plugins (dev_log/knowledge.md) in the feusz package: reading
files, what is saved, and that a faulty plugin only gives a message."""

import datetime
import os
import struct
import sys
import tempfile
import textwrap
import unittest
import warnings

import numpy as np

import feusz
import feusz.plugin as fp

HEADER = '''\
# /// script
# requires-python = ">=3.12"
# dependencies = [%s]
#
# [tool.feusz]
# id = "%s"
# name = "Test"
# version = "%s"
# api = 1
# ///
'''

# an example of a reader
EXAMPLE = '''
import numpy as np
import feusz.plugin as fp


@fp.reader("Foo spectrometer", extensions=[".foo"])
def read_foo(
    file: fp.File,
    channel: fp.Integer("Channel", min=1) = 1,
    background: fp.Switch("Subtract the background") = False,
):
    """Files of the Foo 3000."""
    with file.open() as f:
        temperature = float(f.readline())
        rows = np.loadtxt(f)
    counts = rows[:, channel]
    return {
        "wavelength": rows[:, 0],
        "counts": fp.Dataset(counts, serr=np.sqrt(counts)),
    }
'''


EXAMPLES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "examples",
                        "plugins")


class Plugins(unittest.TestCase):
    count = 0

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name
        with open(self.path("run1.foo"), "w") as f:
            f.write("295.3\n400 100 1\n401 81 2\n")

    def path(self, name):
        return os.path.join(self.dir, name)

    def new_id(self):
        Plugins.count += 1
        return "test.p%d" % Plugins.count

    def write(self, body, ident=None, version="1.0", needs="", name="p.py", encoding="utf-8"):
        """Writes a plugin; gives its id and file."""
        ident = ident or self.new_id()
        file = self.path(name)
        os.makedirs(os.path.dirname(file), exist_ok=True)
        with open(file, "w", encoding=encoding) as f:
            f.write(HEADER % (needs, ident, version) + textwrap.dedent(body))
        return ident, file

    def reader(self, body, settings="", **kwargs):
        """Loads a plugin with one reader of this body; gives its name."""
        ident, file = self.write(
            "import datetime, sys\nimport numpy as np\nimport feusz.plugin as fp\n"
            "@fp.reader('Test')\ndef read(file%s):\n%s\n" %
            (settings and ", " + settings, textwrap.indent(textwrap.dedent(body), "    ")),
            name="%d.py" % (Plugins.count + 1), **kwargs)
        self.assertEqual(feusz.load_plugin(file), [ident + ":read"])
        return ident + ":read"

    def result(self, body):
        doc = feusz.Document()
        doc.ImportFilePlugin(self.reader(body), self.path("run1.foo"))
        return doc

    def test_manual(self):
        """The example of docs/plugins.md, as it says it is used."""
        examples = os.path.join(EXAMPLES, "foo")
        file = os.path.join(examples, "ruby.foo")
        name = "example.foo:read_foo"
        self.assertEqual(feusz.load_plugin(os.path.join(examples, "foo_spectrometer.py")),
                         [name])
        doc = feusz.Document()
        doc.ImportFilePlugin(name, file, linked=True)
        self.assertEqual(doc.GetDatasets(), ["counts", "wavelength"])
        self.assertEqual(len(doc.GetData("counts")[0]), 41)
        self.assertEqual(doc.GetVariable("sample"), "Ruby 7")
        self.assertEqual(doc.GetVariable("temperature"), 295.3)
        first = doc.GetData("counts")[0][0]
        doc.ImportFilePlugin(name, file, linked=True, dark=True)
        self.assertEqual(doc.GetData("counts")[0][0], first - 20)
        with self.assertRaisesRegex(RuntimeError, "has 2 channels, not 3$"):
            doc.ImportFilePlugin(name, file, channel=3)
        with self.assertRaisesRegex(RuntimeError, "not a file of the Foo 3000$"):
            doc.ImportFilePlugin(name, self.path("run1.foo"))
        # without a document
        sys.path.insert(0, examples)
        self.addCleanup(sys.path.remove, examples)
        writes, sys.dont_write_bytecode = sys.dont_write_bytecode, True
        try:
            from foo_spectrometer import read_foo
        finally:
            sys.dont_write_bytecode = writes
        self.assertGreater(read_foo(fp.File(file), channel=2)["counts"].data[0], 0)

        # the operation, on what was read
        folder = os.path.join(EXAMPLES, "baseline")
        name = "example.baseline:straight"
        self.assertEqual(feusz.load_plugin(os.path.join(folder, "baseline.py")), [name])
        settings = {"x": "wavelength", "y": "counts", "left": 690, "right": 698}
        doc.AddOperation("b", name, settings)
        x, y = (np.array(doc.GetData(n)[0]) for n in ("wavelength", "counts"))
        self.assertTrue(x.min() <= 690 and x.max() >= 698)
        ends = np.interp([690, 698], x, y)
        line = ends[0] + (x - 690) * (ends[1] - ends[0]) / 8
        np.testing.assert_allclose(doc.GetData("b/baseline")[0], line)
        np.testing.assert_allclose(doc.GetData("b/corrected")[0], y - line)
        np.testing.assert_array_equal(doc.GetData("b/corrected")[1], doc.GetData("counts")[1])
        self.assertAlmostEqual(doc.GetVariable("b/area"), np.trapezoid(y - line, x))
        doc.AddOperation("b", name, {**settings, "right": 690})
        with self.assertRaisesRegex(RuntimeError, "The two positions are the same$"):
            doc.RunOperation("b")

    def test_spa(self):
        """examples/plugins/Thermo_Scientific: its real file."""
        folder = os.path.join(EXAMPLES, "Thermo_Scientific")
        name = "omnic.spa:read_spa"
        self.assertEqual(feusz.load_plugin(os.path.join(folder, "omnic_spa.py")), [name])
        file = os.path.join(folder, "H2O_gas.SPA")
        doc = feusz.Document()
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            doc.ImportFilePlugin(name, file, history=True, interferograms=True)
        self.assertEqual(doc.GetDatasets(), [
            "H2O_gas/absorbance", "H2O_gas/interferogram/sample",
            "H2O_gas/interferogram/sample_path_cm", "H2O_gas/wavenumber"])
        x, y = (doc.GetData("H2O_gas/" + n)[0] for n in ("wavenumber", "absorbance"))
        self.assertEqual((len(x), len(y)), (1738, 1738))
        # (the ends as the history of the file has them)
        self.assertAlmostEqual(x[0], 3999.7031, 4)
        self.assertAlmostEqual(x[-1], 649.9036, 4)
        # a line of water vapour
        self.assertAlmostEqual(x[np.argmax(y)], 1653, delta=2)
        signal, path = (doc.GetData("H2O_gas/interferogram/" + n)[0]
                        for n in ("sample", "sample_path_cm"))
        self.assertEqual(path[np.argmax(np.abs(signal))], 0)
        for variable, value in (
                ("title", "**Fri Jun 10 10:53:44 2005 (GMT+09:00)"),
                ("saved_utc", "2005-06-10T01:58:53"), ("saved_local", "2005-06-10T10:58:53"),
                ("y_label", "Absorbance"), ("conditions/sample_scans", 500),
                ("conditions/resolution", 4), ("conditions/collection_time_s", 305.6),
                ("experiment/title", "Transmission E.S.P.")):
            self.assertEqual(doc.GetVariable("H2O_gas/" + variable), value)
        self.assertIn("\u30d0\u30c3\u30af\u30b0\u30e9\u30a6\u30f3\u30c9",
                      doc.GetVariable("H2O_gas/history"))

    def test_spa_variants(self):
        """... and files made here."""
        y = np.array([0.5, -1, 2, 3], dtype="<f4")

        def spa(title=b"a", x_code=3, y_code=16, more=()):
            data = bytearray(700)
            data[:18] = b"Spectral Data File"
            data[30:30 + len(title)] = title
            sections = [(2, 560, 140), (3, 70000, y.nbytes), *more]
            struct.pack_into("<HI", data, 294, len(sections), 3600)
            for i, section in enumerate(sections):
                struct.pack_into("<HII", data, 304 + 16 * i, *section)
            struct.pack_into("<IIIff", data, 564, len(y), x_code, y_code, 4000, 1000)
            return bytes(data).ljust(70000, b"\0") + y.tobytes()

        name = "omnic.spa:read_spa"
        feusz.load_plugin(os.path.join(EXAMPLES, "Thermo_Scientific", "omnic_spa.py"))

        def read(data, file="a.spa", **settings):
            with open(self.path(file), "wb") as f:
                f.write(data)
            doc = feusz.Document()
            with warnings.catch_warnings(record=True) as told:
                warnings.simplefilter("always")
                doc.ImportFilePlugin(name, self.path(file), **settings)
            return doc, "\n".join(str(w.message) for w in told)

        doc, told = read(spa(), folder="")
        self.assertEqual(told, "")
        self.assertEqual(doc.GetDatasets(), ["transmittance", "wavelength"])
        self.assertEqual(list(doc.GetData("wavelength")[0]), [4000, 3000, 2000, 1000])
        self.assertEqual(list(doc.GetData("transmittance")[0]), list(y))
        # (no conditions are known: none are made up)
        self.assertEqual(sorted(doc.GetParts("variable")),
                         ["saved_utc", "title", "x_label", "y_label"])
        # a file from a library has no date
        doc, _ = read(spa(more=[(83, 600, 4)]), folder="")
        self.assertEqual(sorted(doc.GetParts("variable")), ["title", "x_label", "y_label"])
        doc, told = read(spa(x_code=9, y_code=99), folder="")
        self.assertRegex(told, "units of this file are not known")
        self.assertEqual(doc.GetDatasets(), ["intensity", "x"])

        for title in ("caf\u00e9 test", "\u30ac\u30b9 1/2"):
            encoding = "cp1252" if "caf" in title else "cp932"
            doc, _ = read(spa(title.encode(encoding)), folder="")
            self.assertEqual(doc.GetVariable("title"), title)

        # every folder can be used by expressions, and different ones stay so
        folders = set()
        for file in ("050610 (1).spa", "class.spa", "x_data.spa", "\u6c34.spa",
                     "\u7a92\u7d20.spa"):
            doc, told = read(spa(), file)
            self.assertEqual("Give a Folder" in told, not file.isascii())
            folder = doc.GetDatasets()[0].split("/")[0]
            doc.SetDataExpression("z", folder + ".transmittance*2")
            self.assertEqual(doc.GetData("z")[0][3], 6)
            folders.add(folder)
        self.assertEqual(len(folders), 5)

        data = spa()
        for damaged, problem in ((data[:-1], "damaged or cut off"),
                                 (data[:300], "damaged or cut off"),
                                 (data[:294] + b"\0\0" + data[296:], "no spectrum"),
                                 (b"x" + data, "not an OMNIC SPA file")):
            with self.assertRaisesRegex(RuntimeError, problem):
                read(damaged)

    def test_example(self):
        ident, file = self.write(EXAMPLE)
        name = ident + ":read_foo"
        self.assertEqual(feusz.load_plugin(file), [name])
        doc = feusz.Document()
        doc.ImportFilePlugin(name, self.path("run1.foo"), linked=True, prefix="r/")
        self.assertEqual(sorted(doc.GetDatasets()), ["r/counts", "r/wavelength"])
        self.assertEqual(list(doc.GetData("r/counts")[0]), [100, 81])
        self.assertEqual(list(doc.GetData("r/counts")[1]), [10, 9])

        # saved with all settings and the values
        doc.Save(self.path("a.fsz"))
        with open(self.path("a.fsz"), encoding="utf-8") as f:
            text = f.read()
        for part in ("'background': False,", "'channel': 1,", "'plugin': '%s'," % name,
                     "'prefix': 'r/',", "'version': '1.0',", "origin='wavelength'"):
            self.assertIn(part, text)
        self.assertIn("'counts': Column([100, 81], error=[10, 9], origin='counts')", text)

        # another file by now: read again when asked for, only for a trusted document
        with open(self.path("run1.foo"), "w") as f:
            f.write("300\n400 4 1\n401 9 2\n402 16 3\n")
        for ext in ("fsz", "fszh5"):
            saved = self.path("a." + ext)
            with warnings.catch_warnings():
                warnings.simplefilter("ignore")
                try:
                    doc.Save(saved)
                except RuntimeError:  # (built without HDF5)
                    self.assertTrue(ext.endswith("h5"))
                    continue
            with self.subTest(ext):
                for trusted in (False, True):
                    with warnings.catch_warnings():
                        warnings.simplefilter("error")
                        back = feusz.Document(saved, trusted=trusted)
                    self.assertEqual(list(back.GetData("r/counts")[0]), [100, 81])
                back.ReloadData()
                self.assertEqual(list(back.GetData("r/counts")[0]), [4, 9, 16])

        # what the program asks for itself is done in any document
        back = feusz.Document()
        back.Load(self.path("a.fsz"))
        back.ImportFilePlugin(name, self.path("run1.foo"), channel=2)
        self.assertEqual(list(back.GetData("counts")[0]), [1, 2, 3])

        # settings are checked
        for settings, problem in (({"channel": 0}, "Channel: 0 is smaller than 1"),
                                  ({"channel": 1.5}, "Channel: 1.5 is not a whole number"),
                                  ({"background": "x"}, "'x' is not True or False"),
                                  ({"chanel": 1}, "has no setting 'chanel'")):
            with self.assertRaisesRegex(RuntimeError, problem):
                doc.ImportFilePlugin(name, self.path("run1.foo"), **settings)
        with self.assertRaisesRegex(RuntimeError, "there is no such file"):
            doc.ImportFilePlugin(name, self.path("none.foo"))
        with self.assertRaisesRegex(RuntimeError, "has no reader 'other'"):
            doc.ImportFilePlugin(ident + ":other", self.path("run1.foo"))
        with self.assertRaisesRegex(RuntimeError, "'no.such:x' is not available"):
            doc.ImportFilePlugin("no.such:x", self.path("run1.foo"))

    def test_changes_of_the_plugin(self):
        body = ("import feusz.plugin as fp\n@fp.reader('T')\ndef read(file):\n"
                "    return {%s}\n")
        ident, file = self.write(body % "'x': [1], 'y': [2]")
        feusz.load_plugin(file)
        doc = feusz.Document()
        doc.ImportFilePlugin(ident + ":read", self.path("run1.foo"), linked=True)
        doc.Save(self.path("a.fsz"))

        def reloaded():
            """The saved document with its file read again, and what is told"""
            back = feusz.Document(self.path("a.fsz"), trusted=True)
            with warnings.catch_warnings(record=True) as told:
                warnings.simplefilter("always")
                try:
                    back.ReloadData()
                except RuntimeError as e:
                    warnings.warn(str(e))
            return back, "\n".join(str(w.message) for w in told)

        # the same version, changed: loaded anew, and told
        self.write(body % "'x': [10], 'y': [2], 'z': [3]", ident)
        back, told = reloaded()
        self.assertRegex(told, "has changed since")
        self.assertEqual(sorted(back.GetDatasets()), ["x", "y", "z"])
        self.assertEqual(list(back.GetData("x")[0]), [10])
        # another version, which gives one no more: its last value stays
        self.write(body % "'x': [100]", ident, version="2.0")
        back, told = reloaded()
        self.assertRegex(told, "2.0, and the values here by its version 1.0")
        self.assertRegex(told, "no longer gives y")
        self.assertEqual(list(back.GetData("x")[0]), [100])
        self.assertEqual(list(back.GetData("y")[0]), [2])
        back.Save(self.path("b.fsz"))
        with open(self.path("b.fsz"), encoding="utf-8") as f:
            text = f.read()
        self.assertIn("'version': '2.0'", text)
        self.assertIn("'y': Column([2], origin='y')", text)
        # broken: the values saved, and why; mended, it works again
        self.write("def (", ident)
        back, told = reloaded()
        self.assertRegex(told, "SyntaxError: .*p.py, line 11")
        self.assertEqual(list(back.GetData("x")[0]), [1])
        self.write(body % "'x': [7]", ident, version="1.0")
        self.assertEqual(list(reloaded()[0].GetData("x")[0]), [7])
        # nothing was written beside the plugin
        self.assertNotIn("__pycache__", os.listdir(self.dir))

    def test_reload(self):
        name = self.reader("return {'x': np.loadtxt(file, skiprows=1)[:, 0]}")
        doc = feusz.Document()
        doc.ImportFilePlugin(name, self.path("run1.foo"), linked=True)
        with open(self.path("run1.foo"), "w") as f:
            f.write("0\n5 1\n6 1\n7 1\n")
        doc.ReloadData()
        self.assertEqual(list(doc.GetData("x")[0]), [5, 6, 7])

    def test_results(self):
        doc = self.result("""
            return {
                "plain": [1, 2],
                "masked": np.ma.array([1.0, 2.0], mask=[False, True]),
                "errors": fp.Dataset([1, 2], perr=[1, 1], nerr=[2, 3], quantity="Rate",
                                     unit="s^{-1}"),
                "run/T": fp.Value(300, error=1, unit="K"),
                "image": fp.Dataset2D([[1, 2, 3], [4, 5, 6]], xrange=(0, 3), yrange=(1, 2)),
                "cube": fp.DatasetND(np.zeros((2, 3, 4))),
                "names": fp.TextDataset(["a", "\u00b5"]),
                "days": fp.DateDataset([datetime.datetime(2026, 12, 28, 1), None]),
                "days2": fp.DateDataset(np.array(["2026-12-28"], dtype="M8[D]")),
            }""")
        self.assertEqual(list(doc.GetData("plain")[0]), [1, 2])
        rate, t = doc.data["errors"], doc.data["run/T"]
        self.assertEqual((rate.quantity, rate.unit), ("Rate", "s^{-1}"))
        self.assertEqual((t.value, t.error, t.unit), (300, 1, "K"))
        self.assertEqual((doc.data["plain"].quantity, doc.data["plain"].unit), ("", ""))
        self.assertTrue(np.isnan(doc.GetData("masked")[0][1]))
        self.assertEqual([list(v) for v in doc.GetData("errors")[2:]], [[-2, -3], [1, 1]])
        self.assertEqual([list(r) for r in doc.GetData("image")[0]], [[1, 2, 3], [4, 5, 6]])
        self.assertEqual(list(doc.GetData("image")[1]), [0, 3])
        self.assertEqual(np.shape(doc.GetData("cube")), (2, 3, 4))
        self.assertEqual(list(doc.GetData("names")), ["a", "\u00b5"])
        self.assertEqual(doc.GetData("days"), [datetime.datetime(2026, 12, 28, 1), None])
        self.assertEqual(doc.GetData("days2"), [datetime.datetime(2026, 12, 28)])

    def test_warnings(self):
        name = self.reader("fp.warn('two rows are empty')\n"
                           "return {'x': [1]}")
        with warnings.catch_warnings(record=True) as told:
            warnings.simplefilter("always")
            feusz.Document().ImportFilePlugin(name, self.path("run1.foo"))
        self.assertRegex(str(told[0].message), "two rows are empty")

    def test_settings(self):
        name = self.reader(
            "return {'n': [n, i], 't': fp.TextDataset([s, c, *l, type(l).__name__])}",
            "i: fp.Integer('I', min=3), c: fp.Choice('C', ['u', 'v']), n: fp.Number('N') = 2, "
            "s: fp.Text('S') = 'a', *, l: fp.TextList('L') = ('p',)")
        doc = feusz.Document()
        doc.ImportFilePlugin(name, self.path("run1.foo"))
        self.assertEqual(list(doc.GetData("n")[0]), [2, 3])
        self.assertEqual(list(doc.GetData("t")), ["a", "u", "p", "tuple"])
        doc.ImportFilePlugin(name, self.path("run1.foo"), n=np.float32(0.5), l=["q", "r"],
                             c="v", linked=True)
        self.assertEqual(list(doc.GetData("t")), ["a", "v", "q", "r", "tuple"])
        doc.Save(self.path("s.fsz"))
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            back = feusz.Document(self.path("s.fsz"), trusted=True)
        self.assertEqual(list(back.GetData("t")), ["a", "v", "q", "r", "tuple"])

    def test_faulty_readers(self):
        """Each gives a message, and the document stays as it was."""
        for body, problem in (
                ("return 1 / 0", r"ZeroDivisionError: division by zero \(\d+.py, line 16\)"),
                ("raise fp.Error('This is a Bar file')", "Test: This is a Bar file$"),
                ("sys.exit(3)", r"sys.exit\(\)"),
                ("raise KeyboardInterrupt", "interrupted"),
                ("def f(): return f()\nf()", "RecursionError"),
                ("class E(Exception):\n    def __str__(self): raise E\nraise E", "Test: .*E"),
                ("pass", "returned nothing, not a dict"),
                ("return [1, 2]", "returned list, not a dict"),
                ("return {}", "no data"),
                ("return {'t': fp.Value(float('nan'))}", "not a finite number"),
                ("return {'a': [1], '/a': fp.Value(1)}", "two things named .a.|cannot be used as a name"),
                ("return {1: [1]}", "the name 1, which is not a text"),
                ("return {'a': [1], '': [1]}", "the name ''"),
                ("return {'a': [1], 'b': 3}", "'b' cannot be used: .*fp.Value"),
                ("return {'a': [1], 'b': ['x']}", "'b' cannot be used: .*fp.TextDataset"),
                ("return {'a': [1], 'b': [[1, 2]]}", "'b' cannot be used: .*fp.Dataset2D"),
                ("return {'a': [1], 'b': [[1, 2], [3]]}", "'b' cannot be used"),
                ("return {'a': [1], 'b': [1j]}", "'b' cannot be used: .*complex"),
                ("return {'a': fp.Dataset([1, 2], serr=[1])}", "2 values but 1 of serr"),
                ("return {'a': fp.Dataset([1, 2], unit=3)}", "the unit 3 is not a text"),
                ("return {'a': fp.Dataset2D([[1, 2]], xedge=[1, 2])}", "xedge needs 3"),
                ("return {'a': [1], 'a/': [2]}", "."),
                ("return {'a': [1], '/': [2]}", "."),
        ):
            with self.subTest(body):
                name = self.reader(body)
                doc = feusz.Document()
                doc.SetData("a", [7])
                with self.assertRaisesRegex(RuntimeError, problem):
                    doc.ImportFilePlugin(name, self.path("run1.foo"))
                self.assertEqual(doc.GetDatasets(), ["a"])
                self.assertEqual(list(doc.GetData("a")[0]), [7])

    def test_faulty_files(self):
        start = "import feusz.plugin as fp\n"
        read = "@fp.reader('T')\ndef read(file%s):\n    pass\n"
        for body, problem in (
                ("def (", "SyntaxError: .*line 11"),
                ("import no_such_module", "ModuleNotFoundError.*line 11"),
                ("raise SystemExit", r"sys.exit\(\)"),
                ("", "has no reader"),
                (start + read % "" + read % "", "two readers named read"),
                (start + read % ", a", "a needs its kind"),
                (start + read % ", a: int = 3", "a needs its kind"),
                (start + read % ", a: fp.Number = 3", "a needs a label"),
                (start + read % ", *a", "a parameter of its own"),
                (start + read % ", prefix: fp.Text('P') = ''", "cannot be named prefix"),
                (start + read % ", a: fp.Integer('A', max=2) = 3", "default of a is wrong: 3 is"),
                (start + "@fp.reader('T', extensions='.foo')\ndef r(f): pass", "extensions is"),
                (start + "@fp.reader\ndef r(f): pass", "needs a title"),
        ):
            with self.subTest(body):
                _, file = self.write(body, name="f%d.py" % Plugins.count)
                with self.assertRaisesRegex(RuntimeError, problem):
                    feusz.load_plugin(file)
        _, file = self.write(start + read % "", needs='"no-such-package>=1", "numpy>=1"')
        with self.assertRaisesRegex(RuntimeError, 'needs no-such-package>=1. Install with: '
                                    'python -m pip install "no-such-package>=1"$'):
            feusz.load_plugin(file)
        _, file = self.write(start + read % "", needs='"numpy>=99"', name="n.py")
        with self.assertRaisesRegex(RuntimeError, "needs numpy>=99"):
            feusz.load_plugin(file)

    def test_faulty_blocks(self):
        good = HEADER % ("", "%s", "1.0")
        for change, problem in (
                (lambda t: "", "does not begin with the block"),
                (lambda t: "importpluginregistry.append(X)", "a plugin for Veusz"),
                (lambda t: t + "\n" + t, "more than one block"),
                (lambda t: t.replace("[tool.feusz]", "[tool.other]"), "no part"),
                (lambda t: t.replace('version = "1.0"', "version = 1"), "needs version"),
                (lambda t: t.replace("api = 1", "api = 99"), "needs a newer Feusz"),
                (lambda t: t.replace("api = 1", ""), "needs api"),
                (lambda t: t.replace("api = 1", "api = "), "is wrong"),
                (lambda t: t.replace("test.", "test:"), "is not two names"),
                (lambda t: t.replace("[]", "3"), "wrong kind"),
        ):
            with self.subTest(problem):
                file = self.path("b.py")
                with open(file, "w") as f:
                    f.write(change(good % self.new_id()))
                with self.assertRaisesRegex(RuntimeError, problem):
                    feusz.load_plugin(file)
        with open(file, "wb") as f:
            f.write(b"# x\n# \xff\n")
        with self.assertRaisesRegex(RuntimeError, "line 2 is not UTF-8"):
            feusz.load_plugin(file)
        with self.assertRaisesRegex(RuntimeError, "cannot be read"):
            feusz.load_plugin(self.path("none.py"))
        # two with one id
        ident, one = self.write(EXAMPLE, name="one.py")
        _, two = self.write(EXAMPLE, ident, name="two.py")
        feusz.load_plugin(one)
        self.assertEqual(feusz.load_plugin(one), [ident + ":read_foo"])
        with self.assertRaisesRegex(RuntimeError, "another plugin with the id"):
            feusz.load_plugin(two)

    def test_kinds_of_files(self):
        # with a byte order mark, and annotations as texts
        ident, file = self.write(EXAMPLE, encoding="utf-8-sig")
        with open(file, encoding="utf-8-sig") as f:
            text = f.read()
        with open(file, "w", encoding="utf-8-sig", newline="\r\n") as f:
            f.write(text.replace("import numpy", "from __future__ import annotations\n"
                                 "import numpy", 1))
        self.assertEqual(feusz.load_plugin(file), [ident + ":read_foo"])
        # a folder, whose files import each other
        ident, file = self.write("from .parts import read\n", name="folder/__init__.py")
        with open(self.path("folder/parts.py"), "w") as f:
            f.write("import feusz.plugin as fp\n@fp.reader('T')\ndef read(file):\n"
                    "    return {'x': [1]}\n")
        self.assertEqual(feusz.load_plugin(os.path.dirname(file)), [ident + ":read"])
        doc = feusz.Document()
        doc.ImportFilePlugin(ident + ":read", self.path("run1.foo"))
        self.assertEqual(doc.GetDatasets(), ["x"])

    def test_variables(self):
        """The single values of a file: variables, linked as the datasets are"""
        with open(self.path("run1.foo"), "w") as f:
            f.write("295.3 0.2 sample\n1 2 3\n")
        ident, file = self.write("""
            import datetime
            import numpy as np
            import feusz.plugin as fp

            @fp.reader("Test")
            def read(file, less: fp.Switch("Less") = False):
                with file.open() as f:
                    t, e, name = f.readline().split()
                    x = np.loadtxt(f)
                out = {"x": x, "name": fp.Value(name + " %{{ 1+1 }}% \u00b5'"),
                       "day": fp.Value(datetime.date(2026, 12, 28))}
                if float(t) < 1000:
                    out["temperature"] = fp.Value(float(t), error=float(e))
                return out
            """)
        feusz.load_plugin(file)
        name = ident + ":read"
        doc = feusz.Document()
        doc.ImportFilePlugin(name, self.path("run1.foo"), linked=True, prefix="r/")
        self.assertEqual(doc.GetDatasets(), ["r/x"])
        self.assertEqual(sorted(doc.GetParts("variable")), ["r/day", "r/name", "r/temperature"])
        self.assertEqual(doc.GetVariable("r/temperature"), 295.3)
        self.assertEqual(doc.GetVariable("r/temperature", "error"), 0.2)
        # (its text is no expression)
        text = "sample %{{ 1+1 }}% \u00b5'"
        self.assertEqual(doc.GetVariable("r/name"), text)
        self.assertRegex(doc.GetVariable("r/day"), "^2026-12-28")
        doc.SetDataExpression("y", "r.x/r.temperature", linked=True)

        # changed only with its file, but for its format
        with self.assertRaisesRegex(RuntimeError, "is read from the file 'run1.foo'"):
            doc.SetVariable("r/temperature", 3)
        self.assertEqual(doc.GetVariable("r/temperature"), 295.3)
        doc.SetVariable("r/temperature", "295.3", error="0.2", format="%.2f")

        def rewrite(first):
            with open(self.path("run1.foo"), "w") as f:
                f.write(first + "\n1 2 3\n")

        def quietly(function, *args, **kwargs):
            with warnings.catch_warnings(record=True) as told:
                warnings.simplefilter("always")
                out = function(*args, **kwargs)
            return out, "\n".join(str(w.message) for w in told)

        # saved with the link, and read again if it can be
        for ext in ("fsz", "fszh5"):
            rewrite("295.3 0.2 sample")
            saved = self.path("v." + ext)
            try:
                quietly(doc.Save, saved)
            except RuntimeError:  # (built without HDF5)
                self.assertTrue(ext.endswith("h5"))
                continue
            with self.subTest(ext):
                rewrite("300 0.5 other")
                back, told = quietly(feusz.Document, saved)
                self.assertEqual(told, "")
                self.assertEqual(back.GetVariable("r/temperature"), 295.3)
                self.assertEqual(back.GetVariable("r/name"), text)
                with self.assertRaisesRegex(RuntimeError, "is read from"):
                    back.SetVariable("r/temperature", 3)
                quietly(back.Save, self.path("w." + ext))  # (nothing is lost)
                back, told = quietly(feusz.Document, self.path("w." + ext), trusted=True)
                self.assertEqual(told, "")
                self.assertEqual(back.GetVariable("r/temperature"), 295.3)
                quietly(back.ReloadData)
                self.assertEqual(back.GetVariable("r/temperature"), 300)
                self.assertEqual(back.GetVariable("r/temperature", "text"), "300.00 \u00b1 0.50")
                self.assertEqual(back.GetVariable("r/name")[:5], "other")
                self.assertAlmostEqual(back.GetData("y")[0][2], 3 / 300)
                # a value that is there no more: the last one stays
                rewrite("2000 1 x")
                _, told = quietly(back.ReloadData)
                self.assertRegex(told, "no longer gives r/temperature")
                self.assertEqual(back.GetVariable("r/temperature"), 300)
                self.assertEqual(back.GetVariable("r/name")[:2], "x ")
        with open(self.path("v.fsz"), encoding="utf-8") as f:
            saved = f.read()
        self.assertIn("'temperature': Value(295.3, error=0.2, format='%.2f', origin='temperature')",
                      saved)

        # renamed, both kinds; the names are kept when it is read again
        rewrite("300 0.5 other")
        doc.RenamePart("r/temperature", "t")
        doc.RenameDataset("r/x", "x")
        quietly(doc.ReloadData)
        self.assertEqual(doc.GetVariable("t"), 300)
        self.assertEqual(doc.GetDatasets(), ["x", "y"])
        doc.Save(self.path("r.fsz"))
        back, told = quietly(feusz.Document, self.path("r.fsz"), trusted=True)
        self.assertEqual(told, "")
        self.assertEqual(sorted(back.GetParts("variable")), ["r/day", "r/name", "t"])

        # unlinked: one of its own
        doc.UnlinkDatasets(["t"])
        rewrite("400 1 x")
        doc.SetVariable("t", 5)
        quietly(doc.ReloadData)
        self.assertEqual(doc.GetVariable("t"), 5)

        # the name of something else: told, and nothing is changed
        for taken, what in ((lambda d: d.SetVariable("temperature", 1), "variable"),
                            (lambda d: d.SetData("temperature", [1]), "dataset"),
                            (lambda d: d.AddCustom("constant", "temperature", "1"),
                             "definition|variable")):
            other = feusz.Document()
            taken(other)
            before = other.GetDatasets()
            with self.assertRaisesRegex(RuntimeError, "is the name of a (%s) already" % what):
                other.ImportFilePlugin(name, self.path("run1.foo"), linked=True)
            self.assertEqual(other.GetDatasets(), before)
        # ... but what the same file gave before is replaced
        other = feusz.Document()
        for _ in range(2):
            other.ImportFilePlugin(name, self.path("run1.foo"), linked=True)
        other.RemovePart("temperature")
        # without a link it is an ordinary one
        other = feusz.Document()
        other.ImportFilePlugin(name, self.path("run1.foo"))
        other.SetVariable("temperature", 7)
        # variables alone
        doc = self.result("return {'t': fp.Value(1)}")
        self.assertEqual(doc.GetVariable("t"), 1)
        self.assertEqual(doc.GetDatasets(), [])

    OPERATIONS = """
import numpy as np
import feusz.plugin as fp

@fp.operation("Line", outputs=["y", fp.VariableOut("slope"), fp.TextOut("names")])
def line(y: fp.Data("Data"), weights: fp.Data("Weights", optional=True),
         factor: fp.Number("Factor", min=0) = 2):
    w = 1 if weights is None else weights.data
    return {"y": fp.Dataset(y.data * factor * w, serr=y.serr), "slope": fp.Value(factor, 0.5),
            "names": fp.TextDataset(["a", "b"])}

def made(settings):
    return ["part%d" % (i + 1) for i in range(settings["n"])]

@fp.operation("Split", outputs=made)
def split(image: fp.Data2D("Image"), names: fp.TextData("Names", optional=True),
          n: fp.Integer("Parts", min=1) = 2):
    if names is not None and len(names.data) != n:
        raise fp.Error("as many names as parts")
    return {"part%d" % (i + 1): image.data[i] for i in range(n)}
"""

    def test_operations(self):
        ident, file = self.write(self.OPERATIONS)
        line, split = ident + ":line", ident + ":split"
        self.assertEqual(feusz.load_plugin(file), [line, split])
        doc = feusz.Document()
        doc.SetData("x", [1, 2, 3], symerr=[1, 1, 1])
        doc.AddOperation("op", line, {"y": "x"})
        self.assertEqual(list(doc.GetData("op/y")[0]), [2, 4, 6])
        self.assertEqual(list(doc.GetData("op/y")[1]), [1, 1, 1])
        self.assertEqual(doc.GetVariable("op/slope"), 2)
        self.assertEqual(list(doc.GetData("op/names")), ["a", "b"])
        # it follows its data, which may be expressions
        doc.SetData("x", [2, 2])
        self.assertEqual(list(doc.GetData("op/y")[0]), [4, 4])
        doc.AddOperation("op", line, {"y": "x+1", "weights": "x", "factor": 1})
        self.assertEqual(list(doc.GetData("op/y")[0]), [6, 6])

        # outputs by the settings
        doc.SetData2D("im", [[1, 2], [3, 4], [5, 6]])
        doc.AddOperation("s", split, {"image": "im", "n": 3})
        self.assertEqual(list(doc.GetData("s/part3")[0]), [5, 6])
        doc.SetDataText("t", ["a"])
        doc.AddOperation("s", split, {"image": "im", "names": "t"})
        with self.assertRaisesRegex(RuntimeError, "Split: as many names as parts"):
            doc.RunOperation("s")
        for settings, problem in (({}, 'choose data for "Image"'),
                                  ({"image": "t"}, "'t' is not a dataset of 2D data"),
                                  ({"image": "none"}, "Image: .*none"),
                                  ({"image": "im", "n": 0}, "Parts: 0 is smaller than 1")):
            with self.subTest(problem):
                doc.AddOperation("s", split, settings)
                with self.assertRaisesRegex(RuntimeError, problem):
                    doc.RunOperation("s")
        with self.assertRaisesRegex(RuntimeError, "has no operation 'other'"):
            doc.AddOperation("z", ident + ":other", {})
        with self.assertRaisesRegex(RuntimeError, "'no.such' is not available"):
            doc.AddOperation("z", "no.such:x", {})

    def test_operation_data_is_not_changed(self):
        ident, file = self.write("""
import feusz.plugin as fp
@fp.operation("T", outputs="y")
def change(y: fp.Data("Data")):
    y.data[0] = 9
    return {"y": y.data}
""")
        feusz.load_plugin(file)
        doc = feusz.Document()
        doc.SetData("x", [1, 2])
        doc.AddOperation("op", ident + ":change", {"y": "x"})
        with self.assertRaisesRegex(RuntimeError, r"read-only \(p.py, line \d+\)"):
            doc.RunOperation("op")
        self.assertEqual(list(doc.GetData("x")[0]), [1, 2])

    def test_operation_results(self):
        """What it returns has to be what it declared."""
        for outputs, returned, problem in (
                ("['y']", "{'z': [1]}", "returned 'z', which is not among its outputs"),
                ("['y', 'z']", "{'y': [1]}", "did not return 'z'"),
                ("['y']", "{'y': fp.Value(1)}", "returned 'y' as another kind"),
                ("[fp.VariableOut('y')]", "{'y': fp.Value('a')}", "returned 'y' as another kind"),
                ("['y']", "[1]", "returned list, not a dict"),
                ("lambda s: 1/0", "{}", "ZeroDivisionError")):
            with self.subTest(problem):
                ident, file = self.write("import feusz.plugin as fp\n@fp.operation('T', outputs=%s)"
                                         "\ndef f():\n    return %s\n" % (outputs, returned),
                                         name="%d.py" % Plugins.count)
                feusz.load_plugin(file)
                doc = feusz.Document()
                doc.AddOperation("op", ident + ":f")
                with self.assertRaisesRegex(RuntimeError, problem):
                    doc.RunOperation("op")
        for outputs, problem in (("[]", "needs outputs"), ("['a', 'a']", "two outputs named 'a'"),
                                 ("[1]", "an output needs a name")):
            with self.subTest(problem):
                ident, file = self.write("import feusz.plugin as fp\n@fp.operation('T', outputs=%s)"
                                         "\ndef f():\n    return {}\n" % outputs,
                                         name="%d.py" % Plugins.count)
                with self.assertRaisesRegex(RuntimeError, problem):
                    feusz.load_plugin(file)

    def test_operation_saved(self):
        body = ("import feusz.plugin as fp\n@fp.operation('T', outputs=['y', fp.VariableOut('v')])\n"
                "def f(y: fp.Data('Data')):\n    return {'y': y.data * %d, 'v': fp.Value(%d)}\n")
        ident, file = self.write(body % (2, 2))
        feusz.load_plugin(file)
        doc = feusz.Document()
        doc.SetData("x", [1, 2])
        doc.AddOperation("op", ident + ":f", {"y": "x"})
        doc.Save(self.path("a.fsz"))
        with open(self.path("a.fsz"), encoding="utf-8") as f:
            text = f.read()
        self.assertIn("'version': '1.0'", text)
        self.assertIn("'y': Column([2, 4])", text)
        # as it was: nothing to tell, trusted or not
        for trusted in (True, False):
            with warnings.catch_warnings():
                warnings.simplefilter("error")
                back = feusz.Document(self.path("a.fsz"), trusted=trusted)
            self.assertEqual(list(back.GetData("op/y")[0]), [2, 4])
        # an untrusted document does not run it
        back.SetData("x", [5])
        with self.assertRaisesRegex(RuntimeError, "only for a document that is trusted"):
            back.RunOperation("op")
        # another version: the saved results, until it is run or its data change
        self.write(body % (3, 3), ident, version="2.0")
        feusz.load_plugin(file)
        def opened():
            with self.assertWarnsRegex(RuntimeWarning, "version 1.0 of plugin '%s', and version "
                                       "2.0 is there now" % ident):
                return feusz.Document(self.path("a.fsz"), trusted=True)
        back = opened()
        self.assertEqual(list(back.GetData("op/y")[0]), [2, 4])
        self.assertEqual(back.RunOperation(), [])
        self.assertEqual(back.RunOperation("op"), ["op"])
        self.assertEqual(list(back.GetData("op/y")[0]), [3, 6])
        self.assertEqual(back.GetVariable("op/v"), 3)
        back = opened()
        back.SetData("x", [5])
        self.assertEqual(list(back.GetData("op/y")[0]), [15])
        # saved with what is there now
        back.Save(self.path("b.fsz"))
        with warnings.catch_warnings():
            warnings.simplefilter("error")
            back = feusz.Document(self.path("b.fsz"), trusted=True)
        self.assertEqual(list(back.GetData("op/y")[0]), [15])

    def test_interface(self):
        """As a plugin's own tests use it, without Feusz loading it."""
        @fp.reader("T")
        def read(file, n: fp.Number("N") = 1):
            return {"x": [n]}

        self.assertEqual(read(None, 3), {"x": [3]})
        with self.assertWarnsRegex(UserWarning, "careful"):
            fp.warn("careful")
        name = self.path("t.txt")
        with open(name, "wb") as f:
            f.write(b"\xef\xbb\xbfa\r\n")
        file = fp.File(name)
        with file.open() as f:
            self.assertEqual(f.read(), "a\n")
        with file.open("rb") as f:
            self.assertEqual(len(f.read()), 6)
        with self.assertRaises(ValueError):
            file.open("w")
        with self.assertRaises(ValueError):
            fp.DateDataset([datetime.datetime.now(datetime.timezone.utc)])


if __name__ == "__main__":
    unittest.main()
