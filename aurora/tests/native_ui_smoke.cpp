#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QTimer>
#include <QUrl>
#include <QQmlError>
#include <QQmlComponent>
#include <cstdio>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        std::fprintf(stderr, "%s\n", qPrintable(message));
    });
    if (argc < 2 || argc > 3) return 1;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlEngine::warnings, [](const QList<QQmlError> &warnings) {
        for (const QQmlError &warning : warnings)
            std::fprintf(stderr, "%s\n", qPrintable(warning.toString()));
    });
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    QObject *root = component.create();
    if (!root) {
        for (const QQmlError &error : component.errors())
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        return 1;
    }
    if (argc == 3 && QByteArray(argv[2]) == "portrait") {
        root->setProperty("width", 400);
        root->setProperty("height", 800);
    }
    bool timedOut = false;
    QTimer::singleShot(30000, [&]() { timedOut = true; app.quit(); });
    app.exec();
    if (timedOut) std::fprintf(stderr, "Native UI test timed out\n");
    if (root->property("failed").toBool())
        std::fprintf(stderr, "Native UI test failed\n");
    return timedOut || root->property("failed").toBool() ? 1 : 0;
}
