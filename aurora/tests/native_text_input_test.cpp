#include "../native_text_input.h"
#include <QGuiApplication>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cstdio>

static void check(bool condition, const char *message)
{
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static QJsonObject state(const QString &text, int cursor, int revision, int ack, int composingStart = -1)
{
    return {{QStringLiteral("text"), text}, {QStringLiteral("selectionStart"), cursor},
            {QStringLiteral("selectionEnd"), cursor}, {QStringLiteral("composingStart"), composingStart},
            {QStringLiteral("composingEnd"), composingStart < 0 ? -1 : text.size()},
            {QStringLiteral("inputType"), 1}, {QStringLiteral("revision"), revision},
            {QStringLiteral("ack"), ack}};
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick 2.0\nimport Sailfish.Silica 1.0\nTextField { width: 480 }", QUrl());
    QObject *field = component.create();
    if (!field) {
        for (const auto &error : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        return 1;
    }
    QObject *editor = field->property("_editor").value<QObject *>();
    check(editor, "real Silica TextField editor");
    {
        QList<QJsonObject> cursorSent;
        int cursorFailures = 0;
        NativeTextInput cursorInput(editor, 8, state(QString::fromUtf8("a😀bc"), 3, 1, 0),
            [&](const QString &payload) {
                cursorSent.append(QJsonDocument::fromJson(payload.toUtf8()).object());
                return true;
            }, [](int, int) {}, [&]() { ++cursorFailures; });
        QCoreApplication::processEvents();
        check(editor->property("cursorPosition").toInt() == 3 && cursorSent.isEmpty(),
              "initial UTF-16 cursor is restored without an echoed edit");
        QJsonObject selected = state(QString::fromUtf8("a😀bc"), 4, 2, 0);
        selected.insert(QStringLiteral("selectionStart"), 1);
        cursorInput.update(selected);
        QCoreApplication::processEvents();
        check(editor->property("selectionStart").toInt() == 1
              && editor->property("selectionEnd").toInt() == 4
              && editor->property("cursorPosition").toInt() == 4 && cursorSent.isEmpty(),
              "Android selection is restored without a feedback command");
        selected.insert(QStringLiteral("revision"), 3);
        selected.insert(QStringLiteral("selectionStart"), 4);
        selected.insert(QStringLiteral("selectionEnd"), 1);
        cursorInput.update(selected);
        QCoreApplication::processEvents();
        check(editor->property("selectionStart").toInt() == 1
              && editor->property("selectionEnd").toInt() == 4
              && editor->property("cursorPosition").toInt() == 1 && cursorSent.isEmpty(),
              "reversed selection retains its cursor without a feedback command");
        check(cursorFailures == 0, "selection restoration succeeds");
    }
    QList<QJsonObject> sent;
    int failures = 0, finished = 0;
    bool accept = true;
    NativeTextInput input(editor, 7, state("", 0, 1, 0),
        [&](const QString &payload) {
            if (!accept) return false;
            sent.append(QJsonDocument::fromJson(payload.toUtf8()).object());
            return true;
        },
        [&](int action, int value) { check(action == 3 && value == 0, "Back preserved"); ++finished; },
        [&]() { ++failures; });
    auto commit = [&](const QString &text) {
        QInputMethodEvent event;
        event.setCommitString(text);
        QCoreApplication::sendEvent(editor, &event);
    };
    commit("a");
    commit("b");
    check(sent.size() == 1 && input.pending() && editor->property("text").toString() == "ab",
          "rapid input remains optimistic with only one action in flight");
    input.update(state("A", 1, 2, 1));
    check(sent.size() == 2 && sent[1].value("seq").toInt() == 2
          && sent[1].value("revision").toInt() == 2
          && sent[1].value("base").toObject().value("text").toString() == "a",
          "second edit uses acknowledged revision but retains its original base for rebase");
    QJsonObject masked = state("AB", 2, 3, 2);
    masked.insert(QStringLiteral("password"), true);
    input.update(masked);
    check(!input.pending() && editor->property("text").toString() == "AB",
          "filtered authoritative text replaces optimistic text after drain");
    check(editor->property("echoMode").toInt() == 2,
          "Android password transformation is masked even with an ordinary text input type");
    input.update(state("old", 3, 1, 0));
    check(editor->property("text").toString() == "AB", "stale state cannot roll the editor back");
    QInputMethodEvent composing(QString::fromUtf8("pre"), {});
    QCoreApplication::sendEvent(editor, &composing);
    check(sent.size() == 3 && sent[2].value("state").toObject().value("text").toString() == "ABpre"
          && sent[2].value("state").toObject().value("composingStart").toInt() == 2,
          "preedit travels separately from committed TextField text");
    check(input.finish(3, 0) && finished == 0, "Back waits for preedit and acknowledgement");
    input.update(state("ABpre", 5, 4, 3, 2));
    check(sent.size() == 4 && sent[3].value("state").toObject().value("composingStart").toInt() == -1,
          "Back commits the remaining composition before closing");
    input.update(state("ABpre", 5, 5, 4));
    check(finished == 1 && !input.pending(), "Back delivered exactly once after text");
    accept = false;
    commit("c");
    check(input.pending() && sent.size() == 4, "transport refusal retains text");
    accept = true;
    QMetaObject::invokeMethod(&input, "sendFront");
    check(sent.size() == 5, "retained text is retried");
    input.update(state("ABprec", 6, 6, 5));
    input.imeAction();
    check(sent.last().value("kind").toString() == "action", "IME action uses the ordered text channel");
    input.update(state("ABprec", 6, 7, 6));
    editor->setProperty("cursorPosition", 1);
    QCoreApplication::processEvents();
    check(sent.size() == 7 && sent.last().value("state").toObject().value("selectionStart").toInt() == 1,
          "selection-only changes are transmitted");
    input.update(state("ABprec", 1, 8, 7));
    field->setProperty("width", 800);
    check(field->property("width").toInt() == 800 && editor->property("text").toString() == "ABprec",
          "landscape resize preserves the editor");
    field->setProperty("width", 400);
    check(field->property("width").toInt() == 400, "portrait resize preserves the editor");
    check(failures == 0, "no protocol failures");
    commit("d");
    check(input.finish(3, 0), "Back waits for pending edit before destruction");
    delete field;
    input.update(state("ABprecd", 7, 9, 8));
    check(finished == 2 && !input.pending() && failures == 0,
          "native page destruction during Back retains pending text until acknowledgement");
    input.update(state("bad", 3, 10, 999));
    check(failures == 1, "unsent acknowledgement is rejected explicitly");
    std::puts("NativeTextInput tests passed");
    return 0;
}
