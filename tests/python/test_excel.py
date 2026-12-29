# SPDX-License-Identifier: GPL-3.0-or-later
"""ImportFileXLSX(): Excel workbooks, written here as Excel writes them."""

import datetime
import os
import tempfile
import unittest
import warnings
import zipfile

import feusz

MAIN = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
PKG = "http://schemas.openxmlformats.org/package/2006/relationships"
# cell styles: 0 General, 1 a date, 2 of a format of its own, 3 a time of day,
# 4 elapsed time, 5 a number with a "d" in a text
STYLES = f"""<styleSheet xmlns="{MAIN}"><numFmts count="3">
<numFmt numFmtId="164" formatCode="[$-409]d\\-mmm\\-yy\\ h:mm;@"/>
<numFmt numFmtId="165" formatCode="[h]:mm:ss"/>
<numFmt numFmtId="166" formatCode="0.0&quot; days&quot;"/></numFmts>
<cellStyleXfs count="1"><xf numFmtId="14"/></cellStyleXfs>
<cellXfs count="6"><xf numFmtId="0"/><xf numFmtId="14"/><xf numFmtId="164"/>
<xf numFmtId="20"/><xf numFmtId="165"/><xf numFmtId="166"/></cellXfs></styleSheet>"""


def rows(*lines):
    """A sheet's rows: a cell is a number, or its attributes and content."""
    out = []
    for r, line in enumerate(lines, 1):
        cells = []
        for c, cell in enumerate(line):
            if cell is None:
                continue
            attrs, inner = cell if isinstance(cell, tuple) else ("", f"<v>{cell}</v>")
            cells.append(f'<c r="{chr(65 + c)}{r}" {attrs}>{inner}</c>')
        out.append(f'<row r="{r}">{"".join(cells)}</row>')
    return "".join(out)


def text(s):
    return 't="inlineStr"', f"<is><t>{s}</t></is>"


def write(path, sheets, strings=None, workbook=""):
    """A workbook of `sheets`, {name: the XML of its rows}."""
    names = list(sheets)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("_rels/.rels", f'<Relationships xmlns="{PKG}"><Relationship Id="rId1" '
                   f'Type="{REL}/officeDocument" Target="xl/workbook.xml"/></Relationships>')
        z.writestr("xl/workbook.xml", f'<workbook xmlns="{MAIN}" xmlns:r="{REL}">{workbook}'
                   "<sheets>" + "".join(f'<sheet name="{n}" sheetId="{i}" r:id="rId{i}"/>'
                                        for i, n in enumerate(names, 1)) + "</sheets></workbook>")
        # (the targets as either Excel or other programs write them)
        z.writestr("xl/_rels/workbook.xml.rels", f'<Relationships xmlns="{PKG}">' + "".join(
            f'<Relationship Id="rId{i}" Type="{REL}/worksheet" '
            f'Target="{"" if i % 2 else "/xl/"}worksheets/sheet{i}.xml"/>'
            for i in range(1, len(names) + 1)) +
            f'<Relationship Id="s" Type="{REL}/styles" Target="styles.xml"/>'
            f'<Relationship Id="t" Type="{REL}/sharedStrings" Target="sharedStrings.xml"/>'
            "</Relationships>")
        z.writestr("xl/styles.xml", STYLES)
        if strings:
            z.writestr("xl/sharedStrings.xml", f'<sst xmlns="{MAIN}">{strings}</sst>')
        for i, n in enumerate(names, 1):
            z.writestr(f"xl/worksheets/sheet{i}.xml", f'<worksheet xmlns="{MAIN}"><sheetData>'
                       f"{sheets[n]}</sheetData></worksheet>")


