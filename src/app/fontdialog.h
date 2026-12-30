// SPDX-License-Identifier: GPL-3.0-or-later
// (Feusz) Edit > Font of the document: one font for all its texts
// (core/documentfont.h).
#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QPushButton;

namespace feusz {
class Document;
} // namespace feusz

namespace feusz::app {

class DocumentFontDialog : public QDialog {
    Q_OBJECT

public:
    explicit DocumentFontDialog(Document* doc, QWidget* parent = nullptr);

    // the font chosen, in the whole document
    void accept() override;

private:
    void update();

    Document* m_doc;
    QComboBox* m_font;
    QLabel* m_note;
    QPushButton* m_ok;
};

} // namespace feusz::app
