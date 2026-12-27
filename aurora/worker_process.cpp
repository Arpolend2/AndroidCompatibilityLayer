#include "worker_process.h"

#include <QFile>
#include <QSocketNotifier>
#include <QVector>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace {
bool makePipe(int (&fds)[2])
{
    int original[2] = {-1, -1};
    if (::pipe2(original, O_CLOEXEC) != 0) return false;
    fds[0] = ::fcntl(original[0], F_DUPFD_CLOEXEC, 3);
    fds[1] = ::fcntl(original[1], F_DUPFD_CLOEXEC, 3);
    const int saved = errno;
    ::close(original[0]);
    ::close(original[1]);
    if (fds[0] < 0 || fds[1] < 0) {
        if (fds[0] >= 0) ::close(fds[0]);
        if (fds[1] >= 0) ::close(fds[1]);
        fds[0] = fds[1] = -1;
        errno = saved;
        return false;
    }
    return true;
}
}

WorkerProcess::WorkerProcess(QObject *parent) : QObject(parent)
{
    m_reaper.setInterval(100);
    connect(&m_reaper, &QTimer::timeout, this, &WorkerProcess::checkChild);
}

WorkerProcess::~WorkerProcess()
{
    kill();
    waitForFinished();
    closePipes();
}

void WorkerProcess::start(const QString &program, const QStringList &arguments, int inheritedFd)
{
    if (m_state != QProcess::NotRunning) {
        qWarning("Cannot start an already running worker.");
        return;
    }
    m_state = QProcess::Starting;
    m_error.clear();
    m_output.clear();
    m_diagnostic.clear();
    int output[2] = {-1, -1};
    int diagnostic[2] = {-1, -1};
    int result = 0;
    if (inheritedFd != -1 && (inheritedFd < 3 || ::fcntl(inheritedFd, F_GETFD) < 0))
        result = EBADF;
    if (!result && (!makePipe(output) || !makePipe(diagnostic))) result = errno;
    if (!result && (::fcntl(output[0], F_SETFL, O_NONBLOCK) < 0 ||
                    ::fcntl(diagnostic[0], F_SETFL, O_NONBLOCK) < 0)) result = errno;

    posix_spawn_file_actions_t actions;
    bool actionsInitialized = false;
    if (!result) {
        result = ::posix_spawn_file_actions_init(&actions);
        actionsInitialized = result == 0;
    }
    if (!result) result = ::posix_spawn_file_actions_adddup2(&actions, output[1], STDOUT_FILENO);
    if (!result) result = ::posix_spawn_file_actions_adddup2(&actions, diagnostic[1], STDERR_FILENO);
    if (!result) result = ::posix_spawn_file_actions_addclose(&actions, output[0]);
    if (!result) result = ::posix_spawn_file_actions_addclose(&actions, diagnostic[0]);
    if (!result) result = ::posix_spawn_file_actions_addclose(&actions, output[1]);
    if (!result) result = ::posix_spawn_file_actions_addclose(&actions, diagnostic[1]);
    if (!result && inheritedFd >= 0)
        result = ::posix_spawn_file_actions_adddup2(&actions, inheritedFd, inheritedFd);

    posix_spawnattr_t attributes;
    bool attributesInitialized = false;
    if (!result) {
        result = ::posix_spawnattr_init(&attributes);
        attributesInitialized = result == 0;
    }
    sigset_t defaults;
    ::sigemptyset(&defaults);
    ::sigaddset(&defaults, SIGPIPE);
    if (!result) result = ::posix_spawnattr_setsigdefault(&attributes, &defaults);
    if (!result) result = ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);

    QList<QByteArray> encoded;
    encoded.append(QFile::encodeName(program));
    for (const QString &argument : arguments) encoded.append(QFile::encodeName(argument));
    QVector<char *> argv;
    argv.reserve(encoded.size() + 1);
    for (QByteArray &argument : encoded) argv.append(argument.data());
    argv.append(nullptr);
    if (!result)
        result = ::posix_spawn(&m_pid, encoded.first().constData(), &actions, &attributes, argv.data(), environ);
    if (attributesInitialized) ::posix_spawnattr_destroy(&attributes);
    if (actionsInitialized) ::posix_spawn_file_actions_destroy(&actions);
    if (output[1] >= 0) ::close(output[1]);
    if (diagnostic[1] >= 0) ::close(diagnostic[1]);
    if (result) {
        if (output[0] >= 0) ::close(output[0]);
        if (diagnostic[0] >= 0) ::close(diagnostic[0]);
        m_pid = -1;
        m_error = QString::fromLocal8Bit(std::strerror(result));
        QTimer::singleShot(0, this, [this]() {
            m_state = QProcess::NotRunning;
            emit errorOccurred(QProcess::FailedToStart);
        });
        return;
    }
    m_stdout = output[0];
    m_stderr = diagnostic[0];
    m_stdoutNotifier = new QSocketNotifier(m_stdout, QSocketNotifier::Read, this);
    m_stderrNotifier = new QSocketNotifier(m_stderr, QSocketNotifier::Read, this);
    connect(m_stdoutNotifier, &QSocketNotifier::activated, this, [this]() { readOutput(false); });
    connect(m_stderrNotifier, &QSocketNotifier::activated, this, [this]() { readOutput(true); });
    m_state = QProcess::Running;
    m_reaper.start();
    QTimer::singleShot(0, this, [this]() { if (m_state == QProcess::Running) emit started(); });
}

