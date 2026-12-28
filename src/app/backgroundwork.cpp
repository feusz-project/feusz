// SPDX-License-Identifier: GPL-3.0-or-later
#include "backgroundwork.h"

#include "core/expression.h"

#include <QApplication>
#include <QDeadlineTimer>
#include <QEvent>
#include <QEventLoop>
#include <QKeyEvent>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace feusz::app {

namespace {

// While the work runs, the window it is for takes no input and is not
// closed, whether the progress dialog is shown yet or not: `parent` (and
// with it the dialog) stays until the worker is done. Closing the dialog
// or Escape in it cancels, but leaves it open until then.
class WaitFilter : public QObject {
public:
    WaitFilter(QWidget* parent, QProgressDialog* progress, std::function<void()> cancel)
        : m_top(top(parent)), m_progress(progress), m_cancel(std::move(cancel)) {
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        switch (event->type()) {
        case QEvent::Close:
        case QEvent::KeyPress:
        case QEvent::KeyRelease:
        case QEvent::Shortcut:
        case QEvent::ShortcutOverride:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::ContextMenu:
        case QEvent::DragEnter:
        case QEvent::Drop:
        case QEvent::TabletPress:
        case QEvent::TouchBegin:
            break;
        default:
            return false;
        }
        auto* w = qobject_cast<QWidget*>(watched);
        if (!w || !m_top || top(w) != m_top)
            return false;
        if (w == m_progress || m_progress->isAncestorOf(w)) {
            const bool escape = event->type() == QEvent::KeyPress &&
                                static_cast<QKeyEvent*>(event)->matches(QKeySequence::Cancel);
            if (event->type() != QEvent::Close && !escape)
                return false;
            m_cancel();
        }
        event->ignore();
        return true;
    }

private:
    static QWidget* top(QWidget* w) {
        while (w && w->parentWidget())
            w = w->parentWidget();
        return w;
    }
    QWidget* m_top;
    QProgressDialog* m_progress;
    std::function<void()> m_cancel;
};

} // namespace

bool runInBackground(QWidget* parent, const QString& label, int total,
                     const std::function<void(const std::atomic<bool>& cancel,
                                              std::atomic<int>& done)>& work) {
    std::atomic<bool> cancel{false};
    std::atomic<int> done{0};
    QThread* worker = QThread::create([&] {
        const CancelScope scope(&cancel);
        work(cancel, done);
    });
    // (as Python's own threads have on every system)
    worker->setStackSize(16 * 1024 * 1024);
    {
        QProgressDialog progress(label, QProgressDialog::tr("Cancel"), 0, std::max(total, 1),
                                 parent);
        progress.setWindowModality(Qt::WindowModal);
        progress.setMinimumDuration(500);
        auto* button = new QPushButton(QProgressDialog::tr("Cancel"));
        progress.setCancelButton(button);
        // (it is not hidden by cancelling: the worker may need a moment)
        QObject::disconnect(&progress, &QProgressDialog::canceled, &progress,
                            &QProgressDialog::cancel);
        const auto stop = [&] {
            cancel = true;
            if (ExpressionEvaluator* e = expressionEvaluator())
                e->stopCancelledPlugins();
            button->setEnabled(false);
        };
        QObject::connect(&progress, &QProgressDialog::canceled, &progress, stop);
        const WaitFilter filter(parent, &progress, stop);
        QEventLoop loop;
        QObject::connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
        QTimer tick;
        QObject::connect(&tick, &QTimer::timeout, [&] {
            if (!cancel)
                progress.setValue(std::min(int(done), std::max(total, 1)));
        });
        tick.start(100);
        worker->start();
        if (!worker->isFinished())
            loop.exec();
        worker->wait();
    }
    delete worker;
    return !cancel;
}

namespace {
int g_latestWait = 60;
}

struct LatestWork::Job {
    std::atomic<bool> cancel{false};
    Show show;
    QThread* worker = nullptr;
};

void LatestWork::setWait(int ms) { g_latestWait = ms; }

int LatestWork::moment() { return g_latestWait; }

LatestWork::~LatestWork() {
    cancel();
    for (QThread* worker : std::exchange(m_workers, {})) {
        wait(worker, -1);
        delete worker;
    }
}

bool LatestWork::wait(QThread* worker, int ms) {
    bool done = false;
    const auto waits = [&] {
        done = worker->wait(ms < 0 ? QDeadlineTimer(QDeadlineTimer::Forever)
                                   : QDeadlineTimer(ms));
    };
    // (the worker may need Python, which this thread may hold)
    if (ExpressionEvaluator* e = expressionEvaluator())
        e->allowingOtherThreads(waits);
    else
        waits();
    return done;
}

bool LatestWork::start(Work work) {
    cancel();
    auto job = std::make_shared<Job>();
    job->worker = QThread::create([job, work = std::move(work)]() mutable {
        const CancelScope scope(&job->cancel);
        job->show = work(job->cancel);
    });
    m_job = job;
    m_workers.push_back(job->worker);
    connect(job->worker, &QThread::finished, this, [this, job] {
        std::erase(m_workers, job->worker);
        job->worker->deleteLater();
        if (job == m_job)
            show();
    });
    job->worker->start();
    if (!wait(job->worker, g_latestWait))
        return false;
    show();
    return true;
}

void LatestWork::cancel() {
    if (m_job)
        m_job->cancel = true;
    m_job.reset();
}

void LatestWork::finish() {
    if (!m_job)
        return;
    wait(m_job->worker, -1);
    show();
}

void LatestWork::show() {
    const std::shared_ptr<Job> job = std::exchange(m_job, nullptr);
    if (job && job->show && !job->cancel)
        job->show();
}

} // namespace feusz::app
