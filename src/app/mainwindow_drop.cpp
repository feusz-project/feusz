// SPDX-License-Identifier: GPL-3.0-or-later
// MainWindow: files dropped on the window. Documents are opened, pictures put
// on the page, and data given to the import dialog.
#include "mainwindow.h"

#include "databrowser.h"
#include "importdialog.h"
#include "pageview.h"

#include "core/commandinterface.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/pngembed.h"
#include "core/spec.h"
#include "core/svgembed.h"
#include "core/widget.h"
#include "render/picture.h"

#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace feusz::app {

namespace {

QStringList localFiles(const QMimeData* mime) {
    QStringList out;
    if (mime && mime->hasUrls())
        for (const QUrl& url : mime->urls())
            if (const QString file = url.toLocalFile(); !file.isEmpty())
                out << file;
    return out;
}

bool isDocument(const QString& file) {
    // (Veusz takes .vsz; Feusz opens its own and Veusz' HDF5 ones too)
    static const QStringList types{QStringLiteral("vsz"), QStringLiteral("fsz"),
                                   QStringLiteral("vszh5"), QStringLiteral("fszh5")};
    return types.contains(QFileInfo(file).suffix().toLower());
}

bool isSvgName(const QString& file) {
    return QFileInfo(file).suffix().toLower() == QLatin1String("svg");
}

bool isPicture(const QString& file) {
    // (those of the image widget's file dialog)
    static const QStringList types{QStringLiteral("png"),  QStringLiteral("jpg"),
                                   QStringLiteral("jpeg"), QStringLiteral("bmp"),
                                   QStringLiteral("svg"),  QStringLiteral("tiff"),
                                   QStringLiteral("tif"),  QStringLiteral("gif"),
                                   QStringLiteral("xbm"),  QStringLiteral("xpm")};
    return types.contains(QFileInfo(file).suffix().toLower());
}

// whether a picture has a document in it that can be read
bool holdsDocument(const QString& file) {
    const QString type = QFileInfo(file).suffix().toLower();
    if (type != QLatin1String("png") && type != QLatin1String("svg"))
        return false;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray bytes = f.readAll();
    const EmbeddedDocument d = isPng(bytes)   ? documentFromPng(bytes)
                               : isSvg(bytes) ? documentFromSvg(bytes)
                                              : EmbeddedDocument();
    return d.found && d.error.isEmpty();
}

QString named(const QStringList& files) {
    QStringList names;
    for (const QString& f : files.mid(0, 3))
        names << QFileInfo(f).fileName();
    return names.join(QStringLiteral(", ")) + (files.size() > 3 ? QStringLiteral(", …") : QString());
}

} // namespace

QStringList MainWindow::droppedDocuments(const QMimeData* mime) {
    QStringList out;
    for (const QString& file : localFiles(mime))
        if (isDocument(file))
            out << file;
    return out;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasFormat(DataBrowser::dragMimeType()) && event->source() &&
        event->source()->isWidgetType() &&
        static_cast<QWidget*>(event->source())->window() == window()) {
        if (m_mode == Mode::Plot)
            event->acceptProposedAction();
        return;
    }
    const QStringList files = localFiles(event->mimeData());
    if (std::any_of(files.begin(), files.end(), [](const QString& f) {
            return isDocument(f) || isPicture(f) || ImportDialog::isDataFile(f);
        }))
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event) {
    if (event->mimeData()->hasFormat(DataBrowser::dragMimeType())) {
        // (data_structure.md §5.9) a folder or datasets on the page: what this
        // does is shown and asked
        const QPointF pos =
            m_pageView->mapFromGlobal(QPointF(mapToGlobal(event->position().toPoint())));
        if (!m_pageView->visibleRegion().contains(pos.toPoint()))
            return;
        event->setDropAction(Qt::CopyAction);
        event->accept();
        const QStringList paths =
            QString::fromUtf8(event->mimeData()->data(DataBrowser::dragMimeType()))
                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QTimer::singleShot(0, this,
                           [this, paths, on = m_pageView->widgetAtPos(pos)] { takeData(paths, on); });
        return;
    }
    const QStringList files = localFiles(event->mimeData());
    if (files.isEmpty())
        return;
    // (a copy, where there is a choice: a program that moves files would
    // delete them)
    if (event->possibleActions() & Qt::CopyAction)
        event->setDropAction(Qt::CopyAction);
    event->accept();
    // what is under the pointer, if it is the page
    QString path;
    std::optional<QPointF> at;
    if (m_pageView && m_pageView->isVisible()) {
        const QPoint global = mapToGlobal(event->position().toPoint());
        const QPointF pos = m_pageView->mapFromGlobal(QPointF(global));
        if (m_pageView->visibleRegion().contains(pos.toPoint()))
            if (path = m_pageView->widgetAtPos(pos); !path.isEmpty())
                at = m_pageView->pagePos(pos);
    }
    // (later: the program they come from waits until this returns, and
    // questions may be asked)
    QTimer::singleShot(0, this, [this, files, path, at] { takeFiles(files, path, at); });
}

