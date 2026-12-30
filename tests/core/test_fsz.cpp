// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.7) Documents as text and in HDF5
#include "core/datasetedit.h"
#include "core/analysis.h"
#include "core/commandinterface.h"
#include "core/dataset.h"
#include "core/datatree.h"
#include "core/dates.h"
#include "core/definitionfile.h"
#include "core/document.h"
#include "core/error.h"
#include "core/fszreader.h"
#include "core/fszwriter.h"
#include "core/linkedfile.h"
#include "core/pyliteral.h"
#include "core/pyrepr.h"
#include "core/readhdf5.h"
#include "core/reload.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"
#include "core/widget.h"
#include "python/runtime.h"

#include <QtTest>

#include <cmath>

using namespace feusz;

namespace {

QString q(const char* s) { return QString::fromUtf8(s); }

const char kHead[] = "document = {'format': 1}\n";

void write(const QString& path, const char* text) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) < 0)
        qFatal("cannot write %s", qPrintable(path));
}

QStringList dataNames(const Document& doc) {
    QStringList out;
    for (const DataNode& n : dataDescendants(doc, QString()))
        out << n.path + (n.isFolder() ? q("/") : QString());
    return out;
}

// `doc` saved in both ways and opened again: the same document, and the
// same text
void checkSame(const Document& doc, const QString& dir, bool order = true) {
    const QString text = documentSaveText(doc, dir);
    std::vector<QString> files{q("a.fsz")};
    if (hdf5Supported())
        files.push_back(q("a.fszh5"));
    for (const QString& name : files) {
        const QString path = QDir(dir).filePath(name);
        saveDocumentFile(doc, path);
        Document back;
        LoadOptions how;
        how.trusted = true;
        const LoadResult r = loadDocumentFile(back, path, how);
        QVERIFY2(r.ok, qPrintable(r.error + text));
        QCOMPARE(r.warnings, QStringList());
        QCOMPARE(documentSaveText(back, dir), text);
        const QStringList is = documentCommandText(back, dir).split(u'\n').mid(3);
        const QStringList was = documentCommandText(doc, dir).split(u'\n').mid(3);
        for (qsizetype i = 0; i < std::max(is.size(), was.size()); ++i)
            QCOMPARE(is.value(i), was.value(i));
        if (order)
            QCOMPARE(dataNames(back), dataNames(doc));
        QVERIFY(back.dataTree().attributes == doc.dataTree().attributes);
        QVERIFY(!back.canUndo() && !back.isModified());
    }
}

} // namespace

class TestFsz : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QString error;
        QVERIFY2(python::initialize(&error), qPrintable(error));
        python::installExpressionEvaluator();
    }

    void literals() {
        const auto parsed = parsePyAssignments(
            q("# a comment\na = {'x': [1, 2.5, -3, nan, inf, -inf,],  # another\n"
              "  \"it's\": ('\\u00b5\\n\\x41\\'', None, True), 'one': (1,), 'just': (1)}\n"
              "b = F([], G(1), k={'n': 0.50})\n"));
        QCOMPARE(parsed.size(), size_t(2));
        const PyNode& a = parsed[0].second;
        QVERIFY(a.isValue());
        QCOMPARE(pyRepr(a.value()), q("{\"it's\": (\"\u00b5\\nA'\", None, True), 'just': 1, "
                                      "'one': (1,), 'x': [1, 2.5, -3, nan, inf, -inf]}"));
        QCOMPARE(a.members[1].second.line, 3);
        const PyNode& b = parsed[1].second;
        QVERIFY(b.isCall("F") && b.items[1].isCall("G") && !b.isValue());
        QCOMPARE(b.member("k")->member("n")->name, q("0.50"));
        // a list of numbers is one array, however long; mixed ones are not
        QStringList many;
        for (int i = 0; i < 1000; ++i)
            many << QString::number(i * 0.5);
        const auto list = [&](const QString& last) {
            return parsePyAssignments(q("a = [") + many.join(u',') + last + q("]"))[0].second;
        };
        QCOMPARE(list({}).numbers.size(), size_t(1000));
        QCOMPARE(list({}).numbers[999], 499.5);
        const QString nested = q("[").repeated(95) + q("{'a': F(1)}") + q("]").repeated(95);
        QCOMPARE(parsePyAssignments(q("a = ") + nested).size(), size_t(1));
        const PyNode mixed = list(q(", 'x'"));
        QCOMPARE(mixed.literal.toList().size(), 1001);
        QCOMPARE(mixed.literal.toList()[999].toDouble(), 499.5);
        QCOMPARE(mixed.literal.toList()[1000].toString(), q("x"));
    }

    // Everything data can be, and the order and folders it is in
    void everything() {
        try {
            everythingIn();
        } catch (const Error& e) {
            QFAIL(qPrintable(e.message()));
        }
    }

