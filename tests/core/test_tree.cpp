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
#include "core/expression.h"
#include "core/operations.h"
#include "core/reload.h"
#include "core/rowaxis.h"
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
        QCOMPARE(values("run/u"), (Column{10, 8, 6}));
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
