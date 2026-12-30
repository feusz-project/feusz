// SPDX-License-Identifier: GPL-3.0-or-later
// Python's headers come first: they use "slots", a Qt keyword, as a name.
#include <nanobind/nanobind.h>

#include "python/runtime.h"

#include "python/module.h"
#include "core/analysis.h"
#include "core/vszwriter.h"

#include "core/datapath.h"
#include "core/dataset.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/expression.h"
#include "core/error.h"
#include "core/pluginmark.h"
#include "core/pyrepr.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QStringList>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <thread>


namespace nb = nanobind;

namespace feusz::python {

namespace {

// The runner of the document being loaded; commands called from Python
// go to it.
thread_local ScriptRunner* g_runner = nullptr;

QString toQString(nb::handle h) {
    Py_ssize_t size = 0;
    const char* s = PyUnicode_AsUTF8AndSize(h.ptr(), &size);
    if (!s)
        throw nb::python_error();
    return QString::fromUtf8(s, qsizetype(size));
}

nb::str toPyStr(const QString& s) {
    const QByteArray u = s.toUtf8();
    return nb::str(u.constData(), size_t(u.size()));
}

// Python values passed to document commands, as the script parser
// produces them for literals. numpy arrays and scalars become lists and
// numbers (tolist()).
QVariant toVariant(nb::handle h, int depth = 0) {
    if (depth > 100)
        throw nb::value_error("value is nested too deeply");
    PyObject* o = h.ptr();
    if (o == Py_None)
        return {};
    if (PyBool_Check(o))
        return o == Py_True;
    if (PyLong_Check(o)) {
        int overflow = 0;
        const long long v = PyLong_AsLongLongAndOverflow(o, &overflow);
        if (overflow) {
            const double d = PyLong_AsDouble(o);
            if (d == -1.0 && PyErr_Occurred())
                throw nb::python_error();
            return d;
        }
        return qlonglong(v);
    }
    if (PyFloat_Check(o))
        return PyFloat_AsDouble(o);
    if (PyUnicode_Check(o))
        return toQString(h);
    if (PyTuple_Check(o)) {
        PyTuple t;
        for (nb::handle item : nb::borrow<nb::tuple>(h))
            t.items << toVariant(item, depth + 1);
        return QVariant::fromValue(t);
    }
    if (PyAnySet_Check(o)) {
        PySet s;
        for (nb::handle item : nb::borrow<nb::iterable>(h))
            s.items << toVariant(item, depth + 1);
        return QVariant::fromValue(s);
    }
    if (PyList_Check(o)) {
        QVariantList l;
        for (nb::handle item : nb::borrow<nb::list>(h))
            l << toVariant(item, depth + 1);
        return l;
    }
    if (PyDict_Check(o)) {
        QVariantMap m;
        for (auto [k, v] : nb::borrow<nb::dict>(h)) {
            if (!PyUnicode_Check(k.ptr()))
                throw nb::type_error("dictionary keys must be strings");
            m.insert(toQString(k), toVariant(v, depth + 1));
        }
        return m;
    }
    if (nb::hasattr(h, "tolist"))
        return toVariant(h.attr("tolist")(), depth + 1);
    if (PySequence_Check(o)) {
        nb::object l = nb::steal(PySequence_List(o));
        if (!l.is_valid())
            throw nb::python_error();
        return toVariant(l, depth + 1);
    }
    const QString type = toQString(nb::handle(Py_TYPE(o)).attr("__name__"));
    throw nb::type_error(
        QStringLiteral("a value of type '%1' cannot be passed to a document command")
            .arg(type)
            .toUtf8()
            .constData());
}

nb::object fromVariant(const QVariant& v) {
    if (!v.isValid())
        return nb::none();
    switch (v.metaType().id()) {
    case QMetaType::Bool:
        return nb::bool_(v.toBool());
    case QMetaType::Int:
    case QMetaType::LongLong:
        return nb::int_(v.toLongLong());
    case QMetaType::Double:
        return nb::float_(v.toDouble());
    case QMetaType::QString:
        return toPyStr(v.toString());
    case QMetaType::QStringList: {
        nb::list l;
        for (const QString& s : v.toStringList())
            l.append(toPyStr(s));
        return l;
    }
    case QMetaType::QVariantList: {
        nb::list l;
        for (const QVariant& x : v.toList())
            l.append(fromVariant(x));
        return l;
    }
    case QMetaType::QVariantMap: {
        nb::dict d;
        const QVariantMap m = v.toMap();
        for (auto it = m.constBegin(); it != m.constEnd(); ++it)
            d[toPyStr(it.key())] = fromVariant(it.value());
        return d;
    }
    default:
        break;
    }
    if (v.metaType() == QMetaType::fromType<PyTuple>()) {
        nb::list l;
        for (const QVariant& x : v.value<PyTuple>().items)
            l.append(fromVariant(x));
        nb::object o = nb::steal(PySequence_Tuple(l.ptr()));
        if (!o)
            throw nb::python_error();
        return o;
    }
    if (v.metaType() == QMetaType::fromType<PySet>()) {
        nb::list l;
        for (const QVariant& x : v.value<PySet>().items)
            l.append(fromVariant(x));
        // (null for a value that cannot be in a set)
        nb::object o = nb::steal(PySet_New(l.ptr()));
        if (!o)
            throw nb::python_error();
        return o;
    }
    return toPyStr(v.toString());
}

// a document command as a statement
ScriptStatement commandStatement(nb::str name, nb::tuple args, nb::dict kwargs, int line) {
    ScriptStatement st;
    st.isLiteralCall = true;
    st.function = toQString(name);
    st.line = line;
    QStringList source;
    for (nb::handle h : args) {
        ScriptArg a;
        a.value = toVariant(h);
        source << pyRepr(a.value);
        st.args.push_back(std::move(a));
    }
    for (auto [k, v] : kwargs) {
        ScriptArg a;
        a.keyword = toQString(k);
        a.value = toVariant(v);
        source << a.keyword + QLatin1Char('=') + pyRepr(a.value);
        st.args.push_back(std::move(a));
    }
    // the source of a command Feusz keeps without applying it
    st.source = st.function + QLatin1Char('(') + source.join(QStringLiteral(", ")) +
                QLatin1Char(')');
    return st;
}

// a document command, by `runner`
nb::object runCommand(ScriptRunner& runner, nb::str name, nb::tuple args, nb::dict kwargs,
                      int line) {
    const ScriptStatement st = commandStatement(name, args, kwargs, line);
    // feusz::Error is a std::runtime_error: Python sees a RuntimeError
    return fromVariant(runner.run(st));
}

// What a console runs on its thread, shared with the thread of the document:
// what it asks of that, in order
struct ConsoleRun {
    struct Item {
        // text written, or (null) ...
        QString text;
        bool error = false;
        // ... a command, answered by its result or exception
        const ScriptStatement* command = nullptr;
        QVariant* result = nullptr;
        std::exception_ptr* failure = nullptr;
        bool* answered = nullptr;
    };
    std::mutex mutex;
    std::condition_variable asked;    // (for the document's thread)
    std::condition_variable answered; // (for the console's)
    std::deque<Item> items;
    std::function<void()> wake; // the document's thread told of items
    bool stopping = false;
    bool waiting = false; // for the answer to a command
    bool told = false;    // that it is stopped, by a command refused
    bool woken = false;   // (told already: once for all there is)
    bool finished = false;
    bool done = false; // without an error
    // (with the GIL held)
    unsigned long thread = 0;
    bool interruptible = false; // (its own code runs)

