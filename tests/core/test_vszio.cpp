// SPDX-License-Identifier: GPL-3.0-or-later
// Parsing and running command scripts (.vsz / .fsz).
#include "core/commandinterface.h"
#include "core/dataset.h"
#include "core/datasetedit.h"
#include "core/datasetrename.h"
#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/pyrepr.h"
#include "core/reload.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace feusz;

class TestVszIO : public QObject {
    Q_OBJECT

private slots:
    // sets, as Veusz rrepr() writes them: set([...]), without duplicates
    void parsesSets() {
        const auto st = parseCommandScript(
            QStringLiteral("f(set(['b', 'a', 'b']), set(), set((1, 2.0, 1)))\nf(set(1))\n"));
        QCOMPARE(st.size(), size_t(2));
        QVERIFY2(st[0].isLiteralCall, qPrintable(st[0].problem));
        QCOMPARE(pyRepr(st[0].args[0].value), QStringLiteral("set(['a', 'b'])"));
        QCOMPARE(pyRepr(st[0].args[1].value), QStringLiteral("set([])"));
        QCOMPARE(pyRepr(st[0].args[2].value), QStringLiteral("set([1, 2.0])"));
        QVERIFY(pyEqual(st[0].args[0].value,
                        QVariant::fromValue(PySet{{QStringLiteral("a"), QStringLiteral("b")}})));
        QVERIFY(!st[1].isLiteralCall); // not a sequence
    }

    void parsesLiterals() {
        const auto st = parseCommandScript(QStringLiteral(
            "# comment\n"
            "Set('a', (1, -2.5, 'x'))  # trailing\n"
            "Set(u'b', [True, None, {'k': 1e3}])\n"
            "Set('c', \"it's\" 'joined'\n"
            "    )\n"
            "Set('d', '''multi\nline''');Set('e', r'\\alpha', )\n"
            "Set('f', (1,)); Set('g', ()); Set('h', '\\u00e9\\x41\\n')\n"
            "Set('i', 0x10); Set('j', nan)\n"));
        QCOMPARE(st.size(), size_t(10));
        for (const auto& s : st)
            QVERIFY2(s.isLiteralCall, qPrintable(s.problem));
        QCOMPARE(pyRepr(st[0].args[1].value), QStringLiteral("(1, -2.5, 'x')"));
        QCOMPARE(pyRepr(st[1].args[1].value), QStringLiteral("[True, None, {'k': 1000.0}]"));
        QCOMPARE(st[2].args[1].value.toString(), QStringLiteral("it'sjoined"));
        QCOMPARE(st[2].line, 4);
        QCOMPARE(st[3].args[1].value.toString(), QStringLiteral("multi\nline"));
        QCOMPARE(st[4].args[1].value.toString(), QStringLiteral("\\alpha"));
        QCOMPARE(pyRepr(st[5].args[1].value), QStringLiteral("(1,)"));
        QCOMPARE(pyRepr(st[6].args[1].value), QStringLiteral("()"));
        QCOMPARE(st[7].args[1].value.toString(), QStringLiteral("éA\n"));
        QCOMPARE(st[8].args[1].value, QVariant(qlonglong(16)));
        QVERIFY(std::isnan(st[9].args[1].value.toDouble()));
        // exact source is kept for preservation
        QCOMPARE(st[3].source, QStringLiteral("Set('d', '''multi\nline''')"));
    }

    void rejectsOversizedIntegers() {
        for (const QString& script : {QStringLiteral("SetDataRange('x',4294967298,(0,1))"),
                                      QStringLiteral("SetCompatLevel(-4294967296)"),
                                      QStringLiteral("MoveWidget('/x','/',2147483648)")}) {
            Document doc;
            const auto r = loadCommandScript(doc, script);
            QVERIFY(!r.ok);
            QVERIFY2(r.error.contains(QStringLiteral("out of range")), qPrintable(r.error));
            QVERIFY(doc.datasets().empty());
            QVERIFY(doc.root()->children().empty());
        }
    }

