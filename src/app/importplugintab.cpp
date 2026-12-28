// SPDX-License-Identifier: GPL-3.0-or-later
#include "importplugintab.h"

#include "backgroundwork.h"
#include "userplugins.h"

#include "core/commandinterface.h"
#include "core/dates.h"
#include "core/document.h"
#include "core/linkedfile.h"
#include "core/preferences.h"
#include "core/pyrepr.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleValidator>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <cmath>

namespace feusz::app {

namespace {

// how much of a file is shown, as text or as bytes
constexpr qint64 kTextBytes = 65536;
constexpr qint64 kHexBytes = 4096;
// how many values of a dataset are shown
constexpr qsizetype kValues = 6;

QString number(double v) { return QString::number(v, 'g', 6); }

// The first values of a dataset
QString firstValues(const Dataset& ds) {
    QStringList out;
    const auto numbers = [&](const Column& c) {
        for (size_t i = 0; i < c.size() && out.size() < kValues; ++i)
            out << number(c[i]);
        return qsizetype(c.size());
    };
    qsizetype count = 0;
    if (const auto* t = dynamic_cast<const DatasetText*>(&ds)) {
        count = t->size();
        for (qsizetype i = 0; i < std::min(count, kValues); ++i) {
            QString text = t->data()[i];
            if (text.size() > 40)
                text = text.left(40) + QChar(0x2026);
            out << text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        }
    } else if (const auto* d = dynamic_cast<const DatasetDateTime*>(&ds)) {
        count = d->size();
        for (qsizetype i = 0; i < std::min(count, kValues); ++i)
            out << dateFloatToString(d->data()[size_t(i)]);
    } else if (const auto* one = dynamic_cast<const Dataset1D*>(&ds)) {
        count = qsizetype(one->data().size());
        for (qsizetype i = 0; i < std::min(count, kValues); ++i) {
            const size_t n = size_t(i);
            QString text = number(one->data()[n]);
            if (one->serr() && n < one->serr()->size())
                text += QChar(0x00b1) + number((*one->serr())[n]);
            out << text;
        }
    } else if (const auto* two = dynamic_cast<const Dataset2D*>(&ds)) {
        if (!two->rows().empty())
            numbers(two->rows().front());
        count = two->size();
    } else if (const auto* nd = dynamic_cast<const DatasetND*>(&ds)) {
        count = numbers(nd->data());
    }
    return out.join(QStringLiteral(", ")) + (count > out.size() ? QStringLiteral(", …") : QString());
}

// `bytes` as offsets, bytes and characters, 16 a line
QString hexDump(const QByteArray& bytes) {
    QString out;
    for (qsizetype at = 0; at < bytes.size(); at += 16) {
        QString hex, text;
        for (qsizetype i = at; i < at + 16; ++i) {
            if (i == at + 8)
                hex += QLatin1Char(' ');
            if (i >= bytes.size()) {
                hex += QLatin1String("   ");
                continue;
            }
            const auto c = static_cast<unsigned char>(bytes[i]);
            hex += QStringLiteral("%1 ").arg(c, 2, 16, QLatin1Char('0'));
            text += c >= 0x20 && c < 0x7f ? QChar(c) : QChar(0x00b7);
        }
        out += QStringLiteral("%1  %2 %3\n").arg(at, 8, 16, QLatin1Char('0')).arg(hex, text);
    }
    return out;
}

// Whether the beginning of a file is not text in the encoding
bool isBinary(QByteArray bytes, const QString& encoding, bool cut) {
    if (encoding.startsWith(QLatin1String("utf_16")) ||
        encoding.startsWith(QLatin1String("utf_32")))
        return false;
    if (bytes.contains('\0'))
        return true;
    if (encoding == QLatin1String("ascii"))
        return std::any_of(bytes.begin(), bytes.end(),
                           [](char c) { return static_cast<unsigned char>(c) > 0x7f; });
    if (!encoding.startsWith(QLatin1String("utf_8")))
        return false; // (nearly all bytes are characters)
    // (a character may be cut at the end)
    for (int i = 0; cut && i < 4 && !bytes.isEmpty(); ++i) {
        const auto c = static_cast<unsigned char>(bytes.back());
        if (c < 0x80)
            break;
        bytes.chop(1);
        if (c >= 0xc0)
            break;
    }
    return !invalidUtf8(bytes).isEmpty();
}

} // namespace

// One reading of a file on a thread. It may never end: nobody waits for it.
struct PluginTab::Job {
    std::atomic<bool> cancel{false};
    std::atomic<bool> reads{false}; // (the plugin is loaded)
    UserPlugin plugin;
    std::shared_ptr<const Read> read;
    QString problem, traceback;
    qint64 took = 0; // ms, without loading the plugin
    QString key;
};

PluginTab::PluginTab(QWidget* parent) : ImportTab(parent) {
    setObjectName(QStringLiteral("PluginTab"));
    m_plugin = new QComboBox(this);
    m_plugin->setObjectName(QStringLiteral("Plugin"));
    m_description = new QLabel(this);
    m_description->setObjectName(QStringLiteral("PluginDescription"));
    m_description->setWordWrap(true);
    m_description->setTextFormat(Qt::PlainText);
    m_fields = new QWidget(this);
    m_fieldsLayout = new QGridLayout(m_fields);
    m_fieldsLayout->setContentsMargins(0, 0, 0, 0);
    m_preview = new QPlainTextEdit(this);
    m_preview->setObjectName(QStringLiteral("Preview"));
    m_preview->setReadOnly(true);
    m_preview->setLineWrapMode(QPlainTextEdit::NoWrap);

    // what the reader is doing, or did
    m_status = new QWidget(this);
    m_message = new QLabel(m_status);
    m_message->setObjectName(QStringLiteral("ReadMessage"));
    m_message->setWordWrap(true);
    m_message->setTextFormat(Qt::PlainText);
    m_message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_details = new QToolButton(m_status);
    m_details->setObjectName(QStringLiteral("ReadDetails"));
    m_details->setText(tr("Details"));
    m_details->setCheckable(true);
    m_details->setToolTip(tr("Show where in the plugin's code this happened"));
    m_read = new QPushButton(tr("Read"), m_status);
    m_read->setObjectName(QStringLiteral("ReadButton"));
    auto* sl = new QHBoxLayout(m_status);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->addWidget(m_message, 1);
    sl->addWidget(m_details);
    sl->addWidget(m_read);

    m_found = new QTreeWidget(this);
    m_found->setObjectName(QStringLiteral("ReadData"));
    m_found->setHeaderLabels({tr("Name"), tr("Kind"), tr("First values")});
    m_found->setRootIsDecorated(false);
    m_found->setUniformRowHeights(true);
    m_result = new QStackedWidget(this);
    m_result->addWidget(m_preview);
    m_result->addWidget(m_found);
    m_filePart = new QWidget(this);
    m_fileTitle = new QLabel(m_filePart);
    m_fileText = new QPlainTextEdit(m_filePart);
    m_fileText->setObjectName(QStringLiteral("FileStart"));
    m_fileText->setReadOnly(true);
    m_fileText->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_fileText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto* fl = new QVBoxLayout(m_filePart);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->addWidget(m_fileTitle);
    fl->addWidget(m_fileText, 1);
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(m_result);
    splitter->addWidget(m_filePart);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);

