// SPDX-License-Identifier: GPL-3.0-or-later
// Reloading linked datasets (Veusz dialogs/reloaddata.py): reloads when
// opened, again on request, or whenever the files change.
#pragma once

#include "core/reload.h"

#include <QDialog>
#include <QSet>

#include <optional>
#include <tuple>
#include <vector>

class QCheckBox;
class QPushButton;
class QPlainTextEdit;
class QSpinBox;
class QTimer;

namespace feusz {
class Document;
} // namespace feusz

namespace feusz::app {

class ReloadDialog : public QDialog {
    Q_OBJECT

public:
    // Only datasets linked to `filenames`, if given
    explicit ReloadDialog(Document* doc, QWidget* parent = nullptr,
                          const QSet<QString>* filenames = nullptr);
    ~ReloadDialog() override;

    // Veusz reloadData(): reload and show what was done. (Feusz) If something
    // is not in the files any more, or of another kind, it is told first and
    // the document is left as it is, until the user applies it
    void reload();
    void applyChanges();
    // Veusz reloadIfChanged()
    void reloadIfChanged();

private:
    using FileStats = std::vector<std::tuple<QString, qint64, qint64>>;
    FileStats statLinkedFiles() const;
    void intervalUpdate();

    Document* m_doc;
    std::optional<QSet<QString>> m_filenames;
    int m_count = 1;
    FileStats m_stats;
    void showResult(const ReloadResult& r, bool applied);
    ReloadPlan m_plan; // (what waits for the user)
    QSet<QString> m_accepted; // (what is known to be missing)
    QPushButton* m_apply;
    QPlainTextEdit* m_output;
    QCheckBox* m_intervalCheck;
    QSpinBox* m_interval;
    QTimer* m_timer;
};

} // namespace feusz::app
