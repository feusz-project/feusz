// SPDX-License-Identifier: GPL-3.0-or-later
#include "variablespane.h"

#include "teardown.h"
#include "core/datapath.h"
#include "core/commandinterface.h"
#include "core/datasetrename.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/expression.h"
#include "core/linkedfile.h"
#include "core/parts.h"

#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace feusz::app {

namespace {

// The old constant `name` of the document as a variable; nullopt if it is
// not one value
std::optional<Variable> oldConstant(const Document& doc, const QString& name) {
    if (!isIdentifier(name))
        return std::nullopt;
    for (const auto& [n, value] : doc.customs(CustomKind::Definition))
        if (n == name) {
            Variable v;
            v.value = value.toString();
            if (computeVariable(doc, v).ok)
                return v;
        }
    return std::nullopt;
}

std::optional<Variable> variableNamed(const Document& doc, const QString& name) {
    if (const Variable* v = doc.variable(name))
        return *v;
    return oldConstant(doc, name);
}

// what is wrong with each of the definitions
QStringList definitionProblems(const Document& doc) {
    ExpressionEvaluator* evaluator = expressionEvaluator();
    if (!evaluator || doc.customs(CustomKind::Definition).empty())
        return {};
    return evaluator->customProblems(doc).definitions;
}

QString withUnit(const QString& value, const QString& unit) {
    return unit.isEmpty() ? value : value + QLatin1Char(' ') + unit;
}

} // namespace

