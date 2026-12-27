#include "../native_webview_input.h"

#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <memory>
#include <cstdio>

static int keyboardRequests = 0;

static void check(bool result, const char *reason)
{
    if (!result) qFatal("WebView input: %s", reason);
}

int main(int argc, char **argv)
{
    qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
        if (message == QLatin1String("Native WebView: system keyboard requested after focus"))
            ++keyboardRequests;
        std::fprintf(stderr, "%s\n", qPrintable(message));
    });
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick 2.0\nItem { width: 800; height: 480; "
                      "TextInput { objectName: \"editor\"; text: \"abcd\"; focus: true } }", QUrl());
    std::unique_ptr<QObject> object(component.create());
    check(bool(object), qPrintable(component.errorString()));
    QQuickItem *browser = qobject_cast<QQuickItem *>(object.get());
    QQuickItem *editor = browser->findChild<QQuickItem *>(QStringLiteral("editor"));
    QQuickWindow window;
    browser->setParentItem(window.contentItem());
    QQuickItem other(window.contentItem());
    other.forceActiveFocus();
    QJsonObject state;
    NativeWebViewInput input(browser, [&](const QJsonObject &value) { state = value; });
    const QJsonObject show = {{"operation", "keyboard"}, {"visible", true}};
    input.setVisible(true);
    app.processEvents();
    check(!state.value("editable").toBool() && keyboardRequests == 0 && !input.send(show),
          "keyboard opened for another item's focus");
    input.setVisible(false);
    editor->forceActiveFocus();
    app.processEvents();
    check(keyboardRequests == 0 && !input.send(show), "a cancelled keyboard request survived focus change");
    input.setVisible(true);
    app.processEvents();
    check(state.value("editable").toBool() && keyboardRequests == 1,
          "keyboard was not requested for the focused Qt editor");
    int sequence = 0;
    auto send = [&](QJsonObject command) {
        command.insert(QStringLiteral("generation"), state.value(QStringLiteral("generation")));
        command.insert(QStringLiteral("sequence"), ++sequence);
        const bool ok = input.send(command);
        app.processEvents();
        return ok;
    };
    auto text = [&]() { return editor->property("text").toString(); };
    check(send({{"operation", "selection"}, {"start", 2}, {"end", 2}}), "selection");
    check(send({{"operation", "commit"}, {"text", "XY"}, {"cursor", 0}}), "commit");
    check(text() == QLatin1String("abXYcd") && state.value("end").toInt() == 2, "commit cursor origin");
    check(send({{"operation", "compose"}, {"text", "z"}, {"cursor", 1}}), "preedit");
    check(text() == QLatin1String("abXYcd"), "preedit committed before finish");
    check(send({{"operation", "finish"}}) && text() == QLatin1String("abzXYcd"), "finish composition");
    check(send({{"operation", "delete"}, {"before", 1}, {"after", 2}}) && text() == QLatin1String("abcd"),
          "delete around cursor");
    check(send({{"operation", "selection"}, {"start", 1}, {"end", 3}}), "selected range");
    check(send({{"operation", "delete"}, {"before", 1}, {"after", 1}}) && text() == QLatin1String("bc"),
          "delete must preserve selected text");
    check(keyboardRequests == 1, "editing reopened the keyboard");
    const int oldGeneration = state.value("generation").toInt();
    input.setVisible(true);
    app.processEvents();
    check(!input.send({{"operation", "commit"}, {"generation", oldGeneration},
                      {"sequence", 99}, {"text", "stale"}, {"cursor", 1}}), "old editor accepted input");
    check(text() == QLatin1String("bc"), "stale connection changed the field");
    check(!input.send({{"operation", "selection"}, {"generation", state.value("generation")},
                      {"sequence", 1}, {"start", 0.5}, {"end", 0}}), "fractional range accepted");
    input.setVisible(false);
    app.processEvents();
    check(!state.value("editable").toBool() && state.value("text").toString().isEmpty(), "hidden editor leaked text");
    check(!send({{"operation", "commit"}, {"text", "late"}, {"cursor", 1}}), "hidden editor accepted input");
    qInfo("Native WebView input: composition, selection, deletion and stale editor guards OK");
    return 0;
}