void WorkerProcess::readOutput(bool standardError)
{
    const int fd = standardError ? m_stderr : m_stdout;
    if (fd < 0) return;
    QByteArray &buffer = standardError ? m_diagnostic : m_output;
    bool added = false;
    char bytes[16384];
    for (;;) {
        const ssize_t count = ::read(fd, bytes, sizeof(bytes));
        if (count > 0) {
            buffer.append(bytes, int(count));
            added = true;
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else if (count == 0) {
            QSocketNotifier *notifier = standardError ? m_stderrNotifier : m_stdoutNotifier;
            if (notifier) notifier->setEnabled(false);
            break;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;
        } else {
            qWarning("Cannot read worker output: %s", std::strerror(errno));
            QSocketNotifier *notifier = standardError ? m_stderrNotifier : m_stdoutNotifier;
            if (notifier) notifier->setEnabled(false);
            break;
        }
    }
    if (standardError && added) emit readyReadStandardError();
}

void WorkerProcess::checkChild()
{
    if (m_pid <= 0) return;
    int status = 0;
    const pid_t result = ::waitpid(m_pid, &status, WNOHANG);
    if (result == 0 || (result < 0 && errno == EINTR)) return;
    m_reaper.stop();
    const int saved = errno;
    readOutput(false);
    readOutput(true);
    closePipes();
    m_pid = -1;
    m_state = QProcess::NotRunning;
    if (result < 0) {
        m_error = QString::fromLocal8Bit(std::strerror(saved));
        qWarning("ACL install worker: exit status unavailable: %s", qPrintable(m_error));
        emit finished(-1, QProcess::CrashExit);
    } else {
        qInfo("ACL install worker: exit observed");
        emit finished(WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                      WIFEXITED(status) ? QProcess::NormalExit : QProcess::CrashExit);
    }
}

void WorkerProcess::kill()
{
    if (m_pid > 0 && ::kill(m_pid, SIGKILL) != 0 && errno != ESRCH)
        qWarning("Cannot stop worker: %s", std::strerror(errno));
}

void WorkerProcess::waitForFinished()
{
    if (m_pid <= 0) return;
    int status;
    pid_t result;
    do { result = ::waitpid(m_pid, &status, 0); } while (result < 0 && errno == EINTR);
    if (result < 0 && errno != ECHILD)
        qWarning("Cannot wait for worker: %s", std::strerror(errno));
    m_pid = -1;
    m_reaper.stop();
    m_state = QProcess::NotRunning;
    closePipes();
}

void WorkerProcess::closePipes()
{
    delete m_stdoutNotifier;
    delete m_stderrNotifier;
    m_stdoutNotifier = nullptr;
    m_stderrNotifier = nullptr;
    if (m_stdout >= 0) ::close(m_stdout);
    if (m_stderr >= 0) ::close(m_stderr);
    m_stdout = m_stderr = -1;
}

QByteArray WorkerProcess::readAllStandardOutput()
{
    QByteArray result;
    result.swap(m_output);
    return result;
}

QByteArray WorkerProcess::readAllStandardError()
{
    QByteArray result;
    result.swap(m_diagnostic);
    return result;
}
