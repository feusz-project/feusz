// SPDX-License-Identifier: GPL-3.0-or-later
#include "batch.h"

#include "core/document.h"
#include "core/error.h"
#include "core/pluginmark.h"
#include "core/preferences.h"
#include "core/pyrepr.h"
#include "core/reload.h"
#include "core/vszreader.h"
#include "core/vszwriter.h"
#include "mainwindow.h"
#include "render/colormap.h"
#include "render/fit.h"
#include "render/renderer.h"
#include "render/style.h"
#include "userplugins.h"

#ifdef FEUSZ_WITH_PYTHON
#include "python/runtime.h"
#endif

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaType>
#include <QStandardPaths>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>

namespace feusz::app {

void installDrawing() {
    static bool done = false;
    if (done)
        return;
    done = true;
#ifdef FEUSZ_WITH_PYTHON
    python::installExpressionEvaluator();
    // (Qt's QColor for the tools plugins)
    python::setColorFunctions(
        {[](const QString& text) -> std::optional<std::array<int, 7>> {
             const QColor c = QColor::fromString(text);
             if (!c.isValid())
                 return std::nullopt;
             return std::array<int, 7>{c.red(),    c.green(),         c.blue(), c.alpha(),
                                       c.hsvHue(), c.hsvSaturation(), c.value()};
         },
         [](int h, int s, int v) { return QColor::fromHsv(h, s, v).name(); }});
#endif
    render::installColormapProvider();
    render::registerWidgetActions();
    registerExportCommand(exportCommand);
}

namespace {

// Python's bool and int (bool is an int there)
bool isInteger(const QVariant& v) {
    const int t = v.typeId();
    return t == QMetaType::LongLong || t == QMetaType::Bool;
}

bool isNumber(const QVariant& v) {
    return isInteger(v) || v.typeId() == QMetaType::Double;
}

// Python's truth of a literal, or nullopt if it is not a bool or number
std::optional<bool> truth(const QVariant& v) {
    if (!isNumber(v))
        return std::nullopt;
    return v.toDouble() != 0;
}

} // namespace

namespace {

// Export()'s arguments after the first, the file name
std::optional<BatchExport> exportArguments(const std::vector<ScriptArg>& args, QString& error) {
    BatchExport out;
    // Veusz CommandInterface.Export()'s arguments after the file name
    static const std::array<const char*, 9> names = {"color",     "page",    "dpi",
                                                     "antialias", "quality", "backcolor",
                                                     "pdfdpi",    "svgdpi",  "svgtextastext"};
    QStringList given;
    bool named = false;
    for (size_t i = 1; i < args.size(); ++i) {
        const ScriptArg& a = args[i];
        QString name = a.keyword;
        named = named || !name.isEmpty();
        if (name.isEmpty()) {
            // (as Python)
            if (named) {
                error = QStringLiteral("Invalid export options: a value without a name "
                                       "follows a named one");
                return std::nullopt;
            }
            if (i - 1 >= names.size()) {
                error = QStringLiteral("Invalid export options: too many values");
                return std::nullopt;
            }
            name = QString::fromLatin1(names[i - 1]);
        }
        if (given.contains(name)) {
            error = QStringLiteral("Invalid export options: %1 is given twice").arg(name);
            return std::nullopt;
        }
        given << name;
        const QVariant& v = a.value;
        const auto wrong = [&](const char* what) {
            error = QStringLiteral("Invalid export option %1=%2: %3")
                        .arg(name, pyRepr(v), QString::fromLatin1(what));
            return std::nullopt;
        };
        if (name == QLatin1String("color")) {
            const auto t = truth(v);
            if (!t)
                return wrong("not True or False");
            // (Veusz: grey scale output)
            if (!*t)
                return wrong("Feusz does not write grey scale files");
        } else if (name == QLatin1String("page")) {
            // (Veusz: a list of pages, or one page)
            QVariantList items;
            if (isInteger(v))
                items = {v};
            else if (!pySequence(v, &items))
                return wrong("not a page number or a list of them");
            out.pages.clear();
            for (const QVariant& p : items) {
                if (!isInteger(p))
                    return wrong("not a page number or a list of them");
                const auto page = scriptInt(p);
                if (!page || *page < 0)
                    return wrong("page number out of range");
                out.pages.push_back(*page);
            }
        } else if (name == QLatin1String("dpi")) {
            if (!isNumber(v) || !std::isfinite(v.toDouble()) || v.toDouble() <= 0)
                return wrong("not a positive number");
            out.dpi = v.toDouble();
        } else if (name == QLatin1String("strict")) {
            const auto t = truth(v);
            if (!t)
                return wrong("not True or False");
            out.strict = *t;
        } else if (name == QLatin1String("document")) {
            const auto t = truth(v);
            if (!t)
                return wrong("not True or False");
            out.document = *t;
        } else if (name == QLatin1String("antialias")) {
            const auto t = truth(v);
            if (!t)
                return wrong("not True or False");
            out.antialias = *t;
        } else if (name == QLatin1String("quality")) {
            if (!isInteger(v) || v.toLongLong() < 0 || v.toLongLong() > 100)
                return wrong("not a whole number from 0 to 100");
            out.quality = int(v.toLongLong());
        } else if (name == QLatin1String("backcolor")) {
            if (v.typeId() != QMetaType::QString)
                return wrong("not a colour name");
            out.backcolor = v.toString();
        } else if (name == QLatin1String("pdfdpi") || name == QLatin1String("svgdpi")) {
            // (Veusz: the resolution of its PDF and SVG painters; Feusz
            // writes their coordinates exactly, whatever it is)
            if (!isNumber(v) || v.toDouble() <= 0)
                return wrong("not a positive number");
        } else if (name == QLatin1String("svgtextastext")) {
            // (Feusz always writes text in SVG files as text)
            if (!truth(v))
                return wrong("not True or False");
        } else {
            error = QStringLiteral("Unknown export option %1").arg(name);
            return std::nullopt;
        }
    }
    return out;
}

// Pages of `doc` written to `output`, with %PAGE% and such in it to one file
// each if `naming` is so. Returns the problem, if any; `document` names it.
QString exportPages(Document& doc, const QString& document, const QString& output,
                    const BatchExport& how, render::ExportNaming naming, QStringList& warnings) {
    const std::vector<const Widget*> pages = render::pages(doc);
    for (int page : how.pages) {
        if (page < 0 || size_t(page) >= pages.size())
            return QStringLiteral("Could not export %1: it has no page %2 (pages are counted "
                                  "from 0, and it has %3)")
                .arg(document)
                .arg(page)
                .arg(pages.size());
    }
    const auto plan = render::planExport(output, how.pages, pages, naming);
    if (!plan.error.isEmpty())
        return QStringLiteral("Could not export %1 to %2: %3").arg(document, output, plan.error);
    if (how.document && !render::carriesDocument(output))
        return QStringLiteral("Could not export %1 to %2: only PNG and SVG files can have "
                              "the document in them").arg(document, output);
    if (const QStringList old = how.strict ? linksNotRead(doc) : QStringList(); !old.isEmpty())
        return QStringLiteral("%1: %2").arg(document, old.join(QStringLiteral("; ")));
    std::vector<render::DisplayList> lists;
    lists.reserve(how.pages.size());
    for (int page : how.pages) {
        auto result = render::renderPage(doc, *pages[size_t(page)]);
        if (!result.error.isEmpty())
            return result.error;
        if (!result.skippedTypes.isEmpty()) {
            const QString reason = QStringLiteral("%1 page %2: %3")
                                       .arg(document).arg(page)
                                       .arg(result.skippedTypes.join(QStringLiteral("; ")));
            if (how.strict)
                return reason;
            warnings << reason;
        }
        // (drawn, with a problem in the data: not an error, even when strict)
        for (const QString& w : result.warnings)
            warnings << QStringLiteral("%1 page %2: %3").arg(document).arg(page).arg(w);
        lists.push_back(std::move(result.list));
    }
    render::ExportOptions o;
    o.dpi = how.dpi;
    o.antialias = how.antialias;
    o.quality = how.quality;
    o.background = render::DocColors(doc).get(how.backcolor);
    if (!o.background.isValid())
        return QStringLiteral("Could not export %1: %2 is not a colour")
            .arg(document, how.backcolor);
    // (as the export dialog)
    o.title = QFileInfo(document).completeBaseName();
    if (how.document)
        o.document = documentSaveText(doc, QFileInfo(output).absolutePath());
    QString error;
    if (naming == render::ExportNaming::PerPage) {
        for (size_t i = 0; i < lists.size() && error.isEmpty(); ++i)
            error = render::exportList(lists[i], plan.targets[i].files.front(), o);
    } else {
        std::vector<const render::DisplayList*> pointers;
        for (const render::DisplayList& l : lists)
            pointers.push_back(&l);
        error = render::exportLists(pointers, output, o);
    }
    if (!error.isEmpty())
        return QStringLiteral("Could not export %1 to %2: %3").arg(document, output, error);
    return {};
}

} // namespace

std::optional<BatchExport> parseExportOptions(const QStringList& options, QString& error) {
    if (options.isEmpty())
        return BatchExport();
    // Veusz export(): Export(filename, <the options joined by ", ">)
    const QString call = QStringLiteral("Export('', %1)").arg(options.join(QStringLiteral(", ")));
    std::vector<ScriptStatement> statements;
    try {
        statements = parseCommandScript(call);
    } catch (const ScriptSyntaxError& e) {
        error = QStringLiteral("Invalid export options: %1").arg(e.message());
        return std::nullopt;
    }
    if (statements.size() != 1 || !statements.front().isLiteralCall) {
        error = QStringLiteral("Invalid export options: %1 (only names given values, such as "
                               "dpi=300, are allowed)")
                    .arg(options.join(QStringLiteral(", ")));
        return std::nullopt;
    }
    return exportArguments(statements.front().args, error);
}

QStringList exportCommand(Document& doc, const std::vector<ScriptArg>& args) {
    // (the name is the first, or by its keyword: put first)
    std::vector<ScriptArg> given = args;
    const auto name = std::find_if(given.begin(), given.end(), [&](const ScriptArg& a) {
        return a.keyword == QLatin1String("filename") || (&a == &given.front() && a.keyword.isEmpty());
    });
    if (name == given.end() || name->value.typeId() != QMetaType::QString ||
        name->value.toString().isEmpty())
        throw Error(QStringLiteral("Export(): a file name is needed, as text"));
    std::rotate(given.begin(), name, name + 1);
    QString error;
    const auto how = exportArguments(given, error);
    if (!how)
        throw Error(error);
    if (how->pages.empty())
        throw Error(QStringLiteral("Export(): no page to export"));
    const QString file = given.front().value.toString();
    QStringList warnings;
    error = exportPages(doc, doc.fileName().isEmpty() ? QStringLiteral("document") : doc.fileName(),
                        file, *how,
                        render::hasPagePlaceholder(file) ? render::ExportNaming::PerPage
                                                         : render::ExportNaming::Literal,
                        warnings);
    if (!error.isEmpty())
        throw Error(error);
    return warnings;
}

// Not qWarning(): that of a windowed program on Windows goes only to a
// debugger, with much of Qt's own
static void warn(const QString& text) {
    std::fputs(qPrintable(text + QLatin1Char('\n')), stderr);
    std::fflush(stderr);
}

QString exportDocument(const QString& document, const QString& output, const BatchExport& how,
                       bool unsafeMode) {
    installDrawing();
    // as MainWindow::openFile()
    const bool trusted = unsafeMode || MainWindow::isTrustedFile(document);
    auto doc = std::make_unique<Document>();
    LoadOptions options;
    options.trusted = trusted;
    LoadResult r = loadDocumentFile(*doc, document, options);
#ifdef FEUSZ_WITH_PYTHON
    // (plan §6) a Python program is run only if trusted; Veusz' export
    // runs any document as Python
    if (!r.ok && r.needsTrustedPython && trusted)
        r = loadDocumentFile(*doc, document, python::loadOptions());
#endif
    if (!r.ok) {
        QString why = r.error;
        if (r.needsTrustedPython) {
#ifdef FEUSZ_WITH_PYTHON
            why += QStringLiteral(" (it is a Python program: it is run only with --unsafe-mode, "
                                  "or from a trusted folder)");
#else
            why += QStringLiteral(" (this build of Feusz cannot run documents that contain "
                                  "Python code)");
#endif
        }
        return QStringLiteral("Could not open %1: %2").arg(document, why);
    }
    for (const QString& w : r.warnings)
        warn(QStringLiteral("%1: %2").arg(document, w));
    if (how.reload) {
        const ReloadResult read = reloadLinkedDatasets(*doc);
        for (const QString& w : read.warnings)
            warn(QStringLiteral("%1: %2").arg(document, w));
        if (!read.problems.isEmpty() || read.needsConsent())
            return QStringLiteral("Could not read the data of %1 again: %2")
                .arg(document, (read.problems + read.missing + read.changed)
                                   .join(QStringLiteral("; ")));
    } else {
        for (const QString& w : r.sources)
            warn(QStringLiteral("%1: %2. The values saved in the document are used (--reload "
                                "reads the file)").arg(document, w));
    }

    QStringList warnings;
    const QString error =
        exportPages(*doc, document, output, how, render::ExportNaming::Literal, warnings);
    for (const QString& w : std::as_const(warnings))
        warn(w);
    return error;
}

QStringList usePlugins(const QStringList& files, bool none) {
    QStringList problems;
#ifdef FEUSZ_WITH_PYTHON
    setPluginMarkDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
                     QStringLiteral("/Feusz/running-plugins"));
    Preferences& prefs = Preferences::instance();
    const QString key = QStringLiteral("plugins_enabled");
    QStringList enabled = prefs.value(key).toStringList();
    for (const QString& plugin : takeLeftPluginMarks()) {
        const QFileInfo left(plugin);
        const bool was =
            enabled.removeIf([&](const QString& f) { return QFileInfo(f) == left; }) > 0;
        problems << QStringLiteral("Feusz ended while the plugin %1 was running.%2")
                        .arg(QDir::toNativeSeparators(plugin),
                             was ? QStringLiteral(" It is switched off now.") : QString());
        if (was)
            prefs.setValue(key, enabled);
    }
    UserPlugins::instance().start(files, none);
    if (none)
        return problems;
    // (the evaluator is installed with the drawing, later)
    python::setPluginFiles(UserPlugins::instance().enabled());
    for (const QString& file : files)
        if (const QString problem = python::addPluginFile(file); !problem.isEmpty())
            problems << QStringLiteral("Could not load the plugin %1: %2.").arg(file, problem);
#else
    if (!none)
        for (const QString& file : files)
            problems << QStringLiteral("Could not load the plugin %1: this Feusz has no Python.")
                            .arg(file);
#endif
    return problems;
}

} // namespace feusz::app
