#include "standalone_start.h"

#include <RuntimeManager/IntentsInvoker>

#include <QJsonObject>
#include <QRegularExpression>
#include <QTimer>

StandaloneStart::StandaloneStart(QObject *parent)
    : QObject(parent), m_invoker(new RuntimeManager::IntentsInvoker(this)),
      m_timeout(new QTimer(this))
{
    m_timeout->setSingleShot(true);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        finish(false, tr("The app launch request timed out."));
    });
    connect(m_invoker, &RuntimeManager::IntentsInvoker::replyReceived, this,
            [this](const QJsonObject &result, const RuntimeManager::Error &error) {
        QString message = error ? error.message() : QString();
        if (error && message.isEmpty())
            message = tr("The app launch request failed.");
        if (!error && m_activity && result.value(QStringLiteral("activityAccepted")) != QJsonValue(true))
            message = tr("The target app did not accept the activity request.");
        finish(!error && message.isEmpty(), message);
    });
}

bool StandaloneStart::start(const QString &appId, QString *error)
{
    return submit(appId, QJsonObject(), error);
}

bool StandaloneStart::startActivity(const QString &appId, const QString &activity, QString *error)
{
    const QByteArray bytes = activity.toUtf8();
    if (activity.isEmpty() || bytes.size() >= 200 || bytes.contains('\0')) {
        if (error) *error = tr("Invalid activity request.");
        return false;
    }
    QJsonObject params;
    params.insert(QStringLiteral("activity"), activity);
    return submit(appId, params, error);
}

bool StandaloneStart::submit(const QString &appId, const QJsonObject &params, QString *error)
{
    static const QRegularExpression validId(
        QStringLiteral("\\Aru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24}\\z"));
    if (m_started || !validId.match(appId).hasMatch()) {
        if (error) *error = tr("Invalid or already submitted app launch request.");
        return false;
    }
    if (error) error->clear();
    m_activity = params.contains(QStringLiteral("activity"));
    m_started = true;
    QJsonObject hints;
    hints.insert(QStringLiteral("preferredHandler"), appId);
    hints.insert(QStringLiteral("onlyPreferred"), true);
    m_timeout->start(30000);
    m_invoker->invoke(m_activity ? QStringLiteral("X-ACLStartActivity") : QStringLiteral("Start"),
                      hints, params);
    return true;
}

void StandaloneStart::finish(bool accepted, const QString &error)
{
    if (!m_started || m_finished) return;
    m_finished = true;
    m_timeout->stop();
    emit finished(accepted, error);
}