    void ask(Item item, std::unique_lock<std::mutex>& lock) {
        items.push_back(std::move(item));
        asked.notify_all();
        if (std::exchange(woken, true))
            return;
        lock.unlock();
        wake();
        lock.lock();
    }
};
thread_local ConsoleRun* g_console = nullptr;

// `st` carried out by the document's thread
QVariant askCommand(ConsoleRun& run, const ScriptStatement& st) {
    QVariant result;
    std::exception_ptr failure;
    bool answered = false, stopped = false;
    {
        nb::gil_scoped_release other; // (the command may need Python)
        std::unique_lock lock(run.mutex);
        if (!run.stopping) {
            ConsoleRun::Item item;
            item.command = &st;
            item.result = &result;
            item.failure = &failure;
            item.answered = &answered;
            run.waiting = true;
            run.ask(item, lock);
            // (one being carried out is waited for: it writes to these)
            run.answered.wait(lock, [&] {
                if (answered)
                    return true;
                if (!run.stopping)
                    return false;
                const auto it = std::find_if(run.items.begin(), run.items.end(),
                                             [&](const auto& i) { return i.command == &st; });
                if (it == run.items.end())
                    return false;
                run.items.erase(it);
                return true;
            });
            run.waiting = false;
        }
        // (stop() leaves it to this, while it waits)
        stopped = run.stopping;
        run.told = run.told || stopped;
    }
    if (stopped) {
        PyErr_SetNone(PyExc_KeyboardInterrupt);
        throw nb::python_error();
    }
    if (failure)
        std::rethrow_exception(failure);
    return result;
}

// _feusz.call(name, args, kwargs, line): a document command
nb::object callCommand(nb::str name, nb::tuple args, nb::dict kwargs, int line) {
    if (g_console)
        return fromVariant(askCommand(*g_console, commandStatement(name, args, kwargs, line)));
    if (!g_runner)
        throw nb::value_error("document commands can only be used while a document is loaded");
    return runCommand(*g_runner, name, args, kwargs, line);
}

// The document whose expressions are being evaluated.
thread_local const Document* g_evalDoc = nullptr;

// (bytes, shape): a copy of `values` that the driver turns into a numpy
// array (plan §5.4: Python never sees the document's own memory, so it
// cannot change it behind the undo history)
nb::object numpyArray(const Column& values, const std::vector<size_t>& shape) {
    nb::bytes data(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(double));
    nb::list dims;
    for (size_t d : shape)
        dims.append(nb::int_(d));
    nb::list out;
    out.append(data);
    out.append(nb::steal(PySequence_Tuple(dims.ptr())));
    return nb::steal(PySequence_Tuple(out.ptr()));
}

[[noreturn]] void raiseValueError(const QString& msg) {
    throw nb::value_error(msg.toUtf8().constData());
}

// (Feusz, plan §7.6) function `key` as the driver makes one that can be
// called: (name, expressions, variables, parameters {name: expression},
// implicit, format)
nb::object functionParts(const QString& key, const Function& f) {
    nb::dict params;
    for (const QString& p : parameterOrder(f))
        params[toPyStr(p)] = toPyStr(f.params.at(p));
    return nb::make_tuple(toPyStr(key), fromVariant(f.exprs), fromVariant(f.over), params,
                          f.implicit, toPyStr(f.format));
}

// (Feusz, plan §7.6) `part` of the variable `key`: its value ("data"), or
// its error ("serr"); a function has functionParts()
nb::object partValue(const QString& key, const QString& part) {
    if (const Function* f = g_evalDoc->function(key)) {
        if (part != QLatin1String("data"))
            raiseValueError(QStringLiteral("Function '%1' does not have part '%2'").arg(key, part));
        return functionParts(key, *f);
    }
    if (g_evalDoc->analysis(key))
        raiseValueError(QStringLiteral("'%1' is an operation: use what it gives, such as %2")
                            .arg(key, partReference(analysisOutputs(*g_evalDoc, key)
                                                        .value(0, key + QStringLiteral("/mean")))));
    const auto v = g_evalDoc->variableValue(key);
    if (!v || !v->ok)
        raiseValueError(
            QStringLiteral("Variable '%1': %2").arg(key, v ? v->problem() : QStringLiteral("?")));
    if (part == QLatin1String("data"))
        return g_evalDoc->variable(key)->kind == Variable::Kind::Text
                   ? nb::object(toPyStr(v->text))
                   : nb::object(nb::float_(v->number));
    if (part != QLatin1String("serr") || !std::isfinite(v->error))
        raiseValueError(QStringLiteral("Variable '%1' does not have part '%2'").arg(key, part));
    return nb::float_(v->error);
}

// _feusz.part_shares(name): (how much it is moved, {variable: how much of that
// is by its error, signed}) of a variable with an error (VariableValue::shares);
// None if it has none
nb::object partShares(nb::str pyname) {
    const QString key = g_evalDoc ? g_evalDoc->partKey(toQString(pyname)) : QString();
    const auto v = key.isEmpty() ? nullptr : g_evalDoc->variableValue(key);
    if (!v || !v->ok || !std::isfinite(v->error))
        return nb::none();
    std::map<QString, double> shares = v->shares;
    if (shares.empty())
        shares[QString()] = v->error;
    // (not by its error: what errors that cancel leave of it may be nothing)
    double sum = 0;
    nb::dict out;
    for (const auto& [name, d] : shares) {
        sum += d * d;
        out[toPyStr(name.isEmpty() ? key : name)] = d;
    }
    return nb::make_tuple(std::sqrt(sum), out);
}

// _feusz.error_correlation(a, b): of two variables part_shares() names
double errorCorrelationOf(nb::str a, nb::str b) {
    return g_evalDoc ? errorCorrelation(*g_evalDoc, toQString(a), toQString(b)) : 0;
}

// _feusz.part_names(): what expressions can name but datasets
nb::list partNames() {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    nb::list out;
    for (const QString& n : g_evalDoc->partNames())
        out.append(toPyStr(n));
    return out;
}

// _feusz.scoped_names(): the datasets and parts that expressions can name
nb::list expressionNames(const Document& doc);
nb::list scopedDatasetNames() {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    return expressionNames(*g_evalDoc);
}

// _feusz.part_text(name, part): it as a label shows it
nb::str partText(nb::str pyname, nb::str part) {
    const QString key = g_evalDoc ? g_evalDoc->partKey(toQString(pyname)) : QString();
    const Variable* var = key.isEmpty() ? nullptr : g_evalDoc->variable(key);
    if (!var)
        raiseValueError(QStringLiteral("'%1' is not defined").arg(toQString(pyname)));
    // (raises if it has none)
    partValue(key, toQString(part) == QLatin1String("value") ? QStringLiteral("data")
                                                             : toQString(part));
    VariableValue v = *g_evalDoc->variableValue(key);
    if (toQString(part) == QLatin1String("serr"))
        v.number = v.error;
    if (toQString(part) == QLatin1String("value")) // (without its error)
        return toPyStr(variableNumberText(v, var->kind, var->format));
    if (toQString(part) != QLatin1String("data"))
        v.error = std::numeric_limits<double>::quiet_NaN();
    return toPyStr(variableText(v, var->kind, var->format));
}

// _feusz.summary(name): SUMMARY() of an operation
nb::str summaryText(nb::str pyname) {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    const QString key = g_evalDoc->partKey(toQString(pyname));
    try {
        return toPyStr(analysisSummary(*g_evalDoc, key.isEmpty() ? toQString(pyname) : key));
    } catch (const Error& e) {
        raiseValueError(e.message());
    }
}

// _feusz.part_kind(name): "variable", "function", "operation" or None
nb::object partKindOf(nb::str pyname) {
    const QString key = g_evalDoc ? g_evalDoc->partKey(toQString(pyname)) : QString();
    if (key.isEmpty())
        return nb::none();
    return toPyStr(partKind(*g_evalDoc->part(key)));
}

// _feusz.key(name): the full name of the dataset or part `name` is in the
// data scope
nb::str fullName(nb::str pyname) {
    const QString name = toQString(pyname);
    if (g_evalDoc)
        for (const QString& key : {g_evalDoc->scopedKey(name), g_evalDoc->partKey(name)})
            if (!key.isEmpty())
                return toPyStr(key);
    return pyname;
}

nb::list customList(const Document& doc, Document::CustomKind kind);

// _feusz.context(folder): (names of the datasets and parts in it, as read
// there, imports, definitions, trusted), for the functions called
nb::object functionContext(nb::str folder) {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    nb::list names;
    const DataScopeGuard in(toQString(folder));
    for (const QString& n : g_evalDoc->scopedNames())
        names.append(toPyStr(n));
    for (const QString& n : g_evalDoc->partNames())
        names.append(toPyStr(n));
    return nb::make_tuple(names, customList(*g_evalDoc, Document::CustomKind::Import),
                          customList(*g_evalDoc, Document::CustomKind::Definition),
                          g_evalDoc->isTrusted());
}

// _feusz.number_text(v): a number as a variable shows it
nb::str numberText(double v) {
    VariableValue value;
    value.number = v;
    return toPyStr(variableNumberText(value, Variable::Kind::Number, {}));
}

// _feusz.dataset(name, part): Veusz _evaluateDataset(), the values of a
// dataset used in an expression
nb::object datasetValues(nb::str pyname, nb::str pypart) {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    const QString name = toQString(pyname), part = toQString(pypart);
    // ((Feusz, data_structure.md §5.3) "x.unit" and "x.quantity")
    if (part == QLatin1String("unit") || part == QLatin1String("quantity")) {
        QString key = g_evalDoc->scopedKey(name);
        if (key.isEmpty())
            key = g_evalDoc->partKey(name);
        if (key.isEmpty())
            raiseValueError(QStringLiteral("'%1' is not defined").arg(name));
        const DataAttributes a = g_evalDoc->dataAttributes(key);
        return toPyStr(part == QLatin1String("unit") ? a.unit : a.quantity);
    }
    // ((Feusz, dataset hierarchy H3) in the data scope: "x", "/x", "../b/x")
    const std::shared_ptr<const Dataset> ds = g_evalDoc->scopedEvaluated(name);
    if (ds)
        if (const QString why = g_evalDoc->inputProblem(g_evalDoc->scopedKey(name)); !why.isEmpty())
            raiseValueError(why);
    if (!ds)
        if (const QString key = g_evalDoc->partKey(name); !key.isEmpty())
            return partValue(key, part);
    if (!ds)
        raiseValueError(QStringLiteral("Dataset '%1' is not defined").arg(name));
    auto missing = [&]() -> nb::object {
        raiseValueError(QStringLiteral("Dataset '%1' does not have part '%2'").arg(name, part));
    };
    if (const auto* d2 = dynamic_cast<const Dataset2D*>(ds.get()); d2 && part != QLatin1String("data")) {
        // the coordinates of a 2D dataset (for plugins): a range as a
        // [min, max] list, edges and centres as arrays, or None
        const bool isX = part.startsWith(QLatin1Char('x'));
        if (!isX && !part.startsWith(QLatin1Char('y')))
            return missing();
        const Dataset2D::Axis& axis = isX ? d2->xAxis() : d2->yAxis();
        if (part.mid(1) == QLatin1String("range")) {
            if (!axis.range)
                return nb::none();
            nb::list l;
            l.append(axis.range->first);
            l.append(axis.range->second);
            return l;
        }
        const std::optional<Column>& c = part.mid(1) == QLatin1String("edge")   ? axis.edge
                                         : part.mid(1) == QLatin1String("cent") ? axis.cent
                                                                                : std::nullopt;
        if (!c)
            return part.mid(1) == QLatin1String("edge") || part.mid(1) == QLatin1String("cent")
                       ? nb::none()
                       : missing();
        return numpyArray(*c, {c->size()});
    }
    if (part != QLatin1String("data")) {
        if (const auto* d1 = dynamic_cast<const Dataset1D*>(ds.get())) {
            const std::optional<Column>& c = part == QLatin1String("serr")   ? d1->serr()
                                             : part == QLatin1String("nerr") ? d1->nerr()
                                             : part == QLatin1String("perr") ? d1->perr()
                                                                              : std::nullopt;
            if (!c)
                return missing();
            return numpyArray(*c, {c->size()});
        }
        return missing();
    }
    if (const auto* d1 = dynamic_cast<const Dataset1D*>(ds.get()))
        return numpyArray(d1->data(), {d1->data().size()});
    if (const auto* dd = dynamic_cast<const DatasetDateTime*>(ds.get()))
        return numpyArray(dd->data(), {dd->data().size()});
    if (const auto* dt = dynamic_cast<const DatasetText*>(ds.get())) {
        nb::list l;
        for (const QString& s : dt->data())
            l.append(toPyStr(s));
        return l;
    }
    if (const auto* d2 = dynamic_cast<const Dataset2D*>(ds.get())) {
        Column flat;
        for (const Column& row : d2->rows())
            flat.insert(flat.end(), row.begin(), row.end());
        return numpyArray(flat, {size_t(d2->rowCount()), size_t(d2->columnCount())});
    }
    if (const auto* nd = dynamic_cast<const DatasetND*>(ds.get())) {
        std::vector<size_t> shape(nd->shape().begin(), nd->shape().end());
        return numpyArray(nd->data(), shape);
    }
    return missing();
}

// _feusz.datasets(): [(name, dimensions, datatype, Veusz class)] of the
// document being evaluated
nb::list datasetList() {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    nb::list out;
    for (const auto& [name, entry] : g_evalDoc->datasetsByName())
        out.append(nb::make_tuple(toPyStr(name), entry.dataset->dimensions(),
                                  toPyStr(entry.dataset->dataType()),
                                  toPyStr(entry.dataset->veuszClass())));
    return out;
}

// _feusz.setting(path): Veusz Evaluate._evalsetting(), the value of the
// setting at `path` of the document being evaluated
nb::object settingValue(nb::str path) {
    if (!g_evalDoc)
        raiseValueError(QStringLiteral("no expression is being evaluated"));
    // ((Feusz, plan §7.6, D33) calculations do not depend on the plots)
    if (g_evalDoc->computingPart())
        raiseValueError(QStringLiteral("SETTING() cannot be used in variables, functions, "
                                       "operations or the expressions of settings"));
    const Setting* s = nullptr;
    try {
        // (Feusz, Veusz #498) a relative path from the widget drawn
        const QString p = toQString(path);
        const Widget* base = nullptr;
        if (!p.startsWith(QLatin1Char('/')) && !expressionWidgetPath().isEmpty()) {
            try {
                base = g_evalDoc->resolveWidget(nullptr, expressionWidgetPath());
            } catch (const Error&) {
            }
        }
        s = g_evalDoc->resolveSetting(base, p);
    } catch (const Error& e) {
        raiseValueError(e.message());
    }
    if (!s)
        raiseValueError(QStringLiteral("'%1' is not a setting").arg(toQString(path)));
    return fromVariant(s->value());
}

// _feusz.resource(filename): the text of one of Feusz' Python files
nb::str resourceText(nb::str filename) {
    QFile f(QStringLiteral(":/feusz/python/") + toQString(filename));
    if (!f.open(QIODevice::ReadOnly))
        raiseValueError(QStringLiteral("no Feusz Python file '%1'").arg(toQString(filename)));
    return toPyStr(QString::fromUtf8(f.readAll()));
}

ColorFunctions& colorFunctions() {
    static ColorFunctions f;
    return f;
}

// _feusz.color(text): (r, g, b, a, h, s, v) of Qt's QColor(text), or None
nb::object colorValues(nb::str text) {
    const ColorFunctions& f = colorFunctions();
    if (!f.parse)
        raiseValueError(QStringLiteral("colours are not available"));
    const auto c = f.parse(toQString(text));
    if (!c)
        return nb::none();
    nb::list out;
    for (int v : *c)
        out.append(nb::int_(v));
    return nb::steal(PySequence_Tuple(out.ptr()));
}

// _feusz.color_from_hsv(h, s, v): Qt's QColor::fromHsv(h, s, v).name()
nb::str colorFromHsv(int h, int s, int v) {
    const ColorFunctions& f = colorFunctions();
    if (!f.fromHsv)
        raiseValueError(QStringLiteral("colours are not available"));
    return toPyStr(f.fromHsv(h, s, v));
}

NB_MODULE(_feusz, m) {
    m.def("call", &callCommand);
    m.def("color", &colorValues);
    m.def("color_from_hsv", &colorFromHsv);
    m.def("dataset", &datasetValues);
    m.def("datasets", &datasetList);
    m.def("part_names", &partNames);
    m.def("scoped_names", &scopedDatasetNames);
    m.def("part_text", &partText);
    m.def("part_shares", &partShares);
    m.def("error_correlation", &errorCorrelationOf);
    m.def("part_kind", &partKindOf);
    m.def("summary", &summaryText);
    m.def("key", &fullName);
    m.def("context", &functionContext);
    m.def("number_text", &numberText);
    m.def("resource", &resourceText);
    m.def("setting", &settingValue);
    // (review 9eb892f #12: see CancelScope)
    m.def("cancellable", [] { return feusz::cancellable(); });
    m.def("cancel_requested", [] { return feusz::cancelRequested(); });
}

struct State {
    // (background work may be the first to need Python, while the window
    // needs it as well: the others wait until it has started)
    std::once_flag once;
    bool ok = false;
    QString error;
    bool embedded = false;      // (not a module of a Python program)
    PyObject* driver = nullptr; // the driver's globals (never released)
};

State& state() {
    static State s;
    return s;
}

QString statusError(const PyStatus& status) {
    return QString::fromUtf8(status.err_msg ? status.err_msg : "unknown error");
}

// the driver (driver.py) run in the interpreter; sets s.ok
void loadDriver(State& s);

} // namespace

QString bundledPythonHome(const QString& appDir) {
    // (the standard library's os.py, where Python's own getpath looks)
#ifdef Q_OS_WIN
    const QString marker = QStringLiteral("Lib/os.py");
#else
    const QString marker =
        QStringLiteral("lib/python%1.%2/os.py").arg(PY_MAJOR_VERSION).arg(PY_MINOR_VERSION);
#endif
    const QDir dir(appDir);
    for (const char* candidate : {"python", "../Resources/python", "../lib/feusz/python"}) {
        const QString home = QDir::cleanPath(dir.filePath(QLatin1String(candidate)));
        if (QFileInfo::exists(QDir(home).filePath(marker)))
            return home;
    }
    return {};
}

namespace {

#ifdef Q_OS_WIN
// The processor a DLL or .pyd is for (IMAGE_FILE_MACHINE_*); 0 if unknown
quint16 machineOf(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const QByteArray dos = f.read(64);
    if (dos.size() < 64 || !dos.startsWith("MZ") ||
        !f.seek(qFromLittleEndian<quint32>(dos.constData() + 60)))
        return 0;
    const QByteArray pe = f.read(6);
    return pe.size() == 6 && pe.startsWith(QByteArrayView("PE\0\0", 4))
               ? qFromLittleEndian<quint16>(pe.constData() + 4)
               : quint16(0);
}

#if defined(_M_ARM64)
constexpr quint16 ownMachine = 0xAA64;
#elif defined(_M_X64)
constexpr quint16 ownMachine = 0x8664;
#else
constexpr quint16 ownMachine = 0x014C;
#endif
#endif

} // namespace

QString pythonHomeProblem(const QString& home) {
    const QString version = QStringLiteral("%1.%2").arg(PY_MAJOR_VERSION).arg(PY_MINOR_VERSION);
    const QDir dir(home);
    if (!dir.exists())
        return QStringLiteral("there is no such folder");
#ifdef Q_OS_WIN
    if (!QFileInfo::exists(dir.filePath(QStringLiteral("Lib/os.py"))))
        return QStringLiteral("it has no Python standard library (Lib\\os.py)");
    // (Lib does not say its version; Python's DLL beside it does)
    const QString dll =
        QStringLiteral("python%1%2.dll").arg(PY_MAJOR_VERSION).arg(PY_MINOR_VERSION);
    const QStringList dlls = dir.entryList({QStringLiteral("python3?.dll"),
                                            QStringLiteral("python3??.dll")}, QDir::Files);
    if (!dlls.isEmpty() && !dlls.contains(dll, Qt::CaseInsensitive))
        return QStringLiteral("it is not Python %1, which this Feusz needs (it has %2)")
            .arg(version, dlls.join(QStringLiteral(", ")));
    for (const QString& file : {dll, QStringLiteral("DLLs/_socket.pyd")})
        if (const quint16 machine = machineOf(dir.filePath(file));
            machine != 0 && machine != ownMachine)
            return QStringLiteral("it is a Python for another kind of processor");
#else
    if (!QFileInfo::exists(dir.filePath(QStringLiteral("lib/python%1/os.py").arg(version))))
        return QStringLiteral("it has no standard library of Python %1, which this Feusz needs "
                              "(lib/python%1/os.py)")
            .arg(version);
#endif
    return {};
}

QString userPackagesDir() {
    return QStringLiteral("%1/Feusz/python%2.%3/site-packages")
        .arg(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .arg(PY_MAJOR_VERSION)
        .arg(PY_MINOR_VERSION);
}

namespace {

void start(State& s) {
    if (Py_IsInitialized()) {
        s.error = QStringLiteral("Feusz cannot embed Python inside another Python process");
        return;
    }
    if (PyImport_AppendInittab("_feusz", PyInit__feusz) == -1) {
        s.error = QStringLiteral("cannot register the _feusz module");
        return;
    }
    QString home = qEnvironmentVariable("FEUSZ_PYTHONHOME");
    if (!home.isEmpty()) {
        if (const QString problem = pythonHomeProblem(home); !problem.isEmpty()) {
            s.error = QStringLiteral("Python cannot be started from '%1' (FEUSZ_PYTHONHOME): %2")
                          .arg(home, problem);
            return;
        }
    }
    if (home.isEmpty() && QCoreApplication::instance())
        home = bundledPythonHome(QCoreApplication::applicationDirPath());
    if (home.isEmpty()) {
#ifdef FEUSZ_PYTHON_HOME
        home = QStringLiteral(FEUSZ_PYTHON_HOME);
        if (const QString problem = pythonHomeProblem(home); !problem.isEmpty()) {
            s.error = QStringLiteral("Python cannot be started from '%1', where Feusz was built "
                                     "to find it: %2. FEUSZ_PYTHONHOME can name another folder")
                          .arg(home, problem);
            return;
        }
#else
        // (a package: not some other Python that happens to be found)
        s.error = QStringLiteral("the Python that comes with Feusz is missing. Install Feusz "
                                 "again");
        return;
#endif
    }
    PyConfig config;
    // isolated: PYTHONPATH etc. and the user's site directory do not
    // affect Feusz' interpreter
    PyConfig_InitIsolatedConfig(&config);
    const std::wstring w = home.toStdWString();
    PyStatus status = PyConfig_SetString(&config, &config.home, w.c_str());
    // (sys.executable. Else Python looks for python3 on the path, and if that
    // is a virtual environment's, takes its packages instead of Feusz')
    if (!PyStatus_Exception(status) && QCoreApplication::instance()) {
        const std::wstring self =
            QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
        status = PyConfig_SetString(&config, &config.executable, self.c_str());
    }
    if (!PyStatus_Exception(status))
        status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status)) {
        s.error = statusError(status);
        return;
    }
    // (last: its packages never replace Feusz' numpy or the standard library)
    if (const QString own = userPackagesDir(); QFileInfo(own).isDir()) {
        PyObject* path = PySys_GetObject("path"); // (borrowed)
        PyObject* item = PyUnicode_FromString(QDir::toNativeSeparators(own).toUtf8().constData());
        if (!path || !item || PyList_Append(path, item) != 0)
            PyErr_Clear();
        Py_XDECREF(item);
    }
    s.embedded = true;
    loadDriver(s);
    // other threads (and later calls) take the GIL when they need it
    PyEval_SaveThread();
}

void loadDriver(State& s) {
    {
        PyObject* globals = PyDict_New();
        PyDict_SetItemString(globals, "__builtins__", PyEval_GetBuiltins());
        // the driver is compiled in as a Qt resource (driver.py)
        QFile f(QStringLiteral(":/feusz/python/driver.py"));
        const QByteArray code = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        PyObject* r = code.isEmpty()
                          ? nullptr
                          : PyRun_String(code.constData(), Py_file_input, globals, globals);
        if (code.isEmpty())
            PyErr_SetString(PyExc_RuntimeError, "the Python driver is missing");
        if (!r) {
            nb::python_error e;
            s.error = QString::fromUtf8(e.what());
            Py_DECREF(globals);
        } else {
            Py_DECREF(r);
            s.driver = globals;
            s.ok = true;
        }
    }
}

// The plugins switched on whose files were not read yet
struct WaitingPlugins {
    std::mutex mutex;
    std::optional<QStringList> files;
};

WaitingPlugins& waitingPlugins() {
    static WaitingPlugins w;
    return w;
}

nb::object driverFunction(const char* name);

void addWaitingPlugins() {
    std::optional<QStringList> files;
    {
        const std::lock_guard<std::mutex> guard(waitingPlugins().mutex);
        files = std::exchange(waitingPlugins().files, std::nullopt);
    }
    if (!files || !initialize())
        return;
    // (what is wrong with one is told when a reader is not found)
    nb::gil_scoped_acquire gil;
    try {
        driverFunction("plugin_use")(fromVariant(*files));
    } catch (const nb::python_error&) {
    }
}

// The plugins whose code runs where it can be cancelled, by thread
struct PluginRuns {
    std::mutex mutex;
    std::map<unsigned long, const std::atomic<bool>*> flags;
};

PluginRuns& pluginRuns() {
    static PluginRuns r;
    return r;
}

// While this is there (with the GIL held when it comes and goes) the code
// run on this thread is stopped by stopCancelledPlugins()
class PluginRunning {
public:
    PluginRunning() : m_flag(cancelFlag()), m_thread(PyThread_get_thread_ident()) {
        if (!m_flag)
            return;
        {
            const std::lock_guard<std::mutex> guard(pluginRuns().mutex);
            m_before = std::exchange(pluginRuns().flags[m_thread], m_flag);
        }
        if (*m_flag) {
            end();
            throw Error(QStringLiteral("it was stopped"));
        }
    }
    ~PluginRunning() { end(); }
    PluginRunning(const PluginRunning&) = delete;
    PluginRunning& operator=(const PluginRunning&) = delete;

private:
    void end() {
        if (!std::exchange(m_flag, nullptr))
            return;
        const std::lock_guard<std::mutex> guard(pluginRuns().mutex);
        if (m_before)
            pluginRuns().flags[m_thread] = m_before;
        else
            pluginRuns().flags.erase(m_thread);
        // (one that came too late)
        PyThreadState_SetAsyncExc(m_thread, nullptr);
    }
    const std::atomic<bool>* m_flag;
    const std::atomic<bool>* m_before = nullptr;
    unsigned long m_thread;
};

// Where the user's packages are installed; empty in a Python that is not
// Feusz' own
QString packagesDir() {
    return state().embedded ? QDir::toNativeSeparators(userPackagesDir()) : QString();
}

nb::object driverFunction(const char* name) {
    return nb::borrow(PyDict_GetItemString(state().driver, name));
}

nb::list customList(const Document& doc, Document::CustomKind kind) {
    nb::list l;
    for (const auto& [name, value] : doc.customs(kind)) {
        nb::list item;
        item.append(toPyStr(name));
        item.append(fromVariant(value));
        l.append(item);
    }
    return l;
}

// Evaluates dataset expressions with the embedded Python.
// (bytes, shape) from the driver as values and shape
std::optional<Column> pluginArray(nb::handle h, std::vector<size_t>* shape = nullptr) {
    if (h.is_none())
        return std::nullopt;
    const nb::tuple t = nb::borrow<nb::tuple>(h);
    const nb::bytes b = nb::borrow<nb::bytes>(t[0]);
    Column v(b.size() / sizeof(double));
    if (!v.empty())
        std::memcpy(v.data(), b.c_str(), v.size() * sizeof(double));
    if (shape) {
        shape->clear();
        for (nb::handle d : nb::borrow<nb::list>(t[1]))
            shape->push_back(nb::cast<size_t>(d));
    }
    return v;
}

// A plugin's output dataset from the driver's values (driver.py
// _plugin_output)
std::shared_ptr<const Dataset> pluginValues(const QString& kind, nb::handle h) {
    if (kind == QLatin1String("text")) {
        QStringList l;
        for (nb::handle s : nb::borrow<nb::list>(h))
            l << toQString(s);
        return std::make_shared<DatasetText>(std::move(l));
    }
    if (kind == QLatin1String("date"))
        return std::make_shared<DatasetDateTime>(pluginArray(h).value_or(Column{}));
    if (kind == QLatin1String("nd")) {
        std::vector<size_t> shape;
        Column v = pluginArray(h, &shape).value_or(Column{});
        return std::make_shared<DatasetND>(std::vector<qsizetype>(shape.begin(), shape.end()),
                                           std::move(v));
    }
    const nb::tuple t = nb::borrow<nb::tuple>(h);
    if (kind == QLatin1String("2d")) {
        std::vector<size_t> shape;
        const Column flat = pluginArray(t[0], &shape).value_or(Column{});
        std::vector<Column> rows;
        if (shape.size() == 2)
            for (size_t i = 0; i < shape[0]; ++i)
                rows.emplace_back(flat.begin() + qsizetype(i * shape[1]),
                                  flat.begin() + qsizetype((i + 1) * shape[1]));
        else if (!flat.empty())
            throw Error(QStringLiteral("a 2D dataset needs 2D data"));
        auto range = [](nb::handle r) -> std::optional<Dataset2D::Range> {
            if (r.is_none())
                return std::nullopt;
            const nb::tuple p = nb::borrow<nb::tuple>(r);
            return Dataset2D::Range{nb::cast<double>(p[0]), nb::cast<double>(p[1])};
        };
        return std::make_shared<Dataset2D>(std::move(rows), range(t[1]), range(t[2]),
                                           pluginArray(t[3]), pluginArray(t[4]),
                                           pluginArray(t[5]), pluginArray(t[6]));
    }
    // 1d: data, serr, perr, nerr as the plugin gave them
    return Dataset1D::raw(pluginArray(t[0]).value_or(Column{}), pluginArray(t[1]),
                          pluginArray(t[3]), pluginArray(t[2]));
}

// The names an expression can use for data: those of datasets ((Feusz,
// dataset hierarchy H3) as in the data scope) and of parts
nb::list expressionNames(const Document& doc) {
    nb::list names;
    for (const QString& n : doc.scopedNames())
        names.append(toPyStr(n));
    for (const QString& n : doc.partNames())
        names.append(toPyStr(n));
    return names;
}

class PythonEvaluator final : public ExpressionEvaluator {
public:
    void allowingOtherThreads(const std::function<void()>& wait) override {
        if (!Py_IsInitialized() || !PyGILState_Check()) {
            wait();
            return;
        }
        nb::gil_scoped_release release;
        wait();
    }
    Result1D evaluate1D(const Document& doc, const QString& expr, const QString& part,
                        const QVariant& parametric, QStringList& log) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);

