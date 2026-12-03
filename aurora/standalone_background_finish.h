#ifndef ACL_STANDALONE_BACKGROUND_FINISH_H
#define ACL_STANDALONE_BACKGROUND_FINISH_H

#include <QCoreApplication>
#include <QEvent>
#include <QObject>
#include <atomic>
#include <functional>

class StandaloneBackgroundFinish : public QObject
{
public:
    using Completion = std::function<void(int)>;

    explicit StandaloneBackgroundFinish(const Completion &completion, QObject *parent = nullptr)
        : QObject(parent), m_completion(completion) {}

    bool finish(int status)
    {
        if (m_finished.exchange(true)) return false;
        // Guest Java threads have no Qt timer dispatcher.
        QCoreApplication::postEvent(this, new FinishEvent(status));
        return true;
    }

    bool finished() const { return m_finished.load(); }

protected:
    void customEvent(QEvent *event) override
    {
        if (event->type() != finishEventType()) {
            QObject::customEvent(event);
            return;
        }
        const int status = static_cast<FinishEvent *>(event)->status;
        const Completion completion = m_completion;
        completion(status);
    }

private:
    static QEvent::Type finishEventType()
    {
        static const int type = QEvent::registerEventType();
        return static_cast<QEvent::Type>(type);
    }

    struct FinishEvent : QEvent
    {
        explicit FinishEvent(int value) : QEvent(finishEventType()), status(value) {}
        int status;
    };

    const Completion m_completion;
    std::atomic<bool> m_finished{false};
};

#endif