VariablesPane::VariablesPane(Document* doc, QWidget* parent) : PartsPane(doc, parent) {
    setObjectName(QStringLiteral("VariablesPane"));
    setEmptyText(tr("A variable is one value with a name, such as a constant, a sample's name or "
                    "mean(y). Expressions, labels and settings that use it follow it.\n\n“New” "
                    "makes one."));
    m_kind = new QComboBox(this);
    m_kind->setObjectName(QStringLiteral("VariableKind"));
    m_kind->addItem(tr("Number"), QStringLiteral("number"));
    m_kind->addItem(tr("Text"), QStringLiteral("text"));
    m_kind->addItem(tr("Date and time"), QStringLiteral("date"));
    editorForm()->addRow(tr("Kind"), m_kind);
    m_value = new QLineEdit(this);
    m_value->setObjectName(QStringLiteral("VariableValue"));
    editorForm()->addRow(tr("Value"), m_value);
    m_error = new QLineEdit(this);
    m_error->setObjectName(QStringLiteral("VariableError"));
    m_error->setPlaceholderText(tr("carried from what the value uses"));
    editorForm()->addRow(tr("Error (±)"), m_error);
    m_format = new QComboBox(this);
    m_format->setObjectName(QStringLiteral("VariableFormat"));
    m_format->setEditable(true);
    m_format->setInsertPolicy(QComboBox::NoInsert);
    m_format->setToolTip(tr("How it is shown in labels, as the number format of an axis"));
    editorForm()->addRow(tr("Format"), m_format);
    m_unit = new QLineEdit(this);
    m_unit->setObjectName(QStringLiteral("VariableUnit"));
    m_unit->setPlaceholderText(tr("such as K"));
    m_unit->setToolTip(tr("Shown with the value; it is not calculated with"));
    editorForm()->addRow(tr("Unit"), m_unit);
    connect(m_unit, &QLineEdit::editingFinished, this, [this] {
        if (!m_unit->isModified())
            return;
        m_unit->setModified(false);
        DataAttributes a = document()->dataAttributes(current());
        if (a.unit == m_unit->text().trimmed())
            return;
        a.unit = m_unit->text().trimmed();
        attempt([&] {
            document()->applyOperation(dataAttributesOperation(*document(), {{current(), a}}));
        });
    });
    // (dev_log/knowledge.md) of a variable a plugin read from a file
    m_linkRow = new QWidget(this);
    m_link = new QLabel(m_linkRow);
    m_link->setObjectName(QStringLiteral("VariableLink"));
    m_link->setWordWrap(true);
    auto* unlink = new QPushButton(tr("Unlink"), m_linkRow);
    unlink->setObjectName(QStringLiteral("VariableUnlink"));
    unlink->setToolTip(tr("Make it an ordinary variable, which can be edited and does not change "
                          "with the file"));
    auto* linkLayout = new QVBoxLayout(m_linkRow);
    linkLayout->setContentsMargins(0, 0, 0, 0);
    linkLayout->addWidget(m_link);
    linkLayout->addWidget(unlink, 0, Qt::AlignLeft); // (seen in a narrow window too)
    editorForm()->addRow(tr("Read from"), m_linkRow);
    connect(unlink, &QPushButton::clicked, this, [this] {
        attempt([&] { CommandInterface(*document()).UnlinkDatasets(QStringList{current()}); });
    });
    listBuiltIns(false);
    addInsertButton(m_value);
    addInsertButton(m_error);
    m_written = new QLineEdit(this);
    m_written->setObjectName(QStringLiteral("DefinitionText"));
    editorForm()->addRow(tr("Definition"), m_written);
    m_other = new QLabel(this);
    m_other->setWordWrap(true);
    m_other->setText(tr("This is not a single value, such as a list or an array. It is kept as it "
                        "is written, in Python, and can use other definitions and what is imported "
                        "in the Functions mode, but not datasets."));
    editorLayout()->addWidget(m_other);
    QAction* list = moreMenu()->addAction(tr("New list or array"), this, [this] {
        addMade([this] {
            const QString name = uniquePartName(*document(), QStringLiteral("a"));
            changeDefinition(*document(), {}, name, QStringLiteral("array([1, 2, 3])"));
            return name;
        });
    });
    list->setObjectName(QStringLiteral("NewList"));
    list->setToolTip(tr("Several values with one name, for expressions"));
    addFileActions({DefinitionItem::Kind::Variable});

    m_shown = new QLabel(this);
    m_shown->setObjectName(QStringLiteral("VariableShown"));
    m_shown->setWordWrap(true);
    m_shown->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont f = m_shown->font();
    f.setPointSizeF(f.pointSizeF() * 1.6);
    m_shown->setFont(f);
    previewLayout()->addWidget(m_shown);

    connect(m_kind, &QComboBox::activated, this, &VariablesPane::commit);
    connect(m_value, &QLineEdit::editingFinished, this, &VariablesPane::commit);
    connect(m_error, &QLineEdit::editingFinished, this, &VariablesPane::commit);
    connect(m_format->lineEdit(), &QLineEdit::editingFinished, this, &VariablesPane::commit);
    connect(m_written, &QLineEdit::editingFinished, this, &VariablesPane::commitWritten);
    connect(m_format, &QComboBox::activated, this, &VariablesPane::commit);
    refresh();
}

VariablesPane::~VariablesPane() { disconnectChildren(this); }

bool VariablesPane::hasValue() const {
    return !current().isEmpty() && variableNamed(*document(), current());
}

QList<PartsPane::Row> VariablesPane::rows() const {
    const Document& doc = *document();
    QList<Row> out;
    const QStringList problems = definitionProblems(doc);
    for (const auto& [name, part] : doc.parts())
        if (const auto* v = std::get_if<Variable>(&part)) {
            const auto value = doc.variableValue(name);
            Row r{name, value->ok ? withUnit(variableText(*value, v->kind, v->format),
                                             doc.dataAttributes(name).unit)
                                  : QString()};
            if (!value->ok)
                r.problem = value->problem();
            if (v->link)
                r.note = tr("%1, read from %2")
                             .arg(name, QFileInfo(v->link->filename()).fileName());
            out << r;
        }
    qsizetype i = -1;
    for (const auto& [name, value] : doc.customs(CustomKind::Definition)) {
        ++i;
        if (name.contains(QLatin1Char('(')))
            continue; // (a function)
        if (const auto v = oldConstant(doc, name)) {
            Row r{name, variableText(computeVariable(doc, *v), v->kind, {})};
            r.note = tr("%1 (written as Veusz does)").arg(name);
            out << r;
        } else {
            Row r{name, value.toString()};
            r.problem = problems.value(i);
            r.group = tr("Other definitions");
            out << r;
        }
    }
    return out;
}