    // Brackets as deep as Python takes, and no deeper (these overflowed
    // the stack)
    void limitsNesting() {
        const auto nested = [](int n) {
            return QStringLiteral("f(%1%2)").arg(QString(n - 1, QLatin1Char('[')),
                                                 QString(n - 1, QLatin1Char(']')));
        };
        QVERIFY(parseCommandScript(nested(200)).front().isLiteralCall);
        for (int n : {201, 200000}) {
            Document doc;
            const LoadResult r = loadCommandScript(doc, nested(n));
            QVERIFY(!r.ok);
            QVERIFY(!r.needsTrustedPython);
            QVERIFY2(r.error.contains(QStringLiteral("nested")), qPrintable(r.error));
        }
        // signs
        const auto signs = [](int n) {
            return parseCommandScript(
                       QStringLiteral("f(") + QString(n, QLatin1Char('-')) + QStringLiteral("3)"))
                .front()
                .args.at(0)
                .value;
        };
        QCOMPARE(signs(1), QVariant(qlonglong(-3)));
        QCOMPARE(signs(200000), QVariant(qlonglong(3)));
        QCOMPARE(parseCommandScript(QStringLiteral("f(-+-+-2.5, --True)")).front().args.at(0).value,
                 QVariant(-2.5));

        // widgets
        Document doc;
        CommandInterface ci(doc);
        ci.Add(QStringLiteral("page"));
        ci.To(QStringLiteral("page1"));
        for (int i = 1; i < 100; ++i) {
            ci.Add(QStringLiteral("grid"));
            ci.To(QStringLiteral("grid1"));
        }
        QVERIFY_THROWS_EXCEPTION(Error, ci.Add(QStringLiteral("grid")));
        // (a graph's axes count)
        ci.To(QStringLiteral(".."));
        QVERIFY_THROWS_EXCEPTION(Error, ci.Add(QStringLiteral("graph")));
        ci.Add(QStringLiteral("graph"), {{QStringLiteral("autoadd"), false}});
        // (nor by moving a widget with others in it)
        ci.To(QStringLiteral("/page1"));
        ci.Add(QStringLiteral("grid"));
        ci.To(QStringLiteral("grid2"));
        ci.Add(QStringLiteral("grid"));
        QString deep = QStringLiteral("/page1");
        for (int i = 0; i < 98; ++i)
            deep += QStringLiteral("/grid1");
        QVERIFY_THROWS_EXCEPTION(
            Error, doc.applyOperation(std::make_unique<OperationWidgetMove>(
                       QStringLiteral("/page1/grid2"), deep, -1)));
        QVERIFY(doc.resolveWidget(nullptr, QStringLiteral("/page1/grid2/grid1")));
    }

    void rejectsPrograms() {
        const QStringList programs = {
            QStringLiteral("x = 1\n"),
            QStringLiteral("Set('a', x)\n"),
            QStringLiteral("Set('a', 1 + 2)\n"),
            QStringLiteral("import os\n"),
            QStringLiteral("for i in range(3):\n    Add('page')\n"),
            QStringLiteral("__import__('os').system('echo hi')\n"),
            QStringLiteral("Set('a', ''.join(['x']))\n"),
            QStringLiteral("Set('a', f'{1}')\n"),
            QStringLiteral("print('hello')\n"),
        };
        for (const QString& p : programs) {
            Document doc;
            const LoadResult r = loadCommandScript(doc, p);
            QVERIFY2(!r.ok, qPrintable(p));
            QVERIFY2(r.needsTrustedPython, qPrintable(p));
            QVERIFY(doc.root()->children().empty());
        }
        Document doc;
        LoadResult r = loadCommandScript(doc, QStringLiteral("Set('a', 'unterminated)\n"));
        QVERIFY(!r.ok);
        QVERIFY(!r.needsTrustedPython);
        QCOMPARE(r.errorLine, 1);
        r = loadCommandScript(doc, QStringLiteral("Add('page'\n"));
        QVERIFY(!r.ok);
        // a failing command leaves an empty document
        r = loadCommandScript(doc, QStringLiteral("Add('page')\nAdd('xy')\n"));
        QVERIFY(!r.ok);
        QCOMPARE(r.errorLine, 2);
        QVERIFY(doc.root()->children().empty());
    }