    // (Veusz import_plugins.ui)
    auto* top = new QHBoxLayout;
    auto* label = new QLabel(tr("&Plugin:"), this);
    label->setBuddy(m_plugin);
    top->addWidget(label);
    top->addWidget(m_plugin, 1);
    auto* previewGroup = new QGroupBox(tr("Preview"), this);
    auto* pl = new QVBoxLayout(previewGroup);
    pl->addWidget(m_status);
    pl->addWidget(splitter, 1);
    auto* params = new QGroupBox(tr("Parameters"), this);
    params->setObjectName(QStringLiteral("PluginParameters"));
    auto* paramsLayout = new QVBoxLayout(params);
    paramsLayout->addWidget(m_fields);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addWidget(m_description);
    layout->addWidget(previewGroup, 1);
    layout->addWidget(params);

    // (not at each letter typed)
    m_delay = new QTimer(this);
    m_delay->setSingleShot(true);
    m_delay->setInterval(250);
    connect(m_delay, &QTimer::timeout, this, &PluginTab::startReading);
    // (nothing flickers for a quick one)
    m_patience = new QTimer(this);
    m_patience->setSingleShot(true);
    m_patience->setInterval(300);
    connect(m_patience, &QTimer::timeout, this, [this] {
        m_message->setText(tr("Reading…"));
        m_read->setText(tr("Cancel"));
        m_details->hide();
    });
    connect(m_read, &QPushButton::clicked, this, &PluginTab::readClicked);
    connect(m_details, &QToolButton::toggled, this, [this](bool on) {
        m_preview->setPlainText(on ? m_traceback : QString());
    });

