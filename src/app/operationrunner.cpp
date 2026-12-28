// SPDX-License-Identifier: GPL-3.0-or-later
#include "operationrunner.h"

#include "backgroundwork.h"
#include "userplugins.h"

#include "core/document.h"
#include "core/expression.h"

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <utility>

namespace feusz::app {

struct OperationRunner::Job {
    std::unique_ptr<Document> copy;
    QStringList names;
    std::atomic<bool> cancel{false};
    // (below: by both threads)
    std::mutex mutex;
    QString running;
    QElapsedTimer since;
    std::map<QString, Document::AnalysisRun> runs;
    std::map<QString, qint64> took;
};

OperationRunner::OperationRunner(Document* doc) : m_doc(doc) {
    m_doc->setPluginsWait(true);
    connect(m_doc, &Document::changed, this, [this] { check(true); });
    connect(m_doc, &Document::trustChanged, this, [this] { check(false); });
    connect(&UserPlugins::instance(), &UserPlugins::changed, this, [this] {
        // (what failed may be possible now)
        m_doc->forgetFailedResults();
        check(false);
    });
    check(true);
}

OperationRunner::~OperationRunner() { cancel(); }

QString OperationRunner::running() const {
    if (!m_job)
        return {};
    const std::lock_guard<std::mutex> guard(m_job->mutex);
    return m_job->running;
}

void OperationRunner::cancel() {
    if (!m_job)
        return;
    m_job->cancel = true;
    m_job.reset();
    if (ExpressionEvaluator* e = expressionEvaluator())
        e->stopCancelledPlugins();
}

void OperationRunner::stop() {
    const QString name = running();
    if (name.isEmpty())
        return;
    cancel();
    m_doc->setWaitsForRun(name, true);
    m_doc->tellResults();
}

void OperationRunner::check(bool inChange) {
    if (m_landing)
        return;
    const QStringList names = m_doc->waitingOperations();
    if (m_job) {
        // (one that never ends because of changes in between is slow too)
        QString slow;
        {
            const std::lock_guard<std::mutex> guard(m_job->mutex);
            if (!m_job->running.isEmpty() && m_job->since.elapsed() > m_longest)
                slow = m_job->running;
        }
        cancel();
        if (names.contains(slow)) {
            m_doc->setWaitsForRun(slow, true);
            check(inChange);
            return;
        }
    }
    if (names.isEmpty())
        return;
    auto job = std::make_shared<Job>();
    job->copy = m_doc->snapshot();
    job->copy->setPluginsWait(false);
    job->names = names;
    m_job = job;
    QThread* worker = QThread::create([job] {
        const CancelScope scope(&job->cancel);
        for (const QString& name : job->names) {
            {
                const std::lock_guard<std::mutex> guard(job->mutex);
                job->running = name;
                job->since.start();
            }
            Document::AnalysisRun run = job->copy->currentRun(name);
            if (job->cancel)
                return;
            const std::lock_guard<std::mutex> guard(job->mutex);
            job->took[name] = job->since.elapsed();
            job->runs[name] = std::move(run);
            job->running.clear();
        }
    });
    // (as Python's own threads have on every system)
    worker->setStackSize(16 * 1024 * 1024);
    connect(worker, &QThread::finished, this, [this, job] {
        if (job == m_job)
            land(job, false);
    });
    // (a plugin may never end: it is not waited for)
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
    bool done = false;
    const auto wait = [&] {
        done = worker->wait(LatestWork::moment() < 0 ? QDeadlineTimer(QDeadlineTimer::Forever)
                                                     : QDeadlineTimer(LatestWork::moment()));
    };
    if (ExpressionEvaluator* e = expressionEvaluator())
        e->allowingOtherThreads(wait);
    else
        wait();
    if (done && job == m_job)
        land(job, inChange);
}

void OperationRunner::land(const std::shared_ptr<Job>& job, bool inChange) {
    m_job.reset();
    m_landing = true;
    for (const auto& [name, run] : job->runs) {
        m_doc->setWaitsForRun(name, job->took[name] > m_longest);
        m_doc->keepResult(name, run);
    }
    if (!inChange) // (else what shows the document hears of it anyway)
        m_doc->tellResults();
    m_landing = false;
}

} // namespace feusz::app
