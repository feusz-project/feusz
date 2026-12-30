// SPDX-License-Identifier: GPL-3.0-or-later
// Feusz from the command line (Veusz veusz_main.py): --export and its
// options, --unsafe-mode, the options Feusz does not have, and files the
// system asks to open.
#include "batch.h"
#include "core/document.h"
#include "core/pyrepr.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"
#include "core/preferences.h"
#include "fileopen.h"
#include "mainwindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QImage>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScopeGuard>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using feusz::app::BatchExport;
using feusz::app::exportDocument;
using feusz::app::MainWindow;
using feusz::app::parseExportOptions;

namespace {

const QString kSin = QStringLiteral(FEUSZ_GOLDEN_DIR "/sin.vsz");
// a Python program (Veusz' example)
const QString kMandelbrot = QStringLiteral(FEUSZ_GOLDEN_DIR "/mandelbrot.vsz");

QString writeFile(const QTemporaryDir& dir, const QString& name, const QByteArray& text) {
    const QString path = dir.filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size())
        return {};
    return path;
}

QString feuszExecutable() { return QStringLiteral(FEUSZ_EXECUTABLE); }

} // namespace

class TestBatch : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        feusz::Preferences::instance().resetAll();
    }

    // Veusz export(): the options are Export()'s keyword arguments
    void strictMissingSeries() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString source = writeFile(dir, QStringLiteral("missing.fsz"),
            "Add('page')\nTo('page1')\nAdd('graph')\nTo('graph1')\n"
            "SetData('x', [1,2])\nAdd('xy', xData='x', yData='missing')\n");
        const QString target = dir.filePath(QStringLiteral("missing.svg"));
        QString error;
        const auto options = parseExportOptions({QStringLiteral("strict=True")}, error);
        QVERIFY2(options, qPrintable(error));
        const auto problem = exportDocument(source, target, *options, false);
        QVERIFY2(problem.contains(QStringLiteral("xy1")) && problem.contains(QStringLiteral("missing")),
                 qPrintable(problem));
        QVERIFY(!QFileInfo::exists(target));
    }

    void options() {
        QString error;
        auto o = parseExportOptions({}, error);
        QVERIFY(o);
        QCOMPARE(o->pages, std::vector<int>{0});
        QCOMPARE(o->dpi, 100.0);
        QVERIFY(o->antialias);
        QCOMPARE(o->quality, 85);
        QCOMPARE(o->backcolor, QStringLiteral("#ffffff00"));

        o = parseExportOptions({QStringLiteral("dpi=300"), QStringLiteral("page=[0, 2]"),
                                QStringLiteral("antialias=False"), QStringLiteral("quality=50"),
                                QStringLiteral("backcolor='white'")},
                               error);
        QVERIFY2(o, qPrintable(error));
        QCOMPARE(o->dpi, 300.0);
        QCOMPARE(o->pages, (std::vector<int>{0, 2}));
        QVERIFY(!o->antialias);
        QCOMPARE(o->quality, 50);
        QCOMPARE(o->backcolor, QStringLiteral("white"));
        // one page, a tuple, several in one option, and what Feusz takes
        // without effect
        o = parseExportOptions({QStringLiteral("page=1, dpi=72.5"),
                                QStringLiteral("pdfdpi=300, svgdpi=90, svgtextastext=True"),
                                QStringLiteral("color=True")},
                               error);
        QVERIFY2(o, qPrintable(error));
        QCOMPARE(o->pages, std::vector<int>{1});
        QCOMPARE(o->dpi, 72.5);
        o = parseExportOptions({QStringLiteral("page=(1, 0)")}, error);
        QVERIFY2(o, qPrintable(error));
        QCOMPARE(o->pages, (std::vector<int>{1, 0}));
        // values without names, in Export()'s order (color, page, dpi)
        o = parseExportOptions({QStringLiteral("True, [1], 200")}, error);
        QVERIFY2(o, qPrintable(error));
        QCOMPARE(o->pages, std::vector<int>{1});
        QCOMPARE(o->dpi, 200.0);

        // refused, never run as Python
        const QStringList bad = {
            QStringLiteral("page=4294967296"), QStringLiteral("page=[0, -4294967296]"),
            QStringLiteral("dpi=100*3"),    QStringLiteral("__import__('os')"),
            QStringLiteral("size=3"),       QStringLiteral("color=False"),
            QStringLiteral("dpi='high'"),   QStringLiteral("dpi=0"),      QStringLiteral("dpi=1e999"),
            QStringLiteral("quality=101"),  QStringLiteral("quality=8.5"),
            QStringLiteral("page='1'"),     QStringLiteral("page=[0, 1.5]"),
            QStringLiteral("backcolor=1"),  QStringLiteral("antialias='no'"),
            QStringLiteral("dpi=1, dpi=2"), QStringLiteral("dpi=1, True"),
            QStringLiteral("dpi=("),        QStringLiteral("1, 2, 3, 4, 5, 6, 7, 8, 9, 10")};
        for (const QString& b : bad) {
            error.clear();
            QVERIFY2(!parseExportOptions({b}, error), qPrintable(b));
            QVERIFY2(!error.isEmpty(), qPrintable(b));
        }
        parseExportOptions({QStringLiteral("color=False")}, error);
        QVERIFY(error.contains(QStringLiteral("grey scale")));
    }

    void exportFormats() {
        QTemporaryDir dir;
        // a bitmap at the resolution asked for (sin.vsz's page is 15cm
        // wide)
        BatchExport how;
        how.dpi = 72;
        const QString png = dir.filePath(QStringLiteral("sin.png"));
        QCOMPARE(exportDocument(kSin, png, how, false), QString());
        const QImage image(png);
        QVERIFY(!image.isNull());
        QVERIFY(qAbs(image.width() - qRound(15 / 2.54 * 72)) <= 1);
        how.dpi = 144;
        QCOMPARE(exportDocument(kSin, png, how, false), QString());
        QVERIFY(qAbs(QImage(png).width() - qRound(15 / 2.54 * 144)) <= 1);

        const QString svg = dir.filePath(QStringLiteral("sin.svg"));
        QCOMPARE(exportDocument(kSin, svg, {}, false), QString());
        QFile f(svg);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("<svg"));

        // several pages: one PDF; other formats take one page
        const QString two = writeFile(dir, QStringLiteral("two.vsz"),
                                      "Add('page', name='a')\nAdd('page', name='b')\n");
        QVERIFY(!two.isEmpty());
        how = {};
        how.pages = {0, 1};
        const QString pdf = dir.filePath(QStringLiteral("two.pdf"));
        QCOMPARE(exportDocument(two, pdf, how, false), QString());
        QFile p(pdf);
        QVERIFY(p.open(QIODevice::ReadOnly));
        const QByteArray data = p.readAll();
        QCOMPARE(data.count("/Type /Page") - data.count("/Type /Pages"), qsizetype(2));
        QVERIFY(
            !exportDocument(two, dir.filePath(QStringLiteral("two.png")), how, false).isEmpty());
        const auto literal = dir.filePath(QStringLiteral("two-%PAGE%.png"));
        how.pages = {1};
        QCOMPARE(exportDocument(two, literal, how, false), QString());
        QVERIFY(!QImage(literal).isNull());
        // a page it does not have
        how.pages = {2};
        QVERIFY(exportDocument(two, pdf, how, false).contains(QStringLiteral("no page 2")));
        // not a colour
        how = {};
        how.backcolor = QStringLiteral("no such colour");
        QVERIFY(exportDocument(kSin, png, how, false).contains(QStringLiteral("not a colour")));
        // no document
        QVERIFY(exportDocument(dir.filePath(QStringLiteral("none.vsz")), png, {}, false)
                    .startsWith(QStringLiteral("Could not open")));
    }

    // (data_structure.md §5.7) the data are read from their files, and none is
    // drawn without them
    void linkedData() {
        QTemporaryDir dir;
        const auto write = [&](const char* values) {
            QFile f(dir.filePath(QStringLiteral("d.csv")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(values);
        };
        write("x,y\n1,1\n2,2\n");
        const QString file = dir.filePath(QStringLiteral("a.fsz"));
        {
            feusz::Document doc;
            const auto r = feusz::loadCommandScript(
                doc, QStringLiteral("AddImportPath(%1)\nImportFileCSV('d.csv', linked=True)\n"
                                    "Add('page', name='p')\nTo('p')\nAdd('graph', name='g')\nTo('g')\n"
                                    "Add('xy', xData='x', yData='y')\n")
                         .arg(feusz::pyRepr(dir.path())));
            QVERIFY2(r.ok, qPrintable(r.error));
            feusz::saveDocumentFile(doc, file);
        }
        const auto drawn = [&](const QString& document) {
            const BatchExport how;
            const QString png = dir.filePath(QStringLiteral("a.png"));
            QFile::remove(png);
            const QString error = exportDocument(document, png, how, false);
            if (!error.isEmpty())
                qWarning("%s", qPrintable(error));
            return QImage(png).convertToFormat(QImage::Format_ARGB32);
        };
        const QImage before = drawn(file);
        QVERIFY(!before.isNull());
        const QString copy = dir.filePath(QStringLiteral("copy.fsz"));
        {
            feusz::Document doc;
            QVERIFY(feusz::loadDocumentFile(doc, file).ok);
            feusz::saveDocumentFile(doc, copy, feusz::SaveFormat::ByName,
                                    feusz::LinkedData::Embedded);
        }
        write("x,y\n1,5\n2,2\n");
        const QImage now = drawn(file);
        QVERIFY(!now.isNull() && now != before);
        // what is missing ends it
        const BatchExport how;
        const QString png = dir.filePath(QStringLiteral("b.png"));
        write("x,z\n1,5\n2,2\n");
        QVERIFY(exportDocument(file, png, how, false).contains(QStringLiteral("Missing: y")));
        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("d.csv"))));
        QVERIFY(exportDocument(file, png, how, false).contains(QStringLiteral("d.csv' is not there. Missing: x, y")));
        QVERIFY(!QFile::exists(png));
        // a copy with its data needs none
        QCOMPARE(drawn(copy), before);
    }

    // (project_plan.md D36) a Python program runs, as in Veusz; with "Trust documents
    // in all locations" off only in unsafe mode or from a trusted folder
    void pythonDocuments() {
        auto& prefs = feusz::Preferences::instance();
        const auto restoreTrust = qScopeGuard([&] {
            prefs.reset(QStringLiteral("trust_all_locations"));
        });
        QTemporaryDir dir;
        const QString png = dir.filePath(QStringLiteral("m.png"));
#ifdef FEUSZ_WITH_PYTHON
        prefs.reset(QStringLiteral("trust_all_locations"));
        QCOMPARE(exportDocument(kMandelbrot, png, {}, false), QString());
        QVERIFY(QFile::remove(png));
#endif
        prefs.setValue(QStringLiteral("trust_all_locations"), false);
        const QString refused = exportDocument(kMandelbrot, png, {}, false);
        QVERIFY(refused.contains(QStringLiteral("Python")));
        QVERIFY(!QFile::exists(png));
#ifdef FEUSZ_WITH_PYTHON
        QCOMPARE(exportDocument(kMandelbrot, png, {}, true), QString());
        QVERIFY(!QImage(png).isNull());
#endif
    }

    // --unsafe-mode in the window: documents are trusted, their Python run
    // without asking
    void unsafeModeWindow() {
        auto& prefs = feusz::Preferences::instance();
        const auto restoreTrust = qScopeGuard([&] {
            prefs.reset(QStringLiteral("trust_all_locations"));
        });
        prefs.setValue(QStringLiteral("trust_all_locations"), false);
        MainWindow w;
        QVERIFY(!w.openFile(kMandelbrot, false));
        QVERIFY(w.openFile(kSin, false));
        QVERIFY(!w.document()->isTrusted());
        MainWindow::setUnsafeMode(true);
        QVERIFY(w.openFile(kSin, false));
        QVERIFY(w.document()->isTrusted());
#ifdef FEUSZ_WITH_PYTHON
        QVERIFY(w.openFile(kMandelbrot, false));
        QVERIFY(w.document()->isTrusted());
#endif
        MainWindow::setUnsafeMode(false);
        QVERIFY(!w.openFile(kMandelbrot, false));
    }

    // feusz --export: no window, an exit code
    void commandLine() {
        QTemporaryDir dir;
        const auto run = [](const QStringList& args, QByteArray* err = nullptr) {
            QProcess feusz;
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("FEUSZ_TEST_MODE"), QStringLiteral("1"));
            feusz.setProcessEnvironment(env);
            feusz.start(feuszExecutable(), args);
            if (!feusz.waitForFinished(60000)) {
                feusz.kill();
                feusz.waitForFinished();
                return -1;
            }
            if (err)
                *err = feusz.readAllStandardError();
            return feusz.exitStatus() == QProcess::NormalExit ? feusz.exitCode() : -2;
        };
        const QString png = dir.filePath(QStringLiteral("a.png"));
        const QString svg = dir.filePath(QStringLiteral("b.svg"));
        QByteArray err;
        QCOMPARE(run({QStringLiteral("--export"), png, QStringLiteral("--export"), svg,
                      QStringLiteral("--export-option"), QStringLiteral("dpi=50"), kSin, kSin},
                     &err),
                 0);
        QVERIFY2(err.isEmpty(), err.constData());
        QVERIFY(qAbs(QImage(png).width() - qRound(15 / 2.54 * 50)) <= 1);
        QVERIFY(QFile::exists(svg));
        // as many files as documents
        QCOMPARE(run({QStringLiteral("--export"), png, kSin, kSin}, &err), 2);
        QVERIFY(err.contains("same number"));
        // a bad option, a failed export
        QCOMPARE(run({QStringLiteral("--export"), png, QStringLiteral("--export-option"),
                      QStringLiteral("size=1"), kSin},
                     &err),
                 2);
        QVERIFY(err.contains("Unknown export option size"));
        {
            const QString name = QCoreApplication::applicationName();
            const QString organization = QCoreApplication::organizationName();
            QCoreApplication::setApplicationName(QStringLiteral("Feusz"));
            QCoreApplication::setOrganizationName(QStringLiteral("Feusz"));
            const QString prefsFile =
                QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                    .filePath(QStringLiteral("preferences.json"));
            QCoreApplication::setApplicationName(name);
            QCoreApplication::setOrganizationName(organization);
            const auto restoreTrust = qScopeGuard([&] {
                feusz::Preferences(prefsFile).reset(QStringLiteral("trust_all_locations"));
            });
            feusz::Preferences(prefsFile).setValue(QStringLiteral("trust_all_locations"), false);
            QCOMPARE(run({QStringLiteral("--export"), png, kMandelbrot}, &err), 1);
            QVERIFY(err.contains("--unsafe-mode"));
        }
        // Veusz options Feusz does not have
        QCOMPARE(run({QStringLiteral("--listen")}, &err), 2);
        QVERIFY(err.contains("feusz.embed"));
        // a plugin is not loaded, which is said; the export goes on
        QCOMPARE(run({QStringLiteral("--veusz-plugin"), QStringLiteral("p.py"),
                      QStringLiteral("--export"), png, kSin},
                     &err),
                 0);
        QVERIFY(err.contains("plugin p.py"));
    }

    // Veusz VeuszApp.event(): a file the system asks to open goes into a
    // window without a document of its own, else into a new one
    void fileOpenEvents() {
        feusz::app::FileOpenHandler handler;
        qApp->installEventFilter(&handler);
        MainWindow w;
        w.show();
        QVERIFY(w.isBlank());
        QFileOpenEvent first(kSin);
        QApplication::sendEvent(qApp, &first);
        QCOMPARE(QFileInfo(w.fileName()), QFileInfo(kSin));
        QVERIFY(!w.isBlank());
        const auto windows = [] {
            QList<MainWindow*> out;
            for (QWidget* t : QApplication::topLevelWidgets())
                if (auto* m = qobject_cast<MainWindow*>(t))
                    out << m;
            return out;
        };
        QCOMPARE(windows().size(), 1);
        // (Feusz, Veusz #838) the same file again: its window
        QFileOpenEvent again(kSin);
        QApplication::sendEvent(qApp, &again);
        QCOMPARE(windows().size(), 1);
        const QString another = QStringLiteral(FEUSZ_GOLDEN_DIR "/coloredpoints.vsz");
        QFileOpenEvent second(another);
        QApplication::sendEvent(qApp, &second);
        const QList<MainWindow*> now = windows();
        QCOMPARE(now.size(), 2);
        MainWindow* other = now.front() == &w ? now.back() : now.front();
        QCOMPARE(QFileInfo(other->fileName()), QFileInfo(another));
        QVERIFY(other->testAttribute(Qt::WA_DeleteOnClose));
        delete other;
        qApp->removeEventFilter(&handler);
    }

    // Veusz openMainWindow(): several documents, each in a window
    void severalDocuments() {
        QProcess feusz;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("FEUSZ_TEST_MODE"), QStringLiteral("1"));
        feusz.setProcessEnvironment(env);
        feusz.start(feuszExecutable(), {kSin, kSin});
        QVERIFY2(feusz.waitForStarted(), qPrintable(feusz.errorString()));
        QTest::qWait(3000);
        const bool running = feusz.state() == QProcess::Running;
        const QByteArray error = feusz.readAllStandardError();
        if (running) {
            feusz.kill();
            feusz.waitForFinished();
        }
        QVERIFY2(running, error.constData());
    }

    // (dev_log/knowledge.md) plugins of the user's in the program itself: a
    // faulty one, also one that ends the program, never keeps it from starting
    void plugins() {
        QTemporaryDir dir;
        const auto plugin = [&](const QString& name, const QByteArray& body) {
            return writeFile(dir, name + QStringLiteral(".py"),
                             "# /// script\n# [tool.feusz]\n# id = \"test." + name.toUtf8() +
                                 "\"\n# version = \"1\"\n# api = 1\n# ///\n"
                                 "import os\nimport feusz.plugin as fp\n"
                                 "@fp.reader('T')\ndef read(file):\n    " +
                                 body + "\n");
        };
        const auto document = [&](const QString& name, const QByteArray& plugin,
                                  const QByteArray& reader = "'version': '1'") {
            return writeFile(dir, name + QStringLiteral(".fsz"),
                             "document = {'format': 1}\ndata = Folder(source=File('plugin', 'a.foo', "
                                 "{'plugin': 'test." +
                                 plugin + ":read'}, reader={" + reader +
                                 "}), items={'x': Column(origin='x')})\n"
                                 "figure = Widget('document', {}, items={'p': Widget('page', {})})\n");
        };
        writeFile(dir, QStringLiteral("a.foo"), "1\n");
        const QString good = plugin(QStringLiteral("good"), "return {'x': [3.0, 4.0]}");
        const QString crash = plugin(QStringLiteral("crash"), "os._exit(77)");
        const QString broken = writeFile(dir, QStringLiteral("broken.py"), "def (");
        const QString goodDoc = document(QStringLiteral("good"), "good");
        const QString crashDoc = document(QStringLiteral("crash"), "crash");

        // Feusz' own preferences (this test has others)
        const QString name = QCoreApplication::applicationName();
        const QString organization = QCoreApplication::organizationName();
        QCoreApplication::setApplicationName(QStringLiteral("Feusz"));
        QCoreApplication::setOrganizationName(QStringLiteral("Feusz"));
        const QString file =
            QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation))
                .filePath(QStringLiteral("preferences.json"));
        QCoreApplication::setApplicationName(name);
        QCoreApplication::setOrganizationName(organization);
        const QString key = QStringLiteral("plugins_enabled");
        const auto enable = [&](const QStringList& files) {
            feusz::Preferences(file).setValue(key, files);
        };
        const auto restore = qScopeGuard([&] { feusz::Preferences(file).reset(key); });

        QByteArray err;
        const auto start = [&](QProcess& feusz, const QStringList& args) {
            auto env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("FEUSZ_TEST_MODE"), QStringLiteral("1"));
            feusz.setProcessEnvironment(env);
            feusz.start(feuszExecutable(), args);
        };
        const auto run = [&](const QString& doc, QStringList args) {
            QProcess feusz;
            args << QStringLiteral("--export") << dir.filePath(QStringLiteral("a.svg")) << doc;
            start(feusz, args);
            if (!feusz.waitForFinished(60000)) {
                feusz.kill();
                feusz.waitForFinished();
                return -1;
            }
            err = feusz.readAllStandardError();
            return feusz.exitStatus() == QProcess::NormalExit ? feusz.exitCode() : -2;
        };
        const QString unsafe = QStringLiteral("--unsafe-mode");
        const QString use = QStringLiteral("--use-plugin");

        enable({});
        QCOMPARE(run(goodDoc, {unsafe, use, good}), 0);
        QVERIFY2(err.isEmpty(), err.constData());
        // (warnings are told on every system, also by a windowed program)
        const QString changedDoc =
            document(QStringLiteral("changed"), "good", "'version': '1', 'sha256': '00'");
        QCOMPARE(run(changedDoc, {unsafe, use, good}), 0);
        QVERIFY2(err.contains("has changed since"), err.constData());
        QCOMPARE(run(goodDoc, {unsafe}), 1);
        QVERIFY2(err.contains("not available"), err.constData());
        // not for a document that is not trusted
        {
            const auto restoreTrust = qScopeGuard([&] {
                feusz::Preferences(file).reset(QStringLiteral("trust_all_locations"));
            });
            feusz::Preferences(file).setValue(QStringLiteral("trust_all_locations"), false);
            QCOMPARE(run(goodDoc, {use, good}), 1);
            QVERIFY2(err.contains("not trusted"), err.constData());
        }

        // switched on, beside faulty ones
        enable({broken, dir.filePath(QStringLiteral("missing.py")), good});
        QCOMPARE(run(goodDoc, {unsafe}), 0);
        QVERIFY2(err.isEmpty(), err.constData());
        QCOMPARE(run(goodDoc, {unsafe, QStringLiteral("--no-plugins")}), 1);
        QCOMPARE(run(goodDoc, {unsafe, use, broken}), 0);
        QVERIFY2(err.contains("broken.py"), err.constData());

        // one that ends Feusz does so once
        enable({crash, good});
        QCOMPARE(run(crashDoc, {unsafe}), 77);
        QCOMPARE(run(crashDoc, {unsafe}), 1);
        QVERIFY2(err.contains("ended while the plugin") && err.contains("switched off now"),
                 err.constData());
        QCOMPARE(feusz::Preferences(file).value(key).toStringList(), QStringList{good});
        QCOMPARE(run(goodDoc, {unsafe}), 0);
        QVERIFY2(err.isEmpty(), err.constData());

        // the window: ended by it when opening the document, then there
        enable({broken, crash});
        QProcess first;
        start(first, {unsafe, crashDoc});
        if (!first.waitForFinished(30000)) {
            first.kill();
            first.waitForFinished();
        }
        QCOMPARE(first.exitCode(), 77);
        QProcess second;
        start(second, {unsafe, crashDoc});
        QVERIFY(second.waitForStarted());
        QTest::qWait(3000);
        const bool running = second.state() == QProcess::Running;
        second.kill();
        second.waitForFinished();
        QVERIFY(running);
        QCOMPARE(feusz::Preferences(file).value(key).toStringList(), QStringList{broken});
    }
};

QTEST_MAIN(TestBatch)
#include "test_batch.moc"
