// SPDX-License-Identifier: GPL-3.0-or-later
#include "fontdialog.h"

#include "core/document.h"
#include "core/documentfont.h"
#include "core/error.h"
#include "core/operations.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace feusz::app {

DocumentFontDialog::DocumentFontDialog(Document* doc, QWidget* parent) : QDialog(parent), m_doc(doc) {
    setObjectName(QStringLiteral("DocumentFontDialog"));
    setWindowTitle(tr("Font of the document"));
    const DocumentFonts now = documentFonts(*doc);
    auto* l = new QVBoxLayout(this);
    auto* about = new QLabel(tr("One font for all texts of the document. Sizes, bold and italic "
                                "stay as they are."),
                             this);
    about->setWordWrap(true);
    l->addWidget(about);
    auto* form = new QFormLayout;
    m_font = new QComboBox(this);
    m_font->setObjectName(QStringLiteral("DocumentFont"));
    m_font->setEditable(true);
    m_font->setInsertPolicy(QComboBox::NoInsert);
    m_font->addItems(QFontDatabase::families());
    m_font->setCurrentText(now.font);
    form->addRow(tr("Font"), m_font);
    l->addLayout(form);
    if (!now.own.isEmpty()) {
        auto* own = new QLabel(tr("%n setting(s) name a font themselves, and will follow this one:",
                                  nullptr, int(now.own.size())),
                               this);
        own->setWordWrap(true);
        l->addWidget(own);
        auto* list = new QPlainTextEdit(now.own.join(QLatin1Char('\n')), this);
        list->setObjectName(QStringLiteral("DocumentFontOwn"));
        list->setReadOnly(true);
        list->setLineWrapMode(QPlainTextEdit::NoWrap);
        l->addWidget(list, 1);
    }
    QStringList stay;
    if (!now.bound.isEmpty())
        stay << tr("A binding sets these fonts, which stay: %1").arg(now.bound.join(QStringLiteral(", ")));
    if (!now.labels.isEmpty())
        stay << tr("These texts have a font written in them (\\font{…}{…}), which stays: %1")
                    .arg(now.labels.join(QStringLiteral(", ")));
    if (!stay.isEmpty()) {
        auto* staying = new QLabel(stay.join(QLatin1Char('\n')), this);
        staying->setObjectName(QStringLiteral("DocumentFontStay"));
        staying->setTextFormat(Qt::PlainText);
        staying->setWordWrap(true);
        l->addWidget(staying);
    }
    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("DocumentFontNote"));
    m_note->setWordWrap(true);
    l->addWidget(m_note);
    if (now.own.isEmpty())
        l->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    l->addWidget(buttons);
    connect(m_font, &QComboBox::editTextChanged, this, &DocumentFontDialog::update);
    resize(460, now.own.isEmpty() ? 180 : 340);
    update();
}

void DocumentFontDialog::update() {
    const QString font = m_font->currentText().trimmed();
    m_ok->setEnabled(!font.isEmpty());
    // (names such as Serif stand for one the system chooses)
    static const QStringList general{QStringLiteral("Serif"), QStringLiteral("Sans Serif"),
                                     QStringLiteral("Monospace")};
    const bool known = font.isEmpty() || general.contains(font, Qt::CaseInsensitive) ||
                       QFontDatabase::families().contains(font, Qt::CaseInsensitive);
    m_note->setText(known ? QString()
                          : tr("“%1” is not installed on this computer: another font is drawn in "
                               "its place")
                                .arg(font));
    m_note->setVisible(!known);
}

void DocumentFontDialog::accept() {
    try {
        if (auto op = documentFontOperation(*m_doc, m_font->currentText().trimmed()))
            m_doc->applyOperation(std::move(op));
    } catch (const Error& e) {
        QMessageBox::critical(this, tr("Error - Feusz"), e.message());
        return;
    }
    QDialog::accept();
}

} // namespace feusz::app