private:
    void everythingIn() {
        QTemporaryDir tmp;
        Document doc;
        doc.setTrusted(true);
        doc.setCompatLevel(-1);
        CommandInterface ci(doc);
        ci.SetData(q("z/x"), QVariantList{0.1, 2, -0.0, 1e300, 1e15, 1e-5, 123456789012., std::nan(""), HUGE_VAL});
        ci.SetData(q("z/e"), QVariantList{1, 2}, QVariantList{0.5, 1}, QVariantList{-1, -2}, QVariantList{3, 4});
        ci.SetData(q("none"), QVariantList{});
        ci.SetDataText(q("words"), QVariantList{q("a 'b' \"c\"\n\\"), q("日本"), QString()});
        ci.SetDataDateTime(q("when"), QVariantList{dateStringToDate(q("2026-12-30T10:00:00.25")), dateStringToDate(q("1999-01-01")), std::nan("")});
        ci.SetData2D(q("grid"), QVariantList{QVariantList{1, 2, 3}, QVariantList{4, 5, 6}},
                     QVariantList{0, 3}, QVariantList{1, 2});
        ci.SetDataND(q("cube"), QVariantList{QVariantList{QVariantList{1, 2}, QVariantList{3, 4}}});
        ci.SetDataRange(q("steps"), 11, QVariantList{0, 1}, QVariantList{0.5, 1});
        ci.SetDataExpression(q("z/twice"), q("x*2"), q("x*0.1"), {}, {}, true);
        ci.SetDataExpression(q("curve"), q("t**2"), {}, {}, {}, true, QVariantList{0, 1, 5});
        ci.SetData2DExpression(q("grid2"), q("grid*2"), true);
        ci.SetData2DXYFunc(q("f2"), QVariantList{0, 1, 0.5}, QVariantList{0, 1, 0.25}, q("x*y"), true);
        ci.SetData2DExpressionXYZ(q("f3"), q("steps"), q("steps"), q("steps"), true);
        ci.CreateHistogram(q("steps"), q("h/bins"), q("h/values"), QVariantList{5, 0, 1, false}, {},
                           q("counts"), q("none"), true);
        ci.FilterDatasets(q("steps > 0.5"), {q("steps")}, q("up_"), {}, false, true);
        ci.DatasetPlugin(q("Multiply"), {{q("ds_in"), q("steps")}, {q("factor"), 2.}, {q("ds_out"), q("stat")}});
        ci.TagDatasets(q("good"), QVariantList{q("steps"), q("words"), q("h/bins")});
        ci.SetVariable(q("n"), q("0.50"), q("n0*2"), q("number"), q("%.2f"));
        ci.SetVariable(q("n0"), q("nan"));
        ci.SetVariable(q("name"), q("%{{ n }}% s"), {}, q("text"));
        ci.SetVariable(q("day"), q("2026-12-30"), {}, q("date"));
        ci.SetFunction(q("line"), q("a*x + b"), {}, {{q("a"), q("0.10")}, {q("b"), q("n*2")}},
                       {{q("x"), QVariantList{q("0"), q("n + 1")}}}, false, q("y = {a}x"));
        ci.SetFunction(q("round"), QVariantList{q("cos(t)"), q("sin(t)")}, QVariantList{q("t")}, {}, {}, false);
        ci.AddOperation(q("z/fit"), q("Statistics"), {{q("data"), q("e")}}, q("manual"));
        ci.AddOperation(q("later"), q("Statistics"), {{q("data"), q("steps")}}, q("auto"),
                        {{q("mean"), q("%.1f")}});
        ci.RunOperation(q("z/fit"));
        ci.AddFolder(q("empty/inner"));
        ci.SetDataAttributes(q("z/x"), q("Time"), q("s"), {});
        ci.SetDataAttributes(q("z/e"), q("Signal"), q("mV^{2}"), q("points"));
        ci.SetDataAttributes(q("n"), {}, q("K"), {});
        ci.SetDataAttributes(q("grid"), q("Height"), q("m"), {});
        ci.OrderData(q("name"), q("z"));
        ci.AddCustom(q("import"), q("scipy.special"), q("erf"));
        ci.AddCustom(q("color"), q("ink"), q("#102030"));
        ci.AddCustom(q("colormap"), q("two"), QVariantList{QVariantList{0., 0., 0., 255.}, QVariantList{255., 0., 0., 255.}});
        ci.To(ci.Add(q("page")));
        ci.Set(q("notes"), q("it's\n\"here\""));
        ci.To(ci.Add(q("graph")));
        ci.Set(q("dataScope"), q("z"));
        ci.SetToExpression(q("x/max"), q("max(x)"));
        ci.SetToReference(q("y/Line/color"), q("/page1/graph1/x/Line/color"));
        ci.Add(q("xy"), {{q("xData"), q("x")}, {q("yData"), q("e")}, {q("MarkerFill__color"), q("ink")}});
        ci.Add(q("bar"), {{q("lengths"), QVariantList{q("e"), q("x")}}});
        checkSame(doc, tmp.path());

        const QString text = documentSaveText(doc, tmp.path());
        for (const char* part :
             {"'n': Value(0.50, error=Expression('n0*2'), unit='K', format='%.2f')",
              "'name': '%{{ n }}% s'", "'day': Value('2026-12-30', type='date')", "'empty': {",
              "'inner': {}", "'xData': 'x'", "'max': Expression('max(x)')",
              "'words': Column(", "'2026-12-30T10:00:00.250000'",
              "[0.1, 2, -0.0, 1e+300, 1000000000000000.0, 1e-05, 123456789012, nan, inf]"})
            QVERIFY2(text.contains(q(part)), qPrintable(q(part) + q("\n") + text));
        // a name of a thing and of a folder at once, as Veusz' documents may have
        ci.SetData(q("n0/x"), QVariantList{1});
        ci.SetData(q("words/x"), QVariantList{1});
        QVERIFY(documentSaveText(doc).contains(q("'words/': {")));
        checkSame(doc, tmp.path(), false); // (the folder is put after the thing)
    }

