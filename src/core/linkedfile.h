// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Files that datasets are linked to (veusz/dataimport/base.py).
//
// A linked dataset is not stored in the saved document; the import
// command is written instead, so the data is read again from the file
// when the document is opened.

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <map>
#include <memory>

namespace feusz {

class LinkedFile {
public:
    // `command`: the import command, e.g. "ImportFile". `fixed`: the
    // parameters written positionally, in order. `defaults`: every
    // parameter of the command with its default (Python values).
    // `params`: the values used, including "filename", the file as found.
    // `renamed`: parameters written under another keyword.
    LinkedFile(QString command, QStringList fixed, QVariantMap defaults, QVariantMap params,
               QMap<QString, QString> renamed = {});

    // (Feusz) The same for a command by its name, whose parameters and defaults
    // are known here. Throws feusz::Error if it is none that imports files.
    static std::shared_ptr<const LinkedFile> of(const QString& command, const QVariantMap& params);

    // (Feusz, dev_log/knowledge.md) A file read by a plugin of the user's: the
    // values are saved with the link, so that they are there without the
    // plugin or the file. `given`: the import's arguments but the plugin
    // and the file, each saved again; `saved`: what the document tells of
    // the values, whose "datasets" and "variables" are given to saveText()
    // anew.
    static std::shared_ptr<const LinkedFile> keepingValues(const QString& plugin,
                                                           const QString& filename,
                                                           const QVariantMap& given,
                                                           const QVariantMap& saved);
    bool keepsValues() const { return m_keepsValues; }

    // the "version" and "sha256" of the plugin that read the values
    const QVariantMap& saved() const { return m_saved; }

    // Whether it is an import of the same file by the same reader
    bool sameImport(const LinkedFile& other) const;

    // Why the file was not read when the document was opened, whose saved
    // values are used then; empty if it was read
    const QString& problem() const { return m_problem; }
    std::shared_ptr<const LinkedFile> withProblem(const QString& problem) const;

    // (Feusz, data_structure.md) What the file was when it was read, so that a
    // document tells whether it has changed: its size (-1: not known) and
    // the digest of its bytes
    struct FileContents {
        qint64 size = -1;
        QString sha256;
    };
    const FileContents& contents() const { return m_contents; }
    std::shared_ptr<const LinkedFile> withContents(FileContents contents) const;
    std::shared_ptr<const LinkedFile> withFileAsItIs() const; // (its contents now)
    // Whether the file is there and as it was read. By its size alone unless
    // `digest`, which reads all of it.
    enum class FileState { Same, Changed, Missing };
    FileState fileState(bool digest = false) const;

    const QString& command() const { return m_command; }
    QString filename() const;
    const QVariantMap& params() const { return m_params; }
    // The parameters saveText() writes, but "filename", "linked" and "renames"
    QVariantMap options() const;

    // Veusz LinkedFileBase._saveHelper(): the command that reloads the
    // file, with the filename relative to `relDir` if given, then every
    // parameter that is set and differs from its default (except tags),
    // sorted by name. `datasets` and `variables`: those whose values are
    // saved with it (if keepsValues()); without them the command reads the
    // file.
    QString saveText(const QString& relDir = {}, const QStringList& datasets = {},
                     const QStringList& variables = {}) const;

    // (Feusz) "ImportFileXLSX", which Veusz does not have at all
    static QString excelCommand() { return QStringLiteral("ImportFileXLSX"); }

    // Veusz OperationDatasetRename.do(): this file with the datasets now
    // named as the keys of `names` read as their values (its renames
    // parameter); nullptr if the command has no renames parameter
    std::shared_ptr<const LinkedFile> withRenames(const std::map<QString, QString>& names) const;

private:
    // (whether saveText() writes parameter `par` as a keyword)
    bool writes(const QString& par) const;
    QString m_command;
    QStringList m_fixed;
    QVariantMap m_defaults, m_params;
    QMap<QString, QString> m_renamed;
    bool m_keepsValues = false;
    QStringList m_always; // (parameters written whatever their value)
    QVariantMap m_saved;
    QString m_problem;
    FileContents m_contents;
};

// Veusz utils.relpath(): `filename` relative to directory `dir`, or the
// absolute filename if they share no root. Uses '/' separators.
QString relativeFilePath(const QString& filename, const QString& dir);

// Veusz utils.openEncoding(): the text of a file decoded with a Python
// codec name (utf_8 skips a BOM; undecodable bytes are dropped), with
// universal newlines. Throws feusz::Error if the file cannot be read or
// the encoding is unknown. With `maxBytes` (>= 0) only that many bytes are
// read (for previews; a character cut at the end is dropped).
// The file "{clipboard}" is the text on the clipboard (Veusz
// openEncoding()), only while a ClipboardText is in scope.
QString readTextFile(const QString& filename, const QString& encoding = QStringLiteral("utf_8"),
                     qint64 maxBytes = -1);

// Where `bytes` are not UTF-8, for the user, or empty
QString invalidUtf8(const QByteArray& bytes);

// Veusz utils.openEncoding(): the file name that reads the clipboard
inline const QString& clipboardFileName() {
    static const QString name = QStringLiteral("{clipboard}");
    return name;
}

// While one exists, readTextFile(clipboardFileName()) gives `text` (the
// GUI puts the clipboard's text here; core has no clipboard). Feusz lets
// only the import dialog read the clipboard: in Veusz an ImportFile()
// command of any document opened reads it, so that saving keeps
// whatever was copied (plan §6).
class ClipboardText {
public:
    explicit ClipboardText(QString text);
    ~ClipboardText();
    ClipboardText(const ClipboardText&) = delete;
    ClipboardText& operator=(const ClipboardText&) = delete;

private:
    const QString* m_outer;
    QString m_text;
};

// Python truth value of a QVariant (None, False, 0, '' and empty
// containers are false).
bool pyTruth(const QVariant& v);

} // namespace feusz