void VariablesPane::load(const QString& name) {
    const Document& doc = *document();
    const std::optional<Variable> v = variableNamed(doc, name);
    const bool other = !name.isEmpty() && !v;
    for (QWidget* w : {static_cast<QWidget*>(m_kind), static_cast<QWidget*>(m_value),
                       static_cast<QWidget*>(m_error), static_cast<QWidget*>(m_format),
                       static_cast<QWidget*>(m_unit),
                       m_linkRow})
        editorForm()->setRowVisible(w, v.has_value());
    m_other->setVisible(other);
    editorForm()->setRowVisible(m_written, other);
    m_shown->clear();
    if (other) {
        const QStringList problems = definitionProblems(doc);
        qsizetype i = -1;
        for (const auto& [n, value] : doc.customs(CustomKind::Definition))
            if (++i; n == name) {
                if (!m_written->hasFocus() || !m_written->isModified())
                    m_written->setText(value.toString());
                showProblem(problems.value(i));
            }
    }
    if (!v)
        return;
    // (an operation gives it: only its format is the user's)
    const bool made = !v->from.isEmpty();
    using Kind = Variable::Kind;
    m_kind->setCurrentIndex(m_kind->findData(variableKindName(v->kind)));
    editorForm()->setRowVisible(m_kind, !made);
    editorForm()->setRowVisible(m_value, !made);
    editorForm()->setRowVisible(m_error, !made && v->kind == Kind::Number);
    editorForm()->setRowVisible(m_format, v->kind != Kind::Text);
    // (what was a constant of Veusz has none)
    editorForm()->setRowVisible(m_unit, doc.variable(name) != nullptr);
    // (one read from a file changes with that)
    editorForm()->setRowVisible(m_linkRow, v->link != nullptr);
    m_kind->setEnabled(!v->link);
    m_value->setReadOnly(v->link != nullptr);
    m_error->setReadOnly(v->link != nullptr);
    if (v->link) {
        m_link->setText(QFileInfo(v->link->filename()).fileName());
        m_link->setToolTip(
            tr("%1\nread by %2")
                .arg(QDir::toNativeSeparators(v->link->filename()),
                     v->link->params().value(QStringLiteral("plugin")).toString()));
    }
    // (not under the user's hands: another change may come while typing)
    const auto put = [](QLineEdit* e, const QString& text) {
        if (!e->hasFocus() || !e->isModified())
            e->setText(text);
    };
    put(m_value, v->value);
    put(m_error, v->error);
    const QString unit = doc.dataAttributes(name).unit;
    put(m_unit, unit);
    m_value->setPlaceholderText(v->kind == Kind::Date ? tr("2026-12-25T09:30, or an expression")
                                : v->kind == Kind::Text
                                    ? tr("a text; %{{ a }}% shows variable a")
                                    : tr("a number, or an expression such as mean(y)"));
    const QStringList formats =
        v->kind == Kind::Date
            ? QStringList{QString(), QStringLiteral("%VDY-%VDm-%VDd"),
                          QStringLiteral("%VDH:%VDM:%VDS"), QStringLiteral("%VDY-%VDm-%VDd %VDH:%VDM")}
            : QStringList{QString(), QStringLiteral("%.3g"), QStringLiteral("%.2f"),
                          QStringLiteral("%.2e"), QStringLiteral("%.3Vg"), QStringLiteral("%VE")};
    if (!m_format->lineEdit()->hasFocus() || !m_format->lineEdit()->isModified()) {
        m_format->clear();
        m_format->addItems(formats);
        m_format->lineEdit()->setPlaceholderText(v->kind == Kind::Date ? tr("ISO date")
                                                                       : tr("as its error allows"));
        m_format->setEditText(v->format);
        m_format->lineEdit()->setModified(false);
    }
    const auto kept = doc.variableValue(name);
    const VariableValue value = kept ? *kept : computeVariable(doc, *v);
    if (value.ok)
        m_shown->setText(withUnit(variableText(value, v->kind, v->format), unit));
    else
        showProblem(value.problem());
}

