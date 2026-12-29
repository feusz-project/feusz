// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz, plan §7.6, D26) The Variables mode: the document's variables,
// with the old constants (AddCustom) among them. Those stay as they are
// written, for Veusz, until they are given something only a variable has
// (an error, a dataset in its expression, ...).
#pragma once

#include "partspane.h"

class QComboBox;

namespace feusz::app {

class VariablesPane final : public PartsPane {
    Q_OBJECT

public:
    // whether the one shown can be written in a label
    bool hasValue() const;
    explicit VariablesPane(Document* doc, QWidget* parent = nullptr);
    ~VariablesPane() override;

protected:
    QList<Row> rows() const override;
    void load(const QString& name) override;
    QString create() override;
    void copy(const QString& name, const QString& copy) override;
    void remove(const QString& name) override;
    void rename(const QString& from, const QString& to) override;

private:
    void commit();
    void commitWritten();

    QComboBox* m_kind;
    QLineEdit *m_value, *m_error;
    QLineEdit* m_unit;
    QComboBox* m_format;
    QLabel *m_shown, *m_other;
    QWidget* m_linkRow; // (of one read from a file)
    QLabel* m_link;
    QLineEdit* m_written; // (a definition that is no variable)
};

} // namespace feusz::app
