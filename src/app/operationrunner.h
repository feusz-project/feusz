// SPDX-License-Identifier: GPL-3.0-or-later
// Calculates the automatic operations of the user's plugins of a document
// shown in a window on another thread (dev_log/plugin_spec_operations.md).
// One that takes long is calculated again only when the user asks.
#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace feusz {
class Document;
}

namespace feusz::app {

class OperationRunner : public QObject {
    Q_OBJECT

public:
    // (made before what shows the document, so that what is calculated at
    // once is there when that hears of a change)
    explicit OperationRunner(Document* doc);
    ~OperationRunner() override;

    // The one being calculated (empty: none)
    QString running() const;
    // It is stopped, and waits for the user
    void stop();
    void setLongest(int ms) { m_longest = ms; } // (tests)
    int longest() const { return m_longest; }

private:
    struct Job;
    void check(bool inChange);
    void land(const std::shared_ptr<Job>& job, bool inChange);
    void cancel();

    Document* m_doc;
    std::shared_ptr<Job> m_job;
    bool m_landing = false;
    int m_longest = 2000; // (ms)
};

} // namespace feusz::app
