// SPDX-License-Identifier: GPL-3.0-or-later
// Veusz' bundled import plugins (veusz/plugins/importplugin.py), read
// natively: QDP, Numpy NPY and NPZ, binary and Gnuplot 2D files.
#pragma once

#include "core/dataset.h"

#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>

#include <map>
#include <memory>
#include <vector>

namespace feusz {

// Whether Feusz reads files like Veusz' import plugin `name` (its
// ImportPlugin.name, as ImportFilePlugin() gives it).
bool hasImportPlugin(const QString& name);

// (Feusz) Whether `name` is of a reader of a plugin of the user's,
// "<plugin's id>:<reader>" (dev_log/plugin_spec.md). Veusz' have no colon.
bool isUserReader(const QString& name);

// Veusz ImportPlugin.doImport() of plugin `name` for `filename` (found
// already), with the plugin's `fields` (missing ones take their defaults).
// Returns the datasets by name. Throws feusz::Error if the file cannot be
// read or is not valid.
using ImportedDatasets = std::map<QString, std::shared_ptr<const Dataset>>;
ImportedDatasets importWithPlugin(const QString& name, const QString& filename,
                                  const QString& encoding, const QVariantMap& fields);

// A field of an import plugin (Veusz plugins/field.py): what a user gives
// it, as its value is passed in `fields`
struct ImportPluginField {
    enum class Kind {
        Text,      // QString
        TextMulti, // PyTuple of QString (Veusz FieldTextMulti)
        Bool,
        Int,
        Float,
        Combo // one of `items` (QString)
    };
    Kind kind = Kind::Text;
    QString name, descr;
    QVariant defaultValue;
    QStringList items;
    int minimum = -9999999, maximum = 9999999; // (Int)
};

// An import plugin as Veusz' import dialog shows it (Veusz ImportPlugin)
struct ImportPluginInfo {
    QString name, author, description;
    QStringList extensions; // file extensions, with the dot
    std::vector<ImportPluginField> fields;
    QString title = {}; // (a reader of the user's: shown instead of its name)
};

// (Feusz) A plugin of the user's, a Python file or folder, as the window
// shows it
struct UserPlugin {
    QString path, id, name, version;
    // why it cannot be used, or empty; the traceback if its code raised
    // something, and the command that installs what it needs
    QString problem, traceback, command;
    // empty if it was not loaded; `name` is "<id>:<reader>"
    std::vector<ImportPluginInfo> readers;
    // its operations, `name` as AddOperation() takes it
    struct Operation {
        QString name, title, description;
    };
    std::vector<Operation> operations = {};
};

// The plugins Feusz reads, as Veusz registers them (importpluginregistry;
// its example plugin is left out)
const std::vector<ImportPluginInfo>& importPlugins();

// Veusz ImportPlugin.getPreview(): text showing `filename` as plugin
// `name` reads it, and whether it may be imported. Numpy arrays are
// shown with Feusz' own formatting, not numpy's.
struct ImportPluginPreview {
    QString text;
    bool ok = false;
};
ImportPluginPreview importPluginPreview(const QString& name, const QString& filename,
                                        const QString& encoding, const QVariantMap& fields);

} // namespace feusz
