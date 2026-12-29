// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.9) A folder put on a graph: its data
// drawn as those of another folder are, beside them or in their place. What
// each plot finds in it is shown first.
#pragma once

#include <QDialog>
#include <QStringList>

class QComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QTreeWidget;

namespace feusz {
class Document;
class Widget;
} // namespace feusz

namespace feusz::app {

class PutOnGraphDialog : public QDialog {
    Q_OBJECT

public:
    PutOnGraphDialog(Document* doc, const QString& folder, const QString& graph,
                     QWidget* parent = nullptr);

    // The graphs with plots of data to draw another folder like
    static QStringList graphsWithPlots(const Document& doc);
    // `plots` copied into their graph with their data in `folder`, one step;
    // the copies. Throws feusz::Error.
    static QStringList addSeries(Document& doc, const QStringList& plots, const QString& folder);
    // The names in `widget` read in `folder`, one step. Throws feusz::Error.
    static void showInstead(Document& doc, const QString& widget, const QString& folder);

    // done as chosen; the widgets changed or made
    QStringList apply();

    QRadioButton* adds() const { return m_add; }
    QRadioButton* replaces() const { return m_instead; }
    QTreeWidget* effects() const { return m_effects; }

private:
    void fillPlaces();
    void fillLike();
    void update();
    QString place() const;

    Document* m_doc;
    QString m_folder, m_graph;
    QRadioButton *m_add, *m_instead;
    QComboBox *m_where, *m_like;
    QTreeWidget* m_effects;
    QLabel* m_note;
    QPushButton* m_ok;
};

} // namespace feusz::app
