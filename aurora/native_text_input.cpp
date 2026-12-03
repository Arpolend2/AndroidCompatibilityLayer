#include "native_text_input.h"

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QVariant>
#include <limits>
#include <cmath>

namespace {
QJsonObject textState(const QJsonObject &model)
{
    QJsonObject state;
    for (const char *key : {"text", "selectionStart", "selectionEnd", "composingStart", "composingEnd"})
        state.insert(QLatin1String(key), model.value(QLatin1String(key)));
    return state;
}

bool integer(const QJsonObject &state, const char *key, int minimum, int maximum)
{
    const QJsonValue value = state.value(QLatin1String(key));
    const double number = value.toDouble();
    return value.isDouble() && number >= minimum && number <= maximum && std::floor(number) == number;
}

Qt::InputMethodHints hints(int type)
{
    Qt::InputMethodHints value = Qt::ImhNone;
    int kind = type & 15, variation = type & 0xff0;
    bool password = (kind == 1 && (variation == 0x80 || variation == 0x90 || variation == 0xe0))
            || (kind == 2 && variation == 0x10);
    if (kind == 2) value |= type & 0x3000 ? Qt::ImhFormattedNumbersOnly : Qt::ImhDigitsOnly;
    if (kind == 3) value |= Qt::ImhDialableCharactersOnly;
    if (kind == 1 && (variation == 0x20 || variation == 0xd0)) value |= Qt::ImhEmailCharactersOnly;
    if (kind == 1 && variation == 0x10) value |= Qt::ImhUrlCharactersOnly;
    if (password) value |= Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText;
    if (type & 0x80000) value |= Qt::ImhNoPredictiveText;
    if (type & 0x1000 && kind == 1) value |= Qt::ImhUppercaseOnly;
    if (!(type & 0x7000) || kind != 1) value |= Qt::ImhNoAutoUppercase;
    return value;
}
}

NativeTextInput::NativeTextInput(QObject *editor, int id, const QJsonObject &state,
                               std::function<bool(const QString &)> send,
                               std::function<void(int, int)> finish,
                               std::function<void()> failed, QObject *parent)
    : QObject(parent), m_editor(editor), m_id(id), m_send(std::move(send)),
      m_finish(std::move(finish)), m_failed(std::move(failed))
{
    m_retry.setInterval(25);
    connect(&m_retry, &QTimer::timeout, this, &NativeTextInput::sendFront);
    m_read.setSingleShot(true);
    m_read.setInterval(0);
    connect(&m_read, &QTimer::timeout, this, &NativeTextInput::readChanged);
    if (!editor || !editor->property("text").isValid()) {
        fail("Native text editor is unavailable");
        return;
    }
    editor->installEventFilter(this);
    connect(editor, &QObject::destroyed, this, [this]() {
        m_editor = nullptr;
        m_read.stop();
        if (!m_finishAction) fail("Native text editor was destroyed");
    });
    connect(editor, SIGNAL(cursorPositionChanged()), this, SLOT(scheduleRead()));
    connect(editor, SIGNAL(selectionStartChanged()), this, SLOT(scheduleRead()));
    connect(editor, SIGNAL(selectionEndChanged()), this, SLOT(scheduleRead()));
    connect(editor, SIGNAL(textChanged()), this, SLOT(scheduleRead()));
    update(state);
}

void NativeTextInput::fail(const char *message)
{
    if (m_dead) return;
    m_dead = true;
    m_retry.stop();
    m_read.stop();
    qWarning("ACL native-ime: editor action failed: %s", message);
    m_failed();
}

QJsonObject NativeTextInput::readState() const
{
    if (!m_editor) return m_local;
    QString committed = m_editor->property("text").toString();
    int start = m_editor->property("selectionStart").toInt();
    int end = m_editor->property("selectionEnd").toInt();
    if (start != end && m_editor->property("cursorPosition").toInt() == start) qSwap(start, end);
    int anchor = qBound(0, m_anchor, committed.size());
    int composingStart = -1, composingEnd = -1;
    if (!m_preedit.isEmpty()) {
        committed.insert(anchor, m_preedit);
        composingStart = anchor;
        composingEnd = anchor + m_preedit.size();
        if (start == end) start = end = anchor + qBound(0, m_preeditCursor, m_preedit.size());
        else {
            if (start >= anchor) start += m_preedit.size();
            if (end >= anchor) end += m_preedit.size();
        }
    }
    return QJsonObject{{QStringLiteral("text"), committed}, {QStringLiteral("selectionStart"), start},
            {QStringLiteral("selectionEnd"), end}, {QStringLiteral("composingStart"), composingStart},
            {QStringLiteral("composingEnd"), composingEnd}};
}

