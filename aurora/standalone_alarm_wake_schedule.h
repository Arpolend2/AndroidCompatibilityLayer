#ifndef ACL_STANDALONE_ALARM_WAKE_SCHEDULE_H
#define ACL_STANDALONE_ALARM_WAKE_SCHEDULE_H

#include <QObject>
#include <QCoreApplication>
#include <QEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QPointer>
#include <QTimer>
#include <QThread>
#include <functional>
#include <limits>

class StandaloneAlarmWakeSchedule : public QObject
{
public:
    using Completion = std::function<void(bool)>;
    using Stop = std::function<void(const Completion &)>;
    using Start = std::function<void(qint64, const Completion &)>;

    StandaloneAlarmWakeSchedule(const Stop &stop, const Start &start, QObject *parent = nullptr,
                               int retryMilliseconds = 1000)
        : QObject(parent), m_stop(stop), m_start(start)
    {
        m_retry.setSingleShot(true);
        m_retry.setInterval(retryMilliseconds);
        QObject::connect(&m_retry, &QTimer::timeout, this, [this] { apply(); });
    }

    static int delaySeconds(qint64 deadline, qint64 now)
    {
        if (deadline <= now) return 0;
        const qint64 remaining = deadline - now;
        const qint64 seconds = remaining / 1000 + (remaining % 1000 != 0);
        return int(qMin(seconds, qint64(std::numeric_limits<int>::max())));
    }

    void setDeadline(qint64 deadline)
    {
        if (deadline < -1) {
            qWarning("ACL background: invalid alarm wake deadline");
            return;
        }
        if (!m_requested || m_desired != deadline) {
            m_requested = true;
            m_desired = deadline;
            m_retry.stop();
        }
        apply();
    }

    void postDeadline(qint64 deadline)
    {
        // Guest Java threads have no Qt timer dispatcher.
        QCoreApplication::postEvent(this, new DeadlineEvent(deadline));
    }

    bool pending() const { return m_pending || m_retry.isActive(); }

    bool settleBeforeQuit(int milliseconds = 2000)
    {
        if (m_desired >= 0) {
            // A wake consumed while the GUI held the data lock must be armed again on close.
            m_known = false;
            m_retry.stop();
            apply();
        }
        QElapsedTimer timeout;
        timeout.start();
        do {
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
            if (!pending()) return true;
            QThread::msleep(10);
        } while (timeout.elapsed() < milliseconds);
        return !pending();
    }

protected:
    void customEvent(QEvent *event) override
    {
        if (event->type() == deadlineEventType())
            setDeadline(static_cast<DeadlineEvent *>(event)->deadline);
        else
            QObject::customEvent(event);
    }

private:
    static QEvent::Type deadlineEventType()
    {
        static const int type = QEvent::registerEventType();
        return static_cast<QEvent::Type>(type);
    }

    struct DeadlineEvent : QEvent
    {
        explicit DeadlineEvent(qint64 value) : QEvent(deadlineEventType()), deadline(value) {}
        qint64 deadline;
    };

    void apply()
    {
        if (!m_requested || m_pending || m_retry.isActive() ||
            (m_known && m_applied == m_desired)) return;
        m_pending = true;
        QPointer<StandaloneAlarmWakeSchedule> self(this);
        // Disable cancels a Waiting worker; stop(None) does not.
        m_stop([self](bool success) {
            if (!self) return;
            if (!success) { self->finish(self->m_desired, false); return; }
            const qint64 deadline = self->m_desired;
            if (deadline < 0) { self->finish(deadline, true); return; }
            self->m_start(deadline, [self, deadline](bool started) {
                if (self) self->finish(deadline, started);
            });
        });
    }

    void finish(qint64 deadline, bool success)
    {
        m_pending = false;
        m_known = success;
        m_applied = deadline;
        if (!success && m_desired == deadline) m_retry.start();
        apply();
    }

    Stop m_stop;
    Start m_start;
    QTimer m_retry;
    qint64 m_desired = -1, m_applied = -1;
    bool m_requested = false, m_pending = false, m_known = false;
};

#endif
