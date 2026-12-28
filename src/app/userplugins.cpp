// SPDX-License-Identifier: GPL-3.0-or-later
#include "userplugins.h"

#include "core/expression.h"
#include "core/preferences.h"
#include "core/pyrepr.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>
#include <memory>
#include <utility>

namespace feusz::app {

namespace {

QString dataFolder() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/Feusz/");
}

QString knownFile() { return dataFolder() + QStringLiteral("plugins.json"); }

const QString& enabledKey() {
    static const QString key = QStringLiteral("plugins_enabled");
    return key;
}
const QString& addedKey() {
    static const QString key = QStringLiteral("plugins_added");
    return key;
}

bool contains(const QStringList& files, const QString& file) {
    return std::any_of(files.begin(), files.end(),
                       [&](const QString& f) { return UserPlugins::same(f, file); });
}

void addTo(QStringList& files, const QString& file) {
    if (!contains(files, file))
        files << file;
}

// Fields as JSON, and back
QJsonObject toJson(const ImportPluginField& f) {
    QJsonObject o{{QStringLiteral("kind"), int(f.kind)},
                  {QStringLiteral("name"), f.name},
                  {QStringLiteral("label"), f.descr},
                  {QStringLiteral("min"), f.minimum},
                  {QStringLiteral("max"), f.maximum},
                  {QStringLiteral("items"), QJsonArray::fromStringList(f.items)}};
    QVariantList list;
    if (f.kind == ImportPluginField::Kind::TextMulti) {
        pySequence(f.defaultValue, &list);
        o[QStringLiteral("default")] = QJsonArray::fromVariantList(list);
    } else {
        o[QStringLiteral("default")] = QJsonValue::fromVariant(f.defaultValue);
    }
    return o;
}

ImportPluginField fieldFromJson(const QJsonObject& o) {
    using Kind = ImportPluginField::Kind;
    ImportPluginField f;
    f.kind = Kind(std::clamp(o[QStringLiteral("kind")].toInt(), 0, int(Kind::Combo)));
    f.name = o[QStringLiteral("name")].toString();
    f.descr = o[QStringLiteral("label")].toString();
    f.minimum = o[QStringLiteral("min")].toInt();
    f.maximum = o[QStringLiteral("max")].toInt();
    for (const QJsonValue& v : o[QStringLiteral("items")].toArray())
        f.items << v.toString();
    const QJsonValue value = o[QStringLiteral("default")];
    switch (f.kind) {
    case Kind::Text:
    case Kind::Combo:
        f.defaultValue = value.toString();
        break;
    case Kind::TextMulti: {
        QVariantList list;
        for (const QJsonValue& v : value.toArray())
            list << v.toString();
        f.defaultValue = QVariant::fromValue(PyTuple{list});
        break;
    }
    case Kind::Bool:
        f.defaultValue = value.toBool();
        break;
    case Kind::Int:
        f.defaultValue = value.toInteger();
        break;
    case Kind::Float:
        f.defaultValue = value.toDouble();
        break;
    }
    return f;
}

QJsonObject toJson(const UserPlugin& p, const QString& stamp) {
    QJsonArray readers;
    for (const ImportPluginInfo& r : p.readers) {
        QJsonArray fields;
        for (const ImportPluginField& f : r.fields)
            fields << toJson(f);
        readers << QJsonObject{{QStringLiteral("name"), r.name},
                               {QStringLiteral("title"), r.title},
                               {QStringLiteral("description"), r.description},
                               {QStringLiteral("extensions"),
                                QJsonArray::fromStringList(r.extensions)},
                               {QStringLiteral("settings"), fields}};
    }
    QJsonArray operations;
    for (const UserPlugin::Operation& o : p.operations)
        operations << QJsonObject{{QStringLiteral("name"), o.name},
                                  {QStringLiteral("title"), o.title},
                                  {QStringLiteral("description"), o.description}};
    return {{QStringLiteral("operations"), operations},
            {QStringLiteral("path"), p.path},       {QStringLiteral("id"), p.id},
            {QStringLiteral("name"), p.name},       {QStringLiteral("version"), p.version},
            {QStringLiteral("stamp"), stamp},       {QStringLiteral("readers"), readers}};
}

UserPlugin pluginFromJson(const QJsonObject& o) {
    UserPlugin p;
    p.path = o[QStringLiteral("path")].toString();
    p.id = o[QStringLiteral("id")].toString();
    p.name = o[QStringLiteral("name")].toString();
    p.version = o[QStringLiteral("version")].toString();
    for (const QJsonValue& v : o[QStringLiteral("readers")].toArray()) {
        const QJsonObject r = v.toObject();
        ImportPluginInfo info;
        info.name = r[QStringLiteral("name")].toString();
        info.title = r[QStringLiteral("title")].toString();
        info.author = p.name;
        info.description = r[QStringLiteral("description")].toString();
        for (const QJsonValue& e : r[QStringLiteral("extensions")].toArray())
            info.extensions << e.toString();
        for (const QJsonValue& f : r[QStringLiteral("settings")].toArray())
            info.fields.push_back(fieldFromJson(f.toObject()));
        p.readers.push_back(std::move(info));
    }
    for (const QJsonValue& v : o[QStringLiteral("operations")].toArray())
        p.operations.push_back({v[QStringLiteral("name")].toString(),
                                v[QStringLiteral("title")].toString(),
                                v[QStringLiteral("description")].toString()});
    return p;
}

} // namespace

