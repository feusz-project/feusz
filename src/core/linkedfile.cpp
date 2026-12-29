// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/linkedfile.h"

#include "core/error.h"
#include "core/importplugins.h"
#include "core/pyrepr.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>

#include <algorithm>

namespace feusz {

namespace {

struct ImportCommand {
    QStringList fixed;
    QVariantMap defaults; // but those all have
    QMap<QString, QString> renamed = {};
};

// Veusz' ImportParams* and Feusz' own
const QMap<QString, ImportCommand>& importCommands() {
    const auto s = [](const char* text) { return QString::fromLatin1(text); };
    const QVariant none, no = false, zero = qlonglong(0), empty = QString();
    const QString filename = s("filename");
    const auto matrix = [&](QVariantMap more) {
        more.insert({{s("datastr"), none},
                     {s("transpose"), no},
                     {s("mode"), s("text")},
                     {s("csvdelimiter"), s(",")},
                     {s("csvtextdelimiter"), s("\"")},
                     {s("csvlocale"), s("en_US")}});
        return more;
    };
    static const QMap<QString, ImportCommand> commands{
        {s("ImportFile"),
         {{filename, s("descriptor")},
          {{s("descriptor"), empty},
           {s("useblocks"), no},
           {s("datastr"), none},
           {s("ignoretext"), no},
           {s("blockfolders"), no}}}},
        {s("ImportFileCSV"),
         {{filename},
          {{s("readrows"), no},
           {s("delimiter"), s(",")},
           {s("skipwhitespace"), no},
           {s("textdelimiter"), s("\"")},
           {s("headerignore"), zero},
           {s("rowsignore"), zero},
           {s("blanksaredata"), no},
           {s("numericlocale"), s("en_US")},
           {s("dateformat"), s("YYYY-MM-DD|T|hh:mm:ss")},
           {s("headermode"), s("multi")},
           {s("splitcolumn"), empty},
           {s("headerrows"), empty},
           {s("splitheaders"), no}},
          {{s("prefix"), s("dsprefix")}, {s("suffix"), s("dssuffix")}}}},
        {LinkedFile::excelCommand(),
         {{filename},
          {{s("sheet"), empty},
           {s("readrows"), no},
           {s("headerignore"), zero},
           {s("rowsignore"), zero},
           {s("blanksaredata"), no},
           {s("headermode"), s("multi")},
           {s("splitcolumn"), empty},
           {s("headerrows"), empty},
           {s("splitheaders"), no}}}},
        {s("ImportFile2D"),
         {{filename, s("datasetnames")},
          matrix({{s("datasetnames"), none},
                  {s("xrange"), none},
                  {s("yrange"), none},
                  {s("invertrows"), no},
                  {s("invertcols"), no},
                  {s("gridatedge"), no}})}},
        {s("ImportFileND"),
         {{filename, s("dataset")}, matrix({{s("dataset"), none}, {s("shape"), none}})}},
        {s("ImportFileFITS"),
         {{filename, s("items")},
          {{s("items"), none},
           {s("namemap"), none},
           {s("slices"), none},
           {s("twodranges"), none},
           {s("twod_as_oned"), none},
           {s("wcsmodes"), none}}}},
        {s("ImportFileHDF5"),
         {{filename, s("items")},
          {{s("items"), none},
           {s("namemap"), none},
           {s("slices"), none},
           {s("twodranges"), none},
           {s("twod_as_oned"), none},
           {s("convert_datetime"), none},
           {s("groupfolders"), no}}}},
        {s("ImportFilePlugin"), {{s("plugin"), filename}, {{s("plugin"), none}}}}};
    return commands;
}

} // namespace

bool pyTruth(const QVariant& v) {
    if (!v.isValid() || v.isNull())
        return false;
    switch (v.metaType().id()) {
    case QMetaType::Bool:
        return v.toBool();
    case QMetaType::Int:
    case QMetaType::LongLong:
        return v.toLongLong() != 0;
    case QMetaType::Double:
        return v.toDouble() != 0.0;
    case QMetaType::QString:
        return !v.toString().isEmpty();
    case QMetaType::QVariantMap:
        return !v.toMap().isEmpty();
    default:
        break;
    }
    QVariantList items;
    if (pySequence(v, &items))
        return !items.isEmpty();
    return true;
}

LinkedFile::LinkedFile(QString command, QStringList fixed, QVariantMap defaults, QVariantMap params,
                       QMap<QString, QString> renamed)
    : m_command(std::move(command)), m_fixed(std::move(fixed)), m_defaults(std::move(defaults)),
      m_params(std::move(params)), m_renamed(std::move(renamed)) {}

std::shared_ptr<const LinkedFile> LinkedFile::of(const QString& command,
                                                 const QVariantMap& params) {
    const auto it = importCommands().constFind(command);
    if (it == importCommands().constEnd())
        throw Error(QStringLiteral("'%1' is not a command that imports files").arg(command));
    QVariantMap defaults = it->defaults;
    defaults.insert({{QStringLiteral("filename"), QVariant()},
                     {QStringLiteral("linked"), false},
                     {QStringLiteral("encoding"), QStringLiteral("utf_8")},
                     {QStringLiteral("prefix"), QString()},
                     {QStringLiteral("suffix"), QString()},
                     {QStringLiteral("tags"), QVariant()},
                     {QStringLiteral("renames"), QVariant()}});
    if (command == QLatin1String("ImportFilePlugin")) {
        const auto& plugins = importPlugins();
        const QString plugin = params.value(QStringLiteral("plugin")).toString();
        const auto info = std::find_if(plugins.begin(), plugins.end(),
                                       [&](const ImportPluginInfo& p) { return p.name == plugin; });
        for (const auto& [name, value] : params.asKeyValueRange()) {
            if (defaults.contains(name))
                continue;
            QVariant def;
            // (one that is false or 0 is saved if the plugin's default is not)
            if (!pyTruth(value) && info != plugins.end())
                for (const ImportPluginField& field : info->fields)
                    if (field.name == name)
                        def = field.defaultValue;
            defaults[name] = def;
        }
    }
    return std::make_shared<LinkedFile>(command, it->fixed, defaults, params, it->renamed);
}

std::shared_ptr<const LinkedFile> LinkedFile::withContents(FileContents contents) const {
    auto out = std::make_shared<LinkedFile>(*this);
    out->m_contents = std::move(contents);
    return out;
}

static LinkedFile::FileContents contentsOf(const QString& filename, bool digest) {
    LinkedFile::FileContents out;
    QFile f(filename);
    // (a device or a pipe has no contents to compare)
    if (!QFileInfo(filename).isFile() || !f.open(QIODevice::ReadOnly))
        return out;
    out.size = f.size();
    if (digest) {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (hash.addData(&f))
            out.sha256 = QString::fromLatin1(hash.result().toHex());
    }
    return out;
}

std::shared_ptr<const LinkedFile> LinkedFile::withFileAsItIs() const {
    return withContents(contentsOf(filename(), true));
}

LinkedFile::FileState LinkedFile::fileState(bool digest) const {
    const bool all = digest && !m_contents.sha256.isEmpty();
    const FileContents now = contentsOf(filename(), all);
    if (now.size < 0)
        return FileState::Missing;
    const bool same = (m_contents.size < 0 || now.size == m_contents.size) &&
                      (!all || now.sha256 == m_contents.sha256);
    return same ? FileState::Same : FileState::Changed;
}

QVariantMap LinkedFile::options() const {
    QVariantMap out;
    for (const auto& [par, value] : m_params.asKeyValueRange())
        if (par != QLatin1String("filename") && par != QLatin1String("linked") &&
            par != QLatin1String("renames") && (m_fixed.contains(par) || writes(par)))
            out[par] = value;
    return out;
}

std::shared_ptr<const LinkedFile> LinkedFile::keepingValues(const QString& plugin,
                                                            const QString& filename,
                                                            const QVariantMap& given,
                                                            const QVariantMap& saved) {
    // (ImportFilePlugin()'s own; the others are the plugin's settings)
    QVariantMap defaults{{QStringLiteral("plugin"), QVariant()},
                         {QStringLiteral("filename"), QVariant()},
                         {QStringLiteral("linked"), false},
                         {QStringLiteral("encoding"), QStringLiteral("utf_8")},
                         {QStringLiteral("prefix"), QString()},
                         {QStringLiteral("suffix"), QString()},
                         {QStringLiteral("tags"), QVariant()},
                         {QStringLiteral("renames"), QVariant()}};
    QStringList always;
    for (auto it = given.constBegin(); it != given.constEnd(); ++it)
        if (!defaults.contains(it.key()))
            always << it.key();
    for (const QString& name : always)
        defaults.insert(name, QVariant());
    QVariantMap params = given;
    params[QStringLiteral("plugin")] = plugin;
    params[QStringLiteral("filename")] = filename;
    auto out = std::make_shared<LinkedFile>(
        QStringLiteral("ImportFilePlugin"),
        QStringList{QStringLiteral("plugin"), QStringLiteral("filename")}, defaults, params);
    out->m_keepsValues = true;
    out->m_always = always;
    out->m_saved = saved;
    return out;
}

std::shared_ptr<const LinkedFile> LinkedFile::withProblem(const QString& problem) const {
    auto out = std::make_shared<LinkedFile>(*this);
    out->m_problem = problem;
    return out;
}

QString LinkedFile::filename() const { return m_params.value(QStringLiteral("filename")).toString(); }

bool LinkedFile::writes(const QString& par) const {
    if (m_always.contains(par))
        return true;
    const QVariant def = m_defaults.value(par);
    const QVariant val = m_params.value(par, def);
    // (Veusz leaves out what is false or 0 even where the default is not)
    return (pyTruth(val) || (val.isValid() && pyTruth(def))) && !pyEqual(def, val) &&
           !m_fixed.contains(par) &&
           par != QLatin1String("tags");
}

bool LinkedFile::sameImport(const LinkedFile& other) const {
    const QString plugin = QStringLiteral("plugin");
    return m_command == other.m_command &&
           m_params.value(plugin).toString() == other.m_params.value(plugin).toString() &&
           (filename() == other.filename() || QFileInfo(filename()) == QFileInfo(other.filename()));
}

QString LinkedFile::saveText(const QString& relDir, const QStringList& datasets,
                             const QStringList& variables) const {
    QStringList args;
    for (const QString& par : m_fixed) {
        if (par == QLatin1String("filename")) {
            QString f = relDir.isEmpty() ? filename() : relativeFilePath(filename(), relDir);
            // Veusz does this on Windows only; Feusz always writes '/',
            // which every platform reads
            args << pyReprString(f.replace(QLatin1Char('\\'), QLatin1Char('/')));
        } else {
            args << pyRepr(m_params.value(par));
        }
    }
    // QVariantMap iterates in sorted key order, as Veusz sorts
    for (auto it = m_defaults.constBegin(); it != m_defaults.constEnd(); ++it) {
        const QString& par = it.key();
        if (writes(par))
            args << QStringLiteral("%1=%2").arg(m_renamed.value(par, par),
                                                pyRepr(m_params.value(par, it.value())));
    }
    if (m_keepsValues && !(datasets.isEmpty() && variables.isEmpty())) {
        QVariantMap saved = m_saved;
        const auto put = [&saved](const char* what, const QStringList& names) {
            saved.remove(QLatin1String(what));
            if (!names.isEmpty())
                saved[QLatin1String(what)] = QVariantList(names.begin(), names.end());
        };
        put("datasets", datasets);
        put("variables", variables);
        args << QStringLiteral("saved=") + pyRepr(saved);
    }
    return QStringLiteral("%1(%2)\n").arg(m_command, args.join(QStringLiteral(", ")));
}

std::shared_ptr<const LinkedFile>
LinkedFile::withRenames(const std::map<QString, QString>& names) const {
    const QString key = QStringLiteral("renames");
    if (!m_defaults.contains(key))
        return nullptr;
    const QVariantMap was = m_params.value(key).toMap();
    QVariantMap renames = was;
    for (const auto& [from, to] : names) {
        // (renamed before: the name read from the file is renamed again)
        QString orig = from;
        for (const auto& [read, name] : was.asKeyValueRange())
            if (name.toString() == from)
                orig = read;
        if (orig == to)
            renames.remove(orig); // (back to the name in the file)
        else
            renames[orig] = to;
    }
    QVariantMap params = m_params;
    params[key] = renames.isEmpty() ? QVariant() : QVariant(renames);
    auto out = std::make_shared<LinkedFile>(*this);
    out->m_params = params;
    return out;
}

QString relativeFilePath(const QString& filename, const QString& dir) {
    const QString absFile = QDir::cleanPath(QFileInfo(filename).absoluteFilePath());
    QStringList fileParts = absFile.split(QLatin1Char('/'));
    QStringList dirParts = QDir::cleanPath(QDir(dir).absolutePath()).split(QLatin1Char('/'));

    // if the first non-empty parts differ (e.g. another drive), keep
    // the absolute name
    qsizetype i = 0;
    while (i < fileParts.size() && i < dirParts.size() && fileParts[i].isEmpty() &&
           dirParts[i].isEmpty())
        ++i;
    if (i >= fileParts.size() || i >= dirParts.size() || fileParts[i] != dirParts[i])
        return absFile;

    while (!fileParts.isEmpty() && !dirParts.isEmpty() && fileParts.first() == dirParts.first()) {
        fileParts.removeFirst();
        dirParts.removeFirst();
    }
    QStringList out;
    for (const QString& d : dirParts)
        if (!d.isEmpty())
            out << QStringLiteral("..");
    out << fileParts;
    return out.join(QLatin1Char('/'));
}

namespace {
// the innermost ClipboardText's of this thread
thread_local const QString* g_clipboard = nullptr;
} // namespace

ClipboardText::ClipboardText(QString text) : m_outer(g_clipboard), m_text(std::move(text)) {
    g_clipboard = &m_text;
}

ClipboardText::~ClipboardText() { g_clipboard = m_outer; }

// (A line feed is never within a character, so that lines can be looked
// at one by one.)
QString invalidUtf8(const QByteArray& bytes) {
    if (bytes.isValidUtf8())
        return {};
    int first = 0, count = 0, line = 0;
    for (qsizetype at = 0; at < bytes.size();) {
        qsizetype end = bytes.indexOf('\n', at);
        if (end < 0)
            end = bytes.size();
        ++line;
        if (!QUtf8StringView(bytes.constData() + at, end - at).isValidUtf8() && ++count == 1)
            first = line;
        at = end + 1;
    }
    return count == 1 ? QStringLiteral("Line %1 is not valid UTF-8 text").arg(first)
                      : QStringLiteral("%1 lines are not valid UTF-8 text, the first is line %2")
                            .arg(count)
                            .arg(first);
}

QString readTextFile(const QString& filename, const QString& encoding, qint64 maxBytes) {
    if (filename == clipboardFileName()) {
        if (!g_clipboard)
            throw Error(QStringLiteral("The clipboard can only be read in the import dialog"));
        return maxBytes >= 0 ? g_clipboard->left(maxBytes) : *g_clipboard;
    }
    QFile f(filename);
    if (!f.open(QIODevice::ReadOnly))
        throw Error(QStringLiteral("Cannot read file '%1': %2").arg(filename, f.errorString()));
    const QByteArray bytes = maxBytes >= 0 ? f.read(maxBytes) : f.readAll();

    // Python codec names (case and '-'/'_' insensitive)
    const QString enc = encoding.toLower().replace(QLatin1Char('-'), QLatin1Char('_'));
    QString text;
    auto decode = [&](QStringConverter::Encoding e) {
        QStringDecoder d(e); // skips an initial BOM
        return QString(d(bytes));
    };
    if (enc == QLatin1String("utf_8") || enc == QLatin1String("utf8") ||
        enc == QLatin1String("utf_8_sig") || enc == QLatin1String("u8")) {
        text = decode(QStringConverter::Utf8);
    } else if (enc == QLatin1String("utf_16") || enc == QLatin1String("utf16")) {
        text = decode(QStringConverter::Utf16);
    } else if (enc == QLatin1String("utf_16_le")) {
        text = decode(QStringConverter::Utf16LE);
    } else if (enc == QLatin1String("utf_16_be")) {
        text = decode(QStringConverter::Utf16BE);
    } else if (enc == QLatin1String("utf_32") || enc == QLatin1String("utf32")) {
        text = decode(QStringConverter::Utf32);
    } else if (enc == QLatin1String("latin_1") || enc == QLatin1String("latin1") ||
               enc == QLatin1String("iso8859_1") || enc == QLatin1String("l1")) {
        text = QString::fromLatin1(bytes);
    } else if (enc == QLatin1String("ascii")) {
        QByteArray ascii;
        for (char c : bytes)
            if (static_cast<unsigned char>(c) < 128)
                ascii += c;
        text = QString::fromLatin1(ascii);
    } else {
        QStringDecoder d(encoding.toLatin1().constData());
        if (!d.isValid())
            throw Error(QStringLiteral("Unsupported text encoding '%1'").arg(encoding));
        text = d(bytes);
    }
    // errors='ignore'
    text.remove(QChar::ReplacementCharacter);
    // universal newlines
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

} // namespace feusz
