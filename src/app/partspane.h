// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, plan §7.6) The common frame of the modes that edit the parts of
// a document beside its datasets (variables, functions, operations): the
// parts with their values on the left, in their folders; the editor of the
// one chosen in the middle; on the right what it gives, what it uses and
// where it is used.
//
// A mode derives from it: what is listed (rows()), the editor (its widgets
// in editorLayout() and previewLayout(), filled by load()), and how a new
// part is made (create()).
#pragma once

#include "core/datasetrename.h"
#include "core/definitionfile.h"

#include <QIcon>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QFrame;
class QSplitter;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class QVBoxLayout;

namespace feusz {
class Document;
class Operation;
} // namespace feusz

namespace feusz::app {

class PageView;

class PartsPane : public QWidget {
    Q_OBJECT

public:
    PartsPane(Document* doc, QWidget* parent);
    ~PartsPane() override;

    QTreeWidget* list() const { return m_list; }
    // where the part shown is used, and what it uses: a click goes there
    QListWidget* usages() const { return m_usages; }
    QListWidget* inputs() const { return m_inputs; }
    QLineEdit* nameEdit() const { return m_name; }
    // (knowledge.md §3.1) the page beside the editor: page `page`, what is
    // added goes into `target` on it (empty: none). If only another page
    // shows the part, that one.
    void setPage(const QString& page, const QString& target);
    PageView* pageView() const { return m_page; } // (null until it is shown)
    // whether the page is shown, not the preview of the part alone: the
    // preview if there is one, until the page is chosen
    bool showsPage() const;
    void setShowsPage(bool page);
    // the part shown has been added to the page: shown there until another
    // is, unless the preview was chosen
    void showAdded();

    // why the part shown has no value, or the last change was refused
    // (empty: neither)
    QString problem() const;
    // why the part shown could not be done something with, until another
    void setProblem(const QString& why);

    // The list `to` of what uses something (the Data mode's too): each with the
    // widget (usedPath()) or the thing (usedName()) it goes to. Gives the
    // widgets.
    static QStringList listUses(const Document& doc,
                                const std::vector<DatasetReference>& references, QListWidget* to);
    static QListWidgetItem* addUsed(QListWidget* to, const QString& text, const QString& path,
                                    const QString& name);
    static QString usedPath(const QListWidgetItem* item);
    static QString usedName(const QListWidgetItem* item);
    // ... as high as what is in it, to a limit
    static void fitRows(QListWidget* list);

    // (data_structure.md §5.9) The folder that new parts go into: that of the
    // part chosen, or the one last given
    QString newFolder() const;
    // `folder` chosen, as in the other modes: its first part shown, if the one
    // shown is of another
    void setFolder(const QString& folder);

    // The part shown in the editor (empty: none), chosen in the list
    const QString& current() const { return m_current; }
    bool select(const QString& name);
    // (those of the document: not what expressions know by themselves)
    QStringList names() const;
    bool has(const QString& name) const { return names().contains(name) || isBuiltIn(name); }

    // whether `name` in the list is one expressions know by themselves
    bool isBuiltIn(const QString& name) const { return m_builtIns.contains(name); }

    // The buttons of the list
    QString addNew();
    // the list and the editors as wide as at first
    void resetLayout();
    void duplicateCurrent();
    void removeCurrent();
    // the part shown given another name, what refers to it with it
    void renameCurrent(const QString& name);

signals:
    // something to tell the user in passing
    void message(const QString& message);
    // a change was refused, and why (shown under the editor too)
    void refused(const QString& why);
    // a usage or an input clicked: a widget, a dataset or a part to show
    void widgetRequested(const QString& path);
    void nameRequested(const QString& name);
    // the editor filled with part `name` (again, if it has changed)
    void shown(const QString& name);

protected:
    // `stem` in newFolder(), or it with a number, that nothing has
    QString newName(const QString& stem) const;
    void changeEvent(QEvent* event) override;
    struct Row {
        QString name;
        QString value;         // its second column
        QString problem = {};  // (shown as an error)
        QString note = {};     // a tooltip
        bool editable = true;  // (else it is made elsewhere)
        QString group = {};    // a heading it is under, not its folder
        QString label = {};    // shown in place of its name
        QIcon icon = {};
    };
    virtual QList<Row> rows() const = 0;
    // the editor filled with part `name` (empty: nothing to edit)
    virtual void load(const QString& name) = 0;
    // a new part made in the document; its name
    virtual QString create() = 0;
    // a copy of `name` made, named `copy`
    virtual void copy(const QString& name, const QString& copy) = 0;
    virtual void remove(const QString& name) = 0;
    virtual void rename(const QString& from, const QString& to) = 0;