UserPlugins& UserPlugins::instance() {
    static UserPlugins plugins;
    return plugins;
}

QString UserPlugins::folder() { return dataFolder() + QStringLiteral("plugins"); }

bool UserPlugins::same(const QString& a, const QString& b) {
    return a == b || QFileInfo(a) == QFileInfo(b);
}

QString UserPlugins::stamp(const QString& file) {
    const QFileInfo info(file);
    if (!info.exists())
        return {};
    const auto of = [](const QFileInfo& f) {
        return QStringLiteral("%1:%2;").arg(f.lastModified().toMSecsSinceEpoch()).arg(f.size());
    };
    if (!info.isDir())
        return of(info);
    QStringList all;
    QDirIterator it(file, {QStringLiteral("*.py")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString name = it.next();
        all << name.mid(file.size()) + QLatin1Char(':') + of(it.fileInfo());
    }
    all.sort();
    return all.join(QString());
}

void UserPlugins::start(const QStringList& files, bool none) {
    m_run.clear();
    for (const QString& f : files)
        m_run << QFileInfo(f).absoluteFilePath();
    m_none = none;
    use();
}

void UserPlugins::use() {
    if (ExpressionEvaluator* e = expressionEvaluator())
        e->setUserPlugins(enabled());
}

QStringList UserPlugins::enabled() const {
    if (m_none)
        return {};
    QStringList out;
    for (const QString& f :
         Preferences::instance().value(enabledKey()).toStringList() + m_run)
        addTo(out, f);
    return out;
}

bool UserPlugins::isForThisRun(const QString& file) const { return contains(m_run, file); }

QStringList UserPlugins::files() const {
    QStringList out;
    for (const QFileInfo& f :
         QDir(folder()).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (f.isDir() ? QFileInfo::exists(f.filePath() + QStringLiteral("/__init__.py"))
                      : f.suffix().toLower() == QLatin1String("py"))
            out << f.absoluteFilePath();
    for (const QString& f : Preferences::instance().value(addedKey()).toStringList() +
                                Preferences::instance().value(enabledKey()).toStringList() + m_run)
        addTo(out, f);
    return out;
}

void UserPlugins::setEnabled(const QStringList& enabled, const QStringList& added) {
    const QStringList before = this->enabled();
    Preferences::instance().setValues({{enabledKey(), enabled}, {addedKey(), added}});
    if (this->enabled() == before)
        return;
    use();
    emit changed();
}

std::vector<UserPlugin> UserPlugins::plugins() const {
    std::vector<UserPlugin> out;
    for (const QString& f : enabled()) {
        if (const Known* k = known(f)) {
            out.push_back(k->plugin);
        } else {
            UserPlugin p;
            p.path = f;
            p.name = QFileInfo(f).fileName();
            out.push_back(std::move(p));
        }
    }
    return out;
}

const ImportPluginInfo* UserPlugins::reader(const QString& name, QString* file) const {
    for (const QString& f : enabled())
        if (const Known* k = known(f))
            for (const ImportPluginInfo& r : k->plugin.readers)
                if (r.name == name) {
                    if (file)
                        *file = f;
                    return &r;
                }
    return nullptr;
}

QString UserPlugins::operationTitle(const QString& name) const {
    for (const QString& f : enabled())
        if (const Known* k = known(f))
            for (const UserPlugin::Operation& o : k->plugin.operations)
                if (o.name == name)
                    return o.title;
    return {};
}

UserPlugins::Known* UserPlugins::known(const QString& file) const {
    load();
    for (Known& k : m_known)
        if (same(k.plugin.path, file))
            return &k;
    return nullptr;
}

void UserPlugins::update(const UserPlugin& plugin) {
    Known* k = known(plugin.path);
    if (!k)
        k = &m_known.emplace_back();
    const auto told = [](const Known& known) {
        return QJsonDocument(toJson(known.plugin, {})).toJson() + known.plugin.problem.toUtf8();
    };
    const QByteArray before = told(*k);
    std::vector<ImportPluginInfo> readers = std::move(k->plugin.readers);
    std::vector<UserPlugin::Operation> operations = std::move(k->plugin.operations);
    k->plugin = plugin;
    // (one with a mistake just made keeps its settings in the dialog)
    if (!plugin.problem.isEmpty()) {
        k->plugin.readers = std::move(readers);
        k->plugin.operations = std::move(operations);
    }
    if (k->plugin.name.isEmpty())
        k->plugin.name = QFileInfo(plugin.path).fileName();
    k->stamp = plugin.problem.isEmpty() ? stamp(plugin.path) : QString();
    save();
    if (told(*k) != before)
        emit changed();
}

void UserPlugins::refresh() {
    ExpressionEvaluator* e = expressionEvaluator();
    if (!e || m_refreshing)
        return;
    QStringList files;
    for (const QString& f : enabled())
        if (const Known* k = known(f); !k || k->stamp.isEmpty() || k->stamp != stamp(f))
            files << f;
    if (files.isEmpty())
        return;
    m_refreshing = true;
    // (it may never end: neither waited for nor deleted then)
    auto found = std::make_shared<std::vector<UserPlugin>>();
    QThread* worker = QThread::create([e, files, found] {
        for (const QString& f : files)
            found->push_back(e->userPlugin(f, ExpressionEvaluator::PluginRun::IfNeeded));
    });
    worker->setStackSize(16 * 1024 * 1024);
    connect(worker, &QThread::finished, this, [this, found] {
        m_refreshing = false;
        for (const UserPlugin& p : *found)
            update(p);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void UserPlugins::load() const {
    if (std::exchange(m_loaded, true))
        return;
    QFile f(knownFile());
    if (!f.open(QIODevice::ReadOnly))
        return;
    for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).array())
        if (UserPlugin p = pluginFromJson(v.toObject()); !p.path.isEmpty())
            // (loaded again if kept by a version that knew no operations)
            m_known.push_back({std::move(p), v[QStringLiteral("operations")].isArray()
                                                 ? v[QStringLiteral("stamp")].toString()
                                                 : QString()});
}

void UserPlugins::save() const {
    QJsonArray all;
    for (const Known& k : m_known)
        if ((!k.plugin.readers.empty() || !k.plugin.operations.empty()) &&
            QFileInfo::exists(k.plugin.path))
            all << toJson(k.plugin, k.stamp);
    // (only a help for the next start)
    QDir().mkpath(dataFolder());
    QSaveFile f(knownFile());
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(all).toJson()) >= 0)
        f.commit();
}

} // namespace feusz::app
