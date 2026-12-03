#ifndef ACL_STANDALONE_ALARM_WAKE_STOP_H
#define ACL_STANDALONE_ALARM_WAKE_STOP_H

#include "standalone_alarm_wake_schedule.h"
#include <RuntimeManager/Task>

class StandaloneAlarmWakeStop : public QObject
{
public:
    StandaloneAlarmWakeStop(RuntimeManager::Task *task,
                            const StandaloneAlarmWakeSchedule::Completion &done)
        : QObject(task), m_task(task), m_done(done)
    {
        m_timeout.setSingleShot(true);
        m_timeout.setTimerType(Qt::PreciseTimer);
        QObject::connect(&m_timeout, &QTimer::timeout, this, [this] {
            qWarning("ACL background: alarm wake cancellation failed; periodic fallback: stop state timed out");
            finish(false);
        });
        QObject::connect(task, &RuntimeManager::Task::stateChanged, this,
            [this](RuntimeManager::Task::State) { check(); });
        m_timeout.start(2000);
        const QPointer<StandaloneAlarmWakeStop> self(this);
        task->stop(RuntimeManager::Task::StopFlag::Disable, [self](const RuntimeManager::Error &error) {
            if (!self || self->m_finished) return;
            if (error.isError()) {
                qWarning("ACL background: alarm wake cancellation failed; periodic fallback: %s",
                         qPrintable(error.message()));
                self->finish(false);
                return;
            }
            self->m_accepted = true;
            self->check();
        });
    }

private:
    void check()
    {
        if (m_accepted && m_task && m_task->state() == RuntimeManager::Task::NotRunning)
            finish(true);
    }

    void finish(bool success)
    {
        if (m_finished) return;
        m_finished = true;
        m_timeout.stop();
        const StandaloneAlarmWakeSchedule::Completion done = m_done;
        deleteLater();
        done(success);
    }

    QPointer<RuntimeManager::Task> m_task;
    StandaloneAlarmWakeSchedule::Completion m_done;
    QTimer m_timeout;
    bool m_accepted = false, m_finished = false;
};

#endif