void MainWindow::takeData(const QStringList& paths, const QString& on) {
    if (QApplication::activeModalWidget())
        return;
    // the graph it is on
    QString graph = on;
    while (!graph.isEmpty() && !graphPaths(QStringLiteral("xy")).contains(graph))
        graph.truncate(std::max(qsizetype(0), graph.lastIndexOf(QLatin1Char('/'))));
    if (paths.size() == 1 && !document()->dataset(paths.first())) {
        putOnGraph(paths.first(), graph);
        return;
    }
    QStringList datasets;
    for (const QString& p : paths) {
        if (document()->dataset(p))
            datasets << p;
        else
            for (const DataNode& n : dataChildren(*document(), p))
                if (n.kind == DataNode::Kind::Dataset)
                    datasets << n.path;
    }
    if (!graph.isEmpty())
        setTarget(graph);
    if (!datasets.isEmpty())
        showPlotDataDialogFor(datasets);
}

void MainWindow::takeFiles(const QStringList& files, const QString& path,
                           std::optional<QPointF> at) {
    // (dropped while a dialog waits for an answer: that one first)
    if (QApplication::activeModalWidget())
        return;
    QStringList documents, pictures, tables, holding, unknown;
    for (const QString& f : files) {
        if (isDocument(f)) {
            documents << f;
        } else if (isPicture(f)) {
            pictures << f;
            if (holdsDocument(f))
                holding << f;
        } else {
            (ImportDialog::isDataFile(f) ? tables : unknown) << f;
        }
    }
    if (documents.isEmpty() && !holding.isEmpty()) {
        QMessageBox box(QMessageBox::Question, tr("Picture with a document - Feusz"),
                        holding.size() == 1
                            ? tr("“%1” holds the document it was made from.").arg(named(holding))
                            : tr("These pictures hold the documents they were made from: %1")
                                  .arg(named(holding)),
                        QMessageBox::Cancel, this);
        box.setObjectName(QStringLiteral("DroppedPicture"));
        auto* open = box.addButton(holding.size() == 1 ? tr("Open the document")
                                                       : tr("Open the documents"),
                                   QMessageBox::AcceptRole);
        open->setObjectName(QStringLiteral("OpenDocument"));
        auto* insert = box.addButton(tr("Insert as a picture"), QMessageBox::ActionRole);
        insert->setObjectName(QStringLiteral("InsertPicture"));
        box.setDefaultButton(open);
        box.exec();
        if (box.clickedButton() == open) {
            documents = holding;
            for (const QString& f : std::as_const(holding))
                pictures.removeAll(f);
        } else if (box.clickedButton() != insert) {
            return;
        }
    }
    if (!documents.isEmpty()) {
        // Veusz dropEvent(): each in a window; the first in this one
        if (!maybeSave())
            return;
        openFile(documents.takeFirst());
        for (const QString& f : std::as_const(documents)) {
            auto* w = new MainWindow;
            w->setAttribute(Qt::WA_DeleteOnClose);
            w->show();
            // (as main() does: once the window is laid out)
            QTimer::singleShot(0, w, [w, f] { w->openFile(f); });
        }
        // (into which document would the others go?)
        unknown += pictures + tables;
    } else {
        if (!pictures.isEmpty())
            insertPictures(pictures, path, at);
        if (!tables.isEmpty()) {
            showImportDialog();
            if (auto* d = findChild<ImportDialog*>())
                d->useFiles(tables);
        }
    }
    if (!unknown.isEmpty())
        statusBar()->showMessage(tr("Not used: %1").arg(named(unknown)), 8000);
}

