// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, knowledge.md §3.1) The main window's bars: the modes on the left with the
// console's button; one toolbar, of one height in every mode, whose middle is
// the mode's commands; the pages and the zoom under the page; and where a
// function, an equation or a result is put ("Add to: page1 / graph2").
#include "mainwindow.h"

#include "analysispane.h"
#include "colorspane.h"
#include "commandsearch.h"
#include "consolewindow.h"
#include "core/analysis.h"
#include "core/commandinterface.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/parts.h"
#include "core/preferences.h"
#include "core/widget.h"
#include "databrowser.h"
#include "datapane.h"
#include "dataeditor.h"
#include "functionspane.h"
#include "icons.h"
#include "insertgroups.h"
#include "pageview.h"
#include "plotdatadialog.h"
#include "shortcutsdialog.h"
#include "uicolors.h"
#include "variablespane.h"

#include <QActionGroup>
#include <QApplication>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QStatusBar>
#include <QTextEdit>
#include <QTimer>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>

namespace feusz::app {

namespace {

constexpr char kInstant[] = "feuszInstantMenu"; // (its button only opens the menu)
// how long its name is kept where the bar is narrow: 1 goes first (else 2)
constexpr char kKeeps[] = "feuszKeepsName";
constexpr char kTold[] = "feuszToldKeys";   // (its status tip as made here: tellKeys())

// the field being typed in, if it has something of its own to undo or redo:
// the buttons then do as the keys, which such a field takes first
bool editText(bool undo) {
    QWidget* w = QApplication::focusWidget();
    if (auto* line = qobject_cast<QLineEdit*>(w)) {
        if (!(undo ? line->isUndoAvailable() : line->isRedoAvailable()))
            return false;
        undo ? line->undo() : line->redo();
        return true;
    }
    QTextDocument* text = nullptr;
    if (auto* e = qobject_cast<QTextEdit*>(w))
        text = e->isReadOnly() ? nullptr : e->document();
    else if (auto* p = qobject_cast<QPlainTextEdit*>(w))
        text = p->isReadOnly() ? nullptr : p->document();
    if (!text || !(undo ? text->isUndoAvailable() : text->isRedoAvailable()))
        return false;
    undo ? text->undo() : text->redo();
    return true;
}

// "/page1/graph2" as "page1 / graph2"
QString shownPath(const QString& path) {
    return path.mid(1).replace(QLatin1Char('/'), QStringLiteral(" / "));
}

} // namespace

QAction* MainWindow::insertActionOf(const QString& type) const {
    for (QAction* a : m_insertActions)
        if (a->data().toString() == type)
            return a;
    return nullptr;
}

QAction* MainWindow::insertMenuAction(const InsertGroup& group) {
    const QString tip = insertText(group.tip);
    auto* a = new QAction(icon(QLatin1String(group.icon)), insertText(group.title), this);
    a->setObjectName(QLatin1String(group.name));
    a->setToolTip(tip);
    a->setStatusTip(tip);
    if (group.parts.size() == 1 && group.parts.first().types.size() == 1) {
        connect(a, &QAction::triggered, this, [this, type = group.parts.first().types.first()] {
            if (QAction* insert = insertActionOf(type))
                insert->trigger();
        });
        return a;
    }
    auto* menu = new QMenu(this);
    menu->setObjectName(QLatin1String(group.name) + QStringLiteral("Items"));
    // (only what can go where the selection is: a function or a 3D one)
    connect(menu, &QMenu::aboutToShow, this, [this, menu, parts = group.parts] {
        menu->clear();
        for (const InsertGroup::Part& part : parts) {
            QList<QAction*> offered;
            for (const QString& t : part.types)
                if (QAction* insert = insertActionOf(t); insert && insert->isEnabled())
                    offered << insert;
            if (offered.isEmpty())
                continue;
            if (part.heading)
                addMenuHeading(menu, insertText(part.heading));
            else if (!menu->isEmpty())
                menu->addSeparator();
            menu->addActions(offered);
        }
        if (menu->isEmpty())
            menu->addAction(tr("Choose a graph first, on the page or in Editing"))
                ->setEnabled(false);
    });
    a->setMenu(menu);
    a->setProperty(kInstant, true);
    return a;
}

void MainWindow::createToolbars() {
    auto named = [this](const char* name) {
        QAction* a = findChild<QAction*>(QLatin1String(name));
        Q_ASSERT_X(a, "MainWindow::createToolbars", name);
        return a;
    };
    // the icons of the menus: Feusz' own, of lines in the text's colour
    const std::pair<const char*, const char*> icons[] = {
        {"FileNew.graph", "feusz-new-graph"},
        {"FileNew.graph3d", "feusz-new-graph3d"},
        {"FileNew.polar", "feusz-new-polar"},
        {"FileNew.ternary", "feusz-new-ternary"},
        {"FileOpen", "feusz-open"},
        {"FileSave", "feusz-save"},
        {"FileSaveAs", "feusz-save-as"},
        {"FilePrint", "feusz-print"},
        {"FileExport", "feusz-export"},
        {"FileClose", "feusz-close"},
        {"FileQuit", "feusz-quit"},
        {"EditUndo", "feusz-undo"},
        {"EditRedo", "feusz-redo"},
        {"EditCut", "feusz-cut"},
        {"EditCopy", "feusz-copy"},
        {"EditCopyAsImage", "feusz-copy-image"},
        {"EditPaste", "feusz-paste"},
        {"EditMoveup", "feusz-up"},
        {"EditMovedown", "feusz-down"},
        {"EditDelete", "feusz-delete"},
        {"EditRename", "feusz-rename"},
        {"EditPrefs", "feusz-preferences"},
        {"EditStylesheet", "feusz-stylesheet"},
        {"ViewPrevPage", "feusz-previous"},
        {"ViewNextPage", "feusz-next"},
        {"ViewSelect", "feusz-select"},
        {"ViewPick", "feusz-pick"},
        {"ViewGraphZoom", "feusz-axes-in"},
        {"ViewGraphZoomOut", "feusz-axes-out"},
        {"ViewGraphRecenter", "feusz-axes-center"},
        {"ViewGraphReset", "feusz-axes-reset"},
        {"ViewFullScreen", "feusz-full-screen"},
        {"InsertFit", "feusz-fit"},
        {"DataImport", "feusz-import"},
        {"DataEdit", "feusz-mode-sheets"},
        {"DataCreate", "feusz-new-dataset"},
        {"DataCreate2D", "feusz-new-dataset2d"},
        {"DataCapture", "feusz-capture"},
        {"DataFilter", "feusz-filter"},
        {"DataHistogram", "feusz-histogram"},
        {"DataReload", "feusz-reload"},
    };
    for (const auto& [name, iconName] : icons)
        named(name)->setIcon(icon(QLatin1String(iconName)));
    const char* zoomIcons[] = {"feusz-zoom-in",
                               "feusz-zoom-out",
                               "feusz-zoom-1",
                               "feusz-zoom-width",
                               "feusz-zoom-height",
                               "feusz-zoom-page"};
    for (qsizetype i = 0; i < m_zoomActions.size(); ++i) {
        m_zoomActions[i]->setIcon(icon(QLatin1String(zoomIcons[i])));
        m_zoomActions[i]->setObjectName(QStringLiteral("ViewZoom%1").arg(i));
    }

    // (the bar's own actions: a button's text and menu are not the menus')
    const auto add = [this](const char* name, const QString& text, const QString& tip,
                            const char* iconName, auto&& slot) {
        auto* a = new QAction(icon(QLatin1String(iconName)), text, this);
        a->setObjectName(QLatin1String(name));
        a->setToolTip(tip);
        a->setStatusTip(tip);
        // (a button takes no focus: what is being typed is not left by it. Undo
        // and Redo are the field's own first)
        const bool own = a->objectName() == QLatin1String("BarUndo") ||
                         a->objectName() == QLatin1String("BarRedo");
        connect(a, &QAction::triggered, this,
                [this, own, slot = std::forward<decltype(slot)>(slot)]() mutable {
                    if (own || commitEdits())
                        slot();
                });
        return a;
    };
    const auto separator = [this] {
        auto* a = new QAction(this);
        a->setSeparator(true);
        return a;
    };
    const auto small = [](QAction* a) { // (its icon says enough)
        a->setPriority(QAction::LowPriority);
        return a;
    };

    // in every mode
    QAction* newDoc = small(add("BarNew", tr("New"), tr("New graph document"), "feusz-new",
                                [named] { named("FileNew.graph")->trigger(); }));
    newDoc->setMenu(findChild<QMenu*>(QStringLiteral("FileNewMenu")));
    m_barUndo = small(add("BarUndo", tr("Undo"), QString(), "feusz-undo", [this] {
        if (!editText(true) && document()->canUndo())
            document()->undo();
    }));
    auto* steps = new QMenu(this);
    steps->setObjectName(QStringLiteral("UndoSteps"));
    connect(steps, &QMenu::aboutToShow, this, [this, steps] {
        // (the last ones; the History pane has all)
        steps->clear();
        const QStringList done = document()->undoDescriptions();
        for (qsizetype i = done.size() - 1; i >= 0 && i >= done.size() - 15; --i)
            steps->addAction(done[i], this, [this, n = done.size() - i] {
                for (qsizetype k = 0; k < n && document()->canUndo(); ++k)
                    document()->undo();
            });
        steps->addSeparator();
        if (auto* history = findChild<QDockWidget*>(QStringLiteral("HistoryDock")))
            steps->addAction(tr("History"), this, [history] {
                history->show();
                history->raise();
            });
    });
    m_barUndo->setMenu(steps);
    m_barRedo = small(add("BarRedo", tr("Redo"), QString(), "feusz-redo", [this] {
        if (!editText(false) && document()->canRedo())
            document()->redo();
    }));
    const auto spare = [](QAction* a) {
        a->setProperty(kKeeps, 1);
        return a;
    };
    const auto main = [](QAction* a) {
        a->setProperty(kKeeps, 3);
        return a;
    };
    const QList<QAction*> always = {newDoc,        small(named("FileOpen")),
                                    small(named("FileSave")), separator(),
                                    m_barUndo,     m_barRedo,
                                    separator(),   small(m_back),
                                    small(m_forward), separator()};
    auto* space = new QWidget(this);
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto* spacer = new QWidgetAction(this);
    spacer->setObjectName(QStringLiteral("BarSpace"));
    spacer->setDefaultWidget(space);
    QAction* exportPage = add("BarExport", tr("Export"), tr("Export the page to a file"),
                              "feusz-export", [named] { named("FileExport")->trigger(); });

    // Plot: what a click does; what is added, from the large to the small;
    // how it is arranged
    QAction *select = named("ViewSelect"), *pick = named("ViewPick");
    select->setIconText(tr("Select"));
    pick->setIconText(tr("Read points"));
    // (a click: the tool for the axes used last; its arrow: the others)
    QAction* range = new QAction(icon(QStringLiteral("feusz-axis-range")), QString(), this);
    range->setObjectName(QStringLiteral("BarAxisRange"));
    range->setCheckable(true);
    auto* rangeMenu = new QMenu(this);
    const QList<QAction*> ranges = {named("ViewGraphZoom"), named("ViewGraphZoomOut"),
                                    named("ViewGraphRecenter"), named("ViewGraphReset")};
    const QStringList rangeNames = {tr("Zoom axes"), tr("Zoom axes out"), tr("Recenter axes"),
                                    tr("Reset axes")};
    connect(rangeMenu, &QMenu::aboutToShow, this, [this, rangeMenu, ranges] {
        rangeMenu->clear();
        qDeleteAll(rangeMenu->findChildren<QMenu*>()); // (the 3D views of before)
        rangeMenu->addActions(ranges);
        if (m_pageView && m_pageView->sceneBox()) {
            rangeMenu->addSeparator();
            addSceneViews(rangeMenu);
        }
    });
    range->setMenu(rangeMenu);
    const auto useRange = [this, range, ranges, rangeNames](qsizetype i) {
        m_rangeTool = ranges[i];
        range->setText(rangeNames[i]);
        range->setToolTip(tr("%1 (not of the page itself)").arg(ranges[i]->statusTip()));
        range->setStatusTip(range->toolTip());
    };
    useRange(0);
    connect(range, &QAction::triggered, this, [this, range] {
        m_rangeTool->trigger();
        range->setChecked(true); // (pressed again: it stays)
    });
    for (qsizetype i = 0; i < ranges.size(); ++i)
        connect(ranges[i], &QAction::toggled, range, [this, range, ranges, useRange, i](bool on) {
            if (on) {
                useRange(i);
                fitBar();
            }
            range->setChecked(std::any_of(ranges.begin(), ranges.end(),
                                          [](const QAction* r) { return r->isChecked(); }));
        });
    // (one of the three, in a frame of their own: what a click on the page
    // does, apart from what the other buttons do at once)
    m_clickModes = new QFrame(this);
    m_clickModes->setObjectName(QStringLiteral("ClickModes"));
    m_clickModes->setAccessibleName(tr("What a click on the page does"));
    auto* clicks = new QHBoxLayout(m_clickModes);
    clicks->setContentsMargins(1, 1, 1, 1);
    clicks->setSpacing(1);
    for (QAction* a : {select, pick, range}) {
        auto* b = new QToolButton(m_clickModes);
        b->setDefaultAction(a);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::TabFocus);
        if (a == range)
            b->setPopupMode(QToolButton::MenuButtonPopup);
        clicks->addWidget(b);
    }
    auto* clickModes = new QWidgetAction(this);
    clickModes->setObjectName(QStringLiteral("BarClickModes"));
    clickModes->setDefaultWidget(m_clickModes);
    // (points of the kind that goes where the selection is)
    m_barXY = add("InsertXY", tr("XY"), QString(), "feusz-xy", [this] {
        for (const char* t : {"xy", "nonorthpoint", "point3d"})
            if (QAction* a = insertActionOf(QLatin1String(t)); a && a->isEnabled()) {
                a->trigger();
                return;
            }
    });
    QList<QAction*> inserts;
    for (const InsertGroup& g : insertGroups()) {
        if (!g.name)
            continue;
        if (g.name == QLatin1String("InsertPlotMenu"))
            inserts << m_barXY; // (the commonest of them, at once)
        inserts << insertMenuAction(g);
    }
    auto* arrange = new QAction(icon(QStringLiteral("feusz-arrange")), tr("Arrange"), this);
    arrange->setObjectName(QStringLiteral("BarArrange"));
    arrange->setToolTip(tr("Line up, space and order the widgets chosen"));
    arrange->setStatusTip(arrange->toolTip());
    arrange->setProperty(kInstant, true);
    auto* arrangeMenu = new QMenu(this);
    connect(arrangeMenu, &QMenu::aboutToShow, this, [this, arrangeMenu, named] {
        arrangeMenu->clear();
        if (auto* all = findChild<QMenu*>(QStringLiteral("EditArrange"))) {
            emit all->aboutToShow(); // (its actions enabled)
            arrangeMenu->addActions(all->actions());
        }
        arrangeMenu->addSeparator();
        arrangeMenu->addActions({m_toFront, m_moveUp, m_moveDown, m_toBack});
        arrangeMenu->addSeparator();
        arrangeMenu->addAction(named("ViewSnapGrid"));
    });
    arrange->setMenu(arrangeMenu);