    Document* document() const { return m_doc; }
    QFormLayout* editorForm() const { return m_form; }
    QVBoxLayout* editorLayout() const { return m_editorLayout; }
    QVBoxLayout* previewLayout() const { return m_previewLayout; }
    // `edit` run; feusz::Error shown under the editor. Whether it worked
    bool attempt(const std::function<void()>& edit);
    // what is being typed for the part shown put in, before another is made
    void finishTyping();
    void showProblem(const QString& problem);
    // what is said while nothing is chosen: what the mode is for
    void setEmptyText(const QString& text);
    // the buttons under the list, for a mode to add its own
    QMenu* newMenu();
    // what else there is to make or to bring in, beside "New"
    QMenu* moreMenu();
    // `make` run, which gives the name of what it made, and that shown
    QString addMade(const std::function<QString()>& make);
    // (called by the constructor of a mode, once it can answer rows())
    void refresh();
    // fields that put names into expressions: a menu of what there is
    void addInsertButton(QLineEdit* edit);

    // The menu's actions for files: definitions taken from another document,
    // those of `kinds` first, and all of this one written
    void addFileActions(const QList<DefinitionItem::Kind>& kinds);

    // whether a copy of `name` can be made, and whether it is told where it is
    // used
    virtual bool canCopy(const QString&) const { return true; }
    virtual bool canChange(const QString&) const { return true; }
    virtual bool tellsUses(const QString&) const { return true; }

    // where `name` is used, and what it uses
    virtual std::vector<DatasetReference> uses(const QString& name) const;
    virtual QStringList inputsOf(const QString& name) const;
    // A mode whose parts can have the same names as others lists them by
    // keys: the name shown of one, and the keys of `from` renamed `to` and of a
    // copy
    virtual QString shownName(const QString& key) const { return key; }
    virtual QString renamedKey(const QString& from, const QString& to) const;
    virtual QString copyKey(const QString& key) const;
    // the heading `group` closed until it is opened
    void collapseAtFirst(const QString& group) { m_collapsed << QLatin1Char('\n') + group; }

    // The names expressions know by themselves listed too, in a group of
    // their own: the functions, or the constants
    void listBuiltIns(bool functions);

    // `picture` of the part alone, shown in place of the page if chosen;
    // told when it is, to draw it
    void setPicture(QWidget* picture);
    virtual void pictureShown() {}
    // whether there is one of the part shown
    virtual bool hasPicture() const { return true; }
    // `option` of the picture, beside the choice of it; shown with it
    void setPictureOption(QWidget* option);
    void updatePage();

    // the first of the definitions taken from a file shown
    virtual void selectTaken(const QString& name) { select(name); }

    void showEvent(QShowEvent* event) override;

private:
    void documentChanged();
    void rebuildList();
    QTreeWidgetItem* builtInItem(const QString& filter);
    void loadBuiltIn();
    void loadCurrent();
    void choose(const QString& name);
    void updateUses();

    Document* m_doc;
    QSplitter* m_split;
    QTreeWidget* m_list;
    QLineEdit* m_filter;
    QToolButton* m_more = nullptr;
    QPushButton *m_new, *m_duplicate, *m_remove;
    QWidget* m_editor;
    QLineEdit* m_name;
    QFormLayout* m_form;
    QVBoxLayout *m_editorLayout, *m_previewLayout;
    QLabel *m_problem, *m_empty;
    QPushButton* m_madeBy;
    QListWidget *m_inputs, *m_usages;
    QLabel *m_inputsTitle, *m_usagesTitle, *m_pageTitle;
    QVBoxLayout* m_pageLayout;
    PageView* m_page = nullptr;
    QWidget* m_pictureSwitch;
    QFrame* m_switchFrame = nullptr;
    QToolButton *m_showPage, *m_showPicture;
    QWidget *m_picture = nullptr, *m_pictureOption = nullptr;
    std::optional<bool> m_pageChosen;
    QString m_added; // (showAdded())
    QString m_pagePath, m_target;
    QStringList m_usedIn; // (paths of widgets)
    QString m_current;
    QString m_folder; // (setFolder(), or a folder chosen in the list)
    QString m_refused; // (the last change's)
    bool m_dirty = true;
    bool m_updating = false;
    QStringList m_collapsed;
    // (told by Python, which starts then: not before the mode is shown)
    enum class BuiltIns { None, Wanted, Listed };
    BuiltIns m_listBuiltIns = BuiltIns::None;
    bool m_builtInFunctions = false;
    QSet<QString> m_builtIns, m_allBuiltIns; // (without the document's own; all)
    QStringList m_builtInKey;                // what the group was made for
    QTreeWidgetItem* m_builtInShown = nullptr;       // (the list's)
    std::unique_ptr<QTreeWidgetItem> m_builtInGroup; // (while it is not in the list)
    QWidget* m_builtIn;
    QLabel *m_builtInCall, *m_builtInText;
    QPlainTextEdit* m_builtInHelp;
};

} // namespace feusz::app