        const nb::list names = expressionNames(doc);
        nb::tuple r;
        try {
            r = nb::borrow<nb::tuple>(driverFunction("evaluate1d")(
                toPyStr(expr), toPyStr(part), names, customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted(),
                fromVariant(parametric)));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[3].is_none())
            throw Error(toQString(r[3]));
        Result1D out;
        out.scalar = nb::cast<bool>(r[1]);
        const nb::bytes b = nb::borrow<nb::bytes>(r[2]);
        Column all(b.size() / sizeof(double));
        if (!all.empty())
            std::memcpy(all.data(), b.c_str(), all.size() * sizeof(double));
        const size_t rows = std::max<size_t>(1, nb::cast<size_t>(r[4]));
        const size_t n = all.size() / rows;
        auto row = [&](size_t i) { return Column(all.begin() + i * n, all.begin() + (i + 1) * n); };
        out.values = row(0);
        if (rows == 2) {
            out.serr = row(1);
        } else if (rows == 3) {
            out.perr = row(1);
            out.nerr = row(2);
        }
        return out;
    }

    Scalar evaluateScalar(const Document& doc, const QString& expr, const QString& error,
                          QStringList& log) override {
        QString problem;
        if (!initialize(&problem))
            throw Error(QStringLiteral("Python is not available: %1").arg(problem));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        nb::tuple r;
        try {
            r = nb::borrow<nb::tuple>(driverFunction("evaluate_scalar")(
                toPyStr(expr), toPyStr(error), expressionNames(doc),
                customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[3].is_none())
            throw Error(toQString(r[3]));
        Scalar out{nb::cast<double>(r[1]), nb::cast<double>(r[2])};
        for (const auto& [name, share] : nb::borrow<nb::dict>(r[4]))
            out.shares[toQString(name)] = nb::cast<double>(share);
        return out;
    }

    Column evaluateFunction(const Document& doc, const QString& expr, const QString& variable,
                            const Column& values, QStringList& log,
                            const std::vector<std::pair<QString, double>>& constants) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        nb::tuple r;
        try {
            const nb::bytes in(values.data(), values.size() * sizeof(double));
            nb::list consts;
            for (const auto& [name, value] : constants)
                consts.append(nb::make_tuple(toPyStr(name), value));
            r = nb::borrow<nb::tuple>(driverFunction("evaluate_function")(
                toPyStr(expr), toPyStr(variable), in,
                customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted(), consts));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[2].is_none())
            throw Error(toQString(r[2]));
        const nb::bytes b = nb::borrow<nb::bytes>(r[1]);
        Column out(b.size() / sizeof(double));
        if (!out.empty())
            std::memcpy(out.data(), b.c_str(), out.size() * sizeof(double));
        return out;
    }

    std::optional<MinuitResult>
    minuitFit(const std::function<double(const std::vector<double>&)>& chi2,
              const QStringList& names, const std::vector<double>& start,
              const std::vector<bool>& vary, const std::vector<double>& lower,
              const std::vector<double>& upper) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        try {
            // (chi2 as a Python function of a list of floats)
            nb::object fn = nb::cpp_function([&chi2](nb::list params) {
                std::vector<double> p;
                for (nb::handle h : params)
                    p.push_back(nb::cast<double>(h));
                return chi2(p);
            });
            nb::list pyNames, pyStart, pyFixed, pyLimits;
            for (const QString& n : names)
                pyNames.append(toPyStr(n));
            for (double v : start)
                pyStart.append(v);
            for (size_t i = 0; i < start.size(); ++i) {
                pyFixed.append(i < vary.size() && !vary[i]);
                const auto bound = [](const std::vector<double>& b, size_t i) -> nb::object {
                    if (i < b.size() && std::isfinite(b[i]))
                        return nb::float_(b[i]);
                    return nb::none();
                };
                pyLimits.append(nb::make_tuple(bound(lower, i), bound(upper, i)));
            }
            nb::object r =
                driverFunction("minuit_fit")(fn, pyNames, pyStart, pyFixed, pyLimits);
            if (r.is_none())
                return std::nullopt;
            const nb::tuple t = nb::borrow<nb::tuple>(r);
            MinuitResult out;
            for (nb::handle h : nb::borrow<nb::list>(t[0]))
                out.values.push_back(nb::cast<double>(h));
            for (nb::handle h : nb::borrow<nb::list>(t[1]))
                out.errors.push_back(nb::cast<double>(h));
            if (!t[2].is_none())
                for (nb::handle h : nb::borrow<nb::list>(t[2]))
                    out.covariance.push_back(nb::cast<double>(h));
            out.chi2 = nb::cast<double>(t[3]);
            out.valid = nb::cast<bool>(t[4]);
            for (nb::handle h : nb::borrow<nb::list>(t[5]))
                out.log << toQString(h);
            return out;
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
    }

    Column evaluateGrid(const Document& doc, const QString& expr,
                        const std::vector<std::pair<QString, Column>>& variables, int rows,
                        int cols, QStringList& log) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        nb::tuple r;
        try {
            nb::list vars;
            for (const auto& [name, values] : variables)
                vars.append(nb::make_tuple(
                    toPyStr(name), nb::bytes(values.data(), values.size() * sizeof(double))));
            r = nb::borrow<nb::tuple>(driverFunction("evaluate_grid")(
                toPyStr(expr), vars, rows, cols, customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[2].is_none())
            throw Error(toQString(r[2]));
        const nb::bytes b = nb::borrow<nb::bytes>(r[1]);
        Column out(b.size() / sizeof(double));
        if (!out.empty())
            std::memcpy(out.data(), b.c_str(), out.size() * sizeof(double));
        return out;
    }

    std::vector<Column> evaluatePoints(const Document& doc, const QString& expr,
                                       const std::vector<std::pair<QString, Column>>& variables,
                                       int outputs, QStringList& log) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        nb::tuple r;
        try {
            nb::list vars;
            for (const auto& [name, values] : variables)
                vars.append(nb::make_tuple(
                    toPyStr(name), nb::bytes(values.data(), values.size() * sizeof(double))));
            r = nb::borrow<nb::tuple>(driverFunction("evaluate_points")(
                toPyStr(expr), vars, outputs, customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[2].is_none())
            throw Error(toQString(r[2]));
        std::vector<Column> out;
        for (nb::handle h : nb::borrow<nb::list>(r[1])) {
            const nb::bytes b = nb::borrow<nb::bytes>(h);
            Column c(b.size() / sizeof(double));
            if (!c.empty())
                std::memcpy(c.data(), b.c_str(), c.size() * sizeof(double));
            out.push_back(std::move(c));
        }
        return out;
    }

    bool isStraightLine(const QString& expr, const QString& variable) override {
        if (!initialize())
            return false;
        nb::gil_scoped_acquire gil;
        try {
            return nb::cast<bool>(
                driverFunction("is_straight_line")(toPyStr(expr), toPyStr(variable)));
        } catch (const nb::python_error&) {
            return false;
        }
    }

    QString nameMarkup(const QString& name) override {
        if (!initialize())
            return name;
        nb::gil_scoped_acquire gil;
        try {
            return toQString(driverFunction("_name_markup")(toPyStr(name)));
        } catch (const nb::python_error&) {
            return name;
        }
    }

    bool knowsName(const Document& doc, const QString& name) override {
        if (!initialize())
            return false;
        nb::gil_scoped_acquire gil;
        try {
            return nb::cast<bool>(driverFunction("knows_name")(
                toPyStr(name), customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error&) {
            return false;
        }
    }

    const std::vector<BuiltInName>& builtInNames() override {
        if (!m_builtIns.empty() || !initialize())
            return m_builtIns;
        nb::gil_scoped_acquire gil;
        try {
            std::vector<BuiltInName> names;
            for (nb::handle h : nb::list(driverFunction("builtin_names")())) {
                const nb::tuple row = nb::borrow<nb::tuple>(h);
                BuiltInName n;
                n.name = toQString(row[0]);
                n.function = nb::cast<bool>(row[1]);
                n.value = toQString(row[2]);
                n.signature = toQString(row[3]);
                n.summary = toQString(row[4]);
                n.untrusted = nb::cast<bool>(row[5]);
                n.labels = nb::cast<bool>(row[6]);
                names.push_back(std::move(n));
            }
            m_builtIns = std::move(names);
        } catch (const nb::python_error&) {
        }
        return m_builtIns;
    }

    CustomProblems customProblems(const Document& doc) override {
        CustomProblems out;
        if (!initialize())
            return out;
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        try {
            const nb::tuple r = nb::borrow<nb::tuple>(driverFunction("custom_problems")(
                customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
            for (nb::handle h : nb::borrow<nb::list>(r[0]))
                out.imports << toQString(h);
            for (nb::handle h : nb::borrow<nb::list>(r[1]))
                out.definitions << toQString(h);
        } catch (const nb::python_error&) {
        }
        return out;
    }

    QString builtInHelp(const QString& name) override {
        if (!initialize())
            return {};
        nb::gil_scoped_acquire gil;
        try {
            return toQString(driverFunction("builtin_help")(toPyStr(name)));
        } catch (const nb::python_error&) {
            return {};
        }
    }

    QString evaluateText(const Document& doc, const QString& expr) override {
        QString error;
        if (!initialize(&error))
            return QStringLiteral("* Evaluation not supported here *");
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        try {
            return toQString(driverFunction("evaluate_text")(
                toPyStr(expr), customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted(),
                toPyStr(doc.fileName()), toPyStr(QLocale().name())));
        } catch (const nb::python_error& e) {
            return QStringLiteral("* Evaluation error: %1 *").arg(QString::fromUtf8(e.what()));
        }
    }

    QStringList evaluateTexts(const Document& doc, const QString& expr,
                              bool withData) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);
        nb::tuple r;
        try {
            r = nb::borrow<nb::tuple>(driverFunction("evaluate_texts")(
                toPyStr(expr), customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted(),
                withData ? nb::object(expressionNames(doc)) : nb::none()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        if (!r[1].is_none())
            throw Error(toQString(r[1]));
        QStringList out;
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            out << toQString(h);
        return out;
    }

    bool hasDatasetPlugin(const QString& name) override {
        QString error;
        if (!initialize(&error))
            return false;
        nb::gil_scoped_acquire gil;
        try {
            return nb::cast<bool>(driverFunction("has_dataset_plugin")(toPyStr(name)));
        } catch (const nb::python_error&) {
            return false;
        }
    }

    PluginOperation pluginOperation(const QString& name, bool load) override {
        PluginOperation out;
        addWaitingPlugins();
        if (!initialize(&out.problem))
            return out;
        nb::gil_scoped_acquire gil;
        try {
            std::optional<PluginRunning> running;
            std::optional<PluginMark> mark;
            if (load) {
                running.emplace();
                mark.emplace(toQString(driverFunction("plugin_path")(toPyStr(name))));
            }
            QVariantList r, settings;
            pySequence(toVariant(driverFunction("plugin_operation")(toPyStr(name), load,
                                                                    toPyStr(packagesDir()))),
                       &r);
            out.problem = r.value(0).toString();
            out.title = r.value(1).toString();
            out.description = r.value(2).toString();
            pySequence(r.value(3), &settings);
            for (const QVariant& s : settings)
                out.fields.push_back(operationField(s));
            out.version = r.value(4).toString();
            out.sha256 = r.value(5).toString();
        } catch (const nb::python_error& e) {
            out.problem = QString::fromUtf8(e.what());
        } catch (const Error& e) {
            out.problem = e.message();
        }
        return out;
    }

    std::vector<std::pair<QString, QString>> pluginOutputs(const QString& name,
                                                           const QVariantMap& settings) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        try {
            const PluginRunning running;
            const PluginMark mark(toQString(driverFunction("plugin_path")(toPyStr(name))));
            QVariantList r, outputs;
            pySequence(toVariant(driverFunction("plugin_outputs")(toPyStr(name),
                                                                  fromVariant(settings))),
                       &r);
            if (const QString problem = r.value(0).toString(); !problem.isEmpty())
                throw Error(problem);
            pySequence(r.value(1), &outputs);
            std::vector<std::pair<QString, QString>> out;
            for (const QVariant& o : outputs) {
                QVariantList pair;
                pySequence(o, &pair);
                out.emplace_back(pair.value(0).toString(), pair.value(1).toString());
            }
            return out;
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
    }

    PluginRead calculateWithPlugin(
        const QString& name, const QVariantMap& settings,
        const std::map<QString, std::shared_ptr<const Dataset>>& data) override {
        addWaitingPlugins();
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        try {
            const PluginRunning running;
            const PluginMark mark(toQString(driverFunction("plugin_path")(toPyStr(name))));
            nb::dict given;
            for (const auto& [setting, ds] : data)
                given[toPyStr(setting)] = pluginData(*ds);
            return pluginResults(nb::borrow<nb::tuple>(driverFunction("plugin_calculate")(
                toPyStr(name), fromVariant(settings), given, toPyStr(packagesDir()))));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
    }

    PluginRead readWithPlugin(const QString& name, const QString& filename,
                              const QString& encoding, const QVariantMap& settings) override {
        addWaitingPlugins();
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        try {
            const PluginRunning running;
            const PluginMark mark(toQString(driverFunction("plugin_path")(toPyStr(name))));
            return pluginResults(nb::borrow<nb::tuple>(driverFunction("plugin_read")(
                toPyStr(name), toPyStr(filename), toPyStr(encoding), fromVariant(settings),
                toPyStr(packagesDir()))));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
    }

    UserPlugin userPlugin(const QString& path, PluginRun run) override {
        UserPlugin out;
        out.path = path;
        if (!initialize(&out.problem))
            return out;
        addWaitingPlugins();
        QVariantList p;
        {
            nb::gil_scoped_acquire gil;
            try {
                std::optional<PluginRunning> running;
                std::optional<PluginMark> mark;
                if (run != PluginRun::No) {
                    running.emplace();
                    mark.emplace(path);
                }
                pySequence(toVariant(driverFunction("plugin_about")(
                               toPyStr(path), run != PluginRun::No, run == PluginRun::Again,
                               toPyStr(packagesDir()))),
                           &p);
            } catch (const nb::python_error& e) {
                out.problem = QString::fromUtf8(e.what());
                return out;
            } catch (const Error& e) {
                out.problem = e.message();
                return out;
            }
        }
        out.id = p.value(0).toString();
        out.name = p.value(1).toString();
        out.version = p.value(2).toString();
        out.problem = p.value(3).toString();
        out.traceback = p.value(4).toString();
        out.command = p.value(5).toString();
        QVariantList readers;
        pySequence(p.value(6), &readers);
        for (const QVariant& entry : readers) {
            QVariantList r, extensions, settings;
            pySequence(entry, &r);
            ImportPluginInfo info;
            info.name = r.value(0).toString();
            info.title = r.value(1).toString();
            info.author = out.name;
            info.description = r.value(2).toString();
            pySequence(r.value(3), &extensions);
            for (const QVariant& e : extensions)
                info.extensions << e.toString();
            pySequence(r.value(4), &settings);
            for (const QVariant& s : settings)
                info.fields.push_back(userField(s));
            out.readers.push_back(std::move(info));
        }
        QVariantList operations;
        pySequence(p.value(7), &operations);
        for (const QVariant& entry : operations) {
            QVariantList o;
            pySequence(entry, &o);
            out.operations.push_back(
                {o.value(0).toString(), o.value(1).toString(), o.value(2).toString()});
        }
        return out;
    }

    void setUserPlugins(const QStringList& paths) override {
        setPluginFiles(paths);
        if (Py_IsInitialized())
            addWaitingPlugins();
    }

    void stopCancelledPlugins() override {
        {
            const std::lock_guard<std::mutex> guard(pluginRuns().mutex);
            if (pluginRuns().flags.empty())
                return;
        }
        // (not waited for: a call into C may keep the GIL for long)
        std::thread([] {
            nb::gil_scoped_acquire gil;
            const std::lock_guard<std::mutex> guard(pluginRuns().mutex);
            for (const auto& [thread, flag] : pluginRuns().flags)
                if (*flag)
                    PyThreadState_SetAsyncExc(thread, PyExc_KeyboardInterrupt);
        }).detach();
    }

    std::vector<PluginInfo> datasetPlugins() override {
        return pluginList("dataset_plugin_list");
    }

    std::vector<PluginInfo> toolsPlugins() override { return pluginList("tools_plugin_list"); }

    QStringList toolsPlugin(Document& doc, const QString& name,
                            const QVariantMap& fields) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        // the plugin's commands act on the document, as typed in the console
        ScriptRunner runner(doc, ScriptRunner::Live{});
        runner.allowFiles();
        QScopedValueRollback<ScriptRunner*> context(g_runner, &runner);
        nb::list commands;
        for (const QString& c : ScriptRunner::knownCommands())
            commands.append(toPyStr(c));
        doc.applyBatch(name, [&] {
            try {
                auto problem = driverFunction("tools_plugin")(toPyStr(name), fromVariant(fields),
                                                              commands);
                if (!problem.is_none())
                    throw Error(toQString(problem));
            } catch (const nb::python_error& e) {
                throw Error(QString::fromUtf8(e.what()));
            }
        });
        return runner.takeWarnings();
    }

private:
    std::vector<BuiltInName> m_builtIns;
    // What plugins.py read() and calculate() return
    static PluginRead pluginResults(const nb::tuple& r) {
        if (const QString problem = toQString(r[0]); !problem.isEmpty())
            throw PluginError(problem, toQString(r[6]));
        PluginRead out;
        for (nb::handle h : nb::borrow<nb::list>(r[1])) {
            const nb::tuple t = nb::borrow<nb::tuple>(h);
            const QString key = toQString(t[0]), kind = toQString(t[1]);
            if (kind == QLatin1String("value")) {
                const nb::tuple v = nb::borrow<nb::tuple>(t[2]);
                out.values[key] = {toQString(v[0]), toQString(v[1]), toQString(v[2])};
            } else {
                out.datasets[key] = pluginValues(kind, t[2]);
            }
            if (DataAttributes a{toQString(t[3]), toQString(t[4]), {}}; !a.isEmpty())
                out.attributes[key] = a;
        }
        out.settings = toVariant(r[2]).toMap();
        for (nb::handle h : nb::borrow<nb::list>(r[3]))
            out.warnings << toQString(h);
        out.version = toQString(r[4]);
        out.sha256 = toQString(r[5]);
        return out;
    }

    // Data of the document for a plugin: (kind, values), as pluginValues()
    // takes them
    static nb::object pluginData(const Dataset& ds) {
        const auto array = [](const Column& c, qsizetype rows = -1) -> nb::object {
            nb::list shape;
            if (rows >= 0)
                shape.append(rows);
            shape.append(rows > 0 ? qsizetype(c.size()) / rows : qsizetype(c.size()));
            return nb::make_tuple(nb::bytes(c.data(), c.size() * sizeof(double)), shape);
        };
        const auto maybe = [&](const std::optional<Column>& c) -> nb::object {
            return c ? array(*c) : nb::none();
        };
        if (const auto* t = dynamic_cast<const DatasetText*>(&ds)) {
            nb::list texts;
            for (const QString& s : t->data())
                texts.append(toPyStr(s));
            return nb::make_tuple("text", texts);
        }
        if (const auto* d = dynamic_cast<const Dataset2D*>(&ds)) {
            Column flat;
            for (const Column& row : d->rows())
                flat.insert(flat.end(), row.begin(), row.end());
            const auto range = [](const Dataset2D::Axis& a) -> nb::object {
                return a.range ? nb::object(nb::make_tuple(a.range->first, a.range->second))
                               : nb::none();
            };
            return nb::make_tuple(
                "2d", nb::make_tuple(array(flat, qsizetype(d->rows().size())), range(d->xAxis()),
                                     range(d->yAxis()), maybe(d->xAxis().edge),
                                     maybe(d->yAxis().edge), maybe(d->xAxis().cent),
                                     maybe(d->yAxis().cent)));
        }
        if (const auto* d = dynamic_cast<const Dataset1D*>(&ds))
            return nb::make_tuple("1d", nb::make_tuple(array(d->data()), maybe(d->serr()),
                                                       maybe(d->perr()), maybe(d->nerr())));
        throw Error(QStringLiteral("this kind of dataset cannot be given to a plugin"));
    }

    // A setting of an operation of the user's, as userField() has a reader's
    static PluginField operationField(const QVariant& setting) {
        QVariantList s;
        pySequence(setting, &s);
        const QString kind = s.value(0).toString();
        const QVariantMap options = s.value(4).toMap();
        PluginField f;
        f.name = s.value(1).toString();
        f.descr = s.value(2).toString();
        f.defaultValue = s.value(3);
        const auto limits = [&] {
            for (const auto& [ours, theirs] : {std::pair("min", "minval"), std::pair("max", "maxval")})
                if (const QVariant v = options.value(QLatin1String(ours)); !v.isNull())
                    f.options[QLatin1String(theirs)] = v;
        };
        if (kind == QLatin1String("integer")) {
            f.type = QStringLiteral("FieldInt");
            limits();
        } else if (kind == QLatin1String("number")) {
            f.type = QStringLiteral("FieldFloat");
            limits();
        } else if (kind == QLatin1String("switch")) {
            f.type = QStringLiteral("FieldBool");
        } else if (kind == QLatin1String("choice")) {
            f.type = QStringLiteral("FieldCombo");
            f.options = {{QStringLiteral("items"), options.value(QStringLiteral("items"))},
                         {QStringLiteral("editable"), false}};
        } else if (kind == QLatin1String("textlist")) {
            f.type = QStringLiteral("FieldTextMulti");
        } else if (kind == QLatin1String("data")) {
            f.type = QStringLiteral("FieldData");
        } else if (kind == QLatin1String("data2d")) {
            f.type = QStringLiteral("FieldDataset");
            f.options[QStringLiteral("dims")] = 2;
        } else if (kind == QLatin1String("textdata")) {
            f.type = QStringLiteral("FieldDataset");
            f.options[QStringLiteral("datatype")] = QStringLiteral("text");
        } else {
            f.type = QStringLiteral("FieldText");
        }
        return f;
    }

    // A setting of a user's reader: (kind, name, label, default, options)
    static ImportPluginField userField(const QVariant& setting) {
        using Kind = ImportPluginField::Kind;
        QVariantList s;
        pySequence(setting, &s);
        const QString kind = s.value(0).toString();
        const QVariantMap options = s.value(4).toMap();
        ImportPluginField f;
        f.name = s.value(1).toString();
        f.descr = s.value(2).toString();
        f.defaultValue = s.value(3);
        if (kind == QLatin1String("integer")) {
            f.kind = Kind::Int;
            const auto limit = [&](const char* name, int none) {
                const QVariant v = options.value(QLatin1String(name));
                return v.isNull()
                           ? none
                           : int(std::clamp<qlonglong>(v.toLongLong(),
                                                       std::numeric_limits<int>::min(),
                                                       std::numeric_limits<int>::max()));
            };
            f.minimum = limit("min", std::numeric_limits<int>::min());
            f.maximum = limit("max", std::numeric_limits<int>::max());
        } else if (kind == QLatin1String("number")) {
            f.kind = Kind::Float;
        } else if (kind == QLatin1String("switch")) {
            f.kind = Kind::Bool;
        } else if (kind == QLatin1String("choice")) {
            f.kind = Kind::Combo;
            QVariantList items;
            pySequence(options.value(QStringLiteral("items")), &items);
            for (const QVariant& i : items)
                f.items << i.toString();
        } else if (kind == QLatin1String("textlist")) {
            f.kind = Kind::TextMulti;
        }
        return f;
    }

    std::vector<PluginInfo> pluginList(const char* function) {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QVariantList list;
        try {
            list = toVariant(driverFunction(function)()).toList();
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        std::vector<PluginInfo> out;
        for (const QVariant& entry : list) {
            QVariantList p;
            pySequence(entry, &p);
            PluginInfo info;
            info.name = p.value(0).toString();
            QVariantList menu;
            pySequence(p.value(1), &menu);
            for (const QVariant& m : menu)
                info.menu << m.toString();
            info.descriptionShort = p.value(2).toString();
            info.descriptionFull = p.value(3).toString();
            info.author = p.value(4).toString();
            info.hasParameters = p.value(5).toBool();
            QVariantList fields;
            pySequence(p.value(6), &fields);
            info.problem = p.value(7).toString();
            for (const QVariant& fv : fields) {
                QVariantList f;
                pySequence(fv, &f);
                PluginField field;
                field.type = f.value(0).toString();
                field.name = f.value(1).toString();
                field.descr = f.value(2).toString();
                field.defaultValue = f.value(3);
                field.options = f.value(4).toMap();
                field.row = f.value(5).toInt();
                field.column = f.value(6).toInt();
                info.fields.push_back(std::move(field));
            }
            out.push_back(std::move(info));
        }
        return out;
    }

public:
    PluginResult datasetPlugin(const Document& doc, const QString& name,
                               const QVariantMap& fields, bool compute,
                               QStringList& log) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);

        const nb::list names = expressionNames(doc);
        nb::tuple r;
        try {
            r = nb::borrow<nb::tuple>(driverFunction("dataset_plugin")(
                toPyStr(name), fromVariant(fields), compute, names,
                customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[3].is_none())
            throw Error(toQString(r[3]));
        PluginResult out;
        out.fields = toVariant(r[1]).toMap();
        for (nb::handle h : nb::borrow<nb::list>(r[2])) {
            const nb::tuple o = nb::borrow<nb::tuple>(h);
            PluginOutput po;
            po.name = toQString(o[0]);
            po.kind = toQString(o[1]);
            if (po.kind == QLatin1String("constant")) {
                if (!o[2].is_none()) {
                    const nb::tuple texts = nb::borrow<nb::tuple>(o[2]);
                    po.text = toQString(texts[0]);
                    po.error = toQString(texts[1]);
                }
            } else if (!o[2].is_none()) {
                try {
                    po.values = pluginValues(po.kind, o[2]);
                } catch (const Error& e) {
                    log << QStringLiteral("Dataset '%1' from plugin '%2': %3")
                               .arg(po.name, name, e.message());
                }
            }
            out.outputs.push_back(std::move(po));
        }
        return out;
    }

    Grid evaluate2D(const Document& doc, const QString& kind, const QVariantList& args,
                    QStringList& log) override {
        QString error;
        if (!initialize(&error))
            throw Error(QStringLiteral("Python is not available: %1").arg(error));
        nb::gil_scoped_acquire gil;
        QScopedValueRollback<const Document*> context(g_evalDoc, &doc);

        const nb::list names = expressionNames(doc);
        nb::tuple r;
        try {
            r = nb::borrow<nb::tuple>(driverFunction("evaluate2d")(
                toPyStr(kind), fromVariant(args), names,
                customList(doc, Document::CustomKind::Import),
                customList(doc, Document::CustomKind::Definition), doc.isTrusted()));
        } catch (const nb::python_error& e) {
            throw Error(QString::fromUtf8(e.what()));
        }
        for (nb::handle h : nb::borrow<nb::list>(r[0]))
            if (!log.contains(toQString(h)))
                log << toQString(h);
        if (!r[5].is_none())
            throw Error(toQString(r[5]));
        Grid g;
        const nb::tuple data = nb::borrow<nb::tuple>(r[1]);
        const nb::bytes b = nb::borrow<nb::bytes>(data[0]);
        const auto rows = nb::cast<size_t>(data[1]);
        const auto cols = nb::cast<size_t>(data[2]);
        const auto* v = reinterpret_cast<const double*>(b.c_str());
        for (size_t i = 0; i < rows; ++i)
            g.rows.emplace_back(v + i * cols, v + (i + 1) * cols);
        auto range = [](nb::handle h) -> std::optional<Dataset2D::Range> {
            if (h.is_none())
                return std::nullopt;
            const nb::tuple t = nb::borrow<nb::tuple>(h);
            return Dataset2D::Range{nb::cast<double>(t[0]), nb::cast<double>(t[1])};
        };
        g.xrange = range(r[2]);
        g.yrange = range(r[3]);
        for (nb::handle h : nb::borrow<nb::list>(r[4]))
            g.substituted << toQString(h);
        return g;
    }
};

} // namespace

void installExpressionEvaluator() {
    static PythonEvaluator evaluator;
    setExpressionEvaluator(&evaluator);
}

bool initializeInProcess(QString* error) {
    State& s = state();
    std::call_once(s.once, [&s] {
        try {
            // the internal module, which an embedded interpreter has built
            // in: made here and put in sys.modules (single- or multi-phase
            // initialisation)
            PyObject* made = PyInit__feusz();
            if (!made)
                throw nb::python_error();
            nb::object module;
            if (PyObject_TypeCheck(made, &PyModuleDef_Type)) {
                auto* def = reinterpret_cast<PyModuleDef*>(made);
                nb::object spec = nb::module_::import_("importlib.machinery")
                                      .attr("ModuleSpec")("_feusz", nb::none());
                module = nb::steal(PyModule_FromDefAndSpec(def, spec.ptr()));
                if (!module.is_valid() || PyModule_ExecDef(module.ptr(), def) != 0)
                    throw nb::python_error();
            } else {
                module = nb::steal(made);
            }
            nb::module_::import_("sys").attr("modules")["_feusz"] = module;
            loadDriver(s);
        } catch (const nb::python_error& e) {
            s.error = QString::fromUtf8(e.what());
        }
    });
    if (!s.ok && error)
        *error = s.error;
    return s.ok;
}

ScriptedDocument::ScriptedDocument()
    : doc(std::make_unique<Document>()),
      runner(std::make_unique<ScriptRunner>(*doc, ScriptRunner::Live{})) {
    // (plan D22) made by the calling program, which has all rights already
    doc->setTrusted(true);
    runner->allowPlugins();
}

namespace {

// Problems that did not stop a command, as warnings at the line of the
// program that called feusz.Document's method
void warnPython(const QStringList& warnings) {
    for (const QString& w : warnings)
        if (PyErr_WarnEx(PyExc_RuntimeWarning, w.toUtf8().constData(), 2) < 0)
            throw nb::python_error();
}

} // namespace

nb::class_<ScriptedDocument> bindDocument(nb::module_& m) {
    // Veusz embed.py's Node classes, as documents have them (nodes.py)
    m.def("_nodes", [] { return driverFunction("_nodes")(); });
    m.def("_load_plugin", [](nb::str file) {
        QString id;
        if (const QString problem = addPluginFile(toQString(file), &id); !problem.isEmpty())
            throw Error(QStringLiteral("Could not load the plugin %1: %2")
                            .arg(toQString(file), problem));
        QStringList readers;
        if (const QString problem = loadPlugin(id, &readers); !problem.isEmpty())
            throw Error(QStringLiteral("Could not load the plugin %1: %2")
                            .arg(toQString(file), problem));
        return fromVariant(readers);
    });
    return nb::class_<ScriptedDocument>(m, "Document")
        .def(nb::init<>())
        .def("call",
             [](ScriptedDocument& d, nb::str name, nb::tuple args, nb::dict kwargs) {
                 d.runner->takeWarnings(); // (of a command that then failed)
                 nb::object result = runCommand(*d.runner, name, args, kwargs, 0);
                 warnPython(d.runner->takeWarnings());
                 return result;
             })
        .def("save",
             [](ScriptedDocument& d, nb::str filename, nb::str format, bool withData) {
                 // (as the application saves; mode: Veusz Save()'s)
                 const QString file = toQString(filename);
                 const QString mode = toQString(format);
                 saveDocumentFile(*d.doc, file,
                                  mode == QLatin1String("fsz")    ? SaveFormat::Text
                                  : mode == QLatin1String("hdf5") ? SaveFormat::Hdf5
                                                                  : SaveFormat::ByName,
                                  withData ? LinkedData::Embedded : LinkedData::Linked);
             })
        // (feusz/data.py)
        .def("entry",
             [](ScriptedDocument& d, nb::str path) -> nb::object {
                 const QVariantMap entry = dataEntry(*d.doc, datapath::canonical(toQString(path)));
                 return entry.isEmpty() ? nb::object(nb::none()) : fromVariant(entry);
             })
        .def("children",
             [](ScriptedDocument& d, nb::str folder) {
                 QStringList names;
                 for (const DataNode& n : dataChildren(*d.doc, datapath::canonical(toQString(folder))))
                     if (const QString name = n.path.section(u'/', -1); !names.contains(name))
                         names << name;
                 return fromVariant(names);
             })
        .def("wipe",
             [](ScriptedDocument& d) {
                 // (as a new document)
                 ScriptedDocument fresh;
                 fresh.doc->setTrusted(d.doc->isTrusted());
                 d.doc.swap(fresh.doc);
                 d.runner.swap(fresh.runner);
             })
        .def_prop_ro("trusted", [](ScriptedDocument& d) { return d.doc->isTrusted(); })
        .def("load", [](ScriptedDocument& d, nb::str filename, bool trusted) {
            // (plan D22, D24: the file is trusted, and a Python program in
            // it run, only if the caller says so. Veusz always runs it.)
            auto candidate = std::make_unique<Document>();
            LoadOptions options;
            if (trusted)
                options = loadOptions();
            options.trusted = trusted;
            const LoadResult r = loadDocumentFile(*candidate, toQString(filename), options);
            if (!r.ok && r.needsTrustedPython && !trusted)
                throw Error(QStringLiteral("%1, which is not run unless you trust it. If you do, "
                                           "use Load(filename, trusted=True)")
                                .arg(r.error));
            if (!r.ok)
                throw Error(r.error);
            auto runner = std::make_unique<ScriptRunner>(*candidate, ScriptRunner::Live{});
            runner->allowPlugins(); // (for what the program asks for)
            d.doc.swap(candidate);
            d.runner.swap(runner);
            warnPython(r.sources + r.warnings);
        });
}

bool initialize(QString* error) {
    State& s = state();
    std::call_once(s.once, [&s] { start(s); });
    if (!s.ok && error)
        *error = s.error;
    return s.ok;
}

void setPluginFiles(const QStringList& files) {
    const std::lock_guard<std::mutex> guard(waitingPlugins().mutex);
    waitingPlugins().files = files;
}

QString addPluginFile(const QString& file, QString* id) {
    QString error;
    if (!initialize(&error))
        return QStringLiteral("Python is not available: %1").arg(error);
    addWaitingPlugins();
    nb::gil_scoped_acquire gil;
    try {
        const nb::tuple r = nb::borrow<nb::tuple>(driverFunction("plugin_add")(toPyStr(file)));
        if (id)
            *id = toQString(r[0]);
        return toQString(r[1]);
    } catch (const nb::python_error& e) {
        return QString::fromUtf8(e.what());
    }
}

QString loadPlugin(const QString& id, QStringList* readers) {
    QString error;
    if (!initialize(&error))
        return QStringLiteral("Python is not available: %1").arg(error);
    nb::gil_scoped_acquire gil;
    try {
        const PluginMark mark(
            toQString(driverFunction("plugin_path")(toPyStr(id + QLatin1Char(':')))));
        const nb::tuple r = nb::borrow<nb::tuple>(
            driverFunction("plugin_load")(toPyStr(id), toPyStr(packagesDir())));
        if (readers)
            for (nb::handle h : nb::borrow<nb::list>(r[0]))
                *readers << toQString(h);
        return toQString(r[1]);
    } catch (const nb::python_error& e) {
        return QString::fromUtf8(e.what());
    }
}

void setColorFunctions(ColorFunctions functions) { colorFunctions() = std::move(functions); }

QString diagnostics() {
    QString error;
    if (!initialize(&error))
        return QStringLiteral("Python is not available: %1").arg(error);
    nb::gil_scoped_acquire gil;
    try {
        return toQString(driverFunction("diagnostics")()) +
               QStringLiteral("\nyour own packages: %1%2")
                   .arg(QDir::toNativeSeparators(userPackagesDir()),
                        QFileInfo(userPackagesDir()).isDir() ? QString()
                                                             : QStringLiteral(" (none yet)"));
    } catch (const nb::python_error& e) {
        return QString::fromUtf8(e.what());
    }
}

LoadResult runCommandScript(Document& doc, const QString& text, const QString& filename,
                            const QString& directory) {
    LoadResult r;
    r.needsTrustedPython = true;
    QString error;
    if (!initialize(&error)) {
        r.error = QStringLiteral("Python is not available: %1").arg(error);
        return r;
    }
    nb::gil_scoped_acquire gil;
    ScriptRunner runner(doc, directory, true);
    // the user agreed to run the document: its expressions are trusted too
    doc.setTrusted(true);
    QScopedValueRollback<ScriptRunner*> context(g_runner, &runner);

    nb::object failure;
    try {
        nb::list commands;
        for (const QString& c : ScriptRunner::knownCommands())
            commands.append(toPyStr(c));
        failure = driverFunction("run")(toPyStr(text), toPyStr(filename), commands);
    } catch (const nb::python_error& e) {
        r.error = QString::fromUtf8(e.what());
        runner.abort();
        doc.setTrusted(false);
        return r;
    }
    if (!failure.is_none()) {
        const nb::tuple t = nb::borrow<nb::tuple>(failure);
        r.errorLine = nb::cast<int>(t[1]);
        r.error = QStringLiteral("Line %1: %2").arg(r.errorLine).arg(toQString(t[0]));
        r.details = toQString(t[2]);
        runner.abort();
        doc.setTrusted(false);
        return r;
    }
    runner.finish(r);
    return r;
}

// --------------------------------------------------------------------------
// Console

// Impl holds nanobind's objects, whose types are hidden: so is Impl (GCC
// -Wattributes otherwise)
#if defined(__GNUC__) && !defined(_WIN32)
#define FEUSZ_HIDDEN __attribute__((visibility("hidden")))
#else
#define FEUSZ_HIDDEN
#endif

struct FEUSZ_HIDDEN Console::Impl {
    // (Python objects: made and released with the GIL held; kept by what
    // runs, which may outlive the console)
    struct Python {
        nb::object env, commands;
        ~Python() {
            nb::gil_scoped_acquire gil;
            env.reset();
            commands.reset();
        }
    };
    Document* doc;
    std::unique_ptr<ScriptRunner> runner;
    std::shared_ptr<Python> python; // (null: `error`)
    QString error;
    // what runs
    std::shared_ptr<ConsoleRun> run;
    bool foreign = false; // (it was begun for a document there is no more)
    std::optional<Document::StepGroup> step;
    Output output;
    std::function<void(bool)> finished;
    // (gone with the console: what is still to be called on its thread
    // then does nothing)
    std::shared_ptr<char> there = std::make_shared<char>();

    void serve(const std::shared_ptr<ConsoleRun>& r, int ms);
};

Console::Console(Document& doc) : d(std::make_unique<Impl>()) {
    d->doc = &doc;
    d->runner = std::make_unique<ScriptRunner>(doc, ScriptRunner::Live{});
    d->runner->allowFiles();
    if (!initialize(&d->error)) {
        d->error = QStringLiteral("Python is not available: %1").arg(d->error);
        return;
    }
    nb::gil_scoped_acquire gil;
    auto python = std::make_shared<Impl::Python>();
    nb::list commands;
    for (const QString& c : ScriptRunner::knownCommands())
        commands.append(toPyStr(c));
    python->commands = commands;
    try {
        python->env = driverFunction("console_new")(python->commands);
        d->python = python;
    } catch (const nb::python_error& e) {
        d->error = QString::fromUtf8(e.what());
    }
}

Console::~Console() {
    if (!d->run)
        return;
    // (what it asks for from now on is refused; if it does not end, its
    // thread keeps what it needs)
    d->foreign = true;
    d->output = nullptr;
    d->finished = nullptr;
    stop();
    wait(500);
}

void Console::setDocument(Document& doc) {
    if (d->run) {
        d->foreign = true;
        stop();
    }
    d->doc = &doc;
    d->runner = std::make_unique<ScriptRunner>(doc, ScriptRunner::Live{});
    d->runner->allowFiles();
}

QString Console::startError() const {
    return d->python ? QString() : d->error;
}

bool Console::isComplete(const QString& text) const {
    if (!d->python)
        return true;
    nb::gil_scoped_acquire gil;
    try {
        return nb::cast<bool>(driverFunction("console_complete")(toPyStr(text)));
    } catch (const nb::python_error&) {
        return true;
    }
}

QStringList Console::names(const QString& word) const {
    if (!d->python)
        return {};
    nb::gil_scoped_acquire gil;
    QStringList out;
    try {
        for (nb::handle n : nb::list(driverFunction("console_names")(d->python->env, toPyStr(word))))
            out << toQString(nb::cast<nb::str>(n));
    } catch (const nb::python_error&) {
    }
    return out;
}

QString Console::source(const QString& text) const {
    if (!d->python)
        return text;
    nb::gil_scoped_acquire gil;
    try {
        return toQString(nb::cast<nb::str>(
            driverFunction("console_source")(toPyStr(text), d->python->commands)));
    } catch (const nb::python_error&) {
        return text;
    }
}

QString Console::currentPath() const {
    ScriptStatement s;
    s.isLiteralCall = true;
    s.function = QStringLiteral("CurrentPath");
    try {
        return d->runner->run(s).toString();
    } catch (const Error&) {
        return QStringLiteral("/");
    }
}

bool Console::isRunning() const { return d->run != nullptr; }

void Console::start(const QString& text, Output output, std::function<void(bool)> finished,
                    const QString& filename) {
    const auto refuse = [&](const QString& why) {
        output(why + QLatin1Char('\n'), true);
        finished(false);
    };
    if (!d->python)
        return refuse(startError());
    if (d->run)
        return refuse(QStringLiteral("Something is still running in the console"));
    d->output = std::move(output);
    d->finished = std::move(finished);
    d->foreign = false;
    d->step.emplace(QStringLiteral("console: %1")
                        .arg(filename.isEmpty()
                                 ? text.trimmed().section(QLatin1Char('\n'), 0, 0).left(60)
                                 : QFileInfo(filename).fileName()));
    auto run = std::make_shared<ConsoleRun>();
    d->run = run;
    run->wake = [this, there = std::weak_ptr(d->there), w = std::weak_ptr(run)] {
        if (auto* app = QCoreApplication::instance())
            QMetaObject::invokeMethod(
                app,
                [this, there, w] {
                    if (there.expired())
                        return;
                    if (const auto r = w.lock(); r && r == d->run)
                        d->serve(r, 20);
                },
                Qt::QueuedConnection);
    };
    std::thread([run, python = d->python, text, filename]() mutable {
        bool done = false;
        {
            nb::gil_scoped_acquire gil;
            g_console = run.get();
            run->thread = PyThread_get_thread_ident();
            const auto write = [&run](const QString& t, bool error) {
                nb::gil_scoped_release other;
                std::unique_lock lock(run->mutex);
                // (not faster than it is shown)
                run->answered.wait(lock, [&] { return run->items.size() < 1000 || run->stopping; });
                if (run->stopping && run->items.size() >= 1000)
                    return;
                ConsoleRun::Item item;
                item.text = t;
                item.error = error;
                run->ask(item, lock);
            };
            try {
                nb::object writer = nb::cpp_function(
                    [&write](nb::str s, bool error) { write(toQString(s), error); });
                nb::object running =
                    nb::cpp_function([&run](bool on) { run->interruptible = on; });
                done = nb::cast<bool>(driverFunction("console_run")(
                    python->env, toPyStr(text), python->commands, writer, running,
                    toPyStr(filename)));
            } catch (const nb::python_error& e) {
                run->interruptible = false;
                write(QString::fromUtf8(e.what()) + QLatin1Char('\n'), true);
            }
            g_console = nullptr;
            python.reset();
        }
        std::unique_lock lock(run->mutex);
        run->finished = true;
        run->done = done;
        run->asked.notify_all();
        lock.unlock();
        run->wake();
    }).detach();
}

void Console::Impl::serve(const std::shared_ptr<ConsoleRun>& r, int ms) {
    // (served while its own calls run events: the outer one goes on)
    QElapsedTimer time;
    time.start();
    std::unique_lock lock(r->mutex);
    r->woken = false;
    for (;;) {
        if (r->items.empty()) {
            if (r->finished) {
                lock.unlock();
                if (r != run)
                    return;
                const bool done = r->done;
                const QStringList warnings = foreign ? QStringList() : runner->takeWarnings();
                if (output)
                    for (const QString& w : warnings)
                        output(w + QLatin1Char('\n'), true);
                run.reset();
                step.reset();
                const auto told = std::exchange(finished, nullptr);
                output = nullptr;
                if (told)
                    told(done);
            }
            return;
        }
        if (ms >= 0 && time.elapsed() > ms) {
            const bool told = std::exchange(r->woken, true);
            lock.unlock();
            if (!told)
                r->wake(); // (the window's own events between)
            return;
        }
        ConsoleRun::Item item = std::move(r->items.front());
        r->items.pop_front();
        if (!item.command) {
            // (what was written together, shown together)
            while (!r->items.empty() && !r->items.front().command &&
                   r->items.front().error == item.error && item.text.size() < 20000) {
                item.text += r->items.front().text;
                r->items.pop_front();
            }
            r->answered.notify_all();
            lock.unlock();
            if (output)
                output(item.text, item.error);
            lock.lock();
            continue;
        }
        lock.unlock();
        QVariant result;
        std::exception_ptr failure;
        try {
            if (foreign)
                throw Error(QStringLiteral("The document was closed"));
            const Document::StepGroup::Scope scope(*doc, *step);
            QScopedValueRollback<ScriptRunner*> context(g_runner, runner.get());
            result = runner->run(*item.command);
        } catch (const nb::python_error& e) {
            nb::gil_scoped_acquire gil;
            failure = std::make_exception_ptr(Error(QString::fromUtf8(e.what())));
        } catch (...) {
            failure = std::current_exception();
        }
        lock.lock();
        *item.result = std::move(result);
        *item.failure = failure;
        *item.answered = true;
        r->answered.notify_all();
    }
}

void Console::stop() {
    if (!d->run)
        return;
    const std::shared_ptr<ConsoleRun> run = d->run;
    // (one waiting for the document hears of it; else at its next step)
    {
        std::lock_guard lock(run->mutex);
        run->stopping = true;
        run->told = false;
    }
    run->answered.notify_all();
    // (not waited for here: a call into C may keep the GIL for long)
    std::thread([run] {
        nb::gil_scoped_acquire gil;
        std::lock_guard lock(run->mutex);
        if (run->interruptible && !run->waiting && !run->told)
            PyThreadState_SetAsyncExc(run->thread, PyExc_KeyboardInterrupt);
    }).detach();
}

bool Console::wait(int ms) {
    QElapsedTimer time;
    time.start();
    while (const std::shared_ptr<ConsoleRun> run = d->run) {
        // (it may ask for more without end)
        d->serve(run, ms < 0 ? -1 : int(std::max<qint64>(ms - time.elapsed(), 0)));
        if (d->run != run)
            break;
        const auto there = [&] { return !run->items.empty() || run->finished; };
        std::unique_lock lock(run->mutex);
        if (ms < 0) {
            run->asked.wait(lock, there);
        } else {
            const qint64 left = ms - time.elapsed();
            if (left <= 0)
                return false;
            run->asked.wait_for(lock, std::chrono::milliseconds(left), there);
        }
    }
    return true;
}

bool Console::run(const QString& text, const Output& output) {
    bool done = false;
    start(text, output, [&done](bool ok) { done = ok; });
    wait();
    return done;
}

} // namespace feusz::python
