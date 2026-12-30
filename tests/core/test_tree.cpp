// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §9) The data of a document as one tree, on
// a small document: two runs that share a calibration, sampled unequally, with
// a fit, drawn in two panels.
#include "core/analysis.h"
#include "core/commandinterface.h"
#include "core/datafolder.h"
#include "core/dataset.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/fszreader.h"
#include "core/fszwriter.h"
#include "core/importunits.h"
#include "core/expression.h"
#include "core/operations.h"
#include "core/reload.h"
#include "core/rowaxis.h"
#include "core/rules.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"
#include "core/widget.h"
#include "python/runtime.h"

#include <QtTest>

using namespace feusz;

namespace {

QString q(const char* s) { return QString::fromUtf8(s); }

// Both runs have the same names in them
void makeRun(CommandInterface& ci, const QString& run, int n, double slope) {
    QVariantList time, raw, bath;
    for (int i = 0; i < n; ++i) {
        time << i;
        raw << slope * i;
        if (i % 2 == 0)
            bath << 300 + i;
    }
    ci.SetData(run + q("/time"), time);
    ci.SetData(run + q("/raw"), raw, QVariantList(n, 0.5));
    ci.SetData(run + q("/bath"), bath);
    ci.SetVariable(run + q("/R"), slope);
    // (its own and the shared, as typed in the folder)
    ci.SetDataExpression(run + q("/x"), q("raw*k"), {}, {}, {}, true);
    ci.SetVariable(run + q("/kr"), q("k*R"));
}

struct Fixture {
    Document doc;
    CommandInterface ci{doc};
    Fixture() {
        doc.setTrusted(true);
        ci.SetVariable(q("calibration/offset"), 0.5);
        ci.SetVariable(q("R"), 1000); // (not that of the runs)
        ci.SetVariable(q("k"), 2);
        makeRun(ci, q("run1"), 6, 1);
        makeRun(ci, q("run2"), 4, 3);
        ci.SetDataAttributes(q("run1/time"), q("Time"), q("s"), {});
        ci.SetDataAttributes(q("run1/raw"), q("Signal"), q("mV"), q("time"));
        ci.SetDataAttributes(q("run1/R"), {}, q("Ω"), {});
        ci.Add(q("page"), {{q("name"), q("p")}});
        ci.To(q("/p"));
        ci.Add(q("grid"), {{q("name"), q("two")}});
        for (const char* run : {"run1", "run2"}) {
            ci.To(q("/p/two"));
            ci.Add(q("graph"), {{q("name"), q(run)}});
            ci.To(q(run));
            ci.Set(q("dataScope"), q("/") + q(run));
            ci.Add(q("xy"), {{q("name"), q("a")}, {q("xData"), q("time")}, {q("yData"), q("x/k")}});
            ci.Add(q("label"), {{q("name"), q("l")}, {q("label"), q("%{{ R }}% %{{ k }}%")}});
        }
        ci.To(q("/"));
    }
    QString text(const char* path) const {
        return doc.resolveSetting(nullptr, q(path))->value().toString();
    }
    QString label(const char* path) const {
        const Setting* s = doc.resolveSetting(nullptr, q(path));
        const SettingWidgetScope scope(s);
        QString out;
        for (const QString& part : s->value().toString().split(q("%{{")))
            if (const qsizetype end = part.indexOf(q("}}%")); end >= 0)
                out += (out.isEmpty() ? QString() : q("|")) +
                       expressionEvaluator()->evaluateText(doc, part.left(end).trimmed());
        return out;
    }
    Column values(const char* name) const {
        const auto ds = std::dynamic_pointer_cast<const Dataset1D>(doc.evaluated(q(name)));
        return ds ? ds->data() : Column{};
    }
    QString expr(const char* name) const {
        const auto ds = doc.dataset(q(name));
        const auto* e = dynamic_cast<const DatasetExpression*>(ds.get());
        return e ? datasetExpressions(*e).value(0) : QString();
    }
    QStringList names(const char* folder = "") const {
        QStringList out;
        for (const DataNode& n : dataChildren(doc, q(folder)))
            out << n.path + (n.isFolder() ? q("/") : QString());
        return out;
    }
    QString saved() const { return documentSaveText(doc).section(QLatin1Char('\n'), 3); }
};

} // namespace