    // the three modes of parts: where what they give is put
    m_targetButton = new QToolButton(this);
    m_targetButton->setObjectName(QStringLiteral("TargetButton"));
    m_targetButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_targetButton->setPopupMode(QToolButton::InstantPopup);
    m_targetButton->setFocusPolicy(Qt::TabFocus);
    m_targetButton->setAccessibleName(tr("Add to"));
    m_targetButton->setToolTip(
        tr("Choose the graph here; the buttons beside it add to it"));
    m_targetButton->setStatusTip(m_targetButton->toolTip());
    auto* targets = new QMenu(m_targetButton);
    targets->setObjectName(QStringLiteral("TargetMenu"));
    connect(targets, &QMenu::aboutToShow, this, [this, targets] { fillTargets(targets); });
    m_targetButton->setMenu(targets);
    // (a field with its label, before the buttons that use it: only a choice)
    auto* targetField = new QWidget(this);
    auto* tl = new QHBoxLayout(targetField);
    tl->setContentsMargins(6, 0, 4, 0);
    tl->setSpacing(5);
    auto* targetLabel = new QLabel(tr("Add to:"), targetField);
    targetLabel->setObjectName(QStringLiteral("TargetLabel"));
    targetLabel->setBuddy(m_targetButton);
    tl->addWidget(targetLabel);
    tl->addWidget(m_targetButton);
    auto* target = new QWidgetAction(this);
    target->setObjectName(QStringLiteral("BarTarget"));
    target->setDefaultWidget(targetField);