class TestExcel(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.file = os.path.join(self.tmp.name, "book.xlsx")

    def read(self, *lines, strings=None, workbook="", **args):
        write(self.file, {"Sheet1": rows(*lines)}, strings, workbook)
        doc = feusz.Document()
        doc.ImportFileXLSX(self.file, **args)
        return doc

    def test_values(self):
        # shared strings: runs of formats, not the readings of Japanese
        strings = ("<si><t>x</t></si><si><r><t>y</t></r><r><rPr><b/></rPr><t>1</t></r></si>"
                   "<si><t>\u6771\u4eac</t><rPh sb='0' eb='2'><t>\u30c8\u30a6</t></rPh></si>"
                   "<si><t>a_x000D_b</t></si>")
        doc = self.read(
            [('t="s"', "<v>0</v>"), ('t="s"', "<v>1</v>"), text("+-"), text("name"), text("on")],
            [0.1, ("", "<f>A2*2</f><v>0.2</v>"), "1E-2", ('t="s"', "<v>2</v>"),
             ('t="b"', "<v>1</v>")],
            [5, ('t="e"', "<f>NA()</f><v>#N/A</v>"), "0.02", ('t="s"', "<v>3</v>"),
             ('t="b"', "<v>0</v>")],
            [1e300, ('t="str"', "<f>1&amp;2</f><v>12</v>"), "0.03", text("c"),
             ('t="b"', "<v>1</v>")],
            strings=strings)
        self.assertEqual(sorted(doc.GetDatasets()), ["name", "on", "x", "y1"])
        self.assertEqual(list(doc.GetData("x")[0]), [0.1, 5, 1e300])
        y, error = doc.GetData("y1")[:2]
        self.assertEqual((y[0], y[2]), (0.2, 12))
        self.assertNotEqual(y[1], y[1])  # (missing)
        self.assertEqual(list(error), [0.01, 0.02, 0.03])
        self.assertEqual(list(doc.GetData("name")), ["\u6771\u4eac", "a\rb", "c"])
        self.assertEqual(list(doc.GetData("on")[0]), [1, 0, 1])

    def test_dates(self):
        head = [text(n) for n in ("day", "own", "time", "elapsed", "days")]
        line = [('s="1"', "<v>60</v>"), ('s="2"', "<v>46000.52325</v>"), ('s="3"', "<v>0.5</v>"),
                ('s="4"', "<v>1.5</v>"), ('s="5"', "<v>3</v>")]
        doc = self.read(head, line, [('s="1"', "<v>59</v>"), ('s="2"', "<v>46001</v>")])
        when = datetime.datetime
        # (Excel's 29 February 1900 is the day before 1 March)
        self.assertEqual(list(doc.GetData("day")), [when(1900, 2, 28), when(1900, 2, 28)])
        self.assertEqual(list(doc.GetData("own")),
                         [when(2025, 12, 9, 12, 33, 28, 800000), when(2025, 12, 10)])
        for name, value in (("time", 0.5), ("elapsed", 1.5), ("days", 3)):
            self.assertEqual(list(doc.GetData(name)[0]), [value])
        # counted from 1904, whatever a later version's element says
        doc = self.read(head, line, workbook='<workbookPr date1904="1"/><extLst><ext><workbookPr/>'
                        "</ext></extLst>")
        self.assertEqual(list(doc.GetData("day")), [when(1904, 3, 1)])

    def test_layout(self):
        # a table that does not start at A1, and one in rows
        doc = self.read([], [], [None, None, text("z")], [None, None, 7], [None, None, 8])
        self.assertEqual(list(doc.GetData("z")[0]), [7, 8])
        doc = self.read([text("p"), 1, 2], [text("q"), 3, 4], readrows=True, prefix="a/",
                        suffix="_s")
        self.assertEqual(sorted(doc.GetDatasets()), ["a/p_s", "a/q_s"])
        self.assertEqual(list(doc.GetData("a/q_s")[0]), [3, 4])
        doc = self.read([text("k"), text("v")], [1, 10], [2, 20], [1, 30], splitcolumn="k")
        self.assertEqual(sorted(doc.GetDatasets()), ["1/v", "2/v"])
        # as in a CSV file: blank cells are left out, unless they are data
        table = [text("v"), text("w")], [1, 5], [None, 6], [3, 7]
        self.assertEqual(len(self.read(*table).GetData("v")[0]), 2)
        self.assertEqual(len(self.read(*table, blanksaredata=True).GetData("v")[0]), 3)
        doc = self.read([1, 2], [3, 4], headermode="none")
        self.assertEqual(sorted(doc.GetDatasets()), ["col1", "col2"])

    def test_sheets_and_links(self):
        book = {"one": rows([text("a")], [1]), "two &amp; \u4e09": rows([text("a")], [2])}
        write(self.file, book)
        doc = feusz.Document()
        doc.ImportFileXLSX(self.file, linked=True)  # (the first)
        doc.ImportFileXLSX(self.file, sheet="two & \u4e09", prefix="t/", linked=True)
        self.assertEqual((doc.GetData("a")[0][0], doc.GetData("t/a")[0][0]), (1, 2))
        with self.assertRaisesRegex(Exception, "no sheet 'x'.*one, two"):
            doc.ImportFileXLSX(self.file, sheet="x")
        saved = os.path.join(self.tmp.name, "doc.fsz")
        old = os.path.join(self.tmp.name, "doc.vsz")
        doc.Save(saved)
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")  # (what Veusz will ignore)
            doc.Save(old)
        with open(saved, encoding="utf-8") as f:
            script = f.read()
        self.assertIn("ImportFileXLSX('book.xlsx', linked=True)", script)
        self.assertNotIn("SetData(", script)
        # (Veusz does not know the command: it has the values)
        with open(old, encoding="utf-8") as f:
            lines = f.read().splitlines()
        self.assertFalse([n for n in lines if n.startswith("ImportFileXLSX")])
        self.assertTrue([n for n in lines if n.startswith("ImportString(") or
                         n.startswith("SetData(")])
        # the file changed: read again, and when a document is opened
        book["two &amp; \u4e09"] = rows([text("a")], [3])
        write(self.file, book)
        doc.ReloadData()
        self.assertEqual((doc.GetData("a")[0][0], doc.GetData("t/a")[0][0]), (1, 3))
        for name in (saved, old):
            self.assertEqual(feusz.Document(name).GetData("t/a")[0][0], 3)

    def refused(self, why):
        doc = feusz.Document()
        with self.assertRaisesRegex(Exception, why):
            doc.ImportFileXLSX(self.file)
        self.assertEqual(list(doc.GetDatasets()), [])

    def test_refused(self):
        def put(data):
            with open(self.file, "wb") as f:
                f.write(data)
        put(b"a,b\n1,2\n")
        self.refused("not an Excel file")
        put(b"\xd0\xcf\x11\xe0" + bytes(600))
        self.refused("password")
        with zipfile.ZipFile(self.file, "w") as z:
            z.writestr("other.xml", "<a/>")
        self.refused("not an Excel file")
        for cells in ('<row r="1"><c r="A1"><v>1</v>',  # (cut)
                      '<row r="1"><c r="A1" t="s"><v>9</v></c></row>',  # (no such string)
                      '<row r="1"><c r="A1" t="s"><v>-1</v></c></row>',
                      '<row r="1"><c r="XFE1"><v>1</v></c></row>',  # (past the last)
                      '<row r="99999999"><c><v>1</v></c></row>',
                      '<row r="0"><c><v>1</v></c></row>',
                      '<row r="1"><c r="A1"><v>one</v></c></row>'):
            with self.subTest(cells=cells):
                write(self.file, {"s": cells})
                self.refused("damaged")
        # (two cells, but a table of millions)
        write(self.file, {"s": '<row r="1"><c r="XFD1"><v>1</v></c></row>'
                               '<row r="1048576"><c r="A1048576"><v>1</v></c></row>'})
        self.refused("too far apart")
        # a small file that would fill the memory
        write(self.file, {"s": ""})
        with zipfile.ZipFile(self.file) as z:
            parts = {n: z.read(n) for n in z.namelist()}
        with zipfile.ZipFile(self.file, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for name, data in parts.items():
                with z.open(name, "w") as f:
                    f.write(data)
                    if name.endswith("sheet1.xml"):
                        for _ in range(600):
                            f.write(b" " * 1_000_000)
        self.assertLess(os.path.getsize(self.file), 4_000_000)
        self.refused("too large")


if __name__ == "__main__":
    unittest.main(verbosity=2, exit=True)