void VariablesPane::commit() {
    Document& doc = *document();
    const QString name = current();
    const std::optional<Variable> old = variableNamed(doc, name);
    if (!old)
        return;
    Variable v = *old;
    v.kind = variableKind(m_kind->currentData().toString());
    v.value = m_value->text();
    v.error = v.kind == Variable::Kind::Number ? m_error->text() : QString();
    v.format = m_format->currentText().trimmed();
    if (v.kind != old->kind)
        v.format.clear();
    for (QLineEdit* e : {m_value, m_error, m_format->lineEdit()})
        e->setModified(false);
    if (v == *old)
        return;
    attempt([&] {
        if (const Analysis* op = doc.analysis(v.from)) {
            Analysis a = *op;
            a.formats[name.mid(v.from.size() + 1)] = v.format;
            doc.applyOperation(OperationPartsSet::one(v.from, a));
            return;
        }
        if (!doc.variable(name)) {
            // an old constant stays one while it can be written as one
            Variable plain;
            plain.value = v.value;
            CustomList list = doc.customs(CustomKind::Definition);
            for (auto& d : list)
                if (d.first == name)
                    d.second = v.value;
            list = orderedDefinitions(list);
            // (it cannot use datasets and variables, only definitions)
            const QStringList inputs = expressionInputs(doc, v.value);
            const bool datasets = std::any_of(inputs.begin(), inputs.end(), [&](const QString& n) {
                return doc.nameTaken(n);
            });
            if (v == plain && !datasets && !v.value.trimmed().isEmpty()) {
                doc.applyOperation(
                    std::make_unique<OperationCustomsSet>(CustomKind::Definition, std::move(list)));
                return;
            }
        }
        Part part = v;
        qualifyPart(doc, part, datapath::folderOf(name));
        doc.applyOperation(std::make_unique<OperationPartsSet>(definitionsToParts(doc, name, part)));
    });
}

void VariablesPane::commitWritten() {
    if (!m_written->isModified())
        return;
    m_written->setModified(false);
    const QString name = current();
    attempt([&] { changeDefinition(*document(), name, name, m_written->text()); });
}

QString VariablesPane::create() {
    const QString name = newName(QStringLiteral("a"));
    Variable v;
    v.value = QStringLiteral("0");
    document()->applyOperation(OperationPartsSet::one(name, v));
    return name;
}

void VariablesPane::copy(const QString& name, const QString& copy) {
    if (const Variable* old = document()->variable(name); old && old->from.isEmpty()) {
        document()->applyOperation(copyDataOperation(*document(), name, copy));
        return;
    } else if (old) {
        // (of an operation: a variable of its own, worth the same)
        Variable v = *old;
        v.value = expressionReference(name, datapath::folderOf(copy));
        v.from.clear();
        document()->applyOperation(OperationPartsSet::one(copy, v));
        return;
    }
    for (const auto& [n, value] : document()->customs(CustomKind::Definition))
        if (n == name) {
            const QString text = value.toString(); // (the list changes)
            changeDefinition(*document(), {}, copy, text);
            return;
        }
}

void VariablesPane::remove(const QString& name) {
    CommandInterface ci(*document());
    if (document()->part(name))
        ci.RemovePart(name);
    else
        ci.RemoveCustom(name);
}

void VariablesPane::rename(const QString& from, const QString& to) {
    renamePart(*document(), from, to);
}

} // namespace feusz::app