    // Data
    auto* importMenu = new QMenu(this);
    importMenu->addActions({named("DataImport"), named("DataCapture")});
    QAction* import = add("BarImport", tr("Import"), tr("Import data into Feusz"), "feusz-import",
                          [this, named] {
                              // (into the folder that is shown)
                              if (m_mode == Mode::Data)
                                  showImportInto(m_dataPane->folder(),
                                                 !m_dataPane->folder().isEmpty());
                              else
                                  named("DataImport")->trigger();
                          });
    import->setMenu(importMenu);
    QAction* reload = add("BarReload", tr("Reload"), tr("Reload linked datasets"), "feusz-reload",
                          [named] { named("DataReload")->trigger(); });
    QAction* newData =
        add("BarNewData", tr("New data"), tr("New datasets: values, an expression or an operation"),
            "feusz-add", [this] {
                // (the editor's own menu, which shows what is made)
                QWidget* b = m_bar->widgetForAction(findChild<QAction*>(QStringLiteral("BarNewData")));
                m_dataEditor->newMenu()->popup(b ? b->mapToGlobal(QPoint(0, b->height()))
                                                 : QCursor::pos());
            });
    QAction* find = add("BarFind", tr("Find"), tr("Find and replace values"), "feusz-find",
                        [this] {
                            setMode(Mode::Sheets);
                            m_dataEditor->showFind();
                        });
    QMenu* analysis = findChild<QMenu*>(QStringLiteral("AnalysisMenu"));
    QMenu* dataMenu = findChild<QMenu*>(QStringLiteral("DataMenu"));
    m_plotData = add("DataPlot", tr("Plot the chosen…"),
                     tr("Plot the datasets chosen, in a graph there is or a new one"),
                     "feusz-plot-data", [this] { showPlotDataDialog(); });
    dataMenu->addSeparator();
    dataMenu->addAction(find);
    dataMenu->addAction(m_plotData);

    // Data
    QAction* newFolder = add("BarNewFolder", tr("New folder"),
                             tr("A folder for a measurement: its columns, conditions and results"),
                             "feusz-add", [this] {
                                 setMode(Mode::Data);
                                 m_dataPane->newFolder();
                             });
    QAction* newValue = add("BarNewValue", tr("New value"),
                            tr("A condition or another single value in the folder chosen"),
                            "feusz-mode-variables", [this] {
                                setMode(Mode::Data);
                                m_dataPane->newValue();
                            });
    QAction* putOnGraph =
        add("BarPutOnGraph", tr("Put on a graph…"),
            tr("Draw the data of the folder chosen as those of another are drawn"),
            "feusz-plot-data", [this] { this->putOnGraph(m_dataPane->folder()); });
    dataMenu->addSeparator();
    dataMenu->addActions({newFolder, putOnGraph});

    // Variables, Functions, Analysis
    m_showValue = add("VariableLabel", tr("Add to a label"),
                      tr("Write the variable's value in the graph; it follows the variable"),
                      "feusz-label", [this] { showValue(m_variables->current()); });
    m_plotFunction = add("FunctionPlot", tr("Add curve"), tr("Draw the function in the graph"),
                         "feusz-curve", [this] { plotFunction(m_functions->current()); });
    m_showEquation = add("FunctionEquation", tr("Add equation"),
                         tr("Write the equation in the graph; it follows the function"),
                         "feusz-equation", [this] { showEquation(m_functions->current()); });
    m_fitFunction = add("FunctionFit", tr("Fit it to data"),
                        tr("A new fit of this function, in the Analysis mode"), "feusz-fit", [this] {
                            addOperation(QStringLiteral("Fit"),
                                         fitSettings({{QStringLiteral("model"),
                                                       partReference(m_functions->current())}}));
                        });
    m_calculate = add("AnalysisRun", tr("Calculate"),
                      tr("Calculate the operation shown again"), "feusz-calculate",
                      [this] { m_analysis->calculate(); });
    m_calculateAll = add("AnalysisRunAll", tr("Calculate all"),
                         tr("Calculate every operation whose data or settings have changed"),
                         "feusz-calculate-all", [this] { calculateAll(); });
    m_plotCurve = add("AnalysisPlot", tr("Add curve"),
                      tr("Draw the function, the curve or the bars it gives in the graph"), "feusz-curve",
                      [this] {
                          if (const auto plot = m_analysis->plotted())
                              addShown(plot->widget, plot->settings, tr("plot curve"));
                          else if (!m_analysis->components().isEmpty())
                              addShown(QStringLiteral("function"),
                                       {{QStringLiteral("function"),
                                         partReference(m_analysis->curve())},
                                        {QStringLiteral("steps"), AnalysisPane::kPeakSteps}},
                                       tr("plot function"));
                          else
                              plotFunction(m_analysis->curve());
                      });
    m_plotPeaks = add("AnalysisPeaks", tr("Add peaks"),
                      tr("Draw each of the peaks fitted, on the baseline, in the graph"),
                      "feusz-fit-peaks", [this] {
                          QList<ShownSettings> each;
                          for (const QString& part : m_analysis->components())
                              each << ShownSettings{
                                  {QStringLiteral("function"), part},
                                  {QStringLiteral("steps"), AnalysisPane::kPeakSteps},
                                  {QStringLiteral("Line/style"), QStringLiteral("dashed")}};
                          if (!each.isEmpty())
                              addAllShown(QStringLiteral("function"), each, tr("plot peaks"));
                      });
    m_showResults = add("AnalysisSummary", tr("Add results"),
                        tr("Write what it gives in the graph; it follows the operation"),
                        "feusz-results", [this] { showSummary(m_analysis->current()); });
    // (new parts, from every mode)
    auto* newParts = analysis->addMenu(tr("&New"));
    newParts->setObjectName(QStringLiteral("AnalysisNew"));
    newParts->setToolTipsVisible(true);
    const auto newIn = [this, newParts](Mode mode, const char* name, const QString& text) {
        newParts->addAction(text, this, [this, mode] {
            if (!commitEdits())
                return;
            setMode(mode);
            partsPane()->addNew();
        })->setObjectName(QLatin1String(name));
    };
    newIn(Mode::Variables, "NewVariable", tr("Variable"));
    newIn(Mode::Functions, "NewFunction", tr("Function"));
    connect(newParts, &QMenu::aboutToShow, this, [this, newParts] {
        if (newParts->property("feuszFilled").toBool()) {
            m_analysis->addUserKinds(newParts);
            return;
        }
        const qsizetype before = newParts->actions().size();
        for (const AnalysisPane::NewGroup& g : AnalysisPane::newGroups()) {
            if (newParts->property("feuszFilled").toBool())
                return;
            newParts->addSeparator();
            if (g.kinds.isEmpty())
                m_analysis->addOtherKinds(newParts);
            else
                m_analysis->addKinds(newParts, g.kinds);
        }
        // (what is made is shown)
        const std::function<void(const QList<QAction*>&)> shown = [&](const QList<QAction*>& all) {
            for (QAction* a : all) {
                if (a->menu())
                    shown(a->menu()->actions());
                else if (!a->isSeparator())
                    connect(a, &QAction::triggered, this, [this] { setMode(Mode::Analysis); });
            }
        };
        shown(newParts->actions().mid(before));
        m_analysis->ownActions(newParts, before); // (the separators too)
    });
    analysis->addSeparator();
    analysis->addActions({m_calculate, m_calculateAll, separator(), m_plotCurve, m_plotPeaks,
                          m_showResults, separator(), m_plotFunction, m_showEquation, m_fitFunction, separator(),
                          m_showValue});