void NativeTextInput::applyState(const QJsonObject &state)
{
    if (!m_editor) { m_local = textState(state); return; }
    m_applying = true;
    const int type = state.value(QStringLiteral("inputType")).toInt(1);
    const bool password = state.contains(QStringLiteral("password"))
            ? state.value(QStringLiteral("password")).toBool() : hints(type).testFlag(Qt::ImhHiddenText);
    const Qt::InputMethodHints inputHints = password
            ? hints(type) | Qt::ImhHiddenText | Qt::ImhSensitiveData | Qt::ImhNoPredictiveText : hints(type);
    m_editor->setProperty("inputMethodHints", int(inputHints));
    m_editor->setProperty("echoMode", password ? 2 : 0);
    const QJsonObject contents = textState(state);
    const bool keyboardVisible = state.value(QStringLiteral("keyboardVisible")).toBool(true);
    if (keyboardVisible != m_keyboardVisible) {
        m_keyboardVisible = keyboardVisible;
        if (keyboardVisible) {
            if (!QMetaObject::invokeMethod(m_editor, "forceActiveFocus")) fail("Native text focus could not be restored");
            QGuiApplication::inputMethod()->show();
        } else {
            m_editor->setProperty("focus", false);
            QGuiApplication::inputMethod()->hide();
        }
    }
    if (contents != m_local) {
        QInputMethodEvent clear;
        QCoreApplication::sendEvent(m_editor, &clear);
        QString text = state.value(QStringLiteral("text")).toString();
        int composingStart = state.value(QStringLiteral("composingStart")).toInt(-1);
        int composingEnd = state.value(QStringLiteral("composingEnd")).toInt(-1);
        m_preedit.clear();
        if (composingStart >= 0 && composingEnd > composingStart && composingEnd <= text.size()) {
            m_preedit = text.mid(composingStart, composingEnd - composingStart);
            text.remove(composingStart, composingEnd - composingStart);
        }
        m_editor->setProperty("text", text);
        int start = state.value(QStringLiteral("selectionStart")).toInt();
        int end = state.value(QStringLiteral("selectionEnd")).toInt();
        if (!m_preedit.isEmpty()) {
            m_anchor = composingStart;
            m_preeditCursor = qBound(0, end - composingStart, m_preedit.size());
            m_editor->setProperty("cursorPosition", composingStart);
            QList<QInputMethodEvent::Attribute> attributes;
            attributes.append({QInputMethodEvent::Cursor, m_preeditCursor, 1, QVariant()});
            QInputMethodEvent preedit(m_preedit, attributes);
            QCoreApplication::sendEvent(m_editor, &preedit);
        } else {
            start = qBound(0, start, text.size());
            end = qBound(0, end, text.size());
            if (!QMetaObject::invokeMethod(m_editor, "select", Q_ARG(int, start), Q_ARG(int, end)))
                fail("Native text selection could not be restored");
        }
        m_local = contents;
    }
    m_applying = false;
    QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
}

void NativeTextInput::update(const QJsonObject &state)
{
    if (m_dead) return;
    const int revision = state.value(QStringLiteral("revision")).toInt();
    const int ack = state.value(QStringLiteral("ack")).toInt(-1);
    const int length = state.value(QStringLiteral("text")).toString().size();
    if (!state.value(QStringLiteral("text")).isString() || length > 32768
            || !integer(state, "revision", 1, std::numeric_limits<int>::max())
            || !integer(state, "ack", 0, m_sequence)
            || !integer(state, "selectionStart", -1, length) || !integer(state, "selectionEnd", -1, length)
            || !integer(state, "composingStart", -1, length) || !integer(state, "composingEnd", -1, length)
            || (state.value("selectionStart").toInt() == -1) != (state.value("selectionEnd").toInt() == -1)
            || (state.value("composingStart").toInt() == -1) != (state.value("composingEnd").toInt() == -1)
            || state.value("composingStart").toInt() > state.value("composingEnd").toInt()) {
        fail("Invalid native text acknowledgement");
        return;
    }
    if (revision < m_authority.value(QStringLiteral("revision")).toInt()
            || ack < m_authority.value(QStringLiteral("ack")).toInt()) return;
    m_authority = state;
    if (m_inFlight && !m_commands.isEmpty() && ack >= m_commands.head().sequence) {
        if (ack != m_commands.head().sequence) { fail("Out-of-order native text acknowledgement"); return; }
        m_commands.dequeue();
        m_inFlight = false;
    }
    if (m_commands.isEmpty()) {
        applyState(state);
        if (m_finishAction) {
            const int action = m_finishAction, value = m_finishValue;
            m_finishAction = 0;
            m_finish(action, value);
        }
    } else sendFront();
}

