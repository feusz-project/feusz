// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class QThread;
class QWidget;

namespace feusz::app {

// (Feusz, review 9eb892f #12) Runs `work` on a worker thread while the
// window stays responsive, showing `label` with a progress bar of `total`
// steps and Cancel after a short while. `work` gets the cancel flag (set
// by Cancel; also stops rendering and evaluation on its thread, see
// CancelScope) and the steps done so far, to update. It must not touch
// the GUI or the document shown: use a snapshot (Document::snapshot()).
// Returns false if it was cancelled.
bool runInBackground(QWidget* parent, const QString& label, int total,
                     const std::function<void(const std::atomic<bool>& cancel,
                                              std::atomic<int>& done)>& work);

// Something drawn again and again, as what it is of changes: on a worker
// thread, and only the latest of them.
class LatestWork : public QObject {
public:
    // what is done with what was drawn, on the thread of this object
    using Show = std::function<void()>;
    // done on the worker: it must not touch the GUI or the document shown.
    // `cancel`: something newer is asked for (it holds for rendering and
    // expressions already)
    using Work = std::function<Show(const std::atomic<bool>& cancel)>;

    explicit LatestWork(QObject* parent = nullptr) : QObject(parent) {}
    ~LatestWork() override;
    // The work of before is cancelled, and what it gives not shown. Whether
    // this one was done, and shown, within a moment (setWait())
    bool start(Work work);
    void cancel();
    void finish(); // waited for, and shown
    bool isRunning() const { return m_job != nullptr; }
    // how long start() waits (ms; -1: to the end). Default 60
    static void setWait(int ms);
    static int moment();

private:
    struct Job;
    bool wait(QThread* worker, int ms);
    void show();
    std::shared_ptr<Job> m_job;
    std::vector<QThread*> m_workers;
};

} // namespace feusz::app