    const auto of = [&](Mode mode, const QList<QAction*>& own) {
        m_barActions[size_t(mode)] = always + own + QList<QAction*>{spacer, exportPage};
    };
    // new operations, by what they are for
    QList<QAction*> newOperations;
    for (const AnalysisPane::NewGroup& g : AnalysisPane::newGroups()) {
        QAction* a = add(g.name, AnalysisPane::tr(g.title), AnalysisPane::tr(g.tip), g.icon,
                         [this, kinds = g.kinds] {
                             if (kinds.contains(QStringLiteral("Fit")))
                                 fitSelected();
                             else if (kinds.size() == 1)
                                 addOperation(kinds.first());
                         });
        if (g.kinds.size() != 1) {
            auto* menu = new QMenu(this);
            menu->setToolTipsVisible(true);
            connect(menu, &QMenu::aboutToShow, this, [this, menu, kinds = g.kinds] {
                if (kinds.isEmpty())
                    m_analysis->addOtherKinds(menu);
                else
                    m_analysis->addKinds(menu, kinds);
            });
            a->setMenu(menu);
            // (the fit's own button makes the first)
            a->setProperty(kInstant, qstrcmp(g.name, "NewFit") != 0);
        }
        newOperations << a;
    }
    // (white or black on the accent; as the others in the menus)
    for (QAction* a : {m_calculate, m_plotData})
        a->setIconVisibleInMenu(false);

    of(Mode::Plot, QList<QAction*>{clickModes, separator()} + inserts +
                       QList<QAction*>{separator(), spare(arrange), spare(named("EditCopyAsImage")),
                                       separator(), spare(named("InsertFit"))});
    of(Mode::Data, {import, reload, separator(), newFolder, newValue, separator(), putOnGraph});
    of(Mode::Sheets, {import, reload, separator(), newData, separator(), find, separator(), m_plotData});
    of(Mode::Variables, {target, m_showValue});
    of(Mode::Functions, {target, m_plotFunction, m_showEquation, separator(), m_fitFunction});
    of(Mode::Analysis, newOperations + QList<QAction*>{separator(), m_calculate,
                                                       spare(m_calculateAll), separator(), target,
                                                       m_plotCurve, m_plotPeaks, m_showResults});
    of(Mode::Colors, {});
    spare(exportPage);
    for (QAction* a : {m_calculate, m_plotCurve, m_plotPeaks, m_showResults, m_plotData})
        main(a);
    for (QAction* a : std::as_const(inserts))
        for (const char* n : {"InsertPage", "InsertGraphMenu", "InsertAxisMenu", "InsertXY",
                              "InsertPlotMenu"})
            if (a->objectName() == QLatin1String(n))
                main(a);
    for (const QList<QAction*>& all : m_barActions)
        for (QAction* a : all)
            if (a->priority() == QAction::NormalPriority && !a->isSeparator() &&
                !qobject_cast<QWidgetAction*>(a) && !a->property(kKeeps).isValid())
                a->setProperty(kKeeps, 2);
    named("EditCopyAsImage")->setIconText(tr("Copy as image"));
    named("InsertFit")->setIconText(tr("Fit"));

    m_bar = addToolBar(tr("Main toolbar"));
    m_bar->setObjectName(QStringLiteral("MainToolbar"));
    m_bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    // the modes, on a bar at the left (dataset_editor.md E2), named; under
    // them the console's
    m_modeBar = new QToolBar(tr("Modes"), this);
    m_modeBar->setObjectName(QStringLiteral("ModeToolbar"));
    m_modeBar->setMovable(false);
    m_modeBar->setFloatable(false);
    m_modeBar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    addToolBar(Qt::LeftToolBarArea, m_modeBar);
    auto* modes = new QActionGroup(this);
    const auto addMode = [&](Mode mode, const char* name, const char* iconName, const QString& text,
                             const QString& tip, const char* menuAction) {
        QAction* a = m_modeBar->addAction(icon(QLatin1String(iconName)), text);
        a->setObjectName(QLatin1String(name));
        a->setCheckable(true);
        modes->addAction(a);
        connect(a, &QAction::triggered, this, [this, mode] { setMode(mode); });
        // (with its key, which may be the user's)
        QAction* key = named(menuAction);
        const auto tell = [a, key, tip] {
            const QString keys = key->shortcut().toString(QKeySequence::NativeText);
            a->setToolTip(keys.isEmpty() ? tip : QStringLiteral("%1 (%2)").arg(tip, keys));
            a->setStatusTip(a->toolTip());
        };
        connect(key, &QAction::changed, a, tell);
        tell();
        m_modeActions[size_t(mode)] = a;
    };
    addMode(Mode::Plot, "ModePlot", "feusz-mode-plot", tr("Plot"), tr("The page, to plot"),
            "ViewModePlot");
    m_modeBar->addSeparator();
    addMode(Mode::Data, "ModeData", "feusz-mode-data", tr("Data"),
            tr("All data in their folders: where they are from, their conditions and results, "
               "and folders compared"),
            "ViewModeData");
    m_modeBar->addSeparator();
    addMode(Mode::Sheets, "ModeSheets", "feusz-mode-sheets", tr("Sheets"),
            tr("The values of columns and 2D data in a spreadsheet"), "ViewModeSheets");
    addMode(Mode::Variables, "ModeVariables", "feusz-mode-variables", tr("Variables"),
            tr("Single values: constants, results of expressions, texts and dates"),
            "ViewModeVariables");
    addMode(Mode::Functions, "ModeFunctions", "feusz-mode-functions", tr("Functions"),
            tr("Functions, to plot, to use in expressions and to fit"), "ViewModeFunctions");
    addMode(Mode::Analysis, "ModeAnalysis", "feusz-mode-analysis", tr("Analysis"),
            tr("Fits, statistics and other calculations"), "ViewModeAnalysis");
    m_modeBar->addSeparator();
    addMode(Mode::Colors, "ModeColors", "feusz-mode-colors", tr("Colors"),
            tr("Named colors and color maps"), "ViewModeColors");
    m_modeActions[size_t(m_mode)]->setChecked(true);
    // (marks at the corners of the buttons, by shape and not only colour)
    const auto badge = [this](QAction* a, const char* name) {
        auto* b = new QLabel(QStringLiteral("!"), m_modeBar->widgetForAction(a));
        b->setObjectName(QLatin1String(name));
        b->setProperty("feuszBadge", true);
        b->setAlignment(Qt::AlignCenter);
        b->hide();
        b->parentWidget()->installEventFilter(this);
        return b;
    };
    m_staleBadge = badge(m_modeActions[size_t(Mode::Analysis)], "AnalysisBadge");
    m_variablesBadge = badge(m_modeActions[size_t(Mode::Variables)], "VariablesBadge");
    auto* below = new QWidget(m_modeBar);
    below->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_modeBar->addWidget(below);
    if (auto* console = findChild<QAction*>(QStringLiteral("ViewConsole"))) {
        console->setIcon(icon(QStringLiteral("feusz-console")));
        m_modeBar->addSeparator();
        m_modeBar->addAction(console);
        m_consoleBadge = badge(console, "ConsoleBadge");
        m_consoleBadge->setProperty("feuszError", true);
        m_consoleBadge->setText(QStringLiteral("\u00d7"));
    }

    styleBars();
    setToolbarIconSize(Preferences::instance().value(QStringLiteral("toolbar_size")).toInt());
    fillBar();
    // (plan §8.2) the shortcuts chosen
    ShortcutsDialog::applyShortcuts(this);
    // what the status bar says of a command, with its key
    const std::pair<const char*, const char*> keyOf[] = {
        {"BarNew", "FileNew.graph"}, {"BarExport", "FileExport"}, {"BarImport", "DataImport"},
        {"BarReload", "DataReload"}};
    for (const auto& [button, command] : keyOf)
        tellKeys(named(button), named(command));
    for (QAction* a : findChildren<QAction*>())
        if (!a->isSeparator() && !a->property(kTold).isValid() && !modes->actions().contains(a) &&
            !a->text().isEmpty())
            tellKeys(a, a);
    // (the mouse's own buttons for Back and Forward, wherever it is)
    qApp->installEventFilter(this);
}

