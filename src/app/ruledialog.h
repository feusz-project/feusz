// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, dev_log/data_structure.md §5.5) "Do this in other folders": an
// operation made a rule (core/rules.h), with the folders it is done in and what
// they lack shown before.
#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

namespace feusz {
class Document;
} // namespace feusz

namespace feusz::app {

class RuleDialog : public QDialog {
    Q_OBJECT

public:
    RuleDialog(Document* doc, const QString& operation, QWidget* parent = nullptr);

    // the rule made, in one step; its path. Throws feusz::Error.
    QString apply();

    QLineEdit* each() const { return m_each; }
    QTreeWidget* folders() const { return m_folders; }

private:
    void update();
    QString rulePath() const;

    Document* m_doc;
    QString m_operation, m_base;
    QLineEdit *m_name, *m_each;
    QTreeWidget* m_folders;
    QLabel* m_note;
    QPushButton* m_ok;
};

} // namespace feusz::app
