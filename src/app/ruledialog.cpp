// SPDX-License-Identifier: GPL-3.0-or-later
#include "ruledialog.h"

#include "uicolors.h"

#include "core/datapath.h"
#include "core/datatree.h"
#include "core/document.h"
#include "core/error.h"
#include "core/operations.h"
#include "core/rules.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace feusz::app {

RuleDialog::RuleDialog(Document* doc, const QString& operation, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_operation(operation) {
    setObjectName(QStringLiteral("RuleDialog"));
    setWindowTitle(tr("Do this in other folders"));
    const QString folder = datapath::folderOf(operation);
    m_base = datapath::folderOf(folder);
    auto* l = new QVBoxLayout(this);
    auto* about = new QLabel(tr("“%1” becomes a rule: it is done in each of these folders with the "
                                "same settings, also in those that come later.")
                                 .arg(operation),
                             this);
    about->setWordWrap(true);
    l->addWidget(about);
    auto* form = new QFormLayout;
    m_each = new QLineEdit(patternFor(*doc, similarFolders(*doc, folder)), this);
    m_each->setObjectName(QStringLiteral("RuleFolders"));
    m_each->setToolTip(tr("“*” stands for any letters and “?” for one: run*. Several with commas "
                          "between them"));
    form->addRow(tr("Folders"), m_each);
    m_name = new QLineEdit(datapath::leafOf(uniqueDataPath(
                               *doc, datapath::joined(m_base, datapath::leafOf(operation) +
                                                                  QStringLiteral("_rule")))),
                           this);
    m_name->setObjectName(QStringLiteral("RuleName"));
    form->addRow(tr("Name of the rule"), m_name);
    l->addLayout(form);
    m_folders = new QTreeWidget(this);
    m_folders->setObjectName(QStringLiteral("RuleMembers"));
    m_folders->setRootIsDecorated(false);
    m_folders->setHeaderLabels({tr("Folder"), tr("Note")});
    m_folders->header()->setStretchLastSection(true);
    l->addWidget(m_folders, 1);
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("RuleNote"));
    m_note->setWordWrap(true);
    l->addWidget(m_note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setObjectName(QStringLiteral("RuleOk"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    l->addWidget(buttons);
    connect(m_each, &QLineEdit::textChanged, this, &RuleDialog::update);
    connect(m_name, &QLineEdit::textChanged, this, &RuleDialog::update);
    resize(520, 420);
    update();
}

QString RuleDialog::rulePath() const {
    return datapath::joined(m_base, m_name->text().trimmed());
}

void RuleDialog::update() {
    m_folders->clear();
    const QStringList patterns = folderPatterns(m_each->text());
    QString why = patternProblem(patterns);
    if (why.isEmpty()) {
        bool own = false;
        int taken = 0;
        for (const RuleMember& m :
             ruleMembers(*m_doc, rulePath(), patterns, datapath::leafOf(m_operation))) {
            auto* i = new QTreeWidgetItem(m_folders, {m.folder});
            if (m.path == m_operation) {
                own = true;
                i->setText(1, tr("this one"));
            } else if (!m.problem.isEmpty()) {
                ++taken;
                i->setText(1, m.problem);
                i->setForeground(1, errorTextColor());
            } else if (const QStringList none = missingInputs(*m_doc, m_operation, m.folder);
                       !none.isEmpty()) {
                i->setText(1, tr("It has no %1").arg(none.join(QStringLiteral(", "))));
                i->setForeground(1, errorTextColor());
            }
        }
        m_folders->resizeColumnToContents(0);
        if (!own)
            why = tr("The folder of “%1” is not one of them").arg(m_operation);
        else if (taken)
            why = tr("Rename what is there first, or leave those folders out");
    }
    const QString name = m_name->text().trimmed();
    if (why.isEmpty()) {
        why = name.contains(datapath::kSeparator) ? tr("The name cannot have a “/”")
                                                  : partNameProblem(name);
        if (why.isEmpty() && dataPathTaken(*m_doc, rulePath()))
            why = tr("The name “%1” is used already").arg(name);
    }
    m_note->setText(why);
    m_note->setVisible(!why.isEmpty());
    m_ok->setEnabled(why.isEmpty());
}

QString RuleDialog::apply() {
    const QString path = rulePath();
    m_doc->applyOperation(
        ruleFromOperation(*m_doc, m_operation, path, folderPatterns(m_each->text())));
    return path;
}

} // namespace feusz::app