void MainWindow::tellKeys(QAction* a, QAction* command) {
    a->setProperty(kTold, QString());
    const auto tell = [a, command] {
        // (the tip given to it since, or the one it had)
        const QString now = a->statusTip(), told = a->property(kTold).toString();
        QString tip = a->property("feuszTip").toString();
        if (now != told || tip.isEmpty())
            tip = now;
        const QString keys = command->shortcut().toString(QKeySequence::NativeText);
        if (tip.isEmpty() && !keys.isEmpty()) {
            // (without the marks of its key in the menu)
            tip = a->text();
            tip.remove(QRegularExpression(QStringLiteral("\\s*\\(&.\\)|&|…")));
        }
        const QString shown =
            keys.isEmpty() || tip.isEmpty() || tip.endsWith(QStringLiteral("(%1)").arg(keys))
                ? tip
                : QStringLiteral("%1 (%2)").arg(tip, keys);
        a->setProperty("feuszTip", tip);
        a->setProperty(kTold, shown);
        if (shown != now)
            a->setStatusTip(shown); // (changed again: the same then)
    };
    connect(command, &QAction::changed, a, tell);
    if (a != command)
        connect(a, &QAction::changed, a, tell);
    tell();
}

void MainWindow::setToolbarIconSize(int size) {
    for (QToolBar* t : findChildren<QToolBar*>(Qt::FindDirectChildrenOnly))
        t->setIconSize(QSize(size, size));
    fitBar();
}

void MainWindow::styleBars() {
    if (!m_modeBar)
        return;
    // (a line and a background, rather than a button pressed in)
    const QString accent = accentColor().name(), edge = edgeColor().name();
    QColor soft = accentColor();
    soft.setAlphaF(0.14f);
    const QString back = QStringLiteral("rgba(%1,%2,%3,%4)")
                             .arg(soft.red()).arg(soft.green()).arg(soft.blue()).arg(soft.alpha());
    m_modeBar->setStyleSheet(
        QStringLiteral("QToolBar#ModeToolbar{border:none;spacing:2px;padding:2px 0}"
                       "QToolBar#ModeToolbar QToolButton{border:none;border-left:3px solid "
                       "transparent;padding:5px 5px 4px 2px;min-width:56px;margin:0}"
                       "QToolBar#ModeToolbar QToolButton:hover{background:%2}"
                       "QToolBar#ModeToolbar QToolButton:focus{border:1px dotted %1}"
                       "QToolBar#ModeToolbar QToolButton:checked{border-left:3px solid %1;"
                       "background:%2;color:%1}"
                       "QLabel[feuszBadge=\"true\"]{background:#b45309;color:white;border-radius:3px;"
                       "font-weight:bold}"
                       "QLabel[feuszError=\"true\"]{background:#b91c1c}")
            .arg(accent, back));
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.9);
    m_modeBar->setFont(f);
    for (QToolButton* b : m_modeBar->findChildren<QToolButton*>())
        b->setFont(f);
    for (QLabel* b : m_modeBar->findChildren<QLabel*>())
        if (b->property("feuszBadge").toBool())
            b->setFont(f);
    m_clickModes->setStyleSheet(choiceStyle(m_clickModes->objectName()));
    // (as a field to choose in, not as a button that does something)
    m_targetButton->setStyleSheet(
        QStringLiteral("QToolButton{border:1px solid %1;border-radius:2px;background:%2;color:%3;"
                       "padding:3px 20px 3px 6px}"
                       "QToolButton:hover{border-color:%4}"
                       "QToolButton:focus{border:2px solid %4;padding:2px 19px 2px 5px}"
                       "QToolButton::menu-indicator{subcontrol-position:right center;"
                       "subcontrol-origin:padding;right:5px}")
            .arg(edge, palette().color(QPalette::Base).name(),
                 palette().color(QPalette::Text).name(), accent));
    const QColor on = textOn(accentColor());
    m_calculate->setIcon(icon(QStringLiteral("feusz-calculate"), on));
    m_plotData->setIcon(icon(QStringLiteral("feusz-plot-data"), on));
    m_mainStyle = QStringLiteral("QToolButton{background:%1;color:%2;border:1px solid %1;"
                                 "border-radius:4px;padding:3px 6px}"
                                 "QToolButton:disabled{background:transparent;color:%3;"
                                 "border-color:%4}")
                      .arg(accent, on.name(),
                           palette().color(QPalette::Disabled, QPalette::ButtonText)
                               .name(QColor::HexArgb),
                           edge);
}

void MainWindow::fillBar() {
    if (!m_bar)
        return;
    m_bar->setUpdatesEnabled(false);
    m_bar->clear();
    m_bar->addActions(m_barActions[size_t(m_mode)]);
    for (QAction* a : m_bar->actions()) {
        auto* b = qobject_cast<QToolButton*>(m_bar->widgetForAction(a));
        if (!b || b == m_targetButton)
            continue;
        if (a->menu())
            b->setPopupMode(a->property(kInstant).toBool() ? QToolButton::InstantPopup
                                                           : QToolButton::MenuButtonPopup);
        // (the mode's main command)
        if (a == m_calculate || a == m_plotData)
            b->setStyleSheet(m_mainStyle);
    }
    fitBar();
    m_bar->setUpdatesEnabled(true);
}

void MainWindow::fitBar() {
    // the names of the commands beside their icons while there is room: they go
    // one by one, those of the less used first and from the right, those of the
    // click's three last
    // (one height in every mode, whatever is in it: nothing below moves)
    const QList<QToolButton*> clicks = m_clickModes->findChildren<QToolButton*>();
    QList<QAction*> named;
    for (QAction* a : m_bar->actions())
        if (a->isVisible() && a->property(kKeeps).toInt() > 0)
            named.prepend(a);
    std::stable_sort(named.begin(), named.end(), [](const QAction* a, const QAction* b) {
        return a->property(kKeeps).toInt() < b->property(kKeeps).toInt();
    });
    const auto fits = [this] {
        m_clickModes->layout()->invalidate();
        m_clickModes->updateGeometry();
        m_bar->layout()->invalidate();
        return m_bar->sizeHint().width() <= width();
    };
    const auto clicksAs = [&](Qt::ToolButtonStyle style) {
        for (QToolButton* b : clicks) {
            b->setIconSize(m_bar->iconSize());
            b->setToolButtonStyle(style);
        }
    };
    clicksAs(Qt::ToolButtonTextBesideIcon);
    const auto name = [](QAction* a, bool shown) {
        a->setPriority(shown ? QAction::NormalPriority : QAction::LowPriority);
    };
    for (QAction* a : std::as_const(named))
        name(a, true);
    bool room = fits();
    for (qsizetype i = 0; i < named.size() && !room; ++i) {
        name(named[i], false);
        room = fits();
    }
    if (!room) {
        clicksAs(Qt::ToolButtonIconOnly);
        // (there may be room for some of the others now)
        room = fits();
        for (qsizetype i = named.size() - 1; i >= 0 && room; --i) {
            name(named[i], true);
            room = fits();
            if (!room) {
                name(named[i], false);
                fits();
            }
        }
    }
    const int text = m_bar->fontMetrics().height();
    m_bar->setFixedHeight(std::max(m_bar->iconSize().height(), text) + 18);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (event->size().width() != event->oldSize().width())
        fitBar();
}