    // Veusz import_plugin: the plugin chosen last
    updatePlugins();
    if (const int last = m_plugin->findData(
            Preferences::instance().value(QStringLiteral("import_plugin")).toString());
        last >= 0)
        m_plugin->setCurrentIndex(last);
    connect(m_plugin, &QComboBox::currentIndexChanged, this, [this] {
        if (!chosen().isEmpty())
            Preferences::instance().setValue(QStringLiteral("import_plugin"), chosen());
        pluginChanged();
    });
    pluginChanged();
    connect(&UserPlugins::instance(), &UserPlugins::changed, this, &PluginTab::updatePlugins);
    UserPlugins::instance().refresh();
}

PluginTab::~PluginTab() { stopReading(); }

// --------------------------------------------------------------------------
// The plugins and their settings

QString PluginTab::chosen() const { return m_plugin->currentData().toString(); }

void PluginTab::updatePlugins() {
    // the user's first, then those of Feusz
    struct Item {
        QString text, name, problem;
    };
    std::vector<Item> own, builtIn;
    for (const UserPlugin& p : UserPlugins::instance().plugins()) {
        for (const ImportPluginInfo& r : p.readers)
            own.push_back({r.title, r.name, {}});
        // (one with operations only has nothing to offer here)
        if (p.readers.empty() && p.operations.empty())
            own.push_back({tr("%1 (not loaded)").arg(p.name), {},
                           p.problem.isEmpty()
                               ? tr("The plugin was not loaded yet")
                               : tr("The plugin could not be loaded: %1").arg(p.problem)});
    }
    // (readers of one title told apart)
    std::map<QString, int> titles;
    for (const Item& i : own)
        ++titles[i.text];
    for (Item& i : own)
        if (titles[i.text] > 1 && !i.name.isEmpty())
            i.text += QStringLiteral(" (%1)").arg(i.name.section(QLatin1Char(':'), 0, 0));
    for (const ImportPluginInfo& p : importPlugins())
        builtIn.push_back({p.name, p.name, {}});
    for (auto* list : {&own, &builtIn})
        std::stable_sort(list->begin(), list->end(), [](const Item& a, const Item& b) {
            return a.text.localeAwareCompare(b.text) < 0;
        });

    const QString before = chosen();
    const QVariantMap kept = m_info.name.isEmpty() ? QVariantMap() : values();
    {
        const QSignalBlocker block(m_plugin);
        m_plugin->clear();
        for (const auto* list : {&own, &builtIn}) {
            if (list == &builtIn && !own.empty())
                m_plugin->insertSeparator(m_plugin->count());
            for (const Item& i : *list) {
                m_plugin->addItem(i.text, i.name);
                m_plugin->setItemData(m_plugin->count() - 1, i.problem, Qt::ToolTipRole);
            }
        }
        m_plugin->setCurrentIndex(std::max(0, before.isEmpty() ? 0 : m_plugin->findData(before)));
    }
    pluginChanged(chosen() == before ? kept : QVariantMap());
}

QStringList PluginTab::fileTypes() const {
    QStringList types;
    for (const UserPlugin& p : UserPlugins::instance().plugins())
        for (const ImportPluginInfo& r : p.readers)
            types << r.extensions;
    for (const ImportPluginInfo& p : importPlugins())
        types << p.extensions;
    types.removeDuplicates();
    return types;
}

// (Feusz: Veusz does not list them)
QString PluginTab::fileFilter() const { return tr("Files read by plugins"); }

void PluginTab::useFileType(const QString& ext) {
    // (the user's before those of Feusz, and the one chosen if it does)
    if (isUsers() && m_info.extensions.contains(ext))
        return;
    QString found;
    for (const ImportPluginInfo& p : importPlugins())
        if (p.extensions.contains(ext))
            found = p.name;
    for (const UserPlugin& p : UserPlugins::instance().plugins())
        for (const ImportPluginInfo& r : p.readers)
            if (r.extensions.contains(ext))
                found = r.name;
    if (const int i = m_plugin->findData(found); !found.isEmpty() && i >= 0)
        m_plugin->setCurrentIndex(i);
}

