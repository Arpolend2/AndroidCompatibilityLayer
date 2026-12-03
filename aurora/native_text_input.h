#ifndef ANDROID_COMPATIBILITY_LAYER_NATIVE_TEXT_INPUT_H
#define ANDROID_COMPATIBILITY_LAYER_NATIVE_TEXT_INPUT_H

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QTimer>
#include <functional>

class NativeTextInput : public QObject
{
    Q_OBJECT
public:
    NativeTextInput(QObject *editor, int id, const QJsonObject &state,
                    std::function<bool(const QString &)> send,
                    std::function<void(int, int)> finish,
                    std::function<void()> failed, QObject *parent = nullptr);
    int id() const { return m_id; }
    bool owns(QObject *editor) const { return m_editor == editor; }
    void update(const QJsonObject &state);
    bool finish(int action, int value);
    void imeAction();
    bool pending() const { return !m_commands.isEmpty(); }

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private slots:
    void scheduleRead();
    void readChanged();
    void sendFront();

private:
    struct Command { QJsonObject base, state; int sequence; bool action; };
    QJsonObject readState() const;
    void applyState(const QJsonObject &state);
    void enqueue(const QJsonObject &base, const QJsonObject &state, bool action = false);
    void commitPreedit();
    void fail(const char *message);
    QPointer<QObject> m_editor;
    const int m_id;
    QJsonObject m_local, m_authority;
    QQueue<Command> m_commands;
    QTimer m_retry, m_read;
    std::function<bool(const QString &)> m_send;
    std::function<void(int, int)> m_finish;
    std::function<void()> m_failed;
    QString m_preedit;
    int m_anchor = 0, m_preeditCursor = 0, m_sequence = 0;
    int m_finishAction = 0, m_finishValue = 0;
    bool m_applying = false, m_inFlight = false, m_dead = false;
    bool m_keyboardVisible = true;
};

#endif