bool MainWindow::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) {
        const Qt::MouseButton button = static_cast<QMouseEvent*>(e)->button();
        if (button == Qt::BackButton || button == Qt::ForwardButton)
            // (of this window, not of a dialog over it)
            if (auto* w = qobject_cast<QWidget*>(o);
                w && (w->window() == this || (qobject_cast<QDockWidget*>(w->window()) &&
                                              w->window()->parentWidget() == this))) {
                goPlace(button == Qt::BackButton ? -1 : 1);
                return true;
            }
    }
    // (Veusz #836) the key of Close Window closes what has the focus: a
    // dialog that leaves the window usable, or a floating pane
    if (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress) {
        auto* w = qobject_cast<QWidget*>(o);
        QWidget* top = w ? w->window() : nullptr;
        if (top && top != this && !top->isModal() &&
            (qobject_cast<QDialog*>(top) || qobject_cast<QDockWidget*>(top))) {
            const QWidget* owner = top->parentWidget();
            while (owner && owner != this)
                owner = owner->parentWidget();
            const auto* close = findChild<QAction*>(QStringLiteral("FileClose"));
            const QKeySequence key(static_cast<QKeyEvent*>(e)->keyCombination());
            if (owner && close && close->shortcuts().contains(key)) {
                e->accept(); // (not the window's own: a key press follows)
                if (e->type() == QEvent::KeyPress)
                    top->close();
                return true;
            }
        }
    }
    if (e->type() == QEvent::Resize && o->parent() == m_modeBar)
        for (QLabel* b : o->findChildren<QLabel*>())
            if (b->property("feuszBadge").toBool()) {
                const int side = b->fontMetrics().height();
                b->setGeometry(static_cast<QWidget*>(o)->width() - side - 5, 3, side, side);
            }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange) &&
        m_modeBar && !m_styling) {
        m_styling = true;
        styleBars();
        fillBar();
        m_styling = false;
    }
}

void MainWindow::updateBar() {
    if (!m_bar || !m_session || !m_analysis)
        return;
    const Document& doc = *document();
    const auto tell = [](QAction* a, const QString& text, const QKeySequence& key) {
        const QString keys = key.toString(QKeySequence::NativeText);
        a->setToolTip(keys.isEmpty() ? text : QStringLiteral("%1 (%2)").arg(text, keys));
    };
    m_barUndo->setEnabled(doc.canUndo());
    tell(m_barUndo, doc.canUndo() ? tr("Undo: %1").arg(doc.undoDescription()) : tr("Undo"),
         m_undo->shortcut());
    m_barRedo->setEnabled(doc.canRedo());
    tell(m_barRedo, doc.canRedo() ? tr("Redo: %1").arg(doc.redoDescription()) : tr("Redo"),
         m_redo->shortcut());
    // why there is none now, if it cannot be
    const bool points = m_mode == Mode::Plot && (insertionParent(QStringLiteral("xy")) ||
                                                 insertionParent(QStringLiteral("nonorthpoint")) ||
                                                 insertionParent(QStringLiteral("point3d")));
    m_barXY->setEnabled(points);
    m_barXY->setToolTip(points ? tr("Plot points with lines and errorbars")
                               : tr("Plot points: choose a graph first, on the page or in Editing"));
    m_barXY->setStatusTip(m_barXY->toolTip());
    m_plotData->setEnabled(!doc.datasets().empty());

    // (why they cannot be used, where all commands are looked for)
    const auto of = [this](Mode mode, std::initializer_list<QAction*> actions) {
        const QString why =
            mode == m_mode ? QString()
                           : tr("go to the %1 mode first").arg(m_modeActions[size_t(mode)]->text());
        for (QAction* one : actions)
            one->setProperty(CommandSearch::kWhy, why);
    };
    of(Mode::Variables, {m_showValue});
    of(Mode::Functions, {m_plotFunction, m_showEquation, m_fitFunction});
    of(Mode::Analysis, {m_calculate, m_plotCurve, m_showResults});
    const QString variable = m_variables->current();
    m_showValue->setEnabled(m_mode == Mode::Variables && m_variables->hasValue());
    const QString function = m_functions->current();
    m_plotFunction->setEnabled(m_mode == Mode::Functions && m_functions->canPlot());
    m_showEquation->setEnabled(m_mode == Mode::Functions && m_functions->isFunction());
    m_fitFunction->setEnabled(m_mode == Mode::Functions && m_functions->canFit());
    const Analysis* a = m_mode == Mode::Analysis ? doc.analysis(m_analysis->current()) : nullptr;
    // (one of a plugin also to use another version of that)
    const bool can = a && (a->manual || isUserKind(a->kind));
    m_calculate->setEnabled(can);
    m_calculate->setToolTip(a && !can
                                ? tr("It is calculated again whenever something it uses changes")
                                : tr("Calculate the operation shown again"));
    m_calculate->setStatusTip(m_calculate->toolTip());
    m_plotCurve->setEnabled(a && (m_analysis->plotted() || !m_analysis->curve().isEmpty()));
    // (only fits of peaks have them)
    if (const bool peaks = a && !m_analysis->components().isEmpty();
        peaks != m_plotPeaks->isVisible()) {
        m_plotPeaks->setVisible(peaks);
        fitBar(); // (there may be no room for the names now)
    }
    m_showResults->setEnabled(a);

    const QString path = targetGraph(targetType());
    m_targetButton->setText(
        path.isEmpty() ? (m_target == QLatin1String("+") ? tr("a new page") : tr("a new graph"))
                       : shownPath(path));
    m_targetButton->updateGeometry();
    if (PartsPane* pane = partsPane())
        pane->setPage(path.isEmpty() ? m_pageView->pagePath() : path.section(QLatin1Char('/'), 0, 1),
                      // (nothing is added to it from the colors)
                      m_mode == Mode::Colors ? QString() : path);
}

// --- back and forward ---

PartsPane* MainWindow::partsPane() const {
    return m_mode == Mode::Variables   ? static_cast<PartsPane*>(m_variables)
           : m_mode == Mode::Functions ? static_cast<PartsPane*>(m_functions)
           : m_mode == Mode::Analysis  ? static_cast<PartsPane*>(m_analysis)
           : m_mode == Mode::Colors    ? static_cast<PartsPane*>(m_colors)
                                       : nullptr;
}

void MainWindow::notePlace() {
    if (m_going || !m_back || !m_session || !m_analysis)
        return;
    Place now;
    now.mode = m_mode;
    if (const PartsPane* pane = partsPane())
        now.what = QStringList{pane->current()};
    else
        now.what = m_mode == Mode::Data     ? m_dataPane->selected()
                   : m_mode == Mode::Sheets ? m_data->selectedNames()
                                            : m_selectedPaths;
    if (m_mode != Mode::Data) // (its top is "")
        now.what.removeAll(QString());
    if (m_place < 0 || !(m_places[size_t(m_place)] == now)) {
        // (the first thing shown in a mode, or another widget: the same place)
        const bool same = m_place >= 0 && m_places[size_t(m_place)].mode == now.mode &&
                          (now.mode == Mode::Plot || m_places[size_t(m_place)].what.isEmpty());
        if (same) {
            m_places[size_t(m_place)] = now;
        } else {
            m_places.resize(size_t(m_place + 1));
            m_places.push_back(now);
            constexpr size_t kMost = 100;
            if (m_places.size() > kMost)
                m_places.erase(m_places.begin());
            m_place = int(m_places.size()) - 1;
        }
    }
    m_back->setEnabled(m_place > 0);
    m_forward->setEnabled(m_place + 1 < int(m_places.size()));
}

void MainWindow::goPlace(int by) {
    // (first: what is typed is of the part shown, not of the one gone to; and
    // a name typed is a place of its own)
    if (!commitEdits())
        return;
    int to = m_place + by;
    const auto inRange = [this](int i) { return i >= 0 && i < int(m_places.size()); };
    if (!inRange(to))
        return;
    // (a part of this mode renamed or deleted since: passed, if there is
    // another place that way)
    if (const PartsPane* pane = partsPane()) {
        int on = to;
        while (inRange(on) && m_places[size_t(on)].mode == m_mode &&
               !m_places[size_t(on)].what.isEmpty() &&
               !pane->has(m_places[size_t(on)].what.first()))
            on += by;
        if (inRange(on))
            to = on;
    }
    m_place = to;
    const Place place = m_places[size_t(to)];
    {
        const QScopedValueRollback<bool> going(m_going, true);
        setMode(place.mode);
        // (what is there no more is not looked for)
        if (PartsPane* pane = partsPane()) {
            if (!place.what.isEmpty())
                pane->select(place.what.first());
        } else if (m_mode == Mode::Data) {
            QStringList there;
            for (const QString& n : place.what)
                if (n.isEmpty() || dataPathTaken(*document(), n))
                    there << n;
            if (!there.isEmpty())
                m_dataPane->select(there);
        } else if (m_mode == Mode::Sheets) {
            QStringList there;
            for (const QString& n : place.what)
                if (document()->dataset(n))
                    there << n;
            if (!there.isEmpty())
                m_data->select(there);
        } else {
            QString how = QStringLiteral("new");
            for (const QString& path : place.what)
                if (document()->findWidget(path))
                    selectWidget(path, std::exchange(how, QStringLiteral("add")));
        }
    }
    m_back->setEnabled(m_place > 0);
    m_forward->setEnabled(m_place + 1 < int(m_places.size()));
}