QVariantMap PluginTab::values() const {
    QVariantMap v;
    for (size_t i = 0; i < m_info.fields.size() && i < m_controls.size(); ++i) {
        const ImportPluginField& f = m_info.fields[i];
        QWidget* c = m_controls[i];
        QVariant value;
        switch (f.kind) {
        case ImportPluginField::Kind::Text:
            value = static_cast<QLineEdit*>(c)->text();
            break;
        case ImportPluginField::Kind::TextMulti: {
            // (one a line; for the user's none if there is no text)
            QVariantList items;
            const QString text = static_cast<QPlainTextEdit*>(c)->toPlainText();
            if (!isUsers() || !text.isEmpty())
                for (const QString& line : text.split(QLatin1Char('\n')))
                    items << line;
            value = QVariant::fromValue(PyTuple{items});
            break;
        }
        case ImportPluginField::Kind::Bool:
            value = static_cast<QCheckBox*>(c)->isChecked();
            break;
        case ImportPluginField::Kind::Int:
            if (const auto* s = qobject_cast<QSpinBox*>(c)) {
                value = s->value();
                break;
            }
            [[fallthrough]]; // (larger than the box can have)
        case ImportPluginField::Kind::Float: {
            const QString text = static_cast<QLineEdit*>(c)->text().trimmed();
            bool ok = false;
            if (f.kind == ImportPluginField::Kind::Int) {
                const qlonglong n = text.toLongLong(&ok);
                value = ok ? QVariant(n) : QVariant(text);
                break;
            }
            const double d = QLocale::c().toDouble(text, &ok);
            // (the user's readers say what is wrong with the text)
            value = ok ? QVariant(d) : isUsers() ? QVariant(text) : f.defaultValue.toDouble();
            break;
        }
        case ImportPluginField::Kind::Combo:
            value = static_cast<QComboBox*>(c)->currentText();
            break;
        }
        v.insert(f.name, value);
    }
    return v;
}

