#pragma once

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QJsonObject>
#include <QKeyEvent>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <functional>

/** Uses the native KeyboardInput's focused Qt editor, never a DOM/text-replacement shim. */
class NativeWebViewInput : public QObject
{
public:
    NativeWebViewInput(QQuickItem *browser, const std::function<void(const QJsonObject &)> &report)
        : QObject(browser), m_browser(browser), m_report(report) {
        connect(browser, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) { watchWindow(window); });
        connect(QGuiApplication::inputMethod(), &QInputMethod::visibleChanged, this, [this]() {
            if (m_visible && target() && QGuiApplication::inputMethod()->isVisible())
                qInfo("Native WebView: system keyboard visible");
        });
        watchWindow(browser->window());
    }

    void setVisible(bool visible) {
        if (visible) {
            m_generation = m_generation == 2147483647 ? 1 : m_generation + 1;
            m_sequence = 0;
        }
        m_preedit.clear();
        m_pendingKeyboardShow = visible;
        m_visible = visible;
        refresh();
    }

    void refresh()
    {
        if (m_refreshQueued) return;
        m_refreshQueued = true;
        QTimer::singleShot(0, this, [this]() {
            m_refreshQueued = false;
            QQuickItem *editor = target();
            QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImSurroundingText | Qt::ImCursorPosition
                                         | Qt::ImAnchorPosition | Qt::ImHints);
            if (editor) QCoreApplication::sendEvent(editor, &query);
            const bool editable = m_visible && editor && query.value(Qt::ImEnabled).toBool();
            if (editable && m_pendingKeyboardShow) {
                m_pendingKeyboardShow = false;
                // Aurora's KeyboardInput asks Qt to show the panel before giving itself focus.
                QInputMethod *im = QGuiApplication::inputMethod();
                if (!im->isVisible()) {
                    im->update(Qt::ImQueryAll);
                    im->show();
                    qInfo("Native WebView: system keyboard requested after focus");
                }
            }
            const QString text = editable ? query.value(Qt::ImSurroundingText).toString() : QString();
            const int cursor = qBound(0, query.value(Qt::ImCursorPosition).toInt(), text.size());
            const int anchor = qBound(0, query.value(Qt::ImAnchorPosition).toInt(), text.size());
            const int hints = query.value(Qt::ImHints).toInt();
            int type = 1;
            if (hints & Qt::ImhDigitsOnly) type = 2;
            else if (hints & Qt::ImhFormattedNumbersOnly) type = 2 | 0x1000 | 0x2000;
            else if (hints & Qt::ImhDialableCharactersOnly) type = 3;
            else if (hints & Qt::ImhEmailCharactersOnly) type |= 0x20;
            else if (hints & Qt::ImhUrlCharactersOnly) type |= 0x10;
            if (hints & Qt::ImhHiddenText) type = (type & 0xf) == 2 ? 2 | 0x10 : 1 | 0x80;
            if (hints & Qt::ImhMultiLine) type |= 0x20000;
            if (hints & (Qt::ImhNoPredictiveText | Qt::ImhSensitiveData)) type |= 0x80000;
            m_report({{QStringLiteral("type"), QStringLiteral("editorState")},
                      {QStringLiteral("editable"), editable}, {QStringLiteral("text"), text},
                      {QStringLiteral("generation"), m_generation}, {QStringLiteral("sequence"), m_sequence},
                      {QStringLiteral("start"), anchor}, {QStringLiteral("end"), cursor},
                      {QStringLiteral("inputType"), type}});
        });
    }

    bool send(const QJsonObject &command)
    {
        const QString operation = command.value(QStringLiteral("operation")).toString();
        QQuickItem *editor = target();
        if (operation == QLatin1String("keyboard")) {
            const QJsonValue visible = command.value(QStringLiteral("visible"));
            if (!editor || !visible.isBool()) return false;
            QInputMethod *im = QGuiApplication::inputMethod();
            if (visible.toBool()) {
                QInputMethodQueryEvent query(Qt::ImEnabled);
                QCoreApplication::sendEvent(editor, &query);
                if (!m_visible || !query.value(Qt::ImEnabled).toBool()) return false;
                im->show();
            } else {
                m_pendingKeyboardShow = false;
                im->hide();
            }
            return true;
        }
        if (operation == QLatin1String("blur")) {
            if (editor) {
                if (!m_preedit.isEmpty()) {
                    QInputMethodEvent commit;
                    commit.setCommitString(m_preedit);
                    QCoreApplication::sendEvent(editor, &commit);
                }
                QGuiApplication::inputMethod()->commit();
                editor->setFocus(false);
                QGuiApplication::inputMethod()->hide();
            }
            m_preedit.clear();
            setVisible(false);
            return true;
        }
        if (!m_visible || !editor) return false;
        int generation, sequence;
        if (!integer(command, "generation", 1, 2147483647, &generation) || generation != m_generation
                || !integer(command, "sequence", 1, 2147483647, &sequence) || sequence <= m_sequence) return false;
        QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImCursorPosition | Qt::ImAnchorPosition | Qt::ImSurroundingText);
        QCoreApplication::sendEvent(editor, &query);
        if (!query.value(Qt::ImEnabled).toBool()) return false;
        const QString surrounding = query.value(Qt::ImSurroundingText).toString();
        const int cursor = qBound(0, query.value(Qt::ImCursorPosition).toInt(), surrounding.size());
        const int anchor = qBound(0, query.value(Qt::ImAnchorPosition).toInt(), surrounding.size());
        int moveCursor = 1;
        QInputMethodEvent event(m_preedit, {});
        if (operation == QLatin1String("commit") || operation == QLatin1String("compose")) {
            if (!command.value(QStringLiteral("text")).isString()) return false;
            const QString text = command.value(QStringLiteral("text")).toString();
            int position;
            if (!integer(command, "cursor", -1048576, 1048576, &position)) return false;
            if (operation == QLatin1String("compose")) {
                const int caret = qBound(0, position > 0 ? text.size() + position - 1 : position, text.size());
                event = QInputMethodEvent(text, {QInputMethodEvent::Attribute(QInputMethodEvent::Cursor, caret, 1, QVariant())});
                m_preedit = text;
            } else {
                event = QInputMethodEvent();
                event.setCommitString(text);
                moveCursor = position;
                m_preedit.clear();
            }
        } else if (operation == QLatin1String("finish")) {
            if (m_preedit.isEmpty()) {
                m_sequence = sequence;
                refresh();
                return true;
            }
            event = QInputMethodEvent();
            event.setCommitString(m_preedit);
            m_preedit.clear();
        } else if (operation == QLatin1String("delete")) {
            int before, after;
            if (!integer(command, "before", 0, 1048576, &before) || !integer(command, "after", 0, 1048576, &after)) return false;
            const int start = qMin(anchor, cursor), end = qMax(anchor, cursor);
            before = qMin(before, start);
            after = qMin(after, surrounding.size() - end);
            // QInputMethodEvent replaces a selection; Android deletes only outside it.
            if (anchor != cursor) {
                if (!m_preedit.isEmpty()) return false;
                QInputMethodEvent collapse(QString(), {QInputMethodEvent::Attribute(
                    QInputMethodEvent::Selection, end, 0, QVariant())});
                QCoreApplication::sendEvent(editor, &collapse);
                if (after) {
                    QInputMethodEvent removeAfter;
                    removeAfter.setCommitString(QString(), 0, after);
                    QCoreApplication::sendEvent(editor, &removeAfter);
                }
                if (before) {
                    QInputMethodEvent removeBefore;
                    removeBefore.setCommitString(QString(), start - end - before, before);
                    QCoreApplication::sendEvent(editor, &removeBefore);
                }
                event = QInputMethodEvent(QString(), {QInputMethodEvent::Attribute(
                    QInputMethodEvent::Selection, anchor - before, cursor - anchor, QVariant())});
            } else {
                event.setCommitString(QString(), -before, before + after);
            }
        } else if (operation == QLatin1String("selection") || operation == QLatin1String("composeRegion")) {
            int start, end;
            if (!integer(command, "start", 0, surrounding.size(), &start)
                    || !integer(command, "end", 0, surrounding.size(), &end)) return false;
            if (operation == QLatin1String("selection")) {
                event = QInputMethodEvent(m_preedit, {QInputMethodEvent::Attribute(QInputMethodEvent::Selection,
                                                                               start, end - start, QVariant())});
            } else {
                if (start > end) qSwap(start, end);
                m_preedit = surrounding.mid(start, end - start);
                event = QInputMethodEvent(m_preedit, {});
                event.setCommitString(QString(), start - cursor, end - start);
            }
        } else if (operation == QLatin1String("key")) {
            int code, unicode, meta;
            if (!integer(command, "code", 0, 1000, &code) || !integer(command, "unicode", 0, 0x10ffff, &unicode)
                    || !integer(command, "meta", 0, 0x7fffffff, &meta) || !command.value(QStringLiteral("down")).isBool()) return false;
            int key = 0;
            switch (code) {
            case 19: key = Qt::Key_Up; break;
            case 20: key = Qt::Key_Down; break;
            case 21: key = Qt::Key_Left; break;
            case 22: key = Qt::Key_Right; break;
            case 61: key = Qt::Key_Tab; break;
            case 66: key = Qt::Key_Return; break;
            case 67: key = Qt::Key_Backspace; break;
            case 111: key = Qt::Key_Escape; break;
            case 112: key = Qt::Key_Delete; break;
            case 122: key = Qt::Key_Home; break;
            case 123: key = Qt::Key_End; break;
            default:
                if (code >= 29 && code <= 54) key = Qt::Key_A + code - 29;
                else if (code >= 7 && code <= 16) key = Qt::Key_0 + code - 7;
                else if (!unicode) return false;
            }
            Qt::KeyboardModifiers modifiers = Qt::NoModifier;
            if (meta & 1) modifiers |= Qt::ShiftModifier;
            if (meta & 2) modifiers |= Qt::AltModifier;
            if (meta & 0x1000) modifiers |= Qt::ControlModifier;
            if (meta & 0x10000) modifiers |= Qt::MetaModifier;
            const uint character = uint(unicode);
            const QString text = unicode ? QString::fromUcs4(&character, 1) : QString();
            QKeyEvent keyEvent(command.value(QStringLiteral("down")).toBool() ? QEvent::KeyPress : QEvent::KeyRelease,
                               key, modifiers, text);
            QCoreApplication::sendEvent(editor, &keyEvent);
            m_sequence = sequence;
            refresh();
            return keyEvent.isAccepted();
        } else return false;
        QCoreApplication::sendEvent(editor, &event);
        if (operation == QLatin1String("commit") && moveCursor != 1 && event.isAccepted()) {
            QInputMethodQueryEvent after(Qt::ImCursorPosition | Qt::ImSurroundingText);
            QCoreApplication::sendEvent(editor, &after);
            const int position = qBound(0, moveCursor > 0 ? after.value(Qt::ImCursorPosition).toInt() + moveCursor - 1
                                                         : qMin(anchor, cursor) + moveCursor,
                                        after.value(Qt::ImSurroundingText).toString().size());
            QInputMethodEvent selection(QString(), {QInputMethodEvent::Attribute(QInputMethodEvent::Selection,
                                                                               position, 0, QVariant())});
            QCoreApplication::sendEvent(editor, &selection);
        }
        m_sequence = sequence;
        refresh();
        return event.isAccepted();
    }

private:
    void watchWindow(QQuickWindow *window) {
        QObject::disconnect(m_focusConnection);
        if (window)
            m_focusConnection = connect(window, &QQuickWindow::activeFocusItemChanged, this, [this]() { refresh(); });
        refresh();
    }
    static bool integer(const QJsonObject &object, const char *name, int min, int max, int *out) {
        const QJsonValue value = object.value(QLatin1String(name));
        if (!value.isDouble()) return false;
        const double number = value.toDouble();
        if (!qIsFinite(number) || number < min || number > max || number != int(number)) return false;
        *out = int(number);
        return true;
    }
    QQuickItem *target() const {
        QQuickItem *focused = m_browser && m_browser->isVisible() && m_browser->window()
                ? m_browser->window()->activeFocusItem() : nullptr;
        for (QQuickItem *item = focused; item; item = item->parentItem())
            if (item == m_browser) return focused;
        return nullptr;
    }
    QPointer<QQuickItem> m_browser;
    QMetaObject::Connection m_focusConnection;
    std::function<void(const QJsonObject &)> m_report;
    QString m_preedit;
    bool m_visible = false;
    bool m_pendingKeyboardShow = false;
    bool m_refreshQueued = false;
    int m_generation = 0;
    int m_sequence = 0;
};