    // bytes that are not UTF-8 were replaced without a word
    void invalidUtf8() {
        QTemporaryDir tmp;
        const auto load = [&](Document& doc, const QByteArray& bytes) {
            const QString path = tmp.filePath(QStringLiteral("a.vsz"));
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
                qFatal("cannot write");
            f.close();
            return loadDocumentFile(doc, path);
        };
        Document doc;
        LoadResult r = load(doc, "Add('page')\r\nSet('page1/notes', 'caf\xe9')\r\n");
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].startsWith(QLatin1String("Line 2 is not valid UTF-8")),
                 qPrintable(r.warnings[0]));
        QCOMPARE(CommandInterface(doc).Get(QStringLiteral("/page1/notes")).toString(),
                 QStringLiteral("caf\uFFFD"));
        // several lines; a character cut off at the end of its line, and of
        // the file
        r = load(doc, "# \xe3\x81\nAdd('page')\n# \xff\n# \xc3");
        QVERIFY(r.ok);
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].startsWith(QLatin1String("3 lines ")) &&
                     r.warnings[0].contains(QLatin1String("the first is line 1:")),
                 qPrintable(r.warnings[0]));
        // valid: other alphabets, a byte order mark, and U+FFFD itself
        r = load(doc, "\xef\xbb\xbf"
                      "Add('page')\nSet('page1/notes', '\xe8\xaa\x9e \xf0\x9f\x98\x80 "
                      "\xef\xbf\xbd')\n");
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(r.warnings.isEmpty());
        // not loaded: the error says it too (UTF-16)
        r = load(doc, QByteArray("\xff\xfe" "A\0d\0d\0(\0", 10));
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains(QLatin1String("not valid UTF-8")), qPrintable(r.error));
    }

    // ... in a stylesheet or custom definitions
    void invalidUtf8CommandFile() {
        QTemporaryDir tmp;
        const QString path = tmp.filePath(QStringLiteral("a.vst"));
        const auto write = [&](const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        Document doc;
        const QString descr = QStringLiteral("load");
        QVERIFY(write("AddCustom('constant', 'a', '1')\r\n# caf\xe9\r\n"));
        const QString warning = runCommandFile(doc, path, descr);
        QVERIFY2(warning.startsWith(QLatin1String("Line 2 is not valid UTF-8")),
                 qPrintable(warning));
        QVERIFY(doc.canUndo());
        QVERIFY(write("AddCustom('constant', 'b', '\xc3\xa9')\n"));
        QCOMPARE(runCommandFile(doc, path, descr), QString());
        // not loaded: the error says it too
        QVERIFY(write("Set('nothing\xe9', 1)\n"));
        QString error;
        try {
            runCommandFile(doc, path, descr);
        } catch (const Error& e) {
            error = e.message();
        }
        QVERIFY2(error.contains(QLatin1String("Line 1 is not valid UTF-8")), qPrintable(error));
    }

    void loadsAndSaves() {
        Document doc;
        const LoadResult r = loadCommandScript(doc, QStringLiteral(
            "SetCompatLevel(1)\n"
            "ImportString('x(numeric)','''\n1\n2\n''')\n"
            "DatasetPlugin('Add', {'ds_in': u'x', 'ds_out': u'y', 'value': 1.0})\n"
            "Add('page', name='page1', autoadd=False)\n"
            "To('page1')\n"
            "Add('graph', name='graph1', autoadd=False)\n"
            "To('graph1')\n"
            "Set('leftMargin', '2cm')\n"
            "Add('xy', name=u'xy1', autoadd=False)\n"
            "To('xy1')\n"
            "Set('color', 'red')\n"
            "SetToReference('MarkerFill/color', '../PlotLine/color')\n"
            "To('..')\n"
            "To('..')\n"
            "To('..')\n"
            "Export('out.pdf')\n"));
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(doc.compatLevel(), 1);
        QCOMPARE(r.preservedCount, 1); // DatasetPlugin
        QCOMPARE(CommandInterface(doc).GetDatasets(), QStringList{QStringLiteral("x")});
        QCOMPARE(r.warnings.size(), 2); // preserved data + skipped Export
        QVERIFY(!doc.isModified());
        QVERIFY(!doc.canUndo());

        CommandInterface ci(doc);
        // compat level 1: FillBelow colour follows the line colour
        QCOMPARE(ci.Get(QStringLiteral("/page1/graph1/xy1/FillBelow/color")).toString(),
                 QStringLiteral("red"));

        const QString text = documentSaveText(doc);
        QVERIFY2(text.startsWith(QLatin1String("# Feusz saved document")), qPrintable(text));
        QVERIFY2(text.contains(QLatin1String(
            "SetCompatLevel(1)\n"
            "ImportString('x(numeric)','''\n1.000000e+00\n2.000000e+00\n''')\n"
            "DatasetPlugin('Add', {'ds_in': u'x', 'ds_out': u'y', 'value': 1.0})\n"
            // Veusz quirk, reproduced: its stylesheet copy of the
            // axis-function settings is never at the default
            "Set('StyleSheet/axis-function/autoRange', 'next-tick')\n"
            "Add('page', name='page1', autoadd=False)\n")), qPrintable(text));
        QVERIFY(text.contains(QLatin1String("Set('leftMargin', '2cm')\n")));
        QVERIFY(text.contains(
            QLatin1String("SetToReference('MarkerFill/color', '../PlotLine/color')\n")));
        QVERIFY(!text.contains(QLatin1String("Export")));
    }

    void backwardCompatSettings() {
        Document doc;
        CommandInterface ci(doc);
        ci.To(ci.Add(QStringLiteral("page")));
        ci.To(ci.Add(QStringLiteral("graph")));
        ci.To(ci.Add(QStringLiteral("xy")));
        // old 'bezierJoin' is translated into 'interpType'
        ci.Set(QStringLiteral("PlotLine/bezierJoin"), true);
        QCOMPARE(ci.Get(QStringLiteral("PlotLine/interpType")).toString(),
                 QStringLiteral("loose-Bezier"));
        doc.undo();
        QCOMPARE(ci.Get(QStringLiteral("PlotLine/interpType")).toString(), QStringLiteral("linear"));
        // it is never written back
        ci.Set(QStringLiteral("PlotLine/bezierJoin"), true);
        const QString text = widgetSaveText(*doc.root());
        QVERIFY(!text.contains(QLatin1String("bezierJoin")));
        QVERIFY(text.contains(QLatin1String("Set('PlotLine/interpType', 'loose-Bezier')")));
    }

    void explicitDefaultIsNotSaved() {
        Document doc;
        CommandInterface ci(doc);
        ci.To(ci.Add(QStringLiteral("page")));
        // stylesheet-linked setting: any explicit value is saved (Veusz)
        ci.Set(QStringLiteral("width"), ci.Get(QStringLiteral("width")));
        QVERIFY(widgetSaveText(*doc.root()).contains(QLatin1String("Set('width'")));
        // linking back to the stylesheet is the default again
        ci.SetToReference(QStringLiteral("width"), QStringLiteral("/StyleSheet/page/width"));
        QVERIFY(!widgetSaveText(*doc.root()).contains(QLatin1String("width")));
    }

    // Veusz exportStyleSheet() (reference from Veusz 4.2.1, with two
    // settings changed) and OperationLoadStyleSheet
    void styleSheetExport() {
        Document doc;
        CommandInterface ci(doc);
        ci.Set(QStringLiteral("/StyleSheet/xy/marker"), QStringLiteral("square"));
        ci.Set(QStringLiteral("/StyleSheet/Font/size"), QStringLiteral("16pt"));
        QFile ref(QStringLiteral(FEUSZ_TEST_DATA_DIR "/stylesheet_export.txt"));
        QVERIFY(ref.open(QIODevice::ReadOnly));
        const QStringList expected = QString::fromUtf8(ref.readAll()).split(QLatin1Char('\n'));
        const QString text = styleSheetSaveText(doc);
        const QStringList got = text.split(QLatin1Char('\n'));
        QStringList differences;
        for (qsizetype i = 0; i < std::min(got.size(), expected.size()); ++i)
            if (got[i] != expected[i])
                differences << got[i] + QStringLiteral("  (Veusz: ") + expected[i] + u')';
        QVERIFY2(differences.isEmpty(), qPrintable(differences.join(QLatin1Char('\n'))));
        QCOMPARE(got.size(), expected.size());
        QVERIFY(styleSheetFileText(doc).startsWith(QLatin1String("# Feusz exported stylesheet")));

        Document other;
        runCommandsOnDocument(other, styleSheetFileText(doc), QStringLiteral("load stylesheet"));
        QCOMPARE(styleSheetSaveText(other), text);
        QCOMPARE(other.undoDescription(), QStringLiteral("load stylesheet"));
    }

    // review 9eb892f #5: what only Feusz has is saved in Veusz' formats as
    // comments Veusz skips ("#feusz: "), and restored by Feusz
    void veuszDialect() {
        Document doc;
        CommandInterface ci(doc);
        ci.SetData(QStringLiteral("x"), QVariantList{1, 2, 3});
        ci.Add(QStringLiteral("page"));
        ci.To(QStringLiteral("page1"));
        ci.Add(QStringLiteral("graph"));
        ci.To(QStringLiteral("graph1"));
        ci.Add(QStringLiteral("fit"));
        ci.Set(QStringLiteral("fit1/fitter"), QStringLiteral("lm"));
        ci.Add(QStringLiteral("implicit"));
        ci.Set(QStringLiteral("implicit1/function"), QStringLiteral("x**2+y**2-1"));
        QCOMPARE(feuszOnlyFeatures(doc),
                 (QStringList{QStringLiteral("/page1/graph1/fit1/fitter"),
                              QStringLiteral("/page1/graph1/implicit1")}));
        QCOMPARE(dialectOfFile(QStringLiteral("a.vsz")), Dialect::Veusz);
        QCOMPARE(dialectOfFile(QStringLiteral("a.vszh5")), Dialect::Veusz);
        QCOMPARE(dialectOfFile(QStringLiteral("a.fsz")), Dialect::Feusz);

        // (without the time of saving)
        const auto saved = [](const Document& d, Dialect dialect = Dialect::Feusz) {
            QStringList lines =
                documentSaveText(d, {}, LinkedData::Linked, dialect).split(QLatin1Char('\n'));
            lines.removeIf([](const QString& l) { return l.startsWith(QLatin1String("# Saved at")); });
            return lines.join(QLatin1Char('\n'));
        };
        const QString feusz = saved(doc);
        QVERIFY(feusz.contains(QLatin1String("\nSet('fitter', 'lm')\n")));
        QVERIFY(!feusz.contains(QLatin1String(kFeuszCommentPrefix)));
        const QString veusz = saved(doc, Dialect::Veusz);
        QVERIFY2(veusz.contains(QLatin1String("\n#feusz: Set('fitter', 'lm')\n")), qPrintable(veusz));
        QVERIFY(veusz.contains(QLatin1String("\n#feusz: Add('implicit', name='implicit1'")));
        // every line Veusz runs is one it knows (no "implicit", "fitter")
        for (const QString& line : veusz.split(QLatin1Char('\n')))
            if (!line.startsWith(QLatin1Char('#')))
                QVERIFY2(!line.contains(QLatin1String("implicit")) &&
                             !line.contains(QLatin1String("fitter")),
                         qPrintable(line));
        // (as many lines: errors keep their line numbers)
        QCOMPARE(veusz.count(QLatin1Char('\n')), feusz.count(QLatin1Char('\n')));
        QCOMPARE(restoreFeuszStatements(veusz), feusz);

        Document back;
        QVERIFY(loadCommandScript(back, veusz).ok);
        QCOMPARE(saved(back), feusz);

        // the default style of a widget type of Feusz' own
        const QString style = QStringLiteral("/StyleSheet/implicit/Line/width");
        const QString line = QStringLiteral("/page1/graph1/implicit1/Line/width");
        QCOMPARE(doc.findSetting(line)->value().toString(), QStringLiteral("0.5pt"));
        ci.To(QStringLiteral("/"));
        ci.Set(style, QStringLiteral("3pt"));
        QCOMPARE(doc.findSetting(line)->value().toString(), QStringLiteral("3pt"));
        QVERIFY(feuszOnlyFeatures(doc).contains(style));
        QVERIFY(saved(doc, Dialect::Veusz)
                    .contains(QLatin1String("\n#feusz: Set('StyleSheet/implicit/Line/width', '3pt')\n")));
        Document styled;
        QVERIFY(loadCommandScript(styled, saved(doc, Dialect::Veusz)).ok);
        QCOMPARE(saved(styled), saved(doc));
        QCOMPARE(styled.findSetting(line)->value().toString(), QStringLiteral("3pt"));
    }

    // values and import arguments of Feusz' own: these were written as if
    // Veusz could read them
    // only what a save writes is restored
    void feuszComments() {
        const auto same = [](const char* s) {
            const QString text = QString::fromLatin1(s);
            return restoreFeuszStatements(text) == text;
        };
        const auto restored = [](const char* s, const char* expected) {
            const QString out = restoreFeuszStatements(QString::fromLatin1(s));
            return out == QString::fromLatin1(expected) && restoreFeuszStatements(out) == out;
        };
        QVERIFY(restored("#feusz: Set('a', 'b')\n", "Set('a', 'b')\n"));
        QVERIFY(restored("To('x')\r\n#feusz: Set('a', [('b', True)])\r\nTo('..')\r\n",
                         "To('x')\r\nSet('a', [('b', True)])\r\nTo('..')\r\n"));
        QVERIFY(restored("a = 'it\\'s' # it's (\n#feusz: Add('implicit', name='i')\n",
                         "a = 'it\\'s' # it's (\nAdd('implicit', name='i')\n"));
        QVERIFY(restored("a = '''x''' + \"\"\"'\"\"\"\n#feusz: To('i')",
                         "a = '''x''' + \"\"\"'\"\"\"\nTo('i')"));
        // not a statement there
        QVERIFY(same("a = '''\n#feusz: To('i')\n'''\n"));
        QVERIFY(same("a = \"\"\"'''\n#feusz: To('i')\n\"\"\"\n"));
        QVERIFY(same("SetData('x', [1,\n#feusz: To('i')\n2])\n"));
        QVERIFY(same("a = 1 + \\\n#feusz: To('i')\n"));
        QVERIFY(same("if a:\n#feusz: To('i')\n\n  b()\n"));
        // not one document command
        for (const char* s : {"#feusz: import os\n", "#feusz: x = 1\n", "#feusz: To('i'); f()\n",
                              "#feusz: To(f())\n", "#feusz: Export('a.pdf')\n",
                              "#feusz: Save('a.vsz')\n", "#feusz: print('a')\n",
                              "#feusz: To('''i\n", "#feusz: Set('a',\n'b')\n",
                              "#feusz: #feusz: To('i')\n", "#feusz:  To('i')\n", "#feusz: \n",
                              " #feusz: To('i')\n"})
            QVERIFY2(same(s), s);
    }

    void veuszDialectValues() {
        QTemporaryDir tmp;
        const auto write = [&](const char* name, const QByteArray& bytes) {
            QFile f(tmp.filePath(QLatin1String(name)));
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
                qFatal("cannot write");
        };
        write("b.dat", "1 10\n2 20\n\n3 30\n4 40\n");
        write("s.csv", "sample,v\np,1\nq,2\n");
        Document doc;
        const LoadResult r = loadCommandScript(
            doc,
            QStringLiteral("ImportFile('b.dat', 'x y', useblocks=True, linked=True, "
                           "blockfolders=True)\n"
                           "ImportFileCSV('s.csv', linked=True, splitcolumn='sample')\n"
                           "ImportFile('b.dat', 'plain', linked=True)\n"
                           "ImportFile('gone.dat', 'z', linked=True, blockfolders=True)\n"
                           "Add('page', name='p', autoadd=False)\nTo('p')\n"
                           "Add('graph', name='g', autoadd=False)\nTo('g')\n"
                           "Add('bar', name='b', autoadd=False)\n"
                           "Set('b/mode', 'stacked-relative')\n"
                           "Add('key', name='k', autoadd=False)\n"
                           "Set('k/horzPosn', 'outside-left')\n"
                           "Set('k/vertPosn', 'bottom')\n"),
            tmp.path());
        QVERIFY2(r.ok, qPrintable(r.error));
        const auto datasets = [](const Document& d) {
            QStringList out;
            for (const auto& [name, entry] : d.datasets()) {
                const auto* d1 = dynamic_cast<const Dataset1D*>(entry.dataset.get());
                out << name + (entry.link ? QStringLiteral(" linked") : QString());
                if (d1)
                    for (double v : d1->data())
                        out.last() += QStringLiteral(" %1").arg(v);
            }
            return out;
        };
        const QStringList before = datasets(doc);
        QVERIFY2(before.contains(QStringLiteral("block2/y linked 30 40")),
                 qPrintable(before.join(QLatin1Char('\n'))));

        const QStringList only = feuszOnlyFeatures(doc);
        QCOMPARE(only.size(), 5);
        QVERIFY(only.contains(QStringLiteral("/p/g/b/mode")));
        QVERIFY(only.contains(QStringLiteral("/p/g/k/horzPosn")));
        QVERIFY(only.filter(QStringLiteral("blockfolders")).size() == 2);
        QVERIFY(only.filter(QStringLiteral("splitcolumn")).size() == 1);

        for (const char* file : {"a.vsz", "a.vszh5"}) {
            const QString path = tmp.filePath(QLatin1String(file));
            saveDocumentFile(doc, path);
            Document back;
            const LoadResult loaded = loadDocumentFile(back, path);
            QVERIFY2(loaded.ok, qPrintable(loaded.error));
            QCOMPARE(datasets(back), before);
            QCOMPARE(feuszOnlyFeatures(back).size(), 5);
            QCOMPARE(CommandInterface(back).Get(QStringLiteral("/p/g/b/mode")).toString(),
                     QStringLiteral("stacked-relative"));
        }
        // as Veusz reads it, without the comments
        const QString veusz =
            documentSaveText(doc, tmp.path(), LinkedData::Linked, Dialect::Veusz);
        QStringList lines = veusz.split(QLatin1Char('\n'));
        lines.removeIf([](const QString& l) { return l.startsWith(QLatin1Char('#')); });
        const QString seen = lines.join(QLatin1Char('\n'));
        for (const char* word : {"folders", "splitcolumn", "relative", "outside", "gone.dat"})
            QVERIFY2(!seen.contains(QLatin1String(word)), word);
        QVERIFY(seen.contains(QLatin1String("Set('mode', 'stacked')")));
        QVERIFY(seen.contains(QLatin1String("Set('horzPosn', 'left')")));
        QVERIFY(seen.contains(QLatin1String("ImportFile('b.dat', 'plain', linked=True)")));
        Document asVeusz;
        QVERIFY(loadCommandScript(asVeusz, seen, tmp.path()).ok);
        QStringList unlinked = before;
        for (QString& d : unlinked)
            if (!d.startsWith(QLatin1String("plain")))
                d.remove(QStringLiteral(" linked"));
        QCOMPARE(datasets(asVeusz), unlinked);
        // Feusz' own format is as before
        const QString feusz = documentSaveText(doc, tmp.path());
        QVERIFY(!feusz.contains(QLatin1String(kFeuszCommentPrefix)));
        QVERIFY(feusz.contains(QLatin1String("Set('mode', 'stacked-relative')")));
    }

    // A document loaded over another has nothing of it left, and a file
    // that is not loaded does not give the document its name
    void loadOverAnother() {
        QTemporaryDir tmp;
        Document doc;
        CommandInterface ci(doc);
        ci.Set(QStringLiteral("/width"), QStringLiteral("5cm"));
        ci.Set(QStringLiteral("/colorTheme"), QStringLiteral("black"));
        ci.Set(QStringLiteral("/StyleSheet/xy/markerSize"), QStringLiteral("9pt"));
        doc.setFileName(QStringLiteral("before.vsz"));

        const auto write = [&](const char* name, const QByteArray& bytes) {
            QFile f(tmp.filePath(QLatin1String(name)));
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
                qFatal("cannot write");
            return tmp.filePath(QLatin1String(name));
        };
        // (not a document: nothing changed)
        QVERIFY(!loadDocumentFile(doc, write("syntax.vsz", "Set('a'\n")).ok);
        QCOMPARE(doc.fileName(), QStringLiteral("before.vsz"));
        QCOMPARE(ci.Get(QStringLiteral("/width")), QVariant(QStringLiteral("5cm")));
        // (a command that fails: the document is empty)
        QVERIFY(!loadDocumentFile(doc, write("bad.vsz", "Set('no', 1)\n")).ok);
        QCOMPARE(doc.fileName(), QString());

        ci.Set(QStringLiteral("/width"), QStringLiteral("5cm"));
        const QString good = write("good.vsz", "Add('page')\n");
        QVERIFY(loadDocumentFile(doc, good).ok);
        QCOMPARE(QFileInfo(doc.fileName()), QFileInfo(good));
        Document fresh;
        QVERIFY(loadDocumentFile(fresh, good).ok);
        QCOMPARE(documentSaveText(doc).section(u'\n', 2), documentSaveText(fresh).section(u'\n', 2));
    }

    // (knowledge.md §3.1) the commands told for what is done make the same
    // document: those of all the self test documents, done one by one
    void operationsAsCommands() {
        int same = 0, partly = 0;
        const QDir dir(QStringLiteral(FEUSZ_TEST_DATA_DIR "/selftests"));
        for (const QString& name : dir.entryList({QStringLiteral("*.vsz")})) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QString text = restoreFeuszStatements(QString::fromUtf8(f.readAll()));
            std::vector<ScriptStatement> statements;
            try {
                statements = parseCommandScript(text);
            } catch (const ScriptSyntaxError&) {
                continue; // (Python: not only commands)
            }
            Document doc;
            QStringList told;
            connect(&doc, &Document::stepRecorded, &doc,
                    [&told](const Operation& op, bool) { told += op.commands(); });
            {
                ScriptRunner runner(doc, ScriptRunner::Live{});
                for (const ScriptStatement& st : statements)
                    if (st.isLiteralCall)
                        try {
                            runner.run(st);
                        } catch (const Error&) {
                            // (a file that is not there, or no Python)
                        }
            }
            Document again;
            ScriptRunner runner(again, ScriptRunner::Live{});
            for (const ScriptStatement& st :
                 parseCommandScript(told.join(QLatin1Char('\n')) + QLatin1Char('\n'))) {
                QVERIFY2(st.isLiteralCall, qPrintable(name + u": " + st.source.left(200)));
                try {
                    runner.run(st);
                } catch (const Error& e) {
                    QFAIL(qPrintable(QStringLiteral("%1: %2: %3")
                                         .arg(name, st.source.left(200), e.message())));
                }
            }
            if (std::any_of(told.begin(), told.end(),
                            [](const QString& l) { return l.startsWith(QLatin1Char('#')); })) {
                ++partly; // (told that it is not all)
                continue;
            }
            const QStringList a = documentSaveText(doc).section(u'\n', 2).split(QLatin1Char('\n'));
            const QStringList b = documentSaveText(again).section(u'\n', 2).split(QLatin1Char('\n'));
            for (qsizetype i = 0; i < std::min(a.size(), b.size()); ++i)
                QVERIFY2(a[i] == b[i], qPrintable(QStringLiteral("%1:%2: %3 / %4")
                                                      .arg(name).arg(i + 1)
                                                      .arg(a[i].left(200), b[i].left(200))));
            QCOMPARE(a.size(), b.size());
            ++same;
        }
        qInfo("%d the same, %d with something that has no command", same, partly);
        QVERIFY(same > 20);
    }

    // (knowledge.md §3.1) ... and what is done in the window alone: the
    // commands make the same change in another document like it
    void windowOperationsAsCommands() {
        QTemporaryDir tmp;
        const auto write = [&](const char* name, const char* text) {
            QFile f(tmp.filePath(QLatin1String(name)));
            if (f.open(QIODevice::WriteOnly))
                f.write(text);
            return f.fileName();
        };
        const QString csv = write("a.csv", "p,q\n1,2\n3,4\n"), dat = write("b.dat", "1 2\n3 4\n");
        const auto start = [&](Document& doc) {
            CommandInterface ci(doc);
            ci.Add(QStringLiteral("page"), {{QStringLiteral("name"), QStringLiteral("page1")}});
            ci.To(QStringLiteral("page1"));
            for (const char* g : {"graph1", "graph2"})
                ci.Add(QStringLiteral("graph"), {{QStringLiteral("name"), QLatin1String(g)}});
            for (const char* g : {"graph1", "graph2"})
                ci.Add(QStringLiteral("xy"), {{QStringLiteral("name"), QStringLiteral("xy1")},
                                              {QStringLiteral("widget"), QLatin1String(g)}});
            ci.SetData(QStringLiteral("t"), QVariantList{1.0, 2.0, 3.0});
            ci.SetData(QStringLiteral("run/v"), QVariantList{1.0, 4.0, 9.0});
            ci.SetDataExpression(QStringLiteral("twice"), QStringLiteral("2*t"), {}, {}, {}, true);
            ci.TagDatasets(QStringLiteral("good"), QStringList{QStringLiteral("t")});
            ci.Set(QStringLiteral("graph1/xy1/xData"), QStringLiteral("t"));
            ci.Set(QStringLiteral("graph1/x/label"), QStringLiteral("time"));
            ci.SetToReference(QStringLiteral("graph1/y/label"), QStringLiteral("../x/label"));
            for (const char* c : {"a", "b", "c"})
                ci.AddCustom(QStringLiteral("constant"), QLatin1String(c), QStringLiteral("1"));
            ci.AddCustom(QStringLiteral("color"), QStringLiteral("b"), QStringLiteral("#ff0000"));
            ci.ImportFile(dat, QStringLiteral("f g"), false, true);
        };
        const auto textOf = [](const Document& d) {
            return documentSaveText(d).section(u'\n', 2); // (not when it was saved)
        };
        // `what` done, and what is told done again: whether it is all told
        const auto same = [&](const char* name, const std::function<void(Document&)>& what,
                              const char* told, bool all = true) {
            Document doc, again;
            start(doc);
            start(again);
            const QString before = textOf(again);
            QStringList commands;
            connect(&doc, &Document::stepRecorded, &doc,
                    [&](const Operation& op, bool) { commands += op.commands(); });
            what(doc);
            const QString text = commands.join(QLatin1Char('\n'));
            QVERIFY2(text.contains(QLatin1String(told)), qPrintable(name + (u": " + text)));
            const bool comments = std::any_of(commands.begin(), commands.end(), [](const auto& c) {
                return c.startsWith(QLatin1Char('#'));
            });
            QVERIFY2(comments != all, qPrintable(name + (u": " + text.left(500))));
            if (!all)
                return;
            const QString made = textOf(doc);
            QVERIFY2(made != before, name);
            ScriptRunner runner(again, ScriptRunner::Live{});
            for (const ScriptStatement& st : parseCommandScript(text + QLatin1Char('\n')))
                try {
                    runner.run(st);
                } catch (const Error& e) {
                    QFAIL(qPrintable(name + (u": " + e.message()) + u'\n' + text.left(500)));
                }
            if (textOf(again) != made)
                QFAIL(qPrintable(name + (u": " + text.left(500)) + u"\n--- made\n" + made +
                                 u"\n--- again\n" + textOf(again)));
            for (const auto& [n, e] : doc.datasets()) // (tags, links)
                QCOMPARE(again.datasets().at(n).link != nullptr, e.link != nullptr);
        };
        const auto column = [](int n) {
            Column c;
            for (int i = 0; i < n; ++i)
                c.push_back(i / 3.0);
            return std::make_shared<Dataset1D>(c);
        };
        const auto apply = [](auto make) {
            return [make](Document& d) { d.applyOperation(make()); };
        };
        const auto set = [&](const char* name, std::shared_ptr<const Dataset> ds, QStringList tags) {
            return apply([=] {
                return std::make_unique<OperationDatasetsSet>(
                    OperationDatasetsSet::Datasets{{QLatin1String(name), ds}},
                    QStringLiteral("set dataset"), tags);
            });
        };

        same("default", apply([] {
                 return OperationSettingSet::reset(QStringLiteral("/page1/graph1/x/label"));
             }), "SetToDefault('/page1/graph1/x/label')");
        same("default of a link", apply([] {
                 return OperationSettingSet::reset(QStringLiteral("/page1/graph1/y/label"));
             }), "SetToDefault('/page1/graph1/y/label')");
        for (int n : {1, 99, 100, 101, 10000})
            same("values", set("new", column(n), {}), "ImportString('new(numeric)'");
        same("no values", set("new", column(0), {}), "SetData('new', [])");
        same("too many values", set("new", column(10001), {}), "# set dataset: new", false);
        same("same name", set("t", column(5), {}), "ImportString('t(numeric)'");
        same("tags", set("new", column(5), {QStringLiteral("x"), QStringLiteral("y")}),
             "TagDatasets('y', ['new'])");
        same("text", set("new", std::make_shared<DatasetText>(QStringList{QStringLiteral("# a"),
                                                                        QStringLiteral("'''\n")}), {}),
             "SetDataText('new'");
        same("deleted", apply([] {
                 return std::make_unique<OperationDatasetsSet>(OperationDatasetsSet::Datasets{
                     {QStringLiteral("t"), nullptr}, {QStringLiteral("run/v"), nullptr}});
             }), "RemoveDatasets(['run/v', 't'])");
        same("untagged", apply([] {
                 return std::make_unique<OperationDataUntag>(QStringLiteral("good"),
                                                             QStringList{QStringLiteral("t")});
             }), "UntagDatasets('good', ['t'])");
        for (const char* n : {"f", "twice"})
            same("unlinked", apply([n] {
                     return std::make_unique<OperationDatasetUnlink>(QLatin1String(n));
                 }), "UnlinkDatasets([");
        same("edited", apply([&] {
                 return std::make_unique<OperationDatasetEdit>(QStringLiteral("t"), column(4),
                                                               QStringLiteral("edit"));
             }), "TagDatasets('good', ['t'])");
        for (bool references : {true, false})
            same("renamed", [=](Document& d) {
                d.applyOperation(datasetRenameOperation(d, QStringLiteral("t"),
                                                        QStringLiteral("time"), references));
            }, "RenameDataset('t', 'time'");
        same("moved to a folder", [](Document& d) {
            applyRenames(d, moveRenames(d, {QStringLiteral("t"), QStringLiteral("f")},
                                        QStringLiteral("run")),
                         true, QStringLiteral("move"));
        }, "RenameDataset('t', 'run/t')");
        same("definition renamed", [](Document& d) {
            renamePart(d, QStringLiteral("a"), QStringLiteral("other"));
        }, "RenamePart('a', 'other')");
        same("widget moved", apply([] {
                 return std::make_unique<OperationWidgetMove>(
                     QStringLiteral("/page1/graph1/xy1"), QStringLiteral("/page1/graph2"), 0,
                     QStringLiteral("xy2"));
             }), "newname='xy2'");
        same("imported, not linked", [&](Document& d) {
            CommandInterface ci(d);
            ci.ImportFileCSV(csv, {});
        }, "ImportFileCSV(");
        same("text imported, not linked", [&](Document& d) {
            CommandInterface ci(d);
            ci.ImportFile(dat, QStringLiteral("h i"));
        }, "ImportFile(");
        write("b.dat", "5 6\n7 8\n9 9\n");
        {
            // (read again: the other one as it was is not to be had here)
            Document d;
            start(d);
            QStringList commands;
            connect(&d, &Document::stepRecorded, &d,
                    [&](const Operation& op, bool) { commands += op.commands(); });
            reloadLinkedDatasets(d);
            QCOMPARE(commands, QStringList{QStringLiteral("ReloadData()")});
        }

        // the lists of customs as their dialog leaves them
        const auto customs = [&](const CustomList& list) {
            return apply([list] {
                return std::make_unique<OperationCustomsSet>(CustomKind::Definition, list);
            });
        };
        const auto def = [](const char* n, const char* v) {
            return std::pair<QString, QVariant>(QLatin1String(n), QString::fromLatin1(v));
        };
        const auto a = def("a", "1"), b = def("b", "1"), c = def("c", "1");
        same("custom added", customs({a, b, c, def("f(x)", "x+a")}), "AddCustom('definition', 'f(x)'");
        same("custom changed", customs({a, def("b", "2"), c}), "mode='replace'");
        same("custom removed", customs({a, c}), "RemoveCustom('b', 'definition')");
        same("customs in another order", customs({c, a, b}), "AddCustom('definition', 'c'");
        same("customs with two of a name", customs({a, b, c, def("a", "3")}), "AddCustom(");
        same("all at once", customs({def("z", "0"), c, def("a", "5")}), "RemoveCustom('b'");
        same("no customs", customs({}), "RemoveCustom('a'");
    }
};

QTEST_GUILESS_MAIN(TestVszIO)
#include "test_vszio.moc"