CommandSearch* MainWindow::findCommand() {
    updateActions();
    QList<CommandSearch::Entry> all = CommandSearch::commandsOf(menuBar());
    const std::function<void(const Widget&)> visit = [&](const Widget& w) {
        if (w.parent())
            all << CommandSearch::Entry{w.path(), tr("widget: %1").arg(w.typeName()), {}, {}, {},
                                        [this, path = w.path()] {
                                            setMode(Mode::Plot);
                                            selectWidget(path, QStringLiteral("new"));
                                        }};
        for (const auto& c : w.children())
            visit(*c);
    };
    visit(*document()->root());
    for (const auto& [name, entry] : document()->datasets())
        all << CommandSearch::Entry{name, tr("dataset"), {}, {}, {}, [this, n = name] {
                                        setMode(Mode::Sheets);
                                        m_data->select({n});
                                    }};
    for (const auto& [name, part] : document()->parts())
        all << CommandSearch::Entry{name,
                                    std::holds_alternative<Analysis>(part) ? tr("operation")
                                    : std::holds_alternative<Function>(part) ? tr("function")
                                                                             : tr("variable"),
                                    {}, {}, {}, [this, n = name] { showPart(n); }};
    auto* d = new CommandSearch(all, this);
    d->open();
    return d;
}

// --- where what a mode gives is put ---

QString MainWindow::targetType() const {
    if (m_mode == Mode::Functions && m_functions)
        if (const QString type = m_functions->plotType(); !type.isEmpty())
            return type;
    return QStringLiteral("function");
}

QStringList MainWindow::graphPaths(const QString& type) const {
    QStringList out;
    const std::function<void(const Widget&)> visit = [&](const Widget& w) {
        if (document()->spec().isAllowedParent(type, w.typeName()))
            out << w.path();
        for (const auto& c : w.children())
            visit(*c);
    };
    visit(*document()->root());
    return out;
}

void MainWindow::setTarget(const QString& path) {
    m_target = path;
    updateBar();
    fitBar();
    const QString there = targetGraph(targetType());
    statusBar()->showMessage(
        tr("Curves, equations and results are now added to %1")
            .arg(there.isEmpty() ? m_targetButton->text() : shownPath(there)),
        5000);
}

void MainWindow::fillTargets(QMenu* menu) {
    menu->clear();
    addMenuHeading(menu, tr("Where the buttons beside this add"));
    const auto add = [&](const QString& text, const QString& path) {
        QAction* a = menu->addAction(text, this, [this, path] { setTarget(path); });
        a->setData(path);
        a->setCheckable(true);
        a->setChecked(path == m_target);
    };
    add(tr("The graph chosen in the Plot mode"), QString());
    menu->addSeparator();
    for (const QString& path : graphPaths(targetType()))
        add(shownPath(path), path);
    menu->addSeparator();
    add(tr("A new page"), QStringLiteral("+"));
}

QString MainWindow::targetGraph(const QString& type) const {
    if (m_target == QLatin1String("+"))
        return {};
    // (one deleted or renamed since is no target)
    if (!m_target.isEmpty())
        if (const Widget* w = document()->findWidget(m_target);
            w && document()->spec().isAllowedParent(type, w->typeName()))
            return m_target;
    if (const Widget* w = insertionParent(type))
        return w->path();
    // the first there is on the page shown
    const Widget* page = nullptr;
    for (const Widget* w = selectedWidget(); w; w = w->parent())
        if (w->typeName() == QLatin1String("page"))
            page = w;
    const QString in = page ? page->path() : m_pageView ? m_pageView->pagePath() : QString();
    for (const QString& path : graphPaths(type))
        if (!in.isEmpty() && path.startsWith(in + QLatin1Char('/')))
            return path;
    return {};
}

QString MainWindow::graphFor(const QString& type, CommandInterface& ci) {
    if (const QString there = targetGraph(type); !there.isEmpty())
        return there;
    const auto join = [](const QString& parent, const QString& name) {
        return parent + QLatin1Char('/') + name;
    };
    const bool flat = type != QLatin1String("function3d");
    const Widget* page = nullptr;
    if (m_target != QLatin1String("+")) {
        for (const Widget* w = selectedWidget(); w; w = w->parent())
            if (w->typeName() == QLatin1String("page"))
                page = w;
        if (!page)
            page = document()->findWidget(m_pageView->pagePath());
        if (page && page->typeName() != QLatin1String("page"))
            page = nullptr; // (no page: the document itself)
    }
    m_target.clear(); // (it is chosen once made)
    ci.To(QStringLiteral("/"));
    QString path = page ? page->path() : join(QString(), ci.Add(QStringLiteral("page")));
    ci.To(path);
    if (!flat) {
        path = join(path, ci.Add(QStringLiteral("scene3d")));
        ci.To(path);
    }
    return join(path, ci.Add(flat ? QStringLiteral("graph") : QStringLiteral("graph3d")));
}

void MainWindow::showPlotDataDialog() { showPlotDataDialogFor(m_data->selectedNames()); }

void MainWindow::showPlotDataDialogFor(const QStringList& names) {
    PlotDataDialog d(document(), names, graphPaths(QStringLiteral("xy")),
                     targetGraph(QStringLiteral("xy")), this);
    if (d.exec() == QDialog::Accepted)
        plotDatasets(d.x(), d.y(), d.graph());
}

void MainWindow::plotDatasets(const QString& x, const QStringList& y, const QString& graph) {
    const QString before = std::exchange(m_target, graph.isEmpty() ? QStringLiteral("+") : graph);
    QStringList made;
    try {
        document()->applyBatch(tr("plot data"), [&] {
            CommandInterface ci(*document());
            const QString in = graphFor(QStringLiteral("xy"), ci);
            // (named from the top level: as the graph's data scope has them)
            const auto written = [&](const QString& name) {
                if (name.isEmpty())
                    return name; // (x: the number of the row)
                if (!document()->dataset(name))
                    throw Error(tr("There is no dataset “%1”").arg(name));
                const Widget* graph = document()->findWidget(in);
                return graph ? scopedReference(*graph, name) : name;
            };
            const QString xData = written(x);
            for (const QString& name : y) {
                const QString data = written(name);
                ci.To(in);
                const bool grid = document()->dataset(name)->dimensions() == 2;
                const QString type = grid ? QStringLiteral("image") : QStringLiteral("xy");
                KwArgs args;
                if (grid)
                    args << qMakePair(QStringLiteral("data"), QVariant(data));
                else
                    args << qMakePair(QStringLiteral("xData"), QVariant(xData))
                         << qMakePair(QStringLiteral("yData"), QVariant(data));
                made << in + QLatin1Char('/') + ci.Add(type, args);
            }
        });
    } catch (const Error& e) {
        m_target = before;
        showError(e.message());
        return;
    }
    m_target = before == QLatin1String("+") ? QString() : before;
    setMode(Mode::Plot);
    for (qsizetype i = 0; i < made.size(); ++i)
        selectWidget(made[i], i ? QStringLiteral("add") : QStringLiteral("new"));
}

void MainWindow::showValue(const QString& name) {
    addShown(QStringLiteral("label"),
             {{QStringLiteral("label"),
               QStringLiteral("%1 = %{{ %2 }}%").arg(name.section(QLatin1Char('/'), -1),
                                                     partReference(name))},
              {QStringLiteral("xPos"), QVariantList{0.05}},
              {QStringLiteral("yPos"), QVariantList{0.9}}},
             tr("show value"));
}

// --- what is out of date ---

namespace {

// Whether the user has to calculate operation `name`
bool toCalculate(const Document& doc, const QString& name) {
    const Analysis* a = doc.analysis(name);
    return a && (a->manual ? doc.outOfDate(name) : doc.waitsForRun(name));
}

} // namespace

