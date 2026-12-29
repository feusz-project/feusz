// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, plan §7.6, D27-D30) The Analysis mode: the operations of the
// document (core/analysis.h), their settings, and what they give. The
// datasets made by the older commands (FilterDatasets(), CreateHistogram(),
// DatasetPlugin()) are listed too, and edited in their dialogs.
#pragma once

#include "partspane.h"

#include <QList>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <utility>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTimer;

namespace feusz {
struct AnalysisKind;
} // namespace feusz

namespace feusz::app {

class LatestWork;
class OperationRunner;

class PluginFields;

class AnalysisPane final : public PartsPane {
    Q_OBJECT

public:
    explicit AnalysisPane(Document* doc, QWidget* parent = nullptr);
    ~AnalysisPane() override;

    // a new operation of a kind, chosen in the editor; its name
    QString addOperation(const QString& kind, const QVariantMap& settings = {});
    // the operation shown calculated now, on another thread
    enum class Outcome { Done, Failed, Cancelled }; // (failed: problem() is why)
    Outcome calculate();
    // the function it gives (empty: none)
    QString curve() const;
    // the parts the function is a sum of, as expressions of x: the peaks of a
    // fit, on its baseline
    QStringList components() const;
    // the operation shown done in other folders too: asked for which (core/
    // rules.h). Whether it was
    bool repeatInFolders();
    // the points of the lines of peaks, which may be narrow
    static constexpr int kPeakSteps = 500;
    // the widget that draws the curve or the bars it gives, if it does
    struct Plot {
        QString widget;
        QList<std::pair<QString, QVariant>> settings;
    };
    std::optional<Plot> plotted() const;
    // the kinds by what they are for, for the menu of "New" and the bar:
    // none named: all the others, the plugins too
    struct NewGroup {
        const char* name;
        const char* title;
        const char* tip;
        const char* icon;
        QStringList kinds;
    };
    static const QList<NewGroup>& newGroups();
    void addKinds(QMenu* menu, const QStringList& kinds);
    // what a new fit starts with (the data of the plot chosen)
    void setFitSettings(std::function<QVariantMap()> settings) { m_fitSettings = std::move(settings); }
    void addOtherKinds(QMenu* menu);
    // the operations of the user's plugins in `menu`, as they are now
    void addUserKinds(QMenu* menu);
    // the actions of `menu` from `first` on taken away with this pane, which
    // they act on: the menus of the window stay for the next document
    void ownActions(QMenu* menu, qsizetype first);
    // the picture of a fit, made when it is needed
    const QImage& preview();
    void setLongest(int ms) { m_longest = ms; } // (tests)
    // what calculates the automatic operations of plugins
    void setRunner(OperationRunner* runner) { m_runner = runner; }

signals:
    // the dialog of the command that made dataset `name`
    void editDatasetRequested(const QString& name);
    // an operation of a plugin was made, perhaps in another mode
    void madeFromMenu();

protected:
    QList<Row> rows() const override;
    void load(const QString& name) override;
    void pictureShown() override;
    bool hasPicture() const override;
    QString create() override;
    void copy(const QString& name, const QString& copy) override;
    void remove(const QString& name) override;
    void rename(const QString& from, const QString& to) override;
    bool canChange(const QString& name) const override; // (not what a rule made)
    void resizeEvent(QResizeEvent* event) override;

private:
    void commit();
    void commitFormat(int row);
    void loadRule(const QString& name);
    void commitRule();
    void fillNewMenu();
    // kind `name` of a plugin is loaded, then shown
    void loadKind(const QString& name);
    void loadOutputs(const QString& name);
    void drawPreview();
    // whether the operation shown is to be calculated by itself: asked if it
    // takes long
    bool maySelfCalculate();
    QVariantMap settingsShown() const;

    PluginFields* m_fields = nullptr;
    QString m_fieldsOf; // the kind these are of
    QLabel *m_kind, *m_state, *m_log, *m_picture, *m_other;
    QTableWidget *m_params, *m_outputs;
    QCheckBox* m_auto;
    QPushButton* m_edit;
    // of a rule, and of what one made
    QWidget* m_rule;
    QLineEdit *m_each, *m_units;
    QLabel* m_into;
    QTableWidget* m_members;
    QPushButton *m_repeat, *m_toRule;
    QPushButton* m_stop;
    OperationRunner* m_runner = nullptr;
    QStringList m_tried; // (kinds loaded, or not to be: loadKind())
    QTimer* m_timer = nullptr;
    std::function<QVariantMap()> m_fitSettings;
    bool m_undrawn = false; // (while it was not shown)
    QImage m_image;
    QString m_drawn; // (what it is of)
    LatestWork* m_drawing = nullptr;
    qint64 m_longest = 1000; // (ms, not asked about)
};

} // namespace feusz::app