void NativeTextInput::enqueue(const QJsonObject &base, const QJsonObject &state, bool action)
{
    if (m_dead || (!action && base == state)) return;
    if (state.value(QStringLiteral("text")).toString().size() > 32768
            || m_sequence == std::numeric_limits<int>::max()) {
        fail("Native text protocol limits exceeded");
        return;
    }
    m_commands.enqueue({base, state, ++m_sequence, action});
    m_local = state;
    sendFront();
}

void NativeTextInput::sendFront()
{
    if (m_dead || m_inFlight || m_commands.isEmpty()) { m_retry.stop(); return; }
    const Command &command = m_commands.head();
    QJsonObject payload{{QStringLiteral("seq"), command.sequence},
            {QStringLiteral("revision"), m_authority.value(QStringLiteral("revision"))},
            {QStringLiteral("kind"), command.action ? QStringLiteral("action") : QStringLiteral("edit")}};
    if (!command.action) {
        payload.insert(QStringLiteral("base"), command.base);
        payload.insert(QStringLiteral("state"), command.state);
    }
    if (m_send(QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)))) {
        m_inFlight = true;
        m_retry.stop();
    } else if (!m_retry.isActive()) {
        qWarning("ACL native-ime: text transport busy; retaining edit for retry");
        m_retry.start();
    }
}

void NativeTextInput::scheduleRead()
{
    if (!m_applying && !m_dead && !m_finishAction) m_read.start();
}

void NativeTextInput::readChanged()
{
    if (m_applying || m_dead || !m_editor) return;
    if (!m_editor->property("inputMethodComposing").toBool()) m_preedit.clear();
    enqueue(m_local, readState());
}

void NativeTextInput::commitPreedit()
{
    if (m_preedit.isEmpty() || !m_editor) return;
    QInputMethodEvent event;
    event.setCommitString(m_preedit);
    QCoreApplication::sendEvent(m_editor, &event);
}

bool NativeTextInput::finish(int action, int value)
{
    if (m_dead) return false;
    if (m_finishAction) return true;
    commitPreedit();
    readChanged();
    if (m_commands.isEmpty()) return false;
    m_finishAction = action;
    m_finishValue = value;
    return true;
}

void NativeTextInput::imeAction()
{
    if (m_dead || m_finishAction) return;
    commitPreedit();
    readChanged();
    enqueue(m_local, m_local, true);
}

bool NativeTextInput::eventFilter(QObject *object, QEvent *event)
{
    if (object != m_editor || m_applying) return false;
    if (event->type() != QEvent::InputMethod && event->type() != QEvent::KeyPress) return false;
    if (m_dead || m_finishAction) return true;
    m_read.stop();
    readChanged();
    if (event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) { imeAction(); return true; }
        if (key->key() == Qt::Key_Back || key->key() == Qt::Key_Escape) return false;
    }
    const QJsonObject before = m_local;
    m_applying = true;
    QCoreApplication::sendEvent(object, event);
    if (event->type() == QEvent::InputMethod) {
        auto *ime = static_cast<QInputMethodEvent *>(event);
        m_preedit = ime->preeditString();
        m_anchor = m_editor->property("cursorPosition").toInt();
        m_preeditCursor = m_preedit.size();
        for (const auto &attribute : ime->attributes())
            if (attribute.type == QInputMethodEvent::Cursor) m_preeditCursor = attribute.start;
    } else if (!m_editor->property("inputMethodComposing").toBool()) m_preedit.clear();
    m_applying = false;
    enqueue(before, readState());
    event->accept();
    return true;
}
