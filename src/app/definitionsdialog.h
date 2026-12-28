// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz) Taking variables, functions, imports, named colors and color maps
// from another document's file: what is in it listed, to choose from
// (core/definitionfile.h).
#pragma once

#include "core/definitionfile.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace feusz::app {

class RecentFilesButton;

class DefinitionsDialog : public QDialog {
    Q_OBJECT

public:
    // `kinds`: those chosen at first, with what they use
    DefinitionsDialog(Document* doc, QList<DefinitionItem::Kind> kinds, QWidget* parent);
    ~DefinitionsDialog() override;

    // Lists what is in `filename`; empty, or why it cannot be read
    QString load(const QString& filename);
    QTreeWidget* list() const { return m_list; }
    // Takes the chosen ones; empty, or the problem
    QString take();
    int taken() const { return m_taken; }
    // the name of the first of those kinds that was chosen
    QString first() const { return m_first; }

    // The files of definitions a dialog of the system asks for
    static QString filter();

    void accept() override;

private:
    void setChecked(size_t item, bool on);
    void itemChanged(QTreeWidgetItem* item);
    void update();
    std::vector<size_t> chosen() const;

    Document* m_doc;
    QList<DefinitionItem::Kind> m_kinds;
    DefinitionFile m_file;
    std::vector<DefinitionItem> m_items;
    std::vector<QTreeWidgetItem*> m_rows; // by item
    QTreeWidget* m_list;
    QLabel *m_name, *m_warnings, *m_thereText;
    QComboBox* m_there;
    QPushButton* m_ok;
    RecentFilesButton* m_recent;
    QString m_first;
    int m_taken = 0;
    bool m_updating = false;
};

} // namespace feusz::app
