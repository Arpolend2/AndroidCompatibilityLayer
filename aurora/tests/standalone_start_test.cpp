#include "../standalone_start.h"
#include <RuntimeManager/IntentsInvoker>

#include <QCoreApplication>
#include <QTimer>
#include <cstdio>

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expression); return 1; \
} } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString id = QStringLiteral("ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
    QString error;
    StandaloneStart start;
    auto *invoker = start.findChild<RuntimeManager::IntentsInvoker *>();
    auto *timeout = start.findChild<QTimer *>();
    CHECK(invoker && timeout);
    int calls = 0;
    bool accepted = false;
    QString result;
    QObject::connect(&start, &StandaloneStart::finished, [&](bool ok, const QString &message) {
        ++calls; accepted = ok; result = message;
    });
    CHECK(!start.start(QStringLiteral("ru.example.Other"), &error) && !error.isEmpty());
    CHECK(!start.start(id + QLatin1Char('x'), &error));
    CHECK(start.start(id, &error) && error.isEmpty());
    CHECK(invoker->intentName == QLatin1String("Start") &&
          invoker->intentHints.value(QStringLiteral("preferredHandler")).toString() == id &&
          invoker->intentHints.value(QStringLiteral("onlyPreferred")).toBool() &&
          invoker->intentParams.isEmpty() && timeout->isActive());
    CHECK(!start.start(id, &error));
    invoker->complete();
    CHECK(calls == 1 && accepted && result.isEmpty() && !timeout->isActive());
    invoker->complete(RuntimeManager::Error(QStringLiteral("late")));
    CHECK(calls == 1);

    StandaloneStart failure;
    auto *failureInvoker = failure.findChild<RuntimeManager::IntentsInvoker *>();
    QObject::connect(&failure, &StandaloneStart::finished, [&](bool ok, const QString &message) {
        ++calls; accepted = ok; result = message;
    });
    CHECK(failure.start(id, &error));
    failureInvoker->complete(RuntimeManager::Error(QStringLiteral("unavailable")));
    CHECK(calls == 2 && !accepted && result == QLatin1String("unavailable"));

    StandaloneStart timed;
    auto *timedInvoker = timed.findChild<RuntimeManager::IntentsInvoker *>();
    auto *timer = timed.findChild<QTimer *>();
    QObject::connect(&timed, &StandaloneStart::finished, [&](bool ok, const QString &message) {
        ++calls; accepted = ok; result = message;
    });
    CHECK(timed.start(id, &error));
    CHECK(QMetaObject::invokeMethod(timer, "timeout", Qt::DirectConnection));
    CHECK(calls == 3 && !accepted && !result.isEmpty());
    timedInvoker->complete();
    CHECK(calls == 3);

    StandaloneStart activity;
    auto *activityInvoker = activity.findChild<RuntimeManager::IntentsInvoker *>();
    QObject::connect(&activity, &StandaloneStart::finished, [&](bool ok, const QString &message) {
        ++calls; accepted = ok; result = message;
    });
    const QString request = QStringLiteral("org.example.Target~abc-12-1");
    CHECK(!activity.startActivity(id, QString(), &error));
    CHECK(!activity.startActivity(id, QString(200, QLatin1Char('x')), &error));
    CHECK(!activity.startActivity(id, QStringLiteral("target") + QChar(0), &error));
    CHECK(activity.startActivity(id, request, &error));
    CHECK(activityInvoker->intentName == QLatin1String("X-ACLStartActivity") &&
          activityInvoker->intentHints.value(QStringLiteral("preferredHandler")).toString() == id &&
          activityInvoker->intentHints.value(QStringLiteral("onlyPreferred")).toBool() &&
          activityInvoker->intentParams.value(QStringLiteral("activity")).toString() == request);
    activityInvoker->completeWithReply(QJsonObject{{QStringLiteral("activityAccepted"), true}});
    CHECK(calls == 4 && accepted && result.isEmpty());

    StandaloneStart ignoredActivity;
    auto *ignoredInvoker = ignoredActivity.findChild<RuntimeManager::IntentsInvoker *>();
    QObject::connect(&ignoredActivity, &StandaloneStart::finished, [&](bool ok, const QString &message) {
        ++calls; accepted = ok; result = message;
    });
    CHECK(ignoredActivity.startActivity(id, QString(199, QLatin1Char('x')), &error));
    ignoredInvoker->complete();
    CHECK(calls == 5 && !accepted && !result.isEmpty());
    return 0;
}
