// SPDX-License-Identifier: GPL-3.0-or-later
// The Plugins tab of the import dialog (Veusz dialog_plugin.py
// ImportTabPlugins): a plugin chosen, with controls for its settings.
// (Feusz, dev_log/plugin_spec.md) The user's readers are here too. They run
// on a thread, a moment after something changed, and what they gave is shown
// beside the file itself; it is what Import then puts in the document.
#pragma once

#include "importdialog.h"

#include "core/expression.h"
#include "core/importplugins.h"

#include <QElapsedTimer>

#include <map>
#include <memory>
#include <optional>
#include <vector>

class QComboBox;
class QGridLayout;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTimer;
class QToolButton;
class QTreeWidget;

namespace feusz::app {

class PluginTab final : public ImportTab {
    Q_OBJECT

public:
    explicit PluginTab(QWidget* parent);
    ~PluginTab() override;

    QStringList fileTypes() const override;
    QString fileFilter() const override;
    void useFileType(const QString& ext) override;
    void reset() override {} // (Veusz keeps the plugin and its fields)
    bool preview(const QString& filename, const QString& encoding) override;
    bool prepare(const QStringList& files, const QString& encoding) override;
    QStringList import(CommandInterface& ci, const Args& args) override;
    void showResult(const QStringList& lines) override;
    void showError(const QString& message) override;

    // the fields' values, as passed to the plugin
    QVariantMap values() const;

    // Reading that takes longer (ms) is not started again by itself
    static constexpr int kSlow = 2000;

protected:
    bool event(QEvent* event) override;

private:
    using Read = ExpressionEvaluator::PluginRead;
    struct Job;
    enum class State { Empty, Reading, NotRead, Failed, Done };

    // the plugins in the list, with the one chosen kept if it is there
    void updatePlugins();
    // Veusz pluginChanged(): controls for the plugin's fields; `kept`: values
    // they get
    void pluginChanged(const QVariantMap& kept = {});
    QString chosen() const;
    bool isUsers() const { return isUserReader(m_info.name); }
    // What the result depends on
    QString key(const QString& file) const;

    void startReading();
    void stopReading();
    void finished(const std::shared_ptr<Job>& job);
    void readClicked();
    void showState(State state, const QString& message = {}, const QString& traceback = {});
    void showRead(const Read& read);
    void showFile();

    QComboBox* m_plugin;
    QLabel* m_description;
    QWidget* m_fields;
    QGridLayout* m_fieldsLayout;
    std::vector<QWidget*> m_controls;
    QPlainTextEdit* m_preview;
    // for the user's readers
    QWidget* m_status;
    QLabel* m_message;
    QToolButton* m_details;
    QPushButton* m_read;
    QStackedWidget* m_result;
    QTreeWidget* m_found;
    QWidget* m_filePart;
    QLabel* m_fileTitle;
    QPlainTextEdit* m_fileText;
    QTimer* m_delay;
    QTimer* m_patience;

    ImportPluginInfo m_info; // the plugin chosen (no name: none)
    QString m_path;          // the file of its plugin
    QString m_file, m_encoding;
    QString m_fileShown;
    QString m_key; // of the result shown, or being read
    QString m_traceback;
    State m_state = State::Empty;
    bool m_slow = false;
    std::shared_ptr<Job> m_job;
    std::shared_ptr<const Read> m_done;
    // what doImport() puts in the document, by file
    std::map<QString, std::shared_ptr<const Read>> m_prepared;
};

} // namespace feusz::app