class TestTree : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QString error;
        QVERIFY2(python::initialize(&error), qPrintable(error));
        python::installExpressionEvaluator();
    }

    // In the order things were made, and as the user puts them
    void order() {
        Fixture f;
        QCOMPARE(f.names(), (QStringList{q("calibration/"), q("R"), q("k"), q("run1/"), q("run2/")}));
        const QStringList run{q("run1/time"), q("run1/raw"), q("run1/bath"), q("run1/R"),
                              q("run1/x"), q("run1/kr")};
        QCOMPARE(f.names("run1"), run);
        f.ci.OrderData(q("run2"), q("run1"));
        QCOMPARE(f.names(), (QStringList{q("calibration/"), q("R"), q("k"), q("run2/"), q("run1/")}));
        f.ci.OrderData(q("run1/kr"), q("run1/time"));
        QCOMPARE(f.names("run1").first(), q("run1/kr"));
        f.doc.undo();
        QCOMPARE(f.names("run1"), run);
        f.doc.undo();
        QCOMPARE(f.names().value(3), q("run1/"));
        f.doc.redo();
        QCOMPARE(f.names().value(3), q("run2/"));
        // a value set again stays where it is; one deleted comes back there
        f.ci.SetVariable(q("run1/R"), 5);
        QCOMPARE(f.names("run1"), run);
        f.ci.RemoveData({q("run1/raw")});
        QVERIFY(!f.names("run1").contains(q("run1/raw")));
        QVERIFY(f.doc.dataAttributes(q("run1/raw")).isEmpty());
        f.doc.undo();
        QCOMPARE(f.names("run1"), run);
        QCOMPARE(f.doc.dataAttributes(q("run1/raw")).unit, q("mV"));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.OrderData(q("run1/x"), q("run2/x")));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.OrderData(q("no"), QString()));
    }

    // Folders without anything in them stay until they are deleted
    void emptyFolders() {
        Fixture f;
        f.ci.AddFolder(q("notes/today"));
        QCOMPARE(f.names().last(), q("notes/"));
        QCOMPARE(f.names("notes"), QStringList{q("notes/today/")});
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.AddFolder(q("notes")));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.AddFolder(q("k")));
        f.ci.MoveData({{q("notes"), q("run1/notes")}});
        QCOMPARE(f.names("run1").last(), q("run1/notes/"));
        Fixture g;
        QVERIFY(loadCommandScript(g.doc, documentSaveText(f.doc)).ok);
        QVERIFY(isDataFolder(g.doc, q("run1/notes/today")));
        f.ci.RemoveData({q("run1/notes")});
        QVERIFY(!isDataFolder(f.doc, q("run1/notes")));
        f.doc.undo();
        f.doc.undo();
        f.doc.undo();
        QVERIFY(!isDataFolder(f.doc, q("notes")));
    }

    // Names in a folder are those in it; what is typed for one around it is
    // written as the path to it
    void references() {
        Fixture f;
        QCOMPARE(f.expr("run1/x"), q("raw*`/k`"));
        QCOMPARE(f.doc.variable(q("run1/kr"))->value, q("`/k`*R"));
        QCOMPARE(f.text("/p/two/run2/a/yData"), q("x/`/k`"));
        QCOMPARE(f.doc.variableValue(q("run1/kr"))->number, 2.);
        QCOMPARE(f.doc.variableValue(q("run2/kr"))->number, 6.);
        QCOMPARE(f.values("run2/x"), (Column{0, 6, 12, 18}));
        QCOMPARE(f.label("/p/two/run1/l/label"), q("1|2"));
        QCOMPARE(f.label("/p/two/run2/l/label"), q("3|2"));

        // one that is gone is missing, though the top has one of that name
        f.ci.RemoveData({q("run1/R")});
        QVERIFY(!f.doc.variableValue(q("run1/kr"))->ok);
        QVERIFY(f.label("/p/two/run1/l/label").contains(q("not defined")));
        f.doc.undo();
        QCOMPARE(f.doc.variableValue(q("run1/kr"))->number, 2.);

        // the scope of a graph changed: its inputs together, the calibration stays
        f.ci.Set(q("/p/two/run1/dataScope"), q("/run2"));
        QCOMPARE(f.text("/p/two/run1/a/yData"), q("x/`/k`"));
        QCOMPARE(f.label("/p/two/run1/l/label"), q("3|2"));
        f.doc.undo();
        QCOMPARE(f.label("/p/two/run1/l/label"), q("1|2"));
    }

    // "x.unit", "x.quantity" and "x.error" (F9)
    void attributes() {
        Fixture f;
        f.ci.To(q("/p"));
        f.ci.Add(q("label"), {{q("name"), q("top")}});
        const auto shown = [&](const char* text) {
            f.ci.Set(q("/p/top/label"), q(text));
            return f.label("/p/top/label");
        };
        QCOMPARE(shown("%{{ run1.time.quantity }}% %{{ run1.time.unit }}%"), q("Time|s"));
        QCOMPARE(shown("%{{ run1.R.unit }}% %{{ `run1/raw`.unit }}%"), q("Ω|mV"));
        QCOMPARE(shown("%{{ run2.time.unit }}%"), QString());
        f.ci.SetVariable(q("m"), 3, 0.25);
        QCOMPARE(shown("%{{ m.error }}% %{{ m.error*2 }}%"), q("0.25|0.5"));
        f.ci.SetDataExpression(q("e"), q("run1.raw.error*2"), {}, {}, {}, true);
        QCOMPARE(f.values("e"), Column(6, 1.0));
        // renamed with what has them, in expressions too
        shown("%{{ run1.time.unit }}%");
        f.ci.MoveData({{q("run1/time"), q("run1/t")}});
        QCOMPARE(f.text("/p/top/label"), q("%{{ run1.t.unit }}%"));
        QCOMPARE(f.label("/p/top/label"), q("s"));
        QCOMPARE(f.doc.dataAttributes(q("run1/raw")).rows, q("t"));
        f.doc.undo();
        QCOMPARE(f.doc.dataAttributes(q("run1/raw")).rows, q("time"));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.SetDataAttributes(q("no"), {}, q("s"), {}));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.SetDataAttributes(q("k"), q("Constant"), {}, {}));
        // what shows a unit is drawn again when it changes
        f.ci.SetDataAttributes(q("run1/time"), {}, q("min"), {});
        QCOMPARE(f.label("/p/top/label"), q("min"));
    }

    // One step for all in a folder, and what refers to it follows (F1-F4, F10)
    void moved() {
        Fixture f;
        const QString before = f.saved();
        const QStringList order = f.doc.dataTree().order;
        f.ci.MoveData({{q("run1"), q("old runs/sample-1")}, {q("k"), q("calibration/k0")}});
        QCOMPARE(f.expr("old runs/sample-1/x"), q("raw*`/calibration/k0`"));
        QCOMPARE(f.doc.variableValue(q("old runs/sample-1/kr"))->number, 2.);
        QCOMPARE(f.doc.dataAttributes(q("old runs/sample-1/raw")).unit, q("mV"));
        QCOMPARE(f.text("/p/two/run1/dataScope"), q("/old runs/sample-1"));
        QCOMPARE(f.text("/p/two/run1/a/xData"), q("time"));
        QCOMPARE(f.label("/p/two/run1/l/label"), q("1|2"));
        QCOMPARE(f.label("/p/two/run2/l/label"), q("3|2"));
        // (in the place of what was moved)
        QCOMPARE(f.names("old runs/sample-1").first(), q("old runs/sample-1/time"));
        // read again
        Document back;
        QVERIFY(loadCommandScript(back, documentSaveText(f.doc), {}, true).ok);
        back.setTrusted(true);
        QCOMPARE(back.variableValue(q("old runs/sample-1/kr"))->number, 2.);
        f.doc.undo();
        QCOMPARE(f.saved(), before);
        QCOMPARE(f.doc.dataTree().order, order);
        f.doc.redo();
        QVERIFY(f.doc.part(q("old runs/sample-1/R")));
        f.doc.undo();
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.MoveData({{q("run1"), q("run2")}}));
        QCOMPARE(f.saved(), before);
    }

    // A copy uses its own things, and those outside that the first one uses
    void copied() {
        Fixture f;
        f.ci.CopyData(q("run1"), q("run3"));
        QCOMPARE(f.names("run3"),
                 (QStringList{q("run3/time"), q("run3/raw"), q("run3/bath"), q("run3/R"),
                              q("run3/x"), q("run3/kr")}));
        QCOMPARE(f.doc.dataAttributes(q("run3/raw")), f.doc.dataAttributes(q("run1/raw")));
        f.ci.SetVariable(q("run3/R"), 7);
        QCOMPARE(f.doc.variableValue(q("run3/kr"))->number, 14.);
        QCOMPARE(f.doc.variableValue(q("run1/kr"))->number, 2.);
        f.ci.SetVariable(q("k"), 10);
        QCOMPARE(f.doc.variableValue(q("run3/kr"))->number, 70.);
        QCOMPARE(f.values("run3/x").at(1), 10.);
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.CopyData(q("run1"), q("run2")));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.CopyData(q("run1"), q("run1/in")));
    }

    void deleted() {
        Fixture f;
        const QString before = f.saved();
        const QStringList order = f.doc.dataTree().order;
        f.ci.RemoveData({q("run1"), q("k")});
        QCOMPARE(f.names(), (QStringList{q("calibration/"), q("R"), q("run2/")}));
        QVERIFY(!f.doc.variableValue(q("run2/kr"))->ok);
        f.doc.undo();
        QCOMPARE(f.saved(), before);
        QCOMPARE(f.doc.dataTree().order, order);
        QCOMPARE(f.doc.variableValue(q("run2/kr"))->number, 6.);
    }

    // An operation is a folder of its results, which name what is beside it
    void operation() {
        Fixture f;
        f.ci.AddOperation(q("run1/stat"), q("Statistics"), {{q("data"), q("raw")}});
        const auto nodes = dataChildren(f.doc, q("run1"));
        QCOMPARE(nodes.back().path, q("run1/stat"));
        QVERIFY(nodes.back().kind == DataNode::Kind::Operation);
        QVERIFY(!f.names("run1/stat").isEmpty());
        QCOMPARE(f.doc.variableValue(q("run1/stat/mean"))->number, 2.5);
        f.ci.CopyData(q("run1"), q("run3"));
        QCOMPARE(f.doc.variableValue(q("run3/stat/mean"))->number, 2.5);
        f.ci.SetData(q("run3/raw"), QVariantList{1, 1});
        QCOMPARE(f.doc.variableValue(q("run3/stat/mean"))->number, 1.);
        QCOMPARE(f.doc.variableValue(q("run1/stat/mean"))->number, 2.5);
        f.ci.MoveData({{q("run3/stat"), q("run3/s2")}});
        QCOMPARE(f.doc.variableValue(q("run3/s2/mean"))->number, 1.);
        QVERIFY(!f.doc.part(q("run3/stat/mean")));
        // (what it makes goes with it only)
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.RemoveData({q("run3/s2/mean")}));
        QVERIFY_THROWS_EXCEPTION(Error, f.ci.AddFolder(q("run3/s2/in")));
        f.ci.RemoveData({q("run3/s2")});
        QVERIFY(!f.doc.part(q("run3/s2/mean")));
    }

    // Values typed as text, as in the pages of folders
    void typedValues() {
        using Kind = Variable::Kind;
        const auto check = [](const char* text, Kind kind, const char* value, const char* error,
                              const char* again = nullptr) {
            const Variable v = typedValue(q(text));
            QVERIFY2(v.kind == kind, text);
            QCOMPARE(v.value, q(value));
            QCOMPARE(v.error, q(error));
            QCOMPARE(typedText(v), q(again ? again : text));
            const Variable back = typedValue(typedText(v), v);
            QVERIFY2(back == v, text);
        };
        check("298.15", Kind::Number, "298.15", "");
        check(" -1e-3 ", Kind::Number, "-1e-3", "", "-1e-3");
        check("298.15 ± 0.5", Kind::Number, "298.15", "0.5");
        check("298.15+/-0.5", Kind::Number, "298.15", "0.5", "298.15 ± 0.5");
        check("=mean(y)", Kind::Number, "mean(y)", "");
        check("= mean(y) ± std(y)", Kind::Number, "mean(y)", "std(y)", "=mean(y) ± std(y)");
        check("2026-12-25", Kind::Date, "2026-12-25", "");
        check("2026-12-25T09:30", Kind::Date, "2026-12-25T09:30", "");
        check("Sample ± A", Kind::Text, "Sample ± A", "");
        check("'12", Kind::Text, "12", "");
        check("'=a", Kind::Text, "=a", "");
        check("''", Kind::Text, "'", "");
        check("", Kind::Text, "", "");
        // (an expression of a date stays one; the format, for the same kind)
        Variable date = typedValue(q("2026-12-25"));
        date.format = q("%VDY");
        QVERIFY(computeVariable(Document(), typedValue(q("2026-12-25T09:30"))).ok);
        QVERIFY(typedValue(q("=t0+5"), date).kind == Kind::Date);
        QCOMPARE(typedValue(q("2027-01-01"), date).format, q("%VDY"));
        QCOMPARE(typedValue(q("5"), date).format, QString());

        Fixture f;
        f.doc.applyOperation(typedValueOperation(f.doc, q("run2/T"), q("298.15 ± 0.5")));
        QCOMPARE(f.doc.variableValue(q("run2/T"))->error, 0.5);
        f.doc.applyOperation(typedValueOperation(f.doc, q("run2/T"), q("=2*R")));
        QCOMPARE(f.doc.variableValue(q("run2/T"))->number, 6.);
        // (a name from a folder around it is a path, as elsewhere)
        f.doc.applyOperation(typedValueOperation(f.doc, q("run2/T"), q("=2*k")));
        QCOMPARE(f.doc.variable(q("run2/T"))->value, q("2*`/k`"));
        QVERIFY_THROWS_EXCEPTION(Error, typedValueOperation(f.doc, q("run2/x"), q("1")));
        QVERIFY_THROWS_EXCEPTION(Error, typedValueOperation(f.doc, q("run2/a b"), q("1")));
        f.ci.AddOperation(q("run2/stat"), q("Statistics"), {{q("data"), q("raw")}});
        QVERIFY_THROWS_EXCEPTION(Error, typedValueOperation(f.doc, q("run2/stat/mean"), q("1")));
        QCOMPARE(folderValues(f.doc, q("run2")), (QStringList{q("R"), q("kr"), q("T")}));
        QVERIFY(folderValues(f.doc, q("run2"), true).contains(q("stat/mean")));
    }

    // What a plot finds in another folder, before it is put there
    // (data_structure.md §5.5) An operation in each folder that matches
    void rules() {
        Document doc;
        CommandInterface ci(doc);
        const auto run = [&](const char* name, double from) {
            ci.SetData(q(name) + q("/y"), QVariantList{from, from + 1, from + 2});
        };
        const auto mean = [&](const char* folder) {
            const auto v = doc.variableValue(q(folder) + q("/stat/mean"));
            return v ? v->number : -1.;
        };
        run("run1", 1);
        run("run2", 2);
        run("other", 7);
        ci.AddRule(q("stats"), q("Statistics"), {{q("data"), q("y")}}, q("run*"), q("stat"),
                   {}, {{q("mean"), q("V")}});
        QCOMPARE(mean("run1"), 2.);
        QCOMPARE(mean("run2"), 3.);
        QCOMPARE(mean("other"), -1.);
        QCOMPARE(doc.dataAttributes(q("run2/stat/mean")).unit, q("V"));
        // a new one is done too, in the step that makes it
        const auto steps = doc.undoDescriptions().size();
        run("run3", 3);
        QCOMPARE(doc.undoDescriptions().size(), steps + 1);
        QCOMPARE(mean("run3"), 4.);
        doc.undo();
        QCOMPARE(mean("run3"), -1.);
        QVERIFY(!isDataFolder(doc, q("run3")));
        doc.redo();
        QCOMPARE(mean("run3"), 4.);
        // what it makes changes with it alone
        QVERIFY_THROWS_EXCEPTION(Error, ci.RemovePart(q("run1/stat")));
        QVERIFY_THROWS_EXCEPTION(Error, ci.AddOperation(q("run1/stat"), q("Statistics")));
        QVERIFY_THROWS_EXCEPTION(Error, doc.applyOperation(removeDataOperation(doc, {q("run1/stat")})));
        QVERIFY_THROWS_EXCEPTION(
            Error, doc.applyOperation(moveDataOperation(doc, {{q("run1/stat"), q("run1/s")}})));
        // an input renamed in one folder: the rule stays, and that one tells
        doc.applyOperation(moveDataOperation(doc, {{q("run1/y"), q("run1/z")}}));
        QCOMPARE(doc.analysis(q("stats"))->settings.value(q("data")).toString(), q("y"));
        QCOMPARE(doc.analysis(q("run1/stat"))->settings.value(q("data")).toString(), q("y"));
        QVERIFY(!doc.analysisResult(q("run1/stat"))->ok);
        QCOMPARE(mean("run2"), 3.);
        doc.undo();
        // a folder renamed stays with it, or leaves it
        doc.applyOperation(moveDataOperation(doc, {{q("run2"), q("run9")}}));
        QCOMPARE(mean("run9"), 3.);
        doc.applyOperation(moveDataOperation(doc, {{q("run9"), q("bad")}}));
        QVERIFY(!doc.analysis(q("bad/stat")));
        doc.undo();
        doc.undo();
        // the rule renamed
        doc.applyOperation(moveDataOperation(doc, {{q("stats"), q("all")}}));
        QCOMPARE(doc.analysis(q("run1/stat"))->rule, q("all"));
        doc.undo();
        // a folder with something of that name
        run("run5", 1);
        ci.SetVariable(q("runs/x"), 1);
        ci.AddRule(q("stats2"), q("Statistics"), {{q("data"), q("y")}}, q("run5, run1"), q("s2"));
        QVERIFY(doc.analysis(q("run5/s2")) && !doc.analysis(q("run2/s2")));
        try {
            ci.AddRule(q("no"), q("Statistics"), {{q("data"), q("y")}}, q("r*"), q("y"));
            QFAIL("taken");
        } catch (const Error& e) {
            QVERIFY(e.message().contains(q("run1: it has something else")));
        }
        QVERIFY_THROWS_EXCEPTION(Error, ci.AddRule(q("no"), q("Statistics"), {}, q("run*"), q("stat")));
        // names all of them miss, but not the folder around them
        ci.SetVariable(q("k"), 10);
        ci.SetVariable(q("m"), 10);
        ci.SetVariable(q("run1/m"), 1);
        ci.AddRule(q("s3"), q("Statistics"), {{q("data"), q("y*k")}}, q("run?"), q("s3"));
        QCOMPARE(doc.variableValue(q("run1/s3/mean"))->number, 20.);
        ci.AddRule(q("s3"), q("Statistics"), {{q("data"), q("y*m")}}, q("run?"), q("s3"));
        QCOMPARE(doc.variableValue(q("run1/s3/mean"))->number, 2.);
        QVERIFY(!doc.variableValue(q("run2/s3/mean"))->ok);
        // deleted: what it made too
        ci.RemovePart(q("s3"));
        QVERIFY(!doc.nameTaken(q("run1/s3/mean")));
        doc.undo();
        QVERIFY(doc.nameTaken(q("run1/s3/mean")));
        // made of an operation that is there, which keeps its results
        Document two;
        CommandInterface c2(two);
        c2.SetData(q("run1/y"), QVariantList{1., 2.});
        c2.SetData(q("run2/y"), QVariantList{3., 4.});
        c2.AddOperation(q("run1/a"), q("Statistics"), {{q("data"), q("y")}}, q("manual"));
        c2.RunOperation(q("run1/a"));
        c2.SetDataAttributes(q("run1/a/mean"), {}, q("K"), {});
        two.applyOperation(ruleFromOperation(two, q("run1/a"), q("means"), {q("run*")}));
        QCOMPARE(two.variableValue(q("run1/a/mean"))->number, 1.5);
        QVERIFY(!two.variableValue(q("run2/a/mean"))->ok);
        QVERIFY(!two.outOfDate(q("run1/a")) && two.outOfDate(q("run2/a")));
        QCOMPARE(two.dataAttributes(q("run2/a/mean")).unit, q("K"));
        QCOMPARE(c2.RunOperation(q("means")), (QStringList{q("run1/a"), q("run2/a")}));
        QCOMPARE(two.variableValue(q("run2/a/mean"))->number, 3.5);
        // saved and read
        c2.SetDataAttributes(q("run2/a/std"), {}, q("mK"), {});
        const QString text = documentSaveText(two);
        QVERIFY2(text.contains(q("source=From(")), qPrintable(text));
        Document back;
        const LoadResult r = loadDocumentText(back, text);
        QVERIFY2(r.ok, qPrintable(r.error + text));
        QCOMPARE(documentSaveText(back), text);
        QCOMPARE(back.variableValue(q("run2/a/mean"))->number, 3.5);
        QCOMPARE(back.dataAttributes(q("run2/a/std")).unit, q("mK"));
        QVERIFY(!back.outOfDate(q("run2/a")));
        QCOMPARE(back.analysis(q("means"))->each, QStringList{q("run*")});
        // what depends on itself says through what
        Document loop;
        CommandInterface c3(loop);
        c3.SetVariable(q("a"), 1);
        c3.SetVariable(q("b"), q("a+1"));
        c3.SetVariable(q("a"), q("b+1"));
        QVERIFY2(loop.variableValue(q("a"))->problem().contains(q("a → b → a")),
                 qPrintable(loop.variableValue(q("a"))->problem()));
    }

    // Values of several folders in columns
    void collect() {
        Document doc;
        CommandInterface ci(doc);
        for (const char* r : {"run10", "run2", "run3"}) {
            const QString in = q(r) + q("/");
            ci.SetVariable(in + q("sample"), q(r).toUpper(), {}, q("text"));
            ci.SetData(in + q("y"), QVariantList{1., 2., 3.});
            ci.SetVariable(in + q("day"), q("2026-12-25T09:30:00"), {}, q("date"));
        }
        ci.SetVariable(q("run10/T"), 300, 0.5);
        ci.SetVariable(q("run2/T"), 310);
        ci.SetDataAttributes(q("run10/T"), {}, q("K"), {});
        ci.SetDataAttributes(q("run2/T"), {}, q("K"), {});
        ci.AddRule(q("stats"), q("Statistics"), {{q("data"), q("y")}}, q("run*"), q("stat"));
        ci.AddOperation(q("all"), q("Collect"),
                        {{q("folders"), q("run*")}, {q("values"), q("sample, T, day, stat.mean")}});
        const auto numbers = [&](const char* name) {
            return std::dynamic_pointer_cast<const Dataset1D>(doc.evaluated(q(name)));
        };
        const auto texts = [&](const char* name) {
            const auto t = std::dynamic_pointer_cast<const DatasetText>(doc.evaluated(q(name)));
            return t ? t->data() : QStringList();
        };
        // (in the order of the document, not the alphabet's)
        QCOMPARE(texts("all/folder"), (QStringList{q("run10"), q("run2"), q("run3")}));
        QCOMPARE(texts("all/sample"), (QStringList{q("RUN10"), q("RUN2"), q("RUN3")}));
        const auto t = numbers("all/T");
        QVERIFY(t && t->serr());
        QCOMPARE(t->data()[0], 300.);
        QCOMPARE((*t->serr())[0], 0.5);
        QCOMPARE((*t->serr())[1], 0.); // (without an error: exact, and so drawn)
        QVERIFY(std::isnan(t->data()[2]));
        QCOMPARE(numbers("all/mean")->data()[2], 2.);
        QVERIFY(std::dynamic_pointer_cast<const DatasetDateTime>(doc.evaluated(q("all/day"))));
        QCOMPARE(doc.dataAttributes(q("all/T")).unit, q("K"));
        QCOMPARE(doc.analysisResult(q("all"))->log,
                 (QStringList{q("run3 has no 'T'"), q("'T' has no error in run2: taken as exact")}));
        // one more, and another order
        ci.SetVariable(q("run4/T"), 320);
        QCOMPARE(numbers("all/T")->data().size(), size_t(4));
        QCOMPARE(numbers("all/T")->data()[3], 320.);
        QVERIFY(doc.analysisResult(q("all"))->log.join(q("; ")).contains(q("run4: ")));
        doc.applyOperation(orderDataOperation(doc, q("run4"), q("run10")));
        QCOMPARE(texts("all/folder").first(), q("run4"));
        QCOMPARE(numbers("all/T")->data()[0], 320.);
        doc.undo();
        QCOMPARE(texts("all/folder").first(), q("run10"));
        // units and kinds that differ are told, not mixed
        ci.SetDataAttributes(q("run4/T"), {}, q("mK"), {});
        QVERIFY2(doc.analysisResult(q("all"))->problem().contains(q("K in run10, run2; mK in run4")),
                 qPrintable(doc.analysisResult(q("all"))->problem()));
        QCOMPARE(numbers("all/T")->data().size(), size_t(0));
        doc.undo();
        ci.SetVariable(q("run4/T"), q("hot"), {}, q("text"));
        QVERIFY(doc.analysisResult(q("all"))->problem().contains(q("text in run4")));
        doc.undo();
        QVERIFY_THROWS_EXCEPTION(Error, ci.AddOperation(q("b"), q("Collect"), {}, q("manual")));
        // the kind of a column follows the values
        ci.AddOperation(q("one"), q("Collect"), {{q("folders"), q("run4")}, {q("values"), q("w")}});
        QCOMPARE(doc.dataset(q("one/w"))->dataType(), q("numeric"));
        ci.SetVariable(q("run4/w"), q("x"), {}, q("text"));
        QCOMPARE(doc.dataset(q("one/w"))->dataType(), q("text"));
        QCOMPARE(texts("one/w"), QStringList{q("x")});
        // saved and read
        const QString text = documentSaveText(doc);
        Document back;
        const LoadResult r = loadDocumentText(back, text);
        QVERIFY2(r.ok, qPrintable(r.error + text));
        QCOMPARE(documentSaveText(back), text);
        QCOMPARE(back.evaluated(q("all/T"))->size(), qsizetype(4));
    }

    void scopes() {
        Fixture f;
        f.ci.SetDataAttributes(q("run2/time"), q("Time"), q("ms"), {});
        const auto effect = [&](const char* folder, const char* setting) {
            for (const ScopeEffect& e :
                 scopeEffects(f.doc, *f.doc.findWidget(q("/p/two/run1")), q(folder)))
                if (e.setting == q("/p/two/run1/") + q(setting))
                    return e;
            return ScopeEffect{};
        };
        const ScopeEffect x = effect("run2", "a/xData");
        QCOMPARE(x.was, QStringList{q("run1/time")});
        QCOMPARE(x.now, QStringList{q("run2/time")});
        QVERIFY(!x.missing);
        QCOMPARE(x.differ, QStringList{q("run1/time: Time (s), run2/time: Time (ms)")});
        // (k is one of the document: fixed when it was set)
        const ScopeEffect y = effect("run2", "a/yData");
        QCOMPARE(y.was, (QStringList{q("run1/x"), q("k")}));
        QCOMPARE(y.now, (QStringList{q("run2/x"), q("k")}));
        const ScopeEffect l = effect("calibration", "l/label");
        QVERIFY(l.missing);
        QCOMPARE(l.now, QStringList{q("k")});
        QVERIFY(effect("calibration", "a/xData").missing);

        const Widget& graph = *f.doc.findWidget(q("/p/two/run1"));
        QCOMPARE(dataScopeFor(graph, q("run2")), q("/run2"));
        QCOMPARE(dataScopeFor(graph, QString()), QString());
        f.ci.Set(q("/p/two/dataScope"), q("/run1"));
        f.ci.AddFolder(q("run1/part"));
        QCOMPARE(dataScopeFor(graph, q("run1/part")), q("part"));
        QCOMPARE(dataScopeFor(graph, QString()), q("/"));
    }

    // Rows are those of a sample: they are changed in all its columns
    void rows() {
        Fixture f;
        QCOMPARE(rowAxis(f.doc, q("run1/raw")), q("run1/time"));
        QCOMPARE(rowColumns(f.doc, q("run1/time")), (QStringList{q("run1/time"), q("run1/raw")}));
        QCOMPARE(rowColumns(f.doc, q("run1/bath")), QStringList{q("run1/bath")});
        f.ci.SetData(q("run1/fit/residual"), QVariantList{0, 1, 2, 3, 4, 5});
        f.ci.SetDataText(q("run1/name"), QVariantList{q("a"), q("b"), q("c"), q("d"), q("e"), q("f")});
        f.ci.SetDataAttributes(q("run1/fit/residual"), {}, {}, q("../time"));
        f.ci.SetDataAttributes(q("run1/name"), {}, {}, q("time"));
        f.ci.SetData(q("run1/fit/line"), QVariantList{9, 8, 7});
        const QStringList all{q("run1/time"), q("run1/raw"), q("run1/fit/residual"), q("run1/name")};
        QCOMPARE(rowColumns(f.doc, q("run1/raw")), all);

        // sorted by one: errors, texts and what is calculated from them follow
        const int steps = int(f.doc.undoDescriptions().size());
        f.doc.applyOperation(sortRowsOperation(f.doc, {q("run1/time")}, q("run1/time"), 0, true));
        QCOMPARE(int(f.doc.undoDescriptions().size()), steps + 1);
        QCOMPARE(f.values("run1/raw"), (Column{5, 4, 3, 2, 1, 0}));
        QCOMPARE(f.values("run1/x"), (Column{10, 8, 6, 4, 2, 0}));
        QCOMPARE(f.values("run1/fit/residual"), (Column{5, 4, 3, 2, 1, 0}));
        QCOMPARE(f.values("run1/fit/line"), (Column{9, 8, 7})); // (rows of its own)
        QCOMPARE(std::dynamic_pointer_cast<const DatasetText>(f.doc.dataset(q("run1/name")))
                     ->data().first(), q("f"));
        f.doc.applyOperation(deleteRowsOperation(f.doc, {q("run1/fit/residual")}, 0, 2));
        QCOMPARE(f.values("run1/time"), (Column{3, 2, 1, 0}));
        QCOMPARE(f.values("run1/bath").size(), size_t(3));
        // a new row has no values, not zeros
        f.doc.applyOperation(insertRowsOperation(f.doc, {q("run1/time")}, 1, 1));
        QCOMPARE(f.values("run1/raw").size(), size_t(5));
        QVERIFY(std::isnan(f.values("run1/raw").at(1)) && std::isnan(f.values("run1/time").at(1)));
        f.doc.undo();
        f.doc.applyOperation(columnEditOperation(
            f.doc, q("run1/time"),
            std::make_shared<Dataset1D>(Column{3, 2, 1, 0, 7}), q("set value")));
        QCOMPARE(f.values("run1/raw").size(), size_t(5));
        QVERIFY(std::isnan(f.values("run1/raw").at(4)));
        f.doc.undo();
        f.doc.undo();
        f.doc.undo();
        QCOMPARE(f.values("run1/time"), (Column{0, 1, 2, 3, 4, 5}));

        // one that differs in length: not sorted, nor one that is linked
        f.ci.SetData(q("run1/fit/residual"), QVariantList{1, 2});
        QVERIFY_THROWS_EXCEPTION(Error, sortRowsOperation(f.doc, {q("run1/time")},
                                                          q("run1/time"), 0, false));
        // the copy has rows of its own
        f.ci.CopyData(q("run1"), q("run3"));
        QCOMPARE(rowAxis(f.doc, q("run3/fit/residual")), q("run3/time"));
        QVERIFY(!rowColumns(f.doc, q("run3/raw")).contains(q("run1/raw")));
    }

    // Columns of one file share rows, and still do when it is forgotten
    void rowsOfFiles() {
        QTemporaryDir dir;
        const QString path = dir.filePath(q("a.csv"));
        const auto write = [&](const char* text) {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        write("t,s\n1,5\n2,4\n3,3\n");
        Document doc;
        doc.setTrusted(true);
        CommandInterface ci(doc);
        ci.SetData(q("run/other"), QVariantList{1, 2, 3});
        ScriptRunner live(doc, ScriptRunner::Live{});
        for (const ScriptStatement& st : parseCommandScript(
                 q("ImportFileCSV('%1', linked=True, dsprefix='run/')\n").arg(path)))
            live.run(st);
        QCOMPARE(rowColumns(doc, q("run/t")), (QStringList{q("run/t"), q("run/s")}));
        QVERIFY(rowAxis(doc, q("run/t")).isEmpty());
        QVERIFY_THROWS_EXCEPTION(Error, deleteRowsOperation(doc, {q("run/t")}, 0, 1));
        ci.UnlinkDatasets(QVariantList{q("run/t")});
        QCOMPARE(rowAxis(doc, q("run/t")), q("run/points"));
        QCOMPARE(rowColumns(doc, q("run/s")), (QStringList{q("run/t"), q("run/s")}));
        // (one of them would be read again without the change)
        QVERIFY_THROWS_EXCEPTION(Error, deleteRowsOperation(doc, {q("run/t")}, 0, 1));
        doc.undo();
        QVERIFY(rowAxis(doc, q("run/t")).isEmpty());

        // a header that is gone: told, nothing else takes its place, and the
        // document is as it was until the plan is carried out
        ci.SetDataExpression(q("run/u"), q("s*2"), {}, {}, {}, true);
        write("t,signal\n1,50\n2,40\n3,30\n");
        const QString before = documentSaveText(doc).section(QLatin1Char('\n'), 3);
        ReloadPlan plan = planReload(doc);
        QCOMPARE(plan.result.missing, QStringList{q("run/s")});
        QVERIFY(plan.result.needsConsent());
        QCOMPARE(documentSaveText(doc).section(QLatin1Char('\n'), 3), before);
        plan.apply(doc);
        const auto values = [&](const char* name) {
            return std::dynamic_pointer_cast<const Dataset1D>(doc.evaluated(q(name)))->data();
        };
        QCOMPARE(values("run/signal"), (Column{50, 40, 30}));
        QCOMPARE(values("run/s"), Column{});
        QCOMPARE(values("run/u"), Column{});
        doc.undo();
        QVERIFY(!doc.dataset(q("run/signal")));
        // another kind of values
        write("t,s\n1,a\n2,b\n3,c\n");
        QVERIFY(planReload(doc).result.needsConsent());
        // a plan made before a change is not carried out
        write("t,s\n1,6\n2,4\n3,3\n");
        ReloadPlan late = planReload(doc);
        QVERIFY(!late.result.needsConsent());
        ci.SetData(q("w"), QVariantList{1});
        QVERIFY_THROWS_EXCEPTION(Error, late.apply(doc));
    }

    // Units as files write them, as labels
    void unitsOfFiles_data() {
        QTest::addColumn<QString>("unit");
        QTest::addColumn<QString>("label");
        const auto row = [](const char* unit, const char* label) {
            QTest::newRow(unit) << q(unit) << q(label);
        };
        row("s", "s");
        row("m s-1", "m s^{-1}");
        row("W/m**2", "W/m^{2}");
        row("W m^-2", "W m^{-2}");
        row("Hz**(1/2)", "Hz^{1/2}");
        row("kg m2 s-2", "kg m^{2} s^{-2}");
        row("cm^{-1}", "cm^{-1}");
        row("\\mu m", "\\mu m");
        row("(mV)", "mV");
        row("[mV]", "mV");
        row("(a)/(b)", "(a)/(b)");
        row("ppm CO2", "ppm CO2");
        row("counts_per_s", "counts\\_per\\_s");
        row("days since 2000-01-01", "days since 2000-01-01");
        row("1e-3 mol", "1e-3 mol");
        row("%", "%");
        row("1", "");
        row("dimensionless", "");
        row(" ", "");
    }
    void unitsOfFiles() {
        QFETCH(QString, unit);
        QFETCH(QString, label);
        QCOMPARE(unitAsLabel(unit), label);
        // (what is a label stays as it is)
        QVERIFY(sameUnit(unitAsLabel(label), label));
    }

    // Quantities and units imported with the data (#543), and what a reload
    // does with them
    void importedUnits() {
        QTemporaryDir dir;
        const auto write = [&](const char* text) {
            QFile file(dir.filePath(q("t.csv")));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(text);
        };
        write("t,U,+-,note\nTime,Potential,,\ns,mV,,\nas read,,,\n1,5,0.1,a\n2,6,0.1,b\n");
        Document doc;
        CommandInterface ci(doc);
        CommandInterface::CsvImport a;
        a.csv.prefix = q("run/");
        a.csv.headerRows = headerRowsOf(q("quantity, unit, comment"));
        a.linked = true;
        ci.ImportFileCSV(dir.filePath(q("t.csv")), a);
        const auto is = [&](const char* name) {
            const DataAttributes d = doc.dataAttributes(q(name));
            return d.quantity + QLatin1Char('|') + d.unit;
        };
        QCOMPARE(is("run/t"), q("Time|s"));
        QCOMPARE(is("run/U"), q("Potential|mV"));
        QCOMPARE(is("run/note"), q("|"));
        const auto column = [&](const char* name) {
            return std::dynamic_pointer_cast<const Dataset1D>(doc.dataset(q(name)));
        };
        QCOMPARE(column("run/t")->data(), (Column{1, 2}));
        QCOMPARE(*column("run/U")->serr(), (Column{0.1, 0.1}));
        // one step to undo
        doc.undo();
        QVERIFY(!doc.dataset(q("run/t")));
        QCOMPARE(is("run/t"), q("|"));
        doc.redo();
        QCOMPARE(is("run/t"), q("Time|s"));
        // kept with the document, and how it was read
        const QString saved = documentSaveText(doc);
        QVERIFY2(saved.contains(q("headerrows='quantity, unit, comment'")) ||
                     saved.contains(q("'headerrows': 'quantity, unit, comment'")),
                 qPrintable(saved.left(800)));

        QVERIFY(saved.contains(q("unit='mV'")) && !saved.contains(q("file_unit")));

        // changed here, not in the file: kept, and nothing is told
        ci.SetDataAttributes(q("run/t"), q("Elapsed time"), {}, {});
        ReloadResult again = reloadLinkedDatasets(doc);
        QVERIFY2(again.warnings.isEmpty(), qPrintable(again.warnings.join(q("; "))));
        QCOMPARE(is("run/t"), q("Elapsed time|s"));
        // another unit in the file, and a new column
        write("t,U,I\nTime,Potential,Current\nmin,mV,mA\n\"\",,\n1,5,7\n");
        again = reloadLinkedDatasets(doc);
        QCOMPARE(is("run/t"), q("Elapsed time|min"));
        QCOMPARE(is("run/I"), q("Current|mA"));
        QVERIFY2(again.warnings.join(q("; ")).contains(q("'run/t' in the unit 'min'")),
                 qPrintable(again.warnings.join(q("; "))));
        QVERIFY(!again.warnings.join(q("; ")).contains(q("run/U' in the unit")));

        // without names in the file; headers split; folders by a column
        write("s,mV\n1,5\n2,6\n");
        a = {};
        a.csv.headerMode = q("none");
        a.csv.headerRows = headerRowsOf(q("unit"));
        ci.ImportFileCSV(dir.filePath(q("t.csv")), a);
        QCOMPARE(is("col1"), q("|s"));
        QCOMPARE(column("col2")->data(), (Column{5, 6}));
        write("k,Time (s),U [m**2],n,I / mA,ratio (float)\n1,2,3,4,5,6\n2,3,4,5,6,7\n");
        a = {};
        a.csv.splitHeaders = true;
        a.csv.splitColumn = q("k");
        ci.ImportFileCSV(dir.filePath(q("t.csv")), a);
        QCOMPARE(is("1/Time"), q("|s"));
        QCOMPARE(is("2/U"), q("|m^{2}"));
        QCOMPARE(is("2/I"), q("|mA"));
        QCOMPARE(is("2/n"), q("|"));
        QCOMPARE(is("2/ratio"), q("|"));
        QVERIFY(column("2/ratio"));
        a.csv.splitHeaders = false;
        a.csv.splitColumn.clear();
        ci.ImportFileCSV(dir.filePath(q("t.csv")), a);
        QVERIFY(doc.dataset(q("Time (s)")));
        QVERIFY_THROWS_EXCEPTION(Error, headerRowsOf(q("units")));
    }

    // Names of Veusz documents are from the top level, whatever they have in them
    void veuszNames() {
        Document doc;
        const LoadResult r = loadCommandScript(
            doc,
            q("SetData('x', [1.0, 2.0])\nSetData('run/y', [3.0, 4.0])\n"
              "SetDataExpression('run/z', 'x*2', linked=True)\n"
              "SetDataExpression('run/w', '`run/y`+x', linked=True)\n"
              "SetDataExpression('run/x', '`run/y`*10', linked=True)\n"),
            {}, true);
        QVERIFY2(r.ok, qPrintable(r.error));
        const auto values = [&](const Document& d, const char* name) {
            return std::dynamic_pointer_cast<const Dataset1D>(d.evaluated(q(name)))->data();
        };
        const auto check = [&](const Document& d) {
            QCOMPARE(values(d, "run/z"), (Column{2, 4})); // (not run/x)
            QCOMPARE(values(d, "run/w"), (Column{4, 6}));
            QCOMPARE(values(d, "run/x"), (Column{30, 40}));
        };
        check(doc);
        Document back;
        QVERIFY(loadCommandScript(back, documentSaveText(doc), {}, true).ok);
        check(back);
        // (made with it, not a change of it)
        QVERIFY(!doc.isModified());
    }
};

QTEST_GUILESS_MAIN(TestTree)
#include "test_tree.moc"