private slots:

    // What comes from files: not the values, but what each is in its file, which
    // is read when the document is opened
    void sources() {
        QTemporaryDir tmp;
        write(tmp.filePath(q("one.csv")), "Time,Abs,+-\n0,1,0.1\n1,3,0.2\n");
        write(tmp.filePath(q("two.csv")), "Time,Bath\n0,300\n");
        Document doc;
        CommandInterface ci(doc);
        ci.AddImportPath(tmp.path());
        const auto import = [&](const char* file, const char* prefix) {
            CommandInterface::CsvImport a;
            a.csv.prefix = q(prefix);
            a.linked = true;
            ci.ImportFileCSV(q(file), a);
        };
        import("one.csv", "run1/");
        import("two.csv", "run1/b_");
        import("one.csv", "run2/in/");
        import("one.csv", "");
        ci.RenameDataset(q("run1/Time"), q("run1/t"));
        ci.RenameDataset(q("Abs"), q("other/a"));
        ci.RemoveDatasets(QVariantList{q("run2/in/Abs")});
        checkSame(doc, tmp.path());
        const QString text = documentSaveText(doc, tmp.path());
        for (const char* part : {"'one.csv'", "'t': Column(origin='Time')", "'Abs': Column(origin='Abs')",
                                 "'b_Bath': Column(origin=(1, 'Bath'))", "sources=["})
            QVERIFY2(text.contains(q(part)), qPrintable(q(part) + q("\n") + text));
        QVERIFY(!text.contains(tmp.path()));

        // the files are read to open it, and what became of them is told
        write(tmp.filePath(q("one.csv")), "Time,Abs,+-\n0,10,0.1\n1,30,0.2\n");
        QVERIFY(QFile::remove(tmp.filePath(q("two.csv"))));
        const QString path = tmp.filePath(q("a.fsz"));
        Document back;
        const LoadResult r = loadDocumentFile(back, path);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.sources.size(), 1);
        QVERIFY(r.sources[0].contains(q("one.csv' has changed")));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains(q("two.csv")) &&
                     r.warnings[0].endsWith(
                         q("two.csv' is not there. Missing: run1/b_Bath, run1/b_Time")),
                 qPrintable(r.warnings[0]));
        QCOMPARE(missingData(back), r.warnings);
        // (nothing but what the document has of it)
        QVERIFY(!back.dataset(q("run2/in/Abs")));
        QVERIFY(!back.isModified() && !back.canUndo());
        const auto values = [&](const char* name) {
            const auto ds = std::dynamic_pointer_cast<const Dataset1D>(back.dataset(q(name)));
            return ds ? ds->data() : Column{};
        };
        QCOMPARE(values("run1/Abs"), (Column{10, 30}));
        QCOMPARE(values("other/a"), (Column{10, 30}));
        QCOMPARE(values("run1/t"), (Column{0, 1}));
        QCOMPARE(values("run1/b_Bath"), Column{});
        const auto link = back.datasets().at(q("run1/t")).link;
        QVERIFY(link && link == back.datasets().at(q("run1/Abs")).link);
        QCOMPARE(int(link->fileState(true)), int(LinkedFile::FileState::Same));
        // saved without the file: nothing of it is lost, and it is found again
        const QString again = documentSaveText(back, tmp.path());
        QVERIFY(again.contains(q("'b_Bath': Column(origin=(1, 'Bath'))")));
        QVERIFY_THROWS_EXCEPTION(Error, saveDocumentFile(back, tmp.filePath(q("copy.fsz")),
                                                         SaveFormat::ByName, LinkedData::Embedded));
        write(tmp.filePath(q("two.csv")), "Time,Bath\n0,310\n");
        QCOMPARE(reloadLinkedDatasets(back).problems, QStringList());
        QCOMPARE(values("run1/b_Bath"), (Column{310}));
        QCOMPARE(missingData(back), QStringList());
        // a file that goes later takes nothing with it while the document is open
        QVERIFY(QFile::remove(tmp.filePath(q("two.csv"))));
        QCOMPARE(reloadLinkedDatasets(back).problems.size(), 1);
        QCOMPARE(values("run1/b_Bath"), (Column{310}));
        // (the same size: only the digest tells)
        write(tmp.filePath(q("one.csv")), "Time,Abs,+-\n0,10,0.1\n1,31,0.2\n");
        QCOMPARE(int(back.datasets().at(q("run1/t")).link->fileState()),
                 int(LinkedFile::FileState::Same));
        QCOMPARE(int(back.datasets().at(q("run1/t")).link->fileState(true)),
                 int(LinkedFile::FileState::Changed));
        // without the links
        QVERIFY_THROWS_EXCEPTION(Error, doc.applyOperation(std::make_unique<OperationDatasetEdit>(
                                            q("run1/Abs"), std::make_shared<Dataset1D>(Column{1}),
                                            q("change"))));
        const QString own = documentSaveText(doc, tmp.path(), LinkedData::Embedded);
        QVERIFY(!own.contains(q("File(")) && !own.contains(q("origin")));
        QVERIFY2(own.contains(q("'Abs': Column([1, 3], error=[0.1, 0.2], "
                                "copied_from='one.csv (sha256 "))
                     || own.contains(q("copied_from='one.csv (sha256 ")),
                 qPrintable(own));
        Document copy;
        QVERIFY(loadDocumentText(copy, own).ok);
        QVERIFY(linkedFiles(copy).empty());
        QCOMPARE(documentSaveText(copy), own);
    }

    // A column renamed in the file is missing: its last values are not put beside
    // the new ones of the others, also after saving
    void missingColumns() {
        QTemporaryDir tmp;
        const QString csv = tmp.filePath(q("a.csv")), path = tmp.filePath(q("a.fsz"));
        write(csv, "time,signal,note\ns,V,\n0,1,a\n1,2,b\n2,3,c\n");
        {
            Document doc;
            CommandInterface ci(doc);
            CommandInterface::CsvImport a;
            a.csv.headerRows = QStringList{q("unit")};
            a.linked = true;
            ci.ImportFileCSV(csv, a);
            ci.SetDataAttributes(q("time"), {}, q("ms"), {});
            saveDocumentFile(doc, path);
        }
        write(csv, "time,signal_new,note\nmin,mV,\n10,7,d\n11,8,e\n12,9,f\n");
        const auto values = [](const Document& d, const char* name) {
            const auto ds = std::dynamic_pointer_cast<const Dataset1D>(d.dataset(q(name)));
            return ds ? ds->data() : Column{-1};
        };
        for (int turn : {0, 1}) {
            Document doc;
            const LoadResult r = loadDocumentFile(doc, path);
            QVERIFY2(r.ok, qPrintable(r.error));
            QCOMPARE(values(doc, "time"), (Column{10, 11, 12}));
            QCOMPARE(values(doc, "signal"), Column{});
            QCOMPARE(doc.dataset(q("note"))->dataType(), q("text"));
            QCOMPARE(missingData(doc).size(), 1);
            QCOMPARE(r.sources.size(), turn ? 0 : 1);
            // the unit of the file is followed, but the document has its own; told once
            QCOMPARE(doc.dataAttributes(q("time")).unit, q("ms"));
            QCOMPARE(doc.dataAttributes(q("time")).fileUnit, q("min"));
            QCOMPARE(r.warnings.filter(q("'time' in the unit 'min' now, before in 's'; the document "
                                         "has 'ms'")).size(), turn ? 0 : 1);
            saveDocumentFile(doc, path);
        }
        // and when it is there again
        write(csv, "time,signal,note\ns,mV,\n0,1000,a\n");
        Document doc;
        const LoadResult r = loadDocumentFile(doc, path);
        QCOMPARE(missingData(doc), QStringList());
        QCOMPARE(values(doc, "signal"), (Column{1000}));
        QCOMPARE(doc.dataAttributes(q("signal")).unit, q("mV")); // (V before)
        QVERIFY2(r.warnings.join(q("; ")).contains(q("'signal' in the unit 'mV' now, before in 'V'")),
                 qPrintable(r.warnings.join(q("; "))));
        // values beside the name in the file are not used
        QVERIFY(loadDocumentText(doc, q("document = {'format': 1}\ndata = Folder(source=File('csv', "
                                        "'none.csv'), items={'x': Column([1, 2], origin='x')})\n"),
                                 tmp.path()).ok);
        QCOMPARE(values(doc, "x"), Column{});
    }

    void faults_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("line");
        QTest::addColumn<QString>("why");
        const auto row = [](const char* name, const char* text, int line, const char* why) {
            QTest::newRow(name) << q(text) << line << q(why);
        };
        row("format", "document = {'format': 2}\n", 1, "newer version of Feusz (format 2; ");
        row("older format", "document = {'format': 0}\n", 1, "older version of Feusz (format 0; ");
        row("huge format", "document = {'format': 99999999999999999999}\n", 1, "newer version");
        // (told also if the rest has a syntax that is not known yet)
        row("newer syntax", "# x\n\ndocument = {\n    # y\n    'format': 2,\n}\ndata = 1 if 2 else 3\n",
            5, "newer version of Feusz (format 2; ");
        row("format not first", "document = {'compat': 0, 'format': 2}\ndata = Tensor(1)\n", 1,
            "newer version of Feusz (format 2; ");
        row("no format", "document = {}\n", 1, "does not tell its format");
        row("other name", "document = {'format': 1}\nmore = 1\n", 2, "'more' is not a part");
        row("program", "document = {'format': 1}\nimport os\n", 2, "only assignments");
        row("calculated", "document = {'format': 1}\ndata = {'a': 1 + 1}\n", 2, "is expected");
        row("call", "document = {'format': 1}\ndata = {\n'a': __import__('os')}\n", 3,
            "is nothing that data can be");
        row("name", "document = {'format': 1}\ndata = {\n'a': x}\n", 3, "'x' has no meaning");
        row("twice", "document = {'format': 1}\ndata = {'a': 1,\n'a': 2}\n", 3, "'a' is there twice");
        row("part twice", "document = {'format': 1}\ndata = {}\ndata = {}\n", 3, "given twice");
        row("no end", "document = {'format': 1}\ndata = {'a': [1, 2\n", 3, "\"]\" is missing");
        row("no end of text", "document = {'format': 1}\ndata = {'a': 'x\n}\n", 2, "no end");
        row("argument", "document = {'format': 1}\ndata = {'a': Column([1], units='s')}\n", 2,
            "Column() has no 'units'");
        row("errors", "document = {'format': 1}\ndata = {'a': Column([1], error=[1, 2])}\n", 2,
            "2 errors for 1 values");
        row("values", "document = {'format': 1}\ndata = {'a': Column([1, 'b'])}\n", 2,
            "something else than numbers");
        row("shape", "document = {'format': 1}\ndata = {'a': Array([2, 2], [1, 2, 3])}\n", 2, "");
        row("rows", "document = {'format': 1}\ndata = {'a': Grid([[1, 2], [3]])}\n", 2, "");
        row("path", "document = {'format': 1}\ndata = {'a/b': 1}\n", 2, "cannot be a name");
        row("up", "document = {'format': 1}\ndata = {'..': {'b': 1}}\n", 2, "cannot be a name");
        row("stored", "document = {'format': 1}\ndata = {'a': Column(Stored('/data/a'))}\n", 2,
            ".fszh5 file only");
        row("source", "document = {'format': 1}\ndata = {'a': Column([1], origin='x')}\n", 2,
            "'origin' names nothing");
        row("made", "document = {'format': 1}\ndata = {'a': Made('/b', output='bins')}\n", 2,
            "not made by anything");
        row("widget", "document = {'format': 1}\nfigure = Widget('document', items={\n'a': Widget('no')})\n",
            3, "");
        row("figure", "document = {'format': 1}\nfigure = Widget('page')\n", 2, "Widget('document')");
        QTest::newRow("deep") << q(kHead) + q("data = ") + q("[").repeated(5000) << 2 << q("too deeply");
    }
    void faults() {
        QFETCH(QString, text);
        QFETCH(int, line);
        QFETCH(QString, why);
        Document doc;
        QVERIFY(isDocumentText(text));
        const LoadResult r = loadCommandScript(doc, text);
        QVERIFY(!r.ok && !r.needsTrustedPython);
        QCOMPARE(r.errorLine, line);
        QVERIFY2(r.error.startsWith(q("Line %1: ").arg(line)) && r.error.contains(why),
                 qPrintable(r.error));
        QVERIFY(doc.datasets().empty() && doc.parts().empty() && !doc.canUndo());
    }

    // A fault in the text leaves the open document as it is
    void faultKeepsDocument() {
        Document doc;
        CommandInterface(doc).SetData(q("x"), QVariantList{1});
        QVERIFY(!loadDocumentText(doc, q("document = {'format': 1}\ndata = [\n")).ok);
        QVERIFY(doc.dataset(q("x")));
    }

    // Settings that are not known are left out, and told
    void unknownSettings() {
        Document doc;
        const LoadResult r = loadDocumentText(
            doc, q(kHead) + q("figure = Widget('document', items={'p': Widget('page', {\n"
                              "'width': '3cm', 'other': 1, 'Background': {'depth': 2}})})\n"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 2);
        QVERIFY(r.warnings[0].startsWith(q("Line 3: setting 'other' of '/p'")));
        QVERIFY(r.warnings[1].contains(q("'Background/depth'")));
        QCOMPARE(doc.resolveSetting(nullptr, q("/p/width"))->value().toString(), q("3cm"));
    }

    // Written by hand: the short forms
    void byHand() {
        Document doc;
        const LoadResult r = loadDocumentText(
            doc, q("# mine\n\ndocument = {\n  'format': 1,\n}\n"
                   "data = {'k': 2, 's': 'A', 'x': Column([1, 2], unit='s'), 'run': {'y': Column([3])}}\n"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(doc.variableValue(q("k"))->number, 2.);
        QCOMPARE(doc.variableValue(q("s"))->text, q("A"));
        QCOMPARE(doc.dataAttributes(q("x")).unit, q("s"));
        QCOMPARE(dataNames(doc), (QStringList{q("k"), q("s"), q("x"), q("run/"), q("run/y")}));
        // definitions can be taken from it
        const DefinitionFile file = readDefinitions(q(kHead) + q("data = {'k': 2, 'x': Column([1])}\n"));
        QCOMPARE(definitionsOf(*file.contents).size(), size_t(1));
    }
};

QTEST_GUILESS_MAIN(TestFsz)
#include "test_fsz.moc"
