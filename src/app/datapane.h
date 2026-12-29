// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.9) The Data mode: the whole tree of
// data, a page of what is chosen in it (a folder, several to compare, or the
// document) and the details of one thing. Values are typed here; everything
// else is edited in the mode for it.
#pragma once

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <memory>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPushButton;
class QScrollArea;
class QSplitter;
class QTableWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
class QVBoxLayout;

namespace feusz {
class Document;
class LinkedFile;
class Operation;
} // namespace feusz

namespace feusz::app {

class DataPane : public QWidget {
    Q_OBJECT

public:
    DataPane(Document* doc, QWidget* parent = nullptr);
    ~DataPane() override;

    QTreeWidget* tree() const { return m_tree; }
    // What is chosen in the tree, by its paths in the order of the tree: ""
    // is the top (the document)
    QStringList selected() const;
    bool select(const QStringList& paths);
    // The folder whose page is shown: the one chosen, or that of the thing
    QString folder() const;
    // The thing whose details are shown, or a folder
    const QString& shownThing() const { return m_thing; }
    void showThing(const QString& path);

    // The tables of the page (hidden without anything in them)
    QTableWidget* conditions() const { return m_conditions; }
    QTableWidget* columns() const { return m_columns; }
    QTableWidget* functions() const { return m_functions; }
    QTableWidget* results() const { return m_results; }
    // a row for each folder: of those chosen, or in the one chosen
    QTableWidget* compared() const { return m_compared; }
    // what is typed in a cell of one (as Enter does)
    void typeCell(QTableWidget* table, int row, int column, const QString& text);

    // what can be done with what is chosen (the caller owns it)
    QMenu* createMenu();

    // Each one step to undo; false, saying why, if it cannot be done
    QString newFolder();
    QString newValue();
    bool rename(const QString& path, const QString& name);
    bool moveInto(const QStringList& paths, const QString& folder);
    bool putBefore(const QString& path, const QString& before);
    // the chosen one place up (-1) or down (1) in its folder
    bool moveBy(int places);
    void duplicateSelected();
    void deleteSelected();

    // the values of the folders compared as columns: an operation "Collect"
    // beside them, which is opened. Its name; empty if it was refused
    QString collect();

signals:
    void message(const QString& message);
    void errorMessage(const QString& why);
    // a thing to open in the mode that edits it
    void openRequested(const QString& name);
    // the sheet of a folder
    void sheetRequested(const QString& folder);
    void widgetRequested(const QString& path);
    void reloadRequested(const QStringList& files);
    void importRequested(const QString& folder);
    void putOnGraphRequested(const QString& folder);
    void plotRequested(const QStringList& names);
    // something else is chosen
    void shown();

protected:
    void showEvent(QShowEvent* event) override;

private:
    void documentChanged();
    void refresh();
    void rebuildTree();
    void rebuildPage();
    void fillFolder(const QString& folder);
    void fillCompared(const QStringList& folders, const QString& base);
    void fillSources(const QStringList& folders);
    void updateDetails();
    void open(const QString& path);
    bool apply(const std::function<std::unique_ptr<Operation>()>& make);
    void commitCell(QTableWidget* table, int row, int column, const QString& text, int down,
                    int right);
    bool typing() const;
    QTableWidget* makeTable(const char* name, const QStringList& headers);
    QLabel* makeHeading(const QString& text, QTableWidget* of);
    QStringList chosenFolders() const;
    // (not the results of operations, which go with them)
    QStringList chosenOwn() const;

    Document* m_doc;
    QSplitter* m_split;
    QTreeWidget* m_tree;
    QLineEdit* m_filter;
    QToolButton* m_new;
    QScrollArea* m_scroll;
    QLabel *m_title, *m_about;
    QPushButton *m_graph, *m_sheet, *m_import;
    QLabel* m_sourcesTitle;
    QVBoxLayout* m_sources;
    std::vector<std::pair<QTableWidget*, QLabel*>> m_headings;
    QTableWidget *m_conditions, *m_columns, *m_functions, *m_results, *m_compared;
    QPushButton* m_newValue;
    QPushButton* m_collect;
    QStringList m_comparedFolders, m_comparedValues;
    // the details
    QWidget* m_side;
    QLabel *m_thingTitle, *m_thingKind, *m_written, *m_worth;
    QFormLayout* m_form;
    QLineEdit *m_name, *m_quantity, *m_unit;
    QComboBox* m_rows;
    QLabel* m_rowsWith;
    QPushButton* m_open;
    QLabel *m_inputsTitle, *m_usesTitle;
    QListWidget *m_inputs, *m_uses;

    QString m_thing;
    QSet<QString> m_collapsed;
    // (what a file was found to be, by its name, time and size: its bytes are
    // read once)
    QHash<QString, int> m_fileStates;
    int fileState(const LinkedFile& link);
    bool m_dirty = true, m_updating = false;
};

} // namespace feusz::app
