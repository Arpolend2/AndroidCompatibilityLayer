#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_WORKER_PROCESS_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_WORKER_PROCESS_H

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>

#include <sys/types.h>

class QSocketNotifier;

class WorkerProcess : public QObject
{
    Q_OBJECT
public:
    explicit WorkerProcess(QObject *parent = nullptr);
    ~WorkerProcess() override;

    // inheritedFd, when supplied, stays open in the child under the same number.
    void start(const QString &program, const QStringList &arguments, int inheritedFd = -1);
    void kill();
    void waitForFinished();
    QProcess::ProcessState state() const { return m_state; }
    qint64 processId() const { return m_pid > 0 ? m_pid : 0; }
    QString errorString() const { return m_error; }
    QByteArray readAllStandardOutput();
    QByteArray readAllStandardError();

signals:
    void started();
    void readyReadStandardError();
    void finished(int exitCode, QProcess::ExitStatus exitStatus);
    void errorOccurred(QProcess::ProcessError error);

private:
    void readOutput(bool standardError);
    void checkChild();
    void closePipes();

    QTimer m_reaper;
    QProcess::ProcessState m_state = QProcess::NotRunning;
    pid_t m_pid = -1;
    int m_stdout = -1;
    int m_stderr = -1;
    QSocketNotifier *m_stdoutNotifier = nullptr;
    QSocketNotifier *m_stderrNotifier = nullptr;
    QByteArray m_output;
    QByteArray m_diagnostic;
    QString m_error;
};

#endif