void MainWindow::insertPictures(const QStringList& files, const QString& path,
                                std::optional<QPointF> at) {
    // (what is typed is finished first, and the page is shown)
    if (!commitEdits())
        return;
    setMode(Mode::Plot);
    if (m_mode != Mode::Plot)
        return;
    Document& doc = *document();
    const auto parentIn = [&](Widget* from) -> Widget* {
        for (Widget* w = from; w; w = w->parent())
            if (doc.spec().isAllowedParent(QStringLiteral("imagefile"), w->typeName()))
                return w;
        return nullptr;
    };
    Widget* parent = path.isEmpty() ? nullptr : parentIn(doc.findWidget(path));
    if (!parent) {
        at.reset();
        parent = parentIn(selectedWidget());
    }
    if (!parent && m_pageView) // (nothing chosen: the page shown)
        parent = parentIn(doc.findWidget(m_pageView->pagePath()));
    if (!parent) {
        showError(tr("There is no page to put the picture on. Add one first."));
        return;
    }
    const QString into = parent->path();
    const std::optional<QRectF> space = m_pageView ? m_pageView->boxOf(into) : std::nullopt;
    QStringList made, unread;
    try {
        doc.applyBatch(QStringLiteral("insert pictures"), [&] {
            CommandInterface& ci = m_session->commands();
            for (const QString& file : files) {
                ci.To(into);
                const QString name =
                    ci.Add(isSvgName(file) ? QStringLiteral("svgfile") : QStringLiteral("imagefile"));
                ci.To(name);
                ci.Set(QStringLiteral("filename"), file);
                const QString widget = into + QLatin1Char('/') + name;
                const render::Picture picture =
                    render::loadPicture(doc, *doc.resolveWidget(nullptr, widget));
                const QSizeF pixels = picture.isNull() ? QSizeF() : picture.bounds().size();
                if (pixels.isEmpty()) {
                    ci.To(into);
                    ci.Remove(name);
                    unread << file;
                    continue;
                }
                if (space && !space->isEmpty()) {
                    // its own size (96 pixels an inch), at most half the space
                    QSizeF size = pixels * 0.75;
                    const QSizeF most = space->size() / 2;
                    if (size.width() > most.width() || size.height() > most.height())
                        size.scale(most, Qt::KeepAspectRatio);
                    // (several are not put on one another)
                    const QPointF centre = at.value_or(space->center()) +
                                           QPointF(12, 12) * double(made.size());
                    const auto fraction = [](double v) { return std::round(v * 1e4) / 1e4; };
                    ci.Set(QStringLiteral("xPos"),
                           fraction((centre.x() - space->left()) / space->width()));
                    ci.Set(QStringLiteral("yPos"),
                           fraction((space->bottom() - centre.y()) / space->height()));
                    ci.Set(QStringLiteral("width"), fraction(size.width() / space->width()));
                    ci.Set(QStringLiteral("height"), fraction(size.height() / space->height()));
                }
                made << widget;
            }
        });
    } catch (const Error& e) {
        showError(e.message());
        return;
    }
    if (!made.isEmpty())
        for (qsizetype i = 0; i < made.size(); ++i)
            selectWidget(made[i], i > 0 ? QStringLiteral("add") : QStringLiteral("new"));
    if (!unread.isEmpty())
        QMessageBox::warning(this, tr("Error - Feusz"),
                             tr("Cannot be read as a picture: %1").arg(named(unread)));
}

} // namespace feusz::app