QStringList MainWindow::outOfDateOperations() const {
    // (only those the user calculates: the others follow by themselves)
    QStringList out;
    for (const auto& [name, part] : document()->parts())
        if (const auto* a = std::get_if<Analysis>(&part); a && toCalculate(*document(), name))
            out << name;
    return out;
}

QStringList MainWindow::partProblems(Mode mode) const {
    const Document& doc = *document();
    // whether an operation not calculated yet would be, for `name`
    const std::function<bool(const QString&, QStringList&)> waits = [&](const QString& name,
                                                                        QStringList& seen) {
        QStringList inputs = partInputs(doc, name);
        if (const auto ds = doc.dataset(name))
            for (const QString& e : datasetExpressions(*ds))
                inputs += expressionInputs(doc, e, {}, definitionScope(ds.get(), name));
        for (const QString& i : std::as_const(inputs)) {
            const QString by = madeBy(doc, i);
            const QString& used = by.isEmpty() ? i : by;
            if (seen.contains(used))
                continue;
            seen << used;
            if (doc.analysis(used)
                    ? !doc.hasResult(used) || doc.analysisResult(used)->waits || waits(used, seen)
                    : waits(used, seen))
                return true;
        }
        return false;
    };
    QStringList out;
    for (const auto& [name, part] : doc.parts()) {
        QString problem;
        if (const auto* a = std::get_if<Analysis>(&part); a && mode == Mode::Analysis) {
            // (those the user calculates are told as out of date)
            QStringList seen{name};
            if (!a->manual && doc.hasResult(name))
                if (const auto r = doc.analysisResult(name);
                    !r->ok && !r->waits && !waits(name, seen))
                    problem = r->problem();
        } else if (const auto* v = std::get_if<Variable>(&part);
                   v && mode == Mode::Variables && v->from.isEmpty()) {
            QStringList seen{name};
            if (!waits(name, seen))
                if (const auto value = doc.variableValue(name); !value->ok)
                    problem = value->problem();
        }
        if (!problem.isEmpty())
            out << QStringLiteral("%1: %2").arg(name, problem);
    }
    return out;
}

void MainWindow::updateStale() {
    if (!m_session || !m_staleButton)
        return;
    const int n = int(outOfDateOperations().size());
    m_staleButton->setText(tr("%n operation(s) to calculate again", nullptr, n));
    m_staleButton->setVisible(n > 0);
    // (errors before what is only out of date)
    const auto mark = [](QLabel* badge, const QStringList& problems, bool old) {
        const bool error = !problems.isEmpty();
        badge->setText(error ? QStringLiteral("\u00d7") : QStringLiteral("!"));
        if (badge->property("feuszError").toBool() != error) {
            badge->setProperty("feuszError", error);
            badge->style()->unpolish(badge);
            badge->style()->polish(badge);
        }
        constexpr qsizetype kMost = 5;
        QStringList told = problems.mid(0, kMost);
        if (problems.size() > kMost)
            told << QStringLiteral("…");
        badge->setToolTip(error ? told.join(QLatin1Char('\n'))
                          : old ? tr("Operations to calculate again")
                                : QString());
        badge->setVisible(error || old);
    };
    mark(m_staleBadge, partProblems(Mode::Analysis), n > 0);
    mark(m_variablesBadge, partProblems(Mode::Variables), false);
    m_calculateAll->setEnabled(n > 0);
}

namespace {

// The operations the user calculates that `name` uses, whatever is between:
// variables, datasets, operations calculated by themselves
void addOperationsUsed(const Document& doc, const QString& name, QStringList& seen,
                       QStringList& out) {
    QStringList inputs = partInputs(doc, name);
    if (const auto ds = doc.dataset(name))
        for (const QString& e : datasetExpressions(*ds))
            inputs += expressionInputs(doc, e, {}, definitionScope(ds.get(), name));
    for (const QString& i : std::as_const(inputs)) {
        const QString by = madeBy(doc, i);
        const QString& used = by.isEmpty() ? i : by;
        if (seen.contains(used))
            continue;
        seen << used;
        if (const Analysis* a = doc.analysis(used); a && (a->manual || doc.waitsForRun(used)))
            out << used;
        else
            addOperationsUsed(doc, used, seen, out);
    }
}

} // namespace

void MainWindow::calculateAll() {
    // (one may use what another gives: those first, so until none is left or
    // nothing more can be done)
    const QString shown = m_analysis->current();
    QString why; // (the first that failed)
    QStringList failed, left; // (left: they use what a failed one gives)
    bool cancelled = false;
    while (!cancelled) {
        QString next;
        bool more = false;
        for (const QString& name : outOfDateOperations()) {
            if (failed.contains(name) || left.contains(name))
                continue;
            QStringList seen{name}, uses;
            addOperationsUsed(*document(), name, seen, uses);
            const auto any = [&](auto&& is) { return std::any_of(uses.begin(), uses.end(), is); };
            if (any([&](const QString& n) { return failed.contains(n) || left.contains(n); })) {
                left << name;
                more = true;
            } else if (!any([&](const QString& n) {
                           return document()->outOfDate(n) || document()->waitsForRun(n);
                       })) {
                next = name;
                break;
            }
        }
        if (next.isEmpty()) {
            if (more)
                continue; // (others may use those)
            break;
        }
        m_analysis->select(next);
        switch (m_analysis->calculate()) {
        case AnalysisPane::Outcome::Cancelled:
            cancelled = true;
            break;
        case AnalysisPane::Outcome::Failed:
            if (failed.isEmpty())
                why = m_analysis->problem();
            failed << next;
            break;
        case AnalysisPane::Outcome::Done:
            // (still old, as if it changed what it uses: not again and again)
            if (toCalculate(*document(), next)) {
                if (failed.isEmpty())
                    why = tr("It is out of date again once calculated");
                failed << next;
            }
            break;
        }
    }
    if (!failed.isEmpty()) {
        QStringList told{tr("Could not be calculated: %1").arg(failed.join(QStringLiteral(", ")))};
        if (!left.isEmpty())
            told << tr("Not calculated, as they use it: %1").arg(left.join(QStringLiteral(", ")));
        setMode(Mode::Analysis);
        m_analysis->select(failed.first());
        // (why, under its editor: it stays there)
        m_analysis->setProblem((QStringList{why} + told).join(QLatin1Char('\n')));
        showError(told.join(QStringLiteral(". ")));
    } else if (!shown.isEmpty()) {
        m_analysis->select(shown);
    }
    updateStale();
    if (cancelled && failed.isEmpty())
        statusBar()->showMessage(tr("Stopped: %n operation(s) still to calculate", nullptr,
                                    int(outOfDateOperations().size())),
                                 8000);
}

// --- under the page ---

QWidget* MainWindow::createPageFooter() {
    auto* foot = new QWidget;
    foot->setObjectName(QStringLiteral("PageFooter"));
    auto* l = new QHBoxLayout(foot);
    l->setContentsMargins(4, 1, 4, 1);
    l->setSpacing(4);
    const auto button = [&](QAction* a) {
        auto* b = new QToolButton(foot);
        b->setDefaultAction(a);
        b->setAutoRaise(true);
        b->setIconSize(QSize(16, 16));
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        l->addWidget(b);
        return b;
    };
    l->addStretch(1);
    m_pageButtons[0] = button(m_prevPage);
    l->addWidget(m_pageLabel);
    m_pageButtons[1] = button(m_nextPage);
    l->addSpacing(20);
    button(m_zoomActions[1]);
    m_zoomLabel = new QToolButton(foot);
    m_zoomLabel->setObjectName(QStringLiteral("ZoomLabel"));
    m_zoomLabel->setAutoRaise(true);
    m_zoomLabel->setPopupMode(QToolButton::InstantPopup);
    m_zoomLabel->setToolTip(tr("How large the page is shown (its axes are not changed)"));
    auto* zooms = new QMenu(m_zoomLabel);
    zooms->addActions(m_zoomActions);
    m_zoomLabel->setMenu(zooms);
    l->addWidget(m_zoomLabel);
    button(m_zoomActions[0]);
    l->addStretch(1);
    return foot;
}

} // namespace feusz::app