void PluginTab::pluginChanged(const QVariantMap& kept) {
    using Kind = ImportPluginField::Kind;
    stopReading();
    const QString before = m_info.name;
    for (QWidget* w : m_fields->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        delete w;
    m_controls.clear();
    m_info = {};
    m_path.clear();
    const QString name = chosen();
    if (isUserReader(name)) {
        if (const ImportPluginInfo* r = UserPlugins::instance().reader(name, &m_path))
            m_info = *r;
    } else {
        for (const ImportPluginInfo& p : importPlugins())
            if (p.name == name)
                m_info = p;
    }
    if (m_info.name != before)
        m_slow = false;
    m_key.clear();
    m_done.reset();
    m_filePart->setVisible(isUsers());
    m_status->setVisible(isUsers());

    // (built-in ones are shown as chosen, as in Veusz)
    const auto edited = [this] {
        if (isUsers())
            Q_EMIT previewChanged();
    };
    int row = 0;
    for (const ImportPluginField& f : m_info.fields) {
        const QVariant value = kept.value(f.name, f.defaultValue);
        QWidget* c = nullptr;
        switch (f.kind) {
        case Kind::Text:
            c = new QLineEdit(value.toString(), m_fields);
            break;
        case Kind::TextMulti: {
            auto* e = new QPlainTextEdit(m_fields);
            QStringList lines;
            QVariantList items;
            pySequence(value, &items);
            for (const QVariant& item : items)
                lines << item.toString();
            e->setPlainText(lines.join(QLatin1Char('\n')));
            e->setToolTip(tr("One item a line"));
            e->setMaximumHeight(e->fontMetrics().lineSpacing() * 4 + 12);
            connect(e, &QPlainTextEdit::textChanged, this, edited);
            c = e;
            break;
        }
        case Kind::Bool: {
            auto* b = new QCheckBox(m_fields);
            b->setChecked(value.toBool());
            connect(b, &QCheckBox::toggled, this, edited);
            c = b;
            break;
        }
        case Kind::Int: {
            const qlonglong n = value.toLongLong();
            if (n != qlonglong(int(n)) || f.defaultValue.toLongLong() != f.defaultValue.toInt()) {
                c = new QLineEdit(QString::number(n), m_fields);
                break;
            }
            auto* s = new QSpinBox(m_fields);
            s->setRange(f.minimum, f.maximum);
            s->setValue(int(n));
            connect(s, &QSpinBox::valueChanged, this, edited);
            c = s;
            break;
        }
        case Kind::Float: {
            const QString text =
                value.typeId() == QMetaType::QString ? value.toString()
                : isUsers() ? QString::number(value.toDouble(), 'g', QLocale::FloatingPointShortest)
                            : QString::number(value.toDouble());
            auto* e = new QLineEdit(text, m_fields);
            auto* v = new QDoubleValidator(e);
            v->setLocale(QLocale::c());
            e->setValidator(v);
            c = e;
            break;
        }
        case Kind::Combo: {
            auto* b = new QComboBox(m_fields);
            b->addItems(f.items);
            b->setCurrentText(f.defaultValue.toString());
            b->setCurrentText(value.toString());
            connect(b, &QComboBox::currentIndexChanged, this, edited);
            c = b;
            break;
        }
        }
        if (auto* e = qobject_cast<QLineEdit*>(c))
            connect(e, &QLineEdit::textChanged, this, edited);
        c->setObjectName(f.name);
        auto* label = new QLabel(f.descr, m_fields);
        label->setBuddy(c);
        m_fieldsLayout->addWidget(label, row, 0);
        m_fieldsLayout->addWidget(c, row, 1);
        m_controls.push_back(c);
        ++row;
    }
    if (isUsers()) {
        QString about = m_info.author;
        for (const UserPlugin& p : UserPlugins::instance().plugins())
            if (UserPlugins::same(p.path, m_path))
                about = tr("%1, version %2").arg(p.name, p.version);
        m_description->setText(about + (m_info.description.isEmpty()
                                            ? QString()
                                            : QLatin1Char('\n') + m_info.description));
    } else if (m_info.name.isEmpty()) {
        m_description->setText(m_plugin->currentData(Qt::ToolTipRole).toString());
        m_result->setCurrentWidget(m_preview);
    } else {
        m_result->setCurrentWidget(m_preview);
        m_description->setText(
            QStringLiteral("%1 (%2)\n%3").arg(m_info.name, m_info.author, m_info.description));
    }
    Q_EMIT previewChanged();
}

// --------------------------------------------------------------------------
// The preview

bool PluginTab::event(QEvent* event) {
    // (the file or the plugin may have been edited in another program)
    if (event->type() == QEvent::WindowActivate && isUsers() && !m_file.isEmpty())
        QTimer::singleShot(0, this, [this] { Q_EMIT previewChanged(); });
    return ImportTab::event(event);
}

bool PluginTab::preview(const QString& filename, const QString& encoding) {
    m_file = filename;
    m_encoding = encoding;
    const QFileInfo info(filename);
    const bool there = info.isFile() && info.isReadable();
    if (!isUsers()) {
        // Veusz doPreview()
        if (!there || m_info.name.isEmpty()) {
            m_preview->setPlainText(QString());
            return false;
        }
        const ImportPluginPreview r =
            importPluginPreview(m_info.name, filename, encoding, values());
        m_preview->setPlainText(r.text);
        return r.ok;
    }
    showFile();
    if (!there) {
        stopReading();
        m_key.clear();
        m_done.reset();
        showState(State::Empty, filename == clipboardFileName()
                                    ? tr("This plugin reads files only, not the clipboard")
                                    : QString());
        return false;
    }
    if (const QString now = key(filename); now != m_key) {
        // (stopReading() may find that it is slow)
        stopReading();
        m_key = now;
        m_done.reset();
        if (m_slow) {
            showState(State::NotRead,
                      tr("Reading takes long, so it is not done again by itself. Press Read to "
                         "see what is read with these settings."));
        } else {
            m_state = State::Reading;
            m_delay->start();
        }
    }
    return m_state == State::NotRead || m_state == State::Done;
}

QString PluginTab::key(const QString& file) const {
    const QFileInfo info(file);
    return QStringList{m_info.name,
                       info.absoluteFilePath(),
                       QString::number(info.size()),
                       QString::number(info.lastModified().toMSecsSinceEpoch()),
                       m_encoding,
                       pyRepr(values()),
                       UserPlugins::stamp(m_path)}
        .join(QLatin1Char('\n'));
}

void PluginTab::startReading() {
    m_delay->stop();
    ExpressionEvaluator* evaluator = expressionEvaluator();
    if (!evaluator) {
        showState(State::Failed, tr("This build of Feusz has no Python"));
        Q_EMIT importable(false);
        return;
    }
    auto job = std::make_shared<Job>();
    job->key = m_key;
    m_job = job;
    m_state = State::Reading;
    m_patience->start();
    // (as Python's own threads have on every system)
    QThread* worker = QThread::create([job, evaluator, path = m_path, name = m_info.name,
                                       file = QFileInfo(m_file).absoluteFilePath(),
                                       encoding = m_encoding, settings = values()] {
        const CancelScope scope(&job->cancel);
        job->plugin = evaluator->userPlugin(path, ExpressionEvaluator::PluginRun::IfNeeded);
        QElapsedTimer time;
        time.start();
        job->reads = true;
        try {
            job->read = std::make_shared<const Read>(
                evaluator->readWithPlugin(name, file, encoding, settings));
        } catch (const ExpressionEvaluator::PluginError& e) {
            job->problem = e.message();
            job->traceback = e.traceback();
        } catch (const Error& e) {
            job->problem = e.message();
        }
        job->took = time.elapsed();
    });
    worker->setStackSize(16 * 1024 * 1024);
    // (one that never ends is not deleted)
    connect(worker, &QThread::finished, this, [this, job] { finished(job); });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void PluginTab::stopReading() {
    m_delay->stop();
    m_patience->stop();
    if (!m_job)
        return;
    m_job->cancel = true;
    m_job.reset();
    if (ExpressionEvaluator* e = expressionEvaluator())
        e->stopCancelledPlugins();
}

void PluginTab::finished(const std::shared_ptr<Job>& job) {
    if (job != m_job)
        return;
    m_job.reset();
    m_patience->stop();
    m_slow = job->took > kSlow;
    if (job->read) {
        m_done = job->read;
        showRead(*m_done);
    } else {
        showState(State::Failed, job->problem, job->traceback);
    }
    // (its file changed since it was loaded: other settings, perhaps, so
    // that it is read again)
    const bool there = m_state == State::Done;
    UserPlugins::instance().update(job->plugin);
    if (m_key == job->key)
        Q_EMIT importable(there);
}

void PluginTab::readClicked() {
    if (m_job) {
        const bool slow = m_job->reads;
        stopReading();
        m_slow = m_slow || slow;
        showState(State::NotRead, tr("Reading was stopped"));
        Q_EMIT importable(true);
        return;
    }
    if (!isUsers() || !QFileInfo(m_file).isFile())
        return;
    m_done.reset();
    m_key = key(m_file);
    startReading();
    Q_EMIT importable(false);
}

void PluginTab::showState(State state, const QString& message, const QString& traceback) {
    m_state = state;
    m_traceback = traceback;
    m_message->setText(message);
    m_read->setText(tr("Read"));
    m_read->setEnabled(state != State::Empty);
    m_details->setChecked(false);
    m_details->setVisible(!traceback.isEmpty());
    m_preview->clear();
    m_result->setCurrentWidget(state == State::Done ? static_cast<QWidget*>(m_found)
                                                    : m_preview);
}

void PluginTab::showRead(const Read& read) {
    m_found->clear();
    for (const auto& [name, ds] : read.datasets) {
        auto* item = new QTreeWidgetItem(m_found, {name, datasetDescription(*ds),
                                                   firstValues(*ds)});
        item->setToolTip(2, item->text(2));
    }
    // (the single values, which become variables)
    for (const auto& [name, v] : read.values) {
        const QString kind = v.kind == QLatin1String("text")   ? tr("Variable (text)")
                             : v.kind == QLatin1String("date") ? tr("Variable (date and time)")
                                                               : tr("Variable (number)");
        auto* item = new QTreeWidgetItem(
            m_found, {name, kind, v.error.isEmpty() ? v.value : v.value + QChar(0x00b1) + v.error});
        item->setToolTip(2, item->text(2));
    }
    for (int i = 0; i < 2; ++i)
        m_found->resizeColumnToContents(i);
    QString what = tr("%n dataset(s) read", nullptr, int(read.datasets.size()));
    if (!read.values.empty())
        what += tr(", %n variable(s)", nullptr, int(read.values.size()));
    QStringList lines{what};
    for (const QString& w : read.warnings)
        lines << tr("Warning: %1").arg(w);
    showState(State::Done, lines.join(QLatin1Char('\n')));
}

void PluginTab::showFile() {
    const QFileInfo info(m_file);
    const QString shown = QStringLiteral("%1\n%2\n%3\n%4")
                              .arg(m_file, m_encoding)
                              .arg(info.size())
                              .arg(info.lastModified().toMSecsSinceEpoch());
    if (std::exchange(m_fileShown, shown) == shown)
        return;
    m_fileTitle->clear();
    m_fileText->clear();
    QFile f(m_file);
    if (!info.isFile() || !f.open(QIODevice::ReadOnly))
        return;
    const QByteArray bytes = f.read(kTextBytes);
    const bool cut = info.size() > bytes.size();
    if (isBinary(bytes, m_encoding, cut)) {
        const QByteArray start = bytes.left(kHexBytes);
        m_fileText->setPlainText(hexDump(start));
        m_fileTitle->setText(info.size() > start.size() ? tr("The start of the file (bytes)")
                                                        : tr("The file (bytes)"));
        return;
    }
    try {
        m_fileText->setPlainText(readTextFile(m_file, m_encoding, kTextBytes));
        m_fileTitle->setText(cut ? tr("The start of the file") : tr("The file"));
    } catch (const Error& e) {
        m_fileTitle->setText(e.message());
    }
}

// --------------------------------------------------------------------------
// Importing

bool PluginTab::prepare(const QStringList& files, const QString& encoding) {
    m_prepared.clear();
    if (!isUsers())
        return true;
    m_encoding = encoding;
    // what is shown is what is imported, if nothing changed since
    QStringList left;
    for (const QString& file : files) {
        if (m_state == State::Done && m_done && key(file) == m_key)
            m_prepared[QFileInfo(file).absoluteFilePath()] = m_done;
        else
            left << QFileInfo(file).absoluteFilePath();
    }
    ExpressionEvaluator* evaluator = expressionEvaluator();
    if (left.isEmpty() || !evaluator)
        return true;
    stopReading();
    std::vector<std::shared_ptr<const Read>> read;
    QString problem, traceback;
    const bool done = runInBackground(
        window(), tr("Reading %n file(s)…", nullptr, int(left.size())), int(left.size()),
        [&, name = m_info.name, settings = values()](const std::atomic<bool>& cancel,
                                                     std::atomic<int>& count) {
            for (const QString& file : left) {
                if (cancel)
                    return;
                try {
                    read.push_back(std::make_shared<const Read>(
                        evaluator->readWithPlugin(name, file, encoding, settings)));
                } catch (const ExpressionEvaluator::PluginError& e) {
                    problem = e.message();
                    traceback = e.traceback();
                } catch (const Error& e) {
                    problem = e.message();
                }
                if (!problem.isEmpty()) {
                    if (files.size() > 1)
                        problem = QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(), problem);
                    return;
                }
                ++count;
            }
        });
    if (done && problem.isEmpty()) {
        for (qsizetype i = 0; i < left.size(); ++i)
            m_prepared[left[i]] = read[size_t(i)];
        return true;
    }
    m_prepared.clear();
    if (done)
        showState(State::Failed, problem, traceback);
    else
        showState(State::NotRead, tr("Reading was stopped: nothing was imported"));
    Q_EMIT importable(!done || files.size() > 1);
    return false;
}

QStringList PluginTab::import(CommandInterface& ci, const Args& a) {
    // Veusz doImport()
    CommandInterface::FilePluginImport args;
    args.prefix = a.prefix;
    args.suffix = a.suffix;
    args.encoding = a.encoding;
    args.linked = a.linked;
    args.fields = values();
    if (const auto it = m_prepared.find(a.filename); it != m_prepared.end())
        args.read = it->second;
    ci.takeWarnings();
    const QStringList names = ci.ImportFilePlugin(m_info.name, a.filename, args);
    QStringList lines =
        QStringList{tr("Imported data for datasets:")} + descriptions(ci.document(), names);
    if (args.read)
        for (const auto& [name, v] : args.read->values)
            lines << tr("%1: variable").arg(a.prefix + name + a.suffix);
    if (isUsers())
        for (const QString& w : ci.takeWarnings())
            lines << tr("Warning: %1").arg(w);
    return lines;
}

void PluginTab::showResult(const QStringList& lines) {
    m_prepared.clear();
    if (isUsers()) {
        m_message->setText(tr("Imported"));
        m_result->setCurrentWidget(m_preview);
    }
    m_preview->setPlainText(lines.join(QLatin1Char('\n')));
}

void PluginTab::showError(const QString& message) {
    m_prepared.clear();
    if (isUsers()) {
        m_message->setText(message);
        return;
    }
    m_preview->setPlainText(message);
}

} // namespace feusz::app
